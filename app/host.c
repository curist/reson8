/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 in fm1-base's host simulator (base/host/plat_host.c, which has the common commands): LOOM-8's platform
 * extras as the simulator has them, its checks and its commands. Included by app.c, inside plat_host.c (its statics:
 * now_ms, enc_acc, store, run_ms ...). Tracks, patterns, steps and scenes count from 1 in a script, as the screen
 * shows them; "expect step" reports the playhead 0-based (eng_step).
 *   param T P V                  parameter P (synth.h TP_*: a number or a knob's name, as the knob command's) of track
 *                                T set to V, as a knob would
 *   load N                       every block costs N % (the overload guard's input); -1 = measured
 *   meter N/D                    the time signature (below, with rawmeter V); expect smeter reads the stored byte
 *   meter MS                     run MS ms; print the modelled load's mean and peak (the model: load_model below)
 *   inssides                     autowah's, univibe's and rat's calls and frames since the last, the pair run once
 *                                against each side (efx_ins.h: the mono path's share), printed and zeroed
 *   steps T PAT                  print track T's pattern PAT: each step's notes, component, condition
 *   step T PAT S NOTE VEL        write one note on step S (NOTE 0 clears the step)
 *   chord T PAT S LEN N1 N2 [N3 [N4]]  notes together on step S, LEN quarter steps long
 *   scene N                      switch to scene N now
 *   punch KEY on|off             a punch-in key (0..26 = F3..G5, or w0../b0..) held or released, on the group
 *   brainkey N on|off            a key on the BRAIN track (MIDI note N)
 *   bpm N                        the project's tempo (a decimal allowed: 0.1 BPM steps)
 *   projnew                      a new project (Setup's NEW PROJECT)
 *   blank                        the open project without a band: the kit and seven pianos, nothing unsaved
 *   bandnew NAME|K               a new project as that band (tools/bands.py: its name, or K from 0); expect band: the last
 *                                drawn, expect bandpick: 1 when the draw never repeats and reaches every band
 *   projsave SLOT [NAME]         the project saved into slot SLOT (1..8), named NAME ('_' for a space) if given
 *   expect playnotes N1 N2 ..    Players: the pitches the selected track holds, this frame's
 *   expect heldnotes T N1 N2 ..  the pitches track T's voices hold, or a MIDI track's notes on out
 *   expect ledkey K LEVEL        key K (0..26): 0 off, 1 the glow or the quarter, 2 full
 *   expect playleds, playhi      Players: the keys lit full, and the bright keys drawn, are the pitches held
 *   expect label NAME SHOWN     a knob's name as the screen has it: a capital on each word ('_' for a space)
 *   expect playline TEXT         Players: the line over the keyboard, exactly (it fits its 216 px)
 *   storesave FILE, storeload FILE   the simulated flash's store to a file, and back (an old build's projects)
 *   dump OUT [open|N|all]        (local fork) the store as text: the open project, slot N, or all and the user presets
 *                                (dump.c; tools/loom_dump.py)
 *   takelost                     (ours) a take wrote more in a frame than its undo ring holds
 *   snap N                       (ours, landing 6) the project in memory as the dump reads it, kept as N (1..32);
 *                                expect snap N: the project dumps the same now (the first line that differs)
 *   cores N                      the second core on (1) or off (0): its job then runs in place
 *   poison T, blow T             track T's highest-index sounding voice faults: its filter state NaN, or its dry gains
 *                                x 2^20 (finite, past the track bus's contribution limit) until its next note
 *                                (synth.h synth_host_poison / synth_host_blow; expect heals, fqtrips, postheal)
 *   ccburst N S D1 D2            N CCs (119 on channel 11, which sets nothing), then the message S D1 D2 (0x8A ..), all into
 *                                the engine between two frames ("midi" lets 2 ms pass after each message)
 *   passkey N                    a Bluetooth pairing waits for code N (the header shows it; -1 none)
 *   expect WHAT VALUE            besides fm1-base's: playing, scene, mute (the tracks' bits), songpos, chloop, used (the scenes' bits), voices, drumhits (the kit's hits),
 *                                sounding (the selected track's lowest note on, as MIDI out has it; 0 none),
 *                                keysheld (what keys let go may have left: voices held, keys and notes the players
 *                                have down, MIDI notes on without their off; 0 nothing; upstream's also counts the
 *                                panel's keys, which this host does not track), heldT, arpT,
 *                                keys (the lit keys: 16 characters then 11, '#' lit, '+' mid, '-' dim, '.' off;
 *                                `leds` prints mid and dim alike), buttons (the panel buttons: '#' lit, 'Q' quarter,
 *                                '+' mid, '-' dim, '.' off),
 *                                heals, fqtrips (engine.h eng_heals, eng_fq_trips: the run's faults healed, and of
 *                                them the integer sinks' trips), postheal (the output's peak in dBFS of 2.0, the
 *                                codec's full scale, rounded up, over the blocks from the second after the last
 *                                heal's to now: -999 silence, 999 no heal yet),
 *                                guard, overrun (the guard's longest run of over-budget blocks since the last read, reset
 *                                by the read: the margin), trims (release tails the guard trimmed), tails (notes ringing on in the tail pool), songcut (in a song slot's cut), cores, recarmed (step record armed), recstrip (its 16 cells in the tag's place), oct (the keyboard's octave, -4..4), listrow.NAME (the open list's rows of that name), listsel (the row picked
 *                                in the open list, '_' for a space), dirty, dirtywarn (local fork: saved changes no undo stage
 *                                recorded, ui/say.c mark_dirty_at), quant (the selected pattern's record
 *                                quantise), msg TEXT (the message on screen now, both parts, '_' for a space; an expired one
 *                                fails), slot PLACE WHICH (a place's memory: a track's number, fx1, fx2, mstr; 1 or 2 -- a
 *                                place no track or send is fails the run), slotmode PLACE WHICH (the mode its slot is
 *                                told: a phaser's style + 3 x SYNC), ask, mem (the last save's
 *                                share of a project slot, %), undos / redos (local fork: the undo history's stages to
 *                                undo, to redo), hitsfree (local fork: the kits' hit entries free), smask T S (a kit
 *                                step's sounds, bit k sound k + 1), snudge T S (step S's nudge, -12..12), model_avg /
 *                                model_peak (the last meter's, %), model_avg10 (its mean, tenths), tempo, tempo10 (the
 *                                project's, tenths), taps (Arrange's, HOME held), ext, six (sixteenths since the start), song (the last
 *                                stretch's place, efx_song, to 1e-3 round EFX_SONG), filledT (track T's steps not empty), trk, modsel
 *                                (the MOD track picked), bar (the steps' bar shown, from 1), held (the steps held,
 *                                a bit each), sel (the steps a step editor owns, a bit each), editor (the editor open on
 *                                them: 0 none, 1 the lock editor, 2 tricks, 3 chord / pool mode), dsound (a kit's sound
 *                                shown, from 1),
 *                                punch_drum / punch_mel (the masks in effect,
 *                                PX_* bits), parT.P (P a number or a name: par2.x1, par1.d3.decay), wvT.from|pat|rule|plays
 *                                (local fork: track T's weave), wvlenP (the WEAVE track's pattern P's length), mst.NAME (a
 *                                master value, the mst command's names), pump (the
 *                                pump's duck now, tenths of a dB), modview (MOD VIEW shows on the selected track), modcut /
 *                                envdot (the
 *                                Filter curve's cutoff and the Envelope dot as last drawn: x, -1 none), pictable /
 *                                picdraws (the wavetable picture's table, wt_table_of's index, and how many times its
 *                                band has been drawn; picreset from 0, picbetween PARAM VALUE a lock landing between
 *                                the slices of one banded draw, pictrack the track its cached values are for, -1 none),
 *                                maindraws (how often a page cleared the main band; mainreset from 0), arlights (how
 *                                often an arp attack lit a key; arlreset from 0),
 *                                modticks (the
 *                                knobs with MOD VIEW's tick, a bit each), knobnumK / knobtickK / knobliveK (knob K's
 *                                value as its bar shows it, MOD VIEW's tick on it, the dot on it: 0 / -1 none), mvtakes
 *                                (MOD VIEW's takes of the MOD lanes' values; mvreset from 0), efxclears (the effects
 *                                pool's clear steps that zeroed a slice since efxclearsreset), shedlines (the shed
 *                                lines in the log); and with more words: step T VALUE, page NAME, comp T S VALUE
 *                                (prints both components; checks the first), note T PAT S VALUE, shed LEVEL MASK
 *                                [TRIPS] (the overload guard's ladder: the level, the tracks whose inserts it holds
 *                                dry, a bit each, and the trips since boot),
 *                                shedline TEXT (that line, whole, '_' for a space), knobtext N TEXT (the Nth encoder's
 *                                value on the page drawn now); the MOD track's data: smodS (scene S's MOD pattern, 0
 *                                none), modlanes PAT N, modshape PAT I V and modglide PAT I V (lane I's, from 1);
 *                                cueT (track T's pattern cued for the bar, seq.pcue + 1: 0 none);
 *                                mlive.NAME (a MOD lane's value on master value NAME now, mst's names; -1 none)
 * The demos' stems and taps (tools/demos/render.sh --stems), from the environment:
 *   LOOM_SOLO=1,3,fx1,fx2        only these tracks (dry and their sends) and FX returns sound
 *   LOOM_MST=raw|eq|comp         the master's output taken after that stage (raw: the groups summed, the level;
 *                                comp: the compressor and the level, no limiter); unset: all of it
 *   LOOM_LOAD=N                  the overload guard sees N % (the host's own timing, which varies with what else
 *                                runs, out of the result: render.sh sets 0)
 *   LOOM_MSTSET=comp=0,pump=0    master knobs held at these values whatever the script sets (at each "mst" and at
 *                                "stats reset", which every song has before its "wav")
 * LOOM_THEME=N: the screenshots in theme N (ui.c). The layout audit (gfx_loom.c): its findings fail the run.
 * LOOM_PEAKS=FILE: at the exit, the largest contribution into each integer sink kind (dsp/fixq.c fq_peaks_dump;
 * tools/headroom.py reads it). */
/* a text to print or compare: plain as it is, a packed one in one of sixteen buffers, so several fit one line */
static const char *str(text_in t)
{
    static char b[16][TXT_MAX];
    static uint32_t n;
    return txt(t, b[n++ & 15u]);
}
#include <time.h>
#include "dsp/efx_ins.h"                        /* efx_ins_host_sides: the "inssides" count */
#include "dsp/fixq.h"                           /* fq_peaks_dump: LOOM_PEAKS */
#include "dsp/audit.h"                          /* HOST_INSTR: the host's own state out of the audit's pages */

static float meter_avg, meter_peak, host_load;      /* the last "meter", the model's load now (below) */
static float meter_was;                             /* the mean of the "meter" before it (expect model_rise10) */

/* ---- LOOM-8's platform extras (app.h), simulated */
static uint32_t cpu_peak;
uint32_t plat_cpu_peak_pct(void)
{
    uint32_t p = cpu_peak;
    cpu_peak = 0;
    return p;
}
/* the work of each block in executed instructions (LOOM_WORK=1: macOS's count, proc_pid_rusage, less the count's
 * own cost), in the FM-1's timer ticks at LOOM_WORK_K ticks an instruction (default 0.226: the house demos' mean
 * loads on the FM-1, 2026-10-22). The second core's job runs inline here and its queue hands it every
 * item, so the two cores are modelled as sharing the block evenly: the load is half the work. The profiler (eng_prof)
 * counts in the same ticks with LOOM_WORK=2 (each timer's read is a system call whose cost varies: the blocks' totals
 * then vary by ~10 %; with 1 the timers read nothing), and the overload guard and the note-start check see this load (LOOM_LOAD still wins). "work" prints and resets: the mean, the worst and how many blocks went over 92 and 100 %;
 * LOOM_WORK_LOG=FILE every block: s, load %, core 1's job %, voices, the sixteenth (step_tick), then the stages % (seq synth0 synth1 drum fx mst
 * mix prep note out step comp locks notes fire fxj), then each voice's %, synth_vinfo_of and track (VOICE%:INFO:TRK), then | and each kit key's rendering and
 * hits % (R/H) */
#if !defined(PLAT_WEB)
#include "../tests/host/instr_count.h"          /* instr_now: macOS's count of executed instructions */
static uint64_t host_instr_raw(void) { return instr_now(); }
#else
static uint64_t host_instr_raw(void) { return 0; }
#endif
/* The one reader of a number in the host's script language and its environment. Every command's numbers come through
 * here, never atoi / strtol / atof: those store 0 for a word they cannot read, and 2026-12-04 (S3) `param 1 d3.ftype lp`
 * stored 0, the kit key's filter off, with no word said. A token that is not wholly a number ends the run (exit 2), as
 * host_die does. tools/lint_host_numbers.py (make lint) keeps the bare calls out of this file.
 *   hnum  a whole token, decimal      hnumx  a whole token, as C writes it (0x.., 0..)
 *   hnumu  as hnumx, an unsigned 32-bit (a seed: the device's is a tick count)
 *   hnumpre  the number a token starts with (par1.d2.ftype, 3:2, a pattern with ":REPEATS"): at least one digit
 *   hflt  a whole token, a decimal fraction */
static void hnum_die(const char *s)
{
    printf("demo: not a number \"%s\" (line: %s)\n", s, plat_host_line);
    exit(2);
}
#include <errno.h>
#include <limits.h>
#include <unistd.h>                                    /* (_exit: LOOM_MIX_DUMP's failed write, at the exit) */
static long hnum_core(const char *s, int base, int whole)
{
    char *end;
    long v;
    if (!s || !*s)
        hnum_die(s ? s : "");
    errno = 0;
    v = strtol(s, &end, base);   /* host-numbers: the helper itself */
    if (end == s || (whole && *end) || errno == ERANGE || v < INT_MIN || v > INT_MAX)
        hnum_die(s);
    return v;
}
static int hnum(const char *s) { return (int)hnum_core(s, 10, 1); }
static int hnumx(const char *s) { return (int)hnum_core(s, 0, 1); }
static int hnumpre(const char *s) { return (int)hnum_core(s, 10, 0); }
static uint32_t hnumu(const char *s)               /* a whole token as C writes it, an unsigned 32-bit (a seed) */
{
    char *end;
    unsigned long v;
    if (!s || !*s || *s == '-')
        hnum_die(s ? s : "");
    errno = 0;
    v = strtoul(s, &end, 0);   /* host-numbers: the helper itself (hnum_core's, unsigned) */
    if (end == s || *end || errno == ERANGE || v > 0xFFFFFFFFul)
        hnum_die(s);
    return (uint32_t)v;
}
static double hflt(const char *s)
{
    char *end;
    double v;
    if (!s || !*s)
        hnum_die(s ? s : "");
    v = strtod(s, &end);         /* host-numbers: the helper itself */
    if (end == s || *end)
        hnum_die(s);
    return v;
}
/* (work_enabled's latch, set at its first call -- which may fall inside an audit bracket (dsp/audit.h): HOST_INSTR) */
HOST_INSTR static int work_on = -1, work_fine;
HOST_INSTR static double work_k = 0.226;
HOST_INSTR static uint64_t work_ov;
static uint64_t work_c2, work_calls, work_t0, work_c20;
static uint32_t work_blocks, work_over, work_over92, work_prof0[ENG_PROF_N];
static uint64_t work_subs, work_subs0;                    /* the stretches (sub-blocks) the blocks were cut into */
static double work_sum, work_worst, work_worst_s, work_s;
HOST_INSTR static FILE *work_log;
static uint64_t work_skip;                                /* the simulator's own work inside the render (its MIDI log) */
static uint64_t host_instr(void)                          /* instructions so far, the counting's own left out */
{
    return host_instr_raw() - work_ov * ++work_calls - work_skip;
}
static int work_enabled(void);
static uint8_t wire_on[16][128];                         /* the notes on at MIDI out's wire (expect wireon) */
static uint32_t wire_ons;                                /* note-ons sent so far (expect wireons) */
static void wire_note(uint32_t pkt)
{
    const uint8_t st = (uint8_t)(pkt >> 8), d1 = (uint8_t)(pkt >> 16) & 127, d2 = (uint8_t)(pkt >> 24);
    if ((st & 0xF0) == 0x90 && d2) {
        wire_ons++;
        wire_on[st & 15][d1] = 1;
    } else if ((st & 0xF0) == 0x80 || (st & 0xF0) == 0x90)
        wire_on[st & 15][d1] = 0;                        /* (one off ends the note, however often it was struck) */
}
static void host_midi_out(uint32_t pkt)                   /* MIDI out from the render: the FM-1 queues it, the simulator
                                                           * also writes it to its log, which is not the FM-1's work */
{
    wire_note(pkt);
    if (work_enabled()) {
        uint64_t a = host_instr_raw();
        plat_midi_out(pkt);
        work_skip += host_instr_raw() - a;
    } else {
        plat_midi_out(pkt);
    }
}
static int work_enabled(void)
{
    if (work_on < 0) {
        const char *e = getenv("LOOM_WORK"), *k = getenv("LOOM_WORK_K"), *lg = getenv("LOOM_WORK_LOG");
        work_on = e && *e && *e != '0';
        work_fine = work_on && hnum(e) >= 2;          /* 2: the stages and the voices timed too (noisier) */
        if (k && hflt(k) > 0.0)
            work_k = hflt(k);
        if (work_on) {
            uint64_t a = host_instr_raw(), m = ~0ull;
            for (int i = 0; i < 64; i++) {             /* the least a count costs */
                uint64_t b = host_instr_raw();
                if (b - a < m)
                    m = b - a;
                a = b;
            }
            work_ov = m;
            drumline_host_clock = work_fine ? plat_cycles : 0;
            if (lg && *lg)
                work_log = fopen(lg, "w");
        }
    }
    return work_on;
}
static void work_begin(void)
{
    if (!work_enabled())
        return;
    work_c20 = work_c2;
    work_t0 = host_instr();
}
static int work_end(uint32_t n)                   /* the block's modelled load, %, the guard's input (-1: not counting) */
{
    static const uint8_t ST[] = {PR_SEQ, PR_SYNTH0, PR_SYNTH1, PR_DRUM, PR_FX, PR_MST, PR_MIX, PR_PREP, PR_NOTE, PR_OUT,
                                 PR_STEP, PR_COMP, PR_LOCKS, PR_NOTES, PR_FIRE, PR_FXJ};
    double bud, w, c1;
    uint64_t tot;
    if (!work_enabled() || !n)
        return -1;
    tot = host_instr() - work_t0;
    bud = (double)n * 544.2 / work_k;                     /* the block's budget, instructions */
    w = 50.0 * (double)tot / bud;
    c1 = 100.0 * (double)(work_c2 - work_c20) / bud;
    work_blocks++;
    work_sum += w;
    work_over += w > 100.0;
    work_over92 += w > 92.0;
    if (w > work_worst) {
        work_worst = w;
        work_worst_s = work_s;
    }
    if (work_log) {
        fprintf(work_log, "%.4f %.1f %.1f %d %u", work_s, w, c1, synth_voices_used(SY), (unsigned)seq.step_tick);
        for (unsigned i = 0; i < sizeof ST; i++)
            fprintf(work_log, " %.1f", 100.0 * (double)(eng_prof[ST[i]] - work_prof0[ST[i]]) / ((double)n * 544.2));
        for (unsigned i = 0; i < NVOICE; i++)              /* each voice: its % and engine | flags (synth_vinfo_of), and its
                                                           * track (synth_voice_grp: the bus the queue takes it with, -1 none) */
            fprintf(work_log, " %.1f:%u:%d", 100.0 * (double)synth_vblk_of((int)i) / ((double)n * 544.2),
                    synth_vinfo_of((int)i), synth_voice_grp(SY, (int)i));
        fputs(" |", work_log);                            /* each kit key (every kit): rendering %, its hits % */
        for (unsigned i = 0; i < DL_NSOUND; i++)
            fprintf(work_log, " %.1f/%.1f", 100.0 * (double)drumline_host_cost[i][0] / ((double)n * 544.2),
                    100.0 * (double)drumline_host_cost[i][1] / ((double)n * 544.2));
        fputc('\n', work_log);
    }
    work_subs += eng_prof[PR_SUBS] - work_subs0;
    work_subs0 = eng_prof[PR_SUBS];
    for (unsigned i = 0; i < ENG_PROF_N; i++)
        work_prof0[i] = eng_prof[i];
    memset(drumline_host_cost, 0, sizeof drumline_host_cost);
    work_s += (double)n / 44100.0;
    return (int)(w + 0.5);
}
static void work_print(void)
{
    if (!work_enabled())
        return;
    printf("work: %u blocks, mean %.1f %%, worst %.1f %% at %.2f s, over 92 %%: %u, over 100 %%: %u (k %.3f ticks an "
           "instruction)\n", work_blocks, work_blocks ? work_sum / work_blocks : 0.0, work_worst, work_worst_s,
           work_over92, work_over, work_k);
    if (work_blocks)                                  /* the stretches a block (render_sub calls: the lock ramps' measure) */
        printf("work: %.2f stretches a block\n", (double)work_subs / work_blocks);
    work_subs = 0;
    work_blocks = work_over = work_over92 = 0;
    work_sum = work_worst = work_s = 0.0;
}
/* seqbench: a copy of the sequencer as it plays now, run on through BARS bars with every note going nowhere (no
 * engine, no MIDI, no log), its instructions counted per call: each sixteenth's cost (the calls that fired it),
 * averaged over the bars, in the FM-1's ticks (LOOM_WORK_K) and as a share of a 256-sample block. FILE: each call
 * (its sixteenth, its instructions). The sequencer only reads the patterns while it plays (no recording here). Each 256
 * frames it makes the block's k = 0 call too (as engine_render does, where the lock ramps move), so its instruction
 * totals include those calls */
static void sb_note_on(void *x, int t, int n, int v, int g, uint32_t tag) { (void)x; (void)t; (void)n; (void)v; (void)g; (void)tag; }
static void sb_note_off(void *x, int t, uint32_t tag) { (void)x; (void)t; (void)tag; }
static void sb_drum(void *x, int t, int s, int v, int p, int a, int b) { (void)x; (void)t; (void)s; (void)v; (void)p; (void)a; (void)b; }
static void sb_lock(void *x, int t, int p, int v) { (void)x; (void)t; (void)p; (void)v; }
static void sb_bend(void *x, int t, int c) { (void)x; (void)t; (void)c; }
static void sb_punch(void *x, uint32_t a, uint32_t b) { (void)x; (void)a; (void)b; }
static void sb_midi(void *x, uint8_t a, uint8_t b, uint8_t c) { (void)x; (void)a; (void)b; (void)c; }
static void sb_step(void *x, int t, int s) { (void)x; (void)t; (void)s; }
static void sb_scene(void *x, int s) { (void)x; (void)s; }
static void sb_metro(void *x, int a) { (void)x; (void)a; }
static void sb_pan(void *x, int t, int p) { (void)x; (void)t; (void)p; }
static void sb_drum_off(void *x, int t, int s) { (void)x; (void)t; (void)s; }
static void sb_ghost(void *x, int t, int s, int v) { (void)x; (void)t; (void)s; (void)v; }
static void seq_bench(int bars, const char *file)
{
    static const seq_sink_t NUL = {.note_on = sb_note_on, .note_off = sb_note_off, .drum = sb_drum, .lock = sb_lock,
                                   .bend = sb_bend, .punch = sb_punch, .midi = sb_midi, .step = sb_step,
                                   .scene = sb_scene, .metro = sb_metro, .pan = sb_pan, .drum_off = sb_drum_off,
                                   .ghost = sb_ghost, .ctx = 0};
    static seq_t c;
    double per[METER_MAX] = {0}, tot = 0.0, worst = 0.0;
    uint32_t start, calls = 0, ws = 0, i, frames = 0, bar = seq_bar_six(&pats);
    uint64_t ov;
    FILE *f = file ? fopen(file, "w") : 0;
    if (!work_enabled()) {
        printf("seqbench: LOOM_WORK=1 needed\n");
        return;
    }
    if (!seq.playing) {
        printf("seqbench: the sequencer is not playing\n");
        return;
    }
    {   /* the count's own cost */
        uint64_t a = host_instr_raw(), m = ~0ull;
        for (i = 0; i < 64; i++) {
            uint64_t b = host_instr_raw();
            if (b - a < m)
                m = b - a;
            a = b;
        }
        ov = m;
    }
    c = seq;
    start = c.step_tick;
    while (c.playing && c.step_tick - start < (uint32_t)bars * bar) {
        uint32_t k = seq_until_event(&c, 256u), st;
        uint64_t a, b;
        double d;
        if (!k)
            k = 1;
        if (k > 256u)
            k = 256u;
        if (frames >= 256u) {         /* a block's start: its k = 0 call (its stretches follow) */
            k = 0;
            frames = 0;
        } else
            frames += k;
        a = host_instr_raw();
        seq_advance(&c, k, &NUL);
        b = host_instr_raw();
        d = (double)(b - a > ov ? b - a - ov : 0);
        st = c.step_tick % bar;
        per[st] += d;
        tot += d;
        calls++;
        if (d > worst) {
            worst = d;
            ws = st;
        }
        if (f)
            fprintf(f, "%u %.0f\n", c.step_tick, d);
    }
    if (f)
        fclose(f);
    printf("seqbench: %d bars, %u calls, %.0f instructions a bar (%.2f %% of a core); the dearest call %.0f "
           "(sixteenth %u: %.1f %% of a 256-sample block)\n", bars, calls, tot / bars,
           100.0 * tot / bars * work_k / ((double)bar * seq_step_q8(&c, 0) / 256.0 * 544.2), worst, ws + 1,
           100.0 * worst * work_k / (256.0 * 544.2));
    printf("seqbench: each sixteenth, %% of a 256-sample block on the FM-1 (a bar's average):");
    for (i = 0; i < bar; i++)
        printf(" %u:%.1f", i + 1, 100.0 * per[i] / bars * work_k / (256.0 * 544.2));
    printf("\n");
}
/* seqfire: the call that fires sixteenth SIX (1..16) of the next bar, taken from a copy of the sequencer and replayed N
 * times from the state before it (for a profiler: nothing but that firing runs); its instructions printed */
static void seq_fire(int reps, int six)
{
    static const seq_sink_t NUL = {.note_on = sb_note_on, .note_off = sb_note_off, .drum = sb_drum, .lock = sb_lock,
                                   .bend = sb_bend, .punch = sb_punch, .midi = sb_midi, .step = sb_step,
                                   .scene = sb_scene, .metro = sb_metro, .pan = sb_pan, .drum_off = sb_drum_off,
                                   .ghost = sb_ghost, .ctx = 0};
    static seq_t c, c0;
    uint32_t k = 0, guard = 0;
    uint64_t a, b;
    int i;
    c = seq;
    while (guard++ < 200000u) {               /* to the call that crosses into the sixteenth */
        k = seq_until_event(&c, 256u);
        if (!k)
            k = 1;
        if (k > 256u)
            k = 256u;
        c0 = c;
        seq_advance(&c, k, &NUL);
        if (c.step_tick != c0.step_tick && (int)(c.step_tick % 16u) == six - 1)
            break;
    }
    a = host_instr_raw();
    for (i = 0; i < reps; i++) {
        c = c0;
        seq_advance(&c, k, &NUL);
    }
    b = host_instr_raw();
    printf("seqfire: sixteenth %d, %d replays, %.0f instructions a call (with the state copy, %u B)\n", six, reps,
           (double)(b - a) / reps, (unsigned)sizeof c);
}
static double host_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}
static uint32_t render_t0(void) { return (uint32_t)(uint64_t)(host_ns() / 10.0); }
static int ring_force = -1;                          /* the script's "ring N": the output ring's spare blocks (-1 none) */
static int render_ahead(void) { return ring_force; }
static uint32_t render_pct(uint32_t t0, uint32_t n)   /* the block's share of its time on this machine, % */
{
    uint32_t pct = (uint32_t)(100.0 * (double)(render_t0() - t0) * 10.0 / ((double)n * 1e9 / 44100.0));
    if (pct > cpu_peak)
        cpu_peak = pct;
    return pct;
}
uint32_t plat_cycles(void)   /* the profiler's clock: nanoseconds / 10 here (LOOM_WORK: the FM-1's ticks, modelled) */
{
    if (work_enabled())                              /* (LOOM_WORK=1: the blocks alone; their timers read nothing) */
        return work_fine ? (uint32_t)((double)host_instr() * work_k) : 0u;
    return render_t0();
}   /* the profiler's clock: nanoseconds / 10 here */

/* the store's copy before the current one (storage.c keeps two on the FM-1): kept here beside fm1-base's store */
static uint8_t store_prev[OBJ_NOBJ][PLAT_STORE_MAX];
static int store_prev_len[OBJ_NOBJ] = {[0 ... OBJ_NOBJ - 1] = -1};
static int storefail_n;                              /* the script's "storefail N": the next Nth save fails, 0 off */
int loom_store_save(uint32_t obj, const void *src, uint32_t len)
{
    int n = obj < OBJ_NOBJ ? store_len[obj] : -1, rc;   /* (not plat_store_size: it refills plat_store_buf, src maybe) */
    if (storefail_n && !--storefail_n)
        return -1;                                   /* a power cut's write that did not take: nothing moved */
    if (n > 0) {
        memcpy(store_prev[obj], store[obj], (size_t)n);
        store_prev_len[obj] = n;
    }
    rc = plat_store_save(obj, src, len);
    if (rc && n > 0)
        store_prev_len[obj] = -1;                   /* (a save refused: nothing moved) */
    return rc;
}
int plat_store_load_prev(uint32_t obj, void *dst, uint32_t max)
{
    int n;
    if (obj >= OBJ_NOBJ || (n = store_prev_len[obj]) < 0)
        return -1;
    if ((uint32_t)n > max)
        n = (int)max;
    memcpy(dst, store_prev[obj], (size_t)n);
    return n;
}

/* the second core, simulated: a job runs at once, in order (the split path, the same sums). LOOM_C2_DEFER=1 is the
 * other legal schedule of the same code: the job is held and runs at the next plat_cpu2_wait, the core answers busy
 * while one is held and refuses another (as a busy core would) -- so the shared kit's post takes its second-core
 * branch (ws_bus2), and an effects' job held past the block's start takes c2_late/c2_chain.
 * (data-centric render, step 1: the shuffle test's machinery) two seeded schedules more, each deterministic for its seed:
 *   LOOM_C2_REFUSE=<seed>  the second core refuses the master's, the effects' and the encode's jobs (eng_c2_master,
 *                          eng_c2_fx, eng_c2_bta) each with probability 1/2, so the engine's first-core fallbacks run them;
 *                          the voices' job inline as ever
 *   LOOM_C2_SEED=<seed>    the second core a coroutine, the two run one at a time under a token: a job handed over waits for
 *                          it; at every plat_cpu2_sync and plat_cpu2_busy the core holding it passes it on with
 *                          probability 1/2 (the first core only while a job is unfinished); plat_cpu2_wait passes it
 *                          until the job is done; the job's end hands it back. plat_cpu2_run refuses while one is
 *                          unfinished, plat_cpu2_busy is 1 while one is. The order of every read and write between the
 *                          cores is the coin's, so the cores' progress interleaves as the seed says
 * Both draw from a xorshift32 of their own; LOOM_C2_DEFER=2 beside LOOM_C2_SEED fails a voices' job that posted the
 * shared kit at its wait, as it does deferred (the fault path from wherever the seed stopped the second core).
 * LOOM_C2_FAULT=both|lost: once a run the second core renders a synth voice twice, or takes one and never renders it
 * (engine.c eng_host_fault): the counters' own test. LOOM_BAD_PLAN=1: render_sub corrupts the queue's plan word once,
 * so core 1's check fails: it takes nothing and runs no ensure for that stretch (the first core completes the due);
 * LOOM_FX_UPFRONT=1: the effects' job runs inline at block start before the sequencer, today's schedule, with no
 * handoff or slicing. LOOM_WRONG_CORE=1: core2_job calls ret_into for core 0 once, and
 * the run aborts naming it (engine.c ENG_ON_CORE); LOOM_WRONG_SINK=1: one posting take of the second core's handed
 * SK_MEL, and synth_bus_out's registry check aborts; LOOM_KIT_TWICE=1: one shared-kit voice rendered twice in a
 * stretch, and the kits' masks abort. LOOM_C2_DIMS=1 prints engine.c's placement counters at the exit, a line;
 * LOOM_MIX_DUMP=<f32>: each block's output as floats (eng_host_mix: l r interleaved), and <f32>.idx a line "count\tname"
 * (the floats written, the script's basename), the format of dsp_hash's DSP_HASH_DUMP. A session's flags count as one
 * case: the host runs one script. Read at app_init, before the first block (host_c2_env). */
static int cpu2_on = 1;
static int cpu2_defer;
static void (*cpu2_held)(uint32_t);
static uint32_t cpu2_held_arg;
static uint32_t c2_refuse_x, c2_seed_x;                 /* the xorshift32s (0: that mode off) */
static int c2_dims;
static FILE *mix_f;
static char mix_idx[600], mix_name[256];
static unsigned long mix_n;
static int mix_bad;                                     /* (a short write: the dump is not the run's) */
static int c2_coin(uint32_t *x)                         /* 1 with probability 1/2 */
{
    uint32_t v = *x;
    v ^= v << 13;
    v ^= v >> 17;
    v ^= v << 5;
    *x = v;
    return (int)(v >> 31);
}
static uint32_t c2_seeded(const char *e)                /* a seed's first state: scrambled, so 1..8 start apart; never 0 */
{
    uint32_t v = hnumu(e) * 0x9E3779B1u + 0x7F4A7C15u, k;
    v = v ? v : 1u;
    for (k = 0; k < 8; k++)
        (void)c2_coin(&v);
    return v;
}
int plat_cpu2_set(int on) { cpu2_on = on; return 0; }
int plat_cpu2_on(void) { return cpu2_on; }
static int cpu2_in;                                     /* (a job of the second core's running here: the inline, deferred
                                                         * and Bluetooth-held jobs -- plat_host_core) */
static void cpu2_job(void (*fn)(uint32_t), uint32_t arg)
{
    uint64_t a = work_enabled() ? host_instr() : 0;
    cpu2_in = 1;
    fn(arg);
    cpu2_in = 0;
    if (work_on > 0)
        work_c2 += host_instr() - a;
}
#if !defined(PLAT_WEB)
/* the two cores one thread, switched in place (a coroutine): the token's holder runs and the other is parked in its
 * swapcontext, so every pass is the same order of reads and writes the token gave two threads, without a kernel wake
 * a pass (the shuffle test's thousands a run). macOS keeps the ucontext calls behind _XOPEN_SOURCE and deprecated */
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 600
#endif
#include <ucontext.h>
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
/* a context with its machine state behind it: macOS sizes ucontext_t by _XOPEN_SOURCE at the unit's first system
 * header (plat_host.c's, before this one), without it 56 B and no room for the registers getcontext saves after the
 * fields (880 B whole) -- the second context was overwritten. HOST_INSTR: each pass writes them, outside the audit's
 * pages (dsp/audit.h) */
typedef struct {
    ucontext_t uc;
#if defined(__APPLE__)
    _STRUCT_MCONTEXT mc;
#endif
} c2_ctx_t;
HOST_INSTR static c2_ctx_t c2_ctx1, c2_ctx2;
static int c2_tok;                                      /* who runs: 0 the first core, 1 the second (LOOM_C2_SEED) */
static void (*c2_fn)(uint32_t);                         /* the job handed over, until it ends */
static uint32_t c2_fn_arg;
static uint32_t c2_bus2_at;                             /* (eng_c2_bus2 when the job was handed over, and the job, until
                                                         * a wait: LOOM_C2_DEFER=2) */
static void (*c2_last_fn)(uint32_t);
static int c2_thread;
static void c2_pass(int to)                             /* the token from the core holding it to `to`, and back */
{
    c2_tok = to;
    if (to)
        swapcontext(&c2_ctx1.uc, &c2_ctx2.uc);         /* (back when the second core passes it, or its job ends) */
    else
        swapcontext(&c2_ctx2.uc, &c2_ctx1.uc);
}
static void c2_main(void)                               /* the second core: a job at a time, while it holds the token */
{
    for (;;) {
        c2_fn(c2_fn_arg);                               /* (its work uncounted: the seeded runs are LOOM_LOAD's) */
        c2_fn = 0;
        c2_tok = 0;                                     /* (the job's end: the token back to the first core) */
        swapcontext(&c2_ctx2.uc, &c2_ctx1.uc);
    }
}
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
static void c2_maybe(void)                              /* the coin at a sync or a poll: the holder passes the token on */
{
    if (c2_tok ? 1 : c2_fn != 0)
        if (c2_coin(&c2_seed_x))
            c2_pass(!c2_tok);
}
#endif
int plat_cpu2_run(void (*fn)(uint32_t), uint32_t arg)
{
    if (!cpu2_on)
        return 0;
    if (c2_refuse_x && (fn == eng_c2_master || fn == eng_c2_fx
#if FM1B_BT_AUDIO
                        || fn == eng_c2_bta
#endif
                        ) && c2_coin(&c2_refuse_x))
        return 0;
#if !defined(PLAT_WEB)
    if (c2_seed_x) {
        if (c2_fn)                                      /* (one job at a time: still at the last) */
            return 0;
        if (!c2_thread) {                               /* (the second core's context: its own 8 MB stack) */
            static const size_t stack = 8u << 20;
            void *sp = malloc(stack);
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
            if (!sp || getcontext(&c2_ctx2.uc)) {
                printf("LOOM_C2_SEED: no second core\n");
                exit(2);
            }
            c2_ctx2.uc.uc_stack.ss_sp = sp;
            c2_ctx2.uc.uc_stack.ss_size = stack;
            c2_ctx2.uc.uc_link = 0;
            makecontext(&c2_ctx2.uc, c2_main, 0);
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
            c2_thread = 1;
        }
        c2_fn_arg = arg;
        c2_bus2_at = eng_c2_bus2;
        c2_last_fn = fn;
        c2_fn = fn;                                     /* (it starts when the token first passes) */
        return 1;
    }
#endif
    if (cpu2_defer) {
        if (cpu2_held)
            return 0;
        cpu2_held = fn;
        cpu2_held_arg = arg;
        return 1;
    }
    cpu2_job(fn, arg);
    return 1;
}
int plat_cpu2_wait(void)
{
    void (*fn)(uint32_t) = cpu2_held;
#if !defined(PLAT_WEB)
    if (c2_seed_x) {
        const int voices = c2_last_fn == eng_c2_voices;
        while (c2_fn)
            c2_pass(1);
        c2_last_fn = 0;
        if (cpu2_defer == 2 && voices && eng_c2_bus2 != c2_bus2_at) {   /* (LOOM_C2_DEFER=2 with a seed: a voices' job
                                                    * that posted the shared kit reports a failure, as below -- the fault
                                                    * path then replays a second core that stopped anywhere in the queue,
                                                    * a shared track's part in its pair among them) */
            c2_bus2_at = eng_c2_bus2;
            eng_c2_failed++;
            return 1;
        }
        return 0;
    }
#endif
    if (fn) {
        uint32_t b = eng_c2_bus2;
        cpu2_held = 0;
        cpu2_job(fn, cpu2_held_arg);
        if (cpu2_defer == 2 && fn == eng_c2_voices && eng_c2_bus2 != b) {   /* (LOOM_C2_DEFER=2: a voices' job that posted the shared kit
                                                    * reports a failure, as a fault after its post would: the first core's fault
                                                    * path re-renders what it took) */
            eng_c2_failed++;
            return 1;
        }
    }
    return 0;
}
void plat_cpu2_sync(void)
{
#if !defined(PLAT_WEB)
    if (c2_seed_x)
        c2_maybe();
#endif
}
int plat_cpu2_busy(void)                                /* (a job ran at once, unless it is held or seeded) */
{
#if FM1B_BT_AUDIO
    if (cpu2_held && !c2_seed_x) {                      /* (the Bluetooth host's held job runs at this poll, which says 1: the
                                                         * job ran during it; the next says 0. engine.c's mst_finish loops on
                                                         * `mst_ran != 2 && plat_cpu2_busy()` and would spin on a job held for
                                                         * a wait that comes after the loop) */
        void (*fn)(uint32_t) = cpu2_held;
        cpu2_held = 0;
        cpu2_job(fn, cpu2_held_arg);
        return 1;
    }
#endif
#if !defined(PLAT_WEB)
    if (c2_seed_x) {
        c2_maybe();
        return c2_fn != 0;
    }
#endif
    return cpu2_held != 0;
}
#if FM1B_BT_AUDIO
void plat_bta_encode(void) {}                           /* (the Bluetooth host's stream encodes nothing: the job's place in the
                                                         * schedule is what runs, engine.c bta_job, mst_job) */
#endif
/* the core the caller runs on (engine.c ENG_ON_CORE): 1 while the second core's job runs -- a job run inline, deferred or
 * held (cpu2_job), or the seeded second core holding the token (LOOM_C2_SEED: the first core waits meanwhile) -- else 0 */
#if !defined(PLAT_WEB)
int plat_host_core(void)                                /* (engine.h declares it likewise: not in the browser's build) */
{
    if (c2_seed_x)
        return c2_tok == 1;
    return cpu2_in;
}
#endif
int plat_cpu2_gave_up(void) { return 0; }
uint32_t plat_cpu2_bad(void) { return 0; }
int plat_cpu2_barred(void) { return 0; }
static void mixdump_put(const float *lr, uint32_t n)        /* LOOM_MIX_DUMP: a block's output */
{
    size_t w = fwrite(lr, 4, 2u * n, mix_f);
    mix_bad |= w != 2u * n;
    mix_n += (unsigned long)w;
}
/* the output after a heal (expect postheal): heal() runs at the start of the block after the zeroed one, so the block
 * that sees eng_heals move is the heal's own; the peak is taken from the block after it on */
static uint16_t ph_heals;                               /* eng_heals at the last block */
static int ph_from;                                     /* 1: the heal's block was seen; the next ones count */
static float ph_pk = -1.0f;                             /* the peak since, |l| or |r|; < 0: no heal yet */
static void host_mix(const float *lr, uint32_t n)       /* (engine.h eng_host_mix: every block's output) */
{
    uint32_t i;
    if (mix_f)
        mixdump_put(lr, n);
    if (eng_heals != ph_heals) {
        ph_heals = eng_heals;
        ph_pk = 0.0f;
        ph_from = 1;
        return;
    }
    if (!ph_from)
        return;
    for (i = 0; i < 2u * n; i++) {
        const float a = lr[i] < 0.0f ? -lr[i] : lr[i];
        ph_pk = a > ph_pk ? a : ph_pk;
    }
}
static int postheal_db(void)
{
    if (ph_pk < 0.0f)
        return 999;
    if (ph_pk == 0.0f)
        return -999;
    return (int)ceil(20.0 * log10((double)ph_pk / 2.0));
}
static void peaks_exit(void) { fq_peaks_dump(getenv("LOOM_PEAKS")); }   /* (LOOM_PEAKS, at the exit) */
static void c2_exit(void)                               /* at the exit: the dump's index, the counters' line */
{
    if (mix_f) {
        FILE *f;
        mix_bad |= ferror(mix_f) != 0;
        mix_bad |= fclose(mix_f) != 0;
        mix_f = 0;
        if (mix_bad || !(f = fopen(mix_idx, "w")) || fprintf(f, "%lu\t%s\n", mix_n, mix_name) < 0 || fclose(f)) {
            remove(mix_idx);                            /* (no index: the dump is not taken for the run's) */
            printf("LOOM_MIX_DUMP: the dump or its index was not written whole (%lu floats)\n", mix_n);
            fflush(stdout);
            _exit(3);
        }
    }
    if (c2_dims) {
        printf("LOOM_C2_DIMS late %u kit_short %u mst2 %u fxc2 %u bus2 %u took0 %u took1 %u c2_drums %u "
               "c2_failed %u failed_shared %u poison_core %d poison_shared %u steal_shared %u shared_trk %u chain_late %u "
               "kpost2 %u kpost0 %u bad_plan %u items_both %u items_lost %u\n",
               (unsigned)eng_late, (unsigned)eng_kit_short, (unsigned)eng_mst2,
               (unsigned)eng_fxc2, (unsigned)eng_c2_bus2, (unsigned)eng_took[0], (unsigned)eng_took[1],
               (unsigned)eng_c2_drums, (unsigned)eng_c2_failed, (unsigned)eng_c2_failed_shared, synth_host_poison_core,
               (unsigned)eng_poison_shared, (unsigned)eng_steal_shared, (unsigned)eng_shared_trk, (unsigned)eng_chain_late,
               (unsigned)eng_kpost2, (unsigned)eng_kpost0, (unsigned)eng_bad_plan_hit, (unsigned)eng_items_both,
               (unsigned)eng_items_lost);
        fflush(stdout);
    }
}
static void host_c2_env(void)                           /* LOOM_C2_REFUSE, LOOM_C2_SEED, LOOM_C2_DIMS, LOOM_MIX_DUMP (once,
                                                         * at app_init: before the first block) */
{
    static int done;
    const char *e;
    if (done)
        return;
    done = 1;
    if ((e = getenv("LOOM_C2_REFUSE")) && *e)
        c2_refuse_x = c2_seeded(e);
#if !defined(PLAT_WEB)
    if ((e = getenv("LOOM_C2_SEED")) && *e)
        c2_seed_x = c2_seeded(e);
#endif
    if ((e = getenv("LOOM_TAIL_N")) && *e && hnum(e) >= 0 && hnum(e) <= TAIL_N)   /* (the tail pool's slots, 0..TAIL_N) */
        synth_host_tails = hnum(e);
    c2_dims = (e = getenv("LOOM_C2_DIMS")) && *e && *e != '0';
    if ((e = getenv("LOOM_C2_FAULT")) && *e)            /* (the counters' own test: both = one item rendered twice, lost
                                                         * = one taken and never rendered; engine.c eng_host_fault) */
    {
        eng_host_fault = !strcmp(e, "both") ? 1 : !strcmp(e, "lost") ? 2 : 0;
        if (!eng_host_fault) {
            printf("LOOM_C2_FAULT: both or lost, not \"%s\"\n", e);
            exit(2);
        }
    }
#if !defined(PLAT_WEB)
    eng_host_bad_plan = (e = getenv("LOOM_BAD_PLAN")) && *e == '1';        /* (engine.c render_sub: the plan word corrupted
                                                         * once, core 1 takes nothing and runs no ensure) */
    eng_host_fx_upfront = (e = getenv("LOOM_FX_UPFRONT")) && *e == '1';    /* (engine.c engine_render: the fx job inline at
                                                         * block start, today's schedule) */
    eng_host_wrong_core = (e = getenv("LOOM_WRONG_CORE")) && *e == '1';   /* (ENG_ON_CORE's own test: a stage named for
                                                         * core 0 on the second core, once, aborts) */
    eng_host_wrong_sink = (e = getenv("LOOM_WRONG_SINK")) && *e == '1';   /* (the sinks' registry's: one posting take on
                                                         * the second core handed SK_MEL aborts) */
    eng_host_kit_twice = (e = getenv("LOOM_KIT_TWICE")) && *e == '1';     /* (the kits' masks': one shared-kit voice
                                                         * rendered twice in a stretch aborts) */
#endif
    if ((e = getenv("LOOM_MIX_DUMP")) && *e) {
        const char *sc = plat_host_script ? plat_host_script : "", *b = strrchr(sc, '/');
        snprintf(mix_idx, sizeof mix_idx, "%s.idx", e);
        snprintf(mix_name, sizeof mix_name, "%s", b ? b + 1 : sc);
        if (!(mix_f = fopen(e, "wb"))) {
            printf("LOOM_MIX_DUMP: cannot write %s\n", e);
            exit(2);
        }
    }
    eng_host_mix = host_mix;                            /* (the dump's, and expect postheal's) */
    if (c2_dims || mix_f)
        atexit(c2_exit);
    if ((e = getenv("LOOM_PEAKS")) && *e)
        atexit(peaks_exit);
}
int plat_vdc14_mv(void) { return 1600; }
int plat_sysvdd_mv(void) { return 1380; }
int plat_last_crash(uint32_t v[5]) { (void)v; return 0; }

/* ---- the script */
static void run_ms(uint32_t ms);                        /* (plat_host.c's, after this) */
static int host_fails;
static int key_of(const char *s);

static int host_kit(int t) { return t >= 0 && t < NTRK && proj.trk[t].par[TP_ENGINE] == EG_DRUMLINE; }   /* 0-based */
static tpat_t *pat_of(int t, int p)             /* track T, pattern P (1-based; P 0 = the one playing) */
{
    if (t < 1 || t > NSEQT)
        return 0;
    if (p == 0)
        p = seq.ppat[t - 1] + 1;
    if (p < 1 || p > NPATT)
        return 0;
    return &pats.pat[t - 1][p - 1];
}

static void steps_print(int t, int p)
{
    tpat_t *tp = pat_of(t, p);
    int s, k;
    if (!tp) {
        printf("steps: no track %d pattern %d\n", t, p);
        return;
    }
    printf("  track %d pattern %d: %d steps, scale %d, nlen %d\n", t, p, tp_len(tp), (int)TP_SC(tp), tp->nlen);
    for (s = 0; s < tp_len(tp); s++) {
        const step_t *st = pat_st(&pats, tp, s);
        if (step_empty(st) && !st->comp && !st->comp2 && !st->cond)
            continue;
        printf("    %2d:", s + 1);
        for (k = 0; k < SN && !host_kit(t - 1); k++)
            if (st->note[k])
                printf(" %d", st->note[k]);
        for (k = 1; k <= NDRUM && host_kit(t - 1); k++)   /* a kit's step: its sounds */
            if (kit_has(st, k))
                printf(" %d", k);
        printf("  vel %d len %d nudge %d comp %d/%d comp2 %d/%d cond %d\n", st->vel, st->len, st->nudge, st->comp,
               st->cval, st->comp2, st->cval2, st->cond);
    }
    for (k = 0; k < NLANE; k++) {                   /* the pattern's lock lanes: each locked step and its value */
        const lane_t *l = &pats.lane[k];
        if (!l->used || l->trk != t - 1 || l->pat != p - 1)
            continue;
        printf("    lane %d param %d:", k, l->param);
        for (s = 0; s < PAGE_STEPS; s++)
            if (l->val[s] != LOCK_NONE)
                printf(" %d=%d", lane_page(l) * PAGE_STEPS + s + 1, l->val[s]);
        printf("\n");
    }
}

static int isnum(const char *s);
static int ieq(const char *a, const char *b);
static int host_row_find(const char *nm, size_t l, int ci, int pick);
static int param_of(const char *s);
static int place_of(const char *s);
static void mod_target(const char *tw, const char *pw, int *tgt, int *param);
static const char *const MN[NMS] = {"lo", "mid", "hi", "clip", "color", "camount", "ctone", "cmix", "perc", "mel",
                                    "comp", "pump", "pumpby", "release", "accent", "level", "ck3", "cx1", "cx2",
                                    "cx3", "cx4", "dfilt", "melf", "mfilt", "fres"};
/* the open slot's object 0 as the simulated flash holds it: the container's version, 0 when it is no container */
static uint32_t store_version(int slot)
{
    const uint8_t *p;
    if (slot < 0 || slot >= NPROJ || store_len[OBJ_PROJ(slot, 0)] < (int)CT_HEAD)
        return 0;
    p = store[OBJ_PROJ(slot, 0)];
    if (get32(p) != CT_MAGIC_PROJ)
        return 0;
    return (uint32_t)p[4] | (uint32_t)p[5] << 8;
}

/* a key's level as "expect keys" prints it: '#' lit, '+' mid (plat_lights_mid), '-' dim (the glow), '.' off. `leds`
 * prints mid and dim alike as '+'; this tells them apart, because the app asks for them separately (ui.c's
 * plat_lights_mid) and a check that merged them would pass if a mid key were lit only dim */
static char key_lvl(int k)
{
    return (lit_keys >> k & 1u) ? '#' : (mid_keys >> k & 1u) ? '+' : (dim_keys >> k & 1u) ? '-' : '.';
}
/* a panel button's level as "expect buttons" prints it: '#' lit, 'Q' quarter (plat_lights_qtr), '+' mid,
 * '-' dim (the glow), '.' off */
static char btn_lvl(int b)
{
    return (lit_btn >> b & 1u) ? '#' : (qtr_btn >> b & 1u) ? 'Q' : (mid_btn >> b & 1u) ? '+' :
           (dim_btn >> b & 1u) ? '-' : '.';
}

/* expect keysheld (LOOM d9e0675's, without its panel-keys count): what keys let go may have left */
static int keys_held(void)
{
    int n = 0, v[5] = {0};
    for (int t = 0; t < NTRK; t++) {
        const player_t *pl = &seq.player[t];
        v[0] += synth_held_trk(SY, t);
        v[1] += pl->nphys + __builtin_popcount(pl->drums_down);
        v[2] += pl->nsounding + pl->nheld + (pl->arp_note != 0);
        for (int i = 0; i < 4; i++) {
            v[3] += __builtin_popcount(pl->sent[i]);
            v[4] += __builtin_popcount(pl->phys[i]);
        }
    }
    for (int i = 0; i < 5; i++)
        n += v[i];
    if (n)
        printf("  held: %d voices, %d keys, %d players' notes, %d MIDI notes on, %d key bits\n", v[0], v[1], v[2], v[3],
               v[4]);
    return n;
}

/* cellcheck 1|0: after a frame whose playhead cells were drawn alone (pages.c steps_cells), the main area drawn whole
 * from the same state, and the screen compared: cellbad counts the frames where any pixel differed (printed), cellchecks
 * the frames compared. Its whole draws are not counted in maindraws */
static int cell_check_on;
static uint32_t cell_bad, cell_checks;
static void host_cell_check(void)
{
    static uint16_t was[240 * 240];
    uint32_t m = main_draws, n = 0, i;
    if (!cell_check_on)
        return;
    for (i = 0; i < 240u * 240u; i++)
        was[i] = fb[i];
    ui.sig[1] = 0;
    gfx_bands(draw_page, ui.sig, sizeof ui.sig / sizeof ui.sig[0], GB_SPLASH);
    main_draws = m;
    for (i = 0; i < 240u * 240u; i++)
        n += fb[i] != was[i];
    cell_checks++;
    if (n) {
        cell_bad++;
        printf("CELLCHECK frame %u: %u pixels differ from the page drawn whole\n", (unsigned)ui.frame, (unsigned)n);
    }
}

/* bandstep's write between a banded draw's passes: every playhead a step on (its pattern's length), and the sixteenths
 * WEAVE's Steps reads, as the render writes them mid-draw on the device */
static void host_band_step(void)
{
    for (int t = 0; t < NSEQT; t++) {
        uint32_t len = tp_len(tpat(t)) ? tp_len(tpat(t)) : 16u;
        eng_step[t] = (uint8_t)((eng_step[t] + 1u) % len);
    }
    seq.step_tick++;
}

/* fm1-base's expect, for LOOM-8's own state with one value */
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "splash"))                    /* the pluck splash runs (app.c) */
        *got = sp_on;
    else if (!strcmp(what, "wireon")) {             /* notes left on at MIDI out's wire, all channels */
        *got = 0;
        for (int c = 0; c < 16; c++)
            for (int n = 0; n < 128; n++)
                *got += wire_on[c][n];
    } else if (!strcmp(what, "wireons"))            /* note-ons sent at MIDI out so far */
        *got = (int)wire_ons;
    else if (!strcmp(what, "keysheld"))
        *got = keys_held();
    else if (!strcmp(what, "instr_parsed"))         /* the instrument sets parsed and kept (dsp/hybrid.c) */
        *got = hyb_instr_parsed();
    else if (!strcmp(what, "playing"))
        *got = seq.playing;
    else if (!strcmp(what, "rec"))                  /* recording now (live: REC held, latched, or REC + PLAY) */
        *got = seq.rec != 0;
    else if (!strcmp(what, "oct"))                  /* the keyboard's octave, -4..4 (ui.oct; a track's own: parT.oct) */
        *got = ui.oct;
    else if (!strcmp(what, "recstrip"))             /* step record's 16 cells shown in the tag's place, as last drawn */
        *got = strip_shown;
    else if (!strcmp(what, "recarmed"))             /* step record armed (REC tapped while stopped; ui.rec_armed) */
        *got = ui.rec_armed;
    else if (!strcmp(what, "recheld")) {            /* the take's notes still held (rec_note's slots in use) */
        *got = 0;
        for (int i = 0; i < 8; i++)
            *got += seq.rec_note[i] != 0;
    }
    else if (!strcmp(what, "scene"))
        *got = seq.scene + 1;
    else if (!strcmp(what, "mute"))                 /* the scene's note mutes (bit t-1 for track t) */
        *got = seq.mute;
    else if (!strcmp(what, "amute") || !strcmp(what, "awet")) {   /* the engine's audio mutes (the Mix page's, a
                                                     * solo's others): muted, wet only (bit t-1 for track t) */
        *got = 0;
        for (int t = 0; t < NTRK; t++)
            *got |= (eng_amix[t] == (what[1] == 'm' ? AMIX_MUTE : AMIX_WET)) << t;
    } else if (!strcmp(what, "glfo"))               /* the shared LFO now, -100..100 (a pump: -depth at a hit) */
        *got = (int)(engine_glfo_now() * 100.0f);
    else if (!strcmp(what, "condscale"))          /* the conductor's scale (BS_*: condscale sets it) */
        *got = seq.brain_scale;
    else if (!strcmp(what, "conddeg"))              /* the conductor's degree, signed (conddeg sets it) */
        *got = (int8_t)seq.brain_deg;
    else if (!strcmp(what, "lfocyc") || !strcmp(what, "lfocyc0"))   /* the LFO page's curve: cycles gone by since the last ask,
                                                     * x10 (lfocyc0: counted from now, always 0) */
    {
        static float was;
        *got = what[6] ? 0 : (int)((lfo_scroll - was) * 10.0f + 0.5f);
        was = lfo_scroll;
    }
    else if (!strncmp(what, "mixbar", 6))           /* mixbarT: track T's meter on the Mix page, its height in pixels */
        *got = (int)mix_y(mix_db[(hnumpre(what + 6) - 1) & 7]);
    else if (!strcmp(what, "sounding")) {           /* the selected track's lowest note on, as MIDI out has it (0: none) */
        const int trk = sel_trk();
        *got = 0;
        for (int w = 0; trk < NTRK && w < 4 && !*got; w++)
            if (seq.player[trk].sent[w])
                *got = 32 * w + __builtin_ctz(seq.player[trk].sent[w]);
    }
    else if (!strcmp(what, "metronome"))            /* Setup's CLICK: 0 off, 1 rec only, 2 on (saved with the project) */
        *got = proj.metronome;
    else if (!strcmp(what, "countin"))              /* the count-in's choice (0 off, 1 1 bar, 2 2 bars, 3 first note) */
        *got = count_in();
    else if (!strcmp(what, "recmode"))              /* REC's mode: 0 auto, 1 overdub, 2 replace, 3 extend */
        *got = rec_mode();
    else if (!strcmp(what, "sceneat"))              /* where a scene's key waits: 1 the pattern's end, 0 the next bar, 2 or
                                                     * 4 every so many bars */
        *got = SCENE_AT[scene_at()] - 1;
    else if (!strcmp(what, "solo"))               /* Mix: the tracks soloed (bit t-1) */
        *got = ui.solo;
    else if (!strncmp(what, "mixk", 4) && isnum(what + 4))   /* mixkT: kit T's keys muted at the mixer (bit k-1) */
        *got = mix_keys((hnumpre(what + 4) - 1) & 7);
    else if (!strncmp(what, "mix", 3) && isnum(what + 3))    /* mixT: track T's channel: 0 on, 1 muted, 2 wet only */
        *got = proj.mixm[(hnumpre(what + 3) - 1) & 7];
    else if (!strncmp(what, "epar", 4) && strchr(what, '.')) {   /* eparT.P: the engine's own value of a parameter
                                                     * (with the locks and the shared LFO on a kit) */
        int t = hnumpre(what + 4) - 1, p = param_of(strchr(what, '.') + 1);
        if (t < 0 || t >= NALLTRK || p < 0 || p >= NTP)
            return 0;
        *got = epar[t][p];
    } else if (!strcmp(what, "sendnotes"))            /* Setup's NOTES: MIDI notes out */
        *got = seq.send_notes;
    else if (!strcmp(what, "bigface"))              /* the bold and big faces are the region's (0: missing, S drawn for
                                                     * all three: gfx_loom.c loom_bigface) */
        *got = &FONT_L == &LFONT_L && &FONT_M == &LFONT_M && &FONT_B == &LFONT_B;
    else if (!strcmp(what, "modview"))              /* MOD VIEW shows on this track (Setup's on, the load under its
                                                     * guard, an engine with voices of its own) */
        *got = mod_shows();
    else if (!strcmp(what, "tagdrop"))              /* the header tag's segments lost to width (PSX space echo: 0) */
        *got = (int32_t)tag_drop;
    else if (!strcmp(what, "modcut"))               /* the Filter page's curve: its cutoff's x as last drawn */
        *got = mv_fc;
    else if (!strcmp(what, "modcutdiff")) {         /* the Filter curve's cutoff x as last drawn less where the newest voice's
                                                     * own cutoff puts it (draw_filter's x arithmetic): 0 when it is the
                                                     * voice's, 9999 no voice */
        float c = eng_host_voice_cut(sel_trk());
        *got = c < 0.0f ? 9999 : mv_fc - (10 + (int32_t)(c * (float)(FILT_W - 20) * (1.0f / 127.0f)));
    } else if (!strcmp(what, "envdot"))               /* the Envelope page's dot: its x as last drawn, -1 none */
        *got = mv_dot;
    else if (!strcmp(what, "pictable"))             /* the wavetable picture's table: the one it keyed and drew, -1 none
                                                     * drawn yet (wt_table_of's index, never the stored byte) */
        *got = wt_pic_table;
    else if (!strcmp(what, "picdraws"))             /* how many times its band has been drawn (picreset: from 0) */
        *got = (int32_t)wt_pic_draws;
    else if (!strcmp(what, "maindraws"))            /* how often a page has cleared the main band (mainreset: from 0) */
        *got = (int32_t)main_draws;
    else if (!strcmp(what, "celldraws"))            /* cells the playhead's own path drew (cellreset: from 0) */
        *got = (int32_t)cell_draws;
    else if (!strncmp(what, "barpx", 5) && isnum(what + 5)) {   /* barpxN: on Steps, how many columns of cell N (1..16) the
                                                      * lowest length bar shows in: unlike the row over it, the cell's own */
        const int c = (int)hnum(what + 5) - 1, y = BANDS[0].main_y + ST_Y + (c / 8) * (ST_CH + 4) + ST_CH - 4;
        *got = 0;
        for (int x = ST_X + (c % 8) * ST_CW + 3; c >= 0 && c < 16 && x < ST_X + (c % 8) * ST_CW + ST_CW - 5; x++)   /* (a held frame's corners left out) */
            *got += fb[y * 240 + x] != fb[(y - 1) * 240 + x];
    } else if (!strcmp(what, "cellbad"))              /* cellcheck's frames whose pixels differed from a whole draw */
        *got = (int32_t)cell_bad;
    else if (!strcmp(what, "cellchecks"))           /* the frames cellcheck compared */
        *got = (int32_t)cell_checks;
    else if (!strcmp(what, "bandsmoved"))           /* banded draws a later pass of which saw another signature
                                                     * (movedreset: from 0) */
        *got = (int32_t)gfx_moved;
    else if (!strncmp(what, "arlit", 5) && isnum(what + 5))   /* arlitN: the arp's light on the key showing note N, in
                                                      * steps (0 dark, ARP_LIT_STEPS full), -1 off the keys shown */
        *got = pages_arp_lit(hnumpre(what + 5));
    else if (!strcmp(what, "midi_lit"))             /* the MIDI page's port light as the page draws it, 0..255 */
        *got = (int32_t)midi_lit();
    else if (!strcmp(what, "arlights"))             /* how often the arp's attacks have lit a key (arlreset: from 0) */
        *got = (int32_t)pl_lights;
    else if (!strcmp(what, "pictrack"))             /* the track the picture's cached values are for, -1 none (a reset
                                                     * forgets them: ui_init zeroes ui.frame, and the numbers can meet) */
        *got = wave_frame_trk;
    else if (!strcmp(what, "modticks")) {           /* the knobs with MOD VIEW's tick: a bit each */
        knob_t k[4];
        page_knobs(k);
        *got = 0;
        for (int i = 0; i < 4; i++)
            *got |= (k[i].mod != 0) << i;
    } else if (!strcmp(what, "clock"))                /* Setup's CLOCK: SEQ_CLK_* (0 internal, 1 send, 2 receive) */
        *got = seq.clock;
    else if (!strcmp(what, "bar"))                  /* the bar Steps shows, from 1 */
        *got = ui.in.bar + 1;
    else if (!strcmp(what, "dsound"))               /* (ours) a kit's sound shown, the one its white keys write, from 1
                                                     * (ui.in.dsound) */
        *got = ui.in.dsound + 1;
    else if (!strncmp(what, "plen", 4) && isnum(what + 4)) {   /* plenT: track T's pattern's length in steps */
        int t = hnumpre(what + 4) - 1;
        if (t < 0 || t >= NSEQT)
            return 0;
        *got = tp_len(tpat(t));
    } else if (!strcmp(what, "pat2"))               /* track 2's pattern in the scene playing, from 1 */
        *got = pats.scene[seq.scene % NSCENE].pat[1] + 1;
    else if (!strncmp(what, "spat", 4) && strchr(what, '.')) {   /* spatS.T: scene S's pattern for track T, both
                                                     * from 1 */
        int sc = hnumpre(what + 4) - 1, t = hnumpre(strchr(what, '.') + 1) - 1;
        if (sc < 0 || sc >= NSCENE || t < 0 || t >= NSEQT)
            return 0;
        *got = pats.scene[sc].pat[t] + 1;
    } else if (!strncmp(what, "cue", 3) && isnum(what + 3)) {   /* (ours) cueT: track T's pattern cued for the bar,
                                                     * from 1 (seq.pcue + 1; 0 none) */
        int t = hnumpre(what + 3) - 1;
        if (t < 0 || t >= NSEQT)
            return 0;
        *got = (uint8_t)(seq.pcue[t] + 1u);
    } else if (!strcmp(what, "modpat"))             /* the MOD pattern playing, from 1 (0 none) */
        *got = seq.mod_pat < NPATT ? seq.mod_pat + 1 : 0;
    else if (!strcmp(what, "modpos"))               /* its step, from 1 */
        *got = seq.mod_pos + 1;
    else if (!strcmp(what, "smeter"))                 /* the project's time signature byte as stored (0 4/4) */
        *got = pats.song.meter;
    else if (!strncmp(what, "smod", 4) && isnum(what + 4))   /* smodS: scene S's MOD pattern (0 none) */
        *got = pats.scene_mod[(hnum(what + 4) - 1) & (NSCENE - 1)];
    else if (!strncmp(what, "live", 4) && strchr(what, '.')) {   /* liveT.P: a lock's (or a MOD lane's) value on the
                                                     * parameter now, -1 none */
        int t = hnumpre(what + 4) - 1, p = param_of(strchr(what, '.') + 1);
        if (t < 0 || t >= NALLTRK || p < 0 || p >= NTP)
            return 0;
        *got = engine_live(t, p);
    } else if (!strncmp(what, "drawn", 5) && strchr(what, '.')) {   /* drawnT.P: the byte the pages draw for parameter P
                                                     * of track T now (par_now: a lock's or a mod envelope's included) */
        int t = hnumpre(what + 5) - 1, p = param_of(strchr(what, '.') + 1);
        if (t < 0 || t >= NTRK || p < 0 || p >= NTP)
            return 0;
        *got = par_now(t)[p];
    } else if (!strncmp(what, "mlive.", 6)) {       /* mlive.NAME: a MOD lane's value on a master value now, -1 none */
        int k;
        for (k = 0; k < NMS && !ieq(what + 6, MN[k]); k++)
            ;
        if (k == NMS)
            return 0;
        *got = host_mst_live[k];
    }
    else if (!strcmp(what, "songlen"))            /* the song's slots */
        *got = pats.song.len;
    else if (!strncmp(what, "slotsc", 6))          /* slotscN: song slot N's scene, both from 1 */
        *got = pats.song.slot[(hnumpre(what + 6) - 1) & (NSONG - 1)].scene + 1;
    else if (!strcmp(what, "audioto"))              /* AUDIO TO's choice: 0 FM-1, 1 Bluetooth, 2 computer */
        *got = audio_to();
    else if (!strcmp(what, "audioblk"))             /* who holds the block: 0 free, 1 Bluetooth, 2 USB, 3 switching */
        *got = audio_blk_owner();
    else if (!strcmp(what, "usblends")) {           /* the USB ring's lends since the boot (plat_usb_audio_mem) */
        int n = 0;
        (void)sim_usb_mem(&n);
        *got = n;
    }
#if !FM1B_BT_AUDIO
    else if (!strcmp(what, "btalends"))             /* the Bluetooth stand-in's block lends since the boot */
        *got = (int)sb.lends;
    else if (!strcmp(what, "btascans"))            /* the scans it was asked for since the boot */
        *got = (int)sb.scans;
    else if (!strcmp(what, "bta"))                  /* its state (PLAT_BTA_*: 0 off, 7 streaming, 10 failed) */
        *got = (int)BTA(state)();
#endif
    else if (!strcmp(what, "theme"))              /* the theme (THEME_*) */
        *got = theme_ix();
    else if (!strcmp(what, "listopen"))             /* a SEL list up */
        *got = lst.open;
    else if (!strncmp(what, "listrow.", 8)) {       /* listrow.NAME: the open list's rows of that name, a section's
                                                     * head too ('_' for a space) */
        const char *nm = what + 8;
        *got = 0;
        for (int r = 0; r < lst.n; r++) {
            const char *q = str(lst.row[r].name);
            int i = 0;
            while (q && q[i] && nm[i] && q[i] == (nm[i] == '_' ? ' ' : nm[i]))
                i++;
            *got += q && !q[i] && !nm[i];
        }
    }
    else if (!strcmp(what, "slot_reads"))           /* (local fork) project_exists's reads of the flash so far */
        *got = (int)slot_reads;
    else if (!strcmp(what, "projslot"))              /* projslot: the slot loaded; NPROJ when there is none to write
                                                      * over (another firmware's project there) */
        *got = proj_slot;
    else if (!strcmp(what, "storefmt"))              /* storefmt: the open slot's object 0 as the flash holds it: the
                                                      * container's version, 0 when it is no container */
        *got = (int)store_version(proj_slot);
    else if (!strncmp(what, "kvel", 4)) {          /* kvelT.PAT.S.K: kit sound K's own velocity on that step (0 none) */
        int t, pt, st, k;
        if (sscanf(what + 4, "%d.%d.%d.%d", &t, &pt, &st, &k) != 4)
            return 0;
        *got = step_vel(pats.lane, t - 1, pt - 1, st - 1, k - 1);
    } else if (!strncmp(what, "ktune", 5)) {        /* ktuneT.PAT.S.K: kit sound K's pitch on that step (its own, or the
                                                     * step's), semitones */
        int t, pt, st, k, own;
        if (sscanf(what + 5, "%d.%d.%d.%d", &t, &pt, &st, &k) != 4)
            return 0;
        own = step_tune_own(pats.lane, t - 1, pt - 1, st - 1, k - 1);
        *got = own != LOCK_NONE ? own - TUNE_0 : step_tune(pats.lane, t - 1, pt - 1, st - 1);
    } else if (!strncmp(what, "kcond", 5) || !strncmp(what, "ktrick", 6)) {   /* kcondT.PAT.S.K / ktrickT.PAT.S.K: kit
                                                     * sound K's condition / first trick (its own, or the step's) */
        int t, pt, st, k, tr = what[1] == 't';
        hit_t h;
        if (sscanf(what + (tr ? 6 : 5), "%d.%d.%d.%d", &t, &pt, &st, &k) != 4 || t < 1 || t > NTRK || pt < 1 ||
            pt > NPATT || st < 1 || st > NSTEP || k < 1 || k > NDRUM)
            return 0;
        hit_get(t - 1, pt - 1, st - 1, k - 1, &h);
        *got = tr ? h.comp : h.cond;
    } else if (!strcmp(what, "lanes"))              /* the lanes in use */
        *got = lane_count(pats.lane);
    else if (!strncmp(what, "kmute", 5))           /* kmute (the first kit's) or kmuteK (kit K's, from 1): the scene's
                                                     * kit sounds muted (bit k: sound k + 1) */
        *got = seq.kmute[(what[5] ? hnumpre(what + 5) - 1 : 0) & (NKITM - 1)];
    else if (!strcmp(what, "hitsfree"))             /* (local fork) the kits' hit entries free (no settings) */
        for (int k = *got = 0; k < NHIT; k++)
            *got += hit_plain(&pats.hit[k]);
    else if (!strcmp(what, "undos") || !strcmp(what, "redos"))   /* (local fork) the undo history's stages: to undo,
                                                                  * to redo */
        *got = what[0] == 'u' ? uh_nst - uh_undone : uh_undone;
    else if (!strcmp(what, "songpos"))              /* the song slot playing, from 1 */
        *got = seq.song_pos + 1;
    else if (!strcmp(what, "chloop"))               /* a change looping (SEQ + PLAY on Song): its bars before, 0 none */
        *got = seq.cl_on ? seq.cl_lead : 0;
    else if (!strcmp(what, "rise"))                 /* the riser now: 0 none, 1 rising, 2 its tail */
        *got = seq.rise_kind;
    else if (!strcmp(what, "songcut"))              /* in the cut at a slot's end */
        *got = seq.cut;
    else if (!strcmp(what, "chleft"))               /* (its bar lines to come before it jumps back) */
        *got = seq.cl_left;
    else if (!strcmp(what, "used"))                 /* the scenes that exist: bit s-1 for scene s */
        for (int i = *got = 0; i < NSCENE; i++)
            *got |= (pats.scene[i].used != 0) << i;
    else if (!strcmp(what, "uset"))                 /* the user presets that exist among U1..U31: bit k-1 for Uk */
        for (int i = *got = 0; i < 31; i++)
            *got |= (user_name[i][0] != 0) << i;
    else if (!strcmp(what, "ucount"))               /* how many user presets exist, U1..U64 */
        for (int i = *got = 0; i < NUSER_PRESETS; i++)
            *got += user_name[i][0] != 0;
    else if (!strncmp(what, "held", 4) && isnum(what + 4) && hnumpre(what + 4) >= 1 && hnumpre(what + 4) <= NTRK)
        *got = synth_held_trk(SY, hnumpre(what + 4) - 1);   /* heldT: track T's synth voices held (synth.c) */
    else if (!strncmp(what, "arp", 3) && isnum(what + 3) && hnumpre(what + 3) >= 1 && hnumpre(what + 3) <= NTRK)
        *got = seq.player[hnumpre(what + 3) - 1].nheld;   /* arpT: the notes track T's arp holds (0: none, it stopped) */
    else if (!strncmp(what, "arpkeys", 7) && isnum(what + 7) && hnumpre(what + 7) >= 1 && hnumpre(what + 7) <= NTRK)
        *got = (proj.trk[hnumpre(what + 7) - 1].wv_plays & 8u) != 0;   /* arpkeysT: track T's arp KEYS, 1 chords (ours) */
    else if (!strncmp(what, "arpsteps", 8) && isnum(what + 8) && hnumpre(what + 8) >= 1 && hnumpre(what + 8) <= NTRK)
        *got = arp_steps(hnumpre(what + 8) - 1);   /* arpstepsT: track T's arp STEPS (its hits: parT.rup) */
    else if (!strncmp(what, "group", 5) && isnum(what + 5) && hnumpre(what + 5) >= 1 && hnumpre(what + 5) <= NTRK)
        *got = proj.trk[hnumpre(what + 5) - 1].wv_plays >> 1 & 3;   /* groupT: track T's group, 0 engine's / 1 drums / 2 melodic (ours) */
    else if (!strcmp(what, "voices"))
        *got = eng_voices;
    else if (!strcmp(what, "tails"))                /* the released notes ringing on in the tail pool's slots */
        for (int i = *got = 0; i < TAIL_N; i++)
            *got += synth_host_tail_note(SY, i) >= 0;
    else if (!strcmp(what, "tkmiss"))               /* key presses the tick played but the main loop routed elsewhere */
        *got = (int)tk_miss;
    else if (!strcmp(what, "tkfast"))               /* key presses whose note the tick played at once */
        *got = (int)tk_fast;
    else if (!strcmp(what, "kitsilent"))            /* the kit tracks with no drum unit: bit t-1 for track t */
        *got = eng_kit_silent;
    else if (!strcmp(what, "drumhits"))             /* the kit's hits so far (sequenced and played) */
        *got = (int)host_drum_hits;
    else if (!strcmp(what, "noteons"))              /* the notes played since the run's start (engine.c host_note_ons) */
        *got = (int)host_note_ons;
    else if (!strcmp(what, "guard"))
        *got = eng_voices_max;
    else if (!strcmp(what, "heals"))                /* the faults healed since the run's start (engine.c heal) */
        *got = (int)eng_heals;
    else if (!strcmp(what, "fqtrips"))              /* of them, an integer sink's contribution past its limit */
        *got = (int)eng_fq_trips;
    else if (!strcmp(what, "postheal"))             /* the output's peak since the heal's block, dBFS (host_mix) */
        *got = postheal_db();
    else if (!strcmp(what, "efxclears"))           /* the effects pool's clear steps that have zeroed a slice since
                                                     * "efxclearsreset" (a shed slot's return must not add one: the
                                                     * ladder keeps its run). Not "clears": the screen's own count */
        *got = (int)efx_host_clear_steps;
    else if (!strcmp(what, "shedlines")) {         /* the shed lines the log holds (the first shed's one: the bitmask
                                                     * and the trip's numbers never reach the page) */
        *got = 0;
        for (int i = 0; i < 8; i++) {
            const char *l = plat_ble_log_line(i);
            if (l && !strncmp(l, "shed ", 5)) {
                (*got)++;
                printf("    log: %s\n", l);
            }
        }
    }
    else if (!strcmp(what, "loadsteals"))           /* (local fork) notes that took a sounding voice by the load check */
        *got = (int)synth_load_steals;
    else if (!strcmp(what, "trims"))                /* release tails the guard trimmed (synth_trim_tail) */
        *got = (int)synth_load_trims;
    else if (!strcmp(what, "overrun"))              /* (the margin) the guard's longest run of over-budget blocks since
                                                     * the last read; the read clears it */
        *got = (int)eng_guard_run_max(1);
    else if (!strcmp(what, "model_avg"))            /* the last "meter": the model's mean and peak load, % */
        *got = (int)(meter_avg + 0.5f);
    else if (!strcmp(what, "model_rise10")) {       /* the last "meter"'s mean less the one before it, tenths of a
                                                     * point (rounded): a change's own cost, where the means' bounds
                                                     * would let it drift by their widths together */
        float d = (meter_avg - meter_was) * 10.0f;
        *got = d >= 0.0f ? (int)(d + 0.5f) : -(int)(0.5f - d);
    } else if (!strcmp(what, "model_avg10"))        /* (its mean in tenths: a cost under a point) */
        *got = (int)(meter_avg * 10.0f + 0.5f);
    else if (!strcmp(what, "model_peak"))
        *got = (int)(meter_peak + 0.5f);
    else if (!strcmp(what, "cores"))
        *got = engine_core2_state();
    else if (!strcmp(what, "dirty"))
        *got = ui_dirty();
    else if (!strcmp(what, "quant"))                /* (local fork) the selected track's pattern's record quantise */
        *got = is_seqt(sel_trk()) ? tpat(sel_trk())->quant : -1;
    else if (!strcmp(what, "dirtywarn"))            /* (local fork) the undo guard's count (ui/say.c mark_dirty_at) */
        *got = dirty_warns;
    else if (!strcmp(what, "ask"))
        *got = ui_asking();
    else if (!strcmp(what, "mem"))                  /* the last save's share of a project slot, % */
        *got = project_mem_pct();
    else if (!strcmp(what, "loopf") || !strcmp(what, "loope")) {   /* the steps the track picked loops, 1-based */
        int f, e;
        pat_loop(tpat(sel_trk()), &f, &e);
        *got = what[4] == 'f' ? f + 1 : e;
    } else if (!strcmp(what, "tempo"))
        *got = (int)(seq_tempo(&seq) + 0.5f);
    else if (!strcmp(what, "tempo10"))              /* the project's own tempo, tenths (an external clock's aside) */
        *got = proj.tempo_x10;
    else if (!strcmp(what, "taps"))                 /* Tempo: the taps of the measurement going on */
        *got = tap.taps;
    else if (!strcmp(what, "ext"))                  /* a MIDI clock in leads */
        *got = seq.ext;
    else if (!strcmp(what, "sync"))                 /* Setup's SYNC as the sequencer has it, ms (engine.c eng_sync_q8: auto
                                                     * resolved by the clock's port) */
        *got = seq.sync_q8 / 11290;
    else if (!strcmp(what, "six"))                  /* the sixteenths since the start (a restart: back to 0) */
        *got = (int)seq.step_tick;
    else if (!strncmp(what, "filled", 6) && isnum(what + 6)) {   /* filledT: track T's steps with something on them,
                                                                  * its playing pattern */
        tpat_t *tp = pat_of(hnumpre(what + 6), 0);
        *got = 0;
        for (int i = 0; tp && i < NSTEP; i++)
            *got += !step_empty(pat_st(&pats, tp, i));
    }
    else if (!strcmp(what, "band"))                 /* the band NEW PROJECT (or bandnew) drew last, from 0; -1 none */
        *got = band_last;
    else if (!strcmp(what, "bandpick")) {           /* 1: for every last band (and none), 10,000 seeds never draw it
                                                     * again and reach every other one */
        *got = 1;
        for (int last = -1; last < NPROJ_BANDS; last++) {
            int seen[NPROJ_BANDS] = {0};
            for (uint32_t sd = 0; sd < 10000u; sd++) {
                int b = project_band_pick(sd, last);
                if (b < 0 || b >= NPROJ_BANDS || b == last)
                    *got = 0;
                else
                    seen[b] = 1;
            }
            for (int b = 0; b < NPROJ_BANDS; b++)
                if (b != last && !seen[b])
                    *got = 0;
        }
    } else if (!strcmp(what, "poolfree"))            /* poolfree: the effects' pool's blocks no place holds */
        *got = efx_free_blocks();
    else if (!strcmp(what, "bandat") || !strcmp(what, "bandlen")) {   /* Band's list: the track's place in it, from 1 (0:
                                                     * not in it), and how many it has */
        int len, at = band_at(&len);
        *got = what[4] == 'a' ? at + 1 : len;
    } else if (!strcmp(what, "bandlooks")) {         /* how often Band's screen looked for that place (mainreset: from 0) */
        *got = (int32_t)band_looks;
    } else if (!strcmp(what, "trk"))
        *got = proj.trk_sel + 1;
    else if (!strcmp(what, "modsel"))               /* the MOD page's lane picked, from 1 (0: none shown) */
        *got = mod_lane_now() < 0 ? 0 : ui.mod_lane + 1;
    else if (!strncmp(what, "knobnum", 7) && isnum(what + 7)) {   /* knobnumK: knob K's value as its bar shows it */
        knob_t k[4];
        page_knobs(k);
        *got = k[(hnum(what + 7) - 1) & 3].num;
    } else if (!strncmp(what, "knobtick", 8) && isnum(what + 8)) {   /* knobtickK: MOD VIEW's tick on knob K, 0 none */
        knob_t k[4];
        page_knobs(k);
        *got = k[(hnum(what + 8) - 1) & 3].mod;
    } else if (!strncmp(what, "knoblive", 8) && isnum(what + 8)) {   /* (ours) knobliveK: the dot on knob K's bar (a
                                                     * lock's or a MOD lane's value now, as num), -1 none */
        knob_t k[4];
        page_knobs(k);
        *got = k[(hnum(what + 8) - 1) & 3].live;
    } else if (!strcmp(what, "mvtakes"))            /* (ours) MOD VIEW's takes of the MOD lanes' values (mvreset: from
                                                     * 0): each frame, or four a second over 60 % load */
        *got = (int32_t)mv_takes;
    else if (!strcmp(what, "bar"))                  /* the bar the white keys' steps are on, from 1 (ui.in.bar) */
        *got = ui.in.bar + 1;
    else if (!strcmp(what, "held"))                 /* the white keys held as steps (ui.in.held, a bit each) */
        *got = ui.in.held;
    else if (!strcmp(what, "sel"))                  /* the steps a step editor owns (ui.in.sel, a bit each) */
        *got = ui.in.sel;
    else if (!strcmp(what, "editor"))               /* the editor open on the selection: 0 none, 1 lock, 2 tricks,
                                                     * 3 chord / pool mode (ui.in.ed, ED_*) */
        *got = ui.in.ed;
    else if (!strncmp(what, "name", 4) && what[4])  /* nameT: track T's name, its first letter's code */
        *got = (uint8_t)proj.trk[(hnumpre(what + 4) - 1 + NALLTRK) % NALLTRK].name[0];
    else if (!strcmp(what, "punch_drum"))           /* the punch masks in effect (seq.h PX_* bits) */
        *got = (int)eng_punch_drum;
    else if (!strcmp(what, "punch_mel"))
        *got = (int)eng_punch_mel;
    else if (!strcmp(what, "pump"))                 /* the pump's duck now, tenths of a dB */
        *got = (int)(eng_pump_db * 10.0f + 0.5f);
    else if (!strncmp(what, "mst.", 4)) {           /* mst.NAME: a master value */
        int k;
        for (k = 0; k < NMS && !ieq(what + 4, MN[k]); k++)
            ;
        if (k == NMS)
            return 0;
        *got = proj.master[k];
    }
    else if (!strncmp(what, "emst.", 5)) {          /* emst.NAME: the master's value in the engine now (a MOD lane's
                                                     * or the knob's) */
        int k;
        for (k = 0; k < NMS && !ieq(what + 5, MN[k]); k++)
            ;
        if (k == NMS)
            return 0;
        *got = master_get(MST, k);
    }
    else if (!strcmp(what, "ccouts"))               /* CCs / Program Changes sent (midicc.c) since "ccreset" */
        *got = (int)cc_out_n;
    else if (!strcmp(what, "ccst"))                 /* the last one's status, first and second data byte */
        *got = (int)(cc_out_last >> 16);
    else if (!strcmp(what, "ccd1"))
        *got = (int)(cc_out_last >> 8 & 0xFFu);
    else if (!strcmp(what, "ccd2"))
        *got = (int)(cc_out_last & 0xFFu);
    else if (!strncmp(what, "wvlen", 5) && isnum(what + 5)) {   /* wvlenP: the WEAVE track's pattern P's length */
        int p = hnumpre(what + 5) - 1;
        if (p < 0 || p >= NPATT)
            return 0;
        *got = pats.weave[p].len;
    } else if (!strncmp(what, "wv", 2) && what[2] >= '1' && what[2] <= '9' && strchr(what, '.')) {   /* (local fork)
                                                      * wvT.from / .pat / .rule / .plays: track T's weave */
        int t = hnumpre(what + 2) - 1;
        const char *f = strchr(what, '.') + 1;
        if (t < 0 || t >= NSEQT)
            return 0;
        *got = !strcmp(f, "from") ? proj.trk[t].wv_from : !strcmp(f, "pat") ? proj.trk[t].wv_pat :
               !strcmp(f, "rule") ? proj.trk[t].wv_rule : !strcmp(f, "plays") ? proj.trk[t].wv_plays & 1 : -1;   /* (bit 3: the arp's KEYS) */
    }
    else if (!strncmp(what, "par", 3) && strchr(what, '.')) {   /* parT.P: parameter P of track T */
        int t = hnumpre(what + 3) - 1, p = param_of(strchr(what, '.') + 1);
        if (t < 0 || t >= NALLTRK || p < 0 || p >= NTP)
            return 0;
        *got = proj.trk[t].par[p];
    } else
        return 0;
    return 1;
}

static int expect_val(const char *what, int got, const char *val)   /* (fm1-base's expect's way with a value) */
{
    if (val[0] == '<' || val[0] == '>') {
        int lim = (int)hnumx(val + 1);
        if (val[0] == '<' ? got >= lim : got <= lim) {
            printf("FAIL expect %s %s, got %d\n", what, val, got);
            return 1;
        }
        printf("  ok %s == %d (%s)\n", what, got, val);
        return 0;
    }
    if (got != (int)hnumx(val)) {
        printf("FAIL expect %s == %s, got %d\n", what, val, got);
        return 1;
    }
    printf("  ok %s == %d\n", what, got);
    return 0;
}

/* the shed line the log holds, matched against `want` with '_' for a space (the first shed's: its level, mask and the
 * trip's numbers) -- 0 when the log's eight lines have none */
static const char *c_shedline(const char *want)
{
    int i;
    for (i = 0; i < 8; i++) {
        const char *l = plat_ble_log_line(i);
        int j, bad = 0;
        if (!l || strncmp(l, "shed ", 5))
            continue;
        for (j = 0; !bad && (l[j] || want[j]); j++)
            bad = l[j] != (want[j] == '_' ? ' ' : want[j]);
        if (!bad)
            return l;
    }
    return 0;
}
/* the expects with more words than fm1-base's: 1 = handled (a failure counted in host_fails) */
/* the host's spelling of a place (engine.h's ENGP_*): a track's number, fx1, fx2 or mstr */
static int place_of(const char *s)
{
    if (!strcmp(s, "fx1"))
        return ENGP_FX1;
    if (!strcmp(s, "fx2"))
        return ENGP_FX2;
    if (!strcmp(s, "mstr"))
        return ENGP_MSTR;
    return hnum(s) - 1;
}
/* lzpush SLOT CHUNK [cut|corrupt]: slot SLOT's packed arena (the objects as the store holds them) decoded whole by
 * lz_decompress and in CHUNK-byte pieces by lz_push, and compared; cut drops the last 10 packed bytes, corrupt makes a
 * match in the middle reach before the start. Prints "lzpush ok" or "lzpush refused"; expect lzpush ok|refused */
static const char *lzpush_last = "none";
typedef struct { const uint8_t *p; uint32_t n; } lzp_src_t;
static int lzp_get(void *ctx)
{
    lzp_src_t *s = ctx;
    return s->n ? (s->n--, *s->p++) : -1;
}
static void lzpush_cmd(int slot, uint32_t chunk, const char *mode)
{
    uint8_t *packed = malloc(STREAM_CAP), *obj = malloc(PLAT_STORE_MAX), *a = malloc(RAW_LEN), *b = malloc(RAW_LEN);
    uint32_t plen = 0, have = 0, at, k;
    int bad = 0;
    for (k = 0; k < NSTREAM && !bad; k++) {
        uint32_t skip = k ? 4u : ARENA_HDR;
        int n = plat_store_load(OBJ_PROJ(slot, k + 1), obj, PLAT_STORE_MAX);
        if (n < (int)skip || get32(obj) != CT_ARENA_MARK) {
            bad = 1;
            break;
        }
        if (!k)
            plen = get32(obj + 4);
        if (plen > STREAM_CAP || have + ((uint32_t)n - skip) > STREAM_CAP) {
            bad = 1;
            break;
        }
        memcpy(packed + have, obj + skip, (uint32_t)n - skip);
        have += (uint32_t)n - skip;
        if (have >= plen)
            break;
    }
    if (bad || have < plen) {
        printf("lzpush: slot %d has no whole arena\n", slot + 1);
        exit(2);
    }
    if (!strcmp(mode, "cut"))
        plen -= 10u;
    if (!strcmp(mode, "corrupt")) {                   /* the first match past the middle: distance too far */
        uint32_t w = 0, t = 0, len;
        for (at = 0; at < plen; at = t) {             /* (the tokens as the decoder walks them) */
            uint8_t c = packed[at];
            t = c < 0x80 ? at + 2u + c : at + 3u;
            len = c < 0x80 ? (uint32_t)c + 1u : (c & 0x7Fu) + LZ_MIN;
            if (c >= 0x80 && at >= plen / 2 && at + 3u <= plen) {
                packed[at + 1] = 0xFF;
                packed[at + 2] = 0xFF;
                break;
            }
            w += len;
        }
        if (at >= plen || w >= 0xFFFFu) {
            printf("lzpush: no match to corrupt past the middle\n");
            exit(2);
        }
    }
    {
        lzp_src_t src = {packed, plen};
        lz_src_t s = {lzp_get, &src};
        lz_push_t z;
        int whole = lz_decompress(&s, a, RAW_LEN), pushed = 0, same;
        lz_push_init(&z, b, RAW_LEN);
        for (at = 0; at < plen && !pushed; at += chunk)
            pushed = lz_push(&z, packed + at, plen - at < chunk ? plen - at : chunk);
        pushed = pushed || !lz_push_done(&z);
        same = !whole && !pushed && !memcmp(a, b, RAW_LEN);
        lzpush_last = pushed ? (whole ? "refused" : "disagree") : same ? "ok" : "disagree";
    }
    printf("lzpush %s\n", lzpush_last);
    free(packed);
    free(obj);
    free(a);
    free(b);
}

/* taketest SLOT [CHUNK]: slot SLOT's seven objects from the simulated store, object 0 taken with project_take_obj0
 * and the arena's objects with project_take_arena (each in CHUNK-byte pieces; whole when omitted), then
 * project_take_end: the slot's project in RAM with no slot, the store untouched. Prints "taketest ok" or
 * "taketest refused" */
static void taketest_cmd(int slot, uint32_t chunk)
{
    uint8_t *obj = malloc(PLAT_STORE_MAX);
    int n = plat_store_load(OBJ_PROJ(slot, 0), obj, PLAT_STORE_MAX), bad = n < (int)CT_HEAD, k;
    bad = bad || project_take_obj0(obj, (uint32_t)n);
    for (k = 1; k <= NSTREAM && !bad; k++) {
        uint32_t at;
        n = plat_store_load(OBJ_PROJ(slot, k), obj, PLAT_STORE_MAX);
        if (n <= 0)
            break;
        for (at = 0; at < (uint32_t)n && !bad; at += chunk)
            bad = project_take_arena(obj + at, (uint32_t)n - at < chunk ? (uint32_t)n - at : chunk, k == 1 && !at);
    }
    bad = bad || project_take_end();
    printf("taketest %s\n", bad ? "refused" : "ok");
    free(obj);
}

static int snap_expect(const char *a);           /* (dump.c) */
static int expect_more(const char *what, const char *a, const char *b, const char *c)
{
    if (!strcmp(what, "lzpush")) {                  /* expect lzpush ok|refused: the last lzpush's line */
        int bad = strcmp(lzpush_last, a);
        printf("%s lzpush %s%s%s\n", bad ? "FAIL" : "  ok", lzpush_last, bad ? ", expected " : "", bad ? a : "");
        host_fails += bad != 0;
    } else if (!strcmp(what, "snap")) {                    /* expect snap N: the project now dumps as snap N kept it
                                                           * (dump.c) */
        host_fails += snap_expect(a);
    } else if (!strcmp(what, "song")) {                    /* expect song SIX: the last stretch's place (efx_song,
                                                           * sixteenths), to 1e-3 either way round EFX_SONG */
        double d = (double)efx_song - hflt(a);
        while (d - d == 0.0 && d >= 0.5 * EFX_SONG)      /* (an inf or a NaN place is left as it is: it fails) */
            d -= EFX_SONG;
        while (d - d == 0.0 && d < -0.5 * EFX_SONG)
            d += EFX_SONG;
        int bad = !(d <= 1e-3 && d >= -1e-3);           /* (a NaN place fails too) */
        printf("%s song %.5f (inc %.4g)%s%s\n", bad ? "FAIL" : "  ok", (double)efx_song, (double)efx_song_inc,
               bad ? ", expected " : "", bad ? a : "");
        host_fails += bad;
    } else if (!strcmp(what, "step")) {                    /* expect step T VALUE: the playhead of track T (0-based) */
        host_fails += expect_val(what, eng_step[(hnum(a) - 1) % NSEQT], b);
    } else if (!strcmp(what, "page") || !strcmp(what, "title") || !strcmp(what, "tag")) {
        char tag[80];
        if (!strcmp(what, "tag"))
            page_tag(tag);
        const char *p = !strcmp(what, "tag") ? tag : !strcmp(what, "title") ? str(page_title()) : str(ui_page_name());
        int bad = 0, i;
        for (i = 0; !bad && (p[i] || a[i]); i++)    /* (stops at the first difference: neither read past its end) */
            bad = p[i] != (a[i] == '_' ? ' ' : a[i]);
        printf("%s %s \"%s\"%s%s\n", bad ? "FAIL" : "  ok", what, p, bad ? ", expected " : "", bad ? a : "");
        host_fails += bad;
    } else if (!strcmp(what, "foot")) {            /* expect foot TEXT: the hints at the foot hold it ('_' for a space) */
        char t[96], w[48];
        unsigned i;
        for (i = 0; a[i] && i < sizeof w - 1; i++)
            w[i] = a[i] == '_' ? ' ' : a[i];
        w[i] = 0;
        page_footer(t);
        int bad = !strstr(t, w);
        printf("%s foot \"%s\"%s%s\n", bad ? "FAIL" : "  ok", t, bad ? ", expected " : "", bad ? w : "");
        host_fails += bad;
    } else if (!strcmp(what, "question")) {        /* expect question TEXT: the question asked is it ('_' for a space) */
        char w[48];
        unsigned i;
        for (i = 0; a[i] && i < sizeof w - 1; i++)
            w[i] = a[i] == '_' ? ' ' : a[i];
        w[i] = 0;
        int bad = !ui.ask || strcmp(ui.ask_q, w);
        printf("%s question \"%s\"%s%s\n", bad ? "FAIL" : "  ok", ui.ask ? ui.ask_q : "", bad ? ", expected " : "", bad ? w : "");
        host_fails += bad;
    } else if (!strcmp(what, "enc") || !strcmp(what, "encnot")) {   /* expect enc TEXT: the encoders' line holds it ('_' for
                                                     * a space); encnot: it does not */
        char t[96], w[48];
        unsigned i;
        for (i = 0; a[i] && i < sizeof w - 1; i++)
            w[i] = a[i] == '_' ? ' ' : a[i];
        w[i] = 0;
        enc_line(t);
        int bad = !strstr(t, w) == (what[3] == 0);
        printf("%s %s \"%s\"%s%s\n", bad ? "FAIL" : "  ok", what, t, bad ? ", expected " : "", bad ? w : "");
        host_fails += bad;
    } else if (!strcmp(what, "lockpage")) {        /* expect lockpage NAME ('_' for a space): the lock editor's page (a
                                                     * step held; "-": none) (LOOM f0d4e8d) */
        const char *p = ui.in.edpg ? str(page_name_of(ui.in.edpg - 1, sel_trk())) : "-";
        int bad = 0, i;
        for (i = 0; !bad && (p[i] || a[i]); i++)
            bad = p[i] != (a[i] == '_' ? ' ' : a[i]);
        printf("%s lockpage \"%s\"%s%s\n", bad ? "FAIL" : "  ok", p, bad ? ", expected " : "", bad ? a : "");
        host_fails += bad;
    } else if (!strcmp(what, "listsel")) {         /* expect listsel NAME ('_' for a space): the row picked in the open
                                                     * list (none: nothing) */
        const char *p = lst.open && lst.n && lst.sel < lst.n ? str(lst.row[lst.sel].name) : "";
        int bad = 0, i;
        for (i = 0; !bad && (p[i] || a[i]); i++)
            bad = p[i] != (a[i] == '_' ? ' ' : a[i]);
        printf("%s listsel \"%s\"%s%s\n", bad ? "FAIL" : "  ok", p, bad ? ", expected " : "", bad ? a : "");
        host_fails += bad;
    } else if (!strcmp(what, "msg")) {             /* expect msg TEXT ('_' for a space, both parts): the message the
                                                      * header shows now, never one that has expired */
        char t[68];
        int i, bad = 0;
        snprintf(t, sizeof t, "%s %s", ui.msg[0], ui.msg[1]);
        if (!to_come(ui.msg_until))
            bad = 1;                                /* (the header shows the page again: none of it is visible) */
        for (i = 0; !bad && (t[i] || a[i]); i++)
            bad = t[i] != (a[i] == '_' ? ' ' : a[i]);
        printf("%s msg \"%s\"%s%s\n", bad ? "FAIL" : "  ok", t, bad ? ", expected " : "", bad ? a : "");
        host_fails += bad;
    } else if (!strcmp(what, "envcap")) {           /* (ours) expect envcap TEXT ('_' for a space): the caption an Envelope or
                                                     * Mod Env page drew last */
        int i, bad = 0;
        for (i = 0; !bad && (env_cap[i] || a[i]); i++)
            bad = env_cap[i] != (a[i] == '_' ? ' ' : a[i]);
        printf("%s envcap \"%s\"%s%s\n", bad ? "FAIL" : "  ok", env_cap, bad ? ", expected " : "", bad ? a : "");
        host_fails += bad;
    } else if (!strcmp(what, "head")) {             /* expect head NAME|NOTES: the Steps page's line above the grid,
                                                     * as it is drawn (a space as '_'; NAME `*` is any - a kit's
                                                     * name is the project's) */
        char nm[NAME_LEN + 2], t[48], want[80], got[96];
        const char *wp = want;
        int bad = 0, i;
        if (sscanf(plat_host_line, "%*s %*s %79s", want) != 1) {
            printf("FAIL expect head: NAME|NOTES\n");
            host_fails++;
            return 1;
        }
        steps_head(sel_trk(), nm, t);
        if (want[0] == '*' && want[1] == '|') {      /* (the name is any) */
            snprintf(got, sizeof got, "|%s", t);
            wp = want + 1;
        } else
            snprintf(got, sizeof got, "%s|%s", nm, t);
        for (i = 0; !bad && (got[i] || wp[i]); i++)
            bad = got[i] != (wp[i] == '_' ? ' ' : wp[i]);
        printf("%s head \"%s\"%s%s\n", bad ? "FAIL" : "  ok", got, bad ? ", expected " : "", bad ? want : "");
        host_fails += bad;
    } else if (!strcmp(what, "buttons")) {          /* expect buttons 14: the panel buttons in B_FX..B_OCTUP order:
                                                      * '#' lit, 'Q' quarter (plat_lights_qtr), '+' mid, '-' dim, '.' off */
        char got[NB + 1];
        int i, bad = 0;
        for (i = 0; i < NB; i++)
            got[i] = btn_lvl(i);
        got[NB] = 0;
        if ((int)strlen(a) != NB) {
            printf("FAIL expect buttons: %d characters ('#' lit, 'Q' quarter, '+' mid, '-' dim, '.' off)\n", (int)NB);
            bad = 1;
        } else if (strcmp(got, a)) {
            printf("FAIL expect buttons: got %s, expected %s\n", got, a);
            bad = 1;
        } else
            printf("  ok buttons: %s\n", got);
        host_fails += bad;
    } else if (!strcmp(what, "keys")) {             /* expect keys WHITE BLACK: the lit keys as "leds" prints them: 16
                                                      * white then 11 black, '#' lit, '+' mid (plat_lights_mid: the
                                                      * conductor's other octaves), '-' dim (the glow), '.' off (`leds`
                                                      * merges mid and dim as '+') */
        char wb[17], bk[12];
        int i;
        for (i = 0; i < 16; i++)
            wb[i] = key_lvl(HOST_WHITE_K[i]);
        wb[16] = 0;
        for (i = 0; i < 11; i++)
            bk[i] = key_lvl(HOST_BLACK_K[i]);
        bk[11] = 0;
        if (strlen(a) != 16 || strlen(b) != 11) {
            printf("FAIL expect keys: 16 characters then 11 ('#' lit, '+' mid, '-' dim, '.' off)\n");
            host_fails++;
        } else if (strcmp(wb, a) || strcmp(bk, b)) {
            printf("FAIL expect keys: white %s black %s, expected white %s black %s\n", wb, bk, a, b);
            host_fails++;
        } else
            printf("  ok keys: white %s black %s\n", wb, bk);
    } else if (!strcmp(what, "comp")) {             /* expect comp T S VALUE: step S's component on the playing pattern */
        tpat_t *tp = pat_of(hnum(a), 0);
        int s = hnum(b) - 1;
        if (!tp || s < 0 || s >= NSTEP) {
            printf("FAIL expect comp: no track %s step %s\n", a, b);
            host_fails++;
            return 1;
        }
        printf("  comp %s step %s: %d/%d and %d/%d\n", a, b, pat_st(&pats, tp, s)->comp, pat_st(&pats, tp, s)->cval, pat_st(&pats, tp, s)->comp2,
               pat_st(&pats, tp, s)->cval2);
        host_fails += expect_val(what, SC_OF(pat_st(&pats, tp, s)->comp), c);
    } else if (!strcmp(what, "tchance")) {          /* expect tchance T S VALUE: step S's first trick's own chance (its COND_*, 0 always) */
        tpat_t *tp = pat_of(hnum(a), 0);
        int s = hnum(b) - 1;
        if (!tp || s < 0 || s >= NSTEP) {
            printf("FAIL expect tchance: no track %s step %s\n", a, b);
            host_fails++;
            return 1;
        }
        {
            const unsigned tc = TC_OF(pat_st(&pats, tp, s)->comp);
            host_fails += expect_val(what, tc ? pats.tcond[tc - 1] : 0, c);
        }
    } else if (!strcmp(what, "slen")) {             /* expect slen T S VALUE: step S's length code on the playing pattern (0 = the pattern's) */
        tpat_t *tp = pat_of(hnum(a), 0);
        int s = hnum(b) - 1;
        if (!tp || s < 0 || s >= NSTEP) {
            printf("FAIL expect slen: no track %s step %s\n", a, b);
            host_fails++;
            return 1;
        }
        host_fails += expect_val(what, pat_st(&pats, tp, s)->len, c);
    } else if (!strcmp(what, "smask")) {            /* expect smask T S BITS: a kit step's sounds (bit k: sound k + 1) */
        tpat_t *tp = pat_of(hnum(a), 0);
        int s = hnum(b) - 1;
        if (!tp || s < 0 || s >= NSTEP) {
            printf("FAIL expect smask: no track %s step %s\n", a, b);
            host_fails++;
            return 1;
        }
        host_fails += expect_val(what, (int)kit_mask(pat_st(&pats, tp, s)), c);
    } else if (!strcmp(what, "rot")) {              /* expect rot N: ROTATE's count, as Feel shows it */
        knob_t k[4];
        const uint8_t keep = ui.page;
        ui.page = P_BAR;
        page_knobs(k);
        ui.page = keep;
        host_fails += expect_val(what, hnum(k[2].val[0] == '+' ? k[2].val + 1 : k[2].val), a);
    } else if (!strcmp(what, "dlen")) {             /* expect dlen T SOUND N: sound's own length on track T's playing
                                                      * pattern (pattern.h LANE_DLEN), 0 PAT */
        const tpat_t *tp = pat_of(hnum(a), 0);
        host_fails += expect_val(what, tp ? drum_len(pats.lane, hnum(a) - 1, (int)(tp - pats.pat[hnum(a) - 1]), hnum(b) - 1)
                                          : -1, c);
    } else if (!strcmp(what, "pdir")) {             /* expect pdir T PAT N: pattern PAT's play direction (pattern.h
                                                      * DIR_*: 0 forward, 1 reverse, 2 pingpong, 3 random) */
        const tpat_t *tp = hnum(a) >= 1 && hnum(a) <= NTRK && hnum(b) >= 1 && hnum(b) <= NPATT
                         ? &pats.pat[hnum(a) - 1][hnum(b) - 1] : NULL;
        host_fails += expect_val(what, tp ? (int)TP_DIR(tp) : -1, c);
    } else if (!strcmp(what, "euc")) {              /* expect euc T PAT E FIELD VALUE: Euclid's entry E (from 1), FIELD 0
                                                      * pulses, 1 length, 2 offset, 3 velocity, 4 the note; none: 0 */
        char t[16] = {0}, pt[16] = {0}, e[16] = {0}, f[16] = {0}, want[16] = {0};
        if (sscanf(plat_host_line, "%*s %*s %15s %15s %15s %15s %15s", t, pt, e, f, want) != 5) {
            printf("FAIL expect euc: T PAT E FIELD VALUE\n");
            host_fails++;
            return 1;
        }
        const int fi = hnum(f);
        const int v = lane_val(pats.lane, NLANE, hnum(t) - 1, hnum(pt) - 1, LANE_EUC,
                               fi == 4 ? EU_NOTE : EU_AT(hnum(e) - 1) + fi);
        const int got = v == LOCK_NONE ? 0 : v, wv = hnum(want);
        host_fails += got != wv;
        printf("%s euc %s %s %s %s: %d (want %d)\n", got == wv ? "  ok" : "FAIL", t, pt, e, f, got, wv);
    } else if (!strcmp(what, "nsteps")) {           /* expect nsteps T N: the steps with notes on track T's playing pattern */
        tpat_t *tp = pat_of(hnum(a), 0);
        int n = 0;
        for (int i = 0; tp && i < NSTEP; i++)
            n += !step_empty(pat_st(&pats, tp, i));
        host_fails += expect_val(what, n, b);
    } else if (!strcmp(what, "snudge")) {          /* expect snudge T S TICKS: step S's nudge on the playing pattern */
        tpat_t *tp = pat_of(hnum(a), 0);
        int s = hnum(b) - 1;
        if (!tp || s < 0 || s >= NSTEP) {
            printf("FAIL expect snudge: no track %s step %s\n", a, b);
            host_fails++;
            return 1;
        }
        host_fails += expect_val(what, pat_st(&pats, tp, s)->nudge, c);
    } else if (!strcmp(what, "scenecond")) {        /* expect scenecond S SCALE DEG: scene S's stored conductor scale and degree */
        const scene_t *sc = &pats.scene[(hnum(a) - 1) & (NSCENE - 1)];
        host_fails += expect_val("scenecond scale", sc->brain_scale, b);
        host_fails += expect_val("scenecond degree", (int8_t)sc->brain_deg, c);
    } else if (!strcmp(what, "patquant")) {         /* expect patquant T PAT VALUE: track T's pattern PAT's record quantise */
        tpat_t *tp = pat_of(hnum(a), hnum(b));
        if (!tp) {
            printf("FAIL expect patquant: no track %s pattern %s\n", a, b);
            host_fails++;
            return 1;
        }
        host_fails += expect_val(what, tp->quant, c);
    } else if (!strcmp(what, "patscale")) {         /* expect patscale T PAT VALUE: track T's pattern PAT's step scale (TS_*) */
        tpat_t *tp = pat_of(hnum(a), hnum(b));
        if (!tp) {
            printf("FAIL expect patscale: no track %s pattern %s\n", a, b);
            host_fails++;
            return 1;
        }
        host_fails += expect_val(what, TP_SC(tp), c);
    } else if (!strcmp(what, "cval")) {             /* expect cval T S VALUE: step S's first component's value */
        tpat_t *tp = pat_of(hnum(a), 0);
        int s = hnum(b) - 1;
        if (!tp || s < 0 || s >= NSTEP) {
            printf("FAIL expect cval: no track %s step %s\n", a, b);
            host_fails++;
            return 1;
        }
        host_fails += expect_val(what, pat_st(&pats, tp, s)->cval, c);
    } else if (!strcmp(what, "note")) {             /* expect note T PAT S VALUE: five words */
        char t[16], pt[16], st[16], v[16];
        tpat_t *tp;
        int s, got;
        if (sscanf(plat_host_line, "%*s %*s %15s %15s %15s %15s", t, pt, st, v) != 4) {
            printf("FAIL expect note: T PAT S VALUE\n");
            host_fails++;
            return 1;
        }
        tp = pat_of(hnum(t), hnum(pt));
        s = hnum(st) - 1;
        got = !tp || s < 0 || s >= NSTEP ? -1 : host_kit(hnum(t) - 1) ? kit_first(pat_st(&pats, tp, s)) : pat_st(&pats, tp, s)->note[0];
        if (got != hnum(v)) {
            printf("FAIL expect note %s %s %s == %s, got %d\n", t, pt, st, v, got);
            host_fails++;
        } else
            printf("  ok note %s %s %s == %d\n", t, pt, st, got);
    } else if (!strcmp(what, "noteat") || !strcmp(what, "stepvel")) {   /* expect noteat T PAT S I VALUE: the step's
                                                     * I-th note (1-4); expect stepvel T PAT S VALUE: its velocity */
        char t[16], pt[16], st[16], i[16], v[16];
        tpat_t *tp;
        int s, k, got, at = !strcmp(what, "noteat");
        if (sscanf(plat_host_line, at ? "%*s %*s %15s %15s %15s %15s %15s" : "%*s %*s %15s %15s %15s %15s",
                   t, pt, st, at ? i : v, v) != 4 + at) {
            printf(at ? "FAIL expect noteat: T PAT S I VALUE\n" : "FAIL expect stepvel: T PAT S VALUE\n");
            host_fails++;
            return 1;
        }
        tp = pat_of(hnum(t), hnum(pt));
        s = hnum(st) - 1;
        k = at ? hnum(i) - 1 : 0;
        got = !tp || s < 0 || s >= NSTEP || k < 0 || k >= SN ? -1 : at ? pat_st(&pats, tp, s)->note[k] : pat_st(&pats, tp, s)->vel;
        if (got != hnum(v)) {
            printf("FAIL expect %s %s %s %s%s%s == %s, got %d\n", what, t, pt, st, at ? " " : "", at ? i : "", v, got);
            host_fails++;
        } else
            printf("  ok %s %s %s %s%s%s == %d\n", what, t, pt, st, at ? " " : "", at ? i : "", got);
    } else if (!strcmp(what, "pagezero")) {        /* expect pagezero PAGE V: page PAGE (1..80) is all zero (1) or not (0) */
        int g = hnum(a) - 1, z = 1;
        for (unsigned i = 0; g >= 0 && g < NPAGE && i < sizeof pats.page[g]; i++)
            z &= !((const uint8_t *)&pats.page[g])[i];
        host_fails += expect_val("page zero", g >= 0 && g < NPAGE ? z : -1, b);
    } else if (!strcmp(what, "pagesfree")) {       /* expect pagesfree N: the step pages no pattern holds */
        host_fails += expect_val("pages free", pat_pages_free(&pats), a);
    } else if (!strcmp(what, "pool")) {            /* expect pool T PAT MASK: a random pattern's pitch-class pool */
        char t[16], pt[16], v[16];
        int got;
        if (sscanf(plat_host_line, "%*s %*s %15s %15s %15s", t, pt, v) != 3) {
            printf("FAIL expect pool: T PAT MASK\n");
            host_fails++;
            return 1;
        }
        got = lane_pool_get(pats.lane, hnum(t) - 1, hnum(pt) - 1);
        if (got != (int)hnumx(v)) {
            printf("FAIL expect pool %s %s == %s, got 0x%03x\n", t, pt, v, got);
            host_fails++;
        } else
            printf("  ok pool %s %s == 0x%03x\n", t, pt, got);
    } else if (!strcmp(what, "ledkey")) {          /* expect ledkey K LEVEL: key K 0..26, 0 off, 1 dim/mid, 2 full */
        int key = hnum(a), want = hnum(b), got;
        if (key < 0 || key > 26) {
            printf("FAIL expect ledkey %s %s: key 0..26\n", a, b);
            host_fails++;
            return 1;
        }
        got = (lit_keys >> key & 1u) ? 2 : ((dim_keys | mid_keys) >> key & 1u) ? 1 : 0;
        printf("%s ledkey %d == %d, got %d\n", got == want ? "  ok" : "FAIL", key, want, got);
        host_fails += got != want;
    } else if (!strcmp(what, "playleds")) {        /* screen window vs key LEDs: active keys full, others not */
        const int base = KEY_BASE + ui.oct * 12;
        int bad = 0;
        if (!proj.lights || ui.page < P_PLAYERS || ui.page > P_PLAYERS3 || sel_trk() >= NTRK || is_drum(sel_trk())) {
            printf("FAIL playleds: Players, a melodic track and Lights on\n");
            host_fails++;
            return 1;
        }
        for (int i = 0; i < 27; i++) {
            const int n = base + i, full = lit_keys >> i & 1u;
            const int on = n >= 0 && n < 128 && (drawn.pl.on[n >> 5] >> (n & 31) & 1u);
            bad += on != full;
        }
        printf("%s playleds\n", bad ? "FAIL" : "  ok");
        host_fails += bad != 0;
    } else if (!strcmp(what, "playhi")) {          /* bright keyboard keys match the held pitches in this window */
        const int base = KEY_BASE + ui.oct * 12;
        uint32_t want = 0;
        for (int i = 0; i < 27; i++) {
            const int n = base + i;
            if (n >= 0 && n < 128 && (drawn.pl.on[n >> 5] >> (n & 31) & 1u))
                want |= 1u << i;
        }
        printf("%s playhi\n", play_hi == want ? "  ok" : "FAIL");
        host_fails += play_hi != want;
    } else if (!strcmp(what, "label")) {           /* expect label NAME SHOWN: a knob's name as the screen has it
                                                     * ('_' for a space in both) */
        char in[LABEL_MAX], nm[LABEL_MAX];
        snprintf(in, sizeof in, "%s", a);
        for (char *c = in; *c; c++)
            *c = *c == '_' ? ' ' : *c;
        label(in, nm);
        for (char *c = nm; *c; c++)
            *c = *c == ' ' ? '_' : *c;
        printf("%s label %s: %s\n", strcmp(nm, b) ? "FAIL" : "  ok", a, nm);
        host_fails += strcmp(nm, b) != 0;
    } else if (!strcmp(what, "playline")) {        /* expect playline TEXT: the formatted Players line */
        const char *want = strstr(plat_host_line, "playline");
        size_t n;
        int same;
        want = want ? want + 8 : "";
        while (*want == ' ')
            want++;
        n = strcspn(want, "\r\n");
        same = strlen(play_line) == n && !memcmp(want, play_line, n);
        if (text_w(LARGE ? &FONT_XS : &FONT_S, play_line) > 216) {
            printf("FAIL playline \"%s\": wider than 216\n", play_line);
            host_fails++;
            return 1;
        }
        printf("%s playline \"%s\"\n", same ? "  ok" : "FAIL", play_line);
        host_fails += !same;
    } else if (!strcmp(what, "playnotes")) {       /* expect playnotes N1 N2 ..: this frame's Players pitch mask */
        uint32_t want[4] = {0}, got[4];
        char *q = strstr(plat_host_line, "playnotes") + 9;
        int v, used, same;
        while (sscanf(q, "%d%n", &v, &used) == 1 && v >= 0 && v < 128)
            want[v >> 5] |= 1u << (v & 31), q += used;
        memcpy(got, drawn.pl.on, sizeof got);
        same = !memcmp(want, got, sizeof got);
        printf("%s playnotes:", same ? "  ok" : "FAIL");
        for (int n = 0; n < 128; n++)
            if (got[n >> 5] >> (n & 31) & 1u)
                printf(" %d", n);
        printf("\n");
        host_fails += !same;
    } else if (!strcmp(what, "heldnotes")) {       /* expect heldnotes T N1 N2 ..: track T's gated voice / sent mask */
        uint32_t want[4] = {0}, got[4] = {0};
        char *q = strstr(plat_host_line, "heldnotes") + 9;
        int t = hnum(a), v, used, same;
        while (*q == ' ')
            q++;
        while (*q && *q != ' ')
            q++;
        while (sscanf(q, "%d%n", &v, &used) == 1 && v >= 0 && v < 128)
            want[v >> 5] |= 1u << (v & 31), q += used;
        if (t < 1 || t > NTRK) {
            printf("FAIL heldnotes %d: track 1..8\n", t);
            host_fails++;
            return 1;
        }
        engine_trk_held(t - 1, got);
        same = !memcmp(want, got, sizeof got);
        printf("%s heldnotes %d:", same ? "  ok" : "FAIL", t);
        for (int n = 0; n < 128; n++)
            if (got[n >> 5] >> (n & 31) & 1u)
                printf(" %d", n);
        printf("\n");
        host_fails += !same;
    } else if (!strcmp(what, "chordon")) {         /* expect chordon N1 N2 ..: the selected track sends exactly these notes */
        const int trk = sel_trk();
        uint32_t want[4] = {0}, got[4] = {0};
        char *q = strstr(plat_host_line, "chordon") + 7;
        int v, used;
        while (sscanf(q, "%d%n", &v, &used) == 1 && v >= 0 && v < 128)
            want[v >> 5] |= 1u << (v & 31), q += used;
        for (int w = 0; trk < NTRK && w < 4; w++)
            got[w] = seq.player[trk].sent[w];
        int same = !memcmp(want, got, sizeof got);
        printf("%s chordon:", same ? "  ok" : "FAIL");
        for (int n = 0; n < 128; n++)
            if (got[n >> 5] >> (n & 31) & 1u)
                printf(" %d", n);
        printf("\n");
        host_fails += !same;
    } else if (!strcmp(what, "lane")) {           /* expect lane T PAT PARAM N: the steps a lock / motion lane holds */
        char t[16] = {0}, pt[16] = {0}, pn[24] = {0}, nv[16] = {0};
        int ln, got = 0;
        sscanf(plat_host_line, "%*s %*s %15s %15s %23s %15s", t, pt, pn, nv);
        for (int q = 0; q < NQUART; q++)            /* (every page's lane) */
            if ((ln = lane_find(pats.lane, hnum(t) - 1, hnum(pt) - 1, param_of(pn), q * PAGE_STEPS)) >= 0)
                for (int i = 0; i < PAGE_STEPS; i++)
                    got += pats.lane[ln].val[i] != LOCK_NONE;
        if ((hnum(nv) == 0) != (got == 0) || (hnum(nv) > 0 && got < hnum(nv))) {
            printf("FAIL expect lane %s %s %s >= %s, got %d\n", t, pt, pn, nv, got);
            host_fails++;
        } else
            printf("  ok lane %s %s %s: %d steps\n", t, pt, pn, got);
    } else if (!strcmp(what, "slot")) {            /* expect slot PLACE WHICH V: a place's memory, 1 held and 0 refused
                                                     * (engine.h eng_slot_has: the page's NO MEMORY; PLACE a track's
                                                     * number, fx1, fx2 or mstr; WHICH 1 Insert 1, 2 Insert 2). An
                                                     * operand no place or no insert is fails the run (a bad PLACE
                                                     * reads as -1; a WHICH that is no number ends the run in hnum) */
        char pl[16] = {0}, wh[16] = {0}, v[16] = {0};
        int got, p = 0, w = 0;
        if (sscanf(plat_host_line, "%*s %*s %15s %15s %15s", pl, wh, v) != 3) {
            printf("FAIL expect slot: PLACE WHICH VALUE\n");
            host_fails++;
            return 1;
        }
        p = place_of(pl);
        w = hnum(wh);
        if (p < 0 || p > ENGP_MSTR || w < 1 || w > 2) {
            printf("FAIL expect slot: no place \"%s\" or insert \"%s\" (a track 1..%d, fx1, fx2, mstr; 1 or 2)\n",
                   pl, wh, NTRK);
            host_fails++;
            return 1;
        }
        got = eng_slot_has(p, w - 1);
        if (got != hnum(v)) {
            printf("FAIL expect slot %s %s == %s, got %d\n", pl, wh, v, got);
            host_fails++;
        } else
            printf("  ok slot %s %s: %d\n", pl, wh, got);
    } else if (!strcmp(what, "slotmode")) {        /* expect slotmode PLACE WHICH V: the mode a place's slot is told
                                                     * (the reverb's type; a phaser's style + 3 x SYNC, 0 the allpass
                                                     * phaser: efx.h efx_ph_style). PLACE and WHICH as `expect slot`'s */
        char pl[16] = {0}, wh[16] = {0}, v[16] = {0};
        int got, p, w;
        if (sscanf(plat_host_line, "%*s %*s %15s %15s %15s", pl, wh, v) != 3) {
            printf("FAIL expect slotmode: PLACE WHICH VALUE\n");
            host_fails++;
            return 1;
        }
        p = place_of(pl);
        w = hnum(wh);
        got = p >= 0 && p <= ENGP_MSTR && w >= 1 && w <= 2 ? eng_host_slot_mode(p, w - 1) : -1;
        if (got < 0 || got != hnum(v)) {
            printf("FAIL expect slotmode %s %s == %s, got %d\n", pl, wh, v, got);
            host_fails++;
        } else
            printf("  ok slotmode %s %s: %d\n", pl, wh, got);
    } else if (!strcmp(what, "lock")) {            /* expect lock T PAT S PARAM V: a lane's value on a step (V, >V, <V) */
        char t[16] = {0}, pt[16] = {0}, st[16] = {0}, pn[24] = {0}, v[16] = {0};
        int ln, got;
        sscanf(plat_host_line, "%*s %*s %15s %15s %15s %23s %15s", t, pt, st, pn, v);
        ln = hnum(st) >= 1 && hnum(st) <= PAT_STEPS ? lane_find(pats.lane, hnum(t) - 1, hnum(pt) - 1, param_of(pn),
                                                                  hnum(st) - 1) : -1;
        got = ln >= 0 ? pats.lane[ln].val[LV(hnum(st) - 1)] : -1;
        if (v[0] == '<' || v[0] == '>') {
            char lb[72];
            snprintf(lb, sizeof lb, "lock %s %s %s %s", t, pt, st, pn);
            host_fails += expect_val(lb, got, v);
        } else if (got != hnum(v)) {
            printf("FAIL expect lock %s %s %s %s = %s, got %d\n", t, pt, st, pn, v, got);
            host_fails++;
        } else
            printf("  ok lock %s %s %s %s: %d\n", t, pt, st, pn, got);
    } else if (!strcmp(what, "shed")) {            /* expect shed LEVEL MASK [TRIPS]: the overload guard's ladder --
                                                     * the level (engine.h eng_slot_shed), the tracks whose inserts it
                                                     * holds dry (bit t: track t + 1) and, if given, the trips since
                                                     * boot (the Debug page's SHED, TRIPS and LOAD read the same
                                                     * state) */
        if (!a || !b) {
            printf("FAIL expect shed: LEVEL MASK [TRIPS]\n");
            host_fails++;
            return 1;
        }
        host_fails += expect_val("shed", (int)eng_slot_shed, a);
        host_fails += expect_val("shed mask", (int)eng_slot_shed_mask(), b);
        if (c && *c && c[0] != '#')               /* (a trailing comment on the line is not a word of it; ">1" and
                                                   * "0x2" are expect_val's own forms and are) */
            host_fails += expect_val("shed trips", (int)eng_slot_shed_count, c);
    } else if (!strcmp(what, "shedline")) {         /* expect shedline TEXT ('_' for a space): the shed line the log
                                                     * holds, whole -- its level, mask and last trip's numbers are the
                                                     * event's own, taken at the trip, not the state a frame later */
        const char *want = a ? a : "", *got = c_shedline(want);
        printf("%s shedline \"%s\"%s%s\n", got ? "  ok" : "FAIL", got ? got : "", got ? "" : ", expected ",
               got ? "" : want);
        host_fails += !got;
    } else if (!strcmp(what, "knobtext")) {         /* expect knobtext N TEXT: the value the Nth encoder shows on the
                                                     * page drawn now ('_' for a space; N 1..4) */
        char kt[16] = {0}, kv[32] = {0};
        knob_t k[4];
        int i, bad = 0;
        if (sscanf(plat_host_line, "%*s %*s %15s %31s", kt, kv) != 2 || hnum(kt) < 1 || hnum(kt) > 4) {
            printf("FAIL expect knobtext: N TEXT\n");
            host_fails++;
            return 1;
        }
        page_knobs(k);
        for (i = 0; !bad && (k[hnum(kt) - 1].val[i] || kv[i]); i++)
            bad = k[hnum(kt) - 1].val[i] != (kv[i] == '_' ? ' ' : kv[i]);
        printf("%s knobtext %s \"%s\"%s%s\n", bad ? "FAIL" : "  ok", kt, k[hnum(kt) - 1].val,
               bad ? ", expected " : "", bad ? kv : "");
        host_fails += bad;
    } else if (!strcmp(what, "knobname")) {         /* expect knobname N NAME: the name over the Nth encoder on the page
                                                     * drawn now ('_' for a space; N 1..4) */
        char kt[16] = {0}, kv[32] = {0};
        knob_t k[4];
        int i, bad = 0;
        if (sscanf(plat_host_line, "%*s %*s %15s %31s", kt, kv) != 2 || hnum(kt) < 1 || hnum(kt) > 4) {
            printf("FAIL expect knobname: N NAME\n");
            host_fails++;
            return 1;
        }
        page_knobs(k);
        const char *got = k[hnum(kt) - 1].name ? str(k[hnum(kt) - 1].name) : "";
        for (i = 0; !bad && (got[i] || kv[i]); i++)
            bad = got[i] != (kv[i] == '_' ? ' ' : kv[i]);
        printf("%s knobname %s \"%s\"%s%s\n", bad ? "FAIL" : "  ok", kt, got, bad ? ", expected " : "", bad ? kv : "");
        host_fails += bad;
    } else if (!strcmp(what, "bandrow") || !strcmp(what, "bandsees")) {   /* expect bandrow K NAME|ENGINE ('_' for a
                                                     * space): the K-th of Band's list (a kit track's: no engine, "-");
                                                     * bandsees K: of the seven rows its screen shows ("-": empty) */
        char kt[16] = {0}, want[48] = {0}, nm[24], got[48];
        int i, bad = 0;
        if (sscanf(plat_host_line, "%*s %*s %15s %47s", kt, want) != 2) {
            printf("FAIL expect bandrow: K NAME|ENGINE\n");
            host_fails++;
            return 1;
        }
        if (what[4] == 's') {
            int16_t row[BAND_ROWS] = {0};
            int len, at = band_at(&len);
            if (len)
                band_rows(row, at, len);
            i = len && hnum(kt) >= 1 && hnum(kt) <= BAND_ROWS ? row[hnum(kt) - 1] : -1;
        } else
            i = band_nth(hnum(kt) - 1);
        if (i < 0)
            snprintf(got, sizeof got, what[4] == 's' ? "-" : "none");
        else if (is_drum(band_trk())) {
            kit_label(i, nm);
            snprintf(got, sizeof got, "%s|-", nm);
        } else
            snprintf(got, sizeof got, "%s|%s", preset_name(i, nm), str(band_eng_name(i)));
        for (i = 0; !bad && (got[i] || want[i]); i++)
            bad = got[i] != (want[i] == '_' ? ' ' : want[i]);
        printf("%s %s %s \"%s\"%s%s\n", bad ? "FAIL" : "  ok", what, kt, got, bad ? ", expected " : "", bad ? want : "");
        host_fails += bad;
    } else if (!strcmp(what, "knobval")) {          /* expect knobval N VALUE: what the Nth encoder shows on the page drawn
                                                     * now ('_' for a space; N 1..4) */
        char kt[16] = {0}, kv[32] = {0};
        knob_t k[4];
        int i, bad = 0;
        if (sscanf(plat_host_line, "%*s %*s %15s %31s", kt, kv) != 2 || hnum(kt) < 1 || hnum(kt) > 4) {
            printf("FAIL expect knobval: N VALUE\n");
            host_fails++;
            return 1;
        }
        memset(k, 0, sizeof k);
        page_knobs(k);
        const char *got = k[hnum(kt) - 1].val;
        for (i = 0; !bad && (got[i] || kv[i]); i++)
            bad = got[i] != (kv[i] == '_' ? ' ' : kv[i]);
        printf("%s knobval %s \"%s\"%s%s\n", bad ? "FAIL" : "  ok", kt, got, bad ? ", expected " : "", bad ? kv : "");
        host_fails += bad;
    } else if (!strcmp(what, "slotwhy")) {          /* expect slotwhy TEXT ('_' for a space; `-`: none): the slot page's
                                                     * reason line, "not playing: ...", as draw_slot_pg writes it */
        char want[40] = {0};
        const text_t wo = slot_page(ui.page) ? slot_why(ui.page) : 0;
        const char *w = wo ? str(wo) : 0;
        int bad = 0, i;
        sscanf(plat_host_line, "%*s %*s %39s", want);
        if (!w)
            w = "-";
        for (i = 0; !bad && (w[i] || want[i]); i++)
            bad = w[i] != (want[i] == '_' ? ' ' : want[i]);
        printf("%s slotwhy \"%s\"%s%s\n", bad ? "FAIL" : "  ok", w, bad ? ", expected " : "", bad ? want : "");
        host_fails += bad;
    } else if (!strcmp(what, "hint")) {             /* expect hint TEXT ('_' for a space): the footer's hint line as page_footer
                                                     * builds it now ('|' between its parts) */
        char ht[96] = {0}, want[96] = {0};
        int bad = 0, i;
        sscanf(plat_host_line, "%*s %*s %95s", want);
        page_footer(ht);
        for (i = 0; !bad && (ht[i] || want[i]); i++)
            bad = ht[i] != (want[i] == '_' ? ' ' : want[i]);
        printf("%s hint \"%s\"%s%s\n", bad ? "FAIL" : "  ok", ht, bad ? ", expected " : "", bad ? want : "");
        host_fails += bad;
    } else if (!strcmp(what, "modval")) {          /* expect modval PAT TARGET PARAM S V: a MOD lane's value on a step
                                                     * (-1: no lane; 255 none) */
        char pt[16] = {0}, tw[16] = {0}, pn[24] = {0}, st[16] = {0}, v[16] = {0};
        int tg, pm, ln, got;
        sscanf(plat_host_line, "%*s %*s %15s %15s %23s %15s %15s", pt, tw, pn, st, v);
        mod_target(tw, pn, &tg, &pm);
        ln = mod_lane_find(pats.lane, hnum(pt) - 1, tg, pm);
        got = ln >= 0 && hnum(st) >= 1 && hnum(st) <= MOD_STEPS ? mod_val_at(pats.lane, ln, hnum(st) - 1) : -1;
        if (got != hnum(v)) {
            printf("FAIL expect modval %s %s %s %s = %s, got %d\n", pt, tw, pn, st, v, got);
            host_fails++;
        } else
            printf("  ok modval %s %s %s %s: %d\n", pt, tw, pn, st, got);
    } else if (!strcmp(what, "rowval")) {          /* expect rowval NAME VALUE: the open list's row NAME shows VALUE ('_'
                                                     * for a space in both) */
        const int keep = lst.sub, r = host_row_find(a, strlen(a), 1, 0);   /* (in a submenu too) */
        const int bad = r < 0 || !ieq(lst.row[r].val, b);
        printf("%s rowval %s: \"%s\"%s%s\n", bad ? "FAIL" : "  ok", a, r >= 0 ? lst.row[r].val : "(no row)",
               bad ? ", expected " : "", bad ? b : "");
        host_fails += bad;
        lst.sub = (uint8_t)keep;
        list_build();
    } else if (!strcmp(what, "modvals")) {         /* expect modvals PAT TARGET PARAM N: the steps a MOD lane has values on */
        char pt[16] = {0}, tw[16] = {0}, pn[24] = {0}, v[16] = {0};
        int tg, pm, ln, got = -1;
        sscanf(plat_host_line, "%*s %*s %15s %15s %23s %15s", pt, tw, pn, v);
        mod_target(tw, pn, &tg, &pm);
        if ((ln = mod_lane_find(pats.lane, hnum(pt) - 1, tg, pm)) >= 0)
            for (int i = got = 0; i < MOD_STEPS; i++)
                got += mod_val_at(pats.lane, ln, i) != LOCK_NONE;
        host_fails += expect_val(what, got, v);
    } else if (!strcmp(what, "modlanes")) {        /* expect modlanes PAT N: the lanes of MOD pattern PAT */
        uint8_t ix[NMODL];
        host_fails += expect_val(what, mod_lanes(pats.lane, (hnum(a) - 1) & (NPATT - 1), ix), b);
    } else if (!strcmp(what, "modshape")) {        /* expect modshape PAT I V: lane I's (from 1) shape (LS_*: 0 step,
                                                     * 1 linear, 2 ease in, 3 ease out, 4 smooth) */
        uint8_t ix[NMODL];
        int nl = mod_lanes(pats.lane, (hnum(a) - 1) & (NPATT - 1), ix), i = hnum(b) - 1;
        host_fails += expect_val(what, i >= 0 && i < nl ? lane_shape(&pats.lane[ix[i]]) : -1, c);
    } else if (!strcmp(what, "modglide")) {        /* expect modglide PAT I V: lane I's (from 1) glide (1) or step (0) */
        uint8_t ix[NMODL];
        int nl = mod_lanes(pats.lane, (hnum(a) - 1) & (NPATT - 1), ix), i = hnum(b) - 1;
        host_fails += expect_val(what, i >= 0 && i < nl ? lane_glide(&pats.lane[ix[i]]) : -1, c);
    } else if (!strcmp(what, "weave")) {           /* expect weave PAT S MASK LEN: the WEAVE track's step */
        char pt[16] = {0}, st[16] = {0}, m[16] = {0}, l[16] = {0};
        const wv_step_t *w;
        sscanf(plat_host_line, "%*s %*s %15s %15s %15s %15s", pt, st, m, l);
        w = &pats.weave[(hnum(pt) - 1) & (NPATT - 1)].st[(hnum(st) - 1) & (WV_NSTEP - 1)];
        if (wv_mask(w) != (uint32_t)hnumx(m) || w->len != hnum(l)) {
            printf("FAIL expect weave %s %s == %s %s, got 0x%03x %d\n", pt, st, m, l, (unsigned)wv_mask(w), w->len);
            host_fails++;
        } else
            printf("  ok weave %s %s == %s %s\n", pt, st, m, l);
    } else if (!strncmp(what, "par", 3) && !strchr(what, '.')) {
        printf("FAIL unknown expect %s\n", what);
        host_fails++;
    } else
        return 0;
    return 1;
}

/* ---- the song commands (tools/demos): what a player writes on the device, in fewer words. Names where the
 * screen has them, so a script reads as the pages do and survives a parameter's index moving:
 *   knob T PARAM VALUE           a knob turned to VALUE as the UI turns it (set_tp: an engine, LFO type or drum
 *                                model starts from its own defaults; FX tracks re-applied). PARAM: a TP_* name
 *                                (below) or its number; VALUE: a number, a name of the value's list (spaces as _),
 *                                a sample's name, or uN = user sample N; a kit's send1 / send2: every key's (the
 *                                kit has no track sends: each key its own, dK.send1); an FX track's EFFECT by name
 *                                (chorus .. PSX one echo) sets the two bytes a project keeps (TP_ENGINE, TP_FXMODE)
 *   preset T NAME [ENGINE]       a factory preset by name (exact, else the first holding the word; else, with
 *                                ENGINE, that engine's first, with a warning)
 *   pat T PAT LEN [SCALE [NLEN [GROOVE [SHAPE]]]]   a pattern's length, scale (sixteenths a step: h 1 2 3 4 5 6
 *                                8 16), note length %, groove amount, lock shape
 *   hits T PAT SOUND STRING      a drum sound on the steps: one character a step from step 1 (| and spaces skip):
 *                                . or - none, x 100, X 127, o 80, g 45, 1..9 = 14..126; a step's other sounds stay
 *                                (a drum step has one velocity: the loudest written)
 *   notes T PAT S LEN VEL N1 [N2 [N3 [N4]]]   notes on step S, LEN steps long (decimals: 0.25 steps; 0 = the
 *                                pattern's note length); N a number or a name (C4 = 60, F#3, Bb2)
 *   trick T PAT S NAME VAL[:MODE] [SOUND]  a trick (pulse hold multiply velocity rampup rampdown random porta bend
 *                                tonality jump skiplock skiptrick skip flam) at its value 1..9 (10 random), the black
 *                                keys'; skips' MODE 0 last pass, 1 not the last, 2 only the first. A third replaces the
 *                                second. SOUND (a kit, 1..11): that sound's own, on the step (as a held step's ARP)
 *   group T drums|melodic|0      track T's group (Play 2's GROUP; 0 the engine's); expect groupT reads it (0, 1 drums, 2 melodic)
 *   weaveset T FROM PAT RULE     track T's weave (ARP's Weave page): with track FROM's pattern PAT by RULE
 *   weaveplays T always|cued     PLAYS on the Weave page: always or only on WEAVE
 *   weave T DST A B RULE         pattern DST of track T = A woven with B (bars steps rhythm pitch: SEL's WEAVE WITH
 *                                COPIED, A the pattern, B the copy)
 *   chance T PAT S PCT|A:B [SOUND]   the step's condition; SOUND (a kit, 1..11): that sound's own
 *   nudge T PAT S TICKS          -12..12 (24 a step)
 *   lock T PAT S PARAM VALUE     a parameter lock on the step (PARAM / VALUE as knob); T 11 or 12 an effect track's
 *                                lane (FX 1, FX 2: no steps, nothing on the panel writes one; a store can hold it)
 *   pagefill N                   step pages until N are in use (a test hook, as lanefill's: the pool at its full;
 *                                the patterns it fills are 256 steps long, so none is a page past a length)
 *   pastesteal N                 N pages taken after a paste's preflight, before its pages are reserved (a test
 *                                hook: the window an interrupt's recording uses; the paste must refuse if it needs one)
 *   lanefill N                   locks on free tracks, patterns and parameters until N lanes are in use: the pool at
 *                                its full, for a refusal's fixture (a test hook; a script's own locks are kept; a step's
 *                                own lanes count)
 *   lockranges                   on every engine, tracks and locked steps drawn at random: lock_range holds each value a
 *                                step's own knobs can have, and names the parameters it would cut (a test hook)
 *   rawlane TRK PAT PARAM V..    a lane's bytes as they are, unchecked (numbers as C writes them: 0x41); rawmodpat
 *                                PAT LEN SCALE, rawscenemod S V a MOD pattern's, a scene's MOD byte the same way;
 *                                rawscenepat S T V (ours) scene S's pattern byte for track T (1..10) the same way;
 *                                rawpg T PAT Q PAGE a pattern's page number (quarter Q, 1..4) as it is, unchecked; pagetake
 *                                T PAT Q (2..4) its quarter taking a page (the pool run out);
 *                                pattlen N the next save's PATT N bytes long, setglen N its SETG's tracks N par bytes (test hooks: a bad or
 *                                another build's store)
 *   scenedef N P1 .. P10         scene N's pattern for tracks 1-8, COND, THROW (1-based; 0 = pattern 1; "-": no
 *                                pattern, tracks 1-8: the track stopped there); used
 *   scenemute N MASK             scene N's mutes: a character a track 1-8, COND, THROW, MOD: x muted, . not
 *   track N                      track N picked (1..13; 14: MOD)
 *   scenemod N PAT|-             scene N's MOD pattern (1..8), or none
 *   modpat PAT LEN [SCALE]       a MOD pattern's length (1..64) and scale (1 2 3 4 5 6 8 16: sixteenths a step)
 *   modlane PAT TARGET PARAM SHAPE   a MOD lane on pattern PAT: TARGET a track (1..13) and PARAM as knob's, or mst
 *                                and a master value's name; SHAPE step, linear (glide), ease_in, ease_out, smooth
 *   modval PAT TARGET PARAM S V [S V ..]   a MOD lane's values on steps S (V as knob's or mst's; - none)
 *   song S:R [S:R ...]           the song: scene S (1-based) for R bars (of the time signature)
 *   songloop 0|1
 *   meter N/D                    the time signature (4/4 3/4 5/4 6/4 7/4 6/8 7/8 12/8): the project's byte only, no fit of
 *                                the patterns (a score gives its own lengths); rawmeter V the byte as it is, unchecked
 *   kmute K [SOUND ..|none]      kit K's (1..) sounds muted in the scene as it stands (1..11); scenedef stores them,
 *                                with the conductor's key, scale (condscale) and degree (conddeg) as they stand
 *   condscale NAME|N             the conductor's scale (major minor dorian ..)
 *   conddeg D                    the conductor's degree: the chord root D scale steps from the tonic (a chord key's
 *                                press, so a linked track's note plays too). scenedef stores it, which the panel
 *                                cannot: it never writes a scene's degree, only plays one a project holds
 *   mix T on|mute|wet            track T's channel at the mixer (a tap; wet only: its dry off); saved in MIXR
 *   mixk T [SOUND ..|none]       kit T's keys muted at the mixer (the kit's black key + white keys); saved in MIXR
 *   solo T [T ..]|none           the tracks soloed at the mixer (a hold: the others muted there; not saved)
 *   quant T PAT PCT              the pattern's live record quantise 0..100
 *   metronome off|rec|on         Setup's CLICK (the project's)
 *   countin off|1|2|note         the count-in (the project's)
 *   recmode auto|overdub|replace|extend   REC's mode (the project's)
 *   sceneat bar|2|4|end              where a scene's key waits (the project's)
 *   names                        every name the score takes, "<kind> <name>" a line (knob param kitknob mst effect
 *                                insert insert2 master fx groove trick padscale condscale condmode throw preset band
 *                                mixer scene setting), for a writer to check a score by; an engine's line names its
 *                                number too ("engine N NAME": the id the engine knob or a raw param takes)
 *   paramno NAME...              the host's own number for each parameter, "pn NAME N" a line (a knob's or a kit
 *                                key's dK.NAME, fine rup hpf, the names appended past the low cut): a script asks
 *                                for the number instead of keeping the table's order in its own code
 *   mst NAME VALUE               a master knob (lo mid hi clip color camount ctone cmix perc mel comp pump; color
 *                                takes an effect's name; ck3 cx1..cx4 the slot's knob 3 and extras) or the
 *                                out page's list (pumpby kick|t1..t8|metro, release, accent on|off, level)
 *   groove NAME                  the project's groove type (swing lilt weave ...)
 *   play T NOTE on|off [VEL]     a key on track T (through its player and the conductor), at any octave
 *   throw NAME on|off perc|mel [T]   a throw (mute stutter repeat echo build floor jumble warble pan octave chop
 *                                ring) held or let go, on the percussive or melodic group, or on track T only
 *   bars N                       run N bars of the time signature at the tempo (a bar of 16 sixteenths in 4/4, 12 in 3/4;
 *                                in sixteenths: 0.25 a beat of 4/4), counted from the start on the
 *                                sequencer's own sixteenths while it plays (the waits never drift)
 *   stats [reset]                the peaks since the last reset: synth and drum voices, guard trips, and the load
 *                                the FM-1 would show (a model: below) */
static const char *const TPN[TP_DRUM0] = {
    "engine", "e1", "e2", "e3", "e4", "vmode", "porta", "bend", "volume", "a", "d", "s", "r", "fa", "fd", "fs", "fr",
    "cut", "res", "fenv", "ktrk", "ftype", "send1", "send2", "ltype", "lspeed", "lamt", "ldest", "lx", "lx2",
    "ctype", "camt", "ctone", "cmix", "x1", "x2", "x3", "x4", "oct", "player", "p1", "p2", "p3", "p4", "ap1", "ap2",
    "ap3", "ap4", "level", "pan", "brain", "chan"};
_Static_assert(TP_X1 == 34 && TP_OCT == 38 && TP_PLAYER == 39 && TP_CHAN == TP_DRUM0 - 1,
               "TPN: a name for every TP_* in its place");
static const char *const DPN[DP_N] = {"model", "k1", "k2", "k3", "k4", "random", "pan", "volume", "mode", "attack",
                                      "hold", "decay", "lag", "cut", "res", "fenv", "drive", "ftype", "send1",
                                      "send2"};
static int ieq(const char *a, const char *b)       /* names alike: case and '_' for ' ' */
{
    for (; *a && *b; a++, b++) {
        char x = *a == '_' ? ' ' : *a, y = *b == '_' ? ' ' : *b;
        if (x >= 'A' && x <= 'Z')
            x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z')
            y = (char)(y + 32);
        if (x != y)
            return 0;
    }
    return !*a && !*b;
}
/* the open list's row NM (l chars; ci: case alike, '_' for ' '), at this level or in a submenu under it (depth
 * first, as SEL on its row would open it): its index, lst.sub the level it is at; -1: none (lst.sub as it was).
 * pick: a row that can be picked only (LOOM 8965f3a1) */
static int host_row_find_at(const char *nm, size_t l, int ci, int pick, int depth)
{
    uint8_t sub[16];
    int n = 0;
    char want[64];
    snprintf(want, sizeof want, "%.*s", (int)l, nm);
    list_build();
    for (int pass = 0; pass < 2; pass++)             /* (a row in use first: PASTE is in two sections, one dimmed) */
        for (int r = 0; r < lst.n; r++) {
            const char *rn = str(lst.row[r].name);
            if ((pick && !list_pickable(r)) || (!pass && lst.row[r].off))
                continue;
            if (ci ? ieq(rn, want) : strlen(rn) == l && !strncmp(rn, nm, l))
                return r;
        }
    for (int r = 0; r < lst.n && n < 16; r++)
        if (lst.row[r].kind == LK_MENU)
            sub[n++] = lst.row[r].id;
    for (int i = 0; i < n && depth < 3; i++) {
        const int keep = lst.sub;
        int f;
        lst.sub = sub[i];
        if ((f = host_row_find_at(nm, l, ci, pick, depth + 1)) >= 0)
            return f;
        lst.sub = (uint8_t)keep;
    }
    list_build();
    return -1;
}
static int host_row_find(const char *nm, size_t l, int ci, int pick)   /* (here and under; then from the top, as HOME
                                                                      * back up and down another submenu) */
{
    const int keep = lst.sub;
    int r = host_row_find_at(nm, l, ci, pick, 0);
    if (r < 0 && keep) {
        lst.sub = SM_TOP;
        if ((r = host_row_find_at(nm, l, ci, pick, 0)) < 0) {
            lst.sub = (uint8_t)keep;
            list_build();
        }
    }
    return r;
}
static int isnum(const char *s) { return *s && strspn(s + (*s == '-'), "0123456789") == strlen(s + (*s == '-')); }
static void host_die(const char *what, const char *s)
{
    printf("demo: %s \"%s\" (line: %s)\n", what, s, plat_host_line);
    exit(2);
}
static int param_of(const char *s)                 /* a TP_* name, dK.NAME (drum key K 1..11), or a number */
{
    int k;
    if (isnum(s))
        return hnum(s);
    if (s[0] == 'd' && s[1] >= '1' && s[1] <= '9') {
        int key = hnumpre(s + 1);
        const char *dot = strchr(s, '.');
        if (dot && key >= 1 && key <= NDRUM)
            for (k = 0; k < DP_N + DPX_N; k++)       /* (k5..k8: the key's knobs 5..8, TP_DRUMX) */
                if (k < DP_N ? ieq(dot + 1, DPN[k]) : (dot[1] == 'k' && dot[2] == (char)('5' + k - DP_N) && !dot[3]))
                    return k < DP_N ? TP_DRUM(key - 1, k) : TP_DRUMX(key - 1, k - DP_N);
        if (dot && key >= 1 && key <= NDRUM && (ieq(dot + 1, "fattack") || ieq(dot + 1, "fdecay")))   /* its filter envelope */
            return TP_DFE(key - 1, ieq(dot + 1, "fdecay") ? DFE_D : DFE_A);
    }
    for (k = 0; k < TP_DRUM0; k++)
        if (ieq(s, TPN[k]))
            return k;
    if (ieq(s, "fine"))                             /* knit's osc 2 fine (TP_O2FINE, after the kit's) */
        return TP_O2FINE;
    if (ieq(s, "rup"))                              /* the random player's octaves up, the arp's hits (TP_RUP; p4 random's octaves down) */
        return TP_RUP;
    if (ieq(s, "hpf"))                              /* upstream LOOM's name for the low cut (TP_HPF; ours: lowcut) */
        return TP_HPF;
    for (k = TP_FXMODE; k < NTP; k++)               /* (the ids appended after TP_RUP: synth.h tp_appended_name; the drums' own,
                                                     * TP_DFE0 .., have none: dK.NAME) */
        if (tp_appended_name(k) && ieq(s, tp_appended_name(k)))
            return k;
    host_die("no parameter", s);
    return 0;
}
static const char *const METER_TXT[NMETER] = {"4/4", "3/4", "5/4", "6/4", "7/4", "6/8", "7/8", "12/8"};   /* METER_SIX's order */
#include "dump.c"                                   /* (local fork) dump OUT [open|N|all]: the store as text */
static int name_at(const tp_info_t *in, const char *s)   /* the position the list names s at; -1: no such name */
{
    if (!in || in->kind != PK_NAMES || !in->names)
        return -1;
    for (int k = in->lo; k <= in->hi; k++)
        if (str(nm_at(in->names, k)) && ieq(s, str(nm_at(in->names, k))))
            return k;
    return -1;
}
static int all_dashes(const tp_info_t *in)   /* the list names nothing: "-" at every position */
{
    if (!in || in->kind != PK_NAMES || !in->names || in->lo > in->hi)
        return 0;
    for (int k = in->lo; k <= in->hi; k++)
        if (!str(nm_at(in->names, k)) || strcmp(str(nm_at(in->names, k)), "-"))
            return 0;
    return 1;
}
/* an effect track's pick by name, fx.h's own list (chorus .. PSX one echo): what a script says instead of the two bytes
 * a project keeps (synth.h fx_pick_stored). A console reverb reads "PSX space echo", or the short "space echo" the
 * scripts before 0533455 were written with. -1: no such name */
static int fx_named(const char *s)
{
    for (int k = 0; k < NFXPICK; k++) {
        const char *nm = str(fx_pick_name(k));
        if (ieq(s, nm) || (!strncmp(nm, "PSX ", 4) && ieq(s, nm + 4)))
            return k;
    }
    return -1;
}
static int value_of(int t, int p, const char *s)   /* a number, a name of the value's list */
{
    int k = -1;
    if (t < NTRK) {
        const tp_info_t *in = tp_info_par(p, proj.trk[t].par);
        k = name_at(in, s);
        if (k < 0 && p == TP_LDEST)                /* (the LFO's module, "filter free": the page shows its start alone) */
            k = name_at(tp_info(p, 0), s);
        if (k < 0 && all_dashes(in))               /* a stored mode can make the knob inert, and then its list names
                                                    * nothing (lofi's duty, table, step) while the knob still holds
                                                    * and stores its byte: the knob's plain list names that byte.
                                                    * Only an all "-" list, not any miss: under E1 `step` E3's list is
                                                    * the step duties 12.5 25 50 75 %, where 37.5% is no name, and
                                                    * the depths' list would store 50% (2) without a word - a value
                                                    * the panel never offered. A miss in a list that names anything
                                                    * stays "no value" */
            k = name_at(tp_info(p, proj.trk[t].par[TP_ENGINE]), s);
    }
    if (k >= 0)
        return k;
    if (!isnum(s)) {                               /* the word, and what the parameter's own list does take */
        const tp_info_t *in = t < NTRK ? tp_info_par(p, proj.trk[t].par) : 0;
        printf("demo: parameter %s takes a number", p < TP_DRUM0 ? TPN[p] : "(a kit key's)");
        if (in && in->kind == PK_NAMES && in->names && !all_dashes(in)) {
            printf(" or one of:");
            for (k = in->lo; k <= in->hi; k++)
                if (str(nm_at(in->names, k)) && strcmp(str(nm_at(in->names, k)), "-"))
                    printf(" %s", str(nm_at(in->names, k)));
        }
        printf("\n");
        host_die("no value", s);
    }
    return hnum(s);
}
static int fx_word_track(int t, int p, const char *s)   /* an FX track's effect said by name: the two bytes a project keeps */
{
    return (t == AUX_FX1 || t == AUX_FX2) && p == TP_ENGINE && !isnum(s);
}
static void fx_word_set(int t, const char *s)           /* (knob and param both: one path, so neither stores the pick's index) */
{
    int pick = fx_named(s);
    if (pick < 0)
        host_die("no effect", s);
    set_tp(t, TP_ENGINE, efx_ef_of_pick(pick));
    set_tp(t, TP_FXMODE, efx_mode_of_pick(pick));
}
static int note_of(const char *s)                  /* 60, C4, F#3, Bb2 */
{
    static const int8_t L[7] = {9, 11, 0, 2, 4, 5, 7};   /* a .. g */
    int n, i = 1;
    char c = s[0];
    if (isnum(s))
        return hnum(s);
    if (c >= 'a' && c <= 'g')
        c = (char)(c - 32);
    if (c < 'A' || c > 'G')
        host_die("no note", s);
    n = L[c - 'A'];
    if (s[1] == '#')
        n++, i++;
    else if (s[1] == 'b')
        n--, i++;
    return n + 12 * (hnum(s + i) + 1);
}
static int words(char *buf, char **w, int max)     /* the script's line in words (w[0] the command) */
{
    int n = 0;
    char *p;
    snprintf(buf, 512, "%s", plat_host_line);
    for (p = strtok(buf, " \t\r\n"); p && n < max; p = strtok(0, " \t\r\n")) {
        if (p[0] == '#')
            break;
        w[n++] = p;
    }
    return n;
}
static tpat_t *pat_or_die(const char *t, const char *p)
{
    tpat_t *tp = pat_of(hnum(t), hnum(p));
    if (!tp || hnum(p) < 1)
        host_die("no track / pattern", plat_host_line);
    return tp;
}
static step_t *step_or_die(tpat_t *tp, const char *s)
{
    int k = hnum(s) - 1;
    if (k < 0 || k >= NSTEP)
        host_die("no step", s);
    return pat_stw(&pats, tp, k);
}

/* the peaks, every simulated millisecond: the voices, and the load the FM-1's Status page would show, by a model of its
 * stages (tools/perf_read.py: what each took on the FM-1, 2026-10-18; tests/scenarios/loadmodel.xy checks the fit to
 * tools/measure_load.sh, tools/demos/device_load.py the songs'). A block is a serial part on the first core (the
 * sequencer, a stretch's set-up, the mix, the master: idle LOAD_IDLE, a little more playing; the lofi, the phaser and
 * the residual rows on a send, which run in time there) and a parallel part: the second core renders the effects a
 * block behind (the delay, the reverbs, the chorus: each its cost awake, a little asleep: fx_awake) and voices [0, k)
 * (engine.c split_at), the first the rest and the drum tracks, and waits for the second. The voices cost by split_at's
 * units (synth_voice_cost: an ordinary voice 4, LOAD_UNIT % of a block a unit; a drum voice 2, a drum track sounding
 * 1). A block where notes start or drums hit costs more on the first core (their set-up, in the sequencer's stage:
 * LOAD_HIT a hit, LOAD_NOTE a note). With one core both halves are on the first. */
static uint32_t st_ms, st_syn, st_drum, st_guard0, st_hi_ms, st_steals0;   /* (st_steals0: synth_load_steals at the reset) */
static float st_load, st_load_sum;
#define LOAD_IDLE 9.5f
#define LOAD_PLAY 1.5f
#define LOAD_UNIT 1.5f                                      /* a cost unit, % of a block: an ordinary voice is 4 (the
                                                             * FM-1, tools/preset_prof.py 2026-10-19: 1.36 x the 1.1 of
                                                             * 2026-10-18's engines) */
#define LOAD_SYNCFX 3.0f                                   /* the lofi or the phaser, in time on the first core */
#define LOAD_TREMOLO 0.44f                                 /* the tremolo there: LOAD_SYNCFX by the host's ratio to the
                                                            * lofi's (tests/host/efx_bench: 16.6 / 113.5 instructions a
                                                            * sample at full mix, a send's; a guide, not the unit's) */
#define LOAD_AUTOWAH 1.25f                                 /* the autowah there, the same way (47.4 / 113.4: its mono
                                                            * figure, the pair once -- a send's pair is its mono sum,
                                                            * efx_send_run_lag) */
#define LOAD_UNIVIBE 1.82f                                 /* the univibe there, the same way (68.9 / 113.4: its mono
                                                            * figure, the pair once) */
#define LOAD_JUNO 2.20f                                    /* the juno there, the same way (83.1 / 113.5: no mono
                                                            * form, its pair's middle in, two reads out) */
#define LOAD_RAT 2.19f                                     /* the rat there, the same way (82.7 / 113.5: its mono
                                                            * figure, the pair once) */
#define LOAD_RUMBLE 3.07f                                  /* the rumble there, the same way (116.1 / 113.5: past its
                                                            * duck, its fast loop; the hits' frames dearer) */
/* A place that runs the pair itself -- a synth track's Insert 2 (on its bus, after its voices), a kit's two slots
 * (the drums' post) and the master's -- costs by the unit's own figures (landing 4's quick
 * pass: the `aud all` mean over the slot off, harbor's T3 at pan 52, so the stereo path; read as a cost a block
 * while the track sounds, a track that was there nearly all of the 25 s). Always the stereo figure: the rows' mono
 * pair (efx_ins.c ins_mono, the two sides bit-equal) depends on what the voices write, which the model cannot tell
 * (a key pan, a stereo engine or character before it), so a centred track is not priced mono (autowah 47.4 / 57.7,
 * univibe 68.9 / 93.0, rat 82.7 / 135.9 would be the saving). Tremolo alone: at its own pan knob 0 (knob 2,
 * default 0) one sine and one ramp serve both sides whatever the input, 16.6 / 20.9 of its stereo figure. The
 * chorus is the unit's +3.69 on the same track: the five a send runs at fx_cost's figures, times that +3.69 over
 * the chorus's 3.0 on a send (1.23: the pair against the send's mono entry), for the delay, the reverb, the lofi
 * and the allpass phaser, asleep or not (no unit figure for them on an insert; the phaser's jet and deep, and the
 * gate, have theirs below) */
#define LOAD_INS_CHORUS 3.69f
#define LOAD_INS_PAIR (LOAD_INS_CHORUS / 3.0f)
#define LOAD_INS_TREMOLO 1.73f
#define LOAD_INS_TREMOLO0 (1.73f * 16.6f / 20.9f)
#define LOAD_INS_AUTOWAH 2.86f
#define LOAD_INS_UNIVIBE 3.89f
#define LOAD_INS_JUNO 2.02f
#define LOAD_INS_RAT 5.22f
#define LOAD_INS_RUMBLE 4.39f
/* Landing 6's gate, jet and deep, from the unit: harbor, one T4 Insert 2 at mix 100 (a pick's mix: the pieced
 * path, the dearer one) over plain, `aud all` means. The gate and jet are round 2's C2 (build 22179E37, 2026-12-18:
 * +0.91, +2.38); deep is round 1's C (2026-12-17: +2.53, as measured -- C2 did not run it, and is not scaled by jet's
 * gain). Master FX (mix 60): the gate is round 1's +4.47, jet C2's +8.53 (sync 2 bars). Deep on Master FX was not
 * measured: jet's figure bounds it (T4's deep not over jet's). A send runs the same kernel in time on the
 * first core and takes the insert's figure (no send variant was run) */
#define LOAD_INS_GATE 0.91f
#define LOAD_INS_JET 2.38f
#define LOAD_INS_DEEP 2.53f
#define LOAD_INS_GATE_MST 4.47f
#define LOAD_INS_JET_MST 8.53f
#define LOAD_INS_DEEP_MST LOAD_INS_JET_MST
/* The characters (drive, fold, crush, ring, tilt, tape, sampler) as a pair stage -- a kit's slot, the master's colour
 * -- have no unit figure: landing 4 measured the six rows above and no character. Their host bench
 * (tests/host/efx_bench, instructions a pair-frame, the slot as a pair stage: drive 51.5, fold 79.6, crush 41.0, ring
 * 49.0, tilt 43.4, sampler 56.3, tape 57.7 on a kit and 140.1 on the master with its wow line, wow_run) goes through
 * the line the six measured rows fit: cost = LOAD_INS_BASE + LOAD_INS_PER x bench (tremolo 20.9 -> 1.73, autowah 57.8
 * -> 2.86, univibe 93.1 -> 3.89, rat 136.0 -> 5.22 on the unit; juno, chorus and rumble sit under it, 3.6, 5.8 and 4.6
 * against 2.02, 3.69 and 4.39). The line is through tremolo and rat, nudged so that no measured row reads under the
 * unit (the rule: the model never reads lower than the unit); a character reads at most that, a guide until the unit
 * measures one */
#define LOAD_INS_BASE 1.10f
#define LOAD_INS_PER 0.0305f
#define LOAD_INS_AT(bench) (LOAD_INS_BASE + LOAD_INS_PER * (bench))
#define LOAD_INS_DRIVE LOAD_INS_AT(51.5f)
#define LOAD_INS_FOLD LOAD_INS_AT(79.6f)
#define LOAD_INS_CRUSH LOAD_INS_AT(41.0f)
#define LOAD_INS_RING LOAD_INS_AT(49.0f)
#define LOAD_INS_TILT LOAD_INS_AT(43.4f)
#define LOAD_INS_TAPE LOAD_INS_AT(57.7f)                   /* a kit's, no wow */
#define LOAD_INS_TAPE_WOW LOAD_INS_AT(140.1f)              /* the master's, with its wow line */
#define LOAD_INS_SAMPLER LOAD_INS_AT(56.3f)
#define LOAD_DRUM_VOICE 2
#define LOAD_DRUM_TRACK 1
#define LOAD_HIT 4.5f
#define LOAD_NOTE 1.5f
#define LOAD_HIT_MS 6                                      /* a block, 5.8 ms */
static float fx_cost(int k)                                /* an effect a block behind, on the second core (%) */
{
    const efx_slot_t *s = EFXS(k);
    const int ef = efx_slot_ef(s);
    if (!efx_slot_lags(s))
        return 0.0f;
    if (!efx_slot_awake(s))
        return 0.7f;
    return ef == EF_DELAY ? 3.9f : ef == EF_CHORUS ? 3.0f : ef == EF_REVERB ? 10.4f : 7.5f;
}
/* the cost of a slot that runs the pair, % of a block while its place renders (every pair taken as stereo). MASTER: the
 * master's slot (its tape has the wow line). A synth track's Insert 1 character runs per voice and is in the voice's
 * cost, never asked here; the guard's shed (the kernel stopped) costs nothing */
static float ins_cost(const efx_slot_t *s, int master)
{
    const int ef = efx_slot_run_ef(s);
    if (ef == EF_OFF || efx_slot_shedding(s))
        return 0.0f;
    switch (ef) {
    case EF_DRIVE: return LOAD_INS_DRIVE;
    case EF_FOLD: return LOAD_INS_FOLD;
    case EF_CRUSH: return LOAD_INS_CRUSH;
    case EF_RING: return LOAD_INS_RING;
    case EF_TILT: return LOAD_INS_TILT;
    case EF_TAPE: return master ? LOAD_INS_TAPE_WOW : LOAD_INS_TAPE;
    case EF_SAMPLER: return LOAD_INS_SAMPLER;
    case EF_TREMOLO: return efx_host_knob(s, 2) == 0 ? LOAD_INS_TREMOLO0 : LOAD_INS_TREMOLO;
    case EF_AUTOWAH: return LOAD_INS_AUTOWAH;
    case EF_UNIVIBE: return LOAD_INS_UNIVIBE;
    case EF_JUNO: return LOAD_INS_JUNO;
    case EF_RAT: return LOAD_INS_RAT;
    case EF_RUMBLE: return LOAD_INS_RUMBLE;
    case EF_CHORUS: return efx_slot_awake(s) ? LOAD_INS_CHORUS : 0.7f * LOAD_INS_PAIR;
    case EF_DELAY: return (efx_slot_awake(s) ? 3.9f : 0.7f) * LOAD_INS_PAIR;
    case EF_REVERB: return (efx_slot_awake(s) ? 10.4f : 0.7f) * LOAD_INS_PAIR;
    case EF_GATE: return master ? LOAD_INS_GATE_MST : LOAD_INS_GATE;
    case EF_PHASER:
        switch (efx_ph_style(efx_host_mode(s, 1))) {   /* (style + 3 x SYNC: jet 1, deep 2 at any SYNC; 0 the allpass) */
        case 1: return master ? LOAD_INS_JET_MST : LOAD_INS_JET;
        case 2: return master ? LOAD_INS_DEEP_MST : LOAD_INS_DEEP;
        default: break;
        }
        /* fall through */
    case EF_LOFI: return efx_slot_awake(s) ? LOAD_SYNCFX * LOAD_INS_PAIR : 0.0f;
    default: return 0.0f;
    }
}
/* the serial cost of a send's effect that is not lagged and is awake, % of a block (on the first core, in time): the
 * lofi's and the phaser's measured figure, the rows' bench ratios; the gate, jet and deep the insert's unit figures */
static float send_cost(const efx_slot_t *s)
{
    switch (efx_slot_run_ef(s)) {
    case EF_TREMOLO: return LOAD_TREMOLO;
    case EF_AUTOWAH: return LOAD_AUTOWAH;
    case EF_UNIVIBE: return LOAD_UNIVIBE;
    case EF_JUNO: return LOAD_JUNO;
    case EF_RAT: return LOAD_RAT;
    case EF_RUMBLE: return LOAD_RUMBLE;
    case EF_GATE: return LOAD_INS_GATE;
    case EF_PHASER:
        switch (efx_ph_style(efx_host_mode(s, 1))) {
        case 1: return LOAD_INS_JET;
        case 2: return LOAD_INS_DEEP;
        default: break;
        }
        /* fall through */
    default: return LOAD_SYNCFX;
    }
}
/* The master filters (landing 5b), priced from the unit's figures, harbor on the F3c build (the unit, 2026-12-04, three
 * one-minute runs, `aud all` means): all three on (drums LP 40, melodic HP 90, mix LP 50, res 64) against off, PR_MIX 0.96 -> 6.52 (+5.56: the
 * group filters, which run on the first core after both cores' voices are in, so serial) and PR_MST 5.13 -> 6.92 (+1.79: the mix's filter and its
 * pass 1, on the master's core, also serial in this model). The group filters' +5.56 is split by their instruction counts a frame (as compiled
 * for the pi32v2, 2026-12-04: a low-pass pair 39, a high-pass pair 46; a group is its pair and its two sends, the sends a pair's count again,
 * which the unit skips while they are silent and their states at rest: fx.c mf_quiet). On harbor's two choruses the melodic group's sends sound
 * throughout and the kits' in 19.8 % of the time (the host's count, master_filter_sends, 2026-12-09: 2,738 ms of 13,800), so the unit ran the
 * drums' low-pass 39 x 1.198 = 46.7 and the melodic high-pass 92, 138.7 together: 5.56 / 138.7 = 0.0401 points an instruction a frame. A group
 * is charged its pair, and its sends when its last stretch ran them (a quiet send is not priced as a loud one). The mix's 1.79 is a low-pass's
 * (x 46 / 39 as a high-pass). Charged only while a filter is on or fading (master_mf_busy / master_group_on / master_mix_busy: the master's own
 * state), as the mode that runs (master_filter_running: a fade out is priced as the side it leaves, not the knob's) */
#define LOAD_MFILT_LP 39.0f
#define LOAD_MFILT_HP 46.0f
#define LOAD_MFILT_KSENDS 0.198f                  /* the share of harbor's choruses in which the kits' sends sounded (above) */
#define LOAD_MFILT_GRP (5.56f / (LOAD_MFILT_LP * (1.0f + LOAD_MFILT_KSENDS) + 2.0f * LOAD_MFILT_HP))   /* points an instruction a frame */
#define LOAD_MFILT_MIX_LP 1.79f
static float mfilt_cost(void)
{
    float c = 0.0f;
    int k;
    if (!master_mf_busy(MST))
        return 0.0f;
    for (k = 0; k < NMF; k++) {
        const int hp = master_filter_running(MST, k) == 2;          /* (the mode running: a fade's is the side it leaves) */
        const float ins = hp ? LOAD_MFILT_HP : LOAD_MFILT_LP;
        if (k == MF_MIX ? master_mix_busy(MST) : master_group_on(MST, k))
            c += k == MF_MIX ? LOAD_MFILT_MIX_LP * ins / LOAD_MFILT_LP
                             : (1.0f + (float)master_filter_sends(k)) * ins * LOAD_MFILT_GRP;   /* (the pair, the sends if they ran) */
    }
    return c;
}
static float load_model(int *nsyn, int *ndrum)
{
    static uint32_t hits0, notes0;
    static float hit_ring[LOAD_HIT_MS], hit_pct;   /* each millisecond's hits and notes, the last LOAD_HIT_MS: a hit
                                                     * costs its share for LOAD_HIT_MS ms, then leaves the sum */
    static int hit_at;
    int k, v0 = 0, v1 = 0, n = 0, t;
    float serial = LOAD_IDLE + (seq.playing ? LOAD_PLAY : 0.0f), c0, c1, fx_left, ins0 = 0.0f, ins1 = 0.0f;
    *ndrum = 0;
    for (int i = 0; i < NITEM; i++)
        n += synth_sounding(SY, i, i + 1);
    for (t = 0; t < NTRK; t++) {
        int nv = eng_drum[t] && dl_slot[t] != 0xFFu ? drumline_voices(DL(t)) : 0;
        if (nv) {
            v0 += LOAD_DRUM_TRACK + LOAD_DRUM_VOICE * nv;
            *ndrum += nv;
        }
    }
    {   /* hits and notes since the last millisecond */
        float now = LOAD_HIT * (float)(host_drum_hits - hits0) + LOAD_NOTE * (float)(host_note_ons - notes0);
        hit_pct += now - hit_ring[hit_at];
        hit_ring[hit_at] = now;
        hit_at = (hit_at + 1) % LOAD_HIT_MS;
        if (hit_pct < 0.0f)
            hit_pct = 0.0f;
        hits0 = host_drum_hits;
        notes0 = host_note_ons;
    }
    {   /* the effects' job runs on the second core from the block's start, beside the sequencer: what is left of it
         * when the voices start shares the second core with them (engine.c render_sub) */
        float seq_part = (seq.playing ? LOAD_PLAY : 0.0f) + hit_pct;
        fx_left = fx_cost(0) + fx_cost(1) - seq_part;
        if (fx_left < 0.0f)
            fx_left = 0.0f;
    }
    k = (int)split_at((int)(fx_left / LOAD_UNIT + 0.5f), NITEM);
    for (int i = 0; i < NITEM; i++)
        if (synth_sounding(SY, i, i + 1))
            *(i < k ? &v1 : &v0) += synth_voice_cost(SY, i);
    serial += hit_pct;
    *nsyn = n;
    for (t = 0; t < 2; t++)
        if (!efx_slot_lags(EFXS(t)) && efx_slot_awake(EFXS(t)))
            serial += send_cost(EFXS(t));
    for (t = 0; t < NTRK; t++) {   /* the places' own slots: a synth track's Insert 2 on the core that rendered its lead voice
                                    * (the group's whole bus, synth_render_trk), a kit's two in the drums' post on the
                                    * first;
                                    * the master's on the stretch's master -- the sequencer's part beside it is small
                                    * against the master's own stage, so the whole is serial (engine.c mst_job / mst_finish) */
        int lead, hold = synth_host_bus_state(SY, t, &lead);
        if (eng_drum[t]) {
            int w;
            if (dl_slot[t] == 0xFFu)
                continue;
            for (w = 0; w < 2; w++) {
                const efx_slot_t *sl = synth_slot(SY, t, w);
                if (drumline_voices(DL(t)) || hold || efx_slot_rings(sl))
                    ins0 += ins_cost(sl, 0);
            }
        } else if (lead >= 0) {
            const float c = ins_cost(synth_slot(SY, t, 1), 0);
            *(lead < k ? &ins1 : &ins0) += c;
        }
    }
    serial += ins_cost(MSTS, 1);
    serial += mfilt_cost();                       /* (the master filters: the groups' after both cores, the mix's in the master) */
    c0 = LOAD_UNIT * (float)v0 + ins0;
    c1 = LOAD_UNIT * (float)v1 + fx_left + ins1;
    return serial + (engine_core2_state() == 1 ? (c0 > c1 ? c0 : c1) : c0 + c1);
}
/* the model's load over MS milliseconds of the device, its mean and peak (the "meter" command; expect model_avg,
 * model_peak) */
static void meter_run(uint32_t ms)
{
    double sum = 0.0;
    meter_was = meter_avg;
    meter_peak = 0.0f;
    for (uint32_t i = 0; i < ms; i++) {
        float l;
        run_ms(1);
        l = host_load;
        sum += l;
        if (l > meter_peak)
            meter_peak = l;
    }
    meter_avg = ms ? (float)(sum / ms) : 0.0f;
    printf("meter: %u ms, model load mean %.1f %%, peak %.1f %%, voices %d\n", ms, meter_avg, meter_peak, eng_voices);
}
void app_host_ms(void)
{
    int ns, nd;
    float l = host_load = load_model(&ns, &nd);      /* (every millisecond: the model keeps its hits' time) */
    if (!seq.playing)
        return;
    st_ms++;
    st_load_sum += l;
    if (l > st_load)
        st_load = l;
    if (l > 85.0f)
        st_hi_ms++;
    if ((uint32_t)ns > st_syn)
        st_syn = (uint32_t)ns;
    if ((uint32_t)nd > st_drum)
        st_drum = (uint32_t)nd;
}
static void stats_print(void)
{
    printf("stats: %.1f s playing, peak synth voices %u (of %d), peak drum voices %u, guard trips %u, load steals %u; "
           "model load peak %.0f %%, mean %.0f %%, over 85 %% for %u ms\n", st_ms / 1000.0, st_syn, NITEM, st_drum,
           (unsigned)(eng_guard_count - st_guard0), (unsigned)(synth_load_steals - st_steals0), st_load, st_ms ? st_load_sum / (float)st_ms : 0.0f, st_hi_ms);
    printf("look-ahead: at most %u calls a block, %u found the queue full\n", (unsigned)engine_lookahead_most(),
           (unsigned)engine_lookahead_lost());
    printf("split: core 1 rendered %u drum voices (voice-stretches), the shared kit's post on it %u stretches, "
           "no kit shared short %u\n", (unsigned)eng_c2_drums, (unsigned)eng_c2_bus2, (unsigned)eng_kit_short);
}

/* a master value as a script writes it: a number, or for color (Master FX's slot) an effect's name, for pumpby kick / t1..t8 / metro, for accent on / off */
static int mst_value(int k, const char *v)
{
    if (k == MS_PUMP_BY) {
        if (ieq(v, "kick"))
            return PB_KICK;
        if (ieq(v, "metro") || ieq(v, "metronome"))
            return PB_METRO;
        if ((v[0] == 't' || v[0] == 'T') && v[1] >= '1' && v[1] <= '8' && !v[2])
            return PB_T1 + v[1] - '1';
    }
    if (k == MS_PUMP_ACC && (ieq(v, "on") || ieq(v, "off")))
        return ieq(v, "on");
    if (k == MS_CTYPE)                               /* Master FX's effect, by its catalog name (EF_NAME) */
        for (int e = 0; e < NEF; e++)
            if (ieq(v, str(nm_at(EF_NAME, e))))
                return e;
    if (!(v[0] >= '0' && v[0] <= '9'))
        host_die("not a master value", v);
    return clampi(hnum(v), 0, master_max(k));
}
/* LOOM_SONG_LOG=1: each stretch's song place as render_sub publishes it -- its frame since the boot, the place and its
 * increment, both floats' bits, and T where the transport gave the place, R where it ran on (tests/host/lookahead_test.sh
 * compares them, the look-ahead off and on) */
static void host_song_log(uint32_t frame, float six, float inc, int transport)
{
    union { float f; uint32_t u; } a, b;
    a.f = six;
    b.f = inc;
    printf("song %u %.6f %.6e %08x %08x %c\n", (unsigned)frame, (double)six, (double)inc, (unsigned)a.u, (unsigned)b.u,
           transport ? 'T' : 'R');
}
static void host_env(void)                          /* LOOM_SOLO, LOOM_MST (once) */
{
    static int done;
    const char *e;
    if (done)
        return;
    done = 1;
    if ((e = getenv("LOOM_C2_DEFER")) && (*e == '1' || *e == '2'))   /* the second core's job held to its wait
                                                                      * (plat_cpu2_run); 2: a post's job then fails */
        cpu2_defer = *e - '0';
#ifndef PLAT_WEB
    if ((e = getenv("LOOM_LONGNAMES")) && *e == '1')   /* (longnames 1, over a script that does not say it) */
        names_long = 1;
#endif
    if ((e = getenv("LOOM_SOLO")) && *e) {
        char b[128], *p;
        uint16_t m = 0;
        snprintf(b, sizeof b, "%s", e);
        for (p = strtok(b, ", "); p; p = strtok(0, ", "))
            m |= (uint16_t)(!strcmp(p, "fx1") ? 1u << 8 : !strcmp(p, "fx2") ? 1u << 9
                            : hnum(p) >= 1 && hnum(p) <= 8 ? 1u << (hnum(p) - 1) : 0u);
        synth_host_solo = m;
    }
    if ((e = getenv("LOOM_LOOKAHEAD")) && *e)       /* the sequencer a block ahead (engine.c), or live as before */
        engine_lookahead(hnum(e) != 0);
    if ((e = getenv("LOOM_SONG_LOG")) && *e == '1')  /* each stretch's song place (engine.c render_sub) */
        eng_host_song = host_song_log;
    if ((e = getenv("LOOM_LOAD")) && *e)            /* the guard's input fixed (a script's "load N" still wins) */
        load_force = hnum(e);
#ifdef GFX_AUDIT
    if ((e = getenv("LOOM_MARGIN")) && *e)          /* the layout audit's margin check: labels N px apart (gfx_loom.c) */
        ga_margin = hnum(e);
#endif
    if ((e = getenv("LOOM_MST")) && *e)
        fx_host_stage = !strcmp(e, "raw") ? 0 : !strcmp(e, "eq") ? 1 : !strcmp(e, "comp") ? 3 : 9;
}
static void mst_override(void)                      /* LOOM_MSTSET: knobs held where it says */
{
    const char *e = getenv("LOOM_MSTSET");
    char b[256], *p;
    if (!e || !*e)
        return;
    snprintf(b, sizeof b, "%s", e);
    for (p = strtok(b, ","); p; p = strtok(0, ",")) {
        char *eq = strchr(p, '=');
        int k;
        if (!eq)
            continue;
        *eq = 0;
        for (k = 0; k < NMS && !ieq(p, MN[k]); k++)
            ;
        if (k < NMS) {
            proj.master[k] = (uint8_t)mst_value(k, eq + 1);
            engine_master(k, proj.master[k]);
        }
    }
}

/* a MOD lane's target from a script's words (modlane, modval): mst NAME, or a track and a parameter */
static void mod_target(const char *tw, const char *pw, int *tgt, int *param)
{
    if (ieq(tw, "mst")) {
        int k;
        for (k = 0; k < NMS && !ieq(pw, MN[k]); k++)
            ;
        if (k == NMS)
            host_die("no master value", pw);
        *tgt = MODT_MST;
        *param = k;
        return;
    }
    *tgt = hnum(tw) - 1;
    if (*tgt < 0 || *tgt >= NALLTRK)
        host_die("no track", tw);
    *param = param_of(pw);
    if (*param < 0 || *param >= NTP)
        host_die("no parameter", pw);
}

static const char *const SC[NTS] = {"h", "1", "2", "3", "4", "5", "6", "8", "16"};   /* pat's scales (sixteenths a step) */
static const char *const TN[NSC] = {"none", "pulse", "hold", "multiply", "velocity", "rampup", "rampdown", "random",
                                    "porta", "bend", "tonality", "jump", "skiplock", "skiptrick", "skip", "flam"};
/* lockranges: a parameter's range can hang on another (the player's, the LFO's type and target, a kit key's model, the
 * engine's set), and a step can lock that one: lock_range asks the track, so what it holds a lock to has to take in every
 * range the step's own locks can give it. Drawn at random per engine: a track's sound, then a step's locks over it (each
 * within lock_range; none on what takes no lock, no_lock and the engine), and each parameter's range there. Each one's
 * ends are printed as the pages print them too, for the sanitizers (make test-san). The parameters cut: their count */
static int lock_ranges_check(void)
{
    static uint8_t cut[NTP];
    uint8_t *par = proj.trk[0].par, keep[NTP], st[NTP];
    uint32_t r = 2463534242u;
    int bad = 0;
    memset(cut, 0, sizeof cut);
    memcpy(keep, par, NTP);
    for (int n = 0; n < NENGINE * 2000; n++) {
        const int e = n % NENGINE;
        int lo, hi;
        if (!eg_valid(e))
            continue;
        memset(par, 0, NTP);
        par[TP_ENGINE] = (uint8_t)e;
        for (int pass = 0; pass < 2; pass++) {
            memcpy(st, par, NTP);
            for (int q = 0; q < NTP; q++) {
                if (q == TP_ENGINE || (pass && no_lock(par, q)))
                    continue;
                r ^= r << 13, r ^= r >> 17, r ^= r << 5;
                if (pass)
                    lock_range(0, q, &lo, &hi);
                else
                    lo = tp_info_par(q, st)->lo, hi = tp_info_par(q, st)->hi;
                st[q] = (uint8_t)(lo + (int)(r % (uint32_t)(hi - lo + 1)));
            }
            if (!pass)
                memcpy(par, st, NTP);
        }
        for (int q = 0; q < NTP; q++) {
            char num[16], unit[6];
            const tp_info_t *in = tp_info_par(q, st);
            const int slo = in->lo, shi = in->hi;
            if (q == TP_ENGINE || no_lock(par, q) || (tp_dkey(q) >= 0 && e != EG_DRUMLINE))   /* (a key's: a kit's) */
                continue;
            lock_range(0, q, &lo, &hi);
            tp_text_par(q, lo, st, num, unit);
            tp_text_par(q, hi, st, num, unit);
            if ((slo < lo || shi > hi) && !cut[q]) {
                char k[24];
                dump_key(q, k);
                cut[q] = 1;
                bad++;
                printf("FAIL lockranges: %s on %s: a step's %d..%d, held to %d..%d\n", k, str(nm_at(EG_NAME, e)), slo, shi, lo, hi);
            }
        }
    }
    memcpy(par, keep, NTP);
    return bad;
}
/* the names the score language takes, a line each, "<kind> <name>" (the name the rest of the line), in the tables' own
 * order: songkit reads them to check a score before the host runs it. The tables are the ones the commands read, so a
 * name added there shows here. knob and param: what `knob` / `param` take for a parameter (kit keys' under kitknob,
 * written dK.NAME, K 1..11); insert / insert2 / master / effect: the lists of Insert 1's ctype (the eight characters on any track, a
 * kit's too: slot_offers), Insert 2's i2ef (the whole catalog; a voice track's panel offers only the non-voice ones),
 * the Master FX slot's color and the catalog; fx: the FX tracks' engine */
/* the values a knob takes by name, "value <knob> <name>": every list tp_info_par / tp_info give a knob (the lists change
 * with the engine, the player, the LFO's type and destination and a kit key's model, so each is walked), a name once;
 * "-" (a knob's inert list) is no name. A kit key's are written d.NAME (dK.NAME for key K). The master's words last */
static const char *nv_p[1024];
static char nv_n[1024][24];
static int nv_k;
static void nv_add(const char *pn, const char *nm)
{
    if (!nm || !strcmp(nm, "-"))
        return;
    for (int i = 0; i < nv_k; i++)
        if (!strcmp(nv_p[i], pn) && !strcmp(nv_n[i], nm))
            return;
    if (nv_k >= 1024)                              /* (a listing that stopped silently would hide the words past it) */
        host_die("names: more than 1024 values", nm);
    nv_p[nv_k] = pn;
    if (s_len(nm) >= sizeof nv_n[0])
        host_die("names: a value past 23 characters", nm);
    strcpy(nv_n[nv_k++], nm);
    printf("value %s %s\n", pn, nm);
}
static void nv_info(const char *pn, const tp_info_t *in)
{
    if (in && in->kind == PK_NAMES && in->names)
        for (int k = in->lo; k <= in->hi; k++)
            nv_add(pn, str(nm_at(in->names, k)));
}
static void names_values(void)
{
    static char dn[DP_N + DPX_N][12];
    uint8_t par[NTP];
    nv_k = 0;
    for (int e = 0; e < NENGINE; e++)
        for (int pl = 0; pl < NPL; pl++)
            for (int lt = 0; lt < NLT; lt++)
                for (int ld = 0; ld < 4; ld++) {
                    memset(par, 0, sizeof par);
                    par[TP_ENGINE] = (uint8_t)e;
                    par[TP_PLAYER] = (uint8_t)pl;
                    par[TP_LTYPE] = (uint8_t)lt;
                    par[TP_LDEST] = (uint8_t)ld;
                    for (int p = 1; p < NTP; p++) {
                        const char *pn = p < TP_DRUM0 ? TPN[p] : p == TP_O2FINE ? "fine" : p == TP_RUP ? "rup"
                                       : p >= TP_FXMODE ? tp_appended_name(p) : 0;
                        if (!pn || p == TP_I2EF || p == TP_CTYPE)    /* (those two are insert / insert2) */
                            continue;
                        nv_info(pn, tp_info_par(p, par));
                        if (p == TP_LDEST)       /* (its modules: the page shows its start alone) */
                            nv_info(pn, tp_info(p, 0));
                    }
                }
    for (int m = 0; m < NDM; m++) {
        memset(par, 0, sizeof par);
        par[TP_ENGINE] = EG_DRUMLINE;
        par[TP_DRUM(0, DP_MODEL)] = (uint8_t)m;
        for (int k = 0; k < DP_N + DPX_N; k++) {
            if (k < DP_N)
                snprintf(dn[k], sizeof dn[k], "d.%s", DPN[k]);
            else
                snprintf(dn[k], sizeof dn[k], "d.k%d", 5 + k - DP_N);
            nv_info(dn[k], tp_info_par(k < DP_N ? TP_DRUM(0, k) : TP_DRUMX(0, k - DP_N), par));
        }
    }
    nv_add("mst.pumpby", "kick");
    nv_add("mst.pumpby", "metro");
    for (int t = 1; t <= 8; t++) {
        static char tn[8][3];
        snprintf(tn[t - 1], 3, "t%d", t);
        nv_add("mst.pumpby", tn[t - 1]);
    }
    nv_add("mst.accent", "on");
    nv_add("mst.accent", "off");
}
static void names_list(void)
{
    const tp_info_t *in;
    for (int k = 0; k < TP_DRUM0; k++)
        printf("knob %s\n", TPN[k]);
    printf("knob fine\nknob rup\nknob hpf\n");
    for (int k = TP_FXMODE; k < NTP; k++)           /* (the kit's have none: dK.fattack, dK.fdecay) */
        if (tp_appended_name(k))
            printf("knob %s\n", tp_appended_name(k));
    for (int k = 0; k < TP_DRUM0; k++)
        printf("param %s\n", TPN[k]);
    printf("param fine\nparam rup\nparam hpf\n");
    for (int k = TP_FXMODE; k < NTP; k++)
        if (tp_appended_name(k))
            printf("param %s\n", tp_appended_name(k));
    for (int k = 0; k < DP_N; k++)
        printf("kitknob %s\n", DPN[k]);
    printf("kitknob fattack\nkitknob fdecay\n");
    for (int k = 0; k < DPX_N; k++)
        printf("kitknob k%d\n", 5 + k);
    for (int k = 0; k < NMS; k++)
        printf("mst %s\n", MN[k]);
    for (int k = 0; k < NENGINE; k++)
        if (eg_valid(k))
            printf("engine %d %s\n", k, str(nm_at(EG_NAME, k)));         /* (the id a numeric engine knob or a raw param writes) */
    names_values();
    for (int k = 0; k < NEF; k++)
        printf("effect %s\n", str(nm_at(EF_NAME, k)));
    in = tp_info(TP_CTYPE, 0);
    for (int k = in->lo; in->kind == PK_NAMES && k <= in->hi; k++)
        printf("insert %s\n", str(nm_at(in->names, k)));
    in = tp_info(TP_I2EF, 0);
    for (int k = in->lo; in->kind == PK_NAMES && k <= in->hi; k++)
        printf("insert2 %s\n", str(nm_at(in->names, k)));
    for (int k = 0; k < NEF; k++)                   /* (the effects that run on a synth track's voices: its Insert 2 does
                                                     * not offer them, pages/slots.c slot_offers, and runs them as off) */
        if (EFX[k].voice)
            printf("voicefx %s\n", str(nm_at(EF_NAME, k)));
    for (int k = 0; k < NEF; k++)
        printf("master %s\n", str(nm_at(EF_NAME, k)));
    for (int k = 0; k < NFXPICK; k++)
        printf("fx %s\n", str(fx_pick_name(k)));
    for (int k = 0; k < NGROOVE; k++)
        printf("groove %s\n", str(nm_at(GR_NAME, k)));
    for (int k = 0; k < NSC; k++)
        printf("trick %s\n", TN[k]);
    for (int k = 0; k < NTS; k++)
        printf("padscale %s\n", SC[k]);
    for (int k = 0; k < NBS; k++)
        printf("condscale %s\n", str(nm_at(BS_NAME, k)));
    in = tp_info(TP_BRAIN, 0);
    for (int k = in->lo; in->kind == PK_NAMES && k <= in->hi; k++)
        printf("condmode %s\n", str(nm_at(in->names, k)));
    for (int k = 0; k < NPUNCH; k++)
        printf("throw %s\n", str(nm_at(PUNCH_NAME, k)));
    for (int k = 0; k < NPRESETS; k++) {
        char nm[PRESET_NAME];
        if (preset_eg(k) >= 0)
            printf("preset %s\n", preset_text(k, nm));
    }
    for (int k = 0; k < NPROJ_BANDS_ALL; k++)
        printf("band %s\n", PROJ_BANDS[k].name);
    printf("mixer mix\nmixer mixk\nmixer solo\n");
    printf("scene scenedef\nscene scenemute\nscene sceneweave\nscene kmute\nscene condscale\nscene conddeg\n"
           "scene brainkey\nscene song\nscene songloop\n");
    printf("setting metronome\nsetting countin\nsetting recmode\nsetting sceneat\nsetting quant\nsetting loop\n");
    fflush(stdout);
}
/* kit sounds as a score writes them (1..NDRUM, or none) from word FIRST on: the mask, bit k - 1 for sound k */
static uint16_t sounds_mask(char **w, int n, int first)
{
    uint16_t m = 0;
    for (int i = first; i < n && !ieq(w[i], "none"); i++) {
        if (!isnum(w[i]) || hnum(w[i]) < 1 || hnum(w[i]) > NDRUM)
            host_die("a kit sound is 1..11 (or none)", w[i]);
        m |= (uint16_t)(1u << (hnum(w[i]) - 1));
    }
    return m;
}
static int song_cmd(const char *cmd)
{
    char buf[512], *w[80];
    int n = words(buf, w, 80), t, k;
    host_env();
    if (!strcmp(cmd, "names")) {                    /* names: the language's names (names_list) */
        names_list();
        return 1;
    }
#ifndef PLAT_WEB
    if (!strcmp(cmd, "texts")) {                    /* texts: every packed string as it was written, cut at every length */
        const int texts = texts_audit();
        printf("%d packed texts read back\n", texts);
        host_fails += !texts;
        return 1;
    }
#endif
    if (!strcmp(cmd, "paramno")) {                  /* paramno NAME...: the host's own number for each parameter,
                                                     * "pn NAME N" a line (param_of: synth.h's TP_*, a kit key's
                                                     * dK.NAME, fine rup hpf, the names appended past the low cut).
                                                     * Prints, marks nothing */
        for (int i = 1; i < n; i++) {
            const int p = param_of(w[i]);
            if (p < 0 || p >= NTP)
                host_die("paramno NAME", w[i]);
            printf("pn %s %d\n", w[i], p);
        }
        return 1;
    }
    if (!strcmp(cmd, "knob")) {                     /* knob T PARAM VALUE */
        if (n < 4)
            host_die("knob T PARAM VALUE", "");
        t = hnum(w[1]) - 1;
        if (t < 0 || t >= NALLTRK)
            host_die("no track", w[1]);
        k = param_of(w[2]);
        if (t < NTRK && proj.trk[t].par[TP_ENGINE] == EG_DRUMLINE && (k == TP_SEND1 || k == TP_SEND2)) {
            int v = value_of(t, k, w[3]);         /* a kit's send1 / send2: every key's (it has no track sends) */
            for (int d = 0; d < DL_NSOUND; d++)
                set_tp(t, TP_DRUM(d, k == TP_SEND1 ? DP_SEND1 : DP_SEND2), v);
        } else if (fx_word_track(t, k, w[3])) {
            fx_word_set(t, w[3]);
        } else
            set_tp(t, k, value_of(t, k, w[3]));
        run_ms(1);
    } else if (!strcmp(cmd, "listdump")) {          /* listdump: the page's SEL list, a row a line (the menu inventory) */
        static const char *const KIND[] = {"knob", "more", "action", "pick", "note", "head"};
        list_build();
        for (uint32_t i = 0; i < lst.n; i++) {
            int k = lst.row[i].kind, set = k == LK_PICK && pick_sets(lst.row[i].id);
            printf("LIST\t%s\t%s\t%s\t%s\n", str(page_name_of(ui.page, sel_trk())), KIND[k % 6],
                   k == LK_PICK ? (set ? "setting" : "choice") : "", str(lst.row[(int)i].name));
        }
    } else if (!strcmp(cmd, "large")) {             /* large 0|1: large type (Setup > SEL > LARGE TYPE) off or on */
        large_type_set(n > 1 && hnum(w[1]) != 0);
        run_ms(40);
    } else if (!strcmp(cmd, "trkname")) {           /* trkname T NAME: track T's name (_ a space; a user preset takes it) */
        t = hnum(w[1]) - 1;
        if (t < 0 || t >= NALLTRK || n < 3)
            host_die("trkname T NAME", "");
        memset(proj.trk[t].name, 0, NAME_LEN);
        for (k = 0; w[2][k] && k < NAME_LEN - 1; k++)
            proj.trk[t].name[k] = w[2][k] == '_' ? ' ' : w[2][k];
        run_ms(1);
    } else if (!strcmp(cmd, "userdump")) {          /* userdump SLOT FILE: user preset SLOT (1..64) as saved: its format
                                                     * (4 bytes, little-endian), then its bytes (tools/loom_presets.py) */
        FILE *f;
        user_preset_t u;
        k = n > 1 ? hnum(w[1]) - 1 : -1;
        if (n < 3 || user_preset_get(k, &u))
            host_die("userdump SLOT FILE: no user preset", n > 1 ? w[1] : "");
        if (!(f = fopen(w[2], "wb")))
            host_die("cannot write", w[2]);
        {
            const uint32_t fmt = PRESETS_FORMAT;
            fwrite(&fmt, 4, 1, f);
            fwrite(&u, sizeof u, 1, f);
        }
        fclose(f);
    } else if (!strcmp(cmd, "sysexfile")) {         /* sysexfile FILE: each F0 .. F7 frame of a .syx as from USB (app_sysex);
                                                     * "sysex: CMD rc R" for each answer (a preset pack's USER_PUT) */
        static uint8_t buf[65536];
        FILE *f;
        size_t nb, i0 = 0, i;
        if (n < 2)
            host_die("sysexfile FILE", "");
        if (!(f = fopen(w[1], "rb")))
            host_die("no file", w[1]);
        nb = fread(buf, 1, sizeof buf, f);
        fclose(f);
        for (i = 0; i < nb; i++)
            if (buf[i] == 0xF0)
                i0 = i;
            else if (buf[i] == 0xF7 && i > i0) {
                if (app_sysex(buf + i0 + 1, (uint32_t)(i - i0 - 1)))
                    printf("sysex: %u rc %u\n", (unsigned)rp.b[4], (unsigned)rp.b[6]);
                run_ms(1);
            }
    } else if (!strcmp(cmd, "usersave")) {          /* usersave T SLOT: track T's sound as user preset SLOT (1..64) */
        t = hnum(w[1]) - 1;
        k = n > 2 ? hnum(w[2]) - 1 : -1;
        if (t < 0 || t >= NTRK || k < 0 || k >= NUSER_PRESETS)
            host_die("usersave T SLOT", "");
        proj.trk_sel = (uint8_t)t;
        save_user_preset(k);
        run_ms(1);
    } else if (!strcmp(cmd, "preset") && n > 2 && (w[2][0] == 'U' || w[2][0] == 'u') && isnum(w[2] + 1)) {
        t = hnum(w[1]) - 1;                         /* preset T Uk: user preset k (1..64) */
        k = hnum(w[2] + 1) - 1;
        if (t < 0 || t >= NTRK || k < 0 || k >= NUSER_PRESETS || !preset_apply(t, NPRESETS + k))
            host_die("no user preset", w[2]);
        ui.preset_i = (uint16_t)(NPRESETS + k);     /* (as PRESETS leaves it) */
        run_ms(1);
    } else if (!strcmp(cmd, "liststats")) {
        printf("liststats full %u partial %u rows %u pixels %u\n", list_full_frames, list_partial_frames,
               list_rows_painted, list_pixels);
    } else if (!strcmp(cmd, "preset")) {            /* preset T NAME [ENGINE] (NAME: _ for spaces) */
        int pick = -1;
        char pn[PRESET_NAME];
        t = hnum(w[1]) - 1;
        if (n < 3 || t < 0 || t >= NTRK)
            host_die("preset T NAME", "");
        for (k = 0; k < NPRESETS && pick < 0; k++)
            if (preset_eg(k) >= 0 && ieq(w[2], preset_text(k, pn)))
                pick = k;
        for (k = 0; k < NPRESETS && pick < 0; k++) {
            char nm[32];
            snprintf(nm, sizeof nm, "%s", w[2]);
            for (char *q = nm; *q; q++)
                if (*q == '_')
                    *q = ' ';
            if (preset_eg(k) >= 0 && strstr(preset_text(k, pn), nm))
                pick = k;
        }
        if (pick < 0 && n > 3) {
            for (k = 0; k < NENGINE; k++)
                if (ieq(w[3], str(nm_at(EG_NAME, k))))
                    pick = preset_first(k);
            if (pick >= 0)
                printf("demo: no preset \"%s\": %s's first, \"%s\"\n", w[2], w[3], preset_text(pick, pn));
        }
        if (pick < 0)
            host_die("no preset", w[2]);
        load_preset(t, pick);
        run_ms(1);
    } else if (!strcmp(cmd, "pat")) {               /* pat T PAT LEN [SCALE [NLEN [GROOVE [SHAPE]]]] */
        tpat_t *tp = pat_or_die(w[1], w[2]);
        if (n < 4)
            host_die("pat T PAT LEN ...", "");
        tp_len_set(tp, hnum(w[3]) < 1 ? 1 : hnum(w[3]) > NSTEP ? NSTEP : hnum(w[3]));
        if (n > 4) {
            for (k = 0; k < NTS && strcmp(w[4], SC[k]); k++)
                ;
            if (k == NTS)
                host_die("no scale", w[4]);
            tp->scale = (uint8_t)(k | (int)TP_DIR(tp) << 4);
        }
        if (n > 5)
            tp->nlen = (uint8_t)hnum(w[5]);
        if (n > 6)
            tp->groove = (int8_t)hnum(w[6]);
        if (n > 7)
            tp->shape = (uint8_t)hnum(w[7]);
    } else if (!strcmp(cmd, "euc")) {             /* euc T PAT E PULSES LEN OFFSET VEL [NOTE]: Euclid's entry E (a kit's
                                                     * sound 1..11, a synth track's 1) on pattern PAT (pattern.h LANE_EUC) */
        if (n < 8)
            host_die("euc T PAT E PULSES LEN OFFSET VEL [NOTE]", "");
        t = hnum(w[1]) - 1;
        const int pt = hnum(w[2]) - 1, e = hnum(w[3]) - 1;
        if (t < 0 || t >= NTRK || pt < 0 || pt >= NPATT || e < 0 || e >= NDRUM)
            host_die("euc T PAT E PULSES LEN OFFSET VEL [NOTE]", "");
        for (k = 0; k < 4; k++) {
            const int v = hnum(w[4 + k]);
            const int top = k == EU_LEN ? EU_MAX : k == EU_VEL ? 127 : LANE_BYTE_MAX;
            if (v < 0 || v > top)
                host_die(k == EU_LEN ? "euc: LENGTH is 0..64" : k == EU_VEL ? "euc: VELOCITY is 0..127"
                                                                          : "euc: a field is 0..254", w[4 + k]);
            step_val_put(t, pt, LANE_EUC, EU_AT(e) + k, v ? v : LOCK_NONE);
        }
        if (n > 8) {
            const int v = hnum(w[8]);
            if (v < 0 || v > 127)
                host_die("euc: NOTE is 0..127", w[8]);
            step_val_put(t, pt, LANE_EUC, EU_NOTE, v);
        }
    } else if (!strcmp(cmd, "dlen")) {             /* dlen T PAT SOUND N: a kit sound's own length on pattern PAT,
                                                     * 1..DLEN_MAX steps, 0 the pattern's (PAT): Steps' DRUM LEN, as
                                                     * ui.c writes it (pattern.h LANE_DLEN) */
        t = hnum(w[1]) - 1;
        const int pt = hnum(w[2]) - 1, snd = n > 3 ? hnum(w[3]) - 1 : -1, v = n > 4 ? hnum(w[4]) : -1;
        if (n < 5 || t < 0 || t >= NTRK || pt < 0 || pt >= NPATT || snd < 0 || snd >= NDRUM || v < 0 || v > DLEN_MAX)
            host_die("dlen T PAT SOUND N (N 0..254, 0 the pattern's)", "");
        if (!step_val_put(t, pt, LANE_DLEN, snd, v ? v : LOCK_NONE))
            host_die("dlen: no lane", w[1]);
    } else if (!strcmp(cmd, "pdir")) {             /* pdir T PAT forward|reverse|pingpong|random: the pattern's play direction (Steps'
                                                     * KNOB 4, DIRECTION; pattern.h DIR_*, the scale byte's bits 4-5) */
        static const char *const DN[NDIR] = {"forward", "reverse", "pingpong", "random"}   /* (pages/state.c DIR_NAME, the dump's) */;
        tpat_t *tp = pat_or_die(w[1], w[2]);
        for (k = 0; k < NDIR && (n < 4 || strcmp(w[3], DN[k])); k++)
            ;
        if (k == NDIR)
            host_die("pdir T PAT forward|reverse|pingpong|random", n > 3 ? w[3] : "");
        tp->scale = (uint8_t)((tp->scale & 15u) | (unsigned)k << 4);
    } else if (!strcmp(cmd, "hits")) {              /* hits T PAT SOUND STRING... */
        tpat_t *tp = pat_or_die(w[1], w[2]);
        int snd = hnum(w[3]), s = 0;
        if (n < 5 || snd < 1 || snd > NDRUM)
            host_die("hits T PAT SOUND STRING", "");
        for (int i = 4; i < n; i++)
            for (const char *q = w[i]; *q; q++) {
                int vel = *q == 'x' ? 100 : *q == 'X' ? 127 : *q == 'o' ? 80 : *q == 'g' ? 45
                        : (*q >= '1' && *q <= '9') ? (*q - '0') * 14 : 0;
                step_t *st;
                if (*q == '|')
                    continue;
                if (s >= NSTEP)
                    host_die("more than 256 steps", w[i]);
                st = pat_stw(&pats, tp, s++);
                if (!vel)
                    continue;
                kit_add(st, snd);
                if (vel > st->vel)
                    st->vel = (uint8_t)vel;
            }
    } else if (!strcmp(cmd, "notes")) {             /* notes T PAT S LEN VEL N1 [N2 [N3 [N4]]] */
        tpat_t *tp = pat_or_die(w[1], w[2]);
        step_t *st = step_or_die(tp, w[3]);
        uint8_t nn[SN];
        int m = 0;
        if (n < 7)
            host_die("notes T PAT S LEN VEL N1 ..", "");
        for (int i = 6; i < n && m < SN; i++)
            nn[m++] = (uint8_t)note_of(w[i]);
        step_set_notes(st, nn, m, hnum(w[5]));
        k = (int)(hflt(w[4]) * 4.0 + 0.5);
        st->len = (uint8_t)(k > 0 ? step_len_code(k) : 0);
    } else if (!strcmp(cmd, "trick")) {             /* trick T PAT S NAME VAL[:MODE] */
        step_t *st = step_or_die(pat_or_die(w[1], w[2]), w[3]);
        int v;
        if (n < 6)
            host_die("trick T PAT S NAME VAL", "");
        for (k = 1; k < NSC && !ieq(w[4], TN[k]); k++)
            ;
        if (k == NSC)
            host_die("no trick", w[4]);
        v = hnumpre(w[5]) - 1;                      /* (a skip's "N:M") */
        if (v < 0 || v > (k == SC_JUMP ? JUMP_LAST : SC_RANDOM_VAL))
            host_die("a trick's value is 1..10 (a jump's 1..70)", w[5]);
        if (sc_is_skip(k))
            v = SK_VAL(v, strchr(w[5], ':') ? hnumpre(strchr(w[5], ':') + 1) : 0);
        if (n > 6) {                                /* a kit sound's own */
            int t = hnum(w[1]) - 1, pt = hnum(w[2]) - 1, sn = hnum(w[3]) - 1, snd = hnum(w[6]) - 1;
            hit_t h;
            if (!host_kit(t) || snd < 0 || snd >= NDRUM || !kit_has(st, snd + 1))
                host_die("trick .. SOUND: a sound on a kit's step", w[6]);
            hit_get(t, pt, sn, snd, &h);
            if (!h.comp || (int)SC_OF(h.comp) == k)
                h.comp = (uint8_t)k, h.cval = (uint8_t)v;
            else
                h.comp2 = (uint8_t)k, h.cval2 = (uint8_t)v;
            if (hit_put(t, pt, sn, snd, &h) != HIT_OK)
                host_die("trick: no lane or room", w[6]);
        } else if (!st->comp || (int)SC_OF(st->comp) == k) {
            st->comp = (uint8_t)k;
            st->cval = (uint8_t)v;
        } else {
            st->comp2 = (uint8_t)k;
            st->cval2 = (uint8_t)v;
        }
    } else if (!strcmp(cmd, "group")) {             /* group T drums|melodic|0: track T's group (Play 2's GROUP; 0 the engine's) */
        int t = hnum(w[1]) - 1, g = n > 2 ? ieq(w[2], "drums") ? 1 : ieq(w[2], "melodic") ? 2 : hnum(w[2]) == 0 ? 0 : -1 : -1;
        if (t < 0 || t >= NTRK || g < 0)
            host_die("group T drums|melodic|0", "");
        proj.trk[t].wv_plays = (uint8_t)((proj.trk[t].wv_plays & ~6u) | (unsigned)g << 1);
        run_ms(1);
    } else if (!strcmp(cmd, "weaveset")) {          /* weaveset T FROM PAT RULE: track T weaves with track FROM's PAT */
        static const char *const RN2[NWV] = {"bars", "steps", "rhythm", "pitch"};
        int t = hnum(w[1]) - 1, r = -1;
        for (k = 0; k < NWV; k++)
            if (n > 4 && ieq(w[4], RN2[k]))
                r = k;
        if (n < 5 || t < 0 || t >= NSEQT || r < 0)
            host_die("weaveset T FROM PAT bars|steps|rhythm|pitch", "");
        weave_set(t, hnum(w[2]), hnum(w[3]) - 1, r);
    } else if (!strcmp(cmd, "weaveplays")) {
        int t = hnum(w[1]) - 1;
        if (n != 3 || t < 0 || t >= NSEQT || (!ieq(w[2], "always") && !ieq(w[2], "cued")))
            host_die("weaveplays T always|cued", "");
        /* As on ARP's Weave page, leave GROUP and the arp's KEYS in the same byte alone. */
        proj.trk[t].wv_plays = (uint8_t)((proj.trk[t].wv_plays & ~1u) | (ieq(w[2], "cued") ? 1u : 0u));
        weave_set(t, -1, -1, -1);
    } else if (!strcmp(cmd, "wvpat")) {             /* wvpat PAT LEN: the WEAVE track's pattern, emptied, LEN sixteenths */
        int p = hnum(w[1]) - 1, l = n > 2 ? hnum(w[2]) : 16;
        if (p < 0 || p >= NPATT || (l != 16 && l != 32 && l != 48 && l != 64))
            host_die("wvpat PAT 16|32|48|64", "");
        memset(&pats.weave[p], 0, sizeof pats.weave[p]);
        pats.weave[p].len = (uint8_t)l;
    } else if (!strcmp(cmd, "wvstep")) {            /* wvstep PAT S TRACKS LEN: a WEAVE step, as REC writes it (TRACKS
                                                     * 1-8, c = COND, t = THROW, by commas; LEN sixteenths) */
        int p = hnum(w[1]) - 1, s = hnum(w[2]) - 1;
        uint32_t m = 0;
        char b[32], *q;
        if (n < 5 || p < 0 || p >= NPATT || s < 0 || s >= WV_NSTEP || hnum(w[4]) < 1 || hnum(w[4]) > WV_NSTEP)
            host_die("wvstep PAT S TRACKS LEN", "");
        snprintf(b, sizeof b, "%s", w[3]);
        for (q = strtok(b, ","); q; q = strtok(0, ","))
            m |= *q == 'c' ? 1u << AUX_BRAIN : *q == 't' ? 1u << AUX_PUNCH
                 : hnum(q) >= 1 && hnum(q) <= NTRK ? 1u << (hnum(q) - 1) : 0u;
        if (!m)
            host_die("no track to weave", w[3]);
        pats.weave[p].st[s].m0 = (uint8_t)m;
        pats.weave[p].st[s].m1 = (uint8_t)(m >> 8);
        pats.weave[p].st[s].len = (uint8_t)hnum(w[4]);
    } else if (!strcmp(cmd, "sceneweave")) {        /* sceneweave N PAT: scene N plays the WEAVE track's PAT */
        int sc = hnum(w[1]) - 1;
        if (sc < 0 || sc >= NSCENE || n < 3 || hnum(w[2]) < 1 || hnum(w[2]) > NPATT)
            host_die("sceneweave N PAT", "");
        pats.scene[sc].weave = (uint8_t)(hnum(w[2]) - 1);
    } else if (!strcmp(cmd, "weave")) {             /* weave T DST A B RULE: pattern DST = A woven with B */
        static const char *const RN[NWV] = {"bars", "steps", "rhythm", "pitch"};
        tpat_t *d = pat_or_die(w[1], w[2]), *a = pat_or_die(w[1], w[3]), *b = pat_or_die(w[1], w[4]);
        int r = -1;
        for (k = 0; k < NWV; k++)
            if (n > 5 && ieq(w[5], RN[k]))
                r = k;
        if (r < 0 || d == a || d == b)
            host_die("weave T DST A B bars|steps|rhythm|pitch (DST another pattern)", "");
        {
            int tk = hnum(w[1]) - 1, kd = tk == AUX_PUNCH ? WK_FX : host_kit(tk) ? WK_KIT : WK_MEL;
            pattern_woven(&pats, d, a, kd, b, kd, r);
        }
    } else if (!strcmp(cmd, "chance")) {            /* chance T PAT S PCT|A:B|FILL[PCT]|LAST[PCT]|NOTFILL */
        step_t *st = step_or_die(pat_or_die(w[1], w[2]), w[3]);
        if (n < 5)
            host_die("chance T PAT S PCT|A:B|FILL[PCT]|LAST[PCT]|NOTFILL", "");
        if (!strcmp(w[4], "NOTFILL"))
            k = COND_NFILL;
        else if (!strncmp(w[4], "FILL", 4) || !strncmp(w[4], "LAST", 4)) {
            int pc = w[4][4] ? hnumpre(w[4] + 4) : 100;
            if (pc != 100 && pc != 75 && pc != 50 && pc != 25)
                host_die("FILL / LAST: 100, 75, 50 or 25", w[4]);
            k = (w[4][0] == 'F' ? COND_FILL : COND_LAST) + (100 - pc) / 25;
        } else if (strchr(w[4], ':')) {
            int A = hnumpre(w[4]), B = hnumpre(strchr(w[4], ':') + 1), a2, b2;
            for (k = 0; k < COND_NAB; k++) {
                cond_ab(k, &a2, &b2);
                if (a2 == A && b2 == B)
                    break;
            }
            if (k == COND_NAB)
                host_die("no cycle", w[4]);
            k += COND_AB;
        } else
            k = hnum(w[4]);
        if (n > 5) {                                /* a kit sound's own */
            int t = hnum(w[1]) - 1, pt = hnum(w[2]) - 1, sn = hnum(w[3]) - 1, snd = hnum(w[5]) - 1;
            hit_t h;
            if (!host_kit(t) || snd < 0 || snd >= NDRUM || !kit_has(st, snd + 1))
                host_die("chance .. SOUND: a sound on a kit's step", w[5]);
            hit_get(t, pt, sn, snd, &h);
            h.cond = (uint8_t)k;
            if (hit_put(t, pt, sn, snd, &h) != HIT_OK)
                host_die("chance: no lane or room", w[5]);
        } else
            st->cond = (uint8_t)k;
    } else if (!strcmp(cmd, "nudge")) {
        step_t *st = step_or_die(pat_or_die(w[1], w[2]), w[3]);
        st->nudge = (int8_t)hnum(w[4]);
    } else if (!strcmp(cmd, "lock")) {              /* lock T PAT S PARAM VALUE */
        int p, l, s = hnum(w[3]) - 1;
        if (n < 6 || s < 0 || s >= NSTEP)
            host_die("lock T PAT S PARAM VALUE", "");
        t = hnum(w[1]) - 1;
        if (t == AUX_FX1 || t == AUX_FX2) {          /* (an effect track's lane: what the store's load clamps) */
            if (hnum(w[2]) < 1 || hnum(w[2]) > NPATT)
                host_die("no track / pattern", plat_host_line);
        } else
            pat_or_die(w[1], w[2]);
        p = param_of(w[4]);
        if (p < 0 || p >= NTP)
            host_die("no parameter", w[4]);
        l = lane_alloc(pats.lane, t, hnum(w[2]) - 1, p, s);
        if (l < 0)
            host_die("the lanes are full", "");
        pats.lane[l].val[LV(s)] = (uint8_t)value_of(t, p, w[5]);
    } else if (!strcmp(cmd, "lockranges")) {       /* lockranges: no step's range is outside lock_range's */
        const int bad = lock_ranges_check();
        host_fails += bad;
        if (!bad)
            printf("  ok lockranges\n");
    } else if (!strcmp(cmd, "lanefill")) {         /* lanefill N: locks until N lanes are in use (a test hook: the pool at
                                                     * its full, which only 96 turns can reach and no script should spell
                                                     * out; a step's own lanes count). Only a (track, pattern, parameter)
                                                     * with no lane yet is taken, so a lock the script set survives, and
                                                     * the value is the parameter's own middle (or its range's clamp of
                                                     * 64), never an out-of-range byte */
        int want = n > 1 ? hnum(w[1]) : -1;
        if (want < 0 || want > NLANE)
            host_die("lanefill N: 0..96", n > 1 ? w[1] : "");
        for (int q = 0; q < NTP && lane_count(pats.lane) < want; q++)
            for (int p = 0; p < NPATT && lane_count(pats.lane) < want; p++)
                for (int u = 0; u < NTRK && lane_count(pats.lane) < want; u++) {
                    int l, lo, hi;
                    if (lane_find(pats.lane, u, p, q, 0) >= 0)
                        continue;                    /* (its lane is the script's: nothing of it is touched) */
                    l = lane_alloc(pats.lane, u, p, q, 0);
                    if (l < 0)
                        host_die("lanefill: the pool cannot hold that many", w[1]);
                    lock_range(u, q, &lo, &hi);
                    pats.lane[l].val[0] = (uint8_t)clampi(64, lo, hi);
                }
        if (lane_count(pats.lane) != want)
            host_die("lanefill: not that many lanes", w[1]);
    } else if (!strcmp(cmd, "pagefill")) {         /* pagefill N: step pages until N are in use (a test hook, as lanefill's:
                                                     * the pool at its full). Each pattern it fills is 256 steps long, so
                                                     * none of them is a page past a length the pool could take back; the
                                                     * script frees the quarter it needs with rawpg */
        int want = n > 1 ? hnum(w[1]) : -1;
        if (want < 0 || want > NPAGE)
            host_die("pagefill N: 0..80", n > 1 ? w[1] : "");
        for (int t = 0; t < NSEQT && pat_pages_free(&pats) > NPAGE - want; t++)
            for (int p = 0; p < NPATT && pat_pages_free(&pats) > NPAGE - want; p++)
                for (int q = 1; q < NQUART && pat_pages_free(&pats) > NPAGE - want; q++)
                    if (!pat_has(&pats.pat[t][p], q * PAGE_STEPS)) {
                        tp_len_set(&pats.pat[t][p], PAT_STEPS);
                        pat_stw(&pats, &pats.pat[t][p], q * PAGE_STEPS);
                    }
        if (pat_pages_free(&pats) != NPAGE - want)
            host_die("pagefill: not that many pages", w[1]);
    } else if (!strcmp(cmd, "pastesteal")) {        /* pastesteal N: pages taken after the paste's preflight, before its
                                                     * pages are reserved, on an empty pattern (a test hook: the
                                                     * interrupt's window) */
        if (n < 2 || hnum(w[1]) < 0 || hnum(w[1]) > NQUART)
            host_die("pastesteal N: 0..4", n > 1 ? w[1] : "");
        host_paste_steal = hnum(w[1]);
    } else if (!strcmp(cmd, "rawlane")) {          /* rawlane TRK PAT PARAM[/PAGE] V..: a lane written as it is,
                                                     * unchecked (a test hook: the bytes a bad store would hold, for
                                                     * patterns_clamp; numbers as C writes them; PAGE 1..4, 1 with none) */
        char *pg = n > 3 ? strchr(w[3], '/') : 0;
        lane_t *l = pats.lane;
        while (l < pats.lane + NLANE && l->used)
            l++;
        if (n < 4 || l == pats.lane + NLANE)
            host_die("rawlane TRK PAT PARAM V..: no lane left, or too few words", "");
        if (pg)
            *pg++ = 0;
        l->trk = (uint8_t)hnumx(w[1]);
        l->pat = (uint8_t)hnumx(w[2]);
        l->param = (uint16_t)hnumx(w[3]);
        for (k = 0; k < PAGE_STEPS; k++)
            l->val[k] = k + 4 < n ? (uint8_t)hnumx(w[k + 4]) : LOCK_NONE;
        l->gen++;
        l->used = (uint8_t)(pg ? 1 + (hnumx(pg) - 1) % NQUART : 1);
        lane_epoch++;
    } else if (!strcmp(cmd, "rawpg")) {            /* rawpg T PAT Q PAGE: a pattern's page number for quarter Q (1..4) as it is,
                                                     * unchecked (a test hook beside rawlane: what patterns_clamp drops) */
        tpat_t *tp = n > 4 ? pat_or_die(w[1], w[2]) : 0;
        if (!tp || hnum(w[3]) < 1 || hnum(w[3]) > NQUART)
            host_die("rawpg T PAT Q PAGE", "");
        tp->pg[hnum(w[3]) - 1] = (uint8_t)hnumx(w[4]);
    } else if (!strcmp(cmd, "pagetake")) {         /* pagetake T PAT Q: the pattern's quarter Q (2..4) takes a page, as a write
                                                     * past step 64 does (a test hook beside rawpg: a pool that runs out
                                                     * with 64-step patterns, for the undo's NO ROOM) */
        tpat_t *tp = n > 3 ? pat_or_die(w[1], w[2]) : 0;
        if (!tp || hnum(w[3]) < 2 || hnum(w[3]) > NQUART)
            host_die("pagetake T PAT Q: Q 2..4", "");
        pat_stw(&pats, tp, (hnum(w[3]) - 1) * PAGE_STEPS);
    } else if (!strcmp(cmd, "rawmodpat")) {        /* rawmodpat PAT LEN SCALE: a MOD pattern's two bytes as they are,
                                                     * unchecked (a test hook beside rawlane: what modpat refuses) */
        int pt = n > 3 ? hnum(w[1]) - 1 : -1;
        if (pt < 0 || pt >= NPATT)
            host_die("rawmodpat PAT LEN SCALE", "");
        pats.mod[pt].nst = (uint8_t)hnumx(w[2]);
        pats.mod[pt].scale = (uint8_t)hnumx(w[3]);
    } else if (!strcmp(cmd, "rawscenemod")) {      /* rawscenemod S V: a scene's MOD byte as it is, unchecked (a test
                                                     * hook beside rawlane: what scenemod refuses) */
        int sc = n > 2 ? hnum(w[1]) - 1 : -1;
        if (sc < 0 || sc >= NSCENE)
            host_die("rawscenemod S V", "");
        pats.scene_mod[sc] = (uint8_t)hnumx(w[2]);
    } else if (!strcmp(cmd, "rawscenepat")) {      /* (ours) rawscenepat S T V: scene S's pattern byte for track T as
                                                     * it is, unchecked (a test hook beside rawscenemod: what
                                                     * patterns_clamp keeps or refuses) */
        int sc = n > 3 ? hnum(w[1]) - 1 : -1, t = n > 3 ? hnum(w[2]) - 1 : -1;
        if (sc < 0 || sc >= NSCENE || t < 0 || t >= NSEQT)
            host_die("rawscenepat S T V", "");
        pats.scene[sc].pat[t] = (uint8_t)hnumx(w[3]);
    } else if (!strcmp(cmd, "pattlen")) {          /* pattlen N: the next save's PATT N bytes long in place of the
                                                     * struct's (a test hook: an older build's store, or one of a length
                                                     * no build knows; project.c SAVE_LEN), then forgotten */
        k = n > 1 ? hnum(w[1]) : 0;
        if (k < 1 || k > (int)RAW_LEN + 1)           /* (one past the struct: a length no build wrote, the byte after it read as data) */
            host_die("pattlen N: 1..the patterns' size + 1", n > 1 ? w[1] : "");
        host_pattlen = (uint32_t)k;
    } else if (!strcmp(cmd, "setglen")) {          /* setglen N: the next save's SETG packs each track's first N par bytes
                                                     * (a test hook beside pattlen: the track length an older build
                                                     * saved, TP_ME0 before landing 6b, TP_DFE0 before the drum
                                                     * filter envelope; or past NTP, a later build's, the ids past
                                                     * NTP 0; project.c settings_pack), then forgotten */
        k = n > 1 ? hnum(w[1]) : 0;
        if (k < 1 || k == NTP || k > NTP + NTP_DFE)
            host_die("setglen N: 1..NTP - 1 or NTP + 1..NTP + NTP_DFE", n > 1 ? w[1] : "");
        host_setglen = (uint32_t)k;
    } else if (!strcmp(cmd, "dirtymark")) {         /* dirtymark: the project marked dirty with no undo stage (a test
                                                     * hook: the undo guard's failing case, guard_unstaged.xy, which
                                                     * tests/host/scenario_run.sh must fail; no allowance kept) */
        dirty_ok = 0;
        mark_dirty();
    } else if (!strcmp(cmd, "scenedef")) {          /* scenedef N P1 .. P10 */
        int sc = hnum(w[1]) - 1;
        if (sc < 0 || sc >= NSCENE)
            host_die("no scene", w[1]);
        for (t = 0; t < NSEQT; t++)
            pats.scene[sc].pat[t] = (uint8_t)(n > 2 + t && w[2 + t][0] == '-' && t < NTRK ? PAT_NONE   /* ("-": none) */
                                              : n > 2 + t && hnum(w[2 + t]) > 0 ? (hnum(w[2 + t]) - 1) % NPATT : 0);
        pats.scene[sc].used = 1;
        pats.scene[sc].brain_key = seq.brain_key;
        pats.scene[sc].brain_scale = seq.brain_scale;
        pats.scene[sc].brain_deg = seq.brain_deg;       /* (the degree and the kit sounds muted too, as they stand:
                                                         * condscale, conddeg and kmute set them before. The panel
                                                         * never writes a scene's degree (the firmware only reads it:
                                                         * seq.c scene_read), so this stores what a player cannot
                                                         * make on it; the format and the unit's player take it) */
        for (k = 0; k < NKITM; k++)
            pats.scene[sc].kmute[k] = seq.kmute[k];
    } else if (!strcmp(cmd, "scenemute")) {         /* scenemute N MASK */
        int sc = hnum(w[1]) - 1;
        uint16_t m = 0;
        if (sc < 0 || sc >= NSCENE || n < 3)
            host_die("scenemute N MASK", "");
        for (t = 0; t <= MOD_BIT && w[2][t]; t++)
            if (w[2][t] == 'x')
                m |= (uint16_t)(1u << t);
        pats.scene[sc].mute = m;
    } else if (!strcmp(cmd, "track")) {             /* track N: track N picked, as ALGORITHM picks it (14: MOD) */
        t = n > 1 ? hnum(w[1]) - 1 : -1;
        if (t < 0 || t > AUX_MOD)
            host_die("track N (1..14)", "");
        track_select(t);
        run_ms(1);
    } else if (!strcmp(cmd, "scenemod")) {          /* scenemod N PAT|- */
        int sc = n > 1 ? hnum(w[1]) - 1 : -1, pt = n > 2 && strcmp(w[2], "-") ? hnum(w[2]) : 0;
        if (sc < 0 || sc >= NSCENE || n < 3 || pt < 0 || pt > NPATT)
            host_die("scenemod N PAT|-", "");
        pats.scene_mod[sc] = (uint8_t)pt;
    } else if (!strcmp(cmd, "modpat")) {            /* modpat PAT LEN [SCALE] */
        int pt = n > 1 ? hnum(w[1]) - 1 : -1;
        if (n < 3 || pt < 0 || pt >= NPATT || hnum(w[2]) < 1 || hnum(w[2]) > MOD_STEPS)
            host_die("modpat PAT LEN [SCALE]", "");
        md_len_set(&pats.mod[pt], hnum(w[2]));
        if (n > 3) {
            for (k = TS_1; k < NTS && strcmp(w[3], SC[k]); k++)
                ;
            if (k == NTS)
                host_die("no MOD scale (1 2 3 4 5 6 8 16)", w[3]);
            pats.mod[pt].scale = (uint8_t)k;
        }
    } else if (!strcmp(cmd, "modlane")) {           /* modlane PAT TARGET PARAM SHAPE: step, linear (or glide),
                                                     * ease_in, ease_out, smooth */
        static const char *const SH[NLS] = {"step", "linear", "ease_in", "ease_out", "smooth"};
        int pt = n > 1 ? hnum(w[1]) - 1 : -1, tg, pm, l, sh = -1;
        for (int i = 0; n >= 5 && i < NLS; i++)
            if (!strcmp(w[4], SH[i]))
                sh = i;
        if (n >= 5 && !strcmp(w[4], "glide"))
            sh = LS_LINEAR;
        if (n < 5 || pt < 0 || pt >= NPATT || sh < 0)
            host_die("modlane PAT TARGET PARAM step|linear|glide|ease_in|ease_out|smooth", "");
        mod_target(w[2], w[3], &tg, &pm);
        l = mod_lane_add(pats.lane, pt, tg, pm, sh);
        if (l < 0)
            host_die(l == -2 ? "eight lanes a MOD pattern" : "the lanes are full", "");
        pats.lane[l].pat = (uint8_t)(pt | lane_shape_bits(sh));
    } else if (!strcmp(cmd, "modval")) {            /* modval PAT TARGET PARAM S V [S V ...] */
        int pt = n > 1 ? hnum(w[1]) - 1 : -1, tg, pm, l;
        if (n < 6 || pt < 0 || pt >= NPATT)
            host_die("modval PAT TARGET PARAM S V ..", "");
        mod_target(w[2], w[3], &tg, &pm);
        if ((l = mod_lane_find(pats.lane, pt, tg, pm)) < 0)
            host_die("no such MOD lane (modlane first)", plat_host_line);
        for (int i = 4; i + 1 < n; i += 2) {
            int st = hnum(w[i]) - 1;
            int j;
            if (st < 0 || st >= MOD_STEPS)
                host_die("no step", w[i]);
            j = mod_lane_pgw(pats.lane, l, st);      /* (its page's lane) */
            if (j < 0)
                host_die("the lanes are full", "");
            pats.lane[j].val[LV(st)] = !strcmp(w[i + 1], "-") ? LOCK_NONE
                                 : (uint8_t)(tg == MODT_MST ? mst_value(pm, w[i + 1]) : value_of(tg, pm, w[i + 1]));
        }
    } else if (!strcmp(cmd, "modtargets")) {        /* modtargets T|mst: each parameter of track T's (or the
                                                     * master's) as MOD takes it, a line each, "mt P OK PLACE PAGE
                                                     * KNOB LO HI LIST KEY NAME": mod_target_ok; the page mod_locate
                                                     * finds it on (its place among mod_pages, the page's number, the
                                                     * knob; -1 none: a kit key's on the key shown as its own); mod_lo,
                                                     * mod_hi; whether the knob is a list (an instrument's PK_NAMES: a
                                                     * choice); the word a script names it by (the master's MN,
                                                     * mlive.KEY; a track's number); mod_tgt_name
                                                     * (tests/host/mod_targets_test.py). Prints, marks nothing */
        const int tg = n > 1 && !strcmp(w[1], "mst") ? MODT_MST : n > 1 ? hnum(w[1]) - 1 : -1;
        const uint8_t keep = ui.in.dsound;
        if (tg != MODT_MST && (tg < 0 || tg >= NALLTRK))
            host_die("modtargets T|mst", n > 1 ? w[1] : "");
        for (int p = 0; p < (tg == MODT_MST ? NMS : NTP); p++) {
            int pi = -1, pg = -1, k;
            char nm[48];
            if (tg < NTRK && tp_dkey(p) >= 0)
                ui.in.dsound = (uint8_t)tp_dkey(p);
            k = mod_locate(tg, p, &pi, &pg);
            ui.in.dsound = keep;
            nm[0] = 0;
            mod_tgt_name(tg, p, nm);
            printf("mt %d %d %d %d %d %d %d %d ", p, mod_target_ok(tg, p), pi, k < 0 ? -1 : pg, k, mod_lo(tg, p),
                   mod_hi(tg, p), tg < NTRK && tp_info_par(p, proj.trk[tg].par)->kind == PK_NAMES);
            if (tg == MODT_MST)
                printf("%s %s\n", MN[p], nm);
            else
                printf("%d %s\n", p, nm);
        }
    } else if (!strcmp(cmd, "kmute")) {             /* kmute K [SOUND ..|none]: kit K's (1..) sounds muted as the scene
                                                     * holds them (Arrange's black keys; expect kmuteK); scenedef N stores */
        k = n > 1 ? hnum(w[1]) - 1 : -1;
        if (k < 0 || k >= NKITM)
            host_die("kmute K [SOUND ..|none]", n > 1 ? w[1] : "");
        seq.kmute[k] = sounds_mask(w, n, 2);        /* (the live state only: the current scene's own is left, as scenedef
                                                     * N is how a score writes scene N) */
        run_ms(1);
    } else if (!strcmp(cmd, "mix")) {               /* mix T on|mute|wet (or 0 1 2): track T's channel at the mixer
                                                     * (the Mix page's tap; saved in MIXR; expect mixT) */
        t = n > 1 ? hnum(w[1]) - 1 : -1;
        k = n > 2 ? (isnum(w[2]) ? hnum(w[2]) : ieq(w[2], "on") ? MIX_ON : ieq(w[2], "mute") ? MIX_MUTE
                     : ieq(w[2], "wet") ? MIX_WET : -1) : -1;
        if (t < 0 || t >= NTRK || k < 0 || k > MIX_WET)
            host_die("mix T on|mute|wet", n > 2 ? w[2] : "");
        mix_put(t, k);
        run_ms(1);
    } else if (!strcmp(cmd, "mixk")) {              /* mixk T [SOUND ..|none]: kit T's keys muted at the mixer (the kit's
                                                     * black key held + white keys; saved in MIXR; expect mixkT) */
        const uint16_t m = sounds_mask(w, n, 2);
        t = n > 1 ? hnum(w[1]) - 1 : -1;
        if (t < 0 || t >= NTRK)
            host_die("mixk T [SOUND ..|none]", n > 1 ? w[1] : "");
        undo_aside();
        proj.mixk[t][0] = (uint8_t)m;
        proj.mixk[t][1] = (uint8_t)(m >> 8);
        mark_dirty();
        run_ms(1);
    } else if (!strcmp(cmd, "solo")) {              /* solo T [T ..]|none: the tracks soloed at the mixer (a hold; the
                                                     * others muted there; not saved: expect solo) */
        solo_end();
        for (int i = 1; i < n && !ieq(w[i], "none"); i++) {
            t = hnum(w[i]) - 1;
            if (t < 0 || t >= NTRK)
                host_die("solo T [T ..]|none", w[i]);
            solo_begin(t);
        }
        run_ms(1);
    } else if (!strcmp(cmd, "condscale")) {         /* condscale NAME|N: the conductor's scale (major minor ..; the
                                                     * BRAIN track's e3; scenedef stores it; expect condscale) */
        for (k = 0; n > 1 && k < NBS && !ieq(w[1], str(nm_at(BS_NAME, k))); k++)
            ;
        if (n > 1 && k == NBS && isnum(w[1]))
            k = hnum(w[1]) < 0 ? NBS : hnum(w[1]);
        if (n < 2 || k < 0 || k >= NBS)
            host_die("no conductor scale", n > 1 ? w[1] : "");
        {
            const uint8_t was = pats.scene[cur_scene()].brain_scale;   /* (apply_brain writes the current scene's key and
                                                     * scale: this sets the live state, scenedef N writes scene N) */
            set_tp(AUX_BRAIN, TP_E3, k);
            run_ms(1);
            pats.scene[cur_scene()].brain_scale = was;
        }
    } else if (!strcmp(cmd, "conddeg")) {           /* conddeg D: the conductor's degree (the chord's root D scale
                                                     * steps from the tonic, -64..63; scenedef stores it; expect
                                                     * conddeg) */
        const uint16_t mask = BRAIN_SCALE[seq.brain_scale < NBS ? seq.brain_scale : BS_MAJOR];
        const int len = __builtin_popcount(mask & 0xFFFu), d = n > 1 ? hnum(w[1]) : 0;
        int oct, idx, semi = 0, note;
        if (n < 2 || !isnum(w[1]) || len < 1)
            host_die("conddeg D", n > 1 ? w[1] : "");
        oct = d >= 0 ? d / len : -((-d + len - 1) / len);
        idx = d - oct * len;
        for (int b = 0, seen = 0; b < 12; b++)
            if ((mask >> b & 1u) && seen++ == idx)
                semi = b;
        note = 60 + seq.brain_key + oct * 12 + semi;
        engine_brain_key(note, 1);                  /* (a chord key's root: the engine sets the degree it stands for) */
        run_ms(1);
        engine_brain_key(note, 0);
        run_ms(1);
    } else if (!strcmp(cmd, "quant")) {             /* quant T PAT PCT: the pattern's live record quantise 0..100 */
        tpat_t *tp = pat_or_die(w[1], w[2]);
        if (n < 4)
            host_die("quant T PAT PCT", "");
        tp->quant = (uint8_t)clampi(hnum(w[3]), 0, 100);
    } else if (!strcmp(cmd, "metronome")) {         /* metronome off|rec|on (or 0..2): Setup's CLICK, saved with the project */
        k = n > 1 ? (isnum(w[1]) ? hnum(w[1]) : ieq(w[1], "off") ? 0 : ieq(w[1], "rec") ? 1 : ieq(w[1], "on") ? 2 : -1)
                  : -1;
        if (k < 0 || k > 2)
            host_die("metronome off|rec|on", n > 1 ? w[1] : "");
        proj.metronome = (uint8_t)k;
        engine_metronome(k);
        dirty_allow();                           /* a setting: undo leaves it out (as the page's own change, which
                                                  * allows it) */
        mark_dirty();
        run_ms(1);
    } else if (!strcmp(cmd, "countin")) {           /* countin off|1|2|note (0..3): the count-in before a take */
        k = n > 1 ? (ieq(w[1], "off") ? 0 : ieq(w[1], "note") ? 3 : isnum(w[1]) ? hnum(w[1]) : -1) : -1;
        if (k < 0 || k >= NCIN)
            host_die("countin off|1|2|note", n > 1 ? w[1] : "");
        proj.rsv[0] = (uint8_t)k;
        dirty_allow();                           /* a setting: undo leaves it out (as the page's own change, which
                                                  * allows it) */
        mark_dirty();
    } else if (!strcmp(cmd, "recmode")) {           /* recmode auto|overdub|replace|extend: REC's mode (the project's
                                                     * bits in rsv[2] and rsv[3]: rec_mode; expect recmode) */
        static const char *const RM[NRECMODE] = {"auto", "overdub", "replace", "extend"};
        int m = -1;
        for (int i = 0; n > 1 && i < NRECMODE; i++)
            if (ieq(w[1], RM[i]))
                m = i;
        if (m < 0)
            host_die("recmode auto|overdub|replace|extend", n > 1 ? w[1] : "");
        rec_mode_set(m);
        seq.rec_auto = (uint8_t)(m == 0);
        seq.rec_replace = (uint8_t)(m == 2);
        seq.rec_extend = (uint8_t)(m == 3);
        dirty_allow();                           /* a setting: undo leaves it out (as the page's own change, which
                                                  * allows it) */
        mark_dirty();
    } else if (!strcmp(cmd, "sceneat")) {           /* sceneat bar|2|4|end: where a scene's key waits (the project's flag in
                                                     * rsv[2]; expect sceneat) */
        if (n < 2 || !(ieq(w[1], "bar") || ieq(w[1], "2") || ieq(w[1], "4") || ieq(w[1], "end")))
            host_die("sceneat bar|2|4|end", n > 1 ? w[1] : "");
        proj_flag(SCENES_AT_END, ieq(w[1], "end") || ieq(w[1], "4"));
        proj.rsv[3] = (uint8_t)((proj.rsv[3] & ~SCENES_AT_BARS) | (ieq(w[1], "2") || ieq(w[1], "4") ? SCENES_AT_BARS : 0u));
        dirty_allow();                           /* a setting: undo leaves it out (as the page's own change, which
                                                  * allows it) */
        mark_dirty();
    } else if (!strcmp(cmd, "song")) {              /* song S:R ... */
        pats.song.len = 0;
        for (int i = 1; i < n && pats.song.len < NSONG; i++) {
            int sc = hnumpre(w[i]) - 1, r = strchr(w[i], ':') ? hnumpre(strchr(w[i], ':') + 1) : 1;
            if (sc < 0 || sc >= NSCENE || r < 1 || r > SONG_BARS)
                host_die("a song slot is S:R (scene 1..32, 1..64 bars)", w[i]);
            pats.song.slot[pats.song.len].scene = (uint8_t)sc;
            pats.song.slot[pats.song.len].rise = 0;
            slot_tail_set(&pats.song.slot[pats.song.len], 0);
            pats.song.slot[pats.song.len++].rep = (uint8_t)r;
        }
    } else if (!strcmp(cmd, "riser")) {             /* riser SLOT RISE TAIL: a riser at the end of song slot SLOT (from 1): RISE
                                                     * 0 off, 1, 2, 4 (bars); TAIL cut, beat, bar, 2bars */
        static const char *const TN[NTAIL] = {"cut", "beat", "bar", "2bars"};
        int k = n > 1 ? hnum(w[1]) - 1 : -1, b = n > 2 ? hnum(w[2]) : -1, tl = -1;
        for (int i = 0; n > 3 && i < NTAIL; i++)
            if (ieq(w[3], TN[i]))
                tl = i;
        if (n < 3 || k < 0 || k >= pats.song.len || (b != 0 && b != 1 && b != 2 && b != 4) || (n > 3 && tl < 0))
            host_die("riser SLOT 0|1|2|4 [cut|beat|bar|2bars]", "");
        pats.song.slot[k].rise = (uint8_t)(b == 4 ? 3 : b);
        slot_tail_set(&pats.song.slot[k], tl < 0 ? 0 : tl);
    } else if (!strcmp(cmd, "songcut")) {           /* songcut SLOT 0..3: the cut at the end of song slot SLOT (from 1): off, 1, 2 beats, a bar */
        int k = n > 2 ? hnum(w[1]) - 1 : -1;
        if (k < 0 || k >= pats.song.len || pats.song.slot[k].rise || hnum(w[2]) < 0 || hnum(w[2]) >= NCUT)
            host_die("songcut SLOT 0..3 (a slot without a riser)", "");
        slot_tail_set(&pats.song.slot[k], hnum(w[2]));
    } else if (!strcmp(cmd, "songold")) {           /* the song as before SONG_ENDS (song_ends): a slot's riser leads into it; turned at the load */
        pats.song.ends = 0;
    } else if (!strcmp(cmd, "songloop"))
        pats.song.loop = (uint8_t)(hnum(w[1]) != 0);
    else if (!strcmp(cmd, "meter") && n > 1 && strchr(w[1], '/')) {   /* meter N/D: the time signature's byte as the
                                                     * list writes it for the sequencer, no fit (a score gives its own
                                                     * lengths); meter MS below is the load model's */
        for (k = 0; k < NMETER && strcmp(w[1], METER_TXT[k]); k++)
            ;
        if (k == NMETER)
            host_die("meter N/D: 4/4 3/4 5/4 6/4 7/4 6/8 7/8 12/8", w[1]);
        pats.song.meter = (uint8_t)k;
    } else if (!strcmp(cmd, "rawmeter")) {         /* rawmeter V: the byte as it is, unchecked (a test hook beside
                                                     * rawscenemod: what patterns_clamp refuses) */
        if (n < 2)
            host_die("rawmeter V", "");
        pats.song.meter = (uint8_t)hnumx(w[1]);
    }
    else if (!strcmp(cmd, "mst")) {                 /* mst NAME VALUE (MN: the knobs, then pumpby, release, accent,
                                                     * level: the out page's list) */
        for (k = 0; k < NMS && !ieq(w[1], MN[k]); k++)
            ;
        if (k == NMS || n < 3)
            host_die("no master knob", w[1]);
        proj.master[k] = (uint8_t)mst_value(k, w[2]);
        engine_master(k, proj.master[k]);
        mst_override();
        run_ms(1);
    } else if (!strcmp(cmd, "groove")) {
        for (k = 0; k < NGROOVE && !ieq(w[1], str(nm_at(GR_NAME, k))); k++)
            ;
        if (k == NGROOVE)
            host_die("no groove", w[1]);
        set_groove_type(k);
    } else if (!strcmp(cmd, "play")) {              /* play T NOTE on|off [VEL] */
        if (n < 4)
            host_die("play T NOTE on|off [VEL]", "");
        engine_key(hnum(w[1]) - 1, note_of(w[2]), !strcmp(w[3], "on"), n > 4 ? hnum(w[4]) : 100);
        run_ms(1);
    } else if (!strcmp(cmd, "poison") || !strcmp(cmd, "blow")) {   /* poison T / blow T: track T's highest-index
                                                     * sounding voice faults (synth_host_poison / synth_host_blow) */
        int vi, t = n > 1 ? hnum(w[1]) - 1 : -1;
        for (vi = NVOICE - 1; vi >= 0 && synth_host_voice_trk(SY, vi) != t; vi--)
            ;
        if (vi < 0)
            host_die("no sounding voice on that track", n > 1 ? w[1] : "");
        (!strcmp(cmd, "poison") ? synth_host_poison : synth_host_blow)(SY, vi);
        run_ms(1);
    } else if (!strcmp(cmd, "ccburst")) {           /* ccburst N S D1 D2 */
        if (n < 5)
            host_die("ccburst N S D1 D2", "");
        for (k = 0; k < hnum(w[1]); k++)
            midi_in(0xBu | (0xB0u | CH_MASTER) << 8 | 119u << 16 | (uint32_t)(k & 127) << 24);
        {
            const uint32_t s = (uint32_t)hnumx(w[2]);
            midi_in(s >> 4 | s << 8 | (uint32_t)hnumx(w[3]) << 16 | (uint32_t)hnumx(w[4]) << 24);
        }
        run_ms(1);
    } else if (!strcmp(cmd, "throw")) {             /* throw NAME on|off perc|mel [T]: HOME + its key */
        int fx;
        for (k = 0; k < NPUNCH && !ieq(w[1], str(nm_at(PUNCH_NAME, k))); k++)
            ;
        if (k == NPUNCH || n < 4)
            host_die("throw NAME on|off perc|mel [T]", w[1]);
        fx = k + (!strcmp(w[3], "mel") ? PX_MEL : 0);
        engine_punch(fx, !strcmp(w[2], "on"), n > 4 ? hnum(w[4]) - 1 : -1);
        run_ms(1);
    } else if (!strcmp(cmd, "bars")) {              /* on the sequencer's sixteenths while it plays: no drift */
        static uint32_t mark, base, last;           /* (base: the sixteenths before a loop's jumps back, which start
                                                     * step_tick again: the count goes on across them) */
        uint32_t bar = seq_bar_six(&pats), six = (uint32_t)(hflt(w[1]) * (double)bar + 0.5), guard = 0;
        if (!seq.playing) {
            run_ms((uint32_t)(hflt(w[1]) * (double)bar * 15000.0 / seq_tempo(&seq) + 0.5));
            mark = base = last = 0;
        } else {
            if (seq.step_tick < last && seq.cl_on)
                base += last + 1u;
            else if (seq.step_tick < last || base + seq.step_tick + 1u < mark)   /* (started again) */
                mark = base = 0;
            last = seq.step_tick;
            mark += six;
            while (seq.playing && base + seq.step_tick < mark && guard++ < 600000u) {
                run_ms(1);
                if (seq.step_tick < last && seq.cl_on)   /* (the loop's jump: its tick 0 is the one after last) */
                    base += last + 1u;
                last = seq.step_tick;
            }
        }
    }
    else if (!strcmp(cmd, "work"))                     /* work: the blocks' work since the last (LOOM_WORK=1) */
        work_print();
    else if (!strcmp(cmd, "inssides")) {               /* inssides: autowah's, univibe's and rat's calls and frames, the pair
                                                       * once against each side, since the last (efx_ins.h) */
        static const uint8_t ROW[3] = {EF_AUTOWAH, EF_UNIVIBE, EF_RAT};
        for (int i = 0; i < 3; i++) {
            const uint32_t(*c)[2] = efx_ins_host_sides[ROW[i]];
            printf("inssides %s once %u %u twice %u %u\n", str(TXT(EFX[ROW[i]].name)), (unsigned)c[0][0], (unsigned)c[0][1],
                   (unsigned)c[1][0], (unsigned)c[1][1]);
        }
        memset(efx_ins_host_sides, 0, sizeof efx_ins_host_sides);
    }
    else if (!strcmp(cmd, "seqbench"))                 /* seqbench BARS [FILE]: the sequencer alone (LOOM_WORK=1) */
        seq_bench(n > 1 ? hnum(w[1]) : 64, n > 2 ? w[2] : 0);
    else if (!strcmp(cmd, "seqfire"))                  /* seqfire N [SIXTEENTH]: one firing call, replayed N times */
        seq_fire(n > 1 ? hnum(w[1]) : 1000, n > 2 ? hnum(w[2]) : 1);
    else if (!strcmp(cmd, "stats")) {
        if (n > 1 && !strcmp(w[1], "reset")) {     /* (quietly) */
            st_ms = st_syn = st_drum = st_hi_ms = 0;
            st_load = st_load_sum = 0.0f;
            st_guard0 = eng_guard_count;
            st_steals0 = synth_load_steals;
            mst_override();
        } else
            stats_print();
    } else
        return 0;
    return 1;
}

static int host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d)
{
    if (song_cmd(cmd))
        return 1;
    if (!strcmp(cmd, "expect"))
        return expect_more(a, b, c, d);
    if (!strcmp(cmd, "audioto")) {                  /* audioto fm1|bt|usb: the choice at once (no settle), as the knob's rest */
        at_shown = -1;
        audio_to_set(!strcmp(a, "fm1") ? AT_FM1 : !strcmp(a, "bt") ? AT_BT : AT_USB);
        return 1;
    }
    if (!strcmp(cmd, "devbits")) {                  /* devbits R2 R3: rsv[2]'s BT_AUDIO_ON and rsv[3]'s AUDIO_FM1 from 0 / 1 (an
                                                     * old store's bits, for the tests of how they read) */
        proj_flag(BT_AUDIO_ON, hnum(a) != 0);
        proj.rsv[3] = (uint8_t)(hnum(b) ? proj.rsv[3] | AUDIO_FM1 : proj.rsv[3] & ~AUDIO_FM1);
        return 1;
    }
#if !FM1B_BT_AUDIO
    if (!strcmp(cmd, "bta")) {                      /* bta drop|off|on: the stand-in's link lost, the radio switched off from
                                                     * outside (the remote bta), or on (the remote's, with or without the block) */
        if (!strcmp(a, "drop"))
            sim_bta_drop();
        else if (!strcmp(a, "off"))
            sim_bta_off();
        else if (!strcmp(a, "on"))
            sim_bta_on(1);
        else
            host_die("bta: drop, off or on", a);
        return 1;
    }
    if (!strcmp(cmd, "btknown")) {                 /* btknown NAME [NAME]: the stand-in's remembered devices (the store's)
                                                     * as a unit's are, the last one first; none without a name */
        sim_bta_remember(a, b);
        return 1;
    }
#endif
    if (!strcmp(cmd, "tkclear")) {                  /* a miss provoked on purpose, after its expect: not a failure */
        tk_miss = 0;
        return 1;
    }
    if (!strcmp(cmd, "tkfreeze") || !strcmp(cmd, "tkthaw")) {   /* the keys' prediction held as it is / made again
                                                     * (input runs every ms here: only a freeze makes one stale) */
        tk_frozen = cmd[2] == 'f';
        return 1;
    }
    if (!strcmp(cmd, "splash")) {                   /* splash SEED: the pluck splash as power-on starts it, its emblem
                                                     * that seed's (the device's: from the first frame's tick count) */
        sp_seed = hnumu(a);
        app_splash();
        return 1;
    }
    if (!strcmp(cmd, "rowval") || !strcmp(cmd, "norow")) {   /* rowval NAME = VALUE: the open list's row NAME shows
                                                               * VALUE; norow NAME: the list has no row NAME */
        int val = cmd[0] == 'r';
        const char *nm = plat_host_line + (val ? 6 : 5), *eq;
        size_t l, vl = 0;
        while (*nm == ' ')
            nm++;
        eq = val ? strstr(nm, " = ") : 0;
        l = eq ? (size_t)(eq - nm) : strcspn(nm, "\r\n");
        while (l && nm[l - 1] == ' ')
            l--;
        if (eq)
            vl = strcspn(eq + 3, "\r\n");
        {
            const int keep = lst.sub, r = host_row_find(nm, l, 0, 0);   /* (in a submenu too; the list left as it was) */
            if (r >= 0) {
                int bad = !val || strlen(lst.row[r].val) != vl || strncmp(lst.row[r].val, eq + 3, vl);
                printf("%s %s %.*s: \"%s\"\n", bad ? "FAIL" : "  ok", cmd, (int)l, nm, lst.row[r].val);
                host_fails += bad;
                lst.sub = (uint8_t)keep;
                list_build();
                return 1;
            }
        }
        printf("%s %s %.*s: not in the list\n", val ? "FAIL" : "  ok", cmd, (int)l, nm);
        host_fails += val;
        return 1;
    }
    if (!strcmp(cmd, "row")) {                      /* row NAME: the open list's row of that name picked (as SELECT
                                                     * would: remembered), whatever the order; none: a failure */
        const char *nm = plat_host_line + 3;
        size_t l;
        while (*nm == ' ')
            nm++;
        l = strcspn(nm, "\r\n");
        while (l && nm[l - 1] == ' ')
            l--;
        {
            const int sub_was = lst.sub, r = host_row_find(nm, l, 0, 1);   /* (into the submenu that has it, as SEL on
                                                                       * its rows would go) */
            if (r >= 0) {
                if (lst.sub != sub_was)
                    lst.sel = lst.top = 0;
                list_move(r - lst.sel);
                sp_in_t = plat_ms();                 /* (as a turn of SELECT: the reader says the row) */
                run_ms(80);
                return 1;
            }
        }
        printf("  FAIL row %.*s: not in the list%s\n", (int)l, nm, lst.open ? "" : " (no list open)");
        host_fails++;
        return 1;
    }
    if (!strcmp(cmd, "passkey")) {                  /* passkey N: a pairing waits for code N to be typed (-1 none) */
        sim_passkey = hnum(a);
        run_ms(1);
    } else if (!strcmp(cmd, "bandkeep")) {          /* bandkeep MASK: the tracks Band shows as kept (bit t - 1) */
        band_keep = (uint8_t)hnum(a);
    } else if (!strcmp(cmd, "param")) {             /* param T P V */
        int t = hnum(a) - 1, p = param_of(b), v;
        if (t < 0 || t >= NALLTRK || p < 0 || p >= NTP) {
            printf("no param %s %s\n", a, b);
            exit(2);
        }
        if (fx_word_track(t, p, c)) {               /* an effect by name: as knob, the two bytes (not the pick's index) */
            fx_word_set(t, c);
        } else {
            /* a number is the byte as it stands (a list may name "0" at another place: pm's x1); else a word the
             * parameter's list names, as knob reads it */
            v = isnum(c) ? hnum(c) : value_of(t, p, c);
            if (v < 0 || v > 255)                   /* (the byte it is stored in) */
                host_die("param: out of range 0..255", c);
            proj.trk[t].par[p] = (uint8_t)v;
            engine_set(t, p, v);
        }
        run_ms(1);
    } else if (!strcmp(cmd, "storefail"))            /* storefail N: the next Nth store save fails (a torn save cut at
                                                      * an object boundary); 0 clears */
        storefail_n = hnum(a) > 0 ? hnum(a) : 0;
    else if (!strcmp(cmd, "storeroom")) {          /* storeroom N: N sectors free in the store's pool; -1 no pool (as at
                                                     * the start) */
        extern int host_store_room;
        host_store_room = hnum(a);
    } else if (!strcmp(cmd, "paramfill")) {         /* paramfill SEED: every track's every parameter of the project's
                                                     * saved image pseudo-random (a test hook: a project near the
                                                     * settings section's capacity, which a real one reaches only at the
                                                     * ceiling; proj_par, the engine's, is left as it is) */
        uint32_t r = (uint32_t)hnum(a) * 2654435761u + 1u;
        for (int t = 0; t < NALLTRK; t++)
            for (int p = 0; p < NTP; p++) {
                r ^= r << 13, r ^= r >> 17, r ^= r << 5;
                proj.trk[t].par[p] = (uint8_t)r;
            }
        run_ms(1);
    } else if (!strcmp(cmd, "meter"))               /* meter MS: the model's load over MS ms */
        meter_run((uint32_t)hnum(a));
    else if (!strcmp(cmd, "load"))
        load_force = hnum(a);
    else if (!strcmp(cmd, "ring"))                  /* ring N: as fm1-base's audio_ring reports it, N spare blocks at
                                                     * the takes (0: the ring ran dry), -1 none (the default) */
        ring_force = hnum(a);
    else if (!strcmp(cmd, "steps"))
        steps_print(hnum(a), hnum(b));
    else if (!strcmp(cmd, "takelost"))              /* takelost: a take wrote more in a frame than its ring holds (seq.h
                                                     * TK_RING; a test hook: a script's keys come a frame apart) */
        seq.tk_lost = seq.note_dirty = 1;
    else if (!strcmp(cmd, "undostats")) {           /* (local fork) undostats: the undo history's stages, bytes, largest */
        int d, u;
        uint32_t used, big;
        uh_stats(&d, &u, &used, &big);
        printf("undo: done %d undone %d used %u of %u largest %u\n", d, u, (unsigned)used, (unsigned)UH_BYTES,
               (unsigned)big);
    }
    else if (!strcmp(cmd, "weavesteps")) {          /* weavesteps PAT: the WEAVE track's pattern: each step's tracks, length */
        const wvpat_t *wp = &pats.weave[(hnum(a) - 1) & (NPATT - 1)];
        printf("  weave pattern %d: %d sixteenths\n", hnum(a), wp->len);
        for (int s2 = 0; s2 < WV_NSTEP; s2++)
            if (wv_mask(&wp->st[s2]))
                printf("    %2d: tracks 0x%03x len %d\n", s2 + 1, (unsigned)wv_mask(&wp->st[s2]), wp->st[s2].len);
    }
    else if (!strcmp(cmd, "step")) {                /* step T PAT S NOTE [VEL] */
        char e[16] = {0};
        tpat_t *tp = pat_of(hnum(a), hnum(b));
        int s = hnum(c) - 1, note = hnum(d), vel;
        sscanf(plat_host_line, "%*s %*s %*s %*s %*s %15s", e);
        vel = e[0] ? hnum(e) : 100;
        if (!tp || s < 0 || s >= NSTEP) {
            printf("no step %s %s %s\n", a, b, c);
            exit(2);
        }
        if (note <= 0) {
            memset(pat_stw(&pats, tp, s), 0, sizeof(step_t));
        } else {
            uint8_t n1 = (uint8_t)note;
            if (host_kit(hnum(a) - 1)) {             /* a kit track: the sound note on the step, alone */
                kit_set(pat_stw(&pats, tp, s), 0);
                kit_add(pat_stw(&pats, tp, s), note);
                pat_stw(&pats, tp, s)->vel = (uint8_t)vel;
            } else
                step_set_notes(pat_stw(&pats, tp, s), &n1, 1, vel);
        }
    } else if (!strcmp(cmd, "chord")) {             /* chord T PAT S LEN N1 N2 [N3 [N4]]: notes on one step */
        char w[4][16] = {{0}};
        tpat_t *tp = pat_of(hnum(a), hnum(b));
        int s = hnum(c) - 1, n = 0;
        uint8_t notes[SN];
        sscanf(plat_host_line, "%*s %*s %*s %*s %*s %15s %15s %15s %15s", w[0], w[1], w[2], w[3]);
        for (int i = 0; i < SN; i++)
            if (w[i][0] && hnum(w[i]) > 0)
                notes[n++] = (uint8_t)hnum(w[i]);
        if (!tp || s < 0 || s >= NSTEP || !n) {
            printf("no step %s %s %s\n", a, b, c);
            exit(2);
        }
        step_set_notes(pat_stw(&pats, tp, s), notes, n, 90);
        pat_stw(&pats, tp, s)->len = (uint8_t)hnum(d);
    } else if (!strcmp(cmd, "scene"))
        engine_scene((hnum(a) - 1) & (NSCENE - 1), 0);
    else if (!strcmp(cmd, "punch")) {               /* punch KEY on|off: through the key's punch bit, on the group */
        int fx = punch_of_key(key_of(a));
        if (fx < 0) {
            printf("key %s has no punch-in fx\n", a);
            exit(2);
        }
        engine_punch(fx, !strcmp(b, "on"), -1);
        run_ms(1);
    } else if (!strcmp(cmd, "brainkey")) {          /* brainkey NOTE on|off */
        engine_brain_key(hnum(a), !strcmp(b, "on"));
        run_ms(1);
    } else if (!strcmp(cmd, "bpm"))
        set_tempo_x10((int)(hflt(a) * 10.0 + 0.5));     /* the project's tempo (saved with it), as SELECT turns it */
    else if (!strcmp(cmd, "forget"))               /* the page each button but GLO remembers (ui.pg_last) */
        memset(ui.pg_last, 0, G_GLO);
    else if (!strcmp(cmd, "projnew"))              /* as Setup's NEW PROJECT */
        do_new_proj();
    else if (!strcmp(cmd, "blank")) {              /* seven pianos and the kit, no band: what a scenario that sets up its
                                                     * own tracks starts from, so the recipe's bands cannot move it */
        project_blank();
        after_load();
        ui.dirty = 0;
        band_last = -1;
    }
    else if (!strcmp(cmd, "bandnew")) {            /* bandnew NAME|K: a new project as that band (tools/bands.py's
                                                     * name, or its place from 0: a test pins a name, so a reorder of
                                                     * the recipe cannot move it) */
        int b = isnum(a) ? hnum(a) : -1;
        for (int k = 0; b < 0 && k < NPROJ_BANDS_ALL; k++)
            if (!strcmp(a, PROJ_BANDS[k].name))
                b = k;
        if (b < 0 || b >= NPROJ_BANDS_ALL)
            host_die("no band", a);
        new_proj_band(b);
    }
    else if (!strcmp(cmd, "ccreset"))              /* the CCs-out count from 0 (expect ccouts) */
        cc_out_n = 0;
    else if (!strcmp(cmd, "picreset"))             /* the wavetable picture's redraw count from 0 (expect picdraws) */
        wt_pic_draws = 0;
    else if (!strcmp(cmd, "mainreset"))            /* the main band's clears from 0 (expect maindraws, bandlooks) */
        main_draws = band_looks = 0;
    else if (!strcmp(cmd, "bandstep"))             /* bandstep 1|0: every playhead moved by one between a banded
                                                    * draw's passes, as the render can (expect bandsmoved) */
        gfx_mid_draw = hnum(a) ? host_band_step : 0;
    else if (!strcmp(cmd, "movedreset"))           /* the banded draws that saw their state move, from 0 */
        gfx_moved = 0;
    else if (!strcmp(cmd, "cellcheck"))            /* cellcheck 1|0: the playhead's cells against the page drawn whole */
        cell_check_on = hnum(a) != 0, cell_bad = cell_checks = 0;
    else if (!strcmp(cmd, "cellreset"))            /* the cells the playhead's path drew, from 0 (expect celldraws) */
        cell_draws = 0;
    else if (!strcmp(cmd, "mvreset"))              /* (ours) MOD VIEW's takes from 0 (expect mvtakes) */
        mv_takes = 0;
    else if (!strcmp(cmd, "arlreset"))             /* the arp's lights from 0 (expect arlights) */
        pl_lights = 0;
    else if (!strcmp(cmd, "efxclearsreset"))       /* the effects pool's clear-step count from 0 (expect efxclears) */
        efx_host_clear_reset();
    else if (!strcmp(cmd, "picbetween")) {         /* picbetween PARAM VALUE: a lock's new value landing between two
                                                    * slices of one banded draw (a lane's step changing inside a frame),
                                                    * and staying; -1: off. The frames picture must draw one moment's
                                                    * values in every slice, so its crop is the value's own picture */
        int bp = !strcmp(a, "-1") || !strcmp(a, "none") ? -1 : param_of(a);
        if (bp >= NTP || (bp < 0 && strcmp(a, "-1") && strcmp(a, "none")))
            host_die("no parameter", a);
        wt_between_p = bp;
        wt_between_v = bp < 0 ? 0 : hnum(b);          /* (off: no value is asked) */
        wt_between_landed = 0;
        wt_between_frame = 0xFFFFFFFFu;
        wt_between_reads = 0;
    }
    else if (!strcmp(cmd, "presetsreload")) {   /* presetsreload: the presets object read again, as a boot does (for
                                                 * the identity tests: storeload does not refresh RAM) */
        int n = 0;
        presets_load();
        for (int k = 0; k < NUSER_PRESETS; k++)
            n += user_name[k][0] != 0;
        printf("presetsreload: %d\n", n);
        if (strcmp(presets_load_why(), "nothing"))
            printf("presetsreload: refused: %s\n", presets_load_why());
    }
    else if (!strcmp(cmd, "dump"))                 /* dump OUT [open|1..8|all] (dump.c) */
        dump_cmd(a, b);
    else if (!strcmp(cmd, "snap"))                 /* snap N: the project in memory, as the dump reads it (dump.c) */
        snap_cmd(a);
    else if (!strcmp(cmd, "storesave") || !strcmp(cmd, "storeload")) {   /* storesave FILE / storeload FILE: the
                                                     * simulated flash's store objects to a file and back (an old
                                                     * build's projects, for the migrations' tests) */
        int save = cmd[5] == 's';
        FILE *f = fopen(a, save ? "wb" : "rb");
        if (!f)
            host_die(save ? "storesave: cannot write" : "storeload: cannot read", a);
        store_ready();
        if (save) {
            for (uint32_t o = 0; o < OBJ_NOBJ; o++) {
                int32_t n = store_len[o];
                fwrite(&n, 4, 1, f);
                if (n > 0)
                    fwrite(store[o], 1, (size_t)n, f);
            }
        } else {
            /* the file's objects in turn. (local fork) one from a build of three slots has 23 objects, then (0.8 on)
             * OBJ_BLE: the projects stop early, the rest of this build's empty; one from before the user presets'
             * objects has 59, its last OBJ_BLE (where OBJ_UP0 is now) */
            uint32_t o = 0;
            int32_t n;
            for (uint32_t i = 0; i < OBJ_NOBJ; i++) {
                store_len[i] = -1;
                store_prev_len[i] = -1;
            }
            while (o < OBJ_NOBJ && fread(&n, 4, 1, f) == 1) {
                if (n > (int32_t)PLAT_STORE_MAX || (n > 0 && fread(store[o], 1, (size_t)n, f) != (size_t)n))
                    host_die("storeload: a short or broken file", a);
                store_len[o] = n;
                o++;
            }
            if (o == OBJ_PROJ0 + 21u + 1u && OBJ_BLE != OBJ_PROJ0 + 21u) {   /* its last was OBJ_BLE */
                memcpy(store[OBJ_BLE], store[o - 1u], (size_t)(store_len[o - 1u] > 0 ? store_len[o - 1u] : 0));
                store_len[OBJ_BLE] = store_len[o - 1u];
                store_len[o - 1u] = -1;
            }
            if (o == OBJ_UP0 + 1u) {                   /* its last was OBJ_BLE, before OBJ_UP0 and OBJ_UP1 */
                memcpy(store[OBJ_BLE], store[OBJ_UP0], (size_t)(store_len[OBJ_UP0] > 0 ? store_len[OBJ_UP0] : 0));
                store_len[OBJ_BLE] = store_len[OBJ_UP0];
                store_len[OBJ_UP0] = -1;
            }
            if (o != OBJ_NOBJ && o != OBJ_PROJ0 + 21u && o != OBJ_PROJ0 + 21u + 1u && o != OBJ_UP0 + 1u)
                host_die("storeload: a short or broken file", a);
        }
        fclose(f);
    }
    else if (!strcmp(cmd, "projload")) {           /* projload SLOT: slot 1..8 opened, as HOME's list opens it */
        int slot = hnum(a) - 1;
        if (slot < 0 || slot >= NPROJ) {
            printf("projload: no slot %s\n", a);
            exit(2);
        }
        ui.ask_arg = (uint8_t)slot;
        do_load_proj();
        printf("projload: slot %d \"%.*s\"%s\n", slot + 1, NAME_LEN, proj.name, proj_slot == slot ? "" : " (defaults)");
    } else if (!strcmp(cmd, "lzpush")) {             /* lzpush SLOT CHUNK [cut|corrupt]: see lzpush_cmd */
        int slot = hnum(a) - 1;
        if (slot < 0 || slot >= NPROJ || hnum(b) < 1)
            host_die("lzpush SLOT CHUNK [cut|corrupt]", a);
        lzpush_cmd(slot, (uint32_t)hnum(b), c);
    } else if (!strcmp(cmd, "taketest")) {           /* taketest SLOT [CHUNK]: see taketest_cmd */
        int slot = hnum(a) - 1;
        if (slot < 0 || slot >= NPROJ)
            host_die("taketest SLOT [CHUNK]", a);
        taketest_cmd(slot, *b ? (uint32_t)hnum(b) : PLAT_STORE_MAX);
    } else if (!strcmp(cmd, "projsave")) {           /* projsave SLOT [NAME]: saved into slot 1..8 (as SAVE there) */
        int slot = hnum(a) - 1;
        if (slot < 0 || slot >= NPROJ) {
            printf("projsave: no slot %s\n", a);
            exit(2);
        }
        if (*b) {
            memset(proj.name, 0, sizeof proj.name);
            for (int i = 0; b[i] && i < NAME_LEN; i++)
                proj.name[i] = b[i] == '_' ? ' ' : b[i];
        }
        if (save_project(slot) != 0) {
            printf("projsave: slot %s not saved\n", a);
            exit(2);
        }
        printf("projsave: slot %d \"%.*s\", %d %% of the slot\n", slot + 1, NAME_LEN, proj.name, project_mem_pct());
    }
    else if (!strcmp(cmd, "cores"))
        plat_cpu2_set(hnum(a));
    else if (!strcmp(cmd, "hold"))                 /* hold 0|1: a backup or restore takes the store (app_backup_hold) */
        app_backup_hold(hnum(a) != 0);
    else
        return 0;
    return 1;
}
int app_host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d)
{
#ifdef PLAT_WEB
    return host_cmd(cmd, a, b, c, d);
#else
    host_env();
    if (!strcmp(cmd, "longnames")) {                /* longnames 0|1: every table of names gives its longest (names_long):
                                                     * to the screens and the reader, not to a command's own look-ups */
        names_long = hnum(a) != 0;
        return 1;
    }
    const uint8_t was = names_long;
    if (strcmp(cmd, "speakdump"))
        names_long = 0;
    const int r = host_cmd(cmd, a, b, c, d);
    names_long = was;
    return r;
#endif
}

void app_speak_dump(void) { speak_dump(); }
void app_host_reboot(void)                       /* what RAM forgets (the flash keeps the rest) */
{
    memset(&proj, 0, sizeof proj);
    memset(&ar, 0, sizeof ar);                   /* AUDIO TO's arbiter: no owner, the choice unread, "Bluetooth has it" unsaid */
    memset(&bt, 0, sizeof bt);
    at_shown = -1;
    no_pc = 0;                                   /* USB PORT's grace: from the start again */
#if !FM1B_BT_AUDIO
    sb.on = 0;                                   /* (the stand-in's radio starts off, as the FM-1's at power-on; no block
                                                  * lent, no lends; the devices it remembers stay: they are the flash's) */
    sb.st = PLAT_BTA_OFF;
    sb.found = 0;
    sb.mem = 0;
    sb.lends = 0;
    sb.scans = 0;
#endif
}
int app_host_fails(void)
{
    if (msg_too_wide)                               /* a hint row or a message that did not fit at its size (pages.c) */
        printf("HINTS: %d too wide\n", msg_too_wide);
    host_fails += msg_too_wide != 0;
#if defined(PLAT_HOST) && !FM1B_BT_AUDIO && !defined(PLAT_WEB)
    if (ar_two_owners)                              /* USB's ring and Bluetooth's block both lent: the arbiter's rule broke */
        printf("AUDIO TO: %u frames with both the USB ring and Bluetooth holding the block\n", (unsigned)ar_two_owners);
    host_fails += ar_two_owners != 0;
#endif
    if (tk_miss)                                    /* the keys' tick played a press the main loop routed elsewhere */
        printf("KEYS: %u presses mispredicted\n", (unsigned)tk_miss);
    host_fails += tk_miss != 0;
#ifdef GFX_AUDIT
    if (ga_findings)                                /* the layout audit (gfx_loom.c): labels must not clip, touch or overlap */
        printf("LAYOUT: %u findings\n", (unsigned)ga_findings);
#ifndef PLAT_WEB
    if (names_long)                                 /* (a table's longest name where another belongs: no layout to judge) */
        return host_fails;
#endif
    return host_fails + (ga_findings != 0);
#else
    return host_fails;
#endif
}
#ifdef GFX_AUDIT
static const char *gfx_audit_where(void)          /* the layout audit's "where": the page and the track */
{
    static char w[64];
    snprintf(w, sizeof w, "%s, track %d", str(ui_page_name()), (int)proj.trk_sel + 1);
    return w;
}
#endif
