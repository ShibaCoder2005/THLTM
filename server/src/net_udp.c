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
    /* UDP: goi mat hoac bo dem day thi bo qua, tick sau gui snapshot moi */
    sendto(udp_fd, buf, UDP_HEADER_LEN + payload_len, 0,
           (const struct sockaddr *)dst, sizeof(*dst));
}
