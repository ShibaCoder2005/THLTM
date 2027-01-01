/*
 * matchmaking.c - Ghép trận tự động theo điểm Elo không cấp phát động (B5)
 */

#include "matchmaking.h"

#include <stdlib.h>
#include <string.h>

#include "room.h"
#include "utils.h"

void mm_init(mm_queue_t *q) {
    memset(q, 0, sizeof(*q));
}

int32_t mm_allowed_diff(uint64_t wait_ms) {
    uint64_t wait_sec = wait_ms / 1000ULL;
    uint64_t diff = (uint64_t)MM_BASE_ELO_DIFF + wait_sec * (uint64_t)MM_EXPAND_PER_SEC;
    if (diff > (uint64_t)MM_MAX_ELO_DIFF) {
        return MM_MAX_ELO_DIFF;
    }
    return (int32_t)diff;
}

uint8_t mm_enqueue(mm_queue_t *q, uint32_t user_id, int32_t elo,
                   const char *username, uint8_t map_pref,
                   uint8_t mode_flags, uint64_t now_ms) {
    size_t i;
    size_t free_idx = MAX_ONLINE_USERS;

    if (map_pref != MM_MAP_ANY &&
        map_pref != MAP_ARENA_CLASSIC &&
        map_pref != MAP_VOLCANO_LAVA) {
        return STATUS_ERR_INVALID;
    }
    if ((mode_flags & ~ROOM_ALLOWED_MODE_MASK) != 0u) {
        return STATUS_ERR_INVALID;
    }

    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        if (q->entries[i].active) {
            if (q->entries[i].user_id == user_id) {
                return STATUS_ERR_BAD_STATE;
            }
        } else if (free_idx == MAX_ONLINE_USERS) {
            free_idx = i;
        }
    }
    if (free_idx == MAX_ONLINE_USERS) {
        return STATUS_ERR_ROOM_FULL;
    }

    memset(&q->entries[free_idx], 0, sizeof(q->entries[free_idx]));
    q->entries[free_idx].active = 1u;
    q->entries[free_idx].user_id = user_id;
    q->entries[free_idx].elo = elo;
    q->entries[free_idx].map_pref = map_pref;
    q->entries[free_idx].mode_flags = mode_flags;
    q->entries[free_idx].joined_ms = now_ms;
    util_copy_str(q->entries[free_idx].username,
                  sizeof(q->entries[free_idx].username), username);
    return STATUS_OK;
}

int mm_remove(mm_queue_t *q, uint32_t user_id) {
    size_t i;
    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        if (q->entries[i].active && q->entries[i].user_id == user_id) {
            memset(&q->entries[i], 0, sizeof(q->entries[i]));
            return 1;
        }
    }
    return 0;
}

int mm_try_match(mm_queue_t *q, uint64_t now_ms, mm_pair_t *out_pair) {
    size_t i, j;
    size_t best_i = MAX_ONLINE_USERS;
    size_t best_j = MAX_ONLINE_USERS;
    int32_t best_diff = INT32_MAX;

    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        uint64_t wait_i;
        int32_t allow_i;

        if (!q->entries[i].active) {
            continue;
        }
        wait_i = (now_ms > q->entries[i].joined_ms) ? (now_ms - q->entries[i].joined_ms) : 0ULL;
        allow_i = mm_allowed_diff(wait_i);

        for (j = i + 1u; j < MAX_ONLINE_USERS; j++) {
            uint64_t wait_j;
            int32_t allow_j;
            int32_t allow;
            int32_t diff;

            if (!q->entries[j].active) {
                continue;
            }
            wait_j = (now_ms > q->entries[j].joined_ms) ? (now_ms - q->entries[j].joined_ms) : 0ULL;
            allow_j = mm_allowed_diff(wait_j);
            allow = (allow_i > allow_j) ? allow_i : allow_j;

            diff = q->entries[i].elo - q->entries[j].elo;
            if (diff < 0) {
                diff = -diff;
            }
            if (diff <= allow && diff < best_diff) {
                best_diff = diff;
                best_i = i;
                best_j = j;
            }
        }
    }

    if (best_i == MAX_ONLINE_USERS || best_j == MAX_ONLINE_USERS) {
        return 0;
    }

    memset(out_pair, 0, sizeof(*out_pair));
    out_pair->a = q->entries[best_i];
    out_pair->b = q->entries[best_j];
    if (out_pair->a.map_pref != MM_MAP_ANY) {
        out_pair->resolved_map_id = out_pair->a.map_pref;
    } else if (out_pair->b.map_pref != MM_MAP_ANY) {
        out_pair->resolved_map_id = out_pair->b.map_pref;
    } else {
        out_pair->resolved_map_id = (uint8_t)MAP_ARENA_CLASSIC;
    }
    out_pair->resolved_mode_flags = (uint8_t)(out_pair->a.mode_flags & out_pair->b.mode_flags);

    memset(&q->entries[best_i], 0, sizeof(q->entries[best_i]));
    memset(&q->entries[best_j], 0, sizeof(q->entries[best_j]));
    return 1;
}
