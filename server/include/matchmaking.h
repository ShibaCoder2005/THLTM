#ifndef THLTM_MATCHMAKING_H
#define THLTM_MATCHMAKING_H

/*
 * matchmaking.h - Hàng đợi ghép trận tự động theo Elo (B5)
 *
 * Dùng mảng tĩnh cố định (MAX_ONLINE_USERS = 64, không malloc).
 * Biên độ Elo tự nới rộng theo thời gian chờ:
 *    allowed_diff(t) = min(500, 100 + 25 * t_sec)
 * Hai người (i, j) được ghép khi |elo_i - elo_j| <= max(allowed_i, allowed_j),
 * ưu tiên cặp có |elo_i - elo_j| nhỏ nhất.
 */

#include <stdint.h>

#include "protocol.h"

#define MM_BASE_ELO_DIFF    100
#define MM_EXPAND_PER_SEC   25
#define MM_MAX_ELO_DIFF     500
#define MM_MAP_ANY          0xFFu

typedef struct {
    uint8_t  active;
    uint32_t user_id;
    int32_t  elo;
    uint8_t  map_pref;      /* MAP_ARENA_CLASSIC / MAP_VOLCANO_LAVA / MM_MAP_ANY */
    uint8_t  mode_flags;
    uint64_t joined_ms;
    char     username[MAX_USERNAME_LEN];
} mm_entry_t;

typedef struct {
    mm_entry_t a;
    mm_entry_t b;
    uint8_t    resolved_map_id;
    uint8_t    resolved_mode_flags;
} mm_pair_t;

typedef struct {
    mm_entry_t entries[MAX_ONLINE_USERS];
} mm_queue_t;

void    mm_init(mm_queue_t *q);
int32_t mm_allowed_diff(uint64_t wait_ms);
uint8_t mm_enqueue(mm_queue_t *q, uint32_t user_id, int32_t elo,
                   const char *username, uint8_t map_pref,
                   uint8_t mode_flags, uint64_t now_ms);
int     mm_remove(mm_queue_t *q, uint32_t user_id);
int     mm_try_match(mm_queue_t *q, uint64_t now_ms, mm_pair_t *out_pair);

#endif /* THLTM_MATCHMAKING_H */
