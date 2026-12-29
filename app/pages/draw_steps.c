/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_steps.c: Steps and Weave's cells. A part of pages.c, which says the order. */

/* Steps: what a press writes and the bars' squares, then the bar's 16 cells */
#define ST_X 1
#define ST_CW 30
/* large type: the sound and the bars on the tag (tag_steps), the cells shorter and their rows closer (today's faces) */
#define ST_Y (LARGE ? 2 : 22)       /* (large type: 2 px under the header) */
#define ST_CH 48
#define ST_TW (ST_CW - 8)   /* a cell's line: at most this wide, clear of a held cell's two-pixel frame */
#define ST_MID ((ST_CW - 2) / 2)   /* a line's centre */
#define ST_NUM 0            /* the rows' text y in a cell (ink 3-11, 13-21, 23-31, 33-41; large type: no number, the
                             * lines at 15 px from 4 and 17, the marks from 31) */
#define ST_L1 (LARGE ? 11 : 10)
#define ST_L2 (LARGE ? 23 : 20)
#define ST_MK 30
#define ST_TICK (LARGE ? 29 : 26)  /* a kit's ticks' row */
/* a cell's line: 15 px in large type when it fits the cell (25 px: no number now), else today's */
static const felucca_font_t *st_font(const char *s) { return LARGE && text_w(&LFONT_S, s) <= 25 ? &LFONT_S : &FONT_XS; }
/* a cell's text: its notes or chord, the shown drum sound, a throw track's effect (draw_steps) */
static int step_on(const step_t *st, int trk)       /* the cell is "on" for the sound shown (drums) or any note */
{
    if (is_drum(trk))
        return kit_has(st, ui.in.dsound + 1);
    return !step_empty(st);
}
/* a chord from its notes (3 or more): its quality (CQ_*; 0 = none) and its root's pitch class. The root is the
 * lowest note when its intervals match, else the next pitch in order (C E G A is C6, A C E G Am7). A cell names it
 * in full when that fits ("C", "Am", "G7", "Dm7", "Bdim7"), else by the short form ("CM7", "C+", "Co", "Ds2"):
 * draw_steps; the chord editor and the strum player name it in full (chord_name) */
static const char CH_SUF[CQ_N - 1][6] = {"", "m", "7", "maj7", "m7", "dim", "aug", "sus2", "sus4", "dim7",
                                             "m7b5", "6", "m6", "add9", "madd9", "7sus4", "mMaj7", "5", "9", "m9"};
static const char CH_SHORT[CQ_N - 1][6] = {"", "m", "7", "M7", "m7", "o", "+", "s2", "s4", "o7",
                                               "m7b5", "6", "m6", "add9", "madd9", "7s4", "mM7", "5", "9", "m9"};
static int chord_shape(const uint8_t *notes, int n, int *root)
{
    int sh;
    if (n < 3)                                       /* C and G stay two pitches: "C5" would read as a note */
        return 0;
    sh = chord_find(notes, n, root);
    return chord_full(sh) ? sh : 0;                  /* a fifth, even doubled, stays pitches; 9 and m9 are named */
}
/* a held chord's knob name ("m9", "dim7"): the same shapes, quality alone; 0 none */
static text_t chord_shape_name(const uint8_t *notes, int n)
{
    int root = 0, sh = chord_find(notes, n, &root);
    return !sh ? 0 : sh == CQ_MAJ ? T(maj) : PLAIN(CH_SUF[sh - 1]);
}
/* a chord's name ("Cm7", "Bdim7") after "chord: " and before its notes, or nothing when its notes make no shape */
static char *chord_name(const uint8_t *notes, int n, char *e)
{
    int root = 0, sh = chord_shape(notes, n, &root);
    return sh ? s_cat(s_cat(s_cat(e, NOTE_NAME[root]), CH_SUF[sh - 1]), S_LIT_18) : e;
}
/* whole note names after what is already in t; leftover notes as " +N" out of nall. Fits maxw in font ft and cap-1 bytes */
static void chord_notes(char *t, const uint8_t *notes, int nn, int nall, const felucca_font_t *ft, int32_t maxw, int cap)
{
    char *e = t, *mark, *more;
    int i, shown = 0;
    if (nn < 1)
        return;
    if (cap > 64)
        cap = 64;
    while (*e)
        e++;
    for (i = 0; i < nn; i++) {
        mark = e;
        if (shown)
            e = s_cat(e, S_LIT);
        e = note_name(notes[i], e);
        more = e;
        if (nall - (shown + 1)) {
            e = s_cat(e, S_LIT_PLUS);
            e = num_s((uint32_t)(nall - (shown + 1)), e);
        }
        if (text_w(ft, t) > maxw || e - t >= cap - 1) {
            *mark = 0;
            e = mark;                                /* leftover count is written here, not past the cut */
            break;
        }
        *more = 0;
        e = more;
        shown++;
    }
    if (shown < nall) {
        e = s_cat(e, S_LIT_PLUS);
        num_s((uint32_t)(nall - shown), e);
        while (shown && (text_w(ft, t) > maxw || (int)s_len(t) >= cap)) {
            shown--;                                 /* drop the last whole note and count it in +N */
            e = t;
            while (*e)
                e++;
            while (e > t && e[-1] != ' ')
                e--;
            if (e > t)
                e--;
            *e = 0;
            e = s_cat(e, S_LIT_PLUS);
            num_s((uint32_t)(nall - shown), e);
        }
    }
}
/* COND's headline names a chord unless it is the scene's home triad. 0: that scale has no major or minor home */
static const uint8_t HOME_SH[NBS] = {CQ_MAJ, CQ_MIN, CQ_MIN, CQ_MAJ, CQ_MAJ, CQ_MIN, CQ_MIN, 0, 0, 0};
static int brain_headline_shape(const uint8_t *nt, int n, int *root)
{
    int sh = chord_shape(nt, n, root);
    return sh && *root == seq.brain_key % 12 && sh == HOME_SH[seq.brain_scale % NBS] ? 0 : sh;
}
static void cell_note(int n, char *b)               /* a note's name in a cell; the octave -1's "C#-1" too wide: "C#" */
{
    note_name(n, b);
    if (text_w(&FONT_XS, b) > ST_TW)
        b[b[1] == '#' || b[1] == 'b' ? 2 : 1] = 0;
}
/* quarter steps drawn as a length bar on Steps (0: none). Stretched notes (> 1 step) and sub-step fractional
 * synth notes (< 1 step) always show; a held 1-step explicit note also shows so turning LENGTH stays continuous */
static int step_bar_q(const step_t *st, int drum, int held)
{
    int q;
    if (step_empty(st) || !st->len)
        return 0;
    q = step_len_q(st->len);
    return q > 4 || (!drum && q < 4) || (held && q == 4) ? q : 0;
}
/* the stacked lane each step's length bar takes (up to 6 lanes, from the cell's foot); 0xFF: no bar. The bars within their
 * own cell first: the lowest lane is clear of every label and mark, one of which would hide all of such a bar in a higher
 * lane (and no two of them meet). Then the held steps', then the others */
static void steps_lanes(const tpat_t *tp, int drum, int plen, uint8_t *lane)
{
    enum { ST_MAX_LANE = 6 };
    uint8_t occ[NSTEP];
    const int b0 = ui.in.bar * 16;
    memset(occ, 0, (size_t)plen);
    for (int i = 0; i < 3 * plen; i++) {             /* (the ones within their cell, the held, the others) */
        const int s0 = i % plen;
        const int h0 = s0 >= b0 && s0 < b0 + 16 && (ed_steps() >> (s0 - b0) & 1u);
        int q = step_bar_q(pst(tp, s0), drum, h0), c, ln = 0;
        uint8_t used = 0;
        if (i / plen != (q <= 4 ? 0 : h0 ? 1 : 2))
            continue;
        if (!q) {
            lane[s0] = 0xFFu;
            continue;
        }
        if (q > plen * 4)
            q = plen * 4;
        c = (q + 3) / 4;
        for (int k = 0; k < c; k++)
            used |= occ[(s0 + k) % plen];
        while (ln < ST_MAX_LANE - 1 && (used >> ln & 1u))
            ln++;
        lane[s0] = (uint8_t)ln;
        for (int k = 0; k < c; k++)
            occ[(s0 + k) % plen] |= (uint8_t)(1u << ln);
    }
}
/* draw either the non-held (held_pass=0) or the held (held_pass=1, over the others) steps' bars, both under the cells' text
 * and marks:
 * stacked fractional step length bars for the bar currently shown on Steps, each piece in the ink of the cell it crosses (bg) */
static uint16_t cell_ink(uint16_t bg, uint16_t quiet);
static void draw_step_bars(const tpat_t *tp, int drum, const uint8_t *lane, int plen, int b0, int held_pass, const uint16_t *bg)
{
    for (int s0 = 0; s0 < plen; s0++) {
        const int h0 = s0 >= b0 && s0 < b0 + 16 && (ed_steps() >> (s0 - b0) & 1u);
        int q, c, rem, ln;
        if (lane[s0] == 0xFFu || h0 != held_pass)
            continue;
        q = step_bar_q(pst(tp, s0), drum, h0);
        if (q > plen * 4)
            q = plen * 4;
        c = (q + 3) / 4;
        rem = ((q - 1) & 3) + 1;
        ln = lane[s0];
        for (int k = 0; k < c; k++) {
            const int sj = (s0 + k) % plen, j = sj - b0, last = k == c - 1;
            const int to_next = !last && (j == 15 || sj == plen - 1);
            const int from_prev = k > 0 && (j == 0 || sj == 0);
            const int start_row = k == 0 || j % 8 == 0 || sj == 0;
            const int end_row = last || j % 8 == 7 || sj == plen - 1;
            int32_t x, y, x0, x1;
            if (j < 0 || j > 15)
                continue;
            x = ST_X + (j % 8) * ST_CW;
            y = ST_Y + (j / 8) * (ST_CH + 4) + ST_CH - 4 - ln * 4;
            x0 = k == 0 ? x + 3 : start_row ? x + 1 : x;
            if (last)
                x1 = c == 1 ? x + 3 + ((ST_CW - 8) * rem + 2) / 4 : x + (ST_CW - 5) * rem / 4;
            else
                x1 = end_row ? x + ST_CW - 5 : x + ST_CW - 2;
            if (k && !start_row)                     /* the gap before the cell: one ink always, as the playhead's cells are
                                                      * drawn alone, without it */
                cv_rect(x - 2, y, 2, 2, h0 ? K_SEL : K_DIM);
            cv_rect(x0, y, x1 - x0, 2, cell_ink(bg[j], h0 ? K_SEL : K_DIM));
            if (to_next)                             /* it goes on: past the bar, or round to the start */
                for (int a = 0; a < 3; a++)
                    cv_rect(x + ST_CW - 5 + a, y - 2 + a, 1, 6 - 2 * a, cell_ink(bg[j], K_TEXT));
            if (from_prev)                           /* it came from another bar (or round from the end) */
                for (int a = 0; a < 3; a++)
                    cv_rect(x + a, y - 2 + a, 1, 6 - 2 * a, cell_ink(bg[j], K_TEXT));
        }
    }
}
/* the playhead's cells alone. While a sequence plays, what moves on Steps (and WEAVE's) is the playhead, and the main
 * area drawn whole for it is drawn in 40-row bands (gfx_bands): the bands reached the panel 21 ms apart under whale's
 * load, 35 at worst, past its 16.7 ms refresh, so the page showed torn -- the bottom of a cell still the last step's
 * (the user, 2026-12-05: THROW's and WEAVE's Steps). When only the playhead moved since the page was drawn (`still`, the
 * page's key without it, the same; the main area still this page's: ui.sig[1] the key it left), its old cell and its
 * new one are drawn each into a canvas of its own (28 x 48) and sent whole, one transfer each (~0.5 ms); anything else
 * draws the page whole. The cells are drawn by the page's own cell function, at its own x and y (cv_ox, cv_oy) */
static struct {
    uint32_t h, still;                               /* the key the page left in ui.sig[1], and its key without the playhead */
    int16_t pos;                                     /* the playhead it drew (-1 none) */
} cells_drawn;
/* -> the cells (of the bar shown, 0..15) to draw alone into c[], 0..2 of them, or -1: the page drawn whole (or not at all:
 * begin_main's). It takes the new key as drawn when it returns 0..2 */
static int cells_alone(uint32_t still, uint32_t h, int pos, int *c, int bar)   /* (bar: the bar's first cell is bar * 16) */
{
    int n = 0, o = cells_drawn.pos - bar * 16, q = pos - bar * 16;
    if (h == ui.sig[1] || ui.sig[1] != cells_drawn.h || still != cells_drawn.still)
        return -1;
    if (cells_drawn.pos >= 0 && o >= 0 && o < 16)
        c[n++] = o;
    if (pos >= 0 && q >= 0 && q < 16 && q != o)
        c[n++] = q;
    ui.sig[1] = cells_drawn.h = h;
    cells_drawn.pos = (int16_t)pos;
    cell_frame = ui.frame;
    return n;
}
static void cells_whole(uint32_t still, uint32_t h, int pos)   /* (the page drawn whole, with this key) */
{
    cells_drawn.h = h;
    cells_drawn.still = still;
    cells_drawn.pos = (int16_t)pos;
}
static void cell_begin(int i)                       /* cell i's own canvas: the cell's box, at its place */
{
    cv_begin(ST_CW - 2, ST_CH, K_BG);
    cv_ox = -(ST_X + (i % 8) * ST_CW);
    cv_oy = -(ST_Y + (i / 8) * (ST_CH + 4));
}
static void cell_end(int i)
{
    cv_blit_clear((uint32_t)(ST_X + (i % 8) * ST_CW), (uint32_t)(MAIN_Y + ST_Y + (i / 8) * (ST_CH + 4)));   /* (out of the
                                                     * panel's scan: lcd.c lcd_blit_clear) */
#ifdef PLAT_HOST
    cell_draws++;
#endif
}
/* WEAVE's Steps: the bar of its pattern, each step the tracks it weaves (names; more: "+n") and how long (the bar) */
static void weave_cell(const wvpat_t *wp, int len, int pos, int i)   /* WEAVE's cell i of the bar shown */
{
    int s = ui.in.bar % NBAR * 16 + i, in = s < len;   /* (its 64 steps: the bar of the four) */
    const wv_step_t *w = &wp->st[s];
    uint32_t m = wv_mask(w);
    int32_t x = ST_X + (i % 8) * ST_CW, y = ST_Y + (i / 8) * (ST_CH + 4);
    uint16_t bg = !in ? K_BG : s == pos ? K_NOW : m ? K_PANEL2 : K_PANEL;
    char n[4], t[24];
    cv_round(x, y, ST_CW - 2, ST_CH, 4, bg);
    if (s == ui.wv_step)
        cv_frame(x, y, ST_CW - 2, ST_CH, 4, K_SEL, bg);
    if (s == ui.wv_step && bg == K_NOW)              /* (as Steps' held step under the playhead) */
        cv_frame(x + 1, y + 1, ST_CW - 4, ST_CH - 2, 3, K_BG, bg);
    num_s((uint32_t)s + 1u, n);
    cv_text(x + 4, y + ST_NUM, &FONT_XS, n, bg == K_NOW ? K_BG : m ? K_TEXT : K_DIM);
    if (m) {                                         /* the first track woven, and how many more */
        int first = __builtin_ctz(m), more = __builtin_popcount(m) - 1;
        text_c(x + ST_MID, y + ST_L1, &FONT_XS, first < NTRK ? TRACK_NAME[first] : first == AUX_BRAIN ? "CO" : "TH",
               bg == K_NOW ? K_BG : K_TEXT);
        if (more > 0) {
            num_s((uint32_t)more, s_cat(t, S_LIT_5));
            text_c(x + ST_MID, y + ST_L2, &FONT_XS, t, bg == K_NOW ? K_BG : K_TEXT);
        }
    }
}
static void weave_lengths(const wvpat_t *wp, int len, int pos)   /* the lengths, over the cells: a bar from each step on */
{
    for (int i = 0; i < 16; i++) {
        const wv_step_t *w = &wp->st[ui.in.bar % NBAR * 16 + i];
        int32_t y = ST_Y + (i / 8) * (ST_CH + 4);
        if (!wv_mask(w) || ui.in.bar % NBAR * 16 + i >= len)
            continue;
        for (int j = 0, n = w->len ? w->len : 1; j < n && i + j < 16 && (i + j) / 8 == i / 8; j++) {
            const int32_t x = ST_X + ((i + j) % 8) * ST_CW, x0 = x + (j ? 0 : 3);
            if (j)                                   /* (the gap before the cell: as Steps') */
                cv_rect(x - 2, y + ST_CH - 4, 2, 2, K_NOW);
            cv_rect(x0, y + ST_CH - 4, x + ST_CW - (j + 1 == n ? 3 : 2) - x0, 2,
                    ui.in.bar % NBAR * 16 + i + j == pos ? K_BG : K_NOW);
        }
    }
}
static void draw_weave_steps(void)
{
    const wvpat_t *wp = &pats.weave[pats.scene[cur_scene()].weave % NPATT];
    int len = wp->len < 1 ? 16 : wp->len, pos = playing() ? (int)((drawn.tick + (uint32_t)len - 1u) % (uint32_t)len) : -1;
    int c[2], n;
    uint32_t still = hash_u(hash_u(2166136261u, 0x5Bu), (uint32_t)ui.in.bar | (uint32_t)ui.wv_step << 12 |
                                              (uint32_t)len << 20), h;
    char t[24];
    for (int i = 0; i < WV_NSTEP; i++)
        still = hash_u(still, wv_mask(&wp->st[i]) | (uint32_t)wp->st[i].len << 16);
    h = hash_u(still, (uint32_t)(pos + 1));
    if ((n = cells_alone(still, h, pos, c, ui.in.bar % NBAR)) >= 0) {
        for (int k = 0; k < n; k++) {
            cell_begin(c[k]);
            weave_cell(wp, len, pos, c[k]);
            weave_lengths(wp, len, pos);
            cell_end(c[k]);
        }
        return;
    }
    if (!begin_main_full(h))
        return;
    cells_whole(still, h, pos);
    num_s((uint32_t)pats.scene[cur_scene()].weave % NPATT + 1u, s_cat(t, S_WEAVE_P));
    if (band == &BANDS[0])                           /* (large type: the cells from the top; the knob says the pattern) */
        ui_t(1, 0, t, FSPEC(FT_XS, AL_L, CK_TEXT));
    for (int i = 0; i < 16; i++)
        weave_cell(wp, len, pos, i);
    weave_lengths(wp, len, pos);
    cv_blit(0, MAIN_Y);
}
/* the Steps page's head: an instrument's name (nm) and what a step takes (t: its sound, or the notes held); an aux
 * track's in t alone ("fx: ...", "chord: ...") */
static void steps_head(int trk, char *nm, char *t)
{
    char *e = t;
    nm[0] = t[0] = 0;
    if (!is_aux(trk)) {
        for (int i = 0; i < NAME_LEN; i++)
            nm[i] = proj.trk[trk].name[i];
        nm[NAME_LEN] = 0;
        if (!nm[0])
            s_cat(nm, nm_at(EG_NAME, proj.trk[trk].par[TP_ENGINE] % NENGINE));
    }
    if (copy_step_live(trk)) {                    /* the copy: the step it came from, then its content, then
                                                  * whatever room is left for the name - the notes, a kit's the
                                                  * sounds on it, a throw's the effect. The tail is written first, so a
                                                  * cut never takes it: the line is 174 px from x = 1 to the bar
                                                  * squares (181), the name is cut at 60, and the content gets the
                                                  * rest */
        const step_t *st = pst(&pats.pat[clip_trk][clip_pat], clip_from);
        char *b;
        int32_t room;
        int n = 0;
        b = num_s((uint32_t)clip_from + 1u, s_cat(t, S_S));
        b = s_cat(b, S_LIT_4);                   /* (s_cat writes at the pointer: b, not t) */
        if (content_kind(clip_trk) == CK_SOUNDS) {   /* (a kit's step holds sound bits: its key names, by key;
                                                      * the model is the track's knob, not the step's) */
            uint32_t m = kit_mask(st);
            for (int k = 0; k < NDRUM; k++)
                if ((m >> k & 1u) && (int32_t)(b - t) + (n ? 1 : 0) + (int32_t)s_len(TXT(DL_SOUND_NAME[k])) <= 34) {
                    if (n++)                    /* (t is 40: 34 leaves the cut its " ...") */
                        b = s_cat(b, S_LIT);
                    b = s_cat(b, TXT(DL_SOUND_NAME[k]));
                }
        } else if (content_kind(clip_trk) == CK_EFFECT) {   /* (a throw's step holds an effect id + 1, as ui.in.rem_fx
                                                             * does: the THROW page's words for that effect) */
            int fx = st->note[0] - 1;
            if (PX_VALID(fx)) {
                n = 1;
                b = s_cat(b, nm_at(PUNCH_NAME, fx & 15));
                b = s_cat(b, fx >= PX_MEL ? S_MELODIC_2 : S_DRUMS_2);
            }
        } else
            for (int i = 0; i < SN && st->note[i]; i++) {
                if (n++)
                    b = s_cat(b, S_LIT);
                b = note_name(st->note[i], b);
            }
        if (!n)                                /* (the source was cleared since it was copied) */
            b = s_cat(b, S_LIT_10);
        cut_dots(nm, 60, NAME_LEN + 2);        /* (the callers' buffers: nm is NAME_LEN + 2, t is 40) */
        room = 166 - text_w(&FONT_XS, nm);     /* (175 − x, x = 1 + the name + 8) */
        cut_dots(t, room, 40);
        return;
    }
    if (!is_aux(trk)) {
        if (is_drum(trk)) {
            e = s_cat(t, TXT(DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]));
            if (shown_own(trk))                      /* (its own length: "hat 12") */
                num_s((uint32_t)shown_own(trk), s_cat(e, S_LIT));
            return;
        }
    } else if (trk == AUX_PUNCH) {
        e = s_cat(t, S_FX_2);
        if (ui.in.rem_fx && PX_VALID(ui.in.rem_fx - 1))
        {
            e = s_cat(e, nm_at(PUNCH_NAME, (ui.in.rem_fx - 1) & 15));
            if (ui.px_mode & PXB_ON)
                s_cat(e, " (both)");
            else
                s_cat(e, ui.in.rem_fx - 1 >= PX_MEL ? S_MELODIC_2 : S_DRUMS_2);
        }
        else
            s_cat(e, S_PLAY_A_KEY_ON_EDIT_FIRST);
        return;
    } else
        e = s_cat(t, S_CHORD_2);
    for (int i = 0; i < ui.in.nrem && i < SN && (is_aux(trk) || pl_type(trk) != PL_RAND); i++) {
        if (i)
            e = s_cat(e, S_LIT);
        e = note_name(ui.in.rem[i], e);
    }
}
/* what is written on a step's cell of color bg: quiet is its ink on a plain cell. On a cell with notes the dim ink is
 * 3:1 or less at its worst in every theme, so all of it is the text's there (a beat's number stays the bold one) */
static uint16_t cell_ink(uint16_t bg, uint16_t quiet)
{
    return bg == K_NOW ? K_BG : bg == K_NOW_T ? k_mid_ink : bg == K_TINT ? K_TEXT : quiet;
}
/* Steps' cell i (of the bar shown): its box and state (bg). The step's notes or sound and marks go in steps_cell_fg
 * after the non-held length bars, so the bars sit behind the text and marks as they do behind a held step's */
static uint16_t steps_cell_bg(int trk, int drum, int pt, const tpat_t *tp, int ph, int i, int *onp, int *impp)
{
    int s = ui.in.bar * 16 + i, in = s < shown_len(trk), held = ed_steps() >> i & 1u, on, implicit;   /* (past a drum's
                                                  * own length: dim, as past the pattern's) */
    const step_t *st = pst(tp, s);
    int32_t x = ST_X + (i % 8) * ST_CW, y = ST_Y + (i / 8) * (ST_CH + 4);
    const int rec = (ui.rec_armed && s == ui.cursor) || (seq.rec_wait && s == 0 && (ui.frame / 8 & 1u));
    uint16_t bg;
    (void)drum;
    on = in && (pl_type(trk) == PL_RAND ? step_slot_on(&pats, tp, s) : step_on(st, trk));
    implicit = on && pl_type(trk) == PL_RAND && !step_slot_set(&pats, tp, s);   /* none set: all on, shown plain */
    bg = !in ? K_BG : on && !implicit ? K_TINT : K_PANEL;
    if (playing() && s == ph && in)
        bg = on ? K_NOW : K_NOW_T;
    if (onp) *onp = on;
    if (impp) *impp = implicit;
    cv_round(x, y, ST_CW - 2, ST_CH, 4, bg);
    if (!in)
        ui_fr(x, y, ST_CW - 2, HFR(ST_CH, 4, CK_LINE, CK_BG));
    /* held: two lines, the inner one in the cell's own ink (on the playhead's color the outer one alone is lost). Where a
     * recording writes: red, and on a colored cell the ground inside it, as red and most tracks' colors are as light. Held
     * while recording: the ground outside gives red its edge, and the inner line is the held step's */
    if (rec || held)
        cv_frame(x, y, ST_CW - 2, ST_CH, 4, rec ? K_REC : K_SEL, bg);
    if (held || (rec && bg != K_PANEL))
        cv_frame(x + 1, y + 1, ST_CW - 4, ST_CH - 2, 3, held ? cell_ink(bg, K_SEL) : K_BG, bg);
    if (in && !on && eu_step(trk, s))           /* Euclid's hit: an inset outline, not a step of yours (last: a frame
                                                  * paints what is inside it) */
        cv_frame(x + 3, y + 13, ST_CW - 8, ST_CH - 16, 3, cell_ink(bg, K_TEXT), bg);   /* (under the number's ink, 3-11) */
    return bg;
}
/* a cell's second line (its rows 23-31) cleared w wide, of the length bars that cross it: they can be its own ink */
static void cell_clear2(int32_t x, int32_t y, int32_t w, uint16_t bg) { cv_rect(x + ST_MID - w / 2, y + 23, w, 9, bg); }
static __attribute__((noinline)) void cell_line2(int32_t x, int32_t y, const char *t, uint16_t c, uint16_t bg)
{
    cell_clear2(x, y, text_w(st_font(t), t) + 2, bg);
    text_c(x + ST_MID, y + ST_L2, st_font(t), t, c);
}
/* a step's number from 100 on: digits of 4 x 7, five apart (the small font's three are 18 px, into the lock's dot). No bold
 * for a beat: there is no room between them */
static void step_num3(int32_t x, int32_t y, const char *s, uint16_t c)
{
    static const uint32_t D[10] = {0x6999996u, 0x2622227u, 0x691248Fu, 0x6916196u, 0x1359F11u,
                                   0xF88E196u, 0x688E996u, 0xF112244u, 0x6996996u, 0x6997116u};   /* (a row a hex digit, the top first) */
#ifdef GFX_AUDIT
    ga_text(s, x + cv_ox, y + cv_oy, x + 13 + cv_ox, y + 6 + cv_oy, 0);
#endif
    for (; *s; s++, x += 5)
        for (uint32_t b = 0; b < 28u; b++)
            if (D[*s - '0'] >> (27u - b) & 1u)
                cv_rect(x + (int32_t)(b & 3u), y + (int32_t)(b >> 2), 1, 1, c);
}
static void steps_cell_fg(int trk, int drum, int pt, const tpat_t *tp, int ph, int i, uint16_t bg, int on, int implicit)
{
    char t[40];
    int s = ui.in.bar * 16 + i;
    const step_t *st = pst(tp, s);
    int32_t x = ST_X + (i % 8) * ST_CW, y = ST_Y + (i / 8) * (ST_CH + 4);
    uint16_t fg = cell_ink(bg, K_TEXT);
    hit_t hm;
    const int beat = s < shown_len(trk) && !(s & 3);
    (void)ph;
    num_s((uint32_t)s + 1u, t);
    if (s + 1 >= 100)
        step_num3(x + 4, y + ST_NUM + 4, t, cell_ink(bg, beat ? K_TEXT : K_DIM));
    else {
        cv_text(x + 4, y + ST_NUM, &FONT_XS, t, cell_ink(bg, beat ? K_TEXT : K_DIM));
        if (beat)                                    /* 1, 5, 9, 13 bold: the beats (#119) */
            cv_text(x + 5, y + ST_NUM, &FONT_XS, t, fg);
    }
    /* the cell, top down, every row in the small font (ink rows from the cell's top): the number and the lock's
     * dot (3-11), line 1 (13-21), line 2 (23-31) or a kit's ticks (26-29), the marks (33-41: the chance's sign
     * at the left, the tricks' letters at the right), the length's bar (44-45). A line is at most ST_TW wide. */
    if (drum && !step_empty(st)) {               /* every sound on the step: a tick each, by key, the shown one tall and
                                                  * bright (the line above the cells names it), the others flat;
                                                  * five a pixel narrower, clear of a held step's frame */
        uint32_t have = kit_mask(st);
        int nt = __builtin_popcount(have), row1 = nt > 5 ? (nt + 1) / 2 : nt;
        cell_clear2(x, y, nt > 5 ? row1 * 4 + 1 : nt == 5 ? 23 : nt * 5 + 1, bg);
        for (int b = 0, j = 0; b < DL_NSOUND; b++)
            if (have >> b & 1u) {                /* up to four a row of 4 px ticks, five of 3 px; more: two rows of 3 px */
                const int shown = b == ui.in.dsound;
                const uint16_t tc = shown ? fg : cell_ink(bg, K_NOW_M);
                if (nt <= 5) {
                    const int32_t w = nt == 5 ? 3 : 4, tx = x + (ST_CW - 2 - (nt * 5 - (5 - w))) / 2 + j * 5;
                    cv_round(tx, y + ST_TICK + !shown, w, shown ? 4 : 2, shown, tc);   /* their own row, over the marks */
                } else {
                    int r = j >= row1, n = r ? nt - row1 : row1, c = r ? j - row1 : j;
                    int32_t tx = x + (ST_CW - 2) / 2 - (n * 4 - 1) / 2 + c * 4;
                    cv_rect(tx, y + ST_TICK - 1 + r * 4 + !shown, 3, shown ? 3 : 1, tc);
                }
                j++;
            }
    } else if (on) {
        uint16_t dim = cell_ink(bg, K_DIM);
        if (pl_type(trk) == PL_RAND) {
            text_c(x + ST_MID, y + ST_L1, &FONT_XS, S_ON, implicit ? dim : fg);
            if (!implicit) {                     /* its register: the octave its note sets (4: C4, a plain tap) */
                char o[4];
                num_i((st->note[0] ? st->note[0] : 60) / 12 - 1, o);
                cell_line2(x, y, o, dim, bg);
            }
        } else if (trk == AUX_PUNCH) {
            int fx = st->note[0] - 1;
            /* the effect in capitals (no descender to meet the line under it), three letters, over its group */
            static const char PX_CELL[NPUNCH][4] = {"MUT", "STU", "REP", "ECH", "BLD", "FLR", "JMB", "WBL",
                                                        "PAN", "OCT", "CHP", "RNG"};
            const char *a = PX_VALID(fx) ? PX_CELL[(fx & 15) % NPUNCH] : "?", *b = PX_VALID(fx) && fx >= PX_MEL ? "mel" : "drm";
            if (st->note[1] && ((st->note[1] - 1) ^ fx) == PX_MEL)   /* (the same throw at both groups) */
                b = "both";
            text_c(x + ST_MID, y + ST_L1, st_font(a), a, fg);
            cell_line2(x, y, b, dim, bg);
        } else {                                 /* notes: two lines, each one name (they never fit two a line) */
            char l1[12], l2[12];
            int nn = 0, lo = 0, root = 0, sh;
            uint16_t c2 = fg;
            for (int k = 0; k < SN && st->note[k]; k++) {
                if (st->note[k] < st->note[lo])
                    lo = k;
                nn++;
            }
            l2[0] = 0;
            if ((sh = chord_shape(st->note, nn, &root)) != 0) {
                /* a chord: its name, the bass note under it. The quality in full when the name fits and
                 * the quality has no descender (it would touch the line under it), else short ("CM7", "C+", "Co",
                 * "Ds2"); when even that is too wide ("C#M7", "Ebm7", "F#s4"), the root over its quality (in full
                 * when it fits: "sus4"), the bass left out; and when the quality is too wide on its own, the notes
                 * (rated-320: see below) */
                const char *suf = CH_SUF[sh - 1], *q;
                for (q = suf; *q; q++)
                    if (*q == 'g' || *q == 'j' || *q == 'p' || *q == 'q' || *q == 'y')
                        suf = CH_SHORT[sh - 1];
                s_cat(s_cat(l1, NOTE_NAME[root]), suf);
                if (text_w(&FONT_XS, l1) > ST_TW)
                    s_cat(s_cat(l1, NOTE_NAME[root]), CH_SHORT[sh - 1]);
                if (text_w(&FONT_XS, l1) > ST_TW) {
                    s_cat(l1, NOTE_NAME[root]);
                    s_cat(l2, suf);
                    if (text_w(&FONT_XS, l2) > ST_TW)
                        s_cat(l2, CH_SHORT[sh - 1]);
                    /* and the quality too wide by itself: the notes, as a step with no shape shows them. The
                     * four-note shapes' short forms are the wide ones: madd9 33 px, m7b5 27, add9 24, mM7 23, in a
                     * 28 px cell (30 apart) whose line is ST_TW (22) clear of a held cell's frame. Upstream checks
                     * none of them: madd9 runs into the cells either side, m7b5 to this one's edge, add9 onto a
                     * held cell's frame, mM7 flush against it. The name is not lost: the chord editor and the strum
                     * player name it in full (chord_name) */
                    if (text_w(&FONT_XS, l2) > ST_TW)
                        cell_note(st->note[0], l1), num_s((uint32_t)nn - 1u, s_cat(l2, S_LIT_5));
                } else
                    cell_note(st->note[lo], l2), c2 = dim;
            } else {                             /* the first note; under it the second, or "+3": three more */
                cell_note(st->note[0], l1);
                if (nn == 2)
                    cell_note(st->note[1], l2);
                else if (nn > 2)
                    num_s((uint32_t)nn - 1u, s_cat(l2, S_LIT_5));
            }
            text_c(x + ST_MID, y + ST_L1, st_font(l1), l1, fg);
            if (l2[0])
                cell_line2(x, y, l2, c2, bg);
        }
    }
    hit_marks(trk, pt, s, st, &hm);                  /* (a kit: its sounds' own too) */
    if (hm.comp || hm.comp2) {                   /* the tricks' letters, bottom right */
        char g[4] = {0};
        char *e = g;
        if (hm.comp)
            e = s_cat(e, COMP_GLYPH[SC_OF(hm.comp) % NSC]);
        if (hm.comp2)
            s_cat(e, COMP_GLYPH[SC_OF(hm.comp2) % NSC]);
        const int32_t w = text_w(&FONT_XS, g) + 1;
        cv_rect(x + ST_CW - 6 - w, y + ST_MK + 3, w, 9, bg);
        text_r(x + ST_CW - 6, y + ST_MK, &FONT_XS, g, fg);
    }
    if (hm.cond) {                              /* a small percent sign (5 x 7): the font's is too wide beside two
                                                 * letters; F a fill, L a last pass, a crossed F not the fill */
        static const uint8_t MK[4][7] = {{0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13},
                                         {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},
                                         {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},
                                         {0x1F, 0x11, 0x12, 0x1E, 0x18, 0x10, 0x10}};
        int mk = hm.cond == COND_NFILL ? 3 : hm.cond >= COND_LAST ? 2 : hm.cond >= COND_FILL ? 1 : 0;
        const uint16_t c = cell_ink(bg, K_DIM);
        cv_rect(x + 2, y + ST_MK + 3, 7, 9, bg);
        for (int r = 0; r < 7; r++)
            for (int b = 0; b < 5; b++)
                if (MK[mk][r] >> (4 - b) & 1u)
                    cv_rect(x + 3 + b, y + ST_MK + 4 + r, 1, 1, c);
#ifdef GFX_AUDIT
        ga_text(mk == 0 ? "%" : mk == 2 ? "L" : "F", x + 3 + cv_ox, y + ST_MK + 4 + cv_oy, x + 7 + cv_ox, y + ST_MK + 10 + cv_oy, 0);   /* audited as a label */
#endif
    }
    if (step_has_lock(pats.lane, trk, pt, s)) {  /* the lock's dot, in a ring of the ground: red is about as light as the
                                                  * steps' colors */
        ui_r(x + ST_CW - 10, y + 2, 6, HRC(6, 2, CK_BG));
        ui_r(x + ST_CW - 9, y + 3, 4, HRC(4, 2, CK_REC));
    }
}
/* the page of a track the scene playing has no pattern for: what says how to choose one */
static void draw_no_pattern(text_t what)
{
    const int trk = sel_trk();
    char t[64];                                      /* (a track's name and the 49 characters after it) */
    if (!begin_main(hash_u(hash_u(2166136261u, 0x58u), (uint32_t)trk | (uint32_t)cur_scene() << 4 | (uint32_t)NAME_OF(what) << 16)))
        return;
    ui_t(1, LY(40, 6), S_NO_PATTERN_2, FSPEC(FT_L, AL_L, CK_TEXT));   /* (large type: above the sound's row) */
    s_cat(s_cat(t, TRACK_NAME[trk]), what);
    wrap(1, LY(80, 40), 238, LARGE ? &LFONT_S : &FONT_XS, t, K_DIM);
    cv_blit(0, MAIN_Y);
}
static void draw_steps_as(void);
static void draw_steps(void) { draw_steps_as(); }   /* (large type's swap gone: rated-320) */
static void draw_steps_as(void)
{
    if (sel_trk() == AUX_WEAVE) {
        draw_weave_steps();
        return;
    }
    if (pat_none(sel_trk())) {                   /* "-": no pattern in this scene, so no steps to show */
        draw_no_pattern(S_IS_STOPPED_IN_THIS_SCENE_TURN_KNOB_1_TO_CHOOSE);
        return;
    }
    {
    int trk = sel_trk(), drum = is_drum(trk), pt = cur_pat(trk), ph = shown_pos(trk), pos, c[2], n;
    const tpat_t *tp = tpat(trk);
    uint32_t still, h = hash_u(hash_u(2166136261u, 0x57u), (uint32_t)trk | (uint32_t)pt << 4 | (uint32_t)ui.in.bar << 8 |
                                          (uint32_t)ui.in.held << 10 | (uint32_t)ui.in.dsound << 26);
    char t[40];
    h = hash_u(h, (uint32_t)playing() << 8 | (uint32_t)ui.rec_armed << 9 | (uint32_t)ui.cursor << 16 |
                      (uint32_t)ui.in.edpg << 24 | (uint32_t)(seq.rec_wait != 0) << 30);
    h = hash_u(h, ui.in.sel);                        /* (the selection an editor owns: held is in at 10) */
    h = hash_u(h, (uint32_t)ui.in.ed | (uint32_t)(ui.px_mode & PXB_ON) << 8 | (uint32_t)ui.in.rem_fx << 16 |   /* (the record wait's blink, only while it waits:
                                                  * else the page was drawn whole every 8 frames for nothing) */
                      (uint32_t)(seq.rec_wait && (ui.frame / 8 & 1u)) << 31);
    h = hash_u(hash_pat(h, tp), (uint32_t)bar_loop(trk));
    h = hash_s(hash_u(h, proj.trk[trk].par[TP_ENGINE]), proj.trk[trk].name);   /* the sound's name, shown */
    for (int i = 0; i < 4; i++)
        h = hash_u(h, ui.in.rem[i]);
    if (copy_step_live(trk)) {                    /* (the copy's own notes and where it came from:
                                                  * another track's or pattern's) */
        const step_t *st = pst(&pats.pat[clip_trk][clip_pat], clip_from);
        h = hash_u(hash_u(h, (uint32_t)clip_from), (uint32_t)clip_trk | (uint32_t)clip_pat << 8);
        for (int i = 0; i < SN; i++)
            h = hash_u(h, st->note[i]);
    }
    h = hash_u(h, lane_count(pats.lane) | (uint32_t)shown_len(trk) << 8);   /* (a drum's own length changed) */
    if (!is_seqt(trk)) {
        h = hash_u(h, 0xFEu);
        if (!begin_main(h))
            return;
        ui_t(120, 40, TRACK_NAME[trk], FSPEC(FT_B, AL_C, CK_TEXT));
        ui_t(120, 62, S_HAS_NO_STEPS_TURN_ALGORITHM, FSPEC(FT_S, AL_C, CK_DIM));
        cv_blit(0, MAIN_Y);
        return;
    }
    for (int i = 0; i < 16; i++) {
        const int st = ui.in.bar * 16 + i;
        h = hash_u(h, step_has_lock(pats.lane, trk, pt, st));
        if (drum) {                                  /* (its marks: a sound's own chance and tricks are not in the step) */
            hit_t m;
            hit_marks(trk, pt, st, pst(tp, st), &m);
            h = hash_u(h, (uint32_t)m.cond | (uint32_t)m.comp << 8 | (uint32_t)m.comp2 << 16);
        }
    }
    h = hash_u(h, (uint32_t)eu_get(trk, EU_PULSES) | (uint32_t)eu_get(trk, EU_LEN) << 8 |
                  (uint32_t)eu_get(trk, EU_ROT) << 16);   /* (Euclid's outlines: rotated on Feel, no step changes) */
    still = hash_u(h, playing() ? (uint32_t)ph / 16u : 0xFFu);   /* (the bar the head's strip lights: drawn whole when it moves) */
    pos = playing() ? ph : -1;
    h = hash_u(still, (uint32_t)(pos + 1));
    const int plen = tp_len(tp) < 1 ? 1 : tp_len(tp) > NSTEP ? NSTEP : tp_len(tp);
    uint8_t lane[NSTEP], fl[16];
    uint16_t bg[16] = {0};                           /* (a cell drawn alone: its own only, the canvas is its size) */
    steps_lanes(tp, drum, plen, lane);
    if ((n = cells_alone(still, h, pos, c, ui.in.bar)) >= 0) {
        for (int k = 0; k < n; k++) {
            int on, im;
            cell_begin(c[k]);
            bg[c[k]] = steps_cell_bg(trk, drum, pt, tp, ph, c[k], &on, &im);
            draw_step_bars(tp, drum, lane, plen, ui.in.bar * 16, 0, bg);
            if (ed_steps())
                draw_step_bars(tp, drum, lane, plen, ui.in.bar * 16, 1, bg);
            steps_cell_fg(trk, drum, pt, tp, ph, c[k], bg[c[k]], on, im);
            cell_end(c[k]);
        }
        return;
    }
    if (!begin_main_full(h))
        return;
    cells_whole(still, h, pos);
    if (band == &BANDS[0]) {                         /* the sound and what a step takes (large type: on the tag) */
        char nm[NAME_LEN + 2];
        int32_t x = 1;
        steps_head(trk, nm, t);
        const int32_t lim = 175, tw = t[0] ? text_w(&FONT_XS, t) + 8 : 0;   /* (the note whole, the name in what is left: a long
                                                      * name cut C4 to C) */
        if (nm[0])
            x = ui_tf(x, 0, nm, FWCAP(FT_XS, lim - x - tw < 96 ? (lim - x - tw > 24 ? lim - x - tw : 24) : 96, CK_TEXT, 0)) + 8;
        if (t[0])
            ui_tf(x, 0, t, FWCAP(FT_XS, lim - x, CK_DIM, 0));
    }
    if (band == &BANDS[0]) {
        int nb = (tp_len(tp) + 15) / 16, pb = ph / 16;
        const int g = ui.in.bar / NBAR * NBAR;       /* (the four bars of the group shown: 1-4, 5-8 ..) */
        for (int b = g; b < g + NBAR; b++) {
            int32_t x = 182 + (b - g) * 15;          /* (14 wide: two digits from bar 10) */
            const uint16_t f = b == pb && playing() ? K_NOW : b < nb ? K_DIM : K_LINE;
            cv_round(x - 1, 0, 14, 15, 4, f);
            if (b == ui.in.bar)
                cv_frame(x - 1, 0, 14, 15, 4, K_SEL, f);
            num_s((uint32_t)b + 1u, t);
            if (b == bar_loop(trk))                  /* (LOOP BAR: this one over and over) */
                cv_rect(x, 17, 12, 2, trk_ink(trk));
            text_c(x + 6, cap_y(0, 15, &FONT_XS), &FONT_XS, t, f == K_LINE ? K_TEXT : K_BG);
        }
    }
    for (int i = 0; i < 16; i++) {
        int on, im;
        bg[i] = steps_cell_bg(trk, drum, pt, tp, ph, i, &on, &im);
        fl[i] = (uint8_t)((on ? 1u : 0u) | (im ? 2u : 0u));
    }
    draw_step_bars(tp, drum, lane, plen, ui.in.bar * 16, 0, bg);
    if (ed_steps())
        draw_step_bars(tp, drum, lane, plen, ui.in.bar * 16, 1, bg);
    for (int i = 0; i < 16; i++)
        steps_cell_fg(trk, drum, pt, tp, ph, i, bg[i], fl[i] & 1, fl[i] >> 1 & 1);
    cv_blit(0, MAIN_Y);
    }
}
