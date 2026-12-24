#ifndef THLTM_AUTH_H
#define THLTM_AUTH_H

/*
 * auth.h - Quan ly phien ket noi, xac thuc & Ring Buffer Chat Lobby (STT 3, 4, 14)
 *
 *   - Toi da MAX_ONLINE_USERS (64) ket noi dong thoi
 *   - Chong dang nhap dup cung tai khoan (STATUS_ERR_ALREADY_ON)
 *   - Ring Buffer tinh trong RAM luu LOBBY_CHAT_HISTORY_MAX (30) tin nhan chat Lobby
 *     (khong malloc, an toan AddressSanitizer, phat lai khi Login hoac quay ve Lobby)
 */

#include <stddef.h>
#include <stdint.h>

#include "db.h"
#include "net_tcp.h"
#include "protocol.h"

typedef enum {
    SESS_UNAUTH    = 0,
    SESS_IN_LOBBY  = 1,
    SESS_IN_ROOM   = 2,
    SESS_IN_BATTLE = 3
} session_state_t;

typedef struct {
    uint8_t         active;
    int             fd;
    tcp_conn_t      conn;
    session_state_t state;
    uint32_t        user_id;
    char            username[MAX_USERNAME_LEN];
    int32_t         elo;
    uint32_t        wins;
    uint32_t        losses;
    uint32_t        room_id;
    uint8_t         seq_out;
} client_session_t;

typedef struct {
    tcp_chat_msg_t msgs[LOBBY_CHAT_HISTORY_MAX];
    size_t         head;   /* Vi tri ghi ke tiep */
    size_t         count;  /* So tin hien co (0..LOBBY_CHAT_HISTORY_MAX) */
} lobby_chat_ring_t;

typedef struct {
    client_session_t  slots[MAX_ONLINE_USERS];
    lobby_chat_ring_t lobby_chat;
} session_manager_t;

void sess_mgr_init(session_manager_t *sm);
void sess_mgr_free_all(session_manager_t *sm);

client_session_t *sess_add(session_manager_t *sm, int fd);
void              sess_remove(session_manager_t *sm, client_session_t *s);
client_session_t *sess_find_by_fd(session_manager_t *sm, int fd);
client_session_t *sess_find_by_user(session_manager_t *sm, uint32_t user_id);

uint8_t auth_handle_register(db_t *db, const tcp_auth_req_t *req);
uint8_t auth_handle_login(session_manager_t *sm, db_t *db, client_session_t *s,
                          const tcp_auth_req_t *req, tcp_login_resp_t *out_net);
void    auth_handle_logout(client_session_t *s);

/* Ring Buffer 30 tin nhan gan nhat cho Lobby Chat */
void lobby_chat_push(lobby_chat_ring_t *ring, const tcp_chat_msg_t *msg_net);
void lobby_chat_replay(const lobby_chat_ring_t *ring, client_session_t *target);

#endif /* THLTM_AUTH_H */
