/* SPDX-License-Identifier: MIT */
/* The sound half of h1 c7734d9 core/inst_urchin.c. Copyright (c) 2026 Jake Handy; MIT, app/dsp/h1/LICENSE.
 * The picture is not ported. The caller owns the parameters (h1's B). One loop a wiring, not a switch a sample: h1's
 * loop carries a switch (mode) decided per sample from UA[algo].mode, so render dispatches once, on the algorithm's
 * wiring, into one of five loops whose wiring is a constant (the design's §7.4), each carrying h1's amplitude ramp
 * (out[i] = o * amp, amp += damp) as it stands. The block is two passes: the two modulators and their crossfade, whose
 * result goes into out[] where h1 has it in a register (the sum is rounded before the index multiplies it, so the store
 * is exact), then the wiring's carrier loop over that buffer in place -- live values halved, and the same bits. The flat variant — the same loop without the ramp, taken when the
 * amplitude is exactly 1 (with adec 0 h1's amp1 is 1, so damp is 0 and out[i] = o * amp is o, exact) — was measured
 * bit-identical and left out: 1,540 B of code the app slot has no room for yet (the flash map comes before INK), and
 * the wiring's ramp loop gives a voice at amp 1 h1's bits all the same. The fourth phase advances in every wiring, as
 * h1's does (a later BELL, BRASS, GLASS or METAL note on the voice reads what the algorithm before it left). s[3] is
 * CHAOS's alone: h1 copies it into a local and writes it back, so in wirings 0-3 the value goes in and out unchanged.
 * URCHIN is the first port to need h1's sqrtfx (the index is k1 x sqrt(k1) x idx): h1_dsp.h's is h1's, seed and Newton
 * steps, not fm_rsqrtf's. What the knobs and the algorithm make alone is worked out in block(), when one of them moved
 * (h1_blk_t.moved; h1 works it out every block).
 * Every sample is h1's render (2026-12-09-h1-urchin.md).
 */
#include "h1_dsp.h"

/* the algorithms by h1's own numbers (X2's positions, the gate's and algo_gain's index) */
enum { URCHIN_KEYS, URCHIN_BELL, URCHIN_BASS, URCHIN_BRASS, URCHIN_ORGAN, URCHIN_GLASS, URCHIN_METAL, URCHIN_CHAOS };

typedef struct {
    f32 crat;                    /* carrier ratio */
    f32 rat[6];                  /* RATIO walks through these */
    f32 idx;                     /* modulation at full DEPTH, in turns */
    f32 adec;                    /* how fast the note itself dies, 0 = it sustains */
    f32 matt;                    /* seconds for the modulation to arrive (brass) */
    uint8_t mode;                /* 0 plain, 1 two carriers, 2 organ stack, 3 ring, 4 carrier feedback */
} urchin_algo_t;

static const urchin_algo_t UA[8] = {
    /* KEYS  */ {1.0f, {1.0f, 2.0f, 3.0f, 5.0f, 7.0f, 14.0f}, 0.50f, 0.9f, 0.0f, 0},
    /* BELL  */ {1.0f, {1.41f, 2.0f, 2.76f, 3.5f, 5.4f, 7.1f}, 0.60f, 0.7f, 0.0f, 1},
    /* BASS  */ {0.5f, {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f}, 0.90f, 0.25f, 0.0f, 0},
    /* BRASS */ {1.0f, {0.5f, 1.0f, 1.0f, 2.0f, 3.0f, 4.0f}, 0.70f, 0.0f, 0.07f, 1},
    /* ORGAN */ {1.0f, {1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f}, 0.35f, 0.0f, 0.0f, 2},
    /* GLASS */ {1.0f, {4.0f, 5.0f, 6.0f, 7.0f, 9.0f, 11.0f}, 0.38f, 0.5f, 0.0f, 1},
    /* METAL */ {1.0f, {1.5f, 2.33f, 3.14f, 4.71f, 6.3f, 8.2f}, 0.70f, 0.8f, 0.0f, 3},
    /* CHAOS */ {1.0f, {0.5f, 1.01f, 1.99f, 3.03f, 5.1f, 7.77f}, 1.00f, 0.0f, 0.0f, 4},
};

/* tsin's fold where the argument is known to lie in [-0.5, 1.5): p + 0.5f floors to 0 or 1 there, so the fold is p or
 * p - 1 and fm_floorf's conversion and correction go. The threshold is 0x1.fffffep-2f, the binary32 predecessor of
 * 0.5f -- the largest p whose p + 0.5f still rounds below 1.0f (its sum is the tie 1 - 2^-25, which rounds to 1.0f,
 * the even side), and 0.5f itself does. Proven by tests/host/urchin_fold_test.c over the domain.
 *   the modulators: pa, pb in [0,1), fb = k[2]^2 x 0.3 <= 0.3, and za, zb (a mean of two values each in [-1,1], from
 *     0) stay in [-1,1] -- so pa + fb*za is in [-0.3, 1.3);
 *   METAL's plain second carrier: pd in [0,1).
 * ORGAN's first carrier is bounded at its site. The device's copex needs no fold (qsin.h) */
static inline f32 qsin_fold(f32 p)
{
#ifdef __PI32V2__
    return qsin_cx(p);
#else
    return qsin_x(p >= 0x1.fffffep-2f ? p - 1.0f : p);
#endif
}

typedef struct {
    f32 ra, rb, wb;              /* the two modulator slots and the weight of the second */
    f32 index, fb, mrate, floor, along;
} urchin_par_t;

_Static_assert(sizeof(urchin_par_t) <= H1_PAR_MAX, "URCHIN's parameters must fit the voice");

/* h1's block, worked out when a knob or the algorithm moved: it is made of nothing else */
static void urchin_block(void *par, const h1_blk_t *b)
{
    urchin_par_t *D = par;
    const urchin_algo_t *a;
    f32 x, fr, t = b->k[3];
    int i;
    if (!b->moved)
        return;
    a = &UA[b->algo];
    x = b->k[0] * 4.999f;
    i = (int)x;
    fr = x - (f32)i;
    /* even ratios live in slot A, odd ones in slot B: a slot only changes ratio while it is silent. The index of the
     * step's slot is (i + 1) & ~1 (A) and i | 1 (B) -- the same entries as 2 * ((i + 1) / 2) and 2 * (i / 2) + 1 */
    D->ra = a->rat[(i + 1) & ~1];
    D->rb = a->rat[i | 1];
    D->wb = (i & 1) ? 1.0f - fr : fr;
    D->index = b->k[1] * sqrtfx(b->k[1]) * a->idx;
    D->fb = b->k[2] * b->k[2] * 0.3f;
    D->mrate = 1.0f / (0.04f * qm_exp2_fine(t * 7.0f));          /* 40 ms .. 5 s */
    D->floor = t > 0.96f ? 1.0f : 0.06f + 0.5f * t * t;
    D->along = qm_exp2_fine(2.0f - t * 4.0f);                    /* the note's own decay: 4x .. 1/4x */
}

/* h1's note, unchanged: a cold note starts from zero and at full amplitude, a warm one keeps the phases and the level
 * it had (h1's env test is the caller's: a retrigger carries the sounding level in) */
static void urchin_note(h1_voice_t *v, const void *par, const h1_blk_t *b)
{
    (void)par;
    (void)b;
    if (v->env < 0.001f) {
        v->ph[0] = v->ph[1] = v->ph[2] = v->ph[3] = 0.0f;
        v->s[0] = v->s[1] = v->s[2] = v->s[3] = 0.0f;
        v->s[4] = 1.0f;
    }
}

/* One block of the loop: h1's locals, and the block's constants, in one place so a loop is the arithmetic alone. Each
 * loop inlines into render, so the struct itself is gone in the code the compiler makes. */
typedef struct {
    f32 *out;
    f32 pc, pa, pb, pd;          /* the four phases, h1's ph[0..3] */
    f32 za, zb, zo;              /* the modulators' feedback and CHAOS's carrier feedback, s[1..3] */
    f32 I, amp;                  /* the index and the amplitude, both ramped across the block, s[0] and s[4] */
    f32 dI, damp;                /* their steps */
    f32 wa, wb, fb;              /* the modulators' weights and the feedback depth */
    f32 dc, da, db, dd;          /* the four phases' steps */
} u_loop_t;

/* the block's first pass: the two modulators and their crossfade, into out[] (the output buffer, not a scratch one).
 * h1's sum is a rounded binary32 before the index multiplies it, so a sum stored and reloaded is the sum held in a
 * register: the carrier loops' out[i] * I is h1's (wa * ma + wb * mb) * I, bit for bit. The feedback's recurrence
 * depends only on the modulator phases and its own state, and a carrier reads the modulators but never writes them, so
 * two passes in place are h1's one loop. */
static __attribute__((noinline)) void u_mods(u_loop_t *L)
{
    f32 *restrict out = L->out;
    f32 pa = L->pa, pb = L->pb, za = L->za, zb = L->zb;
    const f32 wa = L->wa, wb = L->wb, fb = L->fb, da = L->da, db = L->db;
    for (int i = 0; i < H1_CTRL; i++) {
        f32 ma = qsin_fold(pa + fb * za), mb = qsin_fold(pb + fb * zb);
        za = 0.5f * (za + ma);
        zb = 0.5f * (zb + mb);
        out[i] = wa * ma + wb * mb;
        pa += da; if (pa >= 1.0f) pa -= 1.0f;
        pb += db; if (pb >= 1.0f) pb -= 1.0f;
    }
    L->pa = pa; L->pb = pb; L->za = za; L->zb = zb;
}

/* wiring 0, one carrier: KEYS and BASS */
static inline __attribute__((always_inline)) void u_m0(u_loop_t *L)
{
    f32 *restrict out = L->out;
    f32 pc = L->pc, I = L->I, amp = L->amp;
    const f32 dI = L->dI, damp = L->damp, dc = L->dc;
    for (int i = 0; i < H1_CTRL; i += 2)
        for (int j = i; j < i + 2; j++) {
            f32 mod = out[j] * I, o;
            o = tsin(pc + mod);
            out[j] = o * amp;
            I += dI;
            amp += damp;
            pc += dc; if (pc >= 1.0f) pc -= 1.0f;
        }
    h1_turns(&L->pd, L->dd);                     /* (not played: it moves on all the same) */
    L->pc = pc; L->I = I; L->amp = amp;
}

/* wiring 1, two carriers a whisker apart (pc, pd), one index: BELL, GLASS and BRASS */
static inline __attribute__((always_inline)) void u_m1(u_loop_t *L)
{
    f32 *restrict out = L->out;
    f32 pc = L->pc, pd = L->pd, I = L->I, amp = L->amp;
    const f32 dI = L->dI, damp = L->damp, dc = L->dc, dd = L->dd;
    for (int i = 0; i < H1_CTRL; i += 2)
        for (int j = i; j < i + 2; j++) {
            f32 mod = out[j] * I, o;
            o = 0.5f * (tsin(pc + mod) + tsin(pd + mod));
            out[j] = o * amp;
            I += dI;
            amp += damp;
            pc += dc; if (pc >= 1.0f) pc -= 1.0f;
            pd += dd; if (pd >= 1.0f) pd -= 1.0f;
        }
    L->pc = pc; L->pd = pd; L->I = I; L->amp = amp;
}

/* wiring 2, the organ stack: three sines a sample, ORGAN */
static inline __attribute__((always_inline)) void u_m2(u_loop_t *L)
{
    f32 *restrict out = L->out;
    f32 pc = L->pc, I = L->I, amp = L->amp;
    const f32 dI = L->dI, damp = L->damp, dc = L->dc;
    for (int i = 0; i < H1_CTRL; i += 2)
        for (int j = i; j < i + 2; j++) {
            f32 mod = out[j] * I, o;
            /* the first carrier's fold: pc in [0,1) and |mod| <= 1.6 -- the index's ceiling is the largest idx any of
             * URCHIN's algorithms has (CHAOS's 1.00, kept as I across a warm algorithm change) x ks <= 1.6 x an envelope
             * and velocity of at most 1, and |wa*ma + wb*mb| <= 1 -- so pc + 0.3f * mod is in [-0.48, 1.48). The other
             * two carriers take 2*pc and 4*pc, which leave [-0.5, 1.5) and keep h1's fold */
            o = 0.5f * qsin_fold(pc + 0.3f * mod) + 0.32f * tsin(2.0f * pc + mod) + 0.2f * tsin(4.0f * pc + mod);
            out[j] = o * amp;
            I += dI;
            amp += damp;
            pc += dc; if (pc >= 1.0f) pc -= 1.0f;
        }
    h1_turns(&L->pd, L->dd);                     /* (not played: it moves on all the same) */
    L->pc = pc; L->I = I; L->amp = amp;
}

/* wiring 3, the carrier rung through a second one: METAL */
static inline __attribute__((always_inline)) void u_m3(u_loop_t *L)
{
    f32 *restrict out = L->out;
    f32 pc = L->pc, pd = L->pd, I = L->I, amp = L->amp;
    const f32 dI = L->dI, damp = L->damp, dc = L->dc, dd = L->dd;
    for (int i = 0; i < H1_CTRL; i += 2)
        for (int j = i; j < i + 2; j++) {
            f32 mod = out[j] * I, o;
            o = 1.4f * tsin(pc + mod) * (0.35f + 0.65f * qsin_fold(pd));
            out[j] = o * amp;
            I += dI;
            amp += damp;
            pc += dc; if (pc >= 1.0f) pc -= 1.0f;
            pd += dd; if (pd >= 1.0f) pd -= 1.0f;
        }
    L->pc = pc; L->pd = pd; L->I = I; L->amp = amp;
}

/* wiring 4, carrier feedback and the pitch's wobble: CHAOS */
static inline __attribute__((always_inline)) void u_m4(u_loop_t *L)
{
    f32 *restrict out = L->out;
    f32 pc = L->pc, zo = L->zo, I = L->I, amp = L->amp;
    const f32 dI = L->dI, damp = L->damp, dc = L->dc;
    for (int i = 0; i < H1_CTRL; i += 2)
        for (int j = i; j < i + 2; j++) {
            f32 mod = out[j] * I, o;
            o = tsin(pc + mod + 0.22f * zo * (0.3f + I));
            zo = 0.5f * (zo + o);
            out[j] = o * amp;
            I += dI;
            amp += damp;
            pc += dc; if (pc >= 1.0f) pc -= 1.0f;
        }
    h1_turns(&L->pd, L->dd);                     /* (not played: it moves on all the same) */
    L->pc = pc; L->zo = zo; L->I = I; L->amp = amp;
}

/* THE CONTRACT, and why the constant is safe: render is only ever called for a whole control block -- H1_CTRL frames
 * (h1_eng.h: the adapter serves eng_run's shorter calls from the voice's own buffer and never calls a short block; the
 * gate and the drivers call H1_CTRL too, and tests/host/h1_render_n_test.py checks every call site in the tree). So
 * the block's length is 32 at compile time: the loops take the constant, and the two steps take 1/32, which is exact
 * (a power of two), so * (1.0f / 32.0f) is h1's / (f32)n bit for bit. */
_Static_assert(H1_CTRL == 32, "URCHIN's ramp steps are 1.0f / 32.0f: the block is H1_CTRL frames");

static void urchin_render(h1_voice_t *v, const void *par, const h1_blk_t *b, f32 *restrict out, int n)
{
    const urchin_par_t *D = par;
    const urchin_algo_t *a = &UA[b->algo];
    f32 pitch = v->pitch + b->bend, f, dc, da, db, dd, ks;
    f32 menv, I = v->s[0], I1, dI, amp = v->s[4], amp1, damp;
    int mode = a->mode;
    u_loop_t L;

    (void)n;                                     /* (H1_CTRL: the contract above -- the loops take the constant) */

    /* The pitch's two steps kept between blocks, in the four floats h1's voice has left (s[5..8]: s[0..4] are I, za,
     * zb, zo and the amplitude). Two keys, not one: ks follows the pitch before CHAOS's wobble and f the pitch after
     * it, so a shared key would give CHAOS either the ks of the pitch it was at before the wobble or the f of the one
     * it left -- CHAOS would go flat. Zero is the sentinel: a pitch of exactly 0.0f is worked out every block instead
     * of hit, which is the same bits as the hit would be. ks and f are functions of the pitch alone. */
    if (v->s[5] == pitch && v->s[5] != 0.0f) {
        ks = v->s[6];
    } else {
        ks = clampf(qm_exp2_fine((60.0f - pitch) * (1.0f / 24.0f)), 0.3f, 1.6f);
        v->s[5] = pitch;
        v->s[6] = ks;
    }
    if (mode == 4)                               /* CHAOS never plays it straight */
        pitch += 0.35f * qsin_any(v->age * (3.0f + 5.0f * v->r1)) * v->r2;
    if (v->s[7] == pitch && v->s[7] != 0.0f) {
        f = v->s[8];
    } else {
        f = mtof(pitch);
        v->s[7] = pitch;
        v->s[8] = f;
    }
    dc = minf(f * a->crat * b->isr, 0.45f);
    da = minf(f * D->ra * b->isr, 0.45f);
    db = minf(f * D->rb * b->isr, 0.45f);
    dd = minf(dc * (mode == 3 ? 3.53f : 1.0035f), 0.45f);

    menv = D->floor + (1.0f - D->floor) * qm_exp2_fine(-v->age * D->mrate * 1.4427f);
    if (a->matt > 0.0f)
        menv *= 0.25f + 0.75f * sat(v->age / a->matt);
    I1 = D->index * ks * menv * VEL_FM(v);        /* (played softer, less bright) */
    dI = (I1 - I) * (1.0f / 32.0f);
    amp1 = a->adec > 0.0f ? qm_exp2_fine(-v->age * a->adec * D->along * (0.5f + 0.5f / ks)) : 1.0f;
    damp = (amp1 - amp) * (1.0f / 32.0f);

    L.out = out;
    L.pc = v->ph[0]; L.pa = v->ph[1]; L.pb = v->ph[2]; L.pd = v->ph[3];
    L.za = v->s[1]; L.zb = v->s[2]; L.zo = mode == 4 ? v->s[3] : 0.0f;
    L.I = I; L.amp = amp;
    L.dI = dI; L.damp = damp;
    L.wa = 1.0f - D->wb; L.wb = D->wb; L.fb = D->fb;
    L.dc = dc; L.da = da; L.db = db; L.dd = dd;
    u_mods(&L);                                  /* pass 1: the modulators; pass 2: the carriers, in place */
    switch (mode) {
    case 1: u_m1(&L); break;
    case 2: u_m2(&L); break;
    case 3: u_m3(&L); break;
    case 4: u_m4(&L); break;
    default: u_m0(&L); break;
    }
    v->ph[0] = L.pc; v->ph[1] = L.pa; v->ph[2] = L.pb; v->ph[3] = L.pd;
    v->s[0] = L.I; v->s[1] = L.za; v->s[2] = L.zb;
    if (mode == 4)
        v->s[3] = L.zo;                          /* (CHAOS's alone: in wirings 0-3 h1's is the value it was) */
    v->s[4] = L.amp;
}

static const uint8_t URCHIN_HIDX[H1_NALGO] = {0, 1, 2, 3, 4, 5, 6, 7};
static const f32 URCHIN_GAIN[H1_NALGO] = {1.000f, 1.122f, 0.891f, 1.122f, 1.413f, 1.189f, 1.189f, 1.000f, 0.000f};

NAMES_H(URCHIN_ALGO, 8, "keys", "bell", "bass", "brass", "organ", "glass", "metal", "chaos");
const h1_inst_t h1_urchin = {
    NM(urchin),
    {NM(ratio), NM(depth), NM(fuzz), NM(tail)},
    URCHIN_ALGO, 0,
    8, {20, 45, 8, 45}, URCHIN_HIDX,
    0.26f, URCHIN_GAIN,
    sizeof(urchin_par_t), -1, -1, -1,
    0.0f,
    0, 0, 0,
    urchin_block, urchin_note, urchin_render,
};
