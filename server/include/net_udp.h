#ifndef THLTM_NET_UDP_H
#define THLTM_NET_UDP_H

/*
 * net_udp.h - Tang truyen datagram UDP non-blocking (cong mac dinh 5501)
 */

#include <netinet/in.h>
#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

/* Tao UDP socket non-blocking, bat SO_REUSEADDR va bind vao INADDR_ANY:port */
int net_udp_bind(uint16_t port);

/* Dong goi udp_header_t (big-endian) + payload va gui bang sendto() */
int net_udp_send_packet(int udp_fd,
                        const struct sockaddr_in *dst,
                        uint8_t opcode,
                        uint16_t seq,
                        uint32_t session_token,
                        const void *payload,
                        size_t payload_len);

/* Phan hoi OP_UDP_PONG giu nguyen seq, token va client_send_ms (STT 15) */
int net_udp_send_pong(int udp_fd,
                      const struct sockaddr_in *dst,
                      uint16_t seq,
                      uint32_t session_token,
                      const udp_ping_pkt_t *ping_raw);

/* Phan hoi OP_UDP_HANDSHAKE_ACK (0B payload) */
int net_udp_send_handshake_ack(int udp_fd,
                               const struct sockaddr_in *dst,
                               uint16_t seq,
                               uint32_t session_token);

#endif /* THLTM_NET_UDP_H */
