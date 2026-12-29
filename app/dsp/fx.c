/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 effects (fx.h): the send slots and the master section.
 *
 * Send slots: each takes a mono send and adds a stereo return. The reverb is 9W9's (X0X's fxbus.c):
 * four combs on int16 words, each a half float (pl_get, pl_put), with damping in the loop and two allpasses a side,
 * the right side reading the
 * combs with alternate signs; here the combs are circular buffers read at a modulated, interpolated
 * tap so "size" scales their lengths and "motion" wanders them (at a fixed 0.5 Hz), "damp" sets the
 * combs' damping, and "tone" filters the wet: a low-pass below the centre, a high-pass above it, flat
 * in the middle. The delay is a ping-pong over the two int16 lines, timed in divisions of the tempo
 * (1/32 to 1/2, dotted ones between) and slewed so a change of time warps instead of clicking (9W9
 * again), its repeats low-passed by "tone"; the chorus is the JP-8000's stepped, slewed triangle on
 * a short int16 line (NuSaw's); the lofi a sample-and-hold with a quantiser, "smooth" its anti-alias
 * filters, its "width" a stereo spread: the right side reads the lofi output back from the chorus's
 * idle line a few milliseconds late, the lateness wandering slowly; the phaser four first-order
 * allpasses a side, the right side's sweep a quarter turn behind. Every effect returns its wet sound
 * only: the FX tracks are plain send / return (the phaser's wet is its notches, the send summed with
 * its allpassed copy).
 *
 * Knob values are turned into the effect's numbers in fx_set (main loop) and glide toward them in
 * the interrupt (~10 ms): no zipper noise on a turn. The numbers a step would jump a read position with
 * glide a sample at a time within a block -- the chorus's depth, side and feedback (ramp_to), the delay's
 * width (dwa / dwb) -- and a reverb's size glides on a tick (the SPU's addresses between samples,
 * psxrev.h's spu_tick_m; lush's lengths, LU_DS), since a jump of any of them is a click at any step size.
 * A change of effect clears
 * the states at the next block; fx_set zeroes the new effect's lines itself, which is safe because
 * the running effect never uses another's line (the lofi borrows the chorus's, which the chorus
 * cannot be using at the same time). The slot's filter page (high-pass, low-pass) runs on the mono
 * send before the effect: one filter instead of two, and the same result for the linear effects.
 *
 * The reverb has modes: the plate above, the PlayStation's SPU reverbs (psxrev.h, from
 * schwung-psxverb: MIT), which run on the same line, all of it, and lush: Dattorro's plate (J. Dattorro, "Effect
 * Design, Part 1: Reverberator and Other Filters", JAES 45(9), 1997) at half the rate, on the same line (below).
 *
 * Master: the two groups' levels, a 3-band EQ (RBJ shelves and a peak; all three at 64 a true bypass), X0X's bus compressor behind its one-knob macro with X0X's PUMP in its gain
 * (a hit of the pump's source ducks the whole mix: the sequencer keys it, so it needs no detector and a
 * muted track keys it too; at 0 the stage is as before, sample for sample), the master level and X0X's
 * lookahead limiter.
 *
 * Everything here runs in the audio interrupt; fx_set / master_set write plain words from the main
 * loop. Float, fastmath.h; stack locals stay small (a 32-sample block). */
#include <stddef.h>                      /* offsetof: the busy byte's place */
#include "fx.h"
#include "efx.h"                         /* NEF: master_max(MS_CTYPE) is a catalog id; efx_slot_run_master: the master's slot */
#include "fastmath.h"
#include "qmath.h"                       /* the audio path's maths (fastmath.h's precise forms: what is shown) */

#define SR 44100.0f
#define SUB 32                                /* the block: parameter glides step here */
#define GLIDE 0.07f                           /* a block's share of the distance: ~10 ms to settle */
#define GLIDE_N 441.0f                        /* the same glide in frames (efx.c's EFX_GLIDE_N): a kernel ramps over
                                               * that many of them, a sample at a time (ramp_to) */
#define CHO_N 2048                            /* the chorus line: 46 ms (int16; the lofi's spread reads it too) */
#define RV_MOD_HZ 0.5f                        /* the reverb's wander */
#define RV_WET 0.8f                           /* the reverb's return level */
#define LOFI_SPREAD 480.0f                    /* width 127: the right side ~11 ms behind the left */

static void zero16(int16_t *b, int32_t n);
#include "psxrev.h"
/* a stage at rest: the host's sleepless reference runs it all the same (fx_test) */
#ifdef PLAT_HOST
#define FX_RESTS(is) (!fx_host_sleepless && (is))
#else
#define FX_RESTS(is) (is)
#endif

NAMES(FXT_NAME, NFXT, "chorus", "delay", "lofi", "phaser", "reverb");
NAMES(RV_NAME, NRV, "plate", "PSX room", "PSX studio S", "PSX studio M", "PSX studio L",
                                  "PSX hall", "PSX half echo", "PSX space echo", "PSX chaos echo", "PSX one echo",
                                  "lush", "shimmer", "lush S");   /* the console's nine are the PlayStation's SPU presets:
                                                  * named for the machine that had them, since "hall" alone said
                                                  * nothing; shimmer and lush S upstream's (LOOM feebbd13, 1fb8d33b) */
const uint8_t RV_ORDER[NRV] = {RV_LUSH_S, RV_ROOM, RV_STUDIO_S, RV_STUDIO_M, RV_STUDIO_L, RV_HALL, RV_HALF_ECHO,
                               RV_SPACE_ECHO, RV_CHAOS_ECHO, RV_ECHO_ONE, RV_LUSH, RV_SHIMMER, RV_PLATE};   /* (fx.h:
                                                  * LOOM e1bbf4ea's, efx.h RV_ORDER) */
static const name_t FXT_KNOB[NFXT][4] = {
    {NM(rate), NM(depth), NM(feedback), NM(width)}, {NM(time), NM(fine), NM(repeats), NM(tone)},
    {NM(rate), NM(bits), NM(smooth), NM(width)},    {NM(frequency), NM(depth), NM(rate), NM(feedback)},
    {NM(size), NM(motion), NM(tone), NM(damp)},
};
NAMES_H(SPU_KNOB, 4, "size", "decay", "tone", "damp");
/* the defaults, 0..127 (what each gives: fx_derive's mappings) */
const uint8_t FXT_DEFAULT[NFXT][4] = {
    {50, 86, 20, 127},                        /* chorus      0.33 Hz, +-5.5 ms, feedback 0.11, fully wide */
    {83, 64, 56, 64},                         /* delay       1/8, on the beat, feedback 0.42 (~8 repeats to -60 dB), 4 kHz */
    {80, 80, 64, 40},                         /* lofi        8.4 kHz, 10.8 bits, half smoothed, 3.4 ms spread */
    {50, 90, 50, 80},                         /* phaser      466 Hz, +-2.1 octaves, 0.27 Hz, feedback 0.57 */
    {100, 40, 44, 72},                        /* plate       combs x1.43, 2.4 samples of wander, 7.4 kHz, damp 0.45 */
};
const uint8_t RV_SPU_DEFAULT[4] = {127, 64, 64, 0};   /* the console's sizes, its decay, flat, its own filter */
const uint8_t RV_LUSH_DEFAULT[4] = {64, 64, 56, 48};  /* (fx.h) */

text_t fx_pick_name(int pick)
{
    int t = fx_pick_type(pick);
    return t == FXT_REVERB ? nm_at(RV_NAME, (uint32_t)fx_pick_mode(pick)) : nm_at(FXT_NAME, (uint32_t)t);
}
text_t fx_knob_name(int pick, int k)
{
    int t = fx_pick_type(pick);
    k &= 3;
    if (t == FXT_REVERB && fx_pick_mode(pick) == RV_SHIMMER && k == 3)
        return T(shimmer);                    /* (its fourth knob: the octaves fed back; its damping fixed) */
    return t == FXT_REVERB && fx_pick_mode(pick) != RV_PLATE ? nm_at(SPU_KNOB, (uint32_t)k) : TXT(FXT_KNOB[t][k]);
}
uint8_t fx_knob_def(int pick, int k)
{
    int t = fx_pick_type(pick), m = fx_pick_mode(pick);
    k &= 3;
    return t != FXT_REVERB || m == RV_PLATE ? FXT_DEFAULT[t][k] : rv_lush(m) ? RV_LUSH_DEFAULT[k] : RV_SPU_DEFAULT[k];
}

/* the reverb's lines inside the int16 buffer: 9W9's comb lengths, each with room to grow 1.9x,
 * and its four allpasses (left 556 / 441, right 579 / 457) */
static const int32_t RV_COMB[4] = {1116, 1188, 1277, 1356};
static const int32_t RV_CAP[4] = {2125, 2262, 2431, 2581};
static const int32_t RV_AP[4] = {556, 441, 579, 457};
#define RV_AP0 (2125 + 2262 + 2431 + 2581)
_Static_assert(RV_AP0 + 556 + 441 + 579 + 457 <= FX_RV_LEN, "the reverb's lines do not fit FX_RV_LEN");
/* the delay's times in sixteenths: the division list's first eleven (divs.h: 1/32, 1/16T, 1/32D, 1/16, 1/8T, 1/16D, 1/8,
 * 1/4T, 1/8D, 1/4, 1/4D), each its num / den; their names are the list's DIV_NOTE and DIV_MARK */
#define DL_LEN(id, num, den, note, mark, name) ((float)(num) / (float)(den)),
static const float DL_DIV[FX_DL_N] = {DIVS_DELAY(DL_LEN)};
_Static_assert(FX_DL_N == 11 && DIV_N == 13, "the delay takes the list's first eleven, and the list has the arp's two more");
float fx_div_len(int i)
{
    return DL_DIV[i];
}

/* lush: Dattorro's plate at 22.05 kHz on the reverb line (int16, through psxrev.h's spu_rd / spu_wr: one ring whose
 * base moves a sample a tick; a line at offset o is written at o and read len ticks later at o + len). The lines in
 * Dattorro's order, each with room for the largest size (x1.5 of his lengths at 29761 Hz, scaled to 22050 Hz) and the
 * modulation: the pre-delay, four input diffusers, then each half of the tank: a modulated allpass, a delay, an
 * allpass, a delay */
enum { LU_PRE, LU_IN1, LU_IN2, LU_IN3, LU_IN4, LU_MAPL, LU_DL1, LU_APL, LU_DL2, LU_MAPR, LU_DR1, LU_APR, LU_DR2, NLU };
static const int32_t LU_OFF[NLU + 1] = {0, 1200, 1397, 1555, 2016, 2363, 3149, 8137, 10177, 14351, 15400, 20126,
                                        23117, 26672};
static const float LU_LEN[NLU] = {0.0f, 142.0f, 107.0f, 379.0f, 277.0f, 672.0f, 4453.0f, 1800.0f, 3720.0f, 908.0f,
                                  4217.0f, 2656.0f, 3163.0f};   /* Dattorro's, at 29761 Hz */
_Static_assert(26672 <= FX_RV_LEN, "lush's lines do not fit FX_RV_LEN");
/* lush S (lush small, LOOM 1fb8d33b): the same tank in room for x0.6 of Dattorro's lengths (the size x0.25 .. x0.6:
 * Clouds' reverb's scale, Mutable Instruments', the same Griesinger topology), each line its longest plus the wander's
 * 40, the pre-delay 300 (12 ms at most): 10,786 samples, on a ring of FX_RV_LEN_S (masked: a power of two) */
static const int32_t LU_OFF_S[NLU + 1] = {0, 300, 404, 492, 701, 865, 1204, 3224, 4065, 5759, 6203, 8118, 9339, 10786};
_Static_assert(10786 + 1 <= FX_RV_LEN_S, "lush S's lines do not fit its ring");
/* shimmer (LOOM feebbd13): the plate's output, a line of SH_W after lush's (its two heads), on lush's ring */
#define SH_OFF 26672
#define SH_W 2048
_Static_assert(SH_OFF + SH_W <= FX_RV_LEN, "shimmer's line does not fit FX_RV_LEN");
#define HB_ZN 16                              /* the half-rate effects' filters' pasts: frames of the send, */
#define HB_UN 8                               /* and slots of a side */
typedef struct {
    float zs[HB_ZN + SUB];                    /* the send at 44.1 kHz for the half-band filter to 22.05 kHz (hb_down): its
                                               * last HB_ZN frames, the piece's after them */
    float u[2][HB_UN + SUB / 2];              /* a side at 22.05 kHz, for the way back (hb_up): the last HB_UN slots, the
                                               * piece's after them (LOOM d9c9ca4b) */
} hb_t;                                       /* (the delay's and lush's) */
/* Dattorro's taps (his sample counts, scaled): the left's seven, the right's */
#define LU_NTAP 14
static const struct { uint16_t line, k; } LU_TAPS[LU_NTAP] = {
    {LU_DR1, 266}, {LU_DR1, 2974}, {LU_APR, 1913}, {LU_DR2, 1996}, {LU_DL1, 1990}, {LU_APL, 187}, {LU_DL2, 1066},
    {LU_DL1, 353}, {LU_DL1, 3627}, {LU_APL, 1228}, {LU_DL2, 2673}, {LU_DR1, 2111}, {LU_APR, 335}, {LU_DR2, 121}};
#define LU_NQ (2 * NLU + LU_NTAP)
typedef struct {
    int32_t len[NLU];                 /* the lines' lengths at the size now, 22.05 kHz samples */
    uint32_t base;
    int32_t clear, quiet;             /* (as the SPU's) */
    float lp, lfo, dmp[2], fb[2], tl, th, tr, thr, scale, pre;   /* pre: the pre-delay as it glides, samples (a size
                                       * turn moves it too) */
    float sh_d, sh_lp, sh_hp, sh_x1;  /* shimmer: its heads' distance, its low-pass, its high-pass */
    hb_t hb;
    int32_t q[LU_NQ], ran, left;      /* the places at this size (lu_places), the ticks run since they were worked out and
                                       * those they still hold */
    int32_t turned;                   /* the size glided since the places were worked out: only their writes hold */
    int32_t phase;                    /* (1: the pair's second frame next) */
} lush_t;
_Static_assert(sizeof(lush_t) <= sizeof(spu_t), "lush's state in the SPU's room (the slot's union)");

typedef struct {
    float wph, wdl, wdr, wsl, wsr;            /* wobble: the LFO's phase, the drifts, the offsets as they glide */
    uint32_t wrnd;                            /* (the drift's noise) */
    int16_t sap[5];                           /* smear: its allpasses' places, the send's wait's */
    int16_t sapq;                             /* (the slots since a word went into its allpasses, SAP_LONG the most) */
    hb_t hb;                                  /* its send on the way down, what its lines gave on the way back */
    float tx[2];                              /* the tone's last input a side (its bilinear one-pole's) */
} dlx_t;                                      /* the delay's WOBBLE and SMEAR (fx_extras), and its filters: in the
                                               * reverbs' room (a slot runs one effect), so the states stay as small as
                                               * they were (the plate's 12 blocks hold them) */
_Static_assert(sizeof(dlx_t) <= sizeof(spu_t), "the delay's states in the SPU's room (the slot's union)");
struct fxslot {
    int16_t *cho;                             /* the chorus's line (CHO_N int16), the lofi's: at the head of the slot's
                                              * memory (fx_grant), or the send's own line (fx_init); a slot keeps only
                                              * its states, never this line (efx.h EFX_SLOT_BYTES) */
    int16_t *dl, *dr, *rv;
    int32_t dlen, rvn;                        /* a delay line a side and the reverb's line, int16: the slot's run (a
                                              * send's: FX_DLY_LEN, FX_RV_LEN) */
    int32_t clen;                             /* the chorus's line (the lofi's), int16: what the slot's run gives it (a
                                              * phaser's run is one block, 192 int16 past its states) or the send's
                                              * own line; never more than CHO_N, which is all the chorus reads */
    uint8_t type, type_t, hpv, lpv;
    uint8_t mode, mode_t;                     /* the reverb's mode: running, and as set */
    uint8_t knob[4];
    uint8_t xk[3];                            /* the delay's page bytes its numbers were made from (fx_delay_page):
                                               * PING WIDTH (dwat, dwbt), WOBBLE and SMEAR (pt[4], pt[5]). Each is written
                                               * where its numbers are (fx_init, fx_derive, fx_width, fx_extras) */
    uint8_t smok;                             /* 1: a delay's run has smear's room past its two lines (fx_smear_room: at
                                               * dr + dlen, FX_SMEAR_ROOM int16) */
    float bpm;
    float pt[6], pc[6];                       /* the effect's numbers: targets, and gliding */
    fx_filt_t flt;                            /* the filter page (fx.h: the same one-poles a character stage on a
                                               * bus pair takes its sides through) */
    /* chorus */
    int32_t cw, cstill;                       /* (cstill: the samples since the line last took a sound, CHO_N the most) */
    float cph, cs1, cs2, chl, chr, cfz;
    float crg, csd, cfb;                      /* the depth, the side and the feedback as they glide (do_chorus) */
    /* delay */
    int32_t dw, dquiet, dph;                  /* (the line at half rate: dph, the pair's second frame) */
    float dcur, dlp[2];                       /* (the tone, a side) */
    float dhp[2];                             /* the loop's 40 Hz high-pass a side (LOOM eb136ead) */
    float dwa, dwb;                           /* PING WIDTH: a side's echo into its own side, into the other (fx_width) */
    float dwat, dwbt;                         /* (where fx_width put them: the kernel ramps to them a sample at a time) */
    /* lofi */
    float lph, lhold, lin1, lout1, lwph;
    /* phaser */
    float pxl[4], pyl[4], pxr[4], pyr[4], pph, pzl, pzr, pal, par_;
    /* reverb */
    int32_t cpos[4], apos[4], rquiet;
    float cdmp[4], cd[4], rph, rhp, rtl[2], rtr[2];   /* rtl / rtr: the tone's low-pass and high-pass a side */
    float rvsz;                               /* an SPU mode's size as it is (it glides: do_spu; 0: not started) */
    float rshm;                               /* shimmer's feedback (0: lush, lush S): fx_derive's, not glided (as
                                               * upstream's); outside the union, which a new mode's start zeroes */
    union {                                   /* the SPU reverb or lush (one mode at a time: fx_states), or the
                                               * delay's extras and filters (one effect at a time: fx_states lays them
                                               * out after the reverb's reset) */
        spu_t spu;
        lush_t lu;
        dlx_t dx;
    };
};
_Static_assert(sizeof(struct fxslot) <= FXSLOT_BYTES, "fxslot_t does not fit FXSLOT_BYTES");
_Static_assert(sizeof(struct fxslot) <= FX_STATE_BYTES, "fxslot_t's states do not fit FX_STATE_BYTES");

static inline float onepole_k(float hz) { return hz >= 20000.0f ? 1.0f : qm_coef(FM_TWO_PI * hz / SR); }
/* where a number gliding to t (~10 ms) is after m frames: an effect ramps to it across them, a sample at a time */
static inline float ramp_to(float v, float t, int m)
{
    float e = v + (t - v) * ((float)m / ((float)m + GLIDE_N));
    return fm_fabsf(t - e) < 1e-4f * (fm_fabsf(t) + 1.0f) ? t : e;
}
static inline float k127(int v) { return (float)(v < 0 ? 0 : v > 127 ? 127 : v) * (1.0f / 127.0f); }
static inline uint8_t u7(int v) { return (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v); }
static inline int16_t f16(float x)
{
    float v = x * 16384.0f;
    return (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
}
static inline float s16f(int16_t v) { return (float)v * (1.0f / 16384.0f); }
/* the delay's time as its line runs it (LOOM d9c9ca4b): an even count of frames, so at rest the half-rate line is read
 * on its slots (between two, a linear read is -16 dB at 10 kHz half way), the echoes a frame off at most; and never
 * past the run's own length (a run cut to the time holds its floor in slots, which the rounding up can pass by one:
 * read there, it would be the newest slot) */
static inline float dl_time(const fxslot_t *f, float t)
{
    return fm_minf(2.0f * fm_floorf(0.5f * t + 0.5f), 2.0f * (float)f->dlen);
}
/* the delay's tone at half rate (LOOM d9c9ca4b): a bilinear one-pole at the full-rate one's corner, its zero at 11 kHz
 * keeping its top as dark as at 44.1 kHz; its k / (1 + k), k = tan(pi fc / 22050), the corner held at 10.5 kHz
 * (upstream's tan 1.5: qm_tan_pi gives 14.10 there). A loop takes the other number as 1 - 2 kb ((1 - k) / (1 + k)).
 * The glide (pc[3]) is on this number, not on the full-rate coefficient upstream glides and maps a block */
static float dl_tone(float hz)
{
    const float k = qm_tan_pi(fm_minf(hz * (1.0f / 22050.0f), 0.47746483f));
    return k / (1.0f + k);
}

static void zero16(int16_t *b, int32_t n)
{
    int32_t i;
    for (i = 0; i < n; i++)
        b[i] = 0;
}

static void fx_states(fxslot_t *f)              /* a fresh effect: its states at rest */
{
    int i;
    f->cw = f->cstill = 0; f->cph = 0.0f; f->cs1 = f->cs2 = f->chl = f->chr = f->cfz = 0.0f;
    f->crg = f->csd = f->cfb = 0.0f;          /* (fresh: the chorus's first block takes its numbers as they are) */
    f->dw = 0; f->dquiet = 2 * f->dlen; f->dlp[0] = f->dlp[1] = 0.0f; f->dhp[0] = f->dhp[1] = 0.0f;
    f->dph = 0;
    f->dwa = f->dwat; f->dwb = f->dwbt;       /* (and at its width) */
    f->dcur = dl_time(f, f->pt[0]);           /* a new delay starts on time (the slew is for changes) */
    f->lph = f->lhold = f->lin1 = f->lout1 = f->lwph = 0.0f;
    for (i = 0; i < 4; i++) {
        f->pxl[i] = f->pyl[i] = f->pxr[i] = f->pyr[i] = 0.0f;
        f->cpos[i] = f->apos[i] = 0;
        f->cdmp[i] = 0.0f;
        f->cd[i] = f->pt[0] * (float)RV_COMB[i];
    }
    f->pph = 0.0f; f->pzl = f->pzr = 0.0f; f->pal = f->par_ = 0.0f;
    f->rquiet = FX_RV_LEN; f->rph = f->rhp = 0.0f; f->rvsz = 0.0f;
    f->rtl[0] = f->rtl[1] = f->rtr[0] = f->rtr[1] = 0.0f;
    for (i = 0; i < 6; i++)
        f->pc[i] = f->pt[i];
    if (!rv_lush(f->mode)) {
        spu_reset(&f->spu, f->mode);
    } else {
        lush_t *u = &f->lu;
        uint8_t *z = (uint8_t *)u;
        for (i = 0; i < (int)sizeof *u; i++)
            z[i] = 0;
        u->clear = fx_rv_ring(f->mode);
        u->quiet = fx_rv_ring(f->mode) * 2;
    }
    if (f->type == FXT_DELAY) {               /* (the union's: a delay's extras from rest, after the reverb's reset) */
        uint8_t *z = (uint8_t *)&f->dx;
        for (i = 0; i < (int)sizeof f->dx; i++)
            z[i] = 0;
    }
}

/* the delay's time in seconds at a tempo, and the times the line halved it (h) */
static __attribute__((noinline)) float delay_secs(int time, int fine, float bpm, int *h)
{
    float t = DL_DIV[fx_delay_div(time)] * 15.0f / (bpm > 20.0f ? bpm : 120.0f);   /* sixteenths: 60 / (bpm * 4) */
    float max_s = (float)(FX_DLY_LEN - 128) * 2.0f / SR;            /* (the line at half rate) */
    t *= 1.0f + ((float)fine - 64.0f) * (0.25f / 64.0f);              /* fine: +-25 % */
    for (*h = 0; t > max_s; ++*h)                                     /* too long for the line: half, */
        t *= 0.5f;                                                    /* still on the beat */
    return t;
}

static void delay_time(fxslot_t *f)
{
    int h;
    f->pt[0] = delay_secs(f->knob[0], f->knob[1], f->bpm, &h) * SR;
}

int fx_delay_halves(int time, int fine, float bpm)
{
    int h;
    delay_secs(time, fine, bpm, &h);
    return h;
}

int32_t fx_delay_line(int time, int fine, float bpm)
{
    int h;
    return (int32_t)(delay_secs(time, fine, bpm, &h) * (SR * 0.5f));   /* int16 at the line's half rate */
}

/* the delay's REPEATS (LOOM eb136ead's fx_delay_fb): how many repeats ring before -60 dB, 7.95 at 56 (the old knob's
 * 0.42 there), twice as many every 14 steps (0.5 at 1 .. 250 at 126); 0 none; 127 held (1: only the tone, the loop's
 * high-pass and its soft clip take it down). Control rate (a knob's turn: fx_derive) */
float fx_delay_fb(int v)
{
    if (v <= 0)
        return 0.0f;
    if (v >= 127)
        return 1.0f;
    return qm_exp2_fine(-9.966f / (7.95f * qm_exp2_fine(((float)v - 56.0f) * (1.0f / 14.0f))));
}
/* the knobs to the effect's numbers (its pt[]: what each means is in the effect's loop). Their exp2s are the fine form:
 * a size scales a reverb's lines and a rate a chorus's comb, which turn its error into every mode's (once a knob moves) */
static void fx_derive(fxslot_t *f)
{
    const uint8_t *k = f->knob;
    float a = k127(k[0]), b = k127(k[1]), c = k127(k[2]), d = k127(k[3]);
    switch (f->type_t) {
    case FXT_CHORUS:
        f->pt[0] = 0.05f * qm_exp2_fine(a * 6.9f);                        /* rate 0.05 .. 6 Hz */
        f->pt[1] = (0.3f + 7.7f * b) * (SR / 1000.0f);                /* depth 0.3 .. 8 ms */
        f->pt[2] = 0.7f * c;                                          /* feedback */
        f->pt[3] = d;                                                 /* width: 0 mono .. 1 opposite */
        break;
    case FXT_DELAY:
        delay_time(f);                                                /* time and fine */
        f->pt[2] = fx_delay_fb(k[2]);                                 /* repeats: the feedback (127: held) */
        f->pt[3] = dl_tone(800.0f * qm_exp2_fine(d * 4.6f));              /* tone: the repeats' low-pass 800 Hz .. 19 kHz */
        f->pt[4] = f->pt[5] = 0.0f;                                   /* wobble, smear: none till fx_extras */
        f->xk[1] = f->xk[2] = 0;
        break;
    case FXT_LOFI: {
        float fs = 500.0f * fm_exp2f(a * 6.46f);   /* lint_qm: a hold's clock (5.2): 500 Hz .. 44.1 kHz */
        float bits = 2.0f + 14.0f * b;
        f->pt[0] = fm_minf(fs / SR, 1.0f);
        f->pt[1] = fm_exp2f(bits - 1.0f);          /* lint_qm: a quantiser's levels (5.2) */
        f->pt[2] = c;                                                 /* smooth: the anti-alias filters */
        f->pt[3] = d * LOFI_SPREAD;                                   /* width: the right's lateness, samples */
        f->pt[4] = onepole_k(fm_minf(0.45f * fs, 19000.0f));
        break;                                                        /* (the levels' inverse is do_lofi's, from q) */
    }
    case FXT_PHASER:
        f->pt[0] = 100.0f * qm_exp2_fine(a * 5.64f);                      /* 100 Hz .. 5 kHz */
        f->pt[1] = 3.0f * b;                                          /* depth, octaves */
        f->pt[2] = 0.03f * qm_exp2_fine(c * 8.06f);                       /* rate 0.03 .. 8 Hz */
        f->pt[3] = 0.9f * d;                                          /* feedback */
        break;
    case FXT_REVERB:
        if (rv_lush(f->mode_t)) {
            const float sz = f->mode_t == RV_LUSH_S ? 0.25f + 0.35f * a : 0.5f + a;   /* size: Dattorro's lengths x0.5
                                                                      * .. x1.5 (lush S: x0.25 .. x0.6) */
            f->pt[0] = sz;
            /* decay: the tail's time, the tank's gain from it and the size (a trip round both halves ~0.715 s x size,
             * the gain met twice: 40 log10(g) = -60 trip / T, T 0.4 .. 19 s); the damping takes more, so measured
             * (an impulse, 60 dB down): 0 0.56 s, 45 0.9 s, 64 ~1.4 s, 100 3.7 s, 127 7.2 s, whatever the size */
            f->pt[1] = qm_exp2_fine(-1.5f * 3.32192809f * 0.715f * sz / (0.4f * qm_exp2_fine(b * 5.6f)));
            f->pt[3] = f->mode_t == RV_SHIMMER ? 0.2f : 0.05f + 0.85f * d;   /* damp: the tank's low-pass, 0.05 open ..
                                                                      * 0.9 (shimmer: light, its knob the octaves) */
            f->rshm = f->mode_t == RV_SHIMMER ? 0.45f * d : 0.0f;
            f->pt[4] = (f->mode_t == RV_LUSH_S ? 0.002f + 0.01f * a : 0.004f + 0.03f * a) * 22050.0f;   /* the pre-delay
                                                                      * grows with the size: 4 .. 34 ms (lush S 2 .. 12) */
        } else if (f->mode_t != RV_PLATE) {                           /* an SPU mode: */
            f->pt[0] = 1.0f + 3.0f * a;                               /* size: the registers x1 .. x4 */
            f->pt[1] = b;                                             /* decay: the wall feedback (spu_derive) */
            f->pt[3] = d;                                             /* damp: vIIR closes */
            f->pt[4] = 0.0f;
        } else {
            f->pt[0] = 0.5f * qm_exp2_fine(a * 1.926f);                /* size: the combs x 0.5 .. 1.9 */
            f->pt[1] = 24.0f * b * b;                                  /* motion, samples of wander */
            f->pt[3] = 0.8f * d;                                          /* damp: the combs' damping */
            f->pt[4] = 0.55f + 0.42f * a;                                 /* the loop's feedback: decay with size */
        }
        /* tone: below the centre a low-pass closes to 800 Hz, above it a high-pass opens to 2 kHz */
        f->pt[2] = c < 0.5f ? onepole_k(20000.0f * qm_exp2_fine(-(0.5f - c) * 9.29f)) : 1.0f;
        f->pt[5] = c > 0.5f ? onepole_k(20.0f * qm_exp2_fine((c - 0.5f) * 13.29f)) : 0.0f;
        break;
    default:
        break;
    }
}

void fx_init(fxslot_t *f, int16_t *dly_l, int16_t *dly_r, int16_t *rv)
{
    uint32_t i;
    uint8_t *z = (uint8_t *)f;
    for (i = 0; i < sizeof *f; i++)
        z[i] = 0;
    f->dl = dly_l;
    f->dr = dly_r;
    f->rv = rv;
    f->cho = dly_l ? dly_l : rv;              /* (one effect runs a slot: the chorus's line is the head of the slot's
                                               * own, as efx.c's slot takes it from the pool: fx_grant) */
    f->dlen = dly_l ? FX_DLY_LEN : 0;
    f->rvn = rv ? FX_RV_LEN : 0;
    f->clen = f->cho ? CHO_N : 0;
    f->bpm = 120.0f;
    f->lpv = 127;
    fx_filt_set(&f->flt, 0, 127);             /* (flat: 20 Hz and 20 kHz) */
    f->dwa = f->dwat = 1.0f;                  /* (full width: the bounce hard left and right) */
    f->xk[0] = 127;
    if (dly_l) zero16(dly_l, FX_DLY_LEN);
    if (dly_r) zero16(dly_r, FX_DLY_LEN);
    if (rv) zero16(rv, FX_RV_LEN);
    if (f->cho) zero16(f->cho, CHO_N);
    for (i = 0; i < 4; i++)
        f->knob[i] = FXT_DEFAULT[FXT_CHORUS][i];
    f->type = f->type_t = FXT_CHORUS;
    f->mode = f->mode_t = RV_PLATE;
    fx_derive(f);
    fx_states(f);
}

void fx_clear(fxslot_t *f)
{
    if (f->cho) zero16(f->cho, f->clen);      /* (only the line the grant gave: a slot's run may be one block, and a
                                               * clear writes nothing past what the slot owns) */
    if (f->dl) zero16(f->dl, f->dlen);
    if (f->dr) zero16(f->dr, f->dlen);
    if (f->rv) zero16(f->rv, f->rvn);
    f->flt.hps = f->flt.lps = 0.0f;
    fx_states(f);
}

void fx_grant(fxslot_t *f, int16_t *mem, int32_t dl, int32_t rvn)
{
    f->cho = mem;                             /* (one effect runs a slot: every line is at the run's head) */
    f->dl = mem;
    f->dr = mem && dl > 0 ? mem + dl : 0;
    f->rv = mem;
    f->dlen = mem ? dl : 0;
    f->rvn = mem ? rvn : 0;
    f->smok = 0;                              /* (a delay's smear room: fx_smear_room, after the grant) */
    f->clen = mem ? (rvn < (int32_t)CHO_N ? rvn : (int32_t)CHO_N) : 0;   /* (the chorus's line is the run's head, and
                                                                         * the run past the states may be shorter) */
}

int fx_has(const fxslot_t *f, int pick)
{
    int type = fx_pick_type(pick);
    if (pick < 0 || pick >= NFXPICK)
        return 0;
    if (type == FXT_REVERB)
        return f->rv != 0;
    if (type == FXT_DELAY)
        return f->dl != 0 && f->dr != 0;
    return 1;
}

void fx_set_keep(fxslot_t *f, int pick, const uint8_t knob[4])
{
    int i, same;
    if (!fx_has(f, pick))
        pick = FXT_CHORUS;
    /* the same effect at the same knobs: pt is already fx_derive's of them (only fx_init and this write the knobs, the
     * type and the mode, both deriving; fx_tempo keeps the delay's time), and the runner hands them over every piece */
    same = f->type_t == fx_pick_type(pick) && f->mode_t == fx_pick_mode(pick);
    for (i = 0; i < 4; i++)
        same &= f->knob[i] == (knob[i] > 127 ? 127 : knob[i]);
    if (same)
        return;
    for (i = 0; i < 4; i++)
        f->knob[i] = knob[i] > 127 ? 127 : knob[i];
    /* another reverb mode while the reverb runs: its line is in use, so the interrupt clears it
     * (fx_states: spu_reset, a slice a block) when it takes the new mode at its next block */
    f->mode_t = (uint8_t)fx_pick_mode(pick);
    f->type_t = (uint8_t)fx_pick_type(pick);
    fx_derive(f);
}

void fx_set(fxslot_t *f, int pick, const uint8_t knob[4])
{
    int type;
    if (!fx_has(f, pick))
        pick = FXT_CHORUS;
    type = fx_pick_type(pick);
    if (type != f->type_t) {                  /* the lines the new effect reads are idle now: clear them */
        if (type == FXT_DELAY) {
            if (f->dl) zero16(f->dl, f->dlen);
            if (f->dr) zero16(f->dr, f->dlen);
        } else if (type == FXT_REVERB) {
            if (f->rv) zero16(f->rv, f->rvn);
        } else if (type == FXT_CHORUS || type == FXT_LOFI) {   /* (the chorus's line and the lofi's are one: the head
                                                                * of the slot's memory, which a delay or a reverb had) */
            if (f->cho && f->type_t != FXT_CHORUS && f->type_t != FXT_LOFI)
                zero16(f->cho, f->clen);
        }
    }
    fx_set_keep(f, pick, knob);
}

void fx_fresh(fxslot_t *f)
{
    if (f->type_t != f->type || f->mode_t != f->mode) {   /* (fx_source's start, now: the same states) */
        f->type = f->type_t;
        f->mode = f->mode_t;
        fx_states(f);
    }
    if (f->type == FXT_REVERB && rv_lush(f->mode))
        f->lu.clear = 0;
}

void fx_tempo(fxslot_t *f, float bpm)
{
    if (bpm > 20.0f && bpm != f->bpm) {
        f->bpm = bpm;
        if (f->type_t == FXT_DELAY)
            delay_time(f);
    }
}

#ifdef PLAT_HOST
int32_t fx_host_delay_target(const fxslot_t *f) { return (int32_t)f->pt[0]; }
#endif

void fx_extras(fxslot_t *f, int wobble, int smear)   /* (their targets each time: fx_derive, a knob's change, puts the
                                                     * delay's at none, and the runner hands these over after it) */
{
    if (f->type_t == FXT_DELAY) {
        const float wo = k127(wobble);
        f->xk[1] = u7(wobble);
        f->xk[2] = u7(smear);
        f->pt[4] = wo * wo * (0.004f * SR);   /* wobble: the drift's depth, 0 .. 4 ms */
        f->pt[5] = 0.7f * k127(smear);        /* smear: the allpasses' gain */
    }
}
void fx_smear_room(fxslot_t *f, int16_t *at, int32_t n)
{
    f->smok = (uint8_t)(f->dr && at == f->dr + f->dlen && n >= FX_SMEAR_ROOM);   /* (right past the right line: the run's
                                                  * layout, efx.c slot_dl) */
}

/* PING WIDTH: the echoes' mid kept, their sides times w (0 centred .. 127 hard left and right), at the same power: an
 * echo on one side (e) gives e (1 + w) / 2 and e (1 - w) / 2, power e^2 (1 + w^2) / 2, so both times sqrt(2 / (1 + w^2)).
 * The pair is a target: the kernel ramps to it a sample at a time (do_delay), so a turn glides its sides */
void fx_width(fxslot_t *f, int w)
{
    float x = k127(w), g = qm_sqrt(2.0f / (1.0f + x * x));
    f->xk[0] = u7(w);
    f->dwat = w >= 127 ? 1.0f : 0.5f * g * (1.0f + x);
    f->dwbt = w >= 127 ? 0.0f : 0.5f * g * (1.0f - x);
}

/* the delay's three extras as the runner hands them over, a piece at a time: their numbers are made again only when a
 * byte moved, or when what they were made for went (fx_derive puts wobble and smear at none, fx_init the width at full,
 * and both write xk so). In: the three bytes 0..127, the effect wanted being the delay */
void fx_delay_page(fxslot_t *f, const uint8_t w[3])
{
    if (w[0] != f->xk[0])
        fx_width(f, w[0]);
    if (w[1] != f->xk[1] || w[2] != f->xk[2])
        fx_extras(f, w[1], w[2]);
}

void fx_filt_coefs(int hp, int lp, float k[2])
{
    k[0] = onepole_k(20.0f * qm_exp2(k127(hp) * 8.64f));            /* the high-pass: 20 Hz .. 8 kHz */
    k[1] = onepole_k(20000.0f * qm_exp2(-(1.0f - k127(lp)) * 8.0f)); /* the low-pass: 78 Hz .. 20 kHz */
}

void fx_filt_set(fx_filt_t *f, int hp, int lp)
{
    float k[2];
    fx_filt_coefs(hp, lp, k);
    f->hpc = k[0];
    f->lpc = k[1];
}

/* (the coefficients are the two bytes' alone, hpv and lpv, which fx_init sets with them: at the same bytes they stand) */
void fx_filter(fxslot_t *f, int hp, int lp)
{
    hp = hp < 0 ? 0 : hp > 127 ? 127 : hp;
    lp = lp < 0 ? 0 : lp > 127 ? 127 : lp;
    if (hp == f->hpv && lp == f->lpv)
        return;
    f->hpv = (uint8_t)hp;
    f->lpv = (uint8_t)lp;
    fx_filt_set(&f->flt, f->hpv, f->lpv);
}

/* ---- the effects: a block of m samples of x[] (the filtered send) into out (added) ---- */
/* lag (fx_process_lag): the send arrives that many samples late; the effects with a line take it back by writing
 * the send that far into the line's past (a slot not read yet: every tap reads further back), so their output is
 * where it would have been, but for the line's rounding: the delay and the chorus add it to the feedback already
 * there (one int16 rounding more, and the delay's soft clip on the sum read back), the plate's combs likewise (a
 * half float's rounding, pl_put) */
static inline int16_t add16(int16_t a, float x)                /* a + x on the int16 line (x in its units) */
{
    float v = (float)a + x * 16384.0f;
    return (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
}
static inline int16_t cho_i16(float v)                         /* (f16's, of a value in the line's units) */
{
    return (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
}
/* the chorus's line read between samples, in the line's units (s16f's 2^-14 left for the caller: a power of two moves
 * through the difference, the product and the sum exactly) */
static inline float cho_blend(const int16_t *b, float p)
{
    const int32_t i0 = (int32_t)p;
    const float a = (float)b[i0 & (CHO_N - 1)];
    return a + (p - (float)i0) * ((float)b[(i0 + 1) & (CHO_N - 1)] - a);
}
/* (the same where neither slot is past the line's end; b1 is b + 1, in a register of its own: two instructions a read) */
static inline float cho_line(const int16_t *b, const int16_t *b1, float p)
{
    const int32_t i0 = (int32_t)p;
    const float a = (float)b[i0];
    return a + (p - (float)i0) * ((float)b1[i0] - a);
}
/* The chorus's piece a stage at a time: the line read at the two taps, each side's wet high-passed into the output, the
 * line written. The feedback goes through the line, whose nearest read is 7 ms back (the centre's 15 less the depth's 8):
 * further than a send's lag and a piece, so no read is of a slot the piece writes. The wet stays in the line's units until
 * it is added into the output */
#define CHO_CENTRE (15.0f * (SR / 1000.0f))
_Static_assert((15 - 8) * 44 > 256 + SUB + 2, "the chorus's nearest tap is behind all a piece writes");

/* a settled tap: its offset of a sample from w (the slot after the one the first sample writes), step a sample (under a
 * quarter). In runs with no wrap in them, of w or of a read, but for the sample or two at the line's end */
static __attribute__((noinline)) void cho_read(const int16_t *b, const int16_t *b1, int32_t w, float of,
                                               float step, float *restrict v, int n)
{
    while (n > 0) {
        float fw = (float)w;
        const float p = fw - of, up = p < 0.0f ? (float)CHO_N : 0.0f;
        int k = n < CHO_N - w ? n : CHO_N - w, i, j;
        if (p < 0.0f) {                       /* (read before the line's end: the samples till it, at 1 1/4 a sample) */
            const int room = (int)((-0.25f - p) * 0.75f);
            if (room < 1) {
                *v++ = cho_blend(b, p + up);
                of += step;
                w = (w + 1) & (CHO_N - 1);
                n--;
                continue;
            }
            k = k < room ? k : room;
        }
        for (i = k; i >= 4; i -= 4)           /* (four a turn) */
            for (j = 0; j < 4; j++) {
                *v++ = cho_line(b, b1, fw - of + up);
                fw += 1.0f, of += step;
            }
        for (; i > 0; i--) {
            *v++ = cho_line(b, b1, fw - of + up);
            fw += 1.0f, of += step;
        }
        n -= k;
        w = (w + k) & (CHO_N - 1);
    }
}
/* a side's wet (v) without its lows (~200 Hz), into the output; h the lows */
static __attribute__((noinline)) void cho_wet(float *restrict h, const float *restrict v, float *restrict o, int m)
{
    const float hpk = 0.028f, out = 0.85f * (1.0f / 16384.0f);
    float l = *h * 16384.0f;
    int i, j;
    for (i = m; i >= 4; i -= 4)
        for (j = 0; j < 4; j++, v++, o++) {
            l += (*v - l) * hpk;
            *o += (*v - l) * out;
        }
    for (; i > 0; i--, v++, o++) {
        l += (*v - l) * hpk;
        *o += (*v - l) * out;
    }
    *h = fm_flush(l * (1.0f / 16384.0f));
}
/* the line written from w: the send and the left tap's sample before (v) fed back, fc's glide dfb a sample. A send a
 * block late goes lag samples into the line's past, on the feedback already there (0.7 of the line at the most: under
 * f16's ends) */
static __attribute__((noinline)) void cho_write(int16_t *restrict b, int32_t w, const float *restrict x,
                                                const float *restrict v, float fc, float dfb, int m, int lag)
{
    int i, j;
    if (!lag) {
        for (i = m; i >= 4; i -= 4)
            for (j = 0; j < 4; j++) {
                fc += dfb;
                b[w] = cho_i16(*x++ * 16384.0f + *v++ * fc);
                w = (w + 1) & (CHO_N - 1);
            }
        for (; i > 0; i--) {
            fc += dfb;
            b[w] = cho_i16(*x++ * 16384.0f + *v++ * fc);
            w = (w + 1) & (CHO_N - 1);
        }
        return;
    }
    for (i = m; i >= 4; i -= 4)
        for (j = 0; j < 4; j++) {
            fc += dfb;
            b[w] = (int16_t)(*v++ * fc);
            w = (w + 1) & (CHO_N - 1);
        }
    for (; i > 0; i--) {
        fc += dfb;
        b[w] = (int16_t)(*v++ * fc);
        w = (w + 1) & (CHO_N - 1);
    }
    w = (w - m - lag) & (CHO_N - 1);
    for (i = m; i >= 4; i -= 4)
        for (j = 0; j < 4; j++) {
            b[w] = add16(b[w], *x++);
            w = (w + 1) & (CHO_N - 1);
        }
    for (; i > 0; i--) {
        b[w] = add16(b[w], *x++);
        w = (w + 1) & (CHO_N - 1);
    }
}
static float cho_slew, cho_a32;               /* 1 - e^(-1 / 70 ms), and (1 - it)^32: constants, worked out at the first
                                               * block; both cores may write them, the same bits */
/* The modulation a piece at a time (up to 32 samples, 0.73 ms): the JP's stepped triangle's step at the piece's start
 * phase, and the two one-pole slews (70 ms) taken across the piece in closed form with that step held -- e1 = s1 - st and
 * e2 = s2 - st fall as e1 a^n and (e2 + n (1 - a) e1) a^n, a = 1 - slew -- the taps' offset a straight line between the
 * piece's ends. Against the sample-by-sample slews: a step lands up to a piece late, and the offset's curve across a
 * piece is a chord of a 70 ms exponential (hundredths of a sample). Not bit-identical: dsp_hash's chorus cases were saved
 * again, and an ear check */
/* rest: x is zeros. Once the line is all zeros too and the lows are gone, only its times move on (its wet is nothing, and
 * it writes what the line holds) */
__attribute__((noinline)) static void do_chorus(fxslot_t *f, const float *x, float *ol, float *orr, int m, int lag,
                                                int rest)
{
    const float inc = f->pc[0] / SR, range = f->pc[1], fb = f->pc[2], side = 1.0f - 2.0f * f->pc[3];
    float rg = f->crg, sd = f->csd, fc = f->cfb;   /* (the depth, the side and the feedback: gliding, a sample at a time) */
    float erg, esd, efb, drg, dsd, dfb, ph = f->cph, s1 = f->cs1, s2 = f->cs2, st, an, e1, s1n, s2n, mod, dmod;
    float vl[SUB + 1], vr[SUB];
    const int32_t w = f->cw;
    int i;
    if (cho_slew == 0.0f) {
        cho_slew = qm_coef_time(0.070f, SR);
        for (i = 0, an = 1.0f; i < SUB; i++)
            an *= 1.0f - cho_slew;
        cho_a32 = an;
    }
    if (m == SUB)
        an = cho_a32;
    else
        for (i = 0, an = 1.0f; i < m; i++)
            an *= 1.0f - cho_slew;
    st = fm_floorf((2.0f * fm_fabsf(2.0f * ph - 1.0f) - 1.0f) * 4.0f + 0.5f) * 0.25f;   /* the JP's stepped triangle */
    e1 = s1 - st;
    s1n = st + e1 * an;
    s2n = st + (s2 - st + (float)m * cho_slew * e1) * an;
    dmod = (s2n - s2) / (float)m;
    mod = s2 + dmod;                          /* (the first sample's: the slew updated once) */
    ph += inc * (float)m;
    while (ph >= 1.0f)
        ph -= 1.0f;
    f->cph = ph, f->cs1 = s1n, f->cs2 = s2n;
    if (rg == 0.0f)                           /* (fresh: at its numbers, the glides are for turns; the depth is never 0) */
        rg = range, sd = side, fc = fb;
    erg = ramp_to(rg, range, m), esd = ramp_to(sd, side, m), efb = ramp_to(fc, fb, m);
    f->cw = (w + m) & (CHO_N - 1);
    f->crg = erg, f->csd = esd, f->cfb = efb;
    if (rest && f->cstill >= CHO_N && f->chl == 0.0f && f->chr == 0.0f && f->cfz == 0.0f)
        return;
    drg = (erg - rg) / (float)m, dsd = (esd - sd) / (float)m, dfb = (efb - fc) / (float)m;
    vl[0] = f->cfz * 16384.0f;                /* (the left tap's last: the first sample's feedback) */
    if (drg != 0.0f || dsd != 0.0f || dfb != 0.0f) {   /* (a turn: rare, both taps in one loop) */
        for (i = 0; i < m; i++) {
            const float fw = (float)((w + 1 + i) & (CHO_N - 1));
            float pl, pr;
            rg += drg, sd += dsd;
            pl = fw - (CHO_CENTRE + mod * rg);
            pr = fw - (CHO_CENTRE + mod * rg * sd);
            mod += dmod;
            vl[1 + i] = cho_blend(f->cho, pl < 0.0f ? pl + CHO_N : pl);
            vr[i] = cho_blend(f->cho, pr < 0.0f ? pr + CHO_N : pr);
        }
    } else {
        const int32_t r = (w + 1) & (CHO_N - 1);
        cho_read(f->cho, f->cho + 1, r, CHO_CENTRE + mod * rg, dmod * rg, vl + 1, m);
        cho_read(f->cho, f->cho + 1, r, CHO_CENTRE + mod * rg * sd, dmod * rg * sd, vr, m);
    }
    cho_wet(&f->chl, vl + 1, ol, m);
    cho_wet(&f->chr, vr, orr, m);
    cho_write(f->cho, w, x, vl, fc, dfb, m, lag);
    f->cfz = vl[m] * (1.0f / 16384.0f);
    for (i = 0; i < m && rest; i++)
        rest = !f->cho[(w + i) & (CHO_N - 1)];
    f->cstill = !rest ? 0 : f->cstill < CHO_N ? f->cstill + m : f->cstill;
}

/* to 22.05 kHz and back: a 15-tap half-band (Kaiser 4), flat to ~8 kHz, -24 dB at 14 kHz, -49 at 16; the side taps' (at
 * 1, 3, 5, 7 from the centre; the centre 0.5). The delay's line and lush's tank at half rate took a pair's mean in and
 * went back by a line between two: the top octave folded down and their images stayed up top (grit; LOOM 1b7661f0) */
static const float HB15[4] = {0.30702026f, -0.07621037f, 0.02338980f, -0.00402058f};

/* the send to 22.05 kHz: a slot from every second frame of a piece of m (h->zs, after its past), n of them, by the last 15
 * frames; ph 1: the piece starts at a pair's second. Then the past moves up */
static __attribute__((noinline)) void hb_down(hb_t *h, float *restrict xi, int m, int n, int ph)
{
    const float *restrict z = h->zs + HB_ZN + 1 - ph - 7;
    int k;
    for (k = 0; k < n; k++, z += 2)
        xi[k] = 0.5f * z[0] + HB15[0] * (z[-1] + z[1]) + HB15[1] * (z[-3] + z[3]) + HB15[2] * (z[-5] + z[5]) +
                HB15[3] * (z[-7] + z[7]);
    for (k = 0; k < HB_ZN; k++)
        h->zs[k] = h->zs[m + k];
}
/* side c's n slots back to 44.1 kHz: a slot's two frames from the last 8, through HB15's other phase -- between the 5th and
 * the 4th newest, then the 4th newest itself (LOOM d9c9ca4b's dl_interp); w[0] the frame before them, the last slot's
 * second. Then the past moves up */
static __attribute__((noinline)) void hb_up(hb_t *h, int c, float *restrict w, int n)
{
    float *const past = h->u[c];
    const float *restrict u = past + HB_UN - 3;
    int k;
    *w++ = u[-1];
    for (k = 0; k < n; k++, u++, w += 2) {   /* (the filter's gain of 2 in its taps) */
        w[0] = 2.0f * HB15[0] * (u[0] + u[-1]) + 2.0f * HB15[1] * (u[1] + u[-2]) + 2.0f * HB15[2] * (u[2] + u[-3]) +
               2.0f * HB15[3] * (u[3] + u[-4]);
        w[1] = u[0];
    }
    for (k = 0; k < HB_UN; k++)
        past[k] = past[n + k];
}

/* the delay, all of it at half rate (22.05 kHz, a slot a pair of frames; LOOM d9c9ca4b, issue 96: 1b7661f0's full-rate
 * read and its 10 kHz low-pass cost half again): the send to 22.05 kHz through HB15, then a slot's read, the tone (the
 * repeats darkened: dl_tone's bilinear one-pole), the loop's high-pass, the feedback, the slot written; what was read
 * back to 44.1 kHz through HB15's other phase (hb_up: the first frame of a pair given at once, the second for the
 * next). The send goes into the line's past by DL_EARLY frames (the two filters' delay) and the lag, so the first
 * echo keeps its time; the loop's own trips are the time exactly (dl_time: an even count of frames) */
#define DL_EARLY 14                           /* (frames: the decimator's 7, the interpolator's 7) */
#define DL_HK 0.0114f                         /* the loop's high-pass, a slot's share: 40 Hz (LOOM eb136ead) */
#define DL_WARP 0.5f                          /* the time's slew, at most a sample in two (upstream's do_delay; a slot's
                                              * step twice it): a turn warps its repeats half again up or down at the
                                              * most, and a full range takes the line's own time to arrive. Unbounded,
                                              * the chase dragged the read 26 samples a sample on the 1.01 s line: +16 dB
                                              * a step. Zero at rest (dcur is the target: a settled delay is untouched) */
/* the time's chase a step: k of the way to the target, at most lim, and onto it once under half a frame away. Without
 * the snap the step rounds to nothing about 0.3 frames short (a float's ulp at 11,000 frames over k), so after a turn the
 * read sat between two slots for good, the repeats a little duller each pass (-3 dB at 10 kHz at 0.15 of a slot) and
 * dl_on_slot's one read never taken (tempo 120 -> 117: 11,307.70 against 11,308). The snap moves the read a quarter
 * slot at most, once */
#define DL_CHASE 0.0016f                      /* (dl_roam's share of the way, a slot) */
static inline float dl_chase(float d, float t, float k, float lim)
{
    return fm_fabsf(t - d) < 0.5f ? t : d + fm_clampf((t - d) * k, -lim, lim);
}
/* a sample in the line's steps (DL_FS to 1: a power of two, so the loop's sums and products are the same to the bit) past
 * full scale into a delay's line, softly back (rare: out of line, so the loops carry a compare) */
#define DL_FS 16384.0f
static __attribute__((noinline)) float dl_tanh(float x) { return qm_tanh(x * (1.0f / DL_FS)) * DL_FS; }
static inline float dl_clip(float x) { return __builtin_expect(fm_fabsf(x) > DL_FS, 0) ? dl_tanh(x) : x; }
/* a delay asleep (silent in, an empty line): time moves on, nothing to read, the time and the width gliding on */
static __attribute__((noinline)) void delay_sleep(fxslot_t *f, int m, float target, float ea, float eb)
{
    const float dcur = f->dcur;
    const int32_t w = f->dw + ((f->dph + m) >> 1);
    f->dph = (f->dph + m) & 1;
    f->dw = w % f->dlen;
    for (int k = 0; k < HB_ZN; k++)           /* (the filters' frames: silence too) */
        f->dx.hb.zs[k] = 0.0f;
    for (int k = 0; k < HB_UN; k++)
        f->dx.hb.u[0][k] = f->dx.hb.u[1][k] = 0.0f;
    f->dcur = dl_chase(dcur, target, qm_coef(0.0008f * (float)m), DL_WARP * (float)m);
    f->dwa = ea;
    f->dwb = eb;
}
/* the read's place back, hd slots, when it is a whole count (the time settled on an even count of frames: dl_time),
 * else -1. There dl_sway's blend is a + (c - a) 0: a, to the bit (a zero product's sign is lost in the sum), so one read
 * a side gives the same sample */
static inline int32_t dl_on_slot(float hd) { return hd == (float)(int32_t)hd ? (int32_t)hd : -1; }
/* The delay's piece a stage at a time, each a small loop over its slots (n of them, SUB / 2 at most), so an extra at rest
 * is a stage not run and none is written twice: the send down, the lines read, the tone and the high-pass (from here in
 * the line's steps), smear's allpasses, the repeats and the send written, the way back up. The samples are the ones a slot
 * worked whole gives */
static inline int32_t dl_next(int32_t p, int32_t len) { return p + 1 >= len ? 0 : p + 1; }

/* the lines read r slots on from their start, the time settled on a slot */
static void dl_read(const fxslot_t *f, int32_t r, float *restrict tl, float *restrict tr, int n)
{
    const int16_t *const dl = f->dl, *const dr = f->dr;
    const int32_t len = f->dlen;
    int k;
    for (k = 0; k < n; k++) {
        tl[k] = s16f(dl[r]);
        tr[k] = s16f(dr[r]);
        r = dl_next(r, len);
    }
}
/* side c's line read between slots, wobble moving its read from r[] by its offset (*ws) as it glides to wt -- kept on the
 * line whatever its room: a delay whose run has no FX_WOB_N past the time reads its newest samples at the extremes, never
 * past the run */
static __attribute__((noinline)) void dl_sway(const int16_t *b, int32_t len, const float *restrict r, float *ws, float wt,
                                              float *restrict t, int n)
{
    const float lenf = (float)len;
    float o = *ws;
    int k;
    for (k = 0; k < n; k++) {
        float p, a;
        int32_t i, j;
        o += 0.004f * (wt - o);
        p = r[k] - 0.5f * o;
        if (p < 0.0f) p += lenf;
        if (p >= lenf) p -= lenf;
        i = (int32_t)p;
        j = i + 1 >= len ? 0 : i + 1;
        a = (float)b[i];                      /* (2^-14 once, on the blend: a power of two, exact) */
        t[k] = (a + ((float)b[j] - a) * (p - (float)i)) * (1.0f / DL_FS);
    }
    *ws = o;
}
/* the lines read between slots from the write's place w: the time on its way to target, then a side at a time */
static __attribute__((noinline)) void dl_roam(fxslot_t *f, int32_t w, float target, float wtl, float wtr,
                                              float *restrict tl, float *restrict tr, int n)
{
    const int32_t len = f->dlen;
    float dcur = f->dcur, r[SUB / 2];
    int k;
    for (k = 0; k < n; k++) {
        if (dcur != target)
            dcur = dl_chase(dcur, target, DL_CHASE, 2.0f * DL_WARP);
        r[k] = (float)w - 0.5f * dcur;
        if (r[k] < 0.0f) r[k] += (float)len;
        w = dl_next(w, len);
    }
    f->dcur = dcur;
    dl_sway(f->dl, len, r, &f->dx.wsl, wtl, tl, n);
    dl_sway(f->dr, len, r, &f->dx.wsr, wtr, tr, n);
}
/* side c's tone (the repeats darken) and the loop's high-pass (held repeats pile up no low end), into the line's steps */
static __attribute__((noinline)) void dl_dark(fxslot_t *f, int c, const float *restrict t, float *restrict o, int n)
{
    const float ta = 1.0f - 2.0f * f->pc[3], tb = f->pc[3] * DL_FS;
    float x = f->dx.tx[c], l = f->dlp[c] * DL_FS, h = f->dhp[c] * DL_FS;
    int k;
    for (k = 0; k < n; k++) {
        l = tb * (t[k] + x) + ta * l;
        x = t[k];
        h += DL_HK * (l - h);
        o[k] = l - h;
    }
    f->dx.tx[c] = x, f->dlp[c] = fm_flush(l * (1.0f / DL_FS)), f->dhp[c] = fm_flush(h * (1.0f / DL_FS));
}
/* smear (LOOM eb136ead, 1cd50e75, bf25705c, 1f4220d1, at half rate as d9c9ca4b): two allpasses a side on the repeats, in
 * the room past the two lines (fx_smear_room), 8.6 + 2.9 ms (L) and 9.1 + 3.1 ms (R), their lengths in slots; while it
 * is on the time is read that much (their mean) sooner and the send waits as long (a line after them), so the first
 * repeat (no allpasses yet) and every one after stay on the beat */
static const int16_t SAP_AT[4] = {0, 190, 254, 454}, SAP_LEN[4] = {190, 64, 200, 68};
#define SAP_COMP 522.0f                          /* (frames) */
#define SAP_IN 522                               /* (the send's wait: after the allpasses, SAP_WAIT slots long) */
#define SAP_WAIT 261
_Static_assert(SAP_IN + SAP_WAIT <= FX_SMEAR_ROOM, "fx.h FX_SMEAR_ROOM: smear's lines");
/* a side's two allpasses (j and j + 1 of the four) on the piece, in place */
static __attribute__((noinline)) void dl_smear(fxslot_t *f, int j, float g, float *s, int n)
{
    int16_t *const b = f->dr + f->dlen + SAP_AT[j], *const mid = b + SAP_LEN[j], *const end = mid + SAP_LEN[j + 1];
    int16_t *q0 = b + f->dx.sap[j], *q1 = mid + f->dx.sap[j + 1];
    int k;
    for (k = 0; k < n; k++) {
        float d = (float)*q0, w = dl_clip(s[k] + g * d);
        *q0 = (int16_t)w;                     /* (clipped: under f16's ends) */
        q0 = q0 + 1 == mid ? b : q0 + 1;
        w = d - g * w;
        d = (float)*q1;
        w = dl_clip(w + g * d);
        *q1 = (int16_t)w;
        q1 = q1 + 1 == end ? mid : q1 + 1;
        s[k] = d - g * w;
    }
    f->dx.sap[j] = (int16_t)(q0 - b);
    f->dx.sap[j + 1] = (int16_t)(q1 - mid);
}
#define SAP_LONG 200                             /* (the longest of SAP_LEN: this many slots of nothing, and all four are empty) */
/* whether the n slots the allpasses last took are all nothing: from the end, so a sounding one costs a look */
static __attribute__((noinline)) int dl_sap_still(const fxslot_t *f, int n)
{
    const int16_t *const b = f->dr + f->dlen;
    int j, k;
    for (j = 0; j < 4; j++) {
        int32_t q = f->dx.sap[j];
        for (k = 0; k < n; k++) {
            q = q > 0 ? q - 1 : SAP_LEN[j] - 1;
            if (b[SAP_AT[j] + q])
                return 0;
        }
    }
    return 1;
}
/* the send's wait: xi through the line past the allpasses -> 1 + the last slot with something put in, 0 none */
static int dl_wait(fxslot_t *f, float *xi, int n)
{
    int16_t *const b = f->dr + f->dlen + SAP_IN, *const end = b + SAP_WAIT, *q = b + f->dx.sap[4];
    int k, last = 0;
    for (k = 0; k < n; k++) {
        const float v = (float)*q;
        if (xi[k] != 0.0f)
            last = k + 1;
        *q = f16(xi[k]);
        q = q + 1 == end ? b : q + 1;
        xi[k] = v;
    }
    f->dx.sap[4] = (int16_t)(q - b);
    return last;
}
/* the slots from w written: the repeats ping-pong (the right into the left, the left into the right), then the send (g to
 * the line's steps) into the left's past, back slots behind (not read yet: the time is longer) */
static __attribute__((noinline)) void dl_write(fxslot_t *f, int32_t w, const float *restrict fl, const float *restrict fr,
                                               const float *restrict xi, float g, int32_t back, int n)
{
    int16_t *const dl = f->dl, *const dr = f->dr;
    const int32_t len = f->dlen;
    const float fb = f->pc[2];
    int32_t p = w - back < 0 ? w - back + len : w - back;
    int k;
    for (k = 0; k < n; k++) {
        dl[w] = (int16_t)dl_clip(fr[k] * fb);
        dr[w] = (int16_t)dl_clip(fl[k] * fb);
        w = dl_next(w, len);
    }
    for (k = 0; k < n; k++) {
        if (xi[k] != 0.0f)
            dl[p] = (int16_t)dl_clip((float)dl[p] + xi[k] * g);
        p = dl_next(p, len);
    }
}
/* the slots at the piece's end with nothing written and nothing sent, n the most (w the next to write; x the frames from
 * the first slot's): looked for from the end, so a sounding delay costs a look */
static int dl_still(const fxslot_t *f, int32_t w, const float *x, const float *xi, int n)
{
    int k;
    for (k = n; k > 0; k--) {
        w = w > 0 ? w - 1 : f->dlen - 1;
        if (f->dl[w] || f->dr[w] || xi[k - 1] != 0.0f || x[2 * (k - 1)] != 0.0f)
            break;
    }
    return n - k;
}
/* wobble: a 0.31 Hz sine and a drift (noise, low-passed at ~0.5 Hz: about 0.5 of the sine), each side's (the right a
 * quarter turn on): where the piece's reads glide to */
static __attribute__((noinline)) void dl_wander(dlx_t *z, float wob, int m, float *wtl, float *wtr)
{
    uint32_t r = z->wrnd ? z->wrnd : 0x9E3779B9u;
    float ql, qr, sl, cl;
    r = r * 1664525u + 1013904223u;
    ql = (float)(int32_t)r * (1.0f / 2147483648.0f);
    r = r * 1664525u + 1013904223u;
    qr = (float)(int32_t)r * (1.0f / 2147483648.0f);
    z->wrnd = r;
    z->wdl += 0.0023f * (float)m / SUB * (ql * 25.0f - z->wdl);
    z->wdr += 0.0023f * (float)m / SUB * (qr * 25.0f - z->wdr);
    z->wph += 0.31f * (float)m / SR;
    if (z->wph >= 1.0f) z->wph -= 1.0f;
    qm_sincos_turns(z->wph, &sl, &cl);
    *wtl = wob * 0.6f * (sl + 0.6f * z->wdl);
    *wtr = wob * 0.6f * (cl + 0.6f * z->wdr);
}
/* the offsets' end of a piece: back home (under a thousandth of a sample) at rest, the depth's glide down too */
static inline void dl_home(fxslot_t *f, float wob)
{
    dlx_t *z = &f->dx;
    if (wob <= 0.0f && fm_fabsf(z->wsl) < 1e-3f && fm_fabsf(z->wsr) < 1e-3f)
        z->wsl = z->wsr = 0.0f;
    if (f->pt[4] <= 0.0f && f->pc[4] < 1e-3f)
        f->pc[4] = 0.0f;
    z->wsl = fm_flush(z->wsl);
    z->wsr = fm_flush(z->wsr);
}
/* a delay under wobble whose lines and filters hold nothing, and nothing sent: what it reads, writes and gives is all 0
 * wherever its reads sway, so only the sway, the write's place and the width move on, as the whole piece moves them
 * (before, a wobble that had started kept the delay awake for good) */
static int dl_hollow(const fxslot_t *f, float smear, float target)
{
    const dlx_t *z = &f->dx;
    return f->dquiet >= 2 * f->dlen && f->dlen > SAP_WAIT &&
           (f->dcur == target || dl_chase(f->dcur, target, DL_CHASE, 2.0f * DL_WARP) == f->dcur) &&   /* (arrived, or its step
                                              * rounds to nothing: past some 25,000 frames, a frame or so short) */
           (smear <= 0.0f || z->sapq >= SAP_LONG) &&
           f->dlp[0] == 0.0f && f->dlp[1] == 0.0f && f->dhp[0] == 0.0f && f->dhp[1] == 0.0f && z->tx[0] == 0.0f &&
           z->tx[1] == 0.0f;
}
/* such a piece: 1, or 0 with nothing done. Apart from do_delay, whose own lines a sounding piece fetches */
static __attribute__((noinline)) int delay_sways(fxslot_t *f, int m, float wob, float wtl, float wtr, float smear, float target,
                                                 float ea, float eb)
{
    dlx_t *z = &f->dx;
    const int n = (f->dph + m) >> 1;
    const int32_t w = f->dw + n;
    float a = z->wsl, b = z->wsr;
    int k;
    if (!FX_RESTS(dl_hollow(f, smear, target)))
        return 0;
#ifdef PLAT_HOST
    fx_host_sways++;
#endif
    for (k = 0; k < n; k++) {                 /* (dl_sway's) */
        a += 0.004f * (wtl - a);
        b += 0.004f * (wtr - b);
    }
    z->wsl = a, z->wsr = b;
    if (smear <= 0.0f)
        z->sapq = 0;                          /* (its allpasses not run: do_delay's end) */
    for (k = 0; k < 5 && smear > 0.0f; k++) {
        const int len = k < 4 ? SAP_LEN[k] : SAP_WAIT, p = z->sap[k] + n;
        z->sap[k] = (int16_t)(p >= len ? p - len : p);
    }
    f->dw = w >= f->dlen ? w - f->dlen : w;
    f->dph = (f->dph + m) & 1;
    f->dwa = ea;
    f->dwb = eb;
    dl_home(f, wob);
    return 1;
}
static __attribute__((noinline)) void do_delay(fxslot_t *f, const float *x, float *ol, float *orr, int m, int any,
                                               int lag)
{
    const float smear = f->smok && f->pt[5] > 0.0f ? f->pc[5] : 0.0f, wob = f->pc[4];
    const float target = dl_time(f, f->pt[0] - (smear > 0.0f ? SAP_COMP : 0.0f));
    const int32_t len = f->dlen, back = (lag + DL_EARLY + 1) >> 1;   /* (the send's place behind the write, slots) */
    const float ea = ramp_to(f->dwa, f->dwat, m), eb = ramp_to(f->dwb, f->dwbt, m);   /* (PING WIDTH gliding) */
    const int ph = f->dph, n = (ph + m) >> 1;     /* (the pair's second frame closes a slot) */
    dlx_t *z = &f->dx;
    float xi[SUB / 2], fl[SUB / 2], fr[SUB / 2], wl[SUB + 2], wr[SUB + 2], wtl = 0.0f, wtr = 0.0f;
    int i, k, step, sent = 0;
    int moving = z->wsl != 0.0f || z->wsr != 0.0f;
    if (!any && f->dquiet >= 2 * len && !moving) {   /* silent in, an empty line: time moves on, nothing to read */
        delay_sleep(f, m, target, ea, eb);
        if (f->pt[4] <= 0.0f && f->pc[4] < 1e-3f)
            f->pc[4] = 0.0f;                  /* (wobble gone: at rest) */
        return;
    }
    if (wob > 0.0f || moving) {
        dl_wander(z, wob, m, &wtl, &wtr);
        moving |= wtl != 0.0f || wtr != 0.0f;
    }
    if (!any && f->dquiet >= 2 * len && delay_sways(f, m, wob, wtl, wtr, smear, target, ea, eb))
        return;
    for (i = 0; i < m; i++)
        z->hb.zs[HB_ZN + i] = x[i];
    hb_down(&z->hb, xi, m, n, ph);
    if (smear > 0.0f)                         /* (the send waits as long as the allpasses take) */
        sent = dl_wait(f, xi, n);
    {   /* all the slots in one step while no read of theirs is of a slot they write: behind the send's place by more
         * than the piece, and not round the line to its newest (a slot's room under wobble: a small far rounds away).
         * Else a slot at a time, as a very short time asks */
        const float far = 0.5f * fm_maxf(fm_maxf(fm_fabsf(z->wsl), fm_fabsf(z->wsr)), fm_maxf(fm_fabsf(wtl), fm_fabsf(wtr)));
        step = 0.5f * fm_minf(f->dcur, target) - far > (float)(back + SUB / 2 + 2) &&
               0.5f * fm_maxf(f->dcur, target) + far <= (float)(far > 0.0f ? len - 1 : len) ? SUB / 2 : 1;
    }
    for (k = 0; k < n; k += step) {
        const int c = step < n - k ? step : n - k;
        float *const tl = z->hb.u[0] + HB_UN + k, *const tr = z->hb.u[1] + HB_UN + k;
        const int32_t w = f->dw, hs = f->dcur == target && !moving ? dl_on_slot(0.5f * target) : -1;
        if (hs >= 0)
            dl_read(f, w - hs < 0 ? w - hs + len : w - hs, tl, tr, c);
        else
            dl_roam(f, w, target, wtl, wtr, tl, tr, c);
        dl_dark(f, 0, tl, fl, c);
        dl_dark(f, 1, tr, fr, c);
        if (smear > 0.0f)
            for (i = 0; i < 4; i += 2)        /* (the right's two, then the left's) */
                dl_smear(f, i, smear, i ? fl : fr, c);
        dl_write(f, w, fl, fr, xi + k, smear > 0.0f ? 1.0f : DL_FS, back, c);   /* (out of its wait, the send is in the
                                                                                 * line's steps) */
        f->dw = w + c >= len ? w + c - len : w + c;
    }
    i = dl_still(f, f->dw, x + 1 - ph, xi, n);
    f->dquiet = sent > n - i ? 2 * (n - sent + 1) - 2 * (int32_t)SAP_COMP   /* (a send still waiting: the line not quiet
                                                                             * till it is in) */
              : i == n ? f->dquiet + 2 * n : 2 * i;
    z->sapq = smear <= 0.0f || i < n || !dl_sap_still(f, n) ? 0 : z->sapq < SAP_LONG ? (int16_t)(z->sapq + n) : z->sapq;
    hb_up(&z->hb, 0, wl, n);
    hb_up(&z->hb, 1, wr, n);
    /* full width at rest (the default, 127): a side's wa tl + wb tr is tl + (+-0) -- tl itself, or a zero whose sign the
     * add into the output (+0 or a sample: the runner clears it, the kernel adds) loses. The same samples, without the
     * products and the ramp */
    if (f->dwa == 1.0f && f->dwb == 0.0f && ea == 1.0f && eb == 0.0f) {
        for (i = 0; i < m; i++) {
            ol[i] += wl[ph + i];
            orr[i] += wr[ph + i];
        }
    } else {
        const float da = (ea - f->dwa) / (float)m, db = (eb - f->dwb) / (float)m;
        float wa = f->dwa, wb = f->dwb;
        for (i = 0; i < m; i++) {
            wa += da;
            wb += db;
            ol[i] += wa * wl[ph + i] + wb * wr[ph + i];
            orr[i] += wa * wr[ph + i] + wb * wl[ph + i];
        }
    }
    f->dph = (ph + m) & 1;
    f->dwa = ea;
    f->dwb = eb;
    dl_home(f, wob);
}
#ifdef PLAT_HOST
HOST_INSTR uint32_t fx_host_sways;
void fx_host_delay_count(fxslot_t *f) { if (f->type == FXT_DELAY && f->dquiet > 2 * f->dlen) f->dquiet = 2 * f->dlen; }
int fx_host_delay_x(const fxslot_t *f)
{
    return f->type == FXT_DELAY && (f->pt[4] > 0.0f || f->pc[4] > 0.0f || f->dx.wsl != 0.0f || f->dx.wsr != 0.0f ||
                                    (f->smok && f->pt[5] > 0.0f) || f->dquiet < 0);
}
#endif

/* rest: x is zeros. With its hold and its filters at nothing it writes zeros, and once the line holds nothing else (the
 * right's lateness reads it) only its clock and its wow move on */
static __attribute__((noinline)) void do_lofi(fxslot_t *f, const float *x, float *ol, float *orr, int m, int rest)
{
    /* the quantiser's step and its inverse from one number: glided apart (q from pc[1], iq from a pc[5] of its own) a
     * bits turn moved them at different speeds and the output exploded -- q 30475 with iq 0.035 stepped the gain 1000x
     * (upstream's own note: "the two glided apart stepped the gain 4000x") */
    const float q = f->pc[1], iq = 1.0f / q, qual = f->pc[2], aak = f->pt[4], step = f->pc[0];
    float ph = f->lph, hold = f->lhold, in1 = f->lin1, out1 = f->lout1, late, y[SUB];
    const int32_t w = f->cw;
    int i;
    f->lwph += 0.3f * (float)m / SR;          /* the spread wanders: a 0.3 Hz wow of the right's lateness */
    if (f->lwph >= 1.0f)
        f->lwph -= 1.0f;
    if (!rest || hold != 0.0f || in1 != 0.0f || out1 != 0.0f) {
        f->cstill = 0;
    } else if (f->cstill < CHO_N) {
        f->cstill += m;
    } else {
        for (i = 0; i < m; i++) {
            ph += step;
            if (ph >= 1.0f)
                ph -= 1.0f;
        }
        f->lph = ph;
        f->cw = (w + m) & (CHO_N - 1);
        return;
    }
    late = f->pc[3] * (1.0f + 0.04f * qm_sin_turns(f->lwph));
    for (i = 0; i < m; i++) {
        float xf;
        in1 += aak * (x[i] - in1);
        xf = x[i] + qual * (in1 - x[i]);      /* smooth: how much is band-limited before the hold */
        ph += step;
        if (ph >= 1.0f) {
            ph -= 1.0f;
            hold = fm_floorf(xf * q + 0.5f) * iq;
        }
        out1 += aak * (hold - out1);
        y[i] = hold + qual * (out1 - hold);
    }
    f->lph = ph; f->lhold = hold; f->lin1 = fm_flush(in1); f->lout1 = fm_flush(out1);
    for (i = 0; i < m; i++) {
        ol[i] += y[i];
        f->cho[(w + i) & (CHO_N - 1)] = f16(y[i]);
    }
    f->cw = (w + m) & (CHO_N - 1);
    if (late < 1.0f) {
        for (i = 0; i < m; i++)
            orr[i] += y[i];
    } else {                                  /* the right side reads the left back, late (never a slot not written) */
        cho_read(f->cho, f->cho + 1, w, late, 0.0f, y, m);
        for (i = 0; i < m; i++)
            orr[i] += y[i] * (1.0f / 16384.0f);
    }
}

static inline float ap_coef(float hz)
{
    return qm_ap_k(fm_clampf(hz, 20.0f, 18000.0f) / SR);
}

/* rest: x is zeros. With its allpasses at nothing too only their coefficients move on */
static void do_phaser(fxslot_t *f, const float *x, float *ol, float *orr, int m, int rest)
{
    const float centre = f->pc[0], depth = f->pc[1], fb = f->pc[3];
    float al_t, ar_t, al = f->pal, ar = f->par_, dal, dar, zl = f->pzl, zr = f->pzr, im = 1.0f / (float)m, sw, cw;
    int i, s;
    f->pph += f->pc[2] * (float)m / SR;
    if (f->pph >= 1.0f)
        f->pph -= 1.0f;
    qm_sincos_turns(f->pph, &sw, &cw);                  /* (the right a quarter turn on: its cosine) */
    al_t = ap_coef(centre * qm_exp2(depth * sw));
    ar_t = ap_coef(centre * qm_exp2(depth * cw));
    dal = (al_t - al) * im;
    dar = (ar_t - ar) * im;
    for (s = 0; s < 4 && rest; s++)
        rest = f->pxl[s] == 0.0f && f->pyl[s] == 0.0f && f->pxr[s] == 0.0f && f->pyr[s] == 0.0f;
    if (rest && zl == 0.0f && zr == 0.0f) {
        for (i = 0; i < m; i++)
            al += dal, ar += dar;
        f->pal = al, f->par_ = ar;
        return;
    }
    for (i = 0; i < m; i++) {
        float xl = x[i] + zl * fb, xr = x[i] + zr * fb;
        al += dal;
        ar += dar;
        for (s = 0; s < 4; s++) {
            float yl = al * xl + f->pxl[s] - al * f->pyl[s], yr = ar * xr + f->pxr[s] - ar * f->pyr[s];
            f->pxl[s] = xl; f->pyl[s] = yl; xl = yl;
            f->pxr[s] = xr; f->pyr[s] = yr; xr = yr;
        }
        zl = fm_flush(xl);
        zr = fm_flush(xr);
        ol[i] += 0.5f * (x[i] + xl);
        orr[i] += 0.5f * (x[i] + xr);
    }
    f->pal = al; f->par_ = ar; f->pzl = zl; f->pzr = zr;
}

/* the plate's lines (LOOM 2e963287, 2d9b824a): each word a half float of upstream's own -- the value's sign, 5 bits of
 * exponent (E: the float's own less 100) and the top 10 bits of its fraction, rounded -- so a tail fades in the same
 * memory (int16 at 2048 = 1, 9W9's 12 bits, went grainy and then dead near -45 dB) to -102 dB, where it stops so the
 * plate can rest (do_reverb's quiet count); up to 32. Upstream's two forms, with fewer operations and the same bits
 * (fx_test checks every word and every float against them): the read sign-extends the word so one shift puts its
 * sign in bit 31 and the rest in 13..27, the mask clears 28..30 and the add is the exponent's offset (100 << 23); the
 * write keeps the magnitude whole, so once rounded (+ 0x1000: a carry may reach the exponent) its bits from 13 up less
 * 100 << 10 are upstream's (e - 100) << 10 | fraction, both added at once; the ceiling (from 32, inf and NaN: the
 * largest word) and the floor (under 2^-17: nothing) are on the magnitude before it */
static inline float pl_get(int16_t w)
{
    const uint32_t k = ((uint32_t)(int32_t)w << 13) & 0x8FFFE000u;
    union { uint32_t u; float f; } b = {k + 0x32000000u};
    return k ? b.f : 0.0f;                    /* (k is 0 for the word 0 alone) */
}
static inline int16_t pl_put(float v)
{
    union { float f; int32_t i; } b = {v};
    const int32_t a = b.i & 0x7FFFFFFF, r = (a > 0x41FFEFFF ? 0x41FFEFFF : a) + 0x1000 + (0x7000 << 13);
    if (__builtin_expect(a < (110 << 23) - 0x1000, 0))
        return 0;
    return (int16_t)((b.i >> 16 & 0x8000) | r >> 13);   /* (0x7000 is -(100 << 10) in the word's 16 bits) */
}
#ifdef PLAT_HOST
float fx_host_pl_get(int16_t w) { return pl_get(w); }
int16_t fx_host_pl_put(float v) { return pl_put(v); }
#endif

/* The plate, a piece of m samples a stage at a time: the send's high-pass, the four combs one after another, each
 * side's two allpasses, the tone. A stage has lines of its own and numbers that fit the registers, and the four combs
 * and the two sides are one loop each; the samples are the ones all the stages make together a sample at a time.
 * A comb's tap stays RV_NEAR samples back or more, past what a piece writes at the lag's place */
#define RV_NEAR 534                           /* (the shortest comb at size 0, 558, less the widest wander, 24) */
#define RV_LAG 256                            /* (the longest lag: an audio block) */
_Static_assert(RV_NEAR > RV_LAG + SUB + 1, "a plate comb's tap past what a piece writes");

/* a comb (its line b), its tap from f->cd[c] a step dd a sample and out in v[]: damped and fed back with y. A sample's
 * second word is the next one's first, but where the tap's drift skips or repeats one */
static __attribute__((noinline)) void rv_comb(fxslot_t *f, int c, int16_t *b, float dd, const float *restrict y,
                                              float *restrict v, int m)
{
    const float damp = f->pc[3], fb = f->pc[4];
    const int32_t cap = RV_CAP[c];
    float cd = f->cd[c], md = f->cdmp[c], w1 = 0.0f;
    int32_t p = f->cpos[c], at = -1;
    int i;
    for (i = 0; i < m; i++) {
        float rp, w0, t;
        int32_t i0;
        cd += dd;
        rp = (float)p - cd;
        if (rp < 0.0f) {
            rp += (float)cap;
            if (rp >= (float)cap)             /* (a hair before the line's start rounds onto its end: its start) */
                rp = 0.0f;
        }
        i0 = (int32_t)rp;
        w0 = w1;
        if (__builtin_expect(i0 != at, 0))
            w0 = pl_get(b[i0]);
        at = i0 + 1 >= cap ? 0 : i0 + 1;
        w1 = pl_get(b[at]);
        t = w0 + (w1 - w0) * (rp - (float)i0);
        v[i] = t;
        md = t + (md - t) * damp;
        b[p] = pl_put(y[i] + md * fb);
        p = p + 1 >= cap ? 0 : p + 1;
    }
    f->cd[c] = cd;
    f->cdmp[c] = fm_flush(md);
    f->cpos[c] = p;
}
/* a send's y, a block late: added to the comb's words the lag back from where its piece began (p) */
static __attribute__((noinline)) void rv_late(int16_t *b, int32_t cap, int32_t p, const float *y, int m, int lag)
{
    int16_t *const end = b + cap, *q = b + (p - lag < 0 ? p - lag + cap : p - lag);
    int i;
    for (i = 0; i < m; i++) {
        *q = pl_put(pl_get(*q) + y[i]);
        q = q + 1 == end ? b : q + 1;
    }
}
/* a side's two allpasses (k and k + 1, their lines end to end from b) on the piece, in place */
static __attribute__((noinline)) void rv_side(fxslot_t *f, int k, int16_t *b, float *s, int m)
{
    int16_t *const mid = b + RV_AP[k], *const end = mid + RV_AP[k + 1];
    int16_t *q0 = b + f->apos[k], *q1 = mid + f->apos[k + 1];
    int i;
    for (i = 0; i < m; i++) {
        float x = s[i], w = pl_get(*q0);
        *q0 = pl_put(x + w * 0.5f);
        q0 = q0 + 1 == mid ? b : q0 + 1;
        x = w - x * 0.5f;
        w = pl_get(*q1);
        *q1 = pl_put(x + w * 0.5f);
        q1 = q1 + 1 == end ? mid : q1 + 1;
        s[i] = w - x * 0.5f;
    }
    f->apos[k] = (int32_t)(q0 - b);
    f->apos[k + 1] = (int32_t)(q1 - mid);
}
/* the samples at the piece's end with nothing sent and no word written in any comb, m the most (the places moved on):
 * looked for from the end, so a sounding piece costs a look or two and the loops count nothing */
static __attribute__((noinline, minsize)) int rv_still(const fxslot_t *f, const float *x, int m, int lag)
{
    int n, c;
    for (n = 0; n < m; n++) {
        const int16_t *b = f->rv;
        if (x[m - 1 - n] != 0.0f)
            return n;
        for (c = 0; c < 4; b += RV_CAP[c++]) {
            const int32_t cap = RV_CAP[c], p = f->cpos[c] - 1 - n, q = p - lag;
            if (b[p < 0 ? p + cap : p] || b[q < 0 ? q + cap : q])   /* (lag 0: the one word twice) */
                return n;
        }
    }
    return m;
}

/* a side's return of a lush-family reverb or the plate, y into o: the tone's low-pass (*lo; k 1 passes), then its high-pass
 * (*hi; k 0 passes: at rest at nothing it takes nothing out, and is not run) */
static __attribute__((noinline)) void wet_tone(const fxslot_t *f, float *lo, float *hi, const float *restrict y,
                                               float *restrict o, int m)
{
    const float lk = f->pc[2], hk = f->pc[5];
    float l = *lo, h = *hi;
    int i;
    if (hk == 0.0f && h == 0.0f) {
        for (i = 0; i < m; i++) {
            l += lk * (y[i] - l);
            o[i] += l * RV_WET;
        }
    } else {
        for (i = 0; i < m; i++) {
            l += lk * (y[i] - l);
            h += hk * (l - h);
            o[i] += (l - h) * RV_WET;
        }
    }
    *lo = fm_flush(l);
    *hi = fm_flush(h);
}

static const float fx_none[SUB];              /* (a piece of silence: a send's combs, y comes in late; an empty dry pair) */
static __attribute__((noinline)) void do_reverb(fxslot_t *f, const float *x, float *ol, float *orr, int m, int any,
                                                int lag)
{
    float wv[4], dd[4], y[SUB], v[4][SUB], hp = f->rhp;
    int c, i;
    int16_t *b = f->rv;
    if (!any && f->rquiet >= FX_RV_LEN)
        return;
    f->rph += RV_MOD_HZ * (float)m / SR;
    if (f->rph >= 1.0f)
        f->rph -= 1.0f;
    qm_sin_quarters(f->rph, wv);              /* (the wander a quarter turn a comb) */
    for (i = 0; i < m; i++) {
        hp += 0.017f * (x[i] - hp);           /* ~120 Hz on the send */
        y[i] = x[i] - hp;
    }
    for (c = 0; c < 4; c++)                   /* where each comb's tap wants to be: size, then the wander */
        dd[c] = (fm_clampf(f->pc[0] * (float)RV_COMB[c] + f->pc[1] * wv[c], (float)RV_NEAR, (float)(RV_CAP[c] - 3)) -
                 f->cd[c]) / (float)m;
    for (c = 0; c < 4; b += RV_CAP[c++]) {
        const int32_t p = f->cpos[c];
        rv_comb(f, c, b, dd[c], lag ? fx_none : y, v[c], m);
        if (lag)
            rv_late(b, RV_CAP[c], p, y, m, lag);
    }
    for (i = 0; i < m; i++) {                 /* the combs' sum on the left, the right's with alternate signs */
        const float v0 = v[0][i], v1 = v[1][i], v2 = v[2][i], v3 = v[3][i];
        v[0][i] = (v0 + v1 + v2 + v3) * 0.25f;
        v[1][i] = (v0 - v1 + v2 - v3) * 0.25f;
    }
    rv_side(f, 0, b, v[0], m);
    rv_side(f, 2, b + RV_AP[0] + RV_AP[1], v[1], m);
    wet_tone(f, &f->rtl[0], &f->rtr[0], v[0], ol, m);
    wet_tone(f, &f->rtl[1], &f->rtr[1], v[1], orr, m);
    f->rhp = fm_flush(hp);
    i = rv_still(f, x, m, lag);
    f->rquiet = i == m ? f->rquiet + m : i;
}

/* the reverb's n ticks of a piece that cannot go a stage at a time (spu_piece): x the send's (1/32768, as the sides), the
 * sides out into l and r */
static void spu_ticks(fxslot_t *f, int16_t *w, const float *x, float *l, float *r, int n, int any)
{
    spu_t *s = &f->spu;
    int i;
    if (f->rvsz != f->pc[0]) {                /* (the size gliding: its addresses between samples) */
        const float ds = SPU_DS * 4.0f / (float)spu_top(f->mode);
        for (i = 0; i < n; i++) {
            const float szp = f->rvsz;
            int32_t wr;
            f->rvsz += fm_clampf(f->pc[0] - f->rvsz, -ds, ds);
            wr = spu_tick_m(s, w, x[i] * (1.0f / 32768.0f), f->rvsz, szp, l + i, r + i);
            s->quiet = wr == 0 && !any ? s->quiet + 2 : 0;
            l[i] *= 32768.0f;
            r[i] *= 32768.0f;
        }
    } else {
        float k15[5];                         /* (spu_tick's products' coefficients, the reads' 2^-15 in them) */
        spu_k15(s, k15);
        for (i = 0; i < n; i++) {
            const int32_t wr = spu_tick(s, w, x[i] * (1.0f / 32768.0f), k15, l + i, r + i);
            s->quiet = wr == 0 && !any ? s->quiet + 2 : 0;
            l[i] *= 32768.0f;
            r[i] *= 32768.0f;
        }
    }
}
/* a side's return: the tone's low-pass (l) and high-pass (h) on the output, a tick's sample between the last two
 * inputs (y, at its level) and then the input 9 ticks back (u: the tick before's, so u[t] comes before y[t]). p: the
 * piece starts at a tick's second sample */
static __attribute__((noinline)) void spu_tone(const fxslot_t *f, float *l, float *h, const float *u, const float *y,
                                               float *restrict o, int m, int p)
{
    const float lk = f->pc[2], hk = f->pc[5], g = SPU_GAIN[f->mode - 1] * (-1.0f / 32768.0f);
    float a = *l, b = *h;
    int k;
    if (p) {
        a += lk * (*y++ - a);
        b += hk * (a - b);
        *o++ += a - b;
        u++;
        m--;
    }
    for (k = m >> 1; k > 0; k--) {
        a += lk * (*u++ * g - a);
        b += hk * (a - b);
        o[0] += a - b;
        a += lk * (*y++ - a);
        b += hk * (a - b);
        o[1] += a - b;
        o += 2;
    }
    if (m & 1) {
        a += lk * (*u * g - a);
        b += hk * (a - b);
        *o += a - b;
    }
    *l = fm_flush(a);
    *h = fm_flush(b);
}

/* an SPU mode, a piece a stage at a time: the send decimated to 22.05 kHz, a tick of the console's reverb every second
 * sample, its two sides interpolated back; the plate's tone on the return. Its addresses follow the gliding size a
 * block; turned, the size glides a tick at a time (SPU_DS: its farthest address a quarter sample a tick, x1 to x4 in a
 * few seconds: a warp of its tail, not a jump), its addresses between samples (spu_tick_m) */
_Static_assert(SUB <= 2 * SPU_PIECE, "a piece's ticks past the reverb's");
static __attribute__((noinline)) void do_spu(fxslot_t *f, const float *x, float *ol, float *orr, int m, int any)
{
    spu_t *s = &f->spu;
    int16_t *w = f->rv;
    const float g = SPU_GAIN[f->mode - 1] * (-1.0f / 32768.0f);
    float y[SPU_PIECE], *in0, *in1;
    const int p = s->phase, n = (m + p) >> 1;  /* (the ticks this piece ends) */
    uint32_t at;
    int i;
    if (s->clear > 0) {                       /* a new mode: the work area emptied first, silent meanwhile */
        int32_t k = s->clear > SPU_CLEAR ? SPU_CLEAR : s->clear;
        zero16(w + (FX_RV_LEN - s->clear), k);
        s->clear -= k;
        return;
    }
    if (!any && s->quiet >= FX_RV_LEN * 2) {  /* silent in, an empty area: nothing to read */
        f->rvsz = f->pc[0];
        return;
    }
    if (f->rvsz == 0.0f)                      /* (fresh: at its size) */
        f->rvsz = f->pc[0];
    spu_derive(s, f->mode, f->rvsz, f->pc[1], f->pc[3]);
    at = spu_room(s, SPU_PIECE);
    in0 = s->in[0] + at;
    in1 = s->in[1] + at;
    if (p) {
        *in1++ = *x++;
        in0++;
    }
    for (i = (m - p) >> 1; i > 0; i--) {
        *in0++ = x[0];
        *in1++ = x[1];
        x += 2;
    }
    if ((m - p) & 1)
        *in0 = *x;
    spu_fir(s->in[1] + at - SPU_PAST, s->in[0] + at - 9, 0.5f, -32768.0f, y, n);   /* (vLIN = 8000h: -1) */
    if (n > 0 && f->rvsz == f->pc[0] && !spu_near(f->mode))
        spu_piece(s, w, y, s->up[0] + at, s->up[1] + at, n, any);
    else
        spu_ticks(f, w, y, s->up[0] + at, s->up[1] + at, n, any);
    for (i = 0; i < 2; i++) {                 /* (the output volume: -1 again, and the level) */
        const float *u = s->up[i] + at;
        spu_fir(u - SPU_PAST, u, 0.0f, 2.0f * g, y, n);
        spu_tone(f, i ? &s->tr : &s->tl, i ? &s->thr : &s->th, u - 10, y, i ? orr : ol, m, p);
    }
    s->w = (uint8_t)(at + (uint32_t)n);
    s->phase = (uint8_t)((m + p) & 1);
}

/* lush: the send low-passed and decimated to 22.05 kHz (a tick every second sample, through HB15), Dattorro's
 * tank, its seven taps a side, then back to 44.1 kHz through HB15 (hb_up) and the plate's tone. A lag is more
 * pre-delay (as the SPU's). The lengths follow the gliding size a block; turned, the size glides a tick at a time
 * (LU_DS, its longest line a quarter sample a tick) with the pre-delay, and the reads are between samples meanwhile,
 * so a turn warps the tail instead of jumping it. The two tank allpasses wander +-12 samples (x size) on a 0.7 Hz
 * sine, a quarter turn apart */
/* Still, its 40 places on the ring (each line's write, its read at its length, the 14 taps) are the same from tick to
 * tick, all a sample further down each: worked out once (lu_places), they hold until the first of them reaches the ring's
 * start, hundreds of ticks; gliding, only the writes' do. Its values stay in the line's own steps (1/32768): a power of
 * two, so every sum and product is the same to the bit (LOOM a7b7b4c8, d3e4c81a) */
static inline int32_t lu_put(int16_t *p, float v)   /* (spu_wr in the line's steps) */
{
    int32_t k = (int32_t)v;
    k = k > 32767 ? 32767 : k < -32768 ? -32768 : k;
    *p = (int16_t)k;
    return k;
}
/* the ring's addresses, masked by the mode's ring (km: its length less one -- lush's and shimmer's FX_RV_LEN, lush S's
 * FX_RV_LEN_S): psxrev.h's spu_at / spu_rd / spu_wr with the mask a number of the tick's, not SPU_MASK */
static inline uint32_t lu_at(uint32_t base, int32_t off, uint32_t km) { return (base + (uint32_t)off) & km; }
static inline float lu_rd(const int16_t *w, uint32_t base, int32_t off, uint32_t km)
{
    return (float)w[lu_at(base, off, km)] * (1.0f / 32768.0f);
}
static inline int32_t lu_wr(int16_t *w, uint32_t base, int32_t off, float v, uint32_t km)
{
    return lu_put(w + lu_at(base, off, km), v * 32768.0f);
}
static inline const int32_t *lu_off(const fxslot_t *f) { return f->mode == RV_LUSH_S ? LU_OFF_S : LU_OFF; }   /* (its lines'
                                               * places: lush S's room smaller) */
static inline uint32_t lu_mask(const fxslot_t *f) { return (uint32_t)fx_rv_ring(f->mode) - 1u; }
/* the places from the ring's base now, and the ticks they hold: a line's write is l, its read NLU + l, a tap 2 NLU + t */
static __attribute__((noinline)) void lu_places(lush_t *u, const int32_t *off, uint32_t km)
{
    const uint32_t b = u->base;
    int32_t i, least, *q = u->q;
    for (i = 0; i < NLU; i++) {
        q[i] = (int32_t)lu_at(b, off[i], km);
        q[NLU + i] = (int32_t)lu_at(b, off[i] + u->len[i], km);
    }
    for (i = 0; i < LU_NTAP; i++)
        q[2 * NLU + i] = (int32_t)lu_at(b, off[LU_TAPS[i].line] + (int32_t)((float)LU_TAPS[i].k * u->scale), km);
    for (least = q[0], i = 1; i < LU_NQ; i++)
        least = q[i] < least ? q[i] : least;
    u->ran = 0;
    u->left = least + 1;
}
/* shimmer's heads, a tick (Chordism's, LOOM feebbd13): two heads half the window apart closing in a sample a tick (twice
 * the speed: an octave), crossfading; its top softened, its bottom cut (~100 Hz: nothing builds up in the loop). In the
 * send's units, still or gliding: its reads and the write of the tank's output (sh_write) are the masked ring's */
static __attribute__((noinline)) void sh_heads(lush_t *u, const int16_t *w, uint32_t b, uint32_t km, float shm, float *s,
                                               int n)
{
    float d = u->sh_d, lp = u->sh_lp, hp = u->sh_hp, x1 = u->sh_x1;
    int k;
    for (k = 0; k < n; k++, b--) {
        float d2, g1, ha, hb;
        d -= 1.0f;
        if (d < 2.0f)
            d += (float)(SH_W - 4);
        d2 = d + (float)(SH_W / 2 - 2);
        if (d2 >= (float)(SH_W - 2))
            d2 -= (float)(SH_W - 4);
        g1 = 1.0f - fm_fabsf(2.0f * (d - 2.0f) / (float)(SH_W - 4) - 1.0f);
        ha = lu_rd(w, b, SH_OFF + (int32_t)d, km);
        hb = lu_rd(w, b, SH_OFF + (int32_t)d2, km);
        lp += 0.5f * (ha * g1 + hb * (1.0f - g1) - lp);
        hp = 0.97f * (hp + lp - x1);
        x1 = lp;
        s[k] += shm * hp;
    }
    u->sh_d = d, u->sh_lp = lp, u->sh_hp = hp, u->sh_x1 = x1;
}
/* the ticks from the next that sh_heads may run before their outputs are written, n at most: a head d ticks back comes a
 * tick nearer each, so it reads this piece's own after d / 2 */
static int sh_room(const lush_t *u, int n)
{
    int32_t a = (int32_t)u->sh_d - 1, b;
    a += a < 2 ? SH_W - 4 : 0;
    b = a + SH_W / 2 - 2;
    b -= b >= SH_W - 2 ? SH_W - 4 : 0;
    a = (a < b ? a + 1 : b + 1) >> 1;
    return a < n ? a : n;
}
static void sh_write(int16_t *w, uint32_t b, uint32_t km, const float *l, const float *r, int n)
{
    int k;
    for (k = 0; k < n; k++, b--)
        lu_wr(w, b, SH_OFF, (l[k] + r[k]) * 0.5f, km);
}

/* The still tank a stage at a time, c ticks each (SUB / 2 at most): the pre-delay, the four input diffusers, the wander,
 * the left half, the right half, the taps. Nothing in it answers sooner than a piece: a half takes the other's end, its
 * line's length back (585 ticks at the least, lush S at its smallest), a diffuser and a tank allpass their own line, inside
 * one loop; a wandering read is 121 back or more, so it may go ahead of its line's writes; and a line keeps 21 slots or
 * more past its farthest read (LU_OFF, LU_OFF_S), so the next line's writes of the piece reach no word still to be read.
 * Shimmer's heads alone come nearer (sh_room). p: the ring's place of q[]'s start now (places down a slot a tick) */
_Static_assert(SUB / 2 <= 20, "lush's stages: a piece's ticks past the room after a line");
/* the send into the pre-delay's line and out of it, to the line's steps */
static __attribute__((noinline)) void lu_pre(int16_t *w, const int16_t *r, float *restrict s, int n)
{
    int k;
    for (k = 0; k < n; k++) {
        lu_put(w--, s[k] * 32768.0f);
        s[k] = (float)*r--;
    }
}
/* two diffusers on s, their lines l and l + 1 */
static __attribute__((noinline)) void lu_diffuse(int16_t *p, const int32_t *q, float g, float *restrict s, int n)
{
    int16_t *w0 = p + q[0], *w1 = p + q[1];
    const int16_t *r0 = p + q[NLU], *r1 = p + q[NLU + 1];
    int k;
    for (k = 0; k < n; k++) {
        float d = (float)*r0--, x = s[k], v = x - g * d;
        lu_put(w0--, v);
        x = d + g * v;
        d = (float)*r1--;
        v = x - g * d;
        lu_put(w1--, v);
        s[k] = d + g * v;
    }
}
/* the wander's sines, a tick each: the left half's, the right's a quarter turn on */
static __attribute__((noinline)) void lu_wander(lush_t *u, float *restrict sn, float *restrict cs, int n)
{
    float ph = u->lfo;
    int k;
    for (k = 0; k < n; k++) {
        ph += 0.7f / 22050.0f;
        if (ph >= 1.0f)
            ph -= 1.0f;
        qm_sincos_turns(ph, sn + k, cs + k);
    }
    u->lfo = ph;
}
/* a half's end as the other takes it, a tick late: the last piece's last first (*fb), then the line's at r */
static void lu_ends(float *fb, const int16_t *r, float *restrict e, int n)
{
    int k;
    *e++ = *fb;
    for (k = 0; k < n; k++)
        *e++ = (float)*r--;
    *fb = e[-1];
}
/* a line read between its slots, len[] + exc[] ticks back (at: its write's place, masked) */
static __attribute__((noinline)) void lu_sway(const int16_t *w, uint32_t at, uint32_t km, float len, float exc,
                                              const float *restrict lfo, float *restrict d, int n)
{
    int k;
    for (k = 0; k < n; k++) {
        const float p = len + exc * lfo[k];
        const int32_t i = (int32_t)p;
        const uint32_t j = at + (uint32_t)i;
        const float a0 = (float)w[j & km], a1 = (float)w[(j + 1u) & km];
        d[k] = a0 + (p - (float)i) * (a1 - a0);
        at--;
    }
}
/* a half of the tank, its four lines from l on: s and the other half's end (e) into its swaying allpass (whose reads are in
 * d) and its first delay; out of that through the damping (*dmp) and the second allpass into its last delay */
static __attribute__((noinline)) void lu_half(int16_t *p, const int32_t *q, float dec, float damp, const float *restrict s,
                                              const float *restrict e, const float *restrict d, float *dmp, int n)
{
    int16_t *w0 = p + q[0], *w1 = p + q[1];
    const int16_t *r0 = p + q[NLU + 1], *r1;
    float m = *dmp;
    int k;
    for (k = 0; k < n; k++) {
        const float t = d[k], v = s[k] + dec * e[k] + 0.7f * t;
        lu_put(w0--, v);
        lu_put(w1--, t - 0.7f * v);
    }
    w0 = p + q[2], w1 = p + q[3], r1 = p + q[NLU + 2];
    damp = 1.0f - damp;
    for (k = 0; k < n; k++) {
        float t, v;
        m += damp * ((float)*r0-- - m);
        t = (float)*r1--;
        v = m * dec - 0.5f * t;
        lu_put(w0--, v);
        lu_put(w1--, t + 0.5f * v);
    }
    *dmp = m;
}
/* a side's seven taps, their places at t: whole words, so their sum is exact in integers as it was in floats */
static __attribute__((noinline)) void lu_taps(const int16_t *p, const int32_t *t, float *restrict o, int n)
{
    const int16_t *a = p + t[0], *b = p + t[1], *c = p + t[2], *d = p + t[3], *e = p + t[4], *g = p + t[5], *h = p + t[6];
    int k;
    for (k = 0; k < n; k++)
        o[k] = (float)(*a-- + *b-- - *c-- + *d-- - *e-- - *g-- - *h--) * (0.45f / 32768.0f);   /* (0.6 was a little loud
                                                                                               * beside the dry: Charles) */
}
/* the ticks at a piece's end that wrote only zeros, n the most (p: the places at the piece's last tick): looked for from the end, so a sounding piece costs a look or two */
static __attribute__((noinline, minsize)) int lu_still(const int16_t *p, const int32_t *q, int n)
{
    int t, l;
    for (t = 0; t < n; t++)
        for (l = 0; l < NLU; l++)
            if (p[q[l] + t])
                return t;
    return n;
}
/* The same tank while its size turns: each line read between its slots, at its length this tick (a piece's reads first:
 * the shortest line, lush S's second diffuser at its smallest, is 19 ticks), into an array its stage takes. The writes are
 * the places' */
#define LU_DS 5.6e-5f                      /* the size's glide a tick: its longest line a quarter sample (a turn a
                                            * warp of its tail, a few cents; the whole range in 0.6 s) */
/* the size and the pre-delay, a tick each */
static void lu_glide(fxslot_t *f, float *restrict sc, float *restrict pre, int n)
{
    lush_t *u = &f->lu;
    const int small = f->mode == RV_LUSH_S;
    const float sct = f->pc[0] * (22050.0f / 29761.0f);
    int i;
    for (i = 0; i < n; i++) {
        const float ds = small ? LU_DS * 2.0f * u->scale : LU_DS;   /* (lush S: its step its size's share, so its short
                                               * lines bend no faster than lush's shortest, x0.5 at 22.05 kHz, 0.37: a
                                               * full turn ~0.35 s; LOOM e1bbf4ea) */
        sc[i] = u->scale += fm_clampf(sct - u->scale, -ds, ds);
        pre[i] = u->pre += fm_clampf(f->pc[4] - u->pre, -0.25f, 0.25f);
    }
    if (u->scale == sct && u->pre == f->pc[4])   /* (there: whole samples again) */
        for (i = LU_IN1; i < NLU; i++)
            u->len[i] = (int32_t)(LU_LEN[i] * u->scale);
    u->turned = 1;
}
/* a line's stages with its reads in d: a delay's write, an allpass in place */
static __attribute__((noinline)) void lu_putn(int16_t *w, const float *s, int n)
{
    for (; n > 0; n--)
        lu_put(w--, *s++);
}
static __attribute__((noinline)) void lu_ap(int16_t *w, float g, const float *restrict d, float *restrict s, int n)
{
    int k;
    for (k = 0; k < n; k++) {
        const float t = d[k], v = s[k] - g * t;
        lu_put(w--, v);
        s[k] = t + g * v;
    }
}
typedef struct { const int16_t *w; const int32_t *off; const float *sc; uint32_t b, km; int n; } lu_turn_t;
/* line l read k times the size back: straight on where the reads stay clear of the ring's end, else masked */
static __attribute__((noinline)) void lu_rdm(const lu_turn_t *t, int l, float k, float *restrict d)
{
    const uint32_t at = lu_at(t->b, t->off[l], t->km);
    const float *restrict sc = t->sc;
    const int16_t *w = t->w + at;
    int n = t->n;
    if (at < (uint32_t)n || at + (uint32_t)(k * fm_maxf(sc[0], sc[n - 1])) + 2u > t->km) {
        lu_sway(t->w, at, t->km, 0.0f, k, sc, d, n);
        return;
    }
    for (; n > 0; n--, w--) {
        const float p = k * *sc++;
        const int32_t i = (int32_t)p;
        const float a0 = (float)w[i];
        *d++ = a0 + (p - (float)i) * ((float)w[i + 1] - a0);
    }
}
static __attribute__((noinline)) void lu_turn(fxslot_t *f, int16_t *p, uint32_t km, float *s, float *l, float *r, int n)
{
    static const float G[4] = {0.75f, 0.75f, 0.625f, 0.625f};
    lush_t *u = &f->lu;
    const int32_t *const off = lu_off(f), *const q = u->q;
    const float dec = f->pc[1], damp = 1.0f - f->pc[3], exc = 12.0f * f->pc[0];
    float sc[SUB / 2], d[SUB / 2], e[SUB / 2 + 1], a[SUB / 2];
    const lu_turn_t t = {f->rv, off, sc, u->base, km, n};
    int c, i, k;
    lu_glide(f, sc, d, n);
    lu_wander(u, l, r, n);                    /* (the sines in the sides' room till the taps) */
    for (k = 0; k < n; k++)
        s[k] *= 32768.0f;
    lu_putn(p + q[LU_PRE], s, n);
    lu_sway(f->rv, u->base + (uint32_t)off[LU_PRE], km, 0.0f, 1.0f, d, s, n);
    for (i = 0; i < 4; i++) {
        lu_rdm(&t, LU_IN1 + i, (float)LU_LEN[LU_IN1 + i], d);
        lu_ap(p + q[LU_IN1 + i], G[i], d, s, n);
    }
    for (c = 0; c < 2; c++) {
        const int m = c ? LU_MAPR : LU_MAPL;   /* (its lines: the swaying allpass, a delay, an allpass, a delay) */
        const int end = c ? LU_DL2 : LU_DR2;   /* (the other half's, as it is taken: a tick late) */
        const float *const lfo = c ? r : l, ln = (float)LU_LEN[m];
        float z = u->dmp[c];
        e[0] = u->fb[!c];
        lu_rdm(&t, end, (float)LU_LEN[end], e + 1);
        u->fb[!c] = e[n];
        for (k = 0; k < n; k++)
            a[k] = ln * sc[k] + exc * lfo[k];
        lu_sway(f->rv, u->base + (uint32_t)off[m], km, 0.0f, 1.0f, a, d, n);
        for (k = 0; k < n; k++)
            a[k] = s[k] + dec * e[k];
        lu_ap(p + q[m], -0.7f, d, a, n);
        lu_putn(p + q[m + 1], a, n);
        lu_rdm(&t, m + 1, (float)LU_LEN[m + 1], a);
        for (k = 0; k < n; k++) {
            z += damp * (a[k] - z);
            a[k] = z * dec;
        }
        u->dmp[c] = z;
        lu_rdm(&t, m + 2, (float)LU_LEN[m + 2], d);
        lu_ap(p + q[m + 2], 0.5f, d, a, n);
        lu_putn(p + q[m + 3], a, n);
    }
    for (c = 0; c < LU_NTAP; c++) {           /* (the taps, a side's seven in his order: + + - + - - -) */
        float *const o = c < 7 ? l : r;
        const int j = c % 7;
        lu_rdm(&t, LU_TAPS[c].line, (float)LU_TAPS[c].k, j ? d : o);
        if (j == 1 || j == 3)
            for (k = 0; k < n; k++)
                o[k] += d[k];
        else if (j)
            for (k = 0; k < n; k++)
                o[k] -= d[k];
        if (j == 6)
            for (k = 0; k < n; k++)
                o[k] *= 0.45f / 32768.0f;
    }
}
/* c still ticks (p: the places' start) */
static __attribute__((noinline)) void lu_tank(fxslot_t *f, int16_t *p, uint32_t km, float *s, float *l, float *r, int c)
{
    lush_t *u = &f->lu;
    int16_t *const w = f->rv;
    const int32_t *const off = lu_off(f), *const q = u->q;
    const uint32_t b = u->base;
    const float dec = f->pc[1], damp = f->pc[3], exc = 12.0f * f->pc[0];
    float el[SUB / 2 + 1], er[SUB / 2 + 1], d[SUB / 2];
    lu_pre(p + q[LU_PRE], p + q[NLU + LU_PRE], s, c);
    lu_diffuse(p, q + LU_IN1, 0.75f, s, c);
    lu_diffuse(p, q + LU_IN3, 0.625f, s, c);
    lu_wander(u, l, r, c);                    /* (the sines in the sides' room till the taps) */
    lu_ends(&u->fb[0], p + q[NLU + LU_DL2], el, c);
    lu_ends(&u->fb[1], p + q[NLU + LU_DR2], er, c);
    lu_sway(w, b + (uint32_t)off[LU_MAPL], km, (float)u->len[LU_MAPL], exc, l, d, c);
    lu_half(p, q + LU_MAPL, dec, damp, s, er, d, &u->dmp[0], c);
    lu_sway(w, b + (uint32_t)off[LU_MAPR], km, (float)u->len[LU_MAPR], exc, r, d, c);
    lu_half(p, q + LU_MAPR, dec, damp, s, el, d, &u->dmp[1], c);
    lu_taps(p, q + 2 * NLU, l, c);
    lu_taps(p, q + 2 * NLU + 7, r, c);
}
/* n ticks on s, the sides into the half-band filters' room */
static __attribute__((noinline)) void lu_ticks(fxslot_t *f, float *s, int n, int any)
{
    lush_t *u = &f->lu;
    int16_t *const w = f->rv;
    const uint32_t km = lu_mask(f);
    const float shm = f->rshm;
    const int turn = u->scale != f->pc[0] * (22050.0f / 29761.0f) || u->pre != f->pc[4];
    float *l = u->hb.u[0] + HB_UN, *r = u->hb.u[1] + HB_UN;
    int c, i;
    if (!turn && u->turned)
        u->left = u->turned = 0, u->len[LU_PRE] = (int32_t)u->pre;
    for (i = 0; i < 2; i++)                   /* (the tank's state in the line's steps meanwhile) */
        u->fb[i] *= 32768.0f, u->dmp[i] *= 32768.0f;
    for (; n > 0; n -= c, s += c, l += c, r += c) {
        const uint32_t b = u->base;
        int16_t *p;
        if (!u->left)
            lu_places(u, lu_off(f), km);
        p = w - u->ran;
        c = n < u->left ? n : u->left;
        if (shm > 0.0f) {                     /* shimmer: the plate's output an octave up, back into its input */
            c = sh_room(u, c);
            sh_heads(u, w, b, km, shm, s, c);
        }
        if (turn)
            lu_turn(f, p, km, s, l, r, c);
        else
            lu_tank(f, p, km, s, l, r, c);
        if (shm > 0.0f)
            sh_write(w, b, km, l, r, c);
        if (any) {
            u->quiet = 0;
        } else {
            i = lu_still(p - (c - 1), u->q, c);
            for (int t = 0; shm > 0.0f && t < i; t++)   /* (shimmer's line too) */
                if (w[lu_at(b, SH_OFF - (c - 1) + t, km)])
                    i = t;
            u->quiet = i == c ? u->quiet + 2 * c : 2 * i;
        }
        u->base = b - (uint32_t)c;
        u->ran += c;
        u->left -= c;
    }
    for (i = 0; i < 2; i++)
        u->fb[i] *= 1.0f / 32768.0f, u->dmp[i] *= 1.0f / 32768.0f;
}
static __attribute__((noinline)) void do_lush(fxslot_t *f, const float *x, float *ol, float *orr, int m, int any)
{
    lush_t *u = &f->lu;
    const float sct = f->pc[0] * (22050.0f / 29761.0f), lpk = 0.55f;   /* (lpk: the send's low-pass, ~5.6 kHz before
                                               * decimation) */
    const int32_t ring = fx_rv_ring(f->mode);   /* (its ring: lush S's half lush's) */
    const int ph = u->phase, n = (ph + m) >> 1;   /* (the pair's second frame makes a tick) */
    float s[SUB / 2], y[SUB + 2], lp = u->lp;
    int i;
    if (u->clear > 0) {                       /* a new mode: the line emptied first, silent meanwhile */
        int32_t k = u->clear > SPU_CLEAR ? SPU_CLEAR : u->clear;
        zero16(f->rv + (ring - u->clear), k);
        u->clear -= k;
        return;
    }
    if (!any && u->quiet >= ring * 2)         /* silent in, an empty line: nothing to read */
        return;
    if (u->scale == 0.0f) {                   /* (fresh: at its size) */
        u->scale = sct;
        u->pre = f->pc[4];
        for (i = LU_IN1; i < NLU; i++)
            u->len[i] = (int32_t)(LU_LEN[i] * sct);
        u->left = 0, u->len[LU_PRE] = (int32_t)u->pre;
    }
    for (i = 0; i < m; i++) {
        lp += lpk * (x[i] - lp);
        u->hb.zs[HB_ZN + i] = lp;
    }
    u->lp = fm_flush(lp);
    hb_down(&u->hb, s, m, n, ph);
    lu_ticks(f, s, n, any);
    u->dmp[0] = fm_flush(u->dmp[0]);
    u->dmp[1] = fm_flush(u->dmp[1]);
    hb_up(&u->hb, 0, y, n);
    wet_tone(f, &u->tl, &u->th, y + ph, ol, m);
    hb_up(&u->hb, 1, y, n);
    wet_tone(f, &u->tr, &u->thr, y + ph, orr, m);
    u->phase = (ph + m) & 1;
}

int fx_lags(const fxslot_t *f) { return f->type_t == FXT_CHORUS || f->type_t == FXT_DELAY || f->type_t == FXT_REVERB; }

void fx_process(fxslot_t *f, const float *in, float *out_l, float *out_r, uint32_t n)
{
    fx_process_lag(f, in, out_l, out_r, n, 0);
}
/* the kernels on a source: a mono block (in) or, for a place that carries a dry pair, the pair's middle (l, r)
 * -- fx_process_lag and fx_process_bus; the wet is added into out_l / out_r */
/* whether m samples hold a sound (a zero of either sign is none), four a turn */
static inline int fx_heard(const float *x, int m)
{
    int i;
    for (i = 0; i + 4 <= m; i += 4)
        if (x[i] != 0.0f || x[i + 1] != 0.0f || x[i + 2] != 0.0f || x[i + 3] != 0.0f)
            return 1;
    for (; i < m; i++)
        if (x[i] != 0.0f)
            return 1;
    return 0;
}
static void fx_source(fxslot_t *f, const float *in, const float *l, const float *r, float *out_l, float *out_r,
                      uint32_t n, int lag)
{
    uint32_t o;
    if (f->type_t != f->type || f->mode_t != f->mode) {   /* a new effect or mode: start it at rest */
        f->type = f->type_t;
        f->mode = f->mode_t;
        fx_states(f);
    }
    for (o = 0; o < n; o += SUB) {
        float buf[SUB];
        const float *x = in ? in + o : buf;   /* (a send with a flat filter: read where it is) */
        const int m = (int)(n - o < SUB ? n - o : SUB);
        int i, any = 0, rest;                 /* (any: the send sounds; rest: nor does the place's filter) */
        for (i = 0; i < 6; i++)
            f->pc[i] += (f->pt[i] - f->pc[i]) * GLIDE;
        if (!in) {                            /* (a bus: the pair's middle, as the send's own mono sum) */
            for (i = 0; i < m; i++)
                buf[i] = 0.5f * (l[o + i] + r[o + i]);
        }
        any = fx_heard(x, m);
        rest = !any;
        if (f->hpv > 0 || f->lpv < 127)
            rest &= f->flt.hps == 0.0f && f->flt.lps == 0.0f;
        if (FX_RESTS(rest)) {                 /* (silence through a filter at rest: its states stay 0, the low-pass gives */
            if (f->lpv < 127)                 /* 0, the high-pass alone each sample as it came) */
                x = fx_none;
        } else if (f->hpv > 0 || f->lpv < 127) {
            for (i = 0; i < m; i++)
                buf[i] = fx_filt_run(&f->flt, x[i], f->hpv > 0, f->lpv < 127);
            x = buf;
            f->flt.hps = fm_flush(f->flt.hps);
            f->flt.lps = fm_flush(f->flt.lps);
        }
        switch (f->type) {
        case FXT_CHORUS: do_chorus(f, x, out_l + o, out_r + o, m, lag, rest); break;
        case FXT_DELAY: do_delay(f, x, out_l + o, out_r + o, m, any, lag); break;
        case FXT_LOFI: do_lofi(f, x, out_l + o, out_r + o, m, rest); break;
        case FXT_PHASER: do_phaser(f, x, out_l + o, out_r + o, m, rest); break;
        case FXT_REVERB:
            if (f->mode == RV_PLATE)
                do_reverb(f, x, out_l + o, out_r + o, m, any, lag);
            else if (rv_lush(f->mode))
                do_lush(f, x, out_l + o, out_r + o, m, any);
            else
                do_spu(f, x, out_l + o, out_r + o, m, any);
            break;
        default: break;
        }
    }
}
void fx_process_lag(fxslot_t *f, const float *in, float *out_l, float *out_r, uint32_t n, int lag)
{
    fx_source(f, in, 0, 0, out_l, out_r, n, lag);
}
void fx_process_bus(fxslot_t *f, const float *l, const float *r, float *out_l, float *out_r, uint32_t n)
{
    fx_source(f, 0, l, r, out_l, out_r, n, 0);   /* (a place in time: no lag to take back) */
}
void fx_process_bus_lag(fxslot_t *f, const float *l, const float *r, float *out_l, float *out_r, uint32_t n, int lag)
{
    fx_source(f, 0, l, r, out_l, out_r, n, lag);
}

int fx_awake(const fxslot_t *f)
{
    switch (f->type) {
    case FXT_DELAY: return f->dquiet < 2 * f->dlen;
    case FXT_REVERB:
        return f->mode == RV_PLATE ? f->rquiet < FX_RV_LEN
             : rv_lush(f->mode) ? f->lu.clear > 0 || f->lu.quiet < fx_rv_ring(f->mode) * 2
             : f->spu.clear > 0 || f->spu.quiet < FX_RV_LEN * 2;
    case FXT_CHORUS: case FXT_LOFI: case FXT_PHASER: return 1;
    default: return 0;
    }
}

/* ================================================================ master === */
/* the master's knob names, short enough for the knob strip: percussion, melodic, compressor
 * and pump are perc, mel, comp, pump; then the out page's list */
const name_t MS_NAME[NMS] = {NM(low), NM(mid), NM(high), NM(drive), NM(effect), NM(knob_1), NM(knob_2), NM(mix),
                                  NM(drums), NM(melodic), NM(comp), NM(pump), NM(pump_by), NM(release), NM(accent), NM(level),
                                  NM(knob_3), NM(extra_1), NM(extra_2), NM(extra_3), NM(extra_4),
                                  NM(drums), NM(melodic), NM(mix), NM(reso)};

typedef struct { float b0, b1, b2, a1, a2; } biq_t;
typedef struct { float x1, x2, y1, y2; } biqs_t;

/* the master filter (fx.h MS_DFILT ..; LOOM fa088b9): a state-variable filter's states, both sides; its cutoff (log2
 * Hz), damping (1/Q) and wet, gliding once a block (mf_plan); a group's (the drums', the melodic one's) its sends' too
 * (sc: s1's two, s2's); the coefficients now (c: a1 0, none yet; made again only while they glide, never at rest), their
 * step a frame across the plan (dc, while mv), the frames the plan has left */
typedef struct { float a1, a2, a3, cx, c1, c2; } mfc_t;
typedef struct { float ic[4], lc, kc, w; mfc_t c, dc; uint16_t left; uint8_t mv; } mfilt_t;
enum { MFM_OFF, MFM_LP, MFM_HP };

struct master {
    uint8_t pot[MS_DFILT];                    /* the values (MS_*), but the master filters': potx (the four past MS_CX4 in the head would have moved
                                               * every offset of the RAM loop's code: it keeps the parent's) */
    uint8_t mfb;                              /* the busy byte (fx.h MASTER_BUSY_OFF): bit k, filter k's knob off the centre; bit 3 + k, its mode running */
    float gp, gm, glev;                       /* the group and master levels (targets) */
    float gp_c, gm_c, lev_c;                  /* gliding */
    float cg;                                 /* CLIP's drive (1 .. 2.5x); 0: off */
    float cg_c;                               /* its drive gliding there (~10 ms, as the level: a turn stepped it a block
                                               * at a time); 1 at rest when off; 0 until first set (taken at once) */
    /* EQ */
    biq_t eq[3];
    biqs_t eqs[2][3];
    uint8_t eq_on, comp_on;                   /* eq_on: bit b, band b moved off flat (a flat band is not run) */
    /* compressor (X0X's master.c) */
    float thr_db, slope, knee, a_att, a_rel, makeup, gr, ms, a_det, want, g_lin, g_step, gr_view;
    uint8_t cr;
    /* PUMP (X0X's): its depth (dB), its envelope (dB) and the target it rises to; the rise and the release
     * as coefficients of MST_CR samples (it moves where the gain is computed) */
    float pump_db, pump, pump_tgt, a_up, a_down, pump_view;
    float clip_pk, clip_view;         /* CLIP: the block's peak out of its knee; how deep into it, held and falling
                                       * (the Master EQ page) */
    float pg, pg_step;                /* its gain on the groups, ramped as a linear gain over MST_CR samples */
    uint8_t pcr, duck_mel;            /* (the countdown); duck_mel: a kit's hit keyed it, the melodic group ducks alone */
    uint8_t lim_nan;                  /* the limiter saw a NaN (mst_limit) */
#define MST_CR 8                              /* (the gain computed every 8 samples, ramped between: 5.5 kHz) */
    /* limiter (X0X's) */
#define MST_LA 64
    float env, gain, inv_env;
    float la[2 * MST_LA];                     /* (the left side, then the right) */
    int32_t la_pos, hold;
    struct efx_slot *slot;                    /* Master FX: the master's slot, run on the pair after the EQ (0: none) */
    uint8_t mfm[NMF];                         /* the filters' modes running (MFM_*): the drums', the melodic, the mix's */
    mfilt_t mf[NMF];                          /* the drums' filter, the melodic group's, the mix's */
    float sc[2][4];                           /* the groups' sends' states (s1 two, s2 two) */
    uint8_t potx[NMS - MS_DFILT];             /* MS_DFILT .. MS_FRES: the drums', melodic and mix cutoffs, the resonance */
};
_Static_assert(offsetof(struct master, mfb) == MASTER_BUSY_OFF, "fx.h MASTER_BUSY_OFF: the busy byte's place");
_Static_assert(sizeof(struct master) <= MASTER_BYTES, "master_t does not fit MASTER_BYTES");
#ifdef PLAT_HOST
const unsigned master_bytes = sizeof(struct master);
#endif
static inline uint8_t *potp(master_t *m, int p) { return p < MS_DFILT ? &m->pot[p] : &m->potx[p - MS_DFILT]; }
/* a master filter's knob off its dead zone (62..66: MS_FILT_OFF +- 2: off, the stage skipped): the one test, for master_set's busy bit, mf_on and mf_mode */
static inline int mf_knob_on(int v) { return (unsigned)(v - (MS_FILT_OFF - 2)) > 4u; }
static inline int potv(const master_t *m, int p) { return p < MS_DFILT ? m->pot[p] : m->potx[p - MS_DFILT]; }

/* the bus's headroom: the groups enter it 8 dB down, so a project's chords and its kit peak a few dB under full scale
 * before the EQ, the slot, the compressor and the limiter (at unity they peaked at +2 .. +9 dBFS: the limiter always
 * working, the organs audibly squashed; 2026-10-19). The drums and the synths keep their balance; the FM-1's volume
 * makes up the level */
#ifndef MST_HEADROOM                          /* (tests/host/fx_test.sh: 1, the master's mechanics at unity) */
#define MST_HEADROOM 0.4f
#endif
static float level_lin(int v)                 /* 0 .. 100 .. 127: silence, unity (exactly), 2x */
{
    float x = (float)(v < 0 ? 0 : v > 127 ? 127 : v);
    return x <= 100.0f ? x * x * 0.0001f : 1.0f + (x - 100.0f) * (1.0f / 27.0f);
}
static float coef_ms(float t) { return qm_decay(1000.0f / (t * SR)); }
float master_pump_ms(int v) { return 10.0f * fm_exp2f((float)v * (7.229f / 127.0f)); }   /* lint_qm: shown (the page) */   /* X0X's release: 10 .. 1500 */
int master_max(int p) { return p == MS_PUMP_BY ? NPB - 1 : p == MS_PUMP_ACC ? 1 : p == MS_CTYPE ? NEF - 1 : 127; }
/* PUMP's duck rises over this (X0X's MASTER_PUMP_RISE_MS): 12 ms lets the kick's attack through and then ducks;
 * at 3 ms X0X heard a click on every kick */
#define MST_PUMP_RISE_MS 12.0f

/* RBJ: a low shelf, a peak, a high shelf, gain in dB */
static void biq_shelf(biq_t *q, float hz, float db, int high)
{
    float A = qm_exp2(db * (3.3219281f / 40.0f)), w = hz / SR, cs, sn;
    qm_sin_res_cos(w, &sn, &cs);                                 /* (w: turns) */
    float al = sn * 0.5f * 1.4142136f, sa = 2.0f * qm_sqrt(A) * al, ia, c = high ? -cs : cs;
    float a0 = (A + 1.0f) + (A - 1.0f) * c + sa;
    ia = 1.0f / a0;
    q->b0 = A * ((A + 1.0f) - (A - 1.0f) * c + sa) * ia;
    q->b1 = (high ? -2.0f : 2.0f) * A * ((A - 1.0f) - (A + 1.0f) * c) * ia;
    q->b2 = A * ((A + 1.0f) - (A - 1.0f) * c - sa) * ia;
    q->a1 = (high ? 2.0f : -2.0f) * ((A - 1.0f) + (A + 1.0f) * c) * ia;
    q->a2 = ((A + 1.0f) + (A - 1.0f) * c - sa) * ia;
}
static void biq_peak(biq_t *q, float hz, float db, float Q)
{
    float A = qm_exp2(db * (3.3219281f / 40.0f)), w = hz / SR, cs, sn;
    qm_sin_res_cos(w, &sn, &cs);                                 /* (w: turns) */
    float al = sn / (2.0f * Q), ia = 1.0f / (1.0f + al / A);
    q->b0 = (1.0f + al * A) * ia;
    q->b1 = -2.0f * cs * ia;
    q->b2 = (1.0f - al * A) * ia;
    q->a1 = -2.0f * cs * ia;
    q->a2 = (1.0f - al / A) * ia;
}

static void eq_coefs(master_t *m)
{
    float lo = ((float)m->pot[MS_EQ_LO] - 64.0f) * (12.0f / 64.0f);
    float mid = ((float)m->pot[MS_EQ_MID] - 64.0f) * (12.0f / 64.0f);
    float hi = ((float)m->pot[MS_EQ_HI] - 64.0f) * (12.0f / 64.0f);
    biq_shelf(&m->eq[0], 120.0f, lo, 0);
    biq_peak(&m->eq[1], 1000.0f, mid, 0.8f);
    biq_shelf(&m->eq[2], 6000.0f, hi, 1);
    {   /* the bands moved off flat (a flat one is 0 dB: it would only round); one turned on starts from rest */
        uint8_t on = (uint8_t)((m->pot[MS_EQ_LO] != 64) | (m->pot[MS_EQ_MID] != 64) << 1 | (m->pot[MS_EQ_HI] != 64) << 2);
        int b;
        for (b = 0; b < 3; b++)
            if ((on & ~m->eq_on) >> b & 1u) {
                static const biqs_t rest;
                m->eqs[0][b] = rest;
                m->eqs[1][b] = rest;
            }
        m->eq_on = on;
    }
}

/* X0X's one-knob COMP: the threshold falls (-4 .. -32 dB), the ratio climbs (1.5:1 .. 6:1), the
 * makeup follows (0.85 of the reduction at the threshold); attack 2.6 ms, release 106 ms */
static void comp_coefs(master_t *m)
{
    static const float R[6] = {1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f};
    int v = m->pot[MS_COMP], ri = v ? 1 + (int)((float)v * (4.0f / 127.0f) + 0.5f) : 0;
    float x = (float)v * (1.0f / 127.0f), thr = -4.0f - 28.0f * x, mk;
    uint8_t was = m->comp_on;
    mk = ri ? fm_minf(-thr * (1.0f - 1.0f / R[ri]) * 0.85f, 24.0f) : 0.0f;
    m->thr_db = thr;
    m->slope = 1.0f - 1.0f / R[ri];
    m->knee = 6.0f;
    m->a_att = coef_ms(2.6f);
    m->a_rel = coef_ms(106.0f);
    m->a_det = coef_ms(8.0f);
    m->makeup = ri ? qm_db2lin(mk) : 1.0f;              /* (the pump alone: unity under it) */
    m->pump_db = 24.0f * (float)m->pot[MS_PUMP] * (1.0f / 127.0f);
    m->a_up = coef_ms(MST_PUMP_RISE_MS / (float)MST_CR);
    m->a_down = coef_ms(master_pump_ms(m->pot[MS_PUMP_REL]) / (float)MST_CR);
    if (!m->pot[MS_PUMP])
        m->pump = m->pump_tgt = 0.0f;
    m->comp_on = ri != 0;                        /* (the pump is on the groups: process's first loop) */
    if (m->comp_on && !was) {
        m->g_lin = m->makeup;
        m->g_step = 0.0f;
        m->cr = 0;
    }
}

void master_init(master_t *m)
{
    static const uint8_t DEF[NMS] = {64, 64, 64, 0, EF_OFF, 40, 64, 127, 100, 100, 0, 0, PB_KICK, MS_PUMP_REL_DEF, 1, 100,
                                     0, 0, 0, 0, 0, MS_FILT_OFF, MS_FILT_OFF, MS_FILT_OFF, 0};   /* (the nine past sixteen: MSTX's) */
    uint32_t i;
    uint8_t *z = (uint8_t *)m;
    for (i = 0; i < sizeof *m; i++)
        z[i] = 0;
    for (i = 0; i < NMS; i++)
        *potp(m, (int)i) = DEF[i];
    m->gain = 1.0f;
    m->pg = 1.0f;                                /* (the pump's gain: none ducked) */
    m->gp = m->gp_c = m->gm = m->gm_c = MST_HEADROOM;
    m->glev = m->lev_c = 1.0f;
    eq_coefs(m);
    comp_coefs(m);
}

void master_clear(master_t *m)
{
    uint8_t pot[NMS];
    struct efx_slot *slot = m->slot;          /* (the slot is the engine's: master_init does not own it) */
    uint32_t i;
    for (i = 0; i < NMS; i++)
        pot[i] = (uint8_t)potv(m, (int)i);
    master_init(m);
    m->slot = slot;
    for (i = 0; i < NMS; i++)
        master_set(m, (int)i, pot[i]);
}

int master_get(const master_t *m, int p)
{
    return p >= 0 && p < NMS ? potv(m, p) : 0;
}

void master_slot(master_t *m, struct efx_slot *s)
{
    m->slot = s;
}

void master_set(master_t *m, int p, int v)
{
    if (p < 0 || p >= NMS)
        return;
    *potp(m, p) = (uint8_t)(v < 0 ? 0 : v > master_max(p) ? master_max(p) : v);
    if (p <= MS_EQ_HI)
        eq_coefs(m);
    else if (p == MS_CLIP) {
        m->cg = m->pot[p] ? qm_exp2((float)m->pot[p] * (1.3288f / 127.0f)) : 0.0f;   /* 0 .. +8 dB of drive (upstream: at +12 the top
                                                                     * half flattened a mix); 0: the stage skipped */
        if (m->cg_c == 0.0f)                                      /* (a new master: no glide in) */
            m->cg_c = m->cg != 0.0f ? m->cg : 1.0f;
    }
    else if (p <= MS_CMIX || (p >= MS_CK3 && p <= MS_CX4)) {
        /* (the slot's values: the engine hands them to its slot, mst_slot_set) */
    }
    else if (p >= MS_DFILT && p <= MS_FRES) {
        /* (the master filters': the busy byte follows a knob's place; the plan is made at the block's start, master_filters_block) */
        if (p < MS_FRES) {
            const int k = p - MS_DFILT;
            m->mfb = (uint8_t)((m->mfb & ~(1u << k)) | (mf_knob_on(m->potx[k]) ? 1u << k : 0u));
        }
    }
    else if (p == MS_PERC)
        m->gp = level_lin(v) * MST_HEADROOM;
    else if (p == MS_MEL)
        m->gm = level_lin(v) * MST_HEADROOM;
    else if (p == MS_LEVEL)
        m->glev = level_lin(v);
    else
        comp_coefs(m);                                    /* comp, the pump's depth, source, release, accent */
}

/* A signal too quiet for the compressor's curve or CLIP's knee passes the master at one gain: the melodic group's level (the
 * bus's headroom in it), the make-up, the level, CLIP's drive and what the EQ adds where a quiet tail is heard (the mid and
 * high bands; the low shelf's 120 Hz is not). Over 6 dB, by the make-up alone (comp 47 and up) or by all of them, it lifts.
 * The groups' and the mix's filters make up for their resonance and the limiter only turns down */
int master_lifts(const master_t *m)
{
    const int hi = m->pot[MS_EQ_MID] > m->pot[MS_EQ_HI] ? m->pot[MS_EQ_MID] : m->pot[MS_EQ_HI];
    const float eq = hi > 64 ? qm_db2lin((float)(hi - 64) * (12.0f / 64.0f)) : 1.0f;
    return m->makeup > 2.0f || m->gm * m->makeup * m->glev * (m->cg != 0.0f ? m->cg : 1.0f) * eq > 2.0f;
}
float master_gr_db(const master_t *m) { return m->gr_view; }
float master_pump_db(const master_t *m) { return m->pump_view; }
/* CLIP's meter, once a block (engine.c, in the flash: master_process only keeps the block's peak): how deep into the
 * knee that peak went, 0 (under its 0.5: untouched) .. 1 (at its 0.8 ceiling), held and falling (~130 ms to half at the
 * engine's 256-frame block: a hit stays long enough to read) */
float master_clip_depth(master_t *m)
{
    float d = m->cg != 0.0f ? fm_clampf((m->clip_pk - 0.5f) * (1.0f / 0.3f), 0.0f, 1.0f) : 0.0f;
    m->clip_view = d > m->clip_view ? d : m->clip_view * 0.97f;
    return m->clip_view;
}

void master_key(master_t *m, int src, int vel, int kit)
{
    float t;
    if (!m->pot[MS_PUMP] || src != m->pot[MS_PUMP_BY])
        return;
    t = m->pot[MS_PUMP_ACC] ? m->pump_db * (0.5f + 0.5f * (float)(vel < 0 ? 0 : vel > 127 ? 127 : vel) * (1.0f / 127.0f))
                            : m->pump_db;                   /* an accented hit pumps deeper (X0X: 0.5 .. 1) */
    if (t > m->pump_tgt)
        m->pump_tgt = t;
    m->duck_mel = (uint8_t)(kit != 0);           /* a kick (a kit's hit) ducks the rest, never itself */
}

static inline float gr_of(const master_t *m, float lv)       /* the static curve, soft knee (dB) */
{
    float over = lv - m->thr_db, h = 0.5f * m->knee;
    if (over <= -h)
        return 0.0f;
    if (over >= h)
        return m->slope * over;
    over += h;
    return m->slope * over * over / (2.0f * m->knee);
}
/* The master's two per-sample curves (the soft ceiling, CLIP's knee) run on a cheap rational in place of tanh (owner,
 * 2026-12-03: cheap forms on the hot path, accurate ones where accuracy is critical -- tuning, filter coefficients):
 * t(x) = x (27 + x^2) / (27 + 9 x^2) for x < 3, 1 from there -- odd-order, monotonic, C1 at x = 3 (value 1, slope 0), one
 * divide where fm_tanhf was an exp2 and a divide. Its worst miss of tanh is 2.35e-2 (x ~ 1.57),
 * so at the output the knee's is 0.3 x that (-43 dBFS) and the ceiling's 0.11 x that (-52 dBFS). The ceiling and the knee reach
 * their 1.0 and 0.8 exactly, which tanh never did. Pinned in tests/host/fx_test.c. */
static inline float tanh_cheap(float x)                      /* x >= 0 */
{
    float x2;
    if (x >= 3.0f)
        return 1.0f;
    x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
/* a sample past at, rounded towards at + span (per: 1 / span); one copy, for the few samples that get there */
static __attribute__((noinline)) float mst_bend(float s, float at, float span, float per)
{
    const float a = at + span * tanh_cheap((fm_fabsf(s) - at) * per);
    return s > 0.0f ? a : -a;
}
static inline float soft_ceiling(float s)
{
    return __builtin_expect(fm_fabsf(s) > 0.89f, 0) ? mst_bend(s, 0.89f, 0.11f, 9.0f) : s;
}
/* CLIP: a symmetric soft knee, flat to 0.5, then rounding towards the limiter's 0.8 (odd harmonics only) */
static inline float clip_knee(float s)
{
    return fm_fabsf(s) > 0.5f ? mst_bend(s, 0.5f, 0.3f, 1.0f / 0.3f) : s;
}
#ifdef PLAT_HOST
float fx_host_clip_knee(float s) { return clip_knee(s); }
float fx_host_soft_ceiling(float s) { return soft_ceiling(s); }
#endif
static inline float glide1(float cur, float tgt)             /* a level knob: ~10 ms, then exact */
{
    if (cur == tgt)
        return cur;
    cur += (tgt - cur) * 0.0022651f;
    return fm_fabsf(tgt - cur) < 1e-5f ? tgt : cur;
}
static __attribute__((noinline)) float mst_glide(float cur, float tgt) { return glide1(cur, tgt); }   /* (one copy) */

#ifdef PLAT_HOST
HOST_INSTR int fx_host_stage = 9;             /* the host's taps (host.c LOOM_MST): 0 the groups only, 1 + EQ, 2 + the slot,
                                               * 3 + comp and level, else all (the limiter) */
#define STAGE(k) (fx_host_stage >= (k))
HOST_INSTR int fx_host_sleepless;             /* the host's master never rests (fx_test's reference), nor FX_RESTS' stages, */
HOST_INSTR uint32_t fx_host_rests[4];         /* and the stretches rested: the front, the back, the mix path's compressor, a filter's pair */
#define MST_RESTS(k, is) (!fx_host_sleepless && STAGE(4) && (is) && ++fx_host_rests[k])
#else
#define STAGE(k) 1
#define MST_RESTS(k, is) (is)
#endif
/* two buffers of +0.0 alone, by their bits (a -0.0 is not silence here: a stage may give +0.0 for it); four frames a
 * turn, left at the first that is not. For a master at rest: with sound nothing gets here (master_process_core) */
static __attribute__((noinline)) int mst_hush(const float *a, const float *b, uint32_t n)
{
    const fm_bits_t *p = (const fm_bits_t *)(const void *)a, *q = (const fm_bits_t *)(const void *)b;
    for (; n >= 4; n -= 4, p += 4, q += 4)
        if (p[0].u | p[1].u | p[2].u | p[3].u | q[0].u | q[1].u | q[2].u | q[3].u)
            return 0;
    for (; n; n--)
        if (p++->u | q++->u)
            return 0;
    return 1;
}
/* one biquad over one side of a block, its state in registers, two samples a turn (the first one's input and output are
 * the second's history as they stand) */
static __attribute__((noinline)) void biq_block(const biq_t *q, biqs_t *st, float *x, uint32_t n)
{
    const float b0 = q->b0, b1 = q->b1, b2 = q->b2, a1 = q->a1, a2 = q->a2;
    float x1 = st->x1, x2 = st->x2, y1 = st->y1, y2 = st->y2;
    for (; n >= 2; n -= 2, x += 2) {
        float in = x[0], y = b0 * in + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x[0] = y;
        y2 = fm_flush(y);
        x2 = in;
        in = x[1];
        y = b0 * in + b1 * x2 + b2 * x1 - a1 * y2 - a2 * y1;
        x[1] = y;
        y1 = fm_flush(y);
        x1 = in;
    }
    if (n) {
        const float in = x[0], y = b0 * in + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x[0] = y;
        x2 = x1;
        x1 = in;
        y2 = y1;
        y1 = fm_flush(y);
    }
    st->x1 = x1;
    st->x2 = x2;
    st->y1 = y1;
    st->y2 = y2;
}
#define MF_LP_TOP 14.2877123f                 /* log2 20000: the low-pass's open end (61) */
#define MF_LP_OCT (8.38082178f / 61.0f)       /* down to 60 Hz at 0 */
#define MFM_HP_BOT 4.32192809f                 /* log2 20: the high-pass's open end (67) */
#define MFM_HP_OCT (8.64385619f / 60.0f)       /* up to 8 kHz at 127 */
static int mf_mode(int v) { return !mf_knob_on(v) ? MFM_OFF : v < MS_FILT_OFF ? MFM_LP : MFM_HP; }
static float mf_log2hz(int v)
{
    return v < MS_FILT_OFF ? MF_LP_TOP - (float)(MS_FILT_OFF - 3 - v) * MF_LP_OCT
                           : MFM_HP_BOT + (float)(v - (MS_FILT_OFF + 3)) * MFM_HP_OCT;
}
static float mf_k(int r) { return 1.41421356f * (1.0f - 0.9f * (1.0f / 127.0f) * (float)r); }   /* 1/Q: 0.71 .. 7.1 */
float master_filter_hz(int v)
{
    const int md = mf_mode(v);
    return md == MFM_OFF ? 0.0f : (md == MFM_HP ? -1.0f : 1.0f) * fm_exp2f(mf_log2hz(v));   /* lint_qm: shown (the page) */
}
float master_filter_db(int v, int r, float hz)
{
    const int md = mf_mode(v);
    float x, x2, k, g2;
    if (md == MFM_OFF)
        return 0.0f;
    x = hz * fm_exp2f(-mf_log2hz(v));                  /* lint_qm: the page's picture, drawn */
    x2 = x * x;
    k = mf_k(r);
    g2 = (md == MFM_HP ? x2 * x2 : 1.0f) * k * 0.70710678f / ((1.0f - x2) * (1.0f - x2) + k * k * x2);
    return 3.0103f * fm_log2f(g2 + 1e-12f);            /* lint_qm: the page's picture, drawn */
}
/* tan(x) on [0, 1.43] (the cutoffs up to 20 kHz): Pade's [5/4], within 0.01 % up to 8 kHz, 0.1 % at 20 kHz (the
 * low-pass's open end); one division (fm_tanf's two sines and a division, at each plan of a moving filter) */
static inline float mf_tan(float x)
{
    const float x2 = x * x;
    return x * (945.0f + x2 * (-105.0f + x2)) / (945.0f + x2 * (-420.0f + x2 * 15.0f));
}
/* the coefficients (Cytomic's SVF: a1..a3) and the output's mix of the input and the two states, from the cutoff, the
 * damping and the wet: low-pass v2, high-pass x - k v1 - v2; the wet's level made up for the resonance (sqrt(k /
 * sqrt 2): unity at none, -10 dB at the most, its peak then +7 dB) */
static void mf_coefs(mfc_t *c, const mfilt_t *f, int mode)
{
    const float g = mf_tan(FM_PI * (1.0f / SR) * qm_exp2(f->lc)), wc = f->w * qm_sqrt(f->kc * 0.70710678f);
    c->a1 = 1.0f / (1.0f + g * (g + f->kc));
    c->a2 = g * c->a1;
    c->a3 = g * c->a2;
    if (mode == MFM_HP) {
        c->cx = 1.0f - f->w + wc;
        c->c1 = -wc * f->kc;
        c->c2 = -wc;
    } else {
        c->cx = 1.0f - f->w;
        c->c1 = 0.0f;
        c->c2 = wc;
    }
}
/* a filter's plan over the next n frames (a block: master_filters_block; or a stretch the plan did not cover): its
 * cutoff and damping glide as the master's levels do (~10 ms), its wet in 10 ms straight, the coefficients from where
 * they are to there, a step a frame (mf_pair). Another mode (or off) while it sounds: it fades out first, then the new
 * one fades in from its open end, its states at rest */
static void mf_plan(mfilt_t *f, uint8_t *mode, int v, int r, float *sc, uint32_t n)
{
    const int want = mf_mode(v);
    float lt = mf_log2hz(v), kt = mf_k(r), wt = 1.0f;
    const float a = fm_minf((float)n * 0.0022651f, 1.0f), wa = (float)n * (1.0f / 441.0f);
    if (want != *mode && f->w == 0.0f) {         /* (faded out, or never in: the one wanted, from its open end) */
        *mode = (uint8_t)want;
        f->ic[0] = f->ic[1] = f->ic[2] = f->ic[3] = 0.0f;
        if (sc)
            sc[0] = sc[1] = sc[2] = sc[3] = 0.0f;
        f->lc = want == MFM_HP ? MFM_HP_BOT : MF_LP_TOP;
        f->kc = kt;
        f->c.a1 = 0.0f;
    }
    f->left = (uint16_t)n;
    f->mv = 0;
    if (*mode == MFM_OFF)
        return;
    if (want != *mode) {                         /* (fading out where it is) */
        lt = f->lc;
        kt = f->kc;
        wt = 0.0f;
    }
    if (f->c.a1 == 0.0f)                         /* (fresh: from here) */
        mf_coefs(&f->c, f, *mode);
    if (f->lc != lt || f->kc != kt || f->w != wt) {
        const float dl = lt - f->lc, dk = kt - f->kc, inv = 1.0f / (float)n;
        mfc_t e;
        f->lc = fm_fabsf(dl) < 0.002f ? lt : f->lc + dl * a;
        f->kc = fm_fabsf(dk) < 0.0005f ? kt : f->kc + dk * a;
        f->w = f->w < wt ? fm_minf(f->w + wa, wt) : fm_maxf(f->w - wa, wt);
        mf_coefs(&e, f, *mode);
        f->dc = (mfc_t){(e.a1 - f->c.a1) * inv, (e.a2 - f->c.a2) * inv, (e.a3 - f->c.a3) * inv,
                        (e.cx - f->c.cx) * inv, (e.c1 - f->c.c1) * inv, (e.c2 - f->c.c2) * inv};
        f->mv = 1;
    }
}
/* one filter's coefficients over n frames on two signals in place (the pair, or a group's two sends, mono each: their
 * states s[4]): moving, they step every 16 frames (each piece at its middle's values; 0.36 ms), every 4 while the
 * output's mix moves too (the resonance's make-up, a fade: in 16-frame steps a resonance turned clicked, slew_test
 * +4.6 dB; in 4, -0.4, as a ramp a frame), else the one set. lp: a low-pass's (c1 0: the band-pass state not in the
 * output; a register fewer, the loop's coefficients stay in them) */
static inline __attribute__((always_inline)) void mf_pair_k(const mfilt_t *f, float *X, float *Y, float *s,
                                                             uint32_t n, const int lp)
{
    float l1 = s[0], l2 = s[1], r1 = s[2], r2 = s[3];
    const uint32_t pc = f->dc.cx != 0.0f || f->dc.c1 != 0.0f || f->dc.c2 != 0.0f ? 4u : 16u;
    uint32_t i = 0;
    while (i < n) {
        const uint32_t e = f->mv && n - i > pc ? i + pc : n;
        const float t = f->mv ? (float)i + 0.5f * (float)(e - i) : 0.0f;
        const float a1 = f->c.a1 + f->dc.a1 * t, a2 = f->c.a2 + f->dc.a2 * t, a3 = f->c.a3 + f->dc.a3 * t;
        const float cx = f->c.cx + f->dc.cx * t, c1 = f->c.c1 + f->dc.c1 * t, c2 = f->c.c2 + f->dc.c2 * t;
        for (; i < e; i++) {
            const float xl = X[i], xr = Y[i];
            const float v3 = xl - l2, w3 = xr - r2;
            const float v1 = a1 * l1 + a2 * v3, w1 = a1 * r1 + a2 * w3;
            const float v2 = l2 + a2 * l1 + a3 * v3, w2 = r2 + a2 * r1 + a3 * w3;
            l1 = 2.0f * v1 - l1;
            l2 = 2.0f * v2 - l2;
            r1 = 2.0f * w1 - r1;
            r2 = 2.0f * w2 - r2;
            X[i] = lp ? cx * xl + c2 * v2 : cx * xl + c1 * v1 + c2 * v2;
            Y[i] = lp ? cx * xr + c2 * w2 : cx * xr + c1 * w1 + c2 * w2;
        }
    }
    s[0] = fm_flush(l1);
    s[1] = fm_flush(l2);
    s[2] = fm_flush(r1);
    s[3] = fm_flush(r2);
}
static void mf_pair(const mfilt_t *f, float *X, float *Y, float *s, uint32_t n)
{
    if (f->c.c1 == 0.0f && (!f->mv || f->dc.c1 == 0.0f))
        mf_pair_k(f, X, Y, s, n, 1);
    else
        mf_pair_k(f, X, Y, s, n, 0);
}
/* two signals silent over n frames and their states at rest (a group's sends: nothing to filter) */
static int mf_quiet(const float *a, const float *b, const float *s, uint32_t n)
{
    if (s[0] != 0.0f || s[1] != 0.0f || s[2] != 0.0f || s[3] != 0.0f)
        return 0;
    for (uint32_t i = 0; i < n; i++)
        if (a[i] != 0.0f || b[i] != 0.0f)
            return 0;
    return 1;
}
/* one filter over a stretch (in place, both sides; L may be R; S1, S2 the sends, mono, sc their states: 0 none): v its
 * knob, r its resonance (MS_*). Runs from the flash (only while it is on or fading), on the block's plan (else one of
 * its own: a filter turned on within a block, a stretch past the plan); the sends on the pair's coefficients */
#ifdef PLAT_HOST
HOST_INSTR static uint8_t mf_sends_ran;          /* (host: mf_run's last stretch filtered its sends; master_filter_sends) */
#endif
static void mf_run(mfilt_t *f, uint8_t *mode, int v, int r, float *L, float *R, float *S1, float *S2, float *sc,
                   uint32_t n)
{
#ifdef PLAT_HOST
    mf_sends_ran = 0;
#endif
    if (*mode == MFM_OFF || f->left < n)
        mf_plan(f, mode, v, r, sc, n);
    if (*mode == MFM_OFF)
        return;
    if (S1 && !mf_quiet(S1, S2, sc, n)) {
        mf_pair(f, S1, S2, sc, n);
#ifdef PLAT_HOST
        mf_sends_ran = 1;
#endif
    }
    if (!MST_RESTS(3, f->ic[0] == 0.0f && mst_hush(f->ic, f->ic + 2, 2) && mst_hush(L, R, n)))   /* (silence through a filter at rest) */
        mf_pair(f, L, R, f->ic, n);
    f->left = (uint16_t)(f->left - n);
    if (f->mv) {
        const float k = (float)n;
        f->c.a1 += f->dc.a1 * k;
        f->c.a2 += f->dc.a2 * k;
        f->c.a3 += f->dc.a3 * k;
        f->c.cx += f->dc.cx * k;
        f->c.c1 += f->dc.c1 * k;
        f->c.c2 += f->dc.c2 * k;
    }
}
/* filter k (MF_*) wanted on (its knob off the centre) or still running (fading out) */
static inline int mf_on(const master_t *m, int k)
{
    return m->mfm[k] != MFM_OFF || mf_knob_on(m->potx[k]);
}
static inline void mf_sync(master_t *m)           /* the busy byte's running bits, from the modes now */
{
    m->mfb = (uint8_t)((m->mfb & 7u) | ((m->mfm[0] != MFM_OFF) | (m->mfm[1] != MFM_OFF) << 1 | (m->mfm[2] != MFM_OFF) << 2) << 3);
}
int master_group_on(const master_t *m, int k) { return k >= 0 && k < MF_MIX && mf_on(m, k); }
#ifdef PLAT_HOST
HOST_INSTR static uint8_t mf_sends_last[MF_MIX]; /* (host: each group's last stretch, its sends filtered or skipped as quiet) */
int master_filter_sends(int k) { return k >= 0 && k < MF_MIX && mf_sends_last[k]; }
int master_filter_running(const master_t *m, int k)
{
    return k < 0 || k >= NMF ? MFM_OFF : m->mfm[k] != MFM_OFF ? m->mfm[k] : mf_mode(m->potx[k]);
}
#endif
void master_filters_block(master_t *m, uint32_t n)
{
    for (int k = 0; k < NMF; k++)
        if (mf_on(m, k))
            mf_plan(&m->mf[k], &m->mfm[k], m->potx[k], m->potx[3], k < MF_MIX ? m->sc[k] : 0, n);
    mf_sync(m);
}
void master_group_filter(master_t *m, int k, float *l, float *r, float *s1, float *s2, uint32_t n)
{
    if (master_group_on(m, k))
    {
        mf_run(&m->mf[k], &m->mfm[k], m->potx[k], m->potx[3], l, r, s1, s2, s1 ? m->sc[k] : 0, n);
#ifdef PLAT_HOST
        mf_sends_last[k] = mf_sends_ran;
#endif
        mf_sync(m);
    }
}
/* the mix's filter over a stretch when it is on (the flash: mix_post calls it after pass 1) */
static void mf_stage(master_t *m, float *L, float *R, uint32_t n)
{
    if (mf_on(m, MF_MIX))
    {
        mf_run(&m->mf[MF_MIX], &m->mfm[MF_MIX], m->potx[MF_MIX], m->potx[3], L, R, 0, 0, 0, n);
        mf_sync(m);
    }
}
/* the master's dB and level once every MST_CR samples, out of line (in the RAM beside master_process_core: tools/
 * size_fns.py RAM_DSP) */
static __attribute__((noinline)) float mst_log2(float x) { return qm_log2(x); }
static __attribute__((noinline)) float mst_db2lin(float db) { return qm_db2lin(db); }
/* ---- the master's stages, each a pass over the block in place (docs/performance.md): the groups into the bus,
 * the EQ's bands (biq_block), the compressor, the level, CLIP and the limiter. No stage reads a later one's output, so
 * they part anywhere; within one, the detector and the gain it makes stay together where the gain is read back. A gain on
 * its way is taken a sample at a time (a stretch of one), at rest over the whole stretch; one is at rest too where its
 * glide no longer moves it (near 1 and over, a float's step stops it some 1e-5 short of the target). */

/* a gain's step a sample, there over MST_CR of them (the compressor's and the pump's) */
static inline float ramp_step(float to, float from) { return (to - from) * (1.0f / MST_CR); }
/* the compressor: the level, a mean square over ~8 ms of both sides, x2 so a sine reads its peak; the static curve every
 * MST_CR samples; the reduction smoothed (attack / release) and ramped as a linear gain (X0X's master.c: read every
 * sample, the gain chased each cycle of a bass). A stretch of the curve at a time: the reduction's steps, then the
 * samples. Each is read a turn early, for the level: the curve reads it with the stretch's first sample in. Returns the
 * block's largest reduction */
static __attribute__((noinline)) float mst_comp(master_t *m, float *l, float *r, uint32_t n)
{
    const float a_det = m->a_det, c_det = 1.0f - a_det;
    float ms = m->ms, g_lin = m->g_lin, g_step = m->g_step, gr = m->gr, grmax = 0.0f, s, t;
    uint32_t cr = m->cr;
    if (!n)
        return 0.0f;
    s = *l;
    t = *r;
    ms = fm_flush(a_det * ms + 0.5f * (c_det * s * s + c_det * t * t));
    for (;;) {
        const int curve = cr == 0;
        uint32_t k, j;
        if (curve) {
            const float lv = 2.0f * ms;
            m->want = (lv > 1e-12f && m->slope > 0.0f) ? gr_of(m, 3.0103f * mst_log2(lv)) : 0.0f;
            cr = MST_CR;
        }
        k = cr < n ? cr : n;
        {
            /* the reduction's k steps towards want, all one way: a step keeps the order of its inputs, so the steps
             * run one way too, the first and the last are their ends, and if the last has not crossed want none did */
            const float want = m->want;
            const int rise = want > gr;
            const float c = rise ? m->a_att : m->a_rel, p = (1.0f - c) * want, first = c * gr + p;
            float g = first;
            if (k == MST_CR) {
                g = c * g + p;
                g = c * g + p;
                g = c * g + p;
                g = c * g + p;
                g = c * g + p;
                g = c * g + p;
                g = c * g + p;
            } else {
                for (j = 1; j < k; j++)
                    g = c * g + p;
            }
            grmax = fm_maxf(first, grmax);
            if ((want > g) == rise) {
                grmax = fm_maxf(g, grmax);
                gr = g;
            } else {                              /* (crossed: a step at a time, each its own way) */
                gr = first;
                for (j = 1; j < k; j++) {
                    const float q = want > gr ? m->a_att : m->a_rel;
                    gr = q * gr + (1.0f - q) * want;
                    grmax = fm_maxf(gr, grmax);
                }
            }
            if (curve)
                g_step = ramp_step(m->makeup * mst_db2lin(-first), g_lin);
        }
        cr -= k;
        n -= k;
        for (j = n ? k : k - 1; j; j--) {
            g_lin += g_step;
            *l++ = s * g_lin;
            *r++ = t * g_lin;
            s = *l;
            t = *r;
            ms = fm_flush(a_det * ms + 0.5f * (c_det * s * s + c_det * t * t));
        }
        if (!n)
            break;
    }
    g_lin += g_step;                              /* (the block's last sample: none after it to read) */
    *l = s * g_lin;
    *r = t * g_lin;
    m->ms = ms;
    m->g_lin = g_lin;
    m->g_step = g_step;
    m->gr = gr;
    m->cr = (uint8_t)cr;
    return grmax;
}
/* on silence it stays as it is, but for the countdown (the caller's): no level, the reduction let go (0, or a float's step
 * from there no longer moves it), and the ramp's step rounds to nothing, now and as the next curve makes it */
static int comp_rests(const master_t *m)
{
    return m->ms == 0.0f && m->want == 0.0f && m->a_rel * m->gr == m->gr && m->g_lin + m->g_step == m->g_lin &&
           ramp_step(m->makeup * mst_db2lin(-m->gr), m->g_lin) == m->g_step;
}
/* the level; at rest at 1 there is nothing to do, at rest elsewhere two frames a turn */
static __attribute__((noinline)) float mst_level(float *l, float *r, uint32_t n, float lev, const float glev)
{
    if (lev == 1.0f && glev == 1.0f)
        return lev;
    while (n) {
        const float to = lev == glev ? lev : mst_glide(lev, glev);
        if (to != lev || n == 1) {
            lev = to;
            *l++ *= lev;
            *r++ *= lev;
            n--;
            continue;
        }
        for (; n >= 2; n -= 2, l += 2, r += 2) {
            l[0] *= lev;
            r[0] *= lev;
            l[1] *= lev;
            r[1] *= lev;
        }
    }
    return lev;
}
/* CLIP: the drive into the knee, before the limiter. Two frames a turn while neither side of them reaches the knee
 * (0.5; a NaN's bits are over it too), else clip_bend on them */
static __attribute__((noinline)) void clip_bend(float *l, float *r, uint32_t n, const float g)
{
    for (; n; n--) {
        const float s = clip_knee(*l * g), t = clip_knee(*r * g);
        *l++ = s;
        *r++ = t;
    }
}
static inline uint32_t abs_bits(float x) { fm_bits_t b; b.f = x; return b.u & 0x7FFFFFFFu; }
static inline uint32_t umax(uint32_t a, uint32_t b) { return a > b ? a : b; }
static __attribute__((noinline)) float mst_clip(float *l, float *r, uint32_t n, float cgc, const float cgt)
{
    while (n && cgc != cgt) {
        const float to = mst_glide(cgc, cgt);
        if (to == cgc)
            break;
        cgc = to;
        clip_bend(l++, r++, 1, cgc);
        n--;
    }
    for (; n >= 2; n -= 2, l += 2, r += 2) {
        const float s = l[0] * cgc, t = r[0] * cgc, u = l[1] * cgc, v = r[1] * cgc;
        if (__builtin_expect(umax(umax(abs_bits(s), abs_bits(t)), umax(abs_bits(u), abs_bits(v))) > 0x3F000000u, 0)) {
            clip_bend(l, r, 2, cgc);
            continue;
        }
        l[0] = s;
        r[0] = t;
        l[1] = u;
        r[1] = v;
    }
    if (n)
        clip_bend(l, r, 1, cgc);
    return cgc;
}
/* X0X's limiter: a peak is seen MST_LA samples before it comes out of the line; the gain eases down over those samples
 * and holds for them. A stretch ends where the line wraps. While the envelope is not over LIM_AT the gain's target is 1
 * and nothing else of the envelope is heard, so a stretch without a sample over LIM_AT only passes the line at the gain
 * (lim_rest, or lim_ease while that gain still moves: the envelope waits as it is; the line holds nothing over LIM_AT then, so the ceiling is not reached either).
 * From the first sample over it, lim_work: the line's step, then the envelope, the gain and the ceiling over what it gave.
 * A NaN hides its frame's other side from the envelope: from there on lim_work alone, until the master is cleared (the
 * engine does: a block with a NaN is silenced and healed). All keep the block's peak for CLIP's meter */
#define LIM_AT 0.8f
#define LIM_BITS 0x3F4CCCCDu                  /* its bits */
static __attribute__((noinline)) uint32_t lim_rest(const float *l, const float *r, float *ol, float *or_, float *la,
                                                   uint32_t n, const float g, float *pkp)
{
    uint32_t pk = 0, left = n;                    /* (the peak as its bits: their order is the values', a NaN over all) */
    fm_bits_t b;
    for (; left >= 2; left -= 2, l += 2, r += 2, la += 2, ol += 2, or_ += 2) {
        const float s = l[0], t = r[0], u = l[1], v = r[1];
        const uint32_t a = umax(umax(abs_bits(s), abs_bits(t)), umax(abs_bits(u), abs_bits(v)));
        float d, e;
        if (__builtin_expect(a > LIM_BITS, 0))
            break;
        pk = umax(pk, a);
        d = la[0];
        la[0] = s;
        e = la[1];
        la[1] = u;
        ol[0] = d * g;
        ol[1] = e * g;
        d = la[MST_LA];
        la[MST_LA] = t;
        e = la[MST_LA + 1];
        la[MST_LA + 1] = v;
        or_[0] = d * g;
        or_[1] = e * g;
    }
    b.u = pk;
    *pkp = fm_maxf(*pkp, b.f);
    return n - left;
}
/* the same while the gain still eases back to 1 */
static __attribute__((noinline)) uint32_t lim_ease(const float *l, const float *r, float *ol, float *or_, float *la,
                                                   uint32_t n, float *gp, float *pkp)
{
    uint32_t pk = 0, left = n;
    float g = *gp;
    fm_bits_t b;
    for (; left; left--) {
        const float s = *l++, t = *r++;
        const uint32_t a = umax(abs_bits(s), abs_bits(t));
        float d;
        if (__builtin_expect(a > LIM_BITS, 0))
            break;
        pk = umax(pk, a);
        g += (1.0f - g) * 0.002f;
        d = la[0];
        la[0] = s;
        *ol++ = d * g;
        d = la[MST_LA];
        la[MST_LA] = t;
        la++;
        *or_++ = d * g;
    }
    *gp = g;
    b.u = pk;
    *pkp = fm_maxf(*pkp, b.f);
    return n - left;
}
static __attribute__((noinline)) void lim_line(const float *l, const float *r, float *ol, float *or_, float *la, uint32_t n)
{
    for (; n; n--) {
        const float s = *l++, t = *r++, d = la[0], e = la[MST_LA];
        la[0] = s;
        la[MST_LA] = t;
        la++;
        *ol++ = d;
        *or_++ = e;
    }
}
static __attribute__((noinline)) float lim_work(master_t *m, const float *la, float *ol, float *or_, uint32_t n, float pk)
{
    float env = m->env, inv_env = m->inv_env, gain = m->gain;
    int32_t hold = m->hold;
    for (; n; n--) {
        const float a = fm_maxf(fm_fabsf(la[0]), fm_fabsf(la[MST_LA]));
        float w = 1.0f;
        la++;
        if (__builtin_expect(!(a <= pk), 0)) {    /* (CLIP's meter: the block's peak out of its knee) */
            pk = a;
            if (a != a)
                m->lim_nan = 1;
        }
        if (__builtin_expect(a >= env, 0)) {
            env = a;
            hold = MST_LA;
            inv_env = a > LIM_AT ? 1.0f / a : 0.0f;
        } else if (__builtin_expect(hold != 0, 0)) {
            hold--;
        } else {
            env *= 0.99985f;
            inv_env *= 1.0001500225f;
        }
        if (env > LIM_AT)
            w = LIM_AT * inv_env;
        gain += (w - gain) * (w < gain ? (5.0f / MST_LA) : 0.002f);
        *ol = soft_ceiling(*ol * gain);
        *or_ = soft_ceiling(*or_ * gain);
        ol++;
        or_++;
    }
    m->env = env;
    m->inv_env = inv_env;
    m->gain = gain;
    m->hold = hold;
    return pk;
}
/* the gain back at 1, or as near as its steps bring it */
static inline int lim_eased(float gain) { return gain + (1.0f - gain) * 0.002f == gain; }
#ifdef PLAT_HOST
void fx_host_lim_unheard(master_t *m)
{
    if (m->env <= LIM_AT) {
        m->env = m->inv_env = 0.0f;
        m->hold = 0;
    }
}
#endif
static __attribute__((noinline)) float mst_limit(master_t *m, const float *l, const float *r, float *ol, float *or_, uint32_t n)
{
    float pk = 0.0f;
    while (n) {
        float *la = m->la + m->la_pos;
        const uint32_t to = MST_LA - (uint32_t)m->la_pos, k = to < n ? to : n;
        uint32_t i = 0;
        if (m->env <= LIM_AT && m->gain <= 1.0f && !m->lim_nan && STAGE(4)) {
            if (lim_eased(m->gain))
                i = lim_rest(l, r, ol, or_, la, k, m->gain, &pk);
            else
                i = lim_ease(l, r, ol, or_, la, k, &m->gain, &pk);
        }
        if (i < k) {
            lim_line(l + i, r + i, ol + i, or_ + i, la + i, k - i);
            if (STAGE(4))                         /* (a tap before the limiter, host only: the bus as it comes, unlimited) */
                pk = lim_work(m, la + i, ol + i, or_ + i, k - i, pk);
        }
        m->la_pos = (m->la_pos + (int32_t)k) & (MST_LA - 1);
        l += k;
        r += k;
        ol += k;
        or_ += k;
        n -= k;
    }
    return pk;
}
/* ---- the mix's filter, outside master_process_core ----
 * While the mix's filter is on or fading, master_process_mix runs the core with the compressor off and the level at rest
 * (comp_on 0, glev and lev_c exactly 1.0: its stages after the slot are then CLIP and the limiter) and puts pass 1 (the
 * compressor and the level, mst_comp and mst_level) and the filter between the master's slot and them: efx_slot_run_master
 * calls mix_post after the master's slot (efx.c efx_post), inside the core, at the point the filter belongs. Pass 1 reads
 * the real comp_on / glev / level from mxc. tests/host/fx_test.c "mfilt_identity mix + compressor" holds the two orders
 * to each other. */
static struct { master_t *m; int comp_on; float glev, lev, grmax; } mxc;   /* (the one master's, as the engine runs it: one mix path at a time) */
#ifdef PLAT_HOST
HOST_INSTR uint32_t master_mix_runs, master_mix_miss; /* the mix path's blocks, and those in which the hook did not run exactly once (the compressor and the level
                                                       * would be dropped): fx_test fails on a miss; host only, nothing on the device's audio path */
HOST_INSTR static uint32_t mix_fired;
#endif
static void mix_post(efx_slot_t *sl, float *l, float *r, int n)
{
    (void)sl;
    if (mxc.comp_on && STAGE(3)) {
        if (MST_RESTS(2, mxc.m->clip_pk == 0.0f && comp_rests(mxc.m) && mst_hush(l, r, (uint32_t)n))) {   /* (mst_back_rests') */
            mxc.m->cr = (uint8_t)((mxc.m->cr - (uint32_t)n) & (MST_CR - 1));
            mxc.grmax = mxc.m->gr;
        } else
            mxc.grmax = mst_comp(mxc.m, l, r, (uint32_t)n);
    }
    mxc.lev = mst_level(l, r, (uint32_t)n, mxc.lev, mxc.glev);
#ifdef PLAT_HOST
    mix_fired++;
#endif
    mf_stage(mxc.m, l, r, (uint32_t)n);
}
#ifdef PLAT_HOST
static uint8_t mx_dummy[EFX_SLOT_BYTES] __attribute__((aligned(8)));   /* (a master with no slot bound: an empty one carries the hook) */
#endif
void master_process_mix(master_t *m, float *perc_l, float *perc_r, float *mel_l, float *mel_r, float *out_l,
                        float *out_r, uint32_t n)
{
    struct efx_slot *real = m->slot;
    const float gr_view = m->gr_view;
    const int comp_on = m->comp_on;
    const float glev = m->glev, lev = m->lev_c;
#ifdef PLAT_HOST
    if (!real)
        m->slot = (struct efx_slot *)(void *)mx_dummy;
#endif
    if (!m->slot) {                              /* (the engine binds the master's slot at its init (engine_init: master_slot), so on the device
                                                  * this never happens; if it did, the core runs alone and the mix's filter stays off. Nothing
                                                  * else skips the hook: on the host a STAGE(2)-false tap (host.c LOOM_MST raw / eq) skips the
                                                  * slot, and the core then calls the hook itself) */
        master_process_core(m, perc_l, perc_r, mel_l, mel_r, out_l, out_r, n);
        return;
    }
    mxc.m = m;
    mxc.comp_on = comp_on;
    mxc.glev = glev;
    mxc.lev = lev;
    mxc.grmax = 0.0f;
#ifdef PLAT_HOST
    mix_fired = 0;
#endif
    m->comp_on = 0;
    m->glev = 1.0f;
    m->lev_c = 1.0f;
    efx_post_slot = m->slot;
    efx_post = mix_post;
    master_process_core(m, perc_l, perc_r, mel_l, mel_r, out_l, out_r, n);
    efx_post_slot = 0;
#ifdef PLAT_HOST
    master_mix_runs++;
    master_mix_miss += mix_fired != 1;
#endif
    m->slot = real;
    m->comp_on = (uint8_t)comp_on;
    m->glev = glev;
    m->lev_c = mxc.lev;
    m->gr_view = mxc.grmax > gr_view ? mxc.grmax : gr_view * 0.93f;   /* (the core saw a reduction of 0: its own decay is undone) */
}
void master_process(master_t *m, float *perc_l, float *perc_r, float *mel_l, float *mel_r, float *out_l, float *out_r,
                    uint32_t n)
{
    if (mf_on(m, MF_MIX))
        master_process_mix(m, perc_l, perc_r, mel_l, mel_r, out_l, out_r, n);
    else
        master_process_core(m, perc_l, perc_r, mel_l, mel_r, out_l, out_r, n);
}
/* the groups into the bus, the PUMP (X0X's) on them as they meet: a kit's hit ducks the melodic group alone, so the kick
 * that keys it is never ducked; a melodic track's note or the click, both. Its gain moves every MST_CR samples, ramped
 * between; let go, and its last ramp flat, there is none to make. Returns the block's deepest duck */
static __attribute__((noinline)) float mst_groups(master_t *m, const float *perc_l, const float *perc_r, float *mel_l,
                                                  float *mel_r, uint32_t n)
{
    float gp = m->gp_c, gm = m->gm_c, pmax = 0.0f;
    float pg = m->pg, pg_step = m->pg_step;
    uint32_t pcr = m->pcr;
    const int mel_only = m->duck_mel;
    while (n) {
        uint32_t k = n;
        if (gp != m->gp || gm != m->gm) {
            const float p = mst_glide(gp, m->gp), q = mst_glide(gm, m->gm);
            if (p != gp || q != gm)
                k = 1;
            gp = p;
            gm = q;
        }
        if (pcr == 0) {
            float pump = m->pump;
            if (m->pump_tgt > pump) {             /* rise to the hit's depth ... */
                pump = m->a_up * pump + (1.0f - m->a_up) * m->pump_tgt;
                if (m->pump_tgt - pump < 0.05f)
                    m->pump_tgt = 0.0f;           /* ... then let go: the release swells back */
            } else {
                pump = fm_flush(m->a_down * pump);
            }
            if (pump > pmax)
                pmax = pump;
            m->pump = pump;
            pg_step = ramp_step(mst_db2lin(-pump), pg);
            pcr = MST_CR;
            if (k >= 2 && pump == 0.0f && m->pump_tgt == 0.0f && pg_step == 0.0f && pg == 1.0f) {
                k &= ~1u;                         /* (nothing ducks: two frames a turn, an odd one below) */
                pcr = (0u - k) & (MST_CR - 1);
                n -= k;
                for (; k; k -= 2, perc_l += 2, perc_r += 2, mel_l += 2, mel_r += 2) {
                    float ml = mel_l[0], mr = mel_r[0];   /* (both read first: a caller may pass one buffer for both) */
                    mel_l[0] = perc_l[0] * gp + ml * gm;
                    mel_r[0] = perc_r[0] * gp + mr * gm;
                    ml = mel_l[1];
                    mr = mel_r[1];
                    mel_l[1] = perc_l[1] * gp + ml * gm;
                    mel_r[1] = perc_r[1] * gp + mr * gm;
                }
                continue;
            }
        }
        if (k > pcr)
            k = pcr;
        pcr -= k;
        n -= k;
        for (; k; k--) {
            const float ml = *mel_l, mr = *mel_r;
            float pp = gp;
            pg += pg_step;
            if (!mel_only)
                pp = gp * pg;
            *mel_l++ = *perc_l++ * pp + ml * gm * pg;
            *mel_r++ = *perc_r++ * pp + mr * gm * pg;
        }
    }
    m->gp_c = gp;
    m->gm_c = gm;
    m->pg = pg;
    m->pg_step = pg_step;
    m->pcr = (uint8_t)pcr;
    return pmax;
}
/* ---- the master at rest ----
 * On silence a stage whose state no longer moves gives silence and stays as it is, but for its place (a countdown, the
 * line's): the two halves around Master FX's slot, which always runs, each look for that and move the places on. Nothing
 * is marked asleep: the state and the values are looked at each stretch, so a knob, a key or a sound that would move
 * anything has the half run in that very stretch. "No longer moves" is the stage's own step tried once: a glide or a
 * ramp may stop a float's step or two short of its target (above). The limiter's envelope waits as it is, where the running
 * limiter's falls a step on an odd frame: not over LIM_AT, neither is heard (above). master_process_core asks only after a stretch that
 * reached the limiter as silence. From the flash (tools/size_fns.py RAM_FAR) */
/* the groups, the pump and the EQ, over their input: 1, the bus is silent (mel_*, as it came) */
static __attribute__((noinline)) int mst_front_rests(master_t *m, const float *perc_l, const float *perc_r,
                                                     const float *mel_l, const float *mel_r, uint32_t n)
{
    int b;
    if (!(m->pump == 0.0f && m->pump_tgt == 0.0f && m->pg + m->pg_step == m->pg && ramp_step(mst_db2lin(-0.0f), m->pg) == m->pg_step &&
          mst_glide(m->gp_c, m->gp) == m->gp_c && mst_glide(m->gm_c, m->gm) == m->gm_c))
        return 0;
    for (b = 0; b < 3; b++)
        if (m->eq_on >> b & 1 && !mst_hush(&m->eqs[0][b].x1, &m->eqs[1][b].x1, sizeof(biqs_t) / sizeof(float)))
            return 0;
    if (!mst_hush(mel_l, mel_r, n) || !mst_hush(perc_l, perc_r, n))
        return 0;
    m->pcr = (uint8_t)((m->pcr - n) & (MST_CR - 1));
    return 1;
}
/* the compressor, the level, CLIP and the limiter with its line, over the bus after the slot: 1, the output is silent */
static __attribute__((noinline)) int mst_back_rests(master_t *m, const float *l, const float *r, float *ol, float *or_,
                                                    uint32_t n)
{
    const float cgc = m->cg_c != 0.0f ? m->cg_c : 1.0f;
    if (!(m->env <= LIM_AT && m->gain <= 1.0f && !m->lim_nan && lim_eased(m->gain) &&
          mst_glide(m->lev_c, m->glev) == m->lev_c && mst_glide(cgc, m->cg != 0.0f ? m->cg : 1.0f) == cgc &&
          (!m->comp_on || comp_rests(m)) && mst_hush(m->la, m->la + MST_LA, MST_LA) && mst_hush(l, r, n)))
        return 0;
    m->cg_c = cgc;
    if (m->comp_on)
        m->cr = (uint8_t)((m->cr - n) & (MST_CR - 1));
    m->la_pos = (m->la_pos + (int32_t)n) & (MST_LA - 1);
    for (; n; n--)
        *ol++ = *or_++ = 0.0f;
    return 1;
}
void master_process_core(master_t *m, float *perc_l, float *perc_r, float *mel_l, float *mel_r, float *out_l,
                    float *out_r, uint32_t n)
{
    float grmax = 0.0f, pmax = 0.0f;
    const int hushed = m->clip_pk == 0.0f;       /* (the last stretch reached the limiter as silence) */
    if (!MST_RESTS(0, hushed && mst_front_rests(m, perc_l, perc_r, mel_l, mel_r, n))) {
        pmax = mst_groups(m, perc_l, perc_r, mel_l, mel_r, n);
        if (m->eq_on && STAGE(1)) {
            int b;
            for (b = 0; b < 3; b++)
                if (m->eq_on >> b & 1) {
                    biq_block(&m->eq[b], &m->eqs[0][b], mel_l, n);
                    biq_block(&m->eq[b], &m->eqs[1][b], mel_r, n);
                }
        }
    }
    if (m->slot && STAGE(2))                   /* Master FX: the catalog's runner on the pair, from the flash (a far call:
                                                * a slot that holds nothing passes at once, one whose memory is refused or
                                                * not yet clear passes dry: efx.h) */
        efx_slot_run_master(m->slot, mel_l, mel_r, (int)n);
#ifdef PLAT_HOST
    else if (m->slot && m->slot == efx_post_slot) /* (a tap before the slot, host.c LOOM_MST raw / eq, on the mix path: what
                                                * follows the slot still runs -- pass 1 and the mix's filter -- so the tap
                                                * is the device's bus there with the filter on; host only) */
        efx_post(m->slot, mel_l, mel_r, (int)n);
#endif
    if (MST_RESTS(1, hushed && mst_back_rests(m, mel_l, mel_r, out_l, out_r, n))) {
        if (m->comp_on)
            grmax = m->gr;
    } else {
        float cgc = m->cg_c != 0.0f ? m->cg_c : 1.0f;
        if (m->comp_on && STAGE(3))
            grmax = mst_comp(m, mel_l, mel_r, n);
        m->lev_c = mst_level(mel_l, mel_r, n, m->lev_c, m->glev);
        if ((m->cg != 0.0f || cgc != 1.0f) && STAGE(4))        /* (CLIP off: down to unity, then skipped) */
            cgc = mst_clip(mel_l, mel_r, n, cgc, m->cg != 0.0f ? m->cg : 1.0f);
        m->cg_c = cgc;
        m->clip_pk = mst_limit(m, mel_l, mel_r, out_l, out_r, n);
    }
    m->gr_view = grmax > m->gr_view ? grmax : m->gr_view * 0.93f;
    m->pump_view = pmax > m->pump_view ? pmax : m->pump_view * 0.93f;
}

/* the riser (a song slot's RISE and TAIL, seq.c riser_plan; LOOM eedb878, engine.c's there): noise through a band-pass,
 * rising evenly in dB (-40 to 0) and in pitch (250 Hz to 12 kHz) to the slot's start, then its tail falling to silence
 * with the band closing; into the melodic bus (after its filter) and, rising with it, FX 2. Its place in the rise or
 * tail (at of len_six sixteenths, six samples a sixteenth) runs on by the samples and is held to the sequencer's
 * sixteenth; the band's coefficients every 16 samples. A tail only after a rise. In the RAM code (size_fns.py RAM_DSP):
 * from engine.c's -Os flash it cost 2.1 points on unit 1 (harbor, a riser throughout) */
#define RS_LEVEL 0.35f                                    /* its top, into the melodic bus */
#define RS_SEND 0.5f                                      /* into FX 2 at its top */
void fx_riser(fx_riser_t *rs, int kind, uint32_t at, uint32_t len_six, float six, float *l, float *r, float *snd, uint32_t n)
{
    uint32_t i, j;
    float len = (float)(len_six ? len_six : 1u);
    float lo = (float)at / len, hi = ((float)at + 1.0f) / len, dp = 1.0f / (six * len);
    float ic1 = rs->ic1, ic2 = rs->ic2, gain = rs->gain;
    uint32_t rnd = rs->rnd ? rs->rnd : 0x2545F491u;
    if (kind == 2 && rs->kind == 0)                        /* (a tail with no rise before it: none) */
        kind = 0;
    if (!kind && gain < 1e-5f) {
        rs->kind = 0;
        rs->gain = 0.0f;
        rs->ic1 = rs->ic2 = 0.0f;
        return;
    }
    if (kind != rs->kind)                                  /* (a rise, or its tail, from its place now) */
        rs->p = lo;
    rs->kind = (uint8_t)kind;
    for (i = 0; i < n; i += 16) {
        uint32_t m = n - i < 16u ? n - i : 16u;
        float p = rs->p, db, hz, k = 0.6f, a1, a2, a3, want, step, send;
        if (p < lo) p = lo;
        if (p > hi) p = hi;
        if (p > 1.0f) p = 1.0f;
        if (kind == 1) {
            db = -40.0f + 40.0f * p;
            hz = 250.0f * qm_exp2(p * 5.585f);           /* (x48: 12 kHz) */
            send = RS_SEND * p;
        } else {
            db = -60.0f * p;
            hz = 12000.0f * qm_exp2(-p * 5.585f);
            send = RS_SEND * (1.0f - p);
        }
        want = kind ? RS_LEVEL * qm_db2lin(db) : 0.0f;
        step = (want - gain) / (float)m;
        qm_tpt(hz / 44100.0f, k, &a1, &a2, &a3);
        for (j = 0; j < m; j++) {
            float x, v1, v2, v3, y;
            rnd = rnd * 1664525u + 1013904223u;
            x = (float)(int32_t)rnd * (1.0f / 2147483648.0f);
            v3 = x - ic2;
            v1 = a1 * ic1 + a2 * v3;
            v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            gain += step;
            y = k * v1 * gain;                            /* (k: the band's peak at unity) */
            l[i + j] += y;
            r[i + j] += y;
            snd[i + j] += y * send;
        }
        rs->p = p + dp * (float)m;
    }
    rs->ic1 = fm_flush(ic1);
    rs->ic2 = fm_flush(ic2);
    rs->gain = gain;
    rs->rnd = rnd;
}
