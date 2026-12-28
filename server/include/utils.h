#ifndef THLTM_UTILS_H
#define THLTM_UTILS_H

/*
 * utils.h - Tiện ích dùng chung
 *
 *   - Đồng hồ đơn điệu CLOCK_MONOTONIC (không bị đổi khi chỉnh giờ hệ thống)
 *   - So sánh số thứ tự 16 bit có quay vòng (65535 → 0)
 *   - Copy chuỗi an toàn vào mảng cố định
 *   - Sticky input: giữ phím hành động thêm 3 tick để cú bấm rất ngắn không bị mất
 *
 *        tick:        1        2        3        4
 *        phím thật:  bấm J     -        -        -
 *        server thấy: J        J        J        -
 *
 * Hàm khai báo (cài đặt ở utils.c)
 *
 *   util_now_us         thời gian đơn điệu tính bằng micro giây
 *   util_now_ms         thời gian đơn điệu tính bằng mili giây
 *   util_seq_is_newer   so số thứ tự 16 bit, đúng cả khi quay vòng
 *   util_copy_str       chép chuỗi an toàn, luôn có ký tự kết thúc
 *   util_sticky_push    ghi nhớ phím hành động vừa bấm
 *   util_sticky_sample  lấy phím dùng cho tick này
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

/* Lấy thời gian đơn điệu hiện tại tính bằng mili giây (CLOCK_MONOTONIC) */
uint64_t util_now_ms(void);
uint64_t util_now_us(void);

/* Trả về 1 nếu seq mới hơn last_seq theo số học 16-bit quay vòng, ngược lại 0 */
int util_seq_is_newer(uint16_t seq, uint16_t last_seq);

/* Chép chuỗi C vào buffer cố định và điền '\0' cho toàn bộ byte dư */
void util_copy_str(char *dst, size_t dst_size, const char *src);

/* Ghi nhận và lấy mẫu sticky input 3 khung cho nút chém/skill */
void util_sticky_push(sticky_input_t *st, uint8_t pressed_buttons);
uint8_t util_sticky_sample(sticky_input_t *st, uint8_t held_buttons);

#endif /* THLTM_UTILS_H */
