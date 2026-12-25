#ifndef THLTM_ROOM_H
#define THLTM_ROOM_H

/*
 * room.h - Quan ly phong choi 1v1 (STT 5 & STT 6) cho BKPvP Arena Server
 *
 * Thiet ke doc lap voi auth.c / main.c:
 *   - Toi da MAX_ROOMS (20) phong dong thoi, moi phong 2 nguoi (P1 Host, P2 Guest)
 *   - Ten phong hop le: 3..31 byte, khong chi khoang trang, khong control char, khong trung ten
 *   - Chon map_id (Classic Arena / Volcano Lava) va mode_flags (Standard / Sudden Death / x2)
 *   - Host roi phong khi con P2: tu dong chuyen P2 len lam Host; phong trong thi giai phong ngay
 *   - Ca 2 Ready: sinh session_token rieng cho tung nguoi va tao goi tcp_game_start_t (big-endian) cho ca P1 va P2
 */

#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

#define ROOM_ALLOWED_MODE_MASK  (MODE_SUDDEN_DEATH | MODE_DOUBLE_DAMAGE)
#define ROOM_DEFAULT_COUNTDOWN  3u

typedef struct {
    uint32_t user_id;
    int32_t  elo;
    char     username[MAX_USERNAME_LEN];
} room_player_t;

typedef struct {
    uint8_t       active;
    uint32_t      room_id;
    char          room_name[MAX_ROOM_NAME_LEN];
    uint8_t       map_id;
    uint8_t       mode_flags;
    uint8_t       status;       /* ROOM_WAITING / ROOM_FULL / ROOM_IN_BATTLE */
    room_player_t p1;           /* Host */
    room_player_t p2;           /* Guest */
    uint8_t       has_p2;
    uint8_t       p1_ready;
    uint8_t       p2_ready;
    uint32_t      player_tokens[MAX_PLAYERS_PER_ROOM]; /* Token UDP rieng: [0]=P1, [1]=P2 */
} room_t;

typedef struct {
    room_t   rooms[MAX_ROOMS];
    uint32_t next_room_id;
} room_manager_t;

void    room_mgr_init(room_manager_t *mgr);
uint8_t room_validate_name(const char *raw_name, size_t max_len);

uint8_t room_create(room_manager_t *mgr,
                    const room_player_t *host,
                    const tcp_room_create_req_t *req,
                    uint32_t *out_room_id);

size_t  room_serialize_list(const room_manager_t *mgr,
                            uint8_t *out_buf,
                            size_t buf_cap);

uint8_t room_join(room_manager_t *mgr,
                  uint32_t room_id,
                  const room_player_t *guest);

uint8_t room_leave(room_manager_t *mgr,
                   uint32_t user_id,
                   uint32_t *out_room_id,
                   int *out_destroyed,
                   uint32_t *out_remaining_user_id);

uint8_t room_set_ready(room_manager_t *mgr,
                       uint32_t user_id,
                       uint8_t ready,
                       uint16_t udp_port,
                       int *out_started,
                       tcp_game_start_t *out_p1_start_net,
                       tcp_game_start_t *out_p2_start_net);

/* Dong bo Elo moi (sau tran) vao thong tin nguoi choi dang o trong phong */
void    room_set_player_elo(room_manager_t *mgr, uint32_t user_id, int32_t elo);

uint8_t room_end_battle(room_manager_t *mgr, uint32_t room_id);

uint8_t room_build_update(const room_manager_t *mgr,
                          uint32_t room_id,
                          tcp_room_update_t *out_net);

room_t *room_find_by_id(room_manager_t *mgr, uint32_t room_id);
room_t *room_find_by_user(room_manager_t *mgr, uint32_t user_id);
room_t *room_find_by_token(room_manager_t *mgr, uint32_t session_token);
size_t  room_active_count(const room_manager_t *mgr);

#endif /* THLTM_ROOM_H */
