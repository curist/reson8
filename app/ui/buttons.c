/* SPDX-License-Identifier: MPL-2.0 */
/* The input's buttons.c: the buttons: pages, octaves, a press, a hold and a release. A part of ui.c, which says the order. */

/* --------------------------------------------------------- buttons --- */
static void list_open(void);
static void bt_midi_set(int on);
static void list_sel(void);
static void list_back(void);
static int save_project(int slot);
static void save_user_preset(int slot);
static void app_usb_port(void);                  /* USB PORT changed (app.c): applied at once */
/* SETTINGS' AUTOSAVE on (1) or off (0): its row, and the settings frame (settings_sx.c). Saved at once when stopped
 * (off: nothing would save it); 0, or the save's failure (its own message said) */
static int autosave_set(int on)
{
    proj_flag(AUTOSAVE_OFF, !on);
    mark_setting();
    return !playing() && proj_slot < NPROJ ? save_project(proj_slot) : 0;
}
/* USB PORT changed: saved at once, stopped (the port changes now, and the FM-1 is often turned off or its cable
 * swapped next: before the autosave, which waits for the list to close). AUTOSAVE off, or playing: with the user's own
 * SAVE, or the autosave after the stop; a failed save is said (save_project) */
static void port_saved(void)
{
    mark_setting();
    if (!playing() && !(proj.rsv[2] & AUTOSAVE_OFF) && proj_slot < NPROJ)
        save_project(proj_slot);
}
static void page_button(int b)
{
    const int on_glo = page_group(ui.page) == G_GLO;
    const int kit_edit = ui.in.ed && !steps_page(ui.page) && kit_btn_page();
    const int fx_edit = b == B_EDIT && on_glo && is_fx(sel_trk());   /* (EDIT from Mix: the FX track's page 2) */
    if (mod_sel() && (b == B_SEQ || b == B_EDIT)) {   /* the MOD track: its one page (no sound to edit); leaving it
                                                       * with ALGORITHM, the button's page (#54) */
        ui.mod_from = b == B_EDIT ? P_ENGINE : P_STEPS;
        ui.page = P_MOD;
        ui.touched = -1;
        ui.in.held = 0;
        return;
    }
    if (b == B_SEQ && ui.page == P_STEPS && !ui.in.held && !ui.in.sel && !ui.in.ed && !ui.in.tap_copy && is_seqt(sel_trk()) &&
        !is_aux(sel_trk())) {   /* (a copy a tap armed: SEQ's own press changes nothing) */
        ui.freeplay = (uint8_t)!ui.freeplay;     /* free play: the keys play, the steps stay shown (SEQ blinks) */
        say(S_FREE_PLAY, ui.freeplay ? S_ON : S_OFF);
        return;
    }
    if (mod_sel() && (b == B_ENV || b == B_FX || b == B_LFO || b == B_ARP))
        track_select(ui.last_inst);              /* (as the conductor's: the track played last) */
    if (b != B_GLO && !fx_edit && is_fx(sel_trk()) && !mod_sel())   /* (FX 1 and FX 2 are Mix's strips: elsewhere the
                                                  * instrument again) */
        track_select(ui.last_inst);
    if (is_aux(sel_trk()) && (b == B_ENV || b == B_LFO || (b == B_ARP && sel_trk() == AUX_WEAVE)))
        track_select(ui.last_inst);              /* (the conductor, the throws, WEAVE have no such page: the track
                                                  * played last, as Mix's FX strips do; each track's weave is its ARP's) */
    if (b == B_ENV && is_midi(sel_trk()))
        say_no(S_NO_ENVELOPE, S_ON_A_MIDI_TRACK);
    for (uint32_t i = 0; i < NPAGE_BTN; i++)
        if (PAGE_BTN[i].btn == b) {
            const int on = page_group(ui.page) == (int)i, last = ui.pg_last[i & 7u];
            ui.alg_from = 0;                         /* (Throws, if it comes, by hand: ALGORITHM stays on it) */
            if (sel_trk() == AUX_PUNCH)
                ui.thr_edit = b == B_EDIT;
            if (!on && !fx_edit && last && page_group(last) == (int)i && grp_index(last) >= 0 &&
                !(kit_edit && last == P_THROWS)) {
                ui.page = (uint8_t)last;             /* the button's page last turned to, if the track has it; on one of
                                                      * its pages, its first (ours: a kit's latched steps never land on
                                                      * Throws, which has nothing to lock). So HOME twice is Arrange */
                if (last == P_BAND)
                    band_pick();
            } else {
                ui.page = (uint8_t)grp_page((int)i, fx_edit ? 1 : 0);
                if (on)
                    ui.pg_last[i & 7u] = ui.page;
            }
            ui.touched = -1;
            if (kit_edit && kit_btn_page()) {   /* own button again: first page. Another group keeps the steps too */
                ui.in.sel_page = ui.page;
                ed_open(ED_LOCK, ui.page + 1);
                return;
            }
            ed_end();                            /* (the page's steps, their list and their editor: leaving the page)
                                                  * - every page button ends them, as it always did */
            return;
        }
}
static void page_turn(int d)
{
    if (ui.in.ed == ED_TRICK)                    /* (its tricks: one page; a turn would leave the selection's page
                                                  * and end the editor) */
        return;
    if (step_held()) {                           /* a step held: its other page of knobs */
        ui.in.held_pg ^= 1;
        ui.in.held_used = 1;
        ui.touched = -1;
        return;
    }
    int g = page_group(ui.page), n = group_n(g), i = grp_index(ui.page);
    ui.alg_from = 0;
    ui.page = (uint8_t)grp_page(g, ((i < 0 ? 0 : i + d) % n + n) % n);
    if (ui.page == P_BAND)
        band_pick();
    if (g < 8)
        ui.pg_last[g] = ui.page;
    ui.touched = -1;
}
static void button_down(int b)
{
    if (b == B_PLAY)
        play_press();
}
static void say_octave(int o)                    /* "OCTAVE +1" */
{
    char t[3] = {o < 0 ? '-' : '+', (char)('0' + (o < 0 ? -o : o)), 0};
    say(S_OCTAVE, t);
}
static void keys_octave(int d)                   /* the keyboard's octave */
{
    ui.oct = (int8_t)clampi(ui.oct + d, -4, 4);
    say_octave(ui.oct);
}
static void track_octave(int t, int d)           /* track t's octave (TP_OCT: its pattern moves with its keys); a kit and
                                                  * a MIDI track have none (only a synth voice reads it) */
{
    if (is_drum(t) || is_midi(t)) {
        say_no(S_NO_OCTAVES, is_drum(t) ? S_ON_A_KIT : S_ON_A_MIDI_TRACK);
        return;
    }
    set_tp(t, TP_OCT, proj.trk[t].par[TP_OCT] + d);   /* (its range is set_tp's) */
    say_octave(proj.trk[t].par[TP_OCT] - 2);
}
static __attribute__((noinline)) void button_up(int b)
{
    if (lst.open && b == PAGE_BTN[page_group(ui.page)].btn && b != B_HOME) {
        ui.ask = 0;
        pend_list = 0;                           /* (a question taken away with the list navigates nothing) */
        list_end();
        return;
    }
    if (b != B_HOME && b != B_SEL && b != B_SAVE && b != B_REC && b != B_PLAY && b != B_OCTDN && b != B_OCTUP) {
        ui.ask = 0;
        pend_list = 0;
        list_end();
        page_button(b);
        return;
    }
    switch (b) {
    case B_REC:
        rec_tap();
        break;
    case B_SEL:
        if (ui.ask)
            ask_end(1);
        else if (lst.open)
            list_sel();
        else if (ui.page == P_MOD && ui.in.held)   /* the MOD page, steps held: their values gone */
            mod_clear_held();
        else
            list_open();
        break;
    case B_HOME:
        if (ui.ask)
            ask_end(0);                          /* a question: no, and one layer down */
        else if (lst.open)
            list_back();                         /* the list: closed (or one submenu up) */
        else if (ui.in.ed)
            ed_end();                            /* the latched editor: closed, and this tap opens no page */
        else
            page_button(B_HOME);
        break;
    case B_SAVE:
        if (lst.open && lst.bt && !ui.ask && lst.n && lst.row[lst.sel].id == A_BT_DEV) {   /* (a device: connect) */
            list_sel();
            break;
        }
        if (proj_slot >= NPROJ)                  /* no slot yet: the one SAVE TO shows (asked if it holds another) */
            act_save_slot(ui.pick_save % NPROJ);
        else if (save_project(proj_slot) == 0)
            say(S_SAVED, 0);
        break;
    case B_OCTDN: case B_OCTUP: {
        int d = b == B_OCTUP ? 1 : -1;
        char t[12];
        if (ui.in.ed == ED_CHORD && ui.page == P_STEPS) {   /* chord mode: the keyboard's octave, not the step's nudge or bar */
            keys_octave(d);
            break;
        }
        if (ui.in.held && steps_page(ui.page) && is_seqt(sel_trk())) {   /* a step held: to the step before or after */
            step_move(d);
            break;
        }
        if (ui.rec_armed && !playing() && is_seqt(sel_trk())) {   /* OCT+ a step on, OCT- back a step, the steps kept;
                                                                    * REC held: OCT+ clears the step and goes on (a
                                                                    * rest), OCT- goes back and clears that one */
            int clr = ui.btn >> B_REC & 1u;
            if (pat_none(sel_trk())) {              /* (ours) "-" set while armed: no pattern's cursor to move or
                                                  * clear (said here, not after step_rec_clear's refusal: "CLEARED") */
                ui.btn_used |= (uint32_t)clr << B_REC;
                say_nopat();
                break;
            }
            if (clr) {
                ui.btn_used |= 1u << B_REC;         /* (REC's release: not a tap, step record stays on) */
                if (d < 0)
                    step_rec_move(-1);
                num_s((uint32_t)ui.cursor + 1u, s_cat(t, S_STEP_7));
                step_rec_clear();
                if (d > 0)
                    step_rec_move(1);
                say(S_CLEARED, t);
                break;
            }
            if (d > 0 && step_rec_tie(sel_trk()))
                break;
            step_rec_move(d);
            num_s((uint32_t)ui.cursor + 1u, t);
            say(d > 0 ? S_SKIP : S_BACK_2, t);
            break;
        }
        if (steps_page(ui.page) && (ui.btn >> B_SEQ & 1u)) {
            pattern_octave(sel_trk(), d);           /* SEQ held: the pattern's notes an octave down or up ("-":
                                                  * pat_edit's NO PATTERN) */
            break;
        }
        if (ui.page == P_ARRANGE || ui.page == P_SONG) {   /* the white keys' scenes: 1-16, 17-32 */
            ui.scene_pg = (uint8_t)(d > 0);
            say(S_SCENES, ui.scene_pg ? S_17_TO_32 : S_1_TO_16);
            break;
        }
        if ((steps_page(ui.page) && !(ui.btn >> B_SEQ & 1u) && !ui.freeplay) || (ui.page == P_WEAVE && wv_from(sel_trk())) ||
            ui.page == P_MOD) {
            if (smv.on && !smv.rot)
                mv_end();                        /* (another bar: a paste preview ends, its stage commits) */
            ui.in.held_pg = 0;
            ui.in.bar_cut = 0xFF;                /* (a bar pressed for is the one chosen: track_select) */
            ui.in.bar = (uint8_t)clampi(ui.in.bar + d, 0, ui.page == P_MOD ? (md_len(&pats.mod[mod_pat_now()]) - 1) / 16
                                                                           : ui.page == P_WEAVE ? NBAR - 1 : bar_last());   /* (SEQ held: the keyboard's
                                                  * octave, below; Weave: the bar its rows show; the MOD page: its
                                                  * pattern's) */
            if (steps_page(ui.page))
                bar_loop_follow();
            num_s((uint32_t)ui.in.bar + 1u, t);
            say(S_BAR, t);
            break;
        }
        if (ui.page == P_BAND && !(ui.btn >> B_SEQ & 1u)) {   /* Band: the track's octave (SEQ held: the keyboard's) */
            track_octave(sel_trk(), d);
            break;
        }
        keys_octave(d);
        break;
    }
    default:
        break;
    }
}
#define CARD_MS 900u
#define KEY_LONG_MS 900u
static void holds(void)
{
    uint32_t now = plat_ms();
    for (int b = 0; b < NB; b++)
        if (ui.btn == 1u << b && !ui.keys && b != B_HOME && !(ui.btn_used >> b & 1u) &&
            now - ui.btn_t[b] >= CARD_MS) {
            ui.card = (uint8_t)(b + 1);
            ui.btn_used |= 1u << b;
        }
    if (home_held() && now - ui.btn_t[B_HOME] >= CARD_MS)
        ui.btn_used |= 1u << B_HOME;
    for (int k = 0; k < NKEYS; k++)              /* Steps: a step held still past a tap is copied while it is still
                                                  * down, once - the release only lets go (and a tap is a tap; the
                                                  * steps' own list's keys write nothing) */
        if ((ui.keys >> k & 1u) && ui.kmode[k] == KM_STEP && now - ui.key_t[k] >= STEP_TAP_MS && !lst.step &&
            !ui.in.ed && !ui.in.held_used && !ui.in.held_multi) {
            int w = ordinal(WHITE_K, 16, k), trk = sel_trk();
            if (w >= 0 && !(ui.in.step_arm >> w & 1u)) {
                ui.in.step_arm |= (uint16_t)(1u << w);   /* (this hold has been judged: never twice) */
                if (ui.page == P_STEPS && trk >= 0 &&
                    (trk < NTRK || trk == AUX_PUNCH || trk == AUX_BRAIN) &&   /* (the conductor's steps are notes) */
                    (ui.in.held >> w & 1u) &&       /* (still held: a track change drops the holds, and the step it would
                                                  * read is not the one held) */
                    !step_empty(pst(tpat(trk), step_shown(w))))
                    step_copy_arm(w);            /* copied (a kit's step too: its sounds, as a synth's its notes, a
                                                  * throw's the effect it holds) */
            }
        }
    for (int k = 0; k < NKEYS; k++)
        if ((ui.keys >> k & 1u) && ui.kmode[k] == KM_SCENE && now - ui.key_t[k] >= KEY_LONG_MS) {
            char q[32];
            ui.kmode[k] = KM_NONE;
            if (scene_hold(ui.knote[k]))
                continue;
            ui.ask_arg = ui.knote[k];
            num_s((uint32_t)ui.ask_arg + 1u, s_cat(q, S_CLEAR_SCENE));
            s_cat(q + s_len(q), S_LIT_8);
            {
                uint32_t i;
                for (i = 0; i < sizeof ui.ask_q - 1u && q[i]; i++)
                    ui.ask_q[i] = q[i];
                ui.ask_q[i] = 0;
            }
            ui.ask = 1;
            ui.ask_yes = act_clear_scene;
            ui.ask_no = 0;
            pend_list = 0;                       /* (a key's own question: answering it leaves no list anywhere) */
            ui.msg_until = 0;
        }
}
