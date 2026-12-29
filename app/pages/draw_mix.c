/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_mix.c: Mix, Master's filter, the shared LFO and Status. A part of pages.c, which says the order. */

/* the Mix page: a strip a track, its meter (after the fader, eng_peak) and its fader on one scale in dB, +6 at the
 * top, -48 at the foot, a line at 0 dB. The meter falls 24 dB a second; its peak holds a second, then falls too.
 * The conductor and the throws make no sound: their name alone */
#define MIX_TOP 6
#define MIX_H 80
#define MIX_DB_HI 6.0f
#define MIX_DB_LO (-48.0f)
static int32_t mix_y(float db)                   /* a level in dB: its height in the well, 0 .. MIX_H */
{
    db = db > MIX_DB_HI ? MIX_DB_HI : db < MIX_DB_LO ? MIX_DB_LO : db;
    return (int32_t)((db - MIX_DB_LO) * (float)MIX_H / (MIX_DB_HI - MIX_DB_LO) + 0.5f);
}
static float lin_db(float g) { return g > 1e-6f ? fm_log2f(g) * 6.0206f : -120.0f; }
static int lev_now(int t)                             /* a track's level now (a lock's, a motion's) */
{
    int lv = engine_live(t, TP_LEVEL);
    return lv >= 0 ? lv : proj.trk[t].par[TP_LEVEL];
}
static float mix_db[NALLTRK];                        /* the meters now, dB */
static void draw_mix(void)
{
    static float m_hold[NALLTRK];
    float *const m_db = mix_db;
    static uint32_t m_hold_ms[NALLTRK], m_last;
    static const char SHORT_NM[NALLTRK][3] = {"1", "2", "3", "4", "5", "6", "7", "8", "CO", "TH", "F1", "F2", "WV"};
    static const int8_t COL[NALLTRK] = {0, 1, 2, 3, 4, 5, 6, 7, -1, -1, 8, 9, -1};   /* the strips' places (the conductor and the
                                                                              * throws make no sound: none) */
    uint32_t now = plat_ms(), dt = now - m_last;
    int sel = sel_trk();
    uint32_t h = hash_u(hash_u(hash_u(2166136261u, 0x3Cu), (uint32_t)sel | (uint32_t)seq.mute << 4), ui.solo | (uint32_t)ui.solo_lat << 16);
    for (int t = 0; t < NTRK; t++)               /* (the mixer's mutes) */
        h = hash_u(h, proj.mixm[t]);
    float fall = (float)(dt > 1000u ? 1000u : dt) * 0.024f;
    m_last = now;
    for (int t = 0; t < NALLTRK; t++) {          /* the engine's loudest since the last look, then the fall */
        float db = lin_db((float)ui_peak[t] * (1.0f / 16383.5f));   /* (meters_take's) */
        if (t < NTRK && (seq.mute >> t & 1u) && ui_ghost[t] && lev_now(t))   /* a muted track's steps: a meter in grey
                                                      * all the same (at its fader, less for a softer step), an empty
                                                      * track's none, nor a kit's sound muted alone (#142) */
            db = fm_maxf(db, lin_db(tp_level_gain(lev_now(t)) * (float)ui_ghost[t] * (1.0f / 127.0f)) - 6.0f);
        if (dt > 250u)                           /* (back on the page: what piled up meanwhile is old) */
            m_db[t] = m_hold[t] = MIX_DB_LO - 1.0f;
        m_db[t] = fm_maxf(db, m_db[t] - fall);
        if (db >= m_hold[t]) {
            m_hold[t] = db;
            m_hold_ms[t] = now;
        } else if (now - m_hold_ms[t] > 1000u) {
            m_hold[t] -= fall;
        }
        h = hash_u(h, (uint32_t)mix_y(m_db[t]) | (uint32_t)mix_y(m_hold[t]) << 8 |
                      (uint32_t)lev_now(t) << 16);
    }
    if (!begin_main(h))
        return;
    int32_t y0 = MIX_TOP + MIX_H;                /* the wells' foot */
    static const int8_t MARK[3] = {0, -12, -24};
    static const char MARK_NM[3][4] = {"0", "-12", "-24"};
    for (int i = 0; i < 3; i++)                  /* the scale, at the right */
        ui_t(239, y0 - mix_y((float)MARK[i]) - 4, MARK_NM[i], FSPEC(FT_XS, AL_R, CK_DIM));
    for (int t = 0; t < NALLTRK; t++) {
        if (COL[t] < 0)
            continue;
        int32_t x = 2 + COL[t] * 19 + (COL[t] >= 8 ? 14 : 0);
        int muted = t < NSEQT && (seq.mute >> t & 1u), sound = t < NTRK || is_fx(t);
        uint16_t ink = muted ? K_FAINT : trk_ink(t);      /* (muted: its steps, grey; lint_contrast: the meter's) */
        /* the mixer's (audio) state in the number's place, centred on the column: a crossed speaker muted (grey out
         * of a solo), "W" wet only (in its ink); else the number */
        const int out = t < NTRK && ui.solo && !(ui.solo >> t & 1u), in = t < NTRK && (ui.solo >> t & 1u);
        const int amute = out || (t < NTRK && proj.mixm[t] == MIX_MUTE && !in);
        if (amute) {
            const uint16_t c = out ? K_FAINT : t == sel ? K_TEXT : K_DIM;   /* lint_contrast: a sign on the ground */
            const int32_t gx = x + 7 - 5, gy = 98;      /* (10 wide: the cone 4, a gap, the cross 5; 7 tall, on the
                                                         * digits' middle: their caps 97 .. 105) */
            cv_rect(gx, gy + 2, 2, 3, c);
            cv_rect(gx + 2, gy + 1, 1, 5, c);
            cv_rect(gx + 3, gy, 1, 7, c);
            for (int i = 0; i < 5; i++) {
                cv_rect(gx + 5 + i, gy + 1 + i, 1, 1, c);
                cv_rect(gx + 9 - i, gy + 1 + i, 1, 1, c);
            }
        } else if (t < NTRK && proj.mixm[t] == MIX_WET)
            text_c(x + 7, 94, &FONT_XS, S_W, trk_ink(t));
        else
            text_c(x + 7, 94, &FONT_XS, SHORT_NM[t], t == sel ? K_TEXT : K_DIM);
        if (muted)                               /* the scene's (note) mute: a dim row and a bar */
            ui_r(x + 2, 114, 10, HRC(2, 0, CK_FAINT));
        if (t == sel)
            ui_fr(x - 2, MIX_TOP - 2, 18, HFR(MIX_H + 4, 4, CK_TEXT, CK_BG));
        if (!sound)
            continue;
        int32_t lv = mix_y(m_db[t]), pk = mix_y(m_hold[t]);
        int v = lev_now(t);
        int32_t fy = v ? mix_y(lin_db(tp_level_gain(v))) : 0;
        ui_r(x, MIX_TOP, 14, HRC(MIX_H, 3, CK_PANEL));
        for (int i = 0; i < 3; i++)              /* 0, -12, -24 dB */
            ui_r(x + (i ? 4 : 0), y0 - mix_y((float)MARK[i]), i ? 6 : 14, HRC(1, 0, CK_PANEL2));
        if (lv > 0)
            cv_round(x + 3, y0 - lv, 8, lv, 2, ink);
        if (pk > 1)
            cv_rect(x + 3, y0 - pk, 8, 1, ink);
        cv_round(x - 1, y0 - fy - 2, 16, 4, 1, !amute && t == sel ? K_SEL : K_DIM);   /* the fader (hollow: muted) */
        cv_rect(x + 1, y0 - fy - amute, 12, 1 + amute, K_BG);
    }
    if (ui.solo)
        text_r(239, 104, &FONT_XS, ui.solo_lat ? S_SOLO : S_SOLO_2, ui.solo_lat ? K_SEL : K_TEXT);
    cv_blit(0, MAIN_Y);
}
static __attribute__((noinline)) void draw_master(void)   /* (noinline, ours: inlined into draw_page with
                                                      * mod_shown it laid a switch table stack_check could not bound,
                                                      * as draw_mod's) */
{
    int pg = ui.page == P_MASTER ? 0 : 2;
    uint8_t ms[NMS];
    const uint8_t *m = mod_shown(MODT_MST, proj.master, ms, NMS);   /* (MOD VIEW: as the MOD lanes play them) */
    uint32_t h = hash_u(hash_u(2166136261u, 0x3Au), (uint32_t)pg);
    const int32_t x0 = 0, y0 = PLOT_Y, hh = PLOT_H, cy = y0 + hh / 2;
    int32_t w = 240;
    int pv = pg == 2 ? (int)(eng_pump_db * (float)(hh - 10) / 24.0f)   /* the pump's duck, now (pixels) */
                     : (int)(eng_clip * (float)(hh - 10));   /* how deep CLIP is clipping, now (its ceiling: all) */
    for (int i = 0; i < NMS; i++)
        h = hash_u(h, m[i]);
    h = hash_u(h, (uint32_t)pv);
    if (!begin_main(h))
        return;
    if (pg == 0)
        w = 182;                                     /* (CLIP, KNOB 4, its column on the right) */
    ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
    if (pg == 0) {
        pen_t pn = {0};
        const int32_t cx = 202, v = m[MS_CLIP] * (hh - 10) / 127;
        ui_r(cx, y0, 30, HRC(hh, 4, CK_PANEL));        /* CLIP: its drive up from the bottom, as Master Out's knobs; */
        ui_r(cx, y0 + hh - v, 30, HRC(v, 4, CK_NOW));
        if (pv > 0)                                  /* how deep it clips now, hanging from the top, as the pump's
                                                      * duck */
            ui_r(cx + 4, y0 + 2, 22, HRC(pv < hh - 4 ? pv : hh - 4, 3, CK_NOW_M));
        ui_t(cx + 15, y0 + hh + 3, m[MS_CLIP] ? S_DRIVE : S_DRIVE_OFF, FSPEC(FT_XS, AL_C, CK_DIM));
        for (int32_t x = 0; x <= w; x++) {           /* the three bands, eased into each other */
            float u = (float)x / (float)w * 3.0f - 0.5f, g0, g1, t, b;
            int i = u < 0.0f ? 0 : u >= 2.0f ? 2 : (int)u;
            static const uint8_t BAND[3] = {MS_EQ_LO, MS_EQ_MID, MS_EQ_HI};
            t = u - (float)i;
            t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
            t = t * t * (3.0f - 2.0f * t);
            g0 = (float)m[BAND[i]];
            g1 = (float)m[BAND[i < 2 ? i + 1 : 2]];
            b = g0 + (g1 - g0) * t;
            pen_to(&pn, (float)(x0 + x), (float)cy - (b - 64.0f) * (float)(hh / 2 - 6) / 64.0f, K_NOW);
        }
        ui_t(1, y0 + hh + 3, S_64_KEEPS_A_BAND_FLAT, FSPEC(FT_XS, AL_L, CK_DIM));
    } else {
        NAMES_H(MS_BAR, 4, "drums", "melodic", "comp", "pump");   /* (the knobs' names, MS_NAME) */
        for (int i = 0; i < 4; i++) {
            int32_t x = x0 + i * 60, v = m[MS_PERC + i] * (hh - 10) / 127;
            ui_r(x + 15, y0, 30, HRC(hh, 4, CK_PANEL));
            cv_round(x + 15, y0 + hh - v, 30, v, 4, i == 2 ? K_NOW_M : K_NOW);
            if (i == 3 && pv > 0)                    /* the pump: its duck now, hanging from the top */
                ui_r(x + 19, y0 + 2, 22, HRC(pv < hh - 4 ? pv : hh - 4, 3, CK_NOW_M));
            ui_t(x + 30, y0 + hh + 3, nm_at(MS_BAR, i), FSPEC(FT_XS, AL_C, CK_DIM));
        }
    }
    cv_blit(0, MAIN_Y);
}
/* Master Filter: each filter's response (fx.c master_filter_db), 20 Hz .. 20 kHz across, +12 .. -24 dB down; the
 * drums', the melodic group's and the mix's, one above the other, their knobs' words beside (LOOM fa088b9) */
static void draw_mfilt(void)
{
    NAMES_H(MFILT_OF, 3, "drums", "melodic", "mix");
    uint8_t ms[NMS];
    const uint8_t *m = mod_shown(MODT_MST, proj.master, ms, NMS);   /* (MOD VIEW: as the MOD lanes play them) */
    uint32_t h = hash_u(hash_u(2166136261u, 0x3Bu), (uint32_t)m[MS_DFILT] | (uint32_t)m[MS_MELF] << 8 |
                                                     (uint32_t)m[MS_MFILT] << 16 | (uint32_t)m[MS_FRES] << 24);
    const int32_t x0 = 0, w = 240, y0 = LY(10, 2), gap = 4;
    const int32_t ph = (MAIN_H - y0 - 2 * gap - 11) / 3;
    if (!begin_main(h))
        return;
    for (int j = 0; j < 3; j++) {
        const int v = m[j == 0 ? MS_DFILT : j == 1 ? MS_MELF : MS_MFILT], r = m[MS_FRES];
        const int32_t top = y0 + j * (ph + gap), zero = top + ph / 3;   /* (0 dB a third down: +12 above, -24 below) */
        const int on = master_filter_hz(v) != 0.0f;
        pen_t pn = {0};
        char t[16];
        ui_r(x0, top, w, HRC(ph, 4, CK_PANEL));
        ui_r(x0 + 4, zero, w - 8, HRC(1, 0, CK_LINE));
        for (int32_t x = 0; x <= w - 8; x += 2) {
            float hz = 20.0f * fm_exp2f((float)x * (9.9657843f / (float)(w - 8))), db = master_filter_db(v, r, hz);
            db = db > 12.0f ? 12.0f : db < -24.0f ? -24.0f : db;
            pen_to(&pn, (float)(x0 + 4 + x), (float)zero - db * ((float)ph / 36.0f), on ? K_NOW : K_DIM);
        }
        mfilt_text(v, t);
        {   /* (the names over the curve, on the panel's ground) */
            const int32_t ty = top + ph - 2 - FONT_XS.h, tw = text_w(&FONT_XS, t);
            ui_r(x0 + 6, ty, text_w(&FONT_XS, nm_at(MFILT_OF, j)) + 4, HRC(FONT_XS.h, 0, CK_PANEL));
            ui_r(x0 + w - 10 - tw, ty, tw + 4, HRC(FONT_XS.h, 0, CK_PANEL));
            ui_t(x0 + 8, ty, nm_at(MFILT_OF, j), FSPEC(FT_XS, AL_L, CK_DIM));
            text_r(x0 + w - 8, ty, &FONT_XS, t, on ? K_TEXT : K_DIM);
        }
    }
    cv_blit(0, MAIN_Y);
}
static const felucca_font_t *setup_f;                /* setup_row's face (0: FONT_S) */
static void setup_row(int32_t y, text_t name, text_in val)
{
    const felucca_font_t *f = setup_f ? setup_f : &FONT_S;
    cv_text(1, y, f, name, K_DIM);
    text_r(239, y, f, val, K_TEXT);
}
/* the shared LFO: its shape across a cycle, a dot where it is now; the tracks it moves, lit */
static void draw_glfo(void)
{
    const uint8_t *g = proj.trk[AUX_BRAIN].par;
    int sh = g[TP_LTYPE] % (NGS + 1), now = (int)(engine_glfo_now() * 24.0f), route = (int)glfo_route();
    uint32_t h = hash_u(hash_u(2166136261u, 0x6F0u), (uint32_t)sh | (uint32_t)route << 4 | (uint32_t)g[TP_LDEST] << 12 |
                                           (uint32_t)(now + 32) << 16 | (uint32_t)g[TP_LAMT] << 24);
    h = hash_u(h, g[TP_P1]);
    if (sh - 1 == GS_PUMP)                       /* (its record scrolls) */
        h = hash_u(h, ui.frame / 2);
    const int32_t x0 = 0, w = 230, cy = 40;
    pen_t pn = {0};
    char t[24];
    if (!begin_main(h))
        return;
    if (!sh) {
        ui_t(120, 24, S_THE_SHARED_LFO_IS_OFF, FSPEC(FT_B, AL_C, CK_TEXT));
        ui_t(120, 50, S_TURN_KNOB_1_TO_CHOOSE_A_SHAPE, FSPEC(FT_S, AL_C, CK_DIM));
    } else if (sh - 1 == GS_PUMP) {              /* a pump: a record of its duck, scrolling (duck_trace) */
        duck_trace(NTRK, -engine_glfo_now(), x0, cy - 24, w, 48);
        s_cat(t, S_DUCKS_THE_VOLUME);
        ui_t(1, 72, t, FSPEC(FT_XS, AL_L, CK_DIM));
        {
            int ks = g[TP_P1];
            char kt[24];
            s_cat(s_cat(kt, S_KITS), ks >= 1 && ks <= NDRUM ? TXT(DL_SOUND_NAME[ks - 1]) : T(all_sounds));
            ui_t(239, 72, kt, FSPEC(FT_XS, AL_R, CK_DIM));
        }
    } else {
        ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
        for (int i = 0; i <= 52; i++) {           /* (the random shape: a few steps, as it holds a value a cycle) */
            float ph = (float)i / 52.0f, v;
            switch (sh - 1) {
            case GS_TRI: v = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph; break;
            case GS_UP: v = 2.0f * ph - 1.0f; break;
            case GS_DOWN: v = 1.0f - 2.0f * ph; break;
            case GS_SQUARE: v = ph < 0.5f ? 1.0f : -1.0f; break;
            case GS_RANDOM: v = (float)((i / 13 * 5 + 3) % 7 - 3) / 3.0f; break;
            default: v = fm_sin_turns(ph); break;
            }
            pen_to(&pn, (float)x0 + ph * (float)w, (float)cy - v * 24.0f, K_NOW);
        }
        ui_r(x0 + w + 4, cy - now - 3, 6, HRC(6, 3, CK_TEXT));   /* (where it is now, at the right) */
        s_cat(s_cat(t, S_MOVES), nm_at(GLFO_DEST, g[TP_LDEST] % NGD));
        ui_t(1, 72, t, FSPEC(FT_XS, AL_L, CK_DIM));
        {                                         /* (on a kit: the sound it moves) */
            int ks = g[TP_P1];
            char kt[24];
            s_cat(s_cat(kt, S_KITS), ks >= 1 && ks <= NDRUM ? TXT(DL_SOUND_NAME[ks - 1]) : T(all_sounds));
            ui_t(239, 72, kt, FSPEC(FT_XS, AL_R, CK_DIM));
        }
    }
    for (int i = 0; i < NTRK; i++) {             /* the tracks it moves: black keys 1-8 */
        int32_t x = i * 61 / 2, on = route >> i & 1;
        cv_round(x, 90, 26, 16, 4, on ? trk_ink(i) : K_PANEL);
        text_c(x + 13, 92, &FONT_XS, TRACK_NAME[i], on ? K_BG : K_DIM);
    }
    cv_blit(0, MAIN_Y);
}
static uint32_t status_peak;                          /* the highest peak shown since the screen reader said it (ui.c) */
static void draw_status(void)
{
    char t[24], *e;
    uint32_t cpu = plat_cpu_pct(), peak = plat_cpu_peak_pct(), xr = plat_xruns();
    if (peak > status_peak)
        status_peak = peak;
    uint32_t h = hash_u(2166136261u, 0x57A00u | cpu | peak << 8 | (uint32_t)eng_voices << 16 | (uint32_t)eng_voices_max << 24);
    h = hash_u(h, xr ^ eng_guard_count << 8 ^ (uint32_t)engine_core2_state() << 28);
    h = hash_u(h, (uint32_t)(uh_nst - uh_undone) | (uint32_t)uh_undone << 8);
    if (!begin_main(h))
        return;
    if (LARGE)                                       /* (large type: the debug build's seven rows at 12 px) */
        setup_f = &LFONT_XS;
    e = num_s(cpu, t);
    e = s_cat(e, S_PEAK_2);
    e = num_s(peak, e);
    s_cat(e, S_LIT_12);
    setup_row(LY(2, 1), S_AUDIO_LOAD_2, t);
    e = num_s((uint32_t)eng_voices_shown(), t);
    e = s_cat(e, S_OF);
    e = num_s((uint32_t)eng_voices_max, e);
    setup_row(LY(18, 14), S_VOICES, t);
    setup_row(LY(34, 27), S_SECOND_CORE, nm_at(CORE2_NAME, engine_core2_state() & 3));
    num_s(eng_guard_count, t);
    setup_row(50, S_GUARD_TRIPS, t);
    num_s(xr, t);
    setup_row(66, S_DROPOUTS_2, t);
    setup_row(LY(82, 53), S_FLASH_READ, plat_flash_read());
    e = num_s((uint32_t)(uh_nst - uh_undone), t);    /* (local fork) the undo stages held, of UNDO_N */
    e = s_cat(e, S_LIT_19);
    e = num_s(uh_undone, e);
    e = s_cat(e, S_OF);
    num_s(UNDO_N, e);
    setup_row(98, S_UNDO_REDO, t);
    setup_f = 0;   /* (the resource region: the
                                                                                     * installer writes them) */
    cv_blit(0, MAIN_Y);
}

/* the page's ink: that of the track its header names; the project's own color (theme->aux, as COND, THROW and MOD) on a
 * page of the whole project (Song, Throws, GLO's but Mix, whose knobs are the track's): the same on every track (#114) */
static uint16_t page_ink(void)
{
    return page_proj() ? theme->aux : trk_ink(page_trk(ui.page));
}
static void ink_follow(void)                         /* another track: its ink, every band drawn again */
{
    int trk = sel_trk();
    const bands_t *b = &BANDS[!loom_type(large_type()) ? 0     /* (large type: its faces there, gfx_loom.c) */
                              : steps_page(ui.page) && is_seqt(trk) && trk != AUX_WEAVE ? 2 : 1];
    theme = THEME_OF_PROJ();
    if (k_th == theme && k_now == page_ink() && band == b)
        return;
    if (!k_th || band != b)                          /* the first draw, another type: the whole screen. Not another theme:
                                                      * the bands and the list's rows leave no gap, and the empty
                                                      * screen before them showed as a flash */
        lcd_fill(0, 0, 240, 240, K_BG);
    band = b;
    k_th = theme;
    k_now = page_ink();
    k_tint = ink_mix(k_now, theme->tint);
    k_mid = ink_mix(k_now, theme->mid);
    k_mid_ink = ink_on(k_mid);
    for (uint32_t i = 0; i < sizeof ui.sig / sizeof ui.sig[0]; i++)
        ui.sig[i] ^= 0x5A5A5A5Au;
}
/* ARP's Weave page: what is woven into the track and how, in words with their names, and its first bar three
 * ways: its own steps, the other pattern's, and what plays woven (each step in the ink of the pattern it came from) */
static void weave_row(int32_t y, const char *label, uint16_t lc, const tpat_t *p, const tpat_t *a,
                      const tpat_t *b, int ka, int kb, int rule, uint16_t ca, uint16_t cb, int bar)
{
    cv_text(1, y - LARGE, LY(&FONT_XS, F_CAP), label, lc);   /* (large type: the label small, as the cells) */
    for (int j = 0; j < 16; j++) {               /* the bar shown (OCT): steps bar * 16 .., a shorter pattern round again */
        int32_t x = 49 + j * 12;
        int i = bar * 16 + j;
        step_t w;
        const step_t *st = &w, *own = pst(a, i % (tp_len(a) ? tp_len(a) : 1));
        uint16_t c;
        if (p)
            st = pst(p, i % (tp_len(p) ? tp_len(p) : 1));
        else
            weave_step(&pats, a, ka, b, kb, rule, (uint32_t)i, &w);
        c = step_empty(st) ? K_PANEL : p ? (p == a ? ca : cb) : memcmp(&w, own, sizeof w) ? cb : ca;
        cv_round(x, y + 1, 10, 10, 2, c);
        if (j % 4 == 0 && step_empty(st))
            ui_r(x + 4, y + 9, 1, HRC(2, 0, CK_LINE));     /* (the beats, where nothing is) */
    }
}
