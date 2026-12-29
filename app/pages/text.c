/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' text.c: numbers, strings and text drawn to a width. A part of pages.c, which says the order. */

/* ---------------------------------------------------------- helpers --- */
static char *num_s(uint32_t v, char *b)
{
    char t[12];
    int n = 0;
    do {
        t[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (n)
        *b++ = t[--n];
    *b = 0;
    return b;
}
static char *num_i(int32_t v, char *b)
{
    if (v < 0) {
        *b++ = '-';
        v = -v;
    }
    return num_s((uint32_t)v, b);
}
static __attribute__((noinline)) char *s_cat(char *b, text_in t) { return s_cat_n(b, t, ~0u); }
static uint32_t hash_u(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }
static uint32_t hash_s(uint32_t h, text_in t)         /* (a packed text by its place: another place, the same text at most) */
{
    const char *s = t.s;
    if (text_packed(t.t))
        return hash_u(h, (uint32_t)NAME_OF(t.t) ^ 0xA5000000u);
    while (s && *s)
        h = hash_u(h, (uint8_t)*s++);
    return h;
}
static uint32_t s_len(text_in st)
{
    char u[TXT_MAX];
    const char *s = txt(st, u);
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}
static int s_eq(text_in at, text_in bt)
{
    char ua[TXT_MAX], ub[TXT_MAX];
    const char *a = txt(at, ua), *b = txt(bt, ub);
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}
static char *upcase(char *s)
{
    for (char *c = s; *c; c++)
        if (*c >= 'a' && *c <= 'z')
            *c = (char)(*c - 32);
    return s;
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
#include "seq/chords.h"
static text_t chord_shape_name(const uint8_t *notes, int n);
#include "bt.c"                                      /* Bluetooth audio and MIDI devices: their state, their words */
static char *note_name(int n, char *b)               /* "C4" (60), "Eb3" */
{
    char *e = s_cat(b, NOTE_NAME[(n % 12 + 12) % 12]);
    return num_i(n / 12 - 1, e);
}

/* a corner pixel's coverage (0..256) in a corner of radius r: its distance from the corner's centre. (RESON-8) Kept a
 * radius up to ROUND_KEEP, the first time it is drawn (a square root a pixel, every box, before): the same values */
#define ROUND_KEEP 8
static uint16_t round_tab[ROUND_KEEP * (ROUND_KEEP + 1) * (2 * ROUND_KEEP + 1) / 6];   /* (r = 1..8: r * r each) */
static uint8_t round_have;                           /* bit r - 1: radius r kept */
static uint32_t round_cov_at(int32_t r, int32_t i, int32_t j)
{
    float dx = (float)r - ((float)i + 0.5f), dy = (float)r - ((float)j + 0.5f), d2 = dx * dx + dy * dy;
    float cov = (float)r + 0.5f - (d2 > 1.0f ? f_sqrt1(d2) : 1.0f);
    return cov >= 1.0f ? 256u : cov <= 0.0f ? 0u : (uint32_t)(cov * 256.0f);
}
static uint32_t round_cov(int32_t r, int32_t i, int32_t j)
{
    uint16_t *t;
    if (r > ROUND_KEEP)
        return round_cov_at(r, i, j);
    t = round_tab + (r - 1) * r * (2 * r - 1) / 6;   /* (the radii below r: 1 + 4 + .. + (r - 1)^2) */
    if (!(round_have >> (r - 1) & 1u)) {
        for (int32_t jj = 0; jj < r; jj++)
            for (int32_t ii = 0; ii < r; ii++)
                t[jj * r + ii] = (uint16_t)round_cov_at(r, ii, jj);
        round_have |= (uint8_t)(1u << (r - 1));
    }
    return t[j * r + i];
}
/* a rounded box; the corners anti-aliased (each corner pixel by its distance from the corner's centre) */
static void cv_round(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t c)
{
#ifdef GFX_AUDIT
    gfx_audit_box(x, y, w, h);
#endif
    if (r > h / 2)
        r = h / 2;
    if (r > w / 2)
        r = w / 2;
    if (r < 1) {
        cv_rect(x, y, w, h, c);
        return;
    }
    cv_rect(x, y + r, w, h - 2 * r, c);
    cv_rect(x + r, y, w - 2 * r, r, c);
    cv_rect(x + r, y + h - r, w - 2 * r, r, c);
    for (int32_t j = 0; j < r; j++)
        for (int32_t i = 0; i < r; i++) {
            uint32_t a = round_cov(r, i, j);
            cv_blend(x + i, y + j, c, a);                     /* the four corners, mirrored */
            cv_blend(x + w - 1 - i, y + j, c, a);
            cv_blend(x + i, y + h - 1 - j, c, a);
            cv_blend(x + w - 1 - i, y + h - 1 - j, c, a);
        }
}
static void cv_frame(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t c, uint16_t in)
{
    cv_round(x, y, w, h, r, c);
    cv_round(x + 1, y + 1, w - 2, h - 2, r > 0 ? r - 1 : 0, in);
}
static void text_c(int32_t cx, int32_t y, const felucca_font_t *f, text_in st, uint16_t c)
{
    char u[TXT_MAX];
    const char *s = txt(st, u);
    cv_text(cx - text_w(f, s) / 2, y, f, s, c);
}
static void text_r(int32_t xr, int32_t y, const felucca_font_t *f, text_in st, uint16_t c)
{
    char u[TXT_MAX];
    const char *s = txt(st, u);
    cv_text(xr - text_w(f, s), y, f, s, c);
}
static int32_t cap_y(int32_t top, int32_t h, const felucca_font_t *f)
{
    int32_t c2 = f == &LFONT_L ? 28 : f == &LFONT_M ? 21 : 14;   /* (not FONT_L, FONT_M: they may be S, gfx_loom.c) */
    return (2 * top + h - 1 - c2) >> 1;
}
static int32_t text_fit(int32_t x, int32_t y, const felucca_font_t *f, text_in st, int32_t w, uint16_t c)
{
    char u[TXT_MAX];
    const char *s = txt(st, u);
    char b[48];
    uint32_t n;
    for (n = 0; n < sizeof b - 1u && s[n]; n++)
        b[n] = s[n];
    b[n] = 0;
    while (n && text_w(f, b) > w)
        b[--n] = 0;
#ifdef GFX_AUDIT
    if (s[n])                                        /* (the layout audit: a text cut to fit is cut off on the screen) */
        ga_report("CUT TO FIT", s, b, x, y + cv_oy);
#endif
    return cv_text(x, y, f, b, c);
}
/* a string cut to w px and marked " ..." (the font has no ellipsis glyph), between words when it has any, else
 * wherever it must be: the armed line's name and notes are cut by it, never silently. cap: its buffer's size (the
 * callers pass theirs: `sizeof` in steps_head would be a pointer's 8) */
static void cut_dots(char *s, int32_t w, uint32_t cap)
{
    char keep[40];
    uint32_t len = s_len(s), n, i;
    int words = 0;
    if (text_w(&FONT_XS, s) <= w)
        return;
    if (cap > sizeof keep)                       /* (a caller with a bigger buffer is still cut to this one) */
        cap = sizeof keep;
    for (i = 0; i < len; i++)
        words |= s[i] == ' ';
    for (n = len; n > 0; n--) {
        if (words && n < len && s[n - 1] != ' ')
            continue;                        /* (with words in it, cut only between them) */
        for (i = 0; i < n; i++)
            keep[i] = s[i];
        while (i && keep[i - 1] == ' ')
            i--;
        if (i + 5u > cap)                    /* (the dots would not fit the buffer: cut shorter) */
            continue;
        s_cat(keep + i, S_LIT_11);              /* (s_cat writes at the pointer it is given, not at the end) */
        if (text_w(&FONT_XS, keep) <= w) {
            for (i = 0; keep[i]; i++)
                s[i] = keep[i];
            s[i] = 0;
            return;
        }
    }
    s[0] = '.';
    s[1] = '.';
    s[2] = '.';
    s[3] = 0;
}
static uint32_t s_find_sp(const char *s)            /* the first space's place (the end: none) */
{
    uint32_t i = 0;
    while (s[i] && s[i] != ' ')
        i++;
    return i;
}
/* a knob's name as it is shown, however its table spells it ("TEMPO", "low cut"): a capital on each word ("Low Cut",
 * "Bits/Rate"), an abbreviation (ABBR: add a new one there) whole ("Send To FX 2"). A SEL list's names stay in capitals */
#define LABEL_MAX 24
static const char *label(text_in st, char *b)         /* b: LABEL_MAX */
{
    char u[TXT_MAX];
    const char *s = txt(st, u);
    static const char ABBR[] = "FX CC HP LP FM ";
    uint32_t n = 0;
    while (s[n] && n < LABEL_MAX - 1u) {
        const uint32_t len = s_find_sp(s + n);
        int up = 0;
        for (const char *a = ABBR; *a; a += s_find_sp(a) + 1u) {
            uint32_t i = 0;
            while (i < len && a[i] == (s[n + i] & ~32))
                i++;
            up |= i == len && a[i] == ' ';
        }
        for (uint32_t e = n + len + 1u; s[n] && n < e && n < LABEL_MAX - 1u; n++) {
            const char c = s[n];
            b[n] = (char)((c | 32) < 'a' || (c | 32) > 'z' ? c : up || !n || b[n - 1] < '0' ? c & ~32 : c | 32);
        }
    }
    b[n] = 0;
    return b;
}
static int upper_only(text_in st)
{
    char u[TXT_MAX];
    const char *s = txt(st, u);
    while (*s)
        if ((uint8_t)*s++ > 95u)
            return 0;
    return 1;
}
static int32_t pill_o(int32_t x, int32_t y, int32_t w, text_in st, uint16_t c, uint16_t fg)
{
    char u[TXT_MAX];
    const char *s = txt(st, u);
    if (!w)
        w = text_w(&FONT_S, s) + 16;
    cv_round(x, y, w, 20, 6, c);
    cv_round(x + 1, y + 1, w - 2, 18, 5, K_BG);
    text_c(x + w / 2, y + 2, &FONT_S, s, fg);
    return x + w;
}
static int32_t wrap_do(int32_t x, int32_t y, int32_t w, const felucca_font_t *f, text_in st, uint16_t c, int draw)
{
    char u[TXT_MAX];
    const char *s = txt(st, u);
    char line[48];
    while (*s) {
        uint32_t n = 0, cut = 0;
        while (s[n] && n < sizeof line - 1u) {
            line[n] = s[n];
            line[n + 1] = 0;
            if (text_w(f, line) > w)
                break;
            n++;
            if (!s[n] || s[n] == ' ')
                cut = n;
        }
        if (!cut)
            cut = n ? n : 1;
        line[cut] = 0;
        if (draw)
            cv_text(x, y, f, line, c);
        y += f->h > 17 ? f->h + 1 : 17;           /* (a line's pitch: 17, a larger face its height) */
        s += cut;
        while (*s == ' ')
            s++;
    }
    return y;
}
static int32_t wrap(int32_t x, int32_t y, int32_t w, const felucca_font_t *f, text_in t, uint16_t c)
{
    return wrap_do(x, y, w, f, t, c, 1);
}
/* Compact 4-arg drawing/text primitives (LOOM 9615860d): packed colour/font/radius arguments fit pi32v2 r0..r3. */
enum {
    CK_BG, CK_PANEL, CK_PANEL2, CK_LINE, CK_FAINT, CK_DIM, CK_TEXT, CK_NOW_M, CK_REC,
    CK_NOW, CK_TINT, CK_NOW_T, CK_AUX
};
#define CK_SEL CK_TEXT
_Static_assert(__builtin_offsetof(theme_t, rec) == __builtin_offsetof(theme_t, bg) + 8 * sizeof(uint16_t),
               "theme_t palette order matches CK_BG..CK_REC");
static uint16_t ui_col(uint32_t c)
{
    c &= 15u;
    if (c < 9u)
        return (&theme->bg)[c];
    return c == CK_NOW ? k_now : c == CK_TINT ? k_tint : c == CK_AUX ? theme->aux : k_mid;
}
enum { FT_XS, FT_S, FT_B, FT_M, FT_L, FT_LXS, FT_LS, FT_LB };
static const felucca_font_t *ui_font(uint32_t f)
{
    f &= 15u;
    if (f < 5u)
        return lt_f[f];
    if (f == FT_LXS)
        return &LFONT_XS;
    if (f == FT_LS)
        return &LFONT_S;
    if (f == FT_LB)
        return &FONT_B;
    return lt_f[0];
}
#define AL_L 0u
#define AL_C (1u << 8)
#define AL_R (2u << 8)
#define FSPEC(f, a, c) ((uint32_t)(c) | ((uint32_t)(f) << 4) | (uint32_t)(a))
#define FCAP(f, a, c, h) (FSPEC(f, a, c) | ((uint32_t)(h) << 10))
#define FWCAP(f, w, c, h) ((uint32_t)(c) | ((uint32_t)(f) << 4) | ((uint32_t)(w) << 8) | ((uint32_t)(h) << 16))
#define HRC(h, r, c) ((uint32_t)(h) | ((uint32_t)(r) << 8) | ((uint32_t)(c) << 12))
#define HFR(h, r, fg, bg) ((uint32_t)(h) | ((uint32_t)(r) << 8) | ((uint32_t)(fg) << 12) | ((uint32_t)(bg) << 16))
static __attribute__((noinline)) void ui_r(int32_t x, int32_t y, int32_t w, uint32_t hrc)
{
    const int32_t h = (int32_t)(hrc & 255u), r = (int32_t)((hrc >> 8) & 15u);
    const uint16_t c = ui_col(hrc >> 12);
    if (r)
        cv_round(x, y, w, h, r, c);
    else
        cv_rect(x, y, w, h, c);
}
static __attribute__((noinline)) void ui_fr(int32_t x, int32_t y, int32_t w, uint32_t hfr)
{
    cv_frame(x, y, w, (int32_t)(hfr & 255u), (int32_t)((hfr >> 8) & 15u),
             ui_col(hfr >> 12), ui_col(hfr >> 16));
}
static __attribute__((noinline)) int32_t ui_t(int32_t x, int32_t y, text_in st, uint32_t fc)
{
    char u[TXT_MAX];
    const char *s = txt(st, u);
    const felucca_font_t *f = ui_font(fc >> 4);
    const uint16_t col = ui_col(fc);
    const uint32_t bh = (fc >> 10) & 63u, al = (fc >> 8) & 3u;
    if (bh)
        y = cap_y(y, (int32_t)bh, f);
    if (al == 1u)
        x -= text_w(f, s) / 2;
    else if (al == 2u)
        x -= text_w(f, s);
    return cv_text(x, y, f, s, col);
}
static __attribute__((noinline)) int32_t ui_tf(int32_t x, int32_t y, text_in t, uint32_t wfc)
{
    const felucca_font_t *f = ui_font(wfc >> 4);
    const uint32_t bh = (wfc >> 16) & 63u;
    if (bh)
        y = cap_y(y, (int32_t)bh, f);
    return text_fit(x, y, f, t, (int32_t)((wfc >> 8) & 255u), ui_col(wfc));
}
#define SEP_W 13
static int32_t segs_w(const felucca_font_t *f, text_in st)
{
    char u[TXT_MAX];
    const char *s = txt(st, u);
    char b[48];
    int32_t w = 0;
    uint32_t n = 0;
    for (;; s++) {
        if (*s == '|' || *s == '>' || !*s) {
            b[n] = 0;
            w += text_w(f, b);
            n = 0;
            if (!*s)
                return w;
            w += SEP_W;
        } else if (n < sizeof b - 1u)
            b[n++] = *s;
    }
}
static int32_t segs(int32_t x, int32_t y, const felucca_font_t *f, text_in st, uint16_t c)
{
    char u[TXT_MAX];
    const char *s = txt(st, u);
    char b[48];
    uint32_t n = 0;
    for (;; s++) {
        if (*s == '|' || *s == '>' || !*s) {
            b[n] = 0;
            x = cv_text(x, y, f, b, c);
            n = 0;
            if (!*s)
                return x;
            if (*s == '>')
                for (int j = 0; j < 7; j++)
                    ui_r(x + 4 + (j < 4 ? j : 6 - j), y + 6 + j, 2, HRC(1, 0, CK_FAINT));
            else
                cv_round(x + 5, y + 8, 3, 3, 1, c);
            x += SEP_W;
        } else if (n < sizeof b - 1u)
            b[n++] = *s;
    }
}
