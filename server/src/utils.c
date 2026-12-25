#include "utils.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <openssl/rand.h>

uint64_t util_now_ms(void) {
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

uint64_t util_now_us(void) {
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
}

static int read_urandom(void *buf, size_t len) {
    int fd;
    size_t got = 0;
    uint8_t *p = (uint8_t *)buf;

    fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0) {
        return -1;
    }
    while (got < len) {
        ssize_t n = read(fd, p + got, len - got);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            close(fd);
            return -1;
        }
        if (n == 0) {
            close(fd);
            return -1;
        }
        got += (size_t)n;
    }
    close(fd);
    return 0;
}

uint32_t util_gen_session_token(void) {
    uint32_t token = 0;
    int attempt;

    for (attempt = 0; attempt < 8 && token == 0; attempt++) {
        if (RAND_bytes((unsigned char *)&token, (int)sizeof(token)) != 1) {
            token = 0;
            if (read_urandom(&token, sizeof(token)) != 0) {
                /* Fallback cuoi cung dua tren dong ho monotonic + PID */
                uint64_t t = util_now_ms();
                token = (uint32_t)(t ^ (t >> 32) ^ ((uint32_t)getpid() * 2654435761u));
            }
        }
    }
    if (token == 0) {
        token = 1u;
    }
    return token;
}

int util_seq_is_newer(uint16_t seq, uint16_t last_seq) {
    return ((int16_t)(seq - last_seq) > 0) ? 1 : 0;
}

void util_put64_be(uint8_t *buf, uint64_t val) {
    buf[0] = (uint8_t)((val >> 56) & 0xFFu);
    buf[1] = (uint8_t)((val >> 48) & 0xFFu);
    buf[2] = (uint8_t)((val >> 40) & 0xFFu);
    buf[3] = (uint8_t)((val >> 32) & 0xFFu);
    buf[4] = (uint8_t)((val >> 24) & 0xFFu);
    buf[5] = (uint8_t)((val >> 16) & 0xFFu);
    buf[6] = (uint8_t)((val >> 8) & 0xFFu);
    buf[7] = (uint8_t)(val & 0xFFu);
}

uint64_t util_get64_be(const uint8_t *buf) {
    return ((uint64_t)buf[0] << 56) |
           ((uint64_t)buf[1] << 48) |
           ((uint64_t)buf[2] << 40) |
           ((uint64_t)buf[3] << 32) |
           ((uint64_t)buf[4] << 24) |
           ((uint64_t)buf[5] << 16) |
           ((uint64_t)buf[6] << 8)  |
           ((uint64_t)buf[7]);
}

void util_copy_str(char *dst, size_t dst_size, const char *src) {
    size_t len;

    if (dst == NULL || dst_size == 0) {
        return;
    }
    memset(dst, 0, dst_size);
    if (src == NULL) {
        return;
    }
    len = strnlen(src, dst_size - 1);
    memcpy(dst, src, len);
}

void util_sticky_init(sticky_input_t *st) {
    if (st == NULL) {
        return;
    }
    st->attack_ttl = 0;
    st->skill_f_ttl = 0;
    st->skill_i_ttl = 0;
}

void util_sticky_push(sticky_input_t *st, uint8_t pressed_buttons) {
    if (st == NULL) {
        return;
    }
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

    if (st == NULL) {
        return out;
    }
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
