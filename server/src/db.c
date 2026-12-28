/*
 * db.c - Tài khoản trong SQLite3
 *
 *    main.c ─▶ db_open          (mở file, tạo bảng)
 *    auth.c ─▶ db_register_user / db_login_user
 *              valid_credentials ─▶ câu lệnh có tham số "?" (chống SQL injection)
 *
 * Sơ đồ bảng: xem db.h.
 *
 * Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *   - valid_credentials  kiểm tra dạng username và hash trước khi đụng tới CSDL
 *   + db_open            mở file SQLite, tạo bảng nếu chưa có
 *   + db_register_user   thêm tài khoản mới, báo lỗi nếu trùng tên
 *   + db_login_user      so khớp username và hash, trả hồ sơ người chơi
 */

#include "db.h"

#include <string.h>

#include "utils.h"

/* ══════════════════════════════════════════════════════════════════════════
 *  [1] SCHEMA (chạy mỗi lần khởi động, IF NOT EXISTS nên an toàn)
 * ══════════════════════════════════════════════════════════════════════════ */

static const char *SCHEMA_SQL =
    "PRAGMA foreign_keys = ON;"
    "CREATE TABLE IF NOT EXISTS users ("
    "  id            INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  username      TEXT    NOT NULL UNIQUE,"
    "  password_hash TEXT    NOT NULL,"             /* SHA-256 hex chữ thường (64 ký tự) */
    "  elo_rating    INTEGER NOT NULL DEFAULT 1000,"
    "  wins          INTEGER NOT NULL DEFAULT 0,"
    "  losses        INTEGER NOT NULL DEFAULT 0,"
    "  created_at    INTEGER NOT NULL DEFAULT (strftime('%s', 'now')));"
    "CREATE TABLE IF NOT EXISTS matches ("
    "  id            INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  p1_id         INTEGER NOT NULL REFERENCES users(id),"
    "  p2_id         INTEGER NOT NULL REFERENCES users(id),"
    "  winner_id     INTEGER REFERENCES users(id)," /* NULL nếu hoà */
    "  p1_hp         INTEGER NOT NULL,"
    "  p2_hp         INTEGER NOT NULL,"
    "  map_id        INTEGER NOT NULL,"             /* MAP_* */
    "  mode_flags    INTEGER NOT NULL,"             /* Bitmask MODE_* */
    "  end_reason    INTEGER NOT NULL,"             /* END_REASON_* */
    "  p1_elo_delta  INTEGER NOT NULL,"
    "  p2_elo_delta  INTEGER NOT NULL,"
    "  played_at     INTEGER NOT NULL DEFAULT (strftime('%s', 'now')));"
    "CREATE INDEX IF NOT EXISTS idx_users_elo ON users(elo_rating DESC, wins DESC);"
    "CREATE INDEX IF NOT EXISTS idx_matches_played_at ON matches(played_at DESC);";

/* ══════════════════════════════════════════════════════════════════════════
 *  [2] ĐĂNG KÝ / ĐĂNG NHẬP
 * ══════════════════════════════════════════════════════════════════════════ */

/*
 * username : 3..20 ký tự [A-Za-z0-9_]
 * password : đúng 64 ký tự hex thường (SHA-256 do client băm)
 */
static int valid_credentials(const char *username, const char *password_hash) {
    size_t len = strlen(username);

    return len >= MIN_USERNAME_CHARS && len <= MAX_USERNAME_CHARS &&
           strspn(username, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") == len &&
           strlen(password_hash) == PASSWORD_HASH_LEN &&
           strspn(password_hash, "0123456789abcdef") == PASSWORD_HASH_LEN;
}

int db_open(sqlite3 **db, const char *db_path) {
    if (sqlite3_open(db_path, db) != SQLITE_OK ||
        sqlite3_exec(*db, SCHEMA_SQL, NULL, NULL, NULL) != SQLITE_OK) {
        sqlite3_close(*db);
        *db = NULL;
        return -1;
    }
    return 0;
}

/* Trùng username ─▶ ràng buộc UNIQUE báo lỗi ─▶ STATUS_ERR_EXISTS */
uint8_t db_register_user(sqlite3 *db, const char *username, const char *password_hash) {
    sqlite3_stmt *stmt = NULL;
    int rc;

    if (!valid_credentials(username, password_hash)) {
        return STATUS_ERR_INVALID;
    }
    if (sqlite3_prepare_v2(db, "INSERT INTO users (username, password_hash) VALUES (?, ?);",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return STATUS_ERR_INTERNAL;
    }
    sqlite3_bind_text(stmt, 1, username, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, password_hash, -1, SQLITE_STATIC);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (rc == SQLITE_CONSTRAINT) {
        return STATUS_ERR_EXISTS;
    }
    return (rc == SQLITE_DONE) ? STATUS_OK : STATUS_ERR_INTERNAL;
}

/* Tìm dòng khớp cả username lẫn hash; không thấy ─▶ STATUS_ERR_AUTH */
uint8_t db_login_user(sqlite3 *db, const char *username, const char *password_hash,
                      db_user_t *out_user) {
    sqlite3_stmt *stmt = NULL;
    uint8_t status = STATUS_ERR_AUTH;

    if (!valid_credentials(username, password_hash)) {
        return STATUS_ERR_INVALID;
    }
    if (sqlite3_prepare_v2(db, "SELECT id, elo_rating, wins, losses FROM users "
                               "WHERE username = ? AND password_hash = ?;",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return STATUS_ERR_INTERNAL;
    }
    sqlite3_bind_text(stmt, 1, username, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, password_hash, -1, SQLITE_STATIC);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out_user->id     = (uint32_t)sqlite3_column_int64(stmt, 0);
        out_user->elo    = (int32_t)sqlite3_column_int(stmt, 1);
        out_user->wins   = (uint32_t)sqlite3_column_int(stmt, 2);
        out_user->losses = (uint32_t)sqlite3_column_int(stmt, 3);
        util_copy_str(out_user->username, sizeof(out_user->username), username);
        status = STATUS_OK;
    }
    sqlite3_finalize(stmt);
    return status;
}
