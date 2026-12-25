#include "net_tcp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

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
    conn->rlen = 0;
    conn->wlen = 0;
}

tcp_io_result_t tcp_conn_read(tcp_conn_t *conn) {
    /* epoll level-triggered: moi lan chi can recv() 1 lan, con du lieu thi epoll bao tiep.
     * rbuf luon con cho trong vi pop_frame() da lay het cac frame hoan chinh. */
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

tcp_io_result_t tcp_conn_flush(tcp_conn_t *conn) {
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
