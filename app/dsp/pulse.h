/* SPDX-License-Identifier: MPL-2.0 */
/* The pulse, the engine (EG_PULSE): one oscillator, written fresh for the FM-1. This is round 1's shipped rung,
 * pulse/naive, moved here so the engine and the spike ladder
 * (app/dsp/spike/pulse.h, which builds pulse/ref and pulse/int on this state) share one source (spec
 * docs/superpowers/specs/2026-11-17-pm-pulse-landing-design.md §5.6).
 *
 *   w   E1 width: 0.5 (a square) down to 0.05 (narrow): w = 0.5 - 0.45*e1. PWM is the track's LFO on E1.
 *   out = pulse(p, w) - (2w - 1)      the mean taken off analytically, so no DC blocker is needed
 * The voice's own SVF and filter envelope are its subtractive part.
 *
 * The pad (pulse_pad_t, docs/superpowers/specs/2026-11-18-pulse-pad-design.md): E2 detune, E3 voices (a stack of 1..7),
 * the stack scaled by 1/sqrt n; X1 osc 2 and X2 osc 3 at their own intervals (each at the stack's level, detuned
 * +-E2/2 against osc 1: a chord from one key; X2's last entry a noise at -12 dB), X3 ring (osc 2 times osc 1's sign:
 * the XOR of two pulses), X4 saw (every oscillator morphed to a rising saw, naive). The voice is mono: E4 spread is
 * each voice's own place in the image (pulse_note_pan, added to the track's pan by the voice path), not a stereo
 * voice (the true stereo voice was not told from it, and cost two filters a voice).
 * With every new knob at 0 it is osc 1 alone, the samples of pulse_run (the rung the bench and the spikes run); osc 1 is
 * the stack's centre and keeps pulse_t's phase, so no knob breaks its wave.
 *
 * No libm, no FMA, no 64-bit multiply in a run loop; no exp or log at all. */
#pragma once
#include <stdint.h>
#include "fastmath.h"

typedef struct {
    union {
        struct { float p; } f;                   /* the phase in turns (pulse/ref) */
        struct { uint32_t p; } i;                /* 2^32 a turn (the int rungs) */
    } ph;
    float inc;                                   /* turns a sample */
    uint32_t inc_i;                              /* the same, an integer phase's */
    float w;                                     /* the width */
    uint32_t wi;                                 /* the width, as a phase threshold */
    float mean;                                  /* 2w - 1: what the pulse's own mean is, taken off */
    float idt;                                   /* 1 / inc: the residuals' scale, so a run divides nothing */
} pulse_t;

#define PULSE_W_MIN 0.05f
#define PULSE_W_MAX 0.5f

static inline float pulse_w_of(float e1)          /* E1 to the width */
{
    float w = PULSE_W_MAX - (PULSE_W_MAX - PULSE_W_MIN) * e1;
    return w < PULSE_W_MIN ? PULSE_W_MIN : w > PULSE_W_MAX ? PULSE_W_MAX : w;
}

static inline void pulse_note(pulse_t *z, float vel)
{
    (void)vel;                                   /* (a pulse has no velocity of its own: the amp envelope takes it) */
    (void)z;                                     /* (the phase runs on: a reset would be an edge with no residual - a
                                                  * click on every mono retrigger - and a new block is zero already) */
}

/* the control rate: the width, and the increments. Nothing else to do: no exp, no log, no table. */
static inline void pulse_width(pulse_t *z, float e1)
{
    z->w = pulse_w_of(e1);
    z->mean = z->w + z->w - 1.0f;
    z->wi = (uint32_t)(z->w * 4294967296.0f);
}
static inline void pulse_step(pulse_t *z, float hz)
{
    float dc = hz * (1.0f / 44100.0f);
    if (dc > 0.45f)
        dc = 0.45f;
    z->inc = dc;
    z->inc_i = (uint32_t)(dc * 4294967296.0f);
    z->idt = z->inc_i ? 1.0f / (float)z->inc_i : 0.0f;
}
static inline void pulse_ctl(pulse_t *z, float e1, float hz)
{
    pulse_width(z, e1);
    pulse_step(z, hz);
}

/* pulse/naive's run loop, the one that ships: no band-limiting (round 1: not told from pulse/int in ten blind pairs) */
static inline void pulse_run(pulse_t *z, float *out, int m)
{
    int i;
    const uint32_t inc = z->inc_i, wi = z->wi;
    uint32_t p = z->ph.i.p;
    for (i = 0; i < m; i++) {
        out[i] = (p < wi ? 1.0f : -1.0f) - z->mean;
        p += inc;
    }
    z->ph.i.p = p;
}

/* ---------------------------------------------------------------- the pad --- */
#define PULSE_NSTACK 7                           /* E3: 1..7 voices */
#define PULSE_NOSC 9                             /* the stack, osc 2, osc 3 */
#define PULSE_DETUNE_CENTS 50.0f                 /* E2 at 127: the stack spans +-50 cents */
#define PULSE_IV_N 50                            /* X1: 0 off, 1..49 = -24..+24 semitones (25: 0) */
#define PULSE_IV3_N 51                           /* X2: the same, then 50 = noise */
#define PULSE_IV_NOISE 50
extern const char *const PULSE_IV_NAME[PULSE_IV3_N];   /* "off", "-24".."+24", "noise" (synth.c) */
#define PULSE_O2 7                               /* osc 2's and osc 3's places in pulse_pad_t's arrays */
#define PULSE_O3 8

static const float PULSE_SEMI[49] = {   /* 2^(k/12), k = -24..24 */
    0.25f, 0.264865774f, 0.280615512f, 0.297301779f, 0.314980262f, 0.333709964f, 0.353553391f, 0.374576769f,
    0.396850263f, 0.420448208f, 0.445449359f, 0.471937156f, 0.5f, 0.529731547f, 0.561231024f, 0.594603558f,
    0.629960525f, 0.667419927f, 0.707106781f, 0.749153538f, 0.793700526f, 0.840896415f, 0.890898718f, 0.943874313f,
    1.0f, 1.05946309f, 1.12246205f, 1.18920712f, 1.25992105f, 1.33483985f, 1.41421356f, 1.49830708f, 1.58740105f,
    1.68179283f, 1.78179744f, 1.88774863f, 2.0f, 2.11892619f, 2.2449241f, 2.37841423f, 2.5198421f, 2.66967971f,
    2.82842712f, 2.99661415f, 3.1748021f, 3.36358566f, 3.56359487f, 3.77549725f, 4.0f};

/* an oscillator's levels at its gain g, X4 at a: its pulse g (1 - a) (+-1 - mean), high and low, and its saw's scale
 * g a 2^-31 */
typedef struct {
    float hi, lo, as;
#ifdef PLAT_HOST
    float gl;                                    /* (the band-limited rung's: g) */
#endif
} pulse_lv_t;
typedef struct {
    pulse_t z;                                   /* osc 1: pulse_run's state */
    uint32_t p[PULSE_NOSC], inc[PULSE_NOSC];     /* [0] osc 1 (the phase kept in z between runs); 1..6 the
                                                  * stack; 7 osc 2; 8 osc 3 */
    pulse_lv_t lv[2];                            /* the stack's levels; osc 2's and osc 3's */
    float rt[4];                                 /* osc 2 ringed: its level by the two pulses, bit 1 osc 1's, bit 0 its own */
    float ring, saw;                             /* X3, X4 as 0..1 */
    uint32_t nz;                                 /* the noise's state */
    uint16_t live;                               /* bit i: oscillator i seeded in this block */
    uint8_t n, o2, o3;                           /* the stack's size 1..7; the X1, X2 bytes */
    uint8_t ringed;                              /* osc 2 sounds through the ring: X1 and X3 both up; 2: with osc 1 alone
                                                  * before it and no saw, whose level rt[] then holds too */
    uint8_t plain;                               /* osc 1 alone, a pulse: none of the fields below it is read */
    uint8_t k, o[PULSE_NOSC];                    /* the oscillators without the ring, by place, in their order: the stack,
                                                  * osc 2 unless ringed, osc 3 unless noise or after a ringed osc 2 */
    uint8_t blep;                                /* (the host's: the saw band-limited, render_par --saw-blep) */
} pulse_pad_t;

/* 2^(cents/1200) for |cents| <= 50: e^x's series to x^3 (x <= 0.029: the next term is 3e-8, ~0.00005 cent) */
static inline float pulse_cents_ratio(float cents)
{
    const float x = cents * (0.693147181f / 1200.0f);
    return 1.0f + x * (1.0f + x * (0.5f + x * (1.0f / 6.0f)));
}

/* the stack's places in [-1, 1] for each size n, from PULSE_PLACE_AT(n): osc 1 at 0, the others in +- pairs evenly out to
 * +-1; an even n's odd one at +1 (the pairs then at +-1/(m+1) .. +-m/(m+1), so the positive side stays evenly spaced).
 * Order: +, -, +, -, .. */
#define PULSE_3RD (1.0f / 3.0f)
static const float PULSE_PLACE[PULSE_NSTACK * (PULSE_NSTACK + 1) / 2] = {
    0.0f,
    0.0f, 1.0f,
    0.0f, 1.0f, -1.0f,
    0.0f, 0.5f, -0.5f, 1.0f,
    0.0f, 0.5f, -0.5f, 1.0f, -1.0f,
    0.0f, PULSE_3RD, -PULSE_3RD, 2.0f * PULSE_3RD, -2.0f * PULSE_3RD, 1.0f,
    0.0f, PULSE_3RD, -PULSE_3RD, 2.0f * PULSE_3RD, -2.0f * PULSE_3RD, 1.0f, -1.0f};
#define PULSE_PLACE_AT(n) (&PULSE_PLACE[(n) * ((n) - 1) / 2])

/* E4 spread: a voice's place in the image, -1..1, from the raw knob (0..127) and the voice's slot: the slots in turn
 * left, right, half left, half right, as a chord's notes take them (the blind round's per-note pan). The voice path adds
 * it to the track's pan and clamps the sum, as the hybrid's key pan (hybrid.h hyb_key_pan): one pan of the whole mono
 * voice. A single note sits at its slot's place too */
static inline float pulse_note_pan(int vi, int spread)
{
    static const float PLACE[4] = {-1.0f, 1.0f, -0.5f, 0.5f};
    return PLACE[vi & 3] * (float)spread * (1.0f / 127.0f);
}

/* the cap: a voice's cost estimated from its knobs, in tenths of
 * a device tick a sample, and the budget the pulse's sounding voices share. Fitted on unit 2 (BT audio on, 936757c):
 * the engine's bench (an added oscillator 1.1, the saw 0.65 an oscillator, the ring 2.8, the noise 1.3) on a voice of
 * 15; sixteen reed (cost 150) ran at a slowest block of 45.5 %, sixteen of the fullest pad (325) at 80.7 %, so a
 * voice-tenth is ~0.0126 % of a block over ~15.3 %, and 4910 keeps the pulse's own worst near 77 % (the line 79, less
 * the ~2 points layout moves): fifteen of the fullest pad, sixteen of everything lighter (unison 7, a supersaw) */
#define PULSE_BUDGET 4910
static inline int pulse_voice_cost(int e3, int x1, int x2, int x3, int x4)
{
    const int osc = e3 + 1 + (x1 ? 1 : 0) + (x2 && x2 != PULSE_IV_NOISE ? 1 : 0);
    return 150 + 11 * (osc - 1) + (x4 ? (65 * osc + 5) / 10 : 0) + (x3 && x1 ? 28 : 0) + (x2 == PULSE_IV_NOISE ? 13 : 0);
}

static const float PULSE_STACK_GAIN[PULSE_NSTACK] = {1.0f, 0.707106781f, 0.577350269f, 0.5f, 0.447213595f,
                                                     0.408248290f, 0.377964473f};   /* 1/sqrt n */

#define PULSE_INC_TOP ((uint32_t)(0.4499f * 4294967296.0f))   /* a step this long is at the cap, or as good as */
static inline uint32_t pulse_inc_of(float turns)  /* turns a sample to a phase step, capped as pulse_ctl caps it */
{
    if (turns > 0.45f)
        turns = 0.45f;
    return (uint32_t)(turns * 4294967296.0f);
}

static inline const pulse_lv_t *pulse_lv_of(const pulse_pad_t *g, int i) { return &g->lv[i >= PULSE_O2]; }
static inline void pulse_lv(pulse_lv_t *l, float gl, float a, float mean)
{
    const float g = gl * (1.0f - a);
    l->hi = g * (1.0f - mean);
    l->lo = g * (-1.0f - mean);
    l->as = gl * a * (1.0f / 2147483648.0f);
#ifdef PLAT_HOST
    l->gl = gl;
#endif
}
/* osc 2 with ring r > 0: its pulse s2 times (1 - r + r s1), s1 osc 1's sign, less the product's own mean ((1 - r) m +
 * r m^2: two pulses of one width, their phases unrelated), at 1 - a with the saw: the four (s1, s2) values */
static inline __attribute__((noinline)) void pulse_ring_lv(float *rt, float r, float a, float mean)
{
    const float a0 = 1.0f - r, c = a0 * mean + r * mean * mean, g = 1.0f - a;
    int k;
    for (k = 0; k < 4; k++) {
        const float s1 = k & 2 ? 1.0f : -1.0f, s2 = k & 1 ? 1.0f : -1.0f;
        rt[k] = g * (s2 * (a0 + r * s1) - c);
    }
}
/* oscillator i's step from its pitch before the detune, and its seeded phase where it first sounds in this block */
static inline __attribute__((noinline)) void pulse_tune(pulse_pad_t *g, int i, float turns, float cents)
{
    g->inc[i] = pulse_inc_of(turns * pulse_cents_ratio(cents));
    if (!(g->live >> i & 1u)) {
        g->p[i] = (uint32_t)i * 0x9E3779B9u;
        g->live |= (uint16_t)(1u << i);
    }
}
/* the control rate, by what moves it. The width, the X page and the voices' count: the levels, and which oscillators sound.
 * e: c.e[0..3] (0..1, the LFO in: E2 moves with it); ex: c.ex[0..7], the bytes (E3's voices, the X page: a lock moves them,
 * an LFO does not, as PM's ratio). E4 is the voice path's (pulse_note_pan), not the engine's */
static inline void pulse_pad_lvs(pulse_pad_t *g, const float *e, const float *ex)
{
    int n, i;
    pulse_width(&g->z, e[0]);
    n = (int)ex[2] + 1;
    n = n < 1 ? 1 : n > PULSE_NSTACK ? PULSE_NSTACK : n;
    g->n = (uint8_t)n;
    g->o2 = (uint8_t)(ex[4] < (float)PULSE_IV_N ? ex[4] : 0.0f);
    g->o3 = (uint8_t)(ex[5] < (float)PULSE_IV3_N ? ex[5] : 0.0f);
    g->ring = ex[6] * (1.0f / 127.0f);
    g->saw = ex[7] * (1.0f / 127.0f);
    pulse_lv(&g->lv[0], PULSE_STACK_GAIN[n - 1], g->saw, g->z.mean);
    g->plain = (uint8_t)(n == 1 && !g->o2 && !g->o3 && g->saw <= 0.0f);
    if (g->plain)
        return;
    pulse_lv(&g->lv[1], 1.0f, g->saw, g->z.mean);
    g->ringed = (uint8_t)(g->o2 && g->ring > 0.0f);
    if (g->ringed)
        pulse_ring_lv(g->rt, g->ring, g->saw, g->z.mean);
    for (i = 0; i < n; i++)
        g->o[i] = (uint8_t)i;
    if (!g->ringed) {                            /* (after a ringed osc 2, osc 3 is a pass of its own) */
        if (g->o2)
            g->o[n++] = PULSE_O2;
        if (g->o3 && g->o3 != PULSE_IV_NOISE)
            g->o[n++] = PULSE_O3;
    }
    g->k = (uint8_t)n;
    if (g->ringed && n == 1 && g->saw <= 0.0f) { /* (osc 1 and the ring in one pass) */
        g->ringed = 2;
        g->rt[0] = g->lv[0].lo + g->rt[0];
        g->rt[1] = g->lv[0].lo + g->rt[1];
        g->rt[2] = g->lv[0].hi + g->rt[2];
        g->rt[3] = g->lv[0].hi + g->rt[3];
    }
}
/* the pitch and the detune (E2): each oscillator's step, those pulse_pad_lvs found to sound */
static inline void pulse_pad_tune(pulse_pad_t *g, const float *e, float hz)
{
    const float *s;
    float d;
    int i;
    pulse_step(&g->z, hz);
    g->inc[0] = g->z.inc_i;
    if (g->plain)
        return;
    d = PULSE_DETUNE_CENTS * e[1] * e[1];
    s = PULSE_PLACE_AT(g->n);
    for (i = 1; i < g->n; i++)
        pulse_tune(g, i, g->z.inc, s[i] * d);
    if (g->o2 && g->o2 != PULSE_IV_NOISE)        /* osc 2 + d/2, osc 3 - d/2 */
        pulse_tune(g, PULSE_O2, g->z.inc * PULSE_SEMI[g->o2 - 1], 0.5f * d);
    if (g->o3 && g->o3 != PULSE_IV_NOISE)
        pulse_tune(g, PULSE_O3, g->z.inc * PULSE_SEMI[g->o3 - 1], -0.5f * d);
}
/* both */
static inline void pulse_pad_ctl(pulse_pad_t *g, const float *e, const float *ex, float hz)
{
    pulse_pad_lvs(g, e, ex);
    pulse_pad_tune(g, e, hz);
}

#ifdef PLAT_HOST
/* the saw's wrap, band-limited (the host's switch only: the blind pair's other rung, spec §7.2): the integer PolyBLEP
 * residual at p = 0, the curve drumline.c's x_blep and spike/pulse.h's pulse_blep_i use, restated here */
static inline float pulse_saw_blep_i(uint32_t p, uint32_t i, float idt)
{
    if (p < i) {
        float x = (float)p * idt;
        return x + x - x * x - 1.0f;
    }
    if (p > 0u - i) {
        float x = -(float)(0u - p) * idt;
        return x * x + x + x + 1.0f;
    }
    return 0.0f;
}
#endif
#define PULSE_AI static inline __attribute__((always_inline))
/* a pass is a function of its own: its loops hold the 16 registers alone, and a voice fetches the lines of its passes only */
#define PULSE_PASS static inline __attribute__((noinline))

/* The passes over the block, two samples a turn. Each takes the oscillators by their places (pulse_pad_t's arrays) and
 * the levels made at the control rate (pulse_lv_t); each keeps the order of sums the engine began with: with the saw an
 * oscillator joins its neighbour before the block, a pair at a time; without it each is added to the block in turn. A
 * phase runs as p - 2^31, signed: the saw's own value, and the pulse's test against the width as good.
 *
 * the oscillators as saws alone (X4 at 127: the pulse's levels are 0): two or three of them */
PULSE_AI float pulse_saw_at(uint32_t *p, uint32_t inc, float as)
{
    const float x = as * (float)(int32_t)*p;
    *p += inc;
    return x;
}
PULSE_AI void pulse_pass_saws(pulse_pad_t *g, int a, int b, int c, float *xl, int m, const int first, const int n)
{
    uint32_t p = g->p[a] ^ 0x80000000u, q = g->p[b] ^ 0x80000000u, r = n > 2 ? g->p[c] ^ 0x80000000u : 0u;
    const uint32_t ip = g->inc[a], iq = g->inc[b], ir = n > 2 ? g->inc[c] : 0u;
    const float sp = pulse_lv_of(g, a)->as, sq = pulse_lv_of(g, b)->as, sr = n > 2 ? pulse_lv_of(g, c)->as : 0.0f;
    float x;
    int j;
#define PULSE_SAWS(to) do { \
        x = pulse_saw_at(&p, ip, sp); \
        x += pulse_saw_at(&q, iq, sq); \
        if (!first) \
            x = (to) + x; \
        if (n > 2) \
            x += pulse_saw_at(&r, ir, sr); \
        (to) = x; \
    } while (0)
    for (j = m >> 1; j > 0; j--) {
        PULSE_SAWS(xl[0]);
        PULSE_SAWS(xl[1]);
        xl += 2;
    }
    if (m & 1)                                   /* (after the loop: with a way out between the two samples the compiler
                                                  * keeps two phases an oscillator and reloads them) */
        PULSE_SAWS(xl[0]);
#undef PULSE_SAWS
    g->p[a] = p ^ 0x80000000u;
    g->p[b] = q ^ 0x80000000u;
    if (n > 2)
        g->p[c] = r ^ 0x80000000u;
}
PULSE_PASS void pulse_saws2(pulse_pad_t *g, int a, int b, float *xl, int m)
{
    pulse_pass_saws(g, a, b, 0, xl, m, 1, 2);
}
PULSE_PASS void pulse_saws2_add(pulse_pad_t *g, int a, int b, float *xl, int m)
{
    pulse_pass_saws(g, a, b, 0, xl, m, 0, 2);
}
PULSE_PASS void pulse_saws3(pulse_pad_t *g, int a, int b, int c, float *xl, int m)
{
    pulse_pass_saws(g, a, b, c, xl, m, 1, 3);
}
PULSE_PASS void pulse_saws3_add(pulse_pad_t *g, int a, int b, int c, float *xl, int m)
{
    pulse_pass_saws(g, a, b, c, xl, m, 0, 3);
}
/* one or two oscillators, each its pulse's level and, with the saw, its saw */
PULSE_AI float pulse_at(uint32_t *p, uint32_t inc, int32_t wi, float hi, float lo, float as, const int saw)
{
    float x = (int32_t)*p < wi ? hi : lo;
    if (saw)
        x += as * (float)(int32_t)*p;
    *p += inc;
    return x;
}
PULSE_AI float pulse_join(float *xl, float x, float y, const int first, const int saw, const int n)
{
    if (n < 2)
        return first ? x : *xl + x;
    if (first)
        return x + y;
    return saw ? *xl + (x + y) : *xl + x + y;
}
PULSE_AI void pulse_pass(pulse_pad_t *g, int a, int b, float *xl, int m, const int first, const int saw, const int n)
{
    const pulse_lv_t *u = pulse_lv_of(g, a), *v = pulse_lv_of(g, b);
    uint32_t p = g->p[a] ^ 0x80000000u, q = n > 1 ? g->p[b] ^ 0x80000000u : 0u;
    const uint32_t ip = g->inc[a], iq = n > 1 ? g->inc[b] : 0u;
    const int32_t wi = (int32_t)(g->z.wi ^ 0x80000000u);
    const float hp = u->hi, lp = u->lo, sp = u->as, hq = v->hi, lq = v->lo, sq = v->as;
#define PULSE_PAIR(to) do { \
        const float x = pulse_at(&p, ip, wi, hp, lp, sp, saw), y = n > 1 ? pulse_at(&q, iq, wi, hq, lq, sq, saw) : 0.0f; \
        (to) = pulse_join(&(to), x, y, first, saw, n); \
    } while (0)
    for (; m > 0; m -= 2) {
        PULSE_PAIR(xl[0]);
        if (m == 1)                              /* (the way out here: the compiler reloads less than with a tail) */
            break;
        PULSE_PAIR(xl[1]);
        xl += 2;
    }
#undef PULSE_PAIR
    g->p[a] = p ^ 0x80000000u;
    if (n > 1)
        g->p[b] = q ^ 0x80000000u;
}
PULSE_PASS void pulse_mix1(pulse_pad_t *g, int a, float *xl, int m) { pulse_pass(g, a, a, xl, m, 1, 1, 1); }
PULSE_PASS void pulse_mix1_add(pulse_pad_t *g, int a, float *xl, int m) { pulse_pass(g, a, a, xl, m, 0, 1, 1); }
PULSE_PASS void pulse_mix2(pulse_pad_t *g, int a, int b, float *xl, int m) { pulse_pass(g, a, b, xl, m, 1, 1, 2); }
/* the commonest stack, three of one level: a pair and the third in one pass */
PULSE_PASS void pulse_mix3(pulse_pad_t *g, float *xl, int m)
{
    uint32_t p = g->p[0] ^ 0x80000000u, q = g->p[1] ^ 0x80000000u, r = g->p[2] ^ 0x80000000u;
    const uint32_t ip = g->inc[0], iq = g->inc[1], ir = g->inc[2];
    const int32_t wi = (int32_t)(g->z.wi ^ 0x80000000u);
    const float hi = g->lv[0].hi, lo = g->lv[0].lo, as = g->lv[0].as;
    for (; m > 0; m--) {
        float x = pulse_at(&p, ip, wi, hi, lo, as, 1);
        x += pulse_at(&q, iq, wi, hi, lo, as, 1);
        *xl++ = x + pulse_at(&r, ir, wi, hi, lo, as, 1);
    }
    g->p[0] = p ^ 0x80000000u;
    g->p[1] = q ^ 0x80000000u;
    g->p[2] = r ^ 0x80000000u;
}
PULSE_PASS void pulse_mix2_add(pulse_pad_t *g, int a, int b, float *xl, int m) { pulse_pass(g, a, b, xl, m, 0, 1, 2); }
/* the engine's plain voice, osc 1's pulse alone: four a turn */
PULSE_PASS void pulse_pls1(pulse_pad_t *g, float *xl, int m)
{
    const uint32_t wi = g->z.wi, inc = g->inc[0];
    const float hi = g->lv[0].hi, lo = g->lv[0].lo;
    uint32_t p = g->z.ph.i.p;
    int j;
#define PULSE_ONE(to) do { \
        (to) = p < wi ? hi : lo; \
        p += inc; \
    } while (0)
    for (j = m >> 2; j > 0; j--) {
        PULSE_ONE(xl[0]);
        PULSE_ONE(xl[1]);
        PULSE_ONE(xl[2]);
        PULSE_ONE(xl[3]);
        xl += 4;
    }
    for (j = m & 3; j > 0; j--) {
        PULSE_ONE(xl[0]);
        xl++;
    }
#undef PULSE_ONE
    g->z.ph.i.p = p;
}
PULSE_PASS void pulse_pls1_add(pulse_pad_t *g, int a, float *xl, int m) { pulse_pass(g, a, a, xl, m, 0, 0, 1); }
PULSE_PASS void pulse_pls2(pulse_pad_t *g, int a, int b, float *xl, int m) { pulse_pass(g, a, b, xl, m, 1, 0, 2); }
PULSE_PASS void pulse_pls2_add(pulse_pad_t *g, int a, int b, float *xl, int m) { pulse_pass(g, a, b, xl, m, 0, 0, 2); }
/* osc 2 ringed: a level of four by its own pulse and osc 1's (p1: osc 1's phase at the block's start), and its saw; alone:
 * osc 1's level is in the four, and the pass writes and moves osc 1 */
PULSE_AI void pulse_pass_ring(pulse_pad_t *g, uint32_t p1, float *xl, int m, const int saw, const int alone)
{
    const uint32_t wi = g->z.wi, inc = g->inc[PULSE_O2], inc1 = g->inc[0];
    const float r0 = g->rt[0], r1 = g->rt[1], r2 = g->rt[2], r3 = g->rt[3], as = g->lv[1].as;
    uint32_t p = g->p[PULSE_O2];
#define PULSE_RING(to) do { \
        float hi = r1, x = r0; \
        if (p1 < wi) \
            hi = r3, x = r2; \
        if (p < wi) \
            x = hi; \
        if (saw) \
            x += as * (float)(int32_t)(p ^ 0x80000000u); \
        (to) = alone ? x : (to) + x; \
        p += inc; \
        p1 += inc1; \
    } while (0)
    for (; m > 1; m -= 2) {
        PULSE_RING(xl[0]);
        PULSE_RING(xl[1]);
        xl += 2;
    }
    if (m > 0)
        PULSE_RING(xl[0]);
#undef PULSE_RING
    g->p[PULSE_O2] = p;
    if (alone)
        g->p[0] = p1;
}
PULSE_PASS void pulse_ring1(pulse_pad_t *g, float *xl, int m) { pulse_pass_ring(g, g->p[0], xl, m, 0, 1); }
PULSE_PASS void pulse_ring_add(pulse_pad_t *g, uint32_t p1, float *xl, int m) { pulse_pass_ring(g, p1, xl, m, 0, 0); }
PULSE_PASS void pulse_ring_saw_add(pulse_pad_t *g, uint32_t p1, float *xl, int m) { pulse_pass_ring(g, p1, xl, m, 1, 0); }
/* osc 3 as noise: a 32-bit LCG's signed value, at 0.25 */
PULSE_PASS void pulse_noise_add(pulse_pad_t *g, float *xl, int m)
{
    uint32_t q = g->nz;
    for (; m > 0; m--) {
        q = q * 1664525u + 1013904223u;
        *xl = *xl + (float)(int32_t)q * (0.25f / 2147483648.0f);
        xl++;
    }
    g->nz = q;
}
#ifdef PLAT_HOST
/* the band-limited saw's rung: the passes' own sums, a sample at a time, each saw less its wrap's residual (a ringed osc 2
 * and an osc 3 after it stay naive: no rung has them) */
static inline void pulse_pad_blep(pulse_pad_t *g, const uint8_t *o, int k, float *xl, int m)
{
    const uint32_t wi = g->z.wi;
    const float a = g->saw;
    int i, j, h;
    for (i = 0; i < k; i += 2)
        for (j = 0; j < m; j++) {
            float x = 0.0f;
            for (h = i; h < k && h < i + 2; h++) {
                const pulse_lv_t *l = pulse_lv_of(g, o[h]);
                const uint32_t p = g->p[o[h]], inc = g->inc[o[h]];
                const float t = (p < wi ? l->hi : l->lo) + l->as * (float)(int32_t)(p ^ 0x80000000u) -
                                l->gl * a * pulse_saw_blep_i(p, inc, inc ? 1.0f / (float)inc : 0.0f);
                x = h == i ? t : x + t;
                g->p[o[h]] = p + inc;
            }
            xl[j] = i ? xl[j] + x : x;
        }
}
#endif
/* the pad's run: the oscillators without the ring, then osc 2 ringed and osc 3 after it, then the noise */
static inline __attribute__((noinline)) void pulse_pad_all(pulse_pad_t *g, float *xl, int m)
{
    const uint32_t p1 = g->z.ph.i.p;
    const uint8_t *const o = g->o;
    const int k = g->k;
    int i;
    g->p[0] = p1;
#ifdef PLAT_HOST
    if (g->blep && g->saw > 0.0f) {
        pulse_pad_blep(g, o, k, xl, m);
    } else
#endif
    if (g->saw >= 1.0f && k > 1) {
        i = 2;
        if (k == 3)
            pulse_saws3(g, o[0], o[1], o[2], xl, m), i = 3;
        else
            pulse_saws2(g, o[0], o[1], xl, m);
        for (; k - i > 3 || k - i == 2; i += 2)
            pulse_saws2_add(g, o[i], o[i + 1], xl, m);
        if (i < k)
            pulse_saws3_add(g, o[i], o[i + 1], o[i + 2], xl, m);
    } else if (g->saw > 0.0f) {
        i = 2;
        if (k == 3 && g->n == 3)
            pulse_mix3(g, xl, m), i = 3;
        else if (k > 1)
            pulse_mix2(g, o[0], o[1], xl, m);
        else
            pulse_mix1(g, o[0], xl, m);
        for (; i + 1 < k; i += 2)
            pulse_mix2_add(g, o[i], o[i + 1], xl, m);
        if (i < k)
            pulse_mix1_add(g, o[i], xl, m);
    } else {
        if (k > 1)
            pulse_pls2(g, o[0], o[1], xl, m);
        else if (g->ringed == 2)
            pulse_ring1(g, xl, m);
        else                                     /* (osc 1 under the noise) */
            pulse_pls1(g, xl, m), g->p[0] = g->z.ph.i.p;
        for (i = 2; i + 1 < k; i += 2)
            pulse_pls2_add(g, o[i], o[i + 1], xl, m);
        if (i < k)
            pulse_pls1_add(g, o[i], xl, m);
    }
    g->z.ph.i.p = g->p[0];
    if (g->ringed) {
        const int o3 = g->o3 && g->o3 != PULSE_IV_NOISE;
        if (g->saw > 0.0f) {
            pulse_ring_saw_add(g, p1, xl, m);
            if (o3)
                pulse_mix1_add(g, PULSE_O3, xl, m);
        } else {
            if (g->ringed < 2)
                pulse_ring_add(g, p1, xl, m);
            if (o3)
                pulse_pls1_add(g, PULSE_O3, xl, m);
        }
    }
    if (g->o3 == PULSE_IV_NOISE)
        pulse_noise_add(g, xl, m);
}
/* the engine's run: mono */
static inline void pulse_pad_run(pulse_pad_t *g, float *xl, int m)
{
    if (g->plain)
        pulse_pls1(g, xl, m);
    else
        pulse_pad_all(g, xl, m);
}

/* ------------------------------------------- a released note in the tail pool (pulse_tail.h has what moves it) ---
 * The stack as one ramp and its jumps: between the jumps the sum of the oscillators only climbs by one step, so a sample is
 * an addition however many there are, and an oscillator costs a few instructions a call and a few at each of its jumps. At
 * 44,100 Hz a jump falls on a sample, as the voice's does, so the samples are the voice's; at half the rate it is shared out
 * between the two it lies between, the mean over a sample's time. Its levels and steps are the voice's own (pulse_pad_t) */
typedef struct {
    uint8_t full;                                /* it runs at 44,100 Hz: the filter is too open for half of that */
    uint8_t ftype, vi, kb_at;                    /* the voice's: its filter, its place in the image, voice_t kb_at */
    uint8_t spare[2], width;                     /* the image's width it had last from its own engine (where hyb_slot_t's is) */
    pulse_pad_t g;                               /* the note's, its phases half a sample of the run's back */
    float per[PULSE_NOSC];                       /* each oscillator's samples a turn, at 44,100 Hz */
    float slope;                                 /* the sum's climb a sample at 44,100 Hz */
    float a[6], f[4];                            /* the filter's coefficients and states. full: the voice's (flt_pass). half: a
                                                  * stage's gain and its last two outputs' factors, twice; those outputs, the
                                                  * last first, lp24's first stage's and the last stage's */
    float kq, res;                               /* its 1 / Q, and the resonance that was made from */
    float cut, oct, hz;                          /* the cutoff's octaves on their way; the octaves and the cutoff it is at */
    float fl, fv;                                /* its envelope's level; the velocity's part of the envelope's reach */
    float u;                                     /* its last input */
    float lvl, e, es;                            /* the amp envelope at the chunk's end; now; its step a sample of the run's */
    float rel;                                   /* the release that takes it on (a sub-block's multiplier) */
    float mid;                                   /* full: the sample between the slot's cur and nxt */
} pulse_slot_t;

/* a jump of h at sample x (before end) and every per after it, into d: whole (from the middle of the samples on), or shared
 * out. Out of line: at most calls no jump of an oscillator's falls in the run */
PULSE_PASS void pulse_slot_jumps(float *d, float x, float h, float per, float end, int half)
{
    if (!half) {
        do
            d[(int)(x + 0.5f)] += h;
        while ((x += per) < end);
        return;
    }
    do {
        const int n = (int)x;
        const float b = h * (x - (float)n);
        d[n] += h - b;
        d[n + 1] += b;
    } while ((x += per) < end);
}
/* m samples of the stack, the envelope on them (the filter comes after it: a release is slow beside a filter, so the two trade
 * places). t has room for four more. The sum starts from the phases at every call: no rounding stays in it, and a jump's
 * second half past the end is in the next call's start */
PULSE_PASS void pulse_slot_osc(pulse_slot_t *z, float *t, int m)
{
    pulse_pad_t *g = &z->g;
    const int k = g->plain ? 1 : g->k, half = !z->full;
    const float end = (float)m, rate = half ? 0.5f : 1.0f;
    const uint32_t on = (uint32_t)m << half;     /* (the steps of the phases, at 44,100 Hz) */
    float s = 0.0f, e, d, es;
    int i;
    for (i = 0; i <= m; i += 4)
        t[i] = t[i + 1] = t[i + 2] = t[i + 3] = 0.0f;
    for (i = 0; i < k; i++) {
        const int o = g->plain ? 0 : g->o[i];
        const pulse_lv_t *l = pulse_lv_of(g, o);
        const uint32_t p = g->p[o], wi = g->z.wi;
        const float per = z->per[o] * rate, at = per * (1.0f / 2147483648.0f), up = l->hi - l->lo;
        float x = (float)(int32_t)(~p >> 1) * at;
        g->p[o] = p + g->inc[o] * on;
        s += (p < wi ? l->hi : l->lo) + l->as * (float)(int32_t)(p ^ 0x80000000u);
        if (x < end)
            pulse_slot_jumps(t, x, up - l->as * 4294967296.0f, per, end, half);
        if (up > 0.0f) {
            x = (float)(int32_t)((wi - p - 1u) >> 1) * at;
            if (x < end)
                pulse_slot_jumps(t, x, -up, per, end, half);
        }
    }
    e = z->e;
    es = z->es;
    d = z->slope;
    if (half)
        d += d;
    s += 0.5f * d;
#define RAMP(i) do { \
        s += t[i]; \
        t[i] = s * e; \
        s += d; \
        e += es; \
    } while (0)
    i = (m + 1) >> 1;
    if (m & 1) {                                 /* (two samples a turn: an odd one is the first turn's second) */
        t--;
        goto odd;
    }
    if (i)
        do {
            RAMP(0);
odd:
            RAMP(1);
            t += 2;
        } while (--i);
#undef RAMP
    z->e = e;
}
/* a stage of the low-pass at half the rate, in place: the voice's poles, and one zero of its two, which half the rate brings
 * down to 11 kHz: with both the top would be dull, with none sharp. k its gain and its last two outputs' factors, f those
 * outputs, u the sample before t; returns t's last. lp24's two stages are a pass each: one loop of both, four samples a turn
 * as this one, is a tenth quicker and 370 B */
PULSE_PASS float pulse_slot_lp(const float *k, float *f, float u, float *restrict t, int m)
{
    const float g = k[0], c = k[1], d = k[2];
    float y = f[0], w = f[1], x;
#define LP_STEP(i, x, u, y, w) do { \
        x = t[i]; \
        w = g * (x + u) + c * y + d * w; \
        t[i] = w; \
    } while (0)
#pragma clang loop unroll(disable)
    for (; m > 3; m -= 4, t += 4) {
        LP_STEP(0, x, u, y, w);
        LP_STEP(1, u, x, w, y);
        LP_STEP(2, x, u, y, w);
        LP_STEP(3, u, x, w, y);
    }
#pragma clang loop unroll(disable)
    for (; m > 0; m--, t++) {
        LP_STEP(0, x, u, y, w);
        u = x;
        x = w, w = y, y = x;
    }
#undef LP_STEP
    f[0] = y;
    f[1] = w;
    return u;
}
