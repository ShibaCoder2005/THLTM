#ifndef THLTM_GAME_SESSION_H
#define THLTM_GAME_SESSION_H

/*
 * game_session.h - Mo phong tran dau 60Hz Authoritative Server (STT 7, 8, 9, 10)
 *
 * Dong bo 100% voi BKPvP Arena:
 *   - 2 dau si (HP=80, speed=5 px/tick, solidArea 16x16 tai offset 24,24)
 *   - Chem kiem: dmg=4 (x2=8), area 30x30, windup=5, hit_end=25, pha duoc dan doi thu
 *   - 4 slot dan: 2 cho P1 + 2 cho P2 (Fireball dmg=6 spd=5 life=50; Plasma dmg=12 spd=7 life=75)
 *   - Dung chung SKILL_COOLDOWN=40 tick, block chan sat thuong/di chuyen/chem
 *   - Khoa di chuyen/tan cong trong countdown_sec giay dau, sau do moi dem 99s Sudden Death
 *   - Map 2 (volcano.txt): dung nham -2 HP moi 30 tick + co FSTATE_BURNING
 *   - Emote nhanh (1..4) hien thi 2 giay (120 tick)
 */

#include <netinet/in.h>
#include <stdint.h>

#include "map_mode.h"
#include "protocol.h"
#include "room.h"
#include "utils.h"

#define EMOTE_DISPLAY_TICKS  120u

typedef struct {
    uint32_t           user_id;
    uint32_t           session_token;   /* Token UDP rieng cua nguoi choi nay */
    int16_t            pos_x;
    int16_t            pos_y;
    uint8_t            hp;
    uint8_t            direction;
    uint8_t            state_flags;
    uint8_t            sprite_num;
    uint8_t            sprite_counter;
    uint8_t            attack_counter;
    uint8_t            attack_hit;
    uint8_t            skill_cooldown;
    uint8_t            emote_id;
    uint16_t           emote_ttl;
    lava_burn_state_t  burn;

    uint8_t            udp_bound;
    struct sockaddr_in udp_addr;
    uint64_t           last_udp_seen_ms;
    uint8_t            has_udp_seq;
    uint16_t           last_udp_seq;
    uint8_t            buttons_held;
    sticky_input_t     sticky;
} battle_slot_t;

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

typedef struct {
    uint8_t       active;
    uint8_t       finished;
    uint32_t      room_id;
    uint8_t       map_id;
    uint8_t       mode_flags;
    arena_map_t   map;
    uint32_t      server_tick;
    uint32_t      countdown_ticks;
    uint32_t      battle_elapsed_ticks;
    uint64_t      start_ms;
    uint16_t      snapshot_seq;
    battle_slot_t players[MAX_PLAYERS_PER_ROOM];
    battle_proj_t projs[MAX_PROJECTILES];

    /* Ket qua khi finished == 1 */
    uint32_t      winner_user_id;   /* 0 neu hoa */
    uint8_t       end_reason;       /* END_REASON_* */
} battle_session_t;

typedef struct {
    battle_session_t sessions[MAX_ROOMS];
} battle_manager_t;

void              battle_mgr_init(battle_manager_t *bm);
battle_session_t *battle_start(battle_manager_t *bm, const room_t *room,
                               uint8_t countdown_sec, uint64_t now_ms);
void              battle_remove(battle_manager_t *bm, battle_session_t *b);

/* Tim tran theo token; *out_slot (neu khac NULL) la dau si so huu token do */
battle_session_t *battle_find_by_token(battle_manager_t *bm, uint32_t session_token,
                                       battle_slot_t **out_slot);
battle_session_t *battle_find_by_room(battle_manager_t *bm, uint32_t room_id);
battle_session_t *battle_find_by_user(battle_manager_t *bm, uint32_t user_id);

void battle_handle_udp(battle_manager_t *bm,
                       int udp_fd,
                       const struct sockaddr_in *src,
                       const udp_header_t *hdr_host,
                       const uint8_t *payload,
                       size_t payload_len,
                       uint64_t now_ms);

void battle_tick(battle_session_t *b, uint64_t now_ms);
void battle_forfeit_user(battle_manager_t *bm, uint32_t user_id, uint8_t reason);
void battle_pack_snapshot(const battle_session_t *b, world_snapshot_pkt_t *out_net);

#endif /* THLTM_GAME_SESSION_H */
