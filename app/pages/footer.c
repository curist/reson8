/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' footer.c: the encoders' line and the footer. A part of pages.c, which says the order. */

static int page_proj(void)                           /* a page of the whole project, not of a track (page_ink) */
{
    return ui.page == P_SONG || ui.page == P_THROWS || (page_group(ui.page) == G_GLO && ui.page != P_MIX);
}
static void slot_hint(char *t)
{
    const int pg = ui.page, ef = slot_ef(pg), mode = slot_mode(pg);
    int n = 0;
    char *e = s_cat(t, S_PRESET_EFFECT);
    for (int x = 3; x < 7; x++) {
        const text_t w = efx_knob_word(ef, mode, x);
        if (w && !(page_proj() && n == (fx_page(pg) ? 1 : 2)))   /* (room for the track the keys play: two in all,
                                                      * a send's filter one of them) */
            e = s_cat(s_cat(e, n++ ? S_LIT_2 : S_SEL), w);
    }
    if (pg == P_FX1 || pg == P_FX2)
        e = s_cat(s_cat(e, n ? S_LIT_2 : S_SEL), S_FILTER_2), n++;
    if (n < 3)
        s_cat(e, S_KEYS_PLAY);
}
/* Does HOME + KNOB 2 currently fine-adjust PAT LEN? Used for the panel hints. */
static int pat_len_hint(void)
{
    int drum = 0;
    for (int k = 0; !drum && steps_page(ui.page) && !ui.in.held && is_drum(sel_trk()) && k < NKEYS; k++)
        if (ui.kmode[k] == KM_SOUND && (ui.keys >> k & 1u))
            drum = 1;
    return !ui.in.held && !rec_settings() && !ui.in.edpg && ui.in.ed != ED_TRICK && !drum &&
           (ui.page == P_MOD ? !mod_none() : ui.page == P_STEPS && is_seqt(sel_trk()) && !pat_none(sel_trk()));
}
/* "KEYS play" at the end of a hint with no track named on the page: the one they play after it, "KEYS play T3" (bot_part
 * draws it as the header's pill, #114) */
static int keys_play(const char *s, uint32_t n) { return n >= 9 && !memcmp(s, "KEYS play", 9); }
static void foot_trk(char *t)
{
    const uint32_t n = s_len(t);
    const int trk = sel_trk();                       /* (COND, THROW and WEAVE: their own keys; an FX track's play the last) */
    if (page_proj() && !lst.open && n >= 9 && keys_play(t + n - 9, 9))
        s_cat(s_cat(t + n, " "), TRACK_NAME[is_fx(trk) ? inst_trk() : trk]);
}
static int list_proj(void)                           /* the saved project the list is on (PROJECTS), from 0; -1 none */
{
    const int s = lst.open && lst.n && lst.row[lst.sel].kind == LK_ACTION ? lst.row[lst.sel].id - A_PROJ1 : -1;
    return s >= 0 && s < NPROJ && project_exists(s) ? s : -1;
}
static void page_footer_str(char *t)
{
    int trk = sel_trk();
    *t = 0;
    if (ui.ask) {
        if (to_come(ui.msg_until)) {
            s_cat(s_cat(s_cat(t, ui.msg[0]), S_LIT), ui.msg[1]);
            upcase(t);
        } else
            s_cat(t, S_SEL_YES_HOME_NO);
        return;
    }
    if (list_proj() >= 0) {                          /* (PROJECTS, a saved one) */
        s_cat(t, S_SEL_LOAD_REC_DELETE_HOME_BACK);
        return;
    }
    if (rec_settings()) {                            /* REC held: its knobs, and step record */
        s_cat(t, playing() ? S_KNOBS_SET_UP_RECORDING_KEYS_RECORD_PLAY_KEEP_RECORDING   /* (REC + PLAY: it stays on) */
                             : S_KNOBS_SET_UP_RECORDING_PLAY_RECORD);
        return;
    }
    if ((ui.btn >> B_REC & 1u) && !home_held()) {    /* (playing, a sound page: the knobs record; HOME held: nothing) */
        s_cat(t, S_KNOBS_RECORD_MOTION_KEYS_NOTES_PLAY_KEEP_RECORDING);
        return;
    }
    if (ui.card) {
        s_cat(t, S_LET_GO_TO_CLOSE_THE_HELP);
        return;
    }
    if (lst.open && lst.n) {
        int k = lst.row[lst.sel].kind;
        if (lst.bt && k == LK_ACTION && lst.row[lst.sel].id == A_BT_DEV) {
            s_cat(t, S_SEL_CONNECT_HOME_BACK);
            return;
        }
        if (k == LK_NOTE || lst.row[lst.sel].off) {
            s_cat(t, S_HOME_BACK);
            return;
        }
        if (row_opens(lst.sel)) {
            s_cat(t, S_SEL_OPEN_HOME_BACK);
            return;
        }
        if (lst.row[lst.sel].kind == LK_ACTION && lst.row[lst.sel].id == A_MOD_LANE) {   /* (a MOD lane's row: SEL picks
                                                  * it; a knob whose number is the action's is a knob) */
            s_cat(t, S_SEL_CHOOSE_LANE_HOME_BACK);
            return;
        }
        if (k == LK_KNOB && lst.row[lst.sel].id == (P_LFO << 2 | 3) && lfo_aims(proj.trk[sel_trk()].par)) {
            s_cat(t, S_ALGO_CHANGE_SEL_TARGETS);   /* (the LFO's target: SEL lists them) */
            return;
        }
        if (lst.row[lst.sel].two) {
            s_cat(t, S_SEL_SWITCH_HOME_BACK);
            return;
        }
        s_cat(t, k == LK_ACTION ? S_SEL_CONFIRM_HOME_BACK                   /* (the menu's rules: an action, a */
                 : k == LK_PICK && !pick_sets(lst.row[lst.sel].id) ? S_ALGO_SET_SEL_CONFIRM_HOME_BACK   /* choice, a */
                 : S_ALGO_CHANGE_HOME_BACK);                /* setting or a knob's row) */
        return;
    }
    if (to_come(ui.undo_tip) && !ui.btn && !ui.in.held && !lst.open && !ui.in.ed) {
        s_cat(t, S_GLO_OCT_UNDO);               /* (an edit undo takes back, a while: ui/say.c say_as; LOOM 74aac00's
                                                  * HOME+REC, our undo's keys; a latched editor keeps its own line,
                                                  * where its HOME is the exit) */
        return;
    }
    if (ui.freeplay && ui.page == P_STEPS && !ui.btn) {
        s_cat(t, S_KEYS_PLAY_SEQ_EDIT_STEPS);
        return;
    }
    if (!ui.any_btn && ui.page == P_STEPS && !ui.in.held && !ui.in.ed) {
        s_cat(t, S_WHITE_STEPS_PLAY_PLAY_HOLD_A_BUTTON_FOR_HELP);
        return;
    }
    if (home_held()) {                           /* (local fork) KNOBS fine only where a knob has it, and never a reset
                                                  * where one is not offered: a latched editor's knobs are the lock's or
                                                  * the trick's with HOME or without it (ui/knobs.c knob_do), and a kit's
                                                  * temporary page's are its locks' */
        if (ui.in.ed == ED_LOCK || ui.in.ed == ED_TRICK)
            s_cat(t, S_HOME_DONE);              /* (its knobs are the lock's or the trick's either way, so they are
                                                  * not claimed; the tap that lets go still ends the editor) */
        else if (ui.in.edpg)
            s_cat(t, S_HOME_KNOBS_LOCK);
        else if (pat_len_hint())
            s_cat(t, S_HOME_KNOB_2_FINE_LENGTH);
        else
            s_cat(t, ui.page == P_ARRANGE ? S_HOME_KNOBS_FINE : S_HOME_KNOBS_RESET);
        return;
    }
    if (ui.in.ed == ED_LOCK || ui.in.ed == ED_TRICK) {
        s_cat(t, ui.in.ed == ED_TRICK ? ui.in.chance ? S_KNOB_2_4_EACH_TRICK_S_CHANCE_SELECT_PAGE_HOME_DONE : is_drum(trk) ? S_KNOB_1_3_TRICK_KNOB_2_4_VALUE_SELECT_CHANCE_HOME_DONE : S_KNOB_1_3_TRICK_KNOB_2_4_VALUE_SELECT_CHANCE_PLAYER_HOME_DO : ui.in.held ? S_KNOBS_LOCK_SELECT_PAGE_HOME_DONE : S_KNOBS_LOCK_SELECT_PAGE_SEL_KNOB_CLEAR_HOME_DONE);
        return;
    }
    if (page_btn_held(B_EDIT) && !is_aux(trk)) {
        s_cat(t, S_KEYS_PLAY_2);                       /* (EDIT held on its pages: ALGORITHM turns the engine, enc_line) */
        return;
    }
    if (is_drum(trk) && kit_btn_page() && !ui.rec_armed) {   /* a kit's sound pages: what PRESET does here, then the
                                                      * keys (kit_step_keys: a step held, the knobs lock it); their
                                                      * button held, the keys play */
        if (page_btn_held(PAGE_BTN[page_group(ui.page)].btn)) {
            s_cat(t, S_KEYS_PLAY_2);
            return;
        }
        if (kit_step_keys() && ui.in.held) {
            s_cat(t, S_KNOBS_SET_LOCKS_PAGE_BUTTON_TO_LATCH);
            return;
        }
        s_cat(s_cat(t, ui.page == P_FILTER ? S_PRESET_TYPE : ui.page == P_KITF ? S_PRESET_ON_OFF : slot_page(ui.page) ? S_PRESET_EFFECT_2 : S_PRESET_NEXT_KIT), kit_step_keys() ? S_BLACK_CHOOSE_SOUND_WHITE_SET_ITS_STEPS : S_BLACK_CHOOSE_SOUND_KEYS_PLAY);
        return;
    }
    {
        static const struct { uint8_t pg; name_t sid; } PF_DIRECT[] = {
            {P_SONG, N_S_WHITE_ADD_SCENE_PLAY_SONG_OCT_1_16_17_32},
            {P_THROWS, N_S_KEYS_HOLD_TO_THROW_REC_HOLD_TO_RECORD},
            {P_WEAVE, N_S_BLACK_CHOOSE_TRACK_TO_WEAVE_IN_WHITE_CHOOSE_ITS_PATTERN},
            {P_MASTER3, N_S_SEL_SET_PUMP_AND_LEVEL_KEYS_PLAY},
            {P_GLFO, N_S_BLACK_CHOOSE_TRACKS_WHITE_KIT_SOUND_12_FOR_ALL},
            {P_NOFX, N_S_KEYS_PLAY_2}, {P_MASTER, N_S_KEYS_PLAY_2}, {P_MFILT, N_S_KEYS_PLAY_2}, {P_STATUS, N_S_KEYS_PLAY_2}, {P_SENDS, N_S_KEYS_PLAY_2},
        };
        for (uint32_t i = 0; i < sizeof PF_DIRECT / sizeof PF_DIRECT[0]; i++)
            if (PF_DIRECT[i].pg == ui.page &&
                !(ui.page == P_THROWS && trk == AUX_PUNCH && ui.rec_armed)) {   /* (step record: below) */
                s_cat(t, TXT(PF_DIRECT[i].sid));
                return;
            }
    }
    switch (ui.page) {
    case P_ARRANGE:
        for (int i = 0; i < NKEYS; i++)             /* a kit's black key held: its sounds' mutes on the white keys */
            if (ui.kmode[i] == KM_MUTE && (ui.keys >> i & 1u) && is_drum(ui.knote[i] & 0x7F)) {
                s_cat(t, ui.knote[i] & 0x80 ? S_WHITE_MUTE_A_SOUND_LET_GO_WHEN_DONE : S_WHITE_MUTE_A_SOUND_LET_GO_TO_MUTE_THE_KIT);
                return;
            }
        s_cat(s_cat(t, (proj.rsv[2] & SCENES_AT_END) && !(proj.rsv[3] & SCENES_AT_BARS) ? S_WHITE_CUE_SCENE_AT_T1_END_BLACK_MUTE_ALGO_TRACK_OCT : S_WHITE_CUE_SCENE_TAP_TWICE_TO_JUMP_BLACK_MUTE_ALGO_TRACK_OC), ui.scene_pg ? S_1_16 : S_17_32);          /* (the scenes OCT puts on the keys) */
        break;
    case P_EUC:
        if (!is_seqt(trk) || is_aux(trk))
            s_cat(t, S_ALGO_CHOOSE_ANOTHER_TRACK);
        else
            s_cat(t, is_drum(trk) ? S_BLACK_CHOOSE_SOUND_KEYS_PLAY : S_KEYS_SET_THE_NOTE);
        break;
    case P_STEPS: case P_BAR:
        if (trk == AUX_WEAVE && steps_page(ui.page))
            s_cat(t, ui.wv_step < WV_NSTEP ? S_BLACK_1_10_CHOOSE_TRACKS_WHITE_SET_END : S_WHITE_TAP_TO_ADD_AGAIN_TO_CLEAR);
        else if (!is_seqt(trk))
            s_cat(t, S_ALGO_CHOOSE_ANOTHER_TRACK);
        else if (ui.in.ed == ED_CHORD && ui.page == P_STEPS)
            s_cat(t, ui.in.chord_pool ? S_KEYS_CHOOSE_NOTES_HOME_DONE : S_KEYS_CHOOSE_CHORD_HOME_DONE);
        else if (ui.in.len_key && (ui.in.held >> (ui.in.len_key - 1) & 1u))
            s_cat(t, S_LET_GO_TO_SET_LENGTH_KNOBS_BOTH_STEPS);
        else if (step_held() && ui.in.held_pg)
            s_cat(t, S_KNOB_1_NUDGE_SELECT_PAGE_WHITE_LENGTH_OCT_MOVE);
        else if (ui.in.held && is_drum(trk))
            s_cat(t, S_OCT_MOVE_BLACK_ADD_SOUND_ARP_TRICKS_EDIT_ENV_FX_LFO_LOCK);
        else if (ui.in.held & (ui.in.held - 1u))
            s_cat(t, S_WHITE_ADD_STEPS_ARP_TRICKS_EDIT_ENV_FX_LFO_LOCK_SEQ_NOTES);
        else if (ui.in.held)
            s_cat(t, S_OCT_MOVE_WHITE_LENGTH_ARP_TRICKS_EDIT_ENV_FX_LFO_LOCK_SEQ);
        else if (ui.rec_armed)
            s_cat(t, S_KEYS_WRITE_OCT_MOVE_REC_OCT_CLEAR_REC_DONE);
        else if (rec_live())
            s_cat(t, S_KEYS_RECORD_REC_STOP);
        else if (ui.in.tap_copy)
            s_cat(t, S_WHITE_PASTE_SEQ_HOLD_TO_CHOOSE_NOTES);
        else if (ui.btn >> B_SEQ & 1u)
            s_cat(t, is_drum(trk) ? S_KEYS_CHOOSE_SOUND : S_KEYS_CHOOSE_NOTES_OCT_SHIFT_OCTAVE);
        else if (steps_page(ui.page) && tp_len(tpat(trk)) > 16)   /* a longer pattern: its other bars (a tester looked
                                                      * in SEL's list for the second) */
            s_cat(t, is_drum(trk) ? S_WHITE_STEPS_BLACK_SOUND_OCT_BARS_SEQ_HOLD_TO_CHOOSE_SOUND : S_WHITE_STEPS_OCT_BARS_SEQ_HOLD_TO_CHOOSE_NOTES);
        else if (is_drum(trk))
            s_cat(t, S_WHITE_STEPS_BLACK_SOUND_SEQ_HOLD_TO_CHOOSE_SOUND);
        else
            s_cat(t, ui.page == P_BAR ? S_WHITE_STEPS_SEQ_HOLD_TO_CHOOSE_NOTES : S_WHITE_STEPS_HOLD_TO_COPY_SEQ_HOLD_TO_CHOOSE_NOTES);
        break;
    case P_MIX:
        for (int i = 0; i < NKEYS; i++)             /* a kit's black key held: its keys' audio on the white keys */
            if (ui.kmode[i] == KM_SOLO && (ui.keys >> i & 1u) && (ui.knote[i] & 0x7F) < NTRK &&
                is_drum(ui.knote[i] & 0x7F)) {
                s_cat(t, S_WHITE_MUTE_A_SOUND_LET_GO_WHEN_DONE);
                return;
            }
        s_cat(t, S_BLACK_MUTE_SEL_BLACK_WET_ONLY_HOME_BLACK_SOLO);
        break;
    case P_MOD:
        s_cat(t, ui.mod_learn ? S_TURN_ANY_KNOB_TO_LEARN_IT_SEL_LANES : mod_none() ? S_KNOB_1_CHOOSE_A_MOD_PATTERN : mod_lane_now() < 0 ? S_SEL_ADD_A_LANE_SEL_THEN_TURN_A_KNOB_TO_LEARN : ui.in.held ? S_KNOB_4_SET_STEP_VALUE_SEL_CLEAR_IT : S_WHITE_ADD_A_VALUE_HOLD_TO_SET_IT_PRESET_SHAPE_OCT_BAR);
        break;
    case P_CHARACTER: case P_INSERT2: case P_FX1: case P_FX2: case P_MASTER2:   /* a slot: the catalog, its extras */
        slot_hint(t);
        break;
    default:
        if (ui.rec_armed)
            s_cat(t, S_KEYS_WRITE_OCT_MOVE_REC_OCT_CLEAR_REC_DONE);
        else if (trk == AUX_BRAIN)
            s_cat(t, ui.page == P_PLAY ? S_BLACK_ROUTE_TRACK : ui.page == P_SUB ? S_BLACK_CHOOSE_SOURCE : S_KEYS_CHORD);
        else if (trk == AUX_WEAVE)
            s_cat(t, S_WHITE_1_10_WEAVE_A_TRACK_REC_RECORD);
        else if (is_aux(trk))
            s_cat(s_cat(t, S_KEYS_PLAY_3), TRACK_NAME[ui.last_inst % NTRK]);
        else if (ui.page == P_BAND)                  /* (a kit and a MIDI track: no octave; a kit's white keys do nothing) */
            s_cat(t, is_drum(trk) ? S_BLACK_CHOOSE_SOUND : is_midi(trk) ? S_KEYS_PLAY_2 : S_OCT_TRACK_OCTAVE_KEYS_PLAY);
        else if (ui.page >= P_PLAYERS && ui.page <= P_PLAYERS3 && pl_type(trk) == PL_STRUM)
            s_cat(t, S_KEY_STRUM_THE_CHORD_KEYS_TOGETHER_SET_CHORD);
        else if (ui.page >= P_PLAYERS && ui.page <= P_PLAYERS3 && pl_type(trk) == PL_ARP)
            s_cat(t, S_KEYS_HOLD_NOTES_TO_ARPEGGIATE);
        else if (ui.page >= P_PLAYERS && ui.page <= P_PLAYERS3 && pl_type(trk) == PL_RAND)
            s_cat(t, S_HOLD_A_STEP_SEQ_FOR_THE_POOL_WHITE_STEPS_ON_OR_OFF);
        else if (ui.page == P_ENGINE)
            s_cat(t, S_PRESET_NEXT_SOUND_EDIT_ALGO_ENGINE);
        else if (ui.page == P_FILTER)
            s_cat(t, S_PRESET_FILTER_TYPE_KEYS_PLAY);
        else if (ui.page == P_ENV)
            s_cat(t, S_KEYS_PLAY_REC_HOLD_TO_RECORD);
        else if (ui.page == P_LFO)
            s_cat(t, S_KEYS_PLAY_REC_HOLD_TO_RECORD);
        else
            s_cat(t, S_KEYS_PLAY_REC_HOLD_TO_RECORD);
        break;
    }
}
static void page_footer(char *t)
{
    page_footer_str(t);
    foot_trk(t);
}
static void enc_line(char *t)
{
    int g = page_group(ui.page), n = group_n(g), p = ui.page, trk = sel_trk();
    char *e = t;
    *t = 0;
    if (ui.ask || (lst.open && lst.n) || ui.card || ui.in.ed == ED_TRICK)   /* (a step's tricks: their knobs
                                                  * alone, page_footer) */
        return;
    if (home_held()) {
        s_cat(t, pat_len_hint() ? S_SELECT_TEMPO_KNOB_2_FINE_LENGTH
                 : ui.page == P_ARRANGE ? S_SELECT_TEMPO_WHITE_TAPS_TEMPO   /* (Arrange's white keys tap the tempo: the
                                                  * scene cue gives way there, where the keys are scenes anyway) */
                                     : S_SELECT_TEMPO_PRESET_SCENE);
        return;
    }
    if (page_btn_held(B_EDIT) && !is_aux(trk)) {   /* EDIT held: ALGORITHM turns the engine (ui.c; a tester didn't find
                                                      * it, LOOM 6fa858c, 2026-12-04) */
        s_cat(t, n > 1 ? S_SELECT_PAGE_ALGO_CHANGE_ENGINE : S_ALGO_CHANGE_ENGINE);
        return;
    }
    if (p == P_ARRANGE)                              /* (ALGORITHM track: with its own hints, page_footer; LOOM ffa84e0) */
        return;
    if (ui.in.ed && !steps_page(p)) {
        s_cat(t, S_SELECT_PAGE_ALGO_TRACK_PRESET_SOUND);
        return;
    }
    if (n > 1 && !rec_settings() && p != P_BAND)   /* SELECT names what it turns to where that is the point of the page
                                                  * (Band: its four hints fill the two rows) */
        e = s_cat(t, p == P_CHARACTER ? S_SELECT_INSERT_2 : p == P_SENDS || p == P_NOFX ? S_SELECT_THROWS : p == P_ENV ? S_SELECT_FILTER : p == P_LFO ? S_SELECT_MORE_KNOBS : S_SELECT_PAGE);
    if (p != P_ARRANGE && p != P_SONG && (p != P_THROWS || trk == AUX_PUNCH) && (p < P_MASTER || p == P_NOFX))
        e = s_cat(e, *t ? S_ALGO_TRACK : S_ALGO_TRACK_2);
    if (p == P_THROWS && !rec_settings())
        e = s_cat(e, *t ? S_TOP_KEY_BOTH : S_TOP_KEY_BOTH_2);
    if (p == P_MOD)
        e = s_cat(e, *t ? S_ALGO_LANE_TRACK : S_ALGO_NEXT_LANE_OR_TRACK);
    {
        const char *a = p == P_ARRANGE ? "scene" : p == P_SONG ? "slot"
                        : steps_page(p) && is_drum(trk) ? "sound"
                        : steps_page(p) && is_seqt(trk) ? "pattern"
                        : (p == P_ENGINE || p == P_PLAY || p == P_ENV || p == P_ENV2) && is_drum(trk) ? "key"
                        : (p == P_ENGINE && is_fx(trk)) || slot_page(p) ? "effect"
                        : p == P_BAND && !is_midi(trk) ? "sound"
                        : p == P_MIX ? "track" : 0;   /* (Engine, Filter, a slot's: the footer says it too) */
        if (a)
            s_cat(s_cat(e, *t ? S_PRESET_2 : S_PRESET_3), a);
    }
}
#define BOT_LH 16
#define BOT_PH 15
#define BOT_PAD 3
#define BOT_PAD_E 5
#define BOT_JOB 3
#define BOT_GAP 10
#define BOT_W 240
#define BOT_PARTS 8
static const char CTL_WORD[] = "SELECT\0ALGORITHM\0PRESETS\0SEL\0HOME\0REC\0PLAY\0OCT\0KEYS\0WHITE\0"
                               "BLACK\0SAVE\0EDIT\0SEQ\0ENV\0FX\0LFO\0ARP\0GLO\0KNOBS\0";   /* (read by the character) */
static int ctl_is(const char *s, uint32_t n)
{
    for (const char *w = CTL_WORD; *w; w++) {
        uint32_t j = 0;
        while (j < n && w[j] && w[j] == s[j])
            j++;
        if (j == n && !w[j])
            return 1;
        while (*w)
            w++;
    }
    return 0;
}
static uint32_t ctl_len(const char *s)
{
    uint32_t n = 0, a = 0;
    if (s[0] == 'O' && s[1] == 'C' && s[2] == 'T' && (s[3] == '+' || s[3] == '-') && (s[4] == ' ' || !s[4]))
        return 4;                                    /* "OCT+ rest": one control, its sign part of the name */
    if (s[0] == 'T' && s[1] == 'O' && s[2] == 'P' && s[3] == ' ' && s[4] == 'K')
        return 7;                                    /* "TOP KEY both" (Throws) */
    for (;; n++)
        if (s[n] == '+' || s[n] == ' ' || !s[n]) {
            if (n == a || !ctl_is(s + a, n - a))
                return 0;
            if (s[n] != '+')
                return n;
            a = n + 1;
        }
}
static int s_has_q(const char *s)                   /* a label with a Q: its tail needs the pixel below */
{
    for (; *s; s++)
        if (*s == 'Q')
            return 1;
    return 0;
}
static uint8_t bot_short;                            /* the hints don't fit with the keys' names as printed: ALGORITHM is
                                                      * drawn ALGO (1), PRESETS PRESET (2), both (3) */
static int32_t bot_part(int32_t x, int32_t y, const char *s, uint32_t n, const felucca_font_t *job, int draw)
{
    char b[48];
    uint32_t c = ctl_len(s), a = 0, i;
    int32_t x0 = x;
    if (c > n)
        c = 0;
    for (i = 0; c && i <= c; i++)
        if (i == c || (s[i] == '+' && !(i == 3 && s[0] == 'O'))) {     /* ("OCT+": its sign is part of the name) */
            uint32_t k;
            int32_t w;
            for (k = 0; k < i - a && k < sizeof b - 1u; k++)
                b[k] = s[a + k];
            b[k] = 0;
            const int alg = s_eq(b, "ALGORITHM"), prs = s_eq(b, "PRESETS");
            int enc = s_eq(b, "SELECT") || alg || prs || s_eq(b, "KNOBS");
            if (alg && (bot_short & 1))
                b[4] = 0;
            if (prs && (bot_short & 2))
                b[6] = 0;
            int32_t pad = enc ? BOT_PAD_E : BOT_PAD;
            w = text_w(&FONT_XS, b) + 2 * pad;
            if (draw) {
                ui_r(x, y, w, HRC(BOT_PH, enc ? 7 : 2, CK_TEXT));
                ui_r(x + 1, y + 1, w - 2, HRC(BOT_PH - 2, enc ? 6 : 1, CK_BG));
                ui_t(x + pad, cap_y(y, BOT_PH, &FONT_XS) - (s_has_q(b) ? 1 : 0), b, FSPEC(FT_XS, AL_L, CK_TEXT));   /* (Q's tail) */
            }
            x += w;
            if (i < c) {
                if (draw)
                    ui_t(x + 2, cap_y(y, BOT_PH, &FONT_XS), S_LIT_5, FSPEC(FT_XS, AL_L, CK_TEXT));
                x += text_w(&FONT_XS, "+") + 4;
            }
            a = i + 1;
        }
    if (c) {
        c++;
        if (c >= n)
            return x - x0;
        x += BOT_JOB;
    }
    const char *pill = c && n >= 12 && keys_play(s, n) && s[9] == ' ' ? s + 10 : 0;   /* "KEYS play T3": the track in its pill */
    const uint32_t pn = pill ? n - 10 : 0;
    if (pill)
        n = 10;
    for (i = 0; c + i < n && i < sizeof b - 1u; i++)
        b[i] = s[c + i];
    b[i] = 0;
    if (draw)
        cv_text(x, cap_y(y, BOT_PH, job), job, b, c ? K_TEXT : K_DIM);
    x += text_w(job, b);
    if (pill) {
        char tn[8];
        for (i = 0; i < pn && i < sizeof tn - 1u; i++)
            tn[i] = pill[i];
        tn[i] = 0;
        const int32_t w = text_w(&FONT_XS, tn) + 8;
        if (draw) {
            cv_round(x, y, w, BOT_PH, BOT_PH / 2, trk_ink(pn == 2 ? tn[1] - '1' : NTRK));   /* (T1-T8, else COND, THROW, WEAVE) */
            ui_t(x + 4, cap_y(y, BOT_PH, &FONT_XS), tn, FSPEC(FT_XS, AL_L, CK_BG));
        }
        x += w;
    }
    return x - x0;
}
static int ne0(const char *e)
{
    int n = *e != 0;
    for (; *e; e++)
        n += *e == '|';
    return n;
}
typedef struct { const char *s[BOT_PARTS]; uint32_t n[BOT_PARTS]; int32_t w[BOT_PARTS]; int cnt; } bot_t;
static void bot_split(bot_t *p, const char *t, const felucca_font_t *job)
{
    while (*t && p->cnt < BOT_PARTS) {
        uint32_t n = 0;
        while (t[n] && t[n] != '|')
            n++;
        p->s[p->cnt] = t;
        p->n[p->cnt] = n;
        p->w[p->cnt] = bot_part(0, 0, t, n, job, 0);
        p->cnt++;
        t += n;
        if (*t)
            t++;
    }
}
static int32_t bot_w(const bot_t *p, int a, int b)
{
    int32_t w = 0;
    for (int i = a; i < b; i++)
        w += p->w[i] + (i > a ? BOT_GAP : 0);
    return w;
}
static void bot_line(const bot_t *p, int a, int b, int32_t y, const felucca_font_t *job)
{
    int32_t tw = 0, gap = 0, x = 0;
    for (int i = a; i < b; i++)
        tw += p->w[i];
    if (b - a > 1) {
        gap = (BOT_W - tw) / (b - a - 1);
        gap = gap > 28 ? 28 : gap;
    }
    for (int i = a; i < b; i++)
        x += bot_part(x, y, p->s[i], p->n[i], job, 1) + gap;
}
static void draw_footer_as(void);
static void draw_footer(void) { draw_footer_as(); }   /* (large type's swap gone: rated-320) */
static void draw_footer_as(void)
{
    char t[80], e[64];
    int list = lst.open && !ui.card, ne = 0, split = -1, k;
    const felucca_font_t *job = &FONT_S;
    bot_t p;
    uint32_t h = hash_u(2166136261u, (uint32_t)list);
    page_footer(t);
    enc_line(e);
    if (list || (ui.in.ed == ED_LOCK && !home_held()))  /* the lock footer already includes SELECT page */
        *e = 0;
    h = hash_s(h, t);
    h = hash_s(h ^ 0x80u, e);
    if (h == ui.sig[4])
        return;
    ui.sig[4] = h;
    if (ENC_Y == FOOT_Y && !list) {                  /* one row (large type, Steps): the page's own hints, the
                                                      * encoders' and "hold a button" in the cards */
        char *c, *o;
        for (c = o = t; *c; ) {                      /* (the footer's parts without "hold a button for help") */
            char *e2 = c;
            while (*e2 && *e2 != '|')
                e2++;
            if (!(e2 - c == 22 && c[0] == 'h' && c[5] == 'a' && c[7] == 'b')) {
                if (o != t)
                    *o++ = '|';
                while (c < e2)
                    *o++ = *c++;
            }
            c = *e2 ? e2 + 1 : e2;
        }
        *o = 0;
        for (int f = 0; f < 8; f++) {
            job = f > 3 ? &FONT_XS : &FONT_S;
            bot_short = (uint8_t)(f & 3);
            memset(&p, 0, sizeof p);
            bot_split(&p, t, job);
            if (bot_w(&p, 0, p.cnt) <= BOT_W)
                break;
        }
        while (p.cnt > 1 && bot_w(&p, 0, p.cnt) > BOT_W)
            p.cnt--;                                 /* (the rest: hold a button) */
        cv_begin(240, BOT_LH, K_BG);
        bot_line(&p, 0, p.cnt, 0, job);
        cv_blit(0, FOOT_Y);
        return;
    }
    for (int f = 0; f < 2 && split < 0; f++)
        for (int i = 0; i < 4 * (ne0(e) + 1) && split < 0; i++) {
            const int drop = i / 4;                  /* (the keys' short names before a hint less) */
            bot_short = (uint8_t)(i & 3);
            job = f ? &FONT_XS : &FONT_S;
            memset(&p, 0, sizeof p);
            bot_split(&p, e, job);
            p.cnt -= drop;
            ne = p.cnt;
            bot_split(&p, t, job);
            if (bot_w(&p, 0, p.cnt) <= BOT_W)
                split = 0;
            else if (!list)
                for (int d = 0; d < p.cnt && split < 0; d++)
                    for (int sg = -1; sg <= 1 && split < 0; sg += 2) {
                        k = ne + sg * d;
                        if (k > 0 && k < p.cnt && bot_w(&p, 0, k) <= BOT_W && bot_w(&p, k, p.cnt) <= BOT_W)
                            split = k;
                    }
        }
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    if (split < 0 || job != &FONT_S) {
        printf("  FAIL bottom lines too wide: %s / %s\n", e, t);
        msg_too_wide++;
    }
#endif
    if (split < 0)
        split = p.cnt > 1 ? ne > 0 && ne < p.cnt ? ne : 1 : 0;
    if (list) {
        cv_begin(240, BOT_LH, K_BG);
        bot_line(&p, 0, p.cnt, 0, job);
        cv_blit(0, FOOT_Y);
        return;
    }
    cv_begin(240, 2 * BOT_LH, K_BG);
    if (!split)
        bot_line(&p, 0, p.cnt, BOT_LH / 2, job);
    else {
        bot_line(&p, 0, split, 0, job);
        bot_line(&p, split, p.cnt, BOT_LH, job);
    }
    cv_blit(0, ENC_Y);
}
