/*
 * rate_limit.c - Bộ giới hạn tần suất Token Bucket không cấp phát động (B3)
 */

#include "rate_limit.h"

#include <arpa/inet.h>
#include <string.h>

void tb_init(token_bucket_t *tb, uint32_t refill_per_sec, uint32_t burst, uint64_t now_ms) {
    tb->refill_per_sec = refill_per_sec;
    tb->capacity_milli = (uint64_t)burst * 1000ULL;
    tb->tokens_milli = tb->capacity_milli;
    tb->last_ms = now_ms;
}

int tb_take(token_bucket_t *tb, uint64_t now_ms) {
    if (now_ms > tb->last_ms) {
        uint64_t dt_ms = now_ms - tb->last_ms;
        uint64_t add = dt_ms * (uint64_t)tb->refill_per_sec;
        tb->last_ms = now_ms;
        if (add >= tb->capacity_milli || tb->tokens_milli >= tb->capacity_milli - add) {
            tb->tokens_milli = tb->capacity_milli;
        } else {
            tb->tokens_milli += add;
        }
    }
    if (tb->tokens_milli >= 1000ULL) {
        tb->tokens_milli -= 1000ULL;
        return 1;
    }
    return 0;
}

rate_config_t rate_config_default(void) {
    rate_config_t c;
    memset(&c, 0, sizeof(c));
    c.max_per_ip = 16u;
    c.max_tcp_fps = 60u;
    c.max_tcp_burst = 90u;
    c.max_chat_mps = 3u;
    c.max_chat_burst = 5u;
    c.max_udp_pps = 150u;
    c.max_udp_burst = 200u;
    c.max_disc_pps = 5u;
    c.max_disc_burst = 10u;
    c.trust_loopback = 1u;
    return c;
}

void rate_limiter_init(rate_limiter_t *rl, const rate_config_t *cfg) {
    memset(rl, 0, sizeof(*rl));
    if (cfg != NULL) {
        rl->cfg = *cfg;
    } else {
        rl->cfg = rate_config_default();
    }
}

int rate_is_loopback_net(uint32_t ip_net) {
    uint32_t ip_host = ntohl(ip_net);
    return ((ip_host >> 24) == 127u) ? 1 : 0;
}

int rate_is_exempt(const rate_limiter_t *rl, uint32_t ip_net) {
    return (rl->cfg.trust_loopback && rate_is_loopback_net(ip_net)) ? 1 : 0;
}

static ip_rate_entry_t *find_entry(rate_limiter_t *rl, uint32_t ip_net) {
    size_t i;
    for (i = 0; i < RATE_MAX_TRACKED_IPS; i++) {
        if (rl->entries[i].active && rl->entries[i].ip_net == ip_net) {
            return &rl->entries[i];
        }
    }
    return NULL;
}

static ip_rate_entry_t *get_or_alloc_entry(rate_limiter_t *rl, uint32_t ip_net, uint64_t now_ms) {
    ip_rate_entry_t *e = find_entry(rl, ip_net);
    size_t i;
    size_t free_idx = RATE_MAX_TRACKED_IPS;
    size_t lru_idx = RATE_MAX_TRACKED_IPS;
    uint64_t lru_ts = UINT64_MAX;

    if (e != NULL) {
        e->last_seen_ms = now_ms;
        return e;
    }

    for (i = 0; i < RATE_MAX_TRACKED_IPS; i++) {
        if (!rl->entries[i].active) {
            free_idx = i;
            break;
        }
        if (rl->entries[i].conn_count == 0u && rl->entries[i].last_seen_ms < lru_ts) {
            lru_ts = rl->entries[i].last_seen_ms;
            lru_idx = i;
        }
    }

    if (free_idx < RATE_MAX_TRACKED_IPS) {
        e = &rl->entries[free_idx];
    } else if (lru_idx < RATE_MAX_TRACKED_IPS) {
        e = &rl->entries[lru_idx];
    } else {
        return NULL;
    }

    memset(e, 0, sizeof(*e));
    e->active = 1u;
    e->ip_net = ip_net;
    e->last_seen_ms = now_ms;
    tb_init(&e->udp_bucket, rl->cfg.max_udp_pps, rl->cfg.max_udp_burst, now_ms);
    tb_init(&e->disc_bucket, rl->cfg.max_disc_pps, rl->cfg.max_disc_burst, now_ms);
    return e;
}

int rate_on_tcp_connect(rate_limiter_t *rl, uint32_t ip_net, uint64_t now_ms) {
    ip_rate_entry_t *e;

    if (rate_is_exempt(rl, ip_net)) {
        return 1;
    }
    e = get_or_alloc_entry(rl, ip_net, now_ms);
    if (e == NULL) {
        rl->total_conn_rejected++;
        return 0;
    }
    if (rl->cfg.max_per_ip > 0u && e->conn_count >= rl->cfg.max_per_ip) {
        e->drop_count++;
        rl->total_conn_rejected++;
        return 0;
    }
    e->conn_count++;
    return 1;
}

void rate_on_tcp_disconnect(rate_limiter_t *rl, uint32_t ip_net) {
    ip_rate_entry_t *e = find_entry(rl, ip_net);
    if (e != NULL && e->conn_count > 0u) {
        e->conn_count--;
    }
}

int rate_allow_udp(rate_limiter_t *rl, uint32_t ip_net, uint64_t now_ms) {
    ip_rate_entry_t *e;

    if (rate_is_exempt(rl, ip_net)) {
        return 1;
    }
    e = get_or_alloc_entry(rl, ip_net, now_ms);
    if (e == NULL) {
        rl->total_udp_dropped++;
        return 0;
    }
    if (tb_take(&e->udp_bucket, now_ms)) {
        return 1;
    }
    e->drop_count++;
    rl->total_udp_dropped++;
    return 0;
}

int rate_allow_discovery(rate_limiter_t *rl, uint32_t ip_net, uint64_t now_ms) {
    ip_rate_entry_t *e;

    if (rate_is_exempt(rl, ip_net)) {
        return 1;
    }
    e = get_or_alloc_entry(rl, ip_net, now_ms);
    if (e == NULL) {
        rl->total_disc_dropped++;
        return 0;
    }
    if (tb_take(&e->disc_bucket, now_ms)) {
        return 1;
    }
    e->drop_count++;
    rl->total_disc_dropped++;
    return 0;
}
