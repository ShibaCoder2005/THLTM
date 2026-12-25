#include "room.h"

#include <arpa/inet.h>
#include <string.h>

#include "utils.h"

static void copy_player(room_player_t *dst, const room_player_t *src) {
    dst->user_id = src->user_id;
    dst->elo = src->elo;
    util_copy_str(dst->username, sizeof(dst->username), src->username);
}

static uint32_t alloc_room_id(room_manager_t *mgr) {
    uint32_t id = mgr->next_room_id;
    if (id == 0) {
        id = 1;
    }
    do {
        mgr->next_room_id = id + 1;
        if (mgr->next_room_id == 0) {
            mgr->next_room_id = 1;
        }
        if (room_find_by_id(mgr, id) == NULL) {
            return id;
        }
        id = mgr->next_room_id;
    } while (1);
}

static uint32_t alloc_unique_token(room_manager_t *mgr) {
    uint32_t token;
    do {
        token = util_gen_session_token();
    } while (room_find_by_token(mgr, token) != NULL);
    return token;
}

static int is_valid_map(uint8_t map_id) {
    return (map_id == MAP_ARENA_CLASSIC || map_id == MAP_VOLCANO_LAVA) ? 1 : 0;
}

static int is_valid_mode(uint8_t mode_flags) {
    return ((mode_flags & (uint8_t)(~ROOM_ALLOWED_MODE_MASK)) == 0) ? 1 : 0;
}

void room_mgr_init(room_manager_t *mgr) {
    if (mgr == NULL) {
        return;
    }
    memset(mgr, 0, sizeof(*mgr));
    mgr->next_room_id = 1;
}

uint8_t room_validate_name(const char *raw_name, size_t max_len) {
    size_t len;
    size_t i;
    int has_non_space = 0;

    if (raw_name == NULL || max_len == 0) {
        return STATUS_ERR_INVALID;
    }

    len = strnlen(raw_name, max_len);
    if (len == max_len) {
        /* Khong co '\0' ket thuc trong buffer co dinh */
        return STATUS_ERR_INVALID;
    }
    if (len < MIN_ROOM_NAME_CHARS || len >= MAX_ROOM_NAME_LEN) {
        return STATUS_ERR_INVALID;
    }

    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)raw_name[i];
        if (c < 0x20u || c == 0x7Fu) {
            return STATUS_ERR_INVALID;
        }
        if (c != ' ' && c != '\t') {
            has_non_space = 1;
        }
    }

    return has_non_space ? STATUS_OK : STATUS_ERR_INVALID;
}

uint8_t room_create(room_manager_t *mgr,
                    const room_player_t *host,
                    const tcp_room_create_req_t *req,
                    uint32_t *out_room_id) {
    size_t i;
    int free_idx = -1;
    uint8_t rc;
    room_t *r;

    if (mgr == NULL || host == NULL || req == NULL) {
        return STATUS_ERR_INVALID;
    }
    if (host->user_id == 0) {
        return STATUS_ERR_UNAUTHORIZED;
    }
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
    r->room_id = alloc_room_id(mgr);
    util_copy_str(r->room_name, sizeof(r->room_name), req->room_name);
    r->map_id = req->map_id;
    r->mode_flags = req->mode_flags;
    r->status = ROOM_WAITING;
    copy_player(&r->p1, host);
    r->has_p2 = 0;
    r->p1_ready = 0;
    r->p2_ready = 0;
    memset(r->player_tokens, 0, sizeof(r->player_tokens));

    if (out_room_id != NULL) {
        *out_room_id = r->room_id;
    }
    return STATUS_OK;
}

size_t room_serialize_list(const room_manager_t *mgr,
                           uint8_t *out_buf,
                           size_t buf_cap) {
    uint16_t count = 0;
    uint16_t count_net;
    size_t offset = sizeof(uint16_t);
    size_t i;

    if (mgr == NULL || out_buf == NULL || buf_cap < sizeof(uint16_t)) {
        return 0;
    }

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

uint8_t room_join(room_manager_t *mgr,
                  uint32_t room_id,
                  const room_player_t *guest) {
    room_t *r;

    if (mgr == NULL || guest == NULL) {
        return STATUS_ERR_INVALID;
    }
    if (guest->user_id == 0) {
        return STATUS_ERR_UNAUTHORIZED;
    }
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
    if (r->has_p2 || r->status == ROOM_FULL) {
        return STATUS_ERR_ROOM_FULL;
    }

    copy_player(&r->p2, guest);
    r->has_p2 = 1;
    r->p1_ready = 0;
    r->p2_ready = 0;
    r->status = ROOM_FULL;
    return STATUS_OK;
}

uint8_t room_leave(room_manager_t *mgr,
                   uint32_t user_id,
                   uint32_t *out_room_id,
                   int *out_destroyed,
                   uint32_t *out_remaining_user_id) {
    room_t *r;

    if (out_room_id != NULL) {
        *out_room_id = 0;
    }
    if (out_destroyed != NULL) {
        *out_destroyed = 0;
    }
    if (out_remaining_user_id != NULL) {
        *out_remaining_user_id = 0;
    }

    if (mgr == NULL || user_id == 0) {
        return STATUS_ERR_INVALID;
    }

    r = room_find_by_user(mgr, user_id);
    if (r == NULL) {
        return STATUS_ERR_NOT_FOUND;
    }

    if (out_room_id != NULL) {
        *out_room_id = r->room_id;
    }

    if (r->p1.user_id == user_id) {
        if (r->has_p2) {
            /* Chuyen quyen chu phong cho P2 */
            r->p1 = r->p2;
            memset(&r->p2, 0, sizeof(r->p2));
            r->has_p2 = 0;
            r->p1_ready = 0;
            r->p2_ready = 0;
            r->status = ROOM_WAITING;
            memset(r->player_tokens, 0, sizeof(r->player_tokens));
            if (out_remaining_user_id != NULL) {
                *out_remaining_user_id = r->p1.user_id;
            }
        } else {
            /* Phong rong: giai phong ngay lap tuc */
            memset(r, 0, sizeof(*r));
            if (out_destroyed != NULL) {
                *out_destroyed = 1;
            }
        }
        return STATUS_OK;
    }

    /* P2 roi phong */
    memset(&r->p2, 0, sizeof(r->p2));
    r->has_p2 = 0;
    r->p1_ready = 0;
    r->p2_ready = 0;
    r->status = ROOM_WAITING;
    memset(r->player_tokens, 0, sizeof(r->player_tokens));
    if (out_remaining_user_id != NULL) {
        *out_remaining_user_id = r->p1.user_id;
    }
    return STATUS_OK;
}

uint8_t room_set_ready(room_manager_t *mgr,
                       uint32_t user_id,
                       uint8_t ready,
                       uint16_t udp_port,
                       int *out_started,
                       tcp_game_start_t *out_p1_start_net,
                       tcp_game_start_t *out_p2_start_net) {
    room_t *r;
    uint8_t flag = ready ? 1u : 0u;

    if (out_started != NULL) {
        *out_started = 0;
    }
    if (mgr == NULL || user_id == 0) {
        return STATUS_ERR_INVALID;
    }

    r = room_find_by_user(mgr, user_id);
    if (r == NULL) {
        return STATUS_ERR_BAD_STATE;
    }
    if (r->status == ROOM_IN_BATTLE) {
        return STATUS_ERR_BAD_STATE;
    }

    if (r->p1.user_id == user_id) {
        r->p1_ready = flag;
    } else if (r->has_p2 && r->p2.user_id == user_id) {
        r->p2_ready = flag;
    } else {
        return STATUS_ERR_BAD_STATE;
    }

    if (r->has_p2 && r->p1_ready && r->p2_ready) {
        uint16_t port = (udp_port == 0) ? (uint16_t)UDP_PORT_DEFAULT : udp_port;

        r->status = ROOM_IN_BATTLE;
        /* Moi nguoi 1 token bi mat rieng: token quyet dinh slot tren kenh UDP */
        memset(r->player_tokens, 0, sizeof(r->player_tokens));
        r->player_tokens[0] = alloc_unique_token(mgr);
        r->player_tokens[1] = alloc_unique_token(mgr);

        if (out_p1_start_net != NULL) {
            memset(out_p1_start_net, 0, sizeof(*out_p1_start_net));
            out_p1_start_net->session_token = htonl(r->player_tokens[0]);
            out_p1_start_net->room_id = htonl(r->room_id);
            out_p1_start_net->udp_port = htons(port);
            out_p1_start_net->your_slot = 0u;
            out_p1_start_net->map_id = r->map_id;
            out_p1_start_net->mode_flags = r->mode_flags;
            out_p1_start_net->countdown_sec = (uint8_t)ROOM_DEFAULT_COUNTDOWN;
        }
        if (out_p2_start_net != NULL) {
            memset(out_p2_start_net, 0, sizeof(*out_p2_start_net));
            out_p2_start_net->session_token = htonl(r->player_tokens[1]);
            out_p2_start_net->room_id = htonl(r->room_id);
            out_p2_start_net->udp_port = htons(port);
            out_p2_start_net->your_slot = 1u;
            out_p2_start_net->map_id = r->map_id;
            out_p2_start_net->mode_flags = r->mode_flags;
            out_p2_start_net->countdown_sec = (uint8_t)ROOM_DEFAULT_COUNTDOWN;
        }
        if (out_started != NULL) {
            *out_started = 1;
        }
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

uint8_t room_end_battle(room_manager_t *mgr, uint32_t room_id) {
    room_t *r;

    if (mgr == NULL) {
        return STATUS_ERR_INVALID;
    }
    r = room_find_by_id(mgr, room_id);
    if (r == NULL) {
        return STATUS_ERR_NOT_FOUND;
    }

    memset(r->player_tokens, 0, sizeof(r->player_tokens));
    r->p1_ready = 0;
    r->p2_ready = 0;
    r->status = r->has_p2 ? ROOM_FULL : ROOM_WAITING;
    return STATUS_OK;
}

uint8_t room_build_update(const room_manager_t *mgr,
                          uint32_t room_id,
                          tcp_room_update_t *out_net) {
    size_t i;
    const room_t *r = NULL;

    if (mgr == NULL || out_net == NULL) {
        return STATUS_ERR_INVALID;
    }
    for (i = 0; i < MAX_ROOMS; i++) {
        if (mgr->rooms[i].active && mgr->rooms[i].room_id == room_id) {
            r = &mgr->rooms[i];
            break;
        }
    }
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

room_t *room_find_by_id(room_manager_t *mgr, uint32_t room_id) {
    size_t i;

    if (mgr == NULL || room_id == 0) {
        return NULL;
    }
    for (i = 0; i < MAX_ROOMS; i++) {
        if (mgr->rooms[i].active && mgr->rooms[i].room_id == room_id) {
            return &mgr->rooms[i];
        }
    }
    return NULL;
}

room_t *room_find_by_user(room_manager_t *mgr, uint32_t user_id) {
    size_t i;

    if (mgr == NULL || user_id == 0) {
        return NULL;
    }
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

room_t *room_find_by_token(room_manager_t *mgr, uint32_t session_token) {
    size_t i;

    if (mgr == NULL || session_token == 0) {
        return NULL;
    }
    for (i = 0; i < MAX_ROOMS; i++) {
        if (mgr->rooms[i].active &&
            (mgr->rooms[i].player_tokens[0] == session_token ||
             mgr->rooms[i].player_tokens[1] == session_token)) {
            return &mgr->rooms[i];
        }
    }
    return NULL;
}

size_t room_active_count(const room_manager_t *mgr) {
    size_t i;
    size_t cnt = 0;

    if (mgr == NULL) {
        return 0;
    }
    for (i = 0; i < MAX_ROOMS; i++) {
        if (mgr->rooms[i].active) {
            cnt++;
        }
    }
    return cnt;
}
