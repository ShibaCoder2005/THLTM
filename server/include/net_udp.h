#ifndef THLTM_NET_UDP_H
#define THLTM_NET_UDP_H

/*
 * net_udp.h - Dong goi udp_header_t (big-endian) + payload va gui bang sendto()
 * payload_len toi da MAX_UDP_PACKET - UDP_HEADER_LEN.
 */

#include <netinet/in.h>
#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

void net_udp_send_packet(int udp_fd, const struct sockaddr_in *dst, uint8_t opcode,
                         uint16_t seq, uint32_t session_token,
                         const void *payload, size_t payload_len);

#endif /* THLTM_NET_UDP_H */
