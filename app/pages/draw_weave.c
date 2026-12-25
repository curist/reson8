/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_weave.c: Weave. A part of pages.c, which says the order. */

static void draw_weave(void)
{
    int trk = sel_trk(), f = wv_from(trk), r = wv_rule(trk);
    uint32_t h = hash_u(hash_u(2166136261u, 0x57u), (uint32_t)trk | (uint32_t)f << 4 | (uint32_t)wv_pat(trk) << 8 |
                                          (uint32_t)r << 12 | (uint32_t)cur_pat(trk) << 16 |
                                          (uint32_t)((seq.wv_live | seq.wv_rec) >> trk & 1u) << 24 |
                                          (uint32_t)wv_cued(trk) << 25 | (uint32_t)ui.in.bar << 26);
    char t[56], an[12], bn[12], *e;
    h = hash_u(h, (uint32_t)pat_none(trk));         /* (ours: "-" names no pattern of the track's) */
    if (f)
        h = hash_pat(hash_pat(h, tpat(trk)), &pats.pat[f - 1][wv_pat(trk)]);
    if (!begin_main(h))
        return;
    if (!f) {
        bpe_cat(s_cat(bpe_cat(t, S_NOTHING_WOVEN_INTO), TRACK_NAME[trk]), S_YET);
        text_c(120, LY(40, 26), text_w(&FONT_B, t) <= 228 ? &FONT_B : &LFONT_B, t, K_TEXT);   /* ("COND ...": a size down;
                                                       * the keys' hints below, at the foot) */
        cv_blit(0, MAIN_Y);
        return;
    }
    if (pat_none(trk))                               /* (ours) "-": "T2 -", the track stopped in this scene */
        bpe_cat(s_cat(an, TRACK_NAME[trk]), S_LIT_20);
    else
        trk_pat(an, trk, cur_pat(trk));   /* "T2 P1", "T1 P3" */
    trk_pat(bn, f - 1, wv_pat(trk));
    s_cat(bpe_cat(s_cat(t, bn), S_WOVEN_INTO), an);   /* "T1 P3 woven into T2 P1": T2 changes, T1 plays as it was */
    if (!LARGE)                                      /* (large type: the header and the knobs say it) */
        ui_t(8, 2, t, FSPEC(FT_B, AL_L, CK_TEXT));
    e = s_cat(bpe_cat(t, S_BY), WEAVE_NAME[r]);
    e = bpe_cat(e, S_LIT_4);
    if (r == WV_BARS || r == WV_STEPS) {             /* in words, with their names */
        e = s_cat(bpe_cat(e, r == WV_BARS ? S_A_BAR_OF : S_A_STEP_OF), an);
        s_cat(bpe_cat(e, S_THEN), bn);
    } else
        bpe_cat(s_cat(bpe_cat(s_cat(e, r == WV_RHYTHM ? an : bn), S_S_RHYTHM), r == WV_RHYTHM ? bn : an), S_S_PITCH);
    text_fit(8, LY(26, 2), LY(&FONT_XS, F_CAP), t, 228, K_NOW);   /* (large type: an explanation's size) */
    {
        const tpat_t *a = tpat(trk), *b = &pats.pat[f - 1][wv_pat(trk)];
        uint16_t ca = trk_ink(trk), cb = f - 1 == trk || trk_ink(f - 1) == ca ? K_TEXT : trk_ink(f - 1);
        int ka = wv_kind(trk), kb = wv_kind(f - 1), la = tp_len(a) > tp_len(b) ? tp_len(a) : tp_len(b);
        int nb = (la + 15) / 16, bar = ui.in.bar < nb ? ui.in.bar : nb - 1;
        /* (large type: the rows 12 apart in the shorter band, the status line under them) */
        weave_row(LY(44, 20), an, K_DIM, a, a, b, ka, kb, r, ca, cb, bar);
        weave_row(LY(58, 33), bn, K_DIM, b, a, b, ka, kb, r, ca, cb, bar);
        ui_r(54, LY(73, 46), 175, HRC(1, 0, CK_LINE));
        weave_row(LY(77, 49), "plays", K_TEXT, 0, a, b, ka, kb, r, ca, cb, bar);
        if (nb > 1) {                                /* more than a bar: which one, OCT for the others */
            char bt[16];
            num_s((uint32_t)nb, bpe_cat(num_s((uint32_t)bar + 1u, bpe_cat(bt, S_BAR_3)), S_OF));
            cv_text(232 - text_w(F_CAP, bt), LY(98, 64), F_CAP, bt, K_DIM);
        }
    }
    if (pat_none(trk))                               /* (ours: nothing plays, woven or not) */
        bpe_cat(s_cat(t, TRACK_NAME[trk]), S_IS_STOPPED_IN_THIS_SCENE);
    else if (!wv_cued(trk))
        bpe_cat(s_cat(bpe_cat(t, S_ON_4), TRACK_NAME[trk]), S_PLAYS_WOVEN);
    else if ((seq.wv_live | seq.wv_rec) >> trk & 1u)
        bpe_cat(t, S_WEAVING_NOW);
    else
        num_s((uint32_t)trk + 1u, bpe_cat(t, S_PRESS_WEAVE_S_WHITE_KEY));   /* (short: "bar 2 of 4" beside it) */
    text_fit(8, LY(98, 64), F_CAP, t, LY(228, 160), !wv_cued(trk) || (seq.wv_live | seq.wv_rec) >> trk & 1u ? K_NOW : K_DIM);
    cv_blit(0, MAIN_Y);
}
/* FX on the conductor or WEAVE: they play the other tracks */
static void draw_nofx(void)
{
    char t[40];
    if (!begin_main(hash_u(hash_u(2166136261u, 0x7F1u), (uint32_t)sel_trk())))
        return;
    const int32_t up = LY(0, 27);
    ui_t(120, 30 - up / 2, (bpe_cat(s_cat(t, TRACK_NAME[sel_trk()]), S_TAKES_NO_EFFECTS), t), FSPEC(FT_B, AL_C, CK_TEXT));
    ui_tb(120, 56 - up / 2, S_SET_EFFECTS_ON_T1_TO_T8, FSPEC(FT_S, AL_C, CK_DIM));
    cv_blit(0, MAIN_Y);
}
/* the WEAVE track's page: the ten tracks it weaves (white keys 1-10), each with its weave, lit while it weaves */
static void draw_weave_play(void)
{
    uint32_t on = (uint32_t)(seq.wv_live | seq.wv_rec | seq.wv_always);
    uint32_t h = hash_u(hash_u(2166136261u, 0x5Au), on | (uint32_t)proj.trk[AUX_WEAVE].par[TP_E1] << 16);
    int any = 0;
    for (int t = 0; t < NSEQT; t++)
        h = hash_u(h, (uint32_t)wv_from(t) | (uint32_t)wv_pat(t) << 8 | (uint32_t)wv_rule(t) << 12);
    if (!begin_main(h))
        return;
    for (int t = 0; t < NSEQT; t++) {
        /* (large type: the cells 32 high, the name at 15 px and what it weaves with under it; the rule on ARP's Weave) */
        int32_t x = 6 + (t % 5) * 46, y = LY(2 + (t / 5) * 48, (t / 5) * 34);
        int f = wv_from(t), lit = on >> t & 1u;
        char wt[16];
        cv_round(x, y, 42, LY(46, 32), 5, lit ? K_NOW : f ? K_PANEL2 : K_PANEL);
        text_c(x + 21, LY(y + 3, y + 1), LARGE ? (t < NTRK ? &LFONT_S : &LFONT_XS) : t < NTRK ? &FONT_S : &FONT_XS,
               TRACK_NAME[t], lit ? K_BG : f ? K_TEXT : K_DIM);
        if (f) {                                 /* "+T1 P3" (its own: "+P3"), the rule */
            if (t == f - 1)
                num_s((uint32_t)wv_pat(t) + 1u, bpe_cat(wt, S_P_4));
            else
                trk_pat(bpe_cat(wt, S_LIT_5), f - 1, wv_pat(t));
            text_c(x + 21, LY(y + 18, y + 17), F_CAP, wt, lit ? K_BG : K_TEXT);
            if (!LARGE)
                text_c(x + 21, y + 29, &FONT_XS, WEAVE_NAME[wv_rule(t)], lit ? K_BG : K_TEXT);
            any = 1;
        } else
            text_c_b(x + 21, LY(y + 22, y + 16), F_CAP, S_LIT_10, lit ? K_BG : K_DIM);
    }
    cv_text_b(8, LY(99, 66), F_CAP, !any ? S_NO_WEAVES_YET_SET_ONE_UP_ON_A_TRACK_S_ARP : proj.trk[AUX_WEAVE].par[TP_E1] ? S_TAP_A_KEY_TO_WEAVE_AGAIN_TO_STOP : S_HOLD_A_KEY_TO_WEAVE_ITS_TRACK, K_DIM);
    cv_blit(0, MAIN_Y);
}
