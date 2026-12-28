#ifndef THLTM_DB_H
#define THLTM_DB_H

/*
 * db.h - Lưu tài khoản bằng SQLite3 (STT 3, 4). Kết quả trận và bảng xếp hạng ở elo.h.
 *
 *   File mặc định: data/bkpvp.db (tự tạo bảng khi server khởi động)
 *
 *    ┌──────────────────────┐              ┌───────────────────────────────┐
 *    │ users                │              │ matches                       │
 *    ├──────────────────────┤              ├───────────────────────────────┤
 *    │ id            PK     │◀──────┬──────│ p1_id, p2_id         FK       │
 *    │ username      UNIQUE │       └──────│ winner_id   FK (NULL = hoà)   │
 *    │ password_hash        │              │ p1_hp, p2_hp                  │
 *    │ elo_rating    =1000  │              │ map_id, mode_flags            │
 *    │ wins, losses         │              │ end_reason                    │
 *    │ created_at           │              │ p1_elo_delta, p2_elo_delta    │
 *    └──────────────────────┘              │ played_at                     │
 *                                          └───────────────────────────────┘
 *
 * Hàm khai báo (cài đặt ở db.c)
 *
 *   db_open           mở file SQLite, tạo bảng nếu chưa có
 *   db_register_user  thêm tài khoản mới, báo lỗi nếu trùng tên
 *   db_login_user     so khớp username và hash, trả hồ sơ người chơi
 */

#include <sqlite3.h>
#include <stdint.h>

#include "protocol.h"

typedef struct {
    uint32_t id;
    char     username[MAX_USERNAME_LEN];
    int32_t  elo;
    uint32_t wins;
    uint32_t losses;
} db_user_t;

/* Mở CSDL và tạo bảng users/matches nếu chưa có. Trả 0 nếu OK, -1 nếu lỗi.
 * Đóng bằng sqlite3_close(). */
int db_open(sqlite3 **db, const char *db_path);

/* Username: 3..20 ký tự [A-Za-z0-9_]; password_hash: SHA-256 hex chữ thường 64 ký tự.
 * Trả về mã STATUS_*. */
uint8_t db_register_user(sqlite3 *db, const char *username, const char *password_hash);
uint8_t db_login_user(sqlite3 *db, const char *username, const char *password_hash,
                      db_user_t *out_user);

#endif /* THLTM_DB_H */
