#ifndef THLTM_ROOM_H
#define THLTM_ROOM_H

/*
 * room.h - Phòng đấu 1v1 (STT 5, 6)
 *
 *   room.c chỉ quản lý dữ liệu phòng, không gửi gói tin nào; main.c đọc kết quả trả về
 *   rồi mới gửi cho client.
 *
 *      create (host = P1)         join (P2)              cả 2 ready
 *    ─────────────────────▶ WAITING ──────▶ FULL ─────────────────────▶ IN_BATTLE
 *                              ▲              │ ▲                          │
 *                              └── 1 người ───┘ └─────── end_battle ───────┘
 *                                  rời phòng
 *    Phòng trống ──▶ giải phóng ngay.   Host rời khi còn P2 ──▶ P2 lên làm host.
 *
 *   Giới hạn: 20 phòng, tên 3..31 byte, không trùng, không toàn khoảng trắng,
 *   không có ký tự điều khiển.
 *
 * Hàm khai báo (cài đặt ở room.c)
 *
 *   Kiểm tra dữ liệu
 *     room_validate_name   tên phòng có hợp lệ không
 *
 *   Vòng đời phòng
 *     room_mgr_init        xoá trắng danh sách 20 phòng
 *     room_create          tạo phòng, người tạo làm host (P1)
 *     room_join            vào phòng làm P2
 *     room_leave           rời phòng: xoá phòng hoặc chuyển host
 *     room_set_ready       đổi cờ Ready; đủ hai người thì bắt đầu trận
 *     room_end_battle      hết trận, đưa phòng về trạng thái chờ đấu lại
 *     room_set_player_elo  cập nhật Elo mới vào thông tin phòng
 *
 *   Đóng gói gửi đi
 *     room_serialize_list  đóng gói danh sách phòng
 *     room_build_update    đóng gói trạng thái một phòng
 *
 *   Tìm kiếm
 *     room_find_by_id      tìm phòng theo mã phòng
 *     room_find_by_user    tìm phòng mà một người đang ở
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

/* Một phòng; ô active = 0 là ô trống */
typedef struct {
    uint8_t       active;
    uint32_t      room_id;
    char          room_name[MAX_ROOM_NAME_LEN];
    uint8_t       map_id;
    uint8_t       mode_flags;
    uint8_t       status;       /* ROOM_WAITING / ROOM_FULL / ROOM_IN_BATTLE */
    room_player_t p1;           /* Chủ phòng */
    room_player_t p2;           /* Khách */
    uint8_t       has_p2;
    uint8_t       p1_ready;
    uint8_t       p2_ready;
    uint32_t      player_tokens[MAX_PLAYERS_PER_ROOM]; /* Token UDP riêng: [0]=P1, [1]=P2 */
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

/* Đồng bộ Elo mới (sau trận) vào thông tin người chơi đang ở trong phòng */
void    room_set_player_elo(room_manager_t *mgr, uint32_t user_id, int32_t elo);

uint8_t room_end_battle(room_manager_t *mgr, uint32_t room_id);

uint8_t room_build_update(room_manager_t *mgr,
                          uint32_t room_id,
                          tcp_room_update_t *out_net);

room_t *room_find_by_id(room_manager_t *mgr, uint32_t room_id);
room_t *room_find_by_user(room_manager_t *mgr, uint32_t user_id);

#endif /* THLTM_ROOM_H */
