/* SPDX-License-Identifier: MPL-2.0 */
/* The h1 engine's adapter: h1's block, note and render on one of our voices (docs/superpowers/specs/
 * 2026-11-25-h1-engine-design.md §5). synth.c holds the glue (h1_sync, h1_run: the voice's block, its pending note,
 * its knobs and pitch); this header is the per-voice state and what is done with it, so that nothing an instrument
 * writes is shared between voices, tracks or cores.
 *
 * THE CADENCE. h1 runs at a 32-frame control block (H1_CTRL), and its render keeps per-call state — KNOT's partials
 * decay by `kd` once a call, TIDE's wander, its LFO phases and its cutoff smoothing step once a call — so render is only
 * ever called for a whole block, into the voice's own buffer, and eng_run's calls (16 samples, a chunk, any remainder)
 * are served from it. A voice's blocks start at its note, as h1's notes start a block: block() for it, then note()
 * with that Blk (h1 core/synth.c:1594, :281), then render; then `age` moves on (:1677).
 *
 * WHAT A VOICE IS GIVEN (h1's Voice fields the instruments read): pitch = target = the note in semitones with our
 * glide, bend and LFO in it (cfg_t.ex[8]); vel; idx the voice's number; gate the key (1 at the note's block, then
 * v->held before each later block: h1's voice_off clears it, and KOI's RAIN stops falling); r1, r2 two draws at each
 * note; env at a note our amp level if the voice sounded (a mono retrigger), else 0 — and 0 whenever the block was
 * just zeroed, as h1's zeroed Voice has it; age from the note. Blk: k[] the glided knobs (cfg_t.e), algo, sr, isr,
 * step; lfo, bend and time 0 (ours reach the voice through its pitch, and no instrument reads the clock); bpm the
 * song's tempo (cfg_t.ex[13], the render call's: LAVA's QUAKE and TURBO's ARCADE play in time); moved all of them at
 * a note, else the knobs voice_chunk moved since the voice's last block (CQ_KNOB). */
#pragma once
#include "h1_inst.h"

/* h1's mix sits about 8 dB under this bus (its instruments' gains, TIDE 0.3, KNOT 0.27, are for its own master): one
 * constant for the whole engine, so the balance between its algorithms stays h1's (gain x algo_gain), and the factory
 * presets' volumes land in the gate's level band (tools/preset_gate.py; the h1 plan's Task 6) */
#define H1_TRIM 2.5f

typedef struct {
    h1_voice_t hv;
    union { uint8_t b[H1_PAR_MAX]; f32 f; uint64_t a; } par;   /* the instrument's parameter struct */
    uint8_t inst, algo;                          /* the note's: a held note keeps its instrument and algorithm */
    uint8_t half;                                /* samples of buf already served (H1_CTRL: the next block is due) */
    uint8_t pad_;
    uint32_t seed;                               /* this voice's r1/r2 generator (h1's xorshift32) */
    f32 buf[H1_CTRL];                            /* the current block, as render wrote it */
} h1_vstate_t;

/* the voice's state from zero (another engine's bytes, or another instrument's: h1 core/synth.c:247-255, which keeps
 * idx; the generator's seed is kept too) */
static inline void h1_zero(h1_vstate_t *z)
{
    uint32_t seed = z->seed, *w = (uint32_t *)z;
    unsigned i;
    for (i = 0; i < sizeof *z / 4u; i++)         /* (no memset: the device's toolchain has no <string.h>) */
        w[i] = 0u;
    z->seed = seed;
    z->half = H1_CTRL;
}

static inline f32 h1_draw(uint32_t *s)           /* h1's rng_f: 0..1 */
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return (f32)(x >> 8) * (1.0f / 16777216.0f);
}

static inline void h1_blk(h1_blk_t *b, const float e[4], int algo, f32 bpm, int moved)
{
    int i;
    for (i = 0; i < 4; i++)
        b->k[i] = e[i];
    b->algo = algo;
    b->sr = 44100.0f;
    b->isr = 1.0f / 44100.0f;
    b->lfo = b->bend = b->time = 0.0f;
    b->bpm = bpm;
    b->step = (f32)H1_CTRL * b->isr;
    b->moved = moved;
}

/* the block's render into buf, then age on (block() and, at a note, note() before it: the caller's) */
static inline void h1_render_block(h1_vstate_t *z, const h1_inst_t *in, const h1_blk_t *b)
{
    in->render(&z->hv, z->par.b, b, z->buf, H1_CTRL);
    z->hv.age += b->step;
    z->half = 0;
}
