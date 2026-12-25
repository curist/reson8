/* SPDX-License-Identifier: MPL-2.0 */
/* 16-bit stereo frames copied and cleared as words, two a turn (a frame of int16_t pairs one sample a turn cost some
 * 1,300 turns a block in the rate converter's queue and the handoff's carry). Every buffer 4-aligned. */
#pragma once
#include <stdint.h>
typedef uint32_t __attribute__((may_alias)) bt_frame_t;

static inline void bt_frames_copy(int16_t *to, const int16_t *from, uint32_t n)   /* (front to back: to may lie before
                                                                                   * from in the same buffer) */
{
    bt_frame_t *d = (bt_frame_t *)(void *)to;
    const bt_frame_t *s = (const bt_frame_t *)(const void *)from;
    for (; n >= 2u; n -= 2u, d += 2, s += 2) {
        const uint32_t a = s[0], b = s[1];
        d[0] = a, d[1] = b;
    }
    if (n)
        d[0] = s[0];
}
static inline void bt_frames_zero(int16_t *to, uint32_t n)
{
    bt_frame_t *d = (bt_frame_t *)(void *)to;
    for (; n; n--)
        *d++ = 0;
}
