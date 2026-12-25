#ifndef THLTM_UTILS_H
#define THLTM_UTILS_H

/*
 * utils.h - Cac ham tien ich dung chung cho BKPvP Arena Server (THLTM)
 *
 * Bao gom:
 *   - Dong ho don dieu CLOCK_MONOTONIC (ms) cho 60Hz loop, timeout & RTT
 *   - Sinh session_token ngau nhien 32-bit bang OpenSSL RAND_bytes (fallback /dev/urandom)
 *   - So sanh sequence number 16-bit an toan khi wrap-around (65535 -> 0) cho UDP (STT 7)
 *   - Ma hoa / giai ma 64-bit big-endian cho udp_ping_pkt_t (STT 15)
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

/* Sinh session_token 32-bit khac 0 (dung OpenSSL RAND_bytes, fallback /dev/urandom) */
uint32_t util_gen_session_token(void);

/* Tra ve 1 neu seq moi hon last_seq theo so hoc 16-bit wrap-around, nguoc lai 0 */
int util_seq_is_newer(uint16_t seq, uint16_t last_seq);

/* Ghi/doc so nguyen 64-bit theo thu tu BIG-ENDIAN (network byte order) */
void util_put64_be(uint8_t *buf, uint64_t val);
uint64_t util_get64_be(const uint8_t *buf);

/* Copy chuoi C vao buffer co dinh va dien '\0' cho toan bo byte du */
void util_copy_str(char *dst, size_t dst_size, const char *src);

/* Khoi tao, ghi nhan va lay mau sticky input 3 frame cho nut chem/skill */
void util_sticky_init(sticky_input_t *st);
void util_sticky_push(sticky_input_t *st, uint8_t pressed_buttons);
uint8_t util_sticky_sample(sticky_input_t *st, uint8_t held_buttons);

#endif /* THLTM_UTILS_H */
