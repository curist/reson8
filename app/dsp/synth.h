/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 synth: a pool of voices playing the sample engine and the hybrid (LOOM's felt), each voice with two ADSRs, a
 * state-variable filter, a character stage, an LFO and sends. (The kit, EG_DRUMLINE, is dsp/drumline.c's.)
 *
 * A track's sound is a flat byte array par[NTP] (four modules, four knobs each: engine, envelope, filter,
 * LFO; plus the play page, sends, the character stage, player and mix). Continuous values are 0..127, switches small integers (ranges in
 * tp_info()). The same index space addresses parameter locks (seq/pattern.h lane_t.param), LFO
 * destinations and MIDI CCs. The drum engine's 11 sounds take TP_DRUM0 + sound * DP_N + DP_*.
 *
 * Threads: synth_render_trk() and synth_take_voice() run in the audio interrupt; the main loop only writes par[] bytes and
 * calls synth_note_* through the engine's command queue (app/engine.c). Float, no libm: fastmath.h. */
#pragma once
#ifdef __clang__                                   /* a constant that changes value is an error: TP_HPF 329 sat in an int8_t table as 73 (2026-12-03) */
#pragma clang diagnostic error "-Wconstant-conversion"
#endif
#include <stdint.h>
#include "efx.h"                     /* a track's two inserts are the effects list's places (efx_slot_t) */
#include "fixq.h"                    /* a group's sinks (fq_sink_t: synth_render_trk and synth_bus_out, the host's
                                      * synth_render_on too) */

#define SY_SR 44100.0f
#define NTRK 8                        /* instrument tracks (seq/pattern.h agrees) */
#define SY_CHUNK 64                   /* control rate: envelopes, LFO, glides, locks */
#define NVOICE 16                     /* synth voices, all tracks */
#define TAIL_N 8                      /* the tail pool's slots (tail.h): a released note rings on in one, its voice free */
#define NITEM (NVOICE + TAIL_N)       /* what the cores' queue shares out: the voices, then the slots (an item's index) */
#define NVOICE_TRK 8                  /* the most one track takes while the pool is contended */

/* the engines: MIDI (a track type, not synthesis), the kit (EG_DRUMLINE, the drum engine) and the hybrid (LOOM's felt).
 * (dsp/sample.c keeps the ADPCM decoder the hybrid's attack stream reads through, nothing else.) */
/* EG_MIDI plays nothing here: the track's notes go out on its own channel (always: its MIDI OUT does not apply),
 * and its eight knobs (TP_E1..E4, TP_X1..X4) each send a CC on that channel when they move (by hand, a lock,
 * automation); the knobs' CC numbers in TP_A..TP_R and TP_FA..TP_FR (no envelope on such a track): MIDI_CC_P */
/* The engines are saved by number (projects, user presets), so a number moves only with the formats that hold
 * it and a converter (eg_from_v2): a new engine takes the next number, and a removed one leaves its number unused -- a
 * hole: no engine, and never a neighbour's. The numbers are the order: the pickers, Band's list and the factory presets
 * go by them, and EG_OFFERED is the set. */
enum { EG_MIDI = 0, EG_DRUMLINE = 1, EG_HYBRID = 2, EG_PM = 3, EG_PULSE = 4, EG_LOFI = 5, EG_VOX = 6, EG_FRAMES = 7,
       EG_H1 = 8, NENGINE = 9 };
/* an engine's number as container versions 1 and 2 and presets format 2 saved it (frames 6, h1 7, vox 8), now: any other
 * is as it was. Every number valid there is valid here, so only the saved version can say which one a byte is */
static inline uint8_t eg_from_v2(uint8_t e)
{
    return e == 6u ? EG_FRAMES : e == 7u ? EG_H1 : e == 8u ? EG_VOX : e;
}
/* the offered engines, one bit per number: the whole set eg_valid answers, and nothing more. The mask has one bit per
 * engine number, and NENGINE stays one past the highest number the firmware has ever used -- holes included -- so a
 * subtraction clears only the removed engine's bit and leaves its number a hole (no engine, never a neighbour's),
 * which the pickers step over (ui/sound.c engine_next, as model_next does for the kit's models). */
#define EG_OFFERED ((1u << EG_MIDI) | (1u << EG_DRUMLINE) | (1u << EG_HYBRID) | (1u << EG_PM) | (1u << EG_PULSE) | \
                    (1u << EG_LOFI) | (1u << EG_VOX) | (1u << EG_FRAMES) | (1u << EG_H1))
/* the extras arena's row: the bytes of engine-specific per-voice state a voice may have (dsp/synth.c's
 * vx[NVOICE][VOICE_EXTRA], the hybrid casting it to hyb_voice_t). Deliberately the budget an engine is held to, not
 * sizeof() of any state: hybrid.h asserts HYB_VOICE against it, so a state that outgrows its block fails the build
 * rather than overlapping its neighbour's. It follows the hybrid's state again (HYB_KMAX 12: 960 B a voice, 6,144 B
 * back over sixteen voices against the 1,344 B the state cut took out of it, less the codes' table:
 * docs/superpowers/plans/2026-11-19-hyb-voice-state-cut.md) */
#define VOICE_EXTRA 960
/* the hybrid engine (dsp/hybrid.h; LOOM called it "felt"): the piano, E1 the set's identity, E2 tone, E3 decay, E4 damper (the
 * pedal), X1 stretch, X2 motion (pick on guitars), X3 width (the synth's: it is the voice's pan), X4 hammer. Its state is one of cane's
 * own block in the voice's extras (synth.h VOICE_EXTRA; spec §2) */
/* PM (dsp/pm.h): a 2-operator phase-modulation voice, round 1's pm/int: E1 bright, E2 ratio (a list of eight), E3 edge
 * (the modulator's feedback), E4 fall; X1 floor, X2 keyscale. Its state is pm_t in the voice's own block */
/* the pulse (dsp/pulse.h): round 1's pulse/naive grown into the pad: E1 width (0.5 .. 0.05), E2 detune, E3 voices (1..7,
 * a list), E4 spread (each voice's place in the image: a pan, the voice mono); X1 osc 2, X2 osc 3 (intervals; noise on X2),
 * X3 ring, X4 saw. Its state is pulse_pad_t (pulse_t first) in the voice's own block; every new
 * knob at 0 gives pulse_run's samples */
/* lofi (dsp/lofi.h): Felucca-Engines' LOFI signal path, their chip in float (spec
 * docs/superpowers/specs/2026-11-21-lofi-engine-landing-design.md §4-§5): E1 the chip (the four depths and their STEP),
 * E2 the wave, E3 the duty (its names follow E1: their STEP's four are not the depths'), E4 the tone, the one
 * continuous knob (glided, so an LFO or a lock reaches it); X1 crush, X2 the wave RAM's table, X3 STEP's divider, X4
 * nothing. Its state is lofi_t in the voice's own block; the discrete knobs are read as the bytes they are (`c.ex`),
 * the tone from `c.e[3]`, and each byte clamped to its list's range (a loose one plays the nearest value) */
/* frames (dsp/frames.h): our LOOM fork's wavetable engine (fm1-loom rated-320 83f206e), ported (spec
 * docs/superpowers/specs/2026-11-23-frames-engine-6-design.md). E1 the table (nine), E2 the scan (a frame crossfade
 * through sixteen), E3 the bend (the phase's warp point), E4 the ripple (a second oscillator on the phase); the Sub
 * page's X1 depth, X2 attack, X3 decay, X4 up / down: its own scan envelope, per note. Its per-sample state is wt_t in
 * the voice's own block, its per-chunk coefficients stay in `c.ex[0..14]` (the fork's cfg_t.ex, cut) */
/* h1 (dsp/h1/, docs/superpowers/specs/2026-11-25-h1-engine-design.md): h1's instruments (jakehandy/h1, MIT), one engine.
 * X1 the instrument (dsp/h1/h1_inst.h H1_INST, in X1's saved order), X2 its algorithm, X3 and X4 unused; E1..E4 the
 * instrument's four knobs, named by it (tp_info_par). Its state is the adapter's h1_vstate_t in the voice's own block
 * (dsp/h1/h1_eng.h) */
/* vox (dsp/vox.h, docs/superpowers/specs/2026-12-20-vox-source-filter-design.md): the source-filter voice, at 22,050 Hz
 * raised by the linear half-sample x2: E1 VOWEL, E2 BODY, E3 EFFORT (vox.c glides them itself: E_GLIDE's VOX
 * entry is 0), E4 VIBRATO; X1 AIR, X2 HUMAN, X3 SOFT, X4 CLOSE (glided there too). Its state is vox_t in the voice's own block; the
 * glottal table is the region's (synth_vox), latched once a stretch as pl.vox and passed to vox_chunk */
/* the engines drawn by their waveform, mono, with their state in the voice's own block (vx[]): today every voice
 * engine (eg_synth's set, lineup_test checks), which synth.c's eng_run relies on */
static inline int eg_meng(int e)
{
    return e == EG_HYBRID || e == EG_PM || e == EG_PULSE || e == EG_LOFI || e == EG_FRAMES || e == EG_H1 ||
           e == EG_VOX;
}
static inline int eg_valid(int e)               /* an engine this firmware offers a track: the mask's bit, and the
                                                 * range before the shift (callers pass any byte, tests pass -2) */
{
    return e >= 0 && e < NENGINE && ((EG_OFFERED >> e) & 1u);
}
static inline int eg_synth(int e)               /* a voice engine: the kit and MIDI are tracks, not synthesis */
{
    return eg_valid(e) && e != EG_DRUMLINE && e != EG_MIDI;
}
NAMES_EXT(EG_NAME, NENGINE);         /* "midi", "kit", "hybrid", "pm", "pulse", "lofi", "vox", "frames",
                                                    * "h1" */
extern const name_t EG_KNOB[NENGINE][4];      /* each engine's four knob names */
/* the wavetable engine's tables (build/gen/wavetables.h, tools/gen_wavetables.py): the frames its picture walks, this
 * file's name for the header's WT_NFRAME, which synth.c's _Static_assert binds (the header holds the sizes only; the
 * bytes are in the resource region, read in place through synth_wt below) */
#define WT_FRAMES 16
/* the tables' base: WT_NTABLE x WT_NFRAME x WT_FRAME int8 in the resource region (app/instruments.h instr_wavetables),
 * which the app sets in app_init and again in every app_ui_init, and which a host program sets through
 * tests/host/res_base.h. 0 while the region has no tables: a frames voice then renders silence and the Engine page's
 * picture draws nothing (no fallback). Each voice reads it once a chunk (frames.h wt_prep latches it) and wt_value
 * reads it per call */
extern const int8_t *volatile synth_wt;
/* the glottal table's base: VOX_GLOT_BYTES of Q15 int16 in the resource region (app/instruments.h instr_vox),
 * which the app sets in app_init and again in every app_ui_init, and which a host program sets through
 * tests/host/res_base.h. 0 while the region has no table: a VOX voice then renders silence (no fallback). Each
 * voice reads it once a chunk (vox_chunk takes it) */
extern const int16_t *volatile synth_vox;
/* the tables the engine and the picture have: the header's WT_NTABLE, which synth.c's _Static_assert binds as it
 * binds WT_NFRAME */
#define WT_TABLES 9
/* the table a stored byte names, clamped to the ones this build has: the knob's byte is saved raw and wt_prep clamps
 * it, so two bytes can name one table (8 and 9 are table 8) — and the picture's hash must see the table the drawing
 * uses, or one picture would have two keys */
static inline int wt_table_of(int b) { return b < 0 ? 0 : b >= WT_TABLES ? WT_TABLES - 1 : b; }
/* what the wavetable engine plays at a table, a frame position and a phase, -1..1: synth.c's, where the tables are, and
 * what pages.c draws the engine's picture from (pic_wave). scan01 is the table's whole travel (0 the first frame, 1 the
 * last: it is divided by WT_FRAMES - 1 there, so no reader keeps a scale of its own), ph turns and wrapped; the read is
 * linear in the sample and in the frame, as the engine's oscillator is. t out of range clamps to the first and the last
 * table, as wt_prep clamps the knob's byte */
float wt_value(int t, float scan01, float ph);

/* a drumline key: its model (drumline.h DM_*), the model's four knobs (names per model: DM_KNOB), then
 * random / pan / volume (-30..+20 dB, 0..127, 76 = 0 dB) and the play mode (drumline.h PM_*); then its own
 * envelope (the kit's Envelope page): attack, hold, decay (127 = off: the model's own length), lag (a delay
 * of 0..60 ms); and its own filter (the Filter page): cutoff (50 Hz .. 20 kHz), resonance, the envelope's
 * reach on the cutoff (64 = none), drive, and the type (DF_*, off by default). Neutral, the key sounds as
 * the model alone: attack 0, hold 0, decay off, lag 0, the filter off, drive 0.
 * On a drumline track TP_A..TP_R are the kit's envelope (played as saved: no page since 2026-12-14): lag (a delay before every hit),
 * attack, random (randomise every model's knobs per hit, the kick's pitch excepted), length (a scale on
 * every model's length); TP_FTYPE / TP_CUT..TP_KTRK the kit's bus filter (Kit Filter: FT_DYNAMIC). A key's filter
 * envelope (DP_FENV's reach) is TP_DFE(key, DFE_*), below. */
enum { DP_MODEL, DP_K1, DP_K2, DP_K3, DP_K4, DP_RANDOM, DP_PAN, DP_VOLUME, DP_MODE,
       DP_ATTACK, DP_HOLD, DP_DECAY, DP_LAG, DP_CUT, DP_RES, DP_FENV, DP_DRIVE, DP_FTYPE,
       DP_SEND1, DP_SEND2, DP_N };                  /* (the key's own sends: a kit has no track sends) */
enum { DF_OFF, DF_LP, DF_HP, DF_BP, NDF };        /* a key's filter: off, 12 dB low-pass, high-pass, band-pass */
enum {
    TP_ENGINE, TP_E1, TP_E2, TP_E3, TP_E4,         /* Engine page: the engine and its four knobs */
    TP_VMODE, TP_PORTA, TP_BEND, TP_VOLUME,        /* Play page: poly / mono / legato, glide (0 = off), bend range
                                                     * (0 off, 1..7 semitones, 8 = an octave: tp_bend_semi), volume */
    TP_A, TP_D, TP_S, TP_R,                         /* amp ADSR */
    TP_FA, TP_FD, TP_FS, TP_FR,                     /* filter ADSR */
    TP_CUT, TP_RES, TP_FENV, TP_KTRK, TP_FTYPE,     /* Filter page (cutoff 50 Hz .. 20 kHz) and the type (FT_*); on a
                                                     * drumline track low cut / compression / drive / hi cut */
    TP_SEND1, TP_SEND2,                             /* sends: fx 1, fx 2 */
    TP_LTYPE, TP_LSPEED, TP_LAMT, TP_LDEST, TP_LX,  /* LFO: type (off, wave, wobble, drift, pump), then its four
                                                     * knobs as the comment below the enum says */
    TP_LX2,                                         /* a fifth LFO value: shape (wave, wobble) or envelope (drift) */
    TP_CTYPE, TP_CAMT, TP_CTONE, TP_CMIX,           /* Character: the voice's own effect after the filter (CT_*),
                                                     * its amount, tone (per type, below) and mix (dry .. wet) */
    TP_X1, TP_X2, TP_X3, TP_X4,                     /* the engine's second page (its names per engine: tp_info; "-"
                                                     * where unused): knit's osc 2, level, sub, noise; rayon's fall,
                                                     * floor, keyscale */
    TP_OCT,                                         /* Play 2: the sound's octave, 0..4 = -2..+2 (2: as played); a
                                                     * preset's by its role (a bass -2). Moves the notes, sequenced too */
    TP_PLAYER, TP_P1, TP_P2, TP_P3, TP_P4,          /* Players: off / arp / strum / hold and its four knobs */
    TP_AP1, TP_AP2, TP_AP3, TP_AP4,                 /* the arp's second page: length, style, glide, stereo */
    TP_LEVEL, TP_PAN,                               /* Mix */
    TP_BRAIN,                                       /* follows the brain: BM_* (0 no, 1 diatonic, 2 transpose only,
                                                     * 3 harmony, 4 chord degree) */
    TP_CHAN,                                        /* MIDI: bit 0 MIDI OUT on; bits 1..5 the channel + 1, 0 the
                                                     * track's own (T1 on 1 ... T8 on 8): tp_midi_ch */
    TP_DRUM0,                                       /* the drum kit: NDRUM keys * DP_N */
    TP_DRUMX0 = TP_DRUM0 + 11 * DP_N,               /* the keys' second page of model knobs (a model with eight:
                                                     * drumline.h DM_KNOB2): NDRUM keys * DPX_N; after the
                                                     * keys, so format 14's indices (locks, CCs) stay as they were */
    TP_O2FINE = TP_DRUMX0 + 11 * 4,                 /* knit's osc 2, fine: cents about 64 (14..114 = -50..+50; the Sub
                                                     * page's osc 2 knob with HOME held). Last, so format 15's indices
                                                     * stay (format 16) */
    TP_RUP,                                         /* the random player's octaves up, 0..3 (TP_P4 its octaves down); on an
                                                     * arp its HITS, 0 (off) .. ARP_STEPS.
                                                     * Last, so format 18's indices stay (format 19) */
    TP_FXMODE,                                      /* an FX track's reverb mode (fx.h RV_*). Its pick, TP_ENGINE, is
                                                     * the catalog's id now (efx.h EF_*): the two make fx.h's one pick
                                                     * (fx_pick_stored below), and a version 1 project's single byte is
                                                     * carried here by project.c's converter */
    /* a track's Insert 2, efx.h's slot on the bus pair: the effect, its mode, its three knobs, its mix and the SEL
     * extras -- in the order a slot holds them, so CT_SLOT's ten bytes a track are these ids in order (project.c).
     * Appended after TP_RUP, so every index a project already holds stays where it was: what a v1 image lacks is the
     * end of the enum, which is the stride project.c's converter undoes (NTP_V1). Not a preset's: a preset keeps
     * par[0..NTP_SOUND) and an insert belongs to the track */
    TP_I2EF, TP_I2MODE, TP_I2K1, TP_I2K2, TP_I2K3, TP_I2MIX, TP_I2X1, TP_I2X2, TP_I2X3, TP_I2X4,
    /* the low cut (landing 7c): a one-pole high-pass before the track's filter, 0 = off. A track's, not a preset's
     * (a user preset keeps it in the presets object's PRLC), and a lock may carry it */
    TP_HPF,
    /* the two mod envelopes (landing 6b; LOOM's TP_ME0, format 35): TP_ME(e, ME_*), below. A track's, not a preset's
     * (a user preset keeps them in the presets object's PRME); a lock may carry them */
    TP_ME0,
    TP_DFE0 = TP_ME0 + 14,                          /* each drum's filter envelope (format 39): TP_DFE(s, DFE_*), below.
                                                     * Not lockable through the synth's tables: they are the kit's own */
    /* Insert 1's mode (the reverb's type), its third knob and its SEL extras (landing 3 of 90, LOOM 543e088's
     * TP_S1K3, TP_S1X1..X4; the mode is ours, as Insert 2's TP_I2MODE): with TP_CTYPE, TP_CAMT, TP_CTONE and TP_CMIX
     * they are Insert 1's slot in efx.h's order. Last, so every index a store holds stays; an older project's are 0,
     * which every character type ignores. Locked through lock2's second range (tp_lock2_at) */
    TP_S1MODE = TP_DFE0 + 11 * 2, TP_S1K3, TP_S1X1, TP_S1X2, TP_S1X3, TP_S1X4,
    NTP
};
/* the mod envelopes (ENV's Mod Env 1 and 2): on each voice from its note, each moving one target (ME_TGT: 0 off, else
 * 1 + an index of the target table, synth.c) by AMOUNT (64 = 0, +-100 % of its range; pitch +-12 semitones); LOOP:
 * attack and decay again while the key is held */
enum { ME_TGT, ME_A, ME_D, ME_S, ME_R, ME_AMT, ME_LOOP, ME_N };
#define TP_ME(e, f) (TP_ME0 + (e) * ME_N + (f))
_Static_assert(TP_ME(1, ME_N) == TP_DFE0, "two mod envelopes of ME_N");
#define NTP_ME (TP_DFE0 - TP_ME0)                /* the mod envelopes' bytes (what a user preset keeps: user_preset_t me) */
_Static_assert(NTP_ME == 2 * ME_N, "the mod envelopes' bytes are two of ME_N");
enum { ENV_OFF, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN, ENV_RELEASE };   /* an envelope's stage (the voice's, and the mod envelopes': synth_host_voice_me) */
#define LD_PITCH (-2)                         /* the LFO's and a mod envelope's destination "pitch" (no TP_* holds it) */
#define LD_NONE (-1)
int menv_targets(void);                          /* the target table's length (TGT's values 1..this) */
int menv_target_ok(const uint8_t *par, int i);   /* the track's sound has target i (0-based): one the voice reads on its engine */
int menv_target_par(int i);                      /* its TP_* (LD_PITCH: pitch; LD_NONE: i is outside the table) */
void menv_defaults(uint8_t *par);                /* par's mod envelopes off, at their defaults */
int menv_def(int f);                             /* the default of a mod envelope's value f (0..13) */
/* the ids a version 1 project has (TP_RUP was the last): a version 1 SETG's track is NTP_V1 + NAME_LEN + 4 bytes, the
 * stride project.c's settings_unpack converts from -- everything past it is what this enum appended */
#define NTP_V1 (TP_RUP + 1)
#define NTP_INS2 10                              /* a track's Insert 2: TP_I2EF .. TP_I2X4, in that order (CT_SLOT's ten) */
#define NTP_S1 (NTP - TP_S1MODE)                 /* Insert 1's six past its first four (TP_S1MODE .. TP_S1X4) */
#define NTP_LOCK2A (TP_DFE0 - TP_I2EF)              /* lock2's first range: Insert 2's ten, the low cut and the mod envelopes */
#define NTP_LOCK2 (NTP_LOCK2A + NTP_S1)              /* the ids past the lock table, whose locks synth.c's lock2[] holds: its first
                                                  * range, then Insert 1's six. Every loop over lock2 runs to this, never NTP_INS2 */
/* an id's place in lock2 (-1: none; the kit's own, the drums' filter envelopes between the two ranges, take none) */
static inline int tp_lock2_at(int p)
{
    return p >= TP_I2EF && p < TP_DFE0 ? p - TP_I2EF : p >= TP_S1MODE && p < NTP ? NTP_LOCK2A + p - TP_S1MODE : -1;
}
/* the names of the ids appended after TP_RUP: the store's dump keys and a host script's parameter names (one list, so
 * the two never spell an id differently), 0 for an id before them */
static inline const char *tp_appended_name(int p)
{
    static const char *const N[TP_DFE0 - TP_FXMODE] = {"fxmode", "i2ef", "i2mode", "i2k1", "i2k2", "i2k3", "i2mix",
                                                   "i2x1", "i2x2", "i2x3", "i2x4", "lowcut",
                                                   "m1tgt", "m1a", "m1d", "m1s", "m1r", "m1amt", "m1loop",
                                                   "m2tgt", "m2a", "m2d", "m2s", "m2r", "m2amt", "m2loop"};
    static const char *const S1[NTP_S1] = {"s1mode", "s1k3", "s1x1", "s1x2", "s1x3", "s1x4"};
    return p >= TP_FXMODE && p < TP_DFE0 ? N[p - TP_FXMODE] : p >= TP_S1MODE && p < NTP ? S1[p - TP_S1MODE] : 0;
}
_Static_assert(NTP <= 511, "a parameter's index: nine bits in the engine's queue (engine.c cq_put); a lane's is 16");
/* a knob of a track (its par) that takes no lock, automation or recorded motion: h1's X1 (the instrument: changing it
 * resets E1..E4 and X2, which a step must not do mid-pattern) and X2 (an algorithm is the instrument's: kept with it);
 * and either insert's X2, X3 where its effect names that extra (efx_extra_name: the phaser's STYLE and SYNC -- a lock
 * would fade a block, and between the allpass phaser and jet re-ask the pool, at every step; landing 6, spec §3). The
 * one rule for every path that makes a lock: the lock editor (ui/steps_rec.c lock_knob), live REC in a slot's SEL list (slot_turn)
 * and on the knob pages, CC recording (midicc.c) and a paste (ui/steps_paste.c step_locks_add, the destination's par). Each passes
 * proj.trk[t].par. A lane left on the two by another effect (the gate's SMOOTH, SWING) is not played as either: synth.c
 * synth_prepare and synth_kit_set read the track's own byte for a named extra */
static inline int no_lock(const uint8_t *par, int p)
{
    return (par[TP_ENGINE] == EG_H1 && (p == TP_X1 || p == TP_X2)) ||
           ((p == TP_I2X2 || p == TP_I2X3) && efx_extra_named(par[TP_I2EF], p - TP_I2X1)) ||
           ((p == TP_S1X2 || p == TP_S1X3) && efx_extra_named(par[TP_CTYPE], p - TP_S1X1));
}
/* Insert 1's six (TP_S1MODE .. TP_S1X4) at the catalog's defaults for the effect par holds there (a pick's, ui.c
 * slot_pick: the reverb's type its mode, and its own first extra byte 0): what a preset, a user preset and a kit leave
 * them at, since a sound keeps par[0..NTP_SOUND) alone, Insert 1's effect, two knobs and mix (landing 3 of 90) */
static inline void slot1_defaults(uint8_t *par)
{
    const int ef = par[TP_CTYPE] < NEF ? par[TP_CTYPE] : EF_OFF;
    par[TP_S1MODE] = (uint8_t)(ef == EF_REVERB ? EFX[ef].xdef[0] : 0);
    par[TP_S1K3] = EFX[ef].def[2];
    for (int x = 0; x < 4; x++)
        par[TP_S1X1 + x] = (uint8_t)(ef == EF_REVERB && x == 0 ? 0 : EFX[ef].xdef[x]);
}
/* the random player's octave range: how many octaves below (TP_P4, "oct down") and above (TP_RUP, "oct up") the
 * step's own a note may land, each 0..3 (0 and 0: the step's own octave only) */
static inline int rand_oct_lo(int v) { return v < 0 ? 0 : v > 3 ? 3 : v; }
static inline int rand_oct_hi(int v) { return v < 0 ? 0 : v > 3 ? 3 : v; }
/* how a track follows the conductor (TP_BRAIN): 0 and 1..2 are saved before harmony and keep their meaning;
 * 3 and 4 are appended (append only: a project stores the byte). 3 "harmony" takes each note to the nearest tone of
 * the active chord; 4 "degree" takes the note's place in the scale to pick a chord tone. See seq.c brain_note */
enum { BM_NO, BM_DIATONIC, BM_TRANSPOSE, BM_HARMONY, BM_DEGREE, NBM };
#define TP_DRUM(s, k) (TP_DRUM0 + (s) * DP_N + (k))
#define DPX_N 4                                      /* knobs 5..8 of a key's model */
#define TP_DRUMX(s, j) (TP_DRUMX0 + (s) * DPX_N + (j))
/* a drum's filter envelope, its reach DP_FENV: attack (a rise, 0 none), decay (a fall from the attack's end, 127: as the
 * amp envelope's, which it all was before the Kit env page went) */
enum { DFE_A, DFE_D, DFE_N };
#define TP_DFE(s, j) (TP_DFE0 + (s) * DFE_N + (j))
#define NTP_DFE (11 * DFE_N)
_Static_assert(TP_DFE0 + NTP_DFE == TP_S1MODE, "a filter envelope for each of the kit's 11 keys, then Insert 1's six");
static inline int tp_is_dfe(int p) { return p >= TP_DFE0 && p < TP_DFE0 + NTP_DFE; }
void dfe_defaults(uint8_t *par);                     /* par's: none of their own, as the amp envelopes */
static inline int tp_is_dkey(int p) { return p >= TP_DRUM0 && p < TP_DRUMX0; }   /* a key's DP_* */
static inline int tp_is_dknob2(int p) { return p >= TP_DRUMX0 && p < TP_O2FINE; }   /* a key's knob 5..8 */
static inline int tp_dkey(int p)                     /* the kit's key (0..10) a parameter is of, -1 none */
{
    return tp_is_dkey(p) ? (p - TP_DRUM0) / DP_N : tp_is_dknob2(p) ? (p - TP_DRUMX0) / DPX_N
         : tp_is_dfe(p) ? (p - TP_DFE0) / DFE_N : -1;
}
/* an FX track's pick as the store keeps it: TP_ENGINE is the catalog's id (efx.h EF_*) and TP_FXMODE the reverb's mode
 * (fx.h RV_*), apart since the effects list; fx.h's own one-byte pick -- what the kernels and this tree's pages speak
 * -- is the two together (efx_pick). A version 1 project's single byte was that pick, and project.c's converter
 * writes it into these two */
static inline int fx_pick_stored(const uint8_t *par) { return efx_pick(par[TP_ENGINE], par[TP_FXMODE]); }
/* the MIDI engine (EG_MIDI): its knob k 0..7 (TP_E1..E4, TP_X1..X4) from a parameter, -1 none; the parameter
 * holding knob k's CC number (TP_A..TP_R, TP_FA..TP_FR) */
static inline int midi_knob(int p)
{
    return p >= TP_E1 && p <= TP_E4 ? p - TP_E1 : p >= TP_X1 && p <= TP_X4 ? 4 + p - TP_X1 : -1;
}
static inline int midi_cc_par(int k) { return k < 4 ? TP_A + k : TP_FA + k - 4; }
static inline int midi_cc_of(int p) { return p >= TP_A && p <= TP_R ? p - TP_A : p >= TP_FA && p <= TP_FR ? 4 + p - TP_FA : -1; }
#define NMIDI_CC 120                                 /* a knob's CC: 0..119 (120..127 are the channel modes) */
#define NTP_SOUND TP_PLAYER                          /* a preset keeps par[0..TP_PLAYER): the character, the engine's
                                                      * second page (TP_X1..X4) too */

/* the voice modes (append only: a project stores the byte). retrig: mono, every key from silence (LOOM befcf7b);
 * carry: poly, a new chord takes the track's held voices and glides them to its notes, no new attack */
enum { VM_POLY, VM_MONO, VM_LEGATO, VM_RETRIG, VM_CARRY, NVM };
/* the chord id a note-on's tag carries in its top byte (0: no chord), stripped by synth_note_on before any tag is
 * stored: a note-off, the off ledger and a key's release keep the plain tag (TAG_MASK) */
#define TAG_CID_SHIFT 24
#define TAG_MASK 0xFFFFFFu
/* a voice a note, poly's voice limit (not the mono family's one voice and its stack) */
static inline int vm_polyphonic(int m) { return m == VM_POLY || m == VM_CARRY; }
/* filter types: lp24 (two state-variable stages, 24 dB, aggressive), ladder (Moog-like, saturating feedback),
 * lp12 (one resonant stage, gentle 12 dB), hp12 (its high-pass), dynamic (drum tracks: low cut, compression,
 * drive, hi cut on the Filter page's four knobs instead of cutoff / res / env / keytrack; on a synth voice a
 * bypass), bp12 (the lp12 stage's band-pass, its peak at unity), lp+bp (the lp12 stage's low-pass with its
 * band-pass mixed in, lp + (bp - lp) * 0.6: h1's ECLIPSE) */
enum { FT_LP24, FT_LADDER, FT_LP12, FT_HP12, FT_BP12, FT_DYNAMIC, FT_LPBP, NFT };   /* (format 14 moved
                                                                           * FT_DYNAMIC last, past bp12: project.c
                                                                           * migrates an older project's TP_FTYPE;
                                                                           * lp+bp, 2026-11-25, appended after it:
                                                                           * no saved project holds 6) */
/* the character stage, per voice after the filter and before the amp and the sends (no memory beyond a few
 * filter states: cheap); a kit's on the kit's summed pair after its bus filter (char_bus: the keys' sends are
 * taken before it, as before the bus filter). amount / tone per type:
 *   drive:   a soft (tanh-like) saturation, the gain made up so the level holds; tone = a low-pass after it
 *            (400 Hz .. 20 kHz: open)
 *   fold:    a sine wavefolder, gain made up; tone = its bias (64 = symmetric; off centre: even harmonics)
 *   crush:   fewer bits and a lower sample rate; tone = which falls (0 the rate only, 127 the bits only)
 *   ring:    a ring modulator, a sine at a ratio of the note (tone: 0.25:1 .. 7:1 in 16 steps); amount = depth (a kit: a
 *            ratio of C4)
 *   tilt:    a tilt EQ: amount = its pivot (150 Hz .. 6 kHz), tone = the tilt (below 64 darker, above brighter,
 *            +-6 dB each side at the ends)
 *   tape:    worn tape: a soft saturation (gain 0.5 .. 8, made up) into a two-pole roll-off (tone: 1.5 .. 18 kHz), and
 *            a wow on the pitch (0.55 Hz, with a 6 Hz flutter a quarter as deep): 2 .. 10 cents by the amount (a kit:
 *            no wow, it has no pitch to bend)
 *   sampler: an old sampler: the voice low-passed, held at a lower rate and fewer bits (amount: 26 kHz and 14 bits ..
 *            11 kHz and 11 bits: a voice sits well under full scale), then its output filter (tone: 2 .. 20 kHz): the
 *            dusty grain, not the crush's rasp
 * mix: dry (0) .. wet (127); at 0 the stage is skipped. The LFO reaches the amount (the voice module's knob 4).
 * (Saved by number: a new type goes at the end.) */
enum { CT_OFF, CT_DRIVE, CT_FOLD, CT_CRUSH, CT_RING, CT_TILT, CT_TAPE, CT_SAMPLER, NCT };
/* the LFO: TP_LSPEED is one knob: 0..7 synced 2/1, 1, 1/2, 1/4, 1/8, 1/16, 1/32, 1/64
 * (counter-clockwise), 8..127 free (clockwise, 0.1..30 Hz). Per type the five values TP_LSPEED / TP_LAMT /
 * TP_LDEST / TP_LX / TP_LX2 mean:
 *   wave:    speed, amount -100..100 % (64 = 0), destination (LD_*: the module synth / envelope / filter / voice,
 *            + LD_FREE for the free-running version), parameter (TP_LX: the module's knob
 *            0..3: the engine's four, attack / decay / sustain / release, cutoff / reso / env / keytrack, volume /
 *            pitch / pan / character (its amount)), shape (TP_LX2: square, sine, ramp, saw).
 *            100 % = the destination knob's whole range; pitch = +-12 semitones.
 *   drift:   speed, amount 0..100 % (unipolar: the offset only adds), destination (LD_*), parameter (TP_LX),
 *            envelope (TP_LX2: fade in / fade out, below)
 *   wobble:  rate, vibrato amount -100..100 % (64 = 0, 100 % = +-1 semitone), volume amount -100..100 % (TP_LDEST,
 *            64 = 0), envelope (TP_LX), shape (TP_LX2: sine, saw, exponential, square, blip)
 *   pump:    source (TP_LSPEED: 0..7 tracks 1-8, 8..9 brain / punch, 10 metronome: DUCK_METRO, 11 a kit's kick: DUCK_KICK), amount 0..100 %,
 *            hold (TP_LDEST, ms), release (TP_LX, ms)
 * Regular (not free): the LFO's phase restarts on every note of the track (drift draws a fresh value too).
 * The envelope knob: 64 = none; below, the LFO fades in from the note over up to 3 s (0 = 3 s, 63 = at once);
 * above, it fades out over up to 3 s (65 = 3 s, 127 = 50 ms). */
enum { LT_OFF, LT_WAVE, LT_WOBBLE, LT_DRIFT, LT_PUMP, NLT };
/* the shared LFO (GLO's LFO page): one for the project, moving the tracks it is routed to. Its knobs live in the
 * conductor track's (AUX_BRAIN's) own LFO slots, unused by it: TP_LTYPE the shape (0 off, 1 + GS_*), TP_LSPEED the
 * rate (0..GL_SYNC_N-1 synced 16 bars .. 1/16, then free 0.02 .. 10 Hz), TP_LAMT the amount (64 = 0, -100..100 % of
 * the destination's range), TP_LDEST the destination (GD_*), TP_LX / TP_LX2 the tracks it moves (T1-T4, T5-T8: a bit
 * each), TP_P1 a kit's sound it moves (0 every one, 1..11 that key: engine.c glfo_kits). It restarts when the
 * transport starts. */
enum { GS_SINE, GS_TRI, GS_UP, GS_DOWN, GS_SQUARE, GS_RANDOM, GS_PUMP, NGS };   /* GS_PUMP (LOOM 1f20d84c): it ducks the
                                                  * tracks it moves on its source's hits, as a track's pump does:
                                                  * TP_LSPEED the source (DUCK_*), TP_LAMT the depth (0..127), TP_LDEST
                                                  * the release (as the track pump's); the volume its destination */
enum { GD_CUT, GD_RES, GD_PITCH, GD_PAN, GD_VOL, GD_SEND1, GD_SEND2, GD_CHAR, NGD };
static inline int glfo_dest(const uint8_t *g)     /* the shared LFO's destination: a pump's is the volume */
{
    return g[TP_LTYPE] == 1 + GS_PUMP ? GD_VOL : g[TP_LDEST] % NGD;
}
#define GL_SYNC_N 9
#define TP_BSNAP TP_X1                           /* the conductor's SNAP (Engine's knob 4): 1 = a diatonic
                                                  * follower's notes go into the scale at degree 0 too; 0 (the
                                                  * default) they play as written until the degree moves */
/* a kit's FIRST NOTE (EDIT's SEL list, LOOM ca220e02, #81): its sounds' MIDI notes, in and out, start there (sound i on
 * the first + i), stored as a signed offset from C1 (36) in TP_X4: upstream's rayon feedback byte, which a kit's engine
 * page does not use here ("-"), and which sound_default makes 0 on every engine, so a project keeps 36. -36..81: notes
 * 0..117, the eleventh at most 127 */
#define TP_KNOTE TP_X4
#define KNOTE_LO (-36)
#define KNOTE_HI 81
static inline int kit_note0(const uint8_t *par) { return 36 + (int8_t)par[TP_KNOTE]; }
#define SY_GLFO_TRK NTRK                         /* the track holding its knobs: the conductor (pattern.h AUX_BRAIN) */
enum { LD_SYNTH, LD_ENV, LD_FILTER, LD_AMP, LD_FREE = 4, NLD = 8 };   /* TP_LDEST: module (LD_AMP: "voice"), + LD_FREE = free-running */
#define LS_SYNC_N 8                                /* TP_LSPEED values below this are synced divisions */
float synth_lfo_hz(int v, float bpm);              /* a TP_LSPEED value's rate: the divisions at the tempo, then 0.1 ..
                                                    * 30 Hz (the effects' LFO rows read it too: efx.h efx_lfo_hz) */
enum { PL_OFF, PL_ARP, PL_STRUM, PL_HOLD, PL_RAND, NPL };
#define NARPSPD 12
#define ARP_1_16 7                                 /* the arp's speed 1/16 (its default) */
#define ARP_STEPS 16                               /* the arp's STEPS, the most (and a new arp's): HITS spread over them */
#define ARP_GATE_LO 1                              /* the arp's shortest gate: 1/127 of its period, ~1 % (TP_AP1 / 127;
                                                    * 5 % was not short enough: the user, 2026-12-05) */
/* arp: P1 speed (1/4D 1/4 1/8D 1/4T 1/8 1/16D 1/8T 1/16 1/16T 1/32 1/32T 1/64), P2 pattern (up, down, bounce (up and down, the
 * ends once), bounce+ (the ends repeated), as played, random, converge (the outer notes inward), diverge (the middle
 * outward)), P3 range 1..4 octaves, P4 hold; its page 2 is
 * TP_AP1..AP4 = gate (ARP_GATE_LO..127: the note's share of the period, ~1..100 %; before upstream's project format
 * 38 short / medium / long, 0..2, read here as they are: no converter, 54), style (off, pedal, thirds, double, skip,
 * swap, hi pedal (pedal on the last note): seq.c arp_style_pos), glide (off low high), stereo (mono narrow wide).
 * strum: P1 roll 0..63 (63 = a note per sequencer step of the track), P2 pattern (up down up-down random), P3 -,
 * P4 hold. random: P1 note %, P2 pitch %, P3 rhythm %, P4 octave span; page 2 is TP_AP1..AP4 = time %, length, vel %,
 * gate % (seq.c rand_notes) */

/* how a value is shown: a number, a percentage, bipolar (64 = 0), a name from the list, semitones, on / off,
 * milliseconds / seconds, the LFO speed (a division or Hz), 00..99 (the engine knobs),
 * Hz / kHz (cutoff), an LFO fade ("in 50 %" / "off" / "out 50 %"), dB */
enum { PK_NUM, PK_PCT, PK_BIP, PK_NAMES, PK_SEMI, PK_SWITCH, PK_MS, PK_HZ_SYNC, PK_NN, PK_HZ, PK_FADE, PK_DB,
       PK_BIPST,                                   /* semitones about 64: "+3 st" */
       PK_DMS,                                     /* a drum key's time: 0 = 0 ms, else as PK_MS */
       PK_DECAY,                                   /* the same, 127 = "off" */
       PK_LAGMS,                                   /* 0..127 = 0..60 ms */
       PK_FADER,                                   /* a track's level: dB by tp_level_gain, 0 = "off" */
       PK_CENT,                                    /* cents about 64: "+12 ct" */
       PK_LOWCUT };                                /* 0 = "off", else 20 Hz * 2^(v * 6.64 / 127) */
typedef struct {
    name_t name;                      /* short, as on the knob row (<= 8 chars) */
    uint8_t lo, hi, def;
    uint8_t kind;                     /* PK_* */
    names_t names;                    /* PK_NAMES */
} tp_info_t;
const tp_info_t *tp_info(int p, int engine);        /* engine: the track's (TP_E1..E4 names depend on it) */
void tp_text(int p, int v, int engine, char *num, char *unit);   /* the value as the screen shows it (<= 15, <= 4;
                                                             * buffers at least 16 and 5 bytes, including NUL) */
/* the same, knowing the whole track: the player's knobs (TP_P1..P4) and the LFO's fields (TP_LAMT, TP_LDEST,
 * TP_LX) take their names, ranges and kinds from TP_PLAYER / TP_LTYPE */
const tp_info_t *tp_info_par(int p, const uint8_t *par);
void tp_text_par(int p, int v, const uint8_t *par, char *num, char *unit);
/* the LFO's targets (wave, drift) in the order KNOB 4 turns through them: place i's module and control (TP_LDEST's
 * LD_*, TP_LX) and its name, 0 when the track has none there */
#define NLFO_TARGET 26
text_t lfo_target_at(const uint8_t *par, int i, int *mod, int *lx);
void sound_default(uint8_t *par, int engine);       /* par[NTP] for a fresh track of this engine */
/* E1 as a *stored* sound has it, read as the panel's position (2026-11-21, the `1bit` position's drop): a byte 4, which
 * named `step` in E1's five-position list, is `step` (3) now, and every other lofi byte is held to 0..3. Where a stored
 * sound enters a track - a user preset, a project, the dump that prints them - and never to a factory preset, which
 * carries the new list already. Idempotent: a byte 3 is `step`, so a STEP sound saved from now on loads as itself. */
uint8_t lofi_e1_load(int engine, int e1);
/* the Character page's picture of the stage (no state): per type the curve at u. drive, fold and off:
 * the transfer, the output for an input u (-1..1); crush: a cycle of a sine (u 0..1) as it comes out, held and
 * quantised; ring: two cycles of a sine (u 0..1) ring-modulated (its peak at 1); tilt: the response in dB / 6 from 50 Hz
 * (u = 0) to 20 kHz (u = 1). The mix is in it. */
float char_picture(const uint8_t *par, float u);
/* the character's stage on a summed pair: a kit's (engine.c, after its bus filter) and a track's Insert 1 (the effects
 * list's place: efx.c efx_slot_run's char_bus, the track's five level-dependent types), n samples in place. The ring's
 * sine is at KIT_RING_HZ times the tone's ratio (C4: the kit is tuned to C) -- a track's ring runs on the voices at each
 * note's pitch instead (char_prep), so it never reaches here. A zeroed chbus_t is a fresh one. `mix` is the stage's dry
 * and wet (0..127) and is the caller's, not par's: the effects list's slot mixes outside the stage and asks for it wet
 * whole (127), and a kit's slots are shed like any track's (the overload guard's ladder, efx_slot_shed) */
#define KIT_RING_HZ 261.63f
typedef struct {
    float cx[8], cz[8], cin[2];
    uint8_t type, cin_type;
} chbus_t;
void char_bus(chbus_t *c, const uint8_t *par, float *l, float *r, int n, int mix);
#ifdef PLAT_HOST
int synth_char_voiced(int type);              /* the voice path has a loop for this type (synth.c char_voice) */
#endif
/* the Engine page's picture of the organ: the six drawbars' levels (16' 8' 4' 2 2/3' 2' 1 1/3', 0..1, the loudest 1) that
 * stops and pedal set (organ_prep's registration) */
/* a track's level (TP_LEVEL) as a gain: a fader's law, cubic (60 dB over 0..100: half way -18 dB), 100 = 0 dB,
 * 127 = +6.2 dB, 0 = off. The drums and the FX returns take it as is; the synth's voices with 100/127 under it
 * (their headroom: synth.c) */
static inline float tp_level_gain(int v)
{
    float x = (float)v * 0.01f;
    return x * x * x;
}
/* a pan of -64 .. 63 (TP_PAN less its middle, and what moves it) as -1 .. 1: both ends all the way. (ours: not held to the
 * ends here, a key's own place joins it first) */
static inline float tp_pan_pos(float p) { return p * (p < 0.0f ? 1.0f / 64.0f : 1.0f / 63.0f); }
static inline int tp_bend_semi(int v) { return v >= 8 ? 12 : v; }   /* TP_BEND as semitones */

/* factory presets: the sound part of par[], and its roles: the main one (what it is for: the PRESETS message says it,
 * "PAD 3/16", and tools/render_presets.sh --roles plays each as it is used) and maybe a second, another part it plays
 * well: Band lists it under both. In their engine's order, as many as an engine has */
enum { RL_BASS, RL_LEAD, RL_PAD, RL_KEYS, RL_PLUCK, RL_BELL, RL_STAB, RL_STRINGS, RL_BRASS, RL_VOICE, RL_CHORD, RL_FX,
       RL_DRUM, RL_LOOP, NRL };
NAMES_EXT(RL_NAME, NRL);            /* "bass", "lead", ... */
#define PRESET_NAME 12                            /* a name and its 0 (app.h NAME_LEN) */
typedef struct {
    char name[PRESET_NAME];
    uint8_t par[NTP_SOUND];
    uint8_t roles;                                /* RL_* in the low four bits, RL_2ND in the high four: read by
                                                   * role_main, role_2nd and role_has alone */
} preset_t;
#define RL_2ND(r) (((r) + 1) << 4)                /* a second role as roles keeps it (0: none) */
_Static_assert(NRL <= 15, "preset_t.roles holds every role, and a second one's none");
static inline int role_main(int roles) { return roles & 15; }              /* the main role */
static inline int role_2nd(int roles) { return (roles >> 4) - 1; }         /* the second; -1 none */
static inline int role_has(int roles, int role) { return role_main(roles) == role || role_2nd(roles) == role; }
#if FM1B_RES
/* the app: the presets packed in the resource region's run B (app/presets.c), a few built in without it */
#include "presets_meta.h"                         /* build/app/gen: NPRESETS_ALL, PRESETS_LEN, PRESETS_CRC */
#define NPRESETS ((int)NPRESETS_ALL)
void presets_find(void);                          /* the region's presets, found again (boot, app_ui_init) */
#else
extern const preset_t PRESETS[];                  /* (the DSP's host tests and tools: the table itself) */
extern const int NPRESETS;
#endif
/* factory preset k (0 .. NPRESETS - 1), copied out to the caller: the app reads every preset through these, never
 * PRESETS[] (the DSP's host tests and tools read the table). The first three cost little, so a walk filters with them;
 * a name costs its group's names before it, unless they were just read in order, and preset_get as many sounds */
int preset_eg(int k);                               /* its engine, or -1 when this build does not have it */
int preset_inst(int k);                             /* on h1 its instrument (TP_X1), else 0 */
int preset_roles(int k);                            /* its roles byte (role_main ...) */
char *preset_text(int k, char *name);               /* its name into name[PRESET_NAME], "" when not there; returns it */
int preset_get(int k, preset_t *p);                 /* all of it into *p: 1, or 0 and zeros when not there */
int preset_first(int engine);                       /* the first preset of an engine, -1 */

/* --------------------------------------------------------------- voices --- */
/* performance state per track, written by the sequencer / punch-in FX, read by the voices each chunk */
typedef struct {
    int16_t pitch_c;                  /* cents, from bends, ramps, punch octave */
    int16_t cut;                      /* filter cutoff offset, -127..127 */
    int8_t pan;                       /* pan offset */
    uint8_t mute;                     /* bit 0 silent (the punch's mute, the Mix page's: the voices keep running, their sends
                                       * off too); bit 1 wet only (the Mix page's: the dry faded off the bus, the sends on) */
    uint8_t send1, send2;             /* send offsets 0..127 (punch delay / reverb up) */
    uint8_t long_tail;                /* drums: decay x4 */
    uint8_t hp;                       /* high-pass 0..127 (the punch filter on drums; the engine also tells the
                                       * drumline's dynamic filter); the synth may ignore it */
} perf_t;

typedef struct synth synth_t;         /* opaque: dsp/synth.c */
/* what lifts a quiet signal after the voices, told when it moves (engine.c lift_tell), between stretches: the master, FX 1,
 * FX 2. While it does, the voices that reach it (all of them; those of a track sending there) keep the -80 dB end of a
 * release and the whole 6 ms of a steal */
enum { SL_MASTER = 1, SL_FX1 = 2, SL_FX2 = 4 };
void synth_lift(synth_t *s, int what);
void synth_glfo_restart(synth_t *s);              /* the shared LFO from its start (the transport started) */
float synth_duck_now(const synth_t *s, int trk);     /* a track's pump: how far it ducks now, 0..1 (its LFO page) */
float synth_glfo_now(const synth_t *s);            /* its value now, -1..1 (the page's picture) */
/* a MIDI track's own LFO now (engine.c sends it as CCs, pitch bend and CC 7): its type (LT_*), destination (a knob,
 * TP_E1..E4 / TP_X1..X4, LD_PITCH for the bend, LD_NONE), offset (knob units, +-127), vibrato (cents), gain (wobble's
 * or the pump's, 1 = none), and its fade's seconds in and out from a note (0 none). Upstream f8bdcca4 */
typedef struct { int16_t type, dest; float off, cents, gain, lf_in, lf_out; } synth_mlfo_t;
void synth_midi_lfo(const synth_t *s, int trk, synth_mlfo_t *o);
static inline int midi_lfo_knob(int lx) { return lx < 4 ? TP_E1 + lx : lx < 8 ? TP_X1 + lx - 4 : LD_PITCH; }   /* (TP_LX) */
#ifdef PLAT_HOST
#define SYNTH_BYTES 27440 /* (the tail pool's TAIL_N x 492 B in it, and tail_keep, 8 with its padding)
                          * the host's 8-byte pointers: the voices' own (16 x 8 B, voice_t's last member) and the
                          * plan's wt and sets (2 x 8 B, voice-path ownership spec 4) on the device's room below
                          * (22,656 B measured with the first; 22,672 with both, wherever the plan holds them),
                          * then INK's two 4-byte words (96 B on the device): voice_t.h1_last pads the host's
                          * voice to 656 B, hence the host's 160; the post cost as the device's, 64 B;
                          * fresh_m's plan half (8 x 4 B) is the host's 32 (the voice's takes its 4 B
                          * own-pointer padding); Insert 1's six, 96 B as the device's;
                          * vsnd's 4 B, 8 with the padding; the plan's voice
                          * set-up as the device's, the voice padded to 624 B */
#else
#define SYNTH_BYTES 27288 /* room for the struct (checked at compile time in synth.c, no margin): the tail pool's
                          * TAIL_N slots (492 B each, 8 B of grp, 8 B with tail_keep and tail_shut) and 23,340 B, 17,736 B of it state --
                          * the tracks' locks, Insert 2's ten a track among them, and each track's per-stretch
                          * set-up key (synth.c DK_N, 84 B: the words its derive reads, and VK_N, 36 B: the smaller
                          * set a held voice reads) -- and the sixteen slots of
                          * the tracks' two inserts (3,456 B: EFX_SLOT_BYTES a slot, 216 since the place's
                          * filter page reached the character stage), and INK's two words: a track's stroke
                          * (trk_ctl_t.h1_last, 8 x 4 B) and its capture at a note (voice_t.h1_last, 16 x 4 B),
                          * 96 B -- less the 24 B the device's struct already had as padding. The stroke's
                          * instrument stamp (trk_ctl_t.h1last_inst, 8 x 1 B) costs nothing: trk_ctl_t is 268 B
                          * with it, as without. The post cost (post_m, a float in each track's trk_plan_t and
                          * trk_sink_t: 2 x 8 x 4 B) adds 64 B; fresh_m 96 B (16 x 4 B in the voices, 8 x 4 B in
                          * the plan), so this room and the host's 22,928 stood; Insert 1's six (landing 3 of 90)
                          * add 6 B a track to lock2 and 6 B to the set-up key: 96 B, both rooms; the
                          * kits' key (synth.c KK_N, 24 B a track): 192 B, both rooms; the plan's eight engine
                          * knobs (trk_plan_t kb): 64 B, both rooms; the set of sounding voices (vsnd): 4 B;
                          * the plan's voice set-up (voice_plan_t, 92 B a track: 736 B) in place of each
                          * voice's record of the envelope knobs and two unused fields (36 B a voice: 576 B) */
#endif

void synth_init(synth_t *s, uint8_t (*par)[NTP]);   /* par: the tracks' parameter arrays, NTRK + 1 of them (the conductor's, SY_GLFO_TRK: the shared LFO) */
void synth_tempo(synth_t *s, float bpm);
/* notes: tag identifies a note for its off (the sequencer uses the step, the keys the key) */
void synth_note_on(synth_t *s, int trk, int note, int vel, int glide_ms, uint32_t tag);
void synth_note_off(synth_t *s, int trk, uint32_t tag);
#ifdef PLAT_HOST
int synth_held_trk(const synth_t *s, int trk);
#endif
void synth_trk_held(const synth_t *s, int trk, uint32_t m[4]);   /* the pitches the track's voices hold (bit n: note n) */
void synth_all_off(synth_t *s, int trk);            /* -1: every track */
void synth_choke_all(synth_t *s);                   /* every voice let go and gone in ~4 ms, its release whatever it
                                                     * is (the panic: SEL + PLAY, ALL NOTES OFF) */
void synth_cut(synth_t *s);                         /* every voice silent at once, its state cleared (the engine's
                                                     * recovery from a NaN in the mix) */
void synth_bend(synth_t *s, int trk, int cents);    /* performance bend (the bend component, MIDI) */
perf_t *synth_perf(synth_t *s, int trk);            /* the track's performance state (write from the interrupt) */
#ifndef LOCK_NONE
#define LOCK_NONE 0xFFu               /* seq/pattern.h's: no lock */
#endif
#define ENV_HI 146                    /* the envelopes' attack, decay and release (amp, filter): to ~40 s (127: 10 s, as
                                       * before; past it by hand: a CC and the dice reach 127) */
void synth_lock(synth_t *s, int trk, int param, int val);   /* a parameter lock in effect (LOCK_NONE: the knob's) */
#define DUCK_METRO 10                 /* the pump's source numbers: 0..7 tracks, 8 brain, 9 punch, 10 the metronome */
#define DUCK_KICK 11                  /* 11 any kit's kick (its first key, or a key on the kick model: the master's
                                       * PB_KICK; #53) */
void synth_duck_trigger(synth_t *s, int src);      /* a hit on a duck source (0..7 tracks, 8..9 brain / punch,
                                                    * DUCK_METRO the metronome): duck LFOs listening to it drop */
/* a block: synth_prepare(n) once (the tracks' LFO, tremolo and duck values for every chunk boundary inside
 * the next n frames, n <= 512, and the meters), then synth_render_trk a track (the drums group's, on the first core)
 * and synth_take_voice a voice (below: the queue's two cores), each into that core's own sinks (n <= SYN_BUS; the
 * host's synth_render, any n, in pieces, and its synth_render_on, a range): a render touches only its voices' state, so
 * 0..8 on one core and 8..16 on the other may run at once.
 * Notes, locks, bends and perf writes happen between blocks (the command queue), never during a render.
 * Every voice must be rendered each block, with the n given to prepare. */
void synth_prepare(synth_t *s, uint32_t n);
#ifdef PLAT_HOST
/* (the host's: the synth's own tests and tools; no device caller) render n frames (any n; chunks inside): dry L/R and
 * the two sends (mono), added into the buffers as floats -- summed first in integer sinks of its own at the melodic
 * group's scales (FQ_GRP, FQ_SND) and settled, as the engine's group. v0..v1 is the range of voices to render, through
 * synth_render_on */
void synth_render(synth_t *s, int v0, int v1, float *l, float *r, float *s1, float *s2, uint32_t n);
#endif
/* track trk's whole group -- every voice j with grp[j] == trk + 1, by index, from its lead -- into a group's sinks k,
 * on core (0 the first, 1 the second), n <= SYN_BUS frames: one synth_bus_out a track. k->q != 0: the integer sinks
 * (fixq.h), settled by the caller after its join; 0: float buffers, added as today (the drums' group; a host test's
 * own). No-op when the track has no lead (lead[trk] < 0). Not a sounding test: a track ringing out on Insert 2 is led
 * by a borrowed silent voice (synth_prepare), and renders as it did. The device's only range render was this one, for
 * the drums group; it is a track's render now, in the flash (one call a track, its loops voice_render's) */
void synth_render_trk(synth_t *s, int core, int trk, const fq_sink_t *k, uint32_t n);
#ifdef PLAT_HOST
/* (the host's: the synth's own tests and tools; no device caller) the voices v0..v1, each track's whole group at its
 * lead, into a group's sinks k on core, n <= SYN_BUS frames -- synth_render_trk a track, the free voices (on no bus)
 * silent and only moved on, as synth_idle moves one */
void synth_render_on(synth_t *s, int core, int v0, int v1, const fq_sink_t *k, uint32_t n);
#endif
/* each core's track sink (the USB audio input's track channels, engine.c): while p is set, each track that core renders
 * also adds its bus's output (the joined pair, with the level but before the pan's split: L + R, over the centre's two
 * gains), times k, into the 16-bit sample of its track: frame f of the render's n at p + f * stride (f < run), else
 * p2 + (f - run) * stride, plus the track. One sink a core, so one writer a sample */
typedef struct { int16_t *p, *p2; uint32_t run, stride; float k; } synth_tap_t;
extern synth_tap_t synth_tap[2];
/* the track bus (docs/superpowers/specs/2026-11-29-one-effects-list-design.md: "Both inserts are bus stages"):
 * a track's sounding voices sum into one pair per core, the level multiplies that pair once and the two sends are
 * tapped after it, so a stage between the sum and the gains feeds the sends. The pair is reused per track (not per
 * track: 2 cores x 2 sides x SYN_BUS in the struct). synth_order queues every voice, a track's together; the cores
 * take them one claim at a time (synth_take_voice, below), each into its own pair, and synth_bus_out applies the gains
 * once a track. synth_render_trk renders a track whole (the drums group's, one call a track; the host's tools render a
 * range of them through synth_render_on).
 * A render is at most SYN_BUS frames (synth_render_trk's; the host's synth_render goes in pieces). SYN_BUS must equal
 * APP_BLOCK (both 256 frames): the bus pair is one core's, so a block longer than SYN_BUS would truncate a track's bus
 * at its pair -- the engine's block is the bus's unit, not a limit it may grow past. */
#define SYN_BUS 256u
void synth_bus_begin(synth_t *s, int core);          /* clear this core's pair for the next track */
void synth_bus_out(synth_t *s, int core, int trk, const fq_sink_t *k, int n);
                                                     /* the level and the sends, into the group's sinks k (integer adds
                                                      * through fq_put at k->q / k->qs, its range flagged once a call;
                                                      * float adds when k->q is 0): this core's pair, whole -- a track
                                                      * both cores rendered is joined first (synth_join_begin), so the
                                                      * gains apply once */
/* the voice queue (data-centric render spec 1.5): the cores' items are voices, a track's together, each core taking from
 * its end. synth_take_voice renders voice vi into core's pair -- cleared first when the pair holds no track (a posted
 * pair holds the last track's settled floats, never added to) -- and with post joins the track into k (synth_bus_out):
 * the core took the track's innermost voice, so every voice of it was this core's. Queue items only: every voice of a
 * group (a free voice is synth_idle's). A pair still holding another track is a queue that was not contiguous: the
 * host aborts, the device clears it. The one track both cores hold, after the wait on the first core:
 * synth_join_begin adds the second core's pair into the first's -- copied in, the first given its track, if it held
 * none, so the voices both gave back, rendered next through synth_take_voice, add to it -- and releases the second's;
 * then synth_join_post posts the first's track into k, 1 if it held one. Two different tracks held: the host aborts, the
 * device posts the first's into k before it moves the second's in. Integer adds (fq_add): the sum is the same
 * whichever core rendered which voice, in whatever order */
void synth_take_voice(synth_t *s, int core, int vi, const fq_sink_t *k, uint32_t n, int post);
void synth_join_begin(synth_t *s, const fq_sink_t *k, uint32_t n);
int synth_join_post(synth_t *s, const fq_sink_t *k, uint32_t n);
void synth_stretch_end(synth_t *s);                  /* once a stretch, on the first core, after every voice of it has
                                                      * rendered: which voices still sound, for the notes and the
                                                      * set-up up to the next render */
int synth_held(const synth_t *s, int core);          /* the voices in core's pair not yet posted (0: it holds no track) */
void synth_drop_pair(synth_t *s, int core);          /* (the fault path) core's pair forgotten, nothing of it posted */
/* a pair is cleared where a track begins in it, never by the stretch's set-up: by a track's first take
 * (synth_take_voice, the pair holding no track -- bus_trk 0xFF, as every post and synth_drop_pair leave it) and by a
 * range render's synth_bus_begin. So a pair may hold anything between tracks: the first core's is the drums' scratch
 * (synth_kit_scratch) until the first core's first pair use (engine.c render_sub; tools/lint_split_ready.py) */
/* the track voice vi belongs to this block (its group's, else the track it last played), -1 none */
int synth_voice_trk(const synth_t *s, int vi);
/* the track whose group holds voice vi this block, -1 a free voice: the engine's drums group takes its tracks' voices
 * (synth_order's items) out of the cores' queue */
int synth_voice_grp(const synth_t *s, int vi);
/* a track's two inserts (the effects list's places): the slot the design's Insert 1 (which 0) or Insert 2 (1) runs, its
 * state in this struct's memory. A zeroed slot is a fresh one (nothing picked, no run). A synth's run on the track's bus,
 * after its voices and before its level and its sends (synth_bus_out); a kit's, on its summed pair, after its bus
 * filter (synth_kit_slots, the engine's drum_slots). Insert 1 is any effect of the catalog (landing 3 of 90): its ten
 * are TP_CTYPE, TP_S1MODE, TP_CAMT, TP_CTONE, TP_S1K3, TP_CMIX, TP_S1X1..X4, read where they are (synth_prepare), and a
 * `voice` entry there (ring, tape) runs in the voice path and is no bus stage */
efx_slot_t *synth_slot(synth_t *s, int trk, int which);
/* a kit's two slots (the engine's copy of its bytes, epar[trk], its locks in it): told once a stretch, run on its summed
 * pair, kept rendering while they ring (a block that renders only for the tail -- synth_kit_ring with the kit not
 * sounding -- runs Insert 2 alone, and Insert 1 too while it rings out, as a synth track's tail). Insert 1 from its ten
 * (TP_CTYPE .. TP_CMIX and TP_S1MODE .. TP_S1X4), Insert 2 from TP_I2*, ring and tape stages on the pair; own (the
 * project's bytes, ppar[trk]) for a named extra of either insert's effect, which takes no lock (no_lock) */
void synth_kit_set(synth_t *s, int trk, const uint8_t *par, const uint8_t *own);
void synth_slots_kit(synth_t *s, int trk);   /* (engine.c) the kit path wrote this track's slots: its cached set-up is stale */
void synth_kit_slots(synth_t *s, int trk, float *l, float *r, const float *kick, int n);
int synth_kit_ring(synth_t *s, int trk, int sounding, int n);   /* 1: render the kit this block (n frames) */
int synth_kit_hears(synth_t *s, int trk);                    /* 1: a slot of the kit's hears the kicks (its wanted or running effect) */
float *synth_kit_scratch(synth_t *s);                           /* n frames free during the drums: the kicks' feed */
int synth_order(const synth_t *s, int8_t *ord, uint8_t *r0, uint8_t *r1, uint32_t out);
                                                    /* the cores' queue (engine.c): every grouped voice, a track's
                                                     * together and descending by index, the tracks in the valley (the
                                                     * dearest at both ends, the lightest at the middle; order_dev);
                                                     * how many (the simulator: the tracks by their lead's index, the
                                                     * highest at the bottom). out: the tracks the caller takes out of
                                                     * the queue after (the drums group, bit a track): queued, but not
                                                     * in the lanes' totals. Each item's runs, the claims' (spec 4.7
                                                     * item 3): r0[i] its track's items from the track's lowest index
                                                     * up to i (1 at its lowest), r1[i] from i up to its highest (1 at
                                                     * its highest) */
void synth_idle(synth_t *s, const int8_t *ord, int nord, uint32_t n);   /* the voices not in it moved n frames on */
int synth_sounding(const synth_t *s, int v0, int v1);          /* a voice in the range is sounding */
int synth_voices_used(const synth_t *s);
/* the Engine page's waveform: track trk's voices (-1: none) summed as they leave the voices (before the pan: left and
 * right averaged; before the sends), at half the rate (SCOPE_RATE: a pair of samples averaged), oldest first, and the
 * pitch of its lowest sounding note in Hz. A read gives the last SCOPE_SHOW at most (the stretch being rendered left
 * out), and how many; 0 when none of the track's voices sounds. Each core sums its voices into a ring of its own
 * (no shared writes); a read adds the two. From the main loop: racy, for the screen only */
#define SCOPE_LEN 512                    /* (each core's ring; 512 on 2026-11-03, 1024 once meng_v went to the pool,
                                          * 512 again 2026-11-04: the room for the kit the cores share, engine.c d2_*) */
#define SCOPE_SHOW (SCOPE_LEN - 129)     /* (a stretch, 256 frames at most, is 128 of them: two periods down to ~115 Hz) */
#define SCOPE_RATE 22050
void synth_scope_track(synth_t *s, int trk);
int synth_scope_read(int16_t *dst, int n, float *hz);
void synth_limit(synth_t *s, int max_voices);                  /* the overload guard: fewer voices */
int synth_lock_value(const synth_t *s, int trk, int param);   /* a lock's value now, -1 none (the UI's dot) */
/* MOD VIEW (pages.c): the modulation inside one track's newest sounding voice, for the screen. The UI names the
 * track (trk; 0xFF none: nothing is written), synth_prepare writes the rest once a block, of the track it was
 * written for (of; none of its voices sounding: the free-running LFO and the shared LFO alone, stages 0). No lock:
 * a torn read draws one odd frame (the wavetable tuple below is the one part that is sequenced instead). cut / tick:
 * the cutoff as the voice has it and as it is without its filter
 * envelope, absolute in the knob's units (0..127) — the voice's own numbers when one sounds (so no second arithmetic
 * can disagree with the sound), the two LFOs' otherwise.
 * lp / gp: the parameter the track's LFO / the shared LFO moves (-1 none, or not now), by loff / goff now (the
 * knob's units); ast / fst: the amp / filter envelope's stage (0 off, 1 attack, 2 decay, 3 sustain, 4 release), alv /
 * flv their levels 0..1.
 * mp / moff (landing 6b): the parameter each mod envelope moves now (-1 none, or it adds nothing) and what it adds in the
 * knob's units (the cutoff's: mp TP_CUT and moff 0 — cut and tick are the voice's own fco, which the envelope has moved
 * already, so adding it would count it twice); mst / mlv: its stage and level for the Mod Env pages' dot (0 and 0 unless
 * it runs: a target on this engine). They are written inside fr_seq's window with the picture's tuple, so the copy
 * holds one moment's of them.
 * fr_table .. fr_rate, fr_ok: the wavetable engine's picture (pages/draw_engine.c pic_wave): the table wt_prep clamped, the scan's
 * frame position over the table's travel (0..1, so pic_wave's reads take no scale of their own), and the three values
 * wt_prep made for the drawing — the phase's warp point, the ripple's depth and its rate relative to the note's one
 * cycle — read out of the voice's own ex[4], ex[6] and ex[5] / ex[0], never re-derived from the knobs. fr_ok says they
 * are that voice's: 0 is the panel's bytes, and never a mix. They are one choice of voice (the same one cut and the
 * envelopes come from), published only for a frames voice this engine configured and owns — a note that started inside
 * a block has no block of its own yet (fresh's second bit: its first configuration is due in the render), and its slot's
 * floats are the previous occupant's, even when that occupant was this engine on another track. fr_seq is odd while they
 * are being written and even once they have settled: mod_publish is the only writer, and synth_mod_snapshot is the one
 * reader */
typedef struct {
    float cut, tick, loff, goff, alv, flv;
    float fr_table, fr_scan01, fr_warp, fr_depth, fr_rate;
    float moff[2], mlv[2];
    int16_t lp, gp, mp[2];
    uint8_t trk, of, ast, fst, fr_ok, mst[2];
    uint32_t fr_seq;
} synth_mod_t;
extern volatile synth_mod_t synth_mod;
/* the screen's copy of synth_mod, taken whole: fr_seq is odd while mod_publish is writing the picture's tuple and even
 * once it has settled, so a copy is taken, its two sequence reads compared, and taken again once if a publication ran
 * through it (see synth.c: only a copy whose reads agree is committed, so the screen is never left with one moment's
 * table and another's warp point). No lock: the audio thread never waits for the screen */
void synth_mod_snapshot(synth_mod_t *dst);
void synth_load_hint(synth_t *s, uint32_t pct, int slack);   /* the last block's load, %, and whether the output ring
                                                              * keeps a spare block: the note-start check */
int synth_trim_tail(synth_t *s);                              /* the guard's over budget: end the quietest release tail
                                                               * with retrig's 4 ms fade (never a held note); 1 trimmed,
                                                               * 0 none (or LOAD_TRIM 0) */
extern uint32_t synth_load_steals;                            /* notes that took a sounding voice by the load check */
extern uint32_t synth_load_trims;                             /* release tails the guard trimmed (synth_trim_tail) */
/* the note-start check's line (synth.c load_add, find_voice): LOAD_ADMIT % with no output ring, LOAD_ADMIT_RING with
 * the ring's spare block, a voice priced at its track's cost times LOAD_SHARE. Part 3's pieces (core balance and
 * admission spec 7), each one constant so the unit round's candidates build from one commit: LOAD_PRICE_START 1 prices
 * a start at max(cost_m, fresh_m) (0: cost_m, and fresh_m neither measured nor folded); LOAD_TRIM 1 lets the guard's
 * over-budget block trim a release tail (0: synth_trim_tail does nothing) */
#define LOAD_ADMIT 80.0f
#define LOAD_ADMIT_RING 80.0f
#define LOAD_SHARE 0.6f
#define LOAD_PRICE_START 1
#define LOAD_TRIM 1
/* what voice vi costs to render, in rough units for the cores' split (engine.c split_at): 0 silent; on the FM-1 the
 * voice's measured time (its track's profiled cost, cost_m), so every engine is costed from its first block with no
 * model; the host's 4 a sounding voice is a fixture for the split tests */
int synth_voice_cost(const synth_t *s, int vi);
void synth_tails_keep(synth_t *s, uint32_t trks);   /* the tracks (a bit each) whose released notes keep their voices: the
                                             * project can put on them what a tail doesn't follow (tail.h). From bit 8, a bit
                                             * each: those where it can move the damper, the release or the octave, whose
                                             * decaying hybrid notes wait for their partials' last rate */
void synth_tails_shut(synth_t *s, int shut);        /* the guard has shed: no note moves to a slot; those there ring on */
extern volatile uint16_t synth_peak[NTRK];                     /* per track meters, Q14, decaying (UI) */
/* the hardware profiler's row for this engine (dsp/bench.h, XY_BENCH: dsp/bench.c asks it, and that translation unit
 * passes it synth_wt through this function, so a bench program calls res_base() first): the wavetable kernel as a
 * voice drives it, with the scan still (moving 0) or rising with ripple at the note's rate (moving 1) */
float synth_bench_frames(int moving);
/* the profiler (samples.c SB_PROF, tools/perf_read.py): the time each voice took, by its engine, in synth_clock's
 * units (engine.c sets it: plat_cycles; none, no timing; read by synth_prepare, so a change reaches the renders after
 * the next prepare), running totals (wrapping) for each half of the pool: [0] the first core's voices, [1] the second
 * core's; [.][NENGINE] every voice's control-rate work (voice_chunk) */
extern uint32_t (*synth_clock)(void);
extern volatile uint32_t synth_prof[2][NENGINE + 1];
extern volatile uint32_t synth_vworst[2][3];   /* the slowest voice, one triple a core: [core][time, engine, frames] */
/* each voice's time this block, in synth_clock's units, and what it was (engine | 32 started this block | 64 core 1 |
 * 128 sounded): the voice's own (synth.c voice_own_t), cleared at each block's start (engine.c, the audio interrupt)
 * and read on the worst block's path */
void synth_vstat_clear(void);
uint32_t synth_vblk_of(int vi);
uint32_t synth_tblk_of(int core);                /* the tail pool's slots' time this block on that core */
uint8_t synth_vinfo_of(int vi);
/* the probe build (XY_VPROF=1 in the build's environment: tools/gen_build.py; the host: -DXY_VPROF=1), never
 * installed to play on: each engine's voice time split, in synth_clock's units, per core (docs/superpowers/plans/
 * 2026-11-18-shared-voice-path.md). VP_ENG the engine's run, VP_SUB the sub-block set-up, VP_LOOP the filter, the
 * character and the outputs (inside synth_prof[.][e]); VP_CFRESH / VP_CHELD voice_chunk for a fresh voice and a held
 * one (inside synth_prof[.][NENGINE]). synth_vp_mask: a saving's bit set turns it off, so one binary measures it on
 * and off (samples.c SB_PROF part 8) */
#ifndef XY_VPROF
#if !defined(PLAT_HOST) && defined(__has_include)
#if __has_include("loom_build.h")
#include "loom_build.h"
#endif
#endif
#ifndef XY_VPROF
#define XY_VPROF 0
#endif
#endif
#if XY_VPROF
enum { VP_ENG, VP_SUB, VP_LOOP, VP_CFRESH, VP_CHELD, VP_N };
extern volatile uint32_t synth_vprof[2][NENGINE][VP_N];
extern volatile uint32_t synth_vp_mask;
#endif
/* the insert probe (XY_INSPROF=1: tools/gen_build.py; the host: -DXY_INSPROF=1), never in an installed build: ticks of
 * synth_clock, INSP_K a track -- Insert 1, Insert 2 (a kit's two together, here), the whole post, and when its last post
 * began (the clock twice over, the core in the low bit) -- then the two lagged sends'. A track is one core's at a time,
 * so no count has two writers; read through samples.c SB_PROF parts 10 (totals) and 11 (the slowest block's) */
#ifndef XY_INSPROF
#define XY_INSPROF 0
#endif
#if XY_INSPROF
enum { INSP_I1, INSP_I2, INSP_POST, INSP_AT, INSP_K };
#define INSP_N (INSP_K * NTRK + 2)
extern volatile uint32_t synth_insprof[INSP_N];
#endif
#ifdef SYNTH_COUNT
void synth_count_flush(const char *label);   /* (host) the counts since the last flush, on stderr, then zero */
#endif
/* a track's MIDI channel (0..15) from its TP_CHAN: notes and CCs go out on it, and come in on it */
#define TP_CHAN_MAX 33                                   /* (channel 16, on) */
static inline int tp_midi_ch(const uint8_t *par, int t)
{
    int c = par[TP_CHAN] >> 1;
    return (c ? c - 1 : t) & 15;
}

#ifdef PLAT_HOST
#include "spike/spike.h"                    /* (host only) the engine spikes: the hook below, tests/host, bench
                                         * (XY_BENCH), tools/render_par */
extern const spike_t *synth_spike;            /* set: every EG_HYBRID voice plays this instead of the hybrid */
/* Landing 7c: synth_test's tap and injection of a voice's raw engine output (a sub-block at a time, before the low cut):
 * the tap copies it to synth_host_raw (its sub-blocks' lengths to _k, counts _n and _nk, SYNTH_HOST_RAW_MAX samples at
 * most); the injection replaces it from synth_host_inj. */
#define SYNTH_HOST_RAW_MAX 15360u
extern float *synth_host_raw;
extern uint8_t *synth_host_raw_k;
extern uint32_t synth_host_raw_n, synth_host_raw_nk;
extern const float *synth_host_inj;
extern uint32_t synth_host_inj_n;
int synth_host_order_dev(const synth_t *s, int8_t *ord, uint8_t *r0, uint8_t *r1, uint32_t out);
                                              /* the device's synth_order, its runs too, on the host (synth_test) */
extern int synth_host_tails;                 /* the tail pool's slots in use (host.c LOOM_TAIL_N; tail.h) */
extern uint16_t synth_host_solo;              /* the host's stems (host.c LOOM_SOLO): bits 0-7 tracks, 8 / 9 FX 1 / 2 */
/* the engine a voice plays, or -1 when the voice is not sounding */
int synth_host_voice_engine(const synth_t *s, int vi);
/* a voice's amp and filter envelope levels (0..1; 0 when it is not sounding): the retrigger floor's tests */
float synth_host_voice_amp(const synth_t *s, int vi);
void synth_host_set_cost(synth_t *s, int vi, float x);   /* a voice's measured cost (the plan's track cost reads it) */
float synth_host_voice_flt(const synth_t *s, int vi);
float synth_host_voice_cut(const synth_t *s, int trk);   /* its newest sounding voice's cutoff, knob units, -1 none */
extern int synth_host_saw_blep;                  /* the pulse pad's saw band-limited (the blind pair's rung); 0: the
                                                  * device's naive */
extern int synth_host_key_pan;                   /* -1 off; 0..127 adds hyb_key_pan(note, N) to every voice's pan, as a
                                                  * rung's voice had it: tools/chip_ladder.py's pages carry the section's
                                                  * four bytes on our X page, and X3 is the hybrid's width (its key pan).
                                                  * The lofi landing's reference: tools/lofi_ref.py --check */
/* a voice's own block of engine state (vx[vi], VOICE_EXTRA bytes), and how many notes PM's pm_note has been passed */
const uint8_t *synth_host_vx(int vi);
/* the voice's own state (synth.c voice_own_t): frames' pending note case (WT_NOTE_*, 1 cold; -1 no voice) and felt's
 * end (the sample of its last run it ended on, -1 none; -2 no voice) */
int synth_host_note_case(int vi);
int synth_host_hy_end(int vi);
/* the voice's per-chunk engine coefficients (cfg_t.ex), read-only: what the wavetable picture's tuple is published from */
const float *synth_host_ex(const synth_t *s, int vi);
extern uint32_t synth_host_pm_notes;
extern uint32_t synth_host_pm_restrikes;         /* (of them, the re-strikes: a mono restart, pm_restrike) */
/* (synth_test) a publication made inside synth_mod_snapshot's copy, with the attempt it fired in (0 or 1): what a test
 * needs to force the interleaving the sequence exists for — one moment's first half with the next one's second. None: 0 */
extern void (*synth_host_mod_during)(int attempt);
/* frames' samples, as eng_run wrote them for an EG_FRAMES voice and before the filter (the fork's goldens' point):
 * every sample into the caller's buffer, from its slot, until cap or the sequence's end. synth_host_wt_tapped: how many
 * went in. synth_host_wt_case: the block a note's case left, before that chunk stepped the scan envelope: the 13 o[],
 * then the Sub page's two keys (ex[13], ex[14]); 0 until the slot's next note takes a case, because arming the tap
 * (a sequence's start) forgets the last one */
#define WT_CASE_N 15
void synth_host_wt_tap(int vi, float *dst, int cap);
int synth_host_wt_tapped(int vi);
const float *synth_host_wt_case(int vi);
int synth_host_ahead_is_meng(void);           /* AHEAD_EG (the host's) is eg_meng's set (the device's AHEAD_ON) */
/* h1's raw samples (dsp/h1/h1_eng.h): every sample an EG_H1 voice's blocks give, before h1's gain, the filter and the
 * rest of the voice path, into the caller's buffer from the next note the voice takes on (and through any after it),
 * until cap. synth_host_h1_next: the next note's r1 and r2 on voice vi, instead of the voice's own draws (the gate's).
 * synth_host_h1_on_note: called with the voice and its par just before note(). synth_host_h1_r: the voice's last note's
 * r1 and r2 */
void synth_host_h1_tap(int vi, float *dst, int cap);
int synth_host_h1_tapped(int vi);
void synth_host_h1_next(int vi, float r1, float r2);
extern void (*synth_host_h1_on_note)(int vi, const void *par, int size);
const float *synth_host_h1_r(int vi);
int synth_host_h1_half(int vi);
extern int synth_host_h1_moved;    /* every h1 block told its knobs moved (1), none but a note's (-1), 0 as it is */
float synth_host_h1clk(const synth_t *s, int trk, int i);
int synth_host_voice_trk(const synth_t *s, int vi);   /* the track a sounding voice plays for, else -1 */
/* a core's bus pair (side 0 L, 1 R; SYN_BUS frames): tests fill and read it (tests/host/bus_test's dirty pairs) */
float *synth_host_bus(synth_t *s, int core, int side);
/* a new stretch for synth_bus_out's once-a-stretch check, as synth_prepare begins one: a program that posts a loaded
 * pair block after block with one prepare (efx_test's bus stages) */
void synth_host_stretch(const synth_t *s);
/* (the engine's fault path) a core's posts this stretch forgotten: its sums were dropped whole and its takes are
 * rendered and posted again */
void synth_host_drop_posts(const synth_t *s, int core);
/* a group sink registered as core c's (by its l buffer; at most 4, again: its core updated): synth_bus_out aborts on a post
 * into it from the other core, and the audit's sink seam names it. engine.c registers its group sinks once at set-up;
 * an unregistered sink (a test's own) passes */
void synth_host_sink_core(const fq_sink_t *k, int c);
/* the bus's grouping (synth_prepare): a voice's group (its bus's track + 1, 0 none), the track it last played (sounding
 * or not: a borrowed voice's), its chunk clock (pos), and the track a core's pair holds (bus_trk, 0xFF none) */
int synth_host_voice_grp(const synth_t *s, int vi);
int synth_host_voice_last_trk(const synth_t *s, int vi);
int synth_host_voice_pos(const synth_t *s, int vi);
int synth_host_bus_trk(const synth_t *s, int core);
/* the fault path's hooks (tests/host/heal_test, app/host.c poison / blow): a sounding voice's filter state made NaN
 * (a non-finite voice), or its dry gains x 2^20 from its next sub-block until its next note or a cut (finite, and past
 * the track bus's contribution limit: a runaway) */
void synth_host_poison(synth_t *s, int vi);
void synth_host_blow(synth_t *s, int vi);
extern int synth_host_poison_core;   /* the core whose pair the poisoned voice first rendered into since (-1 none yet) */
extern int synth_host_poison_trk;    /* ... and the track it rendered for */
int synth_host_steal_from(const synth_t *s, int vi);   /* a voice fading out for a steal: the track it left, else -1 */
/* a voice's steal state (any voice): its phase (0 none, 1 fading out for a pending note, 2 fading in, 3 fading to
 * silence), steal gain, the retrig's rate flag (fast), the filter envelope's stage, its glided pitch; a track's
 * mono voice (-1 none) and last pitch: the retrig's tests */
int synth_host_voice_phase(const synth_t *s, int vi);
float synth_host_voice_sg(const synth_t *s, int vi);
int synth_host_voice_fast(const synth_t *s, int vi);
int synth_host_lift(const synth_t *s);          /* what synth_lift told last (SL_*) */
int synth_host_voice_fstage(const synth_t *s, int vi);
float synth_host_voice_pitch_cur(const synth_t *s, int vi);
/* carry's tests: a voice's stored tag, its age (the steal's order) and its amp envelope's stage (ENV_*; -1 not
 * sounding) */
uint32_t synth_host_voice_tag(const synth_t *s, int vi);
uint32_t synth_host_voice_age(const synth_t *s, int vi);
int synth_host_voice_astage(const synth_t *s, int vi);
int synth_host_mono_voice(const synth_t *s, int trk);
float synth_host_last_pitch(const synth_t *s, int trk);
float synth_host_lscale(const synth_t *s, int trk);   /* the track's LFO destination range / 127 */
/* the note a sounding voice plays, else -1 */
int synth_host_voice_note(const synth_t *s, int vi);
/* the tail pool's slot i: its note, else -1; its level in the voices' measure; 1 being ended (the load, the panic) */
int synth_host_tail_note(const synth_t *s, int i);
float synth_host_tail_level(const synth_t *s, int i);
int synth_host_tail_ending(const synth_t *s, int i);
/* the velocity a sounding voice plays at, 0..1, else -1 */
float synth_host_voice_vel(const synth_t *s, int vi);
/* track_voices over all NVOICE (whatever max_voices says); a stolen voice belongs to the new track during its fade */
int synth_host_track_owned(const synth_t *s, int trk);
/* the measured cost load_add reads, seeded: the load prediction's fixtures */
void synth_host_track_cost(synth_t *s, int trk, float cost);
float synth_host_track_cost_m(const synth_t *s, int trk);   /* the track's cost as the plan wrote it */
void synth_host_set_post_m(synth_t *s, int trk, float x);   /* the track's post cost, seeded (never timed on the host) */
void synth_host_set_fresh_m(synth_t *s, int trk, float x);  /* the track's starting-voice cost, seeded (never timed on the host) */
void synth_host_set_voice_fresh_m(synth_t *s, int vi, float x);   /* a voice's measured first render, as the device's
                                                              * voice_render would leave it (the fold's test) */
float synth_host_fresh_m(const synth_t *s, int trk);        /* the plan's fresh_m (the fold's test) */
/* the load model's view of a track's bus (app/host.c load_model): its lead voice this block (-1: the bus does not
 * render), and a kit's hold left */
int synth_host_bus_state(const synth_t *s, int trk, int *lead);
/* landing 6b: a voice's mod envelope k's stage (ENV_*) and level; and one of the chunk's configuration values (SHC_*),
 * what the mod envelopes' overlay did to the knobs it read: the glided cutoff (octaves), the pitch offset (cents),
 * the engine knobs e[0..3] (0..1) */
enum { SHC_CUT_OCT, SHC_PITCH_OFF, SHC_E0, SHC_E1, SHC_E2, SHC_E3, SHC_FENV_OCT, SHC_KRES, SHC_HPK };
int synth_host_voice_me(const synth_t *s, int vi, int k, float *level);
/* (synth_test) a VOX voice's note kinds since its last fresh note: n[0..2] count the fresh, re-strike and legato
 * (vox.h VOX_) notes taken; the return is the last kind taken, -1 when the voice is not a VOX voice (n zeroed) */
int synth_host_vox_notes(const synth_t *s, int vi, int n[3]);
float synth_host_voice_cfg(const synth_t *s, int vi, int what);
/* a track's envelope k as me_prepare made it: its target (a TP_* index, LD_PITCH, LD_NONE), amount, range, the attack's
 * step and the sustain; *gen is the track's cq_gen */
int synth_host_track_me(const synth_t *s, int trk, int k, float *amt, int *lo, int *hi, float *c0, float *c2, unsigned *gen);
#endif
