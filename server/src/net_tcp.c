/*
 * net_tcp.c - Cắt frame từ dòng byte TCP, gửi non-blocking
 *
 *    nhận:  recv ─▶ rbuf ─▶ tcp_conn_pop_frame ─▶ (header, payload)
 *    gửi :  tcp_conn_queue_frame ─▶ wbuf ─▶ tcp_conn_flush ─▶ send
 *
 * Mục lục hàm
 *
 *   net_bind              tạo socket non-blocking và gắn vào cổng (dùng cho cả TCP và UDP)
 *   tcp_conn_init         khởi tạo bộ đệm rbuf, wbuf cho một kết nối
 *   tcp_conn_read         đọc dữ liệu từ socket vào rbuf
 *   tcp_conn_pop_frame    tách một frame hoàn chỉnh khỏi rbuf
 *   tcp_conn_queue_frame  xếp một frame vào wbuf chờ gửi
 *   tcp_conn_flush        gửi wbuf ra socket đến khi hết hoặc socket đầy
 */

#include "net_tcp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* socket non-blocking ─▶ SO_REUSEADDR (chạy lại server ngay được) ─▶ bind mọi địa chỉ */
int net_bind(int sock_type, uint16_t port) {
    int fd = socket(AF_INET, sock_type | SOCK_NONBLOCK, 0);
    int reuse = 1;
    struct sockaddr_in addr;

    if (fd < 0) {
        return -1;
    }
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

void tcp_conn_init(tcp_conn_t *conn, int fd) {
    conn->fd = fd;
    conn->ssl = NULL;
    conn->tls_enabled = 0u;
    conn->tls_established = 0u;
    conn->tls_want_write = 0u;
    conn->rlen = 0;
    conn->wlen = 0;
}

int tcp_conn_attach_ssl(tcp_conn_t *conn, SSL_CTX *ssl_ctx) {
    SSL *ssl;

    if (conn == NULL || ssl_ctx == NULL || conn->fd < 0) {
        return -1;
    }
    ssl = SSL_new(ssl_ctx);
    if (ssl == NULL) {
        return -1;
    }
    if (SSL_set_fd(ssl, conn->fd) != 1) {
        SSL_free(ssl);
        return -1;
    }
    SSL_set_accept_state(ssl);
    conn->ssl = ssl;
    conn->tls_enabled = 1u;
    conn->tls_established = 0u;
    conn->tls_want_write = 0u;
    return 0;
}

tcp_io_result_t tcp_conn_tls_step(tcp_conn_t *conn) {
    int r;
    int err;

    if (conn == NULL || !conn->tls_enabled || conn->ssl == NULL) {
        return TCP_IO_OK;
    }
    if (conn->tls_established) {
        return TCP_IO_OK;
    }
    r = SSL_accept(conn->ssl);
    if (r == 1) {
        conn->tls_established = 1u;
        conn->tls_want_write = 0u;
        return TCP_IO_OK;
    }
    err = SSL_get_error(conn->ssl, r);
    if (err == SSL_ERROR_WANT_READ) {
        conn->tls_want_write = 0u;
        return TCP_IO_AGAIN;
    }
    if (err == SSL_ERROR_WANT_WRITE) {
        conn->tls_want_write = 1u;
        return TCP_IO_AGAIN;
    }
    return TCP_IO_ERR;
}

void tcp_conn_close(tcp_conn_t *conn) {
    if (conn == NULL) {
        return;
    }
    if (conn->ssl != NULL) {
        (void)SSL_shutdown(conn->ssl);
        SSL_free(conn->ssl);
        conn->ssl = NULL;
    }
    conn->tls_enabled = 0u;
    conn->tls_established = 0u;
    conn->tls_want_write = 0u;
    if (conn->fd >= 0) {
        close(conn->fd);
        conn->fd = -1;
    }
}

tcp_io_result_t tcp_conn_read(tcp_conn_t *conn) {
    if (conn->tls_enabled) {
        size_t got = 0u;

        if (!conn->tls_established) {
            tcp_io_result_t hr = tcp_conn_tls_step(conn);
            if (hr != TCP_IO_OK) {
                return hr;
            }
        }
        /* OpenSSL có thể đệm nhiều record trong 1 lần recv: đọc tới khi WANT_READ/WANT_WRITE */
        while (sizeof(conn->rbuf) - conn->rlen > 0u) {
            int n = SSL_read(conn->ssl, conn->rbuf + conn->rlen,
                             (int)(sizeof(conn->rbuf) - conn->rlen));
            if (n > 0) {
                conn->rlen += (size_t)n;
                got += (size_t)n;
                continue;
            }
            {
                int err = SSL_get_error(conn->ssl, n);
                if (err == SSL_ERROR_WANT_READ) {
                    conn->tls_want_write = 0u;
                    return (got > 0u) ? TCP_IO_OK : TCP_IO_AGAIN;
                }
                if (err == SSL_ERROR_WANT_WRITE) {
                    conn->tls_want_write = 1u;
                    return (got > 0u) ? TCP_IO_OK : TCP_IO_AGAIN;
                }
                if (err == SSL_ERROR_ZERO_RETURN) {
                    return (got > 0u) ? TCP_IO_OK : TCP_IO_EOF;
                }
                return (got > 0u) ? TCP_IO_OK : TCP_IO_ERR;
            }
        }
        return TCP_IO_OK;
    }

    /* epoll level-triggered: mỗi lần chỉ cần recv() 1 lần, còn dữ liệu thì epoll báo tiếp.
     * rbuf luôn còn chỗ trống vì pop_frame() đã lấy hết các frame hoàn chỉnh. */
    {
        ssize_t n = recv(conn->fd, conn->rbuf + conn->rlen, sizeof(conn->rbuf) - conn->rlen, 0);

        if (n == 0) {
            return TCP_IO_EOF;
        }
        if (n < 0) {
            return (errno == EAGAIN) ? TCP_IO_AGAIN : TCP_IO_ERR;
        }
        conn->rlen += (size_t)n;
        return TCP_IO_OK;
    }
}

/*
 * Lấy 1 frame hoàn chỉnh ra khỏi rbuf
 *
 *    rbuf: [ header 8B ][ payload N byte ][ phần đầu frame sau ... ]
 *           └──────── frame = 8 + N ────┘
 *    chưa đủ 8, hoặc chưa đủ 8 + N  ─▶ trả 0, chờ recv tiếp
 *    đủ                             ─▶ chép ra, dồn phần còn lại về đầu, trả 1
 *    magic sai / N quá lớn          ─▶ trả -1, main.c sẽ ngắt kết nối
 */
int tcp_conn_pop_frame(tcp_conn_t *conn, tcp_header_t *hdr_out,
                       uint8_t *payload_out, size_t payload_cap) {
    size_t frame_len;

    if (conn->rlen < TCP_HEADER_LEN) {
        return 0;
    }
    memcpy(hdr_out, conn->rbuf, TCP_HEADER_LEN);
    hdr_out->length = ntohl(hdr_out->length);
    if (hdr_out->magic != (uint8_t)TCP_MAGIC ||
        hdr_out->length > MAX_TCP_PAYLOAD || hdr_out->length > payload_cap) {
        return -1;
    }

    frame_len = (size_t)TCP_HEADER_LEN + hdr_out->length;
    if (conn->rlen < frame_len) {
        return 0;
    }
    memcpy(payload_out, conn->rbuf + TCP_HEADER_LEN, hdr_out->length);
    conn->rlen -= frame_len;
    memmove(conn->rbuf, conn->rbuf + frame_len, conn->rlen);
    return 1;
}

/* Nối header + payload vào cuối wbuf (chưa gửi). Không đủ chỗ thì bỏ cả frame. */
int tcp_conn_queue_frame(tcp_conn_t *conn, uint8_t opcode, uint8_t status,
                         uint8_t seq, const void *payload, uint32_t payload_len) {
    tcp_header_t hdr;

    if (conn->wlen + TCP_HEADER_LEN + payload_len > sizeof(conn->wbuf)) {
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

/* Gửi đến khi hết wbuf hoặc socket đầy (EAGAIN). MSG_NOSIGNAL: không bị SIGPIPE. */
tcp_io_result_t tcp_conn_flush(tcp_conn_t *conn) {
    if (conn->tls_enabled) {
        if (!conn->tls_established) {
            tcp_io_result_t hr = tcp_conn_tls_step(conn);
            if (hr != TCP_IO_OK) {
                return hr;
            }
        }
        while (conn->wlen > 0u) {
            int n = SSL_write(conn->ssl, conn->wbuf, (int)conn->wlen);
            if (n > 0) {
                conn->tls_want_write = 0u;
                conn->wlen -= (size_t)n;
                memmove(conn->wbuf, conn->wbuf + n, conn->wlen);
                continue;
            }
            {
                int err = SSL_get_error(conn->ssl, n);
                if (err == SSL_ERROR_WANT_WRITE) {
                    conn->tls_want_write = 1u;
                    return TCP_IO_AGAIN;
                }
                if (err == SSL_ERROR_WANT_READ) {
                    conn->tls_want_write = 0u;
                    return TCP_IO_AGAIN;
                }
                return TCP_IO_ERR;
            }
        }
        return TCP_IO_OK;
    }

    while (conn->wlen > 0) {
        ssize_t n = send(conn->fd, conn->wbuf, conn->wlen, MSG_NOSIGNAL);
        if (n < 0) {
            return (errno == EAGAIN) ? TCP_IO_AGAIN : TCP_IO_ERR;
        }
        conn->wlen -= (size_t)n;
        memmove(conn->wbuf, conn->wbuf + n, conn->wlen);
    }
    return TCP_IO_OK;
}
