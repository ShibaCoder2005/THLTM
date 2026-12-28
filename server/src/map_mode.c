/*
 * map_mode.c - Hai bản đồ tích hợp, va chạm ô, chế độ chơi
 *
 * Bảng mã ô: xem map_mode.h.
 * Phải khớp với client/res/maps/arena.txt và volcano.txt (unit test đối chiếu).
 *
 * Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *   Bản đồ
 *     + map_load_builtin            nạp một trong hai bản đồ có sẵn
 *     + map_is_solid_tile           ô có chặn đường không (ngoài bản đồ tính là tường)
 *     + map_is_lava_tile            ô có phải dung nham không
 *     - fighter_solid_bounds        thân đấu sĩ đang phủ những ô nào
 *     + map_fighter_collides_solid  đấu sĩ có chạm tường hoặc cột không
 *     + map_fighter_on_lava         đấu sĩ có đang chạm dung nham không
 *
 *   Chế độ chơi
 *     + mode_scale_damage           nhân đôi sát thương nếu bật Double Damage
 *     + mode_tick_lava              đếm thời gian đứng trên dung nham và trừ máu
 *     + mode_remaining_sec          số giây còn lại của Sudden Death
 *     + mode_check_sudden_death     hết giờ chưa và ai thắng
 */

#include "map_mode.h"

#include <string.h>

/* ══════════════════════════════════════════════════════════════════════════
 *  [1] BẢN ĐỒ (1 = tường, 2 = trang trí, 3 = cột, 4 = dung nham)
 * ══════════════════════════════════════════════════════════════════════════ */

/* Map 0: Classic Arena - sân phẳng, 2 khối tường 2x2 ở giữa */
static const uint8_t BUILTIN_CLASSIC_ARENA[ARENA_ROWS][ARENA_COLS] = {
    {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1},
    {1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1},
    {1,0,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,0,1},
    {1,0,2,0,0,0,0,0,0,1,1,0,0,0,0,0,0,2,0,1},
    {1,0,2,0,0,0,0,0,0,1,1,0,0,0,0,0,0,2,0,1},
    {1,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,1},
    {1,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,1},
    {1,0,2,0,0,0,0,0,0,1,1,0,0,0,0,0,0,2,0,1},
    {1,0,2,0,0,0,0,0,0,1,1,0,0,0,0,0,0,2,0,1},
    {1,0,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,0,1},
    {1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1},
    {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1}
};

/* Map 1: Volcano Lava - có các vũng dung nham (4) */
static const uint8_t BUILTIN_VOLCANO_LAVA[ARENA_ROWS][ARENA_COLS] = {
    {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1},
    {1,0,0,0,0,2,4,4,2,0,0,2,4,4,2,0,0,0,0,1},
    {1,0,2,2,0,0,2,2,0,0,0,0,2,2,0,0,2,2,0,1},
    {1,0,2,3,0,0,0,0,0,4,4,0,0,0,0,0,3,2,0,1},
    {1,0,0,0,0,4,4,0,0,4,4,0,0,4,4,0,0,0,0,1},
    {1,0,0,0,0,0,0,0,0,2,2,0,0,0,0,0,0,0,0,1},
    {1,0,0,0,0,0,0,0,0,2,2,0,0,0,0,0,0,0,0,1},
    {1,0,0,0,0,4,4,0,0,4,4,0,0,4,4,0,0,0,0,1},
    {1,0,2,3,0,0,0,0,0,4,4,0,0,0,0,0,3,2,0,1},
    {1,0,2,2,0,0,2,2,0,0,0,0,2,2,0,0,2,2,0,1},
    {1,0,0,0,0,2,4,4,2,0,0,2,4,4,2,0,0,0,0,1},
    {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1}
};

void map_load_builtin(arena_map_t *map, uint8_t map_id) {
    map->map_id = (map_id == MAP_VOLCANO_LAVA) ? MAP_VOLCANO_LAVA : MAP_ARENA_CLASSIC;
    if (map->map_id == MAP_VOLCANO_LAVA) {
        memcpy(map->tiles, BUILTIN_VOLCANO_LAVA, sizeof(map->tiles));
    } else {
        memcpy(map->tiles, BUILTIN_CLASSIC_ARENA, sizeof(map->tiles));
    }
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [2] VA CHẠM
 * ══════════════════════════════════════════════════════════════════════════ */

/* Ngoài bản đồ coi như tường */
int map_is_solid_tile(const arena_map_t *map, int col, int row) {
    uint8_t id;

    if (col < 0 || col >= ARENA_COLS || row < 0 || row >= ARENA_ROWS) {
        return 1;
    }
    id = map->tiles[row][col];
    return (id == 1u || id == 3u) ? 1 : 0;
}

int map_is_lava_tile(const arena_map_t *map, int col, int row) {
    if (col < 0 || col >= ARENA_COLS || row < 0 || row >= ARENA_ROWS) {
        return 0;
    }
    return (map->tiles[row][col] == (uint8_t)TILE_LAVA_ID) ? 1 : 0;
}

/*
 * Kiểm tra 4 góc của solidArea 16x16
 *
 *    (left_col, top_row)    ●────────● (right_col, top_row)
 *                           │ 16x16  │    một góc chạm tường ─▶ va chạm
 *    (left_col, bottom_row) ●────────● (right_col, bottom_row)
 */
static void fighter_solid_bounds(int pos_x, int pos_y,
                                 int *left_col, int *right_col,
                                 int *top_row, int *bottom_row) {
    int left_px   = pos_x + SOLID_AREA_X;
    int right_px  = left_px + SOLID_AREA_W - 1;
    int top_px    = pos_y + SOLID_AREA_Y;
    int bottom_px = top_px + SOLID_AREA_H - 1;

    *left_col   = (left_px < 0) ? -1 : (left_px / TILE_SIZE);
    *right_col  = (right_px < 0) ? -1 : (right_px / TILE_SIZE);
    *top_row    = (top_px < 0) ? -1 : (top_px / TILE_SIZE);
    *bottom_row = (bottom_px < 0) ? -1 : (bottom_px / TILE_SIZE);
}

int map_fighter_collides_solid(const arena_map_t *map, int pos_x, int pos_y) {
    int lc, rc, tr, br;

    fighter_solid_bounds(pos_x, pos_y, &lc, &rc, &tr, &br);
    return map_is_solid_tile(map, lc, tr) ||
        map_is_solid_tile(map, rc, tr) ||
        map_is_solid_tile(map, lc, br) ||
        map_is_solid_tile(map, rc, br);
}

int map_fighter_on_lava(const arena_map_t *map, int pos_x, int pos_y) {
    int lc, rc, tr, br;

    fighter_solid_bounds(pos_x, pos_y, &lc, &rc, &tr, &br);
    return map_is_lava_tile(map, lc, tr) ||
        map_is_lava_tile(map, rc, tr) ||
        map_is_lava_tile(map, lc, br) ||
        map_is_lava_tile(map, rc, br);
}

/* ══════════════════════════════════════════════════════════════════════════
 *  [3] CHẾ ĐỘ CHƠI
 * ══════════════════════════════════════════════════════════════════════════ */

int mode_scale_damage(int base_damage, uint8_t mode_flags) {
    return ((mode_flags & MODE_DOUBLE_DAMAGE) != 0) ? (base_damage * 2) : base_damage;
}

/*
 * Dung nham: đứng liên tục đủ 30 tick thì mất 2 HP
 *
 *    tick trên lava:  1 ........ 30 (-2 HP)  1 ........ 30 (-2 HP)
 *    bước ra ngoài  :  bộ đếm về 0, tắt cờ BURNING
 */
int mode_tick_lava(const arena_map_t *map,
                   int pos_x,
                   int pos_y,
                   uint8_t *hp,
                   uint8_t *state_flags,
                   lava_burn_state_t *burn) {
    if (map->map_id != MAP_VOLCANO_LAVA || !map_fighter_on_lava(map, pos_x, pos_y)) {
        *state_flags &= (uint8_t)(~FSTATE_BURNING);
        burn->ticks_on_lava = 0;
        return 0;
    }

    *state_flags |= (uint8_t)FSTATE_BURNING;
    burn->ticks_on_lava++;
    if (burn->ticks_on_lava >= (uint16_t)LAVA_BURN_INTERVAL) {
        int dmg = LAVA_BURN_DAMAGE;
        int actual;

        burn->ticks_on_lava = 0;
        if (*hp == 0) {
            return 0;
        }
        actual = (*hp < (uint8_t)dmg) ? (int)(*hp) : dmg;
        *hp = (uint8_t)(*hp - (uint8_t)actual);
        return actual;
    }
    return 0;
}

/* Số giây còn lại để hiển thị (0 nếu không phải Sudden Death) */
uint16_t mode_remaining_sec(uint32_t elapsed_ticks, uint8_t mode_flags) {
    uint32_t elapsed_sec;

    if ((mode_flags & MODE_SUDDEN_DEATH) == 0) {
        return 0;
    }
    elapsed_sec = elapsed_ticks / TICK_RATE_HZ;
    if (elapsed_sec >= SUDDEN_DEATH_SEC) {
        return 0;
    }
    return (uint16_t)(SUDDEN_DEATH_SEC - elapsed_sec);
}

/* Hết 99 giây: ai nhiều máu hơn thắng, bằng nhau thì hoà */
sudden_death_result_t mode_check_sudden_death(uint32_t elapsed_ticks,
                                              uint8_t mode_flags,
                                              uint8_t p1_hp,
                                              uint8_t p2_hp) {
    uint32_t limit_ticks = (uint32_t)SUDDEN_DEATH_SEC * TICK_RATE_HZ;

    if ((mode_flags & MODE_SUDDEN_DEATH) == 0) {
        return SD_ONGOING;
    }
    if (elapsed_ticks < limit_ticks) {
        return SD_ONGOING;
    }
    if (p1_hp > p2_hp) {
        return SD_P1_WIN;
    }
    if (p2_hp > p1_hp) {
        return SD_P2_WIN;
    }
    return SD_DRAW;
}
