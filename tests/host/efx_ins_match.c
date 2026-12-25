/* SPDX-License-Identifier: MPL-2.0 */
/* The six residual rows (tremolo, autowah, univibe, juno, rat, rumble) against upstream's kernels, frozen in
 * tests/host/efx_ins_ref (6bcf91c: SOURCES.txt). Spec: docs/superpowers/specs/2026-12-02-residual-catalog-rows-design.md
 * §5.
 *
 * Each row, each case (upstream's two knob sets; rumble's decay turned 70 -> 40, tremolo's pan 60 -> 0 and juno's mode
 * I -> I+II at block 60),
 * three inputs (stereo noise 0.3; mono noise 0.3; a hit train, a 60 ms decaying 55 Hz burst every 500 ms, mono, then
 * 2 s of silence) and two call patterns (256-frame stretches; 37/219/256, as the sequencer cuts): ours through the slot
 * runner (efx_slot_run on a track's slot, the pool installed and cleared to the end before the first call, so the row
 * starts on block 0) and the reference through its efx_insert, both from frame 0 with identical calls. Ours starts
 * settled: efx_host_settled (efx.c, PLAT_HOST) has slot_start take the mix at its knob instead of 0, the only thing it
 * changes (the glides are snapped at every start anyway). So neither side renders a glide in pieces the other renders
 * whole (rat's make-up depends on a call's length).
 *
 * The reference is driven as our runner drives a row: at rest (the knobs' glides at their targets) one call a stretch,
 * the mix the knob's; else a 32-frame piece at a time, the knobs glided first with upstream's glide_to (n / (n + 441)
 * of the way, snapped within 0.02) -- the first two always (juno's mode, a list, at once), the third only for a row
 * with a third knob -- the LFO's rate the first knob's at the tempo (efx_lfo_hz), and the wet-only rows called at mix 127
 * and mixed with the dry as slot_mix mixes them, the self-mixing ones (juno, rumble) given the mix. So **the moving
 * cases prove the kernel under our runner, not upstream's glides** (its slot_moving crossfades around a kernel at mix 127
 * and crossfades rumble too; ours does not).
 *
 * Every sample is compared, both sides: "bit-exact" is the samples' bits equal (+0 and -0 differ); otherwise the
 * difference's peak in dBFS. Exit 1 when a row in EXACT is not bit-exact or a row in FLOOR is over -120 dBFS. Juno at
 * mix 0 is printed but held to neither (the spec's stated difference: ours passes the dry exactly). A row this build's
 * catalog does not have (EF_NAME) prints `absent`, which fails for a row in REQUIRED (one that has landed) and for no
 * other; until efx.c has the settled seam (EFX_HOST_SETTLED, landing 4's plumbing) every row is absent.
 *
 * The gate and the phaser's jet and deep (landing 6) are held to 800b5ee7's kernels (their own reference function, REF8_
 * ids, tests/host/efx_ins_ref: SOURCES.txt), with their extras (xt) and **the song's place** fed: before each call ours
 * gets efx_song_set(place, inc) from a running count of the frames rendered (a start at SONG0, wrapped at the round) and
 * the reference is set to the very float our runner computes for that call (the stretch's place, plus the piece's
 * offset j * inc, wrapped): ref_efx_song (the jet) and z[1] (the gate, which reads z[1], never efx_song: upstream's
 * efx_slot_run writes it), and its bpm argument the float our dispatch makes from the increment, inc * (15 * 44100). The
 * reference is driven one call per call of ours: once a stretch where ours runs once (mix 127 at rest), else one call per
 * 32-frame piece. **So EXACT on these rows tests the kernels under our feed, not upstream's runner** (spec §1.4, §5:
 * upstream's own place at a mix under 127 differs from ours by design).
 *
 * The controls (efx_ins_match.sh): -DMATCH_SELF, both sides the reference: every line bit-exact; -DMATCH_SKEW, the
 * same with the reference's input scaled by 1 + 2^-20: every line a finite dBFS. So neither verdict is vacuous.
 *   tests/host/efx_ins_match.sh */
/* hybrid-region: none -- the slot runner on noise and bursts, no voice and no instrument set (tools/lint_hybrid_region.py) */
/* region-base: none -- no voice plays: neither the frames tables nor the piano is read (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <stdlib.h>                            /* (getenv: the self control's dump) */
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "efx.h"
#include "res_fixture.h"                       /* plat_res over the region's payload: what synth.c's link asks for */
#include "efx_ins_ref.h"

#define BN 256                                 /* the engine's block */
#define NBLK 200                               /* blocks rendered (the hit train: these, then its silence) */
#define SIL_BLK 345                            /* 2 s of silence after the hit train, in blocks */
#define MAXF ((NBLK + SIL_BLK) * BN)
#define MOVE_BLK 60                            /* a moving case's turn */
#define GLIDE_N 441.0f                         /* (6bcf91c efx.h:305, efx.c's EFX_GLIDE_N: the glides' frames) */
#define BPM 120.0f
#define POOL_NB 66                             /* the firmware's count */
/* the song's place (landing 6, spec §1, §5): a start near the round's end, so a wrap falls inside the run; the increment
 * at 120 BPM (256 / six_cur, six_cur 1,411,200 samples a sixteenth: efx_song_inc, seq_song_inc); the round upstream's
 * (efx.h EFX_SONG 384). The wrap is one subtraction: a place never reaches 2 rounds */
#define SONG0 380.0f
#define SONG_INC (256.0f / 1411200.0f)
#define SONG_ROUND 384.0f
/* what this build has of landing 6, which a later task switches on: the song feed (Task 2 defines EFX_SONG and
 * efx_song_set, which the gate and jet rows' ours side calls); the phaser's STYLE (Task 5: the phaser row takes jet and deep
 * from its extras). Until then those rows print `absent`, which fails them (REQUIRED) */
#ifdef EFX_SONG
#define OUR_FEED 1
#else
#define OUR_FEED 0
#endif
#define OUR_JET 1                              /* (Task 5: the catalog's phaser runs jet, xt[1] 1, and deep, 2) */

enum { IN_STEREO, IN_MONO, IN_HITS, NIN };
static const char *const IN_NAME[NIN] = {"stereo", "mono", "hits"};
static float in_l[NIN][MAXF], in_r[NIN][MAXF];
static int in_n[NIN];
static float ref_l[MAXF], ref_r[MAXF], our_l[MAXF], our_r[MAXF];

/* a row: its name in our catalog and upstream's id, its two knob sets, what it is */
typedef struct {
    const char *name;
    int ref;
    uint8_t k[2][4];                           /* upstream's two knob sets (spec §5): the three knobs and the mix */
    uint8_t mv[2][4];                          /* the moving case: from, to at MOVE_BLK (mv[0][3] 0: none) */
    const char *mv_name;
    uint8_t mix0;                              /* 1: a third case at mix 0, printed, held to neither list */
    uint8_t mix100;                            /* 1: a case at mix 100 (a fresh Insert 2's, ui.c: the setting heard),
                                                * its first knob set's knobs, and its moving case's at mix 100 if it
                                                * has one (mv100: the 32-frame pieces' mix), held as the row is */
    uint8_t self_mix;                          /* 1: it mixes in its own loop (juno, rumble); else wet-only */
    uint8_t has3;                              /* 1: its third knob glides (the row has one) */
    uint8_t list0;                             /* 1: its first knob is a list (juno's mode): taken at once */
    uint8_t need;                              /* the pool blocks its memory is (juno 1, rumble 2) */
    struct {                                   /* landing 6's rows (the gate, jet, deep: 800b5ee7's reference); {0}: not */
        const char *ours;                      /* our catalog's name for it (0: the row's own) */
        uint8_t on;                            /* 1: driven with its extras and the place (ref8_run) */
        uint8_t jet;                           /* 1: the phaser's style, which is in this build only with OUR_JET */
        uint8_t xt[2][4];                      /* its extras, a knob set each (the moving case and mix 100's: the first's) */
    } x;
} row_t;
static const row_t ROWS[] = {
    {"tremolo", REF_TREMOLO, {{4, 80, 0, 127}, {100, 70, 40, 127}}, {{4, 80, 60, 127}, {4, 80, 0, 127}}, "pan60-0",
     0, 1, 0, 1, 0, 0, {0}},
    {"autowah", REF_AUTOWAH, {{80, 70, 50, 127}, {100, 70, 40, 127}}, {{0}}, 0, 0, 1, 0, 1, 0, 0, {0}},
    {"univibe", REF_UNIVIBE, {{70, 90, 0, 127}, {100, 70, 40, 127}}, {{0}}, 0, 0, 1, 0, 1, 0, 0, {0}},
    {"juno", REF_JUNO, {{0, 70, 0, 64}, {2, 40, 0, 70}}, {{0, 70, 0, 64}, {2, 70, 0, 64}}, "mode0-2", 1, 0, 1, 0, 1,
     1, {0}},                                  /* (the mode turned I -> I+II: its reads glide, ramp_to) */
    {"rat", REF_RAT, {{70, 50, 80, 127}, {100, 70, 40, 127}}, {{0}}, 0, 0, 1, 0, 1, 0, 0, {0}},
    {"rumble", REF_RUMBLE, {{55, 80, 0, 70}, {100, 70, 0, 40}}, {{70, 80, 0, 70}, {40, 80, 0, 70}}, "decay70-40",
     0, 0, 1, 0, 0, 2, {0}},
    /* landing 6 (800b5ee7's reference, ref8_run): the gate's two knob sets and extras (defaults at mix 127, then pattern 7
     * at mix 100), its rate turned 1/16 -> 84 at MOVE_BLK; jet and deep at the phaser's {50, 90, 23}, mix 100 and 127
     * (the pieces, and once a stretch), the sync one on 2 bars. The pattern takes its byte at once (a list); the rate
     * and length glide */
    {"gate", REF8_GATE, {{1, 45, 114, 127}, {7, 58, 64, 100}}, {{1, 45, 114, 127}, {1, 84, 114, 127}}, "rate45-84", 0, 0, 0,
     1, 1, 0, {0, 1, 0, {{0, 19, 0, 0}, {40, 30, 64, 0}}}},
    {"jet", REF8_PHASER, {{50, 90, 23, 100}, {50, 90, 23, 127}}, {{0}}, 0, 0, 0, 0, 1, 0, 1,
     {"phaser", 1, 1, {{80, 1, 0, 0}, {80, 1, 0, 0}}}},
    {"deep", REF8_PHASER, {{50, 90, 23, 100}, {50, 90, 23, 127}}, {{0}}, 0, 0, 0, 0, 1, 0, 1,
     {"phaser", 1, 1, {{80, 2, 0, 0}, {80, 2, 0, 0}}}},
    {"jet sync", REF8_PHASER, {{50, 90, 23, 100}, {50, 90, 23, 127}}, {{0}}, 0, 0, 0, 0, 1, 0, 1,
     {"phaser", 1, 1, {{80, 1, 2, 0}, {80, 1, 2, 0}}}},
    /* the three away from freq 50 (where the taps' scale is exp2(0), exactly 1 in either maths): freq, depth and rate
     * off centre, {20, 60, 90} at mix 100 and {100, 127, 64} at 127 -- the scaling and the cheap exp2 compared there --
     * and their freq, depth and rate turned from the one to the other at MOVE_BLK, at 127 and at 100 (MOVED below) */
    {"jet far", REF8_PHASER, {{20, 60, 90, 100}, {100, 127, 64, 127}}, {{20, 60, 90, 127}, {100, 127, 64, 127}},
     "turn", 0, 1, 0, 1, 0, 1, {"phaser", 1, 1, {{80, 1, 0, 0}, {80, 1, 0, 0}}}},
    {"deep far", REF8_PHASER, {{20, 60, 90, 100}, {100, 127, 64, 127}}, {{20, 60, 90, 127}, {100, 127, 64, 127}},
     "turn", 0, 1, 0, 1, 0, 1, {"phaser", 1, 1, {{80, 2, 0, 0}, {80, 2, 0, 0}}}},
    {"sync far", REF8_PHASER, {{20, 60, 90, 100}, {100, 127, 64, 127}}, {{20, 60, 90, 127}, {100, 127, 64, 127}},
     "turn", 0, 1, 0, 1, 0, 1, {"phaser", 1, 1, {{80, 1, 2, 0}, {80, 1, 2, 0}}}},
};
#define NROW ((int)(sizeof ROWS / sizeof ROWS[0]))
/* the rows held: EXACT bit for bit, FLOOR within -120 dBFS (rumble's folded constant: rounding). A row in neither is
 * printed only; a row absent from this build fails neither */
static const char *const EXACT[] = {"tremolo", "autowah", "univibe", "juno", "rat", "gate", "jet", "deep", "jet sync"};
static const char *const FLOOR[] = {"rumble"};
#define FLOOR_DB (-120.0)
/* MOVED: bit for bit at rest (every case whose knobs do not move: enforced), within MOVED_DB while they turn. Jet's and
 * deep's taps and loop gain ramp across a call from the last call's numbers to this one's, where upstream's step at
 * every call (jet's knob clicks are a bug, fixed -- efx_ins.c jet; slew_test's jet rows before and
 * after, a slot's / a send's: freq +20.3 / +23.6 -> +4.4 / +5.3 dB, depth +11.3 / +14.0 -> +0.2 / -0.8, feedback
 * +5.2 / +7.9 -> -0.1 / -0.2, SYNC +6.2 / +8.8 -> +1.1 / +3.4). A turn reads other samples of the line than the
 * reference's steps do, and the loop carries that on, so the difference is the size of the wet itself: -0.6 dBFS at
 * most measured (jet far's turn, mono). MOVED_DB is that with 3 dB to spare -- it catches a ramp that runs away, not
 * one changed a little; the rest cases are the bit-exact hold */
static const char *const MOVED[] = {"jet far", "deep far", "sync far"};
#define MOVED_DB 2.5
/* the rows that have landed: one of these absent from the build's catalog fails (an `absent` that passed silently would
 * hide a row dropped by a later change). A row joins it in the task that lands it */
static const char *const REQUIRED[] = {"tremolo", "autowah", "univibe", "juno", "rat", "rumble", "gate", "jet", "deep",
                                       "jet sync", "jet far", "deep far", "sync far"};

static int listed(const char *const *l, int n, const char *name)
{
    for (int i = 0; i < n; i++)
        if (!strcmp(l[i], name))
            return 1;
    return 0;
}
/* our row's id by its name (EF_NAME), -1: this build has none */
static int our_id(const char *name)
{
    for (int e = 0; e < NEF; e++)
        if (!strcmp(EF_NAME[e], name))
            return e;
    return -1;
}

static uint32_t rng;
static float noise(void)
{
    rng = rng * 1664525u + 1013904223u;
    return (float)(int32_t)rng * (1.0f / 2147483648.0f);
}
static void inputs(void)
{
    int i;
    rng = 12345u;
    for (i = 0; i < NBLK * BN; i++) {
        in_l[IN_STEREO][i] = 0.3f * noise();
        in_r[IN_STEREO][i] = 0.3f * noise();
    }
    rng = 777u;
    for (i = 0; i < NBLK * BN; i++)
        in_l[IN_MONO][i] = in_r[IN_MONO][i] = 0.3f * noise();
    for (i = 0; i < (NBLK + SIL_BLK) * BN; i++) {  /* a 60 ms burst every 500 ms, decaying, then 2 s of silence */
        const int at = i % 22050;
        float v = 0.0f;
        if (i < NBLK * BN && at < 2646) {
            const double t = (double)at / 44100.0;
            v = (float)(0.8 * exp(-t / 0.015) * sin(6.283185307179586 * 55.0 * t));
        }
        in_l[IN_HITS][i] = in_r[IN_HITS][i] = v;
    }
    in_n[IN_STEREO] = in_n[IN_MONO] = NBLK * BN;
    in_n[IN_HITS] = (NBLK + SIL_BLK) * BN;
}
/* the stretch at frame `at`: the pattern's (0: 256 each; 1: 37, 219, 256 in turn) */
static int stretch(int pat, int idx, int at, int total)
{
    static const int P[3] = {37, 219, 256};
    const int n = pat ? P[idx % 3] : BN;
    return at + n > total ? total - at : n;
}

/* ---- the reference, driven as our runner drives a row ---- */
static int16_t ref_mem[2 * 1024];
static void ref_run(const row_t *w, const uint8_t k0[4], const uint8_t k1[4], int at_move, const float *il,
                    const float *ir, float *ol, float *orr, int total, int pat, float scale)
{
    static const uint8_t xt[4] = {0, 0, 0, 0};
    ref_ins_t st;
    float ph = 0.0f, g[3];
    const uint8_t *k = k0;
    int at, idx;
    memset(&st, 0, sizeof st);
    memset(ref_mem, 0, sizeof ref_mem);
    for (int c = 0; c < 3; c++)
        g[c] = (float)k[c];                    /* (snapped at the start, as slot_start snaps ours) */
    for (int i = 0; i < total; i++)
        ol[i] = il[i] * scale, orr[i] = ir[i] * scale;
    for (at = 0, idx = 0; at < total; idx++) {
        const int n = stretch(pat, idx, at, total);
        float t[3];
        if (at_move >= 0 && at >= at_move)
            k = k1;
        for (int c = 0; c < 3; c++)
            t[c] = (float)k[c];
        if (w->list0)
            g[0] = t[0];                       /* (a list's knob at once) */
        if (!w->has3)
            g[2] = t[2];                       /* (no third knob: not glided, its kn[2] the knob's) */
        if (g[0] == t[0] && g[1] == t[1] && g[2] == t[2]) {   /* at rest: one call for the stretch */
            ref_efx_insert(w->ref, &st, &ph, w->need ? ref_mem : 0, w->need, g, xt, k[3], ref_efx_lfo_hz((int)g[0], BPM),
                           BPM, 0, ol + at, orr + at, (uint32_t)n);
        } else {
            for (int j = 0; j < n; j += 32) {
                const int m = n - j < 32 ? n - j : 32;
                const float f = (float)m / ((float)m + GLIDE_N);
                float *bl = ol + at + j, *br = orr + at + j, dl[32], dr[32];
                for (int c = 0; c < 3; c++)
                    g[c] = ref_glide_to(g[c], t[c], f);
                if (w->self_mix) {
                    ref_efx_insert(w->ref, &st, &ph, w->need ? ref_mem : 0, w->need, g, xt, k[3],
                                   ref_efx_lfo_hz((int)g[0], BPM), BPM, 0, bl, br, (uint32_t)m);
                    continue;
                }
                for (int i = 0; i < m; i++)
                    dl[i] = bl[i], dr[i] = br[i];
                ref_efx_insert(w->ref, &st, &ph, w->need ? ref_mem : 0, w->need, g, xt, 127,
                               ref_efx_lfo_hz((int)g[0], BPM), BPM, 0, bl, br, (uint32_t)m);
                {                              /* (efx.c slot_mix at the dry's whole share: mix01 of the knob) */
                    const float wm = k[3] >= 127 ? 1.0f : (float)k[3] * (1.0f / 127.0f);
                    for (int i = 0; i < m; i++) {
                        bl[i] = wm >= 1.0f ? bl[i] : dl[i] + wm * (bl[i] - dl[i]);
                        br[i] = wm >= 1.0f ? br[i] : dr[i] + wm * (br[i] - dr[i]);
                    }
                }
            }
        }
        at += n;
    }
}

/* ---- landing 6's rows: the reference (800b5ee7) driven one call per call of ours, under our feed ---- */
/* the place wrapped at the round (efx.c's runner does the same to its sum: Task 3's row_render uses this arithmetic) */
static float song_wrap(float x) { return x >= SONG_ROUND ? x - SONG_ROUND : x; }
/* the reference's call at the place `six` (the kernels' arithmetic under our feed, not upstream's runner: the file's
 * header): the jet reads ref_efx_song, the gate z[1], both set to the float our runner computes for this call, and the
 * kernels' bpm is the float our dispatch makes from the increment */
static void ref8_call(const row_t *w, ref_ins_t *st, float *ph, const float g[3], const uint8_t xt[4], int mix, float six,
                      float *bl, float *br, int n)
{
    ref_efx_song = six;
    if (w->ref == REF8_GATE)
        st->z[1] = six;                        /* (jet's z[1] is its sweep's phase: never written) */
    ref_efx_insert_800b5ee7(w->ref, st, ph, w->need ? ref_mem : 0, w->need, g, xt, mix, 0.0f, SONG_INC * (15.0f * 44100.0f), 0,
                            bl, br, (uint32_t)n);
}
static void ref8_run(const row_t *w, const uint8_t *xt, const uint8_t k0[4], const uint8_t k1[4], int at_move,
                     const float *il, const float *ir, float *ol, float *orr, int total, int pat, float scale)
{
    ref_ins_t st;
    float ph = 0.0f, g[3];
    const uint8_t *k = k0;
    int at, idx;
    memset(&st, 0, sizeof st);
    memset(ref_mem, 0, sizeof ref_mem);
    for (int c = 0; c < 3; c++)
        g[c] = (float)k[c];
    for (int i = 0; i < total; i++)
        ol[i] = il[i] * scale, orr[i] = ir[i] * scale;
    for (at = 0, idx = 0; at < total; idx++) {
        const int n = stretch(pat, idx, at, total);
        const float six0 = song_wrap(SONG0 + (float)at * SONG_INC);   /* (the stretch's place: efx_song_set's) */
        float t[3];
        if (at_move >= 0 && at >= at_move)
            k = k1;
        for (int c = 0; c < 3; c++)
            t[c] = (float)k[c];
        if (w->list0)
            g[0] = t[0];                       /* (the pattern: a list, at once) */
        if (g[0] == t[0] && g[1] == t[1] && g[2] == t[2] && k[3] >= 127) {   /* at rest, mix 127: one call a stretch */
            ref8_call(w, &st, &ph, g, xt, k[3], six0, ol + at, orr + at, n);
        } else {                               /* a 32-frame piece a call (under mix 127 at rest too, as ours) */
            for (int j = 0; j < n; j += 32) {
                const int m = n - j < 32 ? n - j : 32;
                const float f = (float)m / ((float)m + GLIDE_N);
                for (int c = 0; c < 3; c++)
                    g[c] = ref_glide_to(g[c], t[c], f);
                ref8_call(w, &st, &ph, g, xt, k[3], song_wrap(six0 + (float)j * SONG_INC), ol + at + j, orr + at + j, m);
            }
        }
        at += n;
    }
}

/* the reference for a row: the six's (ref_run) or landing 6's (ref8_run, with the case's extras) */
static void ref_drive(const row_t *w, const uint8_t *xt, const uint8_t k0[4], const uint8_t k1[4], int at_move,
                      const float *il, const float *ir, float *ol, float *orr, int total, int pat, float scale)
{
    if (w->x.on)
        ref8_run(w, xt, k0, k1, at_move, il, ir, ol, orr, total, pat, scale);
    else
        ref_run(w, k0, k1, at_move, il, ir, ol, orr, total, pat, scale);
}

/* ---- ours, through the slot runner ---- */
#if defined(EFX_HOST_SETTLED) && !defined(MATCH_SELF) && !defined(MATCH_SKEW)
static int16_t pool[POOL_NB * EFX_INS_N];
static uint8_t slb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
static void our_run(int ef, const uint8_t k0[4], const uint8_t k1[4], const uint8_t *xt, int at_move, const float *il,
                    const float *ir, float *ol, float *orr, int total, int pat)
{                                              /* xt: landing 6's rows' extras (their style's mode asked of the pool) */
    efx_slot_t *s = (efx_slot_t *)(void *)slb;
    int at, idx, moved = 0;
    memset(slb, 0, sizeof slb);
    efx_pool_set(pool, POOL_NB);
    efx_tempo(BPM);
    efx_host_settled = 1;                      /* (the mix from its knob at the start: slot_start's seam) */
    efx_slot_set(s, ef, 0, k0);
    if (xt)
        efx_slot_extras(s, xt);                /* (before the alloc: the pool is asked under the style's mode) */
    efx_slot_alloc(s, EFXP_TRACK);
    while (efx_clear_step() > 0)               /* (the pool clear to the end: the row starts on block 0) */
        ;
    for (int i = 0; i < total; i++)
        ol[i] = il[i], orr[i] = ir[i];
    for (at = 0, idx = 0; at < total; idx++) {
        const int n = stretch(pat, idx, at, total);
        if (at_move >= 0 && at >= at_move && !moved) {
            efx_slot_set(s, ef, 0, k1);
            if (xt)
                efx_slot_extras(s, xt);
            moved = 1;
        }
#ifdef EFX_SONG
        if (xt)                                /* (the place from the frames rendered, not b * N) */
            efx_song_set(song_wrap(SONG0 + (float)at * SONG_INC), SONG_INC);
#endif
        efx_slot_run(s, ol + at, orr + at, n);
        at += n;
    }
    efx_host_settled = 0;
}
#endif

/* bits equal (1), or the difference's peak in dB against full scale (*db; NaN on either side: +inf) */
static int compare(const float *a, const float *b, int n, double *db)
{
    double pk = 0.0;
    int same = 1;
    for (int i = 0; i < n; i++) {
        uint32_t x, y;
        memcpy(&x, a + i, 4);
        memcpy(&y, b + i, 4);
        if (x == y)
            continue;
        same = 0;
        if (isnan(a[i]) || isnan(b[i]))
            pk = HUGE_VAL;
        else if (fabs((double)a[i] - (double)b[i]) > pk)
            pk = fabs((double)a[i] - (double)b[i]);
    }
    *db = pk > 0.0 ? 20.0 * log10(pk) : -HUGE_VAL;
    return same;
}

int main(void)
{
    static const char *const PAT[2] = {"256", "37/219/256"};
    int bad = 0;
#if defined(MATCH_SELF)
    /* EFX_INS_DUMP=<path> (tests/host/efx_ins_drift.sh): every line's reference samples, L then R, with the .idx and
     * .lay tools/drift.py reads -- the reference against itself built with and without the cheap-maths patch */
    FILE *dump_f = 0, *dump_i = 0, *dump_l = 0;
    {
        const char *dp = getenv("EFX_INS_DUMP");
        if (dp && *dp) {
            char ip[512];
            dump_f = fopen(dp, "wb");
            snprintf(ip, sizeof ip, "%s.idx", dp);
            dump_i = fopen(ip, "w");
            snprintf(ip, sizeof ip, "%s.lay", dp);
            dump_l = fopen(ip, "w");
            if (!dump_f || !dump_i || !dump_l) {
                fprintf(stderr, "efx_ins_match: cannot write the dump at %s\n", dp);
                return 1;
            }
        }
    }
#endif
    inputs();
    for (int r = 0; r < NROW; r++) {
        const row_t *w = &ROWS[r];
        const int m100 = w->mix100 ? 1 + (w->mv_name != 0) : 0;
        const int ef = our_id(w->x.ours ? w->x.ours : w->name), nc = 2 + (w->mv_name ? 1 : 0) + w->mix0 + m100;
        const int exact = listed(EXACT, (int)(sizeof EXACT / sizeof EXACT[0]), w->name);
        const int floor_ = listed(FLOOR, (int)(sizeof FLOOR / sizeof FLOOR[0]), w->name);
        const int moved = listed(MOVED, (int)(sizeof MOVED / sizeof MOVED[0]), w->name);
#if defined(MATCH_SELF) || defined(MATCH_SKEW)
        (void)ef, (void)REQUIRED;
#else
#ifndef EFX_HOST_SETTLED
        (void)ef, (void)REQUIRED;
        printf("%-8s absent (this build has no settled seam: efx_host_settled)\n", w->name);
        continue;
#else
        if (ef < 0 || (w->x.on && !OUR_FEED) || (w->x.jet && !OUR_JET)) {
            const int req = listed(REQUIRED, (int)(sizeof REQUIRED / sizeof REQUIRED[0]), w->name);
            printf("%-8s absent (%s)%s\n", w->name,
                   ef < 0 ? "not in this build's catalog" : !OUR_FEED && w->x.on ? "no song feed: efx_song_set" :
                   "the phaser has no STYLE here", req ? "  FAIL (REQUIRED: it has landed)" : "");
            bad |= req;
            continue;
        }
#endif
#endif
        for (int c = 0; c < nc; c++) {
            uint8_t k0[4], k1[4];
            const uint8_t *cxt = w->x.on ? w->x.xt[c < 2 ? c : 0] : 0;   /* (a moving, mix 100 or mix 0 case: the first set) */
            const char *cname;
            char cbuf[8];
            int held = 1, mv = -1;
            if (c < 2) {
                memcpy(k0, w->k[c], 4);
                snprintf(cbuf, sizeof cbuf, "%d", c);
                cname = cbuf;
            } else if (c == 2 && w->mv_name) {
                memcpy(k0, w->mv[0], 4);
                memcpy(k1, w->mv[1], 4);
                mv = MOVE_BLK * BN;
                cname = w->mv_name;
            } else if (c >= nc - m100) {       /* a wet-only row at mix 100: at rest, upstream's own mix below 127
                                                * (efx_insert); moving, the 32-frame pieces' (efx.c slot_mix) */
                if (c == nc - m100) {
                    memcpy(k0, w->k[0], 4);
                    cname = "mix100";
                } else {
                    memcpy(k0, w->mv[0], 4);
                    memcpy(k1, w->mv[1], 4);
                    k1[3] = 100;
                    mv = MOVE_BLK * BN;
                    cname = "mv100";
                }
                k0[3] = 100;
            } else {                           /* juno at mix 0: printed, held to neither (spec §5) */
                memcpy(k0, w->k[0], 4);
                k0[3] = 0;
                cname = "mix0";
                held = 0;
            }
            if (mv < 0)
                memcpy(k1, k0, 4);
            for (int in = 0; in < NIN; in++)
                for (int pat = 0; pat < 2; pat++) {
                    const int total = in_n[in];
                    double dbl, dbr;
                    int same;
#if defined(MATCH_SKEW)
                    ref_drive(w, cxt, k0, k1, mv, in_l[in], in_r[in], ref_l, ref_r, total, pat, 1.0f + 0x1p-20f);
#else
                    ref_drive(w, cxt, k0, k1, mv, in_l[in], in_r[in], ref_l, ref_r, total, pat, 1.0f);
#endif
#if defined(MATCH_SELF) || defined(MATCH_SKEW)
                    ref_drive(w, cxt, k0, k1, mv, in_l[in], in_r[in], our_l, our_r, total, pat, 1.0f);
#elif defined(EFX_HOST_SETTLED)
                    our_run(ef, k0, k1, cxt, mv, in_l[in], in_r[in], our_l, our_r, total, pat);
#endif
                    same = compare(ref_l, our_l, total, &dbl) & compare(ref_r, our_r, total, &dbr);
                    if (dbr > dbl)
                        dbl = dbr;
#if defined(MATCH_SELF)
                    if (dump_f) {
                        fwrite(ref_l, sizeof(float), (size_t)total, dump_f);
                        fwrite(ref_r, sizeof(float), (size_t)total, dump_f);
                        fprintf(dump_i, "%d\t%s %s %s %s\n", 2 * total, w->name, cname, IN_NAME[in], PAT[pat]);
                        fprintf(dump_l, "%s %s %s %s\t%d,%d\n", w->name, cname, IN_NAME[in], PAT[pat], total, total);
                    }
#endif
                    printf("%-8s %-10s %-6s %-10s: ", w->name, cname, IN_NAME[in], PAT[pat]);
                    if (same)
                        printf("bit-exact");
                    else
                        printf("peak %.1f dBFS", dbl);
#if defined(MATCH_SELF)
                    (void)held, (void)exact, (void)floor_, (void)moved;
                    if (!same) {
                        printf("  FAIL (the control: both sides the reference)");
                        bad = 1;
                    }
#elif defined(MATCH_SKEW)
                    (void)held, (void)exact, (void)floor_, (void)moved;
                    if (same || !isfinite(dbl)) {
                        printf("  FAIL (the control: a skewed input must read as a finite difference)");
                        bad = 1;
                    }
#else
                    if (!held)
                        printf("  (held to neither: the spec's stated difference)");
                    else if (exact && !same) {
                        printf("  FAIL (EXACT)");
                        bad = 1;
                    } else if (floor_ && !same && !(dbl <= FLOOR_DB)) {
                        printf("  FAIL (FLOOR: over %.0f dBFS)", FLOOR_DB);
                        bad = 1;
                    } else if (moved && !same && mv < 0) {
                        printf("  FAIL (MOVED: at rest, bit for bit)");
                        bad = 1;
                    } else if (moved && !same && !(dbl <= MOVED_DB)) {
                        printf("  FAIL (MOVED: over %.1f dBFS)", (double)MOVED_DB);
                        bad = 1;
                    }
#endif
                    printf("\n");
                }
        }
    }
#if defined(MATCH_SELF)
    if (dump_f)
        fclose(dump_f), fclose(dump_i), fclose(dump_l);
#endif
    printf("%s\n", bad ? "efx_ins_match: FAIL" : "efx_ins_match: ok");
    return bad;
}
