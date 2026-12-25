/* SPDX-License-Identifier: MPL-2.0 */
/* The voice's chunk (synth.c voice_chunk) over random playing: every engine, with held notes long enough to stand still
 * and, over them, knobs and locks, the LFOs, the mod envelopes, glides and bends, the performance's offsets, characters,
 * steals, re-strikes, engine and scene changes, and stretches of any length. Built with SYNTH_QUICK_CHECK
 * (tests/host/chunk_test.sh) every still chunk is made by the other way too (chunk_set), and every part chunk_set would
 * keep is made again: both compared to the bit. So is every part of a track's set-up a lock leaves standing (synth.c
 * derive_check). The notes come as they do from the sequencer, chords and their ids among
 * them, with the guard's cap, its trims and the load a new note is checked against moved, and every voice let go, choked
 * or cut at times: the set of sounding voices (synth.c sounding) is compared with the voices at each use. A seed renders
 * its voices in one of three ways: two ranges, in either order, or the two cores' queue shared out at any place.
 * One line a seed, the hash of its output and of the voice each note took: two builds' lines are the same when no sample
 * moved and no note took another voice.
 * Before the seeds, one line an engine (aimed): held notes with an LFO, the shared LFO and a mod envelope on each destination
 * in turn, so that a destination dest_parts or glfo_part (synth.c) leaves out, or gives too few parts, fails the check.
 *   chunk_test [SEEDS [FIRST]] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "synth.h"
#include "fx.h"
#include "efx.h"
#include "fastmath.h"
#include "res_fixture.h"
#include "res_base.h"
#include "hybrid.h"
#include "h1/h1_inst.h"
#include "instruments.h"
#include "fixq.h"

#define N 256
static uint8_t par[NTRK + 1][NTP];
static _Alignas(16) uint8_t smem[SYNTH_BYTES];
static synth_t *S = (synth_t *)smem;
static float L[N], R[N], S1[N], S2[N];
static uint32_t rng;
static uint32_t rnd(uint32_t n)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (rng >> 8) % n;
}
static uint64_t h;
static void hash(const float *x, uint32_t n)
{
    const uint8_t *b = (const uint8_t *)x;
    for (uint32_t i = 0; i < 4 * n; i++)
        h = (h ^ b[i]) * 1099511628211ull;
}
static const uint8_t ENG[] = {EG_HYBRID, EG_PM, EG_PULSE, EG_LOFI, EG_FRAMES, EG_H1, EG_VOX};
#define NENG ((int)(sizeof ENG))
/* the parameters a voice's chunk reads, and those that say what moves it */
static const uint16_t PS[] = {TP_E1, TP_E2, TP_E3, TP_E4, TP_X1, TP_X2, TP_X3, TP_X4, TP_A, TP_D, TP_S, TP_R, TP_FA, TP_FD,
                             TP_FS, TP_FR, TP_CUT, TP_RES, TP_FENV, TP_KTRK, TP_FTYPE, TP_VOLUME, TP_PAN, TP_SEND1, TP_OCT,
                             TP_HPF, TP_CTYPE, TP_CAMT, TP_CTONE, TP_CMIX, TP_LTYPE, TP_LSPEED, TP_LAMT, TP_LDEST, TP_LX,
                             TP_LX2, TP_VMODE, TP_PORTA, TP_SEND2, TP_LEVEL, TP_I2EF, TP_I2MODE, TP_I2K1, TP_I2K2, TP_I2K3,
                             TP_I2MIX, TP_I2X1, TP_I2X2, TP_I2X3, TP_I2X4, TP_S1MODE, TP_S1K3, TP_S1X1, TP_S1X2,
                             TP_S1X3, TP_S1X4};
static int value(int t, int p)                    /* one the parameter may hold (an LFO, an envelope off half the time) */
{
    const tp_info_t *in = tp_info(p, par[t][TP_ENGINE]);
    const int lo = in ? in->lo : 0, hi = in ? in->hi : 127;
    if ((p == TP_LTYPE || p == TP_CTYPE || p == TP_ME(0, ME_TGT) || p == TP_ME(1, ME_TGT)) && rnd(2))
        return 0;
    if (p == TP_CTYPE)
        return (int)rnd(CT_SAMPLER + 1);
    if (p == TP_LEVEL)                            /* (never silent: a seed must sound) */
        return 40 + (int)rnd(88);
    return hi > lo ? lo + (int)rnd((uint32_t)(hi - lo + 1)) : lo;
}
static int a_param(void) { return rnd(6) ? PS[rnd(sizeof PS / sizeof PS[0])] : TP_ME0 + (int)rnd(NTP_ME); }
static void sound(int t)                          /* a new sound: an engine, a few of its knobs moved off the default */
{
    sound_default(par[t], ENG[rnd((uint32_t)NENG)]);
    for (int i = (int)rnd(10); i > 0; i--) {
        int p = a_param();
        if (p != TP_LTYPE && p != TP_CTYPE && p < TP_ME0)
            par[t][p] = (uint8_t)value(t, p);
    }
    if (par[t][TP_ENGINE] == EG_H1 && rnd(2)) {   /* (its CRUNCH is the bus's: h1_char_amt) */
        par[t][TP_X1] = H1_PIP;
        par[t][TP_CTYPE] = CT_TAPE;
        par[t][TP_CMIX] = 100;
    }
    par[t][TP_S] = (uint8_t)(40 + rnd(88));
    if (rnd(2))
        par[t][TP_VMODE] = (uint8_t)value(t, TP_VMODE);
}
static uint32_t tag, held[NTRK][NVOICE], keys;   /* (keys: how many a track may hold in this seed) */
static void hash_voices(void)                     /* what each voice plays now */
{
    for (int i = 0; i < NVOICE; i++) {
        const uint32_t w[4] = {synth_host_voice_tag(S, i), synth_host_voice_age(S, i),
                               (uint32_t)synth_host_voice_last_trk(S, i), (uint32_t)synth_host_voice_phase(S, i)};
        for (int k = 0; k < 4; k++)
            h = (h ^ w[k]) * 1099511628211ull;
    }
}
static void key(int t, int k, int note, uint32_t cid)   /* cid: the chord's id, 0 none */
{
    if (held[t][k])
        synth_note_off(S, t, held[t][k]);
    held[t][k] = ++tag;
    synth_note_on(S, t, note, 1 + (int)rnd(127), rnd(3) ? 0 : (int)rnd(400), tag | cid << TAG_CID_SHIFT);
    hash_voices();
}
static void event(int t)
{
    perf_t *pf = synth_perf(S, t);
    int p = a_param();
    switch (rnd(28)) {
    case 0: case 1: case 2: case 3:               /* a key: a chord builds, so notes are re-struck and voices stolen */
        key(t, (int)rnd(keys), 30 + (int)rnd(60), 0);
        break;
    case 22: {                                    /* a chord at once, with an id as a step's has */
        const int root = 30 + (int)rnd(50);
        const uint32_t cid = 1 + rnd(3);
        for (int k = 0; k < 4; k++)
            key(t, k, root + 4 * k, cid);
        break;
    }
    case 23: synth_limit(S, rnd(2) ? NVOICE : 1 + (int)rnd(NVOICE)); break;
    case 24: synth_trim_tail(S); break;
    case 25:                                      /* the load the next notes are checked against */
        synth_load_hint(S, rnd(120), (int)rnd(2));
        synth_host_track_cost(S, t, (float)rnd(100));
        break;
    case 27:                                      /* an insert: its bus rings on after the notes, led by a free voice */
        par[t][TP_I2EF] = (uint8_t)(rnd(2) ? 0 : value(t, TP_I2EF));
        par[t][TP_I2MIX] = 100;
        break;
    case 26:
        if (rnd(4) == 0)
            synth_cut(S);
        else if (rnd(2))
            synth_choke_all(S);
        else
            synth_all_off(S, rnd(2) ? t : -1);
        break;
    case 4: case 5: {
        uint32_t *k = &held[t][rnd(keys)];
        if (*k)
            synth_note_off(S, t, *k);
        *k = 0;
        break;
    }
    case 6: case 7: case 8: par[t][p] = (uint8_t)value(t, p); break;
    case 9: case 10: case 11: synth_lock(S, t, p, value(t, p)); break;
    case 12: case 13:
        for (p = 0; p < NTP; p++)
            if (p < TP_DRUM0 || tp_lock2_at(p) >= 0)
                synth_lock(S, t, p, LOCK_NONE);
        break;
    case 14: synth_bend(S, t, rnd(2) ? 0 : (int)rnd(400) - 200); break;
    case 15:
        pf->pitch_c = (int16_t)(rnd(2) ? 0 : (int)rnd(2400) - 1200);
        pf->cut = (int16_t)(rnd(2) ? 0 : (int)rnd(100) - 50);
        pf->pan = (int8_t)(rnd(2) ? 0 : (int)rnd(100) - 50);
        pf->mute = (uint8_t)(rnd(4) ? 0 : rnd(4));
        break;
    case 16:                                      /* the shared LFO: off, or a shape on some tracks */
        par[SY_GLFO_TRK][TP_LTYPE] = (uint8_t)(rnd(2) ? 0 : 1 + rnd(NGS));
        par[SY_GLFO_TRK][TP_LSPEED] = (uint8_t)rnd(100);
        par[SY_GLFO_TRK][TP_LAMT] = (uint8_t)rnd(128);
        par[SY_GLFO_TRK][TP_LDEST] = (uint8_t)rnd(NGD);
        par[SY_GLFO_TRK][TP_LX] = (uint8_t)rnd(16);
        par[SY_GLFO_TRK][TP_LX2] = (uint8_t)rnd(16);
        break;
    case 17: synth_duck_trigger(S, (int)rnd(10)); break;
    case 18: synth_tempo(S, 60.0f + (float)rnd(120)); break;
    case 19:                                      /* another sound under the notes; at times on every track (a scene) */
        if (rnd(3) == 0) {
            const int all = rnd(3) == 0;
            for (p = 0; p < NTRK; p++)
                if (all || p == t)
                    sound(p);
        }
        break;
    case 20:                                      /* a character a voice runs, on and off under the notes */
        synth_lock(S, t, TP_CTYPE, rnd(2) ? CT_OFF : rnd(2) ? CT_RING : CT_TAPE);
        synth_lock(S, t, TP_CMIX, 127);
        break;
    case 21:                                      /* the track's engine away under its notes, or back, a second page's knob
                                                   * with it (no part of a held voice's key) */
        synth_lock(S, t, TP_ENGINE, synth_lock_value(S, t, TP_ENGINE) >= 0 ? LOCK_NONE : ENG[rnd((uint32_t)NENG)]);
        par[t][TP_X2] = (uint8_t)value(t, TP_X2);
        break;
    }
}
/* the two cores' way: the queue from both ends, the second core's part first, meeting anywhere */
static void render_queue(uint32_t n)
{
    static float b[2][4][N];
    int8_t ord[NVOICE + 1];
    uint8_t r0[NVOICE + 1], r1[NVOICE + 1];
    const fq_sink_t k0 = {b[0][0], b[0][1], b[0][2], b[0][3], 0, 0}, k1 = {b[1][0], b[1][1], b[1][2], b[1][3], 0, 0};
    const int q = synth_order(S, ord, r0, r1, 0), m = (int)rnd((uint32_t)q + 1);
    synth_idle(S, ord, q, n);
    memset(b, 0, sizeof b);
    for (int i = 0; i < m; i++)
        synth_take_voice(S, 1, ord[i], &k1, n, r1[i] == 1);
    for (int i = q - 1; i >= m; i--)
        synth_take_voice(S, 0, ord[i], &k0, n, r0[i] == 1);
    synth_join_begin(S, &k0, n);
    synth_join_post(S, &k0, n);
    synth_stretch_end(S);
    for (uint32_t i = 0; i < n; i++) {
        L[i] = b[0][0][i] + b[1][0][i];
        R[i] = b[0][1][i] + b[1][1][i];
        S1[i] = b[0][2][i] + b[1][2][i];
        S2[i] = b[0][3][i] + b[1][3][i];
    }
}
static void blocks(int nb)
{
    for (int b = 0; b < nb; b++) {
        memset(L, 0, sizeof L); memset(R, 0, sizeof R); memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
        synth_prepare(S, N);
        synth_render(S, 0, NVOICE, L, R, S1, S2, N);
        hash(L, N); hash(R, N); hash(S1, N); hash(S2, N);
    }
}
/* what moves a held voice, one destination at a time on track 0: the notes start on it, stand, then lose it */
static void aimed(int eng)
{
    enum { OWN = 4 * 16, SHARED = OWN + NGD, ENVS = SHARED + 16, WOBBLE = ENVS + 2, PUMP = WOBBLE + 1, NAIM = PUMP };
    for (int a = 0; a < 2 * NAIM; a++) {
        const int d = a / 2, ch = a & 1 ? CT_TAPE : CT_OFF;
        uint8_t *q = par[0], *g = par[SY_GLFO_TRK];
        memset(par, 0, sizeof par);
        for (int t = 0; t < NTRK; t++)
            sound_default(par[t], EG_HYBRID);
        sound_default(g, EG_HYBRID);
        g[TP_LTYPE] = 0;
        sound_default(q, eng);
        q[TP_E1] = 40; q[TP_E2] = 50; q[TP_E3] = 60; q[TP_E4] = 70;
        q[TP_A] = 30; q[TP_D] = 60; q[TP_S] = 80; q[TP_R] = 50;
        q[TP_FA] = 30; q[TP_FD] = 60; q[TP_FS] = 80; q[TP_FR] = 50;
        q[TP_CUT] = 70; q[TP_RES] = 40; q[TP_FENV] = 80; q[TP_KTRK] = 40; q[TP_HPF] = 30;
        q[TP_CTYPE] = (uint8_t)ch; q[TP_CAMT] = 60; q[TP_CTONE] = 60; q[TP_CMIX] = 100;
        q[TP_LSPEED] = 90; q[TP_LAMT] = 110;
        if (d < OWN) {
            q[TP_LTYPE] = LT_WAVE; q[TP_LDEST] = (uint8_t)(d >> 4); q[TP_LX] = (uint8_t)(d & 15);
        } else if (d < SHARED) {
            g[TP_LTYPE] = 1; g[TP_LSPEED] = 90; g[TP_LAMT] = 110; g[TP_LDEST] = (uint8_t)(d - OWN); g[TP_LX] = 1;
        } else if (d < ENVS) {
            const int t = d - SHARED;
            q[TP_ME(0, ME_TGT)] = (uint8_t)t; q[TP_ME(0, ME_A)] = 50; q[TP_ME(0, ME_D)] = 50; q[TP_ME(0, ME_S)] = 40;
            q[TP_ME(0, ME_R)] = 50; q[TP_ME(0, ME_AMT)] = 110; q[TP_ME(0, ME_LOOP)] = 1;
        } else if (d < WOBBLE) {
            q[TP_LTYPE] = LT_WOBBLE; q[TP_LAMT] = 100; q[TP_LDEST] = d == ENVS ? 64 : 110;
        } else {
            q[TP_LTYPE] = LT_PUMP; q[TP_LAMT] = 110; q[TP_LSPEED] = 0;   /* (its hits: track 0's) */
        }
        synth_init(S, par);
        synth_tempo(S, 120.0f);
        for (int k = 0; k < 2; k++)
            synth_note_on(S, 0, 48 + 7 * k, 100, 0, (uint32_t)(1 + k));
        for (int k = 0; k < 6; k++) {
            synth_duck_trigger(S, 0);
            blocks(5);
        }
        q[TP_LTYPE] = g[TP_LTYPE] = q[TP_ME(0, ME_TGT)] = 0;   /* (what moved goes back) */
        blocks(12);
        synth_note_off(S, 0, 1);
        blocks(3);
    }
}
int main(int argc, char **argv)
{
    const int seeds = argc > 1 ? atoi(argv[1]) : 40, first = argc > 2 ? atoi(argv[2]) : 1;
    res_base();
    hyb_bank_hook_set(instr_find);
    hyb_resolve_all();
    for (int i = 0; i < NENG; i++) {
        h = 1469598103934665603ull;
        aimed(ENG[i]);
        fq_flag_take();
        printf("aimed %-4d %016llx\n", ENG[i], (unsigned long long)h);
    }
    for (int sd = first; sd < first + seeds; sd++) {
        float e = 0.0f;
        rng = 0x9E3779B9u * (uint32_t)sd + 1u;
        h = 1469598103934665603ull;
        memset(par, 0, sizeof par);
        memset(held, 0, sizeof held);
        for (int t = 0; t < NTRK; t++)
            sound(t);
        sound_default(par[SY_GLFO_TRK], EG_HYBRID);
        par[SY_GLFO_TRK][TP_LTYPE] = 0;
        synth_init(S, par);
        synth_tempo(S, 120.0f);
        const uint32_t busy = 2 + rnd(40);        /* (an event every so many stretches: a held voice settles between) */
        const int way = (int)rnd(3);
        const uint32_t trks = rnd(4) ? NTRK : 1 + rnd(2);   /* (at times one track or two hold most voices) */
        keys = trks == NTRK ? 4 : NVOICE;
        const int cut = (int)rnd(3);              /* (whole blocks, the chunk's multiples, or any length) */
        for (int b = 0; b < 1200; b++) {
            const uint32_t n = cut == 0 ? N : cut == 1 ? 64 * (1 + rnd(4)) : 1 + rnd(N);
            for (int ev = b == 0 ? 60 : rnd(busy) == 0 ? 1 + (int)rnd(3) : 0; ev > 0; ev--)
                event((int)rnd(rnd(8) ? trks : NTRK));
            memset(L, 0, sizeof L); memset(R, 0, sizeof R); memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
            synth_prepare(S, n);
            if (way == 2)
                render_queue(n);
            else {
                synth_render(S, way ? 0 : NVOICE / 2, way ? NVOICE / 2 : NVOICE, L, R, S1, S2, n);
                synth_render(S, way ? NVOICE / 2 : 0, way ? NVOICE : NVOICE / 2, L, R, S1, S2, n);
            }
            hash(L, n); hash(R, n); hash(S1, n); hash(S2, n);
            for (uint32_t i = 0; i < n; i++)
                e += L[i] * L[i] + R[i] * R[i];
        }
        fq_flag_take();
        printf("seed %-5d %016llx %10.4g\n", sd, (unsigned long long)h, (double)e);
        if (!(e > 0.0f)) {
            printf("chunk_test: seed %d is silent: it proves nothing\n", sd);
            return 1;
        }
    }
    return 0;
}
