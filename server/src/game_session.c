/*
 * game_session.c - Trái tim của server: mô phỏng trận đấu 60Hz
 *
 * Một tick (16,67 ms) = một lần gọi battle_tick
 *
 *    ┌──────────────────────────────────────────────────────────────────────┐
 *    │ [1] quá 3000 ms không nhận UDP?  ── có ──▶ kết thúc: DISCONNECT      │
 *    │ [2] còn đếm ngược đầu trận?      ── có ──▶ giảm 1, dừng tại đây      │
 *    │ [3] update_fighter(P1) ─▶ update_fighter(P2) ─▶ update_projectiles   │
 *    │ [4] có người HP = 0?             ── có ──▶ kết thúc: KO              │
 *    │ [5] Sudden Death hết 99 giây?    ── có ──▶ kết thúc: TIMEOUT         │
 *    └──────────────────────────────────────────────────────────────────────┘
 *
 * Phím đến bất kỳ lúc nào qua battle_handle_udp (chỉ ghi nhớ), còn việc áp dụng
 * phím chỉ xảy ra trong tick. P1 được cập nhật trước P2 nên khi hai bên cùng ra
 * đòn kết liễu trong một tick, P1 thắng.
 *
 * Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *   [1] Hình học va chạm
 *     - rects_overlap         hai hình chữ nhật có giao nhau không
 *     - fighter_solid_rect    vùng thân 16x16 của đấu sĩ hoặc đạn
 *     - sword_hit_rect        vùng kiếm chém tới theo hướng quay mặt
 *
 *   [2] Quản lý trận
 *     - init_slot             đặt đấu sĩ vào ô xuất phát, đầy máu
 *     + battle_mgr_init       xoá trắng danh sách trận
 *     + battle_start          tạo trận từ một phòng đã đủ Ready
 *     + battle_remove         giải phóng ô trận
 *     + battle_find_by_token  từ token suy ra trận và người chơi
 *     + battle_find_by_user   tìm trận mà một người đang đấu
 *
 *   [3] Gói UDP
 *     - apply_emote           bật biểu cảm 1..4 trong 2 giây
 *     + battle_handle_udp     nhận HANDSHAKE, INPUT, EMOTE...; lọc token và seq cũ
 *
 *   [4] Chiến đấu
 *     - apply_damage          trừ máu, xét đỡ đòn và chết
 *     - spawn_projectile      tạo đạn Fireball hoặc Plasma
 *     - update_fighter        một tick của một đấu sĩ: đỡ, đi, chém, bắn, dung nham
 *     - update_projectiles    một tick của mọi viên đạn: bay, chạm tường, trúng người
 *
 *   [5] Tick
 *     + battle_tick           chạy một nhịp trận đấu và xét kết thúc
 *     + battle_forfeit_user   xử thua ngay (đầu hàng, rời phòng, đứt TCP)
 *
 *   [6] Đóng gói snapshot
 *     - pack_fighter          đổi một đấu sĩ sang dạng gửi đi
 *     + battle_pack_snapshot  đóng gói toàn bộ trận thành 64 byte
 */

#include "game_session.h"

#include <arpa/inet.h>
#include <stdlib.h>
#include <string.h>

#include "net_udp.h"

/* ══════════════════════════════════════════════════════════════════════════
 *  [1] HÌNH HỌC VA CHẠM
 * ══════════════════════════════════════════════════════════════════════════ */

/* Hình chữ nhật: góc trên trái (x, y), rộng w, cao h */
typedef struct {
    int x;
    int y;
    int w;
    int h;
} rect_t;

/* Hai hình chữ nhật có giao nhau không (chạm mép không tính là giao) */
static int rects_overlap(rect_t a, rect_t b) {
    return (a.x < b.x + b.w &&
            a.x + a.w > b.x &&
            a.y < b.y + b.h &&
            a.y + a.h > b.y) ? 1 : 0;
}

/* Vùng va chạm 16x16 của đấu sĩ (cũng dùng cho viên đạn) */
static rect_t fighter_solid_rect(int pos_x, int pos_y) {
    rect_t r;
    r.x = pos_x + SOLID_AREA_X;
    r.y = pos_y + SOLID_AREA_Y;
    r.w = SOLID_AREA_W;
    r.h = SOLID_AREA_H;
    return r;
}

/*
 * Vùng chém: nối dài 30 px từ solidArea về phía đang quay mặt
 *
 *                     ┌──────┐
 *                     │  UP  │ 16 x 30
 *                     │      │
 *           ┌─────────┼──────┼─────────┐
 *           │  LEFT   │ ▓▓▓▓ │  RIGHT  │ 30 x 16
 *           └─────────┼──────┼─────────┘
 *                     │ DOWN │
 *                     │      │
 *                     └──────┘
 *           ▓▓▓▓ = solidArea 16x16 của người chém
 */
static rect_t sword_hit_rect(const battle_slot_t *f) {
    rect_t r = fighter_solid_rect(f->pos_x, f->pos_y);
    switch (f->direction) {
        case DIR_UP:
            r.y -= SWORD_ATTACK_AREA_H;
            r.h = SWORD_ATTACK_AREA_H;
            break;
        case DIR_DOWN:
            r.y += r.h;
            r.h = SWORD_ATTACK_AREA_H;
            break;
        case DIR_LEFT:
            r.x -= SWORD_ATTACK_AREA_W;
            r.w = SWORD_ATTACK_AREA_W;
            break;
        case DIR_RIGHT:
        default:
            r.x += r.w;
            r.w = SWORD_ATTACK_AREA_W;
            break;
    }
    return r;
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [2] QUẢN LÝ TRẬN
 * ══════════════════════════════════════════════════════════════════════════ */

/* Đặt đấu sĩ vào ô xuất phát: đầy máu, quay mặt vào nhau */
static void init_slot(battle_slot_t *s, uint32_t user_id, int col, int row, uint8_t dir) {
    memset(s, 0, sizeof(*s));
    s->user_id = user_id;
    s->pos_x = (int16_t)(col * TILE_SIZE);
    s->pos_y = (int16_t)(row * TILE_SIZE);
    s->hp = (uint8_t)FIGHTER_MAX_HP;
    s->direction = dir;
    s->state_flags = (uint8_t)FSTATE_ALIVE;
    s->sprite_num = 1u;
}

void battle_mgr_init(battle_manager_t *bm) {
    memset(bm, 0, sizeof(*bm));
}

/*
 * Tạo trận từ phòng:  tìm ô trống ─▶ chép thông tin phòng ─▶ nạp bản đồ,
 * đặt 2 đấu sĩ ─▶ gán token. Trả NULL nếu hết ô.
 */
battle_session_t *battle_start(battle_manager_t *bm, const room_t *room,
                               uint8_t countdown_sec, uint64_t now_ms) {
    size_t i;
    battle_session_t *b = NULL;

    for (i = 0; i < MAX_ROOMS; i++) {
        if (!bm->sessions[i].active) {
            b = &bm->sessions[i];
            break;
        }
    }
    if (b == NULL) {
        return NULL;
    }

    memset(b, 0, sizeof(*b));
    b->active = 1u;
    b->room_id = room->room_id;
    b->map_id = room->map_id;
    b->mode_flags = room->mode_flags;
    b->countdown_ticks = (uint32_t)countdown_sec * TICK_RATE_HZ;
    b->start_ms = now_ms;

    map_load_builtin(&b->map, room->map_id);
    init_slot(&b->players[0], room->p1.user_id, P1_SPAWN_COL, P1_SPAWN_ROW, DIR_RIGHT);
    init_slot(&b->players[1], room->p2.user_id, P2_SPAWN_COL, P2_SPAWN_ROW, DIR_LEFT);
    for (i = 0; i < MAX_PLAYERS_PER_ROOM; i++) {
        b->players[i].session_token = room->player_tokens[i];
        /* Tính timeout ngay từ đầu trận, kể cả khi client chưa bao giờ handshake */
        b->players[i].last_udp_seen_ms = now_ms;
    }
    return b;
}

void battle_remove(battle_session_t *b) {
    replay_rec_finish(&b->rec);
    memset(b, 0, sizeof(*b));
}

/* Gói UDP chỉ mang token: từ token suy ra cả trận lẫn người chơi */
battle_session_t *battle_find_by_token(battle_manager_t *bm, uint32_t session_token,
                                       battle_slot_t **out_slot) {
    size_t i, p;

    *out_slot = NULL;
    for (i = 0; i < MAX_ROOMS; i++) {
        battle_session_t *b = &bm->sessions[i];
        if (!b->active) {
            continue;
        }
        for (p = 0; p < MAX_PLAYERS_PER_ROOM; p++) {
            if (b->players[p].session_token == session_token) {
                *out_slot = &b->players[p];
                return b;
            }
        }
    }
    return NULL;
}

battle_session_t *battle_find_by_user(battle_manager_t *bm, uint32_t user_id) {
    size_t i;

    for (i = 0; i < MAX_ROOMS; i++) {
        battle_session_t *b = &bm->sessions[i];
        if (!b->active) {
            continue;
        }
        if (b->players[0].user_id == user_id || b->players[1].user_id == user_id) {
            return b;
        }
    }
    return NULL;
}

battle_session_t *battle_find_by_room(battle_manager_t *bm, uint32_t room_id) {
    size_t i;

    for (i = 0; i < MAX_ROOMS; i++) {
        battle_session_t *b = &bm->sessions[i];
        if (b->active && !b->finished && b->room_id == room_id) {
            return b;
        }
    }
    return NULL;
}

battle_session_t *battle_find_spectator_by_token(battle_manager_t *bm,
                                                 uint32_t session_token,
                                                 spectator_slot_t **out_spec) {
    size_t i, s;

    *out_spec = NULL;
    if ((session_token & SPECTATOR_TOKEN_BIT) == 0u) {
        return NULL;
    }
    for (i = 0; i < MAX_ROOMS; i++) {
        battle_session_t *b = &bm->sessions[i];
        if (!b->active) {
            continue;
        }
        for (s = 0; s < MAX_SPECTATORS_PER_BATTLE; s++) {
            if (b->spectators[s].active && b->spectators[s].session_token == session_token) {
                *out_spec = &b->spectators[s];
                return b;
            }
        }
    }
    return NULL;
}

uint8_t battle_add_spectator(battle_session_t *b, uint32_t user_id,
                               uint64_t now_ms, uint32_t *out_token) {
    size_t s;
    size_t free_idx = MAX_SPECTATORS_PER_BATTLE;
    static uint32_t s_spec_seq = 1u;

    if (b == NULL || !b->active || b->finished) {
        return STATUS_ERR_BAD_STATE;
    }
    if (b->players[0].user_id == user_id || b->players[1].user_id == user_id) {
        return STATUS_ERR_BAD_STATE;
    }
    for (s = 0; s < MAX_SPECTATORS_PER_BATTLE; s++) {
        if (b->spectators[s].active) {
            if (b->spectators[s].user_id == user_id) {
                return STATUS_ERR_BAD_STATE;
            }
        } else if (free_idx == MAX_SPECTATORS_PER_BATTLE) {
            free_idx = s;
        }
    }
    if (free_idx == MAX_SPECTATORS_PER_BATTLE) {
        return STATUS_ERR_SPEC_FULL;
    }

    memset(&b->spectators[free_idx], 0, sizeof(b->spectators[free_idx]));
    b->spectators[free_idx].active = 1u;
    b->spectators[free_idx].user_id = user_id;
    /* Sinh token độc nhất có bit 31 = 1 (chỉ đọc) */
    b->spectators[free_idx].session_token =
        SPECTATOR_TOKEN_BIT | ((s_spec_seq++ & 0xFFFFu) << 8) | ((uint32_t)rand() & 0xFFu);
    b->spectators[free_idx].last_udp_seen_ms = now_ms;
    *out_token = b->spectators[free_idx].session_token;
    return STATUS_OK;
}

void battle_remove_spectator(battle_manager_t *bm, uint32_t user_id) {
    size_t i, s;

    for (i = 0; i < MAX_ROOMS; i++) {
        battle_session_t *b = &bm->sessions[i];
        if (!b->active) {
            continue;
        }
        for (s = 0; s < MAX_SPECTATORS_PER_BATTLE; s++) {
            if (b->spectators[s].active && b->spectators[s].user_id == user_id) {
                memset(&b->spectators[s], 0, sizeof(b->spectators[s]));
                return;
            }
        }
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [3] GÓI UDP TỪ CLIENT (chỉ ghi nhớ, chưa mô phỏng)
 * ══════════════════════════════════════════════════════════════════════════ */

/* Bật biểu cảm 1..4 trong 120 tick (2 giây) */
static void apply_emote(battle_slot_t *slot, uint8_t emote_id) {
    if (emote_id >= EMOTE_YAY && emote_id <= EMOTE_HAHAHA) {
        slot->emote_id = emote_id;
        slot->emote_ttl = (uint16_t)EMOTE_DISPLAY_TICKS;
    }
}

/*
 * Luồng xử lý một gói (header đã đổi sang host byte order)
 *
 *    token ─▶ tìm trận + người chơi ── không thấy / trận xong ──▶ bỏ
 *      ├─ HANDSHAKE           ─▶ ghi địa chỉ IP:cổng, trả HANDSHAKE_ACK
 *      ├─ chưa từng handshake ─▶ bỏ
 *      ├─ EMOTE               ─▶ bật biểu cảm
 *      ├─ INPUT               ─▶ seq mới hơn? ── có ──▶ lưu phím đang giữ + sticky
 *      └─ loại khác (HEARTBEAT) ─▶ chỉ làm mới last_udp_seen
 *
 * Sau handshake, địa chỉ nguồn không được kiểm tra lại: token là bằng chứng duy nhất.
 */
void battle_set_grace_ms(battle_session_t *b, uint32_t grace_ms) {
    if (b != NULL) {
        b->grace_ms = grace_ms;
    }
}

int battle_pause_player(battle_session_t *b, uint32_t user_id,
                        uint64_t now_ms, uint8_t *out_slot) {
    uint8_t slot;
    uint8_t bit;

    if (b == NULL || !b->active || b->finished || b->grace_ms == 0u) {
        return 0;
    }
    if (b->players[0].user_id == user_id) {
        slot = 0u;
    } else if (b->players[1].user_id == user_id) {
        slot = 1u;
    } else {
        return 0;
    }
    bit = (uint8_t)(1u << slot);
    if ((b->paused_mask & bit) != 0u) {
        return 0;
    }
    if (b->paused_mask == 0u) {
        b->pause_deadline_ms = now_ms + (uint64_t)b->grace_ms;
    }
    b->paused_mask |= bit;
    b->players[slot].udp_bound = 0u;
    b->players[slot].buttons_held = 0u;
    if (out_slot != NULL) {
        *out_slot = slot;
    }
    return 1;
}

uint8_t battle_resume_player(battle_session_t *b, uint32_t user_id,
                             uint32_t old_token, uint8_t resume_countdown_sec,
                             uint64_t now_ms, uint8_t *out_slot,
                             uint32_t *out_new_token) {
    uint8_t slot;
    uint8_t bit;
    uint32_t new_tok;
    static uint32_t s_recon_seq = 1u;

    if (b == NULL || !b->active || b->finished) {
        return STATUS_ERR_NO_RECON;
    }
    if (b->players[0].user_id == user_id) {
        slot = 0u;
    } else if (b->players[1].user_id == user_id) {
        slot = 1u;
    } else {
        return STATUS_ERR_NO_RECON;
    }
    bit = (uint8_t)(1u << slot);
    if ((b->paused_mask & bit) == 0u) {
        return STATUS_ERR_NO_RECON;
    }
    if (b->players[slot].session_token != old_token) {
        return STATUS_ERR_NO_RECON;
    }

    do {
        new_tok = (((s_recon_seq++ * 2654435761u) ^ ((uint32_t)rand() << 12) ^ (uint32_t)now_ms)
                   & (~SPECTATOR_TOKEN_BIT));
    } while (new_tok == 0u || new_tok == old_token);

    b->players[slot].session_token = new_tok;
    b->players[slot].udp_bound = 0u;
    b->players[slot].has_udp_seq = 0u;
    b->players[slot].buttons_held = 0u;
    memset(&b->players[slot].sticky, 0, sizeof(b->players[slot].sticky));
    b->players[slot].last_udp_seen_ms = now_ms;

    b->paused_mask &= (uint8_t)(~bit);
    if (b->paused_mask == 0u) {
        b->countdown_ticks = (uint32_t)resume_countdown_sec * TICK_RATE_HZ;
        b->players[0].last_udp_seen_ms = now_ms;
        b->players[1].last_udp_seen_ms = now_ms;
    }

    if (out_slot != NULL) {
        *out_slot = slot;
    }
    if (out_new_token != NULL) {
        *out_new_token = new_tok;
    }
    return STATUS_OK;
}

void battle_handle_udp(battle_manager_t *bm,
                       int udp_fd,
                       const struct sockaddr_in *src,
                       const udp_header_t *hdr_host,
                       const uint8_t *payload,
                       size_t payload_len,
                       uint64_t now_ms) {
    battle_session_t *b;
    battle_slot_t *slot;

    /* Luồng khán giả (token bật SPECTATOR_TOKEN_BIT): CHỈ ĐỌC */
    if ((hdr_host->session_token & SPECTATOR_TOKEN_BIT) != 0u) {
        spectator_slot_t *spec = NULL;
        b = battle_find_spectator_by_token(bm, hdr_host->session_token, &spec);
        if (b == NULL || b->finished || spec == NULL) {
            return;
        }
        if (hdr_host->opcode == OP_UDP_HANDSHAKE) {
            spec->udp_bound = 1u;
            spec->udp_addr = *src;
            spec->last_udp_seen_ms = now_ms;
            net_udp_send_packet(udp_fd, src, OP_UDP_HANDSHAKE_ACK, hdr_host->seq,
                                hdr_host->session_token, NULL, 0);
        } else if (hdr_host->opcode == OP_UDP_HEARTBEAT && spec->udp_bound) {
            spec->last_udp_seen_ms = now_ms;
        }
        /* Mọi gói OP_UDP_INPUT / OP_UDP_EMOTE từ khán giả bị bỏ qua hoàn toàn */
        return;
    }

    b = battle_find_by_token(bm, hdr_host->session_token, &slot);
    if (b == NULL || b->finished) {
        return;
    }

    if (hdr_host->opcode == OP_UDP_HANDSHAKE) {
        /* Slot do token quyết định; không tin slot client tự khai trong payload */
        slot->udp_bound = 1u;
        slot->udp_addr = *src;
        slot->last_udp_seen_ms = now_ms;
        net_udp_send_packet(udp_fd, src, OP_UDP_HANDSHAKE_ACK, hdr_host->seq,
                            hdr_host->session_token, NULL, 0);
        return;
    }

    if (!slot->udp_bound) {
        return;
    }
    slot->last_udp_seen_ms = now_ms;

    /* Khi trận đang tạm dừng chờ nối lại: vẫn giữ sống UDP nhưng bỏ qua INPUT/EMOTE */
    if (b->paused_mask != 0u) {
        return;
    }

    if (hdr_host->opcode == OP_UDP_EMOTE) {
        if (payload_len >= 1u) {
            apply_emote(slot, payload[0]);
        }
        return;
    }
    if (hdr_host->opcode == OP_UDP_INPUT && payload_len == sizeof(player_input_pkt_t)) {
        player_input_pkt_t pkt;
        if (slot->has_udp_seq && !util_seq_is_newer(hdr_host->seq, slot->last_udp_seq)) {
            return;
        }
        slot->has_udp_seq = 1u;
        slot->last_udp_seq = hdr_host->seq;

        memcpy(&pkt, payload, sizeof(pkt));
        slot->buttons_held = pkt.buttons;
        util_sticky_push(&slot->sticky, pkt.buttons);
        if (pkt.emote_id != EMOTE_NONE) {
            apply_emote(slot, pkt.emote_id);
        }
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [4] CHIẾN ĐẤU
 * ══════════════════════════════════════════════════════════════════════════ */

/*
 * Trừ máu. Đang đỡ (BLOCKING) hoặc đang chết (DYING) thì không mất gì.
 * HP về 0 ─▶ bỏ cờ ALIVE, bật DYING.
 */
static void apply_damage(battle_slot_t *target, int dmg) {
    if ((target->state_flags & (FSTATE_DYING | FSTATE_BLOCKING)) != 0) {
        return;
    }
    if (target->hp <= (uint8_t)dmg) {
        target->hp = 0;
        target->state_flags &= (uint8_t)(~FSTATE_ALIVE);
        target->state_flags |= (uint8_t)FSTATE_DYING;
    } else {
        target->hp = (uint8_t)(target->hp - (uint8_t)dmg);
    }
}

/*
 * Sinh đạn tại vị trí người bắn, bay theo hướng đang quay mặt.
 * Mỗi người có 2 slot cố định:  slot = owner*2 + (0: Fireball, 1: Plasma)
 *
 *    projs:  [0] P1 lửa   [1] P1 plasma   [2] P2 lửa   [3] P2 plasma
 */
static void spawn_projectile(battle_session_t *b, int owner, uint8_t proj_type) {
    int slot_idx = owner * 2 + ((proj_type == PROJ_PLASMA) ? 1 : 0);
    battle_proj_t *p = &b->projs[slot_idx];
    const battle_slot_t *caster = &b->players[owner];

    p->active = 1u;
    p->owner = (uint8_t)owner;
    p->proj_type = proj_type;
    p->direction = caster->direction;
    p->pos_x = caster->pos_x;
    p->pos_y = caster->pos_y;

    if (proj_type == PROJ_PLASMA) {
        p->speed = (int16_t)PLASMA_SPEED;
        p->damage = (int16_t)mode_scale_damage(PLASMA_DAMAGE, b->mode_flags);
        p->life_ticks = (int16_t)PLASMA_LIFE_TICKS;
    } else {
        p->speed = (int16_t)FIREBALL_SPEED;
        p->damage = (int16_t)mode_scale_damage(FIREBALL_DAMAGE, b->mode_flags);
        p->life_ticks = (int16_t)FIREBALL_LIFE_TICKS;
    }
}

/*
 * Cập nhật một đấu sĩ trong 1 tick
 *
 *    đã chết? ─▶ bỏ qua
 *    giảm hồi chiêu và thời gian emote
 *    buttons = phím đang giữ  +  phím vừa bấm còn hạn (sticky)
 *      ├─ [A] đang chém   ─▶ đếm frame (xem sơ đồ dưới)
 *      ├─ [B] giữ BLOCK   ─▶ đứng đỡ
 *      └─ [C] còn lại     ─▶ di chuyển ─▶ bấm chém, hoặc bắn nếu hết hồi chiêu
 *    cuối cùng: đứng trên dung nham thì bị đốt
 *
 * Dòng thời gian một nhát chém
 *    attack_counter:  1 ─── 5   6 ─────────────────── 25   26
 *                    [ vung  ] [ trúng được 1 lần,      ] [ xong ]
 *                              [ phá được đạn đối thủ   ]
 */
static void update_fighter(battle_session_t *b, int idx) {
    battle_slot_t *f = &b->players[idx];
    battle_slot_t *opp = &b->players[1 - idx];
    uint8_t buttons;

    if ((f->state_flags & FSTATE_DYING) != 0 || (f->state_flags & FSTATE_ALIVE) == 0) {
        return;
    }

    if (f->skill_cooldown > 0) {
        f->skill_cooldown--;
    }
    if (f->emote_ttl > 0) {
        f->emote_ttl--;
        if (f->emote_ttl == 0) {
            f->emote_id = EMOTE_NONE;
        }
    }

    buttons = util_sticky_sample(&f->sticky, f->buttons_held);

    /* [A] đang chém: không đi, không đỡ được */
    if ((f->state_flags & FSTATE_ATTACKING) != 0) {
        f->attack_counter++;
        if (f->attack_counter <= ATTACK_WINDUP_TICKS) {
            f->sprite_num = 1u;
        } else if (f->attack_counter <= ATTACK_HIT_END_TICKS) {
            rect_t slash = sword_hit_rect(f);
            size_t pi;

            f->sprite_num = 2u;
            if (!f->attack_hit && rects_overlap(slash, fighter_solid_rect(opp->pos_x, opp->pos_y))) {
                f->attack_hit = 1u;
                apply_damage(opp, mode_scale_damage(SWORD_DAMAGE, b->mode_flags));
            }

            /* Chém kiếm phá được đạn đối thủ */
            for (pi = 0; pi < MAX_PROJECTILES; pi++) {
                battle_proj_t *p = &b->projs[pi];
                if (p->active && p->owner != (uint8_t)idx && rects_overlap(slash, fighter_solid_rect(p->pos_x, p->pos_y))) {
                    p->active = 0u;
                }
            }
        } else {
            f->sprite_num = 1u;
            f->attack_counter = 0;
            f->attack_hit = 0;
            f->state_flags &= (uint8_t)(~FSTATE_ATTACKING);
        }
    } else if ((buttons & BTN_BLOCK) != 0) {  /* [B] đỡ đòn */
        f->state_flags |= (uint8_t)FSTATE_BLOCKING;
        f->sprite_num = 1u;
        f->sprite_counter = 0;
    } else {
        /* [C] di chuyển / tấn công */
        int up    = (buttons & BTN_UP) != 0;
        int down  = (buttons & BTN_DOWN) != 0;
        int left  = (buttons & BTN_LEFT) != 0;
        int right = (buttons & BTN_RIGHT) != 0;

        f->state_flags &= (uint8_t)(~FSTATE_BLOCKING);

        /*
         * Không đi chéo: ưu tiên up > down > left > right.
         * Hai phím ngược nhau cùng lúc thì đứng yên.
         */
        if ((up || down || left || right) && !(up && down) && !(left && right)) {
            int nx = f->pos_x;
            int ny = f->pos_y;

            if (up) {
                f->direction = DIR_UP;
                ny -= FIGHTER_SPEED;
            } else if (down) {
                f->direction = DIR_DOWN;
                ny += FIGHTER_SPEED;
            } else if (left) {
                f->direction = DIR_LEFT;
                nx -= FIGHTER_SPEED;
            } else if (right) {
                f->direction = DIR_RIGHT;
                nx += FIGHTER_SPEED;
            }

            f->sprite_counter++;
            if (f->sprite_counter > 12) {
                f->sprite_num = (uint8_t)((f->sprite_num == 1u) ? 2u : ((f->sprite_num == 2u) ? 3u : 1u));
                f->sprite_counter = 0;
            }

            /* Chỉ bước khi vị trí mới không đụng tường và không chồng lên đối thủ */
            if (!map_fighter_collides_solid(&b->map, nx, ny) &&
                !rects_overlap(fighter_solid_rect(nx, ny), fighter_solid_rect(opp->pos_x, opp->pos_y))) {
                f->pos_x = (int16_t)nx;
                f->pos_y = (int16_t)ny;
            }
        } else {
            f->sprite_num = 1u;
            f->sprite_counter = 0;
        }

        /* Ưu tiên: chém > Plasma > Fireball */
        if ((buttons & BTN_ATTACK) != 0) {
            f->state_flags |= (uint8_t)FSTATE_ATTACKING;
            f->attack_counter = 0;
            f->attack_hit = 0;
        } else if (f->skill_cooldown == 0) {
            if ((buttons & BTN_SKILL_I) != 0 && !b->projs[idx * 2 + 1].active) {
                spawn_projectile(b, idx, PROJ_PLASMA);
                f->skill_cooldown = (uint8_t)SKILL_COOLDOWN_TICKS;
            } else if ((buttons & BTN_SKILL_F) != 0 && !b->projs[idx * 2].active) {
                spawn_projectile(b, idx, PROJ_FIREBALL);
                f->skill_cooldown = (uint8_t)SKILL_COOLDOWN_TICKS;
            }
        }
    }

    mode_tick_lava(&b->map, f->pos_x, f->pos_y, &f->hp, &f->state_flags, &f->burn);
    if (f->hp == 0) {
        f->state_flags &= (uint8_t)(~FSTATE_ALIVE);
        f->state_flags |= (uint8_t)FSTATE_DYING;
    }
}

/*
 * Mỗi viên đạn: bay 1 bước ─▶ đụng tường? tắt ─▶ trúng đối thủ? trừ máu, tắt
 * ─▶ hết thời gian sống? tắt.  (Đỡ đòn vẫn làm đạn biến mất nhưng không mất máu.)
 */
static void update_projectiles(battle_session_t *b) {
    size_t i;
    for (i = 0; i < MAX_PROJECTILES; i++) {
        battle_proj_t *p = &b->projs[i];
        battle_slot_t *opp;

        if (!p->active) {
            continue;
        }
        switch (p->direction) {
            case DIR_UP:    p->pos_y = (int16_t)(p->pos_y - p->speed); break;
            case DIR_DOWN:  p->pos_y = (int16_t)(p->pos_y + p->speed); break;
            case DIR_LEFT:  p->pos_x = (int16_t)(p->pos_x - p->speed); break;
            case DIR_RIGHT: p->pos_x = (int16_t)(p->pos_x + p->speed); break;
            default: break;
        }

        if (map_fighter_collides_solid(&b->map, p->pos_x, p->pos_y)) {
            p->active = 0u;
            continue;
        }

        opp = &b->players[1 - p->owner];
        if (rects_overlap(fighter_solid_rect(p->pos_x, p->pos_y), fighter_solid_rect(opp->pos_x, opp->pos_y))) {
            apply_damage(opp, p->damage);
            p->active = 0u;
            continue;
        }

        p->life_ticks--;
        if (p->life_ticks <= 0) {
            p->active = 0u;
        }
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [5] TICK (thứ tự [1]..[5] như sơ đồ đầu file)
 * ══════════════════════════════════════════════════════════════════════════ */

void battle_tick(battle_session_t *b, uint64_t now_ms) {
    sudden_death_result_t sd;
    int p0_dead, p1_dead;

    if (b->finished) {
        return;
    }

    b->server_tick++;

    /* Thu hồi khán giả im lặng UDP quá hạn (tuyệt đối không ảnh hưởng trận chính) */
    {
        size_t s;
        for (s = 0; s < MAX_SPECTATORS_PER_BATTLE; s++) {
            if (b->spectators[s].active &&
                now_ms > b->spectators[s].last_udp_seen_ms + UDP_TIMEOUT_MS) {
                b->spectators[s].udp_bound = 0u;
            }
        }
    }

    /* [0] Đang tạm dừng chờ nối lại trận (B6): đóng băng vật lý, Sudden Death, dung nham */
    if (b->paused_mask != 0u) {
        if ((b->paused_mask & 1u) == 0u) {
            b->players[0].last_udp_seen_ms = now_ms;
        }
        if ((b->paused_mask & 2u) == 0u) {
            b->players[1].last_udp_seen_ms = now_ms;
        }
        if (now_ms >= b->pause_deadline_ms) {
            b->finished = 1u;
            b->end_reason = END_REASON_DISCONNECT;
            b->winner_user_id = (b->paused_mask == 3u)
                                ? 0u
                                : ((b->paused_mask & 1u) ? b->players[1].user_id : b->players[0].user_id);
        }
        return;
    }

    /* [1] mất mạng: kể cả người chưa từng handshake. Cả hai mất thì hoà. */
    p0_dead = (now_ms > b->players[0].last_udp_seen_ms + UDP_TIMEOUT_MS);
    p1_dead = (now_ms > b->players[1].last_udp_seen_ms + UDP_TIMEOUT_MS);
    if (p0_dead || p1_dead) {
        if (b->grace_ms > 0u) {
            uint8_t ps = 0u;
            if (p0_dead && battle_pause_player(b, b->players[0].user_id, now_ms, &ps)) {
                b->pause_notify_mask |= (uint8_t)(1u << ps);
            }
            if (p1_dead && battle_pause_player(b, b->players[1].user_id, now_ms, &ps)) {
                b->pause_notify_mask |= (uint8_t)(1u << ps);
            }
            return;
        }
        b->finished = 1u;
        b->end_reason = END_REASON_DISCONNECT;
        b->winner_user_id = (p0_dead && p1_dead) ? 0u : (p0_dead ? b->players[1].user_id : b->players[0].user_id);
        return;
    }

    /* [2] đếm ngược: khoá di chuyển/tấn công, chưa tính 99s Sudden Death */
    if (b->countdown_ticks > 0) {
        b->countdown_ticks--;
        return;
    }

    /* [3] mô phỏng */
    b->battle_elapsed_ticks++;

    update_fighter(b, 0);
    update_fighter(b, 1);
    update_projectiles(b);

    /* [4] KO */
    if (b->players[0].hp == 0 || b->players[1].hp == 0) {
        b->finished = 1u;
        b->end_reason = END_REASON_KO;
        if (b->players[0].hp == 0 && b->players[1].hp == 0) {
            b->winner_user_id = 0u;
        } else {
            b->winner_user_id = (b->players[0].hp == 0) ? b->players[1].user_id : b->players[0].user_id;
        }
        return;
    }

    /* [5] hết giờ */
    sd = mode_check_sudden_death(b->battle_elapsed_ticks, b->mode_flags,
                                 b->players[0].hp, b->players[1].hp);
    if (sd != SD_ONGOING) {
        b->finished = 1u;
        b->end_reason = END_REASON_TIMEOUT;
        if (sd == SD_P1_WIN) {
            b->winner_user_id = b->players[0].user_id;
        } else if (sd == SD_P2_WIN) {
            b->winner_user_id = b->players[1].user_id;
        } else {
            b->winner_user_id = 0u;
        }
    }
}

/* Xử thua ngay (đầu hàng hoặc đứt TCP): người còn lại thắng */
void battle_forfeit_user(battle_manager_t *bm, uint32_t user_id, uint8_t reason) {
    battle_session_t *b = battle_find_by_user(bm, user_id);
    if (b == NULL || b->finished) {
        return;
    }
    b->finished = 1u;
    b->end_reason = reason;
    if (b->players[0].user_id == user_id) {
        b->winner_user_id = b->players[1].user_id;
    } else {
        b->winner_user_id = b->players[0].user_id;
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [6] ĐÓNG GÓI SNAPSHOT (64 byte, xem world_snapshot_pkt_t)
 * ══════════════════════════════════════════════════════════════════════════ */

/* Chỉ gửi những gì client cần để vẽ; toạ độ đổi sang big-endian */
static void pack_fighter(const battle_slot_t *s, fighter_state_t *out_net) {
    memset(out_net, 0, sizeof(*out_net));
    out_net->pos_x          = (int16_t)htons((uint16_t)s->pos_x);
    out_net->pos_y          = (int16_t)htons((uint16_t)s->pos_y);
    out_net->hp             = s->hp;
    out_net->direction      = s->direction;
    out_net->state_flags    = s->state_flags;
    out_net->sprite_num     = s->sprite_num;
    out_net->attack_counter = s->attack_counter;
    out_net->skill_cooldown = s->skill_cooldown;
    out_net->emote_id       = s->emote_id;
}

void battle_pack_snapshot(const battle_session_t *b, world_snapshot_pkt_t *out_net) {
    size_t i;

    memset(out_net, 0, sizeof(*out_net));
    out_net->server_tick   = htonl(b->server_tick);
    out_net->remaining_sec = htons(mode_remaining_sec(b->battle_elapsed_ticks, b->mode_flags));
    out_net->map_id        = b->map_id;
    out_net->mode_flags    = b->mode_flags;
    pack_fighter(&b->players[0], &out_net->p1);
    pack_fighter(&b->players[1], &out_net->p2);

    for (i = 0; i < MAX_PROJECTILES; i++) {
        const battle_proj_t *p = &b->projs[i];
        if (!p->active) {
            continue;
        }
        out_net->projs[i].active    = 1u;
        out_net->projs[i].owner     = p->owner;
        out_net->projs[i].proj_type = p->proj_type;
        out_net->projs[i].direction = p->direction;
        out_net->projs[i].pos_x     = (int16_t)htons((uint16_t)p->pos_x);
        out_net->projs[i].pos_y     = (int16_t)htons((uint16_t)p->pos_y);
    }
}
