/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_page.c: Sound, Band, and the page picked drawn. A part of pages.c, which says the order. */

/* a text cut to w px, as many letters as fit. The layout audit cannot see a cut made here (text_fit reports its own) */
static void cut_to(char *s, int32_t w)
{
    for (uint32_t n = s_len(s); n && text_w(&FONT_XS, s) > w;)
        s[--n] = 0;
}
#define BAND_NAME_W 67                               /* Band's columns: a track's sound, the list, and what a row of the */
#define BAND_LIST_W 113                              /* list leaves around its two names (every factory name fits whole: */
#define BAND_LIST_PAD 13                             /* tools/lint_band_names.py reads these) */
/* a row of a list of sounds, at -3..3 from the one in the middle, which is filled if it is the one there is (on): its name,
 * its engine at the right ("": none), the name fading outward as far as it is still read */
static void draw_sound(int32_t x, int32_t w, int at, int on, char *nm, text_t eg)
{
    const int32_t y = 52 + at * 16, ty = cap_y(y, 14, &FONT_XS), ew = text_w(&FONT_XS, eg);
    const uint32_t d = at ? (uint32_t)(at < 0 ? -at : at) : !on;
    if (!d)
        ui_r(x, y, w, HRC(15, 3, CK_SEL));
    cut_to(nm, w - BAND_LIST_PAD - ew);
    cv_text(x + 4, ty, &FONT_XS, nm, d ? ink_mix(K_TEXT, d == 3 ? 11u : 18u - 3u * d) : K_BG);
    cv_text(x + w - 4 - ew, ty, &FONT_XS, eg, d ? K_DIM : K_PANEL2);
}
/* Band: the eight tracks' sounds, their meters (Arrange's), octaves and what is kept, the picked track's row on its color; its
 * list */
static void draw_band(void)
{
    const int pick = band_trk();
    char nm[NAME_LEN + 6];                           /* ("U64 " and a name) */
    int mh[NTRK];
    uint32_t h = track_meters(mh, hash_u(hash_u(band_see(), 0x62u), band_keep | (uint32_t)seq.mute << 8));
    for (int t = 0; t < NTRK; t++)
        h = hash_u(hash_s(h, track_sound(t, nm)), (uint32_t)proj.trk[t].par[TP_ENGINE] | (uint32_t)proj.trk[t].par[TP_OCT] << 8);
    if (!begin_main(h))
        return;
    for (int t = 0; t < NTRK; t++) {
        const int32_t y = 4 + t * 14, ty = cap_y(y, 14, &FONT_XS);
        const uint16_t ink = trk_ink(t), tc = t == pick ? K_BG : ink;
        const uint32_t c = t == pick ? CK_BG : CK_TEXT;
        if (t == pick)
            cv_round(5, y + 1, 114, 14, 3, ink);       /* (clear of the descenders above) */
        track_meter(t, y + 11, mh[t], (int)(seq.mute >> t & 1u));
        cv_text(8, ty, &FONT_XS, TRACK_NAME[t], tc);
        s_cat(nm, track_sound(t, nm));
        cut_to(nm, BAND_NAME_W);
        ui_t(25, ty, nm, FSPEC(FT_XS, AL_L, c));
        ui_t(107, ty, band_oct(t), FSPEC(FT_XS, AL_R, c));
        if (band_keep >> t & 1u)
            ui_r(110, y + 4, 5, HRC(5, 2, c));
    }
    ui_r(123, 6, 1, HRC(108, 0, CK_LINE));
    if (band_seen.n) {
        const int kit = is_drum(pick);
        int16_t row[BAND_ROWS];
        band_rows(row, band_seen.at, band_seen.n);
        for (int i = 0; i < BAND_ROWS; i++)
            if (row[i] >= 0) {
                if (kit)
                    kit_label(row[i], nm);
                else
                    s_cat(nm, preset_name(row[i], nm));
                draw_sound(127, BAND_LIST_W, i - BAND_ROWS / 2, band_seen.at >= 0, nm, kit ? TXT(NM_BLANK) : band_eng_name(row[i]));
            }
    } else {
        ui_t(183, 44, S_NO_PRESETS_2, FSPEC(FT_XS, AL_C, CK_DIM));
        if (is_midi(pick))
            ui_t(183, 60, S_ON_A_MIDI_TRACK, FSPEC(FT_XS, AL_C, CK_DIM));
    }
    cv_blit(0, MAIN_Y);
}
static void draw_page(void)
{
    int trk = sel_trk();
    if (ui.card) {
        draw_card();
        return;
    }
    if (lst.open) {
        draw_list();
        return;
    }
    switch (ui.page) {
    case P_ARRANGE: draw_arrange(); break;
    case P_SONG: draw_song(); break;
    case P_BAND: draw_band(); break;
    case P_EUC: draw_euclid(trk); break;
    case P_STEPS: case P_BAR:                        /* (P_BAR: SEQ's second page of knobs, the same steps) */
        if (ui.in.ed == ED_CHORD && is_seqt(trk) && !is_drum(trk))
            if (ui.in.chord_pool)
                draw_step_pool();
            else
                draw_step_chord();
        else
            draw_steps();
        break;
    case P_CHARACTER: case P_INSERT2: case P_FX1: case P_FX2: case P_MASTER2:
        draw_slot_pg(ui.page);
        break;
    case P_SENDS: draw_sends(); break;
    case P_ENGINE: case P_PLAY: case P_PLAY2: case P_SUB: case P_ENV: case P_ENV2: case P_KITF: case P_FILTER: case P_LFO:
    case P_LFO2: case P_MENV1: case P_MENV2: case P_PLAYERS: case P_PLAYERS2: case P_PLAYERS3:
        if (trk == AUX_BRAIN)
            draw_brain();
        else if (trk == AUX_WEAVE)
            draw_weave_play();
        else if (is_aux(trk))
            draw_slot_pg(fx_pg(trk));            /* (an effect track's Engine page: its slot's) */
        else if (ui.page == P_ENGINE || (is_drum(trk) && (ui.page == P_PLAY || ui.page == P_SUB)))
            draw_engine();
        else if (ui.page == P_PLAY)
            draw_play();
        else if (ui.page == P_PLAY2 && is_drum(trk))
            draw_sends();
        else if (ui.page == P_PLAY2 && is_midi(trk))
            draw_play2();
        else if (ui.page == P_PLAY2)
            draw_volume();
        else if (ui.page == P_SUB)
            draw_sub();
        else if (ui.page == P_ENV && is_drum(trk))
            draw_key_env();
        else if (ui.page == P_ENV2 && is_drum(trk))
            draw_key_fenv();
        else if (ui.page == P_ENV || ui.page == P_ENV2 || ui.page == P_MENV1 || ui.page == P_MENV2)
            draw_env(ui.page == P_ENV ? 0 : ui.page == P_ENV2 ? 1 : 2 + ui.page - P_MENV1);
        else if (ui.page == P_FILTER || ui.page == P_KITF)
            draw_filter();
        else if (ui.page == P_LFO || ui.page == P_LFO2)
            draw_lfo();
        else
            draw_players();
        break;
    case P_MIX: draw_mix(); break;
    case P_THROWS: draw_punch(); break;
    case P_WEAVE: draw_weave(); break;
    case P_NOFX: draw_nofx(); break;
    case P_MASTER: case P_MASTER3: draw_master(); break;
    case P_MFILT: draw_mfilt(); break;
    case P_GLFO: draw_glfo(); break;
    case P_MOD: draw_mod(); break;
    default: draw_status(); break;
    }
}
