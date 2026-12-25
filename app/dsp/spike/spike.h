/* SPDX-License-Identifier: MPL-2.0 */
/* The host's engine spikes, and the bench's: a candidate engine written fresh, as a kernel of its own, so its cost and
 * its sound can be measured before any engine number exists (spec docs/superpowers/specs/2026-11-17-next-engines-design.md
 * §2.4a, §9). A spike is a set of *rungs*: one fixed topology in variants that differ only in a cost dimension (phase
 * representation, which sine, feedback or not, control per block or per sample, where the code runs). Every rung is
 * this same interface, so the host synth, the tests and app/dsp/bench.c each play it the same way.
 *
 * The hook: `synth_spike` (synth.h, PLAT_HOST only). Set, it replaces every EG_HYBRID voice's sound, playing through
 * the real voice path (the envelopes, the SVF, the character stage, the pan) so a bake-off compares like with like.
 * Unset, the firmware and the host are as they were: the spike code is not compiled into a device image at all
 * (bench.c's XY_BENCH build excepted).
 *
 * Its state is the first SPIKE_STATE bytes of the voice's own extras block (synth.c vx[v->vi], VOICE_EXTRA), zeroed
 * when the block becomes a spike's: zero is every spike's rest state, and a block another engine last wrote is never
 * handed to a spike.
 *
 * The rules a rung keeps (spec §2): float or uint32_t phase, no libm, no FMA, no 64-bit multiply in a run loop, every
 * exp and log in `chunk` (the control rate) and none in `run` (a sample). */
#pragma once
#include <stdint.h>

typedef struct {
    const char *name;                                   /* "pm/int", "pulse/naive" ... */
    void (*note)(void *z, float vel);                   /* a note: vel 0..1 */
    void (*chunk)(void *z, const float e[4], const float x[4], float hz, int n);   /* control, once a chunk of n */
    void (*run)(void *z, float *out, int m);            /* m raw samples, about unit amplitude */
    void (*restrike)(void *z, float vel);               /* a note on a voice that sounds (a mono restart); 0: note */
} spike_t;

#define SPIKE_STATE 192                                 /* every spike's state fits this; zero is its rest state (192
                                                         * for the chip section's pad rungs: a pulse_pad_t and a chip_t;
                                                         * spikes are in no device image) */
