/* SPDX-License-Identifier: MPL-2.0 */
/* The track bus (dsp/synth.c synth_bus_begin / voice_render / synth_bus_out): a track's voices sum into one pair
 * per core, and the level and the two sends are applied once, after the sum -- what an insert stage needs. One track,
 * two voices at level 100 and pan 64: the shared bus equals the per-voice path's sum to 1e-6 (the level's product moved
 * from each voice to the bus, a reassociation: docs/superpowers/specs/2026-11-29-one-effects-list-design.md); the sends
 * are (the voices' post-level mono sum) * the track's gains; a lone voice's bus output is exactly its per-voice output
 * (the bus adds nothing of its own); level 0 is exact silence; the track meter (synth_peak) follows the level after its
 * fader, not before it; and one track shared by the two cores (the voice queue: synth_take_voice into each core's pair,
 * synth_join_begin / synth_join_post after the wait), the second core's part alone with a voice given back
 * (join_second_only), or the track wholly on one core, is bit-identical to the same track on one core. A pair is
 * cleared where a track begins in it, never by the stretch's set-up: with both pairs dirty at a stretch's start (the
 * first core's the drums' scratch, the second's stale) the takes give the clean pairs' sink, bit for bit
 * (dirty_pair_first_take), and so does a range render (synth_bus_begin); synth_prepare clears neither. A post into
 * integer sinks is the same bits whole (the pair taken as the voices' integers) and cut at frames that are no multiple of
 * four or with the scope on it (the pair settled first), and flags its own core where a contribution passes the limit, and
 * only there (int_post).
 *   tests/host/bus_test.sh */
/* hybrid-region: none -- the sound_default piano only, no set from the region's other sets; the base is res_base() (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "synth.h"
#include "fixq.h"                             /* the sinks' flags (check) */
#include "res_fixture.h"                       /* plat_res over the region's payload */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */

#define N 256
static uint8_t par[NTRK + 1][NTP];
static _Alignas(16) uint8_t mem[SYNTH_BYTES];
static uint8_t snap[SYNTH_BYTES];            /* the voice state before a way's prepare: each way from the same one */
static int bad;

/* a case's verdict; a case that set an integer sink's flag (fixq.h: a contribution past its limit) is named and
 * fails -- no engine links here to clear it, and on the FM-1 that block is silenced and healed, so what the case
 * asserts of its samples is not what plays. The flag is cleared for the next case */
static void check(const char *what, int ok)
{
    if (fq_flag_take()) {
        printf("%-64s FAIL (an integer sink's flag: a contribution past its limit)\n", what);
        bad++;
    }
    printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

static void defaults(void)
{
    int t;
    memset(par, 0, sizeof par);                  /* the conductor's row too: the shared LFO off */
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

static void zero(float *x)
{
    memset(x, 0, sizeof(float) * N);
}

/* one block through the track's shared bus: the engine's path (synth_render_on, its lead renders the whole group) */
static void bus_block(synth_t *s, float *l, float *r, float *s1, float *s2)
{
    zero(l);
    zero(r);
    zero(s1);
    zero(s2);
    synth_prepare(s, N);
    synth_render_on(s, 0, 0, NVOICE, &(fq_sink_t){l, r, s1, s2, 0, 0}, N);
}

/* the same voices, each through a bus of its own: the per-voice path's sum. mono: each voice's post-level mono, added */
static void voice_block(synth_t *s, float *l, float *r, float *s1, float *s2, float *mono)
{
    static float vl[N], vr[N], vs1[N], vs2[N];
    int vi, j;
    zero(l);
    zero(r);
    zero(s1);
    zero(s2);
    if (mono)
        zero(mono);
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
            if (mono)
                mono[j] += (vl[j] + vr[j]) * 0.5f;
        }
    }
}

static int close_to(const float *a, const float *b, int n, float tol)
{
    int j;
    for (j = 0; j < n; j++)
        if (!(fabsf(a[j] - b[j]) <= tol))
            return 0;
    return 1;
}

static int same_bits(const float *a, const float *b, int n)
{
    return memcmp(a, b, sizeof(float) * (size_t)n) == 0;
}

/* a block is the whole pair (N == SYN_BUS), so a check reads the frames just rendered */
static void poison(synth_t *s)                    /* every half at a value no voice gives: a block's pair left stale */
{
    int c, d, j;
    for (c = 0; c < 2; c++)
        for (d = 0; d < 2; d++) {
            float *b = synth_host_bus(s, c, d);
            for (j = 0; j < N; j++)
                b[j] = 0.25f;
        }
}
static int pair_is(synth_t *s, int core, float v)   /* both sides of a core's pair, the block's frames all v */
{
    int j, d;
    for (d = 0; d < 2; d++) {
        const float *b = synth_host_bus(s, core, d);
        for (j = 0; j < N; j++)
            if (b[j] != v)
                return 0;
    }
    return 1;
}

int main(void)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    static float L[N], R[N], S1[N], S2[N], PL[N], PR[N], PS1[N], PS2[N], mono[N];
    synth_t *a;
    int j, v0 = -1, v1 = -1, v2 = -1, held0, held1, posted;
    float g1, g2;

    /* the shared bus against the per-voice path: two voices, sends on */
    defaults();
    par[0][TP_SEND1] = 64;
    par[0][TP_SEND2] = 32;
    a = fresh();
    synth_note_on(a, 0, 48, 100, 0, 1);
    synth_note_on(a, 0, 55, 100, 0, 2);
    memcpy(snap, mem, SYNTH_BYTES);
    bus_block(a, L, R, S1, S2);
    memcpy(mem, snap, SYNTH_BYTES);
    voice_block(a, PL, PR, PS1, PS2, mono);
    check("two voices: the bus's L/R are the per-voice sum (1e-6)",
          close_to(L, PL, N, 1e-6f) && close_to(R, PR, N, 1e-6f));
    g1 = 64.0f * (1.0f / 127.0f);
    g2 = 32.0f * (1.0f / 127.0f);
    {
        int ok = 1;
        for (j = 0; j < N; j++)
            ok &= fabsf(S1[j] - mono[j] * g1) <= 1e-6f && fabsf(S2[j] - mono[j] * g2) <= 1e-6f;
        check("the sends are the voices' mono sum * the track's gains (1e-6)", ok);
    }

    /* a lone voice: the bus adds nothing of its own (bit for bit) */
    defaults();
    a = fresh();
    synth_note_on(a, 0, 60, 100, 0, 1);
    memcpy(snap, mem, SYNTH_BYTES);
    bus_block(a, L, R, S1, S2);
    memcpy(mem, snap, SYNTH_BYTES);
    voice_block(a, PL, PR, PS1, PS2, 0);
    check("a lone voice: the bus's output is its per-voice output, bit for bit",
          same_bits(L, PL, N) && same_bits(R, PR, N) && same_bits(S1, PS1, N) && same_bits(S2, PS2, N));

    /* level 0: nothing into the dry or either send */
    defaults();
    par[0][TP_LEVEL] = 0;
    par[0][TP_SEND1] = 64;
    a = fresh();
    synth_note_on(a, 0, 48, 100, 0, 1);
    synth_note_on(a, 0, 55, 100, 0, 2);
    bus_block(a, L, R, S1, S2);
    {
        int silent = 1;
        for (j = 0; j < N; j++)
            silent &= L[j] == 0.0f && R[j] == 0.0f && S1[j] == 0.0f && S2[j] == 0.0f;
        check("level 0: silence, dry and both sends", silent);
    }

    /* the meter after its fader: TP_LEVEL reaches synth_peak (-> trk_peak -> the UI), not just the audio. The meter
     * shown is the block before's (synth_prepare publishes what the bus kept), so two blocks; a fresh synth clears synth_peak */
    {
        uint16_t p100, p50, p0;
        defaults();                              /* (sound_default's level is 100) */
        a = fresh();
        synth_note_on(a, 0, 48, 100, 0, 1);
        bus_block(a, L, R, S1, S2);
        bus_block(a, L, R, S1, S2);
        p100 = synth_peak[0];

        defaults();
        par[0][TP_LEVEL] = 50;
        a = fresh();
        synth_note_on(a, 0, 48, 100, 0, 1);
        bus_block(a, L, R, S1, S2);
        bus_block(a, L, R, S1, S2);
        p50 = synth_peak[0];

        defaults();
        par[0][TP_LEVEL] = 0;
        a = fresh();
        synth_note_on(a, 0, 48, 100, 0, 1);
        bus_block(a, L, R, S1, S2);
        bus_block(a, L, R, S1, S2);
        p0 = synth_peak[0];

        check("the meter follows the level: 0 at level 0, an eighth of level 100's at 50",
              p0 == 0 && p100 > 0 && p50 > 0 &&
              fabsf((float)p50 - (float)p100 * (tp_level_gain(50) / tp_level_gain(100))) <= 2.0f);
    }

    /* the meter is the track's own output: the loudest sample the bus gave its pair (after the inserts and the fader),
     * not the loudest voice's. Two voices, a fifth apart: their sum is what the track plays. The next block's prepare
     * publishes it, against the fall of the value before */
    {
        float pk = 0.0f;
        uint32_t q, old;
        defaults();
        a = fresh();
        synth_note_on(a, 0, 48, 100, 0, 1);
        synth_note_on(a, 0, 55, 100, 0, 2);
        bus_block(a, L, R, S1, S2);
        bus_block(a, L, R, S1, S2);
        for (j = 0; j < N; j++) {
            pk = fabsf(L[j]) > pk ? fabsf(L[j]) : pk;
            pk = fabsf(R[j]) > pk ? fabsf(R[j]) : pk;
        }
        old = synth_peak[0];
        synth_prepare(a, N);
        q = (uint32_t)(fminf(pk, 2.0f) * 16383.5f);
        old -= old >> 4;
        check("the meter is the track's summed output (two voices), as the next block publishes it",
              pk > 0.0f && synth_peak[0] == (q > old ? q : old));
    }

    /* one track shared by the cores (the voice queue, data-centric render spec 1.5): each core's part in its own pair
     * through synth_take_voice, joined after the wait (synth_join_begin: the second's into the first's), then the level
     * and the sends once (synth_join_post): bit-identical to one core */
    defaults();
    par[0][TP_SEND1] = 64;
    a = fresh();
    synth_note_on(a, 0, 48, 100, 0, 1);
    synth_note_on(a, 0, 55, 100, 0, 2);
    synth_note_on(a, 0, 60, 100, 0, 3);
    memcpy(snap, mem, SYNTH_BYTES);
    for (j = 0; j < NVOICE; j++)
        if (synth_host_voice_trk(a, j) == 0) {
            if (v0 < 0)
                v0 = j;
            else if (v1 < 0)
                v1 = j;
            else if (v2 < 0)
                v2 = j;
        }
    memcpy(mem, snap, SYNTH_BYTES);
    bus_block(a, PL, PR, PS1, PS2);               /* the whole track on one core (synth_render_on) */
    memcpy(mem, snap, SYNTH_BYTES);
    zero(L);
    zero(R);
    zero(S1);
    zero(S2);
    synth_prepare(a, N);
    synth_take_voice(a, 1, v0, &(fq_sink_t){L, R, S1, S2, 0, 0}, N, 0);   /* the second core's part */
    synth_take_voice(a, 0, v2, &(fq_sink_t){L, R, S1, S2, 0, 0}, N, 0);   /* the first core's, from the other end */
    synth_take_voice(a, 0, v1, &(fq_sink_t){L, R, S1, S2, 0, 0}, N, 0);
    held1 = synth_held(a, 1);
    held0 = synth_held(a, 0);
    synth_join_begin(a, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
    posted = synth_join_post(a, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
    check("a track shared by the cores, joined after the wait, is the one-core bus, bit for bit",
          v2 >= 0 && held1 == 1 && held0 == 2 && posted == 1 &&
          same_bits(L, PL, N) && same_bits(R, PR, N) && same_bits(S1, PS1, N) && same_bits(S2, PS2, N));
    check("the join released both pairs (nothing held, a second post posts nothing)",
          synth_held(a, 0) == 0 && synth_held(a, 1) == 0 && synth_join_post(a, &(fq_sink_t){L, R, S1, S2, 0, 0}, N) == 0);

    /* join_second_only: the second core holds the shared part, the first core none of it, one voice given back
     * (rendered by the first core after the wait, into the pair the join gave the track): the same as one core */
    memcpy(mem, snap, SYNTH_BYTES);
    zero(L);
    zero(R);
    zero(S1);
    zero(S2);
    synth_prepare(a, N);
    synth_take_voice(a, 1, v0, &(fq_sink_t){L, R, S1, S2, 0, 0}, N, 0);
    synth_take_voice(a, 1, v1, &(fq_sink_t){L, R, S1, S2, 0, 0}, N, 0);
    held0 = synth_held(a, 0);
    synth_join_begin(a, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
    synth_take_voice(a, 0, v2, &(fq_sink_t){L, R, S1, S2, 0, 0}, N, 0);   /* the voice both gave back */
    held1 = synth_held(a, 0);
    posted = synth_join_post(a, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
    check("join_second_only: the second core's part, one voice given back, is the one-core bus, bit for bit",
          held0 == 0 && held1 == 3 && posted == 1 &&
          same_bits(L, PL, N) && same_bits(R, PR, N) && same_bits(S1, PS1, N) && same_bits(S2, PS2, N));

    /* a track wholly on one core, posted when the core takes its innermost voice (post): the one-core bus, and the
     * pair holds nothing after it (the join after the wait has nothing to do) */
    memcpy(mem, snap, SYNTH_BYTES);
    zero(L);
    zero(R);
    zero(S1);
    zero(S2);
    synth_prepare(a, N);
    synth_take_voice(a, 1, v0, &(fq_sink_t){L, R, S1, S2, 0, 0}, N, 0);
    synth_take_voice(a, 1, v1, &(fq_sink_t){L, R, S1, S2, 0, 0}, N, 0);
    synth_take_voice(a, 1, v2, &(fq_sink_t){L, R, S1, S2, 0, 0}, N, 1);
    held1 = synth_held(a, 1);
    synth_join_begin(a, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
    posted = synth_join_post(a, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
    check("a track wholly on the second core, posted at its innermost voice: the one-core bus, nothing left to join",
          held1 == 0 && posted == 0 &&
          same_bits(L, PL, N) && same_bits(R, PR, N) && same_bits(S1, PS1, N) && same_bits(S2, PS2, N));

    /* dirty_pair_first_take: a pair is cleared by a track's first take (synth_take_voice, its pair holding no track:
     * bus_trk 0xFF), not by the stretch's set-up -- so the first core's pair left as the drums' scratch (0.25) and the
     * second's stale (0.5, a dropped job's) give the clean pairs' sink, bit for bit: the track shared by the cores, and
     * the track wholly on each core (posted at its innermost voice) */
    {
        static float CL[N], CR[N], CS1[N], CS2[N];
        int c, d, way, ok_trk = 1;
        for (way = 0; way < 3; way++) {           /* 0 shared, 1 wholly on the first core, 2 wholly on the second */
            int dirty;
            for (dirty = 0; dirty < 2; dirty++) {
                float *l = dirty ? L : CL, *r = dirty ? R : CR, *s1 = dirty ? S1 : CS1, *s2 = dirty ? S2 : CS2;
                const fq_sink_t k = {l, r, s1, s2, 0, 0};
                memcpy(mem, snap, SYNTH_BYTES);
                zero(l);
                zero(r);
                zero(s1);
                zero(s2);
                synth_prepare(a, N);
                for (c = 0; c < 2; c++)
                    for (d = 0; d < 2; d++) {
                        float *b = synth_host_bus(a, c, d);
                        for (j = 0; j < N; j++)
                            b[j] = dirty ? (c ? 0.5f : 0.25f) : 0.0f;
                    }
                ok_trk &= synth_host_bus_trk(a, 0) == 0xFF && synth_host_bus_trk(a, 1) == 0xFF;
                if (way == 0) {
                    synth_take_voice(a, 1, v0, &k, N, 0);
                    synth_take_voice(a, 0, v2, &k, N, 0);
                    synth_take_voice(a, 0, v1, &k, N, 0);
                    synth_join_begin(a, &k, N);
                    synth_join_post(a, &k, N);
                } else {
                    c = way == 2;
                    synth_take_voice(a, c, v0, &k, N, 0);
                    synth_take_voice(a, c, v1, &k, N, 0);
                    synth_take_voice(a, c, v2, &k, N, 1);
                }
            }
            check(way == 0 ? "dirty_pair_first_take: shared, dirty pairs give the clean pairs' sink, bit for bit" :
                  way == 1 ? "dirty_pair_first_take: on the first core, the drums' scratch left in its pair" :
                             "dirty_pair_first_take: on the second core, a stale pair",
                  same_bits(L, CL, N) && same_bits(R, CR, N) && same_bits(S1, CS1, N) && same_bits(S2, CS2, N) &&
                  same_bits(L, PL, N) && same_bits(R, PR, N) && same_bits(S1, PS1, N) && same_bits(S2, PS2, N));
        }
        check("dirty_pair_first_take: both pairs hold no track at a stretch's start (bus_trk 0xFF)", ok_trk);
    }

    /* int_post: one pair of integers posted into integer sinks whole, in unaligned pieces, and scoped */
    {
        static float O[3][4][N];
        static const int CUT[] = {61, 3, 1, 130, 61};
        int way, i, d, c = 0, f0, f1;
        defaults();
        par[0][TP_LEVEL] = 127;
        par[0][TP_SEND1] = 127;
        par[0][TP_SEND2] = 40;
        a = fresh();
        synth_note_on(a, 0, 48, 100, 0, 1);
        synth_prepare(a, N);
        memset(O, 0, sizeof O);
        for (way = 0; way < 3; way++) {
            int at = 0;
            synth_scope_track(a, way == 2 ? 0 : -1);
            for (i = 0; at < N; i++) {
                const int m = way == 1 ? CUT[i] : N;
                for (d = 0; d < 2; d++)
                    for (j = 0; j < m; j++) {
                        const uint32_t u = (uint32_t)(((at + j) * 7919 + d * 104729) % 65521 - 32760) << 10;
                        memcpy(&synth_host_bus(a, c, d)[j], &u, 4);
                    }
                synth_host_stretch(a);
                synth_bus_out(a, c, 0, &(fq_sink_t){O[way][0] + at, O[way][1] + at, O[way][2] + at, O[way][3] + at,
                                                    FQ_GRP, FQ_SND}, m);
                at += m;
            }
        }
        check("int_post: whole and in unaligned pieces, the same bits", !memcmp(O[0], O[1], sizeof O[0]));
        check("int_post: with the scope on the track, the same bits", !memcmp(O[0], O[2], sizeof O[0]));
        synth_scope_track(a, -1);
        for (i = 0; i < 2; i++) {                /* (both sides at a full negative, which the level takes past
                                                  * the limit, then at an eighth of full, within it) */
            const uint32_t u = i ? 0x10000000u : 0x80000000u;
            for (d = 0; d < 2; d++)
                for (j = 0; j < N; j++)
                    memcpy(&synth_host_bus(a, 1, d)[j], &u, 4);
            fq_flag[0] = fq_flag[1] = 0;
            synth_host_stretch(a);
            synth_bus_out(a, 1, 0, &(fq_sink_t){O[0][0], O[0][1], O[0][2], O[0][3], FQ_GRP, FQ_SND}, N);
            f0 = fq_flag[0], f1 = fq_flag[1];
            fq_flag[0] = fq_flag[1] = 0;
            check(i ? "int_post: a pair within the limit raises no flag" :
                      "int_post: a pair past the limit flags its own core alone", f0 == 0 && f1 == !i);
        }
    }

    /* a range render (synth_render_on: the drums group's) over both pairs stale: synth_bus_begin clears its core's pair
     * at the track's start, so the clean block's audio, bit for bit; and no stretch's set-up clears a pair (synth_prepare
     * leaves both as they were: a track's first take or synth_bus_begin does it) */
    defaults();
    par[0][TP_SEND1] = 64;
    a = fresh();
    synth_note_on(a, 0, 48, 100, 0, 1);
    synth_note_on(a, 0, 55, 100, 0, 2);
    memcpy(snap, mem, SYNTH_BYTES);
    bus_block(a, PL, PR, PS1, PS2);
    memcpy(mem, snap, SYNTH_BYTES);
    poison(a);
    synth_prepare(a, N);
    check("prepare clears neither pair (a track's first take does)", pair_is(a, 0, 0.25f) && pair_is(a, 1, 0.25f));
    zero(L);
    zero(R);
    zero(S1);
    zero(S2);
    synth_render_on(a, 0, 0, NVOICE, &(fq_sink_t){L, R, S1, S2, 0, 0}, N);
    check("a range render over a stale pair: the clean block, bit for bit (synth_bus_begin)",
          same_bits(L, PL, N) && same_bits(R, PR, N) && same_bits(S1, PS1, N) && same_bits(S2, PS2, N));

    return bad != 0;
}
