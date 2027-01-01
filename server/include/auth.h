#ifndef THLTM_AUTH_H
#define THLTM_AUTH_H

/*
 * auth.h - Phiên kết nối, đăng ký / đăng nhập, lịch sử chat sảnh (STT 3, 4, 14)
 *
 *   main.c ──▶ auth.c ──▶ db.c (SQLite)
 *                 │
 *                 └──▶ net_tcp (mỗi phiên sở hữu 1 tcp_conn_t)
 *
 *   - Tối đa MAX_ONLINE_USERS = 64 kết nối cùng lúc (mảng tĩnh, không malloc).
 *   - 1 tài khoản chỉ đăng nhập được ở 1 kết nối (STATUS_ERR_ALREADY_ON).
 *
 * Hàm khai báo (cài đặt ở auth.c)
 *
 *   Bảng phiên
 *     sess_mgr_init         xoá trắng bảng 64 phiên khi khởi động
 *     sess_mgr_free_all     đóng mọi phiên khi tắt server
 *     sess_add              cấp ô phiên cho kết nối mới; đầy thì trả NULL
 *     sess_remove           đóng fd và trả lại ô phiên
 *     sess_find_by_fd       tìm phiên theo socket vừa có sự kiện
 *     sess_find_by_user     tìm phiên theo user_id (gửi tin, chặn đăng nhập đúp)
 *
 *   Tài khoản
 *     auth_handle_register  xử lý đăng ký, trả mã STATUS_*
 *     auth_handle_login     xử lý đăng nhập, chuyển phiên sang IN_LOBBY
 *     auth_handle_logout    đưa phiên về UNAUTH, vẫn giữ kết nối TCP
 *
 *   Lịch sử chat sảnh
 *     lobby_chat_push       lưu một tin vào vòng đệm 30 tin
 *     lobby_chat_replay     phát lại các tin cũ cho người vừa vào sảnh
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "db.h"
#include "net_tcp.h"
#include "protocol.h"
#include "rate_limit.h"

/*
 * Vòng đời một phiên
 *
 *    kết nối TCP        đăng nhập          tạo / vào phòng      cả 2 Ready
 *   ────────────▶ UNAUTH ─────────▶ IN_LOBBY ──────────▶ IN_ROOM ────────▶ IN_BATTLE
 *                   ▲                  │  ▲                 │  ▲              │
 *                   └──── đăng xuất ───┘  └──── rời phòng ──┘  └── hết trận ──┘
 *
 *   Mất kết nối TCP ở bất kỳ trạng thái nào: xoá phiên (xem disconnect_client trong main.c).
 */
typedef enum {
    SESS_UNAUTH     = 0,
    SESS_IN_LOBBY   = 1,
    SESS_IN_ROOM    = 2,
    SESS_IN_BATTLE  = 3,
    SESS_SPECTATING = 4,
    SESS_IN_QUEUE   = 5
} session_state_t;

/* Một ô trong bảng phiên: 1 kết nối TCP = 1 client_session_t */
typedef struct {
    uint8_t         active;  /* ô này đang được dùng */
    int             fd;
    tcp_conn_t      conn;
    session_state_t state;
    uint32_t        user_id;
    char            username[MAX_USERNAME_LEN];
    int32_t         elo;
    uint32_t        wins;
    uint32_t        losses;
    uint32_t        room_id;
    uint8_t         seq_out;  /* số thứ tự frame gửi tới client này */
    uint32_t        peer_ip_net;
    token_bucket_t  frame_bucket;
    token_bucket_t  chat_bucket;

    /* Đang tải replay theo chunk trên EPOLLOUT (B7) */
    FILE           *replay_fp;
    uint32_t        replay_chunk_idx;
    uint32_t        replay_total_chunks;
} client_session_t;

/*
 * Ring buffer: giữ 30 tin chat sảnh mới nhất, đầy thì ghi đè tin cũ nhất
 *
 *           [0]  [1]  [2]  ...  [head] ...  [29]
 *                                ▲
 *                                └─ vị trí ghi kế tiếp
 *           Đọc phát lại: bắt đầu từ (head - count), đi vòng count bước.
 */
typedef struct {
    tcp_chat_msg_t msgs[LOBBY_CHAT_HISTORY_MAX];
    size_t         head;   /* Vị trí ghi kế tiếp */
    size_t         count;  /* Số tin hiện có (0..LOBBY_CHAT_HISTORY_MAX) */
} lobby_chat_ring_t;

typedef struct {
    client_session_t  slots[MAX_ONLINE_USERS];
    lobby_chat_ring_t lobby_chat;
} session_manager_t;

void sess_mgr_init(session_manager_t *sm);
void sess_mgr_free_all(session_manager_t *sm);

client_session_t *sess_add(session_manager_t *sm, int fd);
void              sess_remove(client_session_t *s);
client_session_t *sess_find_by_fd(session_manager_t *sm, int fd);
client_session_t *sess_find_by_user(session_manager_t *sm, uint32_t user_id);

uint8_t auth_handle_register(sqlite3 *db, const tcp_auth_req_t *req);
uint8_t auth_handle_login(session_manager_t *sm, sqlite3 *db, client_session_t *s,
                          const tcp_auth_req_t *req, tcp_login_resp_t *out_net);
void    auth_handle_logout(client_session_t *s);

/* Ring Buffer 30 tin nhắn gần nhất của chat sảnh */
void lobby_chat_push(lobby_chat_ring_t *ring, const tcp_chat_msg_t *msg_net);
void lobby_chat_replay(const lobby_chat_ring_t *ring, client_session_t *target);

#endif /* THLTM_AUTH_H */
