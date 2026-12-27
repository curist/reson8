/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_play.c: the aux tracks' pages, Throws and Play. A part of pages.c, which says the order. */

/* the aux tracks' pages */
/* the conductor in large type (82 px): the key at 20 px (its own knobs show it at 31 on Engine), with the degree on
 * Engine; then what the page says (12 px, as the hints), and the tracks that follow as today's 22 px chips */
static void brain_large(const uint8_t *p, int key, int sc, int deg, int src)
{
    char t[48], *e;
    int32_t cy;                                      /* the chips' row */
    e = bpe_cat(s_cat(t, NOTE_NAME[key]), S_LIT);
    s_cat(e, BS_NAME[sc]);
    ui_t(12, cap_y(0, 26, &FONT_B), t, FSPEC(FT_B, AL_L, CK_TEXT));
    if (ui.page == P_PLAY) {
        cv_text_b(12, 28, F_CAP, S_PRESS_BLACK_KEYS_1_TO_8_TO_ROUTE_TRACKS, K_DIM);
        cv_text_b(12, 42, F_CAP, S_TRACKS_THAT_FOLLOW, K_DIM);
        cy = 58;
    } else if (ui.page == P_SUB) {                   /* (the follow track's name: on its knob, and in the line) */
        /* (what the chips are: Engine says it over the same chips; here the follow track's two lines) */
        if (!src)
            cv_text_b(12, 29, F_CAP, S_WITH_FOLLOW_OFF_THE_CONDUCTOR_S, K_DIM), cv_text_b(12, 41, F_CAP, S_OWN_KEYS_AND_STEPS_SET_THE_CHORDS, K_DIM);
        else if (is_drum(src - 1)) {
            bpe_cat(s_cat(t, TRACK_NAME[src - 1]), S_IS_A_KIT_SO_IT_HAS_NO_NOTES);
            cv_text(12, 29, F_CAP, t, K_REC);
        } else {
            bpe_cat(s_cat(t, TRACK_NAME[src - 1]), S_S_NOTES_SET_THE_CHORD);
            cv_text(12, 29, F_CAP, t, K_DIM);
            cv_text_b(12, 41, F_CAP, S_PLAY_CHORDS_OR_A_BASS_LINE_ON_IT, K_DIM);
        }
        cy = 58;
    } else {
        e = bpe_cat(t, S_DEGREE);
        if (deg > 0)
            e = bpe_cat(e, S_LIT_5);
        num_i(deg, e);
        text_r(230, cap_y(0, 26, &FONT_B), &FONT_B, t, deg ? K_NOW : K_DIM);
        {   /* under the degree: a link, and the active chord's tones (what harmony plays) left of it */
            int32_t r = 230;
            if (p[TP_E4]) {
                ui_t(r, 30, LINK_NAME[p[TP_E4] % 9], FSPEC(FT_XS, AL_R, CK_DIM));
                r -= text_w(&FONT_XS, LINK_NAME[p[TP_E4] % 9]) + 4;
                ui_tb(r, 30, S_HEARD_ON, FSPEC(FT_XS, AL_R, CK_DIM));
                r -= text_w(&FONT_XS, "heard on") + 8;
            }
            if (seq.brain_chord) {
                char cb[24], *q = cb;
                *q = 0;
                for (int i = 0; i < SN; i++) {
                    int v = (int)(seq.brain_chord >> (8 * i) & 0xFFu);
                    if (!v)
                        continue;
                    if (q != cb)
                        q = bpe_cat(q, S_LIT);
                    q = s_cat(q, NOTE_NAME[v % 12]);
                }
                ui_t(r, 30, cb, FSPEC(FT_XS, AL_R, CK_DIM));
            }
        }
        cv_text_b(12, 36, F_CAP, src ? S_TRACKS_THAT_FOLLOW_THE_SOURCE_IN_COLOR : S_TRACKS_THAT_FOLLOW, K_DIM);
        cy = 52;
    }
    for (int i = 0; i < NTRK; i++) {                 /* (as today's: 22 px, 27 apart) */
        int32_t x = 12 + i * 27;
        int m = proj.trk[i].par[TP_BRAIN] % NBM;
        num_s((uint32_t)i + 1u, t);
        if (src == i + 1) {
            cv_round(x, cy, 22, 22, 5, trk_ink(i));
            ui_t(x + 11, cap_y(cy, 22, &FONT_B), t, FSPEC(FT_B, AL_C, CK_BG));
            continue;
        }
        if (m == BM_DIATONIC || m == BM_HARMONY)
            ui_r(x, cy, 22, HRC(22, 5, CK_TEXT));
        else if (m == BM_TRANSPOSE || m == BM_DEGREE)
            ui_fr(x, cy, 22, HFR(22, 5, CK_TEXT, CK_BG));
        else
            ui_fr(x, cy, 22, HFR(22, 5, CK_LINE, CK_BG));
        if (m >= BM_HARMONY)                          /* the harmony modes: a bar under the number (as today's) */
            cv_rect(x + 6, cy + 18, 10, 2, m == BM_HARMONY ? K_BG : K_TEXT);
        text_c(x + 11, cap_y(cy, 22, &FONT_B), &FONT_B, t, m == BM_DIATONIC || m == BM_HARMONY ? K_BG : m ? K_TEXT : K_DIM);
    }
}
/* a page's title (FONT_B) and the line that says what it does: today under it; large type, right-aligned on the title's
 * line when it fits there (else under it). Returns the y under them */
static int32_t title_sub(const char *title, uint16_t sub_off, uint16_t sc)
{
    char sub[BPE_STR_MAX + 1];
    bpe_cat(sub, sub_off);
    int32_t tw = ui_t(12, LY(4, cap_y(0, 26, &FONT_B)), title, FSPEC(FT_B, AL_L, CK_TEXT));
    if (!LARGE) {
        cv_text(12, 24, F_CAP, sub, sc);
        return 40;
    }
    if (tw + 10 + text_w(F_CAP, sub) <= 230) {
        text_r(230, cap_y(0, 26, F_CAP), F_CAP, sub, sc);
        return 28;
    }
    cv_text(12, 25, F_CAP, sub, sc);
    return 40;
}
static void draw_brain(void)
{
    const uint8_t *p = proj.trk[AUX_BRAIN].par;
    int key = seq.brain_key % 12, sc = seq.brain_scale % NBS, deg = (int8_t)seq.brain_deg, src = p[TP_E1] % 9u;
    uint32_t chord = seq.brain_chord;
    uint32_t h = hash_u(hash_u(hash_u(2166136261u, 0xB0u), (uint32_t)key | (uint32_t)sc << 4 |
                                          (uint32_t)(deg + 64) << 8 | (uint32_t)src << 16 | (uint32_t)ui.page << 20 |
                                          (uint32_t)p[TP_E4] << 26), chord);
    char t[48], *e;
    for (int i = 0; i < NTRK; i++)
        h = hash_u(h, proj.trk[i].par[TP_BRAIN] | (uint32_t)is_drum(i) << 4);
    if (!begin_main(h))
        return;
    if (LARGE) {
        brain_large(p, key, sc, deg, src);
        cv_blit(0, MAIN_Y);
        return;
    }
    {                                                /* the headline: the chord when it has a name ("Am7", then
                                                      * "in C major" smaller), else, or on the scene's home triad, the
                                                      * key and scale (LOOM 81f24644) */
        uint8_t nt[SN];
        int n = 0, root = 0, sh;
        for (int i = 0; i < SN; i++)
            if (chord >> (8 * i) & 0xFFu)
                nt[n++] = (uint8_t)(chord >> (8 * i));
        sh = brain_headline_shape(nt, n, &root);
        if (sh) {
            int32_t x;
            s_cat(s_cat(t, NOTE_NAME[root]), CH_SUF[sh - 1]);
            x = ui_t(12, 4, t, FSPEC(FT_L, AL_L, CK_TEXT));
            s_cat(bpe_cat(s_cat(s_cat(t, "in "), NOTE_NAME[key]), S_LIT), BS_NAME[sc]);
            ui_t(x + 8, 14, t, FSPEC(FT_LXS, AL_L, CK_DIM));
        } else {
            s_cat(bpe_cat(s_cat(t, NOTE_NAME[key]), S_LIT), BS_NAME[sc]);
            ui_t(12, 4, t, FSPEC(FT_L, AL_L, CK_TEXT));
        }
    }
    if (src) {
        s_cat(bpe_cat(t, S_CHORDS_FROM), TRACK_NAME[src - 1]);
        text_r(230, LY(6, 3), F_CAP, t, K_DIM);
    }
    if (ui.page == P_PLAY) {
        cv_text_b(12, LY(44, 34), F_CAP, S_PRESS_BLACK_KEYS_1_TO_8_TO_ROUTE_TRACKS, K_DIM);
    } else if (ui.page == P_SUB) {
        if (!src)
            cv_text_b(12, LY(34, 35), F_CAP, S_WITH_FOLLOW_OFF_THE_CONDUCTOR_S, K_DIM), cv_text_b(12, LY(48, 46), F_CAP, S_OWN_KEYS_AND_STEPS_SET_THE_CHORDS, K_DIM);
        else if (is_drum(src - 1)) {
            bpe_cat(s_cat(t, TRACK_NAME[src - 1]), S_IS_A_KIT_SO_IT_HAS_NO_NOTES);
            cv_text(12, LY(40, 38), F_CAP, t, K_REC);
        } else {
            bpe_cat(s_cat(t, TRACK_NAME[src - 1]), S_S_NOTES_SET_THE_CHORD);
            ui_t(12, 34, t, FSPEC(FT_XS, AL_L, CK_DIM));
            ui_tb(12, 48, S_PLAY_CHORDS_OR_A_BASS_LINE_ON_IT, FSPEC(FT_XS, AL_L, CK_DIM));
        }
    } else {
        e = bpe_cat(t, S_DEGREE);
        if (deg > 0)
            e = bpe_cat(e, S_LIT_5);
        num_i(deg, e);
        cv_text(12, 44, &FONT_B, t, deg ? K_NOW : K_DIM);
        if (chord) {                         /* the active chord: the tones harmony plays */
            char cb[24];
            char *q = cb;
            *q = 0;
            for (int i = 0; i < SN; i++) {
                int v = (int)(chord >> (8 * i) & 0xFFu);
                if (!v)
                    continue;
                if (q != cb)
                    q = bpe_cat(q, S_LIT);
                q = s_cat(q, NOTE_NAME[v % 12]);
            }
            ui_t(230, 44, cb, FSPEC(FT_XS, AL_R, CK_DIM));
        }
        if (p[TP_E4]) {                      /* top right, under "chords from" when that shows (upstream 7c411e07:
                                              * it overlapped the chord's tones) */
            int32_t ky = src ? 20 : 6;
            ui_t(230, ky, LINK_NAME[p[TP_E4] % 9], FSPEC(FT_XS, AL_R, CK_DIM));
            ui_tb(230 - text_w(&FONT_XS, LINK_NAME[p[TP_E4] % 9]) - 4, ky, S_HEARD_ON, FSPEC(FT_XS, AL_R, CK_DIM));
        }
    }
    {   /* large type, Follow: "tracks that / follow" at the chips' left (the lines above taken) */
        int side = LARGE && ui.page == P_SUB;
        if (side)
            cv_text_b(4, 60, F_CAP, S_TRACKS_THAT, K_DIM), cv_text_b(4, 69, F_CAP, src ? S_FOLLOW_3 : S_FOLLOW_2, K_DIM);
        else
            cv_text_b(12, LY(70, 48), F_CAP, src ? S_TRACKS_THAT_FOLLOW_THE_SOURCE_IN_COLOR : S_TRACKS_THAT_FOLLOW, K_DIM);
    }
    for (int i = 0; i < NTRK; i++) {
        int32_t x = 12 + i * 27;
        int m = proj.trk[i].par[TP_BRAIN] % NBM;
        num_s((uint32_t)i + 1u, t);
        if (src == i + 1) {                          /* the FOLLOW track: the chords come from it */
            cv_round(x, LY(86, 63), LY(22, 18), LY(22, 18), 5, trk_ink(i));
            text_c(x + LY(11, 9), LY(90, 64), LY(&FONT_B, &LFONT_B), t, K_BG);
            continue;
        }
        if (m == BM_DIATONIC || m == BM_HARMONY)
            ui_r(x, 86, 22, HRC(22, 5, CK_TEXT));
        else if (m == BM_TRANSPOSE || m == BM_DEGREE)
            ui_fr(x, 86, 22, HFR(22, 5, CK_TEXT, CK_BG));
        else
            ui_fr(x, 86, 22, HFR(22, 5, CK_LINE, CK_BG));
        if (m >= BM_HARMONY)                          /* the harmony modes: a bar under the number */
            cv_rect(x + 6, 104, 10, 2, m == BM_HARMONY ? K_BG : K_TEXT);
        text_c(x + 11, 90, &FONT_B, t, m == BM_DIATONIC || m == BM_HARMONY ? K_BG : m ? K_TEXT : K_DIM);
    }
    cv_blit(0, MAIN_Y);
}
/* Throws: the octave once, as both octaves throw the same: each key named, its two lights the drums' (the lower
 * octave's keys) and the melodic tracks' (the upper's) (#86) */
static void punch_lights(int32_t cx, int32_t y, int32_t w, int d, int m, uint32_t off)
{
    if (off == CK_BG) {                              /* a key that throws: its lit light in a ring of the ground, clear of the
                                                      * key's color in every theme (an unlit one is the ground's itself) */
        if (d)
            ui_r(cx - w - 2, y - 1, w + 2, HRC(8, 3, CK_BG));
        if (m)
            ui_r(cx, y - 1, w + 2, HRC(8, 3, CK_BG));
    }
    ui_r(cx - w - 1, y, w, HRC(6, 2, d ? CK_NOW : off));
    ui_r(cx + 1, y, w, HRC(6, 2, m ? CK_NOW : off));
}
static void draw_punch(void)
{
    enum { WP = 34 };                                /* the white keys' pitch */
    const int32_t ky = LY(38, 31), wh = LY(50, 34), bh = LY(30, 21);   /* the keys' top, their heights */
    const uint32_t dm = eng_punch_drum, mm = eng_punch_mel;
    const int both = (ui.px_mode & (PXB_ON | PXB_HELD)) != 0;
    const int day = theme_day();                     /* (the white keys are the light ones in every theme) */
    const uint16_t hi = day ? K_BG : K_TEXT, lo = day ? K_TEXT : K_BG;
    const uint16_t ivory = col_mix(hi, lo, 3), down = col_mix(hi, lo, 9);   /* (a key that throws: darker, its lights
                                                      * clear on it) */
    if (!begin_main(hash_u(hash_u(2166136261u, 0xD0u), dm ^ (mm << 12) ^ (uint32_t)both << 31)))
        return;
    punch_lights(18, LY(6, 3), 8, 1, both, CK_LINE);        /* which light is whose (white 16: a key throws at both) */
    ui_tb(32, LY(1, 0), S_DRUMS, FSPEC(FT_LXS, AL_L, CK_DIM));
    punch_lights(222, LY(6, 3), 8, both, 1, CK_LINE);
    ui_tb(208, LY(1, 0), S_MELODIC, FSPEC(FT_LXS, AL_R, CK_DIM));
    {                                                /* the top key's: a throw at both groups, on or off */
        const int32_t w = LY(44, 54), h = LY(16, 14), x = 121 - w / 2;
        if (both)
            ui_r(x, 0, w, HRC(h, 4, CK_NOW));
        else
            ui_fr(x, 0, w, HFR(h, 4, CK_LINE, CK_BG));
        ui_t(x + w / 2, cap_y(0, h, &FONT_XS), "BOTH", FSPEC(FT_LXS, AL_C, both ? CK_BG : CK_DIM));
    }
    for (int b = 0; b < 2; b++)                      /* the white keys, then the black over them */
        for (int k = 0; k < 12; k++) {
            int w = 0;
            while (WHITE_K[w] < k)
                w++;
            if ((WHITE_K[w] != k) != b)
                continue;
            const int fx = punch_of_key(k) & 15, d = dm >> fx & 1u, m = mm >> fx & 1u;
            const char *n = PUNCH_NAME[fx];
            const uint32_t c = d || m ? CK_TEXT : CK_DIM;
            if (b) {
                const int32_t cx = 1 + w * WP;
                cv_round(cx - 11, ky - 1, 22, bh + 1, 3, K_BG);
                ui_fr(cx - 10, ky - 1, 20, HFR(bh, 3, d || m ? CK_TEXT : CK_LINE, d || m ? CK_LINE : day ? CK_TEXT : CK_BG));
                punch_lights(cx, ky + bh - LY(11, 9), 6, d, m, d || m ? CK_BG : CK_LINE);
                ui_t(cx, ky - LY(16, 17), n, FSPEC(FT_LXS, AL_C, c));
            } else {
                const int32_t cx = 1 + w * WP + WP / 2;
                cv_round(cx - 16, ky, 32, wh, 3, d || m ? down : ivory);
                punch_lights(cx, ky + wh - LY(11, 9), 11, d, m, d || m ? CK_BG : CK_DIM);
                ui_t(cx + (w == 1 ? -2 : w == 2 ? 2 : w == 6 ? -3 : 0), ky + wh, n, FSPEC(FT_LXS, AL_C, c));
            }
        }
    cv_blit(0, MAIN_Y);
}
static void draw_play(void)
{
    int trk = sel_trk();
    const uint8_t *p = par_now(trk);
    uint32_t h = hash_u(hash_u(2166136261u, 0x9Au), (uint32_t)trk | (uint32_t)p[TP_VMODE] << 4 | (uint32_t)eng_voices << 24);
    char t[40];
    if (!begin_main(h))
        return;
    int vm = p[TP_VMODE] % NVM;
    const uint16_t sub = vm == VM_POLY ? S_UP_TO_6_NOTES_AT_ONCE
                       : vm == VM_MONO ? S_ONE_VOICE_EACH_NOTE_RESTARTS
                       : vm == VM_LEGATO ? S_ONE_VOICE_HELD_KEYS_GLIDE
                       : vm == VM_RETRIG ? S_ONE_VOICE_EACH_NOTE_FROM_SILENCE : S_HELD_CHORDS_GLIDE_TO_THE_NEXT;
    int32_t ty;
    if (LARGE)                                       /* (large type: the line on the title's, right) */
        ty = title_sub(tp_info_par(TP_VMODE, p)->names[vm], sub, K_DIM);
    else {
        ui_t(12, 6, tp_info_par(TP_VMODE, p)->names[vm], FSPEC(FT_B, AL_L, CK_TEXT));
        cv_text_b(12, 26, F_CAP, sub, K_DIM);
        ty = 0;
    }
    const int nv = eng_voices_shown();
    for (int v = 0; v < NVOICE; v++)                 /* (large type: the dots as big as the line's room allows) */
        cv_round(12 + v * LY(13, 16), LY(50, ty + 8), LY(10, 13), LY(10, 13), 3, v < nv ? K_NOW : K_LINE);
    num_s((uint32_t)nv, bpe_cat(t, S_VOICES_SOUNDING));
    cv_text(12, LY(66, ty + 28), LY(F_CAP, &FONT_XS), t, K_DIM);
    cv_blit(0, MAIN_Y);
}
/* Play 2: the track's volume, a wedge of sixteen bars lit up to it (as the knob turns, or motion moves it) */
static void draw_volume(void)
{
    int trk = sel_trk(), v = par_now(trk)[TP_VOLUME], lit = (v * 16 + 63) / 127;
    uint32_t h = hash_u(hash_u(2166136261u, 0x0Du), (uint32_t)trk | (uint32_t)v << 4);
    int32_t top, base;
    if (!begin_main(h))
        return;
    top = title_sub("volume", S_THE_SOUNDS_OWN_LEVEL_BEFORE_MIXS, K_DIM) + 8;
    base = MAIN_H - 10;
    for (int i = 0; i < 16; i++) {                   /* (each bar taller: louder to the right) */
        int32_t bh = 6 + (base - top - 6) * i / 15;
        cv_round(12 + i * 14, base - bh, 10, bh, 3, i < lit ? K_NOW : K_LINE);
    }
    cv_blit(0, MAIN_Y);
}
/* a MIDI track's Play 2: the sound's octave, five places, the one now lit */
static void draw_play2(void)
{
    static const uint16_t WHAT[5] = {S_TWO_OCTAVES_DOWN_SUB, S_AN_OCTAVE_DOWN_BASS, S_AS_PLAYED,
                                     S_AN_OCTAVE_UP, S_TWO_OCTAVES_UP};
    int trk = sel_trk(), o = proj.trk[trk].par[TP_OCT] % 5;
    uint32_t h = hash_u(hash_u(2166136261u, 0x0Cu), (uint32_t)trk | (uint32_t)o << 4);
    if (!begin_main(h))
        return;
    ui_tb(12, 6, S_OCTAVE_2, FSPEC(FT_B, AL_L, CK_TEXT));
    ui_tb(12, 26, WHAT[o], FSPEC(FT_XS, AL_L, CK_DIM));
    for (int i = 0; i < 5; i++) {
        int x = 24 + i * 40;
        cv_round(x, 52, 32, 24, 5, i == o ? K_NOW : K_LINE);
        text_c(x + 16, 57, &FONT_XS, i == 2 ? "0" : OCT_N[i], i == o ? K_BG : K_DIM);
    }
    cv_blit(0, MAIN_Y);
}
