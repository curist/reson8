/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 sequencer tests: a recording sink logs every event with its sample time; each test builds a
 * pattern, runs the sequencer the way the engine does (seq_until_event / seq_advance) and checks the
 * log. Prints "ok name" per test; exits 1 on the first failure. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "seq.h"
#define CHORDS_TABLES                  /* (chords.h: synth.c defines them in the firmware; no synth here) */
#include "chords.h"

enum { E_ON, E_OFF, E_DRUM, E_LOCK, E_BEND, E_PUNCH, E_MIDI, E_STEP, E_SCENE, E_METRO, E_PAN, E_DOFF, E_GHOST };
typedef struct {
    int kind;
    uint32_t t;
    int trk, a, b, c;
    uint32_t tag;                     /* (a note-on's: its tag without the chord id, as its off carries it) */
    uint8_t cid;                      /* a note-on's chord id: its tag's top byte (synth.h TAG_CID_SHIFT) */
} ev_t;
#define NEV 200000                    /* (the drift tests: thousands of sixteenths of every track's steps) */
static ev_t ev[NEV];
static int nev;
static uint32_t now;
uint32_t pat_lock(void) { return 0; }   /* (pattern.c's page lock: no interrupt here) */
void pat_unlock(uint32_t f) { (void)f; }
static patterns_t P;
static uint8_t par[NALLTRK][NTP];
static seq_t S;
static const char *cur = "";
static int sp_on;                     /* run() looks at the song's place each stretch (sp_look) */

static ev_t *log_ev(int kind, int trk, int a, int b, int c, uint32_t tag)
{
    if (nev < NEV) {
        ev_t *e = &ev[nev++];
        e->kind = kind;
        e->t = now;
        e->trk = trk;
        e->a = a;
        e->b = b;
        e->c = c;
        e->tag = tag;
        e->cid = 0;
        return e;
    }
    return 0;
}
static void s_on(void *x, int trk, int note, int vel, int glide, uint32_t tag)
{
    ev_t *e = log_ev(E_ON, trk, note, vel, glide, tag & TAG_MASK);
    (void)x;
    if (e)
        e->cid = (uint8_t)(tag >> TAG_CID_SHIFT);
}
static void s_off(void *x, int trk, uint32_t tag) { (void)x; log_ev(E_OFF, trk, 0, 0, 0, tag); }
static void s_drum(void *x, int trk, int sound, int vel, int pitch, int sh, int lg)
{
    (void)x;
    log_ev(E_DRUM, trk, sound, vel, pitch, (uint32_t)(sh | lg << 1));
}
static void s_lock(void *x, int trk, int param, int val) { (void)x; log_ev(E_LOCK, trk, param, val, 0, 0); }
static void s_bend(void *x, int trk, int cents) { (void)x; log_ev(E_BEND, trk, cents, 0, 0, 0); }
static void s_punch(void *x, uint32_t d, uint32_t m) { (void)x; log_ev(E_PUNCH, -1, (int)d, (int)m, 0, 0); }
static void s_midi(void *x, uint8_t st, uint8_t d1, uint8_t d2) { (void)x; log_ev(E_MIDI, -1, st, d1, d2, 0); }
static void s_step(void *x, int trk, int step) { (void)x; log_ev(E_STEP, trk, step, 0, 0, 0); }
static void s_scene(void *x, int sc) { (void)x; log_ev(E_SCENE, -1, sc, 0, 0, 0); }
static void s_metro(void *x, int acc) { (void)x; log_ev(E_METRO, -1, acc, 0, 0, 0); }
static void s_pan(void *x, int trk, int pan) { (void)x; log_ev(E_PAN, trk, pan, 0, 0, 0); }
static void s_drum_off(void *x, int trk, int sound) { (void)x; log_ev(E_DOFF, trk, sound, 0, 0, 0); }
static void s_ghost(void *x, int trk, int sound, int vel) { (void)x; log_ev(E_GHOST, trk, sound, vel, 0, 0); }
static const seq_sink_t sink = {s_on, s_off, s_drum, s_lock, s_bend, s_punch, s_midi, s_step,
                                s_scene, s_metro, s_pan, s_drum_off, s_ghost, 0};

static void fail(const char *what)
{
    int i;
    printf("FAIL %s: %s\n", cur, what);
    for (i = 0; i < nev && i < 400; i++)
        if (ev[i].kind != E_STEP)
        printf("  %6u kind %d trk %d a %d b %d c %d tag %x cid %u\n", ev[i].t, ev[i].kind, ev[i].trk, ev[i].a, ev[i].b,
               ev[i].c, ev[i].tag, ev[i].cid);
    exit(1);
}
#define CHECK(c) do { if (!(c)) fail(#c); } while (0)

static void rec_knob(int trk, int param, int val)   /* a knob in a take, as ui/stages.c rec_lock writes it */
{
    int p = seq_rec_at(&S, trk, param), k = p < 0 ? -1 : lane_alloc(P.lane, trk, S.ppat[trk], param, p);
    if (k < 0)
        return;
    P.lane[k].val[LV(p)] = (uint8_t)val;
    S.rec_used = 1;
}
static void reset(void)
{
    int t;
    patterns_init(&P);
    memset(par, 0, sizeof par);
    for (t = 0; t < NTRK; t++)
        par[t][TP_ENGINE] = EG_HYBRID;          /* (the sequencer's own test: any synth engine will do) */
    seq_init(&S, &P, par);
    S.clock = SEQ_CLK_INTERNAL;
    nev = 0;
    now = 0;
    sp_on = 0;
}

/* the song's place (seq_song_six, seq_song_inc: the gate's and jet's feed, engine.c song_place), looked at where the
 * engine reads it -- each stretch's start -- while sp_on. At each: -1 exactly where there is no transport clock, else
 * step_tick less the fraction of the sixteenth to go (to 1e-4) and the increment 256 / six_cur; and the step from the
 * last stretch's start extrapolated by its increment over its frames to this one's start. With no tick fed between the
 * two that step is float rounding (sp_tol); with a tick it is the steering's, at most (SNAP_Q8 >> A_SHIFT) / six_cur
 * (seq.c's 256 << 8 >> 3 = 8,192 Q8: 32 samples) + 1e-5, or on a snap the error the snap corrects, to 1e-4 */
#define SP_ROUND 384u                 /* (dsp/efx.h EFX_SONG: the engine's round; efx.h is not linked here) */
static double sp_end = -1.0;          /* the last stretch's place at its end, extrapolated; -1: none to compare */
static double sp_tol;                 /* the step's bound with no tick between (0: 1e-5 and two of the place's ulps) */
static double sp_worst;               /* the largest step with no tick between */
static double sp_worst_tick;          /* ... and with a steering tick */
static int sp_ticked, sp_tick_snaps;  /* a tick fed since the last stretch (feed_tick), and of them the snaps */
static double sp_tick_bound;          /* the ticks' steering bound, and a snap's step, summed since the last stretch */
static double sp_tick_want;
static int sp_snaps, sp_looks, sp_wraps;   /* snaps seen in the place, stretches looked at, rounds passed */
static uint32_t sp_t0;                /* sp_time: the place against now: (now - sp_t0) / 5,512.5 (120 BPM's sixteenth) */
static int sp_time;
static float sp_first;                /* the first place since sp_begin (-1: none yet), and when */
static uint32_t sp_first_at;
static int fin(float x) { return x - x == 0.0f; }   /* (no libm: an inf or a NaN less itself is a NaN) */
static double sp_abs(double d) { return d < 0.0 ? -d : d; }
static double sp_wrap(double d)       /* a difference of places, into half a round either way */
{
    while (d >= 0.5 * SP_ROUND)
        d -= SP_ROUND;
    while (d < -0.5 * SP_ROUND)
        d += SP_ROUND;
    return d;
}
static void sp_begin(double tol)
{
    sp_on = 1;
    sp_end = -1.0;
    sp_tol = tol;
    sp_worst = sp_worst_tick = 0.0;
    sp_ticked = sp_tick_snaps = 0;
    sp_tick_bound = sp_tick_want = 0.0;
    sp_snaps = sp_looks = sp_wraps = 0;
    sp_time = 0;
    sp_first = -1.0f;
}
static void sp_look(uint32_t k)
{
    float six = seq_song_six(&S, SP_ROUND), inc = seq_song_inc(&S);
    double want, d;
    sp_looks++;
    if (!fin(inc) || inc <= 0.0f)
        fail("seq_song_inc not a finite positive increment");
    if (six < 0.0f) {
        if (six != -1.0f || (S.playing && S.six_to_next != (uint32_t)-1 && !S.count_in))
            fail("seq_song_six below 0 but not -1, or -1 with a transport clock");
        if (inc != seq_tempo(&S) * (1.0f / (15.0f * 44100.0f)))
            fail("seq_song_inc with no transport clock: not the tempo's");
        sp_end = -1.0;
        sp_ticked = 0;
        return;
    }
    if (!S.playing || S.six_to_next == (uint32_t)-1 || S.count_in || S.six_cur == 0u)
        fail("seq_song_six a place with no transport clock");
    want = (double)(S.step_tick % SP_ROUND) - (double)S.six_to_next / (double)S.six_cur;
    if (!fin(six) || six > (float)SP_ROUND || sp_abs(sp_wrap((double)six - want)) > 1e-4) {
        printf("  place %.6f, step_tick %u less %u / %u: %.6f\n", (double)six, S.step_tick, S.six_to_next, S.six_cur,
               want);
        fail("seq_song_six is not step_tick less the sixteenth to go");
    }
    if (inc != 256.0f / (float)S.six_cur)
        fail("seq_song_inc under a transport clock: not 256 / six_cur");
    if (sp_first < 0.0f) {
        sp_first = six;
        sp_first_at = now;
    }
    if (sp_time && sp_abs(sp_wrap((double)six - (double)(now - sp_t0) / 5512.5)) > 1e-4) {
        printf("  place %.6f at %u, %.6f wanted\n", (double)six, now - sp_t0, (double)(now - sp_t0) / 5512.5);
        fail("seq_song_six off the 120 BPM grid");
    }
    if (sp_end >= 0.0) {
        d = sp_wrap((double)six - sp_end);
        if (sp_ticked && sp_tick_snaps) {             /* a snap: a step of the error it corrects */
            sp_snaps++;
            if (sp_abs(d - sp_tick_want) > 1e-4) {
                printf("  a snap stepped the place %.6f, its error %.6f\n", d, sp_tick_want);
                fail("the place's step at a snap is not the error the snap corrects");
            }
        } else if (sp_ticked) {                       /* the steering's share */
            if (sp_abs(d) > sp_tick_bound) {
                printf("  the place stepped %.7f at a tick (at most %.7f)\n", d, sp_tick_bound);
                fail("the place stepped more than the steering moves it");
            }
            sp_worst_tick = sp_abs(d) > sp_worst_tick ? sp_abs(d) : sp_worst_tick;
        } else {
            double tol = sp_tol > 0.0 ? sp_tol : 1e-5 + 2.4e-7 * (double)six;   /* (two ulps of the place) */
            if (sp_abs(d) > tol) {
                printf("  the place stepped %.7f with no tick (at most %.7f) at %.6f\n", d, tol, (double)six);
                fail("the place is not continuous from one stretch to the next");
            }
            sp_worst = sp_abs(d) > sp_worst ? sp_abs(d) : sp_worst;
        }
        sp_wraps += (double)six < sp_end - 0.5 * SP_ROUND;
    }
    sp_ticked = sp_tick_snaps = 0;
    sp_tick_bound = sp_tick_want = 0.0;
    sp_end = (double)six + (double)k * (double)inc;
}

static uint32_t run(uint32_t n)           /* returns the stretches it played (the seq_until_event / seq_advance pairs) */
{
    uint32_t stretches = 0;
    while (n) {
        uint32_t k = seq_until_event(&S, n);
        if (sp_on)
            sp_look(k);
        now += k;
        seq_advance(&S, k, &sink);
        n -= k;
        stretches++;
    }
    return stretches;
}
static void run_to(uint32_t t) { run(t > now ? t - now : 0); }
static void run_blocks(uint32_t n)    /* as engine_render: a block (256) at a time, each split at its events */
{
    while (n) {
        uint32_t b = n < 256u ? n : 256u;
        run(b);
        n -= b;
    }
}
static uint32_t mrun(uint32_t n)         /* as engine_render: each block (256) opens with a k = 0 call, then its stretches;
                                          * returns the stretches */
{
    uint32_t stretches = 0;
    while (n) {
        uint32_t b = n < 256u ? n : 256u;
        seq_advance(&S, 0, &sink);
        stretches += run(b);
        n -= b;
    }
    return stretches;
}
static void start(void)
{
    now = 0;
    seq_start(&S, 1);
    seq_advance(&S, 0, &sink);
}
static void stop(void)
{
    seq_stop(&S);
    seq_advance(&S, 0, &sink);
}
#define SEQ_NEAR_T 9u                 /* a step fires up to SEQ_NEAR (8) samples early, and a sample for the rounding */
#define L16 5512u                     /* a sixteenth at 120 BPM: 5512.5 samples */
static int near(uint32_t t, uint32_t want, uint32_t tol) { return t + tol >= want && t <= want + tol; }
static step_t *st(int trk, int step) { return pat_stw(&P, &P.pat[trk][0], step); }
static void note(int trk, int step, int n, int vel)   /* (a kit track's: sound n added to the step's) */
{
    if (trk < NTRK && par[trk][TP_ENGINE] == EG_DRUMLINE)
        kit_add(st(trk, step), n);
    else
        st(trk, step)->note[0] = (uint8_t)n;
    st(trk, step)->vel = (uint8_t)vel;
}
static int count(int kind, int trk)
{
    int i, n = 0;
    for (i = 0; i < nev; i++)
        n += ev[i].kind == kind && (trk < 0 || ev[i].trk == trk);
    return n;
}
static ev_t *nth(int kind, int trk, int k)
{
    int i;
    for (i = 0; i < nev; i++)
        if (ev[i].kind == kind && (trk < 0 || ev[i].trk == trk) && k-- == 0)
            return &ev[i];
    return 0;
}
static ev_t *on_n(int k) { return nth(E_ON, 0, k); }
static int midi_n(int status)         /* the MIDI messages with this status byte (0x90 | ch, 0x80 | ch) */
{
    int i, n = 0;
    for (i = 0; i < nev; i++)
        n += ev[i].kind == E_MIDI && ev[i].a == status;
    return n;
}
static ev_t *off_of(const ev_t *on)   /* the off of this note on (the first off with its tag after it) */
{
    int i;
    for (i = (int)(on - ev) + 1; i < nev; i++)
        if (ev[i].kind == E_OFF && ev[i].trk == on->trk && ev[i].tag == on->tag)
            return &ev[i];
    return 0;
}
static int in_major(int n) { return (0x0AB5 >> (n % 12)) & 1; }

/* ------------------------------------------------------------- the tests --- */
static void t_timing(void)
{
    cur = "timing";
    reset();
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    start();
    run(3 * L16);
    CHECK(on_n(0) && on_n(0)->t == 0 && on_n(0)->a == 60);
    CHECK(on_n(1) && near(on_n(1)->t, L16, 1) && on_n(1)->a == 62);
    CHECK(nth(E_STEP, 0, 0)->t == 0 && nth(E_STEP, 0, 1)->a == 1);
    /* the next pass: step 1 again at 16 sixteenths, exact to the sample (Q8 carries) */
    run(14 * L16 + 40);
    CHECK(on_n(2) && near(on_n(2)->t, 16 * 5512 + 8, 1));
    printf("ok %s\n", cur);
}

static void t_scale(void)
{
    cur = "scale";
    reset();
    P.pat[0][0].scale = TS_2;
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    start();
    run(3 * L16);
    CHECK(on_n(1) && near(on_n(1)->t, 2 * L16 + 1, 1));
    reset();
    P.pat[0][0].scale = TS_HALF;
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    start();
    run(L16);
    CHECK(on_n(1) && near(on_n(1)->t, L16 / 2, 1));
    printf("ok %s\n", cur);
}

/* grooves: the project's type, the pattern's signed amount */
static void t_groove(void)
{
    int i, ons;
    cur = "groove";
    reset();
    S.groove_type = GR_SWING;
    P.pat[0][0].groove = 99;          /* the upbeats half a sixteenth late */
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    note(0, 2, 64, 100);
    start();
    run(3 * L16);
    CHECK(near(on_n(1)->t, L16 + L16 / 2, 2));
    CHECK(near(on_n(2)->t, 2 * L16 + 1, 1));
    /* +50: a quarter sixteenth, the old swing 75 % */
    reset();
    S.groove_type = GR_SWING;
    P.pat[0][0].groove = 50;
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    start();
    run(3 * L16);
    CHECK(near(on_n(1)->t, L16 + L16 / 4, 24) && on_n(1)->b == 100);   /* swing leaves the velocity */
    /* -50: the same, early */
    reset();
    S.groove_type = GR_SWING;
    P.pat[0][0].groove = -50;
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    start();
    run(3 * L16);
    CHECK(near(on_n(1)->t, L16 - L16 / 4, 24));
    /* stretch at the full amount: beat 2 two ticks early, beat 4 four ticks late, both 10 louder; -99 mirrors
     * the timing, the velocity stays */
    reset();
    S.groove_type = GR_STRETCH;
    P.pat[0][0].groove = 99;
    note(0, 4, 60, 100);
    note(0, 8, 62, 100);
    note(0, 12, 64, 100);
    start();
    run(13 * L16);
    CHECK(near(on_n(0)->t, 4 * L16 + 2 - 2 * (L16 / 24), 3) && on_n(0)->b == 110);
    CHECK(near(on_n(1)->t, 8 * L16 + 4, 3) && on_n(1)->b == 100);
    CHECK(near(on_n(2)->t, 12 * L16 + 6 + 4 * (L16 / 24), 3) && on_n(2)->b == 110);
    reset();
    S.groove_type = GR_STRETCH;
    P.pat[0][0].groove = -99;
    note(0, 4, 60, 100);
    note(0, 12, 64, 100);
    start();
    run(13 * L16);
    CHECK(near(on_n(0)->t, 4 * L16 + 2 + 2 * (L16 / 24), 3) && on_n(0)->b == 110);
    CHECK(near(on_n(1)->t, 12 * L16 + 6 - 4 * (L16 / 24), 3) && on_n(1)->b == 110);
    /* weave, not random: the "and" of 1 and 3 eight ticks late and 6 louder, of 2 and 4 four ticks early and 6
     * softer, the rest on the grid; -99 swaps early and late, the velocity stays; two runs agree */
    for (i = 0; i < 2; i++) {
        int k, amt = i ? -99 : 99;
        static const int ST[6] = {0, 2, 4, 6, 10, 14}, TK[6] = {0, 8, 0, -4, 8, -4}, VE[6] = {100, 106, 100, 94, 106, 94};
        int pass;
        for (pass = 0; pass < 2; pass++) {
            reset();
            S.groove_type = GR_WEAVE;
            P.pat[0][0].groove = (int8_t)amt;
            for (k = 0; k < 6; k++)
                note(0, ST[k], 60 + k, 100);
            start();
            run(16 * L16);
            CHECK(count(E_ON, 0) == 6);
            for (k = 0; k < 6; k++) {
                int tk = amt > 0 ? TK[k] : -TK[k];
                CHECK(near(on_n(k)->t, (uint32_t)((int32_t)(ST[k] * L16) + ST[k] / 2 + tk * (int32_t)L16 / 24), 3));
                CHECK(on_n(k)->b == VE[k]);
            }
        }
    }
    /* accent: the velocity table scaled by the amount */
    reset();
    S.groove_type = GR_ACCENT;
    P.pat[0][0].groove = 50;
    note(0, 0, 60, 100);
    note(0, 1, 60, 100);
    start();
    run(2 * L16);
    CHECK(on_n(0)->b == 110 && on_n(1)->b == 97);
    /* a random type rolls per hit within its range: drunk at 99 lands within +-6 ticks and +-20 velocity */
    reset();
    S.groove_type = GR_DRUNK;
    P.pat[0][0].groove = 99;
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    start();
    run(40 * L16);
    ons = count(E_ON, 0);
    CHECK(ons >= 39 && ons <= 41);
    for (i = 1; i < ons; i++) {
        uint32_t want = (uint32_t)i * L16 + (uint32_t)i / 2u;
        CHECK(near(on_n(i)->t, want, 6 * (L16 / 24) + 3));
        CHECK(on_n(i)->b >= 80 && on_n(i)->b <= 120);
    }
    /* no amount: straight, whatever the type */
    reset();
    S.groove_type = GR_DRUNK;
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    start();
    run(2 * L16);
    CHECK(near(on_n(1)->t, L16, 1) && on_n(1)->b == 100);
    /* a nudge: +12 ticks = half a step late */
    reset();
    note(0, 1, 60, 100);
    st(0, 1)->nudge = 12;
    start();
    run(2 * L16);
    CHECK(near(on_n(0)->t, L16 + L16 / 2, 2));
    printf("ok %s\n", cur);
}

static void t_length(void)
{
    cur = "length";
    reset();
    note(0, 0, 60, 100);
    note(0, 4, 62, 100);
    st(0, 4)->len = 2;
    note(0, 8, 64, 100);
    st(0, 8)->len = 8;
    start();
    run(12 * L16);
    CHECK(nth(E_OFF, 0, 0) && near(nth(E_OFF, 0, 0)->t, L16 / 2, 1));              /* the pattern's: 50 % of a step */
    CHECK(near(nth(E_OFF, 0, 1)->t, 4 * L16 + L16 / 2, 2));                        /* half a step */
    CHECK(near(nth(E_OFF, 0, 2)->t, 10 * L16 + 5, 2) && nth(E_OFF, 0, 2)->tag == on_n(2)->tag);   /* two steps */
    /* the pattern's note length as a percentage: 100 = a whole step, 25 = a quarter */
    P.pat[0][0].nlen = 100;
    stop();
    nev = 0;
    start();
    run(2 * L16);
    CHECK(near(nth(E_OFF, 0, 0)->t, L16, 1));
    P.pat[0][0].nlen = 25;
    stop();
    nev = 0;
    start();
    run(2 * L16);
    CHECK(near(nth(E_OFF, 0, 0)->t, L16 / 4, 1));
    printf("ok %s\n", cur);
}

/* the tie a legato line is written with: a step long enough to reach the next keeps its key down when the next
 * step's note comes, so a legato voice glides to it instead of starting again (synth.c synth_note_on) */
static void t_tie(void)
{
    int i, on1 = -1, off0 = -1;
    cur = "tie";
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->len = 5;                /* a step and a quarter */
    note(0, 1, 62, 100);
    start();
    run(3 * L16);
    for (i = 0; i < nev; i++) {
        if (ev[i].kind == E_ON && ev[i].a == 62 && on1 < 0)
            on1 = i;
        if (ev[i].kind == E_OFF && ev[i].tag == on_n(0)->tag && off0 < 0)
            off0 = i;
    }
    CHECK(on1 >= 0 && off0 > on1 && near(ev[off0].t, L16 + L16 / 4, 2));
    /* a whole step exactly: the off and the next on fall on one sample, and the off goes first (no tie) */
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->len = 4;
    note(0, 1, 62, 100);
    start();
    run(3 * L16);
    CHECK(near(off_of(on_n(0))->t, on_n(1)->t, 0) && off_of(on_n(0)) < on_n(1));
    /* the same note on both: each step its own tag, the second's on still before the first's off */
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->len = 5;
    note(0, 1, 60, 100);
    start();
    run(3 * L16);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->tag != on_n(1)->tag && off_of(on_n(0)) > on_n(1) &&
          near(off_of(on_n(0))->t, L16 + L16 / 4, 2));
    printf("ok %s\n", cur);
}

static void t_long_page(void)          /* a note held past its page: step 16 to 20 of a 32-step pattern */
{
    ev_t *on;
    cur = "long_page";
    reset();
    tp_len_set(&P.pat[0][0], 32);
    note(0, 15, 60, 100);
    st(0, 15)->len = 20;              /* five steps */
    start();
    run(24 * L16);
    on = on_n(0);
    CHECK(on && near(on->t, 15 * L16 + 7, 4));
    CHECK(off_of(on) && near(off_of(on)->t, 20 * L16 + 10, 6));
    /* longer than sixteen steps (whole steps past them), and round from the pattern's end to its start */
    CHECK(step_len_q(step_len_code(20 * 4)) == 80 && step_len_code(64 * 4) == 112 && step_len_q(112) == 256);
    /* past 64 steps, whole beats up to 256 (format 37): 65 steps round up to 68, 256 is the longest */
    CHECK(step_len_q(step_len_code(65 * 4)) == 68 * 4 && step_len_code(256 * 4) == LEN_MAX && step_len_q(LEN_MAX) == 1024);
    CHECK(step_len_code(2000 * 4) == LEN_MAX && step_len_q(step_len_code(200 * 4)) == 200 * 4);
    stop();
    reset();
    tp_len_set(&P.pat[0][0], 32);
    note(0, 0, 60, 100);
    st(0, 0)->len = (uint8_t)step_len_code(20 * 4);
    note(0, 28, 62, 100);
    st(0, 28)->len = (uint8_t)step_len_code(8 * 4);
    start();
    run(40 * L16);
    on = on_n(0);
    CHECK(on && on->a == 60 && off_of(on) && near(off_of(on)->t, 20 * L16 + 10, 8));
    on = on_n(1);
    CHECK(on && on->a == 62 && off_of(on) && near(off_of(on)->t, 36 * L16 + 18, 10));
    printf("ok %s\n", cur);
}

static void t_chord(void)
{
    cur = "chord";
    reset();
    st(0, 0)->note[0] = 60;
    st(0, 0)->note[1] = 64;
    st(0, 0)->note[2] = 67;
    st(0, 0)->note[3] = 71;
    st(0, 0)->vel = 90;
    start();
    run(2 * L16);
    CHECK(count(E_ON, 0) == 4 && count(E_OFF, 0) == 4);
    CHECK(on_n(3)->a == 71 && on_n(3)->b == 90 && on_n(0)->tag != on_n(3)->tag);
    printf("ok %s\n", cur);
}

static void t_pulse(void)
{
    cur = "pulse";
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_PULSE;
    st(0, 0)->cval = 1;               /* two repeats: the step plays three times, over steps 2 and 3 */
    note(0, 1, 62, 100);              /* (covered: it gives way) */
    note(0, 3, 64, 100);
    start();
    run(4 * L16 + 10);
    CHECK(count(E_ON, 0) == 4);
    CHECK(on_n(1)->a == 60 && near(on_n(1)->t, L16, 1));
    CHECK(on_n(2)->a == 60 && near(on_n(2)->t, 2 * L16 + 1, 1));
    CHECK(on_n(3)->a == 64 && near(on_n(3)->t, 3 * L16 + 1, 2));   /* in time: step 4 where it was */
    printf("ok %s\n", cur);
}

static void t_pulse_kit(void)          /* a kit's pulse: only the trick's sounds repeat, the others play on */
{
    int kicks = 0, hats = 0, k2 = 0, i;
    cur = "pulse_kit";
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    note(0, 0, 1, 100);               /* the kick on step 1, pulsed over steps 2-3 */
    st(0, 0)->comp = SC_PULSE;
    st(0, 0)->cval = 1;
    for (i = 0; i < 4; i++)
        note(0, i, 3, 80);            /* hats on every step (on step 1 too: they repeat with the kick) */
    note(0, 2, 1, 100);               /* a kick on step 3 too: covered, the pulse's stands for it */
    note(0, 4, 1, 100);               /* and on 5: after the pulse, where it was */
    start();
    run(5 * L16 + 10);
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_DRUM && ev[i].trk == 0) {
            kicks += ev[i].a == 0;
            hats += ev[i].a == 2;
            k2 += ev[i].a == 0 && near(ev[i].t, L16, 2);
        }
    CHECK(kicks == 4 && hats == 4 && k2 == 1);   /* kicks on 1, 2, 3, 5 (3's own not twice); a hat a step */
    printf("ok %s\n", cur);
}

static void t_hold(void)
{
    cur = "hold";
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_HOLD;
    st(0, 0)->cval = 1;               /* sounds three steps */
    note(0, 1, 62, 100);              /* (covered) */
    note(0, 3, 64, 100);
    start();
    run(4 * L16 + 10);
    CHECK(count(E_ON, 0) == 2);
    CHECK(near(nth(E_OFF, 0, 0)->t, 3 * L16 + 1, 2));
    CHECK(on_n(1)->a == 64 && near(on_n(1)->t, 3 * L16 + 1, 2));   /* in time */
    printf("ok %s\n", cur);
}

static void t_multiply(void)
{
    cur = "multiply";
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_MULTIPLY;
    st(0, 0)->cval = 3;               /* four hits */
    note(0, 1, 62, 100);
    start();
    run(2 * L16);
    CHECK(count(E_ON, 0) == 5 && count(E_OFF, 0) >= 4);
    CHECK(near(on_n(1)->t, L16 / 4, 2) && near(on_n(2)->t, L16 / 2, 2) && near(on_n(3)->t, 3 * L16 / 4, 2));
    CHECK(on_n(0)->tag != on_n(1)->tag && on_n(4)->a == 62);
    printf("ok %s\n", cur);
}

/* flam: a grace hit on the step, a little over half its velocity, then the step's own 4/32 of a step later */
static void t_flam(void)
{
    cur = "flam";
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_FLAM;
    st(0, 0)->cval = 3;               /* 4/32 of a step */
    note(0, 1, 62, 100);
    start();
    run(2 * L16);
    CHECK(count(E_ON, 0) == 3);
    CHECK(near(on_n(0)->t, 0, 2) && on_n(0)->b == 55 && on_n(0)->a == 60);
    CHECK(near(on_n(1)->t, L16 / 8, 2) && on_n(1)->b == 100 && on_n(1)->a == 60);
    CHECK(on_n(2)->a == 62 && near(on_n(2)->t, L16, 2));
    printf("ok %s\n", cur);
}

static void t_velocity(void)
{
    cur = "velocity";
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_VELOCITY;
    st(0, 0)->cval = 5;               /* 100 */
    note(0, 1, 60, 50);
    st(0, 1)->comp = SC_VELOCITY;
    st(0, 1)->cval = 0;               /* 4 */
    note(0, 2, 60, 50);
    st(0, 2)->comp = SC_VELOCITY;
    st(0, 2)->cval = 8;               /* 0: silent */
    start();
    run(4 * L16);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->b == 100 && on_n(1)->b == 4);
    printf("ok %s\n", cur);
}

static void t_ramp(void)
{
    cur = "ramp";
    reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_RAMP_UP;
    st(0, 0)->cval = 3;               /* five iterations over an octave: degrees 0 1 2 4 5, then back */
    start();
    run(7 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 62 && on_n(2)->a == 64 && on_n(3)->a == 67 && on_n(4)->a == 69 &&
          on_n(5)->a == 60 && on_n(6)->a == 62);
    reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_RAMP_UP;
    st(0, 0)->cval = 0;               /* two iterations: the tonic and the middle of the octave */
    start();
    run(3 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 65 && on_n(2)->a == 60);
    reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_RAMP_DOWN;
    st(0, 0)->cval = 5;               /* two iterations over three octaves: 0 and -10 degrees */
    start();
    run(3 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 43 && on_n(2)->a == 60);
    printf("ok %s\n", cur);
}

static void t_random(void)
{
    int i, spread = 0;
    cur = "random";
    reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_RANDOM;
    st(0, 0)->cval = 2;               /* one of four positions within the octave */
    start();
    run(60 * L16);
    CHECK(count(E_ON, 0) == 60);
    for (i = 0; i < 60; i++) {
        CHECK(in_major(on_n(i)->a) && on_n(i)->a >= 60 && on_n(i)->a <= 72);
        spread |= on_n(i)->a != 60;
    }
    CHECK(spread);
    printf("ok %s\n", cur);
}

static void t_portamento(void)
{
    cur = "portamento";
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_PORTAMENTO;
    st(0, 0)->cval = 4;               /* 50 % of a 125 ms step */
    start();
    run(L16);
    CHECK(on_n(0)->c >= 61 && on_n(0)->c <= 63);
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_PORTAMENTO;
    st(0, 0)->cval = 8;               /* off */
    start();
    run(L16);
    CHECK(on_n(0)->c == 0);
    printf("ok %s\n", cur);
}

static void t_bend(void)
{
    int i, max = 0, min = 0, last = 1;
    cur = "bend";
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_BEND;
    st(0, 0)->cval = 1;               /* up-down */
    start();
    run_blocks(2 * L16);              /* (a bend moves once a stretch: the synth glides it across the chunks) */
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_BEND) {
            if (ev[i].a > max)
                max = ev[i].a;
            last = ev[i].a;
        }
    CHECK(max >= 190 && last == 0 && count(E_BEND, 0) > 20);
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_BEND;
    st(0, 0)->cval = 0;               /* down-up */
    start();
    run(2 * L16);
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_BEND && ev[i].a < min)
            min = ev[i].a;
    CHECK(min <= -190);
    printf("ok %s\n", cur);
}

/* a pattern's saved loop: it starts at the loop's first step and wraps at its end, the rest of the pattern kept */
static void t_loop(void)
{
    int i;
    cur = "loop";
    reset();
    tp_len_set(&P.pat[0][0], 64);
    for (i = 0; i < 64; i++)
        note(0, i, 30 + i, 100);
    P.pat[0][0].lstart = 48;                         /* bar 4 */
    P.pat[0][0].lend = 0;
    start();
    run(20 * L16);
    CHECK(on_n(0)->a == 30 + 48 && on_n(1)->a == 30 + 49);
    CHECK(on_n(15)->a == 30 + 63 && on_n(16)->a == 30 + 48);
    P.pat[0][0].lstart = 8;                          /* steps 9 to 12 */
    P.pat[0][0].lend = 12;
    stop();
    nev = 0;
    start();
    run(10 * L16);
    CHECK(on_n(0)->a == 30 + 8 && on_n(3)->a == 30 + 11 && on_n(4)->a == 30 + 8 && on_n(9)->a == 30 + 9);
    /* LOOP BAR (LOOM ad2f6efc, SEQ_GO_ON): bar 3 looped from the bar line after bar 1, three times; let go: the step it would
     * be on, the 65th = step 1 again, and on through the pattern; let go after twice more: in bar 4 */
    for (int reps = 2; reps <= 3; reps++) {
        const int at = 16 + 16 * reps;               /* (steps played when the whole pattern is back) */
        reset();
        tp_len_set(&P.pat[0][0], 64);
        for (i = 0; i < 64; i++)
            note(0, i, 30 + i, 100);
        start();
        run(2 * L16);
        seq_bar_go(&S, 0, 32, 32, 48);
        run((16 * reps + 2) * L16);
        seq_bar_go(&S, 0, SEQ_GO_ON, 0, 0);
        run(40 * L16);
        CHECK(on_n(15)->a == 30 + 15 && on_n(16)->a == 30 + 32 && on_n(31)->a == 30 + 47 && on_n(32)->a == 30 + 32);
        CHECK(on_n(at - 1)->a == 30 + 47 && on_n(at)->a == 30 + at % 64 && on_n(at + 17)->a == 30 + (at + 17) % 64);
        CHECK(P.pat[0][0].lstart == 0 && P.pat[0][0].lend == 0);
    }
    /* in reverse the same, by the count: bar 4 down first, bar 2 down twice, then back where it would be (bar 1) */
    reset();
    tp_len_set(&P.pat[0][0], 64);
    P.pat[0][0].scale |= DIR_REV << 4;
    for (i = 0; i < 64; i++)
        note(0, i, 30 + i, 100);
    start();
    run(2 * L16);
    seq_bar_go(&S, 0, 16, 16, 32);
    run(32 * L16);
    seq_bar_go(&S, 0, SEQ_GO_ON, 0, 0);
    run(20 * L16);
    CHECK(on_n(15)->a == 30 + 48 && on_n(16)->a == 30 + 31 && on_n(31)->a == 30 + 16 && on_n(32)->a == 30 + 31);
    CHECK(on_n(47)->a == 30 + 16 && on_n(48)->a == 30 + 15 && on_n(49)->a == 30 + 14);
    /* a stop before the bar line: the loop is set, and the next start plays it */
    reset();
    tp_len_set(&P.pat[0][0], 64);
    for (i = 0; i < 64; i++)
        note(0, i, 30 + i, 100);
    start();
    run(2 * L16);
    seq_bar_go(&S, 0, 32, 32, 48);
    stop();
    CHECK(P.pat[0][0].lstart == 32 && P.pat[0][0].lend == 48 && S.t[0].bq_go == 0xFF);
    nev = 0;
    start();
    run(20 * L16);
    CHECK(on_n(0)->a == 30 + 32 && on_n(16)->a == 30 + 32);
    /* another pattern before the bar line: the loop goes to the pattern it was meant for, not to that one */
    reset();
    tp_len_set(&P.pat[0][0], 64);
    tp_len_set(&P.pat[0][1], 64);
    for (i = 0; i < 64; i++) {
        note(0, i, 30 + i, 100);
        pat_stw(&P, &P.pat[0][1], i)->note[0] = (uint8_t)(20 + i);
        pat_stw(&P, &P.pat[0][1], i)->vel = 100;
    }
    start();
    run(2 * L16);
    seq_bar_go(&S, 0, 32, 32, 48);
    seq_cue_pattern(&S, 0, 1);
    run(66 * L16);
    CHECK(P.pat[0][1].lstart == 0 && P.pat[0][1].lend == 0 && P.pat[0][0].lstart == 32 && P.pat[0][0].lend == 48);
    /* made shorter than the loop's start: the whole pattern plays */
    tp_len_set(&P.pat[0][0], 16);
    {
        int f, e;
        pat_loop(&P.pat[0][0], &f, &e);
        CHECK(f == 0 && e == 16);
    }
    printf("ok %s\n", cur);
}

static void t_jump(void)
{
    int i;
    cur = "jump";
    reset();
    for (i = 0; i < 16; i++)
        note(0, i, 60 + i, 100);
    st(0, 1)->comp = SC_JUMP;
    st(0, 1)->cval = 0;               /* to step 1 */
    start();
    run(4 * L16);
    CHECK(on_n(2)->a == 60 && on_n(3)->a == 61);
    st(0, 1)->cval = 3;               /* to step 13 */
    stop();
    nev = 0;
    start();
    run(4 * L16);
    CHECK(on_n(2)->a == 72 && on_n(3)->a == 73);
    st(0, 1)->cval = 5;               /* one back */
    stop();
    nev = 0;
    start();
    run(4 * L16);
    CHECK(on_n(2)->a == 60 && on_n(3)->a == 61);
    st(0, 1)->cval = 7;               /* stay */
    stop();
    nev = 0;
    start();
    run(4 * L16);
    CHECK(on_n(1)->a == 61 && on_n(2)->a == 61 && on_n(3)->a == 61);
    st(0, 1)->cval = 4;               /* one forward: skips step 3 */
    stop();
    nev = 0;
    start();
    run(4 * L16);
    CHECK(on_n(2)->a == 63 && on_n(3)->a == 64);
    /* a four-bar pattern: the beats past step 16 (values 10..21: to 17 .. 61) */
    reset();
    tp_len_set(&P.pat[0][0], 64);
    for (i = 0; i < 64; i++)
        note(0, i, 30 + i, 100);
    st(0, 1)->comp = SC_JUMP;
    st(0, 1)->cval = 10;              /* to step 17 */
    start();
    run(4 * L16);
    CHECK(on_n(2)->a == 30 + 16 && on_n(3)->a == 30 + 17);
    st(0, 1)->cval = 21;              /* to step 61 */
    stop();
    nev = 0;
    start();
    run(4 * L16);
    CHECK(on_n(2)->a == 30 + 60 && on_n(3)->a == 30 + 61);
    st(0, 1)->cval = 13;              /* to step 29 */
    stop();
    nev = 0;
    start();
    run(4 * L16);
    CHECK(on_n(2)->a == 30 + 28);
    printf("ok %s\n", cur);
}

/* a pattern's play direction (#76; pattern.h DIR_*, seq.c dir_after): reverse from the last step down; ping-pong up and
 * back, each end once; turned on halfway, where it would be by then (the track's count of steps) */
static void t_direction(void)
{
    static const int REV[8] = {65, 64, 62, 60, 65, 64, 62, 60}, PING[8] = {60, 62, 64, 65, 64, 62, 60, 62};
    static const int NOTE[4] = {60, 62, 64, 65};
    int i, ok;
    cur = "direction";
    reset();
    tp_len_set(&P.pat[0][0], 4);
    for (i = 0; i < 4; i++)
        note(0, i, NOTE[i], 100);
    P.pat[0][0].scale = (uint8_t)(TS_1 | DIR_REV << 4);
    start();
    run(8 * L16);
    for (i = 0, ok = 1; i < 8; i++)
        ok &= on_n(i)->a == REV[i];
    CHECK(ok);
    stop();
    nev = 0;
    P.pat[0][0].scale = (uint8_t)(TS_1 | DIR_PING << 4);
    start();
    run(8 * L16);
    for (i = 0, ok = 1; i < 8; i++)
        ok &= on_n(i)->a == PING[i];
    CHECK(ok);
    stop();
    nev = 0;
    P.pat[0][0].scale = TS_1;                 /* forward two steps, then reverse: D (reverse's third), C, F */
    start();
    run(2 * L16 - L16 / 2);                   /* (halfway through the second step: the sequencer fires a step a little
                                               * ahead of its time) */
    P.pat[0][0].scale = (uint8_t)(TS_1 | DIR_REV << 4);
    run(3 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 62 && on_n(2)->a == 62 && on_n(3)->a == 60 && on_n(4)->a == 65);
    stop();
    printf("ok %s\n", cur);
}
/* random's step is the one the look-ahead's peek saw: each step plays at its grid time plus its own nudge, whichever it is
 * (the next step's offset is found before it plays: fire_step's next_peek); a scale changed under reverse puts the track on
 * its grid, where the count says (seq.c grid_place), and it goes on in reverse (ours) */
static void t_direction_grid(void)
{
    static const int8_t NUD[4] = {0, -12, 12, 6};
    int i, ok, seen[4] = {0, 0, 0, 0};
    cur = "direction-grid";
    reset();
    tp_len_set(&P.pat[0][0], 4);
    for (i = 0; i < 4; i++) {
        note(0, i, 60 + i, 100);
        st(0, i)->nudge = NUD[i];
    }
    P.pat[0][0].scale = (uint8_t)(TS_1 | DIR_RAND << 4);
    start();
    run(60 * L16);
    for (i = 0, ok = 1; i < 56; i++) {
        const int step = on_n(i)->a - 60;
        ok &= step >= 0 && step < 4 && near(on_n(i)->t, (uint32_t)((int)(i * L16) + (int)L16 * NUD[step] / 24), 4 + L16 / 24);
        if (step >= 0 && step < 4)
            seen[step]++;
    }
    CHECK(ok && seen[0] && seen[1] && seen[2] && seen[3]);
    stop();
    nev = 0;
    for (i = 0; i < 4; i++)
        st(0, i)->nudge = 0;
    P.pat[0][0].scale = (uint8_t)(TS_1 | DIR_REV << 4);
    start();
    run(2 * L16 + L16 / 2);
    P.pat[0][0].scale = (uint8_t)(TS_2 | DIR_REV << 4);
    run(16 * L16);
    for (i = 1, ok = 1; i < count(E_ON, 0); i++)    /* (a reverse's every step after the first the one below, from 3 round) */
        ok &= on_n(i)->a == (on_n(i - 1)->a == 60 ? 63 : on_n(i - 1)->a - 1) || i == 3;
    CHECK(ok && count(E_ON, 0) >= 8);
    stop();
    printf("ok %s\n", cur);
}
/* a step's chance and its pass tricks decide whether the step happens, its jump included; a jump back (or stay)
 * starts a new pass, so the pass tricks keep counting inside a jump loop */
static void t_jump_chance(void)
{
    int i, visits = 0, jumps = 0, prev = -1;
    static const int want_ab[] = {60, 61, 60, 62, 63, 60, 61, 60, 62, 63};
    static const int want_sk[] = {60, 60, 61, 62, 63, 60, 60, 61, 62, 63};
    cur = "jump chance";
    reset();
    tp_len_set(&P.pat[0][0], 4);              /* empty steps (a jump works on one): the log keeps only the steps */
    st(0, 1)->comp = SC_JUMP;
    st(0, 1)->cval = 5;               /* one back */
    st(0, 1)->cond = 25;
    S.t[0].rng = 0x12345678u;         /* a fixed seed */
    start();
    run(1600 * L16);
    CHECK(nev < NEV);
    for (i = 0; i < nev; i++) {
        if (ev[i].kind != E_STEP || ev[i].trk != 0)
            continue;
        if (prev == 1) {
            visits++;
            jumps += ev[i].a == 0;
        }
        prev = ev[i].a;
    }
    CHECK(visits > 300 && jumps * 100 > visits * 18 && jumps * 100 < visits * 32);
    /* a condition inside the loop: step 2 plays (and jumps back) on the first of every two passes */
    stop();
    reset();
    tp_len_set(&P.pat[0][0], 4);
    for (i = 0; i < 4; i++)
        note(0, i, 60 + i, 100);
    st(0, 1)->comp = SC_JUMP;
    st(0, 1)->cval = 5;
    st(0, 1)->cond = COND_AB + 0;     /* 1:2 */
    start();
    run(16 * L16);   /* a step that does not happen still takes its time */
    CHECK(count(E_ON, 0) >= 10);
    for (i = 0; i < 10; i++)
        CHECK(on_n(i)->a == want_ab[i]);
    /* skip trigger inside a stay loop: step 1 stays twice in every three passes, then the pattern goes on */
    stop();
    reset();
    tp_len_set(&P.pat[0][0], 4);
    for (i = 0; i < 4; i++)
        note(0, i, 60 + i, 100);
    st(0, 0)->comp = SC_JUMP;
    st(0, 0)->cval = 7;               /* stay */
    st(0, 0)->comp2 = SC_SKIP;
    st(0, 0)->cval2 = SK_VAL(2, 1);   /* a cycle of three, skipping its last pass */
    start();
    run(16 * L16);   /* a step that does not happen still takes its time */
    CHECK(count(E_ON, 0) >= 10);
    for (i = 0; i < 10; i++)
        CHECK(on_n(i)->a == want_sk[i]);
    printf("ok %s\n", cur);
}

static void t_skip(void)
{
    int k;
    cur = "skip";
    reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_SKIP;
    st(0, 0)->cval = SK_VAL(1, 0);    /* a cycle of two, playing on its last pass: every second pass */
    start();
    run(6 * L16);
    CHECK(count(E_ON, 0) == 3 && near(on_n(0)->t, L16, 1) && near(on_n(1)->t, 3 * L16 + 1, 2));
    st(0, 0)->cval = SK_VAL(2, 0);    /* every third */
    stop();
    nev = 0;
    start();
    run(9 * L16);
    CHECK(count(E_ON, 0) == 3 && near(on_n(0)->t, 2 * L16 + 1, 2));
    st(0, 0)->cval = SK_VAL(3, 1);    /* a cycle of four, skipping its last pass */
    stop();
    nev = 0;
    start();
    run(8 * L16 - L16 / 2);           /* (mid-step: a step due at the window's end may fire a few samples early) */
    CHECK(count(E_ON, 0) == 6 && on_n(0)->t == 0 && near(on_n(3)->t, 4 * L16 + 2, 2));
    st(0, 0)->cval = SK_VAL(3, 2);    /* only the first of four */
    stop();
    nev = 0;
    start();
    run(8 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->t == 0 && near(on_n(1)->t, 4 * L16 + 2, 2));
    st(0, 0)->cval = SK_VAL(9, 0);    /* a random cycle length: some passes play */
    stop();
    nev = 0;
    start();
    run(60 * L16);
    CHECK(count(E_ON, 0) > 5 && count(E_ON, 0) < 55);
    /* skip the parameter lock: the lock is applied on the cycle's last pass only; the note plays every pass */
    reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_SKIP_LOCK;
    st(0, 0)->cval = SK_VAL(1, 0);
    k = lane_alloc(P.lane, 0, 0, TP_CUT, 0);
    P.lane[k].val[0] = 40;
    start();
    run(4 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 4 && count(E_LOCK, 0) == 1 && near(nth(E_LOCK, 0, 0)->t, L16, 1));
    /* skip the step component: the velocity component in comp2 runs on the cycle's last pass only */
    reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_SKIP_COMP;
    st(0, 0)->cval = SK_VAL(1, 0);
    st(0, 0)->comp2 = SC_VELOCITY;
    st(0, 0)->cval2 = 0;              /* 4 */
    start();
    run(4 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 4 && on_n(0)->b == 100 && on_n(1)->b == 4 && on_n(2)->b == 100 && on_n(3)->b == 4);
    /* the skip in comp2 gates the component in comp the same way */
    st(0, 0)->comp = SC_MULTIPLY;
    st(0, 0)->cval = 1;               /* two hits */
    st(0, 0)->comp2 = SC_SKIP_COMP;
    st(0, 0)->cval2 = SK_VAL(1, 0);
    stop();
    nev = 0;
    start();
    run(4 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 6);
    printf("ok %s\n", cur);
}

/* two components on one step, and the tonality component's ten options */
static void t_components(void)
{
    int i, lo = 0, hi = 0;
    cur = "components";
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_MULTIPLY;
    st(0, 0)->cval = 1;               /* two hits */
    st(0, 0)->comp2 = SC_VELOCITY;
    st(0, 0)->cval2 = 7;              /* 127 */
    start();
    run(L16);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->b == 127 && on_n(1)->b == 127 && near(on_n(1)->t, L16 / 2, 2));
    CHECK(SC_DEFAULT[SC_PULSE] == 3 && SC_DEFAULT[SC_PORTAMENTO] == 3 && SK_N(SC_DEFAULT[SC_SKIP]) == 1 &&
          SK_MODE(SC_DEFAULT[SC_SKIP]) == 0);
    /* tonality: the fixed intervals in C major */
    reset();
    for (i = 0; i < 7; i++) {
        note(0, i, 60, 100);
        st(0, i)->comp = SC_TONALITY;
        st(0, i)->cval = (uint8_t)i;
    }
    start();
    run(7 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 60);                       /* ignore / transpose only: no brain shift */
    CHECK(on_n(2)->a == 72 && on_n(3)->a == 67 && on_n(4)->a == 64);   /* octave, fifth, third (major) */
    CHECK(on_n(5)->a == 61 && on_n(6)->a == 59);                       /* chromatic up, down */
    /* the third by the scale: minor from D, a minor key's third from its tonic */
    reset();
    note(0, 0, 62, 100);
    st(0, 0)->comp = SC_TONALITY;
    st(0, 0)->cval = 4;
    start();
    run(L16);
    CHECK(on_n(0)->a == 65);
    reset();
    S.brain_key = 9;
    S.brain_scale = BS_MINOR;
    par[AUX_BRAIN][TP_E2] = 9;
    par[AUX_BRAIN][TP_E3] = BS_MINOR;
    note(0, 0, 57, 100);
    st(0, 0)->comp = SC_TONALITY;
    st(0, 0)->cval = 4;
    start();
    run(L16);
    CHECK(on_n(0)->a == 60);
    /* quantize: 100 % snaps C# to C (ties go down), 33 % some of the time */
    reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 61, 100);
    st(0, 0)->comp = SC_TONALITY;
    st(0, 0)->cval = 9;
    start();
    run(10 * L16);
    for (i = 0; i < 10; i++)
        CHECK(on_n(i)->a == 60);
    st(0, 0)->cval = 7;
    stop();
    nev = 0;
    start();
    run(100 * L16);
    for (i = 0; i < 100; i++) {
        lo += on_n(i)->a == 60;
        hi += on_n(i)->a == 61;
    }
    CHECK(lo > 10 && lo < 60 && lo + hi == 100);
    /* with the brain: ignore sits the step out, transpose only moves it chromatically */
    reset();
    par[0][TP_BRAIN] = 1;
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_TONALITY;
    st(0, 0)->cval = 0;
    note(0, 1, 62, 100);
    st(0, 1)->comp = SC_TONALITY;
    st(0, 1)->cval = 1;
    note(0, 2, 62, 100);
    start();
    seq_brain_key(&S, 64, 1);         /* +2 degrees */
    run(3 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 66 && on_n(2)->a == 65);
    printf("ok %s\n", cur);
}

static void t_cond(void)
{
    cur = "cond";
    reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    st(0, 0)->cond = 0;
    start();
    run(100 * L16);
    CHECK(count(E_ON, 0) == 100);
    st(0, 0)->cond = 1;
    stop();
    nev = 0;
    start();
    run(200 * L16);
    CHECK(count(E_ON, 0) <= 12);
    st(0, 0)->cond = 99;
    stop();
    nev = 0;
    start();
    run(200 * L16);
    CHECK(count(E_ON, 0) >= 188);
    st(0, 0)->cond = 50;
    stop();
    nev = 0;
    start();
    run(400 * L16);
    CHECK(count(E_ON, 0) > 150 && count(E_ON, 0) < 250);
    st(0, 0)->cond = COND_AB + 0;     /* 1:2 */
    stop();
    nev = 0;
    start();
    run(6 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 3 && on_n(1)->t > 2 * L16 - 2);
    st(0, 0)->cond = COND_AB + 1;     /* 2:2 */
    stop();
    nev = 0;
    start();
    run(6 * L16);
    CHECK(count(E_ON, 0) == 3 && near(on_n(0)->t, L16, 1));
    printf("ok %s\n", cur);
}

/* a lane holds one page of its pattern's steps (lane_page; its value at LV(step)): a lock on step 70 is in the lane of
 * page 1, the one for step 5 another, and each step sees only its own page's (the lanes' own side of 2df5732; the
 * interrupt's handover and a ramp across pages come with the pattern length, which is 64 steps still) */
static void t_lock_pages(void)
{
    int a, b, c, n;
    cur = "lock-pages";
    reset();
    b = lane_alloc(P.lane, 0, 0, TP_CUT, 70);
    CHECK(b >= 0 && P.lane[b].used == 2 && lane_page(&P.lane[b]) == 1 && LV(70) == 6);
    CHECK(lane_find(P.lane, 0, 0, TP_CUT, 64) == b && lane_find(P.lane, 0, 0, TP_CUT, 127) == b);
    CHECK(lane_find(P.lane, 0, 0, TP_CUT, 5) < 0 && lane_find(P.lane, 0, 0, TP_CUT, 63) < 0 &&
          lane_find(P.lane, 0, 0, TP_CUT, 128) < 0);
    CHECK(lane_alloc(P.lane, 0, 0, TP_CUT, 100) == b);                  /* (the same page: the same lane) */
    a = lane_alloc(P.lane, 0, 0, TP_CUT, 5);
    CHECK(a >= 0 && a != b && P.lane[a].used == 1 && lane_find(P.lane, 0, 0, TP_CUT, 5) == a && lane_count(P.lane) == 2);
    CHECK(P.lane[b].val[0] == LOCK_NONE && P.lane[b].val[PAGE_STEPS - 1] == LOCK_NONE);
    P.lane[b].val[LV(70)] = 33;
    P.lane[a].val[LV(5)] = 12;
    CHECK(step_has_lock(P.lane, 0, 0, 70) && step_has_lock(P.lane, 0, 0, 5) && !step_has_lock(P.lane, 0, 0, 6));
    CHECK(!step_has_lock(P.lane, 0, 0, 69) && !step_has_lock(P.lane, 0, 0, 133) && !step_has_lock(P.lane, 0, 0, 256));
    step_clear_locks(P.lane, 0, 0, 70);                                 /* (the page's lane, not step 6 of page 0's) */
    CHECK(P.lane[b].val[LV(70)] == LOCK_NONE && P.lane[a].val[LV(5)] == 12);
    c = lane_alloc(P.lane, 0, 0, (int)(LANE_VEL0 + 1u), 200);          /* a kit sound's velocity: the same */
    P.lane[c].val[LV(200)] = 90;
    CHECK(P.lane[c].used == 4 && step_vel(P.lane, 0, 0, 200, 1) == 90 && step_vel(P.lane, 0, 0, 8, 1) == 0 &&
          step_vel(P.lane, 0, 0, 255, 1) == 0);
    {                                                                   /* (an undo puts a lane back in its slot, on its page) */
        lane_t l = P.lane[c], n0;
        uint16_t e = lane_epoch;
        uint8_t g = P.lane[40].gen;
        lane_put(P.lane, 40, &l);
        CHECK(P.lane[40].used == 4 && P.lane[40].param == LANE_VEL0 + 1u && P.lane[40].val[LV(200)] == 90 &&
              P.lane[40].gen == (uint8_t)(g + 1) && lane_epoch != e);
        e = lane_epoch;
        l.val[LV(200)] = 91;                                            /* the same lane: its values alone */
        lane_put(P.lane, 40, &l);
        CHECK(P.lane[40].val[LV(200)] == 91 && P.lane[40].gen == (uint8_t)(g + 1) && lane_epoch == e);
        n0 = l;
        n0.used = 0;
        lane_put(P.lane, 40, &n0);                                      /* none: free */
        CHECK(!P.lane[40].used && lane_epoch != e && step_vel(P.lane, 0, 0, 200, 1) == 90);
    }
    for (n = 0; n < NLANE; n++)
        lane_clear(P.lane, n);
    CHECK(!lane_count(P.lane));
    printf("ok %s\n", cur);
}

static void t_locks(void)
{
    int k, i, prev, seen = 0;
    cur = "locks";
    reset();
    note(0, 0, 60, 100);
    note(0, 2, 62, 100);
    k = lane_alloc(P.lane, 0, 0, TP_CUT, 0);
    CHECK(k >= 0 && lane_find(P.lane, 0, 0, TP_CUT, 0) == k && lane_count(P.lane) == 1);
    P.lane[k].val[0] = 10;
    P.lane[k].val[2] = 50;
    CHECK(step_has_lock(P.lane, 0, 0, 2) && !step_has_lock(P.lane, 0, 0, 1));
    start();
    run(4 * L16);
    CHECK(count(E_LOCK, 0) == 2);
    CHECK(nth(E_LOCK, 0, 0)->t == 0 && nth(E_LOCK, 0, 0)->a == TP_CUT && nth(E_LOCK, 0, 0)->b == 10);
    CHECK(nth(E_LOCK, 0, 0) < on_n(0));                                 /* the lock before the note */
    CHECK(near(nth(E_LOCK, 0, 1)->t, 2 * L16 + 1, 1) && nth(E_LOCK, 0, 1)->b == 50);
    /* the pattern wraps: 50 holds to the end (nothing restores the knob), then step 1's 10 again */
    run(14 * L16);
    CHECK(count(E_LOCK, 0) == 3 && nth(E_LOCK, 0, 2)->b == 10 && near(nth(E_LOCK, 0, 2)->t, 16 * L16 + 8, 1));
    stop();
    CHECK(nth(E_LOCK, 0, 3) && nth(E_LOCK, 0, 3)->b == LOCK_NONE);     /* stop: the knob again */
    /* a step that plays without a lock gets the knob back; the empty steps before it kept the lock */
    note(0, 5, 64, 100);
    nev = 0;
    start();
    run(6 * L16);
    CHECK(count(E_LOCK, 0) == 3 && nth(E_LOCK, 0, 1)->b == 50 && nth(E_LOCK, 0, 2)->b == LOCK_NONE &&
          near(nth(E_LOCK, 0, 2)->t, 5 * L16 + 1, 1));
    stop();
    memset(pat_stw(&P, &P.pat[0][0], 5), 0, sizeof(step_t));
    /* shape: the value walks from 10 to 50 across the two steps */
    P.pat[0][0].shape = 100;
    nev = 0;
    start();
    mrun(2 * L16);                       /* (once a block, at its start: as the engine calls) */
    prev = 10;
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_LOCK) {
            CHECK(ev[i].b >= prev && ev[i].b <= 50);
            prev = ev[i].b;
            seen++;
        }
    CHECK(seen > 10 && prev == 50);
    /* no cut while a ramp runs: the first sixteenth plays as many stretches with the ramp as without (the note's off and
     * the step fall alike in both) */
    {
        uint32_t n_shape[2];
        int sh;
        stop();
        nev = 0;
        for (sh = 0; sh < 2; sh++) {
            P.pat[0][0].shape = sh ? 100 : 0;
            start();
            n_shape[sh] = mrun(L16);
            stop();
        }
        CHECK(n_shape[1] == n_shape[0]);
        CHECK(n_shape[0] < 2 * (L16 / 256 + 1));
    }
    printf("ok %s\n", cur);
}

static void t_scene(void)
{
    cur = "scene";
    reset();
    note(0, 0, 60, 100);
    pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72;
    pat_stw(&P, &P.pat[0][1], 0)->vel = 100;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    start();
    run(L16);
    seq_cue_scene(&S, 1, 0);
    run(20 * L16);
    CHECK(count(E_SCENE, -1) == 1 && nth(E_SCENE, -1, 0)->a == 1 && near(nth(E_SCENE, -1, 0)->t, 16 * L16 + 8, 1));
    CHECK(on_n(1)->a == 72 && near(on_n(1)->t, 16 * L16 + 8, 1) && S.scene == 1 && S.ppat[0] == 1);
    /* at once */
    seq_set_scene(&S, 0);
    run(L16);
    CHECK(S.scene == 0 && S.ppat[0] == 0);
    printf("ok %s\n", cur);
}

static void t_song(void)
{
    cur = "song";
    reset();
    note(0, 0, 60, 100);
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72;
    pat_stw(&P, &P.pat[0][1], 0)->vel = 100;
    P.song.len = 2;
    P.song.loop = 1;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 2;
    P.song.slot[1].scene = 1;
    P.song.slot[1].rep = 1;
    S.song_on = 1;
    start();
    run(49 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 60 && on_n(2)->a == 72 && on_n(3)->a == 60);
    CHECK(near(on_n(2)->t, 32 * L16 + 16, 1));
    printf("ok %s\n", cur);
}

/* a Song Position Pointer inside a bar: the scene changes at the song's bar line, not a whole bar after the start; with
 * no song, the metronome's downbeat and a scene cued to the bar come on the bar line too */
static void t_song_position(void)
{
    cur = "song-position";
    for (int six = 0; six < 32; six += 5) {
        reset();
        P.scene[1].used = 1;
        P.scene[1].pat[0] = 1;
        pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72;
        pat_stw(&P, &P.pat[0][1], 0)->vel = 100;
        P.song.len = 2;
        P.song.loop = 1;
        P.song.slot[0].scene = 0;
        P.song.slot[0].rep = 2;
        P.song.slot[1].scene = 1;
        P.song.slot[1].rep = 1;
        S.song_on = 1;
        seq_song_position(&S, six);
        seq_continue(&S);
        run(40 * L16);
        CHECK(count(E_ON, 0) >= 1 && on_n(0)->a == 72 && near(on_n(0)->t, (uint32_t)(32 - six) * L16, 32));
    }
    for (int cue = 0; cue < 2; cue++) {
        reset();
        P.scene[1].used = 1;
        P.scene[1].pat[0] = 1;
        pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72;
        pat_stw(&P, &P.pat[0][1], 0)->vel = 100;
        S.metronome = SEQ_METRO_ON;
        seq_song_position(&S, 20);    /* bar 2's fifth sixteenth */
        seq_continue(&S);
        run(2 * L16);
        if (cue)
            seq_cue_scene(&S, 1, 0);
        run(20 * L16);
        CHECK(count(E_METRO, -1) >= 4 && nth(E_METRO, -1, 0)->a == 0 && nth(E_METRO, -1, 3)->a == 1);
        CHECK(near(nth(E_METRO, -1, 3)->t, 12 * L16, 32));
        CHECK(!cue || (count(E_ON, 0) >= 1 && on_n(0)->a == 72 && near(on_n(0)->t, 12 * L16, 32)));
    }
    printf("ok %s\n", cur);
}

/* the song started from a slot in one request (seq_song_start): the main loop cannot publish the slot itself, because
 * the interrupt can run between its writes and the stop that ends the old slot - a bar line in that window sees the
 * new slot with no repeats left and advances it (review 2026-12-06). One request is applied with the stop and the
 * start in the same seq_advance, so nothing in between can move it */
static void t_song_start(void)
{
    int i, mark, ons = 0;
    uint32_t t0;

    cur = "song-start";
    reset();
    note(0, 0, 60, 100);
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72;      /* the second slot's scene: a note on its step 1 */
    pat_stw(&P, &P.pat[0][1], 0)->vel = 100;
    P.song.len = 2;
    P.song.loop = 1;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 4;
    P.song.slot[1].scene = 1;
    P.song.slot[1].rep = 1;
    S.song_on = 1;
    start();
    run(16 * L16 - 1000);                            /* a bar into slot 1, a thousand samples before its second bar
                                                      * line, which repeats the slot rather than moving it */
    CHECK(S.song_pos == 0 && S.scene == 0 && S.song_rep == 4);
    /* the writes a main loop would make, with the interrupt running before it can stop the old slot: the bar line
     * advances the slot it has just published (the defect this request removes, kept as its record) */
    S.song_on = 1;
    S.song_pos = 1;
    S.song_rep = 0;
    run(2000);
    CHECK(S.song_pos == 0);
    /* one request instead: the stop, the slot and the start in one seq_advance, and the bar line inside the next
     * thousand samples finds slot 2 already playing its step 1 */
    reset();
    note(0, 0, 60, 100);
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72;
    pat_stw(&P, &P.pat[0][1], 0)->vel = 100;
    P.song.len = 2;
    P.song.loop = 1;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 4;
    P.song.slot[1].scene = 1;
    P.song.slot[1].rep = 1;
    S.song_on = 1;
    start();
    run(16 * L16 - 1000);
    mark = nev;
    t0 = now;
    seq_song_start(&S, 1);
    run(2000);
    CHECK(S.playing && S.song_on && S.song_pos == 1 && S.scene == 1 && S.song_rep == 1);
    for (i = mark; i < nev; i++)                      /* its step 1 at once: the note the restart plays */
        if (ev[i].kind == E_ON && ev[i].trk == 0 && ev[i].a == 72) {
            ons++;
            CHECK(near(ev[i].t, t0, 2));
        }
    CHECK(ons == 1);
    printf("ok %s\n", cur);
}

/* a song slot counts bars of 16 sixteenths, whatever track 1's length: a 64-step pattern on track 1 plays two
 * bars of it under repeats 2, then the next slot (its pattern from the top); a track whose pattern stays goes on */
static void t_song_bars(void)
{
    cur = "song-bars";
    reset();
    tp_len_set(&P.pat[0][0], 64);
    note(0, 0, 60, 100);
    note(0, 32, 61, 100);             /* bar 3 of track 1's pattern: never reached */
    tp_len_set(&P.pat[1][0], 64);
    note(1, 0, 40, 100);
    note(1, 16, 41, 100);
    note(1, 32, 42, 100);
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72;
    pat_stw(&P, &P.pat[0][1], 0)->vel = 100;
    P.song.len = 2;
    P.song.loop = 1;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 2;
    P.song.slot[1].scene = 1;
    P.song.slot[1].rep = 1;
    S.song_on = 1;
    start();
    run(49 * L16);
    CHECK(count(E_ON, 0) == 3 && on_n(0)->a == 60 && on_n(1)->a == 72 && on_n(2)->a == 60);
    CHECK(near(on_n(1)->t, 32 * L16 + 16, 1) && near(on_n(2)->t, 48 * L16 + 24, 1));
    CHECK(count(E_ON, 1) == 3 && nth(E_ON, 1, 2)->a == 42 && near(nth(E_ON, 1, 2)->t, 32 * L16 + 16, 1));
    /* (track 2, the same pattern in both scenes, runs on through the slots: its bar 3 in slot 2) */
    printf("ok %s\n", cur);
}

/* a scene switch plays the new pattern's step 1, never the old one's too: each track's steps stay on the bar line's
 * time. Two leads used to move them off it: a step taken as six_q8 / 2 * 2 (1/256 sample short at 104 BPM, where a
 * sixteenth is 1628307 / 256 samples), and a track restarted at a bar line counted from the sixteenth's firing (up to
 * SEQ_NEAR early), not from its time; a track that ran ahead pulled the next bar line early, which handed its lead
 * to every track restarted there. When a block's edge fell between a track's step and the bar line, the track
 * played its old pattern's step 1 and then, the bar line switching it, the new one's (harbor's second chorus into
 * its bridge, 2026-11-26: eight tracks 8 samples ahead, 12 voices started where 7 were written) */
static void t_song_drift(void)
{
    const uint32_t six = 1628307u, bar = 16u * six;      /* (Q8 samples: a sixteenth and a bar at 104 BPM) */
    const int bars = 48;
    int i, o;
    cur = "song-drift";
    for (o = 0; o < 256; o += 3) {                       /* the blocks' edges at many phases */
        reset();
        S.bpm = 104.0f;
        note(0, 0, 60, 100);                             /* track 1: the same pattern throughout (its steps drifted) */
        note(1, 0, 40, 100);                             /* track 2: a pattern each scene, switched every bar */
        P.scene[1].used = 1;
        P.scene[1].pat[0] = 0;
        P.scene[1].pat[1] = 1;
        pat_stw(&P, &P.pat[1][1], 0)->note[0] = 52;
        pat_stw(&P, &P.pat[1][1], 0)->vel = 100;
        P.song.len = 2;
        P.song.loop = 1;
        P.song.slot[0].scene = 0;
        P.song.slot[0].rep = 1;
        P.song.slot[1].scene = 1;
        P.song.slot[1].rep = 1;
        S.song_on = 1;
        start();
        run((uint32_t)o);
        run_blocks((uint32_t)(((uint64_t)bars * bar + 8u * six) / 256u) - (uint32_t)o);
        CHECK(count(E_ON, 1) == bars + 1);               /* one step 1 a bar line, the scene's */
        for (i = 0; i <= bars; i++)
            CHECK(nth(E_ON, 1, i)->a == (i & 1 ? 52 : 40) &&
                  near(nth(E_ON, 1, i)->t, (uint32_t)((uint64_t)i * bar / 256u), SEQ_NEAR_T));
        for (i = 0; i <= bars; i++)                      /* (track 1 too: on its bar lines, no drift) */
            CHECK(near(nth(E_ON, 0, i)->t, (uint32_t)((uint64_t)i * bar / 256u), SEQ_NEAR_T));
    }
    printf("ok %s\n", cur);
}

/* the property under every song (a randomized test: tempos, the blocks' phase, songs, scenes, nudges): a step
 * belongs to the bar its grid time falls in, and plays from the pattern that bar's scene gives its track, at its grid
 * time plus its own nudge, within SEQ_NEAR; each step exactly once. Each step's note says its track and pattern and
 * its velocity its step, so the log says which pattern played what */
static uint32_t prop_rng;
static int prop_dirs;                                    /* each pattern a direction of its own (DIR_FWD, REV, PING) */
static uint32_t prop_rand(uint32_t n)
{
    prop_rng ^= prop_rng << 13;
    prop_rng ^= prop_rng >> 17;
    prop_rng ^= prop_rng << 5;
    return prop_rng % n;
}
#define PROP_TRK 3
#define PROP_PAT 3
#define PROP_BARS 24
#define PROP_NEAR 8                                      /* (seq.c SEQ_NEAR: a step at least this after the last) */
static int prop_case(uint32_t seed, int nudges, int mutes, int scales, char *why, size_t nwhy)
{
    static const uint8_t SCL[3] = {TS_HALF, TS_1, TS_2}, HALVES[3] = {1, 2, 4};
    uint8_t bar_pat[PROP_BARS][PROP_TRK], bar_mute[PROP_BARS][PROP_TRK], hv[PROP_TRK][PROP_PAT], ln[PROP_TRK][PROP_PAT],
        dr[PROP_TRK][PROP_PAT];
    int8_t nud[PROP_TRK][PROP_PAT][32];
    uint32_t six, o;
    int t, p, k, b, i, sc, nsc;
    prop_rng = seed * 2654435761u + 1u;
    reset();
    S.bpm = 60.0f + (float)prop_rand(12000) / 100.0f;       /* 60..180, odd and even sixteenths alike */
    six = (uint32_t)((float)SEQ_FS * 60.0f / S.bpm / 4.0f * 256.0f);
    for (t = 0; t < PROP_TRK; t++)
        for (p = 0; p < PROP_PAT; p++) {
            int c = scales ? (int)prop_rand(3) : 1;
            dr[t][p] = (uint8_t)(prop_dirs ? prop_rand(3) : DIR_FWD);
            P.pat[t][p].scale = (uint8_t)(SCL[c] | dr[t][p] << 4);
            hv[t][p] = HALVES[c];
            ln[t][p] = (uint8_t)(scales && prop_rand(2) ? 32 : 16);
            tp_len_set(&P.pat[t][p], ln[t][p]);
            for (k = 0; k < ln[t][p]; k++) {
                step_t *x = pat_stw(&P, &P.pat[t][p], k);
                x->note[0] = (uint8_t)(30 + t * 20 + p);
                x->vel = (uint8_t)(k + 1);
                x->nudge = nud[t][p][k] = nudges ? (int8_t)((int)prop_rand(25) - 12) : 0;
            }
        }
    nsc = 1 + (int)prop_rand(4);
    for (sc = 0; sc < nsc; sc++) {
        P.scene[sc].used = 1;
        for (t = 0; t < PROP_TRK; t++) {
            P.scene[sc].pat[t] = (uint8_t)prop_rand(PROP_PAT);
            if (mutes && !prop_rand(3))
                P.scene[sc].mute |= (uint16_t)(1u << t);
        }
    }
    P.song.len = (uint8_t)(2 + prop_rand(5));
    P.song.loop = 1;
    for (i = 0; i < P.song.len; i++) {
        P.song.slot[i].scene = (uint8_t)prop_rand((uint32_t)nsc);
        P.song.slot[i].rep = (uint8_t)(1 + prop_rand(3));
    }
    for (b = 0, i = 0, k = 0; b < PROP_BARS; b++) {         /* each bar's patterns and mutes, as the song gives them */
        for (t = 0; t < PROP_TRK; t++) {
            bar_pat[b][t] = P.scene[P.song.slot[i].scene].pat[t];
            bar_mute[b][t] = (uint8_t)(P.scene[P.song.slot[i].scene].mute >> t & 1u);
        }
        if (++k >= P.song.slot[i].rep) {
            k = 0;
            i = (i + 1) % P.song.len;
        }
    }
    S.song_on = 1;
    start();
    o = prop_rand(256);
    run(o);
    run_blocks((uint32_t)((uint64_t)PROP_BARS * 16u * six / 256u) - o);
    for (t = 0; t < PROP_TRK; t++) {     /* the steps it should play, in half-sixteenths: a pattern switched at a bar
                                          * line starts there from step 1, one kept runs on */
        int n = count(E_ON, t), got = 0, cp = -1;
        uint32_t org = 0, h;
        int64_t prev = -1000000;                         /* (the track's last step: one wanted before it, two steps
                                                          * offset onto each other, plays SEQ_NEAR after it) */
        for (h = 0; h + 4u < (uint32_t)PROP_BARS * 32u; h++) {
            int bb = (int)(h / 32u), pp, hh, step, d;
            int64_t grid, want;
            const ev_t *e;
            if (h % 32u == 0 && bar_pat[bb][t] != cp) {
                cp = bar_pat[bb][t];
                org = h;
            }
            pp = cp;
            hh = hv[t][pp];
            if ((h - org) % (uint32_t)hh)
                continue;
            step = (int)((h - org) / (uint32_t)hh) % ln[t][pp];
            if (dr[t][pp] != DIR_FWD) {                  /* (a direction: by the count of steps since step 1) */
                const uint32_t cnt = (h - org) / (uint32_t)hh, len = ln[t][pp], per = dr[t][pp] == DIR_PING ? 2u * len - 2u : len,
                               c = cnt % per;
                step = (int)(dr[t][pp] == DIR_REV ? len - 1u - c : c < len ? c : per - c);
            }
            d = nud[t][pp][step];
            grid = (int64_t)h * six / 2;
            want = (grid + (int64_t)((hh == 1 ? six / 2 : six * (uint32_t)hh / 2) / PPS) * d / (hh == 1 ? 2 : 1)) / 256;
            if (bar_mute[bb][t]) {                       /* muted in its bar's scene: no note, whenever it falls (its
                                                          * time still the track's) */
                prev = want > prev + PROP_NEAR ? want : prev + PROP_NEAR;
                continue;
            }
            e = got < n ? nth(E_ON, t, got) : 0;
            got++;
            if (want < prev + PROP_NEAR)
                want = prev + PROP_NEAR;
            if (!e || e->a != 30 + t * 20 + pp || e->b != step + 1 ||
                (h && ((int64_t)e->t + SEQ_NEAR_T < want || (int64_t)e->t > want + SEQ_NEAR_T))) {
                snprintf(why, nwhy, "seed %u bpm %.2f phase %u: track %d bar %d (half %u) step %d wants pattern %d at "
                         "%lld, got %s pattern %d step %d at %u (%d notes)", seed, (double)S.bpm, o, t, bb, h, step, pp,
                         (long long)want, e ? "" : "nothing:", e ? e->a - 30 - t * 20 : -1, e ? e->b - 1 : -1,
                         e ? e->t : 0, n);
                return 0;
            }
            prev = e->t;
        }
    }
    return 1;
}
static int prop_run(const char *name, int nudges, int mutes, int scales)
{
    char why[320];
    uint32_t seed;
    int bad = 0;
    cur = name;
    for (seed = 1; seed <= 300; seed++)
        if (!prop_case(seed, nudges, mutes, scales, why, sizeof why) && !bad++)
            printf("  %s\n", why);
    if (bad) {
        printf("FAIL %s: %d of 300 songs\n", cur, bad);
        exit(1);
    }
    printf("ok %s\n", cur);
    return 0;
}
static void t_prop_song(void) { prop_run("prop-song", 0, 0, 0); }
static void t_prop_song_nudge(void) { prop_run("prop-song-nudge", 1, 1, 0); }   /* (and the scenes' mutes) */
static void t_prop_song_scales(void) { prop_run("prop-song-scales", 1, 1, 1); }   /* (h, 1 and 2; 16 and 32 steps) */
/* the same with a direction on each pattern (reverse, ping-pong or forward): the step a count of steps gives, at its time
 * and its nudge, through the pattern switches the bar lines make (line_plan's step 1 is the direction's first) */
static void t_prop_song_dirs(void)
{
    prop_dirs = 1;
    prop_run("prop-song-dirs", 1, 1, 1);
    prop_dirs = 0;
}

/* a song's end with its loop off, step 1 nudged early: the bar after the song's last is not played, not even the
 * step that would fall just before its line (line_plan: the line stops the song) */
static void t_song_end_nudge(void)
{
    cur = "song-end-nudge";
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->nudge = -6;
    P.song.len = 1;
    P.song.loop = 0;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 2;
    S.song_on = 1;
    start();
    run_blocks(3u * 16u * L16);
    CHECK(count(E_ON, 0) == 2 && near(nth(E_ON, 0, 1)->t, 16 * L16 + 8 - 6 * L16 / PPS, SEQ_NEAR_T) && !S.playing);
    printf("ok %s\n", cur);
}

/* a tempo whose sixteenth (Q8 samples, seq_step_q8 of a 1x track) leaves these remainders by 6 and 3: the rounding a
 * clock or an arp would add up (a test of drift wants the worst) */
static uint32_t odd_tempo(uint32_t r6, uint32_t r3)
{
    int b;
    for (b = 6000; b < 18000; b++) {
        uint32_t six;
        S.bpm = (float)b / 100.0f;
        six = seq_step_q8(&S, 0);
        if (six % 6u == r6 && six % 3u == r3)
            return six;
    }
    return 0;
}

/* the transport's start: step 1 nudged late plays late (it played at once, its offset lost), the next on its grid;
 * nudged early it plays at once (nothing before the start) */
static void t_start_nudge(void)
{
    cur = "start-nudge";
    reset();
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    st(0, 0)->nudge = 6;
    start();
    run_blocks(3u * L16);
    CHECK(count(E_ON, 0) == 2 && near(on_n(0)->t, 6u * L16 / PPS, SEQ_NEAR_T) && near(on_n(1)->t, L16, SEQ_NEAR_T));
    reset();
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    st(0, 0)->nudge = -6;
    start();
    run_blocks(3u * L16);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->t == 0 && near(on_n(1)->t, L16, SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* a scale or length changed while it plays, just after a step: the steps after it on the (new) grid, and the step
 * that grid point already had not again (resync played "that step, now" and counted on from there: a step twice,
 * the track late by the rest until a restart) */
static void t_resync_grid(void)
{
    int k, i;
    cur = "resync-grid";
    for (k = 0; k < 2; k++) {                    /* 0: the length 16 -> 32 (the grid stays); 1: the scale 1 -> 2 */
        reset();
        for (i = 0; i < 32; i++)
            note(0, i, 40 + i, 100);
        start();
        run(4u * L16 + 20u);                     /* step 5 played 20 samples ago */
        if (k == 0)
            tp_len_set(&P.pat[0][0], 32);
        else
            P.pat[0][0].scale = TS_2;
        run_blocks(9u * L16);
        CHECK(count(E_ON, 0) >= 7);
        for (i = 0; i < 5; i++)
            CHECK(nth(E_ON, 0, i)->a == 40 + i && near(nth(E_ON, 0, i)->t, (uint32_t)i * L16 + (uint32_t)i / 2u, 2));
        if (k == 0)                              /* steps 6, 7 .. at 5, 6 .. sixteenths */
            for (i = 5; i < 9; i++)
                CHECK(nth(E_ON, 0, i)->a == 40 + i && near(nth(E_ON, 0, i)->t, (uint32_t)i * L16 + (uint32_t)i / 2u,
                                                            SEQ_NEAR_T));
        else                                     /* on the new grid (step k at 2k sixteenths): steps 4, 5 at 6, 8 */
            for (i = 5; i < 7; i++)
                CHECK(nth(E_ON, 0, i)->a == 40 + i - 2 &&
                      near(nth(E_ON, 0, i)->t, (uint32_t)(2 * (i - 2)) * L16 + (uint32_t)(i - 2), SEQ_NEAR_T));
    }
    printf("ok %s\n", cur);
}

/* the MIDI clock out stays on the sequencer's sixteenths: 24 ppqn summed as six_q8 / 6 ran 0..5/256 sample a
 * sixteenth short of them, never re-set while playing (at 104 BPM a millisecond in ten minutes). Each tick goes at a
 * block's end (at most a block late): the means of the first and the last 600 ticks' lateness are compared */
static void t_clock_drift(void)
{
    uint32_t six, n = 0, i;
    double first = 0.0, last = 0.0, late[12000];
    cur = "clock-drift";
    reset();
    six = odd_tempo(5, 2);
    CHECK(six != 0);
    S.clock = SEQ_CLK_SEND;
    start();
    run_blocks((uint32_t)((uint64_t)2000u * six / 256u));
    for (i = 0; i < (uint32_t)nev && n < 12000u; i++)
        if (ev[i].kind == E_MIDI && ev[i].a == 0xF8) {
            uint64_t want = ((uint64_t)(n / 6u) * six + (uint64_t)(n % 6u) * six / 6u) / 256u;
            late[n++] = (double)ev[i].t - (double)want;
        }
    CHECK(n > 11000u);
    for (i = 0; i < 600u; i++) {
        first += late[i] / 600.0;
        last += late[n - 600u + i] / 600.0;
    }
    if (!(last - first < 6.0 && last - first > -6.0))
        printf("  clock: the ticks' mean lateness %.1f samples at the start, %.1f after %u ticks\n", first, last, n);
    CHECK(last - first < 6.0 && last - first > -6.0);
    printf("ok %s\n", cur);
}

/* a held arp's notes stay on its period's grid: the period as six_q8 / den * num ran up to num * (den - 1) / den Q8
 * short a note (8/3 of a sixteenth: 5 Q8 at a sixteenth with 2 over by 3), 40 samples late by its 2000th note */
/* a step fired again while its note of the round before is held, with another note (its scene's pattern another, the
 * conductor, a random track): the entry in off[] is the new note's, and the old one's MIDI off goes out there, once,
 * the voices' offs as ever. The same note again: one off, one on, and one off at its end */
static void t_repick_midi(void)
{
    static const uint8_t NT[4][2] = {{60, 64}, {64, 60}, {62, 0}, {60, 62}};
    cur = "repicked-midi";
    reset();
    S.send_notes = 1;
    par[0][TP_CHAN] = 1;
    P.pat[0][0].scale = TS_1;
    tp_len_set(&P.pat[0][0], 1);
    pat_stw(&P, &P.pat[0][0], 0)->vel = 100;
    pat_stw(&P, &P.pat[0][0], 0)->len = 10;       /* 2 1/2 steps: held at the next round */
    for (int k = 0; k < 4; k++) {                 /* C E, E C (each the other's before), D alone, C D */
        step_t *x = pat_stw(&P, &P.pat[0][0], 0);
        int on = 0, off = 0, von = 0, voff = 0;
        x->note[0] = NT[k][0];
        x->note[1] = NT[k][1];
        nev = 0;
        if (!k)
            start();
        run(k ? L16 : L16 - 100);
        for (int i = 0; i < nev; i++) {
            on += ev[i].kind == E_MIDI && (ev[i].a & 0xF0) == 0x90;
            off += ev[i].kind == E_MIDI && (ev[i].a & 0xF0) == 0x80;
            von += ev[i].kind == E_ON;
            voff += ev[i].kind == E_OFF;
        }
        CHECK(on == (k == 2 ? 1 : 2) && von == on);
        CHECK(off == (k == 0 ? 0 : k == 2 ? 1 : 2) && !voff);   /* (D alone: E's off; C, the second's, is held) */
    }
    nev = 0;
    stop();
    run(4 * L16);
    CHECK(!S.player[0].sent[1] && !S.player[0].sent[2]);
    /* MIDI OUT turned off between the two: the old note's off still goes */
    reset();
    S.send_notes = 1;
    par[0][TP_CHAN] = 1;
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    pat_stw(&P, &P.pat[0][0], 0)->len = 10;
    start();
    run(L16 - 100);
    CHECK(midi_n(0x90) == 1 && midi_n(0x80) == 0);
    S.send_notes = 0;
    pat_stw(&P, &P.pat[0][0], 0)->note[0] = 67;
    run(L16);
    CHECK(midi_n(0x90) == 1 && midi_n(0x80) == 1);
    stop();
    run(4 * L16);
    CHECK(midi_n(0x80) == 1);
    /* the old note played by a key since: the key's now, the step's change leaves it on */
    reset();
    S.send_notes = 1;
    par[0][TP_CHAN] = 1;
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    pat_stw(&P, &P.pat[0][0], 0)->len = 10;
    start();
    run(L16 / 2);
    seq_key(&S, 0, 60, 1, 100);
    run(L16 / 4);
    CHECK(midi_n(0x90) == 2 && midi_n(0x80) == 1);
    pat_stw(&P, &P.pat[0][0], 0)->note[0] = 67;
    run(L16);
    CHECK(midi_n(0x90) == 3 && midi_n(0x80) == 1);
    seq_key(&S, 0, 60, 0, 0);
    run(10);
    CHECK(midi_n(0x80) == 2);
    stop();
    run(4 * L16);
    CHECK(midi_n(0x80) == 3);
    printf("ok %s\n", cur);
}

static void t_arp_drift(void)
{
    uint32_t six;
    int k;
    cur = "arp-drift";
    reset();
    six = odd_tempo(5, 2);
    CHECK(six != 0);
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 3;                           /* 8/3 of a sixteenth (divs.h) */
    par[0][TP_P2] = 0;
    par[0][TP_P3] = 1;
    seq_key(&S, 0, 60, 1, 100);
    run_blocks((uint32_t)((uint64_t)2001u * 8u * six / 3u / 256u));
    CHECK(count(E_ON, 0) >= 2000);
    for (k = 0; k < 2000; k += 100) {
        uint64_t want = (uint64_t)nth(E_ON, 0, 0)->t + (uint64_t)k * 8u * six / 3u / 256u;
        if (!near(nth(E_ON, 0, k)->t, (uint32_t)want, SEQ_NEAR_T))
            printf("  arp: note %d at %u, its grid %llu\n", k, nth(E_ON, 0, k)->t, (unsigned long long)want);
        CHECK(near(nth(E_ON, 0, k)->t, (uint32_t)want, SEQ_NEAR_T));
    }
    printf("ok %s\n", cur);
}

/* the clock out keeps ticking on the sixteenths through a count-in and into bar 1, no tick doubled or dropped: tick
 * n of the transport (counted from the first after the start) is at n sixths of a sixteenth, never more than
 * SEQ_NEAR_T early and at most a block late. six is the sixteenth on track 0's grid (scale 1x, as reset leaves it) */
static void t_clock_countin(void)
{
    uint32_t six, n = 0, i, q, want;
    cur = "clock-countin";
    reset();
    six = seq_step_q8(&S, 0);
    CHECK(six != 0);
    S.clock = SEQ_CLK_SEND;
    S.rec = 1;
    S.count_in = 1;
    start();
    run_blocks(3 * 16 * L16);
    for (i = 0; i < (uint32_t)nev; i++) {
        int ok;
        if (ev[i].kind != E_MIDI || ev[i].a != 0xF8)
            continue;
        q = (uint32_t)ev[i].t * 256u;                 /* (the log's t is samples; the grid is Q8) */
        want = n * six / 6u;
        ok = q + SEQ_NEAR_T * 256u >= want && q <= want + (256u + SEQ_NEAR_T) * 256u;
        if (!ok)
            printf("  clock: tick %u at %u samples, its position %u Q8\n", n, ev[i].t, want);
        CHECK(ok);
        n++;
    }
    if (n + 1u < 3u * 16u * 6u || n > 3u * 16u * 6u + 1u)
        printf("  clock: %u ticks over 3 bars, %u wanted\n", n, 3u * 16u * 6u);
    CHECK(n + 1u >= 3u * 16u * 6u && n <= 3u * 16u * 6u + 1u);
    printf("ok %s\n", cur);
}

/* REC waiting for its first key has no time base (its sixteenth is NEVER), so no clock or Start goes out while it
 * waits (300 s would run a signed Q8 countdown past overflow at about 190 s): at the key, Start and then the ticks */
static void t_clock_rec_wait(void)
{
    uint32_t six, n = 0, i, key, q, want;
    cur = "clock-rec-wait";
    reset();
    six = seq_step_q8(&S, 0);                         /* (track 0 at scale 1x: its step is the sixteenth) */
    CHECK(six != 0);
    S.clock = SEQ_CLK_SEND;
    seq_rec(&S, 2);
    start();
    run_blocks(300u * SEQ_FS);
    CHECK(midi_n(0xFA) == 0 && midi_n(0xF8) == 0 && S.clk_to_next == 0);
    key = now;
    seq_key(&S, 0, 60, 1, 100);
    run_blocks(16u * L16);
    /* the Start at the key's own advance, and one only, and the first byte after the key (no tick before it: it is the
     * first MIDI event of the log at all, which the wait's check above pins) */
    CHECK(midi_n(0xFA) == 1 && nth(E_MIDI, -1, 0)->a == 0xFA && near(nth(E_MIDI, -1, 0)->t, key, 1));
    for (i = 0; i < (uint32_t)nev; i++) {
        int ok;
        if (ev[i].kind != E_MIDI || ev[i].a != 0xF8)
            continue;
        q = (uint32_t)ev[i].t + SEQ_NEAR_T < key ? 0u
                                                 : ((uint32_t)ev[i].t - key) * 256u;   /* (samples after the key, Q8,
                                                                                       * as the log's t is samples) */
        want = n * six / 6u;
        ok = (uint32_t)ev[i].t + SEQ_NEAR_T >= key && q + SEQ_NEAR_T * 256u >= want &&
             q <= want + (256u + SEQ_NEAR_T) * 256u;
        if (!ok)
            printf("  clock: tick %u at %u samples, the key at %u, its position %u Q8\n", n, ev[i].t, key, want);
        CHECK(ok);
        n++;
    }
    if (n + 1u < 16u * 6u || n > 16u * 6u + 1u)
        printf("  clock: %u ticks over 1 bar, %u wanted\n", n, 16u * 6u);
    CHECK(n + 1u >= 16u * 6u && n <= 16u * 6u + 1u);
    printf("ok %s\n", cur);
}

/* a tempo change inside a sixteenth does not re-time the sixteenth in progress: its clock ticks stay on the positions
 * it began with, and the next sixteenth runs at the new tempo (a drop once burst them a block apart) */
static void t_clock_tempo(void)
{
    uint32_t six_old, six_new, six_min, n = 0, i, q = 0, prev = 0;
    cur = "clock-tempo";
    reset();
    S.clock = SEQ_CLK_SEND;
    S.bpm = 200;
    six_old = seq_step_q8(&S, 0);          /* (track 0 at scale 1x: its step is the sixteenth) */
    CHECK(six_old != 0);
    start();
    run_blocks(300);                       /* (a third of the way into the sixteenth in progress) */
    /* (a host write straight to bpm: the pass never sees it, so the countdown already set stays stale) */
    S.bpm = 60;
    six_new = seq_step_q8(&S, 0);
    CHECK(six_new > six_old);
    six_min = six_old;                     /* (the faster sixteenth's: its ticks are the closest that may come) */
    run_blocks(4u * L16);
    for (i = 0; i < (uint32_t)nev; i++) {
        uint64_t want;
        int ok, gap_ok = 1;
        if (ev[i].kind != E_MIDI || ev[i].a != 0xF8)
            continue;
        q = (uint32_t)ev[i].t * 256u;      /* (the log's t is samples; the positions are Q8) */
        if (n < 6u)                        /* the sixteenth in progress: its own sixths of six_old */
            want = (uint64_t)n * six_old / 6u;
        else                               /* its downbeat at six_old, then whole new-tempo sixths */
            want = (uint64_t)six_old + (uint64_t)(n - 6u) * six_new / 6u;
        ok = (uint64_t)q + (uint64_t)SEQ_NEAR_T * 256u >= want &&
             (uint64_t)q <= want + (uint64_t)(256u + SEQ_NEAR_T) * 256u;
        if (n)                             /* no two ticks closer than half a step of the faster tempo */
            gap_ok = q >= prev && q - prev >= six_min / 12u;
        if (!ok || !gap_ok)
            printf("  clock: tick %u at %u samples, its position %llu Q8, the gap before it %u (at least %u)\n", n,
                   ev[i].t, (unsigned long long)want, n ? q - prev : 0u, six_min / 12u);
        CHECK(ok && gap_ok);
        prev = q;
        n++;
    }
    if (n < 15u || n > 18u)
        printf("  clock: %u ticks, 17 wanted (six in the first sixteenth, eleven after it)\n", n);
    CHECK(n >= 15u && n <= 18u);
    printf("ok %s\n", cur);
}

/* switching the clock out on mid-sixteenth takes up its phase on the next sixteenth: no tick at the switch (one there
 * would claim the coming downbeat's position a sixteenth early, and the tick after it would be scheduled on the
 * sixteenth that just ended), the first at the downbeat, then the sixths of the tempo that downbeat began with */
static void t_clock_enable(void)
{
    uint32_t six_old, six_new, n = 0, i, q = 0, prev = 0;
    cur = "clock-enable";
    reset();
    S.bpm = 60;
    S.clock = SEQ_CLK_INTERNAL;
    six_old = seq_step_q8(&S, 0);         /* (track 0 at scale 1x: its step is the sixteenth) */
    CHECK(six_old != 0);
    start();
    run_blocks(300);                      /* (a fortieth of the way into the sixteenth in progress) */
    S.bpm = 200;
    S.clock = SEQ_CLK_SEND;
    six_new = seq_step_q8(&S, 0);
    CHECK(six_new < six_old);
    run_blocks(4u * L16);
    for (i = 0; i < (uint32_t)nev; i++) {
        uint64_t want;
        int ok, gap_ok = 1;
        if (ev[i].kind != E_MIDI || ev[i].a != 0xF8)
            continue;
        q = (uint32_t)ev[i].t * 256u;     /* (the log's t is samples; the positions are Q8) */
        want = (uint64_t)six_old + (uint64_t)n * six_new / 6u;   /* the downbeat, then whole sixths of the new tempo */
        ok = (uint64_t)q + (uint64_t)SEQ_NEAR_T * 256u >= want &&
             (uint64_t)q <= want + (uint64_t)(256u + SEQ_NEAR_T) * 256u;
        if (n)                            /* no two ticks closer than half a step of the tempo in force */
            gap_ok = q >= prev && q - prev >= six_new / 12u;
        if (!ok || !gap_ok)
            printf("  clock: tick %u at %u samples, its position %llu Q8, the gap before it %u (at least %u)\n", n,
                   ev[i].t, (unsigned long long)want, n ? q - prev : 0u, six_new / 12u);
        CHECK(ok && gap_ok);
        prev = q;
        n++;
    }
    if (n < 20u || n > 22u)
        printf("  clock: %u ticks over the sixteenth in progress and four more, 21 wanted\n", n);
    CHECK(n >= 20u && n <= 22u);
    printf("ok %s\n", cur);
}

/* a coarse advance (one call longer than a pulse: 2001 samples at 220 BPM, a pulse 501) skips the clock ticks it
 * missed rather than bursting them (they went out a stretch apart, then 19 samples): each tick sent is at its own
 * position's time, never early and less than a pulse late, the positions climbing, and no two ticks closer than a
 * pulse less a block (each goes at a stretch's end, up to a block after its time) */
static void t_clock_stale(void)
{
    uint32_t six, pulse, i, n = 0, pos = 0, prev = 0;
    cur = "clock-stale";
    reset();
    S.clock = SEQ_CLK_SEND;
    S.bpm = 220;
    six = seq_step_q8(&S, 0);             /* (track 0 at scale 1x: its step is the sixteenth) */
    CHECK(six != 0);
    pulse = six / 6u;
    start();
    run(2001);
    run_blocks(4u * six / 256u);
    for (i = 0; i < (uint32_t)nev; i++) {
        uint32_t q, p;
        int ok;
        if (ev[i].kind != E_MIDI || ev[i].a != 0xF8)
            continue;
        q = (uint32_t)ev[i].t * 256u;     /* (the log's t is samples; the positions are Q8) */
        p = n ? pos + 1u : 0u;            /* the tick's position (in sixths): the first after the last one's that is
                                           * less than a pulse behind it (the ones further behind: skipped) */
        while ((uint32_t)((uint64_t)p * six / 6u) + pulse <= q)
            p++;
        ok = q + SEQ_NEAR_T * 256u >= (uint32_t)((uint64_t)p * six / 6u) && (!n || q - prev + 256u * 256u >= pulse);
        if (!ok)
            printf("  clock: tick %u at %u samples, position %u at %u Q8, the gap before it %u (a pulse %u)\n", n,
                   ev[i].t, p, (uint32_t)((uint64_t)p * six / 6u), n ? q - prev : 0u, pulse);
        CHECK(ok);
        pos = p;
        prev = q;
        n++;
    }
    CHECK(n >= 20u);
    printf("ok %s\n", cur);
}

/* T(p) of the one-clock design (ticks, 24 a sixteenth, to samples Q8 at sixteenth six), in 64 bits: no wrap */
static uint64_t tq8(uint64_t p, uint32_t six) { return p * six / 24u; }

/* an arp (3 sixteenths, 72 ticks) begun just after the 62nd sixteenth keeps the grid from the song's step 1 across the
 * 64th: notes at 63, 66, 69, 72 (its grid counted from step_tick & 63 put them at 65, 68, 71, a sixteenth off the
 * same arp begun past the 64th) */
static void t_arp_grid_64(void)
{
    uint32_t k;
    cur = "arp-grid-64";
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 2;                           /* 3 sixteenths: 72 ticks, from tick0 = 0 */
    par[0][TP_P3] = 1;
    start();
    run_to(62u * L16 + 100u);
    seq_key(&S, 0, 60, 1, 100);
    run_blocks(11u * L16);
    CHECK(count(E_ON, 0) == 4);
    for (k = 0; k < 4u; k++) {
        uint32_t six = 63u + 3u * k;
        if (!near(on_n((int)k)->t, six * L16 + six / 2u, SEQ_NEAR_T))
            printf("  arp: note %u at %u, sixteenth %u at %u\n", k, on_n((int)k)->t, six, six * L16 + six / 2u);
        CHECK(near(on_n((int)k)->t, six * L16 + six / 2u, SEQ_NEAR_T));
    }
    printf("ok %s\n", cur);
}

/* a grid phrase a whole period late plays once, not twice: a 72-tick arp at 60 BPM, 150 BPM from sample 10,000 (latched
 * at sixteenth 1, 11,025, under the countdown set at 60 to point 72, so it is due at 19,845 and noticed at 33,075 --
 * just as point 144 is due). Every note on a grid point's time (tick p by the tempo of the sixteenth it falls in), the
 * points strictly increasing: no two notes at one time. (Point 72 is skipped by design: its countdown, set at 60 BPM,
 * is not retimed, and by the time it runs out its successor is due) */
static uint64_t catchup_at(uint32_t p) { return p < 24u ? (uint64_t)p * 11025u / 24u : 11025u + (uint64_t)(p - 24u) * 4410u / 24u; }
static uint64_t catchup_b_at(uint32_t p)   /* (case b: the sixteenths' times summed, each at the tempo it latched) */
{
    uint64_t b = 0;                           /* (sixteenth k's time, Q8) */
    uint32_t k, six;
    for (k = 0;; k++) {
        float bpm = b < 5000u * 256u ? 100.1f : b < 17000u * 256u ? 260.2f : 280.0f;
        six = (uint32_t)((float)SEQ_FS * 60.0f / bpm / 4.0f * 256.0f);
        if (k == p / 24u)
            return (b + (uint64_t)(p % 24u) * six / 24u) >> 8;
        b += six;
    }
}
static void t_arp_catchup(void)
{
    uint32_t prev = 0, six260;
    int k, n;
    cur = "arp-catchup";
    reset();
    S.bpm = 60;
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 2;                           /* 72 ticks */
    par[0][TP_P3] = 1;
    start();
    seq_key(&S, 0, 60, 1, 100);
    run_blocks(10000u);
    /* (a host write straight to bpm: the pass never sees it, so the countdown already set stays stale) */
    S.bpm = 150;
    run_blocks(60000u);
    n = count(E_ON, 0);
    CHECK(n >= 4);
    for (k = 0; k < n; k++) {
        uint32_t t = on_n(k)->t, p = 0;
        while (catchup_at(p + 72u) <= t)
            p += 72u;
        if (catchup_at(p + 72u) - t < t - catchup_at(p))   /* (the nearest point) */
            p += 72u;
        if (!near(t, (uint32_t)catchup_at(p), SEQ_NEAR_T) || (k && p <= prev))
            printf("  arp: note %d at %u, point %u at %u (the one before: %u)\n", k, t, p, (uint32_t)catchup_at(p),
                   prev);
        CHECK(near(t, (uint32_t)catchup_at(p), SEQ_NEAR_T) && (!k || p > prev));
        prev = p;
    }
    /* (b) a 64-tick arp at 100.1 BPM, 260.2 from sample 5,000 (latched at sixteenth 1) and 280 from 17,000 (at
     * sixteenth 6): the successor's countdown lands positive but under SEQ_DUE, due in the same pass (two notes at
     * 17,622 when the skip tested it against 0). Tick p at its sixteenth's time plus p % 24 of that sixteenth's tempo,
     * but for note 2 (point 192): its countdown was set at note 1 while 260.2 was in force, and the host's writes
     * below go straight to bpm, so the countdown stays stale and it falls a period at 260.2 after note 1, not on the
     * 280 grid (a change through seq_set_tempo is what the pass would retime) */
    reset();
    S.bpm = 100.1f;
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 3;                           /* 64 ticks */
    par[0][TP_P3] = 1;
    start();
    seq_key(&S, 0, 60, 1, 100);
    run_blocks(5000u);
    /* (a host write straight to bpm: the pass never sees it, so the countdown already set stays stale) */
    S.bpm = 260.2f;
    six260 = seq_step_q8(&S, 0);
    run_blocks(12000u);
    S.bpm = 280.0f;
    run_blocks(40000u);
    n = count(E_ON, 0);
    CHECK(n >= 8);
    for (k = 0; k < n; k++) {
        uint32_t t = on_n(k)->t, p = 0, want;
        while (catchup_b_at(p + 64u) <= t)
            p += 64u;
        if (catchup_b_at(p + 64u) - t < t - catchup_b_at(p))   /* (the nearest point) */
            p += 64u;
        want = k == 2 ? on_n(1)->t + (uint32_t)((uint64_t)64u * six260 / 24u / 256u) : (uint32_t)catchup_b_at(p);
        if (!near(t, want, SEQ_NEAR_T) || (k && (p <= prev || t == on_n(k - 1)->t)))
            printf("  arp: note %d at %u, point %u at %u (the one before: %u)\n", k, t, p, want, prev);
        CHECK(near(t, want, SEQ_NEAR_T) && (!k || (p > prev && t != on_n(k - 1)->t)));
        prev = p;
    }
    printf("ok %s\n", cur);
}

/* with the transport stopped a held arp runs on its phrase clock: note k at the first note's time plus T(64k) - T(0),
 * over 2000 notes (128,000 ticks: past T's 2^32 wrap in Q8, so the test sums in 64 bits) */
static void t_arp_stopped(void)
{
    uint32_t six;
    int k;
    cur = "arp-stopped";
    reset();
    six = odd_tempo(5, 2);
    CHECK(six != 0);
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 3;                           /* 8/3 of a sixteenth: 64 ticks */
    par[0][TP_P3] = 1;
    seq_key(&S, 0, 60, 1, 100);
    run_blocks((uint32_t)(tq8(2001u * 64u, six) / 256u));
    CHECK(count(E_ON, 0) >= 2000);
    for (k = 0; k < 2000; k++) {
        uint64_t want = (uint64_t)on_n(0)->t + (tq8((uint64_t)k * 64u, six) - tq8(0, six)) / 256u;
        if (!near(on_n(k)->t, (uint32_t)want, SEQ_NEAR_T))
            printf("  arp: note %d at %u, its phrase's grid %llu\n", k, on_n(k)->t, (unsigned long long)want);
        CHECK(near(on_n(k)->t, (uint32_t)want, SEQ_NEAR_T));
    }
    printf("ok %s\n", cur);
}

/* every arp note on counts an attack, whatever its pitch and however its phrase started: the Players page's light is
 * keyed on the count (app/pages/drawn.c pl_light), because a repeated pitch is a new note there and a release and a re-press
 * inside one frame is a new phrase -- a position or a pitch alone cannot tell those from a continuation */
static void t_arp_attack(void)
{
    uint32_t six;
    uint8_t a1, a2;
    cur = "arp-attack";
    reset();
    six = odd_tempo(5, 2);                       /* (as t_arp_stopped: the step, computed at this tempo) */
    CHECK(six != 0);
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 3;                           /* 64 ticks: a note every 2/3 of a sixteenth */
    par[0][TP_P3] = 1;
    seq_key(&S, 0, 60, 1, 100);                  /* one key, one octave: every note the same pitch */
    run_blocks((uint32_t)(tq8(201u * 64u, six) / 256u));
    a1 = S.player[0].arp_att;
    if (a1 != (uint8_t)count(E_ON, 0))
        printf("  arp: %u attacks, %d notes\n", (unsigned)a1, count(E_ON, 0));
    CHECK(a1 >= 8u);
    CHECK(a1 == (uint8_t)count(E_ON, 0));        /* exactly one a note, the same pitch's too: a pitch counts one */
    seq_key(&S, 0, 60, 0, 0);                    /* a release and a press again: the phrase starts over at the same */
    run_blocks(200);                             /* position, so only a counted attack can see the new note */
    seq_key(&S, 0, 60, 1, 100);
    run_blocks((uint32_t)(tq8(56u, six) / 256u));   /* (to the new phrase's first note only) */
    a2 = S.player[0].arp_att;
    if (a2 != (uint8_t)(a1 + 1u))
        printf("  arp: %u attacks before the restart, %u after it\n", (unsigned)a1, (unsigned)a2);
    CHECK(a2 == (uint8_t)(a1 + 1u));             /* the restart's first note is exactly one attack */
    printf("ok %s (%u attacks, then %u)\n", cur, (unsigned)a1, (unsigned)a2);
}

/* under a clock in (a tick every 1102 samples, the whole run) a held arp runs on the transport's grid at the loop's
 * tempo (stage 5: a clock in has a transport clock), so once the loop has settled its notes are one period apart, on
 * the grid counted from step 1: the sixteenth the grid is counted in is the loop's own, still converging (b = 2^-8,
 * a few samples a sixteenth at the start), so over the run's 550 periods the note runs at most a block past the final
 * tempo's grid -- no drift, only the loop's settling */
static void t_arp_ext(void)
{
    uint32_t six;
    int i, k;
    cur = "arp-ext";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 3;                           /* 64 ticks */
    par[0][TP_P3] = 1;
    seq_ext_clock(&S);
    start();
    seq_key(&S, 0, 60, 1, 100);
    for (i = 0; i < 601 * 16 + 32; i++) {        /* (16 clock ticks a note, the note at the key, and a margin) */
        run(1102);
        seq_ext_clock(&S);
        seq_advance(&S, 0, &sink);
    }
    CHECK(S.ext == 1);
    CHECK(count(E_ON, 0) >= 600);
    six = seq_step_q8(&S, 0);
    for (k = 51; k < 600; k++) {
        uint64_t want = (uint64_t)on_n(50)->t + (tq8((uint64_t)k * 64u, six) - tq8(50u * 64u, six)) / 256u;
        uint32_t gap = on_n(k)->t - on_n(k - 1)->t,
                 per = (uint32_t)((tq8((uint64_t)k * 64u, six) - tq8((uint64_t)(k - 1) * 64u, six)) / 256u);
        int ok = near(gap, per, 2u) && near(on_n(k)->t, (uint32_t)want, 256u);
        if (!ok)
            printf("  arp: note %d at %u (the gap %u, %u wanted), its grid %llu\n", k, on_n(k)->t, gap, per,
                   (unsigned long long)want);
        CHECK(ok);
    }
    printf("ok %s\n", cur);
}

/* a held arp across PLAY moves onto the beat that starts there (upstream 61d9f9ab: its own grid stayed off the beat for
 * good): its notes before PLAY on its phrase's grid, the first after it on PLAY's downbeat, then a sixteenth each; STOP
 * lets the keys go, so its phrase ends; a key after it starts a new phrase at once, on its own grid */
static void t_arp_start_stop(void)
{
    uint32_t six, key, n, go;
    int k;
    cur = "arp-start-stop";
    reset();
    six = seq_step_q8(&S, 0);
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 7;                           /* a sixteenth: 24 ticks */
    par[0][TP_P3] = 1;
    seq_key(&S, 0, 60, 1, 100);
    run(2u * L16 + L16 / 3u);                    /* (between its third note and its fourth) */
    go = now;
    seq_start(&S, 1);
    seq_advance(&S, 0, &sink);
    run_blocks(32u * L16);
    n = (uint32_t)count(E_ON, 0);
    CHECK(n >= 35u);
    for (k = 0; k < (int)n; k++) {
        uint64_t want = k < 3 ? (uint64_t)on_n(0)->t + tq8((uint64_t)k * 24u, six) / 256u
                              : (uint64_t)go + tq8((uint64_t)(k - 3) * 24u, six) / 256u;
        if (!near(on_n(k)->t, (uint32_t)want, SEQ_NEAR_T))
            printf("  arp: note %d at %u, its phrase's grid %llu\n", k, on_n(k)->t, (unsigned long long)want);
        CHECK(near(on_n(k)->t, (uint32_t)want, SEQ_NEAR_T));
    }
    seq_stop(&S);
    seq_advance(&S, 0, &sink);
    run_blocks(16u * L16);
    CHECK((uint32_t)count(E_ON, 0) == n);       /* STOP ended the phrase: no note at all */
    nev = 0;
    key = now;
    seq_key(&S, 0, 60, 1, 100);
    run_blocks(4u * L16 + L16 / 2u);
    CHECK(count(E_ON, 0) == 5 && on_n(0)->t >= key && on_n(0)->t <= key + 256u + SEQ_NEAR_T);
    for (k = 1; k < 5; k++) {
        uint64_t want = (uint64_t)on_n(0)->t + tq8((uint64_t)k * 24u, six) / 256u;
        CHECK(near(on_n(k)->t, (uint32_t)want, SEQ_NEAR_T));
    }
    printf("ok %s\n", cur);
}

/* a grid phrase across a clock in's arrival and its timeout half a second later: it stays on the transport's grid
 * (stage 5: a clock in has a transport clock, so the phrase never leaves it) with no note doubled or skipped. The
 * clock's first tick snaps the sixteenth's boundary to itself, so the grid's points move by up to half a sixteenth;
 * the note already placed across the arrival keeps the time it was placed at (a snap moves the grid, not what has
 * been scheduled), and from there the notes are the grid's next points, the count over the second the one that gives,
 * no two notes closer than half a period anywhere (the clock in's tempo is 120 too: one tick leaves its estimate
 * where it starts) */
static void t_arp_clock_in(void)
{
    uint32_t six, P, at, prev = 0, n = 0, want = 0, point = 0;
    int i, k, cross, skip;
    cur = "arp-clock-in";
    reset();
    six = seq_step_q8(&S, 0);
    P = six / 256u;                              /* (a sixteenth: the period, 24 ticks) */
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 7;
    par[0][TP_P3] = 1;
    start();
    run(L16 / 2u);
    seq_key(&S, 0, 60, 1, 100);
    run(3u * L16);
    CHECK(count(E_ON, 0) == 3 && near(on_n(0)->t, L16, SEQ_NEAR_T) && near(on_n(1)->t, 2u * L16 + 1u, SEQ_NEAR_T) &&
          near(on_n(2)->t, 3u * L16 + 1u, SEQ_NEAR_T));
    S.clock = SEQ_CLK_RECEIVE;
    seq_ext_clock(&S);
    seq_advance(&S, 0, &sink);
    CHECK(S.ext == 1);
    at = now;                                    /* (the snap's grid: the tick, and a period on from it) */
    run(SEQ_FS);
    CHECK(S.ext == 0);
    run(4u * L16);
    CHECK(six == seq_step_q8(&S, 0));            /* (the timeout: internal, at the loop's tempo) */
    want = 1;                                    /* (the note placed across the arrival: the internal grid's) */
    for (k = 1; (uint32_t)(tq8((uint64_t)k * 24u, six) / 256u) < SEQ_FS; k++)
        want++;
    cross = skip = 0;                             /* (the note the snap moved the grid under, and the snap's gaps) */
    for (i = 0; i < nev; i++) {
        uint32_t t, m = 0;
        int ok;
        if (ev[i].kind != E_ON || ev[i].trk != 0)
            continue;
        t = ev[i].t;
        if (t > at && !cross) {                   /* it keeps the time it was placed at */
            cross = skip = 1;
            prev = t;
            n += t < at + SEQ_FS;
            continue;
        }
        ok = !prev || skip || t - prev >= P / 2u;   /* (the gaps either side of that note are the snap's) */
        skip = 0;
        if (t > at) {                             /* (the snap's grid: its points, from the tick, one after another) */
            m = (t - at) / P;
            ok = ok && m == point + 1u && near(t, at + m * P, SEQ_NEAR_T);
            point = m;
        }
        if (!ok)
            printf("  arp: a note at %u, %u after the one before (its point %u, the period %u)\n", t, t - prev, m, P);
        CHECK(ok);
        prev = t;
        n += t >= at && t < at + SEQ_FS;
    }
    if (n != want)
        printf("  arp: %u notes in the second, %u wanted\n", n, want);
    CHECK(want && n == want);
    printf("ok %s\n", cur);
}

/* a clock in that arrives and times out between two of a held phrase's notes: the phrase keeps the transport's grid
 * through both (stage 5: a clock in has a transport clock, and the timeout keeps the countdowns that are running). The
 * note at 44,100 was placed before the arrival (60 BPM) and keeps its time (a snap moves the grid, not what has been
 * scheduled). The snap anchors the tick's own position at 12,000: the sixteenth boundary it fires is six_n = 2 there,
 * and the phrase's point 192 is seven sixteenths after that boundary -- 168 ticks at the loop's 120 BPM sixteenth
 * (5,512.5), 38,587.5 -- so the next note is at 50,587.5, a snap's short gap from the one before it. From the timeout
 * the sequencer is internal at the stored tempo again (60: a clock in never writes it), so the gap after that is the
 * period at 60 (96 ticks, 44,100) and nothing is doubled */
static void t_arp_clock_loss(void)
{
    uint32_t at, six0;
    cur = "arp-clock-loss";
    reset();
    S.bpm = 60;
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 1;                           /* 96 ticks: a note every 44,100 samples at 60 */
    par[0][TP_P3] = 1;
    start();
    seq_key(&S, 0, 60, 1, 100);
    run_blocks(12000u);
    S.clock = SEQ_CLK_RECEIVE;
    seq_ext_clock(&S);
    seq_advance(&S, 0, &sink);
    CHECK(S.ext == 1);
    at = now;                                    /* (the snap's anchor: the tick's position) */
    six0 = S.six_cur;
    while (S.ext && now < 12000u + SEQ_FS)
        run_blocks(256u);
    run_to(12000u + SEQ_FS);
    CHECK(S.ext == 0 && S.bpm == 60.0f);         /* (the stored tempo: a clock in leaves it alone) */
    run_blocks(100000u - now);
    /* the note at 0 and the one placed at 44,100 keep their times; the snap moves the grid under the second, and the
     * gap after it is the snap's (short, by design). From the timeout the gap is the period at 60 (96 ticks, 44,100):
     * no note doubled or dropped */
    CHECK(count(E_ON, 0) == 4 && near(on_n(0)->t, 0, SEQ_NEAR_T) && near(on_n(1)->t, 44100u, SEQ_NEAR_T));
    CHECK(near(on_n(2)->t, at + (uint32_t)(tq8(168u, six0) / 256u), SEQ_NEAR_T));
    CHECK(near(on_n(3)->t, on_n(2)->t + 44100u, SEQ_NEAR_T));   /* (the stored tempo's period from there) */
    CHECK(on_n(3)->t - on_n(2)->t >= 22050u);     /* (no burst: the snap's own short gap is the one at 1 -> 2) */
    printf("ok %s\n", cur);
}

/* a key in the very call a clock in times out (60 BPM in, the stored tempo 120): the timeout goes internal again at
 * the stored tempo and keeps the countdowns and the sixteenth in progress (its samples are the loop's, six_cur), so the
 * phrase the key starts is on the transport's grid there -- its first note at the grid's next point, timed in the
 * sixteenth in progress (playing now when that is under an eighth of a period away), then one period on: 72 ticks at
 * the stored 120, 16,537.5 samples */
static void t_arp_ext_timeout(void)
{
    uint32_t six, key, d, wait, per, i;
    int n;
    cur = "arp-ext-timeout";
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 2;                           /* 72 ticks */
    par[0][TP_P3] = 1;
    S.clock = SEQ_CLK_RECEIVE;
    seq_ext_clock(&S);
    start();
    for (n = 0; n < 72; n++) {                   /* (three beats of a clock in at 60 BPM) */
        run(1838);
        seq_ext_clock(&S);
        seq_advance(&S, 0, &sink);
    }
    run(SEQ_FS / 2u);                            /* (to the timeout's edge: it falls in the next call) */
    CHECK(S.ext == 1);
    key = now;
    d = (S.tick0 + 72u * 1000u - 24u * S.six_n) % 72u;   /* (the grid's first point at or after the sixteenth) */
    wait = (uint32_t)(S.six_to_next / 256u) + (uint32_t)(tq8(d, S.six_cur) / 256u);
    seq_key(&S, 0, 60, 1, 100);
    run(1);
    CHECK(S.ext == 0 && S.bpm == 120.0f);        /* (the stored tempo, not the clock's 60) */
    six = seq_step_q8(&S, 0);
    per = (uint32_t)(tq8(72u, six) / 256u);
    CHECK(per == 16537u);                        /* (72 ticks at 120 BPM: three sixteenths) */
    run_blocks(3u * per);
    CHECK(count(E_ON, 0) >= 2);
    if (!near(on_n(0)->t, key + (wait < per / 8u ? 0u : wait), SEQ_NEAR_T))
        printf("  arp: the first note at %u, its point %u after the key at %u\n", on_n(0)->t, wait, key);
    CHECK(near(on_n(0)->t, key + (wait < per / 8u ? 0u : wait), SEQ_NEAR_T));
    for (i = 0; i + 2u < (uint32_t)count(E_ON, 0) && i < 3u; i++)
        CHECK(near(nth(E_ON, 0, (int)i + 1)->t, nth(E_ON, 0, (int)i)->t + per, SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* a phrase begun in a count-in takes bar 1's grid (tick0, known from the start), which runs back into the count-in: a
 * 1/16 arp keyed two sixteenths before the downbeat is heard at the next sixteenth, 15, inside the count-in (with the
 * grid only from tick0 on it waited for the downbeat: this case discriminates that); a 72-tick arp keyed there has its
 * next point at the downbeat (points 13, 16: 13 is a period behind, not played), then 19, 22 .. -- bar 1's phase
 * (tick0 set at the count-in's end would put it a sixteenth off) */
static void t_arp_countin(void)
{
    static const uint8_t SP[2] = {7, 2}, FIRST[2] = {15, 16}, STEP[2] = {1, 3};   /* (1/16, 72 ticks) */
    int c, k, n;
    cur = "arp-countin";
    for (c = 0; c < 2; c++) {
        reset();
        par[0][TP_PLAYER] = PL_ARP;
        par[0][TP_P1] = SP[c];
        par[0][TP_P3] = 1;
        S.rec = 1;
        S.count_in = 1;
        start();
        run_to(14u * L16 + 100u);
        seq_key(&S, 0, 60, 1, 100);
        run_blocks(48u * L16);
        n = count(E_ON, 0);
        CHECK(n >= 3);
        for (k = 0; k < n; k++) {
            uint32_t six = FIRST[c] + STEP[c] * (uint32_t)k;
            if (!near(on_n(k)->t, six * L16 + six / 2u, SEQ_NEAR_T))
                printf("  arp: note %d at %u, sixteenth %u at %u\n", k, on_n(k)->t, six, six * L16 + six / 2u);
            CHECK(near(on_n(k)->t, six * L16 + six / 2u, SEQ_NEAR_T));
        }
    }
    printf("ok %s\n", cur);
}

/* a start from bar 2 keeps the arp's grid from the song's step 1, 16 sixteenths before it: a 72-tick arp keyed at the
 * start is on points -384 + 72k, the first at sixteenth 2 (48 ticks), then 5, 8 (its grid counted from the start put
 * them at 0, 3, 6: a 3-sixteenth arp's phase hung on which bar the play began at) */
static void t_arp_start_at(void)
{
    int k, n;
    cur = "arp-start-at";
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 2;                           /* 3 sixteenths: 72 ticks */
    par[0][TP_P3] = 1;
    now = 0;
    seq_start_at(&S, 0, 16);                     /* (track 0 at scale 1x: step 16 is bar 2) */
    seq_advance(&S, 0, &sink);
    seq_key(&S, 0, 60, 1, 100);
    run_blocks(9u * L16);
    n = count(E_ON, 0);
    CHECK(n == 3);
    for (k = 0; k < n; k++) {
        uint32_t six = 2u + 3u * (uint32_t)k;
        if (!near(on_n(k)->t, six * L16 + six / 2u, SEQ_NEAR_T))
            printf("  arp: note %d at %u, sixteenth %u at %u\n", k, on_n(k)->t, six, six * L16 + six / 2u);
        CHECK(near(on_n(k)->t, six * L16 + six / 2u, SEQ_NEAR_T));
    }
    printf("ok %s\n", cur);
}

/* a live key's grid arp under the look-ahead (the keys played a block, 256 samples, behind the sequencer:
 * seq_keys_live's lead, in Q8 as engine_render passes it): the first note snaps to the point just after the key, and
 * every note is on its grid point's time (the lead taken off a point's countdown, which the look-ahead already places at
 * its sequencer time, put the second a block early: 27,306 for 27,562) */
static void t_arp_live_lead(void)
{
    int k;
    cur = "arp-live-lead";
    reset();
    S.bpm = 120;
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 7;                           /* 1/16: 24 ticks */
    par[0][TP_P3] = 1;
    start();
    run_blocks(4u * L16 + 2u - 4u);              /* (4 samples before sixteenth 4: under an eighth of a period) */
    seq_key(&S, 0, 60, 1, 100);
    seq_keys_live(&S, 256u << 8, &sink);
    run_blocks(4u * L16 + L16 / 2u);
    CHECK(count(E_ON, 0) == 5);
    for (k = 0; k < 5; k++) {
        uint32_t six = 4u + (uint32_t)k;
        if (!near(on_n(k)->t, six * L16 + six / 2u, SEQ_NEAR_T))
            printf("  arp: note %d at %u, sixteenth %u at %u\n", k, on_n(k)->t, six, six * L16 + six / 2u);
        CHECK(near(on_n(k)->t, six * L16 + six / 2u, SEQ_NEAR_T));
    }
    printf("ok %s\n", cur);
}

/* a song with its loop off ends at its last bar line: the next bar's downbeat doesn't sound, and the clock out
 * stops there (a bar's 96 ticks, no 97th at the line, then the stop) */
static void t_song_end(void)
{
    int i, clocks = 0;
    cur = "song-end";
    reset();
    S.clock = SEQ_CLK_SEND;
    note(0, 0, 60, 100);
    note(0, 8, 62, 100);
    P.song.len = 1;
    P.song.loop = 0;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 1;
    S.song_on = 1;
    start();
    run_blocks(3 * 16 * L16);         /* (as engine_render: the clock goes at a stretch's end) */
    CHECK(!S.playing && count(E_ON, 0) == 2 && on_n(0)->a == 60 && on_n(1)->a == 62);
    for (i = 0; i < nev; i++)
        clocks += ev[i].kind == E_MIDI && ev[i].a == 0xF8;
    CHECK(clocks == 96 && midi_n(0xFC) == 1);
    /* (the stop after the start and the 96, at the bar line) */
    CHECK(nth(E_MIDI, -1, 97)->a == 0xFC && near(nth(E_MIDI, -1, 97)->t, 16 * L16 + 8, 1));
    printf("ok %s\n", cur);
}

static void t_brain(void)
{
    cur = "brain";
    CHECK(brain_shift(60, 0, BS_MAJOR, 2, 1, 0) == 64 && brain_shift(62, 0, BS_MAJOR, 2, 1, 0) == 65 &&
          brain_shift(64, 0, BS_MAJOR, 2, 1, 0) == 67);
    CHECK(brain_shift(60, 0, BS_MAJOR, 2, 2, 0) == 64 && brain_shift(62, 0, BS_MAJOR, 2, 2, 0) == 66);
    CHECK(brain_shift(60, 0, BS_MAJOR, -1, 1, 0) == 59 && brain_shift(60, 0, BS_MAJOR, 7, 1, 0) == 72);
    CHECK(brain_shift(61, 0, BS_MAJOR, 1, 1, 0) == 63);          /* C# keeps its sharp: D# */
    CHECK(brain_shift(61, 0, BS_MAJOR, 1, 1, 1) == 62);          /* with SNAP it goes to C first: D */
    CHECK(brain_shift(60, 0, BS_MAJOR, 2, 0, 0) == 60);
    /* degree 0: the notes as played (C# stays C#), unless the conductor's SNAP is on: then diatonic puts them in the
     * scale (issue #49); transpose and no leave them either way */
    CHECK(brain_shift(61, 0, BS_MAJOR, 0, 1, 0) == 61 && brain_shift(65, 9, BS_LYDIAN, 0, 1, 0) == 65);
    CHECK(brain_shift(61, 0, BS_MAJOR, 0, 1, 1) == 60 && brain_shift(66, 9, BS_LYDIAN, 0, 1, 1) == 66 &&
          brain_shift(65, 9, BS_LYDIAN, 0, 1, 1) == 64);
    CHECK(brain_shift(61, 0, BS_MAJOR, 0, 2, 1) == 61 && brain_shift(61, 0, BS_MAJOR, 0, 0, 1) == 61);
    CHECK(scale_step(60, 0, BS_CHROMATIC, 3) == 63 && scale_step(60, 9, BS_MINOR, 1) == 62);
    /* in the sequence: a diatonic follower's C# step at degree 0 plays C#; with the conductor's SNAP on, C */
    for (int sn = 0; sn < 2; sn++) {
        reset();
        note(0, 0, 61, 100);
        par[0][TP_BRAIN] = 1;
        par[AUX_BRAIN][TP_BSNAP] = (uint8_t)sn;
        start();
        run(L16);
        CHECK(on_n(0)->a == (sn ? 60 : 61));
        stop();
    }
    par[AUX_BRAIN][TP_BSNAP] = 0;
    /* the brain in the sequence: the BRAIN track's key sets the degree, routed tracks follow */
    reset();
    note(0, 0, 60, 100);
    note(1, 0, 60, 100);
    par[0][TP_BRAIN] = 1;
    start();
    seq_brain_key(&S, 64, 1);         /* E over C major: +2 degrees */
    run(17 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 64);
    CHECK(nth(E_ON, 1, 1)->a == 60);  /* not routed */
    /* a brain step: a chord whose lowest note is A3 (57), two degrees under C: the C goes to A */
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[0] = 60;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[1] = 57;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[2] = 64;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->vel = 100;
    stop();
    nev = 0;
    start();
    run(L16);
    CHECK(on_n(0)->a == 57);
    /* a chord on the brain's keys: the lowest key held is the root */
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[0] = pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[1] = pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[2] = 0;
    stop();
    nev = 0;
    seq_brain_key(&S, 64, 0);         /* the E from above goes */
    seq_brain_key(&S, 71, 1);         /* B, then G under it: a G chord, +4 degrees */
    seq_brain_key(&S, 67, 1);
    start();
    run(L16);
    CHECK(on_n(0)->a == 67);
    seq_brain_key(&S, 71, 0);
    seq_brain_key(&S, 67, 0);
    run(10);
    /* the link track plays the brain's keys as pressed, in parallel */
    par[AUX_BRAIN][TP_E4] = 2;        /* track 2 */
    par[1][TP_BRAIN] = 0;
    nev = 0;
    seq_brain_key(&S, 62, 1);
    run(10);
    CHECK(count(E_ON, 1) == 1 && nth(E_ON, 1, 0)->a == 62 && S.brain_link == 2);
    seq_brain_key(&S, 62, 0);
    run(10);
    CHECK(count(E_OFF, 1) == 1);
    par[AUX_BRAIN][TP_E4] = 0;
    stop();
    nev = 0;
    start();
    /* a scene carries the brain's state */
    P.scene[1].used = 1;
    P.scene[1].brain_deg = (uint8_t)(int8_t)4;
    P.scene[1].brain_key = 0;
    P.scene[1].brain_scale = BS_MAJOR;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[0] = 0;
    seq_set_scene(&S, 1);
    run(17 * L16);
    CHECK(on_n(1)->a == 67);
    printf("ok %s\n", cur);
}

static void t_follow(void)             /* the conductor's FOLLOW track: its lowest note sets the chord */
{
    cur = "follow";
    reset();
    par[AUX_BRAIN][TP_E1] = 3;        /* T3's notes */
    st(2, 0)->note[0] = 67;           /* G under B, D: G is +4 degrees, the nearer way -3 */
    st(2, 0)->note[1] = 71;
    st(2, 0)->note[2] = 74;
    st(2, 0)->vel = 100;
    note(2, 4, 41, 100);              /* F2, a bass note: +3 whatever its octave */
    note(0, 0, 60, 100);              /* T1 follows: the same step hears the chord (T3 fires first) */
    note(0, 4, 60, 100);
    note(1, 0, 60, 100);              /* T2 does not */
    par[0][TP_BRAIN] = 1;
    par[2][TP_BRAIN] = 1;             /* (routed, but the chords' track follows nothing) */
    start();
    run(5 * L16 + 10);
    CHECK(on_n(0)->a == 55 && on_n(1)->a == 65);   /* C down to G (-3), then up to F (+3) */
    CHECK(nth(E_ON, 1, 0)->a == 60);
    CHECK(nth(E_ON, 2, 0)->a == 67 && nth(E_ON, 2, 3)->a == 41);   /* T3 plays as written */
    /* the conductor's own steps give way to the FOLLOW track */
    stop();
    nev = 0;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[0] = 62;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->vel = 100;
    st(2, 0)->note[0] = 60;           /* C: degree 0 */
    st(2, 0)->note[1] = st(2, 0)->note[2] = 0;
    start();
    run(L16);
    CHECK(on_n(0)->a == 60);
    /* its keys too: the lowest held */
    stop();
    nev = 0;
    memset(st(2, 0), 0, sizeof(step_t));
    memset(st(2, 4), 0, sizeof(step_t));
    seq_key(&S, 2, 69, 1, 100);       /* A: -2 */
    run(10);
    start();
    run(L16);
    CHECK(on_n(0)->a == 57);
    seq_key(&S, 2, 69, 0, 0);
    par[AUX_BRAIN][TP_E1] = 0;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[0] = 0;
    printf("ok %s\n", cur);
}

static void t_harmony(void)            /* harmony: the conductor's chord sets the followers' pitches */
{
    cur = "harmony";
    /* the conductor's step holds a C major triad; "harmony" takes each note to the nearest tone */
    reset();
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[0] = 60;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[1] = 64;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[2] = 67;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->vel = 100;
    par[0][TP_BRAIN] = BM_HARMONY;
    note(0, 0, 61, 100);              /* C#: up to C */
    note(0, 1, 62, 100);              /* D: a tie between C and E, down */
    note(0, 2, 66, 100);              /* F#: up to G */
    note(0, 3, 72, 100);              /* C5: already a tone, its register kept */
    start();
    run(4 * L16 + 40);
    CHECK(on_n(0) && on_n(0)->a == 60);
    CHECK(on_n(1) && on_n(1)->a == 60);
    CHECK(on_n(2) && on_n(2)->a == 67);
    CHECK(on_n(3) && on_n(3)->a == 72);
    stop();
    /* "chord deg": the note's place in the scale picks a chord tone (C E G, cycled) */
    reset();
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[0] = 60;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[1] = 64;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[2] = 67;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->vel = 100;
    par[0][TP_BRAIN] = BM_DEGREE;
    note(0, 0, 60, 100);              /* C: the root */
    note(0, 1, 62, 100);              /* D: the third */
    note(0, 2, 64, 100);              /* E: the fifth */
    note(0, 3, 65, 100);              /* F: back to the root */
    note(0, 4, 67, 100);              /* G: the third */
    note(0, 5, 69, 100);              /* A: the fifth */
    note(0, 6, 71, 100);              /* B: the root, an octave up */
    start();
    run(7 * L16 + 40);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 64 && on_n(2)->a == 67 && on_n(3)->a == 60);
    CHECK(on_n(4)->a == 64 && on_n(5)->a == 67 && on_n(6)->a == 72);
    stop();
    /* a lone conductor note is its diatonic triad (G: G B D) */
    reset();
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->note[0] = 67;
    pat_stw(&P, &P.pat[AUX_BRAIN][0], 0)->vel = 100;
    par[0][TP_BRAIN] = BM_HARMONY;
    note(0, 0, 62, 100);              /* D: the triad's fifth an octave down */
    start();
    run(L16 + 40);
    CHECK(on_n(0)->a == 62);
    stop();
    /* the FOLLOW track's step: all of its notes are the chord */
    reset();
    par[AUX_BRAIN][TP_E1] = 3;        /* T3 */
    st(2, 0)->note[0] = 60;           /* C E G, not just the C */
    st(2, 0)->note[1] = 64;
    st(2, 0)->note[2] = 67;
    st(2, 0)->vel = 100;
    par[0][TP_BRAIN] = BM_HARMONY;
    note(0, 0, 61, 100);              /* C#: to C, not to the scale's D */
    start();
    run(L16 + 40);
    CHECK(on_n(0)->a == 60);
    stop();
    /* the FOLLOW track's held keys are the chord too */
    reset();
    par[AUX_BRAIN][TP_E1] = 3;
    par[0][TP_BRAIN] = BM_HARMONY;
    note(0, 0, 61, 100);
    seq_key(&S, 2, 60, 1, 100);
    seq_key(&S, 2, 64, 1, 100);
    seq_key(&S, 2, 67, 1, 100);
    run(10);
    start();
    run(L16 + 40);
    CHECK(on_n(0)->a == 60);
    seq_key(&S, 2, 60, 0, 0);
    seq_key(&S, 2, 64, 0, 0);
    seq_key(&S, 2, 67, 0, 0);
    stop();
    /* no chord at all: mode 3 falls back to diatonic (a degree of 0 leaves the note) */
    reset();
    par[0][TP_BRAIN] = BM_HARMONY;
    start();
    S.brain_chord = 0;                /* (an empty chord: as before harmony) */
    seq_key(&S, 0, 62, 1, 100);       /* D: C E G would take it down to C */
    seq_keys_live(&S, 0, &sink);
    CHECK(on_n(0) && on_n(0)->a == 62);
    seq_key(&S, 0, 62, 0, 0);
    seq_keys_live(&S, 0, &sink);
    stop();
    printf("ok %s\n", cur);
}

static void t_arp(void)
{
    cur = "arp";
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_AP1] = 32;                             /* (gate 25 %) */
    par[0][TP_P1] = 7;                /* 1/16 */
    par[0][TP_P2] = 0;                /* up */
    par[0][TP_P3] = 1;
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 64, 1, 100);
    seq_key(&S, 0, 67, 1, 100);
    run(4 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 4 && on_n(0)->a == 60 && on_n(1)->a == 64 && on_n(2)->a == 67 && on_n(3)->a == 60);
    CHECK(near(on_n(1)->t, L16 + 1, 2) && near(on_n(2)->t, 2 * L16 + 1, 2));
    CHECK(nth(E_OFF, 0, 0) && near(nth(E_OFF, 0, 0)->t, L16 * 32 / 127 + 1, 2));   /* gate 32: a quarter period */
    seq_key(&S, 0, 60, 0, 0);
    seq_key(&S, 0, 64, 0, 0);
    seq_key(&S, 0, 67, 0, 0);
    run(2 * L16);
    CHECK(count(E_ON, 0) == 4 && count(E_OFF, 0) == 4);
    /* down, two octaves, 1/8 */
    nev = 0;
    par[0][TP_P1] = 4;
    par[0][TP_P2] = 1;
    par[0][TP_P3] = 2;
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 64, 1, 100);
    run(8 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 4 && on_n(0)->a == 76 && on_n(1)->a == 72 && on_n(2)->a == 64 && on_n(3)->a == 60);
    CHECK(near(on_n(1)->t - on_n(0)->t, 2 * L16 + 1, 2));
    /* hold: the keys may go */
    par[0][TP_P4] = 1;
    seq_key(&S, 0, 60, 0, 0);
    seq_key(&S, 0, 64, 0, 0);
    run(4 * L16);
    CHECK(count(E_ON, 0) == 6);
    /* up-down 1: the ends once */
    nev = 0;
    par[0][TP_P4] = 0;
    par[0][TP_P2] = 2;
    par[0][TP_P3] = 1;
    par[0][TP_P1] = 7;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 64, 1, 100);
    seq_key(&S, 0, 67, 1, 100);
    run(6 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 64 && on_n(2)->a == 67 && on_n(3)->a == 64 && on_n(4)->a == 60 &&
          on_n(5)->a == 64);
    /* up-down 2: the ends repeated */
    nev = 0;
    par[0][TP_P2] = 3;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 64, 1, 100);
    seq_key(&S, 0, 67, 1, 100);
    run(8 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 64 && on_n(2)->a == 67 && on_n(3)->a == 67 && on_n(4)->a == 64 &&
          on_n(5)->a == 60 && on_n(6)->a == 60 && on_n(7)->a == 64);
    /* 1/64: four notes a sixteenth, the key's velocity */
    nev = 0;
    par[0][TP_P1] = 11;
    par[0][TP_P2] = 0;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 77);
    run(L16 + 10);
    CHECK(count(E_ON, 0) == 5 && near(on_n(1)->t - on_n(0)->t, L16 / 4, 2) && on_n(0)->b == 77);
    /* 1/4T: three notes a quarter */
    nev = 0;
    par[0][TP_P1] = 3;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    run(8 * L16 + 10);
    CHECK(count(E_ON, 0) == 4 && near(on_n(1)->t - on_n(0)->t, 8 * L16 / 3, 3));
    /* 1/8D: a note every three sixteenths */
    nev = 0;
    par[0][TP_P1] = 2;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    run(9 * L16 + 10);
    CHECK(count(E_ON, 0) == 4 && near(on_n(1)->t - on_n(0)->t, 3 * L16, 2) && near(on_n(3)->t - on_n(0)->t, 9 * L16, 6));   /* (L16 rounded down) */
    /* 1/4D, the slowest: a note every six sixteenths */
    nev = 0;
    par[0][TP_P1] = 0;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    run(18 * L16 + 10);
    CHECK(count(E_ON, 0) == 4 && near(on_n(1)->t - on_n(0)->t, 6 * L16, 4) && near(on_n(3)->t - on_n(0)->t, 18 * L16, 12));   /* (L16 rounded down) */
    /* the styles over an up arp of 60 64 67 71: A 1 2 1 3 1 4, B 1 3 2 4 3 1, C 1 1 2 2, D 1 3 2 4, E 2 1 4 3 */
    nev = 0;
    par[0][TP_P1] = 7;
    par[0][TP_AP2] = 1;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 64, 1, 100);
    seq_key(&S, 0, 67, 1, 100);
    seq_key(&S, 0, 71, 1, 100);
    run(6 * L16 + 10);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 64 && on_n(2)->a == 60 && on_n(3)->a == 67 && on_n(4)->a == 60 &&
          on_n(5)->a == 71);
    nev = 0;
    par[0][TP_AP2] = 2;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 64, 1, 100);
    seq_key(&S, 0, 67, 1, 100);
    seq_key(&S, 0, 71, 1, 100);
    run(6 * L16 + 10);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 67 && on_n(2)->a == 64 && on_n(3)->a == 71 && on_n(4)->a == 67 &&
          on_n(5)->a == 60);
    nev = 0;
    par[0][TP_AP2] = 3;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 64, 1, 100);
    run(4 * L16 + 10);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 60 && on_n(2)->a == 64 && on_n(3)->a == 64);
    nev = 0;
    par[0][TP_AP2] = 4;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 64, 1, 100);
    seq_key(&S, 0, 67, 1, 100);
    seq_key(&S, 0, 71, 1, 100);
    run(4 * L16 + 10);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 67 && on_n(2)->a == 64 && on_n(3)->a == 71);
    nev = 0;
    par[0][TP_AP2] = 5;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 64, 1, 100);
    seq_key(&S, 0, 67, 1, 100);
    seq_key(&S, 0, 71, 1, 100);
    run(4 * L16 + 10);
    CHECK(on_n(0)->a == 64 && on_n(1)->a == 60 && on_n(2)->a == 71 && on_n(3)->a == 67);
    /* F (hi pedal): the top note between the others, 71 60 71 64 71 67 (#104) */
    nev = 0;
    par[0][TP_AP2] = 6;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 64, 1, 100);
    seq_key(&S, 0, 67, 1, 100);
    seq_key(&S, 0, 71, 1, 100);
    run(6 * L16 + 10);
    CHECK(on_n(0)->a == 71 && on_n(1)->a == 60 && on_n(2)->a == 71 && on_n(3)->a == 64 && on_n(4)->a == 71 &&
          on_n(5)->a == 67);
    /* converge 60 71 64 67, diverge 67 64 71 60 (#104) */
    par[0][TP_AP2] = 0;
    for (int pt = 6; pt <= 7; pt++) {
        static const uint8_t WANT[2][4] = {{60, 71, 64, 67}, {67, 64, 71, 60}};
        nev = 0;
        par[0][TP_P2] = (uint8_t)pt;
        seq_key_all_off(&S, 0);
        seq_key(&S, 0, 64, 1, 100);
        seq_key(&S, 0, 71, 1, 100);
        seq_key(&S, 0, 60, 1, 100);
        seq_key(&S, 0, 67, 1, 100);
        run(4 * L16 + 10);
        CHECK(on_n(0)->a == WANT[pt - 6][0] && on_n(1)->a == WANT[pt - 6][1] && on_n(2)->a == WANT[pt - 6][2] &&
              on_n(3)->a == WANT[pt - 6][3]);
    }
    par[0][TP_P2] = 0;
    /* page 2: gate 114 = 90 % of the period, glide high = 120 ms, stereo wide = +-60 alternating */
    nev = 0;
    par[0][TP_AP2] = 0;
    par[0][TP_AP1] = 114;
    par[0][TP_AP3] = 2;
    par[0][TP_AP4] = 2;
    seq_key_all_off(&S, 0);
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 64, 1, 100);
    run(2 * L16 + 10);
    CHECK(count(E_ON, 0) == 3 && on_n(0)->c == 120 && off_of(on_n(0)) && near(off_of(on_n(0))->t - on_n(0)->t, L16 * 114 / 127, 3));
    CHECK(count(E_PAN, 0) >= 2 && nth(E_PAN, 0, 0)->a == 60 && nth(E_PAN, 0, 1)->a == -60);
    par[0][TP_AP1] = 32;                             /* (25 %) */
    nev = 0;
    run(2 * L16);
    CHECK(off_of(on_n(0)) && near(off_of(on_n(0))->t - on_n(0)->t, L16 * 32 / 127, 3));
    par[0][TP_AP1] = 0;                              /* (below the shortest: 1/127, never no note) */
    nev = 0;
    run(2 * L16);
    CHECK(off_of(on_n(0)) && near(off_of(on_n(0))->t - on_n(0)->t, L16 * ARP_GATE_LO / 127, 3) &&
          off_of(on_n(0))->t - on_n(0)->t < L16 / 50);   /* (shorter than 2 %) */
    par[0][TP_AP1] = 32;
    par[0][TP_AP3] = par[0][TP_AP4] = 0;
    /* KEYS chords (#50): one key gives the arp the strum's chord on it, in the key (C major: D is D minor); two keys
     * their chords' notes, each once; off again, the key's one note */
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_AP1] = 32;
    par[0][TP_P1] = 7;
    par[0][TP_P3] = 1;
    S.player[0].arp_chords = 1;
    seq_key(&S, 0, 62, 1, 100);
    run(4 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 4 && on_n(0)->a == 62 && on_n(1)->a == 65 && on_n(2)->a == 69 && on_n(3)->a == 62);
    seq_key(&S, 0, 62, 0, 0);
    run(2 * L16);
    nev = 0;
    seq_key(&S, 0, 60, 1, 100);       /* C E G and E G B: C E G B */
    seq_key(&S, 0, 64, 1, 100);
    run(5 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 5 && on_n(0)->a == 60 && on_n(1)->a == 64 && on_n(2)->a == 67 && on_n(3)->a == 71 &&
          on_n(4)->a == 60);
    seq_key_all_off(&S, 0);
    run(2 * L16);
    nev = 0;
    S.player[0].arp_chords = 0;
    seq_key(&S, 0, 62, 1, 100);
    run(2 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->a == 62 && on_n(1)->a == 62);
    seq_key(&S, 0, 62, 0, 0);
    /* while playing, the first note waits for the grid */
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 7;
    par[0][TP_P3] = 1;
    start();
    run(L16 / 2);
    seq_key(&S, 0, 60, 1, 100);
    run(2 * L16);
    CHECK(on_n(0) && near(on_n(0)->t, L16, 2));
    printf("ok %s\n", cur);
}

/* a chord rolled by hand: its first key alone started the arp, so E a moment before C and G played E E G C (as SHRUB
 * found, 2026-12-13). A key within 50 ms of the first note has the first step chosen again: its note replaces the one
 * sounding, the next steps where they were */
static void arp_roll(int playing, uint32_t gap)
{
    static const uint8_t K[3] = {64, 60, 67};
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 4;                /* 1/8 */
    par[0][TP_P3] = 1;
    par[0][TP_AP1] = 100;
    if (playing) {
        start();
        run_to(2 * L16);
    }
    for (int i = 0; i < 3; i++) {
        seq_key(&S, 0, K[i], 1, 100);
        run_blocks(gap);
    }
    run_blocks(7 * L16);
}
static void t_arp_roll(void)
{
    cur = "arp rolled chord";
    for (int playing = 0; playing < 2; playing++) {
        uint32_t t0;
        arp_roll(playing, 441);       /* 10 ms apart: E, then C in its place, E, G, C */
        CHECK(on_n(0)->a == 64 && on_n(1)->a == 60 && on_n(2)->a == 64 && on_n(3)->a == 67 && on_n(4)->a == 60);
        t0 = on_n(0)->t;
        CHECK(near(on_n(1)->t - t0, 441, 256) && near(on_n(2)->t - t0, 2 * L16, 6) && near(on_n(3)->t - t0, 4 * L16, 8));
        CHECK(count(E_OFF, 0) >= 3 && nth(E_OFF, 0, 0)->t == on_n(1)->t);   /* (the E's end, then the C's, in time) */
        CHECK(near(nth(E_OFF, 0, 1)->t - t0, 2 * L16 * 100 / 127, 8));
        arp_roll(playing, 3000);      /* 68 ms apart: played so, the steps go on */
        CHECK(on_n(0)->a == 64 && on_n(1)->a == 64 && near(on_n(1)->t - on_n(0)->t, 2 * L16, 6));
    }
    arp_roll(0, 0);                   /* together: once */
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 64 && on_n(2)->a == 67);
    reset();                          /* as played: the first key is the first step */
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 4;
    par[0][TP_P2] = 4;
    par[0][TP_P3] = 1;
    par[0][TP_AP1] = 100;
    seq_key(&S, 0, 64, 1, 100);
    run_blocks(441);
    seq_key(&S, 0, 60, 1, 100);
    run_blocks(3 * L16);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->a == 64 && on_n(1)->a == 60);
    printf("ok %s\n", cur);
}

/* playing, the arp's notes fall on the beat's grid whatever is done to it: a key pressed anywhere, early or late, the
 * rate changed (at any moment, again and again), PLAY with an arp latched, MIDI clock. Each note from the second on is
 * on a line of its rate, counted from the start (a user's, 2026-12-12: a change of rate left it off the beat for good) */
static int on_grid(const ev_t *e, int num, int den)      /* e on a line of num / den sixteenths (the sequencer's sixteenths
                                                          * are rounded down: 5 samples late or early a bar, and 4) */
{
    const double P = 5512.5 * num / den, k = (double)e->t / P;
    const double off = (k - (double)(long)(k + 0.5)) * P;
    const double tol = 4.0 + (double)e->t / 17000.0;
    return off > -tol && off < tol;
}
static int all_on_grid(int from, int num, int den)
{
    int n = 0;
    for (int i = from; on_n(i); i++, n++)
        if (!on_grid(on_n(i), num, den)) {
            printf("  note %d at %.3f sixteenths, not on %d/%d\n", i, on_n(i)->t / 5512.5, num, den);
            return 0;
        }
    return n;
}
static void arp_held(int sp)
{
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_AP1] = 32;
    par[0][TP_P1] = (uint8_t)sp;
    par[0][TP_P3] = 1;
}
static void t_arp_grid(void)
{
    static const uint8_t NUM[NARPSPD] = {6, 4, 3, 8, 2, 3, 4, 1, 2, 1, 1, 1}, DEN[NARPSPD] = {1, 1, 1, 3, 1, 2, 3, 1, 3, 2, 3, 4};
    cur = "arp grid";
    for (int sp = 0; sp < NARPSPD; sp++)                 /* a key pressed anywhere in a bar: every note on the grid, but */
        for (uint32_t at = 700; at < 16u * L16; at += 7001u) {   /* the first when it came just before its line */
            arp_held(sp);
            start();
            run(at);
            seq_key(&S, 0, 60, 1, 100);
            run(40 * L16);
            CHECK(all_on_grid(1, NUM[sp], DEN[sp]) >= 5);
        }
    for (int a = 0; a < NARPSPD; a++)                    /* the rate changed from each to each, at any moment */
        for (int b = 0; b < NARPSPD; b++)
            for (uint32_t at = 5u * L16 + 100u; at < 12u * L16; at += 9341u) {
                int n;
                arp_held(a);
                start();
                run(L16 / 2);
                seq_key(&S, 0, 60, 1, 100);
                run_to(at);
                par[0][TP_P1] = (uint8_t)b;
                n = count(E_ON, 0);
                run(30 * L16);
                CHECK(all_on_grid(n + 1, NUM[b], DEN[b]) >= 3);
                for (int i = n > 0 ? n - 1 : 0; on_n(i + 1); i++)    /* never two at once */
                    CHECK(on_n(i + 1)->t - on_n(i)->t > 100u);
                CHECK(on_n(n)->t - at <= (uint32_t)(5513 * NUM[b] / DEN[b]) + 200u);   /* (the new rate at once: not after
                                                                                          * the old one's long note) */
            }
    /* a knob swept through the rates and back to 1/16 */
    arp_held(7);
    start();
    seq_key(&S, 0, 60, 1, 100);
    for (int i = 0; i < 40; i++) {
        par[0][TP_P1] = (uint8_t)(i % NARPSPD);
        run(1237);
    }
    par[0][TP_P1] = 4;
    { int n = count(E_ON, 0); run(32 * L16); CHECK(all_on_grid(n + 1, 2, 1) >= 10); }
    /* latched while stopped, then PLAY: on the beat from the downbeat */
    arp_held(4);
    par[0][TP_P4] = 1;
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 60, 0, 0);
    run(3 * L16 + 999);
    nev = 0;
    start();
    run(16 * L16);
    CHECK(all_on_grid(0, 2, 1) >= 7);
    /* MIDI clock in (120 BPM, in blocks of 256): 1/16, then 1/8 after an odd sixteenth: each note with a step of the
     * pattern, an even one, within two blocks of it */
    {
        double at = 0;
        int n0;
        arp_held(7);
        S.clock = SEQ_CLK_RECEIVE;
        for (int b = 0; b < 12 * 44100 / 256; b++) {
            if (b == 200)                             /* (PLAY with the clock running) */
                seq_start(&S, 1);
            now += 256;
            for (; at <= now; at += 44100.0 * 60.0 / (120.0 * 24.0))
                seq_ext_clock(&S);
            seq_advance(&S, 256, &sink);
            if (b == 400)
                seq_key(&S, 0, 60, 1, 100);
            if (b == 1023) {                          /* (2 s of notes later, anywhere) */
                par[0][TP_P1] = 4;
                n0 = count(E_ON, 0);
            }
        }
        CHECK(S.ext == 1 && count(E_ON, 0) - n0 >= 20);
        for (int i = n0 + 1; on_n(i); i++) {
            uint32_t d = 1u << 30;
            for (int k = 0; nth(E_STEP, 0, k); k++)
                if (!(nth(E_STEP, 0, k)->a & 1)) {
                    const uint32_t e = nth(E_STEP, 0, k)->t, x = on_n(i)->t;
                    d = (x > e ? x - e : e - x) < d ? (x > e ? x - e : e - x) : d;
                }
            CHECK(d <= 512u);
        }
    }
    printf("ok %s\n", cur);
}


static void t_maestro(void)
{
    static const uint8_t chord[3] = {60, 64, 67};
    cur = "maestro";
    reset();
    par[0][TP_PLAYER] = PL_STRUM;
    seq_key(&S, 0, 62, 1, 90);            /* a fresh strum: its triad (C E G) on the key, in the scale: D minor */
    run(10);
    CHECK(count(E_ON, 0) == 3 && on_n(1)->a == 65 && on_n(2)->a == 69);
    seq_key(&S, 0, 62, 0, 0);
    run(10);
    nev = 0;
    /* keys held together: the chord (as held: the first key's strum stops), then one key plays it from there */
    seq_key(&S, 0, 57, 1, 90);
    seq_key(&S, 0, 60, 1, 90);
    seq_key(&S, 0, 64, 1, 90);
    run(10);
    CHECK(S.player[0].nchord == 3 && S.player[0].chord[0] == 57 && S.player[0].chord[2] == 64);
    seq_key(&S, 0, 57, 0, 0);
    seq_key(&S, 0, 60, 0, 0);
    seq_key(&S, 0, 64, 0, 0);
    run(10);
    nev = 0;
    seq_key(&S, 0, 62, 1, 90);            /* a minor triad from D */
    run(10);
    CHECK(count(E_ON, 0) == 3 && on_n(0)->a == 62 && on_n(1)->a == 65 && on_n(2)->a == 69);
    seq_key(&S, 0, 62, 0, 0);
    run(10);
    nev = 0;
    seq_maestro_record(&S, 0, chord, 3);
    seq_key(&S, 0, 62, 1, 90);
    run(10);
    CHECK(count(E_ON, 0) == 3 && on_n(0)->a == 62 && on_n(1)->a == 65 && on_n(2)->a == 69 && on_n(0)->b == 90);
    seq_key(&S, 0, 62, 0, 0);
    run(10);
    CHECK(count(E_OFF, 0) == 3);
    {                                             /* the harmonic field of C major from C E G: F major, B diminished;
                                                   * a key outside the scale, the chord in parallel (C#: C# F G#) */
        static const struct { int key, n1, n2; } HF[3] = {{65, 69, 72}, {71, 74, 77}, {61, 65, 68}};
        for (int k = 0; k < 3; k++) {
            nev = 0;
            seq_key(&S, 0, HF[k].key, 1, 90);
            run(10);
            CHECK(count(E_ON, 0) == 3 && on_n(0)->a == HF[k].key && on_n(1)->a == HF[k].n1 && on_n(2)->a == HF[k].n2);
            seq_key(&S, 0, HF[k].key, 0, 0);
            run(10);
        }
        nev = 0;                                  /* a learned C7 (C E G Bb): G gives G7 (G B D F), the Bb's flat kept */
        {
            static const uint8_t C7[4] = {60, 64, 67, 70};
            seq_maestro_record(&S, 0, C7, 4);
        }
        seq_key(&S, 0, 67, 1, 90);
        run(10);
        CHECK(count(E_ON, 0) == 4 && on_n(1)->a == 71 && on_n(2)->a == 74 && on_n(3)->a == 77);
        seq_key(&S, 0, 67, 0, 0);
        run(10);
        seq_maestro_record(&S, 0, chord, 3);
    }
    /* roll 63: a note per sequencer step of the track (a sixteenth at scale 1), 21 = a third of that */
    nev = 0;
    par[0][TP_P1] = 63;
    seq_key(&S, 0, 60, 1, 90);
    run(3 * L16);
    CHECK(count(E_ON, 0) == 3 && near(on_n(1)->t - on_n(0)->t, L16, 2) && near(on_n(2)->t - on_n(1)->t, L16, 2));
    seq_key(&S, 0, 60, 0, 0);
    nev = 0;
    par[0][TP_P1] = 21;
    P.pat[0][0].scale = TS_2;
    seq_key(&S, 0, 60, 1, 90);
    run(3 * L16);
    CHECK(count(E_ON, 0) == 3 && near(on_n(1)->t - on_n(0)->t, 2 * L16 / 3, 3));
    P.pat[0][0].scale = TS_1;
    seq_key(&S, 0, 60, 0, 0);
    /* down, and up-down alternating per strum */
    nev = 0;
    par[0][TP_P2] = 1;
    seq_key(&S, 0, 60, 1, 90);
    run(3 * L16);
    CHECK(on_n(0)->a == 67 && on_n(1)->a == 64 && on_n(2)->a == 60);
    seq_key(&S, 0, 60, 0, 0);
    nev = 0;
    par[0][TP_P2] = 2;
    seq_key(&S, 0, 60, 1, 90);
    run(3 * L16);
    seq_key(&S, 0, 60, 0, 0);
    seq_key(&S, 0, 60, 1, 90);
    run(3 * L16);
    CHECK(on_n(0)->a == 60 && on_n(2)->a == 67 && on_n(3)->a == 67 && on_n(5)->a == 60);
    seq_key(&S, 0, 60, 0, 0);
    /* eight notes in the buffer */
    nev = 0;
    par[0][TP_P1] = 0;
    par[0][TP_P2] = 0;
    {
        static const uint8_t eight[8] = {48, 52, 55, 59, 60, 64, 67, 71};
        seq_maestro_record(&S, 0, eight, 8);
    }
    seq_key(&S, 0, 48, 1, 90);
    run(10);
    CHECK(count(E_ON, 0) == 8 && on_n(7)->a == 71);
    seq_key(&S, 0, 48, 0, 0);
    run(10);
    seq_maestro_record(&S, 0, chord, 3);
    nev = 0;
    par[0][TP_P1] = 63;
    seq_key(&S, 0, 60, 1, 90);
    run(3 * L16);
    /* hold: the chord stays after the key */
    par[0][TP_P4] = 1;
    seq_key(&S, 0, 60, 0, 0);
    run(10);
    CHECK(count(E_OFF, 0) == 0);
    seq_key(&S, 0, 65, 1, 90);
    run(10);
    CHECK(count(E_OFF, 0) == 3);
    printf("ok %s\n", cur);
}

static void t_strum_shapes(void)      /* every saved TP_P3 shape still plays the same pitches from C and D */
{
    static const uint8_t CFIX[13][5] = {
        {60, 64, 67}, {60, 63, 67}, {60, 67}, {60, 64, 67, 69}, {60, 63, 67, 69}, {60, 64, 67, 70},
        {60, 64, 67, 71}, {60, 63, 67, 70}, {60, 63, 66}, {60, 64, 68}, {60, 64, 67, 70, 74},
        {60, 63, 67, 70, 74}, {60, 64, 67, 74}};
    static const int CN[13] = {3, 3, 2, 4, 4, 4, 4, 4, 3, 3, 5, 5, 4};
    static const uint8_t CSCALE[5][5] = {{60, 64, 67}, {60, 64, 67, 71}, {60, 64, 67, 71, 74}, {60, 62, 67}, {60, 65, 67}};
    static const int CSN[5] = {3, 4, 5, 3, 3};
    int sh, i;
    cur = "strum_shapes";
    CHECK(CH_HELD == 0 && CH_FIXED == 6 && CH_COND == 19 && NCHORD == 20);
    reset();
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 0;
    S.brain_key = 0;
    S.brain_scale = BS_MAJOR;
    for (sh = CH_TRIAD; sh < CH_FIXED; sh++) {
        nev = 0;
        par[0][TP_P3] = (uint8_t)sh;
        seq_key(&S, 0, 60, 1, 90);
        run(10);
        CHECK(count(E_ON, 0) == CSN[sh - CH_TRIAD]);
        for (i = 0; i < CSN[sh - CH_TRIAD]; i++)
            CHECK(on_n(i)->a == CSCALE[sh - CH_TRIAD][i]);
        seq_key(&S, 0, 60, 0, 0);
        run(10);
    }
    for (sh = 0; sh < 13; sh++) {
        nev = 0;
        par[0][TP_P3] = (uint8_t)(CH_FIXED + sh);
        seq_key(&S, 0, 60, 1, 90);
        run(10);
        CHECK(count(E_ON, 0) == CN[sh]);
        for (i = 0; i < CN[sh]; i++)
            CHECK(on_n(i)->a == CFIX[sh][i]);
        seq_key(&S, 0, 60, 0, 0);
        run(10);
        nev = 0;                                  /* the same shape a fifth up: every pitch +7, clamped */
        seq_key(&S, 0, 67, 1, 90);
        run(10);
        CHECK(count(E_ON, 0) == CN[sh]);
        for (i = 0; i < CN[sh]; i++)
            CHECK(on_n(i)->a == CFIX[sh][i] + 7);
        seq_key(&S, 0, 67, 0, 0);
        run(10);
    }
    /* cond with no chord yet: the scale triad; a held Cdim7 still plays those four notes */
    nev = 0;
    par[0][TP_P3] = CH_COND;
    seq_key(&S, 0, 60, 1, 90);
    run(10);
    CHECK(count(E_ON, 0) == 3 && on_n(0)->a == 60 && on_n(1)->a == 64 && on_n(2)->a == 67);
    seq_key(&S, 0, 60, 0, 0);
    run(10);
    par[0][TP_P3] = CH_HELD;
    {
        static const uint8_t DIM7[4] = {60, 63, 66, 69};
        seq_maestro_record(&S, 0, DIM7, 4);
    }
    nev = 0;
    seq_key(&S, 0, 60, 1, 90);
    run(10);
    CHECK(count(E_ON, 0) == 4 && on_n(0)->a == 60 && on_n(1)->a == 63 && on_n(2)->a == 66 && on_n(3)->a == 69);
    seq_key(&S, 0, 60, 0, 0);
    run(10);
    printf("ok %s\n", cur);
}

static void t_player_switch(void)     /* the player changed while its notes sound: they go */
{
    cur = "player_switch";
    reset();
    par[0][TP_PLAYER] = PL_STRUM;
    seq_key(&S, 0, 60, 1, 90);
    run(10);
    CHECK(count(E_ON, 0) == 3 && count(E_OFF, 0) == 0);
    par[0][TP_PLAYER] = PL_OFF;
    run(10);
    CHECK(count(E_OFF, 0) == 3);
    seq_key(&S, 0, 60, 0, 0);
    run(10);
    /* direct keys, then an arp: the key's note goes */
    nev = 0;
    seq_key(&S, 0, 62, 1, 90);
    run(10);
    CHECK(count(E_ON, 0) == 1);
    par[0][TP_PLAYER] = PL_ARP;
    run(10);
    CHECK(count(E_OFF, 0) == 1);
    seq_key(&S, 0, 62, 0, 0);
    run(10);
    /* a latched arp, latch turned off with no key down: it stops */
    nev = 0;
    par[0][TP_P1] = 7;
    par[0][TP_P4] = 1;
    seq_key(&S, 0, 64, 1, 90);
    seq_key(&S, 0, 64, 0, 0);
    run(3 * L16);
    CHECK(count(E_ON, 0) >= 2);
    par[0][TP_P4] = 0;
    run(10);
    nev = 0;
    run(3 * L16);
    CHECK(count(E_ON, 0) == 0);
    printf("ok %s\n", cur);
}

static void t_step_players(void)      /* the arp and the strum play the steps' notes too */
{
    ev_t *a, *b, *c;
    int i;
    cur = "step_players";
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 7;                /* 1/16 */
    par[0][TP_P3] = 1;
    st(0, 0)->note[0] = 60;
    st(0, 0)->note[1] = 64;
    st(0, 0)->note[2] = 67;
    st(0, 0)->vel = 100;
    st(0, 0)->len = 16;               /* four steps */
    start();
    run(L16 + 10);                    /* a note has just fired (its off pending) and the chord runs on */
    /* a step-fed arp's table holds exactly its arp note's off and its step's notes' end -- each replaced in place
     * (arp_off fires the one before a new note, TAG_STEPARP's dedup moves the other) -- so a full table can never fire
     * either of them early to make room (stage 6's OFF_STEPARP, the gate's eviction question) */
    {
        uint32_t m, narp = 0, nend = 0;
        for (m = S.t[0].off_mask; m; m &= m - 1u) {
            const seq_off_t *e = &S.t[0].off[__builtin_ctz(m)];
            if (e->kind == OFF_ARP) {
                narp++;
                CHECK((e->tag & 0xFFu) == on_n(1)->a);   /* (TAG_ARP | note: seq.c's tag, its low byte the note) */
            } else if (e->kind == OFF_STEPARP)
                nend++;                                  /* (one at a time: its fixed tag moves it, seq.c's dedup) */
            else
                CHECK(0);
        }
        CHECK(narp == 1 && nend == 1);
    }
    run(7 * L16 - 10);                /* the rest of the eight sixteenths */
    CHECK(count(E_ON, 0) == 4 && on_n(0)->a == 60 && on_n(1)->a == 64 && on_n(2)->a == 67 && on_n(3)->a == 60);
    CHECK(near(on_n(0)->t, 0, 2) && near(on_n(3)->t, 3 * L16 + 2, 4));
    CHECK(count(E_OFF, 0) == 4);
    stop();
    /* a key held joins the step's notes */
    nev = 0;
    start();
    seq_key(&S, 0, 72, 1, 100);
    run(4 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 4 && on_n(3)->a == 72);
    seq_key(&S, 0, 72, 0, 0);
    stop();
    /* strum: a step's chord rolled, all ending together; one note: the strum's chord from it */
    reset();
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 21;               /* a third of a step between the notes */
    st(0, 0)->note[0] = 67;
    st(0, 0)->note[1] = 60;
    st(0, 0)->note[2] = 64;
    st(0, 0)->vel = 100;
    st(0, 0)->len = 8;                /* two steps */
    st(0, 4)->note[0] = 62;
    st(0, 4)->vel = 100;
    start();
    run(3 * L16);
    CHECK(count(E_ON, 0) == 3);
    a = on_n(0), b = on_n(1), c = on_n(2);
    CHECK(a->a == 60 && b->a == 64 && c->a == 67);
    CHECK(near(b->t - a->t, L16 / 3u, 4) && near(c->t - b->t, L16 / 3u, 4));
    CHECK(off_of(a) && off_of(c) && near(off_of(a)->t, 2 * L16 + 2, 6) && near(off_of(c)->t, 2 * L16 + 2, 6));
    nev = 0;
    run(3 * L16);                                 /* (step 5's D: the chord on it, in the scale: D minor) */
    CHECK(count(E_ON, 0) == 3 && on_n(0)->a == 62 && on_n(1)->a == 65 && on_n(2)->a == 69);
    /* a chord ending exactly at the next step, which has notes of its own: that step's notes replace its end, so the
     * arp runs on through the boundary with its cycle unbroken -- 60, 64, 67, 60 -- where a chord's end fired before
     * the step would stop the arp and it would restart from 60 at every step (stage 6b's offs-before-step trap) */
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 7;                /* 1/16 */
    par[0][TP_P3] = 1;
    for (i = 0; i < 4; i++) {
        st(0, i)->note[0] = 60;
        st(0, i)->note[1] = 64;
        st(0, i)->note[2] = 67;
        st(0, i)->vel = 100;
        st(0, i)->len = 4;            /* one step: the chord ends at the next step */
    }
    start();
    run(4 * L16);
    CHECK(count(E_ON, 0) == 4 && on_n(0)->a == 60 && on_n(1)->a == 64 && on_n(2)->a == 67 && on_n(3)->a == 60);
    printf("ok %s\n", cur);
}

static void t_random_player(void)     /* the random player: the grid's active slots, the pool, the phrase knobs */
{
    cur = "random-player";
    reset();
    par[0][TP_PLAYER] = PL_RAND;
    par[0][TP_P1] = 127;                          /* every step sounds */
    par[0][TP_P2] = par[0][TP_P3] = 0;            /* the phrase locked */
    par[0][TP_P4] = 0;              /* the step's own octave */
    par[0][TP_AP2] = 8;
    tp_len_set(&P.pat[0][0], 8);
    lane_pool_set(P.lane, 0, 0, 1u << 0);         /* C only */
    start();
    run(7 * L16 + 100);
    CHECK(count(E_ON, 0) == 8);                   /* no slot set: every step of the grid plays */
    for (int i = 0; i < count(E_ON, 0); i++)
        CHECK(on_n(i)->a == 60);
    stop();
    /* active slots: only the steps set play (a step's note only marks it on) */
    reset();
    par[0][TP_PLAYER] = PL_RAND;
    par[0][TP_P4] = 0;
    par[0][TP_P1] = 127;
    par[0][TP_AP2] = 8;
    tp_len_set(&P.pat[0][0], 8);
    lane_pool_set(P.lane, 0, 0, 1u << 0);
    st(0, 1)->note[0] = 60;
    st(0, 1)->vel = 100;
    st(0, 4)->note[0] = 60;
    st(0, 4)->vel = 100;
    start();
    run(7 * L16 + 100);
    CHECK(count(E_ON, 0) == 2);
    stop();
    /* the phrase is the same in the next cycle: pitch and rhythm locked */
    reset();
    par[0][TP_PLAYER] = PL_RAND;
    par[0][TP_P4] = 0;
    par[0][TP_P1] = 127;
    par[0][TP_AP2] = 8;
    tp_len_set(&P.pat[0][0], 8);
    lane_pool_set(P.lane, 0, 0, 0x0FFFu);
    start();
    run(15 * L16 + 100);
    CHECK(count(E_ON, 0) == 16);
    for (int i = 0; i < 8; i++) {
        CHECK(on_n(i)->a == on_n(i + 8)->a);
        CHECK(on_n(i)->b == on_n(i + 8)->b);
    }
    stop();
    /* pitch 100 %: the next cycle's pitches move on */
    reset();
    par[0][TP_PLAYER] = PL_RAND;
    par[0][TP_P4] = 0;
    par[0][TP_P1] = 127;
    par[0][TP_P2] = 127;
    par[0][TP_AP2] = 8;
    tp_len_set(&P.pat[0][0], 8);
    lane_pool_set(P.lane, 0, 0, 0x0FFFu);
    start();
    run(15 * L16 + 100);
    {
        int moved = 0;
        CHECK(count(E_ON, 0) == 16);
        for (int i = 0; i < 8; i++)
            moved |= on_n(i)->a != on_n(i + 8)->a;
        CHECK(moved);
    }
    stop();
    /* note % 0: silence; octave range +1: two registers only */
    reset();
    par[0][TP_PLAYER] = PL_RAND;
    par[0][TP_P4] = 0;
    par[0][TP_P1] = 0;
    start();
    run(7 * L16 + 100);
    CHECK(count(E_ON, 0) == 0);
    stop();
    reset();
    par[0][TP_PLAYER] = PL_RAND;
    par[0][TP_P1] = 127;
    par[0][TP_P4] = 0;                            /* 0/+1: two registers */
    par[0][TP_RUP] = 1;
    lane_pool_set(P.lane, 0, 0, 1u << 0);
    start();
    run(15 * L16 + 100);
    CHECK(count(E_ON, 0) == 16);
    for (int i = 0; i < count(E_ON, 0); i++)
        CHECK(on_n(i)->a == 60 || on_n(i)->a == 72);
    stop();
    /* octave range, by the two knobs (down, up): 0/0 keeps the step's own; -1/+1 is three registers, both outer ones
     * heard; -1/0 only below; 0/+3 up to three above */
    for (int r = 0; r < 4; r++) {
        static const uint8_t DN[4] = {0, 1, 1, 0}, UP[4] = {0, 1, 0, 3};
        static const int LO[4] = {60, 48, 48, 60}, HI[4] = {60, 72, 60, 96};
        int seen_lo = 0, seen_hi = 0;
        reset();
        par[0][TP_PLAYER] = PL_RAND;
        par[0][TP_P1] = 127;
        par[0][TP_P4] = DN[r];
        par[0][TP_RUP] = UP[r];
        par[0][TP_AP2] = 16;                      /* a 16-step phrase: each step draws its own octave */
        lane_pool_set(P.lane, 0, 0, 1u << 0);
        start();
        run(15 * L16 + 100);
        CHECK(count(E_ON, 0) == 16);
        for (int i = 0; i < count(E_ON, 0); i++) {
            CHECK(on_n(i)->a >= LO[r] && on_n(i)->a <= HI[r] && on_n(i)->a % 12 == 0);
            seen_lo |= on_n(i)->a == LO[r];
            seen_hi |= on_n(i)->a == HI[r];
        }
        CHECK(seen_lo || r == 3);                 /* (0/+3: four registers, 16 draws: not every one need sound) */
        CHECK(seen_hi || r == 3);
        stop();
    }
    /* velocity and gate: scaled when their knobs ask, within their bands */
    reset();
    par[0][TP_PLAYER] = PL_RAND;
    par[0][TP_P4] = 0;
    par[0][TP_P1] = 127;
    par[0][TP_AP2] = 16;
    par[0][TP_AP3] = 127;
    par[0][TP_AP4] = 127;
    lane_pool_set(P.lane, 0, 0, 1u << 0);
    start();
    run(15 * L16 + 100);
    {
        int varied = 0;
        CHECK(count(E_ON, 0) == 16);
        for (int i = 0; i < count(E_ON, 0); i++) {
            CHECK(on_n(i)->b >= 50 && on_n(i)->b <= 127);
            varied |= on_n(i)->b != 100;
        }
        CHECK(varied);
    }
    stop();
    /* a pulse over a random step repeats that note (it does not draw another) */
    reset();
    par[0][TP_PLAYER] = PL_RAND;
    par[0][TP_P4] = 0;
    par[0][TP_P1] = 127;
    lane_pool_set(P.lane, 0, 0, 0x0FFFu);
    st(0, 0)->comp = SC_PULSE;
    st(0, 0)->cval = 0;                           /* one repeat */
    start();
    run(L16 + 100);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->a == on_n(1)->a);
    stop();
    /* the conductor still moves the generated pitches */
    reset();
    par[0][TP_PLAYER] = PL_RAND;
    par[0][TP_P4] = 0;
    par[0][TP_P1] = 127;
    par[0][TP_BRAIN] = BM_DIATONIC;
    S.brain_key = 0;
    S.brain_scale = BS_MAJOR;
    S.brain_deg = 1;
    lane_pool_set(P.lane, 0, 0, 1u << 0);
    start();
    run(L16 / 2);
    CHECK(count(E_ON, 0) == 1 && on_n(0)->a == 62);   /* C, one scale degree along: D */
    stop();
    /* a step's own tonality option applies to its generated note, as to a written one: "ignore the progression"
     * (0) sits it out of the conductor, "transpose only" (1) moves it chromatically */
    for (int tv = 0; tv < 2; tv++) {
        reset();
        par[0][TP_PLAYER] = PL_RAND;
        par[0][TP_P4] = 0;
        par[0][TP_P1] = 127;
        par[0][TP_BRAIN] = BM_DIATONIC;
        S.brain_key = 0;
        S.brain_scale = BS_MAJOR;
        S.brain_deg = 1;
        lane_pool_set(P.lane, 0, 0, 1u << 0);
        note(0, 0, 60, 100);
        st(0, 0)->comp = SC_TONALITY;
        st(0, 0)->cval = (uint8_t)tv;
        start();
        run(L16 / 2);
        CHECK(count(E_ON, 0) == 1 && on_n(0)->a == (tv ? 62 : 60));   /* (C: ignored; +1 degree as 2 semitones) */
        stop();
    }
    printf("ok %s\n", cur);
}

static void t_hold_player(void)
{
    cur = "hold-player";
    reset();
    par[0][TP_PLAYER] = PL_HOLD;
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 60, 0, 0);
    run(10);
    CHECK(count(E_ON, 0) == 1 && count(E_OFF, 0) == 0);
    seq_key(&S, 0, 62, 1, 100);
    run(10);
    CHECK(count(E_ON, 0) == 2 && count(E_OFF, 0) == 1 && nth(E_OFF, 0, 0)->tag == on_n(0)->tag);
    stop();                           /* the transport stops: everything held goes */
    CHECK(count(E_OFF, 0) == 2);
    printf("ok %s\n", cur);
}

/* ------------------------------------------------------------ punch-in --- */
static void t_punch_keys(void)
{
    int k;
    cur = "punch-keys";
    CHECK(punch_of_key(0) == PX_MUTE && punch_of_key(1) == PX_WARBLE && punch_of_key(2) == PX_STUTTER &&
          punch_of_key(4) == PX_REPEAT && punch_of_key(6) == PX_ECHO && punch_of_key(7) == PX_BUILD &&
          punch_of_key(9) == PX_FLOOR && punch_of_key(11) == PX_JUMBLE);
    CHECK(punch_of_key(3) == PX_PAN && punch_of_key(5) == PX_OCTAVE && punch_of_key(8) == PX_CHOP &&
          punch_of_key(10) == PX_RING);
    CHECK(punch_of_key(12) == PX_MEL + PX_MUTE && punch_of_key(23) == PX_MEL + PX_JUMBLE);
    CHECK(punch_of_key(24) == -1 && punch_of_key(26) == -1 && punch_of_key(-1) == -1);
    for (k = 0; k < 24; k++)
        CHECK(punch_key_of(punch_of_key(k)) == k);
    CHECK(punch_key_of(12) == -1 && punch_key_of(15) == -1 && PX_VALID(27) && !PX_VALID(28) && !PX_VALID(12));
    CHECK(strcmp(PUNCH_NAME[PX_MUTE], "mute") == 0 && strcmp(PUNCH_NAME[PX_RING], "ring") == 0);
    reset();
    par[1][TP_ENGINE] = EG_DRUMLINE;
    CHECK(punch_group_of(&S, 0) == 1 && punch_group_of(&S, 1) == 0);
    printf("ok %s\n", cur);
}

static void t_duck(void)
{
    int i;
    cur = "duck";
    reset();
    par[1][TP_ENGINE] = EG_DRUMLINE;
    for (i = 0; i < 16; i++) {
        note(0, i, 60, 100);
        note(1, i, 1, 100);
        note(2, i, 60, 100);
    }
    start();
    run(10);
    seq_punch_key(&S, PX_MEL + PX_MUTE, 1, -1);     /* the melodic group: the drums go on */
    run(2 * L16);
    CHECK(count(E_ON, 0) == 1 && count(E_DRUM, 1) == 3);
    CHECK(count(E_PUNCH, -1) == 1 && nth(E_PUNCH, -1, 0)->a == 0 && nth(E_PUNCH, -1, 0)->b == (1 << PX_MUTE));
    CHECK(seq_punch_mask(&S, 0) == (1u << PX_MUTE) && seq_punch_mask(&S, 1) == 0);
    seq_punch_key(&S, PX_MEL + PX_MUTE, 0, -1);
    seq_punch_key(&S, PX_MUTE, 1, -1);              /* the percussive group */
    nev = 0;
    run(2 * L16);
    CHECK(count(E_ON, 0) == 2 && count(E_DRUM, 1) == 0 && nth(E_PUNCH, -1, 0)->a == 1 && nth(E_PUNCH, -1, 0)->b == 0);
    seq_punch_key(&S, PX_MUTE, 0, -1);
    /* aimed at one track: the lower octave's bit on a synth track reaches that track only */
    seq_punch_key(&S, PX_MUTE, 1, 0);
    nev = 0;
    run(2 * L16);
    CHECK(count(E_ON, 0) == 0 && count(E_ON, 2) == 2 && count(E_DRUM, 1) == 2);
    CHECK(seq_punch_mask(&S, 0) == (1u << PX_MUTE) && seq_punch_mask(&S, 2) == 0);
    seq_punch_key(&S, PX_MUTE, 0, 0);
    nev = 0;
    run(2 * L16);
    CHECK(count(E_ON, 0) == 2);
    /* the keys play through it: a held key on a ducked track is silent, the hold player too */
    seq_punch_key(&S, PX_MEL + PX_MUTE, 1, -1);
    run(10);
    stop();
    printf("ok %s\n", cur);
}

static void t_loops(void)
{
    int i;
    cur = "loops";
    reset();
    for (i = 0; i < 16; i++)
        note(0, i, 60 + i, 100);
    start();
    run(5 * L16 + 10);                /* on step 6 (index 5): loop 1 repeats steps 6 and 7 */
    seq_punch_key(&S, PX_MEL + PX_STUTTER, 1, -1);
    run(6 * L16);
    CHECK(on_n(6)->a == 66 && on_n(7)->a == 65 && on_n(8)->a == 66 && on_n(9)->a == 65 && on_n(10)->a == 66);
    CHECK(near(on_n(7)->t, 7 * L16 + 3, 2));
    seq_punch_key(&S, PX_MEL + PX_STUTTER, 0, -1);
    run(2 * L16);
    CHECK(on_n(12)->a == 72 && on_n(13)->a == 73);   /* released after the loop's step at 12: on at the grid's steps 13, 14 */
    /* loop 2: a beat */
    reset();
    for (i = 0; i < 16; i++)
        note(0, i, 60 + i, 100);
    start();
    run(5 * L16 + 10);
    seq_punch_key(&S, PX_MEL + PX_REPEAT, 1, -1);
    run(8 * L16);
    CHECK(on_n(6)->a == 66 && on_n(7)->a == 67 && on_n(8)->a == 68 && on_n(9)->a == 65 && on_n(10)->a == 66 &&
          on_n(13)->a == 65);
    seq_punch_key(&S, PX_MEL + PX_REPEAT, 0, -1);
    /* a drum track loops the same way, with the span in its own steps (scale 1/2: four steps) */
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    P.pat[0][0].scale = TS_HALF;
    for (i = 0; i < 16; i++)
        note(0, i, 1 + i % 11, 100);
    start();
    run(4 * L16 + 10);                /* step 9 (index 8) */
    seq_punch_key(&S, PX_STUTTER, 1, -1);
    run(4 * L16);
    CHECK(nth(E_DRUM, 0, 9)->a == 9 && nth(E_DRUM, 0, 12)->a == 8 && nth(E_DRUM, 0, 16)->a == 8);
    printf("ok %s\n", cur);
}

static int last_step(int trk)
{
    int i;
    for (i = nev - 1; i >= 0; i--)
        if (ev[i].kind == E_STEP && ev[i].trk == trk)
            return ev[i].a;
    return -1;
}
/* a loop throw let go: the track goes on at the step it would be at had it never looped (a track beside it, with the
 * same pattern, shows where), and its passes count on from there (conditions, weaves) */
static void t_loop_release(void)
{
    static const int fxs[3] = {PX_STUTTER, PX_REPEAT, PX_ECHO};
    static const struct { int len, scale; } cfg[4] = {{16, TS_1}, {12, TS_1}, {16, TS_2}, {20, TS_HALF}};
    int c, f, h, r, i;
    cur = "loop release";
    for (c = 0; c < 4; c++)
        for (f = 0; f < 3; f++)
            for (h = 0; h < 5; h++) {
                uint32_t punch_at = (uint32_t)(3 * c + 5) * L16 + 10u, hold = (uint32_t)(5 + 2 * h) * L16 / 2u + 40u * (uint32_t)h;
                reset();
                for (i = 0; i < 2; i++) {
                    tp_len_set(&P.pat[i][0], (uint8_t)cfg[c].len);
                    P.pat[i][0].scale = (uint8_t)cfg[c].scale;
                }
                start();
                run_to(punch_at);
                seq_punch_key(&S, PX_MEL + fxs[f], 1, 0);
                run(hold);
                seq_punch_key(&S, PX_MEL + fxs[f], 0, 0);
                run(2u * L16 + 100u);          /* (it steps on its own grid from the next step: from there it agrees) */
                for (r = 0; r < 12; r++) {
                    run(L16 / 3u + 7u);
                    if (last_step(0) != last_step(1) || S.t[0].pass != S.t[1].pass) {
                        printf("cfg %d fx %d hold %d at %d: steps %d / %d, pass %d / %d\n", c, f, h, r, last_step(0),
                               last_step(1), S.t[0].pass, S.t[1].pass);
                        fail("a released loop is out of step");
                    }
                }
            }
    {                                             /* LOOP THROWS "drift": it goes on from where the loop left it */
        int apart = 0;
        reset();
        S.loop_free = 1;
        for (i = 0; i < 2; i++)
            tp_len_set(&P.pat[i][0], 16);
        start();
        run_to(5u * L16 + 10u);
        seq_punch_key(&S, PX_MEL + PX_STUTTER, 1, 0);
        run(5u * L16 + L16 / 2u);
        seq_punch_key(&S, PX_MEL + PX_STUTTER, 0, 0);
        run(2u * L16 + 100u);
        for (r = 0; r < 12; r++) {
            run(L16 / 3u + 7u);
            apart |= last_step(0) != last_step(1);
        }
        CHECK(apart);
    }
    printf("ok %s\n", cur);
}

/* the same on an external clock (120 BPM, a block of 256 at a time): the track steps on its ticks, and comes back in
 * step after the loop all the same, on a drum track too */
static double xat;
static void xrun(uint32_t n)
{
    while (n) {
        uint32_t b = n < 256u ? n : 256u, end = now + b;
        for (; xat <= end; xat += 44100.0 * 60.0 / (120.0 * 24.0)) {
            if ((uint32_t)xat > now)
                run((uint32_t)xat - now);
            seq_ext_clock(&S);
        }
        run(end - now);
        n -= b;
    }
}
static void t_loop_release_ext(void)
{
    static const int fxs[3] = {PX_STUTTER, PX_REPEAT, PX_ECHO};
    static const struct { int len, scale; } cfg[4] = {{16, TS_1}, {12, TS_1}, {16, TS_2}, {20, TS_HALF}};
    int c, k, f, h, r, i;
    cur = "loop release ext";
    for (c = 0; c < 4; c++)
        for (k = 0; k < 2; k++)       /* (melodic, kit) */
            for (f = 0; f < 3; f++)
                for (h = 0; h < 5; h++) {
                    int fx = (k ? 0 : PX_MEL) + fxs[f];
                    reset();
                    S.clock = SEQ_CLK_RECEIVE;
                    xat = 0;
                    for (i = 0; i < 2; i++) {
                        tp_len_set(&P.pat[i][0], cfg[c].len);
                        P.pat[i][0].scale = (uint8_t)cfg[c].scale;
                        if (k)
                            par[i][TP_ENGINE] = EG_DRUMLINE;
                    }
                    for (i = 0; k && i < 16; i++) {
                        note(0, i, 1 + i % 11, 100);
                        note(1, i, 1 + i % 11, 100);
                    }
                    xrun(2000);
                    seq_start(&S, 1);
                    xrun((uint32_t)(3 * c + 5) * L16 + 10u);
                    seq_punch_key(&S, fx, 1, 0);
                    xrun((uint32_t)(5 + 2 * h) * L16 / 2u + 40u * (uint32_t)h);
                    seq_punch_key(&S, fx, 0, 0);
                    xrun(2u * L16 + 100u);
                    for (r = 0; r < 12; r++) {
                        xrun(L16 / 3u + 7u);
                        if (last_step(0) != last_step(1) || S.t[0].pass != S.t[1].pass) {
                            printf("cfg %d kit %d fx %d hold %d at %d: steps %d / %d, pass %d / %d\n", c, k, f, h, r,
                                   last_step(0), last_step(1), S.t[0].pass, S.t[1].pass);
                            fail("a released loop is out of step on an external clock");
                        }
                    }
                }
    printf("ok %s\n", cur);
}

static void t_echo(void)
{
    cur = "echo";
    reset();
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    start();
    run(10);
    seq_punch_key(&S, PX_MEL + PX_ECHO, 1, -1);     /* steps 1 and 2 repeat, each pass 70 % as loud */
    run(6 * L16);
    CHECK(count(E_ON, 0) >= 6 && on_n(0)->b == 100 && on_n(1)->b == 100 && on_n(2)->b == 69 && on_n(3)->b == 69);
    CHECK(on_n(4)->b == 48 && on_n(5)->b == 48 && on_n(6)->b == 33);
    seq_punch_key(&S, PX_MEL + PX_ECHO, 0, -1);
    nev = 0;
    run(17 * L16);
    CHECK(count(E_ON, 0) >= 2 && on_n(0)->b == 100 && on_n(0)->a == 60 && on_n(1)->a == 62);   /* the grid's step 1 again, at full velocity */
    /* drums too */
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    note(0, 0, 1, 100);
    seq_punch_key(&S, PX_ECHO, 1, -1);
    start();
    run(4 * L16 + 10);
    CHECK(count(E_DRUM, 0) == 3 && nth(E_DRUM, 0, 0)->b == 100 && nth(E_DRUM, 0, 1)->b == 69 &&
          nth(E_DRUM, 0, 2)->b == 48);
    printf("ok %s\n", cur);
}

static void t_fills(void)
{
    int i, kicks = 0, snares = 0, hats = 0;
    cur = "fills";
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    note(0, 0, 5, 100);               /* the pattern's own hits are replaced while the fill runs */
    seq_punch_key(&S, PX_BUILD, 1, -1);
    start();
    run(16 * L16);
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_DRUM) {
            kicks += ev[i].a == 0;
            snares += ev[i].a == 1;
            hats += ev[i].a == 2;
        }
    CHECK(count(E_DRUM, 0) == 12 && snares == 12 && kicks == 0);
    CHECK(near(nth(E_DRUM, 0, 1)->t, 2 * L16 + 1, 2) && near(nth(E_DRUM, 0, 4)->t, 8 * L16 + 4, 2) &&
          near(nth(E_DRUM, 0, 5)->t, 9 * L16 + 4, 2) && nth(E_DRUM, 0, 5)->b == 110);
    seq_punch_key(&S, PX_BUILD, 0, -1);
    nev = 0;
    run(16 * L16);
    CHECK(count(E_DRUM, 0) == 1 && nth(E_DRUM, 0, 0)->a == 4);
    /* fill 2: a kick on the beats, hats in sixteenths */
    seq_punch_key(&S, PX_FLOOR, 1, -1);
    nev = 0;
    run(16 * L16);
    kicks = snares = hats = 0;
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_DRUM) {
            kicks += ev[i].a == 0;
            snares += ev[i].a == 1;
            hats += ev[i].a == 2;
        }
    CHECK(kicks == 4 && hats == 16 && snares == 0);
    seq_punch_key(&S, PX_FLOOR, 0, -1);
    /* the random fill: sounds 1..3 on most sixteenths */
    seq_punch_key(&S, PX_JUMBLE, 1, -1);
    nev = 0;
    run(32 * L16);
    CHECK(count(E_DRUM, 0) > 12 && count(E_DRUM, 0) < 32);
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_DRUM)
            CHECK(ev[i].a <= 2 && ev[i].b >= 70 && ev[i].b <= 110);
    seq_punch_key(&S, PX_JUMBLE, 0, -1);
    /* a synth track: its pattern's notes (60 67 64, distinct and sorted: 60 64 67) in a new rhythm */
    reset();
    note(0, 0, 60, 100);
    note(0, 2, 67, 100);
    note(0, 4, 64, 100);
    note(0, 6, 60, 100);
    seq_punch_key(&S, PX_MEL + PX_BUILD, 1, -1);
    start();
    run(8 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 8 && on_n(0)->a == 60 && on_n(1)->a == 64 && on_n(2)->a == 67 && on_n(3)->a == 60 &&
          near(on_n(1)->t, L16, 1) && near(nth(E_OFF, 0, 0)->t, L16 / 2, 1));
    seq_punch_key(&S, PX_MEL + PX_BUILD, 0, -1);
    seq_punch_key(&S, PX_MEL + PX_FLOOR, 1, -1);
    nev = 0;
    run(8 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 67 && on_n(2)->a == 64 && on_n(3)->a == 60 && on_n(4)->a == 67);
    seq_punch_key(&S, PX_MEL + PX_FLOOR, 0, -1);
    seq_punch_key(&S, PX_MEL + PX_JUMBLE, 1, -1);
    nev = 0;
    run(32 * L16);
    CHECK(count(E_ON, 0) > 12 && count(E_ON, 0) < 32);
    for (i = 0; i < count(E_ON, 0); i++)
        CHECK(on_n(i)->a == 60 || on_n(i)->a == 64 || on_n(i)->a == 67);
    seq_punch_key(&S, PX_MEL + PX_JUMBLE, 0, -1);
    /* the fill's notes go through the brain of a routed track, and pitch takes them down an octave */
    par[0][TP_BRAIN] = 1;
    seq_brain_key(&S, 62, 1);         /* +1 degree */
    seq_punch_key(&S, PX_MEL + PX_BUILD, 1, -1);
    seq_punch_key(&S, PX_MEL + PX_OCTAVE, 1, -1);
    nev = 0;
    run(3 * L16);
    CHECK(on_n(0)->a == 62 - 12 && on_n(1)->a == 65 - 12 && on_n(2)->a == 69 - 12);
    printf("ok %s\n", cur);
}

/* a track's group (Play 2's GROUP, seq_trk_t perc): a kit is always drums, a synth track is drums with perc 1 */
static void t_groups(void)
{
    cur = "groups";
    reset();
    par[2][TP_ENGINE] = EG_DRUMLINE;
    CHECK(!seq_is_perc(&S, 0) && seq_is_perc(&S, 2));
    CHECK(punch_group_of(&S, 0) == 1 && punch_group_of(&S, 2) == 0);
    S.t[0].perc = 1;
    CHECK(seq_is_perc(&S, 0) && punch_group_of(&S, 0) == 0);
    S.t[0].perc = 2;                  /* melodic */
    CHECK(!seq_is_perc(&S, 0) && punch_group_of(&S, 0) == 1);
    S.t[2].perc = 2;                  /* a kit stays drums */
    CHECK(seq_is_perc(&S, 2));
    /* the drums' octave does not move the note (the engine raises the pitch), the melodic mute is not its */
    reset();
    S.t[0].perc = 1;
    note(0, 0, 60, 100);
    seq_punch_key(&S, PX_OCTAVE, 1, -1);
    start();
    run(2 * L16);
    CHECK(count(E_ON, 0) == 1 && on_n(0)->a == 60);
    seq_punch_key(&S, PX_OCTAVE, 0, -1);
    seq_punch_key(&S, PX_MEL + PX_MUTE, 1, -1);
    stop();
    nev = 0;
    start();
    run(2 * L16);
    CHECK(count(E_ON, 0) == 1);
    printf("ok %s\n", cur);
}

/* a drums group synth track's fills: its lowest, middle and highest notes as the kick, snare and hat */
static void fill_notes_set(int perc, const int *n, int cnt)
{
    int i;
    reset();
    S.t[0].perc = (uint8_t)perc;
    for (i = 0; i < cnt; i++)
        note(0, i * 2, n[i], 100);
}
static void t_group_fills(void)
{
    static const int five[5] = {60, 64, 67, 72, 79}, one[1] = {50}, two[2] = {50, 55}, three[3] = {60, 64, 67};
    int i;
    cur = "group-fills";
    fill_notes_set(1, five, 5);       /* floor: 60 on the beats, 79 between; the kick and the hat only */
    seq_punch_key(&S, PX_FLOOR, 1, -1);
    start();
    run(16 * L16);
    CHECK(count(E_ON, 0) == 16);
    for (i = 0; i < count(E_ON, 0); i++)
        CHECK(on_n(i)->a == 60 || on_n(i)->a == 79);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 79);
    fill_notes_set(1, five, 5);       /* build: the middle of the five, 67 */
    seq_punch_key(&S, PX_BUILD, 1, -1);
    start();
    run(16 * L16);
    CHECK(count(E_ON, 0) > 0);
    for (i = 0; i < count(E_ON, 0); i++)
        CHECK(on_n(i)->a == 67);
    fill_notes_set(1, one, 1);
    seq_punch_key(&S, PX_FLOOR, 1, -1);
    start();
    run(16 * L16);
    CHECK(count(E_ON, 0) > 0);
    for (i = 0; i < count(E_ON, 0); i++)
        CHECK(on_n(i)->a == 50);
    fill_notes_set(1, two, 2);        /* parts 0, 1, 2 = 50, 55, 55 */
    seq_punch_key(&S, PX_BUILD, 1, -1);
    start();
    run(16 * L16);
    CHECK(count(E_ON, 0) > 0);
    for (i = 0; i < count(E_ON, 0); i++)
        CHECK(on_n(i)->a == 55);
    fill_notes_set(1, two, 2);
    seq_punch_key(&S, PX_FLOOR, 1, -1);
    start();
    run(16 * L16);
    CHECK(on_n(0)->a == 50 && on_n(1)->a == 55 && count(E_ON, 0) == 16);
    fill_notes_set(1, three, 3);
    seq_punch_key(&S, PX_FLOOR, 1, -1);
    start();
    run(16 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 67);
    fill_notes_set(1, three, 3);
    seq_punch_key(&S, PX_BUILD, 1, -1);
    start();
    run(16 * L16);
    CHECK(on_n(0)->a == 64);
    reset();                          /* no notes: a silent fill */
    S.t[0].perc = 1;
    seq_punch_key(&S, PX_FLOOR, 1, -1);
    start();
    run(16 * L16);
    CHECK(count(E_ON, 0) == 0);
    fill_notes_set(0, five, 5);       /* melodic: the order of t_fills, low, high, next low ... */
    seq_punch_key(&S, PX_MEL + PX_FLOOR, 1, -1);
    start();
    run(8 * L16);
    CHECK(on_n(0)->a == 60 && on_n(1)->a == 79 && on_n(2)->a == 64 && on_n(3)->a == 72 && on_n(4)->a == 67);
    printf("ok %s\n", cur);
}

/* drum offs: the gated and loop play modes end with the step's length, the key's release, or stop */
static void t_drum_off(void)
{
    cur = "drum-off";
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    note(0, 0, 3, 100);               /* the pattern's 50 %: half a step */
    note(0, 4, 1, 100);
    st(0, 4)->len = 8;                /* two steps */
    note(0, 8, 2, 100);
    st(0, 8)->comp = SC_MULTIPLY;
    st(0, 8)->cval = 1;               /* two hits: each a half step */
    start();
    run(10 * L16);
    CHECK(count(E_DOFF, 0) == 4);
    CHECK(nth(E_DOFF, 0, 0)->a == 2 && near(nth(E_DOFF, 0, 0)->t, L16 / 2, 1));
    CHECK(nth(E_DOFF, 0, 1)->a == 0 && near(nth(E_DOFF, 0, 1)->t, 6 * L16 + 3, 2));
    CHECK(nth(E_DOFF, 0, 2)->a == 1 && near(nth(E_DOFF, 0, 2)->t, 8 * L16 + L16 / 2 + 4, 2) &&
          nth(E_DOFF, 0, 3)->a == 1 && near(nth(E_DOFF, 0, 3)->t, 9 * L16 + 4, 2));
    /* a key holds its sound until released; stop lets go of what is down */
    nev = 0;
    seq_key(&S, 0, 5, 1, 100);
    run(3 * L16);
    CHECK(count(E_DRUM, 0) == 1 && count(E_DOFF, 0) == 0);
    seq_key(&S, 0, 5, 0, 0);
    run(10);
    CHECK(count(E_DOFF, 0) == 1 && nth(E_DOFF, 0, 0)->a == 4);
    seq_key(&S, 0, 7, 1, 100);
    seq_key(&S, 0, 8, 1, 100);
    run(10);
    nev = 0;
    stop();
    CHECK(count(E_DOFF, 0) == 2 && nth(E_DOFF, 0, 0)->a == 6 && nth(E_DOFF, 0, 1)->a == 7);
    /* fills get offs too: a hat every sixteenth, off half a sixteenth later */
    nev = 0;
    seq_punch_key(&S, PX_FLOOR, 1, -1);
    start();
    run(2 * L16);
    CHECK(count(E_DOFF, 0) >= 3 && nth(E_DOFF, 0, 0)->a == 0 && near(nth(E_DOFF, 0, 1)->t, L16 / 2, 1));
    printf("ok %s\n", cur);
}

static void t_pitch_short_long(void)
{
    cur = "pitch-short-long";
    reset();
    par[1][TP_ENGINE] = EG_DRUMLINE;
    note(0, 0, 60, 100);
    note(1, 0, 3, 100);
    seq_punch_key(&S, PX_OCTAVE, 1, -1);
    seq_punch_key(&S, PX_MEL + PX_OCTAVE, 1, -1);
    start();
    run(10);
    CHECK(on_n(0)->a == 48 && nth(E_DRUM, 1, 0)->c == 12);   /* synths down, drums up */
    seq_punch_key(&S, PX_OCTAVE, 0, -1);
    seq_punch_key(&S, PX_MEL + PX_OCTAVE, 0, -1);
    seq_punch_key(&S, PX_CHOP, 1, -1);
    seq_punch_key(&S, PX_MEL + PX_CHOP, 1, -1);
    nev = 0;
    run_to(16 * L16 + 20);
    run(L16);
    CHECK(on_n(0)->a == 60 && near(off_of(on_n(0))->t - on_n(0)->t, L16 / 4, 2));   /* a quarter step */
    CHECK((nth(E_DRUM, 1, 0)->tag & 1u) == 1u && nth(E_DRUM, 1, 0)->c == 0);
    seq_punch_key(&S, PX_CHOP, 0, -1);
    seq_punch_key(&S, PX_MEL + PX_CHOP, 0, -1);
    seq_punch_key(&S, PX_RING, 1, -1);
    seq_punch_key(&S, PX_MEL + PX_RING, 1, -1);
    nev = 0;
    run_to(32 * L16 + 20);
    run(3 * L16);
    CHECK(near(off_of(on_n(0))->t - on_n(0)->t, 2 * L16, 2));                        /* two steps */
    CHECK((nth(E_DRUM, 1, 0)->tag & 2u) == 2u);
    /* filter / vibrato and stereo only reach the engine's masks */
    seq_punch_key(&S, PX_WARBLE, 1, -1);
    seq_punch_key(&S, PX_MEL + PX_PAN, 1, -1);
    run(10);
    CHECK(nth(E_PUNCH, -1, count(E_PUNCH, -1) - 1)->a == ((1 << PX_RING) | (1 << PX_WARBLE)) &&
          nth(E_PUNCH, -1, count(E_PUNCH, -1) - 1)->b == ((1 << PX_RING) | (1 << PX_PAN)));
    printf("ok %s\n", cur);
}

/* sequenced punch-ins, and recording held punch keys into the PUNCH track */
/* a muted track's steps: nothing plays, each would-be hit goes to the sink's ghost (the master's pump) at the
 * step's velocity; a playing track sends none */
static void t_kit11(void)            /* a kit step holds all eleven sounds, and plays them in key order */
{
    cur = "kit11";
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    for (int k = 1; k <= NDRUM; k++)
        note(0, 0, k, 100);
    CHECK(kit_mask(st(0, 0)) == KIT_ALL && !step_empty(st(0, 0)) && kit_first(st(0, 0)) == 1);
    start();
    run(10);
    CHECK(count(E_DRUM, 0) == NDRUM && nth(E_DRUM, 0, 0)->a == 0 && nth(E_DRUM, 0, NDRUM - 1)->a == NDRUM - 1);
    stop();
    kit_toggle(st(0, 0), 11);
    CHECK(!kit_has(st(0, 0), 11) && kit_has(st(0, 0), 10) && st(0, 0)->note[2] == 0 && st(0, 0)->note[3] == 0);
    {                                             /* a sound's own velocity (LANE_VEL0 + k): the snare at 50, the rest
                                                   * the step's 100; the scene's kit mutes: the hat silent */
        int ln = lane_alloc(P.lane, 0, 0, (int)(LANE_VEL0 + 1u), 0);
        P.lane[ln].val[0] = 50;
        S.kmute[0] = 1u << 2;
        nev = 0;
        start();
        run(10);
        CHECK(count(E_DRUM, 0) == NDRUM - 2 && nth(E_DRUM, 0, 0)->a == 0 && nth(E_DRUM, 0, 0)->b == 100);
        CHECK(nth(E_DRUM, 0, 1)->a == 1 && nth(E_DRUM, 0, 1)->b == 50 && nth(E_DRUM, 0, 2)->a == 3);
        stop();
        S.kmute[0] = 0;
    }
    {                                             /* a sound's own pitch (LANE_TUNE0 + k): the snare 5 down, the rest
                                                   * the step's 3 up (upstream fm1-loom #43) */
        int ln = lane_alloc(P.lane, 0, 0, (int)LANE_TUNE, 0), lo = lane_alloc(P.lane, 0, 0, (int)(LANE_TUNE0 + 1u), 0);
        P.lane[ln].val[0] = TUNE_0 + 3;
        P.lane[lo].val[0] = TUNE_0 - 5;
        nev = 0;
        start();
        run(10);
        CHECK(nth(E_DRUM, 0, 0)->a == 0 && nth(E_DRUM, 0, 0)->c == 3);
        CHECK(nth(E_DRUM, 0, 1)->a == 1 && nth(E_DRUM, 0, 1)->c == -5);
        CHECK(nth(E_DRUM, 0, 2)->a == 2 && nth(E_DRUM, 0, 2)->c == 3);
        stop();
    }
    printf("ok %s\n", cur);
}

static void t_weave_live(void)        /* the sequencer weaves live: T1's P1 with T2's P1 by rhythm, and back */
{
    cur = "weave-live";
    reset();
    note(0, 0, 60, 100);                          /* T1: hits on 1 and 3 */
    note(0, 2, 60, 100);
    note(1, 1, 72, 100);                          /* T2 (the one woven in): 72 then 74 */
    note(1, 5, 74, 100);
    S.mute = 1u << 1;                             /* (T2 itself silent) */
    S.wv_from[0] = 2;                             /* T1 weaves with T2's P1, by rhythm */
    S.wv_pat[0] = 0;
    S.wv_rule[0] = WV_RHYTHM;
    S.wv_live = 1u;
    start();
    run(4 * L16);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->a == 72 && nth(E_ON, 0, 1)->a == 74);
    stop();
    S.wv_live = 0;                                /* let go: its own notes */
    nev = 0;
    start();
    run(4 * L16);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->a == 60);
    stop();
    printf("ok %s\n", cur);
}

static void t_ghost(void)
{
    cur = "ghost";
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    note(0, 0, 1, 120);                           /* the kick (sound 0) */
    note(0, 4, 2, 90);                            /* snare and kick */
    note(0, 4, 1, 90);
    note(1, 0, 60, 70);                           /* a melodic chord on track 2 */
    st(1, 0)->note[1] = 64;
    S.mute = 3;
    start();
    run(6 * L16);
    CHECK(count(E_DRUM, 0) == 0 && count(E_ON, 1) == 0);
    CHECK(count(E_GHOST, 0) == 3 && nth(E_GHOST, 0, 0)->a == 0 && nth(E_GHOST, 0, 0)->b == 120);
    CHECK(nth(E_GHOST, 0, 1)->a == 0 && nth(E_GHOST, 0, 2)->a == 1 && nth(E_GHOST, 0, 2)->b == 90);   /* by key */
    CHECK(near(nth(E_GHOST, 0, 1)->t, 4 * L16 + 2, 3));
    CHECK(count(E_GHOST, 1) == 1 && nth(E_GHOST, 1, 0)->a == -1 && nth(E_GHOST, 1, 0)->b == 70);
    stop();
    S.mute = 0;
    nev = 0;
    start();
    run(6 * L16);
    CHECK(count(E_GHOST, -1) == 0 && count(E_DRUM, 0) == 3 && count(E_ON, 1) == 2);
    /* a mute throw (the punch track's) ghosts too */
    reset();
    note(0, 0, 60, 100);
    note(0, 1, 60, 100);
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->note[0] = 1 + PX_MEL + PX_MUTE;
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->vel = 100;
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->len = 4;
    start();
    run(2 * L16 + 100);
    CHECK(count(E_ON, 0) == 1 && count(E_GHOST, 0) == 1);
    printf("ok %s\n", cur);
}

static void t_punch_seq(void)
{
    cur = "punch-seq";
    reset();
    note(0, 0, 60, 100);
    note(0, 1, 60, 100);
    note(0, 2, 60, 100);
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->note[0] = 1 + PX_MEL + PX_MUTE;   /* the melodic duck on step 2, a step long */
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->vel = 100;
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->len = 4;
    start();
    run(3 * L16);
    CHECK(count(E_ON, 0) == 2 && near(on_n(1)->t, 2 * L16 + 1, 2));
    CHECK(nth(E_PUNCH, -1, 0) && nth(E_PUNCH, -1, 0)->b == (1 << PX_MUTE) && nth(E_PUNCH, -1, 1)->b == 0);
    /* an invalid value (an idle bit) does nothing */
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->note[0] = 1 + 13;
    stop();
    nev = 0;
    start();
    run(3 * L16);
    CHECK(count(E_ON, 0) == 3 && count(E_PUNCH, -1) == 0);
    /* recording: a punch key held two steps lands on the step it started with that length */
    reset();
    S.rec = 1;
    start();
    run(4 * L16 + 10);
    seq_punch_key(&S, PX_MEL + PX_STUTTER, 1, -1);
    run(2 * L16);
    seq_punch_key(&S, PX_MEL + PX_STUTTER, 0, -1);
    run(10);
    CHECK(pat_st(&P, &P.pat[AUX_PUNCH][0], 4)->note[0] == 1 + PX_MEL + PX_STUTTER && pat_st(&P, &P.pat[AUX_PUNCH][0], 4)->len == 8);
    /* a per-track one records the same way, in the track's octave */
    par[1][TP_ENGINE] = EG_DRUMLINE;
    run_to(8 * L16 + 10);
    seq_punch_key(&S, PX_MEL + PX_BUILD, 1, 1);     /* aimed at the drum track: the percussive bit */
    run(L16);
    seq_punch_key(&S, PX_MEL + PX_BUILD, 0, 1);
    run(10);
    CHECK(pat_st(&P, &P.pat[AUX_PUNCH][0], 8)->note[0] == 1 + PX_BUILD && pat_st(&P, &P.pat[AUX_PUNCH][0], 8)->len == 4);
    printf("ok %s\n", cur);
}

static void t_record(void)
{
    cur = "record";
    reset();
    S.rec = 1;
    start();
    run(L16 * 6 / 10);                /* 60 % into step 1: nearer step 2 */
    seq_key(&S, 0, 60, 1, 99);
    CHECK(seq_rec_pos(&S, 0) == 1);
    run(L16 * 5 / 10);                /* held for half a step: a quarter-step pair */
    seq_key(&S, 0, 60, 0, 0);
    run(10);
    CHECK(st(0, 1)->note[0] == 60 && st(0, 1)->vel == 99 && st(0, 1)->nudge == 0 && st(0, 1)->len == 2);
    /* overdub: a second note on the same step, the next pass (60 % into step 1 again) */
    run_to(16 * L16 + L16 * 6 / 10);
    seq_key(&S, 0, 64, 1, 80);
    run(10);
    seq_key(&S, 0, 64, 0, 0);
    run(10);
    CHECK(st(0, 1)->note[0] == 60 && st(0, 1)->note[1] == 64);
    /* quant 0 keeps the timing as a nudge */
    P.pat[0][0].quant = 0;
    run_to(32 * L16 + L16 + L16 * 3 / 10);   /* 30 % into step 2 (index 1) */
    seq_key(&S, 0, 67, 1, 80);
    run(10);
    CHECK(st(0, 1)->note[2] == 67);
    run_to(32 * L16 + 2 * L16 + L16 * 3 / 10);
    seq_key(&S, 0, 62, 1, 80);        /* 30 % into step 3: a fresh step, nudged +7 ticks */
    run(10);
    CHECK(st(0, 2)->note[0] == 62 && st(0, 2)->nudge == 7);
    /* a knob while recording: a lock on the playing step */
    rec_knob(0, TP_RES, 77);
    CHECK(lane_find(P.lane, 0, 0, TP_RES, 0) >= 0 && P.lane[lane_find(P.lane, 0, 0, TP_RES, 0)].val[2] == 77);
    /* step record */
    stop();
    CHECK(seq_step_rec(&S, 0, 5, 72, 100) == 1 && st(0, 5)->note[0] == 72);
    CHECK(seq_step_rec(&S, 0, 5, 72, 100) == 0 && seq_step_rec(&S, 0, 5, 76, 100) == 1 && st(0, 5)->note[1] == 76);
    /* a step held + keys: the notes toggled */
    {
        static const uint8_t add[2] = {72, 79};
        CHECK(seq_step_add_notes(&S, 0, 5, add, 2, 90) == 2 && st(0, 5)->note[0] == 76 && st(0, 5)->note[1] == 79 &&
              st(0, 5)->vel == 90);
        CHECK(seq_step_add_notes(&S, 0, 9, add, 2, 0) == 2 && st(0, 9)->note[0] == 72 && st(0, 9)->vel == 100);
    }
    /* momentary: rec goes off while a key is held: its length is still written */
    reset();
    start();
    run(L16 * 2);
    seq_rec(&S, 1);
    seq_key(&S, 0, 60, 1, 100);
    run(L16 / 2);
    seq_rec(&S, 0);
    run(L16 / 2);
    seq_key(&S, 0, 60, 0, 0);
    run(10);
    seq_key(&S, 0, 64, 1, 100);       /* rec is off: not recorded */
    run(10);
    seq_key(&S, 0, 64, 0, 0);
    run(10);
    CHECK(st(0, 2)->note[0] == 60 && st(0, 2)->len == 4 && st(0, 2)->note[1] == 0 && st(0, 3)->note[0] == 0);
    /* the sustain pedal (MIDI CC 64): a key let go while it is down keeps its note, and its recorded length runs on,
     * till the pedal comes up */
    reset();
    start();
    run(L16 * 2);
    seq_rec(&S, 1);
    seq_pedal(&S, 0, 1);
    seq_key_midi(&S, 0, 60, 1, 100);
    run(L16 / 2);
    seq_key_midi(&S, 0, 60, 0, 0);
    run(L16 * 3 / 2);
    CHECK(count(E_OFF, 0) == 0);
    seq_pedal(&S, 0, 0);
    run(10);
    CHECK(count(E_OFF, 0) == 1 && st(0, 2)->note[0] == 60 && st(0, 2)->len == step_len_code(8));
    seq_rec(&S, 0);
    /* a key still down when the pedal comes up sounds on; let go after, it ends then */
    reset();
    seq_pedal(&S, 0, 1);
    seq_key_midi(&S, 0, 60, 1, 100);
    seq_key_midi(&S, 0, 64, 1, 100);
    seq_key_midi(&S, 0, 60, 0, 0);
    run(100);
    seq_pedal(&S, 0, 0);
    run(100);
    CHECK(count(E_ON, 0) == 2 && count(E_OFF, 0) == 1);
    seq_key_midi(&S, 0, 64, 0, 0);
    run(100);
    CHECK(count(E_OFF, 0) == 2);
    /* an arp's keys let go under the pedal play on, and stop when it comes up */
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 5;
    start();
    seq_pedal(&S, 0, 1);
    seq_key_midi(&S, 0, 60, 1, 100);
    seq_key_midi(&S, 0, 64, 1, 100);
    run(L16);
    seq_key_midi(&S, 0, 60, 0, 0);
    seq_key_midi(&S, 0, 64, 0, 0);
    nev = 0;
    run(4 * L16);
    CHECK(count(E_ON, 0) >= 3);
    seq_pedal(&S, 0, 0);
    run(L16);
    nev = 0;
    run(4 * L16);
    CHECK(count(E_ON, 0) == 0);
    printf("ok %s\n", cur);
}

/* live recording the OP-XY way: the transport waits for the first key, which lands on step 1 */
static void t_rec_wait(void)
{
    cur = "rec-wait";
    reset();
    note(1, 0, 67, 100);
    seq_rec(&S, 2);
    start();
    run(3 * L16);
    CHECK(S.playing && S.rec_wait && count(E_ON, -1) == 0 && count(E_STEP, -1) == 0);
    seq_key(&S, 0, 60, 1, 100);
    run(L16 / 2);
    CHECK(S.rec_wait == 0 && count(E_ON, 0) == 1 && on_n(0)->tag == (0x100u | 60u));   /* the key itself, once */
    CHECK(count(E_ON, 1) == 1 && near(nth(E_ON, 1, 0)->t, 3 * L16 + 1, 2));            /* the others start now */
    CHECK(st(0, 0)->note[0] == 60 && st(0, 0)->vel == 100 && st(0, 0)->nudge == 0);
    seq_key(&S, 0, 60, 0, 0);
    run(10);
    CHECK(st(0, 0)->len == 2);
    run_to(3 * L16 + 1 + 16 * L16);  /* the next pass plays the recorded note */
    run(10);
    CHECK(count(E_ON, 0) == 2 && on_n(1)->a == 60 && (on_n(1)->tag & 0x10000u));
    /* a drum key the same way, with the metronome silent while waiting */
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    S.metronome = 2;
    seq_rec(&S, 2);
    start();
    run(2 * L16);
    CHECK(count(E_METRO, -1) == 0);
    seq_key(&S, 0, 3, 1, 100);
    run(10);
    CHECK(count(E_DRUM, 0) == 1 && count(E_METRO, -1) == 1 && kit_mask(st(0, 0)) == 1u << 2);   /* the hat (sound 3) */
    /* seq_rec(2) while playing is a plain rec */
    stop();
    seq_rec(&S, 0);
    start();
    seq_rec(&S, 2);
    run(L16);
    CHECK(S.rec == 1 && S.rec_wait == 0 && count(E_STEP, 0) >= 1);
    printf("ok %s\n", cur);
}

/* a note played just before a step lands on that step: heard once (the key), not again when the step comes */
static void t_rec_early(void)
{
    cur = "rec-early";
    reset();
    S.rec = 1;
    start();
    run(L16 * 6 / 10);                /* 60 % into step 1: nearer step 2 */
    seq_key(&S, 0, 60, 1, 99);
    run(L16 * 5 / 10);
    seq_key(&S, 0, 60, 0, 0);
    run(L16 * 2);
    CHECK(st(0, 1)->note[0] == 60);
    CHECK(count(E_ON, 0) == 1);       /* the key's own sound only */
    /* a chord of two early keys, and a kit's two sounds */
    reset();
    S.rec = 1;
    start();
    run(L16 * 6 / 10);
    seq_key(&S, 0, 60, 1, 99);
    seq_key(&S, 0, 64, 1, 99);
    run(L16);
    seq_key(&S, 0, 60, 0, 0);
    seq_key(&S, 0, 64, 0, 0);
    run(L16 * 2);
    CHECK(st(0, 1)->note[0] == 60 && st(0, 1)->note[1] == 64 && count(E_ON, 0) == 2);
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    S.rec = 1;
    start();
    run(L16 * 6 / 10);
    seq_key(&S, 0, 1, 1, 99);
    seq_key(&S, 0, 3, 1, 99);
    run(L16 * 3);
    CHECK(kit_mask(st(0, 1)) == 5u && count(E_DRUM, 0) == 2);
    /* the recorded step does sound on the next pass, and a note on the current step still records late */
    reset();
    S.rec = 1;
    start();
    run(L16 * 6 / 10);
    seq_key(&S, 0, 60, 1, 99);
    seq_key(&S, 0, 60, 0, 0);
    run_to(16 * L16 + 2 * L16);
    CHECK(count(E_ON, 0) == 2);
    printf("ok %s\n", cur);
}

/* ----------------------------------------------------------- a clock in's feed --- */
/* Ticks fed as the FM-1 sees them: a tick is seen at the start of the 256-sample block it falls in, so the feed runs to
 * that block's start, hands the tick over (seq_ext_clock) and views it there (seq_advance with no time in it). That is
 * the earlier edge of the FM-1's one-block delay (a tick pending until the next advance is seen a block later); the
 * mean observation delay each oracle subtracts absorbs the difference, and the snap window is what it is either way.
 * Every
 * oracle below is worked out from these fed times -- the tick lattice and its blocks -- and not from what the loop then
 * does. A snap is a tick whose phase error was over a block before it, the rule ext_steer's own branch takes
 * (|e| > 256 << 8): feed_err is at_tick's map read here, before the tick, which is how the error the loop sees is known
 * without new state in seq.c */
static uint32_t feed_t;        /* the next tick's ideal time, Q8 */
static uint32_t feed_per;      /* the tick's period, Q8 */
static int feed_n;             /* ticks delivered (the one PLAY shares a block with is not one of them) */
static int feed_snaps;         /* of them, the ones whose phase error was over a block */
static int feed_snap_at;       /* the number of the tick that last snapped */
static int32_t feed_e;         /* the phase error of the last one, Q8 samples (positive: its position was past) */
static int feed_la;            /* the engine's look-ahead: the sequencer a block (256) past the sound when a tick comes
                                * in, as engine.c's seq.ahead says (0: live, the tick handled at its block's start) */

static void feed_set(uint32_t period_q8)   /* the feed's first tick a period after now */
{
    feed_per = period_q8;
    feed_t = (now + (period_q8 >> 8)) << 8;
    feed_n = 0;
    feed_snaps = 0;
    feed_snap_at = 0;
    feed_e = 0;
}

/* e = -at_tick(4 * ext_tick_no) - ext_lead - sync_q8, as ext_steer computes it: Q8 samples, positive with the tick's
 * position already past (the look-ahead's lead dates the tick back to the sound's time; SYNC wants the position that
 * far past). A tick the loop re-seeds at (ext_rebase: a clock coming, a play, a continue) is measured against the
 * sixteenth's own boundary instead, which is where ext_ticks re-seeds ext_tick_no (6 * six_n). A mirror of seq.c's
 * map, so the oracle stays the fed tick positions */
static int32_t feed_err(void)
{
    uint32_t p = 4u * S.ext_tick_no, m;
    const int32_t off = (int32_t)S.ahead + S.sync_q8;   /* (S.ahead: what seq_ext_clock takes as the tick's lead) */
    if (S.ext_rebase || S.six_to_next == (uint32_t)-1)
        return -(int32_t)S.six_to_next - off;
    if ((int32_t)(p - 24u * S.six_n) >= 0)
        return -(int32_t)(S.six_to_next + (uint32_t)tq8(p - 24u * S.six_n, S.six_cur)) - off;
    m = 24u * S.six_n - p;        /* (behind the boundary: the map rounds the other way) */
    return -(int32_t)(S.six_to_next - (m / 24u * S.six_cur + (m % 24u * S.six_cur + 23u) / 24u)) - off;
}

static void feed_tick(void)     /* the tick now: its block's start (the look-ahead: a block past it) */
{
    S.ahead = feed_la ? 256u << 8 : 0u;
    if (S.playing) {
        feed_e = feed_err();
        if (feed_e > (256 << 8) || feed_e < -(256 << 8)) {
            feed_snaps++;
            feed_snap_at = feed_n;
        }
        if (sp_on && S.six_to_next != (uint32_t)-1) {   /* the song's place (sp_look): what this tick may step it by */
            int32_t applied = feed_e < -(int32_t)S.six_to_next ? -(int32_t)S.six_to_next : feed_e;   /* (q8_clamp's) */
            sp_ticked++;
            if (feed_e > (256 << 8) || feed_e < -(256 << 8)) {
                sp_tick_snaps++;
                sp_tick_want -= (double)applied / (double)S.six_cur;   /* (six_to_next + e: the place less e) */
            } else
                sp_tick_bound += 8192.0 / (double)S.six_cur + 1e-5;   /* ((SNAP_Q8 >> A_SHIFT) / six_cur) */
        }
    }
    seq_ext_clock(&S);
    seq_advance(&S, 0, &sink);
    feed_n++;
}

static void feed_one(void)      /* the next tick, and the feed's period on from it */
{
    run_to(((feed_t >> 8) & ~255u) + (feed_la ? 256u : 0u));
    feed_tick();
    feed_t += feed_per;
}

static void feed_to(uint32_t until)   /* every tick due before `until` samples, then there */
{
    while ((feed_t >> 8) < until)
        feed_one();
    run_to(until);
}

/* a drum's own length (pattern.h LANE_DLEN; LOOM 3aacb093's t_drum_len, with ours): it goes round its own steps while
 * the pattern goes round its own. The hits of sound (1..) in order, as the sixteenths they sounded in */
static int hit_steps(int sound, int *out, int max)
{
    int n = 0;
    for (int i = 0; i < nev; i++)
        if (ev[i].kind == E_DRUM && ev[i].trk == 0 && ev[i].a == sound - 1 && n < max)
            out[n++] = (int)((ev[i].t + L16 / 2) / L16);
    return n;
}
static void dlen(int sound, int len)
{
    int k = lane_alloc(P.lane, 0, 0, LANE_DLEN, 0);
    P.lane[k].val[sound - 1] = (uint8_t)(len ? len : (int)LOCK_NONE);
}
static void euc(int trk, int e, int pulses, int len, int rot, int vel)   /* a Euclid entry (pattern.h LANE_EUC) */
{
    int k = lane_alloc(P.lane, trk, 0, LANE_EUC, 0);
    CHECK(k >= 0);
    P.lane[k].val[EU_AT(e) + EU_PULSES] = (uint8_t)(pulses ? pulses : (int)LOCK_NONE);
    P.lane[k].val[EU_AT(e) + EU_LEN] = (uint8_t)(len ? len : (int)LOCK_NONE);
    P.lane[k].val[EU_AT(e) + EU_ROT] = (uint8_t)(rot ? rot : (int)LOCK_NONE);
    P.lane[k].val[EU_AT(e) + EU_VEL] = (uint8_t)(vel ? vel : (int)LOCK_NONE);
}
static void euc_note(int trk, int note) { P.lane[lane_find(P.lane, trk, 0, LANE_EUC, 0)].val[EU_NOTE] = (uint8_t)note; }
static void kit16(void)
{
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    for (int i = 0; i < 16; i += 4)
        note(0, i, 1, 100);                          /* a kick a beat */
    note(0, 0, 3, 100);                              /* a hat on step 1 */
}
#define HITS(sound, ...) do { static const int W[] = {__VA_ARGS__}; int g[64], n_ = hit_steps(sound, g, 64);      \
        if (n_ != (int)(sizeof W / sizeof W[0])) { printf("line %d:", __LINE__); for (int i_ = 0; i_ < n_; i_++) printf(" %d", g[i_]); puts(""); } CHECK(n_ == (int)(sizeof W / sizeof W[0]));                                                               \
        for (int i_ = 0; i_ < n_; i_++) CHECK(g[i_] == W[i_]); } while (0)
static int lock_at(int param, int val, int *at, int max)   /* the sixteenths param was locked to val in */
{
    int n = 0;
    for (int i = 0; i < nev; i++)
        if (ev[i].kind == E_LOCK && ev[i].a == param && ev[i].b == val && n < max)
            at[n++] = (int)((ev[i].t + L16 / 2) / L16);
    return n;
}
static void t_drum_len(void)
{
    cur = "drum-len";
    reset();                          /* the plan's: a kick and a hat on step 1 of a 16-step kit, the hat 12 -- the hats
                                       * on 1, 13, 25, 37, the kicks on 1, 17, 33, both on 49; the MIDI notes (36, 38) with
                                       * them */
    par[0][TP_ENGINE] = EG_DRUMLINE;
    par[0][TP_CHAN] = 1;
    S.send_notes = 1;
    note(0, 0, 1, 100);
    note(0, 0, 3, 100);
    dlen(3, 12);
    CHECK(drum_len(P.lane, 0, 0, 2) == 12 && drum_len(P.lane, 0, 0, 0) == 0);
    start();
    run(49 * L16 - 200);
    HITS(3, 0, 12, 24, 36, 48);
    HITS(1, 0, 16, 32, 48);
    {
        int k36 = 0, k38 = 0;
        for (int i = 0; i < nev; i++)
            if (ev[i].kind == E_MIDI && ev[i].a == 0x90) {
                const int six = (int)((ev[i].t + L16 / 2) / L16);
                k36 += ev[i].b == 36 && six % 16 == 0;
                k38 += ev[i].b == 38 && six % 12 == 0;
            }
        CHECK(k36 == 4 && k38 == 5 && midi_n(0x90) == 9);
    }
    kit16();                          /* the hat 12 steps, the kick the pattern's */
    dlen(3, 12);
    start();
    run(48 * L16 - 200);
    HITS(3, 0, 12, 24, 36);
    HITS(1, 0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44);
    kit16();                          /* the user's: the kick set to 16, the pattern made 17: the kick stays at 16 and the hat
                                       * (the pattern's) comes round after 17 */
    dlen(1, 16);
    tp_len_set(&P.pat[0][0], 17);
    start();
    run(34 * L16 - 200);
    HITS(1, 0, 4, 8, 12, 16, 20, 24, 28, 32);
    HITS(3, 0, 17);
    kit16();                          /* longer than the pattern: the pattern's, and its own again when that is longer */
    dlen(3, 16);
    tp_len_set(&P.pat[0][0], 8);
    start();
    run(16 * L16 - 200);
    HITS(3, 0, 8);
    tp_len_set(&P.pat[0][0], 32);     /* (while it plays: on from where it is) */
    run(34 * L16);
    HITS(3, 0, 8, 16, 32, 48);
    kit16();                          /* PAT LEN 256: a fixed 254 wraps, a PAT drum plays steps 255 and 256 */
    tp_len_set(&P.pat[0][0], 256);
    note(0, 254, 1, 100);
    note(0, 255, 1, 100);
    note(0, 254, 3, 100);
    note(0, 255, 3, 100);
    dlen(3, 254);
    S.bpm = 300.0f;                   /* (a quicker run: a sixteenth 2,205 samples) */
    start();
    run(258u * 2205u);
    {
        int k = 0, h = 0, h0 = 0;
        for (int i = 0; i < nev; i++)
            if (ev[i].kind == E_DRUM && ev[i].a == 0 && ev[i].t > 250u * 2205u)
                k++;                  /* the kick's 255, 256 and step 1 again */
            else if (ev[i].kind == E_DRUM && ev[i].a == 2) {
                h++;
                h0 += ev[i].t > 253u * 2205u && ev[i].t < 255u * 2205u;   /* the hat's wrap: its step 1 at 255 */
            }
        CHECK(k == 3 && h == 2 && h0 == 1);
    }
    kit16();                          /* its chance 1:2 by its own passes, its velocity and pitch those of its step */
    dlen(3, 6);
    P.hit[0].cond = COND_AB;          /* 1:2 */
    P.lane[lane_alloc(P.lane, 0, 0, LANE_HIT0 + 2, 0)].val[0] = 0;
    P.lane[lane_alloc(P.lane, 0, 0, LANE_VEL0 + 2, 0)].val[0] = 33;
    P.lane[lane_alloc(P.lane, 0, 0, LANE_TUNE0 + 2, 0)].val[0] = TUNE_0 + 5;
    start();
    run(36 * L16 - 200);
    HITS(3, 0, 12, 24);
    for (int i = 0; i < nev; i++)
        if (ev[i].kind == E_DRUM && ev[i].a == 2)
            CHECK(ev[i].b == 33 && ev[i].c == 5);
    kit16();                          /* a lock on its key goes with it (both banks); one on the kick's key and a shared one
                                       * with the pattern */
    dlen(3, 6);
    P.lane[lane_alloc(P.lane, 0, 0, TP_DRUM(2, DP_DECAY), 0)].val[0] = 99;
    P.lane[lane_alloc(P.lane, 0, 0, TP_DRUMX(2, 0), 0)].val[0] = 98;
    P.lane[lane_alloc(P.lane, 0, 0, TP_DRUM(0, DP_DECAY), 0)].val[0] = 11;
    P.lane[lane_alloc(P.lane, 0, 0, TP_LEVEL, 0)].val[0] = 12;
    note(0, 3, 3, 100);
    start();
    run(16 * L16 - 200);
    {
        int at[8], n = lock_at(TP_DRUM(2, DP_DECAY), 99, at, 8), x[8], nx = lock_at(TP_DRUMX(2, 0), 98, x, 8), k[8];
        CHECK(n == 3 && at[0] == 0 && at[1] == 6 && at[2] == 12);
        CHECK(nx == 3 && x[0] == 0 && x[1] == 6 && x[2] == 12);
        CHECK(lock_at(TP_DRUM(0, DP_DECAY), 11, k, 8) == 1 && k[0] == 0);
        CHECK(lock_at(TP_LEVEL, 12, k, 8) == 1 && k[0] == 0);
    }
    kit16();                          /* ratchets: its own step's, each at its velocity */
    dlen(3, 6);
    P.hit[0].comp = SC_MULTIPLY;
    P.hit[0].cval = 1;                /* two */
    P.lane[lane_alloc(P.lane, 0, 0, LANE_HIT0 + 2, 0)].val[0] = 0;
    P.lane[lane_alloc(P.lane, 0, 0, LANE_VEL0 + 2, 0)].val[0] = 33;
    start();
    run(12 * L16 - 200);
    {
        int n = 0;
        for (int i = 0; i < nev; i++)
            if (ev[i].kind == E_DRUM && ev[i].a == 2) {
                CHECK(ev[i].b == 33);
                n++;
            }
        CHECK(n == 4);
    }
    kit16();                          /* a throw's loop let go: where it would have been */
    dlen(3, 12);
    start();
    run(2 * L16 + 100);
    seq_punch_key(&S, PX_STUTTER, 1, -1);
    run(5 * L16);
    seq_punch_key(&S, PX_STUTTER, 0, -1);
    nev = 0;
    run(40 * L16);
    HITS(3, 12, 24, 36);
    kit16();                          /* from bar 2 on: each where it would be there */
    tp_len_set(&P.pat[0][0], 32);
    dlen(3, 12);
    now = 0;
    seq_start_at(&S, 0, 16);
    seq_advance(&S, 0, &sink);
    run(24 * L16 - 200);
    HITS(3, 8, 20);
    kit16();                          /* a jump (to step 9 on step 5): the hat counts the steps the pattern goes, as its
                                       * playhead does */
    dlen(3, 12);
    st(0, 4)->comp = SC_JUMP;
    st(0, 4)->cval = 2;               /* (beat 3: step 9) */
    start();
    run(24 * L16 - 200);
    HITS(3, 0, 9, 18);                /* (steps 1-5 then 9-16: 13 played a pass, 16 counted; the hat's 12th count at
                                       * elapsed 9, its 24th at 18) */
    {                                 /* weaving: the woven step is the pattern's, every drum with it -- the same hits
                                       * with the hat 12 as with it on PAT */
        int g[2][32], n[2];
        for (int own = 0; own < 2; own++) {
            kit16();
            if (own)
                dlen(3, 12);
            for (int i = 0; i < 16; i += 2)
                note(1, i, 60, 100);  /* (woven with track 2's eighths) */
            S.wv_from[0] = 2;
            S.wv_pat[0] = 0;
            S.wv_rule[0] = 0;
            S.wv_live = 1u;
            start();
            run(33 * L16 - 200);
            n[own] = hit_steps(3, g[own], 32);
        }
        CHECK(n[0] == n[1] && n[0] > 0);
        for (int i = 0; i < n[0]; i++)
            CHECK(g[0][i] == g[1][i]);
    }
    kit16();                          /* recorded live: onto the step of its own that plays then; its key's motion too,
                                       * the kick's and a shared one on the pattern's */
    dlen(3, 12);
    start();
    run(16 * L16 + 200);
    seq_rec(&S, 1);
    seq_key(&S, 0, 3, 1, 100);        /* step 17 of the sound: its step 5 */
    rec_knob(0, TP_DRUM(2, DP_DECAY), 55);
    rec_knob(0, TP_DRUMX(2, 1), 56);
    rec_knob(0, TP_DRUM(0, DP_DECAY), 57);
    rec_knob(0, TP_LEVEL, 58);
    run(L16);
    seq_key(&S, 0, 3, 0, 0);
    seq_rec(&S, 0);
    CHECK(kit_has(st(0, 4), 3) && !kit_has(st(0, 16), 3));
    CHECK(kit_mask(st(0, 0)) == 5u && kit_mask(st(0, 1)) == 0);
    CHECK(lane_val(P.lane, NLANE, 0, 0, TP_DRUM(2, DP_DECAY), 4) == 55 && lane_val(P.lane, NLANE, 0, 0, TP_DRUMX(2, 1), 4) == 56);
    CHECK(lane_val(P.lane, NLANE, 0, 0, TP_DRUM(0, DP_DECAY), 0) == 57 && lane_val(P.lane, NLANE, 0, 0, TP_LEVEL, 0) == 58);
    CHECK(lane_val(P.lane, NLANE, 0, 0, TP_DRUM(2, DP_DECAY), 0) == LOCK_NONE);
    nev = 0;                          /* played: the hat at its step 5 (elapsed 28, 40), its motion with it */
    run_to(41 * L16 - 200);
    {
        int g[16], n = hit_steps(3, g, 16), at[8];
        CHECK(n == 4 && g[0] == 24 && g[1] == 28 && g[2] == 36 && g[3] == 40);
        CHECK(lock_at(TP_DRUM(2, DP_DECAY), 55, at, 8) == 2 && at[0] == 28 && at[1] == 40);
    }
    kit16();                          /* an early hat across its wrap (just before elapsed 24, its 13th: its step 1) lands
                                       * on its step 1, sounds once, and again a round later */
    kit_set(st(0, 0), 1u);            /* (the kicks alone) */
    dlen(3, 12);
    start();
    run(24 * L16 - L16 * 3 / 10);
    seq_rec(&S, 1);
    nev = 0;
    seq_key(&S, 0, 3, 1, 100);
    run(L16 / 10);
    seq_key(&S, 0, 3, 0, 0);
    seq_rec(&S, 0);
    CHECK(kit_mask(st(0, 0)) == 5u && kit_mask(st(0, 8)) == 1u);
    run(L16);
    {
        int g[16];
        CHECK(hit_steps(3, g, 16) == 1);  /* the key's own, not again at 24 */
    }
    run_to(37 * L16 - 200);
    {
        int g[16], n = hit_steps(3, g, 16);
        CHECK(n == 2 && g[1] == 36);
    }
    kit16();                          /* the look-ahead (engine.c: the sequencer a block ahead of the sound): a key just
                                       * after elapsed 24 fired, but before it sounded, is the step before's -- the hat's
                                       * 12 (its 23rd), its motion with it; the kick's motion on the pattern's 8 */
    kit_set(st(0, 0), 1u);
    dlen(3, 12);
    start();
    run(24 * L16 + 100);
    S.ahead = 4000u << 8;
    seq_rec(&S, 1);
    seq_key(&S, 0, 3, 1, 100);
    seq_advance(&S, 0, &sink);        /* (the key in, no time on) */
    rec_knob(0, TP_DRUM(2, DP_DECAY), 44);
    rec_knob(0, TP_DRUM(0, DP_DECAY), 45);
    seq_key(&S, 0, 3, 0, 0);
    seq_advance(&S, 0, &sink);
    seq_rec(&S, 0);
    S.ahead = 0;
    CHECK(kit_mask(st(0, 11)) == 4u && kit_mask(st(0, 7)) == 0 && kit_mask(st(0, 8)) == 1u);
    CHECK(lane_val(P.lane, NLANE, 0, 0, TP_DRUM(2, DP_DECAY), 11) == 44 && lane_val(P.lane, NLANE, 0, 0, TP_DRUM(0, DP_DECAY), 7) == 45);
    kit16();                          /* REPLACE (the plan's): kicks on 1 and 5, a hat on 1, the hat 12; an early hat just
                                       * before elapsed 17 (its step 5). The old kick at 1 clears, the hat at 1 and the
                                       * kick at 5 stay, the new hat at 5 too; at 21 the kick at 5 clears, the hat stays */
    kit_set(st(0, 0), 5u);
    kit_set(st(0, 4), 1u);
    kit_set(st(0, 8), 0);
    kit_set(st(0, 12), 0);
    dlen(3, 12);
    S.rec_replace = 1;
    S.rec_target = 0;
    start();
    run(16 * L16 - L16 * 3 / 10);
    seq_rec(&S, 1);
    seq_key(&S, 0, 3, 1, 100);
    run(L16 / 10);
    seq_key(&S, 0, 3, 0, 0);
    run_to(16 * L16 + L16 / 2);
    CHECK(kit_mask(st(0, 0)) == 4u && kit_mask(st(0, 4)) == 5u);
    run_to(20 * L16 + L16 / 2);
    CHECK(kit_mask(st(0, 0)) == 4u && kit_mask(st(0, 4)) == 4u);
    seq_rec(&S, 0);
    kit16();                          /* overdub, the same: every old hit stays */
    kit_set(st(0, 0), 5u);
    kit_set(st(0, 4), 1u);
    kit_set(st(0, 8), 0);
    kit_set(st(0, 12), 0);
    dlen(3, 12);
    S.rec_replace = 0;
    S.rec_target = 0;
    start();
    run(16 * L16 - L16 * 3 / 10);
    seq_rec(&S, 1);
    seq_key(&S, 0, 3, 1, 100);
    run(L16 / 10);
    seq_key(&S, 0, 3, 0, 0);
    run_to(20 * L16 + L16 / 2);
    CHECK(kit_mask(st(0, 0)) == 5u && kit_mask(st(0, 4)) == 5u);
    seq_rec(&S, 0);
    printf("ok %s\n", cur);
}

static void t_ext_clock(void)
{
    int i;
    cur = "ext-clock";
    reset();
    seq_ext_clock(&S);                /* internal (and send): a clock in is not followed */
    seq_advance(&S, 64, &sink);
    CHECK(S.ext == 0 && S.ext_pending == 0);
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    seq_ext_clock(&S);
    start();
    CHECK(S.ext == 1 && count(E_ON, 0) == 1 && on_n(0)->t == 0);
    for (i = 0; i < 12; i++) {        /* 24 ppqn at 100 BPM: a tick every 1102.5 samples */
        run(1102);
        seq_ext_clock(&S);
        seq_advance(&S, 0, &sink);
    }
    /* the step plays on the sixteenth, not on a tick: the first tick snapped a boundary to itself, and the loop pulls
     * the next sixteenth in from there -- 916.9 samples a tick in the estimate's 120 BPM sixteenth, four steers before
     * it is due -- so the step fires at 5,510: before the sixth tick (6,612), which is exactly where the ticks arming
     * the step had put it. The gap is 5,510 against that 6,612 */
    CHECK(count(E_ON, 0) == 2 && on_n(1)->a == 62 && on_n(1)->t > 1102u && on_n(1)->t < 6u * 1102u - SEQ_NEAR_T);
    CHECK(seq_tempo(&S) > 95.0f && seq_tempo(&S) < 105.0f);
    run(SEQ_FS);                      /* the clock stops: internal again after half a second */
    CHECK(S.ext == 0 && count(E_STEP, 0) >= 3 && nth(E_STEP, 0, 2)->a == 2);
    seq_ext_clock(&S);                /* following, then set to send: its own tempo at once */
    seq_advance(&S, 64, &sink);
    CHECK(S.ext == 1);
    S.clock = SEQ_CLK_SEND;
    seq_advance(&S, 64, &sink);
    CHECK(S.ext == 0);
    printf("ok %s\n", cur);
}

/* under a clock in (a tick every 1102 samples: 100 BPM) a step nudged -6 plays 6/24 of its step before its grid, as on
 * the internal clock: the ticks steer the sixteenth's countdown, so the early offset is heard (before: the ticks armed
 * the step, an early nudge was lost, and the step played on its tick). Track 1's same pattern, un-nudged, is the grid */
static void t_ext_early(void)
{
    uint32_t L;
    int i, k;
    cur = "ext-early";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    for (i = 0; i < 16; i++) {
        note(0, i, 60, 100);
        note(1, i, 67, 100);
        st(0, i)->nudge = -6;         /* 6/24 of the step early: 1,653 of a sixteenth at 100 BPM */
    }
    seq_ext_clock(&S);
    start();
    for (i = 0; i < 96; i++) {        /* 16 sixteenths: the loop locked long before */
        run(1102);
        seq_ext_clock(&S);
        seq_advance(&S, 0, &sink);
    }
    CHECK(S.ext == 1 && S.ext_lock == 2);
    L = seq_step_q8(&S, 0);
    CHECK(L / 256u > 6000u && L / 256u < 7200u);   /* (the fed sixteenth is 6 x 1102 samples) */
    CHECK(count(E_ON, 0) >= 12 && count(E_ON, 1) >= 12);
    for (k = 4; k < 12; k++) {        /* (past the lock) */
        uint32_t t0 = on_n(k)->t, t1 = nth(E_ON, 1, k)->t, want = t1 - L / 4u / 256u;
        if (!near(t0, want, SEQ_NEAR_T))
            printf("  step %d: the nudged note at %u, the grid's at %u (%u before it)\n", k, t0, t1, L / 4u / 256u);
        CHECK(near(t0, want, SEQ_NEAR_T));
    }
    printf("ok %s\n", cur);
}

/* the clock in hands over to the clock out on the clock's grid: the switch keeps the sixteenth in progress (before:
 * six_to_next was NEVER there, the hand-over re-armed it at 0 and a spurious sixteenth ran off the clock's grid), leaves
 * the stored tempo alone (the project's, as a save after the clock gone stores it), and the clock out takes its phase on
 * the next downbeat -- one pulse per four position ticks from there, nothing before it. The feed is 120 BPM (919, 919,
 * 919, 918 apart) like the stored tempo, so the pulses are its sixths throughout */
static void t_ext_handover(void)
{
    static const uint32_t D[4] = {919, 919, 919, 918};
    uint32_t tick = 919u, six_n0, step0, n = 0, i, prev = 0;
    cur = "ext-handover";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    note(0, 0, 60, 100);
    seq_ext_clock(&S);
    start();
    for (i = 0; i < 40; i++) {        /* (six sixteenths and four ticks: mid-sixteenth when the switch comes) */
        run(tick - now);
        seq_ext_clock(&S);
        seq_advance(&S, 0, &sink);
        tick += D[i & 3];
    }
    CHECK(S.ext == 1 && S.ext_lock == 2);
    six_n0 = S.six_n;
    step0 = S.step_tick;
    S.clock = SEQ_CLK_SEND;
    seq_advance(&S, 256, &sink);
    CHECK(S.six_n == six_n0 && S.step_tick == step0);   /* no sixteenth off the clock's grid */
    CHECK(S.ext == 0 && S.bpm == 120.0f);               /* (the stored tempo, untouched) */
    CHECK(S.six_to_next > 0u && S.six_to_next < 4u * 918u * 256u);   /* (live: the countdown went on) */
    run_blocks(4u * L16);                               /* two more sixteenths of pulses */
    for (i = 0, n = 0; i < (uint32_t)nev; i++) {
        if (ev[i].kind != E_MIDI || ev[i].a != 0xF8 || ev[i].t < now - 4u * L16)
            continue;
        if (!n)                                          /* (the downbeat the clock out waits for) */
            prev = ev[i].t;
        else {                                           /* each pulse at its own position: a sixth of the sixteenth */
            uint32_t want = prev + (uint32_t)((uint64_t)n * seq_step_q8(&S, 0) / 6u / 256u);
            if (!near(ev[i].t, want, 256u + SEQ_NEAR_T))
                printf("  tick %u at %u, want %u\n", n, ev[i].t, want);
            CHECK(near(ev[i].t, want, 256u + SEQ_NEAR_T));   /* (a block's granularity: seq_until_event) */
        }
        n++;
    }
    CHECK(n >= 12u);
    printf("ok %s\n", cur);
}

/* the clock in's tempo, ticks seen at the start of 256-sample blocks (as the FM-1 sees them): steady at 89 BPM (it
 * swung 88-90, and the delay bent with it), then 120 followed */
static void t_ext_tempo(void)
{
    double at = 0.0, now = 0.0;
    float lo = 999.0f, hi = 0.0f;
    int b;
    cur = "ext-tempo";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    start();
    for (b = 0; b < 40 * 44100 / 256; b++) {          /* 40 s */
        double tick = 44100.0 * 60.0 / ((now < 30 * 44100.0 ? 89.0 : 120.0) * 24.0);
        now += 256.0;
        while (at <= now) {
            seq_ext_clock(&S);
            at += tick;
        }
        seq_advance(&S, 256, &sink);
        if (now > 5 * 44100.0 && now < 30 * 44100.0) {
            float t = seq_tempo(&S);
            lo = t < lo ? t : lo;
            hi = t > hi ? t : hi;
        }
    }
    CHECK(S.ext == 1 && lo == hi && lo > 88.7f && lo < 89.3f);
    CHECK(seq_tempo(&S) > 119.6f && seq_tempo(&S) < 120.4f);
    printf("ok %s\n", cur);
}

/* two clocks in at once (USB's and the TRS jack's, both at 120): the first is followed alone (they added up to 240,
 * 2026-12-13); the other's transport is not heard meanwhile, and it takes over half a second after the first stops */
static void t_ext_two(void)
{
    uint32_t a = 0, b = 300, end;
    cur = "ext-two-clocks";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    CHECK(seq_ext_from(&S, 1, 0));    /* no clock yet: a Start from either port is heard */
    CHECK(seq_ext_from(&S, 0, 0));
    start();
    /* Both clocks can arrive in one drain, before seq_advance sets ext. */
    CHECK(seq_ext_from(&S, 1, 1));
    seq_ext_clock(&S);
    CHECK(!seq_ext_from(&S, 0, 1) && !seq_ext_from(&S, 0, 0));
    seq_advance(&S, 0, &sink);
    a += 919;
    for (int part = 0; part < 2; part++) {
        for (end = now + 4u * SEQ_FS; now < end; ) {
            uint32_t nx = a < b ? a : b;
            if (nx > now)
                run(nx - now);
            if (nx == a) {
                if (part == 0 && seq_ext_from(&S, 1, 1))
                    seq_ext_clock(&S);
                a += 919;
            } else {
                if (seq_ext_from(&S, 0, 1))
                    seq_ext_clock(&S);
                b += 919;
            }
            seq_advance(&S, 0, &sink);
        }
        CHECK(seq_tempo(&S) > 119.0f && seq_tempo(&S) < 121.0f);
        CHECK(seq_ext_from(&S, part == 0, 0) && !seq_ext_from(&S, part == 1, 0));
    }
    CHECK(count(E_STEP, 0) >= 62 && count(E_STEP, 0) <= 68);      /* 8 s of sixteenths at 120: 64 */
    printf("ok %s\n", cur);
}

/* the step sequence as the log reads it: each step of track 0 carries a note of its own (60 + step, the patterns these
 * tests build), so a repeat, a gap or a step out of order shows as a note that is not next. Returns the length of the
 * run that matched; a test against count(E_ON, 0) makes the whole log it */
static int steps_in_order(void)
{
    int i, n = 0;
    for (i = 0; i < nev; i++) {
        if (ev[i].kind != E_ON || ev[i].trk != 0)
            continue;
        if (ev[i].a != 60 + n % 16) {
            printf("  note %d (step %d) at %u is %d, want %d\n", n, n % 16, ev[i].t, ev[i].a, 60 + n % 16);
            return n;
        }
        n++;
    }
    return n;
}

/* the clock in's jitter, and the loop averaging it instead of handing it to every step: 4,000 ticks at 1,102 samples
 * (100 BPM's 1,102.5, fed whole: 6,612 a sixteenth), each seen at the start of the block it falls in. After the lock
 * every sixteenth a 1x track's step fires on is within a block of the fed grid shifted by the feed's mean observation
 * delay (a block's half, 128: the loop settles on the grid it is shown, not the ideal one), the intervals between them
 * are steady (each within half a block of their mean: the feed's own quantisation alone swings them 44 up and 212 down),
 * and no tick snapped. The oracle is the fed tick positions -- feed_err mirrors at_tick to read the phase error
 * ext_steer's own branch judges */
static void t_ext_jitter(void)
{
    const uint32_t tick = 1102u, ntick = 4000u, n16 = ntick / 6u, j0 = 40u;   /* (the lock: 40 sixteenths, 240
                                                                            * ticks, and on) */
    uint32_t j, dsum = 0, nd = 0, delay, isum = 0, imean, iv, dv, worst = 0;
    cur = "ext-jitter";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    S.ext_bpm = 100.0f;                   /* the loop's seed: the master's tempo */
    for (j = 0; j < 16; j++)
        note(0, j, 60 + (int)j, 100);      /* a step a sixteenth: the sixteenth boundaries themselves */
    seq_ext_clock(&S);                    /* the clock's first tick and PLAY in one block (as t_ext_clock): the loop
                                           * re-seeds on the sixteenth the start fires, with no error in it */
    start();
    sp_begin(0.0);                        /* (the song's place through it all: steered, never snapped) */
    feed_set(tick << 8);
    feed_to(ntick * tick);
    sp_on = 0;
    printf("  the song's place: %d stretches, %d rounds, a tick's step %.2e at most (%.2e allowed), %d snaps\n",
           sp_looks, sp_wraps, sp_worst_tick, 8192.0 / (6.0 * 1102.0 * 256.0) + 1e-5, sp_snaps);
    CHECK(sp_snaps == 0 && sp_wraps >= 1 && sp_worst_tick > 0.0);
    for (j = 200u; j < ntick; j++) {      /* a tick's own position in its block, from the fed lattice */
        dsum += (uint32_t)((uint64_t)j * tick % 256u);
        nd++;
    }
    delay = (dsum + nd / 2u) / nd;
    CHECK(feed_snaps == 0 && on_n((int)n16) != 0);
    for (j = j0; j <= n16; j++) {         /* placement: the fed grid, less the feed's mean observation delay, within
                                           * a block (256: the feed's own quantisation is +-128 about the mean) */
        uint32_t ideal = 6u * j * tick;
        if (!near(on_n((int)j)->t, ideal - delay, 256u)) {
            printf("  step %u at %u, the fed grid's %u less %u\n", j, on_n((int)j)->t, ideal, delay);
            CHECK(near(on_n((int)j)->t, ideal - delay, 256u));
        }
    }
    for (j = j0; j < n16; j++)
        isum += on_n((int)j + 1)->t - on_n((int)j)->t;
    imean = isum / (n16 - j0);
    for (j = j0; j < n16; j++) {
        iv = on_n((int)j + 1)->t - on_n((int)j)->t;
        dv = iv > imean ? iv - imean : imean - iv;
        worst = dv > worst ? dv : worst;
    }
    printf("  mean delay %u, sixteenths %u mean, %u off at worst, %d snaps\n", delay, imean, worst, feed_snaps);
    CHECK(worst <= 128u);
    printf("ok %s\n", cur);
}

/* the master 0.3 % off the tempo the loop was seeded with (100.3 BPM against ext_bpm's 100): the frequency path carries
 * it, so there is no standing phase error -- the ticks' mean error under 2 samples over a thousand locked ones -- and
 * nothing snaps. A first-order loop would sit 0.3 % of a sixteenth (20 samples) out; a measure the ticks' own times
 * give (feed_e is the error ext_steer sees at each) */
static void t_ext_offset(void)
{
    const uint32_t ntick = 1400u, k0 = 200u;
    int32_t esum = 0;
    uint32_t k, nd = 0;
    cur = "ext-offset";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    S.ext_bpm = 100.0f;                   /* (the seed: 100 BPM's sixteenth; the master is 100.3) */
    note(0, 0, 60, 100);
    seq_ext_clock(&S);
    start();
    sp_begin(0.0);
    feed_set((uint32_t)(44100.0 * 60.0 / (100.3 * 24.0) * 256.0 + 0.5));   /* (100.3 BPM's tick: 1,099.2 samples) */
    for (k = 0; k < ntick; k++) {
        feed_one();
        if ((uint32_t)feed_n >= k0) {
            esum += feed_e;
            nd++;
        }
    }
    sp_on = 0;
    printf("  the song's place: a tick's step %.2e at most, %d snaps\n", sp_worst_tick, sp_snaps);
    CHECK(sp_snaps == 0 && sp_looks > 1000);
    printf("  mean phase error %ld Q8 over %u ticks (%.2f samples), %d snaps\n", (long)esum / (long)nd, nd,
           (double)esum / (double)nd / 256.0, feed_snaps);
    CHECK(feed_snaps == 0 && nd > 1000u);
    CHECK(esum / (int32_t)nd > -(2 << 8) && esum / (int32_t)nd < (2 << 8));
    printf("ok %s\n", cur);
}

/* a tempo ramp on the master: 100 -> 110 BPM over 8 bars (128 sixteenths), the tick's period falling a share of it at
 * every tick. A type-2 loop holds no standing phase error on a tempo but lags one on a ramp; at this rate the lag stays
 * under a block, so nothing snaps, every step fires once and in order, and the last intervals are the ramp's end tempo
 * (110 BPM's 1,002 samples a tick), read off the fed lattice */
static void t_ext_ramp(void)
{
    const uint32_t n16 = 128u, ntk = 6u * n16;
    uint32_t k, j, iv;
    cur = "ext-ramp";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    S.ext_bpm = 100.0f;
    for (j = 0; j < 16; j++)
        note(0, j, 60 + (int)j, 100);
    seq_ext_clock(&S);
    start();
    feed_per = (uint32_t)(44100.0 * 60.0 / (110.0 * 24.0) * 256.0 + 0.5);
    feed_set(feed_per);                   /* (the lattice is the ramp's: each tick its own period on) */
    feed_t = now << 8;
    sp_begin(0.0);
    for (k = 1; k <= ntk + 6u; k++) {     /* (the ramp, then a sixteenth more at its end tempo) */
        double bpm = k <= ntk ? 100.0 + 10.0 * (double)k / (double)ntk : 110.0;
        feed_t += (uint32_t)(44100.0 * 60.0 / (bpm * 24.0) * 256.0 + 0.5);
        run_to((feed_t >> 8) & ~255u);
        feed_tick();
    }
    printf("  %d notes over %u ticks, %d snaps\n", count(E_ON, 0), feed_n, feed_snaps);
    CHECK(feed_snaps == 0);
    CHECK((uint32_t)steps_in_order() == (uint32_t)count(E_ON, 0));
    CHECK(count(E_ON, 0) >= 86);                /* (the sixteenths the lattice completes: 66 at 100 BPM, 20 at 140: a
                                                 * lost tail step would pass the in-order check alone) */
    CHECK(count(E_ON, 0) >= (int)n16 - 1);
    iv = on_n(count(E_ON, 0) - 1)->t - on_n(count(E_ON, 0) - 2)->t;
    printf("  last sixteenth %u, the end tempo's 6 x %u\n", iv, (feed_per >> 8));
    CHECK(near(iv, 6u * (feed_per >> 8), 256u));
    run(256u);                            /* (a stretch after the last tick: its step looked at) */
    sp_on = 0;
    printf("  the song's place: a tick's step %.2e at most, %d snaps\n", sp_worst_tick, sp_snaps);
    CHECK(sp_snaps == 0 && sp_looks > 700);
    printf("ok %s\n", cur);
}

/* a tempo jump on the master: 100 -> 140 BPM at once (the tick 1,102 -> 787 samples). The first tick of the new tempo
 * is 315 samples early against the loop's map -- over a block -- so it snaps, and the sixteenths before it, locked, do
 * not. The ticks go on snapping while the error stays over a block, for a beat and a little: a snap's sixteenth is
 * ext_bpm's, and a 40 % jump only reaches ext_bpm at the next beat (ext_tempo's 3 % rule there). So the oracle is: the
 * snapping starts at the jump and stops within two beats (18 snaps, the last 31 ticks after the jump), no step fires
 * twice or goes missing, and the steps are on the fed grid again within a beat or two -- up to 2,056 samples (47 ms, a
 * third of a sixteenth at 140 BPM) late at the second sixteenth after the jump, within a block from the tenth (note 76,
 * 57 samples). The plan's "exactly one snap" is what this restates: a snap cannot carry a 40 % jump, and the two ways to
 * seed the frequency at the snap are no better -- the interval just seen is 3 blocks at 140 BPM, so 30 % out (22 snaps,
 * 1,910 samples), and the last six intervals summed 5 % out (6 snaps, 1,605 samples), which is new loop state and a
 * later stage's if the jump is ever wanted faster. 87 notes either way */
static void t_ext_jump(void)
{
    const uint32_t tick = 1102u, ntick = 400u;
    int before;
    uint32_t j, jumps, worst = 0, worstj = 0, late = 0;
    cur = "ext-jump";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    S.ext_bpm = 100.0f;
    for (j = 0; j < 16; j++)
        note(0, j, 60 + (int)j, 100);
    seq_ext_clock(&S);
    start();
    sp_begin(0.0);                        /* (the song's place: steered, then snapped at the jump, each snap a step of
                                           * the error it corrects) */
    feed_set(tick << 8);
    feed_to(ntick * tick);
    CHECK(feed_snaps == 0);               /* (the lock, and 200 ticks after it) */
    before = feed_snaps;
    feed_per = (uint32_t)(44100.0 * 60.0 / (140.0 * 24.0) * 256.0 + 0.5);   /* (787.5 samples a tick) */
    for (j = 0; j < 120u; j++)            /* (twenty sixteenths at the new tempo) */
        feed_one();
    jumps = (uint32_t)(feed_snaps - before);
    for (j = 60; j < 86u; j++) {          /* the steps against the fed grid, less the feed's mean delay (127; the
                                           * lattice's own at tick 402 is 124, inside the bounds below) */
        double ideal = j <= 66u ? (double)(6u * j * tick)
                                : (double)(ntick * tick) + 787.5 * (double)(6u * j - ntick);
        long dv = (long)on_n((int)j)->t - (long)(ideal - 127.0);
        if (j >= 76u && (uint32_t)labs(dv) > late)
            late = (uint32_t)labs(dv);
        if ((uint32_t)labs(dv) > worst) {
            worst = (uint32_t)labs(dv);
            worstj = j;
        }
    }
    printf("  %u snaps at the jump, the last %d ticks after it; worst step %u off the fed grid at note %u, %u from "
           "note 76\n", jumps, feed_snap_at - (int)ntick, worst, worstj, late);
    CHECK(jumps >= 1u);
    CHECK(feed_snap_at - (int)ntick <= 48);     /* (two beats: ext_bpm is the only estimate not one block's noise) */
    CHECK(worst <= 4725u / 2u);                 /* (half a sixteenth at 140 BPM: the jump is taken, not lost) */
    CHECK(late <= 256u);                        /* (back on the fed grid: a block, from the tenth sixteenth) */
    CHECK((uint32_t)steps_in_order() == (uint32_t)count(E_ON, 0));
    CHECK(count(E_ON, 0) >= 86);                /* (the sixteenths the lattice completes: 66 at 100 BPM, 20 at 140: a
                                                 * lost tail step would pass the in-order check alone) */
    run(256u);                            /* (a stretch after the last tick: its step looked at) */
    sp_on = 0;
    printf("  the song's place: %d snaps stepped it (each the error it corrects), a steering tick's step %.2e at "
           "most\n", sp_snaps, sp_worst_tick);
    CHECK(sp_snaps == feed_snaps && sp_snaps >= 1);
    printf("ok %s\n", cur);
}

/* a stop and a continue under the clock in: no ticks while it is stopped (the master stopped too, and 0.25 s is inside
 * seq_advance's 0.5 s timeout, so the clock in is still the one in force), then Continue and the ticks again. The first
 * tick back re-seeds the loop on the sixteenth the Continue fired, a sixteenth's worth away: one snap. The steps go on
 * in order, none twice */
static void t_ext_continue(void)
{
    const uint32_t tick = 1102u, ntick = 300u;
    int before;
    uint32_t j, snaps;
    cur = "ext-continue";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    S.ext_bpm = 100.0f;
    for (j = 0; j < 16; j++)
        note(0, j, 60 + (int)j, 100);
    seq_ext_clock(&S);
    start();
    feed_set(tick << 8);
    feed_to(ntick * tick);
    CHECK(S.ext == 1 && feed_snaps == 0);
    stop();
    CHECK(!S.playing);
    run_blocks(SEQ_FS / 4u);              /* 0.25 s stopped and silent */
    CHECK(S.ext == 1);
    seq_continue(&S);
    seq_advance(&S, 0, &sink);
    CHECK(S.playing);
    before = feed_snaps;
    feed_set(tick << 8);                  /* (the master's clock picks up a period after the Continue) */
    feed_to(now + 40u * tick);            /* (forty ticks: six sixteenths and more) */
    snaps = (uint32_t)(feed_snaps - before);
    printf("  %u snaps at the continue, %d notes\n", snaps, count(E_ON, 0));
    CHECK(snaps == 1);
    CHECK((uint32_t)steps_in_order() == (uint32_t)count(E_ON, 0));
    CHECK(count(E_ON, 0) >= 56);                /* (the ticks' sixteenths: 300 before the stop, 40 after it: 50 and
                                                 * 6; a lost tail step would pass the in-order check alone) */
    printf("ok %s\n", cur);
}

/* the clock dropping out: the ticks stop for 0.6 s (past seq_advance's 0.5 s timeout) and the sequencer goes internal
 * without writing the stored tempo -- the project's 100 is what the readout and the steps are, not the master's 120.
 * The sixteenth in progress keeps the loop's samples; the ones after it are the stored tempo's 6,615, the grid the
 * steps keep. No two notes or hits in one sample, across the dropout too: a step re-armed twice would double one */
static void t_ext_dropout(void)
{
    const uint32_t tick = 919u, ntick = 400u;   /* (the master at 120 BPM: 918.75 samples a tick) */
    uint32_t t0, j, n0, iv;
    int i;
    cur = "ext-dropout";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    S.bpm = 100.0f;                       /* the project's tempo: a clock in never writes it */
    S.ext_bpm = 100.0f;                   /* (the seed the master has to move: the estimate must reach 120) */
    for (j = 0; j < 16; j++)
        note(0, j, 60, 100);
    seq_ext_clock(&S);
    start();
    feed_set(tick << 8);
    feed_to(ntick * tick);
    CHECK(S.ext == 1 && S.ext_bpm > 119.5f && S.ext_bpm < 120.5f);
    t0 = now;
    run_to(t0 + 26460u);                  /* 0.6 s without a tick */
    CHECK(S.ext == 0);
    CHECK(S.bpm == 100.0f && seq_tempo(&S) == 100.0f);
    n0 = (uint32_t)count(E_ON, 0);
    run_to(t0 + 26460u + 4u * 6615u);     /* four sixteenths at the stored tempo (100 BPM's 6,615) */
    for (j = 0; j < (uint32_t)nev; j++) { /* no two notes in one sample (the fixture has no kit) */
        if (ev[j].kind != E_ON)
            continue;
        for (i = (int)j - 1; i >= 0 && ev[i].t == ev[j].t; i--)
            if (ev[i].kind == ev[j].kind && ev[i].trk == ev[j].trk) {
                printf("  two at %u on track %d\n", ev[j].t, ev[j].trk);
                CHECK(0);
            }
    }
    for (j = 1; j < 4u && n0 + j + 1u < (uint32_t)count(E_ON, 0); j++) {
        iv = on_n((int)(n0 + j + 1u))->t - on_n((int)(n0 + j))->t;
        if (!near(iv, 6615u, SEQ_NEAR_T)) {
            printf("  interval %u after the dropout, the stored tempo's 6615\n", iv);
            CHECK(near(iv, 6615u, SEQ_NEAR_T));
        }
    }
    printf("  %d notes, the ones after the dropout 6,615 apart, %d snaps\n", count(E_ON, 0), feed_snaps);
    printf("ok %s\n", cur);
}

/* a Start in with no clock running before it (the clock starts with the transport, a tick after Start, as some DAWs
 * and the clk test on the FM-1 send it): step 1 on the first tick, step 2 on the seventh, as with the clock running.
 * They played on the FM-1's own timer, and the first tick then re-seeded the loop onto a sixteenth already played and
 * snapped: step 1 at 0, step 2 at 5,512, step 3 one tick after it (LOOM 1f11f414's test). No tick at all: it starts on
 * its own after half a second */
static void t_ext_cold_start(void)
{
    const double tick = 44100.0 * 60.0 / (120.0 * 24.0);
    double at = tick;
    cur = "ext-cold-start";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    note(0, 2, 64, 100);
    now = 0;
    seq_ext_start(&S);                /* (engine.c: a Start in) */
    seq_start(&S, 1);
    seq_advance(&S, 0, &sink);
    while (now < 20u * (uint32_t)tick) {
        uint32_t to = (uint32_t)at;
        run(to - now);
        seq_ext_clock(&S);
        seq_advance(&S, 0, &sink);
        at += tick;
    }
    if (count(E_ON, 0) >= 3)
        printf("  steps at %u %u %u, want %u %u %u\n", on_n(0)->t, on_n(1)->t, on_n(2)->t, (uint32_t)tick,
               (uint32_t)(7 * tick), (uint32_t)(13 * tick));
    CHECK(count(E_ON, 0) >= 3);
    CHECK(on_n(0) && near(on_n(0)->t, (uint32_t)tick, 2));
    CHECK(on_n(1) && on_n(1)->a == 62 && near(on_n(1)->t, (uint32_t)(7 * tick), 2));
    CHECK(on_n(2) && on_n(2)->a == 64 && near(on_n(2)->t, (uint32_t)(13 * tick), 2));
    {                                 /* a Start on another port than the clock followed before: its ticks heard, and
                                       * not the old port's while it waits (ours: upstream checks the first) */
        reset();
        S.clock = SEQ_CLK_RECEIVE;
        note(0, 0, 60, 100);
        CHECK(seq_ext_from(&S, 1, 1));
        seq_ext_clock(&S);
        seq_advance(&S, 64, &sink);
        for (int b = 0; b < (int)SEQ_FS / 256; b++)   /* (that clock stops) */
            run(256);
        CHECK(S.ext == 0 && seq_ext_from(&S, 0, 0));   /* Start on port 0 */
        seq_ext_start(&S);
        seq_start(&S, 1);
        seq_advance(&S, 0, &sink);
        CHECK(seq_ext_from(&S, 0, 1));
        CHECK(!seq_ext_from(&S, 1, 1));
    }
    reset();                          /* a Start alone: its own time after half a second */
    S.clock = SEQ_CLK_RECEIVE;
    note(0, 0, 60, 100);
    now = 0;
    seq_ext_start(&S);
    seq_start(&S, 1);
    seq_advance(&S, 0, &sink);
    for (int b = 0; b < (int)SEQ_FS / 256; b++)   /* (in blocks, as the FM-1) */
        run(256);
    CHECK(S.ext == 0 && count(E_ON, 0) >= 1 && on_n(0)->t > SEQ_FS / 2u - 300u && on_n(0)->t < SEQ_FS / 2u + 300u);
    reset();                          /* PLAY on the FM-1 (no Start in): at once */
    S.clock = SEQ_CLK_RECEIVE;
    note(0, 0, 60, 100);
    start();
    CHECK(count(E_ON, 0) == 1 && on_n(0)->t == 0);
    printf("ok %s\n", cur);
}

/* Setup's SYNC and the look-ahead on a clock in (LOOM 624c6806, on our stage-5 loop): a steady clock at 120 BPM (919
 * samples a tick), a step a sixteenth on track 0. sy_run plays ntick ticks with SYNC at sync_q8 (and to[i] from tick
 * at[i] on: SYNC turned while playing) and the look-ahead on or off, keeps the steps' times in out, and counts the
 * snaps from tick k0 to the next change (or the end) in sy_snaps[]. Each tick is handed over on its own sample
 * (sy_block 0), or as the FM-1 sees it, at its block's start (sy_block 1: the feed's way). The look-ahead's sequencer
 * stands a block (256) past that when the tick comes in, as engine.c's seq.ahead says */
#define SY_N 260
static uint32_t sy_base[SY_N], sy_got[SY_N];
static int sy_snaps[4], sy_block;
static double sy_abs(double d) { return d < 0.0 ? -d : d; }
static int sy_run(int32_t sync_q8, int la, uint32_t ntick, const uint32_t *at, const int32_t *to, int nch,
                  uint32_t k0, uint32_t *out)
{
    uint32_t k;
    int j, n, c = 0, before = 0;
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    S.ext_bpm = 120.0f;
    S.sync_q8 = sync_q8;
    for (j = 0; j < 16; j++)
        note(0, j, 60 + j, 100);
    seq_ext_clock(&S);                /* (the clock's first tick and PLAY in one block, live: the loop re-seeds there) */
    start();
    feed_la = la;
    feed_set(919u << 8);
    memset(sy_snaps, 0, sizeof sy_snaps);
    for (k = 0; k < ntick; k++) {
        if (c < nch && k == at[c]) {
            sy_snaps[c] = feed_snaps - before;
            S.sync_q8 = to[c++];
        }
        if (k == (c ? at[c - 1] : k0))
            before = feed_snaps;
        run_to(((feed_t >> 8) & (sy_block ? ~255u : ~0u)) + (la ? 256u : 0u));
        feed_tick();
        feed_t += feed_per;
    }
    sy_snaps[c] = feed_snaps - before;
    feed_la = 0;
    n = count(E_ON, 0);
    for (j = 0; j < n && j < SY_N; j++)
        out[j] = on_n(j)->t;
    return n;
}
/* the steps j0..j1 against the base run's: SYNC's samples earlier (sync_q8 / 256), each within tol and on the mean
 * within mtol */
static int sy_off(uint32_t j0, uint32_t j1, int32_t sync_q8, double tol, double mtol)
{
    uint32_t j;
    int bad = 0;
    double worst = 0.0, sum = 0.0;
    for (j = j0; j < j1 && j < SY_N; j++) {
        double d = (double)sy_base[j] - (double)sy_got[j] - (double)sync_q8 / 256.0;
        worst = sy_abs(d) > worst ? sy_abs(d) : worst;
        sum += d;
        if (sy_abs(d) > tol && !bad++)
            printf("  step %u at %u, the base's %u: %.1f off %.1f before it\n", j, sy_got[j], sy_base[j], d,
                   (double)sync_q8 / 256.0);
    }
    sum /= (double)(j1 - j0);
    printf("  steps %u-%u: %.2f samples off at worst, %.2f on the mean\n", j0, j1 - 1u, worst, sum);
    return !bad && sy_abs(sum) <= mtol;
}

/* SYNC +N ms puts the steps N ms before the ticks' grid, -N after it: the loop aims a tick's position at N ms before
 * the tick came in, so once locked each step is the SYNC-less run's less N ms, within a couple of samples with each
 * tick on its own sample (the loop's shifts round), on the mean within eight where the ticks come at their blocks'
 * starts (each step then moves with the loop's own jitter, the base's too: tens of samples), and nothing snaps on the
 * steady clock. Under a block (+-5.8 ms) it is steered in from the start; over one the start's tick snaps (step 1 is
 * on the tick, as a start must be) and the next tick moves the rest (75 ms is auto's on a Bluetooth clock). The steps
 * in order, none twice */
static void t_ext_sync(void)
{
    static const int MS[4] = {5, 10, -20, 75};
    int n0, n, i, b;
    cur = "ext-sync";
    for (b = 0; b < 2; b++) {
        sy_block = b;
        n0 = sy_run(0, 0, 1200u, 0, 0, 0, 120u, sy_base);
        CHECK(n0 >= 190 && sy_snaps[0] == 0);
        for (i = 0; i < 4; i++) {
            const int32_t q = MS[i] * 11290;   /* (engine.c eng_sync_q8: 44.1 samples a ms, Q8) */
            n = sy_run(q, 0, 1200u, 0, 0, 0, 120u, sy_got);
            printf("  SYNC %+d ms%s: steps 1-3 at %u %u %u (without: %u %u %u), %d snaps from tick 120\n", MS[i],
                   b ? " (ticks at blocks' starts)" : "", sy_got[0], sy_got[1], sy_got[2], sy_base[0], sy_base[1],
                   sy_base[2], sy_snaps[0]);
            CHECK(sy_off(40u, (uint32_t)n0 - 2u, q, b ? 64.0 : 2.0, b ? 8.0 : 1.0));
            CHECK(sy_snaps[0] == 0);
            CHECK(steps_in_order() == count(E_ON, 0) && n >= n0 - 1 && n <= n0 + 1);
            CHECK(sy_got[0] == sy_base[0]);   /* (step 1 on the tick that starts it, whatever SYNC says) */
        }
    }
    sy_block = 0;
    printf("ok %s\n", cur);
}

/* SYNC turned while playing: +5 ms (under a block) is steered in, no snap; +30 ms and then -20 ms (over a block) each
 * move the steps in one snap (or two, where the first moves the sixteenth's boundary onto now and the rest is the next
 * tick's), like a pointer. Each settles on its offset; the steps stay in order, none twice or missing, no two closer
 * than half a sixteenth */
static void t_ext_sync_change(void)
{
    static const uint32_t AT[3] = {300u, 600u, 900u};
    static const int32_t TO[3] = {5 * 11290, 30 * 11290, -20 * 11290};
    uint32_t j, gmin = 0xFFFFFFFFu, gmax = 0;
    int n0, n, i;
    cur = "ext-sync-change";
    n0 = sy_run(0, 0, 1200u, 0, 0, 0, 120u, sy_base);
    n = sy_run(0, 0, 1200u, AT, TO, 3, 120u, sy_got);
    printf("  snaps: %d before, %d at +5 ms, %d at +30 ms, %d at -20 ms; %d steps (%d without)\n", sy_snaps[0],
           sy_snaps[1], sy_snaps[2], sy_snaps[3], n, n0);
    CHECK(sy_snaps[0] == 0 && sy_snaps[1] == 0);
    CHECK(sy_snaps[2] >= 1 && sy_snaps[2] <= 2 && sy_snaps[3] >= 1 && sy_snaps[3] <= 2);
    for (i = 0; i < 3; i++)           /* (settled: from 20 sixteenths after the change to the next) */
        CHECK(sy_off(AT[i] / 6u + 20u, i < 2 ? AT[i + 1] / 6u : (uint32_t)n0 - 2u, TO[i], 2.0, 1.0));
    CHECK(steps_in_order() == count(E_ON, 0) && n >= n0 - 1 && n <= n0 + 1);
    for (j = 1; j < (uint32_t)n && j < SY_N; j++) {
        uint32_t g = sy_got[j] - sy_got[j - 1];
        gmin = g < gmin ? g : gmin;
        gmax = g > gmax ? g : gmax;
    }
    printf("  the steps %u to %u apart\n", gmin, gmax);
    CHECK(gmin > L16 / 2u && gmax < L16 + 2205u + 64u);
    printf("ok %s\n", cur);
}

/* the engine's look-ahead on a clock in: the sequencer runs a block past the sound, so a tick that came in at a block's
 * start is handled a block (256) later on its clock; seq_ext_clock takes the look-ahead's lead (seq.ahead) with it and
 * ext_steer dates the tick back by it. A steady clock then keeps the steps where it does live, within a couple of
 * samples (without the lead they would sit a block late), with SYNC too, and nothing snaps; with the ticks at their
 * blocks' starts, on the mean */
static void t_ext_lookahead(void)
{
    int n0, n, b;
    cur = "ext-lookahead";
    for (b = 0; b < 2; b++) {
        sy_block = b;
        n0 = sy_run(0, 0, 1200u, 0, 0, 0, 120u, sy_base);
        n = sy_run(0, 1, 1200u, 0, 0, 0, 120u, sy_got);
        printf("  look-ahead%s: steps 1-3 at %u %u %u (live: %u %u %u), %d snaps from tick 120\n",
               b ? " (ticks at blocks' starts)" : "", sy_got[0], sy_got[1], sy_got[2], sy_base[0], sy_base[1],
               sy_base[2], sy_snaps[0]);
        CHECK(sy_off(40u, (uint32_t)n0 - 2u, 0, b ? 64.0 : 2.0, b ? 8.0 : 1.0) && sy_snaps[0] == 0);
        CHECK(steps_in_order() == count(E_ON, 0) && n >= n0 - 1 && n <= n0 + 1);
        n = sy_run(10 * 11290, 1, 1200u, 0, 0, 0, 120u, sy_got);   /* (and SYNC +10 ms) */
        CHECK(sy_off(40u, (uint32_t)n0 - 2u, 10 * 11290, b ? 64.0 : 2.0, b ? 8.0 : 1.0) && sy_snaps[0] == 0);
        CHECK(steps_in_order() == count(E_ON, 0) && n >= n0 - 1 && n <= n0 + 1);
    }
    sy_block = 0;
    printf("ok %s\n", cur);
}

/* a Start (or Continue) in with the clock already running (LOOM 624c6806: "Start with the clock running: step 1 on
 * the next tick"): step 1 on the clock's next tick after it, step 2 six ticks on, step 3 twelve. It played step 1 at
 * the Start, and the next tick then re-seeded the loop onto a sixteenth already played and snapped (a Start 300
 * samples after a tick: steps 2 and 3 512 samples apart). ws_run: the clock at 120 BPM (918.75 samples a tick) from
 * sample 0, the transport stopped (or playing from PLAY on the clock's first tick: play0) until the Start at sample
 * at. Each tick handed over on its own sample (blk 0), or as the FM-1 drains it, at its block's start in the order it
 * came with the Start (blk 1), the sequencer live or a block ahead (la) as engine.c runs it: ahead only while playing
 * with no Start in or waiting (req_ext, ext_wait) and a clock's ticks not just pending. ws_k1 is the first tick after
 * the Start, ws_t1 the sample it is handed over at, ws_late 1 where that was under the look-ahead (the sequencer a
 * block past it); ws_out the steps from the Start on, ws_n of them, and ws_bad the first out of order */
#define WS_TICK (44100.0 * 60.0 / (120.0 * 24.0))
static uint32_t ws_k1, ws_t1, ws_out[24];
static int ws_n, ws_late, ws_bad;
static uint32_t ws_tk(uint32_t k) { return (uint32_t)((double)k * WS_TICK); }
static void ws_msg(int cont)          /* (engine.c midi_in: a Start, a Continue) */
{
    seq_ext_start(&S);
    if (cont)
        seq_continue(&S);
    else
        seq_start_top(&S);
}
static void ws_run(uint32_t at, int cont, int32_t sync_q8, int blk, int la, int play0)
{
    uint32_t k, end, b;
    int j, sent = 0, la_ok = 0, from = -1;
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    S.sync_q8 = sync_q8;
    for (j = 0; j < 16; j++)
        note(0, j, 60 + j, 100);
    for (ws_k1 = 0; ws_tk(ws_k1) <= at; ws_k1++)
        ;
    end = ws_tk(ws_k1 + 20u);
    ws_late = 0;
    if (!blk) {
        for (k = 0; ws_tk(k) < end; k++) {
            if (!sent && at < ws_tk(k)) {
                run_to(at);
                ws_msg(cont);
                seq_advance(&S, 0, &sink);
                sent = 1;
            }
            run_to(ws_tk(k));
            seq_ext_clock(&S);
            if (!k && play0)
                seq_start(&S, 1);
            seq_advance(&S, 0, &sink);
        }
        ws_t1 = ws_tk(ws_k1);
    } else {
        for (b = 0, k = 0; b < end; b += 256u) {
            S.ahead = la_ok ? 256u << 8 : 0u;   /* (engine.c: as the last block's end left it) */
            if (!la_ok)
                run_to(b);
            while (ws_tk(k) < b + 256u || (!sent && at < b + 256u)) {   /* (the block's drain, in order) */
                if (!sent && at < b + 256u && at < ws_tk(k)) {
                    ws_msg(cont);
                    sent = 1;
                    continue;
                }
                if (k == ws_k1) {
                    ws_t1 = b;
                    ws_late = la_ok;
                }
                seq_ext_clock(&S);
                if (!k++ && play0)
                    seq_start(&S, 1);
            }
            if (!la_ok) {                 /* live: the block from its start */
                seq_advance(&S, 0, &sink);
                run(256u);
            }
            la_ok = la && S.playing && !S.ext_wait && !S.req_ext && (S.ext || !S.ext_pending);
            if (la_ok) {                  /* the next block, ahead */
                seq_advance(&S, 0, &sink);
                run(256u);
            }
        }
    }
    ws_n = 0;
    ws_bad = -1;
    for (j = 0; j < nev; j++) {           /* (the steps from the Start's step 1: play0's before it are not 60 there) */
        if (ev[j].kind != E_ON || ev[j].trk != 0)
            continue;
        if (from < 0 && (ev[j].t < (blk ? at & ~255u : at) || ev[j].a != 60))   /* (blk: from the Start's block) */
            continue;
        from = j;
        if (ev[j].a != 60 + ws_n % 16 && ws_bad < 0)
            ws_bad = ws_n;
        if (ws_n < 24)
            ws_out[ws_n] = ev[j].t;
        ws_n++;
    }
}
/* steps 1-3 against the ticks: step 1 on the first one after the Start, where it was handed over, |SYNC| after it
 * below 0, within 2; steps 2 and 3 six and twelve ticks on from that tick, less SYNC, within 2 (each tick on its own
 * sample) or 64 (at blocks' starts: the loop's own jitter, as ext-sync's). Where step 1 could not be where the loop
 * aims -- SYNC before the clock (a start cannot be earlier than its tick), or that tick in before the Start was
 * started under the look-ahead (ws_late: step 1 a block late, the sequencer was past it) -- the ticks after it move
 * the steps there: a snap's whole error over a block, the steering's share under one, so steps 2 and 3 within a
 * block (step 2 may keep its sixteenth after step 1 instead: armed before the snap, as ext-sync's step 2). None out of
 * order, twice or missing: no two closer than half a sixteenth */
static int ws_check(const char *what, int32_t sync_q8, int blk)
{
    const int32_t sy = sync_q8 / 256;
    const double t1 = (double)ws_t1;
    const uint32_t w1 = ws_t1 + (ws_late ? 256u : 0u) + (uint32_t)(sy < 0 ? -sy : 0);
    const uint32_t w2 = (uint32_t)(t1 + 6.0 * WS_TICK - (double)sy), w3 = (uint32_t)(t1 + 12.0 * WS_TICK - (double)sy);
    const int moved = sy > 0 || ws_late;
    const uint32_t tol = moved ? 256u : blk ? 64u : 2u;
    int ok;
    ok = ws_n >= 3 && ws_bad < 0 && near(ws_out[0], w1, 2u) && near(ws_out[2], w3, tol) &&
         (near(ws_out[1], w2, tol) ||
          (moved && near(ws_out[1], ws_out[0] + (uint32_t)(6.0 * WS_TICK), blk ? 64u : 2u)));
    for (int j = 1; ok && j < ws_n && j < 24; j++)
        ok = ws_out[j] - ws_out[j - 1] > L16 / 2u;
    printf("  %s: tick %u at %u, steps 1-3 at %u %u %u (want %u %u %u), %d steps%s%s\n", what, ws_k1, ws_t1,
           ws_n > 0 ? ws_out[0] : 0u, ws_n > 1 ? ws_out[1] : 0u, ws_n > 2 ? ws_out[2] : 0u, w1, w2, w3, ws_n,
           ws_bad >= 0 ? ", out of order" : "", ok ? "" : "  <-- off");
    return ok;
}

/* the clock running and locked (tick 60, 1.25 s in), a Start N samples after a tick for several N: the next block's
 * (300, as the probe), the next tick's block, the Start after it (820: the two in one block, the tick the downbeat),
 * and in the tick's own block after it (100: the next tick the downbeat, not that one), each on its own sample and
 * at blocks' starts; a Continue the same; SYNC +10 ms (step 1 on the tick, the next tick moves the rest: over a
 * block, a snap) and -20 ms (step 1 20 ms after the tick); the look-ahead, from a stopped transport and on a playing
 * one (a Start there: the sequencer goes live for it, and a tick that came with the Start in its block was handled a
 * block late) */
static void t_ext_start_running(void)
{
    static const uint32_t N[5] = {300u, 100u, 820u, 600u, 900u};
    static const int MS[2] = {10, -20};
    const uint32_t t60 = ws_tk(60u);
    char what[96];
    int i, b, c, m, bad = 0;
    cur = "ext-start-running";
    for (b = 0; b < 2; b++)
        for (c = 0; c < 2; c++)
            for (i = 0; i < 5; i++) {
                ws_run(t60 + N[i], c, 0, b, 0, 0);
                snprintf(what, sizeof what, "%s %u after a tick%s", c ? "Continue" : "Start", N[i],
                         b ? " (blocks)" : "");
                bad += !ws_check(what, 0, b);
            }
    for (b = 0; b < 2; b++)
        for (m = 0; m < 2; m++)
            for (i = 0; i < 3; i++) {
                const int32_t q = MS[m] * 11290;
                ws_run(t60 + N[i], 0, q, b, 0, 0);
                snprintf(what, sizeof what, "SYNC %+d ms, Start %u after%s", MS[m], N[i], b ? " (blocks)" : "");
                bad += !ws_check(what, q, b);
            }
    for (i = 0; i < 5; i++) {             /* the look-ahead: from a stopped transport, then on a playing one */
        ws_run(t60 + N[i], 0, 0, 1, 1, 0);
        snprintf(what, sizeof what, "look-ahead, Start %u after", N[i]);
        bad += !ws_check(what, 0, 1);
        ws_run(t60 + N[i], 0, 0, 1, 1, 1);
        snprintf(what, sizeof what, "look-ahead playing, Start %u after", N[i]);
        bad += !ws_check(what, 0, 1);
        ws_run(t60 + N[i], 0, 10 * 11290, 1, 1, 1);
        snprintf(what, sizeof what, "look-ahead playing, SYNC +10 ms, Start %u after", N[i]);
        bad += !ws_check(what, 10 * 11290, 1);
    }
    CHECK(!bad);
    printf("ok %s\n", cur);
}

/* A host loop seek can deliver Stop, SPP and Continue before one audio update.
 * A later Continue/Start must survive Stop cleanup; a final Stop must win. */
static void t_transport_batch(void)
{
    cur = "transport-batch";
    reset();
    S.clock = SEQ_CLK_RECEIVE;
    note(0, 0, 60, 100);
    start();
    CHECK(S.playing);
    seq_stop(&S); seq_continue(&S);
    seq_advance(&S, 0, &sink);
    CHECK(S.playing);
    seq_continue(&S); seq_stop(&S);
    seq_advance(&S, 0, &sink);
    CHECK(!S.playing);
    seq_stop(&S); seq_start(&S, 1);
    seq_advance(&S, 0, &sink);
    CHECK(S.playing);
    seq_start(&S, 1); seq_stop(&S);
    seq_advance(&S, 0, &sink);
    CHECK(!S.playing);
    seq_continue(&S); seq_stop(&S); seq_continue(&S);
    seq_advance(&S, 0, &sink);
    CHECK(S.playing);
    stop();
    CHECK(!S.playing);
    seq_continue(&S); seq_advance(&S, 0, &sink);
    CHECK(S.playing);
    printf("ok %s\n", cur);
}

static void t_midi_out(void)
{
    int i, clocks = 0, starts = 0, ons = 0;
    cur = "midi-out";
    reset();
    S.clock = SEQ_CLK_SEND;
    S.send_notes = 1;
    par[2][TP_CHAN] = 1;              /* MIDI OUT on; the note goes out on the track's own channel (2 for T3) */
    note(2, 0, 60, 100);
    start();
    run_blocks(4 * L16 + 1);          /* (the clock waits for a stretch's end: at most a block late, never early) */
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_MIDI) {
            clocks += ev[i].a == 0xF8;
            starts += ev[i].a == 0xFA;
            ons += ev[i].a == 0x92 && ev[i].b == 60;
        }
    CHECK(clocks >= 24 && clocks <= 25 && starts == 1 && ons == 1);
    CHECK(nth(E_MIDI, -1, 3)->t >= 918 && nth(E_MIDI, -1, 3)->t < 918 + 256);   /* start, note on, clock, clock at
                                                                                * 1/24 of a quarter (by a block) */
    stop();
    CHECK(ev[nev - 1].kind == E_MIDI && ev[nev - 1].a == 0xFC);
    {                                             /* a kit's hit: its note 36 (KIT_NOTE0), the off at its step's end
                                              * (not at once) */
        uint32_t on_t = 0, off_t = 0;
        reset();
        S.send_notes = 1;
        par[3][TP_ENGINE] = EG_DRUMLINE;
        par[3][TP_CHAN] = 1;                      /* MIDI OUT on; the note goes out on T4's own channel (3) */
        note(3, 0, 1, 100);                       /* the kick */
        start();
        run(L16 + 10u);
        for (i = 0; i < nev; i++)
            if (ev[i].kind == E_MIDI && ev[i].b == 36) {
                if (ev[i].a == 0x93 && !on_t)
                    on_t = ev[i].t + 1u;
                if (ev[i].a == 0x83 && !off_t)
                    off_t = ev[i].t + 1u;
            }
        CHECK(on_t && off_t && off_t > on_t + L16 / 4u);
    }
    {                                             /* a kit hit's pending off ends its own MIDI note, not a synth's of the
                                                   * same value played after the track turned synth (midi_on:
                                                   * OFF_NO_MIDI) */
        int k, offs = 0;
        reset();
        S.send_notes = 1;
        par[3][TP_ENGINE] = EG_DRUMLINE;
        par[3][TP_CHAN] = 1;
        note(3, 0, 1, 100);                       /* the kick: 36, its off at its step's end */
        start();
        run(100);
        CHECK(midi_n(0x93) == 1);
        par[3][TP_ENGINE] = EG_HYBRID;
        seq_key(&S, 3, 36, 1, 100);               /* the synth's C1: the kick's 36 off first, then on */
        run(100);
        k = nev;
        run(L16 + 10u);                           /* past the kick's off */
        for (i = k; i < nev; i++)
            offs += ev[i].kind == E_MIDI && ev[i].a == 0x83 && ev[i].b == 36;
        CHECK(offs == 0);
        seq_key(&S, 3, 36, 0, 0);                 /* the key's release ends it */
        run(100);
        for (i = k; i < nev; i++)
            offs += ev[i].kind == E_MIDI && ev[i].a == 0x83 && ev[i].b == 36;
        CHECK(offs == 1);
    }
    {                                             /* a kit's sounds go out on 36 up (C1): its key 1 is 36 and key 11 is
                                                   * 46 (upstream 66d7d811) */
        int ons = 0;
        reset();
        S.send_notes = 1;
        par[0][TP_ENGINE] = EG_DRUMLINE;
        par[0][TP_CHAN] = 1;
        seq_key(&S, 0, 1, 1, 100);                /* the kick: 36 */
        run(100);
        seq_key_all_off(&S, 0);
        run(100);
        seq_key(&S, 0, 1, 0, 0);
        run(100);
        for (i = 0; i < nev; i++)
            if (ev[i].kind == E_MIDI && (ev[i].a & 0xF0) == 0x90) {
                CHECK(ev[i].b == 36);
                ons++;
            }
        CHECK(ons >= 1);                          /* (a note went out at all: the check above says nothing if none did) */
        reset();
        S.send_notes = 1;
        par[0][TP_ENGINE] = EG_DRUMLINE;
        par[0][TP_CHAN] = 1;
        seq_key(&S, 0, 11, 1, 100);               /* the last sound: 46 (A#1) */
        run(100);
        CHECK(midi_n(0x90) == 1);
        for (i = 0; i < nev; i++)
            if (ev[i].kind == E_MIDI && ev[i].a == 0x90)
                CHECK(ev[i].b == 46);
    }
    {                                             /* a note still on when the same note comes again: off, then on (never
                                                   * two ons, the first's off ending the second) */
        int last = 0, twice = 0, offs = 0;
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        note(0, 0, 60, 100);
        st(0, 0)->len = 8;                        /* two steps long */
        note(0, 1, 60, 100);
        start();
        run(4u * L16);
        for (i = 0; i < nev; i++)
            if (ev[i].kind == E_MIDI && ev[i].b == 60 && (ev[i].a & 0xF0) != 0xF0) {
                int on = (ev[i].a & 0xF0) == 0x90;
                twice |= on && last == 1;
                offs += !on;
                last = on ? 1 : 2;
            }
        CHECK(!twice && offs >= 2);
    }
    {                                             /* MIDI OUT off (TP_CHAN 0): no note out at all */
        int any = 0;
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 0;
        note(0, 0, 60, 100);
        start();
        run(2u * L16);
        for (i = 0; i < nev; i++)
            any |= ev[i].kind == E_MIDI && (ev[i].a & 0xF0) == 0x90;
        CHECK(!any);
    }
    {                                             /* a key from MIDI in plays (and records) but nothing of it goes back
                                                   * out: its note, or what its arp makes of it; the FM-1's own key
                                                   * does, and the arp it drives */
        int ons = 0, offs = 0;
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        seq_key_midi(&S, 0, 60, 1, 100);
        run(100);
        seq_key_midi(&S, 0, 60, 0, 0);
        run(100);
        CHECK(count(E_ON, 0) == 1 && count(E_OFF, 0) == 1 && count(E_MIDI, -1) == 0);
        seq_key(&S, 0, 62, 1, 100);
        run(100);
        seq_key(&S, 0, 62, 0, 0);
        run(100);
        for (i = 0; i < nev; i++)
            if (ev[i].kind == E_MIDI && ev[i].b == 62) {
                ons += ev[i].a == 0x90;
                offs += ev[i].a == 0x80;
            }
        CHECK(ons == 1 && offs == 1);
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        par[0][TP_PLAYER] = PL_ARP;
        par[0][TP_P1] = 5;
        par[0][TP_P3] = 1;
        seq_key_midi(&S, 0, 60, 1, 100);
        seq_key_midi(&S, 0, 64, 1, 100);
        run(4 * L16);
        CHECK(count(E_ON, 0) >= 3 && count(E_MIDI, -1) == 0);
        seq_key(&S, 0, 67, 1, 100);   /* the FM-1's own key joins: the arp is its playing now, out it goes */
        run(4 * L16);
        ons = 0;
        for (i = 0; i < nev; i++)
            ons += ev[i].kind == E_MIDI && ev[i].a == 0x90;
        CHECK(ons >= 3);
        seq_key(&S, 0, 60, 0, 0);
        seq_key(&S, 0, 64, 0, 0);
        seq_key(&S, 0, 67, 0, 0);
        run(2 * L16);
        CHECK(midi_n(0x90) == midi_n(0x80));
    }
    {                                             /* hold, and the strum rolled (roll > 0), from MIDI in: quiet; the
                                                   * FM-1's own key turns them back on, every on with its off */
        static const uint8_t chord[3] = {60, 64, 67};
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        par[0][TP_PLAYER] = PL_HOLD;
        seq_key_midi(&S, 0, 60, 1, 100);
        seq_key_midi(&S, 0, 60, 0, 0);
        run(100);
        CHECK(count(E_ON, 0) == 1 && count(E_MIDI, -1) == 0);
        seq_key(&S, 0, 62, 1, 100);
        seq_key(&S, 0, 62, 0, 0);
        run(100);
        CHECK(midi_n(0x90) == 1);
        seq_key_all_off(&S, 0);
        run(100);
        CHECK(midi_n(0x80) == 1);
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        par[0][TP_PLAYER] = PL_STRUM;
        par[0][TP_P1] = 20;                       /* rolled */
        seq_maestro_record(&S, 0, chord, 3);
        seq_key_midi(&S, 0, 62, 1, 100);
        run(2 * L16);
        seq_key_midi(&S, 0, 62, 0, 0);
        run(100);
        CHECK(count(E_ON, 0) == 3 && count(E_MIDI, -1) == 0);
        seq_key(&S, 0, 64, 1, 100);
        run(2 * L16);
        seq_key(&S, 0, 64, 0, 0);
        run(100);
        CHECK(midi_n(0x90) == 3 && midi_n(0x80) == 3);
    }
    for (int order = 0; order < 2; order++) {     /* MIDI in and the FM-1's key on one note, either way round: the one
                                                   * on out has its one off */
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        if (order)
            seq_key_midi(&S, 0, 60, 1, 100);
        seq_key(&S, 0, 60, 1, 100);
        if (!order)
            seq_key_midi(&S, 0, 60, 1, 100);
        run(100);
        if (order)
            seq_key(&S, 0, 60, 0, 0);
        seq_key_midi(&S, 0, 60, 0, 0);
        if (!order)
            seq_key(&S, 0, 60, 0, 0);
        run(100);
        CHECK(midi_n(0x90) == 1 && midi_n(0x80) == 1);
    }
    {                                             /* a key held while a step plays its note: two ons out, two offs (an
                                                   * off before the second on, so the receiver hears both) */
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        note(0, 0, 60, 100);
        seq_key(&S, 0, 60, 1, 100);
        run(100);
        start();
        run(L16 / 2);
        seq_key(&S, 0, 60, 0, 0);
        run(2u * L16);
        stop();
        CHECK(midi_n(0x90) == 2 && midi_n(0x80) == 2);
    }
    {                                             /* a kit key held when the keys let go (another track selected): its
                                                   * note's off goes out with it */
        reset();
        S.send_notes = 1;
        par[0][TP_ENGINE] = EG_DRUMLINE;
        par[0][TP_CHAN] = 1;
        seq_key(&S, 0, 1, 1, 100);                /* the kick: note 36 (KIT_NOTE0) */
        run(100);
        seq_key_all_off(&S, 0);
        run(100);
        seq_key(&S, 0, 1, 0, 0);
        run(100);
        CHECK(midi_n(0x90) == 1 && midi_n(0x80) == 1);
    }
    {                                             /* ALL NOTES OFF: every note still on out there gets its off, even one
                                                   * nothing else remembers (hold keeps sixteen: the seventeenth) */
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        par[0][TP_PLAYER] = PL_HOLD;
        for (i = 0; i < 17; i++)
            seq_key(&S, 0, 40 + i, 1, 100);
        run(100);
        for (i = 0; i < 17; i++)
            seq_key(&S, 0, 40 + i, 0, 0);
        run(100);
        CHECK(midi_n(0x90) == 17 && midi_n(0x80) == 0);
        seq_key_all_off(&S, 0);
        seq_midi_notes_off(&S);
        run(100);
        CHECK(midi_n(0x80) == 17);
        seq_midi_notes_off(&S);                   /* (once only) */
        run(100);
        CHECK(midi_n(0x80) == 17);
    }
    for (int how = 0; how < 2; how++) {           /* a key held while the conductor's chord moves: its off is for the
                                                   * note its press played, let go or by ALL NOTES OFF (upstream
                                                   * c3c3abc) */
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        par[0][TP_BRAIN] = 1;
        seq_key(&S, 0, 60, 1, 100);
        run(100);
        seq_brain_key(&S, 64, 1);                 /* +2 degrees: the key would play 64 now */
        run(100);
        if (how)
            seq_key_all_off(&S, 0);
        else
            seq_key(&S, 0, 60, 0, 0);
        run(100);
        CHECK(midi_n(0x90) == 1 && midi_n(0x80) == 1 && nth(E_MIDI, -1, 0)->b == nth(E_MIDI, -1, 1)->b);
        CHECK(count(E_OFF, 0) == 1 && nth(E_OFF, 0, 0)->tag == on_n(0)->tag);
    }
    {                                             /* a synth's key held as its engine turns kit: let go, its note ends
                                                   * and its MIDI note's off goes out (upstream c3c3abc) */
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        seq_key(&S, 0, 60, 1, 100);
        run(100);
        par[0][TP_ENGINE] = EG_DRUMLINE;
        seq_key(&S, 0, 60, 0, 0);
        run(100);
        CHECK(count(E_OFF, 0) == 1 && midi_n(0x90) == 1 && midi_n(0x80) == 1);
    }
    {                                             /* a kit's key held as its engine turns synth: its sound and its
                                                   * note let go (upstream 5a106c9) */
        reset();
        S.send_notes = 1;
        par[0][TP_ENGINE] = EG_DRUMLINE;
        par[0][TP_CHAN] = 1;
        seq_key(&S, 0, 1, 1, 100);                /* the kick: note 36 (KIT_NOTE0) */
        run(100);
        par[0][TP_ENGINE] = EG_HYBRID;
        seq_key(&S, 0, 1, 0, 0);
        run(100);
        CHECK(count(E_DOFF, 0) == 1 && count(E_OFF, 0) == 0 && midi_n(0x90) == 1 && midi_n(0x80) == 1);
    }
    {                                             /* random's keys held as another player is picked: their notes go
                                                   * (only no player's did; upstream c3c3abc) */
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        par[0][TP_PLAYER] = PL_RAND;
        run(100);
        seq_key(&S, 0, 60, 1, 100);
        run(100);
        par[0][TP_PLAYER] = PL_HOLD;
        run(100);
        CHECK(count(E_ON, 0) == 1 && count(E_OFF, 0) == 1 && nth(E_OFF, 0, 0)->tag == on_n(0)->tag);
        CHECK(midi_n(0x90) == 1 && midi_n(0x80) == 1);
    }
    printf("ok %s\n", cur);
}

static void t_count_in(void)
{
    cur = "count-in";
    reset();
    note(0, 0, 60, 100);
    S.rec = 1;
    S.metronome = SEQ_METRO_REC;
    S.count_in = 1;
    start();
    run(17 * L16);
    CHECK(count(E_METRO, -1) >= 5 && nth(E_METRO, -1, 0)->t == 0 && nth(E_METRO, -1, 0)->a == 1 &&
          near(nth(E_METRO, -1, 1)->t, 4 * L16 + 2, 2) && nth(E_METRO, -1, 1)->a == 0);
    CHECK(count(E_ON, 0) == 1 && near(on_n(0)->t, 16 * L16 + 8, 1) && S.count_in == 0 && S.rec == 1);
    /* keys in the count-in: the last half step before the downbeat lands on step 1, sounding once; earlier ones
     * are only heard */
    reset();
    S.rec = 1;
    S.count_in = 1;
    start();
    run_to(16 * L16 - L16 * 3 / 10);
    seq_key(&S, 0, 60, 1, 99);
    run(10);
    seq_key(&S, 0, 60, 0, 0);
    run_to(16 * L16 + L16);
    CHECK(S.count_in == 0 && st(0, 0)->note[0] == 60 && st(0, 0)->vel == 99);
    CHECK(count(E_ON, 0) == 1);
    reset();
    S.rec = 1;
    S.count_in = 1;
    start();
    run_to(16 * L16 - L16 * 7 / 10);
    seq_key(&S, 0, 60, 1, 99);
    seq_key(&S, 0, 60, 0, 0);
    run_to(16 * L16 + L16);
    CHECK(st(0, 0)->note[0] == 0 && count(E_ON, 0) == 1);
    reset();
    S.rec = 1;
    S.count_in = 2;
    start();
    run_to(16 * L16 - L16 * 3 / 10);
    seq_key(&S, 0, 60, 1, 99);
    seq_key(&S, 0, 60, 0, 0);
    run_to(32 * L16 + L16);
    CHECK(st(0, 0)->note[0] == 0);
    /* a kit key, and the second pass plays it */
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    S.rec = 1;
    S.count_in = 1;
    start();
    run_to(16 * L16 - L16 * 2 / 10);
    seq_key(&S, 0, 3, 1, 99);
    run_to(16 * L16 + L16);
    CHECK(kit_mask(st(0, 0)) == 1u << 2 && count(E_DRUM, 0) == 1);
    run_to(32 * L16 + L16);
    CHECK(count(E_DRUM, 0) == 2);
    /* the metronome off while playing without rec */
    reset();
    S.metronome = SEQ_METRO_REC;
    start();
    run(16 * L16);
    CHECK(count(E_METRO, -1) == 0);
    /* count only (SEQ_METRO_COUNT): clicks on every count-in beat, then silent on the downbeat and while recording */
    reset();
    S.rec = 1;
    S.metronome = SEQ_METRO_COUNT;
    S.count_in = 1;
    start();
    run(33 * L16);
    CHECK(count(E_METRO, -1) == 4 && nth(E_METRO, -1, 0)->t == 0 && nth(E_METRO, -1, 0)->a == 1 &&
          near(nth(E_METRO, -1, 1)->t, 4 * L16 + 2, 2) && nth(E_METRO, -1, 1)->a == 0 &&
          near(nth(E_METRO, -1, 3)->t, 12 * L16 + 6, 2) && nth(E_METRO, -1, 3)->a == 0 &&
          S.count_in == 0 && S.rec == 1);
    /* 2-bar count-in: 8 clicks, then silent */
    reset();
    S.rec = 1;
    S.metronome = SEQ_METRO_COUNT;
    S.count_in = 2;
    start();
    run(49 * L16);
    CHECK(count(E_METRO, -1) == 8 && nth(E_METRO, -1, 4)->a == 1 && S.count_in == 0);
    /* 3/4 meter: 3 clicks in a 1-bar count-in, then silent */
    reset();
    P.song.meter = MET_34;
    S.rec = 1;
    S.metronome = SEQ_METRO_COUNT;
    S.count_in = 1;
    start();
    run(25 * L16);
    CHECK(count(E_METRO, -1) == 3 && S.count_in == 0);
    /* count only with no count-in: silent whether recording or playing */
    reset();
    S.rec = 1;
    S.metronome = SEQ_METRO_COUNT;
    start();
    run(16 * L16);
    CHECK(count(E_METRO, -1) == 0);
    reset();
    S.metronome = SEQ_METRO_COUNT;
    start();
    run(16 * L16);
    CHECK(count(E_METRO, -1) == 0);
    printf("ok %s\n", cur);
}

static void t_aux_tracks(void)
{
    cur = "aux-tracks";
    reset();
    note(0, 0, 60, 100);
    note(0, 1, 60, 100);
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->note[0] = 1 + PX_MEL + PX_MUTE;   /* the melodic duck on step 2, a step long */
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->vel = 100;
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->len = 4;
    start();
    run(3 * L16);
    CHECK(count(E_ON, 0) == 1);       /* step 2 muted by the sequenced FX */
    CHECK(nth(E_PUNCH, -1, 0) && nth(E_PUNCH, -1, 0)->b == 1);
    /* ten sequenced tracks (1-8, the conductor, the throws), then the two FX tracks: no tape */
    CHECK(NSEQT == 10 && AUX_PUNCH == NSEQT - 1 && AUX_FX1 == NSEQT && AUX_FX2 == NSEQT + 1 && AUX_WEAVE == NSEQT + 2 && NALLTRK == 13);
    printf("ok %s\n", cur);
}

/* the order one call fires what falls on one sample (spec §3): a track's pending offs before its step, the aux
 * tracks' steps before the instrument tracks' (they set what the others hear), the players' notes last; and a step
 * before its own subdivisions, a call apart */
static void t_order(void)
{
    ev_t *o0, *s1, *a1;
    int i;
    cur = "order";
    /* one call: a track's pending off, its step and a step-fed arp's note, and the aux punch track's step muting a kit
     * track's hit on that same step -- its bits are set before the instrument tracks' steps, or the hit would play */
    reset();
    for (i = 0; i < 16; i++) {
        note(0, i, 60 + i, 100);
        st(0, i)->len = 4;                 /* a whole step: each note's off is due on the next step's sample */
        note(1, i, 48 + i, 100);           /* (the arp's phrase: no keys held, so it plays the step's notes) */
    }
    par[1][TP_PLAYER] = PL_ARP;
    par[1][TP_P1] = 7;                     /* 1/16: a note a step, on the steps */
    par[2][TP_ENGINE] = EG_DRUMLINE;
    note(2, 1, 1, 100);                    /* the kick on step 2, the step the punch mutes */
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->note[0] = 1 + PX_MUTE;   /* the percussion group's mute, a step long */
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 1)->vel = 100;
    start();
    run(3 * L16);
    o0 = nth(E_OFF, 0, 0);                 /* the first note's off */
    s1 = nth(E_ON, 0, 1);                  /* the second step's note */
    a1 = nth(E_ON, 1, 1);                  /* the arp's second note */
    CHECK(o0 && s1 && a1 && count(E_GHOST, 2) == 1);
    CHECK(o0->tag == on_n(0)->tag && o0->t == s1->t && o0 < s1);
    CHECK(a1->t == s1->t && s1 < a1);      /* the players' notes last, after every track's step */
    CHECK(nth(E_GHOST, 2, 0)->t == s1->t && count(E_DRUM, 2) == 0);   /* the aux step's mute, in force */
    /* a step before its own subdivisions: its note, then (a call later) the ratchet's hit */
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_MULTIPLY;
    st(0, 0)->cval = 1;                    /* two hits: the step's own on its time, the next half a step after */
    start();
    run(L16);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->t < on_n(1)->t && near(on_n(1)->t, L16 / 2, SEQ_NEAR_T));
    /* the changed order (stage 6b, spec §3 with the off table shared): an arp's note-end is now an entry in its
     * track's off[], whose loop runs before the steps, so at one sample the sink sees the arp's off, then a step's
     * note, then (the players' pass, after every track) the arp's next note. Before stage 6b it fired in
     * players_fire, after the step: the step's note, then the arp's off. Track 1 is the 1/16 arp with gate 127 (the
     * whole period, Pq * 127 / 127 exactly: the same Q8 count as track 2's step on the next sixteenth, so they are
     * always one call; a 50 % gate is no longer a knob value, 64 / 127) */
    reset();
    note(0, 0, 60, 100);                   /* the arp's phrase: a step's note, so it plays without keys */
    st(0, 0)->len = 8;                     /* (two steps: the phrase outlasts the arp's first note) */
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = ARP_1_16;
    par[0][TP_AP1] = 127;                  /* 100 % of the period */
    note(1, 1, 72, 100);
    start();
    run(3 * L16);
    a1 = off_of(on_n(0));                  /* the arp's note ends */
    s1 = nth(E_ON, 1, 0);                  /* track 2's step, on the next sixteenth */
    CHECK(a1 && s1 && a1->t == s1->t && a1 < s1);
    printf("ok %s\n", cur);
}

/* the MOD track's lanes (pattern.c, upstream's 0c03d2b): eight a pattern (-2 at the ninth), the pool full (-1), each
 * found by its target, the same target again the same lane, a shape's bits in pat, and a retarget keeps the values */
static void t_mod_lanes(void)
{
    int k[NMODL], i, r;
    uint8_t ix[NMODL];
    cur = "mod-lanes";
    reset();
    CHECK(md_len(&P.mod[0]) == 16 && P.mod[NPATT - 1].scale == TS_1 && P.scene_mod[0] == 0);   /* (patterns_init) */
    for (i = 0; i < NMODL; i++) {
        k[i] = mod_lane_add(P.lane, 2, 1, TP_CUT + i, i % NLS);
        CHECK(k[i] >= 0 && lane_is_mod(&P.lane[k[i]]) && lane_mod_tgt(&P.lane[k[i]]) == 1);
        CHECK(lane_mod_pat(&P.lane[k[i]]) == 2 && lane_shape(&P.lane[k[i]]) == i % NLS);
        CHECK(lane_glide(&P.lane[k[i]]) == (i % NLS != LS_STEP));
    }
    CHECK(mod_lane_add(P.lane, 2, 1, TP_CUT + NMODL, LS_STEP) == -2);   /* the ninth on one pattern */
    CHECK(mod_lane_add(P.lane, 2, 1, TP_CUT, LS_LINEAR) == k[0]);       /* the same target: the same lane */
    for (i = 0; i < NMODL; i++)
        CHECK(mod_lane_find(P.lane, 2, 1, TP_CUT + i) == k[i]);
    CHECK(mod_lane_find(P.lane, 3, 1, TP_CUT) < 0 && mod_lane_find(P.lane, 2, 2, TP_CUT) < 0);
    CHECK(mod_lanes(P.lane, 2, ix) == NMODL && mod_lanes(P.lane, 3, ix) == 0);
    k[0] = mod_lane_add(P.lane, 0, MODT_MST, 5, LS_SMOOTH);
    CHECK(k[0] >= 0 && lane_mod_tgt(&P.lane[k[0]]) == MODT_MST && P.lane[k[0]].param == 5);
    P.lane[k[0]].val[3] = 77;
    P.lane[k[0]].val[9] = 12;
    r = mod_lane_retarget(P.lane, k[0], 4, TP_RES);                     /* another target, its place and values kept */
    CHECK(r == k[0] && lane_mod_tgt(&P.lane[r]) == 4 && P.lane[r].param == TP_RES && P.lane[r].used);
    CHECK(P.lane[r].val[3] == 77 && P.lane[r].val[9] == 12 && P.lane[r].val[0] == LOCK_NONE);
    CHECK(lane_shape(&P.lane[r]) == LS_SMOOTH && mod_lane_find(P.lane, 0, MODT_MST, 5) < 0);
    CHECK(mod_lane_retarget(P.lane, k[1], 1, TP_CUT + 2) == -1);        /* its pattern has that target already */
    for (i = 0; lane_count(P.lane) < NLANE; i++)                        /* the pool full */
        CHECK(lane_alloc(P.lane, 0, 7, i, 0) >= 0);
    CHECK(mod_lane_add(P.lane, 5, 3, TP_CUT, LS_STEP) == -1);
    printf("ok %s\n", cur);
}

static void t_pattern_helpers(void)
{
    step_t s;
    int a, b;
    cur = "pattern-helpers";
    reset();
    memset(&s, 0, sizeof s);
    CHECK(step_empty(&s));
    step_toggle_note(&s, 60);
    step_toggle_note(&s, 64);
    CHECK(!step_empty(&s) && s.note[0] == 60 && s.note[1] == 64 && s.vel == 100);
    step_toggle_note(&s, 60);
    CHECK(s.note[0] == 64 && s.note[1] == 0);
    cond_ab(0, &a, &b);
    CHECK(a == 1 && b == 2);
    cond_ab(2, &a, &b);
    CHECK(a == 1 && b == 3);
    cond_ab(COND_NAB - 1, &a, &b);
    CHECK(a == 8 && b == 8);
    CHECK(P.pat[AUX_BRAIN][0].scale == TS_4 && tp_len(&P.pat[0][0]) == 16 && P.scene[0].used);
    printf("ok %s\n", cur);
}

static void t_pages(void)              /* the page pool (landing: variable patterns): steps on pages a pattern names */
{
    tpat_t *a, *b;
    step_t *w;
    cur = "pages";
    reset();
    a = &P.pat[0][0];
    b = &P.pat[1][0];
    CHECK(pat_pages_free(&P) == NPAGE && !pat_has(a, 0) && !pat_has(a, 70));
    CHECK(pat_st(&P, a, 5) == &STEP_NONE && step_empty(pat_st(&P, a, 5)));   /* a quarter with no page reads as empty */
    CHECK(pat_pages_free(&P) == NPAGE && !a->pg[0]);                         /* ... and the read took none */
    pat_no_room = 0;
    w = pat_stw(&P, a, 5);                                                   /* the first write takes a page */
    w->note[0] = 60;
    w->vel = 100;
    CHECK(pat_has(a, 5) && pat_has(a, 0) && !pat_has(a, 64) && a->pg[0] == 1 && pat_pages_free(&P) == NPAGE - 1);
    CHECK(pat_st(&P, a, 5) == &P.page[0].st[5] && pat_st(&P, a, 5)->note[0] == 60 && pat_st(&P, a, 6)->note[0] == 0);
    CHECK(pat_stw(&P, a, 6) == &P.page[0].st[6] && pat_pages_free(&P) == NPAGE - 1 && !pat_no_room);   /* the same page */
    CHECK(pat_stw(&P, b, 0) == &P.page[1].st[0] && pat_pages_free(&P) == NPAGE - 2);   /* another pattern: the next */
    /* a copy takes pages of its own: the same steps, an edit of one is not the other's */
    {
        tpat_t *c = &P.pat[2][1];
        tp_len_set(a, 32);
        a->scale = TS_3;
        CHECK(pat_copy(&P, c, a) == 0 && tp_len(c) == 32 && c->scale == TS_3 && c->pg[0] != a->pg[0] && c->pg[0]);
        CHECK(pat_st(&P, c, 5)->note[0] == 60 && pat_st(&P, c, 5)->vel == 100 && pat_pages_free(&P) == NPAGE - 3);
        pat_stw(&P, c, 5)->note[0] = 72;
        CHECK(pat_st(&P, a, 5)->note[0] == 60);
        CHECK(pat_copy(&P, c, c) == 0 && c->pg[0]);                           /* itself: nothing */
        /* CLEAR: the pages go back to the pool, and are zeroed (ours, S2: the store packs free pages too) */
        pat_free(&P, c);
        CHECK(!pat_has(c, 5) && pat_pages_free(&P) == NPAGE - 2 && tp_len(c) == 32 && c->scale == TS_3);
        {
            const uint8_t *z = (const uint8_t *)&P.page[2];
            int zero = 1;
            for (unsigned i = 0; i < sizeof P.page[2]; i++)
                zero &= !z[i];
            CHECK(zero && step_empty(pat_st(&P, c, 5)));
        }
    }
    /* the pool running out: a write that needs a page goes to a scratch step, none is taken, pat_no_room says so */
    {
        tpat_t *src = &P.pat[0][3], *dst = &P.pat[7][7];
        reset();                                                             /* (a pattern of two quarters, then every other one a page) */
        tp_len_set(src, 128);                                                /* (a quarter past the length would be taken back, below) */
        tp_len_set(&P.pat[0][0], 128);
        pat_stw(&P, src, 0)->note[0] = 61;
        pat_stw(&P, src, 64)->note[0] = 62;
        for (int t = 0; t < NSEQT; t++)
            for (int p = 0; p < NPATT; p++)
                if (pat_pages_free(&P) && !pat_has(&P.pat[t][p], 0))
                    pat_stw(&P, &P.pat[t][p], 0)->vel = 1;
        CHECK(pat_pages_free(&P) == 0 && !pat_no_room && pat_has(dst, 0) && !pat_has(dst, 64));
        w = pat_stw(&P, &P.pat[0][0], 64);                                   /* a second quarter: no page free */
        CHECK(pat_no_room == 1 && !pat_has(&P.pat[0][0], 64) && pat_pages_free(&P) == 0);
        w->note[0] = 99;                                                     /* (goes nowhere: the next scratch is clear) */
        CHECK(pat_stw(&P, &P.pat[0][0], 64)->note[0] == 0 && step_empty(pat_st(&P, &P.pat[0][0], 64)));
        pat_no_room = 0;
        CHECK(pat_stw(&P, &P.pat[0][0], 3) == &P.page[P.pat[0][0].pg[0] - 1].st[3] && !pat_no_room);                                                 /* (a quarter that has its page needs none) */
        CHECK(pat_copy(&P, dst, src) == -1 && pat_no_room == 1 && pat_st(&P, dst, 0)->note[0] == 61 &&
              !pat_has(dst, 64));                                            /* the second quarter had no page to go to */
        pat_no_room = 0;
        pat_free(&P, &P.pat[2][2]);                                          /* one page back: the copy now fits */
        CHECK(pat_pages_free(&P) == 1 && pat_copy(&P, dst, src) == 0 && pat_st(&P, dst, 64)->note[0] == 62 &&
              pat_pages_free(&P) == 0 && !pat_no_room);
    }
    printf("ok %s\n", cur);
}

static void t_weave(void)
{
    tpat_t *a = &P.pat[0][4], *b = &P.pat[0][5], *o = &P.pat[0][6];   /* (in the store: their steps on its pages) */
    cur = "weave";
    pattern_init(a);
    pattern_init(b);
    tp_len_set(a, 32);                             /* a: notes 60 on steps 1, 5, 9 ... over two bars */
    for (int i = 0; i < 32; i += 4)
        pat_stw(&P, a, i)->note[0] = 60, pat_stw(&P, a, i)->vel = 90;
    a->scale = TS_2;
    tp_len_set(b, 16);                             /* b: 72, 74, 76 on steps 3, 4, 8 of one bar */
    pat_stw(&P, b, 2)->note[0] = 72, pat_stw(&P, b, 3)->note[0] = 74, pat_stw(&P, b, 7)->note[0] = 76;
    pat_stw(&P, b, 2)->vel = pat_stw(&P, b, 3)->vel = pat_stw(&P, b, 7)->vel = 50;
    pattern_woven(&P, o, a, WK_MEL, b, WK_MEL, WV_BARS);   /* bar 1 a's, bar 2 b's */
    CHECK(tp_len(o) == 32 && o->scale == TS_2);
    CHECK(pat_st(&P, o, 0)->note[0] == 60 && pat_st(&P, o, 4)->note[0] == 60 && pat_st(&P, o, 2)->note[0] == 0);
    CHECK(pat_st(&P, o, 16)->note[0] == 0 && pat_st(&P, o, 18)->note[0] == 72 && pat_st(&P, o, 23)->note[0] == 76 &&
          pat_st(&P, o, 20)->note[0] == 0);
    pattern_woven(&P, o, b, WK_MEL, a, WK_MEL, WV_BARS);   /* b (one bar) twice as long: bar 1 b's, bar 2 a's */
    CHECK(tp_len(o) == 32 && pat_st(&P, o, 2)->note[0] == 72 && pat_st(&P, o, 16)->note[0] == 60 &&
          pat_st(&P, o, 18)->note[0] == 0);
    pattern_woven(&P, o, a, WK_MEL, b, WK_MEL, WV_STEPS);  /* odd steps a's, even b's */
    CHECK(pat_st(&P, o, 0)->note[0] == 60 && pat_st(&P, o, 2)->note[0] == 0 && pat_st(&P, o, 3)->note[0] == 74 &&
          pat_st(&P, o, 7)->note[0] == 76);
    CHECK(pat_st(&P, o, 19)->note[0] == 74);                 /* b looped: step 20 is b's step 4 */
    pattern_woven(&P, o, a, WK_MEL, b, WK_MEL, WV_RHYTHM); /* a's hits, b's notes in turn, a's velocity */
    CHECK(tp_len(o) == 32 && pat_st(&P, o, 0)->note[0] == 72 && pat_st(&P, o, 4)->note[0] == 74 &&
          pat_st(&P, o, 8)->note[0] == 76);
    CHECK(pat_st(&P, o, 12)->note[0] == 72 && pat_st(&P, o, 0)->vel == 90 && pat_st(&P, o, 1)->note[0] == 0);
    pattern_woven(&P, o, a, WK_MEL, b, WK_MEL, WV_NOTES);  /* b's hits (looped to 32), a's notes; a's settings */
    CHECK(tp_len(o) == 32 && o->scale == TS_2 && pat_st(&P, o, 2)->note[0] == 60 && pat_st(&P, o, 3)->note[0] == 60);
    CHECK(pat_st(&P, o, 2)->vel == 50 && pat_st(&P, o, 0)->note[0] == 0 && pat_st(&P, o, 18)->note[0] == 60);
    {   /* live: the weave carries on across passes: a one-bar a by bars plays b on its second pass */
        step_t w;
        weave_step(&P, b, WK_MEL, a, WK_MEL, WV_BARS, 16 + 2, &w);
        CHECK(w.note[0] == 0);
        weave_step(&P, b, WK_MEL, a, WK_MEL, WV_BARS, 2, &w);
        CHECK(w.note[0] == 72);
        weave_step(&P, b, WK_MEL, a, WK_MEL, WV_RHYTHM, 16 + 2, &w);   /* b's 4th hit (pass 2's first) a's 4th note */
        CHECK(w.note[0] == 60);
    }
    {   /* across kinds: a kit's sounds on a melodic rhythm as the pentatonic ladder; notes onto a kit as sounds */
        tpat_t *k = &P.pat[0][7];
        step_t w;
        pattern_init(k);
        kit_add(pat_stw(&P, k, 0), 1);
        kit_add(pat_stw(&P, k, 4), 3);
        pat_stw(&P, k, 0)->vel = pat_stw(&P, k, 4)->vel = 100;
        weave_step(&P, a, WK_MEL, k, WK_KIT, WV_RHYTHM, 4, &w);   /* a's 2nd hit: the kit's 2nd (sound 3): F3 */
        CHECK(w.note[0] == 53 && w.vel == 90);
        weave_step(&P, k, WK_KIT, a, WK_MEL, WV_RHYTHM, 0, &w);   /* the kit's 1st hit: a's 1st note (60) as a sound */
        CHECK(kit_mask(&w) == 1u << (60 % NDRUM) && w.note[2] == 0);
        weave_step(&P, a, WK_MEL, k, WK_FX, WV_STEPS, 1, &w);     /* a throw's step onto notes: nothing taken */
        CHECK(step_empty(&w));
    }
    pattern_init(b);                               /* no notes to take: the rhythm stays as it was */
    pattern_woven(&P, o, a, WK_MEL, b, WK_MEL, WV_RHYTHM);
    CHECK(pat_st(&P, o, 0)->note[0] == 60 && pat_st(&P, o, 4)->note[0] == 60);
    printf("ok %s\n", cur);
}

/* phase: a track's position comes from the time since its step 1, so a scale or length change while it plays
 * lands where it would be had it always run so; PLAY after STOP starts every track from step 1 */
static ev_t *step_after(int trk, uint32_t t0)
{
    for (int i = 0; i < nev; i++)
        if (ev[i].kind == E_STEP && ev[i].trk == trk && ev[i].t >= t0)
            return &ev[i];
    return 0;
}
#define T16(n) ((uint32_t)(n) * 11025u / 2u)   /* n sixteenths at 120 BPM, exactly */
static void t_phase(void)
{
    ev_t *e;
    uint32_t t0;
    cur = "phase";
    reset();
    for (int i = 0; i < 16; i++)
        note(0, i, 60, 100), note(1, i, 62, 100);
    start();
    run_to(5 * L16 + 100);                       /* step 6 (index 5) is playing */
    P.pat[0][0].scale = TS_2;                    /* two sixteenths a step from now */
    t0 = now;
    run(4 * L16);
    e = step_after(0, t0);                       /* on its new grid: at 6 sixteenths, index 3 */
    CHECK(e && near(e->t, T16(6), 3) && e->a == 3);
    P.pat[0][0].scale = TS_4;                    /* a beat a step, set between two of its steps (at ~9.x) */
    run_to(9 * L16 + 2000);
    t0 = now;
    run(6 * L16);
    e = step_after(0, t0);
    CHECK(e && near(e->t, T16(12), 3) && e->a == 3);
    P.pat[0][0].scale = TS_1;                    /* back to a sixteenth a step, at ~15.4: the next sixteenth */
    t0 = now;
    run(2 * L16);
    e = step_after(0, t0);
    CHECK(e && near(e->t, T16(16), 3) && e->a == 0);
    e = step_after(1, t0);                       /* the other track never moved: with it */
    CHECK(e && near(e->t, T16(16), 3) && e->a == 0);
    run_to(T16(17) + 2500);
    tp_len_set(&P.pat[0][0], 12);                        /* a shorter pattern at ~17.5: at 18, where 12 steps would be */
    t0 = now;
    run(2 * L16);
    e = step_after(0, t0);
    CHECK(e && near(e->t, T16(18), 3) && e->a == 18 % 12);
    /* stop, start: from step 1 */
    stop();
    nev = 0;
    start();
    run(L16 / 2);
    e = step_after(0, 0);
    CHECK(e && e->a == 0);
    e = step_after(1, 0);
    CHECK(e && e->a == 0);
    printf("ok %s\n", cur);
}

/* a pattern cued on a track switches at the next bar line (16 sixteenths), even when track 1's pattern is
 * longer (its span is the "bar" for scenes and the song) */
static void t_cue_bar(void)
{
    ev_t *e;
    cur = "cue-bar";
    reset();
    tp_len_set(&P.pat[0][0], 64);                        /* track 1: four bars */
    for (int i = 0; i < 16; i++)
        note(1, i, 60, 100);
    pat_stw(&P, &P.pat[1][1], 0)->note[0] = 72, pat_stw(&P, &P.pat[1][1], 0)->vel = 100;   /* track 2, pattern 2: one note on step 1 */
    start();
    run_to(T16(5) + 100);
    seq_cue_pattern(&S, 1, 1);
    run_to(T16(15) + 100);
    CHECK(S.ppat[1] == 0 && S.pcue[1] == 1);     /* still waiting */
    run_to(T16(16) + 100);
    CHECK(S.ppat[1] == 1 && S.pcue[1] == 0xFF);  /* switched at the bar line, from its step 1 */
    e = step_after(1, T16(16) - 10);
    CHECK(e && near(e->t, T16(16), 3) && e->a == 0);
    printf("ok %s\n", cur);
}

/* a pattern's length changed just after one of its steps played (or before, or between): that step is not played again,
 * and the pattern comes round on its new length's grid (LOOM 9e6f6cf2, a step late there until 2026-12-14; resync
 * here already kept the place: the test alone) */
static void t_len_live(void)
{
    static const uint32_t O[] = {20, 100, 160, 300, 2000, 5400};
    cur = "len-live";
    for (int i = 0; i < 6; i++) {
        reset();
        note(0, 0, 60, 100);
        note(0, 5, 62, 100);
        start();
        run_to(T16(5) + O[i]);
        tp_len_set(&P.pat[0][0], 12);
        run_to(T16(13));
        CHECK(count(E_ON, 0) == 3 && near(on_n(1)->t, T16(5), 3) && near(on_n(2)->t, T16(12), 3));
    }
    printf("ok %s\n", cur);
}

/* a scene cued while playing starts at the next bar line, or (cued to the end) when track 1's pattern ends; the
 * scene playing cued takes the cue off; seq_cue_left counts the sixteenths before it */
static void t_cue_scene(void)
{
    cur = "cue-scene";
    reset();
    tp_len_set(&P.pat[0][0], 32);                        /* track 1: two bars, in both scenes */
    tp_len_set(&P.pat[0][1], 32);
    note(0, 0, 60, 100);
    pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72, pat_stw(&P, &P.pat[0][1], 0)->vel = 100;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    P.scene[2].used = 1;
    P.scene[2].pat[0] = 1;
    start();
    run_to(T16(5) + 100);
    CHECK(seq_cue_left(&S) == -1);
    seq_cue_scene(&S, 1, 0);                     /* at the bar */
    CHECK(seq_cue_left(&S) == 10);               /* sixteenths 6..15 before the bar line's */
    run_to(T16(15) + 100);
    CHECK(S.scene == 0 && S.cue == 1 && seq_cue_left(&S) == 0);
    run_to(T16(16) + 100);
    CHECK(S.scene == 1 && S.cue == 0xFF && S.ppat[0] == 1 && seq_cue_left(&S) == -1);
    CHECK(near(on_n(1)->t, T16(16), 3) && on_n(1)->a == 72);    /* track 1 from step 1, on the bar line */
    /* to the end: track 1's pattern, 32 steps from the bar line */
    seq_cue_scene(&S, 0, 1);
    run_to(T16(20) + 100);
    CHECK(S.cue == 0 && seq_cue_left(&S) == 27);
    run_to(T16(32) + 100);
    CHECK(S.scene == 1 && S.cue == 0);           /* the bar line passes: still waiting */
    run_to(T16(48) + 100);
    CHECK(S.scene == 0 && S.cue == 0xFF);        /* track 1's end */
    /* the scene playing: the cue is off */
    seq_cue_scene(&S, 2, 0);
    seq_cue_scene(&S, 0, 0);
    CHECK(S.cue == 0xFF);
    run_to(T16(64) + 100);
    CHECK(S.scene == 0);
    printf("ok %s\n", cur);
}

/* a scene cued to every 2 or 4 bars: at the next bar line whose count from the start divides by it, whatever track 1's
 * length; a cue on that line's last sixteenth still makes it; in 3/4 the bars are 12 sixteenths; the song playing, the
 * next bar */
static void t_cue_bars(void)
{
    static const struct { uint8_t meter, t1, bars, at, land; } C[] = {
        {MET_44, 16, 2, 5, 32},  {MET_44, 16, 2, 20, 32}, {MET_44, 16, 2, 31, 32}, {MET_44, 16, 2, 32, 64},
        {MET_44, 16, 4, 5, 64},  {MET_44, 16, 4, 40, 64}, {MET_44, 16, 4, 63, 64}, {MET_44, 16, 4, 64, 128},
        {MET_44, 48, 4, 5, 64},  {MET_44, 12, 2, 5, 32},  {MET_44, 64, 2, 5, 32},  {MET_34, 16, 4, 5, 48},
        {MET_34, 12, 2, 13, 24}, {MET_74, 16, 2, 5, 56},
    };
    cur = "cue-bars";
    for (unsigned i = 0; i < sizeof C / sizeof C[0]; i++) {
        reset();
        tp_len_set(&P.pat[0][0], C[i].t1);
        note(0, 0, 60, 100);
        P.song.meter = C[i].meter;
        P.scene[1].used = 1;
        P.scene[1].pat[0] = 1;
        start();
        run_to(T16(C[i].at) + 100);
        seq_cue_scene(&S, 1, C[i].bars);
        CHECK(seq_cue_left(&S) == C[i].land - C[i].at - 1);
        run_to(T16(C[i].land - 1) + 100);
        CHECK(S.scene == 0 && S.cue == 1 && seq_cue_left(&S) == 0);
        CHECK(C[i].at == C[i].land - 1 || S.to_change == 1);   /* (FILL, LAST: worked out as a sixteenth starts) */
        run_to(T16(C[i].land) + 100);
        CHECK(S.scene == 1 && S.cue == 0xFF && S.ppat[0] == 1);
        stop();
    }
    reset();                                             /* over the song: the bar */
    P.scene[1].used = 1;
    P.song.len = 1;
    P.song.loop = 1;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 8;
    S.song_on = 1;
    start();
    run_to(T16(5) + 100);
    seq_cue_scene(&S, 1, 4);
    run_to(T16(16) + 100);
    CHECK(S.scene == 1);
    stop();
    printf("ok %s\n", cur);
}

/* (ours) step 1 nudged early: a scene cued to every 2 bars gives its pattern's to its own bar line, and the bar line
 * before it, whether T1's pattern ends there (16 steps) or not (48), still has the pattern playing (line_plan) */
static void t_cue_bars_nudge(void)
{
    cur = "cue-bars-nudge";
    for (int len = 16; len <= 48; len += 32) {
        reset();
        tp_len_set(&P.pat[0][0], len);
        note(0, 0, 60, 100);
        st(0, 0)->nudge = -6;
        *pat_stw(&P, &P.pat[0][1], 0) = *st(0, 0);
        pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72;
        P.scene[1].used = 1;
        P.scene[1].pat[0] = 1;
        start();
        run_to(T16(5) + 100);
        seq_cue_scene(&S, 1, 2);
        run_to(T16(33));
        const int n = len == 16 ? 3 : 2;
        CHECK(count(E_ON, 0) == n && nth(E_ON, 0, n - 1)->a == 72 &&
              near(nth(E_ON, 0, n - 1)->t, 32 * L16 + 8 - 6 * L16 / PPS, SEQ_NEAR_T));
        CHECK(nth(E_ON, 0, n - 2)->a == 60);
        stop();
    }
    printf("ok %s\n", cur);
}

/* the time signature (LOOM a552ed2e's t_meter): the patterns of whole bars resized with it and back, the others left; a
 * song slot's bars, a cue and a looped change count it, so scenes change where the patterns end; changed while playing,
 * the bars count on */
static void t_meter(void)
{
    static const uint32_t AT[] = {0, 24, 36, 48};    /* S1 twice (12), S2 once, S1, S2 */
    lens_t l;
    cur = "meter";
    reset();
    CHECK(sizeof(scene_t) == 26 && sizeof(song_t) == 4 + 2 * NSONG);
    tp_len_set(&P.pat[0][1], 32);
    tp_len_set(&P.pat[1][0], 12);                    /* (an odd one: left) */
    tp_len_set(&P.pat[2][0], 256);
    P.pat[3][0].scale = TS_4;                        /* (16 beats: four bars) */
    tp_len_set(&P.pat[4][0], 64);
    lens_get(&P, &l);
    meter_fit(&P, &l, MET_44, MET_74, 1);
    CHECK(tp_len(&P.pat[0][0]) == 28 && tp_len(&P.pat[0][1]) == 56 && tp_len(&P.pat[1][0]) == 12);
    CHECK(tp_len(&P.pat[2][0]) == 252 && tp_len(&P.pat[3][0]) == 28 && tp_len(&P.pat[4][0]) == 112);
    CHECK(md_len(&P.mod[0]) == 28 && P.weave[0].len == 28);   /* (our WEAVE default, 16, as upstream's) */
    meter_fit(&P, &l, MET_44, MET_34, 1);            /* (from the lengths it began with) */
    CHECK(tp_len(&P.pat[0][0]) == 12 && tp_len(&P.pat[0][1]) == 24 && tp_len(&P.pat[1][0]) == 12);
    CHECK(tp_len(&P.pat[2][0]) == 192 && tp_len(&P.pat[3][0]) == 12 && P.weave[0].len == 12);
    meter_fit(&P, &l, MET_44, MET_44, 1);
    CHECK(tp_len(&P.pat[0][0]) == 16 && tp_len(&P.pat[2][0]) == 256 && P.pat[2][0].nst == 0);
    /* lens_set: the lengths as saved, back */
    meter_fit(&P, &l, MET_44, MET_34, 1);
    lens_set(&P, &l);
    CHECK(tp_len(&P.pat[0][0]) == 16 && tp_len(&P.pat[0][1]) == 32 && P.pat[2][0].nst == 0 &&
          md_len(&P.mod[0]) == 16 && P.weave[0].len == 16);
    /* a song in 3/4 */
    reset();
    lens_get(&P, &l);
    P.song.meter = MET_34;
    meter_fit(&P, &l, MET_44, MET_34, 1);
    note(0, 0, 60, 100);
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    P.song.len = 4;
    P.song.loop = 0;
    for (int k = 0; k < 4; k++)
        P.song.slot[k].scene = k & 1, P.song.slot[k].rep = k ? 1 : 2;
    P.song.slot[0].rise = 1;
    S.song_on = 1;
    start();
    run_to(T16(12) + 100);
    CHECK(S.song_pos == 0 && S.rise_kind == 1 && S.rise_len == 12 && S.rise_at == 0 && S.to_change == 12);
    CHECK(count(E_ON, 0) == 2 && near(on_n(1)->t, T16(12), 3));   /* (the pattern again at 12) */
    for (int k = 1; k < 4; k++) {
        run_to(T16(AT[k] - 1) + 100);
        CHECK(S.song_pos == k - 1 && S.to_change == 1);
        run_to(T16(AT[k]) + 100);
        CHECK(S.song_pos == k && S.scene == (k & 1) && seq_bar_step(&S) == 0);
    }
    run_to(T16(59) + 100);
    CHECK(S.playing);
    run_to(T16(60) + 100);
    CHECK(!S.playing);
    /* cued to the next bar of 28, though track 1's pattern (kept at 16) comes round before it */
    reset();
    P.song.meter = MET_74;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    start();
    run_to(T16(5) + 100);
    seq_cue_scene(&S, 1, 0);
    CHECK(seq_cue_left(&S) == 22);
    run_to(T16(27) + 100);
    CHECK(S.scene == 0 && seq_cue_left(&S) == 0);
    run_to(T16(28) + 100);
    CHECK(S.scene == 1);
    /* changed while playing: 4/4 to 3/4 in sixteenth 5, the next bar line at 12, the pattern's step 1 with it */
    reset();
    note(0, 0, 60, 100);
    start();
    run_to(T16(5) + 100);
    lens_get(&P, &l);
    P.song.meter = MET_34;
    meter_fit(&P, &l, MET_44, MET_34, 1);
    run_to(T16(11) + 100);
    CHECK(seq_bar_step(&S) == 11 && count(E_ON, 0) == 1);
    run_to(T16(12) + 100);
    CHECK(seq_bar_step(&S) == 0 && count(E_ON, 0) == 2 && near(on_n(1)->t, T16(12), 3));
    /* a change looped: a bar of S1, then S2's and S1's, back */
    reset();
    P.song.meter = MET_34;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    P.song.len = 3;
    for (int k = 0; k < 3; k++)
        P.song.slot[k].scene = k & 1, P.song.slot[k].rep = k == 0 ? 2 : 1;
    seq_loop_change(&S, 1, 1);
    run_to(T16(12) + 100);
    CHECK(S.song_pos == 1 && S.scene == 1);
    run_to(T16(35) + 100);
    CHECK(S.song_pos == 2);
    run_to(T16(36) + 100);
    CHECK(S.song_pos == 0);
    printf("ok %s\n", cur);
}



/* ---------------------------------------------------------------- a kit's hits: each sound its own chance and
 * tricks (LANE_HIT0 lanes into P.hit[]); the sounds without their own play by the step's, together */
static int nhit_used;
static void hit_set(int trk, int step, int sound, int cond, int comp, int cval, int comp2, int cval2)
{
    int ln = lane_alloc(P.lane, trk, 0, (int)(LANE_HIT0 + (unsigned)(sound - 1)), 0);
    hit_t *h = &P.hit[nhit_used];
    h->cond = (uint8_t)cond;
    h->comp = (uint8_t)comp;
    h->cval = (uint8_t)cval;
    h->comp2 = (uint8_t)comp2;
    h->cval2 = (uint8_t)cval2;
    P.lane[ln].val[step] = (uint8_t)nhit_used++;
}
static int hits_of(int sound, uint32_t from, uint32_t to)   /* track 1's drum hits of sound (1..) in [from, to) */
{
    int i, n = 0;
    for (i = 0; i < nev; i++)
        n += ev[i].kind == E_DRUM && ev[i].trk == 0 && ev[i].a == sound - 1 && ev[i].t >= from && ev[i].t < to;
    return n;
}
static ev_t *hit_n(int sound, int k)
{
    int i;
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_DRUM && ev[i].trk == 0 && ev[i].a == sound - 1 && k-- == 0)
            return &ev[i];
    return 0;
}
static void kit_reset(void)
{
    reset();
    nhit_used = 0;
    par[0][TP_ENGINE] = EG_DRUMLINE;
}

/* FILL, LAST, NOT FILL: the bar before a scene change (the song's, a cue), the pattern's last pass before it */
static int ons_in(int trk, int note, uint32_t a, uint32_t b)   /* track trk's notes (0: any) in sixteenths [a, b) */
{
    int i, n = 0;
    for (i = 0; i < nev; i++)
        n += ev[i].kind == E_ON && ev[i].trk == trk && (!note || ev[i].a == note) &&
             ev[i].t + L16 / 2 >= T16(a) && ev[i].t + L16 / 2 < T16(b);
    return n;
}
/* looping a change (seq_loop_change): the song from LEAD bars before a slot to 2 bars after it, again and again.
 * Scenes 0, 1, 2 play notes 60, 61, 62 on each bar's step 1; track 2's 2-bar pattern (70, 71) in scene 0 only */
static int bars_ok(const int *want, int n)       /* track 1's note on each bar's first sixteenth */
{
    int b;
    for (b = 0; b < n; b++)
        if (ons_in(0, want[b], (uint32_t)b * 16u, (uint32_t)b * 16u + 1u) != 1 || ons_in(0, 0, (uint32_t)b * 16u,
                                                                                    (uint32_t)b * 16u + 16u) != 1)
            return 0;
    return 1;
}
static void loop_song(int loop)
{
    int k;
    reset();
    for (k = 0; k < 3; k++) {
        pat_stw(&P, &P.pat[0][k], 0)->note[0] = (uint8_t)(60 + k);
        pat_stw(&P, &P.pat[0][k], 0)->vel = 100;
        P.scene[k].used = 1;
        P.scene[k].pat[0] = (uint8_t)k;
        P.scene[k].pat[1] = (uint8_t)(k ? 3 : 0);
    }
    tp_len_set(&P.pat[1][0], 32);
    note(1, 0, 70, 100);
    note(1, 16, 71, 100);
    P.song.len = 3;
    P.song.loop = (uint8_t)loop;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 4;
    P.song.slot[1].scene = 1;
    P.song.slot[1].rep = 2;
    P.song.slot[2].scene = 2;
    P.song.slot[2].rep = 4;
}
static void loop_go(int k, int lead)
{
    now = 0;
    seq_loop_change(&S, k, lead);
    seq_advance(&S, 0, &sink);
}
static void t_loop_change(void)
{
    static const int A[18] = {60, 60, 61, 61, 62, 62, 60, 60, 61, 61, 62, 62, 60, 60, 61, 61, 62, 62};
    static const int B[8] = {60, 60, 60, 60, 60, 60, 60, 60};
    static const int C[8] = {62, 62, 60, 60, 62, 62, 60, 60};
    static const int D[16] = {60, 60, 60, 60, 61, 61, 62, 62, 60, 60, 60, 60, 61, 61, 62, 62};
    cur = "loop change";
    /* into slot 3 (scene 2), 4 bars before: scene 0's last 2 bars, scene 1's 2, scene 2's first 2; each pass the
     * same, track 2 where it would be (its 2-bar pattern from its third bar: 70, then 71) */
    loop_song(0);
    loop_go(2, 4);
    run_to(T16(18 * 16) - L16 / 2);
    CHECK(bars_ok(A, 18));
    CHECK(ons_in(1, 70, 0, 1) == 1 && ons_in(1, 71, 16, 17) == 1 && ons_in(1, 70, 96, 97) == 1 &&
          ons_in(1, 71, 112, 113) == 1 && ons_in(1, 0, 32, 96) == 0);
    CHECK(S.cl_on && S.song_on);
    stop();
    CHECK(!S.cl_on);
    /* the first slot of a song that ends: no lead-in, its first 2 bars over and over (track 2 from its step 1) */
    loop_song(0);
    loop_go(0, 4);
    run_to(T16(8 * 16) - L16 / 2);
    CHECK(bars_ok(B, 8));
    CHECK(ons_in(1, 70, 0, 1) == 1 && ons_in(1, 71, 16, 17) == 1 && ons_in(1, 70, 32, 33) == 1);
    stop();
    /* the first slot of a looping song: the lead-in from its end (scene 2's last 2 bars) */
    loop_song(1);
    loop_go(0, 2);
    run_to(T16(8 * 16) - L16 / 2);
    CHECK(bars_ok(C, 8));
    stop();
    /* 8 bars asked, 6 there (the song's start): from its top */
    loop_song(0);
    loop_go(2, 8);
    run_to(T16(16 * 16) - L16 / 2);
    CHECK(bars_ok(D, 16));
    stop();
    /* a plain start after it: the song from its top, no loop */
    loop_song(0);
    S.song_on = 1;
    S.song_pos = 0;
    start();
    run_to(T16(12 * 16) - L16 / 2);
    CHECK(!S.cl_on && ons_in(0, 61, 64, 96) == 2 && ons_in(0, 62, 96, 192) == 4 && ons_in(0, 60, 96, 192) == 0);
    stop();
    printf("ok %s\n", cur);
}

/* the riser (riser_plan): a slot's RISE ends at its end, its TAIL runs from there; a rise reaches back across slots; none
 * when nothing is ahead */
static int rise_is(uint32_t six, int kind, int at, int len)
{
    run_to(T16(six) + L16 / 4);
    return S.rise_kind == kind && (!kind || (S.rise_at == at && S.rise_len == len));
}
static void t_riser(void)
{
    cur = "riser";
    reset();
    P.scene[1].used = 1;
    P.song.len = 3;
    P.song.loop = 0;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 4;
    P.song.slot[1].scene = 1;
    P.song.slot[1].rep = 1;
    P.song.slot[2].scene = 0;
    P.song.slot[2].rep = 4;
    P.song.slot[0].rise = 2;          /* 2 bars into slot 2, its tail a bar */
    slot_tail_set(&P.song.slot[0], 2);
    P.song.slot[1].rise = 3;          /* 4 bars into slot 3 (back across slot 2, into slot 1), its tail cut */
    S.song_on = 1;
    start();
    CHECK(rise_is(0, 0, 0, 0) && rise_is(15, 0, 0, 0));
    /* the rise into slot 3 reaches back 4 bars (slot 2 is one): from sixteenth 16; the nearer one, into slot 2,
     * takes over at its own start */
    CHECK(rise_is(16, 1, 0, 64) && rise_is(31, 1, 15, 64));
    CHECK(rise_is(32, 1, 0, 32) && rise_is(63, 1, 31, 32));
    /* slot 2 (a bar): its tail would run, but the rise into slot 3 goes on: the rise wins */
    CHECK(rise_is(64, 1, 48, 64) && rise_is(79, 1, 63, 64));
    CHECK(rise_is(80, 0, 0, 0) && rise_is(140, 0, 0, 0));   /* slot 3: cut, then nothing ahead (the song ends) */
    stop();
    CHECK(S.rise_kind == 0);
    /* a tail: slot 2 longer now, a bar of tail from its start */
    P.song.slot[1].rep = 8;
    P.song.slot[1].rise = 0;
    S.song_pos = 0;
    start();
    CHECK(rise_is(64, 2, 0, 16) && rise_is(79, 2, 15, 16) && rise_is(80, 0, 0, 0));
    stop();
    printf("ok %s\n", cur);
}

/* a song from before SONG_ENDS sounds the same once song_ends has turned it: what the riser did a sixteenth, as the plan
 * before it had it (old_rise: a slot's RISE led into it, its TAIL its own), over many songs of every shape */
static int old_rise(const song_t *sg, int k, uint32_t left, uint32_t gone, uint32_t bar)
{
    static const uint8_t RB[NRISE] = {0, 1, 2, 4};
    uint32_t tail;
    for (int j = k, n = 0; n < sg->len; n++) {
        if (++j >= sg->len) {
            if (!sg->loop)
                break;
            j = 0;
        }
        if (sg->slot[j].rise && left <= RB[sg->slot[j].rise] * bar)
            return (int)(1000000u + (RB[sg->slot[j].rise] * bar - left) * 1000u + RB[sg->slot[j].rise] * bar);
        if (left + sg->slot[j].rep * bar > 4u * METER_MAX)
            break;
        left += sg->slot[j].rep * bar;
    }
    tail = slot_tail(&sg->slot[k]);
    tail = tail < 2 ? tail * 4u : (tail - 1u) * bar;
    return sg->slot[k].rise && gone < tail ? (int)(2000000u + gone * 1000u + tail) : 0;
}
static void t_song_ends(void)
{
    uint32_t r = 1u;
    int rises = 0, tails = 0;
    cur = "song-ends";
    for (int c = 0; c < 400; c++) {
        song_t old;
        uint32_t six = 0, bar;
        int heard = 0, lap;
        reset();
#define R(n) ((r = r * 1664525u + 1013904223u) >> 16) % (uint32_t)(n)
        P.song.len = (uint8_t)(1 + R(5));
        P.song.loop = (uint8_t)(c & 1);
        P.song.meter = (uint8_t)(R(3) ? MET_44 : MET_34);
        for (int k = 0; k < P.song.len; k++) {
            P.song.slot[k].rep = (uint8_t)(1 + R(3));
            P.song.slot[k].rise = (uint8_t)(R(2) ? R(4) : 0);
            slot_tail_set(&P.song.slot[k], (int)(R(4)));   /* (a tail without a riser too) */
        }
#undef R
        P.song.ends = 0;
        old = P.song;
        song_ends(&P.song);
        CHECK(P.song.ends == SONG_ENDS && P.song.len == old.len && P.song.loop == old.loop && P.song.meter == old.meter);
        for (int k = 0; k < P.song.len; k++)
            CHECK(!slot_cut(&P.song.slot[k]) && P.song.slot[k].rep == old.slot[k].rep);
        {
            song_t twice = P.song;
            song_ends(&twice);
            CHECK(!memcmp(&twice, &P.song, sizeof twice));   /* (once) */
        }
        bar = seq_bar_six(&P);
        S.song_on = 1;
        start();
        for (lap = 0; lap < (old.loop ? 2 : 1); lap++)
            for (int k = 0; k < old.len; k++)
                for (uint32_t i = 0; i < old.slot[k].rep * bar; i++, six++) {
                    int want = old_rise(&old, k, old.slot[k].rep * bar - i, i, bar), got;
                    if (want / 1000000 == 2 && !heard)
                        want = 0;     /* (a tail no riser came before: fx_riser plays none) */
                    run_to((uint32_t)(((uint64_t)six * 11025u) / 2u) + L16 / 4);
                    got = S.rise_kind ? S.rise_kind * 1000000 + S.rise_at * 1000 + S.rise_len : 0;
                    if (got / 1000000 == 2 && !heard)
                        got = 0;
                    heard = got != 0;
                    rises += got / 1000000 == 1;
                    tails += got / 1000000 == 2;
                    CHECK(got == want && !S.cut);
                }
        stop();
    }
    CHECK(rises > 1000 && tails > 1000);
    printf("ok %s\n", cur);
}

/* the cut at a song slot's end (#126): a held note ends as it starts, an arp stops, a key still plays, the next slot starts
 * on time */
static void t_song_cut(void)
{
    cur = "song-cut";
    for (int c = 0; c < 4; c++) {                 /* no cut; 1 beat; a bar; 1 beat on an arp */
        const int cut = c == 0 ? 0 : c == 2 ? 3 : 1, from = c == 0 ? 32 : c == 2 ? 16 : 28;
        int late = 0;
        reset();
        P.scene[1] = P.scene[0];
        P.scene[1].used = 1;
        if (c == 3) {
            par[0][TP_PLAYER] = PL_ARP;
            par[0][TP_AP1] = 64;
            par[0][TP_P1] = 7;
            par[0][TP_P3] = 1;
        }
        note(0, 0, 60, 100);
        pat_stw(&P, &P.pat[0][0], 0)->len = 60;   /* (held for the whole bar) */
        P.song.len = 2;
        P.song.slot[0].rep = 2;
        P.song.slot[1].scene = 1;
        P.song.slot[1].rep = 1;
        slot_tail_set(&P.song.slot[0], cut);
        S.song_on = 1;
        start();
        run(33 * L16);
        for (int i = 0; i < nev; i++)
            if (ev[i].kind == E_ON && ev[i].t > ev[0].t + (uint32_t)from * L16 - 100 && ev[i].t < ev[0].t + 32u * L16 - 100)
                late++;
        CHECK(late == 0 || c == 0);
        CHECK(count(E_ON, 0) >= (c == 2 ? 2 : 3));
        CHECK(near(on_n(count(E_ON, 0) - 1)->t - on_n(0)->t, 32 * L16, 300));   /* the next slot, on time */
        if (c == 1)                               /* the note held through the bar: off as the cut starts */
            CHECK(near(nth(E_OFF, 0, 1)->t - on_n(0)->t, 28 * L16, 300));
    }
    printf("ok %s\n", cur);
}

/* a song of slot 1 (scene 1, `rep` bars, its end `cut`), then slot 2 (scene 2: pattern 2 on every track) of `rep2` bars */
static void cut_song(int rep, int cut, int rep2)
{
    for (int t = 0; t < NSEQT; t++)
        P.scene[1].pat[t] = 1;
    P.scene[1].used = 1;
    P.song.len = 2;
    P.song.loop = 0;
    P.song.slot[0].rep = (uint8_t)rep;
    P.song.slot[1].scene = 1;
    P.song.slot[1].rep = (uint8_t)rep2;
    slot_tail_set(&P.song.slot[0], cut);
    S.song_on = 1;
}
static step_t *st2(int trk, int step) { return pat_stw(&P, &P.pat[trk][1], step); }   /* slot 2's */
static int sounds(const ev_t *e) { return e->kind == E_ON || e->kind == E_DRUM || (e->kind == E_MIDI && (e->a & 0xF0) == 0x90); }
static int in_span(uint32_t a, uint32_t b)       /* the notes and hits from sample a up to b (each 40 early at most) */
{
    int n = 0;
    for (int i = 0; i < nev; i++)
        n += sounds(&ev[i]) && ev[i].t + 40 >= a && ev[i].t + 40 < b;
    return n;
}
static void midi_balanced(void)                   /* every MIDI note on had its off */
{
    int on[16][128] = {{0}};
    for (int i = 0; i < nev; i++)
        if (ev[i].kind == E_MIDI && ((ev[i].a & 0xE0) == 0x80))
            on[ev[i].a & 15][ev[i].b & 127] += (ev[i].a & 0x10) && ev[i].c ? 1 : on[ev[i].a & 15][ev[i].b & 127] ? -1 : 0;
    for (int c = 0; c < 16; c++)
        for (int n = 0; n < 128; n++)
            CHECK(!on[c][n]);
}

/* the cut's edges (ours): what a step has under way ends with its start (ratchets, a kit's too, a strum's roll), a step
 * nudged out of it is as quiet as one in it, one played late into it too, and the next slot's step 1 nudged ahead of the
 * bar line plays */
static void t_song_cut_edges(void)
{
    cur = "song-cut-edges";
    /* a ratchet of 8 over a bar: the hits before the last beat, then none; the same on a kit */
    for (int kit = 0; kit < 2; kit++) {
        reset();
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        if (kit)
            par[0][TP_ENGINE] = EG_DRUMLINE;
        P.pat[0][0].scale = TS_16;
        note(0, 0, kit ? 2 : 60, 100);
        st(0, 0)->comp = SC_MULTIPLY;
        st(0, 0)->cval = 7;
        cut_song(1, 1, 1);
        start();
        run(16 * L16 - 200);
        CHECK(count(kit ? E_DRUM : E_ON, 0) == 6 && !in_span(T16(12), T16(16)));
        midi_balanced();
    }
    /* a strum rolled over the bar */
    reset();
    P.pat[0][0].scale = TS_16;
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 16;               /* (a quarter of the bar between its notes: 0, 4, 8, 12) */
    for (int i = 0; i < SN; i++)
        st(0, 0)->note[i] = (uint8_t)(60 + 4 * i);
    st(0, 0)->vel = 100;
    st(0, 0)->len = 60;
    cut_song(1, 2, 1);
    start();
    run(16 * L16 - 200);
    CHECK(count(E_ON, 0) == 2 && !in_span(T16(8), T16(16)));
    CHECK(count(E_OFF, 0) == 2);
    /* nudged early out of the cut (12: half a step ahead), and slot 2's step 1 the same */
    for (int cut = 0; cut < 2; cut++) {
        reset();
        note(0, 12, 60, 100);
        st(0, 12)->nudge = -12;
        note(0, 11, 62, 100);
        st2(0, 0)->note[0] = 72;
        st2(0, 0)->vel = 100;
        st2(0, 0)->nudge = -12;
        cut_song(1, cut, 1);
        start();
        run(17 * L16);
        CHECK(count(E_ON, 0) == 3 - cut && on_n(0)->a == 62);
        CHECK(on_n(2 - cut)->a == 72 && near(on_n(2 - cut)->t, T16(15) + L16 / 2, 40));
    }
    /* a step before the cut, late into it (3-sixteenth steps: the one at 27 plays at 28.5); and the cut's last, swung and
     * nudged onto the line where the pattern goes on */
    for (int cut = 0; cut < 2; cut++) {
        reset();
        P.pat[0][0].scale = TS_3;
        note(0, 9, 60, 100);
        st(0, 9)->nudge = 12;
        cut_song(2, cut, 1);
        start();
        run(32 * L16 - 200);
        CHECK(count(E_ON, 0) == 1 - cut && (cut || near(on_n(0)->t, T16(28) + L16 / 2, 40)));
        reset();
        S.groove_type = GR_SWING;
        P.pat[0][0].groove = 99;
        note(0, 15, 60, 100);
        st(0, 15)->nudge = 12;
        cut_song(1, cut, 1);
        P.scene[1].pat[0] = 0;
        start();
        run(20 * L16);
        CHECK(cut ? count(E_ON, 0) == 0 : count(E_ON, 0) == 1 && on_n(0)->t > T16(16) - L16 / 4);
    }
    /* a slot all cut: its step 1 nudged ahead of the line is quiet, and the slot after it plays */
    reset();
    note(0, 0, 60, 100);
    st2(0, 0)->note[0] = 72;
    st2(0, 0)->vel = 100;
    st2(0, 0)->nudge = -12;
    cut_song(1, 0, 1);
    slot_tail_set(&P.song.slot[1], 3);
    P.song.slot[2] = P.song.slot[0];
    P.song.len = 3;
    start();
    run(33 * L16);
    CHECK(count(E_ON, 0) == 2 && on_n(1)->a == 60 && near(on_n(1)->t, T16(32), 40));
    /* a scene cued over the song comes at the next bar line: no cut there, its step 1 ahead of the line plays */
    reset();
    P.scene[2] = P.scene[0];
    P.scene[2].used = 1;
    P.scene[2].pat[0] = 1;
    st2(0, 0)->note[0] = 72;
    st2(0, 0)->vel = 100;
    st2(0, 0)->nudge = -12;
    cut_song(2, 3, 1);
    start();
    run(4 * L16);
    seq_cue_scene(&S, 2, 0);
    run(20 * L16);
    CHECK(count(E_ON, 0) == 1 && near(on_n(0)->t, T16(15) + L16 / 2, 40) && !S.cut && !S.song_on);
    printf("ok %s\n", cur);
}

/* a key plays through the cut, an arp on held keys goes on and its note is not cut short; a muted track, the mute throw, a
 * fill and the ghosts are as the cut has them; the FOLLOW track's quiet steps still set the chord */
static void t_song_cut_live(void)
{
    int n, before;
    cur = "song-cut-live";
    reset();
    par[1][TP_PLAYER] = PL_ARP;
    par[1][TP_P1] = 2;
    note(0, 0, 60, 100);
    note(0, 12, 62, 100);
    note(2, 13, 64, 100);
    P.scene[0].mute = 1u << 2;                   /* (T3 muted: its step in the cut is no ghost) */
    par[AUX_BRAIN][TP_E1] = 1;                   /* (FOLLOW T1) */
    cut_song(1, 1, 1);
    seq_key(&S, 1, 48, 1, 100);
    start();
    run_to(T16(12) - 300);
    before = count(E_ON, 1);
    CHECK(before > 0 && S.cut == 0);
    n = count(E_OFF, 1);
    run_to(T16(12) + 100);
    CHECK(S.cut == 1 && count(E_OFF, 1) <= n + 1);
    seq_key(&S, 3, 50, 1, 100);
    run_to(T16(16) - 300);
    CHECK(count(E_ON, 0) == 1 && count(E_ON, 3) == 1 && count(E_OFF, 3) == 0);
    CHECK(count(E_ON, 1) > before && count(E_GHOST, -1) == 0);
    CHECK((S.brain_chord & 0xFFu) % 12 == 2);      /* (the step at 12 was quiet: its chord) */
    run_to(T16(16) + 100);
    CHECK(S.cut == 0 && S.playing && S.song_pos == 1);
    /* a note of it under way as the cut starts goes on to its own end */
    for (int cut = 0, len = 0; cut < 2; cut++) {
        const ev_t *e = 0;
        reset();
        par[1][TP_PLAYER] = PL_ARP;
        par[1][TP_P1] = 3;                       /* (64 ticks: a note from 10.67 to 13.33) */
        par[1][TP_AP1] = 127;
        cut_song(1, cut, 1);
        seq_key(&S, 1, 48, 1, 100);
        start();
        run(16 * L16);
        for (int i = 0; i < nev; i++)
            if (ev[i].kind == E_ON && ev[i].trk == 1 && ev[i].t < T16(12))
                e = &ev[i];
        CHECK(e && off_of(e) && off_of(e)->t > T16(12) + 1000);
        CHECK(!cut || (int)(off_of(e)->t - e->t) == len);
        len = (int)(off_of(e)->t - e->t);
    }
    printf("ok %s\n", cur);
}

/* starts, stops and loops around a cut, and the time signature's beats and bars */
static void t_song_cut_place(void)
{
    static const struct { uint8_t meter, cut, six; } M[] = {
        {MET_44, 1, 4}, {MET_44, 2, 8}, {MET_44, 3, 16}, {MET_34, 1, 4}, {MET_34, 3, 12}, {MET_68, 1, 2}, {MET_68, 2, 4},
        {MET_68, 3, 12}, {MET_78, 2, 4}, {MET_78, 3, 14}, {MET_128, 3, 24}, {MET_74, 2, 8}};
    cur = "song-cut-place";
    for (unsigned i = 0; i < sizeof M / sizeof M[0]; i++) {
        uint32_t bar;
        reset();
        P.song.meter = M[i].meter;
        bar = seq_bar_six(&P);
        for (int k = 0; k < 64; k++)
            note(0, k, 60, 100);
        P.pat[0][0].nst = 64;
        cut_song(2, M[i].cut, 1);
        P.scene[1].pat[0] = 0;
        start();
        run((2 * bar + 1) * L16);
        CHECK(count(E_ON, 0) == (int)(2 * bar - M[i].six + 1));
        CHECK(!in_span(T16(2 * bar - M[i].six), T16(2 * bar)));
        CHECK(near(on_n(count(E_ON, 0) - 1)->t, T16(2 * bar), 40));
    }
    /* a Song Position inside the cut, stopped there, then from the top */
    reset();
    for (int k = 0; k < 16; k++)
        note(0, k, 60, 100);
    cut_song(1, 2, 1);
    P.scene[1].pat[0] = 0;
    seq_song_position(&S, 10);
    seq_continue(&S);
    run(2 * L16);
    CHECK(S.cut == 1 && count(E_ON, 0) == 0);
    stop();
    CHECK(S.cut == 0);
    nev = 0;
    S.song_pos = 0;
    start();
    run(8 * L16 - 300);
    CHECK(S.cut == 0 && count(E_ON, 0) == 8);
    run(2 * L16);
    CHECK(S.cut == 1 && count(E_ON, 0) == 8);
    stop();
    nev = 0;
    seq_song_position(&S, 10);
    seq_continue(&S);
    run(7 * L16 - 300);
    CHECK(count(E_ON, 0) == 1 && near(on_n(0)->t, now + 300 - L16, 100));   /* (the slot after, at the line) */
    /* the last slot's cut, the song over: silence, then the stop */
    reset();
    for (int k = 0; k < 16; k++)
        note(0, k, 60, 100);
    cut_song(1, 0, 1);
    P.scene[1].pat[0] = 0;
    slot_tail_set(&P.song.slot[1], 1);
    start();
    run(34 * L16);
    CHECK(count(E_ON, 0) == 28 && !S.playing && !S.cut);
    /* a change looped over it: the cut each time round, slot 2 each time on time */
    reset();
    for (int k = 0; k < 16; k++)
        note(0, k, 60, 100);
    cut_song(4, 1, 4);
    P.scene[1].pat[0] = 0;
    seq_loop_change(&S, 1, 2);
    now = 0;
    seq_advance(&S, 0, &sink);
    run(2 * 64 * L16 - 300);
    CHECK(count(E_ON, 0) == 2 * 60);
    for (uint32_t k = 0; k < 2; k++)
        CHECK(!in_span(T16(64 * k + 28), T16(64 * k + 32)) && in_span(T16(64 * k + 32), T16(64 * k + 33)) == 1);
    printf("ok %s\n", cur);
}

/* the arp's HITS over its STEPS (LOOM c52e66be): a Euclidean rhythm for the chord; the order waits at a rest */
static void hits_arp(int hits, int steps)
{
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_AP1] = 127;                 /* (the longest gate: a rest is still silent) */
    par[0][TP_P1] = 7;
    par[0][TP_P3] = 1;
    par[0][TP_RUP] = (uint8_t)hits;
    S.player[0].arp_steps = (uint8_t)(steps - 1);
}
static void t_arp_hits(void)
{
    static const uint8_t AT[6] = {0, 3, 6, 8, 11, 14}, NT[3] = {60, 64, 67};
    cur = "arp-hits";
    /* 3 over 8 plays x..x..x. and the order waits at a rest: C E G, then C on step 9; a new key starts the rhythm again;
     * as many hits as steps, more (STEPS turned down since), or none, is every step. Stopped and playing. A note never
     * sounds past its gate, here to the next step, and its MIDI ends with it */
    for (int c = 0; c < 10; c++) {
        const int all = c % 5 < 3, playing = c >= 5;
        uint32_t i0;
        hits_arp(c % 5 == 0 ? 0 : c % 5 == 1 ? 8 : c % 5 == 2 ? 13 : 3, 8);
        S.send_notes = 1;
        par[0][TP_CHAN] = 1;
        if (c % 5 == 4)
            par[0][TP_P4] = 1;            /* (held on: the keys let go at once) */
        if (playing)
            start();
        nev = 0;
        for (int i = 0; i < 3; i++)
            seq_key(&S, 0, NT[i], 1, 100);
        if (c % 5 == 4)
            for (int i = 0; i < 3; i++)
                seq_key(&S, 0, NT[i], 0, 0);
        run(16 * L16 - L16 / 2);
        CHECK(count(E_ON, 0) == (all ? 16 : 6));
        for (int i = 0; i < (all ? 16 : 6); i++) {
            const ev_t *f = off_of(on_n(i));
            CHECK(on_n(i)->a == NT[i % 3] && near(on_n(i)->t - on_n(0)->t, (uint32_t)(all ? i : AT[i]) * L16, 9));
            CHECK((all && i == 15) || (f && near(f->t - on_n(i)->t, L16, 9)));
        }
        if (c % 5 == 4)
            continue;
        for (int i = 0; i < 3; i++)
            seq_key(&S, 0, NT[i], 0, 0);
        run(2 * L16);
        midi_balanced();
        nev = 0;
        i0 = now;
        seq_key(&S, 0, 60, 1, 100);
        run(3 * L16 + L16 / 2);
        CHECK(all || count(E_ON, 0) == (playing ? 1 : 2));
        CHECK(on_n(0)->t - i0 <= (playing ? L16 / 2 + 40 : 40));   /* (at once, or on the next sixteenth) */
        CHECK(!playing || all || on_grid(on_n(0), 1, 1));
    }
    /* let go in the middle of the rhythm: the next key starts it again, on a hit */
    hits_arp(3, 8);
    seq_key(&S, 0, 60, 1, 100);
    run(4 * L16 + L16 / 2);
    seq_key(&S, 0, 60, 0, 0);
    run(100);
    nev = 0;
    seq_key(&S, 0, 60, 1, 100);
    run(100);
    CHECK(count(E_ON, 0) == 1);
    /* a short gate: the note ends there, not at the next hit; a rest is no attack for the page's keys, and stereo
     * alternates from note to note */
    hits_arp(3, 8);
    par[0][TP_AP1] = 32;
    par[0][TP_AP4] = 1;
    seq_key(&S, 0, 60, 1, 100);
    run(16 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 6 && S.player[0].arp_att == 6 && !S.player[0].arp_note && count(E_PAN, 0) == 6);
    for (int i = 0; i < 6; i++)
        CHECK(near(off_of(on_n(i))->t - on_n(i)->t, L16 * 32 / 127, 9) && nth(E_PAN, 0, i)->a == (i & 1 ? -20 : 20));
    /* a chord on a step: the rhythm counts from the step, each time it comes */
    hits_arp(3, 8);
    note(0, 4, 60, 100);
    pat_stw(&P, &P.pat[0][0], 4)->note[1] = 64;
    pat_stw(&P, &P.pat[0][0], 4)->len = 20;       /* 5 steps */
    start();
    run(31 * L16);
    CHECK(count(E_ON, 0) == 4);
    for (int i = 0; i < 4; i++)
        CHECK(near(on_n(i)->t, T16(i < 2 ? 4 + AT[i] : 20 + AT[i - 2]), 9) && on_n(i)->a == (i % 2 ? 64 : 60));
    /* KEYS chords: the chord's notes, one a hit */
    hits_arp(3, 8);
    S.player[0].arp_chords = 1;
    S.player[0].nchord = 3;
    memcpy(S.player[0].chord, NT, 3);
    seq_key(&S, 0, 62, 1, 100);
    run(8 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 3 && on_n(0)->a == 62 && on_n(1)->a == 65 && on_n(2)->a == 69);
    /* the pedal: the keys up, the rhythm goes on; the pedal up, it ends */
    hits_arp(3, 8);
    seq_pedal(&S, 0, 1);
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 60, 0, 0);
    run(8 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 3);
    seq_pedal(&S, 0, 0);
    run(8 * L16);
    CHECK(count(E_ON, 0) == 3 && count(E_OFF, 0) == 3);
    /* a chord rolled in: the first note chosen again (arp_again) is the same step, its hit counted once */
    hits_arp(3, 8);
    seq_key(&S, 0, 64, 1, 100);
    run(441);
    seq_key(&S, 0, 60, 1, 100);
    seq_key(&S, 0, 67, 1, 100);
    run(9 * L16);
    CHECK(count(E_ON, 0) == 5 && on_n(1)->a == 60 && on_n(2)->a == 64 && near(on_n(2)->t - on_n(0)->t, 3 * L16, 9) &&
          near(on_n(3)->t - on_n(0)->t, 6 * L16, 9) && near(on_n(4)->t - on_n(0)->t, 8 * L16, 9));
    printf("ok %s\n", cur);
}

/* HITS keep their place on the grid: a stall that skips points of it (arp_fire's catch-up) counts them, a change of rate
 * goes on in the new steps, and the look-ahead moves nothing */
static void t_arp_hits_grid(void)
{
    cur = "arp-hits-grid";
    /* t_arp_catchup's first case: 60 BPM, then 150 with the countdown stale, so point 72 is skipped, nothing played. With
     * 1 hit over 4 the notes are on points 0, 288, 576 .. all the same */
    for (int hits = 0; hits < 2; hits++) {
        int n;
        hits_arp(hits, 4);
        S.bpm = 60;
        par[0][TP_P1] = 2;                        /* 72 ticks */
        start();
        seq_key(&S, 0, 60, 1, 100);
        run_blocks(10000u);
        S.bpm = 150;
        run_blocks(200000u);
        CHECK(S.player[0].arp_pos / 72u % 4u == S.player[0].arp_st && S.player[0].arp_pos % 72u == 0);
        n = count(E_ON, 0);
        CHECK(hits ? n >= 4 : (uint32_t)n == S.player[0].arp_pos / 72u - 1u);   /* (none: every point but the skipped) */
        for (int k = 0; hits && k < n; k++)
            CHECK(near(on_n(k)->t, (uint32_t)catchup_at(288u * (uint32_t)k), SEQ_NEAR_T));
    }
    /* the rate turned from 1/16 to 1/32 after the second hit: the steps after it at the new rate */
    hits_arp(3, 8);
    par[0][TP_AP1] = 32;
    start();
    seq_key(&S, 0, 60, 1, 100);
    run_to(T16(3) + L16 / 2);                     /* (the hits on 0 and 3; step 4 is next, on the sixteenth 4) */
    par[0][TP_P1] = 9;
    run_to(T16(12) - 200);
    CHECK(all_on_grid(0, 1, 2) >= 5);
    {
        int gap[8], n = count(E_ON, 0);
        for (int i = 1; i + 1 < n && i < 8; i++)
            gap[i] = (int)((on_n(i + 1)->t - on_n(i)->t + L16 / 4) / (L16 / 2));
        CHECK(gap[2] == 2 && gap[3] == 3 && gap[4] == 3 && gap[5] == 2);   /* (x..x..x. at a half sixteenth a step) */
    }
    printf("ok %s\n", cur);
}

/* TP_RUP is HITS to an arp and octaves up to random: a lock's value is the step's own player's, and the track's knob is
 * no value of the other player's */
static void t_arp_hits_locks(void)
{
    int k;
    cur = "arp-hits-locks";
    /* a random track's octaves up are no hits on a step locked to the arp */
    hits_arp(2, 8);
    par[0][TP_PLAYER] = PL_RAND;
    P.lane[0].used = 1;
    P.lane[0].trk = 0;
    P.lane[0].pat = 0;
    P.lane[0].param = TP_PLAYER;
    memset(P.lane[0].val, PL_ARP, sizeof P.lane[0].val);
    note(0, 0, 60, 100);
    pat_stw(&P, &P.pat[0][0], 0)->len = 32;
    start();
    run(8 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 8);
    /* and an arp's hits no octaves on a step locked to random; the most HITS a lock can hold there is three octaves */
    for (int c = 0; c < 2; c++) {
        int hi = 0;
        hits_arp(16, 16);
        k = lane_alloc(P.lane, 0, 0, TP_PLAYER, 0);
        memset(P.lane[k].val, PL_RAND, PAGE_STEPS);
        if (c) {
            k = lane_alloc(P.lane, 0, 0, TP_RUP, 0);
            memset(P.lane[k].val, ARP_STEPS, PAGE_STEPS);
        }
        par[0][TP_P1] = 127;                      /* (every step) */
        par[0][TP_P2] = 127;
        par[0][TP_AP2] = 16;
        par[0][TP_P4] = 0;
        for (int i = 0; i < 16; i++)
            note(0, i, 60, 100);
        start();
        run(64 * L16);
        CHECK(count(E_ON, 0) > 60);
        for (int i = 0; i < count(E_ON, 0); i++)
            hi = on_n(i)->a > hi ? on_n(i)->a : hi;
        CHECK(c ? hi >= 72 && hi < 108 : hi < 72);
    }
    /* HITS locked on a step: that step's arp alone */
    hits_arp(0, 8);
    note(0, 0, 60, 100);
    note(0, 8, 60, 100);
    st(0, 0)->len = st(0, 8)->len = 32;
    k = lane_alloc(P.lane, 0, 0, TP_RUP, 0);
    for (int i = 0; i < 8; i++)
        P.lane[k].val[i] = 3;
    start();
    run(16 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 3 + 8);
    printf("ok %s\n", cur);
}

/* the song's cut: an arp on held keys goes on through it, rests and all; a step's ends */
static void t_arp_hits_cut(void)
{
    cur = "arp-hits-cut";
    for (int held = 0; held < 2; held++) {
        hits_arp(3, 8);
        for (int p = 0; p < 16; p += 8)
            if (!held)
                note(0, p, 60, 100), st(0, p)->len = 32;
        P.scene[1].pat[0] = 0;
        cut_song(1, 3, 1);                        /* (a slot of a bar, all of it cut, then another) */
        P.song.slot[0].rep = 2;
        start();
        if (held)
            seq_key(&S, 0, 60, 1, 100);
        run_to(T16(32) - 300);
        CHECK(count(E_ON, 0) == (held ? 12 : 6));   /* (6 a bar; the second bar is the cut's) */
        if (held)
            seq_key(&S, 0, 60, 0, 0), run(100);
        CHECK(count(E_OFF, 0) == count(E_ON, 0));
    }
    printf("ok %s\n", cur);
}

/* the cut takes away the steps in it and nothing else: random patterns on eight tracks (every scale, nudges, lengths,
 * ratchets, flams, pulses, holds, swing, a kit with a drum's own length, MIDI out), with the cut against without. Nothing
 * of slot 1 sounds in the cut and nothing it held is on; every note and hit before the cut, and of slot 2, comes at the
 * same sample */
static ev_t cut_a[20000];
static void t_song_cut_random(void)
{
    uint32_t r = 7u, lost = 0, kept = 0;
#define R(n) (((r = r * 1664525u + 1013904223u) >> 16) % (uint32_t)(n))
    cur = "song-cut-random";
    for (int c = 0; c < 200; c++) {
        const uint32_t seed = r = r * 1664525u + 1013904223u;
        const int cut = 1 + c % 3;
        const uint32_t end = T16(32), from = end - (cut == 3 ? 16u : 4u * (uint32_t)cut) * L16;
        int na = 0;
        for (int pass = 0; pass < 2; pass++) {
            static const uint8_t TRICK[] = {SC_MULTIPLY, SC_FLAM, SC_PULSE, SC_HOLD, SC_NONE, SC_NONE};
            r = seed;
            reset();
            S.send_notes = 1;
            S.groove_type = GR_SWING;
            par[0][TP_ENGINE] = EG_DRUMLINE;
            for (int t = 0; t < NTRK; t++) {
                par[t][TP_CHAN] = (uint8_t)(t & 1);
                if (t && !R(4))
                    par[t][TP_PLAYER] = PL_STRUM, par[t][TP_P1] = (uint8_t)R(64);
                for (int p = 0; p < 2; p++) {
                    tpat_t *tp = &P.pat[t][p];
                    tp->scale = (uint8_t)R(NTS);
                    tp->groove = (int8_t)R(100);
                    for (int k = 0; k < 16; k++) {
                        step_t *x = pat_stw(&P, tp, k);
                        const int n = (int)R(4), tr = (int)R(6), v = (int)R(8), nu = (int)R(25) - 12, l = (int)R(40);
                        if (n)
                            continue;
                        if (!t)
                            kit_add(x, 1 + 6 * p + (int)R(5));   /* (sounds 1-5 slot 1's, 7-11 slot 2's) */
                        else
                            x->note[0] = (uint8_t)(40 + 40 * p + (int)R(20));
                        x->vel = 100;
                        x->nudge = (int8_t)nu;
                        x->len = (uint8_t)l;
                        x->comp = TRICK[tr];
                        x->cval = (uint8_t)v;
                    }
                }
            }
            {
                int k = lane_alloc(P.lane, 0, 0, LANE_DLEN, 0), snd = (int)R(5);
                memset(P.lane[k].val, LOCK_NONE, PAGE_STEPS);
                P.lane[k].val[snd] = (uint8_t)(1 + R(12));
            }
            cut_song(2, pass ? cut : 0, 1);
            start();
            run_blocks(48 * L16 - 400);
            stop();
            midi_balanced();
            if (!pass) {
                CHECK(nev < 20000);
                memcpy(cut_a, ev, (size_t)(na = nev) * sizeof ev[0]);
            }
        }
#define NEXT(e) ((e)->kind == E_DRUM ? (e)->a >= 6 : (e)->a >= 80)   /* (slot 2's: as the patterns above are made) */
        for (int i = 0; i < nev; i++) {           /* the cut's run: nothing of slot 1's in it */
            const ev_t *e = &ev[i];
            if (e->kind != E_ON && e->kind != E_DRUM)
                continue;
            if (!NEXT(e)) {
                CHECK(e->t + 40 < from || e->t + 40 >= end);
                if (e->kind == E_ON && e->t < from) {
                    const ev_t *f = off_of(e);
                    CHECK(f && f->t <= from + 40);
                }
            }
            {
                int k = 0;
                while (k < na && !(cut_a[k].kind == e->kind && cut_a[k].t == e->t && cut_a[k].trk == e->trk && cut_a[k].a == e->a))
                    k++;
                CHECK(k < na || (par[e->trk][TP_PLAYER] == PL_STRUM && e->t < from));   /* (what it plays, the other did;
                                                   * a roll goes on where the next step, the cut's, had ended it) */
            }
            kept++;
        }
        for (int i = 0; i < na; i++) {            /* and what it left out was the cut's */
            const ev_t *e = &cut_a[i];
            int k = 0;
            if (e->kind != E_ON && e->kind != E_DRUM)
                continue;
            while (k < nev && !(ev[k].kind == e->kind && ev[k].t == e->t && ev[k].trk == e->trk && ev[k].a == e->a))
                k++;
            if (k < nev)
                continue;
            lost++;
            CHECK(!NEXT(e));
            CHECK(e->t + L16 * 16 + 40 >= from);  /* (a cut's step nudged ahead: half a step of the slowest scale at most) */
        }
    }
    CHECK(lost > 1000 && kept > 10000);
#undef NEXT
#undef R
    printf("ok %s\n", cur);
}

/* ------------------------------------------------------- the MOD track --- */
#define BAR (16u * L16)
static int lock_val(int trk, int param, uint32_t t)   /* the last lock sent to (trk, param) by time t, -1 none */
{
    int v = -1;
    for (int i = 0; i < nev && ev[i].t <= t; i++)
        if (ev[i].kind == E_LOCK && ev[i].trk == trk && ev[i].a == param)
            v = ev[i].b;
    return v;
}
static int locks_in(int trk, int param, uint32_t from, uint32_t to)   /* locks sent to (trk, param) in [from, to) */
{
    int n = 0;
    for (int i = 0; i < nev; i++)
        n += ev[i].kind == E_LOCK && ev[i].trk == trk && ev[i].a == param && ev[i].t >= from && ev[i].t < to;
    return n;
}
static void mrun_to(uint32_t t) { mrun(t > now ? t - now : 0); }
/* MOD pattern pat: len steps of scale; scene sc plays it */
static int mod_lane(int pat, int len, int scale, int sc, int tgt, int param, int glide)
{
    int k;
    md_len_set(&P.mod[pat], len);
    P.mod[pat].scale = (uint8_t)scale;
    P.scene_mod[sc] = (uint8_t)(pat + 1);
    k = mod_lane_add(P.lane, pat, tgt, param, glide);
    if (k < 0)
        fail("mod_lane_add");
    return k;
}
/* a MOD pattern past 64 steps (format 37): its values past step 64 in its later pages' lanes; a glide across a page */
static void t_mod_pages(void)
{
    int k, j;
    cur = "mod pages";
    reset();
    par[0][TP_CUT] = 64;
    k = mod_lane(0, 256, TS_1, 0, 0, TP_CUT, 1);     /* 256 sixteenths: 20 on step 1, 100 on step 129, 40 on 201 */
    P.lane[k].val[0] = 20;
    j = mod_lane_pgw(P.lane, k, 128);
    CHECK(j >= 0 && j != k && lane_page(&P.lane[j]) == 2 && mod_lane_pgw(P.lane, k, 150) == j);
    P.lane[j].val[LV(128)] = 100;
    P.lane[mod_lane_pgw(P.lane, k, 200)].val[LV(200)] = 40;
    {
        uint8_t ix[NMODL];
        CHECK(mod_lanes(P.lane, 0, ix) == 1 && ix[0] == k && mod_val_at(P.lane, k, 128) == 100 &&
              mod_val_at(P.lane, k, 64) == LOCK_NONE && lane_count(P.lane) == 3);
    }
    start();
    mrun(257 * L16 + 100);
    CHECK(lock_val(0, TP_CUT, 0) == 20);
    CHECK(abs(lock_val(0, TP_CUT, 64 * L16 + 32) - 60) <= 1);   /* half way to step 129 (across the second page) */
    CHECK(lock_val(0, TP_CUT, 128 * L16 + 100) == 100);
    CHECK(lock_val(0, TP_CUT, 200 * L16 + 150) == 40);
    CHECK(lock_val(0, TP_CUT, 256 * L16 + 200) == 20);          /* the next pass */
    stop();
    {                                                           /* retargeted: every page's lane goes with it */
        const int r = mod_lane_retarget(P.lane, k, 0, TP_RES);
        CHECK(r == k && P.lane[j].param == TP_RES && lane_page(&P.lane[j]) == 2 && mod_val_at(P.lane, k, 128) == 100 &&
              mod_val_at(P.lane, k, 200) == 40 && lane_count(P.lane) == 3);
    }
    mod_lane_drop(P.lane, k, 1);                                /* wiped: the values gone, the lanes kept */
    CHECK(lane_count(P.lane) == 3 && mod_val_at(P.lane, k, 128) == LOCK_NONE && mod_val_at(P.lane, k, 0) == LOCK_NONE);
    mod_lane_drop(P.lane, k, 0);                                /* removed: every page's lane */
    CHECK(lane_count(P.lane) == 0);
    printf("ok %s\n", cur);
}
/* patterns past 64 steps (landing: variable patterns, upstream eb608ea): 256 steps play and wrap, a jump to beat 51, a lock
 * held across a page's end and a ramp across it (Task 3's cases, which 64 steps could not run), REC growing to 256, a page
 * past a shortened length taken back with its locks */
static void t_long_pages(void)
{
    ev_t *on, *lk;
    tpat_t *tp = &P.pat[0][0];
    int k, i, n20 = 0, n90 = 0, nfree = 0, prev = 20, seen = 0;
    cur = "long pages";
    reset();
    tp_len_set(tp, 256);
    CHECK(tp_len(tp) == 256 && tp->nst == 0);
    note(0, 0, 60, 100);
    note(0, 10, 61, 100);
    note(0, 100, 62, 100);
    note(0, 200, 63, 100);
    note(0, 255, 64, 100);
    CHECK(pat_pages_free(&P) == NPAGE - 3 && pat_has(tp, 0) && pat_has(tp, 64) && !pat_has(tp, 128) && pat_has(tp, 192));
    k = lane_alloc(P.lane, 0, 0, TP_CUT, 10);    /* a lock on step 11 (page 1) and one on step 201 (page 4) */
    P.lane[k].val[LV(10)] = 20;
    k = lane_alloc(P.lane, 0, 0, TP_CUT, 200);
    P.lane[k].val[LV(200)] = 90;
    start();
    run(257 * L16);
    CHECK(count(E_ON, 0) == 6);
    on = on_n(2);
    CHECK(on && on->a == 62 && near(on->t, 100 * L16 + 50, 4));
    on = on_n(4);
    CHECK(on && on->a == 64 && near(on->t, 255 * L16 + 127, 4));
    on = on_n(5);                                /* round to step 1 */
    CHECK(on && on->a == 60 && near(on->t, 256 * L16 + 128, 4));
    for (i = 0; i < nev; i++) {
        lk = &ev[i];
        if (lk->kind != E_LOCK || lk->a != TP_CUT)
            continue;
        n20 += lk->b == 20 && near(lk->t, 10 * L16 + 5, 2);
        n90 += lk->b == 90 && near(lk->t, 200 * L16 + 100, 2);
        nfree += lk->b == LOCK_NONE;             /* (steps 101 and 256 play unlocked: the knob's value back) */
    }
    CHECK(n20 == 1 && n90 == 1 && nfree == 2);
    stop();
    /* a jump to beat 51 (step 201): value 56 */
    reset();
    tp_len_set(tp, 256);
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_JUMP;
    st(0, 0)->cval = 56;
    note(0, 200, 70, 100);
    start();
    run(3 * L16);
    on = on_n(1);
    CHECK(on && on->a == 70 && near(on->t, L16, 4));
    stop();
    /* a lock held across a page's end: a lock on step 61 (page 1), empty steps over the boundary, then a note on step 67
     * with none (page 2's lane for the parameter has its lock on step 71 only): the lock runs on to it and the knob's value
     * comes back there, from the lane that took it over, not at the page's end and not never */
    reset();
    tp_len_set(tp, 128);
    note(0, 60, 60, 100);
    note(0, 66, 61, 100);
    note(0, 70, 64, 100);
    k = lane_alloc(P.lane, 0, 0, TP_CUT, 60);
    P.lane[k].val[LV(60)] = 20;
    k = lane_alloc(P.lane, 0, 0, TP_CUT, 70);
    P.lane[k].val[LV(70)] = 90;
    CHECK(lane_count(P.lane) == 2);
    start();
    run(72 * L16);
    CHECK(count(E_LOCK, 0) == 3 && nth(E_LOCK, 0, 0)->b == 20 && near(nth(E_LOCK, 0, 0)->t, 60 * L16 + 30, 4) &&
          nth(E_LOCK, 0, 1)->b == LOCK_NONE && near(nth(E_LOCK, 0, 1)->t, 66 * L16 + 33, 4) &&
          nth(E_LOCK, 0, 2)->b == 90 && near(nth(E_LOCK, 0, 2)->t, 70 * L16 + 35, 4));
    stop();
    /* a ramp from step 61 on page 1 to step 71 on page 2 (shape: it walks the whole way) */
    reset();
    tp_len_set(tp, 128);
    tp->shape = 100;
    note(0, 60, 60, 100);
    note(0, 70, 64, 100);
    k = lane_alloc(P.lane, 0, 0, TP_CUT, 60);
    P.lane[k].val[LV(60)] = 20;
    k = lane_alloc(P.lane, 0, 0, TP_CUT, 70);
    P.lane[k].val[LV(70)] = 100;
    start();
    mrun(60 * L16);
    nev = 0;
    mrun(11 * L16);                              /* (once a block, as the engine calls) */
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_LOCK && ev[i].a == TP_CUT) {
            CHECK(ev[i].b >= prev && ev[i].b <= 100);
            prev = ev[i].b;
            seen++;
        }
    CHECK(seen > 10 && prev == 100);
    CHECK(lock_val(0, TP_CUT, 67 * L16) > 40 && lock_val(0, TP_CUT, 67 * L16) < 90);   /* (past the page's end, on the way) */
    stop();
    /* REC auto on an empty pattern grows a bar at a time to 256: a note on each bar's first step */
    reset();
    S.rec_auto = 1;
    seq_rec(&S, 1);
    start();
    for (k = 0; k < 16; k++) {
        while (S.t[0].pos != k * 16)             /* (each bar the pattern grows resyncs it a little late: the key waits for the step) */
            run(L16 / 8);
        run(40);
        seq_key(&S, 0, 40 + k, 1, 99);
        run(L16 / 2);
        seq_key(&S, 0, 40 + k, 0, 0);
    }
    run_to(256u * L16 + 100u);
        CHECK(tp_len(tp) == 256 && st(0, 0)->note[0] == 40 && st(0, 240)->note[0] == 55 && pat_has(tp, 192));
    seq_rec(&S, 0);
    CHECK(tp_len(tp) == 256);
    S.rec_auto = 0;
    stop();
    /* the pool full: a page wholly past another pattern's length goes first, its locks with it */
    reset();
    for (k = 0; k < NSEQT * NPATT - 1; k++)
        pat_stw(&P, &P.pat[k / NPATT][k % NPATT], 0)->note[0] = 60;
    tp_len_set(&P.pat[9][7], 128);
    pat_stw(&P, &P.pat[9][7], 70)->note[0] = 61;
    k = lane_alloc(P.lane, 9, 7, TP_CUT, 70);
    P.lane[k].val[LV(70)] = 33;
    CHECK(pat_pages_free(&P) == 0 && !pat_no_room);
    tp_len_set(tp, 128);
    pat_stw(&P, tp, 64)->note[0] = 62;
    CHECK(pat_no_room && !pat_has(tp, 64) && step_empty(pat_st(&P, tp, 64)));
    pat_no_room = 0;
    tp_len_set(&P.pat[9][7], 64);                /* its second page past its length: kept, till needed */
    CHECK(pat_has(&P.pat[9][7], 70) && lane_find(P.lane, 9, 7, TP_CUT, 70) >= 0);
    pat_stw(&P, tp, 64)->note[0] = 62;
    CHECK(!pat_no_room && pat_has(tp, 64) && !pat_has(&P.pat[9][7], 70) && pat_st(&P, tp, 64)->note[0] == 62 &&
          step_empty(pat_st(&P, tp, 70)) && lane_find(P.lane, 9, 7, TP_CUT, 70) < 0);
    /* (ours) the room an edit counts: the free pages and those past another pattern's length, never its own; and the
     * pool never takes back a page of the pattern it writes (DOUBLE writes the copy before the new length is set) */
    reset();
    for (k = 0; k < NSEQT * NPATT - 1; k++)
        pat_stw(&P, &P.pat[k / NPATT][k % NPATT], 0)->note[0] = 60;
    tp_len_set(&P.pat[9][7], 128);
    pat_stw(&P, &P.pat[9][7], 70)->note[0] = 61;  /* (the last page: pattern 9/7's second quarter) */
    tp_len_set(&P.pat[9][7], 64);
    CHECK(pat_pages_free(&P) == 0 && pat_pages_room(&P, tp) == 1 && pat_pages_room(&P, &P.pat[9][7]) == 0);
    tp_len_set(&P.pat[9][7], 128);
    CHECK(pat_pages_room(&P, tp) == 0);           /* (within its length again: no room) */
    tp_len_set(&P.pat[9][7], 64);
    pat_stw(&P, &P.pat[9][7], 130)->note[0] = 63;   /* its own third quarter: its second is not taken for it */
    CHECK(pat_no_room && pat_has(&P.pat[9][7], 70) && pat_st(&P, &P.pat[9][7], 70)->note[0] == 61 &&
          !pat_has(&P.pat[9][7], 130));
    pat_no_room = 0;
    pat_stw(&P, tp, 64)->note[0] = 62;            /* another pattern's write takes it */
    CHECK(!pat_no_room && pat_has(tp, 64) && !pat_has(&P.pat[9][7], 70) && pat_pages_room(&P, tp) == 0);
    printf("ok %s\n", cur);
}
static void t_mod_glide(void)
{
    int k;
    cur = "mod glide";
    reset();
    par[0][TP_CUT] = 64;
    /* four steps of a bar each: 20 on the first, 100 on the third, a glide */
    k = mod_lane(0, 4, TS_16, 0, 0, TP_CUT, 1);
    P.lane[k].val[0] = 20;
    P.lane[k].val[2] = 100;
    start();
    mrun(5 * BAR + 100);
    CHECK(lock_val(0, TP_CUT, 0) == 20);
    CHECK(abs(lock_val(0, TP_CUT, BAR / 2) - 40) <= 1);   /* a quarter of the way: 20 + 80 / 4 */
    CHECK(abs(lock_val(0, TP_CUT, BAR) - 60) <= 1);       /* the bar between: half way */
    CHECK(abs(lock_val(0, TP_CUT, 3 * BAR / 2) - 80) <= 1);
    CHECK(lock_val(0, TP_CUT, 2 * BAR + 100) == 100);
    CHECK(locks_in(0, TP_CUT, 2 * BAR + 100, 4 * BAR) == 0);   /* past the last value: it holds */
    CHECK(lock_val(0, TP_CUT, 4 * BAR + 100) == 20);       /* the next pass */
    /* every value of the ramp on the way, one at a time (a glide, not a jump) */
    {
        int last = 20, ok = 1;
        for (int i = 0; i < nev && ev[i].t < 2 * BAR + 10; i++)
            if (ev[i].kind == E_LOCK && ev[i].trk == 0 && ev[i].a == TP_CUT) {
                ok &= ev[i].b >= last && ev[i].b <= last + 1;
                last = ev[i].b;
            }
        CHECK(ok && last == 100);
    }
    printf("ok %s\n", cur);
}
static void t_mod_step(void)
{
    int k;
    cur = "mod step";
    reset();
    k = mod_lane(0, 4, TS_4, 0, 0, TP_RES, 0);
    P.lane[k].val[1] = 90;
    P.lane[k].val[3] = 30;
    start();
    mrun(16 * L16 + 100);
    CHECK(locks_in(0, TP_RES, 0, 4 * L16) == 0);          /* before the first value: nothing */
    CHECK(lock_val(0, TP_RES, 4 * L16 + 100) == 90);
    CHECK(locks_in(0, TP_RES, 4 * L16 + 100, 12 * L16) == 0);   /* a step lane jumps, then holds */
    CHECK(lock_val(0, TP_RES, 12 * L16 + 100) == 30);
    CHECK(locks_in(0, TP_RES, 12 * L16 + 100, 16 * L16 + 100) == 0);   /* the next pass: held till step 2 */
    printf("ok %s\n", cur);
}
static void t_mod_before_first(void)
{
    int k;
    cur = "mod before first";
    reset();
    par[0][TP_CUT] = 40;
    k = mod_lane(0, 4, TS_16, 0, 0, TP_CUT, 1);           /* a glide whose first value is on step 3: from the knob */
    P.lane[k].val[2] = 100;
    start();
    mrun(3 * BAR);
    CHECK(lock_val(0, TP_CUT, 10) == 40);
    CHECK(abs(lock_val(0, TP_CUT, BAR) - 70) <= 1);
    CHECK(lock_val(0, TP_CUT, 2 * BAR + 100) == 100);
    printf("ok %s\n", cur);
}
static void t_mod_hand(void)
{
    int k;
    cur = "mod hand";
    reset();
    k = mod_lane(0, 4, TS_16, 0, 0, TP_CUT, 1);
    P.lane[k].val[0] = 20;
    P.lane[k].val[2] = 100;
    start();
    mrun(BAR / 2);
    seq_mod_hand(&S, 0, TP_CUT);                          /* the knob turned: the knob's value, at once */
    mrun(10);
    CHECK(lock_val(0, TP_CUT, BAR / 2 + 100) == LOCK_NONE);
    CHECK(locks_in(0, TP_CUT, BAR / 2 + 100, 2 * BAR) == 0);   /* the hand has it until the next value */
    mrun(2 * BAR);
    CHECK(lock_val(0, TP_CUT, 2 * BAR + 100) == 100);
    printf("ok %s\n", cur);
}
/* (upstream's, pinned: final review m1) the hands' queue holds 4 distinct knobs a block, a knob twice once: a 5th
 * distinct is dropped (its lane keeps its target), the 4 queued let go, and the queue is empty after */
static void t_mod_hand_cap(void)
{
    static const uint8_t T[5] = {0, 0, 1, 1, 2}, PR[5] = {TP_CUT, TP_RES, TP_CUT, TP_RES, TP_CUT};
    int i, k;
    uint32_t at;
    cur = "mod hand cap";
    reset();
    for (i = 0; i < 5; i++) {
        k = mod_lane(0, 4, TS_16, 0, T[i], PR[i], 0);
        P.lane[k].val[0] = (uint8_t)(20 + i);
    }
    start();
    mrun(BAR / 2);
    for (i = 0; i < 5; i++)
        CHECK(lock_val(T[i], PR[i], BAR / 2) == 20 + i);
    for (i = 0; i < 5; i++) {
        seq_mod_hand(&S, T[i], PR[i]);
        seq_mod_hand(&S, T[0], PR[0]);                    /* (the first again: queued once) */
    }
    CHECK(S.mod_hn == 4);
    for (i = 0; i < 4; i++)
        CHECK(S.mod_hq[i] == (uint16_t)(T[i] << 9 | PR[i]));
    at = BAR / 2;
    mrun(10);
    for (i = 0; i < 4; i++)
        CHECK(lock_val(T[i], PR[i], at + 100) == LOCK_NONE);
    CHECK(lock_val(T[4], PR[4], at + 100) == 24 && locks_in(T[4], PR[4], at, at + 100) == 0);
    CHECK(S.mod_hn == 0);
    printf("ok %s\n", cur);
}
static void t_mod_over_lock(void)
{
    int k, l;
    cur = "mod over lock";
    reset();
    for (int i = 0; i < 16; i++)
        note(0, i, 60, 100);
    l = lane_alloc(P.lane, 0, 0, TP_CUT, 0);                  /* the pattern's own lock on every step: 10 */
    for (int i = 0; i < 16; i++)
        P.lane[l].val[i] = 10;
    k = mod_lane(0, 4, TS_4, 0, 0, TP_CUT, 0);
    P.lane[k].val[0] = 70;
    start();
    mrun(8 * L16);
    CHECK(lock_val(0, TP_CUT, 8 * L16) == 70);            /* the MOD lane wins over the lock */
    CHECK(locks_in(0, TP_CUT, 10, 8 * L16) == 0);
    S.mute |= 1u << MOD_BIT;                               /* muted: the pattern's lock plays again */
    mrun(8 * L16);
    CHECK(lock_val(0, TP_CUT, 16 * L16) == 10);
    CHECK(P.lane[l].val[3] == 10);                         /* (the pattern's lane is as it was) */
    printf("ok %s\n", cur);
}
static void t_mod_scene(void)
{
    int k, k2;
    cur = "mod scene";
    reset();
    k = mod_lane(0, 4, TS_16, 0, 0, TP_CUT, 0);           /* 10 20 30 40, a bar each, in scenes 1 and 2 */
    for (int i = 0; i < 4; i++)
        P.lane[k].val[i] = (uint8_t)(10 * (i + 1));
    P.scene[1] = P.scene[0];
    P.scene_mod[1] = 1;
    k2 = mod_lane(1, 4, TS_16, 2, 1, TP_RES, 0);          /* scene 3: another pattern, another target */
    P.lane[k2].val[0] = 77;
    P.scene[2] = P.scene[0];
    P.song.len = 3;
    P.song.slot[0].scene = 0, P.song.slot[0].rep = 2;
    P.song.slot[1].scene = 1, P.song.slot[1].rep = 2;
    P.song.slot[2].scene = 2, P.song.slot[2].rep = 2;
    S.song_on = 1;
    start();
    mrun(6 * BAR + 100);
    CHECK(lock_val(0, TP_CUT, BAR + 100) == 20);
    CHECK(lock_val(0, TP_CUT, 2 * BAR + 100) == 30);       /* the next slot, the same MOD pattern: it carries on */
    CHECK(lock_val(0, TP_CUT, 3 * BAR + 100) == 40);
    CHECK(lock_val(1, TP_RES, 4 * BAR + 100) == 77);       /* scene 3's pattern, from its step 1 */
    CHECK(lock_val(0, TP_CUT, 4 * BAR + 300) == LOCK_NONE);   /* what it doesn't target: the knob's again */
    CHECK(locks_in(0, TP_CUT, 4 * BAR + 300, 6 * BAR - 100) == 0);
    CHECK(lock_val(1, TP_RES, 6 * BAR + 300) == LOCK_NONE);   /* the song round again: scene 1's from its step 1 */
    CHECK(lock_val(0, TP_CUT, 6 * BAR + 100) == 10);
    /* a scene cued with the same MOD pattern: no restart; with another (the same target): carries on from the value */
    reset();
    k = mod_lane(0, 8, TS_16, 0, 0, TP_CUT, 1);           /* P1: 0 .. 80 over 8 bars */
    P.lane[k].val[0] = 0;
    P.lane[k].val[7] = 70;
    P.scene[1] = P.scene[0];
    P.scene_mod[1] = 1;
    k2 = mod_lane(1, 4, TS_16, 2, 0, TP_CUT, 1);          /* P2 on the same target: its first value on step 3 */
    P.lane[k2].val[2] = 120;
    P.scene[2] = P.scene[0];
    start();
    mrun(2 * BAR + 100);
    seq_cue_scene(&S, 1, 0);
    mrun_to(4 * BAR + 100);
    CHECK(abs(lock_val(0, TP_CUT, 4 * BAR + 100) - 40) <= 1);   /* scene 2 at bar 3: P1 went on (4 bars of 7) */
    seq_cue_scene(&S, 2, 0);
    mrun_to(5 * BAR + 300);
    CHECK(abs(lock_val(0, TP_CUT, 5 * BAR + 300) - 50) <= 2);   /* P2: from P1's value (50), no jump */
    CHECK(locks_in(0, TP_CUT, 5 * BAR - 300, 5 * BAR + 300) <= 2);
    mrun_to(7 * BAR + 100);
    CHECK(lock_val(0, TP_CUT, 7 * BAR + 100) == 120);      /* to P2's first value */
    printf("ok %s\n", cur);
}
static void t_mod_mute_none(void)
{
    int k, v;
    cur = "mod mute none";
    reset();
    par[0][TP_CUT] = 50;
    k = mod_lane(0, 4, TS_16, 0, 0, TP_CUT, 1);
    P.lane[k].val[0] = 20;
    P.lane[k].val[2] = 100;
    start();
    mrun(BAR);
    v = seq_mod_value(&S, 0, TP_CUT);                      /* (the value playing: the UI's) */
    CHECK(v >= 58 && v <= 62 && v == lock_val(0, TP_CUT, now));
    S.mute |= 1u << MOD_BIT;                               /* muted half way up: the knob's value again */
    mrun(300);
    CHECK(lock_val(0, TP_CUT, now) == LOCK_NONE && seq_mod_value(&S, 0, TP_CUT) == -1);
    mrun_to(BAR + BAR / 2);
    CHECK(locks_in(0, TP_CUT, BAR + 300, BAR + BAR / 2) == 0);
    S.mute &= ~(1u << MOD_BIT);                            /* unmuted: from the knob's value on to the next value */
    mrun(300);
    CHECK(abs(lock_val(0, TP_CUT, now) - 50) <= 1);
    mrun_to(BAR + 3 * BAR / 4);
    CHECK(abs(lock_val(0, TP_CUT, now) - 75) <= 2);        /* half way from 50 to 100 */
    mrun_to(2 * BAR + 300);
    CHECK(lock_val(0, TP_CUT, now) == 100);
    /* "-": a scene with no MOD pattern; the knob's value again */
    reset();
    k = mod_lane(0, 4, TS_16, 0, 0, TP_CUT, 0);
    P.lane[k].val[0] = 33;
    P.scene[1] = P.scene[0];
    P.scene_mod[1] = 0;
    start();
    mrun(BAR);
    CHECK(lock_val(0, TP_CUT, BAR) == 33);
    seq_cue_scene(&S, 1, 0);
    mrun(3 * BAR);
    CHECK(lock_val(0, TP_CUT, 2 * BAR + 300) == LOCK_NONE);
    CHECK(locks_in(0, TP_CUT, 2 * BAR + 300, 4 * BAR) == 0);
    stop();
    /* a lane removed while it plays: the knob's value again */
    reset();
    k = mod_lane(0, 4, TS_16, 0, 0, TP_CUT, 0);
    P.lane[k].val[0] = 33;
    start();
    mrun(BAR);
    lane_clear(P.lane, k);
    mrun(300);
    CHECK(lock_val(0, TP_CUT, now) == LOCK_NONE);
    stop();                                                /* stopped: the knob's own again */
    CHECK(lock_val(0, TP_CUT, now) == LOCK_NONE);
    printf("ok %s\n", cur);
}
/* an edit while it plays: the glide planned again at once, from the value now to the new next value; a glide never
 * cuts the blocks (its value once a block, at the block's start) */
static void t_mod_edit(void)
{
    int k, v;
    uint32_t cuts = 0;
    cur = "mod edit";
    reset();
    k = mod_lane(0, 4, TS_16, 0, 0, TP_CUT, 1);
    P.lane[k].val[0] = 20;
    P.lane[k].val[2] = 100;
    start();
    while (now < BAR / 2) {                                /* (no notes: a block is one stretch but at a sixteenth) */
        uint32_t k2 = seq_until_event(&S, 256u);
        cuts += k2 < 256u && S.six_to_next >> 8 > k2 + 2u;
        mrun(256);
    }
    CHECK(cuts == 0);
    v = lock_val(0, TP_CUT, now);
    CHECK(abs(v - 40) <= 1);
    P.lane[k].val[2] = 30;                                 /* the next value now 30 */
    S.mod_edit = 1;
    mrun(300);
    CHECK(abs(lock_val(0, TP_CUT, now) - v) <= 1);         /* from where it was */
    mrun_to(BAR + BAR / 4);
    CHECK(abs(lock_val(0, TP_CUT, now) - (v + (30 - v) / 2)) <= 2);   /* half way to 30 */
    mrun_to(2 * BAR + 300);
    CHECK(lock_val(0, TP_CUT, now) == 30);
    P.lane[k].val[3] = 90;                                 /* a value added past it, on a step lane now */
    P.lane[k].pat &= (uint8_t)~LANE_GLIDE;
    S.mod_edit = 1;
    mrun(300);
    CHECK(lock_val(0, TP_CUT, now) == 30);
    mrun_to(3 * BAR + 300);
    CHECK(lock_val(0, TP_CUT, now) == 90);
    P.lane[k].val[0] = P.lane[k].val[2] = P.lane[k].val[3] = LOCK_NONE;   /* every value off: the knob's */
    S.mod_edit = 1;
    mrun(300);
    CHECK(lock_val(0, TP_CUT, now) == LOCK_NONE);
    printf("ok %s\n", cur);
}
/* a scene whose MOD pattern has no lane on a target, or none ("-"): the target back to its knob, and it stays there
 * (the user heard the drums' filter move in a scene whose pattern does not move it) */
static void t_mod_leave(void)
{
    int k, k2;
    cur = "mod leave";
    reset();
    k = mod_lane(0, 4, TS_16, 0, MODT_MST, MS_DFILT, 1);  /* scene 1: the drums' filter 61 -> 20 over 2 bars */
    P.lane[k].val[0] = 61;
    P.lane[k].val[2] = 20;
    P.scene[1] = P.scene[0];
    k2 = mod_lane(1, 4, TS_16, 1, 0, TP_CUT, 1);           /* scene 2: another pattern, on T1's cutoff only */
    P.lane[k2].val[0] = 30;
    P.lane[k2].val[3] = 90;
    P.scene[2] = P.scene[0];
    P.scene_mod[2] = 0;                                    /* scene 3: none */
    start();
    mrun(BAR);
    CHECK(abs(lock_val(MODT_MST, MS_DFILT, now) - 40) <= 2);
    seq_cue_scene(&S, 1, 0);
    mrun_to(2 * BAR + 300);
    CHECK(lock_val(MODT_MST, MS_DFILT, now) == LOCK_NONE);   /* the knob's at the switch */
    mrun_to(6 * BAR);
    CHECK(locks_in(MODT_MST, MS_DFILT, 2 * BAR + 300, 6 * BAR) == 0);   /* and it stays */
    CHECK(lock_val(0, TP_CUT, 6 * BAR) >= 30);
    mrun_to(6 * BAR + 300);
    seq_cue_scene(&S, 0, 0);                               /* scene 1 again (at bar 8): its glide from its step 1 */
    mrun_to(7 * BAR + 300);
    CHECK(lock_val(MODT_MST, MS_DFILT, now) == 61 && lock_val(0, TP_CUT, now) == LOCK_NONE);
    seq_cue_scene(&S, 2, 0);                               /* "-" (at bar 9): both the knobs' */
    mrun_to(8 * BAR + 300);
    CHECK(lock_val(MODT_MST, MS_DFILT, now) == LOCK_NONE);
    mrun_to(12 * BAR);
    CHECK(locks_in(MODT_MST, MS_DFILT, 8 * BAR + 300, 12 * BAR) == 0 && locks_in(0, TP_CUT, 8 * BAR + 300, 12 * BAR) == 0);
    printf("ok %s\n", cur);
}
static void t_mod_master(void)
{
    int k;
    cur = "mod master";
    reset();
    k = mod_lane(0, 4, TS_1, 0, MODT_MST, 5, 0);
    P.lane[k].val[1] = 99;
    start();
    mrun(3 * L16);
    CHECK(lock_val(MODT_MST, 5, 2 * L16) == 99);
    CHECK(mod_lane_add(P.lane, 0, MODT_MST, 5, 1) == k);   /* the same target again: the same lane */
    for (int i = 0; i < NMODL - 1; i++)
        CHECK(mod_lane_add(P.lane, 0, 1, TP_CUT + i, 0) >= 0);
    CHECK(mod_lane_add(P.lane, 0, 2, TP_CUT, 0) == -2);   /* eight a pattern */
    printf("ok %s\n", cur);
}
/* ours, for the seams. Locks of value v sent to (trk, param), any time (upstream's helper) */
static int locks_of(int trk, int param, int v)
{
    int n = 0;
    for (int i = 0; i < nev; i++)
        n += ev[i].kind == E_LOCK && ev[i].trk == trk && ev[i].a == param && ev[i].b == v;
    return n;
}
/* loop a change (S19, spec 8.4): each pass's jump (do_start(s, 2, o)) restarts the lead-in scene's MOD pattern at its
 * step 1, at the jump's sixteenth. Steps of 5 sixteenths: the pattern (80) never meets the pass (64) at its step 1,
 * and slot 2's scene has the same pattern (no restart from the scene), so only the jump's restart sends step 1's
 * value there */
static void t_mod_loop_change(void)
{
    int k, n;
    cur = "mod loop change";
    reset();
    P.scene[0].used = 1;
    P.scene[1] = P.scene[0];
    k = mod_lane(0, 16, TS_5, 0, 1, TP_CUT, 0);
    P.scene_mod[1] = 1;
    P.lane[k].val[0] = 20;
    P.lane[k].val[8] = 90;
    P.song.len = 2;
    P.song.loop = 0;
    P.song.slot[0].scene = 0, P.song.slot[0].rep = 4;
    P.song.slot[1].scene = 1, P.song.slot[1].rep = 4;
    loop_go(1, 2);                                         /* 2 bars before slot 2, CL_AFTER after: 64 sixteenths */
    mrun_to(T16(1) - L16 / 2);
    CHECK(lock_val(1, TP_CUT, now) == 20);
    for (n = 1; n <= 3; n++) {
        uint32_t j = T16(64 * n);
        mrun_to(j + L16 / 2);
        CHECK(S.cl_on && lock_val(1, TP_CUT, j - L16 / 2) == 90);   /* step 9 (sixteenth 40) last */
        CHECK(locks_in(1, TP_CUT, j - L16 / 2, j + L16 / 2) == 1 && lock_val(1, TP_CUT, j + L16 / 2) == 20);
        CHECK(S.mod_pos == 0 && S.mod_pat == 0);
    }
    stop();
    printf("ok %s\n", cur);
}
/* the riser (S18): mod_tick runs after the slot's bar is read (to_change, riser_plan, then mod_tick): at the first
 * sixteenth of a slot with a riser into it, MOD plays the slot's scene's pattern, its step 1 sent in that sixteenth */
static void t_mod_after_riser(void)
{
    int k;
    cur = "mod after riser";
    reset();
    P.scene[0].used = 1;
    P.scene[1] = P.scene[0];
    k = mod_lane(0, 16, TS_1, 0, 0, TP_CUT, 0);           /* slot 1's scene: P1, 10 */
    P.lane[k].val[0] = 10;
    k = mod_lane(1, 16, TS_1, 1, 0, TP_CUT, 0);           /* slot 2's: P2, 99 */
    P.lane[k].val[0] = 99;
    P.song.len = 2;
    P.song.loop = 0;
    P.song.slot[0].scene = 0, P.song.slot[0].rep = 2;
    P.song.slot[1].scene = 1, P.song.slot[1].rep = 2;
    P.song.slot[0].rise = 1;                               /* a bar of riser into slot 2 */
    S.song_on = 1;
    start();
    mrun_to(T16(32) - L16 / 2);
    CHECK(S.rise_kind == 1 && S.mod_pat == 0 && lock_val(0, TP_CUT, now) == 10);
    mrun_to(T16(33) - L16 / 2);                            /* slot 2's first sixteenth */
    CHECK(S.mod_pat == 1 && S.mod_pos == 0);
    CHECK(locks_in(0, TP_CUT, T16(32) - L16 / 2, T16(33) - L16 / 2) == 1 && lock_val(0, TP_CUT, now) == 99);
    stop();
    printf("ok %s\n", cur);
}
/* a pattern lock under a MOD lane (lock_put, mod_owner): T2's lock on its cutoff at step 1 waits while the lane holds
 * the target (never sent); MOD muted, the lock in force comes back (mod_under), not the knob's */
static void t_mod_lock_waits(void)
{
    int k, l;
    cur = "mod lock waits";
    reset();
    note(1, 0, 60, 100);                                   /* T2 plays step 1 alone: its lock holds the bar */
    l = lane_alloc(P.lane, 1, 0, TP_CUT, 0);
    P.lane[l].val[0] = 10;
    k = mod_lane(0, 16, TS_1, 0, 1, TP_CUT, 0);
    P.lane[k].val[0] = 70;
    start();
    mrun(BAR + 8 * L16);
    CHECK(lock_val(1, TP_CUT, now) == 70 && locks_of(1, TP_CUT, 10) == 0);
    CHECK(S.lrt[l].applied == 10 && seq_mod_value(&S, 1, TP_CUT) == 70);   /* (the lock waits in applied) */
    S.mute |= 1u << MOD_BIT;
    mrun(300);
    CHECK(lock_val(1, TP_CUT, now) == 10 && locks_of(1, TP_CUT, LOCK_NONE) == 0);
    CHECK(seq_mod_value(&S, 1, TP_CUT) == -1);
    mrun(BAR);
    CHECK(lock_val(1, TP_CUT, now) == 10 && locks_of(1, TP_CUT, 70) == 1);
    stop();
    printf("ok %s\n", cur);
}
/* a MOD pattern shortened while it plays past the new end (Review Focus 5): within a sixteenth mod_pos wraps to step 1
 * (mod_tick's clamp) and no lane reads past the length; a step lane, then a glide. (A glide already running when the
 * edit lands runs on to the step's end, as upstream's: mod_plan returns at a step past the length and leaves the ramp;
 * from the wrap only step 1's value) */
static void t_mod_shorten(void)
{
    int k, i, g, ok;
    uint32_t t0;
    cur = "mod shorten";
    for (g = 0; g < 2; g++) {
        reset();
        k = mod_lane(0, 32, TS_1, 0, 0, TP_CUT, g);
        P.lane[k].val[0] = 5;
        for (i = 16; i < 32; i++)
            P.lane[k].val[i] = (uint8_t)(i & 1 ? 120 : 100);   /* past the new end: 100 / 120 a step */
        start();
        mrun_to(T16(19) + L16 / 2);                        /* step 20 */
        CHECK(S.mod_pos == 19 && S.mod_pat == 0);
        t0 = now;
        md_len_set(&P.mod[0], 16);
        S.mod_edit = 1;
        mrun(L16);
        CHECK(S.mod_pos == 0 && lock_val(0, TP_CUT, now) == 5);
        mrun(2 * BAR);
        if (g)
            t0 = T16(20) - SEQ_NEAR_T;                     /* (the wrap) */
        for (i = 0, ok = 1; i < nev; i++)
            if (ev[i].kind == E_LOCK && ev[i].trk == 0 && ev[i].a == TP_CUT && ev[i].t > t0)
                ok &= ev[i].b == 5;                        /* (the value of step 1, the only one left) */
        CHECK(ok && S.mod_pos < 16);
        stop();
    }
    printf("ok %s\n", cur);
}

static void t_fill(void)
{
    int n, i;
    cur = "fill";
    /* the song: scene 0 for two bars and one more (the same scene: no change), then scene 1. NOT FILL plays bars
     * 1 and 2, FILL bar 3 alone; track 2's 2-bar pattern plays LAST on its second pass (bar 3, cut short) */
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->cond = COND_NFILL;
    note(0, 12, 62, 100);
    st(0, 12)->cond = COND_FILL;
    tp_len_set(&P.pat[1][0], 32);
    note(1, 0, 50, 100);
    st(1, 0)->cond = COND_LAST;
    note(1, 16, 51, 100);
    st(1, 16)->cond = COND_LAST;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    P.scene[1].pat[1] = 1;
    P.song.len = 3;
    P.song.loop = 1;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 2;
    P.song.slot[1].scene = 0;
    P.song.slot[1].rep = 1;
    P.song.slot[2].scene = 1;
    P.song.slot[2].rep = 1;
    S.song_on = 1;
    start();
    run_to(T16(48) - L16 / 2);
    CHECK(ons_in(0, 60, 0, 48) == 2 && ons_in(0, 60, 32, 48) == 0);
    CHECK(ons_in(0, 62, 0, 48) == 1 && ons_in(0, 62, 44, 45) == 1);
    CHECK(ons_in(1, 0, 0, 48) == 1 && ons_in(1, 50, 32, 33) == 1);
    /* the song's loop back to scene 0 is a change too: bar 4 (scene 1, empty) is its fill bar; bar 5 is scene 0's
     * first again */
    run_to(T16(80) - L16 / 2);
    CHECK(ons_in(0, 60, 64, 80) == 1);
    stop();
    /* a scene cued to the bar line: FILL from the cue to the bar line (step 5 is before it, step 13 after) */
    reset();
    note(0, 4, 60, 100);
    st(0, 4)->cond = COND_FILL;
    note(0, 12, 62, 100);
    st(0, 12)->cond = COND_FILL;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    start();
    run_to(T16(6) + L16 / 2);
    seq_cue_scene(&S, 1, 0);
    run_to(T16(16) - L16 / 2);
    CHECK(ons_in(0, 60, 0, 16) == 0 && ons_in(0, 62, 12, 13) == 1);
    stop();
    /* cued to the pattern's end (32 steps): the last 16 sixteenths */
    reset();
    tp_len_set(&P.pat[0][0], 32);
    note(0, 8, 60, 100);
    st(0, 8)->cond = COND_FILL;
    note(0, 24, 62, 100);
    st(0, 24)->cond = COND_FILL;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    start();
    run_to(T16(2) + L16 / 2);
    seq_cue_scene(&S, 1, 1);
    run_to(T16(32) - L16 / 2);
    CHECK(ons_in(0, 60, 0, 32) == 0 && ons_in(0, 62, 24, 25) == 1);
    stop();
    /* no change coming: FILL and LAST never, NOT FILL always */
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->cond = COND_FILL;
    note(0, 4, 61, 100);
    st(0, 4)->cond = COND_LAST;
    note(0, 8, 62, 100);
    st(0, 8)->cond = COND_NFILL;
    start();
    run_to(T16(64) - L16 / 2);
    CHECK(ons_in(0, 60, 0, 64) == 0 && ons_in(0, 61, 0, 64) == 0 && ons_in(0, 62, 0, 64) == 4);
    stop();
    /* FILL 50 %: a change every bar (two scenes on the same pattern), about half of them */
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->cond = COND_FILL + 2;
    P.scene[1].used = 1;
    P.song.len = 2;
    P.song.loop = 1;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 1;
    P.song.slot[1].scene = 1;
    P.song.slot[1].rep = 1;
    S.song_on = 1;
    start();
    for (n = 0, i = 0; i < 300; i++) {           /* (a bar at a time: the log would fill) */
        run_to(T16(16 * i + 16) - L16 / 2);
        n += ons_in(0, 60, 16 * (uint32_t)i, 16 * (uint32_t)i + 16);
        nev = 0;
    }
    CHECK(n > 110 && n < 190);
    stop();
    printf("ok %s\n", cur);
}
/* a kit sound's own FILL: the hat only in the bar before the change, the kick every bar */
static void t_hit_fill(void)
{
    cur = "hit fill";
    kit_reset();
    note(0, 12, 1, 100);
    note(0, 12, 3, 100);
    hit_set(0, 12, 3, COND_FILL, 0, 0, 0, 0);
    P.scene[1].used = 1;
    P.song.len = 2;
    P.song.loop = 1;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 2;
    P.song.slot[1].scene = 1;
    P.song.slot[1].rep = 2;
    S.song_on = 1;
    start();
    run_to(T16(64) - L16 / 2);
    CHECK(hits_of(1, 0, ~0u) == 4 && hits_of(3, 0, ~0u) == 2);
    CHECK(hits_of(3, T16(28) - L16 / 2, T16(29)) == 1 && hits_of(3, T16(60) - L16 / 2, T16(61)) == 1);
    printf("ok %s\n", cur);
}

static void t_hit_cond(void)
{
    int i, together = 1;
    cur = "hit cond";
    kit_reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 1, 100);                           /* the kick on 1:2, the hat always */
    note(0, 0, 3, 100);
    hit_set(0, 0, 1, COND_AB + 0, 0, 0, 0, 0);
    start();
    run(8 * L16 - L16 / 2);
    CHECK(hits_of(1, 0, ~0u) == 4 && hits_of(3, 0, ~0u) == 8);
    CHECK(near(hit_n(1, 1)->t, 2 * L16, 2));
    /* a chance on the hat alone, the kick plain: the kick every pass, the hat about half */
    stop();
    kit_reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 1, 100);
    note(0, 0, 3, 100);
    hit_set(0, 0, 3, 50, 0, 0, 0, 0);
    start();
    run(400 * L16);
    CHECK(hits_of(1, 0, ~0u) >= 399 && hits_of(3, 0, ~0u) > 150 && hits_of(3, 0, ~0u) < 250);
    /* the step's own chance (no hit of its own): its sounds together, as before */
    stop();
    kit_reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 1, 100);
    note(0, 0, 3, 100);
    st(0, 0)->cond = 50;
    start();
    run(400 * L16);
    CHECK(hits_of(1, 0, ~0u) > 150 && hits_of(1, 0, ~0u) < 250);
    for (i = 0; i < 400; i++)
        together &= hits_of(1, (uint32_t)i * L16 + L16 / 2, (uint32_t)(i + 1) * L16 + L16 / 2) ==
                    hits_of(3, (uint32_t)i * L16 + L16 / 2, (uint32_t)(i + 1) * L16 + L16 / 2);
    CHECK(together);
    /* a sound with its own beside the step's chance: the step's leaves it alone */
    stop();
    kit_reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 1, 100);
    note(0, 0, 3, 100);
    st(0, 0)->cond = COND_AB + 1;                 /* 2:2: the hat on the second of two */
    hit_set(0, 0, 1, COND_AB + 0, 0, 0, 0, 0);    /* the kick on the first */
    start();
    run(8 * L16 - L16 / 2);
    CHECK(hits_of(1, 0, ~0u) == 4 && hits_of(3, 0, ~0u) == 4 && hit_n(1, 0)->t < 4 && near(hit_n(3, 0)->t, L16, 2));
    /* a skip trigger of its own */
    stop();
    kit_reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 1, 100);
    note(0, 0, 3, 100);
    hit_set(0, 0, 3, 0, SC_SKIP, SK_VAL(2, 0), 0, 0);   /* the hat every third pass */
    start();
    run(9 * L16 - L16 / 2);
    CHECK(hits_of(1, 0, ~0u) == 9 && hits_of(3, 0, ~0u) == 3 && near(hit_n(3, 0)->t, 2 * L16 + 1, 2));
    printf("ok %s\n", cur);
}

static void t_hit_flam(void)                      /* the snare flams, the kick beside it hits once, on the step */
{
    cur = "hit flam";
    kit_reset();
    note(0, 0, 1, 100);
    note(0, 0, 2, 100);
    hit_set(0, 0, 2, 0, SC_FLAM, 3, 0, 0);        /* 4/32 of a step */
    start();
    run(L16 - L16 / 4);
    CHECK(hits_of(1, 0, ~0u) == 1 && hit_n(1, 0)->t < 4 && hit_n(1, 0)->b == 100);
    CHECK(hits_of(2, 0, ~0u) == 2 && hit_n(2, 0)->t < 4 && hit_n(2, 0)->b == 55);
    CHECK(near(hit_n(2, 1)->t, L16 / 8, 2) && hit_n(2, 1)->b == 100);
    printf("ok %s\n", cur);
}

static void t_hit_multiply(void)                  /* the hat in four, the snare flams, the kick once: on one step */
{
    cur = "hit multiply";
    kit_reset();
    note(0, 0, 1, 100);
    note(0, 0, 2, 100);
    note(0, 0, 3, 100);
    hit_set(0, 0, 3, 0, SC_MULTIPLY, 3, 0, 0);
    hit_set(0, 0, 2, 0, SC_FLAM, 3, 0, 0);
    note(0, 1, 3, 100);                           /* the next step's hat: once */
    start();
    run(2 * L16 - L16 / 4);
    CHECK(hits_of(1, 0, ~0u) == 1 && hits_of(2, 0, ~0u) == 2);
    CHECK(hits_of(3, 0, L16 - 4) == 4 && hits_of(3, L16 - 4, ~0u) == 1);
    CHECK(near(hit_n(3, 1)->t, L16 / 4, 2) && near(hit_n(3, 2)->t, L16 / 2, 2) && near(hit_n(3, 3)->t, 3 * L16 / 4, 2));
    CHECK(near(hit_n(2, 1)->t, L16 / 8, 2));
    printf("ok %s\n", cur);
}

static void t_hit_pulse(void)                     /* the kick's own pulse: it repeats, the hat on the step does not */
{
    cur = "hit pulse";
    kit_reset();
    note(0, 0, 1, 100);
    note(0, 0, 3, 80);
    hit_set(0, 0, 1, 0, SC_PULSE, 1, 0, 0);       /* three: steps 1-3 */
    note(0, 1, 2, 90);                            /* a snare on step 2: plays */
    note(0, 2, 1, 100);                           /* a kick on step 3: covered, the pulse's stands for it */
    note(0, 4, 1, 100);                           /* and on 5: where it was */
    start();
    run(5 * L16 + 10);
    CHECK(hits_of(1, 0, ~0u) == 4 && hits_of(3, 0, ~0u) == 1 && hits_of(2, 0, ~0u) == 1);
    CHECK(near(hit_n(1, 1)->t, L16, 2) && near(hit_n(1, 2)->t, 2 * L16 + 1, 2) && near(hit_n(1, 3)->t, 4 * L16 + 2, 2));
    /* a hold of its own: the kick's gate over the steps it covers, the hat's its own */
    stop();
    kit_reset();
    note(0, 0, 1, 100);
    note(0, 0, 3, 100);
    hit_set(0, 0, 1, 0, SC_HOLD, 1, 0, 0);
    note(0, 1, 1, 100);                           /* covered */
    start();
    run(4 * L16);
    CHECK(hits_of(1, 0, ~0u) == 1 && hits_of(3, 0, ~0u) == 1);
    printf("ok %s\n", cur);
}

static void t_hit_velocity(void)                  /* a velocity trick on the kick alone */
{
    cur = "hit velocity";
    kit_reset();
    note(0, 0, 1, 100);
    note(0, 0, 3, 100);
    hit_set(0, 0, 1, 0, SC_VELOCITY, 0, 0, 0);    /* 4 */
    start();
    run(L16 / 2);
    CHECK(hit_n(1, 0)->b == 4 && hit_n(3, 0)->b == 100);
    /* the jump on a hit: when the hit plays (its 1:2), the track jumps */
    stop();
    kit_reset();
    tp_len_set(&P.pat[0][0], 4);
    note(0, 0, 3, 100);
    note(0, 1, 1, 100);
    note(0, 1, 3, 100);
    note(0, 2, 3, 100);
    note(0, 3, 3, 100);
    hit_set(0, 1, 1, COND_AB + 0, SC_JUMP, 5, 0, 0);   /* the kick on step 2 jumps back, on the first of two passes */
    start();
    run(10 * L16 - L16 / 2);
    /* steps 1 2 (jump) 1 2 (no: pass 2) 3 4 | 1 2 (pass 3: jump) 1 2 = kicks on 2 at steps 0..9: the first, the third */
    CHECK(hits_of(1, 0, ~0u) == 2 && hits_of(3, 0, ~0u) == 10);
    printf("ok %s\n", cur);
}

static void t_hit_rec(void)                       /* a sound recorded back onto a step: none of its old settings there */
{
    int lh, lv;
    cur = "hit rec";
    kit_reset();
    tp_len_set(&P.pat[0][0], 4);
    note(0, 0, 3, 100);                           /* the hat on step 1; the kick taken off it, its flam and velocity left */
    hit_set(0, 0, 1, 0, SC_FLAM, 3, 0, 0);
    lh = lane_find(P.lane, 0, 0, (int)LANE_HIT0, 0);
    lv = lane_alloc(P.lane, 0, 0, (int)LANE_VEL0, 0);
    P.lane[lv].val[0] = 30;
    hit_set(0, 0, 2, 0, SC_FLAM, 3, 0, 0);        /* the snare's (not on the step either), left alone */
    S.rec = 1;
    start();
    run(4 * L16 + 50);                            /* step 1 again, just past */
    seq_key(&S, 0, 1, 1, 90);
    run(10);
    seq_key(&S, 0, 1, 0, 0);
    run(10);
    CHECK(kit_has(st(0, 0), 1) && P.lane[lh].val[0] == LOCK_NONE && P.lane[lv].val[0] == LOCK_NONE);
    CHECK(step_hit(&P, 0, 0, 0, 1) != 0);
    /* a sound already on the step keeps its own */
    hit_set(0, 0, 3, COND_AB, 0, 0, 0, 0);
    run(4 * L16 - 70);
    seq_key(&S, 0, 3, 1, 90);
    run(10);
    seq_key(&S, 0, 3, 0, 0);
    run(10);
    CHECK(step_hit(&P, 0, 0, 0, 2) && step_hit(&P, 0, 0, 0, 2)->cond == COND_AB);
    printf("ok %s\n", cur);
}

/* a continue after a stop: the tracks go on at once from the step after the one they stopped on, none twice or
 * skipped, each next step whole steps after the continue's sixteenth (a 1x track, then a TS_3 track stopped mid-step) */
static void t_continue_grid(void)
{
    int i, k, j, n0, last;
    uint32_t c, span;
    cur = "continue-grid";
    for (k = 0; k < 2; k++) {
        span = k ? 3u : 1u;                      /* sixteenths a step */
        reset();
        if (k)
            P.pat[0][0].scale = TS_3;
        for (i = 0; i < 16; i++)
            note(0, i, 40 + i, i + 1);
        start();
        run_blocks(k ? T16(7) + 100u : T16(24) + 100u);   /* (1x: 1.5 bars; TS_3: inside its step 3) */
        seq_stop(&S);
        seq_advance(&S, 0, &sink);
        run_blocks(10000u);
        c = now;
        n0 = count(E_ON, 0);
        CHECK(n0 > 0);
        last = nth(E_ON, 0, n0 - 1)->b;
        seq_continue(&S);
        seq_advance(&S, 0, &sink);
        run_blocks(8u * span * L16);
        CHECK(count(E_ON, 0) >= n0 + 6);
        for (j = 0; j < 6; j++) {
            ev_t *e = nth(E_ON, 0, n0 + j);
            CHECK(e->b == (last + j) % 16 + 1 && near(e->t, c + T16((uint32_t)j * span), SEQ_NEAR_T));
        }
    }
    printf("ok %s\n", cur);
}

/* a start from a bar with a 1/32 track first: 16 of its steps are half a bar, so the song's step 1 is half a bar
 * behind the start; the bar lines still count from the start, and the bar plan finds them (a scene cued to the bar:
 * track 2's new step 1, nudged early, plays early before the line 16 sixteenths after the start) */
static void t_start_at_lines(void)
{
    int i;
    ev_t *e = 0;
    cur = "start-at-lines";
    reset();
    P.pat[0][0].scale = TS_HALF;
    note(0, 0, 60, 100);
    for (i = 0; i < 16; i++)
        note(1, i, 40, 100);
    pat_stw(&P, &P.pat[1][1], 0)->note[0] = 52;
    pat_stw(&P, &P.pat[1][1], 0)->vel = 100;
    pat_stw(&P, &P.pat[1][1], 0)->nudge = -6;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 0;
    P.scene[1].pat[1] = 1;
    now = 0;
    seq_start_at(&S, 0, 16);                     /* (track 1 at 1/32: half a bar in) */
    seq_advance(&S, 0, &sink);
    seq_cue_scene(&S, 1, 0);
    run_blocks(T16(20));
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_ON && ev[i].trk == 1 && ev[i].a == 52) {
            e = &ev[i];
            break;
        }
    CHECK(e && near(e->t, T16(16) - 6u * L16 / PPS, SEQ_NEAR_T));
    printf("ok %s\n", cur);
}
/* the n-th note on track 0 from pattern 1's notes (52 and up) */
static ev_t *new_on(int n)
{
    int i;
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_ON && ev[i].trk == 0 && ev[i].a >= 52 && n-- == 0)
            return &ev[i];
    return 0;
}
static void two_patterns(int sc)              /* track 0: pattern 0 a note on every step, pattern 1 others; scene 1
                                               * gives pattern 1; both at scale sc */
{
    int i;
    P.pat[0][0].scale = (uint8_t)sc;
    P.pat[0][1].scale = (uint8_t)sc;
    for (i = 0; i < 16; i++) {
        note(0, i, 40, 100);
        pat_stw(&P, &P.pat[0][1], i)->note[0] = (uint8_t)(52 + i);
        pat_stw(&P, &P.pat[0][1], i)->vel = 100;
    }
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
}

/* a scene switched now, between two sixteenths: the new pattern's step 1 on the next sixteenth, its steps then on
 * the sixteenths (it played at once and the rest followed off the grid until the next restart) */
static void t_scene_now_grid(void)
{
    int i;
    cur = "scene-now-grid";
    reset();
    two_patterns(TS_1);
    start();
    run_to(5u * L16 + 2000u);
    seq_set_scene(&S, 1);
    run_blocks(5u * L16);
    for (i = 0; i < 4; i++)
        CHECK(new_on(i) && new_on(i)->a == 52 + i && near(new_on(i)->t, T16(6 + i), SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* as above, the new step 1 nudged late: its offset after the next sixteenth; step 2 on its own */
static void t_scene_now_nudge(void)
{
    cur = "scene-now-nudge";
    reset();
    two_patterns(TS_1);
    pat_stw(&P, &P.pat[0][1], 0)->nudge = 6;
    start();
    run_to(5u * L16 + 2000u);
    seq_set_scene(&S, 1);
    run_blocks(5u * L16);
    CHECK(new_on(0) && near(new_on(0)->t, T16(6) + 6u * L16 / PPS, SEQ_NEAR_T));
    CHECK(new_on(1) && near(new_on(1)->t, T16(7), SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* a scene cued inside the last step before a line, after that line's plan was made: the restart at the line keeps
 * the new step 1's own late offset (it played on the line) */
static void t_restart_unplanned_nudge(void)
{
    cur = "restart-unplanned-nudge";
    reset();
    two_patterns(TS_1);
    pat_stw(&P, &P.pat[0][1], 0)->nudge = 6;
    start();
    run_to(T16(15) + 100u);
    seq_cue_scene(&S, 1, 0);
    run_blocks(4u * L16);
    CHECK(new_on(0) && near(new_on(0)->t, T16(16) + 6u * L16 / PPS, SEQ_NEAR_T));
    CHECK(new_on(1) && near(new_on(1)->t, T16(17), SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* a TS_3 pattern (its steps miss the bar line) switched at a line: the new step 1 from the line at its own offset,
 * the next 3 sixteenths after the line */
static void t_restart_ts3(void)
{
    cur = "restart-ts3";
    reset();
    two_patterns(TS_3);
    pat_stw(&P, &P.pat[0][1], 0)->nudge = 6;
    start();
    run_to(T16(5) + 100u);
    seq_cue_scene(&S, 1, 0);
    run_blocks(T16(16));
    CHECK(new_on(0) && near(new_on(0)->t, T16(16) + 6u * 3u * L16 / PPS, SEQ_NEAR_T));
    CHECK(new_on(1) && near(new_on(1)->t, T16(19), SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* a start from a bar, then a scale change: the step after the resync is the one the track would be on had it run at
 * the new scale since its pattern's step 1 -- four steps before the start, not the start itself */
static void t_resync_start_at(void)
{
    int i, n0;
    cur = "resync-start-at";
    reset();
    for (i = 0; i < 16; i++)
        note(0, i, 40 + i, i + 1);
    now = 0;
    seq_start_at(&S, 0, 4);                      /* (from step 5: step 1 was 4 sixteenths before) */
    seq_advance(&S, 0, &sink);
    run_to(T16(1) + 100u);                       /* steps 5 and 6 played */
    n0 = count(E_ON, 0);
    CHECK(n0 == 2 && on_n(0)->b == 5 && on_n(1)->b == 6);
    P.pat[0][0].scale = TS_2;                    /* step 1 at -4: at TS_2, step 4 is due at sixteenth 2 */
    run_blocks(5u * L16);
    CHECK(count(E_ON, 0) >= n0 + 2);
    CHECK(on_n(n0)->b == 4 && near(on_n(n0)->t, T16(2), SEQ_NEAR_T));
    CHECK(on_n(n0 + 1)->b == 5 && near(on_n(n0 + 1)->t, T16(4), SEQ_NEAR_T));
    printf("ok %s\n", cur);
}
/* a track that falls behind skips: a step a whole step or more past its own time (grid plus offset) is skipped, the
 * pattern moving on; the latest step not that late plays now, the next on its grid. Each case's notes are checked:
 * none closer than half a step (no burst) */
static int notes_apart(int kind, int trk, uint32_t half)
{
    int i;
    ev_t *a, *b;
    for (i = 1; (b = nth(kind, trk, i)) != 0; i++) {
        a = nth(kind, trk, i - 1);
        if (b->t - a->t < half)
            return 0;
    }
    return 1;
}
static uint32_t latch_six(uint32_t k)        /* sixteenth k at 20 BPM latched to 300 inside the first: samples */
{
    return k ? 33075u + (k - 1u) * 2205u : 0u;
}
static void latch_run(float bpm, uint32_t until)   /* bpm (20), 300 from sample 1,000: a 16-sixteenth step's countdown,
                                              * set at 20, falls 13 steps behind the transport. A host write straight
                                              * to bpm, so the pass never sees it: the countdown stays stale (the
                                              * plan's ruling -- stage 4 retimes only a tempo set through its setter) */
{
    S.bpm = bpm;
    start();
    run_blocks(1000u);
    /* (a host write straight to bpm: the pass never sees it, so the countdown already set stays stale) */
    S.bpm = 300.0f;
    run_blocks(until - now);
}
/* unequal lengths through the skip (a kit, the hat its own length): after the stall, each drum's hits, its pass
 * condition and its key's lock at each grid step as uninterrupted playback at 300 BPM has them there, and nothing the
 * skip passed sounding. g: a sixteenth after the latch at 300 (latch_six) or of the uninterrupted run; the step its
 * grid's (16 sixteenths a step, the late one's at its firing within half a step) */
static int stale_grid(uint32_t t, int latched)
{
    const uint32_t six = latched ? (t >= 33075u ? (t - 33075u + 1102u) / 2205u + 1u : 0u) : (t + 1102u) / 2205u;
    return (int)((six + 8u) / 16u);
}
static void stale_kit(int len, int hat, int hlen)   /* the kit: a kick on step 1, the hat (its own length) on step hat,
                                                     * 1:2 by its own passes, its key's decay locked there */
{
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    P.pat[0][0].scale = TS_16;
    tp_len_set(&P.pat[0][0], len);
    note(0, 0, 1, 100);
    note(0, hat, 3, 100);
    st(0, hat)->cond = COND_AB;
    P.lane[lane_alloc(P.lane, 0, 0, TP_DRUM(2, DP_DECAY), 0)].val[hat] = 99;
    dlen(3, hlen);
}
/* what is heard at grid steps from .. to: bit 0 the kick, 1 the hat, 2 the hat's lock (a step a byte) */
static void stale_heard(uint8_t *h, int from, int to, int latched)
{
    memset(h, 0, (size_t)(to - from));
    for (int i = 0; i < nev; i++) {
        const int g = stale_grid(ev[i].t, latched);
        if (g < from || g >= to)
            continue;
        if (ev[i].kind == E_DRUM && ev[i].a == 0)
            h[g - from] |= 1;
        else if (ev[i].kind == E_DRUM && ev[i].a == 2)
            h[g - from] |= 2;
        else if (ev[i].kind == E_LOCK && ev[i].a == TP_DRUM(2, DP_DECAY) && ev[i].b == 99)
            h[g - from] |= 4;
    }
}
static void stale_own(int len, int hat, int hlen, int first, int hit)   /* the latch's skip against playing it: from
                                                     * grid step first (the late one, which sounds hit: its bits) */
{
    uint8_t a[48], b[48];
    stale_kit(len, hat, hlen);
    latch_run(20.0f, latch_six(48u * 16u) + 100u);
    for (int i = 0; i < nev; i++)                    /* nothing between the first step and the late one */
        CHECK(ev[i].kind != E_DRUM || ev[i].t == 0 || ev[i].t >= 529200u);
    stale_heard(a, first, first + 32, 1);
    stale_kit(len, hat, hlen);
    S.bpm = 300.0f;
    start();
    run_blocks(48u * 16u * 2205u);
    stale_heard(b, first, first + 32, 0);
    CHECK(a[0] == hit && !memcmp(a, b, 32));
}
static void t_step_stale(void)
{
    int i, k;
    ev_t *e;
    cur = "step-stale";
    /* (a) a stall: the sixteenth fires once at its end (six_tick keeps no lateness past SEQ_DUE: the transport moves
     * with the stall, sequencer time being rendered samples), so sixteenth 1 is at 8,300 and the 1/32 track's step 2
     * is on it: step 1, a whole step behind, is skipped (it played with step 2, a burst), step 2 plays now, the rest on
     * the grid from there */
    reset();
    P.pat[0][0].scale = TS_HALF;
    for (i = 0; i < 16; i++)
        note(0, i, 40 + i, i + 1);
    S.bpm = 200.0f;                              /* a 1/32 step: 1,653.75 samples */
    start();
    now += 8300u;
    seq_advance(&S, 8300u, &sink);
    run_blocks(16u * 3308u);
    CHECK(notes_apart(E_ON, 0, 826u));
    CHECK(on_n(0)->b == 1 && on_n(1)->b == 3 && on_n(1)->t == 8300u);
    for (k = 1; k < 12; k++) {
        e = on_n(k + 1);
        CHECK(e && e->b == (k + 2) % 16 + 1 && near(e->t, 8300u + (uint32_t)k * 6615u / 4u, SEQ_NEAR_T));
    }
    /* (b) a tempo latched under a 16-sixteenth step's countdown: step 1 fires at 529,200, when the transport is at
     * sixteenth 226 -- steps 1..13 skipped, step 14 (at sixteenth 224) plays now, step 15 on its grid (sixteenth 240):
     * fourteen notes at once before */
    reset();
    P.pat[0][0].scale = TS_16;
    for (i = 0; i < 16; i++)
        note(0, i, 40 + i, i + 1);
    latch_run(20.0f, latch_six(257u) + 100u);
    CHECK(notes_apart(E_ON, 0, 17640u));
    CHECK(count(E_ON, 0) == 4);
    CHECK(on_n(1)->b == 15 && on_n(1)->t == 529200u);
    CHECK(on_n(2)->b == 16 && near(on_n(2)->t, latch_six(240u), SEQ_NEAR_T));
    CHECK(on_n(3)->b == 1 && near(on_n(3)->t, latch_six(256u), SEQ_NEAR_T));
    /* (c) what the skip must not touch, no stall: swing at its full amount and every upbeat nudged +12 on a 1x
     * pattern, each upbeat a whole step after its grid (on the next step's), then a 1/32 pattern with swing alone (a
     * swung step a whole step after its grid): every step plays, at its grid plus its own offset (the step after one
     * offset onto it SEQ_DUE later, within SEQ_NEAR_T) */
    for (k = 0; k < 2; k++) {
        reset();
        S.groove_type = GR_SWING;
        P.pat[0][0].groove = 99;
        if (k)
            P.pat[0][0].scale = TS_HALF;
        for (i = 0; i < 16; i++) {
            note(0, i, 40 + i, i + 1);
            if (!k && (i & 1))
                st(0, i)->nudge = 12;
        }
        start();
        run_blocks(k ? 17u * L16 : 33u * L16);
        CHECK(count(E_ON, 0) >= 32);
        for (i = 0; i < 32; i++) {
            int late = k ? (i & 3) == 2 : (i & 1);   /* (offset a whole step) */
            uint32_t want = (uint32_t)((uint64_t)(i + late) * (k ? 11025u : 22050u) / 4u);
            e = on_n(i);
            CHECK(e->b == i % 16 + 1 && near(e->t, want, SEQ_NEAR_T));
        }
    }
    /* (d) a kit, its sound on every step, step 1 holding it over steps 2-4 (value 2: three steps): the latch's skip
     * walks steps 1..13 and counts the hold down on them, so the sound is heard on step 14 (an uncounted cover kept
     * it silent there and on 15) */
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    P.pat[0][0].scale = TS_16;
    for (i = 0; i < 16; i++)
        note(0, i, 1, i + 1);
    st(0, 0)->comp = SC_HOLD;
    st(0, 0)->cval = 2;
    latch_run(20.0f, latch_six(241u) + 100u);
    CHECK(count(E_DRUM, 0) == 3);
    CHECK(nth(E_DRUM, 0, 1)->t == 529200u && nth(E_DRUM, 0, 2)->t > 529200u + 17640u);
    /* (e) the whole cycles: a 4-step loop, step 1 holding its sound over 9 steps (value 8); the skip's 13 steps behind
     * are three cycles taken at once (the hold counted down by 12, to 0) and one walked: grid step 14 (the loop's
     * step 3) plays and is heard (counted down by the walk alone the hold kept it silent) */
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    P.pat[0][0].scale = TS_16;
    tp_len_set(&P.pat[0][0], 4);
    for (i = 0; i < 4; i++)
        note(0, i, 1, i + 1);
    st(0, 0)->comp = SC_HOLD;
    st(0, 0)->cval = 8;
    latch_run(20.0f, latch_six(241u) + 100u);
    CHECK(count(E_DRUM, 0) == 3);
    CHECK(nth(E_DRUM, 0, 1)->t == 529200u && nth(E_DRUM, 0, 1)->b == 3);
    CHECK(nth(E_DRUM, 0, 2)->b == 4 && near(nth(E_DRUM, 0, 2)->t, latch_six(240u), SEQ_NEAR_T));
    /* (f) the bound: a one-step punch loop (stutter at 16 sixteenths a step) under the latch -- the walk stands still
     * in it, so it takes none: one note now, the next on its grid */
    reset();
    P.pat[0][0].scale = TS_16;
    for (i = 0; i < 16; i++)
        note(0, i, 40 + i, i + 1);
    S.bpm = 20.0f;
    start();
    run_blocks(1000u);
    seq_punch_key(&S, PX_MEL + PX_STUTTER, 1, -1);
    /* (a host write straight to bpm: the pass never sees it, so the countdown already set stays stale) */
    S.bpm = 300.0f;
    run_blocks(latch_six(241u) + 100u - now);
    CHECK(notes_apart(E_ON, 0, 17640u));
    CHECK(count(E_ON, 0) == 3);
    CHECK(on_n(1)->t == 529200u && on_n(1)->b == 1);
    CHECK(on_n(2)->b == 1 && near(on_n(2)->t, latch_six(240u), SEQ_NEAR_T));
    /* (g) unequal lengths: a 16-step kit, the hat 6 (the walk), and a 4-step one, the hat 3 (three cycles at once, then
     * the walk): the late step (grid step 14) is the hat's own step 2 on its third pass, which 1:2 plays, its lock with
     * it, and from there each grid step as playing it through has it */
    stale_own(16, 2, 6, 14, 6);
    stale_own(4, 2, 3, 14, 6);
    printf("ok %s\n", cur);
}
/* a start from a bar puts the pattern's step 1 before the frame's 0 (its position just under 2^32): a scale change
 * soon after must still find the grid point. T is not consistent across a wrap of 2^32 ticks (not a multiple of 24),
 * so at_tick measured from the wrapped position read garbage: at 110 BPM it armed the track 152 s ahead */
static void t_resync_wrap(void)
{
    int i, n0;
    uint32_t six;
    cur = "resync-wrap";
    reset();
    S.bpm = 110.0f;
    six = seq_step_q8(&S, 0);
    for (i = 0; i < 16; i++)
        note(0, i, 40 + i, i + 1);
    now = 0;
    seq_start_at(&S, 0, 4);                      /* from step 5: step 1 at -96 ticks */
    seq_advance(&S, 0, &sink);
    run_to(4u * 6013u + 200u);
    n0 = count(E_ON, 0);
    P.pat[0][0].scale = TS_16;                   /* step 2 of that grid at -96 + 384 ticks: sixteenth 12 */
    run_blocks(14u * 6014u);
    CHECK(count(E_ON, 0) == n0 + 1);
    CHECK(on_n(n0)->b == 2 && near(on_n(n0)->t, (uint32_t)((uint64_t)12u * six / 256u), SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* a scale change between a switch's step 1, nudged early before its line, and the line: the track's step 1 (its
 * position the line) is ahead of now, and the step count since it is not a wrapped unsigned difference: step 1 has
 * played, so the next is step 2 of the new grid, two sixteenths after the line */
static void t_resync_early_switch(void)
{
    cur = "resync-early-switch";
    reset();
    two_patterns(TS_1);
    pat_stw(&P, &P.pat[0][1], 0)->nudge = -6;
    start();
    run_to(T16(5) + 100u);
    seq_cue_scene(&S, 1, 0);
    run_to(T16(16) - 1000u);                     /* step 1 played at the line less a quarter sixteenth */
    CHECK(new_on(0) && near(new_on(0)->t, T16(16) - 6u * L16 / PPS, SEQ_NEAR_T));
    P.pat[0][1].scale = TS_2;
    run_blocks(4u * L16);
    CHECK(new_on(1) && new_on(1)->a == 53 && near(new_on(1)->t, T16(18), SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* a late track whose step and the next differ in offset: step 14 nudged a half step late is late by less than a
 * step, but step 15, nudged a half step early, is due too -- the latest not that late is 15, which plays alone (the
 * two played at once) */
static void t_step_stale_offsets(void)
{
    int i;
    cur = "step-stale-offsets";
    reset();
    P.pat[0][0].scale = TS_16;
    for (i = 0; i < 16; i++)
        note(0, i, 40 + i, i + 1);
    st(0, 13)->nudge = 12;
    st(0, 14)->nudge = -12;
    latch_run(20.0f, latch_six(257u) + 100u);
    CHECK(notes_apart(E_ON, 0, 17640u));
    CHECK(count(E_ON, 0) == 4);
    CHECK(on_n(1)->b == 15 && on_n(1)->t == 529200u);
    CHECK(on_n(2)->b == 16 && near(on_n(2)->t, latch_six(240u), SEQ_NEAR_T));
    printf("ok %s\n", cur);
}
/* recording with REPLACE while the skip takes whole cycles at once: each skipped pass clears what it passes, as
 * playing it would -- a 4-step loop, three passes skipped: step 4 (never reached before) cleared; an 8-step loop, one
 * pass skipped: a note the REC wrote on step 8 since the playhead last passed is spared (the walk alone cleared only
 * the steps it walked) */
static void t_step_stale_replace(void)
{
    int i, k;
    cur = "step-stale-replace";
    for (k = 0; k < 2; k++) {
        int len = k ? 8 : 4;
        reset();
        P.pat[0][0].scale = TS_16;
        tp_len_set(&P.pat[0][0], (uint8_t)len);
        for (i = 0; i < len; i++)
            note(0, i, 40 + i, i + 1);
        S.bpm = 20.0f;
        start();
        S.rec = 1;
        S.rec_replace = 1;
        S.rec_target = 0;
        if (k)
            S.rec_written[0][0] |= 1u << 7;      /* (step 8 just recorded) */
        run_blocks(1000u);
        S.bpm = 300.0f;
        run_blocks(529300u - now);               /* the late step fires at 529,200: 13 steps behind */
        if (k)
            CHECK(st(0, 7)->note[0] == 47);
        else
            CHECK(st(0, 3)->note[0] == 0);
    }
    /* a kit, the hat its own length: each sound by its own playhead (rec_own_pass). A 4-step loop, the hat 3: three
     * cycles at once take the hat round four times, so its every hit goes, the one the REC wrote too. A 12-step one,
     * the hat 10: one cycle at once and the walk take it over its own steps 1..9, 0, 1..4 -- what it wrote at 7 (passed
     * once) stays, its unwritten 8 goes, what it wrote at 2 (twice) goes; a kick on step 8, unwritten for the pattern
     * (the hat's own 7 written is not its), goes, and one on 7 the REC wrote stays */
    for (k = 0; k < 2; k++) {
        int len = k ? 12 : 4;
        reset();
        par[0][TP_ENGINE] = EG_DRUMLINE;
        P.pat[0][0].scale = TS_16;
        tp_len_set(&P.pat[0][0], (uint8_t)len);
        dlen(3, k ? 10 : 3);
        if (k) {
            note(0, 2, 3, 100);
            note(0, 7, 3, 100);
            note(0, 8, 3, 100);
            note(0, 6, 1, 100);
            note(0, 7, 1, 100);
        } else
            for (i = 0; i < 3; i++)
                note(0, i, 3, 100);
        S.bpm = 20.0f;
        start();
        S.rec = 1;
        S.rec_replace = 1;
        S.rec_target = 0;
        if (k) {
            S.rec_dw[2][0] |= 1u << 7 | 1u << 2;   /* (the hat just recorded on its own 7 and 2) */
            S.rec_written[0][0] |= 1u << 6;          /* (the kick on 7: the pattern's step 7) */
        } else
            S.rec_dw[2][0] |= 1u << 1;
        run_blocks(1000u);
        S.bpm = 300.0f;
        run_blocks(529300u - now);
        if (k)
            CHECK(kit_mask(st(0, 7)) == 4u && kit_mask(st(0, 8)) == 0 && kit_mask(st(0, 2)) == 0 &&
                  kit_mask(st(0, 6)) == 1u);
        else
            CHECK(kit_mask(st(0, 0)) == 0 && kit_mask(st(0, 1)) == 0 && kit_mask(st(0, 2)) == 0);
    }
    printf("ok %s\n", cur);
}

/* final review I1: outside a take the record target's own-length passes do nothing. The kit's hat has a length of
 * its own and its rec_dw bits are all set: playing on, a stall's walk (the late step 13 behind, as above) and steps
 * after it leave them as they are, and REPLACE clears nothing; a take's start (seq_rec) clears them */
static void t_drum_len_rec_idle(void)
{
    cur = "drum-len-rec-idle";
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    P.pat[0][0].scale = TS_16;
    tp_len_set(&P.pat[0][0], 12);
    dlen(3, 10);
    note(0, 2, 3, 100);
    note(0, 7, 3, 100);
    S.bpm = 20.0f;
    start();
    S.rec_replace = 1;
    S.rec_target = 0;
    S.rec_dw[2][0] = S.rec_dw[2][1] = 0xFFFFFFFFu;
    run_blocks(1000u);
    S.bpm = 300.0f;
    run_blocks(529300u - now);               /* (the stall: skip_stale's walk) */
    run_blocks(40u * 2205u);                 /* (forty steps more, one at a time) */
    CHECK(S.rec_dw[2][0] == 0xFFFFFFFFu && S.rec_dw[2][1] == 0xFFFFFFFFu);
    CHECK(kit_mask(st(0, 2)) == 4u && kit_mask(st(0, 7)) == 4u);
    seq_rec(&S, 1);
    CHECK(S.rec_dw[2][0] == 0 && S.rec_dw[2][1] == 0);
    seq_rec(&S, 0);
    printf("ok %s\n", cur);
}

/* the steps behind estimated in one tempo: a late step fires just after the tempo rose inside the sixteenth (its
 * time is still in the sixteenth's own, six_cur): measured with the new tempo's step it read twice as many, the
 * whole-cycle jump overshot, and a step two ahead of its time played (20 BPM latched to 150, then 300 just before:
 * the late step is grid step 7, the 4-step loop's step 4) */
static void t_step_stale_tempo(void)
{
    int i;
    cur = "step-stale-tempo";
    reset();
    P.pat[0][0].scale = TS_16;
    tp_len_set(&P.pat[0][0], 4);
    for (i = 0; i < 4; i++)
        note(0, i, 40 + i, i + 1);
    S.bpm = 20.0f;
    start();
    run_blocks(1000u);
    /* (a host write straight to bpm: the pass never sees it, so the countdown already set stays stale) */
    S.bpm = 150.0f;
    run_blocks(527500u - now);                   /* (sixteenth 113 fired at 526,995) */
    S.bpm = 300.0f;
    run_blocks(600000u - now);
    CHECK(on_n(1) && on_n(1)->t == 529200u && on_n(1)->b == 4);
    CHECK(on_n(2) && on_n(2)->b == 1);
    /* unequal lengths, the same: a 4-step kit, a kick on step 1, the hat 3 on step 2. The late step is grid step 7, the
     * hat's own 2 (7 % 3): it sounds now, the kick on the next (the wrap, 8), the hat 3 steps on (10), the kick at 12;
     * the hat's 1 and 4 skipped are not heard */
    reset();
    par[0][TP_ENGINE] = EG_DRUMLINE;
    P.pat[0][0].scale = TS_16;
    tp_len_set(&P.pat[0][0], 4);
    note(0, 0, 1, 100);
    note(0, 1, 3, 100);
    dlen(3, 3);
    S.bpm = 20.0f;
    start();
    run_blocks(1000u);
    S.bpm = 150.0f;
    run_blocks(527500u - now);
    S.bpm = 300.0f;
    run_blocks(529200u + 6u * 35280u - now);
    {                                 /* each hit with the step it sounded on: the hat on the pattern's 4 (its 7), 3
                                       * (its 10), 2 (its 13), the kick on 1 between */
        static const int W[6][2] = {{0, 0}, {2, 3}, {0, 0}, {2, 2}, {0, 0}, {2, 1}};
        int n = 0, sp = -1;
        for (i = 0; i < nev; i++)
            if (ev[i].trk == 0 && ev[i].kind == E_STEP)
                sp = ev[i].a;
            else if (ev[i].trk == 0 && ev[i].kind == E_DRUM) {
                CHECK(n < 6 && ev[i].a == W[n][0] && sp == W[n][1]);
                CHECK(n != 1 || ev[i].t == 529200u);
                n++;
            }
        CHECK(n == 6);
    }
    printf("ok %s\n", cur);
}

/* ------------------------------------------------- a step's subdivisions: fractions of its measured span --- */
/* hit i of n over span (Q8 samples): seq.c's frac_q8, verbatim -- the oracle's own copy */
static uint32_t frac_q8(uint32_t span, uint32_t i, uint32_t n) { return span / n * i + span % n * i / n; }
static void ev_step(void)             /* the run to its next event (as run: each call split at its events) */
{
    uint32_t k = seq_until_event(&S, 4096u);
    now += k;
    seq_advance(&S, k, &sink);
}
static int run_to_ev(int kind, int trk, int n, uint32_t until)   /* until trk has n events of kind (or until) */
{
    while (count(kind, trk) < n && now < until)
        ev_step();
    return count(kind, trk) >= n;
}
/* a clock in's run to its next event or tick (ticks d[0..3] apart, cycling, the next at *at, the tick count *i): a tick
 * seen at its own sample */
static void ext_step(uint32_t *at, const uint32_t *d, int *i)
{
    uint32_t k;
    if (now == *at) {
        seq_ext_clock(&S);
        seq_advance(&S, 0, &sink);
        *at += d[(*i)++ & 3];
        return;
    }
    k = seq_until_event(&S, *at - now);
    now += k;
    seq_advance(&S, k, &sink);
}
static uint32_t kit_bpm(void)         /* the first tempo from 60 BPM at which a sixteenth's span s leaves 2 or more over
                                       * 3 and 7, and a flam of 5 (s % 32 * 5 >= 32): s */
{
    uint32_t s;
    int j;
    for (j = 0;; j++) {
        S.bpm = (float)(6000 + j) / 100.0f;
        s = seq_step_q8(&S, 0);
        if (s % 3u >= 2u && s % 7u >= 2u && s % 32u * 5u >= 32u)
            return s;
    }
}

/* nine hits on a step, each read as 256 * now + its countdown right after the hit before it: every one at the step's
 * start b plus its exact fraction of the step's measured span (the accumulated L / 9 falls short by hit 8). Step 2 of
 * a 1/32 (odd), 1x and 4x scale, at the first tempo where the span leaves 2 or more over 9; and a one-step 1/32 loop
 * at 104 BPM, step 1 every time (no odd step's L++), at its second firing (tick 12): its span 814,154 against L
 * 814,153 -- hit 2 of 9 tells them apart */
static void t_subdiv_exact(void)
{
    static const uint8_t SC[3] = {TS_HALF, TS_1, TS_4}, H[3] = {1, 2, 8};
    uint32_t six, s, b, q, want;
    int c, j, k, n0;
    cur = "subdiv-exact";
    for (c = 0; c < 4; c++) {
        reset();
        if (c < 3) {
            uint32_t h = H[c];
            for (j = 0;; j++) {
                S.bpm = (float)(10000 + j) / 100.0f;
                six = seq_step_q8(&S, 0);
                s = (uint32_t)(tq8(24u * h, six) - tq8(12u * h, six));
                if (s % 9u >= 2u)
                    break;
            }
            P.pat[0][0].scale = SC[c];
            note(0, 1, 60, 100);
            st(0, 1)->comp = SC_MULTIPLY;
            st(0, 1)->cval = 8;
            b = (uint32_t)tq8(12u * h, six);
            n0 = 0;
        } else {
            S.bpm = 104.0f;
            six = seq_step_q8(&S, 0);
            s = (uint32_t)(tq8(24u, six) - tq8(12u, six));
            CHECK(s == 814154u && s != six / 2u);
            P.pat[0][0].scale = TS_HALF;
            tp_len_set(&P.pat[0][0], 1);
            note(0, 0, 60, 100);
            st(0, 0)->comp = SC_MULTIPLY;
            st(0, 0)->cval = 8;
            b = (uint32_t)tq8(12u, six);
            n0 = 9;                              /* (the first firing's own note and its eight hits) */
        }
        CHECK(s % 9u >= 2u);
        start();
        for (k = 0; k < 8; k++) {
            CHECK(run_to_ev(E_ON, 0, n0 + 1 + k, 10u * SEQ_FS));
            q = 256u * now + S.t[0].sub_to_next;
            want = b + frac_q8(s, (uint32_t)k + 1u, 9u);
            if (q != want)
                printf("  case %d at %.2f BPM: reading %d %u, want %u (span %u)\n", c, (double)S.bpm, k, q, want, s);
            CHECK(q == want);
        }
    }
    printf("ok %s\n", cur);
}

/* the kit: each sound its own count over the step's one span, read per sound from its countdown right after each of
 * its hits -- the kick in three, the hat in seven, the snare's flam of 5 (its own hit at b + 5/32 of the span) */
static void t_kit_ratchets(void)
{
    static const int SND[3] = {1, 3, 2};
    static const uint32_t N[3] = {3, 7, 32};
    int done[3] = {0, 0, 0}, i, checks = 0;
    uint32_t s, b, q, want;
    cur = "kit-ratchets";
    kit_reset();
    s = kit_bpm();
    b = (uint32_t)tq8(24u, s);                   /* step 2 (1x: its span the sixteenth) */
    CHECK(s % 3u >= 2u && s % 7u >= 2u && s % 32u * 5u >= 32u && s == (uint32_t)(tq8(48u, s) - tq8(24u, s)));
    note(0, 1, 1, 100);
    note(0, 1, 2, 100);
    note(0, 1, 3, 100);
    hit_set(0, 1, 1, 0, SC_MULTIPLY, 2, 0, 0);
    hit_set(0, 1, 3, 0, SC_MULTIPLY, 6, 0, 0);
    hit_set(0, 1, 2, 0, SC_FLAM, 4, 0, 0);
    start();
    while (now < 2u * s / 256u - 50u) {          /* (to just before step 3) */
        ev_step();
        for (i = 0; i < 3; i++) {
            int h = hits_of(SND[i], 0, ~0u);
            if (h == done[i])
                continue;
            done[i] = h;
            if (!(S.ksub[0] >> (SND[i] - 1) & 1u))
                continue;                        /* (its last hit) */
            q = 256u * now + S.krt[0][SND[i] - 1].sub;
            want = b + (N[i] == 32u ? frac_q8(s, 5u, 32u) : frac_q8(s, (uint32_t)h, N[i]));
            if (q != want)
                printf("  sound %d after %d hits: %u, want %u (span %u)\n", SND[i], h, q, want, s);
            CHECK(q == want);
            checks++;
        }
    }
    CHECK(done[0] == 3 && done[1] == 7 && done[2] == 2 && checks == 9);
    printf("ok %s\n", cur);
}

/* a melodic flam's own hit, read exactly: right after the grace, 256 * now + its countdown is the step's own time
 * plus 5/32 of the step's measured span, at the first tempo from 60 BPM where span % 32 * 5 leaves a Q8 (the kit's
 * flam is pinned by this same form in kit-ratchets; the melodic side's L / 32 * 5 falls short there) */
static void t_flam_exact(void)
{
    uint32_t six, s, b, q, want;
    int j;
    cur = "flam-exact";
    reset();
    for (j = 0;; j++) {
        S.bpm = (float)(6000 + j) / 100.0f;
        six = seq_step_q8(&S, 0);
        s = (uint32_t)(tq8(48u, six) - tq8(24u, six));   /* step 1's span: a sixteenth at 1x */
        if (s % 32u * 5u >= 32u)
            break;
    }
    CHECK(s % 32u * 5u >= 32u && s / 32u * 5u != frac_q8(s, 5u, 32u));
    note(0, 0, 60, 100);
    note(0, 1, 60, 100);
    st(0, 1)->comp = SC_FLAM;
    st(0, 1)->cval = 4;               /* gap 5: 5/32 of a step */
    b = (uint32_t)tq8(24u, six);      /* step 1's own time */
    start();
    CHECK(run_to_ev(E_ON, 0, 2, 10u * SEQ_FS));
    q = 256u * now + S.t[0].sub_to_next;
    want = b + frac_q8(s, 5u, 32u);
    if (q != want)
        printf("  the flam's hit %u, want %u (span %u at %.2f BPM)\n", q, want, s, (double)S.bpm);
    CHECK(q == want);
    printf("ok %s\n", cur);
}

/* a tempo latched inside a ratcheted step: its remaining hits keep the span measured when it fired (a 3-sixteenth step,
 * multiply 4, near 60 BPM where the span leaves 2 or more over 4; 180 set right after its own note) */
static void t_ratchet_tempo(void)
{
    uint32_t six, s, b, q, want;
    int j, k;
    cur = "ratchet-tempo";
    reset();
    for (j = 0;; j++) {
        S.bpm = (float)(6000 + j) / 100.0f;
        six = seq_step_q8(&S, 0);
        s = (uint32_t)(tq8(144u, six) - tq8(72u, six));
        if (s % 4u >= 2u)
            break;
    }
    CHECK(s % 4u >= 2u);
    P.pat[0][0].scale = TS_3;
    note(0, 1, 60, 100);
    st(0, 1)->comp = SC_MULTIPLY;
    st(0, 1)->cval = 3;
    b = (uint32_t)tq8(72u, six);
    start();
    for (k = 0; k < 3; k++) {
        CHECK(run_to_ev(E_ON, 0, 1 + k, 10u * SEQ_FS));
        if (!k) {
            /* (a host write straight to bpm: the pass never sees it, so the countdown already set stays stale) */
            S.bpm = 180.0f;
        }
        q = 256u * now + S.t[0].sub_to_next;
        want = b + frac_q8(s, (uint32_t)k + 1u, 4u);
        if (q != want)
            printf("  reading %d %u, want %u (span %u)\n", k, q, want, s);
        CHECK(q == want);
    }
    printf("ok %s\n", cur);
}

/* pin: the skip's own corner -- a step the skip plays counts its hits from its firing, not from the discarded step's
 * remainder nor from its own grid. A 1/32 track at 200 BPM (a step 1,653.75 samples) with a note on every step, then
 * one visit 8,300 samples long (a stall, the shape step-stale (a) uses): the sixteenth fires once at its end and the
 * transport moves with it, so grid step 2, a whole step behind, is discarded and grid step 3 plays at 8,300, its own
 * time 3,307.5 (two 1/32 steps from the start) 4,992.5 behind. Four hits there (multiply 3): the firing plus a
 * quarter of the 1,653.75-sample span measured at that fire (Q8 exact), 413.4375 apart -- timed from its own grid
 * they would be 4,992.5 samples earlier. After stage 4 a tempo change no longer reaches the skip (a countdown set
 * before it is re-timed at the next sixteenth) and a host write straight to bpm is the latch fixtures' (step-stale's
 * b-f, ratchet-late's second half): a stall is the path that does */
static void t_ratchet_skip(void)
{
    uint32_t span, own, late, q, want;
    int k;
    ev_t *e;
    cur = "ratchet-skip";
    reset();
    S.bpm = 200.0f;
    P.pat[0][0].scale = TS_HALF;
    for (k = 0; k < 16; k++)
        note(0, k, 40 + k, k + 1);
    st(0, 2)->comp = SC_MULTIPLY;             /* (the step the walk plays: grid step 3) */
    st(0, 2)->cval = 3;                       /* (its own note and three hits) */
    start();
    now += 8300u;
    seq_advance(&S, 8300u, &sink);
    /* the discarded step never sounds: step 1 at 0, then the step the walk plays, at the stall's end */
    CHECK(count(E_ON, 0) == 2 && on_n(0)->b == 1 && on_n(0)->t == 0);
    CHECK(on_n(1)->b == 3 && on_n(1)->t == 8300u);
    span = S.t[0].span_q8;                    /* (the span it measured when it fired: one 1/32 step, Q8) */
    CHECK(span == 423360u && S.t[0].sub_to_next == frac_q8(span, 1u, 4u));
    own = 2u * span / 256u;                   /* (its own grid, 3,307.5: 4,992.5 before the firing) */
    late = 8300u - own;
    CHECK(late > SEQ_NEAR_T);                 /* (a hit timed from the grid, not the firing, is that far off) */
    for (k = 1; k < 4; k++) {
        CHECK(run_to_ev(E_ON, 0, k + 2, 20000u));
        e = on_n(k + 1);
        want = 8300u * 256u + frac_q8(span, (uint32_t)k, 4u);
        q = 256u * now + S.t[0].sub_to_next;   /* (read right after the hit: the next one's countdown) */
        if (!near(e->t, want / 256u, SEQ_NEAR_T) ||
            (k < 3 && !near(q, want + frac_q8(span, (uint32_t)k + 1u, 4u) - frac_q8(span, (uint32_t)k, 4u),
                           256u * SEQ_NEAR_T)))
            printf("  hit %d at %u, want %u (the next %u, want %u)\n", k, e->t, want / 256u, q,
                   want + frac_q8(span, (uint32_t)k + 1u, 4u) - frac_q8(span, (uint32_t)k, 4u));
        CHECK(e->b == 3 && near(e->t, want / 256u, SEQ_NEAR_T));
        CHECK(k == 3 || near(q, want + frac_q8(span, (uint32_t)k + 1u, 4u) - frac_q8(span, (uint32_t)k, 4u),
                             256u * SEQ_NEAR_T));
        CHECK(!near(e->t, own + frac_q8(span, (uint32_t)k, 4u) / 256u, SEQ_NEAR_T));
    }
    CHECK(count(E_ON, 0) == 5);
    printf("ok %s\n", cur);
}

/* a stall in a kit's ratcheted step moves the step's remaining hits as one (decision 6): one seq_advance from the
 * firing to E. (1) past the hat's first hit (1/7), short of the kick's (1/3): the hat late at E, its next a seventh's
 * gap on, the kick's moved by the hat's lateness. (2) the hat in four, E past both first hits: both at E, each next
 * moved by the larger lateness (the hat's). (3) the snare's flam pending while the hat fires late: moved by it, not
 * at once. Each read as 256 * E + its countdown */
static void t_kit_stall(void)
{
    uint32_t s, b = 0, E, l1, l3;
    int c;
    cur = "kit-stall";
    for (c = 0; c < 3; c++) {
        kit_reset();
        s = kit_bpm();
        note(0, 0, 3, 100);
        hit_set(0, 0, 3, 0, SC_MULTIPLY, c == 1 ? 3 : 6, 0, 0);
        if (c < 2) {
            note(0, 0, 1, 100);
            hit_set(0, 0, 1, 0, SC_MULTIPLY, 2, 0, 0);
        } else {
            note(0, 0, 2, 100);
            hit_set(0, 0, 2, 0, SC_FLAM, 4, 0, 0);
        }
        start();                                 /* (the step fires at 0: b) */
        CHECK(hits_of(3, 0, ~0u) == 1);
        if (c == 0)
            E = (b + (frac_q8(s, 1u, 7u) + frac_q8(s, 1u, 3u)) / 2u) / 256u;
        else if (c == 1)
            E = (b + (frac_q8(s, 1u, 3u) + frac_q8(s, 2u, 4u)) / 2u) / 256u;
        else
            E = (b + (frac_q8(s, 1u, 7u) + frac_q8(s, 5u, 32u)) / 2u) / 256u;
        now += E;
        seq_advance(&S, E, &sink);
        CHECK(hits_of(3, 0, ~0u) == 2 && hit_n(3, 1)->t == E);
        if (c == 0) {
            l3 = 256u * E - b - frac_q8(s, 1u, 7u);
            CHECK(256u * E < b + frac_q8(s, 1u, 3u) - 8u * 256u && hits_of(1, 0, ~0u) == 1);
            CHECK(256u * E + S.krt[0][2].sub == 256u * E + frac_q8(s, 2u, 7u) - frac_q8(s, 1u, 7u));
            if (256u * E + S.krt[0][0].sub != b + frac_q8(s, 1u, 3u) + l3)
                printf("  the kick's next %u, want %u\n", 256u * E + S.krt[0][0].sub, b + frac_q8(s, 1u, 3u) + l3);
            CHECK(256u * E + S.krt[0][0].sub == b + frac_q8(s, 1u, 3u) + l3);
        } else if (c == 1) {
            l3 = 256u * E - b - frac_q8(s, 1u, 4u);
            l1 = 256u * E - b - frac_q8(s, 1u, 3u);
            CHECK(l3 > l1 && 256u * E + 8u * 256u < b + frac_q8(s, 2u, 4u));
            CHECK(hits_of(1, 0, ~0u) == 2 && hit_n(1, 1)->t == E);
            CHECK(256u * E + S.krt[0][2].sub == b + frac_q8(s, 2u, 4u) + l3);
            if (256u * E + S.krt[0][0].sub != b + frac_q8(s, 2u, 3u) + l3)
                printf("  the kick's next %u, want %u\n", 256u * E + S.krt[0][0].sub, b + frac_q8(s, 2u, 3u) + l3);
            CHECK(256u * E + S.krt[0][0].sub == b + frac_q8(s, 2u, 3u) + l3);
        } else {
            l3 = 256u * E - b - frac_q8(s, 1u, 7u);
            CHECK(256u * E + 8u * 256u < b + frac_q8(s, 5u, 32u) && hits_of(2, 0, ~0u) == 1);
            if (256u * E + S.krt[0][1].sub != b + frac_q8(s, 5u, 32u) + l3)
                printf("  the flam's hit %u, want %u\n", 256u * E + S.krt[0][1].sub, b + frac_q8(s, 5u, 32u) + l3);
            CHECK(256u * E + S.krt[0][1].sub == b + frac_q8(s, 5u, 32u) + l3);
        }
    }
    printf("ok %s\n", cur);
}

/* pins (as before stage 3, and after): (1) multiply 4 on a step nudged +3 (L / 8), its last hit at 7 L / 8, before its
 * un-nudged successor: four hits from its own time. (2) stage 2's latch with multiply 4 on the step the skip plays at
 * 529,200: its hits from there, none two at once */
static void t_ratchet_late(void)
{
    uint32_t L, own;
    int i, k;
    cur = "ratchet-late";
    reset();
    L = seq_step_q8(&S, 0);
    note(0, 1, 60, 100);
    st(0, 1)->nudge = 3;
    st(0, 1)->comp = SC_MULTIPLY;
    st(0, 1)->cval = 3;
    note(0, 2, 62, 100);
    start();
    run_blocks(3u * L16);
    own = L + L / 24u * 3u;
    CHECK(count(E_ON, 0) == 5 && on_n(4)->a == 62 && near(on_n(4)->t, 2u * L / 256u, SEQ_NEAR_T));
    for (k = 0; k < 4; k++)
        CHECK(on_n(k)->a == 60 && near(on_n(k)->t, (own + (uint32_t)k * (L / 4u)) / 256u, SEQ_NEAR_T));
    reset();
    P.pat[0][0].scale = TS_16;
    for (i = 0; i < 16; i++)
        note(0, i, 40 + i, i + 1);
    st(0, 14)->comp = SC_MULTIPLY;
    st(0, 14)->cval = 3;
    latch_run(20.0f, latch_six(241u) + 100u);
    CHECK(notes_apart(E_ON, 0, 4000u));
    CHECK(count(E_ON, 0) == 6 && on_n(1)->b == 15 && on_n(1)->t == 529200u && on_n(5)->b == 16);
    for (k = 1; k < 4; k++)
        CHECK(on_n(1 + k)->b == 15 && near(on_n(1 + k)->t, 529200u + (uint32_t)k * 8820u, SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* pin: under a clock in (ticks 1,001 samples apart: 110.1 BPM, the span leaving 8 over 9 and 2 over 3) a step's nine
 * hits and the kit's three beside it are fractions of the span measured when the step fired: hit i of n at the step's own
 * time (its sub0) plus frac(span, i, n), read exactly as the countdown written */
static void t_clockin_subdiv(void)
{
    static const uint32_t D[4] = {1001, 1001, 1001, 1001};
    uint32_t at = 1001u, q0 = 0, q1 = 0, q, want;
    int ti = 0, n0 = 0, n1 = 0, c;
    cur = "clockin-subdiv";
    reset();
    par[1][TP_ENGINE] = EG_DRUMLINE;
    note(0, 12, 60, 100);
    st(0, 12)->comp = SC_MULTIPLY;
    st(0, 12)->cval = 8;
    note(1, 12, 1, 100);
    pat_stw(&P, &P.pat[1][0], 12)->comp = SC_MULTIPLY;
    pat_stw(&P, &P.pat[1][0], 12)->cval = 2;
    S.clock = SEQ_CLK_RECEIVE;
    seq_ext_clock(&S);
    start();
    while ((n0 < 9 || n1 < 3) && now < 4u * SEQ_FS) {
        ext_step(&at, D, &ti);
        if ((c = (int)count(E_ON, 0)) > n0) {
            if (!n0) {                           /* the step fires: its span and origin then (no carry: on time) */
                CHECK(S.ext && S.t[0].span_q8 % 9u >= 2u && S.t[0].span_q8 % 3u >= 2u && count(E_DRUM, 1) == 1);
                q0 = 256u * now + S.t[0].sub0;
            }
            n0 = c;
            if (n0 < 9) {                        /* the hit after this one: its own fraction of the span */
                q = 256u * now + S.t[0].sub_to_next;
                want = q0 + frac_q8(S.t[0].span_q8, (uint32_t)n0, 9u);
                if (q != want)
                    printf("  hit %d: %u, want %u\n", n0, q, want);
                CHECK(q == want);
            }
        }
        if ((c = (int)count(E_DRUM, 1)) > n1) {
            if (!n1)
                q1 = 256u * now + S.t[1].sub0;
            n1 = c;
            if (n1 < 3) {
                q = 256u * now + S.krt[1][0].sub;
                CHECK(q == q1 + frac_q8(S.t[1].span_q8, (uint32_t)n1, 3u));
            }
        }
    }
    CHECK(n0 == 9 && n1 == 3 && S.ext);
    printf("ok %s\n", cur);
}

/* pin: a clock in at exactly 120 BPM (ticks 919, 919, 919, 918 apart) stops right after a ratcheted 8-sixteenth step
 * fires, its 0.5 s timeout mid-step: the hits after it as before it, each within SEQ_NEAR_T of the firing plus k L / 9,
 * none two in one sample; and a strum's step roll of 4 notes at roll 20 begun with it, finished after the timeout, at
 * k L / 63 * 20 (at 120 BPM every span here divides, so the fractions agree with them: a hand-over's burst guard) */
static void t_clockin_handover(void)
{
    static const uint32_t D[4] = {919, 919, 919, 918};
    uint32_t at = 919u, f, L;
    int ti = 0, k;
    cur = "clockin-handover";
    reset();
    P.pat[0][0].scale = TS_8;
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    st(0, 1)->comp = SC_MULTIPLY;
    st(0, 1)->cval = 8;
    par[1][TP_PLAYER] = PL_STRUM;
    par[1][TP_P1] = 20;
    P.pat[1][0].scale = TS_8;
    for (k = 0; k < 4; k++)
        pat_stw(&P, &P.pat[1][0], 1)->note[k] = (uint8_t)(60 + 4 * k);
    pat_stw(&P, &P.pat[1][0], 1)->vel = 100;
    S.clock = SEQ_CLK_RECEIVE;
    seq_ext_clock(&S);
    start();
    while (count(E_ON, 0) < 2 && now < 2u * SEQ_FS)
        ext_step(&at, D, &ti);
    f = now;
    CHECK(count(E_ON, 0) == 2 && on_n(1)->a == 62 && S.ext && seq_tempo(&S) == 120.0f && count(E_ON, 1) == 1);
    L = 8u * (uint32_t)((float)SEQ_FS * 60.0f / 120.0f / 4.0f * 256.0f);
    run_blocks(SEQ_FS);                          /* (no more ticks: internal again half a second on) */
    CHECK(!S.ext);
    CHECK(notes_apart(E_ON, 0, 1u) && count(E_ON, 0) >= 10);
    for (k = 1; k < 9; k++) {
        ev_t *e = on_n(1 + k);
        if (!near(e->t, f + (uint32_t)k * (L / 9u) / 256u, SEQ_NEAR_T))
            printf("  hit %d at %u, want %u\n", k, e->t, f + (uint32_t)k * (L / 9u) / 256u);
        CHECK(e->a == 62 && near(e->t, f + (uint32_t)k * (L / 9u) / 256u, SEQ_NEAR_T));
    }
    CHECK(notes_apart(E_ON, 1, 1u) && count(E_ON, 1) == 4);
    for (k = 0; k < 4; k++)
        CHECK(near(nth(E_ON, 1, k)->t, f + (uint32_t)k * (L / 63u * 20u) / 256u, SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* pin: the tempo written through seq_set_tempo just after step 1 fires (120 -> 60) takes effect at the next
 * sixteenth: step 2's countdown is re-derived from its position (the sixteenth at 38,587.5 = 5,512.5 + 3 x 11,025),
 * so it fires there instead of on the old grid's 22,050, and its hits are its fractions of the 44,100-sample span
 * measured at 60, 11,025 apart */
static void t_ratchet_slow(void)
{
    uint32_t s;
    int k;
    cur = "ratchet-slow";
    reset();
    P.pat[0][0].scale = TS_4;
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    st(0, 1)->comp = SC_MULTIPLY;
    st(0, 1)->cval = 3;
    start();
    seq_set_tempo(&S, 60.0f);
    s = (uint32_t)tq8(96u, (uint32_t)((float)SEQ_FS * 60.0f / 60.0f / 4.0f * 256.0f));
    run_blocks(80000u);
    CHECK(count(E_ON, 0) == 5 && near(on_n(1)->t, 38587u, SEQ_NEAR_T));
    for (k = 1; k < 4; k++)
        CHECK(near(on_n(1 + k)->t, on_n(1)->t + frac_q8(s, (uint32_t)k, 4u) / 256u, SEQ_NEAR_T) &&
              near(on_n(1 + k)->t, 38587u + (uint32_t)k * 11025u, SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* ------------------------------------------- a tempo change: at the next sixteenth, for what is scheduled --- */
/* the sixteenths at 120 and 90 BPM, samples Q8 (5,512.5 and 7,350 exactly) */
#define T120_Q8 1411200u
#define T90_Q8 1881600u
/* sixteenth n's time (samples): the tempo 120 up to the boundary at sixteenth k, 90 after it (the span of a sixteenth
 * is the tempo in force at its own boundary, so the change lands on sixteenth k's boundary and is 90 from there) */
static uint32_t bnd_at(uint32_t n, uint32_t k)
{
    return n <= k ? (uint32_t)((uint64_t)n * T120_Q8 / 256u)
                  : (uint32_t)((uint64_t)k * T120_Q8 / 256u + (uint64_t)(n - k) * T90_Q8 / 256u);
}
/* tick n (0-based) of the MIDI clock out, in Q8: its sixteenth's boundary plus its sixths (4 position ticks each) */
static uint64_t clk_want(uint32_t n, uint32_t k)
{
    uint32_t N = n / 6u, j = n % 6u;
    return (uint64_t)bnd_at(N, k) * 256u + (uint64_t)j * (N < k ? T120_Q8 : T90_Q8) / 6u;
}

/* a tempo change mid-bar takes effect at the next sixteenth for what the grid schedules: a step whose countdown
 * spans the change lands on its position at the new tempo (a step of two sixteenths: step 5 at 45,937.5, the
 * sixteenth after the one the change takes effect at (38,587.5), not the 44,100 its countdown was set for), a held
 * note keeps the length it began with, a running step's ratchets keep the span and spacing they froze, and a playing
 * grid arp and the MIDI clock out are on the new grid from it. Scale 1 needs no retime: a step's countdown is the
 * sixteenth in progress, which the change leaves alone, so these use steps and periods that span sixteenths */
static void t_tempo_change(void)
{
    uint32_t k;
    ev_t *e;
    cur = "tempo-change";
    /* (a) 16 steps of two sixteenths, the tempo written at 36,000 (mid step 4, which spans 33,075 .. 44,100): the
     * pass runs at the sixteenth at 38,587.5, so step 4 is still on 120's grid and step 5 lands on 45,937.5 (the
     * sixteenth it falls on at the new tempo), every step after two 90 BPM sixteenths apart */
    reset();
    P.pat[0][0].scale = TS_2;
    for (k = 0; k < 16; k++)
        note(0, (int)k, 40 + (int)k, 100);
    start();
    run_to(36000u);
    seq_set_tempo(&S, 90.0f);
    run_to(bnd_at(30u, 7u) + 1000u);
    CHECK(count(E_ON, 0) == 16);
    for (k = 0; k < 16; k++) {
        uint32_t want = bnd_at(2u * k, 7u);
        if (!near(on_n((int)k)->t, want, SEQ_NEAR_T) || on_n((int)k)->a != 40 + (int)k)
            printf("  step %u at %u, its sixteenth %u\n", k, on_n((int)k)->t, want);
        CHECK(near(on_n((int)k)->t, want, SEQ_NEAR_T) && on_n((int)k)->a == 40 + (int)k);
    }
    /* (b) a held note keeps its length: ten 1x steps from 0, its off at 55,125 though the tempo dropped at 22,050; a
     * running ratchet on a step of four sixteenths (fired at 22,050) keeps its hits 5,512.5 apart, the last three
     * after the change; the step after it is re-derived onto the sixteenth at 49,612.5 */
    reset();
    P.pat[0][0].scale = TS_4;
    note(0, 1, 60, 100);
    note(0, 2, 62, 100);
    st(0, 1)->comp = SC_MULTIPLY;
    st(0, 1)->cval = 3;
    note(1, 0, 72, 100);
    st(1, 0)->len = 40;                          /* (ten 1x steps: 55,125 samples at 120) */
    start();
    run_to(23000u);
    seq_set_tempo(&S, 90.0f);                    /* (mid step 2, the pass at the sixteenth at 27,562.5) */
    run_to(60000u);
    CHECK(count(E_ON, 0) == 5);
    for (k = 0; k < 4; k++) {
        uint32_t want = 22050u + k * 5512u + k / 2u;   /* (22,050 + 5,512.5 k) */
        if (!near(on_n((int)k)->t, want, SEQ_NEAR_T))
            printf("  ratchet %u at %u, its step's grid %u\n", k, on_n((int)k)->t, want);
        CHECK(near(on_n((int)k)->t, want, SEQ_NEAR_T));
    }
    if (!near(on_n(4)->t, bnd_at(8u, 5u), SEQ_NEAR_T))
        printf("  step 3 at %u, its sixteenth %u\n", on_n(4)->t, bnd_at(8u, 5u));
    CHECK(on_n(4)->a == 62 && near(on_n(4)->t, bnd_at(8u, 5u), SEQ_NEAR_T));   /* (49,612.5) */
    e = nth(E_ON, 1, 0);
    CHECK(e && near(off_of(e)->t, 55125u, 1));
    /* (c) a playing grid arp of three sixteenths begun so its first note is at 16,537.5 (the sixteenth at 27,562.5
     * retimes it from 33,075 to 34,912.5, and the ones after on the new grid) */
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 2;                           /* 72 ticks: 3 sixteenths */
    par[0][TP_P3] = 1;
    start();
    run_to(L16 / 2);
    seq_key(&S, 0, 60, 1, 100);
    run_to(25000u);
    seq_set_tempo(&S, 90.0f);
    run_to(90000u);
    CHECK(count(E_ON, 0) == 4);
    for (k = 0; k < 4; k++) {
        uint32_t want = bnd_at(3u + 3u * k, 5u);
        if (!near(on_n((int)k)->t, want, SEQ_NEAR_T))
            printf("  arp note %u at %u, its point %u\n", k, on_n((int)k)->t, want);
        CHECK(near(on_n((int)k)->t, want, SEQ_NEAR_T));
    }
    /* (d) the MIDI clock out on the new grid from the sixteenth the change takes effect at (22050): each tick at the
     * sixths of the sixteenth it falls in */
    reset();
    S.clock = SEQ_CLK_SEND;
    start();
    run_blocks(17000u);                          /* (mid sixteenth 4; a block at a time: the clock out is not an
                                                  * event, so a coarse advance would send one tick a sixteenth) */
    seq_set_tempo(&S, 90.0f);
    run_blocks(2u * 16u * L16);
    {
        uint32_t n = 0;
        for (k = 0; k < (uint32_t)nev; k++) {
            uint64_t want, q;
            int ok;
            if (ev[k].kind != E_MIDI || ev[k].a != 0xF8)
                continue;
            q = (uint64_t)ev[k].t * 256u;
            want = clk_want(n, 4u);
            ok = q + (uint64_t)SEQ_NEAR_T * 256u >= want && q <= want + (uint64_t)(256u + SEQ_NEAR_T) * 256u;
            if (!ok)
                printf("  clock: tick %u at %u samples, its position %llu Q8\n", n, ev[k].t, (unsigned long long)want);
            CHECK(ok);
            n++;
        }
        CHECK(n > 17u * 6u);
    }
    printf("ok %s\n", cur);
}

/* a change and back inside one sixteenth (120 -> 90 -> 120): the flag is set at every write, so the pass at the next
 * sixteenth re-derives the countdowns at 120 and nothing is left on the middle tempo's grid */
static void t_tempo_aba(void)
{
    uint32_t k;
    cur = "tempo-aba";
    reset();
    P.pat[0][0].scale = TS_2;
    for (k = 0; k < 16; k++)
        note(0, (int)k, 40 + (int)k, 100);
    start();
    run_to(6u * L16 + 2000u);                    /* (mid step 4, which spans 33,075 .. 44,100) */
    seq_set_tempo(&S, 90.0f);
    run(1u);
    seq_set_tempo(&S, 120.0f);
    run_to(31u * L16 + 1000u);
    CHECK(count(E_ON, 0) == 16);
    for (k = 0; k < 16; k++) {
        if (!near(on_n((int)k)->t, 11025u * k, SEQ_NEAR_T) || on_n((int)k)->a != 40 + (int)k)
            printf("  step %u at %u, its sixteenth %u\n", k, on_n((int)k)->t, 11025u * k);
        CHECK(near(on_n((int)k)->t, 11025u * k, SEQ_NEAR_T) && on_n((int)k)->a == 40 + (int)k);
    }
    CHECK(S.bpm == 120.0f);
    printf("ok %s\n", cur);
}

/* a tempo knob turned continuously: 200 writes, 441 samples apart, 120 -> 140 inside the first bar. One pass a
 * sixteenth, no step moved twice and none stalled: every step once, in order, on its own sixteenth's boundary (the
 * boundary the sweep's tempo history gives it, not merely not early -- a stale 120 countdown fires late) */
#define NSWEEP 200
static float sweep_bpm(int i) { return 120.0f + (float)i * 0.1f; }
static uint32_t sweep_six(float bpm) { return (uint32_t)((float)SEQ_FS * 60.0f / bpm / 4.0f * 256.0f); }
static void sweep_bounds(uint32_t *bnd, int n)
{
    int i = 0, k;
    uint32_t b = 0;
    float bpm = 120.0f;
    bnd[0] = 0;
    for (k = 1; k < n; k++) {
        b += sweep_six(bpm);                     /* (the span of the sixteenth starting at bnd[k - 1]) */
        bnd[k] = b;
        while (i < NSWEEP && (uint64_t)(441u * (uint32_t)(i + 1)) * 256u < b)
            bpm = sweep_bpm(++i);
    }
}
static void t_tempo_sweep(void)
{
    static uint32_t bnd[40];
    uint32_t k, i;
    cur = "tempo-sweep";
    reset();
    P.pat[0][0].scale = TS_2;
    for (k = 0; k < 16; k++)
        note(0, (int)k, 40 + (int)k, 100);
    sweep_bounds(bnd, 32);
    start();
    for (i = 0; i < NSWEEP; i++) {
        run_to(441u * (i + 1u));
        seq_set_tempo(&S, sweep_bpm((int)i + 1));
    }
    run_to(bnd[30] / 256u + 1000u);
    CHECK(count(E_ON, 0) == 16);
    for (k = 0; k < 16; k++) {
        uint32_t want = bnd[2u * k] / 256u;
        if (!near(on_n((int)k)->t, want, SEQ_NEAR_T) || on_n((int)k)->a != 40 + (int)k)
            printf("  step %u at %u, its sixteenth %u\n", k, on_n((int)k)->t, want);
        CHECK(near(on_n((int)k)->t, want, SEQ_NEAR_T) && on_n((int)k)->a == 40 + (int)k);
    }
    printf("ok %s\n", cur);
}

/* a tempo change during a one-bar count-in: the metronome's clicks, the MIDI clock out and a held arp take it at the
 * next sixteenth (the pass runs on the count-in's own sixteenth: it is called after six_tick returns, and that
 * branch sets six_cur and six_to_next in its tail), and bar 1's step 1 starts on the new grid */
static void t_tempo_countin(void)
{
    static const uint32_t CLICK[5] = {0u, 22050u, 49612u, 79012u, 108412u};
    uint32_t k, i, n = 0;
    cur = "tempo-countin";
    reset();
    note(0, 0, 60, 100);
    par[1][TP_PLAYER] = PL_ARP;
    par[1][TP_P1] = 2;                           /* 72 ticks: 3 sixteenths, its notes span the change */
    par[1][TP_P3] = 1;
    S.rec = 1;
    S.metronome = 1;
    S.count_in = 1;
    S.clock = SEQ_CLK_SEND;
    start();
    run_blocks(L16 / 2);
    seq_key(&S, 1, 60, 1, 100);
    run_blocks(4u * L16 + 1000u - now);
    seq_set_tempo(&S, 90.0f);                    /* (mid sixteenth 5 of the count-in) */
    run_blocks(110000u - now);                   /* (past bar 1's downbeat at 108,412.5; a block at a time, so the
                                                  * clock out sends its six ticks a sixteenth) */
    CHECK(count(E_METRO, -1) == 5);
    for (k = 0; k < 5; k++) {
        if (!near(nth(E_METRO, -1, (int)k)->t, CLICK[k], SEQ_NEAR_T) || nth(E_METRO, -1, (int)k)->a != (k == 0 || k == 4))
            printf("  click %u at %u, its bar's beat %u\n", k, nth(E_METRO, -1, (int)k)->t, CLICK[k]);
        CHECK(near(nth(E_METRO, -1, (int)k)->t, CLICK[k], SEQ_NEAR_T) && nth(E_METRO, -1, (int)k)->a == (k == 0 || k == 4));
    }
    CHECK(count(E_ON, 0) == 1 && near(on_n(0)->t, 108412u, SEQ_NEAR_T));   /* (bar 1's step 1) */
    CHECK(count(E_ON, 1) == 6);
    for (k = 0; k < 6; k++) {
        uint32_t want = bnd_at(1u + 3u * k, 5u);
        if (!near(nth(E_ON, 1, (int)k)->t, want, SEQ_NEAR_T))
            printf("  arp note %u at %u, its point %u\n", k, nth(E_ON, 1, (int)k)->t, want);
        CHECK(near(nth(E_ON, 1, (int)k)->t, want, SEQ_NEAR_T));
    }
    for (i = 0; i < (uint32_t)nev; i++) {
        uint64_t want, q;
        int ok;
        if (ev[i].kind != E_MIDI || ev[i].a != 0xF8)
            continue;
        q = (uint64_t)ev[i].t * 256u;
        want = clk_want(n, 5u);
        ok = q + (uint64_t)SEQ_NEAR_T * 256u >= want && q <= want + (uint64_t)(256u + SEQ_NEAR_T) * 256u;
        if (!ok)
            printf("  clock: tick %u at %u samples, its position %llu Q8\n", n, ev[i].t, (unsigned long long)want);
        CHECK(ok);
        n++;
    }
    CHECK(n >= 16u * 6u);                        /* (a tick a sixth of each of the count-in's 16 sixteenths) */
    printf("ok %s\n", cur);
}

/* pin: a stall of 2.5 gaps right after a step with eight hits fires: one hit at the stall's end, the next a gap on */
static void t_ratchet_stall(void)
{
    uint32_t L, E;
    cur = "ratchet-stall";
    reset();
    P.pat[0][0].scale = TS_4;
    L = seq_step_q8(&S, 0);
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_MULTIPLY;
    st(0, 0)->cval = 7;
    start();
    E = L / 8u * 5u / 2u / 256u;
    now += E;
    seq_advance(&S, E, &sink);
    CHECK(count(E_ON, 0) == 2 && on_n(1)->t == E);
    CHECK(run_to_ev(E_ON, 0, 3, E + L / 256u));
    CHECK(near(on_n(2)->t, E + L / 8u / 256u, SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* pin: nine hits on a step nudged +12 at 1x (half a step late: hits 5 .. 8 past its successor's time), its successor
 * un-nudged with its own note: those hits do not play, cancelled by the successor's firing */
static void t_subdiv_clip(void)
{
    int i, n = 0;
    cur = "subdiv-clip";
    reset();
    note(0, 1, 60, 100);
    st(0, 1)->nudge = 12;
    st(0, 1)->comp = SC_MULTIPLY;
    st(0, 1)->cval = 8;
    note(0, 2, 62, 100);
    start();
    run_blocks(4u * L16);
    for (i = 0; i < count(E_ON, 0); i++)
        n += on_n(i)->a == 60 && on_n(i)->t < 2u * L16;
    CHECK(count(E_ON, 0) == 6 && n == 5 && on_n(5)->a == 62 && near(on_n(5)->t, 2u * L16 + 1u, SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* the property (300 seeded cases: tempo 60..180, a 1/32 .. 16-sixteenth scale, multiply 2..9 or flam 1..9 on a step
 * nudged -12..0, its successor un-nudged with a note of its own): exactly n notes before the successor's, hit k at the
 * step's own note plus its fraction of the measured span, within SEQ_NEAR_T */
static void t_prop_subdiv(void)
{
    static const uint8_t H[NTS] = {1, 2, 4, 6, 8, 10, 12, 16, 32};
    uint32_t seed, six, s, h, n, gap, w;
    int sc, p, k, ons;
    cur = "prop-subdiv";
    for (seed = 1; seed <= 300; seed++) {
        prop_rng = seed * 2654435761u + 7u;
        reset();
        S.bpm = 60.0f + (float)prop_rand(12000) / 100.0f;
        six = seq_step_q8(&S, 0);
        sc = (int)prop_rand(NTS);
        h = H[sc];
        p = 1 + (int)prop_rand(3);
        P.pat[0][0].scale = (uint8_t)sc;
        note(0, p, 60, 100);
        st(0, p)->nudge = (int8_t)-(int)prop_rand(13);
        if (prop_rand(2)) {
            n = 2u + prop_rand(8);
            gap = 0;
            st(0, p)->comp = SC_MULTIPLY;
            st(0, p)->cval = (uint8_t)(n - 1u);
        } else {
            n = 2;
            gap = 1u + prop_rand(9);
            st(0, p)->comp = SC_FLAM;
            st(0, p)->cval = (uint8_t)(gap - 1u);
        }
        note(0, p + 1, 62, 100);
        s = (uint32_t)(tq8((uint32_t)(p + 1) * 12u * h, six) - tq8((uint32_t)p * 12u * h, six));
        start();
        CHECK(run_to_ev(E_ON, 0, (int)n + 1, (uint32_t)((uint64_t)(p + 3) * 12u * h * six / 24u / 256u)));
        ons = count(E_ON, 0);
        for (k = 0; k < ons; k++) {
            int ok = 1;
            ev_t *e = on_n(k);
            if (k < (int)n) {
                w = on_n(0)->t + (gap ? frac_q8(s, k ? gap : 0u, 32u) : frac_q8(s, (uint32_t)k, n)) / 256u;
                ok = e->a == 60 && near(e->t, w, SEQ_NEAR_T);
            } else
                ok = k == (int)n && e->a == 62;
            if (!ok)
                printf("  seed %u at %.2f BPM, scale %d step %d nudge %d, %u hits (flam %u): note %d (%d) at %u\n", seed,
                       (double)S.bpm, sc, p, st(0, p)->nudge, n, gap, k, e->a, e->t);
            CHECK(ok);
        }
        CHECK(ons == (int)n + 1);
    }
    printf("ok %s\n", cur);
}

/* the property under every session (300 seeded: tempo 60..180, four players -- an arp on keys pressed and released, a
 * step-fed arp, a strum's step rolls, direct notes with ratchets --, a fill, a scene switch, a stop and a start): a
 * note's tag has one off after its on and none before it, and the session ends with nothing left on. The off table is
 * shared by the players' note-ends and the steps' (stage 6b), so an entry dropped, fired before its note or left
 * behind shows here */
#define PROP_OFF_RANGE ((uint32_t)NTRK << 17)   /* (every tag under 0x20000: TAG_STEP's bits, 1024 a ratchet) */
static uint8_t prop_off_on[PROP_OFF_RANGE];
static uint32_t prop_off_seen[8192];              /* (the tags that went on: checked again at the end) */
static int prop_off_nseen;
static int prop_off_check(uint32_t seed, char *why, size_t nwhy)
{
    int i, k;
    memset(prop_off_on, 0, sizeof prop_off_on);
    prop_off_nseen = 0;
    for (i = 0; i < nev; i++) {
        const ev_t *e = &ev[i];
        uint32_t key;
        if (e->trk < 0 || e->trk >= NTRK || (e->kind != E_ON && e->kind != E_OFF))
            continue;
        if (e->tag >= 0x20000u) {
            snprintf(why, nwhy, "seed %u: tag %x is beyond the tags this test knows", seed, e->tag);
            return 0;
        }
        key = (uint32_t)e->trk << 17 | e->tag;
        if (e->kind == E_ON) {
            if (prop_off_on[key]) {
                snprintf(why, nwhy, "seed %u: track %d tag %x on at %u while its last note is still on", seed,
                         e->trk, e->tag, e->t);
                return 0;
            }
            prop_off_on[key] = 1;
            if (prop_off_nseen >= (int)(sizeof prop_off_seen / sizeof prop_off_seen[0])) {
                snprintf(why, nwhy, "seed %u: more notes on than this test's list holds", seed);
                return 0;
            }
            prop_off_seen[prop_off_nseen++] = key;
        } else if (!prop_off_on[key]) {
            snprintf(why, nwhy, "seed %u: track %d tag %x off at %u with no note on before it", seed, e->trk,
                     e->tag, e->t);
            return 0;
        } else
            prop_off_on[key] = 0;
    }
    for (k = 0; k < prop_off_nseen; k++)
        if (prop_off_on[prop_off_seen[k]]) {
            snprintf(why, nwhy, "seed %u: track %d tag %x still on at the end", seed,
                     (int)(prop_off_seen[k] >> 17), prop_off_seen[k] & 0x1FFFFu);
            return 0;
        }
    return 1;
}
static void t_prop_offs(void)
{
    static const uint8_t eight[8] = {48, 52, 55, 59, 60, 64, 67, 71};
    const uint32_t bar = 16u * L16;
    uint32_t seed;
    char why[192];
    cur = "prop-offs";
    for (seed = 1; seed <= 300; seed++) {
        int t, p, i;
        prop_rng = seed * 2654435761u + 13u;
        reset();
        S.bpm = 60.0f + (float)prop_rand(12000) / 100.0f;
        par[0][TP_PLAYER] = PL_ARP;                     /* keys held and let go */
        par[0][TP_P1] = (uint8_t)(5 + prop_rand(4));
        par[0][TP_AP1] = (uint8_t)prop_rand(128);
        par[0][TP_P3] = (uint8_t)(1 + prop_rand(2));
        par[1][TP_PLAYER] = PL_ARP;                     /* the steps alone: a step arp */
        par[1][TP_P1] = (uint8_t)(5 + prop_rand(4));
        par[1][TP_AP1] = (uint8_t)prop_rand(128);
        par[2][TP_PLAYER] = PL_STRUM;                   /* its steps' chords, rolled or not */
        par[2][TP_P1] = (uint8_t)(prop_rand(3) ? 8 + (int)prop_rand(40) : 0);
        seq_maestro_record(&S, 2, eight, 8);
        for (t = 0; t < 4; t++) {                       /* a pattern a track: notes, ratchets */
            tpat_t *tp = &P.pat[t][0];
            tp_len_set(tp, 16);
            tp->scale = (uint8_t)(prop_rand(2) ? TS_1 : TS_2);
            for (p = 0; p < 16; p++) {
                if (prop_rand(2))
                    continue;
                for (i = 0; i < SN; i++)
                    pat_stw(&P, tp, p)->note[i] = (uint8_t)(48 + 12 * t + 3 * i + prop_rand(3));
                pat_stw(&P, tp, p)->vel = (uint8_t)(60 + prop_rand(60));
                if (!prop_rand(6)) {
                    pat_stw(&P, tp, p)->comp = SC_MULTIPLY;
                    pat_stw(&P, tp, p)->cval = (uint8_t)prop_rand(4);
                }
            }
        }
        P.scene[1].used = 1;                            /* a second scene, switched at a bar line */
        for (t = 0; t < NTRK; t++) {
            P.scene[1].pat[t] = 1;
            tp_len_set(&P.pat[t][1], 16);
            for (p = 0; p < 16; p++)
                if (prop_rand(3)) {
                    pat_stw(&P, &P.pat[t][1], p)->note[0] = (uint8_t)(50 + 12 * t + prop_rand(6));
                    pat_stw(&P, &P.pat[t][1], p)->vel = 90;
                }
        }
        pat_stw(&P, &P.pat[AUX_PUNCH][0], 4)->note[0] = 1 + PX_MEL + PX_BUILD;   /* a fill over the bar */
        pat_stw(&P, &P.pat[AUX_PUNCH][0], 4)->vel = 100;
        pat_stw(&P, &P.pat[AUX_PUNCH][0], 4)->len = 4;
        start();
        run(2 * bar);
        seq_key(&S, 0, 60, 1, 100);
        run(2 * bar);
        seq_cue_scene(&S, 1, 0);
        run(bar);
        seq_key(&S, 0, 60, 0, 0);
        run(bar);
        stop();
        run(2000);
        start();
        run(bar);
        stop();
        run(2000);
        if (!prop_off_check(seed, why, sizeof why)) {
            printf("FAIL %s: %s\n", cur, why);
            exit(1);
        }
    }
    printf("ok %s\n", cur);
}

/* the off table is SEQ_PENDING entries shared by the tracks' notes and the players' note-ends (stage 6b): at 16 a
 * player's note takes the last slot, so the soonest off goes early -- as a track's own does -- and the new note's own
 * off is kept */
static void t_offs_full(void)
{
    static const uint8_t eight[8] = {48, 52, 55, 59, 60, 64, 67, 71};
    ev_t *n0, *o0, *an, *ao;
    uint32_t t0;
    int i, j;
    cur = "offs-full";
    reset();
    for (i = 0; i < 4; i++) {                 /* 16 notes, twelve steps long: the table full at step 4 */
        for (j = 0; j < SN; j++)
            st(0, i)->note[j] = (uint8_t)(60 + 4 * i + j);
        st(0, i)->vel = 100;
        st(0, i)->len = 48;                   /* (quarter steps: twelve sixteenths) */
    }
    start();
    run_to(4 * L16 + 100);
    CHECK(count(E_ON, 0) == 16);
    par[0][TP_PLAYER] = PL_ARP;               /* the same track, now an arp on a key: its note's off takes a slot */
    par[0][TP_P1] = 1;                        /* 1/4: long enough that its own off is not the soonest */
    par[0][TP_AP1] = 114;                     /* gate 90 % of its period */
    run(10);
    seq_key(&S, 0, 60, 1, 100);
    CHECK(run_to_ev(E_ON, 0, 17, 12 * L16));
    t0 = nth(E_ON, 0, 16)->t;
    CHECK(count(E_ON, 0) == 17 && count(E_OFF, 0) == 1);   /* (one early off; the arp's own still to come) */
    n0 = nth(E_ON, 0, 0);
    o0 = off_of(n0);
    CHECK(o0 && near(o0->t, t0, SEQ_NEAR_T));   /* the soonest of the 16 went early, at the arp's note */
    for (i = 1; i < 17; i++)                    /* and every other note keeps its off, still to come */
        CHECK(off_of(nth(E_ON, 0, i)) == 0);
    run_to(12 * L16 - 1);                       /* (before the arp's next note, which would end this one) */
    an = nth(E_ON, 0, 16);
    ao = off_of(an);
    /* the arp's own off was the one kept: gate 114 of its period (a 1/4 arp: ~3.6 sixteenths), not fired at once */
    CHECK(ao && near(ao->t - an->t, 4u * L16 * 114u / 127u, 4));
    seq_key(&S, 0, 60, 0, 0);                   /* (the key let go: the arp's notes end with it) */
    run(1000);
    run_to(16 * L16 - 100);
    CHECK(count(E_ON, 0) == count(E_OFF, 0));   /* every note's off came, the early one and the arp's */
    for (i = 0; i < count(E_ON, 0); i++)
        CHECK(off_of(nth(E_ON, 0, i)) != 0);
    /* the strum's case (re-read item 8): two strums of 8 notes over long steps fill the table, and a third strum's
     * notes all play -- the soonest offs go early, none of the notes is dropped */
    reset();
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 0;                        /* (at once: a step's 8-note chord together) */
    seq_maestro_record(&S, 0, eight, 8);
    for (i = 0; i < 3; i++) {
        st(0, 2 * i)->note[0] = (uint8_t)(48 + i);
        st(0, 2 * i)->vel = 100;
        st(0, 2 * i)->len = 24;               /* six steps: two strums' notes fill the table */
    }
    start();
    run_to(5 * L16);
    CHECK(count(E_ON, 0) == 24);              /* three strums of 8: none of the third's notes dropped */
    for (i = 0; i < 8; i++) {                 /* the first strum's, the soonest: their offs went at the third's */
        ev_t *o = off_of(nth(E_ON, 0, i));
        CHECK(o && near(o->t, 4 * L16, SEQ_NEAR_T));
    }
    run_to(11 * L16);
    CHECK(count(E_OFF, 0) == 24);
    for (i = 0; i < 24; i++)
        CHECK(off_of(nth(E_ON, 0, i)) != 0);
    printf("ok %s\n", cur);
}

/* --------------------------------------- the rolls: fractions of a span too (stage 3b) --- */
/* a maestro roll's notes as fractions of the track's step: at roll 63 (a step a note) note k is k steps after the
 * first, exactly, at a tempo whose sixteenth leaves a remainder over 63 (today each gap is short by one step's
 * remainder, the shortfall adding up). Read as 256 * (now - t0) + roll_to_next right after note k fires */
static void t_roll_exact(void)
{
    static const uint8_t eight[8] = {48, 52, 55, 59, 60, 64, 67, 71};
    uint32_t L, t0 = 0, q, want;
    int j, k;
    cur = "roll-exact";
    reset();
    for (j = 0;; j++) {                       /* (a sixteenth whose span leaves a remainder over 63) */
        S.bpm = (float)(12000 + j) / 100.0f;
        L = seq_step_q8(&S, 0);
        if (L % 63u)
            break;
    }
    CHECK(L % 63u);
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 63;
    seq_maestro_record(&S, 0, eight, 8);
    seq_key(&S, 0, 48, 1, 90);
    for (k = 0; k < 7; k++) {
        CHECK(run_to_ev(E_ON, 0, k + 1, 20u * SEQ_FS));
        if (!k)
            t0 = now;
        q = 256u * (now - t0) + S.player[0].roll_to_next;
        want = frac_q8(L, 63u * (uint32_t)(k + 1), 63u);
        if (q != want)
            printf("  note %d: %u, want %u (%d short; span %u)\n", k, q, want, (int)(want - q), L);
        CHECK(q == want);
    }
    printf("ok %s\n", cur);
}

/* a step roll's notes as fractions of the step's measured span: 4 notes at roll 20, the last at 60/63 of the span
 * (before the next step's strum replaces the roll; at 21 it would land on it), at the first tempo from 60 BPM whose
 * span leaves 2 or more over 63 (at 120 BPM a 1x span divides by 63 and this reads as before). Read as 256 * now +
 * sroll_to_next right after note k fires, from the strum's firing; the span is the step's own T(end) - T(start) of
 * its tick positions, not seq_step_q8's L. Then the case where the two differ: 104 BPM's half-sixteenth, whose second
 * step (ticks 12 .. 24) measures 814,154 Q8 where L is 814,153 -- the only case that tells the frozen measured span
 * from seq_step_q8, since a 1x step's tick span is numerically L (the roll-20 case above cannot), so it must not be
 * trimmed as a duplicate: with L frozen instead its readings are 1 Q8 out at notes 2 and 3 */
static void t_sroll_exact(void)
{
    uint32_t six, s, b = 0, q, want;
    int j, k;
    cur = "sroll-exact";
    reset();
    for (j = 0;; j++) {
        S.bpm = (float)(6000 + j) / 100.0f;
        six = seq_step_q8(&S, 0);             /* (the sixteenth: a 1x step is one, ticks 0 .. 24) */
        s = (uint32_t)(tq8(24u, six) - tq8(0u, six));
        if (s % 63u >= 2u)
            break;
    }
    CHECK(s % 63u >= 2u);
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 20;
    for (k = 0; k < 4; k++)
        st(0, 0)->note[k] = (uint8_t)(60 + 4 * k);
    st(0, 0)->vel = 100;
    note(0, 1, 48, 100);                      /* (the next step's strum, after the roll's last note) */
    start();                                  /* (step 1 at 0) */
    for (k = 0; k < 3; k++) {                 /* the readings after notes 0 .. 2 */
        CHECK(run_to_ev(E_ON, 0, k + 1, 20u * SEQ_FS));
        if (!k)
            b = 256u * now;
        q = 256u * now + S.player[0].sroll_to_next;
        want = b + frac_q8(s, 20u * (uint32_t)(k + 1), 63u);
        if (q != want)
            printf("  note %d: %u, want %u (span %u)\n", k, q, want, s);
        CHECK(q == want);
    }
    reset();
    S.bpm = 104.0f;
    six = seq_step_q8(&S, 0);
    s = (uint32_t)(tq8(24u, six) - tq8(12u, six));   /* (the second step's own ticks: 12 .. 24) */
    P.pat[0][0].scale = TS_HALF;
    tp_len_set(&P.pat[0][0], 1);
    CHECK(s == 814154u && seq_step_q8(&S, 0) == 814153u);   /* (the measured span against the nominal L) */
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 20;
    for (k = 0; k < 4; k++)
        st(0, 0)->note[k] = (uint8_t)(60 + 4 * k);
    st(0, 0)->vel = 100;
    start();
    CHECK(run_to_ev(E_ON, 0, 5, 20u * SEQ_FS));   /* (the second firing's first note: notes 0 .. 3 are the first's) */
    b = 256u * now;
    for (k = 0; k < 3; k++) {                     /* the readings after notes 4, 5 and 6 */
        q = 256u * now + S.player[0].sroll_to_next;
        want = b + frac_q8(s, 20u * (uint32_t)(k + 1), 63u);
        if (q != want)
            printf("  half step, note %d: %u, want %u (span %u)\n", k, q, want, s);
        CHECK(q == want);
        CHECK(run_to_ev(E_ON, 0, 6 + k, 20u * SEQ_FS));
    }
    printf("ok %s\n", cur);
}

/* a step roll's own amount: at 20, a step roll of 4 notes whose knob goes to 0 after its first note keeps the
 * roll-20 gaps (the amount is read when the roll begins; today the rest fire at once, on its countdown's carry) */
static void t_sroll_knob(void)
{
    uint32_t s, b = 0, want;
    int j, k;
    cur = "sroll-knob";
    reset();
    for (j = 0;; j++) {
        S.bpm = (float)(6000 + j) / 100.0f;
        s = seq_step_q8(&S, 0);
        if (s % 63u >= 2u)
            break;
    }
    CHECK(s % 63u >= 2u);
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 20;
    for (k = 0; k < 4; k++)
        st(0, 0)->note[k] = (uint8_t)(60 + 4 * k);
    st(0, 0)->vel = 100;
    note(0, 1, 48, 100);
    start();
    CHECK(run_to_ev(E_ON, 0, 1, 20u * SEQ_FS));
    b = 256u * now;
    par[0][TP_P1] = 0;                        /* (the knob, while the roll runs) */
    for (k = 1; k < 4; k++) {
        want = (b + frac_q8(s, 20u * (uint32_t)k, 63u)) / 256u;
        CHECK(run_to_ev(E_ON, 0, k + 1, 20u * SEQ_FS));
        if (!near(on_n(k)->t, want, SEQ_NEAR_T))
            printf("  note %d at %u, want %u (span %u)\n", k, on_n(k)->t, want, s);
        CHECK(near(on_n(k)->t, want, SEQ_NEAR_T));
    }
    printf("ok %s\n", cur);
}

/* a step roll keeps the span its step began with across a scene switch that changes the scale: a 1x step of 4 notes
 * at roll 63 on the last step before the line, the scene's pattern at 2x with its steps 1 and 2 empty (no strum to
 * replace the roll): its gaps stay the 1x step's (5,512.5 samples, not 11,025; today the notes after the switch take
 * the new scale's L). Note 1 on the line: the roll counts from the strum's firing, up to SEQ_DUE early, and the
 * switch is done in six_tick before the players fire */
static void t_sroll_switch_span(void)
{
    uint32_t six, sx, t0, k;
    int i;
    cur = "sroll-switch-span";
    reset();
    six = seq_step_q8(&S, 0);                 /* (the sixteenth, 5,512.5 samples at 120 BPM) */
    sx = (uint32_t)(tq8(384u, six) - tq8(360u, six));   /* (step 16's own ticks: the span it begins the roll with) */
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 63;
    for (i = 0; i < 4; i++)
        st(0, 15)->note[i] = (uint8_t)(60 + 4 * i);
    st(0, 15)->vel = 100;
    P.pat[0][1].scale = TS_2;
    for (i = 2; i < 8; i++) {
        pat_stw(&P, &P.pat[0][1], i)->note[0] = (uint8_t)(40 + i);
        pat_stw(&P, &P.pat[0][1], i)->vel = 100;
    }
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    start();
    run_to(T16(14) + 100u);
    seq_cue_scene(&S, 1, 0);
    CHECK(run_to_ev(E_ON, 0, 1, T16(20)));
    t0 = on_n(0)->t;
    CHECK(run_to_ev(E_ON, 0, 2, T16(20)));    /* (the crossing note) */
    CHECK(S.scene == 1 && S.ppat[0] == 1 && P.pat[0][1].scale == TS_2);   /* (the switch did happen) */
    CHECK(run_to_ev(E_ON, 0, 4, T16(20)));
    for (k = 1; k < 4; k++) {
        uint32_t want = (256u * t0 + k * sx) / 256u;
        if (!near(on_n(k)->t, want, SEQ_NEAR_T))
            printf("  note %u at %u, want %u (the 1x span %u)\n", k, on_n(k)->t, want, sx);
        CHECK(near(on_n(k)->t, want, SEQ_NEAR_T));
    }
    if (!near(on_n(1)->t, T16(16), SEQ_NEAR_T))
        printf("  note 1 at %u, the line at %u\n", on_n(1)->t, T16(16));
    CHECK(near(on_n(1)->t, T16(16), SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* pin: a stall of 2.5 gaps in a maestro roll: one note at its end, the next a gap after it (decision 3) */
static void t_roll_stall(void)
{
    static const uint8_t eight[8] = {48, 52, 55, 59, 60, 64, 67, 71};
    uint32_t L, gap, E, t0;
    cur = "roll-stall";
    reset();
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 20;
    seq_maestro_record(&S, 0, eight, 8);
    seq_key(&S, 0, 48, 1, 90);
    CHECK(run_to_ev(E_ON, 0, 1, 20u * SEQ_FS));
    t0 = now;
    L = seq_step_q8(&S, 0);
    gap = L / 63u * 20u;                       /* (roll 20 of a step) */
    E = gap * 5u / 2u / 256u;                  /* (2.5 gaps: past the first gap's note) */
    now += E;
    seq_advance(&S, E, &sink);
    CHECK(count(E_ON, 0) == 2 && on_n(1)->t == t0 + E);
    CHECK(run_to_ev(E_ON, 0, 3, t0 + E + 4u * SEQ_FS));
    if (!near(on_n(2)->t, t0 + E + gap / 256u, SEQ_NEAR_T))
        printf("  the next at %u, want %u\n", on_n(2)->t, t0 + E + gap / 256u);
    CHECK(near(on_n(2)->t, t0 + E + gap / 256u, SEQ_NEAR_T));
    printf("ok %s\n", cur);
}

/* pin: under a clock in (ticks 1,000 samples apart: 110.3 BPM, a span leaving a remainder over 63), a strum's step roll
 * and a live key's roll are fractions of a span, not sums of a per-note length: a step roll of the span its step froze,
 * note k at k * roll / 63 of it, and a live roll of the span at each note. Read as 256 * now + its countdown after each
 * note fires, against the roll's first note (a roll's notes telescope to the first's plus that fraction). The clock's
 * tempo estimate is moved mid-roll as ext_tempo writes it, and the gaps after it do not move: six_q8 reads the loop's
 * sixteenth under a clock in, not the readout */
static void t_clockin_sroll(void)
{
    static const uint32_t D[4] = {1000, 1000, 1000, 1000};
    static const uint8_t four[4] = {48, 52, 55, 59};
    uint32_t at = 1000u, span0 = 0, q, want;
    int ti = 0, n0 = 0, n1 = 0, c, moved = 0;
    cur = "clockin-sroll";
    reset();
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 20;
    for (int k = 0; k < 4; k++)
        st(0, 4)->note[k] = (uint8_t)(60 + 4 * k);
    st(0, 4)->vel = 100;
    par[1][TP_PLAYER] = PL_STRUM;
    par[1][TP_P1] = 20;
    seq_maestro_record(&S, 1, four, 4);
    S.clock = SEQ_CLK_RECEIVE;
    seq_ext_clock(&S);
    start();
    while (now < 24000u && S.ext)             /* (a beat of ticks: the estimate measured) */
        ext_step(&at, D, &ti);
    CHECK(S.ext && seq_tempo(&S) > 100.0f);
    CHECK(seq_step_q8(&S, 0) % 63u);          /* (110.3 BPM: the span leaves a remainder over 63) */
    seq_key(&S, 1, 48, 1, 90);                /* (the live roll: its first note at once) */
    n0 = (int)count(E_ON, 0);
    n1 = (int)count(E_ON, 1);
    while ((n0 < 4 || n1 < 4) && now < 6u * SEQ_FS) {
        ext_step(&at, D, &ti);
        if ((c = (int)count(E_ON, 0)) > n0) {
            if (!span0)
                span0 = S.player[0].sroll_span;   /* (the span its step froze: the roll's fractions are of it) */
            if (c < 4) {                      /* (the note just fired: the next one is k / 63 of that span on) */
                q = 256u * now + S.player[0].sroll_to_next;
                want = 256u * nth(E_ON, 0, 0)->t + frac_q8(span0, (uint32_t)c * 20u, 63u);
                if (q != want)
                    printf("  step roll, note %d: %u, want %u\n", c - 1, q, want);
                CHECK(q == want);
            }
            n0 = c;
        }
        if ((c = (int)count(E_ON, 1)) > n1) {
            if (c < 4) {                      /* (a live roll reads the span at each note: the loop's sixteenth) */
                q = 256u * now + S.player[1].roll_to_next;
                want = 256u * nth(E_ON, 1, 0)->t + frac_q8(seq_step_q8(&S, 1), (uint32_t)c * 20u, 63u);
                if (q + 512u < want || q > want + 512u)  /* (a live roll reads the loop's sixteenth at each note, so the
                                                         * fractions telescope over spans that differ between notes: at
                                                         * stage 5b's gains (a = 2^-3, b = 2^-5) the loop's b path
                                                         * moves its sixteenth up to e / 2^5 = 4 samples a tick, so the
                                                         * spans differ by up to about a sample across the roll's
                                                         * three notes (measured 291 Q8, and 0.25 sample was the old
                                                         * stiffer loop's). That floor is the loop's own noise and not
                                                         * a fault: widening this further would not make the roll
                                                         * steadier. That the live roll is on the loop and not
                                                         * ext_bpm is pinned by the mid-roll move below -- a wrong
                                                         * source would be two orders of magnitude out, 20/63 of the
                                                         * span difference; the fraction form itself by the step
                                                         * roll's exact check, whose span is frozen) */
                    printf("  live roll, note %d: %u, want %u\n", c - 1, q, want);
                CHECK(q + 512u >= want && q <= want + 512u);
            }
            n1 = c;
        }
        if (n0 >= 1 && n1 >= 1 && !moved) {   /* (the estimate moved mid-roll: the loop's sixteenth counts, so
                                               * the gaps after it are the fractions above, unmoved) */
            S.ext_bpm = 137.6f;
            moved = 1;
        }
    }
    CHECK(span0 && span0 % 63u && n0 == 4 && n1 == 4 && moved && S.ext);
    printf("ok %s\n", cur);
}
/* carry's chord ids (synth.c synth_note_on): a step's notes, each firing, share one id on their note-ons; a live key
 * group shares one; everything else (the players, the strum, step rolls, the random player, fills) is id 0. Only the
 * note-on carries it: the offs keep their plain tags */
static ev_t *on_note(int trk, int note, int k)   /* track trk's k-th note-on of this note */
{
    int i;
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_ON && ev[i].trk == trk && ev[i].a == note && k-- == 0)
            return &ev[i];
    return 0;
}
static int ons_cid0(int trk)          /* every note-on of track trk has id 0 (and there were some) */
{
    int i, n = 0;
    for (i = 0; i < nev; i++)
        if (ev[i].kind == E_ON && ev[i].trk == trk) {
            if (ev[i].cid)
                return 0;
            n++;
        }
    return n > 0;
}
static int offs_plain(void)           /* every off's tag has no id, and every note-on has an off with its masked tag */
{
    int i;
    for (i = 0; i < nev; i++)
        if ((ev[i].kind == E_OFF && ev[i].tag >> TAG_CID_SHIFT) || (ev[i].kind == E_ON && !off_of(&ev[i])))
            return 0;
    return 1;
}
static void t_carry_ids(void)
{
    static const int five[5] = {60, 64, 67, 72, 79};
    int i, n;
    cur = "carry-ids";
    /* two steps of three notes: one id each, different */
    reset();
    for (i = 0; i < 3; i++) {
        st(0, 0)->note[i] = (uint8_t)(60 + 4 * i);
        st(0, 1)->note[i] = (uint8_t)(62 + 3 * i);
    }
    st(0, 0)->vel = st(0, 1)->vel = 100;
    start();
    run(3 * L16);
    CHECK(count(E_ON, 0) == 6);
    CHECK(on_n(0)->cid && on_n(1)->cid == on_n(0)->cid && on_n(2)->cid == on_n(0)->cid);
    CHECK(on_n(3)->cid && on_n(3)->cid != on_n(0)->cid && on_n(4)->cid == on_n(3)->cid &&
          on_n(5)->cid == on_n(3)->cid);
    CHECK(offs_plain());
    /* a one-step pattern looping: each firing its own id (its tag is the same every time) */
    reset();
    tp_len_set(&P.pat[0][0], 1);
    note(0, 0, 60, 100);
    start();
    run(3 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 3 && on_n(0)->tag == on_n(2)->tag);
    CHECK(on_n(0)->cid && on_n(1)->cid && on_n(2)->cid && on_n(0)->cid != on_n(1)->cid &&
          on_n(1)->cid != on_n(2)->cid && on_n(0)->cid != on_n(2)->cid);
    CHECK(offs_plain());
    /* a ratchet of two: each hit a firing */
    reset();
    note(0, 0, 60, 100);
    st(0, 0)->comp = SC_MULTIPLY;
    st(0, 0)->cval = 1;               /* two hits */
    start();
    run(2 * L16);
    CHECK(count(E_ON, 0) == 2 && on_n(0)->cid && on_n(1)->cid && on_n(0)->cid != on_n(1)->cid);
    CHECK(offs_plain());
    /* the arp on a step's chord (t_step_players), and on a key: id 0 */
    reset();
    par[0][TP_PLAYER] = PL_ARP;
    par[0][TP_P1] = 7;                /* 1/16 */
    par[0][TP_P3] = 1;
    st(0, 0)->note[0] = 60;
    st(0, 0)->note[1] = 64;
    st(0, 0)->note[2] = 67;
    st(0, 0)->vel = 100;
    st(0, 0)->len = 16;
    start();
    seq_key(&S, 0, 72, 1, 100);
    run(4 * L16 - L16 / 2);
    CHECK(count(E_ON, 0) == 4 && on_n(3)->a == 72 && ons_cid0(0));
    seq_key(&S, 0, 72, 0, 0);
    stop();
    /* the strum's step roll, and its chord on a key: id 0 */
    reset();
    par[0][TP_PLAYER] = PL_STRUM;
    par[0][TP_P1] = 21;
    st(0, 0)->note[0] = 67;
    st(0, 0)->note[1] = 60;
    st(0, 0)->note[2] = 64;
    st(0, 0)->vel = 100;
    st(0, 0)->len = 8;
    start();
    run(3 * L16);
    CHECK(count(E_ON, 0) == 3 && ons_cid0(0));
    stop();
    nev = 0;
    seq_key(&S, 0, 62, 1, 90);
    run(L16);
    CHECK(count(E_ON, 0) > 0 && ons_cid0(0));
    seq_key(&S, 0, 62, 0, 0);
    /* the hold player's key: id 0 */
    reset();
    par[0][TP_PLAYER] = PL_HOLD;
    seq_key(&S, 0, 60, 1, 100);
    run(100);
    CHECK(count(E_ON, 0) == 1 && ons_cid0(0));
    /* the random player's step notes (t_random_player): id 0 */
    reset();
    par[0][TP_PLAYER] = PL_RAND;
    par[0][TP_P1] = 127;
    par[0][TP_P2] = par[0][TP_P3] = 0;
    par[0][TP_P4] = 0;
    par[0][TP_AP2] = 8;
    tp_len_set(&P.pat[0][0], 8);
    lane_pool_set(P.lane, 0, 0, 1u << 0);
    start();
    run(7 * L16 + 100);
    CHECK(count(E_ON, 0) == 8 && ons_cid0(0));
    stop();
    /* a melodic fill (t_group_fills): id 0 on its notes */
    fill_notes_set(0, five, 5);
    seq_punch_key(&S, PX_MEL + PX_FLOOR, 1, -1);
    start();
    run(8 * L16);
    for (i = n = 0; i < nev; i++)
        if (ev[i].kind == E_ON && ev[i].trk == 0 && (ev[i].tag & 0xFFFF00u) == 0x400u) {   /* (TAG_FILL | note) */
            CHECK(!ev[i].cid);
            n++;
        }
    CHECK(n >= 5);
    printf("ok %s\n", cur);
}

#define MS(n) ((uint32_t)(n) * 441u / 10u)   /* n milliseconds in samples */
static void key_live(int trk, int note, int on, int midi)
{
    if (midi)
        seq_key_midi(&S, trk, note, on, on ? 100 : 0);
    else
        seq_key(&S, trk, note, on, on ? 100 : 0);
    seq_keys_live(&S, 0, &sink);
}
static void t_carry_keys(void)
{
    static const int keys[4] = {60, 64, 67, 72};
    int i;
    cur = "carry-keys";
    /* keys 10 ms and 50 ms apart: one group, one id (a key over MIDI in too); 70 ms after the last: a new one */
    reset();
    key_live(0, 60, 1, 0);
    run(MS(10));
    key_live(0, 64, 1, 0);
    run(MS(50));
    key_live(0, 67, 1, 1);
    run(MS(70));
    key_live(0, 72, 1, 0);
    run(MS(1));
    CHECK(count(E_ON, 0) == 4 && on_note(0, 60, 0)->cid);
    CHECK(on_note(0, 64, 0)->cid == on_note(0, 60, 0)->cid && on_note(0, 67, 0)->cid == on_note(0, 60, 0)->cid);
    CHECK(on_note(0, 72, 0)->cid && on_note(0, 72, 0)->cid != on_note(0, 60, 0)->cid);
    /* the releases: their offs are TAG_KEY | note, no id */
    key_live(0, 60, 0, 0);
    key_live(0, 64, 0, 0);
    key_live(0, 67, 0, 1);
    key_live(0, 72, 0, 0);
    run(MS(1));
    CHECK(count(E_OFF, 0) == 4);
    for (i = 0; i < 4; i++)
        CHECK(nth(E_OFF, 0, i)->tag == (0x100u | (uint32_t)keys[i]));   /* (TAG_KEY | note) */
    CHECK(offs_plain());
    /* a hand-rolled chord: four presses 45 ms apart (the window runs from the previous press) are one id */
    reset();
    key_live(0, 60, 1, 0);
    run(MS(45));
    key_live(0, 64, 1, 0);
    run(MS(45));
    key_live(0, 67, 1, 0);
    run(MS(45));
    key_live(0, 72, 1, 0);
    run(MS(1));
    CHECK(count(E_ON, 0) == 4 && on_note(0, 60, 0)->cid);
    CHECK(on_note(0, 64, 0)->cid == on_note(0, 60, 0)->cid && on_note(0, 67, 0)->cid == on_note(0, 60, 0)->cid);
    CHECK(on_note(0, 72, 0)->cid == on_note(0, 60, 0)->cid);
    key_live(0, 60, 0, 0);
    key_live(0, 64, 0, 0);
    key_live(0, 67, 0, 0);
    key_live(0, 72, 0, 0);
    /* a step firing between two keys of one group: the group keeps its id, the step has its own */
    reset();
    note(0, 1, 48, 100);
    start();
    run(L16 - MS(5));
    key_live(0, 60, 1, 0);
    run(MS(10));                      /* (step 2 fires in here) */
    key_live(0, 64, 1, 0);
    run(MS(1));
    CHECK(on_note(0, 48, 0) && on_note(0, 48, 0) > on_note(0, 60, 0) && on_note(0, 48, 0) < on_note(0, 64, 0));
    CHECK(on_note(0, 60, 0)->cid && on_note(0, 64, 0)->cid == on_note(0, 60, 0)->cid);
    CHECK(on_note(0, 48, 0)->cid && on_note(0, 48, 0)->cid != on_note(0, 60, 0)->cid);
    key_live(0, 60, 0, 0);
    key_live(0, 64, 0, 0);
    stop();
    /* a release doesn't touch the window: 40 ms, a release, 30 ms more -- 70 ms since the press, a new group */
    reset();
    key_live(0, 60, 1, 0);
    run(MS(40));
    key_live(0, 60, 0, 0);
    run(MS(30));
    key_live(0, 64, 1, 0);
    run(MS(1));
    CHECK(on_note(0, 60, 0)->cid && on_note(0, 64, 0)->cid && on_note(0, 64, 0)->cid != on_note(0, 60, 0)->cid);
    /* and one inside it: 10 ms, a release, 10 ms more -- 20 ms, the same group */
    key_live(0, 64, 0, 0);
    run(MS(40));
    nev = 0;
    key_live(0, 60, 1, 0);
    run(MS(10));
    key_live(0, 60, 0, 0);
    run(MS(10));
    key_live(0, 67, 1, 0);
    run(MS(1));
    CHECK(on_note(0, 60, 0)->cid && on_note(0, 67, 0)->cid == on_note(0, 60, 0)->cid);
    printf("ok %s\n", cur);
}

/* the tie carry slides on, where a held drone needs it: a note stretched past the loop's end or a scene
 * switch's bar line is still on when the next chord comes (restart and the switch leave pending offs alone: its off,
 * the first with its tag after it, comes after the new chord and at its own length's end, so no all-off or flush ended
 * it first); a struck one (exactly a step) has ended first */
static void t_carry_held_across(void)
{
    ev_t *a0, *a1, *b0, *c0, *c1, *n0;
    cur = "carry-held-across";
    /* across the loop: a two-step pattern, both steps a step and a quarter (the last past the pattern's end) */
    reset();
    tp_len_set(&P.pat[0][0], 2);
    st(0, 0)->note[0] = 60;
    st(0, 0)->note[1] = 64;
    st(0, 1)->note[0] = 62;
    st(0, 1)->note[1] = 65;
    st(0, 0)->vel = st(0, 1)->vel = 100;
    st(0, 0)->len = st(0, 1)->len = 5;
    start();
    run(3 * L16);
    a0 = on_note(0, 60, 0), b0 = on_note(0, 62, 0), c0 = on_note(0, 60, 1), c1 = on_note(0, 64, 1);
    CHECK(a0 && b0 && c0 && c1 && near(c0->t, 2 * L16, 2));
    CHECK(off_of(a0) > on_note(0, 65, 0));                    /* (within the pattern: step 1 tied into step 2) */
    CHECK(off_of(b0) > c1 && off_of(on_note(0, 65, 0)) > c1 && near(off_of(b0)->t - b0->t, L16 + L16 / 4, 3));
    CHECK(c0->cid && c1->cid == c0->cid && c0->cid != b0->cid && c0->cid != a0->cid);
    stop();
    /* across a scene switch (t_scene): step 16 a step and a quarter, past the bar line the switch lands on */
    reset();
    st(0, 15)->note[0] = 60;
    st(0, 15)->note[1] = 64;
    st(0, 15)->vel = 100;
    st(0, 15)->len = 5;
    pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72;
    pat_stw(&P, &P.pat[0][1], 0)->vel = 100;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    start();
    run(L16);
    seq_cue_scene(&S, 1, 0);
    run(18 * L16);
    a0 = on_note(0, 60, 0), a1 = on_note(0, 64, 0), n0 = on_note(0, 72, 0);
    CHECK(count(E_SCENE, -1) == 1 && a0 && a1 && n0 && near(n0->t, 16 * L16 + 8, 1));
    CHECK(off_of(a0) > n0 && off_of(a1) > n0 && near(off_of(a0)->t - a0->t, L16 + L16 / 4, 3));
    CHECK(n0->cid && n0->cid != a0->cid);
    stop();
    /* a struck chord across the switch: exactly a step, so its off comes before the new step 1 (which may fire early) */
    reset();
    st(0, 15)->note[0] = 60;
    st(0, 15)->note[1] = 64;
    st(0, 15)->vel = 100;
    st(0, 15)->len = 4;
    pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72;
    pat_stw(&P, &P.pat[0][1], 0)->vel = 100;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    start();
    run(L16);
    seq_cue_scene(&S, 1, 0);
    run(18 * L16);
    a0 = on_note(0, 60, 0), a1 = on_note(0, 64, 0), n0 = on_note(0, 72, 0);
    CHECK(count(E_SCENE, -1) == 1 && a0 && a1 && n0);
    CHECK(off_of(a0) && off_of(a1) && off_of(a0) < n0 && off_of(a1) < n0);
    stop();
    /* the hold trick is no tie: step 1 holds its chord over step 2 (the gate is three steps, however short its own length),
     * so its off comes with step 4's chord, which the off precedes (a carry track attacks it) */
    reset();
    st(0, 0)->note[0] = 60;
    st(0, 0)->note[1] = 64;
    st(0, 0)->vel = 100;
    st(0, 0)->len = 1;
    st(0, 0)->comp = SC_HOLD;
    st(0, 0)->cval = 1;
    st(0, 3)->note[0] = 62;
    st(0, 3)->note[1] = 65;
    st(0, 3)->vel = 100;
    start();
    run(4 * L16);
    a0 = on_note(0, 60, 0), a1 = on_note(0, 64, 0), n0 = on_note(0, 62, 0);
    CHECK(a0 && a1 && n0 && near(n0->t, 3 * L16, 2) && n0->cid && n0->cid != a0->cid);
    CHECK(count(E_ON, 0) == 4 && off_of(a0) && off_of(a1) && off_of(a0) < n0 && off_of(a1) < n0);
    CHECK(near(off_of(a0)->t - a0->t, 3 * L16, 3));
    printf("ok %s\n", cur);
}

/* on a carry track the written length decides the tie, swing or not (the chord moves spec, "The tie
 * on a swung track"): a note counts its length from its step's firing, so a groove or a nudge moves its start and not
 * its end. On carry the notes end by the own start of the first step at or past their written end (its off first: its
 * chord strikes), and just after a step before it (SEQ_DUE: the off after that chord's note-ons, which carry); here
 * that step is the next one (t_carry_far: however far). Poly keeps today's timings, pinned */
/* GR_SWING 99: step 2 (late) a step, step 3 a step and a quarter, steps 3 and 4 chords to come */
static void swing_pair(int vmode, int lock_step, int lock_mode, int mod_mode)
{
    reset();
    par[0][TP_VMODE] = (uint8_t)vmode;
    S.groove_type = GR_SWING;
    P.pat[0][0].groove = 99;          /* the upbeats half a sixteenth late */
    st(0, 1)->note[0] = 60;
    st(0, 1)->note[1] = 64;
    st(0, 1)->len = 4;                /* a step, swung: past step 3's start by half a step today */
    st(0, 2)->note[0] = 62;
    st(0, 2)->note[1] = 65;
    st(0, 2)->len = 5;                /* a step and a quarter: ends before step 4, swung, today */
    st(0, 3)->note[0] = 67;
    st(0, 3)->note[1] = 71;
    st(0, 1)->vel = st(0, 2)->vel = st(0, 3)->vel = 100;
    if (lock_step >= 0) {
        int k = lane_alloc(P.lane, 0, 0, TP_VMODE, lock_step);
        CHECK(k >= 0);
        P.lane[k].val[lock_step] = (uint8_t)lock_mode;
    }
    if (mod_mode >= 0)                /* a MOD lane holding the mode from step 1 (scene 1's MOD pattern 1) */
        P.lane[mod_lane(0, 16, TS_1, 0, 0, TP_VMODE, 0)].val[0] = (uint8_t)mod_mode;
    start();
    run(5 * L16);
}
static int off_before(int n0, int n1)   /* note n0's first off comes before note n1's first on (track 1) */
{
    ev_t *a = on_note(0, n0, 0), *b = on_note(0, n1, 0);
    return a && b && off_of(a) && off_of(a) < b;
}
static void t_carry_swing(void)
{
    ev_t *a0, *n0;
    int k;
    cur = "carry-swing";
    /* poly: today's timings exactly. Step 2 fires at 8268 and ends a step later, at 13780, after step 3 (11025): the
     * tie; step 3 ends at 17915, before step 4 (swung, 19293): a strike */
    swing_pair(VM_POLY, -1, 0, -1);
    CHECK(on_note(0, 60, 0)->t == 8268 && off_of(on_note(0, 60, 0))->t == 13780 && on_note(0, 62, 0)->t == 11025);
    CHECK(off_of(on_note(0, 62, 0))->t == 17915 && on_note(0, 67, 0)->t == 19293);
    CHECK(!off_before(60, 62) && off_before(62, 67));
    /* carry: step 2's a step, so it ends by step 3 (its off first, at step 3's time); step 3's is stretched, so it ends
     * just after step 4's chord (SEQ_DUE, 8 samples, after its note-ons) */
    swing_pair(VM_CARRY, -1, 0, -1);
    CHECK(off_before(60, 62) && off_of(on_note(0, 60, 0))->t == 11025 && off_of(on_note(0, 64, 0))->t == 11025);
    CHECK(!off_before(62, 67) && off_of(on_note(0, 62, 0))->t == 19293 + 8 && off_of(on_note(0, 65, 0))->t == 19293 + 8);
    CHECK(on_note(0, 60, 0)->t == 8268 && on_note(0, 62, 0)->t == 11025 && on_note(0, 67, 0)->t == 19293);
    /* a lock of carry on step 2 of a poly track: the rule on step 2 only (step 3, poly again, keeps today's end) */
    swing_pair(VM_POLY, 1, VM_CARRY, -1);
    CHECK(off_before(60, 62) && off_of(on_note(0, 62, 0))->t == 17915);
    /* a lock of poly on step 2 of a carry track: today's end there, the rule on step 3 */
    swing_pair(VM_CARRY, 1, VM_POLY, -1);
    CHECK(off_of(on_note(0, 60, 0))->t == 13780 && !off_before(60, 62) && !off_before(62, 67));
    /* a MOD lane holding the mode: carry on a poly track applies the rule, poly on a carry track keeps today's ends */
    swing_pair(VM_POLY, -1, 0, VM_CARRY);
    CHECK(off_before(60, 62) && off_of(on_note(0, 60, 0))->t == 11025 && !off_before(62, 67) &&
          off_of(on_note(0, 62, 0))->t == 19293 + 8);
    swing_pair(VM_CARRY, -1, 0, VM_POLY);
    CHECK(off_of(on_note(0, 60, 0))->t == 13780 && off_of(on_note(0, 62, 0))->t == 17915);
    /* a MIDI track set to carry plays as poly: today's ends */
    reset();
    par[0][TP_ENGINE] = EG_MIDI;
    par[0][TP_VMODE] = VM_CARRY;
    S.groove_type = GR_SWING;
    P.pat[0][0].groove = 99;
    st(0, 1)->note[0] = 60;
    st(0, 1)->len = 4;
    st(0, 2)->note[0] = 62;
    st(0, 2)->len = 5;
    st(0, 3)->note[0] = 67;
    st(0, 1)->vel = st(0, 2)->vel = st(0, 3)->vel = 100;
    start();
    run(5 * L16);
    CHECK(off_of(on_note(0, 60, 0))->t == 13780 && off_of(on_note(0, 62, 0))->t == 17915 &&
          on_note(0, 67, 0)->t == 19293);
    /* a hold's pending tie never reaches a later firing: a carry hold over three steps cut by a length change (resync:
     * the cover ends) or by a stop and CONTINUE, then a poly-locked step a step long, the step after it half a step early
     * -- its end is today's, a step after its start, past the next step */
    for (k = 0; k < 2; k++) {
        int j;
        reset();
        par[0][TP_VMODE] = VM_CARRY;
        note(0, 0, 60, 100);
        st(0, 0)->comp = SC_HOLD;
        st(0, 0)->cval = 2;           /* covers three steps */
        for (j = 1; j < 16; j++) {    /* every later step a step, poly-locked, the odd ones half a step early */
            note(0, j, 62 + j, 100);
            st(0, j)->len = 4;
            st(0, j)->nudge = (int8_t)(j & 1 ? -12 : 0);
        }
        j = lane_alloc(P.lane, 0, 0, TP_VMODE, 0);
        CHECK(j >= 0);
        for (int q = 1; q < 16; q++)
            P.lane[j].val[q] = VM_POLY;
        start();
        run(L16 + L16 / 2);
        nev = 0;
        if (!k) {
            tp_len_set(&P.pat[0][0], 8);   /* the length changes: resync puts step 3 next, the hold's cover gone */
        } else {
            stop();
            seq_continue(&S);
            seq_advance(&S, 0, &sink);
        }
        run(2 * L16);
        for (j = 0, a0 = 0; (n0 = nth(E_ON, 0, j)) != 0 && !a0; j++)   /* the first even step's (on time) */
            if (n0->a != 60 && !((n0->a - 62) & 1))
                a0 = n0;
        n0 = a0 ? nth(E_ON, 0, j) : 0;          /* the step after it, half a step early */
        CHECK(a0 && n0 && off_of(a0) && off_of(a0) > n0 && near(off_of(a0)->t - a0->t, L16, 1));
    }
    /* a nudge, no groove: step 1 a step, step 2 half a step early; step 3 a step and a quarter, step 4 half a step late */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = (uint8_t)(k ? VM_CARRY : VM_POLY);
        note(0, 0, 60, 100);
        st(0, 0)->len = 4;
        note(0, 1, 62, 100);
        st(0, 1)->nudge = -12;
        note(0, 2, 64, 100);
        st(0, 2)->len = 5;
        note(0, 3, 65, 100);
        st(0, 3)->nudge = 12;
        start();
        run(5 * L16);
        CHECK(on_note(0, 62, 0)->t == L16 / 2 && on_note(0, 65, 0)->t == 19293);
        if (!k)
            CHECK(off_of(on_note(0, 60, 0))->t == L16 && !off_before(60, 62) && off_before(64, 65));
        else
            CHECK(off_before(60, 62) && !off_before(64, 65) && off_of(on_note(0, 64, 0))->t == on_note(0, 65, 0)->t + 8);
    }
    /* the loop: step 4 of a four-step pattern a step and a quarter, step 1 half a step late: on carry it ties into the
     * next pass's step 1 at its nudged time; poly ends it first */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = (uint8_t)(k ? VM_CARRY : VM_POLY);
        tp_len_set(&P.pat[0][0], 4);
        note(0, 0, 60, 100);
        st(0, 0)->nudge = 12;
        note(0, 3, 64, 100);
        st(0, 3)->len = 5;
        start();
        run(6 * L16);
        a0 = on_note(0, 64, 0), n0 = on_note(0, 60, 1);
        CHECK(a0 && n0 && n0->t == 4 * L16 + L16 / 2 + 2);
        CHECK(k ? off_of(a0) > n0 && off_of(a0)->t == n0->t + 8 : off_of(a0) < n0);
    }
    /* the hold trick, swung: step 2 (late) holds over steps 3 and 4, so its gate (three steps from its late start) runs
     * past step 5, on the beat. Poly ties today; carry ends it by step 5, which strikes */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = (uint8_t)(k ? VM_CARRY : VM_POLY);
        S.groove_type = GR_SWING;
        P.pat[0][0].groove = 99;
        note(0, 1, 60, 100);
        st(0, 1)->comp = SC_HOLD;
        st(0, 1)->cval = 1;           /* covers two steps */
        note(0, 4, 62, 100);
        start();
        run(6 * L16);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 62, 0);
        CHECK(a0 && n0 && a0->t == 8268 && n0->t == 22050 && count(E_ON, 0) == 2);
        CHECK(k ? off_of(a0) < n0 && off_of(a0)->t == n0->t : off_of(a0) > n0 && off_of(a0)->t == 24805);
    }
    /* the hold with its own length longer than the hold (two and a quarter steps over a hold of two): a tie, carried past
     * step 3 when that step comes late (nudged) */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = (uint8_t)(k ? VM_CARRY : VM_POLY);
        note(0, 0, 60, 100);
        st(0, 0)->comp = SC_HOLD;
        st(0, 0)->cval = 0;           /* covers one step */
        st(0, 0)->len = 9;
        note(0, 2, 62, 100);
        st(0, 2)->nudge = 12;
        start();
        run(4 * L16);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 62, 0);
        CHECK(a0 && n0 && n0->t == 2 * L16 + L16 / 2 + 1);
        CHECK(k ? off_of(a0) > n0 && off_of(a0)->t == n0->t + 8 : off_of(a0) < n0);
    }
    /* a ratchet's hits stay in their step: two hits, step 2 a quarter step early -- the second hit (a step's half) ends
     * by step 2 on carry, poly's runs past it; CHOP's quarter step is never stretched */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = (uint8_t)(k ? VM_CARRY : VM_POLY);
        note(0, 0, 60, 100);
        st(0, 0)->comp = SC_MULTIPLY;
        st(0, 0)->cval = 1;           /* two hits */
        note(0, 1, 62, 100);
        st(0, 1)->nudge = -6;
        start();
        run(3 * L16);
        a0 = on_note(0, 60, 1), n0 = on_note(0, 62, 0);
        CHECK(a0 && n0 && count(E_ON, 0) == 3 && n0->t == 4134);
        CHECK(k ? off_of(a0) < n0 && off_of(a0)->t == n0->t : off_of(a0) > n0);
        CHECK(off_of(on_note(0, 60, 0)) < a0);
    }
    reset();
    par[0][TP_VMODE] = VM_CARRY;
    note(0, 0, 60, 100);
    note(0, 1, 62, 100);
    seq_punch_key(&S, PX_MEL + PX_CHOP, 1, -1);
    start();
    run(2 * L16);
    CHECK(near(off_of(on_note(0, 60, 0))->t, L16 / 4, 2) && off_before(60, 62));
    /* RING on a carry track (two steps): a tie, swung or not */
    reset();
    par[0][TP_VMODE] = VM_CARRY;
    S.groove_type = GR_SWING;
    P.pat[0][0].groove = 99;
    note(0, 1, 60, 100);
    note(0, 2, 62, 100);
    seq_punch_key(&S, PX_MEL + PX_RING, 1, -1);
    start();
    run(4 * L16);
    CHECK(!off_before(60, 62) && off_of(on_note(0, 60, 0))->t == 8268 + 2 * L16 + 1);
    /* the gate before a rest: a swung upbeat a step long, then an empty step -- poly lasts its step from its late start
     * (13780), carry ends at the rest's on-beat time (11025), half a step sooner (the rest is the first step at or past
     * the written end) */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = (uint8_t)(k ? VM_CARRY : VM_POLY);
        S.groove_type = GR_SWING;
        P.pat[0][0].groove = 99;
        note(0, 1, 60, 100);
        st(0, 1)->len = 4;
        start();
        run(4 * L16);
        a0 = on_note(0, 60, 0);
        CHECK(a0 && a0->t == 8268 && count(E_ON, 0) == 1 && off_of(a0) && off_of(a0)->t == (k ? 11025u : 13780u));
    }
    /* the switch (slackwater's bar 16, the composer's case): a step a bar on track 2, a bar long, the song's next slot on
     * the next line -- its step 1 strikes. And with the new pattern's step 1 nudged early (the sequencer schedules a
     * step on the line from the pattern the line gives, line_plan): poly ties into it today, carry ends first */
    for (k = 0; k < 3; k++) {
        reset();
        par[1][TP_VMODE] = (uint8_t)(k ? VM_CARRY : VM_POLY);
        P.pat[1][0].scale = TS_16;
        P.pat[1][1].scale = TS_16;
        pat_stw(&P, &P.pat[1][0], 1)->note[0] = 60;
        pat_stw(&P, &P.pat[1][0], 1)->vel = 100;
        pat_stw(&P, &P.pat[1][0], 1)->len = 4;
        pat_stw(&P, &P.pat[1][1], 0)->note[0] = 72;
        pat_stw(&P, &P.pat[1][1], 0)->vel = 100;
        pat_stw(&P, &P.pat[1][1], 0)->nudge = (int8_t)(k == 2 ? 0 : -12);
        P.scene[1].used = 1;
        P.scene[1].pat[1] = 1;
        P.song.len = 2;
        P.song.loop = 1;
        P.song.slot[0].scene = 0;
        P.song.slot[0].rep = 2;
        P.song.slot[1].scene = 1;
        P.song.slot[1].rep = 1;
        S.song_on = 1;
        start();
        run(33 * L16);
        a0 = on_note(1, 60, 0), n0 = on_note(1, 72, 0);
        CHECK(a0 && n0 && near(a0->t, 16 * L16, 24) && near(n0->t, k == 2 ? 32 * L16 : 24 * L16, 24));
        CHECK(off_of(a0) && (k ? off_of(a0) < n0 : off_of(a0) > n0));
    }
    printf("ok %s\n", cur);
}

/* carry's tie past empty steps (final review 2, Important 1): the written length decides against the step at the
 * written end, whatever lies between -- the reviewer's probe (chords on steps 1 and 5), the wrap, a jump, a bar line's
 * pattern switch, a tempo change, a flam's own hit; poly keeps today's ends; another firing in between drops the tie */
static void far_scaled(int vm, int sc, int len, int nudge)   /* at scale sc: step 1 a chord len quarters long, step 5
                                                                 * nudged */
{
    reset();
    par[0][TP_VMODE] = (uint8_t)vm;
    P.pat[0][0].scale = (uint8_t)sc;
    note(0, 0, 60, 100);
    st(0, 0)->len = (uint8_t)len;
    note(0, 4, 64, 100);
    st(0, 4)->nudge = (int8_t)nudge;
    start();
    run((sc == TS_HALF ? 4u : sc == TS_2 ? 14u : 7u) * L16);   /* (seven steps) */
}
static void far_pair(int vm, int len, int nudge) { far_scaled(vm, TS_1, len, nudge); }
static void t_carry_far(void)
{
    ev_t *a0, *n0;
    int k;
    cur = "carry-far";
    /* exactly 4, step 5 early: poly ties (today), carry strikes at step 5's time */
    far_pair(VM_POLY, 16, -12);
    CHECK(!off_before(60, 64) && near(on_note(0, 64, 0)->t, 4 * L16 - L16 / 2, 3));
    far_pair(VM_CARRY, 16, -12);
    CHECK(off_before(60, 64) && off_of(on_note(0, 60, 0))->t == on_note(0, 64, 0)->t);
    /* 4 1/4, step 5 late: poly strikes, carry ties (SEQ_DUE after step 5's note-ons) */
    far_pair(VM_POLY, 17, 12);
    CHECK(off_before(60, 64));
    far_pair(VM_CARRY, 17, 12);
    CHECK(!off_before(60, 64) && off_of(on_note(0, 60, 0))->t == on_note(0, 64, 0)->t + 8);
    /* a length far from the boundary keeps its own end (3 1/2 with step 5 late; 5 with step 5 early) */
    far_pair(VM_CARRY, 14, 12);
    CHECK(off_before(60, 64) && near(off_of(on_note(0, 60, 0))->t, 14 * L16 / 4, 2));
    far_pair(VM_CARRY, 20, -12);
    CHECK(!off_before(60, 64) && near(off_of(on_note(0, 60, 0))->t, 5 * L16, 2));
    /* 3 3/4, step 5 early by more than the quarter: the written end is before step 5, so it strikes there */
    far_pair(VM_CARRY, 15, -12);
    CHECK(off_before(60, 64) && off_of(on_note(0, 60, 0))->t == on_note(0, 64, 0)->t);
    /* the wrap: a four-step loop, step 3 two steps (or 2 1/4) long into the next pass's step 1, nudged early (late) */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = VM_CARRY;
        tp_len_set(&P.pat[0][0], 4);
        note(0, 0, 60, 100);
        st(0, 0)->nudge = (int8_t)(k ? 12 : -12);
        note(0, 2, 64, 100);
        st(0, 2)->len = (uint8_t)(k ? 9 : 8);
        start();
        run(6 * L16);
        a0 = on_note(0, 64, 0), n0 = on_note(0, 60, 1);
        CHECK(a0 && n0 && off_of(a0));
        CHECK(k ? off_of(a0) > n0 && off_of(a0)->t == n0->t + 8 : off_of(a0) < n0 && off_of(a0)->t == n0->t);
    }
    /* a jump on the empty step 2 to step 13: step 1's two steps (2 1/4) end against step 13, nudged early (late) */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = VM_CARRY;
        note(0, 0, 60, 100);
        st(0, 0)->len = (uint8_t)(k ? 9 : 8);
        st(0, 1)->comp = SC_JUMP;
        st(0, 1)->cval = 3;
        note(0, 12, 72, 100);
        st(0, 12)->nudge = (int8_t)(k ? 12 : -12);
        start();
        run(4 * L16);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 72, 0);
        CHECK(a0 && n0 && near(n0->t, k ? 2 * L16 + L16 / 2 : 2 * L16 - L16 / 2, 3) && off_of(a0));
        CHECK(k ? off_of(a0) > n0 && off_of(a0)->t == n0->t + 8 : off_of(a0) < n0 && off_of(a0)->t == n0->t);
    }
    /* a tempo change under the tie: 4 1/4 steps at 120, the tempo halved after step 1 -- the note's own end (in samples)
     * comes long before step 5; carry ties into it. Exactly 4 with the tempo doubled: poly's runs past step 5, carry
     * strikes */
    for (k = 0; k < 4; k++) {
        reset();
        par[0][TP_VMODE] = (uint8_t)(k & 1 ? VM_CARRY : VM_POLY);
        note(0, 0, 60, 100);
        st(0, 0)->len = (uint8_t)(k < 2 ? 17 : 16);
        note(0, 4, 64, 100);
        start();
        run(100);
        seq_set_tempo(&S, k < 2 ? 60.0f : 240.0f);
        run(12 * L16);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 64, 0);
        CHECK(a0 && n0 && off_of(a0));
        if (k == 0)
            CHECK(off_of(a0) < n0);
        else if (k == 1)
            CHECK(off_of(a0) > n0 && off_of(a0)->t == n0->t + 8);
        else if (k == 2)
            CHECK(off_of(a0) > n0);
        else
            CHECK(off_of(a0) < n0 && off_of(a0)->t == n0->t);
    }
    /* a flam's own hit, 4 1/4 steps long, step 5 late: it ties */
    reset();
    par[0][TP_VMODE] = VM_CARRY;
    note(0, 0, 60, 100);
    st(0, 0)->len = 17;
    st(0, 0)->comp = SC_FLAM;
    st(0, 0)->cval = 3;
    note(0, 4, 64, 100);
    st(0, 4)->nudge = 12;
    start();
    run(7 * L16);
    a0 = on_note(0, 60, 1), n0 = on_note(0, 64, 0);
    CHECK(a0 && n0 && off_of(a0) && off_of(a0) > n0 && off_of(a0)->t == n0->t + 8);
    CHECK(off_of(on_note(0, 60, 0)) < a0);
    /* a flam's own hit against the step after it, both ways (it counts its length from its step and applies at once):
     * exactly a step, step 2 half a step early -- carry strikes there, poly's own end runs past it; a step and a
     * quarter, step 2 half a step late -- carry ties into it, poly's ends first */
    for (k = 0; k < 4; k++) {
        int carry = k & 1, late = k >> 1;
        reset();
        par[0][TP_VMODE] = (uint8_t)(carry ? VM_CARRY : VM_POLY);
        note(0, 0, 60, 100);
        st(0, 0)->len = (uint8_t)(late ? 5 : 4);
        st(0, 0)->comp = SC_FLAM;
        st(0, 0)->cval = 3;           /* the own hit 4/32 of a step after the grace */
        note(0, 1, 64, 100);
        st(0, 1)->nudge = (int8_t)(late ? 12 : -12);
        start();
        run(3 * L16);
        a0 = on_note(0, 60, 1), n0 = on_note(0, 64, 0);
        CHECK(a0 && n0 && off_of(a0) && near(n0->t, late ? L16 + L16 / 2 : L16 / 2, 3));
        if (!carry)
            CHECK(near(off_of(a0)->t - a0->t, (late ? 5u : 4u) * L16 / 4u, 3) &&
                  (late ? off_of(a0) < n0 : off_of(a0) > n0));
        else
            CHECK(late ? off_of(a0) > n0 && off_of(a0)->t == n0->t + 8 : off_of(a0) < n0 && off_of(a0)->t == n0->t);
    }
    /* a ratchet hit's tie when its step's own firing was silent (the random velocity trick rolled 0 there and 16 on
     * the hit): the hit's tags are its step's, so carry still ends it by step 3, nudged a quarter step early; poly's
     * runs past */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = (uint8_t)(k ? VM_CARRY : VM_POLY);
        note(0, 1, 60, 100);
        st(0, 1)->comp = SC_MULTIPLY;
        st(0, 1)->cval = 1;           /* two hits */
        st(0, 1)->comp2 = SC_VELOCITY;
        st(0, 1)->cval2 = SC_RANDOM_VAL;
        note(0, 2, 62, 100);
        st(0, 2)->nudge = -6;
        start();
        run(L16 / 2);
        S.t[0].rng = 48;              /* the next two rolls, % 9: 8 (velocity 0: the step's own), 2 (16: the hit) */
        run(3 * L16);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 62, 0);
        CHECK(a0 && n0 && off_of(a0) && count(E_ON, 0) == 2 && a0->b == 16 && near(a0->t, L16 + L16 / 2, 3));
        CHECK(k ? off_of(a0) < n0 && off_of(a0)->t == n0->t : off_of(a0) > n0);
    }
    /* another firing between (step 3): step 1's tie is dropped, its own end stands past step 5's early chord */
    reset();
    par[0][TP_VMODE] = VM_CARRY;
    note(0, 0, 60, 100);
    st(0, 0)->len = 16;
    note(0, 2, 62, 100);
    note(0, 4, 64, 100);
    st(0, 4)->nudge = -12;
    start();
    run(7 * L16);
    CHECK(!off_before(60, 64) && near(off_of(on_note(0, 60, 0))->t, 4 * L16, 2));
    /* a bar line's switch between: step 15 of pattern 1, three steps (3 1/4) long, ends against step 2 of pattern 2
     * (its step 1 empty), nudged early (late) */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = VM_CARRY;
        pat_stw(&P, &P.pat[0][0], 14)->note[0] = 60;
        pat_stw(&P, &P.pat[0][0], 14)->vel = 100;
        pat_stw(&P, &P.pat[0][0], 14)->len = (uint8_t)(k ? 13 : 12);
        pat_stw(&P, &P.pat[0][1], 1)->note[0] = 72;
        pat_stw(&P, &P.pat[0][1], 1)->vel = 100;
        pat_stw(&P, &P.pat[0][1], 1)->nudge = (int8_t)(k ? 12 : -12);
        P.scene[1].used = 1;
        P.scene[1].pat[0] = 1;
        P.song.len = 2;
        P.song.loop = 1;
        P.song.slot[0].scene = 0;
        P.song.slot[0].rep = 1;
        P.song.slot[1].scene = 1;
        P.song.slot[1].rep = 1;
        S.song_on = 1;
        start();
        run(20 * L16);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 72, 0);
        CHECK(a0 && n0 && near(a0->t, 14 * L16, 24) && near(n0->t, k ? 17 * L16 + L16 / 2 : 17 * L16 - L16 / 2, 24));
        CHECK(off_of(a0) &&
              (k ? off_of(a0) > n0 && off_of(a0)->t == n0->t + 8 : off_of(a0) < n0 && off_of(a0)->t == n0->t));
    }
    printf("ok %s\n", cur);
}

/* the pending tie where carry-far leaves off: a track at 2x and 1/2x speed, a resync and a
 * scene now under the pending tie, a length that isn't whole steps striking at the first step past its end however far
 * on (1), RING into s+2 over an empty s+1 (4), and the firing between keeping its own end (5). Poly keeps its own ends in
 * each, pinned beside carry */
static void t_carry_pending(void)
{
    static const uint8_t SC[2] = {TS_HALF, TS_2};
    ev_t *a0, *n0;
    int k, i;
    cur = "carry-pending";
    /* 2x and 1/2x: the written length in the track's own steps. Exactly 4, step 5 early: poly runs its four steps past
     * it, carry strikes; 4 1/4, step 5 late: poly ends at its own 4 1/4, carry ties */
    for (i = 0; i < 2; i++) {
        uint32_t ls = SC[i] == TS_HALF ? L16 / 2u : 2u * L16;   /* a step at that speed */
        far_scaled(VM_POLY, SC[i], 16, -12);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 64, 0);
        CHECK(a0 && n0 && off_of(a0) && off_of(a0) > n0 && near(off_of(a0)->t, 4u * ls, 8) && n0->t < 4u * ls);
        far_scaled(VM_CARRY, SC[i], 16, -12);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 64, 0);
        CHECK(a0 && n0 && off_of(a0) && off_of(a0) < n0 && off_of(a0)->t == n0->t);
        far_scaled(VM_POLY, SC[i], 17, 12);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 64, 0);
        CHECK(a0 && n0 && off_of(a0) && near(off_of(a0)->t, 17u * ls / 4u, 8) && n0->t >= off_of(a0)->t);
        far_scaled(VM_CARRY, SC[i], 17, 12);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 64, 0);
        CHECK(a0 && n0 && off_of(a0) && off_of(a0) > n0 && off_of(a0)->t == n0->t + 8);
    }
    /* a resync under the pending tie: step 1 four (4 1/4) steps long, the scale halved after step 2 -- the grid puts
     * step 2 again at tick 48 and step 3 at tick 96, nudged a whole sixteenth early (late), against the written end at
     * tick 96 (102): carry strikes (ties); poly keeps its own end, past it (before it) */
    for (k = 0; k < 4; k++) {
        int carry = k & 1, late = k >> 1;
        reset();
        par[0][TP_VMODE] = (uint8_t)(carry ? VM_CARRY : VM_POLY);
        note(0, 0, 60, 100);
        st(0, 0)->len = (uint8_t)(late ? 17 : 16);
        note(0, 2, 64, 100);
        st(0, 2)->nudge = (int8_t)(late ? 12 : -12);
        start();
        run(L16 + 100);
        P.pat[0][0].scale = TS_2;
        run(8 * L16);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 64, 0);
        CHECK(a0 && n0 && off_of(a0) && count(E_ON, 0) == 2 && near(n0->t, late ? 5 * L16 : 3 * L16, 3));
        if (!carry)
            CHECK(near(off_of(a0)->t, (late ? 17u : 16u) * L16 / 4u, 3) && (late ? off_of(a0) < n0 : off_of(a0) > n0));
        else
            CHECK(late ? off_of(a0) > n0 && off_of(a0)->t == n0->t + 8 : off_of(a0) < n0 && off_of(a0)->t == n0->t);
    }
    /* a scene now under the pending tie: step 1 four (4 1/4) steps long, scene 2 asked for after step 3 -- its pattern
     * from the next sixteenth (step 4's tick), its step 2 (on step 5's tick) nudged early (late): carry strikes (ties);
     * poly keeps its own end */
    for (k = 0; k < 4; k++) {
        int carry = k & 1, late = k >> 1;
        reset();
        par[0][TP_VMODE] = (uint8_t)(carry ? VM_CARRY : VM_POLY);
        note(0, 0, 60, 100);
        st(0, 0)->len = (uint8_t)(late ? 17 : 16);
        pat_stw(&P, &P.pat[0][1], 1)->note[0] = 72;
        pat_stw(&P, &P.pat[0][1], 1)->vel = 100;
        pat_stw(&P, &P.pat[0][1], 1)->nudge = (int8_t)(late ? 12 : -12);
        P.scene[1].used = 1;
        P.scene[1].pat[0] = 1;
        start();
        run(2 * L16 + L16 / 2);
        seq_set_scene(&S, 1);
        run(5 * L16);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 72, 0);
        CHECK(a0 && n0 && off_of(a0) && S.ppat[0] == 1 && near(n0->t, late ? 4 * L16 + L16 / 2 : 4 * L16 - L16 / 2, 3));
        if (!carry)
            CHECK(near(off_of(a0)->t, (late ? 17u : 16u) * L16 / 4u, 3) && (late ? off_of(a0) < n0 : off_of(a0) > n0));
        else
            CHECK(late ? off_of(a0) > n0 && off_of(a0)->t == n0->t + 8 : off_of(a0) < n0 && off_of(a0)->t == n0->t);
    }
    /* (1) 4 1/4 steps, step 1 half a step late, step 5 empty and step 6 half a step early: step 6 is the first at or
     * past the written end, so carry strikes there; poly's own end runs past it */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = (uint8_t)(k ? VM_CARRY : VM_POLY);
        note(0, 0, 60, 100);
        st(0, 0)->len = 17;
        st(0, 0)->nudge = 12;
        note(0, 5, 64, 100);
        st(0, 5)->nudge = -12;
        start();
        run(8 * L16);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 64, 0);
        CHECK(a0 && n0 && off_of(a0) && near(a0->t, L16 / 2, 3) && near(n0->t, 5 * L16 - L16 / 2, 3));
        CHECK(k ? off_of(a0) < n0 && off_of(a0)->t == n0->t
                : off_of(a0) > n0 && near(off_of(a0)->t - a0->t, 17 * L16 / 4, 3));
    }
    /* (4) RING (exactly two steps) over an empty step 2 into step 3, half a step early: carry strikes at step 3, poly
     * rings on past it */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = (uint8_t)(k ? VM_CARRY : VM_POLY);
        note(0, 0, 60, 100);
        note(0, 2, 62, 100);
        st(0, 2)->nudge = -12;
        seq_punch_key(&S, PX_MEL + PX_RING, 1, -1);
        start();
        run(4 * L16);
        a0 = on_note(0, 60, 0), n0 = on_note(0, 62, 0);
        CHECK(a0 && n0 && off_of(a0) && near(n0->t, 2 * L16 - L16 / 2, 3));
        CHECK(k ? off_of(a0) < n0 && off_of(a0)->t == n0->t : off_of(a0) > n0 && near(off_of(a0)->t, 2 * L16, 3));
    }
    /* (5) a firing between (step 3) drops step 1's tie: step 1 keeps its own four steps, past step 5's early chord, and
     * step 3's notes their own (the default half step) -- the same ends as poly's */
    for (k = 0; k < 2; k++) {
        reset();
        par[0][TP_VMODE] = (uint8_t)(k ? VM_CARRY : VM_POLY);
        note(0, 0, 60, 100);
        st(0, 0)->len = 16;
        note(0, 2, 62, 100);
        note(0, 4, 64, 100);
        st(0, 4)->nudge = -12;
        start();
        run(7 * L16);
        a0 = on_note(0, 62, 0), n0 = on_note(0, 64, 0);
        CHECK(a0 && n0 && off_of(a0) && !off_before(60, 64) && near(off_of(on_note(0, 60, 0))->t, 4 * L16, 2));
        CHECK(near(off_of(a0)->t, 2 * L16 + L16 / 2, 2) && off_of(a0) < n0);
    }
    printf("ok %s\n", cur);
}

/* ------------------------------------------------- the time signature, ahead (ours: the look-ahead and the tick
 * agree, spec "The look-ahead and the tick agree"; each case red where the plan names its fault) */
static ev_t *step_near(int trk, int step, uint32_t t)   /* track trk's step (0-based) fired near sample t */
{
    for (int i = 0; i < nev; i++)
        if (ev[i].kind == E_STEP && ev[i].trk == trk && ev[i].a == step && near(ev[i].t, t, SEQ_NEAR_T))
            return &ev[i];
    return 0;
}
static int steps_in(int trk, int step, uint32_t a, uint32_t b)   /* track trk's step fired in samples [a, b) */
{
    int n = 0;
    for (int i = 0; i < nev; i++)
        n += ev[i].kind == E_STEP && ev[i].trk == trk && ev[i].a == step && ev[i].t >= a && ev[i].t < b;
    return n;
}
static int on_in(int trk, int note, uint32_t a, uint32_t b)   /* track trk's note-ons of note in samples [a, b) */
{
    int n = 0;
    for (int i = 0; i < nev; i++)
        n += ev[i].kind == E_ON && ev[i].trk == trk && ev[i].a == note && ev[i].t >= a && ev[i].t < b;
    return n;
}
static int clicks_ok(uint32_t from, int n, int every, int bar)   /* n clicks from sixteenth `from`, `every` apart,
                                                                  * the bar's first accented */
{
    int k = 0;
    for (int i = 0; i < nev && k < n; i++) {
        if (ev[i].kind != E_METRO || ev[i].t + L16 / 2 < T16(from))
            continue;
        if (!near(ev[i].t, T16(from + (uint32_t)(k * every)), SEQ_NEAR_T) || ev[i].a != ((k * every) % bar == 0))
            return 0;
        k++;
    }
    return k == n;
}
static uint32_t acc_at(int k)          /* the kth accented click's time (~0u none) */
{
    for (int i = 0; i < nev; i++)
        if (ev[i].kind == E_METRO && ev[i].a == 1 && k-- == 0)
            return ev[i].t;
    return ~0u;
}
static void two_t2(void)               /* track 2: pattern 1 note 60 on step 1, pattern 2 note 72 on its step 1 */
{
    note(1, 0, 60, 100);
    pat_stw(&P, &P.pat[1][1], 0)->note[0] = 72, pat_stw(&P, &P.pat[1][1], 0)->vel = 100;
}
/* (a) the drop: a prediction made for a line the change takes away is dropped; the cued pattern at the next real one */
static void ma_drop(void)
{
    reset();
    tp_len_set(&P.pat[0][0], 32);                    /* (16 a bar line, not track 1's span end) */
    two_t2();
    start();
    run_to(T16(5) + 100);
    seq_cue_pattern(&S, 1, 1);
    run_to(T16(15) + 100);                           /* (track 2's step 16 fired: the line at 16 predicted) */
    P.song.meter = MET_34;                           /* (no fit: 32 and 16 are not whole bars of 12) */
    run_to(T16(25) + 100);
    CHECK(on_in(1, 60, T16(16) - 20, T16(16) + 20) == 1 && on_in(1, 72, 0, T16(24) - 20) == 0);
    CHECK(on_in(1, 72, T16(24) - SEQ_NEAR_T, T16(24) + SEQ_NEAR_T) == 1 && S.ppat[1] == 1);
}
/* (b) a step 1 nudged early onto a 3/4 line plays before it, by its nudge */
static void ma_early(void)
{
    reset();
    P.song.meter = MET_34;
    two_t2();
    pat_stw(&P, &P.pat[1][1], 0)->nudge = -6;
    start();
    run_to(T16(5) + 100);
    seq_cue_pattern(&S, 1, 1);
    run_to(T16(13) + 100);
    CHECK(on_in(1, 72, 0, T16(13)) == 1 && near(nth(E_ON, 1, 1)->t, T16(12) - 6u * L16 / PPS, SEQ_NEAR_T));
}
/* (c) in_bar is step_tick's place in the latched meter's bar: through a start, a count-in, a looped jump, two
 * changes */
static int bar_ok(void)
{
    const uint32_t b = METER_SIX[meter_of(S.meter)];
    return S.in_bar % b == S.step_tick % b;
}
static void ma_invariant(void)
{
    reset();
    P.song.meter = MET_34;
    S.rec = 1;
    S.count_in = 1;
    start();
    for (uint32_t n = 0; n < 40; n++) {
        run_to(T16(n) + 100);
        CHECK(bar_ok());
        if (n == 17)
            P.song.meter = MET_54;
        if (n == 29)
            P.song.meter = MET_78;
    }
    stop();
    S.rec = 0;
    S.count_in = 0;
    reset();
    P.song.meter = MET_44;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    P.song.len = 3;
    for (int k = 0; k < 3; k++)
        P.song.slot[k].scene = k & 1, P.song.slot[k].rep = k == 0 ? 2 : 1;
    seq_loop_change(&S, 1, 1);
    for (uint32_t n = 0; n < 120; n++) {             /* (the jumps at 48, then 3 bars of 6/4) */
        run_to(T16(n) + 100);
        CHECK(bar_ok());
        if (n == 9)
            P.song.meter = MET_34;
        if (n == 50)
            P.song.meter = MET_64;
    }
}
/* (d) a looped change re-metered: the jump counted in lines, not a length multiplied */
static void loop3(int meter)            /* upstream's looped song (S1 x2, S2, S1), its loop 3 bars from S1's second */
{
    reset();
    P.song.meter = (uint8_t)meter;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    P.song.len = 3;
    for (int k = 0; k < 3; k++)
        P.song.slot[k].scene = k & 1, P.song.slot[k].rep = k == 0 ? 2 : 1;
}
static void ma_loop_54(void)
{
    /* (d1) 4/4, 5/4 in sixteenth 17 (the latch at 18: in_bar 18 of 20): lines at 16, 20, 40, the jump at 40; track 1's
     * step 5 (scene 0's pattern, restarted at 20) nudged early onto 40 does not play before it */
    loop3(MET_44);
    note(0, 4, 64, 100);
    st(0, 4)->nudge = -6;
    seq_loop_change(&S, 1, 1);
    run_to(T16(15) + 100);
    CHECK(S.song_pos == 0);
    run_to(T16(16) + 100);
    CHECK(S.song_pos == 1 && S.scene == 1);
    run_to(T16(17) + 100);
    P.song.meter = MET_54;
    run_to(T16(19) + 100);
    CHECK(S.song_pos == 1);
    run_to(T16(20) + 100);
    CHECK(S.song_pos == 2 && S.scene == 0 && seq_bar_step(&S) == 0);
    run_to(T16(39) + 100);
    CHECK(S.song_pos == 2 && S.cl_on);
    run_to(T16(40) + 100);
    CHECK(S.song_pos == 0 && S.cl_on && seq_bar_step(&S) == 0);
    CHECK(on_in(0, 64, T16(24) - L16, T16(24)) == 1 && on_in(0, 64, T16(36), T16(40) - SEQ_NEAR_T) == 0);
}
static void ma_loop_34(void)
{
    /* (d2) 4/4, 3/4 in sixteenth 4: lines at 12, 24, 36, the jump at 36; step 13 nudged early onto 36 */
    loop3(MET_44);
    note(0, 12, 64, 100);
    st(0, 12)->nudge = -6;
    seq_loop_change(&S, 1, 1);
    run_to(T16(4) + 100);
    P.song.meter = MET_34;
    run_to(T16(11) + 100);
    CHECK(S.song_pos == 0);
    run_to(T16(12) + 100);
    CHECK(S.song_pos == 1 && seq_bar_step(&S) == 0);
    run_to(T16(23) + 100);
    CHECK(S.song_pos == 1);
    run_to(T16(24) + 100);
    CHECK(S.song_pos == 2 && seq_bar_step(&S) == 0);
    run_to(T16(35) + 100);
    CHECK(S.song_pos == 2);
    run_to(T16(36) + 100);
    CHECK(S.song_pos == 0 && S.cl_on);
    CHECK(on_in(0, 64, T16(24), T16(36) - SEQ_NEAR_T) == 0);
}
/* (e) the count-in counts bars of the meter it started in: its clicks, bar 1's downbeat (tick0), the key before it */
static void ma_countin(void)
{
    static const uint8_t SP[2] = {7, 2}, FIRST[2] = {12, 12}, STEP[2] = {1, 3};   /* (1/16, 72 ticks) */
    reset();
    P.song.meter = MET_34;
    note(0, 0, 60, 100);
    S.rec = 1;
    S.metronome = 1;
    S.count_in = 2;
    start();
    run_to(T16(25) + 100);
    CHECK(clicks_ok(0, 7, 4, 12) && S.count_in == 0);  /* (0, 4, 8; 12, 16, 20; the downbeat at 24) */
    CHECK(count(E_ON, 0) == 1 && near(on_n(0)->t, T16(24), SEQ_NEAR_T));
    /* an arp keyed in the count-in's last bar: on bar 1's grid, from its downbeat (12) back */
    for (int c = 0; c < 2; c++) {
        reset();
        P.song.meter = MET_34;
        par[0][TP_PLAYER] = PL_ARP;
        par[0][TP_P1] = SP[c];
        par[0][TP_P3] = 1;
        S.rec = 1;
        S.count_in = 1;
        start();
        run_to(T16(11) + 100);
        seq_key(&S, 0, 60, 1, 100);
        run_blocks(24u * L16);
        CHECK(count(E_ON, 0) >= 3);
        for (int k = 0; k < 3; k++)
            CHECK(near(on_n(k)->t, T16(FIRST[c] + STEP[c] * (uint32_t)k), SEQ_NEAR_T));
    }
    /* a key within half a step of the downbeat: step 1 */
    reset();
    P.song.meter = MET_34;
    S.rec = 1;
    S.count_in = 1;
    start();
    run_to(T16(12) - L16 * 3 / 10);
    seq_key(&S, 0, 60, 1, 99);
    run(10);
    seq_key(&S, 0, 60, 0, 0);
    run_to(T16(13));
    CHECK(S.count_in == 0 && st(0, 0)->note[0] == 60 && st(0, 0)->vel == 99 && count(E_ON, 0) == 1);
    /* 6/8: the count-in's click every eighth, its first accented, the downbeat at 12 */
    reset();
    P.song.meter = MET_68;
    note(0, 0, 60, 100);
    S.rec = 1;
    S.metronome = 1;
    S.count_in = 1;
    start();
    run_to(T16(25) + 100);
    CHECK(clicks_ok(0, 13, 2, 12) && near(on_n(0)->t, T16(12), SEQ_NEAR_T));
    /* the meter set to 4/4 during the 6/8 count-in: the count-in keeps 6/8 (its clicks, its length, tick0's downbeat
     * at 12); 4/4 from the downbeat */
    reset();
    P.song.meter = MET_68;
    note(0, 0, 60, 100);
    S.rec = 1;
    S.metronome = 1;
    S.count_in = 1;
    start();
    run_to(T16(5) + 100);
    P.song.meter = MET_44;
    run_to(T16(21) + 100);
    CHECK(clicks_ok(0, 7, 2, 12) && clicks_ok(12, 3, 4, 16) && near(on_n(0)->t, T16(12), SEQ_NEAR_T));
}
/* (f) FILL in 3/4: the last bar (12 sixteenths) before the scene change */
static void ma_fill(void)
{
    reset();
    P.song.meter = MET_34;
    tp_len_set(&P.pat[0][0], 12);
    note(0, 10, 62, 100);
    st(0, 10)->cond = COND_FILL;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    P.song.len = 2;
    P.song.loop = 1;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 2;
    P.song.slot[1].scene = 1;
    P.song.slot[1].rep = 1;
    S.song_on = 1;
    start();
    run_to(T16(24) - L16 / 2);
    CHECK(ons_in(0, 62, 0, 12) == 0 && ons_in(0, 62, 22, 23) == 1);   /* (at 10 the change is 14 away: a bar of 16's) */
}
/* (g) what changes in 4/4 (upstream's): the click and a cue to the next bar follow the transport's bar, not track 1's
 * span -- (g1) track 1 not whole bars, (g2) track 1 restarted between lines by a scene now */
static void ma_44_odd(void)
{
    reset();
    tp_len_set(&P.pat[0][0], 20);
    S.metronome = 2;
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    start();
    run_to(T16(17) + 100);
    seq_cue_scene(&S, 1, 0);
    run_to(T16(31) + 100);
    CHECK(S.scene == 0);                             /* (not at track 1's end, 20) */
    run_to(T16(33) + 100);
    CHECK(S.scene == 1);
    CHECK(acc_at(0) == 0 && near(acc_at(1), T16(16), SEQ_NEAR_T) && near(acc_at(2), T16(32), SEQ_NEAR_T));
}
static void ma_44_now(void)
{
    reset();
    S.metronome = 2;
    two_patterns(TS_1);
    P.scene[2].used = 1;
    P.scene[2].pat[0] = 2;
    start();
    run_to(T16(5) + 2000);
    seq_set_scene(&S, 1);                            /* (track 1 restarts at 6: bar_six 0 there) */
    run_to(T16(18) + 100);
    seq_cue_scene(&S, 2, 0);
    run_to(T16(31) + 100);
    CHECK(S.scene == 1 && S.ppat[0] == 1);           /* (not at track 1's span end, 22) */
    run_to(T16(33) + 100);
    CHECK(S.scene == 2 && S.ppat[0] == 2);
    CHECK(acc_at(0) == 0 && near(acc_at(1), T16(16), SEQ_NEAR_T) && near(acc_at(2), T16(32), SEQ_NEAR_T));
}
/* (h) REC's extend in 3/4: a bar of 12; its trim keeps whole bars of 12; it reads the latched meter */
static void ma_extend(void)
{
    reset();
    P.song.meter = MET_34;
    tp_len_set(&P.pat[0][0], 12);
    S.rec_target = 0;
    S.rec_extend = 1;
    seq_rec(&S, 1);
    start();
    run_to(T16(2) + 100);
    seq_key(&S, 0, 60, 1, 99);
    run(L16 / 4);
    seq_key(&S, 0, 60, 0, 0);
    run_to(T16(13) + 100);
    CHECK(tp_len(&P.pat[0][0]) == 24);
    run_to(T16(14) + 100);
    seq_key(&S, 0, 62, 1, 99);
    run(L16 / 4);
    seq_key(&S, 0, 62, 0, 0);
    run_to(T16(25) + 100);
    CHECK(tp_len(&P.pat[0][0]) == 36 && st(0, 14)->note[0] == 62);
    seq_rec(&S, 0);
    CHECK(tp_len(&P.pat[0][0]) == 24);               /* (bars of 12: the second has a note) */
    stop();
    /* the stored meter 4/4 inside sixteenth 11, the step that extends (13, nudged early) before the latch at 12 */
    reset();
    P.song.meter = MET_34;
    tp_len_set(&P.pat[0][0], 12);
    st(0, 12)->nudge = -6;
    S.rec_target = 0;
    S.rec_extend = 1;
    seq_rec(&S, 1);
    start();
    run_to(T16(2) + 100);
    seq_key(&S, 0, 60, 1, 99);
    run(L16 / 4);
    seq_key(&S, 0, 60, 0, 0);
    run_to(T16(11) + 100);
    P.song.meter = MET_44;
    run_to(T16(12) - 100);
    CHECK(S.meter == MET_34 && tp_len(&P.pat[0][0]) == 24);
    seq_rec(&S, 0);
    stop();
}
/* (i) a Song Position Pointer in 3/4: its bars are 12, and the bar lines the song's: slot 3 at 48, 18 after the
 * start */
static void ma_spp(void)
{
    reset();
    P.song.meter = MET_34;
    for (int k = 0; k < 3; k++)
        P.scene[k].used = 1, P.scene[k].pat[0] = (uint8_t)k;
    P.song.len = 3;
    P.song.loop = 1;
    for (int k = 0; k < 3; k++)
        P.song.slot[k].scene = (uint8_t)k, P.song.slot[k].rep = 2;
    S.song_on = 1;
    now = 0;
    seq_song_position(&S, 30);                       /* (2 bars and 6 sixteenths: slot 2, 6 in) */
    seq_continue(&S);
    seq_advance(&S, 0, &sink);
    run_to(100);
    CHECK(S.song_pos == 1 && S.scene == 1 && step_near(0, 6, 0));
    run_to(T16(17) + 100);
    CHECK(S.song_pos == 1);
    run_to(T16(18) + 100);
    CHECK(S.song_pos == 2 && S.scene == 2);
}
/* (j) a pattern of whole bars put back on the bars at the change (ours): track 1 restarted at 32 (S2), track 2 from
 * 0; 3/4 with the fit in sixteenth 40 puts both step 1s on the new lines, 48 and 60. Track 3's 20 steps keep their
 * phase */
static void ma_replace(void)
{
    lens_t l;
    reset();
    P.scene[1].used = 1;
    P.scene[1].pat[0] = 1;
    tp_len_set(&P.pat[2][0], 20);
    P.song.len = 2;
    P.song.loop = 1;
    P.song.slot[0].scene = 0;
    P.song.slot[0].rep = 2;
    P.song.slot[1].scene = 1;
    P.song.slot[1].rep = 4;
    S.song_on = 1;
    start();
    run_to(T16(40) + 100);
    lens_get(&P, &l);
    P.song.meter = MET_34;
    meter_fit(&P, &l, MET_44, MET_34, 1);
    run_to(T16(48) + 100);
    CHECK(seq_bar_step(&S) == 0 && step_near(0, 0, T16(48)) && step_near(1, 0, T16(48)));
    CHECK(steps_in(0, 0, T16(41), T16(48) - SEQ_NEAR_T) == 0);   /* (not at 44: its step 1 from 32) */
    run_to(T16(60) + 100);
    CHECK(seq_bar_step(&S) == 0 && step_near(0, 0, T16(60)) && step_near(1, 0, T16(60)));
    run_to(T16(80) + 100);
    CHECK(step_near(2, 0, T16(40)) && step_near(2, 0, T16(60)) && step_near(2, 0, T16(80)));
}
/* (k) an early switch whose line goes (Guideline 8, pinned, not mended): track 1's new step 1, half a step early for
 * 16, plays at 14; 3/4 in sixteenth 14 takes 16 away. The next line (24) gives the same pattern: no restart there,
 * track 1's bar from there (early_sw's bit) */
static void ma_early_gone(void)
{
    reset();
    P.pat[0][0].scale = TS_4;
    P.pat[0][1].scale = TS_4;
    tp_len_set(&P.pat[0][0], 8);
    tp_len_set(&P.pat[0][1], 8);
    note(0, 0, 60, 100);
    pat_stw(&P, &P.pat[0][1], 0)->note[0] = 72, pat_stw(&P, &P.pat[0][1], 0)->vel = 100;
    pat_stw(&P, &P.pat[0][1], 0)->nudge = -12;
    start();
    run_to(T16(5) + 100);
    seq_cue_pattern(&S, 0, 1);
    run_to(T16(14) + 100);
    CHECK(S.ppat[0] == 1 && on_in(0, 72, T16(14) - SEQ_NEAR_T, T16(14) + SEQ_NEAR_T) == 1);
    P.song.meter = MET_34;
    run_to(T16(23) + 100);
    CHECK(S.early_sw == 1u && S.ppat[0] == 1);
    run_to(T16(24) + 100);
    CHECK(S.early_sw == 0 && S.bar_six == 1 && S.ppat[0] == 1 && step_near(0, 2, T16(24)) &&
          on_in(0, 72, T16(15), T16(32)) == 0);
}
/* (l) the MOD pattern put back on the bars at the change, as a track (the landing's review I1): a 16-step MOD pattern
 * from 0, 4/4 to 3/4 with the fit (12 steps) in sixteenth 29 -- its step 1 on the 3/4 lines, 36 and 48 (its own count
 * wrapped it at 30: off the bars for good while the scenes share it) */
static void ma_mod_bars(void)
{
    lens_t l;
    int k;
    reset();
    k = mod_lane(0, 16, TS_1, 0, 0, TP_CUT, 0);      /* (a step lane: 10 on step 1, 50 on 6, 90 on 11) */
    P.lane[k].val[LV(0)] = 10;
    P.lane[k].val[LV(5)] = 50;
    P.lane[k].val[LV(10)] = 90;
    start();
    run_to(T16(29) + 100);
    CHECK(S.mod_pat == 0 && S.mod_pos == 13 && lock_val(0, TP_CUT, now) == 90);
    lens_get(&P, &l);
    P.song.meter = MET_34;
    meter_fit(&P, &l, MET_44, MET_34, 1);
    run_to(T16(31) + 100);
    CHECK(S.mod_pos == 7 && lock_val(0, TP_CUT, now) == 50);   /* (its lane planned again from step 8: step 6's) */
    run_to(T16(35) + 100);
    CHECK(md_len(&P.mod[0]) == 12 && S.mod_pos == 11 && lock_val(0, TP_CUT, now) == 90);
    run_to(T16(36) + 100);
    CHECK(S.mod_pos == 0 && lock_val(0, TP_CUT, now) == 10);
    run_to(T16(48) + 100);
    CHECK(S.mod_pos == 0);
}
/* (n) the MOD pattern's step 1 already on a new line but its playhead past the shortened span (the re-review's N1): 16
 * steps from 0, 4/4 to 3/4 with the fit in sixteenth 13 -- its step 1 at 24 and 36 (12 was its line, gone by), not at
 * 14 or so on its own count. A track of the same shape (16 steps from 0) is placed by resync from its own step 1,
 * which the length change runs whatever the latch does: its step 1 at 24 and 36 too */
static void ma_mod_past(void)
{
    lens_t l;
    reset();
    P.scene_mod[0] = 1;
    start();
    run_to(T16(13) + 100);
    CHECK(S.mod_pat == 0 && S.mod_pos == 13);
    lens_get(&P, &l);
    P.song.meter = MET_34;
    meter_fit(&P, &l, MET_44, MET_34, 1);
    run_to(T16(23) + 100);
    CHECK(md_len(&P.mod[0]) == 12 && S.mod_pos == 11);
    run_to(T16(24) + 100);
    CHECK(S.mod_pos == 0 && step_near(0, 0, T16(24)) && steps_in(0, 0, T16(13), T16(24) - SEQ_NEAR_T) == 0);
    run_to(T16(36) + 100);
    CHECK(S.mod_pos == 0 && step_near(0, 0, T16(36)));
}
/* (m) a change between meters of one bar length (3/4 to 6/8: 12) moves no line (the review's M1): a prediction for the
 * next line stands -- track 2 (a step 2 sixteenths) cued to pattern 2, whose step 1 is nudged half a sixteenth early
 * onto 24, predicted at 22, the change in sixteenth 22 -- and track 3, restarted off the bars by a scene now at 6,
 * keeps its phase (step 1 at 18, 30) */
static void ma_same_bar(void)
{
    reset();
    P.song.meter = MET_34;
    tp_len_set(&P.pat[0][0], 24);                    /* (track 1's span ends on a line: no top between them) */
    tp_len_set(&P.pat[2][0], 12);
    tp_len_set(&P.pat[2][1], 12);
    P.scene[1].used = 1;
    P.scene[1].pat[2] = 1;
    P.pat[1][0].scale = TS_2;
    P.pat[1][1].scale = TS_2;
    note(1, 12, 60, 100);                            /* (pattern 1's step 13: at 24) */
    pat_stw(&P, &P.pat[1][1], 0)->note[0] = 72, pat_stw(&P, &P.pat[1][1], 0)->vel = 100;
    pat_stw(&P, &P.pat[1][1], 0)->nudge = -6;
    start();
    run_to(T16(5) + 2000);
    seq_set_scene(&S, 1);                            /* (track 3 restarts at 6) */
    run_to(T16(13) + 100);
    seq_cue_pattern(&S, 1, 1);                       /* (for the line at 24) */
    run_to(T16(22) + 100);                           /* (track 2's step at 22 fired: the line at 24 predicted) */
    CHECK(S.t[1].sw_pat == 1);
    P.song.meter = MET_68;
    run_to(T16(31) + 100);
    CHECK(S.meter == MET_68 && S.ppat[1] == 1);
    CHECK(on_in(1, 72, T16(23), T16(24) - SEQ_NEAR_T) == 1 && on_in(1, 60, T16(23), T16(25)) == 0);
    CHECK(step_near(2, 0, T16(18)) && step_near(2, 0, T16(30)) && steps_in(2, 0, T16(19), T16(30) - SEQ_NEAR_T) == 0);
}
static void t_meter_ahead(void)
{
    cur = "meter-ahead";
    ma_drop();
    ma_early();
    ma_invariant();
    ma_loop_54();
    ma_loop_34();
    ma_countin();
    ma_fill();
    ma_44_odd();
    ma_44_now();
    ma_extend();
    ma_spp();
    ma_replace();
    ma_early_gone();
    ma_mod_bars();
    ma_mod_past();
    ma_same_bar();
    printf("ok %s\n", cur);
}

/* ------------------------------------------------- "-", no pattern in a scene (landing 4: LOOM c69dfbf0 and ours) */
#define NEVER_T 0xFFFFFFFFu            /* (seq.c's NEVER: no countdown) */
static void np_t2(void)                /* track 2: note 60 on each of its 16 steps; track 1: 48 on step 1 */
{
    for (int k = 0; k < 16; k++)
        note(1, k, 60, 100);
    note(0, 0, 48, 100);
}
/* (a) a stopped track never fires: from a start, a scene now, a bar line, under a clock in, at the clock in's end,
 * across a tempo change */
static void np_never(void)
{
    reset();                                         /* from a start, scene 0's "-" */
    np_t2();
    P.scene[0].pat[1] = PAT_NONE;
    start();
    run(32 * L16);
    CHECK(count(E_ON, 1) == 0 && S.t[1].to_next == NEVER_T && count(E_ON, 0) == 2);
    seq_set_tempo(&S, 90.0f);                        /* across a tempo change */
    run(32 * L16);
    CHECK(count(E_ON, 1) == 0 && S.t[1].to_next == NEVER_T);
    stop();
    reset();                                         /* a scene now */
    np_t2();
    P.scene[1].used = 1;
    P.scene[1].pat[1] = PAT_NONE;
    start();
    run_to(T16(5) + 100);
    seq_set_scene(&S, 1);
    run_to(T16(6) + 100);
    nev = 0;
    run(32 * L16);
    CHECK(count(E_ON, 1) == 0 && S.t[1].to_next == NEVER_T && count(E_ON, 0) == 2);
    stop();
    reset();                                         /* a bar line */
    np_t2();
    P.scene[1].used = 1;
    P.scene[1].pat[1] = PAT_NONE;
    start();
    run_to(T16(5) + 100);
    seq_cue_scene(&S, 1, 0);
    run_to(T16(16) + 100);
    CHECK(S.scene == 1 && on_in(1, 60, 0, T16(16) - SEQ_NEAR_T) == 16);
    nev = 0;
    run(32 * L16);
    CHECK(count(E_ON, 1) == 0 && S.t[1].to_next == NEVER_T && count(E_ON, 0) == 2);
    stop();
    reset();                                         /* under a clock in, and at its end */
    np_t2();
    P.scene[0].pat[1] = PAT_NONE;
    S.clock = SEQ_CLK_RECEIVE;
    seq_ext_clock(&S);
    start();
    for (int i = 0; i < 48; i++) {                   /* 24 ppqn at 100 BPM: two bars */
        run(1102);
        seq_ext_clock(&S);
        seq_advance(&S, 0, &sink);
    }
    CHECK(S.ext == 1 && count(E_ON, 1) == 0 && count(E_ON, 0) >= 1 && S.t[1].to_next == NEVER_T);
    run(SEQ_FS);                                     /* the clock stops: internal again after half a second */
    nev = 0;
    run(32 * L16);
    CHECK(S.ext == 0 && count(E_ON, 1) == 0 && count(E_ON, 0) == 2 && S.t[1].to_next == NEVER_T);
    stop();
}
/* (b) the next scene that gives it a pattern starts it from step 1, even the pattern it had (0, as "-" reads): at the
 * line, and by a scene now. Track 2's 12 steps: its step 1 at 16 only if it starts there */
static void np_back(void)
{
    reset();
    np_t2();
    tp_len_set(&P.pat[1][0], 12);
    P.scene[0].pat[1] = PAT_NONE;
    P.scene[1].used = 1;
    start();
    run_to(T16(5) + 100);
    seq_cue_scene(&S, 1, 0);
    run_to(T16(29) + 100);
    CHECK(on_in(1, 60, 0, T16(16) - SEQ_NEAR_T) == 0 && step_near(1, 0, T16(16)) && step_near(1, 0, T16(28)));
    CHECK(on_in(1, 60, T16(16) - SEQ_NEAR_T, T16(29) + SEQ_NEAR_T) == 14 && S.t[1].none == 0);
    stop();
    reset();
    np_t2();
    tp_len_set(&P.pat[1][0], 12);
    P.scene[0].pat[1] = PAT_NONE;
    P.scene[1].used = 1;
    start();
    run_to(T16(5) + 100);
    seq_set_scene(&S, 1);
    run_to(T16(18) + 100);
    CHECK(on_in(1, 60, 0, T16(6) - SEQ_NEAR_T) == 0 && step_near(1, 0, T16(6)) && step_near(1, 0, T16(18)));
    stop();
}
/* (c) into "-" at a predicted line: track 2's step 1 (note 60) nudged 6 ticks early belongs to the line at 16, which
 * scene 1 stops; nothing of track 2 at or before it, nor after */
static void np_ahead(void)
{
    reset();
    note(1, 0, 60, 100);
    st(1, 0)->nudge = -6;
    note(1, 15, 62, 100);
    P.scene[1].used = 1;
    P.scene[1].pat[1] = PAT_NONE;
    start();
    run_to(T16(5) + 100);
    seq_cue_scene(&S, 1, 0);
    run_to(T16(15) + 100);                           /* (track 2's step 16 fired: the line at 16 predicted) */
    CHECK(S.t[1].mute_ov == 3 && S.t[1].sw_pat == 0xFF && on_in(1, 62, T16(15) - SEQ_NEAR_T, T16(15) + 100) == 1);
    run_to(T16(40));
    CHECK(on_in(1, 60, T16(1), T16(40)) == 0 && S.t[1].none == 1 && S.t[1].to_next == NEVER_T && S.ppat[1] == 0);
    CHECK(count(E_GHOST, 1) == 0);                   /* (a stopping track keys nothing: no pump, no meter) */
    stop();
    reset();                                         /* a kit: its sounds' ghosts (kit_group) the same */
    par[1][TP_ENGINE] = EG_DRUMLINE;
    note(1, 0, 1, 100);
    st(1, 0)->nudge = -6;
    note(1, 15, 2, 100);
    P.scene[1].used = 1;
    P.scene[1].pat[1] = PAT_NONE;
    start();
    run_to(T16(5) + 100);
    seq_cue_scene(&S, 1, 0);
    run_to(T16(40));
    CHECK(count(E_DRUM, 1) == 2 && S.t[1].to_next == NEVER_T && count(E_GHOST, 1) == 0);   /* (step 1 at 0, 16 at 15) */
}
/* (h) a pattern cue alone (no scene decided at the line: track 1's 32 steps, no top at 16), and "-" set on the scene
 * playing: the line's switch restarts track 2 stopped, so the prediction is "stopped", not the cued pattern -- its
 * step 1 (72) nudged early is not heard, nor anything of track 2 after the line */
static void np_cue(void)
{
    reset();
    tp_len_set(&P.pat[0][0], 32);
    note(1, 15, 62, 100);
    pat_stw(&P, &P.pat[1][1], 0)->note[0] = 72, pat_stw(&P, &P.pat[1][1], 0)->vel = 100;
    pat_stw(&P, &P.pat[1][1], 0)->nudge = -6;
    start();
    run_to(T16(5) + 100);
    seq_cue_pattern(&S, 1, 1);
    run_to(T16(10) + 100);
    P.scene[0].pat[1] = PAT_NONE;
    run_to(T16(15) + 100);
    CHECK(S.t[1].sw_pat == 0xFF && S.t[1].mute_ov == 3 && on_in(1, 62, T16(15) - SEQ_NEAR_T, T16(15) + 100) == 1);
    run_to(T16(40));
    CHECK(on_in(1, 72, 0, T16(40)) == 0 && count(E_GHOST, 1) == 0 && S.ppat[1] == 1);
    CHECK(S.t[1].none == 1 && S.t[1].to_next == NEVER_T);
}
/* (d) "-" set after the prediction: track 2 on pattern 2, cued by scene 1 to pattern 1 (note 72 on its step 1) for the
 * line at 16 -- predicted -- then scene 1's byte made "-": the line stops the track though sw_pat names pattern 1, the
 * pattern "-" reads as */
static void np_late(void)
{
    reset();
    pat_stw(&P, &P.pat[1][1], 0)->note[0] = 64, pat_stw(&P, &P.pat[1][1], 0)->vel = 100;
    note(1, 0, 72, 100);
    P.scene[0].pat[1] = 1;
    P.scene[1].used = 1;
    S.ppat[1] = 1;
    start();
    run_to(T16(5) + 100);
    seq_cue_scene(&S, 1, 0);
    run_to(T16(15) + 100);
    CHECK(S.ppat[1] == 1 && S.t[1].sw_pat == 0 && on_in(1, 64, 0, T16(1)) == 1);
    P.scene[1].pat[1] = PAT_NONE;
    run_to(T16(40));
    CHECK(S.scene == 1 && on_in(1, 72, 0, T16(40)) == 0 && on_in(1, 64, T16(1), T16(40)) == 0);
    CHECK(S.t[1].none == 1 && S.t[1].to_next == NEVER_T);
}
/* (g) the prediction made, then a meter of another bar length in the sixteenth before the line (the controller's
 * interplay: meter_latch drops mute_ov and sw_pat): the line still stops the track -- the line's own test is the scene's
 * byte, not the dropped prediction. 4/4 to 3/4 at 47 (48 a line in both); then the line that went (16, 4/4 to 3/4 at
 * 15): 16's step plays (its prediction dropped, scene 0 still), and the new line, 24, stops the track, its step 9
 * nudged early onto it unheard */
static void np_meter(void)
{
    reset();
    note(1, 0, 60, 100);
    st(1, 0)->nudge = -6;
    P.scene[1].used = 1;
    P.scene[1].pat[1] = PAT_NONE;
    start();
    run_to(T16(37) + 100);
    seq_cue_scene(&S, 1, 0);
    run_to(T16(47) + 100);
    CHECK(S.t[1].mute_ov == 3);
    P.song.meter = MET_34;
    run_to(T16(64));
    CHECK(S.meter == MET_34 && S.scene == 1 && on_in(1, 60, T16(47), T16(64)) == 0);
    CHECK(S.t[1].none == 1 && S.t[1].to_next == NEVER_T);
    reset();
    note(1, 0, 60, 100);
    note(1, 8, 61, 100);
    st(1, 8)->nudge = -6;
    P.scene[1].used = 1;
    P.scene[1].pat[1] = PAT_NONE;
    start();
    run_to(T16(5) + 100);
    seq_cue_scene(&S, 1, 0);
    run_to(T16(15) + 100);
    CHECK(S.t[1].mute_ov == 3);
    P.song.meter = MET_34;
    run_to(T16(23) + 100);
    CHECK(S.meter == MET_34 && S.scene == 0 && S.t[1].mute_ov == 3);   /* (24's own prediction) */
    run_to(T16(48));
    CHECK(S.scene == 1 && on_in(1, 61, T16(9), T16(48)) == 0);   /* (step 9 at 8 only) */
    CHECK(on_in(1, 60, T16(16) - SEQ_NEAR_T, T16(16) + SEQ_NEAR_T) == 1 && on_in(1, 60, T16(17), T16(48)) == 0);   /* (16's
                                       * prediction dropped: its step plays at its time, the scene still 0's) */
    CHECK(S.t[1].none == 1 && S.t[1].to_next == NEVER_T);
}
static int np_written(int trk)        /* notes in track trk's pattern 1, and lanes of its */
{
    int n = 0;
    for (int p = 0; p < NSTEP; p++)
        n += pat_st(&P, &P.pat[trk][0], p)->note[0] != 0;
    for (int k = 0; k < NLANE; k++)
        n += P.lane[k].used && P.lane[k].trk == trk;
    return n;
}
/* (e) recording on track 2 with "-" writes nothing: a key while recording (rec_key_on), a key in the count-in's last
 * half step (rec_count_in), the key that starts REC's wait (rec_go, rec_step1), a knob's motion (seq_rec_at); each
 * key still sounds (its own E_ON on track 2) and the track stays stopped */
static void np_rec(void)
{
    reset();                                         /* a key while recording, and a knob */
    note(0, 0, 48, 100);
    P.scene[0].pat[1] = PAT_NONE;
    S.rec_target = 1;
    seq_rec(&S, 1);
    start();
    run_to(T16(3) + L16 * 6 / 10);
    seq_key(&S, 1, 60, 1, 99);
    run(L16 / 2);
    seq_key(&S, 1, 60, 0, 0);
    rec_knob(1, TP_CUT, 50);
    run(L16);
    CHECK(np_written(1) == 0 && count(E_ON, 1) == 1 && !S.ext_noted && !S.rec_used);
    CHECK(S.t[1].to_next == NEVER_T);
    seq_rec(&S, 0);
    stop();
    reset();                                         /* the count-in's last half step */
    P.scene[0].pat[1] = PAT_NONE;
    S.rec_target = 1;
    S.rec_replace = 1;
    note(1, 0, 0, 0);
    seq_rec(&S, 1);
    S.count_in = 1;
    start();
    run_to(T16(16) - L16 / 4);
    CHECK(S.count_in == 1);
    seq_key(&S, 1, 60, 1, 99);
    run(L16 / 8);
    seq_key(&S, 1, 60, 0, 0);
    run_to(T16(20));
    CHECK(np_written(1) == 0 && !S.rec_written[1][0] && count(E_ON, 1) == 1 && S.t[1].to_next == NEVER_T);
    seq_rec(&S, 0);
    stop();
    reset();                                         /* REC's wait: the key starts the transport, writes nothing */
    note(0, 0, 48, 100);
    P.scene[0].pat[1] = PAT_NONE;
    S.rec_target = 1;
    seq_rec(&S, 2);
    start();
    run(1000);
    seq_key(&S, 1, 60, 1, 99);
    run(L16 / 2);
    seq_key(&S, 1, 60, 0, 0);
    run(4 * L16);
    CHECK(!S.rec_wait && S.playing && count(E_ON, 0) == 1 && count(E_ON, 1) == 1 && np_written(1) == 0);
    CHECK(!S.ext_noted && S.t[1].to_next == NEVER_T);
    seq_rec(&S, 0);
    stop();
}
/* what a take writes is in its ring as it was: put back from the newest to the oldest, everything is as it was before the
 * take; a kit's settings too, WEAVE and the length. The same thing again adds nothing; one past the ring's room says so */
static void take_back(void)
{
    while (S.tk_w != S.tk_r) {
        const take_t *e = &S.tk[--S.tk_w % TK_RING];
        tpat_t *tp = &P.pat[e->who / NPATT % NSEQT][e->who % NPATT];
        if (e->what == TK_STEP)
            memcpy(pat_stw(&P, tp, e->at), e->was, sizeof(step_t));
        else if (e->what == TK_LEN)
            tp->nst = e->was[0];
        else if (e->what == TK_WEAVE)
            memcpy(&P.weave[e->who].st[e->at], e->was, sizeof(wv_step_t));
        else
            P.lane[e->who].val[e->at] = e->was[0];
    }
}
static uint8_t tr_step[NSEQT][NSTEP][sizeof(step_t)], tr_nst[NSEQT];
static wvpat_t tr_weave;
static lane_t tr_lane[NLANE];
static int take_same(int keep)                       /* the patterns 1, WEAVE's and the lanes as kept */
{
    int ok = 1;
    for (int t = 0; t < NSEQT; t++) {
        for (int i = 0; i < NSTEP; i++) {
            const step_t *st = pat_st(&P, &P.pat[t][0], i);
            ok &= !memcmp(tr_step[t][i], st, sizeof *st);
            if (keep)
                memcpy(tr_step[t][i], st, sizeof *st);
        }
        ok &= tr_nst[t] == P.pat[t][0].nst;
        if (keep)
            tr_nst[t] = P.pat[t][0].nst;
    }
    ok &= !memcmp(&tr_weave, &P.weave[0], sizeof tr_weave) && !memcmp(tr_lane, P.lane, sizeof tr_lane);
    if (keep)
        tr_weave = P.weave[0], memcpy(tr_lane, P.lane, sizeof tr_lane);
    return ok;
}
static void t_take_ring(void)
{
    int k;
    cur = "take_ring";
    for (int mode = 0; mode < 3; mode++) {           /* add, replace, extend */
        reset();
        par[0][TP_ENGINE] = EG_DRUMLINE;
        kit_add(pat_stw(&P, &P.pat[0][0], 0), 1);
        kit_add(pat_stw(&P, &P.pat[0][0], 2), 2);
        k = lane_alloc(P.lane, 0, 0, LANE_HIT0 + 2, 3);
        P.lane[k].val[3] = 7;
        k = lane_alloc(P.lane, 0, 0, LANE_VEL0 + 2, 3);
        P.lane[k].val[3] = 90;
        note(1, 5, 50, 100);
        S.rec_replace = mode == 1;
        S.rec_extend = mode == 2;
        S.rec_target = 0;
        take_same(1);
        seq_rec(&S, 1);
        start();
        run_to(T16(3) + 100);
        seq_key(&S, 0, 3, 1, 100);                   /* the sound with settings of its own from before */
        seq_key(&S, 1, 60, 1, 90);
        S.wv_live = 1u << 2;
        run(2 * L16);
        seq_key(&S, 0, 3, 0, 0);
        seq_key(&S, 1, 60, 0, 0);
        S.wv_live = 0;
        CHECK(P.lane[k].val[3] == LOCK_NONE && !take_same(0) && !S.tk_lost && S.note_dirty);
        run_to(T16(mode == 2 ? 18 : 12));
        CHECK(P.pat[0][0].nst == (mode == 2 ? 32 : 16));
        CHECK((kit_mask(st(0, 2)) != 0) == (mode != 1));
        seq_rec(&S, 0);
        stop();
        CHECK(!S.tk_lost);
        take_back();
        CHECK(take_same(0));
    }
    reset();
    seq_rec(&S, 1);
    start();
    run(1000);
    for (int i = 0; i < 4; i++)                      /* a chord: one note of its step */
        seq_key(&S, 0, 60 + 3 * i, 1, 100);
    run(10);
    CHECK((uint8_t)(S.tk_w - S.tk_r) == 1 && S.tk[S.tk_r % TK_RING].was[0] == 0);
    for (int i = 0; i < 40 && !S.tk_lost; i++) {     /* (nobody takes them) */
        seq_key(&S, i % 8, 40 + i % 7, 1, 100);
        run(10);
        seq_key(&S, i % 8, 40 + i % 7, 0, 0);
        run(10);
    }
    CHECK(S.tk_lost && (uint8_t)(S.tk_w - S.tk_r) == TK_RING);
    seq_rec(&S, 0);
    stop();
    printf("ok take_ring\n");
}
/* COND's keys go to the track that follows them (brain_link) as they are: on a kit those past its sounds are none, and a
 * take writes nothing of them (a note past 32 shifted a bit past the word: skip_add) */
static void t_take_kit_link(void)
{
    cur = "take_kit_link";
    reset();
    par[2][TP_ENGINE] = EG_DRUMLINE;
    par[AUX_BRAIN][TP_E1 + 3] = 3;                   /* FOLLOWED BY: T3 plays the keys */
    S.rec_target = AUX_BRAIN;
    seq_rec(&S, 1);
    start();
    run_to(T16(3) + L16 * 7 / 10);
    seq_brain_key(&S, 75, 1);
    run(10);
    seq_brain_key(&S, 75, 0);
    run(10);
    seq_brain_key(&S, 4, 1);
    run(10);
    seq_brain_key(&S, 4, 0);
    run(L16);
    CHECK(S.t[2].skip_kit == 0 || S.t[2].skip_kit == 1u << 3);
    CHECK(kit_mask(st(2, 4)) == 1u << 3 && count(E_DRUM, 2) == 1);
    seq_rec(&S, 0);
    stop();
    printf("ok take_kit_link\n");
}
/* (f) a THROW fill under a stopped track plays nothing (ours: upstream plays pattern 1's notes): track 2 with "-",
 * notes 50 and 55 in its pattern 1, track 3 70 and 75; THROW's melodic BUILD on step 5, a step long -- track 3's fill
 * plays (its one note at 5, the sixteenth after THROW's step: the fills run at the sixteenth's top), none of track 2 */
static void np_fill(void)
{
    reset();
    note(1, 0, 50, 100);
    note(1, 2, 55, 100);
    note(2, 0, 70, 100);
    note(2, 2, 75, 100);
    P.scene[0].pat[1] = PAT_NONE;
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 4)->note[0] = 1 + PX_MEL + PX_BUILD;
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 4)->vel = 100;
    pat_stw(&P, &P.pat[AUX_PUNCH][0], 4)->len = 4;
    start();
    run_to(T16(8));
    CHECK(count(E_ON, 2) == 3 && near(nth(E_ON, 2, 2)->t, T16(5), SEQ_NEAR_T) && count(E_ON, 1) == 0);
}
/* (i) a key held across the line that stops its track (G7 fix round, the survey's suspected rec_key_off): T2 records
 * on its pattern 2, a key down on its step 16, scene 2 cued for the line at 16; the key let go after it writes no length
 * into pattern 1 (the pattern a stopped track maps to), whose step 16 holds the same note. The stop is scene 2's "-"
 * (a scene change: scene_read maps "-" to ppat 0; the scene playing's "-" alone keeps ppat) */
static void np_keyoff(void)
{
    reset();
    note(0, 0, 48, 100);
    pat_stw(&P, &P.pat[1][0], 15)->note[0] = 60;
    pat_stw(&P, &P.pat[1][0], 15)->vel = 100;
    P.scene[0].pat[1] = 1;
    S.ppat[1] = 1;
    P.scene[1].used = 1;
    P.scene[1].pat[1] = PAT_NONE;
    S.rec_target = 1;
    seq_rec(&S, 1);
    start();
    run_to(T16(15) + L16 / 10);
    CHECK(S.ppat[1] == 1 && !S.t[1].none);
    seq_key(&S, 1, 60, 1, 99);
    seq_cue_scene(&S, 1, 0);
    run_to(T16(17));
    CHECK(S.scene == 1 && S.t[1].none && S.ppat[1] == 0);
    seq_key(&S, 1, 60, 0, 0);
    run(L16);
    CHECK(pat_st(&P, &P.pat[1][0], 15)->note[0] == 60 && pat_st(&P, &P.pat[1][0], 15)->len == 0);
    seq_rec(&S, 0);
    stop();
}
/* a bar looped keeps Euclid's hits where the pattern has them: 5 over 64 steps, bar 2 alone */
static void t_eu_loop(void)
{
    cur = "eu_loop";
    reset();
    tp_len_set(&P.pat[0][0], 64);
    euc(0, 0, 5, 0, 0, 100);
    euc_note(0, 60);
    P.pat[0][0].lstart = 16;
    P.pat[0][0].lend = 32;
    start();
    run(32 * L16);
    {
        int want = 0, got = 0;
        for (int i = 16; i < 32; i++)
            want += eu_hit(5, 64, 0, i);
        for (int i = 0; i < nev; i++)
            got += ev[i].kind == E_ON;
        CHECK(want && got == 2 * want);
    }
    printf("ok %s\n", cur);
}
static void t_eu_hit(void)
{
    static const struct { int k, n, r; uint32_t mask; } T[] = {
        {4, 16, 0, 0x1111u},              /* 0, 4, 8, 12 */
        {3, 8, 0, 0x0049u},               /* 0, 3, 6: the formula's own rotation (LOOM's) */
        {5, 8, 0, 0x00B5u},               /* 0, 2, 4, 5, 7 */
        {9, 5, 0, 0x001Fu},               /* k > n: every step */
    };
    cur = "eu-hit";
    for (int t = 0; t < (int)(sizeof T / sizeof T[0]); t++) {
        uint32_t m = 0;
        for (int i = 0; i < T[t].n; i++)
            m |= (uint32_t)eu_hit(T[t].k, T[t].n, T[t].r, i) << i;
        CHECK(m == T[t].mask);
    }
    for (int i = 0; i < 16; i++) {
        CHECK(eu_hit(4, 16, 1, i) == eu_hit(4, 16, 0, i - 1));       /* offset 1 moves each by one */
        CHECK(eu_hit(5, 8, 1, i % 8) == eu_hit(5, 8, 0, (i % 8) - 1));
        CHECK(eu_hit(5, 8, -1, i % 8) == eu_hit(5, 8, 7, i % 8));    /* offset -1 and 9 on length 8 */
        CHECK(eu_hit(5, 8, 9, i % 8) == eu_hit(5, 8, 1, i % 8));
        CHECK(!eu_hit(0, 16, 0, i));                                 /* k <= 0 or n <= 0: none */
        CHECK(!eu_hit(-1, 16, 0, i));
        CHECK(!eu_hit(4, 0, 0, i));
        CHECK(!eu_hit(4, -3, 0, i));
    }
    for (int k = 1; k <= 8; k++)                                     /* DOUBLE's identity: eu_hit(2k, 2n, r) is eu_hit(k, n, r) twice */
        for (int n = 8; n <= 16; n += 8)
            for (int r = 0; r < n; r++)
                for (int i = 0; i < 2 * n; i++)
                    CHECK(eu_hit(2 * k, 2 * n, r, i) == eu_hit(k, n, r, i % n));
    printf("ok %s\n", cur);
}
static void t_euclid(void)
{
    int g[64], n, i, k;
    ev_t *e;
    cur = "euclid";
    /* a kit, sound 3 at 4 over the pattern's 16: hits on 0, 4, 8, 12 of each bar; the steps stay empty */
    kit_reset();
    euc(0, 2, 4, 0, 0, 0);
    start();
    run_to(31u * L16);
    HITS(3, 0, 4, 8, 12, 16, 20, 24, 28);
    for (i = 0; i < 16; i++)
        CHECK(step_empty(st(0, i)));
    /* a hat written on step 1 too: one hit there, not two */
    note(0, 0, 3, 100);
    stop();
    nev = 0;
    start();
    run_to(31u * L16);
    HITS(3, 0, 4, 8, 12, 16, 20, 24, 28);
    CHECK(count(E_DRUM, 0) == 8);
    /* its own length: 5 over 7, counted from the pattern's start across the bars */
    kit_reset();
    euc(0, 2, 5, 7, 0, 0);
    start();
    run_to(48u * L16 - 200u);
    n = hit_steps(3, g, 64);
    for (i = 0, k = 0; i < 48; i++)
        if (eu_hit(5, 7, 0, i % 7)) {
            CHECK(k < n && g[k] == i);
            k++;
        }
    CHECK(n == k);
    /* VELOCITY 60 on sound 3; a written hat keeps its own velocity */
    kit_reset();
    euc(0, 2, 4, 0, 0, 60);
    note(0, 0, 3, 80);
    start();
    run_to(5u * L16 - 100u);
    CHECK(hit_n(3, 0) && hit_n(3, 0)->b == 80 && hit_n(3, 1) && hit_n(3, 1)->b == 60);
    CHECK(!hit_n(3, 2) && st(0, 0)->vel == 80);
    /* velocity none on a kit: the step's own velocity (a kick on step 5 at 45); VELOCITY 70 scales it alike */
    kit_reset();
    euc(0, 2, 4, 0, 0, 0);
    note(0, 4, 1, 45);
    start();
    run_to(13u * L16 - 100u);
    HITS(3, 0, 4, 8, 12);
    CHECK(hit_n(3, 0)->b == 100 && hit_n(3, 1)->b == 45 && hit_n(3, 2)->b == 100 && hit_n(3, 3)->b == 100);
    kit_reset();
    euc(0, 2, 4, 0, 0, 70);
    note(0, 4, 1, 45);
    start();
    run_to(13u * L16 - 100u);
    HITS(3, 0, 4, 8, 12);
    for (i = 0; i < 4; i++)
        CHECK(hit_n(3, i) && hit_n(3, i)->b == 70);
    /* a synth track: 3 over 8, note 64, velocity 90; a written note is not doubled */
    reset();
    euc(0, 0, 3, 8, 0, 90);
    euc_note(0, 64);
    start();
    run_to(16u * L16 - 200u);
    {
        static const int S6[6] = {0, 3, 6, 8, 11, 14};
        CHECK(count(E_ON, 0) == 6);
        for (i = 0; i < 6; i++) {
            e = on_n(i);
            CHECK(e && e->a == 64 && e->b == 90 && near(e->t, T16(S6[i]), SEQ_NEAR_T));
        }
    }
    reset();
    euc(0, 0, 3, 8, 0, 90);
    euc_note(0, 64);
    note(0, 0, 60, 100);
    start();
    run_to(16u * L16 - 200u);
    {
        static const int S6[6] = {0, 3, 6, 8, 11, 14};
        CHECK(count(E_ON, 0) == 6);
        CHECK(on_n(0)->a == 60 && on_n(0)->b == 100 && near(on_n(0)->t, T16(0), SEQ_NEAR_T));
        for (i = 1; i < 6; i++) {
            e = on_n(i);
            CHECK(e && e->a == 64 && e->b == 90 && near(e->t, T16(S6[i]), SEQ_NEAR_T));
        }
    }
    /* the stale lane index: the Euclid lane cleared and reused for another sound's velocity lock before a ratchet; the
     * Euclid sound's ratchets must not take the lock's byte as their velocity */
    kit_reset();
    euc(0, 1, 4, 0, 0, 60);          /* sound 2 */
    note(0, 0, 1, 100);              /* a kick on step 1, multiplied by 4 */
    st(0, 0)->comp = SC_MULTIPLY;
    st(0, 0)->cval = 3;
    start();
    CHECK(count(E_DRUM, 0) == 2 && hit_n(2, 0) && hit_n(2, 0)->b == 60);
    k = S.t[0].eu_k;
    CHECK(k >= 0 && k < NLANE && P.lane[k].param == LANE_EUC);
    for (i = 0; i < k; i++)
        if (!P.lane[i].used)
            break;
    CHECK(i == k);                   /* (the first free place, once its lane goes) */
    lane_clear(P.lane, k);
    CHECK(lane_alloc(P.lane, 0, 0, (int)(LANE_VEL0 + 2u), 0) == k);
    for (i = 0; i < PAGE_STEPS; i++)
        P.lane[k].val[i] = 30;
    run(3u * L16 / 4 + 100u);
    CHECK(hit_n(2, 0)->b == 60);
    for (i = 1; i < 4; i++)
        CHECK(hit_n(2, i) && hit_n(2, i)->b == 100);
    /* skip_stale: an own-length Euclid (5 over 7) through a stall: the skipped hits do not sound, the next at its
     * nstep (Guidelines 1 and 2) */
    reset();
    euc(0, 0, 5, 7, 0, 0);
    euc_note(0, 64);
    start();
    nev = 0;
    now += 4u * L16 + 123u;
    seq_advance(&S, 4u * L16 + 123u, &sink);
    {
        int steps_seen = 0, ons_seen = 0;
        uint32_t n0;
        for (i = 0; i < nev; i++) {
            steps_seen += ev[i].kind == E_STEP && ev[i].trk == 0;
            ons_seen += ev[i].kind == E_ON && ev[i].trk == 0 && ev[i].a == 64;
        }
        CHECK(steps_seen == 1);          /* the late step alone: no skipped one played */
        n0 = S.t[0].nstep;
        CHECK(ons_seen == eu_hit(5, 7, 0, (int)(n0 % 7)));
        for (i = 0; i < 24; i++) {
            int i0 = nev, steps = 0, ons = 0;
            ev_step();
            for (k = i0; k < nev; k++) {
                steps += ev[k].kind == E_STEP && ev[k].trk == 0;
                ons += ev[k].kind == E_ON && ev[k].trk == 0 && ev[k].a == 64;
            }
            if (!steps)
                continue;
            CHECK(steps == 1);
            n0 = S.t[0].nstep;
            CHECK(ons == eu_hit(5, 7, 0, (int)(n0 % 7)));
        }
    }
    /* seam 3: a sound with a length of its own: Euclid's hit is judged and played by its own step. The hat's own length
     * 12 reaches own step 5 (index 4) at nstep 16, when the pattern is on step 1 (index 0): the pattern's step has a
     * kick with x4, the own step a kick with x2 and the hat's tune lock at +5. The hit plays twice, both at +5 */
    kit_reset();
    dlen(3, 12);
    euc(0, 2, 4, 0, 0, 60);
    note(0, 0, 1, 100);
    st(0, 0)->comp = SC_MULTIPLY;
    st(0, 0)->cval = 3;
    note(0, 4, 1, 100);
    st(0, 4)->comp = SC_MULTIPLY;
    st(0, 4)->cval = 1;
    P.lane[lane_alloc(P.lane, 0, 0, (int)(LANE_TUNE0 + 2u), 0)].val[4] = (uint8_t)(TUNE_0 + 5);
    start();
    run_to(16u * L16 + L16 - 100u);
    {
        int nh = 0, p5 = 0, v60 = 0;
        for (i = 0; i < nev; i++)
            if (ev[i].kind == E_DRUM && ev[i].a == 2 && ev[i].t + 100u >= 16u * L16 && ev[i].t < 17u * L16 - 100u) {
                nh++;
                p5 += ev[i].c == 5;
                v60 += ev[i].b == 60;
            }
        CHECK(nh == 2 && p5 == 2 && v60 == 2);
    }
    /* seam 17: an unlocked lane on an empty step Euclid's note plays on returns to the knob (the filter lock on step
     * 2 does not hold over it); with Euclid off it holds, as the pattern's own test */
    for (k = 0; k < 2; k++) {
        reset();
        tp_len_set(&P.pat[0][0], 4);
        P.lane[lane_alloc(P.lane, 0, 0, TP_CUT, 0)].val[1] = 80;
        if (k)
            euc(0, 0, 1, 0, 3, 90);
        start();
        run_to(4u * L16 - 100u);
        CHECK(count(E_LOCK, 0) == (k ? 2 : 1));
        CHECK(nth(E_LOCK, 0, 0)->b == 80);
        if (k)
            CHECK(nth(E_LOCK, 0, 1)->b == LOCK_NONE && near(nth(E_LOCK, 0, 1)->t, T16(3), SEQ_NEAR_T));
    }
    printf("ok %s\n", cur);
}
static void t_nopat(void)
{
    cur = "nopat";
    np_never();
    np_back();
    np_ahead();
    np_cue();
    np_late();
    np_meter();
    np_rec();
    np_fill();
    np_keyoff();
    printf("ok %s\n", cur);
}

/* the song's place (seq_song_six, seq_song_inc: the gate's and jet's feed, spec 2026-12-16 section 1.1), looked at where
 * the engine reads it, each stretch's start (sp_look's checks at every one). A clock in's cases are the stage-5 ones
 * above (ext-jitter, ext-offset, ext-ramp: steered, never snapped; ext-jump: its snaps) */
static float sp_dist(float six, float want) { return (float)sp_abs(sp_wrap((double)six - (double)want)); }
static void t_song_six(void)
{
    const float tempo_inc = 120.0f * (1.0f / (15.0f * 44100.0f));
    float inc0;
    uint32_t st, j;
    cur = "song-six";
    /* (a) at boot nothing has played (six_cur 0): no place, and the tempo's increment, finite */
    reset();
    CHECK(S.six_cur == 0u && seq_song_six(&S, SP_ROUND) == -1.0f);
    CHECK(fin(seq_song_inc(&S)) && seq_song_inc(&S) == tempo_inc);
    /* (b) 120 BPM on the internal clock: at every stretch the place is the time since the start in sixteenths
     * (5,512.5 samples each), the steps cutting the stretches, past a whole round (384 sixteenths, 2,116,800 samples) */
    for (j = 0; j < 16; j += 3)
        note(0, (int)j, 60 + (int)j, 100);
    start();
    sp_begin(0.0);
    sp_t0 = 0;
    sp_time = 1;
    mrun(400u * L16);
    printf("  120 BPM: %d stretches, %d round, the place's step %.2e at most\n", sp_looks, sp_wraps, sp_worst);
    CHECK(sp_wraps == 1 && sp_looks > 800 && sp_first == 0.0f && sp_first_at == 0u);
    stop();
    CHECK(seq_song_six(&S, SP_ROUND) == -1.0f && seq_song_inc(&S) == tempo_inc);
    mrun(1000u);                          /* (stopped: -1 at every stretch, sp_look) */
    /* (c) a tempo change mid-sixteenth: the sixteenth in progress keeps its tempo (six_cur, Guidelines 4-5), so the
     * place runs on without a step (1e-5) and its increment changes at the next sixteenth, not before */
    reset();
    start();
    sp_begin(1e-5);
    mrun(3u * L16 + 2000u);
    inc0 = seq_song_inc(&S);
    CHECK(inc0 == 256.0f / 1411200.0f);   /* (120 BPM's sixteenth, Q8) */
    seq_set_tempo(&S, 140.0f);
    st = S.step_tick;
    while (S.step_tick == st) {
        CHECK(seq_song_inc(&S) == inc0);
        mrun(64u);
    }
    CHECK(S.six_cur == seq_step_q8(&S, 0) && S.six_cur != 1411200u && seq_song_inc(&S) == 256.0f / (float)S.six_cur);
    mrun(4u * L16);
    printf("  a tempo change mid-sixteenth: the place's step %.2e at most (1e-5)\n", sp_worst);
    CHECK(sp_worst <= 1e-5 && sp_looks > 8);
    /* (d) a count-in of a bar: no place while it counts, then 0 at the downbeat */
    reset();
    S.rec = 1;
    S.count_in = 1;
    start();
    sp_begin(0.0);
    mrun(16u * L16 + 2000u);
    printf("  a count-in: the first place %.6f at %u (the downbeat 88,200)\n", (double)sp_first, sp_first_at);
    CHECK(sp_first >= 0.0f && sp_dist(sp_first, 0.0f) <= 1e-4f && near(sp_first_at, 88200u, SEQ_NEAR_T));
    /* (e) REC waiting for its first key: no place (six_to_next NEVER), then 0 at the key */
    reset();
    seq_rec(&S, 2);
    start();
    sp_begin(0.0);
    mrun(20000u);
    CHECK(sp_first < 0.0f && seq_song_six(&S, SP_ROUND) == -1.0f && seq_song_inc(&S) == tempo_inc);
    j = now;
    seq_key(&S, 0, 60, 1, 100);
    mrun(4000u);
    CHECK(sp_dist(sp_first, 0.0f) <= 1e-4f && sp_first_at == j);
    printf("ok %s\n", cur);
}

/* the place's increment with no transport clock (seq_song_inc's other branch): the tempo's, finite from the boot (six_cur
 * 0 there: 256 / six_cur would be inf), and a tempo turned while stopped is its new slope at once */
static void t_song_inc_stopped(void)
{
    uint32_t b;
    cur = "song-inc-stopped";
    reset();
    for (b = 0; b < 20u; b++) {
        mrun(256u);
        CHECK(fin(seq_song_inc(&S)) && seq_song_inc(&S) == 120.0f * (1.0f / (15.0f * 44100.0f)));
        CHECK(seq_song_six(&S, SP_ROUND) == -1.0f);
    }
    seq_set_tempo(&S, 87.0f);
    for (b = 0; b < 20u; b++) {
        mrun(256u);
        CHECK(fin(seq_song_inc(&S)) && seq_song_inc(&S) == 87.0f * (1.0f / (15.0f * 44100.0f)));
        CHECK(seq_song_six(&S, SP_ROUND) == -1.0f);
    }
    printf("ok %s\n", cur);
}

/* a pattern edit just after a switch to it, with the old grid's bytes: the pattern cache must describe the grid the
 * track actually has (the switch's step set it), not the last pattern the resync scan looked at */
static void t_resync_sig(void)
{
    uint32_t guard = 0;
    cur = "resync-sig";
    reset();
    P.pat[0][0].scale = TS_4;
    P.pat[0][1].scale = TS_2;
    start();
    run_blocks(2u * L16);                     /* pattern 1 plays and the scan caches its bytes */
    CHECK(S.t[0].started && S.t[0].grid_h == 8);
    seq_cue_pattern(&S, 0, 1);
    while (S.ppat[0] != 1 && guard++ < 100000u)
        ev_step();
    while (S.t[0].grid_h != 4 && guard++ < 100000u)
        ev_step();
    CHECK(S.ppat[0] == 1 && S.t[0].grid_h == 4 && guard < 100000u);
    P.pat[0][1].scale = TS_4;                 /* pattern 2 now has the cached pattern 1's scale/length bytes */
    seq_advance(&S, 0, &sink);
    CHECK(S.t[0].grid_h == 8);
    printf("ok %s\n", cur);
}

static int midi_ev_note(int status, int k)
{
    for (int i = 0; i < nev; i++)
        if (ev[i].kind == E_MIDI && ev[i].a == status && !k--)
            return ev[i].b;
    return -1;
}

static void t_heard_octave(void)
{
    cur = "heard-octave";
    /* MIDI 54 and 86 share (note & 31) == 22; both release cleanly in either order */
    for (int low_first = 0; low_first < 2; low_first++) {
        reset();
        par[0][TP_ENGINE] = EG_MIDI;
        par[0][TP_PLAYER] = PL_OFF;
        par[0][TP_BRAIN] = 0;
        seq_key(&S, 0, 54, 1, 100);
        seq_key(&S, 0, 86, 1, 100);
        run(10);
        CHECK(count(E_ON, 0) == 2 && on_n(0)->a == 54 && on_n(1)->a == 86);
        CHECK(midi_ev_note(0x90, 0) == 54 && midi_ev_note(0x90, 1) == 86);
        if (low_first) {
            seq_key(&S, 0, 54, 0, 0);
            run(10);
            CHECK(count(E_OFF, 0) == 1 && nth(E_OFF, 0, 0)->tag == on_n(0)->tag && midi_ev_note(0x80, 0) == 54);
            seq_key(&S, 0, 86, 0, 0);
            run(10);
            CHECK(count(E_OFF, 0) == 2 && nth(E_OFF, 0, 1)->tag == on_n(1)->tag && midi_ev_note(0x80, 1) == 86);
        } else {
            seq_key(&S, 0, 86, 0, 0);
            run(10);
            CHECK(count(E_OFF, 0) == 1 && nth(E_OFF, 0, 0)->tag == on_n(1)->tag && midi_ev_note(0x80, 0) == 86);
            seq_key(&S, 0, 54, 0, 0);
            run(10);
            CHECK(count(E_OFF, 0) == 2 && nth(E_OFF, 0, 1)->tag == on_n(0)->tag && midi_ev_note(0x80, 1) == 54);
        }
    }
    /* Conductor shifts while key 54 is held; key 86 pressed & released must not overwrite 54's heard note */
    reset();
    par[0][TP_ENGINE] = EG_MIDI;
    par[0][TP_PLAYER] = PL_OFF;
    par[0][TP_BRAIN] = 1;
    start();
    seq_key(&S, 0, 54, 1, 100);
    run(10);
    CHECK(count(E_ON, 0) == 1);
    const int p54 = on_n(0)->a;
    seq_brain_key(&S, 64, 1);         /* +2 degrees while 54 is held */
    run(10);
    seq_key(&S, 0, 86, 1, 100);
    run(10);
    CHECK(count(E_ON, 0) == 2);
    const int p86 = on_n(1)->a;
    CHECK(p54 != p86);
    seq_key(&S, 0, 86, 0, 0);
    run(10);
    CHECK(count(E_OFF, 0) == 1 && nth(E_OFF, 0, 0)->tag == on_n(1)->tag && midi_ev_note(0x80, 0) == p86);
    seq_key(&S, 0, 54, 0, 0);
    run(10);
    CHECK(count(E_OFF, 0) == 2 && nth(E_OFF, 0, 1)->tag == on_n(0)->tag && midi_ev_note(0x80, 1) == p54);
    printf("ok %s\n", cur);
}

/* MIDI note 0 is a note: a step moved down to it and an arp on it send its off (0 was "none" in both, and the note hung
 * on whatever the track plays, STOP or not) */
static void t_note_zero(void)
{
    cur = "note-zero";
    for (int again = 0; again < 2; again++) {     /* a step an octave down from 5; its off pending when it plays again */
        reset();
        par[0][TP_ENGINE] = EG_MIDI;
        note(0, 1, 5, 100);
        st(0, 1)->len = again ? 8 : 2;
        if (again) {
            note(0, 2, 5, 100);
            st(0, 2)->len = 2;
        }
        start();
        run(10);
        seq_punch_key(&S, PX_MEL + PX_OCTAVE, 1, -1);
        run(6 * L16);
        stop();
        run(L16);
        CHECK(count(E_ON, 0) == again + 1 && on_n(0)->a == 0);
        CHECK(midi_n(0x90) == again + 1 && midi_n(0x80) == again + 1);
    }
    for (int engine = 0; engine < 2; engine++) {  /* the arp, moved down to it, on a MIDI track and a synth */
        reset();
        par[0][TP_ENGINE] = engine ? EG_HYBRID : EG_MIDI;
        par[0][TP_PLAYER] = PL_ARP;
        par[0][TP_AP1] = 32;
        par[0][TP_P1] = 7;
        par[0][TP_P3] = 1;
        par[0][TP_BRAIN] = 1;                     /* (the conductor three degrees down: key 5, F, sounds as 0) */
        S.brain_scale = BS_MAJOR;
        S.brain_deg = (uint8_t)-3;
        seq_key(&S, 0, 5, 1, 100);
        run(3 * L16 - L16 / 2);
        seq_key(&S, 0, 5, 0, 0);
        run(2 * L16);
        CHECK(count(E_ON, 0) == 3 && on_n(0)->a == 0 && count(E_OFF, 0) == 3);
        CHECK(midi_n(0x90) == (engine ? 0 : 3) && midi_n(0x80) == midi_n(0x90));
        par[0][TP_AP1] = 127;                     /* (ours: the arp's off is an off[] entry, so it came at its gate all the
                                                   * same; the key let go in a full gate must end it there and then) */
        seq_key(&S, 0, 5, 1, 100);
        run(L16 / 2);
        CHECK(count(E_ON, 0) == 4 && count(E_OFF, 0) == 3);
        seq_key(&S, 0, 5, 0, 0);
        run(10);
        CHECK(count(E_OFF, 0) == 4 && midi_n(0x80) == midi_n(0x90));
    }
    printf("ok %s\n", cur);
}

/* a kit's FIRST NOTE (TP_KNOTE) moved while a hit or a key sounds: the note that went out ends, not the one the sound would
 * send now */
static void t_first_note(void)
{
    cur = "first-note";
    for (int how = 0; how < 4; how++) {           /* a step's hit: its length up, STOP, the step again, another step on
                                                   * the note it went out on */
        reset();
        S.send_notes = 1;
        par[0][TP_ENGINE] = EG_DRUMLINE;
        par[0][TP_CHAN] = 1;
        tp_len_set(&P.pat[0][0], how == 2 ? 1 : 16);
        kit_toggle(st(0, 0), how == 3 ? 2 : 1);
        st(0, 0)->len = how == 2 ? 10 : how == 0 ? 2 : how == 1 ? 32 : 6;
        if (how == 3) {
            kit_toggle(st(0, 1), 1);
            st(0, 1)->len = 16;
        }
        start();
        run(L16 / 4);
        CHECK(midi_n(0x90) == 1 && midi_ev_note(0x90, 0) == (how == 3 ? 37 : 36) && midi_n(0x80) == 0);
        par[0][TP_KNOTE] = how == 3 ? 1 : 24;
        if (how == 1)
            stop();
        run(how == 0 ? 3 * L16 : L16);
        CHECK(midi_n(0x80) == 1 && midi_ev_note(0x80, 0) == midi_ev_note(0x90, 0));
        CHECK(midi_n(0x90) == (how < 2 ? 1 : 2) && (how < 2 || midi_ev_note(0x90, 1) == (how == 2 ? 60 : 37)));
        if (how == 3) {                           /* (sound 1's end leaves 37 on: sound 0's now) */
            run(2 * L16);
            CHECK(midi_n(0x80) == 1);
        }
        stop();
        run(L16);
        CHECK(midi_n(0x80) == midi_n(0x90) && !S.player[0].sent[1]);
    }
    for (int how = 0; how < 3; how++) {           /* a key's: let go, ALL NOTES OFF, the track left */
        reset();
        S.send_notes = 1;
        par[0][TP_ENGINE] = EG_DRUMLINE;
        par[0][TP_CHAN] = 1;
        seq_key(&S, 0, 3, 1, 100);
        run(100);
        par[0][TP_KNOTE] = 24;
        if (how == 0)
            seq_key(&S, 0, 3, 0, 0);
        else if (how == 1)
            seq_key_all_off(&S, 0);
        else
            seq_keys_let_go(&S, 0);
        run(100);
        CHECK(count(E_DOFF, 0) == 1 && midi_ev_note(0x90, 0) == 38 && midi_n(0x80) == 1 && midi_ev_note(0x80, 0) == 38);
    }
    printf("ok %s\n", cur);
}

int main(void)
{
    t_first_note();
    t_note_zero();
    t_heard_octave();
    t_take_ring();
    t_take_kit_link();
    t_mod_lanes();
    t_mod_glide();
    t_mod_pages();
    t_long_pages();
    t_mod_step();
    t_mod_before_first();
    t_mod_hand();
    t_mod_hand_cap();
    t_mod_over_lock();
    t_mod_scene();
    t_mod_mute_none();
    t_mod_edit();
    t_mod_leave();
    t_mod_master();
    t_mod_loop_change();
    t_mod_after_riser();
    t_mod_lock_waits();
    t_mod_shorten();
    t_pattern_helpers();
    t_phase();
    t_cue_bar();
    t_flam();
    t_cue_scene();
    t_cue_bars();
    t_cue_bars_nudge();
    t_len_live();
    t_meter();
    t_meter_ahead();
    t_eu_hit();
    t_eu_loop();
    t_euclid();
    t_nopat();
    t_weave();
    t_pages();
    t_timing();
    t_scale();
    t_groove();
    t_length();
    t_tie();
    t_carry_ids();
    t_carry_keys();
    t_carry_held_across();
    t_carry_swing();
    t_carry_far();
    t_carry_pending();
    t_long_page();
    t_chord();
    t_pulse();
    t_pulse_kit();
    t_follow();
    t_harmony();
    t_hold();
    t_multiply();
    t_velocity();
    t_ramp();
    t_random();
    t_portamento();
    t_bend();
    t_jump();
    t_direction();
    t_direction_grid();
    t_loop();
    t_jump_chance();
    t_skip();
    t_components();
    t_cond();
    t_fill();
    t_loop_change();
    t_riser();
    t_song_ends();
    t_song_cut();
    t_song_cut_edges();
    t_song_cut_live();
    t_song_cut_place();
    t_song_cut_random();
    t_repick_midi();
    t_arp_hits();
    t_arp_hits_grid();
    t_arp_hits_locks();
    t_arp_hits_cut();
    t_locks();
    t_lock_pages();
    t_kit11();
    t_hit_cond();
    t_hit_fill();
    t_hit_flam();
    t_hit_multiply();
    t_hit_pulse();
    t_hit_velocity();
    t_hit_rec();
    t_weave_live();
    t_scene();
    t_ghost();
    t_song();
    t_song_position();
    t_song_bars();
    t_song_start();
    t_song_drift();
    t_prop_song();
    t_prop_song_nudge();
    t_prop_song_dirs();
    t_prop_song_scales();
    t_song_end_nudge();
    t_start_nudge();
    t_resync_grid();
    t_resync_sig();
    t_continue_grid();
    t_start_at_lines();
    t_scene_now_grid();
    t_scene_now_nudge();
    t_restart_unplanned_nudge();
    t_restart_ts3();
    t_resync_start_at();
    t_step_stale();
    t_resync_wrap();
    t_resync_early_switch();
    t_step_stale_offsets();
    t_step_stale_replace();
    t_drum_len_rec_idle();
    t_step_stale_tempo();
    t_clock_drift();
    t_arp_drift();
    t_clock_countin();
    t_clock_rec_wait();
    t_clock_tempo();
    t_clock_enable();
    t_clock_stale();
    t_arp_grid_64();
    t_arp_catchup();
    t_arp_stopped();
    t_arp_attack();
    t_arp_ext();
    t_arp_start_stop();
    t_arp_clock_in();
    t_arp_clock_loss();
    t_arp_ext_timeout();
    t_arp_countin();
    t_arp_start_at();
    t_arp_live_lead();
    t_song_end();
    t_brain();
    t_arp();
    t_arp_roll();
    t_arp_grid();
    t_maestro();
    t_strum_shapes();
    t_player_switch();
    t_step_players();
    t_hold_player();
    t_random_player();
    t_punch_keys();
    t_duck();
    t_loops();
    t_echo();
    t_loop_release();
    t_fills();
    t_groups();
    t_group_fills();
    t_pitch_short_long();
    t_drum_off();
    t_punch_seq();
    t_record();
    t_rec_wait();
    t_rec_early();
    t_drum_len();
    t_ext_clock();
    t_loop_release_ext();
    t_ext_early();
    t_ext_handover();
    t_ext_tempo();
    t_ext_two();
    t_ext_jitter();
    t_ext_offset();
    t_ext_ramp();
    t_ext_jump();
    t_ext_continue();
    t_ext_dropout();
    t_ext_cold_start();
    t_ext_sync();
    t_ext_sync_change();
    t_ext_lookahead();
    t_ext_start_running();
    t_song_six();
    t_song_inc_stopped();
    t_transport_batch();
    t_midi_out();
    t_count_in();
    t_aux_tracks();
    t_order();
    t_ratchet_late();
    t_clockin_subdiv();
    t_clockin_handover();
    t_ratchet_slow();
    t_tempo_change();
    t_tempo_aba();
    t_tempo_sweep();
    t_tempo_countin();
    t_ratchet_stall();
    t_subdiv_clip();
    t_prop_subdiv();
    t_prop_offs();
    t_offs_full();
    t_subdiv_exact();
    t_kit_ratchets();
    t_flam_exact();
    t_ratchet_tempo();
    t_ratchet_skip();
    t_kit_stall();
    t_roll_exact();
    t_sroll_exact();
    t_sroll_knob();
    t_sroll_switch_span();
    t_roll_stall();
    t_clockin_sroll();
    printf("all sequencer tests passed\n");
    return 0;
}
