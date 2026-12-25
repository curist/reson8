/* SPDX-License-Identifier: MPL-2.0 */
/* The track bus's move is rounding, not sound: a fixed chord rendered through one bus (the level's product after the
 * sum) and through a bus a voice (the level's product on each voice's panned pair, then summed) differs only in the
 * last bits. What it isolates is the level's placement relative to the sum: both ways run voice_render and
 * synth_bus_out, so they share every stage and the voices' dry-gain ramps -- the -125.4 dBFS a whole render moves
 * against the pre-bus build comes from those ramps now converging on the pre-level gain, not from this placement (see
 * tests/host/synth_pcm.sh's reference history). The largest sample difference over eight blocks, dry and both sends,
 * must be under -140 dBFS (1e-7 against full scale); two configurations, centred at level 100 and panned at level 80,
 * so a panned voice's pair is covered too. Each way renders from the same snapshot of the synth (a second instance in
 * one process would share synth.c's global sample cache and meng_was), so the only difference is where the level's
 * product sits.
 *   tests/host/bus_test.sh */
/* hybrid-region: none -- the sound_default piano only, no set from the region's other sets; the base is res_base() (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "synth.h"
#include "res_fixture.h"                       /* plat_res over the region's payload */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */

#define N 256
#define BLOCKS 8
static uint8_t par[NTRK + 1][NTP];
static _Alignas(16) uint8_t mem[SYNTH_BYTES];
static uint8_t snap[SYNTH_BYTES];
static uint8_t snap_vx[NVOICE][VOICE_EXTRA];    /* the engines' own state, beside the struct (synth.c's vx) */
static int bad;

static void check(const char *what, int ok)
{
    printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

static void defaults(void)
{
    int t;
    memset(par, 0, sizeof par);
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_HYBRID);
}

static synth_t *fresh(void)
{
    synth_t *s = (synth_t *)(void *)mem;
    memset(mem, 0, SYNTH_BYTES);
    synth_init(s, par);
    synth_tempo(s, 120.0f);
    return s;
}

/* the engines' state is synth.c's vx[], not the struct: a way from the same state restores it too */
static void take(int vi)
{
    memcpy(snap_vx[vi], synth_host_vx(vi), VOICE_EXTRA);
}
static void give(int vi)
{
    memcpy((void *)synth_host_vx(vi), snap_vx[vi], VOICE_EXTRA);   /* (the test writes the block it read: not const) */
}

static void zero(float *x)
{
    memset(x, 0, sizeof(float) * N);
}

static void bus_block(synth_t *s, float *l, float *r, float *s1, float *s2)
{
    zero(l);
    zero(r);
    zero(s1);
    zero(s2);
    synth_prepare(s, N);
    synth_render_on(s, 0, 0, NVOICE, &(fq_sink_t){l, r, s1, s2, 0, 0}, N);
}

static void voice_block(synth_t *s, float *l, float *r, float *s1, float *s2)
{
    static float vl[N], vr[N], vs1[N], vs2[N];
    int vi, j;
    zero(l);
    zero(r);
    zero(s1);
    zero(s2);
    synth_prepare(s, N);
    for (vi = 0; vi < NVOICE; vi++) {
        if (synth_host_voice_trk(s, vi) != 0)
            continue;
        zero(vl);
        zero(vr);
        zero(vs1);
        zero(vs2);
        synth_host_stretch(s);                   /* (each voice's post a stretch of its own: the track posted once a
                                                  * voice here, which the engine's stretch never does) */
        synth_take_voice(s, 0, vi, &(fq_sink_t){vl, vr, vs1, vs2, 0, 0}, N, 1);   /* (a pair of its own, posted) */
        for (j = 0; j < N; j++) {
            l[j] += vl[j];
            r[j] += vr[j];
            s1[j] += vs1[j];
            s2[j] += vs2[j];
        }
    }
}

static float max_diff(const float *a, const float *b, int n)
{
    float m = 0.0f;
    int j;
    for (j = 0; j < n; j++) {
        float d = fabsf(a[j] - b[j]);
        if (d > m)
            m = d;
    }
    return m;
}

/* the chord both ways for BLOCKS blocks: the largest sample difference over L, R and both sends */
static void floor_run(const char *what, int level, int pan)
{
    static float L[N], R[N], S1[N], S2[N], PL[N], PR[N], PS1[N], PS2[N];
    static const int KEYS[4] = {48, 52, 55, 59};
    synth_t *s;
    float m = 0.0f, d, db;
    int i, k;

    defaults();
    par[0][TP_LEVEL] = (uint8_t)level;
    par[0][TP_PAN] = (uint8_t)pan;
    par[0][TP_SEND1] = 64;
    par[0][TP_SEND2] = 40;
    s = fresh();
    for (k = 0; k < 4; k++)
        synth_note_on(s, 0, KEYS[k], 100, 0, (uint32_t)(k + 1));
    for (i = 0; i < BLOCKS; i++) {
        memcpy(snap, mem, SYNTH_BYTES);
        for (k = 0; k < NVOICE; k++)
            take(k);
        bus_block(s, L, R, S1, S2);
        memcpy(mem, snap, SYNTH_BYTES);
        for (k = 0; k < NVOICE; k++)
            give(k);
        voice_block(s, PL, PR, PS1, PS2);
        d = max_diff(L, PL, N);
        if (d > m)
            m = d;
        d = max_diff(R, PR, N);
        if (d > m)
            m = d;
        d = max_diff(S1, PS1, N);
        if (d > m)
            m = d;
        d = max_diff(S2, PS2, N);
        if (d > m)
            m = d;
    }
    db = m > 0.0f ? 20.0f * log10f(m) : -999.0f;
    printf("%-40s largest difference %.3g (%.1f dBFS)\n", what, (double)m, (double)db);
    check(what, db < -140.0f);
}

int main(void)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    floor_run("the fixed chord, level 100, pan 64", 100, 64);
    floor_run("the fixed chord, level 80, pan 40", 80, 40);
    return bad != 0;
}
