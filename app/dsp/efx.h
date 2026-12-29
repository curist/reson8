/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8's effects catalog (the one effects list: docs/superpowers/specs/2026-11-29-one-effects-list-design.md): every
 * slot picks from one list -- a track's two inserts, FX 1 / 2 and the master (the send slots and the master section:
 * fx.c, the character stage: synth.c) -- and a place's memory is one question the catalog answers (efx_need).
 *
 * Rows are upstream's (`app/dsp/efx.h` in fm1-loom's origin/main): a row is an effect's name, its group, whether it
 * runs on the voices, the knobs' words, their defaults and kinds, and the SEL page's extras. A page's fourth knob is
 * the mix and is in no row: every place mixes dry and wet, and how is the slot runner's. Data only: no DSP lives here
 * yet, the kernels stay where they are.
 *
 * The numbers are fixed, and a new effect is only ever appended: the pick is saved by number, so a number's effect
 * never changes and an older project's byte still means what it meant. */
#pragma once
#include <stdint.h>
#include "fx.h"               /* the reverb's modes (RV_*): the catalog's one reverb row rides them */
#include "audit.h"            /* HOST_INSTR, audit_range_t: the host audit's (efx_host_slot_range) */

/* the character's seven in synth.h's order (CT_OFF .. CT_SAMPLER: their number is the catalog's), then the sends'
 * five, appended in landing 2b's order (the ids are saved: lofi, phaser, chorus, delay and the reverb after them), then
 * the residual rows as landing 4 lands them (efx_ins.c: tremolo, autowah, univibe, juno, rat, rumble), then the gate
 * (landing 6, LOOM d3c06339: appended, its id 19 ours -- upstream's is 19 only by the same count) */
enum { EF_OFF, EF_DRIVE, EF_FOLD, EF_CRUSH, EF_RING, EF_TILT, EF_TAPE, EF_SAMPLER, EF_LOFI, EF_PHASER, EF_CHORUS,
       EF_DELAY, EF_REVERB, EF_TREMOLO, EF_AUTOWAH, EF_UNIVIBE, EF_JUNO, EF_RAT, EF_RUMBLE, EF_GATE, NEF };
/* the effects that lift a quiet signal by 6 dB or more against the dry one at some knobs, in a place after the voices: the
 * drive up to 24.5 dB, the fold 17, the autowah 18, the rumble 14 (under 200 Hz), the rat 8, the tilt 6. Behind one a voice's low
 * level is not a quiet voice (synth.c amp_heard). The tape lifts by its amount alone (2 dB at 64, 6 at 85, 13 at 127): on a send
 * and the master from EF_TAPE_LIFTS up; on a track it runs in the voice, before the amp. The delay and the reverb gain on a
 * held tone only what their own repeats add, so a tail keeps its place under its note; the others stay under 5 dB
 * (tests/host/fx_test.c lift_tests measures them all) */
#define EF_LIFTS (1u << EF_DRIVE | 1u << EF_FOLD | 1u << EF_AUTOWAH | 1u << EF_RAT | 1u << EF_RUMBLE | 1u << EF_TILT)
#define EF_TAPE_LIFTS 85
static inline int efx_lifts(int ef, int amount)              /* on a send or the master: its effect and its first knob */
{
    return (EF_LIFTS >> (ef & 31) & 1u) || (ef == EF_TAPE && amount >= EF_TAPE_LIFTS);
}
/* the groups a page's PRESETS steps through (upstream's names and order) */
enum { EFG_NONE, EFG_DIRT, EFG_COLOR, EFG_MOVE, EFG_SPACE, NEFG };
NAMES_EXT(EFG_NAME, NEFG);
/* a knob's value's kind: as it reads on the page (a number 0..99, a percentage, bipolar with 64 at 0), the LFO's rate
 * (synced divisions, then Hz: efx_lfo_hz), one of a list (efx_list_name), a division of the tempo, a ratio (ring's).
 * Upstream's order; not saved, and every reader names them */
enum { EK_NN, EK_PCT, EK_BIP, EK_SYNC, EK_LIST, EK_DIV, EK_RATIO };
typedef struct {
    name_t name;
    uint8_t group;                           /* EFG_* */
    uint8_t voice;                           /* 1: on a track it runs on each voice (ring: the note's pitch; tape: its
                                              * wow bends the voices), so a track's Insert 1 is no bus stage for it and
                                              * runs it in the voice path instead (synth.c char_prep). A bus stage has no
                                              * pitch to bend, so nothing else is one */
    uint8_t word[7];                         /* the three knobs' words, then the SEL extras (efx_knob_name): 0 where an
                                              * extra is absent */
    uint8_t def[3], kind[3];                 /* the knobs' defaults (0..127) and kinds (EK_*) */
    uint8_t xdef[4];                         /* the extras' */
    uint8_t hears;                           /* 0 every row; 1: on a kit it hears the kicks alone (landing 4's rumble:
                                              * efx_slot_run_in's `in`). Read only through efx_hears */
    uint8_t tail;                            /* 0 every row; 1: its kernel answers whether it still rings (landing 4's
                                              * rumble: efx_slot_rings asks efx_ins_rings) */
} efx_info_t;
extern const efx_info_t EFX[NEF];
/* the list's and PRESETS' walk: the ids in upstream's order of the rows this build has (the ids are appended, so a
 * walk of the ids would put a second group heading after the last). A page walks this, never the ids */
extern const uint8_t EF_ORDER[NEF];
text_t efx_list_name(int ef, int k, int v);   /* an EK_LIST knob's value's name ("" where none: juno's modes, the
                                                    * gate's patterns) */
/* the gate's patterns (LOOM d3c06339: Open-XY's Trance Gate, MIT; efx_ins.c): their names, and the 16 steps' levels
 * (0..255) of pattern pat with vary 0..127 taking open steps away -- a pattern past the list plays pattern 0 ("all").
 * Control rate: a pattern or vary change, the page's picture */
#define EFX_NGATE 24
NAMES_EXT(EFX_GATE_N, EFX_NGATE);
void efx_gate_levels(int pat, int vary, uint8_t lv[16]);
/* an EK_SYNC knob (the LFO's rate): synced divisions 0..7 at the tempo, then 0.1 .. 30 Hz -- the synth's own LFO's
 * (synth.c synth_lfo_hz, declared again here: synth.h includes this header) */
float synth_lfo_hz(int v, float bpm);
static inline float efx_lfo_hz(int v, float bpm) { return synth_lfo_hz(v, bpm); }
int efx_hears(int ef);                       /* the row's `hears`: 1 where a kit's slot feeds the effect the kicks */
#ifdef PLAT_HOST
extern uint32_t efx_host_hears;              /* (the host's seam: a mask of catalog ids efx_hears also answers 1 for --
                                              * EFX is const, so a test cannot set the row) */
#endif
NAMES_EXT(EF_NAME, NEF);       /* the same names in the ids' order (tp_info_par's value list) */
text_t efx_knob_name(int ef, int k);    /* k 0..2 a knob ("-" where the effect has none), 3..6 an extra (0: the
                                              * effect has no such extra; 7 and up: 0) */
text_t efx_knob_word(int ef, int mode, int k);   /* the same names in the reverb's mode: the plate's second knob is
                                                       * its motion, the SPU modes' and lush's its decay (fx.c's
                                                       * fx_knob_name); shimmer's DAMP extra (k 4) is its shimmer */
/* an extra's value's name (x 0..3, the SEL list's rows): the phaser's STYLE (phaser, jet, deep) and SYNC (off, 1 .. 8
 * bars) -- upstream's synth.c slot_info names, 4734f38f PH_STYLE_N, PH_SYNC_N -- 0 where the extra is a plain share. A
 * byte past the list reads as it plays. The reverb's type is its mode (RV_NAME), not one of these. efx_extra_top: the
 * top a turn holds the extra to (STYLE 2, SYNC 4, a share 127) */
static inline int efx_extra_named(int ef, int x) { return ef == EF_PHASER && (x == 1 || x == 2); }   /* it has one (what
                                                       * plays asks this: no text on the audio path, names.h) */
text_t efx_extra_name(int ef, int x, int v);
int efx_extra_top(int ef, int x);
/* the song's place in sixteenths as the stretch being rendered begins, and its increment a frame (LOOM d3c06339's
 * efx_song; the gate's and jet's): the engine's (engine.c song_place, render_sub), set before either core starts on the
 * stretch -- the voices' slots, then the master's, both done before the next stretch's. It counts round at EFX_SONG:
 * whole rounds of every rate's 16 steps and of 1, 2, 4 and 8 bars. efx_song_set is the one writer (the engine's, and
 * the host tests') */
#define EFX_SONG 384
#define EFX_SONG_INC0 (120.0f / (15.0f * 44100.0f))   /* (the increment both boot at: 120 BPM's, efx.c efx_song_inc) */
extern volatile float efx_song, efx_song_inc;
void efx_song_set(float six, float inc);
/* a place moved on by one add (under a round more), back into the round: the engine's run-on and a row's piece */
static inline float efx_song_wrap(float x) { return x >= (float)EFX_SONG ? x - (float)EFX_SONG : x; }
/* an effect and its mode as fx.h's one pick, and back (a project keeps the two apart: TP_ENGINE is efx.h's id and
 * TP_FXMODE the mode, synth.h fx_pick_stored). -1: no catalog effect, or one of the character's seven, which no place
 * runs as a kernel */
int efx_pick(int ef, int mode);
int efx_ef_of_pick(int pick);
int efx_mode_of_pick(int pick);
/* the mode a slot runs for a stored byte: RV_*, and a byte past them (a corrupt store's) is the plate -- efx_slot_set's
 * own rule, and efx_need's, so the pages that print a mode (pages/slots.c slot_mode, fx_label, the TYPE row) print what
 * sounds. The stored byte is never rewritten (the review, round 2: the Sends label wrapped it with NRV and read
 * "PSX half echo" while the audio ran the plate) */
static inline int efx_mode_run(int mode) { return mode >= 0 && mode < NRV ? mode : 0; }
/* a phaser's mode (efx.c phaser_mode): 0 the allpass phaser; jet and deep (STYLE 1, 2) their style plus 3 x SYNC
 * (0 free, 1..4 the bars: 1, 2, 4, 8), so a SYNC change is a mode change -- the runner fades a block and starts it from
 * rest, as a style change (SYNC's phase jump was a click). Its style and its SYNC back: */
static inline int efx_ph_style(int mode) { return mode > 0 ? mode % 3 : 0; }
static inline int efx_ph_sync(int mode) { return mode > 0 ? mode / 3 : 0; }

/* ---- the memory an effect needs, in blocks ----
 * A block is EFX_BLOCK bytes: EFX_INS_N int16, the pool's unit. efx_need is the run a place gives its slot; a place
 * that finds none passes dry (a send: silent). The tempo is the module's, set by the caller (efx_tempo, as fx_tempo
 * is for a send slot): a delay's time is a division of the tempo, so its blocks follow it and no call carries 120. */
#define EFX_BLOCK 2048u                       /* bytes */
#define EFX_INS_N 1024                        /* int16 a block */
_Static_assert(EFX_BLOCK == 2u * EFX_INS_N, "a block is EFX_INS_N int16");
#define EFX_SMEAR_N 128                       /* int16 after a delay's lines: the runner's ramps read there */
void efx_tempo(float bpm);                    /* the tempo efx_need reads a delay's time at (<= 20 is ignored, as
                                               * fx_tempo's) */
/* the audio block's frames, for the fades a place arms inside one of its stretches: an effect changed fades over one
 * BLOCK and a delay's line growing over four (efx.h), whatever a stretch's own size -- the sequencer's stretches can be
 * a frame long, and a fade armed on one of those must not be four frames. The app sets it once (engine_init). Until it
 * is set a block is 256 frames, the app's own */
#define EFX_BLOCK_N 256
void efx_block(int frames);
/* a knob's and the mix's glide, frames (~10 ms, the time constant): a call of m frames goes m / (m + EFX_GLIDE_N) of
 * the way. The runner's (efx.c) and the rows' kernels' (efx_ins.c: juno's reads gliding to a new mode) one number */
#define EFX_GLIDE_N 441.0f
/* the blocks effect ef needs in a place: a track's slot, a send, the master's (EFXP_*). mode is the effect's own
 * where it has one -- the reverb's RV_* mode; the delay's TIME byte, whose line is the time at the tempo *and its fine
 * at the centre* (the signature carries no fine: a caller whose fine is turned away from it asks for what its own line
 * then is). Everything else ignores mode. 0 for the character's seven: their stage's state is the slot's own (its
 * chbus_t), so they ask for no memory -- except tape on the master and on a send, whose wow (tape's pitch wobble, which
 * a track's tape does on its voices) is one block of the pool: efx_wow_t, its two 128-sample lines and its phasors
 * (below), with no kernel states at its head. A track's tape asks none (it bends its voices, and a kit's has no wow), and the
 * sampler asks none anywhere.
 *
 * A run is bytes: the effect's lines, and FX_STATE_BYTES at its head for the kernels' own state (the slot below keeps
 * none of it: sixteen places would be 29,696 B, and a slot's lines are the pool's anyway), rounded up to blocks. So
 * the phaser asks one block for its numbers alone, the chorus and the lofi three (their 2,048-int16 line and those
 * states), a reverb its ring and those states -- the plate 12 (11,432 int16 in 12,288 leaves room for them), lush and
 * the SPU modes 33: they mask their ring with FX_RV_LEN - 1, so the ring owns all 32,768 int16 and the states sit
 * after it.
 *
 * The numbers, and why they are what they are:
 *   the delay      its time in int16 at 22.05 kHz (the line runs at half rate), both sides, EFX_SMEAR_N, and a send's
 *                  256 frames more (the engine runs the sends a block behind; fx_lags)
 *   chorus, lofi   2: their line is the chorus's 2048 int16 (fx.c CHO_N), which the lofi's spread reads too, and both
 *                  places get it (a send's lag fits inside it)
 *   the reverb     the plate 12 (it addresses its own places in the line: 11432 int16 -- the four combs' room and the
 *                  four allpasses, fx.c's RV_CAP and RV_AP, which fx.c keeps static, so efx.c holds a copy of their
 *                  sum: a comb's length changed there changes it here in the same commit, and the landing that edits
 *                  fx.h (plan Task 6) is where it becomes one shared constant), lush, shimmer and every SPU mode 33:
 *                  their addresses are masked with FX_RV_LEN - 1 (fx.c's do_lush / do_spu through lu_at and psxrev.h's
 *                  spu_rd / spu_wr), so their ring is the whole line whatever their own lines end at. lush's lines end
 *                  at 26672 int16 (27 blocks), shimmer's window after them at 28720 -- a port that gives a mode its
 *                  own ring takes 27, and this table changes with it. lush S 17: its lines end at 10786, its masked
 *                  ring FX_RV_LEN_S 16384 (upstream's compare-wrapped ring is 11)
 *   tape           1 on the master and on a send: its wow's block (efx_wow_t, 532 B), and no kernel states; 0 on a
 *                  track
 *   tremolo        0 in every place: its gains and its phase are the slot's own (efx_ins.h efx_ins_st_t), no line
 *   autowah        0 in every place: its filters' integrators and its level are the slot's own, no line
 *   univibe        0 in every place: its allpasses' states, its lamp and its phase are the slot's own, no line
 *   juno           1 in every place: its line, EFX_INS_N int16 (the pair's middle at 1/8192), and no kernel states at
 *                  its head (its poles, its reads' delays and its phase are the slot's own)
 *   rat            0 in every place: its poles, its powers and its gain are the slot's own, no line
 *   rumble         2 in every place: 1,820 int16 -- its places (six, at the run's head: its own, never fx.c's states),
 *                  its two diffusers (89 and 137) and its four lines (293 .. 503, at 1.38 kHz); upstream's 2
 *   gate           0 in every place: its gain, place and levels are the slot's own (efx_ins.h efx_ins_st_t), no line
 *   jet, deep      1 in every place (the phaser's STYLE 1, 2: its mode): its line, EFX_INS_N int16, and no kernel
 *                  states at its head (its filters, its write index and its sweep's phase are the slot's own); the
 *                  allpass phaser's 1 is its states alone, so a style turn on a slot that holds the phaser always fits
 *
 * Where an ask is made: a track's slot, a send (its run hides the engine's lag), the master's. */
enum { EFXP_TRACK, EFXP_SEND, EFXP_MASTER };
int efx_need(int ef, int mode, int place);

/* ---- the one pool ----
 * A place with a line takes a run of blocks from one pool; a place that finds none does not run (a track's slot passes
 * dry, a send is silent). EFX_MAX is the masks' extent -- the ceiling the design sizes for, never the count the build
 * holds -- so the masks are three words whatever the pool's count is.
 *
 * The storage is handed in, never declared here: efx_pool_set installs mem and the count, efx_nb (0: no pool, every
 * ask refused). A build decides how many blocks it can spare, so the module declares none of them: the app installs
 * its own array.
 *
 * First fit: efx_fit gives the first run of `need` free blocks, -1 when the pool has none. A caller marks what it took
 * (efx_mark) so the next ask cannot have it. Where the free blocks would do but are not in a row, efx_place packs the pool:
 * the held runs slide down, whole and in one go, until the ask has its row, and an effect playing from one goes on sample
 * for sample. So an ask is refused only when the free blocks are too few in all. One packing a block, which moves each
 * held block once at most (EFX_NB - 2 blocks, 128 KB of the app's 66): a second ask that needs one in the same block waits
 * for the next, and so do the asks after it. The sends and the master keep theirs in efx_send_used; efx_send_wait is
 * 1 while one of them waits for memory and 2 while the pool starts over (a project load gives every run back, and the
 * sends claim first after two blocks).
 *
 * Memory newly given is stale and is zeroed a slice at a call, never in the audio interrupt: efx_clear_step zeroes 64
 * int16 at the pool's cursor and returns how many int16 are still stale (0: the pool is clear). efx_pool_reset makes
 * every installed block stale again, so a run is not to be played from until the cursor has passed it; the reset is the
 * interrupt's and the step the main loop's, so a step whose map moved before it wrote (a reset, a grant, a packing)
 * writes nothing and starts over: it never zeroes a block that was given out or moved onto since it was picked, and never
 * reports one clear. A slice and its bookkeeping are written with the interrupt held off. */
#define EFX_MAX 80u                           /* blocks: the masks' extent, never the count installed */
extern int16_t *efx_pool;                     /* the installed storage (EFX_INS_N int16 a block); 0: none */
extern int efx_nb;                            /* the blocks installed: 0 means no pool */
void efx_pool_set(int16_t *mem, int nb);      /* hand the pool its storage and count (mem 0 or nb <= 0: no pool) */
/* a set of the pool's blocks, a bit each, in 32-bit words (block b: w[b / 32], bit b % 32) */
typedef struct { uint32_t w[(EFX_MAX + 31) / 32]; } efx_mask_t;
void efx_mark(efx_mask_t *m, int at, int nb);         /* the blocks at .. at + nb - 1 into m */
int efx_meets(const efx_mask_t *m, int at, int nb);   /* any of them in m */
int efx_fit(const efx_mask_t *m, int need);           /* the first run of need blocks none of m, -1; need <= 0 fits at 0 */
extern efx_mask_t efx_send_used;              /* the blocks the sends and the master hold */
extern uint8_t efx_send_wait;                 /* 1: a send or the master waits for memory; 2: the pool starts over */
void efx_pool_reset(void);                    /* the pool's masks empty, every installed block stale, efx_send_wait 2 */
int efx_clear_step(void);                     /* zero 64 int16 more of the pool; the int16 still stale */
#ifdef PLAT_HOST
extern void (*efx_host_clear_hook)(void);      /* (the host's: called inside a clear step, where an audio interrupt's
                                               * reset or grant would land -- efx_test's; 0 in the firmware) */
extern uint32_t efx_host_clear_steps;                        /* (efx_test's: the pool's clear steps that zeroed a
                                                              * slice -- a shed slot's return must not add one) */
void efx_host_clear_reset(void);                            /* (the scenario's "efxclearsreset": from zero again) */
extern uint32_t efx_host_renders;                           /* (efx_test's: the blocks the runner took -- a shed slot's
                                                              * kernel stopping is this number staying put) */
extern uint32_t efx_host_in_seen;                           /* (engine_slot_test's: blocks slot_render took with a side input
                                                              * that held a non-zero sample -- cleared by the test) */
#endif

/* ---- a slot: one place's effect, its memory and its glides ----
 * A track's **Insert 1** holds any effect of the catalog (landing 3 of 90; the character's seven among them), read
 * where its fields are (`TP_CTYPE..TP_CMIX` and `TP_S1MODE..TP_S1X4`): the synth tells the slot (synth.c ins_tell), so
 * the level-dependent types run the stage on the track's summed, post-amp, post-pan pair, and a `voice` entry (ring,
 * tape) is left to the voices.
 *
 * A place -- a track's Insert 1 or 2, FX 1 or 2, the master -- is one slot: the effect its page picked, the three knobs
 * and the mix, the SEL extras (the delay's fine and width, the reverb's type and damp, the chorus's and the lofi's width,
 * the phaser's feedback), the run of the pool it holds and every state its effect keeps. efx_slot_run is the one place a
 * block is rendered: the bus pair in and out, the effect's wet mixed into it by the mix knob; a place that has no memory,
 * or whose run the pool has not cleared yet, passes its signal dry.
 *
 * The master's slot is one of those places, and the runner renders it: master_process (fx.c) calls efx_slot_run_master on
 * the pair after the EQ, a far call from the RAM code into the flash. It claims, keeps and gives back its run like every
 * other place, and a slot whose ask the pool refuses (or whose run is not yet clear) passes the pair dry. Tape's wow, on
 * the master and on a send, is run on the pair before the dry is copied for the mix (wow_run: not mixed, so no comb with
 * the dry), in the block the tape's ask holds.
 *
 * Nothing allocates: efx_slot_alloc asks the pool for the wanted effect's run (efx_slot_need: the delay's fine is part
 * of the ask), first fit beside every other slot's, and a place without memory says so by running dry. The clear is the
 * pool's (a slice a call, in the main loop): a new run is stale, and the slot is silent till the cursor has
 * passed it.
 *
 * The glides are the whole of landing 2's smoothing. The pool's five take their knobs a 32-frame piece at a time
 * (fx.c's own, ~10 ms), the character's numbers per piece through char_bus, and the mix across the block a sample at a
 * time. A slot at rest runs as its kernel always did. An effect changed while one plays fades the old one to dry over
 * one block and starts the new one from silence (its mix from 0, its states at rest, its memory taken once).
 *
 * A delay whose line has to grow -- its time or its fine moved up, a slower tempo, WOBBLE or SMEAR turned on, so the
 * run it holds is too short -- is a memory event, not a turn. It asks first whether the pool has the room (its free
 * blocks and the slot's own). If not, nothing fades: the delay plays on, on the run it has, at the last time, fine and
 * tempo its line held (efx.c delay_keep; a tempo its line holds that time at is followed), with no wobble or smear it
 * has no room for, and asks again each block.
 *
 * If there is room, it starts again on a longer line: the read pointer cannot be moved past the line it has, and
 * re-granting it means its bytes are stale. So its wet goes to dry over four blocks and STAYS there while it re-grants
 * and the pool clears the wider run, held at the share the mix leaves the dry (1 - mix: the level it has in the mix, no
 * swell), and it comes back at its mix on the empty line -- its echoes then build from nothing, so the level only rises
 * where it had one. The old effect keeps the time it had until the wider run is in, so its read never runs past the
 * line it holds; slot_start takes the new one on the empty run. Where another place took the blocks during the fade, or
 * the page went back to a time the run it had holds, it starts again on that run, cleared. Another effect picked meanwhile and refused takes the
 * dry back to whole over one block, a ramp from the share the fade held it at, never in a step, and waits for memory
 * like any refused slot. A shrink is the plain ramp: the line it holds is long enough, so its time just turns.
 *
 * A **send** returns its wet alone: a send's return is its own path (FX 1's feeds FX 2's send), so the dry must never
 * come back, and a send with nothing running is silence, not dry. A track's slot and the master's pass their signal
 * dry when nothing runs (efx.h's refusal, the design's).
 *
 * The overload guard holds a track's two places dry when it sheds the inserts (engine.c's ladder, efx_slot_shed): the
 * mix glides to nothing over the same ~10 ms ramp as any other mix change, and once it is there the runner passes the
 * signal dry and its kernel does not run at all -- that is the CPU the step gives back. The run and the states stay
 * where they are: nothing is cleared, and the return is the same effect's mix gliding back up, so a shed cycle costs no
 * clear (a 64 KB line passing silent for 46 ms is a hole, not a saving). A **send** and the master are never shed: a
 * send's return is its own wet path (dropping it is a hole, not a drier mix), and the master's effect is the whole mix --
 * dropping it moves every track at once, where the ladder's steps are one track's inserts -- so efx_slot_shed refuses
 * both. */
#define EFX_SLOT_BYTES 216                    /* a slot's own state: its numbers, the character's stage and the place's
                                               * filter page (its two one-poles' coefficients and a pair of states,
                                               * fx.h fx_filt_step: a send's HP/LP reaches its character effect too).
                                               * Its effect's kernel state, and its lines, are its run's (efx_need).
                                               * 192 until the pair's filter, 2026-11-30: 19 slots in the app, 456 B */
typedef struct efx_slot efx_slot_t;
void efx_slot_set(efx_slot_t *s, int ef, int mode, const uint8_t knob[4]);   /* the effect, the reverb's mode, the three
                                                            * knobs and the mix (the extras to their defaults) */
void efx_slot_extras(efx_slot_t *s, const uint8_t xt[4]);   /* the SEL extras (up to 127 each) */
void efx_slot_want(efx_slot_t *s, int ef, int mode);        /* the effect and its mode alone; the knobs stay */
int efx_slot_need(const efx_slot_t *s, int place);          /* the run the wanted effect asks for, in blocks (EFXP_*) */
void efx_slot_alloc(efx_slot_t *s, int place);              /* take that run, or keep the one it holds: efx_place's
                                                             * claim for one slot alone, so no other's run is moved */
void efx_slot_free(efx_slot_t *s);                          /* give the run back: the slot runs dry */
void efx_slot_run_in(efx_slot_t *s, float *l, float *r, const float *in, int n);   /* the same, with the side input a
                                                             * kit's slot hears (the kicks; 0: none). Passed down to the
                                                             * kernel, never stored */
extern efx_slot_t *efx_post_slot;                              /* efx_slot_run_master calls efx_post on this slot's pair after it ran (fx.c: the master's mix filter) */
extern void (*efx_post)(efx_slot_t *, float *, float *, int);
/* the slot's numbers were last written by a caller that keeps the bytes it told them from (synth_kit_set), so the same
 * bytes need no telling: every setter above clears the mark, whoever calls it, and the caller sets it after them. A byte
 * at a fixed place, read without a call: it is asked once a stretch for every kit */
#define EFX_SLOT_TOLD 15
static inline uint8_t *efx_slot_told(efx_slot_t *s) { return (uint8_t *)(void *)s + EFX_SLOT_TOLD; }
void efx_slot_run(efx_slot_t *s, float *l, float *r, int n);   /* n frames of the pair, in place (the audio interrupt) */
void efx_slot_run_master(efx_slot_t *s, float *l, float *r, int n);   /* the same for the master's slot, then efx_post when it
                                                             * is efx_post_slot (master_process_core's call alone) */
void efx_slot_run_lag(efx_slot_t *s, float *l, float *r, int n, int lag);   /* the same for a place that arrives lag
                                                             * samples late: a send (the engine runs its sends a block
                                                             * behind, fx_lags' 256 frames), its kernels' lines taking
                                                             * the lag back so the wet is where it would have been */
/* Previous block's mono accumulator into a send's stereo return, n frames late. */
void efx_send_run_lag(efx_slot_t *s, const float *mono, float *l, float *r, int n);
/* the same send's block in resumable EFX_PIECE-frame pieces (Part 2, spec 6.2): begin runs the block's entry transitions
 * and slot_render's head decisions once, piece runs the pool kernels' pieces from cur up to upto (rounded up to whole
 * pieces, capped at n), end runs the per-block tail (the mix's snap and the fade's countdown by the whole n). Only the
 * core running the pieces writes the job; piece/end no-op on an early-out head (begin still writes the whole block),
 * and end no-ops on an already-ended job. */
#define EFX_PIECE 32                  /* frames a piece: the kernels take their numbers this often (fx.c's SUB) */
typedef struct efx_send_job {
    efx_slot_t *s;                    /* the slot */
    const float *mono;                /* the send's mono input */
    float *l, *r;                     /* its stereo return */
    float dg, m0, m1, gk, wh;         /* the head's numbers: dry share, mix now and at the block's end, glide, held share */
    uint16_t n, cur;                  /* the block's frames and the frames done (pieces aligned at block frame 0) */
    uint16_t ramp, at0, lag;          /* a fade's length and frames so far, the kernels' lag */
    int8_t pick;                      /* efx_pick(run_ef, run_mm): below 0 renders whole in begin (with its piece step,
                                       * wet-only and tape-rest decisions, which the pieces never read) */
    uint8_t hold, fade_on, live;      /* head flags; live: pieces are still owed */
} efx_send_job_t;
void efx_send_begin(efx_send_job_t *j, efx_slot_t *s, const float *mono, float *l, float *r, int n);
void efx_send_piece(efx_send_job_t *j, int upto);
void efx_send_end(efx_send_job_t *j);
void efx_slot_filter(efx_slot_t *s, int hp, int lp);        /* the place's own high-pass and low-pass (the sends' page:
                                                             * TP_FENV, TP_CUT), flat until set: fx.c's fx_filter,
                                                             * the page FX 1 and FX 2 have had all along. The
                                                             * catalog's slots and effect pages leave it flat */
void efx_slot_clear(efx_slot_t *s);                         /* its lines and states at rest, its numbers kept (a
                                                             * fault's heal: fx_clear; a row's run zeroed whole) */
int efx_slot_voice(const efx_slot_t *s);                    /* 1: the effect runs on the voices (ring, tape), so its
                                                             * place does not run it as a bus stage */
void efx_slot_pair(efx_slot_t *s, int on);                  /* 1: the slot is a kit's, on its summed pair: ring and tape run
                                                             * as stages there (efx_slot_voice answers 0) */
int efx_slot_is_pair(const efx_slot_t *s);                 /* 1: the slot is a kit's (efx_slot_pair): the drums' post runs it,
                                                             * not a track's bus */
int efx_slot_rings(const efx_slot_t *s);                    /* 1: it still rings out what it was given -- a fade in progress,
                                                             * or a delay or a reverb whose line is not yet quiet; 0 for a
                                                             * shed slot whose fade has ended (its kernel no longer runs) */
int efx_slot_off(const efx_slot_t *s);                      /* 1: it wants and runs no effect, and no fade is in progress */
int efx_slot_lags(const efx_slot_t *s);                     /* the effect it runs has a line to hide the engine's lag in
                                                             * (fx_lags; 0 when nothing runs) */
int efx_slot_awake(const efx_slot_t *s);                    /* it works this block: its input heard, or its line still
                                                             * ringing (fx_awake; 0 when nothing runs) */
void efx_slot_shed(efx_slot_t *s, int on);                  /* the guard's step: hold this slot dry (a track's place
                                                             * only; a send's or the master's is refused, above). Its
                                                             * run, its states and its numbers are kept */
int efx_slot_shedding(const efx_slot_t *s);                 /* 1: it is held dry now -- shed, a bus stage to hold (a
                                                             * `voice` entry runs on the voices, so shedding it would
                                                             * shed nothing) and the run that stage asked for (a
                                                             * slot the pool refused passes dry already: nothing to
                                                             * hold) */
void efx_slot_forget(efx_slot_t *s);                        /* a block begins: the runner has taken none of it yet
                                                             * (the engine calls it for every place, each block, while
                                                             * the ladder is up) */
int efx_slot_dry(const efx_slot_t *s);                      /* 1: the step has taken effect -- shed, and the runner
                                                             * took no block of it since efx_slot_forget (its kernel
                                                             * stopped, or its track owes nothing, or there was nothing
                                                             * to hold). The ladder's 2 -> 3 waits for a block in
                                                             * which every place it shed did nothing at all */
int efx_slot_ef(const efx_slot_t *s);                       /* the effect it is set to (a catalog id: the load model's) */
int efx_slot_run_ef(const efx_slot_t *s);                   /* the effect running on it (a catalog id; EF_OFF none) */
int efx_slot_held(const efx_slot_t *s);                     /* 1: it has the memory to play (an effect that asks for none
                                                             * always): its effect's run, or the room for it while a
                                                             * change fades or waits for its claim, or for a delay any
                                                             * run; 0: refused */
int efx_slot_time(const efx_slot_t *s, int v);              /* what a delay plays while the pool has no room for its
                                                             * page's time v (a TIME byte): the division (fx_delay_div)
                                                             * and the times the line halves it << 4, or 128 + its
                                                             * milliseconds where the time is an earlier tempo's; -1: it
                                                             * plays v, or is about to */
int efx_slot_fits(const efx_slot_t *s, int ef, int mode, int place);   /* would ef, in mode, find its memory here: its
                                                             * ask at the catalog's defaults (a pick lays those
                                                             * down) against the pool's free blocks in all, the run this
                                                             * slot holds among them -- the page's list and PRESETS
                                                             * ask this, and it is efx_place's own rule */
/* tape's wow (the master's and a send's: Master FX, LOOM cb4bf4d's wow_run): a short line in the slot's block, read at a
 * wandering delay -- EFX_WOW_AT samples, more or less by the depth (0.55 Hz, a 6.1 Hz flutter an eighth as deep). The
 * pair goes through it in place, before the stage; the dry the mix crosses with is the wowed pair, not mixed: no comb */
#define EFX_WOW_N 128                                /* the line's samples a side (int16), and its centre: 1.5 ms, */
#define EFX_WOW_AT 64.0f                             /* the pair that late while tape is on (as the colour's was) */
#ifdef PLAT_HOST
void efx_host_wow(int16_t *mem, float dep, float *l, float *r, uint32_t n);   /* wow_run on a block's memory (efx_test's:
                                                             * the frozen colour's wow against it, bit for bit) */
const int16_t *efx_host_run(const efx_slot_t *s);           /* the run the slot holds (its head), once the pool has
                                                             * cleared it; 0 while it holds none (engine_slot_test's:
                                                             * a heal leaves the wow's block at rest) */
int efx_host_delay_x(const efx_slot_t *s);                  /* the running delay works an extra (fx.h
                                                             * fx_host_delay_x; 0 where nothing runs) */
int efx_host_dsm(const efx_slot_t *s);                      /* 1: its run is laid out with smear's room */
int32_t efx_host_delay_target(const efx_slot_t *s);         /* the running delay's time target, samples (efx_test's:
                                                             * a line growing keeps the old one until its grant; 0
                                                             * where the run's head holds no kernel's states) */
/* (the host's seams for the residual rows; neither exists in the firmware) */
extern int efx_host_slow;                                   /* 1: slot_render takes no fast path (wet_only, tape_rest: the pieces' own
                                                             * loops), the reference efx_test holds the fast ones against; 0 */
extern int efx_host_settled;                                /* 1: slot_start takes the mix at its knob instead of 0 --
                                                             * the only thing it changes (efx_ins_match's: both sides
                                                             * from frame 0 at rest) */
#define EFX_HOST_SETTLED 1                                  /* (efx_ins_match compiles its side of the harness in) */
extern int efx_host_row;                                    /* a catalog id made one of the rows (0: none): it asks 1
                                                             * block, efx_pick answers -1 for it, and its kernel is
                                                             * empty -- efx_test's, for the gates on a run's head */
float efx_host_g3(const efx_slot_t *s);                     /* a row's third knob as it glides (efx_ins_st_t g3) */
int efx_host_knob(const efx_slot_t *s, int k);               /* the slot's knob k (0..2) as the page set it (the load model's:
                                                             * tremolo's pan knob) */
float efx_host_ph(const efx_slot_t *s);                     /* a row's phase (efx_ins_st_t ph: rumble's beats since its
                                                             * duck last restarted) */
float efx_host_mix(const efx_slot_t *s);                    /* the mix as it glides (efx_test's: the job's mix against the
                                                             * single call's, bit for bit) */
int efx_host_mode(const efx_slot_t *s, int run);           /* the mode wanted (run 0) or the one running (run 1):
                                                             * efx_test's, a phaser's style */
uint32_t efx_host_quiet(const efx_slot_t *s);               /* a row's quiet word (efx_ins_st_t quiet: rumble's counts,
                                                             * jet's sweep phase) */
#if AUDIT_ON
int efx_host_slot_range(const efx_slot_t *sl, audit_range_t *out);   /* the host audit's: the pool's memory the slot
                                                             * writes through, its run (mem) and the runner's (rmem, only
                                                             * as that same run): two ranges into out (an empty one 0
                                                             * long; both empty for a run of a generation gone), how many */
#endif
#endif

/* ---- the places: whose run the pool gives first ----
 * A place is one slot's claim on the pool: the FX 1 send, the FX 2 send, the master, and a track's two inserts. The
 * numbers ARE the claim order (efx_place), because that order is the pool's: the sends and the master cannot wait
 * (their memory is a line's, and a track's run is asked for beside theirs), so they claim first, then the tracks in
 * order, Insert 1 then 2 (the design's priority). A pool that has started over (a project load) gives every run back at
 * once, so a place still on one lets go before any place claims: the order is the same for all of them, never the
 * order the running effects happened to fade in (efx_slot_alloc's revoke). A track's place is EP_TRACK(trk, which);
 * the sends' and the master's take no `which`.
 *
 * The host's own spelling (eng_slot_has, `expect slot`) names a place the way the panel does -- a track's number, then
 * the sends and the master, `which` the track's insert -- and engine.c maps it onto these (engine.h). */
enum { EP_FX1, EP_FX2, EP_MSTR, EP_TRK0 };
#define EP_TRACK(trk, which) (EP_TRK0 + 2 * (trk) + (which))
_Static_assert(EP_FX1 < EP_FX2 && EP_FX2 < EP_MSTR && EP_MSTR < EP_TRK0,
               "a place's number is its claim order: the sends, then the master, then the tracks");
static inline int ep_is_send(int place) { return place >= EP_FX1 && place < EP_MSTR; }   /* (its run carries the lag) */
int efx_place_ask(int place);                     /* the ask a place is (EFXP_*) */
int efx_free_blocks(void);                        /* the pool's blocks no place holds (what an ask is held against; the
                                                   * host's expect poolfree) */
/* every place's run, in the places' order: by_place[EP_*] (a 0 entry: no slot), n places. The sends and the master
 * first, then the tracks in order, Insert 1 then 2; what a project load calls after efx_pool_reset, in the same
 * order. Called where neither core renders, at a block's start: it may move the runs of the slots it is given */
void efx_place(efx_slot_t *const *by_place, int n);
