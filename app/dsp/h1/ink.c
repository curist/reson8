/* SPDX-License-Identifier: MIT */
/* The sound half of h1 c7734d9 core/inst_ink.c: INK, the lead, one voice a note, each sliding to its pitch and shaking
 * once it is there. Copyright (c) 2026 Jake Handy; MIT, app/dsp/h1/LICENSE. The picture (the scroll under the brush) is
 * not ported.
 * The adaptations (docs/upstream/SYNC.md, "h1"; docs/superpowers/plans/2026-12-12-h1-ink.md):
 * - h1's file-scope `I` is the caller's ink_par_t, and its file-scope `ink_last` -- where the next cold stroke starts --
 *   is the track's word, captured at each note's request (synth.c h1_note_stroke, travels in voice_t.h1_last) and
 *   handed here by seed at the note; note() reads it for a cold note and writes no track value.
 * - INK's filter is the track's (the design's §5): the state-variable filter is gone from render with the cutoff and Q
 *   that only fed it -- PRESS's 4.6 octaves, the key tracking and the bloom after the note -- and `lo = x` for every
 *   algorithm, as h1 gives FLUTE, WHISTLE and THEREMIN. PRESS offsets the track's cutoff instead (cut_knob, cut_span:
 *   synth.c voice_chunk); the bloom and the key tracking are the presets' filter envelope and TP_KTRK. The same cut is
 *   applied to the gate's reference (tests/host/h1_ref/patches/ink-filter.patch).
 * - ERHU's second filter (svf_set(&f2, 1250, 4) and the band-pass mix, the snakeskin) stays in the voice, s[6] and
 *   s[7] its two states (h1 passes &v->s[6] to the macro): it is the timbre, not the cutoff.
 * - h1's per-sample switch is a pass for the oscillator (the saw and the pulse are h1.c's) and one for the breath, the
 *   drive and DRY, ERHU's with its second filter; the three sines, whose breath is in the oscillator, or whose last
 *   sample bends the next, are a loop each.
 * - WHISTLE plays the note's pitch an octave up; THEREMIN slides 2.5x slower (its kslide) and reads its own last
 *   oscillator value; GLITCH's pitch only moves in jumps, its timer s[5] and its pitch s[4], its draws the voice's
 *   (rng_f on u[0], seeded from idx at the note). The slide (s[0]) and the vibrato (ph[1]) stay in the voice; TP_PORTA
 *   is the track's glide and composes with them.
 * Every sample is h1's render (2026-12-12-h1-ink.md's Task 1B). */
#include "h1_dsp.h"

/* the algorithms by h1's own numbers (X2's positions, the gate's and algo_gain's index) */
enum { INK_BRUSH, INK_REED, INK_FLUTE, INK_ERHU, INK_WHISTLE, INK_THEREMIN, INK_FUZZ, INK_GLITCH };

typedef struct {
    int algo;
    f32 kslide, shake, press, dry;
    f32 last;                    /* h1's ink_last: where a cold stroke starts (the track's word at this note) */
} ink_par_t;
_Static_assert(sizeof(ink_par_t) <= H1_PAR_MAX, "INK's parameters must fit the voice");

/* h1's block, with the knobs' consequences worked out: kslide from SLIDE (THEREMIN's 2.5x slower), the other three
 * straight through; all of it made of the knobs and the algorithm alone, so kept until one of them moves
 * (h1_blk_t.moved) */
static void ink_block(void *par, const h1_blk_t *b)
{
    ink_par_t *D = par;
    if (!b->moved)
        return;
    D->algo = b->algo;
    D->kslide = onepole_k(0.004f + 0.45f * b->k[0] * b->k[0] * (b->algo == INK_THEREMIN ? 2.5f : 1.0f),
                          b->sr / (f32)H1_CTRL);
    D->shake = b->k[1];
    D->press = b->k[2];
    D->dry = b->k[3];
}

/* the track's stroke's start, the clocks' third argument to seed: h1's ink_last, read by a cold note */
static void ink_seed(void *par, const f32 clk[H1_NCLK], f32 last)
{
    ink_par_t *D = par;
    (void)clk;
    D->last = last;
}

/* h1's note: a cold one starts a stroke where the last note was (the track's word, here the capture), and clears the
 * slide, the vibrato's phase and ERHU's second filter; a warm retrigger keeps them. s[5] (GLITCH's timer) starts at 0
 * every note. h1's final `ink_last = v->target` is the adapter's (h1_note_stroke), at the request. */
static void ink_note(h1_voice_t *v, const void *par, const h1_blk_t *b)
{
    const ink_par_t *D = par;
    (void)b;
    if (!v->u[0]) v->u[0] = 0x1B2C3D4Fu + v->idx * 6151u;
    if (v->env < 0.001f) {
        v->s[0] = D->last;                       /* a new stroke starts where the last note was */
        v->s[1] = v->s[2] = v->s[6] = v->s[7] = 0.0f;
        v->ph[1] = 0.0f;
    }
    v->s[5] = 0.0f;
}

/* What the oscillator, in out, goes through: the breath, the drive, ERHU's second filter (the snakeskin), DRY. The last
 * oscillator value is kept (s[9]: THEREMIN reads it) and so is hp (s[8]), as h1 does whatever the algorithm. */
static inline __attribute__((always_inline))
void ink_end(h1_voice_t *v, f32 *restrict out, f32 drive, f32 breath, f32 thin, f32 outg, int erhu, f32 isr)
{
    const f32 comp = 1.0f / (0.6f + 0.4f * drive);
    f32 hp = v->s[8], st[2] = {v->s[6], v->s[7]};
    uint32_t u = v->u[0];
    Svf f2;
    if (erhu)
        svf_set(&f2, 1250.0f, 4.0f, isr);
    v->s[9] = out[H1_CTRL - 1];
    for (int i = 0; i < H1_CTRL; i++) {
        const f32 nz = noise_s(&u);
        f32 x = softclip((out[i] + breath * nz * 1.5f) * drive) * comp;
        if (erhu) {
            f32 l2, bp;
            SVF_TICK(f2, st, x, l2, bp);
            (void)l2;
            x = x * 0.5f + bp * 0.9f;
        }
        hp += (x - hp) * 0.02f;                  /* DRY: the body goes out of it */
        out[i] = (x - hp * thin) * outg;
    }
    v->u[0] = u;
    v->s[8] = hp;
    if (erhu) {
        v->s[6] = st[0];
        v->s[7] = st[1];
    }
}

static inline __attribute__((always_inline))
void ink_tail(h1_voice_t *v, f32 *restrict out, f32 drive, f32 breath, f32 thin, f32 outg)
{
    ink_end(v, out, drive, breath, thin, outg, 0, 0.0f);
}
static __attribute__((noinline))
void ink_skin(h1_voice_t *v, f32 *restrict out, f32 drive, f32 breath, f32 thin, f32 outg, f32 isr)
{
    ink_end(v, out, drive, breath, thin, outg, 1, isr);
}

/* The sines' loops, each out of line (its registers its own) with its breath in it: h1's sample arithmetic, the state in locals (the design's §7.4 point 2) */
static __attribute__((noinline))
void ink_flute(h1_voice_t *v, f32 *restrict out, f32 pa, f32 d, f32 drive, f32 breath, f32 thin, f32 outg)
{
    const f32 comp = 1.0f / (0.6f + 0.4f * drive);
    f32 hp = v->s[8], x1 = v->s[9], s3 = v->s[3];
    for (int i = 0; i < H1_CTRL; i++) {
        f32 nz = noise_s(&v->u[0]);
        s3 += 0.28f * (nz - s3);                 /* breath is not hiss: its top comes off */
        nz = s3 * 2.2f;
        f32 x = tsin_oct(pa, 0.2f) + 0.25f * nz;
        x1 = x;
        x = softclip((x + breath * nz * 1.5f) * drive) * comp;
        hp += (x - hp) * 0.02f;
        out[i] = (x - hp * thin) * outg;
        pa += d; if (pa >= 1.0f) pa -= 1.0f;
    }
    v->ph[0] = pa;
    v->s[3] = s3;
    v->s[8] = hp;
    v->s[9] = x1;
}

static __attribute__((noinline))
void ink_whistle(h1_voice_t *v, f32 *restrict out, f32 pa, f32 d, f32 drive, f32 breath, f32 thin, f32 outg)
{
    const f32 comp = 1.0f / (0.6f + 0.4f * drive);
    f32 hp = v->s[8], x1 = v->s[9], s3 = v->s[3];
    for (int i = 0; i < H1_CTRL; i++) {
        f32 nz = noise_s(&v->u[0]);
        s3 += 0.28f * (nz - s3);
        nz = s3 * 2.2f;
        f32 x = tsin(pa) + 0.06f * nz;
        x1 = x;
        x = softclip((x + breath * nz * 1.5f) * drive) * comp;
        hp += (x - hp) * 0.02f;
        out[i] = (x - hp * thin) * outg;
        pa += d; if (pa >= 1.0f) pa -= 1.0f;
    }
    v->ph[0] = pa;
    v->s[3] = s3;
    v->s[8] = hp;
    v->s[9] = x1;
}

static __attribute__((noinline))
void ink_theremin(h1_voice_t *v, f32 *restrict out, f32 pa, f32 d, f32 drive, f32 breath, f32 thin, f32 outg)
{
    const f32 comp = 1.0f / (0.6f + 0.4f * drive);
    f32 hp = v->s[8], x1 = v->s[9];
    for (int i = 0; i < H1_CTRL; i++) {
        f32 nz = noise_s(&v->u[0]);
        f32 x = tsin(pa + 0.06f * x1);           /* the last sample bends this one: the tube's own feedback */
        x1 = x;
        x = softclip((x + breath * nz * 1.5f) * drive) * comp;
        hp += (x - hp) * 0.02f;
        out[i] = (x - hp * thin) * outg;
        pa += d; if (pa >= 1.0f) pa -= 1.0f;
    }
    v->ph[0] = pa;
    v->s[8] = hp;
    v->s[9] = x1;
}

/* h1's set-up once a call, then the algorithm's loop: the stroke's glide (s[0]), the vibrato's phase (ph[1]),
 * GLITCH's jumps, WHISTLE's octave, the phase step d and FUZZ's drive and thinness. The cutoff and its Q are the
 * track's (the filter cut), so nothing here makes one. */
static void ink_render(h1_voice_t *v, const void *par, const h1_blk_t *b, f32 *restrict out, int n)
{
    const ink_par_t *D = par;
    const int algo = D->algo;
    f32 dt = (f32)n * b->isr, pitch, vib, d, drive = 1.0f + 3.0f * D->press * D->press,
        breath = D->dry * D->dry * 0.5f, thin = D->dry * 0.75f;
    f32 pa = v->ph[0], outg = algo == INK_FUZZ ? 2.4f : 0.8f;

    v->s[0] += (v->pitch - v->s[0]) * D->kslide;
    v->ph[1] = fractf(v->ph[1] + (5.2f + 1.5f * D->shake + (algo == INK_ERHU ? 0.8f : 0.0f)) * dt);
    vib = (D->shake * D->shake * 0.9f + (algo == INK_ERHU ? 0.12f : 0.0f)) * sat((v->age - 0.12f) * 4.0f) *
          tsin(v->ph[1]);
    pitch = v->s[0] + vib + b->bend;
    if (algo == INK_GLITCH) {                    /* GLITCH: the pitch only moves in jumps */
        v->s[5] -= dt;
        if (v->s[5] <= 0.0f) {
            v->s[5] = 0.055f;
            v->s[4] = (f32)ifloor(pitch + 0.5f + (rng_f(&v->u[0]) < 0.12f ? 12.0f : 0.0f));
        }
        pitch = v->s[4];
    }
    if (algo == INK_WHISTLE)                     /* WHISTLE plays an octave up */
        pitch += 12.0f;
    d = minf(mtof(pitch) * b->isr, 0.45f);
    if (algo == INK_FUZZ) {
        drive *= 6.0f;
        thin *= 0.3f;
    }
    switch (algo) {
    case INK_FLUTE: ink_flute(v, out, pa, d, drive, breath, thin, outg); break;
    case INK_ERHU:
        h1_saw(out, &v->ph[0], d, 1.0f, 0);
        ink_skin(v, out, drive, breath, thin, outg, b->isr);
        break;
    case INK_WHISTLE: ink_whistle(v, out, pa, d, drive, breath, thin, outg); break;
    case INK_THEREMIN: ink_theremin(v, out, pa, d, drive, breath, thin, outg); break;
    default:                                     /* BRUSH and FUZZ a saw, REED and GLITCH a square */
        if (algo == INK_REED)
            h1_pulse(out, &v->ph[0], d, 0.5f, 1.0f, 0);
        else if (algo == INK_GLITCH) {
            for (int i = 0; i < H1_CTRL; i += 2)
                for (int j = i; j < i + 2; j++) {
                    out[j] = pa < 0.5f ? 0.8f : -0.8f;
                    pa += d; if (pa >= 1.0f) pa -= 1.0f;
                }
            v->ph[0] = pa;
        } else
            h1_saw(out, &v->ph[0], d, 1.0f, 0);
        ink_tail(v, out, drive, breath, thin, outg);
        break;
    }
}

static const uint8_t INK_HIDX[H1_NALGO] = {0, 1, 2, 3, 4, 5, 6, 7};
static const f32 INK_GAIN[H1_NALGO] = {1.122f, 0.750f, 1.000f, 1.000f, 1.000f, 1.000f, 1.000f, 0.841f, 0.0f};
static const f32 INK_LAST[] = {60.0f};           /* (h1's file-scope ink_last: a fresh track's stroke starts here) */

NAMES_H(INK_ALGO, 8, "brush", "reed", "flute", "erhu", "whistle", "theremin", "fuzz", "glitch");
const h1_inst_t h1_ink = {
    NM(ink),
    {NM(slide), NM(shake), NM(press), NM(dry)},
    INK_ALGO, 0,
    8, {35, 30, 50, 10}, INK_HIDX,
    0.28f, INK_GAIN,
    sizeof(ink_par_t), 2, -1, -1,                /* PRESS the track's cutoff, at INK's own span */
    4.6f,
    0, ink_seed, INK_LAST,
    ink_block, ink_note, ink_render,
};
