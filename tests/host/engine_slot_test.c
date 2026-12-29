/* SPDX-License-Identifier: MPL-2.0 */
/* engine.c's places on the host: `eng_slot_place()` gives every place its slot (the two inserts of every track, the
 * two sends and the master, the pool's claim order) and `eng_slot_has()` answers the host's spelling for a place --
 * a track's number and insert, ENGP_FX1, ENGP_FX2, ENGP_MSTR. A place the pool cannot meet reports no run; the master's
 * refusal passes its signal dry. The engine is included for its statics (as eng_bench includes synth.c), so the test
 * can see `eng_slot_at`: the places' binding is checked there, place by place, because engine.c's own check only
 * printed and a typo in `eng_place_of` passed every test (the review, 2026-11-29). project.c is included beside it for
 * a load (project_apply): the tempo it sets before its commands, and the sends' runs sized at the loaded tempo when an
 * interrupt drains the load (the review, round 3). The master's slot is the third subject: its asks on the catalog
 * (a tape one block, a sampler none, a chorus three) and then its *audio* through engine_render -- the slot the
 * master's process runs (Master FX, landing 5a): granted, granted but not yet cleared, refused, a chorus equal to the
 * same chorus run on the master's pair by efx_slot_run directly, mix 0 the slot off and its run given back, and after a
 * heal (the Task 7 review, round 1: a null bind left the focused checks green while a granted tape sounded dry, and a
 * heal replayed the line). The kits' post is the fourth: its four glide-adds fused into one pass (drum_glide4 below,
 * engine.c add_glide4 against drum_post's four add_glide calls): only the steady all-add block is fused, every other
 * state making the parent's four calls, so the buffers and the glides are the calls' by construction -- drum_glide4
 * asserts both states against the calls, at rest and moving, on both sends (the data-centric render's step 7, Task 16).
 * docs/superpowers/plans/2026-11-29-one-effects-list.md (Task 4, Step 3b; Task 7;
 * docs/superpowers/specs/2026-12-10-data-centric-render-design.md 4.7 item 6)
 *   tests/host/engine_slot_test.sh */
/* hybrid-region: none -- engine.c's places: its hybrid notes and kit hits play the builtin piano and the kit, no set from the region's other sets; the base is res_base() (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>
#include "app.h"
#include "engine.h"
#include "efx.h"

/* the platform the engine asks for, which the simulator has (app/host.c): the places need none of it, so the clock is
 * stopped, the second core never takes a job, and the MIDI out is dropped */
static void host_midi_out(uint32_t pkt) { (void)pkt; }
uint32_t plat_cycles(void) { return 0; }
uint32_t plat_ms(void) { return 0; }              /* (the MIDI port's light is stamped by the engine: s_midi) */
int plat_cpu2_barred(void) { return 0; }
int plat_cpu2_on(void) { return 0; }
static void (*t_held)(uint32_t);                /* the simulated second core (mfr_run): the job held until the wait */
int plat_cpu2_busy(void) { return t_held != 0; }
void plat_cpu2_sync(void) {}
static int t_on_c2;                              /* (the simulated second core's job running: t_c2_run, t_c2_wait) */
int plat_host_core(void) { return t_on_c2; }     /* (engine.c ENG_ON_CORE's: the core a stage runs on) */
uint32_t plat_lock(void) { return 0; }           /* (cq_put's: the keys' tick is the queue's second writer) */
void plat_unlock(uint32_t f) { (void)f; }
int plat_midi_in(uint32_t *pkt, int *port) { (void)pkt; (void)port; return 0; }
static char log_line[40];                        /* (engine.c's shed line: kept, so a run of the guard leaves one) */
void plat_log(const char *line)
{
    snprintf(log_line, sizeof log_line, "%s", line);
}
/* a load's store is not this test's subject: project_apply writes nothing, and nothing here is read back */
int loom_store_save(uint32_t obj, const void *src, uint32_t len) { (void)obj; (void)src; (void)len; return 0; }
uint8_t plat_store_buf[PLAT_STORE_MAX];
int plat_store_load(uint32_t obj, void *dst, uint32_t max) { (void)obj; (void)dst; (void)max; return 0; }
int plat_store_load_prev(uint32_t obj, void *dst, uint32_t max) { (void)obj; (void)dst; (void)max; return 0; }
int plat_store_begin(uint32_t by, uint32_t drop) { (void)by; (void)drop; return -1; }
/* what render_drums decided for each kit's last block (synth_kit_ring's answer): the tail tests read it */
static int ring_last[NTRK];
static int ring_wrap(synth_t *sy, int t, int sounding, int n)
{
    const int r = (synth_kit_ring)(sy, t, sounding, n);
    if (t >= 0 && t < NTRK)
        ring_last[t] = r;
    return r;
}
#define synth_kit_ring(sy, t, snd, n) ring_wrap(sy, t, snd, n)
/* the master's calls in the order the engine makes them, while ms_logging: 'K' a PUMP key, 'a' + p a value set (the MOD
 * track's values and the keys held for the second core land in event order: mst_finish) */
static char ms_log[16];
static int ms_logn, ms_logging;
static void mk_wrap(master_t *m, int src, int vel, int kit)
{
    if (ms_logging && ms_logn < (int)sizeof ms_log)
        ms_log[ms_logn++] = 'K';
    (master_key)(m, src, vel, kit);
}
static void ms_wrap(master_t *m, int p, int v)
{
    if (ms_logging && ms_logn < (int)sizeof ms_log)
        ms_log[ms_logn++] = (char)('a' + p);
    (master_set)(m, p, v);
}
#define master_key(m, src, vel, kit) mk_wrap(m, src, vel, kit)
#define master_set(m, p, v) ms_wrap(m, p, v)
#include "../../app/engine.c"
#include "../../base/device/uac_mix.h"                 /* the gain passed to the render by both device paths */
#include "../../app/project.c"                          /* (project_apply: a load is one burst the interrupt can drain) */
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */

#define NPLACE (2 * NTRK + 3)                           /* a place a slot: both inserts of every track, the two sends
                                                         * and the master */
static int bad;
static int16_t pool[EFX_MAX * EFX_INS_N];               /* (the pool's storage is the caller's: efx_pool_set) */
static const uint8_t k[4] = {83, 56, 64, 127};          /* the delay at 1/8: twelve blocks a place at 120 BPM */
/* the interrupt's part of a render, where project_apply's host hook stands in for it: drain, the block's tempo, the
 * sends' settings, the pool's claims and the clear (engine.c render's order) */
static void load_interrupt(void)
{
    drain();
    efx_tempo(seq_tempo(&seq));
    sends_update();
    eng_slot_place();
    while (efx_clear_step() > 0)
        ;
}
/* the load's project: FX 1's 1/4D delay and FX 2's lush, at tempo_x10 (a send's TP_E1..E4 are time, fine, repeats
 * and tone) */
static void load_project(int tempo_x10)
{
    static const uint8_t dl[4] = {124, 64, 56, 64};
    memset(&proj, 0, sizeof proj);
    proj.tempo_x10 = tempo_x10;
    memcpy(proj.trk[AUX_FX1].par + TP_E1, dl, 4);
    proj.trk[AUX_FX1].par[TP_ENGINE] = EF_DELAY;       /* (a project's two bytes: the catalog's id, and the reverb's */
    proj.trk[AUX_FX2].par[TP_ENGINE] = EF_REVERB;      /* mode where it has one: synth.h TP_FXMODE) */
    proj.trk[AUX_FX2].par[TP_FXMODE] = RV_LUSH;
}
/* a block through both sends and their line effects, as the effects' job runs them: a send's line effect starts on the
 * lag path only (efx.h efx_slot_run_lag), so blocks in time would leave neither running -- they would hold their grants
 * and play nothing. 1: both run afterwards */
static int sends_play(efx_slot_t *a, efx_slot_t *b)
{
    int i, j;
    for (i = 0; i < 4; i++) {
        float l[64], r[64];
        for (j = 0; j < 64; j++)
            l[j] = r[j] = 0.01f;
        efx_slot_run_lag(a, l, r, 64, 64);          /* (the block behind, as fx_job's call) */
        for (j = 0; j < 64; j++)                   /* (each its own input: a send returns its wet in place, so the
                                                    * second was fed the first's -- a delay's silent first blocks.
                                                    * A lush that emptied its line first was awake through that
                                                    * alone; one that plays at once, LOOM e1bbf4ea, must hear) */
            l[j] = r[j] = 0.01f;
        efx_slot_run_lag(b, l, r, 64, 64);
    }
    return efx_slot_awake(a) && efx_slot_awake(b);
}
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

/* ---- the master's slot at the engine's own render ----
 * The review's regression (round 1, 2026-11-29): the checks above pin the slot and the accessor, not the audio, so a
 * bind that never armed the master's slot left both green while a granted tape sounded dry.
 * These runs go through `engine_render` -- the queue, the sequencer's key, the voices, the buses, the sends and the
 * master -- and two runs differ only in the master's effect and its memory, so the comparison is the audio's:
 *   granted    the effect is in it (a tape's wow and its curve, a chorus: not the dry samples)
 *   uncleared  a grant the pool has not zeroed passes dry, sample for sample (the run is never read early)
 *   refused    an ask the pool cannot meet passes dry, sample for sample (the effect is not in the path)
 *   a heal     the slot is at rest: a silent block after it is silence, not what the tape held
 * The engine is re-made for every run (engine_init + project_apply, as the app's boot does), so nothing of one run
 * carries into the next but the statics nobody's digest depends on. */
#define ERN 256                                 /* frames a block (the app's) */
#define ERB 16                                  /* blocks a run */
static patterns_t erp;
static int32_t erl[2 * ERN];
/* the engine and a new project, its master's effect `type` (a catalog id), the pool `pool_blocks` -- the app's boot, minus the store.
 * engine_init re-makes the units and the sequencer but not the sends' one-block pipe (snd_n and its buffers, which
 * carry the last block of whatever ran before it) nor the pump's queue: a run starts from silence, so a run's digest
 * is the run's own */
static int er_i2;                               /* the run's Insert 2 on track 2 (a catalog id; EF_OFF: none) */
static int er_char = CT_OFF;                    /* the run's character on track 1 (a kit: its Insert 1 there) */
static int er_k2 = EF_OFF;                      /* the run's Insert 2 on the kit, track 1 (a catalog id) */
static int er_k2mode;                           /* (its mode: the reverb's room) */
static int er_k2mix = 100;
static int er_sends;                            /* the run's kit sends (every key's, both), 0: the project's own */
static int er_syn_send;                         /* the run's track 2 (a hybrid) sends, both (0: the project's own) */
static int er_fx1, er_fx2;                      /* the run's sends' effects (EF_OFF: the project's own) */
static int er_i2_lock = -1;                     /* its first knob's lock (-1: the knob's own value) */
static int er_mmix = -1;                        /* the master's mix (MS_CMIX), -1: the project's own */
static void er_start(int type, int pool_blocks)
{
    int t, i, k;
    snd_n = 0;
    mst_pend = 0;
    mq_n = 0;
    heal_due = 0;
    fx_dirty = 0;
    la_ok = 0;
    for (k = 0; k < 2; k++) {
        zerof(snd_acc[k], 256);
        zerof(fx_ret[k][0], 256);
        zerof(fx_ret[k][1], 256);
    }
    patterns_init(&erp);
    /* the guard's own state, so a run starts at level 0 whatever the one before it left (the ladder's clock and its
     * latch among them): the digest runs never report a load, and the ladder's own runs report their own */
    guard_shed = 0;
    eng_slot_shed = 0;
    guard_avg_q8 = guard_run = guard_run_max = guard_calm = guard_frames = 0;
    shed_ev.lv = 0;
    shed_said = 0;
    project_blank();                            /* the app's new project: the master's effect off, the tracks its own */
    proj.trk[AUX_FX2].par[TP_FXMODE] = RV_LUSH;   /* (FX 2 on lush, 33 blocks: the sends' 45 these runs' pool counts and
                                                 * digests were written at -- a new project's is lush S, 17, since LOOM
                                                 * e1bbf4ea, 2026-12-18; RV_LUSH_DEFAULT is both's four knobs) */
    proj.tempo_x10 = 1200;
    if (er_char != CT_OFF) {                    /* (a kit's Insert 1: the character page's fields, driven) */
        proj.trk[0].par[TP_CTYPE] = (uint8_t)er_char;
        proj.trk[0].par[TP_CAMT] = 110;
        proj.trk[0].par[TP_CTONE] = 64;
        proj.trk[0].par[TP_CMIX] = 127;
    }
    if (er_i2 != EF_OFF) {                      /* (the effect at the catalog's defaults: what the page lays down) */
        proj.trk[1].par[TP_I2EF] = (uint8_t)er_i2;
        proj.trk[1].par[TP_I2MODE] = 0;
        for (i = 0; i < 3; i++)
            proj.trk[1].par[TP_I2K1 + i] = EFX[er_i2].def[i];
        for (i = 0; i < 4; i++)
            proj.trk[1].par[TP_I2X1 + i] = EFX[er_i2].xdef[i];
        proj.trk[1].par[TP_I2MIX] = 100;
    }
    if (er_k2 != EF_OFF) {                      /* (the kit's Insert 2, as the page lays it down) */
        proj.trk[0].par[TP_I2EF] = (uint8_t)er_k2;
        proj.trk[0].par[TP_I2MODE] = (uint8_t)er_k2mode;
        for (i = 0; i < 3; i++)
            proj.trk[0].par[TP_I2K1 + i] = EFX[er_k2].def[i];
        for (i = 0; i < 4; i++)
            proj.trk[0].par[TP_I2X1 + i] = EFX[er_k2].xdef[i];
        proj.trk[0].par[TP_I2MIX] = (uint8_t)er_k2mix;
    }
    if (er_sends)
        for (i = 0; i < DL_NSOUND; i++)
            proj.trk[0].par[TP_DRUM(i, DP_SEND1)] = proj.trk[0].par[TP_DRUM(i, DP_SEND2)] = (uint8_t)er_sends;
    if (er_syn_send)
        proj.trk[1].par[TP_SEND1] = proj.trk[1].par[TP_SEND2] = (uint8_t)er_syn_send;
    if (er_fx1 != EF_OFF) {
        uint8_t *p = proj.trk[AUX_FX1].par;
        p[TP_ENGINE] = (uint8_t)er_fx1;
        p[TP_FXMODE] = 0;
        p[TP_E1] = p[TP_E2] = p[TP_E3] = p[TP_E4] = 64;
    }
    if (er_fx2 != EF_OFF) {
        uint8_t *p = proj.trk[AUX_FX2].par;
        p[TP_ENGINE] = (uint8_t)er_fx2;
        p[TP_FXMODE] = 0;
        p[TP_E1] = p[TP_E2] = p[TP_E3] = p[TP_E4] = 64;
    }
    for (t = 0; t < NALLTRK; t++)
        memcpy(proj_par[t], proj.trk[t].par, (size_t)NTP);
    proj.master[MS_CTYPE] = (uint8_t)type;
    if (er_mmix >= 0)
        proj.master[MS_CMIX] = (uint8_t)er_mmix;
    memset(mst_slot_mem, 0, sizeof mst_slot_mem);   /* (the master's slot as a boot leaves it: a stage's states, a character's
                                                 * filters among them, are the slot's and outlast its effect, so a run
                                                 * would start from the one before it) */
    engine_init(&erp, proj_par);
    efx_pool_set(pool, pool_blocks);            /* (the test's own storage: the asks are the test's) */
    project_apply();                            /* the app's own: the tempo, the tracks, the sends and the master */
    if (er_i2_lock >= 0)                        /* (s_lock's path, after the load: a track's Insert 2 lock) */
        synth_lock(SY, 1, TP_I2K1, er_i2_lock);
}
/* USB full while Bluetooth connects, then Bluetooth follows a muted MASTER. ring_app masks USB's bit on
 * the feed block; render_block passes it through. Check the rendered samples, not just the requested gain. */
static void bt_master_glide(void)
{
    for (int usb = 0; usb <= 1; usb++) {
        int sounding = 0, silent = 1;
        er_start(EF_OFF, 66);
        engine_key(1, 60, 1, 100);
        for (int b = 0; b < 8; b++)
            engine_render(erl, ERN, uac_render_gain(0, 0, 1, 0));
        for (int i = 0; i < 2 * ERN; i++)
            sounding |= erl[i] != 0;
        check("USB full: the held note sounds before Bluetooth connects", sounding);
        engine_render(erl, ERN, uac_render_gain(1, 0, usb, 0));
        for (int i = 0; i < 2 * ERN; i++)
            silent &= erl[i] == 0;
        check("BT follows: the held note still sounds before MASTER", eng_quiet == 0);
        check(usb ? "render_block: the first BT block at MASTER zero is silent"
                  : "ring_app: the first BT block at MASTER zero is silent", silent);
        engine_render(erl, ERN, uac_render_gain(1, 0, usb, 4096));
        check("BT follows: a normal MASTER turn still glides", vol_s > 0.0f && vol_s < 1.0f);
        engine_render(erl, ERN, uac_render_gain(1, 0, usb, 0));
        check("BT follows: MASTER at unity was not forced full", vol_s > 0.0f);
        engine_render(erl, ERN, uac_render_gain(1, 1, usb, 1024));
        engine_render(erl, ERN, uac_render_gain(1, 0, usb, 1024));
        check("BT full to follows: rebase at the actual MASTER gain", vol_s == 0.25f);
    }
}
static uint32_t er_digest(int type, int pool_blocks, int clear)
{
    int b, i;
    uint32_t h = 2166136261u;
    er_start(type, pool_blocks);
    engine_key(1, 60, 1, 100);                  /* (a hybrid track's note: its exciter's floor sounds) */
    for (b = 0; b < ERB; b++) {
        if (b == 8)
            engine_key(1, 60, 0, 0);
        engine_render(erl, ERN, 4096);          /* (12.12: unity at the codec) */
        if (clear)
            while (efx_clear_step() > 0)
                ;                               /* (the main loop's clear, between the blocks) */
        for (i = 0; i < 2 * ERN; i++) {
            uint32_t v = (uint32_t)erl[i];
            h = (h ^ v) * 16777619u;
        }
    }
    return h;
}
/* a run with track 2's Insert 2 holding effect ef (the page's ten ids, written where a project keeps them) */
static uint32_t er_digest_i2(int ef)
{
    uint32_t h;
    er_i2 = ef;
    h = er_digest(EF_OFF, 66, 1);
    er_i2 = EF_OFF;
    return h;
}
/* the same, its first knob under a lock (the sequencer's s_lock, which the engine passes to synth_lock): the lock's
 * value is the sound, so the page's knob locks reach the slot */
static uint32_t er_digest_i2_lock(int ef, int lk)
{
    uint32_t h;
    er_i2 = ef;
    er_i2_lock = lk;
    h = er_digest(EF_OFF, 66, 1);
    er_i2_lock = -1;
    er_i2 = EF_OFF;
    return h;
}

/* a page's pick on a send, through the glue the page drives: `apply_fx` (ui.c) hands the project's two bytes and the
 * send's numbers to `engine_fx`, the interrupt's door (C_FX) takes them, and the block's `sends_update` builds the slot
 * from the engine's copy. The project's bytes are the send's only identity -- efx.h's catalog id and its mode -- and
 * the slot must be holding the effect they name (the review, round 1: OFF and drive became a chorus, because the door
 * converted them to fx.h's pick and wrote fx.c's fallback back over them) */
static int page_pick_send(int k, int ef, int mode)
{
    uint8_t *p = proj.trk[AUX_FX1 + k].par;
    p[TP_ENGINE] = (uint8_t)ef;                     /* (slot_put's two writes, as set_tp lands them) */
    p[TP_FXMODE] = (uint8_t)mode;
    engine_set_all(AUX_FX1 + k);                    /* (the engine's copy: set_tp's engine_set, per parameter) */
    drain();
    engine_fx(k, p[TP_ENGINE], p[TP_FXMODE], p + TP_E1, p[TP_FENV], p[TP_CUT], p[TP_FX_WIDTH],
              p[TP_I2X2], p[TP_I2X3], p[TP_I2X4]);
    load_interrupt();                               /* (C_FX answered, then the block's temps and the slot) */
    return epar[AUX_FX1 + k][TP_ENGINE] == (uint8_t)ef && epar[AUX_FX1 + k][TP_FXMODE] == (uint8_t)mode;
}

/* a send's filter page, as the page's own two knobs write it: the project's bytes, the door (C_FX), the block's
 * sends_update, which builds the slot -- filter included */
static void send_filter(int k, int hp, int lp)
{
    const uint8_t *p = proj.trk[AUX_FX1 + k].par;
    proj.trk[AUX_FX1 + k].par[TP_FENV] = (uint8_t)hp;
    proj.trk[AUX_FX1 + k].par[TP_CUT] = (uint8_t)lp;
    engine_fx(k, p[TP_ENGINE], p[TP_FXMODE], p + TP_E1, p[TP_FENV], p[TP_CUT], p[TP_FX_WIDTH],
              p[TP_I2X2], p[TP_I2X3], p[TP_I2X4]);
    load_interrupt();
}
/* one block of a steady input through a send's slot: its peak |out|. A high-pass settled on a steady input leaves
 * silence; a state it has lost passes that input again, and the peak is where it shows */
static float send_peak(efx_slot_t *s, float in)
{
    float l[64], r[64], pk = 0.0f;
    int j;
    for (j = 0; j < 64; j++)
        l[j] = r[j] = in;
    efx_slot_run_lag(s, l, r, 64, 64);
    for (j = 0; j < 64; j++)
        pk = fm_maxf(pk, fm_maxf(fm_fabsf(l[j]), fm_fabsf(r[j])));
    return pk;
}
/* a send's own signal (a square: the filter page has high content to bite) through its slot, its mean level once the
 * stage has settled: twenty blocks of four, the last four's mean. The caller clears the slot first (efx_slot_clear):
 * a character stage's settling is ~10 ms, so a measurement taken from another setting's state reads that, not the
 * filter */
static float send_level(efx_slot_t *s)
{
    float sum = 0.0f;
    int b, j;
    for (b = 0; b < 20; b++) {
        float l[64], r[64];
        for (j = 0; j < 64; j++)
            l[j] = r[j] = (j & 1) ? 0.25f : -0.25f;
        efx_slot_run_lag(s, l, r, 64, 64);
        if (b < 16)
            continue;
        for (j = 0; j < 64; j++)
            sum += fm_fabsf(l[j]) + fm_fabsf(r[j]);
    }
    return sum / 512.0f;
}

/* ---- the overload guard's ladder, driven at the engine's own block boundary ----
 * engine_load is the platform's call after a block (engine.c), so the test can report the load it wants, block by
 * block, and read the ladder's state between the blocks. What it pins: a trip lands at 2 in one block; the block after
 * it is still 2 -- the places it shed are ramping, and the voices are capped only once they have stopped -- and it
 * steps to 3 then; the release comes down a level per GUARD_STEP_FRAMES. A kit's two slots are the catalog's, like a
 * synth track's, and the ladder sheds them the same way: a driven kit's blocks at level 3 are the same kit's with the
 * character off, sample for sample, and the character is back once the ladder has let go. */
static void ladder_block(uint32_t pct, int sound)
{
    if (sound)
        engine_key(1, 60, 1, 100);              /* (track 2 sounds: its Insert 2 runs, so a shed has something to stop;
                                                 * a silent track's slot runs nothing and holds the cap back for no
                                                 * one -- efx_slot_dry) */
    engine_render(erl, ERN, 4096);              /* (12.12: unity at the codec) */
    while (efx_clear_step() > 0)
        ;
    engine_load(pct, -1);                       /* (the platform's report: no ring, ahead -1) */
}
/* a driven kit (or its character off) played and rendered: the load of blocks 0..`warm` is `load`, 60 after it, and the
 * digest is of blocks b0..b1. A kit's key names its own sound, as a drum track's does (seq_key) */
static uint32_t kit_clears_mid, kit_clears_end;   /* (the pool's clear count when the warm ended, and at the run's end) */
static uint32_t kit_run(int ch, int load, int warm, int note_b, int b0, int b1)
{
    int b, i;
    uint32_t h = 2166136261u;
    er_char = ch;
    er_start(EF_OFF, 66);
    er_char = CT_OFF;
    for (b = 0; b < b1; b++) {
        if (b == note_b)
            engine_key(0, 1, 1, 100);           /* (a kit's key: the sound it names, 1 = the first) */
        if (b == 40)
            engine_key(0, 1, 0, 0);
        ladder_block(load && b < warm ? 100u : 60u, 0);
        if (b == warm)
            kit_clears_mid = efx_host_clear_steps;   /* (its own grants are spent by now: the rest is the ladder's) */
        if (b >= b0)
            for (i = 0; i < 2 * ERN; i++)
                h = (h ^ (uint32_t)erl[i]) * 16777619u;
    }
    kit_clears_end = efx_host_clear_steps;
    return h;
}
/* a kit hit on track 1 with Insert 2 `ef` (mode `mode`) at the page's defaults, rendered `blocks` blocks through the
 * engine (the pool 66: the sends' 45 beside it); the digest of the output is returned, the engine left as it ran */
static void kit_play(int ef, int mode, int blocks, uint32_t *digest)
{
    int b, j;
    uint32_t h = 2166136261u;
    er_k2 = ef;
    er_k2mode = mode;
    er_start(EF_OFF, 66);
    er_k2 = EF_OFF;
    engine_key(0, 1, 1, 100);
    for (b = 0; b < blocks; b++) {
        engine_render(erl, ERN, 4096);
        while (efx_clear_step() > 0)
            ;
        for (j = 0; j < 2 * ERN; j++)
            h = (h ^ (uint32_t)erl[j]) * 16777619u;
    }
    *digest = h;
}
/* (the digests of the runs below with the filters off, taken from the engine before the routing) */
/* (the two with a synth track re-pinned at the data-centric render's step 3, the track bus a Q8.24 integer sink: its
 * voices' sum rounded -- was 7A488614 and 6C6E67C0; the kit's, no synth voice, did not move. All three re-pinned at
 * step 4, the melodic group's pair and sends Q12.20 integer sinks, measured against step 3's merge f7e524fa over the
 * six runs' every block: the kit's sends unmoved, its output 2 codec units at most (0.008 of a 16-bit LSB: the returns
 * into the melodic group, rounded at Q12.20) -- was 0843BBD7; the synth track's sends 4.77e-7 at most (half a Q12.20
 * step), the output 31 codec units (0.12 LSB, through the sends' effects) -- was DD26799F; both together 29 (0.11 LSB) --
 * was D52F258E. One core and the second core deferred the same. All three re-pinned 2026-12-17, the cheap-maths sweep
 * (app/dsp/qmath.h on every audio-path site: the kit's pan law and volume, the voices' set-ups, the sends'
 * coefficients), which moves the render by design -- was 985844EB, 381CFB8F and E143C026; what moved and by how much
 * is dsp_hash's note, its drift against the parent and against exact maths). All three re-pinned 2026-12-18: the new
 * project's FX 2 lush plays at once on the run the pool cleared (LOOM e1bbf4ea), where it emptied its line first and
 * dropped the sends of its first ~12 ms -- was 65D8466D, 0684B182 and 0B7FCE1B; one core and the second still agree. Re-pinned
 * 2026-12-18 again, the delay's, lush's, lush S's and shimmer's half-band filters (HB15, LOOM 1b7661f0) -- was 8C82A088, CECB64AA
 * and 0325646A */
#define MFR_PIN_KIT 0x2CFBA070u
#define MFR_PIN_KIT2 0x2CFBA070u
#define MFR_PIN_SYN 0xB63005EFu
#define MFR_PIN_SYN2 0xB63005EFu
#define MFR_PIN_BOTH 0xDB7A14CFu
#define MFR_PIN_BOTH2 0xDB7A14CFu
/* ---- the master filters' routing (spec 5.3; landing 5b, B8) ----
 * A kit's sends and a synth track's sends reach the effects through s1 / s2 (snd_acc is the block's copy). While a group filter is on or
 * fading the kits' sends (the shared kit's included) are kept apart in the stretch's master output (mix_l + at), filtered with the
 * drums' pair, and the synth tracks' sends are the melodic group's; the FX returns join after the melodic filter, the metronome
 * after the drums'. mfr_run plays a kit hit (kit), a synth note (syn) and/or the metronome with every send at 127, the drums' and
 * the melodic filter at their knobs (MS_DFILT, MS_MELF), 16 blocks: on the host's second core simulated (defer: its job held
 * until the first core waits for it, as host.c's LOOM_C2_DEFER=1, so the shared kit's post takes its second-core branch), or
 * with no second core. It keeps the sends and the output of the blocks and reads their energy: HF (the first difference's) and
 * LF (the 8-sample average's), blocks >= 6. */
#define MFR_B 16
static float mfr_keep[2][MFR_B * ERN], mfr_out[MFR_B * ERN];
static double mfr_hf, mfr_lf, mfr_ohf, mfr_olf;           /* the sends' (s1) and the output's (left) */
static uint32_t mfr_h;                          /* the sends and the output, FNV */
static int mfr_shared, mfr_bus2;                /* a block rendered a shared kit (ws_dt); its post took the second core's branch */
static int mfr_note = 4;                        /* the kit's sound a run plays (1 = the first: a kick; 4: bright) */
static uint32_t t_held_arg;
static int t_defer;
static int t_bad_plan_arm;                      /* (the next master job arms eng_host_bad_plan: the next stretch's plan) */
static uint32_t t_took1_arm;                    /* (core 1's takes when the bad plan was armed: the corrupted stretch adds none) */
static int t_master_arm;                        /* (fx_short_run: record fx_job_cur at the next master job) */
static uint32_t t_master_cur;
static int t_c2_run(void (*fn)(uint32_t), uint32_t arg)
{
    if (t_held)
        return 0;
    if (t_bad_plan_arm && fn == eng_c2_master) {
        t_bad_plan_arm = 0;
        eng_host_bad_plan = 1;
        t_took1_arm = eng_took[1];
    }
    if (t_master_arm && fn == eng_c2_master) {
        t_master_arm = 0;
        t_master_cur = fx_job_cur;
    }
    if (t_defer) {
        t_held = fn;
        t_held_arg = arg;
        return 1;
    }
    t_on_c2 = 1;
    fn(arg);
    t_on_c2 = 0;
    return 1;
}
static int t_c2_wait(void)
{
    void (*fn)(uint32_t) = t_held;
    t_held = 0;
    if (fn) {
        t_on_c2 = 1;
        fn(t_held_arg);
        t_on_c2 = 0;
    }
    return 0;
}
static int t_c2_wait_fail(void)                 /* (a failed submission: the held job never ran) */
{
    t_held = 0;
    return 1;
}
static void mfr_energy(const float *x, double *hf, double *lf)   /* blocks >= 6 */
{
    int b, i;
    for (b = 6; b < MFR_B; b++)
        for (i = 8; i < ERN; i++) {
            const float *y = x + b * ERN + i;
            double d = (double)y[0] - (double)y[-1], m = 0.0;
            int j;
            for (j = 0; j < 8; j++)
                m += (double)y[-j];
            *hf += d * d;
            *lf += (m / 8.0) * (m / 8.0);
        }
}
static int mfr_k2 = -1, mfr_v2;                 /* a second filter at its knob for the run (-1: none) */
static int mfr_at = -1, mfr_at_k, mfr_at_v;     /* filter mfr_at_k's knob set to mfr_at_v before block mfr_at (-1: never) */
static void mfr_run(int kit, int syn, int k, int v, int defer, int metro)
{
    int b, i, j;
    er_sends = kit ? 127 : 0;
    er_syn_send = syn ? 127 : 0;
    er_start(EF_OFF, 66);
    er_sends = er_syn_send = 0;
    t_defer = defer;
    t_held = 0;
    if (defer)
        engine_set_core2(t_c2_run, t_c2_wait);
    engine_master(MS_DFILT, MS_FILT_OFF);               /* (queued behind the project's own, drained at the first block) */
    engine_master(MS_MELF, MS_FILT_OFF);
    engine_master(MS_MFILT, MS_FILT_OFF);
    engine_master(MS_FRES, 0);
    if (k >= 0)
        engine_master(MS_DFILT + k, v);
    if (mfr_k2 >= 0)
        engine_master(MS_DFILT + mfr_k2, mfr_v2);
    if (kit)
        engine_key(0, mfr_note, 1, 100);
    if (syn)
        engine_key(1, 60, 1, 100);
    if (metro) {
        metro_left = 4000;
        metro_inc = 0.09f;
        metro_ph = 0.0f;
    }
    mfr_hf = mfr_lf = mfr_ohf = mfr_olf = 0.0;
    mfr_shared = mfr_bus2 = 0;
    mfr_h = 2166136261u;
    for (b = 0; b < MFR_B; b++) {
        if (b == mfr_at)
            engine_master(MS_DFILT + mfr_at_k, mfr_at_v);
        engine_render(erl, ERN, 4096);
        while (efx_clear_step() > 0)
            ;
        mfr_shared |= ws_dt >= 0;
        mfr_bus2 |= ws_bus2;
        for (j = 0; j < 2; j++)
            for (i = 0; i < ERN; i++) {
                const float x = snd_acc[j][i];
                uint32_t u;
                memcpy(&u, &x, sizeof u);
                mfr_keep[j][b * ERN + i] = x;
                mfr_h = (mfr_h ^ u) * 16777619u;
            }
        for (i = 0; i < ERN; i++)
            mfr_out[b * ERN + i] = (float)erl[2 * i] * (1.0f / 4096.0f);
        for (i = 0; i < 2 * ERN; i++)
            mfr_h = (mfr_h ^ (uint32_t)erl[i]) * 16777619u;
    }
    mfr_energy(mfr_keep[0], &mfr_hf, &mfr_lf);
    mfr_energy(mfr_out, &mfr_ohf, &mfr_olf);
    if (defer)
        engine_set_core2(0, 0);
    t_held = 0;
}
/* the MOD track on the master (landing 6, spec §6.2, §6.3; S7, S8): a lane's value through s_lock, the second core's
 * hold, the mix to 0 and back under a full pool, and a hand on a knob */
static void mod_blocks(int n)                  /* n blocks, each with the main loop's clear after it */
{
    while (n-- > 0) {
        engine_render(erl, ERN, 4096);
        while (efx_clear_step() > 0)
            ;
    }
}
static uint32_t mod_camt_run(int v)            /* a chorus at mix 100, its amount under a lane at v: the render's FNV */
{
    int b, i;
    uint32_t h = 2166136261u;
    er_mmix = 100;
    er_start(EF_CHORUS, 66);
    er_mmix = -1;
    mod_blocks(1);                             /* (the load's own commands first: the interrupt drains them) */
    s_lock(0, MODT_MST, MS_CAMT, v);
    engine_key(1, 60, 1, 100);
    for (b = 0; b < 8; b++) {
        engine_render(erl, ERN, 4096);
        while (efx_clear_step() > 0)
            ;
        for (i = 0; i < 2 * ERN; i++)
            h = (h ^ (uint32_t)erl[i]) * 16777619u;
    }
    return h;
}
static void mod_master(void)
{
    {   /* a lane on Master FX sounds (S7): the slot's knob follows the lane, and so does the audio */
        uint32_t h20, h120;
        int k20, k120, m20, m120;
        h20 = mod_camt_run(20);
        k20 = efx_host_knob(MSTS, 0);
        m20 = master_get(MST, MS_CAMT);
        h120 = mod_camt_run(120);
        k120 = efx_host_knob(MSTS, 0);
        m120 = master_get(MST, MS_CAMT);
        check("a MOD lane on Master FX's amount: the master's value and its slot's knob 0 read 20, then 120",
              m20 == 20 && k20 == 20 && m120 == 120 && k120 == 120);
        check("and the render differs between the two", h20 != h120);
        s_lock(0, MODT_MST, MS_CAMT, LOCK_NONE);
        check("the lane let go (LOCK_NONE): the knob's own value back, in the master and its slot",
              master_get(MST, MS_CAMT) == proj.master[MS_CAMT] && efx_host_knob(MSTS, 0) == proj.master[MS_CAMT] &&
              proj.master[MS_CAMT] != 120);
    }
    {   /* with the second core on the master (S8): every write held until mst_finish, then given in event order (spec 1.2) */
        int camt0, lo0, kn0, held, landed;
        er_mmix = 100;
        er_start(EF_CHORUS, 66);
        er_mmix = -1;
        mod_blocks(1);
        engine_set_core2(t_c2_run, t_c2_wait);
        t_defer = 0;
        t_held = 0;
        camt0 = master_get(MST, MS_CAMT);
        lo0 = master_get(MST, MS_EQ_LO);
        kn0 = efx_host_knob(MSTS, 0);
        mst_pend = 1;                              /* (the master's stretch is the second core's, done already) */
        mst_ran = 1;
        c2_tail = 0;
        ms_logn = 0;
        ms_logging = 1;
        mst_write_key(0, 100, 0);                  /* (a PUMP key, held meanwhile) */
        s_lock(0, MODT_MST, MS_CAMT, 20);
        s_lock(0, MODT_MST, MS_CAMT, 120);
        s_lock(0, MODT_MST, MS_EQ_LO, 30);
        held = master_get(MST, MS_CAMT) == camt0 && efx_host_knob(MSTS, 0) == kn0 && master_get(MST, MS_EQ_LO) == lo0 &&
               ms_logn == 0 && mq_n == 4;
        mst_finish();
        ms_logging = 0;
        landed = master_get(MST, MS_CAMT) == 120 && efx_host_knob(MSTS, 0) == 120 && master_get(MST, MS_EQ_LO) == 30;
        check("the second core on the master: a key and a lane's values reach neither the master nor its slot meanwhile, "
              "four entries queued",
              held && camt0 != 120 && lo0 != 30);
        check("and mst_finish gives the last one, to the master and its slot's knob (an EQ value queued beside it too)",
              landed && mq_n == 0);
        check("in event order: the key, then MS_CAMT twice and MS_EQ_LO, one entry a write",
              ms_logn == 4 && ms_log[0] == 'K' && ms_log[1] == 'a' + MS_CAMT && ms_log[2] == 'a' + MS_CAMT &&
              ms_log[3] == 'a' + MS_EQ_LO);
        engine_set_core2(0, 0);
    }
    {   /* the mix to 0 and back (spec §6.2): 0 lets the slot go, turning up claims again; under a full pool it stays dry
         * and touches nothing, and the next value after blocks come free claims them */
        int f_on, off, back, dry, claim, w;
        efx_mask_t before, mine, after;
        er_mmix = 100;
        er_start(EF_CHORUS, 66);
        er_mmix = -1;
        mod_blocks(2);
        f_on = efx_free_blocks();
        s_lock(0, MODT_MST, MS_CMIX, 0);
        mod_blocks(3);                             /* (the fade's block, then the run given back) */
        off = efx_slot_run_ef(MSTS) == EF_OFF && efx_free_blocks() == f_on + 3;
        s_lock(0, MODT_MST, MS_CMIX, 64);
        mod_blocks(2);
        back = efx_slot_run_ef(MSTS) == EF_CHORUS && efx_slot_held(MSTS) && efx_free_blocks() == f_on;
        check("a lane on Master FX's mix at 0: the slot lets go, its three blocks back in the pool", off);
        check("and at 64 it claims them again", back);
        s_lock(0, MODT_MST, MS_CMIX, 0);
        mod_blocks(3);
        before = efx_send_used;                    /* (every free block claimed: marked as a place's) */
        memset(&mine, 0, sizeof mine);
        for (w = 0; w < efx_nb; w++)
            if (!efx_meets(&efx_send_used, w, 1))
                efx_mark(&mine, w, 1);
        for (w = 0; w < (int)(sizeof mine.w / sizeof mine.w[0]); w++)
            efx_send_used.w[w] |= mine.w[w];
        s_lock(0, MODT_MST, MS_CMIX, 64);
        mod_blocks(3);
        after = efx_send_used;
        dry = efx_free_blocks() == 0 && efx_slot_run_ef(MSTS) == EF_OFF && !efx_slot_held(MSTS) &&
              efx_host_run(MSTS) == 0;
        for (w = 0; w < (int)(sizeof mine.w / sizeof mine.w[0]); w++) {
            dry &= (after.w[w] & ~mine.w[w]) == before.w[w];   /* (the master marked nothing of its own) */
            efx_send_used.w[w] &= ~mine.w[w];      /* (and the blocks free again) */
        }
        check("a full pool: the lane's 64 stays dry and the master's slot takes no block", dry);
        s_lock(0, MODT_MST, MS_CMIX, 70);
        mod_blocks(2);
        claim = efx_slot_run_ef(MSTS) == EF_CHORUS && efx_slot_held(MSTS);
        check("and once blocks are free, the lane's next value claims them", claim);
    }
    {   /* the hand (spec §6.3): a knob turned lets a lane on it go -- a master value's, and a track's */
        int m, t;
        er_start(EF_OFF, 66);
        mod_blocks(1);
        seq.mod_hn = 0;
        engine_master(MS_EQ_LO, 70);
        drain();
        m = seq.mod_hn == 1 && seq.mod_hq[0] == (uint16_t)(MODT_MST << 9 | MS_EQ_LO);
        seq.mod_hn = 0;
        engine_set(1, TP_CUT, 50);
        drain();
        t = seq.mod_hn == 1 && seq.mod_hq[0] == (uint16_t)(1 << 9 | TP_CUT);
        check("C_MASTER on the low EQ queues the hand on the master's MS_EQ_LO", m);
        check("C_PARAM on T2's cutoff queues the hand on (T2, TP_CUT)", t);
        seq.mod_hn = 0;
    }
}
static int mfr_same(const float *a, const float *b, int n)   /* (== : a +0 and a -0 are the same sample) */
{
    int i, ok = 1;
    for (i = 0; i < n; i++)
        ok &= a[i] == b[i];
    return ok;
}
/* within tol of each other at every sample (a NaN is not) */
static int mfr_near(const float *a, const float *b, int n, double tol)
{
    int i, ok = 1;
    for (i = 0; i < n; i++)
        ok &= fabs((double)a[i] - (double)b[i]) <= tol;
    return ok;
}
static const double mfr_tol = 1.0 * (4194303.0 / 4096.0) / (double)(1u << FQ_GRP);   /* (vol times the codec's scale over
                                                          * the read-back's 4096, times 2^-FQ_GRP: the melodic HP check) */
/* ---- a kind change in flight ----
 * engine_set_all publishes the project's bytes (ppar, the array the synth reads) and then queues C_ALL (the copy the kit
 * path reads, epar). An interrupt landing between the two renders a block where the project's byte says the new engine
 * and engine.c's copy still says the old kit: synth_prepare derives the new kind's Insert 2 and render_sub's kit path
 * then tells the slots the old kit's again. The stretch after the load's C_ALL has to derive them once more -- the
 * set-up's cache must not keep the derive the kit path has overwritten. (project_apply's host hook cannot reach this
 * window: it is inside engine_set_all, between its publish and its command.) */
static void kind_flight(void)
{
    efx_slot_t *s2 = synth_slot(SY, 0, 1);
    int b, n;
    er_k2 = EF_RING;                            /* the kit's Insert 2, so the slots it tells are not the new kind's */
    er_k2mix = 127;
    er_start(EF_OFF, 66);
    engine_render(erl, ERN, 4096);              /* (a block with the kit: its slots told, its copy settled) */
    while (efx_clear_step() > 0)
        ;
    check("a kind change in flight: the kit's Insert 2 is the ring before it", efx_slot_ef(s2) == EF_RING);
    /* the publish, as engine_set_all's first half does it: the project's bytes into the array the synth reads */
    proj.trk[0].par[TP_ENGINE] = EG_PM;
    proj.trk[0].par[TP_I2EF] = EF_DELAY;
    proj.trk[0].par[TP_I2MODE] = 0;
    for (n = 0; n < 3; n++)
        proj.trk[0].par[TP_I2K1 + n] = EFX[EF_DELAY].def[n];
    for (n = 0; n < 4; n++)
        proj.trk[0].par[TP_I2X1 + n] = EFX[EF_DELAY].xdef[n];
    proj.trk[0].par[TP_I2MIX] = 100;
    memcpy(ppar[0], proj.trk[0].par, (size_t)NTP);
    engine_render(erl, ERN, 4096);              /* (the interrupt in the gap: engine.c's copy still says kit) */
    while (efx_clear_step() > 0)
        ;
    engine_set_all(0);                          /* (then the command the load queues) */
    for (b = 0; b < 20; b++) {
        engine_render(erl, ERN, 4096);
        while (efx_clear_step() > 0)
            ;
    }
    check("a kind change in flight: the C_ALL arrives, the kit path has overwritten the slots, and the track's "
          "Insert 2 is the new kind's again (the delay) -- not the kit's ring, and not off",
          efx_slot_ef(s2) == EF_DELAY);
}
/* ---- the kits' masks (step 6's review hand-off, step 7 Task 10): the voices of one kit rendered in a stretch, each
 * once -- by drumline_render (every voice), the shared kit's parts on either core (drumline_render_mask) -- held by
 * engine.c's host array outside drumline_t, armed by render_sub's prep (host_kit_arm). In a child, armed as the prep
 * arms: one kit's voice marked twice aborts naming the track and the voice (mask_twice); the same voice after a re-arm,
 * the next stretch, passes (mask_new_stretch) */
static int kit_child(int rearm, char *buf, size_t cap)
{
    int fd[2], st;
    ssize_t got;
    size_t at = 0;
    pid_t pid;
    fflush(stdout);
    fflush(stderr);
    if (pipe(fd))
        return -1;
    if (!(pid = fork())) {
        close(fd[0]);
        dup2(fd[1], 2);
        host_kit_arm();
        eng_host_kit_mark(2, 1u << 3 | 1u << 5);   /* (the shared kit's first core's part) */
        eng_host_kit_mark(2, 1u << 4);             /* (a voice of the second core's: disjoint) */
        if (rearm)
            host_kit_arm();
        eng_host_kit_mark(2, 1u << 3);             /* (voice 3 again: the same stretch, or the next) */
        fprintf(stderr, "kit marks: passed\n");
        fflush(stderr);
        _exit(0);
    }
    close(fd[1]);
    while (at + 1 < cap && (got = read(fd[0], buf + at, cap - 1 - at)) > 0)
        at += (size_t)got;
    buf[at] = 0;
    close(fd[0]);
    if (waitpid(pid, &st, 0) != pid)
        return -1;
    if (WIFSIGNALED(st))
        return 128 + WTERMSIG(st);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static void kit_masks(void)
{
    static char out[2048];
    int rc = kit_child(0, out, sizeof out);
    check("mask_twice: a kit's voice rendered twice in one stretch aborts, naming the track and the voice",
          rc == 128 + SIGABRT && strstr(out, "kit track 2's voice 3 rendered twice") && !strstr(out, "passed"));
    if (rc != 128 + SIGABRT)
        printf("    (exit %d) %s", rc, out);
    rc = kit_child(1, out, sizeof out);
    check("mask_new_stretch: the same voice after a re-arm (the next stretch's prep) passes",
          rc == 0 && strstr(out, "kit marks: passed"));
    if (rc != 0)
        printf("    (exit %d) %s", rc, out);
}
/* ---- the kits' post, fused (step 7, Task 16: spec 4.7 item 6) ----
 * drum_post adds a kit's four sums with a glide each -- its level and pan into perc_l/perc_r, its level into both
 * sends (dsn1, dsn2) -- and the send's glide is advanced twice, the second from where the first left it, the target
 * taken within 1e-5 after each. add_glide4 does the four in one pass, each cell the same float operations in the same
 * order, so every buffer and every glide's cur must be what the four calls left. The cases are the pass's branches:
 * every glide at rest, each glide moving alone, all moving, a resting glide at 0 (the skip: an infinity times 0 is a
 * NaN), a source cell of infinity under a 0 gain, a send that lands inside 1e-5 in the first call, so the second
 * starts at rest, a kit at level 0 whose glides all rest at 0 (nothing adds: nothing is written and no glide moves, so
 * the pass returns at its head guard), and a send landing exactly at 0 in its first call -- the second then rests
 * while the first moved, which only a -0.0f source cell can tell from a resting send. */
static float g4_l[ERN], g4_r[ERN], g4_a[ERN], g4_b[ERN], g4_base[ERN];
static void g4_case(const char *what, glide_t gl, glide_t gr, glide_t gs)
{
    static float pl[2][ERN], pr[2][ERN], s1[2][ERN], s2[2][ERN];
    glide_t rl = gl, rr = gr, rs = gs;                /* (the four calls') */
    int i, ok;
    for (i = 0; i < ERN; i++) {
        pl[0][i] = pl[1][i] = g4_base[i];
        pr[0][i] = pr[1][i] = g4_base[i] * 0.5f;
        s1[0][i] = s1[1][i] = g4_base[i] * 0.25f;
        s2[0][i] = s2[1][i] = g4_base[i] * -0.75f;
    }
    add_glide(pl[0], g4_l, &rl, ERN);
    add_glide(pr[0], g4_r, &rr, ERN);
    add_glide(s1[0], g4_a, &rs, ERN);
    add_glide(s2[0], g4_b, &rs, ERN);
    add_glide4(pl[1], pr[1], s1[1], s2[1], g4_l, g4_r, g4_a, g4_b, &gl, &gr, &gs, ERN);
    ok = !memcmp(pl[0], pl[1], sizeof pl[0]) && !memcmp(pr[0], pr[1], sizeof pr[0]) &&
         !memcmp(s1[0], s1[1], sizeof s1[0]) && !memcmp(s2[0], s2[1], sizeof s2[0]) &&
         !memcmp(&rl, &gl, sizeof gl) && !memcmp(&rr, &gr, sizeof gr) && !memcmp(&rs, &gs, sizeof gs);
    check(what, ok);
}
/* a kit at level 0 (or muted) whose glides all rest at 0: nothing adds, so the pass returns at its head guard. The
 * four calls return before their loops too, so a comparison against them would pass with or without the guard; this
 * asserts what is at stake instead -- every buffer and every glide exactly as seeded. (A guard that is too wide is
 * not observed here: in this state every guard of the intended kind returns, so a guard dropping a whole sum passes
 * this case too -- see the kit wet only case for that.) */
static void g4_quiet(void)
{
    static float pl[ERN], pr[ERN], s1[ERN], s2[ERN];
    glide_t gl = {0.0f, 0.0f}, gr = {0.0f, 0.0f}, gs = {0.0f, 0.0f};
    int i, ok = 1;
    for (i = 0; i < ERN; i++) {
        pl[i] = g4_base[i];
        pr[i] = g4_base[i] * 0.5f;
        s1[i] = g4_base[i] * 0.25f;
        s2[i] = g4_base[i] * -0.75f;
    }
    add_glide4(pl, pr, s1, s2, g4_l, g4_r, g4_a, g4_b, &gl, &gr, &gs, ERN);
    for (i = 0; i < ERN; i++)
        if (pl[i] != g4_base[i] || pr[i] != g4_base[i] * 0.5f || s1[i] != g4_base[i] * 0.25f ||
            s2[i] != g4_base[i] * -0.75f)
            ok = 0;
    check("  a kit at level 0 (or muted), its glides all at rest at 0: no write, no glide moves",
          ok && gl.cur == 0.0f && gl.tgt == 0.0f && gr.cur == 0.0f && gr.tgt == 0.0f && gs.cur == 0.0f &&
              gs.tgt == 0.0f);
}
static void g4_seed(void)
{
    int i;
    for (i = 0; i < ERN; i++) {
        g4_l[i] = (float)(i % 11) * 0.0625f - 0.25f;
        g4_r[i] = (float)(i % 7) * -0.125f + 0.375f;
        g4_a[i] = (float)(i % 5) * 0.25f - 0.5f;
        g4_b[i] = (float)(i % 3) * 0.125f - 0.125f;
        g4_base[i] = (float)(i % 13) * 0.0625f;
    }
}
static void drum_glide4(void)
{
    const glide_t l_rest = {0.5f, 0.5f}, r_rest = {0.25f, 0.25f}, s_rest = {0.75f, 0.75f};
    const glide_t z = {0.0f, 0.0f};
    int i;
    g4_seed();
    g4_case("a kit's post fused: every glide at rest is the four calls, bit for bit", l_rest, r_rest, s_rest);
    g4_case("  its level's glide alone moving (perc_l nudged, not the pan or the send)", (glide_t){0.5f, 0.9f},
            r_rest, s_rest);
    g4_case("  its pan's glide alone moving (perc_r)", l_rest, (glide_t){0.25f, -0.1f}, s_rest);
    g4_case("  the send's glide alone moving (both dsn1 and dsn2 advance from it)", l_rest, r_rest,
            (glide_t){0.75f, 0.2f});
    g4_case("  all three moving", (glide_t){0.5f, 0.05f}, (glide_t){0.25f, 0.6f}, (glide_t){0.75f, 0.1f});
    g4_case("  a glide at 0 at rest adds nothing (its sources are left alone)", z, r_rest, s_rest);
    g4_case("  the send at 0 at rest adds nothing into either sum", l_rest, r_rest, z);
    g4_quiet();
    for (i = 0; i < ERN; i += 17) {                   /* (an infinity times the 0 skip: a NaN if it is not skipped) */
        g4_l[i] = INFINITY;
        g4_a[i] = INFINITY;
        g4_b[i] = -INFINITY;
    }
    g4_case("  an infinite source cell under a 0 gain is not multiplied (the skip holds)", z, r_rest, z);
    g4_case("  and the same infinities under a moving glide are the calls' (infinity either way)", (glide_t){0.0f, 0.5f},
            r_rest, (glide_t){0.0f, 0.25f});
    g4_seed();                                         /* (each case on clean sources: the infinities were the last's) */
    g4_case("  the send's first call lands inside 1e-5: its snap is the calls' (the pass is the calls here)", l_rest,
            r_rest, (glide_t){0.5f, 0.5f + 1e-6f});
    /* the first send call lands *exactly* at 0 and takes its target, so the second call rests and writes nothing. Only
     * a -0.0 cell can tell a resting call from a moving one: a moving call adds b[i] * 0.0f to s2, and -0.0f + 0.0f is
     * +0.0f (a whole-sum guard returns before both, which this case would still pass) */
    g4_case("  the send lands at 0 in its first call: its second rests, and the -0.0f cells stay", l_rest, r_rest,
            (glide_t){1e-6f, 0.0f});
}
/* claim_cost_test (spec §5.3, plan Task 3): a claim of a track's run takes the whole run only when the unclaimed work
 * left at least covers the claim's cost; otherwise one item at a time. Fixtures set the queue, pack it and write
 * ws_pc / ws_pre directly (item costs 6 and 1): the old count rule and the cost rule agree on light runs, and differ
 * only where a multi-item run's cost exceeds the work left while the count left is still at least k. ws_costs is
 * checked on real voices: a sounding voice 4 on the host, a silent/borrowed lead and a kit item floored at 1 */
static void claim_fixture(int n, const int8_t *ord, const uint8_t *r0, const uint8_t *r1, const uint16_t *pc)
{
    int i;
    for (i = 0; i < n; i++) {
        ws_ord[i] = ord[i];
        ws_r0[i] = r0[i];
        ws_r1[i] = r1[i];
    }
    ws_n = n;
    ws_pack();
    for (i = 0; i <= n; i++) {
        ws_pc[i] = pc[i];
        ws_pre[i] = (uint32_t)pc[i] | ((~(uint32_t)pc[i] & 0xFFFFu) << 16);
    }
}
static void claim_cost_test(void)
{
    static const int8_t ord7[7] = {0, 1, 2, 3, 4, 5, 6}, ord6[6] = {0, 1, 2, 3, 4, 5};
    static const uint8_t bot_run7[7] = {1, 2, 3, 1, 1, 1, 1}, bot_run7_r1[7] = {3, 2, 1, 1, 1, 1, 1};
    static const uint8_t top_run7[7] = {1, 1, 1, 1, 1, 2, 3}, top_run7_r1[7] = {1, 1, 1, 1, 3, 2, 1};
    static const uint8_t bot_run6[6] = {1, 2, 3, 1, 1, 1}, bot_run6_r1[6] = {3, 2, 1, 1, 1, 1};
    static const uint8_t top_run6[6] = {1, 1, 1, 1, 2, 3}, top_run6_r1[6] = {1, 1, 1, 3, 2, 1};
    static const uint8_t single6[6] = {1, 1, 1, 1, 1, 1};
    static const uint16_t heavy_bot7[8] = {0, 6, 12, 18, 19, 20, 21, 22};      /* (3 x 6 bottom, 4 x 1 left) */
    static const uint16_t light_bot6[7] = {0, 1, 2, 3, 9, 15, 21};             /* (3 x 1 bottom, 3 x 6 left) */
    static const uint16_t heavy_top7[8] = {0, 1, 2, 3, 4, 10, 16, 22};         /* (4 x 1 bottom, 3 x 6 top) */
    static const uint16_t light_top6[7] = {0, 6, 12, 18, 19, 20, 21};          /* (3 x 6 bottom, 3 x 1 top) */
    static const uint16_t single_heavy[7] = {0, 6, 7, 8, 9, 10, 11};
    int8_t it[NVOICE + NDVOICE];
    uint32_t post;
    int32_t cur, top;
    int k;

    claim_fixture(7, ord7, bot_run7, bot_run7_r1, heavy_bot7);
    ws_a = ws_b = 0;
    cur = 0;
    k = ws_take1k(7, &cur, it, &post);
    check("claim_cost: a heavy 3-item run with light work left takes one item at a time (k = 1)", k == 1);
    claim_fixture(6, ord6, bot_run6, bot_run6_r1, light_bot6);
    ws_a = ws_b = 0;
    cur = 0;
    k = ws_take1k(6, &cur, it, &post);
    check("claim_cost: a light 3-item run with heavy work left takes the whole run", k == 3);
    ws_pre[0] ^= 1u;                             /* (a damaged checked word: the second core clamps to one) */
    ws_a = ws_b = 0;
    cur = 0;
    k = ws_take1k(6, &cur, it, &post);
    check("claim_cost: a damaged checked prefix word clamps the second core to one item", k == 1);
    claim_fixture(6, ord6, single6, single6, single_heavy);
    ws_a = ws_b = 0;
    cur = 0;
    k = ws_take1k(6, &cur, it, &post);
    check("claim_cost: a heavy single-item run is trivially whole (k = 1)", k == 1);

    claim_fixture(7, ord7, top_run7, top_run7_r1, heavy_top7);
    ws_a = ws_b = 0;
    k = ws_take0k(&top);
    check("claim_cost: a heavy 3-item top run with light work left takes one item at a time (k = 1)", k == 1);
    claim_fixture(6, ord6, top_run6, top_run6_r1, light_top6);
    ws_a = ws_b = 0;
    k = ws_take0k(&top);
    check("claim_cost: a light 3-item top run with heavy work left takes the whole run", k == 3);
    claim_fixture(6, ord6, single6, single6, single_heavy);
    ws_a = ws_b = 0;
    k = ws_take0k(&top);
    check("claim_cost: a heavy single-item top run is trivially whole (k = 1)", k == 1);

    {                                            /* the cost rule taking a run the count rule refused, and the
                                                  * other core's cursor moving the work left (the meeting point) */
        static const int8_t ord4[4] = {0, 1, 2, 3}, ord8[8] = {0, 1, 2, 3, 4, 5, 6, 7};
        static const uint8_t bot4[4] = {1, 2, 3, 1}, bot4_r1[4] = {3, 2, 1, 1};
        static const uint8_t top4[4] = {1, 1, 2, 3}, top4_r1[4] = {1, 3, 2, 1};
        static const uint8_t bot8[8] = {1, 2, 1, 1, 1, 1, 1, 1}, bot8_r1[8] = {2, 1, 1, 1, 1, 1, 1, 1};
        static const uint8_t top8[8] = {1, 1, 1, 1, 1, 1, 1, 2}, top8_r1[8] = {1, 1, 1, 1, 1, 1, 2, 1};
        static const uint16_t light_bot4[5] = {0, 1, 2, 3, 9};               /* (3 x 1 bottom, one 6 left: the
                                                                              * count rule's 4 - 3 < 3 refused it) */
        static const uint16_t light_top4[5] = {0, 6, 7, 8, 9};               /* (one 6 bottom, 3 x 1 top) */
        static const uint16_t pair_bot8[9] = {0, 6, 12, 16, 20, 24, 28, 32, 36};   /* (2 x 6 bottom, 6 x 4) */
        static const uint16_t pair_top8[9] = {0, 4, 8, 12, 16, 20, 24, 30, 36};    /* (6 x 4, 2 x 6 top) */

        claim_fixture(4, ord4, bot4, bot4_r1, light_bot4);
        ws_a = ws_b = 0;
        cur = 0;
        k = ws_take1k(4, &cur, it, &post);
        check("claim_cost: a light 3-item run with one heavy item left takes the whole run (the count rule took 1)",
              k == 3);
        claim_fixture(4, ord4, top4, top4_r1, light_top4);
        ws_a = ws_b = 0;
        k = ws_take0k(&top);
        check("claim_cost: a light 3-item top run with one heavy item left takes the whole run (the count rule took 1)",
              k == 3);
        claim_fixture(8, ord8, bot8, bot8_r1, pair_bot8);
        ws_a = ws_b = 0;
        cur = 0;
        k = ws_take1k(8, &cur, it, &post);
        check("claim_cost: a 2-item run with the queue's work left takes the whole run", k == 2);
        claim_fixture(8, ord8, bot8, bot8_r1, pair_bot8);
        ws_a = 0;
        ws_b = 4;                                /* (the first core has the top four: 8 units left past the run) */
        cur = 0;
        k = ws_take1k(8, &cur, it, &post);
        check("claim_cost: the first core's cursor shrinks the work left: the same run one item at a time", k == 1);
        claim_fixture(8, ord8, top8, top8_r1, pair_top8);
        ws_a = ws_b = 0;
        k = ws_take0k(&top);
        check("claim_cost: a 2-item top run with the queue's work left takes the whole run", k == 2);
        claim_fixture(8, ord8, top8, top8_r1, pair_top8);
        ws_a = 4;                                /* (the second core has the bottom four: 8 units left) */
        ws_b = 0;
        k = ws_take0k(&top);
        check("claim_cost: the second core's cursor shrinks the work left: the same top run one item at a time",
              k == 1);
        ws_a = ws_b = 0;
    }

    er_start(EF_OFF, 66);
    synth_note_on(SY, 1, 60, 100, 0, 1);          /* (track 1 is a hybrid: voice 0 sounds; voice 15 stays free) */
    ws_n = 3;
    ws_ord[0] = 0;
    ws_ord[1] = (int8_t)(NVOICE - 1);
    ws_ord[2] = (int8_t)NVOICE;
    ws_costs();
    check("claim_cost: ws_costs floors a silent/borrowed lead at 1 and a kit item at 1 (a sounding voice is 4)",
          ws_pc[0] == 0 && ws_pc[1] == 4 && ws_pc[2] == 5 && ws_pc[3] == 6 &&
          ws_pre_get(0) == 0 && ws_pre_get(1) == 4 && ws_pre_get(2) == 5 && ws_pre_get(3) == 6);
    ws_pre[2] ^= 1u;
    check("claim_cost: a damaged checked word reads as a failed check (-1)", ws_pre_get(2) == -1);
}

/* ---- the lagged sends' pieces in the engine (Part 2, Task 7): a first-stretch look-ahead, a shorter block, a damaged
 * plan word. The second core is t_c2_run inline (t_defer 0), the two sends a delay and a plate. */
static void fx_test_start(void)
{
    er_fx1 = EF_DELAY;
    er_fx2 = EF_REVERB;
    er_syn_send = 127;
    er_start(EF_OFF, 66);
    er_fx1 = er_fx2 = EF_OFF;
    er_syn_send = 0;
    fx_job_open = 0;
    fx_job_cur = fx_job_total = 0;
    fx_job_st[0].live = fx_job_st[1].live = 0;
    la_ok = 0;
    la_n = 0;
    la_frames = 0;
    t_defer = 0;
    t_held = 0;
    t_bad_plan_arm = 0;
    t_took1_arm = 0;
    t_master_arm = 0;
    t_master_cur = 0;
    eng_host_bad_plan = 0;
    eng_host_fx_upfront = 0;
    engine_set_core2(t_c2_run, t_c2_wait);
}
static void fx_cut_at(uint32_t n, uint32_t at)         /* (a look-ahead queue for the block: one cut at frame at) */
{
    la_ok = 1;
    la_frames = (uint16_t)n;
    la_n = 1;
    la_q[0].at = (uint16_t)at;
    la_q[0].kind = LA_CUT;
    la_q[0].trk = 0;
    la_q[0].a = la_q[0].b = 0;
    la_q[0].c = 0;
}
static uint32_t fx_out_hash(const int32_t *o, uint32_t n, uint32_t h)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        h = (h ^ (uint32_t)o[2u * i]) * 16777619u;
        h = (h ^ (uint32_t)o[2u * i + 1u]) * 16777619u;
    }
    return h;
}
static uint32_t fx_short_run(int upfront, int *ok)
{
    int32_t o[2 * ERN];
    uint32_t h = 2166136261u;
    int b;
    fx_test_start();
    eng_host_fx_upfront = (uint8_t)upfront;
    engine_key(1, 60, 1, 100);
    for (b = 0; b < 6; b++) {
        const uint32_t n = b == 3 || b == 4 ? 128u : ERN;
        if (b == 3) {
            fx_cut_at(n, 64);                         /* (the shorter block, two stretches: the last ensures to snd_n) */
            t_master_arm = 1;                         /* (the master job after the first stretch: fx_job_cur is its due) */
            t_master_cur = 0;
        }
        engine_render(o, n, 4096);
        while (efx_clear_step() > 0)
            ;
        if (!upfront && (b == 3 || b == 4)) {
            const uint32_t want = b == 3 ? 256u : 128u;
            if (!(fx_job_open == 0 && fx_job_cur == fx_job_total && fx_job_total == want &&
                  (fx_due_word >> 16) == (~fx_due_word & 0xFFFFu) && (fx_due_word & 0xFFFFu) == want))
                *ok = 0;
            if (b == 3 && (t_master_arm || t_master_cur != 64u))
                *ok = 0;                              /* (the first stretch's due, not the whole job) */
        }
        h = fx_out_hash(o, n, h);
    }
    eng_host_fx_upfront = 0;
    engine_set_core2(0, 0);
    return h;
}
static uint32_t fx_bad_plan_run(int corrupt, int *ok)
{
    int32_t o[2 * ERN];
    uint32_t h = 2166136261u;
    int b;
    fx_test_start();
    engine_key(1, 60, 1, 100);
    for (b = 0; b < 5; b++) {
        if (b == 3) {
            fx_cut_at(ERN, 64);                       /* (two stretches: the second's plan is the one corrupted) */
            if (corrupt)
                t_bad_plan_arm = 1;
        }
        engine_render(o, ERN, 4096);
        while (efx_clear_step() > 0)
            ;
        if (b == 3 && corrupt) {
            if (eng_host_bad_plan || t_bad_plan_arm || eng_items_both || eng_items_lost ||
                eng_took[1] != t_took1_arm)
                *ok = 0;                              /* (core 1 took nothing in the corrupted stretch) */
            if (!(fx_job_open == 0 && fx_job_cur == fx_job_total && fx_job_total == 256 &&
                  (fx_due_word >> 16) == (~fx_due_word & 0xFFFFu) && (fx_due_word & 0xFFFFu) == 256))
                *ok = 0;                              /* (core 0 completed the second stretch's due itself) */
        }
        h = fx_out_hash(o, ERN, h);
    }
    t_bad_plan_arm = 0;
    eng_host_bad_plan = 0;
    engine_set_core2(0, 0);
    return h;
}
/* the render loop's own first stretch for the queue (engine.c render's while loop: the look-ahead's stretch, clamped by
 * n - done with done 0, STRETCH_MAX and at least 1) */
static uint32_t fx_render_k(uint32_t n)
{
    uint32_t i = 0, k;
    la_play(0, &i);
    k = (i < la_n ? la_q[i].at : n) - 0u;
    if (k > n)
        k = n;
    if (k > STRETCH_MAX)
        k = STRETCH_MAX;
    if (!k)
        k = 1;
    return k;
}
static void fx_first_k_test(void)
{
    int ok = 1;
    la_ok = 1;
    la_frames = 256;
    la_n = 2;
    la_q[0] = (la_ev_t){0, LA_CUT, 0, 0, 0, 0};
    la_q[1] = (la_ev_t){24, LA_CUT, 0, 0, 0, 0};
    ok &= fx_first_k(256) == 24 && fx_render_k(256) == 24;
    la_n = 1;
    la_q[0] = (la_ev_t){0, LA_CUT, 0, 0, 0, 0};
    ok &= fx_first_k(256) == 256 && fx_render_k(256) == 256;
    la_q[0] = (la_ev_t){300, LA_CUT, 0, 0, 0, 0};
    ok &= fx_first_k(256) == 256 && fx_render_k(256) == 256;   /* (past the block: n - done) */
    la_frames = 512;
    ok &= fx_first_k(512) == 256 && fx_render_k(512) == 256;   /* (past STRETCH_MAX) */
    la_n = 0;
    la_frames = 0;
    ok &= fx_first_k(0) == 1 && fx_render_k(0) == 1;           /* (at least 1) */
    la_frames = 128;
    ok &= fx_first_k(256) == 256;                      /* (another block size: no look-ahead, the whole job) */
    la_ok = 0;
    ok &= fx_first_k(256) == 256;
    la_ok = 1;
    la_frames = 16;
    la_n = 2;
    ok &= fx_first_k(16) == 16;                        /* (capped at n, as the loop's k) */
    la_ok = 0;
    la_n = 0;
    la_frames = 0;
    check("fx_first_k: the look-ahead's first event after frame 0, clamped as the render loop's k, equals it", ok);
}
/* fx_done's failed wait (the Review Focus path): the job's first 96 frames made, then the wait reports failure; the
 * first core completes the missing pieces from fx_job_cur and ends it. The next block's output must equal the same
 * job done up front (fail 0): a restarted send or a missing end() changes the effect state and so the output */
static uint32_t fx_done_fail_run(int fail, int *ok)
{
    int32_t o[2 * ERN];
    uint32_t h = 2166136261u;
    int b;
    fx_test_start();
    engine_key(1, 60, 1, 100);
    for (b = 0; b < 12; b++) {                         /* (the sends fill: a restart's extra frames reach the next block's return) */
        engine_render(o, ERN, 4096);
        while (efx_clear_step() > 0)
            ;
    }
    fx_lag_on[0] = (uint8_t)efx_slot_lags(EFXS(0));
    fx_lag_on[1] = (uint8_t)efx_slot_lags(EFXS(1));
    if (fail) {
        fx_c2 = 1;
        fx_begin_block();
        fx_ensure(96);
        if (!(fx_job_open == 1 && fx_job_cur == 96))
            *ok = 0;                                   /* (the failure path has a saved cursor to resume from) */
        engine_set_core2(t_c2_run, t_c2_wait_fail);
        fx_done();
        if (!(fx_job_open == 0 && fx_job_cur == fx_job_total && fx_job_total == snd_n &&
              (fx_due_word >> 16) == (~fx_due_word & 0xFFFFu) && (fx_due_word & 0xFFFFu) == snd_n))
            *ok = 0;
        engine_set_core2(t_c2_run, t_c2_wait);
    } else {
        fx_begin_block();
        fx_ensure(fx_job_total);
        if (!(fx_job_open == 0 && fx_job_cur == fx_job_total && fx_job_total == snd_n))
            *ok = 0;
    }
    engine_render(o, ERN, 4096);                       /* (the next block's output) */
    while (efx_clear_step() > 0)
        ;
    h = fx_out_hash(o, ERN, h);
    engine_set_core2(0, 0);
    return h;
}
static void fx_job_engine_cases(void)
{
    int ok1 = 1, ok2 = 1, ok3 = 1, ok4 = 1, ok5 = 1, ok6 = 1;
    uint32_t h_new, h_ref, h_bad, h_plain, h_fail, h_up;
    fx_first_k_test();
    h_new = fx_short_run(0, &ok1);
    h_ref = fx_short_run(1, &ok2);
    check("shorter block (n < snd_n): the last stretch ensures to snd_n, ends the send, outputs match the whole job",
          ok1 && ok2 && h_new == h_ref);
    h_bad = fx_bad_plan_run(1, &ok3);
    h_plain = fx_bad_plan_run(0, &ok4);
    check("a damaged plan word: core 1 takes nothing and runs no ensure; core 0 completes the due, outputs equal",
          ok3 && ok4 && h_bad == h_plain);
    h_fail = fx_done_fail_run(1, &ok5);
    h_up = fx_done_fail_run(0, &ok6);
    check("fx_done: a failed wait completes the job from fx_job_cur and ends it; the next block equals the whole job",
          ok5 && ok6 && h_fail == h_up);
    {   /* the damaged due word resumes from the volatile cursor and completes the job */
        int32_t o[2 * ERN];
        int ok = 1;
        fx_test_start();
        engine_key(1, 60, 1, 100);
        engine_render(o, ERN, 4096);
        while (efx_clear_step() > 0)
            ;
        fx_lag_on[0] = (uint8_t)efx_slot_lags(EFXS(0));
        fx_lag_on[1] = (uint8_t)efx_slot_lags(EFXS(1));
        snd_n = ERN;
        fx_begin_block();
        fx_ensure(96);
        ok &= fx_job_open == 1 && fx_job_cur == 96;
        fx_due_word = 0xDEADBEEFu;                     /* (damaged: the checked due word fails) */
        fx_due_ensure(256);
        ok &= fx_job_open == 0 && fx_job_cur == 256 && fx_job_total == 256 &&
              (fx_due_word >> 16) == (~fx_due_word & 0xFFFFu) && (fx_due_word & 0xFFFFu) == 256;
        check("fx_due_ensure: a damaged due word resumes from fx_job_cur and completes to snd_n, ending the job", ok);
        fx_job_open = 0;
        fx_job_cur = fx_job_total = 0;
        engine_set_core2(0, 0);
    }
}

/* ---- the guard's tail trim (engine_load, synth.c synth_trim_tail) block by block: with the output ring a lone
 * over-budget block trims nothing, the second in a row and every one after it a tail each, and any block between that is
 * not over -- the load under the budget, or a spare block ahead -- starts the count again; with no ring the first over
 * block trims ---- */
static uint32_t trim_block(uint32_t pct, int ahead)  /* one block; the trims its report made */
{
    const uint32_t was = synth_load_trims;
    engine_render(erl, ERN, 4096);
    engine_load(pct, ahead);
    return synth_load_trims - was;
}
static void trim_run_tests(void)
{
    uint32_t one, calm, two, three, spare, again, none;
    int k, b;
    er_start(EF_OFF, 66);
    engine_set(1, TP_R, 120);
    for (k = 0; k < 7; k++)
        engine_key(1, 48 + 3 * k, 1, 100);
    for (b = 0; b < 4; b++)
        trim_block(60, 1);
    for (k = 0; k < 7; k++)
        engine_key(1, 48 + 3 * k, 0, 0);
    for (b = 0; b < 4; b++)
        trim_block(60, 1);
    one = trim_block(120, 0);
    calm = trim_block(60, 0) + trim_block(120, 0) + trim_block(120, 1) + trim_block(120, 0);
    two = trim_block(120, 0);
    spare = trim_block(120, 1);
    again = trim_block(120, 0);
    three = trim_block(120, 0);
    check("trim: with the ring a lone over-budget block trims no tail", one == 0);
    check("trim: nor one after a block under the budget, nor one after a block with a spare ahead", calm == 0 && again == 0);
    check("trim: the second over-budget block in a row trims one", two == 1 && three == 1 && spare == 0);
    trim_block(60, 1);
    none = trim_block(95, -1);
    check("trim: with no ring the first block over the line trims one", none == 1);
}

/* the tail pool under the guard: it empties and shuts at the second over-budget block in a row, before a trip takes an
 * effect or a voice, and opens again once the load is down and the guard has let go */
static int pool_rings(void)
{
    int n = 0;
    for (int i = 0; i < TAIL_N; i++)
        n += synth_host_tail_note(SY, i) >= 0 && !synth_host_tail_ending(SY, i);
    return n;
}
static int pool_note(int note, uint32_t pct)     /* a grand's note let go, a second in: the slots ringing on after it */
{
    engine_key(1, note, 1, 100);
    for (int b = 0; b < 172; b++)
        trim_block(pct, 1);
    engine_key(1, note, 0, 0);
    trim_block(pct, 1);
    trim_block(pct, 1);
    return pool_rings();
}
static void pool_guard_tests(void)
{
    int k, one, lone, three, two, trip, shut, held, open;
    er_start(EF_OFF, 66);
    for (k = 0; k < NPRESETS && strcmp(PRESETS[k].name, "grand"); k++) ;
    for (int p = 0; k < NPRESETS && p < NTP_SOUND; p++)
        engine_set(1, p, PRESETS[k].par[p]);
    engine_set(1, TP_R, 120);
    one = pool_note(48, 60);
    trim_block(120, 0);
    lone = pool_rings();
    for (k = 0; k < 3; k++)                      /* (a chord let go at once) */
        engine_key(1, 52 + 4 * k, 1, 100);
    for (k = 0; k < 172; k++)
        trim_block(60, 1);
    for (k = 0; k < 3; k++)
        engine_key(1, 52 + 4 * k, 0, 0);
    trim_block(60, 1);
    trim_block(60, 1);
    three = pool_rings();
    trim_block(120, 0);
    trim_block(120, 0);
    two = pool_rings();
    held = guard_shed;
    trim_block(120, 0);                          /* (the third: the trip) */
    trip = guard_shed ? pool_rings() : -1;
    pool_note(57, 60);
    for (k = shut = 0; k < TAIL_N; k++)
        shut += synth_host_tail_note(SY, k) == 57;
    for (k = 0; k < 1200 && guard_shed; k++)
        trim_block(20, 1);
    open = pool_note(60, 20);
    printf("  (the pool under the guard: %d, %d after a lone one; %d, %d after two, %d after three; %d new, %d after)\n", one, lone, three, two, trip, shut,
           open);
    check("the pool under the guard: a lone over-budget block leaves a tail alone", one == 1 && lone == 1);
    check("the pool under the guard: the second in a row ends one tail, the others ring on", three == 3 && two == 2 && !held);
    check("the pool under the guard: a trip ends one more, not all", trip == 1);
    check("the pool under the guard: shut while the guard holds, open after", shut == 0 && guard_shed == 0 && open >= 1);
    engine_key(1, 60, 0, 0);
}

/* ---- what lifts a quiet signal after the voices (lift_tell): told to the synth by the next block, whichever way a
 * setting moved -- a knob, a load, a MOD lane, a lane's write held while the second core has the master, a send's knob ---- */
static int lift_now(void)
{
    mod_blocks(1);
    return synth_host_lift(SY);
}
static int lift_mst(int p, int v)
{
    engine_master(p, v);
    return lift_now();
}
static void lift_tests(void)
{
    static const uint8_t kn[4] = {60, 60, 60, 60};
    int a, b, c, d, e;
    er_start(EF_OFF, 66);
    a = lift_now();
    check("lift: a new project lifts nothing", a == 0);
    a = lift_mst(MS_CTYPE, EF_DRIVE);
    b = lift_mst(MS_CMIX, 0);
    c = lift_mst(MS_CMIX, 40);
    d = lift_mst(MS_CTYPE, EF_CHORUS);
    check("lift: a drive in Master FX lifts, at mix 0 not, a chorus not", a == SL_MASTER && b == 0 && c == SL_MASTER && d == 0);
    lift_mst(MS_CTYPE, EF_TAPE);
    a = lift_mst(MS_CAMT, EF_TAPE_LIFTS - 1);
    s_lock(0, MODT_MST, MS_CAMT, EF_TAPE_LIFTS);
    b = lift_now();
    s_lock(0, MODT_MST, MS_CAMT, LOCK_NONE);
    proj.master[MS_CAMT] = 40;
    s_lock(0, MODT_MST, MS_CAMT, LOCK_NONE);
    c = lift_now();
    check("lift: a tape there from its amount 85, by a MOD lane too, and let go with it", a == 0 && b == SL_MASTER && c == 0);
    engine_set_core2(t_c2_run, t_c2_wait);     /* (the master the second core's: the lane's write held, then given) */
    t_defer = 0;
    t_held = 0;
    mst_pend = 1;
    mst_ran = 1;
    c2_tail = 0;
    s_lock(0, MODT_MST, MS_CTYPE, EF_FOLD);
    mst_finish();
    engine_set_core2(0, 0);
    a = lift_now();
    lift_mst(MS_CTYPE, EF_OFF);
    check("lift: a lane's write held while the second core has the master lifts once it lands", a == SL_MASTER);
    a = lift_mst(MS_COMP, 46);
    b = lift_mst(MS_COMP, 47);
    c = lift_mst(MS_COMP, 127);
    d = lift_mst(MS_COMP, 34);
    check("lift: the compressor from 47, where its make-up passes 6 dB", a == 0 && b == SL_MASTER && c == SL_MASTER && d == 0);
    a = lift_mst(MS_LEVEL, 127);
    b = lift_mst(MS_CLIP, 60);
    c = lift_mst(MS_CLIP, 0);
    d = lift_mst(MS_EQ_HI, 127);
    e = lift_mst(MS_EQ_HI, 64);
    check("lift: levels each within 6 dB lift once they add up past it (comp 34 and the level at 127: with CLIP 60, with the "
          "high EQ up)", a == 0 && b == SL_MASTER && c == 0 && d == SL_MASTER && e == 0);
    a = lift_mst(MS_EQ_LO, 127);
    check("lift: the low shelf alone does not", a == 0);
    engine_fx(0, EF_DRIVE, 0, kn, 0, 127, 64, 0, 0, 0);
    a = lift_now();
    engine_fx(0, EF_CHORUS, 0, kn, 0, 127, 64, 0, 0, 0);
    b = lift_now();
    s_lock(0, AUX_FX2, TP_ENGINE, EF_RAT);
    c = lift_now();
    engine_set(AUX_FX1, TP_SEND2, 30);
    d = lift_now();
    s_lock(0, AUX_FX1, TP_SEND2, 0);
    e = lift_now();
    check("lift: a drive on FX 1, a rat on FX 2 by a lock; FX 1's own send into it lifts FX 1's tracks too",
          a == SL_FX1 && b == 0 && c == SL_FX2 && d == (SL_FX1 | SL_FX2) && e == SL_FX2);
    er_start(EF_OFF, 66);
    proj.master[MS_COMP] = 100;
    engine_master_all();
    a = lift_now();
    heal_due = 1;
    b = lift_now();
    proj.master[MS_COMP] = 30;
    engine_master_all();
    c = lift_now();
    check("lift: a project's load tells it, and a heal keeps it", a == SL_MASTER && b == SL_MASTER && c == 0);
}

int main(void)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    efx_slot_t *const fx1 = eng_slot_at(EP_FX1), *const fx2 = eng_slot_at(EP_FX2), *const mst = eng_slot_at(EP_MSTR);
    efx_slot_t *const t10 = synth_slot(SY, 0, 0), *const t11 = synth_slot(SY, 0, 1), *const t20 = synth_slot(SY, 1, 0);
    int own, q, b, differ;

    /* the binding: every place has a slot, and no two a slot in common (a typo in eng_slot_at's map, or a hole in it) */
    own = 1;
    for (q = 0; q < NPLACE; q++)
        if (!eng_slot_at(q))
            own = 0;
    for (q = 0; q < NPLACE; q++)
        for (b = q + 1; b < NPLACE; b++)
            if (eng_slot_at(q) && eng_slot_at(q) == eng_slot_at(b))
                own = 0;
    check("the binding: every place has a slot of its own (both inserts of every track, the two sends, the master)", own);

    /* the tracks whose tails keep their voices: a lock or a MOD lane, in any pattern, on the filter's type or Insert 1's, or
     * on Insert 1's mix while it is ring or tape, on the LFO's type, on the stretch or on the voice mode */
    {
        const uint8_t was = proj.trk[4].par[TP_CTYPE];
        int k, ok;
        ok = tails_kept() == 0;
        lane_alloc(pats.lane, 1, 3, TP_FTYPE, 0);
        lane_alloc(pats.lane, 2, 0, TP_CTYPE, 70);
        lane_alloc(pats.lane, 3, 0, TP_CUT, 0);
        mod_lane_add(pats.lane, 5, 6, TP_FTYPE, LS_STEP);
        mod_lane_add(pats.lane, 5, MODT_MST, TP_FTYPE, LS_STEP);
        lane_alloc(pats.lane, 4, 0, TP_CMIX, 0);
        proj.trk[4].par[TP_CTYPE] = CT_DRIVE;
        ok &= tails_kept() == (1 << 1 | 1 << 2 | 1 << 6);
        proj.trk[4].par[TP_CTYPE] = CT_TAPE;
        ok &= tails_kept() == (1 << 1 | 1 << 2 | 1 << 6 | 1 << 4);
        lane_alloc(pats.lane, 0, 2, TP_LTYPE, 0);
        lane_alloc(pats.lane, 5, 2, TP_X1, 0);
        ok &= tails_kept() == (1 << 1 | 1 << 2 | 1 << 6 | 1 << 4 | 1 << 0 | 1 << 5);
        lane_alloc(pats.lane, 7, 0, TP_VMODE, 0);
        ok &= tails_kept() == (1 << 1 | 1 << 2 | 1 << 6 | 1 << 4 | 1 << 0 | 1 << 5 | 1 << 7);
        for (k = 0; k < NLANE; k++)
            lane_clear(pats.lane, k);
        /* the pulse's: its stretch's place is an interval, which its tails follow, but not the ring it turns on */
        const uint8_t eg = proj.trk[4].par[TP_ENGINE], x3 = proj.trk[4].par[TP_X3];
        static const uint16_t PP[] = {TP_X1, TP_X2, TP_X3, TP_LX, TP_LDEST, TP_FTYPE, TP_CUT, TP_E3, TP_X4, TP_HPF};
        for (int e = 0; e < 3; e++)
            for (int p = 0; p < 10; p++) {
                proj.trk[4].par[TP_ENGINE] = e ? EG_PULSE : EG_HYBRID;
                proj.trk[4].par[TP_X3] = e == 2 ? 40 : 0;
                lane_alloc(pats.lane, 4, 1, PP[p], 0);
                ok &= tails_kept() == ((e ? p < 6 && (p || e == 2) : p == 0 || p == 5) ? 1u << 4 : 0u);
                for (k = 0; k < NLANE; k++)
                    lane_clear(pats.lane, k);
            }
        proj.trk[4].par[TP_ENGINE] = eg, proj.trk[4].par[TP_X3] = x3;
        proj.trk[4].par[TP_CTYPE] = was;
        lane_alloc(pats.lane, 1, 3, TP_E4, 0);
        lane_alloc(pats.lane, 2, 0, TP_OCT, 2);
        mod_lane_add(pats.lane, 5, 6, TP_R, LS_STEP);
        ok &= tails_kept() == (1 << 1 | 1 << 2 | 1 << 6) << 8;
        for (k = 0; k < NLANE; k++)
            lane_clear(pats.lane, k);
        check("a lock or MOD lane on what a tail doesn't follow keeps the track's notes in their voices", ok && !tails_kept());
    }

    /* the same ask at every place but the pool's twelve blocks: FX 1 claims first, then FX 2, the master and the
     * tracks wait; the host's spelling reaches each place's own slot */
    efx_tempo(120.0f);
    efx_slot_set(fx1, EF_DELAY, 0, k);
    efx_slot_set(fx2, EF_DELAY, 0, k);
    efx_slot_set(mst, EF_DELAY, 0, k);
    efx_slot_set(t10, EF_DELAY, 0, k);
    efx_slot_set(t11, EF_DELAY, 0, k);
    efx_slot_set(t20, EF_DELAY, 0, k);
    efx_pool_set(pool, 12);
    efx_pool_reset();
    eng_slot_place();
    check("a pool of twelve blocks: FX 1 holds its 1/8 delay, FX 2's same ask is refused (the send claims first)",
          eng_slot_has(ENGP_FX1, 0) == 1 && eng_slot_has(ENGP_FX2, 0) == 0);
    check("the master is refused too, and it is the master's own slot eng_slot_has read",
          eng_slot_has(ENGP_MSTR, 0) == 0 && efx_slot_held(fx1) && !efx_slot_held(mst));

    /* the master's refusal: its signal passes dry, block for block */
    differ = 0;
    for (b = 0; b < 4; b++) {
        float l[64], r[64], in[64];
        int j;
        for (j = 0; j < 64; j++) {
            in[j] = (float)(j + b * 64) * (1.0f / 512.0f) - 0.5f;
            l[j] = r[j] = in[j];
        }
        efx_slot_run(mst, l, r, 64);
        for (j = 0; j < 64; j++)
            if (l[j] != in[j] || r[j] != in[j])
                differ = 1;
    }
    check("the master's refusal passes its signal dry (a place with no run is not a send's silence)", !differ);

    /* enough for the sends and the master, not for a track: the master claims before the tracks */
    efx_pool_set(pool, 36);
    efx_pool_reset();
    eng_slot_place();
    check("with thirty-six blocks the two sends and the master hold, and a track's same ask waits",
          eng_slot_has(ENGP_FX1, 0) == 1 && eng_slot_has(ENGP_FX2, 0) == 1 && eng_slot_has(ENGP_MSTR, 0) == 1 &&
              eng_slot_has(0, 0) == 0);

    /* the master's effect is its slot's numbers and its memory (efx.h EFXP_MASTER): a tape asks one block of the pool
     * for its wow, the sampler asks none, a chorus three, and the run is the slot's to play from only once the pool's
     * clear has passed it -- before that the slot passes its pair dry (efx.h) */
    {
        static const uint8_t col[4] = {40, 64, 0, 127};   /* (a project's stored values: amount, tone, none, mix) */
        float in[64], l[64], r[64];
        int j, dry = 1, wow = 0;
        efx_slot_set(fx1, EF_OFF, 0, k);
        efx_slot_set(fx2, EF_OFF, 0, k);
        check("the master's tape asks one block for its wow, the sampler none, a chorus three, a track's tape none",
              efx_need(EF_TAPE, 0, EFXP_MASTER) == 1 && efx_need(EF_SAMPLER, 0, EFXP_MASTER) == 0 &&
                  efx_need(EF_CHORUS, 0, EFXP_MASTER) == 3 && efx_need(EF_TAPE, 0, EFXP_TRACK) == 0);
        efx_slot_pair(mst, 1);                     /* (the engine's own: ring and tape run as stages on the master) */
        efx_slot_set(mst, EF_TAPE, 0, col);
        efx_pool_set(pool, 12);
        efx_pool_reset();
        eng_slot_place();
        check("the master's tape holds its block", efx_slot_held(mst) && efx_meets(&efx_send_used, 0, 12));
        for (b = 0; b < 4; b++) {                  /* (granted, not yet cleared: dry, sample for sample) */
            for (j = 0; j < 64; j++)
                in[j] = l[j] = r[j] = 0.4f * (float)((j * 7 + b * 3) % 17) * (1.0f / 17.0f) - 0.2f;
            efx_slot_run(mst, l, r, 64);
            for (j = 0; j < 64; j++)
                dry &= l[j] == in[j] && r[j] == in[j];
        }
        check("and its run is not the slot's to play from until the pool has cleared it: the pair passes dry", dry);
        while (efx_clear_step() > 0)
            ;
        for (b = 0; b < 8; b++) {
            for (j = 0; j < 64; j++)
                in[j] = l[j] = r[j] = 0.4f * (float)((j * 7 + b * 3) % 17) * (1.0f / 17.0f) - 0.2f;
            efx_slot_run(mst, l, r, 64);
            for (j = 0; j < 64; j++)
                wow |= l[j] != in[j];
        }
        check("once it is clear, the tape sounds on the master's pair", wow);
        efx_slot_set(mst, EF_SAMPLER, 0, col);
        efx_pool_reset();
        eng_slot_place();
        check("the sampler holds no run at all, and the tape's block went back",
              efx_slot_held(mst) && !efx_meets(&efx_send_used, 0, 12));
        efx_slot_set(mst, EF_OFF, 0, k);
        efx_pool_reset();
        eng_slot_place();
    }

    /* a project load at another tempo (project_apply's order: the tracks' C_ALL -- the sends' among them --, the
     * sends' pick, the sequencer's tempo set directly, then C_TEMPO queued): the sends are sized at the tempo they
     * load, not the one they played at, and the pool's ordered claims follow. A 180 -> 120 BPM load: FX 1's 1/4D delay
     * asks 34 blocks at 120, FX 2's lush 33, and the 66-block pool holds one of them -- FX 1's, the first place. The
     * sends used to claim during drain, at 180, before the load's tempo reached the pool (the review, round 2) */
    {
        uint8_t (*save)[NTP] = ppar;
        ppar = proj_par;
        memset(proj_par, 0, sizeof proj_par);
        proj_par[AUX_FX1][TP_ENGINE] = EF_DELAY;
        proj_par[AUX_FX1][TP_E1] = 124;            /* (1/4D: the delay's longest division) */
        proj_par[AUX_FX1][TP_E2] = 64;             /* (the fine at the centre) */
        proj_par[AUX_FX1][TP_E3] = 56;             /* (repeats) */
        proj_par[AUX_FX1][TP_E4] = 64;             /* (tone) */
        proj_par[AUX_FX2][TP_ENGINE] = EF_REVERB;
        proj_par[AUX_FX2][TP_FXMODE] = RV_LUSH;
        efx_pool_set(pool, 66);                    /* (this build's count: two 34s do not both fit) */
        efx_tempo(180.0f);
        seq_set_tempo(&seq, 180.0f);
        apply_all(AUX_FX1);                        /* (a load at 180: FX 1's 1/4D 22 blocks a send, FX 2's lush 33) */
        apply_all(AUX_FX2);
        sends_update();
        eng_slot_place();
        while (efx_clear_step() > 0)
            ;
        check("a load at 180 BPM: FX 1's 1/4D delay and FX 2's lush both hold (22 and 33 blocks) and play",
              sends_play(fx1, fx2) && efx_slot_held(fx1) && efx_slot_held(fx2));
        seq_set_tempo(&seq, 120.0f);               /* (project_apply's own call, before its commands drain) */
        apply_all(AUX_FX1);                        /* (the load's C_ALLs: every run given back, the bytes stale) */
        apply_all(AUX_FX2);
        check("the load's commands claim nothing by themselves (the tempo has not reached the pool yet)",
              !efx_meets(&efx_send_used, 0, 66));
        efx_tempo(seq_tempo(&seq));                /* (render's order: the tempo ...) */
        sends_update();                            /* (... the sends' settings and asks, at that tempo ...) */
        eng_slot_place();                          /* (... then the pool's ordered claims) */
        check("a 180 -> 120 BPM load: FX 1's 1/4D asks 34 blocks at the tempo it loads and claims first; FX 2 refused",
              efx_slot_held(fx1) && !efx_slot_held(fx2));
        check("and FX 1's run is the 34 its loaded tempo asks", efx_slot_need(fx1, 1) == efx_need(EF_DELAY, 124, 1) &&
              efx_slot_need(fx1, 1) == 34);
        ppar = save;
    }

    /* a load is one burst the audio interrupt can drain into (project_apply, project.c): its tempo must be visible
     * before any of the load's commands is queued, or an interrupt between them drains the load with the tempo it
     * played at and sizes the sends there. 180 -> 120 BPM: FX 1's 1/4D asks 23 blocks at 180 and 34 at 120, FX 2's
     * lush 33; the 66-block pool holds one of them, and it is FX 1's. The hook stands in for the interrupt at its
     * worst: after the load's commands are queued (the review, rounds 3 and 4) */
    {
        ppar = proj_par;                           /* (engine.c's: engine_init does this in the app) */
        efx_pool_set(pool, 66);
        load_project(1800);
        project_apply();                           /* (a load at 180) */
        load_interrupt();
        check("a load at 180 BPM: FX 1's 1/4D delay and FX 2's lush both hold (23 and 33 blocks) and play",
              sends_play(fx1, fx2) && efx_slot_held(fx1) && efx_slot_held(fx2));
        load_project(1200);                        /* (the same project at 120) */
        proj_host_load_hook = load_interrupt;      /* (the interrupt, where it can land inside the load) */
        project_apply();
        proj_host_load_hook = 0;
        load_interrupt();                          /* (and the rest of the load, after it) */
        check("a 180 -> 120 BPM load: the drain inside the load sizes the sends at the tempo it loads",
              efx_slot_held(fx1) && !efx_slot_held(fx2));
        check("and FX 1's run is the 34 its loaded tempo asks", efx_slot_need(fx1, 1) == 34);
        /* a tempo already queued when the load arrives is older than the load: the load's tempo is queued before its
         * commands, so a drain applies the pending one, then the load's, and only then the load's C_ALLs -- the sends
         * are sized at the load's, never at the pending one (the review, round 4: a pending 180 during a 120 load) */
        load_project(1800);
        project_apply();                           /* (back at 180) */
        load_interrupt();
        check("back at 180 BPM: both sends run and hold again (23 and 33 blocks), before the pending tempo",
              sends_play(fx1, fx2) && efx_slot_held(fx1) && efx_slot_held(fx2));
        engine_tempo(1800);                        /* (a tempo turned before the load, still queued) */
        load_project(1200);
        proj_host_load_hook = load_interrupt;
        project_apply();
        proj_host_load_hook = 0;
        load_interrupt();
        check("a pending 180 BPM during a 120 BPM load: the load's tempo sizes the sends at 120",
              efx_slot_held(fx1) && !efx_slot_held(fx2));
    }

    /* the tracks' own order: Insert 1 claims before Insert 2, and the host's `which` reaches the insert it names */
    efx_slot_set(fx1, EF_OFF, 0, k);
    efx_slot_set(fx2, EF_OFF, 0, k);
    efx_slot_set(mst, EF_OFF, 0, k);
    efx_pool_set(pool, 12);
    efx_pool_reset();
    eng_slot_place();
    check("a track's Insert 1 holds its 1/8 delay, its Insert 2's same ask and the next track's are refused",
          eng_slot_has(0, 0) == 1 && eng_slot_has(0, 1) == 0 && eng_slot_has(1, 0) == 0);

    {   /* a track's Insert 2 from the track's own parameters: a page writes TP_I2EF .. TP_I2X4 and the engine's
         * per-block synth_prepare hands them to the slot (synth.c), so a stored Insert 2 with an effect is heard.
         * Task 8 stored and named it with nothing playing it (its report's carried gap); this is the other half */
        uint32_t off, ch, dl;
        int held, need;
        er_digest_i2(EF_OFF);                   /* (a warm-up: the first run settles the engine's statics) */
        off = er_digest_i2(EF_OFF);
        ch = er_digest_i2(EF_CHORUS);
        held = eng_slot_has(1, 1);
        need = efx_slot_need(synth_slot(SY, 1, 1), EFXP_TRACK);
        dl = er_digest_i2(EF_DELAY);
        check("Insert 2 with no effect: the run is the dry track, steady", off == er_digest_i2(EF_OFF));
        check("a stored Insert 2 is heard: its chorus is in the engine's audio, not the dry samples", ch != off);
        check("and its slot holds the run it asks for (the pool's, the place's)",
              held && need == efx_need(EF_CHORUS, 0, EFXP_TRACK));
        check("a delay in Insert 2 is heard too: its line is the slot's run", dl != off && dl != ch);
        {
            int lk;
            er_digest_i2_lock(EF_CHORUS, 127);
            lk = synth_lock_value(SY, 1, TP_I2K1);
            check("a lock on Insert 2's knob is kept and read (the page's lock, the slot's sound)", lk == 127);
            check("and it is the sound: the locked value reaches the slot, the knob's own value does not",
                  er_digest_i2_lock(EF_CHORUS, 127) != ch && er_digest_i2_lock(EF_CHORUS, EFX[EF_CHORUS].def[0]) == ch);
        }
    }

    {   /* Insert 1's stored byte is the catalog's (landing 3 of 90: any effect, LOOM 543e088): 9 is the phaser, which
         * the slot runs and claims its block for; a byte past the catalog (a corrupt store's) is no effect and claims
         * nothing -- the page's slot_ef reads the same byte (NEF's range), as a kit's ins_tell does */
        efx_slot_t *t10;
        int ef9, efx, free_off, free_9, free_x;
        er_start(EF_OFF, 66);                       /* (the default project, the pool installed, Insert 1 off) */
        ppar[1][TP_CTYPE] = 0;
        ppar[1][TP_CMIX] = 127;
        synth_prepare(SY, ERN);
        efx_pool_set(pool, 66);
        load_interrupt();                           /* (the block's claims, as the interrupt makes them) */
        free_off = efx_free_blocks();
        ppar[1][TP_CTYPE] = EF_PHASER;
        synth_prepare(SY, ERN);
        t10 = synth_slot(SY, 1, 0);
        ef9 = efx_slot_ef(t10);
        efx_pool_set(pool, 66);
        load_interrupt();
        free_9 = efx_free_blocks();
        ppar[1][TP_CTYPE] = NEF;                    /* (a corrupt or foreign store's byte: past the catalog) */
        synth_prepare(SY, ERN);
        efx = efx_slot_ef(t10);
        efx_pool_set(pool, 66);
        load_interrupt();
        free_x = efx_free_blocks();
        ppar[1][TP_CTYPE] = 0;
        check("Insert 1's stored effect is the catalog's: 9 is the phaser", ef9 == EF_PHASER);
        check("and it claims the phaser's run from the pool", free_9 == free_off - efx_need(EF_PHASER, 0, EFXP_TRACK));
        check("a byte past the catalog is no effect", efx == EF_OFF);
        check("and it claims nothing: the pool's free count is the one Insert 1 off leaves", free_x == free_off);
    }

    {
        uint32_t off1, tape1, off0, tape0, offn, tapen, ch1, ch0, chn, chm0;
        er_digest(EF_OFF, 66, 1);               /* (a warm-up: the engine's statics outside engine_init's reach settle
                                                 * after one run -- the cases above leave them -- and the runs compared
                                                 * are the ones after it; the steadiness check below is what says so) */
        off1 = er_digest(EF_OFF, 66, 1);
        tape1 = er_digest(EF_TAPE, 66, 1);
        off0 = er_digest(EF_OFF, 66, 0);
        tape0 = er_digest(EF_TAPE, 66, 0);
        offn = er_digest(EF_OFF, 0, 1);
        tapen = er_digest(EF_TAPE, 0, 1);
        er_mmix = 100;
        ch1 = er_digest(EF_CHORUS, 66, 1);
        ch0 = er_digest(EF_CHORUS, 66, 0);
        chn = er_digest(EF_CHORUS, 0, 1);
        er_mmix = 0;
        chm0 = er_digest(EF_CHORUS, 66, 1);
        er_mmix = -1;
        check("the render is steady (the tape's run twice: one digest)", er_digest(EF_TAPE, 66, 1) == tape1);
        check("a granted tape: its wow is in the engine's audio, not the dry samples", tape1 != off1);
        check("a tape the pool has not cleared: dry, sample for sample (the run is not read early)", tape0 == off0);
        check("a refused tape: dry, sample for sample (the effect is not in the path)", tapen == offn);
        check("a granted chorus at mix 100: the engine's audio is not the dry samples", ch1 != off1 && ch1 != tape1);
        check("a chorus the pool has not cleared: dry, sample for sample", ch0 == off0);
        check("a refused chorus: dry, sample for sample", chn == offn);
        check("a chorus at mix 0 is the slot off: the dry samples", chm0 == off1);
        {   /* (and its run given back: the pool's free blocks are the master off's, a block played, the clear done) */
            int fb[3], q;
            for (q = 0; q < 3; q++) {
                er_mmix = q == 1 ? 100 : q == 2 ? 0 : -1;
                er_start(q == 0 ? EF_OFF : EF_CHORUS, 66);
                engine_render(erl, ERN, 4096);
                fb[q] = efx_free_blocks();
            }
            er_mmix = -1;
            check("a chorus holds its three blocks at mix 100, and at mix 0 it holds none (the master off's free count)",
                  fb[1] == fb[0] - 3 && fb[2] == fb[0]);
        }
    }
    {   /* the master renders its slot: a chorus at mix 100 through engine_render is the same chorus run on the master's
         * pair by efx_slot_run directly. Run B leaves the master unbound (master_slot 0) and runs MSTS itself on the
         * pair engine_render leaves in mel_l / mel_r (in place, the master's stretch: a whole block each here) at the
         * same point of every block, before the pool's clear. The compressor is off (the level and CLIP rest already): the
         * stages after the slot work in place on the pair, and at rest they leave it. The output differs from the master off */
        static float cap_a[ERB][2 * ERN], cap_b[ERB][2 * ERN];
        int b, i, run, same = 1, whole = 1, sounds = 0;
        for (run = 0; run < 2; run++) {
            er_mmix = 100;
            er_start(EF_CHORUS, 66);
            er_mmix = -1;
            engine_master(MS_COMP, 0);
            if (run)
                master_slot(MST, 0);                /* (B: the engine does not run it) */
            engine_key(1, 60, 1, 100);
            for (b = 0; b < ERB; b++) {
                if (b == 8)
                    engine_key(1, 60, 0, 0);
                engine_render(erl, ERN, 4096);
                whole &= mst_at == 0 && mst_k == ERN;
                if (run)
                    efx_slot_run(MSTS, mel_l, mel_r, (int)ERN);
                for (i = 0; i < ERN; i++) {
                    (run ? cap_b : cap_a)[b][i] = mel_l[i];
                    (run ? cap_b : cap_a)[b][ERN + i] = mel_r[i];
                }
                while (efx_clear_step() > 0)
                    ;
            }
        }
        for (b = 0; b < ERB; b++)
            for (i = 0; i < 2 * ERN; i++) {
                same &= cap_a[b][i] == cap_b[b][i];
                sounds |= cap_a[b][i] != 0.0f;
            }
        check("the master renders in one stretch a block (the direct run below is the same call)", whole);
        check("a chorus on the master through engine_render is efx_slot_run on the master's pair, bit for bit",
              same && sounds);
    }
    {   /* a heal restarts the master's slot: the wow's block is a state, so a silent block after a heal is silence.
         * With the line kept it replays the tape's last ~1.5 ms (the review's repro: PCM 150459 at frame 64 of the
         * block after the heal) */
        int b, i, zero = 1, held = 0;
        const int16_t *ln;
        er_start(EF_TAPE, 66);
        engine_key(1, 60, 1, 100);
        for (b = 0; b < 6; b++) {
            if (b == 3)
                engine_key(1, 60, 0, 0);
            engine_render(erl, ERN, 4096);
            while (efx_clear_step() > 0)
                ;
        }
        ln = efx_host_run(MSTS);                /* (the run the master's slot holds: what the tape wrote is here) */
        for (i = 0; ln && i < 2 * EFX_WOW_N; i++)
            held |= ln[i] != 0;
        check("the tape's line holds the audio its block just played (so the heal's replay is not a hypothetical)", held);
        heal_due = 1;                           /* (a fault's heal, at the next block's start: engine_render) */
        engine_render(erl, ERN, 4096);
        for (i = 0; i < 2 * ERN; i++)
            zero &= erl[i] == 0;
        check("a heal leaves the master's slot at rest: the silent block after it is silence, not the tape's line",
              zero);
    }
    {   /* a send's effect is the project's two bytes, all of them: the page can leave off, drive, fold, crush, tilt or
         * the sampler there (the catalog's bus effects) and the slot must run that effect, not the one fx.h's fallback
         * names. The project's bytes are also never rewritten by the door: what the channel strip shows is what plays */
        int kept, i, held, b;
        float flat, lowp, highp, steady, fade;
        static const int bus[] = {EF_OFF, EF_DRIVE, EF_FOLD, EF_CRUSH, EF_TILT, EF_SAMPLER, EF_CHORUS, EF_LOFI,
                                  EF_PHASER, EF_DELAY, EF_REVERB};
        er_start(EF_OFF, 66);                       /* (a fresh engine and project, the pool this build installs) */
        kept = 1;
        held = 1;
        for (i = 0; i < (int)(sizeof bus / sizeof bus[0]); i++) {
            kept &= page_pick_send(0, bus[i], bus[i] == EF_REVERB ? RV_LUSH : 0);
            held &= efx_slot_ef(EFXS(0)) == bus[i];
        }
        check("a page's pick on a send: the engine's own copy keeps the catalog's id and mode it was given", kept);
        check("and the send's slot holds that effect (off and the character's seven do not become a chorus)", held);
        /* the sound follows: FX 1 off is the dry send's silence, and drive puts the character's stage in it (an
         * effect changed fades the old one out over a block, so each state is given two blocks: the fade's and its own) */
        page_pick_send(0, EF_OFF, 0);
        {
            float l[64], r[64];
            int j, b2, silent = 1, heard = 0;
            for (b2 = 0; b2 < 2; b2++) {
                for (j = 0; j < 64; j++)
                    l[j] = r[j] = 0.25f;
                efx_slot_run_lag(EFXS(0), l, r, 64, 64);
            }
            for (j = 0; j < 64; j++)
                silent &= l[j] == 0.0f && r[j] == 0.0f;
            page_pick_send(0, EF_DRIVE, 0);
            for (b2 = 0; b2 < 2; b2++) {
                for (j = 0; j < 64; j++)
                    l[j] = r[j] = 0.25f;
                efx_slot_run_lag(EFXS(0), l, r, 64, 64);
            }
            for (j = 0; j < 64; j++)
                heard |= l[j] != 0.0f || r[j] != 0.0f;
            check("the send's sound is its slot's: off returns silence, drive returns the stage's wet", silent && heard);
        }
        /* the place's filter page is the place's, whichever effect it holds: the character's seven run on the bus pair,
         * not through a kernel, so the one-poles fx_source takes a kernel's source through were skipped for them -- the
         * effects round 1 made reachable on a send (the review, round 2). A low-pass nearly shut, and a high-pass above
         * the square's own content, each change the drive's wet; with the page flat it is neither */
        page_pick_send(0, EF_DRIVE, 0);
        send_filter(0, 0, 127);                     /* (flat: 20 Hz and 20 kHz) */
        efx_slot_clear(EFXS(0));                    /* (each measurement from the same rest: the stage's states are
                                                     * its own, and a settled one is not the last one's) */
        flat = send_level(EFXS(0));
        send_filter(0, 0, 20);                      /* (the low-pass at 186 Hz) */
        efx_slot_clear(EFXS(0));
        lowp = send_level(EFXS(0));
        send_filter(0, 127, 127);                   /* (the high-pass at 8 kHz: above the square's own harmonics) */
        efx_slot_clear(EFXS(0));
        highp = send_level(EFXS(0));
        check("a send's low-pass bites its character effect: the drive's level moves by more than a tenth with it shut",
              fm_fabsf(lowp - flat) > 0.1f * flat);
        check("and its high-pass does too", fm_fabsf(highp - flat) > 0.1f * flat);
        /* an effect changed: the old one fades to dry over a block, from where it was. The pair filter's states are the
         * old effect's too, and round 2's slot_defaults zeroed them with the new effect's extras -- a settled high-pass
         * (silent on a steady input) passed that input again for the fade's first samples: a step at every change (the
         * review, round 3). They are rested when the new effect starts instead (slot_start) */
        page_pick_send(0, EF_DRIVE, 0);
        send_filter(0, 100, 127);                   /* (the high-pass at 2.2 kHz, on a steady input: it goes quiet) */
        for (b = 0; b < 20; b++)                    /* (settled) */
            send_peak(EFXS(0), 0.25f);
        steady = send_peak(EFXS(0), 0.25f);
        page_pick_send(0, EF_FOLD, 0);              /* (another effect: the drive fades out from here) */
        fade = send_peak(EFXS(0), 0.25f);           /* (the fade's first block) */
        check("an effect changed under a settled high-pass: the outgoing one fades from where it was, no step",
              steady < 0.01f && fade <= steady + 0.05f);
    }
    {   /* a track turned into a kit keeps its Insert 2 (the track's, one rule for every track: the engine tells a kit's
         * two slots from its bytes), where a MIDI track's goes back to the pool. The pool is not reset here: the walk
         * is the leak the review of round 2 found (a synth's 33-block lush claimed on a track nothing ran) */
        efx_slot_t *const t21 = synth_slot(SY, 1, 1);
        int free_synth;
        er_start(EF_OFF, 80);                       /* (the engine, the project, eighty blocks: the sends' 45 and two
                                                     * more places' asks fit) */
        proj.trk[1].par[TP_I2EF] = EF_REVERB;        /* (track 2's Insert 2: the lush, 33 blocks) */
        proj.trk[1].par[TP_I2MODE] = RV_LUSH;
        proj.trk[1].par[TP_I2MIX] = 100;
        engine_set_all(1);
        engine_key(1, 60, 1, 100);
        engine_render(erl, ERN, 4096);              /* (the block that sets the slot's stage ...) */
        engine_key(1, 60, 0, 0);                    /* (... the note released, as the review's repro ...) */
        engine_render(erl, ERN, 4096);              /* (... and the next block's claims, the pool's order) */
        while (efx_clear_step() > 0)
            ;
        engine_render(erl, ERN, 4096);              /* (one more with the pool clear: the lush is *running* now --
                                                     * started, rendering from its run -- so the switch below gives back
                                                     * a run in use, not one merely claimed) */
        free_synth = efx_free_blocks();
        check("a synth track's Insert 2 takes its run: the lush holds, and the pool is the sends' 45 and its 33 short",
              efx_slot_ef(t21) == EF_REVERB && efx_slot_held(t21) && free_synth == 80 - 45 - 33);
        proj.trk[1].par[TP_ENGINE] = EG_DRUMLINE;    /* (the same track, now a kit: its Insert 2 bytes stay where they were) */
        engine_set_all(1);
        engine_render(erl, ERN, 4096);
        while (efx_clear_step() > 0)
            ;
        check("the track a kit: the lush it kept from a synth stays on its Insert 2 (the track's, one rule for every track)",
              efx_slot_ef(t21) == EF_REVERB && efx_slot_held(t21));
        check("and the pool's free count is unchanged by the change (the sends' 45 and its 33)",
              efx_free_blocks() == free_synth && eng_slot_has(1, 1));
        proj.trk[1].par[TP_ENGINE] = EG_HYBRID;      /* (a synth again: the same bytes are a stage again) */
        engine_set_all(1);
        engine_render(erl, ERN, 4096);
        engine_render(erl, ERN, 4096);
        while (efx_clear_step() > 0)
            ;
        check("and a synth again, the same bytes take the stage and its run once more",
              efx_slot_ef(t21) == EF_REVERB && efx_slot_held(t21) && efx_free_blocks() == free_synth);
    }
    {   /* a synth's release tail ringing past its turning into a kit: the tail plays dry, and the track's Insert 2 runs
         * once a stretch, as the kit's (the final review: the tail's lead ran the same slot through synth_bus_out, a
         * second time, and with the pair set a plate it was never given). The control is the same run with the track
         * left a synth: the slot's one run a stretch. Counted in the kernel's blocks (efx_host_renders) */
        uint32_t d[2][4];
        int run, b;
        for (run = 0; run < 2; run++) {
            er_start(EF_OFF, 80);
            proj.trk[1].par[TP_I2EF] = EF_REVERB;
            proj.trk[1].par[TP_I2MODE] = RV_PLATE;
            proj.trk[1].par[TP_I2MIX] = 100;
            proj.trk[1].par[TP_R] = 127;             /* (a long release: the tail outlives the change) */
            engine_set_all(1);
            engine_key(1, 60, 1, 100);
            for (b = 0; b < 6; b++) {
                engine_render(erl, ERN, 4096);
                while (efx_clear_step() > 0)
                    ;
            }
            engine_key(1, 60, 0, 0);
            engine_render(erl, ERN, 4096);
            if (run) {
                proj.trk[1].par[TP_ENGINE] = EG_DRUMLINE;
                engine_set_all(1);
            }
            for (b = 0; b < 4; b++) {
                const uint32_t r0 = efx_host_renders;
                engine_render(erl, ERN, 4096);
                d[run][b] = efx_host_renders - r0;
                while (efx_clear_step() > 0)
                    ;
            }
        }
        check("a synth turned into a kit mid-release: its tail does not run the kit's slots a second time",
              d[0][0] > 0 && d[1][0] <= d[0][0] && d[1][1] <= d[0][1] && d[1][2] <= d[0][2] && d[1][3] <= d[0][3]);
        printf("  renders control %u %u %u %u, kit %u %u %u %u\n", d[0][0], d[0][1], d[0][2], d[0][3], d[1][0], d[1][1], d[1][2], d[1][3]);
    }
    {   /* the ladder, driven block by block: a trip lands at 2 in one block; the block after it is still 2, because
         * what it shed is ramping and has given nothing back yet; then it steps to 3 with the voices capped; and the
         * release comes down one level a second */
        int b, f;
        er_i2 = EF_DELAY;                           /* (track 2's Insert 2: a run the ladder can shed) */
        er_start(EF_OFF, 66);
        er_i2 = EF_OFF;
        engine_key(1, 60, 1, 100);                  /* (the track whose insert is shed sounds throughout) */
        for (b = 0; b < 8; b++)
            ladder_block(60, 1);
        check("no load: the ladder is at 0 and every voice runs", eng_slot_shed == 0 && eng_voices_max == NVOICE);
        for (b = 0; b < 6 && eng_slot_shed == 0; b++)
            ladder_block(100, 1);                   /* (the run: three blocks over 92 %, from the fourth on) */
        check("three blocks over 92 %: the trip lands at 2 -- the inserts shed, no voice capped yet",
              eng_slot_shed == 2 && eng_voices_max == NVOICE && eng_slot_shed_count == 1 &&
              eng_slot_shed_mask() == 2);
        ladder_block(100, 1);                       /* (the block after the trip: the ramp's first) */
        check("the block after the trip is still 2: what it shed has not stopped yet",
              eng_slot_shed == 2 && eng_voices_max == NVOICE && eng_slot_shed_count == 1);
        for (b = 0; b < 4 && eng_slot_shed < 3; b++)
            ladder_block(100, 1);
        ladder_block(100, 0);                       /* (the cap is made at the block's start: guard_apply) */
        check("then 3, the voices capped, and the crossing counted", eng_slot_shed == 3 &&
              eng_voices_max == GUARD_VOICES && eng_slot_shed_count == 2);
        guard_log();                                /* (the main loop's, a frame later: the ladder has moved on) */
        check("the session's one line says the trip's own level, mask and load, not the state a frame later",
              !strncmp(log_line, "shed 2 m 2 l 100 a ", 19));
        for (b = 0; b < 8; b++)
            ladder_block(100, 0);
        check("a load that goes on holds 3, and is no new trip", eng_slot_shed == 3 && eng_slot_shed_count == 2);
        f = 0;
        while (eng_slot_shed == 3 && f < 120000) {  /* (back under the release line: 60 %) */
            ladder_block(60, 0);
            f += ERN;
        }
        ladder_block(60, 0);                        /* (the cap, made at the next block's start) */
        check("3 -> 2 after a second of calm (44,100 frames), and every voice back",
              eng_slot_shed == 2 && f + ERN >= (int)GUARD_STEP_FRAMES && f < (int)GUARD_STEP_FRAMES + 16 * ERN &&
              eng_voices_max == NVOICE);
        f = 0;
        while (eng_slot_shed == 2 && f < 120000) {
            ladder_block(60, 0);
            f += ERN;
        }
        check("2 -> 1 after another", eng_slot_shed == 1 && f + ERN >= (int)GUARD_STEP_FRAMES &&
              f < (int)GUARD_STEP_FRAMES + 16 * ERN);
        f = 0;
        while (eng_slot_shed && f < 120000) {
            ladder_block(60, 0);
            f += ERN;
        }
        check("and 1 -> 0 after a third: everything runs again", eng_slot_shed == 0 && f < 120000 &&
              eng_slot_shed_mask() == 0);
    }
    {   /* a kit's two slots are the catalog's (the engine tells them, synth_kit_set), and the ladder sheds them as it
         * does a synth track's: a driven kit's blocks at level 3 are the same kit's with the character off, sample for
         * sample, and the character is back once the ladder has let go -- a character has no run, so the pool is not
         * asked for anything */
        uint32_t drv, off, shed, off2, back, backoff, shed_mid, shed_end, back_mid, back_end;
        drv = kit_run(CT_DRIVE, 0, 0, 1, 12, 20);   /* (the character in the sound) */
        off = kit_run(CT_OFF, 0, 0, 1, 12, 20);
        check("a driven kit's character is in its sound", drv != off);
        shed = kit_run(CT_DRIVE, 1, 8, 12, 16, 24); /* (the load first, so the slot is dry before the note: the same
                                                     * schedule with the character off is the dry reference) */
        shed_mid = kit_clears_mid;                  /* (the DRIVEN run's counters, before the reference run overwrites
                                                     * them: the equality must be this run's) */
        shed_end = kit_clears_end;
        off2 = kit_run(CT_OFF, 1, 8, 12, 16, 24);
        check("a kit at level 3: its Insert 1 passes dry -- the same kit with it off, sample for sample", shed == off2);
        check("and the pool took nothing for it while the step was on (this run's count did not move at all)",
              shed_end == shed_mid);
        back = kit_run(CT_DRIVE, 1, 8, 560, 572, 580);   /* (the ladder let go well before: 8 + 3 seconds) */
        back_mid = kit_clears_mid;
        back_end = kit_clears_end;
        backoff = kit_run(CT_OFF, 1, 8, 560, 572, 580);
        check("and the character is back once the ladder has let go", back != backoff && eng_slot_shed == 0);
        check("the driven run's own count did not move through the release either", back_end == back_mid);
    }
    {   /* the SHED mask names a kit at level 2 -- its Insert 1 is a slot -- and a kit's ring on Insert 1 is in it too (a
         * pair's stage the catalog counts, efx_slot_shedding) */
        int ch, b, ok[2] = {0, 0};
        for (ch = 0; ch < 2; ch++) {
            er_char = ch ? CT_RING : CT_DRIVE;
            er_start(EF_OFF, 66);
            er_char = CT_OFF;
            engine_key(0, 1, 1, 100);
            for (b = 0; b < 8; b++)
                ladder_block(60, 0);
            for (b = 0; b < 6 && eng_slot_shed == 0; b++)
                ladder_block(100, 0);
            ok[ch] = eng_slot_shed == 2 && (eng_slot_shed_mask() & 1u) == 1u;
        }
        check("the trip at 2 names a driven kit in the SHED mask", ok[0]);
        check("and a kit with a ring on Insert 1 too", ok[1]);
    }
    {   /* a track whose note dies before its shed settles (the review's finding): the ladder asks what RAN, so the cap
         * engages anyway -- a track with no voice group renders no bus, and a place that rendered nothing owes nothing */
        int b;
        er_i2 = EF_DELAY;
        er_start(EF_OFF, 66);
        er_i2 = EF_OFF;
        engine_key(1, 60, 1, 100);
        for (b = 0; b < 8; b++)
            ladder_block(60, 1);
        for (b = 0; b < 6 && eng_slot_shed == 0; b++)
            ladder_block(100, 1);
        check("a sounding track's insert: the trip lands at 2", eng_slot_shed == 2);
        ladder_block(100, 1);                       /* (the ramp's first block) */
        synth_cut(SY);                              /* (the note dies: its bus renders no more) */
        for (b = 0; b < 4 && eng_slot_shed < 3; b++)
            ladder_block(100, 0);
        check("and a track that falls silent before its shed settles still lets the cap engage", eng_slot_shed == 3);
    }
    {   /* a kit's Insert 2 (landing 8): the track's own, the engine telling the kit's two slots from its bytes once a
         * stretch. The pool is the firmware's 66 blocks: a new project's sends hold 45 and 21 are free */
        uint32_t with, without;
        efx_slot_t *k2;
        kit_play(EF_REVERB, RV_PLATE, 12, &with);
        k2 = synth_slot(SY, 0, 1);
        check("a kit's plate on Insert 2, beside the default sends: held, and the pool reads 66 - 45 - 12 = 9 free",
              efx_slot_ef(k2) == EF_REVERB && efx_slot_held(k2) && eng_slot_has(0, 1) && efx_free_blocks() == 9);
        kit_play(EF_REVERB, RV_LUSH, 30, &with);
        check("a kit's lush beside the default sends is refused: no run held",
              efx_slot_ef(synth_slot(SY, 0, 1)) == EF_REVERB && !eng_slot_has(0, 1) && efx_free_blocks() == 66 - 45);
        kit_play(EF_OFF, 0, 30, &without);
        kit_play(EF_REVERB, RV_LUSH, 30, &with);
        check("and its pair passes dry: the render with the pick and without it are the same", with == without);
        kit_play(EF_RING, 0, 30, &with);
        check("a ring on a kit's Insert 2: held, with no memory taken (0 blocks)",
              efx_slot_ef(synth_slot(SY, 0, 1)) == EF_RING && efx_slot_need(synth_slot(SY, 0, 1), EFXP_TRACK) == 0 &&
              eng_slot_has(0, 1) && efx_free_blocks() == 66 - 45);
        check("and the kit's pair changes", with != without);
    }
    {   /* a fourth kit (no drumline unit) is silent: its slots hold nothing, and a plate picked on it claims nothing */
        int t, b;
        er_start(EF_OFF, 66);
        for (t = 1; t < 4; t++)
            proj.trk[t].par[TP_ENGINE] = EG_DRUMLINE;
        proj.trk[3].par[TP_I2EF] = EF_REVERB;       /* (a plate, at the page's defaults) */
        proj.trk[3].par[TP_I2MODE] = RV_PLATE;
        for (b = 0; b < 3; b++)
            proj.trk[3].par[TP_I2K1 + b] = EFX[EF_REVERB].def[b];
        proj.trk[3].par[TP_I2MIX] = 100;
        for (t = 1; t < 4; t++)
            engine_set_all(t);
        for (b = 0; b < 4; b++) {
            engine_render(erl, ERN, 4096);
            while (efx_clear_step() > 0)
                ;
        }
        check("a fourth kit is silent (no unit), its slots hold nothing, and the plate picked on it claims nothing",
              eng_drum[0] && eng_drum[1] && eng_drum[2] && epar[3][TP_ENGINE] == EG_DRUMLINE && !eng_drum[3] && efx_slot_ef(synth_slot(SY, 3, 1)) == EF_OFF &&
              efx_free_blocks() == 66 - 45);
    }
    {   /* the tail: one hit, a plate on Insert 2. The kit renders after its voices end (the output is not silent), and
         * stops once the plate is quiet and the hold is done. A phaser rings through its fade only: the kit stops 0.1 s
         * after its last voice, the hold and no more */
        int cases, b, last_snd, last_ring, nz_late, ring_run;
        for (cases = 0; cases < 2; cases++) {
            er_k2 = cases ? EF_PHASER : EF_REVERB;
            er_k2mode = RV_PLATE;
            er_start(EF_OFF, 66);
            er_k2 = EF_OFF;
            last_snd = last_ring = -1;
            nz_late = 0;
            ring_run = 0;
            engine_key(0, 1, 1, 100);
            for (b = 0; b < 3000; b++) {
                int i, nz = 0;
                if (b == 2)
                    engine_key(0, 1, 0, 0);
                engine_render(erl, ERN, 4096);
                while (efx_clear_step() > 0)
                    ;
                for (i = 0; i < 2 * ERN; i++)
                    nz |= erl[i] != 0;
                if (drumline_sounding(DL(0)))
                    last_snd = b;
                if (ring_last[0])
                    last_ring = b;
                if (b > 60 && last_ring == b && nz)
                    nz_late++;
            }
            ring_run = last_ring - last_snd;
            if (!cases) {
                check("a kit with a plate on Insert 2 renders after its voices end: output after the hold", nz_late > 0);
                check("and stops once the plate is quiet and the hold is done (not still rendering at the end)",
                      last_ring < 2999 && ring_run > 19);
            } else {
                check("a phaser on Insert 2: the kit stops 0.1 s after its last voice (4,410 frames, 18 blocks), no more",
                      ring_run >= 17 && ring_run <= 20);
            }
        }
    }
    {   /* a shed plate on a silent kit: the ladder at 2, no voice sounding -- the kit stops rendering once the shed's
         * fade has ended and the hold is done (a shed slot does not ring), and the plate comes back on the return with
         * its state kept */
        int b, ringing_before, stopped = -1, back_ring = 0, back_out = 0;
        er_k2 = EF_REVERB;
        er_k2mode = RV_PLATE;
        er_start(EF_OFF, 66);
        er_k2 = EF_OFF;
        engine_key(0, 1, 1, 100);
        for (b = 0; b < 80; b++) {
            if (b == 2)
                engine_key(0, 1, 0, 0);
            engine_render(erl, ERN, 4096);
            while (efx_clear_step() > 0)
                ;
        }
        ringing_before = ring_last[0] && !drumline_sounding(DL(0));   /* (the plate rings: the kit still renders) */
        guard_shed = 2;
        eng_slot_shed = 2;
        shed_apply();
        for (b = 0; b < 60; b++) {
            engine_render(erl, ERN, 4096);
            while (efx_clear_step() > 0)
                ;
            if (stopped < 0 && !ring_last[0])
                stopped = b;
        }
        check("a plate ringing on a silent kit keeps it rendering; shed at 2, it stops once the fade and hold are done",
              ringing_before && stopped >= 0 && stopped <= 24 && !ring_last[0]);
        guard_shed = 0;
        eng_slot_shed = 0;
        shed_apply();
        for (b = 0; b < 8; b++) {
            int i;
            engine_render(erl, ERN, 4096);
            while (efx_clear_step() > 0)
                ;
            back_ring |= ring_last[0];
            for (i = 0; i < 2 * ERN; i++)
                back_out |= erl[i] != 0;
        }
        check("and on the return the plate rings again, its state kept (the kit renders and its tail is heard)",
              back_ring && back_out);
    }
    {   /* the kick feed's hook (landing 8 Task 6): a kit whose slot hears kicks is never the shared kit and its slot is handed
         * the feed while the kick sounds; unmarked, the kit is shared as before and the slot's `in` is 0. The host marks
         * the phaser (efx_host_hears: a row whose kernel reads no `in`, so the hook alone is tested; rumble's own use of
         * it is the next case) */
        int mark, b, shared[2] = {0, 0};
        uint32_t seen[2] = {0, 0};
        for (mark = 0; mark < 2; mark++) {
            efx_host_hears = mark ? 1u << EF_PHASER : 0;
            er_k2 = EF_PHASER;
            er_start(EF_OFF, 66);
            er_k2 = EF_OFF;
            efx_host_in_seen = 0;
            engine_key(0, 1, 1, 100);
            for (b = 0; b < 12; b++) {
                engine_render(erl, ERN, 4096);
                while (efx_clear_step() > 0)
                    ;
                shared[mark] |= ws_dt == 0;
            }
            seen[mark] = efx_host_in_seen;
        }
        efx_host_hears = 0;
        check("a kit holding an effect that hears kicks is never the shared kit, its slot handed the feed",
              shared[1] == 0 && seen[1] > 0);
        check("unmarked, the kit is shared as before and the slot's input is 0", shared[0] == 1 && seen[0] == 0);
    }
    {   /* rumble on a kit (landing 4, Task 9; landing 8's hook and upstream's ad7e73d): it hears the kicks alone. A soft
         * kick (velocity 30), then a hard closed hat (127) -- louder than the kick on the kit's own output, so heard it
         * would be a hit (past half the kick's peak) -- then a second kick: the duck's beat count (efx_host_ph) runs on
         * over the hat and restarts at each kick. The kit is never the shared kit while rumble is there, its slot handed
         * the feed; after the last kick its tail keeps the kit rendering (synth_kit_ring) and sounds 250..600 ms after
         * the kick has ended. Rumble removed, the kit is shared again and no feed is rendered (8's counter) */
        const efx_slot_t *ks;
        float ph_pre_hat = 0.0f, ph_post_hat = 0.0f, ph_pre_k2 = 0.0f, ph_post_k2 = 0.0f;
        int32_t pk_kick = 0, pk_hat = 0;
        double win = 0.0;
        int b, i, shared = 0, last_snd = -1, ring_after = 0, shared_off = 0;
        uint32_t seen_on, seen_off;
        er_k2 = EF_RUMBLE;
        er_start(EF_OFF, 66);
        er_k2 = EF_OFF;
        ks = (const efx_slot_t *)(const void *)synth_slot(SY, 0, 1);
        efx_host_in_seen = 0;
        engine_key(0, 1, 1, 30);                    /* (the kick, soft) */
        for (b = 0; b < 400; b++) {
            if (b == 2)
                engine_key(0, 1, 0, 0);
            if (b == 60)
                engine_key(0, 3, 1, 127);           /* (the closed hat, hard) */
            if (b == 62)
                engine_key(0, 3, 0, 0);
            if (b == 120)
                engine_key(0, 1, 1, 30);            /* (the second kick) */
            if (b == 122)
                engine_key(0, 1, 0, 0);
            if (b == 60)
                ph_pre_hat = efx_host_ph(ks);
            if (b == 120)
                ph_pre_k2 = efx_host_ph(ks);
            engine_render(erl, ERN, 4096);
            while (efx_clear_step() > 0)
                ;
            shared |= ws_dt == 0;
            for (i = 0; i < 2 * ERN; i++) {
                const int32_t a = erl[i] < 0 ? -erl[i] : erl[i];
                if (b < 30)
                    pk_kick = a > pk_kick ? a : pk_kick;
                else if (b >= 60 && b < 90)
                    pk_hat = a > pk_hat ? a : pk_hat;
            }
            if (b == 70)
                ph_post_hat = efx_host_ph(ks);
            if (b == 121)
                ph_post_k2 = efx_host_ph(ks);
            if (drumline_sounding(DL(0)))
                last_snd = b;
            if (b > 122 && last_snd >= 0 && b >= last_snd + 43 && b <= last_snd + 103)
                for (i = 0; i < 2 * ERN; i++)
                    win += (double)erl[i] * (double)erl[i];
            if (b > 122 && last_snd >= 0 && b == last_snd + 60)
                ring_after = ring_last[0];
        }
        seen_on = efx_host_in_seen;
        printf("    rumble on a kit: ph %.3f -> %.3f over the hat, %.3f -> %.3f at the second kick; peaks kick %d hat %d\n",
               (double)ph_pre_hat, (double)ph_post_hat, (double)ph_pre_k2,
               (double)ph_post_k2, (int)pk_kick, (int)pk_hat);
        check("rumble on a kit: the hat (louder than the kick) does not restart it: its beat count runs on",
              pk_hat > pk_kick && ph_post_hat > ph_pre_hat);
        check("rumble on a kit: running, and the second kick restarts it", efx_slot_run_ef(ks) == EF_RUMBLE &&
              ph_post_k2 < 0.05f && ph_pre_k2 > 0.5f);
        check("rumble on a kit: never the shared kit, its slot handed the feed", !shared && seen_on > 0);
        check("rumble on a kit: after the last kick the kit keeps rendering for its tail (synth_kit_ring)", ring_after);
        check("rumble on a kit: its tail sounds 250..600 ms after the kick has ended", win > 0.0);
        engine_set(0, TP_I2EF, EF_OFF);             /* (rumble removed) */
        for (b = 0; b < 40; b++) {
            engine_render(erl, ERN, 4096);
            while (efx_clear_step() > 0)
                ;
        }
        efx_host_in_seen = 0;
        engine_key(0, 1, 1, 100);
        for (b = 0; b < 12; b++) {
            engine_render(erl, ERN, 4096);
            while (efx_clear_step() > 0)
                ;
            shared_off |= ws_dt == 0;
        }
        seen_off = efx_host_in_seen;
        check("rumble removed: the kit is shared again and no feed is rendered", efx_slot_run_ef(ks) == EF_OFF &&
              shared_off && seen_off == 0);
    }
    {   /* the Mix page's audio mutes at the engine (landing 7b: engine_amix, eng_amix / eng_akeys, perf_tick, drum_post): a
         * kit with a delay on Insert 2, a kick held 3 blocks. `s1` is the sends' sum (the kit's send glide, g), `perc_l`
         * the dry group (the pair's glide), `ts1` the kit's own sends before the glide (the keys', before the slots), `tl`
         * its pair after the slots. Read from the last stretch of each block, after the fade (block >= 12) */
        enum { MB = 120 };
        struct mixr { double s1, perc, ts1, tl_late, tl; } on, wet, mut, punch, wetpunch;
        int run, b, i;
        for (run = 0; run < 5; run++) {
            double s1e = 0.0, pe = 0.0, k1e = 0.0, tle = 0.0, tll = 0.0;
            er_k2 = EF_DELAY;
            er_k2mode = 0;
            er_sends = 64;
            er_start(EF_OFF, 66);
            er_sends = 0;
            er_k2 = EF_OFF;
            punch_d = run >= 3 ? 1u << PX_MUTE : 0u;
            engine_amix(0, run == 1 || run == 4 ? AMIX_WET : AMIX_ON, 0);
            engine_key(0, 1, 1, 100);
            for (b = 0; b < MB; b++) {
                if (b == 3)
                    engine_key(0, 1, 0, 0);
                if (b == 4 && run == 2)                 /* (muted while the kick rings: its echoes are still to come) */
                    engine_amix(0, AMIX_MUTE, 0);
                engine_render(erl, ERN, 4096);
                while (efx_clear_step() > 0)
                    ;
                if (b < 12)
                    continue;
                for (i = 0; i < ERN && i < (int)STRETCH_MAX; i++) {
                    s1e += (double)s1[i] * (double)s1[i];
                    pe += (double)perc_l[i] * (double)perc_l[i];
                    k1e += (double)ts1[i] * (double)ts1[i];
                    tle += (double)tl[i] * (double)tl[i];
                    if (b >= 30)
                        tll += (double)tl[i] * (double)tl[i];
                }
            }
            {
                struct mixr r = {s1e, pe, k1e, tll, tle};
                if (run == 0) on = r; else if (run == 1) wet = r; else if (run == 2) mut = r; else if (run == 3) punch = r;
                else wetpunch = r;
            }
        }
        punch_d = 0;
        engine_amix(0, AMIX_ON, 0);
        printf("    mixer at the engine: on s1 %.3g dry %.3g keys' sends %.3g | wet s1 %.3g dry %.3g | muted s1 %.3g keys' sends %.3g "
               "pair after slots %.3g | punch s1 %.3g dry %.3g\n", on.s1, on.perc, on.ts1, wet.s1, wet.perc, mut.s1, mut.ts1,
               mut.tl_late, punch.s1, punch.perc);
        check("engine: on, the kit's dry, its sends and its Insert 2 echoes are heard", on.perc > 1e-6 && on.s1 > 1e-6 && on.tl_late > 1e-6);
        check("engine: a kit wet only -- its pair is silent after the fade, its sends the same as on's",
              wet.perc == 0.0 && wet.s1 > 0.0 && wet.s1 == on.s1 && on.ts1 > 0.0 && wet.ts1 == on.ts1);
        check("engine: a kit muted at the mixer -- all eleven keys silent before its slots (the keys' sends 0), "
              "its Insert 2 delay rings on through the pair", mut.ts1 == 0.0 && mut.tl_late > 0.05 * on.tl_late && mut.perc > 0.0);
        check("engine: the punch's mute still zeroes the kit's whole level, sends too, on and wet only",
              punch.s1 == 0.0 && punch.perc == 0.0 && wetpunch.s1 == 0.0 && wetpunch.perc == 0.0);
    }
    {   /* an idle kit's glides (landing 7b's residual): render_drums skips an idle kit, so its pair's glide kept its last value and
         * the first hit after a wet-only switch passed over it for ~10 ms. The glides now snap to their targets while it is skipped.
         * A sounding kit set wet only still glides (its dry is not cut in one block) */
        double idle_dry = 0.0, live_dry = 0.0;
        int b, i;
        er_k2 = EF_OFF;
        er_start(EF_OFF, 66);
        engine_amix(0, AMIX_ON, 0);
        engine_key(0, 1, 1, 100);                   /* (heard once: its glides have a value) */
        for (b = 0; b < 4; b++)
            engine_render(erl, ERN, 4096);
        engine_key(0, 1, 0, 0);
        for (b = 0; b < 400; b++)                   /* (and silent: skipped, idle) */
            engine_render(erl, ERN, 4096);
        engine_amix(0, AMIX_WET, 0);
        for (b = 0; b < 3; b++)
            engine_render(erl, ERN, 4096);
        engine_key(0, 1, 1, 100);
        engine_render(erl, ERN, 4096);              /* (the first block of the first hit) */
        for (i = 0; i < ERN && i < (int)STRETCH_MAX; i++) {
            idle_dry += (double)perc_l[i] * (double)perc_l[i];
        }
        engine_key(0, 1, 0, 0);
        engine_amix(0, AMIX_ON, 0);
        for (b = 0; b < 400; b++)
            engine_render(erl, ERN, 4096);
        engine_key(0, 1, 1, 100);                   /* (sounding, then set wet only: still a glide) */
        engine_render(erl, ERN, 4096);
        engine_amix(0, AMIX_WET, 0);
        engine_render(erl, ERN, 4096);
        for (i = 0; i < ERN && i < (int)STRETCH_MAX; i++)
            live_dry += (double)perc_l[i] * (double)perc_l[i];
        engine_key(0, 1, 0, 0);
        engine_amix(0, AMIX_ON, 0);
        printf("    idle kit set wet only: first hit's dry %.3g; a sounding kit set wet the next block %.3g\n",
               idle_dry, live_dry);
        check("engine: an idle kit set wet only plays its first hit with no dry in the first block", idle_dry == 0.0);
        check("engine: a sounding kit set wet only still glides (its dry is there the next block)", live_dry > 0.0);
    }
    printf("-- the master filters' routing: the groups' sends apart while a group filter runs (spec 5.3)\n");
    {
        static float off_k[2][MFR_B * ERN], off_s[2][MFR_B * ERN], off_ko[MFR_B * ERN], off_so[MFR_B * ERN];
        double kit_hf, kit_ohf, syn_hf, syn_lf, syn_olf, kit_olf;
        uint32_t hk[2], hs[2], hb[2];
        char nm[160];
        int d, g;
        mfr_note = 4;                                /* (the kit's fourth sound: bright; the first is a kick, all low) */
        for (d = 0; d < 2; d++) {                    /* off is today's: one core, then the second core's job held */
            mfr_run(1, 0, -1, 0, d, 0);
            hk[d] = mfr_h;
            check(d ? "  a kit with sends, the second core deferred: the shared kit's post took the second-core branch"
                    : "  a kit with sends, one core: the kit played as the shared kit", mfr_shared && (!d || mfr_bus2));
            if (!d) {
                kit_hf = mfr_hf;
                kit_ohf = mfr_ohf;
                kit_olf = mfr_olf;
                memcpy(off_k, mfr_keep, sizeof off_k);
                memcpy(off_ko, mfr_out, sizeof off_ko);
                check("  filters off: the kit's sends and its returns sound", kit_hf > 1e-9 && kit_olf > 1e-9);
            }
            mfr_run(0, 1, -1, 0, d, 0);
            hs[d] = mfr_h;
            if (!d) {
                syn_hf = mfr_hf;
                syn_lf = mfr_lf;
                syn_olf = mfr_olf;
                memcpy(off_s, mfr_keep, sizeof off_s);
                memcpy(off_so, mfr_out, sizeof off_so);
                check("  filters off: the synth track's sends sound", syn_hf > 1e-9 && syn_lf > 1e-9);
            }
            mfr_run(1, 1, -1, 0, d, 0);
            hb[d] = mfr_h;
        }
        printf("  (pinned: kit %08X %08X, synth %08X %08X, both %08X %08X)\n", hk[0], hk[1], hs[0], hs[1], hb[0], hb[1]);
        check("  filters off: the samples are the same as before the routing (kit with sends, shared, one core / second core)",
              hk[0] == MFR_PIN_KIT && hk[1] == MFR_PIN_KIT2);
        check("  filters off: the samples are the same as before the routing (a synth track with sends)",
              hs[0] == MFR_PIN_SYN && hs[1] == MFR_PIN_SYN2);
        check("  filters off: the samples are the same as before the routing (a kit and a synth track together)",
              hb[0] == MFR_PIN_BOTH && hb[1] == MFR_PIN_BOTH2);
        for (d = 0; d < 2; d++) {                    /* the drums' filter at LP 0 */
            mfr_run(1, 0, 0, 0, d, 0);
            snprintf(nm, sizeof nm, "  drums LP 0%s: a kit's sends lose their highs (high-frequency energy %.4f of %.4f)",
                     d ? ", second core" : "", mfr_hf, kit_hf);
            check(nm, mfr_hf < 0.1 * kit_hf && mfr_shared);
            snprintf(nm, sizeof nm, "  drums LP 0%s: the kit's pair and its returns lose their highs (output %.4f of %.4f)",
                     d ? ", second core" : "", mfr_ohf, kit_ohf);
            check(nm, mfr_ohf < 0.2 * kit_ohf);
            mfr_run(0, 1, 0, 0, d, 0);
            check(d ? "  drums LP 0, second core: a synth track's sends and pair are untouched"
                    : "  drums LP 0: a synth track's sends and pair are untouched",
                  mfr_same(mfr_keep[0], off_s[0], MFR_B * ERN) && mfr_same(mfr_out, off_so, MFR_B * ERN));
        }
        for (d = 0; d < 2; d++) {                    /* the melodic filter at HP 127 */
            mfr_run(0, 1, 1, 127, d, 0);
            snprintf(nm, sizeof nm, "  melodic HP 127%s: a synth track's sends lose their lows (low-frequency energy %.4f of %.4f)",
                     d ? ", second core" : "", mfr_lf, syn_lf);
            check(nm, mfr_lf < 0.1 * syn_lf);
            snprintf(nm, sizeof nm, "  melodic HP 127%s: the synth track's pair loses its lows (output %.4f of %.4f)",
                     d ? ", second core" : "", mfr_olf, syn_olf);
            check(nm, mfr_olf < 0.2 * syn_olf);
            mfr_run(1, 0, 1, 127, d, 0);
            /* (the output within a step of the group's sink: off, the returns go in through ret_into, integer at
             * FQ_GRP, half a step each; on, they are added as floats after the filter (data-centric render step 4) --
             * two paths that quantise differently, 2^-FQ_GRP of the mix at most for the two returns. mfr_out is the
             * mix after the master's gains: vol (gain_q12 4096: 1.0) times the codec's 4194303, read back over 4096,
             * the master's own chain at unity here; the tolerance is 2^-FQ_GRP times the largest of them. The sends
             * hold no return here and stay bit for bit) */
            snprintf(nm, sizeof nm, "  melodic HP 127%s: the kits' sends, pair and returns are untouched (a return's low "
                     "end survives; the output within %.3g, a step of the group's sink)", d ? ", second core" : "",
                     mfr_tol);
            check(nm, mfr_same(mfr_keep[0], off_k[0], MFR_B * ERN) && mfr_near(mfr_out, off_ko, MFR_B * ERN, mfr_tol) &&
                          mfr_olf > 1e-9);
        }
        for (d = 0; d < 2; d++) {                    /* both group filters at once (69 §5b.6) */
            static float a_s[MFR_B * ERN], b_s[MFR_B * ERN];
            double err = 0.0, peak = 0.0;
            int n;
            mfr_run(1, 0, 0, 0, d, 0);               /* the kit alone, drums LP 0 */
            memcpy(a_s, mfr_keep[0], sizeof a_s);
            mfr_run(0, 1, 1, 127, d, 0);             /* the synth track alone, melodic HP 127 */
            memcpy(b_s, mfr_keep[0], sizeof b_s);
            mfr_k2 = 1;
            mfr_v2 = 127;
            mfr_run(1, 1, 0, 0, d, 0);               /* both, both filters */
            mfr_k2 = -1;
            for (n = 0; n < MFR_B * ERN; n++) {
                const double sum = (double)a_s[n] + (double)b_s[n], e = fabs((double)mfr_keep[0][n] - sum);
                err = e > err ? e : err;
                peak = fabs(sum) > peak ? fabs(sum) : peak;
            }
            snprintf(nm, sizeof nm, "  drums LP 0 and melodic HP 127 together%s: the sends are each group's own filter's "
                     "(the two runs alone added: off by %.3g of %.3g)", d ? ", second core" : "", err, peak);
            check(nm, peak > 1e-3 && err <= 1e-6 * peak && mfr_shared);
        }
        for (d = 0; d < 2; d++) {                    /* a stretch that fades a filter out: on for six blocks, then the
                                                      * knob back to the middle (10 ms: the next two blocks fade) */
            static float on_k[MFR_B * ERN];
            double r[4];
            int b, n, tail_nz = 0;
            mfr_run(1, 0, 0, 0, d, 0);
            memcpy(on_k, mfr_keep[0], sizeof on_k);
            mfr_at = 6;
            mfr_at_k = 0;
            mfr_at_v = MS_FILT_OFF;
            mfr_run(1, 0, 0, 0, d, 0);
            mfr_at = -1;
            for (b = 5; b < 9; b++) {                /* the filter's share of the sends, a block: what it takes away */
                double e = 0.0, o = 0.0;
                for (n = b * ERN; n < (b + 1) * ERN; n++) {
                    const double x = (double)mfr_keep[0][n] - (double)off_k[0][n];
                    e += x * x;
                    o += (double)off_k[0][n] * (double)off_k[0][n];
                }
                r[b - 5] = o > 0.0 ? e / o : 0.0;
            }
            for (n = 9 * ERN; n < MFR_B * ERN; n++)
                tail_nz |= mfr_keep[0][n] != 0.0f;
            snprintf(nm, sizeof nm, "  drums LP 0 faded out%s: the same as on before the turn, then a fade (the filter's "
                     "share %.3f %.3f %.3f %.3f), then the same as off", d ? ", second core" : "", r[0], r[1], r[2], r[3]);
            check(nm, mfr_same(mfr_keep[0], on_k, 6 * ERN) && r[0] > r[1] && r[1] > r[2] && r[2] > 0.0 && r[3] < r[2] &&
                          mfr_same(mfr_keep[0] + 9 * ERN, off_k[0] + 9 * ERN, (MFR_B - 9) * ERN) && tail_nz);
        }
        {   /* the mix's filter beside the groups': on the mix alone (after the sends' copy), so the sends are what the
             * groups' filters made of them; alone it routes nothing apart */
            static float g_s[MFR_B * ERN], g_o[MFR_B * ERN], o_s[MFR_B * ERN];
            double g_olf, o_ohf;
            mfr_k2 = 1;
            mfr_v2 = 127;
            mfr_run(1, 1, 0, 0, 0, 0);               /* the groups' filters, the mix's off */
            memcpy(g_s, mfr_keep[0], sizeof g_s);
            memcpy(g_o, mfr_out, sizeof g_o);
            g_olf = mfr_olf;
            mfr_at = 0;                              /* the mix's at HP 127 from the first block */
            mfr_at_k = 2;
            mfr_at_v = 127;
            mfr_run(1, 1, 0, 0, 0, 0);
            snprintf(nm, sizeof nm, "  the mix's HP 127 with drums LP 0 and melodic HP 127: the sends as the groups' filters "
                     "left them, the output's lows gone (%.4f of %.4f)", mfr_olf, g_olf);
            check(nm, mfr_same(mfr_keep[0], g_s, MFR_B * ERN) && !mfr_same(mfr_out, g_o, MFR_B * ERN) && mfr_olf < 0.2 * g_olf);
            mfr_k2 = -1;
            mfr_at = -1;
            mfr_run(1, 1, -1, 0, 0, 0);              /* the filters off */
            memcpy(o_s, mfr_keep[0], sizeof o_s);
            o_ohf = mfr_ohf;
            mfr_at = 0;
            mfr_at_k = 2;
            mfr_at_v = 0;
            mfr_run(1, 1, -1, 0, 0, 0);              /* the mix's alone, LP 0 */
            mfr_at = -1;
            snprintf(nm, sizeof nm, "  the mix's LP 0 alone: the sends untouched (nothing routed apart), the output's highs "
                     "gone (%.4f of %.4f)", mfr_ohf, o_ohf);
            check(nm, mfr_same(mfr_keep[0], o_s, MFR_B * ERN) && mfr_ohf < 0.2 * o_ohf);
        }
        {   /* the metronome: the drums' filter does not touch it */
            static float off_m[MFR_B * ERN];
            double mo;
            mfr_run(0, 0, -1, 0, 0, 1);
            memcpy(off_m, mfr_out, sizeof off_m);
            mo = mfr_ohf;
            mfr_run(0, 0, 0, 0, 0, 1);
            check("  the metronome sounds, and the drums' filter at LP 0 does not filter it (the same output)",
                  mo > 1e-9 && mfr_same(mfr_out, off_m, MFR_B * ERN));
        }
        (void)g;
    }
    mod_master();
    kind_flight();
    kit_masks();
    drum_glide4();
    claim_cost_test();
    trim_run_tests();
    pool_guard_tests();
    lift_tests();
    fx_job_engine_cases();
    bt_master_glide();
    printf("%s\n", bad ? "engine_slot FAILED" : "engine_slot passed");
    return bad != 0;
}
