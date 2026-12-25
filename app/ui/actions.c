/* SPDX-License-Identifier: MPL-2.0 */
/* The input's actions.c: SEL on a list's row: what each one does. A part of ui.c, which says the order. */

/* What a picked row's action did: completed (AR_DONE: the list's exit is the caller's, where a project's rows close
 * every level and the rest go up one), stayed (AR_STAY: refused, done in place, a lane picked, a child list opened) or
 * asked a question (AR_ASK: the list waits under it). act_res says whether a fallible operation within it refused */
static int action_run(int a)
{
    if (a == A_CLEAR)
        a = A_CLEAR_NOTES + ui.pick_clear % 3u;
    if (pick_sets(a))                            /* (ALGORITHM sets them; SEL leaves the list) */
        return AR_STAY;
    song_t *sg = &pats.song;
    int cur = ui.name_slot <= sg->len ? ui.name_slot : sg->len;
    switch (a) {
    case A_MOD_REMOVE: case A_MOD_CLEAR: {       /* the lane picked: gone, or its values */
        const int l = mod_lane_now();
        char t[24];
        if (l < 0)
            return AR_STAY;
        mod_tgt_name(lane_mod_tgt(&pats.lane[l]), pats.lane[l].param, t);
        undo_mod(lane_mod_pat(&pats.lane[l]), 1, UNDO_RUN_MS);   /* (ours, S22) */
        if (a == A_MOD_REMOVE) {
            lclear(l);
            if (ui.mod_lane)
                ui.mod_lane--;
        } else
            memset(pats.lane[l].val, LOCK_NONE, PAGE_STEPS);
        mod_edited();
        say_bs(a == A_MOD_REMOVE ? S_REMOVED : S_CLEARED, t);
        break;
    }
    case A_MOD_LANE: {                           /* SEL on a lane's row: that lane picked (its REMOVE and CLEAR) */
        uint8_t ix[NMODL];
        char t[24], w[8];
        const int i = mod_row_lane(), n = mod_lanes_now(ix);
        if (i >= n)
            return AR_STAY;
        ui.mod_lane = (uint8_t)i;
        mod_tgt_name(lane_mod_tgt(&pats.lane[ix[i]]), pats.lane[ix[i]].param, t);
        num_s((uint32_t)i + 1u, bpe_cat(w, S_LANE));
        say(w, t);
        return AR_STAY;                          /* (the list stays: this lane's actions under its name) */
    }
    case A_MOD_ADD: {
        int pg, p = mod_pick_param(&pg);
        if (p < 0) {
            say_no_bb(S_NO_KNOB, S_PICK_A_PAGE_AND_KNOB);   /* (ours: upstream's "choose a page and a knob" is wider than our header) */
            return AR_STAY;
        }
        return mod_add(mod_pick_tgt(), p) ? AR_DONE : AR_STAY;   /* (a full pool said why: the row stays) */
    }
    case A_MOD_LEARN: case A_MOD_TLEARN:          /* the next knob turned by hand: a new lane's target, or the
                                                  * lane picked's */
        ui.mod_learn = a == A_MOD_LEARN ? 1 : 2;
        say_bb(S_LEARN, S_TURN_A_KNOB_ON_ANY_PAGE);
        break;
    case A_CLEAR_NOTES: case A_CLEAR_LOCKS: case A_CLEAR_BOTH:
        if (a == A_CLEAR_NOTES && sel_trk() == AUX_WEAVE) {            /* WEAVE: the scene's weave pattern, empty */
            wvpat_t *wp = &pats.weave[pats.scene[cur_scene()].weave % NPATT];
            undo_arr();
            memset(wp->st, 0, sizeof wp->st);
            mark_dirty();
            say_bb(S_CLEARED, S_WEAVES);
            break;
        }
        if (a != A_CLEAR_LOCKS)
            act_clear_notes();
        if (act_res < 0)                         /* ("-": NO PATTERN said once, nothing cleared) */
            break;
        if (a != A_CLEAR_NOTES)
            act_clear_locks();
        if (act_res < 0)
            break;
        say_bb(S_CLEARED, CLEAR_WHAT[a - A_CLEAR_NOTES]);
        break;
    case A_COPY_PAT: case A_COPY_BAR: case A_COPY_STEP:
        clip_trk = (uint8_t)sel_trk();
        clip_pat = (uint8_t)cur_pat(sel_trk());
        clip_kind = a == A_COPY_PAT ? CK_PAT : a == A_COPY_BAR ? CK_BAR : CK_STEP;
        clip_from = (uint8_t)(a == A_COPY_BAR ? ui.in.bar * 16 : a == A_COPY_STEP ? step_shown(ed_first()) : 0);
        clip_ok = 1;
        ui.in.tap_copy = 0;                         /* (a copy from the menu is not what a tap writes: only the hold
                                                  * arms that, and a menu copy replaces the clipboard) */
        ui.in.held_used = 1;
        say_bb(S_COPIED, a == A_COPY_PAT ? S_PATTERN_2 : a == A_COPY_BAR ? S_BAR_2 : S_STEP);
        break;
    case A_PASTE_PAT: act_paste_pat(); break;
    case A_CLEAR_STEP_LOCKS: step_clear_locks_held(); break;
    case A_CLEAR_STEP: step_clear_held(); break;
    case A_CLEAR_SOUND: {                        /* a kit: the key shown off every step of the pattern, its settings
                                                  * and pitch on them with it (LOOM c354626b). Every step it has: as far
                                                  * as the pattern or its own length goes, whichever is longer (a drum's
                                                  * own length, LANE_DLEN, may hold steps past a shortened pattern) */
        const int trk = sel_trk(), pt = cur_pat(trk), snd = ui.in.dsound % NDRUM;
        tpat_t *tp = &pats.pat[trk][pt];
        const int own = drum_len(pats.lane, trk, pt, snd), len = own > tp_len(tp) ? own : tp_len(tp);
        int n = 0, lanes = 0, mine = 0;
        if (!is_drum(trk))
            break;
        for (int k = 0; k < NLANE; k++)          /* the undo's room: a pattern past UNDO_LANES has a stage without its
                                                  * locks, so the sound's settings and pitch would not come back (the
                                                  * paste's CAP_UNDO) */
            if (pats.lane[k].used && pats.lane[k].trk == trk && pats.lane[k].pat == pt) {
                lanes++;
                mine |= pats.lane[k].param == LANE_HIT0 + (unsigned)snd || pats.lane[k].param == LANE_TUNE0 + (unsigned)snd;
            }
        if (mine && lanes > UNDO_LANES) {
            say_no_bb(S_CAN_T_CLEAR, S_CLEAR_LOCKS_FIRST);
            act_res = -1;
            return AR_STAY;
        }
        if (pat_edit(trk, UNDO_RUN_MS) < 0) {     /* (pt: the pattern it returns, read before it for the preflight) */
            act_res = -1;
            return AR_STAY;
        }
        for (int s = 0; s < len; s++) {
            if (!kit_has(pst(tp, s), snd + 1))
                continue;
            step_t *st = pstw(tp, s);
            kit_toggle(st, snd + 1);
            hit_sound_off(trk, pt, s, snd);
            step_fresh_if_empty(st);
            n++;
        }
        if (n)
            mark_dirty();
        say_bs(n ? S_CLEARED : S_NOTHING_TO_CLEAR, DL_SOUND_NAME[snd % DL_NSOUND]);
        break;
    }
    case A_PASTE_BAR: case A_PASTE_STEP: case A_PASTE_LOCKS: act_paste(a == A_PASTE_LOCKS); break;
    case A_WEAVE: act_keep_weave(); break;
    case A_ROTATE: {                             /* (its steps one undo) */
        int r = pick_amount(ui.pick_rot);
        char t[12];
        mv_end();                                /* (a stage of its own: the knob goes on from it) */
        if (!pat_rotate(r, 0xFF)) {
            mv_end();                            /* (nothing moved: its stage goes, the history as it was) */
            return AR_STAY;                      /* (refused: it said why, and the list keeps its row) */
        }
        num_s((uint32_t)(r < 0 ? -r : r), bpe_cat(t, r < 0 ? S_LEFT : S_RIGHT));
        say_bs(S_ROTATED, t);
        break;
    }
    case A_SHIFT: {
        int v = pick_amount(ui.pick_shift);
        char t[12];
        if (pattern_shift(sel_trk(), v, 0)) {
            num_s((uint32_t)(v < 0 ? -v : v), bpe_cat(t, v < 0 ? S_LIT_10 : S_LIT_5));
            say_bs(S_SHIFTED, t);
        } else
            act_res = -1;                        /* (a kit, or a note out of range: it said why) */
        break;
    }
    case A_PASTE:
        if (ui.pick_paste & 1u)
            act_paste(1);
        else if (clip_kind == CK_BAR)
            act_paste(0);
        else
            act_paste_pat();
        break;
    case A_COPY_EMPTY: act_copy_empty(); break;
    case A_COPY_SOUND: snd_clip = (uint8_t)(sel_trk() + 1); say_bb(S_COPIED, is_drum(sel_trk()) ? S_KIT_2 : S_SOUND_2); break;
    case A_PASTE_SOUND: act_paste_sound(); break;
    case A_COPY_KEY:
        key_clip = (uint8_t)(sel_trk() + 1);
        key_clip_k = (uint8_t)(ui.in.dsound % DL_NSOUND);
        say_bs(S_COPIED, DL_SOUND_NAME[key_clip_k]);
        break;
    case A_PASTE_KEY: act_paste_key(); break;
    case A_COPY_SCENE: {
        char t[8];
        scene_clip = (uint8_t)(cur_scene() + 1);
        num_s((uint32_t)scene_clip, bpe_cat(t, S_S));
        say_bs(S_COPIED, t);
        break;
    }
    case A_PASTE_SCENE: act_paste_scene(); break;
    case A_CLEAR_BAR: act_clear_bar(); break;
    case A_DUP_BAR: act_dup_bar(); break;
    case A_DEL_BAR: act_del_bar(); break;
    case A_DOUBLE: act_double(); break;
    case A_ENGINE: {                             /* another engine: its first sound */
        int f = preset_first(ui.pick_engine);
        set_tp(sel_trk(), TP_ENGINE, ui.pick_engine);
        if (f >= 0) {
            preset_apply(sel_trk(), f);
            ui.preset_i = (uint16_t)f;
        }
        say_bs(S_ENGINE, EG_NAME[ui.pick_engine % NENGINE]);
        break;
    }
    case A_EFFECT: {                             /* a slot list's effect (its row's): the one the page holds is already in
                                                  * use, and one the pool would refuse says NO MEMORY (1482b9e) */
        const int pg = list_slot_pg();
        int ef = -1;
        char nb[BPE_STR_MAX + 1];
        for (int i = 0; i < NEF; i++)
            if (s_eq(row_name(lst.sel, nb), EFX[i].name)) {
                ef = i;
                break;
            }
        if (ef < 0)
            return AR_STAY;
        if (s_eq(lst.row[lst.sel].val, "no memory")) {
            say_no_bs(S_NO_MEMORY, EFX[ef].name);
            return AR_STAY;
        }
        slot_pick(pg, ef, ef == EF_REVERB ? EFX[EF_REVERB].xdef[0] : 0);
        break;                                   /* (a pick completed: the list goes up one; a refusal stayed) */
    }
    case A_PRESET:
        if (preset_at(ui.pick_preset % NPRESETS)) {
            load_preset(sel_trk(), preset_at(ui.pick_preset % NPRESETS));
            ui.preset_i = ui.pick_preset;
            say_bs(S_PRESET, preset_at(ui.pick_preset % NPRESETS)->name);
        }
        break;
    case A_SCRAMBLE: act_scramble(); say_bs(S_SCRAMBLED, 0); break;
    case A_SAVE_PRESET: act_save_preset(ui.pick_slot % NUSER_PRESETS); return ui.ask ? AR_ASK : AR_DONE;
    case A_KIT:                                  /* (heard already: kept as it is; else loaded now; custom: back) */
        if (ui.pick_kit >= NKITS) {
            if (kaud.on && kaud.soon)
                kit_custom();
        } else if (!kaud.on || kaud.soon) {
            if (kaud.on && !kit_unvisit())
                kaud.on = 0;
            act_kit(ui.pick_kit % NKITS);
        }
        kaud.on = kaud.soon = 0;
        break;
    case A_SAVE_KIT: act_save_kit(ui.pick_kslot % NUSER_KITS); return ui.ask ? AR_ASK : AR_DONE;
    case A_INIT:
        undo_sound(sel_trk());
        sound_reset(proj.trk[sel_trk()].par, proj.trk[sel_trk()].par[TP_ENGINE], is_drum(sel_trk()));
        memset(proj.trk[sel_trk()].name, 0, NAME_LEN);
        engine_set_all(sel_trk());
        mark_dirty();
        say_bs(S_RESET, EG_NAME[proj.trk[sel_trk()].par[TP_ENGINE] % NENGINE]);
        break;
    case A_REMOVE_NOTE: act_remove_note(lst.sel); break;
    case A_INSERT_SLOT: case A_DUP_SLOT: {
        int dup = a == A_DUP_SLOT;
        if (dup && cur >= sg->len) {
            say_no_bs(S_NO_SLOT_HERE, 0);
            return AR_STAY;
        }
        if (sg->len >= NSONG) {
            say_no_bb(S_SONG_FULL, S_64_SLOTS_AT_MOST);
            return AR_STAY;
        }
        int at = cur + dup;
        undo_arr();
        for (int i = sg->len; i > at; i--)
            sg->slot[i] = sg->slot[i - 1];
        if (dup)
            sg->slot[at] = sg->slot[cur];
        else {
            sg->slot[at].scene = (uint8_t)cur_scene();
            sg->slot[at].rep = at ? sg->slot[at - 1].rep : SONG_REP_DEF;
            sg->slot[at].rise = 0;
            slot_tail_set(&sg->slot[at], 0);
        }
        sg->len++;
        song_edited(at, 1);
        ui.name_slot = (uint8_t)at;
        mark_dirty();
        say_bb(dup ? S_DUPLICATED : S_INSERTED, dup ? S_SLOT : S_THIS_SCENE);
        break;
    }
    case A_DELETE_SLOT:
        if (cur >= sg->len) {
            say_no_bs(S_NO_SLOT_HERE, 0);
            return AR_STAY;
        }
        undo_arr();
        for (int i = cur; i + 1 < sg->len; i++)
            sg->slot[i] = sg->slot[i + 1];
        sg->len--;
        song_edited(cur, 0);
        mark_dirty();
        say_bb(S_DELETED, S_SLOT);
        break;
    case A_CLEAR_SONG: ask_b(S_CLEAR_THE_SONG, do_clear_song); return AR_ASK;
    case A_PLAY_SONG:                            /* (from the top: slot 1) */
        if (!pats.song.len) {                    /* (refused on its own row: the page, the slot and the transport are
                                                  * not touched, and the line is the refusal alone) */
            say_no_bs(S_NO_SONG, 0);
            return AR_STAY;
        }
        ui.page = ui.pg_last[0] = P_SONG;        /* (HOME's page last used) */
        ui.name_slot = 0;
        if (playing())
            engine_transport(0);
        play_press();
        break;
    case A_PROJ1: case A_PROJ1 + 1: case A_PROJ1 + 2: case A_PROJ1 + 3: case A_PROJ1 + 4: case A_PROJ1 + 5:
    case A_PROJ1 + 6: case A_PROJ_LAST:
        return act_project(a - A_PROJ1);
    case A_NEW_PROJ: ask_b(S_NEW_PROJECT_2, do_new_proj); return AR_ASK;
    case A_RANDOM_PRESET: act_random_preset(); break;
    case A_RANDOM_SOUNDS: ask_b(S_NEW_SOUNDS_ON_T2_TO_T8, do_random_sounds); return AR_ASK;
    case A_SAVE_TO: act_save_slot(ui.pick_save % NPROJ); return ui.ask ? AR_ASK : AR_DONE;
    case A_GO_FX1: case A_GO_FX2:                /* Sends: FX I's or FX II's page, GLO's */
        ui.page = ui.pg_last[G_GLO] = (uint8_t)(a == A_GO_FX1 ? P_FX1 : P_FX2);
        ui.touched = -1;
        break;
    case A_CLEAR_SCENE: act_clear_scene_ask(); return AR_ASK;
    case A_PANIC: engine_panic(); say_bs(S_ALL_NOTES_OFF, 0); break;
    case A_BT_ADEV:
        if (audio_to() != AT_BT) {
            say_no_bb(S_AUDIO_DEVICE, S_CHOOSE_BT_FIRST);
            return AR_STAY;
        }
        bt_list(1);
        return AR_STAY;
    case A_BT_DEVICE:
        if (!bt.midi) {
            say_no_bb(S_BT_MIDI_OFF, S_TURN_IT_ON_FIRST);
            return AR_STAY;
        }
        bt_list(2);
        return AR_STAY;
    case A_BT_DEV: return bt_row() ? AR_DONE : AR_STAY;   /* (accepted: up to BLUETOOTH on its DEVICE row) */
    case A_BT_LOOK:
        if (audio_blk_owner() != 1)              /* (the radio is the arbiter's: no scan without it) */
            return AR_STAY;
        if (bt_linking(BTA(state)()) || BTA(state)() == PLAT_BTA_STREAMING)
            BTA(hangup)();                       /* (looking ends the link: the radio does one or the other) */
        BTA(scan)(1);
        say_bb(S_LOOKING, S_FOR_DEVICES);   /* (short: two bold parts must fit the header's 232 px) */
        lst.hold = 1;                            /* (the restart drops the found rows: this one stays picked) */
        return AR_STAY;
    case A_BT_FORGET: {
        char q[32], nm[17];
        if (!BTA(known)(ui.pick_bt, nm))
            return AR_STAY;
        ui.ask_arg = ui.pick_bt;
        bpe_cat(s_cat(bpe_cat(q, S_FORGET), nm), S_LIT_8);
        ask(q, do_bt_forget);
        return AR_ASK;
    }
    case A_BT_DISCONNECT:
        if (btdev_save() == BTDEV_LET_GO) {
            say_bs(S_DISCONNECTED, btdev_name());
            return AR_DONE;                      /* (up to BLUETOOTH on MIDI DEVICE) */
        }
        return AR_STAY;
    default: return AR_STAY;
    }
    return AR_DONE;
}
/* SEL on the row picked: open its child, or run it and leave the lists as what it did says (a setting or a knob goes
 * up one, as ALGORITHM changed it; a completed action goes up one; the project's rows close every level; a refusal
 * stays on its row) */
static void list_sel(void)
{
    int r, a;
    list_build();
    if (!lst.n)
        return;
    if (lst.row[lst.sel].off) {                      /* (there, but not now: why) */
        char nb[BPE_STR_MAX + 1];
        say_no(row_name(lst.sel, nb), lst.row[lst.sel].val);
        return;
    }
    if (lst.row[lst.sel].kind == LK_MENU) {
        list_enter(lst.row[lst.sel].id);
        return;
    }
    if (lst.row[lst.sel].kind == LK_KNOB && lst.row[lst.sel].id == (P_LFO << 2 | 3) && lfo_aims(proj.trk[sel_trk()].par)) {
        list_enter(SM_LFOT);                         /* the LFO's TARGET: all of them, on the one in use */
        for (int r = 0; r < lst.n; r++)
            if (lst.row[r].val[0] == 'i')
                lst.sel = (uint8_t)r;
        list_scroll(1);
        return;
    }
    if (lst.sub == SM_LFOT) {                        /* one picked: the LFO moves it */
        const uint8_t *par = proj.trk[sel_trk()].par;
        int m, x, nth = 0;
        for (int i = 0; i < lst.sel; i++)        /* (the row's place among them: two may have one name) */
            nth += lst.row[i].kind == LK_ACTION;
        for (int i = 0; i < NLFO_TARGET; i++)
            if (lfo_target_at(par, i, &m, &x) && !nth--) {
                lfo_put(sel_trk(), is_midi(sel_trk()) ? par[TP_LDEST] : m | (par[TP_LDEST] & LD_FREE), x);
                break;
            }
        list_back();
        return;
    }
    if (lst.row[lst.sel].kind == LK_KNOB || (lst.row[lst.sel].kind == LK_PICK && pick_sets(lst.row[lst.sel].id))) {
        list_back();                                 /* (a setting or a knob: ALGORITHM changed it; SEL goes up one,
                                                      * and at the top that closes the list) */
        return;
    }
    a = lst.row[lst.sel].id;
    if (lst.row[lst.sel].kind == LK_ACTION && list_key() < 0 && !lst.bt && a != A_REMOVE_NOTE)
        held_act = (uint8_t)a;
    if (lst.row[lst.sel].kind != LK_ACTION && lst.row[lst.sel].kind != LK_PICK)
        return;
    act_res = 0;
    pend_act = (uint8_t)a;
    pend_list = 1;                               /* (a question asked here is this row's: it waits under the list) */
    r = action_run(a);
    if (r == AR_DONE && act_res == 0)
        list_done(a);
    if (!ui.ask)
        pend_list = 0;                           /* (no question kept the row: the next one is its own) */
}
