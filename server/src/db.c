#include "db.h"

#include <arpa/inet.h>
#include <stdlib.h>
#include <string.h>

#include "utils.h"

int db_validate_username(const char *raw, size_t max_len) {
    size_t len;
    size_t i;

    if (raw == NULL || max_len == 0) {
        return 0;
    }
    len = strnlen(raw, max_len);
    if (len == max_len || len < MIN_USERNAME_CHARS || len > MAX_USERNAME_CHARS) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)raw[i];
        int ok = ((c >= 'A' && c <= 'Z') ||
                  (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') ||
                  c == '_');
        if (!ok) {
            return 0;
        }
    }
    return 1;
}

int db_validate_password_hash(const char *raw, size_t len) {
    size_t i;

    if (raw == NULL || len != PASSWORD_HASH_LEN) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)raw[i];
        int ok = ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
        if (!ok) {
            return 0;
        }
    }
    return 1;
}

int db_open(db_t *db, const char *db_path, const char *schema_path) {
    if (db == NULL) {
        return -1;
    }
    memset(db, 0, sizeof(*db));

#ifdef HAVE_SQLITE3
    if (db_path == NULL || schema_path == NULL) {
        return -1;
    }
    if (sqlite3_open(db_path, &db->conn) != SQLITE_OK) {
        if (db->conn != NULL) {
            sqlite3_close(db->conn);
            db->conn = NULL;
        }
        return -1;
    }
    sqlite3_exec(db->conn, "PRAGMA foreign_keys = ON;", NULL, NULL, NULL);
    if (elo_db_exec_schema(db->conn, schema_path) != 0) {
        sqlite3_close(db->conn);
        db->conn = NULL;
        return -1;
    }
#else
    (void)db_path;
    (void)schema_path;
    db->next_user_id = 1u;
#endif

    db->is_open = 1u;
    return 0;
}

void db_close(db_t *db) {
    if (db == NULL) {
        return;
    }
#ifdef HAVE_SQLITE3
    if (db->conn != NULL) {
        sqlite3_close(db->conn);
        db->conn = NULL;
    }
#endif
    memset(db, 0, sizeof(*db));
}

#ifdef HAVE_SQLITE3

uint8_t db_register_user(db_t *db, const char *username, const char *password_hash,
                         uint32_t *out_user_id) {
    sqlite3_stmt *stmt = NULL;
    const char *sql = "INSERT INTO users (username, password_hash) VALUES (?, ?);";
    int rc;

    if (db == NULL || !db->is_open || db->conn == NULL) {
        return STATUS_ERR_INTERNAL;
    }
    if (!db_validate_username(username, MAX_USERNAME_LEN) ||
        !db_validate_password_hash(password_hash, PASSWORD_HASH_LEN)) {
        return STATUS_ERR_INVALID;
    }

    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return STATUS_ERR_INTERNAL;
    }
    sqlite3_bind_text(stmt, 1, username, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, password_hash, PASSWORD_HASH_LEN, SQLITE_TRANSIENT);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (rc == SQLITE_CONSTRAINT) {
        return STATUS_ERR_EXISTS;
    }
    if (rc != SQLITE_DONE) {
        return STATUS_ERR_INTERNAL;
    }
    if (out_user_id != NULL) {
        *out_user_id = (uint32_t)sqlite3_last_insert_rowid(db->conn);
    }
    return STATUS_OK;
}

uint8_t db_login_user(db_t *db, const char *username, const char *password_hash,
                      db_user_t *out_user) {
    sqlite3_stmt *stmt = NULL;
    const char *sql =
        "SELECT id, username, elo_rating, wins, losses, password_hash "
        "FROM users WHERE username = ?;";
    const unsigned char *stored_hash;
    const unsigned char *stored_name;
    int rc;

    if (db == NULL || !db->is_open || db->conn == NULL || out_user == NULL) {
        return STATUS_ERR_INTERNAL;
    }
    if (!db_validate_username(username, MAX_USERNAME_LEN) ||
        !db_validate_password_hash(password_hash, PASSWORD_HASH_LEN)) {
        return STATUS_ERR_INVALID;
    }

    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return STATUS_ERR_INTERNAL;
    }
    sqlite3_bind_text(stmt, 1, username, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return STATUS_ERR_AUTH;
    }

    stored_hash = sqlite3_column_text(stmt, 5);
    if (stored_hash == NULL ||
        strlen((const char *)stored_hash) != PASSWORD_HASH_LEN ||
        memcmp(stored_hash, password_hash, PASSWORD_HASH_LEN) != 0) {
        sqlite3_finalize(stmt);
        return STATUS_ERR_AUTH;
    }

    memset(out_user, 0, sizeof(*out_user));
    out_user->id     = (uint32_t)sqlite3_column_int64(stmt, 0);
    out_user->elo    = (int32_t)sqlite3_column_int(stmt, 2);
    out_user->wins   = (uint32_t)sqlite3_column_int(stmt, 3);
    out_user->losses = (uint32_t)sqlite3_column_int(stmt, 4);
    stored_name      = sqlite3_column_text(stmt, 1);
    util_copy_str(out_user->username, sizeof(out_user->username),
                  (stored_name != NULL) ? (const char *)stored_name : "");

    sqlite3_finalize(stmt);
    return STATUS_OK;
}

int db_record_match(db_t *db, const elo_match_record_t *rec,
                    tcp_elo_update_t *out_p1_host,
                    tcp_elo_update_t *out_p2_host) {
    if (db == NULL || !db->is_open || db->conn == NULL) {
        return -1;
    }
    return elo_db_record_match(db->conn, rec, out_p1_host, out_p2_host);
}

int db_get_leaderboard(db_t *db, tcp_leaderboard_entry_t *out_net,
                       size_t max_items, size_t *out_count) {
    if (db == NULL || !db->is_open || db->conn == NULL) {
        return -1;
    }
    return elo_db_get_leaderboard(db->conn, out_net, max_items, out_count);
}

#else /* In-memory fallback khi chua cai libsqlite3-dev */

static db_mem_user_t *find_mem_user_by_id(db_t *db, uint32_t user_id) {
    size_t i;
    for (i = 0; i < DB_MAX_MEM_USERS; i++) {
        if (db->mem_users[i].active && db->mem_users[i].id == user_id) {
            return &db->mem_users[i];
        }
    }
    return NULL;
}

static int cmp_mem_users(const void *a, const void *b) {
    const db_mem_user_t *ua = *(const db_mem_user_t *const *)a;
    const db_mem_user_t *ub = *(const db_mem_user_t *const *)b;

    if (ub->elo != ua->elo) {
        return (ub->elo > ua->elo) ? 1 : -1;
    }
    if (ub->wins != ua->wins) {
        return (ub->wins > ua->wins) ? 1 : -1;
    }
    return (ua->id > ub->id) ? 1 : ((ua->id < ub->id) ? -1 : 0);
}

uint8_t db_register_user(db_t *db, const char *username, const char *password_hash,
                         uint32_t *out_user_id) {
    size_t i;
    int free_idx = -1;
    db_mem_user_t *u;

    if (db == NULL || !db->is_open) {
        return STATUS_ERR_INTERNAL;
    }
    if (!db_validate_username(username, MAX_USERNAME_LEN) ||
        !db_validate_password_hash(password_hash, PASSWORD_HASH_LEN)) {
        return STATUS_ERR_INVALID;
    }

    for (i = 0; i < DB_MAX_MEM_USERS; i++) {
        if (db->mem_users[i].active) {
            if (strncmp(db->mem_users[i].username, username, MAX_USERNAME_LEN) == 0) {
                return STATUS_ERR_EXISTS;
            }
        } else if (free_idx < 0) {
            free_idx = (int)i;
        }
    }
    if (free_idx < 0) {
        return STATUS_ERR_INTERNAL;
    }

    u = &db->mem_users[free_idx];
    memset(u, 0, sizeof(*u));
    u->active = 1u;
    u->id = db->next_user_id++;
    util_copy_str(u->username, sizeof(u->username), username);
    memcpy(u->password_hash, password_hash, PASSWORD_HASH_LEN);
    u->password_hash[PASSWORD_HASH_LEN] = '\0';
    u->elo = ELO_DEFAULT;
    u->wins = 0;
    u->losses = 0;

    if (out_user_id != NULL) {
        *out_user_id = u->id;
    }
    return STATUS_OK;
}

uint8_t db_login_user(db_t *db, const char *username, const char *password_hash,
                      db_user_t *out_user) {
    size_t i;

    if (db == NULL || !db->is_open || out_user == NULL) {
        return STATUS_ERR_INTERNAL;
    }
    if (!db_validate_username(username, MAX_USERNAME_LEN) ||
        !db_validate_password_hash(password_hash, PASSWORD_HASH_LEN)) {
        return STATUS_ERR_INVALID;
    }

    for (i = 0; i < DB_MAX_MEM_USERS; i++) {
        db_mem_user_t *u = &db->mem_users[i];
        if (!u->active) {
            continue;
        }
        if (strncmp(u->username, username, MAX_USERNAME_LEN) == 0) {
            if (memcmp(u->password_hash, password_hash, PASSWORD_HASH_LEN) != 0) {
                return STATUS_ERR_AUTH;
            }
            memset(out_user, 0, sizeof(*out_user));
            out_user->id = u->id;
            util_copy_str(out_user->username, sizeof(out_user->username), u->username);
            out_user->elo = u->elo;
            out_user->wins = u->wins;
            out_user->losses = u->losses;
            return STATUS_OK;
        }
    }
    return STATUS_ERR_AUTH;
}

int db_record_match(db_t *db, const elo_match_record_t *rec,
                    tcp_elo_update_t *out_p1_host,
                    tcp_elo_update_t *out_p2_host) {
    db_mem_user_t *u1, *u2;
    int r1, r2, new1 = 0, new2 = 0, d1 = 0, d2 = 0;
    double score1 = 0.5;

    if (db == NULL || !db->is_open || rec == NULL) {
        return -1;
    }
    u1 = find_mem_user_by_id(db, rec->p1_id);
    u2 = find_mem_user_by_id(db, rec->p2_id);
    if (u1 == NULL || u2 == NULL) {
        return -1;
    }

    r1 = u1->elo;
    r2 = u2->elo;
    if (rec->winner_id == rec->p1_id) {
        score1 = 1.0;
        u1->wins++;
        u2->losses++;
    } else if (rec->winner_id == rec->p2_id) {
        score1 = 0.0;
        u1->losses++;
        u2->wins++;
    }

    elo_calculate(r1, r2, score1, &new1, &new2, &d1, &d2);
    u1->elo = new1;
    u2->elo = new2;

    if (out_p1_host != NULL) {
        out_p1_host->old_elo = (int32_t)r1;
        out_p1_host->new_elo = (int32_t)new1;
        out_p1_host->delta   = (int32_t)d1;
    }
    if (out_p2_host != NULL) {
        out_p2_host->old_elo = (int32_t)r2;
        out_p2_host->new_elo = (int32_t)new2;
        out_p2_host->delta   = (int32_t)d2;
    }
    return 0;
}

int db_get_leaderboard(db_t *db, tcp_leaderboard_entry_t *out_net,
                       size_t max_items, size_t *out_count) {
    const db_mem_user_t *list[DB_MAX_MEM_USERS];
    size_t n = 0;
    size_t i;

    if (out_count != NULL) {
        *out_count = 0;
    }
    if (db == NULL || !db->is_open || out_net == NULL || max_items == 0) {
        return -1;
    }
    for (i = 0; i < DB_MAX_MEM_USERS; i++) {
        if (db->mem_users[i].active) {
            list[n++] = &db->mem_users[i];
        }
    }
    if (n > 1) {
        qsort(list, n, sizeof(list[0]), cmp_mem_users);
    }
    if (n > max_items) {
        n = max_items;
    }
    for (i = 0; i < n; i++) {
        tcp_leaderboard_entry_t *e = &out_net[i];
        memset(e, 0, sizeof(*e));
        e->user_id = htonl(list[i]->id);
        e->elo     = (int32_t)htonl((uint32_t)list[i]->elo);
        e->wins    = htonl(list[i]->wins);
        e->losses  = htonl(list[i]->losses);
        util_copy_str(e->username, sizeof(e->username), list[i]->username);
    }
    if (out_count != NULL) {
        *out_count = n;
    }
    return 0;
}

#endif /* HAVE_SQLITE3 */
