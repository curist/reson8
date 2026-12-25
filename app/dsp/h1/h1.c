/* SPDX-License-Identifier: MIT */
/* The h1 engine's instruments' table, in X1's order (saved: only ever appended), and the oscillators and passes they share. Copyright (c) 2026 Jake Handy (the
 * instruments); MIT, app/dsp/h1/LICENSE. */
#include "h1_dsp.h"

const h1_inst_t *const H1_INST[H1_NINST] = {&h1_tide, &h1_knot, &h1_pip, &h1_lava, &h1_turbo, &h1_koi, &h1_urchin,
                                            &h1_ink, &h1_haunt, &h1_orbit};
const char *const H1_INST_N[H1_NINST] = {"tide", "knot", "pip", "lava", "turbo", "koi", "urchin", "ink", "haunt",
                                        "orbit"};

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

void h1_sine(f32 *restrict out, f32 x, f32 d, f32 g)
{
    H1_TWO(i, j) {
        out[j] += g * tsin_x2(x);
        x += d;
    }
}

void h1_wind(f32 *restrict out, uint32_t *seed, f32 s[2], const h1_bp_t *f, f32 g)
{
    const h1_bp_t fw = *f;
    f32 s0 = s[0] * H1_NZ, s1 = s[1] * H1_NZ;
    uint32_t u = *seed;
    g *= 1.0f / H1_NZ;
    H1_TWO(i, j) {
        const f32 nz = (f32)(int32_t)rng_next(&u);
        f32 bp;
        H1_BP(fw, s0, s1, nz, bp);
        out[j] += bp * g;
    }
    s[0] = s0 * (1.0f / H1_NZ);
    s[1] = s1 * (1.0f / H1_NZ);
    *seed = u;
}

void h1_bp_set(h1_bp_t *bp, f32 fc, f32 q, f32 isr)
{
    Svf f;
    svf_set(&f, fc, q, isr);
    bp->c1 = 2.0f * f.a1 - 1.0f;
    bp->c2 = 2.0f * f.a2;
    bp->c3 = 2.0f * f.a3;
}

f32 h1_draw01(uint32_t *u) { return rng_f(u); }

void h1_fresh(h1_voice_t *v, uint32_t seed, f32 spread)
{
    int i;
    if (!v->u[0]) v->u[0] = seed + v->idx * 7919u;
    if (v->env < 0.001f) {
        for (i = 0; i < 14; i++)
            v->s[i] = 0.0f;
        for (i = 0; i < 6; i++)
            v->ph[i] = fractf(v->r1 * (f32)(i + 1) * spread);
    }
}
