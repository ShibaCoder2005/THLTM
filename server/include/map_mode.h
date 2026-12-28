#ifndef THLTM_MAP_MODE_H
#define THLTM_MAP_MODE_H

/*
 * map_mode.h - Bản đồ và chế độ chơi phía server (STT 9)
 *
 *   Mã ô (tile id), bản đồ 20 x 12 ô, mỗi ô 64x64 px
 *
 *     ┌────┬───────────┬─────────────────────┐
 *     │ id │ ý nghĩa   │ đi qua?             │
 *     ├────┼───────────┼─────────────────────┤
 *     │ 0  │ sàn       │ được                │
 *     │ 1  │ tường     │ KHÔNG               │
 *     │ 2  │ trang trí │ được                │
 *     │ 3  │ cột / đá  │ KHÔNG               │
 *     │ 4  │ dung nham │ được, -2 HP/30 tick │
 *     └────┴───────────┴─────────────────────┘
 *     (ô 4 chỉ có ở map Volcano)
 *
 *   Chế độ (mode_flags, ghép được):  SUDDEN_DEATH = đếm 99 giây
 *                                    DOUBLE_DAMAGE = sát thương x2
 *
 * Hàm khai báo (cài đặt ở map_mode.c)
 *
 *   Bản đồ
 *     map_load_builtin            nạp một trong hai bản đồ có sẵn
 *     map_is_solid_tile           ô có chặn đường không (ngoài bản đồ tính là tường)
 *     map_is_lava_tile            ô có phải dung nham không
 *     map_fighter_collides_solid  đấu sĩ có chạm tường hoặc cột không
 *     map_fighter_on_lava         đấu sĩ có đang chạm dung nham không
 *
 *   Chế độ chơi
 *     mode_scale_damage           nhân đôi sát thương nếu bật Double Damage
 *     mode_tick_lava              đếm thời gian đứng trên dung nham và trừ máu
 *     mode_remaining_sec          số giây còn lại của Sudden Death
 *     mode_check_sudden_death     hết giờ chưa và ai thắng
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

/* Nạp bản đồ tích hợp sẵn. Sửa arena.txt/volcano.txt của client thì phải sửa cả map_mode.c
 * (unit test so sánh 2 bên và báo lỗi nếu lệch). */
void map_load_builtin(arena_map_t *map, uint8_t map_id);

/* Kiểm tra thuộc tính ô bản đồ */
int map_is_solid_tile(const arena_map_t *map, int col, int row);
int map_is_lava_tile(const arena_map_t *map, int col, int row);

/* Kiểm tra va chạm 4 góc của solidArea nhân vật tại toạ độ thế giới (pos_x, pos_y) */
int map_fighter_collides_solid(const arena_map_t *map, int pos_x, int pos_y);
int map_fighter_on_lava(const arena_map_t *map, int pos_x, int pos_y);

/* Chế độ Double Damage */
int mode_scale_damage(int base_damage, uint8_t mode_flags);

/*
 * Cập nhật hiệu ứng bỏng dung nham mỗi tick (chỉ kích hoạt trên MAP_VOLCANO_LAVA).
 * Trả về số HP thực tế đã bị trừ trong tick này (0 hoặc 1..LAVA_BURN_DAMAGE).
 */
int mode_tick_lava(const arena_map_t *map,
                   int pos_x,
                   int pos_y,
                   uint8_t *hp,
                   uint8_t *state_flags,
                   lava_burn_state_t *burn);

/* Chế độ Sudden Death (99 giây) */
uint16_t mode_remaining_sec(uint32_t elapsed_ticks, uint8_t mode_flags);
sudden_death_result_t mode_check_sudden_death(uint32_t elapsed_ticks,
                                              uint8_t mode_flags,
                                              uint8_t p1_hp,
                                              uint8_t p2_hp);

#endif /* THLTM_MAP_MODE_H */
