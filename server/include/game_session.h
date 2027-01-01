#ifndef THLTM_GAME_SESSION_H
#define THLTM_GAME_SESSION_H

/*
 * game_session.h - Mô phỏng trận đấu 60Hz, server là trọng tài (STT 7, 8, 9, 10)
 *
 *   Vòng đời một trận
 *
 *      room_set_ready() báo "started"
 *               │
 *               ▼
 *      ┌─────────────────┐   hết countdown   ┌──────────────┐
 *      │ battle_start    │──────────────────▶│ đang đánh    │
 *      │ (khoá di chuyển │                   │ mỗi tick:    │
 *      │  và tấn công)   │                   │ battle_tick  │
 *      └─────────────────┘                   └──────┬───────┘
 *                                                   │ KO / hết giờ / đầu hàng / mất mạng
 *                                                   ▼
 *                                       finished = 1  ──▶ main.c: finish_battle
 *                                                         (Elo, GAME_OVER) ──▶ battle_remove
 *
 *   Server chỉ nhận PHÍM BẤM từ client; vị trí, máu, đạn đều do server tính.
 *   Gameplay: HP 80, tốc độ 5 px/tick, kiếm 4, Fireball 6, Plasma 12, hồi chiêu 40 tick,
 *   đỡ đòn chặn sát thương, emote hiện 120 tick (2 giây).
 *   Vùng chém thực tế trên server là 16x30 (lên/xuống) hoặc 30x16 (trái/phải).
 *
 * Hàm khai báo (cài đặt ở game_session.c)
 *
 *   Quản lý trận
 *     battle_mgr_init       xoá trắng danh sách trận
 *     battle_start          tạo trận từ một phòng đã đủ Ready
 *     battle_remove         giải phóng ô trận
 *     battle_find_by_token  từ token suy ra trận và người chơi
 *     battle_find_by_user   tìm trận mà một người đang đấu
 *
 *   Gói UDP
 *     battle_handle_udp     nhận HANDSHAKE, INPUT, EMOTE...; lọc token và seq cũ
 *
 *   Tick
 *     battle_tick           chạy một nhịp trận đấu và xét kết thúc
 *     battle_forfeit_user   xử thua ngay (đầu hàng, rời phòng, đứt TCP)
 *
 *   Đóng gói snapshot
 *     battle_pack_snapshot  đóng gói toàn bộ trận thành 64 byte
 */

#include <netinet/in.h>
#include <stdint.h>

#include "map_mode.h"
#include "protocol.h"
#include "replay.h"
#include "room.h"
#include "utils.h"

#define EMOTE_DISPLAY_TICKS  120u

/* Một đấu sĩ trong trận: trạng thái gameplay + trạng thái mạng UDP của người đó */
typedef struct {
    uint32_t           user_id;
    uint32_t           session_token;   /* Token UDP riêng của người chơi này */
    int16_t            pos_x;
    int16_t            pos_y;
    uint8_t            hp;
    uint8_t            direction;
    uint8_t            state_flags;
    uint8_t            sprite_num;
    uint8_t            sprite_counter;
    uint8_t            attack_counter;
    uint8_t            attack_hit;  /* 1 = nhát chém này đã trúng, không trừ máu lần 2 */
    uint8_t            skill_cooldown;
    uint8_t            emote_id;
    uint16_t           emote_ttl;

    /* bộ đếm tick đang đứng trên dung nham */
    lava_burn_state_t  burn;

    /* ---- phần mạng ---- */
    uint8_t            udp_bound;  /* 1 = đã handshake, biết địa chỉ */
    struct sockaddr_in udp_addr;
    uint64_t           last_udp_seen_ms;  /* quá 3000 ms = mất kết nối */
    uint8_t            has_udp_seq;
    uint16_t           last_udp_seq;  /* bỏ INPUT đến muộn */
    uint8_t            buttons_held;
    sticky_input_t     sticky;  /* giữ phím chém/skill bấm nhanh */
} battle_slot_t;

/* Một viên đạn đang bay */
typedef struct {
    uint8_t active;
    uint8_t owner;       /* 0 = P1, 1 = P2 */
    uint8_t proj_type;   /* PROJ_FIREBALL / PROJ_PLASMA */
    uint8_t direction;
    int16_t pos_x;
    int16_t pos_y;
    int16_t speed;
    int16_t damage;
    int16_t life_ticks;
} battle_proj_t;

/* Một khán giả trong trận (tách biệt hoàn toàn khỏi players[2] - B1) */
typedef struct {
    uint8_t            active;
    uint32_t           user_id;
    uint32_t           session_token;   /* luôn bật SPECTATOR_TOKEN_BIT */
    uint8_t            udp_bound;
    struct sockaddr_in udp_addr;
    uint64_t           last_udp_seen_ms;
} spectator_slot_t;

/* Toàn bộ dữ liệu của một trận (tối đa 20 trận, mảng tĩnh) */
typedef struct {
    uint8_t          active;
    uint8_t          finished;
    uint32_t         room_id;
    uint8_t          map_id;
    uint8_t          mode_flags;
    arena_map_t      map;
    uint32_t         server_tick;
    uint32_t         countdown_ticks;
    uint32_t         battle_elapsed_ticks;
    uint64_t         start_ms;
    uint16_t         snapshot_seq;
    battle_slot_t    players[MAX_PLAYERS_PER_ROOM];
    battle_proj_t    projs[MAX_PROJECTILES];
    spectator_slot_t spectators[MAX_SPECTATORS_PER_BATTLE];

    /* Trạng thái tạm dừng chờ nối lại trận (B6) */
    uint8_t          paused_mask;        /* bit 0 = P1, bit 1 = P2 */
    uint8_t          pause_notify_mask;  /* bit 0/1: cần báo MATCH_PAUSED sau tick */
    uint32_t         grace_ms;           /* 0 = xử thua ngay; >0 = chờ nối lại */
    uint64_t         pause_deadline_ms;

    /* Bộ ghi replay trận đấu (B7) */
    replay_recorder_t rec;

    /* Kết quả khi finished == 1 */
    uint32_t         winner_user_id;   /* 0 nếu hoà */
    uint8_t          end_reason;       /* END_REASON_* */
} battle_session_t;

typedef struct {
    battle_session_t sessions[MAX_ROOMS];
} battle_manager_t;

void              battle_mgr_init(battle_manager_t *bm);
battle_session_t *battle_start(battle_manager_t *bm, const room_t *room,
                               uint8_t countdown_sec, uint64_t now_ms);
void              battle_remove(battle_session_t *b);

/* Tìm trận theo token; *out_slot là đấu sĩ sở hữu token đó */
battle_session_t *battle_find_by_token(battle_manager_t *bm, uint32_t session_token,
                                       battle_slot_t **out_slot);
battle_session_t *battle_find_by_user(battle_manager_t *bm, uint32_t user_id);
battle_session_t *battle_find_by_room(battle_manager_t *bm, uint32_t room_id);

uint8_t           battle_add_spectator(battle_session_t *b, uint32_t user_id,
                                       uint64_t now_ms, uint32_t *out_token);
void              battle_remove_spectator(battle_manager_t *bm, uint32_t user_id);
battle_session_t *battle_find_spectator_by_token(battle_manager_t *bm,
                                                 uint32_t session_token,
                                                 spectator_slot_t **out_spec);

void battle_handle_udp(battle_manager_t *bm,
                       int udp_fd,
                       const struct sockaddr_in *src,
                       const udp_header_t *hdr_host,
                       const uint8_t *payload,
                       size_t payload_len,
                       uint64_t now_ms);

void battle_set_grace_ms(battle_session_t *b, uint32_t grace_ms);
int  battle_pause_player(battle_session_t *b, uint32_t user_id,
                         uint64_t now_ms, uint8_t *out_slot);
uint8_t battle_resume_player(battle_session_t *b, uint32_t user_id,
                             uint32_t old_token, uint8_t resume_countdown_sec,
                             uint64_t now_ms, uint8_t *out_slot,
                             uint32_t *out_new_token);

void battle_tick(battle_session_t *b, uint64_t now_ms);
void battle_forfeit_user(battle_manager_t *bm, uint32_t user_id, uint8_t reason);
void battle_pack_snapshot(const battle_session_t *b, world_snapshot_pkt_t *out_net);

#endif /* THLTM_GAME_SESSION_H */
