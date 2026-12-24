#include "net_udp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "net_tcp.h"

int net_udp_bind(uint16_t port) {
    int fd;
    int reuse = 1;
    struct sockaddr_in addr;

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        return -1;
    }
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    if (net_set_nonblocking(fd) != 0) {
        close(fd);
        return -1;
    }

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

int net_udp_send_packet(int udp_fd,
                        const struct sockaddr_in *dst,
                        uint8_t opcode,
                        uint16_t seq,
                        uint32_t session_token,
                        const void *payload,
                        size_t payload_len) {
    uint8_t buf[MAX_UDP_PACKET];
    udp_header_t hdr;
    size_t total_len;
    ssize_t sent;

    if (udp_fd < 0 || dst == NULL) {
        return -1;
    }
    if (payload_len > 0 && payload == NULL) {
        return -1;
    }
    total_len = (size_t)UDP_HEADER_LEN + payload_len;
    if (total_len > MAX_UDP_PACKET) {
        return -1;
    }

    hdr.magic = (uint8_t)UDP_MAGIC;
    hdr.opcode = opcode;
    hdr.seq = htons(seq);
    hdr.session_token = htonl(session_token);

    memcpy(buf, &hdr, UDP_HEADER_LEN);
    if (payload_len > 0) {
        memcpy(buf + UDP_HEADER_LEN, payload, payload_len);
    }

    sent = sendto(udp_fd, buf, total_len, 0,
                  (const struct sockaddr *)dst, sizeof(*dst));
    if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        return 0;
    }
    return (sent == (ssize_t)total_len) ? 0 : -1;
}

int net_udp_send_pong(int udp_fd,
                      const struct sockaddr_in *dst,
                      uint16_t seq,
                      uint32_t session_token,
                      const udp_ping_pkt_t *ping_raw) {
    if (ping_raw == NULL) {
        return -1;
    }
    return net_udp_send_packet(udp_fd, dst, OP_UDP_PONG, seq, session_token,
                               ping_raw, sizeof(*ping_raw));
}

int net_udp_send_handshake_ack(int udp_fd,
                               const struct sockaddr_in *dst,
                               uint16_t seq,
                               uint32_t session_token) {
    return net_udp_send_packet(udp_fd, dst, OP_UDP_HANDSHAKE_ACK, seq,
                               session_token, NULL, 0);
}
