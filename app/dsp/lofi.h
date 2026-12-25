/* SPDX-License-Identifier: MPL-2.0 */
/* lofi, engine 5: Felucca-Engines' LOFI signal path in float - the chip section the chip-section spike measured
 * (record 41, docs/reson8/41-chip-section-spike-2026-11-21.md) promoted to the engine, with their STEP's maths beside
 * it (spec docs/superpowers/specs/2026-11-21-lofi-engine-landing-design.md §3-§6). Header-only, no libm and no FMA in
 * anything a run loop calls.
 *
 * The reference is Felucca-Engines d026007 (MIT, Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton
 * Instruments), src/eng_lofi.c: read for its maths, not copied - this file is written fresh in float from them - and
 * the one data table transcribed from it is the wave RAM below, which carries their licence line with it.
 *
 * The kernel, in their arithmetic:
 *   quantiser  s -> k * step, k = floor(s / step + 0.5), step 1/8 (4 bits) or 1/128 (8 bits). Rounded,
 *              not floored: that is what keeps a narrow pulse free of DC. Their shift adds half a step and then
 *              floors, which is round-half-up - toward +inf on both signs, so -0.5 of a step goes to 0, not to -1.
 *              Here it is a shift of a whole number (`lofi_grid`), exact for both signs.
 *              The wave RAM and STEP's triangle are already on a grid of their own, so they are never re-quantised:
 *              theirs sets q = 0 for the two (eng_lofi.c:166, 186).
 *   hold       a sample is read once every `lofi_hold()` samples and held in between: 1 + crush/8, and one more in
 *              CQ_4B2 (their CHIP 1: 4 bits at half rate). This, not the bit depth, is the aliasing that reads as
 *              "chip".
 *   crush      past crush 64 the held sample is floored to three bits, 1/8 of full scale (their s >> 12 << 12). It
 *              floors, and it comes after whatever the wave branch gave - so it bites the waves the quantiser does
 *              not (the wave RAM).
 * One of their behaviours is kept and is not a bug to fix:
 *   - the wave RAM is scaled by their Q4 = 2184 = 32760 / 15, so a table peaks 8 units under full scale rather than
 *     at +-1; its mean is the 32 nibbles' (CHIP_WRAM_SUM), one mean a table however it is read.
 *
 * Their CHIP 3 (1 bit) is not taken: the reference has that depth and this engine deliberately does not offer it (the
 * owner's ear kept nothing from it; record 42's addendum, the chip-section spike's design §3 for its behaviour), so
 * no panel value, no preset and no stored byte reaches it. Its mid-tread DC, its two-step full scale and its own
 * wave-RAM mean went with it, and nothing in this file reads a depth but 4 bits, 8 bits and 4b/2.
 *
 * TONE is theirs after the section (eng_lofi.c:130, 153-156, 200): lpk = 3000 + tone*256, clamped to 32767, and
 * `lp += (held - lp) * lpk/32768` a sample. At 44.1 kHz - where their fe_pole is their identity macro - that
 * coefficient is exact in float, and 127 is transparent where 0 is a ~1 kHz one-pole. It runs on the held sample,
 * every sample, and STEP's volume multiplies its output, as theirs does (voice_amp after the one-pole).
 *
 * STEP is a mode, not a fifth depth, and it changes four things in the kernel (their lofi_amp and lofi_render,
 * eng_lofi.c:83-127): a 240 Hz frame clock (`lofi_frame`) steps a 4-bit volume 15..0 on a divider that the step
 * knob sets (`lofi_step_period`: d0..d15 one-shot, l1..l15 looping, const never stepping), the triangle becomes a
 * 32-step 4-bit staircase (never re-quantised), and the pulse's four duties become 12.5/25/50/75 % (`lofi_duty`).
 * The crush is off: their CRSH is the envelope's divider there. The volume multiplies the tone-filtered sample here
 * (`lofi_run`, as their voice_amp after the one-pole), and a one-shot that reaches 0 ends the run: the voice
 * path zeroes the rest and ends the voice on that sample (`synth.c`'s lf_run, the hybrid's hy_end contract), the ADSR
 * being a gate there rather than a shape (spec §6-§7, the `amp_gate` byte).
 *
 * Not taken, because ours already covers each: their vibrato (our LFO), their chip arpeggio (the player), their
 * sweep (an LFO with a fade, or nothing), their FX sends (our FX), and their m->cutoff on the TONE byte (our LFO on
 * that knob).
 *
 * A run (lofi_run) goes a stage at a time. A wave read every sample goes through TONE in the same loop (`lofi_each`); a
 * longer hold's reads are a stage (`lofi_reads`, one for each reload, a whole hold of phase apart) and TONE over the
 * held samples the next. STEP's volume is a stage of its own, over the stretch between two of its frames. The wave is
 * read on the reloads only, as theirs. `cnt` is 0 at a note, so the first sample reloads. The noise steps on a reload
 * only, and only when the phase wraps inside the hold: their condition (eng_lofi.c:174-179), which is why its rate
 * follows the hold and not the sample clock.
 *
 * The section is whole numbers: a wave's value is an integer N of 1/32768 (or of a 16th of the wave RAM's step), so
 * quantise and crush are one add and one shift, and a read is k = (N + round) >> shift, times the step k counts
 * (`lofi_grid`). What the shift and the step are is the chunk's (`lofi_chunk`). tests/host/chip_ref.h has the section
 * as the reference writes it, a sample at a time in float; tests/host/chip_test.c holds this file to its bits. */
#pragma once
#include <stdint.h>
#include "pulse.h"                     /* (the phase is the pulse's 2^32 turn, and pulse_inc_of is its 0.45 cap) */

enum { CW_PLS, CW_TRI, CW_SAW, CW_NOIS, CW_WRAM };
enum { CQ_4BIT, CQ_4B2, CQ_8BIT };                      /* depths; STEP is a mode, not a depth. The reference has
                                                       * one more, their CHIP 3 (1 bit, their quarter-scale DC kept
                                                       * in it), and this engine deliberately does not offer it: the
                                                       * ear kept nothing from it (record 42's addendum; its
                                                       * behaviour is on the record in the spike's design §3), so no
                                                       * panel value, no preset and no stored byte reaches it - and
                                                       * the quantiser, the wave RAM's read and the noise's rate have
                                                       * no 1-bit case */
enum { CF_4BIT, CF_4B2, CF_8BIT, CF_STEP };             /* E1's four: the depths' three, and their STEP */

typedef struct {
    float held;             /* the sample the output holds */
    uint32_t cnt;           /* samples left in the hold; 0 means a reload is due */
    uint32_t lfsr;          /* the noise source: 0x7FFF at a note, 0 the rest state (and a zero LFSR stays zero) */
} chip_t;

/* their one 4-bit step, Q4 = 2184 of their 32768, exact in float; and full scale as a float step */
#define CHIP_WRAM_Q4 0.066650390625f        /* 2184 / 32768 */

/* the wave RAM: their WRAM, transcribed - 16 tables x 32 samples x 4 bits, two samples a byte (high nibble first);
 * their own shapes, from simple formulas (squares, sine, triangle, saws, harmonic sums, one formant peak for the
 * vowels). DC is taken out per table, by CHIP_WRAM_SUM.
 *   MIT, Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments, from Felucca-Engines src/eng_lofi.c
 *   (d0260074ce100a47675814b7f38d61f11176c926). The licence's text: LICENSING.md. */
static const uint8_t CHIP_WRAM[16][16] = {
    {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   /* SQ50 */
    {0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   /* SQ25 */
    {0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   /* SQ12 */
    {0x89, 0xAC, 0xDE, 0xEF, 0xFF, 0xEE, 0xDC, 0xA9, 0x86, 0x53, 0x21, 0x10, 0x00, 0x11, 0x23, 0x56},   /* SINE */
    {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF, 0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10},   /* TRI */
    {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF},   /* SAW */
    {0x01, 0x12, 0x33, 0x45, 0x56, 0x77, 0x89, 0x9A, 0x56, 0x67, 0x88, 0x9A, 0xAB, 0xCC, 0xDE, 0xEF},   /* SAW2: + its octave */
    {0xEE, 0xEF, 0xFF, 0xFF, 0xFF, 0xEE, 0xED, 0xDC, 0x11, 0x10, 0x00, 0x00, 0x00, 0x11, 0x12, 0x23},   /* BAS1: sloped square */
    {0xCE, 0xFF, 0xED, 0xBA, 0x9A, 0xBD, 0xEF, 0xFE, 0xC9, 0x64, 0x21, 0x00, 0x00, 0x01, 0x24, 0x69},   /* BAS2: 1 + 2 + 3 */
    {0x8B, 0xEF, 0xED, 0xBA, 0x9A, 0xAA, 0x98, 0x77, 0x88, 0x87, 0x65, 0x55, 0x65, 0x42, 0x10, 0x14},   /* ORGN: 1..4 */
    {0x8D, 0xFE, 0xDD, 0xDD, 0xCD, 0xDD, 0xDE, 0xFD, 0x82, 0x01, 0x22, 0x22, 0x32, 0x22, 0x21, 0x02},   /* HOLW: odd */
    {0x8F, 0xFC, 0xA7, 0x67, 0x89, 0x88, 0x88, 0x87, 0x88, 0x77, 0x77, 0x76, 0x78, 0x98, 0x53, 0x00},   /* VOXA: "ah" */
    {0x8F, 0xEE, 0xFD, 0xDB, 0x98, 0x66, 0x66, 0x77, 0x88, 0x89, 0x99, 0x97, 0x64, 0x22, 0x01, 0x10},   /* VOXO: "oh" */
    {0x7F, 0x96, 0xCF, 0xBB, 0xCC, 0xBB, 0xAA, 0x98, 0x77, 0x65, 0x54, 0x43, 0x34, 0x40, 0x39, 0x60},   /* VOXE: "ee" */
    {0xF3, 0x00, 0x12, 0x22, 0x11, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22},   /* BUZZ: spike + ring */
    {0xFF, 0xFF, 0xFF, 0xFF, 0xAA, 0xAA, 0xAA, 0xAA, 0x55, 0x55, 0x55, 0x55, 0x00, 0x00, 0x00, 0x00},   /* STAIR: 4 levels */
};

/* a table's 32 nibbles added up: its mean, 32 times over (their wdc) */
static const uint16_t CHIP_WRAM_SUM[16] = {240, 120, 60, 241, 240, 240, 240, 240, 261, 241, 241, 241, 241, 239, 71, 240};

/* the hold's period in samples: 1 + crush/8, and one more at CQ_4B2 (crush is the X1 byte, 0..127) - the
 * reference's own period (eng_lofi.c:127), which the spike's rungs ask for as their full rate. */
static inline uint32_t lofi_hold(int qmode, int crush)
{
    return 1u + ((uint32_t)crush >> 3) + (uint32_t)(qmode == CQ_4B2);
}

/* the section's rest state at a note: the first sample reloads, and the noise seeds (0 would stay 0) */
static inline void chip_note(chip_t *c)
{
    c->held = 0.0f;
    c->cnt = 0u;
    c->lfsr = 0x7FFFu;
}

/* E3's four positions as the pulse's phase threshold: their 0x20000000 * (1 + DUTY/32) - 12.5, 25, 37.5, 50 % - or,
 * at CF_STEP, their STEP_DUTY's 12.5, 25, 50, 75 % (eng_lofi.c:121-126). The index is the byte's, never a knob
 * float: a byte / 32 round-tripped through /127 turns their 50 % duty into 37.5 %. */
static inline uint32_t lofi_duty(int chip, int duty)
{
    static const uint8_t STEP_DUTY[4] = {1, 2, 4, 6};   /* eighths: 12.5 / 25 / 50 / 75 % */
    const uint32_t d = (uint32_t)(duty & 3);
    return 0x20000000u * (chip == CF_STEP ? STEP_DUTY[d] : 1u + d);
}

/* the step knob's divider period in frames, their step_period (eng_lofi.c:65): index 1..16 is d0..d15, a one-shot
 * decay stepping every 0..15 frames, and 17..31 is l1..l15, which loops. Index 0 is const and is never stepped. */
static inline int lofi_step_period(int step) { return step <= 16 ? step - 1 : step - 16; }

/* their TONE byte (E4, 0..127) as the one-pole's coefficient: lpk = 3000 + tone*256, clamped to 32767, and at
 * 44.1 kHz the coefficient is lpk / 32768 (eng_lofi.c:130, 153-156). 127 is transparent; 0 is a ~1 kHz one-pole. */
static inline float lofi_tone_k(int tone)
{
    const int lpk = 3000 + tone * 256;
    return (float)(lpk > 32767 ? 32767 : lpk) * (1.0f / 32768.0f);
}

/* the engine's state: the section, their TONE's one-pole, the phase, and STEP's staircase. A voice's block is zeroed
 * when the engine takes it over (`osc_sync`), and what a run reads is set by lofi_chunk or lofi_note - the phase
 * excepted, which is the run's own carried state. */
typedef struct {
    chip_t ch;              /* the section: the held sample, the hold's counter, the noise's state */
    float lp;               /* TONE's one-pole state (zeroed at a note) */
    uint32_t ph;            /* the phase, 2^32 a turn */
    uint32_t inc;           /* its step a sample (pulse_inc_of's 0.45 cap) */
    uint32_t frq;           /* STEP's frame clock: LOFI_FRAME_INC a sample, 240 frames a second */
    uint32_t duthi;         /* the duty's phase threshold, once a chunk (lofi_duty) */
    float k;                /* TONE's coefficient, once a chunk */
    int32_t round;          /* the section's grid, once a chunk (lofi_grid): what is added before the shift, */
    float grid;             /* and the step the shifted number counts */
    float hi, lo;           /* the pulse's two levels, once a chunk */
    uint8_t shift;
    uint8_t chip, wave, qmode, crush, table, step;      /* E1..E3 and X1..X3, and the depth they resolve to */
    uint8_t vol, div;       /* STEP's staircase: the volume 15..0, and its frame divider */
    uint8_t step_fired;     /* a step has fired since the note: from then on the divider is a frame's (below) */
} lofi_t;

/* their 240 Hz frame clock as a 2^32 phase (eng_lofi.c:62, FRAME_Q16): 240 frames a second, 183.75 samples a frame,
 * the ratio accumulated so no integer sample count is asserted. */
#define LOFI_FRAME_INC ((uint32_t)(((uint64_t)240u << 32) / 44100u))

/* their staircase at a frame (their lofi_amp, eng_lofi.c:100-116): the divider counts down and, at 0, reloads its period
 * and takes one step off the volume - a looping one starts again at 15 after 0. The divider is seeded with the period
 * at a note, and by the first chunk that brings the panel's step - a note can land before the voice's first chunk - so
 * d0 steps on the first frame and d7 on the eighth, whichever came first. const (0) has no frames: its clock does not
 * run. */
static inline void lofi_frame(lofi_t *z)
{
    if (z->div) {
        z->div--;
        return;
    }
    z->div = (uint8_t)(lofi_step_period(z->step) & 15);
    z->step_fired = 1u;                                 /* (the divider is a frame's now, not a chunk's) */
    if (z->vol)
        z->vol--;
    else if (z->step > 16u)                             /* a looping one starts again at 15 */
        z->vol = 15u;
}

/* a note: the section's counter reloads, the noise seeds, TONE's pole zeroes (their note-on, eng_lofi.c:67-80), and
 * STEP's staircase starts again at 15 with its divider seeded from the step the last chunk set - every note-on
 * restarts it, as theirs. The phase runs on through a note, as the pulse's does.
 *
 * A note and a chunk may be applied in either order: the voice path applies its pending note first
 * (`osc_sync` + the note), and a chunk that then brings a different step before any step has fired re-seeds the
 * divider itself. So the staircase starts on the panel's byte either way - a note off `const` followed by a d0
 * chunk still steps on the first frame, not after const's fifteen. */
static inline void lofi_note(lofi_t *z)
{
    chip_note(&z->ch);
    z->lp = 0.0f;
    z->frq = 0u;
    z->vol = 15u;
    z->div = (uint8_t)(lofi_step_period(z->step) & 15);
    z->step_fired = 0u;
}

/* one of the panel's values, held to its list's range: a project or a lock carrying a loose byte plays its nearest
 * value instead of indexing past a table */
static inline int lofi_clamp(int v, int hi) { return v < 0 ? 0 : v > hi ? hi : v; }

/* the section: N to the number of steps it holds, times the step. Every wave's N and the round are whole, and a step
 * is a power of two (the wave RAM's: 2184 of 2^20), so this is exact. It floors for both signs, as their shift does */
static inline float lofi_grid(int32_t n, int32_t round, uint32_t shift, float grid)
{
    return (float)((n + round) >> shift) * grid;
}
/* a wave RAM's N is 32 times its nibble less the table's sum, in 16ths of their Q4: their (2 v - 15) Q4 with the mean
 * off. Past crush 64 it is that times LOFI_WRAM_C, which a shift of 13 floors to eighths: 2184 / 2^19 * 8 = 273 / 2^13 */
#define LOFI_WRAM_C 273

/* the control rate, once a chunk: E1..E3 are the panel's positions and X1..X3 its bytes, read as the bytes they are
 * (`ex[]`), and E4 is the one continuous knob, read from `e[3]` after its glide and the LFO. The depth, the crush (off
 * in STEP: their CRSH is the envelope there), the duty's threshold, the section's grid, the pulse's levels and TONE's
 * coefficient are made here; hz is the note. The step knob is the one value a note also reads (to seed the divider): a
 * different step arriving before a step has fired seeds it here, so the staircase is right whether the note or the
 * chunk came first.
 *
 * The grid: 4 bits are eighths, 4,096 of N; 8 bits are 128ths, 256 of N; both rounded by half a step. The crush past 64
 * floors to eighths, which 4 bits are already on, and of 8 bits is the longer shift with the 8 bits' own round. The
 * wave RAM and STEP's triangle are on their own grid and never re-quantised (their q = 0). */
static inline void lofi_chunk(lofi_t *z, const float e[4], const float ex[8], float hz)
{
    const int chip = lofi_clamp((int)ex[0], CF_STEP);
    const int wave = lofi_clamp((int)ex[1], CW_WRAM);
    const int duty = lofi_clamp((int)ex[2], 3);
    const int crush = lofi_clamp((int)ex[4], 127);
    const int table = lofi_clamp((int)ex[5], 15);
    const int step = lofi_clamp((int)ex[6], 31);
    const int tone = lofi_clamp((int)(e[3] * 127.0f + 0.5f), 127);
    z->chip = (uint8_t)chip;
    z->wave = (uint8_t)wave;
    z->qmode = (uint8_t)(chip == CF_4B2 ? CQ_4B2 : chip == CF_8BIT ? CQ_8BIT : CQ_4BIT);
    z->crush = (uint8_t)(chip == CF_STEP ? 0 : crush);
    z->duthi = lofi_duty(chip, duty);
    z->table = (uint8_t)table;
    if ((uint8_t)step != z->step) {
        z->step = (uint8_t)step;
        if (!z->step_fired)             /* (the note seeded the old step's period - seed the new one) */
            z->div = (uint8_t)(lofi_step_period(step) & 15);
    }
    z->inc = pulse_inc_of(hz * (1.0f / 44100.0f));
    z->k = lofi_tone_k(tone);
    if (wave == CW_WRAM) {
        const int c = z->crush > 64;
        z->round = -(int32_t)CHIP_WRAM_SUM[table] * (c ? LOFI_WRAM_C : 1);
        z->shift = c ? 13u : 0u;
        z->grid = c ? 0.125f : CHIP_WRAM_Q4 * 0.0625f;
    } else {
        const int fine = z->qmode == CQ_8BIT, eighths = !fine || z->crush > 64;
        z->round = fine ? 128 : 2048;
        z->shift = eighths ? 12u : 8u;
        z->grid = eighths ? 0.125f : 0.0078125f;
    }
    if (wave == CW_PLS) {               /* +-1 less the duty's mean, 2 w - 1: 2 (1 - w) and -2 w, w in eighths */
        const int32_t w = (int32_t)(z->duthi >> 29);
        z->hi = lofi_grid((8 - w) << 13, z->round, z->shift, z->grid);
        z->lo = lofi_grid(-(w << 13), z->round, z->shift, z->grid);
    }
}

/* what a wave's reads take from the state, in locals: out[] may alias the block */
typedef struct {
    int32_t round, mul;
    uint32_t shift, duthi, lfsr, s;     /* s: the phase between two reads, a whole hold's */
    float grid, hi, lo;
    const uint8_t *t;
} lofi_src_t;
/* the loops: one for each wave, and STEP's triangle its own */
enum { LW_PLS = CW_PLS, LW_TRI = CW_TRI, LW_SAW = CW_SAW, LW_NOIS = CW_NOIS, LW_WRAM = CW_WRAM, LW_STEP };
#define LOFI_INLINE static inline __attribute__((always_inline))

LOFI_INLINE lofi_src_t lofi_src(const lofi_t *z, uint32_t s)
{
    lofi_src_t q;
    q.round = z->round;
    q.shift = z->shift;
    q.grid = z->grid;
    q.duthi = z->duthi;
    q.hi = z->hi;
    q.lo = z->lo;
    q.lfsr = z->ch.lfsr;
    q.t = CHIP_WRAM[z->table & 15u];
    q.mul = z->shift ? 2 * LOFI_WRAM_C : 2;
    q.s = s;
    return q;
}

/* one read of wave W at phase ph: the section's value. `every`: the hold is one sample, so the crush is off. PLS has two
 * levels, made in the chunk; the noise is +-1, which is on every grid */
LOFI_INLINE float lofi_read(lofi_src_t *q, const int W, uint32_t ph, const int every)
{
    switch (W) {
    case LW_TRI: {
        const uint32_t t = ph ^ (uint32_t)((int32_t)ph >> 31);          /* (the second half runs back) */
        return lofi_grid((int32_t)(t >> 15), q->round - 32768, q->shift, q->grid);
    }
    case LW_STEP: {                     /* (their staircase, eng_lofi.c:163-167: 15 down to 0 and back, (2 v - 15) Q4) */
        const uint32_t t = ph ^ (uint32_t)((int32_t)ph >> 31);
        return (float)(15 - (int32_t)(t >> 27) * 2) * CHIP_WRAM_Q4;
    }
    case LW_SAW:
        return lofi_grid((int32_t)(ph >> 16), q->round - 32768, q->shift, q->grid);
    case LW_NOIS: {
        uint32_t l = q->lfsr;
        if (ph + q->s < ph) {           /* a wrap inside the hold: one step */
            l = (l >> 1) | (((l ^ (l >> 1)) & 1u) << 14);
            q->lfsr = l;
        }
        return (l & 1u) ? 1.0f : -1.0f;
    }
    case LW_WRAM: {                     /* 32 nibbles a cycle, the high one first, step-wise, no interpolation */
        const int32_t v = (int32_t)((uint32_t)q->t[ph >> 28] << (ph >> 25 & 4u) & 0xF0u);       /* 16 times a nibble */
        return every ? (float)(v * 2 + q->round) * q->grid : lofi_grid(v * q->mul, q->round, q->shift, q->grid);
    }
    default:
        return ph < q->duthi ? q->hi : q->lo;
    }
}

/* n reads to r[], a hold apart */
LOFI_INLINE void lofi_reads_w(lofi_t *z, const int W, float *restrict r, int n, uint32_t ph, uint32_t s)
{
    lofi_src_t q = lofi_src(z, s);
    do {
        *r++ = lofi_read(&q, W, ph, 0);
        ph += s;
    } while (--n);
    if (W == LW_NOIS)
        z->ch.lfsr = q.lfsr;
}
/* a wave read every sample, TONE in the same loop, four samples a turn: n turns, n >= 1 */
LOFI_INLINE void lofi_each_w(lofi_t *z, const int W, float *restrict out, int n, uint32_t ph)
{
    lofi_src_t q = lofi_src(z, z->inc);
    const float k = z->k;
    float lp = z->lp, a;
    do {
        a = lofi_read(&q, W, ph, 1);
        ph += q.s;
        lp += (a - lp) * k;
        out[0] = lp;
        a = lofi_read(&q, W, ph, 1);
        ph += q.s;
        lp += (a - lp) * k;
        out[1] = lp;
        a = lofi_read(&q, W, ph, 1);
        ph += q.s;
        lp += (a - lp) * k;
        out[2] = lp;
        a = lofi_read(&q, W, ph, 1);
        ph += q.s;
        lp += (a - lp) * k;
        out[3] = lp;
        out += 4;
    } while (--n);
    z->ch.held = a;
    z->lp = lp;
    if (W == LW_NOIS)
        z->ch.lfsr = q.lfsr;
}
static inline int lofi_loop(const lofi_t *z)
{
    return z->wave == CW_TRI && z->chip == CF_STEP ? LW_STEP : z->wave;
}
/* (functions of their own: the loops keep their registers, and a voice's cache lines are those of the kind it runs) */
static __attribute__((noinline, unused)) void lofi_reads(lofi_t *z, float *r, int n, uint32_t ph, uint32_t s)
{
    switch (lofi_loop(z)) {
    case LW_TRI: lofi_reads_w(z, LW_TRI, r, n, ph, s); break;
    case LW_STEP: lofi_reads_w(z, LW_STEP, r, n, ph, s); break;
    case LW_SAW: lofi_reads_w(z, LW_SAW, r, n, ph, s); break;
    case LW_NOIS: lofi_reads_w(z, LW_NOIS, r, n, ph, s); break;
    case LW_WRAM: lofi_reads_w(z, LW_WRAM, r, n, ph, s); break;
    default: lofi_reads_w(z, LW_PLS, r, n, ph, s); break;
    }
}
static __attribute__((noinline, unused)) void lofi_each(lofi_t *z, float *out, int n, uint32_t ph)
{
    switch (lofi_loop(z)) {
    case LW_TRI: lofi_each_w(z, LW_TRI, out, n, ph); break;
    case LW_STEP: lofi_each_w(z, LW_STEP, out, n, ph); break;
    case LW_SAW: lofi_each_w(z, LW_SAW, out, n, ph); break;
    case LW_NOIS: lofi_each_w(z, LW_NOIS, out, n, ph); break;
    case LW_WRAM: lofi_each_w(z, LW_WRAM, out, n, ph); break;
    default: lofi_each_w(z, LW_PLS, out, n, ph); break;
    }
}

/* the held samples through TONE: n of them, and the pole's state after */
LOFI_INLINE float lofi_tone(float *out, int n, float held, float lp, float k)
{
    if (n & 1) {
        lp += (held - lp) * k;
        *out++ = lp;
    }
    for (n >>= 1; n; n--) {
        lp += (held - lp) * k;
        out[0] = lp;
        lp += (held - lp) * k;
        out[1] = lp;
        out += 2;
    }
    return lp;
}

/* m samples from a reload on, a hold of h: the reads go to the end of out[], from where TONE takes them. It never writes
 * past the one it reads next, as a hold is a sample or more. */
static __attribute__((noinline, unused)) void lofi_held(lofi_t *z, float *out, int m, uint32_t ph, uint32_t h)
{
    int c, n = (int)(((uint32_t)m + h - 1u) / h);
    const int odd = (int)(h & 1u), pairs = (int)(h >> 1);
    const float *r = out + (m - n);
    const float k = z->k;
    float held, lp;
    lofi_reads(z, out + (m - n), n, ph, z->inc * h);
    lp = z->lp;
    z->ch.cnt = (uint32_t)n * h - (uint32_t)m;
    m -= (n - 1) * (int)h;
    n--;
    if (h == 2u) {                  /* the whole holds: 4b/2's, two samples a turn */
        for (; n; n--) {
            held = *r++;
            lp += (held - lp) * k;
            out[0] = lp;
            lp += (held - lp) * k;
            out[1] = lp;
            out += 2;
        }
    }
    for (; n; n--) {                /* and any other's */
        held = *r++;
        if (odd) {
            lp += (held - lp) * k;
            *out++ = lp;
        }
        for (c = pairs; c; c--) {
            lp += (held - lp) * k;
            out[0] = lp;
            lp += (held - lp) * k;
            out[1] = lp;
            out += 2;
        }
    }
    held = *r;                      /* the last, as much of it as there is */
    z->lp = lofi_tone(out, m, held, lp, k);
    z->ch.held = held;
}

/* m samples before STEP's volume, m >= 1: the rest of the hold the last run left, then the wave. A hold of one sample
 * goes by lofi_each, and its last odd samples as any other hold does. */
static inline void lofi_sound(lofi_t *z, float *out, int m)
{
    const uint32_t inc = z->inc, h = lofi_hold(z->qmode, z->crush);
    uint32_t ph = z->ph;
    z->ph = ph + (uint32_t)m * inc;
    if (z->ch.cnt) {
        const int n = z->ch.cnt < (uint32_t)m ? (int)z->ch.cnt : m;
        z->lp = lofi_tone(out, n, z->ch.held, z->lp, z->k);
        z->ch.cnt -= (uint32_t)n;
        ph += (uint32_t)n * inc;
        out += n;
        m -= n;
    }
    if (h == 1u && m >= 4) {
        const int n = m >> 2;
        lofi_each(z, out, n, ph);
        ph += (uint32_t)(n * 4) * inc;
        out += n * 4;
        m &= 3;
    }
    if (m)
        lofi_held(z, out, m, ph, h);
}

/* m samples of the engine's sound, out[], and how many of them it sounded: m, or where a one-shot staircase reached
 * vol 0 (the voice path zeroes the rest and ends the voice there, spec §7). Every depth is one stretch. STEP goes from
 * frame to frame of its clock, as the volume stands still between two: it multiplies the TONE-filtered sample (spec
 * §6, their voice_amp after the one-pole), so the staircase shapes the voice and not the filter. A one-shot (d0..d15;
 * const with them) at vol 0 ends on that sample, which has gone through TONE but not moved the phase; a looping one
 * goes back to 15 and never ends the voice. */
static inline int lofi_run(lofi_t *z, float *out, int m)
{
    const int stair = z->chip == CF_STEP;
    int j = 0;
    while (j < m) {
        int n = m - j, end = 0;
        if (stair) {
            if (z->step && ~z->frq < LOFI_FRAME_INC)    /* (the clock's phase wraps on this sample: a frame) */
                lofi_frame(z);
            end = z->vol == 0u && z->step <= 16u;
            if (end)
                n = 1;
            if (z->step) {
                const uint32_t f = z->frq + LOFI_FRAME_INC, more = ~f / LOFI_FRAME_INC;
                if ((uint32_t)n > more)                 /* (this sample, and those before the next frame) */
                    n = (int)more + 1;
                z->frq = f + (uint32_t)(n - 1) * LOFI_FRAME_INC;
            }
        }
        lofi_sound(z, out + j, n);
        if (end) {
            z->ph -= z->inc;
            break;
        }
        if (stair && z->vol != 15u) {                   /* (15 is 1) */
            const float g = (float)z->vol * (1.0f / 15.0f);
            int i = j;
            for (; i + 4 <= j + n; i += 4) {
                out[i] *= g;
                out[i + 1] *= g;
                out[i + 2] *= g;
                out[i + 3] *= g;
            }
            for (; i < j + n; i++)
                out[i] *= g;
        }
        j += n;
    }
    return j;
}
