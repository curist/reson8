/* SPDX-License-Identifier: MPL-2.0 */
/* The IMA ADPCM decoder (sample.c): the hybrid's recorded attack stream, which dsp/hybrid.c plays through a voice's
 * cache (hyb_render_at takes an smp_cache_t *). A set's attack is one smp_t - mono IMA ADPCM, the low nibble first, 4
 * bits a sample - with a checkpoint every SMP_BLK samples: the decoder's state before that sample, so a voice can start
 * or jump at any block. Its record's zones address their attacks into that one stream (hyb_parse); nothing here knows
 * what a sample is for. The format, and the tool that writes felt's attack (tools/gen_hybrid.py): tools/sampleio.py.
 *
 * Every SMP_BLK samples a checkpoint holds the decoder's state, so a voice reads any stream through a small cache
 * (smp_cache_t, 80 bytes: a window of SMP_WIN + 1 decoded samples and the decoder's state after it). Forward, the next
 * window carries on from that state (32 IMA steps per 32 samples); backward or after a jump (a strike's start, a
 * damper's seek) it starts again from the window's checkpoint.
 *
 * Threads: smp_one runs in the audio interrupt, a voice's cache per voice (synth.c's smp_vc; the second core's too). */
#pragma once
#include <stdint.h>

#ifndef SMP_BLK
#define SMP_BLK 128                       /* samples per checkpoint (a power of two) */
#endif
#define SMP_WIN 32                        /* samples a cache window holds (and the next one's first) */

typedef struct {
    const uint8_t *adp;                   /* IMA ADPCM, the low nibble first */
    const uint8_t *adp2;                  /* where it goes on in a second window (a hybrid's attack is one: 0) */
    const uint32_t *ck;                   /* a checkpoint a block: (predictor & 0xFFFF) | index << 16 */
    uint32_t n;                           /* samples */
    uint32_t split;                       /* where adp2 takes over (even; n: never) */
} smp_t;

typedef struct {
    int32_t w;                            /* the window's first sample (a multiple of SMP_WIN), -1 none */
    const smp_t *s;                       /* of this stream */
    int16_t pred;                         /* the decoder after the window's last sample (b[SMP_WIN]) */
    uint8_t idx, rsv;
    int16_t b[SMP_WIN + 1];               /* its samples and the next window's first */
} smp_cache_t;

void smp_fill(smp_cache_t *c, const smp_t *s, int32_t w);     /* decode the window from sample w (a multiple of
                                                                 * SMP_WIN) into the cache */
static inline void smp_cache_reset(smp_cache_t *c) { c->w = -1; c->s = 0; }
/* sample i (0 outside the stream), as a float -1..1 */
static inline float smp_one(smp_cache_t *c, const smp_t *s, int32_t i)
{
    if (i < 0 || (uint32_t)i >= s->n)
        return 0.0f;
    if (i - c->w >= SMP_WIN || i < c->w || c->s != s)
        smp_fill(c, s, i & ~(SMP_WIN - 1));
    return (float)c->b[i - c->w] * (1.0f / 32768.0f);
}
