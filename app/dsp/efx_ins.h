/* SPDX-License-Identifier: MPL-2.0 */
/* The residual rows' kernels (landing 4: docs/superpowers/specs/2026-12-02-residual-catalog-rows-design.md §1.3): the
 * catalog's rows that are neither the character's seven (synth.c char_bus) nor the sends' five (fx.c) -- tremolo,
 * autowah, univibe, juno, rat, rumble, upstream's (`6bcf91c:app/dsp/efx.c`), the seventh, the gate (landing 6,
 * `800b5ee7:app/dsp/efx.c`, ins_one's EF_GATE), and the phaser's jet and deep (landing 6, `800b5ee7` efx_jet: the
 * phaser's STYLE 1 and 2, a row by its mode, efx.c slot_row) -- one function a row, called from the slot
 * runner's third path (efx.c slot_render). The runner keeps the mix, the glides, the fades and the memory's
 * bookkeeping; a kernel is the effect on a stretch of the pair and nothing else.
 *
 * A row's state is the slot's own, not its run's (spec §3): it shares the character's chbus_t in the slot's union, so
 * a slot stays within EFX_SLOT_BYTES. The memory a row asks for (juno's line, rumble's lines) is its run, and a row's
 * run carries no kernel states at its head (fx.c's are the five's only). */
#pragma once
#include <stdint.h>
#include "efx.h"                         /* the catalog's ids (EF_*) the rows are */

/* a row's state: its filters' and lines' states, the LFO's phase, the third knob as it glides (only where the row has a
 * third knob: efx.c slot_render), and rumble's quiet counts (spec §4: its low 16 bits what is left of the input's hold
 * in frames, its high 16 what is left of the network's in ticks; 0 both, a fresh start, is quiet). Each its own word,
 * never aliased: a count read as a float, or a glide written over a count, would ring for ever or never. 19 words, the
 * character's chbus_t's size with its padding.
 *
 * quiet's second use: jet's (and deep's) sweep phase, 2^32 a turn (landing 6, spec §3: upstream keeps it as a float's
 * bits over z[1]). Rumble and jet never share a slot's run -- a slot runs one effect, and the union is zeroed at each
 * start -- and efx_ins_rings reads quiet for rumble only.
 *
 * The one exception, the gate's (spec §2, upstream's `(uint8_t *)&z[8]`): its 16 steps' levels are 16 bytes over
 * z[8..11], written and read only as bytes through a uint8_t *, never as floats, never flushed, and only by the gate's
 * kernel (the union zeroed at a start is levels 0 and key 0 in z[3]: recomputed on its first call) */
typedef struct {
    float z[16], ph, g3;
    uint32_t quiet;
} efx_ins_st_t;
#define EFX_INS_GATE_LV 8                    /* the gate's levels: bytes from z[8], 16 of them */
_Static_assert((EFX_INS_GATE_LV + 4) * sizeof(float) <= sizeof(((efx_ins_st_t *)0)->z) && 16 == 4 * sizeof(float),
               "the gate's 16 levels fit z[8..11]");
/* which ids are rows, and which of them mix themselves: inline, so the runner's question costs no call */
static inline int efx_ins_row(int ef)        /* 1: a catalog id is one of the seven (its kernel is here) */
{
    switch (ef) {
    case EF_TREMOLO: return 1;
    case EF_AUTOWAH: return 1;
    case EF_UNIVIBE: return 1;
    case EF_JUNO: return 1;
    case EF_RAT: return 1;
    case EF_RUMBLE: return 1;
    case EF_GATE: return 1;
    default: return 0;
    }
}
static inline int efx_ins_mixes(int ef)      /* 1: it mixes the dry in its own loop, given the mix (juno, rumble); 0: it
                                              * runs wet, the runner mixes it (slot_mix) */
{
    switch (ef) {
    case EF_JUNO: return 1;
    case EF_RUMBLE: return 1;                /* (its level: the dry passes whole, its tail added) */
    default: return 0;
    }
}
/* rumble's memory, int16: its six places (the diffusers' and the lines' positions), two spare, its two diffusers (89,
 * 137) and its four lines (293, 359, 431, 503): upstream's RB_L layout, 6bcf91c efx.c:1735-1737 */
#define EFX_RB_N (8 + 89 + 137 + 293 + 359 + 431 + 503)
/* the kernels' dispatch: n frames of the pair in place (l, r), the knobs as they glide (kn: 0..127, the third the
 * knob's own byte where the row has no third knob), the effect's extras xt and its running mode (the gate's and the
 * phaser's styles), the mix 0..127 (a wet-only row is called at 127), the tempo (an LFO's synced rate: efx_lfo_hz), the
 * song's place in sixteenths at the call's first frame (six) and its step per frame (sinc), the side input a kit's
 * slot hears (in: the kicks, 0 none), mem and nb the run it holds (0 and 0 for a row with no memory) */
void efx_ins_run(int ef, int mode, efx_ins_st_t *st, int16_t *mem, int nb, const float kn[3], const uint8_t xt[4],
                 int mix, float bpm, float six, float sinc, const float *in, float *l, float *r, int n);
int efx_ins_awake(int ef, const efx_ins_st_t *st);   /* it works this block (efx.c efx_slot_awake's answer for a row) */
int efx_ins_rings(int ef, const efx_ins_st_t *st);   /* it still rings out what it was given (a row whose efx_info_t
                                                      * tail is 1: efx_slot_rings asks it) */
#ifdef PLAT_HOST
/* (the host's: the calls and the frames autowah, univibe and rat ran the pair once [ef][0] and each side [ef][1],
 * [..][0] calls, [..][1] frames -- the mono path's share, spec §1.1; the simulator's "inssides" prints and zeroes it) */
extern uint32_t efx_ins_host_sides[NEF][2][2];
#endif
