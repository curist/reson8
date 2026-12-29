/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 audio engine: the sequencer, the voices (synth + drumline per track), the sends, the two FX
 * tracks, the master; the two cores and the overload guard. engine_render() runs in the
 * audio interrupt; everything else is called from the main loop and reaches the interrupt through
 * the command queue (one 32-bit word a command, single producer / consumer), so the engines' state
 * is only ever touched by one context.
 *
 * Parameters: track t's par[NTP] (dsp/synth.h) lives in the project (proj.trk[t].par) and is
 * mirrored into the engine with engine_set(); the interrupt reads the engine's copy. */
#pragma once
#include <stdint.h>
#include "seq/seq.h"
#include "dsp/synth.h"
#include "dsp/drumline.h"
#include "dsp/fx.h"

extern seq_t seq;
#ifdef PLAT_HOST
void engine_lookahead(int on);                   /* the look-ahead on (the default) or off: LOOM_LOOKAHEAD=0 */
uint32_t engine_lookahead_most(void);            /* the most calls a block queued */
uint32_t engine_lookahead_lost(void);            /* calls that found the queue full */
#endif                      /* the sequencer (its pattern pointer is the project's) */
/* the profiler's stages (samples.c SB_PROF, tools/perf_read.py), in plat_cycles() units: the sequencer and the queue,
 * the synth's voices on the first core and the second core's job (timed where it ran), the drum tracks, FX 1, FX 2
 * (with the returns), the master, the first core waiting for the second, a stretch's set-up (the buffers, the
 * performance state, the synth's prepare, the split), the halves' sum and meters, the output's conversion, the whole
 * render; PR_SUBS counts the stretches; PR_NOTE: the notes, hits and locks the sequencer sends (inside PR_SEQ). eng_prof_worst: the stages of the slowest block since eng_prof_reset was set. PR_BTA (local fork): the Bluetooth
 * audio's encode on the second core (inside PR_SYNTH1) */
enum { PR_SEQ, PR_SYNTH0, PR_SYNTH1, PR_DRUM, PR_FX, PR_MST, PR_WAIT, PR_FX2, PR_PREP, PR_MIX, PR_OUT, PR_ALL, PR_SUBS,
       PR_NOTE, PR_SIX, PR_STEP, PR_SUB, PR_COMP, PR_LOCKS, PR_NOTES, PR_FIRE, PR_DRAIN, PR_FXJ, PR_BTA, ENG_PROF_N };
extern volatile uint32_t eng_prof[ENG_PROF_N], eng_prof_frames, eng_prof_worst[ENG_PROF_N];
extern volatile uint8_t eng_prof_reset;
/* the slowest block's voices: [i] its time in permille of the block | (engine | 32 started | 64 core 1 | 128 sounded) << 16;
 * [NVOICE] the first stretch's split k | the first core's units << 8 | the second's << 16 | stretches << 24,
 * [NVOICE + 1] the last stretch's, [NVOICE + 2] the tail pool's time in permille on the first core | the second's << 16 */
extern volatile uint32_t eng_vworst[NVOICE + 3];
/* (rated-320) the slowest block's timeline (engine.c tl_cur): the block's words, then a stretch's, in ticks from its start;
 * TL_KP the last stretch's shared kit post done (its tail's first part), TL_LAE the look-ahead's end, TL_MF the last
 * master joined (the output from there) */
enum { TL_NS, TL_FXB, TL_BTA, TL_BTB, TL_END, TL_KP, TL_LAE, TL_MF, TL_HEAD };
enum { TL_SA, TL_PUB, TL_C1A, TL_C1B, TL_V0A, TL_V0B, TL_J, TL_L, TL_MA, TL_MB, TL_N1, TL_N2, TL_PA, TL_PB, TL_PC, TL_E, TL_W };
#define TL_S 3
extern uint32_t eng_tl_worst[TL_HEAD + TL_S * TL_W];
/* the blocks around the slowest one since eng_prof_reset (the oldest first; it is the 8th, 4 follow): each its whole render, the synth on each
 * core, the sequencer, the drums, the notes (permille of the block's budget), its stretches, its voices */
#define TRACE_N 12
#define TRACE_K 8
extern uint16_t trace_worst[TRACE_N][TRACE_K];
extern volatile uint32_t eng_prof_drum[NTRK];          /* each drum track's time (in PR_DRUM) */
extern volatile uint32_t eng_c2_drums;                 /* (local fork) the drum voices the second core rendered */
#ifdef PLAT_HOST
extern volatile uint32_t eng_c2_bus2;                  /* (host only) the stretches whose shared kit's post the second core did */
extern volatile uint32_t eng_kit_short;                /* (host only) the short stretches (n < KIT_SHARE_N): no kit shared */
float eng_host_voice_cut(int trk);                     /* (host only) track trk's newest voice's cutoff, knob units, -1 none */
extern void (*const eng_c2_voices)(uint32_t);           /* (host only) the voices' job, which LOOM_C2_DEFER=2 may fail */
extern void (*const eng_c2_master)(uint32_t);           /* (host only) the master's job (mst_job), the effects' (fx_job_timed)
                                                         * and the encode's (bta_job): LOOM_C2_REFUSE refuses these alone */
extern void (*const eng_c2_fx)(uint32_t);
#if FM1B_BT_AUDIO
extern void (*const eng_c2_bta)(uint32_t);
#endif
/* (host only) where the work went, printed with LOOM_C2_DIMS=1 (host.c): engine.c's placement and fault-path counters */
extern volatile uint32_t eng_late, eng_mst2, eng_fxc2, eng_took[2];
extern volatile uint32_t eng_c2_failed, eng_shared_trk, eng_items_both, eng_items_lost;
extern volatile uint32_t eng_bad_plan_hit;              /* (host only) LOOM_BAD_PLAN's damage applied (at an open job) */
extern volatile uint32_t eng_c2_failed_shared, eng_poison_shared, eng_steal_shared;   /* (host only) a failed job holding a shared part; the
                                                       * poisoned voice on the second core in a shared track; the
                                                       * stretches a steal's fade left the shared track */
extern volatile uint32_t eng_chain_late;               /* (host only) the stretches whose chained job (c2_chain) the first core
                                                       * found taken only after its wait for the encode's (spec 4.5b 2) */
#endif
/* a switch point between the cores inside a window with no sync of its own (spec 4.5b 2: the chained job's read and its
 * flag, the first core's look and its clear): on the Bluetooth host a plat_cpu2_sync, where LOOM_C2_SEED's coin may pass
 * the token, so a seeded case can place the interleave; a no-op on the device and in PLAT_WEB */
#if defined(PLAT_HOST) && !defined(PLAT_WEB) && FM1B_BT_AUDIO
#define C2_POINT() plat_cpu2_sync()
#define C2_POINT_IF(cond) do { if (cond) plat_cpu2_sync(); } while (0)   /* (the condition read only here) */
#else
#define C2_POINT() ((void)0)
#define C2_POINT_IF(cond) ((void)0)                    /* (the device: the condition is not even read) */
#endif
#ifdef PLAT_HOST
extern uint8_t eng_host_fault;                         /* (host only) LOOM_C2_FAULT: 1 one item rendered twice, 2 one lost */
extern uint8_t eng_host_bad_plan;                      /* (host only) LOOM_BAD_PLAN=1: the queue's plan word is corrupted once
                                                         * (core 1's check fails: it takes nothing and runs no ensure) */
extern uint8_t eng_host_fx_upfront;                    /* (host only) LOOM_FX_UPFRONT=1: the fx job inline at block start,
                                                         * today's schedule, no handoff or slicing */
extern void (*eng_host_mix)(const float *lr, uint32_t n);   /* (host only) each block's output, l r interleaved, as floats
                                                         * (after the volume's glide and the +-2 clamp; LOOM_MIX_DUMP) */
extern void (*eng_host_song)(uint32_t frame, float six, float inc, int transport);   /* (host only) each stretch's
                                                         * song place as render_sub publishes it, its frame since the boot,
                                                         * and 1 where the transport gave it (else run on: LOOM_SONG_LOG) */
#endif
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
extern uint8_t eng_host_wrong_core;                    /* (host only) LOOM_WRONG_CORE=1: core2_job calls ret_into for core 0
                                                         * once, and engine.c's ENG_ON_CORE aborts naming it */
extern uint8_t eng_host_wrong_sink;                    /* (host only) LOOM_WRONG_SINK=1: core2_job hands one posting take
                                                         * SK_MEL, and synth_bus_out's registry check aborts */
extern uint8_t eng_host_kit_twice;                     /* (host only) LOOM_KIT_TWICE=1: core2_job renders one shared-kit
                                                         * voice twice, and the kits' masks abort */
int plat_host_core(void);                              /* (host only: app/host.c, and the programs that include engine.c)
                                                         * the core the caller runs on: 1 while the second core's job runs */
#endif

void engine_init(patterns_t *P, uint8_t (*par)[NTP]);    /* par: NALLTRK arrays (the project's) */
void engine_render(int32_t *out_lr, uint32_t n, uint32_t gain_q12);   /* ISR: n stereo frames, 24-bit in int32 */
int engine_live(int trk, int param);                     /* a lock's value now on a parameter, -1 none */
void engine_load(uint32_t pct, int ahead);                          /* ISR, after a block: the overload guard's input */
void engine_set_core2(int (*run)(void (*)(uint32_t), uint32_t), int (*wait)(void));   /* 0, 0 = one core */

/* main loop -> interrupt (queued) */
void engine_set(int trk, int param, int val);            /* a knob: the engine's par copy + the voices */
void engine_set_all(int trk);                            /* every parameter of a track (load, preset) */
void engine_key(int trk, int note, int on, int vel);     /* a key through the sequencer's player and brain */
void engine_keys_off(int trk);
void engine_punch(int fx, int on, int target_trk);
void engine_brain_key(int note, int on);
void engine_master(int p, int val);
void engine_master_all(void);    /* (ours, S29) every proj.master value again, no hand's (an undo, a load): a MOD lane
                                  * holding one keeps it */
void engine_fx(int slot, int ef, int mode, const uint8_t knob[4], int hp, int lp, int width, int x2, int x3, int x4);
                                 /* ef: efx.h's id, mode: the reverb's (the project's two bytes, as the page wrote
                                  * them); width: PING WIDTH; x2, x3: a send's second and third extras, the Insert 2
                                  * ids' X2 and X3 an FX track leaves free (pages/slots.c slot_id) */
#define TP_FX_WIDTH TP_X1               /* an FX track's PING WIDTH (the delay's; 127 full, from format 20) */
void engine_panic(void);
/* the Mix page's audio mutes (the UI's, every frame: app.h's MIX_ON, MIX_MUTE, MIX_WET are these): track trk's channel on
 * (0), muted (1: a synth track's voices go silent, its dry and sends with them; a kit's eleven keys do, before its slots,
 * so Insert 1 and 2 ring out) or wet only (2: its dry off, its sends on), and a kit's keys muted (bit k: key k); faded ~5
 * ms. The notes play on, and the scenes' note mutes are another thing */
enum { AMIX_ON, AMIX_MUTE, AMIX_WET };
void engine_amix(int trk, int st, int keys);
extern volatile uint8_t eng_amix[NTRK];
extern volatile uint16_t eng_akeys[NTRK];
void engine_transport(int what);                         /* 0 stop, 1 start, 2 continue, 3 start from the top */
void engine_song_start(int slot);                        /* the song from slot (0..): the stop, the slot and the start
                                                          * in one seq_advance (seq_song_start) */
void engine_metronome(int mode);
void engine_tempo(int bpm_x10);                          /* the tempo in tenths of a BPM (400..3000) */
void engine_groove(int type);                            /* the project's groove type (pattern.h GR_*) */
enum { SCENE_NOW, SCENE_BAR, SCENE_END, SCENE_BARS2, SCENE_BARS4 = 5 };   /* (less one: seq.h cue_end) */
void engine_scene(int scene, int when);                  /* a scene: now (seq_set_scene), at the next bar line or at
                                                          * the end of track 1's pattern (seq_cue_scene) */

/* drum tracks (engine drumline): the Filter page's five values reach drumline_filter(). With TP_FTYPE
 * FT_DYNAMIC the knobs mean low cut = TP_CUT, compression = TP_RES, drive = TP_FENV, hi cut = TP_KTRK; any
 * other type turns the dynamic filter off. The warble throw (PX_WARBLE) on a drum track forces the dynamic
 * filter on with its low cut raised (PUNCH_HP), the other three as the knobs (or neutral when the track's
 * type is not dynamic), and sets perf_t.hp for the synth's sake. */
#define PUNCH_HP 90

/* MIDI's channels (from 0): each track on its own (TP_CHAN, tp_midi_ch: T1 on 0 ... T8 on 7 unless set); FX 1 and
 * FX 2 on 8 and 9, the master and the scenes on 10, while no track is set to them; any other channel no track is
 * set to plays the track playing (eng_midi_trk, the main loop's inst_trk()), or nothing with Setup's OTHER CHANNELS
 * on ignore (eng_midi_trk 0xFF) */
enum { CH_FX1 = NTRK, CH_FX2, CH_MASTER };
#define CC_THROW0 72                  /* CH_MASTER: notes 72-83 hold the drums' throws, 84-95 the melodic tracks' */

/* the effects list's places, as the host and the pages name them (efx.h's places are the pool's claim order: the sends
 * first): a track 0..NTRK-1 with `which` 0 for Insert 1 and 1 for Insert 2, then FX 1, FX 2 and the master (which 0).
 * eng_slot_has is the host's view of a place's memory (`expect slot`, the page's NO MEMORY), eng_slot_fits the page's
 * question about an effect it does not hold yet, and eng_slot_place the pool's claim over every place, in the design's
 * order (the sends, the master, then the tracks, Insert 1 then 2) */
enum { ENGP_FX1 = NTRK, ENGP_FX2, ENGP_MSTR };
void eng_slot_place(void);
int eng_slot_has(int place, int which);
int eng_slot_time(int place, int which, int v);         /* what the place's delay plays for its page's time v while the
                                                         * pool has no room for it (efx.h efx_slot_time); -1: v */
#ifdef PLAT_HOST
int eng_host_slot_mode(int place, int which);           /* (host only) the mode the place's slot is told: `expect slotmode`
                                                         * (a phaser's style + 3 x SYNC, efx.h efx_ph_style; -1 no place) */
#endif
/* would effect ef, in mode md, find its memory in place's slot (place, which)? The page's list, its PRESETS and its
 * NO MEMORY ask this, and it is the engine's own question -- efx_slot_fits, the free blocks efx_place holds an ask against -- so a
 * row offered and the claim that follows cannot disagree */
int eng_slot_fits(int place, int which, int ef, int mode);
/* the main loop's slice of the pool: memory newly given a place is stale, and it is zeroed here, a slice a call, never
 * in the audio interrupt (efx.h efx_clear_step). Half a millisecond's worth a frame: the default sends' 45 blocks are
 * clear in two frames, and the whole pool in three */
void engine_pool_poll(void);
int engine_ch_tracks(int ch);                            /* the tracks a channel plays (bit t), 0 none */
extern volatile uint8_t eng_midi_trk;                    /* the unset channels' track: set once a frame (ui_frame,
                                                          * before cc_in_drain) from inst_trk() */

/* state for the screen (written by the interrupt) */
extern volatile uint8_t eng_step[NSEQT];                 /* playheads */
float engine_duck_now(int trk);                           /* a track's pump: how far it ducks now, 0..1 (LFO page) */
float engine_glfo_now(void);                             /* the shared LFO's value now, -1..1 (GLO's LFO page) */
int engine_cc_take(uint32_t *pkt);                       /* the main loop: the next CC / Program Change / master-channel
                                                          * note from MIDI in (a USB-MIDI packet), 0 none */
extern volatile uint16_t eng_peak[NALLTRK];              /* meters after the faders, Q14 (to +6 dB): the loudest
                                                          * since the UI took it (and set it to 0) */
extern volatile uint8_t eng_kit_silent;   /* bit t: track t is a kit with no drum unit (three at once, engine.c NDL) */
extern volatile uint8_t eng_drum_hit[NDRUM];             /* eng_hit_trk's last hits (255 = full) */
extern volatile int8_t eng_hit_trk;                      /* the kit whose hits flash: the selected track, or the kit
                                                          * whose black key is held on Arrange or Mix (ui/lights.c leds) */
extern volatile uint32_t eng_drum_hit_ms[NDRUM];        /* and their moments (plat_ms) */
extern volatile uint32_t eng_midi_hit_ms[NTRK];          /* when a note last went out on track t's channel (the MIDI
                                                     * page's port light is aged from it, not from when it drew) */
void engine_trk_held(int trk, uint32_t m[4]);            /* the pitches track trk holds, bit note (a MIDI track: the notes
                                                          * on out) */
extern volatile uint8_t eng_ghost[NTRK];                 /* a muted track's step that would have played: its velocity
                                                          * (the loudest since the UI took it, and set it to 0) */
extern volatile uint8_t eng_voices, eng_voices_max;      /* sounding (the pool's tails too), and the guard's cap */
static inline int eng_voices_shown(void) { return eng_voices < NVOICE ? eng_voices : NVOICE; }   /* (of the sixteen, for the pages) */
extern volatile uint16_t eng_quiet;                      /* blocks in a row the output stayed under -60 dB (to 65535) */
extern volatile uint32_t eng_guard_count;
/* PROF part 6: run/average trip counts, last trip's load, average Q8, ahead+1,
 * consecutive overload reads, frame counter and note-admission steals. No read reset. */
extern volatile uint32_t eng_guard_diag[8];
/* the overload guard's ladder over the effects list's places (the design's "Shedding, like voices"): 0 everything runs,
 * 1 the tracks' Insert 2 is held dry, 2 Insert 1 too, 3 the voices are capped as they always were (8) -- a trip lands at
 * 2 in one block, a further trip while it is there steps to 3, and the release comes down one level per
 * GUARD_STEP_FRAMES. The sends are never shed. `expect shed LEVEL MASK [TRIPS]` is the host's view; the Debug page
 * shows the level, the tracks it holds dry and the trips, and the raw mask is in the log line the first shed writes */
extern volatile uint8_t eng_slot_shed;                   /* the level now */
extern volatile uint32_t eng_slot_shed_count;            /* the trips into it since boot */
uint32_t eng_slot_shed_mask(void);                       /* the tracks whose inserts are held dry now (bit t: track
                                                          * t + 1, the host's and the page's spelling) */
uint32_t eng_guard_avg_q8(void);                         /* the load the overload guard averages, Q8 (MOD VIEW's
                                                          * own guard: pages.c) */
uint32_t eng_guard_run_max(int clear);                   /* the guard's longest run of over-budget blocks since the
                                                          * last clearing read (the margin, spec §3); clear: reset it */
extern volatile uint16_t eng_fq_trips;                   /* the integer sinks' trips: blocks a contribution past its
                                                          * limit healed (fixq.h) */
extern volatile uint16_t eng_heals;                      /* faults caught in the mix (a NaN, a sink's trip): the
                                                          * states cleared */
extern volatile uint32_t eng_heal_cyc;                   /* the slowest heal since the start (plat_cycles) */
extern volatile uint32_t eng_punch_drum, eng_punch_mel;  /* the FX in effect */
extern volatile float eng_pump_db;                       /* the master's pump: its duck now, dB (the Master Out page) */
extern volatile float eng_clip;                          /* the master's CLIP: how deep into its knee now, 0..1 (Master EQ) */
extern volatile uint8_t eng_scene_now, eng_scene_cue;
#define SCOPE_N 256u
extern int16_t eng_scope[SCOPE_N];                       /* the last output samples, for the screen */
extern volatile uint32_t eng_scope_w;
int engine_core2_state(void);
void engine_scope(int trk);                               /* the Engine page's waveform: track trk's newest voice (-1 none) */
int engine_scope_read(int16_t *dst, int n, float *hz);   /* its last samples (n at most) and lowest pitch: how many, 0 when none sounds */
