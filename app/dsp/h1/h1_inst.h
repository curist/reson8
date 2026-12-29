/* SPDX-License-Identifier: MIT */
/* The h1 engine's instruments, as synth.c's adapter (h1_eng.h) and the gate (tests/host/h1_match.c) see them: h1's
 * Blk, the fields of h1's Voice the sound code reads, and h1's InstDef reduced to its sound half (h1 c7734d9
 * core/internal.h). Copyright (c) 2026 Jake Handy (the shapes); MIT, app/dsp/h1/LICENSE.
 *
 * The adaptation (docs/upstream/SYNC.md, "h1"): an instrument's per-block parameters, a file-scope struct in
 * h1 (TIDE's D, KNOT's N, URCHIN's B), are a struct the caller owns, handed to block (written), note and render
 * (read) — so each voice holds its own and nothing an instrument writes is shared between voices, tracks or cores.
 * h1's post is not a hook here: PIP's is our Character (char_knob), KOI's water runs inside its voices (koi.c). */
#pragma once
#include <stdint.h>
#include "../../names.h"

typedef float f32;

#define H1_CTRL 32                                 /* frames per control block (h1's CTRL) */
#define H1_PAR_MAX 64                              /* the largest par_size (each instrument's file checks its own) */
#define H1_NALGO 9                                 /* algorithms an instrument may have (h1's NALGO) */
#define H1_NCLK 4                                  /* an instrument's clocks: h1's phases its voices share (PIP's pwm_ph),
                                                    * kept per track (synth.c trk_t.h1clk) */

typedef struct {                                   /* h1's Blk */
    f32 k[4];                                      /* the four knobs, 0..1 */
    int algo;
    f32 sr, isr;
    f32 lfo;                                       /* -1..1 */
    f32 bend;                                      /* semitones added to every voice */
    f32 time;                                      /* seconds since boot */
    f32 bpm;
    f32 step;                                      /* seconds the instrument's own clocks move on in this call */
    int moved;                                     /* bit i: k[i] moved since the voice's last block; H1_MOVED_ALL: a
                                                    * note starts here (algo and every knob may be new). A knob whose
                                                    * bit is 0 is that block's, bit for bit, and algo is while any bit
                                                    * is 0: what block() makes of those alone it may then keep (TURBO's
                                                    * turbo_knobs, KOI's block); an instrument that does not read this
                                                    * makes all of it every call */
} h1_blk_t;
#define H1_MOVED_ALL 15

typedef struct {                                   /* h1's Voice, the fields the sound code reads */
    uint8_t gate, note, idx, vel;
    f32 pitch, target, env, age, r1, r2;
    f32 ph[6], s[14];
    uint32_t u[3], q[4];
} h1_voice_t;

typedef struct {
    name_t name, knob[4];
    names_t algo;                                  /* X2's list, lower case as the panel shows them; "-" a cut slot */
    uint16_t gone;                                 /* bit a: slot a is cut (what plays asks this, never a name) */
    uint8_t nalgo, knob0[4];                       /* nalgo: X2's count; knob0: 0..100, h1's def.knob0 */
    const uint8_t *hidx;                           /* X2's position -> h1's own algorithm number (the kernel's, the
                                                    * gate's, algo_gain's index): an algorithm left out before the
                                                    * engine shipped closes the list up (TIDE's FOG) */
    f32 gain;                                      /* h1's InstDef.gain */
    const f32 *algo_gain;                          /* h1's algo_gain[inst][0..nalgo-1] (h1 core/synth.c:23) */
    uint16_t par_size;                             /* bytes of the instrument's parameter struct */
    int8_t cut_knob, res_knob;                     /* -1, or the E knob that drives our filter */
    int8_t char_knob;                              /* -1, or the E knob that drives our Character amount (h1's post on
                                                    * the mix, the design's §5: PIP's CRUNCH) */
    f32 cut_span;                                  /* octaves that knob moves our cutoff (TIDE's GLOW 7.3, INK's
                                                    * PRESS 4.6; 0 for an instrument with no filtered knob) */
    void (*clock)(f32 clk[H1_NCLK], const f32 k[4], f32 dt, f32 bpm);
                                                    /* 0, or the shared phases moved on by dt seconds at the
                                                     * knobs k (0..1) and tempo: synth_prepare, per track, one core */
    void (*seed)(void *par, const f32 clk[H1_NCLK], f32 last);
                                                    /* 0, or the track's clocks and its stroke's start copied into
                                                     * a voice's parameters at its note, before block() — the voice
                                                     * moves its copy on itself */
    const f32 *last_init;                          /* 0, or where the track's stroke starts on a fresh track (h1's
                                                    * file-scope default: INK's 60) */
    void (*block)(void *par, const h1_blk_t *b);
    void (*note)(h1_voice_t *v, const void *par, const h1_blk_t *b);
    void (*render)(h1_voice_t *v, const void *par, const h1_blk_t *b, f32 *restrict out, int n);
} h1_inst_t;

enum { H1_TIDE, H1_KNOT, H1_PIP, H1_LAVA, H1_TURBO, H1_KOI, H1_URCHIN, H1_INK, H1_HAUNT, H1_ORBIT,
       H1_NINST };                                 /* X1's order: saved in projects, so only ever appended (HAUNT 8, ORBIT 9) */
extern const h1_inst_t h1_tide, h1_knot, h1_pip, h1_lava, h1_turbo, h1_koi, h1_urchin, h1_ink, h1_haunt, h1_orbit;
extern const h1_inst_t *const H1_INST[H1_NINST];
NAMES_EXT(TIDE_ALGO, 7);                       /* (synth.c: what X2 is before the instrument is read) */
NAMES_EXT(H1_INST_N, H1_NINST);     /* X1's names: each instrument's own (h1.c) */
void h1_init(void);                                /* the instruments' tables, once, on one core (synth_init) */
void pip_init(void);

/* a knob that drives our filter or Character (which: 0 the cutoff's, 1 the resonance's, 2 the Character amount's): how far the glided knob e[] stands from the
 * instrument's default, the stored byte's (round(knob0 x 127 / 100) / 127, never knob0 / 100), so the Filter page
 * behaves as on any engine at the default; 0 for an instrument with no such knob */
static inline int h1_clamp_inst(int byte);
static inline float h1_knob_off(int x1, int which, const float e[4])
{
    const h1_inst_t *in = H1_INST[h1_clamp_inst(x1)];
    int k = which == 2 ? in->char_knob : which ? in->res_knob : in->cut_knob;
    if (k < 0)
        return 0.0f;
    return e[k] - (float)((in->knob0[k] * 127 + 50) / 100) * (1.0f / 127.0f);
}
/* 1 when the instrument's knobs drive our filter (its cutoff or its resonance: h1_knob_off's 0 and 1 not always 0) */
static inline int h1_knob_flt(int x1)
{
    const h1_inst_t *in = H1_INST[h1_clamp_inst(x1)];
    return in->cut_knob >= 0 || in->res_knob >= 0;
}
/* a stored X1 byte as the engine plays it: past the instruments this build has, the last one (a project from a build
 * with more) */
static inline int h1_clamp_inst(int byte)
{
    return byte < 0 ? 0 : byte < H1_NINST ? byte : H1_NINST - 1;
}
/* a stored X2 byte as the engine plays it: the nearest kept algorithm at or below it, else the lowest kept. A slot cut
 * (its bit in gone, its name "-") keeps its number, so a byte never names another algorithm than the one it was saved with */
static inline int h1_clamp_algo(const h1_inst_t *in, int byte)
{
    int a = byte < 0 ? 0 : byte < in->nalgo ? byte : in->nalgo - 1;
    for (; a >= 0; a--)
        if (!(in->gone >> a & 1u))
            return a;
    for (a = 0; a < in->nalgo; a++)
        if (!(in->gone >> a & 1u))
            return a;
    return 0;
}
