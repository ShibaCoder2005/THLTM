#ifndef THLTM_NET_TCP_H
#define THLTM_NET_TCP_H

/*
 * net_tcp.h - Xu ly truyen dong TCP non-blocking (STT 1) cho BKPvP Arena Server
 *
 * Frame TCP co dinh header 8 byte (tcp_header_t trong protocol.h):
 *   [magic=0xAA (1B)][opcode (1B)][status (1B)][seq (1B)][length (4B BE)][payload (length B)]
 * Moi ket noi co 2 bo dem co dinh, dung truc tiep trong epoll loop.
 */

#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

/* Du chua 1 frame lon nhat + phan dau cua frame ke tiep */
#define TCP_CONN_BUF_CAP  (TCP_HEADER_LEN + MAX_TCP_PAYLOAD + 4096u)

typedef enum {
    TCP_IO_OK    = 0,
    TCP_IO_AGAIN = 1,
    TCP_IO_EOF   = 2,
    TCP_IO_ERR   = -1
} tcp_io_result_t;

typedef struct {
    int     fd;
    size_t  rlen;
    size_t  wlen;
    uint8_t rbuf[TCP_CONN_BUF_CAP];
    uint8_t wbuf[TCP_CONN_BUF_CAP];
} tcp_conn_t;

/* Tao socket non-blocking (SOCK_STREAM/SOCK_DGRAM) va bind INADDR_ANY:port; -1 neu loi */
int net_bind(int sock_type, uint16_t port);

void tcp_conn_init(tcp_conn_t *conn, int fd);

/* Doc 1 lan vao rbuf; sau do phai goi tcp_conn_pop_frame() den khi het frame */
tcp_io_result_t tcp_conn_read(tcp_conn_t *conn);

/*
 * Tach 1 frame hoan chinh khoi rbuf (xu ly ca packet dinh & packet cat manh).
 *   - Tra  1: tach duoc 1 frame (hdr_out->length o host byte order)
 *   - Tra  0: chua du du lieu
 *   - Tra -1: loi giao thuc (sai magic / vuot MAX_TCP_PAYLOAD / vuot payload_cap)
 */
int tcp_conn_pop_frame(tcp_conn_t *conn, tcp_header_t *hdr_out,
                       uint8_t *payload_out, size_t payload_cap);

/* Xep 1 frame vao wbuf; tra -1 (bo frame) neu bo dem day */
int tcp_conn_queue_frame(tcp_conn_t *conn, uint8_t opcode, uint8_t status,
                         uint8_t seq, const void *payload, uint32_t payload_len);
tcp_io_result_t tcp_conn_flush(tcp_conn_t *conn);

#endif /* THLTM_NET_TCP_H */
