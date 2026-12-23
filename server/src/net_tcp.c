#include "net_tcp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static int ensure_cap(uint8_t **buf, size_t *cap, size_t needed, size_t max_cap) {
    size_t new_cap;
    uint8_t *tmp;

    if (needed <= *cap) {
        return 0;
    }
    if (needed > max_cap) {
        return -1;
    }
    new_cap = (*cap == 0) ? TCP_CONN_DEFAULT_CAP : *cap;
    while (new_cap < needed) {
        if (new_cap > max_cap / 2) {
            new_cap = max_cap;
            break;
        }
        new_cap *= 2;
    }
    if (new_cap > max_cap) {
        new_cap = max_cap;
    }
    tmp = (uint8_t *)realloc(*buf, new_cap);
    if (tmp == NULL) {
        return -1;
    }
    *buf = tmp;
    *cap = new_cap;
    return 0;
}

int net_set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        return -1;
    }
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

int net_set_tcp_nodelay(int fd) {
    int one = 1;
    return setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
}

void net_ignore_sigpipe(void) {
    signal(SIGPIPE, SIG_IGN);
}

ssize_t net_send_all(int fd, const void *buf, size_t len) {
    size_t sent = 0;
    const uint8_t *p = (const uint8_t *)buf;

    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return (ssize_t)sent;
}

ssize_t net_recv_all(int fd, void *buf, size_t len) {
    size_t got = 0;
    uint8_t *p = (uint8_t *)buf;

    while (got < len) {
        ssize_t n = recv(fd, p + got, len - got, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return (got == 0) ? 0 : -1;
        }
        got += (size_t)n;
    }
    return (ssize_t)got;
}

int tcp_send_frame(int fd, uint8_t opcode, uint8_t status, uint8_t seq,
                   const void *payload, uint32_t payload_len) {
    tcp_header_t hdr;

    if (payload_len > MAX_TCP_PAYLOAD) {
        return -1;
    }
    if (payload_len > 0 && payload == NULL) {
        return -1;
    }

    hdr.magic = (uint8_t)TCP_MAGIC;
    hdr.opcode = opcode;
    hdr.status = status;
    hdr.seq = seq;
    hdr.length = htonl(payload_len);

    if (net_send_all(fd, &hdr, TCP_HEADER_LEN) != (ssize_t)TCP_HEADER_LEN) {
        return -1;
    }
    if (payload_len > 0) {
        if (net_send_all(fd, payload, payload_len) != (ssize_t)payload_len) {
            return -1;
        }
    }
    return 0;
}

int tcp_recv_frame(int fd, tcp_header_t *hdr_out, void *payload_buf, size_t buf_cap) {
    tcp_header_t raw;
    uint32_t payload_len;
    ssize_t n;

    if (hdr_out == NULL) {
        return -1;
    }
    n = net_recv_all(fd, &raw, TCP_HEADER_LEN);
    if (n == 0) {
        return 0;
    }
    if (n != (ssize_t)TCP_HEADER_LEN) {
        return -1;
    }
    if (raw.magic != (uint8_t)TCP_MAGIC) {
        return -1;
    }
    payload_len = ntohl(raw.length);
    if (payload_len > MAX_TCP_PAYLOAD || payload_len > buf_cap) {
        return -1;
    }
    if (payload_len > 0) {
        if (payload_buf == NULL) {
            return -1;
        }
        if (net_recv_all(fd, payload_buf, payload_len) != (ssize_t)payload_len) {
            return -1;
        }
    }
    *hdr_out = raw;
    hdr_out->length = payload_len;
    return 1;
}

int tcp_conn_init(tcp_conn_t *conn, int fd, size_t initial_cap) {
    size_t cap;

    if (conn == NULL) {
        return -1;
    }
    memset(conn, 0, sizeof(*conn));
    conn->fd = -1;

    cap = (initial_cap == 0) ? TCP_CONN_DEFAULT_CAP : initial_cap;
    if (cap > TCP_CONN_MAX_RBUF_CAP) {
        cap = TCP_CONN_MAX_RBUF_CAP;
    }

    conn->rbuf = (uint8_t *)malloc(cap);
    conn->wbuf = (uint8_t *)malloc(cap);
    if (conn->rbuf == NULL || conn->wbuf == NULL) {
        free(conn->rbuf);
        free(conn->wbuf);
        memset(conn, 0, sizeof(*conn));
        conn->fd = -1;
        return -1;
    }
    conn->fd = fd;
    conn->rcap = cap;
    conn->wcap = cap;
    return 0;
}

void tcp_conn_free(tcp_conn_t *conn) {
    if (conn == NULL) {
        return;
    }
    free(conn->rbuf);
    free(conn->wbuf);
    memset(conn, 0, sizeof(*conn));
    conn->fd = -1;
}

tcp_io_result_t tcp_conn_read(tcp_conn_t *conn) {
    if (conn == NULL || conn->fd < 0) {
        return TCP_IO_ERR;
    }

    for (;;) {
        size_t avail;
        ssize_t n;

        if (conn->rcap - conn->rlen < 1024u) {
            size_t target = conn->rlen + 4096u;
            if (target > TCP_CONN_MAX_RBUF_CAP) {
                target = TCP_CONN_MAX_RBUF_CAP;
            }
            if (ensure_cap(&conn->rbuf, &conn->rcap, target, TCP_CONN_MAX_RBUF_CAP) != 0) {
                if (conn->rlen >= TCP_CONN_MAX_RBUF_CAP) {
                    return TCP_IO_PROTO_ERR;
                }
                return TCP_IO_ERR;
            }
        }
        avail = conn->rcap - conn->rlen;
        if (avail == 0) {
            return TCP_IO_PROTO_ERR;
        }

        n = recv(conn->fd, conn->rbuf + conn->rlen, avail, 0);
        if (n > 0) {
            conn->rlen += (size_t)n;
            /* Neu header da co va magic sai thi ngat som chong flood rac */
            if (conn->rlen >= 1u && conn->rbuf[0] != (uint8_t)TCP_MAGIC) {
                return TCP_IO_PROTO_ERR;
            }
            continue;
        }
        if (n == 0) {
            return TCP_IO_EOF;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return TCP_IO_AGAIN;
        }
        return TCP_IO_ERR;
    }
}

int tcp_conn_pop_frame(tcp_conn_t *conn, tcp_header_t *hdr_out,
                       uint8_t *payload_out, size_t payload_cap) {
    tcp_header_t raw;
    uint32_t payload_len;
    size_t frame_len;

    if (conn == NULL || hdr_out == NULL) {
        return -1;
    }
    if (conn->rlen < TCP_HEADER_LEN) {
        return 0;
    }

    memcpy(&raw, conn->rbuf, TCP_HEADER_LEN);
    if (raw.magic != (uint8_t)TCP_MAGIC) {
        return -1;
    }
    payload_len = ntohl(raw.length);
    if (payload_len > MAX_TCP_PAYLOAD || payload_len > payload_cap) {
        return -1;
    }

    frame_len = (size_t)TCP_HEADER_LEN + (size_t)payload_len;
    if (conn->rlen < frame_len) {
        return 0;
    }

    if (payload_len > 0) {
        if (payload_out == NULL) {
            return -1;
        }
        memcpy(payload_out, conn->rbuf + TCP_HEADER_LEN, payload_len);
    }

    conn->rlen -= frame_len;
    if (conn->rlen > 0) {
        memmove(conn->rbuf, conn->rbuf + frame_len, conn->rlen);
    }

    *hdr_out = raw;
    hdr_out->length = payload_len;
    return 1;
}

int tcp_conn_queue_frame(tcp_conn_t *conn, uint8_t opcode, uint8_t status,
                         uint8_t seq, const void *payload, uint32_t payload_len) {
    tcp_header_t hdr;
    size_t frame_len;
    size_t max_wbuf = TCP_CONN_MAX_RBUF_CAP * 4u;

    if (conn == NULL || payload_len > MAX_TCP_PAYLOAD) {
        return -1;
    }
    if (payload_len > 0 && payload == NULL) {
        return -1;
    }

    frame_len = (size_t)TCP_HEADER_LEN + (size_t)payload_len;
    if (ensure_cap(&conn->wbuf, &conn->wcap, conn->wlen + frame_len, max_wbuf) != 0) {
        return -1;
    }

    hdr.magic = (uint8_t)TCP_MAGIC;
    hdr.opcode = opcode;
    hdr.status = status;
    hdr.seq = seq;
    hdr.length = htonl(payload_len);

    memcpy(conn->wbuf + conn->wlen, &hdr, TCP_HEADER_LEN);
    conn->wlen += TCP_HEADER_LEN;
    if (payload_len > 0) {
        memcpy(conn->wbuf + conn->wlen, payload, payload_len);
        conn->wlen += payload_len;
    }
    return 0;
}

tcp_io_result_t tcp_conn_flush(tcp_conn_t *conn) {
    if (conn == NULL || conn->fd < 0) {
        return TCP_IO_ERR;
    }

    while (conn->wlen > 0) {
        ssize_t n = send(conn->fd, conn->wbuf, conn->wlen, MSG_NOSIGNAL);
        if (n > 0) {
            conn->wlen -= (size_t)n;
            if (conn->wlen > 0) {
                memmove(conn->wbuf, conn->wbuf + n, conn->wlen);
            }
            continue;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            return TCP_IO_AGAIN;
        }
        return TCP_IO_ERR;
    }
    return TCP_IO_OK;
}

int tcp_conn_has_pending_write(const tcp_conn_t *conn) {
    return (conn != NULL && conn->wlen > 0) ? 1 : 0;
}
