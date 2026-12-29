/* SPDX-License-Identifier: MPL-2.0 */
/* The input's input.c: the panel read once a frame. A part of ui.c, which says the order. */

/* ------------------------------------------------------------- input --- */
static void save_key(int k)
{
    int w = ui.knote[k];
    if (w > 15)
        return;
    if (ui.page >= P_ENGINE && ui.page <= P_PLAYERS3 && ui.page != P_THROWS && !is_aux(sel_trk())) {
        act_save_preset(w);
        return;
    }
    if (w >= NPROJ) {
        say_no(S_EIGHT_SLOTS, S_WHITE_KEYS_1_TO_8);
        return;
    }
    act_save_slot(w);
}
static void input(void)
{
    uint32_t btn = plat_buttons(), keys = tk_keys, ch, i;   /* (the keys as the tick saw them: app_tick) */
    int32_t e, ev[NE];
    int sel0;                                    /* (the steps an editor owned when this pass began) */
#ifdef PLAT_HOST
    dirty_ok = 0;                                /* (the guard: a frame's marks need a stage of the same frame) */
#endif
    sel0 = ui.in.sel != 0;
    ed_check();                                  /* (a context that moved between frames, before this pass's input is
                                                  * dispatched: the press is the new context's) */
    ch = btn ^ ui.btn;
    ui.btn = btn;
    if (ch || keys != ui.keys) {
        sp_in_t = plat_ms();
        ui.in_n++;
    }
    for (i = 0; i < NB; i++) {
        uint32_t m = 1u << i;
        int hold = i != B_PLAY;
        if (!(ch & m))
            continue;
        if (btn & m) {
            ui.any_btn = 1;
            ui.card = 0;
            ui.btn_used |= btn & ~m;
            ui.btn_used &= ~m;
            ui.btn_t[i] = plat_ms();
            if (i == B_SEL)
                ui.sel_pattern = !ed_steps() && !lst.open && !ui.ask && !sel0;
            if (i == B_HOME && ui.ask) {
                ask_end(0);
                ui.btn_used |= m;
                continue;
            }
            if ((i == B_OCTDN || i == B_OCTUP) && glo_held() && !ui.ask) {   /* (local fork: upstream's HOME +
                                                                              * REC / PLAY) */
                do_undo(i == B_OCTUP);
                ui.btn_used |= m | 1u << B_GLO;
                continue;
            }
            if (i == B_REC && list_proj() >= 0) {   /* PROJECTS: REC deletes the one chosen (asked: REC again is nothing) */
                if (!ui.ask)
                    act_del_proj(list_proj());
                ui.btn_used |= m;
                continue;
            }
            if (i == B_PLAY && (ui.btn >> B_SEL & 1u) && !ui.ask) {   /* SEL held + PLAY: every sound stops at once
                                                  * (the song plays on; upstream f5dd18c) */
                engine_panic();
                say(S_ALL_NOTES_OFF, 0);
                ui.btn_used |= m | 1u << B_SEL;
                continue;
            }
            if (i == B_PLAY && glo_held()) {    /* (ours) GLO + PLAY: the song from its start, from any page — the
                                                 * Song page's PLAY without leaving the page; a question keeps both
                                                 * (never the ordinary PLAY, which honours a held REC) */
                if (!ui.ask)
                    song_play(1);
                ui.btn_used |= m | 1u << B_GLO;
                continue;
            }

            /* the editor buttons, after the top layer's own controls: a list open keeps every button of its page for
             * itself (SEQ closes only the list; any other turns the page and ends the editor under it) */
            if (!lst.open && !ui.ask && ui.in.held && !ui.in.ed && ui.in.edpg &&
                ui.kmode[WHITE_K[ui.in.held_first]] == KM_STEP && PAGE_BTN[page_group(ui.page)].btn == i) {
                /* Only a plain kit step can latch, never a selection key left down by a closed list.
                 * Keep the temporary page even when SELECT has turned it away from the page shown. */
                ui.page = ui.in.edpg - 1;
                ed_open(ED_LOCK, ui.in.edpg);
                ui.in.held_used = 1;
                ui.touched = -1;
                ui.btn_used |= m;
                continue;
            }
            if (!lst.open && !ui.ask && ed_steps() && (steps_page(ui.page) || ui.in.ed) && i == B_ARP &&
                is_seqt(sel_trk())) {                /* the steps' tricks: they stay open past the release */
                ed_open(ED_TRICK, 0);
                ui.in.held_used = 1;
                ui.touched = -1;
                ui.btn_used |= m;
                continue;
            }
            if (!lst.open && !ui.ask && (ui.in.held || ui.in.sel) && steps_page(ui.page) &&
                (i == B_EDIT || i == B_ENV || i == B_FX || i == B_LFO) && !is_aux(sel_trk())) {
                ed_open(ED_LOCK, 1 + (i == B_EDIT ? P_ENGINE : i == B_ENV ? P_ENV
                                      : i == B_FX ? (is_drum(sel_trk()) ? P_SENDS : P_CHARACTER) : P_LFO));
                if (is_drum(sel_trk())) {           /* a kit's locks reach the key the step plays: the one shown
                                                     * if the step has it, else the step's first */
                    const step_t *st = pst(tpat(sel_trk()), step_shown(ed_first()));
                    if (!kit_has(st, ui.in.dsound + 1) && kit_first(st))
                        ui.in.dsound = (uint8_t)(kit_first(st) - 1);
                }
                ui.in.held_used = 1;
                ui.touched = -1;
                ui.btn_used |= m;
                continue;
            }
            if (!lst.open && !ui.ask && ui.page == P_STEPS && i == B_SEQ && is_seqt(sel_trk()) &&
                !is_drum(sel_trk()) && (ui.in.held || ui.in.sel)) {   /* chord mode: the keys write onto the steps, and
                                                         * it stays past their release; HOME turns it off (Q2) */
                if (ui.in.ed == ED_CHORD) {          /* (a repeated tap: nothing changes, the press and its release
                                                      * consumed) */
                    ui.btn_used |= m;
                    continue;
                }
                ed_open(ED_CHORD, 0);
                say(ui.in.chord_pool ? S_POOL : S_CHORD, S_ON);
                ui.in.held_used = 1;
                ui.touched = -1;
                ui.btn_used |= m;
                continue;
            }
            if (i == B_REC)
                rec_cin_auto = 0;
            if (i == B_REC && playing() && !ui.ask && !home_held()) {   /* (HOME held: its keys tap, so a take
                                                                          * started here records nothing and, in
                                                                          * REPLACE, would only clear steps) */
                rec_down();
                continue;
            }
            if (!hold)
                button_down((int)i);
        } else {
            if (ui.card == i + 1u)
                ui.card = 0;
            if (i == B_REC)
                rec_cin_auto = 0;
            if (i == B_REC && ui.rec_held) {
                rec_up();
                continue;
            }
            if (hold && !(ui.btn_used & m))
                button_up((int)i);
        }
    }
    if ((btn & (1u << B_OCTDN | 1u << B_OCTUP)) == (1u << B_OCTDN | 1u << B_OCTUP))
        ui.btn_used |= 1u << B_OCTDN | 1u << B_OCTUP;
    holds();
    ch = keys ^ ui.keys;
    ui.keys = keys;
    for (i = 0; i < NKEYS; i++)
        if (ch >> i & 1u) {
            if (keys >> i & 1u) {
                ui.card = 0;
                ui.btn_used |= btn;
                if (ui.rec_held)
                    rec_use = 1;                     /* (a key under REC: a held take, not a tap) */
                tk_mine &= ~(1u << i);           /* (mine only if this press makes it so: a restore's ui_init
                                                  * drops kmode, not this bit) */
                key_down((int)i);
                tk_settle((int)i);
            } else {
                if (ui.kmode[i] == KM_SAVE) {
                    ui.kmode[i] = KM_NONE;
                    save_key((int)i);
                } else
                    key_up((int)i);
            }
        }
    if (ed_steps())
        ui.sel_pattern = 0;
    for (i = 0; i < NE; i++)
        if ((ev[i] = plat_enc((int)i)) != 0) {
            sp_in_t = plat_ms();
            ui.in_n++;
            ui.card = 0;
            ui.btn_used |= btn;
            if (ui.rec_held)
                rec_use = 1;                     /* (a knob under REC: a held take, not a tap; upstream's latched it, and
                                                  * REPLACE then erased the steps the take passed) */
        }
    if (btn || keys || ch)
        ui.act_t = plat_ms();
    if (ui.ask)
        return;
    if ((e = ev[EN_SELECT]) != 0 && !lst.open && (ui.in.ed == ED_TRICK || (pl_lock_page() && !is_drum(sel_trk())))) {
        /* held steps' ARP: tricks, their chances, then the steps' Players pages (locks: the player and its knobs), the
         * ones with knobs for the step's player; a kit's: tricks and chances (ours: the latched editors, ed_open) */
        static const uint8_t RING[5] = {0, 0, P_PLAYERS + 1, P_PLAYERS2 + 1, P_PLAYERS3 + 1};
        const int nr = is_drum(sel_trk()) ? 2 : 5;
        int i = ui.in.ed == ED_TRICK ? ui.in.chance : ui.in.edpg - 1 - P_PLAYERS + 2;
        for (int n = 0; n < nr; n++) {
            i = ((i + (e > 0 ? 1 : -1)) % nr + nr) % nr;
            if (i < 2)
                break;
            ui.in.edpg = RING[i];                /* (pl_type: the step's player decides which have knobs) */
            if (tp_page_param(RING[i] - 1, 0, sel_trk()) >= 0)
                break;
        }
        ed_open(i < 2 ? ED_TRICK : ED_LOCK, RING[i]);
        ui.in.chance = (uint8_t)(i == 1);
        ui.touched = -1;
        e = 0;
    }
    if (e && ui.in.edpg && !lst.open) {          /* the lock editor: the module's other pages
                                                  * (the track's own); a list open over it keeps SELECT for its rows.
                                                  * The pages are the group's own (grp_page/group_n) and not an
                                                  * arithmetic over the enum: a kit's FX is a synth track's: Insert 1,
                                                  * Insert 2 and Sends (an aux track has no Insert 2); Throws holds
                                                  * no knob to lock. The enum's order is not the group's, so the
                                                  * offsets stepped a track onto a page it does not have (the
                                                  * review, round 1) */
        const int g = page_group(ui.in.edpg - 1), n = group_n(g), d = e > 0 ? 1 : -1;
        int i = grp_index(ui.in.edpg - 1), j = i < 0 ? 0 : i, s;
        for (s = 0; s < n; s++) {
            j = ((j + d) % n + n) % n;
            if (lock_page(grp_page(g, j), sel_trk()))
                break;
        }
        ui.in.edpg = (uint8_t)(grp_page(g, j) + 1);
        if (ui.in.ed == ED_LOCK && !steps_page(ui.page))
            ui.in.sel_page = ui.page = ui.in.edpg - 1;
        e = 0;
    }
    if (e) {
        if (home_held())
            set_tempo_x10((int)proj.tempo_x10 + accel(EN_SELECT, e) * 10);
        else if (lst.open)
            list_move(e);
        else
            page_turn(e > 0 ? 1 : -1);
    }
    if ((e = ev[EN_ALGO]) != 0) {
        if (lst.open)
            list_change(e);
        else if (page_btn_held(B_EDIT) && !is_aux(sel_trk())) {   /* EDIT held: ALGORITHM picks the engine */
            const int trk = sel_trk();
            ui.pick_engine = (uint8_t)engine_next(proj.trk[trk].par[TP_ENGINE], e > 0 ? 1 : -1);
            if (ui.pick_engine != proj.trk[trk].par[TP_ENGINE])
                action_run(A_ENGINE);
        } else
            track_step((int)e);
    }
    if ((e = ev[EN_PRESET]) != 0) {
        if (home_held())
            scene_go(scene_next(e > 0 ? 1 : -1), scene_when());
        else
            presets(e);
    }
    ed_check();                                  /* (after SELECT's page, ALGORITHM's track and PRESETs' pattern or
                                                  * scene: an editor over them ends before a knob writes) */
    for (i = 0; i < 4; i++)
        if ((e = ev[EN_K1 + i]) != 0) {
            if (lst.open && !ui.card)
                continue;
            if ((sel0 && !ui.in.sel) || ed_check())   /* (the editor these turns were for is over - one of them, or
                                                       * the pass before, ended it: a turn belongs to the controls it
                                                       * showed, not the ones the move exposed) */
                continue;
            knob((int)i, e);
        }
    ed_check();                                  /* (a knob that picked a pattern: an editor over it ends now) */
}
