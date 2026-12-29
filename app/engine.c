/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 audio engine; see engine.h. The shape is X0X's: a command queue from the main loop, the
 * sequencer stepped sample-accurately between renders, one stretch of frames rendered as the first
 * core's part plus the second core's job, summed in one fixed order so a device with one core and a
 * device with two produce the same samples, then the sends, the two FX tracks, the master.
 *
 * Who owns which bytes: the synth reads the project's par[] arrays directly (synth_init takes the
 * pointer; the main loop writes bytes). The drumlines and the FX tracks read the engine's
 * own copy (epar), so a parameter lock can override a knob without touching the project's value,
 * and the knob's value returns when the lock ends. The sequencer is only ever stepped here. */
#include "engine.h"
#include "plat.h"
#include "app.h"
#include "fastmath.h"
#include "dsp/qmath.h"                                 /* the audio path's maths */
#include "dsp/fixq.h"
#ifdef PLAT_HOST
#include <stdio.h>                                       /* (drain's host assertion: fprintf, abort) */
#include <stdlib.h>
#endif

#define POOL PLAT_POOL
/* DSP placement is selected by tools/size_fns.py. Calls through a pointer also reach code placed in RAM,
 * beyond the XIP window's direct-call range. */
static inline void *dsp_far(void *p) { void *volatile q = p; return q; }
#define DSP_FAR(fn) ((__typeof__(&fn))dsp_far((void *)&fn))

/* time per stage of the render, in plat_cycles() units: running totals (wrapping; the Status page
 * takes differences) and the frames rendered */
volatile uint32_t eng_prof[ENG_PROF_N], eng_prof_frames, eng_prof_worst[ENG_PROF_N];
volatile uint32_t eng_vworst[NVOICE + 3];          /* (engine.h) */
volatile uint8_t eng_prof_reset;
volatile uint32_t eng_prof_drum[NTRK];
static uint32_t prof_block0[ENG_PROF_N];
uint16_t trace[TRACE_N][TRACE_K], trace_worst[TRACE_N][TRACE_K];   /* (engine.h) */
static uint32_t trace_w, trace_take;
#define PROF_T(v) uint32_t v = plat_cycles()
/* (local fork, rated-320 2026-11-04) the slowest block's timeline (samples.c SB_PROF part 5, tools/perf_read.py): when
 * each core began and ended its parts of each stretch, absolute ticks while the block renders, from the block's start in
 * eng_tl_worst (0: not that block). The block's TL_HEAD words, then TL_W a stretch for the first TL_S - 1 and the last */
static volatile uint32_t tl_cur[TL_HEAD + TL_S * TL_W];
uint32_t eng_tl_worst[TL_HEAD + TL_S * TL_W];       /* (engine.h) */
static uint32_t tl_t0, tl_s, tl_b = TL_HEAD;
#define TL_AT(w) (tl_cur[w] = plat_cycles())
/* tl_b as the second core reads it: a value past the last stretch's slot is taken as that slot (the timeline
 * mislabelled for a stretch, never a write past tl_cur) */
static inline uint32_t TL_B1(void)
{
    const uint32_t b = tl_b;                              /* (read once) */
    return b <= TL_HEAD + (TL_S - 1) * TL_W ? b : TL_HEAD + (TL_S - 1) * TL_W;
}
#define PROF_ADD(k, t0) (eng_prof[k] += plat_cycles() - (t0))

/* ---------------------------------------------------------------- state --- */
seq_t seq CR_SEQ;
volatile uint8_t eng_step[NSEQT];
volatile uint16_t eng_peak[NALLTRK];
volatile uint8_t eng_drum_hit[NDRUM];
volatile int8_t eng_hit_trk;
volatile uint32_t eng_drum_hit_ms[NDRUM];
volatile uint32_t eng_midi_hit_ms[NTRK];
volatile uint8_t eng_voices, eng_voices_max = NVOICE;
volatile uint32_t eng_guard_count;
volatile uint32_t eng_guard_diag[8];
volatile uint32_t eng_punch_drum, eng_punch_mel;
volatile float eng_pump_db;
volatile float eng_clip;
volatile uint8_t eng_scene_now, eng_scene_cue = 0xFF;
int16_t eng_scope[SCOPE_N];
volatile uint32_t eng_scope_w;
volatile uint16_t eng_quiet;

/* the units, in the pool (their structs are opaque: a byte array each, 8-aligned for their floats) */
static uint8_t synth_mem[SYNTH_BYTES] POOL __attribute__((aligned(8)));
/* drumline units: NDL of them for the pool's sake (three drum tracks at once; a fourth drum track stays silent,
 * eng_kit_silent, until one of the others changes engine: dl_rehome). Three, not four, since step_t grew to twelve
 * bytes. */
#define NDL 3
static uint8_t dl_mem[NDL][DRUMLINE_BYTES] PLAT_SPARE __attribute__((aligned(8)));   /* (the kits: in NOINIT's
                                                      * spare room, outside the SRAM budget) */
static uint8_t dl_slot[NTRK];                              /* the unit a drum track owns, 0xFF none */
static uint8_t dl_owner[NDL];                              /* the track owning each unit, 0xFF free */
static uint8_t mst_mem[MASTER_BYTES] __attribute__((aligned(8)));
/* the effects list's places that are not a track's (efx.h): the FX 1 and FX 2 sends' slots and the master's. A track's
 * two live in the synth's memory (synth_slot). The master's slot is Master FX's (set from MS_CTYPE .. MS_CMIX and
 * MS_CK3 .. MS_CX4), bound to the master (master_slot) and run by master_process on its pair through the one runner */
static uint8_t fx_slot_mem[2][EFX_SLOT_BYTES] POOL __attribute__((aligned(8)));
static uint8_t mst_slot_mem[EFX_SLOT_BYTES] POOL __attribute__((aligned(8)));
/* the effects' one pool (efx.h): EFX_NB blocks of EFX_INS_N int16. The count is this build's, measured, not chosen: free
 * SRAM after the sends' own statics (fx_mem 11,520 B, the delay pair 44,800, rv2_line 65,536) went, less the gate's
 * 8,192 B, in 2 KB blocks -- 66 blocks here (135,168 B); the build left 8,480 B free.
 * It is 8-aligned: the head of a run holds the kernels' states. The plan's ceiling EFX_MAX 80 is the masks' extent,
 * not a target */
#define EFX_NB 66
static int16_t efx_mem[EFX_NB * EFX_INS_N] POOL __attribute__((aligned(8)));
_Static_assert(EFX_NB > 0 && EFX_NB <= EFX_MAX, "the pool fits the masks' extent");
#define SY ((synth_t *)(void *)synth_mem)
#define DL(t) ((drumline_t *)(void *)dl_mem[dl_slot[t]])
static int dl_take(int t)                                  /* a free unit for track t: 1 = got one */
{
    int k;
    if (dl_slot[t] != 0xFFu)
        return 1;
    for (k = 0; k < NDL; k++)
        if (dl_owner[k] == 0xFFu) {
            dl_owner[k] = (uint8_t)t;
            dl_slot[t] = (uint8_t)k;
            return 1;
        }
    return 0;
}
static void dl_drop(int t)
{
    if (dl_slot[t] != 0xFFu) {
        dl_owner[dl_slot[t]] = 0xFF;
        dl_slot[t] = 0xFF;
    }
}
#define EFXS(k) ((efx_slot_t *)(void *)fx_slot_mem[k])   /* the sends' slots (efx.h's runner) */
#define MSTS ((efx_slot_t *)(void *)mst_slot_mem)        /* the master's (Master FX: its numbers and its run) */
#define MST ((master_t *)(void *)mst_mem)
/* the master: the core (RAM), or with the mix's filter on or fading the wrapper that puts pass 1 and the filter inside it (fx.c; the master's own busy
 * byte, so the pick and the wrapper agree) */
#define MST_RUN(m, pl, pr, ml, mr, ol, or_, n) \
    (master_mix_busy(m) ? DSP_FAR(master_process_mix) : DSP_FAR(master_process_core))(m, pl, pr, ml, mr, ol, or_, n)
_Static_assert(2 * NTRK + 3 == EP_TRACK(NTRK - 1, 1) + 1,
               "a slot a place: the two inserts of every track, the two sends and the master");
_Static_assert(SYN_BUS == APP_BLOCK, "the bus pair is one block (synth.h SYN_BUS): a longer render would truncate it");
/* a place's slot (efx.h EP_*): by place id, so a place's number is its claim order. The binding is total over the
 * places, so a caller cannot put one place's slot in another's turn */
static efx_slot_t *eng_slot_at(int place)
{
    if (place == EP_FX1)
        return (efx_slot_t *)(void *)fx_slot_mem[0];
    if (place == EP_FX2)
        return (efx_slot_t *)(void *)fx_slot_mem[1];
    if (place == EP_MSTR)
        return (efx_slot_t *)(void *)mst_slot_mem;
    if (place >= EP_TRK0 && place < EP_TRK0 + 2 * NTRK)
        return synth_slot(SY, (place - EP_TRK0) >> 1, (place - EP_TRK0) & 1);
    return 0;
}
/* the host's (and the page's) place, as a place id: a track with its insert, or one of the sends and the master */
static int eng_place_of(int place, int which)
{
    if (place >= 0 && place < NTRK)
        return EP_TRACK(place, which ? 1 : 0);
    return place == ENGP_FX1 ? EP_FX1 : place == ENGP_FX2 ? EP_FX2 : place == ENGP_MSTR ? EP_MSTR : -1;
}
static efx_slot_t *place_slot[2 * NTRK + 3];     /* every place's slot, by place id (the pool's order IS the ids': nothing to
                                                  * permute; the binding is by construction -- tests/host/
                                                  * engine_slot_test.c checks every place has a slot of its own) */
static __attribute__((noinline)) void eng_slot_bind(void)
{
    int p;
    for (p = 0; p < (int)(sizeof place_slot / sizeof place_slot[0]); p++)
        place_slot[p] = eng_slot_at(p);
}
void eng_slot_place(void)
{
    if (!place_slot[0])                          /* (the slots never move: found once) */
        eng_slot_bind();
    efx_place(place_slot, (int)(sizeof place_slot / sizeof place_slot[0]));
}
int eng_slot_has(int place, int which)
{
    const efx_slot_t *s = eng_slot_at(eng_place_of(place, which));
    return s ? efx_slot_held(s) : 0;
}
int eng_slot_time(int place, int which, int v)
{
    const efx_slot_t *s = eng_slot_at(eng_place_of(place, which));
    return s ? efx_slot_time(s, v) : -1;
}
#ifdef PLAT_HOST
int eng_host_slot_mode(int place, int which)
{
    const efx_slot_t *s = eng_slot_at(eng_place_of(place, which));
    return s ? efx_host_mode(s, 0) : -1;
}
#endif
int eng_slot_fits(int place, int which, int ef, int mode)
{
    const int p = eng_place_of(place, which);
    const efx_slot_t *s = eng_slot_at(p);
    return s ? efx_slot_fits(s, ef, mode, efx_place_ask(p)) : 0;
}
/* the tracks a lock or a MOD lane can put on what a tail doesn't follow, in any pattern: a voice's character, an LFO of another
 * kind, a filter (the pulse's tails follow all but the ladder), the hybrid's stretch; the pulse's ring and noise, and where its
 * LFO goes; and those with a voice mode on some steps, whose next mono key takes the note over. Their released notes keep their
 * voices (tail.h), so a song's own always find them there. From bit 8: the tracks where one can move the damper, the release or
 * the octave (synth_tails_keep) */
static uint32_t tails_kept(void)
{
    uint32_t m = 0;
    for (int k = 0; k < NLANE; k++) {
        const lane_t *l = &pats.lane[k];
        const int t = lane_is_mod(l) ? lane_mod_tgt(l) : l->trk;
        if (!l->used || t < 0 || t >= NTRK)
            continue;
        const uint8_t *par = proj.trk[t].par;
        const int p = l->param, pulse = par[TP_ENGINE] == EG_PULSE;
        if (p == TP_FTYPE || p == TP_CTYPE || p == TP_LTYPE || p == TP_VMODE ||
            (pulse ? p == TP_X2 || p == TP_X3 || (p == TP_X1 && par[TP_X3]) || p == TP_LX || p == TP_LDEST : p == TP_X1) ||
            (p == TP_CMIX && par[TP_CTYPE] < NCT && EFX[par[TP_CTYPE]].voice))
            m |= 1u << t;
        if (p == TP_E4 || p == TP_R || p == TP_OCT)
            m |= 256u << t;
    }
    return m;
}
static void guard_log(void);                           /* (the overload guard's, below: the session's shed line) */
void engine_pool_poll(void)
{
    int i;
    guard_log();                                       /* (the session's one shed line: the main loop's, never the
                                                        * interrupt's) */
    synth_tails_keep(SY, tails_kept());
    for (i = 0; i < 512 && efx_clear_step() > 0; i++)   /* (efx.h: 64 int16 a call; a cap, so a frame draws) */
        ;
}
/* the delay and the reverb lines are the pool's now (efx.h: efx_need, efx_pool_set): a slot keeps only its states, at
 * the head of the run it holds. FX 1 is no longer the only place with a delay, nor FX 2 the only one with a reverb */

/* the engine's parameter copy (drumlines, FX read it; locks override it) and the project's
 * contiguous array (app.h proj_par: the synth and the sequencer read that one) */
static uint8_t epar[NALLTRK][NTP] POOL;
static uint8_t (*ppar)[NTP];
static uint8_t lock_on[NALLTRK][NTP / 8 + 1];     /* bit: the parameter is under a lock */
static uint8_t eng_drum[NTRK];                     /* the track's engine is the drumline (ISR's view) */
static uint8_t midi_kit[NTRK];                  /* per track, the committed kind (ppar's TP_ENGINE, never a lock's) as
                                                  * this interrupt last applied it: 1 kit, 0 not */
static uint16_t kit_held[NTRK];                 /* per track, the MIDI notes 36-46 down as a kit's keys (bit i: note
                                                  * KIT_NOTE0 + i), so a note's release ends what its press played
                                                  * whatever the track's kind is by then (midi_in); emptied when the
                                                  * kind changes, which lets those keys go (midi_kind) */
/* a send's bytes as its slot on the catalog: the page's four knobs (TP_E1..E4), the width (TP_FX_WIDTH), the filter
 * (TP_FENV, TP_CUT). The catalog's three knobs and its mix are the slot's, and a send's fourth knob is one of the
 * effect's extras -- a delay's fine, a chorus's or the lofi's width, a phaser's feedback, the reverb's damp: the same
 * words the page prints (efx.h efx_knob_word). A send returns its wet alone (efx.h), so its mix is full; the return's
 * level is TP_LEVEL, as it has been. The effect's memory is asked for here (efx_slot_alloc: a send's run carries the
 * lag it hides).
 *
 * The effect is the project's two bytes as the page wrote them, read straight: TP_ENGINE is the catalog's id and
 * TP_FXMODE its mode, and they are the send's only identity. Converting them to fx.h's one pick here and back would
 * lose every effect fx.h has no kernel for (off, the character's seven) -- the review's finding, round 1, 2026-11-30 */
static void send_setup(int k)
{
    efx_slot_t *s = EFXS(k);
    const uint8_t *p = epar[AUX_FX1 + k];
    uint8_t knob[4], xt[4] = {0, 0, 0, 0};
    const int ef = p[TP_ENGINE], mode = p[TP_FXMODE];
    knob[0] = p[TP_E1];
    knob[1] = p[TP_E2];
    knob[2] = p[TP_E3];
    knob[3] = 127;                            /* (a send's dry is never passed: its mix is the wet's own) */
    xt[0] = p[TP_E4];
    if (ef == EF_DELAY)                       /* (time, fine, repeats, tone: the fine is the first extra; WOBBLE and SMEAR
                                               * the third and fourth, in Insert 2's X3 and X4, free on an FX track) */
        knob[1] = p[TP_E3], knob[2] = p[TP_E4], xt[0] = p[TP_E2], xt[1] = p[TP_FX_WIDTH], xt[2] = p[TP_I2X3],
        xt[3] = p[TP_I2X4];
    else if (ef == EF_REVERB)                 /* (the type is the project's mode byte; the damp is the second extra) */
        xt[0] = (uint8_t)mode, xt[1] = p[TP_E4];
    else {                                    /* (a send's second and third extras: Insert 2's X2 and X3, free on an
                                               * FX track -- the gate's SMOOTH and SWING, the phaser's STYLE and SYNC.
                                               * A named extra of its effect is the track's own byte (ppar), never a MOD
                                               * lane's value in epar: a lane left there by the gate plays no style,
                                               * spec §3, as synth.c ins_own_extras for a track's Insert 2) */
        xt[1] = (efx_extra_named(ef, 1) ? ppar[AUX_FX1 + k] : p)[TP_I2X2];
        xt[2] = (efx_extra_named(ef, 2) ? ppar[AUX_FX1 + k] : p)[TP_I2X3];
    }
    efx_slot_set(s, ef, mode, knob);
    efx_slot_extras(s, xt);
    efx_slot_filter(s, p[TP_FENV], p[TP_CUT]);      /* (its run is efx_place's ask, in the places' order: the sends
                                                     * claim first, so this sets no memory) */
}
static int mst_slot_par(int p)                    /* a master value that is Master FX's: its slot's (mst_slot_set, below;
                                                  * both ranges bounded: lint_master_ranges) */
{
    return (p >= MS_CTYPE && p <= MS_CMIX) || (p >= MS_CK3 && p <= MS_CX4);
}
/* Master FX as its slot: the effect MS_CTYPE (EF_OFF when the mix is 0: the stage skipped, the effect let go), the reverb's
 * mode MS_CX1 (efx_mode_run), the knobs MS_CAMT, MS_CTONE, MS_CK3, the mix MS_CMIX and the extras MS_CX1 .. MS_CX4, read
 * where they are (the master's own copy). The slot holds the numbers and the run (efx.h EFXP_MASTER); master_process runs
 * it on the pair. Called where the master's numbers land (a load, a knob, a CC) and once at engine_init */
static uint8_t mst_own_x[2];                      /* Master FX's MS_CX2, MS_CX3 as the hand set them (C_MASTER: a knob, a
                                                  * load, a CC), never a MOD lane's (s_lock's mst_write_val) -- the
                                                  * engine's own copy; MST holds whichever came last */
static void mst_slot_set(void)
{
    const int mix = master_get(MST, MS_CMIX), ty = master_get(MST, MS_CTYPE);
    const int ef = mix && ty < NEF ? ty : EF_OFF;
    const uint8_t knob[4] = {(uint8_t)master_get(MST, MS_CAMT), (uint8_t)master_get(MST, MS_CTONE),
                             (uint8_t)master_get(MST, MS_CK3), (uint8_t)mix};
    /* (a named extra of its effect, the phaser's STYLE and SYNC, is the hand's byte: a lane on it, left by the gate's
     * SMOOTH and SWING, plays no style at a step -- spec §3, as a track's Insert 2 and a send) */
    const uint8_t xt[4] = {(uint8_t)master_get(MST, MS_CX1),
                           efx_extra_named(ty, 1) ? mst_own_x[0] : (uint8_t)master_get(MST, MS_CX2),
                           efx_extra_named(ty, 2) ? mst_own_x[1] : (uint8_t)master_get(MST, MS_CX3),
                           (uint8_t)master_get(MST, MS_CX4)};
    efx_slot_set(MSTS, ef, ef == EF_REVERB ? xt[0] : 0, knob);
    efx_slot_extras(MSTS, xt);
}
/* what lifts a quiet signal after the voices, told to the synth (synth_lift) at the next stretch's set-up once a setting it
 * comes from moved (lift_due): the master's effect and levels, a send's effect, FX 1's send into FX 2. Every writer of
 * those marks it: a knob, a load, a CC, a scene's or a step's lock, a MOD lane */
static uint8_t lift_due = 1;
static __attribute__((noinline)) void lift_tell(void)
{
    int k, w = 0;
    lift_due = 0;
    if (master_lifts(MST) || (master_get(MST, MS_CMIX) && efx_lifts(master_get(MST, MS_CTYPE), master_get(MST, MS_CAMT))))
        w = SL_MASTER;
    for (k = 0; k < 2; k++)
        if (efx_lifts(epar[AUX_FX1 + k][TP_ENGINE], epar[AUX_FX1 + k][TP_E1]))
            w |= SL_FX1 << k;
    if ((w & SL_FX2) && epar[AUX_FX1][TP_SEND2])       /* (FX 1 goes on into FX 2) */
        w |= SL_FX1;
    synth_lift(SY, w);
}
static uint32_t metro_left;                       /* the metronome's click: samples left, phase, rate */
static float metro_ph, metro_inc;
static int16_t bend_c[NTRK];                      /* the bend component's cents, per track */
/* MIDI for the main loop (midicc.c): every CC, Program Change, the master channel's notes, and every track's
 * notes for the track on the screen (midicc.c key_midi), raw USB-MIDI packets; the interrupt writes, the main loop
 * reads (engine_cc_take); full, the newest is dropped, a CC 16 places sooner than a note. 64 is about 17 ms of a busy
 * controller's CCs between two UI frames (longer during a flash write) */
#define CCQ 64u
static volatile uint32_t ccq[CCQ];
static volatile uint8_t ccq_w, ccq_r;
static void ccq_put(uint32_t pkt)
{
    uint8_t w = ccq_w;
    if ((uint8_t)(w - ccq_r) >= ((pkt >> 12 & 15u) == 0xBu ? CCQ - 16u : CCQ))   /* (CCs leave room for notes: an off
                                                     * lost would hold its throw) */
        return;
    ccq[w % CCQ] = pkt;
    ccq_w = (uint8_t)(w + 1u);
}
int engine_cc_take(uint32_t *pkt)
{
    uint8_t r = ccq_r;
    if (r == ccq_w)
        return 0;
    *pkt = ccq[r % CCQ];
    ccq_r = (uint8_t)(r + 1u);
    return 1;
}
static uint8_t perf_tail[NTRK], perf_mute[NTRK];  /* the drum tracks' punch state (the synth's perf_t is the synth's) */
static int8_t perf_pan[NTRK];
static int8_t perf_pan_base[NTRK];                /* the sequencer's pan offset (the arp's stereo), under the LFO */
static uint8_t dl_punch_hp[NTRK];                 /* a drum track under the punch filter (its dynamic filter raised) */
static float pan_lfo_ph;                          /* the punch pan LFO, ~2 Hz */
static float vib_ph;                              /* the punch vibrato, 6 Hz */

/* the second core */
static int (*c2_run)(void (*)(uint32_t), uint32_t);
static int (*c2_wait)(void);
void engine_set_core2(int (*run)(void (*)(uint32_t), uint32_t), int (*wait)(void))
{
    c2_run = run;
    c2_wait = wait;
}
void engine_scope(int trk)
{
    synth_scope_track(SY, trk);
}
int engine_scope_read(int16_t *dst, int n, float *hz)
{
    return synth_scope_read(dst, n, hz);
}
int engine_core2_state(void)
{
    if (!c2_run)
        return 0;
    if (plat_cpu2_barred())
        return 3;
    return plat_cpu2_on() ? 1 : 2;
}

/* ------------------------------------------------------- overload guard --- */
/* The guard has four levels, judged at the block boundaries from the last block's load: 0 everything runs, 1 the
 * tracks' Insert 2 is held dry, 2 Insert 1 too, 3 the voices are capped (8 of 16: the quietest end early). A block
 * over the line (three in a row over 92 %, or the average over 85 %) is a trip, and a trip lands at 2 in one block -- the
 * inserts shed first, because a wet return or a dirty stage is worth less than a note. The block after it is the
 * test of whether that relieved anything: a further trip while the ladder is at 2 steps to 3, which is the cap this
 * guard has always had, reached after the inserts have had their block. A single block's spike does not trip it (a
 * chord's note-ons, a hit: shedding afterwards would not have saved that block). It comes back one level per
 * GUARD_STEP_FRAMES: once the average has stayed under 70 % (85 with an output ring) for a second with no such run,
 * 3 -> 2 (the voices all back), then 2 -> 1, then 1 -> 0. A trip on the way starts again from 2.
 * (Before, a trip went straight to eight voices and the release gave two back a second; the ladder replaces that, so
 * the load the inserts give back is measured before any voice is.) The platform reports each block's load after
 * rendering it (same context as engine_render); the level is made at the end of that block, so the next one renders
 * with it. */
#define GUARD_ON_LAST 92u
#define GUARD_ON_RUN 3u
#define GUARD_ON_AVG 85u
#define GUARD_RING_BUDGET 100u
#define GUARD_OFF 70u
/* (2026-11-17) with an output ring the trip is over GUARD_RING_BUDGET, so the release cannot sit at the no-ring 70: a
 * project that settles in the 70-85 band never gave its voices back, and one trip kept the pool at eight for the rest
 * of the song (measured on unit 2: a load at 78 % after a trip, and a pool where 18 and 20 voices read identically
 * because both were capped at eight). The ring's release keeps the 15-point margin under its trip that the no-ring
 * path has (85 under 100 here, 70 under 85 there). tests/scenarios/guard_ring.xy pins it. */
#define GUARD_OFF_RING 85u
#define GUARD_STEP_FRAMES 44100u
#define GUARD_VOICES 8
/* With a ring, use its buffering rather than the direct-render path's 85/92% margins.
 * A successful take can leave zero spare while a sub-budget render is recovering;
 * only over-budget renders without a spare count towards the three-block run.
 * Sustained demand above one block per block still trips, even with a spare.
 * This is the app's render budget, not a guarantee about radio/output deadlines. */
static uint8_t guard_shed, guard_applied, guard_run, guard_run_max, guard_ring;
static uint32_t guard_avg_q8, guard_calm, guard_frames;
volatile uint8_t eng_slot_shed;
volatile uint32_t eng_slot_shed_count;
/* the session's one line, latched once: the interrupt fills the event (level, mask and the trip's numbers) and the main
 * loop writes it a frame later. `shed_said` is the main loop's, set BEFORE it prints, and the interrupt only fills an
 * event while it is 0 and the latch is empty -- so no store of it can be half a later event's, and the line is the
 * session's one (both are the interrupt's and the main loop's, so neither is a read the optimiser may elide:
 * efx.c's efx_marks, the same rule) */
static volatile struct { uint8_t lv, mask, load, avg, run; } shed_ev;
static volatile uint8_t shed_said;
static uint32_t la_pct;                                   /* the last block's look-ahead run, % of its time */
/* a diagnostic three digits at most: the line cannot run past its 40 bytes, whatever the platform reports */
static uint32_t shed_3(uint32_t v) { return v > 999u ? 999u : v; }
/* the ladder's step told to the tracks' slots: Insert 2 at the first level, Insert 1 above it. A send or the master
 * takes nothing from efx_slot_shed (its own refusal: a send's return is a wet path, and the master's effect is the whole
 * mix -- dropping it moves every track at once, where a step is one track's inserts), so the two are never shed whatever
 * the level is */
static void shed_apply(void)
{
    int t, w;
    for (t = 0; t < NTRK; t++)
        for (w = 0; w < 2; w++)
            efx_slot_shed(synth_slot(SY, t, w), w == 0 ? guard_shed >= 2 : guard_shed >= 1);
}
/* the tracks whose inserts the guard holds dry now (bit t: track t + 1). It walks live slot state with no lock: the
 * guard's own trip is the interrupt's (`shed_ev.mask`, the log's), while the Debug page asks it from the main loop --
 * racy there, for the screen and the host only (synth.h's scope reads the voices the same way) */
uint32_t eng_slot_shed_mask(void)
{
    uint32_t m = 0;
    int t, w;
    for (t = 0; t < NTRK; t++)
        for (w = 0; w < 2; w++)
            if (efx_slot_shedding(synth_slot(SY, t, w)))
                m |= 1u << t;
    return m;
}
/* the ladder's last level waits for a block in which every place it shed owed nothing: a trip that arrives while a ramp
 * is still running has relieved nothing yet, and capping the voices then would do it on a block of full work. What a
 * place DID is the question (efx_slot_dry reads efx_slot_forget's answer), so one that rendered nothing this block --
 * a refused slot, one whose track fell silent, one with nothing to hold -- is done and holds nothing back */
static int shed_dry(void)
{
    int t, w;
    for (t = 0; t < NTRK; t++)
        for (w = 0; w < 2; w++)
            if (!efx_slot_dry(synth_slot(SY, t, w)))
                return 0;
    return 1;
}
void engine_load(uint32_t pct, int ahead)
{
    uint32_t frames = guard_frames;
    const int over = ahead < 0 ? pct > GUARD_ON_LAST : ahead == 0 && pct > GUARD_RING_BUDGET;
    const uint32_t avg_limit = ahead < 0 ? GUARD_ON_AVG : GUARD_RING_BUDGET;
    guard_frames = 0;
    /* (the note-start check, synth.c find_voice: the last block's load without its look-ahead run, which was the
     * next block's sequencing: else a block before a section change, carrying it, has the chord's notes steal) */
    synth_load_hint(SY, pct > la_pct ? pct - la_pct : 0u, ahead > 0);
    if (over && (guard_run || ahead < 0))
        synth_trim_tail(SY);                       /* (Part 3: an over-budget block ends the quietest release tail. With
                                                    * the output ring the second in a row and on: a lone one spent the
                                                    * spare block and lost nothing, and guard_run, still the run before
                                                    * this block, is 0 after any block that is not over. With no ring
                                                    * there is no spare, so the first) */
    guard_avg_q8 = (guard_avg_q8 * 15u + pct * 256u) / 16u;
    guard_ring = (uint8_t)(ahead >= 0);                        /* (the output ring: its budget and release differ) */
    guard_run = over ? (uint8_t)(guard_run < 255u ? guard_run + 1u : 255u) : 0u;
    if (guard_run > guard_run_max)
        guard_run_max = guard_run;                      /* (the longest run of over-budget blocks: the margin, reset when
                                                          * read) */
    if (guard_run >= GUARD_ON_RUN || guard_avg_q8 > avg_limit * 256u) {
        if (guard_shed < 2 || (guard_shed == 2 && shed_dry())) {
            /* (a trip: 0 and 1 land at 2; 2 steps to 3 only once what it shed has stopped -- a place still ramping
             * has given nothing back, and one that never had a stage does not hold it back) */
            guard_shed = guard_shed < 2 ? 2u : 3u;
            eng_slot_shed = guard_shed;
            shed_apply();                            /* (this block's slots, so the page and the host read the same
                                                      * state the next block renders) */
            eng_slot_shed_count++;
            eng_guard_count++;                       /* (the record's own count: samples.c part 6, `stats`) */
            eng_guard_diag[0] += guard_run >= GUARD_ON_RUN;
            eng_guard_diag[1] += guard_avg_q8 > avg_limit * 256u;
            eng_guard_diag[2] = pct;
            eng_guard_diag[3] = guard_avg_q8;
            eng_guard_diag[4] = (uint32_t)(ahead + 1);
            eng_guard_diag[5] = guard_run;
            eng_guard_diag[6] = eng_prof_frames;
            eng_guard_diag[7] = synth_load_steals;
            if (!shed_said && !shed_ev.lv) {     /* (the event's own numbers, latched once: the main loop writes them
                                                  * a frame later, and the level can move two blocks later) */
                shed_ev.lv = guard_shed;
                shed_ev.mask = (uint8_t)eng_slot_shed_mask();
                shed_ev.load = (uint8_t)(pct > 255u ? 255u : pct);
                shed_ev.avg = (uint8_t)shed_3(guard_avg_q8 / 256u);
                shed_ev.run = guard_run;
            }
        }
        guard_calm = 0;
    } else if (guard_shed) {
        if (guard_avg_q8 >= (guard_ring ? GUARD_OFF_RING : GUARD_OFF) * 256u || guard_run) {
            guard_calm = 0;                          /* (a lone block over the run's line pauses the release too) */
        } else if ((guard_calm += frames) >= GUARD_STEP_FRAMES) {
            guard_calm = 0;
            guard_shed--;                            /* (one level down a step: 3 -> 2 gives the voices all back) */
            eng_slot_shed = guard_shed;
            shed_apply();
        }
    }
    synth_tails_shut(SY, guard_shed);                /* (the slots in use ring on: synth_trim_tail ends the quietest) */
}
/* the guard's averaged load, % in Q8 (pages.c MOD VIEW compares it with its own 80 / 70 in that scale: in whole
 * percent, 80.x % reads 80 and its guard would never trip) */
uint32_t eng_guard_avg_q8(void) { return guard_avg_q8; }
/* the guard's over-run high-water (spec §3: the longest run of blocks over the guard's line with no block ahead
 * (`GUARD_RING_BUDGET` with a ring; `GUARD_ON_LAST` without)); clear: the read resets it, so a probe's every resetting
 * read is the interval since its last (a read without, a retry's or another tool's, leaves it for the next) */
uint32_t eng_guard_run_max(int clear)
{
    const uint32_t m = guard_run_max;
    if (clear)
        guard_run_max = 0;
    return m;
}
/* the cap the ladder's last level is: the only level that touches the voices. And the ladder's own bookkeeping: while it
 * is up, every place it shed is told a block has begun, so what it did is what it did THIS block (efx_slot_dry) */
static void guard_apply(void)
{
    uint8_t cap = guard_shed == 3 ? GUARD_VOICES : NVOICE;
    if (guard_shed) {
        int t, w;
        for (t = 0; t < NTRK; t++)
            for (w = 0; w < 2; w++)
                efx_slot_forget(synth_slot(SY, t, w));
    }
    if (cap == guard_applied)
        return;
    guard_applied = cap;
    eng_voices_max = cap;
    synth_limit(SY, eng_voices_max);
}
/* the session's one shed line, the first time a level is entered: the level, the tracks held dry, and the last trip's
 * numbers (the page shows the level and the trips; the mask and the diagnostics are the log's). Built by hand, as
 * app.c's splash line is: the device's libc has no printf */
static char *shed_dec(uint32_t v, char *p)
{
    char t[10];
    int n = 0;
    do
        t[n++] = (char)('0' + v % 10u);
    while ((v /= 10u) != 0u);
    while (n)
        *p++ = t[--n];
    *p = 0;
    return p;
}
static char *shed_cat(const char *s, char *p)
{
    while (*s)
        *p++ = *s++;
    *p = 0;
    return p;
}
static void shed_log_line(void)                   /* (the event's own numbers, captured at the trip: shed_ev) */
{
    char b[40], *p = b;
    p = shed_cat("shed ", p);
    p = shed_dec(shed_ev.lv, p);
    p = shed_cat(" m ", p);
    p = shed_dec(shed_ev.mask, p);                /* (a bit a track: eight of them, three digits) */
    p = shed_cat(" l ", p);
    p = shed_dec(shed_ev.load, p);
    p = shed_cat(" a ", p);
    p = shed_dec(shed_ev.avg, p);
    p = shed_cat(" r ", p);
    shed_dec(shed_ev.run, p);
    plat_log(b);
}
static void guard_log(void)
{
    if (!shed_ev.lv)                              /* (no event: nothing is owed) */
        return;
    shed_said = 1;                                /* (before the print: the interrupt latches no more once it is set) */
    shed_log_line();
    shed_ev.lv = 0;                               /* (the latch, empty again: the line is the session's one) */
}

/* ------------------------------------------------------- command queue --- */
/* uint32 commands, two producers (the main loop, and the keys' 1 kHz tick, ui/keys_tick.c app_tick, which may come in between:
 * cq_put takes them one at a time under plat_lock) / one consumer (the audio ISR): type:4 | a:8 | b:8 | c:12 (C_PARAM:
 * b the parameter's low eight bits, c its value and, at bit 8, its ninth: synth.h NTP) */
enum { C_PARAM, C_ALL, C_KEY, C_KEYS_OFF, C_PUNCH, C_BRAIN_KEY, C_MASTER, C_FX, C_PANIC,
       C_METRO, C_TEMPO, C_GROOVE, C_SCENE, C_NOP };     /* at most sixteen: the type is four bits */
#define CQ 512u
static uint32_t cq[CQ];
static volatile uint32_t cq_w, cq_r;

static __attribute__((noinline)) void cq_put(uint32_t type, uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t f = plat_lock();
    uint32_t w = cq_w;
    if (w - cq_r < CQ) {              /* (full: dropped, a knob flood; the project still has the value) */
        cq[w % CQ] = (type << 28) | ((a & 0xFFu) << 20) | ((b & 0xFFu) << 12) | (c & 0xFFFu);
        __asm__ volatile("" ::: "memory");
        cq_w = w + 1;
    }
    plat_unlock(f);
}

/* the FX settings travel beside the queue (too many bytes for one word): the main loop writes them,
 * posts C_FX, and the interrupt reads them whole at the next block. A knob caught between two writes
 * lasts one block. `ef` and `mode` are the catalog's id and the reverb's mode -- the project's two bytes as the page
 * wrote them, not fx.h's pick: nothing on this side converts them back over the store (the review, round 1) */
static struct { uint8_t ef, mode, knob[4], hp, lp, width, x2, x3, x4; } fx_req[2];

/* the knob's value into the contiguous array the synth and the sequencer read (one byte: safe beside
 * the interrupt), then the command, for what needs doing with it (a kind change, a unit told) */
void engine_set(int trk, int param, int val)
{
    if (trk < 0 || trk >= NALLTRK || param < 0 || param >= NTP)
        return;
    if (val < 0)
        val = 0;
    if (val > 255)
        val = 255;
    ppar[trk][param] = (uint8_t)val;
    cq_put(C_PARAM, (uint32_t)trk, (uint32_t)param & 0xFFu, (uint32_t)val | ((uint32_t)param >> 8) << 8);
}
void engine_set_all(int trk)
{
    int k;
    if (trk < 0 || trk >= NALLTRK)
        return;
    for (k = 0; k < NTP; k++)
        ppar[trk][k] = proj.trk[trk].par[k];
    cq_put(C_ALL, (uint32_t)trk, 0, 0);
}
void engine_key(int trk, int note, int on, int vel)
{
    cq_put(C_KEY, (uint32_t)trk, (uint32_t)note, (uint32_t)((on ? 0x80u : 0u) | ((uint32_t)vel & 0x7Fu)));
}
void engine_keys_off(int trk) { cq_put(C_KEYS_OFF, (uint32_t)trk, 0, 0); }
void engine_punch(int fx, int on, int target_trk)
{
    cq_put(C_PUNCH, (uint32_t)fx, (uint32_t)(on != 0), (uint32_t)(target_trk < 0 ? 0xFF : target_trk));
}
void engine_brain_key(int note, int on) { cq_put(C_BRAIN_KEY, (uint32_t)note, (uint32_t)(on != 0), 0); }
void engine_master(int p, int val)
{
    if (p >= 0 && p < NMS)
        cq_put(C_MASTER, (uint32_t)p, 0, (uint32_t)val);
}
void engine_master_all(void)                               /* (ours, S29: engine.h) */
{
    for (int p = 0; p < NMS; p++)
        cq_put(C_MASTER, (uint32_t)p, 1, (uint32_t)proj.master[p]);
}
void engine_fx(int slot, int ef, int mode, const uint8_t knob[4], int hp, int lp, int width, int x2, int x3, int x4)
{
    int k;
    if (slot < 0 || slot > 1)
        return;
    fx_req[slot].ef = (uint8_t)ef;
    fx_req[slot].mode = (uint8_t)mode;
    for (k = 0; k < 4; k++)
        fx_req[slot].knob[k] = knob[k];
    fx_req[slot].hp = (uint8_t)hp;
    fx_req[slot].lp = (uint8_t)lp;
    fx_req[slot].width = (uint8_t)width;
    fx_req[slot].x2 = (uint8_t)x2;
    fx_req[slot].x3 = (uint8_t)x3;
    fx_req[slot].x4 = (uint8_t)x4;
    cq_put(C_FX, (uint32_t)slot, 0, 0);
}
void engine_panic(void) { cq_put(C_PANIC, 0, 0, 0); }
volatile uint8_t eng_amix[NTRK];                  /* (engine.h; bytes and halfwords: written whole by the UI, read by the render) */
volatile uint16_t eng_akeys[NTRK];
void engine_amix(int trk, int st, int keys)
{
    if (trk < 0 || trk >= NTRK)
        return;
    eng_amix[trk] = (uint8_t)st;
    eng_akeys[trk] = (uint16_t)(keys & (int)DL_KEYS_ALL);
}
void engine_metronome(int mode) { cq_put(C_METRO, (uint32_t)mode, 0, 0); }
void engine_tempo(int bpm_x10)                  /* 400..3000 fits the command's twelve-bit value */
{
    if (bpm_x10 < 400)
        bpm_x10 = 400;
    if (bpm_x10 > 3000)
        bpm_x10 = 3000;
    cq_put(C_TEMPO, 0, 0, (uint32_t)bpm_x10);
}
void engine_groove(int type)
{
    if (type >= 0 && type < NGROOVE)
        cq_put(C_GROOVE, (uint32_t)type, 0, 0);
}
void engine_scene(int scene, int when)
{
    if (scene >= 0 && scene < NSCENE)
        cq_put(C_SCENE, (uint32_t)scene, (uint32_t)when, 0);
}
void engine_song_start(int slot)                /* the song from a slot: one request, so no bar line can advance it */
{
    seq_song_start(&seq, slot);
}
void engine_transport(int what)                 /* the sequencer's flags: written from any context */
{
    switch (what) {
    case 0: seq_stop(&seq); break;
    case 1: seq_start(&seq, 0); break;
    case 2: seq_continue(&seq); break;
    default: seq_start(&seq, 1); break;
    }
}

/* --------------------------------------------------------------- mixing --- */
/* a gain that glides to its target (one pole, ~10 ms) instead of stepping each block, which zippered
 * on quick turns of a level or pan (X0X). cur < 0: never used, takes the target at once (no fade-in
 * at boot); settled, cur IS the target, so the product is the unsmoothed one exactly */
typedef struct { float cur, tgt; } glide_t;
#define GLIDE_A 0.0022651f                                /* 1 - exp(-1 / (10 ms * 44.1 kHz)) */
static void glide_set(glide_t *g, float t)
{
    g->tgt = t;
    if (g->cur < 0.0f)
        g->cur = t;
}
__attribute__((noinline)) static void add_glide(float *dst, const float *src, glide_t *g, uint32_t n)
{
    uint32_t i;
    float c = g->cur, t = g->tgt;
    if (c == t) {
        if (c != 0.0f)
            for (i = 0; i < n; i++)
                dst[i] += src[i] * c;
        return;
    }
    for (i = 0; i < n; i++) {
        c += (t - c) * GLIDE_A;
        dst[i] += src[i] * c;
    }
    if (fm_fabsf(t - c) < 1e-5f)
        c = t;
    g->cur = c;
}
/* the same four, one pass (spec 4.7 item 6, step 7 Task 16): a kit's level and pan into its pair and its level into
 * both sends. Only the steady block is fused -- every glide at rest and all four adding -- where each cell is the four
 * add_glide calls' one multiply and add in the same order, so both buffers hold what the four left, bit for bit
 * (tests/host/engine_slot_test.c, drum_glide4). Every other state makes the parent's four calls, in their order: a
 * glide moving, or one resting at 0 (its call adds nothing, an infinity times 0 being a NaN). The send's glide is then
 * advanced twice, once for dsn1 and again for dsn2 from where the first left it, its snap within 1e-5 included, as
 * today. So the pass is never slower than the four calls, and a moving glide's per-cell tests are not paid: a kit with
 * a lock moving its level, pan or sends glides ~85-90 % of the time, and the moving loop cost about twice the four
 * calls a sample (76 against 40). In the flash: RAM only at docs/performance.md's rate */
__attribute__((noinline)) static void add_glide4(float *pl, float *pr, float *s1, float *s2, const float *l,
                                                const float *r, const float *a, const float *b, glide_t *gl,
                                                glide_t *gr, glide_t *gs, uint32_t n)
{
    uint32_t i;
    const float cl = gl->cur, cr = gr->cur, cs = gs->cur;
    if (cl == gl->tgt && cr == gr->tgt && cs == gs->tgt && cl != 0.0f && cr != 0.0f && cs != 0.0f) {
        for (i = 0; i < n; i++) {                /* (the four calls' steady loops: dst[i] += src[i] * c) */
            pl[i] += l[i] * cl;
            pr[i] += r[i] * cr;
            s1[i] += a[i] * cs;
            s2[i] += b[i] * cs;
        }
        return;
    }
    add_glide(pl, l, gl, n);
    add_glide(pr, r, gr, n);
    add_glide(s1, a, gs, n);
    add_glide(s2, b, gs, n);
}
/* an engine stage names the core it runs on (step 6's review hand-off, step 7 Task 10): by construction -- core2_job
 * passes 1, render_sub 0 -- and on the host checked, so a stage moved between the cores without its number moving too
 * fails the run rather than writing the other core's sinks and flag. ENG_CORE(c, stage) is the core argument itself of
 * each synth_take_voice, synth_render_trk and synth_bus_out call here (tools/lint_eng_core.py holds every call to it):
 * the check reads the very core the stage is handed, and yields it -- on the device just c, the same constant.
 * ENG_ON_CORE(c, stage), a statement: at the heads of ret_into and add_glide_q, on their own core parameter (they hold
 * the engine's fq_rng_end(&q, core) sites; fq_edge_log's, core 0 at boot, is a literal), and right before each
 * synth_join_* (core 0 by contract: no core argument). On the host either aborts naming the stage when c is not
 * plat_host_core() (app/host.c: 1 while the second core's job runs) and no replay is open (eng_host_replay:
 * render_sub's fault path renders the failed second core's takes with its index on the first core, by design).
 * Nothing on the device, nor in the browser's build */
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
static uint8_t eng_host_replay;                           /* (render_sub's fault path: the replay open) */
uint8_t eng_host_wrong_core;                              /* (host.c LOOM_WRONG_CORE=1: core2_job calls ret_into for core 0
                                                           * once -- ENG_ON_CORE's own test) */
uint8_t eng_host_wrong_sink;                              /* (host.c LOOM_WRONG_SINK=1: core2_job hands one posting take
                                                           * SK_MEL -- synth_bus_out's registry check's own test) */
uint8_t eng_host_kit_twice;                               /* (host.c LOOM_KIT_TWICE=1: core2_job renders one shared-kit
                                                           * voice again through render_kit_item -- the kits' masks') */
static int eng_core(int c, const char *stage, const char *fn, int line)
{
    const int on = plat_host_core();
    if (c != on && !eng_host_replay) {
        fprintf(stderr, "engine: %s (%s, engine.c:%d) names core %d, runs on core %d\n", stage, fn, line, c, on);
        abort();
    }
    return c;
}
#define ENG_CORE(c, stage) eng_core((c), (stage), __func__, __LINE__)
#define ENG_ON_CORE(c, stage) ((void)eng_core((c), (stage), __func__, __LINE__))
#else
#define ENG_CORE(c, stage) (c)
#define ENG_ON_CORE(c, stage) ((void)0)
#endif
/* the same into a group's integer pair (fixq.h, FQ_GRP; spec 1.4): each sample's contribution src * gain * 2^FQ_GRP
 * (the 2^q exact) through fq_put, its range flagged on core's flag once a call. The returns into a core's own pair
 * (ret_into). In the flash, as the join (grp_settle): RAM only at docs/performance.md's rate (data-centric render Task 19) */
__attribute__((noinline)) static void add_glide_q(float *dst, const float *src, glide_t *g, uint32_t n, int core)
{
    uint32_t i;
    float c = g->cur, t = g->tgt;
    fq_rng_t q = {0, 0};
    ENG_ON_CORE(core, "add_glide_q");
    if (c == t) {
        if (c != 0.0f) {
            const float ck = c * FQ_ONE(FQ_GRP);
            for (; n >= 4u; n -= 4u, dst += 4, src += 4) {   /* (four a turn: a taken branch costs the FM-1 about 7
                                                          * cycles, nearly a sample's work here) */
                fq_put(&dst[0], src[0] * ck, &q);
                fq_put(&dst[1], src[1] * ck, &q);
                fq_put(&dst[2], src[2] * ck, &q);
                fq_put(&dst[3], src[3] * ck, &q);
            }
            for (; n; n--)
                fq_put(dst++, *src++ * ck, &q);
            fq_rng_end(&q, core);
            FQ_PEAK(FQK_RET_GRP, fq_rng_peak(&q, FQ_GRP));
        }
        return;
    }
    for (i = 0; i < n; i++) {
        c += (t - c) * GLIDE_A;
        fq_put(&dst[i], src[i] * c * FQ_ONE(FQ_GRP), &q);
    }
    fq_rng_end(&q, core);
    FQ_PEAK(FQK_RET_GRP, fq_rng_peak(&q, FQ_GRP));
    if (fm_fabsf(t - c) < 1e-5f)
        c = t;
    g->cur = c;
}
/* a balance law: centre is full level on both sides, turning toward a side fades the other out along
 * a quarter cosine; the near side stays at 1 */
static void pan_gains(int pan, float *gl, float *gr)
{
    const float x = tp_pan_pos((float)(pan < 0 ? 0 : pan > 127 ? 127 : pan) - 64.0f);   /* -1 .. 1 */
    const float far = fm_maxf(qm_cos_turns(fm_fabsf(x) * 0.25f), 0.0f);
    *gl = x > 0.0f ? far : 1.0f;
    *gr = x < 0.0f ? far : 1.0f;
}
enum { GL_L, GL_R, GL_SEND, GL_N };
static glide_t trk_glide[NTRK][GL_N];             /* the drum tracks' level and pan (the synth has its own) */
static glide_t ret_glide[2][2];                   /* the FX returns */

static float trk_peak[NALLTRK];
/* a peak kept as its float's bits: of two floats not below 0 the larger has the larger bits, so a sample is an integer
 * and and a max. (A NaN is above them all, where a float compare passed it over: the block is silenced then anyway) */
static inline __attribute__((always_inline)) int32_t peak_bits(int32_t p, float x)
{
    int32_t b;
    __builtin_memcpy(&b, &x, 4);
    b &= 0x7FFFFFFF;
    return b > p ? b : p;
}
/* a meter after its fader (as the synth's): the louder side's peak times its gain. Two samples a turn. Returns whether
 * the pair holds a sound, before the gains (0: nothing but zeros) */
__attribute__((noinline)) static int meter(int p, const float *l, const float *r, float gl, float gr, uint32_t n)
{
    int32_t il = 0, ir = 0;
    float pl, pr;
    for (; n >= 2u; n -= 2u, l += 2, r += 2) {
        il = peak_bits(il, l[0]);
        il = peak_bits(il, l[1]);
        ir = peak_bits(ir, r[0]);
        ir = peak_bits(ir, r[1]);
    }
    if (n) {
        il = peak_bits(il, l[0]);
        ir = peak_bits(ir, r[0]);
    }
    __builtin_memcpy(&pl, &il, 4);
    __builtin_memcpy(&pr, &ir, 4);
    pl = fm_maxf(pl * gl, pr * gr);
    if (pl > trk_peak[p])
        trk_peak[p] = pl;
    return (il | ir) != 0;
}

/* ------------------------------------------------------------- params --- */
volatile uint8_t eng_kit_silent;
static void dl_filter_update(int t);
static void dl_rehome(void)                                /* a freed unit to the first kit track without one; the
                                                            * silent ones for the UI (3 kits at most, the Engine page) */
{
    uint8_t m = 0;
    for (int t = 0; t < NTRK; t++)
        if (epar[t][TP_ENGINE] == EG_DRUMLINE && !eng_drum[t]) {
            if (dl_take(t)) {
                eng_drum[t] = 1;
                drumline_init(DL(t), epar[t]);
                dl_filter_update(t);
            } else
                m |= (uint8_t)(1u << t);
        }
    eng_kit_silent = m;
}
/* a drum track's Filter page into its drumline (engine.h: the dynamic filter's four values, forced on
 * with a raised low cut while the punch filter is on it) */
static void dl_filter_update(int t)
{
    const uint8_t *p = epar[t];
    int type = p[TP_FTYPE], locut = p[TP_CUT], comp = p[TP_RES], drive = p[TP_FENV], hicut = p[TP_KTRK];
    if (!eng_drum[t])
        return;
    if (dl_punch_hp[t]) {
        if (type != FT_DYNAMIC) {                           /* neutral: only the low cut acts */
            comp = 0;
            drive = 0;
            hicut = 127;
            locut = 0;
        }
        type = FT_DYNAMIC;
        if (locut < PUNCH_HP)
            locut = PUNCH_HP;
    }
    drumline_filter(DL(t), type, locut, comp, drive, hicut);
}
static int is_filter_param(int param)
{
    return param == TP_FTYPE || param == TP_CUT || param == TP_RES || param == TP_FENV || param == TP_KTRK;
}
/* a lock or a knob reaching a unit that reads epar (the drumline reads it live; the FX are told) */
static uint8_t fx_c2;                                      /* the effects' job runs on the second core (from the
                                                            * block's start, after sends_update, to fx_done) */
static uint8_t fx_dirty;                                   /* the sends whose settings changed: sends_update's */
static void aux_changed(int trk, int param)
{
    /* (a send's effect, its knobs, its width and its filter: everything its slot takes. The settings go in with the
     * next block's tempo and before its claims -- sends_update -- whichever core runs the effects' job: a change
     * reaches its effect at the same block on one core and on two) */
    if ((trk == AUX_FX1 || trk == AUX_FX2) &&
        (param == TP_ENGINE || param == TP_FXMODE || (param >= TP_E1 && param <= TP_E4) ||
         param == TP_FX_WIDTH || param == TP_I2X2 || param == TP_I2X3 || param == TP_I2X4 || param == TP_FENV ||
         param == TP_CUT))
        fx_dirty |= (uint8_t)(1u << (trk - AUX_FX1));
    lift_due |= (uint8_t)(trk == AUX_FX1 && param == TP_SEND2);
}
static void midi_knob_cc(int trk, int param, int val);
static void midi_cc_forget(int trk);
/* the track's committed kind is now drum (ISR: C_PARAM, C_ALL): if it changed, what its keys hold is let go and its take's
 * held notes end (seq_key_kind), and the notes held as a kit's keys are forgotten -- their releases then map by the new
 * kind and find nothing held. The change is the engine's own, never guessed from an incoming note: a first MIDI note
 * must not release a key held on the panel */
static void midi_kind(int trk, int drum)
{
    if (drum == midi_kit[trk])
        return;
    midi_kit[trk] = (uint8_t)drum;
    kit_held[trk] = 0;
    seq_key_kind(&seq, trk);
}
static void apply_param(int trk, int param, int val)       /* ISR: C_PARAM */
{
    int locked = (lock_on[trk][param >> 3] >> (param & 7)) & 1;
    seq_mod_hand(&seq, trk, param);                         /* (a MOD lane on it lets go: the hand's now) */
    if (!locked)
        epar[trk][param] = (uint8_t)val;
    if (trk < NTRK && epar[trk][TP_ENGINE] == EG_MIDI && synth_lock_value(SY, trk, param) < 0)
        midi_knob_cc(trk, param, val);                      /* (a MIDI track's knob: its CC, unless a lock holds it) */
    if (trk < NTRK && (param == TP_ENGINE || (epar[trk][TP_ENGINE] == EG_MIDI && midi_cc_of(param) >= 0)))
        midi_cc_forget(trk);                                /* (a new engine, a knob's new CC: its next move goes out) */
    if (trk < NTRK && param == TP_ENGINE) {
        int drum = val == EG_DRUMLINE;
        midi_kind(trk, drum);                               /* (val is the committed byte: C_PARAM) */
        if (drum != eng_drum[trk]) {                        /* the track changes kind: silence, then a fresh unit */
            synth_all_off(SY, trk);
            if (eng_drum[trk])
                drumline_choke(DL(trk));
            dl_drop(trk);
            eng_drum[trk] = (uint8_t)(drum && dl_take(trk));
            if (eng_drum[trk]) {
                drumline_init(DL(trk), epar[trk]);
                dl_filter_update(trk);
            }
        }
        dl_rehome();        /* (however the engine changed: a silent kit that becomes a synth leaves the mask) */
    } else if (trk < NTRK && eng_drum[trk] && is_filter_param(param) && !locked) {
        dl_filter_update(trk);
    } else if (trk == AUX_BRAIN && param == TP_E4) {
        seq.brain_link = (uint8_t)(val > NTRK ? NTRK : val);   /* the linked track 1..8, 0 none */
    } else if (trk >= NTRK && !locked) {
        aux_changed(trk, param);
    }
}
static void apply_all(int trk)                             /* ISR: C_ALL (a load, a preset) */
{
    int p;
    for (p = 0; p < NTP; p++)
        lock_on[trk][p >> 3] = 0;                          /* fresh values: no lock survives */
    for (p = 0; p < NTP; p++)
        epar[trk][p] = ppar[trk][p];
    if (trk == AUX_FX1)                                    /* (every array of a project's: a load; the pool starts over
                                                            * so the sends claim first, efx.h efx_place's order) */
        efx_pool_reset();
    if (trk < NTRK)
        midi_cc_forget(trk);
    if (trk < NTRK) {
        int drum = ppar[trk][TP_ENGINE] == EG_DRUMLINE;
        midi_kind(trk, drum);                              /* (a load: the kind's keys go as at a knob's change) */
        synth_all_off(SY, trk);
        if (eng_drum[trk])
            drumline_choke(DL(trk));
        dl_drop(trk);
        eng_drum[trk] = (uint8_t)(drum && dl_take(trk));
        if (eng_drum[trk]) {
            drumline_init(DL(trk), epar[trk]);
            dl_filter_update(trk);
        }
        dl_rehome();
    } else {
        if (trk == AUX_BRAIN)
            seq.brain_link = (uint8_t)(epar[trk][TP_E4] > NTRK ? NTRK : epar[trk][TP_E4]);
        aux_changed(trk, TP_E1);
    }
}

/* ------------------------------------------------------- sequencer sink --- */
/* every writer of the master -- a PUMP key, a MOD master value -- by one rule (spec 1.2, the master's events): directly
 * while no master is pending, queued while the second core runs it on a stretch (engine_render: beside the sequencer's
 * next call), one entry a write in event order, which mst_finish drains before anything else reads the master. On one
 * core nothing is pending, so every write is direct; on two, the same writes land in the same order before the next
 * stretch's render_sub. Full, the writer waits for the master (mst_finish), then writes directly */
static uint8_t mst_pend;
#ifdef PLAT_HOST
static int16_t host_mst_live[NMS] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
                                     -1, -1, -1, -1, -1};   /* (host.c expect mlive: a MOD lane's master value, -1 none) */
_Static_assert(NMS == 25, "host_mst_live: a -1 each");
#endif
enum { MQ_KEY, MQ_VAL };
static struct { uint8_t kind, a, b, c; } mq[32];          /* MQ_KEY: src, vel, kit; MQ_VAL: param, value */
static uint8_t mq_n;
static void mst_finish(void);
static void mst_put(int kind, int a, int b, int c)
{
    mq[mq_n].kind = (uint8_t)kind;
    mq[mq_n].a = (uint8_t)a;
    mq[mq_n].b = (uint8_t)b;
    mq[mq_n].c = (uint8_t)c;
    mq_n++;
}
static void mst_write_key(int src, int vel, int kit)
{
    if (mst_pend) {
        if (mq_n < sizeof mq / sizeof mq[0]) {
            mst_put(MQ_KEY, src, vel, kit);
            return;
        }
        mst_finish();                                     /* (full: wait for it, then directly) */
    }
    master_key(MST, src, vel, kit);
}
static void mst_write_val(int param, int v)
{
    if (mst_pend) {
        if (mq_n < sizeof mq / sizeof mq[0]) {
            mst_put(MQ_VAL, param, v, 0);
            return;
        }
        mst_finish();                                     /* (full: wait for it, then directly) */
    }
    master_set(MST, param, v);
    lift_due = 1;
    if (mst_slot_par(param))                              /* (Master FX's numbers: its slot's, as C_MASTER's) */
        mst_slot_set();
}
/* the master's PUMP keys: a kit's kick (its first key, or a key on the kick model) keys "kick" and its own track's
 * (T1.., a kit's: its kicks, not its hats), any note of a melodic track that track's; the master takes the one it
 * follows (fx.h PB_*). Also from a muted track's steps (s_ghost) */
static void pump_drum(int trk, int sound, int vel)
{
    if (sound == 0 || epar[trk][TP_DRUM(sound, DP_MODEL)] == DM_KICK) {
        mst_write_key(PB_KICK, vel, 1);
        mst_write_key(PB_T1 + trk, vel, 1);
        synth_duck_trigger(SY, DUCK_KICK);             /* the tracks' pump LFOs on "kicks" (#53) */
    }
}
#ifdef PLAT_HOST
static uint32_t host_drum_hits, host_note_ons;
#endif
static float mm_t[NTRK];                                 /* a MIDI track: seconds since its last note (its LFO's fade: midi_mods) */
static void s_note_on(void *x, int trk, int note, int vel, int glide_ms, uint32_t tag)
{
    (void)x;
    PROF_T(pn);
    if (trk < 0 || trk >= NTRK || eng_drum[trk])
        return;
    if (epar[trk][TP_ENGINE] == EG_MIDI)
        mm_t[trk] = 0.0f;                              /* (its LFO's fade starts again: midi_mods) */
    DSP_FAR(synth_note_on)(SY, trk, note, vel, glide_ms, tag);   /* (in RAM: tools/size_fns.py RAM_SETS) */
#ifdef PLAT_HOST
    host_note_ons++;                                   /* (the host's load model: a note's set-up) */
#endif
    mst_write_key(PB_T1 + trk, vel, 0);
    PROF_ADD(PR_NOTE, pn);
}
volatile uint8_t eng_ghost[NTRK];
static void s_ghost(void *x, int trk, int sound, int vel)   /* a muted track's step: it keys the pump, silently */
{
    (void)x;
    if (trk < 0 || trk >= NTRK)
        return;
    if ((uint8_t)vel > eng_ghost[trk])             /* (Mix: a muted track's meter shows it in grey) */
        eng_ghost[trk] = (uint8_t)vel;
    if (eng_drum[trk] && sound >= 0 && sound < NDRUM)
        pump_drum(trk, sound, vel);
    else if (!eng_drum[trk])
        mst_write_key(PB_T1 + trk, vel, 0);
}
static void s_note_off(void *x, int trk, uint32_t tag)
{
    (void)x;
    PROF_T(pn);
    if (trk >= 0 && trk < NTRK && !eng_drum[trk])
        synth_note_off(SY, trk, tag);
    PROF_ADD(PR_NOTE, pn);
}
static int glfo_kit_semis(int trk, int sound);
static void s_drum(void *x, int trk, int sound, int vel, int pitch_semi, int short_gate, int long_tail)
{
    (void)x;
    PROF_T(pn);
    if (trk < 0 || trk >= NTRK || !eng_drum[trk] || sound < 0 || sound >= NDRUM)
        return;
    drumline_hit(DL(trk), sound, vel, pitch_semi + glfo_kit_semis(trk, sound), short_gate, long_tail || perf_tail[trk]);
#ifdef PLAT_HOST
    host_drum_hits++;                                  /* (the host's load model: a hit's own cost) */
#endif
    synth_duck_trigger(SY, trk);                       /* duck LFOs listening to this track drop */
    pump_drum(trk, sound, vel);
    if (trk == eng_hit_trk) {                          /* (the pad's flash: its level and its moment, which the page
                                                        * eases out by its age: pages/drawn.c pad_lvl) */
        eng_drum_hit[sound] = (uint8_t)(vel >= 127 ? 255 : vel * 2);
        eng_drum_hit_ms[sound] = plat_ms();
    }
    PROF_ADD(PR_NOTE, pn);
}
static void s_drum_off(void *x, int trk, int sound)    /* the key or the step ends: gated and loop modes stop */
{
    (void)x;
    if (trk < 0 || trk >= NTRK || !eng_drum[trk] || sound < 0 || sound >= NDRUM)
        return;
    drumline_release(DL(trk), sound);
}
static void s_pan(void *x, int trk, int pan)           /* the player's pan offset (the arp's stereo), -64..64 */
{
    (void)x;
    if (trk >= 0 && trk < NTRK)
        perf_pan_base[trk] = (int8_t)(pan < -64 ? -64 : pan > 64 ? 64 : pan);
}
static void s_lock(void *x, int trk, int param, int val)
{
    PROF_T(pn);
    (void)x;
    if (trk == MODT_MST) {                             /* a MOD lane on the master: its value, or the knob's again */
        if (param >= 0 && param < NMS) {
            int v = val == LOCK_NONE ? proj.master[param] : val;
#ifdef PLAT_HOST
            host_mst_live[param] = (int16_t)(val == LOCK_NONE ? -1 : val);
#endif
            mst_write_val(param, v);                   /* (the second core has the master: queued, in order) */
        }
        PROF_ADD(PR_NOTE, pn);
        return;
    }
    if (trk < 0 || trk >= NALLTRK || param < 0 || param >= NTP)
        return;
    if (trk < NTRK && !eng_drum[trk]) {
        synth_lock(SY, trk, param, val);               /* the synth reads the project's par: it overlays itself */
        if (epar[trk][TP_ENGINE] == EG_MIDI)           /* a MIDI track's knob: the lock's value out, or its own again */
            midi_knob_cc(trk, param, val == LOCK_NONE ? epar[trk][param] : val);
        PROF_ADD(PR_NOTE, pn);
        return;
    }
    if (val == LOCK_NONE) {
        lock_on[trk][param >> 3] &= (uint8_t)~(1u << (param & 7));
        epar[trk][param] = ppar[trk][param];
    } else {
        lock_on[trk][param >> 3] |= (uint8_t)(1u << (param & 7));
        epar[trk][param] = (uint8_t)val;
    }
    if (trk >= NTRK)
        aux_changed(trk, param);
    else if (is_filter_param(param))
        dl_filter_update(trk);
    PROF_ADD(PR_NOTE, pn);
}
/* a parameter's value as a lock (a p-lock, a motion recording) holds it now, -1 when none does: the knobs' dot
 * (main loop: a byte read beside the interrupt's write) */
int engine_live(int trk, int param)
{
    if (trk < 0 || trk >= NALLTRK || param < 0 || param >= NTP)
        return -1;
    if (trk < NTRK && seq_pl_live(&seq, trk, param) >= 0)   /* (a player's setting: the sequencer's, seq.c s_pp) */
        return seq_pl_live(&seq, trk, param);
    if (trk < NTRK && !eng_drum[trk])
        return synth_lock_value(SY, trk, param);
    return lock_on[trk][param >> 3] >> (param & 7) & 1u ? epar[trk][param] : -1;
}
static void s_bend(void *x, int trk, int cents)
{
    (void)x;
    if (trk >= 0 && trk < NTRK)
        bend_c[trk] = (int16_t)cents;
}
/* the live FX state: per track, its group's mask (drum tracks the drum FX, the rest the melodic) into
 * the track's performance state. Both masks arrive as bits PX_*
 * (the sequencer shifts the melodic octave down; eng_punch_mel is the same). Here: mute, wobble (drums: the high-pass and a wobble on what is long;
 * melodic: a short vibrato), pan (the pan LFO), ring (the drums' tails). Stutter, repeat, echo, the fills,
 * octave and the note lengths are the sequencer's own. */
static uint32_t punch_d, punch_m;
static void s_punch(void *x, uint32_t drum_mask, uint32_t mel_mask)
{
    (void)x;
    punch_d = drum_mask;
    punch_m = mel_mask;
    eng_punch_drum = drum_mask;
    eng_punch_mel = mel_mask;
}
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
static void host_midi_out(uint32_t pkt);                  /* (host.c: the simulator's log of it not counted as work) */
#define ENG_MIDI_OUT host_midi_out
#else
static void eng_midi_out(uint32_t pkt) { plat_midi_send(pkt, TO_USB | TO_BLE); }   /* USB and Bluetooth */
#define ENG_MIDI_OUT eng_midi_out
#endif
/* a MIDI track's knob (synth.h EG_MIDI) moved: its CC on the track's channel, if not the value it sent last */
static uint16_t mm_on[NTRK];                             /* what an LFO moves on a MIDI track (midi_mods): its knobs
                                                          * (bits 0..7), the bend (MM_BEND), CC 7 (MM_VOL), CC 10 (MM_PAN) */
static uint8_t midi_cc_sent[NTRK][8];                    /* the value each knob sent last, 0x80 + : none yet */
static void midi_knob_cc(int trk, int param, int val)
{
    int k = midi_knob(param);
    if (k < 0 || (mm_on[trk] >> k & 1))           /* (an LFO on it: midi_mods sends the knob's value and the LFO's) */
        return;
    if (midi_cc_sent[trk][k] == (uint8_t)(val > 127 ? 127 : val))
        return;
    midi_cc_sent[trk][k] = (uint8_t)(val > 127 ? 127 : val);
    ENG_MIDI_OUT(0x0Bu | (uint32_t)(0xB0 | tp_midi_ch(epar[trk], trk)) << 8 | (uint32_t)(epar[trk][midi_cc_par(k)] % NMIDI_CC) << 16 |
                 (uint32_t)midi_cc_sent[trk][k] << 24);
}
static void midi_cc_forget(int trk)                      /* (a load, an engine change: the next move always goes out) */
{
    for (int k = 0; k < 8; k++)
        midi_cc_sent[trk][k] = 0xFF;
}
/* the LFOs on a MIDI track (upstream f8bdcca4, #83), sent once every 256 frames at most (~6 ms), only what moved: its
 * own LFO (a wave or a drift on a knob or the bend; a wobble's vibrato on the bend and its volume on CC 7; the pump on
 * CC 7) and the shared LFO when it moves the track (cutoff and resonance: knobs 1 and 2; the sends: knobs 7 and 8;
 * pitch: the bend; pan: CC 10; volume: CC 7). A knob's value is its own or a lock's, plus the offsets; CC 7 is the
 * track's VOLUME times the gains; CC 10 its pan. The bend assumes the synth's range is the track's BEND. When an LFO
 * lets go, the plain value goes out once. Called once a block from engine_render, on the same path as the sequencer's
 * MIDI out (s_midi) and a knob's CC (midi_knob_cc, from drain) */
enum { MM_BEND = 1 << 8, MM_VOL = 1 << 9, MM_PAN = 1 << 10 };
static int16_t mm_bend[NTRK];
static uint8_t mm_cc7[NTRK], mm_cc10[NTRK];
static void mm_send(int trk, int st, int d1, int d2)
{
    const int ch = tp_midi_ch(epar[trk], trk);
    ENG_MIDI_OUT((uint32_t)(st >> 4) | (uint32_t)(st | ch) << 8 | (uint32_t)d1 << 16 | (uint32_t)d2 << 24);
}
static int mm_cc(float v)
{
    int i = (int)(v + 0.5f);
    return i < 0 ? 0 : i > 127 ? 127 : i;
}
/* a MIDI track's controllers and bend, from its LFO and (gon) the shared one: gd its destination, goff its offset, dt the
 * seconds since the last */
static __attribute__((noinline)) void midi_track_mods(int t, int gon, int gd, float goff, float dt)
{
    synth_mlfo_t m;
    float koff[8] = {0}, bend = 0.0f, gain = 1.0f, pan = 0.0f, lenv = 1.0f, range;
    int on = 0;
    mm_t[t] += dt;
    range = (float)tp_bend_semi(epar[t][TP_BEND]);
    range = 8192.0f / ((range > 0.0f ? range : 2.0f) * 100.0f);   /* (bend units a cent) */
    synth_midi_lfo(SY, t, &m);
    if (m.lf_in > 0.0f)
        lenv = fm_minf(mm_t[t] / m.lf_in, 1.0f);
    else if (m.lf_out > 0.0f)
        lenv = fm_maxf(1.0f - mm_t[t] / m.lf_out, 0.0f);
    if (m.type == LT_WAVE || m.type == LT_DRIFT) {
        int k = midi_knob(m.dest);
        if (k >= 0)
            koff[k] += m.off * lenv, on |= 1 << k;
        else if (m.dest == LD_PITCH)
            bend += m.off * lenv * (8191.0f / 127.0f), on |= MM_BEND;
    } else if (m.type == LT_WOBBLE) {
        bend += m.cents * lenv * range;
        gain = 1.0f - (1.0f - m.gain) * lenv;
        on |= MM_BEND | MM_VOL;
    } else if (m.type == LT_PUMP) {
        gain = m.gain;
        on |= MM_VOL;
    }
    if (gon) {
        static const int8_t GK[NGD] = {0, 1, -1, -1, -1, 6, 7, -1};   /* (GD_*: the knob it moves) */
        if (GK[gd] >= 0)
            koff[GK[gd]] += goff, on |= 1 << GK[gd];
        else if (gd == GD_PITCH)
            bend += goff * (1200.0f / 127.0f) * range, on |= MM_BEND;   /* (+-12 semitones at 100 %, as a kit's) */
        else if (gd == GD_PAN)
            pan += goff, on |= MM_PAN;
        else if (gd == GD_VOL)
            gain *= fm_clampf(1.0f + goff * (1.0f / 127.0f), 0.0f, 2.0f), on |= MM_VOL;
    }
    for (int k = 0; k < 8; k++)
        if ((on | mm_on[t]) >> k & 1) {
            const int p = midi_lfo_knob(k), lv = synth_lock_value(SY, t, p);
            const int v = mm_cc((float)(lv >= 0 ? lv : epar[t][p]) + koff[k]);
            if (midi_cc_sent[t][k] != v) {
                midi_cc_sent[t][k] = (uint8_t)v;
                mm_send(t, 0xB0, epar[t][midi_cc_par(k)] % NMIDI_CC, v);
            }
        }
    if ((on | mm_on[t]) & MM_BEND) {
        int b = (int)(8192.0f + bend + (bend >= 0.0f ? 0.5f : -0.5f));
        b = b < 0 ? 0 : b > 16383 ? 16383 : b;
        if (!(mm_on[t] & MM_BEND) || mm_bend[t] != b) {
            mm_bend[t] = (int16_t)b;
            mm_send(t, 0xE0, b & 127, b >> 7);
        }
    }
    if ((on | mm_on[t]) & MM_VOL) {
        const int v = mm_cc((float)epar[t][TP_VOLUME] * gain);
        if (!(mm_on[t] & MM_VOL) || mm_cc7[t] != v)
            mm_cc7[t] = (uint8_t)v, mm_send(t, 0xB0, 7, v);
    }
    if ((on | mm_on[t]) & MM_PAN) {
        const int v = mm_cc((float)epar[t][TP_PAN] + pan);
        if (!(mm_on[t] & MM_PAN) || mm_cc10[t] != v)
            mm_cc10[t] = (uint8_t)v, mm_send(t, 0xB0, 10, v);
    }
    mm_on[t] = (uint16_t)on;
}
static void midi_mods(uint32_t n)
{
    static uint32_t frames;
    const uint8_t *g = epar[AUX_BRAIN];
    const int gon = g[TP_LTYPE] != 0 && g[TP_LTYPE] <= NGS, route = (g[TP_LX] & 15) | (g[TP_LX2] & 15) << 4;
    const int gd = glfo_dest(g), gpump = g[TP_LTYPE] == 1 + GS_PUMP;
    float goff, dt;
    if ((frames += n) < 256u)
        return;
    dt = (float)frames * (1.0f / 44100.0f);
    frames = 0;
    goff = engine_glfo_now() * (gpump ? 127.0f : fm_clampf(((float)g[TP_LAMT] - 64.0f) * (127.0f / 63.0f), -127.0f, 127.0f));
    for (int t = 0; t < NTRK; t++) {
        if (eng_drum[t] || epar[t][TP_ENGINE] != EG_MIDI) {
            mm_on[t] = 0;                                /* (another engine now: nothing of ours to put back) */
            continue;
        }
        midi_track_mods(t, gon && (route >> t & 1), gd, goff, dt);
    }
}
static void s_midi(void *x, uint8_t st, uint8_t d1, uint8_t d2)
{
    uint32_t cin = st >= 0xF0 ? 0x0Fu : (uint32_t)(st >> 4);
    (void)x;
    if ((st & 0xF0) == 0x90 && d2)                   /* (a MIDI track's picture: its port lights, from this moment;
                                                      * every track on the channel) */
        for (int t = 0; t < NTRK; t++)
            if (tp_midi_ch(epar[t], t) == (st & 15))
                eng_midi_hit_ms[t] = plat_ms();
    ENG_MIDI_OUT(cin | ((uint32_t)st << 8) | ((uint32_t)d1 << 16) | ((uint32_t)d2 << 24));
}
static void s_step(void *x, int trk, int step)
{
    (void)x;
    if (trk >= 0 && trk < NSEQT)
        eng_step[trk] = (uint8_t)step;
}
static void s_scene(void *x, int scene)
{
    (void)x;
    eng_scene_now = (uint8_t)scene;
}
static void s_metro(void *x, int accent)
{
    (void)x;
    metro_left = 1800u;                                  /* 40 ms */
    metro_ph = 0.0f;
    metro_inc = (accent ? 1760.0f : 1320.0f) / 44100.0f;
    synth_duck_trigger(SY, DUCK_METRO);
    mst_write_key(PB_METRO, accent ? 127 : 100, 0);
}
/* ---------------------------------------------------------- the look-ahead --- */
/* The sequencer runs a block ahead of the sound: at the end of each block it moves through the next one, its calls
 * to the sink queued here with their frames, and the next block plays them back at those frames, its stretches cut
 * where the sequencer's were. The total is the same; a step's work lands in the block before the one that sounds it
 * (a section change: the step's work in the light block before it, the voices it starts in their own). Live while
 * stopped, on the block that starts the transport (then ahead from the next), from a Start in to its clock's next
 * tick (req_ext, ext_wait: the transport starts on that tick's block, not a block after it; a Start while playing goes
 * live at the next block), and on the block a clock in takes over in (a clock's first ticks, ext_pending with no
 * ext). On a clock in's loop it runs ahead too (LOOM 624c6806): its ticks steer the transport's clock rather than fire
 * the steps, and a tick drained at a block's start is handled a block later on the sequencer's clock, which
 * seq_ext_clock dates back by seq.ahead (ext_lead). The keys stay live: seq_keys_live at the block's start. What the
 * sequencer reads from the main loop (a knob it uses, a stop, a scene now) reaches the sound a block later. */
enum { LA_NOTE_ON, LA_NOTE_OFF, LA_DRUM, LA_LOCK, LA_BEND, LA_PUNCH, LA_MIDI, LA_STEP, LA_SCENE, LA_METRO, LA_PAN,
       LA_DRUM_OFF, LA_GHOST, LA_CUT, LA_DROP };         /* (LA_CUT: a stretch's start, with its place: la_place; LA_DROP: an
                                                           * event the keys cancelled, nothing to call: l_note_off) */
typedef struct { uint16_t at; uint8_t kind, trk; int16_t a, b; uint32_t c; } la_ev_t;
#define LA_N 192                                          /* (the demos: 37..51 a block; stress, every voice busy: 171) */
static la_ev_t la_q[LA_N] POOL;
static uint16_t la_n, la_at, la_frames;                  /* events queued; the frame the next goes at; the block's */
static uint8_t la_ok;                                     /* the queue is this block's: play it back */
static uint8_t la_enable = 1;                             /* (the host: LOOM_LOOKAHEAD=0 for the old way, to compare) */
static uint32_t la_lost, la_most;                         /* events that found the queue full (played at once);
                                                           * the most a block queued */
#ifdef PLAT_HOST
void engine_lookahead(int on) { la_enable = (uint8_t)(on != 0); }   /* (host.c: LOOM_LOOKAHEAD) */
uint32_t engine_lookahead_most(void) { return la_most; }
uint32_t engine_lookahead_lost(void) { return la_lost; }
#endif
static const seq_sink_t SINK;
static la_ev_t *la_put(int kind, int trk)
{
    la_ev_t *e;
    if (la_n >= LA_N) {
        la_lost++;
        return 0;
    }
    e = &la_q[la_n++];
    e->at = la_at;
    e->kind = (uint8_t)kind;
    e->trk = (uint8_t)trk;
    e->a = e->b = 0;
    e->c = 0;
    return e;
}
static void r_note_on(void *x, int trk, int note, int vel, int glide_ms, uint32_t tag)
{
    la_ev_t *e = la_put(LA_NOTE_ON, trk);
    if (!e) { SINK.note_on(x, trk, note, vel, glide_ms, tag); return; }
    e->a = (int16_t)(note | vel << 8);
    e->b = (int16_t)glide_ms;
    e->c = tag;
}
static void r_note_off(void *x, int trk, uint32_t tag)
{
    la_ev_t *e = la_put(LA_NOTE_OFF, trk);
    if (!e) { SINK.note_off(x, trk, tag); return; }
    e->c = tag;
}
static void r_drum(void *x, int trk, int sound, int vel, int pitch_semi, int short_gate, int long_tail)
{
    la_ev_t *e = la_put(LA_DRUM, trk);
    if (!e) { SINK.drum(x, trk, sound, vel, pitch_semi, short_gate, long_tail); return; }
    e->a = (int16_t)(sound | vel << 8);
    e->b = (int16_t)pitch_semi;
    e->c = (uint32_t)(short_gate & 0xFFFF) | (uint32_t)long_tail << 16;
}
static void r_lock(void *x, int trk, int param, int val)
{
    la_ev_t *e = la_put(LA_LOCK, trk);
    if (!e) { SINK.lock(x, trk, param, val); return; }
    e->a = (int16_t)param;
    e->b = (int16_t)val;
}
static void r_bend(void *x, int trk, int cents)
{
    la_ev_t *e = la_put(LA_BEND, trk);
    if (!e) { SINK.bend(x, trk, cents); return; }
    e->b = (int16_t)cents;
}
static void r_punch(void *x, uint32_t drum_mask, uint32_t mel_mask)
{
    la_ev_t *e = la_put(LA_PUNCH, 0);
    if (!e) { SINK.punch(x, drum_mask, mel_mask); return; }
    e->a = (int16_t)(mel_mask & 0xFFFFu);
    e->b = (int16_t)(mel_mask >> 16);
    e->c = drum_mask;
}
static void r_midi(void *x, uint8_t st, uint8_t d1, uint8_t d2)
{
    la_ev_t *e = la_put(LA_MIDI, 0);
    if (!e) { SINK.midi(x, st, d1, d2); return; }
    e->a = (int16_t)(st | d1 << 8);
    e->b = d2;
}
static void r_step(void *x, int trk, int step)
{
    la_ev_t *e = la_put(LA_STEP, trk);
    if (!e) { SINK.step(x, trk, step); return; }
    e->a = (int16_t)step;
}
static void r_scene(void *x, int scene)
{
    la_ev_t *e = la_put(LA_SCENE, 0);
    if (!e) { SINK.scene(x, scene); return; }
    e->a = (int16_t)scene;
}
static void r_metro(void *x, int accent)
{
    la_ev_t *e = la_put(LA_METRO, 0);
    if (!e) { SINK.metro(x, accent); return; }
    e->a = (int16_t)accent;
}
static void r_pan(void *x, int trk, int pan)
{
    la_ev_t *e = la_put(LA_PAN, trk);
    if (!e) { SINK.pan(x, trk, pan); return; }
    e->b = (int16_t)pan;
}
static void r_drum_off(void *x, int trk, int sound)
{
    la_ev_t *e = la_put(LA_DRUM_OFF, trk);
    if (!e) { SINK.drum_off(x, trk, sound); return; }
    e->a = (int16_t)sound;
}
static void r_ghost(void *x, int trk, int sound, int vel)
{
    la_ev_t *e = la_put(LA_GHOST, trk);
    if (!e) { SINK.ghost(x, trk, sound, vel); return; }
    e->a = (int16_t)(sound | vel << 8);
}
static const seq_sink_t REC = {
    .note_on = r_note_on, .note_off = r_note_off, .drum = r_drum, .lock = r_lock, .bend = r_bend, .punch = r_punch,
    .midi = r_midi, .step = r_step, .scene = r_scene, .metro = r_metro, .pan = r_pan, .drum_off = r_drum_off,
    .ghost = r_ghost, .ctx = 0};
/* a cut's place (the song's at the stretch's start, and its increment: seq_song_six, seq_song_inc) in the event's spare
 * words, as float bits: the place in c, the increment's low half in a and its high half in b (0 B more) */
typedef union { float f; uint32_t u; } la_bits_t;
static void la_place(la_ev_t *e)                         /* (0: the queue was full, the stretch runs on) */
{
    la_bits_t six, inc;
    if (!e)
        return;
    six.f = seq_song_six(&seq, EFX_SONG);
    inc.f = seq_song_inc(&seq);
    e->c = six.u;
    e->a = (int16_t)(uint16_t)(inc.u & 0xFFFFu);
    e->b = (int16_t)(uint16_t)(inc.u >> 16);
}
/* a queued event, now */
static __attribute__((noinline)) void la_event(const la_ev_t *e)
{
    int t = e->trk;
    switch (e->kind) {
    case LA_NOTE_ON: SINK.note_on(0, t, e->a & 0xFF, (e->a >> 8) & 0xFF, e->b, e->c); break;
    case LA_NOTE_OFF: SINK.note_off(0, t, e->c); break;
    case LA_DRUM: SINK.drum(0, t, e->a & 0xFF, (e->a >> 8) & 0xFF, e->b, (int16_t)(e->c & 0xFFFFu), (int)(e->c >> 16)); break;
    case LA_LOCK: SINK.lock(0, t, e->a, e->b); break;
    case LA_BEND: SINK.bend(0, t, e->b); break;
    case LA_PUNCH: SINK.punch(0, e->c, (uint32_t)(uint16_t)e->a | (uint32_t)(uint16_t)e->b << 16); break;
    case LA_MIDI: SINK.midi(0, (uint8_t)(e->a & 0xFF), (uint8_t)((e->a >> 8) & 0xFF), (uint8_t)e->b); break;
    case LA_STEP: SINK.step(0, t, e->a); break;
    case LA_SCENE: SINK.scene(0, e->a); break;
    case LA_METRO: SINK.metro(0, e->a); break;
    case LA_PAN: SINK.pan(0, t, e->b); break;
    case LA_DRUM_OFF: SINK.drum_off(0, t, e->a); break;
    case LA_GHOST: SINK.ghost(0, t, e->a & 0xFF, (e->a >> 8) & 0xFF); break;
    default: break;
    }
}
static void song_place(float six, float inc);
/* the queued calls at frame at, from *i on, through the sink */
static void la_play(uint32_t at, uint32_t *i)
{
    for (; *i < la_n && la_q[*i].at == at; (*i)++) {
        const la_ev_t *e = &la_q[*i];
        if (e->kind == LA_CUT) {                      /* a stretch's start, with its place */
            la_bits_t six, inc;
            six.u = e->c;
            inc.u = (uint32_t)(uint16_t)e->a | (uint32_t)(uint16_t)e->b << 16;
            song_place(six.f, inc.f);
        } else
            la_event(e);
    }
}

/* named members: the sequencer may grow its sink at the end without this changing */
static const seq_sink_t SINK = {
    .note_on = s_note_on, .note_off = s_note_off, .drum = s_drum, .lock = s_lock, .bend = s_bend, .punch = s_punch,
    .midi = s_midi, .step = s_step, .scene = s_scene, .metro = s_metro, .pan = s_pan, .drum_off = s_drum_off,
    .ghost = s_ghost, .ctx = 0};

/* The keys while the queue plays (seq_keys_live; LOOM 327d6f3c, d1eb0440, #92): a key let go ends its notes now, but the
 * sequencer, a block ahead, may already have queued the next note-on of the same note (an arp's next note). Played after
 * the off, it would hang: a note-off from the keys drops the queue's note-ons of that note not yet played, each with its
 * MIDI note-on (seq.c queues it right after, at the same frame). (Upstream marks them LA_CUT; ours is a stretch's start,
 * so LA_DROP.) */
static uint32_t la_from;                                  /* the queue's first event not yet played */
static int la_midi_on(uint32_t i, uint8_t note)           /* the queue's event i: a MIDI note-on of note, any channel */
{
    const la_ev_t *e = &la_q[i];
    return e->kind == LA_MIDI && (e->a & 0xF0) == 0x90 && ((e->a >> 8) & 0xFF) == note && e->b;
}
static void l_note_off(void *x, int trk, uint32_t tag)
{
    for (uint32_t i = la_from; i < la_n; i++)
        if (la_q[i].kind == LA_NOTE_ON && la_q[i].trk == trk && la_q[i].c == tag) {
            la_q[i].kind = LA_DROP;
            for (uint32_t j = i + 1; j < la_n && la_q[j].at == la_q[i].at && la_q[j].kind == LA_MIDI; j++)
                if (la_midi_on(j, (uint8_t)la_q[i].a)) {
                    la_q[j].kind = LA_DROP;
                    break;
                }
        }
    SINK.note_off(x, trk, tag);
}
/* a MIDI note-off from the keys with a note-on of that note still queued (a step's: l_note_off took a player's): it
 * plays after the off, as it should, but the sequencer has just cleared the note as sent, and the step's end would
 * send no off: marked as sent again (unless another track on the channel holds the mark: the note-on is its) */
static void l_midi(void *x, uint8_t st, uint8_t d1, uint8_t d2)
{
    if ((st & 0xF0u) == 0x80u || ((st & 0xF0u) == 0x90u && !d2))
        for (uint32_t i = la_from; i < la_n; i++)
            if (la_midi_on(i, d1) && (la_q[i].a & 0x0F) == (st & 0x0F)) {
                const uint32_t w = d1 >> 5 & 3u, b = 1u << (d1 & 31u);
                int t, held = 0;
                for (t = 0; t < NTRK; t++)
                    held |= seq.player[t].sent_ch == (st & 0x0F) && (seq.player[t].sent[w] & b);
                for (t = 0; t < NTRK && !held; t++)
                    if (seq.player[t].sent_ch == (st & 0x0F))
                        seq.player[t].sent[w] |= b;
                break;
            }
    SINK.midi(x, st, d1, d2);
}
static const seq_sink_t LIVE = {
    .note_on = s_note_on, .note_off = l_note_off, .drum = s_drum, .lock = s_lock, .bend = s_bend, .punch = s_punch,
    .midi = l_midi, .step = s_step, .scene = s_scene, .metro = s_metro, .pan = s_pan, .drum_off = s_drum_off,
    .ghost = s_ghost, .ctx = 0};

/* the performance state of every instrument track from the punch masks and the bends: once a stretch */
#define PUNCH_VIB_DRUM 30.0f                               /* cents, the wobble under the drums' filter */
#define PUNCH_VIB_MEL 20.0f                                /* the melodic tracks' short vibrato */
static struct {
    uint32_t m;
    int16_t bend;
    int8_t base;
    uint8_t f;                                      /* 1 written, 2 drum, bits 2-3 the mixer's state (eng_amix: p->mute
                                                     * takes it, so a mute change alone rewrites) */
} perf_key[NTRK] POOL;                              /* a track's inputs at its last write: the same, no LFO on it,
                                                     * the same outputs (skipped; SYNTH_QUICK_CHECK: the host writes
                                                     * them anyway and compares) */
#ifdef SYNTH_QUICK_CHECK
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long pq_hits, pq_all;
static void pq_report(void)                         /* (atexit: the simulator's unity build drops attributes) */
{
    if (pq_all)
        fprintf(stderr, "SYNTH_QUICK_CHECK: %lu of %lu perf_tick tracks skipped, all checked\n", pq_hits, pq_all);
}
#endif
static void perf_tick(uint32_t n)
{
    int t;
    float lfo, vib;
    pan_lfo_ph += (float)n * (2.0f / 44100.0f);
    if (pan_lfo_ph >= 1.0f)
        pan_lfo_ph -= 1.0f;
    vib_ph += (float)n * (6.0f / 44100.0f);
    if (vib_ph >= 1.0f)
        vib_ph -= 1.0f;
    lfo = (punch_d | punch_m) >> PX_PAN & 1u ? qm_sin_turns(pan_lfo_ph) : 0.0f;   /* (only while a throw wants them:
                                                  * lfo is read under pan_on, vib under filt, both of m, which is
                                                  * punch_d or punch_m) */
    vib = (punch_d | punch_m) >> PX_WARBLE & 1u ? qm_sin_turns(vib_ph) : 0.0f;
    for (t = 0; t < NTRK; t++) {
        perf_t *p = synth_perf(SY, t);
        int drum = eng_drum[t], perc = drum || seq_is_perc(&seq, t);   /* (a synth track in the drums group: the drums' punch) */
        uint32_t m = perc ? punch_d : punch_m;
        int mute = (int)((m >> PX_MUTE) & 1u), pan_on = (int)((m >> PX_PAN) & 1u);
        int filt = (int)((m >> PX_WARBLE) & 1u), tail = (int)((m >> PX_RING) & 1u), pan;
        int oct = !drum && perc && (seq_punch_mask(&seq, t) >> PX_OCTAVE & 1u);   /* a drums group track's octave: by its
                                                           * pitch, up as the drums (seq does not move its note: a
                                                           * melodic track's is moved there, down) */
        uint8_t mx = eng_amix[t], f = (uint8_t)(1 | drum << 1 | (mx & 3u) << 2 | perc << 4 | oct << 5);   /* (the group and
                                                           * its octave in the key: a change rewrites) */
        int same = !pan_on && !filt && perf_key[t].f == f && perf_key[t].m == m && perf_key[t].bend == bend_c[t] &&
                   perf_key[t].base == perf_pan_base[t];
#ifndef SYNTH_QUICK_CHECK
        if (same)
            continue;
#else
        perf_t was;
        uint8_t was_b[4] = {perf_tail[t], perf_mute[t], (uint8_t)perf_pan[t], dl_punch_hp[t]};
        memcpy(&was, p, sizeof was);
        if (!pq_all)
            atexit(pq_report);
        pq_all++;
        pq_hits += (unsigned long)same;
#endif
        perf_key[t].f = (uint8_t)(pan_on || filt ? 0 : f);   /* (an LFO on it: every stretch) */
        perf_key[t].m = m;
        perf_key[t].bend = bend_c[t];
        perf_key[t].base = perf_pan_base[t];
        p->pitch_c = (int16_t)(bend_c[t] + (oct ? 1200 : 0) +
                               (filt ? (int)(vib * (perc ? PUNCH_VIB_DRUM : PUNCH_VIB_MEL)) : 0));   /* (the vibrato's depth by the group,
                                                           * as upstream; the high-pass below a kit's only) */
        p->cut = 0;
        p->hp = (uint8_t)(drum && filt ? PUNCH_HP : 0);
        pan = perf_pan_base[t] + (pan_on ? (int)(lfo * 60.0f) : 0);
        p->pan = (int8_t)(pan < -127 ? -127 : pan > 127 ? 127 : pan);
        p->mute = (uint8_t)(mute | (mx == AMIX_MUTE) | (mx == AMIX_WET) << 1);   /* (synth.h: the punch's and the mixer's;
                                                          * perf_mute below stays the punch's alone: drum_post zeroes a
                                                          * kit's whole level on it) */
        p->send1 = 0;
        p->send2 = 0;
        p->long_tail = (uint8_t)tail;
        perf_tail[t] = (uint8_t)tail;
        perf_mute[t] = (uint8_t)mute;
        perf_pan[t] = p->pan;
        if (drum && dl_punch_hp[t] != (uint8_t)filt) {    /* the drumline's filter follows the punch state */
            dl_punch_hp[t] = (uint8_t)filt;
            dl_filter_update(t);
        }
#ifdef SYNTH_QUICK_CHECK
        if (same && (memcmp(&was, p, sizeof was) || was_b[0] != perf_tail[t] || was_b[1] != perf_mute[t] ||
                     was_b[2] != (uint8_t)perf_pan[t] || was_b[3] != dl_punch_hp[t])) {
            fprintf(stderr, "SYNTH_QUICK_CHECK: perf_tick skipped track %d, the long way changed it\n", t);
            abort();
        }
#endif
    }
}

/* ---------------------------------------------------------------- MIDI in --- */
volatile uint8_t eng_midi_trk;                      /* the unset channels' track (0xFF: none, Setup's OTHER
                                                    * CHANNELS ignore) (the main loop's inst_trk(), set once a
                                                    * frame before cc_in_drain): the keys' instrument, not trk_sel */
int engine_ch_tracks(int ch)                        /* the tracks a channel plays (bit t): those set to it; else none
                                                    * on FX 1's, FX 2's and the master's (9, 10, 11); else the one
                                                    * playing (T1 until the first UI frame). The interrupt's and the
                                                    * main loop's (midicc.c) */
{
    int m = 0;
    for (int t = 0; t < NTRK; t++)
        if (tp_midi_ch(epar[t], t) == ch)
            m |= 1 << t;
    if (m || (ch >= CH_FX1 && ch <= CH_MASTER))
        return m;
    return eng_midi_trk < NTRK ? 1 << eng_midi_trk : 0;
}
/* Setup's SYNC: the steps that many ms before the clock followed (0 auto) (LOOM 624c6806) */
const int16_t SYNC_MS[16] = {0, -20, -10, -5, 0, 5, 10, 15, 20, 30, 40, 50, 75, 100, 125, 150};
static int32_t eng_sync_q8(void)
{
    const uint32_t i = proj.rsv[9] / SYNC_AT;
    const int32_t ms = i ? SYNC_MS[i] : (seq.ext_src & TO_BLE) ? 75 : 0;
    return ms * 11290;                                    /* (44.1 samples a ms, Q8) */
}
static void midi_in(uint32_t pkt)
{
    uint8_t st = (uint8_t)(pkt >> 8), d1 = (uint8_t)(pkt >> 16) & 0x7F, d2 = (uint8_t)(pkt >> 24) & 0x7F;
    uint8_t ch = st & 0x0F, ty = st & 0xF0;
    if (st >= 0xF8 && seq.clock != SEQ_CLK_RECEIVE)   /* clock and transport only when Setup's CLOCK receives */
        return;
    /* Keep each port's transport with its own clock, including two ticks in one drain. */
    if (st >= 0xF8 && st <= 0xFC && !seq_ext_from(&seq, (int)plat_midi_in_from(), st == 0xF8))
        return;
    if (st == 0xF2) {                               /* Song Position Pointer: where the next Continue starts */
        if (seq.clock == SEQ_CLK_RECEIVE)
            seq_song_position(&seq, d1 | d2 << 7);
        return;
    }
    switch (st) {
    case 0xF8: seq_ext_clock(&seq); return;
    case 0xFA:                                      /* Start: from the top, the song's too (its first slot; the slot
                                                    * it stopped in was where it went on, LOOM 0.36); with no clock
                                                    * running, on its first tick (seq_ext_start) */
        seq_ext_start(&seq);
        seq_start_top(&seq);
        return;
    case 0xFB: seq_ext_start(&seq); seq_continue(&seq); return;
    case 0xFC: seq_stop(&seq); return;
    default: break;
    }
    if (ty == 0x90 && d2 == 0)
        ty = 0x80;
    if (ty == 0x90 || ty == 0x80) {
        int m = engine_ch_tracks(ch);
        if (!m && ch == CH_MASTER) {                /* the master's channel: notes pick scenes, and hold throws (these
                                                     * need their offs) (midicc.c) */
            if (ty == 0x90 || d1 >= CC_THROW0)
                ccq_put(pkt);
        } else {                                    /* played and recorded on every track on the channel, not sent
                                                     * back out (seq_key_midi) */
            for (int t = 0; t < NTRK; t++)
                if (m >> t & 1) {
                    /* a kit: sound i on its first note + i (36 up unless the track sets another), the key i + 1. By the committed kind, as the sequencer
                     * reads it (ppar: a lock on ENGINE is the engine's, not the keys'), and a release by its press's
                     * kind: a note down as a kit's key ends that key; one that was not ends nothing on a kit (its
                     * kind change let it go) */
                    const int k = d1 - kit_note0(ppar[t]), kn = k >= 0 && k < NDRUM;
                    const uint16_t b = (uint16_t)(kn ? 1u << k : 0u);
                    const int kit = ppar[t][TP_ENGINE] == EG_DRUMLINE;
                    int n = d1;
                    if (ty == 0x90) {
                        if (kit && !kn)
                            continue;
                        kit_held[t] = (uint16_t)(kit ? kit_held[t] | b : kit_held[t] & ~b);   /* (the newest press) */
                        if (kit)
                            n = k + 1;
                    } else if (kit_held[t] & b) {
                        kit_held[t] &= (uint16_t)~b;
                        n = k + 1;
                    } else if (kit)
                        continue;
                    seq_key_midi(&seq, t, n, ty == 0x90, d2);
                }
            if (eng_midi_trk < NTRK && (m >> eng_midi_trk & 1))   /* the track on the screen: the main loop's key too (midicc.c
                                                     * key_midi: step record, chord mode, the notes a step writes) */
                ccq_put(pkt);
        }
    } else if (ty == 0xB0 && d1 == 64) {            /* the sustain pedal: the tracks on its channel, as notes */
        int m = engine_ch_tracks(ch);
        for (int t = 0; t < NTRK; t++)
            if (m >> t & 1)
                seq_pedal(&seq, t, d2 >= 64);
    } else if (ty == 0xB0 || ty == 0xC0) {          /* CCs and Program Change: the main loop's (midicc.c) */
        ccq_put(pkt);
    } else if (ty == 0xE0) {                        /* pitch bend: +-2 semitones onto the tracks' bend */
        int m = engine_ch_tracks(ch);
        for (int t = 0; t < NTRK; t++)
            if (m >> t & 1)
                bend_c[t] = (int16_t)((((int)d2 << 7 | d1) - 8192) * 200 / 8192);
    }
}

/* ---------------------------------------------------------------- render --- */
static void drain(void)
{
    uint32_t r = cq_r, pkt;
    int guard = 64;
    while (r != cq_w) {
        uint32_t c = cq[r % CQ], type = c >> 28, a = (c >> 20) & 0xFFu, b = (c >> 12) & 0xFFu, v = c & 0xFFFu;
        r++;
        switch (type) {
        case C_PARAM: apply_param((int)a, (int)(b | (v >> 8 & 1u) << 8), (int)(v & 0xFFu)); break;
        case C_ALL:
            apply_all((int)a);
            seq_mod_resend(&seq, (int)a, -1, &SINK);   /* (ours, S29) a MOD lane holding one of its values: again */
            break;
        case C_KEY: seq_key(&seq, (int)a, (int)b, (int)((v >> 7) & 1u), (int)(v & 0x7Fu)); break;
        case C_KEYS_OFF: seq_keys_let_go(&seq, (int)a); break;   /* (the keys let go: a held arp plays on) */
        case C_PUNCH: seq_punch_key(&seq, (int)a, (int)b, v == 0xFFu ? -1 : (int)v); break;
        case C_BRAIN_KEY: seq_brain_key(&seq, (int)a, (int)b); break;
        case C_MASTER:
#ifdef PLAT_HOST
            if (mst_pend) {                           /* (drain runs after the last block's mst_finish: no master
                                                       * pending, so no queue -- spec 1.2) */
                fprintf(stderr, "drain: C_MASTER with a master pending\n");
                abort();
            }
#endif
            master_set(MST, (int)a, (int)v);
            lift_due = 1;
            if (a == MS_CX2 || a == MS_CX3)           /* (the hand's: mst_own_x) */
                mst_own_x[a - MS_CX2] = (uint8_t)master_get(MST, (int)a);
            if (mst_slot_par((int)a))                 /* (Master FX's numbers: its slot's, read where they are) */
                mst_slot_set();
            if (b)                                    /* (ours, S29) all again (engine_master_all): no hand, a MOD
                                                       * lane holding it keeps it */
                seq_mod_resend(&seq, MODT_MST, (int)a, &SINK);
            else
                seq_mod_hand(&seq, MODT_MST, (int)a);
            break;
        case C_FX:
            if (a < 2u) {
                int k;
                for (k = 0; k < 4; k++)
                    epar[AUX_FX1 + a][TP_E1 + k] = fx_req[a].knob[k];
                epar[AUX_FX1 + a][TP_ENGINE] = fx_req[a].ef;    /* (the two bytes a project keeps, exactly as the page
                                                                 * wrote them: the send's only identity -- a pick
                                                                 * converted back here lost off and the character's
                                                                 * seven to fx.c's fallback, the review's finding) */
                epar[AUX_FX1 + a][TP_FXMODE] = fx_req[a].mode;
                epar[AUX_FX1 + a][TP_FENV] = fx_req[a].hp;      /* (the page's filter and the delay's width: the
                                                                 * send's slot takes them from here, as the
                                                                 * tree's fx_filter / fx_width did) */
                epar[AUX_FX1 + a][TP_CUT] = fx_req[a].lp;
                epar[AUX_FX1 + a][TP_FX_WIDTH] = fx_req[a].width;
                epar[AUX_FX1 + a][TP_I2X2] = fx_req[a].x2;      /* (a send's extras past the first: send_setup) */
                epar[AUX_FX1 + a][TP_I2X3] = fx_req[a].x3;
                epar[AUX_FX1 + a][TP_I2X4] = fx_req[a].x4;
                fx_dirty |= (uint8_t)(1u << a);            /* (the slot, after the tempo: sends_update) */
                seq_mod_resend(&seq, AUX_FX1 + (int)a, -1, &SINK);   /* (ours, S29) its knobs written over: a MOD
                                                                     * lane's value on one again */
            }
            break;
        case C_PANIC: {                          /* every voice gone in ~4 ms, whatever its release, the kits'
                                                  * choked, MIDI's notes off */
            int t;
            synth_choke_all(SY);
            for (t = 0; t < NTRK; t++) {
                seq_key_all_off(&seq, t);
                if (eng_drum[t])
                    drumline_choke(DL(t));
                bend_c[t] = 0;
            }
            seq_midi_notes_off(&seq);                /* (after the keys' offs: whatever is still on out there) */
            break;
        }
        case C_METRO: seq.metronome = (uint8_t)a; break;
        case C_TEMPO: seq_set_tempo(&seq, (float)v * 0.1f); break;
        case C_GROOVE: seq.groove_type = (uint8_t)a; break;
        case C_SCENE:
            if (b)
                seq_cue_scene(&seq, (int)a, (int)b - 1);
            else
                seq_set_scene(&seq, (int)a);
            break;
        default: break;
        }
    }
    cq_r = r;
    while (guard-- && plat_midi_in(&pkt, 0))         /* USB or the TRS jack */
        midi_in(pkt);
}

/* the mix of one stretch between two events: the percussion group, the melodic group, the two
 * sends; the second core's own; the drumlines' and the FX returns' scratch. In .bss, not the pool
 * (the pool is for the lines). STRETCH_MAX frames each, a whole block (128 cost a stretch more a block: 8 points
 * of pop's busiest); mix_l / mix_r the same. In the pool: Bluetooth's RAM. */
#define STRETCH_MAX 256u
static float perc_l[STRETCH_MAX] POOL, perc_r[STRETCH_MAX] POOL, mel_l[STRETCH_MAX] POOL, mel_r[STRETCH_MAX] POOL;
static float s1[STRETCH_MAX] POOL, s2[STRETCH_MAX] POOL;
static float c2_l[STRETCH_MAX] POOL, c2_r[STRETCH_MAX] POOL, c2_s1[STRETCH_MAX] POOL, c2_s2[STRETCH_MAX] POOL;
static float tl[STRETCH_MAX] POOL, tr[STRETCH_MAX] POOL, ts1[STRETCH_MAX] POOL, ts2[STRETCH_MAX] POOL;
#define TURN_PAD 3u                                        /* (dsn* start anywhere in mix_*, and zero4 clears whole turns of four) */
static float mix_l[256 + TURN_PAD] POOL, mix_r[256 + TURN_PAD] POOL;
_Static_assert(STRETCH_MAX % 4 == 0, "a stretch's buffer holds whole turns of four samples (zero4)");
_Static_assert(STRETCH_MAX == SYN_BUS, "a stretch is one synth_render_trk, one synth_bus_out a track (synth.h SYN_BUS)");
/* the melodic group's sinks (data-centric render spec 1.3, 1.4): integer from their zeroing (render_sub, core2_job) --
 * each core's synth_bus_out and ret_into add into its own (mel_*, s1 / s2 the first's, c2_* the second's) through
 * fq_put, the join (grp_settle) adds the second's into the first's, an integer add, and settles mel_*, s1, s2
 * once in the same pass: the sums are the same whichever core added which track. What follows -- the group
 * filters, the drums' sends, the riser, the non-lagging returns -- is float */
static fq_sink_t SK_MEL = {mel_l, mel_r, s1, s2, FQ_GRP, FQ_SND};   /* (not const: .data, in RAM -- the RAM's
                                                                      * synth_bus_out reads them each track) */
static fq_sink_t SK_C2 = {c2_l, c2_r, c2_s1, c2_s2, FQ_GRP, FQ_SND};
/* the drums' sends (the kits', the shared kit's too, and the drums group's synth tracks'): float, their own always, in
 * the stretch's own part of the master's output (mix_l + at: unused until its master) -- never s1 / s2, which are
 * integer until the join: so the drums' filter takes them with the kits' pair and the melodic filter only the synth
 * tracks', and they are added into s1 / s2 after both group filters (render_sub; with neither on, in grp_settle's
 * pass). Set once a stretch, on the first core */
static float *dsn1, *dsn2;
/* this stretch: something went into dsn* -- one a core (its slot: the first core's, the second core's), OR-ed after the
 * join: a kit's post (drum_post, into the posting core's) or a drums group's synth track (render_sub's dg_n, the first
 * core's); 0: dsn* holds its zeroing's 0.0f, added to nothing (render_sub's grp_settle). Written by both cores -
 * drum_post's on each core's own, render_sub's on core 0's -- and read (the OR) on the first core after the join, past
 * the wait that ends the second core's job, which is what makes one volatile byte each enough */
static volatile uint8_t dsn_w[2];
static uint8_t gf_d, gf_m;                                /* this stretch: the drums' filter, the melodic group's, on or fading */
/* the USB audio input's track channels (fm1.toml usb_audio_channels = 10: fm1-base plat_usb_ch): channels 3..10 are
 * tracks 1..8, each at its level and before its pan, after its sound's own filter and character, without the sends'
 * effects and the master (those are on 1 and 2 alone). The first core's voices and the drum tracks add straight into
 * the platform's frames; the second core's voices and its kit post into c2_trk, added in once it is done (one writer a
 * sample). Nothing of it runs while no computer records */
#if PLAT_USB_CH >= NTRK
#define TRK_TAP 1
static float tap_k;                                     /* this block's scale: MASTER's gain, as the master's 16 bits */
static int16_t c2_trk[STRETCH_MAX][NTRK] POOL;
static void tap_set(uint32_t n, uint32_t at)            /* a stretch's sinks (render_sub, before either core renders) */
{
    uint32_t run, run2;
    int16_t *p = tap_k > 0.0f ? plat_usb_ch(at, &run) : 0;
    synth_tap[0].p = synth_tap[1].p = 0;
    if (!p)
        return;
    synth_tap[0] = (synth_tap_t){p, run < n ? plat_usb_ch(at + run, &run2) : p, run, PLAT_USB_CH_STRIDE, tap_k};
    synth_tap[1] = (synth_tap_t){&c2_trk[0][0], &c2_trk[0][0], n, NTRK, tap_k};
}
static volatile uint8_t c2_tapped;                     /* the second core's tap store (c2_trk) holds this stretch's data:
                                                        * zeroed at its first voice or at its kit post (dg_post), whichever
                                                        * comes first; the first core adds it in (tap_c2) */
static inline __attribute__((always_inline)) int16_t *tap_at(const synth_tap_t *tp, uint32_t f)   /* the calling core's
                                                                     * sink (synth_tap[core]): frame f, track 1 */
{
    return f < tp->run ? tp->p + f * tp->stride : tp->p2 + (f - tp->run) * tp->stride;
}
static inline __attribute__((always_inline)) int16_t tap_sat(float x)
{
    return (int16_t)(x > 32767.0f ? 32767 : x < -32768.0f ? -32768 : (int32_t)x);
}
/* a drum track: its mono (L + R over 2: the kit's balance keeps a centred sound at its level) at its level, gliding from
 * c0 to c1 over the stretch, into the posting core's sink (tp: synth_tap[core]; the second core's is c2_trk, added in by
 * the first after the wait, tap_c2) */
static __attribute__((noinline)) void tap_drum(const synth_tap_t *tp, int t, const float *a, const float *b, float c0,
                                               float c1, uint32_t n)
{
    float c = c0, step = (c1 - c0) / (float)n, k = tp->k * 0.5f;
    for (uint32_t i = 0; i < n; i++) {
        int16_t *q = tap_at(tp, i) + t;
        c += step;
        *q = tap_sat((float)*q + fm_clampf((a[i] + b[i]) * c * k, -65536.0f, 65536.0f));
    }
}
static __attribute__((noinline)) void tap_c2(uint32_t n)   /* the second core's voices and its kit post, into the first's sink */
{
    if (!c2_tapped)
        return;
    for (uint32_t i = 0; i < n; i++) {
        int16_t *q = tap_at(&synth_tap[0], i);
        for (int t = 0; t < NTRK; t++) {
            int32_t x = q[t] + c2_trk[i][t];
            q[t] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
        }
    }
}
/* a block the check below silences: the USB tracks' frames of the whole block zeroed too (the platform hands them out
 * at 0 each block, the stretches added into them; the flagged block's sums may hold a wrapped sample) */
static __attribute__((noinline)) void tap_zero(uint32_t n)
{
    uint32_t at = 0, run;
    while (at < n) {
        int16_t *p = plat_usb_ch(at, &run);
        if (!p || !run)
            return;
        if (run > n - at)
            run = n - at;
        for (uint32_t f = 0; f < run; f++)
            for (int t = 0; t < NTRK; t++)
                p[f * PLAT_USB_CH_STRIDE + (uint32_t)t] = 0;
        at += run;
    }
}
#else
#define TRK_TAP 0
#endif

__attribute__((noinline)) static void zerof(float *b, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        b[i] = 0.0f;
}
/* four buffers cleared in one pass (a pair and its two sends: c2_*, d2_*, a kit's tl ..; the stretch's sinks, four at
 * a time): four samples a turn, n rounded up to them (a taken branch costs the FM-1 about 7 cycles, more than the
 * stores), so each buffer has room for whole turns from where it is cleared -- a
 * stretch's buffers do, and dsn* in mix_* by the three cells past a block's (TURN_PAD); what lies past n is written
 * before it is read, by the stretch it belongs to */
__attribute__((noinline)) static void zero4(float *l, float *r, float *a, float *b, uint32_t n)
{
    uint32_t k;
    for (k = (n + 3u) >> 2; k; k--, l += 4, r += 4, a += 4, b += 4) {
        l[0] = l[1] = l[2] = l[3] = 0.0f;
        r[0] = r[1] = r[2] = r[3] = 0.0f;
        a[0] = a[1] = a[2] = a[3] = 0.0f;
        b[0] = b[1] = b[2] = b[3] = 0.0f;
    }
}

/* the second core's job: the voices it takes (ws_take1k, below) into its own buffers; arg: the frames, bit 8 not
 * timed (the cycle counter is the first core's). Nothing here is mixed: the first core does that afterwards, in one
 * core's order. The synth wants every voice rendered each stretch after its prepare (synth.h), sounding or not */
/* the effects a block behind: the sends of each block (both cores' voices and the drums, FX 1's return into FX 2's
 * send included) gathered into snd_acc, and the next block's job runs the chorus, the delay and the reverb (fx_lags)
 * on them, in EFX_PIECE pieces, into fx_ret, which that block's stretches mix in, at their place, as they would have
 * their own returns. The job is whole at the block's start only on one core or in a single-stretch block; on two cores
 * its first stretch's due runs at the block's start and the rest as second-core work inside the later stretches'
 * claim race (Part 2, spec 6.3). The effects take the lag back in their lines (fx.h fx_process_lag: their output
 * where it was, but for the lines' rounding; the SPU modes take it as 5.8 ms more pre-delay), and they leave the
 * first core: the second renders them beside its voices (on one core the same job runs there, in the same order: the
 * same samples). The lofi and the phaser have no line to take a lag back: they run in time, on the first core, as
 * before. fx_lag_on is the effect this block works -- the one running, or the one about to start (efx_slot_lags) -- so
 * a send that starts is started by this job, on the block behind, and never also runs in time in that block (which
 * would put the block's signal in its line twice). */
static float snd_acc[2][256] POOL, fx_ret[2][2][256];     /* (one block of sends: the job has read the last
                                                            * block's before this block's first stretch writes) */
static uint8_t fx_lag_on[2];
static uint32_t snd_n;                                     /* the frames in snd_acc: the last block's */
/* the lagged sends' block as resumable EFX_PIECE pieces (Part 2, spec 6.3): fx_begin_block at the block's start (the
 * entry decisions, fx_ret's tail pad, cursor 0 and a fresh due word); fx_ensure(due) runs the missing whole pieces up
 * to the rounded-up due on whichever core owes them, publishes a checked due word after a sync, and ends the job
 * (efx_send_end, the block's full snd_n and the fade's countdown) once the cursor reaches snd_n; fx_due_ensure is the
 * first core's join check (completes the due if the word is short or damaged). Only the core running the pieces writes
 * a job; fx_job_cur and fx_due_word are shared, read after a sync. */
static efx_send_job_t fx_job_st[2];
static uint8_t fx_job_open;
static volatile uint16_t fx_job_cur;
static uint16_t fx_job_total;
static volatile uint32_t fx_due_word;             /* (low 16: frames done; high 16: their complement) */
#define FXJ_ON2 0x200u                            /* (fx_job_timed's arg: the second core; low 9 bits: the due) */
static void fx_publish_due(void)
{
    const uint32_t f = fx_job_cur;
    fx_due_word = f | ((~f & 0xFFFFu) << 16);
}
/* the first stretch's length before the sequencer runs: the look-ahead's first event after frame 0, capped and at
 * least 1 (the loop's own k); without a queue for this block n (the due is snd_n, today's whole job) */
static uint32_t fx_first_k(uint32_t n)
{
    uint32_t k = n;
    int i;
    if (la_ok && la_frames == n) {
        for (i = 0; i < la_n; i++)
            if (la_q[i].at > 0) {
                k = la_q[i].at;
                break;
            }
    }
    if (k > n)
        k = n;
    if (k > STRETCH_MAX)
        k = STRETCH_MAX;
    return k ? k : 1u;
}
static void fx_begin_block(void)
{
    int k;
    fx_job_cur = 0;
    fx_job_open = 0;
    plat_cpu2_sync();
    fx_publish_due();
    fx_job_total = (uint16_t)snd_n;
    for (k = 0; k < 2; k++)
        if (fx_lag_on[k]) {
            int i;
            /* A larger following block can read the tail beyond the frames rendered. */
            for (i = (int)snd_n; i < 256; i++)
                fx_ret[k][0][i] = fx_ret[k][1][i] = snd_acc[k][i];
            if (snd_n) {
                DSP_FAR(efx_send_begin)(&fx_job_st[k], EFXS(k), snd_acc[k], fx_ret[k][0], fx_ret[k][1], (int)snd_n);
                fx_job_open = 1;
            }
        }
}
static void fx_ensure(uint32_t due)
{
    int k;
    uint32_t up;
    if (!fx_job_open)
        return;
    if (due > fx_job_total)
        due = fx_job_total;
    up = (due + EFX_PIECE - 1) / EFX_PIECE * EFX_PIECE;
    if (up > fx_job_total)
        up = fx_job_total;
    if (up > fx_job_cur) {
        for (k = 0; k < 2; k++)
            if (fx_lag_on[k]) {
#if XY_INSPROF
                const uint32_t ip = plat_cycles();
#endif
                DSP_FAR(efx_send_piece)(&fx_job_st[k], (int)up);   /* (an early out's own cur is n: piece no-ops) */
#if XY_INSPROF
                synth_insprof[INSP_K * NTRK + k] += plat_cycles() - ip;
#endif
            }
        fx_job_cur = (uint16_t)up;
    }
    plat_cpu2_sync();
    fx_publish_due();
    if (fx_job_cur == fx_job_total) {             /* the whole block through: the tail, then the job closes */
        for (k = 0; k < 2; k++)
            if (fx_lag_on[k])
                DSP_FAR(efx_send_end)(&fx_job_st[k]);
        fx_job_open = 0;
        plat_cpu2_sync();
        fx_publish_due();
    }
}
static void fx_ensure_timed(uint32_t due)
{
    uint32_t pt = plat_cycles();
    fx_ensure(due);
    PROF_ADD(PR_FXJ, pt);
}
static void fx_due_ensure(uint32_t due)
{
    uint32_t w;
    plat_cpu2_sync();
    w = fx_due_word;
    if ((w >> 16) == (~w & 0xFFFFu) && (w & 0xFFFFu) > fx_job_cur)
        fx_job_cur = (uint16_t)(w & 0xFFFFu);
    if (fx_job_open && (fx_job_cur < due || fx_job_cur == fx_job_total))
        fx_ensure_timed(due);                     /* (a job through but not ended -- the second core stopped between
                                                   * its last piece and end() -- ends here: end() is once a job) */
}
/* the voices' job left for the second core to take straight after the effects' (render_sub, when the voices start
 * while it is still at them: else it would wait for the first core to come back from its drums and start it), and
 * whether it took it */
static volatile uint32_t c2_chain;
static volatile uint8_t c2_chained;
static uint8_t c2_tail;                                   /* the second core at a stretch's master and the encode */
static void core2_job(uint32_t arg);
static void fx_job_timed(uint32_t arg)                     /* the effects' job to its first stretch's due, submitted to the
                                                           * second core (FXJ_ON2, which chains into the voices' job; the
                                                           * low 9 bits: the due it runs to) */
{
    fx_ensure_timed(arg & 0x1FFu);
    TL_AT(TL_FXB);                                         /* (the first stretch's due done, not the whole job) */
    if (arg & FXJ_ON2) {
        uint32_t a;
        plat_cpu2_sync();
        a = c2_chain;
        if (a) {
            c2_chain = 0;
            c2_chained = 1;
            plat_cpu2_sync();
            core2_job(a);
        }
    }
}
/* the riser (a song slot's RISE and TAIL, seq.c riser_plan): fx.c fx_riser, in the RAM code (size_fns.py RAM_DSP) */
static fx_riser_t rs;
/* a NaN or an infinity in the mix, or a sink's contribution past its limit (fixq.h: a fault in a voice or an effect: it
 * would stay in their states and silence everything until a restart): that block silent, then every state that could
 * hold it cleared, the settings kept. eng_heals: how many times (the Debug page); eng_fq_trips: how many of them a
 * sink's flag called; eng_heal_cyc: the slowest heal since the start, in plat_cycles (its clears run at a block's
 * start, in the audio interrupt) */
static uint8_t heal_due;
volatile uint16_t eng_heals;
volatile uint16_t eng_fq_trips;
volatile uint32_t eng_heal_cyc;
static int finite_bits(float x)
{
    union { float f; uint32_t u; } b = {x};
    return (b.u & 0x7F800000u) != 0x7F800000u;
}
/* every state a sink reaches after its settle is cleared (spec 1.4), so the state after a fault block is the same
 * whichever core flagged and whatever that block's sinks held: each track's two inserts (a synth's and a kit's) and the
 * riser, beside the voices, the kits, the sends and the master (master_clear: master_init, the group filters too) */
static __attribute__((noinline, cold)) void heal(void)   /* (out of engine_render: its body is run a block, a heal
                                                           * almost never -- the per-block code does not grow by it) */
{
    int t, k;
    const uint32_t c0 = plat_cycles();
    uint32_t c;
    heal_due = 0;
    eng_heals++;
    synth_cut(SY);
    for (t = 0; t < NTRK; t++) {
        if (eng_drum[t]) {
            drumline_init(DL(t), epar[t]);
            dl_filter_update(t);
        }
        for (k = 0; k < 2; k++)
            efx_slot_clear(synth_slot(SY, t, k));      /* (a reverb's or a delay's lines: the fault not rung out) */
    }
    for (k = 0; k < 2; k++) {
        efx_slot_clear(EFXS(k));
        zerof(snd_acc[k], 256);
        zerof(fx_ret[k][0], 256);
        zerof(fx_ret[k][1], 256);
    }
    snd_n = 0;
    fx_job_open = 0;
    fx_job_cur = fx_job_total = 0;
    rs = (fx_riser_t){ 0 };                              /* (the riser at rest: fx_riser starts a rise from there) */
    efx_slot_clear(MSTS);                               /* (the master's slot at rest: its states and its run's, tape's wow) */
    master_clear(MST);
    c = plat_cycles() - c0;
    if (c > eng_heal_cyc)
        eng_heal_cyc = c;
}
/* the effects' submission at the block's start, when it runs on the second core: beside the first core's sequencer.
 * fx_done waits for that submission; if the second core failed it completes the job's missing pieces here from the
 * saved/published cursor (host and fallback builds only). It sets no knob: a send's settings changed meanwhile wait
 * for the next block's sends_update, as on one core (spec 1.2) */
static void fx_done(void)
{
    if (!fx_c2)
        return;
    if (c2_wait())
        fx_ensure_timed(fx_job_total);
    fx_c2 = 0;
}
/* the sends whose settings changed -- a knob, a page's pick, a load -- into their slots: after this block's tempo, so a
 * load's delay is sized at the tempo it loads and not the one it played at (project_apply sets the sequencer's tempo
 * before its commands drain, and a division is the tempo's), and before efx_place's ordered claims, which are the
 * pool's. One place whichever core runs the effects' job: it starts after this and ends at the block's last join
 * (fx_ensure's end()), so no job holds a slot here. The run itself is efx_place's to claim, in the places' order; this
 * sets no memory. */
static void sends_update(void)
{
    int k;
#ifdef PLAT_HOST
    if (fx_c2 || fx_job_open) {                        /* (the last block's fx_done cleared it; its last join or
                                                        * engine_render's close ended the job) */
        fprintf(stderr, "sends_update: the effects' job still on the second core or not ended\n");
        abort();
    }
#endif
    for (k = 0; k < 2; k++)
        if (fx_dirty >> k & 1u)
            send_setup(k);
    lift_due |= fx_dirty;
    fx_dirty = 0;
}
static volatile uint32_t c2_took;                          /* the last job's time (plat_cycles) */
/* the voices shared out as the cores go (render_sub): the stretch's voices in ws_ord (every voice of a track's group,
 * a track's together: synth_order), the second core taking from the bottom, the first from the top, until they meet;
 * each core renders a voice into its own pair and posts the track when it takes the track's innermost voice (ws_r0,
 * ws_q1, below), and the one track at the meeting point, both cores' or given back, is joined on the first core after
 * the wait (data-centric render spec 1.5). Neither decides the split ahead, so neither waits on the other's misjudged
 * half (a whole knit voice is ~12 % of a block: a split fixed ahead could miss by that, on 2026-10-19's FM-1 by 25
 * points). The queue is a valley (synth_order): the dearest tracks at both ends, the lightest at the middle, so the
 * last claim and the meeting track's after-wait post are small; the race itself balances a late second core (the shared
 * kit, the effects' job) by wall time. No atomics between the cores: each
 * writes its own count, syncs, then reads the other's (Dekker's order: one of two that took the same voice sees it, and
 * gives it back); a voice both gave back the first core renders after the wait. Core 1 checks the index it reads (a
 * value out of range is given back, fm1_cpu1.h's check word being the job's own) */
static int8_t dg_trk[NTRK];                                /* the drums group's synth tracks this stretch (render_sub): the
                                                           * tracks whose voices were in ws_ord, one an entry, on the first
                                                           * core into the drums' sum (each track whole, from its lead:
                                                           * synth_render_trk), in its lead's index order on both builds */
static int dg_n;
static int8_t ws_ord[NITEM + NDVOICE];                     /* (+ the shared kit's voices, NITEM + its voice: below) */
/* (local fork, rated-320 2026-11-04) a kit shared between the cores: the kit track with the most voices another core
 * may render (drumline_shareable) puts them at the queue's bottom, so the second core takes them first, into d2_* (4 KB),
 * while the first does the other drum tracks and that kit's other voices (into tl ..); the first takes synth voices
 * only, and renders what is left of the kit's after the wait, in order, into d2_* too (data-centric render spec 1.3:
 * d2_* is then the shareable voices summed in voice order whichever core rendered each -- the second stops before the
 * first goes on, never both at once -- and tl + d2 one fixed float sum; one core: all of them there). d2_* is zeroed
 * in render_sub's prep whenever a kit is shared, not in core2_job, which may not run. The kit's bus filter runs on the
 * sum, its two slots after it: the second core's in kit_post2 when ws_bus2 is set, the first's in drum_slots (its after-wait
 * post in render_sub, or render_drums' unshared kits) */
static float d2_l[STRETCH_MAX], d2_r[STRETCH_MAX], d2_s1[STRETCH_MAX], d2_s2[STRETCH_MAX];
static int8_t ws_dt = -1;                                  /* the shared kit's track this stretch, -1 none */
static volatile uint32_t ws_d2any;                         /* the second core's: its kit sub-blocks (bit 31: it ran with a kit
                                                           * shared; masked off where read) -- 0 from the prep */
/* (rated-320 2026-11-04) the shared kit's sum, bus filter and slots on the second core, once it rendered every kit
 * voice in it and the first core's part of the kit is done (ws_d0done): checked after each item it takes, so the
 * queue's synth voices even the cores out around it (kit_post2); ws_bus2 then, and its level, pan, sends, meter and
 * tap have two homes -- the second core's dg_post once the first core's drums group is in, else the first core's
 * after-wait post (render_sub: drum_post, and drum_slots when it also runs the slots) */
static volatile uint8_t ws_d0done, ws_bus2;              /* (ws_d0done: WS_YES, a value a stray 1 cannot
                                                           * make of 0 -- the second core reads it) */
static volatile uint8_t ws_dgdone, ws_kpost2;            /* (ws_dgdone: WS_YES once the first core has rendered the
                                                           * drums group's tracks into perc and dsn, stored between two
                                                           * plat_cpu2_syncs as ws_d0done is; ws_kpost2: 1 once the
                                                           * second core posted the shared kit (dg_post), read after
                                                           * the wait -- both 0 from the prep) */
#define WS_YES 0x5Au
static uint32_t ws_dmask, ws_d0any;                        /* the shared kit's voices in the queue; the first core's sub-blocks */
__attribute__((noinline)) static void add_in(float *restrict dst, const float *restrict src, uint32_t n);
__attribute__((noinline)) static void kit_join(uint32_t n);
#ifdef PLAT_HOST
volatile uint32_t eng_kit_short;                          /* (the host's test counter: the stretches no kit was shared, short) */
float eng_host_voice_cut(int trk) { return synth_host_voice_cut(SY, trk); }
volatile uint32_t eng_c2_bus2;                            /* (the host's test counter: the stretches the shared kit's post ran on the second core) */
volatile uint32_t eng_kpost2;                             /* (the host's test counter: the stretches the shared kit was posted
                                                           * on the second core -- dg_post, spec 4.7 item 7) */
volatile uint32_t eng_kpost0;                             /* (the host's test counter: the stretches the first core posted it,
                                                           * after the wait -- the other home, the wait's dimension) */
/* (the host's placement counters, printed with LOOM_C2_DIMS=1: host.c) the stretches the second core was late at the
 * voices' start (late_at0), the stretches whose master and the blocks whose effects' job went to the second core, the
 * queue's items each core took (eng_took[1] the second's claims, eng_took[0] the first's and those left after the
 * wait), the stretches with a track both cores rendered (the shared track at their meeting point, spec 1.5); the fault
 * path's: the second core's jobs reported failed (host.c's plat_cpu2_wait), a queue item rendered twice into the sums
 * (both cores' claims, or a fallback over a render kept), a queue item no core rendered */
volatile uint32_t eng_late, eng_mst2, eng_fxc2, eng_took[2];
volatile uint32_t eng_c2_failed, eng_shared_trk, eng_items_both, eng_items_lost;
volatile uint32_t eng_bad_plan_hit;                       /* (LOOM_BAD_PLAN's damage applied: 1 once it met an open job) */
volatile uint32_t eng_poison_shared;                      /* (the poisoned voice's first render (synth_host_poison): on the
                                                           * second core, in the track both cores rendered that stretch) */
static uint8_t host_poison_done;
volatile uint32_t eng_steal_shared;                       /* (the stretches a voice faded out of the shared track for a
                                                           * steal, its fade summed through the new track's sink) */
volatile uint32_t eng_chain_late;                         /* (the stretches whose chained job the first core found taken
                                                           * only after its wait for the encode's: render_sub) */
volatile uint32_t eng_c2_failed_shared;                   /* (the second core's failed jobs that held a shared track's part,
                                                           * replayed into its pair: the fault path's own count) */
/* this stretch's queue items rendered, a bit a voice index (reset with the claims); an item rendered again while its
 * bit is set is one rendered twice (eng_items_both), an item whose bit is clear at the join one none rendered
 * (eng_items_lost). The fault path clears the bits of what it renders again: the second core's sums are dropped */
static uint32_t host_rendered;
static void host_rendered_mark(int vi)
{
    eng_items_both += host_rendered >> vi & 1u;
    host_rendered |= 1u << vi;
}
#define HOST_RENDERED(vi) host_rendered_mark(vi)
/* the kits' voices rendered this stretch (step 6's review hand-off: the drumline's kit voices by disjoint masks, made a
 * check): a word a track, a bit a voice, beside host_rendered and outside drumline_t (its size is bound:
 * DRUMLINE_BYTES). Each drumline_render or drumline_render_mask marks the voices it renders (drumline_render every
 * voice, the mask its call's) before it renders them; a bit already set aborts naming the kit and the voice. Armed only
 * by render_sub's prep (host_kit_arm: every kit cleared), so a program that renders kits block after block without it
 * (drumline_test, dsp_hash, kit_floor_test, ...) never reaches it. The fault path clears the replayed voices' bits */
static uint32_t host_kit_done[NTRK];
static uint8_t host_kit_armed;
static void host_kit_arm(void)
{
    int t;
    for (t = 0; t < NTRK; t++)
        host_kit_done[t] = 0;
    host_kit_armed = 1;
}
static void eng_host_kit_mark(int t, uint32_t m)
{
    uint32_t both;
    m &= (1u << NDVOICE) - 1u;
    if (!host_kit_armed || t < 0 || t >= NTRK)
        return;
    both = host_kit_done[t] & m;
    if (both) {
        fprintf(stderr, "engine: kit track %d's voice %d rendered twice in one stretch (voices 0x%02X again)\n", t,
                __builtin_ctz(both), (unsigned)both);
        abort();
    }
    host_kit_done[t] |= m;
}
#define HOST_KIT_MARK(t, m) eng_host_kit_mark(t, m)
uint8_t eng_host_fault;                                   /* (host.c LOOM_C2_FAULT: 1 the second core renders one synth item
                                                           * twice, 2 takes one and renders it not -- once a run, so the
                                                           * two counters above are seen to fire) */
uint8_t eng_host_bad_plan;                                /* (host.c LOOM_BAD_PLAN=1: render_sub corrupts the plan word once --
                                                           * ws_c1x = ~ws_c1 ^ 1 -- so core 1's check fails: it takes
                                                           * nothing and runs no ensure for that stretch) */
uint8_t eng_host_fx_upfront;                              /* (host.c LOOM_FX_UPFRONT=1: today's schedule, the whole fx job
                                                           * inline at block start before the sequencer, no handoff or
                                                           * slicing) */
static uint8_t host_faulted;
void (*eng_host_mix)(const float *lr, uint32_t n);         /* (LOOM_MIX_DUMP: each block's output, l r as floats, before
                                                           * the codec's scale; host.c sets it) */
static float host_lr[512];
#else
#define HOST_RENDERED(vi) ((void)0)
#define HOST_KIT_MARK(t, m) ((void)0)
#endif
volatile uint32_t eng_c2_drums;                            /* the drum voices the second core rendered (stretches) */
static int32_t ws_n = NITEM;                               /* the queue's length this stretch (synth_order) */
static volatile int32_t ws_a, ws_b;                        /* taken: by the second core (the bottom), the first (the top) */
/* the claims (spec 1.5, §5.3): a take claims k items, the rest of its track (its run) only while the unclaimed work
 * left after the claim is at least the claim's cost (U >= R, from the item costs' prefix sums); else one at a time --
 * a core near the other's end takes one voice at a time, so the meeting point can fall inside a track; a claim of
 * several that collides is retried with one, never given up whole. Each core writes its count, syncs, reads the
 * other's, as for one voice (Dekker's order above). An item's run for the second core: the items from it up to its
 * track's end (1: the track's innermost for the second core, which takes upward; in ws_q1); ws_r0[i] from i down (the
 * first core's); a kit item's run is 1. The order writes them where it lays a track's voices together (synth_order's
 * r0, r1: spec 4.7 item 3, no item's track read for them); the drums group's removal and the kit's insertion carry
 * them with their items, and ws_q1 is packed from ws_r1 after the queue's last edit, before the second core starts
 * (render_sub's prep). The item costs (ws_costs, in the queue's final order: max(1, synth_voice_cost) -- a silent
 * borrowed lead at 1, a kit item at 1) are flat prefix sums: ws_pc the first core's, ws_pre the second's checked
 * words, each read once; a track's post is not in an item's cost (wall time the race already sees; the order's track
 * total uses it only to keep heavy-post tracks off the middle).
 * The second core reads the queue once an item and checks what it reads (a word that fails its check is given
 * back; fm1_cpu1.h's check word is the job's own): ws_q1[i] holds the item and its run in its low half and their complement in
 * its high half, so a damaged word in either half shows. ws_take1k reads each word once, gives back from the first that fails
 * (or whose run is not its claim's), and hands the checked items and post flags to core2_job, which reads no queue
 * array itself */
static uint8_t ws_r0[NITEM + NDVOICE], ws_r1[NITEM + NDVOICE];     /* (ws_r1: until ws_q1's pack) */
static uint32_t ws_q1[NITEM + NDVOICE];
/* the plan the second core reads, in one word and its complement, read once a job: the queue's length (8 bits), the
 * shared kit's track (8, 0xFF none), the returns before the voices (ws_ret, 1), the kit's items (4 bits: at most
 * NDVOICE), the stretch's place in the block (ws_at, 8: the returns' offset). A word that fails the check: the second
 * core takes nothing -- the first renders it all, the returns too */
static volatile uint32_t ws_c1, ws_c1x;
_Static_assert(NDVOICE < 16 && NITEM + NDVOICE < 256, "the second core's plan word: the kit's items in 4 bits");
static int ws_q1_get(int i, int *run)                     /* ws_q1[i] read once: the item (-1 a read that fails its
                                                           * check), its run in *run */
{
    const uint32_t x = ws_q1[i];
    if ((x >> 16) != (~x & 0xFFFFu))
        return -1;
    *run = (int)(x >> 8 & 0xFFu);
    return (int)(int8_t)(x & 0xFFu);
}
/* the second core's words (render_sub's prep, after the queue's last edit): each item and its run, and their
 * complement. (out of line: inlined into render_sub, render_drums' kit loop took 4 more stack operands, 16 of 84
 * instructions against 12 of 80 -- tools/loop_census.py) */
__attribute__((noinline)) static void ws_pack(void)
{
    int i;
    for (i = 0; i < ws_n; i++) {
        const uint32_t lo = (uint32_t)(uint8_t)ws_ord[i] | (uint32_t)ws_r1[i] << 8;
        ws_q1[i] = lo | (~lo & 0xFFFFu) << 16;
    }
}
/* the queue's item costs (render_sub's prep, after the queue's last edit and before ws_pack): each item
 * max(1, synth_voice_cost) -- a borrowed silent lead (0) costs 1, a kit item (ws_ord[i] >= NITEM) 1 -- and their
 * inclusive prefix sums, pre[0..ws_n]. The first core keeps ws_pc; the second reads ws_pre, each word carried with its
 * complement and read once (a damaged word makes the claim back off to one item). A track's post is not in an item's
 * cost: wall time the race already sees (the order's track total uses it only to keep heavy-post tracks off the
 * middle) */
static uint16_t ws_pc[NITEM + NDVOICE + 1];
static volatile uint32_t ws_pre[NITEM + NDVOICE + 1];
_Static_assert((NITEM + NDVOICE) * 40 < 65536, "item-cost prefix sums fit the checked word's 16 bits");
static void ws_costs(void)
{
    int i;
    uint32_t s = 0;
    ws_pc[0] = 0;
    ws_pre[0] = (~0u & 0xFFFFu) << 16;
    for (i = 0; i < ws_n; i++) {
        int c = ws_ord[i] < NITEM ? synth_voice_cost(SY, ws_ord[i]) : 1;
        if (c < 1)
            c = 1;
        s += (uint32_t)c;
        ws_pc[i + 1] = (uint16_t)s;
        ws_pre[i + 1] = s | ((~s & 0xFFFFu) << 16);
    }
}
static int ws_pre_get(int i)
{
    const uint32_t x = ws_pre[i];
    if ((x >> 16) != (~x & 0xFFFFu))
        return -1;
    return (int)(x & 0xFFFFu);
}
/* the second core's next claim: k items, 0 none -- it[j] the checked items, post bit j: item j is its track's innermost
 * for this core (the claim's run says so) */
static int ws_take1k(int32_t qn, int32_t *cur, int8_t *it, uint32_t *post)   /* (qn: the queue's length, checked;
                                                           * *cur: the claim cursor, core2_job's own -- ws_a is written
                                                           * for the first core, never read back here) */
{
    int32_t a0 = *cur, a, k = 1, i, r = 0;
    if (a0 >= 0 && a0 < qn) {
        if (ws_q1_get(a0, &r) < 0 || r < 1 || r > qn - a0)   /* (a failed check: nothing claimed -- the first core takes
                                                           * the rest, or renders it after the wait) */
            return 0;
        k = r;
        if (k > 1) {
            const int32_t b = ws_b, r_end = qn - b;
            if (a0 + k > qn || r_end < 0 || r_end > qn) {
                k = 1;                                /* (a bad ws_b still only backs off) */
            } else {
                const int pr0 = ws_pre_get(a0), pr1 = ws_pre_get(a0 + k), pu = ws_pre_get(r_end);
                if (pr0 < 0 || pr1 < 0 || pu < 0 || pu - pr1 < pr1 - pr0)
                    k = 1;                        /* (a damaged word: one, never a wrong claim) */
            }
        }
    }
    for (;;) {
        a = a0 + k;
        ws_a = a;
        plat_cpu2_sync();
        if (a + ws_b > qn || a > qn) {                    /* (a ws_b read larger than it is only a back-off) */
            ws_a = a0;
            plat_cpu2_sync();
            if (k > 1) {                                  /* (a claim of several collided: one) */
                k = 1;
                continue;
            }
            return 0;
        }
        break;
    }
    *post = 0;
    for (i = a0; i < a; i++) {
        int ri;
        const int v = ws_q1_get(i, &ri);                  /* (read once, checked) */
        if (v < 0 || v >= NITEM + NDVOICE || ri != r - (i - a0) || (k > 1 && v >= NITEM)) {     /* (a bad read: given
                                                           * back from there, the first core renders it after the wait;
                                                           * kept, it went unrendered) */
            ws_a = i;
            plat_cpu2_sync();
            break;
        }
        it[i - a0] = (int8_t)v;
        *post |= (uint32_t)(ri == 1) << (i - a0);         /* (its run's last item: the track's innermost) */
    }
    *cur = i;
    return (int)(i - a0);
}
/* the first core's cost bound for a multi-item claim (ws_take0k): the four prefix indices in range and the work left
 * U = pre[ws_n - b0 - k] - pre[ws_a] at least the claim R = pre[p+1] - pre[p+1-k]. Out of line: inlined into
 * render_sub, the cost check raised the claim loop's stack operands (tools/loop_census.py) */
__attribute__((noinline)) static int ws_claim0_cost(int32_t b0, int32_t p, int32_t k, int32_t a0)
{
    const int32_t i0 = p + 1 - k, i1 = p + 1, i2 = ws_n - b0 - k;
    if (i0 < 0 || i1 < 0 || i1 > ws_n || i2 < 0 || i2 > ws_n || a0 < 0 || a0 > ws_n)
        return 0;
    return ws_pc[i2] - ws_pc[a0] >= ws_pc[i1] - ws_pc[i0];
}
static int ws_take0k(int32_t *top)                         /* the first core's next items (*top - k, *top], k; 0 none */
{
    int32_t b0 = ws_b, b, k = 1, p = ws_n - b0 - 1;
    if (p >= 0 && p < ws_n) {
        k = ws_r0[p];
        if (k < 1 || k > p + 1)
            k = 1;
        else if (k > 1 && !ws_claim0_cost(b0, p, k, ws_a))   /* (ws_a read once in the call: the volatile cursor) */
            k = 1;
    }
    for (;;) {
        b = b0 + k;
        ws_b = b;
        plat_cpu2_sync();
        if (ws_a + b > ws_n) {
            ws_b = b0;
            plat_cpu2_sync();
            if (k > 1) {
                k = 1;
                continue;
            }
            return 0;
        }
        break;
    }
    if (ws_ord[ws_n - b] >= NITEM) {                       /* (the kit's: the second core's, or after the wait -- a run
                                                           * of several is one track's synth voices) */
        ws_b = b0;
        plat_cpu2_sync();
        return 0;
    }
    *top = p;
    return (int)k;
}
/* (rated-320) the effects' returns, when both run a block behind (ready in fx_ret from the block's start): into the
 * second core's half before it takes voices (core2_job: the queue evens the cores out after), not after the join;
 * here on the first, into its own sinks, if the second did not (one core, or it failed). Their meters, FX 1 into FX
 * II's send there too. Integer adds (spec 1.4): the group's sum is the same whichever core added them */
static uint8_t ws_ret;                                    /* this stretch's returns go in before the voices (ret_into) */
static volatile uint8_t ws_ret_done;                      /* (the second core did them) */
static volatile uint8_t ws_ret_w;                         /* (one of them was a sound: the core that did them, before its
                                                           * ws_ret_done; read past the join) */
static uint32_t ws_at;                                    /* the stretch's place in the block (fx_ret's) */
static float ws_rg[2];                                    /* the returns' levels (their meters) */
static void ret_into(uint32_t n, uint32_t at, int core)                /* into the calling core's own integer sinks (SK_C2's on the
                                                           * second, SK_MEL's on the first): the join's sum the same */
{
    int k;
    uint32_t i;
    uint8_t w = 0;
    float *dl = core ? c2_l : mel_l, *dr = core ? c2_r : mel_r, *d2 = core ? c2_s2 : s2;
    ENG_ON_CORE(core, "ret_into");
    for (k = 0; k < 2; k++) {
        const float *rl = fx_ret[k][0] + at, *rr = fx_ret[k][1] + at;
        const int snd = meter(AUX_FX1 + k, rl, rr, ws_rg[k], ws_rg[k], n);
        w |= (uint8_t)snd;
        if (snd || ret_glide[k][0].cur != ret_glide[k][0].tgt)   /* (a silent return adds nothing: its glide alone moves) */
            add_glide_q(dl, rl, &ret_glide[k][0], n, core);
        if (snd || ret_glide[k][1].cur != ret_glide[k][1].tgt)
            add_glide_q(dr, rr, &ret_glide[k][1], n, core);
        if (snd && k == 0 && epar[AUX_FX1][TP_SEND2]) {          /* FX 1 into FX 2: the FX 1 track's second send, a sends
                                                           * contribution (FQ_SND) */
            const float sd = (float)epar[AUX_FX1][TP_SEND2] * (1.0f / 127.0f) * 0.5f * FQ_ONE(FQ_SND);
            fq_rng_t q = {0, 0};
            for (i = 0; i < n; i++)
                fq_put(&d2[i], (rl[i] + rr[i]) * sd, &q);
            fq_rng_end(&q, core);
            FQ_PEAK(FQK_RET_SND, fq_rng_peak(&q, FQ_SND));
        }
    }
    ws_ret_w = w;
}
/* the shared kit's sum, bus filter and two slots on the second core (ws_bus2), once it rendered every kit voice it took
 * and the first core's part is done (ws_d0done); else nothing, and the first does them after the join */
static int kit_post2(int dt, uint32_t any, uint32_t n, int kn, int32_t cur)   /* 1: posted (cur: core2_job's cursor) */
{
    plat_cpu2_sync();
    if (ws_d0done != WS_YES || cur < kn)                  /* (every kit voice here, the first core's part done) */
        return 0;
    kit_join(n);
    drumline_bus(DL(dt), (ws_d0any | any) & 0x7FFFFFFFu, tl, tr, ts1, ts2, n);
    synth_kit_slots(SY, dt, tl, tr, 0, (int)n);           /* (its two slots: the shared kit's, on the second core) */
    ws_bus2 = 1;                                          /* (for the first core: this core keeps its own, bus2) */
#ifdef PLAT_HOST
    eng_c2_bus2++;
#endif
    return 1;
}
static void drum_post(int t, uint32_t n, int core);   /* (drum_slots' and dg_post's, above the definition) */
static void drum_slots(int t, uint32_t n);            /* (dg_post's, above the definition) */
/* the shared kit's post on the second core (data-centric render spec 4.7 item 7), once the first core's drums group is in
 * (ws_dgdone, stored after its loop): the drums' float sum keeps its data's order -- the unshared kits, the click, the
 * drums group's tracks, the shared kit's post. Polled after each claim and at this job's end, never spun on: still down,
 * the first core posts it after the wait, as today (ws_kpost2 0). Its tap: this core's store, synth_tap[1] (c2_trk),
 * zeroed here when this core took no synth voice -- core2_job's first take zeroes it otherwise */
static int dg_post(int dt, uint32_t n)                    /* 1: posted */
{
    ENG_ON_CORE(1, "the second core's kit post (dg_post)");
    plat_cpu2_sync();
    if (ws_dgdone != WS_YES)
        return 0;
#if TRK_TAP
    if (synth_tap[1].p && !c2_tapped) {
        for (uint32_t i = 0; i < n * NTRK; i++)
            synth_tap[1].p[i] = 0;
        c2_tapped = 1;                                /* (for the first core: it adds c2_trk in, tap_c2) */
    }
#endif
    drum_post(dt, n, 1);                              /* (its two slots already ran: kit_post2) */
    ws_kpost2 = 1;
#ifdef PLAT_HOST
    eng_kpost2++;
#endif
    return 1;
}
#ifdef PLAT_HOST
void (*const eng_c2_voices)(uint32_t) = core2_job;
#endif
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
static void render_kit_item(int vi, uint32_t n);
/* (LOOM_WRONG_SINK=1) the sink a posting take is handed: the first one SK_MEL, once, else k */
static const fq_sink_t *eng_host_sink_plant(const fq_sink_t *k, uint32_t posts)
{
    if (!eng_host_wrong_sink || !posts)
        return k;
    eng_host_wrong_sink = 0;
    return &SK_MEL;
}
#define HOST_SINK_PLANT(k, posts) eng_host_sink_plant((k), (posts))
#else
#define HOST_SINK_PLANT(k, posts) (k)
#endif
static void core2_job(uint32_t arg)
{
    uint32_t n = arg & 0xFFu ? arg & 0xFFu : 256u, pt = plat_cycles(), p0 = pt;   /* (the clock: a timer both cores read) */
    int vi, k, j;
    int8_t it[NITEM + NDVOICE];                           /* (the claim's items, as ws_take1k checked them) */
    int32_t cur = 0;                                      /* (the claim cursor: ws_a is 0 from the prep, and this core is
                                                           * its only writer -- it never reads it back from shared RAM) */
    int bus2 = 0;                                         /* (ws_bus2 as this core wrote it: never read back) */
    int kposted = 0;                                      /* (ws_kpost2: the kit's post ran here, once) */
    uint32_t post;
    const uint32_t c1 = ws_c1, ok = c1 == ~ws_c1x;       /* (the plan, read once and checked) */
    const int32_t qn = ok ? (int32_t)(c1 & 0xFFu) : 0;
    const int dt = ok && (c1 >> 8 & 0xFFu) < NTRK ? (int)(c1 >> 8 & 0xFFu) : -1;
    const int ret = ok && (c1 >> 16 & 1u), kn = ok ? (int)(c1 >> 17 & 0xFu) : NITEM + NDVOICE;
    const uint32_t at = c1 >> 21 & 0xFFu;                 /* (the stretch's place in the block: the returns') */
    uint32_t any = 0, kd = 0, b = TL_B1();
    tl_cur[b + TL_C1A] = p0;
    if (ok && (fx_lag_on[0] || fx_lag_on[1]))             /* (the lagged sends' pieces due this stretch, before ret_into
                                                           * reads fx_ret; a damaged plan word runs none) */
        fx_ensure_timed(at + n > snd_n ? snd_n : at + n);
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    if (eng_host_wrong_core) {                            /* (LOOM_WRONG_CORE=1: a stage named for the first core, here --
                                                           * ENG_ON_CORE aborts at its head) */
        eng_host_wrong_core = 0;
        ret_into(n, at, 0);
    }
#endif
    zero4(c2_l, c2_r, c2_s1, c2_s2, n);
#if TRK_TAP
    c2_tapped = 0;
#endif
    if (ret) {                                            /* the returns first: ready, and the voices' queue
                                                           * evens the cores out after them */
        ret_into(n, at, 1);
        plat_cpu2_sync();
        ws_ret_done = 1;
    }
    if (dt >= 0)                                          /* (d2_* zeroed in the prep: render_sub) */
        any = 1u << 31;
    while ((k = ws_take1k(qn, &cur, it, &post)) > 0) {
        for (j = 0; j < k; j++) {
            vi = it[j];                                   /* (the claim's checked items, never ws_ord again) */
#ifdef PLAT_HOST
            /* (the test's lost item: a synth voice taken, never rendered -- one whose take does not post, so its
             * track's other voices still are: a voice's sound lost; the test's double: one rendered twice into its
             * pair) */
            if (eng_host_fault && vi < NITEM && !host_faulted && !(post >> j & 1u)) {
                host_faulted = 1;
                if (eng_host_fault == 2)
                    continue;
                HOST_RENDERED(vi);
                synth_take_voice(SY, ENG_CORE(1, "core2_job's take (LOOM_C2_FAULT)"), vi, &SK_C2, n, 0);
            }
#endif
            HOST_RENDERED(vi);
            if (vi < NITEM) {
#if TRK_TAP
                if (synth_tap[1].p && !c2_tapped) {
                    for (uint32_t i = 0; i < n * NTRK; i++)
                        synth_tap[1].p[i] = 0;
                    c2_tapped = 1;                    /* (also what the first core reads: this one reads its own) */
                }
#endif
                synth_take_voice(SY, ENG_CORE(1, "core2_job's take"), vi, HOST_SINK_PLANT(&SK_C2, post >> j & 1u), n,
                                 (int)(post >> j & 1u));   /* (its track's innermost: posted) */
            }
            else if (any) {
                HOST_KIT_MARK(dt, 1u << (vi - NITEM));
                any |= drumline_render_mask(DL(dt), 1u << (vi - NITEM), d2_l, d2_r, d2_s1, d2_s2, 0, n);
                eng_c2_drums++;
                kd++;
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
                if (eng_host_kit_twice) {                 /* (LOOM_KIT_TWICE=1: the voice again, the first core's kit
                                                           * render's path -- its mark aborts) */
                    eng_host_kit_twice = 0;
                    render_kit_item(vi, n);
                }
#endif
            }
        }
        if (any && !bus2 && cur >= kn)                    /* (its kit voices done: the post as soon as the first core's part
                                                           * is, before the next claim -- the queue then evens the cores out
                                                           * around the slots, where at the queue's end the first waited
                                                           * for them whole) */
            bus2 = kit_post2(dt, any, n, kn, cur);
        if (bus2 && !kposted)                             /* (the kit's post: once the first core's drums group is in,
                                                           * polled after each claim, never spun on) */
            kposted = dg_post(dt, n);
    }
    if (any && !bus2)
        bus2 = kit_post2(dt, any, n, kn, cur);
    if (bus2 && !kposted)
        kposted = dg_post(dt, n);
    tl_cur[b + TL_C1B] = plat_cycles();
    tl_cur[b + TL_N2] |= kd << 16;
    ws_d2any = any;
    PROF_ADD(PR_SYNTH1, pt);
    c2_took = plat_cycles() - p0;
}

/* (the host's load model's estimate of the split, app/host.c load_model; the FM-1 shares the voices out as the cores
 * go: render_sub) where the pool splits between the cores: the second renders voices [0, k), the first [k, NITEM) and
 * the drum tracks, so k evens the two out. A free voice is the lowest one (synth.c find_voice): with a
 * fixed half, eight voices or fewer all landed on the second core while the first waited (and the
 * overload guard's eight did too). The cost in rough units: a synth voice 4 (brocade's more, by its saws,
 * and cane's bell about one and a quarter: synth_voice_cost), a drum voice 2, a drum track's own filter and mix 1 (tests/host: ~180, ~95 and ~50
 * instructions a sample). Of the k that
 * do best, the one nearest the middle (the old fixed split). The same k with one core or two: the
 * samples stay the same either way (only the order of the halves' sum depends on k). */
static uint8_t split_units[2], split_blk[4], split_last[3];   /* (the profiler: the block's first stretch's voices taken
                                                              * by the second core and the first, late; its last's) */
static int kit_units(int t)                            /* a kit's live slots: each told an effect whose mix is not 0 (the stretch's
                                                        * synth_kit_set, before the split: ins_tell's rule is not re-derived) */
{
    int w, n = 0;
    for (w = 0; w < 2; w++)
        n += efx_slot_ef(synth_slot(SY, t, w)) != EF_OFF;
    return n;
}
static uint32_t split_at(int extra2, int top)          /* voices [0, top) shared out: the second core's [0, k) */
{
    int pre[NITEM + 1], i, k, t, drum = 0, best = top / 2, cost = 1 << 30;
    for (t = 0; t < NTRK; t++)
        if (eng_drum[t]) {
            int nv = drumline_voices(DL(t));
            if (nv)
                drum += 1 + 2 * nv + kit_units(t);   /* (+ its live slots) */
        }
    pre[0] = 0;
    for (i = 0; i < top; i++)
        pre[i + 1] = pre[i] + synth_voice_cost(SY, i);
    for (k = 0; k <= top; k++) {
        int a = pre[k] + extra2, b = pre[top] - pre[k] + drum, c = a > b ? a : b;
        int dk = k > top / 2 ? k - top / 2 : top / 2 - k, db = best > top / 2 ? best - top / 2 : top / 2 - best;
        if (c < cost || (c == cost && dk < db)) {
            cost = c;
            best = k;
            split_units[0] = (uint8_t)(b > 255 ? 255 : b);   /* (the profiler: the first core's, the second's) */
            split_units[1] = (uint8_t)(a > 255 ? 255 : a < 0 ? 0 : a);
        }
    }
    return (uint32_t)best;
}

__attribute__((noinline)) static void add_in(float *restrict dst, const float *restrict src, uint32_t n)
{
    uint32_t k;
    for (k = n >> 2; k; k--, dst += 4, src += 4) {
        const float a = dst[0] + src[0], b = dst[1] + src[1], c = dst[2] + src[2], d = dst[3] + src[3];
        dst[0] = a;
        dst[1] = b;
        dst[2] = c;
        dst[3] = d;
    }
    for (n &= 3u; n; n--)
        *dst++ += *src++;
}
/* the stretch's sends (s1, s2) copied to a and b, four samples a turn: exactly n, as what snd_acc holds past the last
 * stretch may be read (fx_begin_block's tail) */
__attribute__((noinline)) static void gather(float *restrict a, float *restrict b, uint32_t n)
{
    const float *p = s1, *q = s2;
    uint32_t k;
    for (k = n >> 2; k; k--, a += 4, b += 4, p += 4, q += 4) {
        a[0] = p[0];
        a[1] = p[1];
        a[2] = p[2];
        a[3] = p[3];
        b[0] = q[0];
        b[1] = q[1];
        b[2] = q[2];
        b[3] = q[3];
    }
    for (n &= 3u; n; n--) {
        *a++ = *p++;
        *b++ = *q++;
    }
}
/* the shared kit's two parts summed (tl .. += d2_*, either core: kit_post2 or render_sub): the four add_in in one
 * pass, the same float add a cell (data-centric render Task 19b: 17 instructions a sample where four add_in were 20) */
__attribute__((noinline)) static void kit_join(uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        tl[i] += d2_l[i];
        tr[i] += d2_r[i];
        ts1[i] += d2_s1[i];
        ts2[i] += d2_s2[i];
    }
}
/* the melodic group's join and its one settle (spec 1.4), one pass: the second core's sinks added into the first's,
 * an integer add (the same sum in any order), each cell then converted to float -- mel_* at FQ_GRP, s1 / s2 at FQ_SND.
 * d: no group filter this stretch, so the drums' sends (dsn*) are added in the same pass, after the settle, as add_in
 * did after the filters (the same float sum: s + dsn). Fused, the cells are read once (data-centric render Task 19b:
 * the join, four settles and two adds were seven passes, 47 instructions a sample), with one taken branch a sample */
__attribute__((noinline)) static void grp_settle(uint32_t n, int d)
{
    fq_settle_join4(mel_l, mel_r, s1, s2, c2_l, c2_r, c2_s1, c2_s2, d ? dsn1 : 0, d ? dsn2 : 0, FQ_GRP, FQ_SND, n);
}

/* the metronome: a short sine tick on the beat (higher on the bar), into the percussion group; the
 * sequencer says when (the sink's metro) */
static __attribute__((noinline)) void metro_click(uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n && metro_left; i++, metro_left--) {
        float env = (float)metro_left * (1.0f / 1800.0f), v = qm_sin_turns(metro_ph) * env * env * 0.5f;
        metro_ph += metro_inc;
        if (metro_ph >= 1.0f)
            metro_ph -= 1.0f;
        perc_l[i] += v;
        perc_r[i] += v;
    }
}
static void metro_tick(uint32_t n)
{
    if (metro_left)
        metro_click(n);
}

#ifdef PLAT_HOST
#define HOST_ON(b) (synth_host_solo >> (b) & 1u)  /* the host's stems (host.c LOOM_SOLO) */
#else
#define HOST_ON(b) 1
#endif
/* one stretch: the upper half of the voices and the drumlines here while the second core renders the
 * lower half; then the halves are summed in the order one core always used, the FX tracks, the master */
/* a kit whose slot hears the kicks (landing 4's rumble; efx_hears) gets the feed, in the first core's pair, and is never
 * the shared kit: the feed is one buffer, and a second on the second core would be a second pair to clear and sum; the
 * queue still evens the cores with the synth voices (spec 4) */
static uint32_t kit_fed;                                   /* the kits render_drums gave the feed this block (drum_slots reads it) */
static int kit_hears(int t)
{
    return synth_kit_hears(SY, t);
}
static void render_kit_item(int vi, uint32_t n)           /* a queue's kit item, the first core: the shared kit's, into
                                                           * d2_*, its shareable voices' sum, in voice order after what the
                                                           * second core rendered there */
{
    HOST_RENDERED(vi);
    if (vi >= NITEM && ws_dt >= 0) {
        HOST_KIT_MARK(ws_dt, 1u << (vi - NITEM));
        ws_d0any |= drumline_render_mask(DL(ws_dt), 1u << (vi - NITEM), d2_l, d2_r, d2_s1, d2_s2, 0, n);
    }
}
static void drum_gains(int t, float *g, float *dry, float *gl, float *gr)   /* a kit's level, its pair's (dry) and pan */
{
    *g = perf_mute[t] || !HOST_ON(t) ? 0.0f : tp_level_gain(epar[t][TP_LEVEL]);
    *dry = eng_amix[t] == AMIX_WET ? 0.0f : *g;          /* (wet only: its pair off, its sends and the tap at its level) */
    pan_gains(epar[t][TP_PAN] + perf_pan[t], gl, gr);
}
static void render_drums(uint32_t n)                    /* the drum tracks (the first core's: render_sub) */
{
    int t;
    PROF_T(pd);
    kit_fed = 0;
    for (t = 0; t < NTRK; t++) {
        uint32_t pt1;
        if (!eng_drum[t] || t == ws_dt)
            continue;
        if (!synth_kit_ring(SY, t, drumline_sounding(DL(t)), (int)n)) {  /* (sounding, or its slots still ring) */
            float g, dry, gl, gr;                       /* skipped: its glides sit at their targets, so the first hit after a
                                                         * level, pan, punch or wet-only change is not passed over a glide */
            drum_gains(t, &g, &dry, &gl, &gr);
            trk_glide[t][GL_L].cur = trk_glide[t][GL_L].tgt = dry * gl;
            trk_glide[t][GL_R].cur = trk_glide[t][GL_R].tgt = dry * gr;
            trk_glide[t][GL_SEND].cur = trk_glide[t][GL_SEND].tgt = g;
            continue;
        }
        pt1 = plat_cycles();
        zero4(tl, tr, ts1, ts2, n);
        HOST_KIT_MARK(t, ~0u);                          /* (drumline_render, below: every voice) */
        if (kit_hears(t)) {
            float *tk = synth_kit_scratch(SY);
            zerof(tk, n);
            kit_fed |= 1u << t;
            drumline_render(DL(t), tl, tr, ts1, ts2, tk, n);
        }
        else
            drumline_render(DL(t), tl, tr, ts1, ts2, 0, n);
        drum_slots(t, n);
        eng_prof_drum[t] += plat_cycles() - pt1;
    }
    if (ws_dt >= 0) {                                   /* the shared kit last (its sum finished after the voices: tl ..
                                                         * kept till then): its voices the second core may not take */
        synth_kit_ring(SY, ws_dt, 1, (int)n);           /* (sounding by construction: drumline_shareable is a subset of its
                                                         * sounding voices, picked before the second core started; reading
                                                         * drumline_sounding here would race that core, spec 3. It arms the hold) */
        zero4(tl, tr, ts1, ts2, n);
        HOST_KIT_MARK(ws_dt, ~ws_dmask);
        ws_d0any = drumline_render_mask(DL(ws_dt), ~ws_dmask, tl, tr, ts1, ts2, 0, n);
        plat_cpu2_sync();
        ws_d0done = WS_YES;
        plat_cpu2_sync();
    }
    if (!gf_d)                                          /* (the drums' filter on: the click joins after it, render_sub) */
        metro_tick(n);
    PROF_ADD(PR_DRUM, pd);
}
/* the first core's kit post: its two slots, after its bus filter (the kicks' feed, if render_drums made one, in the
 * first core's pair), then its post. Out of drum_post: a scratch use there would be reachable from the second core's
 * post (dg_post -> drum_post, and c2_late and fx_done before the join: tools/lint_split_ready.py), and out of
 * render_drums' loop, whose register pressure the feed's three terms cost (the kit's post here, a stretch a kit) */
static void drum_slots(int t, uint32_t n)
{
    synth_kit_slots(SY, t, tl, tr, kit_fed >> t & 1u ? synth_kit_scratch(SY) : 0, (int)n);
    drum_post(t, n, 0);
}
static void drum_post(int t, uint32_t n, int core)      /* a kit's sum (tl ..) into the groups: level, pan, sends, meter,
                                                       * and its tap into the posting core's sink (core: whose dsn_w and
                                                       * whose synth_tap it writes -- the first's here or after the
                                                       * wait, the second's in dg_post). Nothing of the first core's
                                                       * pair here: the second core's post must reach no drums'
                                                       * scratch (lint_split_ready), so the slots are drum_slots',
                                                       * the first core's alone */
{
    float g, gl, gr, dry;
    {
        drum_gains(t, &g, &dry, &gl, &gr);
        glide_set(&trk_glide[t][GL_L], dry * gl);
        glide_set(&trk_glide[t][GL_R], dry * gr);
#if TRK_TAP
        if (synth_tap[core].p)
            tap_drum(&synth_tap[core], t, tl, tr, trk_glide[t][GL_SEND].cur < 0.0f ? g : trk_glide[t][GL_SEND].cur, g, n);
#endif
        glide_set(&trk_glide[t][GL_SEND], g);
        dsn_w[core] |= (uint8_t)(trk_glide[t][GL_SEND].cur != 0.0f || trk_glide[t][GL_SEND].tgt != 0.0f);   /* (add_glide adds
                                                         * but at a glide resting at 0) */
        add_glide4(perc_l, perc_r, dsn1, dsn2, tl, tr, ts1, ts2, &trk_glide[t][GL_L], &trk_glide[t][GL_R],
                   &trk_glide[t][GL_SEND], n);
        meter(t, tl, tr, g * gl, g * gr, n);
    }
}
/* the second core was still at the effects when the voices started: has it taken them (c2_chain), or is it free
 * without them (then the slot is cleared and its job started here)? -> still late (neither yet) */
static int c2_late(uint32_t arg, int *on2)
{
    plat_cpu2_sync();
    if (c2_chained) {                                     /* it went on to the voices by itself */
        *on2 = 1;
        return 0;
    }
    if (plat_cpu2_busy())
        return 1;
    c2_chain = 0;                                         /* done before it saw the slot (it no longer reads it) */
    plat_cpu2_sync();
    if (c2_chained) {
        *on2 = 1;
        return 0;
    }
    fx_done();
    c2_tail = 0;
    *on2 = c2_run ? c2_run(core2_job, arg | 0x100u) : 0;
    return 0;
}
#if FM1B_BT_AUDIO
/* (local fork, rated-320 2026-11-04) the Bluetooth audio's encode (the last block's: fm1-base bt_handoff.h, any time in
 * the render), on the second core where it is idle: after a stretch's master when another stretch follows (the gap
 * while this core fires the next stretch's events and prepares it), else once the block's last stretch is joined,
 * beside this core's master, look-ahead and output. Joined before the render returns (bh_put's one buffer, the flash's
 * rule: no job outlives the render); not taken (a failure), bh_put encodes it on this core. bta_due: not yet this block */
static uint8_t bta_c2, bta_due;
static void bta_enc(void)
{
    uint32_t pt = plat_cycles();
    tl_cur[TL_BTA] = pt;
    plat_bta_encode();
    TL_AT(TL_BTB);
    PROF_ADD(PR_BTA, pt);
}
static void bta_job(uint32_t arg)
{
    (void)arg;
    bta_enc();
}
#else
#define bta_c2 0
#endif
/* the master on a stretch, on the second core (mst_at, mst_k: where in the block, how long); arg 1: the encode after it
 * (mst_ran 2 once the master is done: mst_finish waits for that alone), then the next stretch's voices if they were left
 * for it meanwhile (c2_chain, as after the effects': c2_tail) */
static uint32_t mst_at, mst_k;
static volatile uint8_t mst_ran;
static void mst_job(uint32_t arg)
{
    uint32_t pm = plat_cycles();
    const uint32_t b = TL_B1();
    mst_ran = 1;
    tl_cur[b + TL_MA] = pm;
    MST_RUN(MST, perc_l, perc_r, mel_l, mel_r, mix_l + mst_at, mix_r + mst_at, mst_k);
    TL_AT(b + TL_MB);
    PROF_ADD(PR_MST, pm);
#if FM1B_BT_AUDIO
    if (arg & 1u) {
        uint32_t a;
        plat_cpu2_sync();
        mst_ran = 2;
        plat_cpu2_sync();
        bta_enc();
        plat_cpu2_sync();
        a = c2_chain;
        if (a) {
            C2_POINT();                                   /* (the window: the slot read, the flag not yet set) */
            c2_chain = 0;
            c2_chained = 1;
            plat_cpu2_sync();
            core2_job(a);
        }
    }
#endif
}
#ifdef PLAT_HOST
void (*const eng_c2_master)(uint32_t) = mst_job;
void (*const eng_c2_fx)(uint32_t) = fx_job_timed;
#if FM1B_BT_AUDIO
void (*const eng_c2_bta)(uint32_t) = bta_job;
#endif
#endif
/* no second core for it: the first runs the master */
static __attribute__((noinline)) void mst_here(uint32_t done, uint32_t k)
{
    PROF_T(pm);
    MST_RUN(MST, perc_l, perc_r, mel_l, mel_r, mix_l + done, mix_r + done, k);
    PROF_ADD(PR_MST, pm);
}
/* the n writes held while the master ran */
static __attribute__((noinline)) void mst_writes(uint32_t n)
{
    uint32_t k;
    uint8_t slot = 0;
    for (k = 0; k < n; k++) {                          /* the writes held meanwhile, in event order */
        if (mq[k].kind == MQ_KEY)
            master_key(MST, mq[k].a, mq[k].b, mq[k].c);
        else {
            master_set(MST, mq[k].a, mq[k].b);
            lift_due = 1;
            slot |= mst_slot_par(mq[k].a);
        }
    }
    mq_n = 0;
    if (slot)                                             /* (Master FX's: its slot once for the lot) */
        mst_slot_set();
}
static void mst_finish(void)
{
    if (!mst_pend)
        return;
    mst_pend = 0;
    if (c2_tail) {                                        /* the master alone (the encode goes on) */
        PROF_T(pw);
        while (mst_ran != 2 && plat_cpu2_busy())
            ;
        plat_cpu2_sync();
        if (mst_ran != 2) {                               /* (failed, or done between the two looks) */
            c2_tail = 0;
            if (c2_wait() && !mst_ran)
                mst_here(mst_at, mst_k);
        }
        PROF_ADD(PR_WAIT, pw);
    } else if (c2_wait() && !mst_ran)                     /* (the second core failed before it began: here) */
        mst_here(mst_at, mst_k);
    if (mq_n)
        mst_writes(mq_n);
}
/* a stretch shorter than this shares no kit (render_sub): unit 1's worst blocks' short first stretches were 8 to 83
 * frames, their long ones 173 to 248 (harbor, with and without the kit's drive and plate); half a block sits between
 * the two */
#define KIT_SHARE_N 128u

/* the drums group's tracks this stretch (render_sub): the tracks whose voices were in ws_ord, taken out of it -- their
 * voices out of the cores' queue, the others' runs standing -- and listed one an entry, in their lead's index order (a
 * track's first voice by index), whatever the queue's: the host's synth_order. They add in float into perc_* and dsn*,
 * so the order is the sum's; the device's queue follows cost_m, a clock value (data-centric render spec 1.3, 4.5b 1).
 * Out of line for the prep's register pressure (one call a stretch, the census's kit set-up loop beside it) */
static uint32_t dg_mask(void)                     /* the synth tracks in the drums group (seq: Play 2's GROUP), a bit
                                                       * a track: synth_order keeps them out of its lanes' totals */
{
    uint32_t dm = 0;
    int t;
    for (t = 0; t < NTRK; t++)
        dm |= (uint32_t)(!eng_drum[t] && seq_is_perc(&seq, t)) << t;
    return dm;
}
static __attribute__((noinline)) void dg_group(uint32_t dm)
{
    uint32_t dv = 0;
    uint8_t dg_vt[NITEM];                             /* (each voice's track, read once) */
    int i, k;
    for (i = k = 0; i < ws_n; i++) {                  /* their voices out of the cores' queue: the first core's, before the
                                                       * kit's voices are put in */
        const int vt = synth_voice_grp(SY, ws_ord[i]);
        if (vt >= 0 && vt < NTRK && (dm >> vt & 1u)) {
            dv |= 1u << ws_ord[i];
            dg_vt[ws_ord[i]] = (uint8_t)vt;
        } else {                                      /* (a whole track out: the others' runs stand) */
            ws_ord[k] = ws_ord[i];
            ws_r0[k] = ws_r0[i];
            ws_r1[k++] = ws_r1[i];
        }
    }
    ws_n = k;                                         /* (the queue's new length) */
    for (i = 0; dv; i++)                              /* each track once, in its lead's index order */
        if (dv >> i & 1u) {
            const int vt = dg_vt[i];
            dg_trk[dg_n++] = (int8_t)vt;
            for (k = i; k < NITEM; k++)
                if ((dv >> k & 1u) && dg_vt[k] == vt)
                    dv &= ~(1u << k);
        }
}
/* the song's place, sixteenths (the gate's and jet's: dsp/efx.h efx_song), and its increment a frame, for the stretch
 * about to render: LOOM d3c06339's song_place, its role and name, ours read at every stretch (spec 2026-12-16 1.2), not
 * once a block. Called before each render_sub with the sequencer's (seq_song_six, seq_song_inc: seq.c's rules, the
 * engine computes neither) -- live where it stands at the stretch's first frame, with the look-ahead from the cut that
 * captured it there (la_place). A -1 (no transport clock) leaves the place running on from the last stretch (render_sub's
 * end) at the increment given, the tempo's. Upstream's rewind of a look-ahead block (six - n * inc) and its step to
 * step_tick - 1 at each sixteenth of a followed clock are not taken: the cut is the place itself, and a followed clock's
 * place is the transport's (seq_song_six) */
static float song_six, song_inc = EFX_SONG_INC0;   /* (the feed's boot increment, never 0: dsp/efx.c efx_song_inc) */
#ifdef PLAT_HOST
static uint32_t host_frame;                               /* (LOOM_SONG_LOG's frames: the blocks' so far) */
static uint8_t host_song_t;                               /* (and whether the stretch's place is the transport's) */
void (*eng_host_song)(uint32_t frame, float six, float inc, int transport);   /* (host.c LOOM_SONG_LOG: each
                                                           * stretch's place) */
#endif
static void song_place(float six, float inc)
{
    if (six >= 0.0f)
        song_six = six;
    song_inc = inc;
#ifdef PLAT_HOST
    host_song_t = six >= 0.0f;
#endif
}
#ifdef PLAT_HOST
static void host_sinks_zero(uint32_t n)                   /* (the settle left out: every sink must hold its zeroing) */
{
    const float *const b[8] = {mel_l, mel_r, s1, s2, c2_l, c2_r, c2_s1, c2_s2};
    int k;
    for (k = 0; k < 8; k++)
        for (uint32_t i = 0; i < n; i++)
            if (fq_get(&b[k][i])) {
                fprintf(stderr, "engine: sink %d holds something in a stretch that settles nothing\n", k);
                abort();
            }
}
#endif
static void render_sub(uint32_t n, uint32_t at, int last)
{
    uint32_t arg = n & 0xFFu, pt, ps;
    int on2 = 0, t, k, i, late, late_at0, kn = 0, share, h0, h1, w2 = 0, waited = 0;
    int32_t p;
    const uint32_t due = last ? snd_n : (at + n > snd_n ? snd_n : at + n);   /* (the fx job's due: the last stretch's is
                                                           * snd_n, so end() runs before the block ends) */
#ifdef PLAT_HOST
    int st;
#endif
    PROF_T(pp);
    eng_prof[PR_SUBS]++;
    tl_b = TL_HEAD + (tl_s < TL_S ? tl_s : TL_S - 1) * TL_W;   /* (past TL_S: the last slot, the block's last stretch) */
    tl_s++;
    for (i = 0; i < TL_W; i++)
        tl_cur[tl_b + i] = 0;
    tl_cur[tl_b + TL_SA] = pp;
    efx_song_set(song_six, song_inc);                     /* the stretch's place: one writer, before the second core is
                                                           * handed the stretch (core2_job, below); the master reads it
                                                           * after this returns, and mst_finish precedes the next write */
#ifdef PLAT_HOST
    if (eng_host_song)
        eng_host_song(host_frame + at, song_six, song_inc, host_song_t);
#endif
    dsn1 = mix_l + at;                                    /* (the drums' sends: their own, float, whatever the filters) */
    dsn2 = mix_r + at;
    zero4(perc_l, perc_r, mel_l, mel_r, n);
    zero4(s1, s2, dsn1, dsn2, n);
    dsn_w[0] = dsn_w[1] = 0;
    gf_d = gf_m = 0;
    if (master_mf_busy(MST)) {                            /* (all off: no call into the flash) */
        gf_d = (uint8_t)master_group_on(MST, MF_DRUMS);
        gf_m = (uint8_t)master_group_on(MST, MF_MEL);
    }
    perf_tick(n);
    TL_AT(tl_b + TL_PA);
#if TRK_TAP
    tap_set(n, at);                                       /* the USB audio input's tracks: this stretch's sinks */
#endif
    if (lift_due)
        lift_tell();
    synth_prepare(SY, n);                                 /* the shared per-chunk values, before either core renders */
    for (t = 0; t < NTRK; t++)                            /* a kit's two slots: told here, once a stretch, from the engine's copy
                                                           * (synth_prepare leaves them; before the shared-kit choice and either
                                                           * core, as it tells a synth track's) */
        if (epar[t][TP_ENGINE] == EG_DRUMLINE) {
            if (ppar[t][TP_ENGINE] != EG_DRUMLINE)  /* (a kind change whose C_ALL has not reached this block's interrupt:
                                                     * the slots told below are the old kit's, after synth_prepare derived
                                                     * the new kind's -- its key must not keep that derive as current) */
                synth_slots_kit(SY, t);
            if (eng_drum[t]) {
                const uint32_t mx = eng_amix[t];
                synth_kit_set(SY, t, epar[t], ppar[t]);   /* (its locks, and its own bytes: the phaser's STYLE, SYNC) */
                drumline_amute(DL(t), eng_akeys[t] | (mx == AMIX_MUTE ? DL_KEYS_ALL : 0u));   /* (the keys muted at the mixer,
                                                          * told to the unit once a stretch, before either core renders its
                                                          * keys: a kit muted there mutes all eleven, so they fade before
                                                          * its slots and the slots ring out as a synth track's do -- the
                                                          * level g below stays the punch's and the host's) */
            }
            else {                                        /* a kit with no unit renders nothing: its slots hold nothing */
                static const uint8_t none[4] = {0, 0, 0, 0};
                efx_slot_t *a = synth_slot(SY, t, 0), *b = synth_slot(SY, t, 1);
                efx_slot_set(a, EF_OFF, 0, none);
                efx_slot_set(b, EF_OFF, 0, none);
                efx_slot_extras(b, none);
                efx_slot_free(b);
            }
        }
    TL_AT(tl_b + TL_PB);
    {
        const uint32_t dm = dg_mask();
        ws_n = synth_order(SY, ws_ord, ws_r0, ws_r1, dm);  /* (the queue and each item's runs) */
        synth_idle(SY, ws_ord, ws_n, n);                   /* (the silent voices: moved on here, not taken) */
        dg_n = 0;
        if (dm)
            dg_group(dm);                                  /* (the drums group's tracks out of the voices' queue: none,
                                                            * no loop over it, no cost unused) */
    }
    TL_AT(tl_b + TL_PC);
    ws_dt = -1;                                           /* the kit with the most voices to share, at the queue's bottom */
    share = n >= KIT_SHARE_N;                             /* (from the stretch's frames alone, data-centric render spec
                                                           * 1.3: whether a kit is shared decides its float sum's order and
                                                           * where it posts into the drums' group, so it must read data, not
                                                           * whether the second core is still busy. A short stretch's kit
                                                           * voices would wait for the second core there while the first,
                                                           * done, waited for them -- unit 1's worst blocks, 9 to 13 points
                                                           * in their short first stretch, the second still at the effects'
                                                           * job. A short stretch with the second core free used to share:
                                                           * in the recorded slowest blocks (step 3's unit session and the
                                                           * POC rounds, ~1,750 shared stretches) 13 did, all long_exp's
                                                           * second stretches of 83 to 126 frames, none in a run's slowest
                                                           * window; those now render their kit whole in render_drums,
                                                           * slots included, on the first core -- a load change read at the
                                                           * plan's Task 19 (Review Focus 6). A long stretch shares: the
                                                           * synth items cover the second core's lateness there, and
                                                           * unshared in every block's first stretch the kit cost ~1 point
                                                           * of mean) */
#ifdef PLAT_HOST
    eng_kit_short += !share;
#endif
    for (t = 0, k = 0; t < NTRK && share; t++)
        if (eng_drum[t] && !kit_hears(t)) {
            uint32_t m = drumline_shareable(DL(t));
            int c = 0;
            for (i = 0; i < NDVOICE; i++)
                c += (int)(m >> i & 1u);
            if (c > k)
                k = c, ws_dt = (int8_t)t, ws_dmask = m;
        }
    if (ws_dt >= 0) {
        for (i = ws_n - 1; i >= 0; i--) {
            ws_ord[i + k] = ws_ord[i];
            ws_r0[i + k] = ws_r0[i];
            ws_r1[i + k] = ws_r1[i];
        }
        for (i = 0, k = 0; i < NDVOICE; i++)
            if (ws_dmask >> i & 1u) {
                ws_r0[k] = ws_r1[k] = 1;                  /* (a kit item's run: 1) */
                ws_ord[k++] = (int8_t)(NITEM + i);
            }
        ws_n += k;
        kn = k;
        zero4(d2_l, d2_r, d2_s1, d2_s2, n);               /* (the shareable voices' sum, whichever core renders them:
                                                           * here, before either core, as core2_job may not run) */
    }
    ws_costs();                                            /* (the queue's item costs and prefix sums: before ws_pack and the
                                                           * second core's words) */
    ws_pack();                                            /* (the queue's last edit done: the second core's words) */
    ws_d2any = 0;
    ws_ret = (uint8_t)(fx_lag_on[0] && fx_lag_on[1] && !gf_m);   /* (a melodic filter: the returns join after it, on the first core) */
    ws_ret_done = 0;
    ws_at = at;
    if (ws_ret)
        for (k = 0; k < 2; k++) {
            ws_rg[k] = HOST_ON(8 + k) ? tp_level_gain(epar[AUX_FX1 + k][TP_LEVEL]) : 0.0f;
            glide_set(&ret_glide[k][0], ws_rg[k]);
            glide_set(&ret_glide[k][1], ws_rg[k]);
        }
#ifdef PLAT_HOST
    host_kit_arm();                                       /* (the kits' masks: every kit's cleared, the check armed) */
    if (synth_host_bus_trk(SY, 0) != 0xFF || synth_host_bus_trk(SY, 1) != 0xFF) {   /* (no stretch clears the pairs: a
                                                           * track's first take does, on a pair that holds none -- every
                                                           * post and the fault path's drop leave it so) */
        fprintf(stderr, "engine: a core's pair holds a track at the stretch's start (core 0 %d, core 1 %d)\n",
                synth_host_bus_trk(SY, 0), synth_host_bus_trk(SY, 1));
        abort();
    }
#endif
    ws_d0done = ws_bus2 = 0;
    ws_dgdone = ws_kpost2 = 0;
    ws_a = ws_b = 0;
#ifdef PLAT_HOST
    host_rendered = 0;
#endif
    plat_cpu2_sync();
    c2_chained = 0;
    late = late_at0 = (fx_c2 || c2_tail) && plat_cpu2_busy();          /* the second core still at the effects' job (begun with the
                                                           * block): it takes the voices straight after it (c2_chain),
                                                           * or, past it already, the first starts it (c2_late) */
    ws_c1 = (uint32_t)ws_n | (uint32_t)(uint8_t)ws_dt << 8 | (uint32_t)ws_ret << 16 | (uint32_t)kn << 17 |
            (uint32_t)ws_at << 21;
    ws_c1x = ~ws_c1;
#ifdef PLAT_HOST
    if (eng_host_bad_plan && fx_job_open && fx_job_cur < fx_job_total) {   /* (LOOM_BAD_PLAN=1: core 1's check
                                                           * fails once, at a stretch with the effects' job still owing
                                                           * pieces: it takes nothing and runs no ensure; the first core
                                                           * completes the due) */
        eng_host_bad_plan = 0;
        eng_bad_plan_hit++;
        ws_c1x = ~ws_c1 ^ 1u;
    }
#endif
    if (!late) {
        fx_done();                                        /* (done already, or one core) */
        c2_tail = 0;
        on2 = c2_run ? c2_run(core2_job, arg | 0x100u) : 0;
    } else {
        c2_chain = arg | 0x100u;
        plat_cpu2_sync();
    }
    TL_AT(tl_b + TL_PUB);
    PROF_ADD(PR_PREP, pp);
    render_drums(n);                                      /* the drums first, always: only this core renders them, so
                                                           * the voices both cores can take are left for the end (with
                                                           * the drums last, the second core, late from the effects,
                                                           * found the queue empty and waited while this one did them) */
    ps = plat_cycles();
    tl_cur[tl_b + TL_V0A] = ps;
    if (late)
        late = c2_late(arg, &on2);
    {
        const fq_sink_t kd = {perc_l, perc_r, dsn1, dsn2, 0, 0};   /* (the drums' group: float, in this order) */
        dsn_w[0] |= (uint8_t)(dg_n > 0);                  /* (their sends may go into dsn*) */
        for (k = 0; k < dg_n; k++) {                      /* the drums group's tracks: into the drums' sum and their sends,
                                                           * before the drums' filter (after render_drums: a track render
                                                           * clears and writes the first core's pair, the drums' scratch
                                                           * until here; tools/lint_split_ready.py) */
            synth_render_trk(SY, ENG_CORE(0, "render_sub's drums group"), dg_trk[k], &kd, n);
            if (late)
                late = c2_late(arg, &on2);                /* (once a track, not once a voice: a track is one call) */
        }
    }
    plat_cpu2_sync();                                     /* (the drums group's tracks are in perc_* and dsn*: the second
                                                           * core posts the shared kit from here, spec 1.3's order -- the
                                                           * drums' sum the unshared kits, the click, these, the kit's post) */
    ws_dgdone = WS_YES;
    plat_cpu2_sync();
    while ((k = ws_take0k(&p)) > 0) {
        for (; k > 0; k--, p--) {
            HOST_RENDERED(ws_ord[p]);
            synth_take_voice(SY, ENG_CORE(0, "render_sub's take"), ws_ord[p], &SK_MEL, n,
                             ws_r0[p] == 1);   /* (its track's innermost: posted) */
        }
        if (late)
            late = c2_late(arg, &on2);
    }
    PROF_ADD(PR_SYNTH0, ps);
    pt = plat_cycles();
    tl_cur[tl_b + TL_V0B] = pt;
    fx_done();                                            /* (the voices all done here first: the effects' job) */
    if (late) {                                           /* (still late at the queue's end: the second core may have gone
                                                           * on to the voices after this one's last look, taking one;
                                                           * fx_done above waited for the block-start submission, and
                                                           * the join's fx_due_ensure completes any due still owed) */
        plat_cpu2_sync();
        if (c2_chained)
            on2 = 1;
    }
    C2_POINT_IF(c2_tail && c2_chain);                     /* (the window: looked, the slot not yet cleared) */
    c2_chain = 0;                                         /* (a slot it never saw, published after its last look: else
                                                           * the next block's effects' job would run it, stale) */
    plat_cpu2_sync();
    if (c2_tail && !on2) {                                /* (the encode's job still out, the voices all here) */
        w2 = c2_wait();                                   /* (kept: a failure reaches the fault path below, not a second
                                                           * wait) */
        waited = 1;
        plat_cpu2_sync();
        if (c2_chained) {                                 /* (it read the slot before the clear above and set the flag
                                                           * after the look: it ran the voices' job and its returns,
                                                           * ws_ret_done; spec 4.5b 2. The queue is empty by then, except a
                                                           * shared kit's voices at its bottom, unclaimed by the first core:
                                                           * it claims them, renders into d2_* and may run kit_post2
                                                           * (ws_bus2), so on2 = 1 matters for those too: with on2 = 0 the
                                                           * kit was joined and posted twice) */
            on2 = 1;
#ifdef PLAT_HOST
            eng_chain_late++;
#endif
        }
    }
    c2_tail = 0;
    if (on2 && (waited ? w2 : c2_wait())) {               /* the second failed: its melodic sinks and its track pair dropped
                                                           * whole, its takes rendered here again as it took them (spec 1.6:
                                                           * not exact -- a voice's state, an insert, the returns' glides
                                                           * advance twice). On the FM-1 a failed second core restarts it
                                                           * (fm1.toml: no cpu2_fallback): this runs on the host and in
                                                           * fallback builds only, so it renders with the second core's index
                                                           * -- its pair, c2_*, its tap c2_trk, scope_was[1], fq_flag[1] --
                                                           * which nothing else writes then. Its whole tracks are posted
                                                           * into c2_*; its part of the shared track stays in its pair for
                                                           * the join below, as had it not failed. The replay only sets
                                                           * fq_flag[1] (the block's check reads and clears it), so a late
                                                           * write of the failed core's into it can add a heal, never hide
                                                           * one, and changes nothing the replay renders. On the host the
                                                           * replay is open (eng_host_replay) while it does: ENG_ON_CORE
                                                           * passes core 1's index on the first core here alone. A wait
                                                           * that gives up while the second core is still inside its kit
                                                           * post (dg_post, ws_kpost2 not yet 1) leaves the first core to
                                                           * post the kit too: a double post, and both cores writing perc_*
                                                           * and dsn* at once -- fallback builds alone, the FM-1 restarting
                                                           * the core instead (fm1.toml: no cpu2_fallback) */
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
        eng_host_replay = 1;
#endif
        ws_ret_done = 0;
        zero4(c2_l, c2_r, c2_s1, c2_s2, n);
        synth_drop_pair(SY, 1);                           /* (its pair: no half-rendered track left for the join) */
#ifdef PLAT_HOST
        synth_host_drop_posts(SY, 1);                     /* (its posts dropped with c2_*: each posted again below) */
#endif
        ws_d2any = 0;
        if (ws_dt >= 0 && !ws_bus2) {                     /* (its kit voices again into d2_*, in order, before the
                                                           * leftovers; after kit_post2, tl holds the kit's bus and slots
                                                           * already: kept, as today) */
            zero4(d2_l, d2_r, d2_s1, d2_s2, n);
        }
#if TRK_TAP
        c2_tapped = 0;
        if (synth_tap[1].p) {                             /* (its tracks' tap again, from zero: a kit post it made first
                                                           * (dg_post, ws_kpost2) loses the kit's tap channel for this
                                                           * block, accepted -- host and fallback builds only, the FM-1
                                                           * restarts on a failed second core) */
            for (uint32_t j = 0; j < n * NTRK; j++)
                synth_tap[1].p[j] = 0;
            c2_tapped = 1;
        }
#endif
#ifdef PLAT_HOST
        for (i = 0; i < ws_a && i < ws_n; i++)            /* (what is rendered again: its first render dropped with c2's sums) */
            if (!ws_bus2 || ws_ord[i] < NITEM) {
                host_rendered &= ~(1u << ws_ord[i]);
                if (ws_ord[i] >= NITEM && ws_dt >= 0)     /* (a kit voice's mark too: rendered again into d2_*) */
                    host_kit_done[ws_dt] &= ~(1u << (ws_ord[i] - NITEM));
            }
#endif
        for (i = 0; i < ws_a && i < ws_n; i++)
            if (ws_ord[i] < NITEM) {
                HOST_RENDERED(ws_ord[i]);
                synth_take_voice(SY, ENG_CORE(1, "the fault path's replay"), ws_ord[i], &SK_C2, n,   /* (the replay: open) */
                                 (ws_q1[i] >> 8 & 0xFFu) == 1);   /* (the first
                                                           * core's reads: no check wanted) */
            } else if (!ws_bus2)                          /* (its kit post done there -- kit_post2, before the voices it
                                                           * took after: the kit's voices are in tl already, posted) */
                render_kit_item(ws_ord[i], n);
#ifdef PLAT_HOST
        eng_c2_failed_shared += synth_held(SY, 1) > 0;
#endif
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
        eng_host_replay = 0;
#endif
#if TRK_TAP
        if (synth_tap[0].p)
            tap_c2(n);
#endif
    } else if (on2) {
        PROF_ADD(PR_WAIT, pt);                            /* what the first core waited for the second */
#if TRK_TAP
        if (synth_tap[0].p)
            tap_c2(n);                                    /* (its tracks: in c2_trk, whole only when it did not fail) */
#endif
    } else {
        zero4(c2_l, c2_r, c2_s1, c2_s2, n);
    }
    if (fx_lag_on[0] || fx_lag_on[1])                     /* (the join's due: core 1 is provably done with any job by now,
                                                           * and the first core completes missing pieces -- and end() on
                                                           * the last stretch -- before ret_into and the in-time returns
                                                           * read fx_ret) */
        fx_due_ensure(due);
    TL_AT(tl_b + TL_J);
    h1 = synth_held(SY, 1);                               /* (the shared track's voices each core holds) */
    h0 = synth_held(SY, 0);
#ifdef PLAT_HOST
    st = synth_host_bus_trk(SY, h1 ? 1 : 0);              /* (the track they hold) */
#endif
    ENG_ON_CORE(0, "synth_join_begin");
    synth_join_begin(SY, &SK_MEL, n);                     /* the shared track (spec 1.5, after the wait): the second core's
                                                           * pair into the first's, */
    for (i = ws_a; i < ws_n - ws_b; i++)                  /* any both gave back -- back-offs happen only at the meeting
                                                           * point, so every synth voice of them is that track's (the kit's
                                                           * left: into d2_*, in order) -- */
        if (ws_ord[i] < NITEM) {
            HOST_RENDERED(ws_ord[i]);
            synth_take_voice(SY, ENG_CORE(0, "render_sub's given-back take"), ws_ord[i], &SK_MEL, n, 0);
            h0++;
        } else
            render_kit_item(ws_ord[i], n);
    ENG_ON_CORE(0, "synth_join_post");
    synth_join_post(SY, &SK_MEL, n);                      /* then its post; the kit's below, or the second core's (dg_post) */
    synth_stretch_end(SY);                                /* (no voice renders from here to the next stretch) */
    TL_AT(tl_b + TL_L);
#ifdef PLAT_HOST
    eng_shared_trk += h1 && h0;                           /* (a track both cores rendered) */
    if (h1 && h0) {                                       /* (a steal's fade leaving the track both cores rendered, into
                                                           * the new track's: Review Focus 3) */
        int v, any_st = 0;
        for (v = 0; v < NITEM; v++)
            any_st |= synth_host_steal_from(SY, v) == st;
        eng_steal_shared += (uint32_t)any_st;
    }
    host_poison_done &= synth_host_poison_core >= 0;      /* (re-armed by the next poison) */
    if (synth_host_poison_core >= 0 && !host_poison_done) {   /* (the stretch a poisoned voice first rendered in: on the
                                                           * second core, inside the track both cores rendered) */
        host_poison_done = 1;
        eng_poison_shared = synth_host_poison_core == 1 && h1 && h0 && synth_host_poison_trk == st;
    }
#endif
#ifdef PLAT_HOST
    eng_late += late_at0 != 0;
    eng_took[1] += (uint32_t)ws_a;
    eng_took[0] += (uint32_t)(ws_n - ws_a);
    for (i = 0; i < ws_n; i++)                            /* (every queue item rendered by one core or the other;
                                                           * twice: counted where it was, host_rendered_mark) */
        eng_items_lost += !(host_rendered >> ws_ord[i] & 1u);
#endif
    tl_cur[tl_b + TL_N1] = n | (uint32_t)ws_n << 9 | (uint32_t)kn << 16 |
                           (late_at0 ? 1u : 0u) << 23 | (uint32_t)ws_a << 24;
    tl_cur[tl_b + TL_N2] |= (uint32_t)ws_b | (uint32_t)(ws_n - ws_a - ws_b) << 8 | (on2 ? 1u : 0u) << 15 |
                            (uint32_t)(h1 > 7 ? 7 : h1) << 24 | (uint32_t)(h0 > 7 ? 7 : h0) << 27;   /* (the shared track's
                                                           * voices: the second core's, the first's -- tools/perf_read.py
                                                           * "shared k (other core j)") */
    if (ws_dt >= 0) {                                     /* the shared kit: the two parts summed, its bus, its slots, its post */
        int b2 = on2 && ws_bus2;                          /* (its sum, bus filter and two slots done there: kit_post2) */
        if (!b2) {                                        /* tl + d2, whichever core rendered which of d2's voices (zeroed
                                                           * in the prep: added unused, exact) */
            kit_join(n);
            ws_d0any |= ws_d2any;
            drumline_bus(DL(ws_dt), ws_d0any & 0x7FFFFFFFu, tl, tr, ts1, ts2, n);
        }
        if (!(on2 && ws_kpost2)) {                        /* (its post done there: dg_post, after its drums group was in --
                                                           * level, sends, meter, tap. Read after the wait; a stale flag
                                                           * with on2 0 never suppresses this one) */
            if (b2)                                       /* (its two slots ran there: kit_post2) */
                drum_post(ws_dt, n, 0);
            else
                drum_slots(ws_dt, n);                     /* (its slots, then its post: the shared kit hears no kicks) */
#ifdef PLAT_HOST
            eng_kpost0++;
#endif
        }
    }
    TL_AT(TL_KP);
    split_last[0] = (uint8_t)ws_a;                        /* (the profiler: the voices each core took) */
    split_last[1] = (uint8_t)ws_b;
    split_last[2] = (uint8_t)(late_at0 ? 128u : 0u);
    if (at == 0) {
        split_blk[0] = split_last[0];
        split_blk[1] = split_last[1];
        split_blk[2] = split_last[2];
    }
    pt = plat_cycles();
    plat_cpu2_sync();
    if (ws_ret && !ws_ret_done)                           /* (the second core did not: here, into this core's own sinks --
                                                           * the same sums) */
        ret_into(n, ws_at, 0);
    if (ws_n || (ws_ret && ws_ret_w) || dsn_w[0] || dsn_w[1])
        grp_settle(n, !(gf_d | gf_m) && (dsn_w[0] | dsn_w[1]));   /* the cores' parts joined, an integer add, and the melodic
                                                           * group and its sends to float, once, always: before the group
                                                           * filters, the riser, the effects and the returns that do not
                                                           * lag (no filter: the drums' sends added there too, when any
                                                           * went in -- else dsn* is 0.0f, and a settled cell, never
                                                           * -0.0f, plus 0.0f is itself). Not run when nothing went into
                                                           * either core's sinks -- no voice or tail in the queue, the
                                                           * returns silent: they hold their zeroing, 0 in both formats */
#ifdef PLAT_HOST
    else
        host_sinks_zero(n);
#endif
    if (gf_d | gf_m) {                                    /* the group filters: both cores' parts are in; the returns come after */
        if (gf_d) {
            DSP_FAR(master_group_filter)(MST, MF_DRUMS, perc_l, perc_r, dsn1, dsn2, n);
            metro_tick(n);
        }
        if (gf_m)
            DSP_FAR(master_group_filter)(MST, MF_MEL, mel_l, mel_r, s1, s2, n);
        add_in(s1, dsn1, n);                              /* the drums' sends, their own always: after both filters */
        add_in(s2, dsn2, n);
    }
    if (seq.rise_kind || rs.kind || rs.gain != 0.0f)     /* the riser: after the melodic filter, into FX 2 */
        DSP_FAR(fx_riser)(&rs, seq.playing ? seq.rise_kind : 0, seq.rise_at, seq.rise_len,
                          44100.0f * 15.0f / seq_tempo(&seq), mel_l, mel_r, s2, n);
    for (t = 0; t < NTRK; t++)                            /* the synth's meters, into the common ones */
        if (!eng_drum[t]) {
            float v = (float)synth_peak[t] * (1.0f / 16383.5f);
            if (v > trk_peak[t])
                trk_peak[t] = v;
        }
    PROF_ADD(PR_MIX, pt);
    {
        for (k = 0; k < 2 && !ws_ret; k++) {              /* (timed apart: FX 1, FX 2; ws_ret: done, ret_into) */
            PROF_T(pf);                         /* FX 1, then FX 2 (which hears FX 1's return) */
            float g = HOST_ON(8 + k) ? tp_level_gain(epar[AUX_FX1 + k][TP_LEVEL]) : 0.0f;
            float *rl = tl, *rr = tr;
            if (fx_lag_on[k]) {                           /* run a block behind (fx_ensure): its return for this stretch */
                rl = fx_ret[k][0] + at;
                rr = fx_ret[k][1] + at;
            } else {
                int i;
                for (i = 0; i < (int)n; i++)          /* (the send is one signal: the runner takes a pair, and a
                                                       * send returns its wet alone, efx.h) */
                    tl[i] = tr[i] = k ? s2[i] : s1[i];
                efx_slot_run(EFXS(k), tl, tr, (int)n);
            }
            glide_set(&ret_glide[k][0], g);
            glide_set(&ret_glide[k][1], g);
            add_glide(mel_l, rl, &ret_glide[k][0], n);
            add_glide(mel_r, rr, &ret_glide[k][1], n);
            meter(AUX_FX1 + k, rl, rr, g, g, n);
            if (k == 0 && epar[AUX_FX1][TP_SEND2]) {      /* FX 1 into FX 2: the FX 1 track's second send */
                float s = (float)epar[AUX_FX1][TP_SEND2] * (1.0f / 127.0f) * 0.5f;
                uint32_t i;
                for (i = 0; i < n; i++)
                    s2[i] += (rl[i] + rr[i]) * s;
            }
            PROF_ADD(k ? PR_FX2 : PR_FX, pf);
        }
        gather(snd_acc[0] + at, snd_acc[1] + at, n);      /* the sends, gathered for the next block's effects. The
                                                           * ordering contract: the join's fx_due_ensure ran before
                                                           * this stretch's mix, so the job's cursor is past every
                                                           * frame this gather writes (>= min(at + n, snd_n), and
                                                           * snd_n on the last stretch); the job reads snd_acc only
                                                           * up to snd_n, and begin's tail pad already ran at the
                                                           * block's start */
    }
    song_six = efx_song_wrap(song_six + (float)n * song_inc);   /* (the next stretch's place if the transport gives
                                                           * none: run on, exact while the increment holds) */
    TL_AT(tl_b + TL_E);
}
/* engine_render's arms that hardly any block runs, out of line as render_sub's are */
static __attribute__((noinline)) void la_flush(void)
{
    uint32_t j = 0;
    while (j < la_n)
        la_play(la_q[j].at, &j);
    la_ok = 0;
    seq.ahead = 0;
}
static __attribute__((noinline)) void block_fault(uint32_t n)
{
    eng_fq_trips = (uint16_t)(eng_fq_trips + (fq_flag[0] | fq_flag[1]));
    fq_flag[0] = fq_flag[1] = 0u;
    zerof(mix_l, n);
    zerof(mix_r, n);
#if TRK_TAP
    tap_zero(n);                                     /* (the USB audio input's tracks: silent too) */
#endif
    heal_due = 1;
}
/* the slowest block so far: its stages, its timeline, its voices */
#if XY_INSPROF
uint32_t eng_insprof_worst[INSP_N];                       /* (the slowest block's, INSP_AT from the block's start) */
static uint32_t insprof0[INSP_N];
#endif
static __attribute__((noinline)) void prof_worst(uint32_t n)
{
    uint32_t i, p;
#if XY_INSPROF
    for (i = 0; i < INSP_N; i++)
        eng_insprof_worst[i] = synth_insprof[i] == insprof0[i] ? 0u
                               : synth_insprof[i] - (i < INSP_K * NTRK && i % INSP_K == INSP_AT ? tl_t0 << 1 : insprof0[i]);
#endif
    uint32_t bud = n * 544u;
    tl_cur[TL_END] = plat_cycles();
    tl_cur[TL_NS] = n | tl_s << 16;
    for (i = 0; i < TL_HEAD + TL_S * TL_W; i++)  /* (the timeline: from the block's start) */
        eng_tl_worst[i] = i == TL_NS || (i >= TL_HEAD && ((i - TL_HEAD) % TL_W == TL_N1 ||
                          (i - TL_HEAD) % TL_W == TL_N2)) ? tl_cur[i] : tl_cur[i] ? tl_cur[i] - tl_t0 : 0u;
    for (p = 0; p < ENG_PROF_N; p++)
        eng_prof_worst[p] = eng_prof[p] - prof_block0[p];
    for (i = 0; i < NVOICE; i++)                 /* its voices: time (permille), engine and flags */
        eng_vworst[i] = (synth_vblk_of((int)i) * 1000u / bud) | (uint32_t)synth_vinfo_of((int)i) << 16;
    eng_vworst[NVOICE] = (uint32_t)split_blk[0] | (uint32_t)split_blk[1] << 8 | (uint32_t)split_blk[2] << 16 |
                         (eng_prof[PR_SUBS] - prof_block0[PR_SUBS]) << 24;
    eng_vworst[NVOICE + 1] = (uint32_t)split_last[0] | (uint32_t)split_last[1] << 8 |
                             (uint32_t)split_last[2] << 16;
    eng_vworst[NVOICE + 2] = (synth_tblk_of(0) * 1000u / bud) | (synth_tblk_of(1) * 1000u / bud) << 16;
}
/* the trace around the slowest block */
static __attribute__((noinline)) void trace_keep(void)
{
    uint32_t j, p;
    for (j = 0; j < TRACE_N; j++)
        for (p = 0; p < TRACE_K; p++)
            trace_worst[j][p] = trace[(trace_w + j) % TRACE_N][p];
}

#define VOL_SLEW 0.0045f                                 /* MASTER's glide: ~5 ms to most of a turn (1 - e^-1 in 220 samples) */
static float vol_s;                                      /* MASTER's gain as it glides (the render only) */
void app_gain_rebase(uint32_t gain_q12) { vol_s = (float)gain_q12 * (1.0f / 4096.0f); }
_Static_assert(SY_GLFO_TRK == AUX_BRAIN, "the shared LFO's knobs are the conductor's");
float engine_glfo_now(void) { return synth_glfo_now(SY); }
float engine_duck_now(int trk) { return trk >= 0 && trk < NTRK ? synth_duck_now(SY, trk) : 0.0f; }
/* the shared LFO on the kits (synth.h GD_*; the synth moves the melodic tracks itself): once a block, over the engine's
 * own copy of the kit's knobs (epar, what drumline reads: at a hit, or each chunk for the filter), each value
 * modulated kept beside its base (the knob's, or a lock's: a write by anyone else since is the new base) and put
 * back when the LFO lets go of it. The conductor's TP_P1 picks the sound: 0 every key, 1..11 that key. Pitch is
 * not here: s_drum adds it to the hit's tuning */
static struct { int16_t p; uint8_t base, last; } gk[NTRK][NDRUM + 1];   /* (the kit's character: slot NDRUM) */
static __attribute__((noinline)) void glfo_kits_run(const uint8_t *g, int on)   /* (on 0: let go of what it held) */
{
    static const uint8_t DPD[NGD] = {DP_CUT, DP_RES, 0xFF, DP_PAN, DP_VOLUME, DP_SEND1, DP_SEND2, 0xFF};
    int route = (g[TP_LX] & 15) | (g[TP_LX2] & 15) << 4, dest = glfo_dest(g), snd = g[TP_P1];
    float off;
    off = synth_glfo_now(SY) * (g[TP_LTYPE] == 1 + GS_PUMP ? 127.0f    /* (a pump's value is its duck, -depth..0) */
                                : fm_clampf(((float)g[TP_LAMT] - 64.0f) * (127.0f / 63.0f), -127.0f, 127.0f));
    for (int t = 0; t < NTRK; t++)
        for (int k = 0; k <= NDRUM; k++) {
            int want = -1;
            if (on && eng_drum[t] && (route >> t & 1)) {
                if (k == NDRUM)
                    want = dest == GD_CHAR ? TP_CAMT : -1;
                else if (DPD[dest] != 0xFF && (!snd || snd == k + 1))
                    want = TP_DRUM(k, DPD[dest]);
            }
            if (gk[t][k].p && gk[t][k].p - 1 != want) {    /* let go (or another destination): the base back */
                int q = gk[t][k].p - 1;
                if (epar[t][q] == gk[t][k].last)
                    epar[t][q] = gk[t][k].base;
                gk[t][k].p = 0;
            }
            if (want < 0)
                continue;
            if (!gk[t][k].p || epar[t][want] != gk[t][k].last) {   /* (fresh, or written since: its new base) */
                gk[t][k].p = (int16_t)(want + 1);
                gk[t][k].base = epar[t][want];
            }
            {
                int v = (int)((float)gk[t][k].base + off + (off >= 0.0f ? 0.5f : -0.5f));
                epar[t][want] = gk[t][k].last = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
            }
        }
}
static void glfo_kits(void)
{
    const uint8_t *g = epar[AUX_BRAIN];
    const int on = g[TP_LTYPE] != 0 && g[TP_LTYPE] <= NGS;
    static uint8_t held;                                  /* (a knob may still be the LFO's: one to let go of) */
    if (!on && !held)
        return;                                           /* (off, and nothing to put back: 96 slots not looked through) */
    held = (uint8_t)on;
    glfo_kits_run(g, on);
}
static int glfo_kit_semis(int trk, int sound)            /* the shared LFO on a kit's pitch: semitones for a hit */
{
    const uint8_t *g = epar[AUX_BRAIN];
    int route = (g[TP_LX] & 15) | (g[TP_LX2] & 15) << 4, snd = g[TP_P1];
    float off;
    if (!g[TP_LTYPE] || g[TP_LTYPE] > NGS || glfo_dest(g) != GD_PITCH || !(route >> trk & 1) ||
        (snd && snd != sound + 1))
        return 0;
    off = synth_glfo_now(SY) * fm_clampf(((float)g[TP_LAMT] - 64.0f) * (127.0f / 63.0f), -127.0f, 127.0f);
    return (int)(off * (12.0f / 127.0f) + (off >= 0.0f ? 0.5f : -0.5f));   /* (+-12 semitones at 100 %) */
}
/* one side of a frame as the codec's 24 bits, to Felucca's -6 dBFS ceiling (2^22): x at MASTER's gain, held to +-2 */
static inline __attribute__((always_inline)) int32_t out_one(float x, float g)
{
    return (int32_t)(fm_maxf(fm_minf(x * g, 2.0f), -2.0f) * 4194303.0f);
}
/* the mix nothing but zeros: the codec's frames and the scope's zeros -- 1; a sound in it: 0, nothing written. In the
 * flash: a block with a sound at either end does not come here (out_conv) */
__attribute__((noinline)) static int out_silent(int32_t *out_lr, uint32_t n)
{
    const float *ml = mix_l, *mr = mix_r;
    uint32_t w = eng_scope_w, i;
    for (i = 0; i + 4u <= n; i += 4u)
        if (ml[i] != 0.0f || ml[i + 1u] != 0.0f || ml[i + 2u] != 0.0f || ml[i + 3u] != 0.0f || mr[i] != 0.0f ||
            mr[i + 1u] != 0.0f || mr[i + 2u] != 0.0f || mr[i + 3u] != 0.0f)
            return 0;
    for (; i < n; i++)
        if (ml[i] != 0.0f || mr[i] != 0.0f)
            return 0;
    for (i = 0; i + 4u <= n; i += 4u, out_lr += 8) {
        out_lr[0] = out_lr[1] = out_lr[2] = out_lr[3] = 0;
        out_lr[4] = out_lr[5] = out_lr[6] = out_lr[7] = 0;
        eng_scope[w & (SCOPE_N - 1u)] = eng_scope[(w + 1u) & (SCOPE_N - 1u)] = 0;
        w += 2u;
    }
    for (; i < n; i++, out_lr += 2) {
        out_lr[0] = out_lr[1] = 0;
        if (i & 1u)
            eng_scope[w++ & (SCOPE_N - 1u)] = 0;
    }
    eng_scope_w = w;
    return 1;
}
/* the mix as the codec's 24 bits (out_one): MASTER's gain gliding (a block's step would zipper); the scope, every
 * second frame; the block's peak. Returns the samples' sum: a NaN or infinity anywhere makes it one too (a NaN's
 * conversion does not matter: the block is silenced and converted again). The glide at rest (its next step gives the
 * gain it has, so every one after does): two frames a turn at one gain; else a frame a turn */
__attribute__((noinline)) static float out_conv(int32_t *out_lr, uint32_t n, float vol, float *peak)
{
    const float *ml = mix_l, *mr = mix_r;
    float pk = 0.0f, chk = 0.0f, vs = vol_s;
    uint32_t w = eng_scope_w, i = 0;
#ifdef PLAT_HOST
    for (; i < n; i++) {                                 /* (the host's, in float: before the glide moves vol_s) */
        vs += (vol - vs) * VOL_SLEW;
        host_lr[2u * i] = fm_clampf(ml[i] * vs, -2.0f, 2.0f);
        host_lr[2u * i + 1u] = fm_clampf(mr[i] * vs, -2.0f, 2.0f);
    }
    vs = vol_s;
    i = 0;
#endif
    if (vs + (vol - vs) * VOL_SLEW == vs) {
        if (n && ml[0] == 0.0f && mr[0] == 0.0f && ml[n - 1u] == 0.0f && mr[n - 1u] == 0.0f && out_silent(out_lr, n)) {
            *peak = 0.0f;
            return 0.0f;
        }
        for (; i + 1u < n; i += 2u, ml += 2, mr += 2, out_lr += 4) {
            float a = ml[0], b = mr[0], s;
            chk += a + b;
            pk = fm_maxf(pk, fm_maxf(fm_fabsf(a), fm_fabsf(b)));
            out_lr[0] = out_one(a, vs);
            out_lr[1] = out_one(b, vs);
            a = ml[1];
            b = mr[1];
            s = a + b;
            chk += s;
            pk = fm_maxf(pk, fm_maxf(fm_fabsf(a), fm_fabsf(b)));
            out_lr[2] = out_one(a, vs);
            out_lr[3] = out_one(b, vs);
            eng_scope[w++ & (SCOPE_N - 1u)] = (int16_t)(s * 16383.5f);
        }
    }
    for (; i < n; i++, ml++, mr++, out_lr += 2) {
        const float a = *ml, b = *mr, s = a + b;
        chk += s;
        pk = fm_maxf(pk, fm_maxf(fm_fabsf(a), fm_fabsf(b)));
        vs += (vol - vs) * VOL_SLEW;
        out_lr[0] = out_one(a, vs);
        out_lr[1] = out_one(b, vs);
        if (i & 1u)
            eng_scope[w++ & (SCOPE_N - 1u)] = (int16_t)(s * 16383.5f);
    }
    vol_s = vs;
    eng_scope_w = w;
    *peak = pk;
    return chk;
}
void engine_render(int32_t *out_lr, uint32_t n, uint32_t gain_q12)
{
    uint32_t done = 0, i;
    float vol = (float)gain_q12 * (1.0f / 4096.0f);
    int p, on2;
    static uint8_t was_playing;
#if TRK_TAP
    tap_k = vol * 16384.0f;                               /* (the master: 1.0 is 1 << 22 at the codec, 16384 in 16 bits) */
#endif
    PROF_T(pa);
    tl_t0 = pa;
    tl_s = 0;
#if FM1B_BT_AUDIO
    bta_due = 1;
#endif
    for (i = 0; i < TL_HEAD + TL_S * TL_W; i++)
        tl_cur[i] = 0;
    if (seq.playing && !was_playing)                     /* the transport started: the shared LFO from its start */
        synth_glfo_restart(SY);
    was_playing = seq.playing;
    glfo_kits();
    midi_mods(n);
    if (n > 256u)
        n = 256u;
    eng_prof_frames += n;
    guard_frames += n;
    synth_vstat_clear();                                 /* (the profiler: each voice's time this block) */
    guard_apply();
    if (heal_due)                                        /* (here: the second core is done with the last block) */
        heal();
    {
        PROF_T(pt);
        float bpm;
        drain();
        seq.sync_q8 = eng_sync_q8();                      /* (after drain: a clock's port, seq_ext_from) */
        PROF_ADD(PR_DRAIN, pt);
        bpm = seq_tempo(&seq);
        synth_tempo(SY, bpm);
        efx_tempo(bpm);                                   /* (a delay's need: its time at this tempo) */
        sends_update();                                   /* (the sends' settings at that tempo: before the claims) */
        if (master_mf_busy(MST))
            master_filters_block(MST, n);                 /* (the filters' glides, planned once for the block) */
        eng_slot_place();                                 /* (the pool's claims, this block: a send's ask follows
                                                           * its knobs, the tempo and what else holds memory) */
        fx_lag_on[0] = (uint8_t)efx_slot_lags(EFXS(0));   /* (the effect this block works: running, or about to
                                                           * start -- efx.h efx_slot_lags) */
        fx_lag_on[1] = (uint8_t)efx_slot_lags(EFXS(1));
        if (fx_lag_on[0] || fx_lag_on[1]) {               /* the effects' job (the last block's sends) now, on the
                                                           * second core beside the sequencer; else here. Its first
                                                           * stretch's due comes from the look-ahead before the
                                                           * sequencer clears it */
            uint32_t k0, due0;
            fx_begin_block();
            k0 = fx_first_k(n);
            due0 = k0 >= n ? snd_n : (k0 < snd_n ? k0 : snd_n);
#ifdef PLAT_HOST
            if (eng_host_fx_upfront) {                    /* (LOOM_FX_UPFRONT=1: today's schedule, the whole job inline at
                                                           * block start before the sequencer, no handoff or slicing) */
                fx_ensure_timed(fx_job_total);
                TL_AT(TL_FXB);
            } else
#endif
            if (!c2_run) {                                /* no second core (the browser's build): the whole job here; the host's cores 0 refuses, below */
                fx_ensure_timed(fx_job_total);
                TL_AT(TL_FXB);
            } else if (c2_run(fx_job_timed, FXJ_ON2 | due0)) {
                fx_c2 = 1;
#ifdef PLAT_HOST
                eng_fxc2++;
#endif
            } else {                                      /* refused: the first core runs the due; the join finishes */
                fx_ensure_timed(due0);
                TL_AT(TL_FXB);
            }
        }
        if (la_ok && la_frames != n)                      /* (a block of another size: the queue at once, then live) */
            la_flush();
        if (la_ok) {
            la_from = 0;
            if (seq.kq_r != seq.kq_w)
                seq_keys_live(&seq, n << 8, &LIVE);       /* the keys now, at the sound's time */
        } else
            seq_advance(&seq, 0, &SINK);
        PROF_ADD(PR_SEQ, pt);
    }
    uint32_t la_i = 0;
    if (la_ok) {
        PROF_T(pt);
        la_play(0, &la_i);
        PROF_ADD(PR_SEQ, pt);
    }
    while (done < n) {
        uint32_t k;
        if (la_ok)                                        /* to the next queued frame (the sequencer's next stretch) */
            k = (la_i < la_n ? la_q[la_i].at : n) - done;
        else
            k = seq_until_event(&seq, n - done);
        if (k > n - done)
            k = n - done;
        if (k > STRETCH_MAX)
            k = STRETCH_MAX;
        if (!k)
            k = 1;
        mst_finish();                                     /* (the last stretch's master: done before this one renders
                                                           * into the same buffers) */
        if (!la_ok)                                       /* (live: the sequencer stands at the stretch's first frame;
                                                           * with the look-ahead its cut gave the place, la_play) */
            song_place(seq_song_six(&seq, EFX_SONG), seq_song_inc(&seq));
        render_sub(k, done, done + k >= n);
        mst_at = done;
        mst_k = k;
        mst_ran = 0;
        on2 = 0;                                          /* (the master on the second core) */
#if FM1B_BT_AUDIO
        if (bta_due && done + k >= n && c2_run) {         /* (the block's last stretch, the encode not yet: it on the
                                                           * second core, the master here) */
            bta_due = 0;
            bta_c2 = (uint8_t)c2_run(bta_job, 0);
        } else if (bta_due && c2_run && c2_run(mst_job, 1u)) {   /* another stretch follows: the encode after its master */
            bta_due = 0;
            c2_tail = 1;
            on2 = 1;
        }
#endif
        if (!on2 && c2_run && !bta_c2 && c2_run(mst_job, 0))   /* its master on the second core, beside the sequencer's
                                                           * call (which fires the next stretch's steps); the block's
                                                           * last beside the look-ahead, joined before the output */
            on2 = 1;
        if (on2) {
            mst_pend = 1;
#ifdef PLAT_HOST
            eng_mst2++;
#endif
        } else
            mst_here(done, k);
        {
            PROF_T(pt);
            if (la_ok)
                la_play(done + k, &la_i);
            else
                seq_advance(&seq, k, &SINK);
            PROF_ADD(PR_SEQ, pt);
        }
        done += k;
    }
    {   /* the next block, ahead: while playing, on its own clock or a clock in's loop (else live, from where it is) */
        PROF_T(pt);
        la_pct = 0;
        la_n = 0;
        la_ok = 0;
        if (la_enable && seq.playing && !seq.ext_wait && !seq.req_ext && (seq.ext || !seq.ext_pending)) {
            uint32_t t = 0;
            la_at = 0;
            la_frames = (uint16_t)n;
            seq_advance(&seq, 0, &REC);
            la_place(la_put(LA_CUT, 0));                  /* (the block's first stretch: its place, captured here) */
            while (t < n) {
                uint32_t k = seq_until_event(&seq, n - t);
                la_ev_t *e = 0;
                if (k > n - t)
                    k = n - t;
                if (k > STRETCH_MAX)
                    k = STRETCH_MAX;
                if (!k)
                    k = 1;
                t += k;
                la_at = (uint16_t)t;
                if (t < n)                                /* (a stretch's start: the render cuts there too) */
                    e = la_put(LA_CUT, 0);
                seq_advance(&seq, k, &REC);
                la_place(e);                              /* (after the advance: the sequencer at that stretch's first
                                                           * frame, where the live path reads it) */
            }
            la_ok = 1;
            seq.ahead = n << 8;
            la_pct = (plat_cycles() - pt) * 100u / (n * 544u);   /* (544 ticks of 24 MHz a frame) */
            if (la_n > la_most)
                la_most = la_n;
        } else
            seq.ahead = 0;
        PROF_ADD(PR_SEQ, pt);
    }
    TL_AT(TL_LAE);
    mst_finish();                                        /* (the last stretch's master, beside the look-ahead) */
    TL_AT(TL_MF);
    fx_done();                                           /* (a block that ran no stretch, n 0: the job submitted and */
    if (fx_job_open)                                     /* never joined; any job not ended by the last join: whole and
                                                          * ended here, before the next block's begin) */
        fx_ensure_timed(fx_job_total);
    snd_n = n;                                           /* this block's sends: the next block's effects' */
    eng_scene_cue = seq.cue;
    eng_pump_db = master_pump_db(MST);
    eng_clip = master_clip_depth(MST);
    PROF_T(po);
    float pk;                                            /* (quiet: every sample under -60 dB; the autosave waits for
                                                          * it, a flash write cuts the audio) */
    {
        const float vol0 = vol_s;
        const uint32_t sw0 = eng_scope_w;
        if (fq_flag[0] || fq_flag[1] || !finite_bits(out_conv(out_lr, n, vol, &pk))) {   /* a sink's contribution past
                                                          * its limit (fixq.h; the second core's flag is visible after
                                                          * the join), or a non-finite mix: the block silent; the states
                                                          * that would keep it (the voices, the effects' lines, the
                                                          * master) cleared next block. The pass over the silence starts
                                                          * where the block did: MASTER's glide and the scope's place
                                                          * (the entries a first pass wrote are the ones it writes) */
            block_fault(n);
            vol_s = vol0;
            eng_scope_w = sw0;
            (void)out_conv(out_lr, n, vol, &pk);
        }
    }
#ifdef PLAT_HOST
    if (eng_host_mix)
        eng_host_mix(host_lr, n);
    host_frame += n;
#endif
    eng_quiet = pk > 0.001f ? 0 : (uint16_t)(eng_quiet < 65535u ? eng_quiet + 1u : 65535u);
    for (p = 0; p < NALLTRK; p++) {                      /* meters: the loudest since the UI took them (Q14, to 2) */
        uint32_t q = (uint32_t)(fm_minf(trk_peak[p], 2.0f) * 16383.5f);
        if (q > eng_peak[p])
            eng_peak[p] = (uint16_t)q;
        trk_peak[p] = 0.0f;
    }
    eng_voices = (uint8_t)synth_voices_used(SY);
    PROF_ADD(PR_OUT, po);
#if FM1B_BT_AUDIO
    if (bta_c2) {                                        /* the encode joined (a fault restarts the FM-1: no fallback) */
        PROF_T(pw);
        bta_c2 = 0;
        c2_wait();
        PROF_ADD(PR_WAIT, pw);
    }
#endif
    PROF_ADD(PR_ALL, pa);
    {   /* the slowest block's stages since the reader asked (its whole render the measure) */
        uint32_t d = eng_prof[PR_ALL] - prof_block0[PR_ALL];
        if (eng_prof_reset) {
            eng_prof_reset = 0;
            eng_prof_worst[PR_ALL] = 0;
        }
        {   /* the trace: each block's main stages in permille of its budget, the last TRACE_N */
            static const uint8_t K[TRACE_K - 2] = {PR_ALL, PR_SYNTH0, PR_SYNTH1, PR_SEQ, PR_DRUM, PR_NOTE};
            uint32_t bud = n * 544u, w = trace_w % TRACE_N, j;   /* (24 MHz / 44.1 kHz = 544.2 ticks a frame) */
            for (j = 0; j < TRACE_K - 2; j++)
                trace[w][j] = (uint16_t)((eng_prof[K[j]] - prof_block0[K[j]]) * 1000u / bud);
            trace[w][TRACE_K - 2] = (uint16_t)(eng_prof[PR_SUBS] - prof_block0[PR_SUBS]);
            trace[w][TRACE_K - 1] = eng_voices;
            trace_w++;
            if (d > eng_prof_worst[PR_ALL])          /* the slowest block: the trace around it kept, 4 blocks on */
                trace_take = trace_w + 4u;
            if (trace_w == trace_take)
                trace_keep();
        }
        if (d > eng_prof_worst[PR_ALL])
            prof_worst(n);
#if XY_INSPROF
        for (p = 0; p < (int)INSP_N; p++)
            insprof0[p] = synth_insprof[p];
#endif
        for (p = 0; p < ENG_PROF_N; p++)
            prof_block0[p] = eng_prof[p];
    }
}

/* ----------------------------------------------------------------- init --- */
/* the conversion on its edge values once, at the start (not the audio interrupt), into the log: 0.5 * 2^24, 2.5 (ties
 * to even: 2), 2^27 (the limit: flagged), NaN, +inf, -inf (the FPU's saturating ends: 7FFFFFFF, 7FFFFFFF, 80000000,
 * flagged), each through fq_put into a cell and fq_rng_end, a line each ("fqK WORD fF": the cell's word in hex, F the
 * flag that loop set; expected fq0 00800000 f0, fq1 00000002 f0, fq2 08000000 f1, fq3 and fq4 7FFFFFFF f1, fq5 80000000
 * f1). The device's libc has no printf: built by hand, as the shed line is. Then the flags and the trips cleared, so the
 * log is not counted as a trip */
static void fq_edge_log(void)
{
    static const char hx[] = "0123456789ABCDEF";
    volatile float in[6];                                 /* (volatile: the conversion the FPU makes, not the compiler) */
    int k, j;
    in[0] = 8388608.0f;
    in[1] = 2.5f;
    in[2] = 134217728.0f;
    in[3] = __builtin_nanf("");
    in[4] = __builtin_inff();
    in[5] = -__builtin_inff();
    for (k = 0; k < 6; k++) {
        char b[20], *p = b;
        uint32_t u;
        float cell = 0.0f;
        fq_rng_t g = { 0, 0 };
        fq_flag[0] = 0u;
        fq_put(&cell, in[k], &g);
        fq_rng_end(&g, 0);
        u = fq_get(&cell);
        *p++ = 'f';
        *p++ = 'q';
        *p++ = (char)('0' + k);
        *p++ = ' ';
        for (j = 28; j >= 0; j -= 4)
            *p++ = hx[u >> j & 15u];
        *p++ = ' ';
        *p++ = 'f';
        *p++ = (char)('0' + fq_flag[0]);
        *p = 0;
        plat_log(b);
    }
    fq_flag[0] = fq_flag[1] = 0u;
    eng_fq_trips = 0u;
}
void engine_init(patterns_t *P, uint8_t (*par)[NTP])
{
    int t, k;
    ppar = par;
    for (t = 0; t < NALLTRK; t++) {
        for (k = 0; k < NTP; k++)
            epar[t][k] = par[t][k];
        for (k = 0; k < NTP / 8 + 1; k++)
            lock_on[t][k] = 0;
    }
    for (t = 0; t < NTRK; t++)
        midi_kit[t] = (uint8_t)(par[t][TP_ENGINE] == EG_DRUMLINE);
    synth_clock = plat_cycles;
    fq_edge_log();
    {
        extern uint32_t (*seq_clock)(void);
        extern volatile uint32_t *seq_prof;
        seq_clock = plat_cycles;
        seq_prof = &eng_prof[PR_SIX];
    }
    synth_init(SY, par);
    lift_due = 1;
#ifdef PLAT_HOST
    synth_host_sink_core(&SK_MEL, 0);                     /* (the group sinks' cores, checked at every post: synth.c) */
    synth_host_sink_core(&SK_C2, 1);
    synth_host_sink_core(&(const fq_sink_t){perc_l, perc_r, 0, 0, 0, 0}, 0);   /* (the drums group's float sink, built
                                                           * per stretch in render_sub: the same by its pair, perc_l) */
#endif
    for (k = 0; k < NDL; k++)
        dl_owner[k] = 0xFF;
    for (t = 0; t < NTRK; t++) {
        dl_slot[t] = 0xFF;
        dl_punch_hp[t] = 0;
        perf_pan_base[t] = 0;
        perf_key[t].f = 0;
        eng_drum[t] = (uint8_t)(par[t][TP_ENGINE] == EG_DRUMLINE && dl_take(t));
        if (eng_drum[t]) {
            drumline_init(DL(t), epar[t]);
            dl_filter_update(t);
        }
        for (k = 0; k < GL_N; k++) {
            trk_glide[t][k].cur = -1.0f;
            trk_glide[t][k].tgt = 0.0f;
        }
        bend_c[t] = 0;
        midi_cc_forget(t);
    }
    dl_rehome();                                          /* (the silent kits: none takes a unit here) */
    for (k = 0; k < 2; k++)
        ret_glide[k][0].cur = ret_glide[k][1].cur = -1.0f;
    efx_pool_set(efx_mem, EFX_NB);                           /* (the pool's storage: this build's, measured) */
    efx_block(APP_BLOCK);                                    /* (a fade armed inside a stretch is a BLOCK's worth of
                                                              * frames: efx.h efx_block) */
    send_setup(0);
    send_setup(1);
    master_init(MST);
    mst_own_x[0] = (uint8_t)master_get(MST, MS_CX2);
    mst_own_x[1] = (uint8_t)master_get(MST, MS_CX3);
    efx_slot_pair(MSTS, 1);                                  /* (ring and tape run as stages on the master's pair, as on a
                                                              * kit's Insert 2) */
    mst_slot_set();
    master_slot(MST, MSTS);                                  /* (the run comes with the claims: efx_place) */
    seq_init(&seq, P, par);
    seq.mst = proj.master;
    seq.groove_type = (uint8_t)(proj.groove < NGROOVE ? proj.groove : GR_SWING);
    seq.brain_link = (uint8_t)(par[AUX_BRAIN][TP_E4] > NTRK ? NTRK : par[AUX_BRAIN][TP_E4]);
    for (t = 0; t < NSEQT; t++)
        eng_step[t] = 0;
    eng_voices_max = NVOICE;
}
void engine_trk_held(int trk, uint32_t m[4])                 /* (LOOM 2b0f32c3) */
{
    if (trk < NTRK && epar[trk][TP_ENGINE] == EG_MIDI)
        memcpy(m, seq.player[trk].sent, sizeof seq.player[trk].sent);
    else
        synth_trk_held(SY, trk, m);
}
