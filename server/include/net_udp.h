#ifndef THLTM_NET_UDP_H
#define THLTM_NET_UDP_H

/*
 * net_udp.h - Đóng gói và gửi một gói UDP (STT 7)
 *
 *    udp_header_t (8B, big-endian)  +  payload  ──sendto──▶  client
 *    payload tối đa MAX_UDP_PACKET - 8 = 504 byte.
 *    Gửi xong không chờ, không gửi lại: snapshot sau sẽ thay thế gói bị mất.
 *
 * Hàm khai báo (cài đặt ở net_udp.c)
 *
 *   net_udp_send_packet  ghép header 8 byte với payload rồi gửi một gói UDP
 */

#include <netinet/in.h>
#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

void net_udp_send_packet(int udp_fd, const struct sockaddr_in *dst, uint8_t opcode,
                         uint16_t seq, uint32_t session_token,
                         const void *payload, size_t payload_len);

#endif /* THLTM_NET_UDP_H */
