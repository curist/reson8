/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_list.c: a SEL list drawn. A part of pages.c, which says the order. */

/* the sections' names where they head something (a name with nothing under it goes); the picked row in the list */
static void list_tidy(void)
{
    int i, j;
    for (i = j = 0; i < lst.n; i++)
        if (lst.row[i].kind != LK_HEAD || (i + 1 < lst.n && lst.row[i + 1].kind != LK_HEAD))
            lst.row[j++] = lst.row[i];
    lst.n = (uint8_t)j;
    if (lst.sel >= lst.n)
        lst.sel = (uint8_t)(lst.n ? lst.n - 1 : 0);
}
static void glyph_enter(int32_t x, int32_t y, uint16_t c)
{
    cv_rect(x + 8, y, 2, 7, c);
    cv_rect(x + 2, y + 5, 8, 2, c);
    cv_rect(x + 2, y + 3, 1, 6, c);
    cv_rect(x + 1, y + 4, 1, 4, c);
    cv_rect(x, y + 5, 1, 2, c);
}
static void glyph_menu(int32_t x, int32_t y, uint16_t c)   /* a list to open: an arrow, 12 by 9 */
{
    cv_rect(x, y + 4, 11, 2, c);
    for (int j = 0; j < 4; j++)
        cv_rect(x + 8 + j, y + 1 + j, 1, 8 - 2 * j, c);
}
static void glyph_pick(int32_t x, int32_t y, uint16_t c)   /* ALGORITHM's: a triangle each way, 12 by 7 */
{
    for (int j = 0; j < 4; j++) {
        cv_rect(x + 3 - j, y + j, 1, 7 - 2 * j, c);
        cv_rect(x + 8 + j, y + j, 1, 7 - 2 * j, c);
    }
}
static void glyph_switch(int32_t x, int32_t y, int on, int c, int b)   /* on or off: 14 by 9, filled with its knob to the
                                                  * right, or an outline with it to the left */
{
    ui_r(x, y, 14, HRC(9, 4, c));
    if (!on)
        ui_r(x + 1, y + 1, 12, HRC(7, 3, b));
    ui_r(x + (on ? 7 : 2), y + 2, 5, HRC(5, 2, on ? b : c));
}
#define LIST_Y HDR_H
#define LIST_H (FOOT_Y - LIST_Y)
#define LIST_VIS (LIST_H - 1)                        /* (the rows start 1 px down) */
static int list_rh(int i) { return lst.row[i].kind == LK_HEAD ? LIST_HH : LIST_RH; }
static int list_span(int a, int b)                /* rows a..b's height */
{
    int h = 0;
    for (int i = a; i <= b && i < lst.n; i++)
        h += list_rh(i);
    return h;
}
/* the row picked in view, with its section's name when it is the first of a section; open: from its section's
 * name, the list filling the screen (as far up as there is room) */
static void list_scroll(int open)
{
    int s = lst.sel, t = lst.top;
    if (open || t > s)
        t = s;
    if (t == s && s && lst.row[s - 1].kind == LK_HEAD)
        t--;
    if (open)
        while (t > 0 && list_span(t - 1, lst.n - 1) <= LIST_VIS)
            t--;
    while (t < s && list_span(t, s) > LIST_VIS)
        t++;
    lst.top = (uint8_t)t;
}
/* A list row fits the existing 40-row canvas. Draw it once, without replaying
 * the list or decoding text outside the strip. Coordinates within the row start at zero. */
static void list_paint_row(int i)
{
    int32_t y = 0;
    int32_t ty = cap_y(y, LIST_RH - 1, &FONT_S) - 1;   /* (descenders clear the foot) */
    int on = i == lst.sel, k = lst.row[i].kind;
    const char *v = lst.row[i].val;
    const int no = (k == LK_ACTION && lst.row[i].id == A_EFFECT && v[0] == 'n') || lst.row[i].off;   /* (an effect
                                                  * with no memory where the slot is, a row not usable now: dimmed, and
                                                  * SEL refuses it) */
    uint16_t fg = on ? K_BG : no ? K_DIM : K_TEXT;
    const text_t rname = lst.row[i].name;
    if (k == LK_HEAD) {                          /* a section's name: small, a rule after it */
        int32_t e = ui_t(4, cap_y(y, LIST_HH, &FONT_XS) - 1, rname, FSPEC(FT_XS, AL_L, CK_DIM));
        if (e + 6 < 232)
            ui_r(e + 6, y + LIST_HH / 2, 232 - (e + 6), HRC(1, 0, CK_FAINT));
        return;
    }
    if (k == LK_NOTE) {
        ui_t(8, ty, rname, FSPEC(FT_S, AL_L, CK_DIM));
        return;
    }
    cv_round(0, y, 232, LIST_RH - 1, 5, on ? K_TEXT : K_PANEL);
    {   /* every row alike: its name regular, in capitals; its value bold; at the right ↵ where SEL carries it out
         * (an action, a choice), a triangle each way where ALGORITHM changes it at once and SEL does nothing (a
         * setting, a knob), a switch where it is on or off and SEL flips it, an arrow where SEL opens a list */
        char nm[24];
        int now = k == LK_KNOB || (k == LK_PICK && pick_sets(lst.row[i].id));
        const int32_t gy = y + (LIST_RH - 1 - 9) / 2;
        int32_t ne, room, w;
        s_cat_n(nm, rname, sizeof nm);
        upcase(nm);
        ne = cv_text(8, ty, &FONT_S, nm, fg);
        room = 208 - (ne + 6);
        if (*v && room > 8) {                    /* (too long bold: regular, then 15 px, then cut) */
            const felucca_font_t *vf = text_w(&FONT_B, v) <= room ? &FONT_B : text_w(&FONT_S, v) <= room ? &FONT_S
                                     : text_w(&LFONT_S, v) <= room ? &LFONT_S : &LFONT_XS;
            w = text_w(vf, v);
            text_fit(208 - (w < room ? w : room), vf != &FONT_B && vf != &FONT_S ? cap_y(y, LIST_RH - 1, vf) - 1
                                                  : ty - (LARGE && vf == &FONT_B),   /* (large: its descenders clear) */
                     vf, v, room, fg);
        }
        if (no)
            ;
        else if (row_opens(i))
            glyph_menu(214, gy, fg);
        else if (lst.row[i].two)
            glyph_switch(214, gy, lst.row[i].two == 2, on ? CK_BG : CK_TEXT, on ? CK_TEXT : CK_PANEL);
        else if (now)
            glyph_pick(214, gy + 1, fg);
        else
            glyph_enter(214, gy, fg);
    }
}
/* The scrollbar crosses row boundaries; every changed rectangle repaints its own slice. */
static void list_paint_scroll(int32_t y, int32_t all, int32_t by, int32_t bh)
{
    if (all > LIST_VIS) {
        ui_r(236, 1 - y, 4, HRC(LIST_VIS - 2, 2, CK_PANEL));
        ui_r(236, 1 + by - y, 4, HRC(bh, 2, CK_FAINT));
    }
}
#ifdef PLAT_HOST
static uint32_t list_full_frames, list_partial_frames, list_rows_painted, list_pixels;
#endif
static void list_clear(int32_t y, int32_t h, int32_t all, int32_t by, int32_t bh)
{
    const int32_t rows = CV_MAX / 480u;            /* (half the canvas: drawn while the rows before are sent) */
    while (h > 0) {
        int32_t n = h < rows ? h : rows;
        cv_begin(240, (uint32_t)n, K_BG);
        list_paint_scroll(y, all, by, bh);
        cv_blit(0, LIST_Y + y);
#ifdef PLAT_HOST
        list_pixels += 240u * (uint32_t)n;
#endif
        y += n;
        h -= n;
    }
}
static struct {
    uint32_t sig, geometry, row[LIST_ROWS];
} list_ink;
/* the list's readout (app_log's "list" lines; the read clears it): the full redraws and the moves since the last read,
 * and of the full ones, us: the canvases' starts within it (cv_begin: the wait for a transfer still reading that part of
 * the canvas, then the clear), the rows' drawing; and every frame's list_build, us (its sum and the frames, for a mean).
 * The whole redraw, to its last transfer's start, is lcd.c's to time (lcd_mark): the rows wait in its queue */
static uint32_t list_t_full, list_t_part, list_t_begin, list_t_paint, list_t_build, list_t_frames,
    list_t_send, list_t_hash;
static void list_begin_t(uint32_t h, uint32_t *acc)   /* cv_begin for a row's canvas, its time into *acc */
{
    uint32_t t = plat_ticks24();
    cv_begin(240, h, K_BG);
    *acc += plat_ticks24() - t;
}
/* the list built again at most every LIST_EVERY frames while no input came (a value MIDI or the radio changed shows that
 * much later, ~66 ms): building it is a few hundred us a frame, and while a song plays the screen has a tenth of core 0
 * (the drawing made cheap). An input, or a draw asked for (ui.sig[1] forgotten), builds it at once */
#define LIST_EVERY 4u
static uint32_t list_in_n, list_built_f;
static void draw_list(void)
{
    uint32_t rh[LIST_ROWS], h, geometry, t0 = plat_ticks24(), tb = 0, tp = 0, ts = 0, th, t;
    int32_t y = 1, all, by = 0, bh = 0;
    int full;
    /* Build and hash once for this frame, before any LCD transfer. Changes to row
     * heights or the viewport invalidate everything; content/highlight changes
     * only invalidate their rows. A forgotten page signature also forces a full draw. */
    list_t_frames++;                                 /* (the readout's build: a frame's mean, the frames not built 0) */
    if (ui.sig[1] && ui.sig[1] == list_ink.sig && ui.in_n == list_in_n && ui.frame - list_built_f < LIST_EVERY) {
        ui.sig[2] = ui.sig[3] = 0;
        return;                                      /* (no input, drawn, built lately: as it is) */
    }
    list_in_n = ui.in_n;
    list_built_f = ui.frame;
    list_build();
    th = plat_ticks24();
    list_t_build += (th - t0) / PLAT_TICKS_PER_US;
    geometry = hash_u(hash_u(2166136261u, 0x4Cu), lst.top | (uint32_t)lst.n << 8);
    geometry = hash_u(geometry, (uint32_t)LIST_Y | (uint32_t)LIST_H << 8 | (uint32_t)LARGE << 24);
    geometry = hash_u(geometry, (uint32_t)ui.page | (uint32_t)sel_trk() << 8 | (uint32_t)lst.bt << 16 | (uint32_t)lst.sub << 24);
    geometry = hash_u(geometry, K_BG | (uint32_t)K_TEXT << 16);
    geometry = hash_u(geometry, K_PANEL | (uint32_t)K_DIM << 16);
    geometry = hash_u(geometry, K_FAINT);
    for (uint32_t i = 0; i < lst.n; i++) {
        geometry = hash_u(geometry, lst.row[i].kind);
        rh[i] = hash_u(2166136261u, lst.row[i].kind | (uint32_t)lst.row[i].id << 4 |
                      (uint32_t)(i == lst.sel) << 16 | (uint32_t)lst.row[i].off << 17);
        rh[i] = hash_s(hash_s(rh[i], lst.row[i].name), lst.row[i].val);
    }
    h = geometry;
    for (uint32_t i = 0; i < lst.n; i++)
        h = hash_u(h, rh[i]);
    ui.sig[2] = ui.sig[3] = 0;
    if (h == ui.sig[1])
        return;
    th = plat_ticks24() - th;                        /* (the rows' hashes, this frame's) */
    full = !ui.sig[1] || ui.sig[1] != list_ink.sig || geometry != list_ink.geometry;
#ifdef PLAT_HOST
    if (getenv("LOOM_LIST_FULL"))                /* regression oracle: same layout, repaint every visible row */
        full = 1;
    if (full) list_full_frames++; else list_partial_frames++;
#endif
    all = list_span(0, lst.n - 1);
    if (all > LIST_VIS) {
        int32_t th = LIST_VIS - 2;
        bh = th * LIST_VIS / all;
        by = lst.top ? th * list_span(0, lst.top - 1) / all : 0;
    }
    if (full)
        list_clear(0, 1, all, by, bh);
    for (int i = lst.top; i < lst.n && y - 1 + list_rh(i) <= LIST_VIS; i++) {
        int32_t height = list_rh(i);
        if (full || rh[i] != list_ink.row[i]) {
            list_begin_t((uint32_t)height, &tb);
            t = plat_ticks24();
            list_paint_row(i);
            list_paint_scroll(y, all, by, bh);
            tp += plat_ticks24() - t;
            t = plat_ticks24();
            cv_blit(0, LIST_Y + y);
            ts += plat_ticks24() - t;
#ifdef PLAT_HOST
            list_rows_painted++;
            list_pixels += 240u * (uint32_t)height;
#endif
        }
        y += height;
    }
    if (full && y < LIST_H)
        list_clear(y, LIST_H - y, all, by, bh);
    for (uint32_t i = 0; i < lst.n; i++)
        list_ink.row[i] = rh[i];
    list_ink.geometry = geometry;
    list_ink.sig = ui.sig[1] = h;
    if (full) {
        lcd_mark(t0);
        list_t_full++;
        list_t_begin += tb / PLAT_TICKS_PER_US;
        list_t_paint += tp / PLAT_TICKS_PER_US;
        list_t_send += ts / PLAT_TICKS_PER_US;
        list_t_hash += th / PLAT_TICKS_PER_US;
    } else
        list_t_part++;
}
