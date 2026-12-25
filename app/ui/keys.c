/* SPDX-License-Identifier: MPL-2.0 */
/* The input's keys.c: the keys: chords, punch-ins, scenes, the track picked, a key down. A part of ui.c, which says the order. */

/* ------------------------------------------------------------- keys --- */
static void chord_add(int note)
{
    for (int i = 0; i < ui.in.nchord; i++)
        if (ui.in.chord[i] == note)
            return;
    if (ui.in.nchord < 8)
        ui.in.chord[ui.in.nchord++] = (uint8_t)note;
}
static void chord_remember(int note)   /* the key's note into the chord down, and the chord is what a step writes next */
{
    ui.in.tap_copy = 0;                   /* (a note played names the notes again: that replaces the copy, which has no
                                        * exit press of its own - the owner, 2026-11-20) */
    chord_add(note);
    for (int i = 0; i < SN && i < ui.in.nchord; i++)
        ui.in.rem[i] = ui.in.chord[i];
    ui.in.nrem = (uint8_t)(ui.in.nchord > SN ? SN : ui.in.nchord);
}
static void chord_del(int note)
{
    for (int i = 0; i < ui.in.nchord; i++)
        if (ui.in.chord[i] == note) {
            for (int j = i; j + 1 < ui.in.nchord; j++)
                ui.in.chord[j] = ui.in.chord[j + 1];
            ui.in.nchord--;
            return;
        }
}
/* the throws on the keys (Throws, the THROW track): the lower octave the drums', the upper the melodic tracks'. White
 * 16 throws at both: held, for the throws under the hand (one held already gets the other group too); tapped, until it
 * is tapped again. ui.px_held: the keys down, as their throws' bits */
static uint32_t px_both(uint32_t m) { return ui.px_mode & (PXB_ON | PXB_HELD) ? m | (m & 0xFFFu) << 16 | m >> 16 : m; }
static void punch_sync(uint32_t was)             /* the keys' throws from WAS to what is held now (a latched one stays) */
{
    const uint32_t now = px_both(ui.px_held), d = (was ^ now) & ~ui.punch_latched;
    for (int fx = 0; fx < 32; fx++)
        if (d >> fx & 1u)
            engine_punch(fx, now >> fx & 1u, -1);
}
static void punch_key(int k, int on)
{
    const int fx = punch_of_key(k);
    const uint32_t was = px_both(ui.px_held);
    if (fx < 0 && k != PXB_KEY)
        return;
    if (rec_live()) {                            /* (local fork) it writes the throw track's pattern during a take:
                                                  * a level joined to the take's, closed as soon as it is let go */
        if (on)
            undo_take_more(AUX_PUNCH, cur_pat(AUX_PUNCH), 0);
        else
            undo_shut();
    }
    if (k == PXB_KEY) {
        if (on) {
            ui.px_mode = (uint8_t)((ui.px_mode & PXB_ON) | PXB_HELD | (ui.px_held ? PXB_USED : 0));
            ui.px_ms = plat_ms();
        } else {
            if (!(ui.px_mode & PXB_USED) && plat_ms() - ui.px_ms < 400u) {
                ui.px_mode ^= PXB_ON;
                say_bb(S_BOTH_GROUPS, ui.px_mode & PXB_ON ? S_ON : S_OFF);
            }
            ui.px_mode &= PXB_ON;
        }
        punch_sync(was);
        return;
    }
    if (!on) {
        ui.px_held &= ~(1u << fx);
        punch_sync(was);
        return;
    }
    punch_remember(fx + 1);                      /* (the effect kind's slot, and the copy a played throw replaces, as a
                                                  * note played replaces the notes' - chord_remember: it is the effect
                                                  * slice's whichever track is selected) */
    ui.px_mode |= ui.px_mode & PXB_HELD ? PXB_USED : 0;
    if (proj.trk[AUX_PUNCH].par[TP_E1]) {            /* latch: a press starts it, the next ends it (both groups': one of
                                                      * them off yet, both on) */
        const uint32_t m = px_both(1u << fx), off = (ui.punch_latched & m) == m;
        for (int i = 0; i < 32; i++)
            if (m >> i & 1u && (ui.punch_latched >> i & 1u) == off)
                engine_punch(i, !off, -1);
        ui.punch_latched = off ? ui.punch_latched & ~m : ui.punch_latched | m;
        return;
    }
    ui.px_held |= 1u << fx;
    punch_sync(was);
}
/* a song slot inserted at (added) or deleted from AT while the song plays: the slot playing keeps playing (a deleted
 * one: the slot now in its place comes at the bar line, for all its bars; bar_end stays put while song_rep > 1) */
static void song_edited(int at, int added)
{
    const song_t *sg = &pats.song;
    if (!seq.song_on || !playing())
        return;
    if (seq.cl_on && (added ? at <= seq.cl_slot : at < seq.cl_slot))   /* (a loop of a change: the same slot's) */
        seq.cl_slot = (uint8_t)(seq.cl_slot + (added ? 1 : -1));
    if (added ? at <= seq.song_pos : at < seq.song_pos)
        seq.song_pos = (uint8_t)(seq.song_pos + (added ? 1 : -1));
    else if (!added && at == seq.song_pos && at < sg->len)
        seq.song_rep = (uint8_t)((sg->slot[at].rep ? sg->slot[at].rep : 1) + 1);
}
/* a scene: stopped, at once; playing, cued (SCENE_BAR / SCENE_END; the scene playing while another waits:
 * the cue is off) */
static void scene_go(int n, int when)
{
    int cur = cur_scene();
    char t[16];
    if (!pats.scene[n].used) {
        undo_arr();
        ui.scene_from = (uint8_t)cur;            /* (what an undo of the scene made goes back to: a key's press, the
                                                  * PRESET knob's and MIDI's too) */
        pats.scene[n] = pats.scene[cur];
        pats.scene[n].used = 1;
        if (pats.scene_mod[n]) {                 /* (ours, S22: the scene's MOD column in a stage of its own above the
                                                  * scenes', opened once theirs is written, so one undo takes both;
                                                  * none when it changes nothing) */
            undo_join();
            undo_mod(mod_pat_now(), 0, UNDO_RUN_MS);
            pats.scene_mod[n] = 0;               /* (a new scene's MOD: none, "-") */
        }
        mark_dirty();
        num_s((uint32_t)n + 1u, bpe_cat(t, S_S));
        say_bs(S_NEW_SCENE, t);
    }
    engine_scene(n, playing() ? when : SCENE_NOW);
    proj.scene = (uint8_t)n;
    if (rec_live() && undo_take && undo_rec_trk < NSEQT) {   /* (local fork) the take goes on into the new scene's
                                                  * pattern for its track: its own stage, joined to the take's.
                                                  * engine_scene only queues the change, so cur_pat is the old one) */
        int np = pats.scene[n].pat[undo_rec_trk] < NPATT ? pats.scene[n].pat[undo_rec_trk] : 0;   /* ("-": 0, the
                                                  * sequencer's mapping) */
        undo_take_more(undo_rec_trk, np, 1);
        undo_rec_pat = (uint8_t)np;
    }
}
static int scene_when(void)                      /* SWITCH SCENES AT (HOME + PRESETS and the knob too, as the white
                                                  * keys: #54) */
{
    return SCENE_AT[scene_at()];
}
static int scene_aim(void) { return seq.cue < NSCENE ? seq.cue : cur_scene(); }   /* the knob steps from the cue */
static int scene_next(int d)                    /* PRESETS (HOME held anywhere, Arrange alone): the next scene in use
                                                 * from the cue, round; it makes none (a white key does: #28) */
{
    int n = scene_aim();
    for (int i = 0; i < NSCENE; i++) {
        n = ((n + d) % NSCENE + NSCENE) % NSCENE;
        if (pats.scene[n].used)
            break;
    }
    return n;
}
static void scene_key(int k, int w, int when)    /* a white key on Arrange; again while its scene waits: now */
{
    char t[8];
    ui.kmode[k] = KM_SCENE;
    ui.knote[k] = (uint8_t)w;
    ui.scene_from = (uint8_t)cur_scene();        /* (a long hold asks to clear it: scene_hold) */
    ui.scene_made = (uint8_t)!pats.scene[w].used;
    if (playing() && seq.cue == w && w != cur_scene())
        when = SCENE_NOW;
    else if (playing() && w != cur_scene()) {
        num_s((uint32_t)w + 1u, bpe_cat(t, S_S));
        {
            char wb[BPE_STR_MAX + 1];
            sp_msg(t, bpe_str(scene_at_name(when), wb), 0);
        }
    }
    scene_go(w, when);
}
/* a scene's key held to clear it: what its press did is taken back first, so the scene playing stays while LOOM-8
 * asks (a cue withdrawn; a scene the press made, a copy, empty again and the one before it back). 1: nothing to ask */
static int scene_hold(int w)
{
    int from = ui.scene_from;
    char t[8];
    if (seq.cue == w) {
        engine_scene(cur_scene(), SCENE_BAR);    /* (the scene playing again: the cue is off) */
        proj.scene = (uint8_t)cur_scene();       /* (and the project's: scene_go set it at the press; left there, a
                                                  * clear of the scene cued left it on a cleared scene) */
    }
    if (!ui.scene_made)
        return 0;
    if (cur_scene() == w && from < NSCENE && from != w) {
        engine_scene(from, SCENE_NOW);           /* (a copy of it: nothing changes to the ear) */
        proj.scene = (uint8_t)from;
    }
    pats.scene[w].used = 0;
    num_s((uint32_t)w + 1u, bpe_cat(t, S_S));
    say_bs(S_EMPTY, t);
    return 1;
}
static void track_select(int t)
{
    const int was_mod = mod_sel(), was_thr = proj.trk_sel == AUX_PUNCH, on_edit = page_group(ui.page) == G_EDIT;
    if (t != AUX_MOD)
        t = (t % NALLTRK + NALLTRK) % NALLTRK;
    if (t == proj.trk_sel)
        return;
    engine_keys_off(sel_trk());
    /* A key down, and the page an editor was opened on, name cells of the track they were pressed or opened on, not the
     * kind's slot: they never cross a track change, so they are cleared here first - in the slice that is about to be
     * put aside or kept, before the swap below (the fields sit in the slice for one struct, not to be carried) */
    ui.in.nchord = 0;
    ed_end();                                    /* (the selection with them: the steps were this track's) */
    if (was_mod) {                               /* (ours, beside S13) MOD let go: the slice is T1's kind's again,
                                                  * its own bar back (put aside on entering), no step of the Lanes
                                                  * page held in it */
        const int kd = content_kind(sel_trk());
        ui.in.step_arm = 0;
        ui.in.held_first = 0;
        ui.in.bar = kinds[kd].bar;
    } else if (ui.in.bar != ui.in.bar_cut)       /* the bar chosen, kept for the kind's next track (55332d1) */
        ui.in.bar_want = ui.in.bar;
    in_kind_swap(content_kind(sel_trk()), content_kind(t < NALLTRK ? t : 0));   /* (what the swap carries is the kind's
                                                  * slot: the copy, the remembered note, effect and shown sound, the
                                                  * bar; two tracks of one kind keep it - the carry a chord played on
                                                  * COND is what a pad track's tap writes. The MOD track: T1's,
                                                  * sel_trk's while it is picked) */
    proj.trk_sel = (uint8_t)t;
    if (!is_aux(t)) {
        ui.last_inst = (uint8_t)t;
        band_follow();
    }
    if (t == AUX_MOD) {                          /* LEARN stays armed off the MOD track (a knob on another track's page,
                                                  * #105); back on it with none turned, it ends. The MOD track: its
                                                  * page (Arrange, Song and GLO's stay) */
        ui.mod_learn = 0;
        int b = PAGE_BTN[page_group(ui.page)].btn;
        kinds[content_kind(sel_trk())].bar = ui.in.bar;   /* (ours) T1's kind's bar put aside: the Lanes page's
                                                  * steps are bars of their own, from bar 1 */
        ui.in.step_arm = 0;
        ui.in.held_first = 0;
        ui.in.bar = 0;
        if (b != B_HOME && b != B_GLO && ui.page != P_MOD) {
            ui.mod_from = ui.page;               /* (ALGORITHM past the MOD track comes back here: #54) */
            ui.page = P_MOD;
        }
    } else {                                     /* (ours, beside #54) a track with fewer pages: back to the button's
                                                  * first; off the MOD track, the page it was reached from */
        int g;
        if (was_mod && ui.page == P_MOD)         /* off the MOD track: the page it was reached from (#54: LFO, past
                                                  * MOD with ALGORITHM, came out on Steps) */
            ui.page = ui.mod_from > P_BAND && ui.mod_from != P_MOD ? ui.mod_from : P_STEPS;
        if ((ui.page == P_THROWS || ui.page == P_NOFX) && ui.alg_from)   /* the last track had no such page: the one turned from (#129) */
            ui.page = ui.alg_from;
        else if (was_thr && ui.page == P_THROWS && ui.thr_edit)   /* off the THROW track: EDIT's pages again */
            ui.page = P_ENGINE;
        ui.alg_from = 0;
        if (t == AUX_PUNCH)
            ui.thr_edit = (uint8_t)on_edit;
        g = page_group(ui.page);
        if (grp_index(ui.page) < 0) {
            const uint8_t pg = (uint8_t)grp_page(g, 0);
            if (pg == P_THROWS || pg == P_NOFX)
                ui.alg_from = ui.page;
            ui.page = pg;
        }
    }
    ui.touched = -1;
    if (t != AUX_MOD) {                          /* the bar shown inside the new track's pattern: past its end, a tap
                                                  * wrote a step there and made it longer, unasked (a tester's T2 grew
                                                  * to 32 from T1's bar 2, 2026-12-04). The bar chosen is kept, so a
                                                  * longer track further on shows it again (bar 2 of T3 and T5, past a
                                                  * 16-step T4); moved on the shorter one, the bar moved there counts.
                                                  * (Ours: the bar is the kind's, kinds[]) */
        ui.in.bar_cut = 0xFF;
        ui.in.bar = ui.in.bar_want;
        if (is_seqt(t) && ui.in.bar * 16 >= tp_len(tpat(t)))
            ui.in.bar = ui.in.bar_cut = (uint8_t)((tp_len(tpat(t)) - 1) / 16);
    }
    if (ui.rec_armed)
        step_rec_start();
    if (ui.in.dsound >= DL_NSOUND)
        ui.in.dsound = 0;
}
/* Band arrived on (or a project loaded there). Its track is one of T1-T8: with another picked (COND, THROW, WEAVE, MOD, an
 * effect's), the instrument played last. ROLE and ENGINE are its list's, or start from its sound as it is now (band_follow) */
static void band_pick(void)
{
    if (mod_sel() || is_aux(sel_trk()))
        track_select(band_trk());                /* (band_follow with it) */
    else
        band_follow();
}
/* ALGORITHM (and PRESETS on Mix) through the tracks the page has: Mix its strips (T1-T8, FX I, FX II), every other
 * page the tracks that play (T1-T8, the conductor, the throws, the weave), Band T1-T8
 * (MIXT's first eight) */
static void track_step(int e)
{
    static const uint8_t MIXT[10] = {0, 1, 2, 3, 4, 5, 6, 7, AUX_FX1, AUX_FX2};
    static const uint8_t SEQT[12] = {0, 1, 2, 3, 4, 5, 6, 7, AUX_BRAIN, AUX_PUNCH, AUX_WEAVE, AUX_MOD};
    const uint8_t *L = ui.page == P_MIX || ui.page == P_BAND ? MIXT : SEQT;
    int N = ui.page == P_MIX ? 10 : ui.page == P_BAND ? NTRK : 12, i, d = e > 0 ? 1 : -1, n = e > 0 ? e : -e,
        cur = mod_sel() && ui.page != P_MIX ? AUX_MOD : sel_trk();
    if (ui.page == P_MOD && mod_sel()) {         /* the MOD page: ALGORITHM through its lanes, then on to the tracks */
        uint8_t ix[NMODL];
        int nl = mod_lanes_now(ix), at = ui.mod_lane < nl ? ui.mod_lane : nl - 1;
        if (nl && at + d >= 0 && at + d < nl) {  /* (ours, S40: unsaid - the page names it, "2/3 smooth", and the
                                                  * reader reads the page again, sp_trk_sig) */
            ui.mod_lane = (uint8_t)(at + d);
            return;
        }
    }
    for (i = 0; i < N && L[i] != cur; i++)
        ;
    if (i == N) {                                /* (not in the list: from where it would sit) */
        for (i = 0; i < N && L[i] < cur; i++)
            ;
        if (d > 0)
            n--;
    }
    i = ((i + d * n) % N + N) % N;
    if (L[i] == AUX_WEAVE && ui.page == P_ARRANGE)   /* (Arrange has no WEAVE row: past it) */
        i = ((i + d) % N + N) % N;
    if (L[i] == AUX_MOD && page_group(ui.page) == G_GLO)   /* (nor GLO's pages anything of MOD's: its keys play T1 there) */
        i = ((i + d) % N + N) % N;
    if (L[i] == AUX_MOD)
        ui.mod_lane = (uint8_t)(d > 0 ? 0 : NMODL - 1);   /* (its first lane from below, its last from above) */
    track_select(L[i]);
}
static void solo_begin(int trk) { ui.solo |= (uint16_t)(1u << trk); }   /* a track joins the solo (Mix: the others
                                                  * muted at the mixer while it lasts, mix_send; the host's `solo`) */
static void solo_end(void)
{
    ui.solo_lat = 0;
    ui.solo = 0;
}
/* the keys as a keyboard for the selected track (the play pages; Steps with SEQ held or while recording): they
 * play it and set what a step press writes; step record writes the cursor step */
static void weave_key(int k, int on);           /* (below: the weave) */
/* a sound page's own button held on its pages (EDIT on Engine...): the keys play, and ALGORITHM turns EDIT's engine */
static int page_btn_held(int b)
{
    return (ui.btn >> b & 1u) && PAGE_BTN[page_group(ui.page)].btn == b;
}
static int tk_take(int k, int trk, int note);   /* (below key_down: the keys on time) */
static int free_keys(void)   /* free play on Steps, SEQ not held and not recording: the keys a keyboard (LOOM 45e16aed) */
{
    return ui.freeplay && ui.page == P_STEPS && !is_aux(sel_trk()) && !(ui.btn >> B_SEQ & 1u) && !ui.rec_armed &&
           !seq.rec && !seq.rec_wait;
}
static void keyboard_down(int k)
{
    int trk = sel_trk(), b = ordinal(BLACK_K, 11, k), srec = ui.rec_armed && !playing();
    if (trk == AUX_BRAIN) {
        ui.kmode[k] = KM_BRAIN;
        ui.knote[k] = (uint8_t)key_note(k);
        engine_brain_key(key_note(k), 1);
        chord_remember(key_note(k));
        if (srec)
            step_rec_key(key_note(k), 0);
        return;
    }
    if (trk == AUX_WEAVE) {                      /* the WEAVE track: white keys 1-10 weave T1-T8, COND, THROW */
        ui.kmode[k] = KM_WEAVE;
        weave_key(k, 1);
        return;
    }
    if (trk == AUX_PUNCH) {
        ui.kmode[k] = KM_PUNCH;
        punch_key(k, 1);
        if (srec) {                              /* (both groups': the other's too, on the step the keys write; white 16
                                                  * pressed after them, theirs) */
            const uint32_t m = px_both(k == PXB_KEY ? ui.px_held : punch_of_key(k) >= 0 ? 1u << punch_of_key(k) : 0);
            const int down = ui.srec_down + (k != PXB_KEY);
            for (int i = 0; i < 32; i++)
                if (m >> i & 1u)
                    step_rec_key(i + 1, 0);
            if (m)
                ui.srec_down = (uint8_t)down;    /* (the keys down, not the throws) */
        }
        return;
    }
    if (is_aux(trk))
        trk = inst_trk();                        /* FX tracks: the keys audition the instrument selected last */
    if (b >= 0 && is_drum(trk) && (ui.btn >> B_SEQ & 1u) && !srec && !rec_live() && !steps_page(ui.page)) {
        ui.kmode[k] = KM_IDLE;                   /* a kit's page, SEQ held: a black key picks the key it edits without a
                                                  * sound (as on Steps; alone it picks and plays it, playing too) */
        ui.btn_used |= 1u << B_SEQ;              /* (SEQ's release then stays on this page) */
        dsound_show(key_sound(k) - 1);
        say_bs(S_KEY, DL_SOUND_NAME[ui.in.dsound]);
        return;
    }
    {
        int note = is_drum(trk) ? key_sound(k) : key_note(k);
        ui.kmode[k] = KM_PLAY;
        ui.knote[k] = (uint8_t)note;
        if (!tk_take(k, trk, note))              /* (the tick played it at its press: app_tick) */
            engine_key(trk, note, 1, 127);
        chord_add(note);
        if (is_drum(trk)) {                      /* a drum key: its sound is the one shown (Steps with SEQ held; a
                                                  * black key on the sound pages picks the key the knobs edit) */
            if ((steps_page(ui.page) || b >= 0) && ui.in.dsound != note - 1) {   /* (a black key on a kit's page picks
                                                  * the key it edits and plays it, playing too: as on Steps, 2026-12-04) */
                dsound_show(note - 1);
                if (!steps_page(ui.page) || !playing())
                    say_bs(S_KEY, DL_SOUND_NAME[ui.in.dsound]);
            }
        } else if (!is_aux(sel_trk())) {
            chord_remember(note);
            if (ui.page == P_EUC && eu_get(trk, EU_PULSES) && !pat_none(trk)) {   /* (Euclid's note: the key played on its
                                                  * page; seam 7: one stage, with the step record's when armed) */
                const int pt = pat_edit(trk, UNDO_RUN_MS);
                if (pt >= 0) {
                    eu_put(trk, pt, EU_NOTE, note);
                    mark_dirty();
                }
            }
        }
        if (srec && !is_aux(sel_trk()))
            step_rec_key(note, 0);
    }
}
/* PAT LEN: HOME uses raw detents throughout; the ordinary (accelerated) turn keeps bar snapping above 64. */
static int len_turn(int n, int e, int clicks)
{
    const int b = (int)seq_bar_six(&pats);
    if (home_held())
        return clampi(n + clicks, 1, NSTEP);
    for (; e > 0; e--)
        n += n >= 64 ? b - n % b : 1;
    for (; e < 0; e++)
        n -= n > 64 ? (n % b ? n % b : b) : 1;
    return clampi(n, 1, NSTEP);
}
/* the last bar OCT reaches: the first four bars always, else one past the pattern's (to write one more), 16 at most */
static int bar_last(void)
{
    if (!is_seqt(sel_trk()))
        return NBAR - 1;                         /* (the WEAVE track: 64 steps) */
    int n = (tp_len(tpat(sel_trk())) + 15) / 16;
    return n < NBAR ? NBAR - 1 : n < NSTEP / 16 ? n : NSTEP / 16 - 1;
}
/* a picked row's result, as action_run reports it: it stayed where it is (refused, or done in place such as the lane
 * picked or a child list opened), it completed (the caller decides the exit: up one list, or a project's, all levels),
 * or it asked a question (the list waits under it, and the answer takes the same exit) */
enum { AR_STAY, AR_DONE, AR_ASK };
static int act_res;                               /* the operation running's own result: 0 it did what was asked, -1 it
                                                   * refused (a save that did not write, a paste of another kind, a full
                                                   * pool). A message alone is not a refusal: "PASTED, LOCKS FULL"
                                                   * completed. Only a completed row leaves the list */
static uint8_t pend_act, pend_list;               /* the row a question waits under: its action, and that a list's
                                                   * row asked it (not a shortcut's) */
static void list_done(int a);                     /* (below: where a completed row leaves the lists) */
static void ask_end(int yes);
static void act_clear_scene(void);
static void act_save_slot(int slot);
static void weave_set(int t, int from, int pat, int rule);   /* (below: the weave) */
static void pattern_octave(int t, int d);          /* (below) */
/* a white step key under the steps' own list or a latched lock / trick editor: it changes the selection instead of
 * writing a note or a step (Q1); the one predicate key_down and key_plays share (chord mode's keys are notes: it writes
 * the chord, so it is not one) */
static int sel_key(int k) { return ed_sel_keys() && ordinal(WHITE_K, 16, k) >= 0; }
/* Q1: the first white step key down replaces the selection, a key pressed while another step is down adds to it. Only
 * the keys down are held (ui.in.held): the selection stays when they are let go. */
static void step_sel_key(int k, int w)
{
    if (!ui.in.held && !(smv.on && smv.rot))
        mv_end();                                /* (nothing held: any gesture before is over; ROTATE's turn goes on) */
    if (ui.in.held && smv.keys) {                /* (steps moved: their original keys are still down) */
        ui.kmode[k] = KM_IDLE;
        return;
    }
    ui.kmode[k] = KM_STEPSEL;
    if (ui.in.held) {                            /* (another step down: it adds) */
        ui.in.sel |= (uint16_t)(1u << w);
        ui.in.held_multi = 1;
    } else {                                     /* (the first step down: it replaces) */
        ui.in.sel = (uint16_t)(1u << w);
        ui.in.sel_first = (uint8_t)w;
        ui.in.held_first = (uint8_t)w;
        ui.in.held_multi = 0;
    }
    ui.in.held |= (uint16_t)(1u << w);
    ui.in.held_used = 1;
    ui.touched = -1;
}
/* The last step key let go: an editor that owns the steps latches, so its page and its selection stay with it. With no
 * editor, the hold's temporary page and a selection only a temporary editor's list took end with the key. Closing a
 * page's own list is the caller's, not this: a KM_STEP key pressed first let go dismisses it as it always did, and the
 * steps' own keys do not dismiss a list they do not own (one that opened after HOME). */
static void step_last_go(void)
{
    if (ui.in.ed)
        return;                                  /* (an editor latches: its page and its steps are its own till it ends) */
    ui.in.edpg = 0;                              /* (a kit's temporary page lasts to the last release) */
    sel_release();                               /* (a selection a temporary editor's list took ends with it) */
}
static void step_let_go(int w)                    /* a step's key let go under the steps' own list or a latched lock /
                                                   * trick editor: its bit down, its release no tap, no length, no
                                                   * copy; the last one ends the hold's temporary page if neither owns
                                                   * the steps (HOME first) */
{
    ui.in.step_arm &= (uint16_t)~(1u << w);
    ui.in.len_key = 0;
    ui.in.held &= (uint16_t)~(1u << w);
    if (ui.in.held)
        ui.in.held_first = (uint8_t)__builtin_ctz(ui.in.held);
    else {
        ui.in.held_pg = 0;
        if (!(lst.open && lst.step))             /* (the steps' own list owns the selection: it stays until it closes) */
            step_last_go();
    }
    ui.touched = -1;
}
/* Keep the key handlers and button_up out of input: smaller linked code at -Oz (SYNC, 2026-12-14). */
/* Mix's keys, on Mix or with GLO held: 1 when k is one of them (FX I and II's, and the track picked, on Mix alone) */
static int mix_key(int k, int b, int w)
{
    static const uint8_t T[11] = {0, 1, 2, 3, 4, 5, 6, 7, AUX_FX1, AUX_FX2, 0xFF};
    const int on_mix = ui.page == P_MIX, kh = mix_kit_hold();
    if (b >= 0) {
        if (T[b] == 0xFF || (!on_mix && T[b] >= NTRK))
            return on_mix;
        ui.kmode[k] = KM_SOLO;                   /* a tap mutes its audio, a hold solos it (holds()); FX I and II:
                                                  * picked only (no mute) */
        ui.knote[k] = T[b];
        if (on_mix)
            track_select(T[b]);
        if (T[b] < NTRK && home_held()) {         /* HOME held: its solo on or off (it stays: SOLO; several: together) */
            ui.kmode[k] = KM_IDLE;
            ui.btn_used |= 1u << B_HOME;          /* (HOME's own release: nothing) */
            ui.solo ^= (uint16_t)(1u << T[b]);
            ui.solo_lat = ui.solo;
            if (ui.solo >> T[b] & 1u)
                say_bs(S_SOLO, TRACK_NAME[T[b]]);
            else
                say_bs(S_SOLO_OFF, 0);
            return 1;
        }
        if (T[b] < NTRK && (ui.btn >> B_SEL & 1u)) {   /* SEL held: wet only (again: on), at once */
            ui.kmode[k] = KM_IDLE;
            ui.solo_tap_trk = 0xFF;
            mix_put(T[b], proj.mixm[T[b]] == MIX_WET ? MIX_ON : MIX_WET);
            mix_say(T[b]);
        }
        return 1;
    }
    if (w >= 0 && kh >= 0) {                     /* a kit's black key held: white keys 1-11 its keys' audio */
        const int t = ui.knote[kh] & 0x7F;
        ui.knote[kh] |= 0x80;                    /* (its release then leaves the track as it is, and no solo) */
        if ((ui.solo & ~ui.solo_lat) >> t & 1u)
            ui.solo &= (uint16_t)~(1u << t);
        if (w < NDRUM)
            mix_sound(t, w);
        return 1;
    }
    return 0;
}
/* Band writes no steps: a kit's white keys (w: the white key, -1 a black one) do nothing there, its black keys pick and
 * play its sounds */
static int band_idle_key(int w) { return ui.page == P_BAND && w >= 0 && is_drum(sel_trk()); }
static __attribute__((noinline)) void key_down(int k)
{
    int trk = sel_trk(), w = ordinal(WHITE_K, 16, k), b = ordinal(BLACK_K, 11, k), p = ui.page;
    ui.kmode[k] = KM_NONE;
    ui.key_t[k] = plat_ms();
    if (ui.ask) {
        if (ui.ask_yes == act_clear_scene && w >= 0)   /* CLEAR SCENE?: a scene's key (that one again too) is no */
            ask_end(0);
        return;
    }
    if (ui.btn >> B_SAVE & 1u) {
        ui.kmode[k] = KM_SAVE;
        ui.knote[k] = (uint8_t)(w < 0 ? 255 : w);
        return;
    }
    if (ui.btn >> B_GLO & 1u) {                  /* GLO held: Mix's keys from any page, the page and the track kept (#71);
                                                  * the others nothing: no sound, no step, no selection's key */
        mix_key(k, b, w);
        return;
    }
    if (sel_key(k) && (lst.open || !home_held())) {   /* the same white keys on Steps and a kit's sound pages */
        step_sel_key(k, w);
        return;
    }
    if (band_idle_key(w)) {                      /* (a list open too) */
        ui.kmode[k] = KM_IDLE;
        return;
    }
    if (lst.open) {
        keyboard_down(k);
        return;
    }
    if (home_held()) {                           /* (HOME shifts the knobs and buttons; its white keys on Arrange tap
                                                  * the tempo and nothing else: no note, no step, nothing recorded; on
                                                  * Mix, HOME + a black key solos: mix_key) */
        if (p == P_ARRANGE && w >= 0)
            tempo_tap();
        if (p == P_MIX && b >= 0)
            mix_key(k, b, w);
        return;
    }
    if (p == P_GLFO && w >= 0 && w < NDRUM + 1) {   /* the shared LFO on a kit: white keys 1-11 its sound, 12 every one */
        set_tp(AUX_BRAIN, TP_P1, w == NDRUM ? 0 : w + 1);
        if (w == NDRUM)
            say_bb(S_KIT_SOUND, S_ALL);
        else
            say_bs(S_KIT_SOUND, DL_SOUND_NAME[w]);
        return;
    }
    if (p == P_GLFO && b >= 0 && b < NTRK) {     /* the shared LFO: black keys 1-8 the tracks it moves */
        int q = b < 4 ? TP_LX : TP_LX2, bit = 1 << (b & 3);
        uint8_t v = proj.trk[AUX_BRAIN].par[q];
        set_tp(AUX_BRAIN, q, (v & 15) ^ bit);
        say_bs(proj.trk[AUX_BRAIN].par[q] & bit ? S_LFO_ON : S_LFO_OFF, TRACK_NAME[b]);
        return;
    }
    if (p == P_ARRANGE || p == P_SONG) {
        if (w >= 0) {
            if (p == P_SONG) {
                song_t *sg = &pats.song;
                int at = ui.name_slot < sg->len ? ui.name_slot + 1 : sg->len;   /* after the slot picked (or at the end) */
                if (sg->len >= NSONG) {
                    say_no_bb(S_SONG_FULL, S_64_SLOTS_AT_MOST);
                    return;
                }
                undo_arr();
                for (int i = sg->len; i > at; i--)
                    sg->slot[i] = sg->slot[i - 1];
                sg->slot[at].scene = (uint8_t)(ui.scene_pg * 16 + w);
                sg->slot[at].rep = at ? sg->slot[at - 1].rep : SONG_REP_DEF;   /* the slot before's bars (the first: 4) */
                sg->slot[at].rise = 0;
                slot_tail_set(&sg->slot[at], 0);
                sg->len++;
                song_edited(at, 1);
                ui.name_slot = (uint8_t)at;              /* the knobs on the slot just added: its bars next */
                mark_dirty();
                {
                    char t[16];
                    num_s((uint32_t)sg->slot[at].scene + 1u, bpe_cat(t, S_S));
                    say_bs(S_INSERTED, t);
                }
                return;
            }
            {
                int kh = kit_mute_hold();
                if (p == P_ARRANGE && kh >= 0) {   /* a kit's black key held: white keys 1-11 its sounds' mutes */
                    ui.knote[kh] |= 0x80;            /* (its release then leaves the track as it is) */
                    if (w < NDRUM)
                        kit_sound_mute(ui.knote[kh] & 0x7F, w);
                    return;
                }
            }
            scene_key(k, ui.scene_pg * 16 + w, scene_when());
        } else if (b >= 0 && b < NSEQT) {
            ui.kmode[k] = KM_MUTE;
            ui.knote[k] = (uint8_t)b;
            if (is_drum(b))                         /* a kit: muted when let go, unless its sounds were (kit_mute_hold) */
                return;
            set_mute(b, !(seq.mute >> b & 1u));
            say_bs(seq.mute >> b & 1u ? S_MUTED : S_UNMUTED, TRACK_NAME[b]);
        } else if (b == MOD_BIT && p == P_ARRANGE) {   /* black key 11: the MOD track (its lanes freeze where they are) */
            set_mute(MOD_BIT, !(seq.mute >> MOD_BIT & 1u));
            say_bb(seq.mute >> MOD_BIT & 1u ? S_MUTED : S_UNMUTED, S_MOD);
        }
        return;
    }
    if (p == P_MOD) {                            /* the MOD page: white keys its steps (held: KNOB 4 their value) */
        if (w >= 0) {
            ui.kmode[k] = KM_STEP;
            if (!ui.in.held) {
                ui.in.held_first = (uint8_t)w;
                ui.in.held_used = 0;
                ui.in.held_multi = 0;
            } else
                ui.in.held_multi = 1;
            ui.in.held |= (uint16_t)(1u << w);
            ui.touched = -1;
        }
        return;
    }
    if (steps_page(p) && trk == AUX_WEAVE) {     /* WEAVE's steps: a tap adds the tracks last woven, again clears;
                                                  * held: black keys 1-10 its tracks, a later white key its end */
        wvpat_t *wp = &pats.weave[pats.scene[cur_scene()].weave % NPATT];
        if (w >= 0 && ui.wv_step >= WV_NSTEP) {
            ui.kmode[k] = KM_STEP;
            ui.wv_step = (uint8_t)(ui.in.bar % NBAR * 16 + w);
            ui.in.held_used = 0;
        } else if (w >= 0) {
            int s = ui.in.bar % NBAR * 16 + w, l = s - ui.wv_step + 1;
            ui.kmode[k] = KM_IDLE;
            if (l > 0) {
                undo_arr();
                wp->st[ui.wv_step].len = (uint8_t)(l > WV_NSTEP ? WV_NSTEP : l);
                ui.in.held_used = 1;
                mark_dirty();
            }
        } else if (b >= 0 && b < NSEQT && ui.wv_step < WV_NSTEP) {
            wv_step_t *st = &wp->st[ui.wv_step];
            uint32_t m = wv_mask(st) ^ 1u << b;
            undo_arr();
            ui.kmode[k] = KM_IDLE;
            st->m1 = (uint8_t)(m >> 8);
            st->m0 = (uint8_t)m;
            if (!st->len)
                st->len = 4;
            ui.in.held_used = 1;
            say_sb(TRACK_NAME[b], m >> b & 1u ? S_ADDED_TO_STEP : S_REMOVED_FROM_STEP);
            mark_dirty();
        }
        return;
    }
    if (steps_page(p)) {                         /* Steps and Bar */
        if (!is_seqt(trk))
            return;
        if (free_keys()) {                       /* free play: a keyboard (SEQ held: as without it, below) */
            keyboard_down(k);
            return;
        }
        if (pat_none(trk) && (w >= 0 || (ui.btn >> B_SEQ & 1u) || recording())) {   /* "-": no steps to write */
            ui.kmode[k] = KM_IDLE;
            say_nopat();
            return;
        }
        if (p == P_STEPS && ui.in.ed == ED_CHORD && !is_drum(trk)) {   /* chord mode: a key writes the chord */
            int note = key_note(k);
            ui.kmode[k] = KM_STEPCHORD;
            ui.knote[k] = (uint8_t)note;
            engine_key(trk, note, 1, 127);
            if (ui.in.chord_pool)
                pool_toggle(trk, ui.in.sel_pat % NPATT, note % 12);
            else
                step_chord_key(note);
            return;
        }
        if (b >= 0 && is_drum(trk) && !ui.in.held && (ui.btn >> B_SEQ & 1u) && !recording()) {
            ui.kmode[k] = KM_IDLE;               /* a kit, SEQ held: a black key picks its sound without a sound (the
                                                  * keys' other way round: below, a black key alone plays it) */
            dsound_show(b);
            say_bs(S_SOUND, DL_SOUND_NAME[ui.in.dsound]);
            return;
        }
        if ((ui.btn >> B_SEQ & 1u) || recording()) {   /* a keyboard: SEQ held, recording */
            keyboard_down(k);
            return;
        }
        if (w >= 0) {
            if (ui.in.held && smv.keys) {           /* (steps moved: their original keys are still down) */
                ui.kmode[k] = KM_IDLE;
                return;
            }
            if (!ui.in.held && !(smv.on && smv.rot))
                mv_end();                        /* (nothing held: any gesture before is over; ROTATE's turn goes on) */
            ui.kmode[k] = KM_STEP;
            ui.touched = -1;
            if (ui.in.held) {                       /* another step: held with the others (an edit now is on them
                                                  * all). The one held alone, a later key let go with nothing
                                                  * edited meanwhile was its length instead (key_up): len_key */
                int alone = !(ui.in.held & (ui.in.held - 1u));
                ui.in.len_key = (uint8_t)(alone && !ui.in.len_key && w > ui.in.held_first ? w + 1 : 0);
                if (ui.in.len_key)
                    ui.in.held_used = 0;            /* (what is edited from here decides it) */
                ui.in.held |= (uint16_t)(1u << w);
                ui.in.held_multi = 1;
                return;
            }
            ui.in.held = (uint16_t)(1u << w);
            ui.in.held_first = (uint8_t)w;
            ui.in.held_pg = 0;
            ui.in.held_used = 0;
            ui.in.held_multi = 0;
            ui.in.len_key = 0;
            return;
        }
        if (b >= 0 && ui.in.held && is_drum(trk)) {   /* the sound on the held steps, or off them (as on the first:
                                                  * a black key is a plain hold's gesture, never the editor's) */
            int on = !kit_has(pst(tpat(trk), step_shown(ui.in.held_first)), b + 1), pt;
            ui.kmode[k] = KM_STEPSOUND;
            if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0)
                return;
            for (int i = 0; i < 16; i++)
                if (ui.in.held >> i & 1u) {
                    step_t *st = pstw(&pats.pat[trk][pt], step_shown(i));
                    if (kit_has(st, b + 1) != on) {
                        kit_toggle(st, b + 1);
                        if (!on)
                            hit_sound_off(trk, pt, step_shown(i), b);
                    }
                }
            ui.in.held_used = 1;
            say_sb(DL_SOUND_NAME[b], ui.in.held & (ui.in.held - 1u) ? (on ? S_ADDED_TO_STEPS : S_REMOVED_FROM_STEPS)
                                                              : on ? S_ADDED_TO_STEP : S_REMOVED_FROM_STEP);
            mark_dirty();
            return;
        }
        if (b >= 0 && is_drum(trk) && !ui.in.held) {   /* a drum track: pick and hear the sound, playing too (a
                                                  * tester couldn't preview while it played, 2026-12-04; SEQ held: a
                                                  * pick alone, above) */
            ui.kmode[k] = KM_SOUND;
            dsound_show(b);
            ui.knote[k] = (uint8_t)(b + 1);
            engine_key(trk, b + 1, 1, 127);
            return;
        }
        ui.kmode[k] = KM_IDLE;                   /* (the other tracks' black keys: nothing, ALGORITHM picks a track) */
        return;
    }
    if (p == P_MIX) {
        if (mix_key(k, b, w))
            return;
        keyboard_down(k);                        /* (the white keys play: the keys play wherever a page gives them no
                                                  * job of their own) */
        return;
    }
    if (p == P_WEAVE) {                          /* ARP's Weave: black keys the track woven in (again: none), white its pattern */
        ui.kmode[k] = KM_IDLE;
        if (b >= 0 && b < NSEQT)
            weave_set(trk, wv_from(trk) == b + 1 ? 0 : b + 1, -1, -1);
        else if (w >= 0 && w < NPATT)
            weave_set(trk, wv_from(trk) ? -1 : trk + 1, w, -1);
        else
            return;
        if (wv_from(trk)) {
            char t[24];
            trk_pat(t, wv_from(trk) - 1, wv_pat(trk));
            say_bs(S_WOVEN_IN, t);
        } else
            say_bs(S_WEAVE_OFF, TRACK_NAME[trk]);
        return;
    }
    if (p == P_THROWS && trk != AUX_PUNCH) {     /* the throws' page: the keys fire them (punch_key; the THROW track's
                                                  * keys, below, write steps too) */
        ui.kmode[k] = KM_PUNCH;
        punch_key(k, 1);
        return;
    }
    if (p >= P_MASTER) {                         /* (the master pages, Setup: the keys play) */
        keyboard_down(k);
        return;
    }
    if (trk == AUX_BRAIN && p == P_PLAY) {       /* the brain's routing page: black keys toggle the followers */
        if (b >= 0 && b < NTRK) {
            ui.kmode[k] = KM_ROUTE;
            set_tp(b, TP_BRAIN, proj.trk[b].par[TP_BRAIN] ? 0 : 1);
            say_sb(TRACK_NAME[b], proj.trk[b].par[TP_BRAIN] ? S_FOLLOWS_CONDUCTOR : S_NOT_FOLLOWING);
        }
        return;
    }
    if (trk == AUX_BRAIN && p == P_SUB) {        /* the Follow page: a black key picks the chords' track (again: off) */
        if (b >= 0 && b < NTRK) {
            int src = proj.trk[AUX_BRAIN].par[TP_E1] % 9u == (unsigned)b + 1u ? 0 : b + 1;
            ui.kmode[k] = KM_ROUTE;
            set_tp(AUX_BRAIN, TP_E1, src);
            if (src)
                say_bs(S_FOLLOW, TRACK_NAME[b]);
            else
                say_bb(S_FOLLOW, S_OFF);
        }
        return;
    }
    if (w >= 0 && kit_none_page() && ((ui.btn >> B_SEQ & 1u) || recording())) {   /* (ours, R12) "-": what would
                                                  * write a step, refused as on Steps (no sound); a plain key plays */
        ui.kmode[k] = KM_IDLE;
        say_nopat();
        return;
    }
    if (w >= 0 && kit_step_keys()) {             /* a kit's sound pages: the key shown on the bar's steps. A tap toggles
                                                  * it (at the release, as on Steps); held, the knobs lock this page's
                                                  * knobs on the step (lock_knob: the key put on it if it has not) */
        ui.kmode[k] = KM_STEP;
        ui.touched = -1;
        if (!ui.in.held) {                       /* (the hold's first key: the page the knobs lock, kept till its last
                                                  * key lets go; a temporary page only - no editor is activated) */
            ui.in.held_first = (uint8_t)w;
            ui.in.held_used = 0;
            ui.in.held_multi = 0;
            ui.in.edpg = (uint8_t)(ui.page + 1);
        } else
            ui.in.held_multi = 1;
        ui.in.len_key = 0;
        ui.in.held |= (uint16_t)(1u << w);
        return;
    }
    keyboard_down(k);
}
