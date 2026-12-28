/*
 * elo.c - Công thức Elo, ghi trận, bảng xếp hạng
 *
 * Ghi một trận (elo_db_record_match)
 *
 *    đọc Elo 2 người ─▶ tính Elo mới
 *         │
 *         ▼
 *    ┌─ BEGIN IMMEDIATE ──────────────┐
 *    │ UPDATE users (P1)              │   lỗi ở bất kỳ dòng nào
 *    │ UPDATE users (P2)              │   ─▶ ROLLBACK, không ghi gì
 *    │ INSERT INTO matches            │
 *    └─ COMMIT ───────────────────────┘
 *
 * Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *   Công thức
 *     + elo_expected_score      xác suất thắng lý thuyết của một bên
 *     + elo_calculate           tính Elo mới và mức tăng giảm của cả hai
 *     + elo_pack_update         đóng gói ELO_UPDATE (big-endian)
 *
 *   SQLite
 *     - query_user_elo          đọc Elo hiện tại của một người
 *     + elo_db_record_match     ghi trận và cập nhật Elo hai người trong một transaction
 *     + elo_db_get_leaderboard  lấy Top N cho bảng xếp hạng
 */

#include "elo.h"

#include <arpa/inet.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "utils.h"

/* ══════════════════════════════════════════════════════════════════════════
 *  [1] TOÁN ELO (không đụng CSDL, dễ unit test)
 * ══════════════════════════════════════════════════════════════════════════ */

double elo_expected_score(int rating_a, int rating_b) {
    return 1.0 / (1.0 + pow(10.0, (double)(rating_b - rating_a) / 400.0));
}

/* score1: 1 = P1 thắng, 0.5 = hoà, 0 = P1 thua. Điểm không xuống dưới 0. */
void elo_calculate(int r1, int r2, double score1,
                   int *out_new_r1, int *out_new_r2,
                   int *out_delta1, int *out_delta2) {
    double e1 = elo_expected_score(r1, r2);
    int new1 = (int)lround((double)r1 + (double)ELO_K_FACTOR * (score1 - e1));
    int new2 = (int)lround((double)r2 + (double)ELO_K_FACTOR * (e1 - score1));

    *out_new_r1 = (new1 < 0) ? 0 : new1;
    *out_new_r2 = (new2 < 0) ? 0 : new2;
    *out_delta1 = *out_new_r1 - r1;
    *out_delta2 = *out_new_r2 - r2;
}

void elo_pack_update(int32_t old_elo, int32_t new_elo, int32_t delta,
                     tcp_elo_update_t *out_net) {
    out_net->old_elo = (int32_t)htonl((uint32_t)old_elo);
    out_net->new_elo = (int32_t)htonl((uint32_t)new_elo);
    out_net->delta   = (int32_t)htonl((uint32_t)delta);
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [2] CSDL
 * ══════════════════════════════════════════════════════════════════════════ */

static int query_user_elo(sqlite3 *db, uint32_t user_id, int *out_elo) {
    sqlite3_stmt *stmt = NULL;
    int found;

    if (sqlite3_prepare_v2(db, "SELECT elo_rating FROM users WHERE id = ?;", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)user_id);
    found = (sqlite3_step(stmt) == SQLITE_ROW);
    if (found) {
        *out_elo = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return found ? 0 : -1;
}

int elo_db_record_match(sqlite3 *db, const elo_match_record_t *rec,
                        tcp_elo_update_t *out_p1_host, tcp_elo_update_t *out_p2_host) {
    int r1, r2, new1, new2, d1, d2;
    int p1_win = (rec->winner_id == rec->p1_id);
    int p2_win = (rec->winner_id == rec->p2_id);
    char sql[768];

    if (query_user_elo(db, rec->p1_id, &r1) != 0 || query_user_elo(db, rec->p2_id, &r2) != 0) {
        return -1;
    }
    elo_calculate(r1, r2, p1_win ? 1.0 : (p2_win ? 0.0 : 0.5), &new1, &new2, &d1, &d2);

    /* Toàn bộ tham số là số nguyên nên ghép chuỗi SQL trực tiếp; NULLIF: hoà -> winner_id NULL */
    snprintf(sql, sizeof(sql),
             "BEGIN IMMEDIATE;"
             "UPDATE users SET elo_rating = %d, wins = wins + %d, losses = losses + %d WHERE id = %u;"
             "UPDATE users SET elo_rating = %d, wins = wins + %d, losses = losses + %d WHERE id = %u;"
             "INSERT INTO matches (p1_id, p2_id, winner_id, p1_hp, p2_hp, map_id, mode_flags,"
             " end_reason, p1_elo_delta, p2_elo_delta)"
             " VALUES (%u, %u, NULLIF(%u, 0), %u, %u, %u, %u, %u, %d, %d);"
             "COMMIT;",
             new1, p1_win, p2_win, (unsigned)rec->p1_id,
             new2, p2_win, p1_win, (unsigned)rec->p2_id,
             (unsigned)rec->p1_id, (unsigned)rec->p2_id, (unsigned)rec->winner_id,
             (unsigned)rec->p1_hp, (unsigned)rec->p2_hp, (unsigned)rec->map_id,
             (unsigned)rec->mode_flags, (unsigned)rec->end_reason, d1, d2);
    if (sqlite3_exec(db, sql, NULL, NULL, NULL) != SQLITE_OK) {
        sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
        return -1;
    }

    out_p1_host->old_elo = r1;
    out_p1_host->new_elo = new1;
    out_p1_host->delta   = d1;
    out_p2_host->old_elo = r2;
    out_p2_host->new_elo = new2;
    out_p2_host->delta   = d2;
    return 0;
}

/* Top N theo Elo, bằng điểm thì xét số trận thắng. Kết quả đã ở big-endian. */
int elo_db_get_leaderboard(sqlite3 *db, tcp_leaderboard_entry_t *out_net,
                           size_t max_items, size_t *out_count) {
    sqlite3_stmt *stmt = NULL;

    *out_count = 0;
    if (sqlite3_prepare_v2(db, "SELECT id, elo_rating, wins, losses, username "
                               "FROM users ORDER BY elo_rating DESC, wins DESC LIMIT ?;",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_int(stmt, 1, (int)max_items);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        tcp_leaderboard_entry_t *e = &out_net[(*out_count)++];

        memset(e, 0, sizeof(*e));
        e->user_id = htonl((uint32_t)sqlite3_column_int64(stmt, 0));
        e->elo     = (int32_t)htonl((uint32_t)sqlite3_column_int(stmt, 1));
        e->wins    = htonl((uint32_t)sqlite3_column_int(stmt, 2));
        e->losses  = htonl((uint32_t)sqlite3_column_int(stmt, 3));
        util_copy_str(e->username, sizeof(e->username), (const char *)sqlite3_column_text(stmt, 4));
    }
    sqlite3_finalize(stmt);
    return 0;
}
