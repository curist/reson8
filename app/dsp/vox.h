/* SPDX-License-Identifier: MPL-2.0 */
/* VOX, the source-filter voice (EG_VOX, synth.h): the cost spike's kernel (spec docs/superpowers/specs/2026-12-20-
 * vox-source-filter-design.md §8; the VOX spike's core) grown into an engine on the shared voice path. The bench rows
 * (app/dsp/bench.c, mode 1 and XY_BENCH 5) and tests/host/vox_test drive it; synth.c's vox_sync passes its note kind
 * and velocity and its chunk's knobs.
 *
 * At 22,050 Hz, one voice:
 *   source     the band-limited glottal derivative (vox_tab.h's offsets and constants, tools/gen_vox.py; the levels'
 *              bytes are in the resource region's run B, passed to vox_chunk as its glot base): two neighbouring
 *              octave levels of a Q15 table, each read linearly, crossfaded by where the pitch sits in its octave -
 *              all in integers, one conversion a sample (spec §6.1 A); a null base renders silence
 *   tilt       a one-pole low-pass at BODY's corner moved by EFFORT (spec §5.1)
 *   formants   three two-pole all-pole resonators in parallel, signs + - +, unit peak gain times the vowel's level,
 *              in float, their coefficients once a chunk by qm_* (spec §6.2: drumline's reso_set form)
 *   breath     when AIR > 0 only (a loop of its own): an LCG, a one-pole high-pass at 400 Hz, a two-pole low-pass at
 *              6 kHz, the glottal gating faded out over 250-500 Hz, held under the voice's running level by a 60 ms
 *              tracker, into the same three resonators (spec §6.3)
 * and then a linear half-sample x2 to 44,100 Hz, the hybrid's convention: a half-rate sample y[k] gives the output
 * frames (y[k-1] + y[k]) / 2 and y[k]; a call that ends between the two carries y[k] as the frame it owes (spec §6.4),
 * so m may be odd and a call may split anywhere.
 *
 * Once a chunk (vox_chunk): the pitch's gestures at the chunk rate (the delayed, drifting vibrato and its dip at each
 * legato change; the scoop into a fresh note; the release droop while rel is set; jitter, a slow wander, shimmer, the
 * formants' wander - HUMAN scales those four, the scoop and the droop), the vowel morphed in log frequency (the knob
 * at u o a e i = 0 32 64 96 127), BODY, the F1 rule (clamped under 0.45 x 22,050 Hz) and the widening, the loudness
 * lift of low notes and the swell (1.5 dB from the note's start over 1 s), then the coefficients. The knobs are the
 * bytes 0..127 (BODY to 200): VOWEL, BODY, EFFORT, SOFT and CLOSE glide here (VOX_BRIGHT_SLEW, their own chunk-rate one-pole, snapped at the
 * note's first chunk); E4 VIBRATO, X1 AIR and X2 HUMAN step; velocity moves EFFORT by +-VOX_VEL_EFFORT knob units
 * about velocity 64 (signed: 127 raises it, 1 lowers it). The breath's level
 * tracker runs at the chunk rate whether or not AIR is on, so the breath starts at the voice's level. Notes:
 * vox_note takes the kind and a seed: synth.c passes the voice's own seed plus its event index (vox_t.evn, with
 * legato events counted too, as the twin's note index), so two attacks on one slot draw different parameters; a
 * fresh note clears the state, reseeds the draws and restarts the gestures; a re-strike keeps the audio, filter,
 * phase, table and knob-glide state (no click under the continuing amp) while reseeding the draws, restarting t,
 * the scoop, the vibrato delay, the swell, the dip grid and the gestures, and resetting rel/relt; a legato change
 * takes the new velocity and dips the vibrato (no restart of the draws or phase, no
 * scoop) and keeps the state; the pitch arrives in vox_chunk's freq. The dip's product of every active legato change
 * is kept on a bounded chunk-rate grid (VOX_DIP_N floats) and interpolated cubically at the chunk's phase, so dense
 * changes keep all their overlapping contributions without a per-change count. A change's points go into the grid
 * VOX_DIP_STEPS a chunk, ahead of where it is read, and the next change puts in what is left first.
 *
 * A released note's tail in the pool (vox_slot_t, tail.h): one cycle of the sound, settled, looped under the same gestures.
 *
 * Its state is the voice's own (no file statics), the tables are read-only: the two-core contract by its shape. */
#pragma once
#include <stdint.h>

#define VOX_CHUNK 64                     /* the output frames a vox_chunk covers (synth.h SY_CHUNK) */
#define VOX_DIP_STRIDE 4                 /* the vibrato-dip trajectory's grid, in chunks */
#define VOX_DIP_STEPS 4                  /* a legato change's points put into the grid a chunk (the read's three ahead) */
#define VOX_DIP_N 156                    /* its ring slots: 155 * 4 = 620 chunks covers the 0.9 s dip window */

#define VOX_BODY_HI 200                  /* BODY's top: past 127 the voice goes on getting smaller */

enum { VOX_VOWEL_K, VOX_BODY_K, VOX_EFFORT_K, VOX_VIB_K, VOX_AIR_K, VOX_HUMAN_K, VOX_SOFT_K, VOX_CLOSE_K, VOX_NK };
enum { VOX_FRESH, VOX_RESTRIKE, VOX_LEGATO };     /* vox_note's kinds (synth.c's meng_note and vox_legato) */

/* what the gestures run on, a voice's and a tail's (vox_gest) */
typedef struct {
    uint32_t crng;                       /* the draws */
    float t;                             /* seconds since the note */
    float vph, vdl, vfd, vdr, ddr;       /* the vibrato's phase, onset delay, fade, rate and depth drifts */
    float jit, wan, shim, fw[3];         /* jitter, the pitch wander, shimmer, the formants' wander */
    float relt;                          /* seconds since the amp's release began (the droop) */
} vox_gest_t;
/* the vowel: the glided knobs, 0..1 (BODY to 200/127), and what they and the velocity alone set (vox_vowel, vox_tone): the
 * formants' log2 Hz, bandwidths and signed levels before the wander and the pitch; BODY's scale and its root; the tilt */
typedef struct {
    float ev, eb, ee, es, ec;
    float fl0[3], bw0[3], lv[3], scale, sqs, tc;
    uint8_t vel;                         /* the note's, 1..127 */
} vox_form_t;
/* three resonators at a pitch and a rate: gain (level, sign), the two feedbacks */
typedef struct { float g[3], c1[3], c2[3]; } vox_pole_t;

typedef struct {
    /* the run's: the source */
    uint32_t ph, inc;                    /* the glottal phase (turns, 2^32) and its step a half-rate sample */
    const int16_t *ta, *tb;              /* the two levels read, their shifts (32 - the length's log2) */
    uint8_t sa, sb, air, half;           /* air: the breath's loop; half: the output owes the frame y = last */
    int32_t xw;                          /* the crossfade to tb, Q15 */
    float gsrc;                          /* the table's Q15 to the voice's level (the lift, shimmer, output gain) */
    float tz;                            /* the tilt's state */
    vox_pole_t p;                        /* the formants, */
    float y1[3], y2[3];                  /* their state */
    float last;                          /* the last half-rate sample (the x2's) */
    /* the run's: the breath */
    uint32_t nrng;
    float hx, hy, l1, l2;                /* the high-pass's input and output, the low-pass's state (in the draws' own
                                          * scale, 2^31 times the noise: bgain holds the 2^-31) */
    float gate0, gated, bgain, acc;      /* the gating (1 - d, d), the breath's gain, the chunk's sum of squares */
    int nacc;
    /* the chunk's */
    vox_gest_t m;                        /* the gestures */
    vox_form_t f;                        /* the vowel */
    float sc, sd;                        /* the scoop: its depth (cents) and time */
    float trk, burst;                    /* the breath's level tracker (mean square, always running) and the onset
                                          * burst's level */
    uint8_t toned, kinit;                /* toned: f's scale, sqs and tc stand for eb, ee, es and vel; kinit: the glided knobs
                                          * snapped at the note's first chunk */
    uint8_t dphase, dhead;               /* the chunk's offset from the anchor (0..VOX_DIP_STRIDE-1); the ring slot of
                                          * the anchor chunk */
    uint16_t dlive;                      /* the chunks the dips' grid still matters: 0, no change is active and dip[]
                                          * is not read (nor set: a fresh note leaves it) */
    uint8_t dnext, dfrom, dfirst, dage;  /* the last legato change on its way into the grid: its next point (0: all in),
                                          * the ring slot and dphase it came at, whether the grid was empty before it */
    /* the note's: */
    uint32_t evn;                        /* the voice's note events since its block became VOX's: the seed's
                                          * event index (synth.c passes the voice's own seed + evn; legato events
                                          * count, as the twin's note index) */
    uint8_t rel;                         /* the amp is in its release stage (vox_sync's droop) */
    float dip[VOX_DIP_N];                /* the legato changes' vibrato-dip product on a grid every VOX_DIP_STRIDE
                                          * chunks from the anchor, while dlive. Last: a fresh note clears what is
                                          * before it */
} vox_t;

/* a note: VOX_FRESH clears the state and seeds the draws (seed: the voice's own seed plus its event index, so a
 * render depends on its state alone and successive attacks do not repeat the draws); VOX_RESTRIKE keeps the audio,
 * filter, phase, table and knob-glide state while reseeding the draws, restarting the gestures and resetting
 * rel/relt (no click under the continuing amp); VOX_LEGATO keeps the state, the draws and the vibrato (which dips),
 * taking the new vel (the pitch is vox_chunk's freq). vox_chunk's glot base is chosen at the first chunk */
void vox_note(vox_t *z, uint32_t seed, int kind, int vel);
/* once a chunk: glot the glottal table's base (app/instruments.h instr_vox; 0 renders the chunk silent), kn[VOX_NK]
 * the knobs as the bytes 0..127 (BODY to 200; VOWEL, BODY, EFFORT, SOFT and CLOSE glide), freq the note's
 * pitch in Hz (glide and LFO already in it) */
void vox_chunk(vox_t *z, const int16_t *glot, const float *kn, float freq);
/* vox_chunk's own: the resonators' coefficients at the pitch f0 and the rate sr, hw the wander's depth in octaves */
void vox_poles(vox_pole_t *o, const vox_form_t *z, const float *fw, float f0, float hw, float sr);
/* m output frames at 44,100 Hz (any m >= 0); zeros while no glottal table was given */
void vox_run(vox_t *z, float *out, int m);

/* a released note as one cycle of its sound, looped: VOX's part of a slot of the tail pool (tail.h). The cycle is the settled
 * sound of the vowel at the note's pitch; its rate moves with the gestures (the vibrato, the wander, the droop) and its level
 * with the release, as a voice's do. It is made again when a bend or a knob of the vowel has moved it (vox_slot_move) */
#define VOX_TAB_N 128
typedef struct {                         /* a note whose cycle is not made yet: what that takes from the voice */
    vox_form_t f;
    float g, to, last;                   /* its gain now, at the chunk's end, its last sample with the envelope on */
    int left;                            /* the frames to that end */
} vox_new_t;
typedef struct {
    union {
        struct {
            int16_t tab[VOX_TAB_N + 1];  /* the cycle, its first sample again at the end */
            uint8_t sh, wait;            /* 17 less its length's log2 (0: not made, n); the chunks until it may be made again */
        };
        vox_new_t n;
    };
    uint32_t ph, inc;                    /* the phase of the next sample (turns, 2^32), its step */
    float scale;                         /* the table's to the voice's level, before vox_level's */
    float g, gs;                         /* the gain now, its step a sample */
    float off;                           /* what a new cycle's first sample was away from the last one's, dying out */
    float lf;                            /* the pitch the cycle was made at, log2 Hz */
    float lvl;                           /* the release's level */
    vox_gest_t m;
    uint8_t k[VOX_NK];                   /* the knobs as the cycle and the gestures have them; AIR's place, which has none, the
                                          * note's velocity */
} vox_slot_t;
/* the voice's note into o: semis its pitch, vib and human those knobs' bytes, amp its envelope's level now, left the
 * frames to the chunk's end and end the level there. 0: it stays, for it has breath, or its start is not over (the scoop, a
 * legato change's dip), or it is so low that its third formant is near half the cycle's own rate. Cheap: the cycle is left
 * to vox_slot_start, so that a chord's are made in the render, on both cores */
int vox_slot_take(vox_slot_t *o, const vox_t *z, float semis, int vib, int human, float amp, int left, float end);
static inline int vox_slot_new(const vox_slot_t *o) { return o->sh == 0; }
void vox_slot_start(vox_slot_t *o, const int16_t *glot);   /* before its first run (glot: vox_chunk's) */
/* a chunk's turn: the note's pitch in semitones, its knobs (0: what they were), fall the release's
 * multiplier a chunk */
void vox_slot_move(vox_slot_t *o, const int16_t *glot, float semis, const uint8_t *kb, float fall);
void vox_slot_run(vox_slot_t *o, float *t, int m);   /* m samples at 22,050 Hz into t */
