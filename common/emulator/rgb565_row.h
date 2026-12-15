/* RGB565 row operations shared by emulator video renderers. MPL-2.0. */
#pragma once
#include <stdint.h>
#include <string.h>

typedef uint32_t emu_video_word_t __attribute__((__may_alias__));

static inline int emu_rgb565_row_equal(const uint16_t *a, const uint16_t *b, unsigned pixels) {
    if (((uintptr_t)a | (uintptr_t)b) & 3u)
        return !memcmp(a, b, pixels * sizeof(*a));
    const emu_video_word_t *x = (const emu_video_word_t *)a;
    const emu_video_word_t *y = (const emu_video_word_t *)b;
    while (pixels >= 8) {
        if ((x[0] ^ y[0]) | (x[1] ^ y[1]) | (x[2] ^ y[2]) | (x[3] ^ y[3]))
            return 0;
        x += 4;
        y += 4;
        pixels -= 8;
    }
    while (pixels >= 2) {
        if (*x++ != *y++)
            return 0;
        pixels -= 2;
    }
    return !pixels || *(const uint16_t *)x == *(const uint16_t *)y;
}

static inline void emu_rgb565_scale_map_row(uint16_t *dst, const uint16_t *src,
                                            const uint16_t *map, unsigned pixels) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    /* Peel one pixel for odd X, then issue one aligned 32-bit store per
     * pair. The map retains the original nearest-neighbour rounding. */
    if (pixels && ((uintptr_t)dst & 2u)) {
        *dst++ = src[*map++];
        --pixels;
    }
    emu_video_word_t *words = (emu_video_word_t *)dst;
    const unsigned pairs = pixels / 2;
    for (unsigned i = 0; i < pairs; ++i) {
        const uint32_t a = src[map[2 * i]];
        const uint32_t b = src[map[2 * i + 1]];
        words[i] = a | (b << 16);
    }
    if (pixels & 1u)
        dst[pixels - 1] = src[map[pixels - 1]];
#else
    for (unsigned i = 0; i < pixels; ++i)
        dst[i] = src[map[i]];
#endif
}
