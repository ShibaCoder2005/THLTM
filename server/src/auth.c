/*
 * auth.c - Bảng phiên, đăng ký / đăng nhập, lịch sử chat sảnh
 *
 *    slots[64]:  [fd=5 IN_ROOM][trống][fd=7 UNAUTH][trống] ...
 *                 sess_add lấy ô trống đầu tiên; sess_remove đóng fd và xoá ô.
 *
 *    LOGIN_REQ ─▶ phiên đang UNAUTH? ─▶ DB đúng mật khẩu? ─▶ chưa online? ─▶ IN_LOBBY
 *                   └ BAD_STATE            └ AUTH / INVALID     └ ALREADY_ON
 *
 * Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *   Bảng phiên
 *     + sess_mgr_init         xoá trắng bảng 64 phiên khi khởi động
 *     + sess_mgr_free_all     đóng mọi phiên khi tắt server
 *     + sess_add              cấp ô phiên cho kết nối mới; đầy thì trả NULL
 *     + sess_remove           đóng fd và trả lại ô phiên
 *     + sess_find_by_fd       tìm phiên theo socket vừa có sự kiện
 *     + sess_find_by_user     tìm phiên theo user_id (gửi tin, chặn đăng nhập đúp)
 *
 *   Tài khoản
 *     - unpack_auth_req       tách username và hash mật khẩu từ gói tin
 *     + auth_handle_register  xử lý đăng ký, trả mã STATUS_*
 *     + auth_handle_login     xử lý đăng nhập, chuyển phiên sang IN_LOBBY
 *     + auth_handle_logout    đưa phiên về UNAUTH, vẫn giữ kết nối TCP
 *
 *   Lịch sử chat sảnh
 *     + lobby_chat_push       lưu một tin vào vòng đệm 30 tin
 *     + lobby_chat_replay     phát lại các tin cũ cho người vừa vào sảnh
 */

#include "auth.h"

#include <arpa/inet.h>
#include <string.h>
#include <unistd.h>

#include "utils.h"

/* ══════════════════════════════════════════════════════════════════════════
 *  [1] BẢNG PHIÊN
 * ══════════════════════════════════════════════════════════════════════════ */

void sess_mgr_init(session_manager_t *sm) {
    size_t i;

    memset(sm, 0, sizeof(*sm));
    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        sm->slots[i].fd = -1;
    }
}

void sess_mgr_free_all(session_manager_t *sm) {
    size_t i;

    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        if (sm->slots[i].active) {
            sess_remove(&sm->slots[i]);
        }
    }
}

client_session_t *sess_add(session_manager_t *sm, int fd) {
    size_t i;

    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        client_session_t *s = &sm->slots[i];
        if (!s->active) {
            memset(s, 0, sizeof(*s));
            tcp_conn_init(&s->conn, fd);
            s->active = 1u;
            s->fd = fd;
            s->state = SESS_UNAUTH;
            return s;
        }
    }
    return NULL;
}

void sess_remove(client_session_t *s) {
    if (s->replay_fp != NULL) {
        fclose(s->replay_fp);
        s->replay_fp = NULL;
    }
    tcp_conn_close(&s->conn);
    memset(s, 0, sizeof(*s));
    s->fd = -1;
}

client_session_t *sess_find_by_fd(session_manager_t *sm, int fd) {
    size_t i;

    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        if (sm->slots[i].active && sm->slots[i].fd == fd) {
            return &sm->slots[i];
        }
    }
    return NULL;
}

client_session_t *sess_find_by_user(session_manager_t *sm, uint32_t user_id) {
    size_t i;

    for (i = 0; i < MAX_ONLINE_USERS; i++) {
        if (sm->slots[i].active && sm->slots[i].user_id == user_id) {
            return &sm->slots[i];
        }
    }
    return NULL;
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [2] ĐĂNG KÝ / ĐĂNG NHẬP / ĐĂNG XUẤT
 * ══════════════════════════════════════════════════════════════════════════ */

/* Tách username/hash từ gói tin thành chuỗi C luôn có '\0' kết thúc */
static void unpack_auth_req(const tcp_auth_req_t *req, char *username, char *pass_hash) {
    util_copy_str(username, MAX_USERNAME_LEN, req->username);
    memcpy(pass_hash, req->password_hash, PASSWORD_HASH_LEN);
    pass_hash[PASSWORD_HASH_LEN] = '\0';
}

uint8_t auth_handle_register(sqlite3 *db, const tcp_auth_req_t *req) {
    char username[MAX_USERNAME_LEN];
    char pass_hash[PASSWORD_HASH_BUF];

    unpack_auth_req(req, username, pass_hash);
    return db_register_user(db, username, pass_hash);
}

uint8_t auth_handle_login(session_manager_t *sm, sqlite3 *db, client_session_t *s,
                          const tcp_auth_req_t *req, tcp_login_resp_t *out_net) {
    char username[MAX_USERNAME_LEN];
    char pass_hash[PASSWORD_HASH_BUF];
    db_user_t user;
    uint8_t rc;

    if (s->state != SESS_UNAUTH) {
        return STATUS_ERR_BAD_STATE;
    }
    unpack_auth_req(req, username, pass_hash);
    rc = db_login_user(db, username, pass_hash, &user);
    if (rc != STATUS_OK) {
        return rc;
    }

    /* Chống đăng nhập đúp trên 2 kết nối */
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
    s->state = SESS_UNAUTH;
    s->user_id = 0;
    s->elo = 0;
    s->wins = 0;
    s->losses = 0;
    s->room_id = 0;
    memset(s->username, 0, sizeof(s->username));
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [3] RING BUFFER CHAT SẢNH
 * ══════════════════════════════════════════════════════════════════════════ */

/* Ghi vào head rồi tiến head; đầy 30 tin thì tin cũ nhất bị đè */
void lobby_chat_push(lobby_chat_ring_t *ring, const tcp_chat_msg_t *msg_net) {
    memcpy(&ring->msgs[ring->head], msg_net, sizeof(tcp_chat_msg_t));
    ring->head = (ring->head + 1u) % LOBBY_CHAT_HISTORY_MAX;
    if (ring->count < LOBBY_CHAT_HISTORY_MAX) {
        ring->count++;
    }
}

/*
 * Phát lại từ cũ đến mới:  start = head - count (đi vòng)
 *
 *       [ 7 ][ 8 ][ 9 ][ 4 ][ 5 ][ 6 ]     head = 3, count = 6
 *                       ▲ start = head      phát 4, 5, 6, 7, 8, 9
 */
void lobby_chat_replay(const lobby_chat_ring_t *ring, client_session_t *target) {
    size_t start;
    size_t i;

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
