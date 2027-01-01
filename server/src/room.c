/*
 * room.c - Quản lý 20 phòng 1v1 (mảng tĩnh)
 *
 *    yêu cầu từ main.c ─▶ kiểm tra ─▶ sửa mảng rooms[] ─▶ trả STATUS_*
 *    (file này không đụng tới socket)
 *
 *    ┌─ room_t ───────────────────────────────────────────────┐
 *    │ room_id, tên, map, chế độ, trạng thái                  │
 *    │ p1 (host) ready?  token[0]                             │
 *    │ p2 (guest) ready? token[1]      has_p2                 │
 *    └────────────────────────────────────────────────────────┘
 *
 * Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *   Kiểm tra dữ liệu
 *     - is_valid_map         mã bản đồ có hợp lệ không
 *     - is_valid_mode        cờ chế độ có hợp lệ không
 *     + room_validate_name   tên phòng có hợp lệ không
 *
 *   Vòng đời phòng
 *     + room_mgr_init        xoá trắng danh sách 20 phòng
 *     - reset_ready          bỏ Ready, huỷ token, đưa phòng về trạng thái chờ
 *     + room_create          tạo phòng, người tạo làm host (P1)
 *     + room_join            vào phòng làm P2
 *     + room_leave           rời phòng: xoá phòng hoặc chuyển host
 *     + room_set_ready       đổi cờ Ready; đủ hai người thì bắt đầu trận
 *     + room_end_battle      hết trận, đưa phòng về trạng thái chờ đấu lại
 *     + room_set_player_elo  cập nhật Elo mới vào thông tin phòng
 *
 *   Đóng gói gửi đi
 *     - fill_game_start      điền gói GAME_START cho một người
 *     + room_serialize_list  đóng gói danh sách phòng
 *     + room_build_update    đóng gói trạng thái một phòng
 *
 *   Tìm kiếm
 *     + room_find_by_id      tìm phòng theo mã phòng
 *     + room_find_by_user    tìm phòng mà một người đang ở
 */

#include "room.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "utils.h"

/* ══════════════════════════════════════════════════════════════════════════
 *  [1] KIỂM TRA DỮ LIỆU VÀO
 * ══════════════════════════════════════════════════════════════════════════ */

static int is_valid_map(uint8_t map_id) {
    return (map_id == MAP_ARENA_CLASSIC || map_id == MAP_VOLCANO_LAVA) ? 1 : 0;
}

static int is_valid_mode(uint8_t mode_flags) {
    return ((mode_flags & (uint8_t)(~ROOM_ALLOWED_MODE_MASK)) == 0) ? 1 : 0;
}

void room_mgr_init(room_manager_t *mgr) {
    memset(mgr, 0, sizeof(*mgr));
    mgr->next_room_id = 1;
}

uint8_t room_validate_name(const char *raw_name, size_t max_len) {
    size_t len = strnlen(raw_name, max_len);
    size_t i;

    /* len == max_len: không có '\0' kết thúc; strspn == len: toàn khoảng trắng */
    if (len == max_len || len < MIN_ROOM_NAME_CHARS || strspn(raw_name, " ") == len) {
        return STATUS_ERR_INVALID;
    }
    for (i = 0; i < len; i++) {
        if (iscntrl((unsigned char)raw_name[i])) {
            return STATUS_ERR_INVALID;
        }
    }
    return STATUS_OK;
}

/* Về trạng thái chờ: bỏ Ready, huỷ token cũ, đặt FULL hoặc WAITING theo số người */
static void reset_ready(room_t *r) {
    r->p1_ready = 0;
    r->p2_ready = 0;
    r->status = r->has_p2 ? ROOM_FULL : ROOM_WAITING;
    memset(r->player_tokens, 0, sizeof(r->player_tokens));
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [2] TẠO / LIỆT KÊ / VÀO / RỜI PHÒNG
 * ══════════════════════════════════════════════════════════════════════════ */

/*
 * Thứ tự kiểm tra:  đã ở phòng khác? ─▶ tên ─▶ map, chế độ ─▶ trùng tên
 * ─▶ còn ô trống?
 */
uint8_t room_create(room_manager_t *mgr,
                    const room_player_t *host,
                    const tcp_room_create_req_t *req,
                    uint32_t *out_room_id) {
    size_t i;
    int free_idx = -1;
    uint8_t rc;
    room_t *r;

    if (room_find_by_user(mgr, host->user_id) != NULL) {
        return STATUS_ERR_BAD_STATE;
    }

    rc = room_validate_name(req->room_name, sizeof(req->room_name));
    if (rc != STATUS_OK) {
        return rc;
    }
    if (!is_valid_map(req->map_id) || !is_valid_mode(req->mode_flags)) {
        return STATUS_ERR_INVALID;
    }

    for (i = 0; i < MAX_ROOMS; i++) {
        if (mgr->rooms[i].active) {
            if (strncmp(mgr->rooms[i].room_name, req->room_name, MAX_ROOM_NAME_LEN) == 0) {
                return STATUS_ERR_EXISTS;
            }
        } else if (free_idx < 0) {
            free_idx = (int)i;
        }
    }

    if (free_idx < 0) {
        return STATUS_ERR_ROOM_FULL;
    }

    r = &mgr->rooms[free_idx];
    memset(r, 0, sizeof(*r));
    r->active = 1;
    r->room_id = mgr->next_room_id++;
    util_copy_str(r->room_name, sizeof(r->room_name), req->room_name);
    r->map_id = req->map_id;
    r->mode_flags = req->mode_flags;
    r->status = ROOM_WAITING;
    r->p1 = *host;
    *out_room_id = r->room_id;
    return STATUS_OK;
}

/*
 * Đóng gói danh sách phòng cho ROOM_LIST_RESP
 *
 *    out_buf: [count 2B BE][ phòng 1: 40B ][ phòng 2: 40B ] ...
 */
size_t room_serialize_list(const room_manager_t *mgr,
                           uint8_t *out_buf,
                           size_t buf_cap) {
    uint16_t count = 0;
    uint16_t count_net;
    size_t offset = sizeof(uint16_t);
    size_t i;

    for (i = 0; i < MAX_ROOMS; i++) {
        const room_t *r = &mgr->rooms[i];
        tcp_room_info_t info;

        if (!r->active) {
            continue;
        }
        if (offset + sizeof(info) > buf_cap) {
            break;
        }

        memset(&info, 0, sizeof(info));
        info.room_id = htonl(r->room_id);
        util_copy_str(info.room_name, sizeof(info.room_name), r->room_name);
        info.player_count = r->has_p2 ? 2u : 1u;
        info.status = r->status;
        info.map_id = r->map_id;
        info.mode_flags = r->mode_flags;

        memcpy(out_buf + offset, &info, sizeof(info));
        offset += sizeof(info);
        count++;
    }

    count_net = htons(count);
    memcpy(out_buf, &count_net, sizeof(count_net));
    return offset;
}

/* Vào phòng làm P2: phòng phải tồn tại, chưa đấu, còn chỗ */
uint8_t room_join(room_manager_t *mgr,
                  uint32_t room_id,
                  const room_player_t *guest) {
    room_t *r;

    if (room_find_by_user(mgr, guest->user_id) != NULL) {
        return STATUS_ERR_BAD_STATE;
    }

    r = room_find_by_id(mgr, room_id);
    if (r == NULL) {
        return STATUS_ERR_NOT_FOUND;
    }
    if (r->status == ROOM_IN_BATTLE) {
        return STATUS_ERR_BAD_STATE;
    }
    if (r->has_p2) {
        return STATUS_ERR_ROOM_FULL;
    }

    r->p2 = *guest;
    r->has_p2 = 1;
    reset_ready(r);
    return STATUS_OK;
}

/*
 * Ba trường hợp
 *    chỉ có 1 người      ─▶ xoá phòng (out_destroyed = 1)
 *    host rời, có P2     ─▶ P2 lên làm host
 *    guest rời           ─▶ host ở lại
 */
uint8_t room_leave(room_manager_t *mgr,
                   uint32_t user_id,
                   uint32_t *out_room_id,
                   int *out_destroyed,
                   uint32_t *out_remaining_user_id) {
    room_t *r = room_find_by_user(mgr, user_id);

    *out_room_id = 0;
    *out_destroyed = 0;
    *out_remaining_user_id = 0;
    if (r == NULL) {
        return STATUS_ERR_NOT_FOUND;
    }
    *out_room_id = r->room_id;

    if (!r->has_p2) {
        /* Phòng rỗng: giải phóng ngay lập tức */
        memset(r, 0, sizeof(*r));
        *out_destroyed = 1;
        return STATUS_OK;
    }
    if (r->p1.user_id == user_id) {
        /* Chuyển quyền chủ phòng cho P2 */
        r->p1 = r->p2;
    }
    memset(&r->p2, 0, sizeof(r->p2));
    r->has_p2 = 0;
    reset_ready(r);
    *out_remaining_user_id = r->p1.user_id;
    return STATUS_OK;
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [3] READY / BẮT ĐẦU / KẾT THÚC TRẬN
 * ══════════════════════════════════════════════════════════════════════════ */

/* Gói GAME_START riêng cho một người (token và slot của chính họ) */
static void fill_game_start(const room_t *r, uint8_t slot, uint16_t udp_port,
                            tcp_game_start_t *out_net) {
    memset(out_net, 0, sizeof(*out_net));
    out_net->session_token = htonl(r->player_tokens[slot]);
    out_net->room_id = htonl(r->room_id);
    out_net->udp_port = htons(udp_port);
    out_net->your_slot = slot;
    out_net->map_id = r->map_id;
    out_net->mode_flags = r->mode_flags;
    out_net->countdown_sec = (uint8_t)ROOM_DEFAULT_COUNTDOWN;
}

/*
 * Đổi cờ Ready. Khi đủ 2 người và cả 2 Ready:
 *    phòng ─▶ IN_BATTLE, sinh token, *out_started = 1 và điền 2 gói GAME_START
 */
uint8_t room_set_ready(room_manager_t *mgr,
                       uint32_t user_id,
                       uint8_t ready,
                       uint16_t udp_port,
                       int *out_started,
                       tcp_game_start_t *out_p1_start_net,
                       tcp_game_start_t *out_p2_start_net) {
    room_t *r = room_find_by_user(mgr, user_id);
    uint8_t flag = ready ? 1u : 0u;

    *out_started = 0;
    if (r == NULL || r->status == ROOM_IN_BATTLE) {
        return STATUS_ERR_BAD_STATE;
    }
    if (r->p1.user_id == user_id) {
        r->p1_ready = flag;
    } else {
        r->p2_ready = flag;
    }

    if (r->has_p2 && r->p1_ready && r->p2_ready) {
        /*
         * Token dùng rand(): P1 số chẵn >= 2, P2 = P1 + 1. Khác nhau và khác 0.
         * Token quyết định slot trên kênh UDP.
         */
        /* Giữ bit 31 = 0 để không bao giờ trùng không gian token khán giả (SPECTATOR_TOKEN_BIT) */
        uint32_t token = 2u + ((uint32_t)rand() & 0x3FFFFFFEu);

        r->status = ROOM_IN_BATTLE;
        r->player_tokens[0] = token;
        r->player_tokens[1] = token + 1u;
        fill_game_start(r, 0u, udp_port, out_p1_start_net);
        fill_game_start(r, 1u, udp_port, out_p2_start_net);
        *out_started = 1;
    }
    return STATUS_OK;
}

void room_set_player_elo(room_manager_t *mgr, uint32_t user_id, int32_t elo) {
    room_t *r = room_find_by_user(mgr, user_id);

    if (r == NULL) {
        return;
    }
    if (r->p1.user_id == user_id) {
        r->p1.elo = elo;
    } else {
        r->p2.elo = elo;
    }
}

/* Hết trận: giữ nguyên 2 người, chỉ bỏ Ready để đấu lại */
uint8_t room_end_battle(room_manager_t *mgr, uint32_t room_id) {
    room_t *r = room_find_by_id(mgr, room_id);

    if (r == NULL) {
        return STATUS_ERR_NOT_FOUND;
    }
    reset_ready(r);
    return STATUS_OK;
}

/* Đóng gói ROOM_UPDATE (120 byte) từ trạng thái hiện tại của phòng */
uint8_t room_build_update(room_manager_t *mgr,
                          uint32_t room_id,
                          tcp_room_update_t *out_net) {
    const room_t *r = room_find_by_id(mgr, room_id);

    if (r == NULL) {
        return STATUS_ERR_NOT_FOUND;
    }

    memset(out_net, 0, sizeof(*out_net));
    out_net->room_id = htonl(r->room_id);
    util_copy_str(out_net->room_name, sizeof(out_net->room_name), r->room_name);
    out_net->map_id = r->map_id;
    out_net->mode_flags = r->mode_flags;
    out_net->p1_ready = r->p1_ready;
    out_net->p2_ready = r->p2_ready;
    out_net->p1_user_id = htonl(r->p1.user_id);
    out_net->p1_elo = (int32_t)htonl((uint32_t)r->p1.elo);
    util_copy_str(out_net->p1_name, sizeof(out_net->p1_name), r->p1.username);

    if (r->has_p2) {
        out_net->p2_user_id = htonl(r->p2.user_id);
        out_net->p2_elo = (int32_t)htonl((uint32_t)r->p2.elo);
        util_copy_str(out_net->p2_name, sizeof(out_net->p2_name), r->p2.username);
    }

    return STATUS_OK;
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [4] TÌM PHÒNG
 * ══════════════════════════════════════════════════════════════════════════ */

room_t *room_find_by_id(room_manager_t *mgr, uint32_t room_id) {
    size_t i;

    for (i = 0; i < MAX_ROOMS; i++) {
        if (mgr->rooms[i].active && mgr->rooms[i].room_id == room_id) {
            return &mgr->rooms[i];
        }
    }
    return NULL;
}

room_t *room_find_by_user(room_manager_t *mgr, uint32_t user_id) {
    size_t i;

    for (i = 0; i < MAX_ROOMS; i++) {
        room_t *r = &mgr->rooms[i];
        if (!r->active) {
            continue;
        }
        if (r->p1.user_id == user_id || (r->has_p2 && r->p2.user_id == user_id)) {
            return r;
        }
    }
    return NULL;
}
