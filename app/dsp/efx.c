/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8's effects catalog (efx.h): the rows, the knobs' words, the memory a place gives an effect, the pool, and the
 * slot that runs one. No DSP of its own: the kernels are fx.c's (the sends' five), synth.c's (the character's seven,
 * char_bus: the stage a kit's pair runs) and efx_ins.c's (the residual rows: the runner's third path), and the slot's
 * work is the mix, the glides and the memory's bookkeeping.
 *
 * The rows are upstream's (`git -C ../fm1-loom show origin/main:app/dsp/efx.c`), holding this tree's set: the
 * character's seven as upstream's dirt and color rows (upstream's words are this tree's two knobs: fold's tone is its
 * bias, crush's its which, ring's its ratio, tilt's amount its pivot), the sends' five as upstream has them (the delay
 * with its four extras: fine, width, wobble, smear), and the reverb one row for its thirteen modes.
 *
 * Defaults are today's: the character's 64/64 (synth.c's FIXED), the sends' from fx.c's FXT_DEFAULT. The reverb's row
 * is lush S's (RV_LUSH_DEFAULT: 64 64 56, damp 48) with RV_LUSH_S as its type, so a reverb picked fresh is lush S
 * (upstream's, LOOM e1bbf4ea; the plate's until 2026-12-18, an audible change the owner confirms on the unit). */
#include "efx.h"
#include "efx_ins.h"                  /* the residual rows' kernels: the runner's third path */
#include "synth.h"                    /* char_bus, chbus_t: the character's seven on a slot's pair, as on a kit's */
#include "fastmath.h"
#include "qmath.h"                     /* the audio path's maths */
#include "plat.h"                     /* plat_lock: the clear step's bookkeeping against the interrupt's marks */

NAMES(EFG_NAME, NEFG, "", "dirt", "color", "movement", "space");
/* the catalog's names in the ids' order: tp_info_par's value list for a track's Insert 2 effect (synth.h TP_I2EF), which
 * is the one list of them a page, a lock's value or the store's dump can name. EFX's rows carry the same names -- a
 * table of structs cannot take its strings from another array -- so efx_test compares the two, and a rename in one place
 * that misses the other fails the suite */
NAMES(EF_NAME, NEF, "off", "drive", "fold", "crush", "ring", "tilt", "tape", "sampler", "lofi",
                                  "phaser", "chorus", "delay", "reverb", "tremolo", "autowah", "univibe", "juno",
                                  "rat", "rumble", "gate");
/* the words (efx_info_t word): every knob's name once, by number, so a name is written beside its neighbours and an
 * empty knob is the same "-" in every row */
enum { W_NONE, W_AMOUNT, W_TONE, W_BIAS, W_WHICH, W_DEPTH, W_RATIO, W_PIVOT, W_TILT, W_RATE, W_BITS, W_SMOOTH,
       W_WIDTH, W_FREQ, W_FEEDBACK, W_DECAY, W_TIME, W_REPEATS, W_FINE, W_SIZE, W_DAMP, W_TYPE, W_PAN, W_SENSE,
       W_RESO, W_VIBRATO, W_MODE, W_DISTORT, W_FILTER, W_LEVEL, W_PATTERN, W_LENGTH, W_VARY, W_SWING, W_STYLE, W_SYNC,
       W_WOBBLE, W_SMEAR, NW };
static const name_t WORD[NW] = {NM_NONE, NM(amount), NM(tone), NM(bias), NM(bits_rate), NM(depth), NM(ratio), NM(pivot), NM(tilt),
                                     NM(rate), NM(bits), NM(smooth), NM(width), NM(frequency), NM(feedback), NM(decay), NM(time), NM(repeats),
                                     NM(fine), NM(size), NM(damp), NM(type), NM(pan), NM(sense), NM(reso), NM(vibrato), NM(mode),
                                     NM(distort), NM(filter), NM(level), NM(pattern), NM(length), NM(vary), NM(swing), NM(style),
                                     NM(sync), NM(wobble), NM(smear)};
#define KN(a, b, c) {W_##a, W_##b, W_##c
#define XS(a, b, c, d) W_##a, W_##b, W_##c, W_##d}
const efx_info_t EFX[NEF] = {
    {NM(off), EFG_NONE, 0, KN(NONE, NONE, NONE), XS(NONE, NONE, NONE, NONE), {0, 0, 0}, {EK_NN, EK_NN, EK_NN},
     {0, 0, 0, 0}, 0, 0},
    {NM(drive), EFG_DIRT, 0, KN(AMOUNT, TONE, NONE), XS(NONE, NONE, NONE, NONE), {64, 64, 0}, {EK_PCT, EK_BIP, EK_NN},
     {0, 0, 0, 0}, 0, 0},
    {NM(fold), EFG_DIRT, 0, KN(AMOUNT, BIAS, NONE), XS(NONE, NONE, NONE, NONE), {64, 64, 0}, {EK_PCT, EK_BIP, EK_NN},
     {0, 0, 0, 0}, 0, 0},
    {NM(crush), EFG_DIRT, 0, KN(AMOUNT, WHICH, NONE), XS(NONE, NONE, NONE, NONE), {64, 64, 0}, {EK_PCT, EK_BIP, EK_NN},
     {0, 0, 0, 0}, 0, 0},
    {NM(ring), EFG_DIRT, 1, KN(DEPTH, RATIO, NONE), XS(NONE, NONE, NONE, NONE), {64, 64, 0}, {EK_PCT, EK_RATIO, EK_NN},
     {0, 0, 0, 0}, 0, 0},
    {NM(tilt), EFG_COLOR, 0, KN(PIVOT, TILT, NONE), XS(NONE, NONE, NONE, NONE), {64, 64, 0}, {EK_NN, EK_BIP, EK_NN},
     {0, 0, 0, 0}, 0, 0},
    {NM(tape), EFG_COLOR, 1, KN(AMOUNT, TONE, NONE), XS(NONE, NONE, NONE, NONE), {64, 64, 0}, {EK_PCT, EK_NN, EK_NN},
     {0, 0, 0, 0}, 0, 0},
    {NM(sampler), EFG_COLOR, 0, KN(AMOUNT, TONE, NONE), XS(NONE, NONE, NONE, NONE), {64, 64, 0}, {EK_PCT, EK_NN, EK_NN},
     {0, 0, 0, 0}, 0, 0},
    {NM(lofi), EFG_COLOR, 0, KN(RATE, BITS, SMOOTH), XS(WIDTH, NONE, NONE, NONE), {80, 80, 64}, {EK_NN, EK_NN, EK_PCT},
     {40, 0, 0, 0}, 0, 0},
    {NM(phaser), EFG_MOVE, 0, KN(FREQ, DEPTH, RATE), XS(FEEDBACK, STYLE, SYNC, NONE), {50, 90, 50},
     {EK_NN, EK_PCT, EK_NN}, {80, 0, 0, 0}, 0, 0},   /* (STYLE: the allpass phaser 0, jet 1, deep 2; SYNC: off, 1, 2, 4,
                                                      * 8 bars -- upstream's, 4734f38f efx.c) */
    {NM(chorus), EFG_MOVE, 0, KN(RATE, DEPTH, FEEDBACK), XS(WIDTH, NONE, NONE, NONE), {50, 86, 20},
     {EK_NN, EK_PCT, EK_PCT}, {127, 0, 0, 0}, 0, 0},
    {NM(delay), EFG_SPACE, 0, KN(TIME, REPEATS, TONE), XS(FINE, WIDTH, WOBBLE, SMEAR), {83, 56, 64},
     {EK_DIV, EK_NN, EK_NN}, {64, 127, 0, 0}, 0, 0},   /* (upstream's extras, LOOM eb136ead / ae8dc299: fine, width,
                                                         * wobble, smear) */
    {NM(reverb), EFG_SPACE, 0, KN(SIZE, DECAY, TONE), XS(TYPE, DAMP, NONE, NONE), {64, 64, 56},
     {EK_NN, EK_NN, EK_BIP}, {RV_LUSH_S, 48, 0, 0}, 0, 0},   /* (lush S at its defaults: a reverb picked, LOOM e1bbf4ea;
                                                              * the plate's until 2026-12-18, 100 40 44, damp 72) */
    {NM(tremolo), EFG_MOVE, 0, KN(RATE, DEPTH, PAN), XS(NONE, NONE, NONE, NONE), {4, 80, 0}, {EK_SYNC, EK_PCT, EK_PCT},
     {0, 0, 0, 0}, 0, 0},                    /* (upstream's, 6bcf91c efx.c:49: the rate a division of the tempo or Hz) */
    {NM(autowah), EFG_MOVE, 0, KN(SENSE, RESO, DECAY), XS(NONE, NONE, NONE, NONE), {80, 70, 50}, {EK_NN, EK_NN, EK_NN},
     {0, 0, 0, 0}, 0, 0},                    /* (upstream's, 6bcf91c efx.c:59) */
    {NM(univibe), EFG_MOVE, 0, KN(RATE, DEPTH, VIBRATO), XS(NONE, NONE, NONE, NONE), {70, 90, 0},
     {EK_SYNC, EK_PCT, EK_PCT}, {0, 0, 0, 0}, 0, 0},   /* (upstream's, 6bcf91c efx.c:53: the rate as tremolo's) */
    {NM(juno), EFG_MOVE, 0, KN(MODE, TONE, NONE), XS(NONE, NONE, NONE, NONE), {0, 70, 0}, {EK_LIST, EK_NN, EK_NN},
     {0, 0, 0, 0}, 0, 0},                    /* (upstream's, 6bcf91c efx.c:57: its mode a list, I, II, I+II) */
    {NM(rat), EFG_DIRT, 0, KN(DISTORT, FILTER, LEVEL), XS(NONE, NONE, NONE, NONE), {70, 50, 80}, {EK_NN, EK_NN, EK_NN},
     {0, 0, 0, 0}, 0, 0},                    /* (upstream's, 6bcf91c efx.c:33) */
    {NM(rumble), EFG_SPACE, 0, KN(DECAY, TONE, NONE), XS(NONE, NONE, NONE, NONE), {55, 80, 0}, {EK_NN, EK_NN, EK_NN},
     {0, 0, 0, 0}, 1, 1},                    /* (upstream's, 6bcf91c efx.c:63; the one row that hears a kit's kicks
                                              * -- upstream's ad7e73d -- and whose kernel says whether it rings) */
    {NM(gate), EFG_MOVE, 0, KN(PATTERN, RATE, LENGTH), XS(VARY, SMOOTH, SWING, NONE), {1, 45, 114},
     {EK_LIST, EK_DIV, EK_PCT}, {0, 19, 0, 0}, 0, 0},   /* (upstream's, 7c312d88 efx.c:73: trance, 1/16, 90 % open;
                                                         * 1 ms) */
};
#undef KN
#undef XS
/* upstream's order (off, drive, rat, fold, crush, ring, tilt, tape, sampler, lofi, tremolo, gate, phaser, univibe,
 * chorus, juno, autowah, delay, rumble, reverb: 7c312d88 efx.c EFX_ORDER) of the rows this build has; efx_test holds it
 * to that. The tilt is a colour since LOOM 7c312d88 (the list's groups each one run; its id and place unchanged), and
 * the gate beside the tremolo (7c312d88: its id appended, its place in the list here) */
const uint8_t EF_ORDER[NEF] = {EF_OFF, EF_DRIVE, EF_RAT, EF_FOLD, EF_CRUSH, EF_RING, EF_TILT, EF_TAPE, EF_SAMPLER,
                               EF_LOFI, EF_TREMOLO, EF_GATE, EF_PHASER, EF_UNIVIBE, EF_CHORUS, EF_JUNO, EF_AUTOWAH,
                               EF_DELAY, EF_RUMBLE, EF_REVERB};
/* the place 0 and its increment the boot tempo's, 120 BPM (efx_bpm's, and seq_tempo's until a project says otherwise):
 * 120 / (15 * 44100) sixteenths a frame. Never 0: the gate's kernel (upstream's, line for line) divides by its rate, and
 * at 0 a step's frame count is inf, cast to uint32_t (UB; ARM64 saturates, + 1 wraps to 0) -- a loop that never ends,
 * in the audio interrupt. So a gate or jet run before the first render_sub sets the feed, or by a host test that never
 * sets it (slew_test), still moves. The engine's first stretch sets both (engine.c's own song_inc boots the same) */
volatile float efx_song, efx_song_inc = EFX_SONG_INC0;
void efx_song_set(float six, float inc)
{
    efx_song = six;
    efx_song_inc = inc;
}
text_t efx_list_name(int ef, int k, int v)   /* (upstream's, d3c06339 efx.c:103-108: juno's modes, the byte modulo
                                                    * 3 as its kernel reads it; the gate's patterns) */
{
    NAMES_H(JUNO_MODE, 3, "I", "II", "I+II");
    if (ef == EF_GATE && k == 0)                  /* (a byte past the list -- a store's, a lock's, MOD's -- reads "all", as
                                                   * efx_gate_levels plays it: upstream names v % EFX_NGATE, which is not
                                                   * what sounds. A page prints what sounds: spec §2) */
        return nm_at(EFX_GATE_N, v < 0 || v >= EFX_NGATE ? 0u : (uint32_t)v);
    return ef == EF_JUNO && k == 0 ? nm_at(JUNO_MODE, (uint32_t)(v < 0 ? 0 : v) % 3u) : TXT(NM_BLANK);
}
/* (a byte past either list -- a store's, an aux track's unchecked bytes, a lock made before the effect was the phaser, the
 * master's MS_CX2/CX3 at master_max's 127 -- is named as it plays: STYLE above 2 the allpass phaser, phaser_mode's rule;
 * SYNC above 4 8 bars, the dispatch's clamp. Upstream names v through its tp_info_t's hi, which a stored byte can pass) */
text_t efx_extra_name(int ef, int x, int v)
{
    NAMES_H(PH_STYLE_N, 3, "phaser", "jet", "deep");   /* (upstream's, 4734f38f synth.c) */
    NAMES_H(PH_SYNC_N, 5, "off", "1 bar", "2 bars", "4 bars", "8 bars");
    if (!efx_extra_named(ef, x))
        return 0;
    if (x == 1)
        return nm_at(PH_STYLE_N, v > 0 && v <= 2 ? (uint32_t)v : 0u);
    return nm_at(PH_SYNC_N, v < 0 ? 0u : v > 4 ? 4u : (uint32_t)v);
}
int efx_extra_top(int ef, int x)
{
    return ef == EF_PHASER && x == 1 ? 2 : ef == EF_PHASER && x == 2 ? 4 : 127;
}
text_t efx_knob_name(int ef, int k)
{
    const int w = ef >= 0 && ef < NEF && k >= 0 && k < 7 ? EFX[ef].word[k] : W_NONE;
    return k >= 3 && w == W_NONE ? 0 : TXT(WORD[w]);       /* (an absent extra has no name: not "-", nothing at all) */
}
text_t efx_knob_word(int ef, int mode, int k)
{
    if (ef == EF_REVERB && mode == RV_PLATE && k == 1)
        return T(motion);                              /* (the plate's second knob: fx_knob_name's, fx.c) */
    if (ef == EF_REVERB && mode == RV_SHIMMER && k == 4)
        return T(shimmer);                             /* (its damping fixed: the octaves fed back; upstream's, LOOM
                                                        * a93e5aa5 efx_knob_word) */
    return efx_knob_name(ef, k);
}

/* -------------------------------------------------- the memory an effect needs --- */
static float efx_bpm = 120.0f;                /* efx_tempo's; 120 until told, as a slot's bpm is (fx.c's delay) */
void efx_tempo(float bpm)
{
    if (bpm > 20.0f)
        efx_bpm = bpm;
}

/* a delay time's division of the tempo, in sixteenths, from its name: the delay's divisions are the list's first eleven
 * (app/dsp/divs.h); the arp reads the list through its own order (ARP_DIV), so a new division arrives here with its name
 * and not as a second table */
/* the plate's line, int16: a copy of fx.c's static RV_CAP and RV_AP sums (efx.h: why, and where it becomes shared) */
#define RV_PLATE_N (2125 + 2262 + 2431 + 2581 + 556 + 441 + 579 + 457)
_Static_assert(RV_PLATE_N <= FX_RV_LEN, "the plate's line fits the reverb's");
/* a slot's kernel states, int16, at the head of its run (efx.h EFX_SLOT_BYTES: the slot keeps none of them; fx.c's
 * own _Static_assert holds them to FX_STATE_BYTES) */
#define EFX_ST_N (FX_STATE_BYTES / 2)
_Static_assert(FX_STATE_BYTES % 2 == 0, "the states' bytes are whole int16");
/* a reverb mode's line, int16: the plate addresses its own places in it; the lush family and the SPU modes address
 * theirs masked with their ring's length less one (psxrev.h's spu_rd / spu_wr, fx.c's lu_at), so their ring is the whole
 * line: FX_RV_LEN, lush S's FX_RV_LEN_S (fx.h fx_rv_ring) */
static int32_t rv_line(int mode)
{
    return mode == RV_PLATE ? (int32_t)RV_PLATE_N : fx_rv_ring(mode);
}
/* a delay's lines in bytes (both sides, at the time and the fine at the tempo), with wobble's room past the time while
 * WOBBLE is on, smear's room past the lines while SMEAR is on (else the EFX_SMEAR_N they always had), and a send's lag.
 * With both extras at 0 the numbers they always were, so no project's pool moves (spec 2026-12-18) */
static int32_t dl_bytes(int time, int fine, int wob, int smear, int place)
{
    return 2 * (2 * (fx_delay_line(time, fine, efx_bpm) + (wob ? FX_WOB_N : 0)) +
                (smear ? FX_SMEAR_ROOM : EFX_SMEAR_N)) + (place == EFXP_SEND ? 2 * 256 : 0);
}
/* the blocks a run of this many bytes asks for (efx.h: rounded up) */
static int need_bytes(int32_t bytes)
{
    return (int)((bytes + (int32_t)EFX_BLOCK - 1) / (int32_t)EFX_BLOCK);
}
/* the same for a kernel's run: its lines' bytes, and FX_STATE_BYTES at their head for the kernels' own state */
static int need_blocks(int32_t lines)
{
    return need_bytes(lines + (int32_t)FX_STATE_BYTES);
}
/* the chorus's and the lofi's line: fx.c's CHO_N int16, which its taps read whole, whatever fx_grant's clen
 * is. The catalog's three blocks are the run -- the line past the kernels' states -- and it must hold all of it, or a
 * smaller future grant would read past the run into another holder's blocks */
#define EFX_CHO_N 2048                        /* int16 (fx.c's CHO_N; fx.h's FXSLOT_BYTES counts it and the states) */
_Static_assert(2 * EFX_CHO_N + FX_STATE_BYTES <= 3 * EFX_BLOCK,
               "the chorus's three-block run holds its whole line (fx.c's CHO_N)");
_Static_assert((FXSLOT_BYTES - FX_STATE_BYTES) / 2 == EFX_CHO_N, "fx.h's slot bytes are the chorus's line and the states");
/* ---- tape's wow off the voices (the master, a send): a short line in one block of the pool ---- */
typedef struct {
    int16_t line[2][EFX_WOW_N];                  /* the pair, a side (int16 at 2^14 to 1: +-2) */
    float wc, ws, fc, fs;                        /* the wow's phasor and the flutter's (ws, fs the sines; all 0 in a
                                                  * cleared block, which wow_run starts at phase 0) */
    int32_t pos;
} efx_wow_t;
_Static_assert(sizeof(efx_wow_t) <= EFX_BLOCK, "tape's wow: its line in one block of the pool");
/* the wow's two LFOs as phasors in the coupled form (Minsky's circle): c -= e s; s += e c, two multiplies and two adds
 * a sample, no sine. s is a pure sine at the angle t a sample where e = 2 sin(t / 2), so e sets the rate exactly (0.55
 * Hz and 6.1 Hz at 44.1 kHz, e rounded to float: under 1e-4 cents). Its amplitude is held by c^2 + s^2 - e c s, which
 * the form keeps but for rounding; one Newton step brings it back to 1 each time the line wraps (every EFX_WOW_N
 * samples, by the line's place, so a block called whole and in pieces renormalises on the same samples). Was fm_sin_pi
 * of a phase, twice a sample: 1.4 points a block wherever the tape is on (cheap-maths spec 7.1) */
#define EFX_WOW_E 7.8361721e-05f                 /* 2 sin(pi 0.55 / 44100) */
#define EFX_FLUT_E 8.6910270e-04f                /* 2 sin(pi 6.1 / 44100) */
/* the pair, in place, through the line read at a wandering delay: EFX_WOW_AT samples, dep more or less (the wow 0.55 Hz,
 * its flutter 6.1 Hz an eighth as deep). Upstream's wow_run (LOOM cb4bf4d) and the master colour's own line, the LFOs
 * as phasors (above): efx_test.c holds the colour's as the frozen reference, with the same phasors. In the RAM code
 * (size_fns.py RAM_SETS: the master tape's per-sample path), called from slot_render in the flash through a pointer */
static __attribute__((noinline)) void wow_run(efx_wow_t *w, float dep, float *l, float *r, uint32_t n)
{
    float wc = w->wc, ws = w->ws, fc = w->fc, fs = w->fs;
    int32_t pos = w->pos;
    uint32_t i = 0;
    if (__builtin_expect(wc == 0.0f && ws == 0.0f, 0))   /* (a cleared block: both at phase 0) */
        wc = 1.0f, ws = 0.0f, fc = 1.0f, fs = 0.0f;
    while (i < n) {
        const uint32_t to = (uint32_t)(EFX_WOW_N - pos), e = n - i > to ? i + to : n;   /* (to the line's wrap) */
        for (; i < e; i++) {
            float d, fr, a0, a1;
            int32_t k, k0, k1;
            w->line[0][pos] = (int16_t)(fm_clampf(l[i], -1.99f, 1.99f) * 16384.0f);
            w->line[1][pos] = (int16_t)(fm_clampf(r[i], -1.99f, 1.99f) * 16384.0f);
            wc -= EFX_WOW_E * ws;
            ws += EFX_WOW_E * wc;
            fc -= EFX_FLUT_E * fs;
            fs += EFX_FLUT_E * fc;
            d = EFX_WOW_AT + dep * (ws + 0.125f * fs);
            k = (int32_t)d;
            fr = d - (float)k;
            k0 = (pos - k) & (EFX_WOW_N - 1);
            k1 = (k0 - 1) & (EFX_WOW_N - 1);
            a0 = (float)w->line[0][k0], a1 = (float)w->line[0][k1];
            l[i] = (a0 + fr * (a1 - a0)) * (1.0f / 16384.0f);
            a0 = (float)w->line[1][k0], a1 = (float)w->line[1][k1];
            r[i] = (a0 + fr * (a1 - a0)) * (1.0f / 16384.0f);
            pos = (pos + 1) & (EFX_WOW_N - 1);
        }
        if (pos == 0) {                          /* (the wrap: both phasors back to amplitude 1) */
            const float gw = 1.5f - 0.5f * (wc * wc + ws * ws - EFX_WOW_E * wc * ws);
            const float gf = 1.5f - 0.5f * (fc * fc + fs * fs - EFX_FLUT_E * fc * fs);
            wc *= gw, ws *= gw, fc *= gf, fs *= gf;
        }
    }
    w->wc = wc, w->ws = ws, w->fc = fc, w->fs = fs;
    w->pos = pos;
}
#ifdef PLAT_HOST
void efx_host_wow(int16_t *mem, float dep, float *l, float *r, uint32_t n)
{
    wow_run((efx_wow_t *)(void *)mem, dep, l, r, n);
}
#endif
#ifdef PLAT_HOST
#define EFX_SLOW efx_host_slow
#else
#define EFX_SLOW 0
#endif
#ifdef PLAT_HOST
HOST_INSTR int efx_host_slow;                 /* (efx.h: efx_test's; 0, the fast paths on) */
HOST_INSTR int efx_host_settled;              /* (efx.h: efx_ins_match's; 0 in every other build) */
HOST_INSTR int efx_host_row;                  /* (efx.h: efx_test's; 0, none) */
#endif
int efx_need(int ef, int mode, int place)
{
    int32_t n;                                    /* bytes the effect's lines take */
#ifdef PLAT_HOST
    if (efx_host_row != EF_OFF && ef == efx_host_row)
        return 1;                                 /* (the host's row: a block of its own, no kernel states at its head) */
#endif
    switch (ef) {
    case EF_CHORUS: case EF_LOFI: n = 2 * EFX_CHO_N; break;   /* (fx.c's CHO_N, read in both places) */
    case EF_DELAY:                                /* (fx.c's own arithmetic at the fine's centre: delay_secs) */
        n = dl_bytes(mode, 64, 0, 0, place);
        break;
    case EF_REVERB: n = 2 * rv_line(efx_mode_run(mode)); break;
    case EF_PHASER:
        if (mode > 0)                             /* jet, deep (phaser_mode: style and SYNC): its line, one block exactly, no
                                                   * kernel states at its head (its filters, its write index and its
                                                   * sweep are the slot's own) */
            return need_bytes(2 * EFX_INS_N);
        n = 0;                                    /* the allpass phaser: its states alone, no line */
        break;
    case EF_TAPE:                                 /* its wow's block, on the master and on a send, with no kernel states at
                                                   * its head; a track's tape bends its voices, a kit's has none */
        return place != EFXP_TRACK ? need_bytes((int32_t)sizeof(efx_wow_t)) : 0;
    case EF_TREMOLO: return 0;                    /* its gains' ramps and its phase are the slot's own (efx_ins_st_t):
                                                   * no line, in every place */
    case EF_AUTOWAH: return 0;                    /* its integrators and its level are the slot's own: no line */
    case EF_UNIVIBE: return 0;                    /* its allpasses, its lamp and its phase are the slot's own: no line */
    case EF_RAT: return 0;                        /* its poles, its powers and its gain are the slot's own: no line */
    case EF_JUNO: return need_bytes(2 * EFX_INS_N);   /* its line, one block exactly: no kernel states at its head (its
                                                   * poles and its reads are the slot's own) */
    case EF_RUMBLE: return need_bytes(2 * EFX_RB_N);   /* its places, diffusers and lines (efx_ins.h): two blocks, no
                                                   * kernel states at its head (its filters, peaks and counts are the
                                                   * slot's own) */
    case EF_GATE: return 0;                       /* its gain, place and levels are the slot's own: no line */
    default: return 0;                            /* the character's seven: their stage's state is the slot's */
    }
    return need_blocks(n);
}

/* ---------------------------------------------------------- the one pool --- */
#define EFX_MW ((int)((EFX_MAX + 31) / 32))    /* the masks' words */
#define EFX_CLEAR_N 64                        /* int16 a clear step: a block's 1024 in sixteen calls */
/* the masks hold the blocks the pool can give (efx_nb is clamped to EFX_MAX), and a step divides a block, so no step
 * straddles two of them */
_Static_assert((int)EFX_MAX <= 32 * EFX_MW, "the masks hold EFX_MAX blocks");
_Static_assert(EFX_INS_N % EFX_CLEAR_N == 0, "a clear step divides a block");
int16_t *efx_pool;
int efx_nb;
efx_mask_t efx_send_used;
uint8_t efx_send_wait;
static uint16_t efx_gen;                      /* the pool's generation: every reset moves it on, so a slot cannot keep
                                              * a run the reset gave away (efx_slot_alloc) */
static efx_mask_t efx_trk_used;               /* the track slots' runs (the sends' and the master's: efx_send_used) */
/* the blocks still stale (their bytes not yet zeroed by efx_clear_step), and the cursor's place: a block and how far
 * into it the last step got */
static efx_mask_t efx_fresh;
static int efx_clr_b, efx_clr_off;
/* the fresh map's version: every mark (a grant's, a reset's, a packing's -- all the interrupt's) moves it on, so the clear step can
 * tell that the map moved under it. volatile: the interrupt writes it and the main loop reads it, and a read the
 * optimiser elides (nothing in the step writes it, so it could) is the guard gone -- the built image's compare is
 * checked, and an elided one is a finding */
static volatile uint16_t efx_marks;
/* this block's packing (efx_place): 0 none yet, 1 done, 2 done and a further ask waits for the next block's */
static uint8_t efx_pack;
#ifdef PLAT_HOST
HOST_INSTR void (*efx_host_clear_hook)(void); /* (the host's: a call inside a clear step, where an interrupt's reset
                                               * would land -- efx_test's; the firmware has no seam) */
HOST_INSTR uint32_t efx_host_clear_steps;     /* (efx_test's and the scenario's: the steps that zeroed a slice, so a
                                               * shed slot's return that re-cleared would show) */
HOST_INSTR uint32_t efx_host_renders;         /* (efx_test's: the blocks slot_render took -- a shed slot's kernel is
                                               * stopped when this number stops moving) */
HOST_INSTR uint32_t efx_host_in_seen;         /* (engine_slot_test's: the blocks slot_render took with a side input holding a non-zero
                                               * sample, so a kit that hears kicks is seen handing it one) */
void efx_host_clear_reset(void) { efx_host_clear_steps = 0; }
#define efx_lock() 0u                         /* (the host and the web have no interrupt to mask) */
#define efx_unlock(f) ((void)(f))
#else
#define efx_lock() plat_lock()                /* (nests: a clear step inside an interrupt is safe too) */
#define efx_unlock(f) plat_unlock(f)
#endif
static uint32_t efx_word(int w, int at, int nb)   /* word w's bits of the blocks at .. at + nb - 1 */
{
    int lo = at - 32 * w, hi = at + nb - 32 * w;
    lo = lo < 0 ? 0 : lo;
    hi = hi > 32 ? 32 : hi;
    return nb <= 0 || hi <= lo ? 0u : (hi - lo >= 32 ? ~0u : (1u << (hi - lo)) - 1u) << lo;
}
void efx_mark(efx_mask_t *m, int at, int nb)
{
    int w;
    for (w = 0; w < EFX_MW; w++)
        m->w[w] |= efx_word(w, at, nb);
}
int efx_meets(const efx_mask_t *m, int at, int nb)
{
    int w;
    for (w = 0; w < EFX_MW; w++)
        if (m->w[w] & efx_word(w, at, nb))
            return 1;
    return 0;
}
int efx_fit(const efx_mask_t *m, int need)        /* (one pass: the first run of free blocks to reach need) */
{
    int run = 0, b;
    if (need <= 0)
        return 0;
    for (b = 0; b < efx_nb; b++) {
        run = m->w[b >> 5] >> (b & 31) & 1u ? 0 : run + 1;
        if (run == need)
            return b - need + 1;
    }
    return -1;
}
static int fresh_at(int b)                        /* is block b stale (and one the pool has) */
{
    return b >= 0 && b < efx_nb && (efx_fresh.w[b >> 5] >> (b & 31) & 1u);
}
static void mark_fresh(int at, int nb)            /* the blocks at .. at + nb - 1 newly given: their bytes are stale */
{
    int b;
    for (b = at; b < at + nb && b < efx_nb; b++)
        efx_fresh.w[b >> 5] |= 1u << (b & 31);
    efx_marks++;                                  /* (the map moved: a clear step in flight starts over) */
}
static int fresh_left(void)                       /* int16 the pool still has to zero */
{
    int w, n = 0;
    for (w = 0; w < EFX_MW; w++)
        n += __builtin_popcount(efx_fresh.w[w]);
    n *= EFX_INS_N;
    if (n > 0 && fresh_at(efx_clr_b))             /* (the cursor's block is counted whole: its start is already clear) */
        n -= efx_clr_off;
    return n;
}
int efx_clear_step(void)
{
    uint16_t mark = efx_marks;                    /* (the map's version as this step scans it) */
    uint32_t lock;
    int c0, b, off, i, left;
    if (!efx_pool || efx_nb <= 0)
        return 0;
    /* the cursor as this step reads it: a reset (the interrupt's) may move it under these two loads, and the version
     * taken above tells the locked region below that it did -- a cursor from before a reset is not this step's */
    c0 = efx_clr_b;
    off = efx_clr_off;
    /* the next stale block from the cursor on, else the first one behind it (a run given below the cursor) */
    b = c0;
    if (!fresh_at(b))
        for (b = c0 + 1; b < efx_nb && !fresh_at(b); b++)
            ;
    if (b >= efx_nb)
        for (b = 0; b < c0 && !fresh_at(b); b++)
            ;
    if (!fresh_at(b)) {                           /* nothing stale: the cursor waits at the start for the next grant */
        lock = efx_lock();
        efx_clr_b = efx_clr_off = 0;
        left = fresh_left();
        efx_unlock(lock);
        return left;
    }
    if (b != c0)                                  /* (a new block: its slice starts at its own start) */
        off = 0;
#ifdef PLAT_HOST
    if (efx_host_clear_hook)
        efx_host_clear_hook();
#endif
    /* the slice and its bookkeeping, indivisible: the version's second read, the zeros, the cursor, the block's bit and
     * the count are one update, so no writer of the map (a grant's mark, a reset's, a run moved: pool_pack) can land
     * between them. The version is read before the zeros are written: a run the interrupt moved may play from the very
     * block this step picked. If the map moved since the scan, nothing is written and the step starts over. The lock
     * holds the interrupt off for 64 int16 at most, never for the scan. */
    lock = efx_lock();
    if (mark == efx_marks) {                      /* (the map as the step scanned it: nothing was given back, moved or
                                                   * marked stale since) */
#ifdef PLAT_HOST
        efx_host_clear_steps++;
#endif
        for (i = 0; i < EFX_CLEAR_N; i++)
            efx_pool[b * EFX_INS_N + off + i] = 0;
        off += EFX_CLEAR_N;
        if (off >= EFX_INS_N) {                   /* (a block is zero: it is no longer stale) */
            efx_fresh.w[b >> 5] &= ~(1u << (b & 31));
            off = 0;
            b++;
        }
        efx_clr_b = b;                            /* (the cursor is written here, in the locked region, and nowhere
                                                   * else but a reset: its two words are one state) */
        efx_clr_off = off;
    } else {
        efx_clr_b = efx_clr_off = 0;              /* (efx_pool_reset's invariant: every block is stale until the
                                                   * cursor has zeroed it -- the reset's cursor, not this step's) */
    }
    left = fresh_left();
    efx_unlock(lock);
    return left;
}
void efx_pool_reset(void)
{
    int w;
    for (w = 0; w < EFX_MW; w++)
        efx_send_used.w[w] = efx_trk_used.w[w] = efx_fresh.w[w] = 0u;
    efx_clr_b = efx_clr_off = 0;
    if (efx_nb > 0)
        mark_fresh(0, efx_nb);                    /* (a load gives every run back: every block's bytes are stale, and
                                                   * none reads clear until efx_clear_step has zeroed it. The version
                                                   * this moves is what makes a step in flight start over: efx_marks) */
    efx_send_wait = 2;
    efx_gen++;
}
void efx_pool_set(int16_t *mem, int nb)
{
    efx_nb = !mem || nb <= 0 ? 0 : nb > (int)EFX_MAX ? (int)EFX_MAX : nb;
    efx_pool = efx_nb > 0 ? mem : 0;
    efx_pool_reset();
}

/* ---------------------------------------------------------------- a slot --- */
#define EFX_SHED_N 441                /* frames the guard's shed fades the mix to silence over: ~10 ms, bounded, so the
                                       * block after a trip is a block with the stage stopped (the mix's own glide is a
                                       * time constant -- 56 % of the wet is there after a block, a tenth of it 90 ms
                                       * on -- and that is not the relief the ladder's 2 -> 3 waits for) */
static int efx_blk = EFX_BLOCK_N;             /* efx_block's: the audio block's frames, EFX_BLOCK_N until told */
void efx_block(int frames)
{
    if (frames > 0)
        efx_blk = frames > 1024 ? 1024 : frames;
}
struct efx_slot {
    uint8_t knob[4];                  /* the three knobs and the mix, as the page sets them (0..127) */
    uint8_t xt[4];                    /* the SEL extras: the effect's own defaults while it is the one picked */
    int8_t ef, mode;                  /* the effect wanted (a catalog id) and, for the reverb, its mode */
    int8_t run_ef, run_mm;            /* the one running, and its mode */
    int8_t got_ef, got_mm;            /* what the run it holds was given for */
    int8_t place;                     /* whose run it is (EFXP_*): a send's need carries the lag's 256 int16, the
                                       * master's, like a send's tape, its wow's block; a track's neither */
    uint8_t told;                     /* 1: a caller that keeps the bytes it told this slot from (synth_kit_set) wrote its
                                       * numbers last: ef, mode, knob, xt and pair. Every setter of one clears it */
    uint16_t fade;                    /* frames the running effect still has to fade to dry over (a change: a block's
                                       * worth; a grown line: four; the guard's step: ~441) -- frames, not calls, so a
                                       * block rendered in pieces fades for as long as a whole one */
    uint16_t fade_b;                  /* how many frames it fades over in all (the fade's origin is this less `fade`;
                                       * the dry's ramp back to whole keeps its frames here: slot_unhold) */
    uint8_t ran;                      /* it rendered in the block just gone (efx_slot_forget clears it, the engine each
                                       * block): the ladder's last level waits for the block that owes nothing */
    uint8_t grow;                     /* 0: no grow; 1: a delay's line is growing (the dry held at its mix's share after
                                       * it, and the effect back at its mix, efx.h), till it starts again; 2: another
                                       * effect was picked meanwhile and refused, and the dry is on its one-block ramp
                                       * back to whole (fade/fade_b are the ramp's frames: slot_unhold); 3: the pool has
                                       * no room for the line a delay's page asks for, so it plays on at `to` and `bpm`
                                       * (delay_keep), or starts again there (slot_claim). Odd: a delay's line is held */
    uint8_t kern;                     /* 1: the run's head holds this slot's kernel states (slot_start laid them out);
                                       * 0: the run is new and its head is not read (efx_slot_clear's gate) */
    uint8_t shed;                     /* the guard's ladder holds it dry (efx_slot_shed): its mix heads for none and its
                                       * kernel does not run, its run and states kept */
    uint8_t shed_f;                   /* the fade in progress is the shed's own (~441 frames): its end keeps the effect
                                       * running, so the return is the same one's mix gliding back up */
    uint8_t pair;                     /* 1: a kit's slot, on its summed pair: ring and tape are stages (efx_slot_pair) */
    uint16_t gen;                     /* the pool's generation its run was given in (a reset gives the marks away) */
    float g[2];                       /* the character's amount and tone as they glide, or the delay's time and fine
                                       * (the mix is `mix`): the two the kernels cannot take as a step */
    float bpm;                        /* the tempo the kernel's time is at: efx_bpm, or while grow is 3 the last its line
                                       * held the time at */
    uint8_t gv[2];                    /* the delay's time and fine as last given to the kernel */
    uint8_t urow;                     /* 1: a row last used `u` (its in), 0: the character (its ch) or nothing --
                                       * slot_start's question, so a character after a row starts on a zeroed ch */
    uint8_t dsm;                      /* 1: the run it holds was laid out with a delay's smear room past the lines
                                       * (FX_SMEAR_ROOM, slot_dl): set where the pool grants it, from SMEAR then */
    float mix;                        /* the mix as it glides (0..127) */
    float fmix;                       /* the mix when the fade began (a fade is this to 0, a straight line) */
    int16_t *mem, *rmem;              /* the run it holds, and the one the runner has taken (its head: the kernels'
                                       * states, efx.h EFX_ST_N; the lines start past them) */
    uint8_t at, nb;                   /* the run's first block and its blocks (EFX_MAX at most) */
    uint8_t to[2];                    /* the time and fine a delay turns to: its page's, or while grow is 3 the last its
                                       * line held */
    union {                           /* one effect runs at a time (a change fades the old one out before the new
                                       * one starts), so the two never hold state at once */
        chbus_t ch;                   /* the character's seven */
        efx_ins_st_t in;              /* a residual row's (efx_ins.h: the slot's own, not its run's) */
    } u;
    uint8_t par[TP_CMIX + 1];         /* char_bus's par: TP_CTYPE .. TP_CMIX (the stage's type, amount, tone, mix) */
    uint8_t hp, lp;                   /* the place's own high-pass and low-pass (efx_slot_filter) */
    uint8_t filt;                     /* 1: it has one; a slot that was never told is flat (no filter at all) */
    uint8_t nowob;                    /* while grow is 3: 1, its line has no room for WOBBLE, and the kernel is given none */
    uint8_t wiped;                    /* 1: the run it holds was granted, or marked to clear again, since its effect
                                       * last started: a lush-family reverb starting on it plays at once (fx_fresh), and a
                                       * delay kept on it needs no other clear (slot_claim) */
    float fk[2];                      /* the place's filter page: its one-poles' coefficients (one page, both sides) */
    float fs[4];                      /* and their states: the high-pass' then the low-pass' of a side, then the
                                       * other's (the character's seven run on the bus pair, not through a kernel) */
};
_Static_assert(sizeof(efx_ins_st_t) <= sizeof(chbus_t), "a row's state is no larger than the character's: the union "
               "costs the slot nothing");
_Static_assert(sizeof(efx_ins_st_t) == 19 * 4, "a row's state is 19 words, each its own (efx_ins.h)");
_Static_assert(__builtin_offsetof(struct efx_slot, told) == EFX_SLOT_TOLD, "efx.h efx_slot_told reads it there");
_Static_assert(EFX_MAX <= 255u, "a run's place and its blocks are bytes");
_Static_assert(sizeof(struct efx_slot) <= EFX_SLOT_BYTES, "a slot, its union included, does not fit EFX_SLOT_BYTES");
_Static_assert(sizeof(struct efx_slot) < FXSLOT_BYTES, "a slot keeps its numbers: its states and lines are its run's");
static fxslot_t *kern(const efx_slot_t *s)        /* the kernels' states, at the head of the run the slot holds */
{
    return (fxslot_t *)(void *)s->mem;
}

/* a catalog effect as fx.c's pick (-1: not one of the sends' five) */
int efx_pick(int ef, int mode)
{
#ifdef PLAT_HOST
    if (efx_host_row != EF_OFF && ef == efx_host_row)
        return -1;                                /* (the host's row: one of the third path's, not the five's) */
#endif
    switch (ef) {
    case EF_CHORUS: return FXT_CHORUS;
    case EF_DELAY: return FXT_DELAY;
    case EF_LOFI: return FXT_LOFI;
    case EF_PHASER: return mode == 0 ? FXT_PHASER : -1;   /* (the allpass phaser; jet and deep are a row: slot_row) */
    case EF_REVERB: return FXT_REVERB + efx_mode_run(mode);
    default: return -1;
    }
}
/* the other way: an fx.h pick's catalog id and its reverb mode (the two bytes a project holds, synth.h fx_pick_stored;
 * a pick no catalog id has -- -1 -- reads as no effect) */
int efx_ef_of_pick(int pick)
{
    if (pick < 0)
        return EF_OFF;                            /* (no pick: no effect, not the first of the five) */
    switch (fx_pick_type(pick)) {
    case FXT_CHORUS: return EF_CHORUS;
    case FXT_DELAY: return EF_DELAY;
    case FXT_LOFI: return EF_LOFI;
    case FXT_PHASER: return EF_PHASER;
    case FXT_REVERB: return EF_REVERB;
    default: return EF_OFF;
    }
}
int efx_mode_of_pick(int pick) { return fx_pick_mode(pick); }
/* a residual row: its kernel is efx_ins.c's, its state the slot's union, and its run (if it has one) carries no
 * kernel states at its head -- the runner's third path (slot_render) */
static int slot_row(int ef, int mode)
{
#ifdef PLAT_HOST
    if (efx_host_row != EF_OFF && ef == efx_host_row)
        return 1;
#endif
    return efx_ins_row(ef) || (ef == EF_PHASER && mode > 0);   /* (the phaser's jet and deep: spec §3) */
}
/* the effects with a line to hide the engine's block in (fx.c's fx_lags, the same three by the catalog's ids) */
static int ef_lags(int ef)
{
    return ef == EF_CHORUS || ef == EF_DELAY || ef == EF_REVERB;
}
/* the effect's four numbers as fx.c takes them, from the page's three knobs, its mix and its extras: the delay's fine
 * and width, the reverb's damp (its mode is `mode`), the chorus's, the lofi's and the phaser's their own fourth */
static void slot_knobs(const efx_slot_t *s, uint8_t k[4])
{
    switch (s->ef) {
    case EF_DELAY: k[0] = s->knob[0]; k[1] = s->xt[0]; k[2] = s->knob[1]; k[3] = s->knob[2]; break;
    case EF_REVERB: k[0] = s->knob[0]; k[1] = s->knob[1]; k[2] = s->knob[2]; k[3] = s->xt[1]; break;
    default: k[0] = s->knob[0]; k[1] = s->knob[1]; k[2] = s->knob[2]; k[3] = s->xt[0]; break;
    }
}
/* the line a run of nb blocks gives a delay a side and the reverb: past the run's head (the kernels' states) and, for
 * a delay, the smear and a send's lag */
static int32_t slot_dl(const efx_slot_t *s)
{
    return s->mem ? (s->nb * EFX_INS_N - EFX_ST_N - (s->dsm ? FX_SMEAR_ROOM : EFX_SMEAR_N) -
                     (s->place == EFXP_SEND ? 256 : 0)) / 2 : 0;
}
static int32_t slot_rvn(const efx_slot_t *s)      /* the reverb's ring: what the run has past its states */
{
    return s->mem ? s->nb * EFX_INS_N - EFX_ST_N : 0;
}
/* a delay whose SMEAR is on over a run laid out without its room: the run is asked again (a grow), so the pool clears it
 * before the new layout uses it -- never re-laid over a kept run's echoes */
static int smear_short(const efx_slot_t *s)
{
    return s->ef == EF_DELAY && s->xt[3] > 0 && !s->dsm;
}
/* the kernels' states told where their lines are in the run (every pointer they keep is made here), for effect ef: a
 * delay's smear room too, past its two lines. The same run gives the same lengths, so a run that moved goes on as it was */
static __attribute__((noinline)) void slot_lines(efx_slot_t *s, int ef)
{
    const int32_t dl = slot_dl(s), used = EFX_ST_N + 2 * dl;
    fx_grant(kern(s), s->mem + EFX_ST_N, dl, slot_rvn(s));
    if (ef == EF_DELAY)
        fx_smear_room(kern(s), s->mem + used, s->nb * EFX_INS_N - used);
}
/* another effect: its extras are its own. The pair filter's *states* are not reset here: the effect that is playing
 * fades out from where it was, on the states its filter had, and zeroing them would pass a settled high-pass' input
 * again for the fade's first samples (a step at every effect change: the review, round 3). slot_start rests them when
 * the new effect starts */
static void slot_defaults(efx_slot_t *s)
{
    int i;
    for (i = 0; i < 4; i++)
        s->xt[i] = EFX[s->ef].xdef[i];
}
/* a phaser's mode is its STYLE (upstream's slot_mode, 4734f38f synth.c): the allpass phaser 0, jet 1, deep 2; a byte past
 * the list (a store's, a lock's, the master's MS_CX2) the allpass phaser. Jet's and deep's carry their SYNC too (efx.h
 * efx_ph_style, efx_ph_sync: style + 3 x SYNC), so a SYNC turn fades a block as a style turn does rather than jump the
 * sweep's phase; a SYNC byte past the list (a store's, a lock's, the master's MS_CX3) is 8 bars,
 * clamped here, so the kernel's 1 << (sync - 1) never shifts by 32 or more */
static int phaser_mode(const efx_slot_t *s)
{
    const int sty = s->xt[1] <= 2 ? s->xt[1] : 0, sync = s->xt[2] > 4 ? 4 : s->xt[2];
    return sty ? sty + 3 * sync : 0;
}
/* the phaser's mode comes from its stored STYLE in both setters, so the order of the two calls does not matter: set
 * then extras (send_setup and mst_slot_set, engine.c; the pair's clear, engine.c; synth.c ins_tell), and set alone
 * (synth.c's Insert 1 and slot a's clear in engine.c), which gives a phaser the style its slot holds. The caller's
 * mode is never a phaser's */
void efx_slot_set(efx_slot_t *s, int ef, int mode, const uint8_t knob[4])
{
    int i;
    s->told = 0;
    ef = ef < 0 || ef >= NEF ? EF_OFF : ef;
    mode = efx_mode_run(mode);
    if (ef != s->ef || (ef == EF_REVERB && mode != s->mode)) {
        s->ef = (int8_t)ef;
        s->mode = (int8_t)mode;
        slot_defaults(s);
    }
    if (ef == EF_PHASER)
        s->mode = (int8_t)phaser_mode(s);         /* (after the defaults when the effect changed: style 0) */
    for (i = 0; i < 4; i++)
        s->knob[i] = knob[i] > 127 ? 127 : knob[i];
}
void efx_slot_extras(efx_slot_t *s, const uint8_t xt[4])
{
    int i;
    s->told = 0;
    for (i = 0; i < 4; i++)
        s->xt[i] = xt[i] > 127 ? 127 : xt[i];
    if (s->ef == EF_PHASER)
        s->mode = (int8_t)phaser_mode(s);         /* (its STYLE, as stored) */
}
void efx_slot_filter(efx_slot_t *s, int hp, int lp)
{
    hp = hp < 0 ? 0 : hp > 127 ? 127 : hp;
    lp = lp < 0 ? 0 : lp > 127 ? 127 : lp;
    if (s->filt && hp == s->hp && lp == s->lp)
        return;                               /* (fk is these two bytes' alone; a kernel started since took them then) */
    s->hp = (uint8_t)hp;
    s->lp = (uint8_t)lp;
    s->filt = 1;
    fx_filt_coefs(s->hp, s->lp, s->fk);       /* (the character's stage runs on the pair, the kernels' on the pair's
                                               * middle through their own copy, below) */
    if (s->kern)                              /* (a run's head that holds the five's kernels: their filter is the
                                               * run's. Laid out by a kernel's start, which applies the filter then --
                                               * never a new run's head, nor a row's, whose run is its own lines:
                                               * fx_filter's writes would land in them, spec §3. kern is 0 with no
                                               * memory, so the pair (mem 0, rmem set) between a give-back and the next
                                               * block's render writes nothing) */
        fx_filter(kern(s), s->hp, s->lp);
}
/* the character's or a row's states at rest: the union zeroed (a zeroed chbus_t is a fresh stage, as the voice path's
 * is -- synth.h char_prep -- and a zeroed efx_ins_st_t a row from rest). Bytes: no memset, the device's toolchain has no
 * <string.h> */
static void slot_u_zero(efx_slot_t *s)
{
    uint8_t *b = (uint8_t *)(void *)&s->u;
    unsigned i;
    for (i = 0; i < (unsigned)sizeof s->u; i++)
        b[i] = 0;
}
void efx_slot_clear(efx_slot_t *s)
{
    int i;
    if (s->rmem && s->kern)                   /* (a run whose head the slot has not laid out is not cleared: its
                                               * states are not its own yet, and a run it has not initialised is
                                               * not its to zero -- efx.h efx_slot_clear) */
        fx_clear(kern(s));                    /* (only the line lengths the run was granted: fx.c's fx_clear) */
    if (slot_row(s->run_ef, s->run_mm) && s->rmem && s->rmem == s->mem && s->nb > 0 && s->gen == efx_gen) {
        int16_t *m = s->mem;                  /* a row's run is its lines (juno's, rumble's): zeroed, so the healed
                                               * row starts from silence (a loop: no <string.h> on the device) */
        int k;
        for (k = 0; k < s->nb * EFX_INS_N; k++)
            m[k] = 0;
    }
    if (s->run_ef == EF_TAPE && s->mem && s->rmem == s->mem && s->nb > 0 && s->gen == efx_gen &&
        s->place != EFXP_TRACK) {
        uint8_t *w = (uint8_t *)(void *)s->mem;   /* (tape's wow block is a state too: its line, phasors and place at rest,
                                                   * so a heal does not replay what the tape held) */
        unsigned q;
        for (q = 0; q < (unsigned)sizeof(efx_wow_t); q++)
            w[q] = 0;
    }
    {                                         /* (the character's states, or a row's, are the slot's, not a run's; a
                                               * row's third glide is one of its numbers, kept) */
        const float g3 = s->u.in.g3;
        slot_u_zero(s);
        if (s->urow)
            s->u.in.g3 = g3;
    }
    for (i = 0; i < 4; i++)
        s->fs[i] = 0.0f;                      /* (the pair filter's states too) */
    s->grow = 0;
    s->fade = s->fade_b = 0;                  /* (the dry's ramp back to whole is no longer this slot's: grow 0) */
}
void efx_slot_want(efx_slot_t *s, int ef, int mode)
{
    s->told = 0;
    ef = ef < 0 || ef >= NEF ? EF_OFF : ef;
    mode = efx_mode_run(mode);
    if (ef != s->ef || (ef == EF_REVERB && mode != s->mode)) {
        s->ef = (int8_t)ef;
        s->mode = (int8_t)mode;
        slot_defaults(s);
    }
    if (ef == EF_PHASER)
        s->mode = (int8_t)phaser_mode(s);         /* (efx_slot_set's rule: it has no caller, and cannot disagree) */
}
__attribute__((noinline)) int efx_slot_need(const efx_slot_t *s, int place)   /* (one copy: its callers are control rate or once a block) */
{
    if (s->ef == EF_DELAY)                        /* (fx.c's own arithmetic: the fine is part of the ask, and the extras'
                                                   * rooms while they are on -- smear's too while the run it holds is laid
                                                   * out for it, so a line never grows past what the layout gives; a
                                                   * run a load's reset took back has no room to keep) */
        return need_blocks(dl_bytes(s->knob[0], s->xt[0], s->xt[2], s->xt[3] || (s->dsm && s->nb > 0 && s->gen == efx_gen),
                                    place));
    return efx_need(s->ef, s->mode, place);
}
int efx_slot_voice(const efx_slot_t *s)
{
    return !s->pair && s->ef >= 0 && s->ef < NEF ? EFX[s->ef].voice : 0;
}
int efx_slot_is_pair(const efx_slot_t *s)
{
    return s->pair;
}
void efx_slot_pair(efx_slot_t *s, int on)
{
    s->told = 0;
    s->pair = (uint8_t)(on != 0);
}
#ifdef PLAT_HOST
HOST_INSTR uint32_t efx_host_hears;
#endif
int efx_hears(int ef)
{
    if (ef < 0 || ef >= NEF)
        return 0;
#ifdef PLAT_HOST
    if (efx_host_hears >> ef & 1u)
        return 1;
#endif
    return EFX[ef].hears;
}
int efx_slot_off(const efx_slot_t *s)
{
    return s->ef == EF_OFF && s->run_ef == EF_OFF && !s->fade;
}
int efx_slot_rings(const efx_slot_t *s)
{
    if (s->shed && !s->fade && s->mix <= 0.0f)    /* (its kernel no longer runs, so its quiet counts are frozen: asked
                                                   * first, for every effect) */
        return 0;
    if (s->fade)
        return 1;
    if (EFX[s->run_ef].tail)                      /* (a row whose kernel counts its own quiet: rumble's, spec §4) */
        return efx_ins_rings(s->run_ef, &s->u.in);
    /* (a phaser and a chorus are awake always -- fx_awake -- and ring only through a fade; so does every effect without
     * a line) */
    return (s->run_ef == EF_DELAY || s->run_ef == EF_REVERB) && s->rmem && fx_awake(kern(s));
}
/* the slot starts its wanted effect at its next run: it has a run of its own and the run is clear. The runner's start
 * (efx_slot_run_lag) and the lag the engine gives a send (efx_slot_lags) ask this one question, so an effect that is
 * about to start is classified before the lag path decides -- it is given the previous block by the lag job and never
 * runs live in the same block (which would put the block in its line twice) */
static int slot_starts(const efx_slot_t *s)
{
    const int need = efx_slot_need(s, s->place);
    return s->ef != EF_OFF && (need <= s->nb || (s->grow == 3 && s->ef == EF_DELAY)) && !(need > 0 && efx_meets(&efx_fresh, s->at, s->nb));
}
int efx_slot_lags(const efx_slot_t *s)            /* (the effect this block works, from the slot's own record of it:
                                                   * the one running, or the one about to start. A slot waiting for
                                                   * its run works nothing, and its head is not a kernel's states to read
                                                   * as a chorus) */
{
    if (s->run_ef != EF_OFF)
        return ef_lags(s->run_ef);
    return slot_starts(s) && ef_lags(s->ef);
}
#ifdef PLAT_HOST
int efx_host_delay_x(const efx_slot_t *s)
{
    return s->kern && s->run_ef == EF_DELAY ? fx_host_delay_x(kern(s)) : 0;
}
int efx_host_dsm(const efx_slot_t *s) { return s->dsm; }
int32_t efx_host_delay_target(const efx_slot_t *s)   /* (efx_test's: a growing line keeps the old target) */
{
    return s->kern ? fx_host_delay_target(kern(s)) : 0;   /* (a head laid out by a kernel's start, as fx_filter's: a
                                                           * delay whose grow has faded keeps its states there) */
}
float efx_host_g3(const efx_slot_t *s)        /* (efx_test's: a row's third glide) */
{
    return s->u.in.g3;
}
int efx_host_knob(const efx_slot_t *s, int k)
{
    return k >= 0 && k < 3 ? s->knob[k] : 0;
}
float efx_host_ph(const efx_slot_t *s)        /* (engine_slot_test's: rumble's beats since its duck restarted) */
{
    return s->u.in.ph;
}
float efx_host_mix(const efx_slot_t *s)       /* (efx_test's: the mix as it glides) */
{
    return s->mix;
}
int efx_host_mode(const efx_slot_t *s, int run)   /* (efx_test's: a phaser's style, wanted or running) */
{
    return run ? s->run_mm : s->mode;
}
uint32_t efx_host_quiet(const efx_slot_t *s)  /* (efx_test's: jet's sweep phase) */
{
    return s->u.in.quiet;
}
#endif
int efx_slot_awake(const efx_slot_t *s)
{
    if (s->run_ef == EF_OFF)
        return 0;                                 /* (a slot waiting for its run works nothing this block) */
    if (efx_pick(s->run_ef, s->run_mm) >= 0)
        return fx_awake(kern(s));                 /* (the five's states are their run's head) */
    if (slot_row(s->run_ef, s->run_mm))
        return efx_ins_awake(s->run_ef, &s->u.in);   /* (a row's own answer, from its state in the union) */
    return 0;                                     /* a character: 0. LOAD_SYNCFX (host.c's load model, the one reader
                                                   * besides the tests) is the lofi's and the phaser's measured figure,
                                                   * so the model does not count a character as one; and the seven have
                                                   * no run, so there are no kernel's states to read (kern(s)) */
}
int efx_slot_ef(const efx_slot_t *s)
{
    return s->ef;
}
int efx_slot_run_ef(const efx_slot_t *s)
{
    return s->run_ef;
}
void efx_slot_shed(efx_slot_t *s, int on)
{
    if (s->place != EFXP_TRACK)                   /* (a send's return is its own wet path, never dry, and the master's
                                                   * effect is the whole mix: dropping it moves every track at once, not
                                                   * a track's insert -- neither is the ladder's to hold) */
        return;
    s->shed = (uint8_t)(on != 0);
    /* (nothing else changes here: a fade in progress -- an effect changing, a delay's line growing -- finishes at its
     * own gain and from its own mix, and the runner arms the shed's fade at the next block it renders. `grow` is left
     * alone on purpose: a growing line's fade ends in its own held-dry wait, which is the state a shed wants anyway,
     * and clearing it mid-fade would step the dry's gain and the fade's origin at once) */
}
int efx_slot_shedding(const efx_slot_t *s)        /* (a `voice` entry is no bus stage, so shedding it sheds nothing;
                                                   * a refused slot passes dry already: nothing to hold) */
{
    return s->shed && s->ef != EF_OFF && !efx_slot_voice(s) && efx_slot_held(s);
}
void efx_slot_forget(efx_slot_t *s)
{
    s->ran = 0;                                   /* (a block begins: what the last one did is the ladder's question) */
}
int efx_slot_dry(const efx_slot_t *s)
{
    /* (what actually ran, not what was asked for: a place that rendered nothing this block owes nothing -- a slot whose
     * track fell silent, one the pool refused, one that never had a stage -- and one still ramping did render) */
    return s->shed && !s->ran;
}
/* the pool has room for what the slot's page asks for: its free blocks in all and the slot's own, efx_slot_fits' rule. The
 * render asks it too, on either core: the masks change in efx_place, at the block's start, and after it only by a run
 * given back (efx_slot_free), so an answer from before one is a block late at most */
static __attribute__((noinline)) int slot_room(const efx_slot_t *s)
{
    return efx_slot_need(s, s->place) <= efx_free_blocks() + s->nb;
}
int efx_slot_held(const efx_slot_t *s)            /* (what waits for a fade or a claim with the room there is not refused; a
                                                   * delay with a run plays on it whatever its page asks for) */
{
    return slot_room(s) || (s->ef == EF_DELAY && s->got_ef == EF_DELAY);
}
int efx_slot_time(const efx_slot_t *s, int v)
{
    if (s->got_ef != EF_DELAY || s->knob[0] != v || slot_room(s))
        return -1;
    if (s->bpm != efx_bpm)
        return 128 + (int)((fx_delay_line(s->to[0], s->to[1], s->bpm) * 20 + 220) / 441);   /* (slots at 22.05 kHz) */
    return fx_delay_div(s->to[0]) | fx_delay_halves(s->to[0], s->to[1], s->bpm) << 4;
}
/* the ask an effect makes at the catalog's defaults (a page's PRESETS and its list lay those down, so the question a
 * row asks is the run a pick would ask for): a delay's time and fine are its defaults' -- the only id whose ask is a
 * knob's */
static int ask_defaults(int ef, int mode, int place)
{
    if (ef == EF_DELAY) {
        return need_blocks(dl_bytes(EFX[EF_DELAY].def[0], EFX[EF_DELAY].xdef[0], EFX[EF_DELAY].xdef[2],
                                    EFX[EF_DELAY].xdef[3], place));
    }
    return efx_need(ef, mode, place);
}
/* the pool's blocks no place holds: what an ask is held against, and the host's expect poolfree */
__attribute__((noinline)) int efx_free_blocks(void)
{
    int w, n = efx_nb;
    for (w = 0; w < EFX_MW; w++)
        n -= __builtin_popcount(efx_send_used.w[w] | efx_trk_used.w[w]);
    return n;
}
int efx_slot_fits(const efx_slot_t *s, int ef, int mode, int place)
{
    /* (the free blocks in all: efx_place packs the pool where they are not in a row. The run it holds is this ask's to take
     * again, as the claim gives its own back before it fits) */
    return ask_defaults(ef, mode, place) <= efx_free_blocks() + (s && s->nb > 0 && s->gen == efx_gen ? s->nb : 0);
}
#ifdef PLAT_HOST
const int16_t *efx_host_run(const efx_slot_t *s)
{
    if (s->nb <= 0 || s->gen != efx_gen)          /* (a reset gave every run back: its blocks may be another's now) */
        return 0;
    return slot_starts(s) ? s->mem : 0;           /* (its effect's run, once the pool's clear has reached it) */
}
#if AUDIT_ON
int efx_host_slot_range(const efx_slot_t *sl, audit_range_t *out)
{
    const int own = sl->mem && sl->nb > 0 && sl->gen == efx_gen;   /* (a run of a generation gone is not its own: the
                                                   * reset gave it back, and its blocks may be another's now) */
    const size_t len = own ? (size_t)sl->nb * EFX_INS_N * sizeof *sl->mem : 0;
    out[0] = (audit_range_t){sl->mem, len, 0, 1};
    out[1] = (audit_range_t){sl->rmem, sl->rmem == sl->mem ? len : 0, 0, 1};   /* (the runner's, only as the run it
                                                   * holds: its own extent is not kept, and slot_run takes mem into it
                                                   * before it writes) */
    return 2;
}
#endif
#endif
/* the ask a place is (EFXP_*): EP_MSTR is the master's, the two sends are a send's, every other place a track's */
static inline __attribute__((always_inline)) int place_ask(int place)
{
    return place == EP_MSTR ? EFXP_MASTER : ep_is_send(place) ? EFXP_SEND : EFXP_TRACK;
}
int efx_place_ask(int place) { return place_ask(place); }
/* the claim has nothing to do for this slot, so its ask is not worked out: an effect running on a run of this generation
 * (or on none) keeps it till it has faded, and an off slot at rest has nothing to ask for nor to give back */
static inline int slot_settled(const efx_slot_t *s, int place)
{
    if (s->run_ef != EF_OFF)
        return s->nb <= 0 || s->gen == efx_gen;
    return s->ef == EF_OFF && s->nb <= 0 && s->place == place && !(s->fade | s->ran | s->shed_f | s->kern);
}
static void slot_claim(efx_slot_t *s, int place, efx_slot_t *const *by, int n);
void efx_place(efx_slot_t *const *by_place, int n)
{
    int p;
    efx_pack = 0;
    for (p = 0; p < n; p++)
        if (by_place[p]) {                        /* (a place with no slot) */
            const int ask = place_ask(p);     /* (the place's own ask, never a caller's) */
            if (!slot_settled(by_place[p], ask))
                slot_claim(by_place[p], ask, by_place, n);
        }
}
static efx_mask_t *slot_used(efx_slot_t *s)       /* the mask its run is marked in */
{
    return s->place != EFXP_TRACK ? &efx_send_used : &efx_trk_used;   /* (the sends' and the master's: efx.h) */
}
static void slot_unmark(efx_slot_t *s)
{
    efx_mask_t *m = slot_used(s);
    int w;
    if (s->nb <= 0 || s->gen != efx_gen)
        return;                                   /* (not its mark: a reset gave every run back, so the blocks it held
                                                   * may be another's now) */
    for (w = 0; w < EFX_MW; w++)
        m->w[w] &= ~efx_word(w, s->at, s->nb);
}
/* the memory class a mode's run is of: the mode itself for every effect but the phaser, whose allpass (0) and jet and
 * deep (any SYNC) are two -- jet <-> deep keep their run and its line (upstream keeps "the line as it is"), while the
 * allpass <-> jet re-ask and are cleared (the allpass's head holds fx.c's states, which are no line). A mode change
 * still fades a block and starts the new mode from rest (slot_pre's run_mm != mode) */
static int mem_class(int ef, int mode)
{
    return ef == EF_PHASER ? mode > 0 : mode;
}
/* the run back: the effect that used it is done (a grown line keeps its grow: it is waiting for a wider run) */
static void slot_give(efx_slot_t *s)
{
    slot_unmark(s);
    s->mem = s->rmem = 0;
    s->at = 0;
    s->nb = 0;
    s->got_ef = s->got_mm = -1;
    s->run_ef = EF_OFF;                           /* (nothing runs on memory that is not its own) */
    if (s->grow != 2)                             /* (the dry's ramp back to whole is not the run's: its frames outlive
                                                   * the give -- slot_claim gives a refused slot's run back each block) */
        s->fade = 0;
    s->shed_f = 0;
    s->ran = 0;
    s->kern = 0;
}
/* the run back because the pool started over: efx_pool_reset gave every mark away, so the run is neither the slot's to
 * play from nor to unmark (slot_give's generation check), and a fade cannot finish on it */
static void slot_revoke(efx_slot_t *s)
{
    s->grow = 0;                                  /* (before the give: it keeps the ramp's frames) */
    slot_give(s);
}
void efx_slot_free(efx_slot_t *s)
{
    s->grow = 0;
    slot_give(s);
}
/* a run slid down to block `to`, over free blocks and its own: its bytes, its marks and every pointer into it (the slot's
 * and, where its head holds them, its kernel's), so what plays from it plays on. A block still stale is not copied: it is
 * stale where it goes */
static void run_move(efx_slot_t *s, int to)
{
    int16_t *const d = efx_pool + to * EFX_INS_N;
    int b;
    slot_unmark(s);
    for (b = 0; b < s->nb; b++) {                 /* (upwards: a block is read before the run's next ones land on it) */
        const uint32_t bit = 1u << ((to + b) & 31);
        if (fresh_at(s->at + b)) {
            efx_fresh.w[(to + b) >> 5] |= bit;
        } else {
            efx_fresh.w[(to + b) >> 5] &= ~bit;
            __builtin_memcpy(d + b * EFX_INS_N, s->mem + b * EFX_INS_N, EFX_BLOCK);
        }
    }
    s->at = (uint8_t)to;
    s->mem = d;
    if (s->rmem)                                  /* (0: the runner has not taken it yet, and still has to) */
        s->rmem = s->mem;
    efx_mark(slot_used(s), to, s->nb);
    if (s->kern)
        slot_lines(s, s->run_ef);                 /* (the effect running: one fading out goes on with its smear) */
}
/* the pool packed from the bottom until `need` blocks are free in a row -> the first of them. by, n: the places' slots.
 * Called in efx_place alone, where neither core renders. What it costs is the bytes it moves: at most every held block
 * once, and efx_place packs once a block */
static int pool_pack(efx_slot_t *const *by, int n, int need)
{
    int at = 0;
    efx_marks++;                                  /* (a clear step in flight writes nothing: efx_clear_step) */
    efx_clr_b = efx_clr_off = 0;                  /* (the cursor's block may be another's now: none is part cleared) */
    for (;;) {
        efx_slot_t *s = 0;                        /* (the lowest run from at up) */
        int p;
        for (p = 0; p < n; p++) {
            efx_slot_t *q = by[p];
            if (q && q->nb > 0 && q->gen == efx_gen && q->at >= at && (!s || q->at < s->at))
                s = q;
        }
        if ((s ? s->at : efx_nb) - at >= need)
            return at;
        if (!s)
            return -1;
        if (s->at > at)
            run_move(s, at);
        at = s->at + s->nb;
    }
}
/* a slot's claim: the run its effect asks for, or the one it holds. by, n: the places whose runs may be moved for it (0:
 * none, efx_slot_alloc's) */
static void slot_claim(efx_slot_t *s, int place, efx_slot_t *const *by, int n)
{
    int need, at, w, grows, pack;
    if (s->run_ef != EF_OFF && (s->nb <= 0 || s->gen == efx_gen))
        return;                                   /* (a running effect keeps its run till it has faded: efx_slot_run) */
    need = efx_slot_need(s, place);
    if (s->run_ef != EF_OFF)
        slot_revoke(s);                           /* (the pool started over: the run is not the slot's any more -- the
                                                   * reset gave every mark away -- so it lets go here, in the claim
                                                   * order, rather than hold its place's ask back a block and let a
                                                   * place behind it take the run it was first for: efx_place) */
    s->place = (int8_t)place;                     /* (the place it is, kept when refused too: a send with nothing
                                                   * running is silence, not its dry) */
    if (s->shed)                                  /* (a shed place asks the pool for nothing: it keeps the run it holds
                                                   * -- a wider one, or the first, waits for its return, and the
                                                   * clear that comes with a wider one waits with it, so no block
                                                   * goes stale under a place that is not running) */
        return;
    grows = s->grow == 1 && s->ef == EF_DELAY && s->got_ef == EF_DELAY && s->gen == efx_gen;
    if (grows && !slot_room(s))                   /* the blocks its fade was for are another's: it starts again on the run it
                                                   * has, at the time that held (delay_keep) */
        s->grow = 3;
    if (s->nb > 0 && s->gen == efx_gen && need > 0 && ((need <= s->nb && !smear_short(s)) || s->grow == 3) &&
        s->got_ef == s->ef && mem_class(s->ef, s->got_mm) == mem_class(s->ef, s->mode) &&
        efx_meets(slot_used(s), s->at, s->nb)) {
        if (s->ef == EF_DELAY && !s->wiped) {     /* (it has played there: cleared, or it would start on its old echoes) */
            s->wiped = 1;
            s->kern = 0;
            mark_fresh(s->at, s->nb);
        }
        return;                                   /* kept: the same effect's run still does (a shed slot: no re-clear);
                                                   * not across a reset, which gave every mark away. The place is not
                                                   * asked: a slot is its place's own (efx_place binds one a place) */
    }
    if (s->grow == 3)                             /* (it was to start again, and another effect is wanted: a grow's
                                                   * course) */
        s->grow = 1;
    slot_unmark(s);                               /* (its own blocks are this ask's to take) */
    {
        efx_mask_t m = efx_send_used;
        for (w = 0; w < EFX_MW; w++)
            m.w[w] |= efx_trk_used.w[w];
        at = efx_pack == 2 ? -1 : efx_fit(&m, need);
    }
    pack = at < 0 && by && need <= efx_free_blocks();   /* (room enough, not in a row) */
    if (pack && efx_pack) {
        efx_pack = 2;                             /* (one packing a block: it waits for the next, and so do the asks after
                                                   * it, or one would take what it was first for) */
        pack = 0;
        if (grows) {                              /* (with its run, to start again on if its room goes meanwhile) */
            efx_mark(slot_used(s), s->at, s->nb);
            return;
        }
    }
    slot_give(s);
    if (need <= 0)
        return;                                   /* (no line: the slot runs with no memory at all) */
    if (pack) {
        efx_pack = 1;
        at = pool_pack(by, n, need);
    }
    if (at < 0)
        return;                                   /* refused: the slot passes its signal dry */
    s->at = (uint8_t)at;
    s->nb = (uint8_t)need;
    s->mem = efx_pool + at * EFX_INS_N;
    s->place = (int8_t)place;
    s->gen = efx_gen;
    s->got_ef = s->ef;
    s->got_mm = s->mode;
    s->wiped = 1;                                 /* (the pool clears it before slot_starts lets it play) */
    s->dsm = (uint8_t)(s->ef == EF_DELAY && s->xt[3] > 0);   /* (the layout's smear room: while SMEAR is on at the
                                                   * grant) */
    mark_fresh(at, need);                         /* (new memory: the pool clears it, a slice at a time) */
    efx_mark(slot_used(s), at, need);
}
void efx_slot_alloc(efx_slot_t *s, int place)
{
    efx_pack = 0;
    slot_claim(s, place, 0, 0);
}
/* the wobble the delay's kernel is given: its page's, or none while its line has no room for it (delay_keep) */
static inline int delay_wob(const efx_slot_t *s) { return s->grow == 3 && s->nowob ? 0 : s->xt[2]; }
/* a delay the pool has no room to grow: what it plays on the line it has. The page's time, fine and tempo where the line
 * holds them, else the last it held (`to`, `bpm`), at the tempo of now if it holds that; WOBBLE while there is room for
 * it past that time; SMEAR where the run was laid out with its room (fx.c smok). Once a stretch while it waits */
static __attribute__((noinline)) void delay_keep(efx_slot_t *s)
{
    int32_t dl = slot_dl(s);
    s->grow = 3;
    s->nowob = fx_delay_line(s->to[0], s->to[1], s->bpm) + FX_WOB_N > dl;
    if (delay_wob(s))
        dl -= FX_WOB_N;
    if (fx_delay_line(s->knob[0], s->xt[0], efx_bpm) <= dl)
        s->to[0] = s->knob[0], s->to[1] = s->xt[0];
    if (fx_delay_line(s->to[0], s->to[1], efx_bpm) <= dl)
        s->bpm = efx_bpm;
}
/* the effect's start: its numbers from the knobs, its mix from nothing (a new effect starts from silence; a delay whose
 * line grew starts at its mix: its dry was held at that mix's share, so the wet's return swells nothing). The kernels'
 * states are the run's head, which the pool gave clear, so a start lays them out from rest */
static void slot_start(efx_slot_t *s)
{
    const int pick = efx_pick(s->ef, s->mode);
    int i;
    s->run_ef = s->ef;
    s->run_mm = s->mode;
    for (i = 0; i < 4; i++)
        s->fs[i] = 0.0f;                           /* (the pair's filter at rest: the effect starts from silence, as the
                                                    * kernel's states do below, and the old one has faded) */
    s->mix = s->grow & 1 ? (float)s->knob[3] : 0.0f;
    if (s->grow == 3) {                            /* (on the run it had: the time that holds) */
        delay_keep(s);
    } else {
        s->grow = 0;
        s->to[0] = s->knob[0];
        s->to[1] = s->ef == EF_DELAY ? s->xt[0] : s->knob[1];
        s->bpm = efx_bpm;
    }
#ifdef PLAT_HOST
    if (efx_host_settled)
        s->mix = (float)s->knob[3];                /* (efx_ins_match's seam: from its knob, both sides at rest) */
#endif
    s->g[0] = (float)s->to[0];
    s->g[1] = (float)s->to[1];
    s->gv[0] = s->to[0];
    s->gv[1] = s->to[1];
    if (slot_row(s->ef, s->mode)) {                         /* a row: its states from rest, in the union; its third knob's glide
                                                    * at the knob, as the first two (upstream snaps all three) -- only
                                                    * where it has one: rumble's quiet count is never a glide */
        slot_u_zero(s);
        s->urow = 1;
        if (EFX[s->ef].word[2] != W_NONE)
            s->u.in.g3 = (float)s->knob[2];
        s->kern = 0;                               /* (its run's head is its own: never fx.c's states) */
    } else if (pick < 0) {                         /* the character's: a stage after a row starts zeroed; after a
                                                    * character, ch as it was (char_bus resets on a type change) */
        if (s->urow)
            slot_u_zero(s);
        s->urow = 0;
        s->kern = 0;
    }
    if (pick >= 0) {
        uint8_t k[4];
        fx_init(kern(s), 0, 0, 0);                 /* (the states only: no lines of their own) */
        if (s->filt)
            fx_filter(kern(s), s->hp, s->lp);     /* (the place's own; a slot without one is flat) */
        slot_knobs(s, k);
        k[0] = s->to[0], k[1] = s->to[1];          /* (every pick's first two: slot_knobs' own but for a delay that waits) */
        slot_lines(s, s->ef);
        fx_set_keep(kern(s), pick, k);             /* (the pool gave this memory clear: nothing to zero here) */
        if (s->wiped && s->ef == EF_REVERB && rv_lush(s->mode))
            fx_fresh(kern(s));                     /* (and a lush-family reverb plays at once: its line is the pool's
                                                    * clear run, so its own emptying would only swallow the note that
                                                    * woke it -- LOOM e1bbf4ea; a run it kept is emptied as before) */
        if (s->ef == EF_DELAY) {
            fx_width(kern(s), s->xt[1]);
            fx_extras(kern(s), delay_wob(s), s->xt[3]);
        }
        fx_tempo(kern(s), s->bpm);
        s->kern = 1;                               /* (its states are laid out now: efx_slot_clear may zero them) */
    }
    s->wiped = 0;
}
/* the mix's share of the wet, 0 .. 1, in fx.c's arithmetic (k127) */
static float mix01(float m)
{
    return m <= 0.0f ? 0.0f : m >= 127.0f ? 1.0f : m * (1.0f / 127.0f);
}
/* the mixed sample: the dry and the wet crossing by w (the wet whole at 1: exactly, not dry + (wet - dry)); a grown
 * line's fade holds the dry at dg, the share its mix leaves it, and takes the wet whole by w */
static inline float slot_mix(float dry, float wet, float w, float dg)
{
    if (dg < 1.0f)
        return dg * dry + w * wet;
    return w >= 1.0f ? wet : dry + w * (wet - dry);
}
/* a fade's mix, x frames into it: from m0 at 0 to 0 at ramp, a smoothstep (a straight line's corners are steps in the
 * derivative, which is a click at the high end: 8 dB over the delay's own on a delay's re-grant) */
static float fade_mix(float m0, int ramp, int x)
{
    float u;
    if (ramp <= 0 || x >= ramp)
        return 0.0f;
    u = (float)x / (float)ramp;
    return m0 * (1.0f - u * u * (3.0f - 2.0f * u));
}
/* the delay's time and fine as they turn (efx.h's ~10 ms): the two numbers the kernel cannot take as a step. The bytes
 * they reach go to the kernel with the other knobs, a piece at a time (slot_render) */
static void delay_turn(efx_slot_t *s, int m)
{
    if (s->fade)
        return;                               /* (the old one fades at its own numbers: slot_render) */
    s->g[0] += ((float)s->to[0] - s->g[0]) * (float)m / ((float)m + EFX_GLIDE_N);
    s->g[1] += ((float)s->to[1] - s->g[1]) * (float)m / ((float)m + EFX_GLIDE_N);
    if ((uint8_t)(s->g[0] + 0.5f) == s->gv[0] && (uint8_t)(s->g[1] + 0.5f) == s->gv[1])
        return;                               /* (no whole byte yet: the kernel has it) */
    if (fx_delay_line((uint8_t)(s->g[0] + 0.5f), (uint8_t)(s->g[1] + 0.5f), s->bpm) + (delay_wob(s) ? FX_WOB_N : 0) >
        slot_dl(s))
        return;                               /* (a time on the way that the line does not hold: a halved one is shorter than
                                               * those before it) */
    s->gv[0] = (uint8_t)(s->g[0] + 0.5f);
    s->gv[1] = (uint8_t)(s->g[1] + 0.5f);
}
/* delay_turn would change nothing: both glides are at their bytes, and the kernel has them */
static inline int delay_still(const efx_slot_t *s)
{
    return s->gv[0] == s->to[0] && s->gv[1] == s->to[1] && s->g[0] == (float)s->to[0] && s->g[1] == (float)s->to[1];
}
/* the place's own HP/LP on a piece of the pair, in place: the kernels' one-poles, for the effects that run on the pair
 * (the character's seven, the rows) -- the five filter the pair's middle inside fx.c */
static inline void slot_filt(efx_slot_t *s, float *l, float *r, int m)
{
    const int hp_on = s->hp > 0, lp_on = s->lp < 127;
    int i;
    for (i = 0; i < m; i++) {
        l[i] = fx_filt_step(s->fk[0], s->fk[1], &s->fs[0], &s->fs[1], l[i], hp_on, lp_on);
        r[i] = fx_filt_step(s->fk[0], s->fk[1], &s->fs[2], &s->fs[3], r[i], hp_on, lp_on);
    }
    for (i = 0; i < 4; i++)                       /* (the kernels' end-of-piece flush, both sides: fx.c fx_source's
                                                   * fm_flush after its own piece -- a state left at a denormal costs a
                                                   * slow path on the device) */
        s->fs[i] = fm_flush(s->fs[i]);
}
/* a row's knob as it glides over a piece of m frames: upstream's glide_to (6bcf91c efx.c:2285-2289), m / (m +
 * EFX_GLIDE_N) of the way, and at the byte once within 0.02 -- so a row at rest is given the knob's exact value */
static inline float glide_to(float v, float t, int m)
{
    const float f = (float)m / ((float)m + EFX_GLIDE_N);
    v += (t - v) * f;
    return fm_fabsf(t - v) < 0.02f ? t : v;
}
/* the third path: a residual row (efx_ins.c) on the pair, slot_render's numbers handed down (the dry's share dg, the
 * mix m0, a fade's ramp and its frames so far, the mix's glide gk, the mix at rest and its share). A send's own HP/LP
 * comes first, as for the character's seven. At rest -- the mix settled, the knobs' glides at their bytes (the third
 * only where the row has a third knob) and no fade: upstream's call rule, 6bcf91c efx.c:2422 -- a wet-only row at mix
 * 127, or a row that mixes itself, is called once for the stretch; otherwise in EFX_PIECE pieces, the wet-only rows run
 * wet and mixed by slot_mix, the self-mixing ones given the mix as it glides (spec §1.3: rat's make-up follows a call's
 * length, so the rule is its sound). An EK_LIST knob takes its byte at once. On a send a row runs wet (dg 0), the
 * self-mixing ones too, scaled by the mix's share: the send's return. Returns the mix as it glided */
static float row_render(efx_slot_t *s, const float *mono, const float *in, float *l, float *r, int n, float dg,
                        float m0, int ramp, int at0, float gk, int hold, float wh)
{
    const int ef = s->run_ef, third = EFX[ef].word[2] != W_NONE, send = s->place == EFXP_SEND;
    const int self = !send && efx_ins_mixes(ef);
    const float sinc = efx_song_inc, s0 = efx_song;   /* (the stretch's place at its first frame, and its step) */
    float kn[3];
    int rest, j, i, k;
    if (mono)
        for (i = 0; i < n; i++)
            l[i] = r[i] = mono[i];
    if (!s->fade) {                               /* (a fade: the old one at its own numbers, as it goes) */
        for (k = 0; k < 2; k++)
            if (EFX[ef].kind[k] == EK_LIST)
                s->g[k] = (float)s->knob[k];
        if (third && EFX[ef].kind[2] == EK_LIST)
            s->u.in.g3 = (float)s->knob[2];
    }
    rest = hold && s->g[0] == (float)s->knob[0] && s->g[1] == (float)s->knob[1] &&
           (!third || s->u.in.g3 == (float)s->knob[2]);
    if (rest && (self || send || wh >= 1.0f)) {   /* once for the stretch */
        if (s->filt)
            for (j = 0; j < n; j += EFX_PIECE)
                slot_filt(s, l + j, r + j, n - j < EFX_PIECE ? n - j : EFX_PIECE);
        kn[0] = s->g[0], kn[1] = s->g[1], kn[2] = third ? s->u.in.g3 : (float)s->knob[2];
        efx_ins_run(ef, s->run_mm, &s->u.in, s->mem, s->nb, kn, s->xt, self ? s->knob[3] : 127, efx_bpm,
                    efx_song_wrap(s0), sinc, in, l, r, n);
        if (send && wh < 1.0f)
            for (i = 0; i < n; i++)
                l[i] *= wh, r[i] *= wh;
        return m0;
    }
    for (j = 0; j < n; j += EFX_PIECE) {
        const int m = n - j < EFX_PIECE ? n - j : EFX_PIECE;
        float wl[EFX_PIECE], wr[EFX_PIECE];       /* (the dry, as it came: a send's is never passed) */
        for (i = 0; i < m; i++)
            wl[i] = l[j + i], wr[i] = r[j + i];
        if (s->filt)
            slot_filt(s, l + j, r + j, m);
        if (!s->fade) {
            for (k = 0; k < 2; k++)
                if (EFX[ef].kind[k] != EK_LIST)
                    s->g[k] = glide_to(s->g[k], (float)s->knob[k], m);
            if (third && EFX[ef].kind[2] != EK_LIST)
                s->u.in.g3 = glide_to(s->u.in.g3, (float)s->knob[2], m);
        }
        kn[0] = s->g[0], kn[1] = s->g[1], kn[2] = third ? s->u.in.g3 : (float)s->knob[2];
        if (self) {                               /* (it mixes itself: the mix at the piece's start, as it glides) */
            const float mk = s->fade ? fade_mix(m0, ramp, at0 + j) : m0;
            efx_ins_run(ef, s->run_mm, &s->u.in, s->mem, s->nb, kn, s->xt, (int)(mk + 0.5f), efx_bpm,
                        efx_song_wrap(s0 + (float)j * sinc), sinc, in ? in + j : 0, l + j, r + j, m);
            if (!s->fade)
                for (i = 0; i < m; i++)
                    m0 += ((float)s->knob[3] - m0) * gk;
            continue;
        }
        efx_ins_run(ef, s->run_mm, &s->u.in, s->mem, s->nb, kn, s->xt, 127, efx_bpm, efx_song_wrap(s0 + (float)j * sinc),
                    sinc, in ? in + j : 0, l + j, r + j, m);
        if (hold && dg == 0.0f)                   /* (a send's: the wet scaled, slot_render's five's own) */
            for (i = 0; i < m; i++)
                l[j + i] *= wh, r[j + i] *= wh;
        else if (hold) {
            for (i = 0; i < m; i++) {
                l[j + i] = slot_mix(wl[i], l[j + i], wh, dg);
                r[j + i] = slot_mix(wr[i], r[j + i], wh, dg);
            }
        } else {
            for (i = 0; i < m; i++) {
                const float kk = s->fade ? fade_mix(m0, ramp, at0 + (j + i)) : m0;
                if (!s->fade)
                    m0 += ((float)s->knob[3] - m0) * gk;
                l[j + i] = slot_mix(wl[i], l[j + i], mix01(kk), dg);
                r[j + i] = slot_mix(wr[i], r[j + i], mix01(kk), dg);
            }
        }
    }
    return m0;
}
/* the character path's two loops of a piece, each a function of its own in the RAM code (size_fns.py RAM_SETS: the master
 * tape's per-sample path, beside wow_run and synth.c's char_tape_whole): the dry's copy before the stage, and the mix of
 * the stage's wet with it at a rest mix. The same loops that were inline here, so the same samples */
static __attribute__((noinline)) void slot_dry(const float *l, const float *r, float *wl, float *wr, int m)
{
    int i;
    for (i = 0; i < m; i++)
        wl[i] = l[i], wr[i] = r[i];               /* (the dry, as it came) */
}
static __attribute__((noinline)) void slot_hold_mix(float *l, float *r, const float *wl, const float *wr, int m, float wh,
                                                    float dg)
{
    int i;
    for (i = 0; i < m; i++) {
        const float d0 = wl[i], d1 = wr[i], x0 = l[i], x1 = r[i];
        l[i] = slot_mix(d0, x0, wh, dg);
        r[i] = slot_mix(d1, x1, wh, dg);
    }
}
/* the pool's wet mixed into the pair at a rest mix (the master's chorus, a place's delay or reverb): slot_hold_mix's
 * crossing the other way round -- the pair the dry, the kernel's out the wet. The loop that was inline in slot_render,
 * a function of its own (it was measured in the RAM code beside the chorus's loop, size_fns.py: 0.25 points a KB, so the
 * flash), the same samples */
static __attribute__((noinline)) void slot_wet_mix(float *l, float *r, const float *wl, const float *wr, int m, float wh,
                                                   float dg)
{
    int i;
    for (i = 0; i < m; i++) {
        l[i] = slot_mix(l[i], wl[i], wh, dg);
        r[i] = slot_mix(r[i], wr[i], wh, dg);
    }
}
/* the running effect's head: one block's decisions and state from the slot, into the job. The character's seven and
 * the residual rows render whole here (begun and finished in one call); the pool's five are the pieces' work, from
 * cur 0. lag: the place's (a send's, a block late: efx.h efx_slot_run_lag) */
static void render_head(efx_send_job_t *jb, efx_slot_t *s, const float *mono, const float *in, float *l, float *r,
                        int n, int lag)
{
    const int pick = efx_pick(s->run_ef, s->run_mm);
#ifdef PLAT_HOST
    if (in)
        for (int i = 0; i < n; i++)
            if (in[i] != 0.0f) {
                efx_host_in_seen++;
                break;
            }
#endif
    s->ran = 1;                                   /* (efx_slot_dry: the block that owes nothing is the one this is
                                                   * not set in) */
#ifdef PLAT_HOST
    efx_host_renders++;                           /* (efx_test's: a shed slot's kernel stopped is this one still) */
#endif
    /* the dry's share: a send's is none (its return is its wet); a grown line's, the share its mix leaves it */
    const float dg = s->place == EFXP_SEND ? 0.0f : s->grow == 1 ? 1.0f - mix01((float)s->knob[3]) : 1.0f;
    /* a fade runs from its own start (a smoothstep to 0; a grown line's, from its mix); else the mix glides */
    float m0 = s->fade ? (s->grow == 1 ? (float)s->knob[3] : s->fmix) : s->mix;
    const int ramp = s->fade ? (int)s->fade_b - 1 : 0;
    const int at0 = s->fade ? (int)(s->fade_b - s->fade) : 0;   /* frames since the fade began */
    const float gk = qm_coef(1.0f / EFX_GLIDE_N);          /* the mix's glide, a sample at a time: an exponential, so
                                                            * no corner at a block's edge to click (a line per block
                                                            * has one at each) */
    float m1 = m0;
    int j;
    /* the mix at rest: the glide's next sample is this one, exactly -- `s->mix` was snapped to the knob at the end of
     * the last call, and `m0 += (knob - m0) * gk` then adds exactly +0.0 -- so the whole call mixes by one number and
     * `mix01` leaves the loops. Bit-identical, the zeros included: two different zeros compare equal, and the snap has
     * already made `s->mix` the knob's own */
    const int hold = !s->fade && m0 == (float)s->knob[3];
    const float wh = hold ? mix01(m0) : 0.0f;
    /* fully wet at rest, the dry whole (dg 1: not a send's, not a grown line's): slot_mix(dry, wet, 1, 1) is the wet itself,
     * exactly, so the dry's copy and the mix's loop have nothing to do and the wet stays where the stage left it */
    const int wet_only = hold && wh >= 1.0f && dg >= 1.0f && !EFX_SLOW;
    if (s->fade) {
        const float u = ramp > 0 ? (float)(at0 + n) / (float)ramp : 1.0f;
        m1 = m0 * (1.0f - (u >= 1.0f ? 1.0f : u * u * (3.0f - 2.0f * u)));   /* (a smoothstep: no corner to click) */
    }
    if (pick >= 0) {
        if (!s->fade)                         /* (a fade runs the old effect at its numbers, the tempo's time among
                                               * them: a longer time than the line it holds would wrap the read;
                                               * a grown line takes the new one at slot_start) */
            fx_tempo(kern(s), s->bpm);
        if (s->filt)
            fx_filter(kern(s), s->hp, s->lp);
    }
    /* tape at rest (the mix settled, no fade, both knobs at their bytes: nothing glides): its wow is one call for the block,
     * and, with no dry to keep (wet_only) and no filter (whose states are flushed at a piece's end), so is its stage. The
     * pieces' only reason is a glide that moves a number each; the states carry across calls, so the samples are the
     * pieces' own (the wow's line and phasors are the struct's; the stage's one-poles are its own). Not ring: its glide
     * and phasor renormalisation step once a call */
    const int tape_rest = pick < 0 && !slot_row(s->run_ef, s->run_mm) && s->run_ef == EF_TAPE && hold && !EFX_SLOW &&
                          s->g[0] == (float)s->knob[0] && s->g[1] == (float)s->knob[1];
    const int step = tape_rest && wet_only && !s->filt ? (n > 0 ? n : 1) : EFX_PIECE;
    jb->s = s;
    jb->mono = mono;
    jb->l = l;
    jb->r = r;
    jb->dg = dg;
    jb->m0 = m0;
    jb->m1 = m1;
    jb->gk = gk;
    jb->wh = wh;
    jb->n = (uint16_t)n;
    jb->cur = 0;
    jb->ramp = (uint16_t)ramp;
    jb->at0 = (uint16_t)at0;
    jb->lag = (uint16_t)lag;
    jb->pick = (int8_t)pick;
    jb->hold = (uint8_t)hold;
    jb->fade_on = (uint8_t)(s->fade != 0);
    jb->live = 0;
    if (pick >= 0)
        return;
    /* the character's seven and the residual rows: one whole call */
    if (tape_rest) {
        if (mono)
            for (int i = 0; i < n; i++)
                l[i] = r[i] = mono[i];
        if (s->mem && s->place != EFXP_TRACK)   /* (the wow below, whole: at rest its depth is the same in every piece) */
            wow_run((efx_wow_t *)(void *)s->mem, (4.0f + 28.0f * (s->g[0] * (1.0f / 127.0f))) * mix01(m0), l, r,
                    (uint32_t)n);
    }
    if (slot_row(s->run_ef, s->run_mm))                      /* the third path: a residual row */
        m0 = row_render(s, mono, in, l, r, n, dg, m0, ramp, at0, gk, hold, wh);
    else for (j = 0; j < n; j += step) {
        const int m = n - j < step ? n - j : step;
        int i;
        float wl[EFX_PIECE], wr[EFX_PIECE];        /* (the character's: the dry pair) */
        if (mono && !tape_rest)
            for (i = 0; i < m; i++)
                l[j + i] = r[j + i] = mono[j + i];
        if (s->run_ef == EF_TAPE && s->mem && s->place != EFXP_TRACK && !tape_rest)   /* (the master's and a send's wow,
                                               * a short line in its block, on the pair before the dry is copied:
                                               * the wowed pair is what the mix crosses with, not mixed -- no comb
                                               * with the dry. Its depth (4 + 28 a) samples by the glided amount,
                                               * times the mix; at rest, tape_rest's one call above) */
            wow_run((efx_wow_t *)(void *)s->mem,
                    (4.0f + 28.0f * (s->g[0] * (1.0f / 127.0f))) *
                        mix01(s->fade ? fade_mix(m0, ramp, at0 + j) : m0),
                    l + j, r + j, (uint32_t)m);
        if (!wet_only)                            /* (the dry, as it came: a send's is never passed, and a track's
                                               * character is never given a filter) */
            slot_dry(l + j, r + j, wl, wr, m);
        if (s->filt)                               /* (the place's own HP/LP, the kernels' one-poles on this stage too: a
                                                    * send's filter is the send's, whichever effect it holds (the
                                                    * review, round 2: the character's seven bypassed it) */
            slot_filt(s, l + j, r + j, m);
        if (!s->fade) {                            /* (a fade: the old one at its own numbers, as it goes) */
            s->g[0] += ((float)s->knob[0] - s->g[0]) * (float)m / ((float)m + EFX_GLIDE_N);
            s->g[1] += ((float)s->knob[1] - s->g[1]) * (float)m / ((float)m + EFX_GLIDE_N);
        }
        s->par[TP_CTYPE] = (uint8_t)s->run_ef;
        s->par[TP_CAMT] = (uint8_t)(s->g[0] + 0.5f);
        s->par[TP_CTONE] = (uint8_t)(s->g[1] + 0.5f);
        char_bus(&s->u.ch, s->par, l + j, r + j, m, 127);   /* (the runner mixes outside the stage: it runs wet) */
        if (wet_only) {
            /* (the wet is in l and r already) */
        } else if (hold) {
            slot_hold_mix(l + j, r + j, wl, wr, m, wh, dg);
        } else {
            for (i = 0; i < m; i++) {
                float k = s->fade ? fade_mix(m0, ramp, at0 + (j + i)) : m0;
                if (!s->fade)
                    m0 += ((float)s->knob[3] - m0) * gk;      /* (a sample at a time: the glide is the mix's own) */
                const float w = mix01(k), d0 = wl[i], d1 = wr[i], x0 = l[j + i], x1 = r[j + i];
                l[j + i] = slot_mix(d0, x0, w, dg);
                r[j + i] = slot_mix(d1, x1, w, dg);
            }
        }
    }
    jb->m0 = m0;
    jb->cur = jb->n;
}
/* a piece mixed a sample at a time (a fade, or the mix gliding) -> the mix where it ends; render_pieces' settled mixes
 * are its own (it runs from the RAM code: tools/size_fns.py RAM_MORE) */
static __attribute__((noinline)) float pieces_mix(const efx_send_job_t *jb, const float *wl, const float *wr, float m0,
                                                  uint32_t j, int m)
{
    const efx_slot_t *s = jb->s;
    int i;
    for (i = 0; i < m; i++) {
        float kk = jb->fade_on ? fade_mix(m0, (int)jb->ramp, (int)jb->at0 + (int)j + i) : m0;
        if (!jb->fade_on)
            m0 += ((float)s->knob[3] - m0) * jb->gk;      /* (a sample at a time: the glide is the mix's own) */
        jb->l[j + i] = slot_mix(jb->mono ? jb->mono[j + i] : jb->l[j + i], wl[i], mix01(kk), jb->dg);
        jb->r[j + i] = slot_mix(jb->mono ? jb->mono[j + i] : jb->r[j + i], wr[i], mix01(kk), jb->dg);
    }
    return m0;
}
/* one or more whole pieces of the pool's five, from the job's cursor to target (target a multiple of EFX_PIECE, or
 * n): the piece's own updates and the kernels, the mix gliding sample by sample across the seam */
static void render_pieces(efx_send_job_t *jb, uint32_t target)
{
    efx_slot_t *s = jb->s;
    const int pick = jb->pick;
    float m0 = jb->m0;
    /* a settled send's wet goes straight into its return: no dry to keep, the pair not its input */
    const int own = jb->hold && jb->dg == 0.0f && jb->mono && jb->mono != jb->l;
    while (jb->cur < target) {
        const uint32_t j = jb->cur;
        const int m = target - j < (uint32_t)EFX_PIECE ? (int)(target - j) : EFX_PIECE;
        int i;
        uint8_t k[4];
        float buf[2][EFX_PIECE];
        float *const wl = own ? jb->l + j : buf[0], *const wr = own ? jb->r + j : buf[1];   /* (the pool's wet) */
        const float wh = jb->wh;
        if (s->run_ef == EF_DELAY && !delay_still(s))   /* its time and fine turned over ~10 ms, a piece at a time: the
                                                   * kernel chases the time's target with its dcur, and a step in the
                                                   * target is a step in the read's rate; turned, the warp starts from
                                                   * nothing. Not while it fades, nor past the line it holds */
            delay_turn(s, m);
        slot_knobs(s, k);                         /* the knobs and the extras reach the kernel here, a piece at a
                                                   * time (efx.h): after slot_start nothing else handed them over */
        if (s->run_ef == EF_DELAY)
            k[0] = s->gv[0], k[1] = s->gv[1];
        if (!jb->fade_on) {                       /* (a fade: the old one at its own numbers, as it goes) */
            fx_set_keep(kern(s), pick, k);
            if (s->run_ef == EF_DELAY) {
                const uint8_t w[3] = {s->xt[1], (uint8_t)delay_wob(s), s->xt[3]};
                fx_delay_page(kern(s), w);
            }
        }
        for (i = 0; i + 4 <= m; i += 4) {         /* (four a turn: a taken branch costs more than the stores) */
            wl[i] = wl[i + 1] = wl[i + 2] = wl[i + 3] = 0.0f;
            wr[i] = wr[i + 1] = wr[i + 2] = wr[i + 3] = 0.0f;
        }
        for (; i < m; i++)
            wl[i] = wr[i] = 0.0f;
        if (jb->mono)
            fx_process_lag(kern(s), jb->mono + j, wl, wr, m, (int)jb->lag);
        else
            fx_process_bus_lag(kern(s), jb->l + j, jb->r + j, wl, wr, m, (int)jb->lag);
        if (jb->hold && jb->dg == 0.0f) {         /* (a send's dry share is 0: the wet scaled) */
            float *const l = jb->l + j, *const r = jb->r + j;
            for (i = 0; i < m && !(own && wh == 1.0f); i++)
                l[i] = wh * wl[i], r[i] = wh * wr[i];
        } else if (jb->hold)
            slot_wet_mix(jb->l + j, jb->r + j, wl, wr, m, jb->wh, jb->dg);
        else
            m0 = pieces_mix(jb, wl, wr, m0, j, m);
        jb->cur = (uint16_t)(j + (uint32_t)m);
    }
    jb->m0 = m0;
}
/* the block's tail: the glide's own last sample; a fade's, its smoothstep's; settled is exactly the knob */
static void render_finish(efx_send_job_t *jb)
{
    efx_slot_t *s = jb->s;
    s->mix = jb->fade_on ? jb->m1 : jb->m0;
    if (!jb->fade_on && fm_fabsf((float)s->knob[3] - s->mix) < 0.02f)
        s->mix = (float)s->knob[3];
}
/* the running effect on the pair: its wet out of fx.c (or its stage in place, or a row's: row_render), mixed in by the
 * mix as it glides. lag: the place's (a send's, a block late: efx.h efx_slot_run_lag) */
static void slot_render(efx_slot_t *s, const float *mono, const float *in, float *l, float *r, int n, int lag)
{
    efx_send_job_t jb;
    const uint32_t up = ((uint32_t)n + EFX_PIECE - 1) / EFX_PIECE * EFX_PIECE;
    render_head(&jb, s, mono, in, l, r, n, lag);
    render_pieces(&jb, up > jb.n ? (uint32_t)jb.n : up);
    render_finish(&jb);
}
/* (the fade's own lengths are frames now: a block's worth for an effect changed, four for a delay's line growing, and
 * EFX_SHED_N for the guard's step -- armed where the fade begins, in efx_slot_run_lag) */
/* nothing runs: the pair passes as it came; a delay whose line grew passes the dry at the share its mix leaves it (the
 * level the mix gives the dry), so that its return at its mix on the empty line swells nothing (efx.h). A send passes
 * nothing at all */
static void slot_hold(efx_slot_t *s, float *l, float *r, int n)
{
    const float dg = 1.0f - mix01((float)s->knob[3]);
    int i;
    if (!(s->grow & 1) || s->place == EFXP_SEND)
        return;
    for (i = 0; i < n; i++)
        l[i] *= dg, r[i] *= dg;
}
/* another effect picked while a delay's line grew, one the pool refused: the dry was held at the share its mix leaves it
 * through the grow's fade, so its return is a one-block ramp back to whole -- the fade's smoothstep from that share, never
 * a step. The count is frames, as the fades are, so a block rendered in pieces ramps for a block */
static void slot_unhold(efx_slot_t *s, float *l, float *r, int n)
{
    const float d0 = 1.0f - mix01((float)s->knob[3]);
    const int at0 = (int)(s->fade_b - s->fade);
    const int ramp = (int)s->fade_b;
    int i;
    for (i = 0; i < n; i++) {
        float u = ramp > 0 ? (float)(at0 + i + 1) / (float)ramp : 1.0f;
        float g;
        if (u >= 1.0f)
            g = 1.0f;
        else
            g = d0 + (1.0f - d0) * (u * u * (3.0f - 2.0f * u));
        l[i] *= g;
        r[i] *= g;
    }
    s->fade = (uint16_t)n >= s->fade ? 0 : (uint16_t)(s->fade - (uint16_t)n);
    if (!s->fade)
        s->grow = 0;                              /* (whole: the dry passes as it came from here) */
}
/* a send with nothing running is silence (efx.h: its return is its own wet path, never the unprocessed send) */
static void slot_silent(efx_slot_t *s, float *l, float *r, int n)
{
    int i;
    if (s->place != EFXP_SEND)
        return;
    for (i = 0; i < n; i++)
        l[i] = r[i] = 0.0f;
}
static void slot_run(efx_slot_t *s, const float *mono, const float *in, float *l, float *r, int n, int lag);
void efx_slot_run_in(efx_slot_t *s, float *l, float *r, const float *in, int n)
{
    slot_run(s, 0, in, l, r, n, 0);
}
efx_slot_t *efx_post_slot;                    /* the master's slot while the mix's filter is on, and what runs on its pair after it ran (fx.c mix_post) */
void (*efx_post)(efx_slot_t *, float *, float *, int);
void efx_slot_run(efx_slot_t *s, float *l, float *r, int n)
{
    efx_slot_run_in(s, l, r, 0, n);
}
void efx_slot_run_master(efx_slot_t *s, float *l, float *r, int n)   /* (the master's alone carries the hook: a track's or a send's
                                                                       * run pays no load and compare for it) */
{
    efx_slot_run_in(s, l, r, 0, n);
    if (s == efx_post_slot)
        efx_post(s, l, r, n);
}
/* the block's entry transitions (revoke, grant, the guard's step, a start or an effect's change/grow) and the early
 * outs; 1 when it handled the block here (silent, held, or early out), 0 when the caller renders it */
static __attribute__((noinline)) int slot_resume(efx_slot_t *s, float *l, float *r, int n, int lag)
{
    if (s->nb > 0 && s->gen != efx_gen) {          /* (the pool started over: the run it held is not its own -- the
                                                   * reset gave every mark away, efx.h -- so it stops here and its
                                                   * place re-asks, which is a fade's own course: dry, then the
                                                   * clear, then the effect from silence) */
        slot_revoke(s);
    }
    if (s->mem != s->rmem) {                      /* a new run came: the effect it ran is done (a run
                                                   * packed down keeps the two alike: run_move) */
        s->rmem = s->mem;
        s->run_ef = EF_OFF;
        s->fade = s->shed_f = 0;
        s->ran = 0;
        s->kern = 0;                              /* (a new run's head is not laid out: slot_start does that) */
        if (s->mem && efx_pick(s->ef, s->mode) >= 0) {   /* (no run: no states either; and a run for anything but
                                                        * the five has none at its head -- a row's is its own lines) */
            slot_lines(s, s->ef);
        }
    }
    if (s->shed && !s->fade && s->mix <= 0.0f) {  /* (the guard's step: its mix has reached nothing, so the signal passes
                                                   * dry and its kernel does not run at all -- its run, its states and
                                                   * its numbers are kept, and nothing is cleared: efx_slot_shed. A new
                                                   * effect waits for the return instead of starting under the shed) */
        s->grow = 0;                              /* (a wider line it was waiting for is asked for again on return) */
        slot_silent(s, l, r, n);                  /* (a send is never shed; a track's place passes as it came) */
        return 1;
    }
    if (s->shed && !s->fade && s->run_ef != EF_OFF) {   /* (the step's own ramp: a bounded ~441 frames to silence,
                                                   * from whatever mix it is at -- the glide's 10 ms is a time
                                                   * constant, so it would still be working 90 ms on, and the block
                                                   * after a trip has to be a block of relief. A fade already
                                                   * running -- an effect changing, a line growing -- finishes at
                                                   * its own gain and from its own origin instead) */
        s->fade_b = s->fade = EFX_SHED_N;
        s->fmix = s->mix;
        s->shed_f = 1;
    }
    if (s->run_ef == EF_OFF) {                    /* (nothing runs: the new effect, once its memory is clear) */
        if (s->ef == EF_OFF) {
            s->grow = 0;                          /* (nothing wanted either) */
            slot_silent(s, l, r, n);
            return 1;
        }
        /* a send's line effect starts on the lag path only (lag > 0: the effects' job, the block behind). The engine
         * classifies a block once, at its entry (engine.c fx_lag_on, from efx_slot_lags), and then renders it in pieces:
         * a start made in time on one piece would be fed that piece again by the block's lag job -- the piece through
         * the effect twice. lag is 0 on the in-time path: a track's or the master's place, and a send the block does
         * not lag (its effect has no line, so nothing is fed to it a block late) */
        if (s->shed || s->grow == 2 || !slot_starts(s) ||
            (lag == 0 && s->place == EFXP_SEND && ef_lags(s->ef))) {
            if (s->grow == 2)                     /* (the grow's dry on its way back to whole: nothing starts under the
                                                   * ramp) */
                slot_unhold(s, l, r, n);
            else if (s->nb > 0 || efx_pack == 2)  /* (a run on its way: the grown line's, one not clear yet, or one the
                                                   * next block's packing makes room for) */
                slot_hold(s, l, r, n);
            else if (s->grow == 1) {              /* (refused: another effect than the delay whose line grew. The fade
                                                   * left the dry at its mix's share; it ramps back over a block) */
                s->grow = 0;
                if (s->place != EFXP_SEND) {      /* (a send passes no dry: its fade has reached silence already) */
                    s->fade_b = s->fade = (uint16_t)efx_blk;
                    s->grow = 2;
                    slot_unhold(s, l, r, n);
                }
            }
            slot_silent(s, l, r, n);
            return 1;                             /* dry (a send: silent) */
        }
        slot_start(s);
    } else if (!s->fade && (s->run_ef != s->ef || s->run_mm != s->mode)) {
        s->fade_b = s->fade = (uint16_t)efx_blk;      /* another effect: the running one goes to dry over a BLOCK's
                                                       * frames (a stretch inside it may be a frame long) */
        s->fmix = s->mix;
        s->grow = 0;
    } else if (!s->fade && (efx_slot_need(s, s->place) > s->nb || smear_short(s))) {
        if (!slot_room(s)) {
            delay_keep(s);                        /* (no blocks for a longer line: it plays on, and asks again next time) */
            return 0;
        }
        s->fade_b = s->fade = (uint16_t)(4 * efx_blk > 0xFFFF ? 0xFFFF : 4 * efx_blk);   /* its line has to grow: its
                                                                                        * wet to dry over four blocks, the
                                                                                        * dry held, till it has the wider
                                                                                        * run and that one is clear */
        s->grow = 1;
    }
    return 0;
}
/* before a slot renders: 1, it passes dry (or silent) and is done. A slot at rest -- no effect, or the one it runs with
 * nothing of it changed -- is answered here; slot_resume is every other case, and says what each is */
static int slot_pre(efx_slot_t *s, float *l, float *r, int n, int lag)
{
    if ((s->nb > 0 && s->gen != efx_gen) || s->mem != s->rmem || s->shed)
        return slot_resume(s, l, r, n, lag);
    if (s->run_ef == EF_OFF) {
        if (s->ef != EF_OFF)
            return slot_resume(s, l, r, n, lag);
        s->grow = 0;                              /* (nothing runs and nothing is wanted) */
        slot_silent(s, l, r, n);
        return 1;
    }
    if (!s->fade) {
        if (s->run_ef != s->ef || s->run_mm != s->mode || efx_slot_need(s, s->place) > s->nb || smear_short(s))
            return slot_resume(s, l, r, n, lag);
        s->to[0] = s->knob[0], s->to[1] = s->xt[0];   /* (its run holds what the page asks for: delay_keep's, if a later
                                                       * ask is refused) */
        s->bpm = efx_bpm;
        s->grow = 0;
    }
    return 0;
}
/* the block's tail after its render: a fade's frames counted down by the whole block's n (whatever pieces it took),
 * and its end's effect change */
static void slot_post(efx_slot_t *s, int n)
{
    if (s->fade) {
        s->fade = (uint16_t)n >= s->fade ? 0 : (uint16_t)(s->fade - (uint16_t)n);   /* (frames, whatever the pieces) */
        if (!s->fade) {
            if (s->shed_f)
                s->shed_f = 0;                    /* (the shed's ramp is done: the effect keeps running, at mix 0, so
                                                       * the return is the same one's mix gliding back up and its line
                                                       * is never started again) */
            else {
                s->run_ef = EF_OFF;               /* (the new one next block, or once the pool has cleared its run) */
                s->mix = s->grow == 1 ? (float)s->knob[3] : 0.0f;
            }
        }
    }
}
static void slot_run(efx_slot_t *s, const float *mono, const float *in, float *l, float *r, int n, int lag)
{
    if (n <= 0 || slot_pre(s, l, r, n, lag))
        return;
    slot_render(s, mono, in, l, r, n, lag);           /* (a fade leaves s->mix on its way down: slot_render's) */
    slot_post(s, n);
}

void efx_slot_run_lag(efx_slot_t *s, float *l, float *r, int n, int lag)
{
    slot_run(s, 0, 0, l, r, n, lag);
}

void efx_send_run_lag(efx_slot_t *s, const float *mono, float *l, float *r, int n)
{
    efx_send_job_t jb;
    efx_send_begin(&jb, s, mono, l, r, n);
    efx_send_piece(&jb, n);
    efx_send_end(&jb);
}

/* the resumable lagged-send job (efx.h): begin runs slot_run's entry transitions and render_head once; piece runs the
 * pool kernels' pieces up to the rounded-up cursor; end runs render_finish and slot_post. A head that is the
 * character's seven or a residual row renders whole in begin (the lagged sends' effects are the pool's five; guarded),
 * and an early out or a refused start leaves nothing to piece. Only the core running the pieces writes the job. */
void efx_send_begin(efx_send_job_t *jb, efx_slot_t *s, const float *mono, float *l, float *r, int n)
{
    jb->s = 0;
    jb->mono = 0;
    jb->l = jb->r = 0;
    jb->n = jb->cur = 0;
    jb->pick = -1;
    jb->live = 0;
    if (n <= 0)
        return;
    jb->n = (uint16_t)n;
    if (slot_pre(s, l, r, n, n)) {
        jb->cur = jb->n;
        return;
    }
    render_head(jb, s, mono, 0, l, r, n, n);
    if (jb->pick < 0) {                           /* a character or a row: one whole call, post included */
        render_finish(jb);
        slot_post(s, n);
        jb->cur = jb->n;
        return;
    }
    jb->live = 1;
}
void efx_send_piece(efx_send_job_t *jb, int upto)
{
    uint32_t up, target;
    if (!jb->live || upto <= 0)
        return;
    up = (uint32_t)upto > jb->n ? (uint32_t)jb->n : (uint32_t)upto;
    target = (up + EFX_PIECE - 1) / EFX_PIECE * EFX_PIECE;
    if (target > jb->n)
        target = jb->n;
    if (target > jb->cur)
        render_pieces(jb, target);
}
void efx_send_end(efx_send_job_t *jb)
{
    if (!jb->live)
        return;
    render_finish(jb);
    slot_post(jb->s, (int)jb->n);
    jb->live = 0;
}
