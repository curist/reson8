/* SPDX-License-Identifier: MPL-2.0 */
/* The mod envelopes' target walk (landing 6b, spec §7: "the guarantee is a test"). For every synth engine (h1 with each
 * instrument) and each of the fifteen targets: a note held 200 ms, the envelope (attack 0, decay 40, sustain 0, amount
 * +100 %) moving from 100 ms. A target menv_target_ok takes must change the voice's chunk configuration or its output
 * in the time the envelope moves, against the same note with the envelope off; one it refuses must change nothing.
 * Then a kit and a MIDI track take none, and the pulse's cost is priced at the envelopes' reach (S17).
 *   build/host/menv_walk            (tests/host/menv_walk_test.sh builds it) */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "synth.h"
#include "res_fixture.h"
#include "res_base.h"
#include "h1/h1_inst.h"
#include "lofi.h"
#include "hybrid.h"
#include "instruments.h"

static int bad;
#define N 64
static int CH = 138, CH_ON = 69;                 /* chunks of 64 frames: 200 ms, the envelope moving from 100 ms (a held
                                                  * set's vibrato has an onset: its walk starts later) */
static uint8_t par[NTRK + 1][NTP];
static _Alignas(16) uint8_t mem[SYNTH_BYTES];
static synth_t *S = (synth_t *)mem;
static float L[N], R[N], S1[N], S2[N];

static void reset(void)
{
    int t;
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_HYBRID);
    synth_init(S, par);
    synth_tempo(S, 120.0f);
}
static void blk(void)
{
    memset(L, 0, sizeof L);
    memset(R, 0, sizeof R);
    memset(S1, 0, sizeof S1);
    memset(S2, 0, sizeof S2);
    synth_prepare(S, N);
    synth_render(S, 0, NVOICE, L, R, S1, S2, N);
}
/* one run of an engine's sound: the target i's envelope on from CH_ON (i < 0: off). A fingerprint of everything the
 * voice's configuration and the left and right outputs did from there on */
static uint64_t run(const uint8_t *snd, int i)
{
    uint64_t h = 1469598103934665603ull;
    int c, k, n;
    reset();
    memcpy(par[0], snd, NTP);
    synth_note_on(S, 0, 76, 100, 0, 1);   /* (not 60: the key tracking's centre) */
    for (c = 0; c < CH; c++) {
        if (c == CH_ON && i >= 0) {
            par[0][TP_ME(0, ME_TGT)] = (uint8_t)(i + 1);
            par[0][TP_ME(0, ME_A)] = 0;
            par[0][TP_ME(0, ME_D)] = 40;
            par[0][TP_ME(0, ME_S)] = 0;
            par[0][TP_ME(0, ME_R)] = 64;
            par[0][TP_ME(0, ME_AMT)] = 127;
            par[0][TP_ME(0, ME_LOOP)] = 0;
        }
        blk();
        if (c < CH_ON)
            continue;
        for (k = 0; k < N; k++) {
            uint32_t u[2];
            memcpy(&u[0], &L[k], 4);
            memcpy(&u[1], &R[k], 4);
            for (n = 0; n < 8; n++) {
                h ^= (u[n >> 2] >> (8 * (n & 3))) & 0xFFu;
                h *= 1099511628211ull;
            }
        }
        for (k = SHC_CUT_OCT; k <= SHC_HPK; k++) {
            float f = synth_host_voice_cfg(S, 0, k);
            uint32_t u;
            memcpy(&u, &f, 4);
            h ^= u;
            h *= 1099511628211ull;
        }
    }
    return h;
}
/* what a target needs from the sound to be heard at all (not a reason to skip it): a knob that scales or times another
 * part is walked with that part alive */
static void context(int engine, int p, uint8_t *s)
{
    if (engine == EG_PM && p == TP_X1)
        s[TP_E4] = 40;                           /* (the fm index falls toward X1's floor: E4 0 holds it) */
    if (engine == EG_PULSE && p == TP_X3)
        s[TP_X1] = 37;                           /* (the ring is osc 2 times osc 1: osc 2 at +12) */
    if (engine == EG_FRAMES) {                   /* (the scan envelope: its depth X1, still rising at 100 ms with an attack of 100
                                                  * (1.4 s), decaying then with a decay of 100 and an attack of 0) */
        if (p == TP_X1)
            s[TP_X2] = s[TP_X3] = 100;
        if (p == TP_X2)
            s[TP_X1] = 127, s[TP_X3] = 100, s[TP_X2] = 100;
        if (p == TP_X3)
            s[TP_X1] = 127, s[TP_X2] = 0, s[TP_X3] = 100;
    }
}
static int walk(const char *name, int engine, int e1, int e2, int inst, int *taken, int *refused, int *nothing)
{
    uint8_t snd[NTP];
    int i, fails = 0;
    sound_default(snd, engine);
    if (engine == EG_H1)
        snd[TP_X1] = (uint8_t)inst;
    if (e1 >= 0)
        snd[TP_E1] = (uint8_t)e1;
    if (e2 >= 0)
        snd[TP_E2] = (uint8_t)e2;
    snd[TP_S] = 127;                             /* (a held note) */
    snd[TP_R] = 127;
    snd[TP_LTYPE] = LT_OFF;
    CH_ON = engine == EG_HYBRID && e1 >= 3 ? 500 : 69;   /* (the held sets' vibrato starts after its onset: walked a second in) */
    CH = CH_ON + 69;
    taken[0] = refused[0] = nothing[0] = 0;
    for (i = 0; i < menv_targets(); i++) {
        const int ok = menv_target_ok(snd, i), p = menv_target_par(i);
        uint8_t s2[NTP];
        uint64_t a, b;
        memcpy(s2, snd, NTP);
        if (ok && p != LD_PITCH) {
            const tp_info_t *in = tp_info_par(p, snd);
            s2[p] = (uint8_t)((in->lo + in->hi) / 2);   /* (the knob mid-range: not at an end the envelope clamps to) */
            context(engine, p, s2);
        }
        a = run(s2, -1);
        b = run(s2, i);
        if (ok && a == b) {
            printf("FAIL %s: target %d (%s) is taken and moves nothing\n", name, i,
                   p == LD_PITCH ? "pitch" : tp_info_par(p, snd)->name);
            nothing[0]++, fails++;
        } else if (!ok && a != b) {
            printf("FAIL %s: target %d is refused and moves the voice\n", name, i);
            fails++;
        } else if (ok)
            taken[0]++;
        else
            refused[0]++;
    }
    printf("%-10s taken %2d  refused %2d  moves nothing %d\n", name, taken[0], refused[0], nothing[0]);
    return fails;
}
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}
int main(void)
{
    static const struct { const char *name; int engine, e1, e2, inst; } E[] = {
        {"hyb piano", EG_HYBRID, 0, -1, 0}, {"hyb guitar", EG_HYBRID, 1, -1, 0}, {"hyb bass", EG_HYBRID, 2, -1, 0},
        {"hyb flute", EG_HYBRID, 3, -1, 0}, {"hyb trumpet", EG_HYBRID, 4, -1, 0}, {"hyb violin", EG_HYBRID, 5, -1, 0},
        {"pm", EG_PM, -1, -1, 0}, {"pulse", EG_PULSE, -1, -1, 0},
        {"lofi 4bit", EG_LOFI, CF_4BIT, CW_PLS, 0}, {"lofi 4b2", EG_LOFI, CF_4B2, CW_PLS, 0},
        {"lofi 8bit", EG_LOFI, CF_8BIT, CW_PLS, 0}, {"lofi step", EG_LOFI, CF_STEP, CW_PLS, 0},
        {"lofi wram", EG_LOFI, CF_4BIT, CW_WRAM, 0}, {"frames", EG_FRAMES, -1, -1, 0},
        {"h1 tide", EG_H1, -1, -1, H1_TIDE}, {"h1 knot", EG_H1, -1, -1, H1_KNOT}, {"h1 pip", EG_H1, -1, -1, H1_PIP},
        {"h1 lava", EG_H1, -1, -1, H1_LAVA}, {"h1 turbo", EG_H1, -1, -1, H1_TURBO}};
    int e, i, t, r, z;
    res_base();
    hyb_bank_hook_set(instr_find);               /* (the hybrid's sets from the region, as the firmware plays them) */
    hyb_resolve_all();                         /* (as app_init: the render parses no set) */
    for (e = 0; e < (int)(sizeof E / sizeof E[0]); e++)
        bad += walk(E[e].name, E[e].engine, E[e].e1, E[e].e2, E[e].inst, &t, &r, &z);
    {   /* a kit and a MIDI track: no mod envelopes */
        uint8_t kit[NTP], mid[NTP];
        int any = 0;
        sound_default(kit, EG_DRUMLINE);
        sound_default(mid, EG_MIDI);
        for (i = 0; i < menv_targets(); i++)
            any |= menv_target_ok(kit, i) | menv_target_ok(mid, i);
        check("a kit and a MIDI track take no target", !any);
    }
    {   /* the pulse's cost at the envelopes' reach (S17) */
        uint8_t p[NTP];
        int base, reach, i4 = -1;
        for (i = 0; i < menv_targets(); i++)
            if (menv_target_par(i) == TP_X4)
                i4 = i;
        reset();
        sound_default(p, EG_PULSE);
        p[TP_X4] = 127;
        memcpy(par[0], p, NTP);
        synth_init(S, par);
        reach = synth_host_pulse_cost(S, 0);
        p[TP_X4] = 0;
        memcpy(par[0], p, NTP);
        base = synth_host_pulse_cost(S, 0);
        p[TP_ME(0, ME_TGT)] = (uint8_t)(i4 + 1);
        p[TP_ME(0, ME_AMT)] = 127;
        memcpy(par[0], p, NTP);
        check("pulse: X4 0 with env 1 on X4 at +100 % costs what X4 127 does",
              i4 >= 0 && base < reach && synth_host_pulse_cost(S, 0) == reach);
        p[TP_ME(0, ME_AMT)] = 64;                /* (no positive amount) */
        memcpy(par[0], p, NTP);
        check("pulse: an amount of 0 or less prices the knob", synth_host_pulse_cost(S, 0) == base);
        p[TP_ME(0, ME_AMT)] = 127;
        p[TP_X4] = 64;                           /* (the reach is clamped at the knob's end, and the knob's own is not lowered) */
        memcpy(par[0], p, NTP);
        check("pulse: the reach is the clamped top (X4 64 + 100 % = 127)", synth_host_pulse_cost(S, 0) == reach);
    }
    printf("%s\n", bad ? "menv-walk: FAIL" : "menv-walk: ok");
    return bad != 0;
}
