#ifndef THLTM_NET_TCP_H
#define THLTM_NET_TCP_H

/*
 * net_tcp.h - Xu ly truyen dong TCP (STT 1) cho BKPvP Arena Server
 *
 * Frame TCP co dinh header 8 byte (tcp_header_t trong protocol.h):
 *   [magic=0xAA (1B)][opcode (1B)][status (1B)][seq (1B)][length (4B BE)][payload (length B)]
 *
 * Cung cap 2 nhom API:
 *   1. Blocking helper (send_all/recv_all, tcp_send_frame/tcp_recv_frame)
 *   2. Non-blocking per-connection buffer (tcp_conn_*) de nhung truc tiep vao epoll loop
 */

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include "protocol.h"

#define TCP_CONN_DEFAULT_CAP    4096u
#define TCP_CONN_MAX_RBUF_CAP   (TCP_HEADER_LEN + MAX_TCP_PAYLOAD + 4096u)

typedef enum {
    TCP_IO_OK        = 0,
    TCP_IO_AGAIN     = 1,
    TCP_IO_EOF       = 2,
    TCP_IO_ERR       = -1,
    TCP_IO_PROTO_ERR = -2
} tcp_io_result_t;

typedef struct {
    int      fd;
    uint8_t *rbuf;
    size_t   rlen;
    size_t   rcap;
    uint8_t *wbuf;
    size_t   wlen;
    size_t   wcap;
} tcp_conn_t;

/* Socket helpers */
int  net_set_nonblocking(int fd);
int  net_set_tcp_nodelay(int fd);
void net_ignore_sigpipe(void);

/* Blocking framing helpers */
ssize_t net_send_all(int fd, const void *buf, size_t len);
ssize_t net_recv_all(int fd, void *buf, size_t len);
int tcp_send_frame(int fd, uint8_t opcode, uint8_t status, uint8_t seq,
                   const void *payload, uint32_t payload_len);
/* hdr_out->length duoc chuyen san ve host byte order; tra 1 neu OK, 0 neu EOF sach, -1 neu loi */
int tcp_recv_frame(int fd, tcp_header_t *hdr_out, void *payload_buf, size_t buf_cap);

/* Non-blocking per-connection buffers (san sang cho epoll) */
int  tcp_conn_init(tcp_conn_t *conn, int fd, size_t initial_cap);
void tcp_conn_free(tcp_conn_t *conn);

tcp_io_result_t tcp_conn_read(tcp_conn_t *conn);

/*
 * Tach 1 frame hoan chinh khoi rbuf (xu ly ca packet dinh & packet cat manh).
 *   - Tra  1: tach duoc 1 frame (hdr_out->length o host byte order)
 *   - Tra  0: chua du du lieu
 *   - Tra -1: loi giao thuc (sai magic / vuot MAX_TCP_PAYLOAD / vuot payload_cap)
 */
int tcp_conn_pop_frame(tcp_conn_t *conn, tcp_header_t *hdr_out,
                       uint8_t *payload_out, size_t payload_cap);

int tcp_conn_queue_frame(tcp_conn_t *conn, uint8_t opcode, uint8_t status,
                         uint8_t seq, const void *payload, uint32_t payload_len);
tcp_io_result_t tcp_conn_flush(tcp_conn_t *conn);
int tcp_conn_has_pending_write(const tcp_conn_t *conn);

#endif /* THLTM_NET_TCP_H */
