#ifndef THLTM_ELO_H
#define THLTM_ELO_H

/*
 * elo.h - Điểm Elo, lịch sử trận, bảng xếp hạng (STT 11, 12)
 *
 *   Công thức (K = 32, khởi điểm 1000, không âm):
 *
 *       E1   = 1 / (1 + 10^((R2 - R1) / 400))        xác suất P1 thắng theo lý thuyết
 *       R1'  = R1 + K x (S1 - E1)                    S1 = 1 thắng, 0.5 hoà, 0 thua
 *
 *   Ví dụ 1000 gặp 1000:  E1 = 0.5  →  thắng +16 (1016), thua -16 (984), hoà 0.
 *   Thắng người mạnh hơn được nhiều điểm hơn.
 *
 * Hàm khai báo (cài đặt ở elo.c)
 *
 *   Công thức
 *     elo_expected_score      xác suất thắng lý thuyết của một bên
 *     elo_calculate           tính Elo mới và mức tăng giảm của cả hai
 *     elo_pack_update         đóng gói ELO_UPDATE (big-endian)
 *
 *   SQLite
 *     elo_db_record_match     ghi trận và cập nhật Elo hai người trong một transaction
 *     elo_db_get_leaderboard  lấy Top N cho bảng xếp hạng
 */

#include <sqlite3.h>
#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

typedef struct {
    uint32_t p1_id;
    uint32_t p2_id;
    uint32_t winner_id;   /* 0 nếu hoà */
    uint8_t  p1_hp;
    uint8_t  p2_hp;
    uint8_t  map_id;
    uint8_t  mode_flags;
    uint8_t  end_reason;  /* END_REASON_* */
} elo_match_record_t;

/* Toán học Elo thuần C99 */
double      elo_expected_score(int rating_a, int rating_b);
void        elo_calculate(int r1, int r2, double score1,
                          int *out_new_r1, int *out_new_r2,
                          int *out_delta1, int *out_delta2);
void        elo_pack_update(int32_t old_elo, int32_t new_elo, int32_t delta,
                            tcp_elo_update_t *out_net);

/*
 * Ghi nhận kết quả trận đấu và cập nhật Elo cho cả 2 người chơi trong 1 transaction.
 * out_p1_host / out_p2_host: nhận old_elo, new_elo, delta theo host byte order.
 * Trả về 0 nếu thành công, -1 nếu lỗi.
 */
int elo_db_record_match(sqlite3 *db,
                        const elo_match_record_t *rec,
                        tcp_elo_update_t *out_p1_host,
                        tcp_elo_update_t *out_p2_host);

/*
 * Lấy bảng xếp hạng Top N (đã big-endian, sẵn sàng gửi qua OP_TCP_LEADERBOARD_RESP).
 * Trả về 0 nếu thành công, -1 nếu lỗi.
 */
int elo_db_get_leaderboard(sqlite3 *db,
                           tcp_leaderboard_entry_t *out_net,
                           size_t max_items,
                           size_t *out_count);
#endif /* THLTM_ELO_H */
