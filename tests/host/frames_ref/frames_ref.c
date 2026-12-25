/* SPDX-License-Identifier: MPL-2.0 */
/* The wavetable kernel of our LOOM fork, frozen (fm1-loom rated-320 83f206e): wt_prep / wt_chunk / wt_run
 * (app/dsp/synth.c:453-477, :478-523, :524-629), the Sub page's coefficient branch (:2956-2966), and the note rules
 * the oscillator's own state depends on — eng_init (:391-417), voice_start (:1557-1602), voice_take (:1858-1886),
 * synth_note_on's mono branch (:1939-1969), voice_steal (:3027-3039) and voice_subblock's fade (:3044-3109).
 * SOURCES.txt states, function by function, which lines are taken and which are cut, with the reason; the fork's
 * own tests/host/wt_test.c is the second opinion on the kernel's samples.
 *
 * This is a reference, not a port: nothing here is compiled into the firmware. The three kernel functions are the
 * fork's bodies verbatim (only `static` is dropped, so this translation unit's test can call them); the mirror types
 * are frames_ref.h's; and everything the fork's voice path does after the oscillator's samples — the filter, the
 * character stage, the pan, the mix, the envelopes' own steps, the pan/send gains, the sample caches — is cut.
 *   tests/host/frames_ref.sh */
#include <string.h>
#include "frames_ref.h"
#include "fastmath.h"
#include "wavetables_ref.h"

/* ------------------------------------------------------------- the fork's constants --- */
#define SY_SR 44100.0f                        /* synth.h:16 */
#define SY_CHUNK 64                           /* synth.h:18 */
#define SUB 16                                /* synth.c:37: the sub-block, where the voice's envelopes step */
#define STEAL_RATE (1.0f / (0.015f * SY_SR))  /* synth.c:39: the 15 ms steal fade, per sample */
#define INV_SR (1.0f / SY_SR)                 /* synth.c:40 */
#define CHUNK_S ((float)SY_CHUNK / SY_SR)     /* synth.c:41: a chunk in seconds */
#define BRIGHT_SLEW 0.13f                     /* synth.c:42 */
#define SLEW_SNAP 0.002f                      /* synth.c:43 */
#define E_GLIDE_JACQUARD 0xE                  /* synth.c:48: scan, bend and ripple glide; the table jumps */
#define GLIDE_K 1.0f                          /* PORTA 0 (:1576): the pitch is there at once */

/* the fork's engine numbers (synth.h:37): the manifest names the engine, these are what the fork compares against */
#define REF_EG_KNIT 0
#define REF_EG_JACQUARD 2
#define REF_EG_HYBRID 12

/* the fork's types, so its bodies need no other edit: cfg_t is the mirror's coefficient block (15 floats; the fork's
 * ex[] is 23 and the kernel uses 0..14), voice_t is the mirror's voice */
typedef frames_ref_cfg_t cfg_t;
typedef frames_ref_voice_t voice_t;

/* ------------------------------------------------------------ small maths (copied) --- */
static inline float wrap1(float p) { return p - fm_floorf(p); }                        /* synth.c:307 */
static inline float step1(float p, float d)      /* a phase accumulator: p + d wrapped to [0, 1), d < 1 */
{                                                                                      /* synth.c:308 */
    p += d;
    return p >= 1.0f ? p - 1.0f : p;
}
static float env_seconds(float p) { return p < 0.001f ? 0.001f : 0.001f * fm_exp2f(p * 13.2877124f); }  /* :318 */
static inline float glide_to(float from, float to)                                     /* synth.c:52 */
{
    float d = to - from;
    return d < SLEW_SNAP && d > -SLEW_SNAP ? to : from + d * BRIGHT_SLEW;
}

/* --------------------------------------------------------------- the kernel (copied) --- */
/* wt_prep / wt_chunk / wt_run (:453, :478, :524), verbatim but for the dropped `static`. The comment above them in
 * the fork (:437-452) is the oscillator's own: the pitch levels, the scan envelope and the level pair. */
void wt_prep(voice_t *v)
{
    cfg_t *c = &v->c;
    float pos = c->e[1] * (float)(WT_NFRAME - 1), fr = fm_floorf(pos), dr = c->e[3], rate, u = 0.0f;
    int t, l;
    c->ex[0] = fm_minf(c->freq * INV_SR, 0.45f);
    c->ex[1] = fm_clampf(fm_floorf(c->ek[0] + 0.5f), 0.0f, (float)(WT_NTABLE - 1));
    c->ex[2] = fm_minf(fr, (float)(WT_NFRAME - 2));
    c->ex[3] = pos - c->ex[2];
    c->ex[4] = 0.5f + c->e[2] * 0.45f;           /* the warp point: 0.5 = straight */
    c->ex[5] = dr > 0.001f ? c->freq * fm_exp2f(-7.0f + 8.0f * dr) * INV_SR : 0.0f;   /* 1/128 .. 2x the note */
    c->ex[6] = dr * dr * 0.6f;                   /* depth, turns */
    rate = c->ex[0];                             /* (the note's rate: bend's faster half left to alias, as it did) */
    for (l = 0; l < WT_NLEVEL - 1; l++) {
        u = (rate * (float)WT_CAP[l] - WT_FADE_LO) * (1.0f / (WT_FADE_HI - WT_FADE_LO));
        if (u < 1.0f)
            break;
    }
    u = l == WT_NLEVEL - 1 ? 0.0f : fm_clampf(u, 0.0f, 1.0f);
    t = (int)c->ex[1];
    c->ex[7] = (float)l;
    c->ex[8] = (1.0f - u) * WT_UNGAIN[t][l];
    c->ex[9] = l < WT_NLEVEL - 1 ? u * WT_UNGAIN[t][l + 1] : 0.0f;
    c->stereo = 0;
}
void wt_chunk(voice_t *v)                 /* the scan envelope; the levels' gains, ramped across the chunk */
{
    const cfg_t *c = &v->c;
    float l = c->ex[7], t0 = c->ex[8], t1 = c->ex[9];
    float base = c->e[1] * (float)(WT_NFRAME - 1), at, off;
    if (v->o[8] > 0.0f) {                        /* the envelope: rising, then falling to rest */
        v->o[7] += c->ex[11];
        if (v->o[7] >= 1.0f)
            v->o[7] = 1.0f, v->o[8] = 0.0f;
    } else if (v->o[7] > 0.0f) {
        v->o[7] *= c->ex[12];
        if (v->o[7] < 0.001f)
            v->o[7] = 0.0f;
    }
    off = c->ex[10] * v->o[7];                   /* (0: the scan where the knob and the LFO put it, as it was) */
    at = off != 0.0f ? fm_clampf(c->e[1] + off, 0.0f, 1.0f) * (float)(WT_NFRAME - 1) : base;
    if (v->o[11] < 0.0f || fm_fabsf(at - v->o[9]) < (off == 0.0f ? 1e-3f : 1e-5f) || (off == 0.0f && v->o[12] == 0.0f)) {
        v->o[9] = at;                            /* (no position yet, there, or at rest: at once; home within a
                                                  * thousandth of a frame: there, else a ramp's rounding could leave
                                                  * steps too small to move a float, and the voice on the moving read) */
        v->o[10] = 0.0f;
        v->o[11] = 0.0f;
    } else
        v->o[10] = (at - v->o[9]) * (1.0f / (float)SY_CHUNK);
    v->o[12] = v->o[10] != 0.0f || off != 0.0f ? 1.0f : 0.0f;
    if (v->o[6] < 0.0f || (l != v->o[6] && l != v->o[6] + 1.0f && l != v->o[6] - 1.0f)) {   /* none yet, or a leap */
        v->o[2] = t0;
        v->o[3] = t1;
        v->o[4] = v->o[5] = 0.0f;
        v->o[6] = l;
        return;
    }
    if (l == v->o[6] + 1.0f) {                   /* up a level: the old one out first, then the pair moves up */
        if (v->o[2] != 0.0f)
            t1 = t0, t0 = 0.0f;
        else
            v->o[2] = v->o[3], v->o[3] = 0.0f, v->o[6] = l;
    } else if (l == v->o[6] - 1.0f) {            /* down a level: the top one out first, then the pair moves down */
        if (v->o[3] != 0.0f)
            t0 = t1, t1 = 0.0f;
        else
            v->o[3] = v->o[2], v->o[2] = 0.0f, v->o[6] = l;
    }
    v->o[4] = (t0 - v->o[2]) * (1.0f / (float)SY_CHUNK);
    v->o[5] = (t1 - v->o[3]) * (1.0f / (float)SY_CHUNK);   /* (a gain going out lands on 0 exactly: wt_run) */
}
void wt_run(voice_t *v, float *xl, float *xr, int m)
{
    const cfg_t *c = &v->c;
    int l = v->o[6] > 0.0f ? (int)v->o[6] : 0;   /* the pair the gains are for (none yet: level 0, gains 0) */
    int n0 = WT_LEN[l], n1 = l < WT_NLEVEL - 1 ? WT_LEN[l + 1] : 1;
    const int8_t *fr = WT[(int)c->ex[1]][(int)c->ex[2]];
    const int8_t *ta = fr + WT_OFF[l], *tb = ta + WT_FRAME;   /* the level, this frame and the next */
    const int8_t *ua = fr + WT_OFF[l < WT_NLEVEL - 1 ? l + 1 : l], *ub = ua + WT_FRAME;   /* the next level */
    float p = v->o[0], mp = v->o[1], d = c->ex[0], md = c->ex[5], fb = c->ex[3], w = c->ex[4];
    float ka = 0.5f / w, kb = 0.5f / (1.0f - w), depth = c->ex[6];
    float g0 = v->o[2], g1 = v->o[3], s0 = v->o[4], s1 = v->o[5];
    float fn0 = (float)n0, fn1 = (float)n1;
    int i, k0 = n0 - 1, k1 = n1 - 1;
    (void)xr;
    if (v->o[12] != 0.0f) {                      /* the scan envelope moving: the frames a sample at a time */
        const int8_t *f0 = WT[(int)c->ex[1]][0] + WT_OFF[l], *f1 = f0 + (ua - ta);
        float pos = v->o[9], ps = v->o[10];
        int two = g1 != 0.0f || s1 != 0.0f;
        for (i = 0; i < m; i++) {
            float q, s, fa, a, b, x;
            int k, f;
            p = step1(p, d);
            q = p < w ? p * ka : 0.5f + (p - w) * kb;
            if (md > 0.0f) {
                mp = step1(mp, md);
                q = wrap1(q + depth * fm_sin_turns(mp));
            }
            pos = fm_clampf(pos + ps, 0.0f, (float)(WT_NFRAME - 1));   /* (the ramp's rounding: never past an end) */
            f = (int)pos;
            f = f > WT_NFRAME - 2 ? WT_NFRAME - 2 : f;
            fb = pos - (float)f;
            ta = f0 + f * WT_FRAME, tb = ta + WT_FRAME;
            s = q * fn0;
            k = (int)s;
            fa = s - (float)k;
            k &= k0;
            a = (float)ta[k] + ((float)ta[(k + 1) & k0] - (float)ta[k]) * fa;
            b = (float)tb[k] + ((float)tb[(k + 1) & k0] - (float)tb[k]) * fa;
            x = (a + (b - a) * fb) * g0;
            if (two) {
                ua = f1 + f * WT_FRAME, ub = ua + WT_FRAME;
                s = q * fn1;
                k = (int)s;
                fa = s - (float)k;
                k &= k1;
                a = (float)ua[k] + ((float)ua[(k + 1) & k1] - (float)ua[k]) * fa;
                b = (float)ub[k] + ((float)ub[(k + 1) & k1] - (float)ub[k]) * fa;
                x += (a + (b - a) * fb) * g1;
            }
            xl[i] = x * (1.0f / 128.0f);
            g0 += s0;
            g1 += s1;
        }
        v->o[9] = pos;
    } else if (g1 == 0.0f && s1 == 0.0f) {       /* one level */
        for (i = 0; i < m; i++) {
            float q, s, fa, a, b;
            int k;
            p = step1(p, d);
            q = p < w ? p * ka : 0.5f + (p - w) * kb;
            if (md > 0.0f) {
                mp = step1(mp, md);
                q = wrap1(q + depth * fm_sin_turns(mp));
            }
            s = q * fn0;
            k = (int)s;
            fa = s - (float)k;
            k &= k0;
            a = (float)ta[k] + ((float)ta[(k + 1) & k0] - (float)ta[k]) * fa;
            b = (float)tb[k] + ((float)tb[(k + 1) & k0] - (float)tb[k]) * fa;
            xl[i] = (a + (b - a) * fb) * (g0 * (1.0f / 128.0f));
            g0 += s0;
        }
    } else {                                     /* two: the crossfade */
        for (i = 0; i < m; i++) {
            float q, s, fa, a, b, x0;
            int k;
            p = step1(p, d);
            q = p < w ? p * ka : 0.5f + (p - w) * kb;
            if (md > 0.0f) {
                mp = step1(mp, md);
                q = wrap1(q + depth * fm_sin_turns(mp));
            }
            s = q * fn0;
            k = (int)s;
            fa = s - (float)k;
            k &= k0;
            a = (float)ta[k] + ((float)ta[(k + 1) & k0] - (float)ta[k]) * fa;
            b = (float)tb[k] + ((float)tb[(k + 1) & k0] - (float)tb[k]) * fa;
            x0 = (a + (b - a) * fb) * g0;
            s = q * fn1;
            k = (int)s;
            fa = s - (float)k;
            k &= k1;
            a = (float)ua[k] + ((float)ua[(k + 1) & k1] - (float)ua[k]) * fa;
            b = (float)ub[k] + ((float)ub[(k + 1) & k1] - (float)ub[k]) * fa;
            xl[i] = (x0 + (a + (b - a) * fb) * g1) * (1.0f / 128.0f);
            g0 += s0;
            g1 += s1;
        }
    }
    v->o[0] = p;
    v->o[1] = mp;
    v->o[2] = (s0 < 0.0f && g0 < 1e-6f) || g0 < 0.0f ? 0.0f : g0;   /* (a gain going out: 0 exactly at its end) */
    v->o[3] = (s1 < 0.0f && g1 < 1e-6f) || g1 < 0.0f ? 0.0f : g1;
}

/* ------------------------------------------------------ the note path (cut to the oscillator) --- */
static inline int ref_sounding(const voice_t *v) { return v->amp_stage != FREF_ENV_OFF || v->steal_phase != 0; }

/* eng_init (:391-416), cut. Taken: the clear of all sixteen o[] and this engine's arm — no level and no scan
 * position yet, and the scan envelope's times unmade, so wt_chunk builds them at the first chunk. Cut: the sample
 * cache's writes and the crossfade's bookkeeping (another engine's), and the five other engines' own inits */
static void ref_eng_init(voice_t *v)
{
    int i;
    for (i = 0; i < 16; i++)
        v->o[i] = 0.0f;
    if (v->engine == REF_EG_JACQUARD) {
        v->o[6] = v->o[11] = -1.0f;
        v->c.ex[13] = v->c.ex[14] = -1.0f;
    }
}

/* voice_start (:1567-1590), cut. Taken: the eng != engine || !sounding predicate and eng_init behind it, the note,
 * the velocity, held, the pitch and its glide, the per-engine restart (this engine's: o[7] = 0, o[8] = 1), fresh.
 * Cut: the cane slot and the split's cost guess, the envelopes' stages (amp_stage stands for them), tsec, the sample
 * and slice restarts, cane's and voile's strikes, meng_note (not this engine), age and last_pitch (the mono stack's) */
static void ref_voice_start(voice_t *v, int note, int vel, int held)
{
    const int eng = REF_EG_JACQUARD;             /* the track's engine: the only one this mirror plays */
    if (eng != v->engine || !ref_sounding(v)) {
        v->engine = (uint8_t)eng;
        ref_eng_init(v);
    }
    v->note = (uint8_t)note;
    v->vel = (float)vel * (1.0f / 127.0f);
    v->held = (uint8_t)held;
    v->pitch = (float)note;
    v->pitch_cur = v->pitch;                     /* (GLIDE_K 1: no glide, so the note itself) */
    v->amp_stage = FREF_ENV_ON;
    if (v->engine == REF_EG_JACQUARD)            /* its scan envelope from 0, rising, every note */
        v->o[7] = 0.0f, v->o[8] = 1.0f;
    v->fresh = 1;
}

/* voice_take (:1858-1885), cut to its two paths. Taken: a free voice starts at once (the gain, the phase and the
 * steal's state), and a sounding one fades the old note out first and keeps the new one pending. Cut: the cane
 * reserve, the filter and character states, the pan smoothing, and the fresh bit the render sets.
 * Returns the case it took, which is read off the fork's own test (v_sounding), not asked for: FREF_TRANS_COLD when
 * the note starts at once, and FREF_TRANS_STEAL when it is left pending behind the fade (the caller learns where it
 * began when the fade's turn fires) */
static int ref_voice_take(voice_t *v, int note, int vel)
{
    if (!ref_sounding(v)) {
        v->steal_gain = 1.0f;
        v->steal_phase = 0;
        ref_voice_start(v, note, vel, 1);
        return FREF_TRANS_COLD;
    }
    v->pend_note = (uint8_t)note;
    v->pend_vel = (uint8_t)vel;
    v->pend_held = 1;
    v->steal_phase = 1;
    return FREF_TRANS_STEAL;
}

/* the Sub page's coefficients, lifted whole from voice_chunk (:2956-2966): the depth (signed), and the attack's and
 * decay's times made once from their bytes (ex[13] / ex[14] are what they were made from; eng_init unmakes them) */
static void ref_wt_sub(voice_t *v, const uint8_t x[4])
{
    cfg_t *c = &v->c;
    int at = x[1], dc = x[2];
    c->ex[10] = (float)x[0] * (1.0f / 127.0f) * (x[3] ? -1.0f : 1.0f);
    if ((float)at != c->ex[13]) {
        c->ex[13] = (float)at;
        c->ex[11] = at ? CHUNK_S / env_seconds((float)at * (1.0f / 127.0f)) : 2.0f;   /* (0: at once) */
    }
    if ((float)dc != c->ex[14]) {
        c->ex[14] = (float)dc;
        c->ex[12] = fm_expf(-6.9f * CHUNK_S / env_seconds((float)dc * (1.0f / 127.0f)));
    }
}

/* the knob read, voice_chunk's first block (:2826-2836): the bytes, and the glided values (E_GLIDE above) */
static void ref_knobs(voice_t *v, const uint8_t knobs[8])
{
    int i;
    const int gm = v->fresh ? 0 : E_GLIDE_JACQUARD;
    for (i = 0; i < 4; i++) {
        float e;
        v->c.ek[i] = (float)knobs[i];
        e = v->c.ek[i] * (1.0f / 127.0f);
        v->c.e[i] = gm >> i & 1 ? glide_to(v->c.e[i], e) : e;
    }
}

/* voice_pitch (:2733), cut: the track has no bend, no performance pitch and no LFO on the pitch, and its octave is
 * at the default, so pitch_off stays 0; the frequency is the note's own */
static void ref_freq(voice_t *v)
{
    v->c.freq = 440.0f * fm_exp2f((v->pitch_cur - 69.0f) * (1.0f / 12.0f));
    if (v->c.freq > 18000.0f)
        v->c.freq = 18000.0f;
}

/* one chunk of a lifetime sequence: the knobs, the pitch, the Sub page, wt_prep (eng_prep's this-engine arm, :1524)
 * and wt_chunk (eng_chunk's, :1513). The fork's order is the Sub branch first and the prep after it (:2956 then
 * :2991); they share no field. Cut: the envelopes' coefficients, the filter, the gains, the pan, the sends and
 * char_prep. The quick path is cut too: this mirror always takes the long way, which writes the same */
static void ref_chunk(voice_t *v, const uint8_t knobs[8])
{
    ref_knobs(v, knobs);
    v->pitch_cur += (v->pitch - v->pitch_cur) * GLIDE_K;
    ref_wt_sub(v, knobs + 4);
    ref_freq(v);
    wt_prep(v);
    wt_chunk(v);
}

/* one chunk of a kernel case: the same, but the frequency is the manifest's (the fork's own test does it this way,
 * wt_test.c:87), so nothing here recomputes it from the note */
static void ref_case_chunk(voice_t *v, const uint8_t knobs[8], float hz)
{
    ref_knobs(v, knobs);
    ref_wt_sub(v, knobs + 4);
    v->c.freq = hz;
    wt_prep(v);
    wt_chunk(v);
}

/* voice_steal (:3027-3039), cut. Taken: the amp stage it clears so voice_start's sounding test still holds through
 * steal_phase, steal_phase 2, the pending note, the pitch without a glide, and voice_config_now's chunk (the new
 * note's parameters now, mid-chunk, with the same ck). Cut: the fade's levels, the filter and character clears, and
 * voice_release (the amp envelope's, which moves no oscillator state). The sample it starts at is the one the
 * oscillator is filling (st->now), which is how a stolen note's onset is observed rather than declared */
static void ref_voice_steal(frames_ref_life_st_t *st, const uint8_t knobs[8])
{
    voice_t *v = &st->v[st->slot];
    const int held = v->pend_held;
    v->amp_stage = FREF_ENV_OFF;                 /* so voice_start sees a fresh voice */
    v->steal_phase = 2;
    ref_voice_start(v, v->pend_note, v->pend_vel, held);
    v->pitch_cur = v->pitch;                     /* a stolen voice does not glide from the old note */
    st->seen = FREF_TRANS_STEAL;
    st->start = st->now;
    ref_chunk(v, knobs);                         /* voice_config_now: the voice started mid-chunk */
}

/* synth_note_on's mono branch (:1939-1969), cut. Taken: its GUARD — the same track, v_sounding, and no steal in
 * flight (:1939) — and then what it does to the oscillator's state: the note, the velocity, held, the pitch, and
 * this engine's o[8] = 1 (its scan envelope's attack again, from the level now; o[7] and the position stay). Cut:
 * the note stack (one note is held here), the glide, the sample and slice retriggers, cane's and voile's strikes,
 * meng_note, the envelopes' stages and tsec. 0: the guard held the fork back, and the note falls through to
 * voice_take (synth.c:1970-1972), which is the caller's next line */
static int ref_voice_mono(voice_t *v, int note, int vel)
{
    if (!(v->trk == FREF_TRK && ref_sounding(v) && v->steal_phase == 0))
        return 0;
    v->note = (uint8_t)note;
    v->vel = (float)vel * (1.0f / 127.0f);
    v->held = 1;
    v->pitch = (float)note;
    v->amp_stage = FREF_ENV_ON;
    if (v->engine == REF_EG_JACQUARD)
        v->o[8] = 1.0f;
    return 1;
}

/* voice_subblock (:3044-3109), cut. Taken: the fade's turn (at zero, the new note starts here, mid-chunk) and its
 * per-sample step, in both directions. Cut: the envelopes' steps, the filter's coefficients and the three ramps */
static void ref_subblock(frames_ref_life_st_t *st, const uint8_t knobs[8])
{
    voice_t *v = &st->v[st->slot];
    if (v->steal_phase == 1 && v->steal_gain <= 0.0f)
        ref_voice_steal(st, knobs);
    v->fresh = 0;
    if (v->steal_phase == 1) {
        v->sg_step = v->steal_gain > STEAL_RATE * (float)SUB ? -STEAL_RATE : -v->steal_gain * (1.0f / (float)SUB);
    } else if (v->steal_phase == 2) {
        if (v->steal_gain + STEAL_RATE * (float)SUB >= 1.0f) {
            v->sg_step = (1.0f - v->steal_gain) * (1.0f / (float)SUB);
            v->steal_phase = 0;
        } else {
            v->sg_step = STEAL_RATE;
        }
    } else {
        v->sg_step = 0.0f;
    }
}

/* the samples of one call (voice_samples :3324-3397, cut to the oscillator). Taken: the sub-block walk — a
 * sub-block's first sample (or a fresh voice) takes the fade's turn (:3330-3333) — and the whole call rendered at
 * once when this engine may (:3338: not while the fade runs out), the sub-blocks still walked so the fade advances
 * and turns at every one of them, exactly as the fork's loop does (:3394-3395). Cut: the filter, the character
 * stage, the outputs and the taps. Whatever the call sizes, the kernel's samples are the same except where a call's
 * end lands a gain on zero exactly (wt_run's o[2] / o[3]) */
static void ref_samples(frames_ref_life_st_t *st, float *out, int m)
{
    voice_t *v = &st->v[st->slot];
    int i = 0, ahead = 0;
    while (i < m) {
        int k = SUB - (v->pos & (SUB - 1));
        if (k > m - i)
            k = m - i;
        st->now = st->at + i;
        if ((v->pos & (SUB - 1)) == 0 || v->fresh)
            ref_subblock(st, st->knobs);
        if (!ahead && i == 0 && v->steal_phase != 1 && m <= SY_CHUNK) {   /* AHEAD_ON(EG_JACQUARD) at :3338 */
            ahead = 1;
            wt_run(v, out, out, m);
        } else if (!ahead) {
            wt_run(v, out + i, out + i, k);
        }
        for (int j = 0; j < k; j++)              /* (the fade's step is a sample's: the loop still walks the call) */
            v->steal_gain += v->sg_step;
        v->pos = (uint16_t)((v->pos + k) & (SY_CHUNK - 1));
        i += k;
    }
}

/* ---------------------------------------------------------------- the kernel's cases --- */
void frames_ref_render(const uint8_t knobs[8], float hz, int note, int chunk, const int *calls, int ncalls,
                       float *out, int n)
{
    static frames_ref_life_st_t st;              /* (one voice, no sequence: the case path's own record) */
    voice_t *v = &st.v[0];
    int at, ci = 0;
    memset(&st, 0, sizeof st);
    st.slot = 0;
    memcpy(st.knobs, knobs, sizeof st.knobs);
    v->trk = FREF_TRK;
    v->engine = REF_EG_KNIT;                     /* a fresh slot: the fork reads a zeroed voice_t so */
    ref_voice_take(v, note, 127);                /* the note, as the fork's own notes arrive: voice_start's state too */
    ref_case_chunk(v, knobs, hz);                /* (nothing in the kernel reads v->note: hz is the row's pitch) */
    for (at = 0; at < n; at += chunk) {
        int m = n - at < chunk ? n - at : chunk; /* (the render's last chunk may be short) */
        int i = 0;
        if (at)
            ref_case_chunk(v, knobs, hz);
        while (i < m) {                          /* the row's calls, cycled and clipped to the chunk (:98-113) */
            int want = calls[ci++ % ncalls];
            if (want > m - i)
                want = m - i;
            st.at = at + i;
            ref_samples(&st, out + at + i, want);
            i += want;
        }
    }
}

/* ------------------------------------------------------------- the lifetime sequences --- */
/* The five sequences' knobs, one set for all of them, so their goldens compare with each other (Task 3's queued
 * cold->mono case reads life_mono's samples from its offset). Table 0 (shapes), scan 40 (the fork's own default for
 * this engine), bend 0, ripple 0; the Sub page: depth 64, attack 60, decay 64, up. The depth and the scan put the
 * moving scan at 4.7..12.2 frames — inside the table, so nothing clips and the steal case's ramp is real; the attack
 * is 78 ms, so the scan is mid-ramp for the whole render */
static const uint8_t LIFE_KNOBS[8] = {0, 40, 0, 0, 64, 60, 64, 0};

/* The sequences' notes: a note is not a schedule, and life.txt's row (the shape the plan fixes) has no note column,
 * so the five sequences' pitches are here, keyed by the row's name — a row whose name is not one of these is
 * refused, not played. note2 0: the row has one note. The three cold-running sequences take three notes (60, 64,
 * 67) so their files differ: see life.txt, where that is said to be pitch and not case */
static const struct {
    const char *name;
    int note1, note2;
} LIFE_NOTES[] = {
    {"cold", 60, 0}, {"reuse", 64, 0}, {"cross", 67, 0}, {"steal", 60, 67}, {"mono", 60, 67},
};
#define LIFE_NNOTES ((int)(sizeof LIFE_NOTES / sizeof LIFE_NOTES[0]))

int frames_ref_life_count(void)
{
    return LIFE_NNOTES;
}

const char *frames_ref_life_name(int i)
{
    return i >= 0 && i < LIFE_NNOTES ? LIFE_NOTES[i].name : "";
}

/* the slot's state before the row's first note, built from the row's `was`: an idle slot, this engine after a note
 * that came and went, or another engine's own block */
static void ref_life_pre(frames_ref_life_st_t *st, int was)
{
    voice_t *v = &st->v[st->slot];
    switch (was) {
    case FREF_WAS_FRAMES: {                      /* a note came and went on this slot */
        float scratch[4 * SY_CHUNK];             /* (the note's own samples: not the golden's) */
        float *o = scratch;
        memset(v, 0, sizeof *v);
        v->trk = FREF_TRK;
        st->pre = FREF_PRE_SILENT;
        ref_voice_take(v, 55, 100);
        for (int at = 0; at < 4 * SY_CHUNK; at += SY_CHUNK) {   /* every chunk configured, the first included */
            st->at = at;                         /* (the pre-roll's own sample, so a mark it made is overwritten) */
            ref_chunk(v, st->knobs);
            ref_samples(st, o + at, SY_CHUNK);
        }
        v->amp_stage = FREF_ENV_OFF;             /* released, and its tail gone: silence (the envelopes are cut) */
        v->steal_phase = 0;
        break;
    }
    case FREF_WAS_HYBRID:                        /* the block a hybrid note last used */
        memset(v, 0, sizeof *v);
        v->trk = FREF_TRK;
        v->engine = REF_EG_HYBRID;
        st->pre = FREF_PRE_OTHER;
        {   /* the fork's felt (EG_HYBRID) keeps its own o[] — phases, a level, a frame position, a sentinel -1.
             * Its code is not part of this reference, so the block is seeded with values in the ranges the kernel
             * would read them in; eng_init clears all sixteen, so they cannot reach a golden by design, and a port
             * that fails to clear reads them */
            static const float HY[16] = {0.31f, 0.77f, 0.5f, 0.5f, 0.0f, 0.0f, 2.0f, 0.6f,
                                         0.0f, 3.75f, 0.03f, -1.0f, 1.0f, 0.25f, 0.75f, -0.5f};
            memcpy(v->o, HY, sizeof HY);
        }
        v->amp_stage = FREF_ENV_OFF;
        break;
    default:                                     /* `-`: a fresh slot, a zeroed voice_t (the fork reads EG_KNIT 0) */
        memset(v, 0, sizeof *v);
        v->trk = FREF_TRK;
        st->pre = FREF_PRE_FRESH;
        break;
    }
}

int frames_ref_life_begin(frames_ref_life_st_t *st, const frames_ref_life_t *l)
{
    const int chunk = SY_CHUNK;
    int k = -1;
    memset(st, 0, sizeof *st);
    for (int i = 0; i < LIFE_NNOTES; i++)
        if (!strcmp(LIFE_NOTES[i].name, l->name))
            k = i;
    if (k < 0 || l->slot < 0 || l->slot >= FREF_NSLOT || l->n <= 0)
        return 0;
    if (l->was != FREF_WAS_FRESH && l->was != FREF_WAS_FRAMES && l->was != FREF_WAS_HYBRID)
        return 0;
    if (l->transition != FREF_TRANS_COLD && l->transition != FREF_TRANS_STEAL && l->transition != FREF_TRANS_MONO)
        return 0;
    st->l = l;
    st->slot = l->slot;
    memcpy(st->knobs, LIFE_KNOBS, sizeof st->knobs);
    st->note2 = l->transition == FREF_TRANS_COLD ? 0 : LIFE_NOTES[k].note2;
    st->seen = -1;
    if (l->transition != FREF_TRANS_COLD && !st->note2)
        return 0;                                /* a case with no note to take it with */
    if (l->transition == FREF_TRANS_COLD && l->offset != 0)
        return 0;                                /* the cold case is the first note's: one note, at sample 0 */
    if (l->transition != FREF_TRANS_COLD) {
        /* a row states where the new note first SOUNDS; a steal's take is the fade's own length earlier, at a
         * sub-block's start, and a mono retrigger is taken where it sounds */
        st->at2 = l->transition == FREF_TRANS_STEAL ? l->offset - FREF_STEAL_FADE : l->offset;
        if (st->at2 <= 0 || st->at2 % chunk || st->at2 >= l->n)
            return 0;                            /* notes land on a chunk's first sample, inside the render */
    }
    ref_life_pre(st, l->was);
    st->at = 0;
    ref_voice_take(&st->v[st->slot], LIFE_NOTES[k].note1, 127);
    st->seen = FREF_TRANS_COLD;                  /* (the first note: the slot was silent, so eng_init ran) */
    st->start = 0;
    return 1;
}

/* the row's second note, at the sample its take is due */
static void ref_life_take2(frames_ref_life_st_t *st)
{
    voice_t *v = &st->v[st->slot];
    st->taken = 1;
    st->seen = -1;
    if (st->l->transition == FREF_TRANS_MONO && ref_voice_mono(v, st->note2, 127)) {
        st->seen = FREF_TRANS_MONO;              /* the guard held: the block is kept and o[8] = 1 */
        st->start = st->at;
        return;
    }
    st->seen = ref_voice_take(v, st->note2, 127);   /* cold at once, or pending behind the fade (its onset later) */
    if (st->seen == FREF_TRANS_COLD)
        st->start = st->at;
}

int frames_ref_life_run(frames_ref_life_st_t *st, float *out, int m)
{
    voice_t *v = &st->v[st->slot];
    const int n = st->l->n;
    int i = 0;
    if (st->ncalls < FREF_OBS_CALLS)             /* the size as it arrives here: this is what the renderer was given */
        st->calls[st->ncalls % FREF_OBS_CALLS] = m;
    st->ncalls++;
    if (st->at >= n)
        return 0;
    if (m > n - st->at)
        m = n - st->at;
    while (i < m) {
        if (st->note2 && !st->taken) {
            if (st->at == st->at2) {
                ref_life_take2(st);              /* (the note lands before this sample's samples, as the fork's) */
            } else if (st->at + (m - i) > st->at2) {
                m = i + (st->at2 - st->at);      /* a note is taken at its sample: the call splits there */
                continue;
            }
        }
        {
            int left = SY_CHUNK - st->at % SY_CHUNK;
            int k = m - i < left ? m - i : left;
            if (st->at % SY_CHUNK == 0 && v->amp_stage != FREF_ENV_OFF)   /* voice_chunk's own first test */
                ref_chunk(v, st->knobs);
            ref_samples(st, out + i, k);
            st->at += k;
            i += k;
        }
    }
    return i;
}

void frames_ref_life_obs(const frames_ref_life_st_t *st, frames_ref_life_obs_t *obs)
{
    const voice_t *v = &st->v[st->slot];
    obs->slot = st->slot;
    obs->pre = st->pre;
    obs->asked = st->l->transition;
    obs->taken = st->note2 ? (st->taken ? st->seen : -1) : FREF_TRANS_COLD;
    obs->request = st->taken ? st->at2 : 0;
    obs->start = st->start;
    obs->gain = v->steal_gain;
    obs->phase = v->steal_phase;
    obs->ncalls = st->ncalls;
    for (int i = 0; i < FREF_OBS_CALLS; i++)
        obs->calls[i] = st->calls[i];
}
