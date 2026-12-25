/* SPDX-License-Identifier: MPL-2.0 */
/* The wavetable kernel of our LOOM fork (fm1-loom rated-320 83f206e), frozen: the interface. frames_ref.c holds the
 * fork's code; SOURCES.txt states, line by line, what was copied from where and what was cut. Nothing here is wired
 * into the firmware: this is the oracle the frames engine's own tests are judged against.
 *
 * The mirror. The fork's kernel reads a voice_t and a cfg_t; here they are frames_ref_voice_t and frames_ref_cfg_t,
 * cut to what the oscillator path touches — the kernel's o[], ex[], e[], ek[], freq and stereo, plus the fields the
 * note rules turn on (v_sounding's amp stage, steal_phase, fresh, the voice's track, and its position in the chunk).
 * The fork's own numbers for its engines are kept: this tree's frames is 6, and the manifest names it.
 *
 * Two ways in, and both are driven from the manifests by the caller (run.c):
 *   frames_ref_render  one kernel case: a fresh voice, its knobs, the call sizes cycled — cases.txt's rows.
 *   frames_ref_life_*  one lifetime sequence: the row's slot, was, transition, offset and n are obeyed, the caller
 *                      hands over the row's call sizes, and what the replay actually did is reported back, so a
 *                      manifest cell that did not reach the renderer cannot pass unnoticed.
 *
 * Nothing in this header includes wavetables_ref.h: the table is frames_ref.c's own translation unit, so a test may
 * hold this tree's WT and this header in one file (frames_match.c does).
 *   tests/host/frames_ref.sh */
#pragma once
#include <stdint.h>

/* cfg_t, cut: the kernel's inputs and coefficients. ex is 15 floats (the fork's cfg_t.ex is 23; the kernel uses
 * ex[0..14], and nothing else in this mirror reads past 14) */
typedef struct {
    float e[4];                                 /* the four knobs, 0..1 as the engine sees them (glided) */
    float ek[4];                                /* the same four as the knob bytes */
    float ex[15];                               /* the engine's own per-chunk values (wt_prep, the Sub branch) */
    float freq;                                 /* the note's frequency, Hz (voice_pitch) */
    int stereo;                                 /* wt_prep writes 0: this engine is mono */
} frames_ref_cfg_t;

/* the amp envelope's one stage this mirror knows: v_sounding (fork :1553) is amp.stage != ENV_OFF || steal_phase */
#define FREF_ENV_OFF 0
#define FREF_ENV_ON 1                               /* any other stage: the envelope's own steps are cut */

#define FREF_TRK 0                                  /* the one track these sequences play on (the mono guard's v->trk) */
#define FREF_NSLOT 16                               /* the fork's NVOICE: the slots a row's note may land on */
#define FREF_OBS_CALLS 8                            /* how many of the renderer's calls a replay reports back */

typedef struct {
    frames_ref_cfg_t c;
    float o[16];                                /* the engine's own block (voice_t.o) */
    float vel;                                  /* 0..1 */
    float pitch, pitch_cur;                     /* the note in semitones, and the glide's current value */
    uint8_t engine;                             /* the fork's EG_* number */
    uint8_t note;
    uint8_t held;
    int8_t trk;                                 /* the track it belongs to (synth_note_on's mono guard) */
    uint8_t amp_stage;                          /* FREF_ENV_OFF or FREF_ENV_ON */
    uint8_t steal_phase;                        /* 1 fading the old note out, 2 the new one in, 0 neither */
    uint8_t fresh;                              /* a note started: the next chunk reads its knobs at once */
    uint8_t pend_note, pend_vel, pend_held;     /* the note a steal is fading out for */
    float steal_gain, sg_step;                  /* the 15 ms fade, per sample */
    uint16_t pos;                               /* the voice's position in the chunk (0..63): the sub-blocks align */
} frames_ref_voice_t;

/* one kernel case: knobs 8 bytes (E1..E4, X1..X4, as the fork reads TP_E1..TP_X4), the note's frequency, the
 * manifest's note byte, the chunk (SY_CHUNK), the outer call sizes cycled, and n samples out. The render starts a
 * fresh voice (eng_init), reads its knobs once and calls wt_prep, then once a chunk wt_chunk, and wt_run per call,
 * each clipped to the chunk — the cadence the fork's own test drives (:98-113) */
void frames_ref_render(const uint8_t knobs[8], float hz, int note, int chunk, const int *calls, int ncalls,
                       float *out, int n);

/* ------------------------------------------------------------ the lifetime sequences --- */
/* what a row's `was` cell means: the slot's engine before the first note */
#define FREF_WAS_FRESH (-1)                         /* `-`: a zeroed voice_t, which the fork reads as EG_KNIT 0 */
#define FREF_WAS_FRAMES 2                           /* `frames`: the fork's EG_JACQUARD, this engine */
#define FREF_WAS_HYBRID 12                          /* `hybrid`: the fork's EG_HYBRID (felt), another engine's block */

/* which of the note path's three cases a row asks for, and what the replay took */
#define FREF_TRANS_COLD 0                           /* the engine differs or the slot is silent: eng_init runs */
#define FREF_TRANS_STEAL 1                          /* a sounding same-engine take: the 15 ms fade, then the note */
#define FREF_TRANS_MONO 2                           /* a VM_MONO retrigger on a sounding slot: no voice_start */

/* the pre-state built from `was`, reported so a row whose pre-state did not reach the renderer is caught */
#define FREF_PRE_FRESH 0                            /* a zeroed voice: an idle slot */
#define FREF_PRE_SILENT 1                           /* a note played on this engine, released, its tail gone */
#define FREF_PRE_OTHER 2                            /* another engine's block (the fork's felt's own o[]) */

/* the steal's fade is 661.5 samples (STEAL_RATE 1/(0.015 x 44100), the turn taken at 16-sample sub-blocks): a row
 * states where the new NOTE first sounds, so its take sits this many samples earlier, at the last whole sub-block
 * boundary at or before it (42 x 16 = 672) */
#define FREF_STEAL_FADE 672

/* a lifetime row, as life.txt states it — the runner reads these and hands them over; nothing here is the runner's
 * to add. `name` is the row's name: the sequences' NOTES are the adapter's (a note is not a schedule, and the row's
 * shape has no note column), so a name the adapter does not know is refused rather than played.
 * frames_ref_life_begin KEEPS THE POINTER: the row (and its name's string) must outlive the replay, so keep it in
 * the caller's storage for as long as the state is used */
typedef struct {
    const char *name;
    int slot;                                   /* the voice slot the notes land on (0..FREF_NSLOT-1) */
    int was;                                    /* FREF_WAS_* */
    int transition;                             /* FREF_TRANS_*: the case the row asks for */
    int offset;                                 /* the second note's first sample (0: the row has one note) */
    int n;                                      /* the samples the render covers */
} frames_ref_life_t;

/* the replay in progress: the slot's voice, the row, and where the render stands. The caller keeps it and changes
 * nothing in it */
typedef struct {
    frames_ref_voice_t v[FREF_NSLOT];
    const frames_ref_life_t *l;
    uint8_t knobs[8];                           /* the engine's eight bytes, as this render reads them */
    int slot;                                   /* the slot the row named (its voice is v[slot]) */
    int pre;                                    /* FREF_PRE_*: what was built from `was` */
    int at;                                     /* the render's next sample */
    int now;                                    /* the sample the oscillator is filling (the onset is read off it) */
    int note2;                                  /* the row's second note (0: none) */
    int at2;                                    /* the sample its take is asked for */
    int taken;                                  /* 1: the second note has been taken */
    int seen;                                   /* the case it took: FREF_TRANS_* (-1: it has not begun) */
    int start;                                  /* the sample its oscillator began at */
    int ncalls;                                 /* how many calls the renderer was given, in all */
    int calls[FREF_OBS_CALLS];                  /* the first FREF_OBS_CALLS of them, as they arrived */
} frames_ref_life_st_t;

/* what the replay did, for the caller's manifest checks */
typedef struct {
    int slot;                                   /* the slot the notes landed on (the row's, used as a voice's index) */
    int pre;                                    /* FREF_PRE_*: the pre-state it built */
    int asked, taken;                           /* the row's case, and the case its note actually took (-1: none) */
    int request, start;                         /* where the second note was taken, and where it began to sound */
    float gain;                                 /* steal_gain when the render ended */
    int phase;                                  /* steal_phase when the render ended */
    int ncalls;                                 /* how many calls the renderer was given, in all */
    int calls[FREF_OBS_CALLS];                  /* the first FREF_OBS_CALLS of them, as the renderer received them */
} frames_ref_life_obs_t;

/* set the row up: the pre-state from `was`, then the row's first note. 0: a row this reference cannot play (an
 * unknown name, a slot out of range, a second note asked for and none due, a take that is not where notes land) */
int frames_ref_life_begin(frames_ref_life_st_t *st, const frames_ref_life_t *l);

/* render up to m samples, never past the row's n, and return how many were rendered: fewer than m only where a note
 * is taken inside the call, which the fork splits the same way (a voice configured mid-block) */
int frames_ref_life_run(frames_ref_life_st_t *st, float *out, int m);

void frames_ref_life_obs(const frames_ref_life_st_t *st, frames_ref_life_obs_t *obs);

/* the sequences this reference plays: the SET is the adapter's (their notes and pre-states hang off it), and a
 * manifest must cover exactly it — one row each. Asked for by number, so a caller never keeps a list of its own */
int frames_ref_life_count(void);
const char *frames_ref_life_name(int i);
