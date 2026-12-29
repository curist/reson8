/* SPDX-License-Identifier: MPL-2.0 */
/* The input's frame.c: ui_init and the frame. A part of ui.c, which says the order. */

void ui_init(void)
{
    const ui_ink_t ink = ui.ink;                 /* (the theme and the inks stay as they were drawn) */
    memset(&ui, 0, sizeof ui);
    ui.ink = ink;
    if (!theme)
        theme = &THEMES[THEME_BW];
    memset(&lst, 0, sizeof lst);
    /* a button held across this screen starting again belongs to whatever was up before it, not to this one: it was
     * already taken (the restore's question takes HOME itself), and its release must not act here. This is the one
     * place that guarantees it, so every caller of app_ui_init gets it: boot, a restore whatever its answer, an update
     * that did not happen, a resource write. Without it a button still down when the question answered was a fresh
     * press to the next frame, and releasing it navigated a page (HOME: Arrange to Song) right after NOTHING CHANGED */
    ui.btn = plat_buttons();
    ui.btn_used = ui.btn;
    bands_forget();                              /* (what the bands remember against ui.frame: it starts over) */
    tap_reset();
    ui.touched = -1;
    ui.solo_tap_trk = 0xFF;
    bt.midi = (uint8_t)((proj.rsv[2] & BT_MIDI_OFF) == 0);   /* (Bluetooth MIDI as it was: on unless switched off) */
    bt.pin = -1;
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    cards_audit();
#endif
    ui.page = P_ARRANGE;                         /* (power-on: HOME's Arrange) */
    memset(kinds, 0, sizeof kinds);
    for (int k = 0; k < NKINDS; k++) {           /* (each kind's slot begins with C4 remembered) */
        kinds[k].rem[0] = 60;
        kinds[k].nrem = 1;
        kinds[k].bar_cut = 0xFF;
    }
    ui.in = kinds[content_kind(sel_trk())];
    ui.wv_step = 0xFF;
    ui.act_t = plat_ms();
    for (int t = 0; t < NSEQT; t++)
        weave_apply(t);
    ui.scene_seen = 0xFF;
    ui.scene_from = 0xFF;
    ui.last_inst = (uint8_t)(is_aux(sel_trk()) ? 0 : sel_trk());
    apply_brain_loaded();
    engine_tempo(proj.tempo_x10);
    engine_groove(proj.groove);
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    if (getenv("LOOM_THEME"))                        /* the host's screenshots in another theme */
        proj.rsv[1] = (uint8_t)(THEME_SET | (uint32_t)atoi(getenv("LOOM_THEME")) % NTHEMES);
    theme = THEME_OF_PROJ();
#endif
}
void ui_clear(void) { lcd_fill(0, 0, 240, 240, K_BG); }   /* the screen, for the UI to draw on (app.c: after ui_init, or
                                                           * at the splash's end) */

/* autosave: a change is saved AUTOSAVE_MS after the last touch, when stopped and silent (a flash write cuts the
 * audio: no voice sounding, the output under -60 dB for about half a second, tails and echoes gone), not recording,
 * nothing asked or typed, and the project has a slot; quietly ("unsaved" goes), but a save that fails is said, once until
 * one works */
#define AUTOSAVE_MS 3000u
#define AUTOSAVE_QUIET 90u                       /* blocks of quiet (256 samples: about 0.5 s) */
static void autosave(void)
{
    int rc;
    if (!ui.dirty || (proj.rsv[2] & AUTOSAVE_OFF) || proj_slot >= NPROJ || playing() || rec_live() || ui.ask || lst.open ||
        ui.btn || ui.keys || plat_ms() - ui.act_t < AUTOSAVE_MS || eng_voices || eng_quiet < AUTOSAVE_QUIET)
        return;
    rc = project_save(proj_slot);
    if (rc == 0) {
        save_said = 0;
        ui.dirty = 0;
        return;
    }
    ui.act_t = plat_ms();                        /* (a failed or held write: try again later) */
    if (save_said != proj_slot + 1u && project_store_err() != 13)   /* (13: held while a backup streams, no failure) */
        say_save_failed(rc);
}
#ifdef PLAT_HOST
static void host_cell_check(void);                /* (host.c cellcheck) */
#endif
void ui_frame(void)
{
    input();
    deadlines_pass();                            /* (here, not where each is drawn: whatever page is up) */
    aud_tick();
    bt_poll();
    kit_tick();
    if (ui.freeplay && (ui.page != P_STEPS || !is_seqt(sel_trk()) || is_aux(sel_trk())))
        ui.freeplay = 0;                         /* (free play lives on Steps: any way off it ends it) */
    if (tap.taps && plat_ms() - tap.last > TAP_RESET_MS)
        tap_reset();                             /* (no tap for a while: the next one starts again) */
    ed_check();                                  /* (a context that moved between frames: a scene or pattern the song
                                                  * or a knob took, a player turned, an engine turned kit - the editor
                                                  * and the steps' own list end together, and their releases write
                                                  * nothing) */
    if (ui.in.tap_copy && ui.page != P_STEPS)
        ui.in.tap_copy = 0;                      /* (the copy ends when it leaves Steps, the page that names it: its slot
                                                  * is the kind's, so a track of another kind puts it aside and gives it
                                                  * back, and a copy of another kind is not what a tap writes here
                                                  * anyway (copy_step_live, pages.c). The SEL list's copy stays) */
    if (playing() != ui.playing) {
        ui.playing = (uint8_t)playing();
        if (!ui.playing)
            rec_off();
    }
    cc_out_mutes();
    mix_send();
    kits_check();
    for (int t = 0; t < NTRK; t++) {             /* each track's arp KEYS and STEPS for the sequencer (140b9ab) */
        seq.player[t].arp_chords = (uint8_t)arp_chords(t);
        seq.player[t].arp_steps = proj.trk[t].wv_plays >> 4;
    }
    for (int t = 0; t < NTRK; t++)               /* each synth track's group for the sequencer (a MIDI track's: none) */
        seq.t[t].perc = (uint8_t)(is_midi(t) ? 0 : proj.trk[t].wv_plays >> GRP_SHIFT & 3u);
    if (cur_scene() != ui.scene_seen) {
        if (ui.scene_seen != 0xFF)               /* not boot's first catch-up: no Program Change for that */
            cc_out_scene(cur_scene());            /* (MIDI: its Program Change, midicc.c) */
        ui.scene_seen = (uint8_t)cur_scene();
        ui.scene_pg = (uint8_t)(cur_scene() / 16);   /* (the keys follow the scene playing to its page) */
        proj.trk[AUX_BRAIN].par[TP_E2] = pats.scene[cur_scene()].brain_key % 12u;
        proj.trk[AUX_BRAIN].par[TP_E3] = pats.scene[cur_scene()].brain_scale % NBS;
        if (ui.in.bar * 16 >= tp_len(tpat(sel_trk())))
            ui.in.bar = 0;
    }
    eng_midi_trk = proj.rsv[3] & OTHER_CH_OFF ? 0xFFu : (uint8_t)inst_trk();   /* channels 12-16's track (none: OTHER
                                                 * CHANNELS ignore), for the interrupt's midi_in */
#ifdef PLAT_HOST
    dirty_ok = 0;                                /* (MIDI in is a frame of its own for the guard) */
#endif
    cc_in_drain();                               /* MIDI in: the CC map, the scenes (midicc.c) */
    drawn_take();                                /* (what the render writes, as this frame follows, draws and lights
                                                  * it: one moment's) */
    if (seq.rec && playing() && steps_page(ui.page) && is_seqt(sel_trk()) && !ui.in.held &&
        drawn.step[sel_trk()] / 16 != ui.in.bar) { /* live recording: the bar shown follows the playhead (the user,
                                                  * 2026-12-04: a take that grows the pattern shows its new bars) */
        ui.in.bar = ui.in.bar_want = (uint8_t)(drawn.step[sel_trk()] / 16);
        ui.in.bar_cut = 0xFF;
    }
    ed_check();                                  /* (the frame's own asynchronous changes - the scene or the pattern a
                                                  * cue brought in, the bar a take moved to - before anything below
                                                  * draws or predicts from them) */
    if (pat_no_room) {                           /* a step written with no page free (pattern.c pat_stw): it went nowhere */
        pat_no_room = 0;
        say_no(S_NO_ROOM, S_THE_PATTERNS_ARE_FULL);
    }
    if (seq.note_dirty) {                        /* (local fork) a take wrote notes or the weave */
        mv_written();                            /* (an open move/rotate preview: the write is not its) */
        seq.note_dirty = 0;
        take_drain();                            /* (into its undo stage) */
        dirty_allow();
        mark_dirty();
    }
    {                                            /* where live recording writes: REPLACE clears only that track (a THROW
                                                  * take: the throws; a WEAVE take records no track's steps) */
        int st = sel_trk();
        seq.rec_target = (uint8_t)(st == AUX_BRAIN || st == AUX_PUNCH ? st : st == AUX_WEAVE ? 0xFF : inst_trk());
    }
    seq.rec_auto = (uint8_t)(rec_mode() == 0);
    seq.rec_replace = (uint8_t)(rec_mode() == 2);
    seq.rec_extend = (uint8_t)(rec_mode() == 3);
    ink_follow();
    if (ui.wv_latched && !proj.trk[AUX_WEAVE].par[TP_E1]) {   /* latch off: the latched weaves end */
        ui.wv_latched = 0;
        seq.wv_live = ui.wv_held;
    }
    autosave();
    mod_take();                                  /* (MOD VIEW: the engine's values for this frame's pictures) */
    tk_predict();                                /* (what each key plays next, for the tick: after everything this frame
                                                  * changes, before its draw) */
    draw_header();
    if (lst.open && !ui.card)
        draw_list();                              /* row canvases fit the strip: no replay of the whole list */
    else
        gfx_bands(draw_page, ui.sig, sizeof ui.sig / sizeof ui.sig[0], GB_MAIN);
#ifdef PLAT_HOST
    if (cell_frame == ui.frame)
        host_cell_check();                       /* (cellcheck: the cells drawn alone against the page drawn whole) */
#endif
    if (!(lst.open && !ui.card) && !(ui.card && band != &BANDS[0])) {   /* (large type: a card over them too) */
        draw_tag();
        gfx_bands(draw_knobs, ui.sig, sizeof ui.sig / sizeof ui.sig[0], GB_KNOBS);   /* (local fork: in bands) */
    }
    draw_footer();
    leds();
    speak();
    ann_tick(plat_ms());
    scope_idle();
    ui.frame++;
}

void ui_input_only(void) { input(); tk_predict(); /* (what each key plays next: the tick's) */ }
void ui_input_swallow(void)                      /* the splash's frames (app.c): what is pressed or turned now does
                                                  * nothing, then or after (a button held through the end is used; a
                                                  * key held is not a new press; the detents are read and dropped) */
{
    ui.btn = plat_buttons();
    ui.btn_used |= ui.btn;
    ui.keys = tk_keys;
    for (int e = 0; e < NE; e++)
        (void)plat_enc(e);
}
void ui_redraw(void)                             /* every band drawn again at the next frame (their signatures forgotten) */
{
    for (uint32_t i = 0; i < sizeof ui.sig / sizeof ui.sig[0]; i++)
        ui.sig[i] = 0;
}
