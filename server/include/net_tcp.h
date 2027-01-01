#ifndef THLTM_NET_TCP_H
#define THLTM_NET_TCP_H

/*
 * net_tcp.h - Truyền dòng TCP non-blocking (STT 1)
 *
 *   TCP là DÒNG BYTE, không giữ ranh giới tin nhắn: một lần recv có thể được nửa tin,
 *   hoặc 3 tin dính nhau. Vì vậy mỗi kết nối có bộ đệm và tự cắt frame:
 *
 *    socket ──recv──▶ rbuf [frame 1][frame 2][nửa frame 3] ──pop_frame──▶ xử lý từng frame
 *    socket ◀──send── wbuf [frame chờ gửi ...            ] ◀─queue_frame── logic server
 *
 *   Frame: [magic 0xAA][opcode][status][seq][length 4B BE][payload]
 *
 * Hàm khai báo (cài đặt ở net_tcp.c)
 *
 *   net_bind              tạo socket non-blocking và gắn vào cổng (dùng cho cả TCP và UDP)
 *   tcp_conn_init         khởi tạo bộ đệm rbuf, wbuf cho một kết nối
 *   tcp_conn_read         đọc dữ liệu từ socket vào rbuf
 *   tcp_conn_pop_frame    tách một frame hoàn chỉnh khỏi rbuf
 *   tcp_conn_queue_frame  xếp một frame vào wbuf chờ gửi
 *   tcp_conn_flush        gửi wbuf ra socket đến khi hết hoặc socket đầy
 */

#include <stddef.h>
#include <stdint.h>

#include <openssl/ssl.h>

#include "protocol.h"

/* Đủ chứa 1 frame lớn nhất + phần đầu của frame kế tiếp */
#define TCP_CONN_BUF_CAP  (TCP_HEADER_LEN + MAX_TCP_PAYLOAD + 4096u)

/* Kết quả đọc / ghi socket */
typedef enum {
    TCP_IO_OK    = 0,
    TCP_IO_AGAIN = 1,
    TCP_IO_EOF   = 2,
    TCP_IO_ERR   = -1
} tcp_io_result_t;

typedef struct {
    int     fd;
    SSL    *ssl;
    uint8_t tls_enabled;
    uint8_t tls_established;
    uint8_t tls_want_write;
    size_t  rlen;
    size_t  wlen;
    uint8_t rbuf[TCP_CONN_BUF_CAP];
    uint8_t wbuf[TCP_CONN_BUF_CAP];
} tcp_conn_t;

/* Tạo socket non-blocking (SOCK_STREAM/SOCK_DGRAM) và bind INADDR_ANY:port; -1 nếu lỗi */
int net_bind(int sock_type, uint16_t port);

void tcp_conn_init(tcp_conn_t *conn, int fd);
int  tcp_conn_attach_ssl(tcp_conn_t *conn, SSL_CTX *ssl_ctx);
tcp_io_result_t tcp_conn_tls_step(tcp_conn_t *conn);
void tcp_conn_close(tcp_conn_t *conn);

/* Đọc 1 lần vào rbuf; sau đó phải gọi tcp_conn_pop_frame() đến khi hết frame */
tcp_io_result_t tcp_conn_read(tcp_conn_t *conn);

/*
 * Tách 1 frame hoàn chỉnh khỏi rbuf (xử lý cả gói dính và gói bị cắt mảnh).
 *   - Trả  1: tách được 1 frame (hdr_out->length ở host byte order)
 *   - Trả  0: chưa đủ dữ liệu
 *   - Trả -1: lỗi giao thức (sai magic / vượt MAX_TCP_PAYLOAD / vượt payload_cap)
 */
int tcp_conn_pop_frame(tcp_conn_t *conn, tcp_header_t *hdr_out,
                       uint8_t *payload_out, size_t payload_cap);

/* Xếp 1 frame vào wbuf; trả -1 (bỏ frame) nếu bộ đệm đầy */
int tcp_conn_queue_frame(tcp_conn_t *conn, uint8_t opcode, uint8_t status,
                         uint8_t seq, const void *payload, uint32_t payload_len);
tcp_io_result_t tcp_conn_flush(tcp_conn_t *conn);

#endif /* THLTM_NET_TCP_H */
