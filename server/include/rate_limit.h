#ifndef THLTM_RATE_LIMIT_H
#define THLTM_RATE_LIMIT_H

/*
 * rate_limit.h - Chống Flood / Giới hạn tần suất TCP & UDP (B3)
 *
 * Dùng thuật toán Token Bucket với mảng tĩnh cố định (không cấp phát động).
 * Đơn vị bên trong dùng milli-token để tránh sai số số thực (float).
 *
 *   - Giới hạn số kết nối TCP đồng thời trên cùng 1 IP (--max-per-ip)
 *   - Giới hạn tần suất frame TCP mỗi phiên          (--max-tcp-fps)
 *   - Giới hạn tần suất chat mỗi phiên               (--max-chat-mps)
 *   - Giới hạn gói UDP mỗi IP                        (--max-udp-pps)
 *   - Giới hạn gói LAN discovery mỗi IP              (mặc định 5 pps)
 *   - Cờ --trust-loopback (mặc định 1): miễn trừ 127.0.0.1 để không ảnh hưởng
 *     các kịch bản kiểm thử loopback 21 tài khoản / 35 tin chat liên tiếp.
 */

#include <stdint.h>

#define RATE_MAX_TRACKED_IPS  64u

typedef struct {
    uint64_t tokens_milli;
    uint64_t capacity_milli;
    uint32_t refill_per_sec;
    uint64_t last_ms;
} token_bucket_t;

typedef struct {
    uint32_t max_per_ip;
    uint32_t max_tcp_fps;
    uint32_t max_tcp_burst;
    uint32_t max_chat_mps;
    uint32_t max_chat_burst;
    uint32_t max_udp_pps;
    uint32_t max_udp_burst;
    uint32_t max_disc_pps;
    uint32_t max_disc_burst;
    uint8_t  trust_loopback;
} rate_config_t;

typedef struct {
    uint8_t        active;
    uint32_t       ip_net;         /* IPv4 nguồn (network byte order) */
    uint32_t       conn_count;
    uint32_t       drop_count;
    uint64_t       last_seen_ms;
    token_bucket_t udp_bucket;
    token_bucket_t disc_bucket;
} ip_rate_entry_t;

typedef struct {
    rate_config_t   cfg;
    ip_rate_entry_t entries[RATE_MAX_TRACKED_IPS];
    uint64_t        total_conn_rejected;
    uint64_t        total_tcp_rejected;
    uint64_t        total_udp_dropped;
    uint64_t        total_disc_dropped;
} rate_limiter_t;

void tb_init(token_bucket_t *tb, uint32_t refill_per_sec, uint32_t burst, uint64_t now_ms);
int  tb_take(token_bucket_t *tb, uint64_t now_ms);

rate_config_t rate_config_default(void);
void          rate_limiter_init(rate_limiter_t *rl, const rate_config_t *cfg);
int           rate_is_loopback_net(uint32_t ip_net);
int           rate_is_exempt(const rate_limiter_t *rl, uint32_t ip_net);

int  rate_on_tcp_connect(rate_limiter_t *rl, uint32_t ip_net, uint64_t now_ms);
void rate_on_tcp_disconnect(rate_limiter_t *rl, uint32_t ip_net);
int  rate_allow_udp(rate_limiter_t *rl, uint32_t ip_net, uint64_t now_ms);
int  rate_allow_discovery(rate_limiter_t *rl, uint32_t ip_net, uint64_t now_ms);

#endif /* THLTM_RATE_LIMIT_H */
