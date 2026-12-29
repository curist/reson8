/* SPDX-License-Identifier: MPL-2.0 */
/* Fingerprints of the DSP's output, for refactors that must not change a sample: every synth engine through
 * every filter type and character type, every factory preset, every drum model through every key filter and
 * the dynamic filter, every send effect and reverb mode, the master at its EQ / compressor's
 * settings. One line per case: its name and a 64-bit FNV-1a of the output's float bits. Run it before and
 * after a change and compare (tests/host/dsp_hash.sh does both: `dsp_hash.sh save`, then `dsp_hash.sh`).
 * Nothing here plays audio. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "synth.h"
#include "drumline.h"
#include "fx.h"
#include "efx.h"                             /* EF_NAME */
#include "fastmath.h"
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */
#include "hybrid.h"                           /* hyb_bank_hook_set: the instruments' finder, as the firmware sets it */
#include "instruments.h"                      /* instr_find: the guitar preset's set comes from the region */
#include "h1/h1_inst.h"                       /* H1_KOI (h1_lock_cases) */
#include "fixq.h"                             /* the sinks' flags (out) and their peaks (LOOM_PEAKS) */

#define N 256
static uint64_t h;
static float energy;                              /* (shown: a silent case would prove nothing) */
static void hash_init(void) { h = 1469598103934665603ull; energy = 0.0f; }
static FILE *dump_f, *dump_i, *dump_l;            /* DSP_HASH_DUMP=<path>: every hashed sample (path), each case's name
                                                  * and count (path.idx), and its layout (path.lay) -- two trees'
                                                  * outputs compared sample by sample (tools/bits_bound.py) or window by
                                                  * window (tools/drift.py) */
static unsigned long dump_n;
static int *dump_len, dump_nc, dump_cap;          /* (the case's hash_buf lengths and buffers, in order: its layout's */
static const float **dump_at;                     /* source -- L, R, S1, S2 are each a buffer of their own) */
static void hash_buf(const float *x, int n)
{
    int i;
    if (dump_f) {
        fwrite(x, 4, (size_t)n, dump_f);
        dump_n += (unsigned long)n;
        if (dump_nc == dump_cap) {
            dump_cap = dump_cap ? 2 * dump_cap : 1024;
            dump_len = realloc(dump_len, (size_t)dump_cap * sizeof *dump_len);
            dump_at = realloc(dump_at, (size_t)dump_cap * sizeof *dump_at);
            if (!dump_len || !dump_at) {
                fprintf(stderr, "dsp_hash: out of memory for the dump's layout\n");
                exit(1);
            }
        }
        dump_at[dump_nc] = x;
        dump_len[dump_nc++] = n;
    }
    for (i = 0; i < n; i++) {
        uint32_t u;
        int k;
        memcpy(&u, &x[i], 4);
        energy += x[i] * x[i];
        for (k = 0; k < 4; k++) {
            h ^= (u >> (8 * k)) & 0xFFu;
            h *= 1099511628211ull;
        }
    }
}
static int flagged;                               /* the cases an integer sink's flag was set in */
static void out(const char *name)
{
    if (fq_flag_take()) {                         /* (no engine links here to clear it: a case is the block check's
                                                  * place -- on the FM-1 a flagged block is silenced and healed, so
                                                  * the bits hashed for it would never play) */
        fprintf(stderr, "dsp_hash: %s: an integer sink's flag is set -- a contribution past its limit (fixq.h)\n",
                name);
        flagged++;
    }
    printf("%-40s %016llx %10.4g\n", name, (unsigned long long)h, (double)energy);
    if (dump_i) {
        int p, i;                                 /* the layout: the shortest period of the case's hash_buf calls by
                                                  * buffer and length (L R, or L R S1 S2, a block at a time: each place
                                                  * in it a stream), "name<TAB>len,len,..." -- the whole list where
                                                  * none repeats */
        for (p = 1; p < dump_nc; p++) {
            if (dump_nc % p)
                continue;
            for (i = p; i < dump_nc && dump_len[i] == dump_len[i - p] && dump_at[i] == dump_at[i - p]; i++)
                ;
            if (i == dump_nc)
                break;
        }
        fprintf(dump_i, "%lu\t%s\n", dump_n, name);
        fprintf(dump_l, "%s\t", name);
        for (i = 0; i < p && i < dump_nc; i++)
            fprintf(dump_l, i ? ",%d" : "%d", dump_len[i]);
        fputc('\n', dump_l);
        dump_n = 0;
        dump_nc = 0;
    }
#ifdef SYNTH_COUNT
    synth_count_flush(name);                  /* (the shared voice path's counts, a case at a time) */
#endif
}

static uint32_t rng = 12345;
static float noise(void)
{
    rng = rng * 1664525u + 1013904223u;
    return (float)(int32_t)rng * (1.0f / 2147483648.0f);
}

/* ---- the synth ---- */
static uint8_t par[NTRK + 1][NTP];          /* (+ the conductor's row: the shared LFO, off) */
static _Alignas(16) uint8_t smem[SYNTH_BYTES];
static synth_t *S = (synth_t *)smem;
static float L[N], R[N], S1[N], S2[N];

static void synth_blocks(int nb)
{
    int b;
    for (b = 0; b < nb; b++) {
        memset(L, 0, sizeof L); memset(R, 0, sizeof R); memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
        synth_prepare(S, N);
        synth_render(S, NVOICE / 2, NVOICE, L, R, S1, S2, N);   /* (two ranges, as the two cores) */
        synth_render(S, 0, NVOICE / 2, L, R, S1, S2, N);
        hash_buf(L, N); hash_buf(R, N); hash_buf(S1, N); hash_buf(S2, N);
    }
}
static void synth_case(const char *name)
{
    int t;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    hash_init();
    synth_note_on(S, 0, 48, 100, 0, 1);
    synth_note_on(S, 0, 55, 90, 0, 2);
    synth_note_on(S, 0, 63, 110, 0, 3);
    synth_note_on(S, 1, 36, 120, 0, 4);
    synth_blocks(30);
    synth_lock(S, 0, TP_CUT, 20);                 /* a lock moves the filter */
    synth_note_on(S, 0, 72, 64, 0, 5);            /* a steal-free fifth note */
    synth_blocks(20);
    synth_lock(S, 0, TP_CUT, LOCK_NONE);
    for (t = 1; t <= 5; t++)
        synth_note_off(S, t == 4 ? 1 : 0, (uint32_t)t);
    synth_blocks(30);
    out(name);
}
/* A track's slots on the synth (landing 4): the pool handed in at the firmware's count (66) over a static buffer
 * (the kits' cases share it), and every block the firmware's order -- the slots' claims (engine.c's, at the block's
 * start, each slot at its place), the clear to the end (the main loop's, between blocks), then the prepare and the
 * render. One clear before the first block would not do: the slot learns its effect inside synth_prepare, so its
 * first claim comes a block later, fresh, and a fresh run never starts (efx.c slot_starts) */
static int16_t ins_pool[EFX_MAX * EFX_INS_N];
static int ins_awake;                             /* track 0's Insert 2 worked at some block (efx_slot_awake) */
static int ins1_awake;                            /* ... and its Insert 1 (landing 3 of 90's cases) */
/* the song's place (landing 6, spec §5): the gate's and jet's cases feed it per block as the engine does, from a running
 * count of the frames rendered (the case's own start at 0, 120 BPM: 256 / six_cur a frame, wrapped at EFX_SONG). Only
 * those cases (ins_feed): the older ones render as they always have */
#define SONG_INC (256.0f / 1411200.0f)
static int ins_feed;
static uint32_t ins_f;                            /* frames rendered since the case began */
static void song_feed(uint32_t f)
{
    float six = (float)f * SONG_INC;
    while (six >= (float)EFX_SONG)
        six -= (float)EFX_SONG;
    efx_song_set(six, SONG_INC);
}
static void ins_blocks(int nb)
{
    int b, t, w;
    for (b = 0; b < nb; b++) {
        efx_slot_t *by[EP_TRK0 + 2 * NTRK] = {0};
        if (ins_feed)
            song_feed(ins_f);
        ins_f += N;
        for (t = 0; t < NTRK; t++)
            for (w = 0; w < 2; w++)
                by[EP_TRACK(t, w)] = synth_slot(S, t, w);
        efx_place(by, EP_TRK0 + 2 * NTRK);
        while (efx_clear_step() > 0)
            ;
        memset(L, 0, sizeof L); memset(R, 0, sizeof R); memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
        synth_prepare(S, N);
        synth_render(S, NVOICE / 2, NVOICE, L, R, S1, S2, N);   /* (two ranges, as the two cores) */
        synth_render(S, 0, NVOICE / 2, L, R, S1, S2, N);
        ins_awake |= efx_slot_awake(synth_slot(S, 0, 1));
        ins1_awake |= efx_slot_awake(synth_slot(S, 0, 0));
        hash_buf(L, N); hash_buf(R, N); hash_buf(S1, N); hash_buf(S2, N);
    }
}
/* synth_case through ins_blocks: its notes, its lock, its note-offs, then `tail` (0: synth_case's 30 blocks) */
static void ins_play(void (*tail)(void))
{
    int t;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    efx_pool_set(ins_pool, 66);
    hash_init();
    ins_awake = 0;
    ins1_awake = 0;
    ins_f = 0;
    synth_note_on(S, 0, 48, 100, 0, 1);
    synth_note_on(S, 0, 55, 90, 0, 2);
    synth_note_on(S, 0, 63, 110, 0, 3);
    synth_note_on(S, 1, 36, 120, 0, 4);
    ins_blocks(30);
    synth_lock(S, 0, TP_CUT, 20);
    synth_note_on(S, 0, 72, 64, 0, 5);
    ins_blocks(20);
    synth_lock(S, 0, TP_CUT, LOCK_NONE);
    for (t = 1; t <= 5; t++)
        synth_note_off(S, t == 4 ? 1 : 0, (uint32_t)t);
    if (tail)
        tail();
    else
        ins_blocks(30);
}
/* what a case leaves: every track's Insert 2 off and no pool, so no case after it renders on what one before set */
static void ins_clean(void)
{
    int t, q;
    for (t = 0; t < NTRK; t++)
        for (q = 0; q < NTP_INS2; q++)
            par[t][TP_I2EF + q] = 0;
    efx_pool_set(0, 0);
}
/* a case with track 0's Insert 2 set (par[0]'s TP_I2EF ..): rendered, and the guard that the effect ran -- awake at
 * some block, and the hash not the same case's with Insert 2 off -- then `ok` (0: none), else the case fails (exit 4:
 * nothing saved). The rows' cases share it */
static void ins2_case(const char *name, void (*tail)(void), int (*ok)(void))
{
    const uint8_t ef = par[0][TP_I2EF];
    uint64_t off;
    par[0][TP_I2EF] = EF_OFF;
    ins_play(tail);
    off = h;
    par[0][TP_I2EF] = ef;
    ins_play(tail);
    if (!ins_awake || h == off || (ok && !ok())) {
        fprintf(stderr, "dsp_hash: %s: %s\n", name,
                !ins_awake ? "Insert 2 never worked (efx_slot_awake)"
                : h == off ? "the same hash as Insert 2 off" : "its own check failed");
        exit(4);
    }
    out(name);
    ins_clean();
}
/* insert delay tail: its own tail, not synth_case's 30 blocks (which end before the voices' release does): until 140
 * blocks (~813 ms) after the block where the last voice ended, capped at 400 blocks after the note-offs; its energy
 * 200..800 ms after that block is checked non-zero */
static float tail_win;
static void delay_tail(void)
{
    int b, d;
    for (b = 0; b < 400 && synth_voices_used(S); b++)
        ins_blocks(1);
    if (b == 400) {
        fprintf(stderr, "dsp_hash: insert delay tail: the voices still sound 400 blocks after the note-offs\n");
        exit(4);
    }
    tail_win = 0.0f;
    for (d = 1; d <= 140; d++) {
        const uint32_t f0 = (uint32_t)(d - 1) * N;
        const float e0 = energy;
        ins_blocks(1);
        if (f0 >= 8820u && f0 + N <= 35280u)
            tail_win += energy - e0;
    }
}
static int delay_tail_rings(void) { return tail_win > 0.0f; }
/* insert <row> N (spec §5): track 0's Insert 2 holding a residual row at one of upstream's knob sets (its three knobs
 * and the mix; its extras none), TP_SEND1 60, through ins2_case's guard; the send put back after */
static void ins_row(const char *name, int ef, const uint8_t k[4])
{
    const uint8_t send = par[0][TP_SEND1];
    int q;
    par[0][TP_I2EF] = (uint8_t)ef;
    for (q = 0; q < 3; q++)
        par[0][TP_I2K1 + q] = k[q];
    for (q = 0; q < 4; q++)
        par[0][TP_I2X1 + q] = 0;
    par[0][TP_I2MIX] = k[3];
    par[0][TP_SEND1] = 60;
    ins2_case(name, 0, 0);
    par[0][TP_SEND1] = send;
}
/* insert <row> N with its extras (landing 6: the gate's, the phaser's styles'): ins_row with TP_I2X1..X4 set, which
 * synth.c's ins_tell gives the slot with its effect (efx_slot_set, then efx_slot_extras) in synth_prepare, before the
 * next block's claim (efx_place: efx_slot_alloc), so the pool is asked under the style's mode; and the song's place fed
 * every block (ins_feed) */
static void ins_row_x(const char *name, int ef, const uint8_t k[4], const uint8_t xt[4])
{
    const uint8_t send = par[0][TP_SEND1];
    int q;
    par[0][TP_I2EF] = (uint8_t)ef;
    for (q = 0; q < 3; q++)
        par[0][TP_I2K1 + q] = k[q];
    for (q = 0; q < 4; q++)
        par[0][TP_I2X1 + q] = xt[q];
    par[0][TP_I2MIX] = k[3];
    par[0][TP_SEND1] = 60;
    ins_feed = 1;
    ins2_case(name, 0, 0);
    ins_feed = 0;
    par[0][TP_SEND1] = send;
}
/* insert <row> N pan: the same with track 0 panned off centre (TP_PAN 100), so a row that runs a mono pair once is
 * pinned on its stereo path beside the mono one (spec §1.1, §5); the pan put back after */
static void ins_row_pan(const char *name, int ef, const uint8_t k[4])
{
    const uint8_t pan = par[0][TP_PAN];
    par[0][TP_PAN] = 100;
    ins_row(name, ef, k);
    par[0][TP_PAN] = pan;
}
/* insert1 <effect> (landing 3 of 90): track 0's Insert 1 holding a catalog effect past the character's seven (its ten
 * bytes: the effect, mode, three knobs, mix, extras), rendered with its own tail (0: synth_case's 30 blocks), and the
 * guard that it ran -- Insert 1 awake at some block, and the hash not the same case's with Insert 1 off -- then `ok`.
 * Insert 1 is put back to sound_default's after */
static void ins1_case(const char *name, int ef, int mode, const uint8_t k[4], const uint8_t xt[4], void (*tail)(void),
                      int (*ok)(void))
{
    static const uint16_t ID[10] = {TP_CTYPE, TP_S1MODE, TP_CAMT, TP_CTONE, TP_S1K3, TP_CMIX,
                                    TP_S1X1, TP_S1X2, TP_S1X3, TP_S1X4};
    uint8_t was[10];
    uint64_t off;
    int q;
    for (q = 0; q < 10; q++)
        was[q] = par[0][ID[q]];
    ins_feed = 1;                                 /* (the song's place fed: jet's sweep reads it) */
    par[0][TP_CTYPE] = EF_OFF;
    ins_play(tail);
    off = h;
    par[0][TP_CTYPE] = (uint8_t)ef;
    par[0][TP_S1MODE] = (uint8_t)mode;
    par[0][TP_CAMT] = k[0];
    par[0][TP_CTONE] = k[1];
    par[0][TP_S1K3] = k[2];
    par[0][TP_CMIX] = k[3];
    for (q = 0; q < 4; q++)
        par[0][TP_S1X1 + q] = xt[q];
    ins_play(tail);
    ins_feed = 0;
    if (!ins1_awake || h == off || (ok && !ok())) {
        fprintf(stderr, "dsp_hash: %s: %s\n", name,
                !ins1_awake ? "Insert 1 never worked (efx_slot_awake)"
                : h == off ? "the same hash as Insert 1 off" : "its own check failed");
        exit(4);
    }
    out(name);
    for (q = 0; q < 10; q++)
        par[0][ID[q]] = was[q];
    ins_clean();
}
static void ins1_cases(void)
{
    uint8_t dk[4], dx[4];
    int k;
    for (k = 0; k < 3; k++)
        dk[k] = EFX[EF_DELAY].def[k];
    dk[3] = 100;
    for (k = 0; k < 4; k++)
        dx[k] = EFX[EF_DELAY].xdef[k];
    ins1_case("insert1 delay tail", EF_DELAY, 0, dk, dx, delay_tail, delay_tail_rings);
    ins1_case("insert1 reverb tail", EF_REVERB, RV_LUSH_S, (const uint8_t[4]){64, 64, 56, 100},
              (const uint8_t[4]){0, 48, 0, 0}, delay_tail, delay_tail_rings);
    ins1_case("insert1 chorus", EF_CHORUS, 0, (const uint8_t[4]){50, 86, 20, 100}, (const uint8_t[4]){127, 0, 0, 0},
              0, 0);
    ins1_case("insert1 phaser jet", EF_PHASER, 0, (const uint8_t[4]){50, 90, 50, 100}, (const uint8_t[4]){80, 1, 0, 0},
              0, 0);
    par[0][TP_I2EF] = EF_LOFI;                    /* (both inserts a catalog effect: Insert 2 a lofi after the delay) */
    for (k = 0; k < 3; k++)
        par[0][TP_I2K1 + k] = EFX[EF_LOFI].def[k];
    for (k = 0; k < 4; k++)
        par[0][TP_I2X1 + k] = EFX[EF_LOFI].xdef[k];
    par[0][TP_I2MIX] = 100;
    ins1_case("insert1 delay insert2 lofi", EF_DELAY, 0, dk, dx, 0, 0);
}
/* lfo ins... (LOOM cb4b5740, landing 3 of 90): the track LFO on an insert's knob, a control of the voice module past
 * pan picked by its name (the effect's word), the inserts set by set(); rendered through ins_play (tail: 0, or the
 * delay's own), and the guard that
 * the LFO moved the sound (the hash not the same case's with the LFO off). The track put back after */
static int lfo_lx(int mod, const char *want);
static void lfo_ins_case(const char *name, const char *ctl, void (*set)(void), void (*tail)(void))
{
    uint8_t keep[NTP];
    uint64_t off;
    int lx;
    memcpy(keep, par[0], NTP);
    set();
    par[0][TP_LTYPE] = LT_OFF;
    ins_play(tail);
    off = h;
    if ((lx = lfo_lx(LD_AMP, ctl)) < 0) {
        fprintf(stderr, "dsp_hash: %s: no LFO control \"%s\"\n", name, ctl);
        exit(4);
    }
    par[0][TP_LX] = (uint8_t)lx;
    par[0][TP_LAMT] = 110;
    par[0][TP_LSPEED] = 30;
    ins_play(tail);
    if (h == off) {
        fprintf(stderr, "dsp_hash: %s: the same hash as the LFO off\n", name);
        exit(4);
    }
    out(name);
    memcpy(par[0], keep, NTP);
    ins_clean();
}
static void i1_set(int ef, int k1, int k2, int mix)
{
    par[0][TP_CTYPE] = (uint8_t)ef;
    par[0][TP_S1MODE] = 0;
    par[0][TP_CAMT] = (uint8_t)k1;
    par[0][TP_CTONE] = (uint8_t)k2;
    par[0][TP_S1K3] = EFX[ef].def[2];
    for (int q = 0; q < 4; q++)
        par[0][TP_S1X1 + q] = EFX[ef].xdef[q];
    par[0][TP_CMIX] = (uint8_t)mix;
}
static void set_fold(void) { i1_set(EF_FOLD, 70, 64, 127); }
static void set_ring(void) { i1_set(EF_RING, 80, 64, 127); }
static void set_i1_delay(void) { i1_set(EF_DELAY, EFX[EF_DELAY].def[0], EFX[EF_DELAY].def[1], 100); }
static void set_i2_delay(void)
{
    par[0][TP_I2EF] = EF_DELAY;
    for (int q = 0; q < 3; q++)
        par[0][TP_I2K1 + q] = EFX[EF_DELAY].def[q];
    for (int q = 0; q < 4; q++)
        par[0][TP_I2X1 + q] = EFX[EF_DELAY].xdef[q];
    par[0][TP_I2MIX] = 100;
}
static void lfo_ins_cases(void)
{
    lfo_ins_case("lfo ins1 tone fold", "fold bias", set_fold, 0);
    lfo_ins_case("lfo ins1 tone ring", "ring ratio", set_ring, 0);
    lfo_ins_case("lfo ins2 k3 delay", "delay tone", set_i2_delay, delay_tail);   /* (its tone: its echoes, which the
                                                  * delay's time puts past synth_case's 80 blocks -- its own tail) */
    lfo_ins_case("lfo ins1 k3 delay", "delay tone", set_i1_delay, delay_tail);
}
static void ins_cases(void)
{
    int t, k;
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_PM);
    ins_clean();                                  /* (each case from Insert 2 off and no pool) */
    par[0][TP_I2EF] = EF_DELAY;
    for (k = 0; k < 3; k++)
        par[0][TP_I2K1 + k] = EFX[EF_DELAY].def[k];
    for (k = 0; k < 4; k++)
        par[0][TP_I2X1 + k] = EFX[EF_DELAY].xdef[k];
    par[0][TP_I2MIX] = 100;
    ins2_case("insert delay tail", delay_tail, delay_tail_rings);
    ins_row("insert tremolo 0", EF_TREMOLO, (const uint8_t[4]){4, 80, 0, 127});
    ins_row("insert tremolo 1", EF_TREMOLO, (const uint8_t[4]){100, 70, 40, 127});
    ins_row("insert autowah 0", EF_AUTOWAH, (const uint8_t[4]){80, 70, 50, 127});
    ins_row("insert autowah 1", EF_AUTOWAH, (const uint8_t[4]){100, 70, 40, 127});
    ins_row_pan("insert autowah 1 pan", EF_AUTOWAH, (const uint8_t[4]){100, 70, 40, 127});
    ins_row("insert univibe 0", EF_UNIVIBE, (const uint8_t[4]){70, 90, 0, 127});
    ins_row("insert univibe 1", EF_UNIVIBE, (const uint8_t[4]){100, 70, 40, 127});
    ins_row_pan("insert univibe 1 pan", EF_UNIVIBE, (const uint8_t[4]){100, 70, 40, 127});
    ins_row("insert juno 0", EF_JUNO, (const uint8_t[4]){0, 70, 0, 64});    /* (its line: one pool block, the
                                                                            * helper's clear before it runs) */
    ins_row("insert juno 1", EF_JUNO, (const uint8_t[4]){2, 40, 0, 70});
    ins_row("insert rat 0", EF_RAT, (const uint8_t[4]){70, 50, 80, 127});
    ins_row("insert rat 1", EF_RAT, (const uint8_t[4]){100, 70, 40, 127});
    ins_row_pan("insert rat 1 pan", EF_RAT, (const uint8_t[4]){100, 70, 40, 127});
    ins_row("insert rumble 0", EF_RUMBLE, (const uint8_t[4]){55, 80, 0, 70});   /* (its lines: two pool blocks, the
                                                                               * helper's clear before it runs) */
    ins_row("insert rumble 1", EF_RUMBLE, (const uint8_t[4]){100, 70, 0, 40});
    ins_row_x("insert gate 0", EF_GATE, (const uint8_t[4]){1, 45, 114, 127}, (const uint8_t[4]){0, 19, 0, 0});
    ins_row_x("insert gate 1", EF_GATE, (const uint8_t[4]){7, 58, 64, 100}, (const uint8_t[4]){40, 30, 64, 0});
    ins_row_x("insert jet 0", EF_PHASER, (const uint8_t[4]){50, 90, 50, 100}, (const uint8_t[4]){80, 1, 0, 0});
    ins_row_x("insert deep 0", EF_PHASER, (const uint8_t[4]){50, 90, 50, 100}, (const uint8_t[4]){80, 2, 0, 0});
    ins_row_x("insert jet sync 2", EF_PHASER, (const uint8_t[4]){50, 90, 50, 100}, (const uint8_t[4]){80, 1, 2, 0});
    ins_row_x("insert jet far", EF_PHASER, (const uint8_t[4]){20, 60, 90, 100}, (const uint8_t[4]){80, 1, 0, 0});
                                                  /* (off freq 50: the taps' scale away from exp2(0)) */
    ins1_cases();
    lfo_ins_cases();
}
/* Each preset's second track: the partner it has always had, by NAME (a frozen table), so deleting a recipe
 * elsewhere cannot silently change what a surviving case renders. A case whose partner is gone fails loudly.
 * (2026-11-15, the five engines subtracted) eight surviving presets' partners were removed engines' recipes: they
 * take the table's own rule, the preset seven places before it in the list, wrapped, over what is left; every
 * other pair is the one it always had.
 * (2026-11-16, slice and its eleven presets) the rule again over the nineteen survivors, (k + 12) % 19: the same
 * seven places back now lands past the slice recipes, so seven pairs move (piano / air flute, dusty keys / orch
 * hit, piano stab / dark hit, rev piano / vinyl, upright / riser, dusty bass / boom, grand / flute) and the other
 * twelve keep theirs, their partner having survived.
 * (2026-11-17, the eighteen recorded-sampler presets) one preset is left, so the rule lands back on itself and the
 * pair is the same sound twice: what a preset's second track changes in a render is what the case still covers.
 * (2026-11-17, the instruments in the region) two presets: the rule, seven places back over two, is the other one -- grand
 * with nylon, each of them a hybrid set of its own (the builtin and the region's), which is the pair worth rendering.
 * (2026-11-17, the bass's preset) three presets: seven places back over three is the one place before it, so each
 * takes its predecessor and the three instruments pair up in a ring -- grand with bass, bass with nylon, nylon with
 * grand -- three pairs where there were two, every one a hybrid set against another.
 * (2026-11-17, PM's thirteen and the pulse's seven, the landing) twenty-three presets: the hybrid's three keep their
 * pairs -- they are the proof the piano is untouched by the engines' arrival -- and each new preset k (3..22) takes the
 * rule afresh, the preset seven places before it over all twenty-three, (k - 7) mod 23.
 * (2026-11-18, pulse pad cut) twenty-two: its line goes, and every other pair is the one it had (none had it as a
 * partner).
 * (2026-11-18, the pad engine's four: wide pad, supersaw, pulse stab, metal ring) twenty-six: the twenty-two keep their
 * pairs, and each new preset k (22..25) takes the rule, seven places back, (k - 7) mod 26.
 * (2026-11-19, the flute's preset "concert", the first held set) twenty-seven: it goes in at 3, after the hybrid's
 * three (gen_presets.py FILES), so its line goes in there and every other preset keeps the partner it had; it takes the
 * rule, seven places back over twenty-seven, (3 - 7) mod 27 = 23: wide pad.
 * (2026-11-19, PM's flute dropped by the owner; the hybrid's takes the name) twenty-six: PM flute's line goes, the hybrid
 * flute's case keeps wide pad (its line renamed from "concert"), and the two presets whose partner PM's flute was take
 * the rule over twenty-six, seven places back: pulse pluck (21) pm lead, wide pad (22) pm brass. Every other pair is
 * the one it had.
 * (2026-11-19, the trumpet's preset, the second held set) twenty-seven: it goes in at 4, after the flute (gen_presets.py
 * FILES), so its line goes in there and every other preset keeps the partner it had; it takes the rule, seven places
 * back over twenty-seven, (4 - 7) mod 27 = 24: supersaw.
 * (2026-11-19, the violin's preset, the third held set) twenty-eight: it goes in at 5, after the trumpet
 * (gen_presets.py FILES), so its line goes in there and every other preset keeps the partner it had; it takes the
 * rule, seven places back over twenty-eight, (5 - 7) mod 28 = 26: pulse stab. A pair is fixed by name once written: the
 * ones that wrap through the first five presets keep the partner they took when the list was shorter (e-piano still
 * pulse bass, not metal ring), so the rule is applied afresh only to each new preset, never re-applied.
 * (2026-11-21, lofi's five presets, and the pulse's "chip" retired with them) thirty-two: "chip"'s line goes, so the
 * presets after it move up one and every survivor keeps the partner it had -- except "pulse stab", whose partner was
 * "chip": it takes the rule afresh over thirty-two, seven places back, (25 - 7) mod 32 = 18: reed. The five new
 * presets take the rule too, (k - 7) over thirty-two: pulse lead, pulse brass, pulse pluck, wide pad and supersaw, for
 * "pulse ld" (27), "wave bass" (28), "arp 8bit" (29), "wave lead" (30) and "step lead" (31). They are also what pins
 * lofi outside STEP to the bit: every "synth 5 <ft> <ct>" case is fed E1 90, which lofi clamps to CF_STEP, so those 48
 * are all STEP voices -- these five presets carry the engine's other chips, 0, 1 and 2 on four of them, with "step
 * lead"'s CF_STEP on purpose.
 * (2026-11-25, h1's fourteen: TIDE's six and KNOT's eight, after the frames) eighty-two: they go in at the end, so every
 * other preset keeps the partner it had; each takes the rule, seven places back, (k - 7). The same day "fog" left (the
 * owner's ear round: keep neither): its line goes, the presets after it keep their partners, and "gong", whose partner
 * it was, takes the rule afresh over eighty-one, (77 - 7) = 70: storm.
 * (2026-11-25, TIDE's "eclipse" and "aurora", on the lp+bp filter and the wave LFO) eighty-three: appended after
 * "void", so every other preset keeps the partner it had; each takes the rule, seven places back: knot bell, glass.
 * (2026-11-25, PIP's six, h1's third instrument; LEAP and DUO on X2 only) eighty-nine: appended after "aurora", so every
 * other preset keeps the partner it had; each takes the rule, seven places back: knot organ .. eclipse.
 * (2026-11-26, LAVA) Eight presets append after pip noise; each takes the partner seven places back,
 * from aurora through lava molten. ACID remains available on X2.
 * (2026-11-26, TURBO) Seven presets append after lava hoover; each takes the partner seven places back, from lava
 * square through lava hoover. BRASS remains available on X2 (a twin of cruise in the preset gate).
 * (2026-11-21, lofi's four more, an owner's ear round, tools/lofi_candidates.py) thirty-six: they are appended after
 * "step lead", so every surviving preset keeps the partner it had, and each new preset takes the rule afresh, seven
 * places back over thirty-six, (k - 7) mod 36: "pulse stab" for "noise perc" (32), "metal ring" for "saw lead"
 * (33), "pulse ld" for "stair wob" (34) and "wave bass" for "vox lead" (35). The round's six candidates lost two to
 * the ear, and neither is a preset, so no case and no partner moves for them: "crush bass" was heard as a duplicate of
 * "wave bass", and "1bit bass" was cut as unpleasant. What the four reach of the panel where the landing's five did
 * not: the saw and the noise waves, and a third wave table ("vox lead"'s 12).
 * (2026-11-21, lofi's "sq 50", the 1-bit round's one keep) thirty-seven: appended after "vox lead", so every
 * surviving preset keeps the partner it had, and the new one takes the rule afresh, seven places back over
 * thirty-seven, (36 - 7) mod 37 = 29: "arp 8bit". It is another 50 % pulse (duty 3 on both), so the case renders the
 * same shape at two depths, 4bit against 8bit, with the two tones and envelopes apart. The round's other three rows
 * were not kept and are no presets, so no case and no partner moves for them: "wram 1bit" and "buzz 1bit" were heard
 * against "vox lead" and lost, and "crush sq" was the kept square with the crush on.
 * (2026-11-23, frames' eleven, our LOOM fork's jacquard set) forty-eight: appended after "sq 50", so every surviving
 * preset keeps the partner it had, and each new one takes the rule afresh, seven places back over forty-eight,
 * (k - 7) mod 48: "wave lead" (30) for "frames" (37), "step lead" (31) for "vowel pad", "noise perc" (32) for
 * "glass keys", "saw lead" (33) for "growl", "stair wob" (34) for "wobble", "vox lead" (35) for "octave pad",
 * "sq 50" (36) for "spiral pad", "frames" (37) for "chip lead", "vowel pad" (38) for "shimmer", "glass keys" (39)
 * for "nasal lead" and "growl" (40) for "digi pluck". The first seven of those are lofi's and the last four
 * frames' own, so every case compares the engine against another engine's preset or against its own: "chip lead"
 * against the preset that is a new frames track's sound, "shimmer" against a pad's vowels, "nasal lead" against
 * the glass keys, and "digi pluck" against the fold table's growl.
 * (2026-11-23, frames' eighteen more, the preset pass) sixty-six: appended after "digi pluck" (the fork's 2026-10-28
 * round's six, then its 2026-10-29 round's twelve scan-envelope patches), so every surviving preset keeps the partner
 * it had. The rule is **seven places back when the row was added**, not seven places back modulo the list's current
 * length: a row's partner is fixed once written and never re-derived for a longer list. Here k - 7 for k = 48..65 is
 * 41..58, all inside the sixty-six rows, so nothing wraps and both readings agree: "wobble" (41) for "throat bass"
 * (48), "octave pad" (42) for "throat stab", "spiral pad" (43) for "radio", "chip lead" (44) for "robot vox",
 * "shimmer" (45) for "nasal brass", "nasal lead" (46) for "sitar", "digi pluck" (47) for "vowel pluck", then each
 * of the pass's last eleven (55..65) paired with one of its first eleven (48..58): "throat bass" (48) for "prime
 * bell" (55), "throat stab" for "fold punch", "radio" for "fib bloom", "robot vox" for "chirp zap", "nasal brass"
 * for "wah lead", "sitar" for "octave keys", "vowel pluck" for "soft square", "prime bell" for "yow", "fold punch"
 * for "grit stab", "fib bloom" for "grain pad" and "chirp zap" (58) for "bent pluck" (65). The first seven pairs
 * are against the forty-eight's, so the pass opens against the presets it joins; the last eleven are the pass's
 * own.
 * (2026-11-24, the bass spike's two) sixty-eight: "rubber" and "squelch" go in at 27 and 28, after the
 * pulse's nine (gen_presets.py FILES, the file's own order), so their lines go in there and every other preset keeps the
 * partner it had; each takes the rule once, seven places back by its place in the sixty-eight: "pulse lead" (20) for
 * "rubber" (27) and "pulse brass" (21) for "squelch" (28).
 * (2026-12-07, lofi's "soft keys", the owner's) a hundred and five: it goes in at 39, after "sq 50" (gen_presets.py
 * FILES, lofi.py's own order), so its line goes in there and every other preset keeps the partner it had; it takes the
 * rule once, seven places back by its place in the hundred and five: "wave lead" (32) for "soft keys" (39), lofi
 * against lofi.
 * (2026-12-09, the curated sets' three: ep200, harp, steel) a hundred and eight: they go in at 6, 7 and 8, after the
 * violin (gen_presets.py FILES), so their lines go in there and every other preset keeps the partner it had; each
 * takes the rule once, seven places back by its place in the hundred and eight: "turbo night" (107) for "ep200" (6),
 * "grand" (0) for "harp" (7) and "nylon" (1) for "steel" (8).
 * (2026-12-09, KOI) a hundred and sixteen: eight presets append after "turbo night", one an algorithm, so every other
 * preset keeps the partner it had; each takes the rule, seven places back: "cruise" (101) for "handpan" (108) through
 * "turbo night" (107) for "koi bowl" (114), then "handpan" (108) for "koi rain" (115), KOI against KOI. None of KOI's
 * eight algorithms is on X2 only.
 * (2026-12-12, URCHIN) a hundred and twenty-four: eight presets append after "koi rain", one an algorithm, so every
 * other preset keeps the partner it had; each takes the rule, seven places back: "tongue drum" (110) for "urchin keys"
 * (117) through "koi rain" (116) for "metal gear" (123), then "urchin keys" (117) for "chaos" (124), URCHIN against
 * URCHIN. None of URCHIN's eight algorithms is on X2 only.
 * (2026-12-12, INK) a hundred and thirty-two: eight presets append after "chaos", one an algorithm, so every other
 * preset keeps the partner it had; each takes the rule, seven places back: "urchin bell" (118) for "ink brush" (125)
 * through "metal gear" (123) for "theremin" (130), then "chaos" (124) for "ink fuzz" (131) and "ink brush" (125)
 * for "ink glitch" (132), INK against INK. None of INK's eight algorithms is on X2 only.
 * (2026-12-19) The ten H1 chord sounds follow INK, paired seven places back as above.
 * (2026-12-20) VOX's four follow the H1 chords and pair seven places back, from "snap lead" through "pocket stab".
 * (2026-12-21) VOX's eleven expansion presets append after "vox stab" and each takes the rule, seven places back by
 * its place in the hundred and fifty-seven: "tin bell" (139) for "monastery" (146), "sour pair" for "seraph",
 * "duck dive" for "alto", "aah pad" for "vox keys", "ooh choir" for "dew", "hum lead" for "undertone", "vox stab"
 * for "vox brass", then "monastery" (146) for "soul chop" (153), "seraph" for "bloom", "alto" for "velvet vox" and
 * "vox keys" for "pulse choir". No earlier preset's partner or case moves.
 * (2026-12-23, strings and chords) a hundred and sixty-four: six on the pulse after "squelch", one on h1 after "duck
 * dive" (gen_presets.py FILES reads their files last), each with the preset seven places before it in that list; every
 * other preset keeps the partner it had.
 * (the cello) a hundred and sixty-five: it goes in at 9, after the steel, with "bass" (2), seven places before it.
 * (2026-12-23, the presets in groups: gen_presets.py ordered) the list is in the presets' new order, each with the partner
 * it had; the places named above are those of their day.
 * (the engines' order: vox before frames) VOX's fifteen rows move with it, each with the partner it had.
 * (HAUNT) a hundred and seventy-three: its eight are the list's last, each with the preset seven places before it.
 * (ORBIT) a hundred and eighty: its seven are the list's last, by the same rule.
 * (VOX's softer voices) a hundred and eighty-seven: added after ORBIT, so ORBIT's seven are their partners, in order. */
static const char *const PARTNER[] = {   /* (NPRESETS: checked where it is used) */
    "bass",                                               /* grand */
    "turbo night",                                        /* ep200 */
    "grand",                                              /* nylon */
    "nylon",                                              /* steel */
    "nylon",                                              /* bass */
    "grand",                                              /* harp */
    "pulse stab",                                         /* violin */
    "bass",                                               /* cello */
    "wide pad",                                           /* flute */
    "supersaw",                                           /* trumpet */
    "pulse bass",                                         /* e-piano */
    "grand",                                              /* clav */
    "nylon",                                              /* organ */
    "bass",                                               /* dusty keys */
    "e-piano",                                            /* digital */
    "e-bass",                                             /* pm pluck */
    "pulse brass",                                        /* bell */
    "pulse pluck",                                        /* mallet */
    "bell",                                               /* pm pad */
    "clav",                                               /* pm brass */
    "mallet",                                             /* pm lead */
    "pulse lead",                                         /* e-bass */
    "dusty keys",                                         /* reed */
    "pm lead",                                            /* pulse lead */
    "reed",                                               /* supersaw */
    "pm lead",                                            /* pulse pluck */
    "pulse bass",                                         /* metal ring */
    "pm brass",                                           /* wide pad */
    "pulse pluck",                                        /* ensemble */
    "wide pad",                                           /* string box */
    "supersaw",                                           /* rave chord */
    "pulse stab",                                         /* organ chord */
    "metal ring",                                         /* deep chord */
    "rubber",                                             /* glow chord */
    "pm brass",                                           /* pulse brass */
    "reed",                                               /* pulse stab */
    "pm pad",                                             /* pulse bass */
    "pulse lead",                                         /* rubber */
    "pulse brass",                                        /* squelch */
    "pulse lead",                                         /* pulse ld */
    "wide pad",                                           /* wave lead */
    "supersaw",                                           /* step lead */
    "metal ring",                                         /* saw lead */
    "pulse ld",                                           /* stair wob */
    "wave bass",                                          /* vox lead */
    "arp 8bit",                                           /* sq 50 */
    "wave lead",                                          /* soft keys */
    "pulse pluck",                                        /* arp 8bit */
    "pulse stab",                                         /* noise perc */
    "pulse brass",                                        /* wave bass */
    "snap lead",                                          /* aah pad */
    "velvet keys",                                        /* ooh choir */
    "tin bell",                                           /* monastery */
    "sour pair",                                          /* seraph */
    "seraph",                                             /* bloom */
    "vox keys",                                           /* pulse choir */
    "orbit drift",                                        /* far choir */
    "orbit hole",                                         /* low swell */
    "aah pad",                                            /* vox keys */
    "alto",                                               /* velvet vox */
    "ooh choir",                                          /* dew */
    "vox stab",                                           /* vox brass */
    "pocket stab",                                        /* vox stab */
    "monastery",                                          /* soul chop */
    "soft brass",                                         /* hum lead */
    "duck dive",                                          /* alto */
    "nebula",                                             /* far aah */
    "pulsar",                                             /* low voice */
    "orbit comet",                                        /* closed hum */
    "quasar",                                             /* murmur */
    "orbit radio",                                        /* light voice */
    "hum lead",                                           /* undertone */
    "wave lead",                                          /* frames */
    "noise perc",                                         /* glass keys */
    "sitar",                                              /* octave keys */
    "vowel pluck",                                        /* soft square */
    "growl",                                              /* digi pluck */
    "nasal lead",                                         /* sitar */
    "digi pluck",                                         /* vowel pluck */
    "chirp zap",                                          /* bent pluck */
    "vowel pad",                                          /* shimmer */
    "throat bass",                                        /* prime bell */
    "step lead",                                          /* vowel pad */
    "vox lead",                                           /* octave pad */
    "sq 50",                                              /* spiral pad */
    "radio",                                              /* fib bloom */
    "fib bloom",                                          /* grain pad */
    "chip lead",                                          /* robot vox */
    "prime bell",                                         /* yow */
    "shimmer",                                            /* nasal brass */
    "octave pad",                                         /* throat stab */
    "fold punch",                                         /* grit stab */
    "frames",                                             /* chip lead */
    "glass keys",                                         /* nasal lead */
    "nasal brass",                                        /* wah lead */
    "saw lead",                                           /* growl */
    "stair wob",                                          /* wobble */
    "wobble",                                             /* throat bass */
    "throat stab",                                        /* fold punch */
    "spiral pad",                                         /* radio */
    "robot vox",                                          /* chirp zap */
    "wah lead",                                           /* moon */
    "octave keys",                                        /* sun */
    "soft square",                                        /* storm */
    "grit stab",                                          /* comet */
    "grain pad",                                          /* abyss */
    "knot bell",                                          /* eclipse */
    "glass",                                              /* aurora */
    "ink reed",                                           /* sun stab */
    "ink whistle",                                        /* snap lead */
    "cut glass",                                          /* sour pair */
    "pinwheel",                                           /* duck dive */
    "snap lead",                                          /* low strings */
    "bent pluck",                                         /* pure */
    "moon",                                               /* knot bell */
    "sun",                                                /* glass */
    "storm",                                              /* knot organ */
    "storm",                                              /* gong */
    "comet",                                              /* box */
    "abyss",                                              /* chime */
    "pure",                                               /* void */
    "ink erhu",                                           /* pinwheel */
    "knot organ",                                         /* pip pulse */
    "gong",                                               /* pip stairs */
    "box",                                                /* pip pwm */
    "chime",                                              /* pip triad */
    "void",                                               /* pip wave */
    "eclipse",                                            /* pip noise */
    "ink glitch",                                         /* pocket stab */
    "aurora",                                             /* lava molten */
    "pip pulse",                                          /* lava square */
    "pip stairs",                                         /* lava growl */
    "pip pwm",                                            /* lava reed */
    "pip triad",                                          /* lava hollow */
    "pip wave",                                           /* lava shred */
    "pip noise",                                          /* lava quake */
    "lava molten",                                        /* lava hoover */
    "lava square",                                        /* cruise */
    "lava growl",                                         /* turbo keys */
    "lava reed",                                          /* turbo slap */
    "lava hollow",                                        /* turbo mall */
    "lava shred",                                         /* turbo lead */
    "lava quake",                                         /* arcade */
    "lava hoover",                                        /* turbo night */
    "ink fuzz",                                           /* soft brass */
    "cruise",                                             /* handpan */
    "turbo keys",                                         /* tongue drum */
    "turbo slap",                                         /* kalimba */
    "turbo mall",                                         /* marimba */
    "turbo lead",                                         /* koi drops */
    "arcade",                                             /* gamelan */
    "turbo night",                                        /* koi bowl */
    "handpan",                                            /* koi rain */
    "tongue drum",                                        /* urchin keys */
    "kalimba",                                            /* urchin bell */
    "marimba",                                            /* urchin bass */
    "koi drops",                                          /* brass stack */
    "gamelan",                                            /* organ stack */
    "koi bowl",                                           /* crystal */
    "koi rain",                                           /* metal gear */
    "urchin keys",                                        /* chaos */
    "ink flute",                                          /* cut glass */
    "theremin",                                           /* velvet keys */
    "sun stab",                                           /* tin bell */
    "urchin bell",                                        /* ink brush */
    "urchin bass",                                        /* ink reed */
    "brass stack",                                        /* ink flute */
    "organ stack",                                        /* ink erhu */
    "crystal",                                            /* ink whistle */
    "metal gear",                                         /* theremin */
    "chaos",                                              /* ink fuzz */
    "ink brush",                                          /* ink glitch */
    "ink reed",                                           /* seance */
    "ink flute",                                          /* crypt */
    "ink erhu",                                           /* wraith */
    "ink whistle",                                        /* static */
    "theremin",                                           /* haunt choir */
    "ink fuzz",                                           /* haunt bells */
    "ink glitch",                                         /* haunt deep */
    "seance",                                             /* haunt void */
    "crypt",                                              /* nebula */
    "wraith",                                             /* orbit drift */
    "static",                                             /* pulsar */
    "haunt choir",                                        /* orbit comet */
    "haunt bells",                                        /* quasar */
    "haunt deep",                                         /* orbit radio */
    "haunt void",                                         /* orbit hole */
};
static int preset_by_name(const char *nm)
{
    int k;
    for (k = 0; k < NPRESETS; k++)
        if (!strcmp(PRESETS[k].name, nm))
            return k;
    return -1;
}

static void synth_cases(void)
{
    int e, ft, ct, k;
    char name[64];
    for (e = 0; e < NENGINE; e++) {
        if (!eg_synth(e))
            continue;
        for (ft = 0; ft < NFT; ft++)
            for (ct = 0; ct < NCT; ct++) {
                int t;
                for (t = 0; t < NTRK; t++)
                    sound_default(par[t], e);
                par[0][TP_FTYPE] = (uint8_t)ft;
                par[0][TP_RES] = 90;
                par[0][TP_FENV] = 100;
                par[0][TP_E1] = 90; par[0][TP_E2] = 30; par[0][TP_E3] = 100; par[0][TP_E4] = 110;
                if (e == EG_PULSE)               /* (the pulse's E2..E4 held 0 alone until the pad, which the old
                                                  * pulse rendered as 30/100/110 bit for bit; the pad: vp_cases) */
                    par[0][TP_E2] = par[0][TP_E3] = par[0][TP_E4] = 0;
                par[0][TP_CTYPE] = (uint8_t)ct;
                par[0][TP_CAMT] = 90; par[0][TP_CTONE] = 70; par[0][TP_CMIX] = 110;
                par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LDEST] = LD_FILTER; par[0][TP_LAMT] = 100;
                par[0][TP_SEND1] = 60; par[0][TP_SEND2] = 30;
                par[1][TP_FTYPE] = (uint8_t)(ft + 1 < FT_LPBP ? ft + 1 : 0);   /* the six types before lp+bp keep
                                                                  * the partners they had (format of 2026-11-25) */
                snprintf(name, sizeof name, "synth %d %d %d", e, ft, ct);   /* (its number, never its name) */
                synth_case(name);
            }
    }
    for (k = 0; k < NPRESETS; k++) {
        int t;
        for (t = 0; t < NTRK; t++)
            sound_default(par[t], EG_HYBRID);
        memcpy(par[0], PRESETS[k].par, NTP_SOUND);
        if ((int)(sizeof PARTNER / sizeof PARTNER[0]) != NPRESETS) {
            fprintf(stderr, "dsp_hash: the partner table has %d entries, the presets %d\n",
                    (int)(sizeof PARTNER / sizeof PARTNER[0]), NPRESETS);
            exit(3);
        }
        int partner = preset_by_name(PARTNER[k]);
        if (partner < 0) {                        /* (retarget the case in the commit that deleted it) */
            fprintf(stderr, "dsp_hash: preset \"%s\"'s partner \"%s\" is gone\n", PRESETS[k].name, PARTNER[k]);
            exit(2);
        }
        memcpy(par[1], PRESETS[partner].par, NTP_SOUND);
        snprintf(name, sizeof name, "preset %s / %s", PRESETS[k].name, PARTNER[k]);
        synth_case(name);
    }
    /* the envelopes past 127 (ENV_HI, LOOM 6dc6ec2): the amp's release and the filter's attack at 146, one engine, the
     * knobs of the "synth" cases above (ft 0 is lp24; the character off) */
    for (k = 0; k < 2; k++) {
        int t;
        for (t = 0; t < NTRK; t++)
            sound_default(par[t], EG_HYBRID);
        par[0][TP_FENV] = 100;
        par[0][k ? TP_FA : TP_R] = ENV_HI;
        synth_case(k ? "env long filter A146" : "env long amp R146");
    }
    /* the low cut (landing 7c, LOOM 69c6b13): TP_HPF 20 and 100 on one engine through each filter type, the character off,
     * the knobs of the "synth" cases above; and one with the character stage (drive, lp24, 100) */
    for (k = 0; k < 2 * NFT + 1; k++) {
        int t;
        const int hv = k < NFT ? 20 : 100, ft = k < 2 * NFT ? k % NFT : FT_LP24;
        for (t = 0; t < NTRK; t++)
            sound_default(par[t], EG_HYBRID);
        par[0][TP_FTYPE] = (uint8_t)ft;
        par[0][TP_RES] = 90;
        par[0][TP_FENV] = 100;
        par[0][TP_HPF] = (uint8_t)hv;
        if (k == 2 * NFT) {
            par[0][TP_CTYPE] = CT_DRIVE;
            par[0][TP_CAMT] = 90; par[0][TP_CTONE] = 70; par[0][TP_CMIX] = 110;
        }
        snprintf(name, sizeof name, k == 2 * NFT ? "lowcut %d ft %d character" : "lowcut %d ft %d", hv, ft);
        synth_case(name);
    }
    /* Play's retrig (landing 7a, LOOM befcf7b): a held two-note phrase, the second key while the first is down (a tie:
     * the old note fades over RT_FLOOR_S on a second voice, the new one starts from zero, the filter carried on), one
     * engine each, the knobs of the engines' defaults */
    for (k = 0; k < 2; k++) {
        int t;
        for (t = 0; t < NTRK; t++)
            sound_default(par[t], k ? EG_PM : EG_HYBRID);
        par[0][TP_VMODE] = VM_RETRIG;
        synth_init(S, par);
        synth_tempo(S, 120.0f);
        hash_init();
        synth_note_on(S, 0, 48, 100, 0, 1);
        synth_blocks(30);
        synth_note_on(S, 0, 55, 90, 0, 2);
        synth_blocks(30);
        synth_note_off(S, 0, 1);
        synth_note_off(S, 0, 2);
        synth_blocks(30);
        out(k ? "retrig pm" : "retrig felt");
    }
    /* Play's carry (2026-12-08): synth_test t_carry's chord pair -- a PM pad (attack 0, sustain full, a slow release,
     * portamento 60), C-E-G held on id 1, then D-F-A on id 2 carrying its three voices -- 40 blocks after the change */
    {
        int t, i;
        for (t = 0; t < NTRK; t++)
            sound_default(par[t], EG_HYBRID);
        sound_default(par[0], EG_PM);
        par[0][TP_A] = 0;
        par[0][TP_S] = 127;
        par[0][TP_R] = 100;
        par[0][TP_PORTA] = 60;
        par[0][TP_LTYPE] = LT_OFF;
        par[0][TP_VMODE] = VM_CARRY;
        synth_init(S, par);
        synth_tempo(S, 120.0f);
        hash_init();
        for (i = 0; i < 3; i++)
            synth_note_on(S, 0, i == 0 ? 60 : i == 1 ? 64 : 67, 100, 0, (uint32_t)(10 + i) | 1u << TAG_CID_SHIFT);
        synth_blocks(30);
        for (i = 0; i < 3; i++)
            synth_note_on(S, 0, i == 0 ? 62 : i == 1 ? 65 : 69, 100, 0, (uint32_t)(20 + i) | 2u << TAG_CID_SHIFT);
        synth_blocks(40);
        out("carry chord change");
    }
}

/* ---- the mod envelopes (landing 6b, LOOM 4c43de6 / c45306c): spec §11's 24 cases. The envelopes are the sound changing
 * by intent, so these are saved, not compared with a before; the 672 above are the proof that off changes nothing ---- */
static void menv_set(int e, int target, int a, int d, int sus, int r, int amt, int loop)
{
    int i, tg = 0;
    for (i = 0; i < menv_targets(); i++)
        if (menv_target_par(i) == target)
            tg = i + 1;
    if (!tg || !menv_target_ok(par[0], tg - 1)) {         /* (a case that names a target its sound refuses is wrong) */
        fprintf(stderr, "dsp_hash: menv target %d is not the sound's (engine %d)\n", target, par[0][TP_ENGINE]);
        exit(4);
    }
    par[0][TP_ME(e, ME_TGT)] = (uint8_t)tg;
    par[0][TP_ME(e, ME_A)] = (uint8_t)a;
    par[0][TP_ME(e, ME_D)] = (uint8_t)d;
    par[0][TP_ME(e, ME_S)] = (uint8_t)sus;
    par[0][TP_ME(e, ME_R)] = (uint8_t)r;
    par[0][TP_ME(e, ME_AMT)] = (uint8_t)amt;
    par[0][TP_ME(e, ME_LOOP)] = (uint8_t)loop;
}
static int menv_ix(int target)
{
    int i;
    for (i = 0; i < menv_targets(); i++)
        if (menv_target_par(i) == target)
            return i + 1;
    return 0;
}
static void menv_sound(int e)                     /* the knobs of the "synth" cases, on every track */
{
    int t;
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], e);
    par[0][TP_RES] = 90;
    par[0][TP_FENV] = 100;
    par[0][TP_E1] = 90; par[0][TP_E2] = 30; par[0][TP_E3] = 100; par[0][TP_E4] = 110;
    if (e == EG_PULSE)
        par[0][TP_E2] = par[0][TP_E3] = par[0][TP_E4] = 0;
    par[0][TP_SEND1] = 60; par[0][TP_SEND2] = 30;
}
/* the LFO on a control past its module's four (upstream 78bd10d, #52): each engine's first or its gains' row, the filter's
 * low cut, one under a mod envelope on the same knob, and one let go mid-note (the quick path's bump: synth_prepare's
 * lx_was). dsp-quick holds each against the long way */
static int lfo_lx(int mod, const char *want)       /* the TP_LX value naming want on the sound in par[0], -1 none */
{
    char num[24], unit[8];
    par[0][TP_LTYPE] = LT_WAVE;
    par[0][TP_LDEST] = (uint8_t)mod;
    for (int k = 4; k <= tp_info_par(TP_LX, par[0])->hi; k++) {
        tp_text_par(TP_LX, k, par[0], num, unit);
        for (char *c = num; *c; c++)                /* (names.h: here a NM() has its '_') */
            if (*c == '_')
                *c = ' ';
        if (!strcmp(num, want))
            return k;
    }
    return -1;
}
static void lfo_ext_cases(void)
{
    static const struct { int eg, mod; const char *want; } C[8] = {
        {EG_HYBRID, LD_FILTER, "low cut"}, {EG_HYBRID, LD_SYNTH, "stretch"}, {EG_HYBRID, LD_SYNTH, "width"},
        {EG_PM, LD_SYNTH, "keyscale"},     {EG_PULSE, LD_SYNTH, "saw"},       {EG_PULSE, LD_SYNTH, "ring"},
        {EG_LOFI, LD_SYNTH, "crush"},      {EG_FRAMES, LD_SYNTH, "scan env"}};
    char name[64];
    int k, lx;
    for (k = 0; k < 8; k++) {
        menv_sound(C[k].eg);
        if (C[k].eg == EG_LOFI) {                 /* (its chip by default: E1 90 is STEP's, whose crush is none, S3) */
            uint8_t d[NTP];
            sound_default(d, EG_LOFI);
            par[0][TP_E1] = d[TP_E1];
        }
        if ((lx = lfo_lx(C[k].mod, C[k].want)) < 0) {
            fprintf(stderr, "dsp_hash: no LFO control \"%s\" on engine %d\n", C[k].want, C[k].eg);
            exit(1);
        }
        par[0][TP_LX] = (uint8_t)lx;
        par[0][TP_LAMT] = 110;
        par[0][TP_LSPEED] = 30;
        snprintf(name, sizeof name, "lfo ext %d %s", C[k].eg, C[k].want);
        synth_case(name);
    }
    menv_sound(EG_PULSE);                         /* an envelope on the same knob: the LFO on the envelope's value */
    par[0][TP_LX] = (uint8_t)lfo_lx(LD_SYNTH, "saw");
    par[0][TP_LAMT] = 100;
    menv_set(0, TP_X4, 10, 60, 40, 80, 100, 1);
    synth_case("lfo ext pulse saw+menv");
    for (k = 0; k < 4; k++) {                     /* held notes; the LFO taken off the low cut / the width mid-note, at
                                                  * two of its phases (a square at a clamped end can equal the knob) */
        menv_sound(EG_HYBRID);
        par[0][TP_LX] = (uint8_t)lfo_lx(k & 1 ? LD_SYNTH : LD_FILTER, k & 1 ? "width" : "low cut");
        par[0][TP_LAMT] = (uint8_t)(k & 2 ? 20 : 120);   /* (20: the other sign, never clamped at the knob's end) */
        par[0][TP_LSPEED] = 30;
        synth_init(S, par);
        synth_tempo(S, 120.0f);
        hash_init();
        synth_note_on(S, 0, 48, 100, 0, 1);
        synth_note_on(S, 0, 55, 90, 0, 2);
        synth_blocks(25);
        par[0][TP_LTYPE] = LT_OFF;                /* (straight off: no other route forces the part the long way) */
        synth_blocks(20);
        synth_note_off(S, 0, 1);
        synth_note_off(S, 0, 2);
        synth_blocks(20);
        snprintf(name, sizeof name, "lfo ext %s let go%s", k & 1 ? "width" : "low cut", k & 2 ? " negative" : "");
        out(name);
    }
}
/* the per-stretch set-up's cache (landing B, synth.c synth_prepare): a track's knobs, its character, its pan, its
 * level, its two sends, its LFO, its Insert 2, its mod envelopes, the performance's offsets and the tempo sit still
 * across twenty-five stretches with the notes held -- the cache warm -- and then move, one at a time, three stretches
 * apart, so each is a key that moved on its own: a cached value that did not follow its input (a range the key missed,
 * a lock's generation, a tempo the LFO's synced rate follows, a performance offset, a mod envelope's target) moves this
 * case's hash. The last moves are a lock on the level (a counted write, not a byte), the tempo (the LFO's rate is
 * synced at TP_LSPEED 3), a performance pan and send and the mixer's mute, the character's mix back out of the bypass
 * the key saw at 70, and a mod envelope's target last. The track's engine never changes here: a voice of another engine
 * than its track's takes no mod envelope's overlay (voice_chunk's `own`), so an engine change would leave the last move
 * inaudible */
static void set_up_moved(void)
{
    static const struct { int at, p, v; } mv[] = {
        {25, TP_CAMT, 118}, {28, TP_CTONE, 24}, {31, TP_PAN, 96}, {34, TP_LEVEL, 70},
        {37, TP_SEND1, 96}, {40, TP_SEND2, 44}, {43, TP_FTYPE, FT_LP12}, {46, TP_CUT, 96},
        {49, TP_LTYPE, LT_WOBBLE}, {52, TP_LAMT, 104}, {55, TP_LDEST, 96}, {58, TP_LX2, 8},
        {61, TP_LSPEED, 3}, {64, TP_I2EF, EF_DELAY}, {67, TP_I2MIX, 100}, {70, TP_CMIX, 0},
    };
    int b, e, t, held = 0;
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_HYBRID);
    par[0][TP_CTYPE] = CT_DRIVE;
    par[0][TP_CAMT] = 70; par[0][TP_CTONE] = 80; par[0][TP_CMIX] = 110;
    par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LDEST] = LD_FILTER; par[0][TP_LAMT] = 90; par[0][TP_LSPEED] = 2;
    par[0][TP_SEND1] = 60; par[0][TP_SEND2] = 30;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    efx_pool_set(ins_pool, 66);
    hash_init();
    synth_note_on(S, 0, 48, 100, 0, 1);
    synth_note_on(S, 0, 55, 90, 0, 2);
    synth_note_on(S, 0, 63, 110, 0, 3);
    synth_note_on(S, 1, 36, 120, 0, 4);
    for (b = 0; b < 100; b++) {
        for (e = held; e < (int)(sizeof mv / sizeof mv[0]) && mv[e].at == b; e++) {
            par[0][mv[e].p] = (uint8_t)mv[e].v;
            held = e + 1;
        }
        if (b == 76)
            synth_lock(S, 0, TP_LEVEL, 20);          /* (a lock: the synth's own write, which says what it moved) */
        if (b == 79)
            synth_tempo(S, 94.0f);                   /* (the LFO's rate: synced at TP_LSPEED 3) */
        if (b == 82)
            synth_perf(S, 0)->pan = 30;              /* (a performance offset: read through P, in the key's perf) */
        if (b == 85)
            synth_perf(S, 0)->send1 = 50;
        if (b == 88)
            synth_perf(S, 0)->mute = 1;              /* (the voices' dry gains: the quick path's key) */
        if (b == 91)
            synth_perf(S, 0)->mute = 0;
        if (b == 94)
            par[0][TP_CMIX] = 110;                   /* (out of the bypass the key saw at 73) */
        if (b == 97)                                 /* (last: nothing after it makes the key move, so a key that
                                                      * misses these bytes leaves the envelope unmade for the case) */
            menv_set(1, TP_CUT, 20, 70, 30, 80, 90, 0);
        ins_blocks(1);
    }
    out("set-up moved");
    ins_clean();
}
/* every parameter a lock reaches, locked and let go one after another on a sounding track: a lock makes again only the
 * parts of the track's set-up that read it (synth.c lock_parts). One that names too few plays the old value here, or fails
 * the check a SYNTH_QUICK_CHECK build makes (derive_check). A second track's level moves while it is silent, and its bus
 * starts at the new one */
static void set_up_locked(void)
{
    static const struct { int eg, x1, lfo; const char *name; } E[] = {
        {EG_HYBRID, -1, LT_WAVE, "hybrid"}, {EG_PM, -1, LT_OFF, "pm"}, {EG_PULSE, -1, LT_WOBBLE, "pulse"},
        {EG_LOFI, -1, LT_DRIFT, "lofi"}, {EG_FRAMES, -1, LT_WAVE, "frames"}, {EG_VOX, -1, LT_OFF, "vox"},
        {EG_H1, H1_TIDE, LT_PUMP, "h1 tide"}, {EG_H1, H1_PIP, LT_OFF, "h1 pip"}};   /* (PIP: a knob its bus reads) */
    char name[64];
    for (int k = 0; k < (int)(sizeof E / sizeof E[0]); k++) {
        uint32_t tag = 10;
        for (int t = 0; t < NTRK; t++)
            sound_default(par[t], E[k].eg);
        if (E[k].x1 >= 0)
            par[0][TP_X1] = (uint8_t)E[k].x1;
        par[0][TP_CTYPE] = CT_TAPE; par[0][TP_CAMT] = 50; par[0][TP_CTONE] = 80; par[0][TP_CMIX] = 100;
        par[0][TP_LTYPE] = (uint8_t)E[k].lfo; par[0][TP_LAMT] = 90; par[0][TP_LSPEED] = 40;
        par[0][TP_SEND1] = 60; par[0][TP_SEND2] = 30;
        par[0][TP_I2EF] = EF_PHASER; par[0][TP_I2MIX] = 60;
        if (k & 1 && E[k].eg != EG_H1) {             /* (inserts that read either's mode and extras) */
            par[0][TP_CTYPE] = E[k].eg == EG_VOX ? EF_REVERB : EF_DELAY;
            par[0][TP_I2EF] = E[k].eg == EG_VOX ? EF_DELAY : EF_REVERB;
        }
        menv_set(0, TP_CUT, 10, 60, 40, 50, 90, 0);
        menv_set(1, TP_RES, 20, 50, 60, 40, 30, 1);
        synth_init(S, par);
        synth_tempo(S, 120.0f);
        efx_pool_set(ins_pool, 66);
        hash_init();
        synth_note_on(S, 0, 48, 100, 0, 1);
        for (int p = 0, q = 0; p < NTP; p++) {
            const tp_info_t *in = tp_info(p, par[0][TP_ENGINE]);
            if ((p >= TP_DRUM0 && tp_lock2_at(p) < 0) || p == TP_ENGINE || !in || in->hi <= in->lo)
                continue;
            /* (vox's line stands for the sound from before soft, close and BODY past 127: vox_cases has theirs) */
            if (E[k].eg == EG_VOX && (p == TP_X3 || p == TP_X4))
                continue;
            const int hi = E[k].eg == EG_VOX && p == TP_E2 ? 127 : in->hi, mid = (in->lo + hi + 1) / 2;
            synth_lock(S, 0, p, par[0][p] < mid ? (mid + hi + 1) / 2 : in->lo);
            synth_note_on(S, 0, 55 + q % 7, 90, 0, ++tag);   /* (a start hears what a held voice does not) */
            if (q % 8 == 0)
                synth_note_on(S, 1, 40, 100, 0, 1000);
            if (q % 8 == 1)
                synth_choke_all(S);                  /* (its bus falls silent; the next start is at another level) */
            if (q % 8 == 4)
                par[1][TP_LEVEL] = (uint8_t)(40 + q % 80);
            ins_blocks(2);
            synth_note_off(S, 0, tag);
            synth_lock(S, 0, p, LOCK_NONE);
            ins_blocks(1);
            q++;
        }
        snprintf(name, sizeof name, "set-up locked %s", E[k].name);
        out(name);
        ins_clean();
    }
}
/* the shared LFO and the track's own on one bus while locks move the other part of it: the destination turned straight from
 * the inserts' amount to a send or the pan and back, an insert's knob ridden by the track's LFO, and a send, the level, the
 * pan and an insert's knob locked and let go between (synth.c glfo_bus, DV_BUS and DV_INS: each is made again without the
 * other, so an offset left in the part that stands plays here) */
static void set_up_shared(void)
{
    static const uint16_t LK[] = {TP_SEND1, TP_LEVEL, TP_I2K2, TP_PAN, TP_CAMT, TP_SEND2, TP_CMIX, TP_LAMT, TP_LSPEED, TP_OCT};
    static const uint8_t DEST[] = {GD_CHAR, GD_SEND1, GD_CHAR, GD_PAN, GD_SEND2, GD_CHAR, GD_CUT}, LX[] = {2, 3, 6, 7};
    int b, q;
    for (int t = 0; t < NTRK; t++)
        sound_default(par[t], EG_PM);
    memset(par[SY_GLFO_TRK], 0, NTP);
    par[SY_GLFO_TRK][TP_LTYPE] = 1; par[SY_GLFO_TRK][TP_LSPEED] = 90; par[SY_GLFO_TRK][TP_LAMT] = 110;
    par[SY_GLFO_TRK][TP_LX] = 1;                         /* (track 1 alone) */
    par[0][TP_CTYPE] = CT_DRIVE; par[0][TP_CAMT] = 50; par[0][TP_CTONE] = 80; par[0][TP_CMIX] = 100;
    par[0][TP_SEND1] = 60; par[0][TP_SEND2] = 30;
    par[0][TP_I2EF] = EF_PHASER; par[0][TP_I2K1] = 40; par[0][TP_I2K2] = 70; par[0][TP_I2MIX] = 60;
    par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LAMT] = 90; par[0][TP_LSPEED] = 70; par[0][TP_LDEST] = LD_AMP;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    efx_pool_set(ins_pool, 66);
    hash_init();
    for (q = 0; q < 3; q++)
        synth_note_on(S, 0, 48 + 7 * q, 100, 0, (uint32_t)(q + 1));
    for (b = 0; b < 280; b++) {
        const int p = LK[b / 4 % 10];
        if (b % 5 == 0)
            par[SY_GLFO_TRK][TP_LDEST] = DEST[b / 5 % 7];
        if (b % 70 == 0)                                 /* (the track's own LFO: the pan, Insert 1's amount, Insert 2's) */
            par[0][TP_LX] = LX[b / 70];
        if (b % 4 == 1)
            synth_lock(S, 0, p, 20 + b % 90);
        if (b % 4 == 3)
            synth_lock(S, 0, p, LOCK_NONE);
        ins_blocks(1);
    }
    out("set-up shared lfo");
    memset(par[SY_GLFO_TRK], 0, NTP);
    ins_clean();
}
/* one performance offset moved at a time on held notes, nothing else with it: a throw's pan, cut and sends, then mute's dry
 * bit (synth.c trk_key: each names the parts that read it, so one left out plays here) */
static void set_up_thrown(void)
{
    int b, q;
    for (int t = 0; t < NTRK; t++)
        sound_default(par[t], EG_PM);
    par[0][TP_CTYPE] = CT_DRIVE; par[0][TP_CAMT] = 50; par[0][TP_CTONE] = 80; par[0][TP_CMIX] = 100;
    par[0][TP_SEND1] = 60; par[0][TP_SEND2] = 30; par[0][TP_CUT] = 70;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    efx_pool_set(ins_pool, 66);
    hash_init();
    for (q = 0; q < 3; q++)
        synth_note_on(S, 0, 48 + 7 * q, 100, 0, (uint32_t)(q + 1));
    for (b = 0; b < 160; b++) {
        const int on = b % 8 < 4, v = 10 + b % 37;
        if (b % 4 == 0)
            switch (b / 8 % 5) {
            case 0: synth_perf(S, 0)->pan = (int8_t)(on ? -v : 0); break;
            case 1: synth_perf(S, 0)->cut = (int16_t)(on ? -v : 0); break;
            case 2: synth_perf(S, 0)->send1 = (int8_t)(on ? v : 0); break;
            case 3: synth_perf(S, 0)->send2 = (int8_t)(on ? v : 0); break;
            default: synth_perf(S, 0)->mute = (uint8_t)on; break;
            }
        ins_blocks(1);
    }
    out("set-up thrown");
    ins_clean();
}
/* one VOX track over the blocks a case needs: notes joined, struck again and let go. mono: legato, else poly */
static void vox_case(const char *name, int legato)
{
    par[0][TP_VMODE] = legato ? VM_LEGATO : VM_POLY;
    par[0][TP_PORTA] = legato ? 40 : 0;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    hash_init();
    synth_note_on(S, 0, 57, 100, 0, 1);
    synth_blocks(30);
    synth_note_on(S, 0, legato ? 64 : 57, 80, 0, 2);     /* (joined; or the same key struck again) */
    synth_blocks(30);
    synth_note_off(S, 0, 1);
    synth_note_off(S, 0, 2);
    synth_blocks(20);
    synth_note_on(S, 0, 60, 110, 0, 3);
    synth_blocks(20);
    out(name);
}
static void vox_sound(int body)
{
    for (int t = 0; t < NTRK; t++)
        sound_default(par[t], EG_VOX);
    par[0][TP_E2] = (uint8_t)body;
    par[0][TP_R] = 70;
}
static void vox_cases(void)
{
    vox_sound(64);
    par[0][TP_X1] = 80;                          /* (breath) */
    vox_case("vox air legato", 1);
    vox_sound(64);
    vox_case("vox restrike", 0);
    vox_sound(120);                              /* the LFO and the envelopes ask BODY for more than 127: held there */
    par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LDEST] = LD_SYNTH; par[0][TP_LX] = 1; par[0][TP_LAMT] = 127; par[0][TP_LSPEED] = 70;
    vox_case("vox body lfo", 0);
    vox_sound(100);
    menv_set(0, TP_E2, 30, 70, 90, 60, 127, 0);
    menv_set(1, TP_E2, 60, 60, 40, 60, 127, 1);
    vox_case("vox body menv", 1);
    vox_sound(80);                               /* soft, and the mouth closing and opening under the LFO */
    par[0][TP_X3] = 86; par[0][TP_X4] = 58;
    par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LDEST] = LD_FREE; par[0][TP_LX] = 7; par[0][TP_LAMT] = 100; par[0][TP_LSPEED] = 70;
    vox_case("vox soft close", 1);
    vox_sound(180);                              /* a small singer, an LFO and an envelope through 127 and on to 200 */
    par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LDEST] = LD_SYNTH; par[0][TP_LX] = 1; par[0][TP_LAMT] = 110; par[0][TP_LSPEED] = 70;
    vox_case("vox body 200 lfo", 0);
    menv_set(0, TP_E2, 30, 70, 90, 60, 24, 0);
    vox_case("vox body 200 menv", 0);
}
static void menv_cases(void)
{
    static const struct { int eg; const char *name; int knob; } E[6] = {
        {EG_HYBRID, "hybrid", TP_E2}, {EG_PM, "pm", TP_E1}, {EG_PULSE, "pulse", TP_E1},
        {EG_LOFI, "lofi", TP_E4}, {EG_FRAMES, "frames", TP_E2}, {EG_H1, "h1", TP_E1}};
    static const struct { int target; const char *name; } PM[5] = {
        {TP_RES, "res"}, {TP_FENV, "fenv"}, {TP_KTRK, "ktrk"}, {TP_PAN, "pan"}, {TP_HPF, "lowcut"}};
    char name[64];
    int k;
    for (k = 0; k < 12; k++) {                    /* each engine: env 1 on the cutoff with loop, then env 2 on its first knob */
        menv_sound(E[k / 2].eg);
        if (k & 1)
            menv_set(1, E[k / 2].knob, 10, 70, 30, 80, 100, 0);
        else
            menv_set(0, TP_CUT, 20, 60, 30, 80, 110, 1);
        snprintf(name, sizeof name, "menv %s %s", E[k / 2].name, k & 1 ? "knob" : "cut");
        synth_case(name);
    }
    menv_sound(EG_HYBRID);
    menv_set(0, LD_PITCH, 0, 70, 0, 80, 100, 0);
    synth_case("menv hybrid pitch");
    for (k = 0; k < 5; k++) {
        menv_sound(EG_PM);
        menv_set(1, PM[k].target, 10, 70, 30, 80, k == 4 ? 127 : 100, 0);
        snprintf(name, sizeof name, "menv pm %s", PM[k].name);
        synth_case(name);
    }
    menv_sound(EG_HYBRID);                        /* both on one knob, the LFO on it too (the "synth" cases' wave, filter) */
    par[0][TP_LTYPE] = LT_WAVE; par[0][TP_LDEST] = LD_FILTER; par[0][TP_LAMT] = 100;
    menv_set(0, TP_CUT, 20, 60, 30, 80, 110, 1);
    menv_set(1, TP_CUT, 0, 90, 60, 80, 40, 0);
    synth_case("menv both+lfo");
    for (k = 0; k < 2; k++) {                     /* a lock under the envelope: on its target; on its attack */
        menv_sound(EG_PM);
        menv_set(0, TP_CUT, 40, 70, 40, 80, 110, 1);
        synth_init(S, par);
        synth_tempo(S, 120.0f);
        hash_init();
        synth_note_on(S, 0, 48, 100, 0, 1);
        synth_note_on(S, 0, 55, 90, 0, 2);
        synth_blocks(20);
        synth_lock(S, 0, k ? TP_ME(0, ME_A) : TP_CUT, k ? 0 : 30);
        synth_blocks(20);
        synth_lock(S, 0, k ? TP_ME(0, ME_A) : TP_CUT, LOCK_NONE);
        synth_blocks(10);
        synth_note_off(S, 0, 1);
        synth_note_off(S, 0, 2);
        synth_blocks(20);
        out(k ? "menv lock attack" : "menv lock target");
    }
    for (k = 0; k < 3; k++) {                     /* a mono restart, a legato tie, a note let go mid-decay */
        menv_sound(EG_PM);
        menv_set(0, TP_CUT, 10, 70, 30, 80, 110, 0);
        menv_set(1, TP_E1, 30, 60, 20, 80, 100, 0);
        par[0][TP_VMODE] = k == 0 ? VM_MONO : k == 1 ? VM_LEGATO : VM_POLY;
        synth_init(S, par);
        synth_tempo(S, 120.0f);
        hash_init();
        synth_note_on(S, 0, 48, 100, 0, 1);
        synth_blocks(k == 2 ? 6 : 30);
        if (k == 2) {                             /* (poly: the key let go while the envelopes are still falling) */
            synth_note_off(S, 0, 1);
            synth_blocks(30);
        } else {
            synth_note_on(S, 0, 55, 90, 0, 2);
            synth_blocks(30);
            synth_note_off(S, 0, 1);
            synth_note_off(S, 0, 2);
            synth_blocks(30);
        }
        out(k == 0 ? "menv mono" : k == 1 ? "menv legato" : "menv release");
    }
    /* dsp-quick's held notes per target class (spec §12): the gains' rows (pulse's E4, hybrid's X3), an AMOUNT and a target
     * changed while the level sits in sustain (the quick path's bump: me_prepare) */
    menv_sound(EG_PULSE);
    par[0][TP_E4] = 90;
    menv_set(0, TP_E4, 10, 60, 40, 80, 120, 1);
    synth_case("menv pulse spread");
    menv_sound(EG_HYBRID);
    menv_set(0, TP_X3, 10, 60, 40, 80, 120, 1);
    synth_case("menv hybrid width");
    for (k = 0; k < 2; k++) {
        menv_sound(EG_PM);
        menv_set(0, TP_CUT, 0, 30, 64, 80, 110, 0);
        synth_init(S, par);
        synth_tempo(S, 120.0f);
        hash_init();
        synth_note_on(S, 0, 48, 100, 0, 1);
        synth_note_on(S, 0, 55, 90, 0, 2);
        synth_blocks(40);                         /* (settled in sustain) */
        if (k == 0)
            synth_lock(S, 0, TP_ME(0, ME_AMT), 127);
        else
            par[0][TP_ME(0, ME_TGT)] = (uint8_t)(menv_ix(TP_RES));
        synth_blocks(20);
        if (k == 0)
            synth_lock(S, 0, TP_ME(0, ME_AMT), LOCK_NONE);
        synth_blocks(10);
        synth_note_off(S, 0, 1);
        synth_note_off(S, 0, 2);
        synth_blocks(20);
        out(k ? "menv lock target sustain" : "menv lock amount");
    }
    /* locks set and let go while an envelope runs on another target: a voice's kept overlay (O4) must take the track's
     * lock at once, and its release too (Review Focus 4): the low cut's (past the lock table, lock2) and the octave's (read
     * every chunk, in no cq_sig) */
    menv_sound(EG_PM);
    menv_set(0, TP_CUT, 10, 90, 40, 80, 100, 1);
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    hash_init();
    synth_note_on(S, 0, 48, 100, 0, 1);
    synth_note_on(S, 0, 55, 90, 0, 2);
    synth_blocks(20);
    synth_lock(S, 0, TP_OCT, 3);
    synth_blocks(20);
    synth_lock(S, 0, TP_HPF, 110);
    synth_blocks(10);
    synth_lock(S, 0, TP_OCT, 1);
    synth_blocks(10);
    synth_lock(S, 0, TP_OCT, LOCK_NONE);
    synth_blocks(10);
    synth_lock(S, 0, TP_HPF, LOCK_NONE);
    synth_blocks(20);
    synth_note_off(S, 0, 1);
    synth_note_off(S, 0, 2);
    synth_blocks(20);
    out("menv locks beside");
    /* the optimisations' case (spec 8, O1-O3): four held notes, env 1 on the cutoff, a slow decay: most chunks write the
     * byte the chunk before wrote, and the tail of the decay writes the track's own */
    menv_sound(EG_HYBRID);
    menv_set(0, TP_CUT, 10, 120, 30, 80, 100, 0);
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    hash_init();
    for (k = 0; k < 4; k++)
        synth_note_on(S, 0, 48 + 4 * k, 100, 0, 1 + k);
    synth_blocks(80);
    for (k = 0; k < 4; k++)
        synth_note_off(S, 0, 1 + k);
    synth_blocks(30);
    out("menv slow");
}

/* ---- the shared voice path (2026-11-18): the cases its savings must keep to the bit
 * (docs/superpowers/plans/2026-11-18-shared-voice-path.md): sixteen voices fresh in one block, a stereo chord,
 * sends on, a steal, a pan settling. Each 4 s. ---- */
#define VP_BLOCKS (4 * 44100 / N)
static void (*vp_tweak)(uint8_t *p);              /* a host-only patch on the preset (the pulse pad's), or none */
static void vp_sound(int trk, const char *nm)
{
    int k = preset_by_name(nm);
    if (k < 0) {
        fprintf(stderr, "dsp_hash: the voice path's preset \"%s\" is gone\n", nm);
        exit(2);
    }
    memcpy(par[trk], PRESETS[k].par, NTP_SOUND);
    if (vp_tweak)
        vp_tweak(par[trk]);
}
/* the pulse pad (docs/superpowers/plans/2026-11-18-pulse-pad.md): reed at unison 7, detune 48 (mono) */
static void pad7(uint8_t *p)
{
    p[TP_E2] = 48;
    p[TP_E3] = 6;
}
/* the pulse pad spread (Task 3, as the owner's blind round settled it): pad7 with each voice at its slot's place */
static void pad_spread(uint8_t *p)
{
    pad7(p);
    p[TP_E4] = 100;
}
/* the X page (Task 4): a minor stab from one key (osc 2 +3, osc 3 +7) and a ring (osc 2 +7, ring 127) */
static void pad_stab(uint8_t *p)
{
    p[TP_X1] = 28;
    p[TP_X2] = 32;
}
static void pad_ring(uint8_t *p)
{
    p[TP_X1] = 32;
    p[TP_X3] = 127;
}
/* the ring with osc 3 (+7) after it, a pass of its own there */
static void pad_ring3(uint8_t *p)
{
    pad_ring(p);
    p[TP_X2] = 32;
}
/* saw and noise (Task 5): a supersaw (unison 7, spread 100, saw 127) and a pad with osc 3 as noise */
static void pad_supersaw(uint8_t *p)
{
    pad7(p);
    p[TP_E4] = 100;
    p[TP_X4] = 127;
}
static void pad_noise(uint8_t *p)
{
    pad7(p);
    p[TP_X2] = 50;
}
static void vp_begin(void)
{
    int t;
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_HYBRID);
}
static void vp_run(const char *name, int nb_held, uint32_t ntag)
{
    uint32_t tag;
    int t;
    synth_blocks(nb_held);
    for (tag = 1; tag <= ntag; tag++)
        for (t = 0; t < NTRK; t++)
            synth_note_off(S, t, tag);
    synth_blocks(VP_BLOCKS - nb_held);
    out(name);
}
static void vp_chord16(const char *name, const char *sound)
{
    static const uint8_t KEYS[4][4] = {{48, 52, 55, 59}, {50, 53, 57, 60}, {62, 65, 69, 72}, {64, 67, 71, 74}};
    int t, j;
    vp_begin();
    for (t = 0; t < 4; t++)
        vp_sound(t, sound);
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    hash_init();
    for (t = 0; t < 4; t++)                       /* all sixteen before the first render: fresh in one block */
        for (j = 0; j < 4; j++)
            synth_note_on(S, t, KEYS[t][j], 100, 0, (uint32_t)(1 + t * 4 + j));
    synth_blocks(VP_BLOCKS / 2);
    for (t = 0; t < 4; t++)
        for (j = 0; j < 4; j++)
            synth_note_off(S, t, (uint32_t)(1 + t * 4 + j));
    synth_blocks(VP_BLOCKS - VP_BLOCKS / 2);
    out(name);
}
static void vp_restrike16(const char *name, const char *sound)
{   /* (measure_load's --only sixteen) the sixteen re-struck at every bar with the pool full: each new note steals */
    static const uint8_t KEYS[4][4] = {{48, 52, 55, 59}, {50, 53, 57, 60}, {62, 65, 69, 72}, {64, 67, 71, 74}};
    int t, j, bar;
    uint32_t tag = 1;
    vp_begin();
    for (t = 0; t < 4; t++)
        vp_sound(t, sound);
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    hash_init();
    for (bar = 0; bar < 4; bar++) {
        for (t = 0; t < 4; t++)
            for (j = 0; j < 4; j++) {
                if (bar)
                    synth_note_off(S, t, tag - 16u);
                synth_note_on(S, t, KEYS[t][j], 100, 0, tag++);
            }
        synth_blocks(VP_BLOCKS / 4);
    }
    out(name);
}
static void vp_cases(void)
{
    vp_chord16("vp pm chord16", "e-piano");
    vp_chord16("vp pulse chord16", "reed");
    vp_tweak = pad7;
    vp_chord16("vp pad7 chord16", "reed");
    vp_restrike16("vp pad7 restrike16", "reed");
    {
        vp_tweak = pad_spread;
        vp_chord16("vp pad spread", "reed");
        vp_tweak = pad_stab;
        vp_chord16("vp pad chord stab", "reed");
        vp_tweak = pad_ring;
        vp_chord16("vp pad ring", "reed");
        vp_tweak = pad_supersaw;
        vp_chord16("vp pad supersaw", "reed");
        vp_tweak = pad_noise;
        vp_chord16("vp pad noise", "reed");
        vp_tweak = pad_ring3;
        vp_chord16("vp pad ring osc 3", "reed");
    }
    vp_tweak = 0;
    vp_restrike16("vp pm restrike16", "e-piano");

    vp_begin();                                   /* a stereo chord */
    vp_sound(0, "grand");
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    hash_init();
    synth_note_on(S, 0, 48, 100, 0, 1);
    synth_note_on(S, 0, 55, 90, 0, 2);
    synth_note_on(S, 0, 64, 110, 0, 3);
    synth_note_on(S, 0, 67, 80, 0, 4);
    vp_run("vp hybrid chord", VP_BLOCKS / 2, 4);

    vp_begin();                                   /* sends on */
    vp_sound(0, "e-piano");
    par[0][TP_SEND1] = 64;
    par[0][TP_SEND2] = 32;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    hash_init();
    synth_note_on(S, 0, 48, 100, 0, 1);
    synth_note_on(S, 0, 55, 90, 0, 2);
    synth_note_on(S, 0, 64, 110, 0, 3);
    vp_run("vp sends", VP_BLOCKS / 2, 3);

    vp_begin();                                   /* a steal: two voices, a third and a fourth note */
    vp_sound(0, "e-piano");
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    synth_limit(S, 2);
    hash_init();
    synth_note_on(S, 0, 48, 100, 0, 1);
    synth_note_on(S, 0, 55, 90, 0, 2);
    synth_blocks(20);
    synth_note_on(S, 0, 60, 110, 0, 3);
    synth_blocks(40);
    synth_note_on(S, 0, 64, 100, 0, 4);
    vp_run("vp steal", VP_BLOCKS / 2, 4);

    vp_begin();                                   /* a pan settling: the gain ramps' approach, held */
    vp_sound(0, "e-piano");
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    hash_init();
    synth_note_on(S, 0, 60, 100, 0, 1);
    synth_blocks(VP_BLOCKS / 4);
    synth_lock(S, 0, TP_PAN, 30);
    vp_run("vp settle", VP_BLOCKS * 3 / 4, 1);
}

/* ---- the drumline ---- */
static uint8_t dpar[NTP];
static uint8_t dbuf[DRUMLINE_BYTES] __attribute__((aligned(8)));
static drumline_t *dl = (drumline_t *)dbuf;

static float KK[64];
static void drum_blocks(int nb, int feed)             /* feed: the kicks' feed is given, and it is what is hashed */
{
    int b;
    for (b = 0; b < nb; b++) {
        memset(L, 0, sizeof L); memset(R, 0, sizeof R); memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
        memset(KK, 0, sizeof KK);
        drumline_render(dl, L, R, S1, S2, feed ? KK : 0, 64);
        if (feed)
            hash_buf(KK, 64);
        else {
            hash_buf(L, 64); hash_buf(R, 64); hash_buf(S1, 64); hash_buf(S2, 64);
        }
    }
}
/* model m on key 0, filter f (NDF: the dynamic one); fa, fd the key's filter envelope (attack, decay: -1 left as it is),
 * ad the amp's decay (-1 left as it is) */
static void drum_case_fe(int m, int f, int feed, const char *name, int fa, int fd, int ad)
{
    int s, k;
    memset(dpar, 0, sizeof dpar);
    for (s = 0; s < DL_NSOUND; s++)
        for (k = 0; k < DP_N; k++)
            dpar[TP_DRUM(s, k)] = DL_DEFAULT_KIT[s][k];
    dfe_defaults(dpar);
    dpar[TP_R] = 64; dpar[TP_S] = 20;
    for (s = 0; s < DL_NSOUND; s++) {         /* (the keys' own sends) */
        dpar[TP_DRUM(s, DP_SEND1)] = 64;
        dpar[TP_DRUM(s, DP_SEND2)] = 32;
    }
    dpar[TP_DRUM(0, DP_MODEL)] = (uint8_t)m;
    for (k = 0; k < 4; k++)
        dpar[TP_DRUM(0, DP_K1 + k)] = DM_DEFAULT[m][k];
    if (f < NDF) {
        dpar[TP_DRUM(0, DP_FTYPE)] = (uint8_t)f;
        dpar[TP_DRUM(0, DP_CUT)] = 60; dpar[TP_DRUM(0, DP_RES)] = 80;
        dpar[TP_DRUM(0, DP_FENV)] = 90; dpar[TP_DRUM(0, DP_DRIVE)] = 70;
        dpar[TP_DRUM(0, DP_ATTACK)] = 10; dpar[TP_DRUM(0, DP_DECAY)] = 60;
    }
    if (fa >= 0)
        dpar[TP_DFE(0, DFE_A)] = (uint8_t)fa;
    if (fd >= 0)
        dpar[TP_DFE(0, DFE_D)] = (uint8_t)fd;
    if (ad >= 0)
        dpar[TP_DRUM(0, DP_DECAY)] = (uint8_t)ad;
    drumline_init(dl, dpar);
    if (f == NDF)
        drumline_filter(dl, FT_DYNAMIC, 40, 80, 70, 100);
    hash_init();
    drumline_hit(dl, 0, 120, 0, 0, 0);
    drum_blocks(40, feed);
    drumline_hit(dl, 0, 70, 5, 1, 0);
    drumline_hit(dl, 1, 100, 0, 0, 0);
    drumline_hit(dl, 2, 90, 0, 0, 1);
    drum_blocks(80, feed);
    out(name);
}
static void drum_case(int m, int f, int feed, const char *name)
{
    drum_case_fe(m, f, feed, name, -1, -1, -1);
}
static void drum_cases(void)
{
    int m, f;
    char name[64];
    for (m = 0; m < NDM; m++)
        for (f = 0; f < NDF + 1; f++) {
            if (!dm_ok(m))                            /* (10, the sample model: a hole, no model to hash) */
                continue;
            snprintf(name, sizeof name, "drum %s %d", DM_NAME[m], f);
            drum_case(m, f, 0, name);
        }
    drum_case(DM_KICK, 0, 1, "drum kick feed");       /* (landing 8: the same kit as "drum kick 0", the feed hashed) */
    {   /* the key's own filter envelope (landing 2): the snare, each type, a decay, an attack, both; then the amp's decay
         * off, the filter alone moving */
        static const int FT[3] = {DF_LP, DF_HP, DF_BP};
        static const char *const FN[3] = {"lp", "hp", "bp"};
        int i;
        for (i = 0; i < 3; i++) {
            snprintf(name, sizeof name, "drum fenv %s decay", FN[i]);
            drum_case_fe(DM_SNARE, FT[i], 0, name, -1, 50, -1);
            snprintf(name, sizeof name, "drum fenv %s attack", FN[i]);
            drum_case_fe(DM_SNARE, FT[i], 0, name, 60, -1, -1);
            snprintf(name, sizeof name, "drum fenv %s both", FN[i]);
            drum_case_fe(DM_SNARE, FT[i], 0, name, 30, 70, -1);
        }
        drum_case_fe(DM_SNARE, DF_LP, 0, "drum fenv amp off", -1, 70, 127);
    }
}

/* a kit's sends through its dynamic filter (LOOM fdfddc0, 2026-12-18): the default kit, keys 0..3 hit then 4..6, the
 * pair and both sends hashed, the filter's stages one at a time; keys 0 and 1 send (64 / 32), the rest none unless all
 * (snd 2: every key; 0: none -- that case's pair is the parent's render: the sends' gate and the pair's loops) */
static void drum_sends_case(const char *name, int snd, int locut, int comp, int drive, int hicut)
{
    int s, k;
    memset(dpar, 0, sizeof dpar);
    for (s = 0; s < DL_NSOUND; s++)
        for (k = 0; k < DP_N; k++)
            dpar[TP_DRUM(s, k)] = DL_DEFAULT_KIT[s][k];
    dfe_defaults(dpar);
    dpar[TP_R] = 64;
    for (s = 0; s < DL_NSOUND; s++) {
        const int on = snd == 2 || (snd == 1 && s < 2);
        dpar[TP_DRUM(s, DP_SEND1)] = (uint8_t)(on ? 64 : 0);
        dpar[TP_DRUM(s, DP_SEND2)] = (uint8_t)(on ? 32 : 0);
    }
    drumline_init(dl, dpar);
    drumline_filter(dl, FT_DYNAMIC, locut, comp, drive, hicut);
    hash_init();
    for (s = 0; s < 4; s++)
        drumline_hit(dl, s, 110 - 5 * s, 0, 0, 0);
    drum_blocks(60, 0);
    for (s = 4; s < 7; s++)
        drumline_hit(dl, s, 100, 0, 0, 0);
    drum_blocks(100, 0);
    out(name);
}
static void drum_sends_cases(void)
{
    drum_sends_case("drum sends dynf low cut", 1, 90, 0, 0, 127);
    drum_sends_case("drum sends dynf hi cut", 1, 0, 0, 0, 40);
    drum_sends_case("drum sends dynf comp", 1, 0, 110, 0, 127);
    drum_sends_case("drum sends dynf drive", 1, 0, 0, 100, 127);
    drum_sends_case("drum sends dynf all", 2, 40, 80, 70, 100);
    drum_sends_case("drum sends dynf none", 0, 40, 80, 70, 100);
}

/* the start's coverage (the drum hits' set-up, its x models' skipped work: the generic decay, length 64's scale, the
 * pitch an x clap or noise does not read): each x model, and clang, sophie, the kick and the snare as controls, with
 * its second page at its defaults, through the kit's length at 0, 63, 64, 65 and 127, with random off, the kit's
 * (TP_S) and the key's own (DP_RANDOM); hits: a first, the same key again at another pitch with both flags (a
 * randomised retrigger reveals a draw the first hit hides), a second key choking the first's group; the short flag
 * alone at each length, then long alone. Then each model in loop mode, held, so its restarts run start from the
 * render (lag off) */
static void drum_cov_kit(int m, int len, int rk, int rt, int mode)
{
    int s, k;
    memset(dpar, 0, sizeof dpar);
    for (s = 0; s < DL_NSOUND; s++)
        for (k = 0; k < DP_N; k++)
            dpar[TP_DRUM(s, k)] = DL_DEFAULT_KIT[s][k];
    dfe_defaults(dpar);
    dpar[TP_R] = (uint8_t)len; dpar[TP_S] = (uint8_t)rt;
    for (s = 0; s < 2; s++) {                 /* keys 0 and 1: the model, its knobs, both pages */
        dpar[TP_DRUM(s, DP_MODEL)] = (uint8_t)m;
        for (k = 0; k < 4; k++) {
            const int kv = DM_DEFAULT[m][k] + 9 * s;
            dpar[TP_DRUM(s, DP_K1 + k)] = (uint8_t)(kv > 127 ? 127 : kv);
            dpar[TP_DRUMX(s, k)] = DM_DEFAULT2[m][k];
        }
        dpar[TP_DRUM(s, DP_RANDOM)] = (uint8_t)rk;
        dpar[TP_DRUM(s, DP_MODE)] = (uint8_t)mode;
        dpar[TP_DRUM(s, DP_SEND1)] = 64;
        dpar[TP_DRUM(s, DP_SEND2)] = 32;
    }
    drumline_init(dl, dpar);
}
static void drum_cov_cases(void)
{
    static const int M[] = {DM_XKICK, DM_XSNARE, DM_XHAT, DM_XCLAP, DM_XTOM, DM_XRIM, DM_XFM, DM_XNOISE, DM_CLANG,
                            DM_SOPHIE, DM_KICK, DM_SNARE};
    static const int LEN[] = {0, 63, 64, 65, 127};
    static const int RK[3] = {0, 0, 40}, RT[3] = {0, 30, 0};
    static const char *const RN[3] = {"off", "kit", "key"};
    char name[80];
    int i, j, r;
    for (i = 0; i < (int)(sizeof M / sizeof M[0]); i++) {
        for (j = 0; j < (int)(sizeof LEN / sizeof LEN[0]); j++)
            for (r = 0; r < 3; r++) {
                drum_cov_kit(M[i], LEN[j], RK[r], RT[r], PM_CHOKE1);
                hash_init();
                drumline_hit(dl, 0, 120, 0, 0, 0);
                drum_blocks(20, 0);
                drumline_hit(dl, 0, 90, -7, 1, 1);    /* (the same key again: another pitch, both flags) */
                drum_blocks(20, 0);
                drumline_hit(dl, 1, 100, 3, 0, 1);    /* (key 1, the same choke group: key 0 goes) */
                drum_blocks(40, 0);
                snprintf(name, sizeof name, "drum cov %s len %d random %s", DM_NAME[M[i]], LEN[j], RN[r]);
                out(name);
            }
        for (j = 0; j < (int)(sizeof LEN / sizeof LEN[0]); j++) {   /* the short flag alone (its 60 ms cap over the
                                                       * length's scale), then the same key long alone */
            drum_cov_kit(M[i], LEN[j], 0, 0, PM_ONESHOT);
            hash_init();
            drumline_hit(dl, 0, 110, 0, 1, 0);
            drum_blocks(30, 0);
            drumline_hit(dl, 0, 100, 5, 0, 1);
            drum_blocks(40, 0);
            snprintf(name, sizeof name, "drum cov %s len %d short", DM_NAME[M[i]], LEN[j]);
            out(name);
        }
        drum_cov_kit(M[i], 64, 0, 30, PM_LOOP);
        hash_init();
        drumline_hit(dl, 0, 110, 2, 1, 0);            /* (short: 60 ms at most, so the loop restarts in the run) */
        drum_blocks(200, 0);                          /* (held: the loop restarts from the render) */
        drumline_release(dl, 0);
        drum_blocks(40, 0);
        snprintf(name, sizeof name, "drum cov %s loop", DM_NAME[M[i]]);
        out(name);
    }
}

/* the knob k (0..2) and extra x (k 3..6) a case lays down for ef: the catalog's defaults, but the plate at the ones its
 * cases were measured at (100 40 44, damp 72) -- the catalog's reverb is lush S's since 2026-12-18 (LOOM e1bbf4ea), and
 * these cases test the plate */
static uint8_t case_def(int ef, int k)
{
    static const uint8_t PLATE[5] = {100, 40, 44, RV_PLATE, 72};
    if (ef == EF_REVERB && k < 5)
        return PLATE[k];
    return k < 3 ? EFX[ef].def[k] : EFX[ef].xdef[k - 3];
}
static const uint8_t PLATE_X[4] = {RV_PLATE, 72, 0, 0};   /* (the plate's extras: case_def's) */
/* a kit's two slots on its pair (landing 8: synth_kit_slots, where engine.c's dl_char ran until then): the default
 * kit, its dynamic filter on, keys 1-3 hit, then the tails, the slots told from the kit's bytes (synth_kit_set) on a
 * synth's own slot as the engine does -- Insert 1 the character (amount 70, tone 40), Insert 2 the catalog's effect at
 * its defaults, mix 100. The pool is handed in over a static buffer, the slot placed and the clear stepped to the end
 * before the first block, as the engine's load does */
static void kit_case(const char *name, int type, int mix, int ef2, int mode2)
{
    uint8_t kpar[NTP] = {0};
    efx_slot_t *by[EP_TRK0 + 2 * NTRK] = {0};
    int s, k, b;
    memset(dpar, 0, sizeof dpar);
    for (s = 0; s < DL_NSOUND; s++)
        for (k = 0; k < DP_N; k++)
            dpar[TP_DRUM(s, k)] = DL_DEFAULT_KIT[s][k];
    dfe_defaults(dpar);
    dpar[TP_R] = 64; dpar[TP_S] = 20;
    for (s = 0; s < DL_NSOUND; s++) {
        dpar[TP_DRUM(s, DP_SEND1)] = 64;
        dpar[TP_DRUM(s, DP_SEND2)] = 32;
    }
    kpar[TP_CTYPE] = (uint8_t)type; kpar[TP_CAMT] = 70; kpar[TP_CTONE] = 40; kpar[TP_CMIX] = (uint8_t)mix;
    if (type > EF_SAMPLER) {                      /* (Insert 1 a catalog effect, landing 3 of 90: its third knob and
                                                  * extras at their defaults) */
        kpar[TP_S1K3] = case_def(type, 2);
        for (k = 0; k < 4; k++)
            kpar[TP_S1X1 + k] = case_def(type, 3 + k);
    }
    if (ef2 != EF_OFF) {
        kpar[TP_I2EF] = (uint8_t)ef2;
        kpar[TP_I2MODE] = (uint8_t)mode2;
        for (k = 0; k < 3; k++)
            kpar[TP_I2K1 + k] = case_def(ef2, k);
        for (k = 0; k < 4; k++)
            kpar[TP_I2X1 + k] = case_def(ef2, 3 + k);
        kpar[TP_I2MIX] = 100;
    }
    synth_init(S, par);
    efx_pool_set(ins_pool, 66);
    synth_kit_set(S, 0, kpar, kpar);
    by[EP_TRACK(0, 0)] = synth_slot(S, 0, 0);
    by[EP_TRACK(0, 1)] = synth_slot(S, 0, 1);
    efx_place(by, EP_TRK0 + 2 * NTRK);
    while (efx_clear_step() > 0)
        ;
    drumline_init(dl, dpar);
    drumline_filter(dl, FT_DYNAMIC, 40, 80, 70, 100);
    hash_init();
    for (b = 0; b < 120; b++) {
        if (b == 0)
            drumline_hit(dl, 0, 120, 0, 0, 0);
        if (b == 40) {
            drumline_hit(dl, 0, 70, 5, 1, 0);
            drumline_hit(dl, 1, 100, 0, 0, 0);
            drumline_hit(dl, 2, 90, 0, 0, 1);
        }
        memset(L, 0, sizeof L); memset(R, 0, sizeof R); memset(S1, 0, sizeof S1); memset(S2, 0, sizeof S2);
        drumline_render(dl, L, R, S1, S2, 0, 64);
        synth_kit_set(S, 0, kpar, kpar);                /* (once a stretch, as the engine tells it) */
        synth_kit_slots(S, 0, L, R, 0, 64);
        hash_buf(L, 64); hash_buf(R, 64);
    }
    out(name);
}
static void kit_cases(void)
{
    static const int mixes[2] = {64, 127};
    char name[64];
    int t, m;
    for (t = 1; t < NCT; t++)
        for (m = 0; m < 2; m++) {
            snprintf(name, sizeof name, "kit %s %d", EF_NAME[t], mixes[m]);
            kit_case(name, t, mixes[m], EF_OFF, 0);
        }
    kit_case("kit off", CT_OFF, 64, EF_OFF, 0);
    kit_case("kit drive 0", CT_DRIVE, 0, EF_OFF, 0);
    kit_case("kit i2 phaser", CT_OFF, 0, EF_PHASER, 0);
    kit_case("kit i2 chorus", CT_OFF, 0, EF_CHORUS, 0);
    kit_case("kit i2 plate", CT_OFF, 0, EF_REVERB, RV_PLATE);
    kit_case("kit i2 ring", CT_OFF, 0, EF_RING, 0);
    kit_case("kit i1 delay", EF_DELAY, 100, EF_OFF, 0);
}

/* ---- the effects and the master ---- */
static int16_t dly_l[FX_DLY_LEN], dly_r[FX_DLY_LEN], rv[FX_RV_LEN];
static uint8_t fxb[FXSLOT_BYTES] __attribute__((aligned(8)));
static uint8_t msb[MASTER_BYTES] __attribute__((aligned(8)));
static fxslot_t *fx = (fxslot_t *)fxb;
static master_t *ms = (master_t *)msb;
static float in[N], P1[N], P2[N], M1[N], M2[N];

static void fx_cases(void)
{
    int t, b, i, v;
    char name[64];
    static const uint8_t mid[4] = {64, 64, 64, 64}, hi[4] = {120, 110, 20, 100};
    for (t = 0; t < NFXPICK; t++)
        for (v = 0; v < 3; v++) {
            fx_init(fx, dly_l, dly_r, rv);
            fx_tempo(fx, 120.0f);
            fx_set(fx, t, v == 0 ? (t >= FXT_REVERB ? RV_SPU_DEFAULT : FXT_DEFAULT[t]) : v == 1 ? mid : hi);
            if (v == 2)
                fx_filter(fx, 30, 90);
            rng = 777;
            hash_init();
            for (b = 0; b < 320; b++) {                 /* (an SPU mode clears its area first) */
                for (i = 0; i < N; i++)
                    in[i] = b >= 150 && b < 170 ? 0.4f * noise() : 0.0f;
                memset(L, 0, sizeof L); memset(R, 0, sizeof R);
                fx_process(fx, in, L, R, b % 3 ? N : 100);
                hash_buf(L, N); hash_buf(R, N);
            }
            snprintf(name, sizeof name, "fx %s %d", fx_pick_name(t), v);
            out(name);
        }
    /* the same a block behind, as the engine's effects job runs a send (fx_process_lag, the lag a block: the chorus's,
     * the delay's and the plate's writes into their lines' past), the knobs turned mid-tail (the delay's time, an SPU
     * mode's or lush's size gliding) */
    for (t = 0; t < NFXPICK; t++) {
        fx_init(fx, dly_l, dly_r, rv);
        fx_tempo(fx, 120.0f);
        fx_set(fx, t, t >= FXT_REVERB ? RV_SPU_DEFAULT : FXT_DEFAULT[t]);
        rng = 778;
        hash_init();
        for (b = 0; b < 320; b++) {
            const uint32_t n = b % 3 ? N : 100;
            if (b == 175)
                fx_set_keep(fx, t, hi);
            for (i = 0; i < N; i++)
                in[i] = b >= 150 && b < 170 ? 0.4f * noise() : 0.0f;
            memset(L, 0, sizeof L); memset(R, 0, sizeof R);
            fx_process_lag(fx, in, L, R, n, (int)n);
            hash_buf(L, N); hash_buf(R, N);
        }
        snprintf(name, sizeof name, "fx %s lag", fx_pick_name(t));
        out(name);
    }
    /* the plate at knobs where a comb's tap rounds onto its line's end (block 160): it reads the line's start (fx.c
     * rv_comb), not the word past the line, the next line's first */
    fx_init(fx, dly_l, dly_r, rv);
    fx_tempo(fx, 120.0f);
    fx_set(fx, FXT_REVERB, (const uint8_t[4]){8, 12, 60, 40});
    rng = 778;
    hash_init();
    for (b = 0; b < 164; b++) {
        for (i = 0; i < N; i++)
            in[i] = 0.4f * noise();
        memset(L, 0, sizeof L); memset(R, 0, sizeof R);
        fx_process_lag(fx, in, L, R, N, N);
        hash_buf(L, N); hash_buf(R, N);
    }
    out("fx plate lag, a tap on its line's end");
}
static void master_case_step(const char *name, const int *set, int at, int p, int v)   /* at < 0: no step */
{
    int b, i;
    master_init(ms);
    for (i = 0; set[i] >= 0; i += 2)
        master_set(ms, set[i], set[i + 1]);
    rng = 99;
    hash_init();
    for (b = 0; b < 200; b++) {
        float g = b < 100 ? 0.5f : b < 150 ? 1.5f : 0.05f;      /* quiet, loud (the limiter), soft */
        if (b == at)
            master_set(ms, p, v);
        for (i = 0; i < N; i++) {
            P1[i] = g * noise(); P2[i] = g * noise();
            M1[i] = g * fm_sin_turns((float)(b * N + i) * (110.0f / 44100.0f)); M2[i] = g * noise();
        }
        memset(L, 0, sizeof L); memset(R, 0, sizeof R);    /* (a short block leaves the rest: not the last case's) */
        master_process(ms, P1, P2, M1, M2, L, R, b % 5 ? N : 77);
        hash_buf(L, N); hash_buf(R, N);
    }
    out(name);
}
static void master_case(const char *name, const int *set)
{
    master_case_step(name, set, -1, 0, 0);
}
static void master_cases(void)
{
    static const int off[] = {-1};
    static const int full[] = {MS_EQ_LO, 100, MS_EQ_MID, 20, MS_EQ_HI, 90, MS_COMP, 127,
                               MS_PERC, 80, MS_MEL, 120, MS_LEVEL, 110, -1};
    static const int eq[] = {MS_EQ_LO, 80, MS_COMP, 80, -1};
    static const int lev[] = {MS_PERC, 30, MS_MEL, 127, MS_LEVEL, 127, MS_COMP, 40, -1};
    master_case("master off", off);
    master_case("master eq comp levels 127", full);
    master_case("master eq comp", eq);
    master_case("master levels comp", lev);
    {   /* CLIP (landing 5a, LOOM 2597a49 .. f956e9e): the drive at 64 and 127 on the quiet, loud and soft stretches, and
         * a turn from 0 to 127 at block 60 (the glide) */
        static const int p0[] = {MS_CLIP, 0, -1},   /* (set to 0: no sentinel, so the step at 60 glides) */
                         p64[] = {MS_CLIP, 64, -1}, p127[] = {MS_CLIP, 127, -1};
        master_case("master push 64", p64);
        master_case("master push 127", p127);
        master_case_step("master push stepped", p0, 60, MS_CLIP, 127);
    }
}
/* master filter <row> (landing 5b, spec 5.7): the master's three DJ filters (LOOM b41d5db, fdfddc0, ae0f33d) through the engine's calls: the plan
 * a block (master_filters_block), the groups' filters (master_group_filter: the drums' on P, the melodic's on M, with their
 * two sends S1, S2 or none) and master_process (the mix's filter inside it, the two passes). dk, mk, xk the drums', melodic and
 * mix knobs, res the resonance; sends: 0 none, 1 loud, 2 quiet (silent but for ten blocks); sweep: the knobs run across the
 * centre mid-case (the fade out, the new side in). The digest is the master's output and the sends after the filters */
static float S1[N], S2[N];
static void master_filter_case(const char *name, int dk, int mk, int xk, int res, int sends, int sweep)
{
    int b, i;
    master_init(ms);
    master_set(ms, MS_DFILT, dk);
    master_set(ms, MS_MELF, mk);
    master_set(ms, MS_MFILT, xk);
    master_set(ms, MS_FRES, res);
    rng = 99;
    hash_init();
    for (b = 0; b < 200; b++) {
        const float g = b < 100 ? 0.5f : b < 150 ? 1.5f : 0.05f;
        const uint32_t n = b % 5 ? N : 77;
        if (sweep) {
            master_set(ms, MS_DFILT, 20 + b * 90 / 200);
            master_set(ms, MS_MELF, 110 - b * 90 / 200);
            master_set(ms, MS_MFILT, b < 100 ? 20 + b * 90 / 100 : 110 - (b - 100) * 90 / 100);
        }
        for (i = 0; i < N; i++) {
            P1[i] = g * noise(); P2[i] = g * noise();
            M1[i] = g * fm_sin_turns((float)(b * N + i) * (110.0f / 44100.0f)); M2[i] = g * noise();
            S1[i] = sends == 1 || (sends == 2 && b >= 100 && b < 110) ? g * noise() : 0.0f;
            S2[i] = sends == 1 || (sends == 2 && b >= 100 && b < 110) ? g * noise() : 0.0f;
        }
        memset(L, 0, sizeof L); memset(R, 0, sizeof R);
        master_filters_block(ms, n);
        master_group_filter(ms, MF_DRUMS, P1, P2, sends ? S1 : 0, sends ? S2 : 0, n);
        master_group_filter(ms, MF_MEL, M1, M2, sends ? S1 : 0, sends ? S2 : 0, n);
        master_process(ms, P1, P2, M1, M2, L, R, n);
        hash_buf(L, N); hash_buf(R, N);
        if (sends) {
            hash_buf(S1, N); hash_buf(S2, N);
        }
    }
    out(name);
}
static void master_filter_cases(void)
{
    master_filter_case("master filter mix lp 40", 64, 64, 40, 0, 0, 0);
    master_filter_case("master filter mix hp 90 res 100", 64, 64, 90, 100, 0, 0);
    master_filter_case("master filter drums lp 40 sends", 40, 64, 64, 0, 1, 0);
    master_filter_case("master filter melodic hp 90 quiet sends", 64, 90, 64, 0, 2, 0);
    master_filter_case("master filter sweep", 64, 64, 64, 64, 0, 1);
}
/* master fx <row> N (landing 5a, spec 2.5): the master's slot holding a catalog effect at its default knobs and the mix N
 * (the chorus: its own mix, 100), through master_process with the slot bound (master_slot) and a block of the pool --
 * the runner's stage on the master's pair, tape's wow among it. The input is master_case's; the digest is the master's
 * output. The pool is the engine's work here: the slot's claim and the clear before the first block */
static uint8_t mfx_slb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
static int mfx_mode;                              /* (a case's reverb mode, 0 the plate; set around the call) */
static void master_fx_case(const char *name, int ef, int mix, const uint8_t *xt)
{                                                 /* xt: the effect's extras (landing 6), given before the claim, and the
                                                   * song's place fed from the frames rendered; 0: none, no feed */
    efx_slot_t *const sl = (efx_slot_t *)(void *)mfx_slb;
    uint8_t knob[4];
    uint32_t f = 0;
    int b, i;
    for (i = 0; i < 3; i++)
        knob[i] = ef == EF_REVERB && mfx_mode ? EFX[ef].def[i] : case_def(ef, i);
    knob[3] = (uint8_t)mix;
    memset(mfx_slb, 0, sizeof mfx_slb);
    efx_pool_set(ins_pool, 66);
    efx_pool_reset();
    efx_slot_set(sl, ef, mfx_mode, knob);
    if (xt)
        efx_slot_extras(sl, xt);
    else if (ef == EF_REVERB)
        efx_slot_extras(sl, PLATE_X);
    efx_slot_pair(sl, 1);
    efx_slot_alloc(sl, EFXP_MASTER);
    while (efx_clear_step() > 0)
        ;
    master_init(ms);
    master_slot(ms, sl);
    rng = 99;
    hash_init();
    for (b = 0; b < 200; b++) {
        float g = b < 100 ? 0.5f : b < 150 ? 1.5f : 0.05f;
        for (i = 0; i < N; i++) {
            P1[i] = g * noise(); P2[i] = g * noise();
            M1[i] = g * fm_sin_turns((float)(b * N + i) * (110.0f / 44100.0f)); M2[i] = g * noise();
        }
        memset(L, 0, sizeof L); memset(R, 0, sizeof R);
        if (xt)                                   /* (every fifth block 77 frames: the count, not b * N) */
            song_feed(f);
        master_process(ms, P1, P2, M1, M2, L, R, b % 5 ? N : 77);
        f += b % 5 ? N : 77;
        hash_buf(L, N); hash_buf(R, N);
    }
    out(name);
    master_slot(ms, 0);
    efx_pool_set(0, 0);
}
/* a send's effect ("send tape 64", Q3: tape's wow too; "send plate" is the plate through it): FX 1's slot holding
 * any effect at its defaults and mix 64, a send's place, through efx_send_run_lag with its pool block (the wow's), a
 * mono send in as the engine hands it, a block behind */
static void send_tape_case(const char *name, int ef, int mix)
{
    efx_slot_t *const sl = (efx_slot_t *)(void *)mfx_slb;
    uint8_t knob[4];
    int b, i;
    for (i = 0; i < 3; i++)
        knob[i] = case_def(ef, i);
    knob[3] = (uint8_t)mix;
    memset(mfx_slb, 0, sizeof mfx_slb);
    efx_pool_set(ins_pool, 66);
    efx_pool_reset();
    efx_slot_set(sl, ef, 0, knob);
    if (ef == EF_REVERB)
        efx_slot_extras(sl, PLATE_X);
    efx_slot_alloc(sl, EFXP_SEND);
    while (efx_clear_step() > 0)
        ;
    rng = 99;
    hash_init();
    for (b = 0; b < 200; b++) {
        float g = b < 100 ? 0.5f : b < 150 ? 1.5f : 0.05f;
        for (i = 0; i < N; i++)
            in[i] = g * noise();
        memset(L, 0, sizeof L); memset(R, 0, sizeof R);
        efx_send_run_lag(sl, in, L, R, N);
        hash_buf(L, N); hash_buf(R, N);
    }
    out(name);
    efx_pool_set(0, 0);
}
static void master_fx_cases(void)
{
    master_fx_case("master fx tape 64", EF_TAPE, 64, 0);
    master_fx_case("master fx tape 64 mix 127", EF_TAPE, 127, 0);
    master_fx_case("master fx sampler 64", EF_SAMPLER, 64, 0);
    master_fx_case("master fx chorus", EF_CHORUS, 100, 0);
    send_tape_case("send tape 64", EF_TAPE, 64);
    master_fx_case("master fx plate", EF_REVERB, 64, 0);   /* (mode 0, the plate: its line from the pool, as Master FX) */
    send_tape_case("send plate", EF_REVERB, 64);        /* (the same through a send's door, a block behind) */
    master_fx_case("master fx gate 60", EF_GATE, 60, EFX[EF_GATE].xdef);   /* (landing 6: its defaults, the place fed) */
    master_fx_case("master fx jet 60", EF_PHASER, 60, (const uint8_t[4]){80, 1, 2, 0});   /* (landing 6: jet, 2 bars
                                                  * from the place fed) */
    /* (spec 2026-12-18: the delay's WOBBLE and SMEAR, each and both, their room asked at the claim; shimmer and lush S
     * on a pool run, their masked rings the run's) */
    master_fx_case("master fx delay wobble 96", EF_DELAY, 64, (const uint8_t[4]){64, 127, 96, 0});
    master_fx_case("master fx delay smear 96", EF_DELAY, 64, (const uint8_t[4]){64, 127, 0, 96});
    master_fx_case("master fx delay wobble smear 64 width 40", EF_DELAY, 64, (const uint8_t[4]){70, 40, 64, 64});
    mfx_mode = RV_SHIMMER;
    master_fx_case("master fx shimmer", EF_REVERB, 64, (const uint8_t[4]){RV_SHIMMER, 100, 0, 0});
    mfx_mode = RV_LUSH_S;
    master_fx_case("master fx lush S", EF_REVERB, 64, (const uint8_t[4]){RV_LUSH_S, 48, 0, 0});
    mfx_mode = 0;
}

/* ---- h1's knobs locked note by note (2026-12-09, KOI's note starts): a lock is the track's, so every voice still
 * ringing glides to it (E_GLIDE, ~28 chunks) and its instrument's block() makes its set-up again each chunk -- the path
 * rainy_sunday's kalimba takes at every SINK lock. Each case: notes six to fifteen blocks apart, each step's lock (or
 * the knob again) sent before its note as the sequencer sends them, some landing mid-glide, one with no note, the
 * keys let go while the others ring, then the tails. The quick path's check runs these too (dsp-quick) ---- */
typedef struct { uint8_t at; int8_t note; int16_t lk[2]; } h1_step_t;   /* lk: the two knobs' locks, -1 the knob's own */
static void h1_lock_case(const char *name, const char *preset, int pa, int pb, const h1_step_t *st, int n, int x1_at)
{
    int t, b, i = 0, on = 0;
    uint32_t tags[16];
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_HYBRID);
    memcpy(par[0], PRESETS[preset_by_name(preset)].par, NTP_SOUND);
    if (x1_at >= 0)                              /* (the LFO off: aurora's is on the cutoff, which makes the filter
                                                  * again every chunk and would hide what a make is made from) */
        par[0][TP_LTYPE] = LT_OFF;
    synth_init(S, par);
    synth_tempo(S, 80.0f);
    hash_init();
    for (b = 0; b < 150; b++) {
        for (; i < n && st[i].at == b; i++) {
            synth_lock(S, 0, pa, st[i].lk[0] < 0 ? LOCK_NONE : st[i].lk[0]);
            synth_lock(S, 0, pb, st[i].lk[1] < 0 ? LOCK_NONE : st[i].lk[1]);
            if (st[i].note > 0) {
                tags[on] = (uint32_t)(on + 1);
                synth_note_on(S, 0, st[i].note, 96 + 4 * (on & 3), 0, tags[on]);
                if (on >= 2)                         /* (the key two notes back let go: its release rings on) */
                    synth_note_off(S, 0, tags[on - 2]);
                on++;
            }
        }
        if (b == x1_at)                          /* (X1 turned under the ringing voices: the filter's h1 offset is the
                                                  * track's instrument's, and a held note keeps its own) */
            par[0][TP_X1] = H1_KOI;
        if (b == 100)
            for (t = on > 2 ? on - 2 : 0; t < on; t++)
                synth_note_off(S, 0, tags[t]);
        synth_blocks(1);
    }
    out(name);
}
static void h1_lock_cases(void)
{
    /* rainy_sunday's tune's shape: SINK moving every note, to the knob again and back, one move alone */
    static const h1_step_t SINK[] = {{0, 69, {-1, -1}}, {6, 73, {24, -1}}, {9, 69, {36, -1}}, {20, 71, {-1, -1}},
                                     {26, 74, {20, -1}}, {32, 0, {40, -1}}, {40, 78, {127, -1}}, {44, 62, {0, -1}},
                                     {58, 66, {-1, -1}}, {70, 69, {48, -1}}, {76, 73, {50, -1}}};
    /* SINK with RIPPLE (all of koi_block made again) on RAIN, whose drops read RIPPLE while the key is held */
    static const h1_step_t RAIN[] = {{0, 80, {-1, -1}}, {8, 83, {60, 90}}, {12, 0, {80, 90}}, {24, 76, {80, -1}},
                                     {30, 80, {-1, 10}}, {46, 83, {100, 127}}, {60, 0, {-1, -1}}};
    /* TIDE: GLOW (E1) is the track's cutoff and HALO (E2) its resonance, so its filter follows the glide */
    static const h1_step_t GLOW[] = {{0, 48, {-1, -1}}, {8, 55, {20, 90}}, {14, 60, {110, -1}}, {30, 52, {-1, 10}},
                                     {44, 0, {64, 64}}, {60, 57, {0, 127}}};
    /* KNOT, no filter of its own: its knobs locked as KOI's are */
    static const h1_step_t KNOT[] = {{0, 60, {-1, -1}}, {7, 64, {100, 20}}, {12, 67, {10, -1}}, {26, 72, {-1, 90}},
                                     {40, 0, {64, 0}}, {52, 62, {127, 127}}};
    h1_lock_case("h1 locks koi kalimba sink", "kalimba", TP_E4, TP_E2, SINK, (int)(sizeof SINK / sizeof SINK[0]), -1);
    h1_lock_case("h1 locks koi rain sink ripple", "koi rain", TP_E4, TP_E2, RAIN, (int)(sizeof RAIN / sizeof RAIN[0]),
                 -1);
    h1_lock_case("h1 locks tide glow halo", "aurora", TP_E1, TP_E2, GLOW, (int)(sizeof GLOW / sizeof GLOW[0]), -1);
    h1_lock_case("h1 locks knot", "pure", TP_E1, TP_E3, KNOT, (int)(sizeof KNOT / sizeof KNOT[0]), -1);
    /* X1 turned to KOI two blocks into a glide of DRIFT's (E3), GLOW locked off its default and settled, every TIDE
     * voice still gliding and its cutoff arrived: their filters, made with GLOW's offset until then, are made again
     * without it, as the track's X1 says (a voice whose knobs had settled would keep the offset it was made with,
     * which the long way would not: X1 is not in the voice's key) */
    static const h1_step_t X1[] = {{0, 48, {110, -1}}, {4, 55, {110, -1}}, {8, 0, {110, 90}}, {30, 60, {-1, 10}},
                                   {44, 0, {64, 64}}, {60, 57, {0, 127}}};
    h1_lock_case("h1 locks tide glow x1 to koi", "aurora", TP_E1, TP_E3, X1, (int)(sizeof X1 / sizeof X1[0]), 10);
}

/* rainy_sunday's keys (2026-12-16, before a round of bit-identical work on felt's tails): ep200 on track 0 with the
 * song's juno on Insert 2, G3 and F#4 -- either side of the split between the 11.025 and the 22.05 kHz tail -- held
 * ~5 s (past the quiet cut, a bend and back among it), released, the damper turned off (E4 127) 58 ms in so a damped
 * level then holds, ~3 s in all after the release */
static void felt_rates_case(void)
{
    const int k = preset_by_name("ep200");
    int t;
    if (k < 0) {
        fprintf(stderr, "dsp_hash: felt rates: no preset \"ep200\"\n");
        exit(2);
    }
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_HYBRID);
    memcpy(par[0], PRESETS[k].par, NTP_SOUND);
    ins_clean();
    par[0][TP_I2EF] = EF_JUNO;                    /* (rainy_sunday: Slot("juno", 58, 80, mix=70), k3 its default) */
    par[0][TP_I2K1] = 58, par[0][TP_I2K2] = 80, par[0][TP_I2K3] = EFX[EF_JUNO].def[2];
    for (t = 0; t < 4; t++)
        par[0][TP_I2X1 + t] = EFX[EF_JUNO].xdef[t];
    par[0][TP_I2MIX] = 70;
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    efx_pool_set(ins_pool, 66);
    hash_init();
    ins_awake = 0;
    synth_note_on(S, 0, 55, 70, 0, 1);
    synth_note_on(S, 0, 66, 80, 0, 2);
    ins_blocks(344);                              /* (2 s) */
    synth_bend(S, 0, 150);
    ins_blocks(172);
    synth_bend(S, 0, 0);
    ins_blocks(345);
    synth_note_off(S, 0, 1);
    synth_note_off(S, 0, 2);
    ins_blocks(10);                               /* (~58 ms: the damper at 64 ends both in ~0.2 s) */
    synth_lock(S, 0, TP_E4, 127);
    ins_blocks(507);
    synth_lock(S, 0, TP_E4, LOCK_NONE);
    if (!ins_awake) {
        fprintf(stderr, "dsp_hash: felt rates: Insert 2 never worked (efx_slot_awake)\n");
        exit(4);
    }
    out("felt ep200 rates juno");
    ins_clean();
}

int main(void)
{
    synth_host_tails = 0;    /* (the voices' own sound to its end; the tail pool's is tail_test.c's) */
    const char *dp = getenv("DSP_HASH_DUMP");
    if (dp && *dp) {
        char ip[512];
        snprintf(ip, sizeof ip, "%s.idx", dp);
        dump_f = fopen(dp, "wb");
        dump_i = fopen(ip, "w");
        snprintf(ip, sizeof ip, "%s.lay", dp);
        dump_l = fopen(ip, "w");
        if (!dump_f || !dump_i || !dump_l) {
            fprintf(stderr, "dsp_hash: cannot write the dump at %s\n", dp);
            return 1;
        }
    }
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    hyb_bank_hook_set(instr_find);            /* (the instruments: the region's sets, as the firmware finds them) */
    hyb_resolve_all();                         /* (as app_init: the render parses no set) */
    synth_cases();
    ins_cases();
    set_up_moved();
    set_up_locked();
    set_up_shared();
    set_up_thrown();
    vp_cases();
    drum_cases();
    drum_sends_cases();
    drum_cov_cases();
    kit_cases();
    fx_cases();
    master_cases();
    master_fx_cases();
    master_filter_cases();
    menv_cases();
    vox_cases();
    lfo_ext_cases();
    h1_lock_cases();
    felt_rates_case();
    fq_peaks_dump(getenv("LOOM_PEAKS"));        /* (the contributions' peaks by kind: tools/headroom.py) */
    if (flagged) {
        fprintf(stderr, "dsp_hash: %d case(s) flagged an integer sink\n", flagged);
        return 1;
    }
    return 0;
}
