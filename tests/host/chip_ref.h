/* SPDX-License-Identifier: MPL-2.0 */
/* The chip section as the reference writes it (Felucca-Engines src/eng_lofi.c, app/dsp/lofi.h's header): a sample at a
 * time, in float. app/dsp/lofi.h goes a stage at a time in whole numbers; chip_test.c pins each behaviour here and
 * holds lofi.h's run to this one's bits. */
#pragma once
#include "lofi.h"

#define CHIP_FS16    3.0517578125e-5f       /* 1 / 32768 */

/* floor(x) as an int, exact for both signs: a cast truncates toward zero where their shift floors */
static inline int32_t chip_floor(float x)
{
    const int32_t k = (int32_t)x;
    return x < 0.0f && (float)k != x ? k - 1 : k;
}

/* their wave RAM table for a table index (X2, 0..15), once a chunk (chip_mean) or once a reload (chip_wave) */
static inline const uint8_t *chip_wram(uint32_t table) { return CHIP_WRAM[table & 15u]; }
/* one nibble as the section reads it: their (2 v - 15) Q4. Their other read, the top bit at 1 bit, went with that
 * depth (no 1-bit case here), so this takes no `qmode` and a table's mean below is one value, not one a depth */
static inline float chip_wram_level(uint32_t v)
{
    return (float)((int32_t)v * 2 - 15) * CHIP_WRAM_Q4;
}

/* the wave RAM's mean at chunk time: the 32 nibbles' mean (their wdc), one mean per table - the depth that read the
 * top bits went with the 1-bit case (see CQ_*). A run hoists it and passes it to every read, which is what keeps a
 * lopsided table free of DC. */
static inline float chip_mean(int table)
{
    const uint8_t *t = chip_wram((uint32_t)table);
    float sum = 0.0f;
    int i;
    for (i = 0; i < 16; i++)
        sum += chip_wram_level(t[i] >> 4) + chip_wram_level(t[i] & 15u);
    return sum * 0.03125f;
}

/* the coarse crush past its floor: three bits, 1/8 of full scale, and it comes after whatever the wave branch gave -
 * so it bites the waves the quantiser does not (their s >> 12 << 12, eng_lofi.c:195-196) */
static inline float chip_crush(float s, int crush)
{
    return crush > 64 ? (float)chip_floor(s * 8.0f) * 0.125f : s;
}

/* quantise, then crush: both theirs, both on the held sample (so this is called at a reload only). Three depths, one
 * grid each - 4 bits, 8 bits and 4b/2 - as their other depth (1 bit) is not offered here (CQ_*). A wave that is
 * already on a grid - the wave RAM, STEP's triangle - takes chip_crush alone. */
static inline float chip_step(chip_t *c, float s, int qmode, int crush)
{
    float inv = 8.0f, st = 0.125f;                      /* 4 bits, theirs by default and at CQ_4B2 */
    if (qmode == CQ_8BIT) {
        inv = 128.0f;
        st = 0.0078125f;
    }
    s = chip_crush((float)chip_floor(s * inv + 0.5f) * st, crush);
    c->held = s;
    return s;
}

/* the wave at a reload. PLS takes its duty's mean off analytically (our pulse.h's form), so it swings 2(1 - w) and
 * -2w; TRI, SAW and NOIS are mean-free; WRAM's value is the nibble minus the mean the caller passed. `duthi` is the
 * pulse's duty as a phase threshold (0x20000000 * (1 + duty)); `table` is the wave RAM's table (X2). `chip` is E1:
 * at CF_STEP the triangle is their staircase, 32 steps of 4 bits - its nibble v is 15 down to 0 and back, read as
 * (2 v - 15) Q4, so it swings +-15 Q4 about zero with no DC; which is why `chip` is here at all (eng_lofi.c:163-167).
 *
 * The noise steps here, on a reload only, and only when the phase wraps inside the hold - their condition
 * (eng_lofi.c:174-179) with its other half, the 1-bit depth's own every-reload rate, gone with that depth (CQ_*). That
 * is why its rate follows the hold and not the sample clock. */
static inline float chip_wave(chip_t *c, int chip, int wave, uint32_t ph, uint32_t inc, uint32_t hold,
                              uint32_t duthi, uint32_t table, float rammean)
{
    switch (wave) {
    case CW_TRI: {
        if (chip == CF_STEP) {                          /* (their staircase: on the Q4 grid, never re-quantised) */
            const uint32_t k = ph >> 27, v = k < 16u ? 15u - k : k - 16u;
            return (float)((int32_t)v * 2 - 15) * CHIP_WRAM_Q4;     /* (2 v - 15) Q4, eng_lofi.c:163-167 */
        } else {
            const float s = (float)(ph >> 15);          /* their 0..131071 and its 65536 / 98303 corners */
            return (s < 65536.0f ? s - 32768.0f : 98303.0f - s) * CHIP_FS16;
        }
    }
    case CW_SAW:
        return ((float)(ph >> 16) - 32768.0f) * CHIP_FS16;
    case CW_NOIS: {
        uint32_t l = c->lfsr;
        if (ph + inc * hold < ph) {                      /* a wrap inside the hold: one step (their other
                                                          * trigger, 1 bit's every-reload rate, went with the
                                                          * depth) */
            l = (l >> 1) | (((l ^ (l >> 1)) & 1u) << 14);
            c->lfsr = l;
        }
        return (l & 1u) ? 1.0f : -1.0f;
    }
    case CW_WRAM: {
        const uint8_t *t = chip_wram(table);
        const uint32_t k = ph >> 27;                    /* 32 nibbles a cycle, step-wise, no interpolation */
        const uint32_t b = (k & 1u) ? (t[k >> 1] & 15u) : (uint32_t)(t[k >> 1] >> 4);
        return chip_wram_level(b) - rammean;
    }
    default: {                                          /* CW_PLS: the duty in 2^32 turns, hi = its threshold */
        const float w = (float)duthi * (1.0f / 4294967296.0f);
        return (ph < duthi ? 1.0f : -1.0f) - (2.0f * w - 1.0f);
    }
    }
}

/* their staircase's frame loop, one sample, the state apart (their lofi_amp, eng_lofi.c:100-116): the phase advances
 * LOFI_FRAME_INC a sample, and at a frame the divider counts down and, at 0, reloads its period and takes one step off
 * the volume - a looping one starts again at 15 after 0. The divider is seeded with the period at a note, and by the
 * first chunk that brings the panel's step - a note can land before the voice's first chunk - so d0 steps on the first
 * frame and d7 on the eighth, whichever came first. const never steps, and its clock does not run. The fields are
 * pointers because a run hoists them into locals: out[] may alias the block. */
static inline void lofi_step_at(uint32_t *frq, uint8_t *div, uint8_t *vol, uint8_t step, uint8_t *fired)
{
    const uint32_t f = *frq + LOFI_FRAME_INC;
    const int frame = f < *frq;                         /* the clock's phase wrapped: this sample is a frame */
    if (step == 0u)                                     /* const: their `if (!b) return` */
        return;
    *frq = f;
    if (!frame)
        return;
    if (*div) {
        (*div)--;
        return;
    }
    *div = (uint8_t)(lofi_step_period(step) & 15);
    *fired = 1u;                                        /* (the divider is this loop's now, not a chunk's) */
    if (*vol)
        (*vol)--;
    else if (step > 16)                                 /* a looping one starts again at 15 */
        *vol = 15;
}
static inline void lofi_step_frame(lofi_t *z)            /* (chip_test's call: the same clock, on the block's fields) */
{
    lofi_step_at(&z->frq, &z->div, &z->vol, z->step, &z->step_fired);
}

/* one wave's loop: the wave is read and the section stepped on the reloads only, and TONE runs every sample. W is a
 * constant, so chip_wave's switch is gone by the time the loop runs; the held sample, the counter, the pole, the phase
 * and STEP's staircase live in locals and are written back at the end, since out[] may alias the state block. STEP is
 * the call that holds the read: chip_step for the waves they quantise, chip_crush for the two already on a grid.
 *
 * STAIR is the mode as a constant, not a test: one loop a wave, as theirs has. At STEP the frame clock runs a sample
 * beside TONE, and the volume multiplies the TONE-filtered sample (spec §6, their voice_amp after the one-pole): the
 * staircase shapes the voice, not the filter. A one-shot (d0..d15) whose vol reaches 0 stops the loop there - that
 * sample is silent, and the run returns the samples it sounded - while a looping one goes back to 15 and never ends the
 * voice. Off STEP the loop is the same code every other chip had: no branch a sample, the output as it was. */
#define LOFI_READ(W) chip_wave(c, chip, W, ph, inc, h, duthi, table, rammean)
#define LOFI_LOOP(STEP, STAIR)                                                                                 \
    for (j = 0; j < m; j++) {                                                                                   \
        if (cnt == 0u) {                                                                                        \
            cnt = h;                                                                                            \
            held = (STEP);                                                                                      \
        }                                                                                                       \
        cnt--;                                                                                                  \
        lp += (held - lp) * k;                                                                                  \
        if (STAIR) {                                                                                            \
            lofi_step_at(&frq, &div, &vol, step, &fired);                                                       \
            if (vol == 0u && step <= 16u)                                                                       \
                break;                         /* (a one-shot's staircase reached 0: the voice ends here) */    \
            out[j] = lp * ((float)vol * (1.0f / 15.0f));                                                        \
        } else {                                                                                                \
            out[j] = lp;                                                                                        \
        }                                                                                                       \
        ph += inc;                                                                                              \
    }

/* m samples of the engine's sound, out[], and how many of them it sounded: m, or where a one-shot staircase reached
 * vol 0 (the voice path zeroes the rest and ends the voice there, spec §7). The wave RAM and STEP's triangle take
 * chip_crush alone: they are already on a grid, and re-quantising them would be a different, coarser wave (their
 * q = 0). Every wave takes STEP's volume, as theirs does; a depth's loop never reads the staircase. */
static inline int ref_run(lofi_t *z, float *out, int m)
{
    chip_t *c = &z->ch;
    const int chip = z->chip, qmode = z->qmode, crush = z->crush;
    const uint8_t step = z->step;
    const uint32_t inc = z->inc, duthi = z->duthi, table = z->table, h = lofi_hold(qmode, crush);
    const float rammean = z->wave == CW_WRAM ? chip_mean(z->table) : 0.0f, k = z->k;
    float held = c->held, lp = z->lp;
    uint32_t cnt = c->cnt, ph = z->ph, frq = z->frq;
    uint8_t div = z->div, vol = z->vol, fired = z->step_fired;
    int j;
    switch (z->wave) {
    case CW_TRI:
        if (chip == CF_STEP)
            LOFI_LOOP(chip_crush(LOFI_READ(CW_TRI), crush), 1)
        else
            LOFI_LOOP(chip_step(c, LOFI_READ(CW_TRI), qmode, crush), 0)
        break;
    case CW_SAW:
        if (chip == CF_STEP)
            LOFI_LOOP(chip_step(c, LOFI_READ(CW_SAW), qmode, crush), 1)
        else
            LOFI_LOOP(chip_step(c, LOFI_READ(CW_SAW), qmode, crush), 0)
        break;
    case CW_NOIS:
        if (chip == CF_STEP)
            LOFI_LOOP(chip_step(c, LOFI_READ(CW_NOIS), qmode, crush), 1)
        else
            LOFI_LOOP(chip_step(c, LOFI_READ(CW_NOIS), qmode, crush), 0)
        break;
    case CW_WRAM:
        if (chip == CF_STEP)
            LOFI_LOOP(chip_crush(LOFI_READ(CW_WRAM), crush), 1)
        else
            LOFI_LOOP(chip_crush(LOFI_READ(CW_WRAM), crush), 0)
        break;
    default:
        if (chip == CF_STEP)
            LOFI_LOOP(chip_step(c, LOFI_READ(CW_PLS), qmode, crush), 1)
        else
            LOFI_LOOP(chip_step(c, LOFI_READ(CW_PLS), qmode, crush), 0)
        break;
    }
    c->held = held;
    c->cnt = cnt;
    z->lp = lp;
    z->ph = ph;
    z->frq = frq;
    z->div = div;
    z->vol = vol;
    z->step_fired = fired;
    return j;
}

#undef LOFI_LOOP
#undef LOFI_READ
