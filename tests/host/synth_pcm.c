/* SPDX-License-Identifier: MPL-2.0 */
/* The hybrid voices THROUGH synth.c (docs/superpowers/plans/2026-11-15-engine-subtraction.md, Task C): the voices in
 * the extras arena (one block each, sixteen of them), a steal, the seventeenth note, a retrigger, the sample-attack
 * cache reused across voices, the two core ranges adding up the same either way round, sends and width, and that a
 * 1/7/64/127/256 frame partition renders the same audio. hybrid_render gates the engine alone; this gates what the
 * synth's arena, cache, chunk and mix paths do with it.
 *   tests/host/synth_pcm.sh save    (before a change: tests/fixtures/synth_pcm.ref)
 *   tests/host/synth_pcm.sh check   (after it: exit 1 on any difference) */
/* hybrid-region: none -- the sound_default piano only, no set from the region's other sets; the base is res_base() (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "synth.h"
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */

#define N 256
static uint8_t par[NTRK + 1][NTP];
static _Alignas(16) uint8_t smem[SYNTH_BYTES];
static synth_t *S = (synth_t *)smem;
static float L[N], R[N], S1[N], S2[N];

/* one accumulator PER CHANNEL: the four buffers are hashed channel by channel, so a different call split (each call
 * hashing its own stretch) still feeds each accumulator the same stream in the same order. Interleaving the channels
 * per call would make the fingerprint depend on the split and prove nothing. */
#define NCH 4                                        /* L, R, send I, send II */
static uint64_t h[NCH];
static float energy;
static void hash_init(void)
{
    int c;
    for (c = 0; c < NCH; c++)
        h[c] = 1469598103934665603ull;
    energy = 0.0f;
}
static void hash_buf(int c, const float *x, int n)
{
    int i, k;
    for (i = 0; i < n; i++) {
        uint32_t u;
        memcpy(&u, &x[i], 4);
        energy += x[i] * x[i];
        for (k = 0; k < 4; k++) {
            h[c] ^= (u >> (8 * k)) & 0xFFu;
            h[c] *= 1099511628211ull;
        }
    }
}
static uint64_t hsum(void)                            /* the four channels folded into one number */
{
    uint64_t v = h[0];
    int c;
    for (c = 1; c < NCH; c++)
        v = (v << 7 | v >> 57) ^ h[c];
    return v;
}
static void out(const char *name) { printf("%-34s %016llx %10.4g\n", name, (unsigned long long)hsum(), (double)energy); }

/* one hybrid track: the default sound, its own filter off, the amp envelope held open */
static void hybrid_track(int t, int width)
{
    sound_default(par[t], EG_HYBRID);
    par[t][TP_FTYPE] = FT_DYNAMIC;
    par[t][TP_S] = 127;
    par[t][TP_X3] = (uint8_t)width;
}

static void reset(int width)
{
    int t;
    for (t = 0; t < NTRK; t++) {
        sound_default(par[t], EG_HYBRID);
        par[t][TP_FTYPE] = FT_DYNAMIC;
        par[t][TP_S] = 127;
        par[t][TP_SEND1] = 0;
        par[t][TP_SEND2] = 0;
    }
    memset(par[SY_GLFO_TRK], 0, NTP);
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    hybrid_track(0, width);
}

/* frames rendered in calls of `m` (the last one shorter), `order`: 0 low then high, 1 high then low */
static void render(uint32_t frames, int m, int order)
{
    uint32_t done = 0;
    while (done < frames) {
        uint32_t n = frames - done < (uint32_t)m ? frames - done : (uint32_t)m;
        memset(L, 0, sizeof L);
        memset(R, 0, sizeof R);
        memset(S1, 0, sizeof S1);
        memset(S2, 0, sizeof S2);
        synth_prepare(S, n);
        if (order) {
            synth_render(S, NVOICE / 2, NVOICE, L, R, S1, S2, n);
            synth_render(S, 0, NVOICE / 2, L, R, S1, S2, n);
        } else {
            synth_render(S, 0, NVOICE / 2, L, R, S1, S2, n);
            synth_render(S, NVOICE / 2, NVOICE, L, R, S1, S2, n);
        }
        hash_buf(0, L, (int)n);
        hash_buf(1, R, (int)n);
        hash_buf(2, S1, (int)n);
        hash_buf(3, S2, (int)n);
        done += n;
    }
}

int main(void)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    int i;

    /* four voices: the whole shared pool at once */
    reset(64);
    hash_init();
    for (i = 0; i < 4; i++)
        synth_note_on(S, 0, 48 + i * 5, 100 - i * 5, 0, (uint32_t)i + 1);
    render(4 * N, N, 0);
    out("pool four voices");

    /* a fifth note: five voices, no steal (no engine has a pool of its own any more) */
    reset(64);
    hash_init();
    for (i = 0; i < 5; i++)
        synth_note_on(S, 0, 48 + i * 5, 100, 0, (uint32_t)i + 1);
    render(4 * N, N, 0);
    printf("%-34s %d voices\n", "five felt notes, five voices", synth_voices_used(S));
    out("five felt notes");

    /* the seventeenth note: sixteen held over four tracks, then one more, rendered across the steal's fade and the
     * new attack (voice_take writes the new state only after the old note has faded) */
    reset(64);
    hash_init();
    for (i = 0; i < 16; i++)
        synth_note_on(S, i % 4, 40 + 2 * i, 100, 0, (uint32_t)i + 1);   /* (four a track: under the share) */
    render(N, N, 0);                             /* (the sixteen sounding before the seventeenth arrives) */
    synth_note_on(S, 0, 72, 100, 0, 99);
    render(8 * N, N, 0);
    printf("%-34s %d voices after the steal\n", "seventeenth note steals", synth_voices_used(S));
    out("seventeenth note, after the fade");

    /* a repeated strike on the same key: the retrigger path, the tail kept and the attack faded over */
    reset(64);
    hash_init();
    synth_note_on(S, 0, 60, 110, 0, 7);
    render(N, N, 0);
    synth_note_on(S, 0, 60, 110, 0, 7);
    render(3 * N, N, 0);
    out("retrigger same key");

    /* the sample-attack caches, one per voice, four voices on the same set */
    reset(32);
    hash_init();
    for (i = 0; i < 4; i++)
        synth_note_on(S, 0, 60 + i, 100, 0, (uint32_t)i + 20);
    render(3 * N, N, 0);
    out("attack caches four voices");

    /* the two core ranges: the same total either way round */
    {
        uint64_t a;
        reset(64);
        hash_init();
        for (i = 0; i < 4; i++)
            synth_note_on(S, 0, 48 + i * 5, 100, 0, (uint32_t)i + 40);
        render(3 * N, N, 0);
        a = hsum();
        reset(64);
        hash_init();
        for (i = 0; i < 4; i++)
            synth_note_on(S, 0, 48 + i * 5, 100, 0, (uint32_t)i + 40);
        render(3 * N, N, 1);
        printf("%-34s %s\n", "core ranges add up", a == hsum() ? "the same either way round" : "MISMATCH");
        if (a != hsum())
            return 1;
    }

    /* sends and width: both send buses and the engine's own stereo */
    reset(20);
    par[0][TP_SEND1] = 70;
    par[0][TP_SEND2] = 40;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    hash_init();
    for (i = 0; i < 3; i++)
        synth_note_on(S, 0, 55 + i * 7, 100, 0, (uint32_t)i + 60);
    render(3 * N, N, 0);
    out("sends and width");

    /* the partition: the same frames in 1, 7, 64, 127 and 256 frame calls must hash the same */
    {
        static const int MS[5] = {1, 7, 64, 127, 256};
        uint64_t ref = 0;
        int k, bad = 0;
        for (k = 0; k < 5; k++) {
            reset(64);
            hash_init();
            for (i = 0; i < 3; i++)
                synth_note_on(S, 0, 50 + i * 4, 100, 0, (uint32_t)i + 80);
            render(2 * N, MS[k], 0);
            if (k == 0)
                ref = hsum();
            else if (hsum() != ref)
                bad = 1;
            printf("%-34s %016llx\n", k == 0 ? "partition 1 (the reference)" : "", (unsigned long long)hsum());
        }
        printf("%-34s %s\n", "partition independence", bad ? "DIFFERS" : "1/7/64/127/256 agree");
        if (bad)
            return 1;
    }
    return 0;
}
