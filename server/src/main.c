/*
 * main.c - Authoritative Server BKPvP Arena Online (THLTM - Nhóm 2)
 *
 * Một tiến trình, một luồng. main.c là "tổng đài": nhận sự kiện mạng và đồng hồ,
 * rồi gọi đúng module xử lý.
 *
 *    TCP 5500 ────▶ ┌─────────────────────────────┐ ───▶ auth.c ─▶ db.c ─▶ SQLite
 *                   │                             │ ───▶ room.c
 *    UDP 5501 ────▶ │           main.c            │ ───▶ elo.c  ─▶ SQLite
 *                   │                             │ ───▶ game_session.c ─▶ map_mode.c
 *    đồng hồ 60Hz ─▶│                             │ ───▶ net_tcp.c / net_udp.c
 *                   └─────────────────────────────┘
 *
 * Vòng lặp chính
 *
 *    ┌─▶ [A] epoll_wait, ngủ tối đa tới hạn tick kế tiếp
 *    │          │
 *    │   [B] xử lý từng socket có sự kiện
 *    │          ├─ listen_fd : accept_clients
 *    │          ├─ udp_fd    : drain_udp ─▶ game_session
 *    │          └─ client fd : đọc ─▶ tách frame ─▶ dispatch_tcp_frame ; ghi tiếp wbuf
 *    │          │
 *    │   [C] đến hạn tick? ─▶ tick_all_battles (mô phỏng + gửi snapshot)
 *    └──────────┘
 *
 * Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *   [1] Trạng thái chung
 *     - tick_deadline_us        tính mốc thời gian của tick thứ n
 *     - on_signal               bắt SIGINT, SIGTERM để tắt server êm
 *
 *   [2] Gửi TCP
 *     - sync_epoll_events       bật hoặc tắt EPOLLOUT theo việc wbuf còn dữ liệu không
 *     - queue_to_session        xếp một frame gửi cho một phiên
 *     - send_to_room            xếp cùng một frame cho mọi người trong phòng
 *     - send_room_update        gửi trạng thái phòng mới nhất cho người trong phòng
 *
 *   [3] Kết thúc trận
 *     - finish_battle           ghi kết quả, gửi GAME_OVER và Elo, trả phòng về trạng thái chờ
 *
 *   [4] Rời phòng, ngắt kết nối
 *     - handle_user_leave_room  người chơi chủ động rời phòng
 *     - disconnect_client       dọn dẹp khi TCP đứt
 *
 *   [5] Chat
 *     - handle_chat_msg         chuyển tin chat tới phòng hoặc sảnh
 *
 *   [6] Lệnh TCP
 *     - dispatch_tcp_frame      nhận một frame, gọi đúng xử lý theo opcode
 *
 *   [7] Nhận mạng
 *     - accept_clients          nhận mọi kết nối TCP đang chờ
 *     - drain_udp               đọc hết gói UDP đang chờ, trả PONG ngay
 *
 *   [8] Nhịp 60Hz
 *     - tick_all_battles        chạy tick mọi trận rồi gửi snapshot
 *
 *   [9] Khởi động
 *       main                    đọc tham số, mở socket, chạy vòng lặp epoll, dọn dẹp
 */

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "auth.h"
#include "db.h"
#include "elo.h"
#include "game_session.h"
#include "matchmaking.h"
#include "net_tcp.h"
#include "net_udp.h"
#include "protocol.h"
#include "rate_limit.h"
#include "replay.h"
#include "room.h"
#include "utils.h"

#define MAX_EPOLL_EVENTS 64
#define MAX_TICK_LAG_US  200000u

/* ══════════════════════════════════════════════════════════════════════════
 *  [1] TRẠNG THÁI CHUNG
 * ══════════════════════════════════════════════════════════════════════════ */

/*
 * Mốc của tick thứ n, luôn tính từ epoch nên sai số làm tròn không cộng dồn:
 *
 *    epoch      +16666 us     +33333 us     +50000 us
 *      ├─────────────┼─────────────┼─────────────┼──▶
 */
static uint64_t tick_deadline_us(uint64_t epoch_us, uint64_t n) {
    return epoch_us + n * 1000000u / TICK_RATE_HZ;
}

/* Toàn bộ trạng thái server nằm trong một struct này */
typedef struct {
    int               epoll_fd;
    int               listen_fd;
    int               udp_fd;
    int               disc_fd;
    uint16_t          tcp_port;
    uint16_t          udp_port;
    uint8_t           countdown_sec;
    uint8_t           reconnect_grace_sec;
    const char       *server_name;
    const char       *replay_dir;
    uint32_t          next_match_id;
    SSL_CTX          *ssl_ctx;
    sqlite3          *db;
    session_manager_t sm;
    room_manager_t    rm;
    battle_manager_t  bm;
    rate_limiter_t    rl;
    mm_queue_t        mm;
    uint64_t          last_mm_ms;
} server_ctx_t;

/* Ctrl+C / SIGTERM đặt cờ = 0 để vòng lặp thoát và dọn dẹp tử tế */
static volatile sig_atomic_t g_running = 1;

static void on_signal(int sig) {
    (void)sig;
    g_running = 0;
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [2] GỬI TCP (chỉ xếp vào wbuf, epoll gửi thật khi socket sẵn sàng)
 * ══════════════════════════════════════════════════════════════════════════ */

/* Chỉ xin EPOLLOUT khi còn dữ liệu chờ gửi, nếu không epoll sẽ đánh thức liên tục */
static void sync_epoll_events(server_ctx_t *ctx, client_session_t *s) {
    struct epoll_event ev;

    memset(&ev, 0, sizeof(ev));
    ev.data.fd = s->fd;
    ev.events = EPOLLIN | ((s->conn.wlen > 0 || s->replay_fp != NULL || s->conn.tls_want_write != 0u) ? EPOLLOUT : 0);
    epoll_ctl(ctx->epoll_fd, EPOLL_CTL_MOD, s->fd, &ev);
}

/* s == NULL (người chơi đã offline): bỏ qua */
static void queue_to_session(server_ctx_t *ctx, client_session_t *s,
                             uint8_t opcode, uint8_t status,
                             const void *payload, uint32_t payload_len) {
    if (s == NULL) {
        return;
    }
    tcp_conn_queue_frame(&s->conn, opcode, status, s->seq_out++, payload, payload_len);
    sync_epoll_events(ctx, s);
}

/* Bơm từng chunk replay (<= 16 KB) vào wbuf khi còn đủ chỗ trống để tránh tràn TCP_CONN_BUF_CAP */
static void pump_replay_chunks(server_ctx_t *ctx, client_session_t *s) {
    static uint8_t chunk_buf[sizeof(tcp_replay_chunk_hdr_t) + REPLAY_CHUNK_MAX];
    const size_t min_free = TCP_HEADER_LEN + sizeof(tcp_replay_chunk_hdr_t) + REPLAY_CHUNK_MAX + 1024u;

    while (s->replay_fp != NULL && (sizeof(s->conn.wbuf) - s->conn.wlen) >= min_free) {
        size_t n = fread(chunk_buf + sizeof(tcp_replay_chunk_hdr_t), 1u, REPLAY_CHUNK_MAX, s->replay_fp);
        if (n > 0u) {
            tcp_replay_chunk_hdr_t chdr;
            chdr.chunk_idx = htonl(s->replay_chunk_idx++);
            chdr.data_len = htonl((uint32_t)n);
            memcpy(chunk_buf, &chdr, sizeof(chdr));
            tcp_conn_queue_frame(&s->conn, OP_TCP_REPLAY_CHUNK, STATUS_OK, s->seq_out++,
                                 chunk_buf, (uint32_t)(sizeof(chdr) + n));
        }
        if (n < REPLAY_CHUNK_MAX || s->replay_chunk_idx >= s->replay_total_chunks) {
            fclose(s->replay_fp);
            s->replay_fp = NULL;
            break;
        }
    }
    sync_epoll_events(ctx, s);
}

/* Gửi cùng 1 frame cho mọi thành viên trong phòng */
static void send_to_room(server_ctx_t *ctx, const room_t *r, uint8_t opcode,
                         const void *payload, uint32_t len) {
    queue_to_session(ctx, sess_find_by_user(&ctx->sm, r->p1.user_id), opcode, STATUS_OK, payload, len);
    if (r->has_p2) {
        queue_to_session(ctx, sess_find_by_user(&ctx->sm, r->p2.user_id), opcode, STATUS_OK, payload, len);
    }
}

static void send_room_update(server_ctx_t *ctx, uint32_t room_id) {
    tcp_room_update_t upd;

    if (room_build_update(&ctx->rm, room_id, &upd) == STATUS_OK) {
        send_to_room(ctx, room_find_by_id(&ctx->rm, room_id), OP_TCP_ROOM_UPDATE, &upd, sizeof(upd));
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [3] KẾT THÚC TRẬN
 * ══════════════════════════════════════════════════════════════════════════ */

/*
 * Mọi trận đều kết thúc qua đây (KO, hết giờ, đầu hàng, mất mạng)
 *
 *   [1] ghi SQLite + tính Elo ─▶ [2] gửi GAME_OVER, ELO_UPDATE
 *   ─▶ [3] phòng về FULL, bỏ Ready (để rematch) ─▶ [4] xoá trận, gửi ROOM_UPDATE
 *
 * skip_user_id : người vừa đứt kết nối, không gửi gì cho họ (0 = không bỏ ai).
 * LƯU Ý: nếu ghi DB lỗi, u1_host/u2_host toàn 0 nên Elo lưu trong phiên thành 0.
 */
/* Gửi OP_TCP_MATCH_PAUSED cho đối thủ còn online và mọi khán giả (B6) */
static void notify_match_paused(server_ctx_t *ctx, const battle_session_t *b, uint8_t paused_slot) {
    tcp_match_paused_t mp;
    size_t i;

    memset(&mp, 0, sizeof(mp));
    mp.slot = paused_slot;
    mp.grace_sec = ctx->reconnect_grace_sec;

    for (i = 0; i < MAX_PLAYERS_PER_ROOM; i++) {
        if ((uint8_t)i != paused_slot) {
            client_session_t *opp = sess_find_by_user(&ctx->sm, b->players[i].user_id);
            queue_to_session(ctx, opp, OP_TCP_MATCH_PAUSED, STATUS_OK, &mp, sizeof(mp));
        }
    }
    for (i = 0; i < MAX_SPECTATORS_PER_BATTLE; i++) {
        if (b->spectators[i].active) {
            client_session_t *sp = sess_find_by_user(&ctx->sm, b->spectators[i].user_id);
            queue_to_session(ctx, sp, OP_TCP_MATCH_PAUSED, STATUS_OK, &mp, sizeof(mp));
        }
    }
}

/* Gửi OP_TCP_MATCH_RESUMED cho cả 2 đấu sĩ và mọi khán giả (B6) */
static void notify_match_resumed(server_ctx_t *ctx, const battle_session_t *b, uint8_t countdown_sec) {
    tcp_match_resumed_t mr;
    size_t i;

    memset(&mr, 0, sizeof(mr));
    mr.countdown_sec = countdown_sec;

    for (i = 0; i < MAX_PLAYERS_PER_ROOM; i++) {
        client_session_t *pl = sess_find_by_user(&ctx->sm, b->players[i].user_id);
        queue_to_session(ctx, pl, OP_TCP_MATCH_RESUMED, STATUS_OK, &mr, sizeof(mr));
    }
    for (i = 0; i < MAX_SPECTATORS_PER_BATTLE; i++) {
        if (b->spectators[i].active) {
            client_session_t *sp = sess_find_by_user(&ctx->sm, b->spectators[i].user_id);
            queue_to_session(ctx, sp, OP_TCP_MATCH_RESUMED, STATUS_OK, &mr, sizeof(mr));
        }
    }
}

static void finish_battle(server_ctx_t *ctx, battle_session_t *b, uint32_t skip_user_id) {
    elo_match_record_t rec;
    tcp_elo_update_t u1_host, u2_host;
    tcp_elo_update_t u1_net, u2_net;
    tcp_game_over_t over;
    client_session_t *s1, *s2;
    uint32_t room_id = b->room_id;

    memset(&rec, 0, sizeof(rec));
    memset(&u1_host, 0, sizeof(u1_host));
    memset(&u2_host, 0, sizeof(u2_host));
    rec.p1_id = b->players[0].user_id;
    rec.p2_id = b->players[1].user_id;
    rec.winner_id = b->winner_user_id;
    rec.p1_hp = b->players[0].hp;
    rec.p2_hp = b->players[1].hp;
    rec.map_id = b->map_id;
    rec.mode_flags = b->mode_flags;
    rec.end_reason = b->end_reason;

    /* [1] ghi kết quả và Elo trong một transaction */
    if (elo_db_record_match(ctx->db, &rec, &u1_host, &u2_host) == 0) {
        elo_pack_update(u1_host.old_elo, u1_host.new_elo, u1_host.delta, &u1_net);
        elo_pack_update(u2_host.old_elo, u2_host.new_elo, u2_host.delta, &u2_net);
        /* Để ROOM_UPDATE sau trận hiện đúng Elo mới khi rematch */
        room_set_player_elo(&ctx->rm, rec.p1_id, u1_host.new_elo);
        room_set_player_elo(&ctx->rm, rec.p2_id, u2_host.new_elo);
    } else {
        memset(&u1_net, 0, sizeof(u1_net));
        memset(&u2_net, 0, sizeof(u2_net));
    }

    /* [2] gói GAME_OVER dùng chung cho cả hai người */
    memset(&over, 0, sizeof(over));
    over.winner_user_id = htonl(b->winner_user_id);
    over.reason = b->end_reason;
    over.p1_hp = b->players[0].hp;
    over.p2_hp = b->players[1].hp;

    s1 = sess_find_by_user(&ctx->sm, rec.p1_id);
    if (s1 != NULL && rec.p1_id != skip_user_id) {
        s1->elo = u1_host.new_elo;
        if (rec.winner_id == rec.p1_id) {
            s1->wins++;
        } else if (rec.winner_id == rec.p2_id) {
            s1->losses++;
        }
        queue_to_session(ctx, s1, OP_TCP_GAME_OVER, STATUS_OK, &over, sizeof(over));
        queue_to_session(ctx, s1, OP_TCP_ELO_UPDATE, STATUS_OK, &u1_net, sizeof(u1_net));
        s1->state = SESS_IN_ROOM;
    }

    s2 = sess_find_by_user(&ctx->sm, rec.p2_id);
    if (s2 != NULL && rec.p2_id != skip_user_id) {
        s2->elo = u2_host.new_elo;
        if (rec.winner_id == rec.p2_id) {
            s2->wins++;
        } else if (rec.winner_id == rec.p1_id) {
            s2->losses++;
        }
        queue_to_session(ctx, s2, OP_TCP_GAME_OVER, STATUS_OK, &over, sizeof(over));
        queue_to_session(ctx, s2, OP_TCP_ELO_UPDATE, STATUS_OK, &u2_net, sizeof(u2_net));
        s2->state = SESS_IN_ROOM;
    }

    /* Gửi GAME_OVER cho khán giả (KHÔNG gửi ELO_UPDATE), trả về sảnh */
    {
        size_t si;
        for (si = 0; si < MAX_SPECTATORS_PER_BATTLE; si++) {
            if (b->spectators[si].active) {
                client_session_t *sp = sess_find_by_user(&ctx->sm, b->spectators[si].user_id);
                if (sp != NULL && sp->state == SESS_SPECTATING) {
                    queue_to_session(ctx, sp, OP_TCP_GAME_OVER, STATUS_OK, &over, sizeof(over));
                    sp->state = SESS_IN_LOBBY;
                    sp->room_id = 0;
                    lobby_chat_replay(&ctx->sm.lobby_chat, sp);
                    sync_epoll_events(ctx, sp);
                }
            }
        }
    }

    /* Chốt tệp replay trước khi xoá ô trận */
    replay_rec_finish(&b->rec);
    /* Giữ phòng ở ROOM_FULL (reset ready=0) để hỗ trợ rematch.
     * Nếu có người chơi đang mất kết nối (chưa room_leave vì chờ reconnect B6), gỡ khỏi phòng. */
    room_end_battle(&ctx->rm, room_id);
    battle_remove(b);
    if (s1 == NULL || rec.p1_id == skip_user_id) {
        uint32_t lid = 0, ruid = 0;
        int destroyed = 0;
        room_leave(&ctx->rm, rec.p1_id, &lid, &destroyed, &ruid);
    }
    if (s2 == NULL || rec.p2_id == skip_user_id) {
        uint32_t lid = 0, ruid = 0;
        int destroyed = 0;
        room_leave(&ctx->rm, rec.p2_id, &lid, &destroyed, &ruid);
    }
    if (room_find_by_id(&ctx->rm, room_id) != NULL) {
        send_room_update(ctx, room_id);
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [4] RỜI PHÒNG / NGẮT KẾT NỐI
 * ══════════════════════════════════════════════════════════════════════════ */

/* Tự rời phòng (ROOM_LEAVE, LOGOUT). Đang đấu mà rời thì tính là đầu hàng. */
static void handle_user_leave_room(server_ctx_t *ctx, client_session_t *s, int send_lobby_replay) {
    uint32_t left_room_id = 0;
    uint32_t rem_uid = 0;
    int destroyed = 0;
    battle_session_t *b;

    b = battle_find_by_user(&ctx->bm, s->user_id);
    if (b != NULL) {
        battle_forfeit_user(&ctx->bm, s->user_id, END_REASON_SURRENDER);
        finish_battle(ctx, b, 0u);
    }

    if (room_leave(&ctx->rm, s->user_id, &left_room_id, &destroyed, &rem_uid) == STATUS_OK) {
        s->room_id = 0;
        s->state = SESS_IN_LOBBY;
        if (!destroyed) {
            send_room_update(ctx, left_room_id);
        }
        if (send_lobby_replay) {
            lobby_chat_replay(&ctx->sm.lobby_chat, s);
            sync_epoll_events(ctx, s);
        }
    }
}

/* Tự tạo phòng và bắt đầu trận khi ghép được cặp Ranked (B5) */
static void process_matchmaking(server_ctx_t *ctx, uint64_t now_ms) {
    mm_pair_t pair;

    while (mm_try_match(&ctx->mm, now_ms, &pair)) {
        client_session_t *sa = sess_find_by_user(&ctx->sm, pair.a.user_id);
        client_session_t *sb = sess_find_by_user(&ctx->sm, pair.b.user_id);
        room_player_t p1, p2;
        tcp_room_create_req_t creq;
        uint32_t room_id = 0;
        int started = 0;
        tcp_game_start_t p1_start, p2_start;
        tcp_match_found_t mf_a, mf_b;
        room_t *r;
        battle_session_t *b;

        if (sa == NULL || sb == NULL ||
            sa->state != SESS_IN_QUEUE || sb->state != SESS_IN_QUEUE) {
            if (sa != NULL && sa->state == SESS_IN_QUEUE) {
                mm_enqueue(&ctx->mm, sa->user_id, sa->elo, sa->username,
                           pair.a.map_pref, pair.a.mode_flags, pair.a.joined_ms);
            }
            if (sb != NULL && sb->state == SESS_IN_QUEUE) {
                mm_enqueue(&ctx->mm, sb->user_id, sb->elo, sb->username,
                           pair.b.map_pref, pair.b.mode_flags, pair.b.joined_ms);
            }
            break;
        }

        memset(&p1, 0, sizeof(p1));
        p1.user_id = sa->user_id;
        p1.elo = sa->elo;
        util_copy_str(p1.username, sizeof(p1.username), sa->username);

        memset(&p2, 0, sizeof(p2));
        p2.user_id = sb->user_id;
        p2.elo = sb->elo;
        util_copy_str(p2.username, sizeof(p2.username), sb->username);

        memset(&creq, 0, sizeof(creq));
        snprintf(creq.room_name, sizeof(creq.room_name), "Ranked-%u-%u", sa->user_id, sb->user_id);
        creq.map_id = pair.resolved_map_id;
        creq.mode_flags = pair.resolved_mode_flags;

        if (room_create(&ctx->rm, &p1, &creq, &room_id) != STATUS_OK ||
            room_join(&ctx->rm, room_id, &p2) != STATUS_OK) {
            /* Hết 20 phòng -> trả lại hàng đợi chờ vòng sau */
            mm_enqueue(&ctx->mm, sa->user_id, sa->elo, sa->username,
                       pair.a.map_pref, pair.a.mode_flags, pair.a.joined_ms);
            mm_enqueue(&ctx->mm, sb->user_id, sb->elo, sb->username,
                       pair.b.map_pref, pair.b.mode_flags, pair.b.joined_ms);
            break;
        }

        sa->room_id = room_id;
        sb->room_id = room_id;
        sa->state = SESS_IN_ROOM;
        sb->state = SESS_IN_ROOM;

        room_set_ready(&ctx->rm, sa->user_id, 1u, ctx->udp_port, &started, &p1_start, &p2_start);
        room_set_ready(&ctx->rm, sb->user_id, 1u, ctx->udp_port, &started, &p1_start, &p2_start);
        r = room_find_by_id(&ctx->rm, room_id);
        if (!started || r == NULL) {
            break;
        }
        b = battle_start(&ctx->bm, r, ctx->countdown_sec, now_ms);
        if (b == NULL) {
            room_end_battle(&ctx->rm, room_id);
            break;
        }
        battle_set_grace_ms(b, (uint32_t)ctx->reconnect_grace_sec * 1000u);
        (void)replay_rec_start(&b->rec, ctx->replay_dir, ctx->next_match_id++, b->map_id, b->mode_flags);

        memset(&mf_a, 0, sizeof(mf_a));
        mf_a.room_id = htonl(room_id);
        util_copy_str(mf_a.opponent_name, sizeof(mf_a.opponent_name), sb->username);
        memset(&mf_b, 0, sizeof(mf_b));
        mf_b.room_id = htonl(room_id);
        util_copy_str(mf_b.opponent_name, sizeof(mf_b.opponent_name), sa->username);

        send_room_update(ctx, room_id);
        queue_to_session(ctx, sa, OP_TCP_MATCH_FOUND, STATUS_OK, &mf_a, sizeof(mf_a));
        queue_to_session(ctx, sb, OP_TCP_MATCH_FOUND, STATUS_OK, &mf_b, sizeof(mf_b));
        sa->state = SESS_IN_BATTLE;
        sb->state = SESS_IN_BATTLE;
        queue_to_session(ctx, sa, OP_TCP_GAME_START, STATUS_OK, &p1_start, sizeof(p1_start));
        queue_to_session(ctx, sb, OP_TCP_GAME_START, STATUS_OK, &p2_start, sizeof(p2_start));
    }
}

/* Đứt TCP:  đang đấu? xử thua ─▶ đang ở phòng? rời phòng ─▶ gỡ khỏi epoll ─▶ xoá phiên */
static void disconnect_client(server_ctx_t *ctx, client_session_t *s) {
    if (s->user_id != 0) {
        if (s->state == SESS_SPECTATING) {
            battle_remove_spectator(&ctx->bm, s->user_id);
        } else if (s->state == SESS_IN_QUEUE) {
            mm_remove(&ctx->mm, s->user_id);
        } else {
            battle_session_t *b = battle_find_by_user(&ctx->bm, s->user_id);
            uint32_t left_room_id = 0;
            uint32_t rem_uid = 0;
            int destroyed = 0;

            if (b != NULL) {
                if (!b->finished && ctx->reconnect_grace_sec > 0u) {
                    uint8_t pslot = 0u;
                    if (battle_pause_player(b, s->user_id, util_now_ms(), &pslot)) {
                        notify_match_paused(ctx, b, pslot);
                    }
                    /* Giữ nguyên phòng và trận đấu trong grace period; không rời phòng, không xử thua */
                } else {
                    battle_forfeit_user(&ctx->bm, s->user_id, END_REASON_DISCONNECT);
                    finish_battle(ctx, b, s->user_id);
                    if (room_leave(&ctx->rm, s->user_id, &left_room_id, &destroyed, &rem_uid) == STATUS_OK && !destroyed) {
                        send_room_update(ctx, left_room_id);
                    }
                }
            } else {
                if (room_leave(&ctx->rm, s->user_id, &left_room_id, &destroyed, &rem_uid) == STATUS_OK && !destroyed) {
                    send_room_update(ctx, left_room_id);
                }
            }
        }
    }
    if (s->peer_ip_net != 0u) {
        rate_on_tcp_disconnect(&ctx->rl, s->peer_ip_net);
    }
    epoll_ctl(ctx->epoll_fd, EPOLL_CTL_DEL, s->fd, NULL);
    sess_remove(s);
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [5] CHAT
 * ══════════════════════════════════════════════════════════════════════════ */

/*
 * CHAT_MSG (290 byte)
 *    ─▶ ghi đè sender bằng tên của phiên (chống giả mạo) ─▶ cắt msg_len <= 256
 *         ├─ đang ở phòng : chỉ 2 người trong phòng nhận
 *         └─ đang ở sảnh  : lưu ring buffer, phát cho mọi người ở sảnh
 */
static void handle_chat_msg(server_ctx_t *ctx, client_session_t *s,
                            const uint8_t *payload, uint32_t len) {
    tcp_chat_msg_t msg;
    uint16_t mlen;
    room_t *r;

    if (len != sizeof(tcp_chat_msg_t)) {
        queue_to_session(ctx, s, OP_TCP_CHAT_MSG, STATUS_ERR_INVALID, NULL, 0);
        return;
    }
    memcpy(&msg, payload, sizeof(msg));
    /* Chống giả mạo tên người gửi */
    util_copy_str(msg.sender, sizeof(msg.sender), s->username);
    mlen = ntohs(msg.msg_len);
    if (mlen > MAX_CHAT_MSG_LEN) {
        mlen = (uint16_t)MAX_CHAT_MSG_LEN;
    }
    msg.msg_len = htons(mlen);
    if (mlen < MAX_CHAT_MSG_LEN) {
        memset(msg.text + mlen, 0, MAX_CHAT_MSG_LEN - mlen);
    }

    r = room_find_by_user(&ctx->rm, s->user_id);
    if (r != NULL) {
        /* Chat trong phòng: chỉ gửi cho 2 thành viên phòng */
        send_to_room(ctx, r, OP_TCP_CHAT_MSG, &msg, sizeof(msg));
        return;
    }

    if (s->state == SESS_IN_LOBBY) {
        size_t i;
        lobby_chat_push(&ctx->sm.lobby_chat, &msg);
        for (i = 0; i < MAX_ONLINE_USERS; i++) {
            client_session_t *dst = &ctx->sm.slots[i];
            if (dst->active && dst->state == SESS_IN_LOBBY) {
                queue_to_session(ctx, dst, OP_TCP_CHAT_MSG, STATUS_OK, &msg, sizeof(msg));
            }
        }
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [6] LỆNH TCP
 * ══════════════════════════════════════════════════════════════════════════ */

/*
 * Phân loại 1 frame TCP theo opcode
 *
 * ┌───────────────────────────┬────────────┬─────────────────────────────────────┐
 * │ Opcode (OP_TCP_...)       │ Đăng nhập? │ Xử lý                               │
 * ├───────────────────────────┼────────────┼─────────────────────────────────────┤
 * │ PING                      │ không      │ trả PONG                            │
 * │ REGISTER, LOGIN           │ không      │ auth.c                              │
 * │ LOGOUT                    │ có         │ rời phòng + auth_handle_logout      │
 * │ ROOM_LIST / CREATE / JOIN │ có         │ room.c                              │
 * │ ROOM_LEAVE                │ có         │ handle_user_leave_room              │
 * │ ROOM_READY                │ có         │ room.c, đủ 2 Ready thì battle_start │
 * │ SURRENDER                 │ có         │ battle_forfeit_user + finish_battle │
 * │ LEADERBOARD               │ có         │ elo.c                               │
 * │ CHAT_MSG                  │ có         │ handle_chat_msg                     │
 * │ khác                      │            │ trả STATUS_ERR_INVALID              │
 * └───────────────────────────┴────────────┴─────────────────────────────────────┘
 */
static void dispatch_tcp_frame(server_ctx_t *ctx, client_session_t *s,
                               const tcp_header_t *hdr,
                               const uint8_t *payload,
                               uint64_t now_ms) {
    uint8_t status;

    if (!rate_is_exempt(&ctx->rl, s->peer_ip_net)) {
        if (!tb_take(&s->frame_bucket, now_ms)) {
            ctx->rl.total_tcp_rejected++;
            queue_to_session(ctx, s, hdr->opcode, STATUS_ERR_RATE_LIMIT, NULL, 0);
            return;
        }
        if (hdr->opcode == OP_TCP_CHAT_MSG && !tb_take(&s->chat_bucket, now_ms)) {
            ctx->rl.total_tcp_rejected++;
            queue_to_session(ctx, s, OP_TCP_CHAT_MSG, STATUS_ERR_RATE_LIMIT, NULL, 0);
            return;
        }
    }

    if (hdr->opcode == OP_TCP_PING) {
        queue_to_session(ctx, s, OP_TCP_PONG, STATUS_OK, NULL, 0);
        return;
    }
    if (hdr->opcode == OP_TCP_REGISTER_REQ) {
        tcp_auth_req_t req;
        if (hdr->length != sizeof(req)) {
            queue_to_session(ctx, s, OP_TCP_REGISTER_RESP, STATUS_ERR_INVALID, NULL, 0);
            return;
        }
        memcpy(&req, payload, sizeof(req));
        status = auth_handle_register(ctx->db, &req);
        queue_to_session(ctx, s, OP_TCP_REGISTER_RESP, status, NULL, 0);
        return;
    }
    if (hdr->opcode == OP_TCP_LOGIN_REQ) {
        tcp_auth_req_t req;
        tcp_login_resp_t resp;
        if (hdr->length != sizeof(req)) {
            queue_to_session(ctx, s, OP_TCP_LOGIN_RESP, STATUS_ERR_INVALID, NULL, 0);
            return;
        }
        memcpy(&req, payload, sizeof(req));
        status = auth_handle_login(&ctx->sm, ctx->db, s, &req, &resp);
        if (status == STATUS_OK) {
            queue_to_session(ctx, s, OP_TCP_LOGIN_RESP, STATUS_OK, &resp, sizeof(resp));
            lobby_chat_replay(&ctx->sm.lobby_chat, s);
            sync_epoll_events(ctx, s);
        } else {
            queue_to_session(ctx, s, OP_TCP_LOGIN_RESP, status, NULL, 0);
        }
        return;
    }

    /* Các lệnh bên dưới yêu cầu đã đăng nhập */
    if (s->state == SESS_UNAUTH) {
        queue_to_session(ctx, s, hdr->opcode, STATUS_ERR_UNAUTHORIZED, NULL, 0);
        return;
    }

    switch (hdr->opcode) {
        case OP_TCP_LOGOUT_REQ:  /* --- tài khoản --- */
            if (s->state == SESS_SPECTATING) {
                battle_remove_spectator(&ctx->bm, s->user_id);
            } else if (s->state == SESS_IN_QUEUE) {
                mm_remove(&ctx->mm, s->user_id);
            } else {
                handle_user_leave_room(ctx, s, 0);
            }
            auth_handle_logout(s);
            queue_to_session(ctx, s, OP_TCP_LOGOUT_RESP, STATUS_OK, NULL, 0);
            break;

        /* --- phòng --- */
        case OP_TCP_ROOM_LIST_REQ: {
            uint8_t buf[2u + MAX_ROOMS * sizeof(tcp_room_info_t)];
            size_t len = room_serialize_list(&ctx->rm, buf, sizeof(buf));
            queue_to_session(ctx, s, OP_TCP_ROOM_LIST_RESP, STATUS_OK, buf, (uint32_t)len);
            break;
        }

        case OP_TCP_ROOM_CREATE_REQ: {
            tcp_room_create_req_t req;
            room_player_t host;
            uint32_t room_id = 0;

            if (hdr->length != sizeof(req)) {
                queue_to_session(ctx, s, OP_TCP_ROOM_CREATE_RESP, STATUS_ERR_INVALID, NULL, 0);
                break;
            }
            memcpy(&req, payload, sizeof(req));
            memset(&host, 0, sizeof(host));
            host.user_id = s->user_id;
            host.elo = s->elo;
            util_copy_str(host.username, sizeof(host.username), s->username);

            status = room_create(&ctx->rm, &host, &req, &room_id);
            if (status == STATUS_OK) {
                tcp_room_id_t resp;
                resp.room_id = htonl(room_id);
                s->room_id = room_id;
                s->state = SESS_IN_ROOM;
                queue_to_session(ctx, s, OP_TCP_ROOM_CREATE_RESP, STATUS_OK, &resp, sizeof(resp));
                send_room_update(ctx, room_id);
            } else {
                queue_to_session(ctx, s, OP_TCP_ROOM_CREATE_RESP, status, NULL, 0);
            }
            break;
        }

        case OP_TCP_ROOM_JOIN_REQ: {
            tcp_room_id_t req;
            room_player_t guest;
            uint32_t room_id;

            if (hdr->length != sizeof(req)) {
                queue_to_session(ctx, s, OP_TCP_ROOM_JOIN_RESP, STATUS_ERR_INVALID, NULL, 0);
                break;
            }
            memcpy(&req, payload, sizeof(req));
            room_id = ntohl(req.room_id);

            memset(&guest, 0, sizeof(guest));
            guest.user_id = s->user_id;
            guest.elo = s->elo;
            util_copy_str(guest.username, sizeof(guest.username), s->username);

            status = room_join(&ctx->rm, room_id, &guest);
            if (status == STATUS_OK) {
                s->room_id = room_id;
                s->state = SESS_IN_ROOM;
                /* 0x15 trả 0B, sau đó server gửi ROOM_UPDATE cho cả 2 người */
                queue_to_session(ctx, s, OP_TCP_ROOM_JOIN_RESP, STATUS_OK, NULL, 0);
                send_room_update(ctx, room_id);
            } else {
                queue_to_session(ctx, s, OP_TCP_ROOM_JOIN_RESP, status, NULL, 0);
            }
            break;
        }

        case OP_TCP_ROOM_LEAVE_REQ:
            handle_user_leave_room(ctx, s, 1);
            break;

        /*
         * Ready ─▶ cập nhật cờ ─▶ gửi ROOM_UPDATE
         *       └─ cả 2 Ready: tạo trận, gửi GAME_START (mỗi người một token riêng)
         */
        case OP_TCP_ROOM_READY_REQ: {
            uint8_t ready;
            int started = 0;
            tcp_game_start_t gs1, gs2;
            room_t *r;

            if (hdr->length != ROOM_READY_PAYLOAD_LEN) {
                queue_to_session(ctx, s, OP_TCP_ROOM_UPDATE, STATUS_ERR_INVALID, NULL, 0);
                break;
            }
            ready = payload[0] ? 1u : 0u;
            status = room_set_ready(&ctx->rm, s->user_id, ready, ctx->udp_port,
                                    &started, &gs1, &gs2);
            if (status != STATUS_OK) {
                queue_to_session(ctx, s, OP_TCP_ROOM_UPDATE, status, NULL, 0);
                break;
            }
            r = room_find_by_user(&ctx->rm, s->user_id);
            if (r != NULL) {
                send_room_update(ctx, r->room_id);
            }
            if (started && r != NULL) {
                client_session_t *s1 = sess_find_by_user(&ctx->sm, r->p1.user_id);
                client_session_t *s2 = sess_find_by_user(&ctx->sm, r->p2.user_id);

                gs1.countdown_sec = ctx->countdown_sec;
                gs2.countdown_sec = ctx->countdown_sec;
                battle_session_t *b = battle_start(&ctx->bm, r, ctx->countdown_sec, now_ms);
                battle_set_grace_ms(b, (uint32_t)ctx->reconnect_grace_sec * 1000u);
                if (b != NULL) {
                    (void)replay_rec_start(&b->rec, ctx->replay_dir, ctx->next_match_id++, b->map_id, b->mode_flags);
                }

                if (s1 != NULL) {
                    s1->state = SESS_IN_BATTLE;
                    queue_to_session(ctx, s1, OP_TCP_GAME_START, STATUS_OK, &gs1, sizeof(gs1));
                }
                if (s2 != NULL) {
                    s2->state = SESS_IN_BATTLE;
                    queue_to_session(ctx, s2, OP_TCP_GAME_START, STATUS_OK, &gs2, sizeof(gs2));
                }
            }
            break;
        }

        /* --- trong trận / thông tin --- */
        case OP_TCP_SURRENDER_REQ: {
            battle_session_t *b = battle_find_by_user(&ctx->bm, s->user_id);
            if (b != NULL) {
                battle_forfeit_user(&ctx->bm, s->user_id, END_REASON_SURRENDER);
                finish_battle(ctx, b, 0u);
            }
            break;
        }

        case OP_TCP_LEADERBOARD_REQ: {
            uint8_t buf[2u + MAX_LEADERBOARD_ITEMS * sizeof(tcp_leaderboard_entry_t)];
            tcp_leaderboard_entry_t entries[MAX_LEADERBOARD_ITEMS];
            size_t count = 0;
            uint16_t count_net;

            if (elo_db_get_leaderboard(ctx->db, entries, MAX_LEADERBOARD_ITEMS, &count) != 0) {
                queue_to_session(ctx, s, OP_TCP_LEADERBOARD_RESP, STATUS_ERR_INTERNAL, NULL, 0);
                break;
            }
            count_net = htons((uint16_t)count);
            memcpy(buf, &count_net, sizeof(count_net));
            if (count > 0) {
                memcpy(buf + sizeof(count_net), entries, count * sizeof(entries[0]));
            }
            queue_to_session(ctx, s, OP_TCP_LEADERBOARD_RESP, STATUS_OK,
                             buf, (uint32_t)(sizeof(count_net) + count * sizeof(entries[0])));
            break;
        }

        case OP_TCP_CHAT_MSG:
            handle_chat_msg(ctx, s, payload, hdr->length);
            break;

        case OP_TCP_SPECTATE_REQ: {
            tcp_room_id_t req;
            uint32_t room_id;
            battle_session_t *b;
            uint32_t spec_token = 0;
            tcp_game_start_t resp;

            if (hdr->length != sizeof(req)) {
                queue_to_session(ctx, s, OP_TCP_SPECTATE_RESP, STATUS_ERR_INVALID, NULL, 0);
                break;
            }
            if (s->state != SESS_IN_LOBBY) {
                queue_to_session(ctx, s, OP_TCP_SPECTATE_RESP, STATUS_ERR_BAD_STATE, NULL, 0);
                break;
            }
            memcpy(&req, payload, sizeof(req));
            room_id = ntohl(req.room_id);
            b = battle_find_by_room(&ctx->bm, room_id);
            if (b == NULL) {
                queue_to_session(ctx, s, OP_TCP_SPECTATE_RESP, STATUS_ERR_NOT_FOUND, NULL, 0);
                break;
            }
            status = battle_add_spectator(b, s->user_id, now_ms, &spec_token);
            if (status != STATUS_OK) {
                queue_to_session(ctx, s, OP_TCP_SPECTATE_RESP, status, NULL, 0);
                break;
            }
            s->state = SESS_SPECTATING;
            s->room_id = room_id;
            memset(&resp, 0, sizeof(resp));
            resp.session_token = htonl(spec_token);
            resp.room_id = htonl(room_id);
            resp.udp_port = htons(ctx->udp_port);
            resp.your_slot = (uint8_t)SLOT_SPECTATOR;
            resp.map_id = b->map_id;
            resp.mode_flags = b->mode_flags;
            resp.countdown_sec = 0u;
            queue_to_session(ctx, s, OP_TCP_SPECTATE_RESP, STATUS_OK, &resp, sizeof(resp));
            break;
        }

        case OP_TCP_SPECTATE_LEAVE_REQ:
            if (s->state == SESS_SPECTATING) {
                battle_remove_spectator(&ctx->bm, s->user_id);
                s->state = SESS_IN_LOBBY;
                s->room_id = 0;
                lobby_chat_replay(&ctx->sm.lobby_chat, s);
                sync_epoll_events(ctx, s);
            }
            break;

        case OP_TCP_QUEUE_JOIN_REQ: {
            tcp_queue_join_req_t req;
            if (hdr->length != sizeof(req)) {
                queue_to_session(ctx, s, OP_TCP_QUEUE_JOIN_RESP, STATUS_ERR_INVALID, NULL, 0);
                break;
            }
            if (s->state != SESS_IN_LOBBY) {
                queue_to_session(ctx, s, OP_TCP_QUEUE_JOIN_RESP, STATUS_ERR_BAD_STATE, NULL, 0);
                break;
            }
            memcpy(&req, payload, sizeof(req));
            status = mm_enqueue(&ctx->mm, s->user_id, s->elo, s->username,
                                req.map_pref, req.mode_flags, now_ms);
            if (status == STATUS_OK) {
                s->state = SESS_IN_QUEUE;
            }
            queue_to_session(ctx, s, OP_TCP_QUEUE_JOIN_RESP, status, NULL, 0);
            if (status == STATUS_OK) {
                process_matchmaking(ctx, now_ms);
            }
            break;
        }

        case OP_TCP_QUEUE_LEAVE_REQ:
            if (s->state == SESS_IN_QUEUE) {
                mm_remove(&ctx->mm, s->user_id);
                s->state = SESS_IN_LOBBY;
                queue_to_session(ctx, s, OP_TCP_QUEUE_LEAVE_RESP, STATUS_OK, NULL, 0);
            } else {
                queue_to_session(ctx, s, OP_TCP_QUEUE_LEAVE_RESP, STATUS_ERR_BAD_STATE, NULL, 0);
            }
            break;

        case OP_TCP_RECONNECT_REQ: {
            tcp_reconnect_req_t req;
            battle_session_t *b;
            uint8_t slot = 0u;
            uint32_t new_token = 0u;
            tcp_game_start_t resp;

            if (hdr->length != sizeof(req)) {
                queue_to_session(ctx, s, OP_TCP_RECONNECT_RESP, STATUS_ERR_INVALID, NULL, 0);
                break;
            }
            if (s->state != SESS_IN_LOBBY) {
                queue_to_session(ctx, s, OP_TCP_RECONNECT_RESP, STATUS_ERR_BAD_STATE, NULL, 0);
                break;
            }
            memcpy(&req, payload, sizeof(req));
            b = battle_find_by_user(&ctx->bm, s->user_id);
            status = battle_resume_player(b, s->user_id, ntohl(req.session_token),
                                          ctx->countdown_sec, now_ms, &slot, &new_token);
            if (status != STATUS_OK) {
                queue_to_session(ctx, s, OP_TCP_RECONNECT_RESP, status, NULL, 0);
                break;
            }
            s->state = SESS_IN_BATTLE;
            s->room_id = b->room_id;

            memset(&resp, 0, sizeof(resp));
            resp.session_token = htonl(new_token);
            resp.room_id = htonl(b->room_id);
            resp.udp_port = htons(ctx->udp_port);
            resp.your_slot = slot;
            resp.map_id = b->map_id;
            resp.mode_flags = b->mode_flags;
            resp.countdown_sec = ctx->countdown_sec;
            queue_to_session(ctx, s, OP_TCP_RECONNECT_RESP, STATUS_OK, &resp, sizeof(resp));

            if (b->paused_mask == 0u) {
                notify_match_resumed(ctx, b, ctx->countdown_sec);
            }
            break;
        }

        case OP_TCP_REPLAY_LIST_REQ: {
            uint8_t buf[2u + MAX_REPLAY_LIST_ITEMS * sizeof(tcp_replay_info_t)];
            tcp_replay_info_t items[MAX_REPLAY_LIST_ITEMS];
            size_t count = replay_list_dir(ctx->replay_dir, items, MAX_REPLAY_LIST_ITEMS);
            uint16_t count_net = htons((uint16_t)count);

            memcpy(buf, &count_net, sizeof(count_net));
            if (count > 0u) {
                memcpy(buf + sizeof(count_net), items, count * sizeof(items[0]));
            }
            queue_to_session(ctx, s, OP_TCP_REPLAY_LIST_RESP, STATUS_OK,
                             buf, (uint32_t)(sizeof(count_net) + count * sizeof(items[0])));
            break;
        }

        case OP_TCP_REPLAY_DOWNLOAD_REQ: {
            tcp_replay_req_t req;
            tcp_replay_meta_t meta;
            uint32_t match_id;
            uint32_t total_bytes = 0u;
            uint32_t total_chunks = 0u;
            FILE *fp;

            if (hdr->length != sizeof(req)) {
                queue_to_session(ctx, s, OP_TCP_REPLAY_META, STATUS_ERR_INVALID, NULL, 0);
                break;
            }
            memcpy(&req, payload, sizeof(req));
            match_id = ntohl(req.match_id);

            if (s->replay_fp != NULL) {
                fclose(s->replay_fp);
                s->replay_fp = NULL;
            }
            fp = replay_open_download(ctx->replay_dir, match_id, &total_bytes, &total_chunks);
            if (fp == NULL) {
                queue_to_session(ctx, s, OP_TCP_REPLAY_META, STATUS_ERR_NOT_FOUND, NULL, 0);
                break;
            }
            s->replay_fp = fp;
            s->replay_chunk_idx = 0u;
            s->replay_total_chunks = total_chunks;

            meta.match_id = htonl(match_id);
            meta.total_bytes = htonl(total_bytes);
            meta.total_chunks = htonl(total_chunks);
            queue_to_session(ctx, s, OP_TCP_REPLAY_META, STATUS_OK, &meta, sizeof(meta));
            pump_replay_chunks(ctx, s);
            break;
        }

        default:
            queue_to_session(ctx, s, hdr->opcode, STATUS_ERR_INVALID, NULL, 0);
            break;
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [7] NHẬN MẠNG
 * ══════════════════════════════════════════════════════════════════════════ */

/* Nhận hết kết nối đang chờ (accept tới khi EAGAIN). Quá 64 phiên hoặc quá max_per_ip thì đóng ngay. */
static void accept_clients(server_ctx_t *ctx, uint64_t now_ms) {
    struct sockaddr_in peer;
    socklen_t plen;
    int cfd;

    for (;;) {
        client_session_t *s;
        struct epoll_event ev;
        int one = 1;

        plen = sizeof(peer);
        memset(&peer, 0, sizeof(peer));
        cfd = accept4(ctx->listen_fd, (struct sockaddr *)&peer, &plen, SOCK_NONBLOCK);
        if (cfd < 0) {
            break;
        }
        if (!rate_on_tcp_connect(&ctx->rl, peer.sin_addr.s_addr, now_ms)) {
            fprintf(stderr, "[RATE_LIMIT] rejected TCP connection from %s\n",
                    inet_ntoa(peer.sin_addr));
            close(cfd);
            continue;
        }
        s = sess_add(&ctx->sm, cfd);
        if (s == NULL) {
            rate_on_tcp_disconnect(&ctx->rl, peer.sin_addr.s_addr);
            close(cfd);
            continue;
        }
        s->peer_ip_net = peer.sin_addr.s_addr;
        tb_init(&s->frame_bucket, ctx->rl.cfg.max_tcp_fps, ctx->rl.cfg.max_tcp_burst, now_ms);
        tb_init(&s->chat_bucket, ctx->rl.cfg.max_chat_mps, ctx->rl.cfg.max_chat_burst, now_ms);

        setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        if (ctx->ssl_ctx != NULL && tcp_conn_attach_ssl(&s->conn, ctx->ssl_ctx) != 0) {
            rate_on_tcp_disconnect(&ctx->rl, peer.sin_addr.s_addr);
            sess_remove(s);
            continue;
        }
        memset(&ev, 0, sizeof(ev));
        ev.data.fd = cfd;
        ev.events = EPOLLIN;
        if (epoll_ctl(ctx->epoll_fd, EPOLL_CTL_ADD, cfd, &ev) != 0) {
            rate_on_tcp_disconnect(&ctx->rl, peer.sin_addr.s_addr);
            sess_remove(s);
        }
    }
}

/*
 * Đọc hết gói UDP đang chờ, lọc dần:
 *
 *   recvfrom ─▶ đủ 8 byte? ─▶ magic 0x55? ─▶ PING? ── có ──▶ trả PONG ngay (không cần trận)
 *                                              └─── không ─▶ battle_handle_udp
 */
static void drain_udp(server_ctx_t *ctx, uint64_t now_ms) {
    uint8_t buf[MAX_UDP_PACKET];
    struct sockaddr_in src;

    for (;;) {
        socklen_t slen = sizeof(src);
        ssize_t n = recvfrom(ctx->udp_fd, buf, sizeof(buf), 0,
                             (struct sockaddr *)&src, &slen);
        udp_header_t hdr;

        if (n < 0) {
            break;
        }
        if (n < (ssize_t)UDP_HEADER_LEN) {
            continue;
        }
        if (!rate_allow_udp(&ctx->rl, src.sin_addr.s_addr, now_ms)) {
            continue;
        }

        memcpy(&hdr, buf, UDP_HEADER_LEN);
        if (hdr.magic != (uint8_t)UDP_MAGIC) {
            continue;
        }
        hdr.seq = ntohs(hdr.seq);
        hdr.session_token = ntohl(hdr.session_token);

        if (hdr.opcode == OP_UDP_PING && (size_t)n == UDP_HEADER_LEN + sizeof(udp_ping_pkt_t)) {
            /* Giữ nguyên seq, token và client_send_ms để client đo RTT */
            net_udp_send_packet(ctx->udp_fd, &src, OP_UDP_PONG, hdr.seq, hdr.session_token,
                                buf + UDP_HEADER_LEN, sizeof(udp_ping_pkt_t));
            continue;
        }

        battle_handle_udp(&ctx->bm, ctx->udp_fd, &src, &hdr,
                          buf + UDP_HEADER_LEN, (size_t)n - UDP_HEADER_LEN, now_ms);
    }
}

/* Đọc gói LAN UDP Broadcast Discovery ("BKPV", 8B) và trả unicast ("BKPR", 48B) */
static void drain_discovery(server_ctx_t *ctx, uint64_t now_ms) {
    uint8_t buf[128];
    struct sockaddr_in src;

    for (;;) {
        socklen_t slen = sizeof(src);
        ssize_t n = recvfrom(ctx->disc_fd, buf, sizeof(buf), 0,
                             (struct sockaddr *)&src, &slen);
        lan_discover_req_t req;
        lan_discover_resp_t resp;
        size_t i;
        uint8_t online_count = 0;
        uint8_t room_count = 0;

        if (n < 0) {
            break;
        }
        if (!rate_allow_discovery(&ctx->rl, src.sin_addr.s_addr, now_ms)) {
            continue;
        }
        if (n != (ssize_t)sizeof(req)) {
            continue;
        }
        memcpy(&req, buf, sizeof(req));
        if (memcmp(req.magic, "BKPV", 4) != 0 || ntohs(req.version) != DISCOVERY_VERSION) {
            continue;
        }

        for (i = 0; i < MAX_ONLINE_USERS; i++) {
            if (ctx->sm.slots[i].active && ctx->sm.slots[i].state != SESS_UNAUTH) {
                online_count++;
            }
        }
        for (i = 0; i < MAX_ROOMS; i++) {
            if (ctx->rm.rooms[i].active) {
                room_count++;
            }
        }

        memset(&resp, 0, sizeof(resp));
        memcpy(resp.magic, "BKPR", 4);
        resp.tcp_port = htons(ctx->tcp_port);
        resp.udp_port = htons(ctx->udp_port);
        resp.online_count = online_count;
        resp.room_count = room_count;
        resp.flags = (ctx->ssl_ctx != NULL) ? (uint8_t)DISCOVERY_FLAG_TLS : 0u;
        util_copy_str(resp.server_name, sizeof(resp.server_name), ctx->server_name);

        sendto(ctx->disc_fd, &resp, sizeof(resp), 0,
               (const struct sockaddr *)&src, slen);
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [8] NHỊP 60HZ
 * ══════════════════════════════════════════════════════════════════════════ */

/*
 * Với mỗi trận đang chạy:
 *   battle_tick ─▶ đóng gói snapshot ─▶ gửi cho ai đã handshake ─▶ xong trận thì finish_battle
 */
static void tick_all_battles(server_ctx_t *ctx, uint64_t now_ms) {
    size_t i;

    for (i = 0; i < MAX_ROOMS; i++) {
        battle_session_t *b = &ctx->bm.sessions[i];
        world_snapshot_pkt_t snap;
        size_t p;

        if (!b->active) {
            continue;
        }

        battle_tick(b, now_ms);
        if (b->pause_notify_mask != 0u) {
            uint8_t ps;
            for (ps = 0u; ps < MAX_PLAYERS_PER_ROOM; ps++) {
                if ((b->pause_notify_mask & (1u << ps)) != 0u) {
                    notify_match_paused(ctx, b, ps);
                }
            }
            b->pause_notify_mask = 0u;
        }
        battle_pack_snapshot(b, &snap);
        if (b->paused_mask == 0u) {
            replay_rec_append(&b->rec, &snap);
        }

        for (p = 0; p < MAX_PLAYERS_PER_ROOM; p++) {
            if (b->players[p].udp_bound) {
                net_udp_send_packet(ctx->udp_fd, &b->players[p].udp_addr,
                                    OP_UDP_SNAPSHOT, b->snapshot_seq,
                                    b->players[p].session_token, &snap, sizeof(snap));
            }
        }
        /* Fan-out 1-N tới tối đa 4 khán giả đang xem */
        for (p = 0; p < MAX_SPECTATORS_PER_BATTLE; p++) {
            if (b->spectators[p].active && b->spectators[p].udp_bound) {
                net_udp_send_packet(ctx->udp_fd, &b->spectators[p].udp_addr,
                                    OP_UDP_SNAPSHOT, b->snapshot_seq,
                                    b->spectators[p].session_token, &snap, sizeof(snap));
            }
        }
        b->snapshot_seq++;

        if (b->finished) {
            finish_battle(ctx, b, 0u);
        }
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [9] MAIN: đọc tham số ─▶ khởi tạo ─▶ mở cổng ─▶ vòng lặp ─▶ dọn dẹp
 * ══════════════════════════════════════════════════════════════════════════ */

/*
 * Tham số dòng lệnh
 *
 *    --tcp-port N        (5500)            --db PATH          (data/bkpvp.db)
 *    --udp-port N        (5501)            --countdown S      (3, nhận 0..10)
 *    --discovery-port N  (5502, 0 = tắt)   --server-name S    (BKPvP-Arena-LAN)
 *    --max-per-ip N      (16)              --max-chat-mps N   (3)
 *    --max-udp-pps N     (150)             --trust-loopback B (1=miễn 127.0.0.1)
 */
int main(int argc, char **argv) {
    uint16_t tcp_port = TCP_PORT_DEFAULT;
    uint16_t udp_port = UDP_PORT_DEFAULT;
    uint16_t disc_port = DISCOVERY_PORT_DEFAULT;
    const char *server_name = "BKPvP-Arena-LAN";
    const char *replay_dir = "data/replays";
    const char *db_path = "data/bkpvp.db";
    int use_tls = 0;
    const char *cert_path = "certs/server.crt";
    const char *key_path = "certs/server.key";
    uint8_t countdown_sec = ROOM_DEFAULT_COUNTDOWN;
    uint8_t reconnect_grace_sec = DEFAULT_RECONNECT_GRACE_SEC;
    rate_config_t rate_cfg = rate_config_default();
    int i;
    static server_ctx_t ctx;   /* static: bộ đệm TCP của 64 phiên quá lớn cho stack */
    struct epoll_event ev;
    struct epoll_event events[MAX_EPOLL_EVENTS];
    uint8_t payload_buf[MAX_TCP_PAYLOAD];
    uint64_t tick_epoch_us;
    uint64_t tick_no = 1;
    uint64_t next_tick_us;

    /* ---- [9.1] tham số ---- */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--tcp-port") == 0 && i + 1 < argc) {
            tcp_port = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--udp-port") == 0 && i + 1 < argc) {
            udp_port = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--discovery-port") == 0 && i + 1 < argc) {
            disc_port = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--server-name") == 0 && i + 1 < argc) {
            server_name = argv[++i];
        } else if (strcmp(argv[i], "--replay-dir") == 0 && i + 1 < argc) {
            replay_dir = argv[++i];
        } else if (strcmp(argv[i], "--db") == 0 && i + 1 < argc) {
            db_path = argv[++i];
        } else if (strcmp(argv[i], "--countdown") == 0 && i + 1 < argc) {
            int val = atoi(argv[++i]);
            countdown_sec = (val >= 0 && val <= 10) ? (uint8_t)val : ROOM_DEFAULT_COUNTDOWN;
        } else if (strcmp(argv[i], "--max-per-ip") == 0 && i + 1 < argc) {
            int val = atoi(argv[++i]);
            if (val > 0) {
                rate_cfg.max_per_ip = (uint32_t)val;
            }
        } else if (strcmp(argv[i], "--max-chat-mps") == 0 && i + 1 < argc) {
            int val = atoi(argv[++i]);
            if (val > 0) {
                rate_cfg.max_chat_mps = (uint32_t)val;
                if (rate_cfg.max_chat_burst < rate_cfg.max_chat_mps) {
                    rate_cfg.max_chat_burst = rate_cfg.max_chat_mps;
                }
            }
        } else if (strcmp(argv[i], "--max-udp-pps") == 0 && i + 1 < argc) {
            int val = atoi(argv[++i]);
            if (val > 0) {
                rate_cfg.max_udp_pps = (uint32_t)val;
                rate_cfg.max_udp_burst = (uint32_t)val;
            }
        } else if (strcmp(argv[i], "--trust-loopback") == 0 && i + 1 < argc) {
            rate_cfg.trust_loopback = (atoi(argv[++i]) != 0) ? 1u : 0u;
        } else if (strcmp(argv[i], "--reconnect-grace-sec") == 0 && i + 1 < argc) {
            int val = atoi(argv[++i]);
            reconnect_grace_sec = (val >= 0 && val <= 60) ? (uint8_t)val : DEFAULT_RECONNECT_GRACE_SEC;
        } else if (strcmp(argv[i], "--tls") == 0) {
            use_tls = 1;
        } else if (strcmp(argv[i], "--cert") == 0 && i + 1 < argc) {
            cert_path = argv[++i];
        } else if (strcmp(argv[i], "--key") == 0 && i + 1 < argc) {
            key_path = argv[++i];
        }
    }

    /* ---- [9.2] khởi tạo module và CSDL ---- */
    srand((unsigned)time(NULL));
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN); /* Bắt buộc cho SSL_write() trên socket đã đóng */

    ctx.disc_fd = -1;
    ctx.tcp_port = tcp_port;
    ctx.udp_port = udp_port;
    ctx.countdown_sec = countdown_sec;
    ctx.reconnect_grace_sec = reconnect_grace_sec;
    ctx.server_name = server_name;
    ctx.replay_dir = replay_dir;
    (void)replay_ensure_dir(ctx.replay_dir);
    ctx.next_match_id = replay_next_match_id(ctx.replay_dir);

    sess_mgr_init(&ctx.sm);
    room_mgr_init(&ctx.rm);
    battle_mgr_init(&ctx.bm);
    rate_limiter_init(&ctx.rl, &rate_cfg);
    mm_init(&ctx.mm);
    ctx.last_mm_ms = util_now_ms();

    if (db_open(&ctx.db, db_path) != 0) {
        fprintf(stderr, "Failed to open DB (%s)\n", db_path);
        return 1;
    }

    if (use_tls) {
        ctx.ssl_ctx = SSL_CTX_new(TLS_server_method());
        if (ctx.ssl_ctx == NULL) {
            fprintf(stderr, "Failed to create OpenSSL SSL_CTX\n");
            sqlite3_close(ctx.db);
            return 1;
        }
        SSL_CTX_set_min_proto_version(ctx.ssl_ctx, TLS1_2_VERSION);
        SSL_CTX_set_mode(ctx.ssl_ctx,
                         SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
        if (SSL_CTX_use_certificate_file(ctx.ssl_ctx, cert_path, SSL_FILETYPE_PEM) != 1 ||
            SSL_CTX_use_PrivateKey_file(ctx.ssl_ctx, key_path, SSL_FILETYPE_PEM) != 1 ||
            SSL_CTX_check_private_key(ctx.ssl_ctx) != 1) {
            fprintf(stderr, "Failed to load TLS cert/key (%s, %s)\n", cert_path, key_path);
            ERR_print_errors_fp(stderr);
            SSL_CTX_free(ctx.ssl_ctx);
            ctx.ssl_ctx = NULL;
            sqlite3_close(ctx.db);
            return 1;
        }
    }

    /* ---- [9.3] mở socket và đăng ký vào epoll ---- */
    ctx.listen_fd = net_bind(SOCK_STREAM, tcp_port);
    ctx.udp_fd = net_bind(SOCK_DGRAM, udp_port);
    ctx.epoll_fd = epoll_create1(0);
    if (ctx.udp_fd < 0 || ctx.epoll_fd < 0 || listen(ctx.listen_fd, 64) != 0) {
        fprintf(stderr, "Failed to initialize sockets/epoll (tcp=%u, udp=%u)\n",
                (unsigned)tcp_port, (unsigned)udp_port);
        return 1;
    }

    memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN;
    ev.data.fd = ctx.listen_fd;
    epoll_ctl(ctx.epoll_fd, EPOLL_CTL_ADD, ctx.listen_fd, &ev);

    ev.data.fd = ctx.udp_fd;
    epoll_ctl(ctx.epoll_fd, EPOLL_CTL_ADD, ctx.udp_fd, &ev);

    if (disc_port > 0) {
        ctx.disc_fd = net_bind(SOCK_DGRAM, disc_port);
        if (ctx.disc_fd >= 0) {
            int bcast = 1;
            setsockopt(ctx.disc_fd, SOL_SOCKET, SO_BROADCAST, &bcast, sizeof(bcast));
            ev.data.fd = ctx.disc_fd;
            epoll_ctl(ctx.epoll_fd, EPOLL_CTL_ADD, ctx.disc_fd, &ev);
        } else {
            fprintf(stderr, "Warning: discovery port %u unavailable; LAN discovery disabled\n",
                    (unsigned)disc_port);
        }
    }

    printf("BKPvP Arena Server listening (TCP:%u%s, UDP:%u, DISC:%u, countdown=%us, grace=%us)\n",
           (unsigned)tcp_port, (ctx.ssl_ctx != NULL ? "+TLS" : ""), (unsigned)udp_port,
           (unsigned)(ctx.disc_fd >= 0 ? disc_port : 0),
           (unsigned)countdown_sec, (unsigned)reconnect_grace_sec);
    fflush(stdout);

    tick_epoch_us = util_now_us();
    next_tick_us = tick_deadline_us(tick_epoch_us, tick_no);

    /* ---- [9.4] vòng lặp chính ---- */
    while (g_running) {
        uint64_t now_us = util_now_us();
        uint64_t now_ms;
        /* Làm tròn lên để không quay vòng bận trong < 1ms cuối */
        int timeout_ms = (next_tick_us > now_us) ? (int)((next_tick_us - now_us + 999u) / 1000u) : 0;
        int nready;

        /* [A] chờ sự kiện */
        nready = epoll_wait(ctx.epoll_fd, events, MAX_EPOLL_EVENTS, timeout_ms);
        if (nready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        now_ms = util_now_ms();

        /* [B] xử lý sự kiện */
        for (i = 0; i < nready; i++) {
            int fd = events[i].data.fd;
            uint32_t evf = events[i].events;

            if (fd == ctx.listen_fd) {
                accept_clients(&ctx, now_ms);
                continue;
            }
            if (fd == ctx.udp_fd) {
                drain_udp(&ctx, now_ms);
                continue;
            }
            if (ctx.disc_fd >= 0 && fd == ctx.disc_fd) {
                drain_discovery(&ctx, now_ms);
                continue;
            }

            {
                client_session_t *s = sess_find_by_fd(&ctx.sm, fd);
                if (s == NULL) {
                    continue;
                }
                if ((evf & (EPOLLHUP | EPOLLERR)) != 0) {
                    disconnect_client(&ctx, s);
                    continue;
                }
                if (s->conn.tls_enabled && !s->conn.tls_established) {
                    tcp_io_result_t hr = tcp_conn_tls_step(&s->conn);
                    if (hr == TCP_IO_ERR) {
                        disconnect_client(&ctx, s);
                        continue;
                    }
                    sync_epoll_events(&ctx, s);
                    if (hr == TCP_IO_AGAIN) {
                        continue;
                    }
                }
                if ((evf & EPOLLIN) != 0) {
                    tcp_io_result_t rd = tcp_conn_read(&s->conn);
                    if (rd == TCP_IO_EOF || rd == TCP_IO_ERR) {
                        disconnect_client(&ctx, s);
                        continue;
                    }
                    for (;;) {
                        tcp_header_t hdr;
                        int pop = tcp_conn_pop_frame(&s->conn, &hdr, payload_buf, sizeof(payload_buf));
                        if (pop == 0) {
                            break;
                        }
                        if (pop < 0) {
                            disconnect_client(&ctx, s);
                            s = NULL;
                            break;
                        }
                        dispatch_tcp_frame(&ctx, s, &hdr, payload_buf, now_ms);
                    }
                    if (s == NULL) {
                        continue;
                    }
                }
                if ((evf & EPOLLOUT) != 0) {
                    if (s->replay_fp != NULL) {
                        pump_replay_chunks(&ctx, s);
                    }
                    if (tcp_conn_flush(&s->conn) == TCP_IO_ERR) {
                        disconnect_client(&ctx, s);
                        continue;
                    }
                    if (s->replay_fp != NULL) {
                        pump_replay_chunks(&ctx, s);
                    }
                    sync_epoll_events(&ctx, s);
                }
            }
        }

        now_ms = util_now_ms();
        now_us = util_now_us();

        /* [C] chạy các tick đã đến hạn */
        while (now_us >= next_tick_us) {
            tick_all_battles(&ctx, now_ms);
            if (now_ms >= ctx.last_mm_ms + 500u) {
                ctx.last_mm_ms = now_ms;
                process_matchmaking(&ctx, now_ms);
            }
            next_tick_us = tick_deadline_us(tick_epoch_us, ++tick_no);
            /* Tránh chạy bù quá nhiều tick nếu server bị trễ lâu */
            if (now_us > next_tick_us + MAX_TICK_LAG_US) {
                tick_epoch_us = now_us;
                tick_no = 1;
                next_tick_us = tick_deadline_us(tick_epoch_us, tick_no);
            }
        }
    }

    /* ---- [9.5] dọn dẹp khi nhận tín hiệu dừng ---- */
    for (i = 0; i < (int)MAX_ROOMS; i++) {
        replay_rec_finish(&ctx.bm.sessions[i].rec);
    }
    sess_mgr_free_all(&ctx.sm);
    if (ctx.ssl_ctx != NULL) {
        SSL_CTX_free(ctx.ssl_ctx);
        ctx.ssl_ctx = NULL;
    }
    if (ctx.disc_fd >= 0) {
        close(ctx.disc_fd);
    }
    close(ctx.listen_fd);
    close(ctx.udp_fd);
    close(ctx.epoll_fd);
    sqlite3_close(ctx.db);
    return 0;
}
