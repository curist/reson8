/* SPDX-License-Identifier: MPL-2.0 */
/* The tail pool (app/dsp/tail.h): a released note leaves its voice for one of TAIL_N slots.
 * Every case plays the factory presets on the region's sets, and is judged against the same playing with no slot
 * (synth_host_tails 0: the note rings on in its voice). The two are the same samples up to the release, so what is
 * compared is the tail alone. The limits of the match are what each note measured, and a little over:
 *   error    the energy of the difference over the full tail's
 *   window   the largest difference in level over 20 ms windows, while the full tail is over -72 dBFS
 *   pitch    a low note's strongest harmonic: how far its phase moves away over the tail, in cents
 *   step     the largest sample-to-sample step in the 128 frames about the release, over the full tail's
 *   click    a change followed: how far a step of the slot's passes the voice's there, in parts of the tail's largest
 * The synth itself compares its set of sounding voices with the voices at every use, and aborts on a difference.
 *   build/host/tail_test            (tests/host/tail_test.sh builds it, and again with the sanitizers) */
#define _POSIX_C_SOURCE 200809L                 /* fork, waitpid (survives) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/wait.h>
#include <unistd.h>
#include "synth.h"
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen2) */
#include "res_base.h"
#include "hybrid.h"
#include "instruments.h"                      /* instr_find: the presets' sets come from the region */
#include "fixq.h"                             /* the sinks' flags (check) */

static int bad;
static void check(const char *what, int ok)
{
    if (fq_flag_take()) {
        printf("%-86s FAIL (an integer sink's flag)\n", what);
        bad++;
    }
    printf("%-86s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

#define N 256
#define MS(x) ((uint32_t)((x) * 441 / 10))
#define RUNG MS(1500)                            /* held this long, a middle note's partials are all at their last rate: a
                                                  * slot takes it at its release */
static uint8_t par[NTRK + 1][NTP];               /* (+ the conductor's row: the shared LFO) */
static _Alignas(16) uint8_t mem[SYNTH_BYTES];
static synth_t *S = (synth_t *)mem;
static float L[N], R[N], S1[N], S2[N];

/* the frames a stretch takes, in turn: a block, unless a case says otherwise */
static const int WHOLE[] = {N, 0};
static const int *cuts = WHOLE, *cut_at = WHOLE;
#define LEN (44100 * 5)
typedef struct { float l[LEN], r[LEN]; uint32_t n; } rec_t;
static rec_t A, B, C;                            /* (the full voices' take, the pool's, a third: follows) */

static void go(rec_t *o, uint32_t frames)        /* frames on, into o (0: nowhere) */
{
    while (frames) {
        uint32_t n = (uint32_t)*cut_at++;
        if (!*cut_at)
            cut_at = cuts;
        if (n > frames)
            n = frames;
        memset(L, 0, sizeof L), memset(R, 0, sizeof R), memset(S1, 0, sizeof S1), memset(S2, 0, sizeof S2);
        synth_prepare(S, n);
        synth_render(S, 0, NVOICE, L, R, S1, S2, n);
        if (o) {
            if (o->n + n > LEN) {
                fprintf(stderr, "tail_test: a take longer than its buffer\n");
                exit(1);
            }
            memcpy(o->l + o->n, L, n * sizeof *L);
            memcpy(o->r + o->n, R, n * sizeof *R);
            o->n += n;
        }
        frames -= n;
    }
}
static void sound(int t, const char *name)       /* track t's sound (the rest of its bytes at their defaults) */
{
    int k;
    for (k = 0; k < NPRESETS && strcmp(PRESETS[k].name, name); k++) ;
    if (k == NPRESETS) {
        fprintf(stderr, "tail_test: no preset \"%s\"\n", name);
        exit(1);
    }
    sound_default(par[t], PRESETS[k].par[TP_ENGINE]);
    memcpy(par[t], PRESETS[k].par, NTP_SOUND);
}
static void sounds(const char *name)             /* every track's; the conductor's bytes 0: the shared LFO off */
{
    memset(par, 0, sizeof par);
    for (int t = 0; t < NTRK; t++)
        sound(t, name);
}
static void start(rec_t *o, int slots)           /* par's sounds from silence, with that many slots; o emptied */
{
    if (synth_voices_used(S))
        synth_cut(S);
    synth_host_tails = slots;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    cut_at = cuts;
    o->n = 0;
}
static int in_pool(int note)                     /* the slot that note rings in, -1 none */
{
    for (int i = 0; i < TAIL_N; i++)
        if (synth_host_tail_note(S, i) == note)
            return i;
    return -1;
}
static int in_voice(int note)
{
    for (int i = 0; i < NVOICE; i++)
        if (synth_host_voice_note(S, i) == note)
            return i;
    return -1;
}
static int slots_used(void)
{
    int n = 0;
    for (int i = 0; i < TAIL_N; i++)
        n += synth_host_tail_note(S, i) >= 0;
    return n;
}
static int same(const rec_t *a, const rec_t *b, uint32_t n)
{
    return a->n >= n && b->n >= n && !memcmp(a->l, b->l, n * 4) && !memcmp(a->r, b->r, n * 4);
}
static double sum2(const float *x, uint32_t n)
{
    double s = 0.0;
    for (uint32_t i = 0; i < n; i++)
        s += (double)x[i] * (double)x[i];
    return s;
}
static double dbp(double x) { return x > 0.0 ? 10.0 * log10(x) : -200.0; }
static float peak(const float *x, uint32_t n)
{
    float p = 0.0f;
    for (uint32_t i = 0; i < n; i++)
        p = fabsf(x[i]) > p ? fabsf(x[i]) : p;
    return p;
}
static float step(const float *x, uint32_t n)    /* the largest from one sample to the next */
{
    float p = 0.0f;
    for (uint32_t i = 1; i < n; i++)
        p = fabsf(x[i] - x[i - 1]) > p ? fabsf(x[i] - x[i - 1]) : p;
    return p;
}

static uint32_t end_of(const rec_t *o)
{
    uint32_t n = o->n;
    while (n && o->l[n - 1] == 0.0f)
        n--;
    return n;
}

/* ---- the match ---- */
typedef struct { double err, win, cents, step; } match_t;
static double error_db(uint32_t at)              /* B against A from at on, both sides */
{
    double e = 0.0, f = sum2(A.l + at, A.n - at) + sum2(A.r + at, A.n - at);
    for (uint32_t i = at; i < A.n; i++) {
        const double l = (double)A.l[i] - (double)B.l[i], r = (double)A.r[i] - (double)B.r[i];
        e += l * l + r * r;
    }
    return f > 0.0 ? dbp(e / f) : 200.0;
}
/* the phase of x at f (cycles a frame) over n frames, a Hann window; *m its size */
static double phase_at(const float *x, uint32_t n, double f, double *m)
{
    double c = 0.0, s = 0.0;
    for (uint32_t i = 0; i < n; i++) {
        const double w = 0.5 - 0.5 * cos(6.283185307 * (double)i / (double)n), p = 6.283185307 * f * (double)i;
        c += w * (double)x[i] * cos(p);
        s -= w * (double)x[i] * sin(p);
    }
    *m = c * c + s * s;
    return atan2(s, c);
}
static double cents_off(double note, uint32_t at)  /* over 160 ms, of the harmonic loudest at the end of them */
{
    const uint32_t w = 4096, far = MS(160);
    const double f0 = 440.0 * pow(2.0, (note - 69.0) / 12.0) / 44100.0;
    double best = 0.0, f = f0, d, m;
    for (int k = 1; k <= 6; k++) {
        phase_at(A.l + at + far, w, f0 * k, &m);
        if (m > best)
            best = m, f = f0 * k;
    }
    d = phase_at(B.l + at + far, w, f, &m) - phase_at(A.l + at + far, w, f, &m);
    d -= phase_at(B.l + at, w, f, &m) - phase_at(A.l + at, w, f, &m);
    d -= 6.283185307 * floor(d / 6.283185307 + 0.5);
    return 1200.0 * log2(1.0 + d / (6.283185307 * f * (double)far));
}
static match_t match(int note, uint32_t at)      /* the tails of A and B, let go at frame at */
{
    match_t m = {error_db(at), 0.0, note <= 48 ? cents_off(note, at) : 0.0, 0.0};
    const uint32_t w = MS(20);
    for (uint32_t o = at; o + w <= A.n; o += w) {
        const double a = sum2(A.l + o, w), b = sum2(B.l + o, w);
        if (dbp(a / w) > -72.0 && fabs(dbp(b / a)) > fabs(m.win))
            m.win = dbp(b / a);
    }
    m.step = (double)(step(B.l + at - 64, 128) / step(A.l + at - 64, 128));
    return m;
}
/* one note held for hold frames and let go: A without the pool, B with it. 1: it was in a slot, and in no voice, one
 * stretch after the release */
static int pair(int note, int vel, uint32_t hold, uint32_t tail)
{
    int moved = 0;
    for (int k = 0; k < 2; k++) {
        rec_t *o = k ? &B : &A;
        start(o, k ? TAIL_N : 0);
        synth_note_on(S, 0, note, vel, 0, 1);
        go(o, hold);
        moved = k && slots_used() == 0;
        synth_note_off(S, 0, 1);
        go(o, 1);
        moved &= in_pool(note) >= 0 && in_voice(note) < 0 && synth_voices_used(S) == 1;
        go(o, tail - 1);
    }
    return moved && same(&A, &B, hold);
}
/* hold: ms, enough for a slot to take the note at its release; error, window and cents: each note's own limits */
static const struct { const char *name; int note, hpf, hold; double err, win, cents; } ROW[] = {
    {"grand", 28, 0, 1500, -53, 0.1, 0.1}, {"grand", 36, 0, 1500, -49, 0.1, 0.1}, {"grand", 48, 0, 1200, -50, 0.1, 0.1},
    {"grand", 60, 0, 1000, -46, 0.1, 0.1}, {"grand", 84, 0, 500, -42, 0.1, 0.1}, {"grand", 96, 0, 500, -62, 0.1, 0.1},
    {"grand", 102, 0, 500, -15, 0.5, 0.1}, {"ep200", 36, 0, 1500, -52, 0.1, 0.1}, {"ep200", 60, 0, 1000, -53, 0.1, 0.1},
    {"ep200", 84, 0, 500, -49, 0.1, 0.1}, {"ep200", 96, 0, 500, -42, 0.1, 0.1}, {"harp", 36, 0, 1500, -56, 0.1, 0.1},
    {"harp", 60, 0, 1000, -50, 0.1, 0.1}, {"harp", 84, 0, 500, -48, 0.1, 0.1}, {"harp", 96, 0, 500, -35, 0.1, 0.1},
    {"nylon", 40, 0, 1200, -52, 0.1, 0.1}, {"nylon", 60, 0, 1000, -49, 0.1, 0.1}, {"nylon", 76, 0, 500, -42, 0.1, 0.1},
    {"nylon", 88, 0, 500, -23, 0.1, 0.1}, {"steel", 40, 0, 1500, -53, 0.1, 0.1}, {"steel", 60, 0, 1000, -40, 0.1, 0.1},
    {"steel", 84, 0, 500, -52, 0.1, 0.1}, {"steel", 96, 0, 500, -40, 0.1, 0.1}, {"bass", 28, 0, 3500, -44, 0.2, 0.3},
    {"bass", 40, 0, 3000, -37, 0.1, 0.2}, {"bass", 55, 0, 2500, -52, 0.1, 0.1}, {"bass", 72, 0, 1000, -54, 0.1, 0.1},
    {"grand", 40, 90, 1500, -38, 0.1, 0.1}, {"steel", 52, 70, 1500, -36, 0.1, 0.1},
};
static void matches(void)
{
    char what[96];
    printf("%-6s %4s %7s %9s %8s %7s %6s\n", "preset", "note", "low cut", "error dB", "window", "cents", "step");
    for (int i = 0; i < (int)(sizeof ROW / sizeof ROW[0]); i++) {
        const uint32_t hold = MS(ROW[i].hold) + 37u * (uint32_t)i;   /* (let go at every kind of place in a chunk) */
        match_t m;
        int moved;
        sounds(ROW[i].name);
        par[0][TP_HPF] = (uint8_t)ROW[i].hpf;
        if (ROW[i].hpf)
            par[0][TP_PAN] = 24;                 /* (and off the centre) */
        moved = pair(ROW[i].note, 100, hold, MS(900));
        m = match(ROW[i].note, hold);
        printf("%-6s %4d %7d %9.1f %8.2f %7.2f %6.3f\n", ROW[i].name, ROW[i].note, ROW[i].hpf, m.err, m.win, m.cents,
               m.step);
        snprintf(what, sizeof what, "%s %d%s: into a slot, its voice free", ROW[i].name, ROW[i].note,
                 ROW[i].hpf ? " with a low cut, panned" : "");
        check(what, moved);
        snprintf(what, sizeof what, "%s %d%s: its tail as the full one", ROW[i].name, ROW[i].note,
                 ROW[i].hpf ? " with a low cut, panned" : "");
        check(what, m.err <= ROW[i].err && fabs(m.win) <= ROW[i].win && fabs(m.cents) <= ROW[i].cents && m.step <= 1.05);
    }
}

/* ---- what stays in its voice ---- */
enum { ST_NONE, ST_HELD, ST_FILTER, ST_RING, ST_TAPE, ST_WAVE, ST_WOBBLE, ST_DRIFT, ST_PUMP, ST_MENV1, ST_MENV2, ST_GLFO,
       ST_GLFO_LEFT, ST_PERF, ST_BEND, ST_GLIDE, ST_STRETCH, ST_CARRY, ST_KEEP };
#define LET_GO 260                               /* the block the note is let go in */
#define STILL (LET_GO + 20)                      /* the block a moving pitch stops in */
static void stay_set(int k)                      /* the track's bytes */
{
    uint8_t *p = par[0], *g = par[SY_GLFO_TRK];
    int i;
    switch (k) {
    case ST_FILTER: p[TP_FTYPE] = FT_LP24, p[TP_CUT] = 70; break;
    case ST_RING:
    case ST_TAPE: p[TP_CTYPE] = k == ST_RING ? CT_RING : CT_TAPE, p[TP_CAMT] = 60, p[TP_CTONE] = 64, p[TP_CMIX] = 127; break;
    case ST_WAVE: p[TP_LTYPE] = LT_WAVE, p[TP_LSPEED] = 60, p[TP_LAMT] = 80, p[TP_LDEST] = LD_AMP, p[TP_LX] = 1; break;
    case ST_WOBBLE: p[TP_LTYPE] = LT_WOBBLE, p[TP_LSPEED] = 60, p[TP_LAMT] = 100, p[TP_LDEST] = 90, p[TP_LX] = 64; break;
    case ST_DRIFT: p[TP_LTYPE] = LT_DRIFT, p[TP_LSPEED] = 60, p[TP_LAMT] = 60, p[TP_LDEST] = LD_AMP, p[TP_LX] = 1; break;
    case ST_PUMP: p[TP_LTYPE] = LT_PUMP, p[TP_LSPEED] = DUCK_METRO, p[TP_LAMT] = 100, p[TP_LDEST] = 40, p[TP_LX] = 60; break;
    case ST_MENV1:
    case ST_MENV2:
        for (i = 0; i < menv_targets() && menv_target_par(i) != LD_PITCH; i++) ;
        p[TP_ME(k == ST_MENV2, ME_TGT)] = (uint8_t)(i + 1), p[TP_ME(k == ST_MENV2, ME_AMT)] = 90;
        p[TP_ME(k == ST_MENV2, ME_D)] = p[TP_ME(k == ST_MENV2, ME_R)] = 90;
        break;
    case ST_GLFO:
    case ST_GLFO_LEFT:
        g[TP_LTYPE] = 1 + GS_SINE, g[TP_LSPEED] = 90, g[TP_LAMT] = 80, g[TP_LX] = 1;
        g[TP_LDEST] = k == ST_GLFO ? GD_PITCH : GD_VOL;
        break;
    case ST_GLIDE: p[TP_PORTA] = 127; break;
    case ST_CARRY: p[TP_VMODE] = VM_CARRY; break;
    default: break;
    }
}
static void stay_block(int k, int b)             /* what moves, before block b */
{
    if (k == ST_PERF)
        synth_perf(S, 0)->pitch_c = (int16_t)(4 * (b < STILL ? b : STILL));
    if (k == ST_BEND)
        synth_bend(S, 0, 4 * (b < STILL ? b : STILL));
    if (k == ST_KEEP && !b)
        synth_tails_keep(S, 1u);
    if (k == ST_STRETCH)
        synth_lock(S, 0, TP_X1, b < STILL ? 127 : LOCK_NONE);
    if (k == ST_GLFO_LEFT && b == LET_GO)
        par[SY_GLFO_TRK][TP_LX] = 0;             /* (its route off as the note is let go: the voice still holds its offset) */
}
/* returns the block a slot first took the note in (-1: none), a held note under it on the way (the glide's start).
 * *stood: the note was in its voice, let go, a stretch after the release, and the samples up to a slot's are the full ones */
static int stay_run(int k, const char *preset, int note, int *stood)
{
    int at = -1;
    *stood = 1;
    for (int m = 0; m < 2; m++) {
        rec_t *o = m ? &B : &A;
        sounds(preset);
        stay_set(k);
        start(o, m ? TAIL_N : 0);
        synth_note_on(S, 0, note - 12, 60, 0, 1);
        for (int b = 0; b < LET_GO + 60; b++) {
            if (b == 2)
                synth_note_on(S, 0, note, 100, 0, 2);
            if (b == LET_GO && k != ST_HELD)
                synth_note_off(S, 0, 2);
            stay_block(k, b);
            go(o, N);
            if (m && at < 0 && slots_used())
                at = b;
            if (b == LET_GO && k != ST_HELD && at < 0)
                *stood &= synth_host_voice_astage(S, in_voice(note)) == ENV_RELEASE;
        }
    }
    *stood &= same(&A, &B, (uint32_t)(at < 0 ? LET_GO + 60 : at) * N) && peak(A.l + LET_GO * N, N) > 1e-3f;
    return at;
}
static void stays(void)
{
    static const struct { int k; const char *what; } C1[] = {
        {ST_HELD, "a held note"}, {ST_FILTER, "a filter on"}, {ST_RING, "ring in Insert 1"}, {ST_TAPE, "tape in Insert 1"},
        {ST_WAVE, "the track's LFO, wave"}, {ST_WOBBLE, "the track's LFO, wobble"}, {ST_DRIFT, "the track's LFO, drift"},
        {ST_PUMP, "the track's LFO, pump"}, {ST_MENV1, "a mod envelope on the pitch"},
        {ST_MENV2, "the second mod envelope on the pitch"}, {ST_GLFO, "the shared LFO routed to the track"},
        {ST_GLIDE, "a glide on its way"}};
    char what[96];
    int at, stood;
    at = stay_run(ST_NONE, "steel", 52, &stood);
    check("the cases' note, with nothing in the way, goes to a slot at once", at == LET_GO);
    for (int i = 0; i < (int)(sizeof C1 / sizeof C1[0]); i++) {
        at = stay_run(C1[i].k, "steel", 52, &stood);
        snprintf(what, sizeof what, "stays in its voice: %s", C1[i].what);
        if (at >= 0 || !stood)
            printf("    a slot at block %d (let go at %d), as the full voice %d\n", at, LET_GO, stood);
        check(what, at < 0 && stood);
    }
    at = stay_run(ST_PERF, "steel", 52, &stood);
    check("stays in its voice: a bend in motion (the performance pitch), and goes once it stands",
          at >= STILL && at <= STILL + 2 && stood);
    at = stay_run(ST_BEND, "steel", 52, &stood); /* (nothing says synth_bend moves until it has: the slot follows it) */
    printf("    synth_bend's in motion at the release: a slot %d blocks later, window %.2f dB\n", at - LET_GO,
           match(100, LET_GO * N).win);
    check("a note let go while synth_bend moves: in its voice or a slot, as the voice",
          stood && fabs(match(100, LET_GO * N).win) < 0.6);
    at = stay_run(ST_STRETCH, "steel", 52, &stood);
    check("stays in its voice: its stretch locked, and goes once the lock is off", at == STILL && stood);
    at = stay_run(ST_KEEP, "steel", 52, &stood);
    check("stays in its voice: a lock of the project can put a filter on its track (synth_tails_keep)", at < 0 && stood);
    at = stay_run(ST_CARRY, "steel", 52, &stood);
    check("a carry track's note (many voices) goes to a slot at once", at == LET_GO && stood);
    at = stay_run(ST_GLFO_LEFT, "steel", 52, &stood);
    check("stays in its voice: the shared LFO just left, a stretch, while its offset is there", at == LET_GO + 1 && stood);
    at = stay_run(ST_NONE, "cello", 52, &stood);
    check("a bowed note goes to a slot at once", at == LET_GO && stood);
    for (int e = 0; e < NENGINE; e++)
        if (e != EG_HYBRID && e != EG_VOX && e != EG_DRUMLINE && e != EG_MIDI && preset_first(e) >= 0) {
            const char *name = PRESETS[preset_first(e)].name;
            at = stay_run(ST_NONE, name, 52, &stood);
            snprintf(what, sizeof what, "stays in its voice: another engine, %s", name);
            check(what, at < 0 && same(&A, &B, A.n));
        }
}
/* let go before its attack has sounded: it stays for the attack, and the tail that follows goes to a slot */
static void attacks(void)
{
    int stayed = 1, went = -1;
    sounds("steel");
    par[0][TP_E4] = 127;                         /* (the pedal: it rings long enough for a slot) */
    for (int m = 0; m < 2; m++) {
        rec_t *o = m ? &B : &A;
        start(o, m ? TAIL_N : 0);
        synth_note_on(S, 0, 52, 100, 0, 1);
        go(o, N);
        synth_note_off(S, 0, 1);
        for (int b = 0; b < 300; b++) {
            go(o, N);
            if (m && went < 0 && slots_used())
                went = b;
        }
    }
    stayed = went > 0 && same(&A, &B, (uint32_t)(went + 1) * N);
    printf("    let go in its attack: a slot %d ms later, error %.1f dB\n", went < 0 ? -1 : went * 256 * 10 / 441, error_db(0));
    check("a note let go in its attack: the attack in its voice, the tail in a slot", stayed && error_db(0) < -40.0);
    stayed = 1;
    for (int m = 0; m < 2; m++) {
        rec_t *o = m ? &B : &A;
        start(o, m ? TAIL_N : 0);
        synth_note_on(S, 0, 52, 100, 0, 1);
        synth_note_off(S, 0, 1);
        for (int b = 0; b < 20; b++) {
            go(o, 16);
            stayed &= !slots_used();
        }
    }
    check("a note let go before its first stretch: as without the pool", stayed && same(&A, &B, A.n));
    /* a mono track's key let go, struck again and let go between two stretches, the track then poly: the strike has yet to
     * sound, and it is the release that would send the voice to a slot */
    for (int m = 0; m < 2; m++) {
        rec_t *o = m ? &B : &A;
        par[0][TP_VMODE] = VM_MONO;
        start(o, m ? TAIL_N : 0);
        synth_note_on(S, 0, 52, 60, 0, 1);
        go(o, RUNG);
        synth_note_off(S, 0, 1);
        synth_note_on(S, 0, 52, 127, 0, 2);
        synth_note_off(S, 0, 2);
        par[0][TP_VMODE] = VM_POLY;
        go(o, 1);
        stayed = in_voice(52) >= 0 && slots_used() == 0;
        go(o, MS(300));
    }
    check("a voice struck again and let go before a stretch stays for the strike", stayed && error_db(RUNG) < -30.0);
}
/* a voice fading for the note that took it, as a slot comes free: the slot would take the note that waits with it */
static void stolen(void)
{
    int vi, ok;
    sounds("steel");
    start(&B, 0);
    for (int i = 0; i < NVOICE; i++)
        synth_note_on(S, 0, 40 + i, 100, 0, (uint32_t)i + 1);
    go(0, RUNG);
    synth_note_off(S, 0, 6);
    go(0, N);
    synth_note_on(S, 0, 80, 100, 0, 99);
    vi = in_voice(45);
    synth_host_tails = TAIL_N;
    ok = synth_host_voice_phase(S, vi) == 1;
    go(0, 1);
    ok &= slots_used() == 0 && synth_host_voice_phase(S, vi) == 1;
    go(0, MS(10));
    check("stays in its voice: a tail fading for the note that took it, which then sounds", ok && in_voice(80) == vi);
}
static void drive_after(void)                    /* a character of the bus is no reason to stay: it hears the slot */
{
    match_t m;
    int moved;
    sounds("steel");
    par[0][TP_CTYPE] = CT_DRIVE, par[0][TP_CAMT] = 80, par[0][TP_CTONE] = 64, par[0][TP_CMIX] = 127;
    moved = pair(52, 100, RUNG, MS(900));
    m = match(52, RUNG);
    printf("    behind a drive: error %.1f dB, window %.2f dB, step %.3f\n", m.err, m.win, m.step);
    check("a drive in Insert 1 (a stage of the bus) hears the slot as it does the voice",
          moved && m.err < -25.0 && fabs(m.win) < 1.5);
}

/* a track of one voice: the key after a release takes the note over (mono, legato) or fades it out (retrig), so the note must
 * not ring on in a slot under it */
static void one_voice(void)
{
    static const struct { int mode; const char *what; } AT[] = {{VM_MONO, "mono"}, {VM_LEGATO, "legato"}, {VM_RETRIG, "retrig"}};
    char what[96];
    for (int k = 0; k < 3; k++) {
        int slots = 0, last = 0;
        sounds("grand");
        par[0][TP_VMODE] = (uint8_t)AT[k].mode;
        par[0][TP_E4] = 127;                     /* (the pedal: the old note would ring through) */
        for (int m = 0; m < 2; m++) {
            rec_t *o = m ? &B : &A;
            start(o, m ? TAIL_N : 0);
            synth_note_on(S, 0, 48, 110, 0, 1);
            go(o, RUNG);
            synth_note_off(S, 0, 1);
            for (int b = 0; b < 40; b++)
                go(o, N), slots += slots_used();
            synth_note_on(S, 0, 55, 90, 0, 2);
            for (int b = 0; b < 60; b++)
                go(o, N), slots += slots_used();
            last = in_voice(55) >= 0 && synth_voices_used(S) == 1;
        }
        snprintf(what, sizeof what, "a %s track's note keeps its voice, and is gone under the next key", AT[k].what);
        check(what, !slots && last && same(&A, &B, A.n));
    }
}

/* f in a process of its own, for a case the synth's own check aborts: 1 when it came back with 1 */
static int survives(int (*f)(void))
{
    int st = 0;
    pid_t p;
    fflush(stdout);
    p = fork();
    if (!p) {
        const int ok = f();
        fflush(stdout);
        _exit(ok ? 0 : 1);
    }
    return p > 0 && waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == 0;
}
/* a retrig track's key let go and the next struck with no stretch between, as two steps one after the other are: the note
 * on finds the old tail's voice, and moves that tail to a slot on its way to a voice for the new one */
static int retrig_next(void)
{
    sounds("grand");
    par[0][TP_VMODE] = VM_RETRIG;
    start(&B, TAIL_N);
    synth_note_on(S, 0, 48, 100, 0, 1);
    go(0, MS(500));
    synth_note_off(S, 0, 1);
    synth_note_on(S, 0, 52, 100, 0, 2);
    go(0, N);
    return in_voice(52) >= 0 && !synth_host_voice_phase(S, in_voice(52));
}

/* ---- what a slot follows ---- */
/* a track's knobs, locks and performance moved while its tail rings in a slot, against the same in the voice. A voice's tail
 * keeps its decay when the knob alone moves (its partials step again only with the pitch), so there the slot has to as well.
 * The notes leave out one difference: a voice's partial over the highest a phasor runs at (10 kHz, 3.4 kHz in a low tail) waits
 * there undecayed and comes back with the bend, a slot's has rung on or was never taken, so high notes bent far differ */
enum { FO_VOL, FO_PAN, FO_PERF_PAN, FO_MUTE, FO_MUTE_BACK, FO_MUTE_FLICK, FO_JUMP, FO_SWEEP, FO_FAR, FO_BACK, FO_BEND,
       FO_BEND_BACK, FO_OCT, FO_OCT_BACK, FO_UP_BACK, FO_R, FO_R_BACK, FO_HPF, FO_HPF_JUMP, FO_HPF_BACK, FO_E3, FO_E3_BACK,
       FO_E4, FO_PEDAL, FO_E4_BACK, FO_VOL_BEND, FO_HPF_BEND, FO_MUTE_BEND, FO_E3_R, FO_E3_BEND, FO_OCT_E4, FO_TREM, FO_VIB,
       FO_GLFO, FO_ENGINE, FO_X1, FO_X2, FO_X2_OFF, FO_NONE };
static void follow_block(int k, int t)           /* what moves, before block t of the change */
{
    perf_t *p = synth_perf(S, 0);
    const int g = t < 60 ? t : 60, back = t >= 30;
    switch (k) {
    case FO_VOL: synth_lock(S, 0, TP_VOLUME, par[0][TP_VOLUME] * (90 - g) / 90); break;
    case FO_PAN: synth_lock(S, 0, TP_PAN, 64 + g); break;
    case FO_PERF_PAN: p->pan = (int8_t)-g; break;
    case FO_MUTE: p->mute = 1; break;
    case FO_MUTE_BACK: p->mute = !back; break;
    case FO_MUTE_FLICK: p->mute = (uint8_t)(t < 40 && (t >> 1 & 1)); break;
    case FO_JUMP: p->pitch_c = 200; break;
    case FO_SWEEP: p->pitch_c = (int16_t)(200.0 * sin(t * 0.1)); break;
    case FO_FAR: p->pitch_c = (int16_t)(-20 * g); break;
    case FO_BACK: p->pitch_c = (int16_t)(g < 30 ? 7 * g : 7 * (60 - g)); break;
    case FO_BEND: synth_bend(S, 0, 5 * g); break;
    case FO_BEND_BACK: synth_bend(S, 0, back ? 0 : 200); break;
    case FO_OCT: synth_lock(S, 0, TP_OCT, 3); break;
    case FO_OCT_BACK: synth_lock(S, 0, TP_OCT, back ? LOCK_NONE : 1); break;
    case FO_UP_BACK: synth_lock(S, 0, TP_OCT, back ? LOCK_NONE : 3); break;
    case FO_R: synth_lock(S, 0, TP_R, 70); break;
    case FO_R_BACK: synth_lock(S, 0, TP_R, back ? LOCK_NONE : 80); break;
    case FO_HPF: synth_lock(S, 0, TP_HPF, g + g / 2); break;
    case FO_HPF_JUMP: synth_lock(S, 0, TP_HPF, 90); break;
    case FO_HPF_BACK: synth_lock(S, 0, TP_HPF, back ? 0 : 90); break;
    case FO_E3: synth_lock(S, 0, TP_E3, 64 + g); break;
    case FO_E3_BACK: synth_lock(S, 0, TP_E3, back ? LOCK_NONE : 110); break;
    case FO_E4: synth_lock(S, 0, TP_E4, 64); break;
    case FO_PEDAL: synth_lock(S, 0, TP_E4, 127); break;
    case FO_E4_BACK: synth_lock(S, 0, TP_E4, t < 6 ? 64 : LOCK_NONE); break;
    case FO_VOL_BEND: follow_block(FO_VOL, t), follow_block(FO_SWEEP, t); break;
    case FO_HPF_BEND: follow_block(FO_HPF, t), follow_block(FO_FAR, t); break;
    case FO_MUTE_BEND: follow_block(FO_MUTE_BACK, t), follow_block(FO_JUMP, t); break;
    case FO_E3_R: follow_block(FO_E3, t), follow_block(FO_R_BACK, t); break;
    case FO_E3_BEND: synth_lock(S, 0, TP_E3, 100), follow_block(FO_JUMP, t); break;
    case FO_OCT_E4: follow_block(FO_OCT_BACK, t), follow_block(FO_E4_BACK, t); break;
    case FO_TREM:
    case FO_VIB:
        par[0][TP_LTYPE] = LT_WAVE, par[0][TP_LSPEED] = 60, par[0][TP_LAMT] = k == FO_VIB ? 20 : 80, par[0][TP_LX] = 1;
        par[0][TP_LDEST] = k == FO_VIB ? LD_PITCH : LD_AMP;
        break;
    case FO_GLFO:
        par[SY_GLFO_TRK][TP_LTYPE] = 1 + GS_SINE, par[SY_GLFO_TRK][TP_LSPEED] = 90, par[SY_GLFO_TRK][TP_LAMT] = 80;
        par[SY_GLFO_TRK][TP_LX] = 1, par[SY_GLFO_TRK][TP_LDEST] = GD_VOL;
        break;
    case FO_X1: synth_lock(S, 0, TP_X1, 110); break;
    case FO_X2: synth_lock(S, 0, TP_X2, 127); break;
    case FO_X2_OFF: synth_lock(S, 0, TP_X2, 0); break;
    case FO_ENGINE: par[0][TP_ENGINE] = EG_VOX, par[0][TP_E3] = 110, par[0][TP_E4] = 0; break;   /* (its knobs now) */
    default: break;
    }
}
static uint32_t change;                          /* the frame the change starts at, 8 blocks after the release */
static int song_late;                            /* 1: the project has a lock on the damper (synth_tails_keep) */
static int follow_take(rec_t *o, int slots, int k, const char *name, int note, int hold,
                       int damper)               /* 1: in a slot at the change */
{
    int in;
    sounds(name);
    par[0][TP_R] = 110;
    par[0][TP_E4] = (uint8_t)damper;
    start(o, slots);
    synth_tails_keep(S, song_late ? 1u << 8 : 0u);
    synth_note_on(S, 0, note, 100, 0, 1);
    go(o, MS(hold));
    synth_note_off(S, 0, 1);
    go(o, 8 * N);
    change = o->n;
    in = in_pool(note) >= 0 && in_voice(note) < 0;
    for (int t = 0; t < 170; t++) {
        follow_block(k, t);
        go(o, N);
    }
    return in;
}
/* the largest step of B over A's in the 128 frames about any place of the change, in parts of the largest the tail had */
static double clicks(void)
{
    const double top = (double)step(A.l + change - 8 * N, A.n - change + 8 * N);
    double d = 0.0;
    for (uint32_t o = change; o + 128 <= A.n; o += 64) {
        const double x = (double)(step(B.l + o, 128) - step(A.l + o, 128));
        d = x > d ? x : d;
    }
    return top > 0.0 ? d / top : 0.0;
}
static void follows(void)
{
    static const struct { int k, end; const char *what; double err, win, click; } FO[] = {
        {FO_VOL, 0, "the volume down", -46, 0.07, 0.06},
        {FO_PAN, 0, "the pan", -44, 0.09, 0.07},
        {FO_PERF_PAN, 0, "the performance's pan", -44, 0.07, 0.07},
        {FO_MUTE, 99, "a mute", -8, 0.67, 0.18},
        {FO_MUTE_BACK, 0, "a mute that comes back", -20, 0.67, 0.18},
        {FO_MUTE_FLICK, 0, "a mute on and off again", -23, 0.62, 0.32},
        {FO_JUMP, 2, "a bend of a tone at once", -14, 0.1, 0.14},
        {FO_SWEEP, 99, "a bend to and fro", -19, 0.1, 0.12},
        {FO_FAR, -12, "a bend an octave down", -8, 0.67, 0.10},
        {FO_BACK, 0, "a bend that returns", -21, 0.16, 0.06},
        {FO_BEND, 3, "synth_bend's", -16, 0.28, 0.09},
        {FO_BEND_BACK, 0, "synth_bend's, back to 0", -16, 0.15, 0.10},
        {FO_OCT, 12, "the octave up", 0.5, 0.26, 0.28},
        {FO_OCT_BACK, 0, "the octave down and back", -7, 0.33, 0.18},
        {FO_UP_BACK, 0, "the octave up and back", -2, 0.26, 0.28},
        {FO_R, 99, "a shorter release", -39, 0.08, 0.29},
        {FO_R_BACK, 99, "a shorter release and back", -35, 0.06, 0.33},
        {FO_HPF, 99, "the low cut up", -41, 0.09, 0.07},
        {FO_HPF_JUMP, 99, "the low cut at once", -19, 0.61, 0.27},
        {FO_HPF_BACK, 0, "the low cut and back", -26, 0.61, 0.18},
        {FO_E3, 99, "the decay shorter", -44, 0.07, 0.07},
        {FO_E3_BACK, 99, "the decay shorter and back", -44, 0.07, 0.07},
        {FO_E4, 0, "the pedal let up", -43, 0.05, 0.27},
        {FO_PEDAL, 0, "the pedal down", -44, 0.08, 0.06},
        {FO_E4_BACK, 99, "the pedal let up a moment", -42, 0.07, 0.05},
        {FO_VOL_BEND, 99, "the volume and a bend", -20, 0.09, 0.11},
        {FO_HPF_BEND, -12, "the low cut and a bend", -10, 0.46, 0.07},
        {FO_MUTE_BEND, 2, "a mute that comes back bent", -13, 0.62, 0.18},
        {FO_E3_R, 99, "the decay and the release", -35, 0.06, 0.33},
        {FO_E3_BEND, 2, "the decay with a bend", -15, 0.1, 0.14},
        {FO_OCT_E4, 0, "the octave and the pedal", -7, 0.37, 0.11},
        {FO_TREM, 99, "the track's LFO on the level", -13, 0.16, 0.15},
        {FO_VIB, 99, "the track's LFO on the pitch", -46, 0.07, 0.07},
        {FO_GLFO, 99, "the shared LFO on the level", -44, 0.07, 0.08},
        {FO_ENGINE, 99, "another engine on the track", -44, 0.07, 0.07},
    };
    static const struct { const char *name; int note, hold, damper; } AT[] = {
        {"grand", 40, 1500, 127}, {"ep200", 60, 1200, 127}, {"harp", 48, 1500, 110}, {"nylon", 64, 800, 127},
        {"steel", 76, 800, 127}, {"bass", 60, 2000, 127}};
    char what[96];
    printf("%-30s %8s %8s %6s %6s %6s %7s\n", "a slot follows", "error dB", "window", "still", "click", "cents", "change");
    for (int i = 0; i < (int)(sizeof FO / sizeof FO[0]); i++) {
        double err = -200.0, win = 0.0, click = 0.0, cents = 0.0, heard = -200.0, still = -200.0;
        const char *worst = "";
        int in = 1;
        for (int j = 0; j < (int)(sizeof AT / sizeof AT[0]); j++) {
            const int damper = FO[i].k == FO_PEDAL ? 100 : AT[j].damper;
            double e, w;
            follow_take(&A, 0, -1, AT[j].name, AT[j].note, AT[j].hold, damper);
            memcpy(&C, &A, sizeof C);
            follow_take(&A, 0, FO[i].k, AT[j].name, AT[j].note, AT[j].hold, damper);
            in &= follow_take(&B, TAIL_N, FO[i].k, AT[j].name, AT[j].note, AT[j].hold, damper);
            e = error_db(change), w = match(100, change).win;
            if (getenv("V"))
                printf("      %-28s %-6s %3d %8.1f %8.2f %6.3f\n", FO[i].what, AT[j].name, AT[j].note, e, w, clicks());
            if (e > err)
                err = e, worst = AT[j].name;
            win = fabs(w) > win ? fabs(w) : win;
            click = clicks() > click ? clicks() : click;
            if (FO[i].end < 99) {                /* (the pitch it comes to rest at) */
                const double c = fabs(cents_off(AT[j].note + FO[i].end, change + 70 * N));
                cents = c > cents ? c : cents;
            }
            for (uint32_t o = change + MS(20); o + MS(20) <= A.n; o += MS(20)) {   /* (where the voice is silent) */
                const double a = dbp(sum2(A.l + o, MS(20)) / MS(20)), b = dbp(sum2(B.l + o, MS(20)) / MS(20));
                if (a <= -72.0 && b > still)
                    still = b;
            }
            for (uint32_t o = change; o < A.n; o++)     /* (the change is there to be followed: against none) */
                C.l[o] -= A.l[o], C.r[o] -= A.r[o];
            e = dbp((sum2(C.l + change, A.n - change) + sum2(C.r + change, A.n - change)) / (double)A.n);
            heard = e > heard ? e : heard;
        }
        printf("%-30s %8.1f %8.2f %6.0f %6.3f %6.2f %7.1f  %s\n", FO[i].what, err, win, still, click, cents, heard, worst);
        snprintf(what, sizeof what, "a slot follows %s, as the voice", FO[i].what);
        check(what, in && err <= FO[i].err && win <= FO[i].win && cents < 0.4 && still < -66.0 &&
                        (heard > -60.0 || FO[i].k == FO_ENGINE || (FO[i].k >= FO_E3 && FO[i].k <= FO_E3_BACK)));
        snprintf(what, sizeof what, "a slot follows %s: no click", FO[i].what);
        check(what, click <= FO[i].click);
    }
}

/* ---- the slots ---- */
/* four tails in the slots, and a fifth note of another track, heard alone (the stems' mask) */
static void slots_full(void)
{
    int ok = 1, went = -1;
    sounds("grand");
    synth_host_solo = 2;
    for (int m = 0; m < 2; m++) {
        rec_t *o = m ? &B : &A;
        start(o, m ? TAIL_N : 0);
        for (int i = 0; i < TAIL_N; i++)
            synth_note_on(S, 0, 36 + 5 * i, 110, 0, (uint32_t)i + 1);
        synth_note_on(S, 1, 91, 110, 0, 9);
        go(o, RUNG);
        for (int i = 0; i < TAIL_N; i++)
            synth_note_off(S, 0, (uint32_t)i + 1);
        go(o, N);
        synth_note_off(S, 1, 9);
        for (int b = 0; b < 200; b++) {
            go(o, N);
            if (!m)
                continue;
            if (b == 0)
                ok &= slots_used() == TAIL_N && in_voice(91) >= 0 && in_pool(91) < 0;
            if (went < 0 && in_pool(91) >= 0)
                went = b;
        }
    }
    synth_host_solo = 0xFFFF;
    ok &= went > 10 && same(&A, &B, RUNG + (uint32_t)(went + 1) * N);
    printf("    the fifth tail waits %d ms for a slot; its error from there %.1f dB\n", went * 2560 / 441, error_db(RUNG));
    check("the slots full: the next tail stays in its voice, the full sound, until one is free",
          ok && error_db(RUNG) < -21.0);
}
/* a slot's next note after one of twelve beating partials, against the same note in a slot nothing rang in */
static void reused(void)
{
    static const char *const NAME[2] = {"grand", "harp"};
    int slot[2] = {-1, -1}, first = -1, gone = -1;
    float last = 0.0f;
    for (int m = 0; m < 2; m++) {
        rec_t *o = m ? &B : &A;
        sounds(NAME[0]);
        sound(1, NAME[1]);
        start(o, m ? TAIL_N : 0);
        synth_note_on(S, 0, 31, 120, 0, 1);
        go(o, RUNG);
        synth_note_off(S, 0, 1);
        for (int b = 0; b < 250; b++) {
            go(o, N);
            if (m && b == 0)
                first = in_pool(31);
            if (m && gone < 0 && !synth_voices_used(S))
                gone = b, last = peak(L, N);
        }
        synth_host_tails = TAIL_N;
        synth_note_on(S, 1, 79, 100, 0, 2);
        go(o, RUNG);
        synth_note_off(S, 1, 2);
        go(o, 1);
        slot[m] = in_pool(79);
        go(o, MS(400));
    }
    printf("    a slot ends by itself after %d ms, its last block's peak %.1f dBFS\n", gone * 2560 / 441,
           dbp((double)last * (double)last));
    check("a slot ends by itself, once inaudible", first == 0 && gone > 0 && last < 1e-3f);
    check("a slot's next note takes it, and nothing of the last one is in it", slot[0] == 0 && slot[1] == 0 &&
          !memcmp(A.l + RUNG + 250 * N, B.l + RUNG + 250 * N, (A.n - RUNG - 250 * N) * 4));
}
static void four_tails(int held)                 /* four in the slots, two blocks on, and with held a held note */
{
    sounds("grand");
    start(&B, TAIL_N);
    for (int i = 0; i < TAIL_N; i++)
        synth_note_on(S, 0, 36 + 5 * i, 110, 0, (uint32_t)i + 1);
    if (held)
        synth_note_on(S, 0, 60, 100, 0, 9);
    go(0, RUNG);
    for (int i = 0; i < TAIL_N; i++)
        synth_note_off(S, 0, (uint32_t)i + 1);
    go(0, 2 * N);
}
static void silenced(void)
{
    uint32_t i, heard = 0;
    int ok;
    four_tails(1);
    ok = slots_used() == TAIL_N;
    go(&B, N);
    synth_choke_all(S);
    B.n = 0;
    go(&B, MS(50));
    for (i = 0; i < B.n; i++)
        if (fabsf(B.l[i]) > 3e-4f || fabsf(B.r[i]) > 3e-4f)
            heard = i + 1;
    printf("    the panic: the slots and a held note under -70 dBFS after %.1f ms\n", (double)heard / 44.1);
    check("synth_choke_all: the slots silent within 8 ms, and free", ok && heard < MS(8) && !synth_voices_used(S));
    /* the low cut's own tail goes with the slot: ended by the panic, a slot goes to nothing with no step (the fade
     * itself over a loud low note: under one and a half times the tail's own largest) */
    sounds("bass");
    par[0][TP_HPF] = 90;
    start(&B, TAIL_N);
    synth_note_on(S, 0, 60, 120, 0, 1);
    go(0, MS(2000));
    synth_note_off(S, 0, 1);
    go(0, 2 * N);
    ok = slots_used() == 1;
    go(&B, 4 * N);
    synth_choke_all(S);
    i = B.n;
    go(&B, MS(20));
    while (heard = B.n, B.n > i && B.l[B.n - 1] == 0.0f)
        B.n--;
    printf("    the panic with the low cut on: %.1f dBFS at a slot's last sample, %d samples on; largest step %.2f\n",
           dbp((double)B.l[heard - 1] * (double)B.l[heard - 1]), (int)(heard - i),
           (double)(step(B.l + i - 1, heard - i + 2) / step(B.l, i)));
    check("synth_choke_all: with the low cut on a slot ends in silence, not on a step",
          ok && heard > i && fabsf(B.l[heard - 1]) < 3e-5f && step(B.l + i - 1, heard - i + 2) < 1.5f * step(B.l, i));
    four_tails(1);
    ok = slots_used() == TAIL_N;
    synth_cut(S);
    ok &= slots_used() == 0 && !synth_voices_used(S);
    go(&B, 4 * N);
    ok &= peak(B.l, B.n) == 0.0f && peak(B.r, B.n) == 0.0f;
    synth_note_on(S, 0, 48, 100, 0, 1);
    go(0, RUNG);
    synth_note_off(S, 0, 1);
    go(0, 1);
    check("synth_cut: the slots silent at once, and taken again", ok && in_pool(48) == 0);
}

/* ---- the load ---- */
static int quietest(void)                        /* the slot of the quietest tail not fading */
{
    int best = -1;
    for (int i = 0; i < TAIL_N; i++)
        if (synth_host_tail_note(S, i) >= 0 && !synth_host_tail_ending(S, i) &&
            (best < 0 || synth_host_tail_level(S, i) < synth_host_tail_level(S, best)))
            best = i;
    return best;
}
/* a held note, and two tails: one of 48, one of 55 much softer. The track's cost takes a new note over the line at 80 % */
static void two_tails(void)
{
    sounds("grand");
    start(&B, TAIL_N);
    synth_note_on(S, 0, 40, 100, 0, 1);
    synth_note_on(S, 0, 48, 120, 0, 2);
    synth_note_on(S, 0, 55, 20, 0, 3);
    go(0, RUNG);
    synth_note_off(S, 0, 2);
    synth_note_off(S, 0, 3);
    go(0, 2 * N);
    synth_host_track_cost(S, 0, 100.0f);
}
static void load_line(void)
{
    uint32_t was;
    int q, vi, ok, k;
    two_tails();
    was = synth_load_steals;
    synth_load_hint(S, 20, 1);
    synth_note_on(S, 0, 64, 100, 0, 4);
    check("under the load's line a new note leaves the slots alone", slots_used() == 2 && synth_load_steals == was &&
          !synth_host_tail_ending(S, in_pool(48)) && !synth_host_tail_ending(S, in_pool(55)) && in_voice(64) >= 0);
    two_tails();
    q = in_pool(55);
    ok = q >= 0 && q == quietest();
    was = synth_load_steals;
    synth_load_hint(S, 80, 1);
    synth_note_on(S, 0, 64, 100, 0, 4);
    vi = in_voice(64);
    ok &= synth_host_tail_ending(S, q) && !synth_host_tail_ending(S, in_pool(48));
    ok &= vi >= 0 && vi < NVOICE && !synth_host_voice_phase(S, vi) && synth_host_voice_astage(S, vi) == ENV_ATTACK;
    ok &= in_voice(40) >= 0 && synth_host_voice_astage(S, in_voice(40)) != ENV_RELEASE;
    check("past it the quietest tail gives way in its slot, the note takes a free voice", ok);
    check("... one load steal", synth_load_steals == was + 1);
    go(0, MS(8));
    check("... and the tail is gone within 8 ms, the other still there", in_pool(55) < 0 && in_pool(48) >= 0);
    {   /* a slot shows the voice's level from its first sample on */
        float amp[2];
        for (int m = 0; m < 2; m++) {
            sounds("grand");
            start(&B, m ? TAIL_N : 0);
            synth_note_on(S, 0, 48, 90, 0, 2);
            go(0, RUNG);
            synth_note_off(S, 0, 2);
            go(0, 1);
            amp[m] = m ? synth_host_tail_level(S, in_pool(48)) : synth_host_voice_amp(S, in_voice(48));
        }
        check("a slot's level is the voice's as it takes the note", fabsf(amp[1] - amp[0]) < 0.02f * amp[0]);
    }
    /* let go in the very gap the note starts in: the slots' levels are the voices' measure, so the same tail gives way */
    for (k = 0; k < 2; k++) {
        int fade[2] = {-1, -1};
        for (int m = 0; m < 2; m++) {
            sounds("grand");
            start(&B, m ? TAIL_N : 0);
            synth_note_on(S, 0, 48, 120, 0, 2);
            synth_note_on(S, 0, 55, 100, 0, 3);
            go(0, RUNG);
            synth_note_off(S, 0, k ? 3 : 2);
            go(0, 6 * N);
            synth_note_off(S, 0, k ? 2 : 3);
            synth_host_track_cost(S, 0, 100.0f);
            synth_load_hint(S, 80, 1);
            synth_note_on(S, 0, 64, 100, 0, 4);
            for (int i = 0; i < NVOICE; i++)
                if (synth_host_voice_phase(S, i))
                    fade[m] = fade[m] < 0 ? synth_host_voice_note(S, i) : 0;
            for (int i = 0; i < TAIL_N; i++)
                if (synth_host_tail_ending(S, i))
                    fade[m] = fade[m] < 0 ? synth_host_tail_note(S, i) : 0;
            if (m)
                printf("    let go six blocks before %.4f, just now %.4f; gives way: %d, without the pool %d\n",
                       (double)synth_host_tail_level(S, in_pool(k ? 55 : 48)), (double)synth_host_tail_level(S, in_pool(k ? 48 : 55)),
                       fade[1], fade[0]);
        }
        check("past it the tail that gives way is the one that would without the pool, one just let go beside it",
              fade[1] == (k ? 55 : 48) && fade[0] == fade[1]);
    }
    /* the guard's trim */
    two_tails();
    q = in_pool(55), k = in_pool(48);
    was = synth_load_trims;
    ok = synth_trim_tail(S) == 1 && synth_host_tail_ending(S, q) && !synth_host_tail_ending(S, k);
    go(0, 32);
    ok &= in_pool(55) == q;                      /* (still fading) */
    ok &= synth_trim_tail(S) == 1 && synth_host_tail_ending(S, k);
    ok &= synth_trim_tail(S) == 0;
    go(0, 32);
    ok &= synth_trim_tail(S) == 0 && synth_load_trims == was + 2;
    go(0, MS(10));
    check("synth_trim_tail takes the quietest slot, each slot once, and a held note never",
          ok && !slots_used() && in_voice(40) >= 0);
}
/* ---- the stretches' lengths ---- */
/* six tracks' notes, their starts and releases at the same frames however the time between is cut */
static void script(rec_t *o, int slots)
{
    static const char *const NAME[6] = {"grand", "ep200", "harp", "nylon", "steel", "bass"};
    static const uint8_t NOTE[8] = {36, 60, 79, 52, 64, 33, 88, 45};
    sounds("grand");
    for (int t = 0; t < 6; t++)
        sound(t, NAME[t]);
    start(o, slots);
    for (int i = 0; i < 24; i++) {
        synth_note_on(S, i % 6, NOTE[i % 8] + i / 8, 60 + 2 * i, 0, (uint32_t)i + 1);
        go(o, 2000 + 111 * (uint32_t)(i % 5));
        if (i >= 5)
            synth_note_off(S, (i - 5) % 6, (uint32_t)(i - 4));
        go(o, 1501);
    }
}
static float apart(void)                         /* the largest difference of B from A */
{
    float d = 0.0f;
    for (uint32_t i = 0; i < A.n; i++)
        d = fabsf(A.l[i] - B.l[i]) > d ? fabsf(A.l[i] - B.l[i]) : d;
    return d;
}
/* a slot's samples are the same whatever the stretches, as a voice's are, but for its gains' ramps, which add up in other
 * parts */
static void lengths(void)
{
    static const int ODD[] = {1, 37, 218, 3, 129, 64, 7, 255, 96, 0}, SHORT[] = {32, 0}, ONES[] = {1, 0}, LONG[] = {255, 0};
    static const int *const CUT[4] = {ODD, SHORT, ONES, LONG};
    static const char *const LAP[4] = {"1 to 255", "32", "1", "255"}, *const NAME[5] = {"grand", "nylon", "bass", "far choir", "low swell"};
    static const int NOTE[3] = {33, 57, 84};
    char what[96];
    for (int k = 0; k < 4; k++) {
        int full = 1;
        float d = 0.0f;
        for (int i = 0; i < 15; i++)
            for (int m = 0; m < 2; m++) {
                sounds(NAME[i / 3]);
                for (int o = 0; o < 2; o++) {
                    rec_t *x = o ? &B : &A;
                    cuts = o ? CUT[k] : WHOLE;
                    start(x, m ? TAIL_N : 0);
                    synth_note_on(S, 0, NOTE[i % 3], 100, 0, 1);
                    go(x, RUNG + 43);
                    synth_note_off(S, 0, 1);
                    go(x, MS(700));
                }
                if (!m)
                    full &= same(&A, &B, A.n);
                else
                    d = apart() > d ? apart() : d;
            }
        printf("    a slot's the most apart: %.1f dBFS\n", dbp((double)d * (double)d));
        snprintf(what, sizeof what, "stretches of %s against 256: a voice's samples the same", LAP[k]);
        check(what, full);
        snprintf(what, sizeof what, "stretches of %s against 256: a slot's the same, to its end", LAP[k]);
        check(what, d < 1e-5f);                  /* (its end is a ramp, which adds up in other parts: rounding) */
    }
    for (int k = 0; k < 4; k++) {                /* (while it follows. A pitch_c in motion is left out: a voice's
                                                  * bend is drawn a stretch at a time, so it moves with the lengths) */
        static const int MOVE[3] = {FO_VOL, FO_HPF, FO_OCT_E4};
        int full = 1;
        float d = 0.0f;
        for (int i = 0; i < 3; i++)
            for (int m = 0; m < 2; m++) {
                cuts = WHOLE;
                follow_take(&A, m ? TAIL_N : 0, MOVE[i], "grand", 40, 1500, 127);
                cuts = CUT[k];
                follow_take(&B, m ? TAIL_N : 0, MOVE[i], "grand", 40, 1500, 127);
                if (!m)
                    full &= same(&A, &B, A.n);
                else
                    d = apart() > d ? apart() : d;
            }
        snprintf(what, sizeof what, "stretches of %s against 256: a slot that follows the same, as a voice", LAP[k]);
        check(what, full && d < 1e-5f);          /* (the gains' ramp adds up in other parts: rounding) */
    }
    for (int k = 0; k < 4; k += 3) {             /* (many at once, the notes at any place in a chunk) */
        float d[2];
        for (int m = 0; m < 2; m++) {
            cuts = WHOLE;
            script(&A, m ? TAIL_N : 0);
            cuts = CUT[k];
            script(&B, m ? TAIL_N : 0);
            d[m] = apart();
        }
        snprintf(what, sizeof what, "stretches of %s against 256: six tracks, the slots' ends apart alone", LAP[k]);
        check(what, d[0] == 0.0f && d[1] < 4e-4f);
    }
    cuts = WHOLE;
}

/* ---- random playing ---- */
/* every sound among the tracks, their knobs, locks, bends, the load and the voices' cap moved: the synth's own check of
 * its set, the sinks' flags, finite samples; and the sanitizers' build of this file */
static uint32_t rng = 1;
static uint32_t rnd(uint32_t n)
{
    rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5;
    return (rng >> 8) % n;
}
typedef struct { uint32_t taken, most; int finite, ended; float peak; } play_t;
static play_t play(int slots, int retrig, int sung)   /* retrig 0: that mode is left out (retrig_next's case); sung: choirs */
{
    static const char *const NAME[2][8] = {{"grand", "ep200", "harp", "nylon", "steel", "bass", "cello", "e-piano"},
                                           {"aah pad", "far choir", "low swell", "vox brass", "monastery", "dew", "steel", "vox keys"}};
    static const uint16_t KNOB[2][13] = {{TP_VOLUME, TP_PAN, TP_OCT, TP_R, TP_HPF, TP_E3, TP_E4, TP_X1, TP_FTYPE, TP_CTYPE, TP_LTYPE,
                                          TP_VMODE, TP_PORTA},
                                         {TP_VOLUME, TP_CUT, TP_OCT, TP_R, TP_RES, TP_E1, TP_E2, TP_X4, TP_FTYPE, TP_X1, TP_LTYPE,
                                          TP_VMODE, TP_PORTA}};
    static const uint8_t TOPS[2][13] = {{128, 128, 5, 128, 100, 128, 128, 128, NFT, NCT, NLT, NVM, 90},
                                        {128, 128, 5, 128, 128, 128, 128, 128, NFT, 128, NLT, NVM, 90}};
    const uint16_t *const KNOBS = KNOB[sung];
    const uint8_t *const TOP = TOPS[sung];
    enum { NK = 13, FOLLOWED = 8 };
    uint32_t held[NTRK] = {0}, tag = 0;
    play_t p = {0, 0, 1, 0, 0.0f};
    memset(par, 0, sizeof par);
    for (int t = 0; t < NTRK; t++)
        sound(t, NAME[sung][t]);
    start(&B, slots);
    rng = 1;
    for (int e = 0; e < (sung ? 5000 : 12000); e++) {   /* (a hybrid's note waits for its slot: the pool fills less often) */
        const int t = (int)rnd(NTRK);
        perf_t *f = synth_perf(S, t);
        const uint32_t was = (uint32_t)slots_used();
        switch (rnd(24)) {
        case 0:
        case 1:
        case 2:
        case 3:
        case 4: {
            const uint32_t k = rnd(8) ? rnd(FOLLOWED) : rnd(NK);
            const int v = rnd(3) ? (int)rnd(TOP[k]) : LOCK_NONE;
            synth_lock(S, t, KNOBS[k], !retrig && KNOBS[k] == TP_VMODE && v == VM_RETRIG ? VM_MONO : v);
            break;
        }
        case 5: f->pitch_c = (int16_t)(rnd(2) ? 0 : (int)rnd(2400) - 1200); break;
        case 6: synth_bend(S, t, rnd(2) ? 0 : (int)rnd(2400) - 1200); break;
        case 7: f->mute = (uint8_t)(rnd(3) ? 0 : rnd(4)), f->pan = (int8_t)(rnd(2) ? 0 : (int)rnd(128) - 64); break;
        case 8: synth_load_hint(S, rnd(110), (int)rnd(2)); break;
        case 9: if (!rnd(4)) synth_trim_tail(S); break;
        case 10: synth_limit(S, rnd(3) ? NVOICE : 1 + (int)rnd(NVOICE)); synth_tails_shut(S, !rnd(6)); break;
        case 11: if (!rnd(20)) synth_choke_all(S); else if (!rnd(20)) synth_cut(S); else if (!rnd(10)) synth_all_off(S, t); break;
        case 12: par[SY_GLFO_TRK][TP_LTYPE] = (uint8_t)(rnd(3) ? 0 : 1 + rnd(NGS));
            par[SY_GLFO_TRK][TP_LX] = (uint8_t)rnd(16); break;
        default:
            if (held[t])
                synth_note_off(S, t, held[t]);
            held[t] = 0;
            if (rnd(3))
                synth_note_on(S, t, 24 + (int)rnd(80), 1 + (int)rnd(127), 0, held[t] = ++tag);
        }
        for (uint32_t k = 1 + rnd(4); k; k--) {
            go(0, 1 + rnd(N));
            for (int i = 0; i < N; i++)
                p.finite &= isfinite(L[i]) && isfinite(R[i]) && isfinite(S1[i]) && isfinite(S2[i]);
            p.peak = peak(L, N) > p.peak ? peak(L, N) : p.peak;
        }
        p.taken += (uint32_t)slots_used() > was;
        p.most = (uint32_t)slots_used() > p.most ? (uint32_t)slots_used() : p.most;
        if (e % 250 == 249)
            for (int i = 0; i < NTRK; i++)
                for (int k = 0; k < NK; k++)
                    synth_lock(S, i, KNOBS[k], LOCK_NONE);
    }
    /* the keys let go and nothing choked: what rings ends by itself, whatever the locks are at */
    synth_load_hint(S, 0, 1);
    synth_tails_shut(S, 0);
    synth_all_off(S, -1);
    for (int b = 0; b < 172 * 14 && !p.ended; b++) {
        go(0, N);
        p.ended = !synth_voices_used(S);
    }
    return p;
}
static int random_playing(int retrig, int sung)
{
    const play_t a = play(0, retrig, sung), b = play(TAIL_N, retrig, sung);
    printf("    random playing: %u notes into the slots, %u at most; peak %.2f, without the pool %.2f\n", (unsigned)b.taken,
           (unsigned)b.most, (double)b.peak, (double)a.peak);
    return a.finite && b.finite && !fq_flag_take() && b.peak < 1.5f * a.peak &&
           b.most == TAIL_N && b.taken > 100 && a.ended && b.ended;
}
static int random_retrig(void) { return random_playing(1, 0); }
/* let go early: a partial's rate changes at two places in its record, and in the first of them it may grow; the full voice
 * goes from one to the next as it rings (hybrid.c hyb_stage) */
static void stages(void)
{
    static const struct { const char *name; int note, hold; } AT[] = {
        {"nylon", 90, 30}, {"bass", 90, 60}, {"nylon", 72, 120}, {"grand", 96, 120}, {"ep200", 97, 60}};
    char what[96];
    for (int i = 0; i < (int)(sizeof AT / sizeof AT[0]); i++) {
        const uint32_t at = MS(AT[i].hold);
        match_t m;
        float pk;
        sounds(AT[i].name);
        pair(AT[i].note, 100, at, MS(3500));
        m = match(AT[i].note, at);
        pk = peak(B.l + at, B.n - at);
        printf("    %s %d held %d ms: error %.1f dB, window %.1f dB, over in %u ms (the voice %u), peak %.3f (%.3f)\n", AT[i].name,
               AT[i].note, AT[i].hold, m.err, m.win, (end_of(&B) - at) * 10 / 441, (end_of(&A) - at) * 10 / 441, (double)pk,
               (double)peak(A.l + at, A.n - at));
        snprintf(what, sizeof what, "%s %d held %d ms: no louder than the full tail", AT[i].name, AT[i].note, AT[i].hold);
        check(what, pk <= 1.05f * peak(A.l + at, A.n - at));
        snprintf(what, sizeof what, "%s %d held %d ms: its tail as the full one", AT[i].name, AT[i].note, AT[i].hold);
        check(what, m.err < -17.0 && fabs(m.win) < 3.0);
    }
}
/* the hand-over at every place in two chunks (the resonators' half sample, the beats' cell, the envelope's sub-block) */
static void places(void)
{
    static const struct { const char *name; int note; double err; } AT[] = {
        {"grand", 60, -44}, {"harp", 33, -56}, {"steel", 84, -42}};
    char what[96];
    for (int i = 0; i < (int)(sizeof AT / sizeof AT[0]); i++) {
        double worst = -200.0, st = 0.0;
        int moved = 1;
        sounds(AT[i].name);
        for (uint32_t k = 0; k < 128; k++) {
            const uint32_t hold = MS(1200) + k;
            moved &= pair(AT[i].note, 100, hold, MS(150));
            worst = error_db(hold) > worst ? error_db(hold) : worst;
            st = match(AT[i].note, hold).step > st ? match(AT[i].note, hold).step : st;
        }
        printf("    %s %d let go at each of 128 frames: error %.1f dB at most, step %.3f\n", AT[i].name, AT[i].note, worst, st);
        snprintf(what, sizeof what, "%s %d: the same wherever in a chunk it is let go", AT[i].name, AT[i].note);
        check(what, moved && worst < AT[i].err && st < 1.05);
    }
}
/* a gain on its way as the note goes: the slot takes it on from where the voice had it, wherever in a chunk */
static double top_step(const rec_t *o, uint32_t at, uint32_t n)
{
    double m = 0.0;
    for (uint32_t k = at; k < at + n; k++)
        m = fmax(m, fabs((double)o->l[k + 1] - (double)o->l[k]));
    return m;
}
static void gain_moving(const char *name, int note, double most)   /* most: in parts of the voice's largest step */
{
    static const struct { const char *what; int from, to, mute; } T[] = {
        {"the volume down", 110, 20, 0}, {"the volume up", 30, 120, 0}, {"a mute", 110, 110, 1}};
    char what[96];
    for (int i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        double worst = 0.0, lvl = 0.0;
        int went = 1;
        for (uint32_t k = 0; k < 64; k += 3) {   /* (frames from the change to the release) */
            double st[2] = {0, 0};
            for (int m = 0; m < 2; m++) {
                rec_t *o = m ? &B : &A;
                sounds(name);
                par[0][TP_VOLUME] = (uint8_t)T[i].from, par[0][TP_R] = 110;
                start(o, m ? TAIL_N : 0);
                synth_note_on(S, 0, note, 120, 0, 1);
                go(o, RUNG);
                synth_lock(S, 0, TP_VOLUME, T[i].to);
                synth_perf(S, 0)->mute = (uint8_t)T[i].mute;
                go(o, k + 1);
                synth_note_off(S, 0, 1);
                go(o, MS(20));
                went &= !m || slots_used() == 1;
                st[m] = top_step(o, RUNG, MS(19));
                synth_perf(S, 0)->mute = 0;
            }
            worst = fmax(worst, st[1] / st[0]);
            lvl = fmax(lvl, st[1]);
        }
        printf("    %s, %s as the note goes: the largest step %.5f, %.3f of the voice's\n", name, T[i].what, lvl, worst);
        snprintf(what, sizeof what, "%s, %s as the note goes to a slot: no click", name, T[i].what);
        check(what, went && worst < most);       /* (the grand itself moves by 0.0036 a sample, the choir by 0.026) */
    }
}
/* where a slot ends: no louder than a voice does, a deep beat or a drive after it too */
static void ends(void)
{
    static const struct { const char *name; int motion, drive; } T[] = {
        {"harp", 64, 0}, {"harp", 100, 0}, {"harp", 100, 127}, {"grand", 100, 127},
        {"aah pad", 40, 0}, {"far choir", 40, 0}, {"low swell", 40, 0}, {"aah pad", 40, 127}};
    char what[96];
    for (int i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        double e[2] = {0, 0};
        for (int note = 36; note <= 76; note += 8) {
            sounds(T[i].name);
            par[0][TP_X2] = (uint8_t)T[i].motion, par[0][TP_VOLUME] = 127, par[0][TP_R] = 90;
            if (T[i].drive)
                par[0][TP_CTYPE] = CT_DRIVE, par[0][TP_CAMT] = 127, par[0][TP_CTONE] = 64, par[0][TP_CMIX] = 127;
            pair(note, 110, RUNG, LEN - RUNG - N);
            for (int m = 0; m < 2; m++) {
                const rec_t *o = m ? &B : &A;
                uint32_t k = o->n;
                while (k > RUNG && o->l[k - 1] == 0.0f)
                    k--;
                if (k + 64 < o->n)               /* (it ended in the take) */
                    e[m] = fmax(e[m], (double)peak(o->l + k - 44, 44));
            }
        }
        printf("    %s, motion %d, drive %d: its last millisecond at most %.6f, a voice's %.6f\n", T[i].name, T[i].motion,
               T[i].drive, e[1], e[0]);
        snprintf(what, sizeof what, "%s, motion %d, drive %d: ends as quietly as a voice", T[i].name, T[i].motion, T[i].drive);
        check(what, e[1] < fmax(e[0] * 1.5, 1.5e-4));
    }
}
/* a filter, ring or tape put on a track by hand: its tails fade out in about 60 ms, without a step, and another track's ring
 * on. A character of the bus (drive) leaves them */
static void put_on(void)
{
    static const struct { const char *what; int p, v, p2, v2, away; } T[] = {
        {"a filter", TP_FTYPE, FT_LP24, -1, 0, 1}, {"ring", TP_CTYPE, CT_RING, TP_CMIX, 127, 1},
        {"tape", TP_CTYPE, CT_TAPE, TP_CMIX, 127, 1}, {"tape, its mix at 0", TP_CTYPE, CT_TAPE, TP_CMIX, 0, 0},
        {"drive", TP_CTYPE, CT_DRIVE, TP_CMIX, 127, 0}};
    char what[96];
    for (int i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        double was = 0.0, now = 0.0;
        sounds("steel");
        par[0][TP_R] = par[1][TP_R] = 127;
        start(&B, TAIL_N);
        synth_note_on(S, 0, 52, 110, 0, 1);
        synth_note_on(S, 1, 64, 110, 0, 2);
        go(&B, RUNG);
        synth_note_off(S, 0, 1);
        synth_note_off(S, 1, 2);
        go(&B, 4 * N);
        const int went = slots_used() == 2;
        const uint32_t at = B.n;
        par[0][T[i].p] = (uint8_t)T[i].v;
        if (T[i].p2 >= 0)
            par[0][T[i].p2] = (uint8_t)T[i].v2;
        go(&B, MS(40));
        const int early = slots_used();
        go(&B, MS(40));
        for (uint32_t k = at - MS(40); k < at; k++)
            was = fmax(was, fabs((double)B.l[k + 1] - (double)B.l[k]));
        for (uint32_t k = at; k < at + MS(79); k++)
            now = fmax(now, fabs((double)B.l[k + 1] - (double)B.l[k]));
        printf("    %s put on: slots %d, then %d; the largest step %.5f, %.5f before\n", T[i].what, early, slots_used(), now, was);
        snprintf(what, sizeof what, "%s put on by hand: %s", T[i].what, T[i].away ? "its track's tail fades out" : "the tail rings on");
        check(what, went && early == 2 && slots_used() == (T[i].away ? 1 : 2) && now < was * 1.05);
    }
}
/* a carried note keeps the damping of the key it was struck at, and a damper or bend moved under its tail scales that */
static void carried(void)
{
    static const struct { const char *name; int from, to, damper, bend; } T[] = {
        {"grand", 91, 84, 127, 0}, {"grand", 91, 84, -1, 1200}, {"grand", 91, 84, -1, 500}, {"harp", 91, 84, 127, 0},
        {"grand", 24, 60, 127, 0}, {"grand", 91, 84, -1, 0}, {"steel", 60, 95, 0, 0}};
    for (int i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        double p[2] = {0, 0}, end[2] = {0, 0};
        int went = 0;
        char what[96];
        sounds(T[i].name);
        par[0][TP_VMODE] = VM_CARRY;
        par[0][TP_PORTA] = 0;
        par[0][TP_R] = 110;
        for (int m = 0; m < 2; m++) {
            rec_t *o = m ? &B : &A;
            start(o, m ? TAIL_N : 0);
            synth_note_on(S, 0, T[i].from, 110, 0, 1u | 1u << TAG_CID_SHIFT);
            go(o, MS(300));
            synth_note_on(S, 0, T[i].to, 110, 0, 2u | 2u << TAG_CID_SHIFT);
            go(o, MS(1200));
            synth_note_off(S, 0, 2);
            const uint32_t at = o->n;
            go(o, 2 * N);
            went = m && slots_used() == 1;
            if (T[i].damper >= 0)
                synth_lock(S, 0, TP_E4, T[i].damper);
            if (T[i].bend)
                synth_bend(S, 0, T[i].bend);
            go(o, MS(2000));
            p[m] = (double)peak(o->l + at, o->n - at);
            end[m] = (double)peak(o->l + o->n - MS(200), MS(200));
        }
        printf("    %s %d carried to %d, damper %d, bend %d: peak %.5f (the voice %.5f), at the end %.6f (%.6f)\n", T[i].name,
               T[i].from, T[i].to, T[i].damper, T[i].bend, p[1], p[0], end[1], end[0]);
        snprintf(what, sizeof what, "%s %d carried to %d, damper %d, bend %d: its tail as the voice's", T[i].name, T[i].from,
                 T[i].to, T[i].damper, T[i].bend);
        check(what, went && p[1] < p[0] * 1.2 + 1e-4 && end[1] < end[0] * 1.5 + 1e-4);
    }
}
/* a beat deeper than its partial turns it over: no radius follows that, so the note stays in its voice */
static void deep_beats(void)
{
    static const int X[] = {64, 90, 100, 110, 127};
    char what[96];
    for (int i = 0; i < (int)(sizeof X / sizeof X[0]); i++) {
        sounds("grand");
        par[0][TP_X2] = (uint8_t)X[i];
        par[0][TP_E4] = par[0][TP_R] = 127;
        const int moved = pair(60, 100, RUNG, MS(2500));
        const match_t m = match(60, RUNG);
        printf("    grand 60, motion %d: %s, error %.1f dB, window %.2f dB\n", X[i], moved ? "a slot" : "its voice", m.err, m.win);
        snprintf(what, sizeof what, "grand 60, motion %d: as the full voice", X[i]);
        check(what, fabs(m.win) < 0.6 && (moved || X[i] > 100));
    }
}
/* a mono track's voice struck again in place is the newest, not as old as its first key: a held note that must go is another's */
static void rekeyed(void)
{
    sounds("ep200");
    par[0][TP_VMODE] = VM_MONO;
    start(&C, 0);
    synth_note_on(S, 0, 40, 100, 0, 1);
    go(&C, MS(20));
    for (int i = 0; i < 15; i++)
        synth_note_on(S, 1 + i / 8, 50 + i, 100, 0, (uint32_t)(10 + i));
    go(&C, MS(20));
    synth_note_off(S, 0, 1);
    go(&C, N);
    synth_note_on(S, 0, 43, 100, 0, 2);
    go(&C, N);
    const int full = synth_voices_used(S) == NVOICE && in_voice(43) >= 0;
    synth_note_on(S, 3, 80, 100, 0, 30);
    go(&C, MS(60));
    check("a mono voice struck again is not the oldest held note", full && in_voice(80) >= 0 && in_voice(43) >= 0);
}
#include "tail_test_pulse.h"                  /* the pulse's */
#include "tail_vox.inc"
/* the bowed and blown notes, whose partials do not fall of themselves: their vibrato and its flicker go on in the slot, the
 * breath's drift does not: the voice itself with other noise is 2 to 5 dB away, by the bands. Let go early, late and as the vibrato comes in; and
 * what moves as they ring. Then the bass, whose partials' rates change after most of its notes are let go */
static void sustained(void)
{
    static const char *const NAME[] = {"cello", "violin", "trumpet", "flute"};
    static const struct { int k, damper; const char *what; } MV[] = {
        {FO_NONE, 0, "nothing moves"}, {FO_NONE, 127, "no damper"}, {FO_SWEEP, 0, "a bend"}, {FO_OCT_BACK, 0, "an octave and back"}, {FO_R, 0, "R"},
        {FO_VOL, 0, "the volume"}, {FO_PEDAL, 0, "the damper lifted"}, {FO_X1, 127, "X1, the vibrato's rate"},
        {FO_X2, 127, "X2, more vibrato"}, {FO_X2_OFF, 127, "X2, no vibrato"}};
    static const int HOLD[] = {150, 300, 700, 2000};
    char what[96];
    for (int i = 0; i < 4; i++) {
        double bands = 0.0, level = 0.0, st = 0.0;
        int in = 1;
        for (int note = 40; note <= 88; note += 12)
            for (int h = 0; h < 4; h++) {
                vmatch_t m;
                for (int w = 0; w < 2; w++) {
                    rec_t *o = w ? &B : &A;
                    sounds(NAME[i]);
                    start(o, w ? TAIL_N : 0);
                    synth_note_on(S, 0, note, 100, 0, 1);
                    go(o, MS(HOLD[h]));
                    synth_note_off(S, 0, 1);
                    go(o, 40 * N);
                    in &= !w || HOLD[h] < 300 || (in_pool(note) >= 0 || in_voice(note) < 0);
                    go(o, 60 * N);
                }
                m = vmatch(&A, &B, MS(HOLD[h]));
                bands = fmax(bands, m.bands), level = fmax(level, fabs(m.level)), st = fmax(st, m.step);
            }
        printf("    %s: bands %.2f dB, window %.2f dB, step %.2f at most\n", NAME[i], bands, level, st);
        snprintf(what, sizeof what, "%s: a slot rings as the voice, with its vibrato", NAME[i]);
        check(what, in && bands < (i < 2 ? 1.5 : 2.5) && level < (i < 2 ? 1.2 : 2.5) && st < 1.1);
    }
    for (int k = 0; k < (int)(sizeof MV / sizeof MV[0]); k++) {
        double bands = 0.0, level = 0.0;
        int in = 1;
        for (int i = 0; i < 4; i++) {
            vmatch_t m;
            follow_take(&A, 0, MV[k].k, NAME[i], 64, 700, MV[k].damper);
            in &= follow_take(&B, TAIL_N, MV[k].k, NAME[i], 64, 700, MV[k].damper);
            m = vmatch(&A, &B, change);
            bands = fmax(bands, m.bands), level = fmax(level, fabs(m.level));
        }
        printf("    held sounds, %s: bands %.2f dB, window %.2f dB at most\n", MV[k].what, bands, level);
        snprintf(what, sizeof what, "bowed and blown notes in a slot follow: %s", MV[k].what);
        check(what, in && bands < (MV[k].k == FO_X2_OFF ? 1.6 : 2.6) && level < 2.6);
    }
    for (int k = 0; k < 4; k++) {                    /* (let go as it swells, the knob or the pitch moves its growth no more
                                                      * than the voice's) */
        static const struct { int k, damper; const char *what; } SW[] = {
            {FO_OCT, 127, "the octave up"}, {FO_OCT_BACK, 127, "an octave and back"}, {FO_E3, 127, "the decay"},
            {FO_SWEEP, 127, "a bend"}};
        double bands = 0.0, level = 0.0;
        int in = 0;
        for (int i = 0; i < 4; i++)
            for (int note = 55; note <= 83; note += 14)
                for (int h = 110; h <= 290; h += 90) {
                    vmatch_t m;
                    follow_take(&A, 0, SW[k].k, NAME[i], note, h, SW[k].damper);
                    in += follow_take(&B, TAIL_N, SW[k].k, NAME[i], note, h, SW[k].damper);
                    m = vmatch(&A, &B, change);
                    bands = fmax(bands, m.bands), level = fmax(level, fabs(m.level));
                }
        printf("    held sounds let go as they swell, %s: %d in slots, bands %.2f dB, window %.2f dB at most\n", SW[k].what, in,
               bands, level);
        snprintf(what, sizeof what, "bowed and blown notes let go as they swell: %s", SW[k].what);
        check(what, in >= 24 && (bands < 3.0 || !k) && level < 3.2);   /* (the octave up: a slot keeps the partials a
                                                      * voice has no phasor for, 20 dB down and more) */
    }
    for (int note = 36; note <= 84; note += 12) {
        double worst = 0.0;
        int in = 0;
        for (int h = 520; h <= 1180; h += 110) {
            vmatch_t m;
            for (int w = 0; w < 2; w++) {
                rec_t *o = w ? &B : &A;
                sounds("bass");
                start(o, w ? TAIL_N : 0);
                synth_note_on(S, 0, note, 100, 0, 1);
                go(o, MS(h));
                synth_note_off(S, 0, 1);
                for (int b = 0; b < 100; b++)
                    go(o, N), in |= w && in_pool(note) >= 0 ? 1 << h / 110 : 0;
            }
            m = vmatch(&A, &B, MS(h));
            worst = fmax(worst, fabs(m.level));
        }
        snprintf(what, sizeof what, "bass %d let go before its partials settle: a slot takes them, as the voice", note);
        check(what, worst < 0.1 && __builtin_popcount((unsigned)in) >= 3);
    }
    {   /* (where a song can move the damper: a note waits for its partials' last rate, and a pedal then finds it right) */
        static const char *const KEYED[] = {"grand", "harp", "bass", "steel"};
        double worst[2] = {0.0, 0.0};
        for (int late = 0; late < 2; late++)
            for (int i = 0; i < 4; i++)
                for (int note = 46; note <= 82; note += 12)
                    for (int h = 200; h <= 800; h += 200) {
                        vmatch_t m;
                        song_late = late;
                        follow_take(&A, 0, FO_PEDAL, KEYED[i], note, h, 0);
                        follow_take(&B, TAIL_N, FO_PEDAL, KEYED[i], note, h, 0);
                        song_late = 0;
                        m = vmatch(&A, &B, change);
                        worst[late] = fmax(worst[late], fabs(m.level));
                    }
        printf("    the damper lifted by a lock, on a note let go early: %.2f dB at most (%.2f by hand)\n", worst[1], worst[0]);
        check("a song's lock on the damper finds a note let go early as the voice has it", worst[1] < 0.3 && worst[0] > 1.0);
    }
}
/* the strongest line above lo Hz in VF samples of x */
static double top_line(const float *x, double lo)
{
    static double re[VF], im[VF];
    double best = 0.0;
    int at = 0;
    for (int i = 0; i < VF; i++)
        re[i] = (double)x[i] * (0.5 - 0.5 * cos(2.0 * M_PI * i / VF)), im[i] = 0.0;
    vf_fft(re, im);
    for (int i = (int)(lo * VF / 44100.0); i < VF / 2; i++)
        if (re[i] * re[i] + im[i] * im[i] > best)
            best = re[i] * re[i] + im[i] * im[i], at = i;
    return at * 44100.0 / VF;
}
/* an interval of two octaves, taken two more up, past the longest step a phase may have, and back: as high as it was */
static void pulse_top(void)
{
    int ok = 1;
    for (int note = 84; note <= 92; note += 4) {
        double at[2];
        for (int k = 0; k < 2; k++) {
            psound(&(psound_t){"supersaw", 127, TP_X1, 49, TP_X4, 127});
            par[0][TP_E2] = par[0][TP_E3] = 0, par[0][TP_CUT] = 127;
            start(&A, k ? TAIL_N : 0);
            synth_note_on(S, 0, note, 100, 0, 1);
            go(&A, MS(300));
            synth_note_off(S, 0, 1);
            go(&A, 4 * N);
            ok &= slots_used() == k;
            synth_lock(S, 0, TP_OCT, 4);
            go(&A, 10 * N);
            synth_lock(S, 0, TP_OCT, LOCK_NONE);
            go(&A, 30 * N);
            at[k] = top_line(A.l + A.n - VF, 1320.0 * pow(2.0, (note - 69) / 12.0));
        }
        printf("    pulse %d, two octaves over it, up two and back: %.0f Hz in its voice, %.0f in a slot\n", note, at[0], at[1]);
        ok &= fabs(at[1] / at[0] - 1.0) < 0.01;
    }
    check("a pulse slot's interval past the top and back: the pitch it had", ok);
}
/* a mode locked to one voice on some steps: a held note that took the voice of its last note, gone to a slot, is not the next
 * such key's to take */
static void mode_returns(void)
{
    static const char *const NAME[3] = {"supersaw", "aah pad", "grand"};
    static const uint8_t MODE[3] = {VM_MONO, VM_LEGATO, VM_RETRIG};
    int held = 1;
    for (int p = 0; p < 3; p++)
        for (int k = 0; k < 3; k++) {
            poly(NAME[p]);
            par[0][TP_R] = 110;
            start(&A, TAIL_N);
            synth_lock(S, 0, TP_VMODE, MODE[k]);
            synth_note_on(S, 0, 40, 100, 0, 1);
            go(0, MS(1500));
            synth_note_off(S, 0, 1);
            synth_lock(S, 0, TP_VMODE, LOCK_NONE);
            go(0, 4 * N);
            synth_note_on(S, 0, 60, 100, 0, 2);
            go(0, MS(200));
            synth_lock(S, 0, TP_VMODE, MODE[k]);
            synth_note_on(S, 0, 67, 100, 0, 3);
            go(0, MS(60));
            held &= in_pool(40) >= 0 && in_voice(60) >= 0 && in_voice(67) >= 0;
        }
    check("a voice mode locked and back: the note held between them stays", held);
}
int main(void)
{
    res_base();
    hyb_bank_hook_set(instr_find);
    hyb_resolve_all();
    check("every voice and slot at the sinks' limit does not wrap a bus", (uint64_t)NITEM * (FQ_LIM_RAW - 1) <= INT32_MAX);
    matches();
    places();
    stages();
    stays();
    attacks();
    stolen();
    drive_after();
    one_voice();
    gain_moving("grand", 48, 1.25);
    gain_moving("aah pad", 57, 1.5);   /* (the voice's glide falls away sooner than the slot's line) */
    ends();
    put_on();
    carried();
    deep_beats();
    rekeyed();
    sustained();
    vox_matches();
    vox_places();
    vox_stays();
    vox_follows();
    vox_put_on();
    check("a retrig track's next key, struck as the last is let go, sounds", survives(retrig_next));
    mode_returns();
    pulse_top();
    follows();
    slots_full();
    reused();
    silenced();
    load_line();
    lengths();
    check("random playing: finite, bounded, every slot used and all of them end", random_playing(0, 0));
    check("random playing, choirs: finite, bounded, every slot used and all of them end", random_playing(0, 1));
    check("random playing, retrig among the modes", survives(random_retrig));
    pulse_tails();
    if (bad)
        printf("tail_test: %d FAILED\n", bad);
    else
        printf("tail_test: all passed\n");
    return bad != 0;
}
