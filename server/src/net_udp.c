/*
 * net_udp.c - Gửi một gói UDP
 *
 *    buf: [0x55][opcode][seq BE16][token BE32][ payload ... ]
 *          └──────────── header 8 byte ─────┘
 *    Dùng cho HANDSHAKE_ACK, PONG, SNAPSHOT.
 *
 * Mục lục hàm
 *
 *   net_udp_send_packet  ghép header 8 byte với payload rồi gửi một gói UDP
 */

#include "net_udp.h"

#include <arpa/inet.h>
#include <string.h>
#include <sys/socket.h>

void net_udp_send_packet(int udp_fd, const struct sockaddr_in *dst, uint8_t opcode,
                         uint16_t seq, uint32_t session_token,
                         const void *payload, size_t payload_len) {
    uint8_t buf[MAX_UDP_PACKET];
    udp_header_t hdr;

    hdr.magic = (uint8_t)UDP_MAGIC;
    hdr.opcode = opcode;
    hdr.seq = htons(seq);
    hdr.session_token = htonl(session_token);

    memcpy(buf, &hdr, UDP_HEADER_LEN);
    if (payload_len > 0) {
        memcpy(buf + UDP_HEADER_LEN, payload, payload_len);
    }
    /* UDP: gói mất hoặc bộ đệm đầy thì bỏ qua, tick sau gửi snapshot mới */
    sendto(udp_fd, buf, UDP_HEADER_LEN + payload_len, 0,
           (const struct sockaddr *)dst, sizeof(*dst));
}
