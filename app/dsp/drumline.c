/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 drumline (drumline.h): the kit engine's drum models on NDVOICE voices, each key through
 * its own envelope and filter.
 *
 * Every model is analytic: a few oscillators, a noise source and a filter or two, shaped by exponential
 * envelopes (env *= k a sample): no tables, so they cost nothing in flash and a voice stays well under 80
 * instructions a sample. (Number 10, the sample model, played a sample of the bank through dsp/sample.h; the sampler
 * went on 2026-11-17 and its number is a hole: no model, no knobs, never offered, and a key left on it starts the
 * kick at its defaults.) The kick, snare, hat, clap, conga and tom are
 * simple models after the analogue instruments: the kick's pitch drop and click, the snare's two detuned sines
 * over band-passed noise, the hat's six square waves (at the 808's published oscillator frequencies) through
 * high-passes, the clap's four bursts; the shaker, tambourine, string (Karplus-Strong) and fm the same.
 *
 * Each key of the kit is a model instance: par[TP_DRUM(key, DP_MODEL)] picks the model, DP_K1..K4
 * are the model's own four knobs (drumline.h DM_KNOB, read at the hit), DP_RANDOM varies those four
 * a little differently every hit, DP_PAN and DP_VOLUME (-30..+20 dB) place it, DP_MODE says how it
 * plays (one-shot, gated, loop, choke groups). Then the key's own stage, after the model: its filter (a
 * TPT state-variable section, 12 dB: low-pass, high-pass or band-pass; DP_CUT, DP_RES, the envelope's
 * reach DP_FENV), its drive (a tanh shape, the level made up at a typical drum peak) and its envelope
 * (DP_ATTACK a linear rise, DP_HOLD, DP_DECAY an exponential fall to -60 dB, off at 127: the model's own
 * length; DP_LAG a delay), the envelope as a function of the time since the hit, evaluated once a
 * sub-block (32 samples) and ramped between: a key left neutral costs nothing. The track's
 * par[TP_A..TP_R] are the kit's envelope, lag / attack / random / length: a delay before every hit, a
 * fade-in, a track-wide randomisation (the kick's pitch excepted) and a scale on every model's length.
 *
 * Levels: a balanced gain per key: every model is trimmed (SPEC[].trim) so that its defaults at
 * velocity 127 and volume 0 dB peak between -12 and -6 dBFS, the kick and snare on top (-6), the hats
 * and the shaker under them. The key's DP_VOLUME, DP_PAN and the hit's velocity are applied here;
 * the track's TP_SEND1/2/T scale the three send buffers (mono, pre track fader; through the dynamic filter as the pair,
 * LOOM fdfddc0, 2026-12-18). The track's TP_LEVEL and TP_PAN (and the punch-in mute) belong to the
 * engine layer, which applies them to all five buffers after drumline_render. Pan, volume and the
 * sends are re-read every SY_CHUNK samples and ramped across the chunk, so a knob turn is heard
 * without zipper noise. The dynamic filter (drumline_filter, FT_DYNAMIC) runs on the summed dry
 * output of the track and its two sends: a 12 dB low cut and hi cut, a one-knob compressor (keyed by the pair) and a
 * tanh-shaped drive.
 *
 * Threads: drumline_hit / release / choke / filter and drumline_render run in one context (the
 * audio interrupt: the engine queues the keys' hits and the page's knobs). par[] is written by the
 * main loop a byte at a time. */
#include "drumline.h"
#include "synth.h"
#include "fastmath.h"
#include "qmath.h"                         /* the audio path's maths (fastmath.h's precise forms stay off it) */
#include "qsin.h"
#include "digisophie.h"
#include "audit.h"                         /* HOST_INSTR: the host's profiler, below */

#define SR SY_SR
#define CR SY_CHUNK                   /* pan / volume / sends re-read this often */
#define SUB 32                        /* a voice renders this many at once into a 128 B stack buffer */
#define RESO_LEN 512                  /* a string's delay line, int16: 86 Hz at the longest */
#define NRESO 2                       /* strings: string sounds past two steal the older's line */
_Static_assert((RESO_LEN & (RESO_LEN - 1)) == 0, "a string's line wraps by a mask");

NAMES(DM_NAME, NDM, "kick", "snare", "hat", "clap", "shaker", "tambourine", "string",
                                  "conga", "tom", "fm", "-", "x kick", "x snare", "x hat", "x clap", "x tom",
                                  "x rim", "x fm", "x noise", "clang", "sophie");
const name_t DM_KNOB[NDM][4] = {
    [DM_KICK] = {NM(pitch), NM(length), NM(punch), NM(tone)},    [DM_SNARE] = {NM(pitch), NM(length), NM(wires), NM(punch)},
    [DM_HIHAT] = {NM(pitch), NM(length), NM(metal), NM(focus)},  [DM_CLAP] = {NM(tone), NM(length), NM(spread), NM(tail)},
    [DM_SHAKER] = {NM(color), NM(length), NM(swell), NM(return)}, [DM_TAMB] = {NM(tone), NM(length), NM(jingle), NM(hiss)},
    [DM_RESO] = {NM(pitch), NM(length), NM(bright), NM(pluck)},  [DM_CONGA] = {NM(pitch), NM(length), NM(slide), NM(drive)},
    [DM_TOM] = {NM(pitch), NM(length), NM(sweep), NM(rate)},     [DM_FM] = {NM(pitch), NM(length), NM(mod), NM(feedback)},
    [DM_SAMPLE] = {NM_NONE, NM_NONE, NM_NONE, NM_NONE},        /* 10, the sample model: a hole (drumline.h dm_ok) */
    [DM_XKICK] = {NM(pitch), NM(length), NM(tone), NM(sweep)},   [DM_XSNARE] = {NM(pitch), NM(length), NM(tone), NM(snap)},
    [DM_XHAT] = {NM(pitch), NM(length), NM(tone), NM(reso)},      [DM_XCLAP] = {NM(tone), NM(length), NM(drive)},
    [DM_XTOM] = {NM(pitch), NM(length), NM(tone), NM(sweep)},    [DM_XRIM] = {NM(pitch), NM(length), NM(tone), NM(sweep)},
    [DM_XFM] = {NM(pitch), NM(length), NM(ratio), NM(mod_decay)}, [DM_XNOISE] = {NM(tone), NM(length), NM(drive)},
    [DM_CLANG] = {NM(pitch), NM(length), NM(color), NM(metal)},   [DM_SOPHIE] = {NM(pitch), NM(length), NM(color), NM(metal)},
};
/* knobs 5..8 (a model with more than four) */
const name_t DM_KNOB2[NDM][4] = {
    [DM_XKICK] = {NM(click), NM(harmonics), NM(drive)},   [DM_XSNARE] = {NM(wire), NM(body), NM(drive)},
    [DM_XHAT] = {NM(noise), NM(metal), NM(drive)},
    [DM_XTOM] = {NM(noise), NM(fm), NM(drive)},      [DM_XRIM] = {NM(noise), NM(drive)},
    [DM_XFM] = {NM(click), NM(index), NM(drive)},
    [DM_CLANG] = {NM(model), NM(sweep), NM(feedback), NM(fold)}, [DM_SOPHIE] = {NM(model), NM(feedback), NM(sweep), NM(crush)},
};
NAMES(SPH_MODEL_N, 7, "fuse", "stack", "split", "shard", "pipe", "boom", "kick");
NAMES(CLANG_MODEL_N, 4, "fuse", "boom", "pipe", "shard");
/* the knobs each model shows (4, up to 8); 10, the sample model's hole, none */
const uint8_t DM_NKNOB[] = {4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 0, 7, 7, 7, 3, 7, 6, 7, 3, 8, 8};
_Static_assert(sizeof DM_NKNOB == NDM, "a knob count for each model");
/* the kit tuned to C (the pitch knobs, from start()'s mappings; measured by tests/host/drumline_test.c):
 *   kick   82: 16 Hz x 2^(82/127 x 2.5)       = 49.0 Hz  G1      length 42: -60 dB at about 0.17 s
 *   snare  79: 90 Hz x 2^(79/127 x 1.8)       = 195.6 Hz G3      wires 84 (was 64)
 *   hat    93: the 808's six metal oscillators x 2^((93/127 - 0.73) x 2) = x 1.003 (+5 cents)
 *   tom    70: 50 Hz x 2^(70/127 x 2.5)       = 130.0 Hz C3      (100: 195.7 Hz G3, the high tom)
 *   conga 109: 90 Hz x 2^(109/127 x 1.8)      = 262.6 Hz C4
 *   string 36: 60 Hz x 2^(36/127 x 4)         = 131.7 Hz C3      (a knob step is 38 cents here)
 *   fm    103: 55 Hz x 2^(round(103/127 x 48) / 12) = 55 x 2^(39/12) = 523.3 Hz C5
 * Each model's DM_DEFAULT is its key's row below (the tom: the low tom's); the tambourine has no key. */
const uint8_t DM_DEFAULT[NDM][4] = {
    [DM_KICK] = {82, 42, 64, 64},   [DM_SNARE] = {79, 40, 84, 64},  [DM_HIHAT] = {93, 23, 64, 88},
    [DM_CLAP] = {100, 64, 64, 38},  [DM_SHAKER] = {31, 64, 64, 101}, [DM_TAMB] = {80, 34, 72, 56},
    [DM_RESO] = {36, 70, 70, 100},  [DM_CONGA] = {109, 46, 64, 0},  [DM_TOM] = {70, 46, 38, 64},
    [DM_FM] = {103, 100, 46, 15},  [DM_SAMPLE] = {0, 0, 0, 0},        /* (a hole: a key on it starts the kick) */
    /* the x models: MACHINEDRUM's factory kit (its 0..100 x 1.27; pitch: the note), its BD, SD, CH, CP, LT, RS,
     * FM1 and NO */
    [DM_XKICK] = {35, 46, 46, 91},  [DM_XSNARE] = {53, 30, 97, 28}, [DM_XHAT] = {82, 10, 97, 28},
    [DM_XCLAP] = {97, 34, 23},      [DM_XTOM] = {43, 43, 97, 28},   [DM_XRIM] = {74, 13, 97, 28},
    [DM_XFM] = {59, 30, 97, 28},    [DM_XNOISE] = {97, 41, 23},
    [DM_CLANG] = {45, 60, 64, 90},                  /* a FUSE clang: A2, 0.3 s */
    [DM_SOPHIE] = {38, 54, 66, 97},                 /* Sophie's factory snare: D2, 0.24 s */
};
/* knobs 5..8 (a model with more than four) */
const uint8_t DM_DEFAULT2[NDM][4] = {
    [DM_SAMPLE] = {0, 0, 0, 0},                     /* (a hole: no knobs, and never started as itself) */
    [DM_XKICK] = {13, 15, 23}, [DM_XSNARE] = {97, 15, 23}, [DM_XHAT] = {117, 15, 23},
    [DM_XTOM] = {13, 15, 23},  [DM_XRIM] = {13, 23},       [DM_XFM] = {13, 85, 23},
    [DM_CLANG] = {0, 64, 40, 0},
    [DM_SOPHIE] = {3, 23, 82, 38},                  /* shard, feedback 18, sweep 28, crush 30 */
};
NAMES(PM_NAME, NPM, "one-shot", "gated", "loop", "choke 1", "choke 2", "choke 3");
const name_t DL_SOUND_NAME[DL_NSOUND] = {NM(kick), NM(snare), NM(hat), NM(open), NM(clap), NM(ltom), NM(htom), NM(conga),
                                              NM(shaker), NM(string), NM(fm)};
/* the default kit up the eleven black keys: kick, snare, closed hat, open hat (the same model with a long
 * length, choke group 1 with the closed), clap, low tom, high tom, conga, shaker, string, fm. The
 * tambourine has no key of its own: turn any key's model knob to it.
 * DP_MODEL, DP_K1..K4, DP_RANDOM, DP_PAN, DP_VOLUME (76 = 0 dB), DP_MODE, then the key's envelope and filter,
 * neutral (KEYN: attack 0, hold 0, decay off, lag 0; cutoff open, no resonance, no envelope, no drive, off), then
 * its sends to FX 1 and FX 2 (a little room on the clap and the fm key; the rest dry) */
#define VOL0 76
#define KEYN 0, 0, 127, 0, 127, 0, 64, 0, DF_OFF
const uint8_t DL_DEFAULT_KIT[DL_NSOUND][DP_N] = {
    {DM_KICK, 82, 42, 64, 64, 0, 64, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_SNARE, 79, 40, 84, 64, 0, 64, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_HIHAT, 93, 23, 64, 88, 0, 74, VOL0, PM_CHOKE1, KEYN, 0, 0},
    {DM_HIHAT, 93, 88, 64, 88, 0, 74, VOL0, PM_CHOKE1, KEYN, 0, 0},
    {DM_CLAP, 100, 64, 64, 38, 0, 54, VOL0, PM_ONESHOT, KEYN, 0, 24},
    {DM_TOM, 70, 46, 38, 64, 0, 44, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_TOM, 100, 46, 38, 64, 0, 84, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_CONGA, 109, 46, 64, 0, 0, 54, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_SHAKER, 31, 64, 64, 101, 0, 80, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_RESO, 36, 70, 70, 100, 0, 50, VOL0, PM_ONESHOT, KEYN, 0, 0},
    {DM_FM, 103, 100, 46, 15, 0, 64, VOL0, PM_ONESHOT, KEYN, 0, 12},
};
volatile uint8_t drumline_hitv[DL_NSOUND];

/* a model's length range, seconds to -60 dB at the length knob's ends, and its trim (the balanced gain) */
typedef struct { float dec_lo, dec_hi, trim; } dm_spec_t;
static const dm_spec_t SPEC[NDM] = {
    [DM_KICK] = {0.05f, 1.5f, 0.7f},    [DM_SNARE] = {0.06f, 1.0f, 0.37f}, [DM_HIHAT] = {0.02f, 2.5f, 1.8f},
    [DM_CLAP] = {0.05f, 1.2f, 0.6f},     [DM_SHAKER] = {0.02f, 0.6f, 0.67f},  [DM_TAMB] = {0.03f, 1.5f, 1.5f},
    [DM_RESO] = {0.05f, 2.5f, 0.585f},  [DM_CONGA] = {0.05f, 0.9f, 0.55f},  [DM_TOM] = {0.08f, 1.5f, 0.47f},
    [DM_FM] = {0.03f, 1.5f, 0.535f},
    /* 10, the sample model, is a hole: start() remaps it to the kick before it reads this row, and the row keeps
     * dec_lo off zero so nothing that ever looks at it divides by zero */
    [DM_SAMPLE] = {0.05f, 1.5f, 0.5f},
    /* the x models' lengths are their own (x_start); clang: 30 ms .. 4 s, as Sophie's DECAY. Trims: kick and snare
     * -6 dBFS, the hat and the noise -12, the rest -9 */
    [DM_XKICK] = {0.05f, 1.5f, 0.70f},  [DM_XSNARE] = {0.05f, 1.5f, 0.75f}, [DM_XHAT] = {0.05f, 1.5f, 0.67f},
    [DM_XCLAP] = {0.05f, 1.5f, 2.14f},  [DM_XTOM] = {0.05f, 1.5f, 2.11f},   [DM_XRIM] = {0.05f, 1.5f, 2.26f},
    [DM_XFM] = {0.05f, 1.5f, 0.54f},    [DM_XNOISE] = {0.05f, 1.5f, 1.46f}, [DM_CLANG] = {0.03f, 4.0f, 2.26f},
    [DM_SOPHIE] = {0.03f, 4.0f, 3.0f},                /* (its default, the snare, at -6 dBFS) */
};
/* the 808's six metal oscillators (sc808: 205.3, 304.4, 369.6, 522.7, 540, 800 Hz) and the tambourine's
 * jingles: six inharmonic partials of a small brass disc */
static const float METAL_HZ[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};
static const float JINGLE_HZ[6] = {4120.0f, 5230.0f, 6010.0f, 7340.0f, 8560.0f, 9870.0f};

/* the x models' filter: a TPT state-variable section (Zavalishin), the response of Web Audio's biquads (RBJ's,
 * the same analog prototypes through the same prewarped bilinear transform). g = tan(pi f / SR), gk = g + 1/Q,
 * a1 = 1 / (1 + g (g + 1/Q)) */
typedef struct { float g, gk, a1, s1, s2; } xsvf_t;

typedef struct {
    uint8_t on, sound, model, line;   /* line: the string model's delay line, 0..NRESO-1 */
    uint8_t mode, held, hvel, hflags; /* the play mode; the key is still down; the hit, for a loop's restart */
    int8_t hpitch;
    uint8_t pad[3];
    uint32_t age, rng;
    int32_t cnt, bursts;              /* the clap / shaker: samples to the next burst, bursts left */
    int32_t wait;                     /* lag: samples of silence before the hit starts */
    float att, attk;                  /* attack: the fade-in gain and its step a sample */
    float env, k;                     /* the amplitude envelope and its per-sample multiplier */
    float env2, k2;                   /* a second envelope: click, body, burst, attack, FM index */
    float ph, inc;                    /* the oscillator, phase in turns [-0.5, 0.5) */
    float g;                          /* the model's output gain */
    float g2[2], gs[2];               /* gains now: left and right, the two sends (set each chunk) */
    float dgl, dgr;                   /* left and right ramp toward the chunk's targets */
    union {                           /* the model's own: the analytic models' */
        struct {
            float ph2, inc2;          /* a second oscillator */
            float pd, pdk, pda;       /* pitch drop: inc * (1 + pda * pd), pd decays by pdk */
            float f1, f2, f3, f4;     /* filter states */
            float c1, c2, c3;         /* filter coefficients */
            float a, b;               /* two model amounts */
            uint32_t mp[6], mi[6];    /* the hat's / tambourine's six square phases and increments */
            int32_t len, w;           /* the string: its length, write position */
            float fr, lp, fb, damp, pk;   /* its fractional length, loop filter, feedback, damping, peak */
        };
        struct {                      /* the x models (x_start), the hat's apart: oscillator 1 is ph / inc, layer 1
                                       * env2 / k2, the attack's samples left cnt; env / k the choke's gate */
            float xph2, xinc2;        /* oscillator 2 */
            float xm1, xm2;           /* the oscillators' pitch glides: multipliers a sample */
            int32_t xn1, xn2;         /* and their samples left (the generic engines: xn2 the time since the hit) */
            float xe[3], xk[3];       /* layers 2..4: gain now, multiplier a sample (the generic engines: xe[0] the
                                       * FM depth, xe[1] the noise's level) */
            xsvf_t xf[3];
            float xsa, xsn;           /* the waveshaper: drive and its normalisation (1 / tanh(drive)) */
            float xdc[2];             /* the DC blocker's states */
        };
        struct {                      /* the x hat: six squares (layer 1: env2 / k2), noise (layer 2) */
            uint32_t hp[6], hi[6];
            float he, hk;
            xsvf_t hf[3];             /* the metal's high-pass, its band, the noise's high-pass */
            float hsa, hsn, hdc[2];
        };
        struct {                      /* sophie (sophie_start): the carrier is ph / inc (turns), the level env / k */
            float sm1, sm2, sm3;      /* the three modulators' phases, turns [0, 1) */
            float spe, spm, sme, smm; /* the pitch envelope and the brightness (metal) one, their multipliers */
            float sat, sfz, snz;      /* the attack's rise, the feedback's last, the noise's low-pass */
            float sfl, sfb;           /* the filter's states */
            float sch, scl, scs;      /* the crusher: held sample, levels, step */
            float sr1, sr2, sr3;      /* the modulators' ratios */
            float scol, smet, sfbk, ssk;  /* color, metal, feedback (0..1), the sweep in octaves */
            float sbase, sdi;         /* the note's increment; the carrier's step a sample toward the next */
            float slast;              /* the last sample made (the half rate: the output between two is their mean) */
            int16_t scc, scd;         /* the crusher's count, its hold */
            uint8_t smodel, skick, sctl, stog;   /* stog: 1 = the next output sample is the last made, as it is */
        };
        struct {                      /* clang: digisophie's voice and its controls */
            struct ds_voice ds;
            struct ds_params dp;
            uint8_t dtrig, dfold;
        };
    };
    /* the key's own stage (DP_ATTACK..DP_FTYPE) */
    uint32_t et;                      /* samples since the hit began (after the lag) */
    float eatt, ehold, edec;          /* the attack's end, the hold's end (samples); the decay's log a sample (0: off) */
    float eg;                         /* the envelope now (at the sub-block's start) */
    float featt, fedec, feg;          /* the filter's: the attack's end, the decay's log a sample (0: as the key's), now */
    float fz1, fz2;                   /* the filter's states */
    uint8_t ftype, mq;                /* the filter's type (DF_*); the Mix page's mute of its key, faded: 0 heard .. 255
                                       * silent (control) */
} dvoice_t;


/* the dynamic filter: coefficients from drumline_filter, states per channel */
typedef struct {
    uint8_t on, lo_on, hi_on, drv_on;
    float lc, hc;                     /* one-pole coefficients, two in series each = 12 dB */
    float thr, slope, makeup;         /* the compressor: threshold (linear), dB taken per dB over, gain */
    float drive, dcomp;               /* tanh drive and its level compensation */
    float env, gain;                  /* the follower and the gain it last chose */
    float lo[8], hi[8];               /* low cut L1 L2 R1 R2, then the sends' (S1 two, S2 two); hi cut the same */
} dynf_t;

struct drumline {
    const uint8_t *par;
    dvoice_t v[NDVOICE];
    uint16_t amute;                   /* the keys muted at the mixer (bit k: key k; drumline_amute) */
    dynf_t f;
};
/* every kit's strings (2026-10-30: the strings were each kit's own two, 6 KB for three kits; shared, their 4 KB held
 * the 909 bank until it was dropped, 2026-11-03): each slot's owner, a kit and its voice (0: free; a voice that has moved on frees it
 * too). The kits all render on the first core, and their hits come between renders: one owner at a time */
#ifdef PLAT_HOST
#define DL_POOL
#define DL_SPARE
#else
#define DL_POOL __attribute__((section(".pool")))   /* (the pool: zeroed at start, as .bss) */
#define DL_SPARE __attribute__((section(".spare")))  /* (NOINIT's spare room, fm1-base plat.h PLAT_SPARE: zeroed at
                                                      * start and outside the SRAM budget) */
#endif
typedef struct { drumline_t *d; int8_t vi; } dl_own_t;
static int16_t dl_line[NRESO][RESO_LEN] DL_SPARE;   /* (the strings' lines: the spare room's, since they are only
                                                     * touched while their own kit renders) */
static dl_own_t dl_lown[NRESO] DL_POOL;
_Static_assert(sizeof(struct drumline) <= DRUMLINE_BYTES, "drumline_t does not fit DRUMLINE_BYTES");
_Static_assert(sizeof(dvoice_t) == 268, "a voice is 268 B: 12 B for the filter envelope (3e210782's float form); the kits' reservation does not move");
#ifdef PLAT_HOST
int drumline_sizeof(void) { return (int)sizeof(struct drumline); }
#endif

static inline float noise(uint32_t *r)
{
    *r = *r * 1664525u + 1013904223u;
    return (float)(int32_t)*r * (1.0f / 2147483648.0f);
}
/* a key's envelope time from its knob: 0 = none, else 1 ms .. 10 s (as the synth's envelopes, synth.c
 * env_seconds; the screen prints the same) */
static inline float key_secs(int v) { return v <= 0 ? 0.0f : 0.001f * qm_exp2((float)v * (13.2877124f / 127.0f)); }
/* the multiplier that takes an envelope to -60 dB in t seconds (its deviation from 1 kept: qm_decay) */
static inline float dec_k(float t) { return qm_decay(6.9078f / (fm_maxf(t, 0.001f) * SR)); }
/* a one-pole's coefficient for a cutoff in Hz */
static inline float lp_c(float hz) { return qm_coef(FM_TWO_PI * fm_minf(hz, 18000.0f) / SR); }
/* a two-pole resonator (bandpass) at hz, bandwidth bw: y = x c3 + c1 y1 + c2 y2. Its radius and its cosine by the
 * deviation forms (qm_decay, qm_res_cos): near 1 a cheap form's own error would move the pitch (cheap maths §5.2) */
static void reso_set(dvoice_t *v, float hz, float bw)
{
    float r = qm_decay(FM_PI * bw / SR);
    hz = fm_minf(hz, 18000.0f);
    v->c1 = 2.0f * r * qm_res_cos(hz / SR);
    v->c2 = -r * r;
    v->c3 = (1.0f - r) * 2.0f;
}
/* the sine: qsin.h's qsin_x4 (a phase in [-0.5, 0.5)) and qsin4 (any), the drums' own samples */
/* a cubic soft clip: x (1.5 - 0.5 x^2) inside +-1, flat outside */
static inline float clip3(float y)
{
    return y > 1.0f ? 1.0f : y < -1.0f ? -1.0f : y * (1.5f - 0.5f * y * y);
}
/* tanh's shape for a few instructions: x (27 + x^2) / (27 + 9 x^2) (a Pade form), flat past +-3 */
static inline float tanh_r(float x)
{
    float x2;
    if (x > 3.0f)
        return 1.0f;
    if (x < -3.0f)
        return -1.0f;
    x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
#define WRAP(ph) do { if ((ph) >= 0.5f) (ph) -= 1.0f; } while (0)
#define HF_SHORT 1                    /* hflags: the hit's short_gate and long_tail */
#define HF_LONG 2

void drumline_init(drumline_t *d, const uint8_t *par)
{
    uint32_t i;
    uint8_t *z = (uint8_t *)d;
    for (i = 0; i < sizeof *d; i++)
        z[i] = 0;
    d->par = par;
    d->f.gain = 1.0f;
    for (i = 0; i < NRESO; i++)                    /* (a kit unit set up again: what it held, free) */
        if (dl_lown[i].d == d)
            dl_lown[i].d = 0;
    for (i = 0; i < NDVOICE; i++)
        d->v[i].rng = 0x9E3779B9u * (i + 1);
}

/* the shared slots (dl_lown: the strings' lines): voice vi of kit d holds slot i */
static inline int holds(const dl_own_t *o, const drumline_t *d, int vi) { return o->d == d && o->vi == vi; }
static int own_live(const dl_own_t *o, int i)   /* its owner still plays from it */
{
    const dvoice_t *v;
    if (!o->d)
        return 0;
    v = &o->d->v[o->vi];
    return v->on && v->model == DM_RESO && v->line == i;
}
/* a slot of n for voice vi of kit d: a free one, else the oldest owner's (that voice ends) */
static int slot_claim(dl_own_t *own, int n, drumline_t *d, int vi)
{
    int i, best = -1;
    uint32_t age = 0;
    for (i = 0; i < n && best < 0; i++)
        if (!own_live(&own[i], i) || holds(&own[i], d, vi))
            best = i;
    if (best < 0) {
        for (i = 0; i < n; i++) {
            const dvoice_t *o = &own[i].d->v[own[i].vi];
            if (best < 0 || o->age >= age) {
                age = o->age;
                best = i;
            }
        }
        own[best].d->v[own[best].vi].on = 0;
    }
    own[best].d = d;
    own[best].vi = (int8_t)vi;
    return best;
}
static void slot_leave(const drumline_t *d, const dvoice_t *v, int vi)   /* the voice is done with its slot */
{
    if (v->model == DM_RESO && v->line < NRESO && holds(&dl_lown[v->line], d, vi))
        dl_lown[v->line].d = 0;
}

/* a voice for the sound: its own (a retrigger), a free one, else the oldest */
static dvoice_t *alloc(drumline_t *d, int sound)
{
    int i, best = -1;
    uint32_t oldest = 0;
    for (i = 0; i < NDVOICE; i++)
        if (d->v[i].on && d->v[i].sound == sound)
            return &d->v[i];
    for (i = 0; i < NDVOICE; i++)
        if (!d->v[i].on)
            return &d->v[i];
    for (i = 0; i < NDVOICE; i++)
        if (d->v[i].age >= oldest) {
            oldest = d->v[i].age;
            best = i;
        }
    return &d->v[best];
}

static void fade_out(dvoice_t *v)                     /* a choke: 5 ms to silence */
{
    float k = dec_k(0.005f);
    v->held = 0;
    if (v->wait > 0) {                                /* not started yet: nothing to fade */
        v->on = 0;
        return;
    }
    v->k = k;
    v->k2 = k;
    v->bursts = 0;
    if (v->model == DM_RESO) {
        v->fb = 0.3f;
        v->env2 = 0.0f;
    }
}

void drumline_choke(drumline_t *d)
{
    int i;
    for (i = 0; i < NDVOICE; i++)
        if (d->v[i].on)
            fade_out(&d->v[i]);
}

void drumline_release(drumline_t *d, int sound)
{
    int i;
    for (i = 0; i < NDVOICE; i++) {
        dvoice_t *v = &d->v[i];
        if (!v->on || v->sound != sound)
            continue;
        v->held = 0;
        if (v->mode == PM_GATED)
            fade_out(v);
    }
}

/* the knob with its random variations: the key's DP_RANDOM and the track's (TP_S), each up to about a
 * third of the range either way; the kick's pitch takes only the key's */
static float knob(uint8_t v, float amt, uint32_t *rng)
{
    float x = (float)v * (1.0f / 127.0f);
    if (amt > 0.0f)
        x = fm_clampf(x + noise(rng) * amt * 0.33f, 0.0f, 1.0f);
    return x;
}


/* ---- the x models: MACHINEDRUM's engines (github.com/Omodaka9375/machinedrum, src/drums.js, src/audio.js voice();
 * Copyright (c) 2026 Branislav Đalić, MIT: LICENSING.md) ----
 * Each is its Web Audio graph in C: oscillators whose pitch glides exponentially from a bend to the note, each layer
 * through its own envelope (a 1 ms rise, then an exponential fall to -100 dB at its length), Web Audio's biquads as
 * state-variable sections (xsvf_t: the same responses; a low- or high-pass's Q is in dB there, a band-pass's
 * linear), the waveshaper (tanh(a x) / tanh(a), unoversampled) and a DC blocker. Its kick, snare, hat and FM run
 * drums.js's drumVoice; its clap, tom, rim and noise audio.js's simpler voice (one low-pass, the shaper, then one
 * envelope with a 2 ms rise). The noise is drums.js's: one buffer of an LCG from seed 785, from its start at every
 * hit (so every hit's noise is the same, as there), shared by the voice's noise layers; the simpler voice's is
 * Math.random's (here the voice's own generator). Its knobs are the page's 0..100 (pitch: the note) at 0..127. */
#define XA_DRUM 44                    /* the layers' rise: 1 ms */
#define XA_SIMPLE 88                  /* the simpler voice's: 2 ms */
#define XQ_DB0 1.12201845f            /* Web Audio's default Q (1) of a low- or high-pass, in dB: 10^(1/20) */
#define XQ_DB07 1.08392691f           /* Q 0.7 dB */
static void xsvf_set(xsvf_t *f, float hz, float q)
{
    float g, k = 1.0f / q;
    hz = fm_clampf(hz, 10.0f, 0.45f * SR);
    g = qm_tan_pi(hz / SR);
    f->g = g;
    f->gk = g + k;
    f->a1 = 1.0f / (1.0f + g * (g + k));
    f->s1 = f->s2 = 0.0f;
}
/* one sample: the high-pass's output in *h, the band's (unscaled) in *b, the low-pass's returned */
static inline float xsvf(xsvf_t *f, float x, float *h, float *b)
{
    float hp = (x - f->gk * f->s1 - f->s2) * f->a1, v1 = f->g * hp, bp = v1 + f->s1, v2, lp;
    f->s1 = bp + v1;
    v2 = f->g * bp;
    lp = v2 + f->s2;
    f->s2 = lp + v2;
    *h = hp;
    *b = bp;
    return lp;
}
static inline float xsvf_lp(xsvf_t *f, float x) { float h, b; return xsvf(f, x, &h, &b); }
static inline float xsvf_hp(xsvf_t *f, float x) { float h, b; xsvf(f, x, &h, &b); return h; }
static inline float xsvf_bp(xsvf_t *f, float x) { float h, b; xsvf(f, x, &h, &b); return b * (f->gk - f->g); }
/* drums.js's noise buffer: an LCG, x / 2^31 - 1 */
static inline float xnoise(uint32_t *r)
{
    *r = *r * 1664525u + 1013904223u;
    return (float)*r * (1.0f / 2147483648.0f) - 1.0f;
}
/* a note's Hz, and a model's: its lowest, up by its tone's octaves and the key's semitones */
static float note_hz(float note) { return 440.0f * qm_exp2_fine((note - 69.0f) * (1.0f / 12.0f)); }
static float tone_hz(float low, float oct, float semi) { return low * qm_exp2_fine(oct + semi * (1.0f / 12.0f)); }
/* a layer: level, then -100 dB (drums.js: 0.00001) len seconds after the hit, from the rise's end (att seconds) */
static void x_layer(float *e, float *k, float level, float len, float att, float floor)
{
    *e = level;
    *k = level > 0.0f ? 1.0f + qm_expm1(qm_log2(floor / level) * QM_LN2 / (fm_maxf(len - att, 0.002f) * SR)) : 0.0f;
}
/* a layer with drums.js's own rise (1 ms) and its end (-100 dB) */
static void x_layer_db(float *e, float *k, float level, float len) { x_layer(e, k, level, len, 0.001f, 1e-5f); }
/* a model's length: at the kit's (lsc), a short step's at most 60 ms, a long one's four times */
static float x_len(float len, float lsc, int flags)
{
    len *= lsc;
    if (flags & HF_SHORT)
        len = fm_minf(len, 0.06f);
    if (flags & HF_LONG)
        len *= 4.0f;
    return len;
}
/* an oscillator's glide: from f0 to f1 Hz over t seconds (exponentialRampToValueAtTime), then f1 */
static void x_glide(float *inc, float *m, int32_t *n, float f0, float f1, float t)
{
    f0 = fm_minf(f0, 0.45f * SR);
    f1 = fm_minf(f1, 0.45f * SR);
    *inc = f0 / SR;
    *n = (int32_t)(t * SR);
    *m = *n > 0 ? 1.0f + qm_expm1(qm_log2(f1 / f0) * QM_LN2 / (float)*n) : 1.0f;   /* (a sample's step: its
                                                                                     * deviation from 1 kept) */
}
static const float XHAT_R[6] = {1.0f, 1.342f, 1.807f, 2.413f, 2.731f, 3.119f};
/* the x models' knobs: which of MACHINEDRUM's PITCH DECAY TONE SWEEP NOISE FM DRIVE (0..6) each drives (-1: none;
 * a value no knob shows keeps the factory kit's: XFIX) */
enum { XP_PITCH, XP_DECAY, XP_TONE, XP_SWEEP, XP_NOISE, XP_FM, XP_DRIVE, NXP };
static const int8_t XMAP[DM_XNOISE - DM_XKICK + 1][8] = {
    {0, 1, 2, 3, 4, 5, 6, -1}, {0, 1, 2, 3, 4, 5, 6, -1}, {0, 1, 2, 3, 4, 5, 6, -1},
    {2, 1, 6, -1, -1, -1, -1, -1},                    /* the clap: TONE, DECAY, DRIVE (its pitch, sweep, FM unused) */
    {0, 1, 2, 3, 4, 5, 6, -1}, {0, 1, 2, 3, 4, 6, -1, -1},   /* the rim: no FM */
    {0, 1, 2, 3, 4, 5, 6, -1}, {2, 1, 6, -1, -1, -1, -1, -1},
};
static const float XFIX[NXP] = {60.0f, 30.0f, 76.0f, 22.0f, 92.0f, 12.0f, 18.0f};
/* the hit: pitch the note, the rest MACHINEDRUM's 0..100; lsc the length's scale (the kit's length, a short or
 * long step) */
static void x_start(dvoice_t *v, int model, float pitch, float decay, float tone, float sweep, float nz, float fm,
                    float drive, float lsc, int flags)
{
    float hz = model == DM_XCLAP || model == DM_XNOISE ? 0.0f     /* (the clap and the noise read no pitch) */
               : note_hz(pitch), d = decay * 0.01f, len, a;
    uint32_t r0 = v->rng;
    int i;
    v->env = 1.0f;                                    /* the gate: 1 until a choke */
    v->k = 1.0f;
    v->cnt = DM_ISX(model) && model != DM_XCLAP && model != DM_XTOM && model != DM_XRIM && model != DM_XNOISE
                 ? XA_DRUM : XA_SIMPLE;
    v->rng = 785u;                                    /* drums.js's noise, from its start */
    a = 1.0f + drive * (model <= DM_XHAT || model == DM_XFM ? 0.055f : 0.1f);
    switch (model) {
    case DM_XKICK:                                    /* a sine gliding down from bend x the note, a short triangle
                                                       * an octave up (the beater), a burst of high-passed noise */
        len = x_len(0.08f + d * d * 2.0f, lsc, flags);
        x_glide(&v->inc, &v->xm1, &v->xn1, hz * (1.0f + sweep / 9.0f), hz, 0.008f + (100.0f - tone) / 1800.0f);
        x_layer_db(&v->env2, &v->k2, 0.9f, len);
        x_glide(&v->xinc2, &v->xm2, &v->xn2, 2.0f * hz * (1.0f + sweep / 18.0f), 2.0f * hz, 0.015f);
        x_layer_db(&v->xe[0], &v->xk[0], fm * 0.01f * 0.3f, 0.015f + d * 0.09f);
        x_layer_db(&v->xe[1], &v->xk[1], nz * 0.01f * 0.6f, 0.003f + tone / 5000.0f);
        xsvf_set(&v->xf[0], 600.0f + tone * 60.0f, XQ_DB0);             /* the body */
        xsvf_set(&v->xf[1], 1800.0f + tone * 50.0f, XQ_DB07);           /* the click */
        break;
    case DM_XSNARE: {                                 /* a triangle and a sine through a low-pass, the wires (band-
                                                       * passed noise) and a high-passed snap */
        float mix = nz * 0.01f, bl = 0.8f * (1.0f - mix * 0.8f);
        len = x_len(0.055f + d * d * 1.1f, lsc, flags);
        x_glide(&v->inc, &v->xm1, &v->xn1, hz * (1.0f + sweep / 85.0f), hz, 0.014f);
        x_layer_db(&v->env2, &v->k2, bl, len * 0.52f);
        x_glide(&v->xinc2, &v->xm2, &v->xn2, hz * (1.48f + fm / 240.0f) * (1.0f + sweep / 130.0f),
                hz * (1.48f + fm / 240.0f), 0.009f);
        x_layer_db(&v->xe[0], &v->xk[0], bl * 0.55f, len * 0.32f);
        x_layer_db(&v->xe[1], &v->xk[1], mix * 0.9f, len);
        x_layer_db(&v->xe[2], &v->xk[2], 0.03f + sweep / 900.0f, 0.009f);
        xsvf_set(&v->xf[0], 1300.0f + tone * 65.0f, XQ_DB0);
        xsvf_set(&v->xf[1], 1100.0f * qm_exp2(tone / 32.0f), 0.45f + fm / 180.0f);
        xsvf_set(&v->xf[2], 4200.0f, XQ_DB07);
        break;
    }
    case DM_XHAT: {                                   /* six squares (the 808's ratios) through a high-pass and a
                                                       * band, and high-passed noise */
        float f0 = 150.0f + hz * 0.28f, spread = fm * 0.01f;
        len = x_len(0.018f + d * d * 1.55f, lsc, flags);
        for (i = 0; i < 6; i++) {
            v->hp[i] = 0;                             /* (Web Audio's oscillators start together, at phase 0) */
            v->hi[i] = (uint32_t)(fm_minf(f0 * (XHAT_R[i] + spread * (float)i * 0.071f), 0.45f * SR) * (4294967296.0f / SR));
        }
        x_layer_db(&v->env2, &v->k2, 0.16f, len);
        x_layer_db(&v->he, &v->hk, nz * 0.01f * 0.23f, len * 0.8f);
        xsvf_set(&v->hf[0], 1800.0f + tone * 65.0f, XQ_DB0);
        xsvf_set(&v->hf[1], fm_minf(0.42f * SR, 6500.0f + tone * 38.0f), 0.6f + sweep / 70.0f);
        xsvf_set(&v->hf[2], 4000.0f + tone * 40.0f, XQ_DB07);
        v->hsa = a;
        v->hsn = 1.0f / tanh_r(a);
        v->hdc[0] = v->hdc[1] = 0.0f;
        return;
    }
    case DM_XFM: {                                    /* 2-op FM (the depth in Hz, falling on its own: MOD DECAY),
                                                       * a little high-passed noise */
        float ratio = 0.25f * qm_exp2(tone / 20.0f), idx = hz * fm * fm * 0.0001f * 12.0f;
        len = x_len(0.04f + d * d * 2.0f, lsc, flags);
        v->inc = fm_minf(hz, 0.45f * SR) / SR;
        v->xn1 = 0;
        x_layer_db(&v->env2, &v->k2, 0.78f, len);
        v->xph2 = 0.0f;
        v->xinc2 = fm_minf(hz * ratio, 0.45f * SR) / SR;
        v->xn2 = 0;
        /* the depth from the hit (no rise), in turns a sample */
        x_layer(&v->xe[0], &v->xk[0], idx / SR, 0.008f + sweep * sweep * 0.0001f * len * 1.2f, 0.0f, 1e-5f / SR);
        x_layer_db(&v->xe[1], &v->xk[1], nz * 0.01f * 0.15f, 0.012f);
        xsvf_set(&v->xf[0], 14000.0f, XQ_DB0);
        xsvf_set(&v->xf[1], 2500.0f, XQ_DB07);
        break;
    }
    default: {                                        /* audio.js's voice: clap, tom, rim, noise */
        float glide;
        len = x_len(0.025f + d * d * 1.8f, lsc, flags);
        glide = 0.008f + len * 0.16f;
        v->rng = r0 * 0x9E3779B9u + 1u;               /* (Math.random: the voice's generator, on) */
        /* the voice's envelope, after the shaper: from its LEVEL (58 on these tracks of its kit) x 0.42 to an absolute
         * 0.0001, so that LEVEL sets the slope too */
        x_layer(&v->env2, &v->k2, 0.58f * 0.42f, len, 0.002f, 1e-4f);
        v->xn1 = 0;
        v->xn2 = 0;                                   /* the time since the hit (the clap's bursts) */
        v->xe[0] = 0.0f;
        v->xph2 = 0.0f;
        if (model == DM_XTOM) {                       /* a sine, gliding, FM'd by a sine at 1 + tone/16 */
            x_glide(&v->inc, &v->xm1, &v->xn1, fm_maxf(15.0f, hz * (1.0f + sweep / 14.0f)), fm_maxf(15.0f, hz), glide);
            v->xinc2 = fm_minf(hz * (1.0f + tone / 16.0f), 0.45f * SR) / SR;
            x_layer(&v->xe[0], &v->xk[0], hz * (fm / 55.0f) / SR, len, 0.0f, 0.01f / SR);
        } else if (model == DM_XRIM) {                /* a triangle, gliding, and a sine at 2.73 */
            x_glide(&v->inc, &v->xm1, &v->xn1, fm_maxf(15.0f, hz * (1.0f + sweep / 50.0f)), fm_maxf(15.0f, hz), glide);
            v->xinc2 = fm_minf(hz * 2.73f, 0.45f * SR) / SR;
        }
        v->xe[1] = nz * 0.01f * (model == DM_XCLAP || model == DM_XNOISE ? 0.9f : 0.2f);
        xsvf_set(&v->xf[0], fm_minf(19000.0f, 180.0f * qm_exp2(tone / 15.0f)), XQ_DB07);
        break;
    }
    }
    v->xsa = a;
    v->xsn = 1.0f / tanh_r(a);
    v->xdc[0] = v->xdc[1] = 0.0f;
    v->ph = 0.0f;
}

/* ---- sophie: Sophie's voice (github.com/mestela/schwung-sophie; Copyright (c) 2026 Matt Estela and the digisophie
 * contributors, MIT: LICENSING.md), after SPH-16's port (its
 * render_voice: the original, checked there against Sophie's own C). Per hit (Sophie's Tail: Hit), Raw feedback;
 * its kick architecture is the seventh MODEL (Sophie's pad 1). Not here: the ring delay (its 3 KB a voice), the
 * filter types other than the low-pass (the key's filter does them), METAL DECAY, Smooth feedback, the steal's fade.
 * Its fixed low-pass stays: CUTOFF 100 still closes at about 6.7 kHz (f 0.95, q 1), part of its sound. DRIVE is the
 * factory pads' middle, 58 (the key's own DRIVE adds to it). Phases in turns; drumline's sine (qsin.h qsin_x4, -60 dB
 * harmonics) for Sophie's (1e-4); the sweep's pitch exact every 16 samples, ramped between. Made at half the rate
 * (22.05 kHz, as digisophie: the busiest demo on Sophie's kit ran over on the FM-1 at the full rate, 102 %), the low-pass
 * after it at the full rate: about 160 instructions a sample, Sophie's envelopes as they were, its top octave gone. */
enum { SPH_FUSE, SPH_STACK, SPH_SPLIT, SPH_SHARD, SPH_PIPE, SPH_BOOM, SPH_KICK, NSPH };
#define SPH_CTL 16
#define SPH_IT (1.0f / FM_TWO_PI)        /* radians to turns */
static inline float sph_clip(float x) { return x / (1.0f + fm_fabsf(x)); }
static void sophie_start(dvoice_t *v, float note, float dec, const float *kn, const uint8_t *k2)
{
    int model = k2[0] % NSPH, kick = model == SPH_KICK;
    float color = kn[0], metal = kn[1], crush = (float)k2[3] * (1.0f / 127.0f);
    float hz = fm_clampf(note_hz(note), 20.0f, 10000.0f);
    float sweep = fm_clampf(((float)k2[2] - 64.0f) * (100.0f / 63.0f), -100.0f, 100.0f), r;
    if (kick)
        model = SPH_FUSE;
    v->smodel = (uint8_t)model;
    v->skick = (uint8_t)kick;
    v->scol = color;
    v->smet = metal;
    v->sfbk = (float)k2[1] * (1.0f / 127.0f);
    v->ssk = sweep * 0.01f * (kick ? 2.5f : 4.5f);
    v->env = 1.0f;                                    /* Sophie's level: -78 dB at DECAY */
    v->k = qm_decay(8.9282f / (fm_clampf(dec, 0.03f, 16.0f) * SR));
    v->spe = 1.0f;
    v->spm = qm_decay(1.0f / ((kick ? 0.075f : 0.028f) * SR));
    v->sme = 1.0f;
    v->smm = qm_decay(1.0f / (0.135f * SR));
    v->sr1 = model == SPH_PIPE ? 1.31f + color * 6.0f : model == SPH_BOOM ? 0.60f + color * 4.2f : 0.47f + color * color * 7.6f;
    v->sr2 = 1.31f + color * 11.17f;
    v->sr3 = 2.07f + (1.0f - color) * 15.73f;
    v->sbase = hz / SR;
    v->ph = 0.0f;
    v->sm1 = 0.0f;
    r = noise(&v->rng) * 0.12f * SPH_IT;              /* a little phase variation: no machine gun */
    v->sm2 = r < 0.0f ? r + 1.0f : r;
    r = noise(&v->rng) * 0.08f * SPH_IT;
    v->sm3 = r < 0.0f ? r + 1.0f : r;
    v->sat = v->sfz = v->snz = v->sfl = v->sfb = v->sch = 0.0f;
    v->scd = (int16_t)(1 + (int)(crush * crush * 31.0f));
    v->scc = 0;
    v->scl = crush >= 0.005f ? fm_exp2f(15.0f - crush * 12.0f) : 0.0f;   /* lint_qm: a quantiser's levels (5.2) */
    v->scs = v->scl > 0.0f ? 1.0f / v->scl : 0.0f;
    v->sctl = 0;
    v->inc = v->sbase * (v->ssk != 0.0f ? fm_clampf(qm_exp2(v->ssk), 18.0f / hz, 18000.0f / hz) : 1.0f);
    v->sdi = 0.0f;
    v->env2 = 0.0f;
}
/* drive 58: Sophie's curve (its units 66, a gain of 5.95), and the gain that brings a full output back to 1 */
#define SPH_DG 5.95f
#define SPH_DN 1.14600f
#define SPH_STEPS (SUB / 2 + 1)           /* the steps a sub-block can begin */
/* n steps of the voice's own sound into w[] */
static __attribute__((noinline)) void sophie_tone(dvoice_t *v, float *w, int n)
{
    const int model = v->smodel, kick = v->skick, shaped = model >= SPH_PIPE;
    const int need_m2 = kick || model <= SPH_SPLIT, need_m3 = !kick && (model == SPH_STACK || model == SPH_SPLIT);
    const float color = v->scol, metal = v->smet, fbk = v->sfbk, sk = v->ssk, r1 = v->sr1, r2 = v->sr2, r3 = v->sr3;
    /* the voice is made at half the rate (22.05 kHz): each step two samples' worth (the envelopes' multipliers
     * squared, the phases two increments), the output between two steps their mean (digisophie's way); the
     * low-pass and the gain at the full rate, after */
    const float base = v->sbase, pm = v->spm * v->spm, mm = v->smm * v->smm;
    float pm16 = v->spm * v->spm;
    const float fbgain = fbk * (2.0f + metal * 10.0f) * SPH_IT, m2gain = metal * 2.5f * SPH_IT, m2sq = metal * metal * SPH_IT;
    float pe = v->spe, me = v->sme, fz = v->sfz, nz = v->snz;
    float c = v->ph, inc = v->inc, di = v->sdi, m1p = v->sm1, m2p = v->sm2, m3p = v->sm3;
    int ctl = v->sctl;
    uint32_t rng = v->rng;
    pm16 *= pm16;
    pm16 *= pm16;
    pm16 *= pm16;                                     /* (pm^16: 16 samples on) */
    for (; n > 0; n--) {
        float bright, m1, m2 = 0.0f, m3 = 0.0f, idx, out, inc2;
        if (ctl == 0) {                               /* the sweep: the pitch 16 samples (8 steps) on, ramped to */
            float target = sk != 0.0f ? base * fm_clampf(qm_exp2(sk * pe * pm16), 18.0f / (base * SR), 18000.0f / (base * SR)) : base;
            di = (target - inc) * (1.0f / (SPH_CTL / 2));
            ctl = SPH_CTL / 2;
        }
        ctl--;
        pe *= pm;
        me *= mm;
        bright = shaped ? me : pe;
        inc += di;
        inc2 = inc + inc;
        c += inc2;
        if (c >= 1.0f) c -= fm_floorf(c);
        m1p += inc2 * r1;
        if (m1p >= 1.0f) m1p -= fm_floorf(m1p);
        m1 = qsin4(m1p + fz * fbgain);
        if (need_m2) {
            m2p += inc2 * r2;
            if (m2p >= 1.0f) m2p -= fm_floorf(m2p);
            m2 = qsin4(m2p + m1 * m2gain);
        }
        if (need_m3) {
            m3p += inc2 * r3;
            if (m3p >= 1.0f) m3p -= fm_floorf(m3p);
            m3 = qsin4(m3p);
        }
        idx = m2sq * (2.0f + 24.0f * (0.25f + bright * 0.75f));       /* the FM depth, turns */
        if (kick) {                                   /* a sine body, folded a little, a quiet FM texture */
            float body = qsin4(c), folded = qsin4(body * (1.0f + color * 2.2f) * SPH_IT);
            float tex = qsin4(c + m2 * (0.18f + fbk * 1.35f) * SPH_IT);
            nz += (noise(&rng) - nz) * 0.32f;
            out = body * (0.86f - color * 0.08f) + folded * (0.14f + color * 0.08f) + tex * metal * 0.18f + nz * pe * (0.012f + metal * 0.035f);
        } else
            switch (model) {
            default:                                  /* FUSE: two modulators in series */
                out = qsin4(c + idx * (m2 * 0.72f + m1 * 0.28f));
                break;
            case SPH_STACK:
                out = (qsin4(c + idx * 0.62f * m1) + 0.55f * qsin4(c * 0.501f + idx * 0.35f * m2) +
                       0.32f * qsin4(c * 1.997f + idx * 0.22f * m3)) * 0.56f;
                break;
            case SPH_SPLIT:
                out = 0.62f * qsin4(c + idx * m1) + 0.38f * qsin4(c * 1.003f - idx * 0.71f * m2) + 0.18f * m3;
                break;
            case SPH_PIPE: {                          /* an FM carrier and an inharmonic ring */
                float body = qsin4(c + idx * m1), rm = 0.3125f + metal * 0.5f + bright * 0.125f;
                out = (body * (1.0f - rm) + body * m1 * rm) * 1.25f;
                break;
            }
            case SPH_BOOM: {                          /* a clean fundamental, a metallic skin */
                float em = 0.0625f + metal * bright * 0.5f;
                out = qsin4(c) * (1.0f - em) + qsin4(c + idx * m1) * em;
                break;
            }
            case SPH_SHARD:                           /* a 12-bit wavetable (32 steps) and noise */
                nz += (noise(&rng) - nz) * (0.02f + color * 0.35f);
                out = qsin4(fm_floorf(c * 32.0f) * (1.0f / 32.0f) + idx * 0.55f * m1) * (0.85f - metal * 0.25f) +
                      nz * metal * 0.42f * (shaped ? bright : 1.0f);
                break;
            }
        fz = sph_clip(out * 1.4f);                    /* the feedback (Raw) */
        *w++ = out;
    }
    v->ph = c;
    v->inc = inc;
    v->sdi = di;
    v->sm1 = m1p;
    v->sm2 = m2p;
    v->sm3 = m3p;
    v->spe = pe;
    v->sme = me < 1e-6f ? 0.0f : me;
    v->sfz = fz;
    v->snz = nz;
    v->sctl = (uint8_t)ctl;
    v->rng = rng;
}
/* the steps through the envelope, the crusher and the drive, in place */
static __attribute__((noinline)) void sophie_level(dvoice_t *v, float *w, int n, float *envp)
{
    const float k = v->k * v->k, crl = v->scl, crs = v->scs;
    const int cd = v->scd > 1 ? (v->scd + 1) / 2 : 1;
    float env = *envp, att = v->sat, ch = v->sch;
    int cc = v->scc;
    for (; n > 0; n--) {
        float out;
        env *= k;
        att += (1.0f - att) * 0.163775f;              /* (Sophie's 0.085 a sample, two of them) */
        out = *w * (env * att);
        if (crl > 0.0f) {                             /* sample and hold (its count in steps), then fewer bits */
            if (cc <= 0) {
                ch = out;
                cc = cd;
            }
            cc--;
            out = fm_floorf(ch * crl + 0.5f) * crs;
        }
        *w++ = sph_clip(out * SPH_DG) * SPH_DN;
    }
    v->sat = att;
    v->sch = ch;
    v->scc = (int16_t)cc;
    *envp = env;
}
/* m samples: the steps, then two samples a step through the low-pass */
static __attribute__((noinline)) void sophie_render(dvoice_t *v, float *t, int m, float *envp)
{
    float w[SPH_STEPS], *s = w;
    float fl = v->sfl, fb = v->sfb, y = v->slast;
    const float g = v->g * 0.24f;
    int tog = v->stog;                                /* the first sample is the second of a step begun before */
    sophie_tone(v, w, (m - tog + 1) >> 1);
    sophie_level(v, w, (m - tog + 1) >> 1, envp);
    for (; m > 0; m--) {
        float o = y;                                  /* the second sample of the step: the step's own */
        if (!tog) {
            y = *s++;
            o = (o + y) * 0.5f;                       /* the first: between the last step and this one */
        }
        tog ^= 1;
        fl += 0.95f * fb;                             /* the low-pass, last (CUTOFF 100), at the full rate */
        fb += 0.95f * (o - fl - fb);
        *t++ = fl * g;
    }
    v->sfl = fm_flush(fl);
    v->sfb = fm_flush(fb);
    v->slast = y;
    v->stog = (uint8_t)tog;
}
/* clang: digisophie's core, its controls from the knobs (pitch the note; model, sweep, feedback, fold on the
 * second page) */
static void clang_start(dvoice_t *v, float note, const float *kn, const uint8_t *k2, int vel)
{
    float hz = note_hz(note);
    v->dp.phase_inc = (uint16_t)fm_clampf(hz * (65536.0f / SR), 8.0f, 24576.0f);   /* (digitakt.c's units) */
    v->dp.color = (uint8_t)(kn[0] * 127.0f + 0.5f);
    v->dp.metal = (uint8_t)(kn[1] * 127.0f + 0.5f);
    v->dp.model = (uint8_t)(k2[0] & 3u);
    v->dp.sweep = (int8_t)((int)k2[1] - 64);
    v->dp.feedback = k2[2];
    v->dp.velocity = (uint8_t)vel;
    v->dfold = k2[3];
    v->dtrig = 1;
    ds_voice_init(&v->ds);
}

/* a pitch drop: from 1 + a times the pitch, -60 dB of the way in t seconds */
static void drop_set(dvoice_t *v, float a, float t)
{
    v->pda = a;
    v->pd = 1.0f;
    v->pdk = dec_k(t);
}
/* the six partials of the hat and the tambourine, each from a place of its own */
static void partials_set(dvoice_t *v, const float *hz, float ratio, uint32_t from)
{
    for (uint32_t i = 0; i < 6; i++) {
        v->mi[i] = (uint32_t)(hz[i] * ratio * (4294967296.0f / SR));
        v->mp[i] = v->rng * (i * 0x3C6EF372u + from);
    }
}
/* the hit itself, on a voice already chosen: with_lag = the envelope's delay applies (not on a loop's
 * restart) */
static void start(drumline_t *d, dvoice_t *v, int sound, int vel, int pitch_semi, int flags, int with_lag)
{
    const uint8_t *par = d->par, *p = par + TP_DRUM(sound, 0), *kp = p + DP_K1;
    const dm_spec_t *sp;
    int model = p[DP_MODEL] % NDM, i;
    float k1, k2, k3, k4, dec, hz = 0.0f, semi = (float)pitch_semi;
    float rnd_key = (float)p[DP_RANDOM] * (1.0f / 127.0f), rnd_trk = (float)par[TP_S] * (1.0f / 127.0f);
    float rnd = fm_minf(1.0f, rnd_key + rnd_trk);
    float lscale = par[TP_R] == 64 ? 1.0f                        /* length: 0.25x .. 4x (64, at rest: 1, no exp2) */
                   : qm_exp2(((float)par[TP_R] - 64.0f) * (1.0f / 32.0f));
    static const uint8_t *const KICK_DEF = DM_DEFAULT[DM_KICK];   /* (a hole's knobs: kit_models_fix's fallback) */
    if (!dm_ok(model)) {                              /* a hole (10, the sample model): the kick at its defaults, as
                                                       * a key stored on one is loaded (project.c kit_models_fix). The
                                                       * picker never offers one; a lock, an automation lane or an
                                                       * older project can still put one in par[] and a hit here */
        model = DM_KICK;
        kp = KICK_DEF;
    }
    sp = &SPEC[model];
    if (v->model != model || !v->on)                  /* it leaves its string (also one choked while waiting) */
        slot_leave(d, v, (int)(v - d->v));
    {   /* the voice's constant part: the gains start at the chunk's first control read */
        uint32_t rng = v->rng;
        uint8_t line = v->line;
        const int vi = (int)(v - d->v);
        int keep_line = v->on && v->model == DM_RESO && model == DM_RESO && line < NRESO && holds(&dl_lown[line], d, vi);
        *v = (dvoice_t){0};
        v->rng = rng;
        v->line = keep_line ? line : 0;
        v->on = 1;
        v->sound = (uint8_t)sound;
        v->model = (uint8_t)model;
        v->mode = (uint8_t)(p[DP_MODE] % NPM);
        v->held = (uint8_t)(v->mode == PM_GATED || v->mode == PM_LOOP);
        v->hvel = (uint8_t)vel;
        v->hpitch = (int8_t)fm_clampf(semi, -127.0f, 127.0f);
        v->hflags = (uint8_t)flags;
        if (!keep_line && model == DM_RESO) {         /* a string: a free one, else the oldest owner's (any kit's) */
            int li = slot_claim(dl_lown, NRESO, d, vi);
            v->line = (uint8_t)li;
            for (i = 0; i < RESO_LEN; i++)
                dl_line[li][i] = 0;
        }
    }
    k1 = knob(kp[0], model == DM_KICK ? rnd_key : rnd, &v->rng);
    k2 = knob(kp[1], rnd, &v->rng);
    k3 = knob(kp[2], rnd, &v->rng);
    k4 = knob(kp[3], rnd, &v->rng);
    dec = 0.0f;
    if (!DM_ISX(model)) {                             /* (the x models' lengths are x_start's, x_len, and it sets env, k,
                                                       * env2 and k2 on every branch: no pow and no exp for them here) */
        dec = sp->dec_lo * qm_pow(sp->dec_hi / sp->dec_lo, k2) * lscale;
        if (flags & HF_SHORT)
            dec = fm_minf(dec, 0.06f);
        if (flags & HF_LONG)
            dec *= 4.0f;
        v->env = 1.0f;
        v->k = dec_k(dec);
        v->env2 = 1.0f;
        v->k2 = v->k;
    }
    v->g = (float)vel * (1.0f / 127.0f) * sp->trim;   /* the velocity: a gain; the chunk adds volume / pan */
    /* the track envelope: lag = the start waits 0..60 ms (and the key's own lag, another 0..60), attack = a
     * fade-in of 0..100 ms */
    v->wait = with_lag ? (int32_t)((float)(par[TP_A] + p[DP_LAG]) * (0.060f / 127.0f) * SR) : 0;
    {   /* the key's envelope: attack, hold, decay (off at 127) */
        float a = key_secs(p[DP_ATTACK]) * SR, hd = key_secs(p[DP_HOLD]) * SR;
        float dk = p[DP_DECAY] >= 127 ? 0.0f : fm_maxf(key_secs(p[DP_DECAY]), 0.001f);
        if (flags & HF_LONG)
            dk *= 4.0f;
        v->eatt = a;
        v->ehold = a + hd;
        v->edec = dk > 0.0f ? -6.9078f / (fm_maxf(dk, 0.001f) * SR) : 0.0f;
        v->eg = a > 0.0f ? 0.0f : 1.0f;
        v->et = 0;
        {   /* the filter's own: a rise, a fall (127: the key's) */
            const uint8_t *q = par + TP_DFE(sound, 0);
            v->featt = key_secs(q[DFE_A]) * SR;
            v->fedec = q[DFE_D] >= 127 ? 0.0f : -6.9078f / (fm_maxf(key_secs(q[DFE_D]), 0.001f) * SR);
            v->feg = v->featt > 0.0f ? 0.0f : v->fedec < 0.0f ? 1.0f : v->eg;
        }
    }
    {
        float at = (float)par[TP_D] * (0.100f / 127.0f) * SR;
        v->att = at < 1.0f ? 1.0f : 0.0f;
        v->attk = at < 1.0f ? 0.0f : 1.0f / at;
    }

    switch (model) {
    case DM_KICK:                                     /* a sine falling from punch x its pitch over ~30 ms;
                                                       * punch = the drop, the click and the drive; tone = the
                                                       * body's low-pass and the click's band (the beater: noise
                                                       * band-passed after the low-pass, so a dark kick still
                                                       * has its attack) */
        hz = tone_hz(16.0f, k1 * 2.5f, semi);
        drop_set(v, 1.0f + 5.0f * k3, 0.025f + 0.03f * k3);
        v->k2 = dec_k(0.004f);                        /* the click: a 4 ms noise burst */
        v->a = 1.0f + 2.0f * k3;                      /* drive */
        v->b = 1.0f * k3;                             /* click level */
        v->c1 = lp_c(200.0f * qm_exp2(6.0f * k4));
        v->c2 = lp_c(800.0f + 1200.0f * k4);          /* the click: noise in a band (the beater: a high-pass, two */
        v->c3 = lp_c(2500.0f + 5000.0f * k4);         /* low-passes, all with tone), after the body's low-pass */
        break;
    case DM_SNARE:                                    /* two sines (1 : 1.58) over band-passed noise: wires =
                                                       * the wires' share, punch = the drop and the drive */
        hz = tone_hz(90.0f, k1 * 1.8f, semi);
        v->inc2 = hz * 1.58f / SR;
        drop_set(v, 0.2f + 1.0f * k4, 0.012f);
        v->k2 = dec_k(dec * 0.5f);                    /* the body falls faster than the wires */
        v->a = (1.0f - 0.6f * k3) * (1.0f + 1.5f * k4);   /* body drive */
        v->b = 0.15f + 1.1f * k3;                     /* the wires */
        reso_set(v, 3400.0f, 5000.0f);                /* the wires: bright, wide (they sat at 2 kHz, 2.5 wide: dull) */
        break;
    case DM_HIHAT: {                                  /* metal: noise (left) to the six squares and their
                                                       * ring-mod (right); focus: the high-passed shimmer (left)
                                                       * to a bandpass focus (right) */
        float ratio = qm_exp2_fine((k1 - 0.73f) * 2.0f + semi * (1.0f / 12.0f));
        partials_set(v, METAL_HZ, ratio, 0u);
        v->pdk = lp_c(3000.0f * qm_sqrt(ratio));    /* the high-passes' coefficient (no pitch drop here) */
        v->k2 = dec_k(0.003f);                        /* a touch of click at the start */
        v->a = k3;
        v->b = k4;
        reso_set(v, 7000.0f * qm_sqrt_fine(ratio), 1500.0f);   /* (a pitch: the fine root) */
        v->g *= 1.0f + 0.5f * k4;
        break;
    }
    case DM_CLAP:                                     /* four bursts, spread = their spacing and their
                                                       * length, then a tail (its level and its band) */
        hz = tone_hz(400.0f, k1 * 2.3f, semi);
        v->k2 = dec_k(0.005f + 0.015f * k3);
        v->cnt = (int32_t)((0.005f + 0.012f * k3) * SR);
        v->a = (float)v->cnt;
        v->bursts = 3;
        v->b = 0.25f + 0.9f * k4;                     /* the tail's level */
        reso_set(v, hz, 900.0f + 600.0f * k4);
        break;
    case DM_SHAKER:                                   /* differenced noise (no lows) through a broad band high
                                                       * up (color 3.2 .. 9.7 kHz), a short fade-in (swell),
                                                       * then a softer second grain (return = how soon) */
        hz = tone_hz(3200.0f, k1 * 1.6f, semi);
        v->k2 = dec_k(0.0005f + 0.0145f * k3);        /* the swell: 0.5 .. 15 ms */
        v->cnt = (int32_t)((0.008f + 0.06f * (1.0f - k4)) * SR);   /* the grain back: 8 .. 68 ms */
        v->bursts = 1;
        v->a = 0.0f;                                  /* the last noise sample (the difference) */
        reso_set(v, hz, hz * 1.1f);
        break;
    case DM_TAMB: {                                   /* jingles: six high partials (jingle = how long they
                                                       * ring, their share) and a high-passed noise (hiss = its share and
                                                       * its ring-out); tone = brightness */
        float ratio = qm_exp2_fine((k1 - 0.73f) * 0.8f + semi * (1.0f / 12.0f));
        partials_set(v, JINGLE_HZ, ratio, 0x9E3779B9u);
        v->c1 = lp_c(2500.0f * qm_exp2(1.5f * k1));
        v->k2 = dec_k(fm_maxf(0.01f, dec * (0.15f + 0.85f * k3)));   /* the partials */
        v->k = dec_k(fm_maxf(0.01f, dec * (0.1f + 0.9f * k4)));      /* the noise */
        v->a = 0.35f + 0.65f * k4;                    /* the noise's share */
        v->b = 0.3f + 0.7f * k3;                      /* the partials' share */
        break;
    }
    case DM_RESO: {                                   /* a noise burst into a Karplus-Strong string: bright =
                                                       * the loop's damping, pluck = the burst's length,
                                                       * level and brightness */
        float len;
        hz = tone_hz(60.0f, k1 * 4.0f, semi);
        len = SR / hz;
        if (len > (float)(RESO_LEN - 2))
            len = (float)(RESO_LEN - 2);
        if (len < 4.0f)
            len = 4.0f;
        v->len = (int32_t)len;
        v->fr = len - (float)v->len;
        v->fb = qm_decay(6.9078f / (dec * hz));       /* -60 dB after dec seconds of round trips (1 - fb kept) */
        if (v->fb > 0.999f)
            v->fb = 0.999f;
        v->damp = 0.15f + 0.85f * k3;                 /* the loop's low-pass: bright */
        v->k2 = dec_k(fm_maxf(0.004f, (1.5f + 3.0f * k4) * len / SR));
        v->a = 0.5f + 0.5f * k4;                      /* the burst's level */
        v->c1 = lp_c(2000.0f * qm_exp2(3.0f * k4));  /* and its brightness */
        v->pk = 1.0f;
        break;
    }
    case DM_CONGA:                                    /* a pitch slide (slide: how far and how fast) with a
                                                       * second partial, through a soft clip (drive) */
        hz = tone_hz(90.0f, k1 * 1.8f, semi);
        v->inc2 = hz * 2.4f / SR;
        drop_set(v, 0.1f + 1.4f * k3, 0.004f + 0.02f * k3);
        v->k2 = dec_k(dec * 0.35f);
        v->a = 1.0f + 7.0f * k4;                      /* drive */
        v->b = 0.25f + 0.5f * k3;                     /* the partial's share */
        v->c1 = 1.0f / (1.0f + 0.6f * k4);            /* the drive's level compensation */
        break;
    case DM_TOM:                                      /* a sine sweeping down (sweep = how far, rate = how
                                                       * fast: the syndrum), a little filtered noise */
        hz = tone_hz(50.0f, k1 * 2.5f, semi);
        drop_set(v, 3.0f * k3, 0.5f * qm_exp2(-4.6f * k4));
        v->k2 = dec_k(0.03f);
        v->c1 = lp_c(1500.0f);
        break;
    case DM_XKICK: case DM_XSNARE: case DM_XHAT: case DM_XCLAP: case DM_XTOM: case DM_XRIM: case DM_XFM:
    case DM_XNOISE: {
        const uint8_t *px = par + TP_DRUMX(sound, 0);
        const int8_t *map = XMAP[model - DM_XKICK];
        float xp[NXP], kv[8] = {k1, k2, k3, k4, (float)px[0] * (1.0f / 127.0f), (float)px[1] * (1.0f / 127.0f),
                                (float)px[2] * (1.0f / 127.0f), (float)px[3] * (1.0f / 127.0f)};
        for (i = 0; i < NXP; i++)
            xp[i] = XFIX[i];
        for (i = 0; i < 8; i++)
            if (map[i] >= 0)
                xp[map[i]] = kv[i] * (map[i] == XP_PITCH ? 127.0f : 100.0f);
        x_start(v, model, xp[XP_PITCH] + semi, xp[XP_DECAY], xp[XP_TONE], xp[XP_SWEEP], xp[XP_NOISE], xp[XP_FM],
                xp[XP_DRIVE], lscale, flags);
        break;
    }
    case DM_SOPHIE: {
        float kn[2] = {k3, k4};
        sophie_start(v, fm_clampf(k1 * 127.0f + semi, 0.0f, 127.0f), dec, kn, par + TP_DRUMX(sound, 0));
        break;
    }
    case DM_CLANG: {                                  /* the length: the key's envelope (env / k), as the
                                                       * Digitakt's AMP was digisophie's */
        float kn[2] = {k3, k4};
        clang_start(v, fm_clampf(k1 * 127.0f + semi, 0.0f, 127.0f), kn, par + TP_DRUMX(sound, 0), vel);
        v->g = sp->trim;                              /* (the velocity: the core's own, into its soft clip) */
        v->env2 = 0.0f;
        break;
    }
    case DM_FM: {                                     /* 2-op: stepped pitch, mod = the index and the
                                                       * modulator's ratio, feedback = the modulator's
                                                       * self-modulation */
        float steps = fm_floorf(k1 * 48.0f + 0.5f) + semi;
        hz = 55.0f * qm_exp2_fine(steps * (1.0f / 12.0f));
        v->inc2 = hz * (1.0f + 3.0f * k3) / SR;
        v->pda = 1.2f * k3;                           /* the index in turns, falling with env2 */
        v->k2 = dec_k(dec * 0.4f);
        v->a = 0.4f * k4;
        break;
    }
    }
    if (model < DM_XKICK)                             /* the analytic models' oscillator: the ones above set their
                                                       * own phases (the hole never gets here: the kick, above) */
        v->inc = hz / SR;
}

#ifdef PLAT_HOST
HOST_INSTR uint32_t (*drumline_host_clock)(void); /* (the simulator's profiler: each key's time, drumline.h) */
HOST_INSTR uint32_t drumline_host_cost[DL_NSOUND][2];
#define DHC_T(v) uint32_t v = drumline_host_clock ? drumline_host_clock() : 0
#define DHC_ADD(k, j, v) do { if (drumline_host_clock) drumline_host_cost[k][j] += drumline_host_clock() - (v); } while (0)
#else
#define DHC_T(v)
#define DHC_ADD(k, j, v)
#endif
void drumline_hit(drumline_t *d, int sound, int vel, int pitch_semi, int short_gate, int long_tail)
{
    const uint8_t *p;
    dvoice_t *v;
    int mode, i;
    if (sound < 0 || sound >= DL_NSOUND)
        return;
    if (vel < 1) vel = 1;
    if (vel > 127) vel = 127;
    drumline_hitv[sound] = (uint8_t)(vel >= 127 ? 255 : vel * 2);
    p = d->par + TP_DRUM(sound, 0);
    mode = p[DP_MODE] % NPM;
    if (mode >= PM_CHOKE1)                            /* a choke group: the others of the group go */
        for (i = 0; i < NDVOICE; i++)
            if (d->v[i].on && d->v[i].mode == mode && d->v[i].sound != sound)
                fade_out(&d->v[i]);
    v = alloc(d, sound);
    {
        DHC_T(t0);
        start(d, v, sound, vel, pitch_semi, (short_gate ? HF_SHORT : 0) | (long_tail ? HF_LONG : 0), 1);
        DHC_ADD(sound, 1, t0);
    }
}


/* the x models' sample loop pieces */
#define XDC_R 0.99786534f             /* the DC blocker: 15 Hz (drums.js: a 15 Hz high-pass) */
static inline float x_tri(float ph)                             /* Web Audio's triangle: from 0, rising */
{
    float q = ph + 0.25f;
    if (q >= 0.5f)
        q -= 1.0f;
    return 4.0f * fm_fabsf(q) - 1.0f;
}
/* a square's polyBLEP at an edge (phase p, increment i, 2^32 a turn) */
static inline float x_blep(uint32_t p, uint32_t i)
{
    if (p < i) {
        float x = (float)p / (float)i;
        return x + x - x * x - 1.0f;
    }
    if (p > 0u - i) {
        float x = -(float)(0u - p) / (float)i;
        return x * x + x + x + 1.0f;
    }
    return 0.0f;
}
/* a square's band-limiting, added to its naive +1 / -1 (the six naive squares are counted from their top bits): 0
 * unless an edge is within a step (p and p +- i straddle one), the usual case */
static __attribute__((noinline)) float x_sqfix(uint32_t p, uint32_t i)
{
    if (!(((p ^ (p + i)) | (p ^ (p - i))) >> 31))
        return 0.0f;
    return x_blep(p, i) - x_blep(p ^ 0x80000000u, i);
}
#define XWRAP2(ph) do { if ((ph) >= 0.5f || (ph) < -0.5f) (ph) -= fm_floorf((ph) + 0.5f); } while (0)   /* (an FM'd
                                                                                 * phase may move a turn or more) */

/* ---- the x models a stage at a time ----
 * A voice's sources, its filters and its shaper are passes over the sub-block, each one loop that fits the registers,
 * kept once for every model that has the stage (docs/performance.md). While the attack's rise lasts (v->cnt
 * samples) the layers hold their level (a decay of 1) and x_rise applies the rise; after it the rise is 1 and the layers
 * decay. A glide past its end multiplies by 1. x * 1 is x, so the sums are the one-loop form's. */
/* how many of n samples pass before the hold and then the glide end, and the multipliers until then */
static inline int x_seg(int n, int32_t hold, int32_t glide, float *k, float *gm)
{
    if (hold > 0) {
        *k = 1.0f;
        if (n > hold)
            n = hold;
    }
    if (glide <= 0)
        *gm = 1.0f;
    else if (n > glide)
        n = glide;
    return n;
}
/* t *= e r g over the rise's next n samples (cnt left of it, q the step of r) */
static __attribute__((noinline)) void x_rise(float *t, float e, float g, int32_t cnt, float q, int n)
{
    for (; n > 0; n--, cnt--, t++)
        *t = *t * e * (1.0f - (float)cnt * q) * g;
}
/* the drum voices' rise, at the hit alone */
static inline void drum_rise(float *t, int32_t cnt, int n)
{
    if (n > 0)
        x_rise(t, 1.0f, 1.0f, cnt, 1.0f / (float)XA_DRUM, n);
}
/* a layer: d = s e, e decaying by k past the hold */
static __attribute__((noinline)) void x_env(float *d, const float *s, float *ep, float k, int32_t hold, int m)
{
    float e = *ep;
    while (m > 0) {
        float kk = k, gm;
        int n = x_seg(m, hold, 0, &kk, &gm);
        m -= n;
        hold -= n;
        do {
            e *= kk;
            *d++ = *s++ * e;
        } while (--n);
    }
    *ep = e;
}
/* the noise layer: u = noise e */
static __attribute__((noinline)) void x_hiss(uint32_t *rp, float *u, float *ep, float k, int32_t hold, int m)
{
    uint32_t rng = *rp;
    float e = *ep;
    while (m > 0) {
        float kk = k, gm;
        int n = x_seg(m, hold, 0, &kk, &gm);
        m -= n;
        hold -= n;
        do {
            e *= kk;
            *u++ = xnoise(&rng) * e;
        } while (--n);
    }
    *ep = e;
    *rp = rng;
}
/* an oscillator through its glide and its layer: a sine written to t, a triangle added to it */
typedef struct { float *ph, *inc, *e; int32_t *n; float m, k; } xosc_t;
static inline __attribute__((always_inline)) void x_osc(const xosc_t *o, float *t, int32_t hold, int m, int tri)
{
    float ph = *o->ph, inc = *o->inc, e = *o->e;
    int32_t gl = *o->n;
    while (m > 0) {
        float kk = o->k, gm = o->m;
        int n = x_seg(m, hold, gl, &kk, &gm);
        m -= n;
        hold -= n;
        if (gl > 0)
            gl -= n;
        do {
            e *= kk;
            inc *= gm;
            ph += inc;
            WRAP(ph);
            if (tri)
                *t += x_tri(ph) * e;
            else
                *t = qsin_x4(ph) * e;
            t++;
        } while (--n);
    }
    *o->ph = ph;
    *o->inc = inc;
    *o->e = e;
    *o->n = gl;
}
static __attribute__((noinline)) void x_sine(const xosc_t *o, float *t, int32_t hold, int m) { x_osc(o, t, hold, m, 0); }
static __attribute__((noinline)) void x_triangle(const xosc_t *o, float *t, int32_t hold, int m) { x_osc(o, t, hold, m, 1); }
/* a sine through its layer (e, k), its frequency moved by a second one's (xe[0] deep, in turns a sample, falling from
 * the hit on) */
static __attribute__((noinline)) void x_fm(dvoice_t *v, float *t, float *php, float *ep, float k, int32_t hold, int m)
{
    float ph = *php, inc = v->inc, ph2 = v->xph2, d = v->xe[0], e = *ep;
    const float inc2 = v->xinc2, kd = v->xk[0];
    while (m > 0) {
        float kk = k, gm = v->xm1;
        int n = x_seg(m, hold, v->xn1, &kk, &gm);
        m -= n;
        hold -= n;
        if (v->xn1 > 0)
            v->xn1 -= n;
        do {
            float mo = qsin_x4(ph2);
            e *= kk;
            inc *= gm;
            ph2 += inc2;
            WRAP(ph2);
            *t++ = qsin_x4(ph) * e;
            ph += inc + d * mo;
            XWRAP2(ph);
            d *= kd;
        } while (--n);
    }
    *php = ph;
    v->inc = inc;
    v->xph2 = ph2;
    v->xe[0] = d;
    *ep = e;
}
/* the filters, in place: the low-pass, the high-pass, the band */
static inline __attribute__((always_inline)) void x_filt(xsvf_t *fp, float *t, int m, float (*out)(xsvf_t *, float))
{
    xsvf_t f = *fp;
    for (; m > 0; m--, t++)
        *t = out(&f, *t);
    fp->s1 = fm_flush(f.s1);
    fp->s2 = fm_flush(f.s2);
}
static __attribute__((noinline)) void x_lp(xsvf_t *f, float *t, int m) { x_filt(f, t, m, xsvf_lp); }
static __attribute__((noinline)) void x_hp(xsvf_t *f, float *t, int m) { x_filt(f, t, m, xsvf_hp); }
static __attribute__((noinline)) void x_bp(xsvf_t *f, float *t, int m) { x_filt(f, t, m, xsvf_bp); }
/* the waveshaper's curve: tanh_r(clamp(x, 1) a) nrm, its two clamps made one (lim = min(a, 3): x a is past a where x is
 * past 1, and tanh_r's quotient is 1 at 3) */
static inline float x_shape(float x, float a, float lim, float nrm)
{
    float y = x * a, y2;
    if (y > lim)
        y = lim;
    if (y < -lim)
        y = -lim;
    y2 = y * y;
    return y * (27.0f + y2) / (27.0f + 9.0f * y2) * nrm;
}
/* the drum voices' end: the layers' sum t + u through the shaper, the 15 Hz DC blocker and the gain */
static __attribute__((noinline)) void x_post(float *t, const float *u, int m, float sa, float sn, float *dst, float g)
{
    float dx = dst[0], dy = dst[1];
    const float lim = fm_minf(sa, 3.0f);
    for (; m > 0; m--, t++) {
        float y = x_shape(*t + *u++, sa, lim, sn);
        dy = y - dx + XDC_R * dy;
        dx = y;
        *t = dy * g;
    }
    dst[0] = dx;
    dst[1] = fm_flush(dy);
}
/* the simpler voices' end: the shaper, then the envelope and the gain */
static __attribute__((noinline)) void x_post_env(float *t, int m, float sa, float sn, float *ep, float k, float g)
{
    float e = *ep;
    const float lim = fm_minf(sa, 3.0f);
    for (; m > 0; m--, t++) {
        e *= k;
        *t = x_shape(*t, sa, lim, sn) * e * g;
    }
    *ep = e;
}
/* the simpler voices' noise, at one level, over the source */
static __attribute__((noinline)) void x_hiss_add(uint32_t *rp, float *t, float lv, int m)
{
    uint32_t rng = *rp;
    for (; m > 0; m--, t++)
        *t += noise(&rng) * lv;
    *rp = rng;
}
/* the clap's: three bursts 12 ms apart (each a 9 ms fall to 0.01), the tail from 38 ms; tt the time since the hit */
static __attribute__((noinline)) void x_bursts(uint32_t *rp, float *t, float lv, int32_t tt, int m)
{
    uint32_t rng = *rp;
    for (; m > 0; m--, t++, tt++) {
        int32_t w = tt - (tt >= 1058 ? 1058 : tt >= 529 ? 529 : 0);
        float nl = tt >= 1676 ? lv * 0.65f : w < 397 ? lv + (0.01f - lv) * (float)w * (1.0f / 397.0f) : 0.01f;
        *t = 0.0f + noise(&rng) * nl;
    }
    *rp = rng;
}
/* the hat's six squares, band-limited: the naive sum (6 less two a square in its second half), then each square's
 * correction, in the squares' order. A square keeps its value between its edges, so the work is a count at each edge
 * (at the first sample past it) and the corrections of the two samples beside it */
static inline int x_edge(uint32_t p, uint32_t i) { return (int)((0x7FFFFFFFu - (p & 0x7FFFFFFFu)) / i) + 1; }   /* the samples
                                                                                 * from p to the first past the next edge */
static __attribute__((noinline)) void x_squares(uint32_t *hp, const uint32_t *hi, float *t, int m)
{
    int32_t turn[SUB] = {0}, sum = 6;
    int first[6], j, s;
    for (j = 0; j < 6; j++) {
        uint32_t p = hp[j], i = hi[j];
        int32_t up = p >> 31 ? 2 : -2;
        if (up > 0)
            sum -= 2;
        for (first[j] = s = x_edge(p, i); s < m; s += x_edge(p + (uint32_t)s * i, i)) {
            turn[s] += up;
            up = -up;
        }
    }
    for (s = 0; s < m; s++) {
        sum += turn[s];
        t[s] = (float)sum;
    }
    for (j = 0; j < 6; j++) {
        uint32_t p = hp[j], i = hi[j];
        int done = 0;                                 /* (the samples before it have theirs) */
        hp[j] = p + (uint32_t)m * i;
        if ((p & 0x7FFFFFFFu) < i) {                  /* the first sample is just past an edge */
            t[0] += x_sqfix(p, i);
            done = 1;
        }
        for (s = first[j]; s <= m; s += x_edge(p + (uint32_t)s * i, i)) {
            if (s > done)
                t[s - 1] += x_sqfix(p + (uint32_t)(s - 1) * i, i);
            if (s < m)
                t[s] += x_sqfix(p + (uint32_t)s * i, i);
            done = s + 1;
        }
    }
}
/* the x models, m samples into t[]: env / k the gate (a choke), env2 / k2 layer 1, ph / inc oscillator 1. Returns
 * with env 0 when the layers have all faded (the voice ends) */
static __attribute__((noinline)) void x_render(dvoice_t *v, float *t, int m, float *envp, float *env2p, float *php)
{
    const int32_t cnt = v->cnt, hold = cnt < m ? cnt : m;   /* the rise's samples here */
    float u[SUB], one = 1.0f, floor = 2e-5f;
    int faded = 1;
    if (v->model == DM_XHAT) {
        x_squares(v->hp, v->hi, t, m);
        x_env(t, t, env2p, v->k2, hold, m);
        drum_rise(t, cnt, hold);
        x_hp(&v->hf[0], t, m);
        x_bp(&v->hf[1], t, m);
        x_hiss(&v->rng, u, &v->he, v->hk, hold, m);
        drum_rise(u, cnt, hold);
        x_hp(&v->hf[2], u, m);
        x_post(t, u, m, v->hsa, v->hsn, v->hdc, v->g);
        faded = v->he < floor;
    } else {
        const xosc_t o1 = {php, &v->inc, env2p, &v->xn1, v->xm1, v->k2};
        const xosc_t o2 = {&v->xph2, &v->xinc2, &v->xe[0], &v->xn2, v->xm2, v->xk[0]};
        switch (v->model) {
        case DM_XKICK:
            x_sine(&o1, t, hold, m);
            x_triangle(&o2, t, hold, m);
            goto layers;
        case DM_XSNARE: {
            float w[SUB];
            int i;
            x_sine(&o2, t, hold, m);
            x_triangle(&o1, t, hold, m);
            drum_rise(t, cnt, hold);
            x_lp(&v->xf[0], t, m);
            x_hiss(&v->rng, u, &one, 1.0f, 0, m);     /* one noise, two layers of it */
            drum_rise(u, cnt, hold);
            x_env(w, u, &v->xe[1], v->xk[1], hold, m);
            x_bp(&v->xf[1], w, m);
            for (i = 0; i < m; i++)
                t[i] += w[i];
            x_env(u, u, &v->xe[2], v->xk[2], hold, m);
            x_hp(&v->xf[2], u, m);
            faded = v->xe[0] < floor && v->xe[1] < floor && v->xe[2] < floor;
            goto shaped;
        }
        case DM_XFM:
            x_fm(v, t, php, env2p, v->k2, hold, m);
        layers:                                       /* the body through the low-pass, the click through the high-pass */
            drum_rise(t, cnt, hold);
            x_lp(&v->xf[0], t, m);
            x_hiss(&v->rng, u, &v->xe[1], v->xk[1], hold, m);
            drum_rise(u, cnt, hold);
            x_hp(&v->xf[1], u, m);
            faded = v->xe[1] < floor && (v->model == DM_XFM || v->xe[0] < floor);
        shaped:
            x_post(t, u, m, v->xsa, v->xsn, v->xdc, v->g);
            break;
        /* audio.js's voice: the sources, the low-pass, the shaper, the envelope */
        case DM_XTOM:
            x_fm(v, t, php, &one, 1.0f, 0, m);
            x_hiss_add(&v->rng, t, v->xe[1], m);
            goto simple;
        case DM_XRIM: {
            float ph = *php, inc = v->inc, ph2 = v->xph2;
            const float inc2 = v->xinc2, m1 = v->xm1;
            int32_t n1 = v->xn1;
            int i;
            for (i = 0; i < m; i++) {
                if (n1 > 0) { inc *= m1; n1--; }
                t[i] = x_tri(ph) * 0.65f + qsin_x4(ph2) * 0.3f;
                ph += inc;
                WRAP(ph);
                ph2 += inc2;
                WRAP(ph2);
            }
            *php = ph;
            v->inc = inc;
            v->xph2 = ph2;
            v->xn1 = n1;
            x_hiss_add(&v->rng, t, v->xe[1], m);
            goto simple;
        }
        case DM_XCLAP:
            x_bursts(&v->rng, t, v->xe[1], v->xn2, m);
            v->xn2 += m;
            goto simple;
        default: {                                    /* DM_XNOISE, and a number this build does not know: the noise */
            const float lv = v->xe[1];
            uint32_t rng = v->rng;
            int i;
            for (i = 0; i < m; i++)
                t[i] = noise(&rng) * lv;
            v->rng = rng;
        }
        simple:
            floor = 1e-4f;
            x_lp(&v->xf[0], t, m);
            x_post_env(t, hold, v->xsa, v->xsn, &one, 1.0f, 1.0f);
            x_rise(t, *env2p, v->g, cnt, 1.0f / (float)XA_SIMPLE, hold);
            x_post_env(t + hold, m - hold, v->xsa, v->xsn, env2p, v->k2, v->g);
        }
    }
    v->cnt = cnt - hold;
    if (v->cnt == 0 && *env2p < floor && faded)
        *envp = 0.0f;
    if (v->k != 1.0f) {                               /* a choke: the gate falls (it is 1 otherwise) */
        float env = *envp;
        const float k = v->k;
        for (; m > 0; m--) {
            *t++ *= env;
            env *= k;
        }
        *envp = env;
    }
}
/* clang, m samples: digisophie's core (its 24 kHz pairs, its fold), times the key's length (env / k) */
static void clang_render(dvoice_t *v, float *t, int m, float *envp)
{
    int32_t buf[SUB];
    int i;
    float env = *envp, k = v->k, g = v->g * (1.0f / 2147483648.0f);
    ds_voice_render(&v->ds, &v->dp, v->dtrig, buf, (uint32_t)m);
    v->dtrig = 0;
    ds_fold_block(buf, (uint32_t)m, v->dfold);
    for (i = 0; i < m; i++) {
        t[i] = (float)buf[i] * env * g;
        env *= k;
    }
    *envp = env;
}

/* ---- one voice, m samples (<= SUB) of mono into t[] ---- */
/* Keep the kit kernels out of line to reduce linked flash (LOOM bd66029). */
static __attribute__((noinline)) void render_voice(dvoice_t *v, int16_t *line, float *t, int m)
{
    int i;
    float env = v->env, k = v->k, env2 = v->env2, k2 = v->k2, ph = v->ph, inc = v->inc, g = v->g;
    uint32_t rng = v->rng;
    switch (v->model) {
    case DM_KICK: {
        float pd = v->pd, pdk = v->pdk, pda = v->pda, drive = v->a, click = v->b, c = v->c1, f1 = v->f1;
        float ch = v->c2, cl = v->c3, f2 = v->f2, f3 = v->f3, f4 = v->f4;
        for (i = 0; i < m; i++) {
            float y, n;
            pd *= pdk;
            ph += inc * (1.0f + pda * pd);
            WRAP(ph);
            y = clip3(qsin_x4(ph) * env * drive);
            f1 += c * (y - f1);                       /* tone: the body's low-pass */
            n = noise(&rng) * env2 * click;
            f3 += cl * (n - f3);                      /* the click, in its band */
            f4 += cl * (f3 - f4);
            f2 += ch * (f4 - f2);
            t[i] = (f1 + f4 - f2) * g;
            env *= k;
            env2 *= k2;
        }
        v->pd = pd;
        v->f1 = f1;
        v->f2 = fm_flush(f2);
        v->f3 = fm_flush(f3);
        v->f4 = fm_flush(f4);
        break;
    }
    case DM_SNARE: {
        float pd = v->pd, pdk = v->pdk, pda = v->pda, ph2 = v->ph2, inc2 = v->inc2;
        float c1 = v->c1, c2 = v->c2, c3 = v->c3, f1 = v->f1, f2 = v->f2, body = v->a, snap = v->b;
        for (i = 0; i < m; i++) {
            float r = 1.0f + pda * pd, y, n;
            pd *= pdk;
            ph += inc * r;
            ph2 += inc2 * r;
            WRAP(ph);
            WRAP(ph2);
            n = noise(&rng) * c3 + c1 * f1 + c2 * f2;
            f2 = f1;
            f1 = n;
            y = clip3((qsin_x4(ph) * 0.6f + qsin_x4(ph2) * 0.4f) * env2 * body) + n * env * snap;
            t[i] = y * g;
            env *= k;
            env2 *= k2;
        }
        v->pd = pd;
        v->ph2 = ph2;
        v->f1 = f1;
        v->f2 = f2;
        break;
    }
    case DM_HIHAT: {
        uint32_t p0 = v->mp[0], p1 = v->mp[1], p2 = v->mp[2], p3 = v->mp[3], p4 = v->mp[4], p5 = v->mp[5];
        const uint32_t i0 = v->mi[0], i1 = v->mi[1], i2 = v->mi[2], i3 = v->mi[3], i4 = v->mi[4], i5 = v->mi[5];
        float c = v->pdk, f1 = v->f1, f2 = v->f2, f3 = v->f3, f4 = v->f4, c1 = v->c1, c2 = v->c2, c3 = v->c3;
        float era = v->a, tone = v->b, nz = 1.0f - era, mt = era * 0.6f, rm = era * 0.4f;
        for (i = 0; i < m; i++) {
            uint32_t cnt;
            float x, y, bp;
            p0 += i0; p1 += i1; p2 += i2; p3 += i3; p4 += i4; p5 += i5;
            cnt = (p0 >> 31) + (p1 >> 31) + (p2 >> 31) + (p3 >> 31) + (p4 >> 31) + (p5 >> 31);
            x = (float)(int32_t)(6 - 2 * (int32_t)cnt) * (1.0f / 6.0f) * mt;
            x += (float)(int32_t)(1 - 2 * (int32_t)((p0 ^ p3) >> 31)) * rm;   /* the ring-mod of two */
            x += noise(&rng) * nz;
            f1 += c * (x - f1);                       /* two one-pole high-passes */
            y = x - f1;
            f2 += c * (y - f2);
            y -= f2;
            bp = y * c3 + c1 * f3 + c2 * f4;          /* the bandpass focus */
            f4 = f3;
            f3 = bp;
            y += (bp - y) * tone;
            t[i] = y * (env + 0.5f * env2) * g;
            env *= k;
            env2 *= k2;
        }
        v->mp[0] = p0; v->mp[1] = p1; v->mp[2] = p2; v->mp[3] = p3; v->mp[4] = p4; v->mp[5] = p5;
        v->f1 = f1;
        v->f2 = f2;
        v->f3 = fm_flush(f3);
        v->f4 = fm_flush(f4);
        break;
    }
    case DM_CLAP: {
        float c1 = v->c1, c2 = v->c2, c3 = v->c3, f1 = v->f1, f2 = v->f2, tail = v->b;
        int32_t cnt = v->cnt, bursts = v->bursts, gap = (int32_t)v->a;
        for (i = 0; i < m; i++) {
            float n = noise(&rng) * c3 + c1 * f1 + c2 * f2;
            f2 = f1;
            f1 = n;
            if (bursts && --cnt == 0) {               /* the next burst */
                cnt = gap;
                bursts--;
                env2 = 1.0f;
            }
            t[i] = n * (env2 + tail * env) * 0.45f * g;
            env *= k;
            env2 *= k2;
        }
        v->cnt = cnt;
        v->bursts = bursts;
        v->f1 = f1;
        v->f2 = f2;
        break;
    }
    case DM_SHAKER: {
        float c1 = v->c1, c2 = v->c2, c3 = v->c3, f1 = v->f1, f2 = v->f2, x1 = v->a;
        int32_t cnt = v->cnt, bursts = v->bursts;
        for (i = 0; i < m; i++) {
            float x = noise(&rng), n = (x - x1) * c3 + c1 * f1 + c2 * f2;
            x1 = x;
            f2 = f1;
            f1 = n;
            if (bursts && --cnt == 0) {               /* the shake back: a second grain, ~10 dB under the
                                                       * first, on top of what still sounds (never a gap) */
                bursts--;
                env = fm_maxf(env, 0.32f);
            }
            t[i] = n * env * (1.0f - env2) * g;
            env *= k;
            env2 *= k2;
        }
        v->cnt = cnt;
        v->bursts = bursts;
        v->f1 = f1;
        v->f2 = f2;
        v->a = x1;
        break;
    }
    case DM_TAMB: {
        uint32_t p0 = v->mp[0], p1 = v->mp[1], p2 = v->mp[2], p3 = v->mp[3], p4 = v->mp[4], p5 = v->mp[5];
        const uint32_t i0 = v->mi[0], i1 = v->mi[1], i2 = v->mi[2], i3 = v->mi[3], i4 = v->mi[4], i5 = v->mi[5];
        float c = v->c1, f1 = v->f1, f2 = v->f2, nz = v->a, mt = v->b;
        for (i = 0; i < m; i++) {
            uint32_t cnt;
            float x, y;
            p0 += i0; p1 += i1; p2 += i2; p3 += i3; p4 += i4; p5 += i5;
            cnt = (p0 >> 31) + (p1 >> 31) + (p2 >> 31) + (p3 >> 31) + (p4 >> 31) + (p5 >> 31);
            x = (float)(int32_t)(6 - 2 * (int32_t)cnt) * (1.0f / 6.0f) * env2 * mt;
            x += noise(&rng) * env * nz;
            f1 += c * (x - f1);                       /* two one-pole high-passes */
            y = x - f1;
            f2 += c * (y - f2);
            y -= f2;
            t[i] = y * g;
            env *= k;
            env2 *= k2;
        }
        v->mp[0] = p0; v->mp[1] = p1; v->mp[2] = p2; v->mp[3] = p3; v->mp[4] = p4; v->mp[5] = p5;
        v->f1 = f1;
        v->f2 = f2;
        break;
    }
    case DM_RESO: {
        int32_t w = v->w, len = v->len;
        float fr = v->fr, lp = v->lp, fb = v->fb, damp = v->damp, pk = 0.0f, bl = v->a, c = v->c1, f1 = v->f1;
        if (env2 > 1e-5f) {                           /* the strike still sounding */
            for (i = 0; i < m; i++) {
                int32_t r0 = (w - len) & (RESO_LEN - 1), r1 = (r0 - 1) & (RESO_LEN - 1);
                float a = (float)line[r0], b = (float)line[r1], y, x;
                y = (a + (b - a) * fr) * (1.0f / 16384.0f);
                lp += damp * (y - lp);                /* the loop's low-pass: the string darkens */
                f1 += c * (noise(&rng) - f1);         /* the strike: a burst, bright or soft */
                x = (f1 * env2 * bl + lp * fb) * 16384.0f;
                line[w] = (int16_t)(x > 32767.0f ? 32767.0f : x < -32767.0f ? -32767.0f : x);
                w = (w + 1) & (RESO_LEN - 1);
                t[i] = y * 1.4f * g;
                pk = fm_maxf(pk, fm_fabsf(y));
                env2 *= k2;
            }
        } else {                                      /* past -100 dB: the string rings on its own. The
                                                       * line holds |values| <= 32767, so |y| and the
                                                       * low-pass stay under 2 and lp * fb * 16384 fits an
                                                       * int16 without the clamp */
            for (i = 0; i < m; i++) {
                int32_t r0 = (w - len) & (RESO_LEN - 1), r1 = (r0 - 1) & (RESO_LEN - 1);
                float a = (float)line[r0], b = (float)line[r1], y;
                y = (a + (b - a) * fr) * (1.0f / 16384.0f);
                lp += damp * (y - lp);
                line[w] = (int16_t)(lp * fb * 16384.0f);
                w = (w + 1) & (RESO_LEN - 1);
                t[i] = y * 1.4f * g;
                pk = fm_maxf(pk, fm_fabsf(y));
            }
        }
        v->w = w;
        v->lp = fm_flush(lp);
        v->f1 = f1;
        v->pk = fm_maxf(pk, v->pk * 0.7f);            /* held over a period: a quiet stretch of the
                                                       * string is not its end */
        break;
    }
    case DM_CONGA: {
        float pd = v->pd, pdk = v->pdk, pda = v->pda, ph2 = v->ph2, inc2 = v->inc2, p2g = v->b, drive = v->a;
        float comp = v->c1;
        for (i = 0; i < m; i++) {
            float r = 1.0f + pda * pd, y;
            pd *= pdk;
            ph += inc * r;
            ph2 += inc2 * r;
            WRAP(ph);
            WRAP(ph2);
            y = qsin_x4(ph) * env + qsin_x4(ph2) * env2 * p2g;
            t[i] = clip3(y * drive) * comp * g;
            env *= k;
            env2 *= k2;
        }
        v->pd = pd;
        v->ph2 = ph2;
        break;
    }
    case DM_TOM: {
        float pd = v->pd, pdk = v->pdk, pda = v->pda, c = v->c1, f1 = v->f1;
        for (i = 0; i < m; i++) {
            float y;
            pd *= pdk;
            ph += inc * (1.0f + pda * pd);
            WRAP(ph);
            f1 += c * (noise(&rng) - f1);
            y = qsin_x4(ph) * env + f1 * env2 * 0.25f;
            t[i] = y * g;
            env *= k;
            env2 *= k2;
        }
        v->pd = pd;
        v->f1 = f1;
        break;
    }
    case DM_FM: {
        float ph2 = v->ph2, inc2 = v->inc2, idx = v->pda, fb = v->a, mo = v->f1;
        for (i = 0; i < m; i++) {
            ph += inc;
            ph2 += inc2;
            WRAP(ph);
            WRAP(ph2);
            mo = qsin4(ph2 + mo * fb);               /* the modulator, with its own feedback */
            t[i] = qsin4(ph + mo * idx * env2) * env * g;
            env *= k;
            env2 *= k2;
        }
        v->ph2 = ph2;
        v->f1 = mo;
        break;
    }
    case DM_XKICK: case DM_XSNARE: case DM_XHAT: case DM_XCLAP: case DM_XTOM: case DM_XRIM: case DM_XFM:
    case DM_XNOISE:
        x_render(v, t, m, &env, &env2, &ph);          /* (it ends the voice with env 0, layer 1 under 2e-5) */
        rng = v->rng;
        break;
    case DM_CLANG:
        clang_render(v, t, m, &env);
        break;
    case DM_SOPHIE:
        sophie_render(v, t, m, &env);
        ph = v->ph;                                   /* (its own: written back below) */
        rng = v->rng;
        break;
    default:                                     /* (a model with no voice: silence) */
        for (i = 0; i < m; i++)
            t[i] = 0.0f;
        env = 0.0f;
        break;
    }
    v->env = env;
    v->env2 = env2;
    v->ph = ph;
    v->rng = rng;
    v->age += (uint32_t)m;
    if (v->model == DM_RESO) {
        if (env2 < 1e-3f && v->pk < 1e-4f && v->age > 4u * (uint32_t)v->len)
            v->on = 0;
    } else if (env < 1e-4f && env2 < 1e-4f) {
        v->on = 0;
    }
}


/* ---- the key's own stage: filter, drive, envelope, after the model ---- */
/* the key's envelope at t samples after the hit: a linear rise to the attack's end, flat to the hold's end,
 * then an exponential fall (none: decay off) */
static inline float key_env(const dvoice_t *v, float t)
{
    if (t < v->eatt)
        return t / v->eatt;
    if (t < v->ehold || v->edec == 0.0f)
        return 1.0f;
    return qm_exp(v->edec * (t - v->ehold));
}
/* the filter's envelope there, e the key's: its rise times the key's, or its own fall from the rise's end */
static inline float key_fenv(const dvoice_t *v, float t, float e)
{
    if (t < v->featt)
        return t / v->featt * (v->fedec < 0.0f ? 1.0f : e);
    return v->fedec < 0.0f ? qm_exp(v->fedec * (t - v->featt)) : e;
}
/* m samples (<= SUB) of the voice's output in t[], in place (non-neutral keys: filter, drive, or envelope). */
static __attribute__((noinline)) void key_post_run(const uint8_t *p, dvoice_t *v, float *t, int m)
{
    int i, ft = p[DP_FTYPE] % NDF, filt = ft != DF_OFF, drv = p[DP_DRIVE] > 0;
    float e0 = v->eg, e1, de;
    if (ft != v->ftype) {                            /* another type: from rest */
        v->fz1 = v->fz2 = 0.0f;
        v->ftype = (uint8_t)ft;
    }
    uint32_t t1 = v->et + (uint32_t)m;
    e1 = key_env(v, (float)t1);
    de = (e1 - e0) * (1.0f / (float)m);
    if (filt) {                                      /* a TPT state-variable section, its cutoff on the envelope */
        /* cutoff 50 Hz .. 20 kHz, the envelope's reach +-6 octaves, Q 0.5 .. 10 */
        const int own = v->featt > 0.0f || v->fedec < 0.0f;   /* its own envelope: else the key's, as it was */
        const float f0 = own ? v->feg : e0, f1 = own ? key_fenv(v, (float)t1, e1) : e1;
        float oct = (float)p[DP_CUT] * (8.64385619f / 127.0f) + ((float)p[DP_FENV] - 64.0f) * (6.0f / 64.0f) * 0.5f * (f0 + f1);
        float hz = 50.0f * qm_exp2(oct), a1, a2, a3, k = 2.0f * qm_exp2((float)p[DP_RES] * (-4.3f / 127.0f));
        float z1 = v->fz1, z2 = v->fz2;
        hz = hz > 0.45f * SR ? 0.45f * SR : hz < 20.0f ? 20.0f : hz;
        qm_tpt(hz / SR, k, &a1, &a2, &a3);
        for (i = 0; i < m; i++) {
            float x = t[i], v3 = x - z2, v1 = a1 * z1 + a2 * v3, v2 = z2 + a2 * z1 + a3 * v3;
            z1 = 2.0f * v1 - z1;
            z2 = 2.0f * v2 - z2;
            t[i] = ft == DF_LP ? v2 : ft == DF_HP ? x - k * v1 - v2 : k * v1;
        }
        v->fz1 = fm_flush(z1);
        v->fz2 = fm_flush(z2);
        if (own)
            v->feg = f1;
    }
    if (drv) {                                       /* gain 1..16; a peak of 0.5 (a drum's, about) keeps its level */
        float d = (float)p[DP_DRIVE] * (1.0f / 127.0f), dg = 1.0f + 15.0f * d * d, mk = 0.5f / tanh_r(0.5f * dg);
        for (i = 0; i < m; i++)
            t[i] = tanh_r(t[i] * dg) * mk;
    }
    if (e0 != 1.0f || e1 != 1.0f) {
        float e = e0;
        for (i = 0; i < m; i++) {
            e += de;
            t[i] *= e;
        }
    }
    v->eg = e1;
    v->et = t1;
    if (v->edec < 0.0f && (float)t1 > v->ehold && e1 < 1e-4f)
        v->on = 0;                                   /* the key's decay has run out: the voice ends */
}
static inline void key_post(const uint8_t *p, dvoice_t *v, float *t, int m)
{
    int ft = p[DP_FTYPE] % NDF;
    if (ft == DF_OFF && v->ftype == DF_OFF && !p[DP_DRIVE] && v->eatt == 0.0f && v->edec == 0.0f) {
        v->et += (uint32_t)m;
        return;
    }
    key_post_run(p, v, t, m);
}

/* the key's volume in dB: 0 silent, 1..76 = -30..0 dB, 76..127 = 0..+20 dB */
static float volume_lin(int v)
{
    if (v <= 0)
        return 0.0f;
    if (v < VOL0)
        return qm_db2lin((float)(v - VOL0) * (30.0f / (float)(VOL0 - 1)));
    return qm_db2lin((float)(v - VOL0) * (20.0f / (float)(127 - VOL0)));
}

/* the chunk's targets from par[]: volume, pan, the key's sends; ramped over m samples. A key muted at the mixer
 * (amute) fades out over ~5 ms, its output and its sends (v->mq: at once on a fresh voice) */
static void control(const uint8_t *par, dvoice_t *v, int m, uint32_t amute)
{
    const uint8_t *p = par + TP_DRUM(v->sound, 0);
    float a = (float)p[DP_PAN] * (1.0f / 127.0f), lin, l, r, s1, s2, im;
    const int mt = amute >> v->sound & 1u ? 255 : 0, st = (m * 255 + 219) / 220;
    lin = volume_lin(p[DP_VOLUME]);
    if (v->age == 0)
        v->mq = (uint8_t)mt;
    else if (v->mq != mt)
        v->mq = (uint8_t)(mt ? (v->mq + st > 255 ? 255 : v->mq + st) : (v->mq - st < 0 ? 0 : v->mq - st));
    if (v->mq)
        lin *= (float)(255 - v->mq) * (1.0f / 255.0f);
    l = lin * qm_sin_turns(0.25f * (1.0f - a));       /* constant power: cos, sin of a quarter turn */
    r = lin * qm_sin_turns(0.25f * a);
    s1 = lin * (float)p[DP_SEND1] * (1.0f / 127.0f);
    s2 = lin * (float)p[DP_SEND2] * (1.0f / 127.0f);
    if (v->age == 0) {                                /* a fresh voice starts at its gains */
        v->g2[0] = l; v->g2[1] = r; v->gs[0] = s1; v->gs[1] = s2;
    }
    im = 1.0f / (float)m;
    v->dgl = (l - v->g2[0]) * im;
    v->dgr = (r - v->g2[1]) * im;
    v->gs[0] = s1;                                      /* the sends step: a send's zipper is buried in the effect */
    v->gs[1] = s2;
}

/* ---- the dynamic filter ---- */
void drumline_filter(drumline_t *d, int type, int locut, int comp, int drive, int hicut)
{
    dynf_t *f = &d->f;
    float c = fm_clampf((float)comp * (1.0f / 127.0f), 0.0f, 1.0f);
    float dr = fm_clampf((float)drive * (1.0f / 127.0f), 0.0f, 1.0f);
    if (type != FT_DYNAMIC) {
        if (f->on) {                                  /* leaving: the states start clean next time */
            int i;
            for (i = 0; i < 8; i++)
                f->lo[i] = f->hi[i] = 0.0f;
            f->env = 0.0f;
            f->gain = 1.0f;
        }
        f->on = 0;
        return;
    }
    f->on = 1;
    f->lo_on = (uint8_t)(locut > 0);
    f->hi_on = (uint8_t)(hicut < 127);
    f->drv_on = (uint8_t)(drive > 0);
    /* low cut 20 Hz .. 2 kHz, hi cut 300 Hz .. 20 kHz; each one-pole's cutoff is raised a little so that
     * the pair in series is -3 dB at the frequency shown */
    f->lc = lp_c(20.0f * qm_exp2((float)locut * (6.64f / 127.0f)) * 0.64f);
    f->hc = lp_c(300.0f * qm_exp2((float)hicut * (6.06f / 127.0f)) * 1.55f);
    /* the compressor: the threshold falls to -24 dB, the ratio rises to 10:1, with make-up gain */
    f->thr = qm_db2lin(-24.0f * c);
    f->slope = 1.0f - 1.0f / (1.0f + 9.0f * c);
    f->makeup = qm_db2lin(18.0f * c);
    /* the drive: a tanh shape on the signal times 1..16 */
    f->drive = 1.0f + 15.0f * dr * dr;
    f->dcomp = 0.6f + 0.4f / f->drive;
}


/* a pair of channels through the low cut (two one-poles' high-passes a channel), st: L1 L2 R1 R2 */
static __attribute__((noinline)) void dynf_lo2(float c, float *st, float *l, float *r, int m)
{
    int i;
    float a0 = st[0], a1 = st[1], b0 = st[2], b1 = st[3];
    for (i = 0; i < m; i++) {
        float x = l[i], y;
        a0 += c * (x - a0);
        y = x - a0;
        a1 += c * (y - a1);
        l[i] = y - a1;
        x = r[i];
        b0 += c * (x - b0);
        y = x - b0;
        b1 += c * (y - b1);
        r[i] = y - b1;
    }
    st[0] = fm_flush(a0); st[1] = fm_flush(a1); st[2] = fm_flush(b0); st[3] = fm_flush(b1);
}
/* the same through the hi cut (two low-passes a channel) */
static __attribute__((noinline)) void dynf_hi2(float c, float *st, float *l, float *r, int m)
{
    int i;
    float a0 = st[0], a1 = st[1], b0 = st[2], b1 = st[3];
    for (i = 0; i < m; i++) {
        a0 += c * (l[i] - a0);
        a1 += c * (a0 - a1);
        l[i] = a1;
        b0 += c * (r[i] - b0);
        b1 += c * (b0 - b1);
        r[i] = b1;
    }
    st[0] = fm_flush(a0); st[1] = fm_flush(a1); st[2] = fm_flush(b0); st[3] = fm_flush(b1);
}
/* the compressor's gain ramped from g0 by dg a sample, through the drive when on: a pair, in place */
static __attribute__((noinline)) void dynf_gain2(const dynf_t *f, float g0, float dg, float *l, float *r, int m)
{
    int i;
    if (f->drv_on) {
        float dv = f->drive, dc = f->dcomp;
        for (i = 0; i < m; i++) {
            g0 += dg;
            l[i] = tanh_r(l[i] * g0 * dv) * dc;
            r[i] = tanh_r(r[i] * g0 * dv) * dc;
        }
    } else {
        for (i = 0; i < m; i++) {
            g0 += dg;
            l[i] *= g0;
            r[i] *= g0;
        }
    }
}
/* the sends' pair can be left as it is (2026-12-18): every input word +0 and the states of their cuts that run exactly
 * 0, so each stage would give +0 again (those states stay 0, g * +0 is +0, tanh_r(+0) * dc is +0). Bits, not values:
 * a -0 or a denormal runs the filter, so the skip is the filter's own result bit for bit */
static inline int dynf_sends_idle(const dynf_t *f, const float *s1, const float *s2, int m)
{
    uint32_t o = 0, w;
    int i;
    for (i = 4; i < 8; i++) {
        if (f->lo_on) {
            __builtin_memcpy(&w, &f->lo[i], 4); o |= w;
        }
        if (f->hi_on) {
            __builtin_memcpy(&w, &f->hi[i], 4); o |= w;
        }
    }
    if (o)
        return 0;
    for (i = 0; i < m; i++) {
        __builtin_memcpy(&w, &s1[i], 4); o |= w;
        __builtin_memcpy(&w, &s2[i], 4); o |= w;
    }
    return o == 0;
}
/* m samples (<= SUB) of the dry pair and its two sends (mono) through the filter, in place (LOOM fdfddc0): the sends as
 * the pair -- its cuts (states of their own), the compressor's gain (keyed by the pair alone) and the drive. The pair's
 * arithmetic is as it was before the sends came in; the sends' pair is skipped while idle (dynf_sends_idle) */
#ifdef PLAT_HOST
HOST_INSTR int drumline_host_nogate;               /* (drumline_test: 1 runs the sends' pair always, for the gate's bit-for-bit check) */
HOST_INSTR uint32_t drumline_host_gated;           /* (drumline_test: the sub-blocks the gate skipped the sends' pair in) */
#define DYNF_SENDS(f, s1, s2, m) (drumline_host_nogate || !dynf_sends_idle(f, s1, s2, m) || (drumline_host_gated++, 0))
#else
#define DYNF_SENDS(f, s1, s2, m) (!dynf_sends_idle(f, s1, s2, m))
#endif
static __attribute__((noinline)) void dynf_run(dynf_t *f, float *l, float *r, float *s1, float *s2, int m)
{
    int i;
    float pk = 0.0f, g0 = f->gain, g1, dg;
    const int snd = DYNF_SENDS(f, s1, s2, m);
    if (f->lo_on) {
        dynf_lo2(f->lc, f->lo, l, r, m);
        if (snd)
            dynf_lo2(f->lc, f->lo + 4, s1, s2, m);
    }
    if (f->hi_on) {
        dynf_hi2(f->hc, f->hi, l, r, m);
        if (snd)
            dynf_hi2(f->hc, f->hi + 4, s1, s2, m);
    }
    /* the compressor: a peak follower (instant up, ~100 ms down, stepped per sub-block), the gain
     * ramped across the block */
    for (i = 0; i < m; i++)
        pk = fm_maxf(pk, fm_maxf(fm_fabsf(l[i]), fm_fabsf(r[i])));
    if (pk > f->env)
        f->env = pk;
    else
        f->env += (pk - f->env) * (0.0073f * (float)m * (1.0f / 32.0f));
    g1 = f->makeup;
    if (f->env > f->thr)
        g1 *= qm_exp2(-f->slope * qm_log2(f->env / f->thr));
    f->gain = g1;
    dg = (g1 - g0) * (1.0f / (float)m);
    dynf_gain2(f, g0, dg, l, r, m);
    if (snd)
        dynf_gain2(f, g0, dg, s1, s2, m);
}

/* t added to a pair at its gains g[0], g[1], each moving by its step a sample (the voice's gl / gr, or its sends,
 * gs1 / gs2, which hold: a step of 0) */
static __attribute__((noinline)) void mix_pair(const float *t, float *a, float *b, float *g, float da, float db, int m)
{
    float ga = g[0], gb = g[1];
    for (; m > 0; m--) {
        float x = *t++;
        ga += da;
        gb += db;
        *a++ += x * ga;
        *b++ += x * gb;
    }
    g[0] = ga;
    g[1] = gb;
}
/* a voice at a time over the whole call, then the bus a sub-block at a time: on the FM-1 the models' code runs from
 * the flash through a small cache, and a sub-block at a time every voice's code came in again for each one (a kit of
 * five models taking turns forty times a block). Each sample's sum is the voices' in the same order as
 * before, the bus sees the same sub-blocks in the same order: the same output. The buffers start at 0 (the bus
 * filters l / r and the sends in place) */
uint32_t drumline_render_mask(drumline_t *d, uint32_t mask, float *l, float *r, float *s1, float *s2, float *kick, uint32_t n)
{
    uint32_t c, any = 0;
    int vi;
    for (vi = 0; vi < NDVOICE; vi++) {
        dvoice_t *v = &d->v[vi];
        if (!(mask >> vi & 1u))
            continue;
        for (c = 0; c < n && v->on; c += CR) {
            int m = (int)(n - c < CR ? n - c : CR), o;
            control(d->par, v, m, d->amute);
            for (o = 0; o < m && v->on; o += SUB) {
                float t[SUB];
                int mm = m - o < SUB ? m - o : SUB, i, from = 0;
                const uint32_t at = c + (uint32_t)o;
                if (v->wait > 0) {                    /* lag: the hit has not started yet */
                    if (v->wait >= mm) {
                        v->wait -= mm;
                        continue;
                    }
                    from = v->wait;
                    v->wait = 0;
                    for (i = 0; i < from; i++)
                        t[i] = 0.0f;
                }
                any |= 1u << (at / SUB);
                {
                    DHC_T(t0);
                    render_voice(v, dl_line[v->line < NRESO ? v->line : 0], t + from, mm - from);
                    key_post(d->par + TP_DRUM(v->sound, 0), v, t + from, mm - from);
                    DHC_ADD(v->sound, 0, t0);
                }
                if (v->att != 1.0f) {                 /* the attack's fade-in, until it is up */
                    float att = v->att;
                    const float attk = v->attk;
                    for (i = 0; i < mm; i++) {
                        t[i] *= att;
                        att += attk;
                        if (att > 1.0f)
                            att = 1.0f;
                    }
                    v->att = att;
                }
                if (kick && (v->sound == 0 || v->model == DM_KICK)) {   /* the kicks alone (a slot that hears them): the first key
                                                   * and every kick model, mono, before pan, at 0.70710678, with the attack.
                                                   * The tap is after key_post, and takes the key's
                                                   * mute at the mixer (mq) as the voice's gains do: a muted kick is muted
                                                   * wherever it is heard (ours on purpose: upstream's tap ignores it) */
                    float *pk = kick + at, kf = 0.70710678f;
                    if (v->mq)
                        kf *= (float)(255 - v->mq) * (1.0f / 255.0f);
                    for (i = 0; i < mm; i++)
                        pk[i] += t[i] * kf;
                }
                mix_pair(t, l + at, r + at, v->g2, v->dgl, v->dgr, mm);
                /* A key that sends nothing (the usual): no send adds, chosen once. x * 0 is +-0 for a finite x,
                 * and a sum with +-0 is itself (a buffer is zeroed to +0, so never -0); only a non-finite x
                 * differs: its NaN no longer reaches the sends. */
                if (v->gs[0] != 0.0f || v->gs[1] != 0.0f)
                    mix_pair(t, s1 + at, s2 + at, v->gs, 0.0f, 0.0f, mm);
                if (!v->on) {
                    slot_leave(d, v, vi);
                    if (v->held && v->mode == PM_LOOP)   /* loop: from the start again while held */
                        start(d, v, v->sound, v->hvel, v->hpitch, v->hflags, 0);
                }
            }
        }
    }
    return any;
}
void drumline_bus(drumline_t *d, uint32_t any, float *l, float *r, float *s1, float *s2, uint32_t n)
{
    uint32_t c;
    if (d->f.on)                                  /* the bus: the dynamic filter, a sub-block at a time where a voice
                                                   * sounded or its envelope still rings */
        for (c = 0; c < n; c += SUB) {
            int mm = (int)(n - c < SUB ? n - c : SUB);
            if ((any >> (c / SUB) & 1u) || d->f.env > 1e-5f)
                dynf_run(&d->f, l + c, r + c, s1 + c, s2 + c, mm);
        }
}
void drumline_render(drumline_t *d, float *l, float *r, float *s1, float *s2, float *kick, uint32_t n)
{
    drumline_bus(d, drumline_render_mask(d, ~0u, l, r, s1, s2, kick, n), l, r, s1, s2, n);
}
void drumline_amute(drumline_t *d, uint32_t keys) { d->amute = (uint16_t)keys; }
uint32_t drumline_shareable(const drumline_t *d)
{
    uint32_t m = 0;
    int i;
    for (i = 0; i < NDVOICE; i++) {
        const dvoice_t *v = &d->v[i];
        if (v->on && v->model != DM_RESO && !(v->held && v->mode == PM_LOOP))
            m |= 1u << i;
    }
    return m;
}


int drumline_sounding(const drumline_t *d)
{
    int i;
    for (i = 0; i < NDVOICE; i++)
        if (d->v[i].on)
            return 1;
    return 0;
}
int drumline_voices(const drumline_t *d)
{
    int i, n = 0;
    for (i = 0; i < NDVOICE; i++)
        n += d->v[i].on != 0;
    return n;
}
