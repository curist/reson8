/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 sequencer: runs in the audio interrupt, sample accurate (X0X's shape):
 *
 *     while (n) {
 *         k = seq_until_event(&seq, n);        // samples until the next due event (>= 1)
 *         render k samples;
 *         seq_advance(&seq, k, &sink);         // moves time, fires what is due
 *         n -= k;
 *     }
 *
 * Ten sequenced tracks (1-8, brain, punch), each on its own pattern (the scene's), with its
 * own step counter, length and scale. A cued scene starts at the next bar line (16 sixteenths of the
 * transport) or, cued to the end, when track 1's pattern wraps (or every 16 steps if it is shorter): with the
 * tracks phasing there is no common end, so track 1's pattern is the scene's length. The song counts bars. Time is counted in
 * ticks (PPS a sixteenth) at the tempo, swung and grooved per track.
 *
 * Step components run here: pulse and hold stall the counter, multiply ratchets, velocity fixes,
 * ramps and random move the note along the brain's scale pass by pass, portamento glides, bend writes
 * the track's perf pitch over the step, jump moves the counter, skip (and the condition) decide
 * whether the step fires. Parameter locks: before a step fires, each lane of the pattern sets its
 * value (ramped toward the next lock when the pattern's shape says so) through the sink.
 *
 * Players: the keys reach the engine through seq_key(): arp (clocked here), maestro (the recorded
 * chord, transposed, rolled), hold; the brain shifts routed tracks' notes diatonically (its degree
 * from its keys or its steps; its link track plays its keys in parallel). Punch-in FX are a bit mask
 * per group, from held keys (seq_punch_key, group-wide or aimed at one track) or the punch track's
 * steps; the sequencer runs the ones that change the sequence (mute, stutter, repeat, echo, the fills,
 * octave, chop, ring) and hands the engine the masks for the rest (warble, pan).
 *
 * Clock: internal (BPM) or MIDI clock in (24 ppqn, seq_ext_clock); clock and transport out through
 * the sink. SEQ_CLK_* (the project's byte: 0 and 1 were off and on): internal neither follows nor sends, send sends
 * and ignores a clock in, receive follows one (its own tempo when none comes) and sends none. Everything the main loop changes is a flag or a byte, picked up at the next block. */
#pragma once
#include <stdint.h>
#include "pattern.h"
#include "../dsp/synth.h"
#define NTP_ALL NTP                   /* aux tracks use the same parameter array as the instrument tracks */

#define SEQ_FS 44100u
enum { SEQ_CLK_INTERNAL, SEQ_CLK_SEND, SEQ_CLK_RECEIVE, SEQ_NCLK };
enum { SEQ_METRO_OFF, SEQ_METRO_REC, SEQ_METRO_ON, SEQ_METRO_COUNT, SEQ_NMETRO };
/* throws (punch-in FX): twelve, the same in both octaves. White keys 1..7 of an octave: mute, stutter (a
 * two-sixteenth loop), repeat (a four-sixteenth loop), echo (a fading loop), build, floor, jumble (fills); its
 * black keys 1..5: warble (a vibrato; on drums a high-pass too), pan (an auto-pan), octave (drums up, melodic
 * down), chop (short notes), ring (long notes and tails). The bit order is stored in throw steps: keep it. Bits 0..11 = the lower octave (percussive tracks: the kit and
 * slice tracks), 16..27 = the upper
 * (melodic tracks). On the FM-1 the lower octave is keys F3..E4, the upper F4..E5 (F5, F#5, G5 idle). */
#define NPUNCH_FX 32
#define NPUNCH 12
enum { PX_MUTE, PX_STUTTER, PX_REPEAT, PX_ECHO, PX_BUILD, PX_FLOOR, PX_JUMBLE, PX_WARBLE, PX_PAN, PX_OCTAVE,
       PX_CHOP, PX_RING };
#define PX_MEL 16                     /* + PX_* = the melodic octave's bit */
#define PX_VALID(fx) ((fx) >= 0 && (fx) < NPUNCH_FX && ((fx) & 15) < NPUNCH)   /* a real bit: 0..11, 16..27 */
NAMES_EXT(PUNCH_NAME, NPUNCH);          /* "mute", "stutter", ... */
/* a key number 0..26 (F3 = 0) to its punch bit, -1 for the idle keys; and back */
int punch_of_key(int key);
int punch_key_of(int fx);
/* What each effect does here (the engine does warble and pan from the masks):
 *   mute      the group's (or the track's) steps and keys do not sound (mute wins over everything)
 *   stutter   the step playing at the punch-in and the next ones over two sixteenths repeat while held
 *   repeat    the same over a beat (four sixteenths)
 *   echo      stutter's span, its velocity falling to 70 % every pass
 *   build     drums: snares in eighths over the first half of the bar, sixteenths over the second;
 *             synths: the pattern's own notes (every distinct note it holds, sorted) climbing in sixteenths
 *   floor     drums: a kick on every beat and hats in sixteenths; synths: the notes alternating low / high
 *   jumble    drums: a random one of sounds 1..3 on three sixteenths in four; synths: a random pattern note
 *             on three sixteenths in four. The fills replace the track's own steps while held, and
 *             play on the bar's sixteenths whatever the track's scale (an empty synth pattern is silent).
 *             A slice track plays the drums' fills on its own slices: seq.c fill_slices
 *   octave    drums an octave up (pitch_semi 12 on the drum call; a slice track: the engine's pitch), synths an
 *             octave down (the note)
 *   chop      drums: short_gate on the drum call; synths: the gate is 25 % of the step
 *   ring      drums: long_tail on the drum call; synths: the gate is 200 % of the step
 * The PUNCH track's steps hold an effect as note[0] = 1 + its bit: 1..12 the percussive octave, 17..28 the
 * melodic one (the UI writes the same); a step's length is how long it holds. Live recording writes held
 * punch keys there (seq_punch_key with rec on while playing), per-track ones included. */

/* brain scales (the key's), 12-bit masks in BRAIN_SCALE[] */
enum { BS_MAJOR, BS_MINOR, BS_DORIAN, BS_MIXO, BS_LYDIAN, BS_PHRYGIAN, BS_HARM_MINOR, BS_PENTA, BS_PENTA_MIN,
       BS_CHROMATIC, NBS };
NAMES_EXT(BS_NAME, NBS);
extern const uint16_t BRAIN_SCALE[NBS];
int brain_shift(int note, int key, int scale, int degree, int mode, int snap);   /* the note moved `degree` scale
                                               * steps (mode: TP_BRAIN 1 diatonic, 2 transpose); snap: diatonic at
                                               * degree 0 puts the note in the scale too (the conductor's SNAP) */
int scale_step(int note, int key, int scale, int steps);               /* a note `steps` degrees along the scale */
int scale_snap(int note, int key, int scale);                          /* the nearest scale note (ties go down) */

typedef struct {
    void (*note_on)(void *ctx, int trk, int note, int vel, int glide_ms, uint32_t tag);
    void (*note_off)(void *ctx, int trk, uint32_t tag);
    void (*drum)(void *ctx, int trk, int sound, int vel, int pitch_semi, int short_gate, int long_tail);
    void (*lock)(void *ctx, int trk, int param, int val);          /* LOCK_NONE = back to the knob */
    void (*bend)(void *ctx, int trk, int cents);                   /* the bend component, each chunk */
    void (*punch)(void *ctx, uint32_t drum_mask, uint32_t mel_mask);   /* the live FX state changed */
    void (*midi)(void *ctx, uint8_t status, uint8_t d1, uint8_t d2);
    void (*step)(void *ctx, int trk, int step);                    /* UI playheads */
    void (*scene)(void *ctx, int scene);                           /* a scene started */
    void (*metro)(void *ctx, int accent);                          /* a metronome click (accent: the bar) */
    void (*pan)(void *ctx, int trk, int pan);                      /* the arp's stereo: the track's pan offset
                                                                    * -64..63 for its next notes (0 = centre) */
    void (*drum_off)(void *ctx, int trk, int sound);               /* a drum's key / step ends (gated and loop play
                                                                    * modes stop; the engine's drumline_release) */
    void (*ghost)(void *ctx, int trk, int sound, int vel);         /* a muted track's step that would have played (the
                                                                    * scene's mute or a mute throw): each drum sound of it
                                                                    * (sound 0..), or once for a melodic track (sound -1),
                                                                    * at the step's velocity. Nothing sounds: it keys the
                                                                    * master's pump (a silent kick can drive it) */
    void *ctx;
} seq_sink_t;

#define SEQ_PENDING 16                /* note-offs a track may have waiting */
typedef struct {
    uint32_t off_at;                  /* samples left, Q8 (counted down; due under SEQ_DUE: seq.c) */
    uint32_t tag;
    uint8_t used;
    uint8_t kind;                     /* OFF_NOTE: sink note_off; OFF_PUNCH: clear a punch_seq bit;
                                       * OFF_DRUM: sink drum_off (the sound: the tag's low four bits);
                                       * OFF_ARP (tag TAG_ARP | note): the arp's note ends; OFF_STEPARP (tag TAG_STEPARP): a step's notes end;
                                       * OFF_SROLL: the step roll's chord ends, nothing sent (the length its notes
                                       * are read against) */
    uint8_t note;                     /* the MIDI note echoed (0 is a note), OFF_NO_MIDI none: the same MIDI note went out
                                       * again since, its off no longer ends it */
} seq_off_t;
#define OFF_NO_MIDI 0x80u
enum { OFF_NOTE, OFF_PUNCH, OFF_DRUM, OFF_ARP, OFF_STEPARP, OFF_SROLL };

/* what a take is about to write, as it was: the interrupt puts it in seq_t's take ring first, the main loop keeps it in
 * the take's undo stage (ui/stages.c take_drain). what: TK_LOCK a kit sound's own setting (who its lane's place in the
 * pool, at in val[]), TK_STEP a step and TK_LEN the length (tpat_t nst) of pattern who (track * NPATT + pattern),
 * TK_WEAVE step at of WEAVE's pattern who. The last three are the stage's records as they are (undo.c: their first byte is
 * past a lane's 0..NQUART, TK_STEP's UH_R15) */
enum { TK_LOCK, TK_STEP = 5, TK_WEAVE, TK_LEN };
typedef struct { uint8_t what, who, at, was[sizeof(step_t)]; } take_t;
#define TK_RING 32u                   /* what a take writes between two frames, many times over (a key is two at most
                                       * but on a kit, five); a power of two */

typedef struct {                      /* one track's runtime (interrupt only) */
    /* the most used (seq_t's note): the bytes, the halfwords, the words */
    uint8_t pos;                      /* the step playing */
    uint8_t started;
    uint8_t stall;                    /* pulse / hold: steps it still covers (the playhead goes on, in time) */
    uint8_t ratchet, ratchets;        /* multiply: hits done, hits wanted */
    uint8_t flam_gap;                 /* flam: 32nds of a step to the step's own hit after the grace (0 none) */
    uint8_t loop_on;                  /* a punch loop runs: steps loop_from .. loop_from + loop_span - 1 */
    uint8_t fill_on;                  /* a punch fill runs: the pattern's steps are silent */
    uint8_t nfill;                    /* synth fills: the pattern's distinct notes, sorted, in fill_notes[] */
    uint8_t tie;                      /* carry: the firing's notes (bit i: slot i; bits 4-7 its ratchet hit) whose end
                                       * follows the written length (seq.c tie_apply), 0 none */
    /* the next bar line, ahead (seq.c line_plan): a step on the line is scheduled from the pattern the line will give
     * the track, with that step's own offset, and the scene's mute */
    uint8_t sw_pat;                   /* the pattern its next step switches to, 0xFF none */
    uint8_t mute_ov;                  /* the line's mute for a step before it: 0 none, 1 plays, 2 muted, 3 the line stops
                                       * the track ("-": muted, and no ghost) */
    uint8_t none;                     /* stopped by its scene's "-" (no pattern): from step 1 when it has one again */
    uint8_t dir_was : 2;              /* the direction the last step was found in (seq.c dir_after: another, and the
                                       * position comes from the count) */
    uint8_t dir_has : 1;              /* random's next step is drawn: dir_rnd, its place in the loop (ours: upstream draws
                                       * at the step; the look-ahead's peek and the step after it agree) */
    uint8_t dir_rnd;
    uint8_t wv_on;                    /* 1: the step playing is wv_st (its ratchets repeat it) */
    uint16_t pass;                    /* passes of the pattern since start (conditions, skips, ramps) */
    uint16_t off_mask;                /* bit i: off[i].used (the scans skip a track with none) */
    uint16_t jump_to;                 /* the jump component's next step, 0xFFFF none (a step to 255) */
    uint16_t eu_mask;                 /* a kit's sounds Euclid adds on the step playing (bit k: sound k + 1); ours: a
                                       * synth track's bit 0 when Euclid's note plays (seq.c apply_locks) */
    uint32_t to_next;                 /* samples to the next step, Q8 */
    uint32_t sub_to_next;             /* ratchets: samples to the next hit, Q8 (NEVER none) */
    uint32_t pos_tick;                /* the next step's grid position, ticks (its offset not in it) */
    uint32_t org_tick;                /* its pattern's step 1, ticks in the six_n frame (only differences: the phase) */
    uint32_t nstep;                   /* the steps played since its step 1: where a drum with a length of its own is
                                       * (pattern.h LANE_DLEN; a throw's loop goes round here too). Every committed
                                       * next_pos moves it as far as the pattern goes (seq.c pos_next) */
    uint32_t step_q8;                 /* the current step's length (ratchets, bends) */
    uint32_t age;                     /* samples since the step fired, Q8 (live record quantise; its hits count by it) */
    uint32_t sub0;                    /* the step's own time, Q8 after its firing: its hits' origin (a late hit moves it
                                       * on by its lateness; a step the skip replaced: 0, the firing, not the step's
                                       * own time) */
    int32_t off_q8;                   /* the current step's timing offset (groove, nudge), Q8 */
    uint32_t span_q8;                 /* the step's grid span, Q8, measured when it fired: its hits' fractions are of it */
    /* the rest but the arrays */
    uint8_t grid_h, grid_len;         /* the scale (half-sixteenths a step) and length - 1 it last stepped with */
    volatile uint8_t bq_go, bq_f, bq_e, bq_pat;   /* a bar loop queued for the next bar line (seq_bar_go): go to step bq_go
                                       * (SEQ_GO_ON; 0xFF none queued), the loop bq_f .. bq_e (0 = all), pattern bq_pat's */
    uint8_t stall_kind;               /* SC_PULSE or SC_HOLD while stall > 0 */
    uint8_t stall_p;                  /* the trick's step (a pulse plays it again) */
    uint8_t loop_from, loop_span;
    volatile uint8_t perc;            /* Play 2's GROUP (the UI's): 0 the engine's (melodic), 1 drums, 2 melodic:
                                       * seq_is_perc (the throws, the fills, the filter) */
    uint8_t eu_k;                     /* (ours) the step's Euclid lane (seq.c eu_lane), 0xFF none */
    uint8_t cid;                      /* the last chord id given (seq.c next_cid): a step's firing or a key group's, on
                                       * its note-ons' tags (synth.h TAG_CID_SHIFT); 0 none yet */
    uint8_t nlast;                    /* notes in last_note[] */
    uint8_t last_step;                /* the step last_note[] came from */
    uint8_t last_vel, last_glide;     /* for retriggers (ratchets) */
    uint8_t fill_i;                   /* the fill's note counter */
    uint8_t fill_kind;                /* 1 build, 2 floor, 3 jumble: the counter restarts when it changes */
    uint8_t bend_shape, bend_on;
    uint8_t bend_last_set;
    int16_t ramp_deg;                 /* ramp / random: the degree offset this pass */
    int16_t bend_last;                /* cents last sent */
    int16_t bend_amp;                 /* random 2: the amplitude rolled */
    uint16_t skip_pos;                /* the step skip_note[] and skip_kit are for, 0xFFFF none */
    uint16_t skip_kit;                /* skip_note[] for a kit: its sounds (bit k: sound k + 1) */
    uint16_t start_at;                /* the first step after a start from a page (seq_start_at): step + 1, 0 none */
    uint16_t loop_pass, loop_grid_pass;   /* at the punch-in: the pass count, and the grid's pass (loop_release) */
    uint16_t echo_gain;               /* the loop's velocity, Q8 (echo: x 0.7 a pass) */
    uint32_t bend_t, bend_len;        /* samples into the bend, its length */
    uint32_t tie_end;                 /* carry: the tie's written end, ticks in pos_tick's frame (seq.c tie_apply) */
    uint32_t rng;
    /* random (PL_RAND), interrupt only: the phrase seeds, re-rolled at a generator cycle's wrap, and the
     * pool lane's cache (pattern.h LANE_POOL) */
    uint32_t st_seed_pit, st_seed_rh;
    uint32_t st_last_len;
    uint16_t st_cycle, st_pool_epoch;
    uint8_t st_cyc, st_step, st_pool_lane;   /* the generator step, the step firing (ratchets reuse it), cached lane */
    uint8_t st_cover, st_last_note, st_last_vel;   /* a pulse's covered steps repeat the note that fired */
    /* the arrays */
    uint8_t last_note[SN];            /* the notes sounding (step mode: one step at a time) */
    uint8_t skip_note[SN];            /* notes live recording put on step skip_pos just before it plays (the key already sounded them):
                                       * that step does not sound them again */
    uint8_t act[NSC];                 /* the step's components in force: act[SC_x] = value + 1, 0 = absent */
    uint8_t fill_notes[16];
    step_t wv_st;                     /* the woven step playing (weave_step), while the track weaves */
    step_t eu_st;                     /* the step playing with Euclid's hits added (seq.c eu_at), when it has some */
    seq_off_t off[SEQ_PENDING];
} seq_trk_t;
_Static_assert(sizeof(seq_trk_t) == 400, "jump_to, start_at and skip_pos (16 bits) take the padding: the runtime did not grow "
               "(ours, S6); 372 -> 368 with the bar queue's three bytes retired; 368 -> 372 carry's tie_end; 372 -> 376 "
               "nstep (a drum's own length, LOOM 3aacb093); 376 -> 380 none, a stopped track: LOOM c69dfbf0; 380 -> 396 "
               "Euclid's step, mask and lane: LOOM 024298d7; the direction's three bytes (LOOM cac0c5be, ours: dir_rnd) take the padding after none; "
               "396 -> 400 LOOP BAR's queue: LOOM ad2f6efc");

/* a kit sound's tricks as it plays (seq.c kit_step): each sound of a kit its own ratchets or flam, its pulse or hold, its
 * velocity trick (the sounds without hit settings of their own share the step's, rolled once for them all) */
typedef struct {
    uint32_t sub;                     /* samples to its next ratchet (or the flam's own hit), Q8 */
    uint8_t n, i;                     /* ratchets: hits wanted (1 none), done */
    uint8_t flam;                     /* flam: 32nds of a step from the grace to its own hit (0 none) */
    uint8_t velk;                     /* its velocity trick's value + 1 (0 none) */
    uint8_t stall, kind;              /* pulse / hold: steps it still covers, SC_PULSE or SC_HOLD */
    uint8_t svel, sp;                 /* a pulse's repeats: the hit's velocity (0 a silent one), the trick's step */
} kit_rt_t;                           /* 12 bytes */

typedef struct {
    uint8_t gen, applied;             /* lane runtime: the value last applied (LOCK_NONE = none) */
    uint8_t from, to;                 /* the ramp across this step (shape) */
    uint8_t ramp;                     /* ramping toward `to` */
    uint8_t trk;                      /* whose value is applied: a cleared lane is released through them */
    uint16_t param;
    uint32_t age, len, hold;          /* samples into the gap, its length, the part held flat before the ramp */
} lane_rt_t;

typedef struct {                      /* a player (per track; the arp's clock runs here) */
    /* the most used (seq_t's note): the bytes, the halfwords, the words */
    uint8_t nheld;                    /* the keys down: held[] */
    uint8_t latched;                  /* hold: notes stay */
    uint8_t nchord;                   /* maestro: the recorded chord's notes, chord[] */
    uint8_t nroll;                    /* the strum's notes: roll[] */
    uint8_t nsounding;                /* the notes held on the engine: sounding[] */
    uint8_t nphys;                    /* the keys physically down: phys[] */
    uint8_t nsq, nsroll;              /* a step's notes: sq[], sroll[] */
    uint8_t arp_grid;                 /* the phrase is on the transport's grid (arp_pos in the six_n frame) */
    uint8_t arp_note;                 /* sounding arp note + 1, 0 none (MIDI note 0 is a note) */
    uint8_t arp_sp;                   /* the arp's rate as last looked at, + 1 (players_follow_par; 0: look again) */
    uint8_t roll_i;
    uint8_t type_seen, latch_seen;    /* TP_PLAYER and TP_P4 last seen: a change lets the old player's notes go */
    uint8_t sent_ch;                  /* the channel sent[]'s notes went out on (a channel changed: they end there
                                       * first) */
    uint8_t pedal;                    /* the sustain pedal down (MIDI CC 64 on the track's channel): keys let go keep
                                       * their notes (a direct player's in held[], an arp's stay in it) till it is up */
    uint16_t drums_down;              /* a drum track: bit sound = its key is down (released through drum_off) */
    uint16_t arp_first;               /* arp: arp_to_next when a key's first note started, in blocks (>> 16), + 1; 0 the
                                       * first step is done with, ARP_ARMED its note still to come (seq.c arp_again) */
    uint32_t arp_to_next;             /* Q8 (the arp's note's end: its off[] entry) */
    uint32_t arp_pos;                 /* the next note's position, ticks: on the grid in the six_n frame, else from the
                                       * phrase's first note (the phrase clock: only differences used) */
    uint32_t arp_i;                   /* the arp's position in its cycle */
    uint32_t roll_to_next;
    uint32_t sroll_to_next;           /* Q8: to the next note (the chord's end: its off[] entry, tag sroll_tag) */
    uint32_t key_gap;                 /* samples since the track's last live key press, Q8 (saturates past the group's
                                       * window, KEY_GROUP_Q8) */
    uint32_t sroll_span;              /* the step's span when the roll began, Q8: its notes' fractions are of it */
    uint32_t sroll_tag;               /* TAG_STEP | the step's: a note's tag adds its index */
    /* the rest but the arrays */
    uint8_t arp_oct, arp_dir;
    uint8_t arp_att;                  /* every arp note on, counted: the page's attack (arp_pos restarts with a phrase,
                                       * so a repeated pitch after a restart would not show) */
    uint8_t arp_vel;                  /* the last key's velocity: the arp's */
    uint8_t arp_side;                 /* stereo: the side of the next note */
    int8_t pan_sent;                  /* the pan last sent through the sink */
    uint8_t arp_wait;                 /* the first arp note waits for the grid */
    volatile uint8_t arp_chords;      /* the arp's KEYS (the UI's): 1 = each key gives it the strum's chord on that key
                                       * (chord_at: in the conductor's key and scale), not its one note (#50) */
    volatile uint8_t arp_steps;       /* the arp's STEPS less 1 (the UI's): its HITS (TP_RUP) are spread over them */
    uint8_t arp_st;                   /* where in them its next step is */
    uint8_t maestro_root;             /* the key playing it, 0 none */
    uint8_t roll_vel;
    uint8_t sroll_i, sroll_vel;
    uint8_t sroll_amt;                /* the step roll's amount when it began (0..63): its notes' gaps are of it */
    uint8_t quiet;                    /* the last key came in over MIDI: what the player plays from it is not sent */
    uint8_t key_cid;                  /* the live keys' group: its chord id (seq.c key_in), 0 none yet */
    /* the arrays */
    uint8_t held[16];                 /* the keys down, in order */
    uint8_t sounding[16];             /* notes the player holds on the engine (for their offs) */
    uint32_t phys[4];                 /* the keys physically down (bit note) */
    uint32_t sent[4];                 /* the MIDI notes on out on the track's channel (bit note): their offs follow
                                       * them, MIDI OUT turned off meanwhile or not */
    uint8_t chord[SN * 2];            /* maestro: the recorded chord (up to 8 notes) */
    uint8_t roll[SN * 2];             /* maestro: the strum in its order */
    uint8_t sroll[SN * 2];            /* strum: a step's chord in its order, rolled */
    uint8_t sq[SN];                   /* arp: the step's notes, held with the keys for the step's length (their end: the
                                       * track's off[] entry, TAG_STEPARP) */
} player_t;

typedef struct {
    /* the most used, where a short load or store reaches them: 2 bytes for a byte at 0..15, a halfword at 0..30 and a
     * word at 0..60, 4 bytes up to 255, 510 and 1020, more past that. By the accesses of each field in the build's
     * optimised code (the !tbaa tags of build/app/o2/seq_seq.opt.ll and unity.opt.ll). A new field goes further down */
    volatile uint8_t playing;
    volatile uint8_t scene;           /* the scene playing */
    volatile uint8_t cue;             /* the scene cued, 0xFF none */
    volatile uint8_t song_pos, song_rep;
    volatile uint8_t count_in;        /* bars of count-in left before rec */
    volatile uint8_t rec;             /* live recording: the keys write steps */
    volatile uint8_t rec_wait;        /* seq_rec(2): the transport waits for the first key, which lands on step 1 */
    volatile uint8_t brain_key, brain_scale, brain_deg;
    volatile uint8_t ext, clock;      /* clock: SEQ_CLK_* */
    uint8_t mod_pat, mod_n, mod_own;  /* the MOD track's (told at mod_pos) */
    volatile uint16_t mute;           /* bit t */
    volatile uint16_t wv_live, wv_rec;   /* the weave's (told at wv_from) */
    volatile uint16_t wv_always;      /* the tracks whose weave plays always (PLAYS always: set up = on) */
    patterns_t *P;                    /* the project's patterns, lanes, scenes, song */
    uint8_t (*par)[NTP_ALL];          /* each track's parameters (NALLTRK of them): TP_PLAYER.., TP_BRAIN, mutes */
    uint32_t six_to_next;             /* samples to the next sixteenth, Q8 */
    uint32_t six_cur;                 /* six_q8 when six_to_next was last set: the tempo the sixteenth in progress
                                       * is counted in (a tempo change leaves it on its own, spec §5) */
    uint32_t six_n;                   /* sixteenths since play, a count-in's included: the sixteenth six_to_next counts
                                       * down to (the transport clock's frame; never reset mid-play) */
    uint32_t step_tick;               /* sixteenths since start, or the song's place at a start from a MIDI song
                                       * position (the bar lines, the metronome, WEAVE's step) */
    uint32_t bar_six;                 /* sixteenths since the bar count started */
    volatile uint32_t brain_chord;    /* the active chord: up to SN (4) MIDI notes in its bytes, ascending, 0 = none.
                                       * One aligned word, so the interrupt reads it whole (see pattern.h) */
    uint32_t punch_seq;               /* from the punch track's steps */
    volatile uint32_t ext_pending;
    /* the rest but the big arrays, its bytes within 255 */
    volatile uint8_t ppat[NSEQT];     /* each track's pattern (the scene's, or cued per track) */
    volatile uint8_t pcue[NSEQT];     /* a pattern cued per track, 0xFF none */
    /* the transport, what is asked of it, and the bar */
    volatile uint8_t cue_end;         /* what the cue waits for: 0 the next bar line, 1 track 1's pattern's end, 2 or 4
                                       * a bar line that many bars from the last such (counted from the start) */
    volatile uint8_t song_on;         /* the song decides the scenes */
    volatile uint8_t metronome;       /* SEQ_METRO_*: 0 off, 1 while recording, 2 on, 3 count-in only */
    volatile uint8_t groove_type;     /* the project's groove GR_* (the UI / engine writes); each pattern's
                                       * signed `groove` is its amount */
    volatile uint8_t tempo_new;       /* bpm changed (seq_set_tempo): the next sixteenth re-derives what the grid has
                                       * scheduled (seq.c's retime pass). Written after bpm, cleared by the interrupt */
    volatile uint8_t send_notes;
    volatile uint8_t req_start, req_stop, req_cont, req_from_start;
    volatile uint8_t req_at_trk;      /* the track whose step req_at is (its scale: the others' steps at that time) */
    volatile uint8_t req_scene;       /* seq_set_scene: apply now, 0xFF none */
    volatile int8_t req_song;         /* seq_song_start: the slot to start the song from, -1 none (applied with the
                                       * stop and the start, in one seq_advance) */
    volatile uint8_t kq_w, kq_r;      /* the keys' ring (kq) */
    uint8_t quiet;                    /* (interrupt) a key from MIDI in, or its player, is playing: no MIDI notes on */
    uint8_t bar16;                    /* the sixteenth of the bar, from 0 (the time signature's: seq_bar_six) */
    uint8_t meter;                    /* the time signature in_bar counts (changed while playing: counted again). Ours:
                                       * song.meter latched once a sixteenth (six_tick) and at a start, what every
                                       * reader in the sequencer counts (bar_now) */
    uint8_t in_bar;                   /* the next sixteenth's place in its bar (the bar's length: the bar is over) */
    uint8_t countin_six;
    uint8_t bar_fresh;                /* the bar count just restarted: the next sixteenth is not a bar's end */
    uint8_t metro_beat;
    /* the tracks */
    uint8_t pl_lock_trk;              /* bit t: pl_lock[t] has a value (s_pp's fast path) */
    uint8_t pl_pend;                  /* bit t: player t has a note countdown running (players_fire's scan) */
    uint8_t keygap_any;               /* bit t: player t's key_gap is still under KEY_GROUP_Q8 */
    uint8_t rec_any;                  /* bit i: rec_note[i] is held (a live key) */
    uint8_t punch_live;               /* a throw is held/sequenced or its release is not applied yet */
    volatile uint8_t loop_free;       /* a loop throw let go: the track goes on from where the loop left it (0: back in
                                       * time, where it would be had it never looped) */
    uint16_t bend_mask;               /* bit t: track t's bend is running (bend_tick's scan) */
    /* the brain */
    volatile uint8_t brain_src;       /* 0 off, 1..8 = track t + 1 FOLLOW: its notes set the chords (it follows nothing) */
    volatile uint8_t brain_link;      /* 0 off, 1..8 = instrument track t + 1 played from the brain's keys too */
    volatile uint16_t brain_route;    /* bit t = track t follows */
    /* recording */
    volatile uint8_t rec_replace;     /* live record replaces: the steps the playhead passes on rec_target are
                                       * cleared, unless written in this pass (the UI's MODE) */
    volatile uint8_t rec_target;      /* the track the keys record into (the UI's) */
    volatile uint8_t rec_extend;      /* live record extends (the UI's MODE): rec_target's pattern, at its end, grows a bar
                                       * instead of going round (up to 64 steps); when the take ends it is cut back to
                                       * its last bar with notes, never below the length it had (seq_rec) */
    volatile uint8_t rec_auto;        /* the UI's MODE auto: a take that starts on an empty pattern extends it (ext_ok,
                                       * set when the take starts); on one with notes, it overdubs */
    uint8_t ext_ok, ext_noted;        /* (ext_noted: a note recorded into rec_target in this take: only then does a
                                       * pattern grow, it loops at its length till you play) */
    uint8_t rec_used;                 /* the take has written something (a note, rec_write; a knob's motion,
                                       * ui/stages.c rec_lock): the UI's REC tap latches only when it wrote nothing, so a note
                                       * or a knob moved under the press makes it a held take, not a tap. Cleared
                                       * before rec is published, so a block's write cannot be cleared after it */
    uint8_t ext_len0, ext_trk, ext_pat;   /* the pattern grown: its length before (0: none grown), its track, pattern */
    volatile uint8_t note_dirty;      /* (local fork) a take wrote a pattern or the weave: the main loop marks the
                                       * project unsaved (autosave keeps the take) */
    volatile uint8_t tk_w, tk_r, tk_lost;   /* the take's ring (tk): tk_w the interrupt's, tk_r the main loop's, both
                                       * running on; tk_lost: one did not fit */
    /* the song */
    volatile uint8_t rise_kind;       /* the riser (a song slot's RISE and TAIL): 0 none, 1 rising, 2 its tail */
    volatile uint8_t cut;             /* the song is in the CUT at its slot's end: the steps of T1-T8 are quiet */
    volatile uint8_t cl_on, cl_slot, cl_lead;   /* looping a change (seq_loop_change): on, the song's slot it goes
                                       * into, the bars before it */
    uint8_t cl_left;                  /* the loop's bar lines to come before it jumps back */
    volatile uint16_t rise_at, rise_len;   /* the riser's sixteenths gone (this one's start), its length */
    uint16_t to_change;               /* sixteenths to the next scene change, this one counted (0 none): FILL, LAST */
    /* the MOD track (seq.c mod_*; pattern.h AUX_MOD): the MOD pattern playing (0xFF none), its step, the sixteenths
     * into it; its lanes (pool indexes) and their targets (trk << 9 | param), and bit i: lane i holds its target (own),
     * a knob took it until its next value (held); the knobs turned since (mod_hq: their targets, seq_mod_hand); a
     * restart due at the next sixteenth (a scene, a start); the pool's epoch the lanes were read at; the master's
     * values (proj.master: where a glide on one starts) */
    uint8_t mod_pos, mod_six, mod_held, mod_hn, mod_new;
    volatile uint8_t mod_edit;        /* (the UI) the MOD lanes' values, glide or the pattern edited: planned again now */
    uint8_t mod_muted;                /* the MOD track's mute as last seen (its end: the lanes planned again) */
    uint8_t wv_ppat;                  /* the WEAVE track's pattern playing (the scene's) */
    uint16_t mod_epoch;
    /* the clocks out and in */
    uint8_t ext_rebase;               /* re-seed the loop at the next tick it can steer (a clock coming, a play, a
                                       * timeout): its position is that sixteenth's boundary */
    uint8_t ext_src;                  /* MIDI port whose clock is followed (seq_ext_from) */
    volatile uint8_t req_ext;         /* seq_ext_start: the start or continue it precedes waits for the clock's next
                                       * tick (applied by that start, do_start; a stop cancels it as it does the start):
                                       * 1 no clock running, 2 one running */
    uint8_t ext_pre;                  /* of the ticks pending, the ones before that Start in its drain (not its tick) */
    uint8_t ext_wait;                 /* playing, waiting for that tick: no transport clock until it (or half a second
                                       * without one); 2 a start's, 1 a continue's (the tracks' tracks_go then) */
    uint8_t ext_bn, ext_lock;         /* lock: 0 no clock (its next tick re-seeds the loop), 1 its first beat, 2 a beat
                                       * measured */
    uint16_t ext_n;
    int32_t clk_to_next;              /* Q8; the MIDI clock's goes below 0 when it waits for a stretch to end */
    uint32_t clk_pos;                 /* the MIDI clock's next tick, as a position: ticks, 24 a sixteenth (a multiple of 4) */
    uint32_t ext_since;               /* samples since the last clock tick */
    uint32_t ext_t, ext_beat;         /* the clock in's tempo: samples over ext_n ticks, and this beat's (ext_bn ticks) */
    uint32_t ext_six_q8;              /* the clock in's loop: the sixteenth it counts down in, Q8 (ext_tempo seeds it,
                                       * ext_steer moves it; six_q8 reads it under ext) */
    uint32_t ext_tick_no;             /* ticks since the clock's last re-seed: the tick now is position 4 * ext_tick_no */
    volatile int32_t sync_q8;         /* Setup's SYNC: the steps that much before the clock followed (samples Q8; < 0
                                       * after it). The engine sets it each block (engine.c eng_sync_q8); ext_steer
                                       * aims the loop there (LOOM 624c6806) */
    uint32_t ext_lead;                /* how far the sequencer was past the sound when the ticks pending came in (samples
                                       * Q8: the look-ahead's ahead, taken by seq_ext_clock; upstream's in_lead): the
                                       * tick is dated back by it (ext_steer) */
    /* and the other words */
    float bpm, ext_bpm;
    volatile int32_t req_spp;         /* a MIDI Song Position Pointer while stopped (seq_song_position): sixteenths + 1,
                                       * the next Continue's place; 0 none */
    volatile int16_t req_at;          /* seq_start_at: the step the start is from (0: step 1) */
    /* the look-ahead (engine.c): the sequencer run a block ahead of the sound, its calls queued and played at their
     * frames. ahead: how far ahead it is now (samples Q8, 0 when live); live_lead: the same while seq_keys_live plays
     * the keys, which happen at the sound's time: what they set counting from now counts from that much earlier */
    volatile uint32_t ahead;
    uint32_t live_lead;
    uint32_t punch_keys;              /* bits NPUNCH_FX: held keys (set from the key ring, in the interrupt) */
    uint32_t bar_len;                 /* the bar in sixteenths (track 1's span, at least a bar) */
    uint32_t early_sw;                /* tracks that took the next bar line's pattern before it (bit t) */
    uint32_t tick0;                   /* the song's step 1 in six_n's frame, in ticks (24 a sixteenth): where the grid's
                                       * position 0 is (a count-in runs at positions before it) */
    uint32_t cut_from, cut_to;        /* (ours) the song's cut, ahead too: its ends in ticks (pos_tick's frame), equal for none */
    uint32_t punch_sent_d, punch_sent_m;
    uint32_t rng;
    const uint8_t *mst;               /* the master's values (told at mod_pos) */
    /* the arrays */
    volatile uint16_t kmute[NKITM];   /* the scene's kit sounds muted, per kit track (pattern.h scene_t) */
    uint8_t mod_lane[NMODL];
    uint16_t mod_tgt[NMODL], mod_hq[4];
    uint8_t brain_seen[4];            /* the BRAIN track's E1..E4 last read */
    uint16_t ksub[NTRK];              /* bit i: sound i of track t has ratchets to come (krt[t][i].sub) */
    /* the weave (pattern.h weave_step): a track weaving plays its pattern crossed with wv_from's pattern wv_pat by
     * wv_rule; it weaves while its bit is in wv_live (the WEAVE page's keys, held or latched) or wv_rec (the WEAVE
     * track's steps playing). wv_from 0 = no weave set up, else the track + 1. Set by the UI, read here */
    volatile uint8_t wv_from[NSEQT], wv_pat[NSEQT], wv_rule[NSEQT];
    uint8_t wv_left[NSEQT];           /* sixteenths each track's recorded weave still lasts */
    uint8_t wv_rec_at[NSEQT];         /* recording: the step a held weave started on (0xFF none) */
    uint8_t rec_note[8], rec_dest[8], rec_step[8];   /* live record: key, track * NPATT + pattern, step at note-on */
    uint32_t rec_age[8];
    uint32_t rec_written[NSEQT][2];   /* steps written since the playhead last passed them (by step mod 64: a step 64 on
                                       * shares a bit, at most kept a pass longer); on a kit, by the sounds that go
                                       * with the pattern  */
    uint32_t rec_dw[NDRUM][2];        /* the same for the record target's sounds with a length of their own, each by
                                       * its own steps (its own playhead passes them: REPLACE clears its hits alone) */
    uint32_t brain_phys[4];           /* the brain's keys down (bit note): the lowest is the chord's root */
    uint8_t punch_tgt[NPUNCH_FX];     /* each held key's target: 0xFF = its octave's group, else one track */
    uint32_t pat_sig[NSEQT];          /* each track's pattern scale/length bytes last seen (resync's check) */
    uint32_t lrt_on[(NLANE + 31) / 32];   /* bit k: lrt[k] is applied or ramping (locks_tick's scan) */
    uint8_t pl_lock[NTRK][10];        /* a track's player settings as a lock or a MOD lane sets them (LOCK_NONE: its
                                       * knob's; seq.c s_pp: TP_PLAYER, TP_P1..P4, TP_AP1..AP4, TP_RUP) */
    volatile uint32_t kq[32];         /* the keys from the main loop, played in the interrupt */
    uint8_t heard[128];               /* (interrupt) a key of the FM-1's: the note its press played, through the
                                       * conductor (indexed by MIDI note 0..127 so keys held across octave shifts
                                       * don't collide), which its release ends; a kit's (1..NDRUM): the MIDI
                                       * note its press sent */
    /* each track's runtime, each player's, each lane's */
    seq_trk_t t[NSEQT];
    player_t player[NTRK];
    kit_rt_t krt[NTRK][NDRUM];        /* the kit tracks' sounds' tricks (seq.c kit_step) */
    lane_rt_t lrt[NLANE];
    take_t tk[TK_RING];               /* the take's writes not in its undo stage yet */
} seq_t;

void seq_init(seq_t *s, patterns_t *P, uint8_t (*par)[NTP_ALL]);
uint32_t seq_until_event(seq_t *s, uint32_t n);
void seq_advance(seq_t *s, uint32_t k, const seq_sink_t *o);
/* the look-ahead: the keys (and what they make due now: a player's first note) played at once through o, while the
 * sequencer is lead (samples Q8) ahead of the sound; seq_advance then finds none */
void seq_keys_live(seq_t *s, uint32_t lead, const seq_sink_t *o);

/* the MOD track. A lane plays from its first value: at a step with a value a step lane sets it, a glide lane sets it
 * and ramps to the lane's next value (in this pass) over the steps between; past the last value it holds; before the
 * first a glide lane ramps there from the value its target has now (a step lane waits). While a lane holds its
 * target, the pattern's own locks on it wait (they come back when it lets go). A knob turned by hand (the engine's
 * C_PARAM, C_MASTER: seq_mod_hand, in the interrupt) takes its target back until the lane's next value. A scene
 * with another MOD pattern starts it at step 1 (the same: it carries on); a lane letting go (none, "-", a mute, a
 * pattern without its target, the lane removed) gives its target back to the pattern's lock or the knob (it glides
 * there: the targets' slew); a lane of the next pattern on the same target carries on from its value. An edit
 * (mod_edit) plans the lanes again from where they are. A glide's value is sent once a block (never cutting it) */
void seq_mod_hand(seq_t *s, int trk, int param);   /* (the interrupt) a knob turned: trk MODT_MST for the master's */
int seq_mod_value(const seq_t *s, int trk, int param);   /* the value a MOD lane plays on a target now, -1 none */
/* (ours, S29) the engine wrote a target's values afresh, not by hand (C_ALL: a sound, an effect, an undo, a load; FX
 * 1/2's settings; the master's all again): each lane holding one there (param -1: any of trk's) sends its value again,
 * at once through o (lock_put sends only a change, so a step lane, or a glide past its last value, would stay lost) */
void seq_mod_resend(seq_t *s, int trk, int param, const seq_sink_t *o);
int seq_pl_live(const seq_t *s, int trk, int param);   /* a player setting as a lock or a MOD lane holds it now, -1 none
                                                     * (the engine's engine_live for the parameters the sequencer keeps) */
static inline int mod_scale_six(int scale)         /* a MOD step's sixteenths: TS_1 .. TS_16 */
{
    static const uint8_t SIX[NTS] = {1, 1, 2, 3, 4, 5, 6, 8, 16};
    return SIX[scale < NTS ? scale : TS_1];
}

/* main loop / MIDI side (flag writes, picked up at the next block) */
void seq_start(seq_t *s, int from_start);
void seq_start_at(seq_t *s, int trk, int step);   /* from the top, but from track trk's step (0..): every track from
                                                  * the step it would be on then, in its loop */
void seq_stop(seq_t *s);
/* MIDI's Song Position Pointer (F2, sixteenths from the start): heard while stopped, the next Continue starts there
 * (the song: its slot and the bars into it; else each track at the step it would be on); Start (FA) is the top */
void seq_song_position(seq_t *s, int six);
/* MIDI's Start (FA): from the top, the song's first slot too (the slot with the start, in one seq_advance: the main
 * loop publishes no song_pos, below) */
void seq_start_top(seq_t *s);
void seq_song_start(seq_t *s, int slot);   /* the song from slot (0..): the stop, the slot and the start in one
                                             * seq_advance. The main loop must not publish song_on / song_pos itself
                                             * for a restart: a bar line between those writes and the stop advances
                                             * the slot just published (seq_test's song-start) */
/* looping a change: the song from lead bars (2 / 4 / 8) before slot k's start to CL_AFTER bars after it, again and
 * again (each pass a start from there: the notes held end, the effects' tails ring on); seq_stop ends it */
#define CL_AFTER 2
void seq_loop_change(seq_t *s, int k, int lead);
void seq_continue(seq_t *s);
int seq_ext_from(seq_t *s, int src, int tick); /* a clock tick (or Start, Continue, Stop: tick 0) came in on port src
                                                * (any number to 254): 1 = follow it, 0 = another port's clock is followed
                                                * (with none followed, that port's is from now: a Start's too) */
void seq_ext_clock(seq_t *s);                  /* one 24-ppqn tick */
void seq_ext_start(seq_t *s);                  /* a Start or Continue in, before seq_start / seq_continue: step 1 on the
                                                * clock's next tick (half a second at most) */
void seq_cue_scene(seq_t *s, int scene, int at);   /* at the next bar line (at 0), every 2 or 4 bars (2, 4: cue_end), or (1) at the end of track 1's
                                                          * pattern (now, if stopped) */
int seq_cue_left(const seq_t *s);              /* sixteenths before the cued scene's (0: the next), -1 none */
void seq_set_scene(seq_t *s, int scene);       /* now: the scene's patterns, mutes, brain */
#define SEQ_GO_ON 0xFE                /* seq_bar_go's GO: the step it would be on had it not been looped */
void seq_bar_go(seq_t *s, int trk, int go, int from, int to);   /* jump to step GO and play the loop FROM .. TO (to 0 = all), at the next bar line (at once while stopped) */
void seq_cue_pattern(seq_t *s, int trk, int pat);   /* one track's pattern at its wrap */
float seq_tempo(const seq_t *s);
float seq_song_six(const seq_t *s, uint32_t round);   /* the song's place now in sixteenths, round and round; -1:
                                                * stopped, counting in, or REC waiting for its first key (no transport
                                                * clock). On another's clock too: ours is phase-locked there (stage 5),
                                                * so the place is the transport's, steered at its ticks */
float seq_song_inc(const seq_t *s);            /* the place's increment a frame: 256 / six_cur where seq_song_six is a
                                                * place (the sixteenth in progress's own tempo), else the tempo's */
void seq_set_tempo(seq_t *s, float bpm);            /* the tempo at the next sixteenth (main loop) */
uint32_t seq_step_q8(const seq_t *s, int trk);     /* a step of track trk in samples Q8 (its scale, no groove) */
int seq_bar_step(const seq_t *s);                   /* the sixteenth of the bar, from 0 (UI, metronome) */
uint32_t seq_bar_six(const patterns_t *P);          /* the time signature's bar in sixteenths */

/* the keys (main loop): through the track's player and the brain, to the engine; tag = the key */
void seq_key(seq_t *s, int trk, int note, int on, int vel);
/* a key that came in over MIDI: played and recorded as seq_key's, but nothing of it goes back out (its notes, and
 * what a player makes of it: a DAW monitoring the FM-1 would loop) */
void seq_key_midi(seq_t *s, int trk, int note, int on, int vel);
void seq_key_all_off(seq_t *s, int trk);
/* trk's committed kind changed (kit and not): its keys' notes go as seq_key_all_off's, and its take's held notes end
 * there (a release read by the new kind must not end or lengthen another note) */
void seq_key_kind(seq_t *s, int trk);
/* the sustain pedal (MIDI CC 64) on trk: down, keys let go on a synth track keep sounding, and a recorded note lasts,
 * till it comes up (a kit's keys as before) */
void seq_pedal(seq_t *s, int trk, int on);
/* the keys held on trk let go as if lifted (a track left, a USB keyboard gone): a held arp plays on */
void seq_keys_let_go(seq_t *s, int trk);
/* ALL NOTES OFF's last word: an off for every MIDI note still on out there (after the tracks' seq_key_all_off) */
void seq_midi_notes_off(seq_t *s);
void seq_maestro_record(seq_t *s, int trk, const uint8_t *notes, int n);   /* the maestro's chord (up to 8) */
/* a key on the BRAIN track: the lowest key held is the chord's root, its pitch class against the key's tonic
 * (in the octave of middle C) sets the degree; the link track plays the key as pressed, in parallel */
void seq_brain_key(seq_t *s, int note, int on);
int seq_brain_root(const seq_t *s);   /* the note the degree stands for: the key that sets it */
/* a punch-in key: fx = the bit (0..11 the percussive octave, 16..27 the melodic one); target_trk -1 = every
 * track of that octave's group, t = that track only (the bit is moved to the track's own octave). With rec on
 * while playing the key is recorded into the PUNCH track's pattern. The latch (PUNCH track E1) is the UI's:
 * it sends on / off as the latched state changes */
void seq_punch_key(seq_t *s, int fx, int on, int target_trk);
int punch_group_of(const seq_t *s, int trk);        /* 0 percussive (a kit, or a drums-group synth track), 1 melodic */
int seq_is_perc(const seq_t *s, int trk);           /* a kit, or a synth track in the drums group (seq_trk_t perc) */
uint32_t seq_punch_mask(const seq_t *s, int trk);   /* the 12 PX_* bits in force on track trk now (held keys aimed at
                                                     * it or its group, and the sequenced ones); the engine's per-track
                                                     * view, finer than the two masks the punch sink gets */

/* live / step recording (main loop) */
/* on: 0 off; 1 the keys write steps (quantised) while playing (momentary: on while REC is held); 2 the same,
 * and if the transport is started afterwards it waits for the first key, which lands on step 1 (the OP-XY's
 * live recording); count_in (bars) stays as an option on top */
void seq_rec(seq_t *s, int on);
static inline int seq_rec_used(const seq_t *s) { return s->rec_used; }   /* (the take has written something) */
int seq_rec_at(const seq_t *s, int trk, int param);   /* REC + a knob of track 1..8 while playing: the step
                                                     * its lock goes on, of the pattern playing (ppat). -1 none */
int seq_rec_pos(const seq_t *s, int trk);           /* the step live keys land on now */
int seq_step_rec(seq_t *s, int trk, int step, int note, int vel);   /* step record: the note into the step of the
                                                     * track's pattern (overdubs; the UI moves its cursor); 1 = written */
int seq_step_add_notes(seq_t *s, int trk, int step, const uint8_t *notes, int n, int vel);   /* a step held + keys:
                                                     * each note toggled on the step; returns the notes it holds after */
/* step helpers (main loop) */
void step_set_notes(step_t *st, const uint8_t *notes, int n, int vel);
void step_toggle_note(step_t *st, int note);
int step_empty(const step_t *st);
/* a random track's active slots: the steps holding a note or a trick; when none is set, every step plays */
static inline int step_slot_set(const patterns_t *P, const tpat_t *p, int s)
{
    const step_t *st = pat_st(P, p, s);
    return !step_empty(st) || st->comp || st->comp2 || st->cond;
}
static inline int step_slot_on(const patterns_t *P, const tpat_t *p, int s)
{
    int from, to, any = 0;
    pat_loop(p, &from, &to);
    for (int i = from; i < to && !any; i++)
        any = step_slot_set(P, p, i);
    return !any || step_slot_set(P, p, s);
}
