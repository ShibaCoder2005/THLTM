/*
 * main.c - Authoritative Server BKPvP Arena Online (THLTM - Nhom 2)
 *
 * Kien truc:
 *   - epoll() + non-blocking cho TCP (mac dinh 5500) va UDP (mac dinh 5501)
 *   - Vong lap mo phong 60Hz (CLOCK_MONOTONIC) cho toi da 20 phong dong thoi
 *   - Dung toan bo module: net_tcp, net_udp, utils, db, auth (+ Ring Buffer 30),
 *     room, map_mode, elo, game_session.
 */

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "auth.h"
#include "db.h"
#include "elo.h"
#include "game_session.h"
#include "net_tcp.h"
#include "net_udp.h"
#include "protocol.h"
#include "room.h"
#include "utils.h"

#define MAX_EPOLL_EVENTS 64
#define MAX_TICK_LAG_US  200000u

/* Moc tick thu n tinh tu epoch: khong cong don sai so lam tron 16.67ms */
static uint64_t tick_deadline_us(uint64_t epoch_us, uint64_t n) {
    return epoch_us + n * 1000000u / TICK_RATE_HZ;
}

typedef struct {
    int               epoll_fd;
    int               listen_fd;
    int               udp_fd;
    uint16_t          udp_port;
    uint8_t           countdown_sec;
    db_t              db;
    session_manager_t sm;
    room_manager_t    rm;
    battle_manager_t  bm;
} server_ctx_t;

static volatile sig_atomic_t g_running = 1;

static void on_signal(int sig) {
    (void)sig;
    g_running = 0;
}

static int create_tcp_listener(uint16_t port) {
    int fd;
    int reuse = 1;
    struct sockaddr_in addr;

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    if (net_set_nonblocking(fd) != 0) {
        close(fd);
        return -1;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(fd, 64) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void sync_epoll_events(server_ctx_t *ctx, client_session_t *s) {
    struct epoll_event ev;
    if (s == NULL || !s->active || s->fd < 0) {
        return;
    }
    memset(&ev, 0, sizeof(ev));
    ev.data.fd = s->fd;
    ev.events = EPOLLIN | (tcp_conn_has_pending_write(&s->conn) ? EPOLLOUT : 0);
    epoll_ctl(ctx->epoll_fd, EPOLL_CTL_MOD, s->fd, &ev);
}

static void queue_to_session(server_ctx_t *ctx, client_session_t *s,
                             uint8_t opcode, uint8_t status,
                             const void *payload, uint32_t payload_len) {
    if (s == NULL || !s->active) {
        return;
    }
    tcp_conn_queue_frame(&s->conn, opcode, status, s->seq_out++, payload, payload_len);
    sync_epoll_events(ctx, s);
}

static void send_room_update(server_ctx_t *ctx, uint32_t room_id) {
    room_t *r = room_find_by_id(&ctx->rm, room_id);
    tcp_room_update_t upd;
    client_session_t *s1, *s2;

    if (r == NULL) {
        return;
    }
    if (room_build_update(&ctx->rm, room_id, &upd) != STATUS_OK) {
        return;
    }
    s1 = sess_find_by_user(&ctx->sm, r->p1.user_id);
    if (s1 != NULL) {
        queue_to_session(ctx, s1, OP_TCP_ROOM_UPDATE, STATUS_OK, &upd, sizeof(upd));
    }
    if (r->has_p2) {
        s2 = sess_find_by_user(&ctx->sm, r->p2.user_id);
        if (s2 != NULL) {
            queue_to_session(ctx, s2, OP_TCP_ROOM_UPDATE, STATUS_OK, &upd, sizeof(upd));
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

    if (db_record_match(&ctx->db, &rec, &u1_host, &u2_host) == 0) {
        elo_pack_update(u1_host.old_elo, u1_host.new_elo, u1_host.delta, &u1_net);
        elo_pack_update(u2_host.old_elo, u2_host.new_elo, u2_host.delta, &u2_net);
        /* De ROOM_UPDATE sau tran hien dung Elo moi khi rematch */
        room_set_player_elo(&ctx->rm, rec.p1_id, u1_host.new_elo);
        room_set_player_elo(&ctx->rm, rec.p2_id, u2_host.new_elo);
    } else {
        memset(&u1_net, 0, sizeof(u1_net));
        memset(&u2_net, 0, sizeof(u2_net));
    }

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

    /* Giu phong o ROOM_FULL (reset ready=0) de ho tro rematch */
    room_end_battle(&ctx->rm, room_id);
    battle_remove(&ctx->bm, b);
    send_room_update(ctx, room_id);
}

static void handle_user_leave_room(server_ctx_t *ctx, client_session_t *s, int send_lobby_replay) {
    uint32_t left_room_id = 0;
    uint32_t rem_uid = 0;
    int destroyed = 0;
    battle_session_t *b;

    if (s == NULL || s->user_id == 0) {
        return;
    }
    b = battle_find_by_user(&ctx->bm, s->user_id);
    if (b != NULL) {
        battle_forfeit_user(&ctx->bm, s->user_id, END_REASON_SURRENDER);
        finish_battle(ctx, b, 0u);
    }

    if (room_leave(&ctx->rm, s->user_id, &left_room_id, &destroyed, &rem_uid) == STATUS_OK) {
        s->room_id = 0;
        if (s->state != SESS_UNAUTH) {
            s->state = SESS_IN_LOBBY;
        }
        if (!destroyed && left_room_id != 0) {
            send_room_update(ctx, left_room_id);
        }
        if (send_lobby_replay && s->state == SESS_IN_LOBBY) {
            lobby_chat_replay(&ctx->sm.lobby_chat, s);
            sync_epoll_events(ctx, s);
        }
    }
}

static void disconnect_client(server_ctx_t *ctx, client_session_t *s) {
    if (s == NULL || !s->active) {
        return;
    }
    if (s->user_id != 0) {
        battle_session_t *b = battle_find_by_user(&ctx->bm, s->user_id);
        uint32_t left_room_id = 0;
        uint32_t rem_uid = 0;
        int destroyed = 0;

        if (b != NULL) {
            battle_forfeit_user(&ctx->bm, s->user_id, END_REASON_DISCONNECT);
            finish_battle(ctx, b, s->user_id);
        }
        if (room_leave(&ctx->rm, s->user_id, &left_room_id, &destroyed, &rem_uid) == STATUS_OK) {
            if (!destroyed && left_room_id != 0) {
                send_room_update(ctx, left_room_id);
            }
        }
    }
    epoll_ctl(ctx->epoll_fd, EPOLL_CTL_DEL, s->fd, NULL);
    sess_remove(&ctx->sm, s);
}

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
    /* Chong gia mao ten nguoi gui */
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
        /* Chat trong phong: chi gui cho 2 thanh vien phong */
        client_session_t *s1 = sess_find_by_user(&ctx->sm, r->p1.user_id);
        if (s1 != NULL) {
            queue_to_session(ctx, s1, OP_TCP_CHAT_MSG, STATUS_OK, &msg, sizeof(msg));
        }
        if (r->has_p2) {
            client_session_t *s2 = sess_find_by_user(&ctx->sm, r->p2.user_id);
            if (s2 != NULL) {
                queue_to_session(ctx, s2, OP_TCP_CHAT_MSG, STATUS_OK, &msg, sizeof(msg));
            }
        }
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

static void dispatch_tcp_frame(server_ctx_t *ctx, client_session_t *s,
                               const tcp_header_t *hdr,
                               const uint8_t *payload,
                               uint64_t now_ms) {
    uint8_t status;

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
        status = auth_handle_register(&ctx->db, &req);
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
        status = auth_handle_login(&ctx->sm, &ctx->db, s, &req, &resp);
        if (status == STATUS_OK) {
            queue_to_session(ctx, s, OP_TCP_LOGIN_RESP, STATUS_OK, &resp, sizeof(resp));
            lobby_chat_replay(&ctx->sm.lobby_chat, s);
            sync_epoll_events(ctx, s);
        } else {
            queue_to_session(ctx, s, OP_TCP_LOGIN_RESP, status, NULL, 0);
        }
        return;
    }

    /* Cac lenh ben duoi yeu cau da dang nhap */
    if (s->state == SESS_UNAUTH || s->user_id == 0) {
        queue_to_session(ctx, s, hdr->opcode, STATUS_ERR_UNAUTHORIZED, NULL, 0);
        return;
    }

    switch (hdr->opcode) {
        case OP_TCP_LOGOUT_REQ:
            handle_user_leave_room(ctx, s, 0);
            auth_handle_logout(s);
            queue_to_session(ctx, s, OP_TCP_LOGOUT_RESP, STATUS_OK, NULL, 0);
            break;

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
                /* 0x15 tra 0B, sau do server gui ROOM_UPDATE cho ca 2 nguoi */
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
                battle_start(&ctx->bm, r, ctx->countdown_sec, now_ms);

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

            if (db_get_leaderboard(&ctx->db, entries, MAX_LEADERBOARD_ITEMS, &count) != 0) {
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

        default:
            queue_to_session(ctx, s, hdr->opcode, STATUS_ERR_INVALID, NULL, 0);
            break;
    }
}

static void accept_clients(server_ctx_t *ctx) {
    for (;;) {
        struct sockaddr_in addr;
        socklen_t alen = sizeof(addr);
        int cfd = accept(ctx->listen_fd, (struct sockaddr *)&addr, &alen);
        client_session_t *s;
        struct epoll_event ev;

        if (cfd < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            break;
        }

        net_set_nonblocking(cfd);
        net_set_tcp_nodelay(cfd);

        s = sess_add(&ctx->sm, cfd);
        if (s == NULL) {
            close(cfd);
            continue;
        }

        memset(&ev, 0, sizeof(ev));
        ev.data.fd = cfd;
        ev.events = EPOLLIN;
        if (epoll_ctl(ctx->epoll_fd, EPOLL_CTL_ADD, cfd, &ev) != 0) {
            sess_remove(&ctx->sm, s);
        }
    }
}

static void drain_udp(server_ctx_t *ctx, uint64_t now_ms) {
    uint8_t buf[MAX_UDP_PACKET];
    struct sockaddr_in src;

    for (;;) {
        socklen_t slen = sizeof(src);
        ssize_t n = recvfrom(ctx->udp_fd, buf, sizeof(buf), 0,
                             (struct sockaddr *)&src, &slen);
        udp_header_t hdr;

        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            break;
        }
        if (n < (ssize_t)UDP_HEADER_LEN) {
            continue;
        }

        memcpy(&hdr, buf, UDP_HEADER_LEN);
        if (hdr.magic != (uint8_t)UDP_MAGIC) {
            continue;
        }
        hdr.seq = ntohs(hdr.seq);
        hdr.session_token = ntohl(hdr.session_token);

        if (hdr.opcode == OP_UDP_PING && (size_t)n == UDP_HEADER_LEN + sizeof(udp_ping_pkt_t)) {
            udp_ping_pkt_t ping;
            memcpy(&ping, buf + UDP_HEADER_LEN, sizeof(ping));
            net_udp_send_pong(ctx->udp_fd, &src, hdr.seq, hdr.session_token, &ping);
            continue;
        }

        battle_handle_udp(&ctx->bm, ctx->udp_fd, &src, &hdr,
                          buf + UDP_HEADER_LEN, (size_t)n - UDP_HEADER_LEN, now_ms);
    }
}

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
        battle_pack_snapshot(b, &snap);

        for (p = 0; p < MAX_PLAYERS_PER_ROOM; p++) {
            if (b->players[p].udp_bound) {
                net_udp_send_packet(ctx->udp_fd, &b->players[p].udp_addr,
                                    OP_UDP_SNAPSHOT, b->snapshot_seq,
                                    b->players[p].session_token, &snap, sizeof(snap));
            }
        }
        b->snapshot_seq++;

        if (b->finished) {
            finish_battle(ctx, b, 0u);
        }
    }
}

int main(int argc, char **argv) {
    uint16_t tcp_port = TCP_PORT_DEFAULT;
    uint16_t udp_port = UDP_PORT_DEFAULT;
    const char *db_path = "data/bkpvp.db";
    const char *schema_path = "data/schema.sql";
    uint8_t countdown_sec = ROOM_DEFAULT_COUNTDOWN;
    int i;
    server_ctx_t ctx;
    struct epoll_event ev;
    struct epoll_event events[MAX_EPOLL_EVENTS];
    uint8_t payload_buf[MAX_TCP_PAYLOAD];
    uint64_t tick_epoch_us;
    uint64_t tick_no = 1;
    uint64_t next_tick_us;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--tcp-port") == 0 && i + 1 < argc) {
            tcp_port = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--udp-port") == 0 && i + 1 < argc) {
            udp_port = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--db") == 0 && i + 1 < argc) {
            db_path = argv[++i];
        } else if (strcmp(argv[i], "--schema") == 0 && i + 1 < argc) {
            schema_path = argv[++i];
        } else if (strcmp(argv[i], "--countdown") == 0 && i + 1 < argc) {
            int val = atoi(argv[++i]);
            countdown_sec = (val >= 0 && val <= 10) ? (uint8_t)val : ROOM_DEFAULT_COUNTDOWN;
        }
    }

    net_ignore_sigpipe();
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    memset(&ctx, 0, sizeof(ctx));
    ctx.epoll_fd = -1;
    ctx.listen_fd = -1;
    ctx.udp_fd = -1;
    ctx.udp_port = udp_port;
    ctx.countdown_sec = countdown_sec;

    sess_mgr_init(&ctx.sm);
    room_mgr_init(&ctx.rm);
    battle_mgr_init(&ctx.bm);

    if (db_open(&ctx.db, db_path, schema_path) != 0) {
        fprintf(stderr, "Failed to open DB (%s / %s)\n", db_path, schema_path);
        return 1;
    }

    ctx.listen_fd = create_tcp_listener(tcp_port);
    ctx.udp_fd = net_udp_bind(udp_port);
    ctx.epoll_fd = epoll_create1(0);
    if (ctx.listen_fd < 0 || ctx.udp_fd < 0 || ctx.epoll_fd < 0) {
        fprintf(stderr, "Failed to initialize sockets/epoll (tcp=%u, udp=%u)\n",
                (unsigned)tcp_port, (unsigned)udp_port);
        if (ctx.listen_fd >= 0) close(ctx.listen_fd);
        if (ctx.udp_fd >= 0) close(ctx.udp_fd);
        if (ctx.epoll_fd >= 0) close(ctx.epoll_fd);
        db_close(&ctx.db);
        return 1;
    }

    memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN;
    ev.data.fd = ctx.listen_fd;
    epoll_ctl(ctx.epoll_fd, EPOLL_CTL_ADD, ctx.listen_fd, &ev);

    ev.data.fd = ctx.udp_fd;
    epoll_ctl(ctx.epoll_fd, EPOLL_CTL_ADD, ctx.udp_fd, &ev);

    printf("BKPvP Arena Server listening (TCP:%u, UDP:%u, countdown=%us)\n",
           (unsigned)tcp_port, (unsigned)udp_port, (unsigned)countdown_sec);
    fflush(stdout);

    tick_epoch_us = util_now_us();
    next_tick_us = tick_deadline_us(tick_epoch_us, tick_no);

    while (g_running) {
        uint64_t now_us = util_now_us();
        uint64_t now_ms;
        /* Lam tron len de khong quay vong ban trong < 1ms cuoi */
        int timeout_ms = (next_tick_us > now_us) ? (int)((next_tick_us - now_us + 999u) / 1000u) : 0;
        int nready;

        nready = epoll_wait(ctx.epoll_fd, events, MAX_EPOLL_EVENTS, timeout_ms);
        if (nready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        now_ms = util_now_ms();
        for (i = 0; i < nready; i++) {
            int fd = events[i].data.fd;
            uint32_t evf = events[i].events;

            if (fd == ctx.listen_fd) {
                accept_clients(&ctx);
                continue;
            }
            if (fd == ctx.udp_fd) {
                drain_udp(&ctx, now_ms);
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
                if ((evf & EPOLLIN) != 0) {
                    tcp_io_result_t rd = tcp_conn_read(&s->conn);
                    if (rd == TCP_IO_EOF || rd == TCP_IO_ERR || rd == TCP_IO_PROTO_ERR) {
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
                    if (s == NULL || !s->active) {
                        continue;
                    }
                }
                if ((evf & EPOLLOUT) != 0 && s->active) {
                    tcp_io_result_t wr = tcp_conn_flush(&s->conn);
                    if (wr == TCP_IO_ERR) {
                        disconnect_client(&ctx, s);
                        continue;
                    }
                    sync_epoll_events(&ctx, s);
                }
            }
        }

        now_ms = util_now_ms();
        now_us = util_now_us();
        while (now_us >= next_tick_us) {
            tick_all_battles(&ctx, now_ms);
            next_tick_us = tick_deadline_us(tick_epoch_us, ++tick_no);
            /* Tranh chay bu qua nhieu tick neu server bi tre lau */
            if (now_us > next_tick_us + MAX_TICK_LAG_US) {
                tick_epoch_us = now_us;
                tick_no = 1;
                next_tick_us = tick_deadline_us(tick_epoch_us, tick_no);
            }
        }
    }

    sess_mgr_free_all(&ctx.sm);
    close(ctx.listen_fd);
    close(ctx.udp_fd);
    close(ctx.epoll_fd);
    db_close(&ctx.db);
    return 0;
}
