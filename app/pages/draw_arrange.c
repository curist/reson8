/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_arrange.c: Arrange and Song. A part of pages.c, which says the order. */

/* ------------------------------------------------------- the pages --- */
#ifdef PLAT_HOST
static uint32_t main_draws;                          /* (the tests' count: how often a page cleared the main band) */
static uint32_t cell_draws;                          /* (and how many cells the playhead's own path drew: celldraws) */
#endif
static uint32_t cell_frame = 0xFFFFFFFFu;            /* the frame the playhead's cells were last drawn alone in */
/* A page's canvas: 120 rows, three passes of it (gfx_bands: 40 rows each), the rows left under it cleared. A page that
 * draws in those too has the band whole, begin_main_full: a fourth pass for four rows, so none that moves as a song plays */
#define MAIN_3 LY(120, MAIN_H)
static void main_canvas(int32_t rows)
{
    if (rows < MAIN_H && !bd_k)
        lcd_fill(0, (uint32_t)(MAIN_Y + rows), 240, (uint32_t)(MAIN_H - rows), K_BG);
    cv_begin(240, (uint32_t)rows, K_BG);
}
static int begin_main_rows(uint32_t h, int32_t rows)
{
    if (h == ui.sig[1])
        return 0;
    ui.sig[1] = h;
#ifdef PLAT_HOST
    main_draws++;
#endif
    main_canvas(rows);
    return 1;
}
static int begin_main(uint32_t h) { return begin_main_rows(h, MAIN_3); }
static int begin_main_full(uint32_t h) { return begin_main_rows(h, MAIN_H); }
/* a pattern's settings and its steps: the steps are on the pool's pages, not in the tpat_t (pattern.h), so each page it
 * has is hashed too -- else a change to a page's notes that no key press went with (an undo, a redo, MIDI's or a
 * restore's write) left Steps as it was (tests/scenarios/undo_redraw.xy) */
static uint32_t hash_pat(uint32_t h, const tpat_t *p)
{
    const uint32_t *w = (const uint32_t *)(const void *)p;
    _Static_assert(sizeof(tpat_t) % 4u == 0 && sizeof(page_t) % 4u == 0, "hashed as words");
    for (uint32_t i = 0; i < sizeof *p / 4u; i++)
        h = hash_u(h, w[i]);
    for (int q = 0; q < NQUART; q++)
        if (pat_has(p, q * PAGE_STEPS)) {
            w = (const uint32_t *)(const void *)pst(p, q * PAGE_STEPS);
            for (uint32_t i = 0; i < sizeof(page_t) / 4u; i++)
                h = hash_u(h, w[i]);
        }
    return h;
}

/* Arrange: eleven rows (the tracks), each its pattern and a playhead, mutes dimmed; the scene big at the right */
#define AR_MH 7                                      /* Arrange's track meters: pixels tall */
/* Each pattern gets the full line: the track's tint when it has steps (a muted track: grey), a dim rail when it is
 * assigned but empty. A cropped loop is taller and brighter; its first and last steps put the playhead at the ends. */
static void arrange_bar(int tr, int x, int y, int bw, int len, int pos, int muted, int has)
{
    int from = 0, to = len, left = 0, right = bw;
    cv_rect(x, y, bw, 2, !has ? K_PANEL : muted ? K_FAINT : ink_mix(trk_ink(tr), theme->mid));
    if (tr < NSEQT)
        pat_loop(tpat(tr), &from, &to);
    if (from || to < len) {
        left = clampi(bw * from / len, 0, bw - 3);
        right = clampi((bw * to + len - 1) / len, left + 3, bw);
        cv_rect(x + left, y - 1, right - left, 4,
                !has ? K_PANEL : muted ? K_DIM : trk_ink(tr));
    }
    if (playing() && !muted && pos >= 0) {
        int offset = len > 1 ? (bw - 3) * (pos % len) / (len - 1) : 0;
        cv_round(x + clampi(offset, left, right - 3), y - 2, 3, 6, 1, trk_ink(tr));
    }
}
/* Arrange in large type: the ten sequenced tracks in two rows of five cells, each its number on its ink (faint:
 * muted), its pattern, "mute" or the sounds the scene mutes, its meter at the right, and at the foot its pattern's
 * bar (the loop bright, the place playing) */
static void arrange_large(const int *mh, const int *amh, uint32_t occ)
{
    for (int tr = 0; tr < NSEQT; tr++) {
        int32_t cw = 44, ch = 38, x = 2 + (tr % 5) * (cw + 4), y = 2 + (tr / 5) * (ch + 4);
        int muted = seq.mute >> tr & 1u, pt = seq.ppat[tr] % NPATT;
        int m = tr < NTRK ? mh[tr] : amh[tr - NTRK];
        uint16_t ink = muted ? K_DIM : trk_ink(tr);
        char nm[8], t[12];
        const felucca_font_t *pf;
        ui_r(x, y, cw, HRC(ch, 4, CK_PANEL));
        if (tr == sel_trk())
            ui_fr(x, y, cw, HFR(ch, 4, CK_TEXT, CK_PANEL));
        nm[0] = 0;
        if (tr < NTRK)
            num_s((uint32_t)tr + 1u, nm);
        else
            s_cat(nm, tr == AUX_BRAIN ? S_CO : S_TH);
        cv_round(x + 3, y + 3, 20, 17, 4, ink);
        ui_t(x + 13, cap_y(y + 3, 17, &LFONT_S), nm, FSPEC(FT_LS, AL_C, CK_BG));
        num_s((uint32_t)pt + 1u, s_cat(t, S_P_2));
        pf = text_w(&FONT_XS, t) <= cw - 28 ? &FONT_XS : &LFONT_S;
        text_c(x + 33, cap_y(y + 3, 17, pf), pf, t, muted ? K_DIM : K_TEXT);
        if (muted)
            ui_t(x + 4, y + 20, S_MUTE, FSPEC(FT_LXS, AL_L, CK_DIM));
        else if (tr < NTRK && kit_slot(tr) >= 0 && seq.kmute[kit_slot(tr)]) {
            s_cat(num_s((uint32_t)__builtin_popcount(seq.kmute[kit_slot(tr)]), t), S_OFF_2);
            ui_t(x + 4, y + 20, t, FSPEC(FT_LXS, AL_L, CK_DIM));
        }
        if (m > 0)                                   /* its meter: a bar up the cell's right, under the pattern */
            cv_rect(x + cw - 6, y + 32 - 10 * m / AR_MH, 3, 10 * m / AR_MH, ink);
        if (!pat_none(tr))
            arrange_bar(tr, x + 4, y + ch - 5, cw - 8, tp_len(tpat(tr)), drawn.step[tr], muted, occ >> tr & 1u);
    }
}
/* Stored steps within PAT LEN, including all kit sounds. Skip unallocated pages and stop at the first hit. */
static int arrange_has_steps(const tpat_t *tp)
{
    int len = tp_len(tp);
    for (int first = 0; first < len; first += PAGE_STEPS) {
        const step_t *page = pst(tp, first);
        if (page == &STEP_NONE)
            continue;
        for (int i = 0; i < PAGE_STEPS && first + i < len; i++)
            if (!step_empty(&page[i]))
                return 1;
    }
    return 0;
}
/* each track's meter on Arrange and Band, 0 to AR_MH: what it plays now (Mix's fall; the header's range, -45 to -9 dB:
 * activity more than level); the page's hash h with them */
static uint32_t track_meters(int *mh, uint32_t h)
{
    static float a_db[NTRK];
    static uint32_t a_last;
    const uint32_t now = plat_ms(), dt = now - a_last;
    a_last = now;
    for (int t = 0; t < NTRK; t++) {
        const float db = lin_db((float)ui_peak[t] * (1.0f / 16383.5f));
        a_db[t] = dt > 250u ? db : fm_maxf(db, a_db[t] - (float)dt * 0.024f);
        mh[t] = (int)fm_clampf((a_db[t] + 45.0f) * (AR_MH / 36.0f) + 0.5f, 0.0f, (float)AR_MH);
        h = hash_u(h, (uint32_t)mh[t]);
    }
    return h;
}
static void track_meter(int t, int32_t foot, int m, int muted)   /* at the left of its number */
{
    if (m > 0)
        cv_rect(0, foot - m, 3, m, muted ? K_FAINT : trk_ink(t));
}
static void draw_arrange(void)
{
    enum { BAR_X = 50, BAR_W = 140 - BAR_X };       /* room for "mute" before the rule at 176 */
    int sc = cur_scene(), cue = seq.cue, left = seq_cue_left(&seq), mh[NTRK];
    uint32_t h = hash_u(hash_u(2166136261u, 0xA0u), (uint32_t)sc | (uint32_t)cue << 8 | (uint32_t)playing() << 16 |
                                          (uint32_t)sel_trk() << 20 | (uint32_t)seq.cue_end << 26 |
                                          (uint32_t)ui.scene_pg << 25);
    h = hash_u(h, (uint32_t)(left + 1) | (uint32_t)meter_of(pats.song.meter) << 16);
    for (int k = 0; k < NKITM; k++)
        h = hash_u(h, seq.kmute[k]);
    h = track_meters(mh, h);
    int amh[2];                                   /* COND and THROW make no sound: a step of theirs playing lights it */
    for (int a = 0; a < 2; a++) {
        const tpat_t *tp = tpat(NTRK + a);
        amh[a] = playing() && !step_empty(pst(tp, drawn.step[NTRK + a] % NSTEP)) ? AR_MH : 0;
        h = hash_u(h, (uint32_t)amh[a] << 4 | (uint32_t)a);
    }
    char t[16];
    uint32_t occ = 0;                              /* bit per track/cell: its pattern has stored steps */
    for (int tr = 0; tr < NSEQT; tr++) {
        const tpat_t *tp = tpat(tr);
        if (!pat_none(tr) && arrange_has_steps(tp))
            occ |= 1u << tr;
        h = hash_u(h, (uint32_t)seq.ppat[tr] | (uint32_t)drawn.step[tr] << 8 | (uint32_t)(seq.mute >> tr & 1u) << 16);
        h = hash_u(h, (uint32_t)tp->nst | (uint32_t)tp->lstart << 8 | (uint32_t)tp->lend << 16);
    }
    const int m = pats.scene_mod[sc] % (NPATT + 1);
    const int ml = m ? md_len(&pats.mod[m - 1]) : 0;
    h = hash_u(h, occ | (uint32_t)ml << 16);
    for (int i = 0; i < NSCENE; i++)
        h = hash_u(h, pats.scene[i].used);
    for (int tr = 0; tr < NTRK; tr++)                /* (ours) the scene's bytes: a "-" with ppat unchanged redraws */
        h = hash_u(h, pats.scene[sc].pat[tr]);
    h = hash_u(h, (uint32_t)pats.scene_mod[sc] | (uint32_t)drawn.mod_pos << 8 | (uint32_t)drawn.mod_pat << 16 |
                      (uint32_t)mod_sel() << 24 | (uint32_t)(seq.mute >> MOD_BIT & 1u) << 25);
    if (!begin_main(h))
        return;
    if (LARGE) {                                     /* large type: the tracks as cells (the scenes: the tag) */
        arrange_large(mh, amh, occ);
        cv_blit(0, MAIN_Y);
        return;
    }
    for (int tr = 0; tr < NTRK; tr++) {
        int32_t y = 2 + tr * 12;
        const int none = pat_none(tr);
        int muted = (seq.mute >> tr & 1u) || none, pt = seq.ppat[tr] % NPATT, len = tp_len(tpat(tr)), pos = drawn.step[tr];
        char nm[8];
        num_s((uint32_t)tr + 1u, s_cat(nm, S_T));
        const int sel = tr == sel_trk() && !mod_sel();   /* the track picked: its name and pattern on its color (#114) */
        const uint16_t tk = muted ? K_DIM : trk_ink(tr), tc = sel ? K_BG : tk;
        if (sel)
            cv_round(5, y - 1, 39, 11, 3, muted ? K_DIM : tk);
        text_c(13, y - 3, &FONT_XS, nm, tc);
        track_meter(tr, y + 5, mh[tr], muted);
        if (none)
            s_cat(t, S_LIT_10);
        else
            num_s((uint32_t)pt + 1u, s_cat(t, S_P_2));
        text_c(33, y - 3, &FONT_XS, t, tc);
        if (!none)
            arrange_bar(tr, BAR_X, y + 3, BAR_W, len, pos, muted, occ >> tr & 1u);
        if (muted && !none)                          /* ("-": not a mute, the track stopped) */
            ui_t(144, y - 5, S_MUTE, FSPEC(FT_XS, AL_L, CK_DIM));   /* (centred on its row's line) */
        else if (!none && kit_slot(tr) >= 0 && seq.kmute[kit_slot(tr)]) {   /* its sounds the scene mutes: how many */
            char ko[12];
            s_cat(num_s((uint32_t)__builtin_popcount(seq.kmute[kit_slot(tr)]), ko), S_OFF_2);
            ui_t(144, y - 5, ko, FSPEC(FT_XS, AL_L, CK_DIM));
        }
    }
    for (int i = 0; i < 3; i++) {                    /* COND, THROW and the MOD track, side by side under them */
        const int mod = i == 2, tr = NTRK + i, m = pats.scene_mod[sc] % (NPATT + 1);
        const int none = mod ? !m : pat_none(tr), muted = seq.mute >> (mod ? MOD_BIT : tr) & 1u;
        const int len = none ? 0 : mod ? md_len(&pats.mod[m - 1]) : tp_len(tpat(tr));
        const int sel = mod ? mod_sel() : tr == sel_trk() && !mod_sel();
        const int32_t x = 5 + i * 56, y = 103;
        const uint16_t tk = muted || none ? K_FAINT : theme->aux, tc = sel ? K_BG : muted || none ? K_DIM : tk;   /* lint_contrast: tk draws lines, tc the text */
        if (sel)
            cv_round(x, y - 1, 39, 11, 3, muted || none ? K_DIM : tk);
        text_c(x + 8, y - 3, &FONT_XS, mod ? S_MD : i ? S_TH : S_CO, tc);
        if (none)
            s_cat(t, S_LIT_10);
        else
            num_s((uint32_t)(mod ? m : seq.ppat[tr] % NPATT + 1), s_cat(t, S_P_2));
        text_c(x + 28, y - 3, &FONT_XS, t, tc);
        if (!mod && amh[i] > 0)
            cv_rect(x - 5, y + 5 - AR_MH, 3, AR_MH, tk);
        if (muted && !none)                          /* (no room for "mute": struck through) */
            cv_rect(x + 2, y + 4, 35, 1, sel ? K_BG : K_DIM);
        if (len > 0) {                               /* the pattern across the cell: its line occupied or dim, its loop bright, its step */
            int lf = 0, le = len, pos = mod ? drawn.mod_pos : drawn.step[tr];
            int has = mod || (occ >> tr & 1u);
            if (!mod)
                pat_loop(tpat(tr), &lf, &le);
            cv_rect(x, y + 13, 39, 2, !has ? K_PANEL : muted ? K_FAINT : ink_mix(tk, theme->mid));
            if (lf || le < len)                      /* (a cropped loop: brighter, and its shape kept even when empty) */
                cv_rect(x + 39 * lf / len, y + 13, 39 * le / len - 39 * lf / len, 2,
                        !has ? K_PANEL : muted ? K_DIM : tk);
            if (playing() && !muted && (!mod || drawn.mod_pat == m - 1))
                cv_round(x + 36 * (pos % len) / (len > 1 ? len - 1 : 1), y + 12, 3, 4, 1, tk);
        }
    }
    ui_r(176, 4, 1, HRC(112, 0, CK_LINE));
    ui_t(212, 8, cue == 0xFF || cue == sc ? S_SCENE_3 : scene_at_name(seq.cue_end + 1), FSPEC(FT_XS, AL_C, CK_DIM));
    num_s((uint32_t)sc + 1u, t);
    text_c(212, 24, &FONT_L, t, playing() ? K_NOW : K_TEXT);
    if (cue != 0xFF && cue != sc) {
        num_s((uint32_t)cue + 1u, t);
        ui_t(212, 62, t, FSPEC(FT_B, AL_C, CK_TEXT));
        if (left >= 0) {                         /* when it comes: the beats left, a bar counting down */
            int span = seq.cue_end == 1 ? (int)seq.bar_len : (int)seq_bar_six(&pats) * (seq.cue_end ? seq.cue_end : 1), beats = (left + 4) / 4;
            int32_t w = 48 * (left + 1) / (span > 0 ? span : 16);
            s_cat(num_s((uint32_t)beats, s_cat(t, S_IN_2)), beats == 1 ? S_BEAT : S_BEATS);
            ui_t(212, 74, t, FSPEC(FT_XS, AL_C, CK_DIM));
            ui_r(188, 87, 48, HRC(2, 0, CK_PANEL2));
            ui_r(188, 87, w < 48 ? w : 48, HRC(2, 0, CK_NOW));   /* (ours: left is the sequencer's latched bar, span the
                                                  * stored one's, a sixteenth apart after a change from 7/4 to 3/4) */
        }
    } else if (meter_of(pats.song.meter) != MET_44)   /* (its time signature, 4/4 not said) */
        ui_t(212, 62, METER_NAME[meter_of(pats.song.meter)], FSPEC(FT_XS, AL_C, CK_DIM));
    for (int i = 0; i < NSCENE; i++) {               /* the 32 scenes, the white keys' page marked at its left */
        int32_t x = 185 + (i % 8) * 7, y = 92 + (i / 8) * 7;
        cv_round(x, y, 5, 5, 1, pats.scene[i].used ? (i == sc ? K_NOW : K_DIM) : K_LINE);
        if (i == cue && cue != sc)
            ui_fr(x, y, 5, HFR(5, 1, CK_TEXT, CK_BG));
    }
    ui_r(181, 92 + ui.scene_pg * 14, 2, HRC(12, 0, CK_DIM));
    cv_blit(0, MAIN_Y);
}

static void draw_song(void)
{
    const song_t *sg = &pats.song;
    int cur = ui.name_slot <= sg->len ? ui.name_slot : sg->len, top = (cur / 16) * 16, pp = seq.song_pos;
    uint32_t h = hash_u(hash_u(2166136261u, 0x50u), (uint32_t)cur | (uint32_t)sg->len << 8 | (uint32_t)sg->loop << 16 |
                                          (uint32_t)(seq.song_on && playing() ? pp + 1 : 0) << 20);
    char t[24];
    int32_t fill = 0;                                /* the playing slot's way through, 0..48 px: its bars and the bar's sixteenths */
    if (seq.song_on && playing() && pp < sg->len) {
        int reps = sg->slot[pp].rep ? sg->slot[pp].rep : 1, left = seq.song_rep ? seq.song_rep : 1;
        const int32_t bar = (int32_t)seq_bar_six(&pats);
        int32_t six = (int32_t)(reps - (left > reps ? reps : left)) * bar + (int32_t)seq.bar16;
        fill = six * 48 / (reps * bar);
        if (fill > 48)                           /* (ours: bar16 counts the sequencer's latched bar, bar the stored
                                                  * one's, a sixteenth apart after a change to a shorter one) */
            fill = 48;
    }
    h = hash_u(h, (uint32_t)fill | (uint32_t)ui.scene_pg << 16 | (uint32_t)(seq.cl_on && playing()) << 24 |
                      (uint32_t)seq.cl_slot << 25);
    for (int i = top; i < top + 16 && i < sg->len; i++)
        h = hash_u(h, sg->slot[i].scene | (uint32_t)sg->slot[i].rep << 8 | (uint32_t)sg->slot[i].rise << 16 |
                          (uint32_t)slot_tail(&sg->slot[i]) << 18);
    if (!begin_main_full(h))
        return;
    if (!sg->len) {
        ui_t(120, LY(40, 18), S_NO_SCENES_IN_THE_SONG_YET, FSPEC(FT_B, AL_C, CK_TEXT));
        text_c(120, LY(62, 48), LY(&FONT_S, F_CAP), ui.scene_pg ? S_PRESS_A_WHITE_KEY_TO_ADD_SCENE_17_32 : S_PRESS_A_WHITE_KEY_TO_ADD_SCENE_1_16, K_DIM);
        cv_blit(0, MAIN_Y);
        return;
    }
    for (int i = top; i < top + 16 && i <= sg->len; i++) {
        int32_t x = (i - top) % 4 * 61, y = 6 + (i - top) / 4 * 27;
        int on = seq.song_on && playing() && i == pp;
        if (i == sg->len) {
            cv_frame(x, y, 56, 22, 5, i == cur ? K_SEL : K_LINE, K_BG);
            ui_t(x + 28, y + 3, sg->loop ? S_LOOP : S_END, FSPEC(FT_XS, AL_C, CK_DIM));
            continue;
        }
        cv_round(x, y, 56, 22, 5, on || i == cur ? (i == cur ? K_SEL : K_NOW) : K_PANEL);
        if (on || i == cur)                          /* (the frame: the playing one's ink, the picked one's) */
            ui_r(x + 2, y + 2, 52, HRC(18, 4, CK_PANEL));
        if (on) {                                    /* playing: a bar along its foot fills as it plays, to the step */
            ui_r(x + 6, y + 17, 44, HRC(3, 0, CK_PANEL2));
            if (fill > 0)
                ui_r(x + 6, y + 17, fill * 44 / 48, HRC(3, 0, CK_NOW));
        }
        num_s((uint32_t)sg->slot[i].scene + 1u, s_cat(t, S_S));
        ui_t(x + 6, y, t, FCAP(FT_B, AL_L, CK_TEXT, 22));
        if (sg->slot[i].rise)                        /* a riser at its end: a wedge at its right edge, inside */
            for (int c = 0; c < 5; c++)
                ui_r(x + 47 + c, y + 14 - c * 2, 1, HRC(c * 2 + 2, 0, CK_NOW));
        else if (slot_cut(&sg->slot[i]))             /* a cut there: two bars, a pause */
            for (int c = 0; c < 2; c++)
                ui_r(x + 47 + c * 3, y + 7, 2, HRC(8, 0, CK_NOW));
        num_s((uint32_t)sg->slot[i].rep, t);         /* its bars (the BARS knob names them) */
        ui_t(x + 44, y, t, FCAP(FT_XS, AL_R, on ? CK_TEXT : CK_DIM, 22));   /* (room at its right for the mark) */
    }
    if (seq.cl_on && playing() && seq.cl_slot < sg->len) {   /* a change looping (SEQ + PLAY): into which slot, under
                                                              * the slots shown (four rows: no room, the header said it) */
        int rows = ((sg->len - top < 16 ? sg->len - top : 15) / 4) + 1;
        int32_t y = (int32_t)MAIN_H - (int32_t)FONT_XS.h;
        if (y >= 6 + (rows - 1) * 27 + 22 + 2) {
            num_s((uint32_t)seq.cl_slot + 1u, s_cat(t, S_LOOPING_INTO_SLOT));
            ui_t(1, y, t, FSPEC(FT_XS, AL_L, CK_NOW));
        }
    }
    cv_blit(0, MAIN_Y);
}
