#include "auth.h"

#include <arpa/inet.h>
#include <string.h>
#include <unistd.h>

#include "utils.h"

void sess_mgr_init(session_manager_t *sm) {
    size_t i;

    if (sm == NULL) {
        return;
    }
    memset(sm, 0, sizeof(*sm));
    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        sm->slots[i].fd = -1;
        sm->slots[i].conn.fd = -1;
    }
}

void sess_mgr_free_all(session_manager_t *sm) {
    size_t i;

    if (sm == NULL) {
        return;
    }
    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        if (sm->slots[i].active) {
            sess_remove(sm, &sm->slots[i]);
        }
    }
}

client_session_t *sess_add(session_manager_t *sm, int fd) {
    size_t i;

    if (sm == NULL || fd < 0) {
        return NULL;
    }
    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        client_session_t *s = &sm->slots[i];
        if (!s->active) {
            memset(s, 0, sizeof(*s));
            if (tcp_conn_init(&s->conn, fd, 0) != 0) {
                s->fd = -1;
                return NULL;
            }
            s->active = 1u;
            s->fd = fd;
            s->state = SESS_UNAUTH;
            return s;
        }
    }
    return NULL;
}

void sess_remove(session_manager_t *sm, client_session_t *s) {
    (void)sm;
    if (s == NULL || !s->active) {
        return;
    }
    tcp_conn_free(&s->conn);
    if (s->fd >= 0) {
        close(s->fd);
    }
    memset(s, 0, sizeof(*s));
    s->fd = -1;
    s->conn.fd = -1;
}

client_session_t *sess_find_by_fd(session_manager_t *sm, int fd) {
    size_t i;

    if (sm == NULL || fd < 0) {
        return NULL;
    }
    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        if (sm->slots[i].active && sm->slots[i].fd == fd) {
            return &sm->slots[i];
        }
    }
    return NULL;
}

client_session_t *sess_find_by_user(session_manager_t *sm, uint32_t user_id) {
    size_t i;

    if (sm == NULL || user_id == 0) {
        return NULL;
    }
    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        if (sm->slots[i].active && sm->slots[i].user_id == user_id) {
            return &sm->slots[i];
        }
    }
    return NULL;
}

uint8_t auth_handle_register(db_t *db, const tcp_auth_req_t *req) {
    char username[MAX_USERNAME_LEN];
    char pass_hash[PASSWORD_HASH_BUF];

    if (db == NULL || req == NULL) {
        return STATUS_ERR_INVALID;
    }
    /* Bao dam luon co NUL-terminator truoc khi kiem tra */
    util_copy_str(username, sizeof(username), req->username);
    memcpy(pass_hash, req->password_hash, PASSWORD_HASH_LEN);
    pass_hash[PASSWORD_HASH_LEN] = '\0';

    if (strnlen(req->username, MAX_USERNAME_LEN) == MAX_USERNAME_LEN) {
        return STATUS_ERR_INVALID;
    }
    return db_register_user(db, username, pass_hash, NULL);
}

uint8_t auth_handle_login(session_manager_t *sm, db_t *db, client_session_t *s,
                          const tcp_auth_req_t *req, tcp_login_resp_t *out_net) {
    char username[MAX_USERNAME_LEN];
    char pass_hash[PASSWORD_HASH_BUF];
    db_user_t user;
    uint8_t rc;

    if (sm == NULL || db == NULL || s == NULL || req == NULL || out_net == NULL) {
        return STATUS_ERR_INVALID;
    }
    if (s->state != SESS_UNAUTH) {
        return STATUS_ERR_BAD_STATE;
    }
    if (strnlen(req->username, MAX_USERNAME_LEN) == MAX_USERNAME_LEN) {
        return STATUS_ERR_INVALID;
    }

    util_copy_str(username, sizeof(username), req->username);
    memcpy(pass_hash, req->password_hash, PASSWORD_HASH_LEN);
    pass_hash[PASSWORD_HASH_LEN] = '\0';

    rc = db_login_user(db, username, pass_hash, &user);
    if (rc != STATUS_OK) {
        return rc;
    }

    /* Chong dang nhap dup tren 2 ket noi */
    if (sess_find_by_user(sm, user.id) != NULL) {
        return STATUS_ERR_ALREADY_ON;
    }

    s->state = SESS_IN_LOBBY;
    s->user_id = user.id;
    s->elo = user.elo;
    s->wins = user.wins;
    s->losses = user.losses;
    s->room_id = 0;
    util_copy_str(s->username, sizeof(s->username), user.username);

    memset(out_net, 0, sizeof(*out_net));
    out_net->user_id = htonl(user.id);
    out_net->elo     = (int32_t)htonl((uint32_t)user.elo);
    out_net->wins    = htonl(user.wins);
    out_net->losses  = htonl(user.losses);
    util_copy_str(out_net->username, sizeof(out_net->username), user.username);
    return STATUS_OK;
}

void auth_handle_logout(client_session_t *s) {
    if (s == NULL) {
        return;
    }
    s->state = SESS_UNAUTH;
    s->user_id = 0;
    s->elo = 0;
    s->wins = 0;
    s->losses = 0;
    s->room_id = 0;
    memset(s->username, 0, sizeof(s->username));
}

void lobby_chat_push(lobby_chat_ring_t *ring, const tcp_chat_msg_t *msg_net) {
    if (ring == NULL || msg_net == NULL) {
        return;
    }
    memcpy(&ring->msgs[ring->head], msg_net, sizeof(tcp_chat_msg_t));
    ring->head = (ring->head + 1u) % LOBBY_CHAT_HISTORY_MAX;
    if (ring->count < LOBBY_CHAT_HISTORY_MAX) {
        ring->count++;
    }
}

void lobby_chat_replay(const lobby_chat_ring_t *ring, client_session_t *target) {
    size_t start;
    size_t i;

    if (ring == NULL || target == NULL || ring->count == 0) {
        return;
    }
    start = (ring->head + LOBBY_CHAT_HISTORY_MAX - ring->count) % LOBBY_CHAT_HISTORY_MAX;
    for (i = 0; i < ring->count; i++) {
        size_t idx = (start + i) % LOBBY_CHAT_HISTORY_MAX;
        tcp_conn_queue_frame(&target->conn,
                             OP_TCP_CHAT_MSG,
                             STATUS_OK,
                             target->seq_out++,
                             &ring->msgs[idx],
                             (uint32_t)sizeof(tcp_chat_msg_t));
    }
}
