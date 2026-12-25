/* SPDX-License-Identifier: MPL-2.0 */
/* The input's presets.c: a knob turned by hand, and PRESETS on each page. A part of ui.c, which says the order. */

static void knob(int k, int32_t e)               /* a knob turned by hand: what it changes goes out as its CC */
{
    uint8_t was = cc_hand;
    int tg, p = seq.mod_own && !home_held() && !(ui.btn >> B_SEL & 1u) ? knob_target(k, &tg) : -1, v;
    if (p >= 0 && (v = seq_mod_value(&seq, tg, p)) >= 0) {   /* a MOD lane holds it: the knob takes over from the
                                                  * value playing (its own value, turned, what MOD gives back to) */
        take_tg = (int16_t)tg;                   /* (ours, S22: the stage set_tp / master_to opens copies the knob's
                                                  * own, take_stage) */
        take_p = (uint16_t)p;
        take_own = (uint8_t)mod_val(tg, p);
        if (tg == MODT_MST)
            proj.master[p % NMS] = (uint8_t)v;
        else
            proj.trk[tg % NALLTRK].par[p % NTP] = (uint8_t)v;
    }
    cc_hand = 1;
    knob_do(k, e);
    cc_hand = was;
    if (take_tg >= 0) {                          /* (ours, S22) the turn wrote nothing (at its end, or LEARN
                                                  * refused it): the knob's own back, nothing left unstaged */
        if (mod_val(take_tg, take_p) == v) {
            if (take_tg == MODT_MST)
                proj.master[take_p % NMS] = take_own;
            else
                proj.trk[take_tg % NALLTRK].par[take_p % NTP] = take_own;
        }
        take_tg = -1;
    }
}
/* PRESETS, page by page (PAGES' preset; a page without: presets' own, below) */
static void kit_step(int trk, int d);
static void arrange_preset(int d) { scene_go(scene_next(d), scene_when()); }
static void song_preset(int d) { song_knob(0, d); }
static void band_next(int d)                     /* Band: the list's sound d on, loaded at once */
{
    const int trk = band_trk();
    int n, i = -1, at, left, from;
    int16_t row[BAND_ROWS];
    if (is_drum(trk)) {
        kit_step(trk, d);
        return;
    }
    at = band_at(&n);
    if (!n) {
        say_no_bb(S_NO_PRESETS, is_midi(trk) ? S_ON_A_MIDI_TRACK : BPE_NULL);
        return;
    }
    for (left = n, from = at; left; left--) {    /* (a user preset the flash does not give back: past it. The one it
                                                  * was on is tried only when no other is left, which is after a step of
                                                  * 1 or a list of one: a longer step goes past it on the way and ends
                                                  * short of where it began) */
        at = list_step(at, d, n);
        band_rows(row, at, n);
        i = row[BAND_ROWS / 2];
        if ((at != from || left == 1) && preset_apply(trk, i))
            break;
        d = d < 0 ? -1 : 1;
    }
    if (undo_browse != BR_LOAD)                  /* (none read, or xl_stage refused it: the place stays) */
        return;
    preset_picked(i);
    ui.preset_own = 1;
    band_picked[trk] = ui.band_role;
    preset_say_at(i, ui.band_role - 1, at, n);
}
static void band_preset(int d)                   /* a turn of a browse (undo_browse); while a take records, an ordinary
                                                  * stage, the take's never closed here */
{
    const int live = rec_live();
    if (!live && !undo_browse)
        undo_aside();                            /* (its first: an edit's stage still open is not the browse's) */
    undo_browse |= BR_TURN;
    band_next(d);
    if (undo_browse != BR_LOAD) {                /* (nothing loaded: as it was) */
        undo_browse &= BR_TOP;
        return;
    }
    undo_browse = !live;
    if (!live) {                                 /* (closed now; round to the sound it started from, or one the same, it is
                                                  * still the browse's step: its undo never takes an older one) */
        uh_keep = 1;
        undo_aside();
        uh_keep = 0;
    }
}
static int held_sounds(int trk, int d)           /* a kit's steps selected: their sounds in turn (the knobs reach
                                                  * the one shown); 0: none with a sound */
{
    uint32_t m = is_drum(trk) && ed_steps() ? kit_mask(pst(tpat(trk), step_shown(ed_first()))) : 0;
    int n = ui.in.dsound % NDRUM;
    if (!m)
        return 0;
    do
        n = (n + d + NDRUM) % NDRUM;
    while (!(m >> n & 1u));
    dsound_show(n);
    ui.in.held_used = 1;
    say_bs(S_SOUND, DL_SOUND_NAME[ui.in.dsound]);
    return 1;
}
static void steps_preset(int d)                  /* Steps and Bar */
{
    int trk = sel_trk();
    if (held_sounds(trk, d))
        ;
    else if ((ui.btn >> B_SEQ & 1u) && is_drum(trk))   /* SEQ held: the track's sound, a kit's the next kit */
        kit_step(trk, d);
    else if ((ui.btn >> B_SEQ & 1u) && !is_aux(trk))   /* SEQ held (the keys a keyboard): the track's sound */
        preset_step(trk, d);
    else if (pat_none(trk))                      /* (ours) out of "-" as KNOB 1: P1 */
        pattern_step(trk, d > 0 ? 1 : -1);
    else if (is_seqt(trk))                       /* (a kit's too: the black keys pick its sound) */
        pattern_pick(trk, cur_pat(trk) + d);
}
static void no_preset(int d) { (void)d; }
static void mod_preset(int d)                    /* the MOD page: the lane picked, its next shape (round: step, ramp,
                                                  * slow start, slow end, smooth) */
{
    const int l = mod_lane_now();
    if (l < 0)
        say_no_bb(S_NO_LANE, mod_none() ? S_TURN_KNOB_1_FOR_A_PATTERN : S_PRESS_SEL_TO_ADD_ONE);
    else
        mod_set_shape(l, (lane_shape(&pats.lane[l]) + (d < 0 ? NLS - 1 : 1)) % NLS);
}
static void no_knob(int k, int32_t e) { (void)k; (void)e; }   /* (Debug: readings only, nothing to turn) */
static void filter_preset(int d)                 /* the filter type (a kit: the key's; Kit filter: the bus on / off) */
{
    int trk = sel_trk();
    if (!is_aux(trk)) {
        const uint8_t *par = proj.trk[trk].par;
        int q = ftype_param(trk, ui.page), n = tp_info_par(q, par)->hi + 1;
        if (is_drum(trk) && q == TP_FTYPE) {
            set_tp(trk, TP_FTYPE, par[TP_FTYPE] == FT_DYNAMIC ? FT_LP24 : FT_DYNAMIC);
            say_bb(S_KIT_FILTER, par[TP_FTYPE] == FT_DYNAMIC ? S_ON : S_OFF);
            return;
        }
        set_tp(trk, q, (par[q] + d + n) % n);
        say_bs(S_FILTER, tp_info_par(q, par)->names[par[q] % n]);
    }
}
static void presets(int32_t e)
{
    int trk = sel_trk(), d = e > 0 ? 1 : -1;
    if (ui.ask)
        return;                              /* (a question is up: PRESETS must not run the row under it) */
    if (lst.open)                                /* a list: SEL runs a row, never a turn (one click of PRESETS ran
                                                  * COPY TO EMPTY; LOOM f0d4e8d) */
        return;
    if (kit_none_held()) {                       /* (ours, R12) "-": a held key's sounds are no step's */
        say_nopat();
        return;
    }
    if (kit_step_keys() && ed_steps()) {   /* a kit's sound pages, a step held: its sounds, as on
                                                             * Steps (none: nothing) */
        held_sounds(trk, d);
        return;
    }
    if (PAGES[ui.page].preset) {
        PAGES[ui.page].preset(d);
        return;
    }
    if (is_fx(trk))                              /* an effect track selected: its slot's effect */
        slot_effect(fx_pg(trk), d);
    else if (is_drum(trk) && ui.page >= P_ENGINE && ui.page <= P_PLAYERS3)   /* a kit's sound pages: the next kit, as
                                                                              * another engine's next preset; the black
                                                                              * keys pick the key */
        kit_step(trk, d);
    else if (!is_aux(trk) && ui.page >= P_ENGINE && ui.page <= P_PLAYERS3)
        preset_step(trk, d);
}

/* the pages' own parts (pages.c ui_page_t): what the knobs show beside what they turn, and PRESETS; a null part: the
 * shared code */
static const ui_page_t PAGES[NPAGES] = {
    [P_ARRANGE] = {arrange_knobs, arrange_knob, arrange_preset},
    [P_SONG] = {song_knobs, song_knob, song_preset},
    [P_BAND] = {band_knobs, band_knob, band_preset},
    [P_STEPS] = {steps_knobs, steps_knob, steps_preset},
    [P_BAR] = {bar_knobs, bar_knob, steps_preset},
    [P_EUC] = {eu_knobs, eu_knob, steps_preset},
    [P_FILTER] = {0, 0, filter_preset},
    [P_KITF] = {0, 0, filter_preset},
    [P_CHARACTER] = {slot_knobs_pg, slot_knob, slot_preset},
    [P_INSERT2] = {slot_knobs_pg, slot_knob, slot_preset},
    [P_FX1] = {slot_knobs_pg, slot_knob, slot_preset},
    [P_FX2] = {slot_knobs_pg, slot_knob, slot_preset},
    [P_THROWS] = {throws_knobs, throws_knob, no_preset},
    [P_WEAVE] = {weave_knobs, weave_knob, no_preset},
    [P_MIX] = {0, 0, track_step},
    [P_MASTER] = {master_knobs, master_knob, 0},
    [P_MASTER2] = {slot_knobs_pg, slot_knob, slot_preset},
    [P_MFILT] = {master_knobs, master_knob, 0},
    [P_MASTER3] = {master_knobs, master_knob, 0},
    [P_GLFO] = {glfo_knobs, glfo_knob, 0},
    [P_SETUP] = {setup_knobs, setup_knob, 0},
    [P_STATUS] = {debug_knobs, no_knob, 0},
    [P_MOD] = {mod_knobs, mod_knob, mod_preset},
};
