#include "game_session.h"

#include <arpa/inet.h>
#include <string.h>

#include "net_udp.h"

typedef struct {
    int x;
    int y;
    int w;
    int h;
} rect_t;

static int rects_overlap(rect_t a, rect_t b) {
    return (a.x < b.x + b.w &&
            a.x + a.w > b.x &&
            a.y < b.y + b.h &&
            a.y + a.h > b.y) ? 1 : 0;
}

static rect_t fighter_solid_rect(int pos_x, int pos_y) {
    rect_t r;
    r.x = pos_x + SOLID_AREA_X;
    r.y = pos_y + SOLID_AREA_Y;
    r.w = SOLID_AREA_W;
    r.h = SOLID_AREA_H;
    return r;
}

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

static rect_t proj_hit_rect(const battle_proj_t *p) {
    rect_t r;
    r.x = p->pos_x + SOLID_AREA_X;
    r.y = p->pos_y + SOLID_AREA_Y;
    r.w = SOLID_AREA_W;
    r.h = SOLID_AREA_H;
    return r;
}

static int addr_equal(const struct sockaddr_in *a, const struct sockaddr_in *b) {
    return (a->sin_addr.s_addr == b->sin_addr.s_addr &&
            a->sin_port == b->sin_port) ? 1 : 0;
}

static void init_slot(battle_slot_t *s, uint32_t user_id, int col, int row, uint8_t dir) {
    memset(s, 0, sizeof(*s));
    s->user_id = user_id;
    s->pos_x = (int16_t)(col * TILE_SIZE);
    s->pos_y = (int16_t)(row * TILE_SIZE);
    s->hp = (uint8_t)FIGHTER_MAX_HP;
    s->direction = dir;
    s->state_flags = (uint8_t)FSTATE_ALIVE;
    s->sprite_num = 1u;
    util_sticky_init(&s->sticky);
}

void battle_mgr_init(battle_manager_t *bm) {
    if (bm == NULL) {
        return;
    }
    memset(bm, 0, sizeof(*bm));
}

battle_session_t *battle_start(battle_manager_t *bm, const room_t *room,
                               uint8_t countdown_sec, uint64_t now_ms) {
    size_t i;
    battle_session_t *b = NULL;
    const char *map_path;

    if (bm == NULL || room == NULL || !room->has_p2) {
        return NULL;
    }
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
    b->session_token = room->session_token;
    b->map_id = room->map_id;
    b->mode_flags = room->mode_flags;
    b->countdown_ticks = (uint32_t)countdown_sec * TICK_RATE_HZ;
    b->start_ms = now_ms;

    map_path = (room->map_id == MAP_VOLCANO_LAVA)
                   ? "../client/res/maps/volcano.txt"
                   : "../client/res/maps/arena.txt";
    if (map_load_file(&b->map, room->map_id, map_path) != 0) {
        map_load_builtin(&b->map, room->map_id);
    }

    init_slot(&b->players[0], room->p1.user_id, P1_SPAWN_COL, P1_SPAWN_ROW, DIR_RIGHT);
    init_slot(&b->players[1], room->p2.user_id, P2_SPAWN_COL, P2_SPAWN_ROW, DIR_LEFT);
    return b;
}

void battle_remove(battle_manager_t *bm, battle_session_t *b) {
    (void)bm;
    if (b == NULL) {
        return;
    }
    memset(b, 0, sizeof(*b));
}

battle_session_t *battle_find_by_token(battle_manager_t *bm, uint32_t session_token) {
    size_t i;
    if (bm == NULL || session_token == 0) {
        return NULL;
    }
    for (i = 0; i < MAX_ROOMS; i++) {
        if (bm->sessions[i].active && bm->sessions[i].session_token == session_token) {
            return &bm->sessions[i];
        }
    }
    return NULL;
}

battle_session_t *battle_find_by_room(battle_manager_t *bm, uint32_t room_id) {
    size_t i;
    if (bm == NULL || room_id == 0) {
        return NULL;
    }
    for (i = 0; i < MAX_ROOMS; i++) {
        if (bm->sessions[i].active && bm->sessions[i].room_id == room_id) {
            return &bm->sessions[i];
        }
    }
    return NULL;
}

battle_session_t *battle_find_by_user(battle_manager_t *bm, uint32_t user_id) {
    size_t i;
    if (bm == NULL || user_id == 0) {
        return NULL;
    }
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

static battle_slot_t *find_slot_by_addr(battle_session_t *b, const struct sockaddr_in *src) {
    size_t i;
    for (i = 0; i < MAX_PLAYERS_PER_ROOM; i++) {
        if (b->players[i].udp_bound && addr_equal(&b->players[i].udp_addr, src)) {
            return &b->players[i];
        }
    }
    return NULL;
}

static void apply_emote(battle_slot_t *slot, uint8_t emote_id) {
    if (emote_id >= EMOTE_YAY && emote_id <= EMOTE_HAHAHA) {
        slot->emote_id = emote_id;
        slot->emote_ttl = (uint16_t)EMOTE_DISPLAY_TICKS;
    }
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

    if (bm == NULL || src == NULL || hdr_host == NULL) {
        return;
    }
    b = battle_find_by_token(bm, hdr_host->session_token);
    if (b == NULL || b->finished) {
        return;
    }

    if (hdr_host->opcode == OP_UDP_HANDSHAKE) {
        if (payload_len == 1u && payload != NULL && payload[0] < MAX_PLAYERS_PER_ROOM) {
            slot = &b->players[payload[0]];
        } else {
            slot = find_slot_by_addr(b, src);
            if (slot == NULL) {
                if (!b->players[0].udp_bound) {
                    slot = &b->players[0];
                } else if (!b->players[1].udp_bound) {
                    slot = &b->players[1];
                }
            }
        }
        if (slot != NULL) {
            slot->udp_bound = 1u;
            slot->udp_addr = *src;
            slot->last_udp_seen_ms = now_ms;
            net_udp_send_handshake_ack(udp_fd, src, hdr_host->seq, hdr_host->session_token);
        }
        return;
    }

    slot = find_slot_by_addr(b, src);
    if (slot == NULL) {
        return;
    }
    slot->last_udp_seen_ms = now_ms;

    if (hdr_host->opcode == OP_UDP_HEARTBEAT) {
        return;
    }
    if (hdr_host->opcode == OP_UDP_EMOTE) {
        if (payload_len >= 1u && payload != NULL) {
            apply_emote(slot, payload[0]);
        }
        return;
    }
    if (hdr_host->opcode == OP_UDP_INPUT && payload_len == sizeof(player_input_pkt_t) && payload != NULL) {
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

static void apply_damage(battle_slot_t *target, int dmg) {
    if (target == NULL || (target->state_flags & FSTATE_DYING) != 0) {
        return;
    }
    if ((target->state_flags & FSTATE_BLOCKING) != 0 || dmg <= 0) {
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

static void spawn_projectile(battle_session_t *b, int owner, uint8_t proj_type) {
    int slot_idx = owner * 2 + ((proj_type == PROJ_PLASMA) ? 1 : 0);
    battle_proj_t *p;
    const battle_slot_t *caster = &b->players[owner];

    if (slot_idx < 0 || slot_idx >= MAX_PROJECTILES) {
        return;
    }
    p = &b->projs[slot_idx];
    if (p->active) {
        return;
    }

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
            /* Chem kiem pha duoc dan doi thu */
            for (pi = 0; pi < MAX_PROJECTILES; pi++) {
                battle_proj_t *p = &b->projs[pi];
                if (p->active && p->owner != (uint8_t)idx && rects_overlap(slash, proj_hit_rect(p))) {
                    p->active = 0u;
                }
            }
        } else {
            f->sprite_num = 1u;
            f->attack_counter = 0;
            f->attack_hit = 0;
            f->state_flags &= (uint8_t)(~FSTATE_ATTACKING);
        }
    } else if ((buttons & BTN_BLOCK) != 0) {
        f->state_flags |= (uint8_t)FSTATE_BLOCKING;
        f->sprite_num = 1u;
        f->sprite_counter = 0;
    } else {
        int up    = (buttons & BTN_UP) != 0;
        int down  = (buttons & BTN_DOWN) != 0;
        int left  = (buttons & BTN_LEFT) != 0;
        int right = (buttons & BTN_RIGHT) != 0;

        f->state_flags &= (uint8_t)(~FSTATE_BLOCKING);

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

            if (!map_fighter_collides_solid(&b->map, nx, ny) &&
                !rects_overlap(fighter_solid_rect(nx, ny), fighter_solid_rect(opp->pos_x, opp->pos_y))) {
                f->pos_x = (int16_t)nx;
                f->pos_y = (int16_t)ny;
            }
        } else {
            f->sprite_num = 1u;
            f->sprite_counter = 0;
        }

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
        if (rects_overlap(proj_hit_rect(p), fighter_solid_rect(opp->pos_x, opp->pos_y))) {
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

void battle_tick(battle_session_t *b, uint64_t now_ms) {
    sudden_death_result_t sd;
    int p0_dead, p1_dead;

    if (b == NULL || !b->active || b->finished) {
        return;
    }

    b->server_tick++;

    /* Kiem tra UDP timeout > 3000ms */
    p0_dead = (b->players[0].udp_bound && now_ms > b->players[0].last_udp_seen_ms + UDP_TIMEOUT_MS);
    p1_dead = (b->players[1].udp_bound && now_ms > b->players[1].last_udp_seen_ms + UDP_TIMEOUT_MS);
    if (p0_dead || p1_dead) {
        b->finished = 1u;
        b->end_reason = END_REASON_DISCONNECT;
        b->winner_user_id = (p0_dead && p1_dead) ? 0u : (p0_dead ? b->players[1].user_id : b->players[0].user_id);
        return;
    }

    /* Trong countdown: khoa di chuyen/tan cong, khong dem 99s Sudden Death */
    if (b->countdown_ticks > 0) {
        b->countdown_ticks--;
        return;
    }

    b->battle_elapsed_ticks++;

    update_fighter(b, 0);
    update_fighter(b, 1);
    update_projectiles(b);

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
    if (b == NULL || out_net == NULL) {
        return;
    }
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
