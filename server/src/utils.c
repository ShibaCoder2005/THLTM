#include "utils.h"

#include <string.h>
#include <time.h>

uint64_t util_now_us(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
}

uint64_t util_now_ms(void) {
    return util_now_us() / 1000ULL;
}

int util_seq_is_newer(uint16_t seq, uint16_t last_seq) {
    return ((int16_t)(seq - last_seq) > 0) ? 1 : 0;
}

void util_copy_str(char *dst, size_t dst_size, const char *src) {
    strncpy(dst, src, dst_size - 1);
    dst[dst_size - 1] = '\0';
}

void util_sticky_push(sticky_input_t *st, uint8_t pressed_buttons) {
    if ((pressed_buttons & BTN_ATTACK) != 0) {
        st->attack_ttl = (uint8_t)STICKY_LATCH_FRAMES;
    }
    if ((pressed_buttons & BTN_SKILL_F) != 0) {
        st->skill_f_ttl = (uint8_t)STICKY_LATCH_FRAMES;
    }
    if ((pressed_buttons & BTN_SKILL_I) != 0) {
        st->skill_i_ttl = (uint8_t)STICKY_LATCH_FRAMES;
    }
}

uint8_t util_sticky_sample(sticky_input_t *st, uint8_t held_buttons) {
    uint8_t out = held_buttons;

    if (st->attack_ttl > 0) {
        out |= (uint8_t)BTN_ATTACK;
        st->attack_ttl--;
    }
    if (st->skill_f_ttl > 0) {
        out |= (uint8_t)BTN_SKILL_F;
        st->skill_f_ttl--;
    }
    if (st->skill_i_ttl > 0) {
        out |= (uint8_t)BTN_SKILL_I;
        st->skill_i_ttl--;
    }
    return out;
}
