/* SPDX-License-Identifier: MPL-2.0 */
/* The IMA ADPCM decoder (sample.h): the hybrid's attack stream, a window at a time into a voice's cache (dsp/hybrid.c
 * reads a set's recorded attack through smp_one; nothing else in the app decodes a sample). The decoder is the standard
 * IMA one (IMA Digital Audio Focus and Technical Working Groups, "Recommended Practices for Enhancing Digital Audio
 * Compatibility in Multimedia Systems", 1992), run a block at a time from the block's checkpoint. */
#include "sample.h"

static const int16_t IMA_STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385,
    24623, 27086, 29794, 32767};
static const int8_t IMA_IDX[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

/* n IMA steps from the state (*pred, *idx) at sample i; the samples into out (0: only the state moves) */
static void ima_run(const uint8_t *a, uint32_t i, uint32_t n, int32_t *ppred, int32_t *pidx, int16_t *out)
{
    int32_t pred = *ppred, idx = *pidx;
    uint32_t k;
    for (k = 0; k < n; k++, i++) {
        uint32_t code = (uint32_t)(a[i >> 1] >> ((i & 1u) * 4u)) & 15u;
        int32_t step = IMA_STEP[idx], vd = step >> 3;
        if (code & 4u)
            vd += step;
        if (code & 2u)
            vd += step >> 1;
        if (code & 1u)
            vd += step >> 2;
        pred = code & 8u ? pred - vd : pred + vd;
        pred = pred > 32767 ? 32767 : pred < -32768 ? -32768 : pred;
        idx += IMA_IDX[code & 7u];
        idx = idx < 0 ? 0 : idx > 88 ? 88 : idx;
        if (out)
            out[k] = (int16_t)pred;
    }
    *ppred = pred;
    *pidx = idx;
}

/* as ima_run over the stream's ADPCM, which may go on in a second window from sample s->split (even) */
static void ima_span(const smp_t *s, uint32_t i, uint32_t n, int32_t *ppred, int32_t *pidx, int16_t *out)
{
    uint32_t k;
    if (i + n <= s->split) {
        ima_run(s->adp, i, n, ppred, pidx, out);
        return;
    }
    if (i >= s->split) {
        ima_run(s->adp2, i - s->split, n, ppred, pidx, out);
        return;
    }
    k = s->split - i;                                /* across the windows' seam */
    ima_run(s->adp, i, k, ppred, pidx, out);
    ima_run(s->adp2, 0, n - k, ppred, pidx, out ? out + k : 0);
}

void smp_fill(smp_cache_t *c, const smp_t *s, int32_t w)
{
    uint32_t n = s->n > (uint32_t)w ? s->n - (uint32_t)w : 0u, k;
    int32_t pred, idx;
    if (n > SMP_WIN + 1u)
        n = SMP_WIN + 1u;
    if (c->s == s && w == c->w + SMP_WIN && n) {     /* the next window: on from where the last one stopped (its
                                                       * last sample is this one's first) */
        pred = c->pred;
        idx = c->idx;
        c->b[0] = c->b[SMP_WIN];
        ima_span(s, (uint32_t)w + 1u, n - 1u, &pred, &idx, c->b + 1);
    } else {                                         /* from the checkpoint before it */
        uint32_t ck = s->ck[(uint32_t)w / SMP_BLK], skip = (uint32_t)w % SMP_BLK;
        pred = (int16_t)(ck & 0xFFFFu);
        idx = (int32_t)(ck >> 16);
        if (idx > 88)
            idx = 88;
        if (skip)
            ima_span(s, (uint32_t)w - skip, skip, &pred, &idx, 0);
        ima_span(s, (uint32_t)w, n, &pred, &idx, c->b);
    }
    for (k = n; k < SMP_WIN + 1u; k++)
        c->b[k] = 0;
    c->w = w;
    c->s = s;
    c->pred = (int16_t)pred;
    c->idx = (uint8_t)idx;
}
