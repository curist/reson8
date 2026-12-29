/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 sequencer; see seq.h for the model.
 *
 * Time. Every timer is a count of samples left in Q8 (a 24.8 fixed point: the fraction keeps the
 * tempo exact across steps, X0X's trick), counted down by seq_advance and due when under SEQ_DUE. NEVER
 * means no event. The sixteenth timer is the master: it drives the metronome, the count-in, the bar
 * (scene cues, the song) and the punch fills; the tracks run their own step timers from the same
 * tempo, so they stay in phase with it. A track's step fires on its grid plus an offset (the groove
 * and the step's nudge); the offset is folded into the time to the next step, as X0X folds swing,
 * so no event needs a look-ahead.
 *
 * Keys. The main loop's keys (seq_key and friends, the punch keys too) go into a small ring and are
 * played inside the interrupt at the next seq_advance, so the players, the brain, the punch state
 * and the recording all run in one context and the sink is only ever called from the interrupt.
 *
 * Components. A step's two components both run; the three skips gate the trigger, the step's locks or
 * the step's other component by the pass count. The step's condition (a chance, A:B) and its skip trigger
 * decide whether the step happens at all, its jump included; a jump back or stay starts a new pass. The components in force on a step are resolved once
 * when the step is reached (tr->act) and reused by its pulse repeats and ratchets.
 *
 * Locks. A lane's value at a step is sent before the step's notes; it lasts until the next step that plays
 * without a lock of its own on the lane, which gets the knob back (LOCK_NONE): a lock is its step's (and the
 * empty steps' after it). With shape > 0 the lane is a line instead: the value holds until the lane's next
 * locked step and moves toward it across the gap, flat for (100 - shape) % of the gap, then a straight line
 * (a pattern start does not restore the knob then). The knob gets its lane back too when the track leaves the
 * pattern, and when the transport stops.
 *
 * Grooves. The project's type (seq.groove_type) picks a timing table (ticks a sixteenth) and a
 * velocity table over the bar's sixteenths; a pattern's signed amount scales them (a negative amount
 * mirrors the timing: early instead of late, narrow instead of wide). The random types roll each hit
 * within their table's range.
 *
 * Throws (punch-in FX) that change the sequence run here (mute, stutter, repeat, echo, the fills, octave,
 * chop and ring); the engine gets the union of held and sequenced FX through the sink (and seq_punch_mask per
 * track) and does the rest (wobble, pan). */
#include <string.h>
#include "seq.h"
#include "chords.h"
#include "../dsp/divs.h"                       /* the arp's speeds: ARP_DIV into the division list */

#define NEVER 0xFFFFFFFFu
/* due: an event fires when its timer is under SEQ_DUE, so the events of the next few samples fire together at the
 * first one's sample, up to SEQ_NEAR samples early (a timer's successor still counts from its exact time: the carry is
 * the whole remainder). One stretch for them all, not one each (the steps, the sixteenth and a note's off often fall a
 * sample or two apart: each stretch costs the render ~6 % of a block on the FM-1) */
#ifndef SEQ_NEAR
#define SEQ_NEAR 8u
#endif
#define SEQ_DUE (SEQ_NEAR << 8)
#define TAG_KEY 0x100u                /* live keys: TAG_KEY | note */
#define TAG_ARP 0x200u
#define ARP_ARMED 0xFFFFu              /* player_t.arp_first: a key started a phrase */
#define TAG_PLAYER 0x300u             /* maestro / hold: TAG_PLAYER | note */
#define TAG_FILL 0x400u               /* punch fills: TAG_FILL | note */
#define TAG_STEP (1u << 16)            /* steps: TAG_STEP | step * 16 + note index + ratchet * 1024 */
#define TAG_STEPARP 0x500u             /* a step's notes' end: one at a time on a track (add_off's dedup moves it) */
/* live keys this close (60 ms) are one chord: a roll at 35-50 ms a key stays one id, 32nds at 120 BPM (62.5 ms) split */
#define KEY_GROUP_Q8 ((uint32_t)(SEQ_FS * 60u / 1000u) << 8)
#define FILL_VEL 100
#define RAMP_MAX 8                    /* lock lanes ramping at once, per track */
#define ECHO_DECAY 179                /* the echo loop's velocity each pass, Q8 (x 0.7) */

/* a track scale in half sixteenths: TS_HALF .. TS_16 */
static const uint8_t TS_HALVES[NTS] = {1, 2, 4, 6, 8, 10, 12, 16, 32};
static const uint8_t SC_VEL[9] = {4, 8, 16, 32, 64, 100, 112, 127, 0};
/* grooves: for each type a timing offset in ticks (PPS = 24 a sixteenth, late when positive) and a velocity
 * offset for each sixteenth of the bar (0-based: 0 = beat 1, 2 = its "and", 4 = beat 2 ...), at the full amount
 * (99). For the types in GROOVE_RND_T / GROOVE_RND_V the table entry is a range: the hit rolls a value in -x..x.
 * Swing at +50 puts the upbeats a quarter sixteenth late (the old swing 75 %); at +99 half a sixteenth. */
/* every row repeats every 8 sixteenths (except stretch's timing: -2 on 4, +4 on 12) */
static const int8_t GROOVE_T[NGROOVE][8] = {
    {0, 12, 0, 12, 0, 12, 0, 12},        /* swing: every upbeat */
    {0, 6, 0, 4, 0, 6, 0, 4},            /* lilt: lighter */
    {0, 0, 8, 0, 0, 0, -4, 0},           /* weave: the "and" of 1 and 3 late, of 2 and 4 early */
    {0, 0, 0, 0, -2, 0, 0, 0},           /* stretch: 2 a touch early, 4 (+4, six == 12) later */
    {4, 6, 4, 6, 4, 6, 4, 6},            /* drunk: random, every beat */
    {2, 3, 2, 3, 2, 3, 2, 3},            /* jitter: a subtle random wobble */
    {0, 1, 1, 1, 0, 1, 1, 1},            /* accent: subtle off grid */
    {0, 1, 0, 1, 2, 1, 0, 1},            /* lazy: 2 and 4 laid back */
    {0, -2, 5, -2, 0, -2, 5, -2},        /* push pull: the "e" pushed, the "and" pulled */
    {5, 5, 5, 5, 5, 5, 5, 5},            /* sway: random push and pull */
    {0, 4, 0, 4, 0, 4, 0, 4},            /* swell: a subtle swing */
};
static const int8_t GROOVE_V[NGROOVE][8] = {
    {0},                                 /* swing: velocity unchanged */
    {4, 4, 4, 4, 4, 4, 4, 4},            /* lilt: variable */
    {0, 0, 6, 0, 0, 0, -6, 0},           /* weave: the late ones over, the early ones under */
    {0, 0, 0, 0, 10, 0, 0, 0},           /* stretch: 2 and 4 louder */
    {20, 20, 20, 20, 20, 20, 20, 20},    /* drunk: aggressive random */
    {24, 24, 24, 24, 24, 24, 24, 24},    /* jitter: a wide random range */
    {20, -6, -6, -6, 10, -6, -6, -6},    /* accent: the key beats */
    {-10, -16, -10, -16, -10, -16, -10, -16}, /* lazy: low */
    {16, 16, 16, 16, 16, 16, 16, 16},    /* push pull: high random variation */
    {8, 8, 8, 8, 8, 8, 8, 8},            /* sway: some random variation */
    {-20, -7, 7, 20, -20, -7, 7, 20},    /* swell: ramps across the beat */
};
#define GROOVE_RND_T ((1u << GR_DRUNK) | (1u << GR_JITTER) | (1u << GR_SWAY))
#define GROOVE_RND_V ((1u << GR_LILT) | (1u << GR_DRUNK) | (1u << GR_JITTER) | (1u << GR_PUSHPULL) | (1u << GR_SWAY))
static const int8_t SIN32[32] = {0, 25, 49, 71, 90, 106, 117, 125, 127, 125, 117, 106, 90, 71, 49, 25,
                                 0, -25, -49, -71, -90, -106, -117, -125, -127, -125, -117, -106, -90, -71, -49, -25};
NAMES(PUNCH_NAME, NPUNCH, "mute", "stutter", "repeat", "echo", "build", "floor", "jumble",
                                        "warble", "pan", "octave", "chop", "ring");
/* an octave's keys in chromatic order (F F# G G# A A# B C C# D D# E) to their effect */
static const uint8_t KEY2PX[12] = {PX_MUTE, PX_WARBLE, PX_STUTTER, PX_PAN, PX_REPEAT, PX_OCTAVE, PX_ECHO,
                                   PX_BUILD, PX_CHOP, PX_FLOOR, PX_RING, PX_JUMBLE};
NAMES(BS_NAME, NBS, "major", "minor", "dorian", "mixolyd", "lydian", "phrygian", "harm min",
                                  "penta", "penta min", "chrom");
const uint16_t BRAIN_SCALE[NBS] = {
    0x0AB5, /* major      C D E F G A B  */
    0x05AD, /* minor      C D Eb F G Ab Bb */
    0x06AD, /* dorian     C D Eb F G A Bb */
    0x06B5, /* mixolydian C D E F G A Bb */
    0x0AD5, /* lydian     C D E F# G A B */
    0x05AB, /* phrygian   C Db Eb F G Ab Bb */
    0x09AD, /* harm minor C D Eb F G Ab B */
    0x0295, /* penta      C D E G A */
    0x04A9, /* penta min  C Eb F G Bb */
    0x0FFF, /* chromatic */
};

int punch_of_key(int key)
{
    if (key < 0 || key >= 24)
        return -1;
    return KEY2PX[key % 12] + (key >= 12 ? PX_MEL : 0);
}

int punch_key_of(int fx)
{
    int k;
    if (!PX_VALID(fx))
        return -1;
    for (k = 0; k < 12; k++)
        if (KEY2PX[k] == (fx & 15))
            return k + (fx >= PX_MEL ? 12 : 0);
    return -1;
}

/* ------------------------------------------------------------- scales --- */
static int mask_len(uint16_t m)
{
    int n = 0;
    while (m) {
        n += m & 1u;
        m >>= 1;
    }
    return n;
}

static int floor_div(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
/* Divisions by a constant, which LLVM builds as a 32x32->64-bit multiply. Out of line since upstream LOOM `ceab2db`
 * for felucca-bsp docs/CPU.md's crash (one unit, JieLi's clang at 360 MHz); inline again since 2026-12-16, that check
 * retired */
static inline int mod12(int x) { return (x % 12 + 12) % 12; }
static inline int fdiv12(int x) { return floor_div(x, 12); }
static inline uint32_t udiv24(uint32_t x) { return x / 24u; }
static inline uint32_t umod24(uint32_t x) { return x % 24u; }
static inline int32_t sdiv99(int32_t x) { return x / 99; }
static inline int32_t sdiv100(int32_t x) { return x / 100; }
static inline uint32_t udiv100(uint32_t x) { return x / 100u; }
static inline uint32_t umod100(uint32_t x) { return x % 100u; }

/* the note's degree (octave * scale length + index) from the key's tonic, snapping a note outside the
 * scale to the nearest scale note (ties go down) */
static int note_to_deg(int note, int key, uint16_t mask)
{
    int pc = mod12(note - key), d, idx = 0, i, oct;
    if (!(mask >> pc & 1u)) {
        for (d = 1; d < 12; d++) {
            if (mask >> mod12(pc - d) & 1u) {
                note -= d;
                break;
            }
            if (mask >> mod12(pc + d) & 1u) {
                note += d;
                break;
            }
        }
        pc = mod12(note - key);
    }
    for (i = 0; i < pc; i++)
        idx += mask >> i & 1u;
    oct = fdiv12(note - key);
    return oct * mask_len(mask) + idx;
}

static int deg_to_note(int deg, int key, uint16_t mask)
{
    int len = mask_len(mask), oct = floor_div(deg, len), idx = deg - oct * len, pc = 0, i;
    for (i = 0; i < 12; i++)
        if (mask >> i & 1u) {
            if (idx == 0) {
                pc = i;
                break;
            }
            idx--;
        }
    return key + oct * 12 + pc;
}

static int clamp_note(int n) { return n < 0 ? 0 : n > 127 ? 127 : n; }
static uint16_t scale_mask(int scale) { return BRAIN_SCALE[scale >= 0 && scale < NBS ? scale : BS_CHROMATIC]; }
static int in_scale(int note, int key, uint16_t mask) { return mask >> mod12(note - key) & 1u; }

int scale_step(int note, int key, int scale, int steps)
{
    uint16_t mask = scale_mask(scale);
    key = mod12(key);
    return clamp_note(deg_to_note(note_to_deg(note, key, mask) + steps, key, mask));
}

int scale_snap(int note, int key, int scale) { return scale_step(note, key, scale, 0); }

int brain_shift(int note, int key, int scale, int degree, int mode, int snap)
{
    uint16_t mask;
    int d0;
    if (mode == 0)
        return note;
    if (mode == 1) {                          /* diatonic: by the scale's steps. A note off the scale keeps its
                                               * distance from its scale note (C# in C major, +1: D#), so what is
                                               * played is what sounds at degree 0; the conductor's SNAP puts it in the
                                               * scale instead (C# -> C, +1: D; issue #49) */
        int in = scale_snap(note, key, scale);
        return snap ? scale_step(in, key, scale, degree) : clamp_note(scale_step(in, key, scale, degree) + note - in);
    }
    if (degree == 0)
        return note;
    mask = scale_mask(scale);
    key = mod12(key);
    d0 = note_to_deg(60 + key, key, mask);    /* transpose only: the degree's distance from the tonic, in semitones */
    return clamp_note(note + deg_to_note(d0 + degree, key, mask) - deg_to_note(d0, key, mask));
}

/* ------------------------------------------------------------ helpers --- */
static uint32_t rng_next(uint32_t *r)
{
    uint32_t x = *r ? *r : 1;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *r = x;
}

static void midi(const seq_sink_t *o, uint8_t st, uint8_t d1, uint8_t d2)
{
    if (o->midi)
        o->midi(o->ctx, st, d1, d2);
}

/* the scene playing has no pattern for track t ("-" on Arrange): the track stands still, nothing underneath */
static int trk_off(const seq_t *s, int t) { return t < NTRK && s->P->scene[s->scene % NSCENE].pat[t] == PAT_NONE; }
static tpat_t *tpat(const seq_t *s, int t)
{
    const int k = s->ppat[t];
    return &s->P->pat[t][k < NPATT ? k : 0];
}
/* step_empty's test without the call (seq.c's hot loops; pattern.c's stays the public one) */
static inline int step_blank(const step_t *st)
{
    return !(st->note[0] || st->note[1] || st->note[2] || st->note[3]);
}
/* a pattern's scale/length bytes (the ones resync_all watches), packed for its per-track cache */
static inline uint32_t pat_sig_of(const tpat_t *tp)
{
    uint16_t a, b;
    __builtin_memcpy(&a, &tp->nst, 2);
    __builtin_memcpy(&b, &tp->lstart, 2);
    return (uint32_t)a | (uint32_t)b << 16;
}
static int pat_len(const tpat_t *p) { int n = tp_len(p); return n > NSTEP ? NSTEP : n; }
/* the pattern's loop (a crop of it: pat_loop): its steps, and the one after p (wrapping at the loop's end) */
static int loop_len(const tpat_t *p)
{
    int f, e;
    pat_loop(p, &f, &e);
    return e - f;
}
static int loop_after(const tpat_t *p, int pos, int *wrapped)
{
    int f, e, n = pos + 1;
    pat_loop(p, &f, &e);
    if (n >= e || n < f) {
        n = f;
        if (wrapped)
            *wrapped = 1;
    }
    return n;
}
static int loop_before(const tpat_t *p, int pos)   /* the step before pos in the loop (wrapping at its start) */
{
    int f, e;
    pat_loop(p, &f, &e);
    return pos <= f || pos >= e ? e - 1 : pos - 1;
}
static int loop_from(const tpat_t *p)
{
    int f, e;
    pat_loop(p, &f, &e);
    return f;
}
/* a pattern's play direction (LOOM 9d5adead, 4acea1c1, cac0c5be; pattern.h DIR_*): the position of the track's k-th step
 * since its step 1 -- forward from the loop's start, reverse from its last step down, ping-pong up and back (each end
 * once, a pass 2 * len - 2 steps), random not a function of k (the first of the pass here; dir_after draws it). Reverse,
 * ping-pong and random are found from the count (tr->nstep), so a direction turned on halfway plays where it would be
 * by then; forward steps on from its position as ever (jumps, a loop moved) and from the count when it comes back from
 * another (tr->dir_was) */
static uint32_t dir_period(const tpat_t *tp)      /* the steps of a pass in the direction (a pass: pass_wrap) */
{
    const int len = loop_len(tp);
    return len < 2 ? 1u : TP_DIR(tp) == DIR_PING ? 2u * (uint32_t)len - 2u : (uint32_t)len;
}
static int dir_pos_k(const tpat_t *tp, uint32_t k)
{
    int f, e;
    uint32_t c, len;
    pat_loop(tp, &f, &e);
    len = (uint32_t)(e - f);
    if (len < 2)
        return f;
    c = k % dir_period(tp);
    if (TP_DIR(tp) == DIR_REV)
        return e - 1 - (int)c;
    if (TP_DIR(tp) == DIR_PING)
        return c < len ? f + (int)c : f + (int)(dir_period(tp) - c);
    return f + (int)c;
}
static uint32_t dir_count_at(const tpat_t *tp, int p)   /* the count (in a pass) the direction is at position p */
{
    int f, e;
    pat_loop(tp, &f, &e);
    p = p < f ? f : p >= e ? e - 1 : p;
    return TP_DIR(tp) == DIR_REV ? (uint32_t)(e - 1 - p) : (uint32_t)(p - f);
}
static int dir_start_tp(const tpat_t *tp) { return dir_pos_k(tp, 0); }
/* the step played before / after the one playing (pos), as the direction has it, for a key's step (rec_key_on, rec_pos):
 * forward as loop_before / loop_after, the others by the count; random's after is the one drawn, its before unknown (the
 * one playing) */
static int step_before(const seq_t *s, int t, const tpat_t *tp, int pos)
{
    const seq_trk_t *tr = &s->t[t];
    if ((TP_DIR(tp) == DIR_FWD && tr->dir_was == DIR_FWD) || tr->nstep == 0 || TP_DIR(tp) == DIR_RAND)
        return TP_DIR(tp) == DIR_FWD ? loop_before(tp, pos) : pos;
    return dir_pos_k(tp, tr->nstep - 1u);
}
static int step_after(const seq_t *s, int t, const tpat_t *tp, int pos)
{
    const seq_trk_t *tr = &s->t[t];
    if (TP_DIR(tp) == DIR_FWD && tr->dir_was == DIR_FWD)
        return loop_after(tp, pos, 0);
    return TP_DIR(tp) == DIR_RAND ? (tr->dir_has ? loop_from(tp) + tr->dir_rnd : pos) : dir_pos_k(tp, tr->nstep + 1u);
}   /* where a pattern starts: reverse at its last step */
static int step_kind(const seq_t *s, int t) { return t == AUX_PUNCH ? WK_FX : t < NTRK && s->par[t][TP_ENGINE] == EG_DRUMLINE ? WK_KIT : WK_MEL; }
/* the step the track plays at p: its own, or (weaving) its pattern crossed with the one it weaves with */
static const step_t *weave_at(seq_t *s, int t, const tpat_t *tp, int p)
{
    seq_trk_t *tr = &s->t[t];
    int f = s->wv_from[t] - 1, wp = s->wv_pat[t] % NPATT;
    tr->wv_on = 0;
    if (!((s->wv_live | s->wv_rec | s->wv_always) >> t & 1u) || f < 0 || f >= NSEQT || (f == t && wp == s->ppat[t]))
        return pat_st(s->P, tp, p);
    tr->wv_on = 1;
    weave_step(s->P, tp, step_kind(s, t), &s->P->pat[f][wp], step_kind(s, f), s->wv_rule[t] % NWV,
               (uint32_t)tr->pass * (uint32_t)tp_len(tp) + (uint32_t)p, &tr->wv_st);
    return &tr->wv_st;
}
static int is_drum(const seq_t *s, int t) { return t < NTRK && s->par[t][TP_ENGINE] == EG_DRUMLINE; }
/* a percussive track for the throws: the kit, or a synth track in the drums group (Play 2's GROUP). It plays notes
 * but takes the drums' throws: their octave (the engine raises its pitch: a note moved here would be a different
 * note) and the drum fills (a kick, a snare, a hat: its lowest, middle and highest notes) */
static int is_perc(const seq_t *s, int t) { return is_drum(s, t) || (t < NTRK && s->t[t].perc == 1); }
int seq_is_perc(const seq_t *s, int trk) { return is_perc(s, trk); }
static int ts_halves(const tpat_t *p) { return TS_HALVES[TP_SC(p) < NTS ? TP_SC(p) : TS_1]; }

float seq_tempo(const seq_t *s) { return s->ext ? s->ext_bpm : s->bpm; }

/* the tempo at the next sixteenth (internal clock: under a clock in the loop carries it, stage 5). bpm first, then the
 * flag: the pass runs in the audio interrupt, which must see the tempo it re-derives in. No clamp: six_q8 keeps
 * 20..300 */
void seq_set_tempo(seq_t *s, float bpm)
{
    s->bpm = bpm;
    s->tempo_new = 1;
}

/* samples per sixteenth, Q8, at the tempo given (20..300 BPM: 8,467,200 .. 564,480 Q8) */
static uint32_t six_q8_of(float bpm)
{
    float q;
    if (bpm < 20.0f)
        bpm = 20.0f;
    if (bpm > 300.0f)
        bpm = 300.0f;
    q = (float)SEQ_FS * 60.0f / bpm / 4.0f;
    return (uint32_t)(q * 256.0f);
}

/* samples per sixteenth, Q8: under a clock in the loop's own (ext_six_q8: ext_tempo seeds it from the estimate, ext_steer
 * moves it), else the tempo's */
static uint32_t six_q8(const seq_t *s)
{
    if (s->ext && s->ext_six_q8)
        return s->ext_six_q8;
    return six_q8_of(seq_tempo(s));
}

static int clock_on(const seq_t *s);
/* the song's place now in sixteenths, modulo round (LOOM d3c06339's, for the gate and jet: dsp/efx.h EFX_SONG). Ours,
 * two seams: -1 only where there is no transport clock (clock_on: stopped, REC waiting) or it counts in -- upstream's is
 * -1 on another's clock as well, its place between two ticks not known; ours is the transport's there too (stage 5
 * phase-locks six_to_next to the ticks, one-clock Guideline 1: one source), steered at each tick by ext_steer's share
 * (at most SNAP_Q8 >> A_SHIFT, 32 samples) or a snap's whole error; and the sixteenth to go is counted in six_cur, the
 * tempo it began in (Guidelines 4 and 5), not six_q8's (a tempo change would step the place inside the sixteenth).
 * clock_on means a play has set six_cur, so it is never 0 here. (step_tick: the next sixteenth's) */
float seq_song_six(const seq_t *s, uint32_t round)
{
    float p;
    if (!clock_on(s) || s->count_in)
        return -1.0f;
    p = (float)(s->step_tick % round) - (float)s->six_to_next / (float)s->six_cur;
    return p < 0.0f ? p + (float)round : p;
}

/* the place's increment a frame (ours, beside it): the sixteenth in progress's own, 256 / six_cur, where seq_song_six
 * is a place; else the tempo's (upstream's increment), which follows a tempo turned while stopped and is never 0 --
 * six_cur is not read there (0 before the first PLAY) */
float seq_song_inc(const seq_t *s)
{
    if (!clock_on(s) || s->count_in)
        return seq_tempo(s) * (1.0f / (15.0f * 44100.0f));
    return 256.0f / (float)s->six_cur;
}

/* ticks (24 a sixteenth, PPS) to samples Q8 at the tempo given: T(p) = (p / 24) * six + (p % 24) * six / 24, which is
 * floor(p * six / 24) exactly, so T(b) - T(a) is exact and differences add up. Taken modulo 2^32 it is right while the
 * difference is under 2^32 (under 500 sixteenths at 20 BPM, more than any one gap) */
static uint32_t tick_q8_six(uint32_t six, uint32_t p)
{
    return udiv24(p) * six + umod24(p) * six / 24u;
}

/* T(p) at the tempo in force now: the phrase clock's map, and a period's length in samples */
static uint32_t tick_q8(const seq_t *s, uint32_t p)
{
    return tick_q8_six(six_q8(s), p);
}

/* the transport clock exists: the transport runs and its next sixteenth is known. REC waiting for its first key has
 * none (six_to_next is NEVER: nothing could be timed by it); a stopped transport has none either. A clock in has one: the
 * loop's countdown runs there too (stage 5) */
static int clock_on(const seq_t *s)
{
    return s->playing && s->six_to_next != NEVER;
}

/* samples Q8 from now to the tick position p, signed (past: negative), in the current sixteenth's own tempo (six_cur:
 * six_to_next was counted down in it, so the map must be too, or a tempo change would re-time the sixteenth in
 * progress): six_to_next is the time to the sixteenth six_n. Only while clock_on. Measured from that sixteenth by
 * the signed tick difference, never T(p) - T(24 * six_n): 2^32 ticks is not a multiple of 24, so T is not consistent
 * across a wrap of p (a start from a bar puts a pattern's step 1 just under 2^32: tests/host/seq_test.c
 * t_resync_wrap). Behind it, T(24n - m) - T(24n) is -ceil(m * six / 24), the same value the difference gave */
static int32_t at_tick(const seq_t *s, uint32_t p)
{
    int32_t d = (int32_t)(p - 24u * s->six_n);
    uint32_t m;
    if (d >= 0)
        return (int32_t)(s->six_to_next + tick_q8_six(s->six_cur, (uint32_t)d));
    m = (uint32_t)-d;
    return (int32_t)(s->six_to_next - (udiv24(m) * s->six_cur + (umod24(m) * s->six_cur + 23u) / 24u));
}

/* the last tick at or before now: 24 * six_n less the ticks six_to_next still spans, rounded up. Only while clock_on.
 * It needs six_to_next <= six_cur at six_n == 1, which holds because every start arms the first sixteenth at 0 (no
 * carry into the next): a carry there would wrap the result below 0, and T is not consistent across a wrap of p */
static uint32_t now_tick(const seq_t *s)
{
    return 24u * s->six_n - (s->six_to_next * 24u + s->six_cur - 1u) / s->six_cur;
}

static uint32_t q8_clamp(int32_t v) { return v < 0 ? 0u : (uint32_t)v; }   /* a signed time as a countdown */

/* hit i of n across span (Q8, under 2^28; i up to 7 n): floor(span * i / n), no product over 2^31 */
static uint32_t frac_q8(uint32_t span, uint32_t i, uint32_t n) { return span / n * i + span % n * i / n; }

static uint32_t seq_step_q8_tp(const seq_t *s, const tpat_t *tp)   /* (a step of pattern tp) */
{
    int sc = TP_SC(tp) < NTS ? (int)TP_SC(tp) : TS_1;
    return six_q8(s) * TS_HALVES[sc] / 2u;
}

uint32_t seq_step_q8(const seq_t *s, int trk)
{
    int sc = trk >= 0 && trk < NSEQT ? (int)TP_SC(tpat(s, trk)) : TS_1;
    if (sc >= NTS)
        sc = TS_1;
    return six_q8(s) * TS_HALVES[sc] / 2u;      /* (exact for every scale but h: six_q8 / 2 * 2 ran a 1x track 1/256
                                                 * sample a step ahead of the sixteenth at an odd six_q8, 104 BPM's;
                                                 * h's odd halves fire_step evens out. 20 BPM's x 32: 2.7e8, no
                                                 * overflow) */
}

int seq_bar_step(const seq_t *s) { return s->bar16; }
uint32_t seq_bar_six(const patterns_t *P) { return METER_SIX[meter_of(P->song.meter)]; }
/* the bar in sixteenths, the latched meter's (ours: one meter a sixteenth -- six_tick latches song.meter, which the
 * main loop writes, once a sixteenth and at a start; the tick, the look-ahead and the arithmetic of a sixteenth all
 * read this. The UI's is seq_bar_six, the stored meter) */
static uint32_t bar_now(const seq_t *s) { return METER_SIX[meter_of(s->meter)]; }
static int bar_steps(const seq_t *s, const tpat_t *p)   /* a bar in a sixteenth's steps (another scale: 16, a page's) */
{
    return ts_halves(p) == 2 ? (int)bar_now(s) : 16;
}

/* ----------------------------------------------------------- punch-in --- */
int punch_group_of(const seq_t *s, int trk) { return is_perc(s, trk) ? 0 : 1; }
static int grp_oct(const seq_t *s, int t) { return is_perc(s, t) ? 0 : PX_MEL; }

/* a punch-in effect in force on track t: sequenced ones reach the whole group, held ones the group or
 * the track they are aimed at */
static int fx_on(const seq_t *s, int t, int px)
{
    int bit;
    uint32_t b;
    if (t >= NTRK || !(s->punch_keys | s->punch_seq))
        return 0;
    bit = px + grp_oct(s, t);
    b = 1u << bit;
    if (s->punch_seq & b)
        return 1;
    if (!(s->punch_keys & b))
        return 0;
    return s->punch_tgt[bit] == 0xFF || s->punch_tgt[bit] == t;
}

uint32_t seq_punch_mask(const seq_t *s, int trk)
{
    uint32_t m = 0;
    int px;
    if (trk < 0 || trk >= NTRK || !(s->punch_keys | s->punch_seq))
        return 0;
    for (px = 0; px < NPUNCH; px++)
        if (fx_on(s, trk, px))
            m |= 1u << px;
    return m;
}

static inline int punch_muted(const seq_t *s, int t) { return fx_on(s, t, PX_MUTE); }

/* the sixteenth of the bar a step of track t falls on (its scale), or -1 between sixteenths */
static int step_six(const tpat_t *p, int step)
{
    int h = ts_halves(p) * step;
    return (h & 1) ? -1 : (h >> 1) & 15;
}

/* ------------------------------------------------------------- grooves --- */
static int groove_amount(const tpat_t *tp)
{
    int a = tp->groove;
    return a < -99 ? -99 : a > 99 ? 99 : a;
}

static int groove_roll(seq_t *s, int t, int range)   /* -range .. range */
{
    if (range <= 0)
        return 0;
    return (int)(rng_next(&s->t[t].rng) % (uint32_t)(2 * range + 1)) - range;
}

/* the step's timing offset, Q8: the groove's ticks on its sixteenth scaled by the pattern's amount, plus its nudge */
static int32_t step_off_tp(seq_t *s, int t, const tpat_t *tp, int p, uint32_t L)   /* (pattern tp's step p) */
{
    const step_t *st = pat_st(s->P, tp, p);
    int32_t off = (int32_t)(udiv24(L)) * st->nudge;
    const int h = ts_halves(tp), amt = groove_amount(tp), g = s->groove_type < NGROOVE ? s->groove_type : 0;
    int six, tk;
    if (h == 1)
        off /= 2;                     /* a half-sixteenth step: a full nudge would swallow it */
    if (!amt)
        return off;
    six = (h * p & 1) ? -1 : (h * p >> 1) & 15;
    if (six < 0)
        return off;
    tk = g == GR_STRETCH && six == 12 ? 4 : GROOVE_T[g][six & 7];
    if (GROOVE_RND_T >> g & 1u)
        tk = groove_roll(s, t, tk);
    off += sdiv99((int32_t)(udiv24(six_q8(s)) * (uint32_t)tk * (uint32_t)amt));
    return off;
}
static int32_t step_off(seq_t *s, int t, int p, uint32_t L) { return step_off_tp(s, t, tpat(s, t), p, L); }

static int groove_vel(seq_t *s, int t, int p, int vel)
{
    const tpat_t *tp = tpat(s, t);
    const int amt = groove_amount(tp);
    int six, g, v;
    if (amt) {
        six = step_six(tp, p);
        if (six >= 0) {
            g = s->groove_type < NGROOVE ? s->groove_type : 0;
            v = GROOVE_V[g][six & 7];
            if (GROOVE_RND_V >> g & 1u)
                v = groove_roll(s, t, v);
            vel += sdiv99(v * (amt < 0 ? -amt : amt));
        }
    }
    return vel < 1 ? 1 : vel > 127 ? 127 : vel;
}

/* ------------------------------------------------------------ MIDI notes --- */
/* a note on out on the track's channel, with MIDI OUT on (NOTES and the track's; a MIDI track's always: its notes
 * sound nowhere else), unless a key from MIDI in (or its player) is playing it: s->quiet */
static void midi_off(seq_t *s, int t, int note, const seq_sink_t *o);
static inline int midi_on_wanted(const seq_t *s, int t)
{
    return t < NTRK && !s->quiet &&
           (s->par[t][TP_ENGINE] == EG_MIDI || (s->send_notes && (s->par[t][TP_CHAN] & 1u)));
}
static void midi_on(seq_t *s, int t, int note, int vel, const seq_sink_t *o)
{
    uint32_t *w, b = 1u << (note & 31);
    int ch;
    if (!midi_on_wanted(s, t))
        return;
    ch = tp_midi_ch(s->par[t], t);
    if (ch != s->player[t].sent_ch) {            /* another channel now: what is still on ends on the old one */
        for (int i = 0; i < 128; i++)
            midi_off(s, t, i, o);
        s->player[t].sent_ch = (uint8_t)ch;
    }
    for (int i = 0; i < SEQ_PENDING; i++) {      /* the same note's off pending: it no longer ends the new one */
        seq_off_t *e = &s->t[t].off[i];
        if (e->used && (e->kind == OFF_NOTE || e->kind == OFF_DRUM) && e->note == note)
            e->note = OFF_NO_MIDI;               /* (its off still ends the voice or the hit; no MIDI off from it) */
    }
    w = &s->player[t].sent[note >> 5 & 3];
    if (*w & b)                                  /* still on out there (a key, a step, a ratchet): off first, so a
                                                  * receiver hears two notes and each on has its off */
        midi(o, (uint8_t)(0x80 | ch), (uint8_t)note, 0);
    *w |= b;
    midi(o, (uint8_t)(0x90 | ch), (uint8_t)note, (uint8_t)vel);
}

/* its off: if its on went out (whatever MIDI OUT says now: a receiver never keeps a note hanging) */
static void midi_off(seq_t *s, int t, int note, const seq_sink_t *o)
{
    uint32_t *w, b = 1u << (note & 31);
    if (t >= NTRK)
        return;
    w = &s->player[t].sent[note >> 5 & 3];
    if (*w & b) {
        *w &= ~b;
        midi(o, (uint8_t)(0x80 | s->player[t].sent_ch), (uint8_t)note, 0);
    }
}

/* --------------------------------------------------------- note offs --- */
/* a step's notes end: its off[] entry, OFF_STEPARP (the players' section has it) */
static void step_arp_end(seq_t *s, int t, const seq_sink_t *o);

/* the pending entry with this tag and kind, if there is one (a note's off, the arp's, a step's notes', a step roll's
 * chord's) */
static seq_off_t *find_off(seq_trk_t *tr, uint32_t tag, int kind)
{
    uint32_t m;
    for (m = tr->off_mask; m; m &= m - 1u) {
        seq_off_t *c = &tr->off[__builtin_ctz(m)];
        if (c->tag == tag && c->kind == kind)
            return c;
    }
    return 0;
}

static void fire_off(seq_t *s, int t, seq_off_t *e, const seq_sink_t *o)
{
    e->used = 0;
    s->t[t].off_mask &= (uint16_t)~(1u << (e - s->t[t].off));
    if (e->kind == OFF_ARP && s->player[t].arp_note == e->note + 1)
        s->player[t].arp_note = 0;    /* (the note sounding ends; an older note's entry fired to make room must not
                                       * silence a newer one) */
    switch (e->kind) {
    case OFF_PUNCH:
        s->punch_seq &= ~(1u << e->tag);
        s->punch_live = 1;
        break;
    case OFF_STEPARP:                 /* a step's notes end: its feed goes, and the arp with it if no key is held */
        step_arp_end(s, t, o);
        break;
    case OFF_SROLL:                   /* the step roll's chord ends: nothing sounds at it (each rolled note's off is
                                       * its own entry; this one is the length they are read against) */
        break;
    default:                          /* a note's end (a step's, a ratchet's, a fill's, a player's roll's, the arp's), a
                                       * kit hit's: its MIDI note's too, the one that went out (FIRST NOTE may have moved) */
        if (e->kind != OFF_DRUM) {
            if (o->note_off)
                o->note_off(o->ctx, t, e->tag);
        } else if (o->drum_off)
            o->drum_off(o->ctx, t, (int)(e->tag & 15u));
        if (e->note != OFF_NO_MIDI)
            midi_off(s, t, e->note, o);
        break;
    }
}

static void add_off(seq_t *s, int t, uint32_t tag, int kind, int note, uint32_t at_q8, const seq_sink_t *o)
{
    seq_trk_t *tr = &s->t[t];
    seq_off_t *e = 0, *soon = 0;
    uint32_t m;
    for (m = tr->off_mask; m; m &= m - 1u) {   /* the pending ones (off_mask: their used flags) */
        seq_off_t *c = &tr->off[__builtin_ctz(m)];
        if (c->tag == tag && c->kind == kind) {   /* the same note again: its off moves. A step's with another note by
                                                   * now (its pattern's, the conductor's, a random track's), a hit's
                                                   * after FIRST NOTE moved: the old one's MIDI off here, its entry is the
                                                   * new one's (the voice's off has the tag alone). An arp's tag has the
                                                   * note in it, and the other kinds have none */
            if (c->note != note && c->note != OFF_NO_MIDI)
                midi_off(s, t, c->note, o);
            e = c;
            break;
        }
        if (!soon || c->off_at < soon->off_at)
            soon = c;
    }
    if (!e && (~(uint32_t)tr->off_mask & ((1u << SEQ_PENDING) - 1u)))   /* else the first free one */
        e = &tr->off[__builtin_ctz(~(uint32_t)tr->off_mask)];
    if (!e) {                         /* full: the soonest goes now */
        fire_off(s, t, soon, o);
        e = soon;
    }
    e->off_at = at_q8 < SEQ_DUE ? SEQ_DUE : at_q8;
    e->tag = tag;
    e->kind = (uint8_t)kind;
    e->note = (uint8_t)note;
    e->used = 1;
    tr->off_mask |= (uint16_t)(1u << (e - tr->off));
}

static void cancel_offs(seq_t *s, int t, const seq_sink_t *o)   /* everything pending goes off now */
{
    uint32_t m;
    while ((m = s->t[t].off_mask) != 0u)      /* (lowest first, as they were scanned) */
        fire_off(s, t, &s->t[t].off[__builtin_ctz(m)], o);
}

/* ----------------------------------------------------------- the brain --- */
static int brain_deg(const seq_t *s) { return (int8_t)s->brain_deg; }

static int low_note(const uint8_t *nt, int n)   /* the lowest of n notes (0s skipped), 0 none */
{
    int lo = 0;
    for (int i = 0; i < n; i++)
        if (nt[i] && (!lo || nt[i] < lo))
            lo = nt[i];
    return lo;
}
/* the track the conductor takes its chords from (FOLLOW), -1 none */
static int brain_src(const seq_t *s) { return s->brain_src >= 1 && s->brain_src <= NTRK ? s->brain_src - 1 : -1; }
/* a track follows: routed, and not the track the chords come from (it would move itself) */
static int brain_follows(const seq_t *s, int t) { return t < NTRK && s->par[t][TP_BRAIN] && t != brain_src(s); }

/* ------------------------------------------------------- the chord --- */
/* the active chord is up to SN notes packed in one word, ascending, 0 = none (seq.h brain_chord) */
static int chord_n(uint32_t w)
{
    int n = 0;
    for (int i = 0; i < SN; i++)
        n += (w >> (8 * i) & 0xFFu) != 0u;
    return n;
}
static uint32_t chord_word(const uint8_t *nt, int n)   /* ascending, no duplicates, packed (a write's whole value) */
{
    uint8_t t[SN];
    int m = 0, k = 0;
    uint32_t w = 0;
    for (int i = 0; i < n && m < SN; i++)
        if (nt[i])
            t[m++] = nt[i];
    for (int i = 1; i < m; i++) {
        uint8_t v = t[i];
        int j = i;
        while (j > 0 && t[j - 1] > v)
            t[j] = t[j - 1], j--;
        t[j] = v;
    }
    for (int i = 0; i < m; i++)
        if (!k || t[i] != t[k - 1])
            t[k++] = t[i];
    for (int i = 0; i < k; i++)
        w |= (uint32_t)t[i] << (8 * i);
    return w;
}
/* the chord a single root sets: the root and its third and fifth in the conductor's scale (a diatonic triad) */
static void brain_chord_of_root(seq_t *s, int root)
{
    uint8_t t[3];
    if (root < 1 || root > 127) {
        s->brain_chord = 0;
        return;
    }
    t[0] = (uint8_t)root;
    t[1] = (uint8_t)scale_step(root, s->brain_key, s->brain_scale, 2);
    t[2] = (uint8_t)scale_step(root, s->brain_key, s->brain_scale, 4);
    s->brain_chord = chord_word(t, 3);
}
/* the chord the conductor's own state implies (a scene stores no chord): the triad on its degree */
static void brain_chord_from_deg(seq_t *s)
{
    uint16_t mask = scale_mask(s->brain_scale < NBS ? s->brain_scale : BS_MAJOR);
    int key = s->brain_key % 12, base = note_to_deg(60 + key, key, mask);
    brain_chord_of_root(s, deg_to_note(base + brain_deg(s), key, mask));
}
/* the chord an event sets: 2..SN notes are the chord as played; one note is its diatonic triad */
static void brain_set_chord(seq_t *s, const uint8_t *nt, int n)
{
    int m = 0, root = 0;
    for (int i = 0; i < n && i < SN; i++)
        if (nt[i]) {
            if (!m)
                root = nt[i];
            m++;
        }
    if (!m)
        return;                          /* (a rest keeps the chord it heard: as the degree does) */
    if (m == 1)
        brain_chord_of_root(s, root);
    else
        s->brain_chord = chord_word(nt, n);
}

/* harmony: a note onto the active chord */
static int chord_snap(int note, uint32_t w)          /* the nearest tone, register kept, ties down */
{
    int best = note, bd = 128;
    for (int i = 0; i < SN; i++) {
        int t = (int)(w >> (8 * i) & 0xFFu), c;
        if (!t)
            continue;
        c = note - mod12(note - t);      /* the tone at or under the note */
        for (int k = 0; k < 2; k++, c += 12) {
            int d = c > note ? c - note : note - c;
            if (d < bd || (d == bd && c < best))
                best = c, bd = d;
        }
    }
    return clamp_note(best);
}
static int chord_deg(int note, uint32_t w, int key, int scale)   /* the scale's degree picks a chord tone */
{
    uint16_t mask = scale_mask(scale);
    int n = chord_n(w), len = mask_len(mask), idx, tone;
    if (n < 1)
        return note;
    if (len < 1)
        len = 1;
    idx = note_to_deg(note, key % 12, mask) % len;
    if (idx < 0)
        idx += len;
    tone = (int)(w >> (8 * (idx % n)) & 0xFFu);
    return clamp_note(tone + 12 * fdiv12(note - tone + 6));   /* the octave nearest the note */
}

/* a routed track's note through the brain (steps and live keys alike) */
static int brain_note(const seq_t *s, int t, int note)
{
    int mode = brain_follows(s, t) ? s->par[t][TP_BRAIN] : 0;
    if (!mode)
        return note;
    if (mode >= BM_HARMONY) {
        uint32_t w = s->brain_chord;                  /* (one read: a chord never changes halfway through) */
        if (w)
            return mode == BM_HARMONY ? chord_snap(note, w)
                                      : chord_deg(note, w, s->brain_key, s->brain_scale);
        mode = BM_DIATONIC;                           /* no chord yet: as before harmony */
    }
    return brain_shift(note, s->brain_key, s->brain_scale, brain_deg(s), mode, s->par[AUX_BRAIN][TP_BSNAP] & 1);
}

/* the degree a chord root sets: its distance in scale degrees from the tonic in middle C's octave */
static void brain_set_root(seq_t *s, int root)
{
    uint16_t mask = scale_mask(s->brain_scale < NBS ? s->brain_scale : BS_MAJOR);
    int d = note_to_deg(root, s->brain_key, mask) - note_to_deg(60 + s->brain_key, s->brain_key, mask);
    d = d < -64 ? -64 : d > 63 ? 63 : d;
    s->brain_deg = (uint8_t)(int8_t)d;
}

/* the root note the degree stands for (what pressing it on the conductor's keys sets): brain_set_root undone */
int seq_brain_root(const seq_t *s)
{
    uint16_t mask = scale_mask(s->brain_scale < NBS ? s->brain_scale : BS_MAJOR);
    int key = s->brain_key % 12;
    return deg_to_note(note_to_deg(60 + key, key, mask) + brain_deg(s), key, mask);
}

/* the degree a FOLLOW track's note sets: its place in the scale whatever its octave, the nearer way (in C major a
 * G is 4 down, an F 3 up), so a bass line moves the others as little as a chord would */
static void brain_set_near(seq_t *s, int root)
{
    uint16_t mask = scale_mask(s->brain_scale < NBS ? s->brain_scale : BS_MAJOR);
    int n = mask_len(mask), d = note_to_deg(root, s->brain_key, mask) - note_to_deg(60 + s->brain_key, s->brain_key, mask);
    if (n < 1)
        n = 7;
    d = ((d % n) + n) % n;
    if (d > n / 2)
        d -= n;
    s->brain_deg = (uint8_t)(int8_t)d;
}

/* the lowest SN keys of a held set (bit note), ascending: what a held chord plays */
static int held_notes(const uint32_t *phys, uint8_t *out)
{
    int n = 0;
    for (int w = 0; w < 4 && n < SN; w++)
        for (int i = 0; i < 32 && n < SN; i++)
            if (phys[w] >> i & 1u)
                out[n++] = (uint8_t)(w * 32 + i);
    return n;
}

/* an event that sets the chord from a root or from the notes played: the degree stays the lowest note's */
static void brain_set_root_notes(seq_t *s, const uint8_t *nt, int n)
{
    int lo = low_note(nt, n);
    if (!lo)
        return;
    brain_set_root(s, lo);
    brain_set_chord(s, nt, n);
}
static void brain_set_near_notes(seq_t *s, const uint8_t *nt, int n)
{
    int lo = low_note(nt, n);
    if (!lo)
        return;
    brain_set_near(s, lo);
    brain_set_chord(s, nt, n);
}

/* the BRAIN track's knobs: key / scale taken when they change (a scene may have set the sequencer's own); E1 the
 * FOLLOW track (0 off, 1..8: its notes set the chords), E4 the link track (0 off, 1..8) */
static void brain_follow_par(seq_t *s)
{
    const uint8_t *e = &s->par[AUX_BRAIN][TP_E1];
    const uint8_t e0 = e[0], e1 = e[1], e2 = e[2], e3 = e[3];
    const int src = e0 <= NTRK ? e0 : 0;
    uint16_t route = 0;
    int t;
    s->brain_src = (uint8_t)src;
    s->brain_link = (uint8_t)(e3 <= NTRK ? e3 : 0);
    if (e1 != s->brain_seen[1])
        s->brain_key = (uint8_t)(e1 % 12);
    if (e2 != s->brain_seen[2])
        s->brain_scale = (uint8_t)(e2 < NBS ? e2 : BS_MAJOR);
    if (e1 != s->brain_seen[1] || e2 != s->brain_seen[2] || !s->brain_chord)
        brain_chord_from_deg(s);              /* a key or scale change moves the harmony with it */
    s->brain_seen[0] = e0;
    s->brain_seen[1] = e1;
    s->brain_seen[2] = e2;
    s->brain_seen[3] = e3;
    t = src ? src - 1 : -1;
    for (int k = 0; k < NTRK; k++)
        if (k != t && s->par[k][TP_BRAIN] && s->par[k][TP_ENGINE] != EG_DRUMLINE)
            route |= (uint16_t)(1u << k);
    s->brain_route = route;
}

/* the tonality component on a note (tv = the option 0..9; 0 and 1 are the brain's business, see fire_notes) */
static int tonal(seq_t *s, int t, int note, int tv)
{
    int key = s->brain_key, sc = s->brain_scale < NBS ? s->brain_scale : BS_MAJOR, n;
    uint16_t mask = scale_mask(sc);
    switch (tv) {
    case 2: return note + 12;                                           /* octave up */
    case 3: return in_scale(note + 7, key, mask) ? note + 7 : scale_snap(note + 7, key, sc);   /* fifth up */
    case 4:                                                             /* third up: 4 or 3 by the scale */
        if (in_scale(note + 4, key, mask))
            return note + 4;
        if (in_scale(note + 3, key, mask))
            return note + 3;
        return scale_snap(note + 4, key, sc);
    case 5: return note + 1;
    case 6: return note - 1;
    case 7: case 8: case 9:                                             /* quantize 33 / 66 / 100 % */
        n = tv == 9 ? 100 : tv == 8 ? 66 : 33;
        if ((int)(umod100(rng_next(&s->t[t].rng))) < n)
            return scale_snap(note, key, sc);
        return note;
    default: return note;
    }
}

/* ------------------------------------------------------------- emitting --- */
/* ALL NOTES OFF: every note still on out there ends (a key let go on a track that turned into a kit, an off the key
 * ring dropped: nothing else would end them) */
static void midi_flush(seq_t *s, const seq_sink_t *o)
{
    for (int t = 0; t < NTRK; t++)
        for (int w = 0; w < 4; w++)
            for (int i = 0; s->player[t].sent[w] && i < 32; i++)
                if (s->player[t].sent[w] >> i & 1u)
                    midi_off(s, t, w * 32 + i, o);
}

/* a note of a synth track with a scheduled off; cid: its chord's id (next_cid), on the note-on's tag only -- the off,
 * the ledger and MIDI keep the plain tag (synth.c synth_note_on strips it) */
static void emit_note_id(seq_t *s, int t, int note, int vel, int glide_ms, uint32_t tag, uint8_t cid, uint32_t len_q8,
                         const seq_sink_t *o)
{
    if (o->note_on)
        o->note_on(o->ctx, t, note, vel, glide_ms, tag | (uint32_t)cid << TAG_CID_SHIFT);
    if (midi_on_wanted(s, t))
        midi_on(s, t, note, vel, o);
    add_off(s, t, tag, OFF_NOTE, note, len_q8, o);
}
static void emit_note(seq_t *s, int t, int note, int vel, int glide_ms, uint32_t tag, uint32_t len_q8,
                      const seq_sink_t *o)
{
    emit_note_id(s, t, note, vel, glide_ms, tag, 0, len_q8, o);
}

/* a chord's id: each firing of a step's notes, each live key group (key_in); one counter a track, 0 skipped (it
 * means no chord: synth.c carry pairs only a nonzero id) */
static uint8_t next_cid(seq_trk_t *tr)
{
    if (!++tr->cid)
        tr->cid = 1;
    return tr->cid;
}

/* ---------------------------------------------------------------- random --- */
/* a player setting's place in pl_lock (TP_PLAYER, TP_P1..P4, TP_AP1..AP4, TP_RUP), -1 another parameter */
static int plp_index(int p)
{
    return p >= TP_PLAYER && p <= TP_P4 ? p - TP_PLAYER : p >= TP_AP1 && p <= TP_AP4 ? 5 + p - TP_AP1 : p == TP_RUP ? 9 : -1;
}
/* a player setting of track t: a lock's or a MOD lane's when one sets it (pl_lock), else its knob's */
static int s_pp(const seq_t *s, int t, int p)
{
    const int i = plp_index(p);
    if (t >= 0 && t < NTRK && i >= 0 && (s->pl_lock_trk >> t & 1u)) {
        const uint8_t v = s->pl_lock[t][i];
        if (v != LOCK_NONE)
            return v;
    }
    return s->par[t][p];
}
static int s_player(const seq_t *s, int t) { return s_pp(s, t, TP_PLAYER); }
/* a player's countdowns: keep bit t in pl_pend for players_fire's and seq_until_event's scans */
static inline void pl_mark(seq_t *s, int t)
{
    const player_t *pl = &s->player[t];
    const uint8_t b = (uint8_t)(1u << t);
    if (pl->arp_to_next != NEVER || pl->roll_to_next != NEVER || pl->sroll_to_next != NEVER)
        s->pl_pend |= b;
    else
        s->pl_pend &= (uint8_t)~b;
}
int seq_pl_live(const seq_t *s, int t, int p)
{
    const int i = plp_index(p);
    return t >= 0 && t < NTRK && i >= 0 && s->pl_lock[t][i] != LOCK_NONE ? s->pl_lock[t][i] : -1;
}
/* TP_RUP for player ty (random's octaves up, the arp's hits): a lock's or a MOD lane's, or the knob's when the track's own
 * player is ty (a step locked to the other one: 0) */
static int s_rup(const seq_t *s, int t, int ty)
{
    return s->pl_lock[t][9] != LOCK_NONE || s->par[t][TP_PLAYER] == ty ? s_pp(s, t, TP_RUP) : 0;
}
/* streams of a step's draws: independent numbers from the same seed and step */
enum { ST_NOTE, ST_PITCH, ST_OCT, ST_TIME, ST_TIME2, ST_VEL, ST_VEL2, ST_GATE, ST_GATE2 };
static uint32_t st_hash(uint32_t x)              /* a 32-bit avalanche (splitmix's) */
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
/* the phrase is a function of the seed and the generator step only: a frozen seed repeats exactly */
static uint32_t st_rand(uint32_t seed, uint8_t step, int stream)
{
    return st_hash(seed ^ st_hash((uint32_t)step * 0x9E3779B9u + (uint32_t)stream * 0x85EBCA6Bu));
}
/* a 0..100 chance (the knobs are 0..127: the same reading as PK_PCT's display) */
static int st_pct(int v) { return (v * 100 + 63) / 127; }
/* the pool a random track's pattern picks its pitches from (pattern.h LANE_POOL), cached by lane_epoch */
static uint16_t rand_pool(seq_t *s, int t)
{
    seq_trk_t *tr = &s->t[t];
    int pat = s->ppat[t] < NPATT ? s->ppat[t] : 0;
    if (tr->st_pool_lane != 0xFF && tr->st_pool_epoch == lane_epoch) {
        const lane_t *l = &s->P->lane[tr->st_pool_lane];
        if (l->used && l->param == LANE_POOL && l->trk == t && l->pat == pat)
            return (uint16_t)(l->val[0] | (uint16_t)(l->val[1] & 0x0Fu) << 8);
    }
    {
        int k = lane_find(s->P->lane, t, pat, LANE_POOL, 0);
        tr->st_pool_lane = (uint8_t)(k < 0 ? 0xFF : k);
        tr->st_pool_epoch = lane_epoch;
        return k < 0 ? 0u : lane_pool_get(s->P->lane, t, pat);
    }
}
/* a generator cycle ends: the phrase seeds move on, each at its knob's chance; 0 % keeps them, so it repeats */
static void rand_wrap(seq_t *s, int t)
{
    seq_trk_t *tr = &s->t[t];
    tr->st_cyc = 0;
    tr->st_cycle++;
    if (umod100(st_hash(tr->st_seed_pit + tr->st_cycle * 0x9E3779B9u)) < (uint32_t)st_pct(s_pp(s, t, TP_P2)))
        tr->st_seed_pit = st_hash(tr->st_seed_pit ^ 0xA5A5A5A5u ^ tr->st_cycle);
    if (umod100(st_hash(tr->st_seed_rh + tr->st_cycle * 0x85EBCA6Bu)) < (uint32_t)st_pct(s_pp(s, t, TP_P3)))
        tr->st_seed_rh = st_hash(tr->st_seed_rh ^ 0x5A5A5A5Au ^ tr->st_cycle);
}
/* the generator's step: begin is before the step fires, end after it (rests and mutes move it too) */
static void rand_begin(seq_t *s, int t)
{
    seq_trk_t *tr = &s->t[t];
    int len = s_pp(s, t, TP_AP2);
    if (len < 1) len = 1;
    if (len > NSTEP) len = NSTEP;
    if (tr->st_cyc >= len)                    /* (the length may have been turned down while it played) */
        rand_wrap(s, t);
    tr->st_step = tr->st_cyc;
}
static void rand_end(seq_t *s, int t)
{
    seq_trk_t *tr = &s->t[t];
    int len = s_pp(s, t, TP_AP2);
    if (len < 1) len = 1;
    if (len > NSTEP) len = NSTEP;
    if (++tr->st_cyc >= len)
        rand_wrap(s, t);
}
/* a random step's note: one pitch class from the pool, an octave in the range, the knobs' velocity and gate */
/* a step's note as it plays: its ramp, the step's tonality option tv (0 ignores the progression, 1 transposes only,
 * 2.. the brain then a move by the scale), the octave throw; a written note and a random step's the same way */
static int step_note(seq_t *s, int t, int note, int tv)
{
    const seq_trk_t *tr = &s->t[t];
    if (tr->ramp_deg)
        note = scale_step(note, s->brain_key, s->brain_scale, tr->ramp_deg);
    if (tv == 1)                      /* transpose only: chromatic by the brain's degree (a routed track) */
        note = brain_follows(s, t) ? brain_shift(note, s->brain_key, s->brain_scale, brain_deg(s), 2, 0) : note;
    else if (tv != 0 && brain_follows(s, t))   /* 0 = ignore the progression: this step sits out the brain */
        note = brain_note(s, t, note);
    if (tv >= 2)
        note = tonal(s, t, note, tv);
    if (fx_on(s, t, PX_OCTAVE) && !is_perc(s, t))   /* (a drums group track: the engine's pitch, up) */
        note -= 12;
    return clamp_note(note);
}
static void rand_notes(seq_t *s, int t, const step_t *st, int p, int ratchet, int vel, uint32_t len_q8, int glide,
                       int tv, const seq_sink_t *o)
{
    seq_trk_t *tr = &s->t[t];
    int src = st->note[0] ? st->note[0] : 60, pc = -1, lo, oct, note;
    uint32_t tag;
    if (tr->st_cover) {                       /* a pulse's covered step: the note that fired stays */
        if (!tr->st_last_note)
            return;
        note = tr->st_last_note;
        vel = tr->st_last_vel;
        len_q8 = tr->st_last_len;
    } else {
        uint16_t pool = rand_pool(s, t);
        if (umod100(st_hash(tr->st_seed_rh + (uint32_t)tr->st_step * 0x9E3779B9u)) >= (uint32_t)st_pct(s_pp(s, t, TP_P1))) {
            tr->st_last_note = 0;             /* a rest: a pulse over it stays silent */
            return;
        }
        if (!pool)
            pool = 0x0FFFu;                   /* no pool picked: every pitch class */
        {
            int n = __builtin_popcount(pool & 0x0FFFu);
            uint32_t idx = st_rand(tr->st_seed_pit, tr->st_step, ST_PITCH) % (uint32_t)(n ? n : 1);
            for (int b = 0; b < 12; b++)
                if (pool >> b & 1u) {
                    if (!idx--) {
                        pc = b;
                        break;
                    }
                }
        }
        if (pc < 0)
            pc = src % 12;
        lo = rand_oct_lo(s_pp(s, t, TP_P4));
        oct = (int)(st_rand(tr->st_seed_pit, tr->st_step, ST_OCT) % (uint32_t)(lo + rand_oct_hi(s_rup(s, t, PL_RAND)) + 1)) - lo;
        note = clamp_note((src / 12 + oct) * 12 + pc);   /* the slot's note sets the register (C4 for an implicit one) */
        note = step_note(s, t, note, tv);     /* the step's options, as a written note's */
        if (vel < 1)
            vel = 100;
        if (!len_q8)
            len_q8 = tr->step_q8 / 2u;
        if (umod100(st_rand(tr->st_seed_rh, tr->st_step, ST_VEL)) < (uint32_t)st_pct(s_pp(s, t, TP_AP3))) {
            vel = sdiv100(vel * (int)(50u + st_rand(tr->st_seed_rh, tr->st_step, ST_VEL2) % 101u));
            vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
        }
        if (umod100(st_rand(tr->st_seed_rh, tr->st_step, ST_GATE)) < (uint32_t)st_pct(s_pp(s, t, TP_AP4))) {
            len_q8 = udiv100(len_q8) * (10u + st_rand(tr->st_seed_rh, tr->st_step, ST_GATE2) % 191u);
            if (!len_q8)
                len_q8 = 1;
        }
        if (!len_q8)
            len_q8 = 1;
        tr->st_last_note = (uint8_t)note;     /* a pulse's covered steps repeat these */
        tr->st_last_vel = (uint8_t)vel;
        tr->st_last_len = len_q8;
    }
    tag = TAG_STEP | (uint32_t)(p * 16 + ratchet * 1024);
    emit_note(s, t, note, vel, glide, tag, len_q8, o);
    tr->last_note[0] = (uint8_t)note;
    tr->last_step = (uint8_t)p;
    tr->last_vel = (uint8_t)vel;
    tr->last_glide = (uint8_t)(glide > 255 ? 255 : glide);
    if (!ratchet && t == brain_src(s))
        brain_set_near_notes(s, tr->last_note, 1);   /* a random FOLLOW source still sets the chords */
}

/* a drum hit semi semitones from its key's pitch (a step's note), through the drum punch-in FX (pitch, short, long); len_q8 > 0 schedules its drum_off (the gated and
 * loop play modes end with it; a hit of the same sound under the same tag moves the off), 0 = the key holds it */
/* a kit track's place among the kits (its scene mutes: kmute[kit_slot]), -1 past NKITM */
static int kit_slot(const seq_t *s, int t)
{
    int k = 0;
    for (int i = 0; i < t; i++)
        k += is_drum(s, i);
    return k < NKITM ? k : -1;
}
static int kit_muted(const seq_t *s, int t, int sound)
{
    int k = kit_slot(s, t);
    return k >= 0 && (s->kmute[k] >> sound & 1u);
}
/* (tag: its low four bits clear, for the sound) */
static void emit_drum(seq_t *s, int t, int sound, int vel, int semi, uint32_t tag, uint32_t len_q8, const seq_sink_t *o)
{
    const int note = kit_note0(s->par[t]) + sound;
    if (sound < 0 || sound >= NDRUM)
        return;
    if (tag != TAG_KEY && kit_muted(s, t, sound)) {   /* a kit sound the scene mutes: the pump hears it, nothing sounds */
        if (o->ghost)
            o->ghost(o->ctx, t, sound, vel);
        return;
    }
    if (o->drum)
        o->drum(o->ctx, t, sound, vel, semi + (fx_on(s, t, PX_OCTAVE) ? 12 : 0), fx_on(s, t, PX_CHOP), fx_on(s, t, PX_RING));
    if (midi_on_wanted(s, t)) {       /* the MIDI note: off with the hit's (fire_off), or with its key (kit_key_off) */
        midi_on(s, t, note, vel, o);
        if (tag == TAG_KEY)
            s->heard[sound + 1] = (uint8_t)note;
    }
    if (len_q8)
        add_off(s, t, tag | (uint32_t)sound, OFF_DRUM, note, len_q8, o);
    else if (tag != TAG_KEY)
        midi_off(s, t, note, o);
}

/* the echo loop's velocity */
static int echo_vel(const seq_t *s, int t, int vel)
{
    const seq_trk_t *tr = &s->t[t];
    if (tr->loop_on && fx_on(s, t, PX_ECHO)) {
        vel = vel * tr->echo_gain >> 8;
        if (vel < 1)
            vel = 1;
    }
    return vel;
}

/* live recording put a note on a step that has not played yet (a key just before it): the key sounded it, so that
 * step skips it once */
static void skip_clear(seq_trk_t *tr)
{
    if (tr->skip_pos == 0xFFFF && !tr->skip_kit)
        return;
    for (int i = 0; i < SN; i++)
        tr->skip_note[i] = 0;
    tr->skip_kit = 0;
    tr->skip_pos = 0xFFFF;
}
static int skip_has(const seq_trk_t *tr, int p, int note)
{
    if (tr->skip_pos != p)
        return 0;
    for (int i = 0; i < SN; i++)
        if (tr->skip_note[i] == note)
            return 1;
    return 0;
}
static void skip_add(seq_trk_t *tr, int pos, int note, int kit)
{
    if (tr->skip_pos != pos)
        skip_clear(tr);
    tr->skip_pos = (uint16_t)pos;
    if (kit) {
        tr->skip_kit |= (uint16_t)(1u << (note - 1));
        return;
    }
    for (int i = 0; i < SN; i++)
        if (!tr->skip_note[i] || tr->skip_note[i] == note) {
            tr->skip_note[i] = (uint8_t)note;
            return;
        }
}

/* ------------------------------------------------------------ the step --- */
static uint32_t len_of(uint32_t L, int len)   /* a step's len in samples Q8 (stopping short of overflowing) */
{
    uint32_t q = (uint32_t)step_len_q(len), l4 = L / 4u;
    return l4 && q > 0xF0000000u / l4 ? 0xF0000000u : l4 * q;
}
static void step_arp(seq_t *s, int t, const uint8_t *nt, int n, int vel, uint32_t len_q8, const seq_sink_t *o);
static void step_strum(seq_t *s, int t, const uint8_t *nt, int n, int vel, uint32_t len_q8, uint32_t tag,
                       const seq_sink_t *o);
/* the step's notes (synth) or hits (drums), with the components in tr->act; ratchet = the hit's index */
/* each track's lanes (bit k: lane k used, on that track), made once a seq_advance call (lane_masks_make) instead of
 * every firing track scanning all NLANE (8 tracks firing at once were ~800 lanes looked at, the sequencer's dearest
 * part at a busy step); the lanes change only between calls (the main loop's edits) */
#define LANE_W ((NLANE + 31) / 32)
static uint32_t lane_mask[NSEQT][LANE_W];
static uint16_t eu_any;                       /* (ours) the tracks 1..8 with a Euclid lane (design §3 B) */
static uint16_t vmode_any;                    /* the tracks with a VMODE lane (carry_now's fast path) */
static uint8_t lane_masks_ok, lane_in_call;
static void lane_masks_make(const seq_t *s)
{
    lane_masks_ok = lane_in_call;             /* (kept to the call's end; outside a call made at every use) */
    int k, t;
    eu_any = vmode_any = 0;
    for (t = 0; t < NSEQT; t++)
        for (k = 0; k < LANE_W; k++)
            lane_mask[t][k] = 0;
    for (k = 0; k < NLANE; k++) {
        const lane_t *l = &s->P->lane[k];
        if (l->used && l->trk < NSEQT) {
            lane_mask[l->trk][k >> 5] |= 1u << (k & 31);
            if (l->param == LANE_EUC && l->trk < NTRK)
                eu_any |= (uint16_t)(1u << l->trk);
            if (l->param == TP_VMODE && l->trk < NTRK)
                vmode_any |= (uint16_t)(1u << l->trk);
        }
    }
}
/* the next lane of track t from k on (-1 none) */
static inline int lane_next(int t, int k)
{
    while (k < NLANE) {
        uint32_t m = lane_mask[t][k >> 5] >> (k & 31);
        if (m) {
            k += __builtin_ctz(m);
            return k < NLANE ? k : -1;
        }
        k = (k | 31) + 1;
    }
    return -1;
}
/* a kit's drum lengths (pattern.h LANE_DLEN): the lane of track t's playing pattern holding them, -1 none -- and none
 * while the track weaves (the woven step is the pattern's). One lane a pattern, found once a step (dlen_lane); each
 * drum then reads its byte (drum_pos). (LOOM 3aacb093's drum_at scans the lanes for every drum and every lock: here
 * the scan is the step's once, bounded by the track's lanes, lane_mask) */
static int dlen_lane(const seq_t *s, int t)
{
    if (t >= NTRK || s->t[t].wv_on)
        return -1;
    if (!lane_masks_ok)
        lane_masks_make(s);
    {
        const int ppat = s->ppat[t];
        for (int k = lane_next(t, 0); k >= 0; k = lane_next(t, k + 1)) {
            const lane_t *l = &s->P->lane[k];
            if (l->used && l->param == LANE_DLEN && l->trk == t && l->pat == ppat)
                return k;
        }
    }
    return -1;
}
/* where sound i (0..) of kit track t is, when it has a length of its own in the pattern playing (dk: dlen_lane): its
 * step and (len) how many it has; -1: it goes with the pattern */
static int drum_pos(const seq_t *s, int t, int dk, int i, int *len)
{
    int v, n;
    if (dk < 0 || i < 0 || i >= NDRUM)
        return -1;
    v = s->P->lane[dk].val[i];
    n = v == LOCK_NONE || v > DLEN_MAX ? 0 : drum_len_plays(v, &s->P->pat[t][s->ppat[t] % NPATT]);
    if (n < 1)
        return -1;
    *len = n;
    return (int)(s->t[t].nstep % (uint32_t)n);
}
static int drum_at(const seq_t *s, int t, int i, int *len) { return drum_pos(s, t, dlen_lane(s, t), i, len); }
static uint32_t drum_own(const seq_t *s, int t, int dk)   /* the sounds with a length of their own (bit i: sound i + 1) */
{
    uint32_t m = 0;
    int n;
    for (int i = 0; dk >= 0 && i < NDRUM; i++)
        if (drum_pos(s, t, dk, i, &n) >= 0)
            m |= 1u << i;
    return m;
}
/* the pattern's Euclid (pattern.h LANE_EUC), 0 none: the step's lane, its index kept in eu_k for the step's hits and
 * ratchets (kit_emit: eu_lane_now). (Ours: a track with none in the project skips the scan, eu_any; tracks 9 and 10
 * have none -- a throw's note is an effect id) */
static const lane_t *eu_lane(seq_t *s, int t)
{
    s->t[t].eu_k = 0xFF;
    if (t >= NTRK)
        return 0;
    if (!lane_masks_ok)
        lane_masks_make(s);
    if (!(eu_any >> t & 1u))
        return 0;
    {
        const int ppat = s->ppat[t];
        for (int k = lane_next(t, 0); k >= 0; k = lane_next(t, k + 1)) {
            const lane_t *l = &s->P->lane[k];
            if (l->used && l->param == LANE_EUC && l->trk == t && l->pat == ppat) {
                s->t[t].eu_k = (uint8_t)k;
                return l;
            }
        }
    }
    return 0;
}
/* (ours) the step's Euclid lane again (a hit's velocity, a ratchet's, seam 3's test): none when the step had none
 * (eu_k 0xFF: nothing of the step asks then); eu_k while it is still that lane -- the main loop may clear or reuse
 * a lane between a step and its ratchets -- else found again */
static const lane_t *eu_lane_now(seq_t *s, int t)
{
    const unsigned k = s->t[t].eu_k;
    if (k == 0xFFu)
        return 0;
    if (k < NLANE) {
        const lane_t *l = &s->P->lane[k];
        if (l->used && l->param == LANE_EUC && l->trk == t && l->pat == s->ppat[t])
            return l;
    }
    return eu_lane(s, t);
}
static int eu_v(const lane_t *l, int i) { return l->val[i] == LOCK_NONE ? 0 : l->val[i]; }
/* entry e's hit on step p: by its own length, counted as a drum length is (the steps since the pattern started), else by
 * the step's place in the pattern's loop */
static int eu_on(const seq_t *s, int t, const tpat_t *tp, const lane_t *l, int e, int p)
{
    const int k = eu_v(l, EU_AT(e) + EU_PULSES), own = eu_v(l, EU_AT(e) + EU_LEN);
    const int n = own ? own : tp_len(tp), i = own ? (int)(s->t[t].nstep % (uint32_t)own) : p;
    return k && eu_hit(k, n, eu_v(l, EU_AT(e) + EU_ROT), i);
}
/* step p as it plays with Euclid's hits (tr->eu_st): a kit's sounds added that the step does not have, a synth track's
 * note on a step with none (its velocity Euclid's); else st itself */
static const step_t *eu_at(seq_t *s, int t, const tpat_t *tp, int p, const step_t *st)
{
    seq_trk_t *tr = &s->t[t];
    const lane_t *l = eu_lane(s, t);
    uint32_t m = 0;
    tr->eu_mask = 0;
    if (!l)
        return st;
    if (is_drum(s, t)) {
        for (int i = 0; i < NDRUM; i++)
            if (!kit_has(st, i + 1) && eu_on(s, t, tp, l, i, p))
                m |= 1u << i;
        if (!m)
            return st;
        tr->eu_st = *st;
        for (uint32_t b = m; b; b &= b - 1u)
            kit_toggle(&tr->eu_st, (int)__builtin_ctz(b) + 1);
        tr->eu_mask = (uint16_t)m;
        return &tr->eu_st;
    }
    if (!step_blank(st) || !eu_on(s, t, tp, l, 0, p))
        return st;
    tr->eu_st = STEP_NONE;
    tr->eu_st.note[0] = (uint8_t)(eu_v(l, EU_NOTE) ? eu_v(l, EU_NOTE) : 60);
    tr->eu_st.vel = (uint8_t)(eu_v(l, EU_AT(0) + EU_VEL) ? eu_v(l, EU_AT(0) + EU_VEL) : 100);
    tr->eu_mask = 1u;                 /* (ours) Euclid's note plays on this step: apply_locks returns unlocked lanes */
    return &tr->eu_st;
}
/* carry's tie (and the pending tie, 2026-12-09; the chord moves spec, "The tie on a swung track"): on
 * a carry track the written length decides whether a firing's chord ties into what plays next, however many steps on,
 * not the groove, the nudges or the tempo. The firing's written end is a grid position (tie_end, ticks in pos_tick's
 * frame: its step's position plus its length in whole quarter steps, fire_notes), and each time the track times a later
 * step (step_at: the fire loop's tail, a tempo change, a resync, a restart, the clock) the notes' ends are put against
 * that step's time (to_next: its own groove and nudge, the wrap, a jump, the pattern a bar line or a scene gives). A step
 * before the written end: no sooner than SEQ_DUE after its time (the smallest margin its note-ons always come before: it
 * fires with its countdown under SEQ_DUE, and an off then at SEQ_DUE or more waits for the next call), so the notes live
 * on to the next timing, a note ending later keeping its end. The first at or past it: no later than its time (its off
 * first: what it plays strikes), a note ending sooner keeping its end. Pending until that step fires (fire_step), the
 * track's next firing (fire_notes: the earlier notes keep the end they have), a stop or a reset; a bar line's switch and
 * a restart keep it (the ticks go on). No clock (to_next NEVER): nothing moves. tie: bits 0-3 the firing's slots, bits
 * 4-7 its ratchet hit (their tags, with last_step) */
static int carry_now(const seq_t *s, int t);
static uint32_t step_ticks(const tpat_t *tp);
static __attribute__((noinline)) void tie_apply(seq_t *s, int t)
{
    seq_trk_t *tr = &s->t[t];
    uint32_t to = tr->to_next, tag = TAG_STEP | (uint32_t)(tr->last_step * 16 + (tr->tie >> 4) * 1024), m;
    int strike = (int32_t)(tr->pos_tick - tr->tie_end) >= 0;
    seq_off_t *e;
    if (to == NEVER)
        return;
    if (!strike)
        to += SEQ_DUE;                /* (to is q8_clamp's, under 2^31: no overflow) */
    for (m = tr->tie & 15u; m; m &= m - 1u)
        if ((e = find_off(tr, tag + (uint32_t)__builtin_ctz(m), OFF_NOTE)) && (strike ? e->off_at > to : e->off_at < to))
            e->off_at = to;
}
static void fire_notes(seq_t *s, int t, const step_t *st, int p, uint32_t L, int ratchet, const seq_sink_t *o)
{
    seq_trk_t *tr = &s->t[t];
    const tpat_t *tp = tpat(s, t);
    const uint8_t *act = tr->act;
    int vel = groove_vel(s, t, p, st->vel ? st->vel : 100), i, glide = 0, n = 0, tv = (int)act[SC_TONALITY] - 1;
    const int pl = s_player(s, t);
    uint8_t cid = 0;
    unsigned tie = 0;                 /* (the slots this firing's chord id went on: carry's tie) */
    uint32_t len_q8;
    if (!ratchet)
        tr->tie = 0;                  /* (the step's own: nothing an earlier firing left, a silent step or not) */
    if (act[SC_VELOCITY]) {
        int k = act[SC_VELOCITY] - 1;
        if (k == SC_RANDOM_VAL)
            k = (int)(rng_next(&tr->rng) % 9u);
        vel = SC_VEL[k < 9 ? k : 8];
        if (!vel)
            return;                   /* velocity 0: a silent step */
    }
    vel = echo_vel(s, t, vel);
    if (tr->flam_gap && !ratchet)                 /* a flam's grace: a little over half, short */
        vel = vel * 11 / 20 > 0 ? vel * 11 / 20 : 1;
    if (st->len)
        len_q8 = len_of(L, st->len);
    else
        len_q8 = udiv100(L) * (tp->nlen > 100 ? 100u : tp->nlen);
    if (tr->flam_gap && !ratchet && len_q8 > L / 32u * tr->flam_gap)
        len_q8 = L / 32u * tr->flam_gap;
    if (fx_on(s, t, PX_CHOP))
        len_q8 = L / 4u;
    else if (fx_on(s, t, PX_RING))
        len_q8 = L * 2u;
    if (act[SC_HOLD])
        len_q8 = len_q8 > L * (tr->stall + 1u) ? len_q8 : L * (tr->stall + 1u);
    if (act[SC_MULTIPLY] && tr->ratchets > 1) {
        uint32_t sp = L / tr->ratchets;
        if (len_q8 > sp)
            len_q8 = sp;
    }
    if (act[SC_PORTAMENTO]) {
        int pv = act[SC_PORTAMENTO] - 1;
        if (pv == SC_RANDOM_VAL)
            pv = (int)(rng_next(&tr->rng) % 8u);
        if (pv < 8)                   /* 8 = off */
            glide = (int)((L >> 8) * (uint32_t)(pv * 10 + 10) / 4410u);   /* ms: samples * pct / 100 / 44.1 */
    }
    if (pl % NPL == PL_RAND) {        /* the random player generates the step's note */
        if (!skip_has(tr, p, st->note[0] ? st->note[0] : 60))   /* (a slot just recorded live: played already) */
            rand_notes(s, t, st, p, ratchet, vel, len_q8, glide, tv, o);
        return;
    }
    for (i = 0; i < SN; i++) {
        int note = st->note[i];
        uint32_t tag;
        if (!note || skip_has(tr, p, note))
            continue;
        note = step_note(s, t, note, tv);
        tag = TAG_STEP | (uint32_t)(p * 16 + i + ratchet * 1024);
        if (pl != PL_ARP && pl != PL_STRUM) {   /* (the arp and the strum play the step's notes: below) */
            if (!cid)                 /* this firing's chord: one id (each ratchet hit its own firing) */
                cid = next_cid(tr);
            emit_note_id(s, t, note, vel, glide, tag, cid, len_q8, o);
            tie |= 1u << i;
        }
        tr->last_note[n++] = (uint8_t)note;
    }
    tr->last_step = (uint8_t)p;       /* (before carry's tie: a hit's tags, its step's even when the step's own firing
                                       * was silent) */
    if (tie && carry_now(s, t)) {     /* carry's tie: the written end from the step's grid position (a hold's len_q8 is
                                       * its span at least: the step after it). A ratchet's hit ends by the next step, a
                                       * flam's own hit counts from its step; a hit fires after the next step is timed,
                                       * so it applies now (the step's own firing: at fire_step's step_at) */
        /* (a flam hit's base: off by a resync or scale change between its step's firing and it: rare, that hit only) */
        uint32_t l4 = L / 4u, q = l4 ? (len_q8 + l4 / 2u) / l4 : 4u, sp = step_ticks(tp),
                 base = ratchet ? tr->pos_tick - sp : tr->pos_tick;
        if (q > 4096u)
            q = 4096u;                /* (the ticks' compare in range) */
        tr->tie = (uint8_t)(tie | (unsigned)ratchet << 4);
        tr->tie_end = ratchet && !tr->flam_gap ? tr->pos_tick : base + q * (sp / 4u);
        if (ratchet)
            tie_apply(s, t);
    }
    if (n && !ratchet && t == brain_src(s))   /* the FOLLOW track: its notes set the chord */
        brain_set_near_notes(s, tr->last_note, n);
    if (n && pl == PL_ARP)
        step_arp(s, t, tr->last_note, n, vel, len_q8, o);
    else if (n && pl == PL_STRUM)
        step_strum(s, t, tr->last_note, n, vel, len_q8, TAG_STEP | (uint32_t)(p * 16 + ratchet * 1024), o);
    tr->nlast = (uint8_t)n;
    tr->last_vel = (uint8_t)vel;
    tr->last_glide = (uint8_t)(glide > 255 ? 255 : glide);
}

/* a muted track's step: what it would have hit, to the sink's ghost (the master's pump), nothing sounding */
static void ghost_notes(seq_t *s, int t, const step_t *st, const seq_sink_t *o)
{
    int vel = st->vel ? st->vel : 100, i;   /* (the step's own: a groove's random velocity would draw from the
                                             * track's generator and change what it plays when unmuted) */
    if (!is_drum(s, t)) {
        o->ghost(o->ctx, t, -1, vel);
        return;
    }
    for (i = 1; i <= NDRUM; i++)
        if (kit_has(st, i))
            o->ghost(o->ctx, t, i - 1, vel);
}

/* the aux tracks' steps: brain chords, punch-in bits */
static void fire_aux(seq_t *s, int t, const step_t *st, int p, uint32_t L, const seq_sink_t *o)
{
    const tpat_t *tp = tpat(s, t);
    uint32_t len_q8 = st->len ? len_of(L, st->len) : udiv100(L) * (tp->nlen > 100 ? 100u : tp->nlen);
    int i;
    (void)p;
    if (t == AUX_BRAIN) {             /* the step's notes are the chord; the lowest is its root */
        if (brain_src(s) < 0)
            brain_set_root_notes(s, st->note, SN);
        return;
    }
    for (i = 0; i < SN; i++) {
        int v = (int)st->note[i] - 1;
        if (v < 0)
            continue;
        if (t == AUX_PUNCH && PX_VALID(v)) {
            s->punch_seq |= 1u << v;
            s->punch_live = 1;
            add_off(s, t, (uint32_t)v, OFF_PUNCH, 0, len_q8, o);
        }
    }
}

/* a step's (or a kit hit's) condition c: does it play on this pass? FILL: the change is within a bar;
 * LAST: it comes before the track's pass ends (the steps left in its loop, on its scale) */
static int cond_plays(seq_t *s, int t, int c)
{
    seq_trk_t *tr = &s->t[t];
    uint32_t left = s->to_change;
    if (c > 0 && c < COND_AB) {
        if (umod100(rng_next(&tr->rng)) >= (uint32_t)c)
            return 0;
    } else if (c >= COND_AB && c < COND_AB + COND_NAB) {
        int a, b;
        cond_ab(c - COND_AB, &a, &b);
        if ((int)(tr->pass % (uint32_t)b) != a - 1)
            return 0;
    } else if (c == COND_NFILL) {
        return !left || left > bar_now(s);
    } else if (c >= COND_FILL && c < COND_NFILL) {
        uint32_t span = bar_now(s);
        if (c >= COND_LAST) {
            int f, e;
            pat_loop(tpat(s, t), &f, &e);
            span = ((uint32_t)(tr->pos < e ? e - tr->pos : 1) * tr->grid_h + 1u) / 2u;
        }
        if (!left || left > span)
            return 0;
        if ((c - COND_FILL) & 3)
            return rng_next(&tr->rng) % 100u < 100u - 25u * (uint32_t)((c - COND_FILL) & 3);
    }
    return 1;
}

/* a skip component's verdict for this pass: a cycle of n passes (SK_N 9 = a random length each pass); mode 0
 * plays on the cycle's last pass, 1 skips the last pass and plays the others, 2 plays only the first */
static int skip_plays(seq_t *s, int t, int v)
{
    seq_trk_t *tr = &s->t[t];
    int n = SK_N(v), k;
    n = n >= 9 ? 1 + (int)(rng_next(&tr->rng) % 9u) : n + 1;
    k = (int)(tr->pass % (uint32_t)n);
    switch (SK_MODE(v)) {
    case 1: return k != n - 1;
    case 2: return k == 0;
    default: return k == n - 1;
    }
}

/* the components in force on a fresh step (or a kit hit: c0 / v0, c1 / v1): act[SC_x] = value + 1; the skips are
 * applied here (SC_SKIP_COMP gates the other component), their own verdicts come back as flags */
static void resolve_set(seq_t *s, int t, int c0, int v0, int c1, int v1, uint8_t *act, int *trig_ok, int *lock_ok)
{
    int k, c[2] = {(int)SC_OF(c0), (int)SC_OF(c1)}, v[2] = {v0, v1}, other_ok[2] = {1, 1};
    const int tc[2] = {(int)TC_OF(c0), (int)TC_OF(c1)};
    *trig_ok = *lock_ok = 1;
    for (k = 0; k < NSC; k++)
        act[k] = 0;
    if (tc[0] | tc[1]) {                         /* (a trick's own chance, #75: not this pass, as if it were none) */
        for (k = 0; k < 2; k++)
            if (tc[k] && c[k] && !cond_plays(s, t, s->P->tcond[tc[k] - 1]))
                c[k] = SC_NONE;
    }
    for (k = 0; k < 2; k++) {
        if (c[k] == SC_SKIP)
            *trig_ok &= skip_plays(s, t, v[k]);
        else if (c[k] == SC_SKIP_LOCK)
            *lock_ok &= skip_plays(s, t, v[k]);
        else if (c[k] == SC_SKIP_COMP)
            other_ok[1 - k] &= skip_plays(s, t, v[k]);
    }
    for (k = 0; k < 2; k++)
        if (c[k] > SC_NONE && !sc_is_skip(c[k]) && c[k] < NSC && other_ok[k])
            act[c[k]] = (uint8_t)(v[k] + 1);
}
static void resolve_comps(seq_t *s, int t, const step_t *st, int *trig_ok, int *lock_ok)
{
    resolve_set(s, t, st->comp, st->cval, st->comp2, st->cval2, s->t[t].act, trig_ok, lock_ok);
}

/* ramps and random: the degree offset for this pass. N = 2..6 iterations spread evenly over an octave (values
 * 0..4) or three octaves (5..8) of the brain's scale; the ramp resets after N passes, random picks one of the
 * N positions */
static int ramp_degree(seq_t *s, int t, int cv, int kind)
{
    seq_trk_t *tr = &s->t[t];
    int n, span, i;
    if (cv == SC_RANDOM_VAL)
        cv = (int)(rng_next(&tr->rng) % 9u);
    if (cv > 8)
        cv = 8;
    n = cv % 5 + 2;
    span = mask_len(scale_mask(s->brain_scale < NBS ? s->brain_scale : BS_MAJOR)) * (cv < 5 ? 1 : 3);
    if (kind == SC_RANDOM)
        i = (int)(rng_next(&tr->rng) % (uint32_t)n);
    else
        i = (int)(tr->pass % (uint32_t)n);
    i = i * span / n;
    return kind == SC_RAMP_DOWN ? -i : i;
}

/* ------------------------------------------------------------ the locks --- */
/* the MOD lane holding target (trk, param) now, -1 none (a pattern's lock on it waits) */
static int mod_owner(const seq_t *s, int trk, int param)
{
    uint16_t key = (uint16_t)(trk << 9 | param);
    for (int i = 0; i < s->mod_n; i++)
        if ((s->mod_own >> i & 1u) && s->mod_tgt[i] == key)
            return i;
    return -1;
}
#define RT_MOD 0x80u                  /* lane_rt_t trk: a MOD lane's runtime (the rest its target's track) */
/* a lane's runtime is active (an applied value or a ramp): keep its bit in lrt_on for locks_tick's scan */
static inline void lrt_mark(seq_t *s, int k)
{
    const lane_rt_t *r = &s->lrt[k];
    const uint32_t b = 1u << (k & 31);
    if (r->ramp || r->applied != LOCK_NONE)
        s->lrt_on[k >> 5] |= b;
    else
        s->lrt_on[k >> 5] &= ~b;
}
/* a lock's value to the engine; the player's kept here too (s_player: the sequencer plays it, the engine never sees
 * it): a change lets the old player's notes go (players_follow_par, as KNOB 1 turned) */
static void player_switch(seq_t *s, int t, int ty, const seq_sink_t *o);
static void lock_send(seq_t *s, int t, int param, int v, const seq_sink_t *o)
{
    if (plp_index(param) >= 0) {      /* a player setting: the sequencer's (a new player: the switch at once, before the
                                       * step's notes go through it) */
        if (t >= 0 && t < NTRK) {
            const int i = plp_index(param);
            uint8_t any = 0;
            s->pl_lock[t][i] = (uint8_t)(v == LOCK_NONE || (param == TP_PLAYER && v >= NPL) ? LOCK_NONE : (unsigned)v);
            for (int k = 0; k < (int)sizeof s->pl_lock[0]; k++)
                any |= s->pl_lock[t][k] != LOCK_NONE;
            if (any)
                s->pl_lock_trk |= (uint8_t)(1u << t);
            else
                s->pl_lock_trk &= (uint8_t)~(1u << t);
            if (param == TP_PLAYER && s_player(s, t) != s->player[t].type_seen)
                player_switch(s, t, s_player(s, t), o);
        }
        return;
    }
    if (o->lock)
        o->lock(o->ctx, t, param, v);
}
static void lock_put(seq_t *s, int t, const lane_t *l, lane_rt_t *r, int v, const seq_sink_t *o)
{
    if (r->applied == v)
        return;
    r->applied = (uint8_t)v;
    lrt_mark(s, (int)(r - s->lrt));
    if (l->trk >= LANE_MOD)           /* a MOD lane: its target's */
        t = l->trk - (int)LANE_MOD;
    else if (s->mod_own && mod_owner(s, t, l->param) >= 0)
        return;                       /* (a MOD lane holds it: the value waits in applied till it lets go) */
    lock_send(s, t, l->param, v, o);
}

/* a lane that is gone (cleared, or its slot reused) still had a value on the engine: send it back to the knob */
static void lane_forget(seq_t *s, lane_rt_t *r, const seq_sink_t *o)
{
    int t = r->trk & ~RT_MOD;
    r->ramp = 0;
    if (r->applied != LOCK_NONE) {
        r->applied = LOCK_NONE;
        if ((r->trk & RT_MOD) || !s->mod_own || mod_owner(s, t, r->param) < 0)
            lock_send(s, t, r->param, LOCK_NONE, o);
    }
    lrt_mark(s, (int)(r - s->lrt));
}

/* the record's track for lane l: a MOD lane's RT_MOD | its target's, a lock's its track's */
static uint8_t lane_rt_trk(const lane_t *l) { return (uint8_t)(lane_is_mod(l) ? RT_MOD | lane_mod_tgt(l) : l->trk); }
/* r's lane is gone: cleared, or its slot reused. (ours, S30) the record answers for the lane only while its target is
 * the lane's too: a load brings another project's pool, whose lane can take the slot with the same generation (each
 * project allocated it once), and the stop's release let go of that lane's knob, leaving the old target at the old
 * project's value (upstream compares the generation alone; tests/scenarios/loadlanes.xy) */
static int lane_gone(const lane_t *l, const lane_rt_t *r)
{
    return !l->used || r->gen != l->gen || r->trk != lane_rt_trk(l) || r->param != l->param;
}

/* l's lane for step q's page (the same track, pattern and parameter; l itself on its own page): its index, -1 none */
static int lane_sib(const seq_t *s, int t, const lane_t *l, int q)
{
    for (int k = lane_next(t, 0); k >= 0; k = lane_next(t, k + 1)) {
        const lane_t *o = &s->P->lane[k];
        if (lane_on(o, q) && o->trk == l->trk && o->pat == l->pat && o->param == l->param)
            return k;
    }
    return -1;
}
/* the step lane l is at: a drum's own (dk: dlen_lane), else the pattern's p (len: the steps it goes round) */
static int lock_step(const seq_t *s, int t, int dk, const lane_t *l, int p, int *len)
{
    const int q = drum_pos(s, t, dk, tp_dkey(l->param), len);
    return q < 0 ? p : q;
}
static void apply_locks(seq_t *s, int t, int p0, uint32_t L, const seq_sink_t *o)
{
    const tpat_t *tp = tpat(s, t);
    const int ppat = s->ppat[t];
    int k, p, len, nramp = 0;
    const int len0 = pat_len(tp);
    const int dk = is_drum(s, t) ? dlen_lane(s, t) : -1;   /* (a key's locks go with its drum's own length) */
    if (!lane_masks_ok)
        lane_masks_make(s);
    {
        uint32_t any = 0;
        for (int wi = 0; wi < LANE_W; wi++)
            any |= lane_mask[t][wi];
        if (!any)
            return;
    }
    for (k = lane_next(t, 0); k >= 0; k = lane_next(t, k + 1)) {   /* a new page: what another page's lane holds (a lock,
                                                      * a ramp) goes to this page's lane of the same parameter, first */
        const lane_t *l = &s->P->lane[k];
        lane_rt_t *r = &s->lrt[k], *n;
        int j;
        len = len0;
        p = dk < 0 ? p0 : lock_step(s, t, dk, l, p0, &len);
        if (!l->used || l->trk != t || l->pat != ppat || lane_on(l, p) || lane_gone(l, r) ||
            (r->applied == LOCK_NONE && !r->ramp) || lane_is_note(l->param) || (j = lane_sib(s, t, l, p)) < 0)
            continue;
        n = &s->lrt[j];
        if (lane_gone(&s->P->lane[j], n)) {   /* (as the loop below would: a fresh runtime) */
            lane_forget(s, n, o);
            n->gen = s->P->lane[j].gen;
            n->trk = l->trk;
            n->param = l->param;
        }
        n->applied = r->applied, n->ramp = r->ramp, n->from = r->from, n->to = r->to;
        n->len = r->len, n->hold = r->hold, n->age = r->age;
        r->applied = LOCK_NONE, r->ramp = 0;
        lrt_mark(s, j);
        lrt_mark(s, k);
    }
    for (k = lane_next(t, 0); k >= 0; k = lane_next(t, k + 1)) {   /* (the track's lanes: lane_mask) */
        const lane_t *l = &s->P->lane[k];
        lane_rt_t *r = &s->lrt[k];
        int v, q, d;
        if (!l->used || l->trk != t)
            continue;
        len = len0;
        p = dk < 0 ? p0 : lock_step(s, t, dk, l, p0, &len);
        if (lane_gone(l, r)) {        /* (S30: its target too) */
            lane_forget(s, r, o);     /* the slot was reused: the old lane's value goes back to the knob */
            r->gen = l->gen;
            r->trk = l->trk;
            r->param = l->param;
        }
        if (lane_is_note(l->param))
            continue;                 /* (a drum step's note and its sounds' velocities: fire_notes reads them) */
        if (l->pat != ppat) {         /* another pattern's lane: the knob has it */
            lock_put(s, t, l, r, LOCK_NONE, o);
            r->ramp = 0;
            lrt_mark(s, k);
            continue;
        }
        v = lane_on(l, p) ? l->val[LV(p)] : LOCK_NONE;   /* (another page's lane: none here, as an unlocked step) */
        if (v == LOCK_NONE) {
            if (!tp->shape && (!step_blank(pat_st(s->P, tp, p)) || s->t[t].eu_mask))
                lock_put(s, t, l, r, LOCK_NONE, o);   /* a step that plays, unlocked: the knob's value (ours: or
                                                       * Euclid plays here; LOOM keeps the last step's lock) */
            continue;                 /* (shape: holds, or keeps ramping toward the next lock) */
        }
        r->ramp = 0;
        lock_put(s, t, l, r, v, o);
        lrt_mark(s, k);
        if (!tp->shape || nramp >= RAMP_MAX)
            continue;
        {
            int sib[NQUART], w = LOCK_NONE;          /* (the lanes of the pattern's pages, found once) */
            for (int g = 0; g < NQUART; g++)
                sib[g] = g == lane_page(l) ? k : g * PAGE_STEPS < len ? lane_sib(s, t, l, g * PAGE_STEPS) : -1;
            for (d = 1; d < len; d++) {   /* the next locked step */
                q = (p + d) % len;
                if (sib[q / PAGE_STEPS] >= 0 && (w = s->P->lane[sib[q / PAGE_STEPS]].val[LV(q)]) != LOCK_NONE)
                    break;
            }
            if (d >= len || w == v)
                continue;
            q = w;                    /* (its value) */
        }
        r->from = (uint8_t)v;
        r->to = (uint8_t)q;
        r->len = (L >> 8) * (uint32_t)d;
        r->hold = udiv100(r->len) * (100u - (tp->shape > 100 ? 100u : tp->shape));
        r->age = 0;
        r->ramp = 1;
        lrt_mark(s, k);
        nramp++;
    }
}

/* the lock ramps, a pattern's (shape) and a MOD lane's glide (RT_MOD): once a block, at its start (k 0: engine.c's
 * first call, or the look-ahead's), never cutting the block. Their targets glide between. (They cut the render's stretches at SY_CHUNK until landing 3, four a block: LOOM 072cca2) */
/* a ramping lane's value now, at a stretch's start (its place moves in locks_tick) */
static __attribute__((noinline)) void lock_ramp(seq_t *s, const lane_t *l, lane_rt_t *r, int i, const seq_sink_t *o)
{
    if (r->age >= r->len) {
        lock_put(s, l->trk, l, r, r->to, o);
        r->ramp = 0;
        lrt_mark(s, i);
    } else if (r->age > r->hold && r->len > r->hold) {
        int num = (int)((r->age - r->hold) >> 4), den = (int)((r->len - r->hold) >> 4);   /* samples >> 4: the product stays in an int */
        const int sh = lane_is_mod(l) ? lane_shape(l) : LS_LINEAR;
        int v;
        if (den < 1)
            den = 1;
        if (sh <= LS_LINEAR)
            v = (int)r->from + ((int)r->to - (int)r->from) * num / den;
        else                          /* a MOD lane's curve over the time left (lane_curve) */
            v = (int)r->from + (int)((float)((int)r->to - (int)r->from) * lane_curve(sh, (float)num / (float)den));
        lock_put(s, l->trk, l, r, v, o);
    }
}
static void locks_tick(seq_t *s, uint32_t k, const seq_sink_t *o)
{
    int w;
    for (w = 0; w < (NLANE + 31) / 32; w++) {
        uint32_t m = s->lrt_on[w];
        while (m) {
            const int i = w * 32 + __builtin_ctz(m);
            lane_rt_t *r = &s->lrt[i];
            const lane_t *l;
            m &= m - 1u;
            l = &s->P->lane[i];
            if (lane_gone(l, r)) {
                lane_forget(s, r, o);
                continue;
            }
            if (!r->ramp)
                continue;
            r->age += k;
            if (!k)
                lock_ramp(s, l, r, i, o);
        }
    }
}

static void locks_release(seq_t *s, const seq_sink_t *o)
{
    int i;
    for (i = 0; i < NLANE; i++) {
        lane_rt_t *r = &s->lrt[i];
        const lane_t *l = &s->P->lane[i];
        if (!lane_gone(l, r)) {
            r->ramp = 0;
            lock_put(s, l->trk, l, r, LOCK_NONE, o);
            lrt_mark(s, i);
        } else
            lane_forget(s, r, o);
    }
}

/* ------------------------------------------------------- the MOD track --- */
static uint32_t adv_k;                /* seq_advance's stretch (samples): a glide starting at its end counts from there */
/* (seq.h seq_mod_hand, pattern.h AUX_MOD) its lanes are pool lanes on the MOD pattern the scene picks; mod_tick steps
 * them on the sixteenths, mod_step applies a step, locks_tick runs their glides with the locks' ramps */
static int mod_active(const seq_t *s, int k)       /* lane k's place among the lanes playing, -1 none */
{
    for (int i = 0; i < s->mod_n; i++)
        if (s->mod_lane[i] == k)
            return i;
    return -1;
}
/* what the pattern's own lanes hold on target (trk, param) now (a lock in force, waiting while a MOD lane holds it),
 * LOCK_NONE: the knob's */
static int mod_under(const seq_t *s, int trk, int param)
{
    if (trk >= NSEQT)
        return LOCK_NONE;
    for (int k = 0; k < NLANE; k++) {
        const lane_t *l = &s->P->lane[k];
        if (l->trk == trk && l->param == param && !lane_gone(l, &s->lrt[k]) && s->lrt[k].applied != LOCK_NONE)
            return s->lrt[k].applied;
    }
    return LOCK_NONE;
}
/* track t plays its step in carry: the voice mode as the synth will have it -- a MOD lane holding it, else the pattern's
 * lock in force, else the knob (mod_now's order; the track's own lanes through lane_mask, as mod_under reads them). A
 * MIDI track's carry plays as poly: not one */
static int carry_now(const seq_t *s, int t)
{
    int v = LOCK_NONE, i, k;
    if (s->par[t][TP_ENGINE] == EG_MIDI)
        return 0;
    if (!lane_masks_ok)
        lane_masks_make(s);
    if (!s->mod_own && !(vmode_any >> t & 1u))
        return s->par[t][TP_VMODE] == VM_CARRY;   /* no lane can hold it: the knob's */
    if (s->mod_own && (i = mod_owner(s, t, TP_VMODE)) >= 0)
        v = s->lrt[s->mod_lane[i]].applied;
    if (v == LOCK_NONE) {
        for (k = lane_next(t, 0); k >= 0 && v == LOCK_NONE; k = lane_next(t, k + 1))
            if (s->P->lane[k].param == TP_VMODE && !lane_gone(&s->P->lane[k], &s->lrt[k]))
                v = s->lrt[k].applied;
    }
    return (v == LOCK_NONE ? s->par[t][TP_VMODE] : v) == VM_CARRY;
}
/* lane i lets go of its target (a hand on its knob, a mute, "-", a pattern without it, the lane gone): the pattern's
 * lock in force, or the knob's value, back (the target glides there: its own slew) */
static void mod_let_go(seq_t *s, int i, const seq_sink_t *o)
{
    lane_rt_t *r = &s->lrt[s->mod_lane[i]];
    int trk = s->mod_tgt[i] >> 9, param = s->mod_tgt[i] & 511, u;
    s->mod_own &= (uint8_t)~(1u << i);
    r->ramp = 0;
    u = mod_under(s, trk, param);
    if (r->applied != LOCK_NONE || u != LOCK_NONE) {
        r->applied = LOCK_NONE;
        lock_send(s, trk, param, u, o);
    }
    lrt_mark(s, (int)(r - s->lrt));
}
/* the value lane i's target has now: the lane's own, the pattern's lock in force, the knob's */
static int mod_now(const seq_t *s, int i)
{
    const lane_rt_t *r = &s->lrt[s->mod_lane[i]];
    int trk = s->mod_tgt[i] >> 9, param = s->mod_tgt[i] & 511, u;
    if (r->applied != LOCK_NONE)
        return r->applied;
    if ((u = mod_under(s, trk, param)) != LOCK_NONE)
        return u;
    if (trk == MODT_MST)
        return s->mst && param < 32 ? s->mst[param] : 64;
    return trk < NALLTRK && param < NTP ? s->par[trk][param] : 0;
}
int seq_mod_value(const seq_t *s, int trk, int param)
{
    int i = mod_owner(s, trk, param);
    return i < 0 || s->lrt[s->mod_lane[i]].applied == LOCK_NONE ? -1 : s->lrt[s->mod_lane[i]].applied;
}
/* the lanes of MOD pattern np (-1 none) read: the ones staying keep their state; the others let go, unless a lane of
 * the new pattern has the same target: that one carries on from the value (it holds it till its own values) */
static void mod_read(seq_t *s, int np, const seq_sink_t *o)
{
    uint8_t ix[NMODL], own = 0, held = 0;
    uint16_t tg[NMODL];
    int n = np >= 0 && np < NPATT ? mod_lanes(s->P->lane, np, ix) : 0, i, j, k;
    for (j = 0; j < n; j++)
        tg[j] = (uint16_t)(lane_mod_tgt(&s->P->lane[ix[j]]) << 9 | s->P->lane[ix[j]].param);
    for (i = 0; i < s->mod_n; i++) {
        for (j = 0; j < n && ix[j] != s->mod_lane[i]; j++)
            ;
        if (j < n) {
            own |= (uint8_t)((s->mod_own >> i & 1u) << j);
            held |= (uint8_t)((s->mod_held >> i & 1u) << j);
            continue;
        }
        for (j = 0; j < n && tg[j] != s->mod_tgt[i]; j++)
            ;
        if (j == n && (s->mod_own >> i & 1u))
            mod_let_go(s, i, o);
    }
    for (j = 0; j < n; j++) {
        const lane_t *l = &s->P->lane[ix[j]];
        lane_rt_t *r = &s->lrt[ix[j]];
        if (lane_gone(l, r)) {
            lane_forget(s, r, o);     /* (the slot's last use let go) */
            r->gen = l->gen;
            r->trk = (uint8_t)(RT_MOD | lane_mod_tgt(l));
            r->param = l->param;
        }
        for (k = 0; k < NLANE; k++) {  /* another MOD lane's value on the target: this one's now (it carries on) */
            lane_rt_t *q = &s->lrt[k];
            if (k != ix[j] && (q->trk & RT_MOD) && q->applied != LOCK_NONE &&
                ((q->trk & ~RT_MOD) << 9 | q->param) == tg[j]) {
                if (r->applied == LOCK_NONE)
                    r->applied = q->applied;
                q->applied = LOCK_NONE;
                q->ramp = 0;
                lrt_mark(s, k);
                lrt_mark(s, ix[j]);
                own |= (uint8_t)(1u << j);
            }
        }
    }
    for (j = 0; j < n; j++) {
        s->mod_lane[j] = ix[j];
        s->mod_tgt[j] = tg[j];
    }
    s->mod_n = (uint8_t)n;
    s->mod_own = own;
    s->mod_held = held;
    s->mod_pat = (uint8_t)(np >= 0 && np < NPATT ? np : 0xFF);
    s->mod_epoch = lane_epoch;
}
/* lane i from where the pattern is (its step mod_pos, el samples into it): its last value at or before the step (pv)
 * and its next (q). A glide with a next value ramps from the value now (at a value's own step, from it) to the next
 * over the time left; a step lane, or a glide past its last value, sets the last; before the first a glide ramps from
 * where the target is, a step lane lets go (none: the knob's). Its ramp's value is sent once a block (locks_tick) */
static void mod_plan(seq_t *s, int i, uint32_t el, const seq_sink_t *o)
{
    const modpat_t *mp = &s->P->mod[s->mod_pat % NPATT];
    const int p = s->mod_pos, len = md_len(mp) > MOD_STEPS ? MOD_STEPS : md_len(mp), k = s->mod_lane[i];
    const lane_t *l = &s->P->lane[k];
    lane_rt_t *r = &s->lrt[k];
    uint32_t L = (six_q8(s) >> 8) * (uint32_t)mod_scale_six(mp->scale), left;   /* a step, samples */
    int pv, q, gl, v, sib[NQUART];
    if (lane_gone(l, r) || p >= len)
        return;
    for (int g = 0; g < NQUART; g++)                /* (its pages' lanes: the first is l) */
        sib[g] = g * PAGE_STEPS < len ? mod_lane_pg(s->P->lane, k, g * PAGE_STEPS) : -1;
#define MV(x) (sib[(x) / PAGE_STEPS] < 0 ? LOCK_NONE : s->P->lane[sib[(x) / PAGE_STEPS]].val[LV(x)])
    for (pv = p; pv >= 0 && MV(pv) == LOCK_NONE; pv--)
        ;
    for (q = p + 1; q < len && MV(q) == LOCK_NONE; q++)   /* its next value in this pass */
        ;
    gl = lane_glide(l) && q < len;
    if (pv < 0 && !gl) {              /* (a step lane before its first value) */
        if (s->mod_own >> i & 1u)
            mod_let_go(s, i, o);
        return;
    }
    v = gl && (pv < p || el) ? mod_now(s, i) : MV(pv);
    if (!(s->mod_own >> i & 1u)) {
        s->mod_own |= (uint8_t)(1u << i);   /* (it holds it from here: sent, whatever was there) */
        r->applied = LOCK_NONE;
        lrt_mark(s, k);
    }
    r->ramp = 0;
    lock_put(s, l->trk, l, r, v, o);
    lrt_mark(s, k);
    left = L * (uint32_t)(q - p);
    left = left > el + 1u ? left - el : 1u;
    if (!gl || MV(q) == v)
        return;
    r->from = (uint8_t)v;
    r->to = (uint8_t)MV(q);
#undef MV
    r->len = left;
    r->hold = 0;
    r->age = 0u - adv_k;              /* (locks_tick adds this call's stretch, which ended here: from 0) */
    r->ramp = 1;
    lrt_mark(s, k);
}
/* the step mod_pos begins: each lane with a value there (it takes its target back from a hand), and at step 1 a glide
 * to its first value from where the target is */
static void mod_step(seq_t *s, const seq_sink_t *o)
{
    for (int i = 0; i < s->mod_n; i++) {
        const lane_t *l = &s->P->lane[s->mod_lane[i]];
        if (mod_val_at(s->P->lane, s->mod_lane[i], s->mod_pos) != LOCK_NONE)
            s->mod_held &= (uint8_t)~(1u << i);
        else if (s->mod_pos || !lane_glide(l) || (s->mod_held >> i & 1u))
            continue;
        mod_plan(s, i, 0, o);
    }
}
static int mod_want(const seq_t *s, int sc)          /* scene sc's MOD pattern, -1 none */
{
    int w = (int)s->P->scene_mod[sc % NSCENE] - 1;
    return w >= NPATT ? -1 : w;
}
static int mod_cur(const seq_t *s) { return s->mod_pat < NPATT ? s->mod_pat : -1; }
/* a sixteenth (six_tick; line: a bar line): a restart (a start, a scene with another MOD pattern) or the scene's MOD
 * pattern picked anew at the bar line from step 1, else the next step when the step's sixteenths are done */
static void mod_tick(seq_t *s, int line, const seq_sink_t *o)
{
    int want = mod_want(s, s->scene), len;
    if (s->mod_new || (line && want != mod_cur(s))) {
        s->mod_new = 0;
        mod_read(s, want, o);
        s->mod_pos = 0;
        s->mod_six = 0;
    } else {
        if (s->mod_pat >= NPATT)
            return;
        if (++s->mod_six < mod_scale_six(s->P->mod[s->mod_pat].scale))
            return;
        s->mod_six = 0;
        s->mod_pos++;
    }
    if (s->mod_pat >= NPATT)
        return;
    len = md_len(&s->P->mod[s->mod_pat]);
    if (s->mod_pos >= (len < 1 ? 1 : len > MOD_STEPS ? MOD_STEPS : len))
        s->mod_pos = 0;
    if (!(s->mute >> MOD_BIT & 1u))
        mod_step(s, o);
}
/* each call (seq_advance, after the steps): lanes added or removed read again; the mute lets go (reverting), its end
 * and an edit (seq.h mod_edit) plan the lanes again from where the pattern is */
/* mod_update's work, when there is any (m: MOD muted) */
static __attribute__((noinline)) void mod_work(seq_t *s, int m, const seq_sink_t *o)
{
    int i;
    if (s->mod_pat < NPATT && s->mod_epoch != lane_epoch) {   /* (lanes added or removed) */
        mod_read(s, s->mod_pat, o);
        s->mod_edit = 1;
    }
    if (m) {
        for (i = 0; i < s->mod_n; i++)
            if (s->mod_own >> i & 1u)
                mod_let_go(s, i, o);
    } else if (s->mod_muted)
        s->mod_edit = 1;
    s->mod_muted = (uint8_t)m;
    if (s->mod_edit && !m && s->playing && !s->mod_new && s->mod_pat < NPATT) {
        uint32_t six = six_q8(s) >> 8, to = s->six_to_next >> 8,
                 el = (uint32_t)s->mod_six * six + (to < six ? six - to : 0);
        for (i = 0; i < s->mod_n; i++)
            if (!(s->mod_held >> i & 1u))
                mod_plan(s, i, el, o);
    }
    s->mod_edit = 0;
}
static void mod_update(seq_t *s, const seq_sink_t *o)
{
    const int m = s->mute >> MOD_BIT & 1u;
    if (s->mod_edit || s->mod_muted || m || (s->mod_pat >= NPATT ? s->mod_n != 0 : s->mod_epoch != lane_epoch))
        mod_work(s, m, o);            /* (else nothing to read, let go or plan) */
}
/* the knobs turned by hand (seq_mod_hand): a lane playing lets go until its next value; a lane not playing lets go */
static void mod_hands(seq_t *s, const seq_sink_t *o)
{
    for (int h = 0; h < s->mod_hn; h++)
        for (int k = 0; k < NLANE; k++) {
            lane_rt_t *r = &s->lrt[k];
            int i, trk = r->trk & ~RT_MOD;
            if (!(r->trk & RT_MOD) || (trk << 9 | r->param) != s->mod_hq[h])
                continue;
            if ((i = mod_active(s, k)) >= 0) {
                s->mod_held |= (uint8_t)(1u << i);
                mod_let_go(s, i, o);
            } else if (r->applied != LOCK_NONE) {
                r->applied = LOCK_NONE;
                r->ramp = 0;
                lrt_mark(s, k);
                lock_send(s, trk, r->param, mod_under(s, trk, r->param), o);
            }
        }
    s->mod_hn = 0;
}
/* (ours, S29: seq.h) only a lane still in the pool as the one read: the UI drops lanes (a sound change's, a load's)
 * before the C_ALL the drain sends this from, and mod_read sees it only in the block's seq_advance after -- a lane
 * cleared, or its slot reused (a load's lane can have the same generation), is not sent again (final review N1) */
void seq_mod_resend(seq_t *s, int trk, int param, const seq_sink_t *o)
{
    for (int i = 0; i < s->mod_n; i++) {
        const int k = s->mod_lane[i], p = s->mod_tgt[i] & 511;
        const lane_t *l = &s->P->lane[k];
        const lane_rt_t *r = &s->lrt[k];
        if ((s->mod_own >> i & 1u) && s->mod_tgt[i] >> 9 == trk && (param < 0 || p == param) &&
            r->applied != LOCK_NONE && !lane_gone(l, r) && r->trk == (RT_MOD | trk) && r->param == p)
            lock_send(s, trk, p, r->applied, o);   /* (ours, S29: as every lock's way out; the player's stays in the sequencer) */
    }
}
void seq_mod_hand(seq_t *s, int trk, int param)
{
    uint16_t key = (uint16_t)(trk << 9 | param);
    for (int i = 0; i < s->mod_hn; i++)
        if (s->mod_hq[i] == key)
            return;
    if (s->mod_hn < 4)
        s->mod_hq[s->mod_hn++] = key;
}

/* ------------------------------------------------------------- the bend --- */
static void bend_start(seq_t *s, int t, int sh, uint32_t L)
{
    seq_trk_t *tr = &s->t[t];
    tr->bend_amp = 200;
    if (sh == 8)
        sh = (int)(rng_next(&tr->rng) % 8u);
    else if (sh >= 9) {
        sh = 0;
        tr->bend_amp = (int16_t)((int)(rng_next(&tr->rng) % 401u) - 200);
    }
    tr->bend_shape = (uint8_t)sh;
    tr->bend_t = 0;
    tr->bend_len = L >> 8;
    tr->bend_on = 1;
    s->bend_mask |= (uint16_t)(1u << t);
}

static int bend_cents(const seq_trk_t *tr)
{
    uint32_t x = tr->bend_len ? tr->bend_t * 256u / tr->bend_len : 255u;
    int tri, amp = tr->bend_amp, c = 0;
    if (x > 255u)
        x = 255u;
    tri = x < 128u ? (int)x * 2 : (int)(255u - x) * 2;
    switch (tr->bend_shape) {
    case 0: c = -amp * tri / 256; break;                      /* down-up */
    case 1: c = amp * tri / 256; break;                       /* up-down */
    case 2: c = -amp * (tri * tri / 256) / 256; break;        /* bump down */
    case 3: c = amp * (tri * tri / 256) / 256; break;         /* bump up */
    case 4: c = amp * SIN32[(x * 3u >> 3) & 31u] * (int)x / (127 * 256); break;            /* spring out */
    case 5: c = amp * SIN32[(x * 3u >> 3) & 31u] * (int)(255u - x) / (127 * 256); break;   /* spring in */
    case 6: c = -amp * (int)x / 256; break;                   /* fade down */
    default: c = amp * (int)x / 256; break;                   /* fade up */
    }
    return c;
}

static void bend_tick(seq_t *s, int t, uint32_t k, const seq_sink_t *o)
{
    seq_trk_t *tr = &s->t[t];
    int c;
    if (!tr->bend_on)
        return;
    tr->bend_t += k;
    if (tr->bend_t >= tr->bend_len) {
        tr->bend_on = 0;
        s->bend_mask &= (uint16_t)~(1u << t);
        c = 0;
    } else
        c = bend_cents(tr);
    if (c != tr->bend_last || !tr->bend_last_set) {
        tr->bend_last = (int16_t)c;
        tr->bend_last_set = 1;
        if (o->bend)
            o->bend(o->ctx, t, c);
    }
}

/* ------------------------------------------------------------ the bar --- */
/* scene k's patterns and mutes; with harmony, its key, scale and chord too */
static void scene_read(seq_t *s, int k, uint8_t *next, int harmony)
{
    const scene_t *sc = &s->P->scene[k];
    int t;
    for (t = 0; t < NSEQT; t++)
        next[t] = sc->pat[t] < NPATT ? sc->pat[t] : 0;
    s->mute = sc->mute;
    for (t = 0; t < NKITM; t++)
        s->kmute[t] = sc->kmute[t];
    if (harmony) {
        s->brain_key = (uint8_t)(sc->brain_key % 12);
        s->brain_scale = sc->brain_scale < NBS ? sc->brain_scale : BS_MAJOR;
        s->brain_deg = sc->brain_deg;
        brain_chord_from_deg(s);      /* a scene stores the degree, not the chord: the triad on it */
    }
    s->wv_ppat = (uint8_t)(sc->weave % NPATT);
    s->scene = (uint8_t)k;
}

static int song_plays(const seq_t *s) { return s->song_on && s->P->song.len > 0; }

/* a scene cued to every 2 or 4 bars (cue_end): the sixteenths from the bar line at sixteenth AT (counted from the start)
 * to the one it lands on; 0: that one, as for the next bar */
static uint32_t cue_more(const seq_t *s, uint32_t at)
{
    const uint32_t n = s->cue_end > 1 ? s->cue_end : 1u, bar = bar_now(s), past = at / bar % n;
    return past ? (n - past) * bar : 0u;
}

/* sixteenths to the next scene change, the one starting now counted (0: none known). The song's: the end of the
 * slots playing this scene (a slot with the same scene after it carries on; the song's end, unlooped, is one); a
 * scene cued: its bar line, or track 1's span's end */
static uint32_t to_change(const seq_t *s)
{
    uint32_t in_bar = bar_now(s) - s->in_bar;
    if (song_plays(s) && s->cue < NSCENE && s->cue != s->scene)   /* a scene cued over the song: its bar line */
        return in_bar;
    if (song_plays(s)) {
        const song_t *sg = &s->P->song;
        int k = s->song_pos < sg->len ? s->song_pos : 0, n, sc = sg->slot[k].scene;
        uint32_t left = (s->song_rep > 1 ? s->song_rep - 1u : 0u) * bar_now(s) + in_bar;
        for (n = 0; n < sg->len; n++) {
            if (++k >= sg->len) {
                if (!sg->loop)
                    return left;
                k = 0;
            }
            if (sg->slot[k].scene != sc)
                return left;
            left += (sg->slot[k].rep ? sg->slot[k].rep : 1u) * bar_now(s);
        }
        return 0;
    }
    if (s->cue < NSCENE && s->cue != s->scene)
        return s->cue_end != 1 ? in_bar + cue_more(s, s->step_tick + in_bar) : s->bar_len > s->bar_six ? s->bar_len - s->bar_six : 1u;
    return 0;
}

/* slot sl's cut in sixteenths, 0 none */
static uint32_t cut_six(const seq_t *s, const song_slot_t *sl)
{
    const uint32_t c = (uint32_t)slot_cut(sl);
    return c == 3 ? bar_now(s) : c * (uint32_t)meter_beat(meter_of(s->meter));
}
static int cue_over_song(const seq_t *s, int start);
/* the song's cut begins: what the steps hold, their ratchets, rolls and arps end. (ours) The notes of an arp on held keys
 * alone go on, and the ratchets to come go, which upstream leaves */
static void cut_start(seq_t *s, const seq_sink_t *o)
{
    for (int t = 0; t < NTRK; t++) {
        seq_trk_t *tr = &s->t[t];
        player_t *pl = &s->player[t];
        const int live = pl->nheld && !pl->nsq;
        for (int i = 0; i < SEQ_PENDING; i++)
            if (tr->off[i].used && !(live && tr->off[i].kind == OFF_ARP))
                fire_off(s, t, &tr->off[i], o);
        pl->nsroll = 0;
        tr->tie = 0;
        tr->sub_to_next = NEVER;
        s->ksub[t] = 0;
    }
}
/* the song's cut and the riser, once a sixteenth: the cut at the end of the slot playing; rising to the nearest slot's
 * end ahead with a RISE whose bars reach here, else the tail of the slot before (from the start of the one playing) */
static void riser_plan(seq_t *s, const seq_sink_t *o)
{
    const uint8_t was = s->cut;
    static const uint8_t RISE_BARS[NRISE] = {0, 1, 2, 4};
    const song_t *sg = &s->P->song;
    int k, j, n;
    uint32_t left, rep, gone, bar = bar_now(s), tail, cut;
    s->rise_kind = 0;
    s->cut = 0;
    if ((int32_t)(s->cut_to - 24u * s->six_n) > 0)   /* (one over stays: its last step, swung past the line, is quiet) */
        s->cut_from = s->cut_to;
    if (!song_plays(s))
        return;
    k = s->song_pos < sg->len ? s->song_pos : 0;
    rep = sg->slot[k].rep ? sg->slot[k].rep : 1u;
    left = (s->song_rep > 1 ? s->song_rep - 1u : 0u) * bar + bar - s->in_bar;   /* (to slot k's end, this one counted) */
    gone = rep * bar > left ? rep * bar - left : 0u;                  /* (since its start, before this one) */
    cut = cut_six(s, &sg->slot[k]);
    if (cut && !(left > bar && cue_over_song(s, 0))) {   /* (a scene cued comes at the next line: no cut past it) */
        s->cut_to = 24u * (s->six_n + left);
        s->cut_from = s->cut_to - 24u * cut;
        s->cut = left <= cut;
        if (s->cut && !was)
            cut_start(s, o);
    }
    for (j = k, n = 0; n < sg->len; n++) {
        uint32_t len = RISE_BARS[sg->slot[j].rise] * bar, r;
        if (len && left <= len) {
            s->rise_at = (uint16_t)(len - left);
            s->rise_len = (uint16_t)len;
            s->rise_kind = 1;
            return;
        }
        if (++j >= sg->len) {
            if (!sg->loop)
                break;
            j = 0;
        }
        r = sg->slot[j].rep ? sg->slot[j].rep : 1u;
        if (left + r * bar > 4u * METER_MAX)
            break;
        left += r * bar;
    }
    if (!k && !sg->loop)
        return;
    k = (k ? k : sg->len) - 1;        /* the slot before: its riser's tail */
    n = slot_tail(&sg->slot[k]);
    tail = n < 2 ? (uint32_t)n * 4u : (uint32_t)(n - 1) * bar_now(s);   /* (cut, a beat, a bar, 2 bars) */
    if (sg->slot[k].rise && gone < tail) {
        s->rise_at = (uint16_t)gone;
        s->rise_len = (uint16_t)tail;
        s->rise_kind = 2;
    }
}

/* looping a change: the slot the loop starts in and the bars already gone in it (*from, *bars_in); its length in bars
 * (0: nothing to loop). The lead-in counts back across slots (past the first: from the song's end, if it loops);
 * the bars after the change end with the song, if it ends first */
static int cl_plan(const seq_t *s, int *from, int *bars_in)
{
    const song_t *sg = &s->P->song;
    int k = s->cl_slot, need = s->cl_lead, i = k, n, after = 0;
    if (k >= sg->len)
        return 0;
    *from = k;
    *bars_in = 0;
    for (n = 0; need > 0 && n < sg->len; n++) {
        int r;
        if (--i < 0) {
            if (!sg->loop)
                break;
            i = sg->len - 1;
        }
        if (i == k)
            break;
        r = sg->slot[i].rep ? sg->slot[i].rep : 1;
        *from = i;
        if (r >= need) {
            *bars_in = r - need;
            need = 0;
        } else
            need -= r;
    }
    n = s->cl_lead - need;            /* (the lead-in there is) */
    for (i = k, need = CL_AFTER; need > 0 && i < sg->len; i++) {
        int r = sg->slot[i].rep ? sg->slot[i].rep : 1;
        after += r < need ? r : need;
        need -= r;
    }
    if (need > 0 && sg->loop)
        after += need;
    return n + after;
}

/* track t muted: the scene's mute, or for a step before the next bar line that belongs to it, the mute that line's
 * scene will have (mute_ov, line_plan; 3, the line stops the track, muted too) */
static int trk_muted(const seq_t *s, int t)
{
    return s->t[t].mute_ov ? s->t[t].mute_ov != 1 : (int)(s->mute >> t & 1u);
}

/* a scene's key pressed while the song plays, decided at the bar line ahead (not at a start: the song's slot) */
static int cue_over_song(const seq_t *s, int start)
{
    return !start && s->cue < NSCENE && s->cue != s->scene && song_plays(s);
}
/* what the start or a bar's end will decide, changing nothing: each track's next pattern, the scene read (-1 none),
 * the song's slot and repeats after it; *end = the song (its loop off) is over */
static void bar_next(const seq_t *s, int start, uint8_t next[NSEQT], int *scene_now, int *pos, int *rep, int *end)
{
    int t;
    *scene_now = -1;
    *pos = s->song_pos;
    *rep = s->song_rep;
    for (t = 0; t < NSEQT; t++)
        next[t] = s->ppat[t];
    if (cue_over_song(s, start)) {               /* a scene's key while the song plays: the scene, as cued (bar_end
                                                  * then stops the song following its slots; LOOM f0d4e8d) */
        *scene_now = s->cue;
    } else if (song_plays(s)) {
        const song_t *sg = &s->P->song;
        int k = s->song_pos < sg->len ? s->song_pos : 0;   /* (a start: the slot song_pos names, the UI's pick) */
        if (start) {
            *rep = sg->slot[k].rep ? sg->slot[k].rep : 1;
        } else if (s->song_rep > 1) {
            *rep = s->song_rep - 1;
        } else {
            k = s->song_pos + 1;
            if (k >= sg->len) {
                if (!sg->loop) {
                    *end = 1;
                    k = s->song_pos;
                } else
                    k = 0;
            }
            *rep = sg->slot[k].rep ? sg->slot[k].rep : 1;
        }
        *pos = k;
        *scene_now = sg->slot[k].scene;             /* (5 bits: always a scene) */
    } else if (s->cue < NSCENE) {
        *scene_now = s->cue;
    }
    if (*scene_now >= 0 && (start || *scene_now != s->scene || song_plays(s))) {
        const scene_t *sc = &s->P->scene[*scene_now];
        for (t = 0; t < NSEQT; t++)
            next[t] = sc->pat[t] < NPATT ? sc->pat[t] : 0;
    } else
        *scene_now = -1;
    for (t = 0; t < NSEQT; t++)
        if (s->pcue[t] < NPATT)
            next[t] = s->pcue[t];
}

/* the step firing on track t is the song's cut's: its place is in it, however early it is played (ours: upstream asks
 * only whether the cut has begun, and a step nudged ahead of it sounded), or it is from before it and played late, in it.
 * One of the next slot's nudged ahead of the bar line plays, if its pattern is the next slot's */
static int step_cut(const seq_t *s, int t)
{
    const uint32_t at = s->t[t].pos_tick;
    uint8_t next[NSEQT];
    int scene_now, pos, rep, end = 0;
    if (t >= NTRK)
        return 0;
    if ((int32_t)(at - s->cut_to) < 0)
        return s->cut || (int32_t)(at - s->cut_from) >= 0;
    if (!s->cut)
        return 0;
    bar_next(s, 0, next, &scene_now, &pos, &rep, &end);
    return end || next[t] != s->ppat[t];
}
/* the step firing on track t makes no sound: the track muted, the mute throw, or the song's cut */
static int trk_quiet(const seq_t *s, int t) { return trk_muted(s, t) || punch_muted(s, t) || step_cut(s, t); }

/* the start, or the bar's end: the song, a cued scene or cued patterns decide each track's next
 * pattern. Returns the tracks whose pattern changed (bit t); *end = the song (its loop off) is over */
static uint32_t bar_end(seq_t *s, int start, const seq_sink_t *o, int *end)
{
    uint8_t next[NSEQT], read[NSEQT];
    uint32_t changed = 0;
    int t, scene_now, pos, rep;
    const int over = cue_over_song(s, start);
    bar_next(s, start, next, &scene_now, &pos, &rep, end);
    if (over)                                    /* (the cued scene came: the song stops following its slots) */
        s->song_on = 0;
    else if (song_plays(s)) {
        s->song_pos = (uint8_t)pos;
        s->song_rep = (uint8_t)rep;
    }
    s->cue = 0xFF;
    if (scene_now >= 0 && mod_want(s, scene_now) != mod_cur(s))   /* (the same MOD pattern: it carries on) */
        s->mod_new = 1;
    if (scene_now >= 0) {
        /* a song reads its scene every bar: the chord playing stays until the scene changes */
        scene_read(s, scene_now, read, start || scene_now != s->scene);
        if (o->scene)
            o->scene(o->ctx, scene_now);
    }
    for (t = 0; t < NSEQT; t++)
        s->pcue[t] = 0xFF;
    for (t = 0; t < NSEQT; t++)
        if (next[t] != s->ppat[t] || s->t[t].none != trk_off(s, t)) {   /* (into or out of "-": from step 1, or still) */
            s->ppat[t] = next[t];
            changed |= 1u << t;
        }
    return changed;
}

/* where step_tick is 0, in ticks: the bar lines' origin (the play's own start, a count-in's end, or behind a start from
 * a MIDI song position, as six_tick and line_plan count them; not tick0, which a start from a page's bar puts behind it
 * too) */
static uint32_t line_base(const seq_t *s) { return 24u * (s->six_n - s->step_tick); }
/* sixteenth x (in step_tick's frame) is a bar line: a whole number of the time signature's bars from step_tick's 0
 * (ours: the look-ahead's test, six_tick's own -- in_bar is its cache, in_bar = step_tick mod the bar at every start,
 * count-in end, jump and meter change) */
static int on_line(const seq_t *s, uint32_t x) { return x && x % bar_now(s) == 0u; }

/* the bar line at sixteenth `line` (a step_tick to come), ahead: whether something is decided there (the song, a
 * scene cued, track 1's span, cued patterns: six_tick's own tests), and if so each track's pattern after it, the mute
 * then, *none the tracks stopped after it (bit t: "-", trk_off, in the scene the line reads, or the scene playing when
 * it reads none; with cued patterns only, a track the line switches as trk_off then -- its restart reads it -- and the
 * others' none as it is), and *end = the song stops there. A
 * prediction: the line itself decides (a cue in between counts there) */
static int line_plan(const seq_t *s, uint32_t line, uint8_t next[NSEQT], uint16_t *mute, uint16_t *none, int *end)
{
    int t, top, scene_now, pos, rep, any = 0;
    const int grid = s->cue < NSCENE && s->cue_end != 1;   /* (a scene cued to a bar line: six_tick's) */
    uint32_t x, b = s->bar_six;
    if (!s->playing || s->count_in || !on_line(s, line) || line < s->step_tick ||
        line - s->step_tick > 64u)
        return 0;
    for (x = s->step_tick;; x++) {            /* (bar_six at the line, as six_tick will have it) */
        if (b >= s->bar_len)
            b = 0;
        if (x == line)
            break;
        b++;
    }
    *mute = s->mute;
    if (s->bar_fresh && line == s->step_tick)
        return 0;
    if (s->cl_on) {                           /* looping a change: the jump is the line at which cl_left, less the
                                               * lines in [max(step_tick, 1), line), is 1 or less -- six_tick's own
                                               * count (ours: exact under a meter changed inside the loop) */
        const uint32_t b = bar_now(s), first = s->step_tick ? s->step_tick : 1u, n = (line - 1u) / b - (first - 1u) / b;
        if (s->cl_left <= 1u + n || !song_plays(s)) {
            *end = 1;                         /* it jumps back there (six_tick), the loop's start is no prediction of
                                               * the song's: the step after is never early */
            return 1;
        }
    }
    top = b == 0;
    *none = 0;
    if (song_plays(s) || (grid ? !cue_more(s, line) : top)) {
        const scene_t *sc;
        bar_next(s, 0, next, &scene_now, &pos, &rep, end);
        if (scene_now >= 0)
            *mute = s->P->scene[scene_now].mute;
        if (song_plays(s) && !cue_over_song(s, 0) && cut_six(s, &s->P->song.slot[pos]) >= (uint32_t)rep * bar_now(s))
            *mute |= (1u << NTRK) - 1u;       /* (a slot all cut: its step 1 nudged ahead of the line is quiet too) */
        sc = &s->P->scene[scene_now >= 0 ? scene_now : s->scene % NSCENE];
        for (t = 0; t < NTRK; t++)
            *none |= (uint16_t)((sc->pat[t] == PAT_NONE) << t);
        return 1;
    }
    for (t = 0; t < NSEQT; t++) {
        const int sw = s->pcue[t] < NPATT && s->pcue[t] != s->ppat[t];   /* (six_tick's switch: restart) */
        *none |= (uint16_t)((sw ? trk_off(s, t) : s->t[t].none) << t);
        next[t] = s->ppat[t];
        if (s->pcue[t] < NPATT) {
            next[t] = s->pcue[t];
            any = 1;
        }
    }
    return any;
}

static void bar_len_update(seq_t *s)
{
    const tpat_t *p = tpat(s, 0);
    uint32_t span = (uint32_t)loop_len(p) * (uint32_t)ts_halves(p) / 2u;
    s->bar_len = span < bar_now(s) ? bar_now(s) : span;
}

/* a step of pattern tp, in ticks */
static uint32_t step_ticks(const tpat_t *tp) { return (uint32_t)ts_halves(tp) * 12u; }


/* now, in ticks: on the transport clock the last tick at or before now, else the sixteenth six_n's */
static uint32_t trk_now(const seq_t *s) { return clock_on(s) ? now_tick(s) : 24u * s->six_n; }

/* track t's next step: at grid position pos with its own offset off. Its countdown from them, never from the last
 * (floor: SEQ_DUE after a step just fired, where two steps are offset onto each other: the position is not moved, so
 * the one after is on its grid). No clock (a stopped transport, REC waiting) has no time to give it: NEVER, the
 * position still moves on. A track its scene stops ("-": none) has no next step either (ours: upstream sets NEVER at
 * four callers; every countdown here comes through this one) */
static void step_at(seq_t *s, int t, uint32_t pos, int32_t off, uint32_t floor)
{
    seq_trk_t *tr = &s->t[t];
    uint32_t q;
    tr->pos_tick = pos;
    tr->off_q8 = off;
    if (!clock_on(s) || tr->none) {
        tr->to_next = NEVER;
        return;
    }
    q = q8_clamp(at_tick(s, pos) + off);
    tr->to_next = q < floor ? floor : q;
    if (tr->tie)
        tie_apply(s, t);              /* carry: a firing's written end against this step's time */
}

/* a tempo change, at the next sixteenth: what the grid schedules is re-derived from its position at the tempo now in
 * force, so the first countdown after the change is on the new grid (spec §5). Called from seq_advance's fire loop
 * right after six_tick returns: at_tick maps with six_cur, which six_tick sets in its tail (the tempo the sixteenth in
 * progress is counted in), so at its top every position would still be mapped at the old tempo. Nothing that is fixed
 * when it begins is touched: a sounding note's off, a step's remaining ratchets and flams (the span and origin it
 * froze) and a step roll's span. Under a clock in there is no pass: the loop carries the tempo, and a write there would
 * re-derive the countdowns inside the sixteenth the loop's samples belong to. A change while stopped only clears the
 * flag (the next play's first sixteenth re-derives what the start armed, a no-op) */
static void retime_tempo(seq_t *s)
{
    int t;
    s->tempo_new = 0;
    if (s->ext || !clock_on(s))
        return;
    for (t = 0; t < NSEQT; t++)
        if (s->t[t].to_next != NEVER)
            step_at(s, t, s->t[t].pos_tick, s->t[t].off_q8, 0);
    for (t = 0; t < NTRK; t++)
        if (s->player[t].arp_grid) {   /* (a grid point's time is absolute: no live_less, as arp_fire sets it) */
            s->player[t].arp_to_next = q8_clamp(at_tick(s, s->player[t].arp_pos));
            pl_mark(s, t);
        }
    s->clk_to_next = (int32_t)q8_clamp(at_tick(s, s->clk_pos));
}

static void kit_rt_clear(seq_t *s, int t)    /* no pulse, hold or ratchet running (a stop, a reset) */
{
    if (t >= NTRK)
        return;
    for (int i = 0; i < NDRUM; i++) {
        s->krt[t][i].stall = 0;
        s->krt[t][i].n = 0;
        s->krt[t][i].flam = 0;
    }
    s->ksub[t] = 0;
}
/* the next step is at, the kth since the track's step 1 (nstep counts on to it: pos_next adds how far the pattern goes) */
static void grid_go(seq_t *s, int t, uint32_t at, uint32_t k)
{
    seq_trk_t *tr = &s->t[t];
    const tpat_t *tp = tpat(s, t);
    if (TP_DIR(tp) != DIR_FWD || tr->dir_was != DIR_FWD) {   /* (another direction: a step each, and a pass done when the
                                       * count says so -- not the position, which next_pos's jump would read) */
        tr->jump_to = (uint16_t)(at | ((k % dir_period(tp) ? 2u : 1u) << 8));
        tr->nstep = k - 1u;
        return;
    }
    tr->jump_to = (uint16_t)at;
    tr->nstep = k - (loop_after(tp, tr->pos, 0) == (int)at ? 1u : at - tr->pos);
}
/* track t put where it would be had it always run on its pattern's grid now since its step 1 (org_tick): resync's
 * placement, and the meter's (meter_latch). On that grid now: that step plays now (as late as it is: the next one on
 * its grid), unless the step the track just played was on that very point (one step a grid point, not that one again);
 * between two of its steps: the next one, on time */
static void grid_place(seq_t *s, int t)
{
    seq_trk_t *tr = &s->t[t];
    const tpat_t *tp = tpat(s, t);
    uint32_t h = (uint32_t)ts_halves(tp), len = (uint32_t)loop_len(tp), d, g, point;
    int32_t at, e;
    tr->grid_h = (uint8_t)h;
    tr->grid_len = (uint8_t)(len - 1u);
    s->pat_sig[t] = pat_sig_of(tp);
    if (!clock_on(s) || tr->to_next == NEVER)
        return;
    d = step_ticks(tp);
    e = (int32_t)(trk_now(s) - tr->org_tick);
    g = e < 0 ? 1u : (uint32_t)e / d;  /* (step 1 ahead of now: a switch's, nudged early before its line, has played) */
    point = tr->org_tick + g * d;
    at = at_tick(s, point);
    if (at < 0 && (at < -(int32_t)(s->six_cur >> 5) || tr->age <= (uint32_t)-at + SEQ_DUE)) {
        g++;                          /* (past it by 1/32 of a sixteenth or more, or its step already played there) */
        point += d;
    }
    tr->stall = 0;
    kit_rt_clear(s, t);
    tr->loop_on = 0;
    grid_go(s, t, TP_DIR(tp) == DIR_FWD ? (uint32_t)loop_from(tp) + g % len : (uint32_t)dir_pos_k(tp, g), g);
    step_at(s, t, point, 0, 0);       /* (a past point plays now: the position carries the grid; another direction's from
                                       * the count: random's the first of the pass) */
}
/* the scale or the length changed under a running track: back on its grid (grid_place). The pattern's own bytes
 * (nst, scale, lstart, lend) are cached per track: a match proves the grid's derived scale and length are the ones
 * grid_h / grid_len hold, so the scan reads four bytes a track and not a loop_len's arithmetic */
static void resync_all(seq_t *s)
{
    patterns_t *P = s->P;
    for (int t = 0; t < NSEQT; t++) {
        seq_trk_t *tr = &s->t[t];
        const tpat_t *tp;
        uint32_t sig;
        if (!tr->started || !tr->grid_h || tr->sw_pat != 0xFF)
            continue;
        {
            const int pi = s->ppat[t];
            tp = &P->pat[t][pi < NPATT ? pi : 0];
        }
        sig = pat_sig_of(tp);
        if (s->pat_sig[t] == sig)
            continue;
        s->pat_sig[t] = sig;
        if (tr->grid_h == (uint32_t)ts_halves(tp) && tr->grid_len == (uint32_t)loop_len(tp) - 1u)
            continue;
        grid_place(s, t);
    }
}

/* the time signature changed (six_tick's latch; ours). The predictions made for the old bar lines are dropped
 * (sw_pat, mute_ov): the next line decides as if none were made, and a step whose prediction went plays at its time
 * with its offset, once. A switch that already fired early (early_sw) stands (Guideline 8: the spec's record). Then
 * a pattern of whole bars of the new meter is put back on the bars: a track keeps its step 1 from its last restart
 * (org_tick), which the new bars need not agree with -- restarted at 32 in 4/4 and set to 3/4 at 40, its step 1
 * would fall at 44 and 56 while the bars fall at 48 and 60, for good if its pattern never changes. Its step 1 moves
 * back to the new meter's line at or before it, and it is placed from there (a step the placement puts in the past
 * plays now, once). A track that is not whole bars keeps its own phase; track 1's bar_six follows at its next
 * restart, as after PAT LEN. The MOD pattern the same way: its step 1 (counted back from mod_pos and mod_six) to the
 * line at or before it when its span is whole bars, its playhead from there and its lanes planned again (mod_edit)
 * -- also when its step 1 is on a line but its playhead past the shortened span (a track's resync does that from
 * org_tick; the MOD track counts, so here). 32-bit, a divide or two a track, NSEQT tracks and the MOD track
 * (Guideline 8). Only when the bar's length changes (six_tick): 3/4 and 6/8 move no line */
static void meter_latch(seq_t *s)
{
    const uint32_t bar = bar_now(s);
    const int32_t b24 = (int32_t)(24u * bar);
    for (int t = 0; t < NSEQT; t++) {
        seq_trk_t *tr = &s->t[t];
        const tpat_t *tp = tpat(s, t);
        int32_t r;
        tr->sw_pat = 0xFF;
        tr->mute_ov = 0;
        if (!tr->started || !clock_on(s) || tr->to_next == NEVER)
            continue;
        r = (int32_t)(tr->org_tick - line_base(s)) % b24;
        if (r < 0)
            r += b24;                 /* (floored: the line at or before it) */
        if (r && (uint32_t)loop_len(tp) * (uint32_t)ts_halves(tp) % (2u * bar) == 0u) {   /* (its span in halves) */
            tr->org_tick -= (uint32_t)r;
            grid_place(s, t);
        }
    }
    if (s->mod_pat < NPATT && !s->mod_new && s->step_tick) {   /* (mod_new: from step 1 at this sixteenth anyway) */
        const modpat_t *mp = &s->P->mod[s->mod_pat];
        const int32_t sc = mod_scale_six(mp->scale), len = md_len(mp) > MOD_STEPS ? MOD_STEPS : md_len(mp),
                      span = sc * len, b = (int32_t)bar, prev = (int32_t)s->step_tick - 1;   /* (mod_tick's last) */
        int32_t o = prev - ((int32_t)s->mod_pos * sc + (int32_t)s->mod_six), r, e;   /* its step 1, a sixteenth */
        r = o % b;
        if (r < 0)
            r += b;
        if (span % b == 0 && (r || prev - o >= span)) {   /* (off the bars, or past the shortened span: its own
                                       * count would wrap at once, off them) */
            e = (prev - (o - r)) % span;
            s->mod_pos = (uint8_t)(e / sc);
            s->mod_six = (uint8_t)(e % sc);
            s->mod_edit = 1;          /* (its lanes from where it is now: mod_update) */
        }
    }
}

/* a loop still queued (seq_bar_go) when the track stops, restarts or changes pattern: set on the pattern it was meant for */
static void bar_go_now(seq_t *s, int t)
{
    seq_trk_t *tr = &s->t[t];
    if (tr->bq_go != 0xFF) {
        tpat_t *tp = &s->P->pat[t][tr->bq_pat % NPATT];
        tp->lstart = tr->bq_f;
        tp->lend = tr->bq_e;
        tr->bq_go = 0xFF;
    }
}
static void track_reset(seq_t *s, int t)
{
    seq_trk_t *tr = &s->t[t];
    int k;
    bar_go_now(s, t);
    tr->started = 0;
    tr->dir_was = DIR_FWD;
    tr->dir_has = 0;
    tr->start_at = 0;
    tr->pos = 0;
    tr->nstep = 0;
    tr->grid_h = tr->grid_len = 0;     /* (no position: its callers set it) */
    tr->pass = 0;
    tr->st_seed_pit = st_hash(0x1234567u ^ (uint32_t)(t + 1) * 0x9E3779B9u);
    tr->st_seed_rh = st_hash(0x89ABCDEFu ^ (uint32_t)(t + 1) * 0x85EBCA6Bu);
    tr->st_cycle = 0;
    tr->st_cyc = 0;
    tr->st_step = 0;
    tr->st_pool_epoch = 0;
    tr->st_pool_lane = 0xFF;
    tr->st_cover = 0;
    tr->st_last_note = 0;
    tr->stall = 0;
    tr->ratchet = tr->ratchets = 0;
    kit_rt_clear(s, t);
    tr->jump_to = 0xFFFF;
    tr->loop_on = 0;
    tr->ramp_deg = 0;
    skip_clear(tr);
    tr->sub_to_next = NEVER;
    tr->off_q8 = 0;
    tr->age = 0;
    tr->sw_pat = 0xFF;
    tr->tie = 0;                      /* (carry's tie: a restart and a bar line's switch keep theirs) */
    for (k = 0; k < NSC; k++)
        tr->act[k] = 0;
}

/* tracks whose pattern switched: from step 1, on the sixteenth six_n -- at a bar line (six_tick, before its six_n++)
 * the line's, the one firing (counted from the early firing they ran up to SEQ_NEAR ahead of the line, and a block's
 * edge between a step and the next line played the old pattern's step 1, then the new one's: tests/host/seq_test.c
 * t_song_drift); for a scene now (seq_advance) the next one, so the tracks stay on the transport's grid (owner,
 * 2026-11-27: up to a sixteenth later than at once). Step 1 at its own late offset; an early one on the sixteenth
 * (nothing before a switch decided now) */
static void restart(seq_t *s, uint32_t tracks)
{
    int t;
    for (t = 0; t < NSEQT; t++) {
        seq_trk_t *tr = &s->t[t];
        int32_t off;
        uint8_t tie = tr->tie;        /* (carry's tie: ticks go on through a restart) */
        if (!(tracks >> t & 1u))
            continue;
        track_reset(s, t);
        tr->tie = tie;
        tr->mute_ov = 0;
        tr->none = (uint8_t)trk_off(s, t);   /* (into "-": still, step_at; out of it: from step 1) */
        tr->org_tick = 24u * s->six_n;
        off = step_off(s, t, dir_start_tp(tpat(s, t)), seq_step_q8(s, t));
        if (off < 0)
            off = 0;
        step_at(s, t, tr->org_tick, off, 0);
    }
    if (tracks & 1u) {
        bar_len_update(s);
        s->bar_six = 0;
        s->bar_fresh = 1;
    }
}

/* ------------------------------------------------------------- a step --- */
/* the step after pos as the pattern's direction has it (LOOM cac0c5be; pattern.h DIR_*): reverse, ping-pong and random
 * from the track's count of steps since it started (tr->nstep), so a direction turned on halfway plays where it would be
 * had it been on all along; forward steps on as ever (jumps, a loop moved), and from the count when it comes back from
 * another. *wrapped: a pass done. Random's step is drawn the first time it is asked and kept (dir_rnd) until a committed
 * step takes it, so the peek that times the step before it (fire_step's next_peek) and the step agree (ours) */
static int dir_after(seq_t *s, int t, int pos, int *wrapped, int commit)
{
    const tpat_t *tp = tpat(s, t);
    seq_trk_t *tr = &s->t[t];
    const int d = (int)TP_DIR(tp);
    int f, e, n, len;
    uint32_t k, c;
    if (d == DIR_FWD && tr->dir_was == DIR_FWD)
        return loop_after(tp, pos, wrapped);
    if (commit)
        tr->dir_was = (uint8_t)d;
    pat_loop(tp, &f, &e);
    len = e - f;
    k = tr->nstep + 1u;               /* (this step's count: nstep counts the steps played before it) */
    if (len < 2) {
        if (wrapped)
            *wrapped = 1;
        return f;
    }
    c = k % dir_period(tp);
    if (d == DIR_RAND) {
        if (!tr->dir_has || tr->dir_rnd >= len) {   /* (none drawn, or the loop shortened) */
            tr->dir_rnd = (uint8_t)(rng_next(&tr->rng) % (uint32_t)len);
            tr->dir_has = 1;
        }
        n = f + tr->dir_rnd;
        if (commit)
            tr->dir_has = 0;
    } else
        n = dir_pos_k(tp, k);
    if (wrapped && !c)
        *wrapped = 1;
    return n;
}

/* ---- what a take writes, noted first (seq.h take_t) ---- */
/* the same one again, not taken yet, adds nothing: the first says what was there. (seq_rec's ext_trim aside, which locks
 * it out, the interrupt alone writes the ring) */
#define TK(what, who, at) ((uint32_t)(what) | (uint32_t)(who) << 8 | (uint32_t)(at) << 16)   /* a take_t's first three */
static __attribute__((noinline)) void take_note(seq_t *s, uint32_t key, const void *was, uint32_t n)
{
    const uint8_t w = s->tk_w, r = s->tk_r;
    const take_t *p = &s->tk[(w - 1u) % TK_RING];
    take_t *e = &s->tk[w % TK_RING];
    s->note_dirty = 1;
    if (w != r && TK(p->what, p->who, p->at) == key)
        return;
    if ((uint8_t)(w - r) >= TK_RING) {
        s->tk_lost = 1;
        return;
    }
    e->what = (uint8_t)key;
    e->who = (uint8_t)(key >> 8);
    e->at = (uint8_t)(key >> 16);
    memcpy(e->was, was, n);
    __asm__ volatile("" ::: "memory");
    s->tk_w = (uint8_t)(w + 1u);
}
/* step p of track t's pattern pat for a take to write (no page free: pat_stw's scratch, nothing written) */
static __attribute__((noinline)) step_t *rec_st(seq_t *s, int t, int pat, int p)
{
    tpat_t *tp = &s->P->pat[t][pat];
    step_t *st = pat_stw(s->P, tp, p);
    if (pat_has(tp, p))
        take_note(s, TK(TK_STEP, t * NPATT + pat, p), st, sizeof *st);
    return st;
}
static void rec_len(seq_t *s, int t, int pat, int n)   /* a take makes the pattern n steps long */
{
    tpat_t *tp = &s->P->pat[t][pat];
    take_note(s, TK(TK_LEN, t * NPATT + pat, 0), &tp->nst, 1);
    tp_len_set(tp, n);
}

/* the next step: a jump, the punch loop's span, or the next one; wrapped = a new pass begins (the
 * pattern's end, the loop going back to its start, or a jump back or stay: a jump loop counts its passes, so
 * the conditions, skips and ramps keep moving inside it) */
static int next_pos(seq_t *s, int t, int *wrapped, int commit)
{
    seq_trk_t *tr = &s->t[t];
    int len = pat_len(tpat(s, t)), p = tr->pos, n;
    *wrapped = 0;
    if (tr->bq_go != 0xFF) {          /* a bar's loop waits for the bar line: every 16 steps, or the loop's or the pattern's
                                       * end (in another direction, the count's) */
        const tpat_t *tp = tpat(s, t);
        const int fwd = TP_DIR(tp) == DIR_FWD;
        int f, e;
        pat_loop(tp, &f, &e);
        if (fwd ? (p + 1) % 16 == 0 || p + 1 >= e : (tr->nstep + 1u) % 16u == 0) {
            tpat_t q = *tp;           /* pattern-copy: own -- a peek at the queued loop's settings, its steps never read */
            q.lstart = tr->bq_f;
            q.lend = tr->bq_e;
            n = fwd && tr->bq_go != SEQ_GO_ON ? tr->bq_go % len : dir_pos_k(&q, tr->nstep + 1u);
            *wrapped = fwd ? n <= p : (tr->nstep + 1u) % dir_period(&q) == 0;
            if (commit) {
                bar_go_now(s, t);
                tr->grid_len = (uint8_t)(loop_len(tp) - 1);
                tr->jump_to = 0xFFFF;
            }
            return n;
        }
    }
    if (tr->jump_to != 0xFFFF) {
        const int w = tr->jump_to >> 8 & 3;       /* (grid_go's, in another direction: a pass done, or not; 0 by position) */
        n = (tr->jump_to & 0xFF) % len;
        tr->jump_to = 0xFFFF;
        *wrapped = w ? w == 1 : n <= p;
        return n;
    }
    if ((s->rec_extend || s->ext_ok) && s->ext_noted && s->rec && s->playing && !s->count_in && !s->rec_wait &&
        t == s->rec_target &&
        !(t < NTRK && tr->loop_on)) {                 /* extend: at the pattern's end (not a crop of it) a bar more */
        tpat_t *tp = tpat(s, t);
        int f, e;
        pat_loop(tp, &f, &e);
        if (f == 0 && e == len && p + 1 == len && len < NSTEP) {
            if (commit) {
                if (!s->ext_len0) {
                    s->ext_len0 = (uint8_t)len;
                    s->ext_trk = (uint8_t)t;
                    s->ext_pat = s->ppat[t];
                }
                const int b = bar_steps(s, tp), n = len / b * b + b;
                rec_len(s, t, s->ppat[t] % NPATT, n > NSTEP ? NSTEP : n);
            }
            return p + 1;
        }
    }
    if (t < NTRK && tr->loop_on) {
        int from = tr->loop_from % len, end = from + (tr->loop_span ? tr->loop_span : 1);
        n = p + 1;
        if (n >= len || n >= end || n <= from) {
            n = from;
            *wrapped = 1;
        }
        return n;
    }
    return dir_after(s, t, p, wrapped, commit);
}

/* the next step, committed (next_pos): nstep moves as far as the pattern goes -- one for the step after, else the
 * distance a jump or a throw's loop takes it (back: less); in another direction, or a bar's loop set or let go, a step,
 * whatever the position. A peek (next_peek) moves nothing */
static int pos_next(seq_t *s, int t, int *wrapped)
{
    seq_trk_t *tr = &s->t[t];
    const int on = loop_after(tpat(s, t), tr->pos, 0), was = tr->dir_was, bq = tr->bq_go != 0xFF, p = next_pos(s, t, wrapped, 1);
    tr->nstep += (bq && tr->bq_go == 0xFF) || p == on || TP_DIR(tpat(s, t)) != DIR_FWD || was != DIR_FWD ? 1u : (uint32_t)(p - (int)tr->pos);
    return p;
}

static void jump_set(seq_t *s, int t, int cv, int p)
{
    seq_trk_t *tr = &s->t[t];
    int len = loop_len(tpat(s, t)), from = loop_from(tpat(s, t)), n, beats = (len + 3) / 4;
    if (cv == SC_RANDOM_VAL) {                                /* any beat of the pattern, or one of the five moves */
        int r = (int)(rng_next(&tr->rng) % (uint32_t)(beats + 5));
        cv = r < beats ? (r < 4 ? r : r + 6) : r - beats + 4;
    }
    switch (cv) {
    case 0: case 1: case 2: case 3: n = from + cv * 4; break;
    case 4: n = p + 2; break;                                 /* one forward: skip the next */
    case 5: n = p - 1; break;                                 /* one back */
    case 6: n = (rng_next(&tr->rng) & 1u) ? p + 2 : p - 1; break;
    case 7: n = p; break;                                     /* stay */
    case 8: {                                                 /* align: where the bar says the track would be */
        int h = ts_halves(tpat(s, t));
        n = from + (int)(((s->bar_six + 1u) * 2u) / (uint32_t)h);
        break;
    }
    default: n = from + (cv - 6) * 4; break;                         /* 10..69: to 17, 21 .. 253 */
    }
    tr->jump_to = (uint16_t)(from + (((n - from) % len) + len) % len);
}

/* a sound recorded onto a kit step it was not on: none of the settings it had there before it was taken off (its own
 * hit settings, velocity and pitch: it plays as played, by the step's). A byte a lane, written whole */
static void kit_rec_fresh(seq_t *s, int t, int p, int sound)
{
    for (int k = 0; k < NLANE; k++) {
        lane_t *l = &s->P->lane[k];
        if (lane_on(l, p) && l->trk == t && l->pat == s->ppat[t] &&
            (l->param == LANE_HIT0 + (unsigned)(sound - 1) || l->param == LANE_VEL0 + (unsigned)(sound - 1) ||
             l->param == LANE_TUNE0 + (unsigned)(sound - 1)) &&
            l->val[LV(p)] != LOCK_NONE) {
            take_note(s, TK(TK_LOCK, k, LV(p)), &l->val[LV(p)], 1);
            l->val[LV(p)] = LOCK_NONE;
        }
    }
}

/* ------------------------------------------------------------ a kit's hits --- */
/* Each sound of a kit plays by its own condition and tricks when it has hit settings of its own (a LANE_HIT0 lane);
 * the step's sounds without them play by the step's, rolled once for them all (as one hit: together). A sound's
 * ratchets, flam, pulse or hold and velocity trick run in s->krt; a jump moves the track, a bend bends the kit (the
 * first of the step's to play has them); ramps, random, glide and tonality do nothing on a kit */
typedef struct { uint8_t ok, pulse, hold, mul, vel, bend, jump, flam; } kit_g_t;   /* a hit's tricks: value + 1 */
static void kit_g_of(const uint8_t *act, int ok, kit_g_t *g)
{
    g->ok = (uint8_t)ok;
    g->pulse = act[SC_PULSE];
    g->hold = act[SC_HOLD];
    g->mul = act[SC_MULTIPLY];
    g->vel = act[SC_VELOCITY];
    g->bend = act[SC_BEND];
    g->jump = act[SC_JUMP];
    g->flam = act[SC_FLAM];
}
/* the track's kit lanes on its pattern: each sound's own velocity and pitch lanes (vl, tl: -1 none) and hit settings
 * at step p (hs, 0 none), found in one pass (lane_mask) */
static void kit_lanes(seq_t *s, int t, int p, int8_t *vl, int8_t *tl, const hit_t **hs)
{
    const int ppat = s->ppat[t];
    int i;
    for (i = 0; i < NDRUM; i++) {
        vl[i] = -1;
        if (tl)
            tl[i] = -1;
        if (hs)
            hs[i] = 0;
    }
    if (!lane_masks_ok)
        lane_masks_make(s);
    for (i = lane_next(t, 0); i >= 0; i = lane_next(t, i + 1)) {
        const lane_t *l = &s->P->lane[i];
        if (!lane_on(l, p) || l->trk != t || l->pat != ppat)
            continue;
        if (l->param >= LANE_VEL0 && l->param < LANE_VEL0 + NDRUM)
            vl[l->param - LANE_VEL0] = (int8_t)i;
        else if (tl && l->param >= LANE_TUNE0 && l->param < LANE_TUNE0 + NDRUM)
            tl[l->param - LANE_TUNE0] = (int8_t)i;
        else if (hs && lane_is_hit(l->param) && l->val[LV(p)] < NHIT && !hit_plain(&s->P->hit[l->val[LV(p)]]))
            hs[l->param - LANE_HIT0] = &s->P->hit[l->val[LV(p)]];
    }
}
/* a kit's step-wide tune on step p (pattern.c's step_tune, over the track's lanes through lane_mask) */
static int kit_step_tune(seq_t *s, int t, int p, int pat)
{
    int found = 0, v = LOCK_NONE;
    if (!lane_masks_ok)
        lane_masks_make(s);
    for (int k = lane_next(t, 0); k >= 0; k = lane_next(t, k + 1)) {
        const lane_t *l = &s->P->lane[k];
        if (lane_on(l, p) && l->pat == pat && l->param == LANE_TUNE) {
            found = 1;
            v = l->val[LV(p)];
            break;
        }
    }
    return found && v != LOCK_NONE ? (int)v - TUNE_0 : 0;
}
/* a sound's pitch on step p: its own, else the step's */
static int kit_tune(seq_t *s, int t, int p, int sound)
{
    const int pat = s->ppat[t];
    int k;
    if (!lane_masks_ok)
        lane_masks_make(s);
    for (k = lane_next(t, 0); k >= 0; k = lane_next(t, k + 1)) {
        const lane_t *l = &s->P->lane[k];
        if (lane_on(l, p) && l->pat == pat && l->param == LANE_TUNE0 + (unsigned)sound)
            return l->val[LV(p)] != LOCK_NONE ? (int)l->val[LV(p)] - TUNE_0 : kit_step_tune(s, t, p, pat);
    }
    return kit_step_tune(s, t, p, pat);
}
/* a kit sound's own hit settings at step p (pattern.c's step_hit, over the track's lanes) */
static const hit_t *kit_step_hit(seq_t *s, int t, int pat, int sp, int sound)
{
    const unsigned want = LANE_HIT0 + (unsigned)sound;
    if (!lane_masks_ok)
        lane_masks_make(s);
    for (int k = lane_next(t, 0); k >= 0; k = lane_next(t, k + 1)) {
        const lane_t *l = &s->P->lane[k];
        if (lane_on(l, sp) && l->pat == pat && l->param == want) {
            const int v = l->val[LV(sp)];
            return v < NHIT && !hit_plain(&s->P->hit[v]) ? &s->P->hit[v] : 0;
        }
    }
    return 0;
}
/* the hits of the sounds in m on step p, each with its tricks in krt (its ratchet krt.i: 0 the step's own) */
static void kit_emit(seq_t *s, int t, const step_t *st, int p, uint32_t L, uint32_t m, const seq_sink_t *o)
{
    seq_trk_t *tr = &s->t[t];
    const tpat_t *tp = tpat(s, t);
    kit_rt_t *R = s->krt[t];
    const int ppat = s->ppat[t];
    int base = st->vel ? st->vel : 100, g = groove_vel(s, t, p, base), semi = kit_step_tune(s, t, p, ppat);
    int rv = -1, i;
    int8_t vl[NDRUM], tl[NDRUM];
    uint32_t len0 = st->len ? len_of(L, st->len) : udiv100(L) * (tp->nlen > 100 ? 100u : tp->nlen);
    kit_lanes(s, t, p, vl, tl, 0);
    for (; m; m &= m - 1u) {
        kit_rt_t *r;
        int v = g, own;
        uint32_t len_q8 = len0;
        i = __builtin_ctz(m);
        r = &R[i];
        if (tr->skip_pos == tr->pos && (tr->skip_kit >> i & 1u))
            continue;                 /* (live recording just sounded it: the pattern's step it was for, a drum of
                                       * its own length's p being its own) */
        if (r->velk) {
            int k = r->velk - 1;
            if (k == SC_RANDOM_VAL) {
                if (rv < 0)
                    rv = (int)(rng_next(&tr->rng) % 9u);
                k = rv;
            }
            v = SC_VEL[k < 9 ? k : 8];
            if (!v) {                 /* velocity 0: a silent hit */
                if (!r->i)
                    r->svel = 0;
                continue;
            }
        }
        v = echo_vel(s, t, v);
        if (r->flam && !r->i) {       /* a flam's grace: a little over half, short */
            v = v * 11 / 20 > 0 ? v * 11 / 20 : 1;
            if (len_q8 > L / 32u * r->flam)
                len_q8 = L / 32u * r->flam;
        }
        if (r->kind == SC_HOLD && r->stall && r->sp == p)   /* (a gated sound rings over the steps it covers) */
            len_q8 = len_q8 > L * (r->stall + 1u) ? len_q8 : L * (r->stall + 1u);
        if (r->n > 1 && !r->flam && len_q8 > L / r->n)
            len_q8 = L / r->n;
        own = vl[i] >= 0 ? s->P->lane[vl[i]].val[LV(p)] : LOCK_NONE;
        if (own == LOCK_NONE && (tr->eu_mask >> i & 1u)) {   /* (Euclid's sound: its velocity) */
            const lane_t *el = eu_lane_now(s, t);
            own = el && eu_v(el, EU_AT(i) + EU_VEL) ? (unsigned)eu_v(el, EU_AT(i) + EU_VEL) : LOCK_NONE;
        }
        if (own != LOCK_NONE)         /* its own velocity: the step's groove, tricks and echo scale it alike */
            v = v * own / base;
        v = v < 1 ? 1 : v > 127 ? 127 : v;
        if (!r->i)
            r->svel = (uint8_t)v;
        own = tl[i] >= 0 ? s->P->lane[tl[i]].val[LV(p)] : LOCK_NONE;   /* its own pitch, else the step's */
        emit_drum(s, t, i, v, own != LOCK_NONE ? own - TUNE_0 : semi, TAG_STEP | (uint32_t)(r->i * 1024), len_q8, o);
    }
    tr->last_vel = (uint8_t)g;
}
/* hit i of n of track t's step, Q8 from now, signed (past: negative): its fraction of the span measured when the step
 * fired, from the step's own time (sub0) by the samples since (age), never from the last hit. Hit 0 is the step's own
 * note, a flam's own hit i = gap of n = 32 */
static int32_t sub_rel(const seq_t *s, int t, uint32_t i, uint32_t n)
{
    const seq_trk_t *tr = &s->t[t];
    return (int32_t)(tr->sub0 + frac_q8(tr->span_q8, i, n) - tr->age);
}
static void kit_sub_next(seq_t *s, int t)   /* the track's next ratchet: the soonest of its sounds' */
{
    uint32_t m = s->ksub[t], e = NEVER;
    for (; m; m &= m - 1u)
        if (s->krt[t][__builtin_ctz(m)].sub < e)
            e = s->krt[t][__builtin_ctz(m)].sub;
    s->t[t].sub_to_next = e;
}
/* one hit's sounds m (the step's sounds without settings of their own, or one with its own) by its tricks g, when it
 * happens; the jump and the bend once a step (*jumped, *bent) */
static void kit_group(seq_t *s, int t, const step_t *st, int p, uint32_t L, uint32_t m,
                      const kit_g_t *g, int happens, int *jumped, int *bent, const seq_sink_t *o)
{
    seq_trk_t *tr = &s->t[t];
    kit_rt_t *R = s->krt[t];
    uint32_t b, sub = NEVER;          /* (a group's countdown: its sounds share their hits) */
    int n;
    if (!happens)
        return;
    if (g->jump && !*jumped) {        /* (a jump works on an empty or muted step, which happens without playing) */
        jump_set(s, t, g->jump - 1, p);
        *jumped = 1;
    }
    if (!m || tr->fill_on)
        return;
    if (trk_quiet(s, t)) {
        if (o->ghost && tr->mute_ov != 3 && !step_cut(s, t))   /* (stopping at the line, or the song's cut: no ghost) */
            for (b = m; b; b &= b - 1u)
                o->ghost(o->ctx, t, __builtin_ctz(b), st->vel ? st->vel : 100);
        return;
    }
    if (g->pulse || g->hold) {        /* the trick's step: it covers the next n steps (these sounds of them) */
        int kind = g->pulse ? SC_PULSE : SC_HOLD, cv = (g->pulse ? g->pulse : g->hold) - 1;
        n = cv == SC_RANDOM_VAL ? 1 + (int)(rng_next(&tr->rng) % 9u) : cv + 1;
        for (b = m; b; b &= b - 1u) {
            kit_rt_t *r = &R[__builtin_ctz(b)];
            r->stall = (uint8_t)n;
            r->kind = (uint8_t)kind;
            r->sp = (uint8_t)p;
        }
    }
    n = 1;
    if (g->mul) {
        int cv = g->mul - 1;
        n = cv == SC_RANDOM_VAL ? 1 + (int)(rng_next(&tr->rng) % 9u) : cv + 1;
    }
    if (n > 1)
        sub = q8_clamp(sub_rel(s, t, 1u, (uint32_t)n));
    for (b = m; b; b &= b - 1u) {
        kit_rt_t *r = &R[__builtin_ctz(b)];
        r->i = 0;
        r->n = (uint8_t)n;
        r->flam = 0;
        r->velk = g->vel;
        if (n > 1)
            r->sub = sub;
    }
    if (n > 1)
        s->ksub[t] |= (uint16_t)m;
    else if (g->flam) {               /* the grace now, the sound's own hit a little later */
        int cv = g->flam - 1, gap = cv >= SC_RANDOM_VAL ? 1 + (int)(rng_next(&tr->rng) % 9u) : cv + 1;
        sub = q8_clamp(sub_rel(s, t, (uint32_t)gap, 32u));
        for (b = m; b; b &= b - 1u) {
            kit_rt_t *r = &R[__builtin_ctz(b)];
            r->flam = (uint8_t)gap;
            r->n = 2;
            r->sub = sub;
        }
        s->ksub[t] |= (uint16_t)m;
    }
    if (g->bend && !*bent) {
        bend_start(s, t, g->bend - 1, L);
        *bent = 1;
    }
    kit_emit(s, t, st, p, L, m, o);
}
/* a kit track's step: the sounds a pulse or hold of their own covers give way (a pulse plays them again), the others
 * play by their hits */
static void kit_step(seq_t *s, int t, const step_t *st, int p, uint32_t L, const seq_sink_t *o)
{
    seq_trk_t *tr = &s->t[t];
    kit_rt_t *R = s->krt[t];
    const hit_t *hs[NDRUM];
    int8_t vl[NDRUM];
    kit_g_t gs, gi[NDRUM];
    uint8_t act[NSC];
    uint32_t mask = kit_mask(st), cov = 0, mine = 0, own, b;
    int i, trig_ok, lock_ok, ok2, lk2, jumped = 0, bent = 0, quiet, n;
    const int dk = dlen_lane(s, t);
    const tpat_t *tp = tpat(s, t);
    const int ppat = s->ppat[t];
    const lane_t *el;
    for (i = 0; i < NDRUM; i++)
        if (R[i].stall) {
            R[i].stall--;
            cov |= 1u << i;
        }
    own = drum_own(s, t, dk);         /* (the drums with a length of their own: below) */
    mask &= ~(cov | own);
    tr->eu_mask &= (uint16_t)~own;    /* (ours) a sound with a length of its own: Euclid's where its own step lacks
                                       * it (eu_at asked the pattern's step), played in the own-length loop below from
                                       * that step, so its ratchets (fire_sub's alone) and its first hit read the same step */
    if (own && (el = eu_lane_now(s, t)) != 0)    /* (eu_k: no scan; no lane at the step: none at once) */
        for (b = own & ~cov; b; b &= b - 1u) {
            const int sp = drum_pos(s, t, dk, i = __builtin_ctz(b), &n);
            if (eu_on(s, t, tp, el, i, p) && !kit_has(pat_st(s->P, tp, sp), i + 1))
                tr->eu_mask |= (uint16_t)(1u << i);
        }
    mask |= tr->eu_mask & ~(cov | own);   /* (Euclid's, by its own count, a drum length or not: LOOM's line, the
                                           * own-length sounds left to their loop) */
    s->ksub[t] = 0;
    kit_lanes(s, t, p, vl, 0, hs);
    for (b = mask; b; b &= b - 1u)
        if (hs[__builtin_ctz(b)])
            mine |= 1u << __builtin_ctz(b);
    resolve_comps(s, t, st, &trig_ok, &lock_ok);   /* the step's own (an empty step's too: its jump) */
    kit_g_of(tr->act, trig_ok, &gs);
    for (b = mine; b; b &= b - 1u) {
        const hit_t *h = hs[i = __builtin_ctz(b)];
        resolve_set(s, t, h->comp, h->cval, h->comp2, h->cval2, act, &ok2, &lk2);
        kit_g_of(act, ok2, &gi[i]);
        lock_ok &= lk2;               /* (the locks are the step's: a hit's skip lock skips them) */
    }
    if (lock_ok)
        apply_locks(s, t, p, L, o);
    if (o->step)
        o->step(o->ctx, t, p);
    kit_group(s, t, st, p, L, mask & ~mine, &gs, trig_ok && cond_plays(s, t, st->cond), &jumped, &bent, o);
    for (b = mine; b; b &= b - 1u) {
        i = __builtin_ctz(b);
        kit_group(s, t, st, p, L, 1u << i, &gi[i], gi[i].ok && cond_plays(s, t, hs[i]->cond), &jumped, &bent, o);
    }
    for (b = own & ~cov; b; b &= b - 1u) {   /* a drum with a length of its own: its step, its passes, its own settings
                                              * there */
        const int sp = drum_pos(s, t, dk, i = __builtin_ctz(b), &n);
        const step_t *a = pat_st(s->P, tp, sp);
        const hit_t *h;
        const uint16_t pass = tr->pass;
        if (!kit_has(a, i + 1) && !(tr->eu_mask >> i & 1u))
            continue;                 /* (not a hit, nor Euclid's there: from this step, its settings) */
        h = kit_step_hit(s, t, ppat, sp, i);
        tr->pass = (uint16_t)(tr->nstep / (uint32_t)n);
        if (h)
            resolve_set(s, t, h->comp, h->cval, h->comp2, h->cval2, act, &ok2, &lk2);
        else
            resolve_set(s, t, a->comp, a->cval, a->comp2, a->cval2, act, &ok2, &lk2);
        kit_g_of(act, ok2, &gi[i]);
        gi[i].jump = 0;               /* (a jump is the pattern's) */
        kit_group(s, t, a, sp, L, 1u << i, &gi[i], gi[i].ok && cond_plays(s, t, h ? h->cond : a->cond), &jumped, &bent, o);
        tr->pass = pass;
    }
    tr->ramp_deg = 0;
    quiet = trk_quiet(s, t) || tr->fill_on;
    if (!quiet)                       /* the pulses: their sounds again, on this step */
        for (b = cov; b; b &= b - 1u) {
            kit_rt_t *r = &R[i = __builtin_ctz(b)];
            if (r->kind == SC_PULSE && r->svel)
                emit_drum(s, t, i, r->svel, kit_tune(s, t, r->sp, i), TAG_STEP,
                          udiv100(L) * (tp->nlen > 100 ? 100u : tp->nlen), o);
        }
    kit_sub_next(s, t);
}

uint32_t (*seq_clock)(void);
volatile uint32_t *seq_prof;                 /* the profiler (engine.c: eng_prof PR_SIX..): [0] six_tick, [1] fire_step, [2] fire_sub */
#define SQ_T(v) uint32_t v = seq_prof ? seq_clock() : 0
#define SQ_ADD(k, v) do { if (seq_prof) seq_prof[k] += seq_clock() - (v); } while (0)
/* a new pass of track t's pattern begins (a wrap): its count, and the echo loop's fade */
static void pass_wrap(seq_t *s, int t)
{
    seq_trk_t *tr = &s->t[t];
    tr->pass++;
    if (tr->loop_on && fx_on(s, t, PX_ECHO))
        tr->echo_gain = (uint16_t)(tr->echo_gain * ECHO_DECAY >> 8);
}

static int rec_replacing(const seq_t *s, int t)
{
    return s->rec && s->playing && !s->count_in && s->rec_replace && t == s->rec_target;
}
/* the record target kit's sounds with a length of their own (dk: dlen_lane) pass their own steps at nstep n: recording
 * with REPLACE clears each one's hit there, unless the REC wrote it since that sound's playhead last passed (rec_dw).
 * The sounds' mask */
static uint32_t rec_own_pass(seq_t *s, int t, int dk, uint32_t n)
{
    tpat_t *tp = &s->P->pat[t][s->ppat[t] % NPATT];
    uint32_t own = 0;
    int len, sp;
    if (t != s->rec_target || dk < 0)
        return 0;
    for (int i = 0; i < NDRUM; i++) {
        uint32_t *w, b;
        if (drum_pos(s, t, dk, i, &len) < 0)
            continue;
        own |= 1u << i;
        sp = (int)(n % (uint32_t)len);
        w = &s->rec_dw[i][sp >> 5 & 1];
        b = 1u << (sp & 31);
        if (rec_replacing(s, t) && !(*w & b) && kit_has(pat_st(s->P, tp, sp), i + 1)) {
            step_t *cl = rec_st(s, t, s->ppat[t] % NPATT, sp);
            kit_set(cl, kit_mask(cl) & ~(1u << i));
        }
        *w &= ~b;
    }
    return own;
}
/* the playhead passes step p: recording with REPLACE clears it, but not what the REC wrote since it last passed; on a
 * kit, the sounds that go with the pattern (own: those with a length of their own, rec_own_pass, stay) */
static void rec_step_pass(seq_t *s, int t, int p, uint32_t own)
{
    if (rec_replacing(s, t) && !(s->rec_written[t][p >> 5 & 1] >> (p & 31) & 1u) &&
        !step_blank(pat_st(s->P, tpat(s, t), p))) {
        step_t *cl = rec_st(s, t, s->ppat[t] % NPATT, p);
        if (own)
            kit_set(cl, kit_mask(cl) & own);
        else
            for (int j = 0; j < SN; j++)
                cl->note[j] = 0;
    }
    s->rec_written[t][p >> 5 & 1] &= ~(1u << (p & 31));
}
/* the record target's own-length lane while a take is on (s->rec), -1 otherwise: outside a take the sounds' own passes
 * do nothing (REPLACE clears only while recording, and seq_rec clears rec_dw as a take begins), so the interrupt does
 * not look (final review I1) */
static int rec_dlen(const seq_t *s, int t)
{
    return s->rec && t == s->rec_target && is_drum(s, t) ? dlen_lane(s, t) : -1;
}
static void rec_pass(seq_t *s, int t, int p)   /* the step p plays (or is skipped), at nstep */
{
    const int dk = rec_dlen(s, t);
    rec_step_pass(s, t, p, rec_own_pass(s, t, dk, s->t[t].nstep));
}

/* n steps' pulse and hold covers spent, to 0: the track's, and on a kit each sound's (kit_step counts those) */
static void covers_down(seq_t *s, int t, uint32_t n)
{
    seq_trk_t *tr = &s->t[t];
    tr->stall = (uint8_t)(tr->stall > n ? tr->stall - n : 0u);
    if (t < NTRK && is_drum(s, t))
        for (int i = 0; i < NDRUM; i++)
            s->krt[t][i].stall = (uint8_t)(s->krt[t][i].stall > n ? s->krt[t][i].stall - n : 0u);
}

/* a track that fell behind (a tempo latched under a long step's countdown, a stall): the step at p, due at its grid
 * position pos_tick plus its offset, is skipped when it fires a whole step or more after that time, and so is each
 * next one, the pattern moving on as playing them would (passes, covers, REPLACE's clear, a jump reached: next_pos
 * commits), silently; the latest not that late plays now, its successor on its grid (spec §1). A dropped hit
 * is less audible than a burst or a track left late. n, the steps behind, is an estimate (the later steps' offsets
 * vary): whole cycles of it are taken at once (the playhead back on the same step; across a pending jump,
 * approximate), and the stale test decides the rest in a walk capped at a cycle less one -- it runs in the audio
 * interrupt, and a one-step loop's next_pos stands still. Skipped steps leave the random player's generator where it
 * is; step_off rolls a random groove's once more for each step tested */
/* track t's next step, a peek (next_pos uncommitted; the jump it may clear put back) */
static int next_peek(seq_t *s, int t)
{
    uint16_t save_j = s->t[t].jump_to;
    int dummy, np = next_pos(s, t, &dummy, 0);
    s->t[t].jump_to = save_j;
    return np;
}

/* the step at p (grid position pos_tick, offset off) is stale: a whole step or more past its own time, or late (past
 * it by more than a floored step can be: SEQ_DUE after its predecessor, which fired up to SEQ_DUE early) while its
 * successor's own time is due too -- the latest not that late is the successor (nudged earlier, or swung less: two
 * at once). A step on its time is never stale, so two steps offset onto each other both sound */
static int stale_at(seq_t *s, int t, int p, int32_t off, uint32_t st, uint32_t L)
{
    seq_trk_t *tr = &s->t[t];
    if (at_tick(s, tr->pos_tick + st) + off < (int32_t)SEQ_DUE)
        return 1;
    if (at_tick(s, tr->pos_tick) + off >= -2 * (int32_t)SEQ_DUE)
        return 0;
    tr->pos = (uint8_t)p;             /* (next_pos reads it; fire_step sets it to the step that plays) */
    return at_tick(s, tr->pos_tick + st) + step_off(s, t, next_peek(s, t), L) < (int32_t)SEQ_DUE;
}

static int skip_stale(seq_t *s, int t, int p)
{
    seq_trk_t *tr = &s->t[t];
    const tpat_t *tp = tpat(s, t);
    uint32_t st = step_ticks(tp), L = seq_step_q8(s, t), n = 0, cyc, w, k;
    int from;
    int32_t off = tr->off_q8, a;      /* (samples Q8) */
    int wrapped;
    if (!stale_at(s, t, p, off, st, L))
        return p;
    a = at_tick(s, tr->pos_tick + st) + off;
    if (a < (int32_t)SEQ_DUE) {       /* ceil((SEQ_DUE - a) / step), unsigned: no overflow; the step in the tempo a
                                       * is in (six_cur: the new one latches at the next sixteenth) */
        uint32_t sq = tick_q8_six(s->six_cur, st);
        n = ((uint32_t)SEQ_DUE - 1u - (uint32_t)a) / (sq ? sq : 1u) + 1u;
    }
    if (t < NTRK && tr->loop_on) {    /* (the punch loop's span, as next_pos wraps it) */
        int len = pat_len(tp), end;
        from = tr->loop_from % len;
        end = from + (tr->loop_span ? tr->loop_span : 1);
        cyc = (uint32_t)((end < len ? end : len) - from);
    } else {
        from = loop_from(tp);
        cyc = dir_period(tp);         /* (a pass in the direction: ping-pong's is longer than its loop) */
    }
    if (!cyc)
        cyc = 1;
    w = n / cyc;
    if (w) {
        tr->pos_tick += w * cyc * st;
        tr->pass = (uint16_t)(tr->pass + w);
        if (tr->loop_on && fx_on(s, t, PX_ECHO))
            for (k = 0; k < w && k < 16u; k++)   /* (by 16 the gain is 0) */
                tr->echo_gain = (uint16_t)(tr->echo_gain * ECHO_DECAY >> 8);
        covers_down(s, t, w * cyc);
        {                             /* nstep: d a cycle -- cyc, or 0 for a throw's loop that goes back to its start
                                       * (pos_next's count over one) */
            const uint32_t d = TP_DIR(tp) != DIR_FWD || tr->dir_was != DIR_FWD || loop_after(tp, from + (int)cyc - 1, 0) == from
                                   ? cyc : 0u, n0 = tr->nstep,
                           rl = t < NTRK && tr->loop_on ? cyc : (uint32_t)loop_len(tp);   /* (the steps a pass
                                       * covers: the loop's, whatever the direction) */
            const int dk = rec_dlen(s, t);
            uint32_t own = 0, most = 0;
            int len;
            for (k = 0; dk >= 0 && k < NDRUM; k++)   /* (the longest own length that plays: 0, none) */
                if (drum_pos(s, t, dk, (int)k, &len) >= 0 && (uint32_t)len > most)
                    most = (uint32_t)len;
            if (most) {               /* the sounds of their own lengths, each round its own steps as playing them
                                       * would: two of its rounds clear all of it, so the walk stops at two of the
                                       * longest that plays (or two of the loop, which repeats its nsteps) */
                const uint32_t off0 = (uint32_t)(p - from), nj0 = d ? 2u * most : 2u * cyc,
                               nj = w * cyc < nj0 ? w * cyc : nj0;
                for (k = 0; k < nj; k++)
                    own = rec_own_pass(s, t, dk, d ? n0 + k : n0 - off0 + (off0 + k) % cyc);
            }
            for (k = 0; k < cyc * (w < 2u ? 1u : 2u); k++)   /* (REPLACE's clear, a pass at a time: the second clears
                                                              * what the first spared, so two are all of them) */
                rec_step_pass(s, t, from + (int)(k % rl), own);
            tr->nstep = n0 + w * d;
        }
        off = step_off(s, t, p, L);
    }
    for (k = 0; k + 1u < cyc && (k || !w || stale_at(s, t, p, off, st, L)); k++) {   /* (the first test made) */
        tr->pos = (uint8_t)p;         /* (next_pos reads it) */
        tr->pos_tick += st;
        rec_pass(s, t, p);
        covers_down(s, t, 1);
        p = pos_next(s, t, &wrapped);
        if (wrapped)
            pass_wrap(s, t);
        off = step_off(s, t, p, L);
        if (!stale_at(s, t, p, off, st, L))
            break;
    }
    tr->off_q8 = off;                 /* (the step that plays: the tail's two-steps floor reads its offset) */
    return p;
}

static void fire_step(seq_t *s, int t, const seq_sink_t *o)
{
    seq_trk_t *tr = &s->t[t];
    const tpat_t *tp;
    const step_t *st;
    uint32_t L, carry = tr->to_next < SEQ_DUE ? tr->to_next : 0, next, d;
    int p, wrapped = 0, retrig = 1, happens = 0, plays, np, trig_ok = 1, lock_ok = 1, kind, cover = 0, rep = 0,
        lp, drum = t < NTRK && is_drum(s, t), rnd, stale = 0;
    int32_t off, noff;
    const int pl = t < NTRK && !drum ? s_player(s, t) : PL_OFF;
    rnd = t < NTRK && !drum && pl % NPL == PL_RAND;
    int walk = tr->started && tr->sw_pat == 0xFF && clock_on(s);   /* (a switch's step and a first step: positions
                                       * set fresh, nothing to skip) */
    if (tr->sw_pat != 0xFF) {         /* the step the next bar line gives a new pattern (line_plan): its step 1, from
                                       * the line's time, whether it falls before the line (nudged early) or after */
        uint8_t np2 = tr->sw_pat;
        int32_t own = tr->off_q8;     /* (the offset it was scheduled with: the next step counts from it) */
        if ((int32_t)(tr->pos_tick - 24u * s->six_n) >= 0)
            s->early_sw |= 1u << t;   /* (the line's sixteenth not fired: six_tick does track 1's bar there) */
        uint8_t tie = tr->tie;        /* (carry's tie: the grid goes on through the line) */
        s->ppat[t] = np2;
        track_reset(s, t);
        tr->org_tick = tr->pos_tick;  /* (its position is the line: the new pattern's step 1) */
        tr->off_q8 = own;
        tr->tie = tie;
    }
    if (!tr->started) {
        tr->started = 1;
        p = tr->start_at ? tr->start_at - 1 : dir_start_tp(tpat(s, t));
        tr->dir_was = (uint8_t)TP_DIR(tpat(s, t));
        tr->nstep = TP_DIR(tpat(s, t)) == DIR_FWD ? (uint32_t)(p > loop_from(tpat(s, t)) ? p - loop_from(tpat(s, t)) : 0)
                                                  : tr->start_at ? dir_count_at(tpat(s, t), p) : 0u;   /* (a start from a
                                       * page: the steps since step 1, as tracks_go's org_tick counts them -- in a
                                       * direction, the count that is at that step) */
        tr->start_at = 0;
        tr->stall = 0;
    } else {
        p = pos_next(s, t, &wrapped);
        if (wrapped)
            pass_wrap(s, t);
        if (walk) {
            uint32_t pt = tr->pos_tick;
            p = skip_stale(s, t, p);
            stale = tr->pos_tick != pt;   /* (the step replaced: it plays at its firing) */
        }
    }
    if (tr->tie && (int32_t)(tr->pos_tick - tr->tie_end) >= 0)
        tr->tie = 0;                  /* carry's tie: the step at or past the written end fires, it is done */
    if (tr->stall) {                  /* pulse / hold covers this step: the playhead goes on, in time */
        tr->stall--;
        cover = 1;
    }
    tp = tpat(s, t);
    rec_pass(s, t, p);
    if (cover && !drum) {             /* the step's own notes give way: a pulse plays the trick's step again, a hold
                                       * lets its note ring on */
        rep = tr->stall_kind == SC_PULSE;
        retrig = rep;
        lp = tr->stall_p;
        st = weave_at(s, t, tp, lp);
    } else {                          /* (a kit's pulses and holds are its sounds': kit_step) */
        lp = p;
        st = weave_at(s, t, tp, p);
    }
    st = eu_at(s, t, tp, lp, st);     /* (Euclid's hits with the steps: pattern.h LANE_EUC) */
    if (tr->skip_pos != p)
        skip_clear(tr);
    tr->pos = (uint8_t)p;
    {
        const int h = ts_halves(tp);
        const uint32_t six = six_q8(s);
        const int sc = TP_SC(tp) < NTS ? (int)TP_SC(tp) : TS_1;
        const uint32_t tpos = (uint32_t)at_tick(s, tr->pos_tick);
        uint32_t own;
        tr->grid_h = (uint8_t)h;
        tr->grid_len = (uint8_t)(loop_len(tp) - 1);
        s->pat_sig[t] = pat_sig_of(tp);
        tr->age = 0;
        L = six * TS_HALVES[sc] / 2u;
        if ((h & 1) && (six & 1u) && (p & 1))     /* (h's half-sixteenths: the odd step takes the half
                                                    * the even one's rounding left, a pair exactly a sixteenth) */
            L++;
        tr->step_q8 = L;
        own = q8_clamp((int32_t)tpos + tr->off_q8);
        tr->span_q8 = (uint32_t)(at_tick(s, tr->pos_tick + (uint32_t)h * 12u) - (int32_t)tpos);
        tr->sub0 = stale ? 0u : own < carry ? own : carry;
    }
    tr->ratchet = 0;
    tr->ratchets = 1;
    tr->flam_gap = 0;
    tr->sub_to_next = NEVER;
    if (drum) {
        SQ_T(qc);
        kit_step(s, t, st, p, L, o);
        SQ_ADD(5, qc);
        goto next;
    }
    {
        SQ_T(qa);
        if (retrig)
            resolve_comps(s, t, st, &trig_ok, &lock_ok);
        SQ_ADD(3, qa);
    }
    {
        SQ_T(qb);
        if (retrig && lock_ok)
            apply_locks(s, t, lp, L, o);
        SQ_ADD(4, qb);
    }
    if (o->step)
        o->step(o->ctx, t, p);
    /* the step happens when its chance (or A:B) and its skip trigger say so: then its tricks run, the jump too
     * (a jump works on an empty or muted step, which happens without playing) */
    if (retrig && trig_ok)
        happens = cond_plays(s, t, st->cond);
    plays = happens && !trk_quiet(s, t) && !tr->fill_on &&
            (rnd ? step_slot_on(s->P, tp, cover ? lp : p) : !step_blank(st));
    if (happens && !plays && !drum && t == brain_src(s))
        brain_set_near_notes(s, st->note, SN);   /* (a FOLLOW track muted still sets the chords) */
    if (happens && !rep && tr->act[SC_JUMP])
        jump_set(s, t, tr->act[SC_JUMP] - 1, p);
    kind = tr->act[SC_PULSE] ? SC_PULSE : tr->act[SC_HOLD] ? SC_HOLD : 0;
    if (rnd) {
        tr->st_cover = (uint8_t)cover;   /* a pulse's covered steps repeat the note that fired */
        rand_begin(s, t);               /* the generator's step: the same for its ratchets */
    }
    if (plays) {
        if (kind && !rep) {           /* the trick's step: it covers the next n steps (a kit: its own sounds) */
            int cv = tr->act[kind] - 1, n = cv == SC_RANDOM_VAL ? 1 + (int)(rng_next(&tr->rng) % 9u) : cv + 1;
            tr->stall = (uint8_t)n;
            tr->stall_kind = (uint8_t)kind;
            tr->stall_p = (uint8_t)p;
        }
        if (tr->act[SC_MULTIPLY]) {
            int cv = tr->act[SC_MULTIPLY] - 1;
            tr->ratchets = (uint8_t)(cv == SC_RANDOM_VAL ? 1 + (int)(rng_next(&tr->rng) % 9u) : cv + 1);
            if (tr->ratchets > 1)
                tr->sub_to_next = q8_clamp(sub_rel(s, t, 1u, tr->ratchets));
        } else if (tr->act[SC_FLAM]) {        /* the grace now, the step's own hit a little later */
            int cv = tr->act[SC_FLAM] - 1;
            tr->flam_gap = (uint8_t)(cv >= SC_RANDOM_VAL ? 1 + (int)(rng_next(&tr->rng) % 9u) : cv + 1);
            tr->ratchets = 2;
            tr->sub_to_next = q8_clamp(sub_rel(s, t, tr->flam_gap, 32u));
        }
        if (tr->act[SC_RAMP_UP])
            tr->ramp_deg = (int16_t)ramp_degree(s, t, tr->act[SC_RAMP_UP] - 1, SC_RAMP_UP);
        else if (tr->act[SC_RAMP_DOWN])
            tr->ramp_deg = (int16_t)ramp_degree(s, t, tr->act[SC_RAMP_DOWN] - 1, SC_RAMP_DOWN);
        else if (tr->act[SC_RANDOM])
            tr->ramp_deg = (int16_t)ramp_degree(s, t, tr->act[SC_RANDOM] - 1, SC_RANDOM);
        else
            tr->ramp_deg = 0;
        if (tr->act[SC_BEND])
            bend_start(s, t, tr->act[SC_BEND] - 1, L);
        SQ_T(qc);
        if (t < NTRK)
            fire_notes(s, t, st, p, L, 0, o);
        else
            fire_aux(s, t, st, p, L, o);
        SQ_ADD(5, qc);
    } else {
        tr->ramp_deg = 0;
        if (happens && t < NTRK && o->ghost && !tr->fill_on && !step_blank(st) && tr->mute_ov != 3 &&
            trk_quiet(s, t) && !step_cut(s, t))   /* (mute_ov 3, stopping at the line: no ghost; nor in the song's cut) */
            ghost_notes(s, t, st, o);
    }
next:
    if (rnd)
        rand_end(s, t);              /* the generator moves on even through a rest or a mute */
    skip_clear(tr);
    if (!tr->stall)
        tr->stall_kind = 0;
    /* the next step: its grid position plus its offset */
    off = tr->off_q8;
    np = next_peek(s, t);
    noff = step_off_tp(s, t, tp, np, L);
    next = tr->pos_tick + (uint32_t)ts_halves(tp) * 12u;
    d = next - line_base(s);
    if (umod24(d) == 0u && on_line(s, udiv24(d))) {   /* the next step on a bar line (a bar of the time signature):
                                       * the line's pattern and mute, ahead (line_plan) */
        uint8_t nx[NSEQT];
        uint16_t mu, no;
        int end = 0;
        if (line_plan(s, udiv24(d), nx, &mu, &no, &end)) {
            if (end) {
                if (noff < 0)
                    noff = 0;         /* (the song stops on the line: the next bar's step never plays early) */
            } else if (no >> t & 1u) {
                tr->mute_ov = 3;      /* stopped at the line ("-"): the step that belongs to it unheard and no ghost
                                       * (a stopping track keys nothing), no switch (the line's restart stops it) */
            } else {
                tr->mute_ov = (uint8_t)(1u + (mu >> t & 1u));
                if (nx[t] != s->ppat[t]) {
                    const tpat_t *ntp = &s->P->pat[t][nx[t] % NPATT];
                    noff = step_off_tp(s, t, ntp, dir_start_tp(ntp), seq_step_q8_tp(s, ntp));
                    tr->sw_pat = nx[t];   /* (its position, next, is the line) */
                }
            }
        }
    }
    if (rnd && umod100(st_rand(tr->st_seed_rh, tr->st_step, ST_TIME)) < (uint32_t)st_pct(s_pp(s, t, TP_AP1)))
        noff += (int32_t)(udiv100(L)) * (int32_t)(st_rand(tr->st_seed_rh, tr->st_step, ST_TIME2) % 51u);
    step_at(s, t, next, noff, (int32_t)L + noff - off < (int32_t)SEQ_DUE ? SEQ_DUE : 0u);   /* (two steps offset
                                       * onto each other, or past: the next SEQ_DUE after this one; its position
                                       * stays, so the one after it is on its grid) */
}

/* a ratchet hit */
static void fire_sub(seq_t *s, int t, const seq_sink_t *o)
{
    seq_trk_t *tr = &s->t[t];
    const step_t *st = tr->wv_on ? &tr->wv_st : pat_st(s->P, tpat(s, t), tr->pos);
    if (t < NTRK && is_drum(s, t)) {  /* a kit: the sounds whose ratchet is due, each by its own count */
        uint32_t due = 0, m;
        int32_t late = 0, d;
        for (m = s->ksub[t]; m; m &= m - 1u) {
            kit_rt_t *r = &s->krt[t][__builtin_ctz(m)];
            if (r->sub < SEQ_DUE) {
                due |= 1u << __builtin_ctz(m);
                r->i++;
                if ((d = sub_rel(s, t, r->flam ? r->flam : r->i, r->flam ? 32u : r->n)) < late)
                    late = d;         /* (the hit played: the largest lateness, the earliest hit's) */
            }
        }
        {                             /* (a drum with a length of its own: its step's) */
            const int dk = dlen_lane(s, t);
            uint32_t alone = 0;
            int n, sp;
            for (m = due; dk >= 0 && m; m &= m - 1u)
                if ((sp = drum_pos(s, t, dk, __builtin_ctz(m), &n)) >= 0) {
                    kit_emit(s, t, pat_st(s->P, tpat(s, t), sp), sp, tr->step_q8, m & -m, o);
                    alone |= m & -m;
                }
            kit_emit(s, t, st, tr->pos, tr->step_q8, due & ~alone, o);
        }
        if (late < 0)                 /* a hit played late (a stall): the origin moves on by the largest lateness first,
                                       * so the due sounds' next and the pending ones' follow it (decisions 3, 6) */
            tr->sub0 += (uint32_t)-late;
        for (m = due; m; m &= m - 1u) {
            kit_rt_t *r = &s->krt[t][__builtin_ctz(m)];
            if (!r->flam && r->i + 1 < r->n)
                r->sub = q8_clamp(sub_rel(s, t, r->i + 1u, r->n));
            else
                s->ksub[t] &= (uint16_t)~(1u << __builtin_ctz(m));
        }
        if (late < 0)                 /* the sounds not due: their next from the origin moved (a flam's own hit) */
            for (m = s->ksub[t] & ~due; m; m &= m - 1u) {
                kit_rt_t *r = &s->krt[t][__builtin_ctz(m)];
                r->sub = q8_clamp(sub_rel(s, t, r->flam ? r->flam : r->i + 1u, r->flam ? 32u : r->n));
            }
        kit_sub_next(s, t);
        return;
    }
    tr->ratchet++;
    if (t < NTRK && (tr->act[SC_MULTIPLY] || tr->flam_gap))
        fire_notes(s, t, st, tr->pos, tr->step_q8, tr->ratchet, o);
    {
        int32_t late = sub_rel(s, t, tr->flam_gap ? tr->flam_gap : tr->ratchet,
                               tr->flam_gap ? 32u : tr->ratchets);   /* (the hit played) */
        tr->sub0 += late < 0 ? (uint32_t)-late : 0u;   /* late (a stall): the rest follow it (decision 3) */
    }
    if (tr->flam_gap || tr->ratchet + 1 >= tr->ratchets)
        tr->sub_to_next = NEVER;
    else
        tr->sub_to_next = q8_clamp(sub_rel(s, t, tr->ratchet + 1u, tr->ratchets));
}

/* ----------------------------------------------------------- the fills --- */
/* a synth track's fill notes: every distinct note of its pattern, sorted (up to 16) */
static void fill_collect(seq_t *s, int t)
{
    seq_trk_t *tr = &s->t[t];
    const tpat_t *tp = tpat(s, t);
    int len = pat_len(tp), p, i, j, k;
    tr->nfill = 0;
    for (p = 0; p < len; p++)
        for (i = 0; i < SN; i++) {
            int n = pat_st(s->P, tp, p)->note[i];
            if (!n)
                continue;
            for (j = 0; j < tr->nfill && tr->fill_notes[j] < n; j++)
                ;
            if (j < tr->nfill && tr->fill_notes[j] == n)
                continue;
            if (tr->nfill >= 16)
                continue;
            for (k = tr->nfill; k > j; k--)
                tr->fill_notes[k] = tr->fill_notes[k - 1];
            tr->fill_notes[j] = (uint8_t)n;
            tr->nfill++;
        }
}

/* a drum fill's hit: the kit's sound (0 kick, 1 snare, 2 hat), or a slice track's slice in its place */
static void fill_hit(seq_t *s, int t, int sound, int vel, const seq_sink_t *o)
{
    uint32_t half = six_q8(s) / 2u;
    if (is_drum(s, t))
        emit_drum(s, t, sound, vel, 0, TAG_FILL, half, o);
    else if (s->t[t].nfill == 3) {
        int note = s->t[t].fill_notes[sound];
        emit_note(s, t, note, vel, 0, TAG_FILL | (uint32_t)note, half, o);
    }
}

/* the punch fills on this sixteenth of the bar, for every track in a fill */
static void fire_fills(seq_t *s, const seq_sink_t *o)
{
    int t, b = s->bar16 % 16;
    for (t = 0; t < NTRK; t++) {
        seq_trk_t *tr = &s->t[t];
        uint32_t r;
        int note, vel;
        if (!tr->fill_on || tr->none || s->cut || trk_muted(s, t) || punch_muted(s, t))
            continue;                 /* (ours: nothing runs under a stopped track; upstream plays pattern 1's notes) */
        if (is_perc(s, t)) {
            if (fx_on(s, t, PX_BUILD)) {              /* snares: eighths, then sixteenths */
                if (b >= 8 || !(b & 1))
                    fill_hit(s, t, 1, echo_vel(s, t, b >= 8 ? 110 : 100), o);
            } else if (fx_on(s, t, PX_FLOOR)) {       /* a kick on the beats, hats in sixteenths (a slice track:
                                                       * the kick alone on the beats, one slice at a time) */
                if (!(b & 3))
                    fill_hit(s, t, 0, echo_vel(s, t, 110), o);
                if ((b & 3) || is_drum(s, t))
                    fill_hit(s, t, 2, echo_vel(s, t, 90), o);
            } else {
                r = rng_next(&tr->rng);
                if (r % 4u)
                    fill_hit(s, t, (int)(r >> 2 & 0xFFu) % 3, echo_vel(s, t, 70 + (int)(r >> 10) % 41), o);
            }
            continue;
        }
        if (!tr->nfill)
            continue;
        vel = FILL_VEL;
        if (fx_on(s, t, PX_BUILD)) {                  /* climbing */
            note = tr->fill_notes[tr->fill_i++ % tr->nfill];
        } else if (fx_on(s, t, PX_FLOOR)) {           /* low, high, next low, next high ... */
            int i = tr->fill_i++ % tr->nfill;
            note = (i & 1) ? tr->fill_notes[tr->nfill - 1 - i / 2] : tr->fill_notes[i / 2];
        } else {
            r = rng_next(&tr->rng);
            if (!(r % 4u))
                continue;
            note = tr->fill_notes[(r >> 2) % tr->nfill];
            vel = 70 + (int)(r >> 10) % 41;
        }
        note = brain_note(s, t, note);
        if (!brain_follows(s, t) || s->par[t][TP_BRAIN] < BM_HARMONY || !s->brain_chord)
            note = scale_snap(note, s->brain_key, s->brain_scale);   /* (a chord tone is no scale note) */
        if (fx_on(s, t, PX_OCTAVE))
            note -= 12;
        note = clamp_note(note);
        emit_note(s, t, note, echo_vel(s, t, vel), 0, TAG_FILL | (uint32_t)note, six_q8(s) / 2u, o);
    }
}

/* ---------------------------------------------------------- the players --- */
static void player_note_on(seq_t *s, int t, int note, int vel, int glide_ms, uint32_t tag, const seq_sink_t *o)
{
    if (o->note_on)
        o->note_on(o->ctx, t, note, vel, glide_ms, tag);
    if (midi_on_wanted(s, t))
        midi_on(s, t, note, vel, o);
}

static void player_note_off(seq_t *s, int t, int note, uint32_t tag, const seq_sink_t *o)
{
    if (o->note_off)
        o->note_off(o->ctx, t, tag);
    midi_off(s, t, note, o);
}

static void sounding_add(player_t *pl, int note)
{
    if (pl->nsounding < 16)
        pl->sounding[pl->nsounding++] = (uint8_t)note;
}

static void sounding_off(seq_t *s, int t, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    int i;
    for (i = 0; i < pl->nsounding; i++)
        player_note_off(s, t, pl->sounding[i], TAG_PLAYER | pl->sounding[i], o);
    pl->nsounding = 0;
    pl->roll_to_next = NEVER;
    pl_mark(s, t);
    pl->nroll = 0;
    pl->maestro_root = 0;
}

static void arp_pan(seq_t *s, int t, int pan, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    if (pan == pl->pan_sent)
        return;
    pl->pan_sent = (int8_t)pan;
    if (o->pan)
        o->pan(o->ctx, t, pan);
}

/* a countdown a live key sets (seq_keys_live), from the sound's now: the sequencer's is live_lead later (one due
 * sooner than that: at once, the next time it looks) */
static uint32_t live_less(const seq_t *s, uint32_t v)
{
    if (v == NEVER || !s->live_lead)
        return v;
    return v > s->live_lead ? v - s->live_lead : 0;
}

/* the arp's sounding note ends now: its entry in the track's off[] fired (dropping it would hang the note) */
static void arp_off(seq_t *s, int t, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    seq_off_t *e;
    if (!pl->arp_note)
        return;
    if ((e = find_off(&s->t[t], TAG_ARP | (pl->arp_note - 1u), OFF_ARP)) != 0)
        fire_off(s, t, e, o);         /* (its firing zeroes arp_note: it is the note sounding) */
    else
        pl->arp_note = 0;             /* (its entry already went, fired early to make room) */
}

static void arp_stop(seq_t *s, int t, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    seq_off_t *e = find_off(&s->t[t], TAG_STEPARP, OFF_STEPARP);
    if (e)
        fire_off(s, t, e, o);         /* a step's notes end (with the arp, if no key is held) */
    pl->nsq = 0;                      /* (the step's notes are dropped here too: its end may have fired already -- its
                                       * own time, a stop's cancel_offs -- so the entry is not always there) */
    arp_off(s, t, o);
    pl->arp_first = 0;
    pl->arp_to_next = NEVER;
    pl_mark(s, t);
    pl->arp_grid = 0;
    pl->arp_pos = 0;
    pl->arp_i = 0;
    pl->arp_oct = 0;
    pl->arp_dir = 0;
    pl->arp_side = 0;
    pl->nheld = 0;
    pl->latched = 0;
    arp_pan(s, t, 0, o);
}

static void held_add(player_t *pl, int note)
{
    int i;
    for (i = 0; i < pl->nheld; i++)
        if (pl->held[i] == note)
            return;
    if (pl->nheld < 16)
        pl->held[pl->nheld++] = (uint8_t)note;
}

static void held_remove(player_t *pl, int note)
{
    int i, j;
    for (i = 0; i < pl->nheld; i++)
        if (pl->held[i] == note) {
            for (j = i; j < pl->nheld - 1; j++)
                pl->held[j] = pl->held[j + 1];
            pl->nheld--;
            return;
        }
}

/* the arp's rate (P1) */
static int arp_speed(const seq_t *s, int t)
{
    const int sp = s_pp(s, t, TP_P1);
    return sp > NARPSPD - 1 ? NARPSPD - 1 : sp;
}
/* the arp's period in ticks from P1, exact for all twelve: 144 96 72 64 48 36 32 24 16 12 8 6 */
static uint32_t arp_ticks(const seq_t *s, int t)
{
    const int sp = arp_speed(s, t);
    return 24u * DIV_NUM[ARP_DIV[sp]] / DIV_DEN[ARP_DIV[sp]];
}

/* the period P (ticks) from position pos in samples Q8, at the tempo in force (forward: a phrase's first note is at
 * 0, where pos - P would wrap and T of it be no difference at all) */
static uint32_t arp_pq(const seq_t *s, uint32_t pos, uint32_t P)
{
    return tick_q8(s, pos + P) - tick_q8(s, pos);
}

/* on the transport clock (clock_on): the phrase onto the first point of its period's grid at least `least` (samples
 * Q8) from now, counted from the song's step 1 (tick0), and the samples to it */
static uint32_t arp_regrid(seq_t *s, int t, uint32_t least)
{
    player_t *pl = &s->player[t];
    const uint32_t P = arp_ticks(s, t), nt = now_tick(s);
    const int32_t d = (int32_t)(nt - s->tick0);   /* ticks from step 1 to now: negative in a count-in */
    pl->arp_grid = 1;
    pl->arp_pos = nt + (d >= 0 ? (P - (uint32_t)d % P) % P : (uint32_t)-d % P);   /* (the first point at or after nt) */
    while (at_tick(s, pl->arp_pos) < (int32_t)least)   /* (at 0: only now_tick's rounding can put it there) */
        pl->arp_pos += P;
    return q8_clamp(at_tick(s, pl->arp_pos));
}

/* a new phrase: on the transport clock, the first point of the period's grid at or after now, counted from the song's
 * step 1 (tick0, bar 1's downbeat; the grid runs back into a count-in too, so a phrase begun there is on bar 1's phase
 * and heard at its next point in it — the downbeat itself unless the period lands sooner), and the samples to it (0
 * under an eighth of a period away: it
 * plays now, on that point); without it the phrase clock, from now */
static uint32_t arp_align(seq_t *s, int t)
{
    player_t *pl = &s->player[t];
    uint32_t Pq = arp_pq(s, 0, arp_ticks(s, t)), d;
    pl->arp_grid = 0;
    pl->arp_pos = 0;
    if (!clock_on(s))
        return 0;
    d = arp_regrid(s, t, 0);
    return d < Pq / 8u ? 0 : d;
}

/* the arp's base cycle: position k of the pattern's order over `total` notes (up, down, the two up-downs, as
 * played, converge: lowest, highest, second lowest, ..; diverge: that backwards, from the middle out) */
static int arp_base(int pat, int k, int total)
{
    switch (pat) {
    case 1: return total - 1 - k;                                  /* down */
    case 2: return k < total ? k : 2 * total - 2 - k;              /* up-down 1: the ends once */
    case 3: return k < total ? k : 2 * total - 1 - k;              /* up-down 2: the ends repeated */
    case 6: return k & 1 ? total - 1 - k / 2 : k / 2;              /* converge */
    case 7: k = total - 1 - k;                                     /* diverge */
            return k & 1 ? total - 1 - k / 2 : k / 2;
    default: return k;                                             /* up, as played */
    }
}

static int arp_cycle(int pat, int total)
{
    if (pat == 2)
        return total <= 1 ? 1 : 2 * total - 2;
    if (pat == 3)
        return 2 * total;
    return total;
}

/* the styles (TP_AP2, "a pattern within a pattern"): where in the base cycle the j-th note comes from.
 *   A: 1 2 1 3 1 4 ..  (the first note between every other)
 *   B: 1 3 2 4 3 5 ..  (pairs a third apart, climbing)
 *   C: 1 1 2 2 3 3 ..  (each note twice)
 *   D: 1 3 5 .. 2 4 6  (every other, then the ones skipped)
 *   E: 2 1 4 3 6 5 ..  (pairs reversed)
 *   F: 4 1 4 2 4 3 ..  (the last note between every other: a hi pedal on top with up) */
static int arp_style_pos(int style, uint32_t j, int cyc)
{
    int k = (int)(j % (uint32_t)cyc), h;
    if (cyc <= 1)
        return 0;
    switch (style) {
    case 1: return (j & 1u) ? 1 + (int)((j >> 1) % (uint32_t)(cyc - 1)) : 0;
    case 2: return (int)(((j >> 1) + (j & 1u) * 2u) % (uint32_t)cyc);
    case 3: return (int)((j >> 1) % (uint32_t)cyc);
    case 4:
        h = (cyc + 1) / 2;
        return k < h ? 2 * k : 2 * (k - h) + 1;
    case 5: return (k ^ 1) < cyc ? k ^ 1 : k;
    case 6: return (j & 1u) ? (int)((j >> 1) % (uint32_t)(cyc - 1)) : cyc - 1;
    default: return k;
    }
}

/* the arp's HITS (0 off: every step) spread over its STEPS, the first on the step it starts: 1 = the step due plays. A
 * step without one is a rest: the order waits there, so every note of the chord still has its turn */
static int arp_hit(seq_t *s, int t)
{
    player_t *pl = &s->player[t];
    const int hits = s_rup(s, t, PL_ARP), n = pl->arp_steps + 1, i = pl->arp_st % n;
    pl->arp_st = (uint8_t)((i + 1) % n);
    return !hits || eu_hit(hits, n, 0, i);
}
static int chord_at(const seq_t *s, const uint8_t *ch, int n, int key, uint8_t *out);
/* again: the first step chosen once more (arp_again), its note replaced where another is chosen now; its end, the next
 * step's time and the rest stay as they were */
static void arp_fire(seq_t *s, int t, int again, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    uint32_t P = arp_ticks(s, t), Pq = arp_pq(s, pl->arp_pos, P),   /* (the period from this note to the next) */
        carry = pl->arp_to_next < SEQ_DUE ? pl->arp_to_next : 0, gate;
    uint8_t list[32], ch[SN * 2];
    int n = 0, i, j, oct = s_pp(s, t, TP_P3), range, pat = s_pp(s, t, TP_P2), idx, note, total, cyc, style,
        len = s_pp(s, t, TP_AP1), glide = s_pp(s, t, TP_AP3), stereo = s_pp(s, t, TP_AP4);
    /* on the grid, so late that the next point would fire in this same pass (its countdown under SEQ_DUE, the due
     * test's own threshold: a stall, a tempo latched under the countdown): whole periods skipped to the last point
     * whose successor would not, nothing played (played, it and its successor would fire in one pass: two notes at one
     * time). A point less late plays now */
    if (!again && pl->arp_grid && clock_on(s) && at_tick(s, pl->arp_pos + P) < (int32_t)SEQ_DUE) {
        arp_off(s, t, o);
        do {
            pl->arp_pos += P;
            arp_hit(s, t);            /* (HITS keep their place on the grid) */
        } while (at_tick(s, pl->arp_pos + P) < (int32_t)SEQ_DUE);
        pl->arp_to_next = q8_clamp(at_tick(s, pl->arp_pos));   /* (a point's time is absolute: no live_less) */
        pl_mark(s, t);
        return;
    }
    for (i = 0; i < pl->nheld + pl->nsq; i++) {   /* the keys through the brain, then the step's notes (through it
                                                   * already); KEYS chords: the strum's chord on each key, and on a
                                                   * step's one note (as a strum track's step). A note once */
        const int key = i < pl->nheld, own = key ? pl->held[i] : pl->sq[i - pl->nheld];
        int m = 1, k;
        ch[0] = (uint8_t)own;
        if (pl->arp_chords && pl->nchord && (key || pl->nsq == 1))
            m = chord_at(s, pl->chord, pl->nchord, own, ch);
        for (k = 0; k < m; k++) {
            const uint8_t v = key ? (uint8_t)clamp_note(brain_note(s, t, ch[k])) : ch[k];
            for (j = 0; j < n && (list[j] != v || (key && !pl->arp_chords)); j++)
                ;                     /* (plain keys: each its own turn, as ever) */
            if (j == n && n < (int)sizeof list)
                list[n++] = v;
        }
    }
    if (!n) {
        arp_off(s, t, o);
        pl->arp_to_next = NEVER;
        pl_mark(s, t);
        pl->arp_grid = 0;
        pl->arp_pos = 0;
        return;
    }
    if (!again && !arp_hit(s, t))     /* (a rest: the note before it ends as its gate says, its off[] entry) */
        goto next;
    range = oct < 1 ? 1 : oct > 4 ? 4 : oct;
    if (pat != 4)                     /* sorted, unless as played */
        for (i = 1; i < n; i++) {
            uint8_t v = list[i];
            for (j = i; j > 0 && list[j - 1] > v; j--)
                list[j] = list[j - 1];
            list[j] = v;
        }
    total = n * range;
    style = s_pp(s, t, TP_AP2) > 6 ? 0 : s_pp(s, t, TP_AP2);
    if (pat == 5)                     /* random: the style has nothing to reorder */
        idx = (int)(rng_next(&s->rng) % (uint32_t)total);
    else {
        cyc = arp_cycle(pat, total);
        idx = arp_base(pat, arp_style_pos(style, again ? 0 : pl->arp_i, cyc), total);
        if (!again)
            pl->arp_i++;
    }
    note = clamp_note(list[idx % n] + 12 * (idx / n));
    if (again) {
        if (note + 1 == pl->arp_note)
            return;
        /* This tree keeps the gate in off[]. Keep its remaining time, already adjusted for look-ahead. */
        const seq_off_t *end = find_off(&s->t[t], TAG_ARP | (pl->arp_note - 1u), OFF_ARP);
        if (!end)
            return;
        gate = end->off_at;
    }
    arp_off(s, t, o);
    if (!again) {
        if (stereo) {                 /* ping-pong: narrow +-20, wide +-60 */
            arp_pan(s, t, (pl->arp_side ? -1 : 1) * (stereo >= 2 ? 60 : 20), o);
            pl->arp_side ^= 1;
        } else
            arp_pan(s, t, 0, o);
    }
    player_note_on(s, t, note, pl->arp_vel ? pl->arp_vel : 100, glide >= 2 ? 120 : glide == 1 ? 30 : 0,
                   TAG_ARP | (uint32_t)note, o);
    pl->arp_note = (uint8_t)(note + 1);
    pl->arp_att++;
    if (again) {
        add_off(s, t, TAG_ARP | (uint32_t)note, OFF_ARP, note, gate, o);
        return;
    }
    len = len < ARP_GATE_LO ? ARP_GATE_LO : len > 127 ? 127 : len;   /* ~1..100 % of the period: Pq * len / 127 with no
                                                                     * overflow, so 127 ends on the next note exactly
                                                                     * (upstream's Pq / 127 * len, up to 126 short) */
    gate = Pq / 127u * (uint32_t)len + Pq % 127u * (uint32_t)len / 127u;
    /* the note's end, an off[] entry: from the note, a length set at its on */
    add_off(s, t, TAG_ARP | (uint32_t)note, OFF_ARP, note, live_less(s, gate), o);
next:
    pl->arp_pos += P;
    if (pl->arp_grid && clock_on(s))  /* (a point's time is absolute: the look-ahead places it at its sequencer time, so
                                       * no live_less, which would take the lead off twice) */
        pl->arp_to_next = q8_clamp(at_tick(s, pl->arp_pos));
    else {                            /* the phrase clock (a phrase that lost the transport's stays on it) */
        pl->arp_grid = 0;
        pl->arp_to_next = live_less(s, carry + Pq);
    }
    pl_mark(s, t);
    pl->arp_first = pl->arp_first == ARP_ARMED ? (uint16_t)((pl->arp_to_next >> 16) + 1u) : 0;
}
/* a key joined the arp just after the first note a key started (a chord's keys never land together: E a moment before
 * C and G played E E G C): that step again with all of them, within 50 ms and while it sounds. Random has no first note
 * to put right */
static void arp_again(seq_t *s, int t, const seq_sink_t *o)
{
    const player_t *pl = &s->player[t];
    if (pl->arp_first && pl->arp_first != ARP_ARMED && pl->arp_note && s_pp(s, t, TP_P2) != 5 &&
        pl->arp_first - 1u - (pl->arp_to_next >> 16) <= SEQ_FS / 20u / 256u)
        arp_fire(s, t, 1, o);
}

/* the maestro: the chord moved so its lowest note is the key, in musical order (or reversed, or alternating,
 * or a random direction per strum), rolled: roll 63 = a note per sequencer step of the track, 0 = at once */
/* the remembered chord on KEY: its lowest note moved to the key and the rest by as many of the conductor's scale steps
 * (the harmonic field: a C triad gives C Dm Em F G Am Bdim on the C major keys; a note of it outside the scale keeps
 * its offset, so a learned C7 gives each degree's chord with a flat seventh); a key outside the scale, or the
 * chromatic scale: the chord as learned, moved in parallel. Returns the notes written to out (n) */
static int chord_at(const seq_t *s, const uint8_t *ch, int n, int key, uint8_t *out)
{
    int sc = s->brain_scale < NBS ? s->brain_scale : BS_MAJOR, k = s->brain_key % 12, lo = 128, i;
    uint16_t mask = scale_mask(sc);
    for (i = 0; i < n; i++)
        if (ch[i] < lo)
            lo = ch[i];
    if (sc != BS_CHROMATIC && in_scale(key, k, mask) && in_scale(lo, k, mask)) {
        int steps = note_to_deg(key, k, mask) - note_to_deg(lo, k, mask);
        for (i = 0; i < n; i++) {
            int d = note_to_deg(ch[i], k, mask);
            out[i] = (uint8_t)clamp_note(deg_to_note(d + steps, k, mask) + ch[i] - deg_to_note(d, k, mask));
        }
    } else
        for (i = 0; i < n; i++)
            out[i] = (uint8_t)clamp_note(ch[i] - lo + key);
    return n;
}
/* strum's CHORD shape (chords.h) on key: a scale shape a step of the conductor's scale at a time from the key (a key off
 * the scale: from its nearest step, moved back onto the key), a fixed one by semitones; cond, the conductor's chord,
 * each note at its first place at or above the key (the key picks the voicing; no chord yet: the triad; LOOM
 * 571e292b). Its notes into at */
static int chord_shape(const seq_t *s, int shape, int key, uint8_t *at)
{
    if (shape == CH_COND) {
        const uint32_t w = s->brain_chord;        /* (one read: a chord never changes halfway through) */
        int n = 0;
        for (int i = 0; i < SN; i++) {
            const int c = (int)(w >> (8 * i) & 0xFFu);
            if (c)
                at[n++] = (uint8_t)clamp_note(key + mod12(c - key));
        }
        if (n)
            return n;
        shape = CH_TRIAD;
    }
    if (shape >= CH_FIXED && shape < CH_COND) {
        const uint8_t *c = CH_SEMI[shape - CH_FIXED];
        for (int i = 0; i < c[0]; i++)
            at[i] = (uint8_t)clamp_note(key + c[1 + i]);
        return c[0];
    }
    {
        const int sc = s->brain_scale < NBS && s->brain_scale != BS_CHROMATIC ? s->brain_scale : BS_MAJOR, k = s->brain_key % 12;
        const uint16_t mask = scale_mask(sc);
        const uint8_t *c = CH_STEPS[(shape - CH_TRIAD) % (CH_FIXED - 1)];
        const int d = note_to_deg(key, k, mask), sh = key - deg_to_note(d, k, mask);
        for (int i = 0; i < c[0]; i++)
            at[i] = (uint8_t)clamp_note(deg_to_note(d + c[1 + i], k, mask) + sh);
        return c[0];
    }
}
static void maestro_play(seq_t *s, int t, int key, int vel, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    const int shape = s_pp(s, t, TP_P3);
    int n = pl->nchord, i, j, pat = s_pp(s, t, TP_P2), roll = s_pp(s, t, TP_P1), down;
    uint8_t list[SN * 2], at[SN * 2];
    sounding_off(s, t, o);
    if (shape > CH_HELD && shape < NCHORD)      /* (CHORD turned to a shape: it, whatever was held) */
        n = chord_shape(s, shape, key, at);
    else {
        if (!n)
            return;
        chord_at(s, pl->chord, n, key, at);
    }
    for (i = 0; i < n; i++) {         /* the chord on the key (chord_at), sorted up */
        uint8_t v = at[i];
        for (j = i; j > 0 && list[j - 1] > v; j--)
            list[j] = list[j - 1];
        list[j] = v;
    }
    down = pat == 1 || (pat == 2 && !(pl->arp_dir ^= 1)) || (pat == 3 && (rng_next(&s->rng) & 1u));   /* up-down: up first */
    if (down)
        for (i = 0; i < n / 2; i++) {
            uint8_t v = list[i];
            list[i] = list[n - 1 - i];
            list[n - 1 - i] = v;
        }
    for (i = 0; i < n; i++)
        pl->roll[i] = list[i];
    pl->nroll = (uint8_t)n;
    pl->roll_i = 0;
    pl->roll_vel = (uint8_t)vel;
    pl->maestro_root = (uint8_t)key;
    if (!roll) {
        for (i = 0; i < n; i++) {
            player_note_on(s, t, list[i], vel, 0, TAG_PLAYER | list[i], o);
            sounding_add(pl, list[i]);
        }
        pl->nroll = 0;
        pl->roll_to_next = NEVER;
    } else
        pl->roll_to_next = 0;         /* the first note now, the rest spaced by the roll */
    pl_mark(s, t);
}

/* strum: keys held together become its chord (the lowest eight, from the bottom) and sound as held: the strum
 * the first key started stops, the held keys play */
static void strum_learn(seq_t *s, int t, int raw, int vel, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    int n = 0, note;
    sounding_off(s, t, o);
    for (note = 0; note < 128 && n < SN * 2; note++)
        if (pl->phys[note >> 5] >> (note & 31) & 1u)
            pl->chord[n++] = (uint8_t)note;
    pl->nchord = (uint8_t)n;
    for (int i = 0; i < n; i++) {
        int sh = raw ? pl->chord[i] : clamp_note(brain_note(s, t, pl->chord[i]));
        player_note_on(s, t, sh, vel, 0, TAG_PLAYER | (uint32_t)sh, o);
        sounding_add(pl, sh);
    }
    pl->maestro_root = pl->chord[0];
}

static void roll_fire(seq_t *s, int t, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    uint32_t carry = pl->roll_to_next < SEQ_DUE ? pl->roll_to_next : 0;
    int roll = s_pp(s, t, TP_P1), note;
    if (roll > 63)
        roll = 63;
    if (pl->roll_i >= pl->nroll) {
        pl->roll_to_next = NEVER;
        pl_mark(s, t);
        pl->nroll = 0;
        return;
    }
    note = pl->roll[pl->roll_i++];
    player_note_on(s, t, note, pl->roll_vel, 0, TAG_PLAYER | (uint32_t)note, o);
    sounding_add(pl, note);
    if (pl->roll_i >= pl->nroll) {
        pl->roll_to_next = NEVER;
        pl->nroll = 0;
    } else {                          /* roll / 63 of the track's step between the notes, from the first: note i of it
                                       * at i * roll / 63 of the step at the tempo now */
        uint32_t span = seq_step_q8(s, t), i = (uint32_t)pl->roll_i * (uint32_t)roll;
        pl->roll_to_next = live_less(s, carry + frac_q8(span, i, 63u) - frac_q8(span, i - (uint32_t)roll, 63u));
    }
    pl_mark(s, t);
}

/* a step on an arp track: its notes join the keys held, for the step's length (the next step's replace them: one
 * entry, TAG_STEPARP, so a step's insert moves the one before it rather than outliving it) */
static void step_arp(seq_t *s, int t, const uint8_t *nt, int n, int vel, uint32_t len_q8, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    int i;
    for (i = 0; i < n && i < SN; i++)
        pl->sq[i] = nt[i];
    pl->nsq = (uint8_t)i;
    add_off(s, t, TAG_STEPARP, OFF_STEPARP, 0, len_q8, o);
    if (!pl->nheld)
        pl->arp_vel = (uint8_t)vel;
    if (pl->arp_to_next == NEVER) {   /* the arp starts on the step */
        pl->arp_first = 0;
        pl->arp_i = 0;
        pl->arp_st = 0;
        pl->arp_grid = 0;
        pl->arp_pos = 0;
        pl->arp_to_next = 0;
        pl->arp_sp = (uint8_t)(arp_speed(s, t) + 1);
        pl_mark(s, t);
    }
}

/* a step's notes end (its off[] entry's firing, before the next step): the arp's feed goes, and with no key held
 * the arp stops with it */
static void step_arp_end(seq_t *s, int t, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    pl->nsq = 0;
    if (!pl->nheld) {
        arp_off(s, t, o);
        pl->arp_to_next = NEVER;
        pl_mark(s, t);
        pl->arp_grid = 0;
        pl->arp_pos = 0;
        pl->arp_i = 0;
    }
}

/* a step on a strum track: its chord strummed (one note: the strum's chord from it, as a key plays it), in the
 * strum's direction, rolled by its roll; every note ends with the step's length */
static void step_strum(seq_t *s, int t, const uint8_t *nt, int n, int vel, uint32_t len_q8, uint32_t tag,
                       const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    seq_off_t *prev;
    int i, j, m = 0, pat = s_pp(s, t, TP_P2), roll = s_pp(s, t, TP_P1), down;
    uint8_t list[SN * 2];
    const int shape = s_pp(s, t, TP_P3);
    if (n == 1 && shape > CH_HELD && shape < NCHORD)   /* a step's one note: KNOB 4's shape on it, as a key plays it */
        m = chord_shape(s, shape, nt[0], list);
    else if (n == 1 && pl->nchord)                /* (held: the chord held, on it: chord_at) */
        m = chord_at(s, pl->chord, pl->nchord, nt[0], list);
    else
        for (i = 0; i < n && m < SN * 2; i++)
            list[m++] = nt[i];
    for (i = 1; i < m; i++) {         /* sorted up */
        uint8_t v = list[i];
        for (j = i; j > 0 && list[j - 1] > v; j--)
            list[j] = list[j - 1];
        list[j] = v;
    }
    down = pat == 1 || (pat == 2 && !(pl->arp_dir ^= 1)) || (pat == 3 && (rng_next(&s->rng) & 1u));
    if (down)
        for (i = 0; i < m / 2; i++) {
            uint8_t v = list[i];
            list[i] = list[m - 1 - i];
            list[m - 1 - i] = v;
        }
    prev = find_off(&s->t[t], pl->sroll_tag, OFF_SROLL);
    if (prev)
        fire_off(s, t, prev, o);      /* the previous roll's chord end: its roll is over (nothing sounds at it) */
    if (roll <= 0) {
        for (i = 0; i < m; i++)
            emit_note(s, t, list[i], vel, 0, tag + (uint32_t)i, len_q8, o);
        pl->nsroll = 0;
        pl->sroll_to_next = NEVER;
        pl_mark(s, t);
        return;
    }
    for (i = 0; i < m; i++)
        pl->sroll[i] = list[i];
    pl->nsroll = (uint8_t)m;
    pl->sroll_i = 0;
    pl->sroll_vel = (uint8_t)vel;
    pl->sroll_amt = (uint8_t)(roll > 63 ? 63 : roll);   /* (the roll the step began with: its notes' own gaps) */
    pl->sroll_span = s->t[t].span_q8;                   /* (the step's span as it fired, frozen for them) */
    pl->sroll_tag = tag;
    pl->sroll_to_next = 0;            /* the first note now (the players run right after the steps) */
    pl_mark(s, t);
    /* the chord's end: its notes' off is max(this, L / 4). One entry, found by the tag now current (a strum's insert
     * moves the one before it, so a punch loop replaying a step reuses it: correct); it fires nothing. The off table's
     * SEQ_DUE floor (add_off) is the one place this is not the field it replaced: a chord under 8 samples would keep
     * them, and a strum's chord is a quarter step or more (len_of's L / 4 x >= 1), so it cannot be that short */
    add_off(s, t, tag, OFF_SROLL, 0, len_q8, o);
}

static void step_roll_fire(seq_t *s, int t, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    uint32_t carry = pl->sroll_to_next < SEQ_DUE ? pl->sroll_to_next : 0, L = seq_step_q8(s, t), left = L / 4u;
    seq_off_t *end;
    if (pl->sroll_i >= pl->nsroll) {
        pl->sroll_to_next = NEVER;
        pl_mark(s, t);
        pl->nsroll = 0;
        return;
    }
    /* the chord's end while its entry is there (a note rolled past it, or with the entry fired early to make room,
     * is a quarter of the step long) */
    if ((end = find_off(&s->t[t], pl->sroll_tag, OFF_SROLL)) != 0 && end->off_at > left)
        left = end->off_at;
    emit_note(s, t, pl->sroll[pl->sroll_i], pl->sroll_vel, 0, pl->sroll_tag + pl->sroll_i, left, o);
    if (++pl->sroll_i >= pl->nsroll) {
        pl->sroll_to_next = NEVER;
        pl->nsroll = 0;
    } else {                          /* the roll's own span and amount: note i of it at i * roll / 63 of the span,
                                       * its notes telescoping to the first plus its fraction */
        uint32_t i = (uint32_t)pl->sroll_i * (uint32_t)pl->sroll_amt,
                 j = ((uint32_t)pl->sroll_i - 1u) * (uint32_t)pl->sroll_amt;
        pl->sroll_to_next = carry + frac_q8(pl->sroll_span, i, 63u) - frac_q8(pl->sroll_span, j, 63u);
    }
    pl_mark(s, t);
}

/* ---------------------------------------------------- the deadlines, one list --- */
/* Every countdown the sequencer keeps, in the order seq_advance fires what falls on one sample (spec §3): the
 * sixteenth; then each track's pending note-offs -- every sounding note's end, the arp's and a step's and a step
 * roll's chord's among them (OFF_*) -- its step and its step's subdivisions, the aux tracks before the instrument
 * tracks (the fire loop's brain_src order: their steps set what the others hear); then the players' -- the arp's next
 * note, a live roll's, a step roll's -- and last the MIDI clock out's, after the due loop.
 * One entry per countdown, X(min, dec, fire, guard, field, fire_fn):
 *   min      how it joins seq_until_event's minimum: SD_MIN_EVENT (the single next event), SD_MIN_OFFS (a track's
 *            notes' ends: its own minimum, joined to the event after it unless it is SEQ_NEAR or more later), SD_NONE
 *            (not a deadline the engine waits for)
 *   dec      the countdown pass's form: SD_DEC_COUNT, SD_DEC_OFFS (a track's table, through off_mask), SD_DEC_SUB (a
 *            track's next subdivision and a kit's sounds', through ksub), SD_DEC_SIGNED (the MIDI clock's: signed, so
 *            a tick keeps its lateness, and never clamped)
 *   fire     the due loop's form: SD_FIRE_COUNT (due under SEQ_DUE, then fire_fn), SD_FIRE_STEP / SD_FIRE_SUB (the
 *            profiler's timing), SD_FIRE_OFFS (the lowest off_at first, the mask read again past each), SD_FIRE_ARP /
 *            SD_FIRE_ROLL (what a key from MIDI in starts stays quiet), SD_FIRE_SIX, SD_FIRE_CLK or SD_NONE
 *   guard    what the passes read it under: SD_ANY (with the transport stopped too: the players' and the offs'),
 *            SD_PLAYING, SD_SEND (the MIDI clock out's own gate)
 *   field    the countdown (the offs' entry: its table, read with its companion off_mask)
 *   fire_fn  what fires it
 * SEQ_DEADLINES is the whole list; the four groups are also the sites the passes expand them at, since each owner's
 * entries are fired inside that owner's loop: the sixteenth at the head of the due loop, a track's inside its
 * per-track loop, a player's inside players_fire (and so players_due, the live path), the MIDI clock out's after the
 * loop -- a tick left due by a stretch's end fires there once, where in the loop it could fire twice at one sample.
 * The countdown pass decrements every deadline unconditionally: a stopped track's is NEVER (nothing to count) and a
 * player's runs with the transport stopped. Only the MIDI clock out's form carries a gate, as its line always has: it
 * counts over the whole period, not only while a tick is due. */
#define SEQ_SIX_DEADLINES(X) \
    /* the sixteenth: the clock itself (its tail sets six_cur, which every position is measured in) */ \
    X(SD_MIN_EVENT, SD_DEC_COUNT, SD_FIRE_SIX, SD_PLAYING, s->six_to_next, six_tick)

#define SEQ_TRACK_DEADLINES(X) \
    /* a track's pending note-offs: one per sounding note, samples from its on, fired before what they unblock */ \
    X(SD_MIN_OFFS, SD_DEC_OFFS, SD_FIRE_OFFS, SD_ANY, tr->off, fire_off) \
    /* its step: on its grid position, at its own offset */ \
    X(SD_MIN_EVENT, SD_DEC_COUNT, SD_FIRE_STEP, SD_PLAYING, tr->to_next, fire_step) \
    /* its next subdivision (a ratchet, a flam's own hit; a kit's: the soonest of its sounds', kit_sub_next) */ \
    X(SD_MIN_EVENT, SD_DEC_SUB, SD_FIRE_SUB, SD_PLAYING, tr->sub_to_next, fire_sub)

#define SEQ_PLAYER_DEADLINES(X) \
    /* the arp's next note */ \
    X(SD_MIN_EVENT, SD_DEC_COUNT, SD_FIRE_ARP, SD_ANY, pl->arp_to_next, arp_fire) \
    /* a live roll's next note */ \
    X(SD_MIN_EVENT, SD_DEC_COUNT, SD_FIRE_ROLL, SD_ANY, pl->roll_to_next, roll_fire) \
    /* a step roll's next note */ \
    X(SD_MIN_EVENT, SD_DEC_COUNT, SD_FIRE_COUNT, SD_ANY, pl->sroll_to_next, step_roll_fire)

#define SEQ_CLK_DEADLINES(X) \
    /* the MIDI clock out's next tick: its position on the grid, at its own sign (a tick waits for a stretch's end) */ \
    X(SD_NONE, SD_DEC_SIGNED, SD_FIRE_CLK, SD_SEND, s->clk_to_next, clk_tick)

#define SEQ_DEADLINES(X) \
    SEQ_SIX_DEADLINES(X) SEQ_TRACK_DEADLINES(X) SEQ_PLAYER_DEADLINES(X) SEQ_CLK_DEADLINES(X)

/* the countdown variables the min handlers write */
#define SD_M  m                              /* the next event */
#define SD_MO mo                             /* the note-ends (an off may wait for the event just after it) */
/* the guards: what the passes read an entry under */
#define SD_ANY     1
#define SD_PLAYING (s->playing)
#define SD_SEND    (s->clock == SEQ_CLK_SEND && clock_on(s))

/* seq_until_event's minimum */
#define SD_MIN_EVENT(field)   if ((field) != NEVER && (e = (field) >> 8) < SD_M) SD_M = e
/* the offs': its field is the table, whose off_at is never NEVER (add_off's SEQ_DUE floor). The step roll's chord end
 * fires nothing, so it must not cut a stretch (a strum's chord end would wake the engine for no event) */
#define SD_MIN_OFFS(field)    do { \
        uint32_t sd; \
        for (sd = tr->off_mask; sd; sd &= sd - 1u) { \
            int oi = __builtin_ctz(sd); \
            if ((field)[oi].kind != OFF_SROLL && (e = (field)[oi].off_at >> 8) < SD_MO) SD_MO = e; \
        } \
    } while (0)
/* the countdown pass */
#define SD_DEC_COUNT(field)  dec(&(field), dq)
#define SD_DEC_OFFS(field)   do { \
        uint32_t sd; \
        for (sd = tr->off_mask; sd; sd &= sd - 1u) \
            dec(&(field)[__builtin_ctz(sd)].off_at, dq); \
    } while (0)
#define SD_DEC_SUB(field)    do { \
        uint32_t sd; \
        dec(&(field), dq); \
        if (t < NTRK) \
            for (sd = s->ksub[t]; sd; sd &= sd - 1u) \
                dec(&s->krt[t][__builtin_ctz(sd)].sub, dq); \
    } while (0)
/* the MIDI clock out's: the send's own gate (the countdown runs over the whole period, not only while a tick is
 * due); it waits for a stretch's end and is not clamped, so a late tick keeps its lateness and the next is on time */
#define SD_DEC_SIGNED(field) if (s->clock == SEQ_CLK_SEND && clock_on(s)) (field) -= (int32_t)dq
/* the due loop */
#define SD_FIRE_COUNT(field, fn) do { \
        if ((field) < SEQ_DUE) { \
            fn(s, t, o); \
            fired = 1; \
        } \
    } while (0)
/* the offs the step supersedes: a step's notes' end due at its own step fires after that step, which replaces it
 * when it has notes (as it overwrote the field it used to be). Before the step it would stop the arp and restart its
 * pattern at the boundary; deferred to the next pass, the arp's one more note would play first */
#define SD_FIRE_OFFS_LATE() do { \
        seq_off_t *so = find_off(tr, TAG_STEPARP, OFF_STEPARP); \
        if (so && so->off_at < SEQ_DUE) { \
            fire_off(s, t, so, o); \
            fired = 1; \
        } \
    } while (0)
#define SD_FIRE_STEP(field, fn) do { \
        if ((field) < SEQ_DUE) { \
            SQ_T(q1); \
            fn(s, t, o); \
            SQ_ADD(1, q1); \
            SD_FIRE_OFFS_LATE(); \
            fired = 1; \
        } \
    } while (0)
#define SD_FIRE_SUB(field, fn) do { \
        if ((field) < SEQ_DUE) { \
            SQ_T(q2); \
            fn(s, t, o); \
            SQ_ADD(2, q2); \
            fired = 1; \
        } \
    } while (0)
#define SD_FIRE_OFFS(field, fn) do { \
        uint32_t sd = tr->off_mask; \
        while (sd) {   /* the pending ones, lowest first; the mask read again past each: as the scan was */ \
            int oi = __builtin_ctz(sd); \
            /* a step's notes' end waits for the step due in this same call (SD_FIRE_OFFS_LATE, right after it) */ \
            if ((field)[oi].off_at < SEQ_DUE && \
                !((field)[oi].kind == OFF_STEPARP && s->playing && tr->to_next < SEQ_DUE)) { \
                fn(s, t, &(field)[oi], o); \
                fired = 1; \
            } \
            sd = tr->off_mask & ~((2u << oi) - 1u); \
        } \
    } while (0)
#define SD_FIRE_ARP(field, fn) do { \
        if ((field) < SEQ_DUE) { \
            s->quiet = pl->quiet && pl->nheld;   /* keys from MIDI in: the arp's notes stay in (a step's go out) */ \
            fn(s, t, 0, o); \
            s->quiet = 0; \
            fired = 1; \
        } \
    } while (0)
#define SD_FIRE_ROLL(field, fn) do { \
        if ((field) < SEQ_DUE) { \
            s->quiet = pl->quiet;        /* (the maestro's roll: always a key's) */ \
            fn(s, t, o); \
            s->quiet = 0; \
            fired = 1; \
        } \
    } while (0)
#define SD_FIRE_SIX(field, fn) do { \
        if ((field) < SEQ_DUE) {   /* the sixteenth first: its bar may restart tracks */ \
            SQ_T(q0); \
            fn(s, o); \
            if (s->tempo_new) \
                retime_tempo(s); \
            SQ_ADD(0, q0); \
            fired = 1; \
        } \
    } while (0)
#define SD_FIRE_CLK(field, fn) if ((field) < (int32_t)SEQ_DUE) fn(s, o)
/* an entry a pass does not read */
#define SD_NONE(...) ((void)0)

/* the sites: what each pass keeps of an entry (one complete statement each: the list emits them one after another) */
#define SD_MIN_ENTRY(min, dec, fire, guard, field, fire_fn) \
    do { if (guard) { min(field); } } while (0);
#define SD_DEC_ENTRY(min, dec, fire, guard, field, fire_fn) \
    do { dec(field); } while (0);
#define SD_FIRE_ENTRY(min, dec, fire, guard, field, fire_fn) \
    do { if (guard) { fire(field, fire_fn); } } while (0);

/* the players' notes due now, every player in turn (seq_advance's loop and a live key's, one copy): 1 if any fired */
static int players_fire(seq_t *s, const seq_sink_t *o)
{
    int fired = 0;
    uint8_t m = s->pl_pend;
    while (m) {
        const int t = __builtin_ctz(m);
        player_t *pl = &s->player[t];
        m &= (uint8_t)(m - 1u);
        SEQ_PLAYER_DEADLINES(SD_FIRE_ENTRY)
    }
    return fired;
}

/* the keys down of a player that plays them itself (off, random: the others' notes are in sounding[]) let go: each the
 * note its press played, whatever the conductor plays now */
static void keys_direct_off(seq_t *s, int t, int player, const seq_sink_t *o)
{
    if (player == PL_OFF || player == PL_RAND)
        for (int n = 0; n < 128; n++)
            if (s->player[t].phys[n >> 5] >> (n & 31) & 1u)
                player_note_off(s, t, s->heard[n & 127], TAG_KEY | (uint32_t)n, o);
}
static void pedal_set(seq_t *s, int t, int on, int player, const seq_sink_t *o);
/* track t's player is ty now (KNOB 1, or a lock as its step starts: lock_send): the old player's notes go, the new
 * one starts fresh */
static void player_switch(seq_t *s, int t, int ty, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    if (pl->pedal) {                  /* (the old player's pedal notes go; the pedal stays down) */
        pedal_set(s, t, 0, pl->type_seen, o);
        pl->pedal = 1;
    }
    keys_direct_off(s, t, pl->type_seen, o);
    sounding_off(s, t, o);
    arp_stop(s, t, o);
    pl->nsroll = 0;
    pl->sroll_to_next = NEVER;
    pl_mark(s, t);
    s->t[t].st_seed_pit = st_hash(0x1234567u ^ (uint32_t)(t + 1) * 0x9E3779B9u);
    s->t[t].st_seed_rh = st_hash(0x89ABCDEFu ^ (uint32_t)(t + 1) * 0x85EBCA6Bu);
    s->t[t].st_cycle = s->t[t].st_cyc = s->t[t].st_step = 0;
    s->t[t].st_pool_epoch = 0;
    s->t[t].st_pool_lane = 0xFF;
    pl->type_seen = (uint8_t)ty;
}
/* a player with keys or notes: its rate as it is now */
static __attribute__((noinline)) void arp_follow_rate(seq_t *s, int t, uint32_t locked)
{
    player_t *pl = &s->player[t];
    uint8_t sp;
    if (!locked) {
        const int spv = s->par[t][TP_P1];
        sp = (uint8_t)((spv > NARPSPD - 1 ? NARPSPD - 1 : spv) + 1);
    } else {
        sp = (uint8_t)(arp_speed(s, t) + 1);
    }
    if (sp != pl->arp_sp) {       /* the arp's rate changed (or the transport started): a phrase on keys goes on
                                   * from the new rate's next point, so it is on the beat again (upstream
                                   * 61d9f9ab: arp_pos + P from the old rate's point stayed off it for good). A
                                   * note due in the next 3 ms plays first, and this waits for it */
        if (pl->arp_to_next == NEVER || !pl->nheld || !clock_on(s))
            pl->arp_sp = sp;      /* (nothing on the grid to move) */
        else if (pl->arp_to_next > (128u << 8)) {
            pl->arp_sp = sp;
            pl->arp_first = 0;
            pl->arp_to_next = arp_regrid(s, t, s->step_tick ? 128u << 8 : 0);
            pl_mark(s, t);
        }
    }
}
/* its type or its latch changed */
static __attribute__((noinline)) void player_follow(seq_t *s, int t, int ty, int la, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    if (ty != pl->type_seen) {
        player_switch(s, t, ty, o);
        pl->latch_seen = (uint8_t)la;
    } else {
        pl->latch_seen = (uint8_t)la;
        if (la || pl->nphys)
            return;
        if (ty == PL_ARP && pl->latched) {
            pl->latched = 0;
            pl->nheld = 0;
            if (!pl->nsq)
                arp_stop(s, t, o);
        } else if (ty == PL_STRUM)
            sounding_off(s, t, o);
    }
}
/* a track's player changed (or its latch turned off, no key down) while its notes sound: they go */
static void players_follow_par(seq_t *s, const seq_sink_t *o)
{
    int t;
    const uint8_t locked = s->pl_lock_trk;
    for (t = 0; t < NTRK; t++) {
        player_t *pl = &s->player[t];
        int ty, la;
        if (!(locked >> t & 1u)) {
            ty = s->par[t][TP_PLAYER];
            la = s->par[t][TP_P4] != 0;
        } else {
            ty = s_player(s, t);
            la = s_pp(s, t, TP_P4) != 0;
        }
        if (pl->nheld || pl->nsq || pl->arp_to_next != NEVER)
            arp_follow_rate(s, t, locked >> t & 1u);
        if (ty != pl->type_seen || la != pl->latch_seen)
            player_follow(s, t, ty, la, o);
    }
}

static void phys_set(uint32_t *phys, uint8_t *nphys, int note, int on)
{
    uint32_t b = 1u << (note & 31);
    int had = (phys[note >> 5] & b) != 0;
    if (on && !had) {
        phys[note >> 5] |= b;
        if (nphys)
            (*nphys)++;
    } else if (!on && had) {
        phys[note >> 5] &= ~b;
        if (nphys)
            (*nphys)--;
    }
}

/* ----------------------------------------------------------- recording --- */
/* a recorded key onto step p of track t (st): a kit's sound added (the velocity, length and nudge only on an empty
 * step), a note track's note onto an empty step or beside the step's notes (once, while a slot is free); then the key's
 * held slot, whose release gives the step its length (rec_key_off). rec_key_on's and rec_step1's one write */
static void rec_write(seq_t *s, int t, step_t *st, int p, int note, int vel, int nudge)
{
    int i;
    s->rec_used = 1;                  /* (the take has written something: its REC press is not a tap, ui/transport.c rec_up) */
    if (is_drum(s, t)) {
        if (step_blank(st)) {
            st->vel = (uint8_t)vel;
            st->len = 0;
            st->nudge = (int8_t)nudge;
        }
        if (kit_add(st, note))
            kit_rec_fresh(s, t, p, note);
    } else if (step_blank(st)) {
        st->note[0] = (uint8_t)note;
        st->vel = (uint8_t)vel;
        st->len = 0;
        st->nudge = (int8_t)nudge;
    } else {
        for (i = 0; i < SN; i++)
            if (st->note[i] == note)
                break;
        if (i == SN)
            for (i = 0; i < SN; i++)
                if (!st->note[i]) {
                    st->note[i] = (uint8_t)note;
                    break;
                }
    }
    for (i = 0; i < 8; i++)
        if (!s->rec_note[i]) {
            s->rec_note[i] = (uint8_t)note;
            s->rec_dest[i] = (uint8_t)(t * NPATT + s->ppat[t]);   /* (where it is written, kept to the release: a
                                       * scene or pattern change between them moves ppat; the index, not a step
                                       * pointer, as a pattern's page can move) */
            s->rec_step[i] = (uint8_t)p;
            s->rec_age[i] = 0;
            s->rec_any |= (uint8_t)(1u << i);
            break;
        }
}

/* live recording: the key into the track's pattern at the quantised step */
static void rec_key_on(seq_t *s, int t, int note, int vel)
{
    tpat_t *tp = tpat(s, t);
    if (trk_off(s, t))
        return;                       /* (its scene's "-": nothing written; the key still sounds, key_in) */
    if (t == s->rec_target)
        s->ext_noted = 1;              /* (the take has a note: from here a pattern may grow, extend and auto) */
    seq_trk_t *tr = &s->t[t];
    uint32_t L = tr->step_q8 ? tr->step_q8 : seq_step_q8(s, t);
    int p = tr->pos, i, q = tp->quant > 100 ? 100 : tp->quant;
    int32_t age = (int32_t)(tr->age > L ? L : tr->age) - (int32_t)s->ahead, ticks;
    int early = 0, own = 0, own_p = -1;
    step_t *st;
    if (!tr->started)
        return;
    if (age < 0) {                    /* (the look-ahead: this step has not sounded yet; the key came in the one
                                       * before, which is what the player heard) */
        p = step_before(s, t, tp, p);
        age += (int32_t)L;
        if (age < 0)
            age = 0;
    }
    if ((uint32_t)age > L / 2u) {     /* nearer the next step */
        p = step_after(s, t, tp, p);
        age -= (int32_t)L;
        early = 1;
    }
    ticks = age * PPS / (int32_t)L;
    ticks = sdiv100(ticks * (100 - q));
    ticks = ticks < -12 ? -12 : ticks > 12 ? 12 : ticks;
    if (is_drum(s, t)) {              /* (a drum with a length of its own: the step of its own that plays then, the
                                       * look-ahead's one before or an early key's next, as the pattern's) */
        const int at = drum_at(s, t, note - 1, &own);
        if (at >= 0)
            own_p = (at + (p == tr->pos ? 0 : early ? 1 : own - 1)) % own;
    }
    if (early && t < NTRK)            /* (the key sounds now: the step, still to come, leaves it out) */
        skip_add(tr, p, note, is_drum(s, t));
    if (own_p >= 0) {                 /* (its own playhead's: REPLACE spares it there, rec_own_pass) */
        p = own_p;
        if (t == s->rec_target)
            s->rec_dw[note - 1][p >> 5 & 1] |= 1u << (p & 31);
    }
    st = rec_st(s, t, s->ppat[t] % NPATT, p);
    if (own_p < 0 && !(s->rec_written[t][p >> 5 & 1] >> (p & 31) & 1u) &&
        (t == AUX_BRAIN || (s->rec_replace && t == s->rec_target))) {
        const uint32_t keep = is_drum(s, t) ? drum_own(s, t, dlen_lane(s, t)) : 0;
        if (keep)                     /* (replace on a kit: the sounds that go with the pattern; one of its own length
                                       * is its own playhead's) */
            kit_set(st, kit_mask(st) & keep);
        else
            for (i = 0; i < SN; i++)  /* a new chord on the conductor (or replace): the step's old notes go */
                st->note[i] = 0;
    }
    if (own_p < 0)
        s->rec_written[t][p >> 5 & 1] |= 1u << (p & 31);
    rec_write(s, t, st, p, note, vel, ticks);
}

static void rec_key_off(seq_t *s, int t, int note)
{
    int i, j;
    for (i = 0; i < 8; i++) {
        if (s->rec_note[i] != note || s->rec_dest[i] / NPATT != t)
            continue;
        s->rec_note[i] = 0;
        s->rec_any &= (uint8_t)~(1u << i);
        {                                         /* (rec_step: a step 0..255, always one) */
            const int pat = s->rec_dest[i] % NPATT;
            tpat_t *tp = &s->P->pat[t][pat];
            if (!pat_has(tp, s->rec_step[i]))
                return;                          /* (a page cleared meanwhile stays free) */
            const step_t *st = pat_st(s->P, tp, s->rec_step[i]);
            uint32_t L = s->ppat[t] == pat && s->t[t].step_q8 ? s->t[t].step_q8 : seq_step_q8_tp(s, tp);
            int len = (int)((s->rec_age[i] + L / 8u) / (L / 4u)), most = pat_len(tp) * 4;   /* quarter steps, rounded */
            len = step_len_code(len > most ? most : len);   /* (as long as the pattern at most) */
            for (j = 0; j < SN; j++)
                if (is_drum(s, t) ? kit_has(st, note) : st->note[j] == note) {
                    rec_st(s, t, pat, s->rec_step[i])->len = (uint8_t)len;
                    break;
                }
        }
        return;
    }
}

/* every track's step 1 due: at the sixteenth six_n (the one firing: the count-in's end fires up to SEQ_NEAR early, as
 * a bar line does), and with own, at its step's own late offset (the start: step 1 nudged or grooved late plays late,
 * one early plays at once). Without own (the first key of a recording: its step plays now). Its pattern's step 1 is
 * behind it by the steps a start from a bar skips, so resync and the punch loop count from that step 1. cont: a
 * continue, each track from where it was, now, its phase kept (its step count since step 1) */
static void tracks_go(seq_t *s, int own, int cont)
{
    int t;
    uint32_t now6 = 24u * s->six_n;
    for (t = 0; t < NSEQT; t++) {
        seq_trk_t *tr = &s->t[t];
        int32_t off = 0;
        tr->none = (uint8_t)trk_off(s, t);   /* (its scene's "-": still, step_at) */
        if (cont) {
            uint32_t d = now6 - tr->pos_tick;
            tr->org_tick += d;
        } else {
            const tpat_t *tp = tpat(s, t);
            int p = tr->start_at ? tr->start_at - 1 : dir_start_tp(tp);
            if (own) {
                off = step_off(s, t, p, seq_step_q8(s, t));
                if (off < 0)
                    off = 0;
            }
            tr->org_tick = now6 - (TP_DIR(tp) == DIR_FWD ? (uint32_t)(p - loop_from(tp)) : tr->start_at ? dir_count_at(tp, p) : 0u) *
                                      step_ticks(tp);
        }
        step_at(s, t, now6, off, 0);
    }
}

/* the first key after REC + PLAY: the transport starts now, with the key on step 1 of its track (the step
 * fires right after and skips this note: the key itself is its sound) */
static void rec_step1(seq_t *s, int t, int note, int vel, int nudge)   /* the note onto step 1, sounding once */
{
    if (trk_off(s, t))
        return;                       /* (its scene's "-": nothing written; rec_go's transport starts all the same) */
    if (t == s->rec_target)
        s->ext_noted = 1;              /* (the take has a note: rec_key_on) */
    rec_write(s, t, rec_st(s, t, s->ppat[t] % NPATT, 0), 0, note, vel, nudge);
    skip_add(&s->t[t], 0, note, is_drum(s, t));
}

static void rec_go(seq_t *s, int t, int note, int vel, const seq_sink_t *o)
{
    s->rec_wait = 0;
    s->six_to_next = 0;
    s->six_cur = six_q8(s);
    s->ext_rebase = 1;                /* (the transport starts here: a clock in's loop re-seeds at its next tick) */
    s->bar_six = 0;
    s->bar16 = 0;
    s->in_bar = 0;
    s->bar_fresh = 1;
    s->step_tick = 0;
    s->six_n = 0;
    s->tick0 = 0;                     /* the key lands on step 1: the grid starts here (no count-in: seq_key starts REC
                                       * only without one) */
    s->clk_pos = 24u * s->six_n;
    tracks_go(s, 0, 0);               /* (the clock's first sixteenth is the start's) */
    rec_step1(s, t, note, vel, 0);
    if (!s->ext && s->clock == SEQ_CLK_SEND)
        midi(o, 0xFA, 0, 0);
}

/* a key in the count-in's last bar, within half a step of the downbeat: it belongs to step 1 (nudged early, as
 * the quantise leaves it); the key sounds, the step skips it. Earlier keys are only heard. */
static void rec_count_in(seq_t *s, int t, int note, int vel)
{
    tpat_t *tp = tpat(s, t);
    uint32_t L = seq_step_q8(s, t), six = six_q8(s), left, q = tp->quant > 100 ? 100u : tp->quant;
    int32_t ticks;
    if (s->count_in != 1 || s->countin_six > bar_now(s) || trk_off(s, t))
        return;                       /* (trk_off, not none: tracks_go has not run in a count-in) */
    left = (s->six_to_next < SEQ_DUE ? 0u : s->six_to_next) + (bar_now(s) - s->countin_six) * six;
    if (left > L / 2u)
        return;
    {
        int n;
        const int dk = is_drum(s, t) ? dlen_lane(s, t) : -1;
        const uint32_t keep = drum_own(s, t, dk);
        if (drum_pos(s, t, dk, note - 1, &n) >= 0) {   /* (a drum of its own length: its own step 1, its own playhead's) */
            if (t == s->rec_target)
                s->rec_dw[note - 1][0] |= 1u;
        } else {
            if (s->rec_replace && t == s->rec_target && !(s->rec_written[t][0] & 1u)) {   /* replace: step 1's old notes
                                                      * go (a kit: those that go with the pattern) */
                step_t *st = rec_st(s, t, s->ppat[t] % NPATT, 0);
                if (keep)
                    kit_set(st, kit_mask(st) & keep);
                else
                    for (int i = 0; i < SN; i++)
                        st->note[i] = 0;
            }
            s->rec_written[t][0] |= 1u;
        }
    }
    ticks = -(int32_t)(left * PPS / L);
    ticks = sdiv100(ticks * (int32_t)(100u - q));
    rec_step1(s, t, note, vel, ticks < -12 ? -12 : ticks);
}

/* a kit's key let go: its sound, and the MIDI note its press sent */
static void kit_key_off(seq_t *s, int t, int sound, const seq_sink_t *o)
{
    if (o->drum_off)
        o->drum_off(o->ctx, t, sound);
    midi_off(s, t, s->heard[sound + 1], o);
}

/* a key on an instrument track, inside the interrupt; raw = not through the brain (the link track) */
static void key_in(seq_t *s, int t, int note, int on, int vel, int raw, const seq_sink_t *o)
{
    player_t *pl;
    int player, had_phys, shifted;
    if (t < 0 || t >= NTRK || note < 1 || note > 127)
        return;
    pl = &s->player[t];
    player = s_player(s, t);
    had_phys = pl->nphys;
    if (!on && pl->pedal && !is_drum(s, t) && (pl->phys[note >> 5] >> (note & 31) & 1u) &&
        (player == PL_ARP || ((player == PL_OFF || player == PL_RAND) && pl->nheld < 16))) {
        if (player != PL_ARP)         /* (the pedal holds it: its note and its recording go on till it is up) */
            held_add(pl, note);
        phys_set(pl->phys, &pl->nphys, note, 0);
        return;
    }
    if (on && note > NDRUM && is_drum(s, t))
        return;                       /* (no sound of a kit's: COND's key to the track that follows its keys, or one sent
                                       * as the track turned kit) */
    if (on && s->rec && s->playing && !s->count_in) {
        if (s->rec_wait)
            rec_go(s, t, note, vel, o);
        else
            rec_key_on(s, t, note, vel);
    } else if (on && s->rec && s->playing && s->count_in && !s->rec_wait) {
        rec_count_in(s, t, note, vel);
    } else if (!on)
        rec_key_off(s, t, note);      /* (a no-op unless the key was recorded) */
    if (on ? is_drum(s, t) : !(pl->phys[note >> 5] >> (note & 31) & 1u) &&
                             (is_drum(s, t) || (note <= NDRUM && pl->drums_down >> (note - 1) & 1u))) {
                                      /* a sound is held while its key is down, and let go as it was pressed: a kit's
                                       * key after its engine turned synth here, a synth's after it turned kit below */
        if (note > NDRUM)
            return;
        if (on) {
            pl->drums_down |= (uint16_t)(1u << (note - 1));
            emit_drum(s, t, note - 1, vel, 0, TAG_KEY, 0, o);
        } else if (pl->drums_down >> (note - 1) & 1u) {
            pl->drums_down &= (uint16_t)~(1u << (note - 1));
            kit_key_off(s, t, note - 1, o);
        }
        return;
    }
    phys_set(pl->phys, &pl->nphys, note, on);
    shifted = raw ? note : clamp_note(brain_note(s, t, note));
    if (on && !s->quiet)
        s->heard[note & 127] = (uint8_t)shifted;
    else if (!on && !s->quiet)        /* (its MIDI note's off: the one its press sent) */
        shifted = s->heard[note & 127];
    switch (player) {
    case PL_ARP:
        if (on) {
            if (!had_phys && pl->latched) {   /* a new phrase replaces the latched one */
                pl->nheld = 0;
                pl->latched = 0;
            }
            held_add(pl, note);
            pl->arp_vel = (uint8_t)vel;
            if (pl->arp_to_next == NEVER) {
                pl->arp_i = 0;
                pl->arp_st = 0;
                pl->arp_first = ARP_ARMED;
                pl->arp_to_next = arp_align(s, t);
                pl->arp_sp = (uint8_t)(arp_speed(s, t) + 1);
                pl_mark(s, t);
            } else
                arp_again(s, t, o);
        } else {
            if (s_pp(s, t, TP_P4))
                pl->latched = 1;
            else {
                held_remove(pl, note);
                if (!pl->nheld && !pl->nsq)   /* (a step's notes keep it going) */
                    arp_stop(s, t, o);
            }
        }
        break;
    case PL_STRUM:
        if (on && had_phys)           /* a second key held and more: the keys held are the chord, as they are */
            strum_learn(s, t, raw, vel, o);
        else if (on)
            maestro_play(s, t, shifted, vel, o);
        else if (!s_pp(s, t, TP_P4) && !pl->nphys)
            sounding_off(s, t, o);
        break;
    case PL_HOLD:
        if (on) {
            if (!had_phys)
                sounding_off(s, t, o);
            player_note_on(s, t, shifted, vel, 0, TAG_PLAYER | (uint32_t)shifted, o);
            sounding_add(pl, shifted);
        }
        break;
    default:
        if (on) {                     /* a key within KEY_GROUP_Q8 of the track's last press joins its group (a chord
                                       * played by hand: one id); a release leaves the window alone */
            if (pl->key_gap >= KEY_GROUP_Q8 || !pl->key_cid)
                pl->key_cid = next_cid(&s->t[t]);
            pl->key_gap = 0;
            s->keygap_any |= (uint8_t)(1u << t);
            player_note_on(s, t, shifted, vel, 0, TAG_KEY | (uint32_t)note | (uint32_t)pl->key_cid << TAG_CID_SHIFT, o);
        } else
            player_note_off(s, t, shifted, TAG_KEY | (uint32_t)note, o);
        break;
    }
    if (on && t == brain_src(s)) {                    /* the FOLLOW track: its held keys are the chord */
        uint8_t nt[SN];
        int n = held_notes(pl->phys, nt);
        if (n)
            brain_set_near_notes(s, nt, n);
    }
}

/* the sustain pedal on track t (player: the track's player then): up, the notes it held whose keys are up let go
 * (and their recording ends there); also when the track's keys are all let go or its player changes */
static void pedal_set(seq_t *s, int t, int on, int player, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    pl->pedal = (uint8_t)(on != 0);
    if (on)
        return;
    if (player == PL_ARP) {
        for (int i = pl->nheld - 1; i >= 0; i--)
            if (!(pl->phys[pl->held[i] >> 5] >> (pl->held[i] & 31) & 1u) && !s_pp(s, t, TP_P4))
                held_remove(pl, pl->held[i]);
        if (!pl->nheld && !pl->nsq)
            arp_stop(s, t, o);
    } else if (player == PL_OFF || player == PL_RAND) {
        for (int i = 0; i < pl->nheld; i++) {
            const int n = pl->held[i];
            if (pl->phys[n >> 5] >> (n & 31) & 1u)
                continue;             /* (pressed again meanwhile: its own off lets it go) */
            rec_key_off(s, t, n);
            player_note_off(s, t, s->quiet ? clamp_note(brain_note(s, t, n)) : s->heard[n & 127], TAG_KEY | (uint32_t)n, o);
        }
        pl->nheld = 0;
    }
}
static void keys_all_off(seq_t *s, int t, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    int i, w;
    pedal_set(s, t, 0, s_player(s, t), o);   /* (the pedal's notes too) */
    for (i = 0; i < NDRUM; i++)       /* a drum track's held sounds let go, their MIDI notes too */
        if (pl->drums_down >> i & 1u)
            kit_key_off(s, t, i, o);
    pl->drums_down = 0;
    keys_direct_off(s, t, s_player(s, t), o);
    for (w = 0; w < 4; w++)
        pl->phys[w] = 0;
    pl->nphys = 0;
    sounding_off(s, t, o);
    arp_stop(s, t, o);
    pl->nsroll = 0;
    pl->sroll_to_next = NEVER;
    pl_mark(s, t);
}

/* the keys held on track t let go as if lifted (a track left, a USB keyboard gone; KQ_LETGO): a held arp plays on,
 * and an arp on the steps; the rest end as a key's release ends them (keys_all_off, the transport's stop, ended every
 * arp: a tester's, at a turn of ALGORITHM, 2026-12-04) */
static void keys_let_go(seq_t *s, int t, const seq_sink_t *o)
{
    player_t *pl = &s->player[t];
    pl->pedal = 0;                    /* (a keyboard gone: its pedal too; the keys below let go as lifted) */
    for (int i = 0; i < NDRUM; i++)
        if (pl->drums_down >> i & 1u)
            kit_key_off(s, t, i, o);
    pl->drums_down = 0;
    for (int n = 1; n < 128; n++)
        if (pl->phys[n >> 5] >> (n & 31) & 1u)
            key_in(s, t, n, 0, 1, 0, o);
    for (int w = 0; w < 4; w++)
        pl->phys[w] = 0;
    pl->nphys = 0;
}

/* a key on the BRAIN track: the keys held are the chord (the lowest its root); the link track plays the key as
 * pressed */
static void brain_key_in(seq_t *s, int note, int on, const seq_sink_t *o)
{
    if (note < 1 || note > 127)
        return;
    phys_set(s->brain_phys, 0, note, on);
    if (s->rec && s->playing && !s->count_in && !s->rec_wait) {   /* live record: the chords go on its steps */
        if (on)
            rec_key_on(s, AUX_BRAIN, note, 100);
        else
            rec_key_off(s, AUX_BRAIN, note);
    }
    if (on) {
        uint8_t nt[SN];
        int n = held_notes(s->brain_phys, nt);
        brain_set_root(s, n ? nt[0] : note);
        brain_set_chord(s, nt, n);    /* (one key: its diatonic triad) */
    }
    if (s->brain_link >= 1 && s->brain_link <= NTRK)
        key_in(s, s->brain_link - 1, note, on, 100, 1, o);
}

/* a punch key: the bit moved to its target's octave; recorded into the PUNCH track while rec is on */
static void punch_in(seq_t *s, int fx, int on, int tgt)
{
    if (tgt >= 0 && tgt < NTRK)
        fx = (fx & 15) + grp_oct(s, tgt);
    if (!PX_VALID(fx))
        return;
    if (on) {
        s->punch_keys |= 1u << fx;
        s->punch_live = 1;
        s->punch_tgt[fx] = (uint8_t)(tgt >= 0 && tgt < NTRK ? tgt : 0xFF);
        if (s->rec && s->playing && !s->count_in && !s->rec_wait)
            rec_key_on(s, AUX_PUNCH, 1 + fx, 100);
    } else {
        s->punch_keys &= ~(1u << fx);
        s->punch_live = 1;
        rec_key_off(s, AUX_PUNCH, 1 + fx);
    }
}

/* track t's kind changed (KQ_KIND): its take's held notes end where they are -- their release would be read by the new
 * kind, a synth's note as a kit's key or the other way, and a stale slot would take a new key's length -- and
 * everything its keys hold goes (keys_all_off: the pedal's, the arp's, the kit's keys) */
static void keys_kind(seq_t *s, int t, const seq_sink_t *o)
{
    for (int i = 0; i < 8; i++)
        if (s->rec_note[i] && s->rec_dest[i] / NPATT == t) {
            s->rec_note[i] = 0;
            s->rec_any &= (uint8_t)~(1u << i);
        }
    keys_all_off(s, t, o);
}

/* the main loop's keys, played here */
enum { KQ_KEY, KQ_ALLOFF, KQ_BRAIN, KQ_PUNCH, KQ_MIDI, KQ_FLUSH, KQ_LETGO, KQ_PEDAL, KQ_KIND };
static void key_queue(seq_t *s, int kind, int trk, int note, int on, int vel)
{
    uint8_t w = s->kq_w, n = (uint8_t)((w + 1) & 31);
    if (n == s->kq_r)
        return;                       /* full: the key is lost */
    s->kq[w] = (uint32_t)kind << 28 | (uint32_t)(trk & 15) << 20 | (uint32_t)(note & 127) << 8 |
               (uint32_t)(on ? 0x80 : 0) | (uint32_t)(vel & 127);
    s->kq_w = n;
}

static void keys_play(seq_t *s, const seq_sink_t *o)
{
    while (s->kq_r != s->kq_w) {
        uint32_t e = s->kq[s->kq_r];
        int kind = (int)(e >> 28), trk = (int)(e >> 20 & 15), note = (int)(e >> 8 & 127), on = (e & 0x80) != 0,
            vel = (int)(e & 127);
        s->kq_r = (uint8_t)((s->kq_r + 1) & 31);
        switch (kind) {
        case KQ_KEY: case KQ_MIDI:    /* (a key from MIDI in: quiet, and its player too till the FM-1's own key) */
            if (on && trk < NTRK)
                s->player[trk].quiet = kind == KQ_MIDI;
            s->quiet = kind == KQ_MIDI;
            key_in(s, trk, note, on, vel ? vel : 1, 0, o);
            s->quiet = 0;
            break;
        case KQ_ALLOFF: if (trk < NTRK) keys_all_off(s, trk, o); break;
        case KQ_LETGO: if (trk < NTRK) keys_let_go(s, trk, o); break;
        case KQ_KIND: if (trk < NTRK) keys_kind(s, trk, o); break;
        case KQ_PEDAL:                /* (MIDI's: quiet) */
            if (trk < NTRK) {
                s->quiet = 1;
                pedal_set(s, trk, on, s_player(s, trk), o);
                s->quiet = 0;
            }
            break;
        case KQ_BRAIN: brain_key_in(s, note, on, o); break;
        case KQ_PUNCH: punch_in(s, note, on, trk == 15 ? -1 : trk); break;
        case KQ_FLUSH: midi_flush(s, o); break;
        default: break;
        }
    }
}

/* ------------------------------------------------------------ transport --- */
/* where track t's grid is, as a step count since its step 1: the step playing now (cur) or the one due next */
static uint32_t grid_index(const seq_t *s, int t, int next)
{
    const seq_trk_t *tr = &s->t[t];
    uint32_t d = step_ticks(tpat(s, t));
    int32_t e = (int32_t)(trk_now(s) - tr->org_tick);   /* (negative: step 1 ahead, a switch's played early) */
    if (!next)
        return e < 0 ? 0u : ((uint32_t)e + d / 2u) / d;
    if (tr->to_next != NEVER)         /* (the next step's own grid position) */
        return (tr->pos_tick - tr->org_tick) / d;
    return (24u * s->six_n - tr->org_tick) / d + 1u;   /* (no clock: the grid's next sixteenth's) */
}
/* a punch loop let go: the track goes on at the step it would be at had it never looped (its timer ran on), and
 * its passes count on from the grid's (the loop counted its own) */
static void loop_release(seq_t *s, int t)
{
    if (s->loop_free)                 /* (Setup's LOOP THROWS "drift": it goes on from where the loop left it) */
        return;
    seq_trk_t *tr = &s->t[t];
    const tpat_t *tp = tpat(s, t);
    uint32_t len = dir_period(tp), kn, pass, at;
    if (!tr->started || tr->to_next == NEVER)
        return;
    kn = grid_index(s, t, 1);
    at = TP_DIR(tp) == DIR_FWD ? (uint32_t)loop_from(tp) + kn % len : (uint32_t)dir_pos_k(tp, kn);
    pass = (uint32_t)tr->loop_pass + kn / len - tr->loop_grid_pass;
    if ((TP_DIR(tp) == DIR_FWD ? at <= tr->pos : !(kn % len)) && pass)   /* (the step after wraps: the pass counts on its
                                       * own; another direction's wraps at the count's pass) */
        pass--;
    tr->pass = (uint16_t)pass;
    grid_go(s, t, at, kn);
}

/* the punch state: the engine's masks, and the loops and fills starting or ending on each track */
static void punch_update(seq_t *s, const seq_sink_t *o)
{
    uint32_t u = s->punch_keys | s->punch_seq, d = u & 0xFFFu, m = u >> 16 & 0xFFFu;
    int t;
    if (!u && !s->punch_sent_d && !s->punch_sent_m) {
        s->punch_live = 0;
        return;                       /* (idle: the last call already cleared the loops and fills, if any) */
    }
    if (d != s->punch_sent_d || m != s->punch_sent_m) {
        s->punch_sent_d = d;
        s->punch_sent_m = m;
        if (o->punch)
            o->punch(o->ctx, d, m);
    }
    if (!s->punch_keys && !s->punch_seq) {   /* no throw at all (fx_on is 0 for every one): what the loop would do */
        for (t = 0; t < NTRK; t++) {
            if (s->t[t].loop_on) {
                s->t[t].loop_on = 0;
                loop_release(s, t);
            }
            s->t[t].fill_on = 0;
        }
        s->punch_live = 0;
        return;
    }
    s->punch_live = 1;
    for (t = 0; t < NTRK; t++) {
        seq_trk_t *tr = &s->t[t];
        int lp = fx_on(s, t, PX_STUTTER) || fx_on(s, t, PX_REPEAT) || fx_on(s, t, PX_ECHO);
        int fl = fx_on(s, t, PX_BUILD) || fx_on(s, t, PX_FLOOR) || fx_on(s, t, PX_JUMBLE);
        if (lp) {
            int six = fx_on(s, t, PX_REPEAT) && !fx_on(s, t, PX_STUTTER) && !fx_on(s, t, PX_ECHO) ? 4 : 2, steps;
            if (!tr->loop_on) {       /* the punch-in point: the step playing */
                tr->loop_on = 1;
                tr->loop_from = tr->started ? tr->pos : 0;
                tr->echo_gain = 256;
                tr->loop_pass = tr->pass;
                tr->loop_grid_pass = (uint16_t)(grid_index(s, t, 0) / dir_period(tpat(s, t)));
            }
            steps = six * 2 / ts_halves(tpat(s, t));
            tr->loop_span = (uint8_t)(steps < 1 ? 1 : steps);
        } else if (tr->loop_on) {
            tr->loop_on = 0;
            loop_release(s, t);
        }
        if (fl) {
            int kind = fx_on(s, t, PX_BUILD) ? 1 : fx_on(s, t, PX_FLOOR) ? 2 : 3;
            if (!tr->fill_on && !is_drum(s, t)) {
                fill_collect(s, t);
                if (is_perc(s, t) && tr->nfill) {     /* ours: a drums-group synth track's three parts (spec §4) */
                    tr->fill_notes[1] = tr->fill_notes[tr->nfill / 2];
                    tr->fill_notes[2] = tr->fill_notes[tr->nfill - 1];
                    tr->nfill = 3;
                }
            }
            if (!tr->fill_on || kind != tr->fill_kind)
                tr->fill_i = 0;
            tr->fill_on = 1;
            tr->fill_kind = (uint8_t)kind;
        } else
            tr->fill_on = 0;
    }
}

static void ext_ticks(seq_t *s);
static void do_start(seq_t *s, int from_top, const seq_sink_t *o)
{
    int t, cold = 0;
    uint32_t pre = 0;
    if (from_top) {
        int at = s->req_at, end = 0, bars_in = 0, spp = s->req_spp - 1, rest = 0, spp_six = 0;
        uint32_t back = 0;            /* ticks from the song's step 1 to where this start begins */
        s->meter = s->P->song.meter;  /* (ours: a start latches the time signature, before anything counts a bar) */
        s->req_spp = 0;
        if (spp >= 0 && !s->cl_on) {  /* Song Position Pointer: the song's slot and bars into it, the sixteenths
                                       * after; no song: every track at the step it would be on */
            const int bar = (int)bar_now(s);
            if (song_plays(s)) {
                const song_t *sg = &s->P->song;
                int bars = spp / bar, k = 0;
                rest = spp % bar;
                for (int n = 0; n < 4 * NSONG && bars > 0; n++) {   /* (a looped song: round again) */
                    const int r = sg->slot[k].rep ? sg->slot[k].rep : 1;
                    if (bars < r)
                        break;
                    bars -= r;
                    if (++k >= sg->len) {
                        if (!sg->loop) {
                            k = sg->len - 1, bars = 0, rest = 0;
                            break;
                        }
                        k = 0;
                    }
                }
                s->song_pos = (uint8_t)k;
                bars_in = bars;
                spp_six = spp / bar * bar + rest;
            } else
                rest = spp_six = spp;
        }
        if (s->cl_on) {               /* looping a change: from its start (the slot, the bars gone in it) */
            int f, n = song_plays(s) ? cl_plan(s, &f, &bars_in) : 0;
            if (n > 0) {
                s->song_pos = (uint8_t)f;
                s->cl_left = (uint8_t)n;
                at = 0;
            } else
                s->cl_on = 0, bars_in = 0;
        }
        bar_end(s, 1, o, &end);
        if (bars_in)
            s->song_rep = (uint8_t)(s->song_rep - bars_in);
        for (t = 0; t < NSEQT; t++)
            track_reset(s, t);
        s->req_at = 0;
        if (at > 0 || bars_in > 0 || rest > 0) {  /* from a page: each track from the step it would be on, that many
                                       * steps of the track asked for in (its scale: others at other speeds, at the
                                       * same time); a loop, that many bars into its slot; a Song Position Pointer,
                                       * its bars and sixteenths (halves of a sixteenth: 2 each) */
            int32_t h = bars_in ? (int32_t)bars_in * 2 * (int32_t)bar_now(s)
                                : (int32_t)at * ts_halves(tpat(s, s->req_at_trk % NSEQT));
            h += (int32_t)rest * 2;
            back = 12u * (uint32_t)h;  /* (h half-sixteenths) */
            for (t = 0; t < NSEQT; t++) {
                const tpat_t *tp = tpat(s, t);
                int f, e, p = (int)(h / ts_halves(tp)) % pat_len(tp);
                pat_loop(tp, &f, &e);
                if (p < f || p >= e)
                    p = f + (p - f + (e - f) * NSTEP) % (e - f);
                s->t[t].start_at = (uint16_t)(p + 1);
            }
        }
        bar_len_update(s);
        s->step_tick = (uint32_t)spp_six;  /* (a Song Position Pointer inside a bar: that far into it, so the next
                                       * bar line comes on time) */
        s->in_bar = (uint8_t)(s->step_tick % bar_now(s));
        s->bar16 = s->in_bar;
        s->bar_six = s->step_tick % s->bar_len;
        s->six_n = 0;
        /* bar 1's downbeat, known from the start: a phrase can begin in the count-in (a count-in that will not run must
         * not shift the grid; ours: its bars are the meter latched here, which the count-in keeps); a start from a bar
         * puts it before the frame's 0 (modulo 2^32: only its difference from now is used) */
        s->tick0 = 24u * (s->six_n + bar_now(s) * (s->rec ? s->count_in : 0u)) - back;
    }
    bar_len_update(s);
    for (t = 0; t < NSEQT; t++) {
        s->t[t].sw_pat = 0xFF;
        s->t[t].mute_ov = 0;
    }
    for (t = 0; t < NTRK; t++) {      /* a phrase held on keys: onto the beat that starts here (players_follow_par;
                                       * upstream 61d9f9ab), the rest on its phrase clock */
        s->player[t].arp_grid = 0;
        s->player[t].arp_sp = 0;
    }
    s->early_sw = 0;
    s->mod_new = 1;                   /* (the MOD pattern from its step 1: a start, and each pass of a loop's jump) */
    if (from_top != 2)                /* (a loop's jump: the sixteenth due stays due, six_tick runs it now) */
        s->six_to_next = 0;
    s->six_cur = six_q8(s);
    s->ext_rebase = 1;                /* (six_n resets here: a clock in's loop re-seeds at its next tick) */
    s->bar_fresh = 1;
    s->clk_to_next = 0;
    s->clk_pos = 24u * s->six_n;      /* the sixteenth about to fire (six_to_next is 0: it fires now) */
    s->playing = 1;
    s->countin_six = 0;
    if (!s->rec) {
        s->count_in = 0;
        s->rec_wait = 0;
    }
    if (from_top != 2) {              /* a Start or Continue in (seq_ext_start): it waits for the clock's next tick, not
                                       * the FM-1's own timer. With no clock running that played step 1 a tick early
                                       * (LOOM 1f11f414), with one running at the Start (LOOM 624c6806); either way the
                                       * tick then re-seeded the loop onto a sixteenth already played and snapped. A
                                       * tick after the Start in its drain is that tick (the wait ends below, on this
                                       * call); one before it is the old beat's. REC waiting for its first key waits
                                       * for that instead; a loop's jump runs on the clock it has */
        s->ext_wait = (uint8_t)(s->req_ext && s->clock == SEQ_CLK_RECEIVE && !s->rec_wait ? 1 + (from_top != 0) : 0);
        cold = s->req_ext == 1;
        pre = s->req_ext ? s->ext_pre : 0u;
        s->req_ext = 0;
    }
    if (s->ext_wait) {                /* nothing moves until the tick (or half a second without one: ext_wait_end) */
        for (t = 0; t < NSEQT; t++)
            s->t[t].to_next = NEVER;
        s->six_to_next = NEVER;
        if (cold) {                   /* (no clock running: its tempo counted afresh from the tick, the loop seeded
                                       * from the stored tempo until one is measured) */
            s->ext_since = 0;
            s->ext_lock = 0;
            s->ext_bpm = s->bpm;
            s->ext_six_q8 = 0;
        } else if (pre && s->ext_pending >= pre) {   /* the ticks before the Start in its drain: the tempo's now, no
                                       * transport clock to steer (ext_ticks), and the wait goes on to one after it */
            const uint32_t post = s->ext_pending - pre;
            s->ext_pending = pre;
            ext_ticks(s);
            s->ext_pending = post;
        }
    } else if (s->count_in || s->rec_wait) {   /* nothing moves until the count-in is over / the first key comes */
        for (t = 0; t < NSEQT; t++)
            s->t[t].to_next = NEVER;
        if (s->rec_wait)
            s->six_to_next = NEVER;
    } else {
        tracks_go(s, from_top, !from_top);   /* (a continue: from where they were, no step 1 to offset) */
        if (!s->ext && s->clock == SEQ_CLK_SEND && from_top != 2)   /* (a loop's jump: the clock runs on) */
            midi(o, from_top ? 0xFA : 0xFB, 0, 0);
    }
}

/* a take that extended (rec_extend) ends, with REC or the transport: the pattern cut back to its last bar with notes,
 * never below the length it had before */
static void ext_trim(seq_t *s)
{
    tpat_t *tp;
    int last = -1, keep;
    if (!s->ext_len0)
        return;
    tp = &s->P->pat[s->ext_trk % NSEQT][s->ext_pat % NPATT];
    for (int i = 0; i < pat_len(tp); i++)
        if (!step_blank(pat_st(s->P, tp, i)))
            last = i;
    keep = bar_steps(s, tp);
    keep = (last / keep + 1) * keep;
    if (keep < s->ext_len0)
        keep = s->ext_len0;
    if (keep < tp_len(tp))
        rec_len(s, s->ext_trk % NSEQT, s->ext_pat % NPATT, keep);
    s->ext_len0 = 0;
}

static void do_stop(seq_t *s, const seq_sink_t *o)
{
    int t;
    s->playing = 0;
    ext_trim(s);
    s->cl_on = 0;
    s->rise_kind = 0;
    s->cut = 0;
    s->count_in = 0;
    s->rec_wait = 0;
    s->ext_wait = 0;
    for (t = 0; t < NSEQT; t++) {
        seq_trk_t *tr = &s->t[t];
        cancel_offs(s, t, o);
        bar_go_now(s, t);
        tr->to_next = NEVER;
        tr->sub_to_next = NEVER;
        tr->stall = 0;
        tr->tie = 0;
        tr->loop_on = 0;
        tr->fill_on = 0;
        tr->sw_pat = 0xFF;
        tr->mute_ov = 0;
        kit_rt_clear(s, t);
        if (tr->bend_on) {
            tr->bend_on = 0;
            if (o->bend)
                o->bend(o->ctx, t, 0);
            tr->bend_last = 0;
        }
    }
    s->bend_mask = 0;
    for (t = 0; t < NTRK; t++)
        keys_all_off(s, t, o);
    for (t = 0; t < 8; t++)
        s->rec_note[t] = 0;
    s->rec_any = 0;
    s->punch_seq = 0;
    s->punch_live = 1;
    punch_update(s, o);
    s->mod_own = s->mod_held = s->mod_n = 0;   /* (the MOD lanes let go with the locks: the knobs' values back) */
    s->mod_pat = 0xFF;
    locks_release(s, o);
    s->six_to_next = NEVER;
    if (s->scene < NSCENE) {          /* the chord back to the scene's, where PLAY starts it: stopped, a following
                                       * track's keys play as written, not in the last chord heard (#103) */
        s->brain_deg = s->P->scene[s->scene].brain_deg;
        brain_chord_from_deg(s);
    }
    s->early_sw = 0;
    if (!s->ext && s->clock == SEQ_CLK_SEND)
        midi(o, 0xFC, 0, 0);
}

/* a stop (STOP, MIDI's, the song's end); stopped already: the players let go (hold, latched arps) */
static void stop_now(seq_t *s, const seq_sink_t *o)
{
    int t;
    s->wv_rec = 0;                    /* (the recorded weaves end with the transport) */
    for (t = 0; t < NSEQT; t++)
        s->wv_left[t] = 0, s->wv_rec_at[t] = 0xFF;
    if (s->playing)
        do_stop(s, o);
    else
        for (t = 0; t < NTRK; t++)
            keys_all_off(s, t, o);
}

/* the sixteenth: the metronome, the count-in, the bar, the fills */
/* the WEAVE track, a sixteenth: its step's tracks weave for the step's length (wv_rec); recording, what is held or
 * latched (wv_live) is written: a weave starting marks this step, one going on lengthens the step it started on */
static void weave_tick(seq_t *s)
{
    wvpat_t *wp = &s->P->weave[s->wv_ppat % NPATT];
    int len = wp->len < 1 ? 16 : wp->len > WV_NSTEP ? WV_NSTEP : wp->len, pos = (int)(s->step_tick % (uint32_t)len), t;
    wv_step_t *st = &wp->st[pos];
    uint32_t m = wv_mask(st), rec = 0;
    int writing = s->rec && s->playing && !s->count_in && !s->rec_wait;
    for (t = 0; t < NSEQT; t++) {
        if (s->wv_left[t])
            s->wv_left[t]--;
        if (m >> t & 1u) {
            int l = st->len ? st->len : 1;
            if (l > s->wv_left[t])
                s->wv_left[t] = (uint8_t)l;
        }
        if (s->wv_left[t])
            rec |= 1u << t;
        if (writing && (s->wv_live >> t & 1u)) {
            if (s->wv_rec_at[t] >= WV_NSTEP) {
                take_note(s, TK(TK_WEAVE, s->wv_ppat % NPATT, pos), st, sizeof *st);
                s->wv_rec_at[t] = (uint8_t)pos;
                m |= 1u << t;
                st->m1 = (uint8_t)(m >> 8);
                st->m0 = (uint8_t)m;
                if (!st->len)
                    st->len = 1;
            } else {
                wv_step_t *s0 = &wp->st[s->wv_rec_at[t]];
                if (s0->len < len) {
                    take_note(s, TK(TK_WEAVE, s->wv_ppat % NPATT, s->wv_rec_at[t]), s0, sizeof *s0);
                    s0->len++;
                }
            }
        } else
            s->wv_rec_at[t] = 0xFF;
    }
    s->wv_rec = (uint16_t)rec;
}

static void six_tick(seq_t *s, const seq_sink_t *o)
{
    uint32_t carry = s->six_to_next < SEQ_DUE ? s->six_to_next : 0;
    int line, beat = meter_beat(meter_of(s->meter));   /* (ours: the latched meter's; the count-in keeps the one it
                                                         * started in) */
    if (s->count_in) {
        if (s->countin_six >= bar_now(s)) {
            s->countin_six = 0;
            s->count_in--;
        }
        if (s->count_in) {
            if (s->metronome && s->countin_six % beat == 0 && o->metro)
                o->metro(o->ctx, s->countin_six == 0);
            s->countin_six++;
            s->bar16 = (uint8_t)(s->countin_six % bar_now(s));
            s->six_n++;
            s->six_cur = six_q8(s);
            s->six_to_next = carry + s->six_cur;
            return;
        }
        tracks_go(s, 1, 0);           /* the count-in is over: this sixteenth is the downbeat, recording begins */
        s->bar_six = 0;
        s->bar_fresh = 1;
        s->step_tick = 0;
        s->in_bar = 0;
        if (!s->ext && s->clock == SEQ_CLK_SEND)
            midi(o, 0xFA, 0, 0);
    }
    if (s->meter != s->P->song.meter) {                  /* it changed: the bars as if counted so from the start */
        const uint32_t was = bar_now(s);
        s->meter = s->P->song.meter;
        s->in_bar = (uint8_t)(s->step_tick % bar_now(s));
        if (!s->in_bar)
            s->in_bar = (uint8_t)bar_now(s);              /* (a bar line now) */
        if (bar_now(s) != was)    /* (ours: the predictions and the phases; a bar as long, 3/4 and 6/8, moves no line) */
            meter_latch(s);
        beat = meter_beat(meter_of(s->meter));
    }
    line = s->step_tick && s->in_bar >= bar_now(s);       /* a bar line (the time signature) */
    if (s->in_bar >= bar_now(s))
        s->in_bar = 0;
    if (s->cl_on && line && !s->bar_fresh && (s->cl_left <= 1 || !song_plays(s))) {
        int t;                        /* looping a change: its last bar is over, back to its start (the notes
                                       * held end; the tails ring on) */
        for (t = 0; t < NSEQT; t++) {
            seq_trk_t *tr = &s->t[t];
            cancel_offs(s, t, o);
            tr->loop_on = 0;
            tr->fill_on = 0;
            kit_rt_clear(s, t);
        }
        do_start(s, 2, o);            /* (a jump keeps six_to_next: this sixteenth is still the one due, its lateness
                                       * kept) */
        if (s->playing)
            six_tick(s, o);           /* (this sixteenth, from the loop's start: bar_fresh, no jump again) */
        return;
    }
    if (s->cl_on && line && !s->bar_fresh)
        s->cl_left--;
    if (s->bar_six >= s->bar_len)
        s->bar_six = 0;
    {
        int top = s->bar_six == 0 && !s->bar_fresh;           /* track 1's span came round */
        int grid = s->cue < NSCENE && s->cue_end != 1, due = grid && line && !cue_more(s, s->step_tick);
        int wait = grid && !due;                              /* a scene cued to a bar line: not before it */
        uint32_t ch = 0;
        int end = 0;
        if (song_plays(s) ? line && !s->bar_fresh : top && !wait)   /* the bar: cues, the song (its slots
                                                               * count bars, whatever track 1's length) */
            ch = bar_end(s, 0, o, &end);
        else if (due)                 /* a bar line inside a longer pattern: a scene cued
                                       * to the bar starts here */
            ch = bar_end(s, 0, o, &end);
        else if (line)                /* the patterns cued per track switch here, not later */
            for (int t = 0; t < NSEQT; t++)
                if (s->pcue[t] < NPATT) {
                    if (s->pcue[t] != s->ppat[t]) {
                        s->ppat[t] = s->pcue[t];
                        ch |= 1u << t;
                    }
                    s->pcue[t] = 0xFF;
                }
        if (end) {                    /* the song's over: stopped at its bar line, before this sixteenth's steps (the
                                       * sixteenth first in seq_advance) and its clock */
            stop_now(s, o);
            return;
        }
        if (line) {                   /* the line decided: what line_plan foresaw stands; a step it scheduled from the
                                       * new pattern plays at its own time (no restart), one it got wrong restarts */
            uint32_t ch0 = ch | s->early_sw;
            for (int t = 0; t < NSEQT; t++) {
                seq_trk_t *tr = &s->t[t];
                if (tr->sw_pat != 0xFF) {
                    if (s->ppat[t] == tr->sw_pat && tr->none == trk_off(s, t))   /* (a "-" set after the prediction:
                                       * the restart stops it, whatever pattern "-" reads as) */
                        ch &= ~(1u << t);
                    else {
                        tr->sw_pat = 0xFF;
                        ch |= 1u << t;
                    }
                }
                tr->mute_ov = 0;
            }
            s->early_sw = 0;
            if ((ch0 & 1u) && !(ch & 1u)) {   /* (track 1 switched, not restarted here: its bar from this line) */
                bar_len_update(s);
                s->bar_six = 0;
                s->bar_fresh = 1;
            }
        }
        if (ch)
            restart(s, ch);
    }
    {
        uint32_t tc = to_change(s);
        s->to_change = (uint16_t)(tc > 0xFFFFu ? 0xFFFFu : tc);
    }
    riser_plan(s, o);
    mod_tick(s, line, o);
    s->bar_fresh = 0;
    s->bar16 = s->in_bar;
    if ((s->metronome == SEQ_METRO_ON || (s->metronome == SEQ_METRO_REC && s->rec)) &&
        s->bar16 % beat == 0 && o->metro)
        o->metro(o->ctx, s->bar16 == 0);
    fire_fills(s, o);
    weave_tick(s);
    s->bar_six++;
    s->in_bar++;
    s->step_tick++;
    s->six_n++;
    s->six_cur = six_q8(s);
    s->six_to_next = carry + s->six_cur;
}

/* the clock in's tempo, from one tick more (D samples after the last). A tick is seen at its block's start, so one
 * tick's time is out by up to a block (5.8 ms, a fifth of a tick at 89 BPM): the tempo is the ticks over the time
 * since the clock came (or changed tempo), halved past 8 s so a slow drift is followed, and it moves only when that
 * leaves it by 0.3 %, to a tenth of a BPM. It is the readout and the loop's seed, not the sixteenth the loop counts
 * down in (ext_steer moves that): one tick's own lateness cannot bend it. A beat 3 % off the tempo is a new tempo,
 * from that beat */
static void ext_tempo(seq_t *s, uint32_t d)
{
    float est, raw;
    if (d >= SEQ_FS / 2u || !s->ext_lock) {  /* a new clock (or one back after a gap, or after a stop): count from this
                                              * tick, and start the loop over from it: its position is the sixteenth's
                                              * boundary six_n (a continue keeps six_n) and its sixteenth the estimate
                                              * so far */
        s->ext_t = s->ext_beat = 0;
        s->ext_n = 0;
        s->ext_bn = 0;
        s->ext_lock = 1;
        s->ext_rebase = 1;                /* (the loop starts over from the next tick it can steer: ext_ticks) */
        return;
    }
    s->ext_t += d;
    s->ext_beat += d;
    s->ext_n++;
    if (!s->ext_t)
        return;
    est = (float)SEQ_FS * 60.0f * (float)s->ext_n / (24.0f * (float)s->ext_t);
    if (++s->ext_bn < 24) {
        if (s->ext_lock == 1)             /* the first beat: the tempo so far */
            s->ext_bpm = est;
        return;
    }
    raw = (float)SEQ_FS * 60.0f / (float)s->ext_beat;
    if (raw > est * 1.03f || raw < est * 0.97f) {
        s->ext_t = s->ext_beat;
        s->ext_n = 24;
        est = raw;
    }
    if (s->ext_t > 8u * SEQ_FS) {
        s->ext_t >>= 1;
        s->ext_n >>= 1;
    }
    s->ext_beat = 0;
    s->ext_bn = 0;
    if (s->ext_lock == 1 || est > s->ext_bpm * 1.003f || est < s->ext_bpm * 0.997f)
        s->ext_bpm = (float)(int32_t)(est * 10.0f + 0.5f) * 0.1f;
    s->ext_lock = 2;
}

/* the loop's gains, and the error over which it snaps: the phase takes 1/2^A_SHIFT of a tick's error into six_to_next,
 * the loop's sixteenth 1/2^B_SHIFT -- which, the sixteenth being a length, is a per-tick frequency gain of
 * 1/(6 * 2^B_SHIFT), so the critically damped pair the spec asks for is 3 with 5, not the 3 with 8 a plain reading of
 * the shifts gives (zeta ~ 0.9 against ~2.4: 3/8 lagged a 10 % tempo ramp by 200 samples and snapped 21 times in 774
 * ticks). An error over a block is the clock being somewhere else, not jitter (stage 5b's tests set these) */
#define A_SHIFT 3
#define B_SHIFT 5
#define SNAP_Q8 (256 << 8)

/* one incoming tick steers the one clock: e is where the tick's position (4 * ext_tick_no, the transport's tick frame)
 * is now, in samples Q8, negative while it is still to come. Positive e: the tick's position is past, the clock was
 * ahead of it, and the sixteenth waits longer. Over a block's error the map snaps to the tick (the whole error: after
 * six_to_next + e the tick's own position is now, and the boundary behind it -- six_to_next <= six_cur at that point --
 * clamps to 0 and fires in this call, so six_n becomes the tick's), and the loop's sixteenth goes back to ext_tempo's
 * estimate; else each takes its share. A snap is for a tempo jump, a stop and a start, a pointer: on a 40 % jump the
 * ticks keep snapping until the next beat -- the last snap 31 ticks after it, the steps back within a block from the
 * tenth sixteenth (about two and a half beats) -- because the only estimate of the new tempo that is not one block's
 * noise is the readout's, and that one moves at its beat (a single tick is 3 blocks at 140 BPM: seeding from it would
 * be 30 % out; the last six intervals would give 6 snaps, and are a later stage's if the jump is ever wanted faster).
 * Never a step twice or missing through it (stage 5b's ext-jump). A negative e's right shift is implementation-defined in C (pi32v2
 * clang's arithmetic shift, the one meant).
 * SYNC (Setup > MIDI, LOOM 624c6806; sync_q8) moves where the loop aims: the tick's position sync_q8 past when the tick
 * came, so the steps run that far ahead of the clock (behind it below 0) and a steady clock locks there with nothing
 * to snap. SYNC turned while playing is a step in that aim: under a block (5 ms) it is steered in, over one it is a
 * snap, as a pointer is (the steps move at once, not over seconds of bent tempo). Under the engine's look-ahead the
 * tick is handled a block after the sound's time it came in at (the sequencer runs that far ahead): ext_lead dates it
 * back, so the loop locks where it does live */
static void ext_steer(seq_t *s)
{
    int32_t e = -at_tick(s, 4u * s->ext_tick_no) - (int32_t)s->ext_lead - s->sync_q8;
    int32_t v;
    s->ext_tick_no++;
    if (e > SNAP_Q8 || e < -SNAP_Q8) {
        s->six_to_next = q8_clamp((int32_t)s->six_to_next + e);
        s->ext_six_q8 = six_q8_of(s->ext_bpm);
        return;
    }
    s->six_to_next = q8_clamp((int32_t)s->six_to_next + (e >> A_SHIFT));
    v = (int32_t)s->ext_six_q8 + (e >> B_SHIFT);
    s->ext_six_q8 = v < 564480 ? 564480u : (uint32_t)v > 8467200u ? 8467200u : (uint32_t)v;
}

/* the clock's next tick after a Start or Continue in (ext_wait), half a second without one, or the clock no longer
 * followed: the transport starts here as do_start would have (its sixteenth six_n now; each track's step 1 at its own
 * late offset, a continue's from where it was; a count-in from its first click), and a tick re-seeds the loop onto that
 * sixteenth (ext_ticks, right after: nothing of it was played, so nothing snaps or plays twice; Guideline 1). A SYNC
 * after the clock (below 0) starts the sixteenth that much after the tick (less the look-ahead's lead, ext_lead),
 * where the loop will aim; one before it cannot start earlier than the tick, and the ticks after it move the steps
 * there (ext_steer) */
static void ext_wait_end(seq_t *s)
{
    const int top = s->ext_wait == 2;
    s->ext_wait = 0;
    s->six_to_next = q8_clamp(-s->sync_q8 - (int32_t)s->ext_lead);
    s->six_cur = six_q8(s);
    s->ext_rebase = 1;
    if (!s->count_in)
        tracks_go(s, top, !top);
}

/* external clock ticks: each one steers the one clock, and the estimate runs whether or not the transport does (the
 * readout follows the clock while the transport is stopped too: a clock in's tempo is shown before PLAY, as it always
 * was). While the transport has none (stopped, or REC waiting for its first key) nothing steers; the next tick that can
 * re-seeds the loop (ext_rebase: its position is this sixteenth's boundary, its sixteenth the estimate so far) and
 * snaps to it */
static void ext_ticks(seq_t *s)
{
    uint32_t n = s->ext_pending;
    s->ext_pending = 0;
    for (; n; n--) {
        ext_tempo(s, s->ext_since);
        s->ext_since = 0;
        if (!clock_on(s)) {               /* (a stopped transport, or REC waiting: nothing to steer yet) */
            s->ext_rebase = 1;
            continue;
        }
        if (s->ext_rebase) {
            s->ext_tick_no = 6u * s->six_n;
            s->ext_six_q8 = six_q8_of(s->ext_bpm);
            s->ext_rebase = 0;
        }
        ext_steer(s);
    }
}

/* ------------------------------------------------------------- the API --- */
void seq_init(seq_t *s, patterns_t *P, uint8_t (*par)[NTP_ALL])
{
    uint32_t i;
    uint8_t *z = (uint8_t *)s;
    int t;
    for (i = 0; i < sizeof *s; i++)
        z[i] = 0;
    s->P = P;
    s->par = par;
    for (t = 0; t < NTRK; t++)
        for (i = 0; i < sizeof s->pl_lock[0]; i++)
            s->pl_lock[t][i] = LOCK_NONE;
    s->bpm = 120.0f;
    s->ext_bpm = 120.0f;
    s->ext_rebase = 1;
    s->clock = SEQ_CLK_RECEIVE;
    s->cue = 0xFF;
    s->req_scene = 0xFF;
    s->req_song = -1;
    s->rng = 0x2545F491u;
    for (i = 0; i < NPUNCH_FX; i++)
        s->punch_tgt[i] = 0xFF;
    for (t = 0; t < NSEQT; t++) {
        seq_trk_t *tr = &s->t[t];
        tr->rng = 0x9E3779B9u * (uint32_t)(t + 1);
        tr->to_next = NEVER;
        tr->sub_to_next = NEVER;
        tr->st_pool_lane = 0xFF;
        tr->jump_to = 0xFFFF;
        tr->bq_go = 0xFF;
        tr->sw_pat = 0xFF;
        s->ppat[t] = P->scene[0].pat[t] < NPATT ? P->scene[0].pat[t] : 0;
        s->pcue[t] = 0xFF;
        s->wv_rec_at[t] = 0xFF;
    }
    for (t = 0; t < NTRK; t++) {
        s->player[t].arp_to_next = NEVER;
        s->player[t].arp_grid = 0;
        s->player[t].arp_pos = 0;
        s->player[t].sent_ch = (uint8_t)t;
        s->player[t].roll_to_next = NEVER;
        s->player[t].sroll_to_next = NEVER;
        s->player[t].chord[0] = 60;   /* strum's chord until keys held together set one: a major triad */
        s->player[t].chord[1] = 64;
        s->player[t].chord[2] = 67;
        s->player[t].nchord = 3;
    }
    for (i = 0; i < NLANE; i++)
        s->lrt[i].applied = LOCK_NONE;
    s->mod_pat = 0xFF;
    s->mute = P->scene[0].mute;
    for (int k = 0; k < NKITM; k++)
        s->kmute[k] = P->scene[0].kmute[k];
    s->brain_scale = BS_MAJOR;
    s->wv_ppat = (uint8_t)(P->scene[0].weave % NPATT);
    s->six_to_next = NEVER;
    s->clk_to_next = 0;
    s->clk_pos = 0;
    bar_len_update(s);
}

uint32_t seq_until_event(seq_t *s, uint32_t n)
{
    uint32_t m = n, mo = NEVER, e;    /* the next event; the next off (an off may wait for an event just after it) */
    int t;
    if (s->kq_r != s->kq_w || s->req_start || s->req_cont || s->req_stop || s->req_scene != 0xFF)
        return 1;                     /* keys or requests wait: play them now */
    {                                 /* the players run with the transport stopped too */
        uint8_t pm = s->pl_pend;
        while (pm) {
            const int t = __builtin_ctz(pm);
            const player_t *pl = &s->player[t];
            pm &= (uint8_t)(pm - 1u);
            if (pl->nheld && clock_on(s) && pl->arp_to_next != NEVER && pl->arp_to_next > (128u << 8) &&
                pl->arp_sp != arp_speed(s, t) + 1)
                return 1;             /* its rate changed: its next note moves now (players_follow_par) */
            SEQ_PLAYER_DEADLINES(SD_MIN_ENTRY)
        }
    }
    for (t = 0; t < NSEQT; t++) {     /* the offs are read stopped too; the step and its subdivisions only playing */
        const seq_trk_t *tr = &s->t[t];
        SEQ_TRACK_DEADLINES(SD_MIN_ENTRY)
    }
    SEQ_SIX_DEADLINES(SD_MIN_ENTRY)
    if (mo != NEVER && mo + SEQ_NEAR < m)   /* an off on its own: on time; else it joins the event after it */
        m = mo;
    return m ? m : 1;
}

static void dec(uint32_t *v, uint32_t dq)
{
    if (*v != NEVER)
        *v = *v > dq ? *v - dq : 0;
}

/* the clock out takes up its phase again on the next sixteenth's downbeat: the wait to that boundary where the
 * transport clock exists (a tick fired at once would claim the downbeat's position a sixteenth early, and the tick
 * after it would be timed against the sixteenth that has just ended), and nothing where it does not (REC waiting:
 * 300 s would run a signed Q8 countdown past overflow) */
static void clk_realign(seq_t *s)
{
    s->clk_pos = 24u * s->six_n;
    s->clk_to_next = clock_on(s) ? (int32_t)s->six_to_next : 0;
}

/* one MIDI clock tick, at its own position: the ones a coarse stretch missed are skipped, not burst */
static void clk_tick(seq_t *s, const seq_sink_t *o)
{
    uint32_t tick_span = tick_q8_six(s->six_cur, s->clk_pos + 4u) - tick_q8_six(s->six_cur, s->clk_pos);
    while (at_tick(s, s->clk_pos) < -(int32_t)tick_span)
        s->clk_pos += 4u;
    midi(o, 0xF8, 0, 0);          /* 24 ppqn: six pulses a sixteenth, one every four position ticks, each at its
                                   * own position (T of it is exact, so nothing accumulates) */
    s->clk_pos += 4u;
    s->clk_to_next = at_tick(s, s->clk_pos);
}

static const uint8_t SEQ_FIRE_ORDER[NTRK + 1][NSEQT] = {
    {8, 9, 0, 1, 2, 3, 4, 5, 6, 7},
    {8, 9, 0, 1, 2, 3, 4, 5, 6, 7},
    {8, 9, 1, 0, 2, 3, 4, 5, 6, 7},
    {8, 9, 2, 0, 1, 3, 4, 5, 6, 7},
    {8, 9, 3, 0, 1, 2, 4, 5, 6, 7},
    {8, 9, 4, 0, 1, 2, 3, 5, 6, 7},
    {8, 9, 5, 0, 1, 2, 3, 4, 6, 7},
    {8, 9, 6, 0, 1, 2, 3, 4, 5, 7},
    {8, 9, 7, 0, 1, 2, 3, 4, 5, 6},
};
/* seq_advance's arms that hardly any block runs: out of line, so that it (in the RAM code: tools/size_fns.py RAM_MORE) is
 * what every block runs */
/* the clock in takes over: the countdowns become the loop's, and the
 * first tick it can steer snaps and fires the sixteenth it anchors (a
 * step already armed keeps its countdown and plays up to a step late,
 * guideline 2's late-plays-now). Its own sixteenth is seeded here (the
 * tick's ext_tempo does it too, but a PLAY in this same call runs
 * do_start before ext_ticks, and six_cur = 0 would divide by 0 in
 * now_tick and rec_count_in) */
static __attribute__((noinline)) void ext_takes_over(seq_t *s)
{
    if (!s->ext_six_q8)
        s->ext_six_q8 = six_q8_of(s->ext_bpm);
    s->ext_rebase = 1;
}
static __attribute__((noinline)) void ext_gone(seq_t *s)
{
    int t;
    s->ext = 0;                           /* the sixteenth in progress keeps six_cur (the loop's samples) and the
                                           * countdowns running are the clock's grid's; the next sixteenth is the
                                           * stored tempo's, and the readout is that at once. The stored tempo is
                                           * the project's and nothing here writes it (a save after the clock
                                           * gone stores it, as it always did) */
    if (s->clock == SEQ_CLK_SEND)
        clk_realign(s);                   /* (the clock out takes its phase on the next downbeat, nothing before it) */
    if (s->playing && !s->rec_wait && !s->ext_wait)   /* (a Start waiting for it: ext_wait_end, below) */
        for (t = 0; t < NSEQT; t++)       /* the next step at its own position (a past one plays now) */
            if (s->t[t].to_next == NEVER && !s->count_in)
                step_at(s, t, s->t[t].pos_tick, s->t[t].off_q8 > 0 ? s->t[t].off_q8 : 0, 0);
}
/* what the UI or MIDI asked for since: a stop, a song, a start, a scene */
static __attribute__((noinline)) void requests(seq_t *s, const seq_sink_t *o)
{
    int t;
    if (s->req_stop) {
        s->req_stop = 0;
        stop_now(s, o);
    }
    if (s->req_song >= 0) {           /* a song start (seq_song_start): the slot now, its scene with the start below */
        int k = s->req_song < s->P->song.len ? s->req_song : 0;
        s->req_song = -1;
        s->song_on = 1;
        s->song_pos = (uint8_t)k;
        s->song_rep = 0;
        s->req_scene = s->P->song.slot[k].scene;      /* (do_start applies the slot's patterns too: the UI's order) */
    }
    if (s->req_start) {
        s->req_start = 0;
        do_start(s, 1, o);
    }
    if (s->req_cont) {
        s->req_cont = 0;
        do_start(s, 0, o);
    }
    if (s->req_scene != 0xFF) {       /* a scene now */
        uint8_t next[NSEQT];
        uint32_t ch = 0;
        int k2 = s->req_scene;
        s->req_scene = 0xFF;
        if (k2 < NSCENE) {
            scene_read(s, k2, next, 1);
            if (mod_want(s, k2) != mod_cur(s))
                s->mod_new = 1;
            if (o->scene)
                o->scene(o->ctx, k2);
            for (t = 0; t < NSEQT; t++)
                if (next[t] != s->ppat[t] || s->t[t].none != trk_off(s, t)) {
                    s->ppat[t] = next[t];
                    ch |= 1u << t;
                }
            if (ch && s->playing)
                restart(s, ch);
            else if (ch)
                bar_len_update(s);
        }
    }
}
void seq_advance(seq_t *s, uint32_t k, const seq_sink_t *o)
{
    uint32_t dq = k << 8;
    int t, i2, guard;
    adv_k = k;
    lane_in_call = 1;                         /* (each track's lanes made at their first use in this call: lane_mask) */
    s->ext_since += k;
    if (s->ext_pending) {
        if (!s->ext)
            ext_takes_over(s);
        s->ext = 1;
    } else if (s->ext && (s->ext_since > SEQ_FS / 2u || s->clock != SEQ_CLK_RECEIVE)) {   /* the clock gone for 0.5 s
                                                                                            (or not followed): internal */
        ext_gone(s);
    }
    brain_follow_par(s);
    if (s->req_stop || s->req_song >= 0 || s->req_start || s->req_cont || s->req_scene != 0xFF)
        requests(s, o);
    if (s->ext_wait && (s->ext_pending || s->ext_since > SEQ_FS / 2u || s->clock != SEQ_CLK_RECEIVE))
        ext_wait_end(s);              /* (before ext_ticks: the tick it waited for re-seeds the loop) */
    if (s->ext_pending)
        ext_ticks(s);
    if (s->mod_hn)
        mod_hands(s, o);
    if (s->punch_live)
        punch_update(s, o);
    players_follow_par(s, o);
    if (s->kq_r != s->kq_w)
        keys_play(s, o);
    if (s->punch_live)
        punch_update(s, o);           /* the keys just played may have started a loop or a fill */
    if (s->playing)                   /* a scale or length changed: back in phase */
        resync_all(s);
    /* move time */
    for (t = 0; t < NSEQT; t++) {
        seq_trk_t *tr = &s->t[t];
        SEQ_TRACK_DEADLINES(SD_DEC_ENTRY)
        tr->age += dq;                /* (not a deadline: the samples since the step fired, its hits' clock) */
    }
    {
        uint8_t pm = s->pl_pend;
        while (pm) {
            const int tp = __builtin_ctz(pm);
            player_t *pl = &s->player[tp];
            pm &= (uint8_t)(pm - 1u);
            SEQ_PLAYER_DEADLINES(SD_DEC_ENTRY)
        }
    }
    {
        uint8_t km = s->keygap_any;
        while (km) {
            const int tk = __builtin_ctz(km);
            player_t *pl = &s->player[tk];
            km &= (uint8_t)(km - 1u);
            if (pl->key_gap < KEY_GROUP_Q8) {
                pl->key_gap += dq;    /* (not a deadline: the samples since the last key press, the key group's clock) */
                if (pl->key_gap >= KEY_GROUP_Q8)
                    s->keygap_any &= (uint8_t)~(1u << tk);
            } else
                s->keygap_any &= (uint8_t)~(1u << tk);
        }
    }
    SEQ_SIX_DEADLINES(SD_DEC_ENTRY)
    {
        uint8_t rm = s->rec_any;
        while (rm) {
            const int ri = __builtin_ctz(rm);
            rm &= (uint8_t)(rm - 1u);
            s->rec_age[ri] += dq;
        }
    }
    SEQ_CLK_DEADLINES(SD_DEC_ENTRY)
    /* fire what is due */
    SQ_T(qf);
    for (guard = 0; guard < 8; guard++) {
        int fired = 0;
        SEQ_SIX_DEADLINES(SD_FIRE_ENTRY)   /* the sixteenth first: its bar may restart tracks */
        {
            const uint8_t *ord = SEQ_FIRE_ORDER[brain_src(s) + 1];
            for (i2 = 0; i2 < NSEQT; i2++) {   /* the aux tracks first, then the FOLLOW track: their steps set what the
                                                * others hear */
                seq_trk_t *tr;
                t = ord[i2];
                tr = &s->t[t];
                SEQ_TRACK_DEADLINES(SD_FIRE_ENTRY)   /* note-offs before a new step at the same time */
            }
        }
        if (s->pl_pend)
            fired |= players_fire(s, o);
        if (!fired)
            break;
    }
    SQ_ADD(6, qf);
    SEQ_CLK_DEADLINES(SD_FIRE_ENTRY)       /* after the loop: a tick left due by a stretch's end fires once */
    /* the smooth things: bends (each stretch: the synth glides them across its chunks) and lock ramps (once a block) */
    {
        uint32_t bm = s->bend_mask;
        while (bm) {
            const int tb = __builtin_ctz(bm);
            bm &= bm - 1u;
            bend_tick(s, tb, k, o);
        }
    }
    mod_update(s, o);
    locks_tick(s, k, o);
    lane_masks_ok = lane_in_call = 0;
    if (s->punch_live)
        punch_update(s, o);
    if (s->clock != SEQ_CLK_SEND || !clock_on(s))
        clk_realign(s);
}

/* the players' notes due now (a key's first: an arp aligned to now, a roll's first note): players_fire, as
 * seq_advance's own loop */
static void players_due(seq_t *s, const seq_sink_t *o)
{
    (void)players_fire(s, o);
}

void seq_keys_live(seq_t *s, uint32_t lead, const seq_sink_t *o)
{
    if (s->kq_r == s->kq_w)
        return;
    s->live_lead = lead;
    punch_update(s, o);
    keys_play(s, o);
    punch_update(s, o);               /* (as seq_advance: the keys may have started a loop or a fill) */
    players_due(s, o);
    s->live_lead = 0;
}

void seq_start_at(seq_t *s, int trk, int step)
{
    s->req_at_trk = (uint8_t)(trk >= 0 && trk < NSEQT ? trk : 0);
    s->req_at = (int16_t)(step > 0 && step < NSTEP ? step : 0);
    s->req_start = 1;
}
void seq_start(seq_t *s, int from_start)
{
    s->req_at = 0;
    if (from_start)
        s->req_start = 1, s->req_spp = 0;
    else
        s->req_cont = 1;
}
void seq_song_position(seq_t *s, int six)
{
    if (!s->playing)
        s->req_spp = six > 0 ? six + 1 : 1;
}
void seq_start_top(seq_t *s)
{
    if (s->song_on)                   /* (seq_song_start's request without its stop: song_pos and song_rep set in
                                       * seq_advance, before this start, not from here -- seq.h; LOOM 3609a235 wrote
                                       * them in midi_in) */
        s->req_song = 0;
    seq_start(s, 1);
}
void seq_loop_change(seq_t *s, int k, int lead)
{
    s->cl_slot = (uint8_t)(k < 0 ? 0 : k);
    s->cl_lead = (uint8_t)(lead < 1 ? 1 : lead);
    s->cl_on = 1;
    s->song_on = 1;
    s->req_at = 0;
    s->req_start = 1;
}
void seq_stop(seq_t *s)
{
    /* Cancel only requests older than this Stop. A subsequent Start/Continue
     * queued before seq_advance must survive the deferred Stop cleanup. */
    s->req_start = s->req_cont = s->req_ext = 0;
    s->req_stop = 1;
}
void seq_continue(seq_t *s)
{
    if (s->req_spp)                   /* (a place given: from there, as a start; Song Position Pointer) */
        s->req_at = 0, s->req_start = 1;
    else
        s->req_cont = 1;
}
void seq_song_start(seq_t *s, int slot)
{
    s->req_song = (int8_t)(slot > 0 ? (slot < NSONG ? slot : NSONG - 1) : 0);
    s->req_start = s->req_cont = 0;    /* (seq_stop's clear, so no half start is left in the queue) */
    s->req_stop = 1;
    s->req_start = 1;
}
int seq_ext_from(seq_t *s, int src, int tick)
{
    if (!s->ext && !s->ext_pending && !s->req_ext && !s->ext_wait) {   /* (no clock followed, or gone for half a second:
                                                    * this port's, a Start's too, whose clock seq_ext_start waits for) */
        (void)tick;
        s->ext_src = (uint8_t)src;
        return 1;
    }
    return s->ext_src == (uint8_t)src;
}

/* a Start or Continue in: the start it precedes waits for the clock's next tick (do_start). req_ext 1 with no clock
 * running, 2 with one (or a tick before the Start in this drain); ext_pre, the ticks pending that came before it: none
 * of them is the one it waits for */
void seq_ext_start(seq_t *s)
{
    if (s->clock == SEQ_CLK_RECEIVE) {
        s->req_ext = s->ext || s->ext_pending ? 2u : 1u;
        s->ext_pre = (uint8_t)(s->ext_pending < 255u ? s->ext_pending : 255u);
    }
}

/* (the engine's look-ahead: the tick came in at the sound's time, ahead before the sequencer's; ext_steer handles it
 * at the sequencer's, which does not move before then. ext_since, the time since the last tick ext_tempo takes, is
 * the sound's too: the look-ahead turned on or off between two ticks moves the sequencer's by a block, which 1.25 s
 * into a clock was 0.46 % of the tempo, the readout 119.5 for 120 and the loop's seed with it) */
void seq_ext_clock(seq_t *s)
{
    if (s->clock == SEQ_CLK_RECEIVE) {
        const int32_t d = (int32_t)(s->ext_lead - s->ahead) >> 8;
        s->ext_since = d < 0 && (uint32_t)-d > s->ext_since ? 0u : s->ext_since + (uint32_t)d;
        s->ext_lead = s->ahead;
        s->ext_pending++;
    }
}

void seq_cue_scene(seq_t *s, int scene, int at)
{
    if (scene < 0 || scene >= NSCENE)
        return;
    if (s->playing) {
        s->cue_end = (uint8_t)(song_plays(s) ? 0 : at);   /* (the song counts bars: a cue over it, the bar) */
        s->cue = scene == s->scene ? 0xFF : (uint8_t)scene;   /* the scene playing: no cue */
    } else
        s->req_scene = (uint8_t)scene;
}

int seq_cue_left(const seq_t *s)
{
    if (!s->playing || s->cue >= NSCENE || s->cue == s->scene)
        return -1;
    if (s->cue_end != 1) {                            /* the sixteenths fired before the bar line's */
        const uint32_t left = (bar_now(s) - s->in_bar) % bar_now(s);
        return (int)(left + cue_more(s, s->step_tick + left));
    }
    return s->bar_six >= s->bar_len ? 0 : (int)(s->bar_len - s->bar_six);
}

void seq_set_scene(seq_t *s, int scene)
{
    if (scene >= 0 && scene < NSCENE)
        s->req_scene = (uint8_t)scene;
}

void seq_bar_go(seq_t *s, int trk, int go, int from, int to)
{
    seq_trk_t *tr = &s->t[trk];
    const int run = tr->started && tr->to_next != NEVER;
    tr->bq_go = 0xFF;                 /* (the interrupt takes none half written) */
    __asm__ volatile("" ::: "memory");
    tr->bq_f = (uint8_t)from;
    tr->bq_e = (uint8_t)to;
    tr->bq_pat = s->ppat[trk];
    __asm__ volatile("" ::: "memory");
    tr->bq_go = (uint8_t)go;
    if (!run)
        bar_go_now(s, trk);           /* stopped: the loop now */
}

void seq_cue_pattern(seq_t *s, int trk, int pat)
{
    if (trk < 0 || trk >= NSEQT || pat < 0 || pat >= NPATT)
        return;
    if (s->playing)
        s->pcue[trk] = (uint8_t)pat;
    else {
        s->ppat[trk] = (uint8_t)pat;
        if (trk == 0)
            bar_len_update(s);
    }
}

void seq_key(seq_t *s, int trk, int note, int on, int vel) { key_queue(s, KQ_KEY, trk, note, on, vel); }
void seq_key_midi(seq_t *s, int trk, int note, int on, int vel) { key_queue(s, KQ_MIDI, trk, note, on, vel); }
void seq_key_all_off(seq_t *s, int trk) { key_queue(s, KQ_ALLOFF, trk, 0, 0, 0); }
void seq_key_kind(seq_t *s, int trk) { key_queue(s, KQ_KIND, trk, 0, 0, 0); }
void seq_pedal(seq_t *s, int trk, int on) { key_queue(s, KQ_PEDAL, trk, 0, on, 0); }
void seq_keys_let_go(seq_t *s, int trk) { key_queue(s, KQ_LETGO, trk, 0, 0, 0); }
void seq_midi_notes_off(seq_t *s) { key_queue(s, KQ_FLUSH, 0, 0, 0, 0); }
void seq_brain_key(seq_t *s, int note, int on) { key_queue(s, KQ_BRAIN, AUX_BRAIN, note, on, 0); }

void seq_punch_key(seq_t *s, int fx, int on, int target_trk)
{
    if (!PX_VALID(fx))
        return;
    key_queue(s, KQ_PUNCH, target_trk >= 0 && target_trk < NTRK ? target_trk : 15, fx, on, 0);
}

void seq_maestro_record(seq_t *s, int trk, const uint8_t *notes, int n)
{
    player_t *pl;
    int i;
    if (trk < 0 || trk >= NTRK)
        return;
    pl = &s->player[trk];
    if (n > SN * 2)
        n = SN * 2;
    pl->nchord = 0;
    for (i = 0; i < n; i++)
        pl->chord[i] = notes[i];
    pl->nchord = (uint8_t)n;
}

void seq_rec(seq_t *s, int on)
{
    s->rec_used = 0;                                  /* (before rec is on: a block recording meanwhile must not have
                                                       * its write cleared after it, and a release reads the flag) */
    if (on && !s->rec)                                /* (a take begins: no sound's own step is written yet --
                                                       * the passes keep rec_dw only while recording, rec_dlen) */
        for (int i = 0; i < NDRUM; i++)
            s->rec_dw[i][0] = s->rec_dw[i][1] = 0;
    s->rec = (uint8_t)(on != 0);
    s->rec_wait = (uint8_t)(on == 2 && !s->playing);
    if (on) {                                         /* auto: a take on an empty pattern finds its length */
        const tpat_t *tp = s->rec_target < NSEQT ? tpat(s, s->rec_target) : 0;
        int empty = tp != 0;
        for (int i = 0; empty && i < NSTEP; i++)
            empty = step_blank(pat_st(s->P, tp, i));
        s->ext_ok = (uint8_t)(s->rec_auto && empty);
    } else
        s->ext_ok = 0;
    s->ext_noted = 0;
    if (!on) {
        const uint32_t f = pat_lock();                /* (it notes the length: the interrupt's ring, rec_len) */
        ext_trim(s);
        pat_unlock(f);
    }
}

/* seq_rec_pos's, with d the step it is from the playing one: -1 (the look-ahead's one before), 0, 1 (nearer the next) */
static int rec_pos(const seq_t *s, int trk, int *d)
{
    const seq_trk_t *tr;
    const tpat_t *tp;
    uint32_t L;
    *d = 0;
    if (trk < 0 || trk >= NSEQT)
        return 0;
    tr = &s->t[trk];
    tp = tpat(s, trk);
    if (!s->playing || !tr->started)
        return 0;
    L = tr->step_q8 ? tr->step_q8 : seq_step_q8(s, trk);
    if (tr->age < s->ahead) {         /* (the look-ahead: the step has not sounded yet; the one before is heard) */
        uint32_t age = tr->age + L - s->ahead;
        if (age > L / 2u)
            return tr->pos;
        *d = -1;
        return step_before(s, trk, tp, tr->pos);
    }
    if (tr->age - s->ahead > L / 2u) {
        *d = 1;
        return step_after(s, trk, tp, tr->pos);
    }
    return tr->pos;
}
int seq_rec_pos(const seq_t *s, int trk)
{
    int d;
    return rec_pos(s, trk, &d);
}

int seq_rec_at(const seq_t *s, int trk, int param)
{
    int p, d, own, at;
    if (trk_off(s, trk))
        return -1;                    /* (its scene's "-": nothing written) */
    p = rec_pos(s, trk, &d);
    if (is_drum(s, trk) && s->t[trk].started && (at = drum_at(s, trk, tp_dkey(param), &own)) >= 0)
        p = (at + d + own) % own;     /* (a key's motion: on its drum's own step, when it has a length of its own) */
    return p;
}

int seq_step_rec(seq_t *s, int trk, int step, int note, int vel)
{
    step_t *st;
    int i;
    if (trk < 0 || trk >= NSEQT || step < 0 || step >= NSTEP || note < 1 || note > 127 || trk_off(s, trk))
        return 0;                                 /* ("-": nothing to write into; no app caller today, the host's) */
    st = pat_stw(s->P, tpat(s, trk), step);
    if (is_drum(s, trk)) {
        if (step_blank(st)) {
            st->vel = (uint8_t)(vel < 1 ? 1 : vel > 127 ? 127 : vel);
            st->len = 0;
        }
        if (!kit_add(st, note))
            return 0;
        kit_rec_fresh(s, trk, step, note);
        return 1;
    }
    if (step_blank(st)) {
        st->note[0] = (uint8_t)note;
        st->vel = (uint8_t)(vel < 1 ? 1 : vel > 127 ? 127 : vel);
        st->len = 0;
        return 1;
    }
    for (i = 0; i < SN; i++)
        if (st->note[i] == note)
            return 0;
    for (i = 0; i < SN; i++)
        if (!st->note[i]) {
            st->note[i] = (uint8_t)note;
            return 1;
        }
    return 0;
}

int seq_step_add_notes(seq_t *s, int trk, int step, const uint8_t *notes, int n, int vel)
{
    step_t *st;
    int i, k = 0;
    if (trk < 0 || trk >= NSEQT || step < 0 || step >= NSTEP || trk_off(s, trk))
        return 0;                                 /* ("-": nothing to write into; no app caller today, the host's) */
    st = pat_stw(s->P, tpat(s, trk), step);
    for (i = 0; i < n; i++)
        if (is_drum(s, trk))
            kit_toggle(st, notes[i]);
        else
            step_toggle_note(st, notes[i]);
    if (vel > 0 && !step_blank(st))
        st->vel = (uint8_t)(vel > 127 ? 127 : vel);
    if (is_drum(s, trk))
        return __builtin_popcount(kit_mask(st));
    for (i = 0; i < SN; i++)
        k += st->note[i] != 0;
    return k;
}
