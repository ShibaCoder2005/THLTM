#ifndef THLTM_MAP_MODE_H
#define THLTM_MAP_MODE_H

/*
 * map_mode.h - Xu ly Ban do & Che do choi phia Server (STT 9)
 *
 * Dong bo 100% voi BKPvP Arena:
 *   - Kich thuoc ban do: 20 x 12 tile (TILE_SIZE = 64px)
 *   - Tile solid: 1 (tuong), 3 (cot/da)
 *   - Tile walkable: 0 (san), 2 (trang tri), 4 (dung nham - Map 2 volcano.txt)
 *   - Dung nham: dung tren tile 4 bat FSTATE_BURNING, tru 2 HP moi 30 tick (4 HP/giay)
 *   - Che do Sudden Death: dem nguoc 99 giay, het gio ben nhieu HP hon thang (hoa neu bang)
 *   - Che do Double Damage: nhan doi sat thuong moi don danh
 */

#include <stdint.h>

#include "protocol.h"

typedef struct {
    uint8_t map_id;
    uint8_t tiles[ARENA_ROWS][ARENA_COLS];
} arena_map_t;

typedef struct {
    uint16_t ticks_on_lava;
} lava_burn_state_t;

typedef enum {
    SD_ONGOING = 0,
    SD_P1_WIN  = 1,
    SD_P2_WIN  = 2,
    SD_DRAW    = 3
} sudden_death_result_t;

/* Nap ban do tu file text 20x12 (tra 0 neu OK, -1 neu loi) */
int  map_load_file(arena_map_t *map, uint8_t map_id, const char *filepath);

/* Nap ban do tich hop san (khop 100% voi arena.txt va volcano.txt) */
void map_load_builtin(arena_map_t *map, uint8_t map_id);

/* Kiem tra thuoc tinh o ban do */
int map_is_solid_tile(const arena_map_t *map, int col, int row);
int map_is_lava_tile(const arena_map_t *map, int col, int row);

/* Kiem tra va cham 4 goc cua solidArea nhan vat tai toa do the gioi (pos_x, pos_y) */
int map_fighter_collides_solid(const arena_map_t *map, int pos_x, int pos_y);
int map_fighter_on_lava(const arena_map_t *map, int pos_x, int pos_y);

/* Che do Double Damage */
int mode_scale_damage(int base_damage, uint8_t mode_flags);

/*
 * Cap nhat hieu ung bong dung nham moi tick (chi kich hoat tren MAP_VOLCANO_LAVA).
 * Tra ve so HP thuc te da bi tru trong tick nay (0 hoac 1..LAVA_BURN_DAMAGE).
 */
int mode_tick_lava(const arena_map_t *map,
                   int pos_x,
                   int pos_y,
                   uint8_t *hp,
                   uint8_t *state_flags,
                   lava_burn_state_t *burn);

/* Che do Sudden Death (99 giay) */
uint16_t mode_remaining_sec(uint32_t elapsed_ticks, uint8_t mode_flags);
sudden_death_result_t mode_check_sudden_death(uint32_t elapsed_ticks,
                                              uint8_t mode_flags,
                                              uint8_t p1_hp,
                                              uint8_t p2_hp);

#endif /* THLTM_MAP_MODE_H */
