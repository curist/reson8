/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_mod.c: the MOD page. A part of pages.c, which says the order. */

/* the MOD page: the lane picked as it plays over the pattern's steps (a glide's line, a step's stairs; its values dots,
 * the held step outlined, the keys' 16 steps shaded, the playhead), its name and kind above, the pattern below */
static void mod_curve(const lane_t *L, const uint8_t *val, int len, int v0, int16_t *out)   /* each step's value as it plays (-1 none) */
{
    int last = -1, lv = v0;
    for (int s = 0, q; s < len; s++) {
        if (val[s] != LOCK_NONE) {
            out[s] = (int16_t)(lv = val[s]);
            last = s;
            continue;
        }
        for (q = s + 1; q < len && val[q] == LOCK_NONE; q++)
            ;
        if (!lane_glide(L) || q >= len)              /* a step lane, or past the last value: held (none before) */
            out[s] = (int16_t)(last >= 0 ? lv : -1);
        else if (last < 0)                           /* moving to the first value, from where the target is */
            out[s] = (int16_t)(v0 + (int)((float)(val[q] - v0) * lane_curve(lane_shape(L), (float)s / (float)q)));
        else
            out[s] = (int16_t)(lv + (int)((float)(val[q] - lv) * lane_curve(lane_shape(L), (float)(s - last) /
                                                                                   (float)(q - last))));
    }
}
/* a moving lane's value at p (steps, a step's centre at its index: between them, in its shape; mod_curve's) */
static float mod_curve_at(const lane_t *L, const uint8_t *val, int len, int v0, float p)
{
    int a, q, la;
    float va;
    if (p < 0.0f)
        p = 0.0f;
    a = (int)p;
    for (la = a; la >= 0 && val[la] == LOCK_NONE; la--)
        ;
    for (q = a + 1; q < len && val[q] == LOCK_NONE; q++)
        ;
    va = la >= 0 ? (float)val[la] : (float)v0;
    if (q >= len)                                    /* (past the last value: held) */
        return va;
    if (la < 0)
        la = 0;
    return va + ((float)val[q] - va) * lane_curve(lane_shape(L), (p - (float)la) / (float)(q - la));
}
/* the pattern's length in bars ("32 bars", "1 bar"), else beats ("3 beats"), else sixteenths */
static void mod_len_text(int six, char *t)
{
    const char *u = six % 16 ? six % 4 ? " sixteenth" : " beat" : " bar";
    const int n = six % 16 ? six % 4 ? six : six / 4 : six / 16;
    s_cat(s_cat(num_s((uint32_t)n, t), u), n == 1 ? "" : "s");
}
/* the grid under a lane: lines at the bars (a bar a step or longer: every 4 bars), ticks at the beats (at the bars),
 * each at the step nearest; ticks only where they are 2 steps apart or more (a bar a step: every step) */
static void mod_grid(int len, int six, int32_t gx, int32_t gw, int32_t gy, int32_t gh)
{
    const int big = six >= 8;                        /* (a step half a bar or more: ticks the bars, lines every 4) */
    const int lu = big ? 64 : 16, tu = big ? 16 : 4;  /* sixteenths a line, a tick */
    for (int u = 1; u * tu < len * six; u++) {
        const int st = (u * tu + six / 2) / six, line = !(u * tu % lu);
        const int32_t x = gx + gw * st / len;
        if (st <= 0 || st >= len)
            continue;
        if (line)
            ui_r(x, gy - 3, 1, HRC(gh + 6, 0, CK_FAINT));
        else if (big || tu >= 2 * six)               /* (a beat's tick 2 steps apart at least; a bar's each) */
            ui_r(x, gy + gh + 1, 1, HRC(3, 0, CK_DIM));
    }
}
static __attribute__((noinline)) void draw_mod(void)   /* (noinline, ours: inlined into draw_page it moved a switch
                                                      * table stack_check could not bound) */
{
    uint8_t ix[NMODL];
    const int pt = mod_pat_now(), n = mod_lanes_now(ix), l = mod_lane_now();
    const modpat_t *mp = &pats.mod[pt];
    const int len = md_len(mp) > MOD_STEPS ? MOD_STEPS : md_len(mp),
              pos = playing() && drawn.mod_pat == pt ? drawn.mod_pos : -1;   /* (S27: the frame's copy) */
    const int six = mod_scale_six(mp->scale);
    const lane_t *L = l >= 0 ? &pats.lane[l] : 0;
    const int tg = L ? lane_mod_tgt(L) : 0, v0 = L ? mod_val(tg, L->param) : 0;
    const int32_t gx = 8, gw = 224, gy = LY(20, 18), fy = MAIN_H - F_CAP->h - 1, gh = fy - gy - 7;
    uint32_t h = hash_u(hash_u(2166136261u, 0x4Du), (uint32_t)pt | (uint32_t)(l + 1) << 4 | (uint32_t)len << 12 |
                                          (uint32_t)(pos + 1) << 20 | (uint32_t)ui.in.bar << 28);
    int16_t cv[MOD_STEPS];
    uint8_t mv[MOD_STEPS];                           /* (the lane's values, its pages' lanes together) */
    char t[40];
    for (int i = 0; i < MOD_STEPS; i++)
        mv[i] = L ? (uint8_t)mval(l, i) : LOCK_NONE;
    h = hash_u(h, (uint32_t)ui.in.held | (uint32_t)n << 16 | (uint32_t)v0 << 20 | (uint32_t)mp->scale << 28);
    h = hash_u(h, (uint32_t)ui.mod_tap | (uint32_t)ui.mod_tap_l << 16);
    h = hash_u(h, (uint32_t)pats.scene_mod[cur_scene()] | (uint32_t)(L ? L->pat : 0) << 8 | (uint32_t)ui.mod_learn << 16 |
                      (uint32_t)ui.mod_lane << 24);
    for (int i = 0; L && i < MOD_STEPS; i += 4)
        h = hash_u(h, (uint32_t)mv[i] | (uint32_t)mv[i + 1] << 8 | (uint32_t)mv[i + 2] << 16 | (uint32_t)mv[i + 3] << 24);
    if (!begin_main(h))
        return;
    if (mod_none()) {                                /* the scene plays none: what to do */
        text_c_b(120, LY(34, 16), LY(&FONT_B, &LFONT_S), LARGE ? S_NO_MOD_PATTERN_HERE : S_NO_MOD_PATTERN_IN_THIS_SCENE, K_TEXT);
        text_c_b(120, LY(58, 44), LY(&FONT_S, F_CAP), S_TURN_KNOB_1_TO_CHOOSE_ONE, K_DIM);
        text_c_b(120, LY(74, 60), LY(&FONT_S, F_CAP), S_FOR_THIS_SCENE, K_DIM);
        cv_blit(0, MAIN_Y);
        return;
    }
    if (!L) {
        num_s((uint32_t)pt + 1u, bpe_cat(t, S_NO_LANES_ON_P));
        ui_t(120, LY(34, 16), t, FSPEC(FT_B, AL_C, CK_TEXT));
        text_c_b(120, LY(58, 44), LY(&FONT_S, F_CAP), ui.mod_learn ? S_TURN_THE_KNOB_YOU_WANT_TO_MOVE : S_PRESS_SEL_TO_ADD_ONE_2, K_DIM);
        if (!ui.mod_learn)
            text_c_b(120, LY(74, 60), LY(&FONT_S, F_CAP), S_OR_LEARN_ONE_FROM_A_KNOB, K_DIM);
        cv_blit(0, MAIN_Y);
        return;
    }
    const uint16_t ink = tg < NTRK ? trk_ink(tg) : theme->aux;   /* (a track's color; the master's, FX I's and II's: the project's) */
    {                                                /* its name, which lane of how many; glide or step, the length */
        char *e;
        mod_tgt_name(tg, L->param, t);
        cv_text(gx, 0, LY(&FONT_S, &LFONT_S), t, ink);
        e = num_s((uint32_t)ui.mod_lane % NMODL + 1u, t);
        e = bpe_cat(s_cat(bpe_cat(num_s((uint32_t)n, s_cat(e, "/")), S_LIT), LANE_SHAPE_NAME[lane_shape(L)]), S_LIT_2);
        mod_len_text(len * six, e);
        text_r(gx + gw, LY(2, 0), F_CAP, t, K_DIM);
    }
    mod_grid(len, six, gx, gw, gy, gh);
    if (len > 16) {                                  /* the keys' 16 steps: a bar under the curve */
        int b0 = ui.in.bar * 16 < len ? ui.in.bar * 16 : 0, b1 = b0 + 16 < len ? b0 + 16 : len;
        ui_r(gx + gw * b0 / len, gy + gh + 5, gw * b1 / len - gw * b0 / len, HRC(2, 0, CK_DIM));
    }
    mod_curve(L, mv, len, v0, cv);
    {
        const int lo = mod_lo(tg, L->param), hi = mod_hi(tg, L->param), span = hi > lo ? hi - lo : 1;
        float px = -1.0f, py = 0.0f;
        for (int s = 0; s < len; s++) {
            const float x = (float)gx + ((float)s + 0.5f) * (float)gw / (float)len;
            const float y = (float)(gy + gh) - (float)(clampi(cv[s], lo, hi) - lo) * (float)gh / (float)span;
            if (cv[s] < 0) {
                px = -1.0f;
                continue;
            }
            if (px >= 0.0f) {
                if (lane_glide(L)) {                 /* its shape: a point every 2 pixels */
                    float qx = px, qy = py;
                    for (float sx = px + 2.0f; qx < x; sx += 2.0f) {
                        const float ex = sx < x ? sx : x, p = (ex - (float)gx) * (float)len / (float)gw - 0.5f;
                        const float ey = ex < x ? (float)(gy + gh) - (fm_clampf(mod_curve_at(L, mv, len, v0, p), (float)lo,
                                                                                (float)hi) - (float)lo) * (float)gh /
                                                                       (float)span
                                                : y;
                        cv_linef(qx, qy, ex, ey, ink, 1.6f);
                        qx = ex;
                        qy = ey;
                    }
                } else {                             /* stairs: along, then up or down at the step */
                    cv_linef(px, py, x - (float)gw / (float)len * 0.5f, py, ink, 1.6f);
                    cv_linef(x - (float)gw / (float)len * 0.5f, py, x - (float)gw / (float)len * 0.5f, y, ink, 1.6f);
                    cv_linef(x - (float)gw / (float)len * 0.5f, y, x, y, ink, 1.6f);
                }
            }
            px = x;
            py = y;
            if (s == len - 1)
                cv_linef(x, y, (float)(gx + gw), y, ink, 1.6f);
        }
        for (int s = 0; s < len; s++) {              /* the values: dots; the held step outlined */
            const int32_t x0 = gx + gw * s / len, x1 = gx + gw * (s + 1) / len;
            if (s / 16 == ui.in.bar && (ui.in.held ? ui.in.held >> (s % 16) & 1u : s == mod_tap_step(l)))
                ui_fr(x0, gy - 3, x1 - x0 > 3 ? x1 - x0 : 3, HFR(gh + 6, 1, CK_TEXT, CK_BG));
            if (mv[s] != LOCK_NONE)
                cv_dotf((float)gx + ((float)s + 0.5f) * (float)gw / (float)len,
                        (float)(gy + gh) - (float)(clampi(mv[s], lo, hi) - lo) * (float)gh / (float)span,
                        len > 32 ? 1.6f : 2.4f, K_TEXT);
        }
    }
    if (pos >= 0 && pos < len)                       /* the playhead */
        ui_r(gx + gw * pos / len + gw / len / 2, gy - 3, 2, HRC(gh + 6, 0, CK_TEXT));
    {                                                /* the pattern: its steps, a step's sixteenths; its bars */
        char *e = num_s((uint32_t)len, t);
        e = bpe_cat(e, len == 1 ? S_STEP_6 : S_STEPS_2);
        if (mp->scale == TS_1 || mp->scale == TS_2 || mp->scale == TS_4 || mp->scale == TS_16)   /* "a beat each" */
            bpe_cat(e, mp->scale == TS_1 ? S_A_SIXTEENTH_EACH : mp->scale == TS_2 ? S_AN_EIGHTH_EACH : mp->scale == TS_4 ? S_A_BEAT_EACH : S_A_BAR_EACH);
        else
            bpe_cat(s_cat(e, TS_NAME[mp->scale % NTS]), S_SIXTEENTHS_EACH);
        cv_text(gx, fy, F_CAP, t, K_DIM);
        for (int b = ui.in.bar / NBAR * NBAR; b < (len + 15) / 16 && b < ui.in.bar / NBAR * NBAR + NBAR; b++)   /* (the four of its group) */
            cv_round(gx + gw - 4 * 12 + b % NBAR * 12, fy + 3, 9, 7, 2,
                     b == ui.in.bar ? K_TEXT : pos >= 0 && pos / 16 == b ? K_NOW : K_LINE);
    }
    cv_blit(0, MAIN_Y);
}
/* the Euclid page: how many hits over how many steps, what it does, and the steps of one round, its hits lit */
static __attribute__((noinline)) void draw_euclid(int trk)
{
    if (pat_none(trk)) {                         /* (ours) "-": the track stopped in this scene, as Steps says */
        const uint32_t h = hash_u(hash_u(2166136261u, 0x58u), (uint32_t)trk | (uint32_t)cur_scene() << 4);
        char t[64];
        if (!begin_main(h))
            return;
        ui_tb(12, LY(40, 6), S_NO_PATTERN_2, FSPEC(FT_L, AL_L, CK_TEXT));
        t[0] = 0;
        bpe_cat(s_cat(t, TRACK_NAME[trk]), S_IS_STOPPED_IN_THIS_SCENE_TURN_PRESET_TO_CHOOSE);
        wrap(12, LY(80, 40), 216, LARGE ? &LFONT_S : &FONT_XS, t, K_DIM);
        cv_blit(0, MAIN_Y);
        return;
    }
    const int n = is_seqt(trk) && !is_aux(trk) ? eu_len(trk) : 0, k0 = n ? eu_get(trk, EU_PULSES) : 0, k = k0 < n ? k0 : n;
    const int r = n ? eu_get(trk, EU_ROT) % n : 0, cs = LARGE ? 9 : 12, rows = (n + 15) / 16 > 4 ? 4 : (n + 15) / 16;
    const uint32_t h = hash_u(hash_u(hash_u(hash_u(2166136261u, 0x45u),
                                             (uint32_t)trk | (uint32_t)ui.in.dsound << 8 | (uint32_t)n << 16),
                                      (uint32_t)k | (uint32_t)r << 8), (uint32_t)cur_pat(trk));
    char t[48];
    if (!begin_main(h))
        return;
    if (!n) {
        bpe_cat(t, S_EUCLID_WORKS_ON_T1_TO_T8);
        wrap(12, LY(20, 10), 216, LARGE ? &LFONT_S : &FONT_XS, t, K_DIM);
        cv_blit(0, MAIN_Y);
        return;
    }
    t[0] = 0;
    if (k)
        s_cat(num_s((uint32_t)n, bpe_cat(num_s((uint32_t)k, t), S_OF)), "");
    else
        bpe_cat(t, S_OFF_3);
    ui_t(12, LY(8, 2), t, FSPEC(FT_L, AL_L, CK_TEXT));
    if (!LARGE) {
        t[0] = 0;
        if (k)
            bpe_cat(t, S_SPREADS_PULSES_ACROSS_YOUR_PATTERN);
        else
            bpe_cat(t, S_TURN_PULSES_TO_ADD_HITS);
        wrap(12, 40, 216, &FONT_XS, t, K_DIM);
    }
    for (int i = 0; i < rows * 16 && i < n; i++)
        cv_round(12 + (i % 16) * (cs + 2), LY(64, 38) + (i / 16) * (cs + 2), cs, cs, LARGE ? 2 : 3,
                 eu_hit(k, n, r, i) ? K_TEXT : K_PANEL);
    cv_blit(0, MAIN_Y);
}
