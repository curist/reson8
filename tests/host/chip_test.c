/* SPDX-License-Identifier: MPL-2.0 */
/* The chip section's kernel (app/dsp/lofi.h) and their STEP's maths behind it, against the reference they are taken
 * from: Felucca-Engines d026007 src/eng_lofi.c (MIT, (C) 2026 Leo Kuroshita). Each check pins one of the
 * reference's behaviours, and the ones that look like faults - a negative half step rounds up, the crush floors, the
 * wave RAM sits 8 units under full scale - are the reference's, and are asserted so that nobody "fixes" them later.
 * The reference's CHIP 3 (1 bit) is not offered by this engine: the owner's ear found the depth worth nothing, so E1
 * has no such position (2026-11-21) and the kernel has no such branch. Its mid-tread DC, its two-step full scale and
 * its own wave-RAM mean are on the record (the chip-section spike's design §3, record 42's addendum) and are not
 * tested here, because no code can ask for them. The checks that went with the depth: the quantiser's only-0-and-2
 * levels and its quarter-scale DC, the mid-tread pair either side of zero, its crush case, the top-bit wave-RAM mean,
 * and the noise rate it forced (1 bit stepped on every reload; the map is still walked, by a wrap inside the hold).
 *   tests/host/chip_test.sh
 * No libm, here or in the kernel: the sine is a rotated phasor and every mean is a sum. */
#include <stdio.h>
#include <string.h>
#include "chip_ref.h"

static int bad;

static void check(const char *what, int ok)
{
    printf("%-82s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

static float abs_f(float x) { return x < 0.0f ? -x : x; }
static int near_f(float a, float b, float tol) { return abs_f(a - b) <= tol; }
static int same_bits(float a, float b) { return memcmp(&a, &b, sizeof a) == 0; }

/* their 12.5 % pulse through the section's own source: CW_PLS takes the duty's mean off analytically (our pulse.h's
 * form), so the levels are 2(1 - w) = 1.75 and -2w = -0.25 - full scale is +-1, and the pulse legitimately peaks at
 * 1.75, as theirs does */
#define DUTY12  0x20000000u        /* their 0x20000000 * (1 + E2/32), at E2 = 0 */
#define PINC    0x10000000u        /* a 16th of a turn a sample: 2 high, 14 low, 64 whole cycles in PULSE_N */
#define PULSE_N 1024

static float pulse(chip_t *c, uint32_t ph)
{
    return chip_wave(c, CF_4BIT, CW_PLS, ph, PINC, 1u, DUTY12, 0u, 0.0f);
}

/* one wave-RAM nibble as the section reads it, k = 0..31 (a 32nd of a cycle: their ph0 >> 27) */
static float wram(chip_t *c, uint32_t table, uint32_t k, float rammean)
{
    return chip_wave(c, CF_4BIT, CW_WRAM, k << 27, 0u, 1u, 0u, table, rammean);
}

/* the section's loop, as chip_ref.h's ref_run runs it: the wave is read and the section stepped on a reload, and the
 * held sample is the output between reloads. wave -1 is the section alone (no wave: its input is the sample itself). */
static float section_run(chip_t *c, int wave, int qmode, int crush, uint32_t ph, uint32_t inc, uint32_t duthi,
                         uint32_t table, float rammean, float in)
{
    if (c->cnt == 0u) {
        float s = in;
        c->cnt = lofi_hold(qmode, crush);
        if (wave >= 0)
            s = chip_wave(c, CF_4BIT, wave, ph, inc, c->cnt, duthi, table, rammean);
        c->held = wave == CW_WRAM ? chip_crush(s, crush) : chip_step(c, s, qmode, crush);
    }
    c->cnt--;
    return c->held;
}

/* 4 and 8 bits round to zero mean on a narrow pulse, which is what a narrow duty is asked for; their CHIP 3 does not,
 * and its quarter-scale DC is on the record (the spike's design §3) rather than in this engine (no 1-bit depth) */
static void quantiser(void)
{
    static const int mode[2] = {CQ_4BIT, CQ_8BIT};
    static const char *const name[2] = {"4 bits", "8 bits"};
    static const float step[2] = {0.125f, 0.0078125f};
    static const int want[2] = {16, 256};
    int m, i;
    char what[128];

    for (m = 0; m < 2; m++) {
        chip_t c;
        float sum = 0.0f;
        chip_note(&c);
        for (i = 0; i < PULSE_N; i++)
            sum += chip_step(&c, pulse(&c, (uint32_t)i * PINC), mode[m], 0);
        snprintf(what, sizeof what, "%s: a 12.5 %% pulse quantises to zero mean (%.1e)", name[m],
                 (double)(sum / PULSE_N));
        check(what, near_f(sum / PULSE_N, 0.0f, 1e-6f));
    }

    for (m = 0; m < 2; m++) {
        chip_t c;
        float seen[256];
        int uniq = 0, ok = 1;
        chip_note(&c);
        for (i = 0; i < want[m]; i++) {
            const float s = -1.0f + (float)i * step[m], y = chip_step(&c, s, mode[m], 0);
            int j;
            ok &= same_bits(y, s);                          /* every grid point is a fixed point of the round */
            for (j = 0; j < uniq; j++)
                if (seen[j] == y)
                    break;
            if (j == uniq)
                seen[uniq++] = y;
        }
        snprintf(what, sizeof what, "%s: a ramp across the grid gives exactly %d levels, all of them on the grid",
                 name[m], want[m]);
        check(what, ok && uniq == want[m]);
    }
}

/* their rounding is round-half-up, on both signs: their shift adds half a step and then floors */
static void rounding(void)
{
    chip_t c;
    chip_note(&c);
    check("rounding +: half a 4-bit step goes up, to one step",
          same_bits(chip_step(&c, 0.0625f, CQ_4BIT, 0), 0.125f));
    check("rounding -: half a step goes up too, to zero (theirs: toward +inf, not from zero)",
          same_bits(chip_step(&c, -0.0625f, CQ_4BIT, 0), 0.0f));
    check("rounding -: three quarters of a step is -1 step (a bare (int32_t) cast gives 0)",
          same_bits(chip_step(&c, -0.09375f, CQ_4BIT, 0), -0.125f));
    check("rounding +: a quarter of a step stays at zero",
          same_bits(chip_step(&c, 0.03125f, CQ_4BIT, 0), 0.0f));
}

/* the hold's period: the engine's own - the mode's half rate by definition, and crush's decimation (eng_lofi.c:127) */
static void period_rule(void)
{
    int ok = 1;
    ok &= lofi_hold(CQ_4BIT, 0) == 1u;
    ok &= lofi_hold(CQ_4BIT, 8) == 2u;                      /* crush's hold */
    ok &= lofi_hold(CQ_4B2, 0) == 2u;                       /* the mode's own +1 */
    ok &= lofi_hold(CQ_4B2, 8) == 3u;
    check("period: the mode's half rate and crush's decimation, for every depth", ok);
}

/* the hold's period, from lofi_hold() and from the reload counter the test's driver runs */
static void hold_period(void)
{
    static const int crush[3] = {0, 8, 56};
    int m, j;
    char what[128];

    for (m = 0; m < 2; m++) {
        const int qmode = m ? CQ_4B2 : CQ_4BIT;
        for (j = 0; j < 3; j++) {
            const uint32_t want = 1u + (uint32_t)crush[j] / 8u + (m ? 1u : 0u);
            chip_t c;
            float prev;
            int i, run = 1, ok = 1;
            chip_note(&c);
            ok &= lofi_hold(qmode, crush[j]) == want;
            prev = section_run(&c, -1, qmode, crush[j], 0u, 0u, 0u, 0u, 0.0f, -1.0f);   /* (the grid's own first value) */
            ok &= c.cnt == want - 1u;                     /* the counter runs hold-1 .. 0 between reloads */
            for (i = 1; i < 200; i++) {
                /* 4-bit grid points, so the quantiser is a fixed point and the hold is all that repeats */
                const float y = section_run(&c, -1, qmode, crush[j], 0u, 0u, 0u, 0u, 0.0f,
                                     (float)(i & 15) * 0.125f - 1.0f);
                if (same_bits(y, prev)) {
                    run++;
                } else {
                    ok &= (uint32_t)run == want;
                    run = 1;
                    prev = y;
                }
            }
            snprintf(what, sizeof what, "%s crush %d: the hold is %u samples, counted from the reload counter",
                     m ? "CQ_4B2 (their CHIP 1)" : "CQ_4BIT", crush[j], (unsigned)want);
            check(what, ok);
        }
    }
}

/* past 64 the crush floors the held sample to three bits, whatever the depth, and it bites the waves the quantiser
 * skips - it comes after the wave branch, as theirs does */
static void crush(void)
{
    chip_t c;
    chip_note(&c);
    check("crush > 64: 8 bits, -0.30 -> -0.296875 -> -3/8 (not -0.30, and not a cast's -1/4)",
          same_bits(chip_step(&c, -0.30f, CQ_8BIT, 65), -0.375f));
    check("crush > 64: 8 bits, +0.30 -> +0.296875 -> +2/8",
          same_bits(chip_step(&c, 0.30f, CQ_8BIT, 65), 0.25f));
    check("crush > 64: 4 bits is already on the 1/8 grid, so it leaves it",
          same_bits(chip_step(&c, -0.30f, CQ_4BIT, 65), -0.25f));
    check("crush 64 is not past the floor: 8 bits keeps -0.296875",
          same_bits(chip_step(&c, -0.30f, CQ_8BIT, 64), -0.296875f));
    {   /* at and below its floor the crush is the sample, bit for bit: the one lever the section cannot be off on */
        float re = 1.0f, im = 0.0f;
        const float cr = 0.99802673f, ci = 0.06279052f;      /* cos, sin of 440 Hz at 44.1 kHz */
        int i, ok = 1;
        for (i = 0; i < 1000; i++) {
            const float x = im, t = re * cr - im * ci;
            im = re * ci + im * cr;
            re = t;
            ok &= same_bits(chip_crush(x, 0), x) && same_bits(chip_crush(x, 64), x);
        }
        check("crush at or below 64: 1000 samples of a sine come back bit for bit", ok);
    }
    {
        const float w = chip_wave(&c, CF_4BIT, CW_WRAM, 0u, 0u, 1u, 0u, 15u, 0.0f);   /* STAIR, its 15 */
        check("crush > 64 bites the wave RAM, which the quantiser skips: 0.9998 -> 7/8",
              near_f(w, 15.0f * CHIP_WRAM_Q4, 1e-7f) && same_bits(chip_crush(w, 65), 0.875f));
    }
}

/* the wave RAM: 16 tables of 32 nibbles, high nibble first, read step-wise; the mean is per table */
static void wave_ram(void)
{
    chip_t c;
    int i, k, ok;

    chip_note(&c);
    ok = 1;
    for (k = 0; k < 32; k++)
        ok &= same_bits(wram(&c, 5u, (uint32_t)k, 0.0f), chip_wram_level((uint32_t)(k >> 1)));
    check("wave RAM: SAW reads 0,0,1,1..15,15 - 32 nibbles in order, high nibble first", ok);

    ok = 1;
    for (k = 0; k < 32; k++) {
        const uint32_t want = k < 8 ? 15u : k < 16 ? 10u : k < 24 ? 5u : 0u;
        ok &= same_bits(wram(&c, 15u, (uint32_t)k, 0.0f), chip_wram_level(want));
    }
    check("wave RAM: STAIR (table 15) reads 15 x 8, 10 x 8, 5 x 8, 0 x 8", ok);

    ok = 1;
    for (i = 0; i < 16; i++) {
        for (k = i + 1; k < 16; k++) {
            int d = 0, j;
            for (j = 0; j < 32; j++)
                d |= !same_bits(wram(&c, (uint32_t)i, (uint32_t)j, 0.0f),
                                wram(&c, (uint32_t)k, (uint32_t)j, 0.0f));
            ok &= d;
        }
    }
    check("wave RAM: 16 tables, each of them a different shape", ok);
    check("wave RAM: a table index past 15 keeps its low 4 bits, so a loose byte cannot read past the tables",
          same_bits(wram(&c, 21u, 3u, 0.0f), wram(&c, 5u, 3u, 0.0f)) &&
              same_bits(wram(&c, 16u, 0u, 0.0f), wram(&c, 0u, 0u, 0.0f)));

    ok = 1;
    for (i = 0; i < 16; i++) {
        const float mean = chip_mean(i);
        float raw = 0.0f, zeroed = 0.0f;
        for (k = 0; k < 32; k++) {
            raw += wram(&c, (uint32_t)i, (uint32_t)k, 0.0f);
            zeroed += wram(&c, (uint32_t)i, (uint32_t)k, mean);
        }
        ok &= near_f(raw / 32.0f, mean, 1e-6f) && near_f(zeroed / 32.0f, 0.0f, 1e-5f);
    }
    check("wave RAM: chip_mean is the reads' mean, and the table minus it has none (every table)", ok);

    check("wave RAM: BUZZ's mean is its nibbles' (-0.704): one mean a table, as their 1-bit read of the top bit went",
          near_f(chip_mean(14), -0.7039948f, 1e-6f));

    /* and the engine's own run does not put a table through the quantiser: theirs sets q = 0 for it
     * (eng_lofi.c:186), so the held sample is the nibble's own value, not the grid point a quantiser would give */
    {
        static const float e[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        const float ex[8] = {0.0f, 4.0f, 1.0f, 0.0f, 0.0f, 4.0f, 0.0f, 0.0f};   /* E2 wram, X2 table 4 (tri) */
        lofi_t z;
        float out[8];
        memset(&z, 0, sizeof z);
        lofi_chunk(&z, e, ex, 440.0f);
        lofi_note(&z);
        ok = lofi_run(&z, out, 1) == 1;
        ok &= same_bits(z.ch.held, -15.0f * CHIP_WRAM_Q4);   /* (TRI's first nibble, not the -1 a quantiser makes) */
        check("wave RAM: the engine's run never re-quantises a table - TRI's first nibble is -15 * CHIP_WRAM_Q4", ok);
    }
}

/* the triangle and the saw are theirs too: the triangle's 65536-32768/98303-s form, the saw a phase ramp */
static void tri_saw(void)
{
    chip_t c;
    float sum = 0.0f, lo = 9.0f, hi = -9.0f;
    int i, mono = 1;
    float prev = 0.0f;
    chip_note(&c);
    for (i = 0; i < 32; i++) {
        const float y = chip_wave(&c, CF_4BIT, CW_TRI, (uint32_t)i << 27, 0u, 1u, 0u, 0u, 0.0f);
        sum += y;
        lo = y < lo ? y : lo;
        hi = y > hi ? y : hi;
    }
    check("triangle: a triangle at +-1 (their 98303, one short of a symmetric top) with no mean",
          near_f(lo, -1.0f, 1e-4f) && near_f(hi, 1.0f, 1e-4f) && near_f(sum / 32.0f, 0.0f, 1e-3f));
    for (i = 0; i < 32; i++) {
        const float y = chip_wave(&c, CF_4BIT, CW_SAW, (uint32_t)i << 27, 0u, 1u, 0u, 0u, 0.0f);
        if (i)
            mono &= y > prev;
        prev = y;
    }
    check("saw: a rising ramp from -1 over a cycle, strictly monotone, 1/32768 under +1",
          mono && same_bits(chip_wave(&c, CF_4BIT, CW_SAW, 0u, 0u, 1u, 0u, 0u, 0.0f), -1.0f) &&
              near_f(chip_wave(&c, CF_4BIT, CW_SAW, 0xFFFF0000u, 0u, 1u, 0u, 0u, 0.0f), 1.0f, 1e-3f));
}

/* the noise source: their 15-bit LFSR, stepped on a reload and only when the phase wraps inside the hold */
static void noise(void)
{
    static uint8_t seen[32768 / 8];
    chip_t c;
    int i, ok, levels = 1, distinct = 0;

    chip_note(&c);
    check("noise: a note seeds 0x7FFF (0 is the rest state, and a zero LFSR stays zero)",
          c.lfsr == 0x7FFFu);
    {
        chip_t z;
        memset(&z, 0, sizeof z);
        ok = 1;
        for (i = 0; i < 64; i++)
            ok &= same_bits(chip_wave(&z, CF_4BIT, CW_NOIS, (uint32_t)i * 0x10000000u, 0u, 1u, 0u, 0u,
                                      0.0f), -1.0f);
        check("noise: from the rest state it stays put, which is why the note seeds it", ok && z.lfsr == 0u);
    }

    /* one step a reload, forced the section's own way now that no depth steps on its clock: the phase wraps inside the
     * hold (this file's own `ph + inc * hold < ph`, and the noise's only remaining trigger) */
    chip_note(&c);
    memset(seen, 0, sizeof seen);
    for (i = 0; i < 32767; i++) {
        const float y = chip_wave(&c, CF_4BIT, CW_NOIS, 0xFFFF0000u, 0x00010000u, 1u, 0u, 0u, 0.0f);
        levels &= y == 1.0f || y == -1.0f;
        if (!(seen[c.lfsr >> 3] & (1u << (c.lfsr & 7u)))) {
            seen[c.lfsr >> 3] |= (uint8_t)(1u << (c.lfsr & 7u));
            distinct++;
        }
    }
    check("noise: its output is +-1", levels);
    check("noise: 2^15 - 1 reloads, each a wrap inside the hold, visit every non-zero state, then back to the seed",
          distinct == 32767 && c.lfsr == 0x7FFFu && !(seen[0] & 1u));

    chip_note(&c);
    {
        const uint32_t l0 = c.lfsr;
        uint32_t ph = 0x00100000u;
        int steps = 0;
        for (i = 0; i < 4000; i++) {
            const uint32_t l = c.lfsr;
            chip_wave(&c, CF_4BIT, CW_NOIS, ph, 0x00100000u, 1u, 0u, 0u, 0.0f);
            steps += c.lfsr != l;
            ph += 0x00100000u;
        }
        check("noise: no wrap inside the hold, no step (4000 reloads of a 1/4096-turn phase)", steps == 0 && c.lfsr == l0);
    }
    chip_note(&c);
    {
        const uint32_t l0 = c.lfsr;
        chip_wave(&c, CF_4BIT, CW_NOIS, 0xFFF00000u, 0x00100000u, 1u, 0u, 0u, 0.0f);   /* wraps at once */
        check("noise: one wrap inside the hold, exactly one step", c.lfsr != l0);
    }

    /* and it never steps between reloads: an 8-sample hold, the phase a 16th of a turn a sample, so a wrap every 16
     * samples - every second reload - and the LFSR moves only on a reload sample */
    chip_note(&c);
    {
        const uint32_t hold = lofi_hold(CQ_4BIT, 56);
        uint32_t ph = 0, l = c.lfsr;
        int changes = 0, off = 0, first = 1;
        float prev = 0.0f;
        for (i = 0; i < 512; i++) {
            const float y = section_run(&c, CW_NOIS, CQ_4BIT, 56, ph, 0x10000000u, 0u, 0u, 0.0f, 0.0f);
            const int reloaded = c.cnt == hold - 1u;
            if (c.lfsr != l) {
                changes++;
                off += !reloaded;
            }
            if (!first && !reloaded)
                off += !same_bits(y, prev);
            l = c.lfsr;
            prev = y;
            first = 0;
            ph += 0x10000000u;
        }
        check("noise: with a hold it steps on reloads only, and nothing moves in between",
              off == 0 && changes > 1);
    }
}

/* STEP, their staircase (eng_lofi.c:61-127): a 240 Hz frame clock, the step knob as the divider, a 4-bit volume
 * 15..0, the triangle a 32-step 4-bit staircase, the pulse's four duties 12.5/25/50/75 %, the crush off. The
 * amplitude multiply itself is the voice's (spec §6-§7, amp_gate); here is the maths under it. */

/* a voice whose step byte is set, as a chunk sets it, then a note: lofi_note seeds vol 15 and the divider */
static lofi_t step_at_note(int step)
{
    lofi_t z;
    memset(&z, 0, sizeof z);
    z.step = (uint8_t)step;
    lofi_note(&z);
    return z;
}

/* one frame of their clock: lofi_step_frame a sample at a time until its phase wraps */
static void next_frame(lofi_t *z)
{
    uint32_t p = z->frq;
    for (;;) {
        lofi_step_frame(z);
        if (z->frq < p)                             /* the clock's phase wrapped: a frame */
            return;
        p = z->frq;
    }
}

/* a one-shot's frames to the first step off 15, and to vol 0 */
static void step_decay(int step, int first, int zero, const char *what)
{
    lofi_t z = step_at_note(step);
    int f, saw = -1, off = -1;
    for (f = 1; f <= 400 && off < 0; f++) {
        next_frame(&z);
        saw = saw < 0 && z.vol != 15u ? f : saw;
        off = z.vol == 0u ? f : off;
    }
    check(what, saw == first && off == zero);
}

static void step(void)
{
    int i, ok;

    check("lofi_hold: 1 + crush/8, and one more at 4 bits half rate",
          lofi_hold(CQ_4BIT, 0) == 1u && lofi_hold(CQ_4B2, 0) == 2u && lofi_hold(CQ_4BIT, 64) == 9u);

    /* the constant itself: the count below cannot tell it from a neighbour - a shift of one in 2^32 still lands in
     * 2399..2401 frames over ten seconds - while the frame's ratio is the plan's number, so pin it exactly */
    check("STEP's frame clock is exactly 240 Hz: LOFI_FRAME_INC is (240 << 32) / 44100 = 23,373,971",
          LOFI_FRAME_INC == 23373971u);

    /* the frame clock, counted by the wraps of its phase over ten seconds */
    {
        lofi_t z = step_at_note(1);                    /* (d0: a step every frame, so the clock runs) */
        uint32_t prev = z.frq;
        int frames = 0;
        for (i = 0; i < 44100 * 10; i++) {
            lofi_step_frame(&z);
            frames += z.frq < prev;
            prev = z.frq;
        }
        check("STEP: 240 Hz - ten seconds of 44.1 kHz samples is 2399 to 2401 frames",
              frames >= 2399 && frames <= 2401);
    }

    {
        lofi_t z = step_at_note(0);                    /* (const: their `if (!b) return`, before the clock) */
        ok = 1;
        for (i = 0; i < 441; i++) {
            lofi_step_frame(&z);
            ok &= z.vol == 15u;
        }
        check("STEP const: vol stays 15 through 441 samples, and its clock does not run", ok && z.frq == 0u);
    }

    step_decay(1, 1, 15, "STEP d0: the first step at frame 1, and vol 0 after 15 frames");
    step_decay(8, 8, 120, "STEP d7: the first step at frame 8, and vol 0 after 120 frames");

    /* the voice applies a pending note before the voice's first chunk (synth.c's lf_sync = osc_sync + the note), so the
     * note seeds `const`'s period and the chunk then brings d0: until a step has fired, the chunk re-seeds the divider,
     * or every one-shot on that path would wait out const's fifteen frames and end at frame 30 */
    {
        static const float e[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        const float ex[8] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};   /* (X3 1: d0; the rest are unused) */
        lofi_t z;
        memset(&z, 0, sizeof z);
        lofi_note(&z);                              /* (step is still 0, const: the divider seeds to 15) */
        lofi_chunk(&z, e, ex, 440.0f);
        for (i = 0; i < 15; i++)
            next_frame(&z);
        check("STEP: a note before the first chunk still seeds d0's divider - vol 0 at frame 15, not 30",
              z.vol == 0u);
    }

    {
        lofi_t z = step_at_note(17);                   /* (l1: a step every other frame, looping) */
        uint8_t trace[64];
        int f, off = -1, back = -1;
        ok = 1;
        for (f = 0; f < 64; f++) {
            next_frame(&z);
            trace[f] = z.vol;
            if (off < 0 && z.vol == 0u)
                off = f + 1;
            else if (off > 0 && back < 0 && z.vol == 15u)
                back = f + 1;
        }
        for (f = 0; f + 32 < 64; f++)
            ok &= trace[f] == trace[f + 32];
        check("STEP l1: 15 steps to vol 0, back to 15, and the cycle repeats every 32 frames",
              off == 30 && back == 32 && ok);
    }

    /* the triangle in STEP: their 32-step staircase, (2 v - 15) Q4 for v = 15 down to 0 and back, not quantised
     * again (their q = 0) - bipolar, +15 Q4 to -15 Q4, which is the point: a unipolar staircase is the same wave
     * plus a DC offset, and TONE's one-pole reads the offset (eng_lofi.c:163-167) */
    {
        chip_t c;
        float sum = 0.0f;
        chip_note(&c);
        check("STEP's triangle: the first read is 15 * CHIP_WRAM_Q4, the staircase's top",
              same_bits(chip_wave(&c, CF_STEP, CW_TRI, 0u, 0u, 1u, 0u, 0u, 0.0f),
                        15.0f * CHIP_WRAM_Q4));
        check("STEP's triangle: the last of the down-staircase is -15 * CHIP_WRAM_Q4, the bottom",
              same_bits(chip_wave(&c, CF_STEP, CW_TRI, 15u << 27, 0u, 1u, 0u, 0u, 0.0f),
                        -15.0f * CHIP_WRAM_Q4));
        ok = 1;
        for (i = 0; i < 32; i++) {
            const float s = chip_wave(&c, CF_STEP, CW_TRI, (uint32_t)i << 27, 0u, 1u, 0u, 0u, 0.0f);
            ok &= same_bits(s, (float)(2 * (i < 16 ? 15 - i : i - 16) - 15) * CHIP_WRAM_Q4);
            sum += s;
        }
        check("STEP's triangle: 32 steps of (2 v - 15) * Q4, 15 down to 0 and back, all on the Q4 grid", ok);
        check("STEP's triangle: the 32 levels' mean is zero - the staircase has no DC",
              same_bits(sum * (1.0f / 32.0f), 0.0f));
    }

    {
        static const uint32_t step_duty[4] = {1u, 2u, 4u, 6u}, flat[4] = {1u, 2u, 3u, 4u};
        ok = 1;
        for (i = 0; i < 4; i++)
            ok &= lofi_duty(CF_STEP, i) == 0x20000000u * step_duty[i];
        check("STEP's duties are 12.5, 25, 50, 75 %: 0x20000000 * 1, 2, 4, 6", ok);
        ok = 1;
        for (i = 0; i < 4; i++) {
            int m;
            for (m = CF_4BIT; m <= CF_8BIT; m++)     /* (the panel's three depths: `1bit` went 2026-11-21) */
                ok &= lofi_duty(m, i) == 0x20000000u * flat[i];
        }
        check("the other depths' duties are 12.5, 25, 37.5, 50 %: 0x20000000 * 1, 2, 3, 4", ok);
    }

    {
        static const float e[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        const float ex[8] = {4.0f, 0.0f, 1.0f, 0.0f, 64.0f, 0.0f, 8.0f, 0.0f};   /* E1 step, X1 crush 64, X3 d7 */
        lofi_t z;
        memset(&z, 0, sizeof z);
        lofi_chunk(&z, e, ex, 440.0f);
        check("STEP: crush 64 leaves the reload at one sample - their CRSH is the envelope there, not the crush",
              z.qmode == CQ_4BIT && z.crush == 0u && lofi_hold(z.qmode, z.crush) == 1u);
    }
}

/* lofi_run against the reference's sample at a time: the panel, the pitch and the note moving at random between runs of
 * 1 to 256 samples, the output and the state compared. A chunk may come before or after a note, as in the voice */
static uint32_t rnd_s = 12345u;
static uint32_t rnd(uint32_t n)
{
    rnd_s = rnd_s * 1664525u + 1013904223u;
    return (rnd_s >> 8) % n;
}

static int same_state(const lofi_t *a, const lofi_t *b)
{
    return same_bits(a->ch.held, b->ch.held) && a->ch.cnt == b->ch.cnt && a->ch.lfsr == b->ch.lfsr &&
           same_bits(a->lp, b->lp) && a->ph == b->ph && a->frq == b->frq && a->vol == b->vol && a->div == b->div &&
           a->step_fired == b->step_fired;
}

static void runs(void)
{
    static const uint8_t crush[8] = {0, 0, 7, 16, 40, 64, 65, 127};
    long run = 0, wrong = 0, ends = 0;
    int c, i, j;
    for (c = 0; c < 1500; c++) {
        lofi_t a, b;
        float e[4] = {0.0f, 0.0f, 0.0f, 1.0f}, ex[8] = {0.0f}, hz = 440.0f;
        memset(&a, 0, sizeof a);
        for (i = 0; i < 200; i++) {
            static float x[256], y[256];
            const int m = rnd(4) ? 1 + (int)rnd(64) : 1 + (int)rnd(256);
            int n, k, note = i == 0 || rnd(80) == 0;
            if (note && rnd(2)) {
                lofi_note(&a);
                note = 0;
            }
            if (i == 0 || rnd(8) == 0) {
                const uint32_t w = i == 0 ? 6u : rnd(7);
                if (w == 0u || w == 6u) ex[0] = (float)rnd(4);
                if (w == 1u || w == 6u) ex[1] = (float)rnd(5);
                if (w == 2u || w == 6u) ex[2] = (float)rnd(4);
                if (w == 3u || w == 6u) ex[4] = rnd(2) ? (float)crush[rnd(8)] : (float)rnd(128);
                if (w == 4u || w == 6u) ex[5] = (float)rnd(16);
                if (w == 5u || w == 6u) ex[6] = (float)(rnd(2) ? rnd(32) : rnd(4));
                e[3] = (float)rnd(128) / 127.0f;
                hz = 20.0f + (float)rnd(1u << (4u + rnd(12)));
                lofi_chunk(&a, e, ex, hz);
            }
            if (note)
                lofi_note(&a);
            b = a;
            j = lofi_run(&a, x, m);
            n = ref_run(&b, y, m);
            run++;
            ends += n < m;
            for (k = 0; k < n && j == n && same_bits(x[k], y[k]); k++)
                ;
            wrong += j != n || k < n || !same_state(&a, &b);
            a = b;
        }
    }
    printf("lofi_run against the reference: %ld runs, %ld ended by a staircase, %ld differ\n", run, ends, wrong);
    check("lofi_run is the reference's bits, output and state", wrong == 0 && ends > 100);
}

int main(void)
{
    quantiser();
    rounding();
    hold_period();
    period_rule();
    crush();
    wave_ram();
    tri_saw();
    noise();
    step();
    runs();

    printf("%s\n", bad ? "CHIP TESTS FAILED" : "all chip tests passed");
    return bad != 0;
}
