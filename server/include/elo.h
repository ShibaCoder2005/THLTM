#ifndef THLTM_ELO_H
#define THLTM_ELO_H

/*
 * elo.h - Tinh diem Elo & luu lich su tran dau SQLite3 (STT 11)
 *
 *   - Cong thuc Elo chuan: K = ELO_K_FACTOR (32), diem mac dinh 1000, san toi thieu 0
 *   - Cap nhat DB SQLite3 trong transaction (BEGIN IMMEDIATE ... COMMIT / ROLLBACK)
 *   - Truy van Top 10 Leaderboard (ORDER BY elo_rating DESC, wins DESC)
 *
 * Ghi chu: Phan SQLite3 duoc kich hoat tu dong khi Makefile phat hien /usr/include/sqlite3.h
 * (-DHAVE_SQLITE3 -lsqlite3). Phan toan hoc Elo luon hoat dong doc lap.
 */

#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

#ifdef HAVE_SQLITE3
#include <sqlite3.h>
#endif

typedef struct {
    uint32_t p1_id;
    uint32_t p2_id;
    uint32_t winner_id;   /* 0 neu hoa */
    uint8_t  p1_hp;
    uint8_t  p2_hp;
    uint8_t  map_id;
    uint8_t  mode_flags;
    uint8_t  end_reason;  /* END_REASON_* */
} elo_match_record_t;

/* Toan hoc Elo thuan C99 */
double      elo_expected_score(int rating_a, int rating_b);
void        elo_calculate(int r1, int r2, double score1,
                          int *out_new_r1, int *out_new_r2,
                          int *out_delta1, int *out_delta2);
const char *elo_rank_tier(int rating);
void        elo_pack_update(int32_t old_elo, int32_t new_elo, int32_t delta,
                            tcp_elo_update_t *out_net);

#ifdef HAVE_SQLITE3
/* Thuc thi schema.sql tren ket noi sqlite3 da mo */
int elo_db_exec_schema(sqlite3 *db, const char *schema_path);

/*
 * Ghi nhan ket qua tran dau va cap nhat Elo cho ca 2 nguoi choi trong 1 transaction.
 * out_p1_host / out_p2_host (tuy chon): nhan old_elo, new_elo, delta theo host byte order.
 * Tra ve 0 neu thanh cong, -1 neu loi.
 */
int elo_db_record_match(sqlite3 *db,
                        const elo_match_record_t *rec,
                        tcp_elo_update_t *out_p1_host,
                        tcp_elo_update_t *out_p2_host);

/*
 * Lay bang xep hang Top N (big-endian san sang gui qua OP_TCP_LEADERBOARD_RESP).
 * Tra ve 0 neu thanh cong, -1 neu loi.
 */
int elo_db_get_leaderboard(sqlite3 *db,
                           tcp_leaderboard_entry_t *out_net,
                           size_t max_items,
                           size_t *out_count);
#endif /* HAVE_SQLITE3 */

#endif /* THLTM_ELO_H */
