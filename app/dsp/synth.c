/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 voices: sixteen voices playing fifteen engines (synth.h), each with two ADSRs, a filter (six
 * types), a character stage (five types: drive, fold, crush, ring, tilt), a steal fade and sends; per track an LFO, a mono stack, parameter locks and
 * performance offsets.
 *
 * Time runs in SY_CHUNK (64-sample) chunks: at a chunk boundary a voice reads its track's parameters
 * (the knob, or its lock, plus the LFO's offset on the destination) and turns them into the units the
 * sample loop wants (increments, envelope rates, gains); inside the chunk only the per-sample state
 * moves, and the filter's coefficients refresh every 16 samples. A render of any length splits itself
 * at those boundaries, and every voice carries its own position in the chunk, so a block rendered as
 * 100 + 156 frames equals one of 256, and voices 0..8 on one core and 8..16 on the other never share a
 * word that either writes: the track-level values they read (LFO, pump, wobble) are computed into
 * per-chunk slots by synth_prepare() before the block is split. The LFO's fade envelope is the
 * voice's own (it counts from its note), so it scales the track's slot values per voice.
 *
 * Levels: an engine's raw cycle peaks near 1; the amp envelope, velocity (0.25 + 0.75 vel^2), the
 * preset volume ((v/127)^2) and the mix level (v/127) bring a default note to about -9 dBFS, so a
 * chord of six leaves the master's limiter something to do but not much. Float, no libm (fastmath.h),
 * no malloc, no stack buffer over 128 bytes in the render path (the audio interrupt's stack).
 *
 * The engines this file keeps: the hybrid piano (dsp/hybrid.c) behind the voice, filter, envelope and character chain
 * that every track shares. The subtraction removed knit (NuSaw's unison), cane and voile (Mutable Instruments Braids'
 * models, MIT), rayon, jacquard, bellows, trio, slice (the loop cut into even slices) and then the sample engine, the
 * bank played by the note; their numbers remain as holes in synth.h, and dsp/sample.c keeps the ADPCM decoder the
 * hybrid's attack stream reads through. */
#define CHORDS_TABLES                     /* (chords.h: its tables defined here, once) */
#include "../seq/chords.h"
#include "synth.h"
#include "divs.h"
#include "hybrid.h"
#include "fastmath.h"
#include "qmath.h"                        /* the audio path's maths (fastmath.h's precise forms stay off it) */
#include "qsin.h"                         /* the quick sine (the fold) */
#include "drumline.h"
#include "sample.h"
#include "pm.h"                           /* the PM engine: round 1's pm/int (EG_PM) */
#include "pulse.h"                        /* the pulse: round 1's pulse/naive (EG_PULSE) */
#include "lofi.h"                         /* lofi: their chip's kernel and STEP's maths (EG_LOFI) */
#include "vox.h"                          /* vox: the source-filter voice (EG_VOX) and its block */
#include "h1/h1_eng.h"                   /* h1: the instruments' table (EG_H1's X1, X2 and names) and the adapter's
                                           * per-voice state (h1_sync / h1_run below) */
#include "frames.h"                       /* frames: the wavetable kernel, the fork's (EG_FRAMES). It brings the
                                           * tables' sizes (build/gen/wavetables.h); the bytes are the region's, read
                                           * in place through synth_wt below */
#include "fixq.h"                         /* the track bus's integer sink: fq_put, fq_settle (Q9.23, FQ_TRK) */
#include "audit.h"                        /* the host's audit: the brackets, own_ranges, HOST_INSTR */
#if XY_BENCH
#include "bench.h"                        /* BENCH_N: the hardware profiler's row for this engine's kernel (below) */
#endif
#ifdef PLAT_HOST
#include <string.h>                        /* (the host's engine spikes: spike_sync's memset) */
#endif
#include "instr_sets.h"                    /* build/gen: HYB_SETS, HYB_SET_N (tools/instruments.py) */
/* every region set has a slot (identities 2..HYB_SETS, one a slot: hybrid.c hyb_resolve); a set past them would parse
 * into the one shared expansion and two tracks on two such sets would overwrite each other's under a sounding voice.
 * Full since the cello (identity 10): one more set fails here until HYB_INSTR_MAX makes room for it */
_Static_assert(HYB_SETS - 1u <= HYB_INSTR_MAX, "a region set past the hybrid's instrument slots (HYB_INSTR_MAX)");
#ifdef SYNTH_QUICK_CHECK
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#endif
#ifdef SYNTH_COUNT
#include <stdio.h>                          /* (host: the shared voice path's counts, below synth_prepare) */
#endif
#ifdef PLAT_HOST
#include <stdio.h>                          /* (host: synth_render_on's check of a free voice) */
#include <stdlib.h>
#endif

#define SUB 16                                /* filter coefficient refresh, steal fade steps */
#define NCK 8                                 /* chunk slots a prepare may cover (n <= 512) */
#define STEAL_RATE (1.0f / (0.006f * SY_SR))  /* a stolen voice's fade, per sample: 6 ms from full level, less from
                                              * a quieter one (voice_subblock), at least STEAL_MIN (LOOM fdd5480) */
#define STEAL_MIN 0.25f                       /* (1.5 ms) */
#define INV_SR (1.0f / SY_SR)
#define LOWCUT_OCT 6.64f                /* the low cut's span in octaves, 20 Hz * 2^(v * LOWCUT_OCT / 127): upstream's; the filter and its text read it */
#define CHUNK_S ((float)SY_CHUNK / SY_SR)     /* a chunk in seconds */
#define BRIGHT_SLEW 0.13f                    /* a chunk's share of the way: about 10 ms to 1 / e */
#define SLEW_SNAP 0.002f                     /* nearer than this: there (the engine's prep stops being redone) */
/* the engine knobs that glide (~10 ms, BRIGHT_SLEW) rather than step a chunk at a time, bit i = TP_E1 + i: the
 * continuous ones; a choice (a model, a table, a ratio, the voices, the organ's switches) jumps */
static const uint8_t E_GLIDE[NENGINE] = {
    0x0, 0x0,                                             /* midi, the kit */
    0x0,                                                  /* felt: its knobs reach hy_run raw (voice_chunk) */
    0x0,                                                  /* pm: none (as the spike played it, unsmoothed) */
    0x0,                                                  /* pulse: none (pulse pad's PWM is an LFO on E1) */
    0x8,                                                  /* lofi: E4 alone (the tone's one-pole); its four
                                                          * positions and three choices jump */
    0x0,                                                  /* vox: none (vox.c glides VOWEL, BODY, EFFORT, SOFT and
                                                          * CLOSE itself, as its twin does; VIBRATO, AIR and HUMAN step) */
    0xE,                                                  /* frames: scan, bend and ripple glide (the fork's
                                                          * jacquard, E_GLIDE_JACQUARD); the table jumps */
    0xF};                                                 /* h1: all four (every TIDE and KNOT knob is continuous) */
static inline float glide_to(float from, float to)
{
    float d = to - from;
    return d < SLEW_SNAP && d > -SLEW_SNAP ? to : from + d * BRIGHT_SLEW;
}
/* the sample loops must be inlined into their callers (the compiler folds their constant arguments
 * away); left to itself it outlines the bigger ones, at a call with thirty spills a sub-block */
#if defined(__GNUC__) || defined(__clang__)
#define SY_INLINE static inline __attribute__((always_inline))
#else
#define SY_INLINE static inline
#endif

/* ------------------------------------------------------------------ names --- */
const char *const RL_NAME[NRL] = {"bass", "lead", "pad", "keys", "pluck", "bell", "stab", "strings", "brass", "voice",
                                  "chord", "fx", "drum", "loop"};
/* the engine tables keep a row per number, NENGINE of them (synth.h EG_OFFERED); a number removed later stays a
 * row, named "-" and never offered */
const char *const EG_NAME[NENGINE] = {"midi", "kit", "hybrid", "pm", "pulse", "lofi", "vox", "frames", "h1"};
const char *const EG_KNOB[NENGINE][4] = {
    {"cc", "cc", "cc", "cc"},                    /* (midi: each knob named by its CC, tp_info_par) */
    {"-", "-", "-", "-"},                        /* (the kit: its keys' knobs, by model) */
    {"set", "tone", "decay", "damper"},    /* (felt: E1 the set, E4 the damper, the pedal) */
    {"bright", "ratio", "edge", "fm decay"},   /* (pm: E2 a list of eight ratios) */
    {"width", "detune", "voices", "spread"},   /* (pulse: E3 a list, 1..7 voices) */
    {"chip", "wave", "duty", "tone"},   /* (lofi: E1 and E2 lists, E3's four duties named by E1, E4 the one
                                           * continuous knob) */
    {"vowel", "body", "effort", "vibrato"},    /* (vox: E1..E3 glided, E4 the vibrato's depth) */
    {"table", "scan", "bend", "ripple"},    /* (frames: E2 the frame crossfade, E3 the phase's warp, E4 the
                                                * ripple's rate) */
    {"glow", "halo", "drift", "surge"}};    /* (h1: the instrument's own, by X1 (tp_info_par); TIDE's here) */
/* each engine's plain sound (INIT), 0..127 */
static const uint8_t EG_DEF[NENGINE][4] = {{64, 64, 64, 64},
                                           {0, 0, 0, 0},
                                           {0, 64, 64, 64},                    /* (felt: piano, as measured) */
                                           {48, 1, 0, 0},                      /* (pm: a gentle ratio-1 tone, no fall) */
                                           {0, 0, 0, 0},                       /* (pulse: a square) */
                                           {0, 0, 1, 127},                     /* (lofi: 4 bits, a pulse, 25 %, tone
                                                                                * open) */
                                           {64, 64, 64, 64},                   /* (vox: VOWEL "a", BODY and EFFORT middle,
                                                                                * VIBRATO 32 cents) */
                                           {0, 40, 0, 0},                      /* (frames: the shapes table, the scan
                                                                                * mid-table, straight, no ripple) */
                                           {70, 32, 44, 38}};                  /* (h1: TIDE's knob0 55 25 35 30,
                                                                                * round(x 127 / 100); h1_roster_tests) */
static const char *const VMODE_N[NVM] = {"poly", "mono", "legato", "retrig", "carry"};
static const char *const FTYPE_N[NFT] = {"lp24", "ladder", "lp12", "hp12", "bp12", "off", "lp+bp"};
                                                 /* FT_DYNAMIC "off": no filter on a synth track; the kit's bus
                                                  * filter (on/off of its own) on a drum track, never shown by this
                                                  * name */
static const char *const LTYPE_N[NLT] = {"off", "wave", "wobble", "drift", "pump"};
static const char *const VSHAPE_N[5] = {"square", "sine", "ramp", "saw", "random"};   /* (random: a fresh
                                                                                       * value each cycle, held) */
static const char *const TSHAPE_N[5] = {"sine", "saw", "expo", "square", "blip"};
static const char *const LDEST_N[NLD] = {"synth", "envelope", "filter", "voice", "synth free", "env free", "filter free",
                                         "voice free"};
static const char *const MRUN_N[NLD] = {"per note", "free", "free", "free", "free", "free", "free", "free"};   /* a MIDI
                                                  * track's LFO: TP_LDEST 0 restarts on its notes, any other runs free */
static const char *const DUCK_N[DUCK_KICK + 1] = {"track 1", "track 2", "track 3", "track 4", "track 5", "track 6", "track 7",
                                       "track 8", "cond", "throws", "metro", "kicks"};   /* ("cond": as ALGORITHM's COND;
                                       * "conductor" did not fit the knob; LOOM f0d4e8d) */
static const char *const PLAYER_N[NPL] = {"off", "arp", "strum", "hold", "random"};
static const char *const ARPSPD_N[NARPSPD] = ARPSPD_NAMES;   /* (divs.h: in flash, the names in the arp's order) */
_Static_assert(DIV_NARP == NARPSPD, "the arp's rate has one name for each position in ARP_ORDER");
static const char *const ARPPAT_N[8] = {"up", "down", "bounce", "bounce+", "played", "random", "converge", "diverge"};
static const char *const ARPSTY_N[7] = {"off", "pedal", "thirds", "double", "skip", "swap", "hi pedal"};
static const char *const ARPGLD_N[3] = {"off", "low", "high"};
static const char *const ARPSTE_N[3] = {"mono", "narrow", "wide"};
static const char *const PULSE_VOICES_N[PULSE_NSTACK] = {"1", "2", "3", "4", "5", "6", "7"};   /* the pulse's E3 */
/* lofi's panel (spec §5): E1 the chip, E2 the wave, E3 the duty — whose four names depend on E1 (tp_info_par: their
 * STEP's duties are 12.5 25 50 75 %, not the depths' 12.5 25 37.5 50 %) — and its second page's tables. E1's four are
 * the reference's three depths and their STEP; one more, their CHIP 3 (1 bit), is deliberately not offered here (the
 * ear kept nothing from it; the chip-section spike's design §3 for its behaviour) */
static const char *const LOFI_CHIP_N[CF_STEP + 1] = {"4bit", "4b/2", "8bit", "step"};
static const char *const LOFI_WAVE_N[CW_WRAM + 1] = {"pulse", "tri", "saw", "noise", "wram"};
static const char *const LOFI_DUTY_N[4] = {"12.5%", "25%", "37.5%", "50%"};
static const char *const LOFI_DUTY_STEP_N[4] = {"12.5%", "25%", "50%", "75%"};   /* (their STEP_DUTY) */
static const char *const LOFI_TABLE_N[16] = {"sq50", "sq25", "sq12", "sine", "tri", "saw", "saw2", "bas1", "bas2",
                                             "orgn", "holw", "voxa", "voxo", "voxe", "buzz", "stair"};   /* CHIP_WRAM */
static const char *const LOFI_STEP_N[32] = {
    "const", "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "d8", "d9", "d10", "d11", "d12", "d13", "d14",
    "d15", "l1", "l2", "l3", "l4", "l5", "l6", "l7", "l8", "l9", "l10", "l11", "l12", "l13", "l14", "l15"};
/* frames' E1: the wavetables by name, the table wt_prep picks with (it clamps a stored byte to 0..WT_NTABLE-1, so the
 * list is the knob's whole travel); the names are the fork's WTNAME_N and the files tools/gen_wavetables.py writes */
static const char *const WTNAME_N[WT_NTABLE] = {"shapes", "nasal", "grit", "vocal", "spiral", "fold", "octaves",
                                                "glass", "chirp"};
static const char *const MPAT_N[4] = {"up", "down", "updown", "random"};
static const char *const BRAIN_N[NBM] = {"no", "diatonic", "transp", "harmony", "degree"};
static const char *const BEND_N[9] = {"off", "1", "2", "3", "4", "5", "6", "7", "octave"};
static const char *const SYNC_N[LS_SYNC_N] = {"2/1", "1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64"};
static const float SYNC_BEATS[LS_SYNC_N] = {8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 0.125f, 0.0625f};
static const char *const ENVP_N[4] = {"attack", "decay", "sustain", "release"};
static const char *const FLTP_N[5] = {"cutoff", "reso", "env", "keytrack", "low cut"};
static const char *const AMPP_N[4] = {"volume", "pitch", "pan", "insert 1"};
static const char *const OCT_N[5] = {"-2", "-1", "0", "+1", "+2"};
static const char *const DFTYPE_N[NDF] = {"off", "lp", "hp", "bp"};
/* ring: the modulator's ratios to the note, tone / 8 */
static const float RING_R[16] = {0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.414f, 1.5f, 1.75f, 2.0f, 2.5f, 2.76f, 3.0f, 3.5f,
                                 4.0f, 5.0f, 7.0f};
static const char *const RING_N[16] = {"0.25:1", "0.5:1", "0.75:1", "1:1", "1.25:1", "1.41:1", "1.5:1", "1.75:1", "2:1",
                                       "2.5:1", "2.76:1", "3:1", "3.5:1", "4:1", "5:1", "7:1"};   /* (as stack's ratio) */
/* the LFO's module / knob to a parameter index (past a module's four: lfo_ext) */
#define LX_EXT 4                      /* the most controls lfo_ext gives a module (an engine's X1..X4) */
static int lfo_ext(const uint8_t *par, int mod, int n);
/* the track LFO's destinations that are an insert's knob (Insert 1's three, Insert 2's three: LD_AMP's control 3 and
 * lfo_ext's past it): read on the bus by synth_prepare, never through a voice's overlay */
static inline int lfo_ins_knob(int d)
{
    return d == TP_CAMT || d == TP_CTONE || d == TP_S1K3 || (d >= TP_I2K1 && d <= TP_I2K3);
}
static const int16_t LD_TP[4][4] = {{TP_E1, TP_E2, TP_E3, TP_E4},
                                    {TP_A, TP_D, TP_S, TP_R},
                                    {TP_CUT, TP_RES, TP_FENV, TP_KTRK},
                                    {TP_VOLUME, LD_PITCH, TP_PAN, TP_CAMT}};

/* --------------------------------------------------------------- structs --- */
typedef struct { uint8_t stage; float level; } env_t;

/* a voice's chunk configuration: the parameters in sample-loop units */
typedef struct {
    float freq;                       /* Hz, after glide, bend, vibrato */
    float env[8];                     /* the amp envelope's attack step, decay multiplier, sustain and release multiplier,
                                       * then the filter envelope's */
    float cut_oct;                    /* log2(cutoff / 50 Hz) without the envelope */
    float fenv_oct;                   /* the filter envelope's reach, octaves */
    float kq;                         /* 1 / Q */
    float kres;                       /* the ladder's feedback 0..4 */
    float gl, gr;                     /* dry gains (pan, level, volume, velocity, wobble, pump) */
    float pitch_off;                  /* cents added to the note (bend, perf, vibrato, an LFO on pitch) */
    float e[4];                       /* the engine knobs 0..1 */
    float ek[4];                      /* the same, raw (the discrete knobs: 1..8, a table index) */
    float ex[23];                     /* the engine's derived values (eng_prep) */
    float cx[8];                      /* the character stage's values for the chunk (char_prep) */
    float cin[3];                     /* what cx[0..5] were made from (amount, tone, the ring's frequency) */
    uint8_t cin_type;                 /* and the type (0xFF: none yet) */
    uint8_t ftype, mute, eng;
    uint8_t ctype;                    /* the character stage running (CT_OFF: skipped, also at mix 0) */
    uint8_t amp_gate;                 /* 1: the engine owns the amplitude (lofi's STEP, lofi.h); voice_chunk clears it */
    float hpk;                        /* the low cut's one-pole coefficient (TP_HPF; 0 off) */
} cfg_t;

/* the voice's own state outside voice_t (voice-path ownership spec 4): one a voice, synth_vown[vi], reached only
 * through v->own, so the voice path names no global for it. In .bss, private to this file: synth_t has 96 B to spare,
 * and bus_test's restores of synth_t must not roll engine state back. synth_init sets own, x and meng_was alone (no
 * memset): the rest carries over a second synth_init, as the per-voice arrays it replaced did. Ordered by size and
 * alignment: 92 B on the device (smp_cache_t 80 B), 104 B on the host (smp_cache_t 88 B, 8-byte pointers) */
typedef struct {
    smp_cache_t sc;                   /* the hybrid's decoded attack window (dsp/sample.h): in RAM, beside the struct */
    volatile uint32_t blk;            /* the voice's time this block (the profiler; engine.c clears it: synth_vstat_clear) */
    volatile uint8_t info;            /* and what it was: engine | 32 started this block | 64 core 1 | 128 sounded */
    uint8_t meng_was;                 /* the engine that last wrote the row x (0xFF: none yet) */
    uint8_t wt_note_case;             /* frames' note case (WT_NOTE_*: wt_sync) */
    int8_t hy_end;                    /* (hy_run) the sample of its run a felt voice ended on, -1 none */
    uint8_t *x;                       /* the voice's row of the extras arena, vx[vi] (in .pool on the device) */
} voice_own_t;

typedef struct {
    uint8_t trk, held, engine, steal_phase;   /* held: the key is down; steal: 1 fading out, 3 out to silence
                                               * (retrig, the guard's trim, the panic) */
    uint8_t note, pend_note, pend_vel, pend_held;
    uint32_t tag, pend_tag, age;
    float vel, pitch, pitch_cur, glide_k;     /* semitones; glide_k: the chunk's approach fraction */
    float pend_from;                  /* the pending note's glide start: the track's last_pitch at its request */
    int16_t pend_glide;
    uint16_t pos;                     /* sample in the chunk */
    uint8_t ck;                       /* chunk slot since prepare */
    uint8_t nchunk;                   /* chunks so far (the slow refreshes count on it, not on the block size) */
    uint16_t pcost;                   /* a pulse voice's estimated cost (pulse.h pulse_voice_cost), 0 for the others */
    env_t amp, flt;                   /* stepped once a sub-block (SUB samples) */
    env_t me[2];                      /* the mod envelopes: stepped once a chunk (voice_chunk, me_chunk) */
    uint8_t me_mv;                    /* bit k: envelope k's level moved this chunk (me_part reads it: the quick path's key) */
    uint8_t me_was[2];                /* the byte each envelope wrote last chunk (0xFF: none): the quick path's key, in place of
                                       * the level's move */
    uint8_t fresh;                    /* configured mid-block: refresh the coefficients before the next sample;
                                       * bit 1: started since the last render, its first configuration due there */
    uint8_t vi;                       /* the voice's index (synth_vown[vi]: own) */
    uint8_t rt;                       /* restarted while sounding (a mono retrigger): its two attacks no faster than
                                       * the floor (RT_FLOOR_S) until both have ended */
    uint8_t fast;                     /* retrig: its fade (phase 3, or phase 1 with the new note pending) runs at the
                                       * floor's rate (RT_RATE), not the steal's; 2: the key was a tie, the pending
                                       * note keeps the filter envelope; STEAL_HEARD: a steal, the level heard */
    uint8_t taken;                    /* carry: a note of the track's chord id (trk_ctl_t cid) took it (in the padding) */
    float cost_m;                     /* its render's measured time, clock ticks a frame (a running mean; 0 none yet) */
    float amp_cur, amp_step;          /* the amp level, ramped inside the sub-block */
    float steal_gain, sg_step;
    float glc, grc, gl_step, gr_step; /* the dry gains, ramped */
    union {                           /* the filter's coefficients (TPT SVF, lp24's second stage; the ladder's g and k) */
        struct { float a1, a2, a3, b1, b2, b3; };
        float fa[6];
    };
    float fhz, fkq, fkres;            /* what they were made from (a held note's are its last sub-block's: kept) */
    float fco, flv, ffe;              /* and what fhz was (the cutoff, the filter envelope's level and reach) */
    uint8_t fty;
    uint8_t hp_in;                    /* the low cut's value hpk was made from (beside fty and pend_pcost: one word) */
    uint16_t pend_pcost;              /* the pending note's pcost (a steal, steal_phase 1): priced by synth_prepare each
                                       * stretch from the plan the render reads, and at the request; voice_steal's start
                                       * takes it (the render prices nothing: pulse_cost_of reads the UI's knob cache) */
    float h1_last;                    /* (h1) the track's stroke at this note's request: INK's ink_last, captured by
                                       * h1_stroke and handed to the kernel's seed (h1_sync) */
    float f[4];                       /* filter: ic1 ic2 jc1 jc2 (the ladder: its four poles); a voice is mono */
    float hp[2];                      /* the low cut's two lows */
    float tsec;                       /* seconds since the note (the LFO's fade envelope counts on it) */
    uint32_t rng;
    cfg_t c;
    float pan_in, pan_l, pan_r;       /* the pan the gains were made from, and those gains */
    float pitch_in, e_in[4];          /* the pitch and the knobs the frequency and increments were made from */
    float pc_in, po_in;               /* (and its two terms: voice_pitch adds them apart, a glide's last bits count) */
    uint16_t cq_gen;                  /* (voice_chunk's quick path) the track's cq_gen its knobs, filter and gains were
                                       * made at; cq_ok: their glides had arrived then; the note it made them for */
    uint8_t cq_ok, cq_trk;            /* cq_ok: 1 the knobs' glides arrived, 2 the cutoff's and the resonance's, 4 all made
                                       * since the note began, 8 c.ex holds its own engine's knobs, CQ_KNOB (below); cq_trk: the track (a steal moves trk
                                       * before the new note) */
    float cq_pitch, cq_vel;
    uint8_t kb_at;                    /* the track's kb_gen its engine's knobs (c.ex) were taken at */
    uint8_t chr_at;                   /* the track's chr_gen its character's coefficients (c.cx) were taken at */
    uint8_t gl_part;                  /* what holds the shared LFO's offset (CP_*): made once more after it leaves */
    float o[9];                       /* engine state, including meng_note's pending note */
    hyb_pick_t pick;                  /* the former o[9..15], unused since the oscillator engines left */
    float cz[8];                      /* the character stage's: low-pass / hold L R, DC L R, phase, -, the
                                       * sampler's output filter L R (tape: cz[4..5] its wow's phases; ring:
                                       * cz[6] 1 once its amount glides, 0 a new note or type) */
    float fresh_m;                    /* its note's first block, clock ticks a frame (voice_render): -1 owed (a note
                                       * begun; a direct start's first render of 32 frames or more in its first block
                                       * measures it, else it stays unpriced), > 0 measured, 0 folded or none */
    voice_own_t *own;                 /* &synth_vown[vi] (synth_init): the voice's own state (last: pend_pcost stays) */
} voice_t;
/* cq_ok's bits 16 << i: c.e[i] moved since the voice's last h1 block (voice_chunk sets it where it writes c.e, the one
 * place; h1's next block takes the four, h1_blk_t.moved: cq_knobs) */
#define CQ_KNOB 16
static inline int cq_knobs(voice_t *v)
{
    int m = v->cq_ok / CQ_KNOB;
    v->cq_ok &= CQ_KNOB - 1;
    return m;
}
/* The native host has an 8-byte pointer, WebAssembly and the device have 4.
 * The pick contacts share the old engine allocation on all three. */
_Static_assert(sizeof(voice_t) == 612 + sizeof(voice_own_t *) + (sizeof(voice_own_t *) - 4) && __builtin_offsetof(voice_t, pend_pcost) == 174,
               "voice state must fit 612 bytes plus own (and the host's 4 of padding), with pend_pcost in the padding after fty / hp_in");
/* each voice's own state, touched only by its own voice's render (on whichever core renders it) and the set-up */
static voice_own_t synth_vown[NVOICE];
static volatile uint32_t tail_blk[2];            /* the slots' time this block on each core (a voice's: voice_own_t blk) */

/* the voice's low-pass in a slot, at 22,050 Hz (tail.h tail_flt_*): for an engine whose tail needs one */
typedef struct {
    float f[4];                       /* the two stages' states */
    float a1, a2, b1, b2, kq;         /* their coefficients (their third is a2 a2 / a1), 1 / Q */
    float cut, env, oct;              /* the cutoff in octaves, the filter envelope's level, the octaves it adds at 1 */
    uint8_t type, on;                 /* FT_LP12, FT_LP24 or FT_DYNAMIC (none); 0 open: nothing it would take away */
} tail_flt_t;
/* a slot of the tail pool (tail.h): a released note ringing on past its voice. What every engine's tail has, and the part
 * of the engine it came from; no voice_t, no row of the extras arena. 492 B, 408 of them the engine's (the hybrid's, and
 * VOX's with its filter; the pulse's takes 324); a slot more is that and 14 B in the cores' queue (engine.c ws_ord and its
 * fellows, grp), 528 B of RAM as laid out */
typedef struct {
    float gl, gr;                     /* the dry gains this chunk ends at, */
    float glc, grc, gls, grs;         /* where they are, and their steps a sample */
    float hpk, hp[2], hx[2];          /* the low cut: its coefficient, its two lows, the last input of each */
    float cur, nxt;                   /* the engine's two samples the read stands between */
    float vg, res, tsec;              /* the velocity's gain, the resonance (it lowers the gains), seconds since the note */
    float pit;                        /* the pitch the engine's part is at, semitones */
    float shown;                      /* the voice's envelope over the engine's level at the hand-over: a slot's level is
                                       * measured as the voices' are (tail_level) */
    float cost_m;                     /* its measured time, as a voice's */
    uint8_t engine;                   /* EG_*; 0 a free slot */
    uint8_t trk, note;                /* the track, the key */
    uint8_t gen;                      /* the track's cq_gen the gains and the low cut were made at, one less while they do not
                                       * stand: an LFO in them, the resonance on its way */
    uint8_t pos, ck;                  /* the sample in the chunk, the chunk slot since prepare: a voice's */
    uint8_t half;                     /* the read stands half a sample past cur */
    uint8_t fade;                     /* being ended: the chunks left and one (TAIL_FADE), 0 not */
    union {
        hyb_slot_t hyb;               /* EG_HYBRID */
        pulse_slot_t pul;             /* EG_PULSE */
        struct {                      /* EG_VOX */
            vox_slot_t vox;
            tail_flt_t vflt;
        };
    };
} tail_t;
_Static_assert(__builtin_offsetof(hyb_slot_t, width) == __builtin_offsetof(pulse_slot_t, width), "tail_t: hyb.width is either's");

#define NTP_LOCK TP_DRUM0             /* the synth's locks: the kit's own parameters never reach a voice, nor do the
                                       * drums' filter envelopes past the mod envelopes (TP_DFE0 .. NTP): neither is locked here */
/* The per-stretch set-up's key (synth_prepare, trk_key): the bytes a track's set-up reads -- its knobs, whatever lock
 * overlays them, and the performance's offsets -- kept beside what they made. A stretch where none of them moved does
 * the compare and the parts that must run, and nothing else; a cached value is the same function of the same inputs,
 * so no sample moves (dsp_hash). The ranges, not a list of the ids the derive reads: 51 contiguous bytes cost less
 * than 30 scattered ones, and every byte the derive reads is in them. The locks are not compared: the synth is the
 * only writer of both lock tables (synth_lock), so it says there which parts of the set-up a lock moved (DV_*).
 * Voice_chunk's quick path reads the same key's cq_gen: a held voice whose track's key moved makes its knobs, envelopes'
 * coefficients, filter and gains again, and keeps them otherwise (SYNTH_QUICK_CHECK: the host compares them; about two
 * thirds of a chunk's time, a big part of it the flash's fetches, measured: ~2,700 of ~4,100 cycles) */
#define DK_A0 TP_ENGINE               /* the Engine, Play, Env, Filter, sends, LFO, Character and Sub pages' bytes */
#define DK_A1 TP_X4
#define DK_B0 TP_LEVEL                /* Mix: the level and the pan */
#define DK_B1 TP_PAN
#define DK_C0 TP_I2EF                 /* Insert 2 and the low cut (a held voice's coefficient follows it) */
#define DK_C1 TP_HPF
#define DK_D0 TP_ME0                  /* the two mod envelopes: me_prepare's targets, ranges and times */
#define DK_D1 (TP_DFE0 - 1)
#define DK_E0 TP_S1MODE               /* Insert 1's six past its first four (its first four are in A) */
#define DK_E1 (TP_S1MODE + NTP_S1 - 1)
/* the key is kept and compared by the word (dk_run): a range takes the row's words it touches, and the bytes of its
 * first and last word outside it are masked out of the compare. Two words more: the level and the pan (B, the low half of
 * their word) with the performance's send 2 and mute's dry bit, and the performance's low cut, pan and send 1 */
#define DK_W(a, b) (((b) >> 2) - ((a) >> 2) + 1)
#define DK_N (DK_W(DK_A0, DK_A1) + DK_W(DK_C0, DK_D1) + DK_W(DK_E0, DK_E1) + 2)
_Static_assert(DK_B0 % 4 == 0 && DK_B1 == DK_B0 + 1, "the level and the pan are a word's low half (trk_key)");
_Static_assert(DK_D0 == DK_C1 + 1, "the key's ranges C and D are one run");
_Static_assert(NTP % 4 == 0, "every track's row starts on a word (dk_word)");
/* The set-up's parts, as a moved lock names them (lock_part): what a held voice reads (track_voice), the LFO's and the
 * mod envelopes' numbers (track_mod), the bus's gains (prepare_bus_gains), the two inserts (track_ins). A MOD lane moves
 * one knob of a track and a step's locks a few, so the parts that never read it stand; the tempo, the performance's
 * offsets, the level and the pan name theirs too (trk_key). Any other
 * knob of the project's moved: all of them. DV_KNOB: an engine's knob, which Insert 1 reads on h1 alone (h1_char_amt) */
enum { DV_VOICE = 1, DV_MOD = 2, DV_BUS = 4, DV_KNOB = 8, DV_INS = 16,
       DV_ALL = DV_VOICE | DV_MOD | DV_BUS | DV_INS };
#define KK_A (TP_CMIX - TP_CTYPE + 1) /* a kit's key (synth_kit_set): Insert 1's first four, its six, Insert 2's ten, and the */
#define KK_N (KK_A + NTP_S1 + NTP_INS2 + 4)   /* two extras of each as the track's own bytes */
/* The voice key: the smaller set a *held voice* reads (voice_chunk's quick path, cq_gen) -- the knobs, filter and gains
 * of the CQ_P list, the performance's cut and pan and the low cut. It is compared only in a stretch whose wider key above
 * moved, so a still stretch pays nothing for it; a moved one bumps cq_gen only when a byte a voice reads is in the move
 * (a player's knob or a mod envelope's time is not, and must not cost the quick path its most common fast path; nor are
 * the level and the two sends, which are the bus's alone). VK_*: the places voice_plan asks for (what moved, a bit a
 * place) */
enum { VK_ENV = 4, VK_RES = VK_ENV + 8, VK_PAN };
static const uint8_t CQ_P[] = {TP_E1, TP_E2, TP_E3, TP_E4,
                               [VK_ENV] = TP_A, TP_D, TP_S, TP_R, TP_FA, TP_FD, TP_FS, TP_FR,   /* (ENV_P's order) */
                               [VK_RES] = TP_RES, [VK_PAN] = TP_PAN,
                               TP_CUT, TP_KTRK, TP_FENV, TP_FTYPE, TP_VOLUME,
                               TP_X3,    /* (X3: felt's width, which only its pan reads: live on a held note) */
                               TP_X1,    /* (h1's instrument, which says what its knobs do to the filter) */
                               TP_ENGINE};   /* (a voice of another engine than its track's makes no knobs and takes no
                                          * envelope's overlay: all is made again when its track leaves it or comes back) */
#define CQ_N ((int)sizeof CQ_P)
/* the eight engine knobs a new engine's kernel takes whole (trk_plan_t kb, cfg_t ex[0..7]): all of them are in the
 * set-up's key (range A), so a move of any derives again */
static const uint8_t KB_P[8] = {TP_E1, TP_E2, TP_E3, TP_E4, TP_X1, TP_X2, TP_X3, TP_X4};
_Static_assert(TP_E1 >= DK_A0 && TP_E4 == TP_E1 + 3 && TP_X4 <= DK_A1 && TP_X4 == TP_X1 + 3, "KB_P is in the key's range A");
/* the LFO's own knobs that say where its offset goes: a move changes the slots a held voice adds to its destination (the
 * type most of all: one route's offset leaves and another's arrives, which cq_gen's LFO-route line alone does not see at a
 * route below the fifth). Not its speed and amount: they move the offset, and a part it moves never stands */
static const uint8_t LK_P[] = {TP_LTYPE, TP_LDEST, TP_LX, TP_LX2};
#define LK_N ((int)sizeof LK_P)
enum { VK_PCUT = CQ_N + LK_N, VK_PPAN = VK_PCUT + 2, VK_MUTE, VK_HPF, VK_N };   /* and the performance's cut (two bytes) and
                                       * pan, mute's dry bit, TP_HPF */
_Static_assert(VK_N <= 32, "a bit a place (track_voice)");
/* A track's state in three parts, by who writes each field and when (data-centric render spec 4.6). The voice path
 * (voice_render's closure) sees the plan alone, through a const synth_plan_t: a write to it from there does not
 * compile. The project's trk_t (app.h) is another type; these names are synth.c's own.
 * - trk_plan_t: written before the cores start (the stretch's set-up, the events between stretches), read-only
 *   through a stretch: the voices' and the sink stage's inputs.
 * - trk_sink_t: written only by the stage posting the track (synth_bus_out, bus_out_any, a kit's synth_kit_ring),
 *   reset by the set-up. A kit's bus_tail is handed over: written by synth_kit_ring on the first core, read by
 *   synth_kit_slots on the second (kit_post2), ordered by ws_d0done.
 * - trk_ctl_t: the events' and the set-up's own, never seen by a render. */
/* what a voice's chunk makes of its track's knobs alone, the same for every voice of the track: made once, when a byte of the
 * voice key moves (voice_plan). A voice starts, glides and follows a moved knob from these (chunk_plan), with what an LFO moves
 * put in its place (plan_put) */
typedef struct {                      /* (a struct a part, as CP_* below: chunk_lfo copies the ones it moves) */
    struct { float ek[4]; } knob;     /* the engine's knobs, 0..127 (cfg_t ek) */
    struct {
        float cut;                    /* the cutoff's octaves without the keytrack */
        float res, kq;                /* the resonance (not clamped: an h1 knob may add to it), and 1 / Q at it */
        float hpk;                    /* the low cut's coefficient */
        float ktrk, fenv;             /* the keytrack 0..1 and the filter envelope's octaves: the note, its velocity scale them */
        uint8_t ftype, mute, hpf;
    } flt;
    struct {
        float vol;                    /* 0..1 */
        float pan, l, r;              /* the pan before the key's own place (not clamped), and its gains without one */
    } gain;
    struct { float c[8]; } env;       /* the envelopes' (cfg_t env) */
} voice_plan_t;
/* the parts of a voice's set-up, by what moves them: the engine's knobs, the filter, the gains, the envelopes' coefficients (a
 * chunk makes these four from the plan, chunk_plan), the pitch and the character. dest_parts and glfo_part name a
 * destination's; cq_ok's first two bits are the first two's */
enum { CP_KNOB = 1, CP_FLT = 2, CP_GAIN = 4, CP_ENV = 8, CP_PITCH = 16, CP_CHAR = 32, CP_RUN = 64,
       CP_LONE = 128,     /* (trk_plan_t mv) what its LFO moves is a thing chunk_lone makes */
       CP_PLAN = CP_KNOB | CP_FLT | CP_GAIN | CP_ENV };
enum { STILL_EXT = 128 };                /* (trk_plan_t still) the LFO's control past its module's four beside the engine */
typedef struct {
    uint8_t lock[NTP_LOCK];
    uint8_t lock2[NTP_LOCK2];         /* a track's Insert 2, the low cut and the mod envelopes (synth.h TP_I2EF .. TP_DFE0),
                                       * then Insert 1's six (TP_S1MODE ..; synth.h tp_lock2_at): the ids past the lock table
                                       * whose lock the synth itself applies (P) -- the project's par is the knob's,
                                       * so a lock is an overlay here and never a write into it */
    perf_t perf;
    int16_t bend_c;
    float pb_base, pb_step;           /* the performance pitch (cents), glided across a stretch's chunks from the
                                       * last stretch's value (trk_ctl_t pb_last): bends and the warble smooth in long
                                       * stretches */
    float cost_m;                     /* its voices' measured time (voice_t cost_m): a new note's first guess */
    float fresh_m;                    /* a starting voice's measured first render (voice_t fresh_m), 1/4-weighted: its
                                       * price in load_add (max(cost_m, fresh_m)); 0 none yet */
    float post_m;                     /* the post's measured time (trk_sink_t post_m): the whole bus_post, a running mean
                                       * in clock ticks a frame, 0 none yet; copied each stretch when measured */
    float lf_in, lf_out;              /* the fade envelope: seconds to fade in (or out), 0 = none */
    int16_t ldest;                    /* the resolved destination: a TP_* index, LD_PITCH or LD_NONE */
    int16_t me_p[2];                  /* the mod envelopes' targets (me_prepare): a TP_* index, LD_PITCH or LD_NONE */
    uint8_t me_loop[2], me_lo[2], me_hi[2];   /* each loops; its target's range */
    uint8_t kb_gen;                   /* counts the changes of kb: a voice that holds it as it is has them (voice_t kb_at) */
    uint8_t lx_on, lx_lo, lx_hi;      /* the LFO on a control past its module's four (lfo_ext): it is, the knob's range
                                       * (capped at 127, as lscale). Each voice's own value moves, as a mod envelope's
                                       * (lfo_lock). Upstream's lfo_x is beside the tables */
    float me_c[2][4];                 /* its attack's step, decay's and release's multipliers a chunk, sustain */
    float me_amt[2];                  /* its offset at level 1 (the target's units; cents for pitch) */
    float loff[NCK], lpitch[NCK], lgain[NCK];   /* the chunk slots: offset (param units), cents, gain */
    uint16_t cq_gen;                  /* (voice_chunk's quick path) counts the changes of the set-up's key (d_in) */
    uint8_t kb[8];                    /* the eight engine knobs as every voice of the track reads them (KB_P), a lock's
                                       * byte or the project's: written by track_voice, so the voices read no lock */
    uint8_t still;                    /* its engine where no value of its own overlays a voice's knobs (a mod envelope's), else 0:
                                       * a voice of that engine makes its chunk from the plan (voice_chunk), with STILL_EXT
                                       * all but the one byte its LFO moves (chunk_moving) */
    uint8_t chr_gen;                  /* counts the stretches whose key moved a part the inserts read, the character's bytes
                                       * among them: a tape whose voice has them holds its coefficients (voice_t chr_at) */
    uint8_t mv;                       /* the parts its LFO moves (CP_*), and CP_RUN while a character a voice runs is on. 0, and
                                       * no shared LFO on the track (synth_plan_t gmask): only a voice's glides move it.
                                       * CP_LONE beside them */
    voice_plan_t set;
    float h1clk[H1_NCLK];             /* (h1) the track's instrument clocks: h1's phases its voices share (PIP's PWM
                                       * sweep), moved on by synth_prepare, copied into a voice at its note */
    float bus_lev;                    /* the bus's level (TP_LEVEL) this block (trk_sink_t bus_lev_cur glides to it) */
    float bus_s1, bus_s2;             /* its two sends (TP_SEND1 / 2 and the performance's), tapped after the level */
    float bus_pan;                    /* the track's two pan gains, summed (the USB tap's pre-pan normalisation) */
} trk_plan_t;
typedef struct {
    float bus_lev_cur;                /* the value the bus's level glides from (synth_bus_out) */
    float bus_pk;                     /* the meter: the loudest sample the bus gave its pair since the last prepare
                                       * (synth_bus_out, after the inserts and the level; synth_prepare publishes it) */
    float post_m;                     /* the post's measured time, clock ticks a frame (synth_bus_out: the whole bus_post,
                                       * voice-style 1/4-weighted; 0 none yet): the sink stage's own state, copied each
                                       * stretch */
    uint8_t wetq;                     /* wet only's fade (the Mix page's, perf.mute bit 1): the dry's cut, 0 none .. 255 all
                                       * (bus_out_any moves it a call at a time, ~5 ms across) */
    uint8_t bus_tail;                 /* the first insert a block runs (the slot loops start here): 1 in a block the
                                       * track renders only for its slots' tail -- a synth track's borrowed lead
                                       * (synth_prepare), a kit not sounding (synth_kit_ring) -- so Insert 1 is skipped
                                       * (spec §2: its states stay as the sound left them, and a character stage on the
                                       * zeros -- a fold's bias -- would keep a delay or a reverb from ever reading its
                                       * input quiet); 0 there too while Insert 1 holds an effect that rings out
                                       * (ins1_tails, landing 3 of 90) */
    uint16_t kit_hold;                /* the slots' hold: frames left of the 0.1 s a track keeps rendering after its
                                       * last sound -- a kit's (synth_kit_ring), a synth track's while Insert 2 is set
                                       * (synth_prepare); a track is one or the other, so one field */
} trk_sink_t;
typedef struct {
    uint8_t pb_snap;                  /* a note started: the performance pitch jumps to its value, no glide */
    uint8_t cid;                      /* carry: the last chord id a note-on brought (0 none) */
    float pb_last;                    /* the performance pitch's last stretch's value (cents; trk_plan_t pb_base) */
    uint8_t mono_n, mono_note[8], mono_vel[8];
    uint32_t mono_tag[8];
    int8_t mono_voice;
    float last_pitch;                 /* the previous note: poly glide starts here */
    float h1_last;                    /* (h1) the track's stroke: where INK's next cold note slides from (h1's
                                       * ink_last, written at each note's request: h1_stroke) */
    float lfo_ph, lfo_sh, lfo_sm;     /* the LFO's phase, the drift's target and its slewed value */
    float duck, duck_hold;            /* the pump's level 0..1 and the hold time left, seconds */
    float lscale;                     /* the destination's range / 127: the offset in the knob's units */
    uint8_t me_in[2][8];              /* what me_prepare made the mod envelopes from: the engine, its seven values
                                       * (0xFF: not yet) */
    uint8_t me_ps[3];                 /* and the bytes that name a target's range (tp_info_par: E1, E2, X1: h1's instrument,
                                       * lofi's chip and wave) */
    uint32_t rng;
    /* the per-stretch set-up's cache (synth_prepare's derive, DK_*): what it read, and what it made of it. A stretch
     * whose key (d_in, the locks' parts, the tempo) did not move keeps the values below as they are */
    uint32_t d_in[DK_N];              /* the knobs it read (a lock's byte, else the project's) and the perf's offsets */
    uint8_t v_sig[VK_N];              /* the smaller set a held voice reads (voice_chunk's quick path, cq_gen) */
    uint8_t lock_part;                /* the parts (DV_*) the locks written since the last set-up move (synth_lock) */
    uint8_t kit_in[KK_N];             /* (a kit) the bytes its two slots were told from (synth_kit_set) */
    uint8_t d_stale;                  /* derive next stretch whatever the key says: none was made yet (synth_init), or the
                                       * kit path wrote the two slots after it (a kind change in flight: the engine's
                                       * copy lagged the project's by a block) */
    int8_t d_gd;                      /* the shared LFO's destination the bus's gains and the character are at */
    float d_goff, d_loff;             /* the shared LFO's offset, and this track's LFO's at the block's last chunk */
    float d_dph, d_amt;               /* the LFO's rate a chunk and its amount (the knob's), as the slots loop reads them */
    float d_vib, d_vol;               /* wobble's vibrato in cents and its level offset */
    uint8_t h1clk_inst;               /* (h1) X1 that owns the clocks (trk_plan_t h1clk) */
    uint8_t h1last_inst;              /* (h1) the X1 h1_last was last stamped for (synth_init, h1_clocks,
                                       * h1_stroke): a note dispatched between an X1 change and the prepare
                                       * that sees it resets the word itself, so the previous instrument's stroke
                                       * (or a fresh 0) never sits under the first note of the new one */
    uint8_t bus_on;                   /* a voice of the track was sounding at the last prepare (a bus that starts at once) */
    uint8_t lslot_off;                /* (LT_OFF) every slot 0 / 0 / 1 already: synth_prepare moves only the phase */
} trk_ctl_t;
/* what a render reads of the synth: the voice path's one view of it (const), and the sink stage's of a track (pl.t) */
typedef struct {
    const uint8_t (*par)[NTP];        /* the project's knobs (synth_init's; the main loop writes the bytes between blocks) */
    const int8_t *wt;                 /* the frames tables' base: synth_wt, latched by synth_prepare (0: none) */
    const int16_t *vox;               /* the glottal table's base: synth_vox, latched by synth_prepare (0: none) */
    const hyb_tab_t *sets;            /* the hybrid's sets by E1 (synth_init: &hyb_tab, which synth_prepare refills when
                                       * the registry's generation moved) */
    float bpm;                        /* the tempo */
    uint8_t nck;                      /* the block's chunks (synth_prepare) */
    uint8_t gmask;                    /* the tracks the shared LFO is on, bit by track (0: off) */
    uint8_t lift;                     /* what lifts a quiet signal after the voices (SL_*: synth_lift) */
    float goff[NCK];                  /* the shared LFO's offset at each chunk of the block (knob units, +-127) */
    trk_plan_t t[NTRK];
} synth_plan_t;

struct synth {
    synth_plan_t pl;
    trk_sink_t tk[NTRK];
    trk_ctl_t tc[NTRK];
    float d_bpm;                      /* the tempo the tracks' set-up was made at (synth_prepare's key) */
    uint32_t counter;                 /* voice ages */
    uint16_t pos;                     /* chunk phase at the next prepare */
    uint8_t max_voices;               /* the guard's cap: a new note takes one of the first max_voices */
    uint8_t tail_keep;                /* synth_tails_keep's tracks */
    uint8_t tail_late;                /* and those it has in the second byte */
    uint8_t tail_shut;                /* synth_tails_shut's */
    uint8_t load_slack;               /* (local fork) fm1-base's output ring keeps a spare block: LOAD_ADMIT_RING */
    float load_pred;                  /* the load this block will reach, %: the last block's (synth_load_hint) and the
                                       * voices started since (find_voice); 0: not known (the host) */
    uint32_t vsnd;                    /* the voices that sound, a VBIT each: read through sounding(), which says when */
    voice_t v[NVOICE];
    tail_t tail[TAIL_N];
    uint8_t grp[NITEM];               /* this block: a sounding item's track + 1 (0: not on a bus; none in this tree) */
    int8_t lead[NTRK];                /* each track's first item this block, which renders its whole group (-1 none) */
    float bus[2][2][SYN_BUS];         /* each core's bus pair: the track being rendered, its L and R (SYN_BUS frames).
                                       * An integer sink (fixq.h, spec 1.4): from its zeroing to synth_bus_out's settle
                                       * each cell holds the voices' sum as Q9.23 (FQ_TRK) bits, added through fq_put
                                       * and joined through fq_add -- the same whatever core added what, in whatever
                                       * order; float again from the settle, before the track's inserts
                                       * (tools/lint_fq.py: no float write into it before then) */
    uint8_t sl[NTRK][2][EFX_SLOT_BYTES] __attribute__((aligned(8)));
                                       /* each track's two inserts (efx.h's places: Insert 1, Insert 2). The slots are
                                        * opaque, so their bytes, as the drumlines' and the sends' are */
    uint8_t bus_trk[2];               /* the track whose voices are in each core's pair (0xFF: none yet) */
    uint8_t bus_nv[2];                /* the voices in each core's pair not yet posted (synth_take_voice, synth_held) */
    float g_ph, g_sh, g_now;          /* the shared LFO's phase, its random value, its value at the block's end (-1..1);
                                       * a pump (GS_PUMP) has neither: g_ph its hit's hold (s), g_sh its duck (1 at a hit) */
    uint32_t g_rng;                   /* (its random steps' generator)*/
    volatile uint8_t g_reset;         /* restart at the next prepare (the transport started) */
    float h1clk_bpm;                  /* (h1) tempo of the last render call */
    uint32_t h1clk_n, h1clk_acc;      /* (h1) the last call's frames, and the frames the clocks have still to step */
};
uint32_t synth_load_steals;           /* new notes that took a sounding voice to stay inside LOAD_ADMIT (synth.h) */
uint32_t synth_load_trims;            /* release tails the guard trimmed (synth.h) */
_Static_assert((uint64_t)NITEM * (FQ_LIM_RAW - 1u) <= 0x7FFFFFFFu, "every voice and slot at its limit fits a track's bus");
_Static_assert(sizeof(struct synth) <= SYNTH_BYTES, "synth_t outgrew SYNTH_BYTES");
#ifdef PLAT_HOST
HOST_INSTR float *synth_host_raw;             /* (landing 7c, synth_test) the tap, the injection: synth.h */
HOST_INSTR uint8_t *synth_host_raw_k;
HOST_INSTR uint32_t synth_host_raw_n, synth_host_raw_nk;
HOST_INSTR const float *synth_host_inj;
HOST_INSTR uint32_t synth_host_inj_n;
HOST_INSTR uint16_t synth_host_solo = 0xFFFFu; /* the host's stems: bits 0-7 the tracks, 8 / 9 the FX returns */
int synth_sizeof(void) { return (int)sizeof(struct synth); }
#endif

volatile uint16_t synth_peak[NTRK];
volatile synth_mod_t synth_mod = {.trk = 0xFFu, .of = NTRK};
static int8_t scope_trk = -1;                    /* the scoped track */
static float scope_was[2][SY_CHUNK];             /* each core's mix, left + right, before a voice of it
                                                  * (synth_render_trk) */
static int16_t scope_ring[2][SCOPE_LEN];         /* each core's sum of the track's voices, a pair of samples a place */
static volatile uint32_t scope_f;                /* the frames before this stretch (its first sample's), since the start */
static uint32_t scope_n;                         /* this stretch's frames */
static volatile float scope_hz;
static volatile uint8_t scope_got;
uint32_t (*synth_clock)(void);
volatile uint32_t synth_prof[2][NENGINE + 1];
#if XY_VPROF
volatile uint32_t synth_vprof[2][NENGINE][VP_N];
volatile uint32_t synth_vp_mask;
/* (the probe's buckets: the core context's, co in the function that uses them -- voice_render, voice_samples) */
#define VP_T0() uint32_t vp_t = co->clk ? co->clk() : 0u
#define VP_ADD(v, b) do { if (co->clk) { uint32_t vp_n = co->clk(); \
        co->vprof[(v)->engine < NENGINE ? (v)->engine : 0][b] += vp_n - vp_t; vp_t = vp_n; } } while (0)
#define VP_SKIP() do { if (co->clk) vp_t = co->clk(); } while (0)
#define VP_CHUNK(v, fresh, d) (co->vprof[(v)->engine < NENGINE ? (v)->engine : 0] \
                                      [(fresh) ? VP_CFRESH : VP_CHELD] += (d))
#else
#define VP_T0() do { } while (0)
#define VP_ADD(v, b) do { } while (0)
#define VP_SKIP() do { } while (0)
#define VP_CHUNK(v, fresh, d) ((void)(fresh))
#endif
#if XY_INSPROF
volatile uint32_t synth_insprof[INSP_N];
#endif
volatile uint32_t synth_vworst[2][3];                /* the slowest voice render since the reader cleared it, one triple a
                                                      * core (each writes its own: no torn triple): its time, its engine,
                                                      * its frames */
/* (synth.h) the profiler's per-voice row, voice_own_t's blk and info: the block's clear (engine.c, in the audio
 * interrupt: in the RAM beside the block's code, tools/size_fns.py) and the worst block's readers (in the flash) */
uint32_t synth_tblk_of(int core) { return tail_blk[core != 0]; }
void synth_vstat_clear(void)
{
    int i;
#pragma clang loop unroll(disable)                   /* (unrolled, 144 B of RAM code; a loop, 28 B) */
    for (i = 0; i < NVOICE; i++) {
        synth_vown[i].blk = 0;
        synth_vown[i].info = 0;
    }
    tail_blk[0] = tail_blk[1] = 0;
}
uint32_t synth_vblk_of(int vi) { return synth_vown[vi & (NVOICE - 1)].blk; }
uint8_t synth_vinfo_of(int vi) { return synth_vown[vi & (NVOICE - 1)].info; }

/* ------------------------------------------------------------ small maths --- */
static inline uint32_t xs(uint32_t *r)
{
    uint32_t x = *r;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *r = x;
    return x;
}
static inline float frand(uint32_t *r) { return (float)(int32_t)xs(r) * (1.0f / 2147483648.0f); }   /* -1..1 */
static inline float wrap1(float p) { return p - fm_floorf(p); }
static inline float soft3(float x)               /* a cubic soft clip: linear near 0, flat at +-1.5 */
{
    x = fm_minf(fm_maxf(x, -1.5f), 1.5f);        /* (the FPU's max and min: two instructions; fm_clampf takes four) */
    return x - x * x * x * (4.0f / 27.0f);
}
/* Share the cheap exponentials (qmath.h) in the flash code for notes and chunk coefficients: out of line, one copy
 * each. voice_subblock calls qmath.h directly so ram_place can inline it in the RAM render. A value shown keeps
 * fastmath.h's precise form (the text below) */
static __attribute__((noinline)) float sy_qexp2(float x) { return qm_exp2(x); }
static __attribute__((noinline)) float sy_decay(float a) { return qm_decay(a); }   /* e^-a, 1 - e^-a: their */
static __attribute__((noinline)) float sy_coef(float a) { return qm_coef(a); }     /* deviation from 1 kept */
/* a value shown (the text below) keeps the precise form: the cheap one moves a last digit at a rounding's edge (cheap
 * maths §3.3) */
static __attribute__((noinline)) float sy_exp2_shown(float x) { return fm_exp2f(x); }   /* lint_qm: a value shown */
static float env_seconds(float p) { return p < 0.001f ? 0.001f : 0.001f * sy_qexp2(p * 13.2877124f); }  /* 1 ms .. 10 s
                                                  * at 127, the same curve on to ~40 s at ENV_HI (p 146/127) */
static float env_secs_shown(float p) { return p < 0.001f ? 0.001f : 0.001f * sy_exp2_shown(p * 13.2877124f); }
/* the envelopes step once a sub-block of SUB samples: the attack's increment, the decay's and the
 * release's multiplier (to 0.1 % in secs) for that step */
static float env_rate(float secs) { return (float)SUB / (secs * SY_SR); }
/* a voice restarted while it sounds (synth_note_on's mono branch) re-attacks from the level it holds: at attack 0 that
 * was back at full within one sub-block, a click on every tie; its attacks take at least this long */
#define RT_FLOOR_S 0.004f
#define RT_AR ((float)SUB / (RT_FLOOR_S * SY_SR))   /* (env_rate(RT_FLOOR_S), folded) */
#define RT_RATE (1.0f / (RT_FLOOR_S * SY_SR))        /* retrig's fade, per sample: STEAL_RATE's at the floor */
static float env_coef(float secs) { return sy_decay(6.9f * (float)SUB / (secs * SY_SR)); }
static float me_coef(int v, float k)   /* a mod envelope's time v a chunk: exp(-k chunks / its seconds) */
{
    return sy_decay(k * (float)SY_CHUNK / (env_seconds((float)v * (1.0f / 127.0f)) * SY_SR));
}
float synth_lfo_hz(int v, float bpm)             /* (synth.h; efx.h's efx_lfo_hz, the effects' LFO rates, is this) */
{
    if (v < LS_SYNC_N)
        return bpm * (1.0f / 60.0f) / SYNC_BEATS[v < 0 ? 0 : v];
    return 0.1f * sy_qexp2((float)(v - LS_SYNC_N) * (8.22881869f / 119.0f));   /* 0.1 .. 30 Hz */
}
/* the LFO's fade envelope knob (synth.h): seconds to fade in, or to fade out */
static void fade_secs(int v, float *in, float *out)
{
    *in = *out = 0.0f;
    if (v < 64)
        *in = (float)(64 - v) * (3.0f / 64.0f);
    else if (v > 64)
        *out = fm_maxf((float)(127 - v) * (3.0f / 63.0f), 0.05f);
}

/* where the amp envelope's release ends the voice: -60 dB (voice_subblock; the release knob's time is the time to it,
 * env_coef), where that level is what is heard (amp_heard). env_step's own end, -80 dB, stays the other voices', and the
 * filter's and the mod envelopes', whose levels are no loudness */
#define AMP_TAIL_END 0.001f
static inline void env_step(env_t *e, float ar, float dc, float sl, float rc)
{
    switch (e->stage) {
    case ENV_ATTACK:
        e->level += ar;
        if (e->level >= 1.0f) {
            e->level = 1.0f;
            e->stage = ENV_DECAY;
        }
        break;
    case ENV_DECAY:
        e->level = sl + (e->level - sl) * dc;
        if (e->level <= sl + 0.0001f) {
            e->level = sl;
            e->stage = ENV_SUSTAIN;
        }
        break;
    case ENV_SUSTAIN: e->level = sl; break;
    case ENV_RELEASE:
        e->level *= rc;
        if (e->level < 0.0001f) {
            e->level = 0.0f;
            e->stage = ENV_OFF;
        }
        break;
    default: e->level = 0.0f; break;
    }
}

/* ----------------------------------------------------------- parameters --- */
static inline int P(const synth_plan_t *pl, int trk, int p) /* the knob, or its lock */
{
    uint8_t l = p < NTP_LOCK ? pl->t[trk].lock[p]
             : tp_lock2_at(p) >= 0 ? pl->t[trk].lock2[tp_lock2_at(p)] : LOCK_NONE;
    return l != LOCK_NONE ? l : pl->par[trk][p];
}
/* the same, out of line: for what runs once a note or a chunk of a slot of the tail pool (P in line is 30 B a place) */
static __attribute__((minsize, noinline)) int P_far(const synth_plan_t *pl, int trk, int p) { return P(pl, trk, p); }
/* whether a voice's amp envelope is what is heard of it, so a low level is a quiet voice. Not a gate engine's (amp_gate:
 * the level is the gate's timer), nor a track's with an insert that lifts what is quiet (efx.h EF_LIFTS), nor one's that
 * reaches a lift after the voices (synth_lift: the master's is every track's, a send's a track's that sends to it) */
SY_INLINE int trk_lifts(const synth_plan_t *pl, int trk)   /* an effect after the track that lifts what is quiet */
{
    return ((EF_LIFTS >> (P(pl, trk, TP_CTYPE) & 31u) | EF_LIFTS >> (P(pl, trk, TP_I2EF) & 31u)) & 1u) ||
           (pl->lift && ((pl->lift & SL_MASTER) || ((pl->lift & SL_FX1) && pl->t[trk].bus_s1 > 0.0f) ||
                         ((pl->lift & SL_FX2) && pl->t[trk].bus_s2 > 0.0f)));
}
SY_INLINE int amp_heard(const synth_plan_t *pl, const voice_t *v)
{
    return !v->c.amp_gate && !trk_lifts(pl, v->trk);
}
void synth_lift(synth_t *s, int what)
{
    s->pl.lift = (uint8_t)what;
}

/* v->fast of a steal whose amp envelope is what is heard (amp_heard): its fade is the shorter the quieter it is. Any
 * other (a gate engine's, one behind a drive or a lift) may be loud at a low level, and takes the 6 ms whole */
#define STEAL_HEARD 3

/* the most a moved or read engine knob may be: 127, and for VOX's BODY its own top (VOX_BODY_HI) while the track's value
 * (its lock, or its knob) is past 127 -- never what an envelope made of it, so an LFO beside one keeps its reach. At 127 or
 * less, what moves BODY stops at 127, as it did before BODY went on */
static inline float ek_top(const synth_plan_t *pl, int trk, int p)
{
    if (p != TP_E2 || pl->par[trk][TP_ENGINE] != EG_VOX)
        return 127.0f;
    const uint8_t l = pl->t[trk].lock[TP_E2];
    return (l != LOCK_NONE ? l : pl->par[trk][TP_E2]) > 127 ? (float)VOX_BODY_HI : 127.0f;
}
/* the effective value: the LFO adds to its destination (clamped to the byte; the knob's own range is
 * applied by the engine that reads it) */
static inline float pf(const synth_plan_t *pl, int trk, int p, int dest, float off)
{
    float x = (float)P(pl, trk, p);
    if (p == dest)
        x = fm_clampf(x + off, 0.0f, ek_top(pl, trk, p));
    return x;
}

/* ----------------------------------------------------------- the engines --- */
/* each:  * eng_run() writes m <= SUB raw samples to xl (a voice is mono: its pan is the voice path's); the amplitude of a cycle is
 * about 1; eng_chunk() moves the engine's own slow parts every chunk */
static void eng_init(voice_t *v)
{
    int i;
    for (i = 0; i < (int)(sizeof v->o / sizeof v->o[0]); i++)
        v->o[i] = 0.0f;
    smp_cache_reset(&v->own->sc);
}

/* a rising saw crossfading into a pulse that is low first and high after pw: the two in step, so the
 * morph keeps its level (a pulse high first would cancel the saw's fundamental halfway). The pulse's
 * second edge sits at p + 1 - pw in (0.5, 2): its wrap is a compare (the same bits as wrap1's floor) */
/* saw .. pulse by mix (0..1, > 0 here) at width pw, PolyBLEP'd: a pulse is a saw less the saw a width on (q =
 * p + 1 - pw, wrapped), plus 1 - 2 pw, so the blend is 2 p - 2 mix q + (2 mix (1 - pw) - 1), less the saw's residual
 * at p, plus mix the residual at q. k: its constants (saw_pulse_k) */
typedef struct { float a, m2, c, mix; } sawp_t;
/* the extras arena: engine-specific per-voice state, one block a voice, each block the voice's own (v->vi). In the
 * pool, zeroed at boot with it (main_fm1.c zeroes _pool_start.._pool_end), so a new voice's state starts from zero.
 * A row is VOICE_EXTRA (960 B, the hybrid's state at HYB_KMAX 12 plus its margin) and not sizeof(hyb_voice_t) on
 * purpose; the assert is the coupling. _Alignas(8): hyb_voice_t's own need (the .pool section aligns to 4 only, so
 * the object brings it). One definition: VX_SECTION is the pool on the device, nothing on the host */
#ifdef PLAT_HOST
#define VX_SECTION
#else
#define VX_SECTION __attribute__((section(".pool")))
#endif
static uint8_t vx[NVOICE][VOICE_EXTRA] __attribute__((aligned(8))) VX_SECTION;
_Static_assert(HYB_VOICE <= VOICE_EXTRA, "an engine's state must fit the block a voice owns");
_Static_assert(sizeof(pm_t) <= VOICE_EXTRA, "an engine's state must fit the block a voice owns");
_Static_assert(sizeof(pulse_pad_t) <= VOICE_EXTRA, "an engine's state must fit the block a voice owns");
_Static_assert(sizeof(lofi_t) <= VOICE_EXTRA, "an engine's state must fit the block a voice owns");
_Static_assert(WT_FRAMES == WT_NFRAME, "frames: the picture's frame count");
_Static_assert(WT_TABLES == WT_NTABLE, "frames: the picture's table count");
static inline hyb_voice_t *hyb_state(voice_t *v) { return (hyb_voice_t *)(void *)v->own->x; }
/* the wavetable picture's read (synth.h): the engine's own sample at a table, a frame position and a phase, so the
 * drawing cannot keep a scale of its own. Linear in the sample and in the frame, the two blends frames.h wt_run makes,
 * at the level the fork's tables have; the frame position clamps at the last frame with the blend at 1, so scan01 == 1
 * is the sixteenth frame exactly (not one frame of the way into it) */
const int8_t *volatile synth_wt;                  /* the tables' base (synth.h): 0 until the app or a host program sets it */
const int16_t *volatile synth_vox;                /* the glottal table's base (synth.h): 0 until the app or a host program sets it */

float wt_value(int t, float scan01, float ph)
{
    const int8_t *wt = synth_wt;                  /* (once a call: the host's `res 0` can take it back) */
    const int n = WT_LEN[0], k0 = n - 1;
    float pos = fm_clampf(scan01, 0.0f, 1.0f) * (float)(WT_NFRAME - 1);
    float fr = fm_minf(fm_floorf(pos), (float)(WT_NFRAME - 2)), s, fa, a, b;
    const int8_t *ta, *tb;
    int k;
    if (!wt)                                      /* no tables (no region): nothing to read, the picture draws no curve */
        return 0.0f;
    if (t < 0)
        t = 0;
    else if (t >= WT_NTABLE)
        t = WT_NTABLE - 1;
    ta = wt + (t * WT_NFRAME + (int)fr) * WT_FRAME + WT_OFF[0];
    tb = ta + WT_FRAME;
    s = (ph - fm_floorf(ph)) * (float)n;
    k = (int)s;
    fa = s - (float)k;
    k &= k0;
    a = (float)ta[k] + ((float)ta[(k + 1) & k0] - (float)ta[k]) * fa;
    b = (float)tb[k] + ((float)tb[(k + 1) & k0] - (float)tb[k]) * fa;
    return (a + (b - a) * (pos - fr)) * (1.0f / 128.0f);
}

/* --------------------------------------------------------- the new engines --- */
/* the hybrid's block working memory, a core's own: not on the stack, as the second core's job stack is 2.5 KB
 * (felucca-bsp fm1_cpu1.S) and the render's frames above an engine take most of it (tools/c1_stack.py checks the
 * deepest chain) */
static hyb_work_t meng_work[2];
/* the hybrid's sets by E1, the set-up's (voice-path ownership spec 4): filled by synth_prepare when the registry's
 * generation (hybrid.c hyb_gen) moved since hyb_seen, read by the render through the plan (pl.sets -> hy_run), so the
 * render reads no registry. hyb_seen starts at a value hyb_gen never holds: the first prepare fills it */
static hyb_tab_t hyb_tab;
static uint32_t hyb_seen = UINT32_MAX;
/* a core's own (voice-path ownership spec 3): what the voice path may write of the core's, reached through the context
 * its caller hands it (synth_take_voice, synth_render_trk: &core_own[c]), never by name. The storage stays where it is
 * (engine.c, samples.c and the tools read it as before); the pointers are fixed, static initialisers, so a render
 * before any set-up reads valid ones; clk is the set-up's (synth_prepare stores synth_clock into both), 0 until then:
 * such a render is untimed, as one with synth_clock 0 was */
typedef struct {
    volatile uint8_t *fq;                        /* &fq_flag[c]: the integer sinks' limit flag (fq_rng_end_at) */
    volatile uint32_t *prof;                     /* synth_prof[c] */
    volatile uint32_t *worst;                    /* synth_vworst[c] */
    volatile uint32_t *tails;                    /* &tail_blk[c]: the tail pool's time this block */
    hyb_work_t *work;                            /* &meng_work[c]: the hybrid's block working memory */
    uint32_t (*clk)(void);                       /* the profiler's clock, latched by synth_prepare */
    uint8_t id;                                  /* 0 or 1: synth_vinfo's core bit */
#if XY_VPROF
    volatile uint32_t (*vprof)[VP_N];            /* synth_vprof[c] */
    const volatile uint32_t *vp_mask;            /* &synth_vp_mask */
#endif
} core_own_t;
#if XY_VPROF
#define CORE_OWN_VP(c) , synth_vprof[c], &synth_vp_mask
#else
#define CORE_OWN_VP(c)
#endif
static core_own_t core_own[2] = {
    {&fq_flag[0], synth_prof[0], synth_vworst[0], &tail_blk[0], &meng_work[0], 0, 0 CORE_OWN_VP(0)},
    {&fq_flag[1], synth_prof[1], synth_vworst[1], &tail_blk[1], &meng_work[1], 0, 1 CORE_OWN_VP(1)},
};
#undef CORE_OWN_VP
/* frames' note case, a voice each: the fork's three, which o[3] cannot carry (meng_note normalizes it to a boolean
 * for every engine, and the hybrid reads it as one). Set where the note is made — voice_begin knows which arm of its
 * predicate it took, and the mono branch is a retrigger — and applied by wt_sync, which then clears o[0] as pm_sync
 * does and the code here with it. One case belongs to one pending note: a 0 -> 1 pair (a cold start, then a mono
 * retrigger, no render between) keeps the cold start's, because the fork's eng_init runs when the cold note is taken
 * and the retrigger only writes o[8] on top of it */
enum { WT_NOTE_NONE, WT_NOTE_COLD, WT_NOTE_MONO, WT_NOTE_STEAL };   /* (voice_own_t's wt_note_case) */

/* the new engines from the synth's RAM code: one call each way, in the flash (tools/size_fns.py RAM_FAR), so another
 * engine adds nothing to the RAM. A note: o[0] set, o[1] its note, o[2] its velocity, o[3] the voice sounding before
 * (each engine's _run starts it) */
SY_INLINE void meng_put(voice_t *v, int note, int vel, int was)
{
    v->o[1] = (float)note;
    v->o[2] = (float)vel;
    v->o[3] = was && !(v->o[0] > 0.5f && v->o[3] < 0.5f) ? 1.0f : 0.0f;   /* (a cold start still waiting stays
                                                  * cold: the engine has not sounded it, so there is nothing to
                                                  * re-strike — a mono chord's second note) */
    v->o[0] = 1.0f;
}
static void meng_note(voice_t *v, int note, int vel, int was) { meng_put(v, note, vel, was); }
#ifdef PLAT_HOST
/* (dsp/spike/spike.h) the host's engine spikes: the voice's block is the spike's, zeroed when the block becomes one
 * (zero is every spike's rest state, and a block another engine last wrote is never the spike's), and its note, if one
 * is waiting, is passed and cleared. Both call sites below use this, so a render that arrives before the next chunk
 * neither starts the note late nor shows the spike another engine's bytes. `meng_was` taking EG_HYBRID + 64 is
 * deliberate: it is outside the engine range, so the hybrid's own new test (was != EG_HYBRID) re-starts the hybrid
 * cleanly when the hook goes away again, and nothing else in this file reads meng_was. */
HOST_INSTR const spike_t *synth_spike;
static void spike_sync(voice_t *v)
{
    void *z = v->own->x;
    if (v->own->meng_was != EG_HYBRID + 64) {
        memset(z, 0, SPIKE_STATE);
        v->own->meng_was = (uint8_t)(EG_HYBRID + 64);
    }
    if (v->o[0] > 0.5f) {
        if (v->o[3] > 0.5f && synth_spike->restrike)   /* (a re-strike, as the engine's own: pm_sync) */
            synth_spike->restrike(z, v->vel);
        else
            synth_spike->note(z, v->vel);
        v->o[0] = 0.0f;
    }
}
#endif
/* felt (dsp/hybrid.c): the hybrid piano, in the flash. c.ex[0..7]: E1 the set (identity HYB_ID_PIANO + it), tone,
 * decay, damper, stretch, motion or pick, width (the synth's: hyb_key_pan) and hammer; c.ex[8] the pitch in semitones. Its voice
 * lives in the voice's own block of the extras arena (hyb_state) and its attack reads through the voice's own cache
 * (own->sc). o[0] a note to start (o[1] its note, o[2] its velocity, o[3] the voice sounding before: a
 * re-strike), as trio's. A re-strike is passed only for this engine's own voice (was: the block's last engine, never across
 * engines; voice_begin's own note passes 0, only the mono/legato path at synth_note_on passes 1), so hyb_start's
 * tag/live/h->s guard is belt-and-braces: it still keeps a block another engine last wrote from being a tail */
static __attribute__((noinline)) void hy_run(voice_t *v, float *xl, int m, const core_own_t *co, const hyb_tab_t *tab)
{
    const int was = v->own->meng_was;
    const float *e = v->c.ex;
    hyb_par_t p = {(uint8_t)e[1], (uint8_t)e[2], (uint8_t)e[3], (uint8_t)e[4],
                   (uint8_t)e[5], (uint8_t)e[6], (uint8_t)e[7]};
    hyb_voice_t *z;
    uint32_t i0;
    v->own->meng_was = EG_HYBRID;
    v->own->hy_end = -1;
    z = hyb_state(v);
    if (v->o[0] > 0.5f) {
        const hyb_set_t *set = hyb_tab_at(tab, (int)e[0]);
        int id = set ? set->pick : 0;                /* (the guitars': the pick's alone) */
        int pick = p.motion;
        if (hyb_guitar(id))
            p.motion = 64;                       /* keep the measured beating at every pick setting */
        hyb_start(z, set, (int)v->o[1], (int)v->o[2], &p, e[8], was == EG_HYBRID && v->o[3] > 0.5f);
        hyb_pick_start(&v->pick, z, id, pick, v->age);
        v->o[0] = 0.0f;
    }
    /* (0: the chunk that still holds the voice's last samples is rendered: it is mixed below, then the voice ends; a
     * call of several sub-blocks says on which sample, so voice_samples ends the envelope after that sub-block) */
    i0 = z->i;
    if (!hyb_render_at(z, co->work, &v->own->sc, &p, e[8], v->held,
                       xl, m, v->pos & (SUB - 1))) {
        int at = (int)(z->i - i0) - 1;               /* (z->i counts the samples it played, the last one's too) */
        v->own->hy_end = (int8_t)(at < 0 ? 0 : at);
        v->amp.stage = ENV_OFF;
        v->amp.level = 0.0f;
    }
    if (v->pick.now.step || v->pick.old.step)
        hyb_pick_mix(&v->pick, tab->pick, xl, (int)(z->i - i0), i0);
}
/* the oscillator engines (PM, the pulse): the voice's block is the engine's, `state` bytes of it zeroed when the block
 * becomes this engine's (zero is each one's rest state; a block the hybrid last wrote is never handed over), and
 * meng_was set, so the hybrid's own new test (was != EG_HYBRID) restarts the hybrid cleanly on a block they last wrote.
 * Both call sites use it (eng_chunk, meng_run), whichever comes first after a steal; a pending note (o[0]) is the
 * caller's to pass and clear. (The spike hook's spike_sync, made the engines' own) */
static void *osc_sync(voice_t *v, unsigned state)
{
    uint32_t *z = (uint32_t *)__builtin_assume_aligned(v->own->x, 8);
    if (v->own->meng_was != v->engine) {
        unsigned i;
        for (i = 0; i < (state + 3u) / 4u; i++)
            z[i] = 0u;
        v->own->meng_was = (uint8_t)v->engine;
    }
    return z;
}
#ifdef PLAT_HOST
HOST_INSTR uint32_t synth_host_pm_notes;
HOST_INSTR uint32_t synth_host_pm_restrikes;
const uint8_t *synth_host_vx(int vi) { return vx[vi & (NVOICE - 1)]; }
int synth_host_note_case(int vi) { return vi >= 0 && vi < NVOICE ? synth_vown[vi].wt_note_case : -1; }
int synth_host_hy_end(int vi) { return vi >= 0 && vi < NVOICE ? synth_vown[vi].hy_end : -2; }
/* (synth_test) a voice's per-chunk engine coefficients (cfg_t.ex: what wt_prep / wt_chunk / wt_sub left), read-only: the
 * values the wavetable picture's tuple is published from, so a test can say the two are one and the same */
const float *synth_host_ex(const synth_t *s, int vi)
{
    return s && vi >= 0 && vi < NVOICE ? s->v[vi].c.ex : 0;
}
/* (synth_test) the frames voice's raw output: every sample eng_run writes for an EG_FRAMES voice, before the filter,
 * the character stage and the pan — the point the fork's goldens hold (tests/host/frames_ref). The buffer is the
 * caller's and the slot is its own, so a sequence can be rendered and its engine's samples read back */
HOST_INSTR static float *wt_tap[NVOICE];
HOST_INSTR static int wt_tap_n[NVOICE], wt_tap_cap[NVOICE];
/* (synth_test) the block a note's case left, as wt_sync applied it and before the chunk's own wt_chunk steps the scan
 * envelope and consumes a -1: the live block (synth_host_vx) cannot show those two, because the chunk that applies a
 * case is the chunk that also advances it. wt_case_state: the 13 o[], then the Sub page's two keys (ex[13], ex[14]) */
HOST_INSTR static float wt_case_state[NVOICE][WT_CASE_N];
HOST_INSTR static uint8_t wt_case_ok[NVOICE];
void synth_host_wt_tap(int vi, float *dst, int cap)
{
    if (vi < 0 || vi >= NVOICE)
        return;
    wt_tap[vi] = cap > 0 ? dst : 0;              /* (off: no buffer, or no room) */
    wt_tap_n[vi] = 0;
    wt_tap_cap[vi] = cap > 0 ? cap : 0;
    wt_case_ok[vi] = 0;                          /* (a sequence starts here: its note must take a case again, or a
                                                  * stale snapshot would stand in for one it never took) */
}
int synth_host_wt_tapped(int vi) { return vi >= 0 && vi < NVOICE ? wt_tap_n[vi] : 0; }
const float *synth_host_wt_case(int vi) { return vi >= 0 && vi < NVOICE && wt_case_ok[vi] ? wt_case_state[vi] : 0; }
static void wt_case_take(const voice_t *v, const wt_t *z)
{
    int i;
    for (i = 0; i < (int)(sizeof z->o / sizeof z->o[0]); i++)
        wt_case_state[v->vi][i] = z->o[i];
    wt_case_state[v->vi][13] = v->c.ex[13];
    wt_case_state[v->vi][14] = v->c.ex[14];
    wt_case_ok[v->vi] = 1;
}
#endif
/* frames' samples into the host's tap; the device does not make the call (and wt_tap_write is not there) */
static inline void wt_tap_write(const voice_t *v, const float *x, int n)
{
#ifdef PLAT_HOST
    int i, vi = v->vi;
    if (v->engine != EG_FRAMES || !wt_tap[vi])
        return;
    for (i = 0; i < n && wt_tap_n[vi] < wt_tap_cap[vi]; i++)
        wt_tap[vi][wt_tap_n[vi]++] = x[i];
#else
    (void)v;
    (void)x;
    (void)n;
#endif
}
static pm_t *pm_sync(voice_t *v)                 /* PM's block, and its note if one waits */
{
    pm_t *z = (pm_t *)osc_sync(v, (unsigned)sizeof(pm_t));
    if (v->o[0] > 0.5f) {
#ifdef PLAT_HOST
        synth_host_pm_notes++;
        synth_host_pm_restrikes += v->o[3] > 0.5f;
#endif
        if (v->o[3] > 0.5f)                      /* (it sounded: a mono restart's index ramps, it does not snap) */
            pm_restrike(z, v->vel);
        else
            pm_note(z, v->vel);
        v->o[0] = 0.0f;
    }
    return z;
}
static __attribute__((noinline)) void pulse_begin(voice_t *v)   /* a block new to the pulse; a note that waits */
{
    pulse_pad_t *z = (pulse_pad_t *)osc_sync(v, (unsigned)sizeof(pulse_pad_t));
    if (v->o[0] > 0.5f) {
        pulse_note(&z->z, v->vel);
        v->o[0] = 0.0f;
    }
}
SY_INLINE pulse_pad_t *pulse_sync(voice_t *v)   /* the pulse's block (the pad's state, pulse_t first): a sounding voice's
                                                 * as it stands */
{
    if (v->own->meng_was != v->engine || v->o[0] > 0.5f)
        pulse_begin(v);
    return (pulse_pad_t *)__builtin_assume_aligned(v->own->x, 8);
}
static lofi_t *lf_sync(voice_t *v)              /* lofi's block, and its note if one waits (lofi_note restarts the
                                                 * section, TONE's pole and STEP's staircase; a chunk then brings
                                                 * the panel, and a step that arrived before a step has fired re-seeds
                                                 * the divider - lofi.h's either-order contract) */
{
    lofi_t *z = (lofi_t *)osc_sync(v, (unsigned)sizeof(lofi_t));
    if (v->o[0] > 0.5f) {
        lofi_note(z);
        v->o[0] = 0.0f;
    }
    return z;
}
_Static_assert(sizeof(vox_t) <= VOICE_EXTRA, "vox_t must fit the block a voice owns");
#ifdef PLAT_HOST
HOST_INSTR static uint16_t vox_kind_n[NVOICE][3];     /* (synth_test: the note kinds since a voice's last fresh note:
                                                       * fresh, re-strike, legato) */
HOST_INSTR static int8_t vox_kind_last[NVOICE];       /* and the last kind taken (-1 none) */
#endif
/* vox's block of the extras arena, and its note if one waits: o[0] 1 is a note (o[3] a re-strike of a sounding
 * voice, else fresh), o[0] 2 a legato change (vox_legato). Each call also passes whether the amp is in its release
 * stage (vox_t.rel: Task 5's droop). The note's seed is the voice's own plus its event index (vox_t.evn: fresh,
 * re-strike and legato events all count, as the twin's note index), so successive attacks draw fresh parameters and
 * the first event keeps the voice's original seed */
static vox_t *vox_sync(voice_t *v)
{
    vox_t *z = (vox_t *)osc_sync(v, (unsigned)sizeof(vox_t));
    if (v->o[0] > 0.5f) {
        const int legato = v->o[0] > 1.5f;
        const int kind = legato ? VOX_LEGATO : v->o[3] > 0.5f ? VOX_RESTRIKE : VOX_FRESH;
        const uint32_t ev = z->evn;              /* (read before vox_note clears; every event counts, legato too) */
        int vel = (int)(v->o[2] + 0.5f);
        vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
#ifdef PLAT_HOST
        if (kind == VOX_FRESH) {
            vox_kind_n[v->vi][0] = vox_kind_n[v->vi][1] = vox_kind_n[v->vi][2] = 0;
            vox_kind_n[v->vi][0]++;
        } else
            vox_kind_n[v->vi][kind == VOX_RESTRIKE ? 1 : 2]++;
        vox_kind_last[v->vi] = (int8_t)kind;
#endif
        vox_note(z, v->rng + ev, kind, vel);      /* (read the base seed + event index; legato keeps its streams) */
        z->evn = ev + 1u;
        v->o[0] = 0.0f;
    }
    z->rel = (uint8_t)(v->amp.stage == ENV_RELEASE);
    return z;
}
/* (noinline: its loops keep their own registers, as pm_render's do) */
static __attribute__((noinline))
void lf_run(voice_t *v, float *xl, int m)          /* the engine's m samples, its note and state through lf_sync. A
                                                    * one-shot staircase that reaches vol 0 sounds fewer than m: the
                                                    * rest of the block is silence, and the voice ends in this call -
                                                    * the call, not the sample: ENV_OFF is set here, inside eng_run
                                                    * and so before voice_samples' sub-blocks, which stops the gate's
                                                    * pin being recomputed and lets the level ramp 1 -> 0 over the
                                                    * call's second sub-block, the rest of the call silent. What it
                                                    * costs is the tail's last samples within the call, at most 48
                                                    * (SY_CHUNK 64 less one SUB), and every one of them is at vol 1:
                                                    * a one-shot reaches 0 through vol 1 alone, 1/15 of the gate's
                                                    * full level, -23.5 dB, so the loss is inaudible by construction.
                                                    * (The hybrid's hy_end defers its envelope past the sub-block the
                                                    * end falls in, voice_samples' end_at; lofi would need its own
                                                    * marker there, and it would trade this fade for a cut of the
                                                    * filter's ring where the end lands in the last sub-block.) */
{
    const int n = lofi_run(lf_sync(v), xl, m);
    if (n < m) {
        int at = n < 0 ? 0 : n, i;
        for (i = at; i < m; i++)                 /* (no memset: the device's toolchain has no <string.h>) */
            xl[i] = 0.0f;
        v->amp.stage = ENV_OFF;
        v->amp.level = 0.0f;
    }
}
/* frames' block of the extras arena, and its note's case if one waits. Three cases, read off the fork's own note path
 * (eng_init :391-416, voice_start :1567-1590, voice_steal :3027-3039, synth_note_on's mono branch :1949-1956):
 *   cold  the engine changed or the slot was silent, so the fork's eng_init ran: the block cleared, the sentinels that
 *         make wt_chunk snap the scan's position and the level pair (o[6] = o[11] = -1) and the Sub page's times
 *         unmade (ex[13] = ex[14] = -1), then the scan envelope from 0;
 *   steal retrig's fallback on its own sounding voice (a steal is cold: voice_steal): eng_init did not run, so the block and o[11] stay and only the envelope's
 *         restart moves. Writing o[11] = -1 here would snap the scan to the knob, which is what the warm steal is for;
 *   mono  a VM_MONO retrigger: no voice_start at all, so o[8] alone is written and the level, the position and the
 *         envelope's times stand.
 * (The clear is osc_sync's on an engine change; a cold start on the same engine is why wt_sync zeroes the block itself.
 * A pending note with no case set is read as cold: the block is not known good, and the case is set wherever a frames
 * note is made, so that arm is a defect's, not a state.) */
/* (out of line, as the compiler kept it before voice_own_t: reaching the case through v->own made it cheap enough to
 * inline into eng_chunk's voice_chunk and meng_run, and their loops' stack operands rose -- Task 8c's census) */
static __attribute__((noinline)) wt_t *wt_sync(voice_t *v)
{
    wt_t *z = (wt_t *)osc_sync(v, (unsigned)sizeof(wt_t));
    if (v->o[0] > 0.5f) {
        unsigned i;
        switch (v->own->wt_note_case) {
        case WT_NOTE_STEAL:
            z->o[7] = 0.0f;
            z->o[8] = 1.0f;
            break;
        case WT_NOTE_MONO:
            z->o[8] = 1.0f;
            break;
        case WT_NOTE_COLD:
        default:
            for (i = 0; i < (sizeof(wt_t) + 3u) / 4u; i++)    /* (no memset: the device's toolchain has no
                                                               * <string.h>) */
                ((uint32_t *)z)[i] = 0u;
            z->o[6] = z->o[11] = -1.0f;
            v->c.ex[13] = v->c.ex[14] = -1.0f;
            z->o[7] = 0.0f;
            z->o[8] = 1.0f;
            break;
        }
        v->o[0] = 0.0f;
        v->own->wt_note_case = WT_NOTE_NONE;     /* (one case, one note: a stale code cannot outlive its note) */
#ifdef PLAT_HOST
        wt_case_take(v, z);
#endif
    }
    return z;
}
/* h1 (dsp/h1/h1_eng.h): the voice's block of the extras arena, zeroed when it becomes this engine's (osc_sync), and its
 * pending note. A note on another instrument than the block last played zeroes it again, as h1 does (core/synth.c:247-255;
 * an algorithm change keeps it), and a just-zeroed block's note is a cold start (env 0: h1's zeroed Voice). Otherwise
 * env is our amp level if the voice sounded (o[3]: a mono retrigger), else 0 — our steal fades the old note out before
 * the new one starts. The note starts a block: block() for it, note() with that Blk, render. */
#ifdef PLAT_HOST
HOST_INSTR static float *h1_tapb[NVOICE];
HOST_INSTR static int h1_tap_n[NVOICE], h1_tap_cap[NVOICE];
HOST_INSTR static uint8_t h1_tap_on[NVOICE];     /* 1: armed, waiting for the voice's next note; 2: recording */
HOST_INSTR static uint8_t h1_forced[NVOICE];
HOST_INSTR static float h1_force[NVOICE][2];
HOST_INSTR void (*synth_host_h1_on_note)(int vi, const void *par, int size);
void synth_host_h1_tap(int vi, float *dst, int cap)
{
    if (vi < 0 || vi >= NVOICE)
        return;
    h1_tapb[vi] = cap > 0 ? dst : 0;
    h1_tap_n[vi] = 0;
    h1_tap_cap[vi] = cap > 0 ? cap : 0;
    h1_tap_on[vi] = (uint8_t)(cap > 0 && dst);
}
int synth_host_h1_tapped(int vi) { return vi >= 0 && vi < NVOICE ? h1_tap_n[vi] : 0; }
void synth_host_h1_next(int vi, float r1, float r2)
{
    if (vi < 0 || vi >= NVOICE)
        return;
    h1_force[vi][0] = r1;
    h1_force[vi][1] = r2;
    h1_forced[vi] = 1;
}
const float *synth_host_h1_r(int vi) { return vi >= 0 && vi < NVOICE ? &((const h1_vstate_t *)vx[vi])->hv.r1 : 0; }
const void *synth_host_h1_par(int vi) { return vi >= 0 && vi < NVOICE ? ((const h1_vstate_t *)vx[vi])->par.b : 0; }
int synth_host_h1_half(int vi) { return ((const h1_vstate_t *)vx[vi & (NVOICE - 1)])->half; }
HOST_INSTR int synth_host_h1_moved;              /* (tests) 1: every block told its knobs moved; -1: a note's alone */
float synth_host_h1clk(const synth_t *s, int trk, int i) { return s->pl.t[trk].h1clk[i]; }
#endif
_Static_assert(sizeof(h1_vstate_t) <= VOICE_EXTRA, "h1's state must fit the block a voice owns");
static h1_vstate_t *h1_sync(voice_t *v, h1_blk_t *b, const h1_inst_t **in_out)
{
    h1_vstate_t *z;
    int zeroed = v->own->meng_was != EG_H1;
    z = (h1_vstate_t *)osc_sync(v, (unsigned)sizeof(h1_vstate_t));
    if (zeroed)
        h1_zero(z);
    if (v->o[0] > 0.5f) {
        const int inst = h1_clamp_inst((int)v->c.ex[4]);
        const h1_inst_t *in = H1_INST[inst];
        if (inst != z->inst && !zeroed) {        /* (h1's own rule: another instrument, a voice from zero) */
            h1_zero(z);
            zeroed = 1;
        }
        z->inst = (uint8_t)inst;
        z->algo = in->hidx[h1_clamp_algo(in, (int)v->c.ex[5])];   /* (h1's own number: X2's position mapped) */
        if (!z->seed)
            z->seed = 0x2F6E2B1u + (uint32_t)v->vi * 2654435761u;
        z->hv.r1 = h1_draw(&z->seed);
        z->hv.r2 = h1_draw(&z->seed);
#ifdef PLAT_HOST
        if (h1_forced[v->vi]) {
            z->hv.r1 = h1_force[v->vi][0];
            z->hv.r2 = h1_force[v->vi][1];
            h1_forced[v->vi] = 0;
        }
        if (h1_tap_on[v->vi] == 1)
            h1_tap_on[v->vi] = 2;
#endif
        z->hv.idx = v->vi;
        z->hv.note = (uint8_t)v->o[1];
        z->hv.vel = (uint8_t)v->o[2];
        z->hv.gate = 1;
        z->hv.age = 0.0f;
        z->hv.env = !zeroed && v->o[3] > 0.5f ? v->amp_cur : 0.0f;
        z->hv.pitch = z->hv.target = v->c.ex[8];
        if (in->seed)                            /* (the track's clocks, ex[9..12] -- the voice moves its copy on
                                                  * itself -- and its stroke's start: INK's ink_last at this note) */
            in->seed(z->par.b, &v->c.ex[9], v->h1_last);
        (void)cq_knobs(v);                       /* (taken: a note makes everything) */
        h1_blk(b, v->c.e, z->algo, v->c.ex[13], H1_MOVED_ALL);
        in->block(z->par.b, b);
#ifdef PLAT_HOST
        if (synth_host_h1_on_note)
            synth_host_h1_on_note(v->vi, z->par.b, in->par_size);
#endif
        in->note(&z->hv, z->par.b, b);
        h1_render_block(z, in, b);
        v->o[0] = 0.0f;
    }
    *in_out = H1_INST[z->inst];
    return z;
}
static __attribute__((noinline)) void h1_run(voice_t *v, float *xl, int m)
{
    h1_blk_t b;
    const h1_inst_t *in;
    h1_vstate_t *z = h1_sync(v, &b, &in);
    const float g = in->gain * in->algo_gain[z->algo] * H1_TRIM;
    int i = 0, half = z->half;                   /* (a local cursor: the block boundary is checked once a span) */
#ifdef PLAT_HOST
    const int tap = h1_tap_on[v->vi] == 2 && h1_tapb[v->vi];
    const int tcap = h1_tap_cap[v->vi];
    int tn = h1_tap_n[v->vi];
#endif
    while (i < m) {                              /* one span to the next block boundary: copied and gained together */
        int count;
        if (half >= H1_CTRL) {
            z->hv.pitch = z->hv.target = v->c.ex[8];
            z->hv.gate = v->held;                /* (the key: h1's voice_off; the note's block keeps h1's 1) */
            h1_blk(&b, v->c.e, z->algo, v->c.ex[13], cq_knobs(v));
#ifdef PLAT_HOST
            if (synth_host_h1_moved)
                b.moved = synth_host_h1_moved > 0 ? H1_MOVED_ALL : 0;
#endif
            in->block(z->par.b, &b);
            h1_render_block(z, in, &b);          /* (a whole block, and the cursor back to its start) */
            half = 0;
        }
        count = H1_CTRL - half;
        if (count > m - i)
            count = m - i;
        /* h1's mix gain (core/synth.c:1862), not its velocity or master: the same multiply on the same sample, in
         * the copy; the host's tap takes the voice's own value, before it, as it always has */
#ifdef PLAT_HOST
        for (int j = 0; tap && tn < tcap && j < count; j++)
            h1_tapb[v->vi][tn++] = z->buf[half + j];
#endif
        const float *restrict s = &z->buf[half];
        float *restrict o = &xl[i];
        int j = 0;
        for (; j + 4 <= count; j += 4) {         /* (four a turn: a count is all but always a multiple of it) */
            const float a = s[j], c = s[j + 1], d = s[j + 2], e = s[j + 3];
            o[j] = a * g; o[j + 1] = c * g; o[j + 2] = d * g; o[j + 3] = e * g;
        }
        for (; j < count; j++)
            o[j] = s[j] * g;
        half += count;
        i += count;
    }
    z->half = (uint8_t)half;
#ifdef PLAT_HOST
    h1_tap_n[v->vi] = tn;
#endif
}
/* PM's samples, a function of their own, as lofi's are (lf_run): inlined into meng_run, an engine's loops share its
 * register allocation with the others', so a change to one engine's loop moves another's spills */
static __attribute__((noinline)) void pm_render(voice_t *v, float *xl, int m)
{
    pm_run(pm_sync(v), xl, m);
}
/* (frames' run on its own: its loops share no registers with the engines below) */
static __attribute__((noinline)) void fr_run(voice_t *v, float *xl, int m)
{
    wt_run(wt_sync(v), v->c.ex, xl, m);          /* (wt_sync acquires the block, and passes a pending note) */
}
/* (the pulse's too) */
static __attribute__((noinline)) void pulse_render(voice_t *v, float *xl, int m)
{
    pulse_pad_run(pulse_sync(v), xl, m);
}
/* (and vox's: vox_sync acquires the block, and starts a pending note) */
static __attribute__((noinline)) void vx_run(voice_t *v, float *xl, int m)
{
    vox_run(vox_sync(v), xl, m);
}
/* a call to the engine's own function and nothing else: each keeps its own block (own->meng_was), its registers and its
 * frame, so no engine pays for another's. co, tab: the hybrid's */
static void meng_run(voice_t *v, float *xl, int m, const core_own_t *co, const hyb_tab_t *tab)
{
#ifdef PLAT_HOST
    if (synth_spike && v->engine == EG_HYBRID) {  /* the host's engine spikes (dsp/spike/spike.h): before hy_run's
                                                   * bookkeeping, which would overwrite the marker */
        spike_sync(v);
        v->own->hy_end = -1;                      /* (the amp envelope ends this voice, as it ends a hybrid's) */
        synth_spike->run(v->own->x, xl, m);
        return;
    }
#endif
    switch (v->engine) {
    case EG_HYBRID: hy_run(v, xl, m, co, tab); break;
    case EG_PM: pm_render(v, xl, m); break;
    case EG_PULSE: pulse_render(v, xl, m); break;
    case EG_LOFI: lf_run(v, xl, m); break;
    case EG_FRAMES: fr_run(v, xl, m); break;
    case EG_H1: h1_run(v, xl, m); break;
    case EG_VOX: vx_run(v, xl, m); break;
    default: break;
    }
}

/* The engines' own slow movements, once a chunk, each a function of its own: a held voice runs one of them, and the lines
 * of the flash's cache it takes are then its own alone. kb: the voice's eight engine knobs, its track's (trk_plan_t kb) or
 * an overlay's; 0 for a voice of another engine than its track's now, which keeps the values it has. moved: a knob or the
 * frequency may not be the last chunk's; 0: both are, so what is made from them alone stands (EG_SET_ONLY: all of it) */
#ifdef PLAT_HOST                                 /* (a spike in the hybrid's place has a chunk of its own) */
#define EG_SET_ONLY ((synth_spike ? 0u : 1u << EG_HYBRID) | 1u << EG_PULSE | 1u << EG_LOFI)
#else
#define EG_SET_ONLY (1u << EG_HYBRID | 1u << EG_PULSE | 1u << EG_LOFI)
#endif
static __attribute__((noinline)) void pm_chunk_set(const voice_t *v, pm_t *z)
{
    const cfg_t *c = &v->c;                      /* E2 the ratio's index from its byte (a lock, no LFO), clamped */
    const float ratio = pm_ratio_at((int)c->ex[1]);
    pm_set(PM_INT, z, c->e[0], ratio, c->e[2], c->e[3], &c->ex[4], c->freq, SY_CHUNK);
    pm_dc_choose(z, ratio);                      /* (the blocker only at ratios 0.5 and 1) */
}
static __attribute__((noinline)) void pm_chunk(voice_t *v, int moved)
{
    pm_t *z = pm_sync(v);
    if (moved)
        pm_chunk_set(v, z);
    pm_step(PM_INT, z, SY_CHUNK);
}
/* what of a voice's chunk moved, as its engine's own chunk takes it: the knobs E1..E4, the pitch, the page's bytes (kb; or
 * the note or the track's set-up is new: all of it) */
enum { MV_E1 = 1, MV_E2 = 2, MV_E3 = 4, MV_E4 = 8, MV_KNOB = 15, MV_PITCH = 16, MV_KB = 32, MV_ALL = 63 };
/* the pad's knobs and pitch (pulse_pad_ctl), a voice's or a tail's (pulse_tail.h) */
static __attribute__((noinline)) void pulse_moved(pulse_pad_t *g, const float *e, const float *ex, float hz, int moved)
{
    if (moved & (MV_KB | MV_E1))
        pulse_pad_lvs(g, e, ex);
    if (moved & (MV_KB | MV_E2 | MV_PITCH))
        pulse_pad_tune(g, e, hz);
}
static __attribute__((noinline)) void pulse_chunk(voice_t *v, int moved)
{
    pulse_pad_t *g = pulse_sync(v);
    pulse_moved(g, v->c.e, v->c.ex, v->c.freq, moved);
#ifdef PLAT_HOST
    g->blep = (uint8_t)(synth_host_saw_blep != 0);
#endif
}
/* the panel's bytes and the tone, hoisted once a chunk (lofi.h lofi_chunk: E1..E3 and X1..X3 from ex[], E4 from e[3]), and
 * STEP's chip: the engine owns the amplitude there (the ADSR gates it) */
static __attribute__((noinline)) void lf_chunk(voice_t *v)
{
    lofi_t *z = lf_sync(v);
    lofi_chunk(z, v->c.e, v->c.ex, v->c.freq);
    v->c.amp_gate = (uint8_t)(z->chip == CF_STEP);
}
/* the knobs and the pitch are settled: its coefficients (wt_prep), then the scan envelope and the levels' ramp (wt_chunk).
 * wt_sync first: a note's case unmakes ex[13] / ex[14], and a Sub read that ran before it could match the key another
 * engine left and skip the first coefficient build. moved: eng_chunk's -- what wt_sub and wt_prep read is as it was
 * without it, and so is what they made */
static __attribute__((noinline)) void fr_chunk(const synth_plan_t *pl, voice_t *v, const uint8_t *kb, int moved)
{
    wt_t *z = wt_sync(v);
    if ((moved & MV_KB) && kb) {                 /* the Sub page's own bytes (frames.h wt_sub): its times in ex[10..14] */
        const float x[4] = {(float)kb[4], (float)kb[5], (float)kb[6], (float)kb[7]};
        wt_sub(v->c.ex, x);
    }
    if (moved & (MV_KB | (MV_KNOB & ~MV_E2)))
        wt_prep(z, pl->wt, v->c.e, v->c.ek, v->c.ex, v->c.freq);
    else {
        z->wt = pl->wt;                          /* (its coefficients stand; the tables' base may not) */
        if (moved & MV_PITCH)
            wt_pitch(v->c.e, v->c.ex, v->c.freq);
        if (moved & MV_E2)
            wt_place(v->c.e, v->c.ex);
    }
    wt_chunk(z, v->c.e, v->c.ex);
}
/* the knobs as the bytes 0..127 (BODY to VOX_BODY_HI): E1..E4 the chunk's targets (vox.c glides VOWEL, BODY and EFFORT itself,
 * as the twin does; E4 steps), the Sub page's air and human stepped, soft and close glided there too; the pitch and
 * gestures to the chunk */
static __attribute__((noinline)) void vx_chunk(const synth_plan_t *pl, voice_t *v)
{
    float kn[VOX_NK];
    int i;
    for (i = 0; i < 4; i++)
        kn[i] = v->c.ek[i];
    kn[VOX_AIR_K] = v->c.ex[4];
    kn[VOX_HUMAN_K] = v->c.ex[5];
    kn[VOX_SOFT_K] = v->c.ex[6];
    kn[VOX_CLOSE_K] = v->c.ex[7];
    vox_chunk(vox_sync(v), pl->vox, kn, v->c.freq);
}
static __attribute__((noinline)) void eng_chunk(const synth_plan_t *pl, voice_t *v, const uint8_t *kb, int moved)
{
    cfg_t *c = &v->c;
    if (v->engine == EG_FRAMES) {                /* (its knobs are the fork's three arguments and its coefficients are
                                                  * wt_prep's own, docs/superpowers/plans/2026-11-23-frames-engine-6.md:
                                                  * not the eight below) */
        fr_chunk(pl, v, kb, moved);
        return;
    }
    if (moved && kb && eg_meng(v->engine)) {     /* the engines' knobs (their _run): the Engine page, the second page, the
                                                  * pitch in semitones */
        if (moved & MV_KB)
            for (int i = 0; i < 8; i++)
                c->ex[i] = (float)kb[i];
        c->ex[8] = v->pitch_cur + c->pitch_off * 0.01f;
    }
#ifdef PLAT_HOST
    if (synth_spike && v->engine == EG_HYBRID) {  /* the host's engine spikes: the control rate, once a chunk */
        spike_sync(v);
        synth_spike->chunk(v->own->x, c->e, &c->ex[4], c->freq, SY_CHUNK);
        return;
    }
#endif
    switch (v->engine) {
    case EG_PM: pm_chunk(v, moved); break;
    case EG_PULSE: if (moved) pulse_chunk(v, moved); break;
    case EG_LOFI: if (moved) lf_chunk(v); break;
    case EG_H1:                                  /* its track's clocks, which run on, and the tempo */
        if (kb) {
            for (int i = 0; i < H1_NCLK; i++)
                c->ex[9 + i] = pl->t[v->trk].h1clk[i];
            c->ex[13] = pl->bpm;
        }
        break;
    case EG_VOX: vx_chunk(pl, v); break;
    default: break;
    }
}
static void eng_run(voice_t *v, float *xl, int m, const core_own_t *co, const hyb_tab_t *tab)
{
    meng_run(v, xl, m, co, tab);                 /* (every voice engine is a new engine: voice_begin admits only
                                                  * an eg_synth one, and eg_synth is eg_meng's set, lineup_test;
                                                  * for any other number meng_run plays nothing. No test here:
                                                  * eng_run is inlined twice into the RAM code) */
}

#if XY_BENCH
/* the hardware profiler's two frames rows (dsp/bench.h; bench.c asks, and that translation unit does not include
 * frames.h). The tables are synth_wt's, latched by wt_prep as a voice's are: a bench program calls res_base(). The wavetable kernel as eng_chunk and eng_run
 * drive it — wt_prep and wt_chunk at each SY_CHUNK boundary, wt_run over the samples after them — on the fork's
 * manifest-base sound (table 0, scan 40, bend 0) at 440 Hz, the bench's note:
 *   still        X1 0 (no scan envelope) and E4 0 (no ripple): the phase and the read alone, the scan where the knob puts
 *                it, the least a frames voice can cost.
 *   scan+ripple  X1 127, X2 64, X4 0 (the scan rising, a fifth of a frame a chunk, so all four chunks of a run ramp
 *                and the scan moves in every sample) with E4 111, the note's own ripple rate (wt_prep's
 *                ex[5]: 0.9946 of the note's frequency).
 * The moving row's envelope is reset at the END of each run (o[7] = 0, o[8] = 1: two stores a run, inside the figure),
 * which is what keeps the whole timed batch moving: a reset once a batch would let the rise settle at its top within
 * the first runs (65 of them on the unit, 1,921 on the host), and every run after it would be snapped to the still scan
 * by wt_chunk (o[12] 0) and charged for that instead. bench_prep cannot reach this file's state, so the block is re-made
 * cold whenever the row changes (a note's first chunk: o[6] and o[11] -1 to snap, ex[13] / ex[14] unmade for wt_sub). */
static wt_t bench_wt;
static float bench_ex[16];                     /* (the row's cfg_t.ex: wt_prep's ex[0..9], wt_sub's ex[10..14]) */
static float bench_xl[SY_CHUNK];               /* (a chunk's samples: the caller's b_out is bench.c's own) */
static int bench_wt_row = -1;

float synth_bench_frames(int moving)
{
    static const float ek[4] = {0.0f, 0.0f, 0.0f, 0.0f};    /* (E1: wt_prep reads ek[0], the table's byte) */
    static const float x_move[4] = {127.0f, 64.0f, 0.0f, 0.0f};   /* (X1 depth, X2 attack, X3 decay, X4 up) */
    float e[4], s = 0.0f;
    int i = 0, m;
    e[0] = 0.0f;                               /* E1 table 0 */
    e[1] = 40.0f / 127.0f;                     /* E2 the scan, the manifest's base */
    e[2] = 0.0f;                               /* E3 bend */
    e[3] = moving ? 111.0f / 127.0f : 0.0f;    /* E4 the ripple: 111 is the note's own rate */
    if (bench_wt_row != moving) {              /* (a cold block for this row: the other row's state must not carry) */
        unsigned k;
        for (k = 0; k < (unsigned)(sizeof bench_wt / 4u); k++)
            ((uint32_t *)&bench_wt)[k] = 0u;
        for (k = 0; k < (unsigned)(sizeof bench_ex / 4u); k++)
            ((uint32_t *)bench_ex)[k] = 0u;
        bench_wt.o[6] = bench_wt.o[11] = -1.0f;
        bench_ex[13] = bench_ex[14] = -1.0f;   /* (the Sub page's two keys, unmade: wt_sub makes them) */
        wt_sub(bench_ex, moving ? x_move : ek);   /* (the still row's X bytes are all 0) */
        bench_wt_row = moving;
    }
    while (i < BENCH_N) {
        m = BENCH_N - i < SY_CHUNK ? BENCH_N - i : SY_CHUNK;
        wt_prep(&bench_wt, synth_wt, e, ek, bench_ex, 440.0f);
        wt_chunk(&bench_wt, e, bench_ex);
        wt_run(&bench_wt, bench_ex, bench_xl, m);
        s = bench_xl[m - 1];
        i += m;
    }
    if (moving) {                              /* (the next run climbs from the bottom: see above) */
        bench_wt.o[7] = 0.0f;
        bench_wt.o[8] = 1.0f;
    }
    return s;
}
#endif

/* ------------------------------------------------------------ the voice --- */
static inline int v_sounding(const voice_t *v) { return v->amp.stage != ENV_OFF || v->steal_phase != 0; }

/* sets of voices: a bit each, voice 0 the top one, so that a count of leading zeros finds the lowest-numbered voice */
#define VBIT(i) (0x80000000u >> (i))
_Static_assert(NVOICE < 32, "a set of voices leaves a bit clear, so its complement is never empty");
SY_INLINE int first_voice(uint32_t set) { return __builtin_clz(set); }   /* (set: not empty) */
#define EACH_VOICE(i, set) for (uint32_t set_ = (set); set_ && ((i) = first_voice(set_), 1); set_ &= ~VBIT(i))
static uint32_t voices_sounding(const synth_t *s)   /* the set, from the voices themselves */
{
    uint32_t set = 0, bit = VBIT(0);
    for (int i = 0; i < NVOICE; i++, bit >>= 1)
        if (v_sounding(&s->v[i]))
            set |= bit;
    return set;
}
/* the voices that sound (v_sounding), as the first core knows them between two stretches' renders. A render only ends
 * voices, on either core, and tells nobody: synth_stretch_end makes the set again from the voices once both cores are
 * done. From there to the next render only voice_take starts a voice and synth_cut ends them, each with its bits, all in
 * the audio interrupt on the first core. So: the first core's alone, and not while voices render. One voice's own state
 * is asked of the voice. The host compares the set with the voices at every use */
static inline uint32_t sounding(const synth_t *s)
{
#ifdef PLAT_HOST
    if (s->vsnd != voices_sounding(s)) {
        fprintf(stderr, "synth: the set of sounding voices is %08x, the voices say %08x\n", (unsigned)s->vsnd,
                (unsigned)voices_sounding(s));
        abort();
    }
#endif
    return s->vsnd;
}
void synth_stretch_end(synth_t *s) { s->vsnd = voices_sounding(s); }
/* the tail pool (tail.h) */
static inline int tail_on(const tail_t *z) { return z->engine != 0; }
static float tail_lvl(const tail_t *z)            /* (its engine's own) */
{
    return z->engine == EG_PULSE ? z->pul.lvl : z->engine == EG_VOX ? z->vox.lvl : z->hyb.lvl;
}
static float tail_level(const tail_t *z) { return tail_lvl(z) * z->shown; }   /* (as a voice's amp.level) */
static void tail_sweep(synth_t *s);
static void tail_end(tail_t *z);
static int tail_quiet(const synth_t *s, float below);
/* an item of the cores' queue (synth.h NITEM): a voice, or past them a slot */
static inline int item_sounding(const synth_t *s, int i) { return i < NVOICE ? v_sounding(&s->v[i]) : tail_on(&s->tail[i - NVOICE]); }
static inline int item_engine(const synth_t *s, int i) { return i < NVOICE ? s->v[i].engine : s->tail[i - NVOICE].engine; }
/* those of them a new note may take: below the guard's cap */
static uint32_t takeable(const synth_t *s) { return sounding(s) & ~(0xFFFFFFFFu >> s->max_voices); }

SY_INLINE float porta_ms(int glide_ms, int porta) { return glide_ms > 0 ? (float)glide_ms : (float)(porta * porta) * 0.125f; }   /* 0 .. 2 s */

/* whether the pulse's X3 (the ring) or X4 (the saw) can sound in a note: its knob is up, or a mod envelope with a positive
 * amount can raise it mid-note (a target's range is 16 or more, so any amount does). Priced once at the note's start (S17).
 * The page's hi is asked for only under an engine lock: the track's own engine may give the knob no travel */
static int pulse_open(const synth_t *s, int trk, int p)
{
    const uint8_t *par = s->pl.par[trk];
    if (par[TP_ENGINE] != EG_PULSE && !tp_info_par(p, par)->hi)
        return 0;
    if (P(&s->pl, trk, p))
        return 1;
    for (int k = 0; k < 2; k++) {
        const int tg = P(&s->pl, trk, TP_ME(k, ME_TGT));
        if (tg && P(&s->pl, trk, TP_ME(k, ME_AMT)) > 64 && menv_target_par(tg - 1) == p && menv_target_ok(par, tg - 1))
            return 1;
    }
    return 0;
}
static int pulse_cost_of(const synth_t *s, int trk)   /* a new note's cost on this track, 0 unless it plays the pulse */
{
    int x1;
    if (P(&s->pl, trk, TP_ENGINE) != EG_PULSE)
        return 0;
    x1 = P(&s->pl, trk, TP_X1);
    return pulse_voice_cost(P(&s->pl, trk, TP_E3), x1, P(&s->pl, trk, TP_X2), x1 && pulse_open(s, trk, TP_X3),
                            pulse_open(s, trk, TP_X4));
}
/* the voice's own set-up for a note: its state alone. The request's bookkeeping -- the age (s->counter), the track's
 * last_pitch, the pulse's price (pcost), the engine asked for (eng) -- is its caller's: voice_take's free branch at the
 * note, the steal's request (pend_*) with voice_steal at the fade's end, so a render writes no synth or track state
 * through it. from: the glide's start (the track's last_pitch at the request) */
static void voice_begin(const synth_plan_t *pl, voice_t *v, int eng, int note, int vel, int glide_ms, uint32_t tag, int held,
                        float from)
{
    v->cq_ok = 0;
    v->rt = 0;                                   /* (a start, not a restart: its own attack) */
    const trk_plan_t *tp = &pl->t[v->trk];
    float ms = porta_ms(glide_ms, P(pl, v->trk, TP_PORTA));
    int cold;
    if (!eg_synth(eng))
        eng = EG_HYBRID;                         /* (a number this firmware does not offer: the default sound) */
    v->cost_m = tp->cost_m;                      /* (the split's guess: what the track's voices take) */
    v->fresh_m = -1.0f;                          /* (this note's first full render is priced once, fresh_m) */
    cold = eng != v->engine || !v_sounding(v);   /* the arm of the predicate: eng_init runs (the fork's, :1567) */
    if (cold) {
        v->engine = (uint8_t)eng;
        eng_init(v);
    }
    v->note = (uint8_t)note;
    v->tag = tag;
    v->vel = (float)vel * (1.0f / 127.0f);
    v->held = (uint8_t)held;
    v->pitch = (float)note;
    /* (a poly note glides from the track's last one; carry's attack starts at its own pitch: only a carried voice
     * glides). from is the caller's: the track's last_pitch at the request (a steal's pend_from), so a render reads
     * no track state a render or a note writes, and two cores may render one track's voices */
    v->pitch_cur = (ms > 0.5f && from > 0.0f && P(pl, v->trk, TP_VMODE) != VM_CARRY) ? from : v->pitch;
    v->glide_k = ms > 0.5f ? sy_coef((float)SY_CHUNK * 1000.0f / (ms * SY_SR)) : 1.0f;
    v->fhz = 0.0f;                               /* (the filter is made for this note: the samples before it are not
                                                  * the last occupant's, and MOD VIEW asks for them by it) */
    v->amp.stage = ENV_ATTACK;
    v->flt.stage = ENV_ATTACK;
    v->me[0].stage = v->me[1].stage = ENV_ATTACK;   /* (the mod envelopes from zero: a new note, a steal's, retrig's second voice) */
    v->me[0].level = v->me[1].level = 0.0f;
    v->me_mv = 0;
    v->me_was[0] = v->me_was[1] = 0xFF;
    v->tsec = 0.0f;
    if (eg_meng(v->engine)) {
        if (v->engine == EG_FRAMES)              /* (o[3] stays the boolean every engine reads: frames' case is its own) */
            v->own->wt_note_case = cold ? WT_NOTE_COLD : WT_NOTE_STEAL;
        meng_put(v, note, vel, 0);
    }
    v->fresh = 1;
}

static int track_voices(const synth_t *s, int trk)
{
    int i, n = 0;
    EACH_VOICE(i, takeable(s))
        n += s->v[i].trk == trk;
    return n;
}

#ifdef PLAT_HOST
int synth_host_voice_engine(const synth_t *s, int vi)
{
    return vi >= 0 && vi < NVOICE && v_sounding(&s->v[vi]) ? s->v[vi].engine : -1;
}
int synth_host_voice_trk(const synth_t *s, int vi)
{
    return vi >= 0 && vi < NVOICE && v_sounding(&s->v[vi]) ? s->v[vi].trk : -1;
}
float *synth_host_bus(synth_t *s, int core, int side)
{
    return s->bus[core != 0][side != 0];
}
/* the fault hooks (synth.h): a voice's filter state NaN, or its dry gains x 2^20 until its next note or a cut */
HOST_INSTR static uint8_t host_blown[NVOICE];
HOST_INSTR static int8_t host_steal_from[NVOICE]; /* (a steal's old track, at the request: synth_host_steal_from) */
HOST_INSTR int synth_host_poison_core = -1, synth_host_poison_trk = -1;
int synth_host_steal_from(const synth_t *s, int vi)
{
    if (vi < 0 || vi >= NVOICE || s->v[vi].steal_phase != 1 || host_steal_from[vi] == (int8_t)s->v[vi].trk)
        return -1;
    return host_steal_from[vi];
}
HOST_INSTR static int host_poison_vi = -1;       /* (the poisoned voice until a core renders it: host_poison_at) */
void synth_host_poison(synth_t *s, int vi)
{
    int i;
    if (vi < 0 || vi >= NVOICE)
        return;
    for (i = 0; i < 4; i++)
        s->v[vi].f[i] = __builtin_nanf("");
    host_poison_vi = vi;
    synth_host_poison_core = -1;
}
void synth_host_blow(synth_t *s, int vi)
{
    (void)s;
    if (vi >= 0 && vi < NVOICE)
        host_blown[vi] = 1;
}
int synth_host_voice_grp(const synth_t *s, int vi)
{
    return vi >= 0 && vi < NVOICE ? s->grp[vi] : 0;
}
int synth_host_voice_last_trk(const synth_t *s, int vi)
{
    return vi >= 0 && vi < NVOICE ? s->v[vi].trk : -1;
}
int synth_host_voice_pos(const synth_t *s, int vi)
{
    return vi >= 0 && vi < NVOICE ? s->v[vi].pos : -1;
}
int synth_host_bus_trk(const synth_t *s, int core)
{
    return s->bus_trk[core != 0];
}
float synth_host_voice_amp(const synth_t *s, int vi)
{
    return vi >= 0 && vi < NVOICE && v_sounding(&s->v[vi]) ? s->v[vi].amp.level : 0.0f;
}
/* the cutoff of track trk's newest sounding voice in the knob's units, envelope included, as the voice has it (MOD VIEW's
 * check reads it beside the curve: a second count of an envelope would differ); -1 none */
float synth_host_voice_cut(const synth_t *s, int trk)
{
    const voice_t *b = 0;
    for (int i = 0; i < NVOICE; i++)
        if (s->v[i].trk == trk && v_sounding(&s->v[i]) && s->v[i].fhz > 0.0f && (!b || s->v[i].age > b->age))
            b = &s->v[i];
    return b ? fm_clampf((b->fco + b->flv * b->ffe) * (127.0f / 8.64385619f), 0.0f, 127.0f) : -1.0f;
}
float synth_host_voice_flt(const synth_t *s, int vi)
{
    return vi >= 0 && vi < NVOICE && v_sounding(&s->v[vi]) ? s->v[vi].flt.level : 0.0f;
}
/* a voice's steal state and what a retrig test reads of it (any voice, sounding or not) */
int synth_host_voice_phase(const synth_t *s, int vi) { return vi >= 0 && vi < NVOICE ? s->v[vi].steal_phase : -1; }
int synth_host_voice_pcost(const synth_t *s, int vi) { return vi >= 0 && vi < NVOICE ? s->v[vi].pcost : -1; }
float synth_host_voice_sg(const synth_t *s, int vi) { return vi >= 0 && vi < NVOICE ? s->v[vi].steal_gain : -1.0f; }
int synth_host_lift(const synth_t *s) { return s->pl.lift; }
int synth_host_voice_fast(const synth_t *s, int vi) { return vi >= 0 && vi < NVOICE ? s->v[vi].fast : -1; }
int synth_host_voice_fstage(const synth_t *s, int vi) { return vi >= 0 && vi < NVOICE ? s->v[vi].flt.stage : -1; }
float synth_host_voice_pitch_cur(const synth_t *s, int vi) { return vi >= 0 && vi < NVOICE ? s->v[vi].pitch_cur : -1.0f; }
uint32_t synth_host_voice_tag(const synth_t *s, int vi) { return vi >= 0 && vi < NVOICE ? s->v[vi].tag : 0; }
uint32_t synth_host_voice_age(const synth_t *s, int vi) { return vi >= 0 && vi < NVOICE ? s->v[vi].age : 0; }
int synth_host_voice_astage(const synth_t *s, int vi)
{
    return vi >= 0 && vi < NVOICE && v_sounding(&s->v[vi]) ? s->v[vi].amp.stage : -1;
}
int synth_host_mono_voice(const synth_t *s, int trk) { return s->tc[trk].mono_voice; }
float synth_host_last_pitch(const synth_t *s, int trk) { return s->tc[trk].last_pitch; }
float synth_host_lscale(const synth_t *s, int trk) { return s->tc[trk].lscale; }
int synth_host_pulse_cost(const synth_t *s, int trk) { return pulse_cost_of(s, trk); }   /* (landing 6b: S17's test) */
int synth_host_voice_me(const synth_t *s, int vi, int k, float *level)
{
    if (vi < 0 || vi >= NVOICE || k < 0 || k > 1)
        return -1;
    *level = s->v[vi].me[k].level;
    return s->v[vi].me[k].stage;
}
int synth_host_vox_notes(const synth_t *s, int vi, int n[3])
{
    int k;
    if (vi < 0 || vi >= NVOICE || s->v[vi].engine != EG_VOX) {
        for (k = 0; k < 3; k++)
            n[k] = 0;
        return -1;
    }
    for (k = 0; k < 3; k++)
        n[k] = vox_kind_n[vi][k];
    return vox_kind_last[vi];
}
int synth_host_track_me(const synth_t *s, int trk, int k, float *amt, int *lo, int *hi, float *c0, float *c2, unsigned *gen)
{
    const trk_plan_t *tp = &s->pl.t[trk];
    *amt = tp->me_amt[k];
    *lo = tp->me_lo[k];
    *hi = tp->me_hi[k];
    *c0 = tp->me_c[k][0];
    *c2 = tp->me_c[k][2];
    *gen = tp->cq_gen;
    return tp->me_p[k];
}
float synth_host_voice_cfg(const synth_t *s, int vi, int what)
{
    const cfg_t *c;
    if (vi < 0 || vi >= NVOICE)
        return -1.0f;
    c = &s->v[vi].c;
    switch (what) {
    case SHC_CUT_OCT: return c->cut_oct;
    case SHC_PITCH_OFF: return c->pitch_off;
    case SHC_E0: case SHC_E1: case SHC_E2: case SHC_E3: return c->e[what - SHC_E0];
    case SHC_FENV_OCT: return c->fenv_oct;
    case SHC_KRES: return c->kres;
    case SHC_HPK: return c->hpk;
    default: return -1.0f;
    }
}
HOST_INSTR int synth_host_saw_blep;              /* (render_par --saw-blep: the pad's saw band-limited, spec §7.2) */
HOST_INSTR int synth_host_key_pan = -1;          /* (render_par --key-pan: the key pan a rung's voice had; -1 is off) */
/* the note a sounding voice plays, else -1 (a fixture's identity check) */
int synth_host_voice_note(const synth_t *s, int vi)
{
    return vi >= 0 && vi < NVOICE && v_sounding(&s->v[vi]) ? s->v[vi].note : -1;
}
/* a slot of the tail pool: its note (-1 free), its level in the voices' measure, whether it is being ended */
static const tail_t *host_tail(const synth_t *s, int i) { return i >= 0 && i < TAIL_N && tail_on(&s->tail[i]) ? &s->tail[i] : 0; }
int synth_host_tail_note(const synth_t *s, int i) { return host_tail(s, i) ? s->tail[i].note : -1; }
float synth_host_tail_level(const synth_t *s, int i) { return host_tail(s, i) ? tail_level(&s->tail[i]) : 0.0f; }
int synth_host_tail_ending(const synth_t *s, int i) { return host_tail(s, i) && s->tail[i].fade; }
/* the velocity a sounding voice plays at, 0..1 (v->vel), else -1: a carried voice keeps the one it was struck with */
float synth_host_voice_vel(const synth_t *s, int vi)
{
    return vi >= 0 && vi < NVOICE && v_sounding(&s->v[vi]) ? s->v[vi].vel : -1.0f;
}
/* track_voices over all NVOICE: the voices whose trk is this one and still sounding, whatever max_voices says. During
 * a steal's fade the new track already owns the voice (voice_take sets trk before the fade ends), so a caller must
 * let fades finish before reading it as audibility */
int synth_host_track_owned(const synth_t *s, int trk)
{
    int i, n = 0;
    for (i = 0; i < NVOICE; i++)
        n += s->v[i].trk == trk && v_sounding(&s->v[i]);
    return n;
}
/* the load model's view of a track's bus: the lead voice synth_prepare chose (-1 none) and the kit's hold in frames */
int synth_host_bus_state(const synth_t *s, int trk, int *lead)
{
    const trk_sink_t *tk;
    if (trk < 0 || trk >= NTRK) {
        *lead = -1;
        return 0;
    }
    tk = &s->tk[trk];
    *lead = s->lead[trk];
    return tk->kit_hold;
}
/* the measured cost load_add reads (only timed rendering fills it otherwise), so a fixture can seed the prediction */
void synth_host_track_cost(synth_t *s, int trk, float cost)
{
    if (trk >= 0 && trk < NTRK)
        s->pl.t[trk].cost_m = cost;
}
void synth_host_set_post_m(synth_t *s, int trk, float x)
{
    if (trk >= 0 && trk < NTRK)
        s->pl.t[trk].post_m = x;
}
float synth_host_fresh_m(const synth_t *s, int trk)
{
    return trk >= 0 && trk < NTRK ? s->pl.t[trk].fresh_m : 0.0f;
}
void synth_host_set_voice_fresh_m(synth_t *s, int vi, float x)
{
    if (vi >= 0 && vi < NVOICE)
        s->v[vi].fresh_m = x;
}
void synth_host_set_fresh_m(synth_t *s, int trk, float x)
{
    if (trk >= 0 && trk < NTRK)
        s->pl.t[trk].fresh_m = x;
}
float synth_host_track_cost_m(const synth_t *s, int trk)
{
    return trk >= 0 && trk < NTRK ? s->pl.t[trk].cost_m : 0.0f;
}
void synth_host_set_cost(synth_t *s, int vi, float x)
{
    if (vi >= 0 && vi < NVOICE)
        s->v[vi].cost_m = x;
}
#endif

/* the load check at a note's start (the FM-1's: there each track knows its voices' measured time): a free voice
 * adds the track's cost to this block's predicted load, scaled by LOAD_SHARE (the two cores share the voices); one
 * that would take it past LOAD_ADMIT % takes the quietest release tail instead (find_voice). The overload guard
 * (engine.c) only sees a block once it has overrun: a chord change's new voices could. 80, not 92: the block a chord
 * lands in also carries its sequencing and note starts (~10 %), and the FM-1 drops out a little under 100 %.
 * (local fork) With fm1-base's output ring keeping a spare block (audio_ring), the line is a margin under the ring's
 * budget (100 %): LOAD_ADMIT_RING, so a burst meets a release tail before the ring's spare is spent. It was 90; the
 * unit round of 2026-12-17 (rainysunday, the start price and the trim on) found 90 and 85 two blocks over running and
 * 80 one at most, so the ring's line is the no-ring 80: its spare is the margin, not room to admit more. The numbers and Part 3's switches are synth.h's (the host tests read them). */
void synth_load_hint(synth_t *s, uint32_t pct, int slack)
{
    s->load_pred = (float)pct;
    s->load_slack = (uint8_t)(slack != 0);
}
SY_INLINE float load_add(const synth_t *s, int trk)
{
    const trk_plan_t *tp = &s->pl.t[trk];
    const float c = !LOAD_PRICE_START || tp->cost_m > tp->fresh_m ? tp->cost_m : tp->fresh_m;
    return c * (100.0f / 544.0f) * LOAD_SHARE; /* (ticks a frame; 544 a frame's budget) */
}
/* a voice for a new note, in this order: a free one (unless the predicted load says take a release instead); the
 * quietest releasing voice (a tail nobody holds: never a held note cut for the load, and never the share's business);
 * the asking track's own oldest sounding voice, when the track already holds NVOICE_TRK of them; then the oldest
 * sounding voice of all. A stolen voice fades first (6 ms at most: STEAL_RATE). The last case (every candidate
 * already fading for a pending note) overwrites one's pending note: it is rare with sixteen and it is not a queue. */
/* the pulse's cap: a pulse note that would take the pulse's sounding voices past PULSE_BUDGET takes one of them
 * instead, the quietest in release, else the asking track's oldest, else the oldest of all, else (every one fading for
 * a note: a chord struck again in its tails) the oldest pending pulse note gives way; -1: within the budget. A voice
 * fading for a pending note counts as that note, the one it becomes */
static __attribute__((noinline)) int pulse_give(const synth_t *s, int trk)   /* past the budget: the voice that gives way */
{
    int i, rel = -1, own = -1, any = -1, pend = -1;
    float quiet = 1e9f;
    uint32_t oo = 0xFFFFFFFFu, oa = 0xFFFFFFFFu, op = 0xFFFFFFFFu;
    EACH_VOICE(i, takeable(s)) {
        const voice_t *v = &s->v[i];
        if (!(v->steal_phase == 1 ? pulse_cost_of(s, v->trk) : v->pcost))
            continue;
        if (v->steal_phase == 1 && v->age < op)
            op = v->age, pend = i;
        if (v->steal_phase)
            continue;
        if (v->amp.stage == ENV_RELEASE && v->amp.level < quiet)
            quiet = v->amp.level, rel = i;
        if (v->trk == trk && v->age < oo)
            oo = v->age, own = i;
        if (v->age < oa)
            oa = v->age, any = i;
    }
    return rel >= 0 ? rel : own >= 0 ? own : any >= 0 ? any : pend;
}
static int pulse_over(const synth_t *s, int trk, int need)   /* need: the new note's price, not 0 */
{
    int i;
    EACH_VOICE(i, takeable(s))
        need += s->v[i].steal_phase == 1 ? pulse_cost_of(s, s->v[i].trk) : s->v[i].pcost;
    return need <= PULSE_BUDGET ? -1 : pulse_give(s, trk);
}
/* the load check: a free voice for this note takes the block past the line */
SY_INLINE int load_over(const synth_t *s, float add)
{
    return add > 0.0f && s->load_pred > 0.0f && s->load_pred + add > (s->load_slack ? LOAD_ADMIT_RING : LOAD_ADMIT);
}
/* the quietest release tail of set (-1: none), one fading already aside */
static int quiet_tail(const synth_t *s, uint32_t set)
{
    int i, best = -1;
    float quiet = 1e9f;
    EACH_VOICE(i, set)
        if (s->v[i].amp.stage == ENV_RELEASE && s->v[i].steal_phase == 0 && s->v[i].amp.level < quiet) {
            quiet = s->v[i].amp.level;
            best = i;
        }
    return best;
}
/* no free voice (free -1), or one the load check would rather not take: a voice that sounds, or the free one after all */
static __attribute__((noinline)) int find_taken(synth_t *s, int trk, int count, int free)
{
    const uint32_t set = takeable(s);
    int i, best = -1, rel = quiet_tail(s, set);
    uint32_t oldest = 0xFFFFFFFFu;
    if (free >= 0 && (i = tail_quiet(s, rel >= 0 ? s->v[rel].amp.level : 1e9f)) >= 0) {   /* (over the line, and the
                                                  * quietest tail is in the pool: it ends there, and the note takes the
                                                  * free voice) */
        tail_end(&s->tail[i]);
        synth_load_steals += (uint32_t)count;
        s->load_pred += load_add(s, trk) * 0.5f; /* (a tail gives back about half a voice) */
        return free;
    }
    if (free >= 0 && rel < 0) {                  /* (over the line, and no tail can make room: a held note is never cut for
                                                  * the load. The share below is unreachable while a free voice exists) */
        s->load_pred += load_add(s, trk);
        return free;
    }
    if (rel >= 0) {
        synth_load_steals += (uint32_t)(free >= 0) & (uint32_t)count;
        return rel;
    }
    if (track_voices(s, trk) >= NVOICE_TRK) {    /* (the share: contention only, and never a silent victim) */
        EACH_VOICE(i, set)
            if (s->v[i].trk == trk && s->v[i].steal_phase == 0 && s->v[i].age < oldest) {
                oldest = s->v[i].age;
                best = i;
            }
        if (best >= 0)
            return best;
    }
    EACH_VOICE(i, set)
        if (s->v[i].steal_phase == 0 && s->v[i].age < oldest) {
            oldest = s->v[i].age;
            best = i;
        }
    if (best >= 0)
        return best;
    EACH_VOICE(i, set)                           /* (all fading: overwrite the oldest pending note) */
        if (s->v[i].age < oldest) {
            oldest = s->v[i].age;
            best = i;
        }
    return best >= 0 ? best : 0;
}
/* cost: the note's price (pulse_cost_of). count 0: a steal of a release tail is not counted */
static int find_voice(synth_t *s, int trk, int count, int cost)
{
    int i;
    tail_sweep(s);                               /* (what was released since the last stretch, out of the way) */
    if (cost && (i = pulse_over(s, trk, cost)) >= 0)   /* (the pulse's cap, before a free voice) */
        return i;
    i = first_voice(~sounding(s));               /* (the lowest free voice) */
    if (i < s->max_voices) {
        const float add = load_add(s, trk);
        if (load_over(s, add))
            return find_taken(s, trk, count, i);
        s->load_pred += add;
        return i;
    }
    return find_taken(s, trk, count, -1);
}

/* the guard's tail trim (Part 3, spec 7.3: engine_load calls it on an over-budget block with no block ahead, with the
 * output ring from the second in a row): end the quietest release tail, at most one a block. A held note is never cut
 * for the load, and a voice already fading for a pending note or a trim is not offered. The fade is retrig's 4 ms
 * (RT_RATE): a block is 5.8 ms, so the voice is gone inside the next one; a tail is the quietest sounding, and retrig
 * and the panic fade at that rate already.
 * Every voice is offered, not only those under the guard's cap (a tail above it still renders). Counted on its own
 * (synth_load_trims). 1 trimmed, 0 none (no eligible tail: every voice held, already fading or not releasing) */
int synth_trim_tail(synth_t *s)
{
    int i, best = -1;
    float quiet = 1e9f;
    if (!LOAD_TRIM)
        return 0;
    EACH_VOICE(i, sounding(s)) {
        const voice_t *v = &s->v[i];
        if (v->amp.stage == ENV_RELEASE && v->steal_phase == 0 && !v->held && !v->c.amp_gate &&
            v->amp.level < quiet) {                  /* (a gate engine's amp level is its gate's timer, not what is
                                                  * heard: lofi's STEP sounds full through it, so it is not a tail) */
            quiet = v->amp.level;
            best = i;
        }
    }
    if ((i = tail_quiet(s, quiet)) >= 0) {       /* (or a slot's) */
        tail_end(&s->tail[i]);
        synth_load_trims++;
        return 1;
    }
    if (best < 0)
        return 0;
    s->v[best].held = 0;
    s->v[best].pend_held = 0;
    s->v[best].fast = 1;
    s->v[best].steal_phase = 3;                  /* (the 4 ms RT_RATE ramp: voice_subblock ends it free at <= 1e-6) */
    synth_load_trims++;
    return 1;
}

static void voice_chunk(const synth_plan_t *pl, voice_t *v);
static void voice_config_now(const synth_plan_t *pl, voice_t *v) /* a voice started mid-chunk: its parameters now */
{
    v->ck = (uint8_t)(v->ck - 1);                /* voice_chunk takes the slot the boundary read */
    v->nchunk = (uint8_t)(v->nchunk - 1);
    voice_chunk(pl, v);
}

static void me_release(voice_t *v)              /* the mod envelopes of a voice that is fading out for a pending note */
{
    for (int k = 0; k < 2; k++)
        if (v->me[k].stage != ENV_OFF)
            v->me[k].stage = ENV_RELEASE;
}
/* (h1) INK's stroke: h1 keeps one ink_last for the instrument, where the next cold note's slide starts, and writes it
 * where a MIDI note arrives (inst_ink.c:21, :44). Here the track keeps the word, because a render may not write the
 * plan (the data-centric render's contract), and a note's request captures it into the voice the note will start and
 * advances it to that note -- in note order, as h1's arrivals are. The voice hands its capture to the kernel's seed
 * (h1_sync); ink_note reads it for a cold note and writes no track value. Only an instrument whose stroke is h1's
 * file-scope start (last_init: INK) has one; every other track's word stays 0. The track stamps the word with the X1 it
 * was set for, and a note whose instrument does not own the stamp resets it here first: the dispatch can come before
 * the prepare that sees an X1 change, and then the previous instrument's word (0, for any but INK) would sit under the
 * first note of the new one and slide it from pitch 0. */
static void h1_stroke(synth_t *s, int trk, voice_t *v, int note)
{
    const int inst = h1_clamp_inst(P(&s->pl, trk, TP_X1));
    const h1_inst_t *in = H1_INST[inst];
    trk_ctl_t *tc = &s->tc[trk];
    if (!in->last_init)                              /* (only an instrument whose stroke is h1's has a word) */
        return;
    if (tc->h1last_inst != inst) {                   /* (the instrument changed since the word was stamped) */
        tc->h1_last = in->last_init[0];
        tc->h1last_inst = (uint8_t)inst;
    }
    v->h1_last = tc->h1_last;
    tc->h1_last = (float)note;
}
static inline void h1_note_stroke(synth_t *s, int trk, voice_t *v, int note)
{
    if (P(&s->pl, trk, TP_ENGINE) == EG_H1)
        h1_stroke(s, trk, v, note);
}

/* VOX's legato hook, the voice path's pitch changes without a restart (a held legato change, the release back to a
 * key still held, carry's retune): its o[1] and o[2], marked legato in o[0] = 2 and belonging to a sounding voice in
 * o[3] (so a later re-strike's meng_note keeps the cold-start rule from mistaking it for a waiting fresh note), unless
 * a fresh or re-strike note is still waiting (o[0] = 1), which keeps both o[0] and o[3] with the new note and velocity.
 * VOX's alone, as h1_note_stroke is h1's */
static void vox_legato(voice_t *v, int note, int vel)
{
    if (v->engine != EG_VOX)
        return;
    v->o[1] = (float)note;
    v->o[2] = (float)vel;
    if (v->o[0] < 0.5f) {
        v->o[0] = 2.0f;
        v->o[3] = 1.0f;
    }
}

/* the note a voice starts once its fade has ended */
static void pend_put(voice_t *v, int note, int vel, int glide_ms, uint32_t tag)
{
    v->pend_note = (uint8_t)note;
    v->pend_vel = (uint8_t)vel;
    v->pend_tag = tag;
    v->pend_glide = (int16_t)(glide_ms > 32767 ? 32767 : glide_ms);
    v->pend_held = 1;
}
/* a note on a voice that sounds: the old note fades out, then this one starts (voice_steal) */
static __attribute__((noinline)) void voice_request(synth_t *s, voice_t *v, int trk, int cost, int note, int vel,
                                                    int glide_ms, uint32_t tag)
{
    pend_put(v, note, vel, glide_ms, tag);
#ifdef PLAT_HOST
    host_steal_from[v - s->v] = (int8_t)v->trk;  /* (synth_host_steal_from: the track the fade leaves) */
#endif
    if (amp_heard(&s->pl, v))
        v->fast = STEAL_HEARD;                   /* (read on the track the tail plays through: before trk moves) */
    v->trk = (uint8_t)trk;                       /* the track's from now: its note off finds it */
    v->pend_from = s->tc[trk].last_pitch;        /* (its glide's start, at the request: voice_begin's in the render) */
    v->pend_pcost = (uint16_t)cost;              /* (synth_prepare prices it again each stretch) */
    h1_note_stroke(s, trk, v, note);             /* (the capture waits in v->h1_last for voice_steal's voice_begin) */
    v->steal_phase = 1;
    me_release(v);
    v->age = s->counter++;
}
/* cost: the note's price (pulse_cost_of) */
static void voice_take(synth_t *s, int vi, int trk, int cost, int note, int vel, int glide_ms, uint32_t tag)
{
    voice_t *v = &s->v[vi];
    trk_ctl_t *tc = &s->tc[trk];
    int i, eng;
    float from;
    v->fresh_m = 0.0f;                           /* (the old note's pending value neither folds nor measures in a fade) */
    v->fast = 0;                                 /* (a retrig fade's flag is not inherited: a steal sets its own) */
    v->taken = 0;                                /* (nor an earlier chord's carry mark: synth_note_on sets carry's own) */
    if (v_sounding(v)) {
        voice_request(s, v, trk, cost, note, vel, glide_ms, tag);
        return;
    }
    v->trk = (uint8_t)trk;
    v->steal_gain = 1.0f;
    v->steal_phase = 0;
    v->amp.level = v->flt.level = 0.0f;
    for (i = 0; i < 4; i++)
        v->f[i] = 0.0f;
    for (i = 0; i < 8; i++)
        v->cz[i] = 0.0f;
    v->hp[0] = v->hp[1] = 0.0f;
    v->amp_cur = 0.0f;
    v->glc = v->grc = 0.0f;
    v->h1_last = 0.0f;                           /* (no stale stroke reaches a seed: h1_stroke sets its own) */
#ifdef PLAT_HOST
    host_blown[vi] = 0;                          /* (a blown voice's next note is an ordinary one) */
#endif
    eng = P(&s->pl, trk, TP_ENGINE);
    from = tc->last_pitch;                       /* (the glide from the note before: read before this note's write) */
    v->age = s->counter++;
    v->pcost = (uint16_t)cost;                   /* (0 unless the track plays the pulse) */
    if (eng == EG_H1)
        h1_stroke(s, trk, v, note);              /* (INK's stroke: captured for voice_begin, the track's word on) */
    voice_begin(&s->pl, v, eng, note, vel, glide_ms, tag, 1, from);
    s->vsnd |= VBIT(vi);
    tc->last_pitch = v->pitch;
    v->fresh |= 2;                               /* configured by its render (synth_render), on its core */
}

/* ---------------------------------------------------------------- notes --- */
SY_INLINE int trk_vmode(const synth_t *s, int trk)   /* the Play page's mode */
{
    return P(&s->pl, trk, TP_VMODE);
}
/* a regular (not free) wave or drift LFO restarts on every note of its track */
static __attribute__((noinline)) void lfo_restart(synth_t *s, int trk, int type)
{
    trk_ctl_t *tc = &s->tc[trk];
    if (P(&s->pl, trk, TP_ENGINE) == EG_MIDI ? P(&s->pl, trk, TP_LDEST) != 0 : P(&s->pl, trk, TP_LDEST) >= LD_FREE)
        return;
    tc->lfo_ph = 0.0f;
    if (type == LT_DRIFT) {
        tc->lfo_sh = frand(&tc->rng);
        tc->lfo_sm = tc->lfo_sh;
    }
}
SY_INLINE void lfo_retrigger(synth_t *s, int trk)
{
    const int type = P(&s->pl, trk, TP_LTYPE);
    if (type == LT_WAVE || type == LT_DRIFT)
        lfo_restart(s, trk, type);
}

/* retrig: a key while the track's voice v is heard (not yet: restarted in place, in note_mono). The new note
 * starts at once on a second voice, its envelopes from zero, while v fades out over RT_FLOOR_S (phase 3 at the
 * floor's rate); a tie (v's key still down) hands its filter envelope on. A full pool (find_voice has no free voice,
 * and retrig takes no other track's voice) restarts the note on v itself once its fall at the same rate has ended: phase 1
 * with the note pending, fast (2: a tie, the filter kept), voice_steal */
static void retrig_key(synth_t *s, int trk, voice_t *v, int note, int vel, int glide_ms, uint32_t tag)
{
    trk_ctl_t *tc = &s->tc[trk];
    const int tie = v->held;
    const int cost = pulse_cost_of(s, trk), j = find_voice(s, trk, 0, cost);
    if (!v_sounding(&s->v[j])) {
        voice_t *n = &s->v[j];
        v->held = 0;                             /* (a note-off reaches the new voice alone: it is mono_voice) */
        v->steal_phase = 3;
        me_release(v);
        v->fast = 1;
        tc->mono_voice = (int8_t)j;
        voice_take(s, j, trk, cost, note, vel, glide_ms, tag);
        n->rt = 1;                               /* (its attack from zero no faster than the floor) */
        if (tie)
            n->flt = v->flt;                     /* (the filter carries on where it was, stage and level) */
    } else {
        pend_put(v, note, vel, glide_ms, tag);
        v->pend_pcost = (uint16_t)cost;          /* (synth_prepare prices it again each stretch) */
        v->steal_phase = 1;
#ifdef PLAT_HOST
        host_steal_from[v - s->v] = (int8_t)v->trk;   /* (a retrig on its own track: no steal across, synth_host_steal_from) */
#endif
        me_release(v);
        v->fast = (uint8_t)(1 + tie);
        v->age = s->counter++;
        v->pend_from = tc->last_pitch;           /* (the glide from the note before, kept; the next key glides from
                                                  * this one: last_pitch at the request, as carry_retune) */
        h1_note_stroke(s, trk, v, note);
        tc->last_pitch = (float)note;
    }
}

/* carry: the partner of a new note among the track's voices -- held, sounding, no steal pending or fading in, not taken
 * under the chord id -- the one whose sounding pitch is nearest the note, the lower on a tie; -1 none */
static int carry_partner(const synth_t *s, int trk, float note)
{
    int i, best = -1;
    float bd = 1e9f;
    EACH_VOICE(i, sounding(s)) {
        const voice_t *v = &s->v[i];
        float d;
        if (v->trk != trk || !v->held || v->taken || v->steal_phase != 0 || v->amp.stage == ENV_RELEASE)
            continue;
        d = v->pitch_cur - note;
        d = d < 0.0f ? -d : d;
        if (d < bd || (d == bd && v->pitch_cur < s->v[best].pitch_cur)) {
            bd = d;
            best = i;
        }
    }
    return best;
}
/* carry: the voice takes the new note as legato's branch retunes it, without a restart: its envelopes, engine, level
 * (vel) and LFO fade (tsec) carry on, and the pitch glides from where it sounds. A fresh age: a note start's */
static void carry_retune(synth_t *s, voice_t *v, int note, int glide_ms, uint32_t tag)
{
    float ms = porta_ms(glide_ms, P(&s->pl, v->trk, TP_PORTA));
    v->note = (uint8_t)note;
    v->tag = tag;
    v->pitch = (float)note;
    v->glide_k = ms > 0.5f ? sy_coef((float)SY_CHUNK * 1000.0f / (ms * SY_SR)) : 1.0f;
    v->age = s->counter++;
    h1_note_stroke(s, v->trk, v, note);
    vox_legato(v, note, (int)(v->vel * 127.0f + 0.5f));
    s->tc[v->trk].last_pitch = v->pitch;
}

/* a key on a track of one voice (mono, legato, retrig): the voice, and a stack of held notes */
static __attribute__((noinline)) void note_mono(synth_t *s, int trk, int mode, int note, int vel, int glide_ms,
                                                uint32_t tag)
{
    trk_ctl_t *tc = &s->tc[trk];
    int i, k = -1, cost;
    voice_t *v = tc->mono_voice >= 0 ? &s->v[tc->mono_voice] : 0;
    for (i = 0; i < tc->mono_n; i++)
        if (tc->mono_note[i] == note)
            k = i;
    if (k < 0 && tc->mono_n < 8) {
        tc->mono_note[tc->mono_n] = (uint8_t)note;
        tc->mono_vel[tc->mono_n] = (uint8_t)vel;
        tc->mono_tag[tc->mono_n] = tag;
        tc->mono_n++;
    }
    if (mode == VM_RETRIG && v && v->trk == trk) {
        if (v->steal_phase == 1) {           /* its fall (a steal's or retrig's own): the new key is the note it starts */
            pend_put(v, note, vel, glide_ms, tag);
            v->pend_from = tc->last_pitch;   /* (as the request: a replaced fast note leaves no stale last_pitch) */
            h1_note_stroke(s, trk, v, note);
            if (v->fast == 1 || v->fast == 2)   /* (a steal's leaves it) */
                tc->last_pitch = (float)note;
            return;
        }
        if (v_sounding(v) && (v->amp.level != 0.0f || v->amp_cur != 0.0f)) {   /* heard: the overlap */
            retrig_key(s, trk, v, note, vel, glide_ms, tag);
            return;
        }                                    /* (not yet heard: restarted in place below) */
    }
    if (v && v->trk == trk && v->steal_phase == 1) {   /* its voice still fading out what it took over: the note
                                              * it starts is this one (a second voice took it, and the first,
                                              * its steal done, held its note for good: every chord on a mono
                                              * track under the load guard's steals, LOOM fec6ab7, 2026-12-04;
                                              * retrig's fall did this already, above) */
        pend_put(v, note, vel, glide_ms, tag);
        v->pend_from = tc->last_pitch;       /* (as the request, above) */
        h1_note_stroke(s, trk, v, note);
        if (v->fast == 1 || v->fast == 2)
            tc->last_pitch = (float)note;
        return;
    }
    if (v && v->trk == trk && v_sounding(v) && v->steal_phase == 0) {
        int was_held = v->held;
        float ms = porta_ms(glide_ms, P(&s->pl, trk, TP_PORTA));
        v->note = (uint8_t)note;
        v->tag = tag;
        v->age = s->counter++;               /* (a new note: not the oldest held when one must go) */
        v->vel = (float)vel * (1.0f / 127.0f);
        v->held = 1;
        v->pitch = (float)note;
        v->glide_k = ms > 0.5f ? sy_coef((float)SY_CHUNK * 1000.0f / (ms * SY_SR)) : 1.0f;
        h1_note_stroke(s, trk, v, note);
        tc->last_pitch = v->pitch;
        if (mode != VM_LEGATO || !was_held || v->amp.stage == ENV_RELEASE) {   /* legato: only from silence */
            v->amp.stage = ENV_ATTACK;       /* retrigger from the level now */
            v->me[0].stage = v->me[1].stage = ENV_ATTACK;   /* (the mod envelopes too: from where they are) */
            v->rt = 1;                       /* (no faster than the floor: it sounds) */
            if (!was_held)                   /* (a tie leaves the filter where it is: its re-attack was a
                                              * snap; after a release it re-plucks) */
                v->flt.stage = ENV_ATTACK;
            v->tsec = 0.0f;
            if (0)                          /* (the removed oscillator engines had their own restarts) */
                v->o[5] = v->o[7] = 1.0f;
            else if (0)
                v->o[8] = 1.0f;
            if (eg_meng(v->engine)) {
                /* the fork's eng_init runs when a cold note is TAKEN, so a retrigger landing on a start that has
                 * not been applied yet must not discard it: a pending cold start keeps its case, and the
                 * retrigger's o[8] is what the cold case itself writes */
                if (v->engine == EG_FRAMES && v->own->wt_note_case != WT_NOTE_COLD)
                    v->own->wt_note_case = WT_NOTE_MONO;
                meng_note(v, note, vel, 1);
            }
        } else
            vox_legato(v, note, vel);
        return;
    }
    cost = pulse_cost_of(s, trk);
    i = find_voice(s, trk, 1, cost);
    tc->mono_voice = (int8_t)i;
    voice_take(s, i, trk, cost, note, vel, glide_ms, tag);
}
/* carry, a note of a chord (id, not 0): 1 when a held voice of the track took it */
static __attribute__((noinline)) int note_carried(synth_t *s, int trk, int id, int note, int glide_ms, uint32_t tag)
{
    trk_ctl_t *tc = &s->tc[trk];
    int i;
    if (id != tc->cid) {                         /* a new chord: every voice may be taken again */
        for (i = 0; i < NVOICE; i++)
            if (s->v[i].trk == trk)
                s->v[i].taken = 0;
        tc->cid = (uint8_t)id;
    }
    if ((i = carry_partner(s, trk, (float)note)) < 0)
        return 0;
    carry_retune(s, &s->v[i], note, glide_ms, tag);   /* (no LFO restart, no bend snap) */
    s->v[i].taken = 1;
    return 1;
}
void synth_note_on(synth_t *s, int trk, int note, int vel, int glide_ms, uint32_t tag)
{
    int mode, id, eng, i, cost;
    if (trk < 0 || trk >= NTRK || note < 0 || note > 127)
        return;
    id = (int)(tag >> TAG_CID_SHIFT);            /* the chord id (synth.h): stripped here, so every stored tag is plain */
    tag &= TAG_MASK;
    eng = P(&s->pl, trk, TP_ENGINE);
    if (!eg_synth(eng)) {
        if (eng == EG_MIDI)
            lfo_retrigger(s, trk);               /* (its LFO: engine.c sends it) */
        return;                                  /* dsp/drumline.c plays a kit's; a MIDI track's go out only */
    }
    if (vel < 1)
        vel = 1;
    if (vel > 127)
        vel = 127;
    mode = trk_vmode(s, trk);
    if (mode == VM_CARRY && id && note_carried(s, trk, id, note, glide_ms, tag))   /* (id 0, no chord: an attack that
                                                  * neither takes nor clears a mark) */
        return;
    lfo_retrigger(s, trk);
    s->tc[trk].pb_snap = 1;
    if (!vm_polyphonic(mode)) {
        note_mono(s, trk, mode, note, vel, glide_ms, tag);
        return;
    }
    cost = eng == EG_PULSE ? pulse_cost_of(s, trk) : 0;
    i = find_voice(s, trk, 1, cost);
    if (s->tc[trk].mono_voice == i)              /* (the last mono note's voice is this note's now: a mode's lock that comes
                                                  * back must not take it for its own) */
        s->tc[trk].mono_voice = -1;
    voice_take(s, i, trk, cost, note, vel, glide_ms, tag);
    if (mode == VM_CARRY)
        s->v[i].taken = (uint8_t)(id != 0);      /* (a note of the chord that attacks: no later one takes it) */
}

static void voice_release(voice_t *v)
{
    v->held = 0;
    if (v->amp.stage != ENV_OFF && v->amp.stage != ENV_RELEASE) {
        v->amp.stage = ENV_RELEASE;
        v->flt.stage = v->me[0].stage = v->me[1].stage = ENV_RELEASE;
    }
}

/* a key let go: the release */
static void key_release(voice_t *v) { voice_release(v); }

void synth_note_off(synth_t *s, int trk, uint32_t tag)
{
    trk_ctl_t *tc;
    int i;
    if (trk < 0 || trk >= NTRK)
        return;
    tc = &s->tc[trk];
    for (i = 0; i < tc->mono_n; i++)             /* the mono stack (kept in every mode: harmless in poly) */
        if (tc->mono_tag[i] == tag) {
            int j;
            for (j = i; j < tc->mono_n - 1; j++) {
                tc->mono_note[j] = tc->mono_note[j + 1];
                tc->mono_vel[j] = tc->mono_vel[j + 1];
                tc->mono_tag[j] = tc->mono_tag[j + 1];
            }
            tc->mono_n--;
            break;
        }
    if (!vm_polyphonic(trk_vmode(s, trk)) && tc->mono_voice >= 0) {
        voice_t *v = &s->v[tc->mono_voice];
        if (v->trk != trk)
            return;
        if (v->steal_phase == 1 && v->pend_tag == tag) {
            v->pend_held = 0;
            return;
        }
        if (v->tag != tag)
            return;
        if (tc->mono_n > 0) {                    /* back to the note still held */
            int k = tc->mono_n - 1;
            v->note = tc->mono_note[k];
            v->tag = tc->mono_tag[k];
            v->pitch = (float)v->note;
            tc->last_pitch = v->pitch;
            /* (the voice's current velocity, not the held note's own: the twin's event model does the same) */
            vox_legato(v, v->note, (int)(v->vel * 127.0f + 0.5f));
        } else {
            key_release(v);
        }
        return;
    }
    for (i = 0; i < NVOICE; i++) {
        voice_t *v = &s->v[i];
        if (v->trk != trk)
            continue;
        if (v->held && v->tag == tag && v->steal_phase != 1)
            key_release(v);
        if (v->steal_phase == 1 && v->pend_tag == tag)
            v->pend_held = 0;                    /* let go before its steal finished: just its release */
    }
}

void synth_cut(synth_t *s)
{
    int i, j;
    synth_all_off(s, -1);
    for (i = 0; i < NVOICE; i++) {
        voice_t *v = &s->v[i];
        v->amp.stage = v->flt.stage = ENV_OFF;
        v->amp.level = v->flt.level = 0.0f;
        v->steal_phase = 0;
        v->fast = 0;
        v->fresh_m = 0.0f;
        v->steal_gain = 1.0f;
        v->amp_cur = v->amp_step = v->glc = v->grc = v->gl_step = v->gr_step = 0.0f;
        for (j = 0; j < 4; j++)
            v->f[j] = 0.0f;
        for (j = 0; j < 8; j++)
            v->cz[j] = 0.0f;
        eng_init(v);                             /* (o[]: the engine's state; a crossfade's cache free) */
#ifdef PLAT_HOST
        host_blown[i] = 0;
#endif
    }
    for (i = 0; i < TAIL_N; i++)
        s->tail[i].engine = 0;
    s->vsnd = 0;
}
#ifdef PLAT_HOST
int synth_held_trk(const synth_t *s, int trk)    /* (the simulator's heldT) track trk's voices held: a key or a step
                                                  * down, or waiting to be once a steal ends */
{
    int n = 0;
    for (int i = 0; i < NVOICE; i++) {
        const voice_t *v = &s->v[i];
        n += v->trk == trk && v_sounding(v) && (v->steal_phase == 1 ? v->pend_held : v->held);
    }
    return n;
}
#endif
void synth_trk_held(const synth_t *s, int trk, uint32_t m[4])   /* the pitches track trk's voices hold, no tails
                                                  * (LOOM 2b0f32c3): bit n of m for note n */
{
    m[0] = m[1] = m[2] = m[3] = 0;
    for (int i = 0; i < NVOICE; i++) {
        const voice_t *v = &s->v[i];
        const int wait = v->steal_phase == 1;    /* (its note is the one taken: the pending one is this track's) */
        const uint8_t n = wait ? v->pend_note : v->note;
        if (v->trk == trk && v_sounding(v) && (wait ? v->pend_held : v->held) && n < 128)
            m[n >> 5] |= 1u << (n & 31);
    }
}
void synth_all_off(synth_t *s, int trk)
{
    int i;
    for (i = 0; i < NVOICE; i++) {
        voice_t *v = &s->v[i];
        if (trk >= 0 && v->trk != trk)
            continue;
        voice_release(v);
        if (v->steal_phase == 1)
            v->pend_held = 0;
    }
    for (i = 0; i < NTRK; i++)
        if (trk < 0 || i == trk) {
            s->tc[i].mono_n = 0;
            s->tc[i].mono_voice = -1;
        }
}

/* the panic (upstream's synth_choke_all, f5dd18c): every voice let go and faded out at retrig's rate (RT_RATE, 4 ms),
 * whatever its release; a voice fading for a stolen note's start drops that note, one fading in turns back down */
void synth_choke_all(synth_t *s)
{
    int i;
    synth_all_off(s, -1);
    EACH_VOICE(i, sounding(s)) {
        voice_t *v = &s->v[i];
        v->held = 0;
        v->pend_held = 0;
        v->steal_phase = 3;                      /* (to silence, then off: voice_subblock) */
        v->fast = 1;
        me_release(v);
    }
    for (i = 0; i < TAIL_N; i++)
        tail_end(&s->tail[i]);
}

void synth_bend(synth_t *s, int trk, int cents)
{
    if (trk >= 0 && trk < NTRK)
        s->pl.t[trk].bend_c = (int16_t)(cents < -32000 ? -32000 : cents > 32000 ? 32000 : cents);
}
void synth_tails_keep(synth_t *s, uint32_t trks) 
{
    s->tail_keep = (uint8_t)trks;
    s->tail_late = (uint8_t)(trks >> 8);
}
void synth_tails_shut(synth_t *s, int shut)
{
    s->tail_shut = (uint8_t)(shut != 0);
}
perf_t *synth_perf(synth_t *s, int trk) { return &s->pl.t[trk < 0 ? 0 : trk >= NTRK ? NTRK - 1 : trk].perf; }
/* the parts of the set-up that read parameter p through its lock (DV_*); an id not named here moves them all.
 * SYNTH_QUICK_CHECK makes the parts left standing again and compares them (derive_check) */
static uint8_t lock_parts(int p)
{
    if ((p >= TP_E1 && p <= TP_E4) || (p >= TP_X1 && p <= TP_X4))
        return DV_VOICE | DV_KNOB;
    if (p == TP_VOLUME || (p >= TP_A && p <= TP_FTYPE) || p == TP_HPF)
        return DV_VOICE;
    if (p == TP_SEND1 || p == TP_SEND2 || p == TP_LEVEL)
        return DV_BUS;
    if (p == TP_PAN)
        return DV_VOICE | DV_BUS;
    if (p == TP_CAMT || p == TP_CTONE || (p >= TP_I2EF && p <= TP_I2X4) || (p >= TP_S1MODE && p <= TP_S1X4))
        return DV_INS;
    if (p == TP_CTYPE || p == TP_CMIX)   /* (track_mod's still) */
        return DV_MOD | DV_INS;
    if (p == TP_LSPEED || p == TP_LAMT || (p >= TP_ME0 && p < TP_DFE0))
        return DV_MOD;
    return DV_ALL;
}
void synth_lock(synth_t *s, int trk, int param, int val)
{
    const uint8_t v = (uint8_t)(val < 0 ? 0 : val > 255 ? 255 : val);
    if (trk < 0 || trk >= NTRK)
        return;
    if (param >= 0 && param < NTP_LOCK) {
        if (s->pl.t[trk].lock[param] == v)
            return;                          /* (the same lock a step over: no change, nothing to make again) */
        s->pl.t[trk].lock[param] = v;
    } else if (tp_lock2_at(param) >= 0) {   /* (past the lock table: a track's Insert 2, the low cut, the mod envelopes,
                                             * Insert 1's six) */
        if (s->pl.t[trk].lock2[tp_lock2_at(param)] == v)
            return;
        s->pl.t[trk].lock2[tp_lock2_at(param)] = v;
    } else {
        return;
    }
    s->tc[trk].lock_part |= lock_parts(param);   /* (the set-up's key: trk_key reads this, not the tables' bytes) */
}
int synth_lock_value(const synth_t *s, int trk, int param)
{
    if (trk < 0 || trk >= NTRK)
        return -1;
    if (tp_lock2_at(param) >= 0)
        return s->pl.t[trk].lock2[tp_lock2_at(param)] == LOCK_NONE ? -1 : s->pl.t[trk].lock2[tp_lock2_at(param)];
    if (param < 0 || param >= NTP_LOCK || s->pl.t[trk].lock[param] == LOCK_NONE)
        return -1;
    return s->pl.t[trk].lock[param];
}
void synth_tempo(synth_t *s, float bpm) { s->pl.bpm = bpm < 20.0f ? 20.0f : bpm > 400.0f ? 400.0f : bpm; }
void synth_limit(synth_t *s, int max_voices)
{
    s->max_voices = (uint8_t)(max_voices < 1 ? 1 : max_voices > NVOICE ? NVOICE : max_voices);
}
/* a voice's cost in units of ~1.1 % of a block: on the FM-1 its measured time (or, a note just started, its track's
 * voices' and a unit for its set-up), so a new engine is costed from its first block with no model; on the host (its
 * samples the same every run) a sounding voice is 4, a fixture for the split tests, not a model of any engine */
#define COST_TICKS_UNIT 5.98f                    /* 1.1 % of 544 clock ticks, a frame's time */
int synth_voice_cost(const synth_t *s, int vi)
{
    if (!item_sounding(s, vi))
        return 0;
#ifndef PLAT_HOST
    const float m = vi < NVOICE ? s->v[vi].cost_m : s->tail[vi - NVOICE].cost_m;
    if (m > 0.0f) {
        int u = (int)(m * (1.0f / COST_TICKS_UNIT) + 0.5f) + (vi < NVOICE && (s->v[vi].fresh & 2) ? 1 : 0);
        return u < 1 ? 1 : u > 40 ? 40 : u;
    }
#endif
    return vi < NVOICE ? 4 : 2;
}
void synth_duck_trigger(synth_t *s, int src)
{
    int i;
    const uint8_t *g = s->pl.par[SY_GLFO_TRK];   /* (the conductor's knobs: no locks, no trk_plan_t -- not P) */
    if (g[TP_LTYPE] == 1 + GS_PUMP && g[TP_LSPEED] == src)
        s->g_sh = 1.0f, s->g_ph = 0.01f;         /* (the shared LFO's pump: its duck, held 10 ms) */
    for (i = 0; i < NTRK; i++)
        if (P(&s->pl, i, TP_LTYPE) == LT_PUMP && P(&s->pl, i, TP_LSPEED) == src) {
            s->tc[i].duck = 1.0f;
            s->tc[i].duck_hold = env_seconds((float)P(&s->pl, i, TP_LDEST) * (1.0f / 127.0f));
        }
}

void synth_init(synth_t *s, uint8_t (*par)[NTP])
{
    int i, j;
    uint8_t *b = (uint8_t *)s;
    for (i = 0; i < (int)sizeof *s; i++)
        b[i] = 0;
    s->pl.par = (const uint8_t (*)[NTP])par;   /* (the plan reads it: const from here) */
    s->pl.bpm = s->h1clk_bpm = 120.0f;
    s->pl.sets = &hyb_tab;                       /* (filled by the next prepare: hyb_seen) */
    hyb_init();                                  /* (the hybrid set: its record parsed once, then read in place) */
    h1_init();                                   /* (h1's instruments' tables: PIP's wave RAM) */
    s->max_voices = NVOICE;
    for (i = 0; i < NTRK; i++) {
        trk_plan_t *tp = &s->pl.t[i];
        trk_ctl_t *tc = &s->tc[i];
        for (j = 0; j < NTP_LOCK; j++)
            tp->lock[j] = LOCK_NONE;
        for (j = 0; j < NTP_LOCK2; j++)
            tp->lock2[j] = LOCK_NONE;
        tc->mono_voice = -1;
        tc->d_stale = 1;
        tc->h1clk_inst = tc->h1last_inst = (uint8_t)h1_clamp_inst(P(&s->pl, i, TP_X1));
        tc->h1_last = H1_INST[tc->h1clk_inst]->last_init ? H1_INST[tc->h1clk_inst]->last_init[0] : 0.0f;
        tc->rng = 0x9E3779B9u * (uint32_t)(i + 1);
        tp->ldest = LD_NONE;
        tp->me_p[0] = tp->me_p[1] = LD_NONE;
        tc->me_in[0][0] = tc->me_in[1][0] = 0xFFu; /* (the mod envelopes: made at the first prepare) */
        tc->v_sig[0] = 0xFFu;                      /* (and the voices' plan, whatever the knobs: no knob holds 255) */
        for (j = 0; j < NCK; j++)
            tp->lgain[j] = 1.0f;
        s->lead[i] = -1;
    }
    s->bus_trk[0] = s->bus_trk[1] = 0xFFu;
    for (i = 0; i < NVOICE; i++) {
        voice_t *v = &s->v[i];
        v->vi = (uint8_t)i;
        v->own = &synth_vown[i];                 /* (its own state: the pointer, the row and meng_was set, nothing
                                                  * else -- the rest carries over, as the arrays it replaced did) */
        v->own->x = vx[i];
        v->own->meng_was = 0xFF;                 /* (the new engines' state from zero at each voice's first note) */
        v->rng = 0x2545F491u * (uint32_t)(i + 1) + 1u;
        v->steal_gain = 1.0f;
        v->engine = EG_HYBRID;
        v->pan_in = v->pitch_in = -1.0f;
        eng_init(v);
    }
    for (i = 0; i < NTRK; i++)
        synth_peak[i] = 0;
#ifdef PLAT_HOST
    memset(vox_kind_n, 0, sizeof vox_kind_n);
    for (i = 0; i < NVOICE; i++)
        vox_kind_last[i] = -1;
#endif
}

/* -------------------------------------------------------------- prepare --- */
static inline float lfo_wave_value(int shape, float ph)   /* square, sine, ramp, saw */
{
    switch (shape & 3) {
    case 0: return ph < 0.5f ? 1.0f : -1.0f;
    case 1: return qm_sin_turns(ph);
    case 2: return 2.0f * ph - 1.0f;
    default: return 1.0f - 2.0f * ph;
    }
}
static inline float lfo_wave_trem(int shape, float ph)    /* sine, saw, exponential, square, blip */
{
    switch (shape) {
    case 1: return 1.0f - 2.0f * ph;
    case 2: return 2.0f * sy_qexp2(-8.0f * ph) - 1.0f;
    case 3: return ph < 0.5f ? 1.0f : -1.0f;
    case 4: return ph < 0.08f ? 1.0f : -1.0f;
    default: return qm_sin_turns(ph);
    }
}

/* the track-level values of every chunk boundary inside the next n frames: the LFO (wave, drift:
 * an offset on its destination; wobble: a gain and a vibrato; pump: a gain), one slot each. The
 * voices read the slots in order as they cross the boundaries. Also the meters. */
/* the shared LFO's rate in Hz: synced to the beat (16 bars .. 1/16), else free */
static float glfo_hz(int v, float bpm)
{
    static const float BEATS[GL_SYNC_N] = {64.0f, 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 0.25f};
    if (v < GL_SYNC_N)
        return bpm * (1.0f / 60.0f) / BEATS[v];
    return 0.02f * sy_qexp2((float)(v - GL_SYNC_N) * (8.96578428f / 118.0f));   /* 0.02 .. 10 Hz */
}
static float glfo_shape(int sh, float ph, float rnd)
{
    switch (sh) {
    case GS_TRI: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    case GS_UP: return 2.0f * ph - 1.0f;
    case GS_DOWN: return 1.0f - 2.0f * ph;
    case GS_SQUARE: return ph < 0.5f ? 1.0f : -1.0f;
    case GS_RANDOM: return rnd;
    default: return qm_sin_turns(ph);
    }
}
void synth_glfo_restart(synth_t *s) { s->g_reset = 1; }
float synth_glfo_now(const synth_t *s) { return s->g_now; }
float synth_duck_now(const synth_t *s, int trk)
{
    return s->tc[trk].duck * (float)P(&s->pl, trk, TP_LAMT) * (1.0f / 127.0f);
}
void synth_midi_lfo(const synth_t *s, int trk, synth_mlfo_t *o)
{
    const trk_plan_t *tp = &s->pl.t[trk];
    const int k = s->pl.nck ? s->pl.nck - 1 : 0; /* (the block's last chunk; the first block comes before any plan) */
    o->type = (int16_t)P(&s->pl, trk, TP_LTYPE);
    o->dest = tp->ldest;
    o->off = tp->loff[k];
    o->cents = tp->lpitch[k];
    o->gain = tp->lgain[k];
    o->lf_in = tp->lf_in;
    o->lf_out = tp->lf_out;
}
/* the shared LFO on: its value for each of the nb chunk boundaries */
static __attribute__((noinline)) void glfo_run(synth_t *s, const uint8_t *g, int type, int nb)
{
    float dph, amt;
    int k;
    if (type == 1 + GS_PUMP) {                    /* a pump: its duck on the tracks' volume (voice_chunk's GD_VOL:
                                                  * 1 + goff / 127 a gain), down by the depth at a hit; a stretch that
                                                  * crosses no boundary holds its value in slot 0, as the shapes do */
        const float rel = sy_decay(6.9f * CHUNK_S / env_seconds((float)g[TP_LDEST] * (1.0f / 127.0f)));
        const float depth = (float)g[TP_LAMT] * (1.0f / 127.0f);
        if (!nb)
            s->pl.goff[0] = s->g_now * 127.0f;
        for (k = 0; k < nb; k++) {
            if (s->g_ph > 0.0f)
                s->g_ph -= CHUNK_S;
            else
                s->g_sh = fm_flush(s->g_sh * rel);
            s->g_now = -depth * s->g_sh;
            s->pl.goff[k] = s->g_now * 127.0f;
        }
        return;
    }
    if (!(s->g_ph >= 0.0f && s->g_ph < 1.0f))   /* (after a pump: its hold left behind) */
        s->g_ph = 0.0f;
    dph = glfo_hz(g[TP_LSPEED], s->pl.bpm) * CHUNK_S;
    amt = fm_clampf(((float)g[TP_LAMT] - 64.0f) * (127.0f / 63.0f), -127.0f, 127.0f);
    if (!nb)
        s->pl.goff[0] = s->g_now * amt;
    for (k = 0; k < nb; k++) {
        float ph = s->g_ph + dph;
        if (ph >= 1.0f) {
            ph -= 1.0f;
            if (!s->g_rng)
                s->g_rng = 0x9E3779B9u;
            s->g_sh = 2.0f * (float)(xs(&s->g_rng) >> 8) * (1.0f / 16777216.0f) - 1.0f;   /* a fresh step a cycle */
        }
        s->g_ph = ph;
        s->g_now = glfo_shape(type - 1, ph, s->g_sh);
        s->pl.goff[k] = s->g_now * amt;
    }
}
/* the shared LFO over the block's chunks (synth.h GS_*, GD_*): its offset per chunk, which voice_chunk adds to the
 * routed tracks' destination. It steps once for each of the nb chunk boundaries the stretch crosses, so its rate does
 * not follow where the stretches are cut; a stretch that crosses none holds its value in slot 0 */
static void glfo_prepare(synth_t *s, int nb)
{
    const uint8_t *g = s->pl.par[SY_GLFO_TRK];
    const int type = g[TP_LTYPE];
    int k;
    if (s->g_reset) {
        s->g_reset = 0;
        s->g_ph = 0.0f;
    }
    if (!type || type > NGS) {
        for (k = 0; k < NCK; k++)
            s->pl.goff[k] = 0.0f;
        s->g_now = 0.0f;
        return;
    }
    glfo_run(s, g, type, nb);
}
/* MOD VIEW's values (synth.h synth_mod) from voice v of track trk, the block's first chunk's LFOs: what voice_chunk
 * adds, as it adds it (the LFO's fade envelope by the voice's time). None sounding (v 0): what moves the track's sound
 * anyway, the free-running LFO (synth_prepare runs it with or without voices; no fade) and the shared LFO; no
 * envelopes, and a regular LFO nothing (it waits for a note) */
static void mod_publish(const synth_t *s, const voice_t *v, int trk)
{
    static const int8_t GD_TP[NGD] = {TP_CUT, TP_RES, -1, TP_PAN, -1, TP_SEND1, TP_SEND2, TP_CAMT};
    volatile synth_mod_t *m = &synth_mod;
    const trk_plan_t *tp = &s->pl.t[trk];
    const uint8_t *gp = s->pl.par[SY_GLFO_TRK];
    int gd = ((gp[TP_LX] & 15) | (gp[TP_LX2] & 15) << 4) >> trk & 1 ? glfo_dest(gp) : -1;
    float lenv = 1.0f, lo, cut;
    m->ast = m->fst = 0;
    if (!v) {
        if (P(&s->pl, trk, TP_LDEST) < LD_FREE)
            lenv = 0.0f;
    } else if (tp->lf_in > 0.0f)
        lenv = fm_minf(v->tsec / tp->lf_in, 1.0f);
    else if (tp->lf_out > 0.0f)
        lenv = fm_maxf(1.0f - v->tsec / tp->lf_out, 0.0f);
    lo = tp->loff[0] * lenv;
    /* the cutoff as the screen is shown it: a sounding voice's own, which is what its filter was made from (the knob or
     * the lock, the local and the shared LFOs, the performance offset, key tracking, glided; the filter envelope on
     * top) — in the voice's units, so no second arithmetic can disagree with the sound (pf, then voice_chunk, then the
     * envelope, then the Hz clamp, which is the knob's own ends). No voice: the two LFOs alone, the same order */
    if (v && v->fhz > 0.0f) {
        m->tick = fm_clampf(v->fco * (127.0f / 8.64385619f), 0.0f, 127.0f);
        m->cut = fm_clampf((v->fco + v->flv * v->ffe) * (127.0f / 8.64385619f), 0.0f, 127.0f);
    } else {
        cut = fm_clampf((float)P(&s->pl, trk, TP_CUT) + (tp->ldest == TP_CUT ? lo : 0.0f), 0.0f, 127.0f) +
              (gd == GD_CUT ? s->pl.goff[0] : 0.0f);
        m->tick = m->cut = fm_clampf(cut, 0.0f, 127.0f);
    }
    m->loff = lo;
    m->goff = s->pl.goff[0];
    m->lp = (int16_t)(tp->ldest >= 0 && lo != 0.0f ? tp->ldest : -1); /* (an LFO off, or of no amount: 0) */
    m->gp = (int16_t)(gd >= 0 && s->pl.goff[0] != 0.0f ? GD_TP[gd] : -1);
    if (v) {
        m->ast = v->amp.stage;
        m->alv = v->amp.level;
        m->fst = v->flt.stage;
        m->flv = v->flt.level;
    }
    /* the wavetable picture's values (synth.h fr_*), from the voice this pass selected — the one cut and the envelopes
     * above came from, so the picture can neither choose a different voice nor disagree with the number the same pass
     * published. Two conditions make it that voice's: it is this engine's now, and this engine has configured its block
     * for this note. meng_was says which engine last wrote the slot (a note that started inside this stretch has no
     * block yet, and after an idle slot was taken by another track its floats are that track's), and fresh's second bit
     * says this note's first configuration is still due in the render (voice_take, then synth_render_trk clears it) —
     * the same engine on the same slot is not the same note. What goes out is what the voice's last chunk left, not a
     * second derivation of the knobs: ex[1] the table wt_prep clamped, o[9] the scan's frame position wt_chunk stepped,
     * and ex[4] / ex[6] / ex[5] / ex[0] the warp point, the ripple's depth and its rate beside the note's own cycle —
     * the drawing's three numbers to the bit, so no float's low bits can come out twice different. of is written inside
     * the window too: the picture's gate is of == trk && fr_ok read from one copy, so a frame cannot see the new of over
     * the old tuple */
    {
        int ok = v && v->engine == EG_FRAMES && v->own->meng_was == EG_FRAMES && !(v->fresh & 2);
        uint32_t seq = m->fr_seq + 1u;
        m->fr_seq = seq;                         /* odd: the tuple is being written */
        m->of = (uint8_t)trk;
        for (int k = 0; k < 2; k++) {            /* the mod envelopes (LOOM's mod_publish, c45306c; S9): what each adds to its knob */
            const float o = v ? v->me[k].level * tp->me_amt[k] : 0.0f;
            m->mst[k] = 0;
            m->mlv[k] = 0.0f;
            m->mp[k] = -1;
            m->moff[k] = 0.0f;
            if (!v || tp->me_p[k] == LD_NONE)    /* (the Mod env pages' dot: only one that runs) */
                continue;
            m->mst[k] = v->me[k].stage;
            m->mlv[k] = v->me[k].level;
            if (tp->me_p[k] >= 0 && o != 0.0f) {
                m->mp[k] = tp->me_p[k];
                m->moff[k] = tp->me_p[k] == TP_CUT ? 0.0f : o;  /* (S9: the cutoff's is in cut and tick already) */
            }
        }
        if (ok) {
            const wt_t *z = (const wt_t *)(const void *)v->own->x;
            const float *ex = v->c.ex;
            m->fr_table = ex[1];
            m->fr_scan01 = fm_clampf(z->o[9], 0.0f, (float)(WT_NFRAME - 1)) * (1.0f / (float)(WT_NFRAME - 1));
            m->fr_warp = ex[4];
            m->fr_depth = ex[6];
            m->fr_rate = ex[0] > 0.0f ? ex[5] / ex[0] : 0.0f;   /* (the ripple's own cycle, beside the note's) */
        }
        m->fr_ok = (uint8_t)ok;
        m->fr_seq = seq + 1u;                    /* even: settled */
    }
}
#ifdef PLAT_HOST
/* (synth_test) a publication made inside a snapshot's copy, attempt 0 or 1, half way through the bytes: what a test
 * needs to force the interleaving fr_seq exists for — the copy holding one moment's first half and the next moment's
 * second one (the audio thread does the same thing, unasked) */
HOST_INSTR void (*synth_host_mod_during)(int attempt);
#endif
/* the screen's copy of synth_mod (synth.h): a byte copy through the volatile object — a struct assignment casts the
 * volatile away and lets the copy move across the sequence's reads — taken with the sequence read before and after it,
 * and once more if the two disagree. Only a copy whose two reads agree is committed: a publication inside both attempts
 * leaves the screen with the copy it already had, one frame old and whole, and never one moment's table with another's
 * warp point (the second attempt's bytes stand in tmp and go nowhere). No lock is taken: the audio thread's writer never
 * waits for the screen */
void synth_mod_snapshot(synth_mod_t *dst)
{
    const volatile uint8_t *src = (const volatile uint8_t *)&synth_mod;
    synth_mod_t tmp;
    uint8_t *p = (uint8_t *)&tmp;
    int i, k, n = (int)sizeof tmp;
    for (i = 0; i < 2; i++) {
        uint32_t a = synth_mod.fr_seq;
        for (k = 0; k < n; k++) {
            p[k] = src[k];
#ifdef PLAT_HOST
            if (synth_host_mod_during && k == n / 2)     /* (a publication in the middle of the copy: the tear) */
                synth_host_mod_during(i);
#endif
        }
        if (!(a & 1u) && synth_mod.fr_seq == a) {
            *dst = tmp;
            return;
        }
    }
}
#ifdef SYNTH_COUNT
/* (host) the shared voice path's counts (docs/superpowers/plans/2026-11-18-shared-voice-path.md): how often a mono
 * sub-block meets the settled loop's condition (spec §6.1), by engine, and how many voices start in one block; and
 * how often a sub-block is quiet */
HOST_INSTR static unsigned long sc_set[NENGINE], sc_set1[NENGINE], sc_mono[NENGINE], sc_fresh[NVOICE + 1];
HOST_INSTR static unsigned long sc_sub[NENGINE], sc_quiet[NENGINE];
void synth_count_flush(const char *label)
{
    int e;
    for (e = 0; e < NENGINE; e++)
        if (sc_sub[e])
            fprintf(stderr, "SYNTH_COUNT: %s: engine %d: %lu of %lu mono sub-blocks settled (%lu with the steal gain at "
                    "exactly 1); %lu of %lu sub-blocks quiet\n", label, e, sc_set[e], sc_mono[e], sc_set1[e],
                    sc_quiet[e], sc_sub[e]);
    fprintf(stderr, "SYNTH_COUNT: %s: blocks by fresh voices:", label);
    for (e = 0; e <= NVOICE; e++)
        if (sc_fresh[e])
            fprintf(stderr, " %d:%lu", e, sc_fresh[e]);
    fprintf(stderr, "\n");
    memset(sc_set, 0, sizeof sc_set);
    memset(sc_set1, 0, sizeof sc_set1);
    memset(sc_mono, 0, sizeof sc_mono);
    memset(sc_sub, 0, sizeof sc_sub);
    memset(sc_quiet, 0, sizeof sc_quiet);
    memset(sc_fresh, 0, sizeof sc_fresh);
}
__attribute__((destructor)) static void sc_report(void)
{
    synth_count_flush("the rest");
}
#endif
/* an h1 track's instrument changed: its clocks and its stroke's stamp start over -> its bit when the clocks did */
static __attribute__((noinline)) unsigned h1_inst_check(synth_t *s, int t, int inst)
{
    trk_plan_t *tp = &s->pl.t[t];
    trk_ctl_t *tc = &s->tc[t];
    unsigned switched = 0;
    int i;
    if (tc->h1clk_inst != inst) {
        tc->h1clk_inst = (uint8_t)inst;
        for (i = 0; i < H1_NCLK; i++)
            tp->h1clk[i] = 0.0f;
        switched = 1u << t;
    }
    /* the stroke's own stamp, not the clocks': a note dispatched since the X1 change already reset the word for
     * this instrument and advanced it to that note, which this prepare must leave as it is */
    if (tc->h1last_inst != inst) {
        tc->h1_last = H1_INST[inst]->last_init ? H1_INST[inst]->last_init[0] : 0.0f;
        tc->h1last_inst = (uint8_t)inst;
    }
    return switched;
}
/* an h1 track's instrument's clock, one control block */
static __attribute__((noinline)) void h1_track_clock(synth_t *s, int t, f32 bpm)
{
    const f32 dt = (f32)H1_CTRL * (1.0f / 44100.0f);
    int i;
    const h1_inst_t *in = H1_INST[s->tc[t].h1clk_inst];
    if (!in->clock)
        return;
    f32 k[4];
    for (i = 0; i < 4; i++)
        k[i] = (f32)P(&s->pl, t, TP_E1 + i) * (1.0f / 127.0f);
    in->clock(s->pl.t[t].h1clk, k, dt, bpm);
}
/* Advance the completed steps of the previous call at its tempo. An instrument that just took over a track
 * starts at zero on this call, so none of the pending steps go to it. Voices seed from the last completed step. */
static void h1_clocks(synth_t *s, uint32_t n)
{
    const f32 bpm = s->h1clk_bpm;
    unsigned switched = 0, on = 0;            /* (on: the h1 tracks, a bit a track) */
    int t;

    for (t = 0; t < NTRK; t++) {
        const int inst = h1_clamp_inst(P(&s->pl, t, TP_X1));
        if (P(&s->pl, t, TP_ENGINE) != EG_H1)
            continue;
        on |= 1u << t;
        if (s->tc[t].h1clk_inst != inst || s->tc[t].h1last_inst != inst)
            switched |= h1_inst_check(s, t, inst);
    }
    s->h1clk_acc += s->h1clk_n;
    s->h1clk_n = n;
    s->h1clk_bpm = s->pl.bpm;
    on &= ~switched;
    if (!on) {
        s->h1clk_acc %= H1_CTRL;
        return;
    }
    for (; s->h1clk_acc >= H1_CTRL; s->h1clk_acc -= H1_CTRL)
        for (t = 0; t < NTRK; t++)
            if (on >> t & 1u)
                h1_track_clock(s, t, bpm);
}
/* h1's knob that is the Character's amount (PIP's CRUNCH), in amount bytes from the instrument's default. char_prep
 * adds it to a voice's amount from that voice's glided knobs; the track's bus stage (synth_bus_out's Insert 1) adds it
 * from the track's stored ones, since it has one amount for the whole pair (the slot's glide carries it) */
static float h1_char_amt(const synth_t *s, int trk)
{
    float e[4];
    int i;
    if (P(&s->pl, trk, TP_ENGINE) != EG_H1)
        return 0.0f;
    for (i = 0; i < 4; i++)
        e[i] = fm_minf((float)P(&s->pl, trk, TP_E1 + i), 127.0f) * (1.0f / 127.0f);
    return 127.0f * h1_knob_off(P(&s->pl, trk, TP_X1), 2, e);
}
/* the pair's loops over a whole stretch (its clear, its settle, its join) take four samples a turn and round n up to them */
_Static_assert(SYN_BUS % 4 == 0, "a bus pair holds whole turns of four samples");
/* n frames of a core's bus pair cleared, and the half marked empty (a join may not add a half no voice filled) */
static void bus_pair_clear(synth_t *s, int core, uint32_t n)
{
    const int c = core != 0;
    float *l = s->bus[c][0], *r = s->bus[c][1];
    uint32_t k;
    for (k = (n + 3u) >> 2; k; k--, l += 4, r += 4) {   /* (no memset: the device's toolchain has no <string.h>) */
        l[0] = l[1] = l[2] = l[3] = 0.0f;
        r[0] = r[1] = r[2] = r[3] = 0.0f;
    }
    s->bus_trk[c] = 0xFFu;
    s->bus_nv[c] = 0;
}
/* a word of a track's row (the device's rows are word-aligned: app.h proj_par, and NTP is whole words; a host program's
 * may not be) */
static inline uint32_t dk_word(const uint8_t *p)
{
    uint32_t w;
#ifdef PLAT_HOST
    __builtin_memcpy(&w, p, 4);
#else
    __builtin_memcpy(&w, __builtin_assume_aligned(p, 4), 4);
#endif
    return w;
}
/* the set-up's key, one range: the words of row p that hold the bytes a .. b stored in k, not 0 if one of those bytes
 * differed (a and b are constants, so the masks and the count are) */
static inline __attribute__((always_inline)) uint32_t dk_run(uint32_t *k, const uint8_t *p, int a, int b)
{
    const uint32_t lo = ~0u << 8 * (a & 3), hi = ~0u >> 8 * (3 - (b & 3));
    int j = DK_W(a, b) - 1;
    uint32_t x, w;
    p += a & ~3;
    w = dk_word(p);
    x = (*k ^ w) & (j ? lo : lo & hi);
    *k = w;
    if (!j)
        return x;
#ifdef __clang__
#pragma clang loop unroll(disable) vectorize(disable)
#endif
    while (--j) {
        p += 4;
        w = dk_word(p);
        k++;
        x |= *k ^ w;
        *k = w;
    }
    w = dk_word(p + 4);
    x |= (k[1] ^ w) & hi;
    k[1] = w;
    return x;
}
/* The bytes' rules for a track's two inserts, one reader for a synth track (synth_prepare) and a kit (synth_kit_set).
 * Each insert is ten bytes in efx.h's slot order (the effect, its mode, its three knobs, its mix, its four extras):
 * Insert 2's are TP_I2EF .. TP_I2X4 in order, Insert 1's TP_CTYPE, TP_S1MODE, TP_CAMT, TP_CTONE, TP_S1K3, TP_CMIX,
 * TP_S1X1 .. X4 (ins1_ids; landing 3 of 90: any effect, LOOM 543e088). An effect past the catalog is none, and a mix of
 * 0 is none. On a synth track (pair 0) a catalog `voice` entry (ring, tape) in Insert 1 is told and run on the voices
 * (char_prep; the bus skips it: efx_slot_voice), and in Insert 2 reads as none, its mix the effect's own; on a kit's
 * pair (pair 1) ring and tape are stages (ring at KIT_RING_HZ, tape without wow) in either. The slot is marked a pair's
 * or not (efx_slot_voice) */
_Static_assert(TP_I2X4 - TP_I2EF == NTP_INS2 - 1, "Insert 2's ten bytes are contiguous");
_Static_assert(TP_S1X4 - TP_S1MODE == NTP_S1 - 1 && NTP_S1 == 6, "Insert 1's six are contiguous");
_Static_assert(TP_CMIX - TP_CTYPE == 3 && TP_S1X3 == TP_S1X2 + 1 && TP_I2X3 == TP_I2X2 + 1, "synth_kit_set's runs of bytes");
enum { IN_EF, IN_MODE, IN_K1, IN_K2, IN_K3, IN_MIX, IN_X1 };   /* an insert's ten as ins_tell reads them */
static const uint16_t INS1_ID[NTP_INS2] = {TP_CTYPE, TP_S1MODE, TP_CAMT, TP_CTONE, TP_S1K3, TP_CMIX,
                                           TP_S1X1, TP_S1X2, TP_S1X3, TP_S1X4};
static void ins_tell_one(efx_slot_t *sl, const uint8_t in[NTP_INS2], int ef)
{
    const uint8_t knob[4] = {in[IN_K1], in[IN_K2], in[IN_K3], in[IN_MIX]};
    efx_slot_set(sl, ef, in[IN_MODE], knob);
    efx_slot_extras(sl, in + IN_X1);
}
static void ins_tell(efx_slot_t *s1, efx_slot_t *s2, const uint8_t i1[NTP_INS2], const uint8_t i2[NTP_INS2], int pair)
{
    const int ef1 = i1[IN_EF] < NEF && i1[IN_MIX] != 0 ? i1[IN_EF] : EF_OFF, ef2 = i2[IN_EF];
    int ef2_run;                              /* (what Insert 2 runs: a pair's entry with a mix, a synth's but a voice entry) */
    efx_slot_pair(s1, pair);
    efx_slot_pair(s2, pair);
    ins_tell_one(s1, i1, ef1);
    if (pair)
        ef2_run = i2[IN_MIX] == 0 ? EF_OFF : ef2;
    else
        ef2_run = ef2 < NEF && EFX[ef2].voice ? EF_OFF : ef2;
    ins_tell_one(s2, i2, ef2_run);
}
/* a named extra of the effect an insert runs (the phaser's STYLE and SYNC: efx_extra_name) is the track's own byte
 * (own: its par), never a lock's: no path makes such a lock (synth.h no_lock), and one left on the byte by another
 * effect (the gate's SMOOTH and SWING take locks; the effect then turned to the phaser, by hand or by its own lock) is
 * not played as a style or a SYNC either, so no step changes the phaser's style (spec §3). in: the ten as read, id:
 * the insert's ids (Insert 2's from TP_I2EF, Insert 1's INS1_ID) */
static void ins_own_extras(uint8_t in[NTP_INS2], const uint8_t *own, const uint16_t *id1)
{
    int q;
    for (q = IN_X1 + 1; q <= IN_X1 + 2; q++)
        if (efx_extra_name(in[IN_EF], q - IN_X1, 0))
            in[q] = own[id1 ? id1[q] : TP_I2EF + q];
}
/* par: the engine's copy, where a kit's locks land (engine.c s_lock); own: the project's bytes */
static __attribute__((noinline)) void kit_tell(synth_t *s, int trk, const uint8_t *par, const uint8_t *own)
{
    efx_slot_t *s1 = (efx_slot_t *)(void *)s->sl[trk][0], *s2 = (efx_slot_t *)(void *)s->sl[trk][1];
    uint8_t i1[NTP_INS2], i2[NTP_INS2];
    int q;
    for (q = 0; q < NTP_INS2; q++) {
        i1[q] = par[INS1_ID[q]];
        i2[q] = par[TP_I2EF + q];
    }
    ins_own_extras(i1, own, INS1_ID);
    ins_own_extras(i2, own, 0);
    ins_tell(s1, s2, i1, i2, 1);
    *efx_slot_told(s1) = *efx_slot_told(s2) = 1;
}
#ifdef SYNTH_QUICK_CHECK
/* (the host's check of synth_kit_set's skip) told anyway: a slot that changes had an input the key leaves out */
static void kit_tell_check(synth_t *s, int trk, const uint8_t *par, const uint8_t *own)
{
    HOST_INSTR static uint8_t was[2][EFX_SLOT_BYTES];
    memcpy(was, s->sl[trk], sizeof was);
    kit_tell(s, trk, par, own);
    if (memcmp(was, s->sl[trk], sizeof was)) {
        fprintf(stderr, "SYNTH_QUICK_CHECK: kit %d's slots changed on a stretch its key called still\n", trk);
        abort();
    }
}
#endif
/* a kit's key: store src in d, 1 if any of it differed. One small copy (five of it unrolled would be 500 B more of the
 * RAM code), by the byte: the runs are short and at any alignment */
static __attribute__((noinline)) int kk_move(uint8_t *d, const uint8_t *src, int n)
{
    int j, ch = 0;
#ifdef __clang__
#pragma clang loop unroll(disable) vectorize(disable)
#endif
    for (j = 0; j < n; j++) {
        ch |= d[j] ^ src[j];
        d[j] = src[j];
    }
    return ch;
}
/* A kit's two slots, once a stretch. What the telling reads is the key, trk_ctl_t kit_in: Insert 1's ten bytes (its four
 * and its six) and Insert 2's ten from par, and from own the two extras of each that may be the track's own
 * (ins_own_extras). They are told again when one of those moved, or when anything else wrote a slot's numbers since
 * (efx_slot_told: the setters clear it) */
void synth_kit_set(synth_t *s, int trk, const uint8_t *par, const uint8_t *own)
{
    if (!s || !par || !own || trk < 0 || trk >= NTRK)
        return;
    uint8_t *k = s->tc[trk].kit_in;
    int ch = kk_move(k, par + TP_CTYPE, KK_A);
    ch |= kk_move(k + KK_A, par + TP_S1MODE, NTP_S1);
    ch |= kk_move(k + KK_A + NTP_S1, par + TP_I2EF, NTP_INS2);
    ch |= kk_move(k + KK_A + NTP_S1 + NTP_INS2, own + TP_S1X2, 2);
    ch |= kk_move(k + KK_A + NTP_S1 + NTP_INS2 + 2, own + TP_I2X2, 2);
    ch |= !(*efx_slot_told((efx_slot_t *)(void *)s->sl[trk][0]) & *efx_slot_told((efx_slot_t *)(void *)s->sl[trk][1]));
    if (ch)
        kit_tell(s, trk, par, own);
#ifdef SYNTH_QUICK_CHECK
    else
        kit_tell_check(s, trk, par, own);
#endif
}
/* The kit path has written this track's two slots (engine.c render_sub's kit loop): the cache above is stale, since the
 * slots it derived are the kit's now. It is called only where the project's engine byte and the engine's copy disagree --
 * a load's, a preset's or a kind change's C_ALL between its publish and its delivery -- so a kit track's own slots, told
 * by the kit every stretch, leave no cache to invalidate */
void synth_slots_kit(synth_t *s, int trk)
{
    if (s && trk >= 0 && trk < NTRK)
        s->tc[trk].d_stale = 1;
}
/* Insert 1 rings out (landing 3 of 90, spec §3 option C): a tail's block runs it when it holds an effect past the
 * character's seven (lofi .. gate: a line, a sweep, a tail of its own) and the track's 0.1 s hold is running, or while
 * such an effect still rings (efx_slot_rings: a delay or a reverb awake, rumble's counts, a fade). A character type is
 * not run on a tail, as before: it has nothing to ring out, and a fold on silence gives a constant that would keep a
 * delay behind it awake for ever (68 §3). The same rule for a synth track's tail (synth_prepare) and a kit's (kit_ring) */
static int ins1_tails(const efx_slot_t *i1, int hold)
{
    return (hold && efx_slot_ef(i1) > EF_SAMPLER) || (efx_slot_run_ef(i1) > EF_SAMPLER && efx_slot_rings(i1));
}
#define KIT_HOLD_N 4410                     /* frames: the 0.1 s a track's slots keep its sound on after its last voice */
/* a track's mod envelopes for the block: their targets, their steps a chunk (voice_chunk, me_chunk). Made again only when
 * the engine, one of the seven values (read through the locks) or a byte that names the target's range changed: a block
 * with nothing new costs a compare of 19 bytes, and an envelope that is off and was off (no target, none set) a test and a
 * branch: its cache is marked not made (me_in 0xFF), so a target set later is made whole. A new set also counts as a
 * change the quick path reads (cq_gen) */
static void me_prepare(synth_t *s, int i, int engine)
{
    /* (tp_info_par below runs on the audio side: its h1 / lofi static name rings can overwrite a tp_info_t * the UI holds
     * mid-draw: one frame of a wrong name, display only. Same for pulse_open and menv_target_ok's callers.) */
    trk_plan_t *tp = &s->pl.t[i];
    trk_ctl_t *tc = &s->tc[i];
    const uint8_t *par = s->pl.par[i];
    const uint8_t ps[3] = {par[TP_E1], par[TP_E2], par[TP_X1]};
    int ranged = 0, on = 0;
    uint8_t tgb[2];
    for (int k = 0; k < 2; k++) {
        tgb[k] = (uint8_t)P(&s->pl, i, TP_ME(k, ME_TGT));
        on |= tp->me_p[k] != LD_NONE || tgb[k] != 0;
    }
    if (on) {                                    /* (all off: the ranges are nobody's, and me_in below is not trusted) */
        for (int j = 0; j < 3; j++) {
            ranged |= ps[j] != tc->me_ps[j];
            tc->me_ps[j] = ps[j];
        }
    }
    for (int k = 0; k < 2; k++) {
        if (tp->me_p[k] == LD_NONE && tgb[k] == 0) {  /* (off, and was off) */
            tc->me_in[k][0] = 0xFF;  /* (needed, not a safeguard: a refused target leaves me_p NONE with me_in made; without this
                                      * a later change that makes the target valid reads "same" and is never made) */
            continue;
        }
        int same = !ranged && tc->me_in[k][0] == engine;  /* (the same as the last block's: nothing to make again) */
        tc->me_in[k][0] = (uint8_t)engine;
        for (int f = 0; f < ME_N; f++) {
            const uint8_t x = (uint8_t)P(&s->pl, i, TP_ME(k, f));
            same &= tc->me_in[k][1 + f] == x;
            tc->me_in[k][1 + f] = x;
        }
        if (same)
            continue;
        const int tg = tgb[k];
        const int d = tg && menv_target_ok(par, tg - 1) ? menv_target_par(tg - 1) : LD_NONE;
        const float a = (float)(P(&s->pl, i, TP_ME(k, ME_AMT)) - 64) * (1.0f / 63.0f);
        const int16_t p0 = tp->me_p[k];
        const float a0 = tp->me_amt[k];
        const uint8_t lo0 = tp->me_lo[k], hi0 = tp->me_hi[k];
        tp->me_p[k] = (int16_t)d;
        if (d == LD_NONE) {
            tp->cq_gen += p0 != LD_NONE;         /* (a held voice's parts read what the envelopes write: made again) */
            continue;
        }
        if (d == LD_PITCH) {
            tp->me_amt[k] = a * 1200.0f;         /* (cents: +-12 semitones, as the LFO) */
        } else {
            const tp_info_t *in = tp_info_par(d, par);
            tp->me_amt[k] = a * (float)((in->hi > 127 ? 127 : in->hi) - in->lo);   /* (VOX's BODY: 127's depth, as the LFO) */
            tp->me_lo[k] = in->lo;
            tp->me_hi[k] = in->hi;
        }
        tp->cq_gen += p0 != d || a0 != tp->me_amt[k] || lo0 != tp->me_lo[k] || hi0 != tp->me_hi[k]; /* (the quick path's
                                                  * parts hold what the old target, amount or range wrote; the times and the
                                                  * sustain move the level, which me_mv tells) */
        tp->me_c[k][0] = 1.0f - me_coef(P(&s->pl, i, TP_ME(k, ME_A)), 1.0f); /* (the attack's step: the time's rate) */
        tp->me_c[k][1] = me_coef(P(&s->pl, i, TP_ME(k, ME_D)), 6.9f);
        tp->me_c[k][2] = (float)P(&s->pl, i, TP_ME(k, ME_S)) * (1.0f / 127.0f);
        tp->me_c[k][3] = me_coef(P(&s->pl, i, TP_ME(k, ME_R)), 6.9f);
        tp->me_loop[k] = (uint8_t)(P(&s->pl, i, TP_ME(k, ME_LOOP)) != 0);
    }
}
/* What the track's per-stretch set-up read: the parts (DV_*) to make again since it was last made, 0 when none moved.
 * The knobs are the project's bytes (P's rule: a lock's byte where one is set -- lock_part says which parts those move),
 * and the performance's four offsets beside them. The tempo is the LFO's rate's other input. Cheap parts are read where
 * they are used instead (the LFO's type and its two shape bytes, the engine): they are the loop's own, not the derive's */
static inline int trk_key(synth_t *s, const trk_plan_t *tp, trk_ctl_t *tc, int i)
{
    const uint8_t *p = s->pl.par[i];
    uint32_t *k = tc->d_in, x, w, m;
    int ch;
    x = dk_run(k, p, DK_A0, DK_A1);
    k += DK_W(DK_A0, DK_A1);
    x |= dk_run(k, p, DK_C0, DK_D1);
    k += DK_W(DK_C0, DK_D1);
    if (p[TP_CTYPE] > EF_SAMPLER || tp->lock[TP_CTYPE] != LOCK_NONE)   /* (Insert 1's six: read only while it may
                                               * hold an effect past the character's seven, which ignore them -- a
                                               * change of the effect is range A's or a lock's, so the compare resumes
                                               * with the key moved anyway) */
        x |= dk_run(k, p, DK_E0, DK_E1);
    k += DK_W(DK_E0, DK_E1);
    w = (uint32_t)(uint16_t)tp->perf.cut | (uint32_t)(uint8_t)tp->perf.pan << 16 | (uint32_t)(uint8_t)tp->perf.send1 << 24;
    m = k[0] ^ w;
    k[0] = w;
    w = (dk_word(p + DK_B0) & 0xFFFFu) | (uint32_t)tp->perf.send2 << 16 |
        (tp->perf.mute & 1u) << 24;           /* (mute's bit 1, wet only, is the bus's fade, bus_out_any's) */
    w ^= k[1];
    k[1] ^= w;
    ch = tc->lock_part;
    tc->lock_part = 0;
    if (m | w) {                              /* (a throw, the arp's stereo, the mixer or the level: their own parts) */
        if ((m & 0x00FFFFFFu) | (w & 0x0100FF00u))   /* the performance's cut and pan; the pan, mute's dry bit */
            ch |= DV_VOICE;
        if ((m & 0xFFFF0000u) | (w & 0x00FFFFFFu))   /* its pan and send 1; the level, the pan, send 2 */
            ch |= DV_BUS;
    }
    if (x || tc->d_stale)                     /* (stale: the first stretch, or the kit path wrote the slots behind the
                                               * last derive) */
        ch = DV_ALL;
    tc->d_stale = 0;
    return ch;
}
/* Prepare the track's level, send and pan gains once per stretch. */
static __attribute__((noinline)) void prepare_bus_gains(synth_t *s, int i, int last, int gd, float g)
{
    trk_plan_t *tp = &s->pl.t[i];
    tp->bus_lev = tp_level_gain(P(&s->pl, i, TP_LEVEL)) * (100.0f / 127.0f);
    tp->bus_s1 = fm_clampf((float)(P(&s->pl, i, TP_SEND1) + tp->perf.send1) + (gd == GD_SEND1 ? g : 0.0f), 0.0f, 127.0f) *
                (1.0f / 127.0f);
    tp->bus_s2 = fm_clampf((float)(P(&s->pl, i, TP_SEND2) + tp->perf.send2) + (gd == GD_SEND2 ? g : 0.0f), 0.0f, 127.0f) *
                (1.0f / 127.0f);
    /* The tap divides the bus pair by the sum of its pan gains to recover the pre-pan level. */
    const float p = fm_clampf((pf(&s->pl, i, TP_PAN, tp->ldest, tp->loff[last]) - 64.0f + (float)tp->perf.pan +
                              (gd == GD_PAN ? g : 0.0f)) * (1.0f / 64.0f), -1.0f, 1.0f);
    if (p == 0.0f) {
        tp->bus_pan = 1.41421356f;
    } else {
        float pl, pr;
        qm_sincos_turns((p + 1.0f) * 0.125f, &pr, &pl);
        tp->bus_pan = pl + pr;                   /* (the voices' pan_l, pan_r) */
    }
}

#ifdef PLAT_HOST
/* (the host's) each track posted once a stretch (synth_bus_out): the engine's claims give it (a track's voices one
 * run, its innermost item posted by the core that takes it, a run both cores touch posted once after the wait), and step
 * 7 rewrites them; a second post is the same track's pair summed into the group sink twice, which the audit cannot see
 * (both posts write their own memory). Per synth (host programs hold more than one), the core that posted each track
 * this stretch, 1 + c (0: none): cleared by synth_prepare and by each of the host's synth_render pieces (a piece is
 * one bus stretch, SYN_BUS frames), a core's cleared by the engine's fault path (synth_host_drop_posts: a failed second
 * core's sums dropped whole, its takes posted again), set by synth_bus_out after its call; a second set aborts. A
 * synth never prepared takes the oldest slot */
#define HOST_POST_N 4
HOST_INSTR static const synth_t *host_post_s[HOST_POST_N];
HOST_INSTR static uint8_t host_post_by[HOST_POST_N][NTRK];
HOST_INSTR static unsigned host_post_next;
static uint8_t *host_post_row(const synth_t *s)
{
    unsigned i;
    for (i = 0; i < HOST_POST_N; i++)
        if (host_post_s[i] == s)
            return host_post_by[i];
    i = host_post_next++ % HOST_POST_N;
    host_post_s[i] = s;
    memset(host_post_by[i], 0, NTRK);
    return host_post_by[i];
}
static void host_post_clear(const synth_t *s)
{
    memset(host_post_row(s), 0, NTRK);
}
static void host_post_once(const synth_t *s, int c, int trk)
{
    uint8_t *by = host_post_row(s);
    if (by[trk]) {
        fprintf(stderr, "synth_bus_out: track %d posted twice in one stretch: core %d, after core %d's post\n", trk, c,
                by[trk] - 1);
        abort();
    }
    by[trk] = (uint8_t)(1 + c);
}
/* (the host's) the group sinks' cores (step 6's review hand-off: the sink handed to a post): engine.c registers each
 * of its group sinks as one core's at set-up (synth_host_sink_core: SK_MEL and the drums group's float sink the first
 * core's, SK_C2 the second's), by its pair's left buffer, so a sink built per stretch (the drums group's, on the stack)
 * is the same sink. A post into a sink registered to the other core aborts, armed or not (synth_bus_out, outside the
 * bracket, every host run), and the audit's seam names it (audit_check_sink). An unregistered sink passes: the tests'
 * own, synth_render's */
#define HOST_SINK_N 4
HOST_INSTR static const float *host_sink_l[HOST_SINK_N];
HOST_INSTR static int8_t host_sink_c[HOST_SINK_N];
HOST_INSTR static unsigned host_sink_n;
void synth_host_sink_core(const fq_sink_t *k, int c)
{
    unsigned i;
    for (i = 0; i < host_sink_n; i++)
        if (host_sink_l[i] == k->l) {
            host_sink_c[i] = (int8_t)(c != 0);
            return;
        }
    if (host_sink_n >= HOST_SINK_N) {
        fprintf(stderr, "synth_host_sink_core: more than %d group sinks\n", HOST_SINK_N);
        abort();
    }
    host_sink_l[host_sink_n] = k->l;
    host_sink_c[host_sink_n++] = (int8_t)(c != 0);
}
static int host_sink_core_of(const fq_sink_t *k)   /* its core, -1 unregistered */
{
    unsigned i;
    for (i = 0; k && i < host_sink_n; i++)
        if (host_sink_l[i] == k->l)
            return host_sink_c[i];
    return -1;
}
static void host_sink_core_check(int c, int trk, const fq_sink_t *k)
{
    const int kc = host_sink_core_of(k);
    if (kc >= 0 && kc != c) {
        fprintf(stderr, "synth_bus_out: track %d posted on core %d into core %d's group sink\n", trk, c, kc);
        abort();
    }
}
void synth_host_stretch(const synth_t *s)
{
    host_post_clear(s);
}
void synth_host_drop_posts(const synth_t *s, int core)
{
    uint8_t *by = host_post_row(s);
    int t;
    for (t = 0; t < NTRK; t++)
        if (by[t] == 1 + (core != 0))
            by[t] = 0;
}
#endif

/* the fresh_m fold, out of line so the set-up's own loops keep their registers: each track's highest-index sounding
 * voice with a measured fresh_m is folded into the plan (1/4-weighted, first sample sets) and cleared to 0 so it folds
 * once; a track with none keeps its plan value (the host's setter stands). A voice's fresh_m: -1 owed (its note's
 * first render of 32 frames or more measures it, a direct start's only: voice_render), 0 none */
static __attribute__((noinline)) void fresh_fold(synth_t *s)
{
    int8_t fm[NTRK];
    int k;
    for (k = 0; k < NTRK; k++)
        fm[k] = -1;
    EACH_VOICE(k, sounding(s)) {
        const voice_t *v = &s->v[k];
        if (v->trk < NTRK && v->fresh_m > 0.0f)
            fm[v->trk] = (int8_t)k;
    }
    for (k = 0; k < NTRK; k++)
        if (fm[k] >= 0) {
            const float x = s->v[fm[k]].fresh_m, was = s->pl.t[k].fresh_m;
            s->pl.t[k].fresh_m = was > 0.0f ? was + (x - was) * 0.25f : x;
            s->v[fm[k]].fresh_m = 0.0f;
        }
}
/* synth_prepare's arms that not every song's blocks run, or hardly any block does: out of line, so that synth_prepare (in
 * the RAM code: tools/size_fns.py RAM_MORE) is what every block runs, and they are not */
static __attribute__((noinline)) void scope_note(synth_t *s, uint32_t n)
{
    int k;
    float lo = 0.0f;
    uint32_t f = scope_f + scope_n, a = (f + 1u) >> 1, z = (f + n + 1u) >> 1;
    EACH_VOICE(k, sounding(s))
        if (s->v[k].trk == scope_trk && (lo <= 0.0f || s->v[k].c.freq < lo))
            lo = s->v[k].c.freq;
    for (k = 0; k < TAIL_N; k++)
        if (tail_on(&s->tail[k]) && s->tail[k].trk == scope_trk) {
            const float hz = 440.0f * sy_qexp2((s->tail[k].pit - 69.0f) * (1.0f / 12.0f));
            if (lo <= 0.0f || hz < lo)
                lo = hz;
        }
    for (; a < z; a++)
        scope_ring[0][a & (SCOPE_LEN - 1u)] = scope_ring[1][a & (SCOPE_LEN - 1u)] = 0;
    scope_hz = lo;
    scope_n = n;
    scope_f = f;
    scope_got = lo > 0.0f;                   /* (none sounding: nothing to show, not the ring's last tail) */
}
/* an envelope's coefficient from its knob 0..1 (i: cfg_t env's order) */
static __attribute__((noinline)) float env_num(int i, float x)
{
    return (i & 3) == 0 ? env_rate(env_seconds(x)) : (i & 3) == 2 ? x : env_coef(env_seconds(x));
}
static const uint8_t ENV_P[8] = {TP_A, TP_D, TP_S, TP_R, TP_FA, TP_FD, TP_FS, TP_FR};
static float res_kq(float res) { return 2.0f * sy_qexp2(-res * 4.3f); }   /* Q 0.5 .. 10 */
static float low_cut_k(int hv) { return hv ? sy_coef(FM_TWO_PI * 20.0f * sy_qexp2((float)hv * (LOWCUT_OCT / 127.0f)) * INV_SR) : 0.0f; }
static __attribute__((noinline)) void pan_gains(float pan, float *l, float *r)   /* (a pan past an end is at it) */
{
    pan = fm_minf(fm_maxf(pan, -1.0f), 1.0f);
    if (pan == 0.0f)
        *l = *r = 0.70710678f;                   /* centre: exactly equal */
    else
        qm_sincos_turns((pan + 1.0f) * 0.125f, r, l);
}
/* a key's own place in the image, -1..1, that joins the track's pan: the hybrid's by the key, the pulse's by the voice's place vi,
 * as wide as w; the other engines' the centre */
static __attribute__((noinline)) float note_pan(int engine, int note, int vi, int w)
{
    return engine == EG_HYBRID ? hyb_key_pan(note, w) : engine == EG_PULSE ? pulse_note_pan(vi, w) : 0.0f;
}
/* the parts of a voice's set-up that read destination p (TP_*, LD_PITCH, LD_NONE) of an LFO or a mod envelope, on a voice of
 * engine e: the one list of them. SYNTH_QUICK_CHECK makes the parts left standing too and compares them (cq_check, still_check) */
static int dest_parts(int p, int e)
{
    switch (p) {
    case TP_E1: case TP_E2: case TP_E3: return CP_KNOB;
    case TP_E4: return e == EG_PULSE ? CP_KNOB | CP_GAIN : CP_KNOB;   /* (its key pan's too) */
    case TP_A: case TP_D: case TP_S: case TP_R: return CP_ENV;   /* (no LFO or envelope reaches the filter's four) */
    case TP_CUT: case TP_RES: case TP_FENV: case TP_KTRK: case TP_HPF: return CP_FLT;   /* (the gains follow a moved resonance) */
    case TP_VOLUME: case TP_PAN: return CP_GAIN;
    case TP_X3: return e == EG_HYBRID ? CP_GAIN : 0;
    case LD_PITCH: return CP_PITCH;
    case TP_CAMT: case TP_CTONE: return CP_CHAR;
    default: return 0;
    }
}
/* a parameter's value x (its knob's, 0..127), and the shared LFO's offset g on it, where the plan keeps what is made of it */
static __attribute__((noinline)) void plan_put(const trk_plan_t *tp, voice_plan_t *q, int p, float x, float g)
{
    int k;
    switch (p) {
    case TP_E1: case TP_E2: case TP_E3: case TP_E4:
        q->knob.ek[p - TP_E1] = x;               /* (in range: ek_top, by who calls) */
        break;
    case TP_CUT: q->flt.cut = (x + (float)tp->perf.cut + g) * (8.64385619f / 127.0f); break;
    case TP_RES:
        q->flt.res = (x + g) * (1.0f / 127.0f);
        q->flt.kq = res_kq(fm_clampf(q->flt.res, 0.0f, 1.0f));
        break;
    case TP_FENV: q->flt.fenv = (x - 64.0f) * (6.0f / 64.0f); break;
    case TP_KTRK: q->flt.ktrk = x * (1.0f / 127.0f); break;
    case TP_VOLUME: q->gain.vol = x * (1.0f / 127.0f); break;
    case TP_PAN:
        q->gain.pan = (x - 64.0f + (float)tp->perf.pan + g) * (1.0f / 64.0f);
        pan_gains(q->gain.pan, &q->gain.l, &q->gain.r);
        break;
    default:
        k = midi_cc_of(p);                       /* (its place in ENV_P) */
        if (k >= 0)
            q->env.c[k] = env_num(k, x * (1.0f / 127.0f));
        break;
    }
}
/* a track's knobs as its voices take them (voice_plan_t), when one moved (mv: a bit for each place of the voice key that
 * did): the envelopes' numbers, the resonance's, the low cut's and the pan's gains each from their own byte alone */
static __attribute__((noinline)) void voice_plan(synth_t *s, int i, uint32_t mv)
{
    static const uint8_t PUT[] = {TP_E1, TP_E2, TP_E3, TP_E4, TP_CUT, TP_FENV, TP_KTRK, TP_VOLUME};   /* (one product each) */
    trk_plan_t *tp = &s->pl.t[i];
    voice_plan_t *q = &tp->set;
    int k;
    for (k = 0; k < 8; k++)
        if (mv >> (VK_ENV + k) & 1u)
            q->env.c[k] = env_num(k, (float)P(&s->pl, i, ENV_P[k]) * (1.0f / 127.0f));
    for (k = 0; k < (int)sizeof PUT; k++)
        plan_put(tp, q, PUT[k], k < 4 ? fm_minf((float)P(&s->pl, i, PUT[k]), ek_top(&s->pl, i, PUT[k]))
                                      : (float)P(&s->pl, i, PUT[k]), 0.0f);   /* (a foreign lock value stays in range) */
    if (mv >> VK_RES & 1u)
        plan_put(tp, q, TP_RES, (float)P(&s->pl, i, TP_RES), 0.0f);
    if (mv & (1u << VK_PAN | 1u << VK_PPAN))
        plan_put(tp, q, TP_PAN, (float)P(&s->pl, i, TP_PAN), 0.0f);
    k = P(&s->pl, i, TP_FTYPE);
    q->flt.ftype = (uint8_t)(k < NFT ? k : FT_LP24);
    if (mv >> VK_HPF & 1u) {
        q->flt.hpf = (uint8_t)P(&s->pl, i, TP_HPF);
        q->flt.hpk = low_cut_k(q->flt.hpf);
    }
    q->flt.mute = tp->perf.mute & 1u;
}
/* what a track's key makes, when it moved: the held voices' key and the engine's knobs (DV_VOICE) */
static __attribute__((noinline)) void track_voice(synth_t *s, int i)
{
    trk_plan_t *tp = &s->pl.t[i];
    trk_ctl_t *tc = &s->tc[i];
    int k;
    {   /* a held voice's key: made again only when a byte one reads moved (not a player's knob, or an
         * envelope's time: those are this stretch's set-up's, not the quick path's) */
        uint8_t vsig[VK_N];
        uint32_t vch = tc->v_sig[0] == 0xFFu ? ~0u : 0u;   /* (synth_init: none made yet, so all of them) */
        for (k = 0; k < CQ_N; k++)
            vsig[k] = (uint8_t)P(&s->pl, i, CQ_P[k]);
        for (k = 0; k < LK_N; k++)
            vsig[CQ_N + k] = (uint8_t)P(&s->pl, i, LK_P[k]);
        vsig[VK_PCUT] = (uint8_t)tp->perf.cut;
        vsig[VK_PCUT + 1] = (uint8_t)((uint16_t)tp->perf.cut >> 8);
        vsig[VK_PPAN] = tp->perf.pan;
        vsig[VK_MUTE] = tp->perf.mute & 1u;          /* (bit 1, wet only, is the bus's, not the voice's) */
        vsig[VK_HPF] = (uint8_t)P(&s->pl, i, TP_HPF); /* (the low cut: a held voice follows it) */
        for (k = 0; k < VK_N; k++) {
            vch |= (uint32_t)(vsig[k] != tc->v_sig[k]) << k;
            tc->v_sig[k] = vsig[k];
        }
        if (vch) {
            tp->cq_gen++;
            voice_plan(s, i, vch);
        }
    }
    {
        int kch = 0;
        for (k = 0; k < 8; k++) {
            const uint8_t b = (uint8_t)P(&s->pl, i, KB_P[k]);
            kch |= b != tp->kb[k];
            tp->kb[k] = b;
        }
        tp->kb_gen = (uint8_t)(tp->kb_gen + kch);
    }
}
/* and the LFO's numbers and the mod envelopes' (DV_MOD) */
static __attribute__((noinline)) void track_mod(synth_t *s, int i, int type, int lx, int lx2, int engine)
{
    trk_plan_t *tp = &s->pl.t[i];
    trk_ctl_t *tc = &s->tc[i];
    int k;
    const int lx_was = tp->lx_on ? tp->ldest : LD_NONE; /* (the control past the four the last stretch moved) */
    tc->d_dph = (type == LT_PUMP ? 0.0f : synth_lfo_hz(P(&s->pl, i, TP_LSPEED), s->pl.bpm)) * CHUNK_S;
    tc->d_amt = (float)P(&s->pl, i, TP_LAMT);
    tc->d_vib = tc->d_vol = 0.0f;
    tp->ldest = LD_NONE;
    tp->lx_on = 0;
    tc->lscale = 0.0f;
    tp->lf_in = tp->lf_out = 0.0f;
    if (type == LT_WAVE || type == LT_DRIFT) {
        int d = engine == EG_MIDI ? midi_lfo_knob(lx > 8 ? 8 : lx)   /* (a MIDI track's: its knobs, the bend) */
                : lx < 4 ? LD_TP[P(&s->pl, i, TP_LDEST) & 3][lx]
                : lfo_ext(s->pl.par[i], P(&s->pl, i, TP_LDEST) & 3, lx - 4);
        tp->ldest = (int16_t)d;
        if (engine == EG_MIDI) {
            tc->lscale = 1.0f;           /* (0..127: as a CC) */
        } else if (d >= 0) {
            const tp_info_t *in = tp_info(d, engine);
            /* the range capped at 127: an envelope time's hi is ENV_HI (146, the long times by hand only), and
             * every value up to 127 keeps what it meant -- upstream fa088b9 scales by 146, ours keeps 127's
             * depth (RESON-8's choice) */
            tp->lx_on = (uint8_t)(lx >= 4 && !lfo_ins_knob(d));   /* (an insert's knob: the bus reads it,
                                          * synth_prepare's busmv, and ring's and tape's tone char_prep through
                                          * pf -- no voice's overlay) */
            tp->lx_lo = in->lo;
            tp->lx_hi = (uint8_t)(in->hi > 127 ? 127 : in->hi);
            tc->lscale = (float)(tp->lx_hi - in->lo) * (1.0f / 127.0f);
        } else if (d == LD_PITCH) {
            tc->lscale = 1.0f;
        }
        if (type == LT_DRIFT)
            fade_secs(lx2, &tp->lf_in, &tp->lf_out);
    } else if (type == LT_WOBBLE) {
        fade_secs(lx, &tp->lf_in, &tp->lf_out);
        tc->d_vib = (tc->d_amt - 64.0f) * (100.0f / 63.0f);              /* cents */
        tc->d_vol = ((float)P(&s->pl, i, TP_LDEST) - 64.0f) * (1.0f / 63.0f);
    }
    tp->cq_gen += lx_was != (tp->lx_on ? tp->ldest : LD_NONE); /* (ours: a part it moved, left or moved to another
                                              * control, is made again on a held voice; the key above has no LFO
                                              * route in it) */
    me_prepare(s, i, engine);
    k = P(&s->pl, i, TP_CTYPE);
    tp->still = (uint8_t)(tp->me_p[0] == LD_NONE && tp->me_p[1] == LD_NONE ? (eg_synth(engine) ? engine : EG_HYBRID) : 0);
    if (tp->lx_on && tp->still)                  /* (the hybrid's key pan is a gain made of the knob: the whole way) */
        tp->still = (uint8_t)(tp->still == EG_HYBRID && tp->ldest == TP_X3 ? 0 : tp->still | STILL_EXT);
    if (type == LT_WOBBLE)
        lx = CP_PITCH | (P(&s->pl, i, TP_LDEST) == 64 ? 0 : CP_GAIN);   /* (a vibrato alone: its gain 1 - 0 * w) */
    else
        lx = type == LT_PUMP ? CP_GAIN : tp->lx_on ? 0 : dest_parts(tp->ldest, eg_synth(engine) ? engine : EG_HYBRID);
    tp->mv = (uint8_t)(k < NCT && EFX[k].voice && P(&s->pl, i, TP_CMIX) != 0 ? lx | CP_RUN    /* (char_prep's own test) */
                                                                             : lx & ~CP_CHAR);
    k = tp->ldest;
    if (tp->mv && (k < 0 || k == TP_CUT || (k >= TP_E1 && k <= TP_E4 && !(lx & CP_GAIN))))
        tp->mv |= CP_LONE;
}
/* a running LFO's value for each chunk of the stretch */
static __attribute__((noinline)) void track_lfo(trk_plan_t *tp, trk_ctl_t *tc, int nck, int type, int lx, int lx2)
{
    const float dph = tc->d_dph, amt = tc->d_amt, vib = tc->d_vib, vol = tc->d_vol;
    int k;
    for (k = 0; k < nck; k++) {
        float ph, val = 0.0f, pitch = 0.0f, gain = 1.0f;
        ph = tc->lfo_ph + dph;
        if (ph >= 1.0f) {
            ph -= 1.0f;
            tc->lfo_sh = frand(&tc->rng);    /* a fresh sample on every cycle */
        }
        tc->lfo_ph = ph;
        switch (type) {
        case LT_WAVE:                       /* (shape 4, random: the cycle's sample held, the 101's S&H) */
            val = (lx2 == 4 ? tc->lfo_sh : lfo_wave_value(lx2, ph)) * (amt - 64.0f) * (127.0f / 63.0f) * tc->lscale;
            break;
        case LT_DRIFT: {                    /* a wander: slews to each cycle's sample within a quarter cycle */
            float sm = fm_minf(4.0f * dph, 1.0f);
            tc->lfo_sm += (tc->lfo_sh - tc->lfo_sm) * sm;
            val = (0.5f + 0.5f * tc->lfo_sm) * amt * tc->lscale;
            break;
        }
        case LT_WOBBLE: {
            float w = lfo_wave_trem(lx2, ph);
            pitch = w * vib;
            gain = vol >= 0.0f ? 1.0f - vol * (0.5f - 0.5f * w) : 1.0f + vol * (0.5f + 0.5f * w);
            break;
        }
        case LT_PUMP: {
            if (tc->duck_hold > 0.0f)
                tc->duck_hold -= CHUNK_S;
            else
                tc->duck *= sy_decay(6.9f * CHUNK_S / env_seconds((float)lx * (1.0f / 127.0f)));
            gain = 1.0f - amt * (1.0f / 127.0f) * tc->duck;
            break;
        }
        default: break;
        }
        tp->loff[k] = val;
        tp->lpitch[k] = pitch;
        tp->lgain[k] = gain;
    }
}
/* a track's two inserts told again (gd, g: the shared LFO's destination and offset) */
static __attribute__((noinline)) void track_ins(synth_t *s, int i, int last, int gd, float g)
{
    trk_plan_t *tp = &s->pl.t[i];
    /* Insert 1 (its ten, INS1_ID: any effect of the catalog since landing 3 of 90) and Insert 2 (TP_I2EF ..
     * TP_I2X4), read where their fields are: through the locks (P), each knob through pf so the track's
     * LFO reaches it when it is the LFO's destination (lfo_ins_knob). Insert 1's first knob also takes the
     * shared LFO's offset (GD_CHAR) and, while it holds a character type, h1's own knob that is the
     * character's amount (PIP's CRUNCH: an instrument's knob must not move a delay's time). A mix of 0 is the
     * one true bypass (the voice path's rule too); an effect past the catalog (a corrupt store's) is none,
     * as the page's slot_ef reads it, so a bus stage never claims the pool for an effect the page refuses */
    /* Insert 2 (the page's ten ids, TP_I2EF .. TP_I2X4): a bus stage only -- the catalog's voice entries
     * (ring, tape) are Insert 1's, so a stored byte that names one (a corrupt store) reads as no effect here:
     * a voice entry is a stage synth_bus_out skips and char_prep never reads, a dead Insert 2 reported held. So
     * its slot's numbers come from the track's own parameters, every block, and a lock reaches them through P as
     * it does Insert 1's. A mix of 0 is no stage at all, as Insert 1's. The slot runs in synth_bus_out beside
     * Insert 1: after the voices, before the level and the sends' taps, so the sends hear it.
     * A synth track's alone: a kit's two slots are the engine's to tell (synth_kit_set, render_sub), and a MIDI
     * track has no sound, so a byte a track kept from another kind must not reach its slot and claim the pool
     * for a stage nothing runs (the review, round 1) */
    if (eg_synth(P(&s->pl, i, TP_ENGINE))) {
        /* Insert 1's slot is told here too (the bus only renders while the track sounds, so a track that has
         * never played -- or one edited while silent -- would otherwise keep a selection nobody reads, and
         * the overload guard's SHED mask would name the wrong tracks). The bytes' rules are ins_tell's,
         * which a kit's synth_kit_set shares; a synth track's slots are no pair's, so a mark a kit left on
         * them is cleared here (a kit's ring on Insert 1, now a synth's: the voices run it, and
         * synth_bus_out must skip it) */
        uint8_t i1[NTP_INS2], i2[NTP_INS2];
        int q;
        for (q = 0; q < NTP_INS2; q++) {
            i1[q] = (uint8_t)P(&s->pl, i, INS1_ID[q]);
            i2[q] = (uint8_t)P(&s->pl, i, TP_I2EF + q);
        }
        i1[IN_K1] = (uint8_t)fm_clampf(pf(&s->pl, i, TP_CAMT, tp->ldest, tp->loff[last]) +
                                       (gd == GD_CHAR ? g : 0.0f) +
                                       (i1[IN_EF] <= EF_SAMPLER ? h1_char_amt(s, i) : 0.0f), 0.0f, 127.0f);
        for (q = IN_K2; q <= IN_K3; q++)
            i1[q] = (uint8_t)pf(&s->pl, i, INS1_ID[q], tp->ldest, tp->loff[last]);
        for (q = IN_K1; q <= IN_K3; q++)
            i2[q] = (uint8_t)pf(&s->pl, i, TP_I2EF + q, tp->ldest, tp->loff[last]);
        ins_own_extras(i1, s->pl.par[i], INS1_ID);
        ins_own_extras(i2, s->pl.par[i], 0);
        ins_tell((efx_slot_t *)(void *)s->sl[i][0], (efx_slot_t *)(void *)s->sl[i][1], i1, i2, 0);
    } else if (P(&s->pl, i, TP_ENGINE) != EG_DRUMLINE) {
        /* a MIDI track's: no sound, so no stage. A kit's slots are not told here: the engine tells them
         * (render_sub: synth_kit_set from the kit's bytes, or none for a kit with no unit), so a kit's
         * selection is left as it set it */
        efx_slot_t *s2 = (efx_slot_t *)(void *)s->sl[i][1];
        static const uint8_t none[4] = {0, 0, 0, 0};
        if (efx_slot_ef(s2) != EF_OFF) {      /* (the stage the track held as a synth: gone) */
            efx_slot_set(s2, EF_OFF, 0, none);
            efx_slot_extras(s2, none);
        }
        /* and the run it claimed goes back here: nothing runs this slot any more (it is off, so a synth's
         * tail ringing past the change runs nothing through synth_bus_out either), so its effect would never
         * fade out and efx_slot_alloc would keep the run for
         * ever -- a synth's 33-block lush stayed claimed on a track that became a kit, 2 free blocks of 35
         * (the review, round 2). Free is idempotent: a slot that holds nothing gives nothing back */
        efx_slot_free(s2);
        /* (and Insert 1 is no stage of a MIDI track's either -- so a slot that kept a synth's selection is
         * cleared here, which is what the SHED mask reads) */
        if (efx_slot_ef((efx_slot_t *)(void *)s->sl[i][0]) != EF_OFF)
            efx_slot_set((efx_slot_t *)(void *)s->sl[i][0], EF_OFF, 0, none);
    }
}
#ifdef SYNTH_QUICK_CHECK
/* (the host's check of the parts a stretch left standing) made anyway: a plan, a control or a slot that changes had an
 * input its part's lock or key leaves out */
HOST_INSTR static unsigned long dv_hits;
static void dv_report(void)
{
    fprintf(stderr, "SYNTH_QUICK_CHECK: %lu set-ups with a part left standing, all checked\n", dv_hits);
}
static void derive_check(synth_t *s, int i, int ch, int busmv, int last, int gd, float g, int type, int lx, int lx2,
                         int engine)
{
    HOST_INSTR static trk_plan_t p;
    HOST_INSTR static trk_ctl_t c;
    HOST_INSTR static uint8_t sl[2][EFX_SLOT_BYTES];
    const int all = (ch & DV_ALL) == DV_ALL;   /* (busmv: DV_BUS, DV_INS, what this stretch made of the bus) */
    p = s->pl.t[i];
    c = s->tc[i];
    memcpy(sl, s->sl[i], sizeof sl);
    if (!(ch & DV_VOICE))
        track_voice(s, i);
    if (!(ch & DV_MOD))
        track_mod(s, i, type, lx, lx2, engine);
    if (!(busmv & DV_BUS))
        prepare_bus_gains(s, i, last, gd, g);
    if (!(busmv & DV_INS))
        track_ins(s, i, last, gd, g);
    if (P(&s->pl, i, TP_CTYPE) <= EF_SAMPLER) {   /* (trk_key: a character ignores Insert 1's six, so they may lag in
                                                   * its slot) */
        s->sl[i][0][IN_K3 - IN_K1] = sl[0][IN_K3 - IN_K1];
        memcpy(s->sl[i][0] + 4, sl[0] + 4, 4);    /* (efx.c struct efx_slot: the knobs, then the extras) */
    }
    memcpy(s->tc[i].me_in, c.me_in, sizeof c.me_in);   /* (an envelope's mark, made or not made: me_prepare's own) */
    if (memcmp(&p, &s->pl.t[i], sizeof p) || memcmp(&c, &s->tc[i], sizeof c) || memcmp(sl, s->sl[i], sizeof sl)) {
        fprintf(stderr, "SYNTH_QUICK_CHECK: track %d (engine %d): a part of its set-up left standing (%d, bus %d) had "
                "moved\n", i, engine, ch, busmv);
        abort();
    }
    if (!all && !dv_hits++)
        atexit(dv_report);
}
#endif

/* the part of a bus the shared LFO's destination gd adds to (-1: none of it) */
static inline int glfo_bus(int gd) { return gd < 0 ? 0 : gd == GD_CHAR ? DV_INS : DV_BUS; }
void synth_prepare(synth_t *s, uint32_t n)
{
    int i, k, nck = 0, mt = synth_mod.trk;
    uint32_t snd = 0, set, idle;
    const voice_t *mv = 0;
    const uint8_t *gp = s->pl.par[SY_GLFO_TRK];
    const int groute = (gp[TP_LX] & 15) | (gp[TP_LX2] & 15) << 4;
    int last;
#ifdef SYNTH_COUNT
    {
        int f = 0;
        for (i = 0; i < NVOICE; i++)
            f += (s->v[i].fresh & 2) != 0;
        sc_fresh[f]++;
    }
#endif
    uint32_t off = (SY_CHUNK - s->pos) % SY_CHUNK;
#ifdef PLAT_HOST
    host_post_clear(s);                          /* (a new stretch: no track posted yet) */
#endif
    core_own[0].clk = core_own[1].clk = synth_clock;   /* (the cores' clock for this stretch's renders: the set-up's,
                                                  * so a render reads no global for it -- core_own_t) */
    s->pl.wt = synth_wt;                         /* (the frames tables for this stretch's renders: eng_chunk's) */
    s->pl.vox = synth_vox;                       /* (the glottal table for this stretch's renders: vox_chunk's) */
    if (hyb_gen != hyb_seen)                     /* (the registry moved: a load and a compare a stretch, else) */
        hyb_seen = hyb_tab_fill(&hyb_tab);
    for (; off < n && nck < NCK; off += SY_CHUNK)
        nck++;
    s->pl.nck = (uint8_t)(nck ? nck : 1);
    last = s->pl.nck - 1;
    s->pl.gmask = (uint8_t)(gp[TP_LTYPE] ? groute : 0);
    glfo_prepare(s, nck);
    h1_clocks(s, n);
    for (k = 0; k < NTRK; k++)
        s->lead[k] = -1;
    __builtin_memset(s->grp, 0, sizeof s->grp);  /* (four stores, no call) */
    tail_sweep(s);
    set = sounding(s);
    EACH_VOICE(k, set) {
        voice_t *v = &s->v[k];
        if (v->trk >= NTRK)
            continue;
        if (v->steal_phase == 1)                 /* a steal pending: its pulse cost from this stretch's plan, the one the
                                                  * render that may end its fade reads (voice_steal takes it; a track
                                                  * that left the pulse prices 0) */
            v->pend_pcost = (uint16_t)pulse_cost_of(s, v->trk);
        else if (v->trk == mt && v->steal_phase != 3 && (!mv || v->age > mv->age))
            mv = v;                              /* MOD VIEW's track's newest */
        s->grp[k] = (uint8_t)(v->trk + 1);       /* the bus's grouping */
        if (s->lead[v->trk] < 0)
            s->lead[v->trk] = (int8_t)k;
        snd |= 1u << v->trk;
        if (v->cost_m > 0.0f)                    /* a track's cost, written here and only here: the sounding voice of the
                                                  * highest index that has one (a fixed rule: with two cores, whichever
                                                  * voice rendered last would be placement), else unchanged */
            s->pl.t[v->trk].cost_m = v->cost_m;
    }
    for (k = 0; k < TAIL_N; k++) {               /* the slots, on their tracks' buses with the voices */
        tail_t *z = &s->tail[k];
        z->ck = 0;
        if (!tail_on(z))
            continue;
        s->grp[NVOICE + k] = (uint8_t)(z->trk + 1);
        if (s->lead[z->trk] < 0)
            s->lead[z->trk] = (int8_t)(NVOICE + k);
        snd |= 1u << z->trk;
    }
    if (LOAD_PRICE_START)
        fresh_fold(s);
    idle = ~set;                                 /* (the voices free to lead a tail) */
    for (i = 0; i < NTRK; i++) {   /* a synth track's bus rings out (upstream's ins_tail and slot_awake): after its last
                                    * voice, a hold of 0.1 s while Insert 2 is set to an effect (or Insert 1 to one past
                                    * the character's seven: ins1_tails), then while either still rings (efx_slot_rings:
                                    * a running delay or reverb awake, or a fade -- so an insert turned off while it
                                    * rings renders its fade). A free silent voice leads
                                    * its group: rendered as every voice (no samples, its chunk clock on with the
                                    * others), so the bus renders the slots, the level and the sends' taps on a pair of
                                    * zeros. A kit's tail is the engine's (synth_kit_ring), a MIDI track has no sound */
        const trk_plan_t *tp = &s->pl.t[i];
        trk_sink_t *tk = &s->tk[i];
        const efx_slot_t *i1 = (const efx_slot_t *)(const void *)s->sl[i][0];
        const efx_slot_t *i2 = (const efx_slot_t *)(const void *)s->sl[i][1];
        const int eng = P(&s->pl, i, TP_ENGINE), set = efx_slot_ef(i2) != EF_OFF;
        int ring, t1;
        if (eng == EG_DRUMLINE || eng == EG_MIDI)
            continue;
        tk->bus_tail = 0;
        if (snd >> i & 1u) {
            tk->kit_hold = set || efx_slot_ef(i1) > EF_SAMPLER ? KIT_HOLD_N : 0;
            continue;
        }
        t1 = ins1_tails(i1, tk->kit_hold != 0);   /* (Insert 1 rings out too: landing 3 of 90, option C) */
        ring = (set && tk->kit_hold) || efx_slot_rings(i2) || t1;
        tk->kit_hold = n >= tk->kit_hold ? 0 : (uint16_t)(tk->kit_hold - n);
        if (!ring) {
            tk->wetq = tp->perf.mute & 2u ? 255u : 0u; /* (the mixer's wet only: an idle track gets no bus_out_any call to move
                                                        * it, so it stands at its target and the first note's dry is cut, or
                                                        * whole, from its first sample) */
            continue;
        }
        k = first_voice(idle);
        if (k < NVOICE) {
            idle &= ~VBIT(k);
            s->grp[k] = (uint8_t)(i + 1);
            s->lead[i] = (int8_t)k;
            tk->bus_tail = (uint8_t)!t1;         /* (Insert 2 alone, synth_bus_out skipping Insert 1, unless Insert 1
                                                  * rings out: ins1_tails) */
            snd |= 1u << i;                      /* (the bus stays on: a level turned on the tail glides) */
        }
    }
    if (scope_trk >= 0) {   /* the scope: the track's lowest sounding note's pitch; this stretch's places cleared in both
                             * rings (a place begun by the last stretch, an odd frame count, kept) */
        scope_note(s, n);
    }
    for (i = 0; i < NTRK; i++) {
        trk_plan_t *tp = &s->pl.t[i];
        trk_sink_t *tk = &s->tk[i];
        trk_ctl_t *tc = &s->tc[i];
        int type = P(&s->pl, i, TP_LTYPE), lx = P(&s->pl, i, TP_LX), lx2 = P(&s->pl, i, TP_LX2), engine = P(&s->pl, i, TP_ENGINE);
        /* what this stretch's set-up reads: the knobs (through their locks), the performance's offsets and the tempo. A
         * stretch where none of it moved keeps what the last one made -- the LFO's values, the bus's gains, the
         * character's four bytes and the inserts -- and tells the held voices nothing (cq_gen); a moved key makes them
         * again. Whatever the key says still runs: the LFO's phase and its per-chunk slots, the performance pitch's
         * ramp, the meters and the bus grouping */
        const int ch = trk_key(s, tp, tc, i) | (s->pl.bpm != s->d_bpm ? DV_MOD : 0);   /* (the tempo: the LFO's rate) */
        if (ch & DV_VOICE)
            track_voice(s, i);
        if (ch & DV_MOD)
            track_mod(s, i, type, lx, lx2, engine);
        if (ch & DV_INS)                         /* (a tape's bytes are Insert 1's) */
            tp->chr_gen++;
        if (tk->post_m > 0.0f)
            tp->post_m = tk->post_m;             /* (the sink's measured post cost, copied each stretch; the host's setter
                                                  * is not clobbered when nothing was measured) */
        const float dph = tc->d_dph;
        float pk = 0.0f;
        {   /* the performance pitch: from the last stretch's value to this one's over the chunks (one stretch
             * behind, smooth); a note on the track since: at its value at once */
            float to = (float)tp->perf.pitch_c;
            tp->pb_base = tc->pb_snap ? to : tc->pb_last;
            tp->pb_step = (to - tp->pb_base) / (float)s->pl.nck;
            tp->pb_base = to - tp->pb_step * (float)s->pl.nck; /* (the last chunk exactly at the value) */
            tc->pb_last = to;
            tc->pb_snap = 0;
        }
        if (type == LT_OFF && tc->lslot_off) {   /* the slots stand: the phase on as below (its draws too) */
            for (k = 0; k < nck; k++) {
                float ph = tc->lfo_ph + dph;
                if (ph >= 1.0f) {
                    ph -= 1.0f;
                    tc->lfo_sh = frand(&tc->rng);
                }
                tc->lfo_ph = ph;
            }
#ifdef SYNTH_QUICK_CHECK
            for (k = 0; k < NCK; k++)            /* (what the long way leaves for LT_OFF, every slot) */
                if (tp->loff[k] != 0.0f || tp->lpitch[k] != 0.0f || tp->lgain[k] != 1.0f) {
                    fprintf(stderr, "SYNTH_QUICK_CHECK: track %d's LFO slots not 0 / 0 / 1 when skipped\n", i);
                    abort();
                }
#endif
        } else
            track_lfo(tp, tc, nck, type, lx, lx2);
        if (type != LT_OFF)
            tc->lslot_off = 0;
        else if (!tc->lslot_off) {               /* (off: every slot written, not only this stretch's: a longer one
                                                  * later reads past nck) */
            for (k = nck; k < NCK; k++) {
                tp->loff[k] = 0.0f;
                tp->lpitch[k] = 0.0f;
                tp->lgain[k] = 1.0f;
            }
            tc->lslot_off = 1;
        }
        {   /* the bus's gains (synth_bus_out): the level and the two sends, once for the whole track. The shared LFO's
             * send offsets are the block's last chunk's (as upstream's bus_prepare: the sends stand across the block) */
            const int gd = (groute >> i & 1) && s->pl.goff[last] != 0.0f ? glfo_dest(gp) : -1;
            const float g = gd >= 0 ? s->pl.goff[last] : 0.0f;
            const uint8_t on = (uint8_t)(snd >> i & 1u);
            /* the gains and the inserts, each made again when the key moved it, or when an LFO whose offset it adds moved:
             * this track's own offset when its destination is one of the reads below, and the shared LFO's, which only
             * the four below add (a route on the pitch, the cutoff, the resonance or the volume does not reach the bus:
             * it is compared as none) */
            const int gdb = gd == GD_SEND1 || gd == GD_SEND2 || gd == GD_PAN || gd == GD_CHAR ? gd : -1;
            const float gv = gdb >= 0 ? g : 0.0f;
            int busmv = ch & (DV_BUS | DV_INS);
            if (engine == EG_H1 && (ch & DV_KNOB))
                busmv |= DV_INS;
            if (gdb != tc->d_gd || gv != tc->d_goff)   /* (the one it adds to now, and the one it leaves) */
                busmv |= glfo_bus(gdb) | glfo_bus(tc->d_gd);
            if (tp->ldest >= 0 && tp->loff[last] != tc->d_loff) {
                if (tp->ldest == TP_PAN || tp->ldest == TP_SEND1 || tp->ldest == TP_SEND2)
                    busmv |= DV_BUS;
                else if (lfo_ins_knob(tp->ldest))      /* (an insert's knob: both told again, a block's cost paid only
                                                        * while the LFO is on one -- spec §5) */
                    busmv |= DV_INS;
            }
            if (busmv) {
                tc->d_gd = (int8_t)gdb;
                tc->d_goff = gv;
                tc->d_loff = tp->loff[last];
                if (busmv & DV_BUS)
                    prepare_bus_gains(s, i, last, gd, g);
                if (busmv & DV_INS)
                    track_ins(s, i, last, gd, g);
            }
#ifdef SYNTH_QUICK_CHECK
            derive_check(s, i, ch, busmv, last, gd, g, type, lx, lx2, engine);
#endif
            if (on & !tc->bus_on)                /* (a bus that was silent starts at its level: no ramp to it) */
                tk->bus_lev_cur = tp->bus_lev;
            tc->bus_on = on;
        }
        pk = tk->bus_pk;                         /* the meter: the track's own output, as its bus gave it (after
                                                  * the inserts and the level: synth_bus_out) */
        tk->bus_pk = 0.0f;
        {
            uint32_t q = (uint32_t)(fm_minf(pk, 2.0f) * 16383.5f), old = synth_peak[i];
            old = old - (old >> 4);              /* the fall: about 1/16 a block */
            synth_peak[i] = (uint16_t)(q > old ? q : old);
        }
    }
    s->d_bpm = s->pl.bpm;                        /* (the key's tempo term: read the same stretch by every track) */
    if (mt < NTRK)
        mod_publish(s, mv, mt);
    for (k = 0; k < NVOICE; k++)
        s->v[k].ck = 0;
    s->pos = (uint16_t)((s->pos + n) % SY_CHUNK);
}

/* ------------------------------------------------------ the character --- */
/* the character stage's chunk values (synth.h CT_*): c.cx[] from the four knobs, the LFO's offset on the
 * amount, and the note's frequency (ring). The state (cz) starts from 0 when the type changes. */
static inline float sat_c(float x)               /* a soft saturation (tanh-like, cubic): flat at +-1 from |x| = 1.5 */
{
    x = fm_minf(fm_maxf(x, -1.5f), 1.5f);
    return x - x * x * x * (4.0f / 27.0f);
}
static float ch_lp_hz(float t) { return 400.0f * sy_qexp2(t * 5.64385619f); }      /* tone 0..1: 400 Hz .. 20 kHz */
static float ch_pivot_hz(float a) { return 150.0f * sy_qexp2(a * 5.32192809f); }   /* amount 0..1: 150 Hz .. 6 kHz */
static float ch_alpha(float hz) { return hz >= 19000.0f ? 1.0f : sy_coef(FM_TWO_PI * hz * INV_SR); }
static float ch_tape_hz(float t) { return 1500.0f * sy_qexp2(t * 3.585f); }        /* tone 0..1: 1.5 .. 18 kHz */
static float ch_smp_hz(float t) { return 2000.0f * sy_qexp2(t * 3.322f); }         /* tone 0..1: 2 .. 20 kHz */
static float ch_smp_rate(float a) { return 26040.0f * fm_exp2f(-a * 1.243f); }      /* lint_qm: a hold's clock (5.2) */
/* (amount 0..1: 26 .. 11 kHz; precise, as the crush's levels and rate: a quantiser's steps and a hold's instants move
 * with any change of the number, so a cheap form's error comes out as a different pattern of steps, not as its size) */
#define CH_DC (FM_TWO_PI * 12.0f * INV_SR)       /* the DC blocker's one-pole: 12 Hz */
#define CH_REF 0.7f                              /* the drive keeps the level of a peak here (an engine's, about) */
#define CH_FOLD 0.6f                             /* the fold's level once it folds (a folded wave's RMS: about a saw's) */
#define CH_RING_SLEW 0.135f                      /* the ring's amount glides, a chunk's step: about 10 ms (a turned knob
                                                  * clicked: the depth stepped at once) */
/* the ring's amount a, glided from was (its last) unless it starts (*run 0: a new note or type; then 1). Upstream
 * also ramps the two gains across the chunk from cx[4] / cx[6]: those are saved a line before char_coefs writes them,
 * so the ramp never runs (its slopes are always 0), and this port leaves it out — the glide is what removes the click,
 * and the measured waveform is the same either way */
static __attribute__((noinline)) float ring_glide(float a, float was, float *run)
{
    if (*run == 0.0f) {
        *run = 1.0f;
        return a;
    }
    was += (a - was) * CH_RING_SLEW;
    return fm_fabsf(a - was) < 0.002f ? a : was;
}
/* the type's values from the amount and tone (0..1) and the note's frequency (ring). tc: the tone as -1..1,
 * 0 at 64 exactly (the page prints it so: the fold's bias, the crush's balance, the tilt) */
static void char_coefs(int type, float a, float t, float freq, float *x)
{
    float tc = fm_clampf((t * 127.0f - 64.0f) * (1.0f / 63.0f), -1.0f, 1.0f);
    switch (type) {
    case CT_DRIVE: {                             /* gain 0.25 .. 32 (-12 .. +30 dB), made up at CH_REF */
        float g = 0.25f * sy_qexp2(a * 7.0f);
        x[0] = g;
        x[1] = CH_REF / sat_c(g * CH_REF) * (1.0f - 0.25f * a);   /* (squarer as it drives: a little less) */
        x[2] = ch_alpha(ch_lp_hz(t));
        break;
    }
    case CT_FOLD: {                              /* sin(pi/2 (g x + bias)): g 0.3 .. 8, the bias +-1 */
        float g = 0.3f * sy_qexp2(a * 4.74f), b = tc;
        x[0] = g * 0.25f;                        /* (in turns) */
        x[1] = fm_maxf(CH_FOLD, 2.0f / (FM_PI * g));   /* small g: linear, unity; large: about the input's level */
        x[3] = b * 0.25f;
        x[4] = qm_sin_turns(b * 0.25f);          /* the output at x = 0: taken off, so silence stays silent */
        x[5] = CH_DC;
        break;
    }
    case CT_CRUSH: {                             /* bits 16 .. 3 and the rate / 1 .. / 45, by the balance */
        float wb = fm_minf(1.0f, 1.0f + tc), wr = fm_minf(1.0f, 1.0f - tc);
        float q = fm_exp2f(15.0f - a * wb * 13.0f);   /* lint_qm: a quantiser's levels (5.2) */
        x[0] = q;
        x[1] = 1.0f / q;
        x[2] = fm_exp2f(-a * wr * 5.5f);              /* lint_qm: a hold's rate (5.2) */
        break;
    }
    case CT_RING: {                              /* x (1 - d + d sin): the level made up for the depth */
        int k = (int)(t * 127.0f + 0.5f) >> 3;   /* (as tp_text_par prints it) */
        float w = fm_minf(freq * RING_R[k < 0 ? 0 : k > 15 ? 15 : k] * INV_SR, 0.45f);   /* (turns) */
        float m = qm_rsqrt((1.0f - a) * (1.0f - a) + 0.5f * a * a);
        x[0] = (1.0f - a) * m;
        x[1] = a * m;
        float c, s, u;                           /* the sine as a rotating phasor: cz[4] + i cz[5] (its */
        qm_sin_res_cos(w, &s, &c);
        u = qm_renorm(c * c + s * s);            /* cosine by the deviation form, which keeps a low ring's pitch; the */
        x[2] = c * u;                            /* rotation of unit length to a float's rounding, since it turns a */
        x[3] = s * u;                            /* whole stretch between the phasor's renormalisations) */
        x[5] = CH_DC;
        break;
    }
    case CT_TAPE: {                              /* the drive's curve, gentler; a two-pole roll-off; the wow's depth */
        float g = 0.5f * sy_qexp2(a * 4.0f);
        x[0] = g;
        x[1] = CH_REF / sat_c(g * CH_REF) * (1.0f - 0.15f * a);
        x[2] = ch_alpha(ch_tape_hz(t));
        x[3] = 2.0f + 8.0f * a;                  /* cents (voice_chunk) */
        break;
    }
    case CT_SAMPLER: {                           /* rate and bits by the amount; the input and output filters */
        float r = ch_smp_rate(a), q = fm_exp2f(13.0f - 3.0f * a);   /* lint_qm: a quantiser's levels (5.2) */   /* (14 .. 11 bits: a voice sits well under 0 dB) */
        x[0] = q;
        x[1] = 1.0f / q;
        x[2] = r * INV_SR;
        x[3] = ch_alpha(0.45f * r);
        x[4] = ch_alpha(ch_smp_hz(t));
        break;
    }
    case CT_TILT: {                              /* lows x 2^-tilt, highs x 2^tilt about the pivot */
        float tl = tc;
        x[0] = ch_alpha(ch_pivot_hz(a));
        x[1] = sy_qexp2(-tl);
        x[2] = sy_qexp2(tl);
        break;
    }
    default:
        break;
    }
}
/* the character the track's voices run: the five level-dependent types (drive, fold, crush, tilt, sampler) run on the
 * track's bus, once for the summed, post-amp, post-pan pair (synth_bus_out's Insert 1, char_bus) -- the designed sound
 * change. A voice runs only a type whose catalog row is a `voice` one: ring, whose sine is the note's own pitch, and tape,
 * whose wow bends it (efx.h EFX[].voice) */
static inline int char_voiced(const synth_plan_t *pl, int trk)
{
    const int type = P(pl, trk, TP_CTYPE);
    return type >= NCT || P(pl, trk, TP_CMIX) == 0 || !EFX[type].voice ? CT_OFF : type;
}
static void char_prep(const synth_plan_t *pl, voice_t *v, int dest, float off, float gch, float h1o) /* (gch: the shared LFO on
                                                  * the amount; h1o: an h1 knob that is the amount, PIP's CRUNCH, in
                                                  * amount bytes from its default) */
{
    cfg_t *c = &v->c;
    int trk = v->trk, type = char_voiced(pl, trk), mix = P(pl, trk, TP_CMIX), i;
    float a = 0.0f;
    if (type != CT_OFF)
        a = fm_clampf(pf(pl, trk, TP_CAMT, dest, off) + gch + h1o, 0.0f, 127.0f) * (1.0f / 127.0f);
    if (type == CT_CRUSH && a == 0.0f)           /* (crush at 0: 16 bits at the full rate, nothing heard: off, and the
                                                  * voice keeps the one-pass loop; h1's PIP skips its crunch too) */
        type = CT_OFF;
    if (type != c->ctype) {
        for (i = 0; i < 8; i++)
            v->cz[i] = 0.0f;
        c->ctype = (uint8_t)type;
    }
    if (type == CT_OFF)
        return;
    c->cx[7] = fm_minf((float)mix, 127.0f) * (1.0f / 127.0f);
    {   /* (the coefficients cost exps: made again only when what they come from moved) */
        float t = fm_minf(pf(pl, trk, TP_CTONE, dest, off), 127.0f) * (1.0f / 127.0f), f = type == CT_RING ? c->freq : 0.0f;
        if (type == CT_RING) {                   /* (cz[6]: 0 a new note or type, so it starts where it is) */
            a = ring_glide(a, c->cin[0], &v->cz[6]);
        }
        if (type != c->cin_type || a != c->cin[0] || t != c->cin[1] || f != c->cin[2]) {
            char_coefs(type, a, t, c->freq, c->cx);
            c->cin_type = (uint8_t)type;
            c->cin[0] = a;
            c->cin[1] = t;
            c->cin[2] = f;
        }
    }
    if (type == CT_RING) {                       /* the phasor back to unit length, once a chunk (or at 1 + 0i) */
        float re = v->cz[4], im = v->cz[5], r2 = re * re + im * im, g = r2 > 0.5f ? qm_renorm(r2) : 0.0f;
        v->cz[4] = g > 0.0f ? re * g : 1.0f;
        v->cz[5] = im * g;
    }
}

/* the Character page's picture (synth.h) */
float char_picture(const uint8_t *par, float u)
{
    int type = par[TP_CTYPE] < NCT ? par[TP_CTYPE] : CT_OFF;
    float a = (float)(par[TP_CAMT] & 127) * (1.0f / 127.0f), t = (float)(par[TP_CTONE] & 127) * (1.0f / 127.0f);
    float wet = (float)(par[TP_CMIX] & 127) * (1.0f / 127.0f), x[8], d = u, y = u;
    char_coefs(type, a, t, 220.0f, x);
    switch (type) {
    case CT_DRIVE: case CT_TAPE: y = sat_c(u * x[0]) * x[1]; break;
    case CT_FOLD: y = (qsin_any(u * x[0] + x[3]) - x[4]) * x[1]; break;
    case CT_CRUSH: case CT_SAMPLER: {            /* a cycle of 200 samples, held and quantised */
        float hold = 1.0f / x[2], n = fm_floorf(u * 200.0f / hold) * hold;
        d = 0.9f * fm_sin_turns(u);                                                   /* lint_qm: drawn, not heard */
        y = fm_floorf(0.9f * fm_sin_turns(n * (1.0f / 200.0f)) * x[0] + 0.5f) * x[1];   /* lint_qm: drawn, not heard */
        break;
    }
    case CT_RING: {                              /* two cycles of a sine, times the modulator (its peak at 1) */
        int k = (par[TP_CTONE] & 127) >> 3;
        d = fm_sin_turns(2.0f * u);                                                   /* lint_qm: drawn, not heard */
        y = d * (x[0] + x[1] * fm_sin_turns(2.0f * u * RING_R[k])) / (x[0] + x[1]);   /* lint_qm: drawn, not heard */
        break;
    }
    case CT_TILT: {                              /* the response, 50 Hz .. 20 kHz: dB / 6 */
        float w = 50.0f * fm_exp2f(u * 8.64385619f) / ch_pivot_hz(a), w2 = w * w;   /* lint_qm: drawn, not heard */
        d = 0.0f;
        y = 3.01029996f * fm_log2f((x[1] * x[1] + x[2] * x[2] * w2) / (1.0f + w2)) * (1.0f / 6.0f);   /* lint_qm: drawn */
        break;
    }
    default: return u;
    }
    return d + wet * (y - d);
}

/* one sample of one side through the stage: d dry, back the mix of it and the effect. lp / dc: that side's
 * states; mod: the ring's gain this sample; upd: the crush's hold takes a new sample */
SY_INLINE float char_one(float d, const int type, float c0, float c1, float c2, float c3, float c4, float c5, float wet,
                         float *lp, float *dc, float mod, int upd)
{
    float y;
    switch (type) {
    case CT_DRIVE:
        y = sat_c(d * c0) * c1;
        *lp += c2 * (y - *lp);
        y = *lp;
        break;
    case CT_FOLD:
        y = (qsin_any(d * c0 + c3) - c4) * c1 + d * 0.0f;   /* (0 for a number; a NaN stays one for the block check, which
                                                          * the device's copex sine would hide) */
        *dc += c5 * (y - *dc);
        y -= *dc;
        break;
    case CT_CRUSH:
        if (upd)
            *lp = fm_floorf(d * c0 + 0.5f) * c1;
        y = *lp;
        break;
    case CT_RING:                                /* (a sine times its own pitch has DC: blocked) */
        y = d * mod;
        *dc += c5 * (y - *dc);
        y -= *dc;
        break;
    case CT_TILT:
        *lp += c0 * (d - *lp);
        y = *lp * c1 + (d - *lp) * c2;
        break;
    case CT_TAPE:                                /* lp, dc: the roll-off's two poles */
        y = sat_c(d * c0) * c1;
        *lp += c2 * (y - *lp);
        *dc += c2 * (*lp - *dc);
        y = *dc;
        break;
    default:
        y = d;
        break;
    }
    (void)c4;
    return d + wet * (y - d);
}
SY_INLINE void char_loop(const float *cx, float *cz, float *xl, float *xr, int k, const int type, const int stereo,
                         const int whole)
{
    const float c0 = cx[0], c1 = cx[1], c2 = cx[2], c3 = cx[3], c4 = cx[4], c5 = cx[5], wet = whole ? 1.0f : cx[7];
    /* a mono pass has no right side, and ph / qi are the ring's and the crush's: what the type does not use is neither read
     * nor written back (a voice's tape: cz[4..5] are its wow's) */
    const int turn = type == CT_RING || type == CT_CRUSH || type == CT_SAMPLER;
    float z0 = cz[0], z1 = stereo ? cz[1] : 0.0f, z2 = cz[2], z3 = stereo ? cz[3] : 0.0f;
    float ph = turn ? cz[4] : 0.0f, qi = turn ? cz[5] : 0.0f;
    int j;
    if (type == CT_SAMPLER) {                    /* z0 / z1 the input filter, z2 / z3 the held sample, z6 / z7 the output's */
        float z6 = cz[6], z7 = cz[7];
        for (j = 0; j < k; j++) {
            int upd;
            ph += c2;
            upd = ph >= 1.0f;
            if (upd)
                ph -= 1.0f;
            z0 += c3 * (xl[j] - z0);
            if (upd)
                z2 = fm_floorf(z0 * c0 + 0.5f) * c1;
            z6 += c4 * (z2 - z6);
            xl[j] += wet * (z6 - xl[j]);
            if (stereo) {
                z1 += c3 * (xr[j] - z1);
                if (upd)
                    z3 = fm_floorf(z1 * c0 + 0.5f) * c1;
                z7 += c4 * (z3 - z7);
                xr[j] += wet * (z7 - xr[j]);
            }
        }
        cz[0] = fm_flush(z0);
        cz[1] = fm_flush(z1);
        cz[2] = z2;
        cz[3] = z3;
        cz[4] = ph;
        cz[6] = fm_flush(z6);
        cz[7] = fm_flush(z7);
        return;
    }
    if (type == CT_TAPE && !stereo) {            /* a voice's: two samples a turn (a taken branch costs the FM-1 about 7
                                                  * cycles, and its values all stay in registers) */
#ifdef __clang__
#pragma clang loop unroll_count(2)
#endif
        for (j = 0; j < k; j++)
            xl[j] = char_one(xl[j], CT_TAPE, c0, c1, c2, c3, c4, c5, wet, &z0, &z2, 0.0f, 0);
        cz[0] = fm_flush(z0);
        cz[2] = fm_flush(z2);
        return;
    }
    for (j = 0; j < k; j++) {
        float mod = 0.0f;
        int upd = 0;
        if (type == CT_RING) {                   /* (ph, qi): the phasor, turned a step */
            float nr = ph * c2 - qi * c3;
            qi = ph * c3 + qi * c2;
            ph = nr;
            mod = c0 + c1 * qi;
        } else if (type == CT_CRUSH) {
            ph += c2;
            if (ph >= 1.0f) {
                ph -= 1.0f;
                upd = 1;
            }
        }
        xl[j] = char_one(xl[j], type, c0, c1, c2, c3, c4, c5, wet, &z0, &z2, mod, upd);
        if (stereo)
            xr[j] = char_one(xr[j], type, c0, c1, c2, c3, c4, c5, wet, &z1, &z3, mod, upd);
    }
    cz[0] = fm_flush(z0);
    cz[2] = fm_flush(z2);
    if (stereo) {
        cz[1] = fm_flush(z1);
        cz[3] = fm_flush(z3);
    }
    if (turn) {
        cz[4] = ph;
        cz[5] = qi;
    }
}
static void char_stage(const float *cx, float *cz, int type, float *xl, float *xr, int k)   /* a kit's pair (char_bus) */
{
    switch (type) {
    case CT_DRIVE: char_loop(cx, cz, xl, xr, k, CT_DRIVE, 1, 0); break;
    case CT_FOLD: char_loop(cx, cz, xl, xr, k, CT_FOLD, 1, 0); break;
    case CT_CRUSH: char_loop(cx, cz, xl, xr, k, CT_CRUSH, 1, 0); break;
    case CT_RING: char_loop(cx, cz, xl, xr, k, CT_RING, 1, 0); break;
    case CT_TILT: char_loop(cx, cz, xl, xr, k, CT_TILT, 1, 0); break;
    case CT_TAPE: char_loop(cx, cz, xl, xr, k, CT_TAPE, 1, 0); break;
    case CT_SAMPLER: char_loop(cx, cz, xl, xr, k, CT_SAMPLER, 1, 0); break;
    default: break;
    }
}
/* a voice's stage. Its loops are in the RAM code, so only the types a voice runs have one: ring and tape, the catalog's
 * `voice` rows (EFX[].voice, which char_prep reads); the other five run on the track's bus. A type that gets a `voice`
 * row needs its loop here too: without it the host stops, and tests/host/efx_test.c fails (synth_char_voiced) */
#ifdef PLAT_HOST
int synth_char_voiced(int type) { return type == CT_RING || type == CT_TAPE; }
#endif
SY_INLINE void char_voice(const float *cx, float *cz, int type, float *x, int k0, int k)
{
#ifdef PLAT_HOST
    if (type != CT_OFF && !synth_char_voiced(type)) {
        fprintf(stderr, "char_voice: no loop for type %d\n", type);
        abort();
    }
#endif
    for (; k > 0; k -= k0, x += k0, k0 = k < SUB ? k : SUB) {   /* (k0 to the next sub-block's start: flt_pass's) */
        if (type == CT_RING)
            char_loop(cx, cz, x, x, k0, CT_RING, 0, 0);
        else if (type == CT_TAPE)
            char_loop(cx, cz, x, x, k0, CT_TAPE, 0, 0);
    }
}

/* the pair's stage with its mix whole (cx[7] 1: a slot's, which runs it wet and mixes outside it; char_bus's alone, in
 * the flash): wet a constant 1 in the loop, so `d + wet (y - d)` is `d + (y - d)` -- a multiply by 1 is the number
 * itself: the same samples, a multiply a side fewer */
static void char_stage_whole(const float *cx, float *cz, int type, float *xl, float *xr, int k)
{
    switch (type) {
    case CT_DRIVE: char_loop(cx, cz, xl, xr, k, CT_DRIVE, 1, 1); break;
    case CT_FOLD: char_loop(cx, cz, xl, xr, k, CT_FOLD, 1, 1); break;
    case CT_CRUSH: char_loop(cx, cz, xl, xr, k, CT_CRUSH, 1, 1); break;
    case CT_RING: char_loop(cx, cz, xl, xr, k, CT_RING, 1, 1); break;
    case CT_TILT: char_loop(cx, cz, xl, xr, k, CT_TILT, 1, 1); break;
    case CT_TAPE: char_loop(cx, cz, xl, xr, k, CT_TAPE, 1, 1); break;
    case CT_SAMPLER: char_loop(cx, cz, xl, xr, k, CT_SAMPLER, 1, 1); break;
    default: break;
    }
}

/* tape's stage on the pair with its mix whole (a slot's: the master's and a send's tape, efx.c), a function of its own in
 * the RAM code (size_fns.py RAM_SETS: the master tape's per-sample path); char_bus calls it from the flash through a
 * pointer. char_stage_whole's own tape case, so the same samples */
static __attribute__((noinline)) void char_tape_whole(const float *cx, float *cz, float *xl, float *xr, int k)
{
    char_loop(cx, cz, xl, xr, k, CT_TAPE, 1, 1);
}

/* a kit's character (synth.h char_bus): the stage on the kit's summed pair, its mix the caller's */
void char_bus(chbus_t *c, const uint8_t *par, float *l, float *r, int n, int mix)
{
    int type = par[TP_CTYPE] < NCT ? par[TP_CTYPE] : CT_OFF, i;
    float a, t;
    if (mix <= 0)
        return;                                  /* (the whole dry: no stage at all, and its states are left as they are) */
    if (mix > 127)
        mix = 127;
    if (type != c->type) {                       /* another type: its states start clean */
        for (i = 0; i < 8; i++)
            c->cz[i] = 0.0f;
        c->type = (uint8_t)type;
        c->cin_type = 0xFFu;
    }
    if (type == CT_OFF)
        return;
    a = (float)(par[TP_CAMT] & 127) * (1.0f / 127.0f);
    t = (float)(par[TP_CTONE] & 127) * (1.0f / 127.0f);
    if (type == CT_RING) {                       /* (the voices' glide, char_prep: a step a block here) */
        a = ring_glide(a, c->cin[0], &c->cz[6]);
    }
    if (type != c->cin_type || a != c->cin[0] || t != c->cin[1]) {
        char_coefs(type, a, t, KIT_RING_HZ, c->cx);
        c->cin_type = (uint8_t)type;
        c->cin[0] = a;
        c->cin[1] = t;
    }
    c->cx[7] = (float)mix * (1.0f / 127.0f);
    if (type == CT_RING) {                       /* the phasor back to unit length (char_prep) */
        float re = c->cz[4], im = c->cz[5], r2 = re * re + im * im, g = r2 > 0.5f ? qm_renorm(r2) : 0.0f;
        c->cz[4] = g > 0.0f ? re * g : 1.0f;
        c->cz[5] = im * g;
    }
    if (c->cx[7] == 1.0f && type == CT_TAPE)
        char_tape_whole(c->cx, c->cz, l, r, n);
    else if (c->cx[7] == 1.0f)
        char_stage_whole(c->cx, c->cz, type, l, r, n);
    else
        char_stage(c->cx, c->cz, type, l, r, n);
}

/* ------------------------------------------------------------ the chunk --- */
static void voice_pitch(voice_t *v)
{
    v->c.freq = 440.0f * fm_exp2f((v->pitch_cur - 69.0f + v->c.pitch_off * 0.01f) * (1.0f / 12.0f));   /* lint_qm: amplified (5.2) */
    /* (precise: the naive engines' aliased partials multiply a pitch's error by their harmonic, so 2.9e-6 read as cents
     * on pulse and lofi where fastmath's 3e-7 does not; once a chunk a voice) */
    if (v->c.freq > 18000.0f)
        v->c.freq = 18000.0f;
}

#ifdef SYNTH_QUICK_CHECK
/* (the host's check of voice_chunk's quick path) what its long way writes, before and after: the same, or abort */
typedef struct {
    float ek[4], e[4], co[8], cut_oct, fenv_oct, kq, kres, gl, gr, pan[3], hpk;
    uint8_t ftype, mute;
} cq_snap_t;
static void cq_take(const voice_t *v, cq_snap_t *q)
{
    const cfg_t *c = &v->c;
    memset(q, 0, sizeof *q);
    memcpy(q->ek, c->ek, sizeof q->ek);
    memcpy(q->e, c->e, sizeof q->e);
    memcpy(q->co, c->env, sizeof q->co);
    q->cut_oct = c->cut_oct; q->fenv_oct = c->fenv_oct; q->kq = c->kq; q->kres = c->kres;
    q->gl = c->gl; q->gr = c->gr;
    q->hpk = c->hpk;
    q->pan[0] = v->pan_in; q->pan[1] = v->pan_l; q->pan[2] = v->pan_r;
    q->ftype = c->ftype; q->mute = c->mute;
}
HOST_INSTR static unsigned long cq_hits, cq_all, cq_all4, cq_knob4;
__attribute__((destructor)) static void cq_report(void)
{
    if (cq_all)
        fprintf(stderr, "SYNTH_QUICK_CHECK: %lu of %lu chunk parts quick, all checked; %lu refreshes skipped, checked; "
                "%lu frequencies kept as a knob moved, checked\n", cq_hits, cq_all, cq_all4, cq_knob4);
}
static void cq_check(const voice_t *v, const cq_snap_t *before, int parts)
{
    cq_snap_t now;
    cq_take(v, &now);
    cq_hits += (unsigned long)((parts & 1) + (parts >> 1 & 1) + (parts >> 2 & 1) + (parts >> 3 & 1));
    if ((parts & 1 && (memcmp(now.ek, before->ek, sizeof now.ek) || memcmp(now.e, before->e, sizeof now.e))) ||
        (parts & 2 && memcmp(now.co, before->co, sizeof now.co)) ||
        (parts & 4 && (memcmp(&now.cut_oct, &before->cut_oct, 4 * sizeof(float)) || now.hpk != before->hpk ||
                       now.ftype != before->ftype || now.mute != before->mute)) ||
        (parts & 8 && (memcmp(&now.gl, &before->gl, 4 * sizeof(float)) || memcmp(now.pan, before->pan, sizeof now.pan)))) {
        const float *a = (const float *)(const void *)before, *b = (const float *)(const void *)&now;
        unsigned j;
        fprintf(stderr, "SYNTH_QUICK_CHECK: voice %d (track %d, engine %d) changed on the quick path (parts %d)\n", v->vi,
                v->trk, v->engine, parts);
        for (j = 0; j < sizeof now / sizeof(float); j++)
            if (memcmp(a + j, b + j, sizeof(float)))
                fprintf(stderr, "  word %u: %g -> %g\n", j, (double)a[j], (double)b[j]);
        abort();
    }
}
#endif
/* the parameters a voice reads through the locks it was given (voice_chunk's lk, lk2): the track's own, or with a mod
 * envelope running a copy with the envelopes' values in it (me_chunk). The same rules as P and pf */
static inline int Pl(const uint8_t *lk, const uint8_t *lk2, const synth_plan_t *pl, int trk, int p)
{
    uint8_t l = p < NTP_LOCK ? lk[p] : tp_lock2_at(p) >= 0 ? lk2[tp_lock2_at(p)] : LOCK_NONE;
    return l != LOCK_NONE ? l : pl->par[trk][p];
}
static inline float pfl(const uint8_t *lk, const uint8_t *lk2, const synth_plan_t *pl, int trk, int p, int dest, float off)
{
    float x = (float)Pl(lk, lk2, pl, trk, p);
    if (p == dest)
        x = fm_clampf(x + off, 0.0f, ek_top(pl, trk, p));
    return x;
}
/* the mod envelopes' step a chunk (me_prepare's coefficients): their targets' values into a copy of the track's locks
 * (ml, lock then lock2; *lk and *lk2 then point into it), as a lock would set them; their pitch's offset returned, cents.
 * Each envelope's bit in the voice's me_mv: the byte it wrote is not the last chunk's (me_was; pitch: its level moved).
 * The copy is made only when a byte written is not the track's own (a read of its lock or its knob gives the same), and
 * an envelope off at level 0 takes no env_step (its result is its own) */
static __attribute__((noinline)) float me_chunk(const synth_plan_t *pl, voice_t *v, uint8_t *ml, const uint8_t **lk,
                                                const uint8_t **lk2)
{
    const trk_plan_t *tp = &pl->t[v->trk];
    float pitch = 0.0f;
    int copied = 0, mv = 0;
#ifdef __clang__
#pragma clang loop unroll(disable)
#endif
    for (int i = 0; i < 2; i++) {
        env_t *e = &v->me[i];
        const int d = tp->me_p[i];
        const float before = e->level;
        if (d == LD_NONE)
            continue;
        if (e->stage != ENV_OFF || e->level != 0.0f) {
            env_step(e, tp->me_c[i][0], tp->me_c[i][1], tp->me_c[i][2], tp->me_c[i][3]);
            if (tp->me_loop[i] && e->stage == ENV_SUSTAIN && v->held)
                e->stage = ENV_ATTACK;           /* (LOOP: up again from where it is) */
        }
        if (d == LD_PITCH) {
            mv |= (e->level != before) << i;
            pitch += e->level * tp->me_amt[i];
        } else {
            const int at = d < NTP_LOCK ? d : NTP_LOCK + tp_lock2_at(d);
            const int own = at < NTP_LOCK ? tp->lock[at] : tp->lock2[at - NTP_LOCK]; /* (the track's byte, not the overlay's) */
            const int was = own != LOCK_NONE ? own : pl->par[v->trk][d];
            const int base = copied && ml[at] != LOCK_NONE ? ml[at] : was;
            const float hi = d == TP_E2 ? fm_minf((float)tp->me_hi[i], ek_top(pl, v->trk, d)) : (float)tp->me_hi[i];
            const int b = (int)(fm_clampf((float)base + e->level * tp->me_amt[i], (float)tp->me_lo[i], hi) + 0.5f);
            if (!copied && b != was) {
                for (int j = 0; j < NTP_LOCK; j++)
                    ml[j] = tp->lock[j];
                for (int j = 0; j < NTP_LOCK2; j++)
                    ml[NTP_LOCK + j] = tp->lock2[j];
                copied = 1;
                *lk = ml;
                *lk2 = ml + NTP_LOCK;
            }
            if (copied)
                ml[at] = (uint8_t)b;
            mv |= (b != v->me_was[i]) << i;
            v->me_was[i] = (uint8_t)b;
        }
    }
    v->me_mv = (uint8_t)mv;
    return pitch;
}
/* the parts an envelope that moved this chunk (its byte did, its level on the pitch) moves */
static int me_part(const trk_plan_t *tp, const voice_t *v)
{
    int m = 0;
    for (int k = 0; k < 2; k++)
        if (v->me_mv >> k & 1)
            m |= dest_parts(tp->me_p[k], v->engine);
    return m;
}
/* the LFO on a control past its module's four (trk_plan_t lx_on): the value into the voice's copy of the locks, as a mod
 * envelope's (the same copy, when one runs: its value is the base). Upstream's lfo_lock on our lock / lock2 */
static __attribute__((noinline)) void lfo_lock(const synth_plan_t *pl, const trk_plan_t *tp, int trk, uint8_t *ml, const uint8_t **lk,
                                               const uint8_t **lk2, float off)
{
    const int d = tp->ldest, at = d < NTP_LOCK ? d : NTP_LOCK + tp_lock2_at(d);
    if (*lk != ml) {
        for (int j = 0; j < NTP_LOCK; j++)
            ml[j] = tp->lock[j];
        for (int j = 0; j < NTP_LOCK2; j++)
            ml[NTP_LOCK + j] = tp->lock2[j];
        *lk = ml;
        *lk2 = ml + NTP_LOCK;
    }
    ml[at] = (uint8_t)(int)(fm_clampf((float)(ml[at] != LOCK_NONE ? ml[at] : pl->par[trk][d]) + off, (float)tp->lx_lo,
                                      (float)tp->lx_hi) + 0.5f);
}
/* a voice's eight engine knobs through an overlay (an envelope's or the LFO's copy of the locks), so not the plan's kb */
static __attribute__((noinline)) void knobs_overlaid(uint8_t *kb, const uint8_t *lk, const uint8_t *lk2,
                                                     const synth_plan_t *pl, int trk)
{
    for (int i = 0; i < 8; i++)
        kb[i] = (uint8_t)Pl(lk, lk2, pl, trk, KB_P[i]);
}
/* the parts of a chunk made from the plan that the shared LFO moves by its destination (GD_*, -1 none now) */
static inline int glfo_part(int gd)
{
    return gd == GD_CUT || gd == GD_RES ? CP_FLT : gd == GD_PAN || gd == GD_VOL ? CP_GAIN : 0;
}
#define P(pl, trk, p) Pl(lk, lk2, pl, trk, p)    /* (voice_chunk reads its locks through lk, lk2) */
#define pf(pl, trk, p, dest, off) pfl(lk, lk2, pl, trk, p, dest, off)
/* the frequency and the engine's increments: when the pitch or a knob moved (or every 4th chunk: the organ's pitch
 * wobble and phasor trim); knit's and rayon's second pages: when they moved */
static __attribute__((noinline)) void chunk_pitch(voice_t *v)
{
    cfg_t *c = &v->c;
    int i;
    float pin = v->pitch_cur + c->pitch_off * 0.01f;
    /* (rated-320 2026-11-04) the every-4th refresh skipped where nothing it is made from moved since the last (the
     * pitch's two terms apart: a glide's last bits), except where the prep reads more: bellows (its pitch wobble,
     * the phasors' trim), slice (the tempo), cane and rayon (their runs' state). The same values the refresh would
     * make (SYNTH_QUICK_CHECK compares them) */
    const int every4 = (v->nchunk & 3) == 0;
    const int force4 = every4 && (v->pitch_cur != v->pc_in || c->pitch_off != v->po_in);
    int moved = pin != v->pitch_in || v->fresh || force4;
    for (i = 0; i < 4 && !moved; i++)
        moved = c->e[i] != v->e_in[i];
    if (moved) {
        /* (a knob alone moved -- a glide to a lock, on every voice still ringing -- with both of the pitch's terms
         * where the last refresh had them: voice_pitch reads no knob, and the frequency is its own alone, so it
         * would make the one it made. The knobs are kept, so the next chunk's test is the one it was) */
        const int pitch_moved = v->fresh || force4 || pin != v->pitch_in || v->pitch_cur != v->pc_in ||
                                c->pitch_off != v->po_in;
        v->pitch_in = pin;
        v->pc_in = v->pitch_cur;
        v->po_in = c->pitch_off;
        for (i = 0; i < 4; i++)
            v->e_in[i] = c->e[i];
        if (pitch_moved)
            voice_pitch(v);
#ifdef SYNTH_QUICK_CHECK
        else {                               /* (the frequency kept: what voice_pitch would make, the same?) */
            const float f0 = c->freq;
            cq_knob4++;
            voice_pitch(v);
            if (memcmp(&f0, &c->freq, sizeof f0)) {
                fprintf(stderr, "SYNTH_QUICK_CHECK: voice %d (engine %d): a knob moved, freq %g -> %g\n", v->vi,
                        v->engine, (double)f0, (double)c->freq);
                abort();
            }
        }
#endif
    }
#ifdef SYNTH_QUICK_CHECK
    else if (every4) {                       /* (the refresh skipped: what it would have made, the same?) */
        cfg_t c0 = *c;
        voice_t v0 = *v;
        cq_all4++;
        voice_pitch(v);
        if (memcmp(&c0, c, sizeof c0) || memcmp(v0.o, v->o, sizeof v0.o)) {
            unsigned j;
            fprintf(stderr, "SYNTH_QUICK_CHECK: voice %d (engine %d): its prep made other values\n", v->vi, v->engine);
            for (j = 0; j < 20; j++)
                if (memcmp(&c0.ex[j], &c->ex[j], 4))
                    fprintf(stderr, "  ex[%u] %g -> %g\n", j, (double)c0.ex[j], (double)c->ex[j]);
            for (j = 0; j < sizeof v0.o / sizeof v0.o[0]; j++)
                if (memcmp(&v0.o[j], &v->o[j], 4))
                    fprintf(stderr, "  o[%u] %g -> %g\n", j, (double)v0.o[j], (double)v->o[j]);
            if (c0.freq != c->freq)
                fprintf(stderr, "  freq %g -> %g\n", (double)c0.freq, (double)c->freq);
            abort();
        }
    }
#endif
}
/* the tape's wow and flutter on the chunk's pitch (char_coefs: cx[3] cents) */
static __attribute__((noinline)) void tape_wow(voice_t *v)
{
    cfg_t *c = &v->c;
    v->cz[4] = wrap1(v->cz[4] + 0.55f * (float)SY_CHUNK * INV_SR);
    v->cz[5] = wrap1(v->cz[5] + 6.1f * (float)SY_CHUNK * INV_SR);
    c->pitch_off += c->cx[3] * c->cx[7] * (qm_sin_turns(v->cz[4]) + 0.25f * qm_sin_turns(v->cz[5]));
}
/* what a chunk's set-up leaves for the engine's own chunk and the character's */
typedef struct {
    const uint8_t *kb;                /* eng_chunk's */
    int dest;                         /* char_prep's three */
    float off, gch;
    uint8_t own_kb[8];
} chunk_set_t;
/* a chunk's parameters into c, whatever moved: k the plan's chunk slot */
static inline void chunk_set(const synth_plan_t *pl, voice_t *v, int k, chunk_set_t *out)
{
    const trk_plan_t *tp = &pl->t[v->trk];
    cfg_t *c = &v->c;
    int trk = v->trk, dest = tp->ldest, i;
    float lenv = 1.0f, off, lg, vol, pan, vg, res, mpitch = 0.0f;
    const uint8_t *lk = tp->lock, *lk2 = tp->lock2; /* the locks this voice reads (P, pf below): the track's, or with a mod
                                                  * envelope running theirs and its values (me_chunk) */
    uint8_t mlk[NTP_LOCK + NTP_LOCK2];
    int mp = 0;
    const uint8_t *gp = pl->par[SY_GLFO_TRK];
    const int groute = (gp[TP_LX] & 15) | (gp[TP_LX2] & 15) << 4;
    const float g = groute >> trk & 1 ? pl->goff[k] : 0.0f;  /* the shared LFO on this track (synth.h GD_*) */
    const int gd = g != 0.0f ? glfo_dest(gp) : -1;
    /* the LFO's fade envelope: this voice's time since its note */
    if (tp->lf_in > 0.0f)
        lenv = fm_minf(v->tsec / tp->lf_in, 1.0f);
    else if (tp->lf_out > 0.0f)
        lenv = fm_maxf(1.0f - v->tsec / tp->lf_out, 0.0f);
    v->tsec += CHUNK_S;
    off = tp->loff[k] * lenv;
    lg = 1.0f - (1.0f - tp->lgain[k]) * lenv;
    /* a voice of another engine than its track's now (a tail ringing past a preset or engine change) keeps its own
     * engine's knobs: the track's new E and X bytes mean something else to it, and a mod envelope's target is of the
     * track's engine: it takes no overlay */
    const int te = P(pl, trk, TP_ENGINE), own = (eg_synth(te) ? te : EG_HYBRID) == v->engine;
    if (own && (tp->me_p[0] != LD_NONE || tp->me_p[1] != LD_NONE)) {
        mpitch = me_chunk(pl, v, mlk, &lk, &lk2);
        mp = me_part(tp, v);
    } else {
        v->me_mv = 0;
        v->me_was[0] = v->me_was[1] = 0xFF;      /* (no byte of the chunks before is this chunk's to compare with) */
    }
    if (tp->lx_on && dest >= 0) {                /* the LFO on a control past its module's four: through the overlay, not
                                                  * pf's dest (no pf below reads it); its part takes the long way, as
                                                  * an envelope's that moves (me_part). A voice of another engine: none */
        if (own) {
            lfo_lock(pl, tp, trk, mlk, &lk, &lk2, off);
            mp |= dest_parts(dest, v->engine);
        }
        dest = LD_NONE;
    }
    /* the quick path, part by part: each stands when nothing it reads moved; the LFO (dest, the gain) and the shared
     * LFO (gp_mv: the part it moves now, and the one it moved the chunk before, which goes back) move only their own
     * part's values */
    const int gp_now = glfo_part(gd), mv = mp | tp->mv | gp_now | v->gl_part;
    const int same = !v->fresh && (v->cq_ok & 4) && v->cq_trk == v->trk && v->cq_gen == tp->cq_gen &&
                     v->pitch == v->cq_pitch && v->vel == v->cq_vel;
    const int q_knobs = same && (v->cq_ok & 1) && !(mv & CP_KNOB);
    const int q_env = same && !(mv & CP_ENV);
    /* (h1: a knob can be the cutoff and the resonance, so the filter stands only while the knobs do: settled, unmoved,
     * no LFO -- or, for an instrument whose knobs are neither (every one but TIDE and INK: h1_knob_off is +0 then, and
     * adding it changes no bit), while they glide too, as every voice still ringing does to a lock: KOI's SINK locked note by
     * note. The track's X1, which picks the instrument, is in the voice's key) */
    const int q_flt = same && (v->cq_ok & 2) && !(mv & CP_FLT) &&
                      (v->engine != EG_H1 || q_knobs || !h1_knob_flt(P(pl, trk, TP_X1)));
    const float kres_was = c->kres;
    int st = v->cq_ok;
#ifdef SYNTH_QUICK_CHECK
    cq_snap_t cq_before;
    cq_all += 4;
    cq_take(v, &cq_before);
#define CQ_DO(q) ((void)(q), 1)                  /* (every part made, cq_check compares the ones that would stand) */
#else
#define CQ_DO(q) (!(q))
#endif
    if (CQ_DO(q_knobs) && own) {
        st |= 1;
        int gm = v->fresh ? 0 : E_GLIDE[v->engine < NENGINE ? v->engine : 0];
        for (i = 0; i < 4; i++) {
            float e, to;
            c->ek[i] = fm_minf(pf(pl, trk, TP_E1 + i, dest, off), ek_top(pl, trk, TP_E1 + i));  /* a foreign lock value stays in range */
            e = c->ek[i] * (1.0f / 127.0f);
            to = gm >> i & 1 ? glide_to(c->e[i], e) : e;   /* (a fresh voice: at its values at once) */
            if (to != c->e[i])
                st |= CQ_KNOB << i;
            c->e[i] = to;
            if (to != e)
                st &= ~1;
        }
    }
    if (CQ_DO(q_env)) {                          /* the envelopes' coefficients: the plan's, but the one the LFO is on */
        for (i = 0; i < 8; i++) {
            c->env[i] = tp->set.env.c[i];
            if (ENV_P[i] == dest)
                c->env[i] = env_num(i, pf(pl, trk, ENV_P[i], dest, off) * (1.0f / 127.0f));
#ifdef SYNTH_QUICK_CHECK
            else {                               /* (the plan's: what this voice would make, the same?) */
                const float own_x = env_num(i, pf(pl, trk, ENV_P[i], dest, off) * (1.0f / 127.0f));
                if (memcmp(&own_x, &c->env[i], sizeof own_x)) {
                    fprintf(stderr, "SYNTH_QUICK_CHECK: voice %d (track %d): envelope number %d is %g, the plan has %g\n",
                            v->vi, trk, i, (double)own_x, (double)c->env[i]);
                    abort();
                }
            }
#endif
        }
    }
    /* the filter: 50 Hz .. 20 kHz over the knob, the performance offset, keytrack, velocity */
    if (CQ_DO(q_flt)) {
    st |= 2;
    {   /* the cutoff and the resonance glide too (~10 ms), as the engine knobs */
        float co = (pf(pl, trk, TP_CUT, dest, off) + (float)tp->perf.cut + (gd == GD_CUT ? g : 0.0f)) * (8.64385619f / 127.0f)
                   + pf(pl, trk, TP_KTRK, dest, off) * (1.0f / 127.0f) * (v->pitch - 60.0f) * (1.0f / 12.0f);
        if (v->engine == EG_H1 && own) {        /* h1: a knob that was the instrument's own filter is an offset on ours
                                                  * (TIDE's GLOW at its 7.3 octaves, INK's PRESS at 4.6, from the
                                                  * knob's default) */
            const h1_inst_t *in = H1_INST[h1_clamp_inst(P(pl, trk, TP_X1))];   /* (the static table, not plan state) */
            co += in->cut_span * h1_knob_off(P(pl, trk, TP_X1), 0, c->e);
        }
        c->cut_oct = v->fresh ? co : glide_to(c->cut_oct, co);
        if (c->cut_oct != co)
            st &= ~2;
    }
    c->fenv_oct = (pf(pl, trk, TP_FENV, dest, off) - 64.0f) * (6.0f / 64.0f) * (0.5f + 0.5f * v->vel);
    res = fm_clampf((pf(pl, trk, TP_RES, dest, off) + (gd == GD_RES ? g : 0.0f)) * (1.0f / 127.0f) +
                    (v->engine == EG_H1 && own ? h1_knob_off(P(pl, trk, TP_X1), 1, c->e) : 0.0f), 0.0f, 1.0f);
                                                 /* (h1: TIDE's HALO onto ours, linearly — its own curve was
                                                  * quadratic, 0.65 + halo^2 x 9: the plan's named deviation) */
    if (!v->fresh) {
        float rt = res;
        res = glide_to(c->kres * 0.25f, res);
        if (res != rt)
            st &= ~2;
    }
    c->kq = res_kq(res);
    c->kres = res * 4.0f;                        /* the ladder's feedback */
    c->ftype = (uint8_t)P(pl, trk, TP_FTYPE);
    if (c->ftype >= NFT)
        c->ftype = FT_LP24;
    {   /* the low cut's coefficient, made when its value moved (the quick path sees the value in the track's
         * key, so a held voice gets here when it changes) */
        const int hv = P(pl, trk, TP_HPF);
        if (hv != v->hp_in) {
            v->hp_in = (uint8_t)hv;
            c->hpk = low_cut_k(hv);
        }
    }
    c->mute = tp->perf.mute & 1u;                /* (bit 0: the voices' gains; bit 1, wet only, is bus_out_any's) */
#ifdef PLAT_HOST
    if (!(synth_host_solo >> trk & 1u))          /* the host's stems (LOOM_SOLO): a track left out is muted */
        c->mute = 1;
#endif
    } else
        res = c->kres * 0.25f;                   /* (as it was made: kres = res * 4, exact) */
    /* gains: the resonance lowers them, so they stand only while it is the one they were made with, whatever moved it
     * (a knob of h1's too, on its first chunk) */
    const int q_gain = same && c->kres == kres_was && !(mv & CP_GAIN);
    if (CQ_DO(q_gain)) {
    vol = pf(pl, trk, TP_VOLUME, dest, off) * (1.0f / 127.0f);
    /* (the track's level TP_LEVEL is not here: it is the bus's, synth_bus_out, so the fader sits after the insert and
     * its product on the summed pair is one rounding, not one per voice: the bus's move) */
    vg = (0.25f + 0.75f * v->vel * v->vel) * vol * vol * lg * (1.0f - 0.6f * res);
    if (gd == GD_VOL)                            /* (a tremolo: down to silence, up to +6 dB) */
        vg *= fm_clampf(1.0f + g * (1.0f / 127.0f), 0.0f, 2.0f);
    /* (local fork) felt's X3: the key's own place (hybrid.h); the pulse's E4: the voice's slot's (pulse.h). Added to the
     * track's pan (which stays the centre, the LFO still moves the whole thing) and clamped with it; mono-legal, one pan
     * of the whole voice, no per-voice state. A voice of another engine than its track's keeps the byte its last own
     * chunk took (c.ex, in KB_P's order; centred where it had none): the track's is the new engine's. It
     * steps and the gains' smoothing (voice_subblock, ~37 samples) carries the step */
    {
        float kp = 0.0f;
        if (v->engine == EG_HYBRID || v->engine == EG_PULSE) {
            const int j = v->engine == EG_HYBRID ? 6 : 3;
            const int w = own ? P(pl, trk, KB_P[j]) : st & 8 ? (int)c->ex[j] : 0;
            kp = note_pan(v->engine, v->note, v->vi, w);
        }
#ifdef PLAT_HOST
        if (synth_host_key_pan >= 0)             /* (render_par --key-pan: a rung's voice, for tools/lofi_ref.py) */
            kp += hyb_key_pan(v->note, synth_host_key_pan);
#endif
        pan = fm_clampf((pf(pl, trk, TP_PAN, dest, off) - 64.0f + (float)tp->perf.pan + (gd == GD_PAN ? g : 0.0f)) *
                            (1.0f / 64.0f) + kp, -1.0f, 1.0f);
    }
    if (pan != v->pan_in || v->fresh) {          /* the pan's cos / sin: only when it moved */
        v->pan_in = pan;
        pan_gains(pan, &v->pan_l, &v->pan_r);
    }
    c->gl = v->pan_l * vg * FQ_ONE(FQ_TRK);     /* (the track bus's scale rides the dry gains: 2^23, a power of two,
                                                 * exact -- the loop's product is the float one times 2^23 to the bit,
                                                 * so fq_put's conversion is its only rounding) */
    c->gr = v->pan_r * vg * FQ_ONE(FQ_TRK);
    }
#undef CQ_DO
    if (own)
        st |= 8;                                 /* (eng_chunk's, below) */
    v->gl_part = (uint8_t)gp_now;
    v->cq_ok = (uint8_t)(st | (same ? 0 : 4));   /* (not the same: every part was made above) */
    v->cq_gen = tp->cq_gen;
    v->cq_trk = v->trk;
    v->cq_pitch = v->pitch;
    v->cq_vel = v->vel;
#ifdef SYNTH_QUICK_CHECK
    cq_check(v, &cq_before, q_knobs | q_env << 1 | q_flt << 2 | q_gain << 3);
#endif
    /* pitch: the glide, bend, performance pitch, vibrato, an LFO on the pitch (+-12 semitones at 100 %) */
    v->pitch_cur += (v->pitch - v->pitch_cur) * v->glide_k;
    c->pitch_off = (float)tp->bend_c + tp->pb_base + tp->pb_step * (float)(k + 1) + tp->lpitch[k] * lenv;
    if (dest == LD_PITCH)
        c->pitch_off += off * (1200.0f / 127.0f);
    if (gd == GD_PITCH)                          /* (+-12 semitones at 100 %) */
        c->pitch_off += g * (1200.0f / 127.0f);
    c->pitch_off += mpitch;                      /* (a mod envelope on the pitch: cents) */
    {   /* the sound's octave (Play 2) */
        int oc = P(pl, trk, TP_OCT);
        c->pitch_off += (float)((oc > 4 ? 4 : oc) - 2) * 1200.0f;
    }
    if (c->ctype == CT_TAPE)
        tape_wow(v);
    chunk_pitch(v);
    out->kb = 0;
    if (own) {
        out->kb = tp->kb;                        /* (the plan's: no lock read here) */
        if (lk != tp->lock) {
            knobs_overlaid(out->own_kb, lk, lk2, pl, trk);
            out->kb = out->own_kb;
        }
#ifdef SYNTH_QUICK_CHECK
        for (i = 0; i < 8; i++)
            if (out->kb[i] != P(pl, trk, KB_P[i])) {
                fprintf(stderr, "SYNTH_QUICK_CHECK: voice %d (track %d, engine %d): knob %d is %d, the plan has %d\n",
                        v->vi, trk, v->engine, i, P(pl, trk, KB_P[i]), out->kb[i]);
                abort();
            }
#endif
    }
    out->dest = dest;
    out->off = off;
    out->gch = gd == GD_CHAR ? g : 0.0f;
}
#undef P
#undef pf

/* a chunk made whole: a voice whose knobs hold a value of its own (a mod envelope's, the hybrid's key pan under the LFO), or
 * one of another engine than its track's now */
static __attribute__((noinline)) void chunk_whole(const synth_plan_t *pl, voice_t *v, int k)
{
    chunk_set_t cs;
    chunk_set(pl, v, k, &cs);
    /* (STEP's gate, lofi.h: every other engine's chunk leaves it 0 - cfg_t is never cleared, so a STEP voice's byte
     * must not leak into the next engine's note on this slot) */
    v->c.amp_gate = 0;
    v->kb_at = (uint8_t)(pl->t[v->trk].kb_gen - (cs.kb != pl->t[v->trk].kb));   /* (an overlay's, or none: not the plan's) */
    eng_chunk(pl, v, cs.kb, MV_ALL);
    char_prep(pl, v, cs.dest, cs.off, cs.gch,
              v->engine == EG_H1 && cs.kb ? 127.0f * h1_knob_off(cs.kb[4], 2, v->c.e) : 0.0f);
    v->chr_at = (uint8_t)(pl->t[v->trk].chr_gen - 1);   /* (chunk_lfo's hold: not from here) */
}
/* a chunk's pitch from the plan: the glide, the bend, the performance's and the octave, and the cents a chunk's LFOs add (in
 * chunk_set's order; lfos 0: none, and no character). parts: what this chunk made of the plan. MV_PITCH: the frequency may have moved */
SY_INLINE int chunk_bend(const trk_plan_t *tp, const synth_plan_t *pl, voice_t *v, int k, int parts, const int lfos,
                         float lfo, float own, float glfo)
{
    cfg_t *c = &v->c;
    const uint8_t *lk = tp->lock, *lk2 = tp->lock2;
    const int oc = Pl(lk, lk2, pl, v->trk, TP_OCT);
    v->tsec += CHUNK_S;
    v->pitch_cur += (v->pitch - v->pitch_cur) * v->glide_k;
    c->pitch_off = (float)tp->bend_c + tp->pb_base + tp->pb_step * (float)(k + 1);
    if (lfos)
        c->pitch_off = c->pitch_off + lfo + own + glfo;
    c->pitch_off += (float)((oc > 4 ? 4 : oc) - 2) * 1200.0f;
    if (lfos && c->ctype == CT_TAPE)
        tape_wow(v);
    if (v->fresh || v->pitch_cur != v->pc_in || c->pitch_off != v->po_in) {
        chunk_pitch(v);
        return MV_PITCH;
    }
    if (parts & CP_KNOB)                         /* (the frequency stands: chunk_pitch would keep the knobs alone) */
        for (int i = 0; i < 4; i++)
            v->e_in[i] = c->e[i];
    return 0;
}
/* chunk_plan's, h1's: a knob that is the instrument's own filter (chunk_set) onto the cutoff; its part of the resonance back */
static __attribute__((noinline)) float plan_h1(int x1, const float *e, float *cut)
{
    *cut += H1_INST[h1_clamp_inst(x1)]->cut_span * h1_knob_off(x1, 0, e);
    return h1_knob_off(x1, 1, e);
}
/* the parts of a chunk made from the plan (voice_plan_t: the track's, or a copy with what an LFO moves put in): all four for a
 * new note or a key that moved, else those something moves. The values chunk_set makes. lg the LFO's gain, tr the shared LFO's */
static __attribute__((noinline)) void chunk_plan(const trk_plan_t *tp, const voice_plan_t *q, voice_t *v, int parts, float lg,
                                                 float tr)
{
    cfg_t *c = &v->c;
    const int fresh = v->fresh != 0, key = (parts & CP_PLAN) == CP_PLAN;
    int st = v->cq_ok, i;
    float x, res, to, pan, kp = 0.0f;
    if (parts & CP_KNOB) {
        const int gm = fresh ? 0 : E_GLIDE[v->engine];
        st |= 1;
        for (i = 0; i < 4; i++) {
            const float e = q->knob.ek[i] * (1.0f / 127.0f);
            c->ek[i] = q->knob.ek[i];
            if (e == c->e[i])
                continue;
            to = e;
            if (gm >> i & 1)
                to = glide_to(c->e[i], e);
            if (to != c->e[i])
                st |= CQ_KNOB << i;
            c->e[i] = to;
            if (to != e)
                st &= ~1;
        }
    }
    if (parts & CP_FLT) {
        st |= 2;
        x = q->flt.cut + q->flt.ktrk * (v->pitch - 60.0f) * (1.0f / 12.0f);
        to = q->flt.res;
        if (v->engine == EG_H1)
            to += plan_h1(tp->kb[4], c->e, &x);
        res = to = fm_clampf(to, 0.0f, 1.0f);
        c->kq = q->flt.kq;
        if (fresh)
            c->cut_oct = x;
        else {
            c->cut_oct = glide_to(c->cut_oct, x);
            res = glide_to(c->kres * 0.25f, to);
            if (c->cut_oct != x || res != to)
                st &= ~2;
        }
        if (res != q->flt.res)
            c->kq = res_kq(res);
        c->fenv_oct = q->flt.fenv * (0.5f + 0.5f * v->vel);
        if (c->kres != res * 4.0f)               /* (the resonance lowers the gains) */
            parts |= CP_GAIN;
        c->kres = res * 4.0f;                    /* the ladder's feedback */
        c->ftype = q->flt.ftype;
        v->hp_in = q->flt.hpf;
        c->hpk = q->flt.hpk;
        c->mute = q->flt.mute;
#ifdef PLAT_HOST
        if (!(synth_host_solo >> v->trk & 1u))
            c->mute = 1;
#endif
    }
    if (parts & CP_GAIN) {
        if (v->engine == EG_HYBRID || v->engine == EG_PULSE)   /* the key's own place (chunk_set) */
            kp = note_pan(v->engine, v->note, v->vi, tp->kb[v->engine == EG_HYBRID ? 6 : 3]);
#ifdef PLAT_HOST
        if (synth_host_key_pan >= 0)
            kp += hyb_key_pan(v->note, synth_host_key_pan);
#endif
        pan = fm_clampf(q->gain.pan + kp, -1.0f, 1.0f);
        if (kp == 0.0f) {
            v->pan_l = q->gain.l;
            v->pan_r = q->gain.r;
        } else if (pan != v->pan_in || fresh)
            pan_gains(pan, &v->pan_l, &v->pan_r);
        v->pan_in = pan;
        x = (0.25f + 0.75f * v->vel * v->vel) * q->gain.vol * q->gain.vol * lg * (1.0f - 0.6f * (c->kres * 0.25f)) * tr;
        c->gl = v->pan_l * x * FQ_ONE(FQ_TRK);
        c->gr = v->pan_r * x * FQ_ONE(FQ_TRK);
    }
    if (key) {                                   /* (all four made: the voice holds this key's) */
        for (i = 0; i < 8; i++)
            c->env[i] = q->env.c[i];
        st |= 4 | 8;
        v->me_mv = 0;
        v->me_was[0] = v->me_was[1] = 0xFF;
        v->cq_gen = tp->cq_gen;
        v->cq_trk = v->trk;
        v->cq_pitch = v->pitch;
        v->cq_vel = v->vel;
    } else if (parts & CP_ENV)
        for (i = 0; i < 8; i++)
            c->env[i] = q->env.c[i];
    v->cq_ok = (uint8_t)st;
}
/* the parts of a chunk that no longer hold what the plan makes: all but where the voice has them (same), and what still glides.
 * An h1 knob can be the cutoff or the resonance, so the filter moves with the knobs there. mv: what an LFO moves */
SY_INLINE int chunk_parts(const trk_plan_t *tp, const voice_t *v, int same, int mv)
{
    int parts = same ? mv | (~v->cq_ok & (CP_KNOB | CP_FLT)) : CP_PLAN;
    if ((parts & CP_KNOB) && v->engine == EG_H1 && h1_knob_flt(tp->kb[4]))
        parts |= CP_FLT;
    return parts;
}
/* a chunk something moves: the track's LFO, the shared one, a character; from the plan, with what they move in its place, and
 * only the parts they move. -> what may have moved (MV_*) */
static __attribute__((noinline)) int chunk_lfo(const synth_plan_t *pl, voice_t *v, int k, int same)
{
    const trk_plan_t *tp = &pl->t[v->trk];
    const int d = tp->ldest;
    int gd = -1, gp = 0, gt = LD_NONE, parts, moved;
    float g = 0.0f, lenv = 1.0f, off;
    if (pl->gmask >> v->trk & 1 && (g = pl->goff[k]) != 0.0f) {   /* the shared LFO: its destination, its part, and the knob */
        gd = glfo_dest(pl->par[SY_GLFO_TRK]);                     /* it adds to */
        gp = glfo_part(gd);
        gt = gd == GD_CUT ? TP_CUT : gd == GD_RES ? TP_RES : gd == GD_PAN ? TP_PAN : LD_NONE;
    }
    if (tp->lf_in > 0.0f)                        /* the fade envelope: this voice's time since its note */
        lenv = fm_minf(v->tsec / tp->lf_in, 1.0f);
    else if (tp->lf_out > 0.0f)
        lenv = fm_maxf(1.0f - v->tsec / tp->lf_out, 0.0f);
    off = tp->loff[k] * lenv;
    parts = chunk_parts(tp, v, same, tp->mv | gp | v->gl_part);
    if (parts & CP_PLAN) {
        const voice_plan_t *q = &tp->set;
        voice_plan_t own;
        const int put = d >= 0 && (tp->mv & CP_PLAN);
        if (put || gt >= 0) {
            if (parts & CP_KNOB)
                own.knob = tp->set.knob;
            if (parts & CP_FLT)
                own.flt = tp->set.flt;
            if (parts & (CP_FLT | CP_GAIN))      /* (a moved resonance moves the gains) */
                own.gain = tp->set.gain;
            if (parts & CP_ENV)
                own.env = tp->set.env;
            q = &own;
            if (put)
                plan_put(tp, &own, d, fm_clampf((float)Pl(tp->lock, tp->lock2, pl, v->trk, d) + off, 0.0f, ek_top(pl, v->trk, d)), d == gt ? g : 0.0f);
            if (gt >= 0 && !(put && d == gt))
                plan_put(tp, &own, gt, (float)Pl(tp->lock, tp->lock2, pl, v->trk, gt), g);
        }
        chunk_plan(tp, q, v, parts, 1.0f - (1.0f - tp->lgain[k]) * lenv,
                   gd == GD_VOL ? fm_clampf(1.0f + g * (1.0f / 127.0f), 0.0f, 2.0f) : 1.0f);   /* (a tremolo: down to
                                                  * silence, up to +6 dB) */
    }
    v->gl_part = (uint8_t)gp;
    /* (the pitch +-12 semitones at 100 %, either LFO) */
    moved = chunk_bend(tp, pl, v, k, parts, 1, tp->lpitch[k] * lenv, d == LD_PITCH ? off * (1200.0f / 127.0f) : 0.0f,
                       gd == GD_PITCH ? g * (1200.0f / 127.0f) : 0.0f);
    if ((tp->mv & CP_RUN) || v->c.ctype != CT_OFF) {   /* the character: a tape's coefficients stand while what they are
                                                  * made of does (a ring turns, and follows the note) */
        const int held = v->c.ctype == CT_TAPE && !(tp->mv & CP_CHAR) && gd != GD_CHAR && v->engine != EG_H1;
        if (!held || !same || v->chr_at != tp->chr_gen)   /* (same: another track's count means nothing here) */
            char_prep(pl, v, d, off, gd == GD_CHAR ? g : 0.0f,
                      v->engine == EG_H1 ? 127.0f * h1_knob_off(tp->kb[4], 2, v->c.e) : 0.0f);
        v->chr_at = (uint8_t)(tp->chr_gen - !held);
    }
    return same ? moved | (parts & CP_KNOB ? MV_KNOB : 0) : MV_ALL;
}
#ifdef SYNTH_QUICK_CHECK
HOST_INSTR static unsigned long lone_hits, ext_hits;       /* (chunk_lone's own chunks, STILL_EXT's: still_report) */
#endif
/* the LFO's fade envelope: a voice's time since its note */
static __attribute__((noinline)) float lfo_fade(const trk_plan_t *tp, float t)
{
    return tp->lf_in > 0.0f ? fm_minf(t / tp->lf_in, 1.0f) : fm_maxf(1.0f - t / tp->lf_out, 0.0f);
}
/* a held voice's resonance on its way to its knob (chunk_plan's) -> it is there */
static __attribute__((noinline)) int res_step(cfg_t *c, const voice_plan_t *q, float to)
{
    const float res = glide_to(c->kres * 0.25f, to);
    c->kq = res != q->flt.res ? res_kq(res) : q->flt.kq;
    c->kres = res * 4.0f;
    return res == to;
}
/* a held chunk that nothing but the track's own LFO moves, and one thing of it (CP_LONE: the cutoff, a knob, the gain, the
 * pitch), or a tape's wow while its coefficients stand (chunk_lfo's held): the values chunk_lfo makes, in place. What neither
 * the LFO nor a glide moves stands. Most chunks with an LFO are this, so its lines are few and nearly all run: the ways it
 * seldom takes are functions of their own. Any other such chunk is chunk_lfo's */
static __attribute__((noinline)) int chunk_lone(const synth_plan_t *pl, voice_t *v, int k)
{
    const trk_plan_t *tp = &pl->t[v->trk];
    const voice_plan_t *q = &tp->set;
    cfg_t *c = &v->c;
    const int d = tp->ldest, mv = tp->mv;
    int st = v->cq_ok, parts = (mv & CP_PLAN) | (~st & (CP_KNOB | CP_FLT)), ch = 0, i;
    float lenv = 1.0f, off, x, to;
    if (!(mv & CP_LONE) || (pl->gmask >> v->trk & 1) || v->gl_part || c->ctype != (mv & CP_RUN ? CT_TAPE : CT_OFF) ||
        ((mv & CP_RUN) && v->chr_at != tp->chr_gen) ||
        (v->engine == EG_H1 && ((mv & CP_RUN) || ((parts & (CP_KNOB | CP_FLT)) && h1_knob_flt(tp->kb[4])))))
        return chunk_lfo(pl, v, k, 1);           /* (an h1 knob can be the tape's or the filter's) */
#ifdef SYNTH_QUICK_CHECK
    lone_hits++;
#endif
    if (tp->lf_in > 0.0f || tp->lf_out > 0.0f)
        lenv = lfo_fade(tp, v->tsec);
    off = tp->loff[k] * lenv;
    if (parts & (CP_KNOB | CP_FLT)) {
        x = 0.0f;
        if (d >= 0)                              /* (its knob is in the lock table) */
            x = fm_clampf((float)(tp->lock[d] != LOCK_NONE ? tp->lock[d] : pl->par[v->trk][d]) + off, 0.0f, ek_top(pl, v->trk, d));
        if (parts & CP_KNOB) {
            const int gm = E_GLIDE[v->engine], one = (st & 1) != 0;   /* (the others are there: the LFO's alone) */
            st |= 1;
#ifdef __clang__
#pragma clang loop unroll(disable)
#endif
            for (i = one ? d - TP_E1 : 0; i < 4; i++) {
                const float ek = i == d - TP_E1 ? x : q->knob.ek[i], e = ek * (1.0f / 127.0f);
                if (ek != c->ek[i] || e != c->e[i])
                    ch |= MV_E1 << i;
                c->ek[i] = ek;
                if (e != c->e[i]) {
                    to = gm >> i & 1 ? glide_to(c->e[i], e) : e;
                    if (to != c->e[i])
                        st |= CQ_KNOB << i;
                    c->e[i] = to;
                    if (to != e)
                        st &= ~1;
                }
                if (one)
                    break;
            }
        }
        if (parts & CP_FLT) {
            st |= 2;
            to = (d == TP_CUT ? (x + (float)tp->perf.cut) * (8.64385619f / 127.0f) : q->flt.cut) +
                 q->flt.ktrk * (v->pitch - 60.0f) * (1.0f / 12.0f);
            c->cut_oct = glide_to(c->cut_oct, to);
            if (c->cut_oct != to)
                st &= ~2;
            to = fm_clampf(q->flt.res, 0.0f, 1.0f);
            if (c->kres != to * 4.0f) {
                if (!res_step(c, q, to))
                    st &= ~2;
                parts |= CP_GAIN;
            }
        }
        v->cq_ok = (uint8_t)st;
    }
    if (parts & CP_GAIN) {
        x = (0.25f + 0.75f * v->vel * v->vel) * q->gain.vol * q->gain.vol * (1.0f - (1.0f - tp->lgain[k]) * lenv) *
            (1.0f - 0.6f * (c->kres * 0.25f));
        c->gl = v->pan_l * x * FQ_ONE(FQ_TRK);
        c->gr = v->pan_r * x * FQ_ONE(FQ_TRK);
    }
    return chunk_bend(tp, pl, v, k, parts, 1, d == LD_PITCH ? off * (1200.0f / 127.0f) : tp->lpitch[k] * lenv, 0.0f, 0.0f) |
           ch;
}
#ifdef SYNTH_QUICK_CHECK
/* (the host's check of the chunks made from the plan) the whole set-up on the voice as it was: the same voice, to the bit, or abort */
HOST_INSTR static unsigned long still_hits, plan_hits, plan_new;   /* (plan_new: at a note's start) */
__attribute__((destructor)) static void still_report(void)
{
    if (still_hits)
        fprintf(stderr, "SYNTH_QUICK_CHECK: %lu still chunks, all checked; %lu made from the plan (an LFO's among them, %lu by "
                "chunk_lone, %lu past its four knobs), %lu a note's first, all checked\n", still_hits, plan_hits, lone_hits,
                ext_hits, plan_new);
}
static void still_check(const synth_plan_t *pl, const voice_t *v, voice_t *was, int k, int made, const uint8_t *kb)   /* (made: nothing moved) */
{
    was->chr_at = v->chr_at;                     /* (the short way's own two) */
    was->kb_at = v->kb_at;
    chunk_set_t cs;
    unsigned j;
    chunk_set(pl, was, k, &cs);
    still_hits += made != 0;
    plan_hits += !made;
    plan_new += !made && was->fresh;
    char_prep(pl, was, cs.dest, cs.off, cs.gch,          /* (left out of a still chunk: it finds no character) */
              was->engine == EG_H1 ? 127.0f * h1_knob_off(cs.kb[4], 2, was->c.e) : 0.0f);
    if (!memcmp(was, v, sizeof *v) && !memcmp(cs.kb, kb, 8))
        return;
    fprintf(stderr, "SYNTH_QUICK_CHECK: voice %d (track %d, engine %d): its short chunk is not the whole one's\n", v->vi,
            v->trk, v->engine);
    for (j = 0; j < sizeof *v / 4; j++)
        if (memcmp((const char *)was + 4 * j, (const char *)v + 4 * j, 4))
            fprintf(stderr, "  byte %u\n", 4 * j);
    abort();
}
/* (the host's check of a chunk not all of which moved) the engine's whole chunk and its short one, each on a copy of the voice
 * and its block: the same, or abort */
static void unmoved_check(const synth_plan_t *pl, const voice_t *v, int moved, const uint8_t *kb)
{
    HOST_INSTR static _Alignas(16) uint8_t x[2][VOICE_EXTRA];
    HOST_INSTR static voice_own_t own[2];
    HOST_INSTR static voice_t c[2];
    int k;
    for (k = 0; k < 2; k++) {
        c[k] = *v;
        own[k] = *v->own;
        memcpy(x[k], v->own->x, VOICE_EXTRA);
        own[k].x = x[k];
        c[k].own = &own[k];
        if (k)
            c[k].c.amp_gate = 0;
        if (k || moved || !(EG_SET_ONLY >> v->engine & 1u))
            eng_chunk(pl, &c[k], kb, k ? MV_ALL : moved);
        else if (v->engine == EG_PULSE)          /* (a note that waits: the run's to take, where the chunk did) */
            pulse_sync(&c[k]);
        else if (v->engine == EG_LOFI)
            lf_sync(&c[k]);
    }
    c[1].own = c[0].own;
    if (!memcmp(&c[0], &c[1], sizeof c[0]) && !memcmp(x[0], x[1], VOICE_EXTRA) && own[0].meng_was == own[1].meng_was)
        return;
    fprintf(stderr, "SYNTH_QUICK_CHECK: voice %d (track %d, engine %d): its chunk (moved %d) is not the whole one's\n", v->vi,
            v->trk, v->engine, moved);
    abort();
}
#endif
/* what the plan makes, this voice has */
SY_INLINE int voice_same(const trk_plan_t *tp, const voice_t *v)
{
    return !v->fresh && (v->cq_ok & 4) && v->cq_trk == v->trk && v->cq_gen == tp->cq_gen && v->pitch == v->cq_pitch &&
           v->vel == v->cq_vel;
}
/* a chunk not all of which the plan makes: the LFO on a control past its module's four (STILL_EXT), whose byte, rounded as a
 * lock is (lfo_lock), is the low cut's or one of the engine's second page: the rest as any chunk; or the whole way */
static __attribute__((noinline)) void chunk_moving(const synth_plan_t *pl, voice_t *v, int k)
{
    const trk_plan_t *tp = &pl->t[v->trk];
    const int d = tp->ldest, same = voice_same(tp, v);
    uint8_t kb[8];
    float lenv = 1.0f;
    int moved, b, i;
    if (tp->still != (v->engine | STILL_EXT)) {
        chunk_whole(pl, v, k);
        return;
    }
#ifdef SYNTH_QUICK_CHECK
    voice_t was = *v;
#endif
    if (tp->lf_in > 0.0f || tp->lf_out > 0.0f)
        lenv = lfo_fade(tp, v->tsec);
    b = (int)(fm_clampf((float)Pl(tp->lock, tp->lock2, pl, v->trk, d) + tp->loff[k] * lenv, (float)tp->lx_lo,
                        (float)tp->lx_hi) + 0.5f);
    moved = chunk_lfo(pl, v, k, same);
    for (i = 0; i < 8; i++)
        kb[i] = tp->kb[i];
    if (d == TP_HPF) {
        if (b != v->hp_in) {
            v->hp_in = (uint8_t)b;
            v->c.hpk = low_cut_k(b);
        }
        if (v->kb_at != tp->kb_gen)
            moved = MV_ALL;
        v->kb_at = tp->kb_gen;
    } else {
        kb[4 + d - TP_X1] = (uint8_t)b;
        if (v->engine == EG_FRAMES || !eg_meng(v->engine))   /* (what it holds is not the bytes) */
            moved = MV_ALL;
        for (i = 0; i < 8; i++)
            if (v->c.ex[i] != (float)kb[i])
                moved = MV_ALL;
        v->kb_at = (uint8_t)(tp->kb_gen - 1);    /* (not the plan's) */
    }
#ifdef SYNTH_QUICK_CHECK
    still_check(pl, v, &was, k, 0, kb);
    ext_hits++;
    if (moved != MV_ALL)
        unmoved_check(pl, v, moved, kb);
#endif
    if (moved)
        v->c.amp_gate = 0;
    if (moved || !(EG_SET_ONLY >> v->engine & 1u))
        eng_chunk(pl, v, kb, moved);
}
/* a chunk boundary: the parameters into c, the engine's chunk. A held voice on a still track is nearly every chunk of a
 * song, so its way is here and short (each 32 bytes of code run is a line of the flash's cache), the rest out of line */
static void voice_chunk(const synth_plan_t *pl, voice_t *v)
{
    const trk_plan_t *tp = &pl->t[v->trk];
    const int k = v->ck < pl->nck ? v->ck : pl->nck - 1;
    v->ck = (uint8_t)(v->ck + 1);
    v->nchunk = (uint8_t)(v->nchunk + 1);
    if (!v_sounding(v))
        return;
    if (tp->still != v->engine) {
        chunk_moving(pl, v, k);
        return;
    }
#ifdef SYNTH_QUICK_CHECK
    voice_t was = *v;
#endif
    const int same = voice_same(tp, v);
    const int moves = tp->mv | (pl->gmask >> v->trk & 1) | v->gl_part | v->c.ctype;
    int moved;
    if (moves)
        moved = same ? chunk_lone(pl, v, k) : chunk_lfo(pl, v, k, 0);
    else {
        int parts = 0;
        if (!same || (v->cq_ok & 3) != 3) {
            parts = chunk_parts(tp, v, same, 0);
            chunk_plan(tp, &tp->set, v, parts, 1.0f, 1.0f);
        }
        moved = chunk_bend(tp, pl, v, k, parts, 0, 0.0f, 0.0f, 0.0f) | (parts & CP_KNOB ? same ? MV_KNOB : MV_ALL : 0);
    }
#ifdef SYNTH_QUICK_CHECK
    still_check(pl, v, &was, k, same && !moves, tp->kb);
#endif
    if (v->kb_at != tp->kb_gen) {                /* (the second page's: no part of the voice's key) */
        v->kb_at = tp->kb_gen;
        moved = MV_ALL;
    }
    if (moved)
        v->c.amp_gate = 0;                       /* (chunk_moving's; else the last chunk's stands) */
#ifdef SYNTH_QUICK_CHECK
    if (moved != MV_ALL)
        unmoved_check(pl, v, moved, tp->kb);
#endif
    if (moved || !(EG_SET_ONLY >> v->engine & 1u))
        eng_chunk(pl, v, tp->kb, moved);
}

/* the steal's turn: the old note has faded; start the pending one here, mid-chunk */
static void voice_steal(const synth_plan_t *pl, voice_t *v)
{
    int held = v->pend_held;
    const int fast = v->fast;                    /* retrig's fallback: the restart on its own voice, 4 ms late */
    const env_t flt = v->flt;
    v->amp.stage = ENV_OFF;                      /* so voice_begin sees a fresh voice */
    v->amp.level = v->flt.level = 0.0f;
    v->steal_phase = fast == 1 || fast == 2;     /* (voice_begin's test: a steal's note is a cold start, as a free
                                                  * voice's; retrig's fallback keeps its engine's block) */
    v->amp_cur = 0.0f;
    v->pcost = v->pend_pcost;                    /* (priced by synth_prepare from this stretch's plan: this stretch's
                                                  * set-up value) */
    voice_begin(pl, v, P(pl, v->trk, TP_ENGINE), v->pend_note, v->pend_vel, v->pend_glide, v->pend_tag, held, v->pend_from);
    v->steal_phase = 0;                          /* the new note at once at full gain: its own envelope rises from 0 (LOOM
                                                  * fdd5480) */
    v->steal_gain = 1.0f;
    v->fast = 0;
    /* (the age stays voice_take's, given at the request: the render writes nothing shared, and two cores' steals no
     * longer race for s->counter) */
    if (fast == 1 || fast == 2) {                /* retrig: the glide kept (voice_begin made it from pend_from), a
                                                  * tie's filter carried on. This runs ~14 sub-blocks (~5 ms) after the
                                                  * key (phase 1's end test is <= 0); the track's last_pitch was this
                                                  * note's at the key (retrig_key), so the next key glides from it */
        v->rt = 1;
        if (fast == 2)
            v->flt = flt;
    } else {                                     /* a steal: a free voice's note, its gains from 0, and no glide from the
                                                  * old note */
        v->glc = v->grc = 0.0f;
        v->pitch_cur = v->pitch;
    }
    if (!held)
        voice_release(v);
    voice_config_now(pl, v);
}

/* a sub-block boundary (SUB samples, aligned in the chunk, or a voice configured mid-block): the
 * envelopes step, the filter's coefficients follow the filter envelope, the ramps (amp level, steal
 * fade, dry gains) aim at their next values. Between boundaries only the per-sample state moves. stands: the filter's
 * pass is past this boundary already (flt_stands), so no steal waits and the coefficients are not made */
static void voice_subblock(const synth_plan_t *pl, voice_t *v, int aligned, int stands)
{
    cfg_t *c;
    float hz, gl, gr;
    const float hk = 1.41421356f;
    if (stands) {
        /* (steal_phase is 0) */
    } else if (v->steal_phase == 1 && v->steal_gain <= 0.0f) {   /* the old note has faded: the new one starts */
        int i;
        voice_steal(pl, v);
        for (i = 0; i < 4; i++)
            v->f[i] = 0.0f;
        for (i = 0; i < 8; i++)
            v->cz[i] = 0.0f;
        v->hp[0] = v->hp[1] = 0.0f;
    } else if (v->steal_phase == 3 && v->steal_gain <= 1e-6f) {   /* the phase-3 fade has ended (-120 dB: the ramp's last
                                                                   * step leaves a rounding's 3e-10, a sub-block late):
                                                                   * retrig's old note, the guard's trim, the panic */
        v->amp.stage = v->flt.stage = ENV_OFF;
        v->amp.level = v->flt.level = 0.0f;
        v->amp_cur = v->amp_step = 0.0f;
        v->steal_phase = 0;
        v->fast = 0;
        v->steal_gain = 0.0f;                    /* (stays 0: this chunk's other sub-blocks are silent, and
                                                  * voice_take sets it back to 1 when it next takes the voice) */
    }
    c = &v->c;
    v->fresh = 0;
    if (aligned) {
        const float cap = v->rt ? RT_AR : 1.0f;  /* (a restart: the attacks at the floor at most; an attack's rate
                                                  * is never above 1 a sub-block, so 1 caps nothing) */
        env_step(&v->amp, fm_minf(c->env[0], cap), c->env[1], c->env[2], c->env[3]);
        if (v->amp.stage == ENV_RELEASE && v->amp.level < AMP_TAIL_END && amp_heard(pl, v)) {
            v->amp.level = 0.0f;                 /* (the ramp below takes the last 0.001 to 0 over this sub-block) */
            v->amp.stage = ENV_OFF;
        }
        env_step(&v->flt, fm_minf(c->env[4], cap), c->env[5], c->env[6], c->env[7]);
        v->rt &= (uint8_t)(v->amp.stage == ENV_ATTACK || v->flt.stage == ENV_ATTACK);
    }
    if (!stands) {
        if (c->cut_oct == v->fco && c->fenv_oct == v->ffe &&
            (c->fenv_oct == 0.0f || v->flt.level == v->flv) && v->fhz > 0.0f) {
            hz = v->fhz;
        } else {
            hz = 50.0f * qm_exp2(c->cut_oct + v->flt.level * c->fenv_oct);
            hz = hz > 20000.0f ? 20000.0f : hz < 50.0f ? 50.0f : hz;
            v->fco = c->cut_oct;
            v->flv = v->flt.level;
            v->ffe = c->fenv_oct;
        }
        if (hz == v->fhz && c->kq == v->fkq && c->kres == v->fkres && c->ftype == v->fty) {
            /* the same as the last sub-block's (a settled envelope, no LFO on the cutoff): the coefficients stand */
        } else if (c->ftype == FT_LADDER) {      /* four one-poles: g per pole, k the feedback */
            v->b1 = fm_minf(qm_coef(FM_TWO_PI * hz * INV_SR), 0.9f);
            v->b2 = c->kres;
        } else {
            const float r = fm_minf(hz, 0.45f * SY_SR) * INV_SR;
            qm_tpt(r, c->kq, &v->a1, &v->a2, &v->a3);
            if (c->ftype == FT_LP24)
                qm_tpt(r, hk, &v->b1, &v->b2, &v->b3);   /* (the device's copex once for the two) */
        }
        v->fhz = hz;
        v->fkq = c->kq;
        v->fkres = c->kres;
        v->fty = c->ftype;
    }
    v->amp_step = (v->amp.level - v->amp_cur) * (1.0f / (float)SUB);
    if (c->amp_gate && v->amp.stage != ENV_OFF) {
        /* (the engine owns the amplitude - lofi's STEP: their staircase, our ADSR a gate. A pin here, after the step
         * above recomputed it from the envelope, and after `aligned`'s env_step: the envelope still runs, its release
         * the gate's timer, but the level the loop ramps is full while it does) */
        v->amp_cur = 1.0f;
        v->amp_step = 0.0f;
    }
    if (v->steal_phase == 1 || v->steal_phase == 3) {
        const float rate = v->fast == STEAL_HEARD ? STEAL_RATE / fm_clampf(v->amp_cur, STEAL_MIN, 1.0f) :
                           v->fast ? RT_RATE : STEAL_RATE;
        v->sg_step = v->steal_gain > rate * (float)SUB ? -rate : -v->steal_gain * (1.0f / (float)SUB);
    } else {
        v->sg_step = 0.0f;
    }
    gl = c->mute ? 0.0f : c->gl;
    gr = c->mute ? 0.0f : c->gr;
#ifdef PLAT_HOST
    if (host_blown[v->vi % NVOICE]) {            /* (synth_host_blow: finite, and past any sink's limit) */
        gl *= 1048576.0f;
        gr *= 1048576.0f;
    }
#endif
    v->gl_step = (gl - v->glc) * (0.35f / (float)SUB);
    v->gr_step = (gr - v->grc) * (0.35f / (float)SUB);
}

/* the filter stands for the rest of the chunk: an aligned voice_subblock has just run, and the filter envelope rests or
 * does not reach the cutoff, so the boundaries to come would make the same coefficients again (the cutoff and the rest are
 * the chunk's own) */
SY_INLINE int flt_stands(const voice_t *v)
{
    return v->c.fenv_oct == 0.0f || v->flt.stage == ENV_SUSTAIN || v->flt.stage == ENV_OFF;
}

/* (the host's FQ_PEAK) a loop's largest contribution into the track bus, in samples: its range's larger end */
#define VOICE_PEAK(g) ((float)((g).hi > -(int64_t)(g).lo ? (int64_t)(g).hi : -(int64_t)(g).lo) * (1.0f / FQ_ONE(FQ_TRK)))
/* the filter while a loop runs: its coefficients and states (a type with two leaves f[2..3] as they are: at rest, or
 * flushed already), and one sample through it, for each type:
 *   lp24:    a TPT state-variable low-pass (resonant) into a second, flat one: 24 dB, aggressive
 *   ladder:  four one-poles in series with the last one's output fed back through a soft clip
 *   lp12:    the one resonant TPT stage, 12 dB
 *   hp12:    its high-pass output, 12 dB
 *   bp12:    its band-pass output, scaled by 1 / Q so the peak stays at unity
 *   dynamic: the drum tracks' filter (drumline.c): on a synth voice it is a bypass
 *   lp+bp:   lp12's low-pass with its band-pass mixed in, lp + (bp - lp) * 0.6 (h1's ECLIPSE; 2026-11-25) */
typedef struct { float a1, a2, a3, b1, b2, b3, kq, lcomp, f0, f1, f2, f3; } flt_run_t;
SY_INLINE void flt_open(flt_run_t *q, const float *a, const float *f, float kq)
{
    q->a1 = a[0]; q->a2 = a[1]; q->a3 = a[2]; q->b1 = a[3]; q->b2 = a[4]; q->b3 = a[5];
    q->kq = kq;
    q->lcomp = 1.0f + q->b2 * 0.25f;             /* the ladder: its passband falls as the feedback rises */
    q->f0 = f[0]; q->f1 = f[1];
    q->f2 = f[2]; q->f3 = f[3];
}
/* fm_flush of each state, behind one test on the least of them: at a sub-block's end nearly always none is tiny */
SY_INLINE uint32_t flt_mag(float x)
{
    fm_bits_t b;
    b.f = x;
    return b.u & 0x7FFFFFFFu;
}
SY_INLINE uint32_t flt_least(uint32_t a, uint32_t b) { return a < b ? a : b; }
SY_INLINE void flt_flush(flt_run_t *q)
{
    if (flt_least(flt_least(flt_mag(q->f0), flt_mag(q->f1)), flt_least(flt_mag(q->f2), flt_mag(q->f3))) >=
        flt_mag(1e-20f))
        return;
    q->f0 = fm_flush(q->f0); q->f1 = fm_flush(q->f1);
    q->f2 = fm_flush(q->f2); q->f3 = fm_flush(q->f3);
}
SY_INLINE void flt_close(const flt_run_t *q, float *f)
{
    f[0] = q->f0; f[1] = q->f1; f[2] = q->f2; f[3] = q->f3;
}
SY_INLINE float flt_step(flt_run_t *q, float x, const int ftype)
{
    float t1, t2, t3, y;
    if (ftype == FT_DYNAMIC)
        return x;
    if (ftype == FT_LADDER) {
        x -= q->b2 * soft3(q->f3);
        q->f0 += q->b1 * (x - q->f0);
        q->f1 += q->b1 * (q->f0 - q->f1);
        q->f2 += q->b1 * (q->f1 - q->f2);
        q->f3 += q->b1 * (q->f2 - q->f3);
        return q->f3 * q->lcomp;
    }
    t3 = x - q->f1;
    t1 = q->a1 * q->f0 + q->a2 * t3;
    t2 = q->f1 + q->a2 * q->f0 + q->a3 * t3;
    q->f0 = 2.0f * t1 - q->f0;
    q->f1 = 2.0f * t2 - q->f1;
    y = ftype == FT_HP12 ? x - q->kq * t1 - t2 : ftype == FT_BP12 ? q->kq * t1
        : ftype == FT_LPBP ? t2 + (q->kq * t1 - t2) * 0.6f : t2;
    if (ftype == FT_LP24) {
        float w3 = y - q->f3, w1 = q->b1 * q->f2 + q->b2 * w3, w2 = q->f3 + q->b2 * q->f2 + q->b3 * w3;
        q->f2 = 2.0f * w1 - q->f2;
        q->f3 = 2.0f * w2 - q->f3;
        y = w2;
    }
    return y;
}
/* a voice takes a pass each for the filter (this one), a character (char_voice) and the outputs (out_mono), not one loop: the
 * filter and the outputs together need about 22 values in 16 registers, a character's more, and the reloads cost more
 * than a pass saves (docs/performance.md). The filter alone, in place; one set-up for the six loops. A voice is
 * mono (its pan is its gains). k samples in one call, k0 of them to the next sub-block's start: the states are flushed at
 * each sub-block's end, however many the call holds. a, f: a voice's fa and f, or a tail's (pulse_tail.h) */
static __attribute__((noinline)) void flt_pass(const float *a, float *f, float kq, int ftype, float *x, int k0, int k)
{
    flt_run_t q = {0};
    int j;
    if (ftype == FT_DYNAMIC)                     /* (a bypass) */
        return;
    flt_open(&q, a, f, kq);
    for (;;) {
#define FL(ft) for (j = k0; j > 0; j--, x++) x[0] = flt_step(&q, x[0], ft)
#define FL2(ft) do { \
            for (j = k0 >> 1; j > 0; j--, x += 2) { \
                x[0] = flt_step(&q, x[0], ft); \
                x[1] = flt_step(&q, x[1], ft); \
            } \
            if (k0 & 1) { \
                x[0] = flt_step(&q, x[0], ft); \
                x++; \
            } \
        } while (0)
        switch (ftype) {
        case FT_LP24: FL2(FT_LP24); break;       /* (two samples a turn, as FT_LP12: most sounds' filters) */
        case FT_LADDER: FL(FT_LADDER); break;
        case FT_LP12: FL2(FT_LP12); break;
        case FT_HP12: FL(FT_HP12); break;
        case FT_BP12: FL(FT_BP12); break;
        default: FL(FT_LPBP); break;
        }
#undef FL2
#undef FL
        flt_flush(&q);
        k -= k0;
        if (k <= 0)
            break;
        k0 = k < SUB ? k : SUB;
    }
    flt_close(&q, f);
}

/* a voice's last pass: the ramps and the outputs, a sub-block or a still voice's whole rest (voice_still). settled (voice_samples' vs_settled): the steal gain steady (its step
 * 0), the gain ramps' steps change nothing when added: the loop without the three adds, the same bits */
SY_INLINE void out_mono(voice_t *v, const float *xl, float *l, float *r, int k, const int settled, const core_own_t *co)
{
    const float es = v->amp_step, sgs = v->sg_step, gls = v->gl_step, grs = v->gr_step;
    float e = v->amp_cur, sg = v->steal_gain, glc = v->glc, grc = v->grc;
    fq_rng_t g = {0, 0};
    int j;
    if (settled) {
        /* four samples a turn, and the range noted on the louder side alone: with steady gains the other side's
         * contributions are never the larger, and the range is read the same above 0 and below */
        if (!(fm_fabsf(glc) >= fm_fabsf(grc))) {
            float *t = l, u = glc;
            l = r; r = t;
            glc = grc; grc = u;
        }
#define OUT1(j) do { \
            float b; \
            e += es; \
            b = xl[j] * (e * sg); \
            fq_put(&l[j], b * glc, &g); \
            fq_add(&r[j], (uint32_t)fq_cvt(b * grc)); \
        } while (0)
        for (; k >= 4; k -= 4, xl += 4, l += 4, r += 4) {
            OUT1(0); OUT1(1); OUT1(2); OUT1(3);
        }
        for (j = 0; j < k; j++)
            OUT1(j);
#undef OUT1
    } else
        for (j = 0; j < k; j++) {
            float yl = xl[j], ol, or_, a;
            e += es;
            sg += sgs;
            glc += gls;
            grc += grs;
            a = e * sg;
            ol = yl * a * glc;
            or_ = yl * a * grc;
            fq_put(&l[j], ol, &g);               /* (the track bus: Q9.23, rounded to nearest even; the gains carry the
                                                  * 2^23. The sends are the bus's own: synth_bus_out) */
            fq_put(&r[j], or_, &g);
        }
    fq_rng_end_at(&g, co->fq);
    FQ_PEAK(FQK_VOICE_TRK, VOICE_PEAK(g));
    v->amp_cur = e;
    if (!settled) {
        v->steal_gain = sg;
        v->glc = glc;
        v->grc = grc;
    }
}

/* m samples (inside a chunk) of one voice into the buffers */
#define AHEAD_EG (1u << EG_HYBRID | 1u << EG_PM | 1u << EG_PULSE | 1u << EG_LOFI | 1u << EG_FRAMES | 1u << EG_H1 | \
                  1u << EG_VOX)
#ifdef PLAT_HOST
HOST_INSTR uint32_t synth_ahead_off;             /* (synth_test: engines whose calls this masks run a sub-block a call) */
#define AHEAD_ON(e) ((AHEAD_EG & ~synth_ahead_off) >> (e) & 1u)
int synth_host_ahead_is_meng(void)               /* (synth_test: the device's AHEAD_ON is eg_meng; the two agree) */
{
    int e;
    for (e = 0; e < 32; e++)
        if ((int)(AHEAD_EG >> e & 1u) != eg_meng(e))
            return 0;
    return 1;
}
#else
#define AHEAD_ON(e) eg_meng(e)                   /* (the same set, one test the compiler shares: RAM code) */
#endif
/* a sub-block's last pass may drop the ramps' adds (out_mono's settled): the steal gain not moving
 * (a stolen voice's fade-in ends at 0.9999997, not 1, and stays there: a steady gain all the same, so the multiply
 * stays and the add goes), each gain's step lost when added (the ramps approach their targets by 35 % a sub-block and
 * stop a few float steps short, so "the step is 0" almost never holds; "the add changes nothing" does) */
static inline int vs_settled(const voice_t *v
#if XY_VPROF
                             , const core_own_t *co   /* (the probe's: its mask, the core context's) */
#endif
                             )
{
#if XY_VPROF
    if (*co->vp_mask & 1u)
        return 0;
#endif
    return v->sg_step == 0.0f && v->glc + v->gl_step == v->glc &&
           v->grc + v->gr_step == v->grc;
}
#if XY_VPROF
#define VS_SETTLED(v) vs_settled(v, co)
#else
#define VS_SETTLED(v) vs_settled(v)
#endif
#ifdef SYNTH_QUICK_CHECK
/* (the host's check of the settled loop) the full loop on copies of the voice and the buffers: the same, or abort */
HOST_INSTR static unsigned long vs_hits;
__attribute__((destructor)) static void vs_report(void)
{
    if (vs_hits)
        fprintf(stderr, "SYNTH_QUICK_CHECK: %lu settled sub-blocks, all checked\n", vs_hits);
}
static void vs_check(const voice_t *after, const voice_t *before, const float *xl, const float *l0, const float *r0,
                     const float *l, const float *r, int k, const core_own_t *co)
{
    voice_t w = *before;
    float lc[SY_CHUNK], rc[SY_CHUNK];            /* (the bus's cells as they were: integer bits, copied whole) */
    const uint8_t flag = *co->fq;                /* (the copy's loop notes its range too: the core's flag as it was) */
    memcpy(lc, l0, (size_t)k * 4); memcpy(rc, r0, (size_t)k * 4);
    out_mono(&w, xl, lc, rc, k, 0, co);
    *co->fq = flag;
    vs_hits++;
    if (memcmp(lc, l, (size_t)k * 4) || memcmp(rc, r, (size_t)k * 4) ||
        w.amp_cur != after->amp_cur ||
        memcmp(&w.steal_gain, &after->steal_gain, 4) || memcmp(&w.glc, &after->glc, 4) ||
        memcmp(&w.grc, &after->grc, 4)) {
        fprintf(stderr, "SYNTH_QUICK_CHECK: voice %d (engine %d): the settled loop differs from the full one\n",
                after->vi, after->engine);
        abort();
    }
}
#endif
/* upstream's low_cut (fm1-loom 69c6b13), mono, its coefficient made by voice_chunk when the value moves: a 12 dB high-pass,
 * x less its one-pole low, twice. A pass before the filter's, over the same samples (n, n0 to the next sub-block's start); it
 * stays out of line and in the flash (tools/size_fns.py RAM_FAR), so the voice path's RAM code grows by the call only */
static __attribute__((noinline)) void low_cut(float k, float *h, float *x, int n0, int n)
{
    float a = h[0], b = h[1];
    for (; n > 0; n -= n0, x += n0, n0 = n < SUB ? n : SUB) {
        for (int j = 0; j < n0; j++) {
            float u;
            a += k * (x[j] - a);
            u = x[j] - a;
            b += k * (u - b);
            x[j] = u - b;
        }
        a = fm_flush(a);
        b = fm_flush(b);
    }
    h[0] = a;
    h[1] = b;
}
/* a voice at rest: its amp envelope at its sustain, its gains settled, its filter standing. The boundaries to come in the
 * chunk change nothing */
SY_INLINE int voice_still(const voice_t *v)
{
    return v->amp.stage == ENV_SUSTAIN && v->amp_cur + v->amp_step == v->amp_cur &&
           (v->flt.stage == ENV_SUSTAIN || v->flt.stage == ENV_OFF);
}
static void voice_samples(const synth_plan_t *pl, voice_t *v, float *l, float *r, int m, const core_own_t *co)
{
    float bl[SY_CHUNK], *xl = bl;                /* (xl: the sample at i) */
    int i = 0, ahead = 0, done = 0, end_at = -1; /* (done: the engine's, filter's and character's passes are up to here) */
    env_t amp_end;
    VP_T0();
    while (i < m) {
        const int aligned = (v->pos & (SUB - 1)) == 0;
        int k = SUB - (v->pos & (SUB - 1)), settled;
        if (k > m - i)
            k = m - i;
        VP_SKIP();
        if (aligned || v->fresh) {
#ifdef SYNTH_QUICK_CHECK
            voice_t vw = *v;                     /* (the boundary whole, on a copy: the filter must indeed stand) */
            if (i < done)
                voice_subblock(pl, &vw, aligned, 0);
#endif
            voice_subblock(pl, v, aligned, i < done);
#ifdef SYNTH_QUICK_CHECK
            if (i < done && memcmp(&vw, v, sizeof vw)) {
                fprintf(stderr, "SYNTH_QUICK_CHECK: voice %d (engine %d): the filter does not stand at a boundary its pass "
                        "is past\n", v->vi, v->engine);
                abort();
            }
#endif
        }
        VP_ADD(v, VP_SUB);
        if (i >= done) {
            int n = k;
            if (ahead) {                         /* (knit's oscillators made for the whole call already: below) */
                xl = bl + i;
            } else if (i == 0 && AHEAD_ON(v->engine) && v->steal_phase != 1 && m <= SY_CHUNK) {
                /* knit's oscillators depend on the chunk's values alone (its pitch, detune, gains: voice_chunk), and m
                 * stays inside a chunk: all of them at once, each oscillator's set-up once instead of a sub-block's
                 * worth of times; the filter and the character follow it over the rest of the call where the filter
                 * stands (flt_stands), else a sub-block at a time, as the outputs do unless the voice is still (a
                 * pending steal starts its note at a sub-block's start: then a sub-block at a time). The same samples.
                 * (rated-320 2026-11-04) the same for every engine whose run reads only the chunk's values and its own
                 * state, with no SUB-sized buffer and no per-call rate: jacquard, rayon, bellows, trio (not
                 * cane, voile: SUB buffers; sample, slice: they end their amp envelope mid-run) */
                env_t amp0 = v->amp;
                eng_run(v, bl, m, co, pl->sets);
                wt_tap_write(v, bl, m);          /* (the host's tap of a frames voice: synth.h) */
                ahead = 1;
                /* (felt: renders the whole call as sub-blocks would) a voice that ended in the call ends its envelope
                 * after that sample's sub-block, as a call a sub-block does: the sub-blocks before still step it */
                if (v->engine == EG_HYBRID && v->own->hy_end >= 0) {
                    end_at = v->own->hy_end;
                    amp_end = v->amp;
                    v->amp = amp0;
                }
            } else {
                xl = bl;
                eng_run(v, xl, k, co, pl->sets);
                wt_tap_write(v, bl, k);
            }
            VP_ADD(v, VP_ENG);
            if (ahead && aligned && end_at < 0 && !v->steal_phase && flt_stands(v))
                n = m - i;                       /* (one pass each over the rest of the call) */
#ifdef PLAT_HOST
            if (synth_host_raw && synth_host_raw_n + (uint32_t)n <= SYNTH_HOST_RAW_MAX) {   /* (synth_test's tap: the
                                                  * raw engine output a pass at a time, before any low cut) */
                memcpy(synth_host_raw + synth_host_raw_n, xl, (size_t)n * 4);
                synth_host_raw_k[synth_host_raw_nk++] = (uint8_t)n;
                synth_host_raw_n += (uint32_t)n;
            }
            if (synth_host_inj) {                /* (and its injection: another input to the cut and the filter) */
                memcpy(xl, synth_host_inj + synth_host_inj_n, (size_t)n * 4);
                synth_host_inj_n += (uint32_t)n;
            }
#endif
#ifdef SYNTH_COUNT
            {
                const int e = v->engine < NENGINE ? v->engine : 0;
                const unsigned long subs = (unsigned long)(n - k + SUB - 1) / SUB + 1;
                sc_sub[e] += subs;
                if (v->c.ctype == CT_OFF) {
                    int j, z = v->f[0] == 0.0f && v->f[1] == 0.0f && v->f[2] == 0.0f && v->f[3] == 0.0f;
                    for (j = 0; z && j < n; j++)
                        z = xl[j] == 0.0f;
                    sc_quiet[e] += z ? subs : 0; /* (LOOM 12f3c78's v_quiet, our shape: exact silence in, the filter at
                                                  * rest, no character stage) */
                }
            }
#endif
            if (v->c.hpk > 0.0f)                 /* the low cut: the pass before the filter's */
                low_cut(v->c.hpk, v->hp, xl, k, n);
            flt_pass(v->fa, v->f, v->c.kq, v->c.ftype, xl, k, n);
            if (v->c.ctype != CT_OFF)
                char_voice(v->c.cx, v->cz, v->c.ctype, xl, k, n);
            done = i + n;
        }
        settled = VS_SETTLED(v);
        if (settled && done - i > k && voice_still(v))
            k = done - i;
#ifdef SYNTH_COUNT
        if (v->c.ctype == CT_OFF) {
            const int e = v->engine < NENGINE ? v->engine : 0;
            const unsigned long subs = (unsigned long)(k + SUB - 1) / SUB;
            const int st = v->glc + v->gl_step == v->glc && v->grc + v->gr_step == v->grc &&
                           v->sg_step == 0.0f;   /* (vs_settled's condition) */
            sc_mono[e] += subs;
            sc_set[e] += st ? subs : 0;
            sc_set1[e] += st && v->steal_gain == 1.0f ? subs : 0;    /* (its first form, 2026-11-18) */
        }
#endif
        if (settled) {
#ifdef SYNTH_QUICK_CHECK
            voice_t vb = *v;
            float l0[SY_CHUNK], r0[SY_CHUNK];
            memcpy(l0, l + i, (size_t)k * 4); memcpy(r0, r + i, (size_t)k * 4);
#endif
            out_mono(v, xl, l + i, r + i, k, 1, co);
#ifdef SYNTH_QUICK_CHECK
            vs_check(v, &vb, xl, l0, r0, l + i, r + i, k, co);
#endif
        } else
            out_mono(v, xl, l + i, r + i, k, 0, co);
        VP_ADD(v, VP_LOOP);
        if (end_at >= 0 && end_at < i + k) {
            v->amp = amp_end;
            end_at = -1;
        }
        i += k;
        xl += k;
        v->pos = (uint16_t)(v->pos + k);
    }
}

#ifdef PLAT_HOST
/* (the host's: no device caller) the range into sinks of its own at the melodic group's scales (FQ_GRP, FQ_SND: what
 * the engine's group sinks hold, so dsp_hash measures them), a piece of SYN_BUS frames at a time, each settled and then
 * added as floats into the caller's buffers */
static float sr_l[SYN_BUS], sr_r[SYN_BUS], sr_s1[SYN_BUS], sr_s2[SYN_BUS];
void synth_render(synth_t *s, int v0, int v1, float *l, float *r, float *s1, float *s2, uint32_t n)
{
    static const fq_sink_t k = {sr_l, sr_r, sr_s1, sr_s2, FQ_GRP, FQ_SND};
    uint32_t at, j, m;
    for (at = 0; at < n; at += m) {
        m = n - at < SYN_BUS ? n - at : SYN_BUS;
        for (j = 0; j < m; j++)
            sr_l[j] = sr_r[j] = sr_s1[j] = sr_s2[j] = 0.0f;
        host_post_clear(s);                      /* (a piece is a bus stretch: each track posted once in it) */
        synth_render_on(s, v0 == 0 && v1 < NVOICE, v0, v1, &k, m);   /* (the second core's: [0, k), k < 16) */
        fq_settle(sr_l, FQ_GRP, m);
        fq_settle(sr_r, FQ_GRP, m);
        fq_settle(sr_s1, FQ_SND, m);
        fq_settle(sr_s2, FQ_SND, m);
        for (j = 0; j < m; j++) {
            l[at + j] += sr_l[j];
            r[at + j] += sr_r[j];
            s1[at + j] += sr_s1[j];
            s2[at + j] += sr_s2[j];
        }
    }
}
#endif

/* the queue's order (engine.c ws_take0k / ws_take1k: the second core takes from the bottom, the first from the top), its
 * items voices (data-centric render spec 1.5): every voice of a track's group, a track's voices together, descending by
 * index within it. The layout is a valley (spec §5.2): the heaviest tracks' blocks stand at the two ends -- lane 0 at
 * the queue's top (the first core's end), lane 1 at its bottom (the second core's end) -- and the lightest meet in the
 * middle, so the shared track's after-wait post and the last claim shrink at the middle while heavy work starts in
 * parallel at both ends. Tracks are ranked dearest first by their total: the sum of its voices' costs (each at least 1:
 * a ringing tail's lead, a borrowed silent voice at synth_voice_cost's 0, is an item at 1 or its Insert 2 would never
 * render) plus its post cost in units (trk_plan_t post_m: round(post_m / COST_TICKS_UNIT), clamped 0..40, 0 until
 * measured; the order reads the plan's value). Ties: the lower engine first, then the lower lead (the insertion keeps
 * the earlier of equals; the engine key is the parent's, kept as a stable rule: LPT may part equals anyway). LPT sends
 * each ranked track to the lane with the less total so far (tie to lane 0); a track in out (the drums group, which the
 * engine takes out of the queue after: dg_group) is laid in lane 1 with no total, so the lanes balance what stays. Lane 1 is laid from the queue's bottom upward
 * (dearest first, the lightest at the middle); lane 0 from the top downward (dearest at the top, its lightest at the
 * middle). Each block stays contiguous, its voices by index from its top, so descending from the bottom. A free voice
 * is silent and not in it (each take is a sync between the cores): synth_idle moves it on. Each item's runs are
 * written where its track is laid (engine.c ws_take0k / ws_take1k): r0[i] the track's items from its lowest queue
 * index up to i, r1[i] from i up to its highest -- a track one block, so no item's track is read for them. Returns
 * how many are in it. The device's order, both builds (the host's synth_host_order_dev) */
static int order_dev(const synth_t *s, int8_t *ord, uint8_t *r0, uint8_t *r1, uint32_t out)
{
    int c[NITEM], u[NITEM], nu = 0, n = 0, vi, j, k, e, lt0 = 0, lt1 = 0;
    uint32_t lane1 = 0;
    for (vi = 0; vi < NITEM; vi++) {             /* the tracks, each by its lead (its group's first voice by index) */
        int ck = 0;
        if (!s->grp[vi] || s->lead[s->grp[vi] - 1] != vi)
            continue;
        for (j = vi; j < NITEM; j++)
            if (s->grp[j] == s->grp[vi]) {
                const int cj = synth_voice_cost(s, j);
                ck += cj < 1 ? 1 : cj;
                n++;                             /* (the queue's length: every voice of every track) */
            }
        {
            const float pm = s->pl.t[s->grp[vi] - 1].post_m;
            if (pm > 0.0f) {
                const int pu = (int)(pm / COST_TICKS_UNIT + 0.5f);
                ck += pu < 0 ? 0 : pu > 40 ? 40 : pu;
            }
        }
        for (j = nu; j > 0 && (c[j - 1] < ck || (c[j - 1] == ck && item_engine(s, u[j - 1]) > item_engine(s, vi))); j--) {
            u[j] = u[j - 1];
            c[j] = c[j - 1];
        }
        u[j] = vi;
        c[j] = ck;
        nu++;
    }
    for (k = 0; k < nu; k++) {                   /* LPT: to the lighter lane so far, a tie to lane 0 */
        if (out >> (s->grp[u[k]] - 1) & 1u)
            lane1 |= 1u << k;                    /* (taken out after: no lane's total) */
        else if (lt0 <= lt1)
            lt0 += c[k];
        else {
            lt1 += c[k];
            lane1 |= 1u << k;
        }
    }
    {
        int lo = 0, hi = n;                      /* (lane 1 fills upward from the bottom, lane 0 downward from the top) */
        for (k = 0; k < nu; k++) {
            const int want = s->grp[u[k]];
            int cnt = 0, p;
            for (vi = u[k]; vi < NITEM; vi++)
                cnt += s->grp[vi] == want;
            if (lane1 >> k & 1u) {               /* lane 1: the dearest at the bottom, the lightest at the middle */
                e = lo + cnt - 1;
                p = lo + cnt;
                for (vi = u[k]; vi < NITEM; vi++)
                    if (s->grp[vi] == want) {
                        ord[--p] = (int8_t)vi;
                        r1[p] = (uint8_t)(e - p + 1);
                    }
                for (p = lo; p <= e; p++)
                    r0[p] = (uint8_t)(p - lo + 1);
                lo += cnt;
            } else {                             /* lane 0: the dearest at the top, the lightest at the middle */
                e = hi - 1;
                p = hi;
                for (vi = u[k]; vi < NITEM; vi++)
                    if (s->grp[vi] == want) {
                        ord[--p] = (int8_t)vi;
                        r1[p] = (uint8_t)(e - p + 1);
                    }
                for (vi = hi - cnt; vi <= e; vi++)
                    r0[vi] = (uint8_t)(vi - (hi - cnt) + 1);
                hi -= cnt;
            }
        }
    }
    return n;
}
#ifdef PLAT_HOST
HOST_INSTR static int host_vrev = -1;            /* (LOOM_VREV=1: a track's voices ascending, read once) */
HOST_INSTR static int host_odev = -1;            /* (LOOM_ORDER_DEV=1: the device's order, read once) */
#endif
/* the simulator's: the tracks by their lead's index, the highest at the bottom, every voice of each, descending by
 * index (LOOM_VREV=1: ascending -- the join's sums the same either way: the shuffle test) -- the index order emitted
 * turned, as the device's is; a free voice, silent, synth_idle's as the device's.
 * LOOM_ORDER_DEV=1: the device's order (order_dev; LOOM_VREV ignored), so the host reaches the code only the device's
 * order does, its tracks out of index order (data-centric render spec 4.5b 1: the drums group's sum order; the valley,
 * the claims' runs and the post cost are code the index order never reaches). Here every
 * sounding voice costs 4 (synth_voice_cost), so it ranks the tracks by their sounding voices, then by engine; the
 * shuffle test and the mix dumps run a pass with it, and the bits must not move. The runs as order_dev's (a track's
 * block the same under LOOM_VREV: its voices reverse inside it) */
int synth_order(const synth_t *s, int8_t *ord, uint8_t *r0, uint8_t *r1, uint32_t out)
{
#ifndef PLAT_HOST
    return order_dev(s, ord, r0, r1, out);
#else
    int vi, j, p, n = 0;
    if (host_odev < 0) {
        const char *e = getenv("LOOM_ORDER_DEV");
        host_odev = e && *e == '1';
    }
    if (host_odev)
        return order_dev(s, ord, r0, r1, out);
    if (host_vrev < 0) {
        const char *e = getenv("LOOM_VREV");
        host_vrev = e && *e == '1';
    }
    for (vi = NITEM - 1; vi >= 0; vi--) {
        if (!s->grp[vi] || s->lead[s->grp[vi] - 1] != vi)
            continue;
        for (p = n, j = 0; j < NITEM; j++) {
            const int jj = host_vrev ? j : NITEM - 1 - j;
            if (s->grp[jj] == s->grp[vi])
                ord[n++] = (int8_t)jj;
        }
        for (j = p; j < n; j++) {                /* (the block [p, n): its runs) */
            r0[j] = (uint8_t)(j - p + 1);
            r1[j] = (uint8_t)(n - j);
        }
    }
    return n;
#endif
}
#ifdef PLAT_HOST
int synth_host_order_dev(const synth_t *s, int8_t *ord, uint8_t *r0, uint8_t *r1, uint32_t out)
{
    return order_dev(s, ord, r0, r1, out);
}
#endif
/* a silent voice n frames on: its place in the chunk, and at a chunk's start voice_chunk's counts -- all a render does
 * for a silent voice the device needs (synth_idle's, and synth_render_on's for a free voice in a caller's range) */
static void voice_idle(voice_t *v, uint32_t n)
{
    const uint32_t p = v->pos, c = (p + n + SY_CHUNK - 1u) / SY_CHUNK - (p + SY_CHUNK - 1u) / SY_CHUNK;   /* (the chunks
                                                  * that start in the n frames) */
    v->ck = (uint8_t)(v->ck + c);
    v->nchunk = (uint8_t)(v->nchunk + c);
    v->pos = (uint16_t)((p + n) % SY_CHUNK);
}
/* the voices left out of the queue (not among ord's first n): n frames on (voice_idle) */
void synth_idle(synth_t *s, const int8_t *ord, int nord, uint32_t n)
{
    uint32_t in = 0;
    int k, vi;
    for (k = 0; k < nord; k++)                   /* (every voice of a group is an item: the queue's voices) */
        in |= 1u << ord[k];
    for (vi = 0; vi < NVOICE; vi++)
        if (!(in >> vi & 1u))
            voice_idle(&s->v[vi], n);
}
void synth_scope_track(synth_t *s, int trk)
{
    (void)s;
    if (trk != scope_trk) {
        scope_trk = (int8_t)(trk >= 0 && trk < NTRK ? trk : -1);
        scope_got = 0;
        for (uint32_t k = 0; k < SCOPE_LEN; k++)  /* (the last track's samples gone) */
            scope_ring[0][k] = scope_ring[1][k] = 0;
    }
}
int synth_scope_read(int16_t *dst, int n, float *hz)
{
    uint32_t end = scope_f >> 1;                 /* (the places before this stretch's: whole) */
    int i;
    if (!scope_got)
        return 0;
    if (n > (int)SCOPE_SHOW)
        n = SCOPE_SHOW;
    for (i = 0; i < n; i++) {
        uint32_t k = (end - (uint32_t)n + (uint32_t)i) & (SCOPE_LEN - 1u);
        int32_t v = (int32_t)scope_ring[0][k] + (int32_t)scope_ring[1][k];
        dst[i] = (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v);
    }
    *hz = scope_hz;
    return n;
}
/* the sink's core context (voice-path ownership spec 5): what a post may touch of its core's, reached through it, never
 * by name -- the core's pair and held track, its scope snapshot and ring, its USB tap and limit flag -- the scope's two
 * inputs for this call (scoped: the track is the scoped one; scope_f: the stretch's first frame), and the post's own
 * two: the group sink it goes into (k, the caller's: its core's) and the posted track (trk). Built per call on the
 * wrapper's stack from its own s, c, trk and k (sink_bind), never a static: host programs hold more than one synth_t.
 * The host's seam checks k against the caller's and the sink's registered core (audit_check_sink,
 * synth_host_sink_core) */
typedef struct {
    float (*bus)[SYN_BUS];                       /* s->bus[c]: the core's pair */
    uint8_t *bus_trk;                            /* &s->bus_trk[c]: the track the pair holds (0xFF once posted) */
    float *was;                                  /* scope_was[c]: the scope's and the tap's snapshot */
    int16_t *ring;                               /* scope_ring[c & 1]: the scope's ring */
    const synth_tap_t *tap;                      /* &synth_tap[c]: the USB tap */
    volatile uint8_t *fq;                        /* &fq_flag[c]: the integer sinks' limit flag (fq_rng_end_at) */
    uint8_t scoped;                              /* trk == scope_trk */
    uint32_t scope_f;                            /* scope_f: the frames before this stretch */
    const fq_sink_t *k;                          /* the group sink this post goes into (the caller's) */
    int trk;                                     /* the posted track */
} sink_core_t;
/* a sink call's binding (spec 5): what the public wrapper (synth_bus_out, synth_kit_ring, synth_kit_slots) hands its
 * inner function (bus_post, kit_ring, kit_slots), which names no synth_t -- the track's plan, sink and slots, and a
 * post's core context (its group sink and track among them). A kit takes no core (c -1) and no sink (k 0): no plan, x
 * zero. The host's audit checks every field against the ground truth for (s, c, trk, k) (AUDIT_SINK_CTX:
 * audit_check_sink) */
typedef struct {
    const trk_plan_t *tp;                        /* &s->pl.t[trk] (a kit's: 0) */
    trk_sink_t *tk;                              /* &s->tk[trk] */
    uint8_t (*sl)[EFX_SLOT_BYTES];               /* s->sl[trk]: Insert 1 and 2 */
    sink_core_t x;                               /* a post's core context (a kit's: zero) */
} sink_bind_t;
static inline sink_bind_t sink_bind(synth_t *s, int c, int trk, const fq_sink_t *k)
{
    sink_bind_t b = {c < 0 ? 0 : &s->pl.t[trk], &s->tk[trk], s->sl[trk], {0}};
    if (c >= 0)
        b.x = (sink_core_t){s->bus[c], &s->bus_trk[c], scope_was[c], scope_ring[c & 1], &synth_tap[c], &fq_flag[c],
                            (uint8_t)(trk == scope_trk), scope_f, k, trk};
    return b;
}
/* a voice of the scoped track: what it added to l + r (d: l + r less what they were before it, from sample at of the
 * stretch on: was_diff), halved (before the pan) and a pair's mean (half the rate), into its core's ring (x). In the flash
 * (tools/size_fns.py RAM_FAR): the render in RAM keeps only the copy; this calls nothing back */
static void scope_take(const sink_core_t *x, const float *d, int m, int at)
{
    int16_t *ring = x->ring;
    uint32_t f = x->scope_f + (uint32_t)at;
#if AUDIT_ON
    audit_scope++;
#endif
    for (int j = 0; j < m; j++) {
        uint32_t k = (f + (uint32_t)j) >> 1 & (SCOPE_LEN - 1u);
        int32_t v = (int32_t)ring[k] + (int32_t)(fm_clampf(d[j] * 0.25f, -1.0f, 1.0f) * 32767.0f);
        ring[k] = (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v);
    }
}
synth_tap_t synth_tap[2];
/* the track's m samples from frame at into its sample of the sink: what the bus added to the mix (d: L + R now, less
 * before, was_diff), over the centre's two gains (the constant-power pair: a mono source comes back at its level) */
static __attribute__((noinline)) void tap_bus(const synth_tap_t *tp, int trk, const float *d, uint32_t at, int m,
                                               float k)
{
#if AUDIT_ON
    audit_tap++;
#endif
    for (int j = 0; j < m; j++) {
        uint32_t f = at + (uint32_t)j;
        int16_t *q = (f < tp->run ? tp->p + f * tp->stride : tp->p2 + (f - tp->run) * tp->stride) + trk;
        float x = fm_clampf(d[j] * k, -65536.0f, 65536.0f) + (float)*q;
        *q = (int16_t)(x > 32767.0f ? 32767 : x < -32768.0f ? -32768 : (int32_t)x);
    }
}

#if AUDIT_ON
/* (the host's audit) the voice bracket's identity: the call's own v is s->v[vi] and its own the ground truth's
 * synth_vown[vi] (voice-path ownership spec 7), 0 good. audit_voice_arg wraps the call's argument itself (AUDIT_V at
 * voice_render's two callers, at its site: audit_seam_v counts each, so a seam deleted from a caller is a 0 in the
 * summary): a voice handed for another, or a voice whose own names another's, fails the run */
int audit_check_voice(const synth_t *s, int vi, const voice_t *v)
{
    return vi < 0 || vi >= NVOICE || !v || v != &s->v[vi] || v->own != &synth_vown[vi];
}
static voice_t *audit_voice_arg(int at, const synth_t *s, int vi, voice_t *v)
{
    if (!audit_armed())
        return v;
    audit_seam_v[at & 1]++;
    if (audit_check_voice(s, vi, v)) {
        char why[128];
        snprintf(why, sizeof why, "voice own: voice %d's call handed s->v[%ld], its own synth_vown[%ld]", vi,
                 v ? (long)(v - s->v) : -1L, v && v->own ? (long)(v->own - synth_vown) : -1L);
        audit_fail(why);
    }
    return v;
}
#define AUDIT_V(at, s, vi, v) audit_voice_arg(at, s, vi, v)
/* a slot's, item vi's: the same bracket and count (tail_render has voice_render's two callers) */
static tail_t *audit_tail_arg(int at, synth_t *s, int vi, tail_t *z)
{
    if (!audit_armed())
        return z;
    audit_seam_v[at & 1]++;
    if (vi < NVOICE || vi >= NITEM || z != &s->tail[vi - NVOICE])
        audit_fail("tail own: an item's call handed another's slot");
    return z;
}
#define AUDIT_T(at, s, vi, z) audit_tail_arg(at, s, vi, z)
/* the voice bracket's core context: the call's own co is &core_own[c], and each of its fields c's storage (spec 7), 0
 * good. audit_core_arg wraps the call's argument itself (AUDIT_CO at voice_render's two callers, counted by its site:
 * audit_seam_co) */
int audit_check_core(int c, const core_own_t *co)
{
    return c < 0 || c > 1 || co != &core_own[c] || co->fq != &fq_flag[c] || co->prof != synth_prof[c] ||
           co->worst != synth_vworst[c] || co->tails != &tail_blk[c] || co->work != &meng_work[c] || co->id != c
#if XY_VPROF
           || co->vprof != synth_vprof[c] || co->vp_mask != &synth_vp_mask
#endif
        ;
}
static const core_own_t *audit_core_arg(int at, int c, const core_own_t *co)
{
    if (!audit_armed())
        return co;
    audit_seam_co[at & 1]++;
    if (audit_check_core(c, co)) {
        char why[128];
        snprintf(why, sizeof why, "core own: core %d's call handed core_own[%ld]", c,
                 co ? (long)(co - core_own) : -1L);
        audit_fail(why);
    }
    return co;
}
#define AUDIT_CO(at, c, co) audit_core_arg(at, c, co)
/* a sink call's binding (sink_bind_t): built for its own track -- the plan's, the sink's and the slots' track trk --
 * and, a post's, for its own core c, each of x's fields c's storage and the scope's inputs this call's, its group sink
 * the caller's k and its track field trk, k not registered to the other core (synth_host_sink_core); a kit's (c -1) no
 * plan, no core, no sink and no track (spec 7). sink_wrong: what is wrong, the first field that is, into why (0
 * good). AUDIT_SINK_CTX, in each public wrapper after its binding, checks what the inner call is handed (counted by
 * kind, one wrapper each: audit_seam_sink) */
#define SINK_SAME(a, b) ((const void *)(a) == (const void *)(b))
#define SINK_WRONG(...) return (snprintf(why, cap, __VA_ARGS__), 1)
static int sink_wrong(int kind, const sink_bind_t *b, const synth_t *s, int c, int trk, const fq_sink_t *k, char *why,
                      size_t cap)
{
    const sink_core_t *x = b ? &b->x : 0;
    int kc;
    if (!b)
        SINK_WRONG("no binding");
    if (!s || trk < 0 || trk >= NTRK)
        SINK_WRONG("a track out of range");
    if (!SINK_SAME(b->tk, &s->tk[trk]))
        SINK_WRONG("track %ld's sink", b->tk ? (long)(b->tk - s->tk) : -1L);
    if (!SINK_SAME(b->sl, s->sl[trk]))
        SINK_WRONG("another track's slots");
    if (kind == AUDIT_POST) {
        if (c < 0 || c > 1)
            SINK_WRONG("a core out of range");
        if (!SINK_SAME(b->tp, &s->pl.t[trk]))
            SINK_WRONG("track %ld's plan", b->tp ? (long)(b->tp - s->pl.t) : -1L);
        if (!SINK_SAME(x->bus, s->bus[c]))
            SINK_WRONG("core %ld's pair",
                       x->bus ? (long)((const float (*)[2][SYN_BUS])(const void *)x->bus - s->bus) : -1L);
        if (!SINK_SAME(x->bus_trk, &s->bus_trk[c]))
            SINK_WRONG("another core's held track");
        if (!SINK_SAME(x->was, scope_was[c]))
            SINK_WRONG("another core's scope snapshot");
        if (!SINK_SAME(x->ring, scope_ring[c & 1]))
            SINK_WRONG("another core's scope ring");
        if (!SINK_SAME(x->tap, &synth_tap[c]))
            SINK_WRONG("another core's USB tap");
        if (!SINK_SAME(x->fq, &fq_flag[c]))
            SINK_WRONG("another core's limit flag");
        if (x->scoped != (trk == scope_trk))
            SINK_WRONG("another track's scope flag");
        if (x->scope_f != scope_f)
            SINK_WRONG("another stretch's scope frame");
        if (x->trk != trk)
            SINK_WRONG("track %d in its trk field", x->trk);
        if (x->k != k) {
            const int hc = host_sink_core_of(x->k);
            if (hc < 0)
                SINK_WRONG("a group sink not the caller's (unregistered)");
            SINK_WRONG("a group sink not the caller's (core %d's)", hc);
        }
        if ((kc = host_sink_core_of(k)) >= 0 && kc != c)
            SINK_WRONG("core %d's group sink", kc);
        return 0;
    }
    if ((kind != AUDIT_RING && kind != AUDIT_SLOTS) || c != -1)
        SINK_WRONG("a core for a kit");
    if (b->tp || x->bus || x->bus_trk || x->was || x->ring || x->tap || x->fq || x->scoped || x->scope_f)
        SINK_WRONG("a post's plan or core context for a kit");
    if (x->k || x->trk)
        SINK_WRONG("a group sink or a track for a kit");
    return 0;
}
#undef SINK_WRONG
#undef SINK_SAME
int audit_check_sink(int kind, const void *ctx, const synth_t *s, int c, int trk, const fq_sink_t *k)
{
    char why[96];
    return sink_wrong(kind, ctx, s, c, trk, k, why, sizeof why);
}
void audit_sink_ctx(int kind, const void *ctx, const synth_t *s, int c, int trk, const fq_sink_t *k)
{
    char what[96];
    if (!audit_armed())
        return;
    audit_seam_sink[kind & 3]++;
    if (sink_wrong(kind, ctx, s, c, trk, k, what, sizeof what)) {
        char why[192];
        snprintf(why, sizeof why, "sink own: %s track %d core %d's call handed %s",
                 kind == AUDIT_POST ? "post" : kind == AUDIT_RING ? "ring" : "slots", trk, c, what);
        audit_fail(why);
    }
}
#else
#define AUDIT_V(at, s, vi, v) (v)
#define AUDIT_T(at, s, vi, z) (z)
#define AUDIT_CO(at, c, co) (co)
#endif
static float tail_par(const synth_plan_t *pl, int trk, int p, float off);
#include "pulse_tail.h"
#include "tail.h"

/* one voice's n frames into a core's bus pair (an integer sink: fq_put, Q9.23): its chunks, its state and its time. A
 * silent voice's place moves on without samples. The voice path's entry (data-centric render spec 4.6): it sees the
 * stretch's plan, const, its own voice and the pair; its callers (synth_take_voice, synth_render_trk) hold the pair's
 * track (bus_trk). Out of line, in the RAM (tools/size_fns.py): the one copy of the inlined voice path. restrict: the
 * three are disjoint (the plan, s->v[vi], s->bus[c]), and the pair one array, its right SYN_BUS past its left, as
 * when this was inlined into its caller beside s -- else every store into the pair would reload the voice's state and
 * hold l and r in two registers (measured with (l, r): the body's stack operands 407 -> 490, free SRAM -320 B) */
static __attribute__((noinline)) void voice_render(const synth_plan_t *restrict pl, voice_t *restrict v,
                                                   const core_own_t *co, float (*restrict pair)[SYN_BUS], uint32_t n)
{
    float *const l = pair[0], *const r = pair[1];
    uint32_t i = 0, t0 = 0, tc = 0, tk = 0;
    const int timed = co->clk && (v_sounding(v) || v->pos == 0);
    if (timed) {
        t0 = co->clk();
        v->own->info = (uint8_t)((v->own->info & 32u) | (v->engine & 31u) | (v->fresh & 2 ? 32u : 0u) |
                                 (co->id ? 64u : 0u) | 128u);
    }
    /* a note started since the last render: its parameters now, from this stretch's first slot (at a chunk's start
     * the chunk's own configuration below is the first). VOX's pending re-strike too: it keeps the table now, but
     * its new pitch and restarted gestures need this chunk's configuration before its first vox_run */
    if ((v->fresh & 2) || (v->engine == EG_VOX && v->o[0] > 0.5f && v->o[0] < 1.5f && v->o[3] > 0.5f)) {
        v->fresh &= (uint8_t)~2u;
        if (v->pos != 0) {
            uint8_t ck = v->ck;
            if (timed)
                tk = co->clk();
            voice_chunk(pl, v);
            if (timed) {
                tk = co->clk() - tk;
                tc += tk;
                VP_CHUNK(v, 1, tk);
            }
            v->ck = ck;
            v->nchunk = (uint8_t)(v->nchunk - 1);
        }
    }
    if (v->engine == EG_H1)                     /* a held voice may start this call mid-chunk */
        v->c.ex[13] = pl->bpm;
    while (i < n) {
        uint32_t m = SY_CHUNK - v->pos;
        if (m > n - i)
            m = n - i;
        if (v->pos == 0) {
            const int fresh = v->fresh != 0;
            if (timed)
                tk = co->clk();
            voice_chunk(pl, v);
            if (timed) {
                tk = co->clk() - tk;
                tc += tk;
                VP_CHUNK(v, fresh, tk);
            }
        }
        if (v_sounding(v))
            voice_samples(pl, v, l + i, r + i, (int)m, co);
        else
            v->pos = (uint16_t)(v->pos + m);
        if (v->pos >= SY_CHUNK)
            v->pos = 0;
        i += m;
    }
    if (timed) {
        tk = co->clk() - t0;
        v->own->blk += tk;
#ifndef PLAT_HOST
        if (LOAD_PRICE_START && (v->own->info & 32u) && v->fresh_m < 0.0f && n >= 32u && v_sounding(v))
            v->fresh_m = ((float)tk + pl->t[v->trk].cost_m * (float)(SYN_BUS - n)) * (1.0f / (float)SYN_BUS);
                                                 /* (a note's first block, its stretch measured and the block's rest at
                                                  * the track's cost_m -- a block's rate a frame, as load_add prices it,
                                                  * the set-up not scaled up by a short stretch. Priced once, never a
                                                  * running mean.
                                                  * info's 32: a note started outside the render (synth_note_on's
                                                  * fresh 2), so a steal's note, begun inside one that is mostly the
                                                  * old note's fade, is not a sample: the price is the direct
                                                  * starts') */
#endif
        if (n >= 32u && !(v->own->info & 32u) && v_sounding(v)) {   /* the split's costs: a running mean of the
                                                                       * voice's time a frame, not its first render's
                                                                       * (its set-up) */
            float x = (float)tk / (float)n;
            v->cost_m = v->cost_m > 0.0f ? v->cost_m + (x - v->cost_m) * 0.25f : x;
        }
        co->prof[NENGINE] += tc;
        co->prof[v->engine < NENGINE ? v->engine : 0] += tk - tc;
        if (tk > co->worst[0]) {
            co->worst[0] = tk;
            co->worst[1] = v->engine;
            co->worst[2] = n;
        }
    }
}

efx_slot_t *synth_slot(synth_t *s, int trk, int which)
{
    if (!s || trk < 0 || trk >= NTRK || which < 0 || which > 1)
        return 0;
    return (efx_slot_t *)(void *)s->sl[trk][which];
}
int synth_voice_grp(const synth_t *s, int vi)
{
    return vi >= 0 && vi < NITEM && s->grp[vi] ? s->grp[vi] - 1 : -1;
}
int synth_voice_trk(const synth_t *s, int vi)
{
    if (vi < 0 || vi >= NVOICE)
        return synth_voice_grp(s, vi);
    return s->grp[vi] && s->grp[vi] <= NTRK ? s->grp[vi] - 1 : s->v[vi].trk < NTRK ? s->v[vi].trk : -1;   /* (a bus's lead: the bus's track) */
}
void synth_bus_begin(synth_t *s, int core)
{
    bus_pair_clear(s, core, SYN_BUS);
}
#ifdef PLAT_HOST
static void host_poison_at(const synth_t *s, int c, int vi)   /* (app/host.c LOOM_C2_DIMS' poison_core: the voice's
                                                                 * core and the track its pair holds) */
{
    if (vi == host_poison_vi) {
        synth_host_poison_core = c;
        synth_host_poison_trk = s->bus_trk[c];
        host_poison_vi = -1;
    }
}
#endif
/* A kit's two slots on its summed pair (LOOM 543e088's synth_kit_slots): Insert 1 then 2, every entry a stage, after the
 * kit's bus filter. `kick` is what a slot that hears (efx_hears) is given beside the pair, 0 for none. A block the kit
 * renders only for its tail (synth_kit_ring: not sounding) runs Insert 2 alone, as a synth track's tail does. The
 * inner call sees the track's sink const: it reads the bus_tail synth_kit_ring wrote on the first core (the hand-over,
 * ordered by ws_d0done), and a write to it from the second does not compile */
static void kit_slots(const trk_sink_t *tk, uint8_t (*sl)[EFX_SLOT_BYTES], float *l, float *r, const float *kick,
                      int n)
{
    for (int w = tk->bus_tail; w < 2; w++)
        efx_slot_run_in((efx_slot_t *)(void *)sl[w], l, r, kick, n);
}
void synth_kit_slots(synth_t *s, int trk, float *l, float *r, const float *kick, int n)
{
    if (!s || trk < 0 || trk >= NTRK || n <= 0)
        return;
    const sink_bind_t b = sink_bind(s, -1, trk, 0);
    AUDIT_BEGIN(AUDIT_SLOTS, s, -1, -1, trk, (uint32_t)n, l, r);
    AUDIT_SINK_CTX(AUDIT_SLOTS, &b, s, -1, trk, 0);
#if XY_INSPROF
    const uint32_t ip = synth_clock ? synth_clock() : 0u;
#endif
    kit_slots(b.tk, b.sl, l, r, kick, n);
#if XY_INSPROF
    synth_insprof[INSP_K * trk + INSP_I2] += (synth_clock ? synth_clock() : 0u) - ip;
#endif
    AUDIT_END();
}
/* 1: the kit must render this block -- while it sounds, then for a hold of KIT_HOLD_N frames (0.1 s), then while a
 * slot still rings (efx_slot_rings). A kit whose two slots are off keeps nothing beyond `sounding`. The inner call
 * writes its track's sink alone and reads its slots */
static int kit_ring(trk_sink_t *tk, const uint8_t (*sl)[EFX_SLOT_BYTES], int sounding, int n)
{
    int w, off = 1;
    if (sounding) {
        tk->bus_tail = 0;                        /* (read by synth_kit_slots: both inserts while the kit sounds) */
        tk->kit_hold = KIT_HOLD_N;
        return 1;
    }
    for (w = 0; w < 2; w++)
        off &= efx_slot_off((const efx_slot_t *)(const void *)sl[w]);
    if (off) {
        tk->bus_tail = 1;
        tk->kit_hold = 0;
        return sounding;
    }
    /* a tail's block: Insert 2, and Insert 1 too while it holds an effect with a tail of its own (ins1_tails) */
    tk->bus_tail = (uint8_t)!ins1_tails((const efx_slot_t *)(const void *)sl[0], tk->kit_hold != 0);
    if (tk->kit_hold) {
        tk->kit_hold = n >= (int)tk->kit_hold ? 0 : (uint16_t)(tk->kit_hold - (uint16_t)(n > 0 ? n : 0));
        return 1;
    }
    for (w = 0; w < 2; w++)
        if (efx_slot_rings((const efx_slot_t *)(const void *)sl[w]))
            return 1;
    return 0;
}
int synth_kit_ring(synth_t *s, int trk, int sounding, int n)
{
    int ring;
    if (!s || trk < 0 || trk >= NTRK)
        return sounding;
    const sink_bind_t b = sink_bind(s, -1, trk, 0);
    AUDIT_BEGIN(AUDIT_RING, s, -1, -1, trk, (uint32_t)(n > 0 ? n : 0), 0, 0);
    AUDIT_SINK_CTX(AUDIT_RING, &b, s, -1, trk, 0);
    ring = kit_ring(b.tk, (const uint8_t (*)[EFX_SLOT_BYTES])b.sl, sounding, n);
    AUDIT_END();
    return ring;
}
/* 1: either of the kit's slots has an effect (wanted or running) that hears the kicks (efx_hears) */
int synth_kit_hears(synth_t *s, int trk)
{
    int w;
    if (!s || trk < 0 || trk >= NTRK)
        return 0;
    for (w = 0; w < 2; w++) {
        const efx_slot_t *e = (const efx_slot_t *)(const void *)s->sl[trk][w];
        if (efx_hears(efx_slot_ef(e)) || efx_hears(efx_slot_run_ef(e)))
            return 1;
    }
    return 0;
}
/* the first core's bus pair's left side, as the kicks' feed: free during the drums, which render before the first core's
 * first pair use (the drums group's range render clears it at synth_bus_begin, a take at a track's first voice), and
 * free again once the shared track is posted (synth_join_post); tools/lint_split_ready.py holds that order */
float *synth_kit_scratch(synth_t *s)
{
    return s->bus[0][0];
}
/* the scope's and the tap's snapshot of a group's pair before a track's bus adds into it (was_take: l + r), and what
 * the bus added (was_diff, in place: was becomes l + r less the snapshot, as floats). On an integer sink (q, spec 1.4)
 * the snapshot is the integer l + r and the difference an integer one, read through fq_float: independent of the sink's
 * other contents, so the same whoever added them; on a float group (q 0, the drums') today's float sums. In the flash
 * (tools/size_fns.py RAM_FAR): only while the scope or the tap reads */
static __attribute__((noinline)) void was_take(float *was, const float *l, const float *r, int m, int q)
{
    int j;
    if (!q)
        for (j = 0; j < m; j++)
            was[j] = l[j] + r[j];
    else
        for (j = 0; j < m; j++) {
            const uint32_t w = fq_get(&l[j]) + fq_get(&r[j]);
            __builtin_memcpy(&was[j], &w, 4);
        }
}
static __attribute__((noinline)) void was_diff(float *was, const float *l, const float *r, int m, int q)
{
    int j;
    if (!q)
        for (j = 0; j < m; j++)
            was[j] = l[j] + r[j] - was[j];
    else
        for (j = 0; j < m; j++)
            was[j] = fq_float(fq_get(&l[j]) + fq_get(&r[j]) - fq_get(&was[j]), q);
}
/* A track's level and sends, the general case, a sample at a time: a level that glides, a float group (q 0, the drums'),
 * and a track that is wet only or fading to or from it (the Mix page's: perf.mute bit 1, wetq). The dry is added to the
 * group's pair faded by (255 - wetq) / 255, linear across the call (wetq steps ~5 ms toward 255 or 0: n * 255 / 220 a
 * call). The sends and the meter take the unfaded pair, as the track's own; the USB tap and the scope read l + r less
 * `was`, so what the fade took off the dry is taken off `was` too (on an integer sink converted apart, fq_cvt, and
 * subtracted: deterministic, not a pure difference, and no contribution: it is not ranged against the limit) and
 * they read the unfaded pair with no buffer. It runs on a tail's block as on any (Insert 2's tail reaches the sends,
 * not the dry). In the flash (tools/size_fns.py RAM_FAR): a settled level into an integer sink, which is nearly every
 * call, is bus_post's own stages */
static __attribute__((noinline)) void bus_out_any(const trk_plan_t *tp, trk_sink_t *tk, const sink_core_t *x, int n)
{
    const fq_sink_t *const k = x->k;             /* (the group sink and its buffers first, the track at its two
                                                  * uses: x's. In this order the loop's widest body is 27 stack
                                                  * operands, the parameters' 25; the track held in a local, 32 --
                                                  * step 7 Task 10's census) */
    float *const l = k->l, *const r = k->r, *const s1 = k->s1, *const s2 = k->s2;
    const int sc = x->scoped, tap = x->tap->p && x->trk < NTRK, q = k->q;
    const float *bl = x->bus[0], *br = x->bus[1];
    float *const was = x->was;                   /* (the core's snapshot, read once: a chunk's read held the
                                                  * loops' registers -- Task 8f's census) */
    const int q0 = tk->wetq, st = (int)(((uint32_t)n * 255u + 219u) / 220u),
              q1 = tp->perf.mute & 2u ? (q0 + st > 255 ? 255 : q0 + st) : (q0 - st < 0 ? 0 : q0 - st);
    float g = tk->bus_lev_cur, dg = (tp->bus_lev - g) / (float)n, pk = tk->bus_pk;
    float d = (float)(255 - q0) * (1.0f / 255.0f), dd = (float)(q0 - q1) * (1.0f / 255.0f) / (float)n;
    const float kg = q ? FQ_ONE(q) : 1.0f, b1 = tp->bus_s1 * (q ? FQ_ONE(k->qs) : 1.0f),
                b2 = tp->bus_s2 * (q ? FQ_ONE(k->qs) : 1.0f), tg = tap ? x->tap->k / tp->bus_pan : 0.0f;
    const int fade = (q0 | q1) != 0, off = fade && (sc || tap);   /* (off: the snapshot follows the fade) */
    fq_rng_t gp = {0, 0}, gs = {0, 0};
#if AUDIT_ON
    audit_wet += fade;
#endif
    tk->bus_lev_cur = tp->bus_lev;               /* (the plan read before the loop: tp is not live across it) */
    for (int at = 0; at < n; at += SY_CHUNK) {
        const int m = n - at < SY_CHUNK ? n - at : SY_CHUNK;
        int j;
        if (sc || tap)
            was_take(was, l + at, r + at, m, q);
        for (j = 0; j < m; j++) {
            const float ol = bl[at + j] * g, or_ = br[at + j] * g, mono = (ol + or_) * 0.5f;
            const float al = fm_fabsf(ol), ar = fm_fabsf(or_);
            g += dg;
            d += dd;
            pk = al > pk ? al : pk;
            pk = ar > pk ? ar : pk;
            if (q) {                             /* (the group's integer sinks: the 2^q exact, a power of two) */
                fq_put(&l[at + j], ol * d * kg, &gp);
                fq_put(&r[at + j], or_ * d * kg, &gp);
                if (off) {                       /* (the faded part off the snapshot, converted alone: no
                                                  * contribution -- nothing adds it to a sink -- so it is not ranged
                                                  * into the pair's limit, a flag, nor its peak) */
                    const uint32_t w = fq_get(&was[j]) - (uint32_t)fq_cvt((ol + or_) * (1.0f - d) * kg);
                    __builtin_memcpy(&was[j], &w, 4);
                }
                if (b1 != 0.0f)
                    fq_put(&s1[at + j], mono * b1, &gs);
                if (b2 != 0.0f)
                    fq_put(&s2[at + j], mono * b2, &gs);
                continue;
            }
            l[at + j] += ol * d;                 /* lint_fq: waived -- q 0: a float group (the drums'), not a sink */
            r[at + j] += or_ * d;                /* lint_fq: waived -- q 0: a float group (the drums'), not a sink */
            if (off)
                was[j] -= (ol + or_) * (1.0f - d);
            if (b1 != 0.0f)
                s1[at + j] += mono * b1;         /* lint_fq: waived -- q 0: a float group (the drums'), not a sink */
            if (b2 != 0.0f)
                s2[at + j] += mono * b2;         /* lint_fq: waived -- q 0: a float group (the drums'), not a sink */
        }
        if (sc || tap)
            was_diff(was, l + at, r + at, m, q);
        if (tap)
            tap_bus(x->tap, x->trk, was, (uint32_t)at, m, tg);   /* (the track read here, as the tap: x's) */
        if (sc)
            scope_take(x, was, m, at);
    }
    if (q) {
        fq_rng_end_at(&gp, x->fq);
        fq_rng_end_at(&gs, x->fq);
        FQ_PEAK(FQK_POST_GRP, fq_rng_peak(&gp, q));
        if (b1 != 0.0f || b2 != 0.0f)
            FQ_PEAK(FQK_POST_SND, fq_rng_peak(&gs, k->qs));
    }
    tk->wetq = (uint8_t)q1;
    tk->bus_pk = pk;
}
/* The settled level's stages, a chunk at a time (bus_post): the pair into the group, then each send that is up. The level
 * comes in the sink's scale (g: the level times 2^q, exact), so a sample is multiplied once, and the group's cells take
 * its rounding. raw: the pair is still the voices' integers (no insert ran on it), converted here, g the level from their
 * scale: the settle's pass and its store are not made (m a
 * multiple of four: no loop for the rest, RAM a short call does not earn). What the stages hand on is the sum of the two sides, in the same scale (mono: m of them)
 * -> the largest magnitude of the call so far (fixq.h fq_mag), the meter's and the limit's one measure: pk is what it was */
static inline __attribute__((always_inline)) uint32_t bus_pair(const float *restrict bl, const float *restrict br,
                                                               float *restrict l, float *restrict r,
                                                               float *restrict mono, float g, uint32_t pk, int m,
                                                               int raw)
{
    int k;
#define BUS_PAIR(i) do { \
        const float a = (raw ? (float)(int32_t)fq_get(&bl[i]) : bl[i]) * g, \
                    b = (raw ? (float)(int32_t)fq_get(&br[i]) : br[i]) * g; \
        const uint32_t ma = fq_mag(a), mb = fq_mag(b); \
        pk = ma > pk ? ma : pk; \
        pk = mb > pk ? mb : pk; \
        fq_add(&l[i], (uint32_t)fq_cvt(a)); \
        fq_add(&r[i], (uint32_t)fq_cvt(b)); \
        mono[i] = a + b; \
    } while (0)
    for (k = m >> 2; k; k--, bl += 4, br += 4, l += 4, r += 4, mono += 4) {
        BUS_PAIR(0);
        BUS_PAIR(1);
        BUS_PAIR(2);
        BUS_PAIR(3);
    }
    if (!raw)
        for (k = 0; k < (m & 3); k++)
            BUS_PAIR(k);
#undef BUS_PAIR
    return pk;
}
/* the track's sum to float, once, in place */
static __attribute__((noinline)) void bus_settle(const sink_core_t *x, int n)
{
    fq_settle2_up4(x->bus[0], x->bus[1], FQ_TRK, (uint32_t)n);
}
/* m samples of the pair's sum into one send, at its gain (b: half the send's, from the pair's scale to the send's) */
static __attribute__((noinline)) void bus_send(float *restrict s, const float *restrict mono, float b, int m)
{
    int k;
    for (k = m >> 2; k; k--, s += 4, mono += 4) {
        fq_add(&s[0], (uint32_t)fq_cvt(mono[0] * b));
        fq_add(&s[1], (uint32_t)fq_cvt(mono[1] * b));
        fq_add(&s[2], (uint32_t)fq_cvt(mono[2] * b));
        fq_add(&s[3], (uint32_t)fq_cvt(mono[3] * b));
    }
    for (k = 0; k < (m & 3); k++)
        fq_add(&s[k], (uint32_t)fq_cvt(mono[k] * b));
}
/* what the scope and the tap read of those stages, was_diff's own difference: the two sides' integers, summed */
static __attribute__((noinline)) void bus_took(float *was, const float *bl, const float *br, float g, int m, int q)
{
    int j;
    for (j = 0; j < m; j++)
        was[j] = fq_float((uint32_t)fq_cvt(bl[j] * g) + (uint32_t)fq_cvt(br[j] * g), q);
}
/* the call's ranges and its peak a sample at a time, from the pair, settled: where their one magnitude
 * does not answer (a contribution near the limit or not finite, a peak too small to scale back exactly) -- and on the
 * host every call, for FQ_PEAK. -> the meter's peak */
static __attribute__((noinline, cold)) float bus_ranges(const trk_plan_t *tp, const sink_core_t *x, float pk, int n)
{
    const fq_sink_t *const k = x->k;
    const float *bl = x->bus[0], *br = x->bus[1];
    const float g = tp->bus_lev, kg = FQ_ONE(k->q), b1 = tp->bus_s1 * FQ_ONE(k->qs), b2 = tp->bus_s2 * FQ_ONE(k->qs);
    fq_rng_t gp = {0, 0}, gs = {0, 0};
    int j;
    for (j = 0; j < n; j++) {
        const float ol = bl[j] * g, or_ = br[j] * g, mono = (ol + or_) * 0.5f;
        const float al = fm_fabsf(ol), ar = fm_fabsf(or_);
        pk = al > pk ? al : pk;
        pk = ar > pk ? ar : pk;
        (void)fq_note(ol * kg, &gp);
        (void)fq_note(or_ * kg, &gp);
        if (b1 != 0.0f)
            (void)fq_note(mono * b1, &gs);
        if (b2 != 0.0f)
            (void)fq_note(mono * b2, &gs);
    }
    fq_rng_end_at(&gp, x->fq);
    fq_rng_end_at(&gs, x->fq);
    FQ_PEAK(FQK_POST_GRP, fq_rng_peak(&gp, k->q));
    if (b1 != 0.0f || b2 != 0.0f)
        FQ_PEAK(FQK_POST_SND, fq_rng_peak(&gs, k->qs));
    return pk;
}
/* a track's post (synth.h synth_bus_out): its sum settled, its inserts, and its level and sends into the group's sinks
 * k, the meter, the scope and the USB tap -- the inner call of the public wrapper, which names no synth_t: the track's
 * plan, sink and slots and its core's context (x: the group sink k and the track among it) are what the wrapper bound.
 * In the RAM (tools/size_fns.py: inlined into its wrapper) */
static void bus_post(const trk_plan_t *tp, trk_sink_t *tk, uint8_t (*sl)[EFX_SLOT_BYTES], const sink_core_t *x, int n)
{
    const fq_sink_t *const k = x->k;             /* (the group sink and the track: the post's, x's) */
    float *const bl = x->bus[0], *const br = x->bus[1];
    /* a settled level into an integer sink, the track on: the stages above, a chunk at a time; else bus_out_any's loop */
    const int staged = k->q && tk->bus_lev_cur == tp->bus_lev && !tk->wetq && !(tp->perf.mute & 2u),
              sc = x->scoped, tap = x->tap->p != 0;
    int raw = staged && !sc && !tap && !(n & 3); /* (the pair not settled yet: an insert that runs, the general loop, the
                                                  * scope and the tap read floats) */
    int at, w;
    if (!raw)
        bus_settle(x, n);
    /* the track's inserts (the effects list's places): on the bus, after the voices and before the level and the
     * sends' taps, so the sends hear them. Insert 1 then 2, each any effect of the catalog, told by synth_prepare
     * (ins_tell) -- a mix of 0 is no stage at all (the one true bypass). A `voice` entry (ring, tape) in Insert 1 runs on
     * the voices instead (char_prep, its state in the voice and its sine or wow on the note's own pitch), so it is never
     * a stage here */
    for (w = tk->bus_tail; w < 2; w++) {        /* (a tail's block: Insert 2 alone unless Insert 1 rings out, bus_tail) */
        efx_slot_t *e = (efx_slot_t *)(void *)sl[w];
        if (efx_slot_voice(e) || efx_slot_is_pair(e))      /* (a pair's are a kit's: the drums' post runs them, once a
                                                            * stretch -- a synth's tail ringing past the change to a kit
                                                            * plays dry here, and on core 2 it would be the same slot on
                                                            * two cores) */
            continue;
        if (raw && !efx_slot_off(e)) {           /* (one that is off leaves the pair as it is) */
            bus_settle(x, n);
            raw = 0;
        }
#if XY_INSPROF
        {
            const uint32_t ip = synth_clock ? synth_clock() : 0u;
            efx_slot_run(e, bl, br, n);
            synth_insprof[INSP_K * x->trk + w] += (synth_clock ? synth_clock() : 0u) - ip;
        }
#else
        efx_slot_run(e, bl, br, n);
#endif
    }
    if (!staged) {
        bus_out_any(tp, tk, x, n);
        *x->bus_trk = 0xFFu;
        return;
    }
    {
        const float g = tp->bus_lev * FQ_ONE(k->q), to_s = 0.5f * FQ_ONE(k->qs) * (1.0f / FQ_ONE(k->q)),
                    b1 = tp->bus_s1 * to_s, b2 = tp->bus_s2 * to_s, pk0 = tk->bus_pk;
        const float gr = g * (1.0f / FQ_ONE(FQ_TRK));
        float *const was = x->was;               /* (the core's chunk: the stages' sum, then the scope's and the tap's) */
        uint32_t mag = 0;
        float pk;
        for (at = 0; at < n; at += SY_CHUNK) {
            const int m = n - at < SY_CHUNK ? n - at : SY_CHUNK;
            if (raw)
                mag = bus_pair(bl + at, br + at, k->l + at, k->r + at, was, gr, mag, m, 1);
            else
                mag = bus_pair(bl + at, br + at, k->l + at, k->r + at, was, g, mag, m, 0);
            if (b1 != 0.0f)
                bus_send(k->s1 + at, was, b1, m);
            if (b2 != 0.0f)
                bus_send(k->s2 + at, was, b2, m);
            if (__builtin_expect(sc || tap, 0)) {
                bus_took(was, bl + at, br + at, g, m, k->q);
                if (tap)
                    tap_bus(x->tap, x->trk, was, (uint32_t)at, m, x->tap->k / tp->bus_pan);
                if (sc)
                    scope_take(x, was, m, at);
            }
        }
        /* the limit and the meter, once a call: no side is past mag, so the sum is within twice it, and each send's
         * contribution within that at its gain. In every call but a fault's, that answers for all of them */
        pk = fq_unmag(mag);
#ifdef PLAT_HOST
        if (raw)                                 /* (the ranges' input, taken every call here) */
            bus_settle(x, n), raw = 0;
#endif
        if (__builtin_expect(FQ_MAG_CLEAR(pk) && FQ_MAG_CLEAR(2.0f * pk * fm_maxf(b1, b2)) && (!mag || pk > 0x1p-90f), 1)) {
            pk *= 1.0f / FQ_ONE(k->q);
#ifdef PLAT_HOST
            {   /* (the host takes the ranges anyway, for FQ_PEAK, and holds the answer to them) */
                const uint8_t was_set = *x->fq;
                const float pk1 = bus_ranges(tp, x, pk0, n);
                if ((*x->fq != was_set) || pk1 != (pk > pk0 ? pk : pk0)) {
                    fprintf(stderr, "bus_post: the call's magnitude missed a range or the peak (%g, %g)\n", (double)pk,
                            (double)pk1);
                    abort();
                }
            }
#endif
            tk->bus_pk = pk > pk0 ? pk : pk0;
        } else {
            if (raw)
                bus_settle(x, n);
            tk->bus_pk = bus_ranges(tp, x, pk0, n);
        }
    }
    *x->bus_trk = 0xFFu;
}
void synth_bus_out(synth_t *s, int core, int trk, const fq_sink_t *k, int n)
{
    const int c = core != 0;
    if (trk < 0 || trk >= NTRK || n <= 0)
        return;
    if (n > (int)SYN_BUS)
        n = (int)SYN_BUS;
    const sink_bind_t b = sink_bind(s, c, trk, k);
    AUDIT_BEGIN(AUDIT_POST, s, -1, c, trk, (uint32_t)n, k, 0);   /* (the host's audit) */
    AUDIT_SINK_CTX(AUDIT_POST, &b, s, c, trk, k);
#ifndef PLAT_HOST
    const uint32_t t0 = core_own[c].clk ? core_own[c].clk() : 0;
#endif
#if XY_INSPROF
    const uint32_t ip = synth_clock ? synth_clock() : 0u;
    synth_insprof[INSP_K * trk + INSP_AT] = ip << 1 | (uint32_t)c;
#endif
    bus_post(b.tp, b.tk, b.sl, &b.x, n);
#if XY_INSPROF
    synth_insprof[INSP_K * trk + INSP_POST] += (synth_clock ? synth_clock() : 0u) - ip;
#endif
#ifndef PLAT_HOST
    if (t0 && n >= 32) {
        const float x = (float)(core_own[c].clk() - t0) / (float)n;
        b.tk->post_m = b.tk->post_m > 0.0f ? b.tk->post_m + (x - b.tk->post_m) * 0.25f : x;   /* (the bound sink's) */
    }
#endif
    AUDIT_END();
#ifdef PLAT_HOST
    host_post_once(s, c, trk);                   /* (outside the bracket: the host's, each track once a stretch) */
    host_sink_core_check(c, trk, k);             /* (likewise, every run: a post into the other core's group sink) */
#endif
}

/* the voice queue's render (synth.h synth_take_voice): a core's pair holds one track at a time, its voices added in as
 * the core takes them; the track is posted when the core takes its innermost voice, or after the wait on the first
 * core when the other core holds part of it (synth_join_begin, synth_join_post). In the RAM (tools/size_fns.py) */
void synth_take_voice(synth_t *s, int core, int vi, const fq_sink_t *k, uint32_t n, int post)
{
    const int c = core != 0, g = vi >= 0 && vi < NITEM ? s->grp[vi] : 0;   /* (the group read once) */
    int trk;
#ifdef PLAT_HOST
    if (n == 0) {                                /* (a stretch is a frame at least: voice_render's contract, once
                                                  * synth_bus_voice's n <= 0 return) */
        fprintf(stderr, "synth_take_voice: 0 frames\n");
        abort();
    }
#endif
    if (!g || g > NTRK) {                        /* (a group past the tracks: a read the second core cannot trust
                                                  * -- the voice skipped; if it carried the post, the track the pair
                                                  * holds is still posted, so the pair is never left held) */
#ifdef PLAT_HOST
        fprintf(stderr, "synth_take_voice: voice %d is no queue item (on no track's bus)\n", vi);
        abort();
#endif
        if (post && s->bus_trk[c] < NTRK) {
            synth_bus_out(s, core, s->bus_trk[c], k, (int)n);
            s->bus_nv[c] = 0;
        }
        return;
    }
    trk = g - 1;
    if (s->bus_trk[c] != trk) {                  /* (a new track: the pair held none -- 0xFF after a post) */
#ifdef PLAT_HOST
        if (s->bus_trk[c] != 0xFFu) {
            fprintf(stderr, "synth_take_voice: core %d's pair holds track %d, voice %d is track %d's\n", c,
                    s->bus_trk[c], vi, trk);
            abort();
        }
#endif
        bus_pair_clear(s, core, n);
        s->bus_trk[c] = (uint8_t)trk;            /* (the group's track: a voice borrowed for a tail last played
                                                  * another, whose bus the join would add this pair into) */
    }
#ifdef PLAT_HOST
    host_poison_at(s, c, vi);
#endif
    AUDIT_BEGIN(AUDIT_VOICE, s, vi, c, trk, n, 0, 0);
    if (vi >= NVOICE)
        tail_render(&s->pl, AUDIT_T(AUDIT_AT_TAKE, s, vi, &s->tail[vi - NVOICE]), AUDIT_CO(AUDIT_AT_TAKE, c, &core_own[c]),
                    s->bus[c], n);
    else
        voice_render(&s->pl, AUDIT_V(AUDIT_AT_TAKE, s, vi, &s->v[vi]), AUDIT_CO(AUDIT_AT_TAKE, c, &core_own[c]),
                     s->bus[c], n);              /* (a voice's own sends are not here: the bus's taps are
                                                  * synth_bus_out's) */
    AUDIT_END();
    s->bus_nv[c]++;
    if (post) {
        synth_bus_out(s, core, trk, k, (int)n);
        s->bus_nv[c] = 0;
    }
}
void synth_join_begin(synth_t *s, const fq_sink_t *k, uint32_t n)
{
    const int t1 = s->bus_trk[1];
    float *bl = s->bus[0][0], *br = s->bus[0][1];
    uint32_t j;
    if (t1 == 0xFF)
        return;
    if (n > SYN_BUS)
        n = SYN_BUS;
    if (s->bus_trk[0] != 0xFFu && s->bus_trk[0] != t1) {   /* (two tracks held: not a contiguous queue) */
#ifdef PLAT_HOST
        fprintf(stderr, "synth_join_begin: the cores hold tracks %d and %d\n", s->bus_trk[0], t1);
        abort();
#endif
        synth_bus_out(s, 0, s->bus_trk[0], k, (int)n);
    }
    if (s->bus_trk[0] == 0xFFu) {                /* (the first core holds none of it: its pair the track's from here --
                                                  * the second's copied in, the integer 0 + x being x) */
        for (j = 0; j < n; j++) {                /* (the cells' integer bits, as fq_add of each onto a cleared pair
                                                  * would leave them: one pass, no add; a loop, not memcpy, which is
                                                  * a call into the flash from this RAM code) */
            __builtin_memcpy(&bl[j], &s->bus[1][0][j], 4);   /* (a cell's 4 bytes: an integer move, as fq_add's) */
            __builtin_memcpy(&br[j], &s->bus[1][1][j], 4);
        }
        s->bus_trk[0] = (uint8_t)t1;
        s->bus_nv[0] = 0;
    } else {                                     /* the second core's part: an integer add */
        const float *jl = s->bus[1][0], *jr = s->bus[1][1];
        for (j = (n + 3u) >> 2; j; j--, bl += 4, br += 4, jl += 4, jr += 4) {
            fq_add(&bl[0], fq_get(&jl[0]));
            fq_add(&bl[1], fq_get(&jl[1]));
            fq_add(&bl[2], fq_get(&jl[2]));
            fq_add(&bl[3], fq_get(&jl[3]));
            fq_add(&br[0], fq_get(&jr[0]));
            fq_add(&br[1], fq_get(&jr[1]));
            fq_add(&br[2], fq_get(&jr[2]));
            fq_add(&br[3], fq_get(&jr[3]));
        }
    }
    s->bus_nv[0] = (uint8_t)(s->bus_nv[0] + s->bus_nv[1]);
    synth_drop_pair(s, 1);                       /* (released: added in) */
}
int synth_join_post(synth_t *s, const fq_sink_t *k, uint32_t n)
{
    const int t0 = s->bus_trk[0];
    if (t0 == 0xFF)
        return 0;
    synth_bus_out(s, 0, t0, k, (int)n);
    s->bus_nv[0] = 0;
    return 1;
}
int synth_held(const synth_t *s, int core)
{
    return s->bus_trk[core != 0] != 0xFFu ? s->bus_nv[core != 0] : 0;
}
void synth_drop_pair(synth_t *s, int core)
{
    s->bus_trk[core != 0] = 0xFFu;
    s->bus_nv[core != 0] = 0;
}

/* a track's whole group (synth.h synth_render_trk): its voices by index, from its lead -- the lead the lowest -- into
 * core's pair, posted into the group's sinks k. Its voices' loops are voice_render's, in the RAM; this is one call a
 * track, in the flash. A track with no lead renders nothing (a borrowed silent lead is a lead: a
 * stretch's ringing tail) */
void synth_render_trk(synth_t *s, int core, int trk, const fq_sink_t *k, uint32_t n)
{
    const int c = core != 0, g = trk + 1;
    int j;
    if (s->lead[trk] < 0)
        return;
    synth_bus_begin(s, core);
    s->bus_trk[c] = (uint8_t)trk;
    for (j = 0; j < NITEM; j++)
        if (s->grp[j] == g) {
#ifdef PLAT_HOST
            host_poison_at(s, c, j);
#endif
            AUDIT_BEGIN(AUDIT_VOICE, s, j, c, trk, n, 0, 0);
            if (j >= NVOICE)
                tail_render(&s->pl, AUDIT_T(AUDIT_AT_ON, s, j, &s->tail[j - NVOICE]), AUDIT_CO(AUDIT_AT_ON, c, &core_own[c]),
                            s->bus[c], n);
            else
                voice_render(&s->pl, AUDIT_V(AUDIT_AT_ON, s, j, &s->v[j]), AUDIT_CO(AUDIT_AT_ON, c, &core_own[c]),
                             s->bus[c], n);
            AUDIT_END();
        }
    synth_bus_out(s, core, trk, k, (int)n);
}
#ifdef PLAT_HOST
/* (the host's: the synth's tests and tools; no device caller) the voices v0..v1, a range of tracks' leads, each whole
 * group rendered by synth_render_trk; the free voices (on no bus) silent, moved on as synth_idle moves one (a direct
 * caller's range keeps its chunk clock). The device sorts a range's voices by engine (one engine's code fetched from the
 * flash once, then reused from the cache); the simulator keeps their order, its sums the same split or whole
 * (synth_test), and its callers render one track a range anyway */
void synth_render_on(synth_t *s, int core, int v0, int v1, const fq_sink_t *k, uint32_t n)
{
    int vi;
    if (n > SYN_BUS) {                           /* (the engine's stretch is at most a block, SYN_BUS: one synth_bus_out
                                                  * a track, so a sink needs no piece's offset) */
        fprintf(stderr, "synth_render_on: %u frames, past the bus pair's %u\n", (unsigned)n, (unsigned)SYN_BUS);
        abort();
    }
    if (n == 0) {                                /* (a frame at least: voice_render's contract) */
        fprintf(stderr, "synth_render_on: 0 frames\n");
        abort();
    }
    if (v0 < 0)
        v0 = 0;
    if (v1 >= NVOICE)                            /* (the slots with the last voice: the tracks a slot leads) */
        v1 = NITEM;
    for (vi = v0; vi < v1; vi++) {
        if (!s->grp[vi]) {                       /* a voice on no bus: silent, moved on as synth_idle moves one (a
                                                  * direct caller's range keeps its chunk clock). A sounding one -- its
                                                  * track out of range -- no path makes (spec 1.5) */
            if (item_sounding(s, vi)) {
                fprintf(stderr, "synth_render_on: voice %d sounds on no bus\n", vi);
                abort();
            }
            if (vi < NVOICE)
                voice_idle(&s->v[vi], n);
            continue;
        }
        if (s->lead[s->grp[vi] - 1] != vi)       /* (the lead renders its whole group, whichever range holds it) */
            continue;
        synth_render_trk(s, core, s->grp[vi] - 1, k, n);
    }
    synth_stretch_end(s);                        /* (a caller's ranges run one after another: after the last, the set
                                                  * is whole) */
}
#endif
#if AUDIT_ON
/* (the host's audit, audit.h) the self-test's seam: called inside each bracket once its pages are protected */
HOST_INSTR void (*audit_plant)(int kind, const void *s, int vi, int c, int trk);
static int own_add(audit_range_t *out, int k, int max, const void *p, size_t len, size_t stride, uint32_t count)
{
    if (k < max && p && len && count)
        out[k] = (audit_range_t){p, len, stride, count};
    return k + (k >= max || (p && len && count));   /* (past max: counted, so the audit fails on it) */
}
static int own_slots(const synth_t *s, int trk, audit_range_t *out, int k, int max)   /* a track's two and their runs */
{
    int w;
    k = own_add(out, k, max, s->sl[trk], sizeof s->sl[trk], 0, 1);
    for (w = 0; w < 2; w++) {
        audit_range_t e[2];
        int i, ne = efx_host_slot_range((const efx_slot_t *)(const void *)s->sl[trk][w], e);
        for (i = 0; i < ne; i++)
            k = own_add(out, k, max, e[i].p, e[i].len, e[i].stride, e[i].count);
    }
    return k;
}
/* what a bracket's call owns (voice-path ownership spec 7's table): the voice's, the core's and the track's storage
 * named by index from the call's identity, never through the pointers the call works with; the sinks as the caller
 * handed them (the post's k, the kit's l and r), n frames each. A voice: its voice_t and its per-voice rows, its core's
 * pair, flag, profile, worst and work; a post: its track's sink and slots (with their runs), the sinks, its core's
 * pair, held track, scope snapshot and ring, flag, and the USB tap's column trk (wrap included); a kit's ring: its
 * track's sink and slots; a kit's slots: l, r and the slots. Later steps rename entries only, as the storage moves */
int own_ranges(int kind, const synth_t *s, int vi, int c, int trk, uint32_t n, const void *a, const void *b,
               audit_range_t *out, int max)
{
    int k = 0;
    if (kind == AUDIT_VOICE) {
        if (vi >= NVOICE) {
            k = own_add(out, k, max, &s->tail[vi - NVOICE], sizeof s->tail[0], 0, 1);
            k = own_add(out, k, max, (const void *)&tail_blk[c], sizeof tail_blk[c], 0, 1);
        } else {
            k = own_add(out, k, max, &s->v[vi], sizeof s->v[vi], 0, 1);
            k = own_add(out, k, max, (const void *)&synth_vown[vi], sizeof synth_vown[vi], 0, 1);
            k = own_add(out, k, max, vx[vi], sizeof vx[vi], 0, 1);
        }
        k = own_add(out, k, max, s->bus[c], sizeof s->bus[c], 0, 1);
        k = own_add(out, k, max, (const void *)&fq_flag[c], sizeof fq_flag[c], 0, 1);
        k = own_add(out, k, max, (const void *)synth_prof[c], sizeof synth_prof[c], 0, 1);
        k = own_add(out, k, max, (const void *)synth_vworst[c], sizeof synth_vworst[c], 0, 1);
        k = own_add(out, k, max, &meng_work[c], sizeof meng_work[c], 0, 1);
    } else if (kind == AUDIT_POST) {
        const fq_sink_t *q = a;
        const synth_tap_t *t = &synth_tap[c];
        (void)b;
        k = own_add(out, k, max, &s->tk[trk], sizeof s->tk[trk], 0, 1);
        k = own_slots(s, trk, out, k, max);
        k = own_add(out, k, max, q->l, n * sizeof(float), 0, 1);
        k = own_add(out, k, max, q->r, n * sizeof(float), 0, 1);
        k = own_add(out, k, max, q->s1, n * sizeof(float), 0, 1);
        k = own_add(out, k, max, q->s2, n * sizeof(float), 0, 1);
        k = own_add(out, k, max, s->bus[c], sizeof s->bus[c], 0, 1);
        k = own_add(out, k, max, &s->bus_trk[c], sizeof s->bus_trk[c], 0, 1);
        k = own_add(out, k, max, scope_was[c], sizeof scope_was[c], 0, 1);
        k = own_add(out, k, max, scope_ring[c & 1], sizeof scope_ring[c & 1], 0, 1);
        k = own_add(out, k, max, (const void *)&fq_flag[c], sizeof fq_flag[c], 0, 1);
        if (t->p && trk < NTRK) {                /* (tap_bus: frame f at p + f * stride below run, else p2 + (f - run)
                                                  * * stride, plus the track) */
            const uint32_t r1 = n < t->run ? n : t->run;
            k = own_add(out, k, max, t->p + trk, sizeof *t->p, t->stride * sizeof *t->p, r1);
            if (n > t->run)
                k = own_add(out, k, max, t->p2 + trk, sizeof *t->p2, t->stride * sizeof *t->p2, n - t->run);
        }
    } else if (kind == AUDIT_RING) {
        k = own_add(out, k, max, &s->tk[trk], sizeof s->tk[trk], 0, 1);
        k = own_slots(s, trk, out, k, max);
    } else if (kind == AUDIT_SLOTS) {
        k = own_add(out, k, max, a, n * sizeof(float), 0, 1);
        k = own_add(out, k, max, b, n * sizeof(float), 0, 1);
        k = own_slots(s, trk, out, k, max);
    }
    return k;
}
#endif

int synth_sounding(const synth_t *s, int v0, int v1)
{
    int i;
    for (i = v0 < 0 ? 0 : v0; i < v1 && i < NITEM; i++)
        if (item_sounding(s, i))
            return 1;
    return 0;
}
int synth_voices_used(const synth_t *s)
{
    int n = 0;
    for (uint32_t set = sounding(s); set; set &= set - 1u)
        n++;
#pragma clang loop unroll(disable)
    for (int i = 0; i < TAIL_N; i++)
        n += tail_on(&s->tail[i]);
    return n;
}

/* ------------------------------------------------------- parameter info --- */
static const tp_info_t FIXED[NTP_SOUND + 13] = {
    {"engine", 0, NENGINE - 1, 0, PK_NAMES, EG_NAME}, {"", 0, 127, 0, PK_NN, 0}, {"", 0, 127, 0, PK_NN, 0},
    {"", 0, 127, 0, PK_NN, 0},                          {"", 0, 127, 0, PK_NN, 0},
    {"mode", 0, NVM - 1, VM_POLY, PK_NAMES, VMODE_N},   {"porta", 0, 127, 0, PK_NUM, 0},
    {"bend", 0, 8, 2, PK_NAMES, BEND_N},                {"volume", 0, 127, 100, PK_PCT, 0},
    {"attack", 0, ENV_HI, 0, PK_MS, 0},                 {"decay", 0, ENV_HI, 60, PK_MS, 0},
    {"sustain", 0, 127, 100, PK_PCT, 0},                {"release", 0, ENV_HI, 40, PK_MS, 0},
    {"attack", 0, ENV_HI, 0, PK_MS, 0},                 {"decay", 0, ENV_HI, 60, PK_MS, 0},
    {"sustain", 0, 127, 0, PK_PCT, 0},                  {"release", 0, ENV_HI, 40, PK_MS, 0},
    {"cutoff", 0, 127, 110, PK_HZ, 0},                  {"reso", 0, 127, 20, PK_PCT, 0},
    {"env", 0, 127, 64, PK_BIP, 0},                     {"keytrack", 0, 127, 64, PK_PCT, 0},
    {"type", 0, NFT - 1, FT_LP24, PK_NAMES, FTYPE_N},    {"fx I", 0, 127, 0, PK_PCT, 0},
    {"fx II", 0, 127, 0, PK_PCT, 0},
    {"type", 0, NLT - 1, LT_OFF, PK_NAMES, LTYPE_N},    {"rate", 0, 127, 3, PK_HZ_SYNC, 0},
    {"amount", 0, 127, 64, PK_BIP, 0},                  {"target", 0, NLD - 1, LD_FILTER, PK_NAMES, LDEST_N},
    {"control", 0, 3, 0, PK_NUM, 0},                      {"shape", 0, 4, 1, PK_NAMES, VSHAPE_N},
    /* Insert 1: its effect, the catalog's own list as Insert 2's (landing 3 of 90: any effect, LOOM 543e088); a
     * character type's amount and tone print per type (tp_text_par) */
    {"effect", 0, NEF - 1, EF_OFF, PK_NAMES, EF_NAME},  {"amount", 0, 127, 64, PK_PCT, 0},
    {"tone", 0, 127, 64, PK_BIP, 0},                    {"mix", 0, 127, 127, PK_PCT, 0},
    /* TP_X1 .. TP_X4: the engine's second page: none but an engine's own (tp_info: knit's, rayon's) */
    {"-", 0, 0, 0, PK_NUM, 0}, {"-", 0, 0, 0, PK_NUM, 0}, {"-", 0, 0, 0, PK_NUM, 0}, {"-", 0, 0, 0, PK_NUM, 0},
    {"octave", 0, 4, 2, PK_NAMES, OCT_N},                /* TP_OCT */
    /* TP_PLAYER .. TP_CHAN */
    {"player", 0, NPL - 1, PL_OFF, PK_NAMES, PLAYER_N}, {"rate", 0, NARPSPD - 1, ARP_1_16, PK_NAMES, ARPSPD_N},
    {"pattern", 0, 7, 0, PK_NAMES, ARPPAT_N},           {"range", 1, 4, 1, PK_NUM, 0},
    {"hold", 0, 1, 0, PK_SWITCH, 0},                    {"gate", ARP_GATE_LO, 127, 64, PK_PCT, 0},
    {"style", 0, 6, 0, PK_NAMES, ARPSTY_N},             {"glide", 0, 2, 0, PK_NAMES, ARPGLD_N},
    {"stereo", 0, 2, 0, PK_NAMES, ARPSTE_N},            {"level", 0, 127, 100, PK_FADER, 0},
    {"pan", 0, 127, 64, PK_BIP, 0},                     {"follow", 0, NBM - 1, 1, PK_NAMES, BRAIN_N},
    {"midi out", 0, TP_CHAN_MAX, 1, PK_NUM, 0}};
/* a drumline key's values (synth.h DP_*); its model's knobs take their names and defaults from drumline.c
 * (tp_info_par). The key's envelope and filter: its Envelope and Filter pages */
static const tp_info_t DRUMP[DP_N] = {{"model", 0, NDM - 1, 0, PK_NAMES, DM_NAME}, {"knob 1", 0, 127, 64, PK_NN, 0},
                                      {"knob 2", 0, 127, 64, PK_NN, 0}, {"knob 3", 0, 127, 64, PK_NN, 0},
                                      {"knob 4", 0, 127, 64, PK_NN, 0}, {"random", 0, 127, 0, PK_PCT, 0},
                                      {"pan", 0, 127, 64, PK_BIP, 0}, {"volume", 0, 127, 76, PK_DB, 0},
                                      {"mode", 0, NPM - 1, PM_ONESHOT, PK_NAMES, PM_NAME},
                                      {"attack", 0, 127, 0, PK_DMS, 0}, {"hold", 0, 127, 0, PK_DMS, 0},
                                      {"decay", 0, 127, 127, PK_DECAY, 0}, {"delay", 0, 127, 0, PK_LAGMS, 0},
                                      {"cutoff", 0, 127, 127, PK_HZ, 0}, {"reso", 0, 127, 0, PK_PCT, 0},
                                      {"env", 0, 127, 64, PK_BIP, 0}, {"drive", 0, 127, 0, PK_PCT, 0},
                                      {"type", 0, NDF - 1, DF_OFF, PK_NAMES, DFTYPE_N},
                                      {"fx I", 0, 127, 0, PK_PCT, 0}, {"fx II", 0, 127, 0, PK_PCT, 0}};
/* a drumline track's kit values: TP_A..TP_R (the Kit env page until 2026-12-14: played as saved, no page) and Kit filter
 * (the bus: TP_CUT..TP_KTRK) */
static const tp_info_t DFE_P[DFE_N] = {{"attack", 0, 127, 0, PK_DMS, 0}, {"decay", 0, 127, 127, PK_DECAY, 0}};
static const tp_info_t DRUMENV[4] = {{"delay", 0, 127, 0, PK_PCT, 0}, {"attack", 0, 127, 0, PK_PCT, 0},
                                     {"random", 0, 127, 0, PK_PCT, 0}, {"length", 0, 127, 64, PK_PCT, 0}};
static const tp_info_t DRUMFLT[4] = {{"low cut", 0, 127, 0, PK_HZ, 0}, {"comp", 0, 127, 0, PK_PCT, 0},
                                     {"drive", 0, 127, 0, PK_PCT, 0}, {"high cut", 0, 127, 127, PK_HZ, 0}};
static const tp_info_t NONE_P = {"-", 0, 0, 0, PK_NUM, 0};
static const tp_info_t O2FINE_P = {"osc 2 fine", 14, 114, 64, PK_CENT, 0};   /* (TP_O2FINE: +-50 cents) */
static const tp_info_t KNOTE_P = {"first note", 0, 255, 0, PK_NUM, 0};   /* (TP_KNOTE on a kit: a signed offset from C1, stored in a byte; ui.c's A_KNOTE row steps it) */
static const tp_info_t RUP_P = {"oct up", 0, 3, 0, PK_NUM, 0};   /* (TP_RUP: the random player's octaves above) */
/* TP_FXMODE and a track's Insert 2 (TP_I2EF .. TP_I2X4), in their own order: the ranges the store clamps a project's
 * bytes by. The names a page shows a slot's knobs with are the catalog's (efx.h efx_knob_name) and the mode's are
 * fx.h's (RV_NAME); the effect is the catalog's own list */
static const tp_info_t INS_P[TP_HPF + 1 - TP_FXMODE] = {
    {"mode", 0, NRV - 1, RV_PLATE, PK_NAMES, RV_NAME},   /* TP_FXMODE: an FX track's reverb mode */
    {"effect", 0, NEF - 1, EF_OFF, PK_NAMES, EF_NAME},   /* TP_I2EF: Insert 2's effect (efx.h's catalog) */
    {"mode", 0, NRV - 1, RV_PLATE, PK_NAMES, RV_NAME},   /* TP_I2MODE: its reverb mode */
    {"knob 1", 0, 127, 0, PK_NN, 0}, {"knob 2", 0, 127, 0, PK_NN, 0}, {"knob 3", 0, 127, 0, PK_NN, 0},
    {"mix", 0, 127, 0, PK_PCT, 0},                       /* TP_I2MIX: dry .. wet */
    {"x1", 0, 127, 0, PK_NN, 0}, {"x2", 0, 127, 0, PK_NN, 0}, {"x3", 0, 127, 0, PK_NN, 0}, {"x4", 0, 127, 0, PK_NN, 0},
    {"low cut", 0, 127, 0, PK_LOWCUT, 0}};              /* TP_HPF: off, else 20 Hz .. 2 kHz */
_Static_assert(TP_HPF == TP_ME0 - 1, "INS_P: the last id this table has is the one before the mod envelopes");
/* the mod envelopes' values (synth.h ME_*), the same for both: the target (0 off, then 1 + the table's below), the amp
 * envelope's times (the release 64, c45306c's) */
#define NME_TARGET 15
static const tp_info_t ME_P[ME_N] = {{"target", 0, NME_TARGET, 0, PK_NUM, 0}, {"attack", 0, ENV_HI, 0, PK_MS, 0},
                                     {"decay", 0, ENV_HI, 64, PK_MS, 0}, {"sustain", 0, 127, 0, PK_PCT, 0},
                                     {"release", 0, ENV_HI, 64, PK_MS, 0}, {"amount", 0, 127, 64, PK_BIP, 0},
                                     {"loop", 0, 1, 0, PK_SWITCH, 0}};
/* felt's second page: X1 the stretch (B, 64 as measured) on a keyed set and the vibrato's rate on a held one (the
 * same byte: HYB_RATE_P, hyb_motion, HYB_SET_FAM), X2 motion (pick on guitar and steel), X3 the width (the ruler 0..127 of
 * the key-spread pan, 0 the off) and X4 the hammer (the attack's level before the crossfade) */
static const tp_info_t HYB_X_P[4] = {{"stretch", 0, 127, 64, PK_NN, 0}, {"motion", 0, 127, 64, PK_NN, 0},
                                     {"width", 0, 127, 0, PK_NN, 0}, {"hammer", 0, 127, 64, PK_NN, 0}};
static const tp_info_t HYB_PICK_P = {"pick", 0, 127, 64, PK_BIP, 0};
/* a held set's X1 (tp_info_par, HYB_SET_FAM): the vibrato's rate, 2^((v - 64) / 64) of the record's own (hybrid.c
 * hyb_motion) -- the same byte HYB_X_P calls the stretch on a keyed set, where it stretches the partials' inexactness */
static const tp_info_t HYB_RATE_P = {"rate", 0, 127, 64, PK_NN, 0};
/* the pulse's X1 / X2: an oscillator's interval, off or -24..+24 semitones (byte 25: 0); X2's list adds noise */
const char *const PULSE_IV_NAME[PULSE_IV3_N] = {
    "off", "-24", "-23", "-22", "-21", "-20", "-19", "-18", "-17", "-16", "-15", "-14", "-13", "-12", "-11", "-10",
    "-9", "-8", "-7", "-6", "-5", "-4", "-3", "-2", "-1", "0", "+1", "+2", "+3", "+4", "+5", "+6", "+7", "+8", "+9",
    "+10", "+11", "+12", "+13", "+14", "+15", "+16", "+17", "+18", "+19", "+20", "+21", "+22", "+23", "+24", "noise"};
/* the pulse's second page (the pad's spec §4.1): X1 osc 2, X2 osc 3 (or noise), X3 ring, X4 saw */
static const tp_info_t PULSE_X_P[4] = {{"osc 2", 0, PULSE_IV_N - 1, 0, PK_NAMES, PULSE_IV_NAME},
                                       {"osc 3", 0, PULSE_IV3_N - 1, 0, PK_NAMES, PULSE_IV_NAME},
                                       {"ring", 0, 127, 0, PK_NN, 0}, {"saw", 0, 127, 0, PK_NN, 0}};
/* PM's second page: X1 the fallen index's floor, X2 the keyscale above C3; X3, X4 reserved (0) */
static const tp_info_t PM_X_P[4] = {{"fm hold", 0, 127, 0, PK_NN, 0}, {"keyscale", 0, 127, 0, PK_NN, 0},
                                    {"-", 0, 0, 0, PK_NUM, 0}, {"-", 0, 0, 0, PK_NUM, 0}};
/* lofi's second page (spec §5): X1 the crush's byte (the hold and, past 64, the three bits), X2 the wave RAM's table
 * by name, X3 STEP's divider (const, the one-shots d0..d15, the loops l1..l15), X4 nothing. All four at 0: no hold, the
 * first table, const (the staircase off) - so a lofi track at its defaults plays the chip alone */
static const tp_info_t LOFI_X_P[4] = {{"crush", 0, 127, 0, PK_NN, 0},
                                      {"table", 0, 15, 0, PK_NAMES, LOFI_TABLE_N},
                                      {"step", 0, 31, 0, PK_NAMES, LOFI_STEP_N},
                                      {"-", 0, 0, 0, PK_NUM, 0}};
/* Three of lofi's knobs act only under one stored mode: E3's duty reaches the pulse's wave branch
 * alone (a `tri` reads no `duthi`), X2's table the wave RAM's, X3's step the staircase STEP alone runs. Under any other
 * mode the knob reads "-" a position and still turns and still stores its byte - the range and the default stay the
 * knob's own, so nothing clamps a stored value away; the names are a list of hi + 1 dashes, in flash (no ring: a caller
 * holding one of these while asking for another never aliases it). Two readers of the names are not the screen's: the
 * lock editor names a stored lock from the plain list (pages/knobs.c lock_knobs: "-" there is "no lock"), and the host's
 * scripts name a value through them (host.c value_of: the plain list's names resolve a byte the mode makes inert). No
 * audio path reads them */
static const char *const LOFI_NONE4[4] = {"-", "-", "-", "-"};
static const char *const LOFI_NONE16[16] = {"-", "-", "-", "-", "-", "-", "-", "-",
                                            "-", "-", "-", "-", "-", "-", "-", "-"};
static const char *const LOFI_NONE32[32] = {"-", "-", "-", "-", "-", "-", "-", "-",
                                            "-", "-", "-", "-", "-", "-", "-", "-",
                                            "-", "-", "-", "-", "-", "-", "-", "-",
                                            "-", "-", "-", "-", "-", "-", "-", "-"};
/* the same two knobs while their mode is another's (tp_info_par): LOFI_X_P's name, range and default, so the byte a
 * knob holds and the travel it has are the pair's in both states */
static const tp_info_t LOFI_X2_OFF = {"table", 0, 15, 0, PK_NAMES, LOFI_NONE16};
static const tp_info_t LOFI_X3_OFF = {"step", 0, 31, 0, PK_NAMES, LOFI_NONE32};
/* frames' second page (the fork's JACQ_X_P): X1 the scan envelope's depth (0 off, the scan where the knob and the LFO
 * put it), X2 its attack (0 at once) and X3 its decay (as the envelopes', 1 ms .. 10 s), X4 which way it moves the
 * scan - 0 up, any other byte down, the one clamp wt_sub reads. Every default 0: a track plays as the knob and the
 * LFO set it (frames.h wt_sub, wt_chunk) */
static const char *const FRAMES_DIR_N[2] = {"up", "down"};
static const tp_info_t FRAMES_X_P[4] = {{"scan env", 0, 127, 0, PK_PCT, 0}, {"attack", 0, 127, 0, PK_MS, 0},
                                        {"decay", 0, 127, 0, PK_MS, 0}, {"direction", 0, 1, 0, PK_NAMES, FRAMES_DIR_N}};
/* h1's second page: X1 the instrument (H1_INST's order, saved), X2 its algorithm (TIDE's here; tp_info_par names them
 * by X1 and gives X2 the instrument's own count), X3 and X4 unused */
static const tp_info_t H1_X_P[4] = {{"inst", 0, H1_NINST - 1, 0, PK_NAMES, H1_INST_N},
                                    {"algo", 0, 6, 0, PK_NAMES, h1_tide.algo},   /* (TIDE's seven) */
                                    {"-", 0, 0, 0, PK_NUM, 0}, {"-", 0, 0, 0, PK_NUM, 0}};
/* vox's second page (spec §5.1): X1 air (the breath, off at 0), X2 human (the scoop, jitter, shimmer and wander:
 * 0 a steady synthetic voice, 64 the spike's amounts), X3 soft (a rounder tone), X4 close (the mouth, to a hum) */
static const tp_info_t VOX_X_P[4] = {{"air", 0, 127, 0, PK_NN, 0}, {"human", 0, 127, 64, PK_NN, 0},
                                     {"soft", 0, 127, 0, PK_NN, 0}, {"close", 0, 127, 0, PK_NN, 0}};
/* E1: the set's identity, by name. The table is tools/instruments.py's (build/gen/instr_sets.h, tools/gen_instruments.py),
 * so the knob, the presets and the region's directory name the same sets, the builtin first. */
/* the MIDI engine (EG_MIDI): its second page's knobs (each named by its CC: tp_info_par), and the eight knobs' CC
 * numbers (TP_A..TP_R, TP_FA..TP_FR; set on the SEL list): cutoff, resonance, attack, release; mod wheel, decay,
 * reverb, chorus */
static const tp_info_t MIDI_X_P[4] = {{"cc", 0, 127, 0, PK_NN, 0}, {"cc", 0, 127, 64, PK_NN, 0},
                                      {"cc", 0, 127, 0, PK_NN, 0}, {"cc", 0, 127, 0, PK_NN, 0}};
static const tp_info_t MIDI_CC_P[8] = {{"knob 1", 0, NMIDI_CC - 1, 74, PK_NUM, 0}, {"knob 2", 0, NMIDI_CC - 1, 71, PK_NUM, 0},
                                       {"knob 3", 0, NMIDI_CC - 1, 73, PK_NUM, 0}, {"knob 4", 0, NMIDI_CC - 1, 72, PK_NUM, 0},
                                       {"knob 5", 0, NMIDI_CC - 1, 1, PK_NUM, 0},  {"knob 6", 0, NMIDI_CC - 1, 75, PK_NUM, 0},
                                       {"knob 7", 0, NMIDI_CC - 1, 91, PK_NUM, 0}, {"knob 8", 0, NMIDI_CC - 1, 93, PK_NUM, 0}};
static const char *midi_cc_name(int c)
{
    static const char S0[] = "cc 0\0cc 1\0cc 2\0cc 3\0cc 4\0cc 5\0cc 6\0cc 7\0cc 8\0cc 9";
    static const char S1[] = "cc 10\0cc 11\0cc 12\0cc 13\0cc 14\0cc 15\0cc 16\0cc 17\0cc 18\0cc 19\0cc 20\0cc 21\0cc 22\0cc 23\0cc 24\0cc 25\0cc 26\0cc 27\0cc 28\0cc 29\0cc 30\0cc 31\0cc 32\0cc 33\0cc 34\0cc 35\0cc 36\0cc 37\0cc 38\0cc 39\0cc 40\0cc 41\0cc 42\0cc 43\0cc 44\0cc 45\0cc 46\0cc 47\0cc 48\0cc 49\0cc 50\0cc 51\0cc 52\0cc 53\0cc 54\0cc 55\0cc 56\0cc 57\0cc 58\0cc 59\0cc 60\0cc 61\0cc 62\0cc 63\0cc 64\0cc 65\0cc 66\0cc 67\0cc 68\0cc 69\0cc 70\0cc 71\0cc 72\0cc 73\0cc 74\0cc 75\0cc 76\0cc 77\0cc 78\0cc 79\0cc 80\0cc 81\0cc 82\0cc 83\0cc 84\0cc 85\0cc 86\0cc 87\0cc 88\0cc 89\0cc 90\0cc 91\0cc 92\0cc 93\0cc 94\0cc 95\0cc 96\0cc 97\0cc 98\0cc 99";
    static const char S2[] = "cc 100\0cc 101\0cc 102\0cc 103\0cc 104\0cc 105\0cc 106\0cc 107\0cc 108\0cc 109\0cc 110\0cc 111\0cc 112\0cc 113\0cc 114\0cc 115\0cc 116\0cc 117\0cc 118\0cc 119";
    return c < 10 ? S0 + c * 5 : c < 100 ? S1 + (c - 10) * 6 : S2 + (c - 100) * 7;
}
static const tp_info_t STRUM_P[4] = {{"roll", 0, 63, 30, PK_NUM, 0}, {"pattern", 0, 3, 0, PK_NAMES, MPAT_N},
                                       {"chord", 0, NCHORD - 1, CH_HELD, PK_NAMES, CHORD_N}, {"hold", 0, 1, 0, PK_SWITCH, 0}};
/* random: P1..P4 page 1 (TP_P1..TP_AP4 are contiguous); AP1..AP4 page 2 (seq.c rand_notes) */
static const tp_info_t RAND_P[8] = {
    {"density", 0, 127, 64, PK_PCT, 0},   /* P1: chance a grid step sounds */
    {"new note", 0, 127, 32, PK_PCT, 0},  /* P2: chance the pitch phrase re-rolls each cycle */
    {"new beat", 0, 127, 32, PK_PCT, 0}, /* P3: chance the rhythm phrase re-rolls each cycle */
    {"oct down", 0, 3, 0, PK_NUM, 0},     /* P4: octaves below the step's (synth.h rand_oct_lo) */
    {"late %", 0, 127, 0, PK_PCT, 0},    /* AP1: chance the next step is pushed late */
    {"length", 1, 64, 16, PK_NUM, 0},    /* AP2: the generator cycle in grid steps */
    {"vel %", 0, 127, 0, PK_PCT, 0},     /* AP3: chance the velocity is scaled */
    {"gate %", 0, 127, 0, PK_PCT, 0}};   /* AP4: chance the gate is scaled */
/* the LFO's knobs per type (synth.h): speed / amount / dest / x / x2 */
static const tp_info_t LFO_SPEED_DUCK = {"source", 0, DUCK_KICK, 0, PK_NAMES, DUCK_N};
static const tp_info_t LFO_AMT[NLT] = {{"-", 0, 0, 0, PK_NUM, 0}, {"amount", 0, 127, 64, PK_BIP, 0},
                                       {"vibrato", 0, 127, 64, PK_BIP, 0}, {"amount", 0, 127, 64, PK_PCT, 0},
                                       {"amount", 0, 127, 80, PK_PCT, 0}};
static const tp_info_t LFO_DEST_TREM = {"volume", 0, 127, 96, PK_BIP, 0};
static const tp_info_t LFO_DEST_DUCK = {"hold", 0, 127, 54, PK_MS, 0};
static const tp_info_t LFO_X_TREM = {"envelope", 0, 127, 64, PK_FADE, 0};
static const tp_info_t LFO_X_DUCK = {"release", 0, 127, 76, PK_MS, 0};
static const tp_info_t LFO_X2_TREM = {"shape", 0, 4, 0, PK_NAMES, TSHAPE_N};
static const tp_info_t LFO_X2_RAND = {"envelope", 0, 127, 64, PK_FADE, 0};
static const tp_info_t LFO_PARAM_ENV = {"target", 0, 3, 0, PK_NAMES, ENVP_N};
static const tp_info_t LFO_PARAM_FLT = {"target", 0, 4, 0, PK_NAMES, FLTP_N};   /* (4: lfo_ext's low cut) */
static const tp_info_t LFO_PARAM_AMP = {"target", 0, 3, 0, PK_NAMES, AMPP_N};
/* the knobs' and names' tables the UI and synth_prepare read (the first core and the main loop, never the voices or the
 * second core), built when first asked: in NOINIT's spare room (plat.h PLAT_SPARE: zeroed at start, outside the SRAM
 * budget), beside the kits' memory */
#ifdef PLAT_HOST
#define SY_SPARE
#else
#define SY_SPARE __attribute__((section(".spare")))
#endif
static tp_info_t eknob[NENGINE][4] SY_SPARE;
/* the LFO's control knob on the synth module, for the sound asked last (lparam_of: the UI's, the main loop's only, one
 * at a time): the engine's four knobs' names, then lfo_ext's */
static tp_info_t lparam SY_SPARE;
static const char *lpname[4 + LX_EXT] SY_SPARE;
/* a drum model's knobs (four, up to eight): made when asked, into a ring (16: no caller holds
 * more at once; the UI's, the main loop's only). RAM is short: a table of every model's would take 48 bytes a model,
 * 96 with eight knobs */
static tp_info_t dk_ring[16] SY_SPARE;
static uint8_t dk_at;
static const tp_info_t *dknob_of(int m, int k);
static const tp_info_t DRUMX_P = {"knob 5", 0, 127, 0, PK_NN, 0};   /* a key's knob 5..8, the model unknown */
static uint8_t eknob_ready;

static void eknob_init(void)
{
    int e, k;
    for (e = 0; e < NENGINE; e++) {
        for (k = 0; k < 4; k++) {
            tp_info_t *i = &eknob[e][k];
            i->name = EG_KNOB[e][k];
            i->lo = 0;
            i->hi = 127;
            i->def = EG_DEF[e][k];
            i->kind = PK_NN;
            i->names = 0;
            if (e == EG_HYBRID && k == 0) {    /* the set's identity by name: grand at 0, the region's after it */
                i->hi = HYB_SETS - 1;
                i->kind = PK_NAMES;
                i->names = HYB_SET_N;
            }
            if (e == EG_PULSE && k == 2) {     /* the voices, a list of seven (the byte is the count - 1) */
                i->hi = PULSE_NSTACK - 1;
                i->kind = PK_NAMES;
                i->names = PULSE_VOICES_N;
            }
            if (e == EG_PM && k == 1) {        /* the ratio, a list of eight (the byte is its index) */
                i->hi = PM_RATIO_N - 1;
                i->kind = PK_NAMES;
                i->names = PM_RATIO_NAME;
            }
            if (e == EG_LOFI && k == 0) {      /* the chip: the depths' three and their STEP, a list of four */
                i->hi = CF_STEP;
                i->kind = PK_NAMES;
                i->names = LOFI_CHIP_N;
            }
            if (e == EG_LOFI && k == 1) {      /* the wave: a list of five */
                i->hi = CW_WRAM;
                i->kind = PK_NAMES;
                i->names = LOFI_WAVE_N;
            }
            if (e == EG_LOFI && k == 2) {      /* the duty: four positions, named for the depths (E1's STEP has its
                                                * own four: tp_info_par) */
                i->hi = 3;
                i->kind = PK_NAMES;
                i->names = LOFI_DUTY_N;
            }
            if (e == EG_FRAMES && k == 0) {    /* the table: nine, by name (wt_prep clamps the byte to their count) */
                i->hi = WT_NTABLE - 1;
                i->kind = PK_NAMES;
                i->names = WTNAME_N;
            }
            if (e == EG_VOX && k == 1)         /* (body: on past 127, by hand or a lock; ek_top) */
                i->hi = VOX_BODY_HI;
        }
    }
    eknob_ready = 1;
}
/* a MIDI track's LFO control (TP_LX): its eight knobs by their CCs ("cc 74"), then the pitch bend. (midi_cc_name is this
 * tree's table of the names; upstream builds them from a packed string) */
static const tp_info_t MIDI_RUN = {"start", 0, 1, 0, PK_NAMES, MRUN_N};
/* a synth's: TP_LDEST read for its LD_FREE alone (its module is the target's: lfo_target_at) */
static const char *const LSTART_N[NLD] = {"per note", "per note", "per note", "per note", "free", "free", "free", "free"};
static const tp_info_t LFO_START = {"start", 0, NLD - 1, LD_FILTER, PK_NAMES, LSTART_N};
static const char *mid_names[9] SY_SPARE;
static tp_info_t mid_p SY_SPARE;
static const tp_info_t *lparam_midi(const uint8_t *par)
{
    for (int k = 0; k < 8; k++)
        mid_names[k] = midi_cc_name(par[midi_cc_par(k)] % NMIDI_CC);
    mid_names[8] = "bend";
    mid_p = LFO_PARAM_AMP;
    mid_p.names = mid_names;
    mid_p.hi = 8;
    return &mid_p;
}
/* the voice controls (LD_AMP): volume, pitch, pan, then the inserts' knobs with their effects' names ("delay time"; LOOM
 * cb4b5740, #61), at fixed places (Insert 1's three, Insert 2's three) whatever the effects are, so a saved control keeps
 * its knob (upstream's 893e17b6 kept them in .bss for its card build's full .spare). A kit's and a MIDI track's: the
 * plain four (their LFO bytes are others') */
static char amp_nm[6][16] SY_SPARE;              /* ("chorus feedback") */
static const char *amp_names[9] SY_SPARE;
static tp_info_t amp_p SY_SPARE;
static const tp_info_t *lparam_amp(const uint8_t *par)
{
    const int e = par[TP_ENGINE];
    if (e == EG_DRUMLINE || e == EG_MIDI)
        return &LFO_PARAM_AMP;
    for (int i = 0; i < 3; i++)
        amp_names[i] = AMPP_N[i];
    for (int j = 0; j < 6; j++) {
        const int ef = par[j < 3 ? TP_CTYPE : TP_I2EF] % NEF;
        const char *kn = ef ? efx_knob_name(ef, j % 3) : "-", *en = EFX[ef].name;
        char *o = amp_nm[j];
        int n = 0;
        if (!kn || kn[0] == '-')                 /* (no effect, or no such knob: "-") */
            kn = "-", en = "";
        while (*en && n < 14)
            o[n++] = *en++;
        if (n)
            o[n++] = ' ';
        for (int c = 0; kn[c] && n < 15; c++)
            o[n++] = kn[c];
        o[n] = 0;
        amp_names[3 + j] = o;
    }
    amp_p = LFO_PARAM_AMP;
    amp_p.names = amp_names;
    amp_p.hi = 8;
    return &amp_p;
}
static const tp_info_t *lparam_of(const uint8_t *par)
{
    const int e = eg_valid(par[TP_ENGINE]) ? par[TP_ENGINE] : EG_HYBRID;
    int n = 0, p;
    for (; n < 4; n++)
        lpname[n] = EG_KNOB[e][n];
    while (n < 4 + LX_EXT && (p = lfo_ext(par, LD_SYNTH, n - 4)) != LD_NONE)
        lpname[n++] = tp_info_par(p, par)->name;
    lparam = LFO_PARAM_ENV;
    lparam.names = lpname;
    lparam.hi = (uint8_t)(n - 1);
    return &lparam;
}

/* the LFO's controls in module mod (LD_*): names[0..hi] */
static const tp_info_t *lparam_mod(const uint8_t *par, int mod)
{
    switch (mod) {
    case LD_SYNTH: return lparam_of(par);
    case LD_ENV: return &LFO_PARAM_ENV;
    case LD_FILTER: return &LFO_PARAM_FLT;
    default: return lparam_amp(par);
    }
}
/* the wave's and the drift's target as one list (LFO's KNOB 4, its SEL list): pitch, volume and pan, the engine's knobs,
 * the filter's, the envelope's, the inserts'; a MIDI track's its knobs and the bend (LOOM d5df7f17, #116) */
const char *lfo_target_at(const uint8_t *par, int i, int *mod, int *lx)
{
    static const uint8_t R[6][3] = {{LD_AMP, 1, 1}, {LD_AMP, 0, 1}, {LD_AMP, 2, 1}, {LD_SYNTH, 0, 4 + LX_EXT},
                                    {LD_FILTER, 0, 5}, {LD_ENV, 0, 4}};
    const tp_info_t *in;
    const char *nm;
    int r = 0;
    if (par[TP_ENGINE] == EG_MIDI) {
        *mod = 0, *lx = i;
        return i < 9 ? lparam_midi(par)->names[i] : 0;
    }
    while (r < 6 && i >= R[r][2])
        i -= R[r++][2];
    *mod = r < 6 ? R[r][0] : LD_AMP;             /* (past them: the inserts') */
    *lx = (r < 6 ? R[r][1] : 3) + i;
    in = lparam_mod(par, *mod);
    if (*lx > in->hi)
        return 0;
    nm = in->names[*lx];
    return nm[0] == '-' ? 0 : nm;                /* ("-": no such knob, or no effect in the insert) */
}
_Static_assert(3 + 4 + LX_EXT + 5 + 4 + 6 == NLFO_TARGET, "lfo_target_at's places");

static const tp_info_t *dknob_of(int m, int k)   /* model m's knob k (0..7) */
{
    const char *nm = k < 4 ? DM_KNOB[m][k] : DM_KNOB2[m][k - 4];
    tp_info_t *i;
    if (k >= dm_knobs(m) || !nm)                 /* (a model of three: no fourth; of seven: no eighth) */
        return &NONE_P;
    i = &dk_ring[dk_at++ & 15u];
    *i = k < 4 ? DRUMP[DP_K1 + k] : DRUMX_P;
    i->name = nm;
    i->def = k < 4 ? DM_DEFAULT[m][k] : DM_DEFAULT2[m][k - 4];
    if ((m == DM_SOPHIE || m == DM_CLANG) && k == 4) {   /* their MODEL: a list */
        i->kind = PK_NAMES;
        i->hi = (uint8_t)(m == DM_SOPHIE ? 6 : 3);
        i->names = m == DM_SOPHIE ? SPH_MODEL_N : CLANG_MODEL_N;
    }
    if ((m == DM_SOPHIE && k == 6) || (m == DM_CLANG && k == 5))   /* their SWEEP: about the middle */
        i->kind = PK_BIP;
    return i;
}

const tp_info_t *tp_info(int p, int engine)
{
    if (!eknob_ready)
        eknob_init();
    if (p >= TP_E1 && p <= TP_E4) {
        if (!eg_valid(engine))
            engine = EG_HYBRID;                  /* (a number this firmware does not offer: the default's knobs) */
        return &eknob[engine][p - TP_E1];
    }
    if (engine == EG_MIDI && midi_cc_of(p) >= 0)
        return &MIDI_CC_P[midi_cc_of(p)];
    if (p >= TP_X1 && p <= TP_X4)                /* the engine's second page: its own, else none */
        return engine == EG_DRUMLINE && p == TP_KNOTE ? &KNOTE_P : engine == EG_MIDI ? &MIDI_X_P[p - TP_X1]
             : engine == EG_HYBRID ? &HYB_X_P[p - TP_X1]
             : engine == EG_PM ? &PM_X_P[p - TP_X1] : engine == EG_PULSE ? &PULSE_X_P[p - TP_X1]
             : engine == EG_LOFI ? &LOFI_X_P[p - TP_X1] : engine == EG_FRAMES ? &FRAMES_X_P[p - TP_X1]
             : engine == EG_H1 ? &H1_X_P[p - TP_X1] : engine == EG_VOX ? &VOX_X_P[p - TP_X1] : &NONE_P;
    if (engine == EG_DRUMLINE) {
        if (p >= TP_A && p <= TP_R)
            return &DRUMENV[p - TP_A];
        if (p >= TP_CUT && p <= TP_KTRK)
            return &DRUMFLT[p - TP_CUT];
    }
    if (tp_is_dkey(p))
        return &DRUMP[(p - TP_DRUM0) % DP_N];
    if (tp_is_dknob2(p))
        return &DRUMX_P;
    if (p == TP_O2FINE)                          /* (its range on any engine, so a project's check keeps it; knit's
                                                  * Sub page shows it) */
        return &O2FINE_P;
    if (p == TP_RUP)
        return &RUP_P;
    if (p >= TP_FXMODE && p <= TP_HPF)
        return &INS_P[p - TP_FXMODE];
    if (p >= TP_S1MODE && p < NTP)               /* (Insert 1's six: as Insert 2's mode, third knob and extras) */
        return &INS_P[(p == TP_S1MODE ? TP_I2MODE : p == TP_S1K3 ? TP_I2K3 : TP_I2X1 + p - TP_S1X1) - TP_FXMODE];
    if (tp_is_dfe(p))
        return &DFE_P[(p - TP_DFE0) % DFE_N];
    if (p >= TP_ME0 && p < TP_DFE0)
        return &ME_P[(p - TP_ME0) % ME_N];
    if (p >= 0 && p < (int)(sizeof FIXED / sizeof FIXED[0]))
        return &FIXED[p];
    return &NONE_P;
}

/* the mod envelopes' targets (synth.h ME_TGT), upstream's order less what this tree has not (S2): the voice's
 * continuous parameters, read once a chunk (voice_chunk); not the volume (on a bus it is the bus's), the slots, the
 * sends: one for all the track's notes */
static const int16_t ME_TARGET[] = {LD_PITCH, TP_E1, TP_E2, TP_E3, TP_E4, TP_X1, TP_X2, TP_X3, TP_X4, TP_CUT,
                                     TP_RES, TP_FENV, TP_KTRK, TP_PAN, TP_HPF};
_Static_assert(sizeof ME_TARGET / sizeof ME_TARGET[0] == NME_TARGET, "ME_TARGET: menv_targets()'s entries");
/* the LFO's control past a module's four knobs (TP_LX 4 on; upstream 78bd10d, #52): the synth module's, the mod
 * envelopes' targets on the engine's second page (ME_TARGET's TP_X1 .. TP_X4: upstream's TP_X1 .. TP_RFB, less the
 * engines not here), those menv_target_ok takes for this sound (S3's exclusions too: a knob read only at the note's
 * start moves nothing), in that order; the filter's, the low cut. The n-th: its TP_*, LD_NONE past the last */
static int lfo_ext(const uint8_t *par, int mod, int n)
{
    static const int16_t AX[5] = {TP_CTONE, TP_S1K3, TP_I2K1, TP_I2K2, TP_I2K3};   /* (voice: Insert 1's knobs 2 and 3,
                                                  * Insert 2's three, after Insert 1's first: LOOM cb4b5740, #61) */
    if (mod == LD_AMP)
        return par[TP_ENGINE] != EG_DRUMLINE && par[TP_ENGINE] != EG_MIDI && n >= 0 && n < 5 ? AX[n] : LD_NONE;
    for (int i = 0; i < NME_TARGET; i++) {
        const int p = ME_TARGET[i];
        if ((mod == LD_SYNTH ? p >= TP_X1 && p <= TP_X4 : mod == LD_FILTER && p == TP_HPF) && menv_target_ok(par, i) &&
            !n--)
            return p;
    }
    return LD_NONE;
}
int menv_targets(void) { return NME_TARGET; }
int menv_target_par(int i) { return i >= 0 && i < NME_TARGET ? ME_TARGET[i] : LD_NONE; }
int menv_target_ok(const uint8_t *par, int i)
{
    const int p = menv_target_par(i), engine = par[TP_ENGINE];
    const tp_info_t *in;
    if (!eg_valid(engine) || engine == EG_DRUMLINE || engine == EG_MIDI || p == LD_NONE)
        return 0;
    if (p == LD_PITCH)
        return 1;
    in = tp_info_par(p, par);
    /* S3's second clause: a target the voice reads only at a note's start, or not at all on this sound, is none (an
     * envelope there is 0 at the note's start). Each is one the walk (tests/host/menv_walk.c) found moving nothing: */
    if (engine == EG_HYBRID && p == TP_X4)       /* (the hammer: hybrid.c's note() latches hammerk) */
        return 0;
    if (engine == EG_HYBRID && p == TP_X2 && !(par[TP_E1] < HYB_SETS && HYB_SET_FAM[par[TP_E1]] == HYB_FAM_HELD))
        return 0;                                /* (a keyed set's beating or pick is latched; a held set's motion is live) */
    if (engine == EG_LOFI && p == TP_X1 && lofi_clamp(par[TP_E1], CF_STEP) == CF_STEP)
        return 0;                                /* (STEP's crush: lofi_ctl makes it 0, their CRSH is the envelope there) */
    return in->name[0] != '-' && in->kind != PK_NAMES && in->kind != PK_SWITCH && in->hi - in->lo >= 16;
}

const tp_info_t *tp_info_par(int p, const uint8_t *par)
{
    int engine = par[TP_ENGINE], player = par[TP_PLAYER], lt = par[TP_LTYPE];
    if (!eknob_ready)
        eknob_init();
    if (p >= TP_P1 && p <= TP_AP4) {
        if (player == PL_ARP)
            return &FIXED[p];
        if (player == PL_STRUM && p <= TP_P4)
            return &STRUM_P[p - TP_P1];
        if (player == PL_RAND)
            return &RAND_P[p - TP_P1];
        return &NONE_P;
    }
    if (p == TP_RUP)                             /* (the random player's second octave knob) */
        return player == PL_RAND ? &RUP_P : &NONE_P;
    if (tp_is_dkey(p)) {
        int s = (p - TP_DRUM0) / DP_N, k = (p - TP_DRUM0) % DP_N;
        if (k >= DP_K1 && k <= DP_K4)
            return dknob_of(par[TP_DRUM(s, DP_MODEL)] % NDM, k - DP_K1);
        return &DRUMP[k];
    }
    if (tp_is_dknob2(p)) {                       /* knob 5..8: the key's model's, or none */
        int s = (p - TP_DRUMX0) / DPX_N, j = (p - TP_DRUMX0) % DPX_N;
        return dknob_of(par[TP_DRUM(s, DP_MODEL)] % NDM, 4 + j);
    }
    if (engine == EG_MIDI && midi_knob(p) >= 0) {   /* a knob named by its CC: "cc 74" */
        tp_info_t *i = &dk_ring[dk_at++ & 15u];
        *i = *tp_info(p, engine);
        i->name = midi_cc_name(par[midi_cc_par(midi_knob(p))] % NMIDI_CC);
        return i;
    }
    if (lt >= NLT)
        lt = LT_OFF;
    switch (p) {
    case TP_LSPEED: return lt == LT_OFF ? &NONE_P : lt == LT_PUMP ? &LFO_SPEED_DUCK : &FIXED[p];
    case TP_LAMT: return &LFO_AMT[lt];
    case TP_LDEST:
        if (engine == EG_MIDI && (lt == LT_WAVE || lt == LT_DRIFT))
            return &MIDI_RUN;
        return lt == LT_WAVE || lt == LT_DRIFT ? &LFO_START : lt == LT_WOBBLE ? &LFO_DEST_TREM
               : lt == LT_PUMP ? &LFO_DEST_DUCK : &NONE_P;
    case TP_LX:
        if (engine == EG_MIDI && (lt == LT_WAVE || lt == LT_DRIFT))
            return lparam_midi(par);
        if (lt == LT_WAVE || lt == LT_DRIFT)
            return lparam_mod(par, par[TP_LDEST] & 3);
        return lt == LT_WOBBLE ? &LFO_X_TREM : lt == LT_PUMP ? &LFO_X_DUCK : &NONE_P;
    case TP_LX2:
        return lt == LT_WAVE ? &FIXED[p] : lt == LT_WOBBLE ? &LFO_X2_TREM : lt == LT_DRIFT ? &LFO_X2_RAND : &NONE_P;
    default: break;
    }
    if (engine == EG_H1 && ((p >= TP_E1 && p <= TP_E4) || p == TP_X2)) {   /* the instrument's own: E1..E4 by its names
                                                  * and defaults (knob0, 0..100, as a byte), X2 its algorithms (a two-slot
                                                  * ring, as lofi's E3: a caller may hold one while asking another) */
        static tp_info_t ring[2] SY_SPARE;
        static uint8_t at SY_SPARE;
        const h1_inst_t *in = H1_INST[h1_clamp_inst(par[TP_X1])];
        tp_info_t *i = &ring[at++ & 1u];
        *i = *tp_info(p, engine);
        if (p == TP_X2) {
            i->hi = (uint8_t)(in->nalgo - 1);
            i->names = in->algo;
        } else {
            i->name = in->knob[p - TP_E1];
            i->def = (uint8_t)((in->knob0[p - TP_E1] * 127 + 50) / 100);
        }
        return i;
    }
    if (p == TP_X2 && engine == EG_HYBRID && par[TP_E1] < HYB_SETS && hyb_guitar(HYB_SET_ID[par[TP_E1]]))
        return &HYB_PICK_P;
    if (p == TP_X1 && engine == EG_HYBRID && par[TP_E1] < HYB_SETS && HYB_SET_FAM[par[TP_E1]] == HYB_FAM_HELD)
        return &HYB_RATE_P;                      /* (a held set's X1; a set this build lacks is "stretch") */
    if (p == TP_E3 && engine == EG_LOFI) {       /* E3's four names follow E1 and E2: their STEP's duties are 12.5 25
                                                  * 50 75 %, not the depths' 12.5 25 37.5 50 %, and under any wave but
                                                  * the pulse the duty reads "-" a position (the pulse's wave branch
                                                  * is the only reader of `duthi`). E1 and E2 are clamped as
                                                  * lofi_chunk clamps them, so a loose byte names the mode it plays (a
                                                  * two-slot ring, so a caller holding one list may ask for another) */
        static tp_info_t ring[2] SY_SPARE;
        static uint8_t at SY_SPARE;
        tp_info_t *i = &ring[at++ & 1u];
        *i = *tp_info(p, engine);
        i->names = lofi_clamp(par[TP_E2], CW_WRAM) != CW_PLS ? LOFI_NONE4
                 : lofi_clamp(par[TP_E1], CF_STEP) == CF_STEP ? LOFI_DUTY_STEP_N : LOFI_DUTY_N;
        return i;
    }
    if (engine == EG_LOFI && p == TP_X2 && lofi_clamp(par[TP_E2], CW_WRAM) != CW_WRAM)
        return &LOFI_X2_OFF;                     /* (the table is the wave RAM's alone: no other wave reads it) */
    if (engine == EG_LOFI && p == TP_X3 && lofi_clamp(par[TP_E1], CF_STEP) != CF_STEP)
        return &LOFI_X3_OFF;                     /* (the staircase is STEP's alone: no other chip runs it) */
    return tp_info(p, engine);
}

/* number formatting without printf (the firmware's libc is small) */
static char *put_s(char *b, const char *s)
{
    while (*s)
        *b++ = *s++;
    *b = 0;
    return b;
}
static char *put_i(char *b, int v)
{
    char tmp[12];
    int n = 0;
    if (v < 0) {
        *b++ = '-';
        v = -v;
    }
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        *b++ = tmp[--n];
    *b = 0;
    return b;
}
static char *put_f1(char *b, float x)           /* one decimal */
{
    int t = (int)(x * 10.0f + 0.5f);
    b = put_i(b, t / 10);
    *b++ = '.';
    return put_i(b, t % 10);
}
static void ms_text(float secs, char *num, char *unit)
{
    if (secs < 1.0f) {
        put_i(num, (int)(secs * 1000.0f + 0.5f));
        put_s(unit, "ms");
    } else {
        put_f1(num, secs);
        put_s(unit, "s");
    }
}
static void hz_text(float hz, char *num, char *unit)
{
    if (hz < 1000.0f) {
        put_i(num, (int)(hz + 0.5f));
        put_s(unit, "Hz");
    } else {
        put_f1(num, hz * 0.001f);
        put_s(unit, "kHz");
    }
}

static void tp_text_i(const tp_info_t *i, int p, int v, char *num, char *unit)
{
    unit[0] = 0;
    if (p == TP_PORTA && v == 0) {
        put_s(num, "off");
        return;
    }
    switch (i->kind) {
    case PK_PCT:
        put_i(num, (v * 100 + 63) / 127);
        put_s(unit, "%");
        break;
    case PK_BIP:
        if (v - 64 > 0)
            *num++ = '+';
        put_i(num, v - 64);
        break;
    case PK_NAMES:
        if (i->names && v >= i->lo && v <= i->hi)
            put_s(num, i->names[v - i->lo]);
        else
            put_i(num, v);
        break;
    case PK_SEMI:
        put_i(num, v);
        put_s(unit, "st");
        break;
    case PK_SWITCH: put_s(num, v ? "on" : "off"); break;
    case PK_MS: ms_text(env_secs_shown((float)v * (1.0f / 127.0f)), num, unit); break;
    case PK_HZ_SYNC:
        if (v < LS_SYNC_N) {
            put_s(num, SYNC_N[v]);
        } else {
            put_f1(num, 0.1f * sy_exp2_shown((float)(v - LS_SYNC_N) * (8.22881869f / 119.0f)));   /* (synth_lfo_hz) */
            put_s(unit, "Hz");
        }
        break;
    case PK_NN: {                                /* two digits, 00..99; past 127 (vox's body) on, to 156 */
        int d = (v * 100 + 64) / 128;
        if (d > 99) {
            *num++ = '1';
            d -= 100;
        }
        num[0] = (char)('0' + d / 10);
        num[1] = (char)('0' + d % 10);
        num[2] = 0;
        break;
    }
    case PK_LOWCUT:                              /* 0 = off, else 20 Hz * 2^(v * 6.64 / 127): 20 Hz .. 2 kHz */
        if (v <= 0)
            put_s(num, "off");
        else
            hz_text(20.0f * sy_exp2_shown((float)v * (LOWCUT_OCT / 127.0f)), num, unit);
        break;
    case PK_HZ: hz_text(50.0f * sy_exp2_shown((float)v * (8.64385619f / 127.0f)), num, unit); break;
    case PK_FADE:
        if (v == 64) {
            put_s(num, "off");
        } else if (v < 64) {
            put_i(put_s(num, "in "), (64 - v) * 100 / 64);
            put_s(unit, "%");
        } else {
            put_i(put_s(num, "out "), (v - 64) * 100 / 63);
            put_s(unit, "%");
        }
        break;
    case PK_DB: {                                /* -30 .. +20 dB, 76 = 0 */
        int d = ((v - 76) * 50 + (v >= 76 ? 63 : -63)) / 127;
        if (d > 0)
            *num++ = '+';
        put_i(num, d);
        put_s(unit, "dB");
        break;
    }
    case PK_FADER: {                             /* tp_level_gain in dB: 60 log10(v / 100), tenths below 10 */
        int d;
        if (v <= 0) {
            put_s(num, "off");
            break;
        }
        d = (int)(fm_log2f((float)v * 0.01f) * 180.617997f + (v >= 100 ? 0.5f : -0.5f));   /* tenths (lint_qm: shown) */
        if (d > 0)
            *num++ = '+';
        else if (d < 0)
            *num++ = '-';
        d = d < 0 ? -d : d;
        num = put_i(num, d >= 100 ? (d + 5) / 10 : d / 10);
        if (d < 100 && d % 10) {
            *num++ = '.';
            put_i(num, d % 10);
        }
        put_s(unit, "dB");
        break;
    }
    case PK_BIPST: case PK_CENT:
        if (v - 64 > 0)
            *num++ = '+';
        put_i(num, v - 64);
        put_s(unit, i->kind == PK_CENT ? "ct" : "st");
        break;
    case PK_DMS: case PK_DECAY:
        if (i->kind == PK_DECAY && v >= 127)
            put_s(num, "off");
        else if (v <= 0 && i->kind == PK_DMS) {
            put_s(num, "0");
            put_s(unit, "ms");
        } else
            ms_text(env_secs_shown((float)v * (1.0f / 127.0f)), num, unit);
        break;
    case PK_LAGMS:
        put_i(num, (v * 60 + 63) / 127);
        put_s(unit, "ms");
        break;
    default: put_i(num, v); break;
    }
}
/* the two frames bytes whose stored range is the engine's own: the table's (frames.h wt_prep clamps it to the tables
 * this build has) and the direction's (wt_sub reads any non-zero as down). A byte from an older project or a `param`
 * line is named as the engine plays it, not as the number it holds; every other engine's lists are as they were */
static int frames_fit(int p, int engine, int v)
{
    if (engine != EG_FRAMES)
        return v;
    if (p == TP_E1)
        return v < 0 ? 0 : v < WT_NTABLE ? v : WT_NTABLE - 1;
    if (p == TP_X4)
        return v != 0;
    return v;
}
void tp_text(int p, int v, int engine, char *num, char *unit)
{
    tp_text_i(tp_info(p, engine), p, frames_fit(p, engine, v), num, unit);
}
void tp_text_par(int p, int v, const uint8_t *par, char *num, char *unit)
{
    int ct = par[TP_CTYPE];
    if ((p == TP_CTONE && (ct == CT_DRIVE || ct == CT_TAPE || ct == CT_SAMPLER)) || (p == TP_CAMT && ct == CT_TILT)) {
        float t = (float)(v > 127 ? 127 : v) * (1.0f / 127.0f);   /* a low-pass, the tilt's pivot: Hz */
        hz_text(p == TP_CAMT ? 150.0f * sy_exp2_shown(t * 5.32192809f) : ct == CT_TAPE ? 1500.0f * sy_exp2_shown(t * 3.585f)
                : ct == CT_SAMPLER ? 2000.0f * sy_exp2_shown(t * 3.322f) : 400.0f * sy_exp2_shown(t * 5.64385619f),
                num, unit);                              /* (ch_pivot_hz, ch_tape_hz, ch_smp_hz, ch_lp_hz, as shown) */
        return;
    }
    if (p == TP_CAMT && ct == CT_SAMPLER) {                       /* the rate */
        hz_text(ch_smp_rate((float)(v > 127 ? 127 : v) * (1.0f / 127.0f)), num, unit);
        return;
    }
    if (p == TP_CTONE && ct == CT_RING) {                         /* the ratio */
        put_s(num, RING_N[(v > 127 ? 127 : v) * 16 / 128]);
        unit[0] = 0;
        return;
    }
    if (tp_is_dfe(p) && (p - TP_DFE0) % DFE_N == DFE_D && v >= 127) {
        unit[0] = 0;
        put_s(num, "as amp");
        return;
    }
    if (p >= TP_ME0 && p < TP_DFE0 && (p - TP_ME0) % ME_N == ME_TGT) {   /* a mod envelope's target: its name ("-": not this
                                                  * engine's) */
        const int t = menv_target_par(v - 1);
        unit[0] = 0;
        put_s(num, !v ? "off" : !menv_target_ok(par, v - 1) ? "-" : t == LD_PITCH ? "pitch" : tp_info_par(t, par)->name);
        return;
    }
    tp_text_i(tp_info_par(p, par), p, frames_fit(p, par[TP_ENGINE], v), num, unit);
}

/* E1 as a stored sound has it, read as the panel's position (2026-11-21: the `1bit` position's
 * drop). The list was `4bit 4b/2 8bit 1bit step` before it, so a byte stored then means one position lower now:
 * 4 was `step`. Every other byte is held to the list's range, as the engine holds a loose one (lofi_clamp).
 *
 * Called where a stored sound enters a track - a user preset (ui/sound.c preset_apply), a project (project.c settings_valid),
 * the dump that prints what those would load (dump.c) - and never to a factory preset, which is compiled with the new
 * list and whose `step` is already 3.
 *
 * The map is idempotent on purpose, and a byte 3 is `step`: a project saved from now on writes 3 for STEP, and the store
 * has no version word to tell such a byte from one written before the drop (project.c: the format is defined once, v1).
 * The one loss is that a 1-bit sound saved before the drop now plays STEP - the depth was dropped as worth nothing on
 * the ear and no factory preset uses it. Mapping 3 back to `4bit` would corrupt every STEP sound saved from now on,
 * which is the trade this refuses. */
uint8_t lofi_e1_load(int engine, int e1)
{
    if (engine != EG_LOFI)
        return (uint8_t)e1;
    if (e1 == CF_STEP + 1)                           /* (4: the five-position list's `step`) */
        return (uint8_t)CF_STEP;
    return (uint8_t)lofi_clamp(e1, CF_STEP);
}

void sound_default(uint8_t *par, int engine)
{
    int p, k;
    if (!eg_valid(engine))
        engine = EG_HYBRID;                      /* (a number this firmware does not offer: the default sound) */
    for (p = 0; p < TP_DRUM0; p++)
        par[p] = tp_info(p, engine)->def;
    par[TP_ENGINE] = (uint8_t)engine;
    for (k = 0; k < DL_NSOUND; k++) {
        for (p = 0; p < DP_N; p++)
            par[TP_DRUM(k, p)] = DL_DEFAULT_KIT[k][p];
        for (p = 0; p < DPX_N; p++)               /* knobs 5..8: the key's model's (0 for a model with four) */
            par[TP_DRUMX(k, p)] = DM_DEFAULT2[DL_DEFAULT_KIT[k][DP_MODEL] % NDM][p];
    }
    if (engine == EG_DRUMLINE)
        par[TP_FTYPE] = FT_DYNAMIC;
    par[TP_O2FINE] = 64;
    par[TP_RUP] = 0;
    par[TP_HPF] = 0;
    menv_defaults(par);
    dfe_defaults(par);
}
void dfe_defaults(uint8_t *par)
{
    for (int k = 0; k < DL_NSOUND; k++)
        par[TP_DFE(k, DFE_A)] = 0, par[TP_DFE(k, DFE_D)] = 127;
}
void menv_defaults(uint8_t *par)                 /* the mod envelopes off, at their defaults */
{
    int p;
    for (p = TP_ME0; p < TP_DFE0; p++)
        par[p] = (uint8_t)menv_def(p - TP_ME0);
}
int menv_def(int f) { return ME_P[f % ME_N].def; }

/* -------------------------------------------------------------- presets --- */
/* the factory presets: recipes in tools/presets/ (tools/presets/lib.py says how one is written), made into this
 * table by tools/gen_presets.py (app/fm1.toml gen; the host tests run it). Each engine's first preset is its sound in
 * a new project (and what choosing the engine loads) */
#if !FM1B_RES                              /* (the app's are the region's: project.c preset_at, preset_first) */
#include "presets.h"                       /* build/gen: the factory presets (tools/gen_presets.py) */
const int NPRESETS = (int)(sizeof PRESETS / sizeof PRESETS[0]);

const preset_t *preset_at(int k) { return k >= 0 && k < NPRESETS ? &PRESETS[k] : 0; }

int preset_first(int engine)
{
    int i;
    for (i = 0; i < NPRESETS; i++)
        if (preset_at(i) && preset_at(i)->par[TP_ENGINE] == engine)
            return i;
    return -1;
}
#endif
