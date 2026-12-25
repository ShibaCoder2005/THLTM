#ifndef THLTM_DB_H
#define THLTM_DB_H

/*
 * db.h - Luu tru tai khoan bang SQLite3: tao schema, dang ky, dang nhap (STT 3, 4)
 * Ghi ket qua tran va bang xep hang nam trong elo.h.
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

/* Mo CSDL va tao bang users/matches neu chua co. Tra 0 neu OK, -1 neu loi.
 * Dong bang sqlite3_close(). */
int db_open(sqlite3 **db, const char *db_path);

/* Username: 3..20 ky tu [A-Za-z0-9_]; password_hash: SHA-256 hex lowercase 64 ky tu.
 * Tra ve ma STATUS_*. */
uint8_t db_register_user(sqlite3 *db, const char *username, const char *password_hash);
uint8_t db_login_user(sqlite3 *db, const char *username, const char *password_hash,
                      db_user_t *out_user);

#endif /* THLTM_DB_H */
