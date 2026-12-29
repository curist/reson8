/* SPDX-License-Identifier: MPL-2.0 */
/* The fault path through engine_render (docs/superpowers/specs/2026-12-10-data-centric-render-design.md 1.4): a voice
 * that goes non-finite, and a voice that runs away while staying finite, each zero the block they reach and heal at
 * the next block's start; and what that heal costs.
 *   nan_voice_heals  a voice's filter state NaN (synth_host_poison): that block is silence, eng_heals +1 at the next
 *                    block's start, and that block is finite. (The float mix's NaN check caught this before the
 *                    integer sinks; it must still.)
 *   runaway_heals    a voice's dry gains x 2^20 (synth_host_blow): finite, and past the track bus's contribution
 *                    limit -- that block is silence, eng_fq_trips +1, eng_heals +1. (A float bus has no limit: the
 *                    runaway reached the mix, finite, and nothing healed.)

 *                    The USB audio input's track channels (FM1B_UAC_CH 10 here) are zero in a silenced block too, and
 *                    carried the note the block before.
 *   output_pass      the output's one pass (engine.c out_conv) against the plain loops it stands for, over the same mix:
 *                    the codec's words, MASTER's glide (vol_s), the scope and its place, and the quiet count. MASTER
 *                    glides all along. A NaN or an infinity put into the master's output (which no sink's flag sees: the
 *                    pass itself finds it, having moved the glide and the scope) and a sink's flag each leave them as
 *                    the plain loops do over silence.
 *   the heal's cost  heal() alone, every track's two slots holding a reverb or a delay with the runs the engine's pool
 *                    gives them, laid out (so every line is cleared): the host's executed instructions (instr_count.h)
 *                    -- a guide, not a device figure. On the FM-1 no fault can be forced: eng_heal_cyc reports a heal's
 *                    cycles when one happens (Review Focus 7).
 * engine.c and project.c are included for their statics, as engine_slot_test includes them.
 *   tests/host/heal_test.sh */
/* hybrid-region: none -- the engine's own project: its hybrid note plays the builtin piano; the base is res_base() (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "app.h"
#include "engine.h"
#include "efx.h"
#include "instr_count.h"

/* the platform the engine asks for: the clock stopped, the second core never takes a job, the MIDI out dropped */
static void host_midi_out(uint32_t pkt) { (void)pkt; }
uint32_t plat_cycles(void) { return 0; }
uint32_t plat_ms(void) { return 0; }
int plat_cpu2_barred(void) { return 0; }
int plat_cpu2_on(void) { return 0; }
int plat_cpu2_busy(void) { return 0; }
void plat_cpu2_sync(void) {}
int plat_host_core(void) { return 0; }           /* (engine.c ENG_ON_CORE's: no second core runs here) */
uint32_t plat_lock(void) { return 0; }
void plat_unlock(uint32_t f) { (void)f; }
#if FM1B_UAC_CH > 2                              /* the USB audio input's frames (plat_usb_ch): a block's buffer, always taken */
static int16_t usb_frames[256][FM1B_UAC_CH];
int16_t *plat_usb_ch(uint32_t off, uint32_t *run)
{
    *run = off < 256u ? 256u - off : 0u;
    return off < 256u ? &usb_frames[off][2] : 0;
}
#endif
int plat_midi_in(uint32_t *pkt, int *port) { (void)pkt; (void)port; return 0; }
void plat_log(const char *line) { (void)line; }
int loom_store_save(uint32_t obj, const void *src, uint32_t len) { (void)obj; (void)src; (void)len; return 0; }
uint8_t plat_store_buf[PLAT_STORE_MAX];
int plat_store_load(uint32_t obj, void *dst, uint32_t max) { (void)obj; (void)dst; (void)max; return 0; }
int plat_store_load_prev(uint32_t obj, void *dst, uint32_t max) { (void)obj; (void)dst; (void)max; return 0; }
int plat_store_begin(uint32_t by, uint32_t drop) { (void)by; (void)drop; return -1; }
/* the master's output with one sample replaced, once (output_pass): fault_at, a frame of the block (-1: none) */
static int fault_at = -1, fault_r;
static float fault_x;
static void mst_wrap(master_t *m, float *pl, float *pr, float *ml, float *mr, float *ol, float *or_, uint32_t n);
#define master_process_core mst_wrap
#include "../../app/engine.c"
#undef master_process_core
static void mst_wrap(master_t *m, float *pl, float *pr, float *ml, float *mr, float *ol, float *or_, uint32_t n)
{
    master_process_core(m, pl, pr, ml, mr, ol, or_, n);
    if (fault_at >= 0 && (uint32_t)fault_at < n) {
        (fault_r ? or_ : ol)[fault_at] = fault_x;
        fault_at = -1;
    }
}
#include "../../app/project.c"
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */

#define BN 256                                  /* frames a block (the app's) */
static int bad;
static patterns_t hpats;
static int32_t out[2 * BN];
static float mix[2 * BN];                       /* the block's output before the codec's scale (eng_host_mix) */
static void take_mix(const float *lr, uint32_t n) { memcpy(mix, lr, sizeof(float) * 2u * n); }
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}
static void block(void)
{
#if FM1B_UAC_CH > 2
    memset(usb_frames, 0, sizeof usb_frames);   /* (the platform hands the frames out at 0 each block) */
#endif
    engine_render(out, BN, 4096);               /* (12.12: unity at the codec) */
    while (efx_clear_step() > 0)
        ;                                       /* (the main loop's clear, between the blocks) */
}
static int mix_zero(void)
{
    for (int i = 0; i < 2 * BN; i++)
        if (mix[i] != 0.0f)
            return 0;
    return 1;
}
#if FM1B_UAC_CH > 2
static float usb_peak(void)                     /* the USB tracks' frames of the block just rendered */
{
    float pk = 0.0f;
    for (int f = 0; f < BN; f++)
        for (int t = 0; t < NTRK; t++)
            pk = fm_maxf(pk, fm_fabsf((float)usb_frames[f][2 + t]));
    return pk;
}
#endif
static int mix_finite(void)
{
    for (int i = 0; i < 2 * BN; i++)
        if (!isfinite(mix[i]))
            return 0;
    return 1;
}
static float mix_peak(void)
{
    float pk = 0.0f;
    for (int i = 0; i < 2 * BN; i++)
        pk = fm_maxf(pk, fm_fabsf(mix[i]));
    return pk;
}
/* the app's boot with a new project (its own tracks: a kit on track 1, a hybrid on track 2, its filter lp24), one note
 * held on track 2 for 8 blocks; the voice playing it (-1 none). sends_off: FX 1 and FX 2 off */
static int start(int sends_off)
{
    int t, vi, b;
    heal_due = 0;
    project_blank();
    proj.tempo_x10 = 1200;
    proj.trk[1].par[TP_FTYPE] = FT_LP24;        /* (the default's filter is the dynamic one, a bypass: no state to
                                                 * poison) */
    if (sends_off)                              /* (the pool's blocks left to the tracks' slots) */
        proj.trk[AUX_FX1].par[TP_ENGINE] = proj.trk[AUX_FX2].par[TP_ENGINE] = EF_OFF;
    for (t = 0; t < NALLTRK; t++)
        memcpy(proj_par[t], proj.trk[t].par, (size_t)NTP);
    patterns_init(&hpats);
    engine_init(&hpats, proj_par);
    project_apply();
    engine_key(1, 60, 1, 100);
    for (b = 0; b < 8; b++)
        block();
    for (vi = NVOICE - 1; vi >= 0 && synth_host_voice_trk(SY, vi) != 1; vi--)
        ;
    return vi;
}
/* a fault on track 2's voice: the block it reaches, then the next */
static void fault_case(const char *name, void (*fault)(synth_t *, int), int trips)
{
    char what[96];
    const int vi = start(0);
    const uint16_t h0 = eng_heals, q0 = eng_fq_trips;
    float pk = mix_peak();
    snprintf(what, sizeof what, "%s: the note sounds before the fault (peak %.3g)", name, (double)pk);
    check(what, vi >= 0 && pk > 1e-3f && mix_finite());
#if FM1B_UAC_CH > 2
    snprintf(what, sizeof what, "%s: the USB tracks carry it before the fault (peak %.0f)", name, (double)usb_peak());
    check(what, usb_peak() > 0.0f);
#endif
    if (vi < 0)
        return;
    fault(SY, vi);
    block();
    snprintf(what, sizeof what, "%s: the block it reaches is silence (peak %.3g)", name, (double)mix_peak());
    check(what, mix_zero());
#if FM1B_UAC_CH > 2
    snprintf(what, sizeof what, "%s: and the USB tracks of that block are zero (peak %.0f)", name, (double)usb_peak());
    check(what, usb_peak() == 0.0f);
#endif
    snprintf(what, sizeof what, "%s: no heal inside that block (heals %u)", name, (unsigned)(eng_heals - h0));
    check(what, eng_heals == h0);
    if (trips) {
        snprintf(what, sizeof what, "%s: an integer sink's trip counted (fq trips +%u)", name,
                 (unsigned)(eng_fq_trips - q0));
        check(what, eng_fq_trips == (uint16_t)(q0 + 1u));
    } else
        printf("    %s: fq trips +%u\n", name, (unsigned)(eng_fq_trips - q0));
    block();
    snprintf(what, sizeof what, "%s: healed at the next block's start (heals +%u)", name, (unsigned)(eng_heals - h0));
    check(what, eng_heals == (uint16_t)(h0 + 1u));
    snprintf(what, sizeof what, "%s: the next block is finite (peak %.3g)", name, (double)mix_peak());
    check(what, mix_finite());
}
/* a block of n frames at gain_q12, the output's state before it set to known values, against the plain loops over what
 * mix_l / mix_r hold after it (a silenced block's: zeros) */
static void output_pass(const char *name, uint32_t n, int silent)
{
    static int32_t want[2 * BN];
    int16_t scope[SCOPE_N];
    char what[96];
    const uint32_t gain = 9000, w0 = 201;       /* (the scope's ring wraps inside the block) */
    const uint16_t q0 = 7;
    float v = 0.25f, pk = 0.0f;
    const float vol = (float)gain * (1.0f / 4096.0f);
    uint32_t i, w = w0;
    int ok = 1;
    for (i = 0; i < SCOPE_N; i++)
        scope[i] = eng_scope[i] = (int16_t)(1000 + (int)i);
    for (i = 0; i < 2 * BN; i++)
        out[i] = want[i] = 0x55AA55;
    vol_s = v;
    eng_scope_w = w0;
    eng_quiet = q0;
    engine_render(out, n, gain);
    for (i = 0; i < n; i++) {
        float l, r;
        pk = fm_maxf(pk, fm_maxf(fm_fabsf(mix_l[i]), fm_fabsf(mix_r[i])));
        v += (vol - v) * VOL_SLEW;
        l = mix_l[i] * v;
        r = mix_r[i] * v;
        l = l > 2.0f ? 2.0f : l < -2.0f ? -2.0f : l;
        r = r > 2.0f ? 2.0f : r < -2.0f ? -2.0f : r;
        want[2u * i] = (int32_t)(l * 4194303.0f);
        want[2u * i + 1u] = (int32_t)(r * 4194303.0f);
        if (i & 1u)
            scope[w++ & (SCOPE_N - 1u)] = (int16_t)((mix_l[i] + mix_r[i]) * 16383.5f);
        ok &= !silent || (mix_l[i] == 0.0f && mix_r[i] == 0.0f);
    }
    snprintf(what, sizeof what, "%s, %u frames: the mix is %s", name, (unsigned)n, silent ? "silence" : "sound");
    check(what, ok && (silent || pk > 1e-3f) && fault_at < 0 && heal_due == silent);
    snprintf(what, sizeof what, "%s: the codec's words", name);
    check(what, !memcmp(out, want, sizeof want));
    snprintf(what, sizeof what, "%s: MASTER's glide (%.6f, the loops' %.6f)", name, (double)vol_s, (double)v);
    check(what, vol_s == v);
    snprintf(what, sizeof what, "%s: the scope and its place (%u, the loops' %u)", name, (unsigned)eng_scope_w,
             (unsigned)w);
    check(what, eng_scope_w == w && !memcmp(eng_scope, scope, sizeof scope));
    snprintf(what, sizeof what, "%s: the quiet count", name);
    check(what, eng_quiet == (pk > 0.001f ? 0 : q0 + 1));
}
static void output_cases(void)
{
    start(0);
    output_pass("a sounding block", BN, 0);
    output_pass("a sounding block", 255, 0);
    fault_x = __builtin_nanf("");
    fault_r = 0;
    fault_at = 0;
    output_pass("a NaN in the first frame", BN, 1);
    start(0);
    fault_x = __builtin_inff();
    fault_r = 1;
    fault_at = BN - 1;
    output_pass("an infinity in the last", BN, 1);
    start(0);
    fq_flag[1] = 1;
    output_pass("a sink's flag", BN, 1);
}
/* heal() with every track's two slots holding a reverb or a delay, laid out: the host's instructions it took */
static void heal_cost(void)
{
    static float l[BN], r[BN];
    uint64_t best = ~0ull, empty = ~0ull;
    int t, k, held = 0, blocks = 0, i, j, ef = EF_REVERB, mode = 0, need = 1 << 30;
    uint8_t kn[4];
    start(1);
    for (i = 0; i < NRV + 1; i++) {             /* (the reverb's modes and the delay at its shortest time: the smallest
                                                 * run, so the most slots hold one in the pool) */
        efx_slot_t *s = synth_slot(SY, 1, 1);
        const int e = i < NRV ? EF_REVERB : EF_DELAY, m = i < NRV ? i : 0;
        int n;
        kn[0] = e == EF_DELAY ? 0 : EFX[e].def[0];
        kn[1] = EFX[e].def[1];
        kn[2] = EFX[e].def[2];
        kn[3] = 127;
        efx_slot_set(s, e, m, kn);
        n = efx_slot_need(s, EFXP_TRACK);
        if (n > 0 && n < need)
            ef = e, mode = m, need = n;
    }
    kn[0] = ef == EF_DELAY ? 0 : EFX[ef].def[0];
    kn[1] = EFX[ef].def[1];
    kn[2] = EFX[ef].def[2];
    kn[3] = 127;
    for (t = 0; t < NTRK; t++)
        for (k = 0; k < 2; k++)
            efx_slot_set(synth_slot(SY, t, k), ef, mode, kn);
    for (i = 0; i < 64; i++) {                  /* (the pool's claims, block by block: what it gives each) */
        eng_slot_place();
        while (efx_clear_step() > 0)
            ;
    }
    for (i = 0; i < 4; i++)                     /* (each slot's run laid out by its runs: its lines are its own) */
        for (t = 0; t < NTRK; t++)
            for (k = 0; k < 2; k++) {
                for (j = 0; j < BN; j++)
                    l[j] = r[j] = (j & 8) ? 0.25f : -0.25f;
                efx_slot_run(synth_slot(SY, t, k), l, r, BN);
            }
    for (t = 0; t < NTRK; t++)
        for (k = 0; k < 2; k++)
            if (efx_slot_held(synth_slot(SY, t, k)) && efx_slot_run_ef(synth_slot(SY, t, k)) != EF_OFF) {
                held++;
                blocks += need;
            }
    for (i = 0; i < 8; i++) {
        uint64_t a = instr_now(), b = instr_now(), c;
        empty = b - a < empty ? b - a : empty;
        a = instr_now();
        heal();
        c = instr_now();
        best = c - a < best ? c - a : best;
    }
    printf("heal's cost (host, a guide, not the device's): %llu instructions -- %d of %d track slots holding a %s "
           "(mode %d, %d blocks a run: %d of the pool's %d blocks in their lines), the kits, the sends and the master "
           "too\n", (unsigned long long)(best > empty ? best - empty : 0), held, 2 * NTRK,
           ef == EF_REVERB ? "reverb" : "delay", mode, need, blocks, EFX_NB);
    check("the heal's cost measured with every track slot holding a reverb's or a delay's run", held == 2 * NTRK);
}

int main(void)
{
    res_base();
    eng_host_mix = take_mix;
    fault_case("nan_voice_heals", synth_host_poison, 0);
    fault_case("runaway_heals", synth_host_blow, 1);
    output_cases();
    heal_cost();
    if (bad) {
        printf("heal_test: %d failed\n", bad);
        return 1;
    }
    printf("heal_test: all passed\n");
    return 0;
}
