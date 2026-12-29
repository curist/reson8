/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal. Its text drawing (loom_glyph, loom_text_w, loom_text_box, loom_text's blending)
 * is fm1-base's device/gfx.c, Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments, under MPL-2.0
 * as there (felucca-bsp#4) */
/* LOOM-8's drawing over fm1-base's canvas (base/device/gfx.c: cv_px, cv_begin, cv_rect, cv_blit, the palette):
 * its own fonts in a compact format (each glyph its ink box only, XS/S/B stored decoded for drawing without a Huffman
 * walk, the big faces Huffman-coded: tools/gen_font.py, a third of fm1-base's), anti-aliased lines and dots, and
 * on the host the layout audit (GFX_AUDIT). Included first by app.c; from its end on, the app's FONT_*, cv_text,
 * text_w, draw_text_box, cv_begin and cv_line are these (the platform's own screens, compiled before the app, keep
 * fm1-base's). */
typedef struct {               /* proportional, see tools/gen_font.py */
    uint8_t h;
    uint8_t pad;               /* bitmap starts this many pixels left of the pen */
    uint8_t first, last;
    const uint8_t *adv;        /* advance per glyph */
    const uint16_t *ink;       /* a face of plain alphas (XS, S, B): the ink box per glyph in 16 bits (loom_ink); 0: Huffman-
                                * coded alphas (M, L) */
    const uint8_t (*box)[4];   /* M's and L's: ink box per glyph: x (from FONT_PAD left of the pen), y, w, h */
    const uint16_t *off;       /* byte offset of each glyph's alphas; with ink, of every 8th's */
    const uint8_t *data;       /* B, M and L are whole in the resource region: these five are 0 until loom_bigface finds it */
} loom_font_t;
#include "loom_font.h"
/* B, M and L are in the resource region (instruments.c instr_bigface; upstream LOOM 4dbbc8f1's LFL1). While it lacks them
 * FONT_B, FONT_M and FONT_L are S, no wider in the same places, so nothing measures or draws with LFONT_B, LFONT_M or
 * LFONT_L but through those. loom_bigface (app.c res_load) sets them at the splash and whenever the screen starts again
 * (a resource write runs app_ui_init) */

/* (local fork, rated-320) a canvas taller than the strip (app.h APP_CANVAS_PX: 40
 * rows, the pool's rest is RAM code) is drawn in bands. Inside gfx_bands every canvas taller than the strip is, in
 * pass k, its rows k * rows .. (k + 1) * rows - 1: the drawing lands there (cv_oy, the clip), the rest is clipped,
 * cv_blit sends those rows; gfx_bands runs the draw again until each tall canvas is whole */
static uint8_t bd_on, bd_k, bd_n;                    /* banding; this pass; the passes the tallest canvas needs */
static uint32_t bd_h;                                /* the canvas begun: its whole height if banded, else 0 */
#if defined PLAT_HOST && !defined PLAT_WEB
#define GFX_AUDIT 1                                  /* the layout audit: LAYOUT lines on stdout (host.c counts them) */
#endif
#ifdef GFX_AUDIT
/* host only: the layout audit. Within one canvas, a label's ink must stay inside the canvas (and its band),
 * must not touch another label's ink, and must not cross the edge of a rounded box (wholly in or wholly out).
 * Findings print once each as "LAYOUT ..." with where the app is (gfx_audit_where, the host's). */
static const char *gfx_audit_where(void);
typedef struct { int32_t x0, y0, x1, y1; char s[24]; } ga_box_t;
static ga_box_t ga_txt[96], ga_rnd[160];
static uint32_t ga_ntxt, ga_nrnd, ga_seen[512], ga_nseen, ga_findings;
static int32_t ga_margin;                            /* LOOM_MARGIN=N (host.c): labels N px apart, and from boxes' edges */
static void ga_reset(void) { ga_ntxt = ga_nrnd = 0; }
static void ga_report(const char *what, const char *a, const char *b, int32_t x, int32_t y)
{
    uint32_t h = 2166136261u;
    const char *w = gfx_audit_where(), *q;
    for (q = what; *q; q++) h = (h ^ (uint8_t)*q) * 16777619u;
    for (q = a; *q; q++) h = (h ^ (uint8_t)*q) * 16777619u;
    for (q = b; *q; q++) h = (h ^ (uint8_t)*q) * 16777619u;
    for (q = w; *q; q++) h = (h ^ (uint8_t)*q) * 16777619u;
    for (uint32_t i = 0; i < ga_nseen; i++)
        if (ga_seen[i] == h)
            return;
    if (ga_nseen < 512)
        ga_seen[ga_nseen++] = h;
    ga_findings++;
    printf("LAYOUT %s: \"%s\"%s%s%s at %d,%d (%s)\n", what, a, *b ? " / \"" : "", b, *b ? "\"" : "", (int)x, (int)y, w);
}
static void ga_text(const char *s, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int clipped)
{
    ga_box_t *t;
    uint32_t i;
    if (x1 < x0 || bd_k)
        return;                                      /* no ink (spaces); a banded canvas: its first pass audits it */
    if (clipped)
        ga_report("CLIPPED", s, "", x0, y0);
    for (i = 0; i < ga_ntxt; i++) {
        ga_box_t *o = &ga_txt[i];
        if (x0 <= o->x1 && o->x0 <= x1 && y0 <= o->y1 && o->y0 <= y1) {
            if (!(x0 == o->x0 + 1 && y0 == o->y0 && x1 == o->x1 + 1 && !strncmp(s, o->s, sizeof o->s - 1u)))   /* (bold: twice, a pixel apart) */
                ga_report("OVERLAP", s, o->s, x0, y0);
        } else if (ga_margin && x0 <= o->x1 + ga_margin && o->x0 <= x1 + ga_margin && y0 <= o->y1 + ga_margin &&
                 o->y0 <= y1 + ga_margin)
            ga_report("TOO CLOSE", s, o->s, x0, y0);   /* (LOOM_MARGIN=N: closer than N px to another label) */
    }
    for (i = 0; i < ga_nrnd; i++) {
        ga_box_t *r = &ga_rnd[i];
        int inside = x0 >= r->x0 && x1 <= r->x1 && y0 >= r->y0 && y1 <= r->y1;
        int apart = x1 < r->x0 || x0 > r->x1 || y1 < r->y0 || y0 > r->y1;
        if (!inside && !apart)
            ga_report("CROSSES A BOX EDGE", s, "", x0, y0);
        else if (inside && (x0 < r->x0 + 1 || x1 > r->x1 - 1 || y0 < r->y0 + 1 || y1 > r->y1 - 1)
                 && (r->x1 - r->x0 > 16 || r->y1 - r->y0 > 16))   /* (a tiny chip may hug its label) */
        {
            char bx[40];
            snprintf(bx, sizeof bx, "ink %d..%d,%d..%d box %d..%d,%d..%d", (int)x0, (int)x1, (int)y0, (int)y1, (int)r->x0,
                     (int)r->x1, (int)r->y0, (int)r->y1);
            ga_report("TOUCHES A BOX EDGE", s, bx, x0, y0);
        }
    }
    if (ga_ntxt < 96) {
        t = &ga_txt[ga_ntxt++];
        t->x0 = x0, t->y0 = y0, t->x1 = x1, t->y1 = y1;
        for (i = 0; i < sizeof t->s - 1u && s[i]; i++)
            t->s[i] = s[i];
        t->s[i] = 0;
    }
}
static void gfx_audit_box(int32_t x, int32_t y, int32_t w, int32_t h)
{
    if (ga_nrnd < 160 && w > 0 && h > 0 && !bd_k) {
        ga_box_t *r = &ga_rnd[ga_nrnd++];
        r->x0 = x + cv_ox, r->y0 = y + cv_oy, r->x1 = x + cv_ox + w - 1, r->y1 = y + cv_oy + h - 1, r->s[0] = 0;
        for (uint32_t i = 0; i < ga_ntxt; i++) {     /* a box drawn after a label: over it, or (LOOM_MARGIN) close */
            const ga_box_t *t = &ga_txt[i];
            int inside = t->x0 >= r->x0 && t->x1 <= r->x1 && t->y0 >= r->y0 && t->y1 <= r->y1;
            int apart = t->x1 < r->x0 || t->x0 > r->x1 || t->y1 < r->y0 || t->y0 > r->y1;
            int near = t->x1 + ga_margin < r->x0 || t->x0 - ga_margin > r->x1 || t->y1 + ga_margin < r->y0 ||
                       t->y0 - ga_margin > r->y1;
            if (!inside && !apart)
                ga_report("BOX OVER A LABEL", t->s, "", t->x0, t->y0);
            else if (apart && !near && ga_margin && (r->x1 - r->x0 > 3 && r->y1 - r->y0 > 3))
                ga_report("TOO CLOSE TO A BOX", t->s, "", t->x0, t->y0);
        }
    }
}
#endif

static void loom_begin(uint32_t w, uint32_t h, uint16_t bg)   /* fm1-base's cv_begin, and a new canvas to audit */
{
    uint32_t rows = CV_MAX / w;
    bd_h = 0;
    if (bd_on && h > rows) {                         /* a band of it: this pass's rows */
        uint32_t n = (h + rows - 1) / rows;
        if (n > bd_n)
            bd_n = (uint8_t)n;
        bd_h = h;
        cv_begin(w, rows, bg);
        cv_oy = -(int32_t)(bd_k * rows);
    } else {
        cv_begin(w, h, bg);
    }
#ifdef GFX_AUDIT
    ga_reset();
#endif
}

/* colour c over the pixel at a/256 (anti-aliased drawing) */
static void cv_blend(int32_t x, int32_t y, uint16_t c, uint32_t a)
{
    uint32_t bg, r, g, b;
    x += cv_ox;
    y += cv_oy;
    if ((uint32_t)x >= cv_w || y < cv_y0 || y >= cv_y1 || !a)
        return;
    if (a >= 256u) {
        cv_px[(uint32_t)y * cv_w + (uint32_t)x] = swap16(c);
        return;
    }
    bg = swap16(cv_px[(uint32_t)y * cv_w + (uint32_t)x]);
    r = ((c >> 11) * a + (bg >> 11) * (256u - a)) >> 8;
    g = ((c >> 5 & 63u) * a + (bg >> 5 & 63u) * (256u - a)) >> 8;
    b = ((c & 31u) * a + (bg & 31u) * (256u - a)) >> 8;
    cv_px[(uint32_t)y * cv_w + (uint32_t)x] = swap16((uint16_t)(r << 11 | g << 5 | b));
}

static int32_t f_floor(float v) { int32_t i = (int32_t)v; return v < (float)i ? i - 1 : i; }
static float f_abs(float v) { return v < 0.0f ? -v : v; }
static float f_sqrt1(float v)                   /* sqrt for v >= 1 (Newton, a few steps: line slopes) */
{
    float r = v < 2.0f ? 1.2f : v * 0.5f;
    for (int i = 0; i < 6; i++)
        r = 0.5f * (r + v / r);
    return r;
}

/* an anti-aliased line w pixels wide between sub-pixel points: along its long axis, each step lights the few
 * pixels across it by their distance from the line. The long axis is half-open: the line's own end (whichever way it
 * runs) is the next segment's first, so a polyline of short segments blends each pixel once. end_only: just that end
 * column (a polyline turning from one long axis to the other draws it: the next segment, walking the other axis, would
 * leave a notch there). Returns 1 if it walked y. */
static int cv_line_ex(float x0, float y0, float x1, float y1, uint16_t c, float w, int end_only)
{
    float dx = x1 - x0, dy = y1 - y0, hw = w * 0.5f;
    int steep = f_abs(dy) > f_abs(dx), back = 0;
    float k, cs, reach;
    int32_t a, e, from, to;
    if (steep) {                                 /* walk y: swap the axes */
        float t;
        t = x0, x0 = y0, y0 = t;
        t = x1, x1 = y1, y1 = t;
        t = dx, dx = dy, dy = t;
    }
    if (dx < 0.0f) {                             /* walk it forwards (its end is then the first column) */
        float t;
        t = x0, x0 = x1, x1 = t;
        t = y0, y0 = y1, y1 = t;
        dx = -dx, dy = -dy;
        back = 1;
    }
    k = dx > 1e-4f ? dy / dx : 0.0f;
    cs = 1.0f / f_sqrt1(1.0f + k * k);           /* across the line, per pixel of the short axis */
    reach = (hw + 1.0f) / cs;
    a = f_floor(x0 + 0.5f);
    e = f_floor(x1 + 0.5f);
    if (e == a)
        e = a + 1;
    from = back ? a + 1 : a;                     /* [start, end): the end column left out */
    to = back ? e : e - 1;
    if (end_only)
        from = to = back ? a : e;
    for (int32_t i = from; i <= to; i++) {
        float yc = y0 + ((float)i - x0) * k;
        int32_t j0 = f_floor(yc - reach), j1 = f_floor(yc + reach) + 1;
        for (int32_t j = j0; j <= j1; j++) {
            float cov = hw + 0.5f - f_abs((float)j - yc) * cs;
            if (cov <= 0.0f)
                continue;
            if (cov > 1.0f)
                cov = 1.0f;
            if (steep)
                cv_blend(j, i, c, (uint32_t)(cov * 256.0f));
            else
                cv_blend(i, j, c, (uint32_t)(cov * 256.0f));
        }
    }
    return steep;
}
static void cv_linef(float x0, float y0, float x1, float y1, uint16_t c, float w)
{
    cv_line_ex(x0, y0, x1, y1, c, w, 0);
}

/* a soft round dot of radius r at a sub-pixel point */
static void cv_dotf(float x, float y, float r, uint16_t c)
{
    int32_t x0 = f_floor(x - r - 1.0f), x1 = f_floor(x + r + 1.0f), y0 = f_floor(y - r - 1.0f), y1 = f_floor(y + r + 1.0f);
    for (int32_t j = y0; j <= y1; j++)
        for (int32_t i = x0; i <= x1; i++) {
            float ddx = (float)i - x, ddy = (float)j - y, d2 = ddx * ddx + ddy * ddy, cov;
            if (d2 > (r + 1.0f) * (r + 1.0f))
                continue;
            cov = r + 0.5f - (d2 > 1.0f ? f_sqrt1(d2) : d2);
            if (cov > 0.0f)
                cv_blend(i, j, c, cov >= 1.0f ? 256u : (uint32_t)(cov * 256.0f));
        }
}

/* the integer line: anti-aliased, a little over a pixel wide */
static void loom_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c)
{
    cv_linef((float)x0, (float)y0, (float)x1, (float)y1, c, 1.5f);
}

/* glyph index of a character: lower case folds to upper case when the font
 * has none, anything missing (and C1 controls) draws as '?' */
static uint32_t loom_glyph(const loom_font_t *f, uint32_t ch)
{
    if (ch >= 'a' && ch <= 'z' && f->last < 'a')
        ch -= 32u;
    if (ch < f->first || ch > f->last || (ch >= 127u && ch < 160u))
        ch = '?';
    return ch - f->first;
}

/* a glyph of a plain face: its ink box (gen_font.py ink_word) into bx, and its alphas' offset (every 8th's is stored; from
 * there on each glyph takes its box's pixels, two to a byte) */
static uint32_t loom_ink(const loom_font_t *f, uint32_t gi, uint8_t *bx)
{
    uint32_t at = f->off[gi >> 3], b;
    for (uint32_t k = gi & ~7u;; k++) {
        b = f->ink[k];
        bx[2] = b >> 6 & 15u;
        bx[3] = (uint8_t)(b >> 10);
        if (k == gi)
            break;
        at += (bx[2] * bx[3] + 1u) >> 1;
    }
    bx[0] = b & 3u;
    bx[1] = b >> 2 & 15u;
    return at;
}

/* the next alpha of a Huffman-coded glyph (gen_font.py huff_face): t the code for the alpha before (the counts of
 * each length 1..12, then the alphas in code order), d the face's data, *bit the next bit's index */
static uint32_t loom_alpha(const uint8_t *t, const uint8_t *d, uint32_t *bit)
{
    uint32_t len, code = 0, first = 0, at = 0;
    for (len = 0; len < 12u; len++) {
        uint32_t n = t[len];
        code |= (uint32_t)(d[*bit >> 3] >> (7u - (*bit & 7u))) & 1u;
        ++*bit;
        if (code - first < n)
            return t[12u + at + code - first];
        at += n;
        first = (first + n) << 1;
        code <<= 1;
    }
    return 0;
}

/* (RESON-8) the small faces (XS, S and B: the lists' and most labels') are stored decoded in flash
 * (tools/gen_font.py): each glyph's alphas row by row, two to a byte, from its own byte. Drawn from flash, every pixel
 * of a Huffman-coded glyph was a walk down the code (loom_alpha, up to 12 steps a pixel, every time it is drawn): the
 * drawing's largest cost, and while a song plays the screen has about a tenth of core 0 (the
 * drawing made cheap). The generator writes the same alphas, so the pixels are as before, and no RAM copy is needed.
 * M and L (the big numbers) stay Huffman-coded and decode as they draw. */
/* x / 15 for x <= 63 * 15 (a blend's channel), exactly: 4370 / 65536 is 1/15 to within 0.0214 %, under a fifteenth's
 * fraction for every x up to 945 (checked whole) */
#define DIV15(x) (((x) * 4370u) >> 16)

/* text in colour c, each pixel's coverage blended over what is already on the canvas (an
 * anti-aliased face on a coloured box gets no dark fringe); returns the end x */
static int32_t loom_track;                           /* letters this much closer (a label a few pixels too wide: 1) */
static int32_t loom_text_s(int32_t x, int32_t y, const loom_font_t *f, const char *s, uint16_t c)
{
    uint32_t r = c >> 11, g = (c >> 5) & 63u, b = c & 31u, mbg = 1u << 16, mset = 0;   /* (mbg: no background yet, past any pixel) */
    const uint16_t ink = swap16(c);
    uint16_t mval[16];                               /* (a blend over the last background, by alpha: text is on panels) */
#ifdef GFX_AUDIT
    const char *s0 = s;
    int32_t ix0 = 1 << 20, iy0 = 1 << 20, ix1 = -(1 << 20), iy1 = -(1 << 20), clip = 0, shown = 0;
#endif
    const uint8_t *const fdata = f->data;
    if (!fdata) {                                    /* (without the region FONT_B, FONT_M and FONT_L are never these) */
#ifdef GFX_AUDIT
        ga_report("NO GLYPHS FOR", s, "", x, y + cv_oy);
#endif
        return x;
    }
    for (; *s; s++) {
        uint32_t gi = loom_glyph(f, (uint8_t)*s), gx, gy, w, bh, nib, a = 0, k = 0;
        uint8_t ib[4];
        const uint8_t *bx = f->ink ? ib : f->box[gi], *gc = f->ink ? fdata + loom_ink(f, gi, ib) : 0;
        int32_t x0 = x + cv_ox - f->pad + bx[0], y0 = y + bx[1] + cv_oy;
        w = bx[2];
        bh = bx[3];
        if (gc) {                                    /* plain: clipped once, its pixels read in place */
            int32_t gx0 = x0 < 0 ? -x0 : 0, gx1 = x0 + (int32_t)w > (int32_t)cv_w ? (int32_t)cv_w - x0 : (int32_t)w;
            int32_t gy0 = y0 < cv_y0 ? cv_y0 - y0 : 0, gy1 = y0 + (int32_t)bh > cv_y1 ? cv_y1 - y0 : (int32_t)bh;
#ifdef GFX_AUDIT
            for (gy = 0; gy < bh; gy++)              /* (the audit's ink box: every pixel, the clipped ones too) */
                for (gx = 0; gx < w; gx++) {
                    int32_t px = x0 + (int32_t)gx, py = y0 + (int32_t)gy;
                    k = gy * w + gx;
                    a = k & 1u ? gc[k >> 1] & 15u : gc[k >> 1] >> 4;
                    if (a >= 4u) {
                        if (px < ix0) ix0 = px;
                        if (px > ix1) ix1 = px;
                        if (py < iy0) iy0 = py;
                        if (py > iy1) iy1 = py;
                        if ((uint32_t)px >= cv_w || py < cv_y0 || py >= (bd_h ? (int32_t)bd_h : cv_y1))
                            clip = 1;
                        else
                            shown = 1;
                    }
                }
#endif
            for (int32_t yy = gy0; yy < gy1; yy++) {
                const int32_t at = (y0 + yy) * (int32_t)cv_w + x0;
                for (int32_t xx = gx0; xx < gx1; xx++) {
                    uint16_t *q;
                    k = (uint32_t)(yy * (int32_t)w + xx);
                    a = k & 1u ? gc[k >> 1] & 15u : gc[k >> 1] >> 4;
                    if (!a)
                        continue;
                    q = cv_px + at + xx;
                    if (a == 15u) {
                        *q = ink;
                        continue;
                    }
                    if (*q != mbg) {                 /* (another background: the blends over it anew) */
                        mbg = *q;
                        mset = 0;
                    }
                    if (!(mset >> a & 1u)) {
                        uint32_t bg = swap16(*q), br = bg >> 11, bgg = (bg >> 5) & 63u, bb = bg & 31u;
                        uint32_t nr = DIV15(r * a + br * (15u - a)), ng = DIV15(g * a + bgg * (15u - a)),
                                 nb = DIV15(b * a + bb * (15u - a));
                        mval[a] = swap16((nr << 11) | (ng << 5) | nb);
                        mset |= 1u << a;
                    }
                    *q = mval[a];
                }
            }
            x += f->adv[gi] - (s[1] ? loom_track : 0);
            continue;
        }
#ifndef GFX_AUDIT
        if (x0 >= (int32_t)cv_w || x0 + (int32_t)w <= 0 || y0 >= cv_y1 || y0 + (int32_t)bh <= cv_y0) {
            x += f->adv[gi] - (s[1] ? loom_track : 0);
            continue;                                /* (wholly outside: a band's pass need not decode it -- each glyph's
                                                      * code starts at its own) */
        }
#endif
        nib = (uint32_t)f->off[gi] * 8u;             /* (Huffman: the code for the alpha before; bits from the glyph's) */
        for (gy = 0; gy < bh; gy++)
            for (gx = 0; gx < w; gx++) {
                int32_t px = x0 + (int32_t)gx, py = y0 + (int32_t)gy;
                a = loom_alpha(fdata + 28u * (a == 0 ? 0u : a == 15u ? 1u : 2u), fdata, &nib);
#ifdef GFX_AUDIT
                if (a >= 4u) {                       /* ink that shows (the faintest edge pixels aside) */
                    if (px < ix0) ix0 = px;
                    if (px > ix1) ix1 = px;
                    if (py < iy0) iy0 = py;
                    if (py > iy1) iy1 = py;
                    if ((uint32_t)px >= cv_w || py < cv_y0 || py >= (bd_h ? (int32_t)bd_h : cv_y1))
                        clip = 1;                    /* (banded: the whole canvas's rows, the first pass's) */
                    else
                        shown = 1;
                }
#endif
                if (!a || (uint32_t)px >= cv_w || py < cv_y0 || py >= cv_y1)
                    continue;
                if (a == 15u) {
                    cv_px[(uint32_t)py * cv_w + (uint32_t)px] = swap16(c);
                } else {
                    uint32_t bg = swap16(cv_px[(uint32_t)py * cv_w + (uint32_t)px]);
                    uint32_t br = bg >> 11, bgg = (bg >> 5) & 63u, bb = bg & 31u;
                    uint32_t nr = DIV15(r * a + br * (15u - a)), ng = DIV15(g * a + bgg * (15u - a)),
                             nb = DIV15(b * a + bb * (15u - a));
                    cv_px[(uint32_t)py * cv_w + (uint32_t)px] = swap16((nr << 11) | (ng << 5) | nb);
                }
            }
        x += f->adv[gi] - (s[1] ? loom_track : 0);
    }
#ifdef GFX_AUDIT
    if (shown)                                       /* (wholly outside: a list's hidden rows, not drawn) */
        ga_text(s0, ix0, iy0, ix1, iy1, clip);
#endif
    return x;
}
/* the same of a text packed or plain (a crash's screen, on the interrupt's stack, calls the one above) */
static __attribute__((noinline)) int32_t loom_text(int32_t x, int32_t y, const loom_font_t *f, text_in t, uint16_t c)
{
    char u[TXT_MAX];
    return loom_text_s(x, y, f, txt(t, u), c);
}

static int32_t loom_text_w_s(const loom_font_t *f, const char *s)
{
    int32_t w = 0;
    for (; *s; s++)
        w += f->adv[loom_glyph(f, (uint8_t)*s)] - (s[1] ? loom_track : 0);
    return w;
}
static __attribute__((noinline)) int32_t loom_text_w(const loom_font_t *f, text_in t)
{
    char u[TXT_MAX];
    return loom_text_w_s(f, txt(t, u));
}

static void loom_blit(uint32_t x, uint32_t y)        /* fm1-base's cv_blit; a banded canvas: this pass's rows */
{
    uint32_t r0 = bd_k * cv_h;
    if (!bd_h)
        cv_blit(x, y);
    else if (r0 < bd_h)
        lcd_blit(x, y + r0, cv_w, bd_h - r0 < cv_h ? bd_h - r0 : cv_h, cv_px);
}

static void loom_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)   /* fm1-base's lcd_fill: once */
{
    if (!bd_k)                                       /* (a band's further pass: over what the first drew) */
        lcd_fill(x, y, w, h, c);
}
/* draw: once, then again for each further band its tall canvases need; sig[n]: the draw's signatures (it skips
 * what it drew already, ui.sig), each pass from the first's, the first's kept after (0: none). A pass that saw
 * another signature saw the state change meanwhile (a hit's flash, the playhead): its bands may not match, so that
 * region is drawn again whole at the next frame (its signature forgotten) */
#ifdef PLAT_HOST
static void (*gfx_mid_draw)(void);                  /* the host's stand-in for the render writing between the passes
                                                     * (host.c bandstep) */
#endif
/* the banded draws' readout (app_log's "bands" lines; the read clears it), per region (GB_MAIN the page's main area,
 * GB_KNOBS the knobs' row; the splash is not counted): the draws that took more than one pass, those a later pass of
 * which saw another signature (host: expect bandsmoved, both regions), and how long after the first band reached the
 * screen the last one did (us: the longest, the sum for a mean) -- the time a change across the bands shows torn */
enum { GB_MAIN, GB_KNOBS, GB_N, GB_SPLASH = GB_N };
static uint32_t gfx_banded[GB_N], gfx_moved_rg[GB_N], gfx_spread_max[GB_N], gfx_spread_sum[GB_N];
#ifdef PLAT_HOST
static uint32_t gfx_moved;
#endif
static void gfx_bands(void (*draw)(void), uint32_t *sig, uint32_t n, int rg)
{
    uint32_t sig0[8], sig1[8], moved = 0, i, t0, us;
    if (n > 8u)
        n = 8u;
    for (i = 0; i < n; i++)
        sig0[i] = sig[i];
    bd_on = 1;
    bd_k = 0;
    bd_n = 1;
    draw();
    t0 = plat_ticks24();                             /* (the first band sent: the screen shows it from here) */
    for (i = 0; i < n; i++)
        sig1[i] = sig[i];
    for (bd_k = 1; bd_k < bd_n; bd_k++) {
        for (i = 0; i < n; i++)
            sig[i] = sig0[i];
#ifdef PLAT_HOST
        if (gfx_mid_draw)
            gfx_mid_draw();
#endif
        draw();
        for (i = 0; i < n; i++)
            if (sig[i] != sig1[i])
                moved |= 1u << i;
    }
    for (i = 0; i < n; i++)
        sig[i] = moved >> i & 1u ? 0u : sig1[i];
    if (bd_n > 1 && rg < GB_N) {
        us = (plat_ticks24() - t0) / PLAT_TICKS_PER_US;
        gfx_banded[rg]++;
        gfx_moved_rg[rg] += moved != 0;
#ifdef PLAT_HOST
        gfx_moved += moved != 0;
#endif
        gfx_spread_sum[rg] += us;
        if (us > gfx_spread_max[rg])
            gfx_spread_max[rg] = us;
    }
    bd_on = bd_k = 0;
    bd_h = 0;
}

/* one-shot: text in a box, cleared to black, blitted */
static void loom_text_box(uint32_t x, uint32_t y, uint32_t w, const loom_font_t *f, const char *s, uint16_t c, int align)
{
    int32_t tw = loom_text_w_s(f, s), tx = 0;
    loom_begin(w, f->h, C_BLACK);
    if (align == 1)
        tx = ((int32_t)w - tw) / 2;
    else if (align == 2)
        tx = (int32_t)w - tw;
    loom_text_s(tx, 0, f, s, c);
    cv_blit(x, y);
    lcd_sync();
}

/* large type (upstream's Setup > SEL > LARGE TYPE): gone from this fork (rated-320, 2026-11-03: its three faces' 15.8 KB of
 * the image went to engines since removed). loom_type keeps the regular faces whatever it is asked; the layouts that ask
 * for large type are never chosen (pages/state.c large_type) */
static const loom_font_t *lt_f[5] = {&LFONT_XS, &LFONT_S, &LFONT_S, &LFONT_S, &LFONT_S};
static void loom_bigface(const uint8_t *d)          /* the region's B, M and L, or 0: S draws for all three */
{
    for (uint32_t i = 0; i < 3u; i++) {
        loom_font_t *f = LFONT_BIG[i].f;
        lt_f[2u + i] = d ? f : &LFONT_S;
        f->data = d ? d + LFONT_BIG[i].data : 0;     /* (0: the audit reports a text drawn with it) */
        if (!d)
            continue;
        f->adv = d + LFONT_BIG[i].adv;
        f->ink = LFONT_BIG[i].plain ? (const uint16_t *)(const void *)(d + LFONT_BIG[i].boxes) : 0;
        f->box = (const uint8_t (*)[4])(d + LFONT_BIG[i].boxes);   /* (M's and L's: loom_text asks ink first) */
        f->off = (const uint16_t *)(const void *)(d + LFONT_BIG[i].off);
    }
}
/* fm1-base's own screens in LOOM-8's faces (base/device/sys_text.c, APP_SYS_TEXT): S the body, FONT_B a heading and the
 * big one (the panel's screens) */
static const loom_font_t *app_sys_face(int face) { return lt_f[face ? 2 : 1]; }   /* (SYS_S is 0) */
static int32_t app_sys_h(int face) { return app_sys_face(face)->h; }
static int32_t app_sys_w(int face, const char *s) { return loom_text_w_s(app_sys_face(face), s); }
static void app_sys_text(int32_t x, int32_t y, int face, const char *s, uint16_t c) { loom_text_s(x, y, app_sys_face(face), s, c); }
static int loom_type(int large)                      /* -> large type on: never */
{
    (void)large;
    return 0;
}

/* from here on, the app draws with these */
#define felucca_font_t loom_font_t
#define FONT_XS LFONT_XS
#define FONT_S LFONT_S
#define FONT_B (*lt_f[2])
#define FONT_M (*lt_f[3])
#define FONT_L (*lt_f[4])
#define FONT_HINT LFONT_XS                           /* (the hints: small in large type too) */
#define cv_begin loom_begin
#define cv_blit loom_blit
#define lcd_fill loom_fill
#define cv_line loom_line
#define cv_text loom_text
#define text_w loom_text_w
#define draw_text_box loom_text_box
