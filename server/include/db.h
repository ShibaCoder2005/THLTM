#ifndef THLTM_DB_H
#define THLTM_DB_H

/*
 * db.h - Lop truy cap du lieu tai khoan, lich su tran & bang xep hang (STT 3, 4, 11, 12)
 *
 * Tu dong chon backend theo moi truong bien dich:
 *   - Co HAVE_SQLITE3 (/usr/include/sqlite3.h): dung SQLite3 that (users & matches theo schema.sql).
 *   - Chua cai libsqlite3-dev: dung bo luu tru in-memory trong RAM (khong can thu vien ngoai,
 *     van dung chung cong thuc elo_calculate() de server & E2E test chay day du).
 */

#include <stddef.h>
#include <stdint.h>

#include "elo.h"
#include "protocol.h"

#ifdef HAVE_SQLITE3
#include <sqlite3.h>
#endif

#define DB_MAX_MEM_USERS  (MAX_ONLINE_USERS * 4u)

typedef struct {
    uint32_t id;
    char     username[MAX_USERNAME_LEN];
    int32_t  elo;
    uint32_t wins;
    uint32_t losses;
} db_user_t;

#ifndef HAVE_SQLITE3
typedef struct {
    uint8_t  active;
    uint32_t id;
    char     username[MAX_USERNAME_LEN];
    char     password_hash[PASSWORD_HASH_BUF];
    int32_t  elo;
    uint32_t wins;
    uint32_t losses;
} db_mem_user_t;
#endif

typedef struct {
#ifdef HAVE_SQLITE3
    sqlite3 *conn;
#else
    db_mem_user_t mem_users[DB_MAX_MEM_USERS];
    uint32_t      next_user_id;
#endif
    uint8_t is_open;
} db_t;

/* Kiem tra cu phap username (3..20 ky tu [A-Za-z0-9_]) va SHA-256 hex lowercase (64 ky tu) */
int db_validate_username(const char *raw, size_t max_len);
int db_validate_password_hash(const char *raw, size_t len);

/* Mo/dong co so du lieu */
int  db_open(db_t *db, const char *db_path, const char *schema_path);
void db_close(db_t *db);

/* Dang ky & dang nhap (tra ve ma STATUS_*) */
uint8_t db_register_user(db_t *db, const char *username, const char *password_hash,
                         uint32_t *out_user_id);
uint8_t db_login_user(db_t *db, const char *username, const char *password_hash,
                      db_user_t *out_user);

/* Cap nhat ket qua tran dau, Elo & truy van Top N Leaderboard */
int db_record_match(db_t *db, const elo_match_record_t *rec,
                    tcp_elo_update_t *out_p1_host,
                    tcp_elo_update_t *out_p2_host);
int db_get_leaderboard(db_t *db, tcp_leaderboard_entry_t *out_net,
                       size_t max_items, size_t *out_count);

#endif /* THLTM_DB_H */
