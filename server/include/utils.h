#ifndef THLTM_UTILS_H
#define THLTM_UTILS_H

/*
 * utils.h - Cac ham tien ich dung chung cho BKPvP Arena Server (THLTM)
 *
 * Bao gom:
 *   - Dong ho don dieu CLOCK_MONOTONIC (ms) cho 60Hz loop, timeout & RTT
 *   - So sanh sequence number 16-bit an toan khi wrap-around (65535 -> 0) cho UDP (STT 7)
 *   - Copy chuoi an toan co NUL-padding cho struct wire co dinh
 *   - Sticky input latch 3 frame cho cac phim hanh dong ngan (chem/skill) (STT 7)
 */

#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

#define STICKY_LATCH_FRAMES 3u
#define STICKY_ACTION_MASK  (BTN_ATTACK | BTN_SKILL_F | BTN_SKILL_I)

typedef struct {
    uint8_t attack_ttl;
    uint8_t skill_f_ttl;
    uint8_t skill_i_ttl;
} sticky_input_t;

/* Lay thoi gian don dieu hien tai tinh bang mili-giay (CLOCK_MONOTONIC) */
uint64_t util_now_ms(void);
uint64_t util_now_us(void);

/* Tra ve 1 neu seq moi hon last_seq theo so hoc 16-bit wrap-around, nguoc lai 0 */
int util_seq_is_newer(uint16_t seq, uint16_t last_seq);

/* Copy chuoi C vao buffer co dinh va dien '\0' cho toan bo byte du */
void util_copy_str(char *dst, size_t dst_size, const char *src);

/* Ghi nhan va lay mau sticky input 3 frame cho nut chem/skill */
void util_sticky_push(sticky_input_t *st, uint8_t pressed_buttons);
uint8_t util_sticky_sample(sticky_input_t *st, uint8_t held_buttons);

#endif /* THLTM_UTILS_H */
