#include "elo.h"

#include <arpa/inet.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utils.h"

double elo_expected_score(int rating_a, int rating_b) {
    return 1.0 / (1.0 + pow(10.0, (double)(rating_b - rating_a) / 400.0));
}

void elo_calculate(int r1, int r2, double score1,
                   int *out_new_r1, int *out_new_r2,
                   int *out_delta1, int *out_delta2) {
    double e1 = elo_expected_score(r1, r2);
    double e2 = 1.0 - e1;
    double score2 = 1.0 - score1;
    int new1 = (int)lround((double)r1 + (double)ELO_K_FACTOR * (score1 - e1));
    int new2 = (int)lround((double)r2 + (double)ELO_K_FACTOR * (score2 - e2));

    if (new1 < 0) {
        new1 = 0;
    }
    if (new2 < 0) {
        new2 = 0;
    }

    if (out_new_r1 != NULL) {
        *out_new_r1 = new1;
    }
    if (out_new_r2 != NULL) {
        *out_new_r2 = new2;
    }
    if (out_delta1 != NULL) {
        *out_delta1 = new1 - r1;
    }
    if (out_delta2 != NULL) {
        *out_delta2 = new2 - r2;
    }
}

const char *elo_rank_tier(int rating) {
    if (rating < 900) {
        return "Bronze";
    }
    if (rating < 1100) {
        return "Silver";
    }
    if (rating < 1300) {
        return "Gold";
    }
    if (rating < 1500) {
        return "Platinum";
    }
    if (rating < 1700) {
        return "Diamond";
    }
    return "Master";
}

void elo_pack_update(int32_t old_elo, int32_t new_elo, int32_t delta,
                     tcp_elo_update_t *out_net) {
    if (out_net == NULL) {
        return;
    }
    out_net->old_elo = (int32_t)htonl((uint32_t)old_elo);
    out_net->new_elo = (int32_t)htonl((uint32_t)new_elo);
    out_net->delta   = (int32_t)htonl((uint32_t)delta);
}

#ifdef HAVE_SQLITE3

static int read_entire_file(const char *path, char **out_buf) {
    FILE *fp;
    long size;
    char *buf;
    size_t nread;

    fp = fopen(path, "rb");
    if (fp == NULL) {
        return -1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    size = ftell(fp);
    if (size < 0 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return -1;
    }
    buf = (char *)malloc((size_t)size + 1u);
    if (buf == NULL) {
        fclose(fp);
        return -1;
    }
    nread = fread(buf, 1, (size_t)size, fp);
    fclose(fp);
    if (nread != (size_t)size) {
        free(buf);
        return -1;
    }
    buf[size] = '\0';
    *out_buf = buf;
    return 0;
}

int elo_db_exec_schema(sqlite3 *db, const char *schema_path) {
    char *sql = NULL;
    char *errmsg = NULL;
    int rc;

    if (db == NULL || schema_path == NULL) {
        return -1;
    }
    if (read_entire_file(schema_path, &sql) != 0) {
        return -1;
    }
    rc = sqlite3_exec(db, sql, NULL, NULL, &errmsg);
    free(sql);
    if (rc != SQLITE_OK) {
        sqlite3_free(errmsg);
        return -1;
    }
    return 0;
}

static int query_user_elo(sqlite3 *db, uint32_t user_id, int *out_elo) {
    sqlite3_stmt *stmt = NULL;
    const char *sql = "SELECT elo_rating FROM users WHERE id = ?;";
    int rc;

    rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)user_id);
    rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return -1;
    }
    *out_elo = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    return 0;
}

static int update_user_stats(sqlite3 *db, uint32_t user_id,
                             int new_elo, int add_win, int add_loss) {
    sqlite3_stmt *stmt = NULL;
    const char *sql =
        "UPDATE users SET elo_rating = ?, wins = wins + ?, losses = losses + ? "
        "WHERE id = ?;";
    int rc;

    rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_int(stmt, 1, new_elo);
    sqlite3_bind_int(stmt, 2, add_win);
    sqlite3_bind_int(stmt, 3, add_loss);
    sqlite3_bind_int64(stmt, 4, (sqlite3_int64)user_id);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (rc == SQLITE_DONE) ? 0 : -1;
}

int elo_db_record_match(sqlite3 *db,
                        const elo_match_record_t *rec,
                        tcp_elo_update_t *out_p1_host,
                        tcp_elo_update_t *out_p2_host) {
    sqlite3_stmt *stmt = NULL;
    int r1 = 0, r2 = 0;
    int new1 = 0, new2 = 0, d1 = 0, d2 = 0;
    int p1_win = 0, p1_loss = 0, p2_win = 0, p2_loss = 0;
    double score1 = 0.5;
    const char *insert_sql =
        "INSERT INTO matches "
        "(p1_id, p2_id, winner_id, p1_hp, p2_hp, map_id, mode_flags, end_reason, p1_elo_delta, p2_elo_delta) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";

    if (db == NULL || rec == NULL || rec->p1_id == 0 || rec->p2_id == 0) {
        return -1;
    }
    if (rec->winner_id != 0 && rec->winner_id != rec->p1_id && rec->winner_id != rec->p2_id) {
        return -1;
    }

    if (sqlite3_exec(db, "BEGIN IMMEDIATE;", NULL, NULL, NULL) != SQLITE_OK) {
        return -1;
    }

    if (query_user_elo(db, rec->p1_id, &r1) != 0 ||
        query_user_elo(db, rec->p2_id, &r2) != 0) {
        sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
        return -1;
    }

    if (rec->winner_id == rec->p1_id) {
        score1 = 1.0;
        p1_win = 1;
        p2_loss = 1;
    } else if (rec->winner_id == rec->p2_id) {
        score1 = 0.0;
        p1_loss = 1;
        p2_win = 1;
    }

    elo_calculate(r1, r2, score1, &new1, &new2, &d1, &d2);

    if (update_user_stats(db, rec->p1_id, new1, p1_win, p1_loss) != 0 ||
        update_user_stats(db, rec->p2_id, new2, p2_win, p2_loss) != 0) {
        sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
        return -1;
    }

    if (sqlite3_prepare_v2(db, insert_sql, -1, &stmt, NULL) != SQLITE_OK) {
        sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
        return -1;
    }
    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)rec->p1_id);
    sqlite3_bind_int64(stmt, 2, (sqlite3_int64)rec->p2_id);
    if (rec->winner_id == 0) {
        sqlite3_bind_null(stmt, 3);
    } else {
        sqlite3_bind_int64(stmt, 3, (sqlite3_int64)rec->winner_id);
    }
    sqlite3_bind_int(stmt, 4, (int)rec->p1_hp);
    sqlite3_bind_int(stmt, 5, (int)rec->p2_hp);
    sqlite3_bind_int(stmt, 6, (int)rec->map_id);
    sqlite3_bind_int(stmt, 7, (int)rec->mode_flags);
    sqlite3_bind_int(stmt, 8, (int)rec->end_reason);
    sqlite3_bind_int(stmt, 9, d1);
    sqlite3_bind_int(stmt, 10, d2);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
        return -1;
    }
    sqlite3_finalize(stmt);

    if (sqlite3_exec(db, "COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
        sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
        return -1;
    }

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

int elo_db_get_leaderboard(sqlite3 *db,
                           tcp_leaderboard_entry_t *out_net,
                           size_t max_items,
                           size_t *out_count) {
    sqlite3_stmt *stmt = NULL;
    const char *sql =
        "SELECT id, elo_rating, wins, losses, username "
        "FROM users ORDER BY elo_rating DESC, wins DESC LIMIT ?;";
    size_t count = 0;

    if (out_count != NULL) {
        *out_count = 0;
    }
    if (db == NULL || out_net == NULL || max_items == 0) {
        return -1;
    }
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_int(stmt, 1, (int)max_items);

    while (count < max_items && sqlite3_step(stmt) == SQLITE_ROW) {
        tcp_leaderboard_entry_t *e = &out_net[count];
        uint32_t uid    = (uint32_t)sqlite3_column_int64(stmt, 0);
        int32_t  elo    = (int32_t)sqlite3_column_int(stmt, 1);
        uint32_t wins   = (uint32_t)sqlite3_column_int(stmt, 2);
        uint32_t losses = (uint32_t)sqlite3_column_int(stmt, 3);
        const unsigned char *uname = sqlite3_column_text(stmt, 4);

        memset(e, 0, sizeof(*e));
        e->user_id = htonl(uid);
        e->elo     = (int32_t)htonl((uint32_t)elo);
        e->wins    = htonl(wins);
        e->losses  = htonl(losses);
        util_copy_str(e->username, sizeof(e->username),
                      (uname != NULL) ? (const char *)uname : "");
        count++;
    }

    sqlite3_finalize(stmt);
    if (out_count != NULL) {
        *out_count = count;
    }
    return 0;
}

#endif /* HAVE_SQLITE3 */
