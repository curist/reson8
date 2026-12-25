/* SPDX-License-Identifier: MPL-2.0 */
/* The frozen reference of upstream LOOM's six residual rows (efx_ins_ref.c; SOURCES.txt): upstream's catalog ids with a
 * REF_ prefix (6bcf91c app/dsp/efx.h:14-15: its own numbering, which is not ours -- efx_ins_match maps each of our rows to
 * its REF_ id by name), the inserts' state (upstream's efx_ins_t without the send kernels' members: its z[16]), its call
 * rule (efx_insert), the LFO's rate (efx_lfo_hz) and the glide the moving cases drive it with (glide_to, here because the
 * harness calls it). The gate's and the phaser's jet and deep come from 800b5ee7, beside them (REF8_ ids, never mixed with
 * the REF_ ones; ref_efx_insert_800b5ee7). tests/host/efx_ins_match.c */
#pragma once
#include <stdint.h>
#include "fastmath.h"

/* ---- 6bcf91c app/dsp/efx.h:14-15 ---- */
enum { REF_OFF, REF_DRIVE, REF_RAT, REF_FOLD, REF_CRUSH, REF_RING, REF_TILT, REF_TAPE, REF_SAMPLER, REF_LOFI, REF_TREMOLO,
       REF_PHASER, REF_UNIVIBE, REF_CHORUS, REF_JUNO, REF_AUTOWAH, REF_DELAY, REF_RUMBLE, REF_REVERB, REF_NEF };

typedef union {                                  /* (6bcf91c app/dsp/efx.h:264-269, its float z[16] alone) */
    float z[16];
} ref_ins_t;
float ref_efx_lfo_hz(int v, float bpm);
void ref_efx_insert(int ef, ref_ins_t *st, float *ph, int16_t *mem, int nb, const float *kn, const uint8_t *xt, int mix,
                    float rate, float bpm, const float *in, float *bl, float *br, uint32_t n);

/* ---- 6bcf91c app/dsp/efx.c:2285-2289 ---- */
static inline float ref_glide_to(float v, float t, float f)   /* f of the way to t; at t once within a hair */
{
    v += (t - v) * f;
    return fm_fabsf(t - v) < 0.02f ? t : v;
}

/* ---- 800b5ee7 app/dsp/efx.h:14-15: its ids for the two rows (the gate was appended after reverb; the phaser's is 6bcf91c's
 * number too, but the two never share a call) ---- */
enum { REF8_PHASER = 11, REF8_GATE = 19 };
/* the place the phaser's jet reads (800b5ee7's efx_song: the harness sets it before every call; the gate reads z[1]) */
extern volatile float ref_efx_song;
/* 800b5ee7's efx_insert: the gate and the phaser (its jet and deep) only, with xt; mem the jet's line (1,024 int16) */
void ref_efx_insert_800b5ee7(int ef, ref_ins_t *st, float *ph, int16_t *mem, int nb, const float *kn, const uint8_t *xt,
                             int mix, float rate, float bpm, const float *in, float *bl, float *br, uint32_t n);
