/* SPDX-License-Identifier: MPL-2.0 */
/* The input's transport.c: PLAY and REC. A part of ui.c, which says the order. */

/* -------------------------------------------------------- transport --- */
#define PLAY_TWICE_MS 400u
/* a take, or step record, owns the white keys from here: a step held or pressed before it is dropped, so its release
 * writes nothing - not a toggle, not a paste - and the one stage the take opens is not split */
static void steps_let_go(void)
{
    ed_end();                                    /* (its steps, the editor over them, a step list and every release still
                                                  * armed for them go: a step held or pressed before the take writes
                                                  * nothing - not a toggle, not a paste - and the one stage the take
                                                  * opens is not split) */
    ui.in.held_used = 1;
    ui.in.held_multi = 0;
    ui.touched = -1;
}
/* the count-in: REC's knobs; 0, 1 or 2 bars, or CIN_NOTE: the transport waits for the first note, which lands on step 1 */
static void rec_begin(void)                      /* a take: one undo for it (and the punches close after it) */
{
    steps_let_go();
    undo_rec_mod = 0;
    if (sel_trk() == AUX_WEAVE) {                /* (local fork) a WEAVE take writes pats.weave: the arrangement's
                                                  * stage, which holds it */
        undo_run(U_ARR, 0, 0, 0, UNDO_REC_MS);
        undo_take = 1;
    } else if (mod_sel()) {                      /* (ours, S22) a MOD take: its stage opens at its first move
                                                  * (mod_knob), not on T1's pattern (sel_trk's, unused there) */
        undo_take = 0;
        undo_rec_trk = (uint8_t)AUX_MOD;
    } else {
        undo_pat(sel_trk(), cur_pat(sel_trk()), UNDO_REC_MS);   /* lint_none: a take's stage; on "-" the sequencer writes nothing (trk_off), it stays empty */
        undo_take = (uint8_t)is_seqt(sel_trk());   /* kept whole while it records (undo_close) */
        undo_rec_trk = (uint8_t)sel_trk();
        undo_rec_pat = (uint8_t)cur_pat(sel_trk());   /* lint_none: the take's pattern, as the stage above */
    }
    seq_rec(&seq, !playing() && count_in() == CIN_NOTE ? 2 : 1);
}
static uint8_t rec_use;                          /* the REC press did something else (a key, a knob): its release is not
                                                  * a tap but ends the take, as it always did (ours: upstream's
                                                  * 7f53fee3 latches a release under REC_TAP_MS whatever was done
                                                  * under the press, so a quick punch-in's take ran on, and REPLACE
                                                  * erased the steps it passed) */
static void rec_end(void)
{
    undo_t = plat_ms();
    seq_rec(&seq, 0);
    if (smv.on)                                  /* (a move/rotate preview opened during the take ends with it, whatever
                                                  * wrote under it: a lock at the value its parameter already had sets
                                                  * no note_dirty and runs no undo_run. The stage stays open and holds
                                                  * the take's writes; the next click starts from the pattern as it is.
                                                  * rec_begin's steps_let_go and undo_run leave none open at the start,
                                                  * and inside the take rot_now continues none. Final review C1
                                                  * residual) */
        mv_stop();
}
static void rec_off(void)
{
    ui.rec_latched = 0;
    ui.rec_held = 0;
    rec_use = 0;
    if (rec_live())
        rec_end();
}
/* the song from the slot the Song page picked (its first when the pick is past the song), as that page's PLAY starts
 * it: the slot's scene, from the top. `start` runs the transport here — stopping one that is already going, so a
 * press mid-song starts it again rather than stopping; the Song page's own PLAY leaves the start
 * to play_press()'s tail, after its REC handling. GLO + PLAY asks for the start (input). 0: there is no song, and
 * the message is the page's */
static int song_play(int start)
{
    int k;
    if (!pats.song.len) {
        say_no_bb(S_NO_SONG, ui.page == P_SONG ? S_PRESS_A_WHITE_KEY : BPE_NULL);
        return 0;
    }
    k = ui.name_slot < pats.song.len ? ui.name_slot : 0;
    if (start) {                                 /* the sequencer's own restart, in one request: the main loop must
                                                  * not publish the slot itself, or a bar line between those writes
                                                  * and the stop advances it (seq_test's song-start) */
        engine_song_start(k);
        if (rec_live() || ui.rec_latched)
            rec_off();                           /* (the take ends with the restart, as with a plain stop) */
        return 1;
    }
    seq.song_on = 1;
    seq.song_pos = (uint8_t)k;
    seq.song_rep = 0;
    engine_scene(pats.song.slot[k].scene % NSCENE, 0);
    return 1;
}
static void play_press(void)
{
    uint32_t now = plat_ms();
    int twice = now - ui.play_t < PLAY_TWICE_MS, rec_down = ui.btn >> B_REC & 1u;
    ui.play_t = now;
    if (playing()) {
        if (rec_down) {                          /* REC + PLAY while playing: recording stays on */
            ui.rec_latched = 1;
            ui.btn_used |= 1u << B_REC;
            rec_begin();
            say_bb(S_RECORDING, S_PRESS_REC_TO_STOP);
            return;
        }
        engine_transport(0);
        rec_off();
        return;
    }
    if (ui.page == P_SONG && (ui.btn >> B_SEQ & 1u) && !rec_down) {   /* SEQ + PLAY on Song: loop the change into the
                                                                       * slot picked */
        char t[24];
        int k;
        ui.btn_used |= 1u << B_SEQ;
        if (!pats.song.len) {
            say_no_bb(S_NO_SONG, S_PRESS_A_WHITE_KEY);
            return;
        }
        k = ui.name_slot < pats.song.len ? ui.name_slot : 0;
        seq_loop_change(&seq, k, loop_lead);
        num_s((uint32_t)pats.song.slot[k].scene % NSCENE + 1u, bpe_cat(num_s((uint32_t)loop_lead, t), S_BARS_INTO_S));
        say_bs(S_LOOPING, t);
        return;
    }
    if (ui.page == P_SONG) {
        if (!song_play(0))                       /* (from the slot picked, SLOT, else the first) */
            return;
    } else if (!twice)
        seq.song_on = 0;
    if (rec_down) {                              /* REC + PLAY stopped: live recording from step 1, at once */
        ui.btn_used |= 1u << B_REC;
        ui.rec_armed = 0;
        ui.rec_latched = 1;
        seq.count_in = (uint8_t)(count_in() == CIN_NOTE ? 0 : count_in());
        rec_begin();
        if (count_in() == CIN_NOTE)
            say_bb(S_RECORDING, S_PLAY_A_NOTE_TO_START);
        else
            say_bb(seq.count_in ? S_COUNT_IN : S_RECORDING, seq.count_in ? S_THEN_RECORDING : S_PRESS_REC_TO_STOP);
        engine_transport(3);
        return;
    }
    if (ui.rec_armed) {
        ui.rec_armed = 0;
        if (count_in() && pat_none(sel_trk())) { /* (ours) "-": step record's count-in would record into no pattern;
                                                  * nothing starts, and step record is off (said) */
            say_no_bb(S_NO_PATTERN, S_STEP_RECORD_OFF);
            return;
        }
        if (count_in()) {
            seq.count_in = (uint8_t)(count_in() == CIN_NOTE ? 0 : count_in());
            rec_begin();
            ui.rec_latched = 1;
        }
    }
    if ((ui.btn >> B_SEQ & 1u) && steps_page(ui.page) && is_seqt(sel_trk()) && ui.in.bar && !seq.rec && !seq.rec_wait) {
        char t[8];                               /* SEQ + PLAY: from the bar on screen (each track where it would be) */
        ui.btn_used |= 1u << B_SEQ;
        seq_start_at(&seq, sel_trk(), ui.in.bar * 16);
        num_s((uint32_t)ui.in.bar + 1u, t);
        say_bs(S_PLAY_FROM_BAR, t);
        return;
    }
    engine_transport(3);                         /* from a stop, always from the top: every track's step 1 */
}
#define REC_TAP_MS 400u                          /* REC held longer (to see its knobs): not a tap */
static void rec_tap(void)                        /* REC released, unused, while stopped */
{
    if (plat_ms() - ui.btn_t[B_REC] >= REC_TAP_MS)
        return;
    if (playing() || mod_sel())                  /* (the MOD track: no step record; REC held while playing writes) */
        return;
    if (!ui.rec_armed && pat_none(sel_trk())) {  /* (ours) "-": step record writes the selected track's pattern (not
                                                  * armed at all: an earlier refusal than step_rec_key's pat_edit) */
        say_nopat();
        return;
    }
    ui.rec_armed = (uint8_t)!ui.rec_armed;
    if (ui.rec_armed) {
        step_rec_start();
        say_bb(S_STEP_RECORD, S_PLAY_TO_ADD_NOTES);
    } else
        say_bs(S_RECORD_OFF, 0);
}
static void rec_down(void)                       /* REC pressed while playing: recording (a tap latches it, held it
                                                  * records until the release) */
{
    if (!playing())
        return;
    if (ui.rec_latched) {                        /* latched: a press turns it off */
        rec_off();
        say_bs(S_RECORD_OFF, 0);
        ui.btn_used |= 1u << B_REC;
        return;
    }
    ui.rec_held = 1;
    rec_use = 0;
    rec_begin();
    ui.btn_used |= 1u << B_REC;
}
static void rec_up(void)
{
    if (ui.rec_held && !ui.rec_latched) {
        if (!rec_use && !seq_rec_used(&seq) && plat_ms() - ui.btn_t[B_REC] < REC_TAP_MS) {   /* a tap that did
                                                                        * nothing: recording stays on until REC again
                                                                        * (upstream 7f53fee3) */
            ui.rec_latched = 1;
            say_bb(S_RECORDING, S_PRESS_REC_TO_STOP);
        } else
            rec_end();
    }
    ui.rec_held = 0;
}
/* REC held: the knobs are the record settings (turning one means the release does nothing else) */
static uint8_t rec_cin_auto;                     /* CLICK onto count only raised COUNT from off to 1 bar during this hold */
static void rec_knob(int k, int32_t e)
{
    int trk = sel_trk();
    if (k == 0) {
        int m = proj.metronome < SEQ_NMETRO ? proj.metronome : SEQ_METRO_REC;
        proj.metronome = METRO_AT[clampi((int)METRO_POS[m] + e, 0, SEQ_NMETRO - 1)];
        engine_metronome(proj.metronome);
        if (proj.metronome == SEQ_METRO_COUNT && !count_in()) {
            proj.rsv[0] = (uint8_t)((proj.rsv[0] & 0xF0u) | 1u);
            rec_cin_auto = 1;
        } else if (proj.metronome != SEQ_METRO_COUNT && rec_cin_auto) {
            proj.rsv[0] &= 0xF0u;
            rec_cin_auto = 0;
        }
    } else if (k == 1) {
        rec_cin_auto = 0;
        proj.rsv[0] = (uint8_t)clampi(count_in() + e, 0, NCIN - 1);
    } else if (k == 2) {                           /* (the pattern's quantise: content, undone with the pattern) */
        const int pt = pat_edit(trk, UNDO_RUN_MS);
        if (pt < 0)
            return;
        pats.pat[trk][pt].quant = (uint8_t)clampi(pats.pat[trk][pt].quant + e, 0, 100);
        mark_dirty();
        return;
    } else {
        rec_mode_set(clampi(rec_mode() + (e > 0 ? 1 : -1), 0, NRECMODE - 1));
        seq.rec_auto = (uint8_t)(rec_mode() == 0);
        seq.rec_replace = (uint8_t)(rec_mode() == 2);
        seq.rec_extend = (uint8_t)(rec_mode() == 3);
    }
    mark_setting();
}
