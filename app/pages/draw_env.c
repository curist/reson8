/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_env.c: the envelopes and the filter. A part of pages.c, which says the order. */

/* orbit's Sub page: the FM index from the note's start over two seconds (fall, floor), and how keyscale lowers it
 * up the keyboard (a second, fainter curve: two octaves up) */
/* knit's Sub page: its layers stacked, each as tall as its level: the wave (faint: the first page's), osc 2 at its
 * interval, the sub an octave down, the noise */
/* frames' Sub page (the fork's draw_jacq_env, 83f206e): where the scan goes over a note, from the knob's frame (the
 * faint line) up or down by the depth and back (the attack, then the decay), clipped at the table's ends; the time
 * across is the two, and the depth, the attack and the decay are the bytes frames.h wt_sub and wt_chunk read */
static void draw_frames_env(void)
{
    int trk = sel_trk();
    const uint8_t *p = par_now(trk);
    int dp = p[TP_X1], at = p[TP_X2], dc = p[TP_X3], dn = p[TP_X4] != 0, sc = p[TP_E2];
    uint32_t h = hash_u(hash_u(hash_u(2166136261u, 0xA9u), (uint32_t)trk | (uint32_t)dp << 4 | (uint32_t)at << 12 |
                                                           (uint32_t)dc << 20), (uint32_t)dn | (uint32_t)sc << 1);
    float ta = at ? 0.001f * fm_exp2f((float)at * (13.2877124f / 127.0f)) : 0.0f;
    float td = 0.001f * fm_exp2f((float)dc * (13.2877124f / 127.0f)), span = ta + td;
    float base = (float)sc / 127.0f, depth = (dn ? -1.0f : 1.0f) * (float)dp / 127.0f;
    int32_t x0 = 12, y0, w = 216, hh;
    char tb[BPE_STR_MAX + 1];
    pen_t pa = {0};
    if (!begin_main(h))
        return;
    bpe_cat(tb, !dp ? S_THE_SCAN_HOLDS : dn ? S_THE_SCAN_FALLS_AND_COMES_BACK : S_THE_SCAN_RISES_AND_COMES_BACK);
    y0 = title_sub(tb,
                   dp ? S_EACH_NOTE_THE_ATTACK_THEN_THE_DECAY : S_SCAN_ENV_AT_0_THE_SCAN_AS_THE_KNOB_SETS_IT, K_DIM);
    hh = MY(96) - y0;                                /* (the curve's band, under the title) */
    ui_r(x0, y0 + hh, w, HRC(1, 0, CK_LINE));
    ui_r(x0, y0 + hh - (int32_t)(base * (float)hh + 0.5f), w, HRC(1, 0, CK_FAINT));
    for (int32_t i = 0; i <= w; i++) {
        float t = span * (float)i / (float)w, e = t < ta ? t / ta : fm_expf(-6.9f * (t - ta) / td);
        pen_to(&pa, (float)(x0 + i), (float)(y0 + hh) - fm_clampf(base + (dp ? depth * e : 0.0f), 0.0f, 1.0f) * (float)hh,
               K_NOW);
    }
    cv_blit(0, MAIN_Y);
}
/* the Sub page: the engine's second page of knobs (TP_X1..X4), drawn as its first (MIDI's knobs 5..8: its eight bars;
 * felt's: its scope); frames' shows the scan envelope those bytes give a note */
static void draw_sub(void)
{
    if (proj.trk[sel_trk()].par[TP_ENGINE] == EG_FRAMES)
        draw_frames_env();
    else
        draw_engine();
}
/* a drum key's own envelope: its lag (flat), the attack's rise, the hold, the decay's fall (or, off, the level
 * held to the right edge: the sound's own length rules), the key's colour under it */
static void draw_key_env(void)
{
    int trk = sel_trk(), key = ui.in.dsound % DL_NSOUND;
    const uint8_t *p = par_now(trk) + TP_DRUM(key, 0);
    uint32_t h = hash_u(hash_u(2166136261u, 0xE8u), (uint32_t)trk | (uint32_t)key << 4 | (uint32_t)p[DP_ATTACK] << 8 |
                                          (uint32_t)p[DP_HOLD] << 16 | (uint32_t)p[DP_DECAY] << 24);
    float x0 = 16.0f, w = 208.0f, hh = 84.0f, base = 16.0f + hh, x = x0, px[48], py[48];
    int n = 0, open = p[DP_DECAY] >= 127;
    pen_t pn = {0};
    char t[48];
    h = hash_u(h, p[DP_LAG] | (uint32_t)p[DP_MODEL] << 8);
    if (!begin_main(h))
        return;
    ui_r(16, 16 + 84, 208, HRC(1, 0, CK_LINE));
    px[n] = x, py[n++] = base;
    x += (float)p[DP_LAG] * 20.0f / 127.0f;          /* the lag */
    px[n] = x, py[n++] = base;
    {
        float a = p[DP_ATTACK] ? 2.0f + (float)p[DP_ATTACK] * 42.0f / 127.0f : 0.0f;
        for (int i = 1; i <= 8; i++)
            px[n] = x + a * (float)i / 8.0f, py[n++] = base - hh * (float)i / 8.0f;
        x += a;
    }
    x += (float)p[DP_HOLD] * 36.0f / 127.0f;         /* the hold */
    px[n] = x, py[n++] = base - hh;
    if (open) {
        const float d = x0 + w - x;                  /* (none of its own: the drum's, fading as it does) */
        for (int i = 1; i <= 24; i++) {
            float u = (float)i / 24.0f;
            px[n] = x + d * u, py[n++] = base - hh * ease_exp(u);
        }
    } else {
        float d = 6.0f + (float)p[DP_DECAY] * 98.0f / 127.0f;
        for (int i = 1; i <= 24; i++) {
            float u = (float)i / 24.0f;
            px[n] = x + d * u, py[n++] = base - hh * ease_exp(u);
        }
    }
    for (int i = 1; i < n; i++)                      /* under the curve, the track's colour thinned */
        for (int32_t xi = f_floor(px[i - 1] + 0.5f); xi < f_floor(px[i] + 0.5f); xi++) {
            float u = px[i] > px[i - 1] ? (xi - px[i - 1]) / (px[i] - px[i - 1]) : 0.0f;
            int32_t yt = f_floor(py[i - 1] + (py[i] - py[i - 1]) * u + 1.5f);
            if (yt < (int32_t)base)
                ui_r(xi, yt, 1, HRC((int32_t)base - yt, 0, CK_TINT));
        }
    for (int i = 0; i < n; i++)
        pen_to(&pn, px[i], py[i], K_NOW);
    bpe_cat(s_cat(t, DL_SOUND_NAME[key]), open ? S_AMP_ENV_ITS_OWN_LENGTH : S_AMP_ENVELOPE);
    text_fit(16, LY(16 + 84 + 3, MAIN_H - 15), F_CAP, t, 208, K_DIM);
    cv_blit(0, MAIN_Y);
}
/* a drum's filter envelope goes somewhere: its own, or the amp envelope's it follows (off: the drum's own length, flat) */
static int fenv_moves(const uint8_t *par, int key)
{
    const uint8_t *q = par + TP_DFE(key, 0), *p = par + TP_DRUM(key, 0);
    return q[DFE_A] || q[DFE_D] < 127 || p[DP_ATTACK] || p[DP_DECAY] < 127;
}
/* the Filter env page on a kit: where the key's envelope takes its cutoff, up or down from the middle line, over time */
static void draw_key_fenv(void)
{
    int trk = sel_trk(), key = ui.in.dsound % DL_NSOUND;
    const uint8_t *par = par_now(trk), *p = par + TP_DRUM(key, 0), *q = par + TP_DFE(key, 0);
    const int own = q[DFE_D] < 127, off = p[DP_FTYPE] % NDF == DF_OFF, amt = (int)p[DP_FENV] - 64, flat = !fenv_moves(par, key);
    uint32_t h = hash_u(hash_u(2166136261u, 0xEAu), (uint32_t)trk | (uint32_t)key << 4 | (uint32_t)q[DFE_A] << 8 |
                                          (uint32_t)q[DFE_D] << 16 | (uint32_t)p[DP_FENV] << 24);
    float x0 = 16.0f, w = 208.0f, mid = 58.0f, hh = 40.0f * (float)amt / 64.0f, x = x0, px[48], py[48], a, hd, d;
    int n = 0;
    char t[56];
    h = hash_u(h, (uint32_t)p[DP_ATTACK] | (uint32_t)p[DP_HOLD] << 8 | (uint32_t)p[DP_DECAY] << 16 | (uint32_t)off << 24);
    if (!begin_main(h))
        return;
    ui_r(16, (int32_t)mid, 208, HRC(1, 0, CK_LINE));
    a = (float)(q[DFE_A] ? q[DFE_A] : own ? 0 : p[DP_ATTACK]);
    a = a > 0.0f ? 2.0f + a * 60.0f / 127.0f : 0.0f;
    hd = own ? 0.0f : (float)p[DP_HOLD] * 36.0f / 127.0f;
    d = flat || (!own && p[DP_DECAY] >= 127) ? 0.0f : 6.0f + (float)(own ? q[DFE_D] : p[DP_DECAY]) * 98.0f / 127.0f;
    px[n] = x, py[n++] = mid;
    for (int i = 1; i <= 8; i++)
        px[n] = x + a * (float)i / 8.0f, py[n++] = mid - hh * (float)i / 8.0f;
    x += a + hd;
    px[n] = x, py[n++] = mid - hh;
    for (int i = 1; d > 0.0f && i <= 24; i++) {
        float u = (float)i / 24.0f;
        px[n] = x + d * u, py[n++] = mid - hh * ease_exp(u);
    }
    px[n] = x0 + w, py[n] = py[n - 1], n++;
    if (amt && !off) {
        pen_t pn = {0};
        for (int i = 1; i < n; i++)                  /* under the curve, the track's colour thinned */
            for (int32_t xi = f_floor(px[i - 1] + 0.5f); xi < f_floor(px[i] + 0.5f); xi++) {
                float u = px[i] > px[i - 1] ? (xi - px[i - 1]) / (px[i] - px[i - 1]) : 0.0f;
                int32_t yt = f_floor(py[i - 1] + (py[i] - py[i - 1]) * u + 1.5f);
                if (yt < (int32_t)mid)
                    ui_r(xi, yt, 1, HRC((int32_t)mid - yt, 0, CK_TINT));
            }
        for (int i = 0; i < n; i++)
            pen_to(&pn, px[i], py[i], K_NOW);
    } else
        ui_r(16, (int32_t)mid, 208, HRC(2, 0, CK_DIM));
    bpe_cat(s_cat(t, DL_SOUND_NAME[key]), off ? S_NO_FILTER_CHOOSE_ONE_ON_FILTER : !amt ? S_TURN_ENV_UP_OR_DOWN_TO_SWEEP : flat ? S_TURN_DECAY_DOWN_TO_SWEEP : amt > 0 ? S_OPENS_THE_FILTER : S_CLOSES_THE_FILTER);
    text_fit(16, LY(16 + 84 + 3, MAIN_H - 15), F_CAP, t, 208, K_DIM);
    cv_blit(0, MAIN_Y);
}
/* a filter's response in dB at x px from its cutoff (an octave every 22 px): a resonant two-pole section,
 * squared for the 24 dB types; hp mirrors it, bp is its band-pass with the peak at unity */
static float filt_db(float dx, float q, int hp, int bp, int steep)
{
    float wn = fm_exp2f(dx / 22.0f), m2;
    if (hp)
        wn = 1.0f / wn;
    m2 = (1.0f - wn * wn) * (1.0f - wn * wn) + wn * wn / (q * q);   /* 1 / |H|^2 */
    if (bp)
        m2 = m2 * q * q / (wn * wn > 1e-6f ? wn * wn : 1e-6f);
    return -3.0103f * fm_log2f(m2 > 1e-6f ? m2 : 1e-6f) * (steep ? 2.0f : 1.0f);
}
/* the y of db on a filter picture: 0 dB sits 22 px under the top, -48 dB at the bottom; a peak eases into the top
 * rather than running into it (a resonant 24 dB filter reaches +30 dB: cut off flat, it would look square) */
static float filt_y(float db, int32_t y0, int32_t hh)
{
    float s = (float)(hh - 22) / 48.0f;
    if (db > 0.0f)
        return (float)y0 + 22.0f - 22.0f * (1.0f - fm_exp2f(-db * s * (1.0f / 22.0f) * 1.4427f));
    return (float)y0 + 22.0f - db * s;
}
/* a drum key's own filter: its response at the cutoff (bright), at where the envelope takes the cutoff
 * (faint), the cutoff's mark; off: a flat line */
static void draw_key_filter(void)
{
    int trk = sel_trk(), key = ui.in.dsound % DL_NSOUND;
    const uint8_t *p = par_now(trk) + TP_DRUM(key, 0), *fe = par_now(trk) + TP_DFE(key, 0);
    int ft = p[DP_FTYPE] % NDF;
    uint32_t h = hash_u(hash_u(2166136261u, 0xF2u), (uint32_t)trk | (uint32_t)key << 4 | (uint32_t)ft << 8 |
                                          (uint32_t)p[DP_CUT] << 12 | (uint32_t)p[DP_RES] << 20);
    int32_t x0 = 16, y0 = 12, w = 208, hh = 84, fc = x0 + 10 + p[DP_CUT] * (w - 20) / 127;
    char t[48];
    h = hash_u(h, p[DP_FENV] | (uint32_t)p[DP_DRIVE] << 8);
    h = hash_u(h, fe[DFE_A] | (uint32_t)fe[DFE_D] << 8 | (uint32_t)p[DP_ATTACK] << 16 | /* (what fenv_moves reads: */
                  (uint32_t)p[DP_DECAY] << 24);                                       /* the caption's word) */
    if (!begin_main(h))
        return;
    ui_r(x0, y0 + hh, w, HRC(1, 0, CK_LINE));
    if (ft == DF_OFF) {
        ui_r(x0, y0 + 22, w, HRC(2, 0, CK_DIM));
        bpe_cat(s_cat(t, DL_SOUND_NAME[key]), S_NO_FILTER_PRESS_PRESET_TO_ADD_ONE);
        text_fit(x0, y0 + hh + 3, LY(&FONT_XS, F_CAP), t, w, K_DIM);
        cv_blit(0, MAIN_Y);
        return;
    }
    {
        float q = 0.7f + (float)p[DP_RES] * 6.0f / 127.0f, ys[209], ye[209];
        float reach = ((float)p[DP_FENV] - 64.0f) * (6.0f / 64.0f) * 22.0f;   /* the envelope's reach, px */
        int hp = ft == DF_HP, bp = ft == DF_BP;
        pen_t pn = {0}, pe = {0};
        for (int32_t x = 0; x <= w; x++) {
            float y = filt_y(filt_db((float)(x0 + x - fc), q, hp, bp, 0), y0, hh);
            float z = filt_y(filt_db((float)(x0 + x - fc) - reach, q, hp, bp, 0), y0, hh);
            ys[x] = y < (float)y0 ? (float)y0 : y > (float)(y0 + hh) ? (float)(y0 + hh) : y;
            ye[x] = z < (float)y0 ? (float)y0 : z > (float)(y0 + hh) ? (float)(y0 + hh) : z;
        }
        for (int32_t x = 0; x < w; x++) {
            int32_t yt = f_floor(ys[x] + 1.5f);
            if (yt < y0 + hh)
                ui_r(x0 + x, yt, 1, HRC(y0 + hh - yt, 0, CK_TINT));
        }
        if (p[DP_FENV] != 64)
            for (int32_t x = 0; x <= w; x++)
                pen_to(&pe, (float)(x0 + x), ye[x], K_DIM);
        for (int32_t x = 0; x <= w; x++)
            pen_to(&pn, (float)(x0 + x), ys[x], K_NOW);
    }
    ui_r(fc, y0, 1, HRC(hh, 0, CK_FAINT));
    {
        char *e = s_cat(bpe_cat(s_cat(t, DL_SOUND_NAME[key]), S_LIT_4), tp_info_par(TP_DRUM(key, DP_FTYPE), proj.trk[trk].par)->names[ft]);
        if (p[DP_DRIVE])
            e = bpe_cat(e, S_DRIVEN);
        if (p[DP_FENV] != 64)
            bpe_cat(e, !fenv_moves(par_now(trk), key) ? S_ENV_SHIFTS_IT : p[DP_FENV] > 64 ? S_ITS_ENVELOPE_OPENS_IT : S_ITS_ENVELOPE_CLOSES_IT);
    }
    ui_tf(x0, y0 + hh + 3, t, FWCAP(FT_XS, w, CK_DIM, 0));
    cv_blit(0, MAIN_Y);
}
static void draw_env(int which)                      /* 0 the amp's, 1 the filter's, 2 + e mod envelope e */
{
    int trk = sel_trk(), filter = which == 1, b = which == 0 ? TP_A : filter ? TP_FA : TP_ME(which - 2, ME_A);
    const uint8_t *p = par_now(trk);
    char cap[40], num[12], unit[6];
    uint32_t h = hash_u(hash_u(2166136261u, 0xE7u), (uint32_t)trk | (uint32_t)which << 4 | (uint32_t)p[b] << 8 |
                                          (uint32_t)p[b + 1] << 16 | (uint32_t)p[b + 2] << 24);
    float x0 = 16.0f, y0 = 16.0f, w = 208.0f, hh = 84.0f, base = y0 + hh, x = x0, a, d, r, s;
    float px[64], py[64], dy;
    int n = 0, st;
    pen_t pn = {0};
    h = hash_u(h, p[b + 3]);
    if (which >= 2) {                                /* a mod envelope's: "to cutoff, +50 %, loop" */
        const int e = which - 2;
        h = hash_u(h, p[TP_ME(e, ME_TGT)] | (uint32_t)p[TP_ME(e, ME_AMT)] << 8 | (uint32_t)p[TP_ME(e, ME_LOOP)] << 16);
        tp_text_par(TP_ME(e, ME_TGT), p[TP_ME(e, ME_TGT)], p, num, unit);
        if (!p[TP_ME(e, ME_TGT)])
            bpe_cat(cap, S_NO_TARGET_SEL_PICKS_ONE);
        else {
            char *c = bpe_cat(s_cat(bpe_cat(cap, S_TO), num), S_LIT_2);
            tp_text_par(TP_ME(e, ME_AMT), p[TP_ME(e, ME_AMT)], p, num, unit);
            c = s_cat(s_cat(c, num), unit);
            if (p[TP_ME(e, ME_LOOP)])
                bpe_cat(c, S_LOOP_2);
        }
    } else
        bpe_cat(cap, filter ? S_FILTER_ENVELOPE : S_AMP_ENVELOPE_2);
#ifdef PLAT_HOST
    memset(env_cap, 0, sizeof env_cap);
    memcpy(env_cap, cap, strlen(cap) < sizeof env_cap ? strlen(cap) : sizeof env_cap - 1);
#endif
    st = mv.of == trk ? which >= 2 ? mv.mst[which - 2] : (filter ? mv.fst : mv.ast) : 0;   /* MOD VIEW: the newest
                                                      * note's stage and level, a dot (a mod envelope's: one that runs) */
    dy = base - hh * fm_clampf(which >= 2 ? mv.mlv[which - 2] : filter ? mv.flv : mv.alv, 0.0f, 1.0f);
    /* the shape as points: each stage a curve (attack easing in, decay and release falling exponentially) */
    {
        a = 4.0f + (p[b] > 127 ? 127 : p[b]) * 60.0f / 127.0f;       /* (the times past 127, ENV_HI: the picture */
        d = 4.0f + (p[b + 1] > 127 ? 127 : p[b + 1]) * 60.0f / 127.0f;   /* stops at 127's widths, which fit) */
        r = 4.0f + (p[b + 3] > 127 ? 127 : p[b + 3]) * 60.0f / 127.0f;
        s = p[b + 2] / 127.0f;
        px[n] = x, py[n++] = base;
        for (int i = 1; i <= 12; i++) {
            float t = i / 12.0f;
            px[n] = x + a * t, py[n++] = base - hh * (1.0f - (1.0f - t) * (1.0f - t));
        }
        x += a;
        for (int i = 1; i <= 16; i++) {
            float t = i / 16.0f;
            px[n] = x + d * t, py[n++] = base - hh * (s + (1.0f - s) * ease_exp(t));
        }
        x += d;
        x = x0 + w - r;                              /* the sustain, then the release */
        px[n] = x, py[n++] = base - hh * s;
        for (int i = 1; i <= 16; i++) {
            float t = i / 16.0f;
            px[n] = x + r * t, py[n++] = base - hh * s * ease_exp(t);
        }
    }
    mv_dot = -1;
    mv_sus = st == 3 ? (mv_sus ? mv_sus : plat_ms() | 1u) : 0;
    if (st) {                                        /* the dot where its stage's curve is at its level (sustain: the
                                                      * decay's end; a release from above the sustain: its start),
                                                      * between the curve's points, so it glides rather than steps */
        int i = st == 4 ? 30 : st == 1 ? 1 : 13, e = st == 4 ? 45 : st == 1 ? 12 : 28;
        float sg = st == 1 ? -1.0f : 1.0f, g;        /* (the attack rises: its y falls) */
        if (e > n - 1)                               /* (a shape shorter than the walk: no point past it) */
            e = n - 1;
        while (i < e && (py[i] - dy) * sg < 0.0f)
            i++;
        g = py[i] - py[i - 1];
        mv_dot = (int32_t)(px[i] - (px[i] - px[i - 1]) * (g != 0.0f ? fm_clampf((py[i] - dy) / g, 0.0f, 1.0f) : 0.0f) + 0.5f);
        if (st == 3)                                 /* sustain: along its line over 7 s, then it waits at the end */
            mv_dot = (int32_t)(px[28] + (px[29] - px[28]) * fm_minf((float)(int32_t)(plat_ms() - mv_sus) * (1.0f / 7000.0f), 1.0f) + 0.5f);
        dy = (float)(int32_t)(dy + 0.5f);
        h = hash_u(h, (uint32_t)st | (uint32_t)dy << 4 | (uint32_t)mv_dot << 16);
    }
    if (!begin_main(h))
        return;
    ui_r(16, 16 + 84, 208, HRC(1, 0, CK_LINE));
    for (int i = 1; i < n; i++)                      /* under the curve, the track's colour thinned */
        for (int32_t xi = f_floor(px[i - 1] + 0.5f); xi < f_floor(px[i] + 0.5f); xi++) {
            float t = px[i] > px[i - 1] ? (xi - px[i - 1]) / (px[i] - px[i - 1]) : 0.0f;
            int32_t yt = f_floor(py[i - 1] + (py[i] - py[i - 1]) * t + 1.5f);
            if (yt < (int32_t)base)
                ui_r(xi, yt, 1, HRC((int32_t)base - yt, 0, CK_TINT));
        }
    for (int i = 0; i < n; i++)
        pen_to(&pn, px[i], py[i], K_NOW);
    if (st)
        ui_r(mv_dot - 2, (int32_t)dy - 2, 5, HRC(5, 2, CK_NOW));   /* (a bead on the line, its colour) */
    ui_t(16, 16 + 84 + 3, cap, FSPEC(FT_XS, AL_L, CK_DIM));
    cv_blit(0, MAIN_Y);
}
static void draw_filter(void)
{
    int trk = sel_trk();
    const uint8_t *p = par_now(trk);
    int ft = p[TP_FTYPE] % NFT, cut = p[TP_CUT], res = p[TP_RES], dyn = ft == FT_DYNAMIC;
    uint32_t h = hash_u(hash_u(2166136261u, 0xF1u), (uint32_t)trk | (uint32_t)ft << 4 | (uint32_t)cut << 8 | (uint32_t)res << 16 |
                                          (uint32_t)p[TP_KTRK] << 24);
    int32_t x0 = 16, y0 = 12, w = 208, hh = 84, fc = x0 + 10 + cut * (w - 20) / 127, py = -1, fm = fc;
    mv_fc = -1;                                      /* (the host's check: a curve at mv.cut, only where one is
                                                      * drawn: the band, the kit's own and the filter off draw none) */
    if (is_drum(trk) && ui.page == P_FILTER) {       /* a kit's Filter page: the key's own */
        draw_key_filter();
        return;
    }
    if (!dyn && mv.of == trk)                        /* MOD VIEW: the curve at the cutoff as it sounds (the faint
                                                      * line: the live knob, without the modulation) */
        fm = x0 + 10 + f_floor(fm_clampf(mv.cut, 0.0f, 127.0f) * (float)(w - 20) * (1.0f / 127.0f));
    if (!dyn)
        mv_fc = is_drum(trk) ? -1 : fm;              /* (a kit's page here has no bus filter: a straight line, no
                                                      * curve — set before the redraw cache can return) */
    if (fm != fc)
        h = hash_u(h, (uint32_t)fm);
    if (!begin_main(h))
        return;
    ui_r(x0, y0 + hh, w, HRC(1, 0, CK_LINE));
    if (is_drum(trk) && !dyn) {                      /* the kit's bus filter, switched off */
        ui_r(x0, y0 + 22, w, HRC(2, 0, CK_DIM));
        ui_tb(x0, y0 + hh + 3, S_NO_KIT_FILTER_PRESS_PRESET_TO_ADD_ONE, FSPEC(FT_XS, AL_L, CK_DIM));
        cv_blit(0, MAIN_Y);
        return;
    }
    if (dyn) {                                       /* low cut .. hi cut: the band that passes */
        int32_t lo = x0 + p[TP_CUT] * (w - 20) / 127, hi = x0 + 20 + p[TP_KTRK] * (w - 20) / 127;
        ui_r(lo, y0 + 10, hi > lo ? hi - lo : 2, HRC(hh - 10, 4, CK_NOW_T));
        ui_r(lo, y0 + 10, 2, HRC(hh - 10, 0, CK_NOW));
        ui_r(hi, y0 + 10, 2, HRC(hh - 10, 0, CK_NOW));
        ui_tb(x0, y0 + hh + 3, S_KIT_FILTER_LOW_CUT_COMPRESSION_DRIVE_HI_CUT, FSPEC(FT_XS, AL_L, CK_DIM));
        cv_blit(0, MAIN_Y);
        return;
    }
    {
        /* the response: a resonant two-pole section (squared for the 24 dB types) on a log frequency axis, an
         * octave every 22 px, in dB, 0 dB 22 px under the top, -48 at the bottom */
        float q = 0.7f + (float)res * 6.0f / 127.0f, ys[209];
        int steep = ft == FT_LP24 || ft == FT_LADDER, hp = ft == FT_HP12, bp = ft == FT_BP12;   /* (lp+bp: lp12's
                                                      * curve, its 0.6 of band-pass not drawn) */
        pen_t pn = {0};
        (void)py;
        for (int32_t x = 0; x <= w; x++) {
            float y = filt_y(filt_db((float)(x0 + x - fm), q, hp, bp, steep), y0, hh);
            ys[x] = y < (float)y0 ? (float)y0 : y > (float)(y0 + hh) ? (float)(y0 + hh) : y;
        }
        for (int32_t x = 0; x < w; x++) {            /* under the curve, the track's colour thinned */
            int32_t yt = f_floor(ys[x] + 1.5f);
            if (yt < y0 + hh)
                ui_r(x0 + x, yt, 1, HRC(y0 + hh - yt, 0, CK_TINT));
        }
        for (int32_t x = 0; x <= w; x++)
            pen_to(&pn, (float)(x0 + x), ys[x], K_NOW);
    }
    ui_r(fc, y0, 1, HRC(hh, 0, CK_FAINT));
    ui_t(x0, y0 + hh + 3, tp_info_par(TP_FTYPE, p)->names[ft], FSPEC(FT_XS, AL_L, CK_DIM));
    if (p[TP_KTRK])
        ui_tb(x0 + w, y0 + hh + 3, S_KEY_TRACKING_ON, FSPEC(FT_XS, AL_R, CK_DIM));
    cv_blit(0, MAIN_Y);
}
