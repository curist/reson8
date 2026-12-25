/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 effects: the two send-effect tracks (fx I, fx II: one of chorus, delay, lofi, phaser, reverb each,
 * four knobs of its own; the reverb in one of thirteen modes: the plate, one of the PlayStation's SPU
 * reverbs) and the master section (3-band EQ with blend, compressor, limiter, group
 * levels).
 *
 * All run in the audio interrupt. Buffers for the delay and the reverb live in the pool;
 * the caller passes them in (their sizes are the memory plan's). Float, fastmath.h. */
#pragma once
#include <stdint.h>
#include "divs.h"                         /* the delay's divisions: the list's first eleven (a time's name: DIV_NOTE, DIV_MARK) */

enum { FXT_CHORUS, FXT_DELAY, FXT_LOFI, FXT_PHASER, FXT_REVERB, NFXT };
extern const char *const FXT_NAME[NFXT];
/* the reverb's modes: the plate (9W9's combs), then the SPU reverbs of the PlayStation (psx-spx's register
 * sets, as in schwung-psxverb): room, studio small / medium / large, hall, half echo, space echo, chaos echo
 * (almost endless), delay (one echo); then lush, Dattorro's plate at 22.05 kHz; shimmer, lush with its output an
 * octave up fed back (Chordism's, LOOM feebbd13); lush S, lush at Clouds' scale (LOOM 1fb8d33b). Saved by number: a new
 * mode at the end, upstream's numbers */
enum { RV_PLATE, RV_ROOM, RV_STUDIO_S, RV_STUDIO_M, RV_STUDIO_L, RV_HALL, RV_HALF_ECHO, RV_SPACE_ECHO,
       RV_CHAOS_ECHO, RV_ECHO_ONE, RV_LUSH, RV_SHIMMER, RV_LUSH_S, NRV };
#define NSPU RV_ECHO_ONE                           /* the SPU modes: RV_ROOM .. RV_ECHO_ONE */
static inline int rv_lush(int mode) { return mode == RV_LUSH || mode == RV_SHIMMER || mode == RV_LUSH_S; }   /* (shimmer
                                                                                * and lush S are lush's kernel) */
extern const char *const RV_NAME[NRV];         /* "plate", "PSX room", "PSX studio S", ... */
/* the TYPE row's order (LOOM e1bbf4ea RV_ORDER: lush S first, the console's, lush, shimmer, the plate last): a page turns
 * through this, never the numbers, which are what a project saves */
extern const uint8_t RV_ORDER[NRV];
/* a track's TP_ENGINE byte names the effect and, for the reverb, its mode: the "pick", 0..NFXPICK-1:
 * chorus, delay, lofi, phaser, then the reverb's modes in order (FXT_REVERB + mode) */
#define NFXPICK (FXT_REVERB + NRV)
static inline int fx_pick_type(int pick) { return pick < FXT_REVERB ? (pick < 0 ? 0 : pick) : FXT_REVERB; }
static inline int fx_pick_mode(int pick) { return pick < FXT_REVERB ? 0 : pick - FXT_REVERB < NRV ? pick - FXT_REVERB : 0; }
const char *fx_pick_name(int pick);            /* "chorus" .. "phaser", "plate" .. "PSX one echo" (the mode's) */
const char *fx_knob_name(int pick, int k);     /* the four knobs' names (the plate's and the SPU modes' differ) */
uint8_t fx_knob_def(int pick, int k);          /* their defaults (below: the plate's, the SPU modes', lush's) */
/* the knobs and their defaults (stored 0..127), and what the defaults sound like:
 *   chorus      rate depth feedback width        50 86 20 127   0.33 Hz, +-5.5 ms, light feedback, the sides opposite
 *   delay       time fine repeats tone           83 64 56 64    1/8 ping-pong, ~8 repeats to -60 dB (127: held), the
 *                                                               repeats low-passed at 4 kHz and high-passed at 40 Hz
 *   lofi        rate bits smooth width           80 80 64 40    8.4 kHz, 11 bits, half smoothed, the right 3.4 ms late
 *   phaser      freq depth rate feedback         50 90 50 80    466 Hz, +-2.1 octaves, 0.27 Hz, feedback 0.57
 *   plate       size motion tone damp            100 40 44 72   combs x1.43 (feedback 0.88), a little wander, 7.4 kHz, damp 0.45
 *   SPU modes   size decay tone damp             127 64 64 0    the console's own: its delays (x4 of the registers), its
 *                                                               wall feedback, flat, its own reflection filter
 *   lush        size decay tone damp             64 64 56 48    Dattorro's lengths x1 (pre-delay 19 ms), a tail of
 *                                                               ~1.4 s (decay: 0.6 .. 7 s to fall 60 dB, whatever the
 *                                                               size), a little darker, the tank's damping at 0.39
 *   shimmer     size decay tone shimmer          lush's         lush, its damping fixed at 0.2, the fourth knob the
 *                                                               octave's feedback 0 .. 0.45
 *   lush S      size decay tone damp             lush's         Dattorro's lengths x0.25 .. x0.6 (x0.43 at 64),
 *                                                               pre-delay 2 .. 12 ms
 * delay time: 1/32 1/16T 1/32D 1/16 1/8T 1/16D 1/8 1/4T 1/8D 1/4 1/4D of the tempo (one too long for the line, 1.01 s,
 * halved till it fits: 1/4 below 60 BPM, 1/4D below 89, 1/8D below 45), fine +-25 %; delay tone: the repeats' low-pass,
 * 800 Hz .. 19 kHz; reverb tone: a low-pass below the centre, a high-pass above it; plate damp: the combs' damping.
 * SPU size: the delays from x1 of the registers (schwung-psxverb's) to x4 (the console's: the registers count
 * 8-byte units); SPU decay: the wall reflection's feedback, 0.5x .. x1 (64) .. as far as it stays stable;
 * SPU damp: the reflections' low-pass (vIIR) closes. The FX tracks are plain send / return: an effect's output
 * is the wet sound only. */
extern const uint8_t FXT_DEFAULT[NFXT][4];      /* the reverb's row: the plate's */
extern const uint8_t RV_SPU_DEFAULT[4];         /* the SPU modes' */
extern const uint8_t RV_LUSH_DEFAULT[4];        /* lush's (shimmer's and lush S's too) */

#define FX_DLY_LEN 22400              /* int16 samples a side, at half rate (22.05 kHz): 1.01 s plus a 128-sample margin
                                       * (the second core's lag, 256 frames at most), so a 1/4 plays whole down to 60 BPM
                                       * and a 1/4D down to 89 (was 0.5 s, 1/4 down to 120). A delay's run is only the
                                       * line its time needs (efx.h efx_need), not this whole length: only a long time costs
                                       * the pool */
#define FX_RV_LEN 32768               /* int16 samples: the reverb's lines (the plate uses 11.4 k of them; an SPU mode at
                                       * x4 up to 32766: the chaos echo's and the delay's 1FFFh x 4) */
#define FX_RV_LEN_S 16384             /* lush S's ring, int16: its lines end at 10,786 (LOOM 1fb8d33b LU_OFF_S), and a masked
                                       * ring is a power of two (fx.c lu_ring) */
static inline int32_t fx_rv_ring(int mode) { return mode == RV_LUSH_S ? FX_RV_LEN_S : FX_RV_LEN; }   /* a lush-family
                                       * mode's or an SPU mode's ring (the plate addresses its own places: efx.c) */
typedef struct fxslot fxslot_t;
#define FXSLOT_BYTES 5760             /* the chorus line (2048 int16: 4 KB, the lofi's spread reads it too) and the states */
#define FX_STATE_BYTES 1664           /* the kernels' states alone: a slot that owns its line keeps those, and its lines
                                       * are the pool's run (efx.h's efx_slot_t) */

void fx_init(fxslot_t *f, int16_t *dly_l, int16_t *dly_r, int16_t *rv);   /* a slot gets the lines it may use;
                                                                            * a slot without a reverb line (0) has no
                                                                            * reverb (fx I: the memory plan) */
/* a slot whose memory is a run of one pool (efx.h's, efx_slot_t): the effects' lines at the run's head, dl int16 a side
 * (a delay: two lines and its smear) and rvn for the reverb; 0, 0, 0 for a slot with none (the character's seven, the
 * phaser: no line at all). One effect runs a slot, so the chorus's line (the lofi's) is the same head, at most CHO_N
 * int16 of it: fx_clear zeroes that, never the constant */
void fx_grant(fxslot_t *f, int16_t *mem, int32_t dl, int32_t rvn);
void fx_set(fxslot_t *f, int pick, const uint8_t knob[4]);  /* the slot's effect (a pick: the type and the reverb's
                                                             * mode) and its four knobs (0..127) */
void fx_set_keep(fxslot_t *f, int pick, const uint8_t knob[4]);   /* the same, a new effect's lines not cleared: a slot's
                                                                   * memory is the pool's, which gives it clear */
void fx_tempo(fxslot_t *f, float bpm);
void fx_fresh(fxslot_t *f);                                 /* the effect fx_set_keep set starts now, on lines the pool has
                                                             * just cleared: a lush-family reverb skips its own emptying
                                                             * (u->clear) and plays at once (LOOM e1bbf4ea). Its caller
                                                             * knows the lines are clear; nothing else does */
float fx_delay_fb(int v);                                   /* the delay's REPEATS 0..127: its feedback (127: 1, held;
                                                             * 56 ~7.95 repeats to -60 dB, twice as many every 14) */
#define FX_DL_N 11                                          /* the delay's times */
/* the delay's TIME knob's byte: 1/32 .. 1/8D a tenth each (0..115, as they were), then 1/4 (116..121) and 1/4D
 * (122..127), which splits what 1/4's tenth used to be (122..127 was 1/4: the store's converter is the plan's Task 8,
 * project.c's dl_old) */
#define FX_DL_14D 122
static inline int fx_delay_div(int time)
{
    time = time < 0 ? 0 : time > 127 ? 127 : time;
    return time >= FX_DL_14D ? FX_DL_N - 1 : time * 10 >> 7;
}
static inline int fx_delay_at(int d)                        /* the knob in the middle of division d (a click's) */
{
    return d <= 0 ? 6 : d >= FX_DL_N - 1 ? 124 : d == FX_DL_N - 2 ? 118 : 13 * d + 6;
}
float fx_div_len(int i);                                    /* the delay's division i in sixteenths (a test's: the list's own) */
int fx_delay_halves(int time, int fine, float bpm);          /* the times the line halves it (0: as set) */
/* a delay's line a side, int16 at its half rate: fx.c's own arithmetic (delay_secs) at the time, the fine and the tempo,
 * which is what a slot asks the pool for (efx.h efx_slot_need: the fine is part of the ask) */
int32_t fx_delay_line(int time, int fine, float bpm);
void fx_filter(fxslot_t *f, int hp, int lp);                /* the slot's filter page: high-pass, low-pass 0..127 */
/* ---- the filter page's one-poles, on one signal ----
 * fx_source takes a kernel's source through them (a mono send, or the pair's middle); a place that runs the bus pair
 * through the character stage instead of a kernel takes each side through its own (efx.h efx_slot_filter: a send's HP/LP
 * means the same thing whichever effect it holds, the review round 2). The coefficients are the page's and the states
 * are the signal's: one page of two sides keeps one pair of coefficients and two pairs of states. One spelling of the
 * arithmetic, so the two cannot drift */
void fx_filt_coefs(int hp, int lp, float k[2]);               /* the page's two bytes (0..127) -> k[0], k[1] */
static inline float fx_filt_step(float hpc, float lpc, float *hps, float *lps, float v, int hp_on, int lp_on)
{
    if (hp_on) {
        *hps += hpc * (v - *hps);
        v -= *hps;
    }
    if (lp_on) {
        *lps += lpc * (v - *lps);
        v = *lps;
    }
    return v;
}
typedef struct { float hpc, lpc, hps, lps; } fx_filt_t;      /* one signal's: a kernel's source, and its state */
void fx_filt_set(fx_filt_t *f, int hp, int lp);
static inline float fx_filt_run(fx_filt_t *f, float v, int hp_on, int lp_on)
{
    return fx_filt_step(f->hpc, f->lpc, &f->hps, &f->lps, v, hp_on, lp_on);
}
void fx_width(fxslot_t *f, int w);                          /* the delay's PING WIDTH: 0 the echoes centred .. 127 hard
                                                             * left and right (the default), the same power; a target,
                                                             * which the kernel ramps to (~10 ms) */
/* the delay's WOBBLE and SMEAR (LOOM eb136ead; the SEL list's third and fourth extras), 0..127: WOBBLE a tape's drift on
 * each side's read (a 0.31 Hz sine and a low-passed noise, wobble^2 x 4 ms deep), each repeat drifting again; SMEAR two
 * allpasses a side in the loop (gain 0.7 x smear), the send held back as long, so every repeat stays on the beat. Both
 * glide (~10 ms). At 0 and at rest neither's stage runs, and the delay is the plain one, sample for sample */
void fx_extras(fxslot_t *f, int wobble, int smear);
void fx_delay_page(fxslot_t *f, const uint8_t w[3]);        /* the delay's width, wobble and smear (0..127), told as often as
                                                             * wanted: fx_width and fx_extras when a byte moved */
#define FX_WOB_N 92                   /* int16 a side wobble's read needs past the time (4 ms at 22.05 kHz, 88, and the
                                       * read's interpolation): what a delay with WOBBLE on asks for more (efx.c) */
#define FX_SMEAR_ROOM 1566            /* int16: the room past a delay's two lines smear asks for (upstream's EFX_SMEAR_N);
                                       * its four allpasses (190, 64, 200, 68) and the send's wait (261) use 783 of it
                                       * since the delay runs at half rate (LOOM d9c9ca4b: the same times in slots) */
void fx_smear_room(fxslot_t *f, int16_t *at, int32_t n);    /* the room past a delay's lines its smear may use (n int16 at
                                                             * at; under FX_SMEAR_ROOM: none, and smear does not run) */
/* process n frames of the send (mono in) into out L/R (added) */
void fx_process(fxslot_t *f, const float *in, float *out_l, float *out_r, uint32_t n);
/* the same for a send that arrives lag samples late (0..256: the engine runs the effects a block behind, on the
 * second core): the chorus, the delay and the plate put it back in time in their lines (their output as without the
 * lag, but for the lines' rounding); the SPU modes take it as that much more pre-delay. fx_lags: the effect is one of
 * those (the lofi and the phaser have no line to hide it in: the engine runs them in time) */
void fx_process_lag(fxslot_t *f, const float *in, float *out_l, float *out_r, uint32_t n, int lag);
/* the same kernels on a place that carries a dry pair (a slot, efx_slot_run): the pair's middle drives the effect, the
 * wet comes back into out_l / out_r (added), in time (no lag: the engine's sends are the only late ones) */
void fx_process_bus(fxslot_t *f, const float *l, const float *r, float *out_l, float *out_r, uint32_t n);
/* the same from a place that carries a pair and arrives lag samples late: a send on the catalog is still the engine's
 * send (a block behind, fx_process_lag's 0..256), and it runs on a pair, so the lag reaches the kernels through the
 * pair's middle (efx_slot_run_lag). fx_process_bus is this with lag 0 */
void fx_process_bus_lag(fxslot_t *f, const float *l, const float *r, float *out_l, float *out_r, uint32_t n, int lag);
int fx_lags(const fxslot_t *f);
void fx_clear(fxslot_t *f);                                 /* its lines and states at rest, its settings kept; only
                                                             * the int16 its grant gives it (fx_grant, fx_init) */
int fx_has(const fxslot_t *f, int pick);                    /* the slot can do this effect (reverb needs its line) */
int fx_awake(const fxslot_t *f);                            /* the slot works this block: its input heard, or its line
                                                            * still ringing (a delay or reverb sleeps on silence; the
                                                            * others always work) */

/* ---- master ---- */
/* the master's knobs, three pages: EQ (low, mid, high; 64 flat, then CLIP), Master FX (the effect, knobs 1 and 2, the
 * mix; its knob 3 and extras after the out page's), out (drums, melodic, comp, pump); then the out page's list (SEL): what
 * the pump follows, its release, accent, and the level (the drive into the limiter). Value 3 was the EQ's blend, gone.
 * Master FX (after the EQ, before the compressor): a slot of the one effects list (dsp/efx.h) on the whole mix -- any
 * effect of the catalog, MS_CTYPE its id, MS_CAMT / MS_CTONE / MS_CK3 its knobs, MS_CMIX its mix (0: the stage off), MS_CX1..4
 * its extras (the reverb's mode the first). The engine sets the slot (engine.c mst_slot_set) and its memory comes from the
 * pool after the sends'; master_process runs it on the pair (efx_slot_run_master, from the flash) once master_slot has bound it.
 * Tape's wow (0.55 Hz, a 6 Hz flutter an eighth as deep, ~1 .. 6 cents by the amount times the mix, not mixed: no comb with
 * the dry) is its block of the pool's (efx.c wow_run).
 * PUMP (X0X's master PUMP): every hit of its source lowers the whole mix by up to 24 dB (rising in 12 ms) and
 * lets it swell back over the release; it is keyed by the sequencer, not by audio, so a muted track drives it
 * too. pump by: PB_KICK any kick of a kit (its first key, or a key on the kick model), PB_T1.. (a kit: its kicks) any note of
 * track 1..8, PB_METRO the metronome's click. release 0..127: 10 .. 1500 ms (60 = 107 ms, X0X's); accent
 * 0 / 1: a hit pumps by its velocity (0.5 .. 1 of the depth) or always fully. */
enum { MS_EQ_LO, MS_EQ_MID, MS_EQ_HI, MS_CLIP, MS_CTYPE, MS_CAMT, MS_CTONE, MS_CMIX,
       MS_PERC, MS_MEL, MS_COMP, MS_PUMP, MS_PUMP_BY, MS_PUMP_REL, MS_PUMP_ACC, MS_LEVEL,
       MS_CK3, MS_CX1, MS_CX2, MS_CX3, MS_CX4,
       MS_DFILT, MS_MELF, MS_MFILT, MS_FRES, NMS };   /* (CLIP is [3], in SETG's head; the nine past sixteen are the section MSTX's: the
                                                         * slot's MS_CK3 .. MS_CX4, then the master filters': the drums' and the melodic's
                                                         * (MS_FILT_OFF: none) and the combined filter's cutoff and resonance) */
#define MS_FILT_OFF 64                /* a filter value at its centre: the filter is off */
#define MS_HEAD 16                    /* the values SETG's head holds (project.c); the rest are MSTX's */
#define MS_NKNOB 12                   /* the knobs' places (EQ low, mid, high, drive 0..3, Master FX's slot 4..7, out 8..11); MS_PUMP_BY.. the out page's list */
enum { PB_KICK, PB_T1, PB_METRO = PB_T1 + 8, NPB };
#define MS_PUMP_REL_DEF 60
extern const char *const MS_NAME[NMS];
typedef struct master master_t;
#define MASTER_BYTES 1136             /* (fx.c checks it: 1,132 B on the device; 1,136 on the host, whose slot pointer is 8 B) */
/* the master filters (MS_DFILT, MS_MELF, MS_MFILT, MS_FRES; LOOM b41d5db, fdfddc0, ae0f33d): a 12 dB state-variable filter (Cytomic's) on the drums
 * (every kit's pair and its two sends), on the melodic group (the synth tracks' pair and sends) and on the whole mix (after the
 * compressor and the level, before CLIP), one resonance for the three. A knob's cutoff: left of the centre a low-pass (20 kHz at 61
 * down to 60 Hz at 0), right a high-pass (20 Hz at 67 up to 8 kHz at 127); MS_FILT_OFF 62..66 is off and the stage skipped, sample
 * for sample. master_filter_hz: a knob's cutoff (0: off; negative: a high-pass's, as -Hz). */
enum { MF_DRUMS, MF_MEL, MF_MIX, NMF };
float master_filter_hz(int v);
float master_filter_db(int v, int r, float hz);             /* its response at hz (the page's picture): knob v, resonance r */
int master_group_on(const master_t *m, int k);              /* the drums' (MF_DRUMS) or the melodic group's filter on or fading */
void master_group_filter(master_t *m, int k, float *l, float *r, float *s1, float *s2, uint32_t n);   /* a group's pair and
                                                             * its two sends (mono; 0: none) in place, when on or fading */
void master_filters_block(master_t *m, uint32_t n);         /* each filter's plan over the block, once, before its stretches */
#ifdef PLAT_HOST
int master_filter_sends(int k);                             /* (host: group k's last stretch filtered its sends; 0: skipped, all
                                                             * silent, as the unit does -- the load model, host.c mfilt_cost) */
int master_filter_running(const master_t *m, int k);        /* (host: filter k's mode running, a fade's included: 1 a low-pass, 2
                                                             * a high-pass, 0 off; else the knob's, about to start) */
#endif
/* The master's own busy byte, in the padding of its head (fx.c asserts the place): bit k, filter k's knob is off the centre; bit
 * 3 + k, its mode is running (fading out included). The engine's picks read it with no call into the flash. */
#define MASTER_BUSY_OFF MS_DFILT
static inline int master_mf_busy(const master_t *m)         /* any filter on or fading */
{
    return ((const uint8_t *)m)[MASTER_BUSY_OFF] != 0;
}
static inline int master_mix_busy(const master_t *m)        /* the mix's on or fading */
{
    return (((const uint8_t *)m)[MASTER_BUSY_OFF] & (4u | 32u)) != 0;
}
/* The master's stages are master_process_core's (RAM). With the mix's filter on or fading the engine calls
 * master_process_mix (flash) instead: it runs the core with the compressor off and the level at rest, and puts pass 1 (the
 * compressor and the level) and the filter between the master's slot and CLIP through efx_slot_run_master's post hook. master_process is both, for the host's tests. */
void master_process_core(master_t *m, float *perc_l, float *perc_r, float *mel_l, float *mel_r, float *out_l,
                         float *out_r, uint32_t n);
void master_process_mix(master_t *m, float *perc_l, float *perc_r, float *mel_l, float *mel_r, float *out_l,
                        float *out_r, uint32_t n);
#ifdef PLAT_HOST
extern uint32_t master_mix_runs, master_mix_miss;           /* the mix path's blocks, and those in which the hook did not run once */
#endif
void master_init(master_t *m);
void master_clear(master_t *m);                             /* its states at rest, its settings kept (its slot's: the
                                                             * engine's heal, efx_slot_clear) */
void master_set(master_t *m, int p, int v);                 /* 0..127 (EQ 64 = flat; the effect 0..NEF-1; pump by
                                                             * 0..NPB-1, accent 0..1; the slot's values are stored here
                                                             * and reach it through the engine: mst_slot_set) */
int master_get(const master_t *m, int p);                   /* a value as it stands (the slot is set from MS_CTYPE ..
                                                             * MS_CMIX and MS_CK3 .. MS_CX4: engine.c) */
int master_max(int p);                                      /* a value's top: 127, NPB - 1, 1, or the effect id's
                                                             * NEF - 1 */
struct efx_slot;
void master_slot(master_t *m, struct efx_slot *s);          /* the master's slot, bound once (engine_init; 0: none, the
                                                             * dsp_hash program's master): master_process runs it on the
                                                             * pair after the EQ. A slot that holds nothing, or whose
                                                             * memory is refused or not yet clear, passes dry (efx.h) */
float master_pump_ms(int v);                                /* the pump's release, ms */
/* a hit on pump source src (PB_*), velocity 1..127: the pump drops if it follows src (the audio interrupt) */
void master_key(master_t *m, int src, int vel, int kit);   /* kit: a kit's hit (only the melodic group ducks) */
/* perc and mel: the two groups (stereo, in place), summed with the fx returns (added into mel) */
void master_process(master_t *m, float *perc_l, float *perc_r, float *mel_l, float *mel_r, float *out_l, float *out_r,
                    uint32_t n);
int master_lifts(const master_t *m);                        /* its levels lift a quiet signal over 6 dB, by its settings (not its
                                                             * slot's effect: efx.h efx_lifts) */
float master_gr_db(const master_t *m);                      /* the compressor's gain reduction (UI) */
float master_pump_db(const master_t *m);                    /* the pump's, now (UI: falls back slowly) */
float master_clip_depth(master_t *m);                       /* CLIP's meter, once a block: how deep into its knee the block's
                                                             * peak went, 0 .. 1, held and falling (the Master EQ page) */
typedef struct { float p, ic1, ic2, gain; uint32_t rnd; uint8_t kind; } fx_riser_t;   /* the riser's state (kind: 0 none,
                                                                                    * 1 rising, 2 its tail) */
void fx_riser(fx_riser_t *rs, int kind, uint32_t at, uint32_t len_six, float six, float *l, float *r, float *snd,
              uint32_t n);                                 /* the riser added into l, r and FX II's send snd */
#ifdef PLAT_HOST
extern const unsigned master_bytes;                         /* sizeof(master_t), for the host's record against MASTER_BYTES */
extern int fx_host_stage;                                   /* the host's master taps (host.c LOOM_MST) */
extern int fx_host_sleepless;                               /* a master, a delay's sway and a send's filter that never rest (the
                                                             * tests' reference) */
extern uint32_t fx_host_sways;                              /* the pieces a delay under wobble rested */
void fx_host_delay_count(fxslot_t *f);                      /* a delay's count of its quiet held at its end (to compare states: at
                                                             * rest it stands, awake it runs on) */
extern uint32_t fx_host_rests[4];                           /* the stretches rested: its front, its back, the mix path's compressor, a filter */
void fx_host_lim_unheard(master_t *m);                      /* a limiter's envelope that is not over its threshold, cleared (to compare states) */
float fx_host_clip_knee(float s);                              /* the master's CLIP knee and soft ceiling, for the host tests */
float fx_host_soft_ceiling(float s);
float fx_host_pl_get(int16_t w);                    /* the plate's word read and written (fx_test: against upstream's) */
int16_t fx_host_pl_put(float v);
int fx_host_delay_x(const fxslot_t *f);           /* 1: the delay works an extra (WOBBLE, SMEAR or their glides not at
                                                    * rest), 0: it is plain (efx_test's) */
int32_t fx_host_delay_target(const fxslot_t *f);   /* the delay's time target now, samples: efx_test's -- a line growing
                                                    * keeps the one it had (efx.c slot_render's fx_tempo) */
#endif
