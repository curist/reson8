/* SPDX-License-Identifier: MIT */
/* The h1 engine's instruments' table, in X1's order (saved: only ever appended), and the oscillators they share. Copyright (c) 2026 Jake Handy (the
 * instruments); MIT, app/dsp/h1/LICENSE. */
#include "h1_dsp.h"

const h1_inst_t *const H1_INST[H1_NINST] = {&h1_tide, &h1_knot, &h1_pip, &h1_lava, &h1_turbo, &h1_koi, &h1_urchin,
                                            &h1_ink, &h1_haunt};
const char *const H1_INST_N[H1_NINST] = {"tide", "knot", "pip", "lava", "turbo", "koi", "urchin", "ink", "haunt"};

void h1_init(void)
{
    pip_init();
}

/* The oscillators (h1_dsp.h). A band-limited step is no more than a sample from an edge, so most samples are the plain
 * line (or level): four at a time whose phases all stay clear of the edges take it, and the others go through saw_bl
 * and pulse_bl one by one. The clearances are wide of the rounding (1e-4 against 1e-7), so where the short way is taken
 * the steps are exactly 0. */
#define OSC_TOP 0.9999f                          /* a phase whose next is under this is a step from the wrap, or more */
#define OSC_CLEAR 0.0001f
_Static_assert(H1_CTRL % 4 == 0, "the oscillators take four samples a turn");

void h1_saw(f32 *restrict out, f32 *ph, f32 dt, f32 g, int add)
{
    f32 p = *ph;
    for (int i = 0; i < H1_CTRL; i += 4, out += 4) {
        const f32 p1 = p + dt, p2 = p1 + dt, p3 = p2 + dt, p4 = p3 + dt;
        if (p >= dt && p4 < OSC_TOP) {
            f32 a = g * (2.0f * p - 1.0f), b = g * (2.0f * p1 - 1.0f), c = g * (2.0f * p2 - 1.0f),
                d = g * (2.0f * p3 - 1.0f);
            if (add) {
                a += out[0]; b += out[1]; c += out[2]; d += out[3];
            }
            out[0] = a; out[1] = b; out[2] = c; out[3] = d;
            p = p4;
        } else
            for (int k = 0; k < 4; k++) {
                const f32 x = g * saw_bl(p, dt);
                out[k] = add ? out[k] + x : x;
                p += dt; if (p >= 1.0f) p -= 1.0f;
            }
    }
    *ph = p;
}

void h1_pulse(f32 *restrict out, f32 *ph, f32 dt, f32 duty, f32 g, int add)
{
    const f32 up = duty - dt - OSC_CLEAR, down = duty + dt + OSC_CLEAR, lo = dt + OSC_CLEAR;
    const f32 hi_y = g * (1.0f - (2.0f * duty - 1.0f)), lo_y = g * (-1.0f - (2.0f * duty - 1.0f));
    f32 p = *ph;
    for (int i = 0; i < H1_CTRL; i += 4, out += 4) {
        const f32 p4 = p + dt + dt + dt + dt;
        if (p >= lo && p4 < OSC_TOP && (p4 < up || p > down)) {
            f32 y = p4 < up ? hi_y : lo_y;
            if (add) {
                out[0] += y; out[1] += y; out[2] += y; out[3] += y;
            } else {
                out[0] = y; out[1] = y; out[2] = y; out[3] = y;
            }
            p = p4;
        } else
            for (int k = 0; k < 4; k++) {
                const f32 x = g * pulse_bl(p, dt, duty);
                out[k] = add ? out[k] + x : x;
                p += dt; if (p >= 1.0f) p -= 1.0f;
            }
    }
    *ph = p;
}

void h1_turns(f32 *ph, f32 dt)
{
    f32 p = *ph;
    for (int i = 0; i < H1_CTRL; i += 4) {
        const f32 p4 = p + dt + dt + dt + dt;
        if (p4 < 1.0f)                           /* (none of the four wraps: the last is the largest) */
            p = p4;
        else
            for (int k = 0; k < 4; k++) {
                p += dt; if (p >= 1.0f) p -= 1.0f;
            }
    }
    *ph = p;
}
