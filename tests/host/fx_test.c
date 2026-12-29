/* SPDX-License-Identifier: MPL-2.0 */
/* hybrid-region: none -- the master's slot runs a catalog effect on a pair, no instrument set from the region; the base is res_base() (tools/lint_hybrid_region.py) */
/* The effects (dsp/fx.c) on their own: every send effect (and every reverb mode) takes an impulse and a
 * noise burst without NaN and stays bounded, at its defaults and at mid knobs; the delay's first echo lands
 * on the beat at 120 BPM (time 1/4 = 0.5 s, dotted 1/8 = 0.375 s) and ping-pongs; the delay and the reverb
 * return only the wet (plain send / return); the delay's tone brightens its repeats, the plate's damp darkens
 * its tail; the reverbs decay (the SPU modes too, each, and grow with size); the lofi's width spreads the
 * sides; the master is bit-transparent with the EQ flat (apart from the
 * limiter's 64-sample lookahead), its limiter never passes 1.0, its compressor pulls loud input down, its
 * EQ moves the bands; its PUMP ducks by its depth on its source's hits and swells back with the release (at 0
 * it changes nothing, sample for sample; accented hits deeper); its SLOT -- Master FX, an effect of the catalog run on
 * the master's pair by the one slot runner (dsp/efx.c), bound with master_slot -- sounds (a tape through a pool block,
 * its wow and its curve), is steady, and passes dry when its memory is not clear (or none is bound); and the cost of each in instructions a sample (macOS: proc_pid_rusage). Each effect's
 * burst at its defaults is written to build/host/fx_<name>.wav for inspection (nothing here plays audio).
 *   tests/host/fx_test.sh */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "fx.h"
#include "divs.h"                              /* DIV_NOTE, DIV_MARK: the delay's division names */
#include "fastmath.h"
#include "instr_count.h"                       /* instr_now, ns_now */
#include "efx.h"                               /* the master's slot: the catalog's runner, its pool */
#include "res_fixture.h"                       /* plat_res over the region's payload: what synth.c's link asks for */
#include "res_base.h"                          /* res_base(): the frames wavetables, from the region */
#include "mfilt_ref.h"                         /* upstream's master filters at fa088b9, frozen */

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"     /* (fx.c's half of it) */
#include "psxrev.h"                            /* spu_piece against spu_tick */
#pragma GCC diagnostic pop

#define SR 44100
#define BLK 64
static int bad;
static void check(const char *what, int ok)
{
    printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

static int16_t dly_l[FX_DLY_LEN], dly_r[FX_DLY_LEN], rv[FX_RV_LEN];
static uint8_t fxb[FXSLOT_BYTES] __attribute__((aligned(8)));
static uint8_t msb[MASTER_BYTES] __attribute__((aligned(8)));
static fxslot_t *fx = (fxslot_t *)fxb;
static master_t *ms = (master_t *)msb;
#define MS_INIT() master_init(ms)

static uint32_t rng = 12345;
static float noise(void)
{
    rng = rng * 1664525u + 1013904223u;
    return (float)(int32_t)rng * (1.0f / 2147483648.0f);
}

static void wav_open(FILE **f, const char *name)
{
    static const uint8_t hdr[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,2,0,
        0x44,0xAC,0,0,0x10,0xB1,2,0,4,0,16,0,'d','a','t','a',0,0,0,0};
    *f = fopen(name, "wb");
    if (*f)
        fwrite(hdr, 1, 44, *f);
}
static void wav_put(FILE *f, const float *l, const float *r, int n)
{
    int i;
    for (i = 0; f && i < n; i++) {
        int16_t s[2];
        s[0] = (int16_t)fm_clampf(l[i] * 32767.0f, -32767.0f, 32767.0f);
        s[1] = (int16_t)fm_clampf(r[i] * 32767.0f, -32767.0f, 32767.0f);
        fwrite(s, 2, 2, f);
    }
}
static void wav_close(FILE *f)
{
    uint32_t len;
    if (!f)
        return;
    len = (uint32_t)ftell(f);
    fseek(f, 4, SEEK_SET);
    { uint32_t v = len - 8; fwrite(&v, 4, 1, f); }
    fseek(f, 40, SEEK_SET);
    { uint32_t v = len - 44; fwrite(&v, 4, 1, f); }
    fclose(f);
}

/* run an effect on an impulse then 0.2 s of noise at 0.5, 3 s in all: peak, NaN, the RMS of the
 * second after the noise and of the last second, where the left's and right's peaks fall */
typedef struct { float peak, rms, rms_after, rms_end; int nan; int peak_l_at, peak_r_at; } run_t;
static void run_fx(int type, const uint8_t knob[4], run_t *r, const char *wav)
{
    static float in[BLK], ol[BLK], orr[BLK];
    int b, i, nb = 3 * SR / BLK;
    float pl = 0.0f, pr = 0.0f;
    FILE *w = 0;
    memset(r, 0, sizeof *r);
    fx_init(fx, dly_l, dly_r, rv);
    fx_tempo(fx, 120.0f);
    fx_set(fx, type, knob);
    if (wav)
        wav_open(&w, wav);
    for (b = 0; b < nb; b++) {
        int t0 = b * BLK;
        for (i = 0; i < BLK; i++) {
            int t = t0 + i;
            in[i] = t == 0 ? 1.0f : (t >= 2205 && t < 2205 + SR / 5) ? 0.5f * noise() : 0.0f;
        }
        memset(ol, 0, sizeof ol);
        memset(orr, 0, sizeof orr);
        fx_process(fx, in, ol, orr, BLK);
        wav_put(w, ol, orr, BLK);
        for (i = 0; i < BLK; i++) {
            int t = t0 + i;
            float al = fm_fabsf(ol[i]), ar = fm_fabsf(orr[i]);
            if (ol[i] != ol[i] || orr[i] != orr[i])
                r->nan = 1;
            r->rms += 0.5f * (ol[i] * ol[i] + orr[i] * orr[i]);
            if (al > r->peak) r->peak = al;
            if (ar > r->peak) r->peak = ar;
            if (t >= 1000 && t < 2205) {              /* before the noise: only the impulse's echoes */
                if (al > pl) { pl = al; r->peak_l_at = t; }
                if (ar > pr) { pr = ar; r->peak_r_at = t; }
            }
            if (t >= 2205 + SR / 5 && t < 2205 + SR / 5 + SR)
                r->rms_after += ol[i] * ol[i];
            if (t >= 2 * SR)
                r->rms_end += ol[i] * ol[i];
        }
    }
    wav_close(w);
    r->rms = fm_sqrtf(r->rms / (float)(nb * BLK));
    r->rms_after = fm_sqrtf(r->rms_after / (float)SR);
    r->rms_end = fm_sqrtf(r->rms_end / (float)SR);
}

/* upstream's plate words as LOOM 2d9b824a writes them, kept as the oracle for fx.c's own forms */
static inline float up_pl_get(int16_t w)
{
    const uint32_t h = (uint16_t)w;
    union { uint32_t u; float f; } b = {(h & 0x8000u) << 16 | ((h >> 10 & 31u) + 100u) << 23 | (h & 0x3FFu) << 13};
    return h ? b.f : 0.0f;
}
static inline int16_t up_pl_put(float v)
{
    union { float f; uint32_t u; } b = {v};
    const uint32_t r = (b.u & 0x7FFFFFFFu) + 0x1000u, e = r >> 23;   /* (rounded: a carry may reach the exponent) */
    if (e < 110u)                                     /* (under 2^-17: nothing) */
        return 0;
    return (int16_t)(uint16_t)((b.u >> 16 & 0x8000u) | (e > 131u ? 0x7FFFu : ((e - 100u) << 10 | (r >> 13 & 0x3FFu))));
}

static float db(float x) { return 20.0f * 0.30103f * fm_log2f(x + 1e-12f); }

/* an impulse into the slot, then n samples of L and R */
static int imp_width = 127;                              /* the delay's PING WIDTH for impulse() */
static void impulse(int type, const uint8_t knob[4], float *l, float *r, int n)
{
    static float in[BLK], ol[BLK], orr[BLK];
    int b, i;
    fx_init(fx, dly_l, dly_r, rv);
    fx_tempo(fx, 120.0f);
    fx_set(fx, type, knob);
    if (imp_width != 127)
        fx_width(fx, imp_width);
    for (b = 0; type > FXT_REVERB && b < 40; b++) {       /* an SPU mode clears its area first (silent) */
        memset(in, 0, sizeof in);
        fx_process(fx, in, ol, orr, BLK);
    }
    for (b = 0; b < n / BLK; b++) {
        memset(in, 0, sizeof in);
        if (b == 0)
            in[0] = 1.0f;
        memset(ol, 0, sizeof ol);
        memset(orr, 0, sizeof orr);
        fx_process(fx, in, ol, orr, BLK);
        for (i = 0; i < BLK; i++) {
            l[b * BLK + i] = ol[i];
            r[b * BLK + i] = orr[i];
        }
    }
}
/* brightness: the first difference's energy over the energy, in a window */
static float bright(const float *y, int from, int to)
{
    float e = 0.0f, d = 0.0f;
    int i;
    for (i = from; i < to; i++) {
        e += y[i] * y[i];
        d += (y[i] - y[i - 1]) * (y[i] - y[i - 1]);
    }
    return d / (e + 1e-20f);
}
static float imp_l[3 * SR], imp_r[3 * SR];

/* the SPU mode's impulse response: its energy's centre in time (s) over 4 s */
static float centre_time(int pick, const uint8_t kn[4])
{
    static float in[BLK], ol[BLK], orr[BLK];
    float e = 0.0f, et = 0.0f;
    int b, i;
    fx_init(fx, dly_l, dly_r, rv);
    fx_set(fx, pick, kn);
    for (b = 0; b < 40; b++) {                           /* its area cleared */
        memset(in, 0, sizeof in);
        fx_process(fx, in, ol, orr, BLK);
    }
    for (b = 0; b < 4 * SR / BLK; b++) {
        memset(in, 0, sizeof in);
        if (b == 0)
            in[0] = 1.0f;
        memset(ol, 0, sizeof ol);
        memset(orr, 0, sizeof orr);
        fx_process(fx, in, ol, orr, BLK);
        for (i = 0; i < BLK; i++) {
            float v = ol[i] * ol[i] + orr[i] * orr[i];
            e += v;
            et += v * (float)(b * BLK + i) / SR;
        }
    }
    return et / (e + 1e-20f);
}

/* the master's PUMP on a steady 0.1 (DC on the melodic group: below the limiter, the EQ out, so the
 * output is 0.1 x the gain, 64 samples late): g[b] = the block's lowest gain in dB, keyed (src, vel) at block k0
 * (and again at k1 if >= 0) */
static void pump_trace(float *g, int nb, int k0, int k1, int src, int vel)
{
    static float z[BLK], dc[BLK], ol[BLK], orr[BLK];
    int b, i;
    for (i = 0; i < BLK; i++)
        z[i] = 0.0f;
    for (b = 0; b < nb; b++) {
        float lo = 1e9f;
        if (b == k0 || b == k1)
            master_key(ms, src, vel, src == PB_KICK);
        for (i = 0; i < BLK; i++)
            dc[i] = 0.1f;
        master_process(ms, z, z, dc, dc, ol, orr, BLK);
        for (i = 0; i < BLK; i++)
            lo = fm_minf(lo, ol[i]);
        g[b] = 20.0f * 0.30103f * fm_log2f(fm_maxf(lo, 1e-9f) * 10.0f);
    }
}
static float trace_min(const float *g, int a, int b)
{
    float m = 1e9f;
    for (; a < b; a++)
        m = fm_minf(m, g[a]);
    return m;
}

/* the master's slot's samples as one digest: 200 blocks of a fixed input through the master, its slot holding effect ef
 * at a project's stored values (MS_CAMT 40, MS_CTONE 64, MS_CMIX 127) -- what the engine's mst_slot_set hands it --
 * on a block of the pool (the engine's work, here: efx_slot_alloc and the pool's clear). ef < 0: no slot bound (the
 * dsp_hash program's master, the master before landing 5a with its colour off); clear 0: the memory granted and not yet
 * cleared (the runner passes dry) */
static uint32_t col_h;
static void col_hash(const float *x, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        uint32_t b;
        memcpy(&b, &x[i], 4);
        col_h = (col_h ^ b) * 16777619u;
    }
}
static int16_t mpool[8 * EFX_INS_N];
static uint8_t mslb[EFX_SLOT_BYTES] __attribute__((aligned(8)));
static int16_t lpool[EFX_MAX * EFX_INS_N];
static uint32_t slot_digest(int ef, int clear)
{
    static float pl[BLK], pr[BLK], mll[BLK], mlr[BLK], ol2[BLK], or2[BLK];
    static const uint8_t knob[4] = {40, 64, 0, 127};
    efx_slot_t *const sl = (efx_slot_t *)(void *)mslb;
    int b, i;
    MS_INIT();
    memset(mslb, 0, sizeof mslb);
    efx_pool_set(mpool, 8);
    efx_pool_reset();
    if (ef >= 0) {
        efx_slot_set(sl, ef, 0, knob);
        efx_slot_pair(sl, 1);                      /* (the engine's: ring and tape are stages on the master) */
        efx_slot_alloc(sl, EFXP_MASTER);
        while (clear && efx_clear_step() > 0)
            ;
        master_slot(ms, sl);
    }
    rng = 4242;
    col_h = 2166136261u;
    for (b = 0; b < 200; b++) {
        for (i = 0; i < BLK; i++) {
            pl[i] = 0.3f * noise(); pr[i] = 0.3f * noise();
            mll[i] = 0.3f * noise(); mlr[i] = 0.3f * noise();
        }
        master_process(ms, pl, pr, mll, mlr, ol2, or2, BLK);
        col_hash(ol2, BLK);
        col_hash(or2, BLK);
    }
    return col_h;
}
/* the filters' four values as the test sets them (mfk: drums, melodic, mix, resonance; the reference reads them as they are)
 * and handed to a master through master_set (MS_DFILT .. MS_FRES) */
static uint8_t mfk[4] = {64, 64, 64, 0};
static void mfk_to(master_t *m)
{
    int j;
    for (j = 0; j < 4; j++)
        master_set(m, MS_DFILT + j, mfk[j]);
}
/* the master filter's response (fx.h MS_DFILT ..): a sine of hz at amplitude amp on the drums (k MF_DRUMS: on their
 * pair, or with send, on their first send, the output that send) or the melodic group (MF_MEL, MF_MIX), filter k at
 * knob v, resonance r; the output's RMS (dB) after 0.3 s (the bus at unity here, the limiter never reached) */
static float mf_tone(int k, int v, int r, float hz, float amp, int send)
{
    static float pl[BLK], pr[BLK], ml[BLK], mr[BLK], ol[BLK], orr[BLK], s1[BLK], s2[BLK];
    float e = 0.0f;
    int b, i, nb = SR / BLK, n = 0;
    MS_INIT();
    mfk[0] = mfk[1] = mfk[2] = 64;
    mfk[k] = (uint8_t)v;
    mfk[3] = (uint8_t)r;
    mfk_to(ms);
    for (b = 0; b < nb; b++) {
        for (i = 0; i < BLK; i++) {
            float x = amp * fm_sin_turns((float)(b * BLK + i) * (hz / SR));
            pl[i] = pr[i] = k == MF_DRUMS && !send ? x : 0.0f;
            ml[i] = mr[i] = k != MF_DRUMS ? x : 0.0f;
            s1[i] = send ? x : 0.0f;
            s2[i] = 0.0f;
        }
        master_group_filter(ms, MF_DRUMS, pl, pr, s1, s2, BLK);
        master_group_filter(ms, MF_MEL, ml, mr, 0, 0, BLK);
        master_process(ms, pl, pr, ml, mr, ol, orr, BLK);
        if (send)
            for (i = 0; i < BLK; i++)
                ol[i] = orr[i] = s1[i];
        if (b * BLK > SR * 3 / 10)
            for (i = 0; i < BLK; i++, n++)
                e += ol[i] * ol[i] + orr[i] * orr[i];
    }
    return 10.0f * 0.30103f * fm_log2f(e / (2.0f * (float)n) + 1e-20f);
}
/* the master at rest (fx.c mst_front_rests, mst_back_rests) against one that never rests: a sound, twenty seconds of silence,
 * then what wakes it, the calls cut at any length. Every stretch's output, meters and state (its slot's address and a limiter's unheard envelope apart) are
 * hashed into h; rest[w]: which of fx_host_rests moved in the stretch before wake w. sleepless: the reference */
enum { RW_NOTE, RW_KEY, RW_COMP, RW_KNOBS, RW_FILTER, RW_FX, RW_TAIL, RW_ZERO, NRW };
static const char *const RW_NAME[NRW] = {"a note", "the pump's key alone", "comp alone", "knobs", "the mix's filter", "Master FX", "FX, a tail",
                                         "-0.0"};
#define RW_N 256
#define RW_SND 344                             /* a second or more of sound, */
#define RW_SIL 4600                            /* twenty of silence (stretches of 192 on average), */
#define RW_AFT 60                              /* and after what wakes it, its note at the tenth stretch */
#define RW_LEN (RW_SND + RW_SIL + RW_AFT)
static void rest_run(int sleepless, int busy, uint32_t *h, uint8_t *rest, float *heard)
{
    static float pl[RW_N], pr[RW_N], ml[RW_N], mr[RW_N], o1[RW_N], o2[RW_N];
    static uint8_t st[MASTER_BYTES] __attribute__((aligned(8)));
    static const uint8_t fxk[4] = {40, 64, 0, 127};
    efx_slot_t *const sl = (efx_slot_t *)(void *)mslb;
    int w, b, i;
    MS_INIT();
    memset(mslb, 0, sizeof mslb);
    efx_pool_set(lpool, EFX_MAX);
    efx_pool_reset();
    efx_slot_pair(sl, 1);
    fx_host_sleepless = sleepless;
    rng = 777;
    mfk[0] = mfk[1] = mfk[2] = 64;
    mfk[3] = 110;                              /* (the filter rings on past what comes to it) */
    if (busy) {                                /* (every stage on: the EQ, the pump, the compressor, the level, CLIP) */
        master_set(ms, MS_EQ_LO, 90);          /* (at 77, 100 and 107 the low shelf may hum on at 3e-19, and there is no rest) */
        master_set(ms, MS_EQ_MID, 30);
        master_set(ms, MS_EQ_HI, 90);
        master_set(ms, MS_PUMP, 100);
        master_set(ms, MS_PUMP_REL, 30);
        master_set(ms, MS_COMP, 100);
        master_set(ms, MS_LEVEL, 115);
        master_set(ms, MS_CLIP, 60);
    }
    for (w = 0; w < NRW; w++)
        for (b = 0; b < RW_LEN; b++) {
            const uint32_t n = noise() > 0.0f || b == RW_SND - 1 ? RW_N : 1u + (uint32_t)(fm_fabsf(noise()) * (RW_N - 1.0f));
            const int aft = b - RW_SND - RW_SIL, snd = b < RW_SND || aft >= 10;
            const int upto = b == RW_SND - 1 ? RW_N / 4 : RW_N;   /* (the sound's last stretch ends in silence) */
            const float z = w == RW_ZERO && !snd ? -0.0f : 0.0f;
            const uint32_t r0[4] = {fx_host_rests[0], fx_host_rests[1], fx_host_rests[2], fx_host_rests[3]};
            float gr;
            if (w == RW_TAIL && b == 0) {
                efx_slot_set(sl, EF_CHORUS, 0, fxk);
                efx_slot_alloc(sl, EFXP_MASTER);
                while (efx_clear_step() > 0)
                    ;
            }
            if (b % 40 == 0 && b < RW_SND)
                master_key(ms, PB_KICK, 100, 1);
            if (aft == 0 && w == RW_KEY)
                master_key(ms, PB_KICK, 127, 1);
            if (aft == 0 && w == RW_COMP)
                master_set(ms, MS_COMP, 60);
            if (aft == 0 && w == RW_KNOBS) {
                master_set(ms, MS_LEVEL, busy ? 80 : 120);
                master_set(ms, MS_MEL, 70);
                master_set(ms, MS_COMP, busy ? 40 : 90);
                master_set(ms, MS_EQ_MID, 80);
                master_set(ms, MS_CLIP, busy ? 0 : 50);
            }
            if (w == RW_FILTER && (aft == 0 || b == 0))      /* (rested with it on, then moved to the high-pass) */
                mfk[2] = aft == 0 ? 90 : 10;
            if (w == RW_FX && b == 0)
                mfk[2] = 64;
            if (w == RW_FX && (aft == 0 || b == 0)) {
                efx_slot_set(sl, aft == 0 ? EF_CHORUS : EF_TAPE, 0, fxk);
                efx_slot_alloc(sl, EFXP_MASTER);
                while (efx_clear_step() > 0)
                    ;
            }
            if (w == RW_ZERO && b == 0) {
                efx_slot_set(sl, EF_OFF, 0, fxk);
                efx_slot_alloc(sl, EFXP_MASTER);
            }
            for (i = 0; i < RW_N; i++) {
                const float tl = w == RW_TAIL && b >= RW_SND && b < RW_SND + 300 ? fm_exp2f(-(float)(b - RW_SND) / 3.0f) : 0.0f;
                pl[i] = snd ? 0.5f * noise() : z;
                pr[i] = snd ? 0.5f * noise() : z;
                ml[i] = snd ? 0.5f * noise() : tl != 0.0f ? tl * noise() : z;
                mr[i] = snd ? 0.5f * noise() : tl != 0.0f ? tl * noise() : z;
                if (i >= upto)
                    pl[i] = pr[i] = ml[i] = mr[i] = 0.0f;
            }
            mfk_to(ms);
            master_filters_block(ms, n);
            master_process(ms, pl, pr, ml, mr, o1, o2, n);
            if (aft == -1)
                for (i = 0; i < 4; i++)
                    rest[w] = (uint8_t)((rest[w] & ~(1u << i)) | (fx_host_rests[i] != r0[i] ? 1u << i : 0u));
            for (i = 0; aft >= 11 && i < (int)n; i++)
                heard[w] = fm_maxf(heard[w], fm_fabsf(o1[i]));
            col_h = 2166136261u;
            col_hash(o1, (int)n);
            col_hash(o2, (int)n);
            gr = master_gr_db(ms);
            col_hash(&gr, 1);
            gr = master_pump_db(ms);
            col_hash(&gr, 1);
            gr = master_clip_depth(ms);
            col_hash(&gr, 1);
            memcpy(st, ms, sizeof st);
            master_slot((master_t *)st, 0);
            fx_host_lim_unheard((master_t *)st);
            for (i = 0; i < MASTER_BYTES; i++)
                col_h = (col_h ^ st[i]) * 16777619u;
            h[w * RW_LEN + b] = col_h;
        }
    fx_host_sleepless = 0;
    mfk[2] = 64;
    mfk[3] = 0;
}
/* efx_lifts (efx.h) against what the effects do to a quiet chord: 6 dB or more in Master FX at some of their knobs, and only
 * those (a tape from its amount 85) */
static float lift_db(int ef, int k1, int k2, int k3)
{
    static const float hz[8] = {65.4f, 130.8f, 196.0f, 329.6f, 523.0f, 1046.0f, 2093.0f, 4186.0f};
    static float z[BLK], zr[BLK], l[BLK], r[BLK], ol[BLK], orr[BLK];
    efx_slot_t *const sl = (efx_slot_t *)(void *)mslb;
    const uint8_t knob[4] = {(uint8_t)k1, (uint8_t)k2, (uint8_t)k3, 127};
    double ei = 0.0, eo = 0.0;
    int b, i, j;
    long t = 0;
    MS_INIT();
    memset(mslb, 0, sizeof mslb);
    efx_pool_set(lpool, EFX_MAX);
    efx_pool_reset();
    efx_slot_set(sl, ef, 0, knob);
    efx_slot_extras(sl, EFX[ef].xdef);
    efx_slot_pair(sl, 1);
    efx_slot_alloc(sl, EFXP_MASTER);
    while (efx_clear_step() > 0)
        ;
    master_slot(ms, sl);
    for (b = 0; b < 700; b++) {
        for (i = 0; i < BLK; i++, t++) {
            double x = 0.0;
            for (j = 0; j < 8; j++)
                x += sin(6.283185307 * (double)hz[j] * (double)t / 44100.0 + 1.3 * j) / (1.0 + 0.6 * ((j + 7) % 8));
            z[i] = zr[i] = 0.0f;
            l[i] = r[i] = (float)(x * 8e-4);
            ei += b >= 350 ? (double)l[i] * (double)l[i] : 0.0;
        }
        master_process(ms, z, zr, l, r, ol, orr, BLK);
        for (i = 0; b >= 350 && i < BLK; i++)
            eo += 0.5 * ((double)ol[i] * (double)ol[i] + (double)orr[i] * (double)orr[i]);
    }
    return (float)(10.0 * log10(eo / ei + 1e-20));
}
static void lift_tests(void)
{
    static const int K[3] = {0, 64, 127};
    char what[160];
    int ef, i, j, k;
    for (ef = 1; ef < NEF; ef++) {
        float most = -200.0f;
        if (ef == EF_TAPE)
            continue;
        for (i = 0; i < 3; i++)
            for (j = 0; j < 3; j++)
                for (k = 0; k < (EFX[ef].word[2] ? 3 : 1); k++) {
                    const float d = lift_db(ef, K[i], K[j], K[k]);
                    most = d > most ? d : most;
                }
        snprintf(what, sizeof what, "lift: %s lifts a quiet chord by %.1f dB at the most", EF_NAME[ef], (double)most);
        check(what, efx_lifts(ef, 0) ? most > 5.9f : most < 5.0f);
    }
    {
        const float lo = lift_db(EF_TAPE, EF_TAPE_LIFTS - 1, 127, 0), hi = lift_db(EF_TAPE, EF_TAPE_LIFTS, 127, 0);
        snprintf(what, sizeof what, "lift: tape %.2f dB at %d, %.2f at %d", (double)lo, EF_TAPE_LIFTS - 1, (double)hi, EF_TAPE_LIFTS);
        check(what, lo < 6.0f && hi > 5.7f && !efx_lifts(EF_TAPE, EF_TAPE_LIFTS - 1) && efx_lifts(EF_TAPE, EF_TAPE_LIFTS));
    }
}

/* a piece a stage at a time (spu_piece) against its ticks one by one (spu_tick), in every mode that runs so, at every size
 * of the knob, on an area full of noise (a stage run past another's words shows in the next words read), across the
 * ring's end and with pieces of every length: the area, the sides, the place and the quiet count */
static void spu_piece_tests(void)
{
    static int16_t w0[FX_RV_LEN], w1[FX_RV_LEN];
    static spu_t s0, s1;
    int mode, k, i, p, same = 1, still = 0;
    for (mode = RV_ROOM; !spu_near(mode); mode++)
        for (k = 0; k < 128; k++) {
            spu_reset(&s0, mode);
            s0.quiet = 0;
            spu_derive(&s0, mode, 1.0f + 3.0f * ((float)k * (1.0f / 127.0f)), noise() * 0.5f + 0.5f, noise() * 0.5f + 0.5f);
            s0.base = rng & SPU_MASK;
            for (i = 0; i < FX_RV_LEN; i++)
                w0[i] = (int16_t)(noise() * (k & 1 ? 32767.0f : 3.0f));   /* (3: words of zero come soon) */
            memcpy(w1, w0, sizeof w0);
            s1 = s0;
            for (p = 0; p < 400; p++) {
                float x[SPU_PIECE], l0[SPU_PIECE], r0[SPU_PIECE], l1[SPU_PIECE], r1[SPU_PIECE], k15[5];
                const int n = p % 3 ? SPU_PIECE : 1 + p % SPU_PIECE, any = p % 50 == 0;
                spu_k15(&s0, k15);
                for (i = 0; i < n; i++) {
                    int32_t wr;
                    x[i] = any ? noise() * 32768.0f : 0.0f;
                    wr = spu_tick(&s0, w0, x[i] * (1.0f / 32768.0f), k15, &l0[i], &r0[i]);
                    s0.quiet = wr == 0 && !any ? s0.quiet + 2 : 0;
                    l0[i] *= 32768.0f;
                    r0[i] *= 32768.0f;
                }
                spu_piece(&s1, w1, x, l1, r1, n, any);
                still += s0.quiet > 0;
                same &= s0.base == s1.base && s0.quiet == s1.quiet && !memcmp(l0, l1, sizeof *l0 * (size_t)n) &&
                        !memcmp(r0, r1, sizeof *r0 * (size_t)n);
            }
            same &= !memcmp(w0, w1, sizeof w0);
        }
    check("PSX reverbs: a piece a stage at a time is its ticks, bit for bit", same && still > 0);
}

/* a delay with WOBBLE and SMEAR on random sends: bursts, silences longer than its tail, its knobs moved in both, the calls
 * cut at any length -- the output and the state after every call, and the lines now and then, hashed into h. sleepless: the
 * reference, whose sway and filter run all the time */
#define SWAY_N 9000
static void sway_run(int seed, int sleepless, uint32_t *h, float *heard)
{
    static int16_t right[FX_DLY_LEN + FX_SMEAR_ROOM];
    static float s[256], l[256], r[256];
    static uint8_t cp[FXSLOT_BYTES] __attribute__((aligned(8)));
    uint8_t kn[4] = {40, 64, 60, 64};
    int b, i, left = 0, snd = 0;
    const int lag = seed & 1 ? 256 : 0, cut = seed >= 8;
    fx_host_sleepless = sleepless;
    rng = 1000u + (uint32_t)seed;
#define Q(k) ((int)(fm_fabsf(noise()) * (float)(k) * 0.9999f))
    memset(right, 0, sizeof right);
    memset(fxb, 0, sizeof fxb);
    fx_init(fx, dly_l, right, rv);
    memset(dly_l, 0, sizeof dly_l);
    if (cut)                                      /* (a slot's run, cut to a short time: its line is quiet long before SMEAR's) */
        fx_grant(fx, right, 1400, 0);
    fx_smear_room(fx, right + (cut ? 2 * 1400 : FX_DLY_LEN), FX_SMEAR_ROOM);
    kn[2] = (uint8_t)Q(40), kn[3] = (uint8_t)Q(128);
    fx_filter(fx, seed & 2 ? 40 : 0, seed & 4 ? 100 : 127);
    if (cut)
        kn[0] = 0, kn[2] = (uint8_t)Q(seed >= 12 ? 1 : 12);
    fx_set(fx, FXT_DELAY, kn);
    fx_extras(fx, 30 + Q(98), seed >= 12 ? 127 : seed % 5 ? Q(128) : 0);
    for (b = 0; b < SWAY_N; b++) {
        const int n = Q(2) ? 256 : 1 + Q(256);
        const float neg = seed & 1 ? 0.0f : -0.0f;    /* (a silence of either sign) */
        if (left <= 0) {
            snd = !snd;
            left = snd ? 1 + Q(20) : Q(5) ? 600 + Q(1500) : Q(300);
            if (!Q(3)) kn[0] = (uint8_t)Q(cut ? 24 : 70), fx_set(fx, FXT_DELAY, kn);
        }
        left--;
        if (!Q(700)) kn[2] = (uint8_t)Q(seed >= 12 ? 1 : cut ? 12 : 40), fx_set(fx, FXT_DELAY, kn);
        if (!Q(900)) fx_extras(fx, Q(6) ? 10 + Q(118) : 0, Q(2) ? Q(128) : 0);
        if (!Q(900)) fx_width(fx, Q(128));
        if (!Q(1500)) fx_tempo(fx, 90.0f + (float)Q(90));
        for (i = 0; i < n; i++) {
            s[i] = snd ? 0.8f * noise() : neg;
            l[i] = r[i] = 0.0f;
        }
        fx_process_lag(fx, s, l, r, (uint32_t)n, lag);
        for (i = 0; i < n; i++)
            *heard = fm_maxf(*heard, fm_fabsf(l[i]));
        col_h = 2166136261u;
        col_hash(l, n);
        col_hash(r, n);
        memcpy(cp, fxb, FXSLOT_BYTES);              /* (a copy: the count of its quiet held at its end) */
        fx_host_delay_count((fxslot_t *)(void *)cp);
        for (i = 0; i < FXSLOT_BYTES; i++)
            col_h = (col_h ^ ((const uint8_t *)cp)[i]) * 16777619u;
        if (b % 100 == 0) {
            for (i = 0; i < FX_DLY_LEN; i++)
                col_h = (col_h ^ (uint16_t)dly_l[i]) * 16777619u;
            for (i = 0; i < FX_DLY_LEN + FX_SMEAR_ROOM; i++)
                col_h = (col_h ^ (uint16_t)right[i]) * 16777619u;
        }
        h[b] = col_h;
    }
#undef Q
    fx_host_sleepless = 0;
}
int main(void)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    static float in[BLK], ol[BLK], orr[BLK];
    int i, b, t;
    char name[96];
    run_t r;

    lift_tests();
    spu_piece_tests();
    printf("master_t %u of MASTER_BYTES %u\n", master_bytes, (unsigned)MASTER_BYTES);
    check("master_t fits MASTER_BYTES", master_bytes <= MASTER_BYTES);
    printf("-- every effect at its defaults on an impulse and a noise burst (peak, RMS of the 3 s, the second\n"
           "   after the burst, the last second; dBFS), written to build/host/fx_<name>.wav\n");
    for (t = 0; t < NFXPICK; t++) {
        const uint8_t *def = t > FXT_REVERB ? RV_SPU_DEFAULT : FXT_DEFAULT[fx_pick_type(t)];
        snprintf(name, sizeof name, "build/host/fx_%s.wav", fx_pick_name(t));
        for (i = 0; name[i]; i++)
            if (name[i] == ' ')
                name[i] = '_';
        run_fx(t, def, &r, name);
        snprintf(name, sizeof name, "  %-10s %6.1f  %6.1f  %6.1f  %6.1f", fx_pick_name(t), (double)db(r.peak),
                 (double)db(r.rms), (double)db(r.rms_after), (double)db(r.rms_end));
        check(name, !r.nan && r.peak > 0.001f && r.peak < 4.0f);
    }
    printf("-- and at mid knobs (64)\n");
    for (t = 0; t < NFXPICK; t++) {
        static const uint8_t mid[4] = {64, 64, 64, 64};
        run_fx(t, mid, &r, 0);
        snprintf(name, sizeof name, "  %-10s %6.1f  %6.1f  %6.1f  %6.1f", fx_pick_name(t), (double)db(r.peak),
                 (double)db(r.rms), (double)db(r.rms_after), (double)db(r.rms_end));
        check(name, !r.nan && r.peak > 0.001f && r.peak < 4.0f);
    }
    {   /* the defaults and the knobs' names */
        static const uint8_t want[NFXT][4] = {{50, 86, 20, 127}, {83, 64, 56, 64}, {80, 80, 64, 40},
                                              {50, 90, 50, 80},  {100, 40, 44, 72}};
        static const char *const names[NFXT][4] = {
            {"rate", "depth", "feedback", "width"}, {"time", "fine", "repeats", "tone"},
            {"rate", "bits", "smooth", "width"},    {"frequency", "depth", "rate", "feedback"},
            {"size", "motion", "tone", "damp"}};
        static const char *const picks[NFXPICK] = {"chorus", "delay", "lofi", "phaser", "plate", "PSX room",
                                                   "PSX studio S", "PSX studio M", "PSX studio L", "PSX hall",
                                                   "PSX half echo", "PSX space echo", "PSX chaos echo", "PSX one echo",
                                                   "lush", "shimmer", "lush S"};   /* (LOOM feebbd13, 1fb8d33b) */
        int ok = 1, k;
        check("five send effects (no distortion), the reverb with thirteen modes", NFXT == 5 && NRV == 13 && NFXPICK == 17 &&
                                                                              !strcmp(FXT_NAME[FXT_REVERB], "reverb"));
        for (t = 0; t < NFXT; t++)
            for (k = 0; k < 4; k++)
                ok &= FXT_DEFAULT[t][k] == want[t][k];
        check("FXT_DEFAULT: chorus 50 86 20 127, delay 83 64 56 64, ... plate 100 40 44 72", ok);
        ok = 1;
        for (t = 0; t < NFXPICK; t++) {
            ok &= !strcmp(fx_pick_name(t), picks[t]);
            for (k = 0; k < 4; k++)
                ok &= !strcmp(fx_knob_name(t, k), t == FXT_REVERB + RV_SHIMMER && k == 3 ? "shimmer"
                                                  : t > FXT_REVERB ? (const char *[]){"size", "decay", "tone", "damp"}[k]
                                                                  : names[fx_pick_type(t)][k]);
        }
        check("picks: chorus .. phaser, plate .. lush S; the SPU modes' knobs size decay tone damp (shimmer's last its own)",
              ok);
        ok = 1;
        for (k = 0; k < NRV; k++)                        /* (each mode once in the TYPE row's order) */
            for (t = 0; t < NRV; t++)
                ok &= (RV_ORDER[k] == RV_ORDER[t]) == (k == t) && RV_ORDER[k] < NRV;
        check("RV_ORDER: lush S first, the plate last, every mode once (LOOM e1bbf4ea)",
              ok && RV_ORDER[0] == RV_LUSH_S && RV_ORDER[NRV - 1] == RV_PLATE && RV_ORDER[NRV - 2] == RV_SHIMMER);
        ok = 1;
        for (t = 0; t < NFXPICK; t++)                    /* the strip fits "frequency", the longest: 9 letters */
            for (k = 0; k < 4; k++)
                ok &= strlen(fx_knob_name(t, k)) <= 9;
        check("knob names at most 9 letters", ok);
    }
    check("fx_has: every effect with its lines", fx_has(fx, FXT_REVERB) && fx_has(fx, FXT_REVERB + RV_HALL) &&
                                                 fx_has(fx, FXT_DELAY) && fx_has(fx, FXT_LOFI) && !fx_has(fx, NFXPICK));
    fx_init(fx, dly_l, dly_r, 0);
    check("fx_has: no reverb (no mode) without its line", !fx_has(fx, FXT_REVERB) && !fx_has(fx, FXT_REVERB + RV_ROOM) &&
                                                          fx_has(fx, FXT_CHORUS));
    {   /* the knobs at their ends, every effect: still finite and bounded */
        int ok = 1, k;
        for (t = 0; t < NFXPICK && ok; t++)
            for (k = 0; k < 2 && ok; k++) {
                uint8_t kn[4] = {(uint8_t)(k ? 127 : 0), (uint8_t)(k ? 127 : 0), (uint8_t)(k ? 0 : 127), (uint8_t)(k ? 127 : 0)};
                run_fx(t, kn, &r, 0);
                ok = !r.nan && r.peak < 8.0f;
                if (!ok)
                    printf("  %s knobs %d: peak %.2f nan %d\n", fx_pick_name(t), k, (double)r.peak, r.nan);
            }
        check("knobs at their ends: finite, under +18 dBFS", ok);
    }

    printf("-- the delay's REPEATS and its loop's high-pass (LOOM eb136ead)\n");
    {   /* the map: 0 none, 56 ~7.95 repeats to -60 dB (the old knob's 0.42), twice as many every 14 steps, 127 held. Then
         * held, a 1 kHz burst's repeats at 1/8 ring on (the tenth repeat within 6 dB of the first: only the tone and the
         * loop's high-pass take them down), and a DC step into a held delay dies out of the loop (its high-pass: the
         * repeats' mean 40 dB under the step after 3 s) */
        const float r56 = fx_delay_fb(56), n56 = -60.0f / (20.0f * (float)log10((double)r56));
        const float n70 = -60.0f / (20.0f * (float)log10((double)fx_delay_fb(70)));
        static float hl[3 * SR];
        float first = 0.0f, tenth = 0.0f, mean = 0.0f;
        int n = 0, ok;
        ok = fx_delay_fb(0) == 0.0f && fx_delay_fb(127) == 1.0f && fabsf(r56 - 0.42f) < 0.01f &&
             fabsf(n56 - 7.95f) < 0.1f && fabsf(n70 / n56 - 2.0f) < 0.02f;
        snprintf(name, sizeof name, "  the map: 0 none, 56 %.3f (%.2f repeats to -60 dB), 70 twice as many, 127 held",
                 (double)r56, (double)n56);
        check(name, ok);
        for (int q = 0; q < 2; q++) {
            static const uint8_t kh[4] = {83, 64, 127, 127};   /* (1/8, the fine centred, held, the tone open) */
            fx_init(fx, dly_l, dly_r, rv);
            fx_tempo(fx, 120.0f);
            fx_set(fx, FXT_DELAY, kh);
            n = 0;
            for (b = 0; b < 3 * SR / BLK; b++) {
                for (i = 0; i < BLK; i++)
                    in[i] = q ? 0.2f : n + i < 441 ? 0.5f * fm_sinf(6.2831853f * 1000.0f * (float)(n + i) / (float)SR)
                                                   : 0.0f;   /* (a 10 ms burst at 1 kHz: the tone's and the line's
                                                              * low-pass leave it be) */
                if (q && n >= SR / 2)
                    memset(in, 0, sizeof in);
                memset(ol, 0, sizeof ol);
                memset(orr, 0, sizeof orr);
                fx_process(fx, in, ol, orr, BLK);
                for (i = 0; i < BLK; i++)
                    hl[n + i] = ol[i] + orr[i];
                n += BLK;
            }
            if (!q) {
                for (i = 11025 - 200; i < 11025 + 641; i++)
                    first = fm_maxf(first, fm_fabsf(hl[i]));
                for (i = 10 * 11025 - 200; i < 10 * 11025 + 641; i++)
                    tenth = fm_maxf(tenth, fm_fabsf(hl[i]));
            } else {
                for (i = 5 * SR / 2; i < 3 * SR; i++)
                    mean += hl[i];
                mean /= (float)(SR / 2);
            }
        }
        snprintf(name, sizeof name, "  held: the tenth repeat %.1f dB under the first; a DC step's repeats %.1f dB under it"
                 " 2.5 s on", (double)db(first) - (double)db(tenth), (double)(db(0.2f) - db(fm_fabsf(mean) + 1e-9f)));
        check(name, first > 0.1f && db(first) - db(tenth) < 6.0f && db(0.2f) - db(fm_fabsf(mean) + 1e-9f) > 40.0f);
    }
    printf("-- delay at 120 BPM: time 1/4 = 0.5 s, dotted 1/8 = 0.375 s\n");
    {
        /* time 121: (121 * 10) >> 7 = 9, 1/4; time 108: 8, 1/8D; fine 64 (none); repeats 0.47; tone open.
         * The impulse's echoes are looked for in a run longer than run_fx's window */
        static const uint8_t kn[2][4] = {{121, 64, 64, 127}, {108, 64, 64, 127}};
        static const int at[2] = {22050, 16538};
        int s;
        for (s = 0; s < 2; s++) {
            float pl = 0.0f, pr = 0.0f;
            int at_l = 0, at_r = 0;
            fx_init(fx, dly_l, dly_r, rv);
            fx_tempo(fx, 120.0f);
            fx_set(fx, FXT_DELAY, kn[s]);
            for (b = 0; b < 50000 / BLK; b++) {
                memset(in, 0, sizeof in);
                if (b == 0)
                    in[0] = 1.0f;
                memset(ol, 0, sizeof ol);
                memset(orr, 0, sizeof orr);
                fx_process(fx, in, ol, orr, BLK);
                for (i = 0; i < BLK; i++) {
                    int tt = b * BLK + i;
                    if (tt > 100 && fm_fabsf(ol[i]) > pl) { pl = fm_fabsf(ol[i]); at_l = tt; }
                    if (tt > 100 && fm_fabsf(orr[i]) > pr) { pr = fm_fabsf(orr[i]); at_r = tt; }
                }
            }
            snprintf(name, sizeof name, "  %s: first echo left at %d (%d), right at %d (%d)", s ? "1/8D" : "1/4 ",
                     at_l, at[s], at_r, 2 * at[s]);
            check(name, at_l >= at[s] - 2 && at_l <= at[s] + 3 && at_r >= 2 * at[s] - 2 && at_r <= 2 * at[s] + 4 &&
                        pl > 0.3f && pr > 0.1f);
        }
        {   /* the times too long for the longest line (1.01 s) halved: 1/4 below 60 BPM, 1/4D below 89, 1/8D below 45,
             * fine counted */
            int ok = fx_delay_halves(121, 64, 60.0f) == 0 && fx_delay_halves(121, 64, 59.0f) == 1 &&
                     fx_delay_halves(121, 64, 29.0f) == 2 && fx_delay_halves(124, 64, 90.0f) == 0 &&
                     fx_delay_halves(124, 64, 89.0f) == 1 && fx_delay_halves(108, 64, 45.0f) == 0 &&
                     fx_delay_halves(108, 64, 44.0f) == 1 && fx_delay_halves(108, 127, 55.0f) == 1 &&
                     fx_delay_halves(6, 0, 30.0f) == 0 && fx_delay_div(121) == 9 && fx_delay_div(122) == 10 &&
                     fx_delay_div(115) == 8 && fx_delay_div(116) == 9 && fx_delay_div(116) != fx_delay_div(122);
            for (i = 0; i < 128; i++)                        /* every knob a time, in order */
                ok &= fx_delay_div(i) >= 0 && fx_delay_div(i) < FX_DL_N && (!i || fx_delay_div(i) >= fx_delay_div(i - 1));
            check("delay: 1/4 halved below 60 BPM, 1/4D below 89, 1/8D below 45; the knob's eleven times in order", ok);
        }
        {   /* the eleven divisions, in order, named: the 1/4D last, and a click's byte in the middle of its division */
            int ok = FX_DL_N == 11 && DIV_NOTE[0] == 32 && DIV_MARK[0] == 0 && DIV_NOTE[1] == 16 &&
                     DIV_MARK[1] == 'T' && DIV_NOTE[2] == 32 && DIV_MARK[2] == 'D' && DIV_NOTE[6] == 8 &&
                     DIV_NOTE[8] == 8 && DIV_MARK[8] == 'D' && DIV_NOTE[9] == 4 && DIV_MARK[9] == 0 &&
                     DIV_NOTE[10] == 4 && DIV_MARK[10] == 'D';
            for (i = 0; i < FX_DL_N; i++)                    /* every click lands in the division it names */
                ok &= fx_delay_div(fx_delay_at(i)) == i && fx_delay_at(i) >= 0 && fx_delay_at(i) <= 127;
            check("the delay's eleven times in order, 1/32 .. 1/4D; a click's byte is its division's middle", ok);
        }
        {   /* the delay's lengths are the list's: each of the eleven, bit for bit, what the delay's table held before the
             * division list (a copy of those literals, in sixteenths) */
            static const float WAS[11] = {0.5f, 2.0f / 3.0f, 0.75f, 1.0f, 4.0f / 3.0f, 1.5f, 2.0f, 8.0f / 3.0f, 3.0f, 4.0f, 6.0f};
            int ok = 1;
            for (i = 0; i < 11; i++) {
                const float got = fx_div_len(i);
                ok &= !memcmp(&got, &WAS[i], sizeof got);
            }
            check("the delay's eleven lengths from the division list equal the old literals bit for bit", ok);
        }
        {   /* the delay returns only its echoes: the send itself is not passed through */
            static const uint8_t kd[4] = {100, 64, 127, 127};
            impulse(FXT_DELAY, kd, imp_l, imp_r, 2048);
            check("delay: no dry in the return", imp_l[0] == 0.0f && imp_r[0] == 0.0f);
        }
        {   /* tone: the right's first echo (once through the repeats' low-pass) is brighter at 110 than at 20 (at least 3x:
         * the delay's own 4x or more before LOOM 1b7661f0, 3.25x with its 10 kHz low-pass on the return, 6.5x since the
         * line is read on its slots and back through HB15, d9c9ca4b) */
            static const uint8_t kt[2][4] = {{83, 64, 100, 20}, {83, 64, 100, 110}};
            float br[2];
            int s2;
            for (s2 = 0; s2 < 2; s2++) {                     /* 1/8 at 120 BPM: 11025 samples; right at 22050 */
                impulse(FXT_DELAY, kt[s2], imp_l, imp_r, 24064);
                br[s2] = bright(imp_r, 22050 - 16, 22050 + 2000);
            }
            snprintf(name, sizeof name, "  tone 20 -> 110: the repeats brighter (%.4f -> %.4f)", (double)br[0], (double)br[1]);
            check(name, br[1] > br[0] * 3.0f);
        }
        {   /* PING WIDTH: 127 as fx_init has it (the bounce hard left and right), 0 the echoes centred (left = right),
             * 64 between; the same power at each */
            static const uint8_t kw[4] = {83, 64, 100, 64};
            static float l127[24064], r127[24064];
            static const int ws[3] = {127, 64, 0};
            float e[3], side[3];
            int s2, i, same = 1;
            for (s2 = 0; s2 < 3; s2++) {
                imp_width = ws[s2];
                impulse(FXT_DELAY, kw, imp_l, imp_r, 24064);
                e[s2] = side[s2] = 0.0f;
                for (i = 0; i < 24064; i++) {
                    e[s2] += imp_l[i] * imp_l[i] + imp_r[i] * imp_r[i];
                    side[s2] += (imp_l[i] - imp_r[i]) * (imp_l[i] - imp_r[i]);
                    if (s2 == 0) {
                        l127[i] = imp_l[i];
                        r127[i] = imp_r[i];
                    }
                }
            }
            imp_width = 127;
            {   /* 127 set by fx_width: the same samples as without it */
                fx_init(fx, dly_l, dly_r, rv);
                fx_width(fx, 64);
                fx_width(fx, 127);
                impulse(FXT_DELAY, kw, imp_l, imp_r, 24064);
                for (i = 0; i < 24064; i++)
                    same &= imp_l[i] == l127[i] && imp_r[i] == r127[i];
            }
            snprintf(name, sizeof name, "  width 127 / 64 / 0: power %.4f / %.4f / %.4f, sides %.4f / %.4f / %.4f",
                     (double)e[0], (double)e[1], (double)e[2], (double)side[0], (double)side[1], (double)side[2]);
            check(name, same && side[2] == 0.0f && side[1] > 0.1f * side[0] && side[1] < 0.9f * side[0] &&
                        fm_fabsf(e[1] - e[0]) < 0.02f * e[0] && fm_fabsf(e[2] - e[0]) < 0.02f * e[0]);
        }
    }

    {   /* the numbers made on a change only (fx_filter's, fx_delay_page's): after any run of effects, knobs, tempos and
         * starts each stands where making it again would put it. A write of one that leaves its byte behind fails here */
        static _Alignas(16) uint8_t was[FXSLOT_BYTES];
        uint32_t q = 1u;
        int n, bad = 0;
#define Q(m) ((int)((q = q * 1664525u + 1013904223u) >> 16) % (m))
        fx_init(fx, dly_l, dly_r, rv);
        for (n = 0; n < 20000 && !bad; n++) {
            static uint8_t kq[4] = {83, 64, 90, 64}, w[3];
            static int type, hp, lp;
            const int what = Q(9), v = Q(4) ? Q(128) : 127 * Q(2);
            if (what == 0) fx_init(fx, dly_l, dly_r, rv);
            else if (what == 1) type = Q(2) ? FXT_DELAY : Q(NFXPICK);
            else if (what == 2) kq[Q(4)] = (uint8_t)v;
            else if (what < 6) w[Q(3)] = (uint8_t)v;
            else if (what == 6) hp = v;
            else if (what == 7) lp = v;
            else fx_tempo(fx, (float)(60 + v));
            fx_set_keep(fx, type, kq);                       /* (the runner's order, a piece) */
            fx_filter(fx, hp, lp);
            if (fx_pick_type(type) == FXT_DELAY)
                fx_delay_page(fx, w);
            memcpy(was, fx, sizeof was);
            fx_filter(fx, hp ^ 1, lp);
            fx_filter(fx, hp, lp);
            if (fx_pick_type(type) == FXT_DELAY) {
                fx_width(fx, w[0]);
                fx_extras(fx, w[1], w[2]);
            }
            bad = memcmp(was, fx, sizeof was) != 0;
        }
#undef Q
        check("  the filter's and the delay's page numbers made on a change: as made every time", !bad);
    }
    printf("-- reverb decays, and is silent when left alone; no dry; its damp\n");
    {
        static const uint8_t kn[4] = {64, 40, 40, 72};
        int d;
        float br[2];
        for (d = 0; d < 2; d++) {                                /* damp 0 and 127: the send never passes */
            uint8_t kd[4] = {64, 40, 64, (uint8_t)(d ? 127 : 0)};
            impulse(FXT_REVERB, kd, imp_l, imp_r, SR);           /* the combs answer ~550 samples later */
            check(d ? "  reverb damp 127: no dry in the return" : "  reverb damp 0: no dry in the return",
                  imp_l[0] == 0.0f && imp_r[0] == 0.0f);
            br[d] = bright(imp_l, 4410, SR);                     /* the tail from 0.1 s */
        }
        snprintf(name, sizeof name, "  damp 0 -> 127: the tail darker (%.4f -> %.4f)", (double)br[0], (double)br[1]);
        check(name, br[1] < br[0] * 0.5f);
        run_fx(FXT_REVERB, kn, &r, 0);
        snprintf(name, sizeof name, "  after the burst %.1f dB, two seconds on %.1f dB", (double)db(r.rms_after),
                 (double)db(r.rms_end));
        check(name, r.rms_after > 0.001f && r.rms_end < r.rms_after * 0.1f);
        for (b = 0; b < 20 * SR / BLK; b++) {                    /* 20 s of silence: it must empty */
            memset(in, 0, sizeof in);
            memset(ol, 0, sizeof ol);
            memset(orr, 0, sizeof orr);
            fx_process(fx, in, ol, orr, BLK);
        }
        {
            float pk = 0.0f;
            for (i = 0; i < BLK; i++)
                pk = fm_maxf(pk, fm_fabsf(ol[i]));
            check("reverb tail gone after 20 s", pk < 1e-5f);
        }
    }

    printf("-- the plate's words: a half float of upstream's own (LOOM 2d9b824a), against its forms kept here\n");
    {   /* every word reads as upstream's pl_get, every float's bits write as its pl_put (all 2^32: ~4 s); the round
         * trip, the error over 2^-17 .. 16, the floor and the ceiling */
        uint32_t u = 0, diff = 0, trip = 0;
        double worst = 0.0;
        for (i = -32768; i < 32768; i++) {
            const float a = fx_host_pl_get((int16_t)i), o = up_pl_get((int16_t)i);
            diff += memcmp(&a, &o, sizeof a) != 0;
            if (i && ((uint32_t)i >> 10 & 31u) >= 10u)
                trip += fx_host_pl_put(a) != (int16_t)i;
        }
        snprintf(name, sizeof name, "  all 65,536 words read as upstream's (%u differ); fields 10..31 round-trip (%u fail)",
                 diff, trip);
        check(name, !diff && !trip);
        diff = 0;
        do {
            float v;
            memcpy(&v, &u, sizeof v);
            diff += fx_host_pl_put(v) != up_pl_put(v);
        } while (++u);
        for (u = 0; u < 4000; u++) {          /* (log-spaced) */
            const float v = fm_exp2f(-17.0f + 21.0f * (float)u / 4000.0f);
            const double e = fabs((double)(fx_host_pl_get(fx_host_pl_put(v)) - v) / (double)v);
            worst = e > worst ? e : worst;
        }
        snprintf(name, sizeof name, "  every float writes as upstream's (%u differ), the error %.3g (2^-11 = %.3g)", diff,
                 worst, 1.0 / 2048.0);
        check(name, !diff && worst <= 1.0 / 2048.0);
        check("  under 2^-17 nothing (and -0); from 32 and NaN the largest word, signed",
              fx_host_pl_put(0.99f / 131072.0f) == 0 && fx_host_pl_put(-0.0f) == 0 &&
              fx_host_pl_put(1.0f / 131072.0f) != 0 && fx_host_pl_put(32.0f) == 0x7FFF &&
              fx_host_pl_put(-1e30f) == (int16_t)0xFFFF && fx_host_pl_put(nanf("")) == 0x7FFF &&
              fx_host_pl_get(0) == 0.0f);
    }
    printf("-- the plate's tail: it fades, then rests, on time and a block behind (its lines half floats, LOOM 2d9b824a)\n");
    {   /* a 50 ms burst into the plate, then 24 s of silence: the power of each 100 ms window, dB under the loudest. The
         * int16 lines at 2048 = 1 fell from -39 dB at 1.0 s to silence by 2.0 s at the defaults (by 9.5 s at the
         * longest), collapsing as they neared their floor; the half floats fade at one rate to about -100 dB and then
         * rest (fx_awake 0). Each setting twice: on time (lag 0: fx_process) and as a send's, a block behind (lag BLK,
         * the input a block late), whose combs write the send into their past (pl_put(pl_get + y)) -- a limit cycle on
         * either path would never sleep */
        static const uint8_t kn[2][4] = {{100, 40, 44, 72}, {127, 0, 64, 0}};
        static double win[240];
        static float prev[BLK];
        int path;
        for (t = 0; t < 2; t++)
            for (path = 0; path < 2; path++) {
                const int nb = 24 * SR / BLK, lag = path ? BLK : 0;
                double pk = 0.0, d[3];
                float after = 0.0f;
                int asleep = -1;
                fx_init(fx, dly_l, dly_r, rv);
                fx_set(fx, FXT_REVERB, kn[t]);
                rng = 4242;
                memset(win, 0, sizeof win);
                memset(prev, 0, sizeof prev);
                for (b = 0; b < nb; b++) {
                    for (i = 0; i < BLK; i++) {
                        const int n = b * BLK + i;
                        const float x = n < SR / 20 ? 0.5f * noise() : 0.0f;
                        in[i] = lag ? prev[i] : x;   /* (a block behind: the block before's send) */
                        prev[i] = x;
                    }
                    memset(ol, 0, sizeof ol);
                    memset(orr, 0, sizeof orr);
                    fx_process_lag(fx, in, ol, orr, BLK, lag);   /* (lag 0 is fx_process, fx.c:1248) */
                    for (i = 0; i < BLK; i++) {
                        const int w = (b * BLK + i) / (SR / 10);
                        win[w] += (double)(ol[i] * ol[i] + orr[i] * orr[i]);
                        if (asleep >= 0)
                            after = fm_maxf(after, fm_maxf(fm_fabsf(ol[i]), fm_fabsf(orr[i])));
                    }
                    if (asleep < 0 && b * BLK > SR / 20 + lag && !fx_awake(fx))
                        asleep = b * BLK;
                }
                for (i = 0; i < 240; i++)
                    pk = win[i] > pk ? win[i] : pk;
                for (i = 0; i < 240; i++)
                    win[i] = win[i] > 0.0 ? 10.0 * log10(win[i] / pk) : -999.0;
                if (t == 0) {                 /* the defaults: 0.5, 1.0, 1.5 and 2.0 s, a straight fade */
                    for (i = 0; i < 3; i++)
                        d[i] = win[5 * i + 5] - win[5 * i + 10];
                    snprintf(name, sizeof name, "  plate %d %d %d %d lag %d: %.1f %.1f %.1f %.1f dB, 0.5 .. 2.0 s, asleep %.2f s",
                             kn[t][0], kn[t][1], kn[t][2], kn[t][3], lag, win[5], win[10], win[15], win[20],
                             asleep / (double)SR);
                    check(name, win[15] > -75.0 && win[15] < -40.0 && win[20] > -75.0 && win[20] < -40.0 &&
                                fabs(d[0] - d[1]) < 0.3 * d[1] && fabs(d[2] - d[1]) < 0.3 * d[1] && asleep > 0 &&
                                asleep < 5 * SR + lag && after == 0.0f);
                } else {                      /* the longest: still fading at 9.5 s, asleep by 21 */
                    snprintf(name, sizeof name, "  plate %d %d %d %d lag %d: %.1f dB at 4.5 s, %.1f at 9.5 s, asleep %.2f s",
                             kn[t][0], kn[t][1], kn[t][2], kn[t][3], lag, win[45], win[95], asleep / (double)SR);
                    check(name, win[95] > -70.0 && win[95] < -45.0 && win[45] - win[95] > 20.0 && asleep > 0 &&
                                asleep < 21 * SR + lag && after == 0.0f);
                }
            }
    }

    printf("-- the slot's filter page and a change of effect\n");
    {
        static const uint8_t kn[4] = {127, 127, 0, 0};             /* the lofi at 44.1 kHz, 16 bits, unsmoothed: a wire */
        float lo = 0.0f, hi = 0.0f, lo2 = 0.0f, hi2 = 0.0f;
        fx_init(fx, dly_l, dly_r, rv);
        fx_set(fx, FXT_LOFI, kn);
        fx_filter(fx, 0, 127);
        for (b = 0; b < 40; b++) {
            for (i = 0; i < BLK; i++)
                in[i] = 0.3f * fm_sin_turns((float)(b * BLK + i) * (60.0f / SR)) +
                        0.3f * fm_sin_turns((float)(b * BLK + i) * (8000.0f / SR));
            memset(ol, 0, sizeof ol);
            memset(orr, 0, sizeof orr);
            fx_process(fx, in, ol, orr, BLK);
        }
        fx_filter(fx, 100, 127);                                 /* a high-pass at ~1.6 kHz */
        for (b = 0; b < 60; b++) {
            for (i = 0; i < BLK; i++)
                in[i] = 0.3f * fm_sin_turns((float)(b * BLK + i) * (60.0f / SR));
            memset(ol, 0, sizeof ol);
            memset(orr, 0, sizeof orr);
            fx_process(fx, in, ol, orr, BLK);
            if (b >= 40)
                for (i = 0; i < BLK; i++)
                    lo += ol[i] * ol[i];
        }
        for (b = 0; b < 60; b++) {
            for (i = 0; i < BLK; i++)
                in[i] = 0.3f * fm_sin_turns((float)(b * BLK + i) * (8000.0f / SR));
            memset(ol, 0, sizeof ol);
            memset(orr, 0, sizeof orr);
            fx_process(fx, in, ol, orr, BLK);
            if (b >= 40)
                for (i = 0; i < BLK; i++)
                    hi += ol[i] * ol[i];
        }
        check("high-pass 100: 60 Hz under 8 kHz by 20 dB", lo < hi * 0.01f && hi > 0.01f);
        fx_filter(fx, 0, 40);                                    /* a low-pass at ~165 Hz */
        for (b = 0; b < 60; b++) {
            for (i = 0; i < BLK; i++)
                in[i] = 0.3f * fm_sin_turns((float)(b * BLK + i) * (60.0f / SR));
            memset(ol, 0, sizeof ol);
            memset(orr, 0, sizeof orr);
            fx_process(fx, in, ol, orr, BLK);
            if (b >= 40)
                for (i = 0; i < BLK; i++)
                    lo2 += ol[i] * ol[i];
        }
        for (b = 0; b < 60; b++) {
            for (i = 0; i < BLK; i++)
                in[i] = 0.3f * fm_sin_turns((float)(b * BLK + i) * (8000.0f / SR));
            memset(ol, 0, sizeof ol);
            memset(orr, 0, sizeof orr);
            fx_process(fx, in, ol, orr, BLK);
            if (b >= 40)
                for (i = 0; i < BLK; i++)
                    hi2 += ol[i] * ol[i];
        }
        check("low-pass 40: 8 kHz under 60 Hz by 20 dB", hi2 < lo2 * 0.01f && lo2 > 0.01f);
        {   /* switch to the reverb mid-stream: no NaN, no leftover */
            static const uint8_t kr[4] = {64, 64, 64, 127};
            int ok = 1;
            fx_set(fx, FXT_REVERB, kr);
            for (b = 0; b < 100; b++) {
                memset(in, 0, sizeof in);
                memset(ol, 0, sizeof ol);
                memset(orr, 0, sizeof orr);
                fx_process(fx, in, ol, orr, BLK);
                for (i = 0; i < BLK; i++)
                    ok &= ol[i] == ol[i] && fm_fabsf(ol[i]) < 0.01f;
            }
            check("a change of effect starts quiet", ok);
        }
    }

    printf("-- lofi: width spreads the sides\n");
    {
        int c;
        for (c = 0; c < 2; c++) {                                /* width 0: L = R exactly; width 127: they differ */
            uint8_t kn[4] = {64, 93, 78, (uint8_t)(c ? 127 : 0)};
            float diff = 0.0f, e2 = 0.0f;
            int same = 1;
            fx_init(fx, dly_l, dly_r, rv);
            fx_set(fx, FXT_LOFI, kn);
            for (b = 0; b < 60; b++) {
                for (i = 0; i < BLK; i++)
                    in[i] = 0.3f * noise();
                memset(ol, 0, sizeof ol);
                memset(orr, 0, sizeof orr);
                fx_process(fx, in, ol, orr, BLK);
                for (i = 0; i < BLK; i++) {
                    same &= ol[i] == orr[i];
                    diff += (ol[i] - orr[i]) * (ol[i] - orr[i]);
                    e2 += ol[i] * ol[i];
                }
            }
            snprintf(name, sizeof name, "  lofi width %d: the sides %s (L-R at %.1f dB of L)", c ? 127 : 0,
                     c ? "differ" : "are the same", (double)(10.0f * 0.30103f * fm_log2f(diff / e2 + 1e-12f)));
            check(name, c ? (!same && diff > e2 * 0.5f) : same);
        }
    }

    printf("-- master\n");
    {
        static float pl[BLK], pr[BLK], mll[BLK], mlr[BLK], ol2[BLK], or2[BLK], hist_l[BLK * 4], hist_r[BLK * 4];
        int ok = 1, n = 0;
        MS_INIT();
        memset(hist_l, 0, sizeof hist_l);
        memset(hist_r, 0, sizeof hist_r);
        for (b = 0; b < 200; b++) {
            for (i = 0; i < BLK; i++) {
                pl[i] = 0.3f * noise(); pr[i] = 0.3f * noise(); mll[i] = 0.3f * noise(); mlr[i] = 0.3f * noise();
                hist_l[(n + i) % (BLK * 4)] = pl[i] + mll[i];
                hist_r[(n + i) % (BLK * 4)] = pr[i] + mlr[i];
            }
            master_process(ms, pl, pr, mll, mlr, ol2, or2, BLK);
            for (i = 0; i < BLK; i++) {
                int t0 = n + i - 64;                               /* the limiter looks 64 samples ahead */
                if (t0 >= 0)
                    ok &= ol2[i] == hist_l[t0 % (BLK * 4)] && or2[i] == hist_r[t0 % (BLK * 4)];
            }
            n += BLK;
        }
        check("EQ flat (64): bit-transparent (drums + melodic, 64 samples late)", ok);
        /* the EQ set: the bands move */
        {
            float lo0 = 0.0f, lo1 = 0.0f, hi0 = 0.0f, hi1 = 0.0f;
            int pass;
            for (pass = 0; pass < 2; pass++) {
                master_set(ms, MS_EQ_LO, pass ? 127 : 64);
                master_set(ms, MS_EQ_HI, pass ? 0 : 64);
                for (b = 0; b < 120; b++) {
                    for (i = 0; i < BLK; i++) {
                        pl[i] = pr[i] = 0.2f * fm_sin_turns((float)(b * BLK + i) * (60.0f / SR));
                        mll[i] = mlr[i] = 0.0f;
                    }
                    master_process(ms, pl, pr, mll, mlr, ol2, or2, BLK);
                    if (b >= 60)
                        for (i = 0; i < BLK; i++)
                            *(pass ? &lo1 : &lo0) += ol2[i] * ol2[i];
                }
                for (b = 0; b < 120; b++) {
                    for (i = 0; i < BLK; i++) {
                        pl[i] = pr[i] = 0.2f * fm_sin_turns((float)(b * BLK + i) * (10000.0f / SR));
                        mll[i] = mlr[i] = 0.0f;
                    }
                    master_process(ms, pl, pr, mll, mlr, ol2, or2, BLK);
                    if (b >= 60)
                        for (i = 0; i < BLK; i++)
                            *(pass ? &hi1 : &hi0) += ol2[i] * ol2[i];
                }
            }
            snprintf(name, sizeof name, "EQ low 127, high 0: low +12 dB (%.1f dB), high -12 dB (%.1f dB)",
                     (double)(10.0f * 0.30103f * fm_log2f(lo1 / lo0)), (double)(10.0f * 0.30103f * fm_log2f(hi1 / hi0)));
            check(name, lo1 > lo0 * 10.0f && lo1 < lo0 * 20.0f && hi1 < hi0 * 0.1f && hi1 > hi0 * 0.05f);
        }
        MS_INIT();
        {   /* the limiter: a signal at 4x full scale never passes 1.0 */
            float pk = 0.0f;
            master_set(ms, MS_LEVEL, 127);
            for (b = 0; b < 400; b++) {
                for (i = 0; i < BLK; i++) {
                    pl[i] = pr[i] = 2.0f * noise();
                    mll[i] = mlr[i] = 2.0f * ((b & 8) ? 1.0f : -1.0f);
                }
                master_process(ms, pl, pr, mll, mlr, ol2, or2, BLK);
                for (i = 0; i < BLK; i++) {
                    ok &= ol2[i] == ol2[i];
                    pk = fm_maxf(pk, fm_maxf(fm_fabsf(ol2[i]), fm_fabsf(or2[i])));
                }
            }
            snprintf(name, sizeof name, "limiter on a 4x signal: peak %.3f, no NaN", (double)pk);
            check(name, ok && pk <= 1.0f);
        }
        MS_INIT();
        {   /* CLIP (upstream's 2597a49, d16ef2e, f956e9e): 0 is the master as it was; 127 on a sine knees it, no DC;
             * the drive glides; a new master takes its first drive at once; the meter reads the knee's depth */
            static float cl[BLK], cr[BLK], ml[BLK], mr[BLK], z[BLK], o1[BLK], o2[BLK];
            enum { NF = 4096 };
            static float dc_g[NF];
            uint32_t h0 = 0, h1 = 0;
            float pk = 0.0f, pk0 = 0.0f, sum = 0.0f, ph = 0.0f;
            int pass, f, nper = 0;
            for (pass = 0; pass < 2; pass++) {       /* byte 3 never set, against set to 0: the same bits */
                uint32_t *h = pass ? &h1 : &h0;
                MS_INIT();
                if (pass)
                    master_set(ms, MS_CLIP, 0);
                rng = 777;
                *h = 2166136261u;
                for (b = 0; b < 300; b++) {
                    for (i = 0; i < BLK; i++) {
                        cl[i] = 0.9f * noise(); cr[i] = 0.9f * noise(); ml[i] = 0.9f * noise(); mr[i] = 0.9f * noise();
                    }
                    master_process(ms, cl, cr, ml, mr, o1, o2, BLK);
                    for (i = 0; i < BLK; i++) {
                        uint32_t u, v;
                        memcpy(&u, &o1[i], 4);
                        memcpy(&v, &o2[i], 4);
                        *h = ((*h ^ u) * 16777619u ^ v) * 16777619u;
                    }
                }
            }
            snprintf(name, sizeof name, "CLIP 0: the master bit for bit as before (%08X, %08X)", h0, h1);
            check(name, h0 == h1);
            MS_INIT();                               /* a full-scale-ish sine through the drive and the knee */
            master_set(ms, MS_CLIP, 127);
            memset(z, 0, sizeof z);
            for (b = 0; b < 1000; b++) {
                for (i = 0; i < BLK; i++) {
                    ph += 441.0f / SR;               /* 100 periods in 1000 blocks: whole periods summed */
                    if (ph >= 1.0f)
                        ph -= 1.0f;
                    ml[i] = mr[i] = 0.4f * fm_sin_turns(ph);
                }
                master_process(ms, z, z, ml, mr, o1, o2, BLK);
                if (b >= 500)
                    for (i = 0; i < BLK; i++) {
                        pk = fm_maxf(pk, fm_maxf(fm_fabsf(o1[i]), fm_fabsf(o2[i])));
                        sum += o1[i];
                        nper++;
                    }
            }
            snprintf(name, sizeof name, "CLIP 127 on a 0.4 sine: peak %.3f in the knee (0.7 .. 0.8), mean %+.5f (no DC)",
                     (double)pk, (double)(sum / (float)nper));
            check(name, pk > 0.7f && pk <= 0.8f + 1e-4f && fm_fabsf(sum / (float)nper) < 1e-3f);
            for (pass = 0; pass < 3; pass++) {       /* full scale at 127; a 0.6 sine at 0 and at 127 (the knee's work) */
                MS_INIT();
                master_set(ms, MS_CLIP, pass == 0 ? 0 : 127);
                pk = 0.0f;
                for (b = 0; b < 400; b++) {
                    for (i = 0; i < BLK; i++) {
                        ph += 441.0f / SR;
                        if (ph >= 1.0f)
                            ph -= 1.0f;
                        ml[i] = mr[i] = (pass == 2 ? 1.0f : 0.6f) * fm_sin_turns(ph);
                    }
                    master_process(ms, z, z, ml, mr, o1, o2, BLK);
                    for (i = 0; i < BLK; i++)
                        pk = fm_maxf(pk, fm_maxf(fm_fabsf(o1[i]), fm_fabsf(o2[i])));
                }
                if (pass == 0)
                    pk0 = pk;
                else if (pass == 1) {
                    snprintf(name, sizeof name, "CLIP 127 on a 0.6 sine: peak %.3f, up from %.3f at 0, into the knee's 0.8",
                             (double)pk, (double)pk0);
                    check(name, pk0 > 0.59f && pk0 < 0.61f && pk > 0.75f && pk <= 0.8f + 1e-4f);
                } else {
                    snprintf(name, sizeof name, "CLIP 127 on a full-scale sine: peak %.4f, not over the soft ceiling", (double)pk);
                    check(name, pk <= 1.0f && pk > 0.5f);
                }
            }
            {   /* the knee's and the ceiling's curves: the cheap rational x (27 + x^2) / (27 + 9 x^2), 1 from x = 3, for
                 * tanh (cheap on the hot path); its worst miss 2.35e-2 of the unit curve, so 0.3 x that
                 * at the knee's output and 0.11 x that at the ceiling's. The wrappers are the master's own inline curves */
                int kk, kok = 1, cok = 1, sok = 1, eok = 1;
                double kerr = 0.0, cerr = 0.0;
                for (kk = 0; kk <= 3000; kk++) {
                    float a = (float)kk * 0.001f;
                    double ref = a <= 0.5f ? (double)a : 0.5 + 0.3 * tanh(((double)a - 0.5) / 0.3);
                    double e = fabs((double)fx_host_clip_knee(a) - ref);
                    kerr = e > kerr ? e : kerr;
                    kok &= e <= 0.3 * 2.4e-2;
                    sok &= fx_host_clip_knee(-a) == -fx_host_clip_knee(a);
                    if (a <= 0.5f)
                        eok &= fx_host_clip_knee(a) == a;
                    if (a >= 1.4f)
                        eok &= fx_host_clip_knee(a) == 0.8f && fx_host_clip_knee(-a) == -0.8f;
                    ref = a <= 0.89f ? (double)a : 0.89 + 0.11 * tanh(((double)a - 0.89) * 9.0);
                    e = fabs((double)fx_host_soft_ceiling(a) - ref);
                    cerr = e > cerr ? e : cerr;
                    cok &= e <= 0.11 * 2.4e-2;
                    sok &= fx_host_soft_ceiling(-a) == -fx_host_soft_ceiling(a);
                    if (a <= 0.89f)
                        eok &= fx_host_soft_ceiling(a) == a;
                    if (a >= 0.89f + 3.0f / 9.0f + 1e-6f)
                        eok &= fx_host_soft_ceiling(a) == 1.0f && fx_host_soft_ceiling(-a) == -1.0f;
                }
                snprintf(name, sizeof name, "the knee's curve: within %.4f of 0.5 + 0.3 tanh (bound %.4f), the ceiling's %.4f (%.4f)",
                         kerr, 0.3 * 2.4e-2, cerr, 0.11 * 2.4e-2);
                check(name, kok && cok && kerr > 0.3 * 1.5e-2 && cerr > 0.11 * 1.5e-2);   /* (and it is the rational: tanh would miss by ~0) */
                check("the knee flat to 0.5, exactly 0.8 from 1.4; the ceiling flat to 0.89, exactly 1.0 from 1.223", eok);
                check("the knee and the ceiling are odd", sok);
            }
            {   /* the A3 minor: a 0.3 sine at CLIP 127 (pre-knee peak ~0.75) comes out knee-bent ~0.68, where the limiter alone passes ~0.75 */
                float pk3 = 0.0f;
                MS_INIT();
                master_set(ms, MS_CLIP, 127);
                for (b = 0; b < 400; b++) {
                    for (i = 0; i < BLK; i++) {
                        ph += 441.0f / SR;
                        if (ph >= 1.0f)
                            ph -= 1.0f;
                        ml[i] = mr[i] = 0.3f * fm_sin_turns(ph);
                    }
                    master_process(ms, z, z, ml, mr, o1, o2, BLK);
                    for (i = 0; i < BLK; i++)
                        pk3 = fm_maxf(pk3, fm_maxf(fm_fabsf(o1[i]), fm_fabsf(o2[i])));
                }
                snprintf(name, sizeof name, "CLIP 127 on a 0.3 sine: peak %.3f in the knee (0.64 .. 0.72), not the 0.75 of the limiter alone",
                         (double)pk3);
                check(name, pk3 > 0.64f && pk3 < 0.72f);
            }
            /* the drive's own gain, read on a DC of 0.1 (flat under the knee's 0.5; the limiter's 64 samples late) */
            for (pass = 0; pass < 3; pass++) {
                const float tgt = 2.5119f;           /* 2^(127 * 1.3288 / 127): +8 dB */
                float g1;
                MS_INIT();
                master_set(ms, MS_CLIP, pass == 0 ? 127 : pass == 1 ? 64 : 0);   /* (pass 0: a new master's first drive) */
                for (b = 0; b < NF / BLK; b++) {
                    for (i = 0; i < BLK; i++)
                        ml[i] = mr[i] = 0.1f;
                    master_process(ms, z, z, ml, mr, o1, o2, BLK);
                    for (i = 0; i < BLK; i++)
                        dc_g[b * BLK + i] = o1[i] * 10.0f;
                }
                if (pass == 0) {
                    snprintf(name, sizeof name, "CLIP: a new master takes its first drive at once (%.4f of %.4f)",
                             (double)dc_g[70], (double)tgt);
                    check(name, fm_fabsf(dc_g[70] - tgt) < 0.01f * tgt && fm_fabsf(dc_g[3000] - tgt) < 0.01f * tgt);
                } else if (pass == 1) {              /* a turn 64 -> 127 after the settle: ~10 ms */
                    float g0 = dc_g[NF - 1];
                    for (f = 0; f < NF / BLK; f++) {
                        if (f == 0)
                            master_set(ms, MS_CLIP, 127);
                        for (i = 0; i < BLK; i++)
                            ml[i] = mr[i] = 0.1f;
                        master_process(ms, z, z, ml, mr, o1, o2, BLK);
                        for (i = 0; i < BLK; i++)
                            dc_g[f * BLK + i] = o1[i] * 10.0f;
                    }
                    g1 = (dc_g[441 + 64] - g0) / (tgt - g0);   /* (the line's 64 samples: out[k + 64] is the drive at k) */
                    snprintf(name, sizeof name,
                             "CLIP turned 64 -> 127: %.0f %% of the way at 100 frames, %.0f %% at 441 (~10 ms), %.1f %% off at 2500",
                             (double)((dc_g[100 + 64] - g0) / (tgt - g0) * 100.0f), (double)(g1 * 100.0f),
                             (double)(fm_fabsf(dc_g[2500 + 64] - tgt) / tgt * 100.0f));
                    check(name, g0 < tgt * 0.7f && (dc_g[100 + 64] - g0) / (tgt - g0) < 0.3f && g1 > 0.5f && g1 < 0.75f &&
                                fm_fabsf(dc_g[2500 + 64] - tgt) < 0.01f * tgt && dc_g[10 + 64] > g0 - 1e-6f);
                } else {                             /* off from a drive: down to unity, the stage then skipped */
                    snprintf(name, sizeof name, "CLIP 0 on a new master: the gain is unity (%.4f)", (double)dc_g[3000]);
                    check(name, fm_fabsf(dc_g[3000] - 1.0f) < 1e-4f);
                }
            }
            {   /* the meter: 0 under the knee's 0.5, 1 at its 0.8, half in ~130 ms (once a 256-frame block) */
                float d0, d1, d2, d;
                int k;
                MS_INIT();
                master_set(ms, MS_CLIP, 127);
                for (b = 0; b < 8; b++) {
                    for (i = 0; i < BLK; i++)
                        ml[i] = mr[i] = 0.1f;
                    master_process(ms, z, z, ml, mr, o1, o2, BLK);
                }
                d0 = master_clip_depth(ms);          /* 0.1 x 2.5 = 0.25: untouched */
                for (b = 0; b < 8; b++) {
                    for (i = 0; i < BLK; i++)
                        ml[i] = mr[i] = 1.0f;
                    master_process(ms, z, z, ml, mr, o1, o2, BLK);
                }
                d1 = master_clip_depth(ms);          /* the knee's ceiling */
                d2 = d1;
                d = 0.0f;
                for (k = 1; k <= 40 && d2 > 0.5f; k++) {
                    for (b = 0; b < 4; b++) {
                        for (i = 0; i < BLK; i++)
                            ml[i] = mr[i] = 0.0f;
                        master_process(ms, z, z, ml, mr, o1, o2, BLK);
                    }
                    d2 = master_clip_depth(ms);
                    d = (float)k * 256.0f * 1000.0f / SR;
                }
                snprintf(name, sizeof name, "CLIP's meter: %.3f under the knee, %.4f at its ceiling, half in %.0f ms",
                         (double)d0, (double)d1, (double)d);
                check(name, d0 == 0.0f && d1 > 0.999f && d > 100.0f && d < 160.0f);
            }
        }
        MS_INIT();
        {   /* the compressor at 100: a loud sine is pulled down, the meter shows it */
            float g0 = 0.0f, g1 = 0.0f;
            master_set(ms, MS_COMP, 100);
            for (b = 0; b < 400; b++) {
                for (i = 0; i < BLK; i++) {
                    pl[i] = pr[i] = 0.0f;
                    mll[i] = mlr[i] = 0.5f * fm_sin_turns((float)(b * BLK + i) * (200.0f / SR));
                }
                master_process(ms, pl, pr, mll, mlr, ol2, or2, BLK);
                if (b >= 300)
                    for (i = 0; i < BLK; i++)
                        g1 += ol2[i] * ol2[i];
            }
            snprintf(name, sizeof name, "compressor 100 on a -6 dB sine: %.1f dB of reduction shown", (double)master_gr_db(ms));
            check(name, master_gr_db(ms) > 3.0f);
            master_set(ms, MS_COMP, 0);
            for (b = 0; b < 400; b++) {
                for (i = 0; i < BLK; i++) {
                    pl[i] = pr[i] = 0.0f;
                    mll[i] = mlr[i] = 0.05f * fm_sin_turns((float)(b * BLK + i) * (200.0f / SR));
                }
                master_process(ms, pl, pr, mll, mlr, ol2, or2, BLK);
                if (b >= 300)
                    for (i = 0; i < BLK; i++)
                        g0 += ol2[i] * ol2[i];
            }
            master_set(ms, MS_COMP, 100);
            g1 = 0.0f;
            for (b = 0; b < 400; b++) {
                for (i = 0; i < BLK; i++) {
                    pl[i] = pr[i] = 0.0f;
                    mll[i] = mlr[i] = 0.05f * fm_sin_turns((float)(b * BLK + i) * (200.0f / SR));
                }
                master_process(ms, pl, pr, mll, mlr, ol2, or2, BLK);
                if (b >= 300)
                    for (i = 0; i < BLK; i++)
                        g1 += ol2[i] * ol2[i];
            }
            check("compressor 100 lifts a quiet signal (makeup)", g1 > g0 * 2.0f);
        }
        {   /* group levels: perc at 0 mutes the percussion group */
            float e = 0.0f;
            MS_INIT();
            master_set(ms, MS_PERC, 0);
            for (b = 0; b < 200; b++) {
                for (i = 0; i < BLK; i++) {
                    pl[i] = pr[i] = 0.3f * noise();
                    mll[i] = mlr[i] = 0.0f;
                }
                master_process(ms, pl, pr, mll, mlr, ol2, or2, BLK);
                if (b >= 150)                                      /* the level glides ~10 ms, then lands */
                    for (i = 0; i < BLK; i++)
                        e += ol2[i] * ol2[i];
            }
            check("perc level 0 silences the percussion group (after its glide)", e == 0.0f);
        }
        {   /* PUMP (X0X's): a kick ducks the mix by the depth and swells back over the release */
            static float g[700], g2[700];
            static float ref_l[200 * BLK], ref_r[200 * BLK];
            int same = 1;
            float d, d2, at;
            /* depth 0 (a new project's): a hit changes nothing, sample for sample, at the compressor's 30 too */
            for (int c = 0; c < 2; c++) {
                MS_INIT();
                master_set(ms, MS_COMP, 30);
                rng = 777;
                for (b = 0; b < 200; b++) {
                    if (c && b % 20 == 3)
                        for (int s2 = 0; s2 < NPB; s2++)
                            master_key(ms, s2, 127, s2 == PB_KICK);
                    for (i = 0; i < BLK; i++) {
                        pl[i] = 0.3f * noise(); pr[i] = 0.3f * noise(); mll[i] = 0.3f * noise(); mlr[i] = 0.3f * noise();
                    }
                    master_process(ms, pl, pr, mll, mlr, ol2, or2, BLK);
                    for (i = 0; i < BLK; i++) {
                        if (!c) {
                            ref_l[b * BLK + i] = ol2[i];
                            ref_r[b * BLK + i] = or2[i];
                        } else
                            same &= ol2[i] == ref_l[b * BLK + i] && or2[i] == ref_r[b * BLK + i];
                    }
                }
            }
            check("pump 0: hits change nothing (bit-identical, compressor at 30)", same);
            /* 24 dB (127), accent off, by the kick, the compressor off: down 24 dB within ~30 ms, back with the
             * release (107 ms: a third of the dip left after one time constant), whole after ~0.7 s */
            MS_INIT();
            master_set(ms, MS_PUMP, 127);
            master_set(ms, MS_PUMP_ACC, 0);
            pump_trace(g, 700, 20, -1, PB_KICK, 64);
            d = trace_min(g, 20, 60);
            for (b = 20; b < 700 && g[b] > -21.6f; b++)    /* (block 0 is the limiter's lookahead: silence) */
                ;
            at = (float)(b - 20) * (float)BLK * 1000.0f / SR;
            snprintf(name, sizeof name, "pump 24 dB: a kick ducks %.1f dB, 90 %% of it in %.0f ms", (double)-d, (double)at);
            check(name, d < -23.0f && d > -24.5f && at < 45.0f && trace_min(g, 2, 20) > -0.01f);
            for (b = 20; b < 700 && g[b] > d + 0.01f; b++)
                ;
            {
                int tb = b + (int)(master_pump_ms(MS_PUMP_REL_DEF) * 0.001f * SR / BLK + 0.5f);
                snprintf(name, sizeof name, "  release 107 ms: %.1f dB of the dip left one time constant on", (double)-g[tb]);
                check(name, g[tb] < -6.5f && g[tb] > -11.0f);
                snprintf(name, sizeof name, "  swelled back: %.2f dB after 0.8 s", (double)-g[20 + (int)(0.8f * SR / BLK)]);
                check(name, g[20 + (int)(0.8f * SR / BLK)] > -0.1f);
            }
            /* a longer release swells back slower */
            MS_INIT();
            master_set(ms, MS_PUMP, 127);
            master_set(ms, MS_PUMP_ACC, 0);
            master_set(ms, MS_PUMP_REL, 100);
            pump_trace(g2, 700, 20, -1, PB_KICK, 64);
            snprintf(name, sizeof name, "  release %.0f ms: %.1f dB left at 300 ms (107 ms: %.1f)", (double)master_pump_ms(100),
                     (double)-g2[20 + (int)(0.3f * SR / BLK)], (double)-g[20 + (int)(0.3f * SR / BLK)]);
            check(name, g2[20 + (int)(0.3f * SR / BLK)] < g[20 + (int)(0.3f * SR / BLK)] - 3.0f);
            /* accent on: a soft hit pumps less than a full one (0.5 .. 1 of the depth) */
            MS_INIT();
            master_set(ms, MS_PUMP, 127);
            pump_trace(g, 100, 10, -1, PB_KICK, 127);
            MS_INIT();
            master_set(ms, MS_PUMP, 127);
            pump_trace(g2, 100, 10, -1, PB_KICK, 40);
            d = trace_min(g, 10, 60);
            d2 = trace_min(g2, 10, 60);
            snprintf(name, sizeof name, "  accent: velocity 127 ducks %.1f dB, 40 ducks %.1f dB", (double)-d, (double)-d2);
            check(name, d < -23.0f && d2 > -17.5f && d2 < -15.0f);
            /* 12 dB (64) by track 3: the kick and track 2 leave it, track 3 ducks it 12 dB, the metronome not */
            MS_INIT();
            master_set(ms, MS_PUMP, 64);
            master_set(ms, MS_PUMP_BY, PB_T1 + 2);
            pump_trace(g, 60, 10, 30, PB_KICK, 127);
            d = trace_min(g, 2, 60);
            pump_trace(g, 60, 10, 30, PB_T1 + 1, 127);
            d = fm_minf(d, trace_min(g, 2, 60));
            pump_trace(g, 60, 10, 30, PB_METRO, 127);
            d = fm_minf(d, trace_min(g, 2, 60));
            pump_trace(g2, 60, 10, -1, PB_T1 + 2, 127);
            d2 = trace_min(g2, 10, 60);
            snprintf(name, sizeof name, "  pump by T3: others %.2f dB, T3 %.1f dB (12.1)", (double)d, (double)d2);
            check(name, d > -0.01f && d2 < -11.5f && d2 > -12.5f);
            check("  the duck shown (master_pump_db)", master_pump_db(ms) > 1.0f);
            {   /* a kit's hit keys it: the drums (the kick itself) not ducked, the melodic group ducked; a melodic
                 * track's note: the drums ducked too */
                static float zz[BLK], dd[BLK], o1[BLK], o2[BLK];
                float lo_k = 1e9f, lo_m = 1e9f;
                for (int pass = 0; pass < 2; pass++) {
                    MS_INIT();
                    master_set(ms, MS_PUMP, 127);
                    master_set(ms, MS_PUMP_ACC, 0);
                    if (pass)
                        master_set(ms, MS_PUMP_BY, PB_T1 + 1);
                    for (b = 0; b < 60; b++) {
                        if (b == 20)
                            master_key(ms, pass ? PB_T1 + 1 : PB_KICK, 127, !pass);
                        for (i = 0; i < BLK; i++)
                            zz[i] = 0.0f, dd[i] = 0.1f;
                        master_process(ms, dd, dd, zz, zz, o1, o2, BLK);
                        for (i = 0; i < BLK; i++)
                            if (b > 20)
                                *(pass ? &lo_m : &lo_k) = fm_minf(pass ? lo_m : lo_k, o1[i]);
                    }
                }
                snprintf(name, sizeof name, "  a kit's hit leaves the drums whole (%.2f), a melodic note ducks them (%.3f)",
                         (double)lo_k, (double)lo_m);
                check(name, lo_k > 0.099f && lo_m < 0.02f);
            }
            /* with the compressor: the pump adds to its reduction */
            MS_INIT();
            master_set(ms, MS_COMP, 60);
            pump_trace(g, 60, -1, -1, PB_KICK, 127);
            master_set(ms, MS_PUMP, 127);
            pump_trace(g2, 60, 10, -1, PB_KICK, 127);
            snprintf(name, sizeof name, "  under the compressor: %.1f dB, with a kick %.1f dB", (double)g[59],
                     (double)trace_min(g2, 10, 60));
            check(name, trace_min(g2, 10, 60) < g[59] - 18.0f);
        }
    }

    printf("-- Master FX: the master's slot through the one runner, tape's wow in a pool block\n");
    {
        /* the slot is the engine's (mst_slot_set), bound with master_slot; the master calls efx_slot_run on its pair after
         * the EQ. A tape with a pool block sounds (its wow and its curve: not the dry samples) and is steady; with its
         * memory not yet cleared, or with no slot bound, the master is the colour-off master of before, sample for sample.
         * The off digest is the bus the master made before the colour left it (the same input, 200 blocks, both channels) */
        uint32_t tape, tape2, samp, chor, uncl, none, off;
        tape = slot_digest(EF_TAPE, 1);
        tape2 = slot_digest(EF_TAPE, 1);
        samp = slot_digest(EF_SAMPLER, 1);
        chor = slot_digest(EF_CHORUS, 1);
        uncl = slot_digest(EF_TAPE, 0);
        off = slot_digest(EF_OFF, 1);
        none = slot_digest(-1, 1);
        snprintf(name, sizeof name, "  no slot bound: the bus as it was with the colour off, 0x%08x (was 0x11b67bb1)", none);
        check(name, none == 0x11b67bb1u);
        check("  a slot holding nothing is the same samples", off == none);
        check("  a tape on a pool block sounds: its samples are not the dry ones", tape != none);
        check("  and it is steady (two runs, one digest)", tape == tape2);
        check("  a sampler (no memory of its own) and a chorus sound too", samp != none && chor != none && samp != tape);
        check("  a tape whose block the pool has not cleared passes dry, sample for sample", uncl == none);
    }

    printf("-- the reverb's SPU modes\n");
    {
        int ok = 1;
        for (t = FXT_REVERB + RV_ROOM; t < NFXPICK; t++) {   /* each decays (the chaos echo: at decay 0) */
            uint8_t kn[4] = {RV_SPU_DEFAULT[0], RV_SPU_DEFAULT[1], RV_SPU_DEFAULT[2], RV_SPU_DEFAULT[3]};
            int chaos = t == FXT_REVERB + RV_CHAOS_ECHO;
            float pk = 0.0f;
            if (chaos)
                kn[1] = 0;
            run_fx(t, kn, &r, 0);
            for (b = 0; b < 20 * SR / BLK; b++) {             /* 20 s of silence: it empties */
                memset(in, 0, sizeof in);
                memset(ol, 0, sizeof ol);
                memset(orr, 0, sizeof orr);
                fx_process(fx, in, ol, orr, BLK);
            }
            for (i = 0; i < BLK; i++)
                pk = fm_maxf(pk, fm_fabsf(ol[i]) + fm_fabsf(orr[i]));
            snprintf(name, sizeof name, "  %-10s after the burst %6.1f dB, a second on %6.1f dB, 20 s on %s", fx_pick_name(t),
                     (double)db(r.rms_after), (double)db(r.rms_end), pk < 1e-5f ? "silent" : "NOT silent");
            check(name, !r.nan && r.peak < 4.0f && r.rms_after > 0.001f && r.rms_end < r.rms_after * (chaos ? 0.5f : 0.9f) &&
                        pk < 1e-5f);
        }
        {   /* the chaos echo at its own decay: almost endless, still bounded */
            static const uint8_t kn[4] = {127, 127, 64, 0};
            float pk = 0.0f;
            fx_init(fx, dly_l, dly_r, rv);
            fx_set(fx, FXT_REVERB + RV_CHAOS_ECHO, kn);
            for (b = 0; b < 30 * SR / BLK; b++) {
                for (i = 0; i < BLK; i++)
                    in[i] = b * BLK + i < SR ? 0.5f * noise() : 0.0f;
                memset(ol, 0, sizeof ol);
                memset(orr, 0, sizeof orr);
                fx_process(fx, in, ol, orr, BLK);
                for (i = 0; i < BLK; i++) {
                    ok &= ol[i] == ol[i] && orr[i] == orr[i];
                    pk = fm_maxf(pk, fm_maxf(fm_fabsf(ol[i]), fm_fabsf(orr[i])));
                }
            }
            snprintf(name, sizeof name, "  chaos echo at decay 127, 30 s: peak %.2f, no NaN", (double)pk);
            check(name, ok && pk < 4.0f);
        }
        {   /* size: the hall's tail later at x4 (the console's) than at x1 (psxverb's) */
            static const uint8_t k0[4] = {0, 64, 64, 0}, k1[4] = {127, 64, 64, 0};
            float c0 = centre_time(FXT_REVERB + RV_HALL, k0), c1 = centre_time(FXT_REVERB + RV_HALL, k1);
            snprintf(name, sizeof name, "  hall size 0 -> 127: the energy's centre %.3f s -> %.3f s", (double)c0, (double)c1);
            check(name, c1 > c0 * 2.0f);
        }
        {   /* damp darkens the tail */
            static const uint8_t k0[4] = {127, 64, 64, 0}, k1[4] = {127, 64, 64, 127};
            float br[2];
            impulse(FXT_REVERB + RV_STUDIO_L, k0, imp_l, imp_r, SR);
            br[0] = bright(imp_l, 4410, SR);
            impulse(FXT_REVERB + RV_STUDIO_L, k1, imp_l, imp_r, SR);
            br[1] = bright(imp_l, 4410, SR);
            snprintf(name, sizeof name, "  studio L damp 0 -> 127: the tail darker (%.4f -> %.4f)", (double)br[0], (double)br[1]);
            check(name, br[1] < br[0] * 0.7f);
        }
        {   /* another mode mid-tail: the area emptied, the new one starts quiet */
            static const uint8_t kn[4] = {127, 64, 64, 0};
            float pk = 0.0f;
            run_fx(FXT_REVERB + RV_HALL, kn, &r, 0);
            fx_set(fx, FXT_REVERB + RV_ROOM, kn);
            for (b = 0; b < 100; b++) {
                memset(in, 0, sizeof in);
                memset(ol, 0, sizeof ol);
                memset(orr, 0, sizeof orr);
                fx_process(fx, in, ol, orr, BLK);
                for (i = 0; i < BLK; i++)
                    pk = fm_maxf(pk, fm_fabsf(ol[i]));
            }
            snprintf(name, sizeof name, "  hall -> room mid-tail: the room starts quiet (peak %.6f)", (double)pk);
            check(name, pk < 1e-4f);
        }
    }

    printf("-- the master filters: ours against upstream's fa088b9 (tests/host/mfilt_ref.c), bit for bit\n");
    {
        /* mfk: drums, melodic, mix, resonance (MS_DFILT .. MS_FRES, through master_set). ours is the master's group filter
         * and, for the mix, master_process's two passes; the reference is mfilt_ref's mf_* on the same inputs */
        enum { N = 64 };
        static float a_l[N * 4], a_r[N * 4], a_s1[N * 4], a_s2[N * 4], b_l[N * 4], b_r[N * 4], b_s1[N * 4], b_s2[N * 4];
        static ref_mf_t rf;
        int k, ok;
        struct { const char *what; int sends, quiet, sweep, res, longer; } C[] = {
            {"a pair", 0, 0, 0, 0, 0},
            {"a pair with loud sends", 1, 0, 0, 0, 0},
            {"quiet sends at rest, then a hit, then quiet", 1, 1, 0, 0, 0},
            {"a knob swept across the centre (the fade out, the new side in)", 1, 0, 1, 0, 0},
            {"a resonance turn", 1, 0, 0, 1, 0},
            {"a stretch longer than the plan, and pieces of one", 1, 0, 0, 0, 1},
        };
        for (k = 0; k < 2; k++) {                /* the drums' (with sends) and the melodic group's (the same, sends too) */
            for (t = 0; t < (int)(sizeof C / sizeof C[0]); t++) {
                int blk;
                ok = 1;
                MS_INIT();
                ref_mf_init(&rf);
                mfk[0] = mfk[1] = mfk[2] = 64;
                mfk[3] = 40;
                for (blk = 0; blk < 300; blk++) {
                    int n = C[t].longer ? (blk % 3 == 0 ? 2 * N : N) : N;   /* (the block's plan is N: 2N outruns it) */
                    int lo = 0;
                    mfk[k] = (uint8_t)(blk < 150 ? 40 : 100);
                    if (C[t].sweep)
                        mfk[k] = (uint8_t)(blk < 100 ? 30 : blk < 130 ? 64 : 98);
                    if (C[t].res)
                        mfk[3] = (uint8_t)((blk * 5) % 128);
                    for (i = 0; i < n; i++) {
                        const int hit = C[t].quiet ? (blk % 40 == 20 && i < 8) : 1;
                        a_l[i] = b_l[i] = 0.3f * noise();
                        a_r[i] = b_r[i] = 0.3f * noise();
                        a_s1[i] = b_s1[i] = C[t].sends && hit ? 0.2f * noise() : 0.0f;
                        a_s2[i] = b_s2[i] = C[t].sends && hit ? 0.2f * noise() : 0.0f;
                    }
                    mfk_to(ms);
                master_filters_block(ms, N);
                    ref_filters_block(&rf, mfk, N);
                    while (lo < n) {              /* (a long stretch whole, else in pieces of 24 at times) */
                        int e = C[t].longer && blk % 3 == 1 ? (n - lo > 24 ? lo + 24 : n) : n;
                        float *s1 = C[t].sends ? a_s1 + lo : 0, *s2 = C[t].sends ? a_s2 + lo : 0;
                        float *r1 = C[t].sends ? b_s1 + lo : 0, *r2 = C[t].sends ? b_s2 + lo : 0;
                        master_group_filter(ms, k, a_l + lo, a_r + lo, s1, s2, (uint32_t)(e - lo));
                        ref_group_filter(&rf, mfk, k, b_l + lo, b_r + lo, r1, r2, (uint32_t)(e - lo));
                        lo = e;
                    }
                    ok &= !memcmp(a_l, b_l, sizeof(float) * (size_t)n) && !memcmp(a_r, b_r, sizeof(float) * (size_t)n) &&
                          !memcmp(a_s1, b_s1, sizeof(float) * (size_t)n) && !memcmp(a_s2, b_s2, sizeof(float) * (size_t)n);
                }
                snprintf(name, sizeof name, "mfilt_identity %s: %s", k ? "melodic" : "drums", C[t].what);
                check(name, ok);
            }
        }
        {   /* the mix's: master_process's two passes against the reference on the pair, the compressor and the level
             * at rest (unity here), CLIP off; the reference's pair into a second master with its mix filter off */
            static uint8_t msb2[MASTER_BYTES] __attribute__((aligned(8)));
            master_t *m2 = (master_t *)msb2;
            static float u_l[N], x_l[N], x_r[N], o1_l[N], o1_r[N], o2_l[N], o2_r[N], z[N];
            static const uint8_t V[6] = {40, 100, 64, 20, 98, 40};   /* the mix's knob over the run: LP, HP, off, ... */
            int moved = 0;
            ok = 1;
            MS_INIT();
            master_init(m2);
            ref_mf_init(&rf);
            mfk[0] = mfk[1] = 64;
            for (b = 0; b < 600; b++) {
                mfk[2] = V[b / 100];
                mfk[3] = (uint8_t)(b < 300 ? 70 : (b * 3) % 128);
                for (i = 0; i < N; i++) {
                    x_l[i] = 0.3f * noise();
                    x_r[i] = 0.3f * noise();
                    o1_l[i] = x_l[i];
                    o1_r[i] = x_r[i];
                    z[i] = 0.0f;
                    u_l[i] = x_l[i];
                }
                mfk_to(ms);
                master_filters_block(ms, N);
                master_process(ms, z, z, o1_l, o1_r, o1_l, o1_r, N);
                ref_filters_block(&rf, mfk, N);
                ref_mix_stage(&rf, mfk, x_l, x_r, N);
                {
                    const uint8_t was = mfk[2];
                    mfk[2] = 64;                         /* (the second master's own filter: off) */
                    mfk_to(m2);
                    master_process(m2, z, z, x_l, x_r, o2_l, o2_r, N);
                    mfk[2] = was;
                }
                ok &= !memcmp(o1_l, o2_l, sizeof o1_l) && !memcmp(o1_r, o2_r, sizeof o1_r);
                moved |= memcmp(x_l, u_l, sizeof x_l) != 0;
            }
            check("mfilt_identity mix: master_process's two passes (LP, HP, off, LP, HP, a resonance turn)", ok && moved);
        }
        {   /* the host's taps before the master's slot (host.c LOOM_MST raw / eq) on the mix path: what follows the slot (pass 1
             * and the mix's filter) still runs, so the tap is the device's bus at that point with the mix's filter on -- the
             * reference's filter on the pair, then a master with its filter off at the same tap, bit for bit; the hook ran
             * once a block (no miss) */
            static uint8_t msb2[MASTER_BYTES] __attribute__((aligned(8)));
            master_t *m2 = (master_t *)msb2;
            static float x_l[N], x_r[N], o1_l[N], o1_r[N], o2_l[N], o2_r[N], z[N];
            const uint32_t rng0 = rng;                       /* (its own noise: the checks after it keep theirs) */
            int stage;
            for (stage = 0; stage < 2; stage++) {
                const uint32_t miss0 = master_mix_miss, runs0 = master_mix_runs;
                int nz = 0;
                ok = 1;
                MS_INIT();
                master_init(m2);
                ref_mf_init(&rf);
                mfk[0] = mfk[1] = 64;
                mfk[3] = 70;
                fx_host_stage = stage;
                for (b = 0; b < 200; b++) {
                    mfk[2] = b < 100 ? 40 : 100;
                    for (i = 0; i < N; i++) {
                        x_l[i] = 0.3f * noise();
                        x_r[i] = 0.3f * noise();
                        o1_l[i] = x_l[i];
                        o1_r[i] = x_r[i];
                        z[i] = 0.0f;
                    }
                    mfk_to(ms);
                    master_filters_block(ms, N);
                    master_process(ms, z, z, o1_l, o1_r, o1_l, o1_r, N);
                    ref_filters_block(&rf, mfk, N);
                    ref_mix_stage(&rf, mfk, x_l, x_r, N);
                    {
                        const uint8_t was = mfk[2];
                        mfk[2] = 64;
                        mfk_to(m2);
                        master_process(m2, z, z, x_l, x_r, o2_l, o2_r, N);
                        mfk[2] = was;
                    }
                    ok &= !memcmp(o1_l, o2_l, sizeof o1_l) && !memcmp(o1_r, o2_r, sizeof o1_r);
                    nz |= o1_l[7] != 0.0f;
                }
                fx_host_stage = 9;
                snprintf(name, sizeof name, "mfilt_identity mix: the host's %s tap (before the slot) has the mix's filter, as the device's bus there",
                         stage ? "eq" : "raw");
                check(name, ok && nz && master_mix_miss == miss0 && master_mix_runs >= runs0 + 200);
            }
            rng = rng0;
        }
        {   /* control: a deliberately different reference must fail (the comparison is not vacuous) */
            static float c_l[N], c_r[N], d_l[N], d_r[N];
            int differ = 0;
            MS_INIT();
            ref_mf_init(&rf);
            mfk[0] = 40;
            mfk[1] = mfk[2] = 64;
            mfk[3] = 40;
            for (b = 0; b < 20; b++) {
                for (i = 0; i < N; i++)
                    c_l[i] = d_l[i] = c_r[i] = d_r[i] = 0.3f * noise();
                mfk_to(ms);
                master_filters_block(ms, N);
                ref_filters_block(&rf, mfk, N);
                master_group_filter(ms, 0, c_l, c_r, 0, 0, N);
                ref_group_filter(&rf, mfk, 0, d_l, d_r, 0, 0, N);
                d_l[3] *= 1.0f + 1.0f / 1048576.0f;                       /* (one sample off by 2^-20) */
                differ |= memcmp(c_l, d_l, sizeof c_l) != 0;
            }
            check("  (the control: a reference off by 2^-20 in one sample is caught)", differ);
        }
        {   /* the mix's filter with the compressor working and the level moving: pass 1 (mst_comp and
             * mst_level, run from the hook) stands where the core's own would, so this guards the order (fx.c names this test).
             * Each block, ours (the filter on, then fading out, then off) against a chain built from the core
             * alone: A (the filter off, the host's tap after the compressor and the level: its output is that stream, 64
             * samples behind), the frozen reference's filter on it, then B (the compressor off, the level at unity, the
             * same CLIP and limiter). B is one block behind ours, so B's output at block b is ours at block b-1. The
             * compressor's reduction shown is compared too (gr_view), and all of A's state (ms, g_lin, cr, the level's
             * glide) is in what B receives, block after block, the level turned between blocks. */
            static uint8_t msa[MASTER_BYTES] __attribute__((aligned(8))), msb2[MASTER_BYTES] __attribute__((aligned(8)));
            master_t *ma = (master_t *)msa, *mb = (master_t *)msb2;
            static float x_l[N], x_r[N], z[N], o_l[N], o_r[N], po_l[N], po_r[N], a_l[N], a_r[N], q_l[N], q_r[N];
            static const uint8_t V[8] = {64, 40, 100, 30, 64, 64, 64, 64};
            static const uint8_t LV[6] = {100, 80, 127, 100, 60, 100};
            const uint32_t rng0 = rng;                       /* (its own noise: the checks after it keep theirs) */
            int clip;
            for (clip = 0; clip < 2; clip++) {
                int ok = 1, nz = 0, moved = 0, gr_ok = 1;
                float grmax = 0.0f;
                uint8_t kprev[4] = {64, 64, 64, 0};
                MS_INIT();
                master_init(ma);
                master_init(mb);
                ref_mf_init(&rf);
                memset(z, 0, sizeof z);
                memset(po_l, 0, sizeof po_l);
                memset(po_r, 0, sizeof po_r);
                master_set(ms, MS_COMP, 100);
                master_set(ma, MS_COMP, 100);
                master_set(ms, MS_CLIP, clip ? 100 : 0);
                master_set(mb, MS_CLIP, clip ? 100 : 0);
                mfk[0] = mfk[1] = 64;
                for (b = 0; b < 600; b++) {
                    const uint8_t lv = LV[b / 100];
                    mfk[2] = b < 50 ? 64 : b < 330 ? V[1 + (b / 50) % 3] : 64;     /* on at 50, off from 330 (the fade out, then off) */
                    mfk[3] = (uint8_t)(b < 200 ? 50 : (b * 3) % 128);
                    master_set(ms, MS_LEVEL, lv);
                    master_set(ma, MS_LEVEL, lv);
                    for (i = 0; i < N; i++) {
                        const float g = (b % 40 < 6) ? 3.0f : 0.8f;    /* (bursts: the compressor works, the limiter too) */
                        x_l[i] = g * noise();
                        x_r[i] = g * noise();
                        o_l[i] = x_l[i];
                        o_r[i] = x_r[i];
                        a_l[i] = x_l[i];
                        a_r[i] = x_r[i];
                    }
                    {   /* ours (the filter's own mfk, the block's plan as the engine does it) */
                        uint8_t kcur[4];
                        memcpy(kcur, mfk, 4);
                        mfk_to(ms);
                master_filters_block(ms, N);
                        fx_host_stage = 9;
                        master_process(ms, z, z, o_l, o_r, o_l, o_r, N);
                        /* A: the compressor and the level alone (no filter: the knob read as off for it) */
                        mfk[2] = 64;
                        mfk_to(ma);
                        fx_host_stage = 3;
                        master_process(ma, z, z, a_l, a_r, q_l, q_r, N);
                        fx_host_stage = 9;
                        memcpy(mfk, kcur, 4);
                        if (b >= 1) {       /* (A's block b is the stream's block b-1: the filter on it with that block's knobs) */
                            ref_filters_block(&rf, kprev, N);
                            ref_mix_stage(&rf, kprev, q_l, q_r, N);
                            {
                                static float c_l[N], c_r[N];
                                const uint8_t was = mfk[2];
                                mfk[2] = 64;                 /* (B has no filter: its mode is never on) */
                                mfk_to(mb);
                                master_process(mb, z, z, q_l, q_r, c_l, c_r, N);
                                mfk[2] = was;
                                if (b >= 2) {                     /* (B's block b is ours at b-1) */
                                    ok &= !memcmp(c_l, po_l, sizeof c_l) && !memcmp(c_r, po_r, sizeof c_r);
                                    nz |= c_l[5] != 0.0f;
                                }
                            }
                        }
                        memcpy(kprev, kcur, 4);
                        memcpy(po_l, o_l, sizeof po_l);
                        memcpy(po_r, o_r, sizeof po_r);
                    }
                    if (mfk[2] != 64 && b >= 60)
                        moved = 1;
                    gr_ok &= master_gr_db(ms) == master_gr_db(ma);   /* (the reduction shown: pass 1's grmax) */
                    grmax = fm_maxf(grmax, master_gr_db(ma));
                }
                snprintf(name, sizeof name,
                         "mfilt_identity mix + compressor + moving level, CLIP %s: ours against the chain, bit for bit",
                         clip ? "on" : "off");
                check(name, ok && nz && moved);
                snprintf(name, sizeof name, "  its reduction shown equals the one-loop master's (largest %.1f dB: the compressor works)",
                         (double)grmax);
                check(name, gr_ok && grmax > 1.0f);
            }
            check("master_process_mix: the efx_slot_run hook ran exactly once on every mix-path block (none dropped), and the mix path ran", master_mix_runs > 0 && master_mix_miss == 0);
            rng = rng0;
        }
        mfk[0] = mfk[1] = mfk[2] = 64;
        mfk[3] = 0;
    }

    printf("-- the master filters' responses (upstream's checks, b41d5db / fdfddc0)\n");
    {
        rng = 1052824370u;                       /* (the noise's state as the eleven reverb modes left it: this section's
                                                  * pinned peaks were measured from there, and every mode added to the
                                                  * picks' loops above moves it -- 2026-12-18, shimmer and lush S) */
        static float hl[BLK * 4], hr[BLK * 4];
        static float pl[BLK], pr[BLK], mll[BLK], mlr[BLK], ol2[BLK], or2[BLK];
        int k;
        /* the master as the engine runs it: the drums' filter on their pair and sends, the melodic group's on its
         * pair, then the master (the mix's inside it) */
        #define MST_RUN(n) do { mfk_to(ms); master_group_filter(ms, MF_DRUMS, pl, pr, s1k, s2k, (uint32_t)(n)); \
                                master_group_filter(ms, MF_MEL, mll, mlr, 0, 0, (uint32_t)(n)); \
                                master_process(ms, pl, pr, mll, mlr, ol2, or2, (uint32_t)(n)); } while (0)
        for (k = 0; k < NMF; k++) {
            const char *wh = k == MF_DRUMS ? "drums" : k == MF_MEL ? "melodic" : "mix";
            float *s1k = 0, *s2k = 0;
            /* the dead zone (62..66), any resonance: bit-transparent; on and back: transparent again once faded */
            {
                static const int V[4] = {64, 62, 66, 64};
                int ok = 1, n = 0, j;
                MS_INIT();
                mfk[0] = mfk[1] = mfk[2] = 64;
                mfk[3] = 127;
                for (b = 0; b < 400; b++) {
                    j = b < 100 ? b / 25 : b < 200 ? -1 : 3;
                    mfk[k] = (uint8_t)(j < 0 ? 20 : V[j]);     /* (blocks 100..199: a low-pass, then 64) */
                    for (i = 0; i < BLK; i++) {
                        pl[i] = 0.3f * noise(); pr[i] = 0.3f * noise(); mll[i] = 0.3f * noise(); mlr[i] = 0.3f * noise();
                        hl[(n + i) % (BLK * 4)] = pl[i] + mll[i];
                        hr[(n + i) % (BLK * 4)] = pr[i] + mlr[i];
                    }
                    MST_RUN(BLK);
                    for (i = 0; i < BLK; i++) {
                        int t0 = n + i - 64;
                        if (t0 >= 0 && (b < 100 || b >= 260))      /* (60 blocks, 87 ms, to fade out) */
                            ok &= ol2[i] == hl[t0 % (BLK * 4)] && or2[i] == hr[t0 % (BLK * 4)];
                    }
                    n += BLK;
                }
                snprintf(name, sizeof name, "%s filter at 62..66 (res 127): bit-transparent; again once turned back", wh);
                check(name, ok);
            }
            /* tone responses: the output's RMS after 0.3 s of a sine (the bus at unity, the limiter never reached) */
            {
                #define TONE(v, r, hz, amp, send) mf_tone(k, v, r, hz, amp, send)
                float hz = master_filter_hz(48), pass = TONE(48, 0, hz * 0.125f, 0.1f, 0), at = TONE(48, 0, hz * 2.0f, 0.1f, 0);
                snprintf(name, sizeof name, "%s low-pass at 48 (%.0f Hz): an octave above %.1f dB (-15.9)", wh, (double)hz,
                         (double)(at - pass));
                check(name, fm_fabsf(at - pass + 15.9f) < 0.2f);
                hz = -master_filter_hz(80);
                pass = TONE(80, 0, hz * 8.0f, 0.1f, 0);
                at = TONE(80, 0, hz * 0.5f, 0.1f, 0);
                snprintf(name, sizeof name, "%s high-pass at 80 (%.0f Hz): an octave below %.1f dB (-12.3)", wh, (double)hz,
                         (double)(at - pass));
                check(name, fm_fabsf(at - pass + 12.3f) < 0.2f);
                {
                    float p0, pk;
                    hz = master_filter_hz(48);
                    pass = TONE(48, 0, hz * 0.125f, 0.1f, 0);
                    p0 = TONE(48, 127, hz * 0.125f, 0.1f, 0);
                    pk = TONE(48, 127, hz, 0.1f, 0);
                    snprintf(name, sizeof name, "  res 127: pass band %+.1f dB (-9.9), the cutoff %+.1f dB (+7.0)",
                             (double)(p0 - pass), (double)(pk - pass));
                    check(name, fm_fabsf(p0 - pass + 9.9f) < 0.2f && fm_fabsf(pk - pass - 7.0f) < 0.2f);
                }
                if (k == MF_DRUMS) {             /* their sends through it as their pair (the low-pass at 48) */
                    float h2 = master_filter_hz(48), sp = TONE(48, 0, h2 * 0.125f, 0.1f, 1),
                          sa = TONE(48, 0, h2 * 2.0f, 0.1f, 1);
                    snprintf(name, sizeof name, "  the drums' sends too: an octave above %.1f dB", (double)(sa - sp));
                    check(name, fm_fabsf(sa - sp + 15.9f) < 0.2f);
                }
            }
            /* full resonance on full-scale noise, the knob at its ends and swept across: no NaN, the peak */
            {
                float pk = 0.0f;
                int ok = 1;
                MS_INIT();
                mfk[0] = mfk[1] = mfk[2] = 64;
                mfk[3] = 127;
                master_set(ms, MS_LEVEL, 127);
                for (b = 0; b < 1400; b++) {
                    int v = b < 200 ? 0 : b < 400 ? 127 : (b * 7) % 255;
                    mfk[k] = (uint8_t)(v > 127 ? 255 - v : v);
                    for (i = 0; i < BLK; i++) {
                        pl[i] = pr[i] = noise();
                        mll[i] = noise();
                        mlr[i] = noise();
                    }
                    MST_RUN(BLK);
                    for (i = 0; i < BLK; i++) {
                        ok &= ol2[i] == ol2[i] && or2[i] == or2[i];
                        pk = fm_maxf(pk, fm_maxf(fm_fabsf(ol2[i]), fm_fabsf(or2[i])));
                    }
                }
                snprintf(name, sizeof name, "  res 127 on full-scale noise, swept: peak %.3f (0.801), no NaN", (double)pk);
                check(name, ok && fm_fabsf(pk - 0.801f) < 0.002f);
            }
        }
        #undef MST_RUN
        #undef TONE
        mfk[0] = mfk[1] = mfk[2] = 64;
        mfk[3] = 0;
    }

    {   /* the master's stages run over a block two frames, a curve's eight or a line's 64 at a time, and pass over what is
         * at rest: the same master a frame a call, in random cuts and in whole blocks gives the same bits, the settings
         * and the hits moving at the blocks' starts, from silence to well over the limiter (each stage's paths at rest,
         * on their way and crossing from one to the other inside a piece) */
        enum { N = 256 };
        static uint8_t mem[3][MASTER_BYTES] __attribute__((aligned(8)));
        static float pl[N], pr[N], ml[N], mr[N], l[3][N], r[3][N], o[3][2][N];
        static const uint8_t P[] = {MS_EQ_LO, MS_EQ_MID, MS_EQ_HI, MS_CLIP, MS_PERC, MS_MEL, MS_COMP, MS_PUMP, MS_PUMP_REL, MS_LEVEL};
        uint32_t rnd = 12345;
        int round, blk, v, same = 1, over = 0, under = 0;
        #define RND(k) ((int)((rnd = rnd * 1664525u + 1013904223u) >> 16) % (k))
        for (round = 0; round < 40; round++) {
            float amp = 0.3f;
            for (v = 0; v < 3; v++)
                master_init((master_t *)mem[v]);
            for (blk = 0; blk < 200; blk++) {
                float pk = 0.0f;
                if (!RND(12))
                    amp = RND(5) ? 0.02f * (float)(1 + RND(100)) : 0.0f;
                if (!RND(5)) {
                    const int p = P[RND(10)], rest = p <= MS_EQ_HI ? 64 : p == MS_PERC || p == MS_MEL || p == MS_LEVEL ? 100 : 0;
                    const int to = RND(3) ? RND(128) : rest;
                    for (v = 0; v < 3; v++)
                        master_set((master_t *)mem[v], p, to);
                }
                if (!RND(16)) {
                    const int vel = 1 + RND(127), kit = RND(2);
                    for (v = 0; v < 3; v++)
                        master_key((master_t *)mem[v], PB_KICK, vel, kit);
                }
                for (i = 0; i < N; i++) {
                    pl[i] = amp * noise();
                    pr[i] = 0.5f * pl[i];
                    ml[i] = amp * fm_sin_turns((float)(blk * N + i) * (90.0f / 44100.0f));
                    mr[i] = amp * noise() * 0.3f;
                }
                for (v = 0; v < 3; v++) {         /* 0: a frame a call; 1: random cuts; 2: the block whole */
                    int at = 0;
                    memcpy(l[v], ml, sizeof ml);
                    memcpy(r[v], mr, sizeof mr);
                    while (at < N) {
                        const int left = N - at, c = v == 0 ? 1 : v == 2 ? N : 1 + RND(100), k = c < left ? c : left;
                        master_process((master_t *)mem[v], pl + at, pr + at, l[v] + at, r[v] + at, o[v][0] + at, o[v][1] + at,
                                       (uint32_t)k);
                        at += k;
                    }
                }
                same &= !memcmp(o[0], o[1], sizeof o[0]) && !memcmp(o[0], o[2], sizeof o[0]);
                for (i = 0; i < N; i++)
                    pk = fm_maxf(pk, fm_fabsf(o[0][0][i]));
                over += pk > 0.79f;
                under += pk < 0.5f;
            }
        }
        #undef RND
        check("master: a frame a call, random cuts and whole blocks give the same bits", same);
        check("  (it worked the limiter, and rested, for an eighth of the blocks each at least)", over > 1000 && under > 1000);
        printf("  (%d blocks at the limiter, %d under 0.5, of 8000)\n", over, under);
    }
    printf("-- cost, instructions a sample\n");
    {
        static float in2[256], a[256], c[256], p1[256], p2[256], m1[256], m2[256];
        uint64_t i0, di;
        for (t = 0; t < NFXPICK; t++) {
            static const uint8_t mid[4] = {64, 64, 64, 64};
            fx_init(fx, dly_l, dly_r, rv);
            fx_set(fx, t, t > FXT_REVERB ? RV_SPU_DEFAULT : mid);
            for (b = 0; b < 40; b++)                          /* (an SPU mode clears its area first) */
                fx_process(fx, in2, a, c, 256);
            for (b = 0; b < 20; b++) {
                for (i = 0; i < 256; i++)
                    in2[i] = 0.3f * noise();
                fx_process(fx, in2, a, c, 256);
            }
            i0 = instr_now();
            for (b = 0; b < 20; b++)
                fx_process(fx, in2, a, c, 256);
            di = instr_now() - i0;
            printf("  %-11s %5.0f\n", fx_pick_name(t), (double)di / (20.0 * 256.0));
        }
        MS_INIT();
        for (i = 0; i < 256; i++) {
            p1[i] = p2[i] = 0.3f * noise();
            m1[i] = m2[i] = 0.3f * noise();
        }
        for (b = 0; b < 10; b++)
            master_process(ms, p1, p2, m1, m2, a, c, 256);
        i0 = instr_now();
        for (b = 0; b < 20; b++)
            master_process(ms, p1, p2, m1, m2, a, c, 256);
        di = instr_now() - i0;
        printf("  master off  %5.0f  (levels and the limiter)\n", (double)di / (20.0 * 256.0));
        master_set(ms, MS_EQ_LO, 80);
        master_set(ms, MS_COMP, 80);
        for (b = 0; b < 10; b++)
            master_process(ms, p1, p2, m1, m2, a, c, 256);
        i0 = instr_now();
        for (b = 0; b < 20; b++)
            master_process(ms, p1, p2, m1, m2, a, c, 256);
        di = instr_now() - i0;
        printf("  master all  %5.0f  (EQ, compressor, limiter)\n", (double)di / (20.0 * 256.0));
        master_set(ms, MS_PUMP, 64);
        for (b = 0; b < 10; b++)
            master_process(ms, p1, p2, m1, m2, a, c, 256);
        i0 = instr_now();
        for (b = 0; b < 20; b++) {
            if (!(b & 3))
                master_key(ms, PB_KICK, 127, 1);
            master_process(ms, p1, p2, m1, m2, a, c, 256);
        }
        di = instr_now() - i0;
        printf("  master pump %5.0f  (all, and the pump pumping)\n", (double)di / (20.0 * 256.0));
    }
    {   /* the engine runs the chorus, the delay and the plate a block behind (fx_process_lag): their output must be
         * where it was, but for the lines' rounding (a noise burst, then its tail; the send a block late) */
        static float xa[SR * 3], ya_l[SR * 3], ya_r[SR * 3], yb_l[SR * 3], yb_r[SR * 3];
        static const int picks[3] = {FXT_CHORUS, FXT_DELAY, FXT_REVERB};
        static const uint8_t kn[3][4] = {{50, 86, 90, 127}, {40, 64, 86, 100}, {100, 40, 44, 72}};   /* (the delay's
                                                  * repeats 86: feedback 0.82, the 110 it was written at before LOOM
                                                  * eb136ead's map) */
        const int L = 256, n = SR * 3;
        printf("-- a block behind (fx_process_lag, 256 samples): the same output, but for the lines' rounding\n");
        for (i = 0; i < n; i++)               /* (never silent: a sleeping line would skip a block in one run only) */
            xa[i] = (i < SR / 3 ? 0.4f : 0.001f) * noise();
        for (t = 0; t < 3; t++) {
            float pk = 0.0f, err = 0.0f;
            for (b = 0; b < 2; b++) {
                float *yl = b ? yb_l : ya_l, *yr = b ? yb_r : ya_r;
                fx_init(fx, dly_l, dly_r, rv);
                fx_set(fx, picks[t], kn[t]);
                fx_tempo(fx, 120.0f);
                for (i = 0; i < n; i++)
                    yl[i] = yr[i] = 0.0f;
                for (i = 0; i + L <= n; i += L) {
                    static float blk[256];
                    int j;
                    for (j = 0; j < L; j++)
                        blk[j] = b ? (i + j >= L ? xa[i + j - L] : 1e-30f) : xa[i + j];   /* (not 0: awake) */
                    fx_process_lag(fx, blk, yl + i, yr + i, (uint32_t)L, b ? L : 0);
                }
            }
            for (i = 0; i < n; i++) {
                pk = fm_maxf(pk, fm_maxf(fm_fabsf(ya_l[i]), fm_fabsf(ya_r[i])));
                err = fm_maxf(err, fm_maxf(fm_fabsf(ya_l[i] - yb_l[i]), fm_fabsf(ya_r[i] - yb_r[i])));
            }
            snprintf(name, sizeof name, "  %-8s peak %6.1f dB, the largest difference %6.1f dB under it", FXT_NAME[picks[t]],
                     (double)db(pk), (double)(db(pk) - db(err)));
            check(name, pk > 0.01f && db(pk) - db(err) > 60.0f);   /* (the plate's lines now round like the others':
                                                                     * half floats, 2^-11 relative) */
        }
    }
    printf("-- shimmer: lush with its output an octave up fed back (LOOM feebbd13)\n");
    {   /* a 220 Hz tone for half a second into lush and into shimmer (the same knobs, its own at the top): the tail's
         * energy at 440 Hz (the octave) over its 220 Hz grows with shimmer; finite, bounded, it ends. Upstream's test */
        static float l[4 * SR];
        static const int modes[2] = {RV_LUSH, RV_SHIMMER};
        double oct[2];
        float pk[2] = {0.0f, 0.0f}, end = 0.0f;
        for (int q = 0; q < 2; q++) {
            uint8_t kn[4] = {64, 100, 72, 127};
            int n = 0;
            fx_init(fx, dly_l, dly_r, rv);
            fx_set(fx, FXT_REVERB + modes[q], kn);
            for (b = 0; b < 30; b++) {                       /* (the line cleared first: a new mode is silent a while) */
                memset(in, 0, sizeof in);
                fx_process(fx, in, ol, orr, BLK);
            }
            for (b = 0; b < 4 * SR / BLK; b++) {
                for (i = 0; i < BLK; i++)
                    in[i] = n + i < SR / 2 ? 0.3f * fm_sinf(6.2831853f * 220.0f * (float)(n + i) / (float)SR) : 0.0f;
                memset(ol, 0, sizeof ol);
                memset(orr, 0, sizeof orr);
                fx_process(fx, in, ol, orr, BLK);
                for (i = 0; i < BLK; i++) {
                    l[n + i] = ol[i];
                    pk[q] = fm_maxf(pk[q], fm_maxf(fm_fabsf(ol[i]), fm_fabsf(orr[i])));
                }
                n += BLK;
            }
            {   /* the tail, 1 .. 2.5 s: 440 over 220 (Goertzel) */
                double e1 = 0.0, e2 = 0.0;
                for (int f = 0; f < 2; f++) {
                    double w = 6.283185307 * (f ? 440.0 : 220.0) / SR, c = 2.0 * (double)fm_cosf((float)w), s1 = 0.0, s2 = 0.0;
                    for (i = SR; i < 5 * SR / 2; i++) {
                        double s0 = (double)l[i] + c * s1 - s2;
                        s2 = s1;
                        s1 = s0;
                    }
                    *(f ? &e2 : &e1) = s1 * s1 + s2 * s2 - c * s1 * s2;
                }
                oct[q] = e2 / (e1 + 1e-12);
            }
            if (q)
                for (i = 7 * SR / 2; i < 4 * SR; i++)
                    end = fm_maxf(end, fm_fabsf(l[i]));
        }
        snprintf(name, sizeof name, "  the octave over the note in the tail: lush %.3g, shimmer %.3g; peaks %.2f, %.2f",
                 oct[0], oct[1], (double)pk[0], (double)pk[1]);
        check(name, oct[1] > oct[0] * 4.0 && pk[1] < 2.0f && end < pk[1]);
    }
    printf("-- lush S: lush at Clouds' scale on a ring of its own (LOOM 1fb8d33b)\n");
    {   /* an impulse into lush and lush S at the same knobs (64 64 56 48): lush S's echo density comes sooner (its lines
         * x0.43 of Dattorro's against lush's x1), its tail falls 60 dB in the same seconds (its decay is the tail's time,
         * whatever the size), and it never touches its ring's far half: the line past FX_RV_LEN_S stays as it was set
         * (a sentinel) through a size sweep, so lush S's 17 blocks are its whole memory */
        static const int modes[2] = {RV_LUSH, RV_LUSH_S};
        int first[2] = {0, 0}, ok = 1;
        float pk[2] = {0.0f, 0.0f};
        for (int q = 0; q < 2; q++) {
            int n = 0;
            fx_init(fx, dly_l, dly_r, rv);
            fx_set(fx, FXT_REVERB + modes[q], RV_LUSH_DEFAULT);
            for (i = FX_RV_LEN_S; i < FX_RV_LEN; i++)
                rv[i] = 0x1234;                              /* (the far half: lush S's sentinel) */
            for (b = 0; b < 30; b++) {
                memset(in, 0, sizeof in);
                fx_process(fx, in, ol, orr, BLK);
            }
            for (b = 0; b < 3 * SR / BLK; b++) {
                memset(in, 0, sizeof in);
                if (b == 0)
                    in[0] = 1.0f;
                if (q && b == SR / BLK)                      /* (a size sweep: the gliding body, all of it) */
                    fx_set_keep(fx, FXT_REVERB + RV_LUSH_S, (const uint8_t[4]){127, 64, 56, 48});
                memset(ol, 0, sizeof ol);
                memset(orr, 0, sizeof orr);
                fx_process(fx, in, ol, orr, BLK);
                for (i = 0; i < BLK; i++) {
                    const float a = fm_maxf(fm_fabsf(ol[i]), fm_fabsf(orr[i]));
                    if (!first[q] && a > 1e-4f)
                        first[q] = n + i;
                    pk[q] = fm_maxf(pk[q], a);
                    ok &= a == a && a < 4.0f;
                }
                n += BLK;
            }
            if (q)
                for (i = FX_RV_LEN_S; i < FX_RV_LEN; i++)
                    ok &= rv[i] == 0x1234;
        }
        snprintf(name, sizeof name, "  first sound lush %d, lush S %d samples; peaks %.3f, %.3f; its ring its own",
                 first[0], first[1], (double)pk[0], (double)pk[1]);
        check(name, ok && first[1] > 0 && first[1] < first[0]);
    }
    printf("-- the delay's stages: a piece of slots at once is the slots one at a time\n");
    {   /* fx.c do_delay works a piece's slots stage by stage where the time allows, a slot at a time where it is too
         * short: the same input in blocks and in calls of a frame, at rest (WOBBLE moves once a piece: off), gives the
         * same bits -- a middling time and a short one (with SMEAR it reads a few slots from the send's place, so a
         * whole piece would miss its own writes), SMEAR off and on, a send in time and one 256 frames behind */
        static float keep[2][BLK * 1200];
        static int16_t right[FX_DLY_LEN + FX_SMEAR_ROOM];
        static const uint8_t times[2] = {64, 0};
        for (int c = 0; c < 8; c++) {
            const int lag = c & 4 ? 256 : 0;
            int same = 1;
            float pk = 0.0f;
            for (int q = 0; q < 2; q++) {
                memset(right, 0, sizeof right);
                fx_init(fx, dly_l, right, rv);
                fx_tempo(fx, 120.0f);
                fx_set(fx, FXT_DELAY, (const uint8_t[4]){times[c & 1], 64, 90, 64});
                if (c & 1)                               /* (by the send's place once SMEAR has it 522 sooner) */
                    fx_tempo(fx, 120.0f * (float)fx_host_delay_target(fx) / (lag ? 804.0f : 552.0f));
                fx_smear_room(fx, right + FX_DLY_LEN, FX_SMEAR_ROOM);
                fx_extras(fx, 0, c & 2 ? 96 : 0);
                rng = 4711;
                for (b = 0; b < 600 + 1200; b++) {       /* (its glides to rest first, in blocks both) */
                    const int st = q && b >= 600 ? 1 : BLK;
                    for (i = 0; i < BLK; i++)
                        in[i] = b >= 600 && b < 620 ? 0.8f * noise() : 0.0f;
                    memset(ol, 0, sizeof ol);
                    memset(orr, 0, sizeof orr);
                    for (i = 0; i < BLK; i += st)
                        fx_process_lag(fx, in + i, ol + i, orr + i, (uint32_t)st, lag);
                    for (i = 0; b >= 600 && i < BLK; i++) {
                        const float v = ol[i] + 3.0f * orr[i];
                        pk = fm_maxf(pk, fm_fabsf(v));
                        keep[q][(b - 600) * BLK + i] = v;
                    }
                }
            }
            for (i = 0; i < BLK * 1200; i++)
                same &= keep[0][i] == keep[1][i];
            snprintf(name, sizeof name, "  time %d, smear %d, lag %d: peak %.2f", times[c & 1], c & 2 ? 96 : 0, lag,
                     (double)pk);
            check(name, same && pk > 0.05f);
        }
    }
    printf("-- a delay under wobble at rest: the bits, and the state, of one that never rests\n");
    for (t = 0; t < 16; t++) {
        static uint32_t h[2][SWAY_N];
        float heard = 0.0f;
        const uint32_t s0 = fx_host_sways;
        static int slept;                      /* (the seeds whose delay came to rest: not all, a wobble may be drawn 0) */
        uint32_t rested;
        sway_run(t, 0, h[0], &heard);
        rested = fx_host_sways - s0;
        sway_run(t, 1, h[1], &heard);
        for (b = 0; b < SWAY_N && h[0][b] == h[1][b]; b++)
            ;
        snprintf(name, sizeof name, "  seed %d: %u pieces rested, peak %.2f, alike for %d of %d calls", t, (unsigned)rested,
                 (double)heard, b, SWAY_N);
        check(name, b == SWAY_N && heard > 0.05f && fx_host_sways - s0 == rested);
        slept += rested > 500;
        if (t == 15)
            check("  most of them rested", slept >= 10);
    }
    printf("-- the master at rest: the bits of one that never rests\n");
    {
        static uint32_t h[2][NRW * RW_LEN];
        int busy, w;
        for (busy = 0; busy < 2; busy++) {
            uint8_t rest[2][NRW] = {{0}};
            float heard[2][NRW] = {{0.0f}};
            uint32_t n0;
            rest_run(0, busy, h[0], rest[0], heard[0]);
            n0 = fx_host_rests[0] + fx_host_rests[1] + fx_host_rests[2] + fx_host_rests[3];
            rest_run(1, busy, h[1], rest[1], heard[1]);
            check("  (the reference never rested)", n0 == fx_host_rests[0] + fx_host_rests[1] + fx_host_rests[2] + fx_host_rests[3]);
            for (w = 0; w < NRW; w++) {
                /* (which rested: both halves; with the filter on, the compressor's and the filter's too; -0.0 is no silence, but
                 * the EQ makes +0.0 of it for the back) */
                const uint8_t want = w == RW_ZERO ? 2 : w == RW_FILTER ? 15 : 3;
                int at = -1;
                for (b = 0; b < RW_LEN && at < 0; b++)
                    if (h[0][w * RW_LEN + b] != h[1][w * RW_LEN + b])
                        at = b;
                snprintf(name, sizeof name, "  %s, %s: rested %x (%x), differs at %d, then %.2f",
                         busy ? "all on" : "new", RW_NAME[w], rest[0][w], want, at, (double)heard[0][w]);
                check(name, at < 0 && rest[0][w] == want && heard[0][w] > 0.1f && heard[0][w] == heard[1][w]);
            }
        }
    }
    printf("%s\n", bad ? "FX TESTS FAILED" : "fx tests passed");
    return bad != 0;
}
