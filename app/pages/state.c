/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' state.c: the themes, the pages' and the lists' ids, and the state the input and the screen share. A part of pages.c, which says the order. */

/* The look: a theme (THEMES[]), and in every theme each instrument track its own ink, so the steps, the arrange
 * rows and the mix say whose they are at a glance. On a track's pages its ink is K_NOW (solid: sounding now, the
 * playhead, the picture's line, the background's colour as text on it) and K_TINT (its ink thinned over the
 * background: the steps with notes). Red (K_REC) only for recording, locks and questions. */
#include "scope_view.h"                              /* the Engine page's waveform, held still */
static char *num_s(uint32_t v, char *b);
#include "cards.h"                                   /* the packed cards and strings: BPE_*, S_* places, CARD (tools/gen_cards.py) */
static uint32_t bpe_num(uint32_t i)                  /* BPE_NUM's i-th number of 10 bits (always within two bytes) */
{
    const uint8_t *p = BPE_NUM + (i * 10u >> 3);
    return (uint32_t)(p[0] | p[1] << 8) >> (i * 10u & 7u) & 1023u;
}
/* Unpack the pool's text at *at (its first digit of 2 bits) into dst (up to lim-1 chars), *at past its end after
 * (tools/textpack.py says how a text is packed). */
static __attribute__((noinline)) char *bpe_next(char *dst, uint32_t lim, uint32_t *at)
{
    uint32_t n = *at, up = 0;                        /* up: capitals: 1 the next letter, 2 the word, 4 the text (a place
                                                      * past the texts) */
    uint32_t code = 0, to = 0;                        /* to: where the piece ends that is being read */
    uint16_t stk[2 * BPE_STK_MAX], *q = stk;
    char *end = dst + (lim ? lim - 1u : 0u);
    if (n >= BPE_END)
        n -= BPE_UP, up = 4;
    for (;;) {
        const uint16_t *k = BPE_COUNT[code];
        const uint8_t *r = BPE_TEXT + (n >> 2);
        uint32_t c = 0, v = 0, w = (uint32_t)(r[0] << 16 | r[1] << 8 | r[2]) << (n & 3u) * 2u;
        for (;; c += *k++) {                         /* a piece's code, a digit at a time */
            v = v << 2 | (w >> 22 & 3u);
            w <<= 2;
            n++;
            if (v < *k)
                break;
            v -= *k;
        }
        c += v;
        if (code)
            c = bpe_num(code > 1u ? c + BPE_THIRD : c);
        for (v = 0; c >= BPE_COUNT[0][v]; v++)       /* the length of its first code */
            c -= BPE_COUNT[0][v];
        r = BPE_RUN + BPE_RUNS[v];
        if (c >= *r) {                               /* a longer one: on in it, back here at its end */
            *q++ = (uint16_t)n;
            *q++ = (uint16_t)to;
            n = BPE_OWN + BPE_PLACE[v];
            c -= *r;
            r += *r + 1u;
            for (v = *r++; c >= *r; c -= *r++)
                n += *r * v++;
            n += c * v;
            to = n + v;
            code = 0;
            continue;
        }
        c = r[1u + c];
        for (code = 1; n == to; code = 2) {
            to = *--q;
            n = *--q;
        }
        if (!c) {
            *dst = 0;
            *at = up & 4u ? n + BPE_UP : n;
            return dst;
        } else if (c >= BPE_CAP) {
            up |= c - BPE_CAP + 1u;
            code = 0;
        } else {
            const uint32_t letter = c - 'A' < 26u;
            if (!letter && c - '0' >= 10u)
                code = 0;
            if (c >= 'A' && !(up & (letter ? 7u : 1u)))
                c |= 32u;                            /* (the pool's letters are the capitals' codes) */
            up &= letter ? 6u : 4u;
            if (dst < end)
                *dst++ = (char)c;
        }
    }
}
/* The texts unpacked last: a frame asks for the same few, over and over (the hints and the tag are written out to see
 * whether they changed). The short ones each at a line by its place, and one long one (a page's hints). The main loop's
 * alone */
static struct { int16_t at; char s[22]; } bpe_kept[32];
static struct { int16_t at; char s[TXT_MAX]; } bpe_long;
static const char *bpe_at(int16_t off)               /* the text at place off, there until the next is asked for */
{
    if (bpe_long.at == off)
        return bpe_long.s;
    const uint32_t k = (uint32_t)(off ^ off >> 5) & 31u;
    if (bpe_kept[k].at != off) {
        uint32_t at = (uint16_t)off, i;
        char b[TXT_MAX], *to = bpe_kept[k].s;
        const uint32_t n = (uint32_t)(bpe_next(b, sizeof b, &at) - b) + 1u;
        if (n > sizeof bpe_kept[0].s) {
            to = bpe_long.s;
            bpe_long.at = off;
        } else
            bpe_kept[k].at = off;
        for (i = 0; i < n; i++)
            to[i] = b[i];
        return to;
    }
    return bpe_kept[k].s;
}
/* names.h: no text is asked for on the audio path */
static inline void no_text_here(void)
{
#ifdef PLAT_HOST
    if (host_rendering) {
        printf("FAIL a text asked for in the audio's render\n");
        abort();
    }
#endif
}
/* names.h: a text that is no address is a place in the pool */
static int text_packed(text_t t) { return (uintptr_t)t - TXT_BASE + 0x8000u <= 0xFFFFu && t; }
/* append t to dst, up to lim - 1 characters and a 0; -> the 0. The one place a packed text is unpacked for the main loop */
static __attribute__((noinline)) char *s_cat_n(char *dst, text_in t, uint32_t lim)
{
    const char *s = t.s;
    char cc[16] = "cc ";
    if (text_packed(t.t)) {
        no_text_here();
        const int16_t at = NAME_OF(t.t);
        if (at < NM_CC(0) || at >= 0) {
            s = bpe_at(at);
        } else {                                      /* (a MIDI controller's name: spelled) */
            num_s((uint32_t)(at - NM_CC(0)), cc + 3);
            s = cc;
        }
    }
    for (; lim > 1u && s && *s; lim--)
        *dst++ = *s++;
    *dst = 0;
    return dst;
}
const char *txt(text_in t, char b[static TXT_MAX])
{
    if (!text_packed(t.t))
        return t.s;
    s_cat_n(b, t, TXT_MAX);
    return b;
}
char txt0(text_in t)
{
    char b[TXT_MAX];
    const char *s = txt(t, b);
    return s ? *s : 0;
}
/* the i-th name of a table: a table's texts are one after another, so the way there is through those before it. The places
 * asked for last are kept, and the next name starts from the one before it */
static struct { int16_t t; uint8_t i; int16_t at; } nm_kept[32];
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
static uint8_t names_long;                           /* host.c's "longnames": every table gives its longest name, so that a
                                                      * buffer too small for one is found whatever the script shows */
static uint32_t name_longest(names_t t, uint32_t i);   /* (cards.c) */
#endif
text_t nm_at(names_t t, uint32_t i)
{
    no_text_here();
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    if (names_long)
        i = name_longest(t, i);
#endif
    if (t >= NAMES_RAM(0) && t < 0)
        return NAMES_OWN[t - NAMES_RAM(0)][i];
#define NM_LINE(i) (&nm_kept[((uint32_t)t * 5u + (i)) & 31u])
    uint32_t n = i, at = (uint16_t)t;
    while (n && !(NM_LINE(n)->t == t && NM_LINE(n)->i == n))
        n--;
    if (n)
        at = (uint16_t)NM_LINE(n)->at;
    for (; n < i; n++) {
        char b[TXT_MAX];
        bpe_next(b, sizeof b, &at);
    }
    if (i) {
        NM_LINE(i)->t = t;
        NM_LINE(i)->i = (uint8_t)i;
        NM_LINE(i)->at = (int16_t)at;
    }
#undef NM_LINE
    return TXT_AT(at);
}
/* Return 1 if s starts with the text t. */
static __attribute__((noinline)) int s_starts(const char *s, text_t t)
{
    char b[TXT_MAX];
    const char *p = txt(t, b);
    for (; *p && *p == *s; p++, s++) {}
    return !*p;
}

typedef struct {
    name_t name;
    uint16_t bg, panel, panel2, line, faint, dim, text, now_m, rec, aux;
    uint16_t ink[NTRK];
    uint8_t tint, mid;                                /* the ink's share over the background, of 16 */
} theme_t;
/* the themes (Setup: THEME; the project keeps it in rsv[1]: theme_ix); b/w is the default */
static const theme_t THEMES[] = {
    {NM(tape_deck), RGB(24, 18, 14), RGB(44, 34, 26), RGB(70, 56, 42), RGB(74, 60, 46), RGB(120, 100, 80),
     RGB(190, 170, 140), RGB(244, 230, 200), RGB(150, 130, 104), RGB(230, 70, 40), RGB(150, 250, 40),
     {RGB(230, 180, 50), RGB(214, 96, 48), RGB(160, 170, 70), RGB(70, 170, 160), RGB(110, 150, 200), RGB(180, 110, 150),
      RGB(210, 170, 120), RGB(150, 190, 150)}, 6, 9},
    {NM(blueprint), RGB(16, 48, 104), RGB(24, 62, 128), RGB(40, 84, 156), RGB(60, 100, 170), RGB(110, 140, 200),
     RGB(170, 195, 235), RGB(240, 246, 255), RGB(130, 160, 215), RGB(255, 110, 90), RGB(240, 114, 255),
     {RGB(255, 150, 190), RGB(120, 240, 230), RGB(255, 200, 80), RGB(180, 240, 120), RGB(255, 170, 110),
      RGB(210, 180, 255), RGB(240, 120, 120), RGB(200, 230, 200)}, 6, 11},
    {NM(b_w), RGB(0, 0, 0), RGB(30, 30, 34), RGB(58, 58, 64), RGB(60, 60, 66), RGB(96, 96, 102),
     RGB(150, 150, 156), RGB(235, 235, 238), RGB(130, 130, 138), RGB(232, 44, 38), RGB(150, 250, 40),
     {RGB(255, 92, 170), RGB(40, 204, 192), RGB(244, 200, 60), RGB(104, 152, 255), RGB(255, 136, 64),
      RGB(40, 175, 80), RGB(178, 136, 255), RGB(214, 176, 136)}, 6, 9},
    /* after popular editor palettes (CREDITS.md), their inks moved where eight tracks, the project's ink and red need it, and
     * each color the nearest the screen has (RGB() cuts). The light ones have their text darker than their ground. A saved
     * setting is an index: a new one goes at the end, or units change theme */
    {NM(monokai), RGB(40, 40, 32), RGB(64, 60, 48), RGB(72, 76, 64), RGB(72, 76, 64), RGB(112, 112, 88),
     RGB(176, 176, 152), RGB(240, 244, 232), RGB(152, 152, 128), RGB(248, 80, 64), RGB(232, 116, 144),
     {RGB(128, 152, 216), RGB(224, 216, 112), RGB(80, 172, 184), RGB(160, 224, 48), RGB(56, 228, 224),
      RGB(248, 136, 16), RGB(168, 128, 248), RGB(192, 188, 160)}, 6, 9},
    {NM(gruvbox), RGB(32, 32, 32), RGB(56, 56, 56), RGB(80, 72, 64), RGB(80, 72, 64), RGB(120, 108, 96),
     RGB(184, 172, 144), RGB(232, 216, 176), RGB(160, 152, 128), RGB(248, 72, 48), RGB(248, 136, 0),
     {RGB(144, 204, 136), RGB(216, 140, 168), RGB(224, 180, 176), RGB(128, 172, 128), RGB(152, 176, 0),
      RGB(0, 172, 96), RGB(240, 184, 8), RGB(184, 136, 0)}, 6, 9},
    {NM(everforest), RGB(32, 36, 40), RGB(48, 56, 56), RGB(64, 76, 80), RGB(72, 80, 80), RGB(120, 132, 120),
     RGB(152, 168, 152), RGB(208, 196, 168), RGB(128, 144, 136), RGB(224, 124, 128), RGB(128, 168, 56),
     {RGB(240, 188, 88), RGB(224, 120, 8), RGB(176, 184, 128), RGB(192, 164, 184), RGB(64, 192, 152),
      RGB(248, 148, 96), RGB(120, 192, 208), RGB(192, 184, 8)}, 5, 9},
    {NM(solarized_dark), RGB(0, 44, 56), RGB(8, 52, 64), RGB(16, 72, 88), RGB(24, 80, 88), RGB(88, 108, 112),
     RGB(144, 160, 160), RGB(232, 228, 208), RGB(128, 148, 144), RGB(248, 92, 80), RGB(208, 224, 88),
     {RGB(200, 172, 0), RGB(152, 132, 240), RGB(88, 164, 160), RGB(240, 88, 176), RGB(120, 164, 64),
      RGB(248, 128, 80), RGB(64, 172, 240), RGB(176, 192, 192)}, 5, 9},
    {NM(one_dark), RGB(40, 44, 48), RGB(48, 60, 64), RGB(64, 76, 88), RGB(64, 76, 88), RGB(104, 112, 128),
     RGB(160, 168, 176), RGB(216, 220, 224), RGB(136, 148, 160), RGB(248, 104, 104), RGB(24, 228, 184),
     {RGB(200, 136, 56), RGB(144, 148, 240), RGB(128, 184, 88), RGB(224, 144, 160), RGB(96, 188, 184),
      RGB(200, 116, 208), RGB(224, 184, 120), RGB(8, 184, 240)}, 5, 9},
    {NM(dracula), RGB(40, 40, 56), RGB(48, 56, 72), RGB(64, 72, 88), RGB(64, 72, 88), RGB(96, 112, 160),
     RGB(176, 184, 192), RGB(240, 244, 232), RGB(152, 156, 176), RGB(248, 84, 80), RGB(88, 252, 136),
     {RGB(208, 172, 224), RGB(216, 252, 112), RGB(216, 144, 128), RGB(184, 236, 232), RGB(248, 112, 208),
      RGB(72, 228, 248), RGB(184, 144, 240), RGB(248, 188, 96)}, 6, 9},
    {NM(catppuccin), RGB(32, 28, 48), RGB(48, 48, 64), RGB(64, 72, 88), RGB(64, 72, 88), RGB(104, 112, 128),
     RGB(160, 172, 192), RGB(200, 212, 240), RGB(144, 152, 176), RGB(240, 136, 160), RGB(224, 168, 88),
     {RGB(248, 180, 168), RGB(88, 172, 232), RGB(248, 196, 240), RGB(152, 208, 128), RGB(160, 188, 184),
      RGB(248, 216, 120), RGB(200, 176, 240), RGB(104, 236, 208)}, 5, 9},
    {NM(rose_pine), RGB(24, 24, 32), RGB(40, 36, 56), RGB(64, 60, 80), RGB(80, 80, 104), RGB(104, 104, 128),
     RGB(144, 140, 168), RGB(216, 220, 240), RGB(144, 140, 168), RGB(232, 108, 144), RGB(192, 164, 224),
     {RGB(232, 160, 56), RGB(136, 152, 120), RGB(248, 200, 72), RGB(192, 100, 96), RGB(152, 204, 208),
      RGB(224, 152, 144), RGB(80, 148, 184), RGB(240, 192, 176)}, 6, 9},
    {NM(solarized_light), RGB(248, 244, 224), RGB(232, 228, 208), RGB(208, 204, 184), RGB(200, 196, 168), RGB(144, 160, 160),
     RGB(80, 104, 112), RGB(0, 44, 56), RGB(96, 120, 128), RGB(208, 40, 40), RGB(0, 64, 104),
     {RGB(128, 108, 24), RGB(96, 80, 160), RGB(0, 116, 104), RGB(184, 40, 112), RGB(56, 100, 8),
      RGB(160, 44, 0), RGB(0, 104, 184), RGB(72, 84, 72)}, 5, 10},
    {NM(nord), RGB(48, 52, 64), RGB(56, 64, 80), RGB(72, 84, 104), RGB(72, 84, 104), RGB(120, 136, 160),
     RGB(168, 188, 200), RGB(232, 236, 240), RGB(152, 164, 184), RGB(248, 112, 120), RGB(200, 220, 216),
     {RGB(144, 188, 208), RGB(216, 140, 96), RGB(160, 188, 128), RGB(168, 148, 168), RGB(240, 196, 136),
      RGB(96, 168, 168), RGB(80, 212, 192), RGB(216, 168, 168)}, 5, 9},
    {NM(tokyo_night), RGB(24, 28, 40), RGB(32, 40, 56), RGB(56, 60, 80), RGB(56, 64, 96), RGB(80, 92, 136),
     RGB(144, 156, 184), RGB(184, 200, 240), RGB(120, 124, 152), RGB(248, 92, 120), RGB(176, 232, 232),
     {RGB(120, 160, 248), RGB(248, 148, 112), RGB(144, 204, 96), RGB(192, 152, 232), RGB(208, 172, 96),
      RGB(104, 220, 200), RGB(240, 160, 200), RGB(0, 192, 216)}, 5, 9},
    {NM(kanagawa), RGB(32, 32, 40), RGB(40, 40, 56), RGB(56, 60, 80), RGB(64, 68, 88), RGB(112, 112, 104),
     RGB(160, 164, 136), RGB(216, 212, 184), RGB(136, 140, 128), RGB(248, 92, 96), RGB(160, 212, 208),
     {RGB(120, 156, 208), RGB(224, 192, 136), RGB(128, 188, 104), RGB(208, 124, 152), RGB(120, 168, 152),
      RGB(248, 152, 104), RGB(160, 124, 184), RGB(184, 160, 96)}, 5, 9},
    {NM(ayu), RGB(16, 16, 24), RGB(24, 32, 40), RGB(40, 52, 64), RGB(48, 60, 72), RGB(88, 100, 112),
     RGB(144, 156, 168), RGB(216, 220, 208), RGB(112, 132, 144), RGB(232, 80, 96), RGB(144, 228, 200),
     {RGB(248, 184, 72), RGB(96, 192, 248), RGB(168, 212, 48), RGB(216, 164, 240), RGB(248, 140, 64),
      RGB(48, 172, 200), RGB(240, 156, 152), RGB(216, 196, 160)}, 6, 9},
    {NM(night_owl), RGB(0, 20, 40), RGB(8, 40, 64), RGB(32, 60, 80), RGB(32, 76, 112), RGB(96, 124, 144),
     RGB(152, 176, 192), RGB(208, 220, 232), RGB(112, 152, 168), RGB(248, 88, 120), RGB(240, 236, 160),
     {RGB(144, 168, 248), RGB(232, 140, 112), RGB(168, 228, 128), RGB(200, 144, 216), RGB(112, 220, 200),
      RGB(248, 196, 136), RGB(72, 164, 216), RGB(248, 152, 184)}, 5, 9},
    {NM(synthwave), RGB(40, 28, 48), RGB(48, 40, 80), RGB(72, 52, 96), RGB(72, 84, 144), RGB(112, 88, 168),
     RGB(168, 164, 208), RGB(248, 252, 248), RGB(152, 136, 200), RGB(248, 68, 88), RGB(240, 236, 248),
     {RGB(248, 124, 216), RGB(56, 252, 248), RGB(248, 220, 88), RGB(176, 152, 200), RGB(112, 240, 176),
      RGB(240, 124, 112), RGB(104, 156, 248), RGB(248, 172, 112)}, 6, 9},
    {NM(gruvbox_light), RGB(248, 240, 192), RGB(232, 216, 176), RGB(208, 192, 160), RGB(200, 188, 152), RGB(160, 152, 128),
     RGB(96, 92, 80), RGB(40, 40, 40), RGB(120, 108, 88), RGB(208, 8, 16), RGB(40, 40, 40),
     {RGB(40, 96, 128), RGB(160, 56, 0), RGB(96, 116, 0), RGB(136, 64, 112), RGB(32, 120, 104),
      RGB(144, 96, 8), RGB(96, 64, 152), RGB(112, 96, 88)}, 5, 10},
    {NM(catppuccin_latte), RGB(240, 240, 248), RGB(224, 228, 240), RGB(200, 208, 224), RGB(192, 200, 208), RGB(152, 160, 168),
     RGB(88, 92, 120), RGB(48, 52, 72), RGB(104, 108, 128), RGB(208, 0, 56), RGB(80, 80, 104),
     {RGB(40, 96, 240), RGB(176, 72, 0), RGB(48, 124, 24), RGB(136, 64, 232), RGB(24, 112, 128),
      RGB(128, 92, 0), RGB(176, 56, 144), RGB(144, 72, 80)}, 5, 10},
};
#define NTHEMES (sizeof THEMES / sizeof THEMES[0])
#define THEME_BW 2
#define THEME_SET 0x80u                               /* rsv[1]: a theme picked since 0.11 (before: 0 the default, then the
                                                       * tape deck, now b/w; 1 and 2 as they were) */
#define LARGE_TYPE 0x40u                              /* rsv[1] with THEME_SET: large type (Setup > SEL > LARGE TYPE) */
static int theme_ix(void)
{
    uint32_t v = proj.rsv[1];
    return (int)(v & THEME_SET ? (v & 0x3Fu) % NTHEMES : v % NTHEMES ? v % NTHEMES : THEME_BW);
}
static void theme_step(int d)
{
    proj.rsv[1] = (uint8_t)(THEME_SET | (proj.rsv[1] & THEME_SET ? proj.rsv[1] & LARGE_TYPE : 0u) |
                            (uint32_t)(theme_ix() + (int)NTHEMES + d) % NTHEMES);
}
static int large_type(void) { return 0; }        /* (rated-320: large type gone, a saved "on" read as off: gfx_loom.c) */
static void large_type_set(int on)
{
    proj.rsv[1] = (uint8_t)(THEME_SET | (on ? LARGE_TYPE : 0u) | (uint32_t)theme_ix());
}

/* the pages (the spec's Buttons table): a button opens its first page; SELECT turns them. EDIT: the engine
 * (a drum track: the shown key's knobs) and Play (a drum track: the key's model, random, pan, volume); ENV: the
 * envelope, the filter, the filter envelope (a drum track: the shown key's amp envelope, filter and filter
 * envelope, then the kit's bus filter: four pages); FX: the instrument's character stage (a kit's on the whole
 * kit, after its bus filter), its sends and the two effects; ARP three with the arp (its page 2, then hold). EDIT on a synth
 * track: Engine, Play, Play 2 (the octave), then Sub where the engine has a second page of knobs (TP_X1..X4: knit's
 * oscillator 2, level, sub, noise; rayon's fall); a kit or an FX track Engine and Play; the conductor Engine, Play (routing), Sub (Follow) */
enum { P_ARRANGE, P_SONG, P_BAND, P_STEPS, P_BAR, P_EUC, P_ENGINE, P_PLAY, P_PLAY2, P_SUB, P_ENV, P_FILTER, P_ENV2, P_KITF, P_MENV1, P_MENV2, P_CHARACTER,
       P_INSERT2, P_SENDS, P_FX1, P_FX2, P_THROWS, P_LFO, P_LFO2, P_PLAYERS, P_PLAYERS2, P_PLAYERS3, P_WEAVE, P_MIX, P_MASTER,
       P_MASTER2, P_MFILT, P_MASTER3, P_GLFO, P_SETUP, P_STATUS, P_MOD, P_NOFX, NPAGES };   /* (P_MOD: the MOD track's
                                                     * one page, SEQ's when it is picked; P_NOFX: FX on COND and
                                                     * WEAVE, which take no effects) */
NAMES_H(PAGE_NAME, NPAGES, "Arrange", "Song", "Band", "Steps", "Feel", "Euclid", "Engine", "Notes", "Output", "Sub", "Amp Env",
                                              "Filter", "Filter Env", "Kit Filter", "Mod Env 1", "Mod Env 2", "Insert 1", "Insert 2", "Sends", "FX 1",
                                              "FX 2", "Throws", "LFO", "LFO 2", "Players", "Players 2", "Hold", "Weave", "Mix",
                                              "Master EQ", "Master FX", "Master Filter", "Master Out", "LFO", "Setup", "Debug",
                                              "Lanes", "Effects");
static char *s_cat(char *b, text_in t);
NAMES_H(GLFO_SHAPE, NGS + 1, "off", "sine", "triangle", "saw up", "saw down", "square", "random", "pump");
NAMES_H(GLFO_DEST, NGD, "cutoff", "reso", "pitch", "pan", "volume", "FX 1", "FX 2", "insert 1");
static void glfo_rate_text(int v, char *t)       /* synth.c glfo_hz: 16 bars .. 1/16 synced, then 0.02 .. 10 Hz */
{
    NAMES_H(GLFO_SYNC, GL_SYNC_N, "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8",
                                               "1/16");
    if (v < GL_SYNC_N) {
        s_cat(t, nm_at(GLFO_SYNC, v));
        return;
    }
    {
        uint32_t c = (uint32_t)(0.02f * fm_exp2f((float)(v - GL_SYNC_N) * (8.96578428f / 118.0f)) * 100.0f + 0.5f);
        char *e = num_s(c / 100u, t);
        *e++ = '.';
        *e++ = (char)('0' + c / 10u % 10u);
        *e++ = (char)('0' + c % 10u);
        s_cat(e, S_HZ);
    }
}
static uint32_t glfo_route(void)                 /* the tracks it moves: bit t */
{
    const uint8_t *g = proj.trk[AUX_BRAIN].par;
    return (uint32_t)(g[TP_LX] & 15u) | (uint32_t)(g[TP_LX2] & 15u) << 4;
}
static int mst_base(int p) { return p == P_MASTER ? MS_EQ_LO : p == P_MFILT ? MS_DFILT : MS_PERC; }   /* its first knob */
/* a master page's knob k: its value (fx.h MS_*); Master FX's are its slot's (slot_knobs); Throws' KNOB 2 to 4,
 * the three filters (#115) */
static int mst_m(int p, int k)
{
    return p == P_THROWS ? MS_DFILT + k - 1 : mst_base(p) + k;
}
static const struct { uint8_t btn, first, n; } PAGE_BTN[] = {
    {B_HOME, P_ARRANGE, 3}, {B_SEQ, P_STEPS, 3}, {B_EDIT, P_ENGINE, 4}, {B_ENV, P_ENV, 6}, {B_FX, P_CHARACTER, 6},
    {B_LFO, P_LFO, 2}, {B_ARP, P_PLAYERS, 4}, {B_GLO, P_MIX, 8}, {B_SEQ, P_MOD, 1}};   /* (ranges of the enum; FX 1
                                                     * and FX 2 are GLO's: page_group, grp_page -- upstream 3574aca;
                                                     * the last: the MOD track's, page_button) */
#define NPAGE_BTN (sizeof PAGE_BTN / sizeof PAGE_BTN[0])
#define G_GLO 7                                      /* (PAGE_BTN's GLO, EDIT) */
#define G_EDIT 2
#define G_FX 4
static int page_group(int p)
{
    if (p == P_FX1 || p == P_FX2)                    /* (FX 1 and FX 2: GLO's, after Mix) */
        return G_GLO;
    if (p == P_NOFX)
        return G_FX;
    if (p == P_THROWS && proj.trk_sel == AUX_PUNCH)  /* (the THROW track's own page: its EDIT) */
        return G_EDIT;
    for (uint32_t i = 0; i < NPAGE_BTN; i++)
        if (p >= PAGE_BTN[i].first && p < PAGE_BTN[i].first + PAGE_BTN[i].n)
            return (int)i;
    return 0;
}
static int group_n(int g);                           /* the pages a button has now (the track decides) */
NAMES_H(BTN_LABEL, NB, "FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ",
                                          "PLAY", "REC", "OCT-", "OCT+");

/* the tracks: 1-8, then the aux tracks (the tag's short names, the pages' long ones) */
static const char TRACK_NAME[NALLTRK][6] = {"T1", "T2", "T3", "T4", "T5", "T6", "T7", "T8", "COND", "THROW",
                                                "FX 1", "FX 2", "WEAVE"};
static const char NOTE_NAME[12][3] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
/* the step components (SC_*: the OP-XY's 14, on the white keys with HOME and a step held), their letter on
 * the grid and their name */
static const name_t COMP_NAME_OFF[NSC] = {N_S_NONE, N_S_PULSE, N_S_HOLD, N_S_RATCHET, N_S_VELOCITY, N_S_RAMP_UP, N_S_RAMP_DOWN, N_S_RANDOM, N_S_GLIDE, N_S_BEND, N_S_TONALITY, N_S_JUMP, N_S_CYCLE_LOCK, N_S_CYCLE_TRICK, N_S_CYCLE_STEP, N_S_FLAM};
static const char COMP_GLYPH[NSC][2] = {"", "P", "H", "M", "V", "^", "v", "?", "~", "B", "T", "J", "L", "C", "S",
                                           "F"};
NAMES_H(VEL_VAL, 10, "4", "8", "16", "32", "64", "100", "112", "127", "0", "random");
static const name_t RAMP_VAL_OFF[10] = {N_S_N_2_IN_1_OCT, N_S_N_3_IN_1_OCT, N_S_N_4_IN_1_OCT, N_S_N_5_IN_1_OCT, N_S_N_6_IN_1_OCT, N_S_N_2_IN_3_OCT, N_S_N_3_IN_3_OCT, N_S_N_4_IN_3_OCT, N_S_N_5_IN_3_OCT, N_S_RANDOM};   /* steps over one / three octaves */
NAMES_H(PORTA_VAL, 10, "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "off", "random");
static const name_t BEND_VAL_OFF[10] = {N_S_DOWN_UP, N_S_UP_DOWN, N_S_BUMP_DOWN, N_S_BUMP_UP, N_S_SPRING_OUT, N_S_SPRING_IN, N_S_FADE_DOWN, N_S_FADE_UP, N_S_RANDOM_1, N_S_RANDOM_2};
static const name_t TON_VAL_OFF[10] = {N_S_IGNORE, N_S_TRANSPOSE, N_S_OCT_UP, N_S_N_5TH_UP, N_S_N_3RD_UP, N_S_SEMI_UP, N_S_SEMI_DOWN, N_S_SNAP_33, N_S_SNAP_66, N_S_SNAP_100};
static const name_t JUMP_MOVE_OFF[6] = {N_S_FORWARD, N_S_BACK, N_S_FWD_OR_BACK, N_S_STAY, N_S_ALIGN, N_S_RANDOM};   /* 4..9 */
NAMES_H(TS_NAME, NTS, "1/2", "1", "2", "3", "4", "5", "6", "8", "16");
static const name_t AUDITION_TEXT[3] = {N_S_OFF, N_S_WHEN_STOPPED, N_S_ON};   /* (SETTINGS > PLAYING; LOOM 3f5a8341) */
static int audition(void)                         /* SETTINGS > PLAYING: 0 off, 1 when stopped (the default), 2 on */
{
    return (int)((proj.rsv[9] / AUD_ALWAYS & 3u) + 1u) % 3;   /* (its two bits: 0 when stopped, AUD_ALWAYS, AUD_NEVER) */
}
/* KIT's audition (ui.c kit_tick, #78; LOOM 3f5a8341, 28bb5531, bdcda0ba): a visit to the KIT row; custom (pick_kit NKITS) the
 * track's own kit when it is none of the stored kits (ui/saves.c kit_stored: the factory kits and the user's, by their sounds),
 * first on the row while the visit lasts; the visit is one undo step, taken off to go back to custom (ui/saves.c kit_unvisit) */
#define HEAR_MS 150u                                      /* the knob at rest this long, then the kit loads */
static struct { uint8_t soon, on, trk, from, cust, nst; uint32_t t; } kaud;   /* (from: the row's kit before the visit; nst: the
                                                           * undo history's stages, the visit's step on top) */
static uint8_t kit_stored(int trk);
NAMES_H(DIR_NAME, NDIR, "forward", "reverse", "pingpong", "random");   /* (Steps' KNOB 4; LOOM 9d5adead) */
NAMES_H(LIGHTS_NAME, 3, "off", "on", "keys");
NAMES_H(CONTENT_LED_NAME, 2, "off", "on");   /* (SETTINGS > SCREEN; app.h content_led) */
/* Setup's CLOCK: the knob's order (internal, receive, send) and the stored SEQ_CLK_* (0, 1 were off, on) */
NAMES_H(CLOCK_NAME, SEQ_NCLK, "internal", "receive", "send");
static const uint8_t CLOCK_POS[SEQ_NCLK] = {0, 2, 1};                  /* SEQ_CLK_* -> the knob's position */
static const uint8_t CLOCK_AT[SEQ_NCLK] = {SEQ_CLK_INTERNAL, SEQ_CLK_RECEIVE, SEQ_CLK_SEND};
/* REC's CLICK: the knob's order (off, count only, rec only, on) and the stored SEQ_METRO_* (0, 1, 2 were off,
 * rec only, on) */
NAMES_H(METRO_NAME, SEQ_NMETRO, "off", "count only", "rec only", "on");
static const uint8_t METRO_POS[SEQ_NMETRO] = {0, 2, 3, 1};             /* SEQ_METRO_* -> the knob's position */
static const uint8_t METRO_AT[SEQ_NMETRO] = {SEQ_METRO_OFF, SEQ_METRO_COUNT, SEQ_METRO_REC, SEQ_METRO_ON};
NAMES_H(ONOFF, 2, "off", "on");
NAMES_H(LINK_NAME, 9, "off", "T1", "T2", "T3", "T4", "T5", "T6", "T7", "T8");
NAMES_H(FOLLOW_NAME, NBM, "no", "diatonic", "transpose", "harmony", "degree");
NAMES_H(CORE2_NAME, 4, "one core", "two cores", "lost", "barred");
static const name_t USBA_NAME[3] = {N_S_FOLLOWS_VOLUME, N_S_FULL_LEVEL, N_S_STEREO};   /* (USBA_AT; BT AUDIO the first two) */
NAMES_H(BRAIN_KNOB, 4, "key", "scale", "hear", "snap");   /* (KNOB 3: the link track, "heard on T3";
                                                  * LOOM 81f24644) */

/* the keys: 0 = F3; the white and the black ones in order */
static const uint8_t WHITE_K[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
/* the editor on the steps (ui.in.ed): none, the lock editor on edpg's page, the trick editor, or chord / pool mode.
 * One at a time; another editor button switches it and keeps the selection */
enum { ED_NONE = 0, ED_LOCK = 1, ED_TRICK = 2, ED_CHORD = 3 };
static const uint8_t BLACK_K[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
#define PXB_KEY 26                                   /* white 16 on Throws: a throw at both groups (ui.px_mode) */
enum { PXB_ON = 1, PXB_HELD = 2, PXB_USED = 4 };      /* tapped on; held; a throw pressed meanwhile (no tap) */
#define KEY_BASE 53                                  /* F3 at octave 0 */
enum { KM_NONE, KM_PLAY, KM_STEP, KM_SCENE, KM_MUTE, KM_PUNCH, KM_BRAIN, KM_SOUND,
       KM_TRACK, KM_SAVE, KM_SOLO, KM_SCALE, KM_ROUTE, KM_STEPSOUND, KM_IDLE, KM_WEAVE,
       KM_STEPCHORD, KM_STEPNOTE, KM_STEPSEL };   /* KM_IDLE: does nothing; KM_STEPNOTE: an old chord's key, its note
                                       * let go and nothing counted; KM_STEPSEL: a step key of the steps' own list, or a
                                       * latched lock / trick editor's (it changes the selection) */
                                       /* what a held key does */

/* The input state whose meaning is the *kind of content* the selected track holds (content_kind): the steps held and
 * what a tap writes there, the bar shown, the lock and trick pages, chord mode, and the slot a tap writes from (the
 * remembered notes, the shown sound, the remembered effect, the copy). One slice per kind (kinds), swapped when the
 * selected track's kind changes, so a copy or a remembered note crosses the tracks of one kind and a track of another
 * kind puts it aside and gives it back instead of destroying it (2026-11-20, "copy/paste across track kinds", step 4).
 * Not here, on purpose: the clipboard (clip_*: one, cross-track), the octave, the instrument track selected last, the
 * solos, the recording, the scenes, the messages, the page and the tempo's taps (the taps are the one the doc's
 * page named: they belong to no kind, so they stay out of every slice). */
typedef struct {
    /* the most used bytes, then the most used halfwords (the order: ui's note) */
    uint8_t bar;                                     /* Steps: the bar shown 0..15 */
    uint8_t dsound;                                  /* a drum track: the key shown 0..10 */
    uint8_t ed;                                      /* the editor open on the selection: ED_*, one at a time (0
                                                      * none). It stays open when the steps are let go: HOME (or a
                                                      * context that moves) closes it */
    uint8_t held_used;                               /* a held step was edited: its release toggles nothing */
    uint8_t edpg;                                    /* the effective lock page + 1: where the knobs lock and what
                                                      * SELECT, the crumb, the footer and the drawing redraw read
                                                      * (0 none). A kit's white key alone sets it for as long as
                                                      * its keys are down: a temporary page, no editor (ed) and no
                                                      * selection of its own */
    uint8_t held_first;                              /* the first held step (the one edited) */
    uint8_t held_pg;                                 /* the held step's second page of knobs (SELECT): 0, or 1 its nudge */
    uint8_t tap_copy;                                /* the copy (clip_*, CK_STEP) is what a tap writes: a step held
                                                      * past a tap arms it; playing a note or a sound, a menu copy,
                                                      * leaving the page, chord mode or a project load names something
                                                      * else and the copy is gone (no exit press) */
    uint8_t len_key;                                 /* a later step held with the first alone, + 1: let go with
                                                      * nothing edited, the first's length to it (0 none) */
    uint8_t chord_pool;                              /* chord mode on a random track: the keys pick the pattern's
                                                      * pool (pattern.h LANE_POOL), not a step's chord */
    uint8_t chance;                                  /* the trick editor's second page, Chances (#75: KNOB 2 / 4 each
                                                      * trick's own chance), 0 the tricks; only with ed ED_TRICK */
    uint8_t chord_down;                              /* chord mode: the chord's keys still down (0: the next key
                                                      * starts a fresh chord, replacing the held steps' notes) */
    uint16_t held;                                   /* Steps: the white keys down as steps (bit = cell) */
    uint16_t step_arm;                               /* Steps: the white keys whose hold past a tap has been judged
                                                      * (bit = cell): the copy fires once, while the key is still
                                                      * down, and the release only lets go */
    uint16_t sel;                                    /* the steps a step editor owns: taken once, when it opened (the
                                                      * held mask), and kept independent of the keys still down. One
                                                      * selection for every editor, in sel_bar of pattern sel_pat on
                                                      * track sel_trk, scene sel_scene, page sel_page: a change of any
                                                      * of those points it at other steps, so it never crosses one */
    /* the rest */
    uint8_t sel_first;                               /* the selection's reference step: the one first pressed (the
                                                      * screens name it, sel_first_step) */
    uint8_t sel_bar, sel_pat;                        /* the bar and pattern it was taken in (a scene change while an
                                                      * editor is open moves neither) */
    uint8_t sel_trk, sel_scene, sel_page;            /* the track, scene and page it was taken on */
    uint8_t sel_kit;                                 /* the track was a kit when it was taken: a kit's lock pages are its
                                                      * keys' and mean other things once it is a synth, so an editor
                                                      * opened on one ends when its track is no longer a kit */
    uint8_t held_multi;                              /* more than one step has been held since the first: no release
                                                      * toggles a step */
    uint8_t rem_fx;                                  /* PUNCH: the remembered effect + 1 */
    uint8_t bar_want, bar_cut;                       /* the bar chosen, which a shorter track shows its last bar for
                                                      * (bar_cut: that bar as shown, 0xFF none): ui/keys.c track_select */
    uint8_t chord[8], nchord;                        /* the keys held together now (notes) */
    uint8_t rem[SN], nrem;                           /* the remembered notes (the last keys held together) */
} in_kind_t;
#define NKINDS 4                                     /* (content_kind's CK_*: notes, sounds, effect, none) */
static in_kind_t kinds[NKINDS];                      /* each kind's input state (ui.in is the selected track's) */

/* the theme and the page's inks: in ui, where the drawing reads them beside the page (ui/frame.c ui_init keeps them) */
typedef struct {
    const theme_t *th;                               /* the theme drawn in, never 0 after ui_init */
    const theme_t *made_in;                          /* the theme now .. mid_ink were made in (0: nothing drawn yet) */
    uint16_t now, tint, mid, mid_ink;                /* (mid_ink: what is read on mid, ink_on) */
} ui_ink_t;

/* the input's and the screen's state */
static struct {
    /* the most used, where a short load or store reaches them: 2 bytes for a byte at 0..15, a halfword at 0..30 and a
     * word at 0..60, 4 bytes up to 255, 510 and 1020, more past that. By the accesses of each field in the build's
     * optimised code (the !tbaa tags of build/app/unity.opt.ll). A new field goes further down */
    uint8_t page;
    uint8_t dirty;                                   /* the project changed since it was saved */
    uint8_t ask;                                     /* a question on screen (SEL yes, HOME no) */
    int8_t touched;
    in_kind_t in;                                    /* the selected track's kind's input state: kinds[content_kind] */
    uint32_t act_t;
    uint32_t btn, btn_used;
    ui_ink_t ink;                                    /* the theme and the page's inks */
    /* everything else but the arrays, by what it is for: 4 bytes each */
    uint32_t frame;
    uint32_t keys;
    uint32_t in_n;                                   /* the input events so far (a button, a key, a turn: ui/input.c input) */
    uint8_t any_btn;
    uint8_t sel_pattern;                             /* SEL pressed outside a step gesture: may clear a whole lane */
    int8_t oct;                                      /* the keys' octave -4..4 */

    uint8_t card;                                    /* a help card on screen: its button + 1 */
    uint8_t ask_arg;
    void (*ask_yes)(void);
    void (*ask_no)(void);
    uint8_t msg_kind, msg_no;
    uint32_t msg_until;
    uint32_t undo_tip;                               /* the footer says GLO+OCT- undo till then (an edit undo can take
                                                      * back: ui/say.c say_as; a tester never found the undo, 2026-12-04) */
    uint32_t touch_until;

    uint8_t rec_armed;                               /* REC tapped while stopped: step record */
    uint8_t cursor;                                  /* step record: the step the keys write */
    uint8_t freeplay;                                /* Steps, SEQ tapped: the keys play the track (REC records them),
                                                      * the steps still shown; SEQ tapped again, or leaving Steps, ends it
                                                      * (LOOM 45e16aed) */
    uint8_t srec_down;                               /* step record: the keys of the chord being written still down */
    uint8_t srec_origin, srec_trk, srec_pat;
    uint16_t srec_span;                              /* steps spanned by the held melodic chord; 0 after navigation */
    uint8_t rec_held, rec_latched;                   /* REC down while playing (its release latches a tap); REC + PLAY
                                                      * latched it too */
    uint32_t play_t;
    uint8_t wv_step;                                 /* WEAVE's Steps: the step held (0xFF none) */
    uint16_t wv_held, wv_latched;                    /* the WEAVE track's keys: the tracks woven now (seq.wv_live) */
    uint16_t wv_last;                                /* the tracks last woven by a key: what a tapped WEAVE step takes */

    uint8_t px_mode;                                 /* a throw at both groups: PXB_* */
    uint8_t last_inst;                               /* the instrument track selected last (the FX pages audition it) */
    uint32_t punch_latched;
    uint32_t px_held, px_ms;                         /* the throws the keys and MIDI in hold (ui/keys.c punch_fx), when white 16
                                                      * went down */
    uint16_t solo;                                   /* the tracks soloed at the mixer (bit t) */
    uint16_t solo_lat;                               /* the tracks HOME + a black key soloed: they stay soloed */
    uint8_t solo_tap_trk, solo_tap_mut;              /* Mix: the last tap's track, the state it changed + 1 (0: none),
                                                      * and when it was let go (a double tap) */
    uint32_t solo_tap_t;

    uint8_t preset_own;                              /* 1: preset_i is the picked track's sound: Band loaded it, and no
                                                      * other sound since (band_sound); 2, 4 ..: that load and the ones
                                                      * before it undone, one bit up for each (undo_one);
                                                      * past seven it is forgotten, and Band shows the place of the
                                                      * factory sound of its name */
    uint8_t band_role, band_eng;                     /* what Band's list is narrowed to: 1 + a role (RL_*) and an entry
                                                      * of its engines (band_eng_word); 0: all */
    uint16_t preset_i, pick_preset;               /* (more than 255 presets and user slots) */
    uint8_t pick_engine, pick_slot, pick_weave, pick_save;   /* (pick_save: SAVE TO's slot) */
    uint8_t pick_kit, pick_kslot;                    /* a kit track's KIT (0..3 factory, 4.. user; NKITS: custom) and
                                                      * SAVE KIT */
    uint8_t pick_bt;                                 /* Bluetooth audio's FORGET: the remembered device */
    uint8_t pick_clear, pick_paste;                  /* Steps' CLEAR (notes, locks, both) and PASTE (the copy, its
                                                      * locks only): kept from list to list */
    int8_t pick_shift, pick_rot;                     /* SHIFT NOTES' semitones (-24..24) and ROTATE's steps (-16 left ..
                                                      * 16 right), never 0 (0: the first's, 1); kept too */
    uint8_t name_slot;

    uint8_t playing;
    uint8_t scene_seen;
    uint8_t scene_pg;                                /* Arrange, Song: the white keys are scenes 1-16 (0) or 17-32 (1) */
    uint8_t scene_from, scene_made;                  /* the scene playing before the last scene made (0xFF none: a
                                                      * key's press, the knob's, MIDI's), and whether a key's press
                                                      * made the scene (a copy) */

    uint8_t thr_edit;                                /* the THROW track's Throws page reached from EDIT's pages: past the
                                                      * track with ALGORITHM, EDIT's again (track_select) */
    uint8_t alg_from;                                /* the FX or EDIT page ALGORITHM turned from onto a track without it
                                                      * (THROW, a MIDI track: Throws; COND, WEAVE: P_NOFX), for
                                                      * the next (0: none) */
    uint8_t cat_k, cat_n;                            /* the centre catch: the knob holding at its centre + 1 (0 none),
                                                      * the detents it still holds for (ui/knobs.c centre_catch) */
    uint8_t mod_pat;                                 /* the MOD page: the pattern it edits when the scene has none */
    uint8_t mod_lane;                                /* the lane picked (ALGORITHM), of the pattern's */
    uint8_t mod_from;                                /* the page the MOD track was reached from (ALGORITHM past it goes
                                                      * back there; P_ARRANGE: none, Steps) (#54) */
    uint8_t mod_learn;                               /* LEARN armed: the next knob turned by hand is a new lane's
                                                      * target (1), the lane picked's new one (2) */
    uint8_t mpick_t, mpick_p, mpick_k;               /* its SEL list's ADD LANE: the track (T1-T8, FX 1, FX 2, the
                                                      * master), its page (of mod_pages), its knob */
    uint16_t mod_tap;                                /* the step last tapped + 1 (KNOB 4 sets its value with no step
                                                      * held: mod_tap_step) and its lane (a pool index + 1) */
    uint8_t mod_tap_l;

    /* the arrays */
    uint8_t pg_last[8];                              /* the page last turned to under each button (by PAGE_BTN's groups;
                                                      * 0: its first): the button opens it again (ui/buttons.c page_button) */
    uint8_t kmode[NKEYS], knote[NKEYS];              /* each held key: KM_*, its note / scene / fx */
    uint32_t btn_t[NB];
    uint32_t enc_t[NE];
    uint32_t key_t[NKEYS];
    uint32_t sig[5];
    char msg[2][32];                             /* (the second part up to 31: "set Weave on the ARP page") */
    char ask_q[48];
} ui;
/* the theme and the page's inks (ui.ink) by the names the drawing reads them by */
#define theme (ui.ink.th)
#define k_now (ui.ink.now)
#define k_tint (ui.ink.tint)
#define k_mid (ui.ink.mid)
#define k_mid_ink (ui.ink.mid_ink)
#define k_th (ui.ink.made_in)
#define THEME_OF_PROJ() (&THEMES[theme_ix()])
#define K_BG theme->bg
#define K_PANEL theme->panel
#define K_PANEL2 theme->panel2
#define K_LINE theme->line
#define K_DIM theme->dim
#define K_FAINT theme->faint
#define K_TEXT theme->text
#define K_NOW_M theme->now_m
#define K_REC theme->rec
#define K_SEL K_TEXT                                  /* the cursor, a held step, the knob last turned */
#define K_NOW k_now
#define K_TINT k_tint
#define K_NOW_T k_mid                                 /* the playhead on an empty step: the ink half thinned */
static int theme_day(void) { return (K_BG >> 5 & 63u) > (K_TEXT >> 5 & 63u); }   /* a light theme (by the greens) */
static uint16_t trk_ink(int t) { return t >= 0 && t < NTRK ? theme->ink[t] : theme->aux; }
static uint16_t ink_mix(uint16_t ink, uint32_t a)    /* the ink at a/16 over the background */
{
    uint32_t pr = K_BG >> 11, pg = K_BG >> 5 & 63u, pb = K_BG & 31u;
    uint32_t r = ink >> 11, g = ink >> 5 & 63u, b = ink & 31u;
    return (uint16_t)(((r * a + pr * (16u - a)) / 16u) << 11 | ((g * a + pg * (16u - a)) / 16u) << 5 |
                      (b * a + pb * (16u - a)) / 16u);
}
static uint16_t trk_tint(int t) { return ink_mix(trk_ink(t), theme->tint); }
static uint16_t col_mix(uint16_t a, uint16_t b, uint32_t s)   /* a moved s/16 of the way to b */
{
    uint32_t ar = a >> 11, ag = a >> 5 & 63u, ab = a & 31u, br = b >> 11, bg = b >> 5 & 63u, bb = b & 31u;
    return (uint16_t)(((ar * (16u - s) + br * s) / 16u) << 11 | ((ag * (16u - s) + bg * s) / 16u) << 5 |
                      (ab * (16u - s) + bb * s) / 16u);
}

/* black or white, whichever stands out more on c: 4.6:1 or better on every theme's k_mid, where the theme's own text and
 * ground both fall short of 4.5:1 on some (a color halfway between the two) */
static float lin_ch(uint32_t v, float top)           /* a channel's light: sRGB's curve, near enough, without a power */
{
    float x = (float)v / top;
    return x * (x * (x * 0.3053f + 0.6822f) + 0.0125f);
}
static uint16_t ink_on(uint16_t c)
{
    float l = 0.2126f * lin_ch(c >> 11, 31.0f) + 0.7152f * lin_ch(c >> 5 & 63u, 63.0f) + 0.0722f * lin_ch(c & 31u, 31.0f) + 0.05f;
    return l * l > 0.0525f ? RGB(0, 0, 0) : RGB(255, 255, 255);   /* (the two contrast ratios are equal at l * l = 0.05 * 1.05) */
}

/* ui's deadlines (msg_until, undo_tip, touch_until): the plat_ms() that something on screen ends at, 0 none. They are
 * compared signed, and ui_frame clears one that has passed, so its age never matters */
static int to_come(uint32_t until)
{
    return until && (int32_t)(until - plat_ms()) > 0;   /* lint_deadline: here alone, a passed one cleared each frame */
}
static uint32_t until_in(uint32_t ms) { const uint32_t t = plat_ms() + ms; return t ? t : 1u; }
static void deadlines_pass(void)
{
    if (!to_come(ui.msg_until))
        ui.msg_until = 0;
    if (!to_come(ui.undo_tip))
        ui.undo_tip = 0;
    if (!to_come(ui.touch_until))
        ui.touch_until = 0;
}
/* the tempo's taps: the white keys tapped with HOME held on Arrange (ui/sound.c tempo_tap; local fork) */
#define TAP_GAPS 4                                   /* the gaps a tempo is the mean of */
#define TAP_RESET_MS 2000u                           /* no tap for this long: the next one starts again */
static struct {
    uint32_t last;                                   /* the last tap counted (plat_ms) */
    uint16_t gap[TAP_GAPS];                          /* the gaps between the last taps, ms, the newest first */
    uint8_t taps;                                    /* the taps of the measurement going on (0: none) */
} tap;

/* SEL: the screen as a list: the page's knobs, then its actions */
enum { LK_KNOB, LK_MORE, LK_ACTION, LK_PICK, LK_NOTE, LK_HEAD, LK_MENU };   /* LK_NOTE: a line that says what to do;
                                                                    * LK_HEAD: a section's name (neither ever picked);
                                                                    * LK_MENU: a submenu (its id an SM_*), SEL opens it */
enum { A_CLEAR_NOTES, A_CLEAR_LOCKS, A_CLEAR_BOTH, A_COPY_PAT, A_PASTE_PAT, A_DUP_BAR,
       A_ENGINE, A_PRESET, A_SCRAMBLE, A_SAVE_PRESET, A_INIT, A_FOLLOW, A_INSERT_SLOT, A_DELETE_SLOT, A_CLEAR_SONG,
       A_PLAY_SONG, A_PROJ1, A_PROJ_LAST = A_PROJ1 + NPROJ - 1, A_NEW_PROJ, A_USB_AUDIO, A_CLEAR_SCENE, A_PANIC, A_EFFECT, A_REMOVE_NOTE,
       A_COUNT_IN, A_PLAYMODE, A_FTYPE, A_FX_HP, A_FX_LP, A_FX_SEND, A_WEAVE, A_THEME, A_PUMP_BY, A_PUMP_REL,
       A_PUMP_ACC, A_LEVEL, A_SCENE_AT, A_SAVE_TO, A_AUTOSAVE, A_RANDOM_SOUNDS, A_MIDI_OUT, A_LOOP_FREE, A_COPY_BAR,
       A_COPY_STEP, A_PASTE_BAR, A_PASTE_STEP, A_PASTE_LOCKS, A_DOUBLE, A_CLEAR_STEP_LOCKS, A_CC_OUT, A_SCENES_OUT,
       A_KIT, A_SAVE_KIT, A_MIDI_CC, A_USB_HOST, A_BT_MIDI, A_BT_ADEV, A_BT_DEVICE, A_BT_DEV, A_BT_LOOK,
       A_BT_FORGET, A_BT_DISCONNECT, A_CLEAR, A_ROTATE, A_PASTE, A_COPY_EMPTY, A_CLEAR_BAR,
       A_COPY_SOUND, A_PASTE_SOUND, A_COPY_KEY, A_PASTE_KEY, A_COPY_SCENE, A_PASTE_SCENE, A_DUP_SLOT, A_KIT_FILTER,
       A_SHIFT, A_LARGE_TYPE, A_CC_IN, A_OTHER_CH, A_MOD_VIEW,
       A_MOD_LANE, A_MOD_REMOVE, A_MOD_CLEAR, A_MOD_TRK, A_MOD_PG, A_MOD_KNOB, A_MOD_ADD, A_MOD_LEARN,
       A_MOD_KIND, A_MOD_TTRK, A_MOD_TPG, A_MOD_TKNOB, A_MOD_TLEARN, A_GO_FX1, A_GO_FX2, A_SLOT_X1, A_SLOT_X2, A_SLOT_X3,
       A_SLOT_X4, A_MIDI_CH, A_LOOP_LEAD, A_RISE, A_CUT, A_TAIL,
       A_ME_TGT1, A_ME_SUS1, A_ME_LOOP1, A_ME_TGT2, A_ME_SUS2, A_ME_LOOP2, A_DEL_BAR, A_CLEAR_STEP, A_CLEAR_SOUND, A_METER, A_KNOTE, A_AUDITION, A_SYNC, A_CONTENT_LED, A_RANDOM_PRESET, A_KEEP, A_LOOP_BAR, NACTIONS };   /* (A_ME_*: the mod envelopes' rows,
                                                     * set as A_SLOT_X* are; A_GO_FX*: Sends' way to GLO's FX 1 and FX 2; A_SLOT_X*: a slot's SEL extras, whose
                                 * rows are named by the effect's own words, not by these) */
_Static_assert(sizeof ACTION_NAME_OFF / sizeof ACTION_NAME_OFF[0] == NACTIONS, "ACTION_NAME_OFF matches NACTIONS");
_Static_assert(NPROJ == 8, "PROJECTS: an action a slot (A_PROJ1 .. A_PROJ_LAST, their names above)");
static const char METER_NAME[NMETER][5] = {"4/4", "3/4", "5/4", "6/4", "7/4", "6/8", "7/8", "12/8"};   /* (MET_*) */
static const name_t CLEAR_WHAT[3] = {N_S_NOTES, N_S_LOCKS, N_S_NOTES_AND_LOCKS};
/* a pick ALGORITHM sets at once (a setting: SEL does nothing on it, HOME goes back), as against a choice SEL
 * then carries out */
_Static_assert(NACTIONS <= 160, "pick_sets bitmask fits 5x32");
static int pick_sets(int a)
{
#define PS_BIT(x, w) (((unsigned)(x) >> 5) == (w) ? (1u << ((x) & 31)) : 0u)
#define PS_WORD(w) ( \
    PS_BIT(A_FOLLOW, w) | PS_BIT(A_USB_AUDIO, w) | PS_BIT(A_COUNT_IN, w) | PS_BIT(A_THEME, w) | \
    PS_BIT(A_LARGE_TYPE, w) | PS_BIT(A_PLAYMODE, w) | PS_BIT(A_FTYPE, w) | PS_BIT(A_FX_HP, w) | \
    PS_BIT(A_FX_LP, w) | PS_BIT(A_FX_SEND, w) | PS_BIT(A_PUMP_BY, w) | PS_BIT(A_PUMP_REL, w) | \
    PS_BIT(A_PUMP_ACC, w) | PS_BIT(A_LEVEL, w) | PS_BIT(A_SCENE_AT, w) | PS_BIT(A_AUTOSAVE, w) | \
    PS_BIT(A_MIDI_OUT, w) | PS_BIT(A_MIDI_CH, w) | PS_BIT(A_LOOP_FREE, w) | PS_BIT(A_CC_OUT, w) | \
    PS_BIT(A_SCENES_OUT, w) | PS_BIT(A_MIDI_CC, w) | PS_BIT(A_USB_HOST, w) | PS_BIT(A_KIT_FILTER, w) | \
    PS_BIT(A_CC_IN, w) | PS_BIT(A_OTHER_CH, w) | PS_BIT(A_MOD_VIEW, w) | PS_BIT(A_LOOP_LEAD, w) | \
    PS_BIT(A_RISE, w) | PS_BIT(A_CUT, w) | PS_BIT(A_TAIL, w) | PS_BIT(A_METER, w) | PS_BIT(A_ME_TGT1, w) | \
    PS_BIT(A_ME_SUS1, w) | PS_BIT(A_ME_LOOP1, w) | PS_BIT(A_ME_TGT2, w) | PS_BIT(A_ME_SUS2, w) | \
    PS_BIT(A_ME_LOOP2, w) | PS_BIT(A_MOD_TRK, w) | PS_BIT(A_MOD_PG, w) | PS_BIT(A_MOD_KNOB, w) | \
    PS_BIT(A_MOD_KIND, w) | PS_BIT(A_MOD_TTRK, w) | PS_BIT(A_MOD_TPG, w) | PS_BIT(A_MOD_TKNOB, w) | \
    PS_BIT(A_KNOTE, w) | PS_BIT(A_AUDITION, w) | PS_BIT(A_BT_MIDI, w) | PS_BIT(A_SLOT_X1, w) | \
    PS_BIT(A_SLOT_X2, w) | PS_BIT(A_SLOT_X3, w) | PS_BIT(A_SLOT_X4, w) | PS_BIT(A_SYNC, w) | PS_BIT(A_CONTENT_LED, w) | \
    PS_BIT(A_KEEP, w))
    static const uint32_t M[5] = {PS_WORD(0), PS_WORD(1), PS_WORD(2), PS_WORD(3), PS_WORD(4)};
#undef PS_WORD
#undef PS_BIT
    return (unsigned)a < NACTIONS && (M[(unsigned)a >> 5] >> (a & 31) & 1u);
}
/* a MIDI track's eight rows of A_MIDI_CC: each knob's CC (ui.c list_midi_knob reads the digit back) */
static const name_t MIDI_CC_ROW[8] = {N_S_KNOB_1_CC, N_S_KNOB_2_CC, N_S_KNOB_3_CC, N_S_KNOB_4_CC, N_S_KNOB_5_CC,
                                           N_S_KNOB_6_CC, N_S_KNOB_7_CC, N_S_KNOB_8_CC};
/* the weave's ways (pattern.h WV_*): what this pattern keeps of itself */
NAMES_H(WEAVE_NAME, NWV, "bars", "steps", "rhythm", "pitch");
#define LIST_ROWS 40                  /* (HOME's, EDIT's: their pages' knobs, their actions, the sections' names) */
#define LIST_RH (LARGE ? 26 : 20)     /* a row (large type: taller, about seven on the screen); a section's name LIST_HH */
#define LIST_HH (LARGE ? 20 : 14)
static struct {
    uint8_t open, n, sel, top;
    uint8_t bt;                                      /* a Bluetooth list instead of the page's: 1 audio, 2 MIDI devices
                                                      * (BLUETOOTH's: HOME goes back there) */
    uint8_t hold;                                    /* a device list's LOOK AGAIN was picked: its row stays picked while
                                                      * a scan's restart moves the rows under it, until a move does */
    uint8_t sub;                                     /* the submenu open (SM_*), SM_TOP: the button's own list */
    uint8_t step;                                    /* the rows are a held step's own (list_open's step branch, recorded
                                                      * there): a page's list is not, even on a kit's sound page with a
                                                      * step down */
    struct { text_t name; char val[28]; uint8_t kind, id, off, note, two; } row[LIST_ROWS];   /* off: shown dimmed, its
                                                      * place kept (PASTE before a copy); SEL says why. note: a REMOVE
                                                      * row's note or sound (two rows may display the same name). two: an on / off row's
                                                      * switch (1 off, 2 on; list_two), 0 none */
} lst;
/* a row SEL opens (a submenu, a list of devices): its glyph an arrow, its hint SEL open */
static int row_opens(int i)
{
    const int k = lst.row[i].kind, id = lst.row[i].id;
    return k == LK_MENU || (k == LK_ACTION && (id == A_BT_ADEV || id == A_BT_DEVICE));
}
/* the submenus: GLO's PROJECTS and SETTINGS (BLUETOOTH, MIDI, SCREEN, PLAYING; ADVANCED in a debug build) and a
 * page's knobs (SM_PAGE + the page) under a list's actions. HOME goes up one (LOOM 8965f3a1) */
enum { SM_TOP, SM_PROJECTS, SM_SETTINGS, SM_BT, SM_MIDI, SM_SCREEN, SM_PLAYING, SM_ADVANCED, SM_LFOT, SM_PAGE = 64 };   /* (SM_LFOT:
                                                  * the LFO's targets) */
NAMES_H(SM_NAME, SM_LFOT + 1, "", "Projects", "Settings", "Bluetooth", "MIDI", "Screen",
                                                     "Playing", "Advanced", "LFO Target");
static int sm_parent(int s) { return s >= SM_BT && s <= SM_ADVANCED ? SM_SETTINGS : SM_TOP; }
static text_t list_title(void);                /* (below: the list's name, in the header) */
static void list_scroll(int open);
/* the row picked again by what it is: a device list's rows move under the pick as a scan finds and loses devices, so
 * the row an action was taken on is found again rather than left to a row number that now names another. 1: found */
static int list_refind(uint8_t kind, uint8_t id)
{
    for (int r = 0; r < lst.n; r++)
        if (lst.row[r].kind == kind && lst.row[r].id == id) {
            lst.sel = (uint8_t)r;
            list_scroll(0);
            return 1;
        }
    return 0;
}

/* the undo: a history of stages (undo.c), whatever was changed: a pattern with its locks, a track's sound (or T2-T8
 * at once), the master, or the arrangement (song, scenes, weave); GLO + OCT- steps back, GLO + OCT+ forward
 * (upstream: one stage, HOME + REC / HOME + PLAY). (local fork, rated-320,
 * from the 2026-10-24 work, tag undo-patches-20261024) At most UNDO_N stages; the newest UNDO_FLOOR kept, so the
 * history holds that many of the largest without lanes (UH_BYTES); a stage keeps only what it changed once closed. */
enum { U_PAT, U_SOUND, U_MASTER, U_ARR, U_XL, U_MOD, U_TAKE };   /* (U_MOD, ours, S22: the MOD patterns and the scenes'
                                       * MOD column, with a MOD pattern's lanes (UH_REC in k.n) or not -- upstream has no
                                       * undo. U_TAKE: all a recording wrote, records alone) */
/* A stage's lanes are its records (undo.c), a lane_t each as it was, cut after its last value: used's top five bits how
 * many fours of values it has room for (the longer of its two sides once the stage is closed), gen its place in the pool,
 * used 0: there was none there (trk, pat and param the lane the change made). An open stage has every lane of its
 * pattern; closed, those the change made, wrote or took away, however many. An undo or a redo swaps each with what is in
 * its place (ui/stages.c lanes_swap). No two have the same place, so a stage has NLANE at most. A take's stage has room
 * for 64 values in each, and beside them its steps, weave steps and lengths: seq.h take_t */
/* (ours, S1) a pattern's stage images it, as its steps live on pages no stage can name: its eight setting bytes, then its
 * 256 steps through pat_st (a quarter with no page reads as zeros), filled from the live pattern at open, close and
 * apply (ui/stages.c undo_img_fill, in proj_stage) */
#define UNDO_PAT (TPAT_SET + PAT_STEPS * sizeof(step_t))
#define UNDO_FLOOR 2                /* two worst-case stages guaranteed, lanes aside; up to sixteen compact patches */
#define UNDO_MAX2(a, b) ((a) > (b) ? (a) : (b))
#define UNDO_ARR (sizeof(song_t) + sizeof(scene_t) * NSCENE + sizeof(wvpat_t) * NPATT)
#define UNDO_STAGE_MAX UNDO_MAX2(UNDO_MAX2(UNDO_PAT, (NTRK - 1) * sizeof(trk_t)), UNDO_MAX2((size_t)NMS, UNDO_ARR))
#define UH_BYTES 9816u
#include "undo.c"
_Static_assert(UH_BYTES >= UNDO_FLOOR * (UH_HDR + UNDO_STAGE_MAX), "the newest UNDO_FLOOR fit, lanes aside");
_Static_assert(UH_HDR + UNDO_PAT + NLANE * sizeof(lane_t) <= UH_BYTES && sizeof pats.mod + sizeof pats.scene_mod == 48,
               "a pattern's stage (a MOD pattern's is smaller) fits with every lane of the pool");
_Static_assert(2 * UH_HDR + (NTRK - 1) * sizeof(trk_t) + NLANE * sizeof(lane_t) <= UH_BYTES,
               "every lane of the pool, dropped by a sound change, fits the history with the sounds it is joined to");
_Static_assert(2 * UH_HDR + UNDO_PAT + NLANE / 2 * sizeof(lane_t) + UNDO_ARR <= UH_BYTES,
               "COPY TO EMPTY's two stages fit: the copy has no more lanes than its source, so half the pool");
_Static_assert(offsetof(lane_t, used) == 0 && offsetof(lane_t, val) == UH_RHEAD && NQUART < 8 && NLANE <= 255 &&
               PAGE_STEPS / 4 < 32, "a lane is a record: its page and room in used, its place in gen");
_Static_assert(TK_STEP == UH_R15 && sizeof(take_t) == 15 && TK_STEP > NQUART && TK_LEN < 8,
               "a take's step, weave step and length are records, none of them a lane's");
#define REC_LANE(p) (((p)[0] & 7u) < TK_STEP)
static uint8_t *lane_rec(int i, uint32_t *o, lane_t *l)   /* the lane of stage i's record at *o, *o on to the next one; 0
                                                      * past the last */
{
    uint8_t *p;
    while ((p = uh_rec(i, *o)) != 0 && !REC_LANE(p))
        *o += UH_RLEN(p);
    if (p) {
        memset(l->val, LOCK_NONE, PAGE_STEPS);
        memcpy(l, p, UH_RLEN(p));
        l->used &= 7u;
        *o += UH_RLEN(p);
    }
    return p;
}
/* steps being moved (a step held, OCT-/OCT+: ui/steps_move.c step_move) or just pasted (PASTE STEP): where they came from and how
 * far they are. The undo's open U_PAT stage holds the pattern as it was before, raw in uh_buf until close, so each
 * preview is rebuilt from it. pg: the pattern's pages as it was (the stage image has no page list). keys: the original
 * physical keys still down (bits of the bar they were held on, smv.base), separate from the destinations shown. */
static struct {
    uint8_t on, copy;                                /* copy: PASTE STEP's, from src of track strk's pattern spt */
    uint8_t snd;                                     /* a kit: the sound moved, 0xFF the whole step */
    uint8_t rot;                                     /* ROTATE's: every step of the pattern, not set's */
    uint16_t rk;                                     /* ROTATE's: ui/stages.c rot_key when its preview opened */
    uint8_t base, first;                             /* the bar's first step they were held on, the first key */
    uint8_t pg;                                      /* the pattern's quarters with a page before the move */
    uint8_t src, strk, spt;
    uint16_t set, keys;                              /* the keys held then (bits); keys: those still down */
    int16_t d;                                       /* steps moved so far */
    int16_t d0;                                      /* steps moved before this stage (an edit mid-gesture) */
} smv;
enum { CK_PAT, CK_BAR, CK_STEP };
static const name_t END_NAME[NENDING] = {N_S_NONE, N_S_RISER, N_S_CUT};   /* how a song slot ends (slot_ending) */
static const name_t END_LEN[2][3] = {{N_S_1_BAR, N_S_2_BARS, N_S_4_BARS}, {N_S_1_BEAT, N_S_2_BEATS, N_S_1_BAR}};   /* the riser's
                                                  * length (rise 1..3), the cut's (slot_cut 1..3) */
static const name_t TAIL_NAME[NTAIL] = {N_S_CUT, N_S_1_BEAT, N_S_1_BAR, N_S_2_BARS};
static uint8_t loop_lead = 4;                    /* LOOP LEAD-IN: the bars before the change a loop of it plays
                                                 * (SEQ + PLAY on Song; 2, 4 or 8; not saved) */
static uint8_t clip_ok, clip_trk, clip_pat, clip_kind, clip_from;   /* COPY PATTERN / BAR / STEP: which (CK_*: the
                                                 * bar's or the step's first step), read at PASTE (no copy kept: the
                                                 * pool is short) */
static uint8_t snd_clip, key_clip, key_clip_k, scene_clip;   /* COPY SOUND (the track + 1), COPY DRUM (the kit track + 1,
                                                 * its key), COPY SCENE (the scene + 1): read at PASTE, as above */
static int content_kind(int trk);
/* a step copy armed and in the slot, on the Steps page, for a track a tap writes steps on **of the copy's content
 * kind**: what the line above the grid names, the frame's hash carries and a tap pastes (ui/edits.c tap_copy_at). A kit's
 * copy is live on a kit, a note step's on a note track or the conductor's Steps, a throw's on the throw track; a copy
 * of the other kind is not
 * named there (and a track of the other kind ends it, ui.c's frame) */
static int copy_step_live(int trk)
{
    return ui.in.tap_copy && clip_ok && clip_kind == CK_STEP && ui.page == P_STEPS &&
           (trk < NTRK || trk == AUX_PUNCH || trk == AUX_BRAIN) &&
           content_kind(trk) == content_kind(clip_trk);
}
