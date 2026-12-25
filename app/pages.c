/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8's pages: the state the input layer (ui.c) and the screen share, and the drawing. Part of the unity
 * build, after project.c and before ui.c; the host simulator includes it too. Polly's framework: a header
 * (the page, the tempo, REC, unsaved; messages and questions in an alert box), the main band (the page's
 * picture), the tag (where you are: track > pattern > scene, the page dots), the four knobs' strip (with
 * the track's ink under the values), the encoders' line and the footer (what the keys do here).
 * Each band is drawn only when what it shows changed (a hash of it). Over the main band: a help card (a
 * button held alone), a list (SEL). The look: below. */

/* The look: a theme (THEMES[]), and in every theme each instrument track its own ink, so the steps, the arrange
 * rows and the mix say whose they are at a glance. On a track's pages its ink is K_NOW (solid: sounding now, the
 * playhead, the picture's line, the background's colour as text on it) and K_TINT (its ink thinned over the
 * background: the steps with notes). Red (K_REC) only for recording, locks and questions. */
#include "scope_view.h"                              /* the Engine page's waveform, held still */
#include "cards.h"                                   /* unified BPE+LZ pool: BPE_*, S_* offsets, CARD (tools/gen_cards.py) */
#define BPE_PTR 0xFFFFu
#define BPE_NULL 0xFFFEu
/* Unpack one NUL-terminated BPE+LZ string from *psrc into dst (up to lim-1 chars), advancing *psrc past NUL. */
static __attribute__((noinline)) char *bpe_next(char *dst, uint32_t lim, const uint8_t **psrc)
{
    const uint8_t *src = *psrc, *rp = 0;
    uint8_t stk[BPE_STK_MAX], rn = 0;
    char *end = dst + (lim ? lim - 1u : 0u);
    int sp = 0;
    for (;;) {
        uint8_t c;
        if (sp)
            c = stk[--sp];
        else if (rn) {
            c = *rp++;
            rn--;
        } else {
            c = *src++;
            if (!c) {
                *dst = 0;
                *psrc = src;
                return dst;
            }
            if (c < 32u) {
                uint32_t b1 = *src++, d;
                if (c < 30u) {
                    uint32_t k = ((uint32_t)(c - 1u) << 8) | b1;
                    rn = (uint8_t)(3u + (k & 3u));
                    d = 1u + (k >> 2);
                    rp = src - 2u - d;
                } else {
                    uint32_t b2 = *src++;
                    rn = (uint8_t)(4u + (b2 >> 4));
                    d = 1u + (b1 | ((b2 & 0x0Fu) << 8) | ((uint32_t)(c - 30u) << 12));
                    rp = src - 3u - d;
                }
                continue;
            }
        }
        if (c >= 128u) {
            stk[sp++] = BPE_PAIR[c - 128u][1];
            stk[sp++] = BPE_PAIR[c - 128u][0];
        } else if (dst < end) {
            *dst++ = (char)c;
        }
    }
}
static __attribute__((noinline)) char *bpe_cat_n(char *dst, uint16_t off, uint32_t lim)
{
    const uint8_t *src = BPE_TEXT + off;
    return bpe_next(dst, lim, &src);
}
static __attribute__((noinline)) char *bpe_cat(char *dst, uint16_t off)
{
    return bpe_cat_n(dst, off, BPE_STR_MAX + 1u);
}
static const char *bpe_str(uint16_t off, char *buf)
{
    bpe_cat(buf, off);
    return buf;
}
/* Return 1 if s starts with the unpacked string at BPE offset off (zero stack string buffer). */
static __attribute__((noinline)) int bpe_has_prefix(const char *s, uint16_t off)
{
    const uint8_t *src = BPE_TEXT + off, *rp = 0;
    uint8_t stk[BPE_STK_MAX], rn = 0;
    int sp = 0;
    for (;;) {
        uint8_t c;
        if (sp)
            c = stk[--sp];
        else if (rn) {
            c = *rp++;
            rn--;
        } else {
            c = *src++;
            if (!c)
                return 1;
            if (c < 32u) {
                uint32_t b1 = *src++, d;
                if (c < 30u) {
                    uint32_t k = ((uint32_t)(c - 1u) << 8) | b1;
                    rn = (uint8_t)(3u + (k & 3u));
                    d = 1u + (k >> 2);
                    rp = src - 2u - d;
                } else {
                    uint32_t b2 = *src++;
                    rn = (uint8_t)(4u + (b2 >> 4));
                    d = 1u + (b1 | ((b2 & 0x0Fu) << 8) | ((uint32_t)(c - 30u) << 12));
                    rp = src - 3u - d;
                }
                continue;
            }
        }
        if (c >= 128u) {
            stk[sp++] = BPE_PAIR[c - 128u][1];
            stk[sp++] = BPE_PAIR[c - 128u][0];
        } else if ((uint8_t)*s++ != c) {
            return 0;
        }
    }
}

typedef struct {
    const char *name;
    uint16_t bg, panel, panel2, line, faint, dim, text, now_m, rec, aux;
    uint16_t ink[NTRK];
    uint8_t tint, mid;                                /* the ink's share over the background, of 16 */
} theme_t;
/* the themes (Setup: THEME; the project keeps it in rsv[1]: theme_ix); b/w is the default */
static const theme_t THEMES[] = {
    {"tape deck", RGB(24, 18, 14), RGB(44, 34, 26), RGB(70, 56, 42), RGB(74, 60, 46), RGB(120, 100, 80),
     RGB(190, 170, 140), RGB(244, 230, 200), RGB(150, 130, 104), RGB(230, 70, 40), RGB(150, 250, 40),
     {RGB(230, 180, 50), RGB(214, 96, 48), RGB(160, 170, 70), RGB(70, 170, 160), RGB(110, 150, 200), RGB(180, 110, 150),
      RGB(210, 170, 120), RGB(150, 190, 150)}, 6, 9},
    {"blueprint", RGB(16, 48, 104), RGB(24, 62, 128), RGB(40, 84, 156), RGB(60, 100, 170), RGB(110, 140, 200),
     RGB(170, 195, 235), RGB(240, 246, 255), RGB(130, 160, 215), RGB(255, 110, 90), RGB(240, 114, 255),
     {RGB(255, 150, 190), RGB(120, 240, 230), RGB(255, 200, 80), RGB(180, 240, 120), RGB(255, 170, 110),
      RGB(210, 180, 255), RGB(240, 120, 120), RGB(200, 230, 200)}, 6, 11},
    {"b/w", RGB(0, 0, 0), RGB(30, 30, 34), RGB(58, 58, 64), RGB(60, 60, 66), RGB(96, 96, 102),
     RGB(150, 150, 156), RGB(235, 235, 238), RGB(130, 130, 138), RGB(232, 44, 38), RGB(150, 250, 40),
     {RGB(255, 92, 170), RGB(40, 204, 192), RGB(244, 200, 60), RGB(104, 152, 255), RGB(255, 136, 64),
      RGB(40, 175, 80), RGB(178, 136, 255), RGB(214, 176, 136)}, 6, 9},
    /* (new ones go at the end: a saved setting is an index. paper is the light one: its text is darker than its ground) */
    {"paper", RGB(238, 232, 218), RGB(218, 210, 194), RGB(192, 183, 165), RGB(180, 170, 152), RGB(142, 132, 116),
     RGB(92, 84, 72), RGB(28, 24, 20), RGB(112, 102, 90), RGB(208, 8, 16), RGB(30, 36, 130),
     {RGB(192, 16, 128), RGB(0, 80, 96), RGB(128, 100, 0), RGB(24, 64, 224), RGB(168, 60, 0), RGB(16, 112, 32),
      RGB(136, 40, 208), RGB(72, 40, 32)}, 6, 10},
    {"phosphor", RGB(2, 18, 10), RGB(8, 38, 22), RGB(18, 66, 40), RGB(22, 72, 44), RGB(48, 112, 74),
     RGB(104, 178, 130), RGB(208, 255, 216), RGB(84, 150, 108), RGB(255, 62, 48), RGB(255, 176, 248),
     {RGB(70, 240, 110), RGB(255, 190, 50), RGB(60, 210, 220), RGB(200, 240, 70), RGB(255, 140, 80),
      RGB(110, 160, 255), RGB(230, 220, 170), RGB(190, 140, 240)}, 6, 9},
    {"dusk", RGB(30, 18, 50), RGB(50, 34, 78), RGB(80, 58, 116), RGB(82, 60, 118), RGB(126, 102, 164),
     RGB(182, 162, 212), RGB(250, 236, 246), RGB(150, 128, 186), RGB(255, 56, 56), RGB(170, 250, 90),
     {RGB(255, 130, 180), RGB(255, 176, 70), RGB(90, 200, 230), RGB(190, 130, 255), RGB(255, 220, 130),
      RGB(100, 215, 160), RGB(250, 130, 90), RGB(24, 160, 248)}, 7, 10},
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
static const theme_t *theme = &THEMES[THEME_BW];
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
static uint16_t k_now, k_tint, k_mid, k_mid_ink;      /* (k_mid_ink: what is read on k_mid, ink_on) */
static const theme_t *k_th;                           /* the theme k_now .. were made in */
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
static const char *const PAGE_NAME[NPAGES] = {"Arrange", "Song", "Band", "Steps", "Feel", "Euclid", "Engine", "Notes", "Output", "Sub", "Amp env",
                                              "Filter", "Filter env", "Kit filter", "Mod env 1", "Mod env 2", "Insert 1", "Insert 2", "Sends", "FX I",
                                              "FX II", "Throws", "LFO", "LFO 2", "Players", "Players 2", "Hold", "Weave", "Mix",
                                              "Master EQ", "Master FX", "Master filter", "Master out", "LFO", "Setup", "Debug",
                                              "Lanes", "Effects"};
static char *s_cat(char *b, const char *s);
static char *num_s(uint32_t v, char *b);
static const char *const GLFO_SHAPE[NGS + 1] = {"off", "sine", "triangle", "saw up", "saw down", "square", "random", "pump"};
static const char *const GLFO_DEST[NGD] = {"cutoff", "reso", "pitch", "pan", "volume", "FX I", "FX II", "insert 1"};
static void glfo_rate_text(int v, char *t)       /* synth.c glfo_hz: 16 bars .. 1/16 synced, then 0.02 .. 10 Hz */
{
    static const char *const SYNC[GL_SYNC_N] = {"16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8",
                                               "1/16"};
    if (v < GL_SYNC_N) {
        s_cat(t, SYNC[v]);
        return;
    }
    {
        uint32_t c = (uint32_t)(0.02f * fm_exp2f((float)(v - GL_SYNC_N) * (8.96578428f / 118.0f)) * 100.0f + 0.5f);
        char *e = num_s(c / 100u, t);
        *e++ = '.';
        *e++ = (char)('0' + c / 10u % 10u);
        *e++ = (char)('0' + c % 10u);
        bpe_cat(e, S_HZ);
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
    {B_LFO, P_LFO, 2}, {B_ARP, P_PLAYERS, 4}, {B_GLO, P_MIX, 8}, {B_SEQ, P_MOD, 1}};   /* (ranges of the enum; FX I
                                                     * and FX II are GLO's: page_group, grp_page -- upstream 3574aca;
                                                     * the last: the MOD track's, page_button) */
#define NPAGE_BTN (sizeof PAGE_BTN / sizeof PAGE_BTN[0])
#define G_GLO 7                                      /* (PAGE_BTN's GLO, EDIT) */
#define G_EDIT 2
#define G_FX 4
static int page_group(int p)
{
    if (p == P_FX1 || p == P_FX2)                    /* (FX I and FX II: GLO's, after Mix) */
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
static const char *const BTN_LABEL[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ",
                                          "PLAY", "REC", "OCT-", "OCT+"};

/* the tracks: 1-8, then the aux tracks (the tag's short names, the pages' long ones) */
static const char *const TRACK_NAME[NALLTRK] = {"T1", "T2", "T3", "T4", "T5", "T6", "T7", "T8", "COND", "THROW",
                                                "FX I", "FX II", "WEAVE"};
static const char *const NOTE_NAME[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
/* the step components (SC_*: the OP-XY's 14, on the white keys with HOME and a step held), their letter on
 * the grid and their name */
static const uint16_t COMP_NAME_OFF[NSC] = {S_NONE, S_PULSE, S_HOLD, S_RATCHET, S_VELOCITY, S_RAMP_UP, S_RAMP_DOWN, S_RANDOM, S_GLIDE, S_BEND, S_TONALITY, S_JUMP, S_CYCLE_LOCK, S_CYCLE_TRICK, S_CYCLE_STEP, S_FLAM};
static const char *const COMP_GLYPH[NSC] = {"", "P", "H", "M", "V", "^", "v", "?", "~", "B", "T", "J", "L", "C", "S",
                                           "F"};
static const char *const VEL_VAL[10] = {"4", "8", "16", "32", "64", "100", "112", "127", "0", "random"};
static const uint16_t RAMP_VAL_OFF[10] = {S_N_2_IN_1_OCT, S_N_3_IN_1_OCT, S_N_4_IN_1_OCT, S_N_5_IN_1_OCT, S_N_6_IN_1_OCT, S_N_2_IN_3_OCT, S_N_3_IN_3_OCT, S_N_4_IN_3_OCT, S_N_5_IN_3_OCT, S_RANDOM};   /* steps over one / three octaves */
static const char *const PORTA_VAL[10] = {"10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "off", "random"};
static const uint16_t BEND_VAL_OFF[10] = {S_DOWN_UP, S_UP_DOWN, S_BUMP_DOWN, S_BUMP_UP, S_SPRING_OUT, S_SPRING_IN, S_FADE_DOWN, S_FADE_UP, S_RANDOM_1, S_RANDOM_2};
static const uint16_t TON_VAL_OFF[10] = {S_IGNORE, S_TRANSPOSE, S_OCT_UP, S_N_5TH_UP, S_N_3RD_UP, S_SEMI_UP, S_SEMI_DOWN, S_SNAP_33, S_SNAP_66, S_SNAP_100};
static const uint16_t JUMP_MOVE_OFF[6] = {S_FORWARD, S_BACK, S_FWD_OR_BACK, S_STAY, S_ALIGN, S_RANDOM};   /* 4..9 */
static const char *const TS_NAME[NTS] = {"1/2", "1", "2", "3", "4", "5", "6", "8", "16"};
static const uint16_t AUDITION_TEXT[3] = {S_OFF, S_WHEN_STOPPED, S_ON};   /* (SETTINGS > PLAYING; LOOM 3f5a8341) */
static int audition(void)                         /* SETTINGS > PLAYING: 0 off, 1 when stopped (the default), 2 on */
{
    return (int)((proj.rsv[9] / AUD_ALWAYS & 3u) + 1u) % 3;   /* (its two bits: 0 when stopped, AUD_ALWAYS, AUD_NEVER) */
}
/* KIT's audition (ui.c kit_tick, #78; LOOM 3f5a8341, 28bb5531, bdcda0ba): a visit to the KIT row; custom (pick_kit NKITS) the
 * track's own kit when it is none of the stored kits (ui.c kit_stored: the factory kits and the user's, by their sounds),
 * first on the row while the visit lasts; the visit is one undo step, taken off to go back to custom (ui.c kit_unvisit) */
#define HEAR_MS 150u                                      /* the knob at rest this long, then the kit loads */
static struct { uint8_t soon, on, trk, from, cust, nst; uint32_t t; } kaud;   /* (from: the row's kit before the visit; nst: the
                                                           * undo history's stages, the visit's step on top) */
static uint8_t kit_stored(int trk);
static const char *const DIR_NAME[NDIR] = {"forward", "reverse", "pingpong", "random"};   /* (Steps' KNOB 4; LOOM 9d5adead) */
static const char *const LIGHTS_NAME[3] = {"off", "on", "keys"};
static const char *const CONTENT_LED_NAME[2] = {"off", "on"};   /* (SETTINGS > SCREEN; app.h content_led) */
/* Setup's CLOCK: the knob's order (internal, receive, send) and the stored SEQ_CLK_* (0, 1 were off, on) */
static const char *const CLOCK_NAME[SEQ_NCLK] = {"internal", "receive", "send"};
static const uint8_t CLOCK_POS[SEQ_NCLK] = {0, 2, 1};                  /* SEQ_CLK_* -> the knob's position */
static const uint8_t CLOCK_AT[SEQ_NCLK] = {SEQ_CLK_INTERNAL, SEQ_CLK_RECEIVE, SEQ_CLK_SEND};
/* REC's CLICK: the knob's order (off, count only, rec only, on) and the stored SEQ_METRO_* (0, 1, 2 were off,
 * rec only, on) */
static const char *const METRO_NAME[SEQ_NMETRO] = {"off", "count only", "rec only", "on"};
static const uint8_t METRO_POS[SEQ_NMETRO] = {0, 2, 3, 1};             /* SEQ_METRO_* -> the knob's position */
static const uint8_t METRO_AT[SEQ_NMETRO] = {SEQ_METRO_OFF, SEQ_METRO_COUNT, SEQ_METRO_REC, SEQ_METRO_ON};
static const char *const ONOFF[2] = {"off", "on"};
static const char *const LINK_NAME[9] = {"off", "T1", "T2", "T3", "T4", "T5", "T6", "T7", "T8"};
static const char *const FOLLOW_NAME[NBM] = {"no", "diatonic", "transpose", "harmony", "degree"};
static const char *const CORE2_NAME[4] = {"one core", "two cores", "lost", "barred"};
static const uint16_t USBA_NAME[2] = {S_FOLLOWS_VOLUME, S_FULL_LEVEL};
static const char *const BRAIN_KNOB[4] = {"key", "scale", "hear", "snap"};   /* (KNOB 3: the link track, "heard on T3";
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
    uint16_t held;                                   /* Steps: the white keys down as steps (bit = cell) */
    uint16_t step_arm;                               /* Steps: the white keys whose hold past a tap has been judged
                                                      * (bit = cell): the copy fires once, while the key is still
                                                      * down, and the release only lets go */
    uint16_t sel;                                    /* the steps a step editor owns: taken once, when it opened (the
                                                      * held mask), and kept independent of the keys still down. One
                                                      * selection for every editor, in sel_bar of pattern sel_pat on
                                                      * track sel_trk, scene sel_scene, page sel_page: a change of any
                                                      * of those points it at other steps, so it never crosses one */
    uint8_t sel_first;                               /* the selection's reference step: the one first pressed (the
                                                      * screens name it, sel_first_step) */
    uint8_t sel_bar, sel_pat;                        /* the bar and pattern it was taken in (a scene change while an
                                                      * editor is open moves neither) */
    uint8_t sel_trk, sel_scene, sel_page;            /* the track, scene and page it was taken on */
    uint8_t sel_kit;                                 /* the track was a kit when it was taken: a kit's lock pages are its
                                                      * keys' and mean other things once it is a synth, so an editor
                                                      * opened on one ends when its track is no longer a kit */
    uint8_t held_first;                              /* the first held step (the one edited) */
    uint8_t held_pg;                                 /* the held step's second page of knobs (SELECT): 0, or 1 its nudge */
    uint8_t held_used;                               /* a held step was edited: its release toggles nothing */
    uint8_t held_multi;                              /* more than one step has been held since the first: no release
                                                      * toggles a step */
    uint8_t len_key;                                 /* a later step held with the first alone, + 1: let go with
                                                      * nothing edited, the first's length to it (0 none) */
    uint8_t tap_copy;                                /* the copy (clip_*, CK_STEP) is what a tap writes: a step held
                                                      * past a tap arms it; playing a note or a sound, a menu copy,
                                                      * leaving the page, chord mode or a project load names something
                                                      * else and the copy is gone (no exit press) */
    uint8_t ed;                                      /* the editor open on the selection: ED_*, one at a time (0
                                                      * none). It stays open when the steps are let go: HOME (or a
                                                      * context that moves) closes it */
    uint8_t edpg;                                    /* the effective lock page + 1: where the knobs lock and what
                                                      * SELECT, the crumb, the footer and the drawing redraw read
                                                      * (0 none). A kit's white key alone sets it for as long as
                                                      * its keys are down: a temporary page, no editor (ed) and no
                                                      * selection of its own */
    uint8_t chance;                                  /* the trick editor's second page, Chances (#75: KNOB 2 / 4 each
                                                      * trick's own chance), 0 the tricks; only with ed ED_TRICK */
    uint8_t chord_pool;                              /* chord mode on a random track: the keys pick the pattern's
                                                      * pool (pattern.h LANE_POOL), not a step's chord */
    uint8_t chord_down;                              /* chord mode: the chord's keys still down (0: the next key
                                                      * starts a fresh chord, replacing the held steps' notes) */
    uint8_t chord[8], nchord;                        /* the keys held together now (notes) */
    uint8_t rem[SN], nrem;                           /* the remembered notes (the last keys held together) */
    uint8_t rem_fx;                                  /* PUNCH: the remembered effect + 1 */
    uint8_t dsound;                                  /* a drum track: the key shown 0..10 */
    uint8_t bar;                                     /* Steps: the bar shown 0..15 */
    uint8_t bar_want, bar_cut;                       /* the bar chosen, which a shorter track shows its last bar for
                                                      * (bar_cut: that bar as shown, 0xFF none): ui.c track_select */
} in_kind_t;
#define NKINDS 4                                     /* (content_kind's CK_*: notes, sounds, effect, none) */
static in_kind_t kinds[NKINDS];                      /* each kind's input state (ui.in is the selected track's) */

/* the input's and the screen's state */
static struct {
    uint32_t btn, keys, btn_used, btn_t[NB];
    uint32_t enc_t[NE];
    uint32_t act_t;
    uint32_t in_n;                                   /* the input events so far (a button, a key, a turn: ui.c input) */
    char msg[2][32];                             /* (the second part up to 31: "set Weave on the ARP page") */
    uint32_t msg_until;
    uint32_t undo_tip;                               /* the footer says GLO+OCT- undo till then (an edit undo can take
                                                      * back: ui.c say_as; a tester never found the undo, 2026-12-04) */
    uint8_t msg_kind, msg_no;
    int8_t touched;
    uint32_t touch_until;
    uint32_t frame;
    uint8_t page;
    uint8_t pg_last[8];                              /* the page last turned to under each button (by PAGE_BTN's groups;
                                                      * 0: its first): the button opens it again (ui.c page_button) */
    uint8_t thr_edit;                                /* the THROW track's Throws page reached from EDIT's pages: past the
                                                      * track with ALGORITHM, EDIT's again (track_select) */
    uint8_t alg_from;                                /* the FX or EDIT page ALGORITHM turned from onto a track without it
                                                      * (THROW, a MIDI track: Throws; COND, WEAVE: P_NOFX), for
                                                      * the next (0: none) */
    uint8_t cat_k, cat_n;                            /* the centre catch: the knob holding at its centre + 1 (0 none),
                                                      * the detents it still holds for (ui.c centre_catch) */
    uint8_t sel_pattern;                             /* SEL pressed outside a step gesture: may clear a whole lane */
    uint8_t any_btn;
    uint8_t card;                                    /* a help card on screen: its button + 1 */
    uint8_t ask;                                     /* a question on screen (SEL yes, HOME no) */
    char ask_q[48];
    void (*ask_yes)(void);
    void (*ask_no)(void);
    uint8_t ask_arg;
    uint8_t dirty;                                   /* the project changed since it was saved */
    in_kind_t in;                                    /* the selected track's kind's input state: kinds[content_kind] */
    int8_t oct;                                      /* the keys' octave -4..4 */
    uint16_t wv_held, wv_latched;                    /* the WEAVE track's keys: the tracks woven now (seq.wv_live) */
    uint16_t wv_last;                                /* the tracks last woven by a key: what a tapped WEAVE step takes */
    uint8_t wv_step;                                 /* WEAVE's Steps: the step held (0xFF none) */
    uint8_t cursor;                                  /* step record: the step the keys write */
    uint8_t rec_armed;                               /* REC tapped while stopped: step record */
    uint8_t freeplay;                                /* Steps, SEQ tapped: the keys play the track (REC records them),
                                                      * the steps still shown; SEQ tapped again, or leaving Steps, ends it
                                                      * (LOOM 45e16aed) */
    uint8_t srec_down;                               /* step record: the keys of the chord being written still down */
    uint16_t srec_span;                              /* steps spanned by the held melodic chord; 0 after navigation */
    uint8_t srec_origin, srec_trk, srec_pat;
    uint8_t rec_held, rec_latched;                   /* REC down while playing (its release latches a tap); REC + PLAY
                                                      * latched it too */
    uint8_t kmode[NKEYS], knote[NKEYS];              /* each held key: KM_*, its note / scene / fx */
    uint32_t key_t[NKEYS];
    uint32_t play_t;
    uint32_t punch_latched;
    uint32_t px_held, px_ms;                         /* the throws the keys hold (ui.c punch_key), when white 16 went down */
    uint8_t px_mode;                                 /* a throw at both groups: PXB_* */
    uint8_t last_inst;                               /* the instrument track selected last (the FX pages audition it) */
    uint16_t solo;                                   /* the tracks soloed at the mixer (bit t) */
    uint16_t solo_lat;                               /* the tracks HOME + a black key soloed: they stay soloed */
    uint8_t solo_tap_trk, solo_tap_mut;              /* Mix: the last tap's track, the state it changed + 1 (0: none),
                                                      * and when it was let go (a double tap) */
    uint32_t solo_tap_t;
    uint16_t preset_i, pick_preset;               /* (more than 255 presets and user slots) */
    uint8_t preset_own;                              /* 1: preset_i is the picked track's sound: Band loaded it, and no
                                                      * other sound since (band_sound); 2, 4 ..: that load and the ones
                                                      * before it undone, one bit up for each (undo_one);
                                                      * past seven it is forgotten, and Band shows the place of the
                                                      * factory sound of its name */
    uint8_t band_role, band_eng;                     /* what Band's list is narrowed to: 1 + a role (RL_*) and an entry
                                                      * of its engines (band_eng_word); 0: all */
    uint8_t pick_engine, pick_slot, pick_weave, pick_save;   /* (pick_save: SAVE TO's slot) */
    uint8_t pick_kit, pick_kslot;                    /* a kit track's KIT (0..3 factory, 4.. user; NKITS: custom) and
                                                      * SAVE KIT */
    uint8_t pick_bt;                                 /* Bluetooth audio's FORGET: the remembered device */
    uint8_t pick_clear, pick_paste;
    int8_t pick_shift, pick_rot;                     /* SHIFT NOTES' semitones (-24..24) and ROTATE's steps (-16 left ..
                                                      * 16 right), never 0 (0: the first's, 1) */        /* Steps' CLEAR (notes, locks, both), ROTATE (forward, back),
                                                      * PASTE (the copy, its locks only): kept from list to list */
    uint8_t name_slot;
    uint8_t playing;
    uint8_t scene_seen;
    uint8_t scene_pg;                                /* Arrange, Song: the white keys are scenes 1-16 (0) or 17-32 (1) */
    uint8_t scene_from, scene_made;                  /* the scene playing before the last scene made (0xFF none: a
                                                      * key's press, the knob's, MIDI's), and whether a key's press
                                                      * made the scene (a copy) */
    uint32_t sig[5];
    uint8_t mod_pat;                                 /* the MOD page: the pattern it edits when the scene has none */
    uint8_t mod_lane;                                /* the lane picked (ALGORITHM), of the pattern's */
    uint8_t mod_from;                                /* the page the MOD track was reached from (ALGORITHM past it goes
                                                      * back there; P_ARRANGE: none, Steps) (#54) */
    uint16_t mod_tap;                                /* the step last tapped + 1 (KNOB 4 sets its value with no step
                                                      * held: mod_tap_step) and its lane (a pool index + 1) */
    uint8_t mod_tap_l;
    uint8_t mod_learn;                               /* LEARN armed: the next knob turned by hand is a new lane's
                                                      * target (1), the lane picked's new one (2) */
    uint8_t mpick_t, mpick_p, mpick_k;               /* its SEL list's ADD LANE: the track (T1-T8, FX I, FX II, the
                                                      * master), its page (of mod_pages), its knob */
} ui;
/* the tempo's taps: the white keys tapped with HOME held on Arrange (ui.c tempo_tap; local fork) */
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
       A_SLOT_X4, A_MIDI_CH, A_LOOP_LEAD, A_RISE, A_TAIL,
       A_ME_TGT1, A_ME_SUS1, A_ME_LOOP1, A_ME_TGT2, A_ME_SUS2, A_ME_LOOP2, A_DEL_BAR, A_CLEAR_STEP, A_CLEAR_SOUND, A_METER, A_KNOTE, A_AUDITION, A_SYNC, A_CONTENT_LED, A_RANDOM_PRESET, A_KEEP, NACTIONS };   /* (A_ME_*: the mod envelopes' rows,
                                                     * set as A_SLOT_X* are; A_GO_FX*: Sends' way to GLO's FX I and FX II; A_SLOT_X*: a slot's SEL extras, whose
                                 * rows are named by the effect's own words, not by these) */
_Static_assert(sizeof ACTION_NAME_OFF / sizeof ACTION_NAME_OFF[0] == NACTIONS, "ACTION_NAME_OFF matches NACTIONS");
_Static_assert(NPROJ == 8, "PROJECTS: an action a slot (A_PROJ1 .. A_PROJ_LAST, their names above and PROJ_OPEN's)");
static const char METER_NAME[NMETER][5] = {"4/4", "3/4", "5/4", "6/4", "7/4", "6/8", "7/8", "12/8"};   /* (MET_*) */
static const uint16_t CLEAR_WHAT[3] = {S_NOTES, S_LOCKS, S_NOTES_AND_LOCKS};
/* a pick ALGORITHM sets at once (a setting: SEL only leaves the list), as against a choice SEL then carries out */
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
    PS_BIT(A_RISE, w) | PS_BIT(A_TAIL, w) | PS_BIT(A_METER, w) | PS_BIT(A_ME_TGT1, w) | \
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
static const uint16_t MIDI_CC_ROW[8] = {S_KNOB_1_CC, S_KNOB_2_CC, S_KNOB_3_CC, S_KNOB_4_CC, S_KNOB_5_CC,
                                           S_KNOB_6_CC, S_KNOB_7_CC, S_KNOB_8_CC};
/* the weave's ways (pattern.h WV_*): what this pattern keeps of itself */
static const char *const WEAVE_NAME[NWV] = {"bars", "steps", "rhythm", "pitch"};
#define LIST_ROWS 40                  /* (HOME's, EDIT's: their pages' knobs, their actions, the sections' names) */
#define LIST_SHOWN 10                 /* rows of LIST_RH on the screen (a section's name is LIST_HH) */
#define LIST_RH (LARGE ? 26 : 20)     /* (large type: taller rows, about seven on the screen) */
#define LIST_HH (LARGE ? 20 : 14)
typedef union { const char *name; uint16_t off; } list_nm_t;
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
    struct { list_nm_t u; char val[28]; uint8_t kind, id, off, note, bpe; } row[LIST_ROWS];   /* off: shown dimmed, its
                                                      * place kept (PASTE before a copy); SEL says why. note: a REMOVE
                                                      * row's note or sound (two rows may display the same name) */
} lst CR_LIST;
/* the submenus: GLO's PROJECTS and SETTINGS (BLUETOOTH, MIDI, SCREEN, PLAYING; ADVANCED in a debug build) and a
 * page's knobs (SM_PAGE + the page) under a list's actions. HOME goes up one (LOOM 8965f3a1) */
enum { SM_TOP, SM_PROJECTS, SM_SETTINGS, SM_BT, SM_MIDI, SM_SCREEN, SM_PLAYING, SM_ADVANCED, SM_LFOT, SM_PAGE = 64 };   /* (SM_LFOT:
                                                  * the LFO's targets) */
static const char *const SM_NAME[SM_LFOT + 1] = {"", "Projects", "Settings", "Bluetooth", "MIDI", "Screen",
                                                     "Playing", "Advanced", "LFO target"};
static int sm_parent(int s) { return s >= SM_BT && s <= SM_ADVANCED ? SM_SETTINGS : SM_TOP; }
static const char *list_title(void);                /* (below: the list's name, in the header) */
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
 * from the 2026-10-24 work, tag undo-patches-20261024) At most UNDO_N stages; the newest UNDO_FLOOR always kept, so
 * the history holds that many of the largest (UH_BYTES); a stage keeps only what it changed once closed. */
enum { U_PAT, U_SOUND, U_MASTER, U_ARR, U_XL, U_MOD };   /* (U_MOD, ours, S22: the MOD patterns and the scenes'
                                       * MOD column, with a MOD pattern's lanes when k.n -- upstream has no undo) */
#define UNDO_LANES 26                     /* (a pattern's 24 locks, its pool or drum lengths, and its Euclid) */
#define UNDO_IMG (1u + UNDO_LANES * sizeof(lane_t) + 1u)   /* a pattern's lanes in a stage: how many (255: more),
                                       * the lanes, an end mark past the last (a stage's run stops at the zeros past
                                       * both sets: the mark keeps every lane of both in it), zeros */
#define UNDO_BUF (UNDO_LANES + 2)    /* lane_t's for it: the count the last byte of the first, the lanes aligned */
#define UNDO_CNT(l) ((uint8_t *)(l) + sizeof(lane_t) - 1u)   /* the image, its count first */
/* (ours, S1) a pattern's stage images it, as its steps live on pages no stage can name: its eight setting bytes, then its
 * 256 steps through pat_st (a quarter with no page reads as zeros), filled from the live pattern at open, close and
 * apply (ui.c undo_img_fill, in proj_stage) */
#define UNDO_PAT (TPAT_SET + PAT_STEPS * sizeof(step_t))
#define UNDO_FLOOR 2                /* two worst-case stages guaranteed; up to sixteen compact patches */
#define UNDO_MAX2(a, b) ((a) > (b) ? (a) : (b))
#define UNDO_STAGE_MAX UNDO_MAX2(UNDO_MAX2(UNDO_PAT + UNDO_IMG, (NTRK - 1) * sizeof(trk_t)), \
                                 UNDO_MAX2((size_t)NMS, sizeof(song_t) + sizeof(scene_t) * NSCENE + sizeof(wvpat_t) * NPATT))
#define UH_BYTES (UNDO_FLOOR * (UH_HDR + UNDO_STAGE_MAX))   /* the newest UNDO_FLOOR, whatever they are, fit */
_Static_assert(sizeof pats.mod + sizeof pats.scene_mod == 48 && 48 + UNDO_IMG <= UNDO_PAT + UNDO_IMG,
               "U_MOD's largest stage (the MOD patterns and scene column, a pattern's lanes) is under U_PAT's: "
               "UNDO_STAGE_MAX and UH_BYTES stand");
_Static_assert(sizeof(lens_t) + sizeof(song_t) <= UNDO_IMG && sizeof(lens_t) + sizeof(song_t) <= UNDO_STAGE_MAX,
               "(ours) the time signature's stage (every length, then the song, one image: ui.c undo_regs) fits a "
               "lanes image and is under U_ARR's: UNDO_STAGE_MAX and UH_BYTES stand");
#include "undo.c"
typedef char undo_fits[UH_BYTES >= UNDO_FLOOR * (UH_HDR + UNDO_STAGE_MAX) && UH_BYTES < 16384u ? 1 : -1];
/* steps being moved (a step held, OCT-/OCT+: ui.c step_move) or just pasted (PASTE STEP): where they came from and how
 * far they are. The undo's open U_PAT stage holds the pattern as it was before, raw in uh_buf until close, so each
 * preview is rebuilt from it. pg: the pattern's pages as it was (the stage image has no page list). keys: the original
 * physical keys still down (bits of the bar they were held on, smv.base), separate from the destinations shown. */
static struct {
    uint8_t on, copy;                                /* copy: PASTE STEP's, from src of track strk's pattern spt */
    uint8_t snd;                                     /* a kit: the sound moved, 0xFF the whole step */
    uint8_t rot;                                     /* ROTATE's: every step of the pattern, not set's */
    uint16_t rk;                                     /* ROTATE's: ui.c rot_key when its preview opened */
    uint8_t base, first;                             /* the bar's first step they were held on, the first key */
    uint8_t pg;                                      /* the pattern's quarters with a page before the move */
    uint8_t src, strk, spt;
    uint16_t set, keys;                              /* the keys held then (bits); keys: those still down */
    int16_t d;                                       /* steps moved so far */
    int16_t d0;                                      /* steps moved before this stage (an edit mid-gesture) */
} smv;
enum { CK_PAT, CK_BAR, CK_STEP };
static const char *const RISE_NAME[NRISE] = {"off", "1 bar", "2 bars", "4 bars"};   /* a song slot's riser (seq.c) */
static const char *const TAIL_NAME[NTAIL] = {"cut", "1 beat", "1 bar", "2 bars"};
static uint8_t loop_lead = 4;                    /* LOOP LEAD-IN: the bars before the change a loop of it plays
                                                 * (SEQ + PLAY on Song; 2, 4 or 8; not saved) */
static uint8_t clip_ok, clip_trk, clip_pat, clip_kind, clip_from;   /* COPY PATTERN / BAR / STEP: which (CK_*: the
                                                 * bar's or the step's first step), read at PASTE (no copy kept: the
                                                 * pool is short) */
static uint8_t snd_clip, key_clip, key_clip_k, scene_clip;   /* COPY SOUND (the track + 1), COPY DRUM (the kit track + 1,
                                                 * its key), COPY SCENE (the scene + 1): read at PASTE, as above */
static int content_kind(int trk);
/* a step copy armed and in the slot, on the Steps page, for a track a tap writes steps on **of the copy's content
 * kind**: what the line above the grid names, the frame's hash carries and a tap pastes (ui.c tap_copy_at). A kit's
 * copy is live on a kit, a note step's on a note track or the conductor's Steps, a throw's on the throw track; a copy
 * of the other kind is not
 * named there (and a track of the other kind ends it, ui.c's frame) */
static int copy_step_live(int trk)
{
    return ui.in.tap_copy && clip_ok && clip_kind == CK_STEP && ui.page == P_STEPS &&
           (trk < NTRK || trk == AUX_PUNCH || trk == AUX_BRAIN) &&
           content_kind(trk) == content_kind(clip_trk);
}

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
static char *s_cat(char *b, const char *s)
{
    while (*s)
        *b++ = *s++;
    *b = 0;
    return b;
}
static uint32_t hash_u(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }
static uint32_t hash_s(uint32_t h, const char *s)
{
    while (s && *s)
        h = hash_u(h, (uint8_t)*s++);
    return h;
}
static uint32_t s_len(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}
static int s_eq(const char *a, const char *b)
{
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
static const char *chord_shape_name(const uint8_t *notes, int n);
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
static void text_c(int32_t cx, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    cv_text(cx - text_w(f, s) / 2, y, f, s, c);
}
static void text_r(int32_t xr, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    cv_text(xr - text_w(f, s), y, f, s, c);
}
static int32_t cap_y(int32_t top, int32_t h, const felucca_font_t *f)
{
    int32_t c2 = f == &LFONT_L ? 28 : f == &LFONT_M ? 21 : 14;   /* (not FONT_L, FONT_M: they may be the bold face, gfx_loom.c) */
    return (2 * top + h - 1 - c2) >> 1;
}
static int32_t text_fit(int32_t x, int32_t y, const felucca_font_t *f, const char *s, int32_t w, uint16_t c)
{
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
        bpe_cat(keep + i, S_LIT_11);              /* (s_cat writes at the pointer it is given, not at the end) */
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
static int upper_only(const char *s)
{
    while (*s)
        if ((uint8_t)*s++ > 95u)
            return 0;
    return 1;
}
static int32_t pill_o(int32_t x, int32_t y, int32_t w, const char *s, uint16_t c, uint16_t fg)
{
    if (!w)
        w = text_w(&FONT_S, s) + 16;
    cv_round(x, y, w, 20, 6, c);
    cv_round(x + 1, y + 1, w - 2, 18, 5, K_BG);
    text_c(x + w / 2, y + 2, &FONT_S, s, fg);
    return x + w;
}
static int32_t wrap_do(int32_t x, int32_t y, int32_t w, const felucca_font_t *f, const char *s, uint16_t c, int draw)
{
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
static int32_t wrap(int32_t x, int32_t y, int32_t w, const felucca_font_t *f, const char *s, uint16_t c)
{
    return wrap_do(x, y, w, f, s, c, 1);
}
static int32_t wrap_b(int32_t x, int32_t y, int32_t w, const felucca_font_t *f, uint16_t off, uint16_t c)
{
    char b[BPE_STR_MAX + 1];
    return wrap(x, y, w, f, bpe_str(off, b), c);
}
static __attribute__((noinline)) int32_t cv_text_b(int32_t x, int32_t y, const felucca_font_t *f, uint16_t off, uint16_t c)
{
    char b[BPE_STR_MAX + 1];
    return cv_text(x, y, f, bpe_str(off, b), c);
}
static __attribute__((noinline)) void text_c_b(int32_t cx, int32_t y, const felucca_font_t *f, uint16_t off, uint16_t c)
{
    char b[BPE_STR_MAX + 1];
    text_c(cx, y, f, bpe_str(off, b), c);
}
static __attribute__((noinline)) void text_r_b(int32_t rx, int32_t y, const felucca_font_t *f, uint16_t off, uint16_t c)
{
    char b[BPE_STR_MAX + 1];
    text_r(rx, y, f, bpe_str(off, b), c);
}
static __attribute__((noinline)) int32_t text_fit_b(int32_t x, int32_t y, const felucca_font_t *f, uint16_t off, int32_t w, uint16_t c)
{
    char b[BPE_STR_MAX + 1];
    return text_fit(x, y, f, bpe_str(off, b), w, c);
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
    if (f < 3u)
        return lt_f[f];
    if (f < 5u)
        return lt_big[f - FT_M];
    if (f == FT_LXS)
        return &LFONT_XS;
    if (f == FT_LS)
        return &LFONT_S;
    if (f == FT_LB)
        return &LFONT_B;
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
static __attribute__((noinline)) int32_t ui_t(int32_t x, int32_t y, const char *s, uint32_t fc)
{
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
static __attribute__((noinline)) int32_t ui_tb(int32_t x, int32_t y, uint16_t off, uint32_t fc)
{
    char b[BPE_STR_MAX + 1];
    return ui_t(x, y, bpe_str(off, b), fc);
}
static __attribute__((noinline)) int32_t ui_tf(int32_t x, int32_t y, const char *s, uint32_t wfc)
{
    const felucca_font_t *f = ui_font(wfc >> 4);
    const uint32_t bh = (wfc >> 16) & 63u;
    if (bh)
        y = cap_y(y, (int32_t)bh, f);
    return text_fit(x, y, f, s, (int32_t)((wfc >> 8) & 255u), ui_col(wfc));
}
#define SEP_W 13
static int32_t segs_w(const felucca_font_t *f, const char *s)
{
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
static int32_t segs(int32_t x, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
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

/* --------------------------------------------------------- the model --- */
/* the bands, top to bottom: the header, the main band (a page's picture), the tag, the knobs, the hints (the
 * encoders' line, the footer). Large type (Setup > SEL > LARGE TYPE, gfx_loom.c loom_type) gives the header, the
 * tag and the knobs more room and the picture less; the hints stay where and as they are */
typedef struct { int16_t hdr_h, main_y, main_h, tag_y, tag_h, knb_y, knb_h, enc_y, foot_y; } bands_t;
static const bands_t BANDS[3] = {{24, 24, 120, 144, 14, 158, 50, 208, 224},
                                 {30, 30, 82, 112, 24, 136, 72, 208, 224},
                                 {30, 30, 98, 128, 24, 152, 72, 224, 224}};   /* (large, Steps: one hint row) */
static const bands_t *band = &BANDS[0];
#define HDR_H (band->hdr_h)
#define MAIN_Y (band->main_y)
#define MAIN_H (band->main_h)
#define TAG_Y (band->tag_y)
#define TAG_H (band->tag_h)                          /* the small font's descenders fit */
#define KNB_Y (band->knb_y)
#define KNB_H (band->knb_h)
#define ENC_Y (band->enc_y)
#define FOOT_Y (band->foot_y)
#define LARGE (band != &BANDS[0])                    /* large type on (its faces there: gfx_loom.c lt_on) */
#define PIC_H (MAIN_H - 32)                          /* an engine's picture under its name (88 today) */
#define LY(a, b) (LARGE ? (b) : (a))                 /* a coordinate today, in large type */
#define MY(y) (LARGE ? (y) * MAIN_H / 120 : (y))     /* a y in the main band, scaled to large type's shorter band */
#define F_CAP (&LFONT_XS)                            /* a page's explanation ("tracks that follow"): small in large type
                                                      * too, as the hints */
enum { AL_INFO, AL_DONE, AL_UNDO, AL_REDO, AL_ASK, AL_NO };

static int sel_trk(void) { return proj.trk_sel < NALLTRK ? proj.trk_sel : 0; }
static int mod_sel(void) { return proj.trk_sel == AUX_MOD; }   /* the MOD track picked (sel_trk: T1's, unused there) */
static int is_aux(int t) { return t >= NTRK; }
static int is_seqt(int t) { return t < NSEQT; }
static int steps_page(int p) { return p == P_STEPS || p == P_BAR; }   /* SEQ's step-writing pages: Steps and Feel; Euclid is its third, and writes no steps */
static int is_drum(int t) { return t < NTRK && proj.trk[t].par[TP_ENGINE] == EG_DRUMLINE; }
static int is_midi(int t) { return t < NTRK && proj.trk[t].par[TP_ENGINE] == EG_MIDI; }   /* (no sound: notes and CCs
                                                                                         * out, synth.h EG_MIDI) */
/* a step's content: what its note[] holds - pitches on a track of notes (an instrument's, a MIDI track's, the
 * conductor's: a chord is notes), a kit's sound bits (seq/pattern.h step_t), a throw's effect id. Own numbering: the
 * kit's bucket was NSEQT, which is AUX_FX1's track id, told apart only by is_seqt's range */
enum { CK_NOTES, CK_SOUNDS, CK_EFFECT, CK_NONE };
static int content_kind(int trk)
{
    if (is_drum(trk))
        return CK_SOUNDS;
    if (trk < NTRK || trk == AUX_BRAIN)
        return CK_NOTES;
    if (trk == AUX_PUNCH)
        return CK_EFFECT;
    return CK_NONE;                              /* (a WEAVE's steps are wvpat_t; the FX tracks' are not sequenced) */
}
typedef char in_kind_has_a_slice[NKINDS == CK_NONE + 1 ? 1 : -1];   /* (one slice each, the enum's numbering) */
/* the input state follows the kind of the track selected (track_select): this kind's slice goes back to its slot and the
 * next one's comes out, so a copy, a remembered note, a shown sound or a held chord crosses the tracks of one kind and a
 * track of another kind only puts it aside. Two tracks of one kind do not swap (a chord played on COND is what a pad
 * track's tap writes) */
static void in_kind_swap(int from, int to)
{
    if (to == from)
        return;
    kinds[from] = ui.in;
    ui.in = kinds[to];
}
static void in_kind_restart(in_kind_t *in)        /* a project load: the editing state ends, the session's remembered
                                                   * values (rem, rem_fx, dsound) stay for their kind */
{
    in->held = 0;
    in->step_arm = 0;
    in->sel = 0;
    in->sel_first = 0;
    in->sel_bar = 0;
    in->sel_pat = 0;
    in->sel_trk = 0;
    in->sel_scene = 0;
    in->sel_page = 0;
    in->sel_kit = 0;
    in->held_first = 0;
    in->held_pg = 0;
    in->held_used = 0;
    in->held_multi = 0;
    in->len_key = 0;
    in->tap_copy = 0;
    in->ed = ED_NONE;
    in->chance = 0;
    in->edpg = 0;
    in->chord_pool = 0;
    in->chord_down = 0;
    in->bar = 0;
}
/* The one slot a page writes for kind not selected: a throw played globally (the Throws page, or the throw track's own
 * pages) is the *effect* kind's remembered effect and replaces that kind's copy, whichever track is selected. The notes
 * (chord_remember) and the shown sound (dsound_show) are only ever written on a track of their own kind, so this is the
 * one write site off its slot's kind. */
static void punch_remember(int fx)
{
    if (content_kind(sel_trk()) == CK_EFFECT) {  /* (on the throw track the effect slice is the live one) */
        ui.in.rem_fx = (uint8_t)fx;
        ui.in.tap_copy = 0;
    } else {
        kinds[CK_EFFECT].rem_fx = (uint8_t)fx;
        kinds[CK_EFFECT].tap_copy = 0;
    }
}
/* a page's name: a drum track's Play page is its Sound page, its Filter env page the key's */
static const char *page_name_of(int p, int trk)
{
    static const struct { uint8_t eg, pg; const char *name; } OV[] = {
        {EG_DRUMLINE, P_PLAY, "Sound"}, {EG_DRUMLINE, P_PLAY2, "Sends"},
        {EG_DRUMLINE, P_SUB, "Engine 2"}, {EG_MIDI, P_SUB, "Engine 2"},
    };
    if (trk == AUX_WEAVE && p == P_ENGINE)
        return "Weave";
    if (trk == AUX_BRAIN && p == P_SUB)
        return "Follow";
    if (trk == AUX_BRAIN && p == P_PLAY)             /* (which tracks follow it: black keys 1-8) */
        return "Routing";
    if (trk < NTRK) {
        const uint8_t eg = proj.trk[trk].par[TP_ENGINE];
        if (p == P_PLAYERS3 && eg != EG_DRUMLINE && proj.trk[trk].par[TP_PLAYER] % NPL == PL_RAND)
            return "Players 3";                      /* (the arp's page 3 is Hold) */
        for (uint32_t i = 0; i < sizeof OV / sizeof OV[0]; i++)
            if (OV[i].eg == eg && OV[i].pg == p)
                return OV[i].name;
    }
    return PAGE_NAME[p % NPAGES];
}
/* the filter type the Filter pages' PRESET and their list turn: a drum track's key's own (its Amp env, Filter and
 * Filter env pages), else the voice filter's (the kit bus's Kit filter too) */
static int ftype_param(int trk, int page)
{
    if (is_drum(trk) && (page == P_ENV || page == P_FILTER || page == P_ENV2))
        return TP_DRUM(ui.in.dsound % DL_NSOUND, DP_FTYPE);
    return TP_FTYPE;
}
static int is_fx(int t) { return t == AUX_FX1 || t == AUX_FX2; }
static int cur_scene(void) { return seq.scene < NSCENE ? seq.scene : 0; }
static int cur_pat(int t) { return is_seqt(t) ? seq.ppat[t] % NPATT : 0; }
static __attribute__((noinline)) int pat_none(int t) { return t >= 0 && t < NTRK && pats.scene[cur_scene()].pat[t] == PAT_NONE; }   /* ("-": no pattern) */
static const tpat_t *tpat(int t) { return &pats.pat[is_seqt(t) ? t : 0][cur_pat(t)]; }
/* Global-free UI-layer wrappers for &pats / pats.lane (LOOM a67b418a). */
static __attribute__((noinline)) const step_t *pst(const tpat_t *tp, int i) { return pat_st(&pats, tp, i); }
static __attribute__((noinline)) step_t *pstw(tpat_t *tp, int i) { return pat_stw(&pats, tp, i); }
static __attribute__((noinline)) int lfind(int trk, int pat, int param, int step) { return lane_find(pats.lane, trk, pat, param, step); }
static __attribute__((noinline)) int lalloc(int trk, int pat, int param, int step) { return lane_alloc(pats.lane, trk, pat, param, step); }
static __attribute__((noinline)) void lclear(int k) { lane_clear(pats.lane, k); }
static __attribute__((noinline)) int mval(int k, int step) { return mod_val_at(pats.lane, k, step); }
static __attribute__((noinline)) int mlpg(int k, int step) { return mod_lane_pg(pats.lane, k, step); }
static __attribute__((noinline)) int mlpgw(int k, int step) { return mod_lane_pgw(pats.lane, k, step); }
static int playing(void) { return seq.playing; }
static int rec_live(void) { return seq.rec || seq.rec_wait; }   /* recording, or counting in */
static int recording(void) { return rec_live() || ui.rec_armed; }   /* (or step record armed) */
static int page_btn_held(int b);
static int pl_type(int t);
/* a kit's sound pages, EDIT's, ENV's, FX's and LFO's (one model on all four; EDIT's alone
 * before): the white keys put the key shown (black keys pick it) on the bar's steps, as Steps does; while recording,
 * or with the page's button held, they play the kit as before */
static int kit_btn_page(void)
{
    const int b = PAGE_BTN[page_group(ui.page)].btn;
    return (b == B_EDIT || b == B_ENV || b == B_FX || b == B_LFO) && ui.page != P_THROWS;
}
static int kit_step_keys(void)
{
    return is_drum(sel_trk()) && kit_btn_page() && !recording() && !pat_none(sel_trk()) &&   /* ("-": R12, the keys play) */
           (ui.in.sel || !page_btn_held(PAGE_BTN[page_group(ui.page)].btn));
}
/* (ours, R12) a kit's sound pages on a track stopped in this scene ("-"): no steps there, the white keys play the kit as
 * a key with no step meant; what would write (SEQ held, step record, recording, a held key's knob, PRESET or list)
 * says NO PATTERN, as upstream's Steps page does */
static int kit_none_page(void) { return is_drum(sel_trk()) && kit_btn_page() && pat_none(sel_trk()); }
static int step_shown(int i) { return ui.in.bar * 16 + i; }
static step_t *chord_step(int t, int i)              /* chord mode's cell i of the selection: in the bar and pattern
                                                      * the selection was taken in */
{
    return pstw(&pats.pat[is_seqt(t) ? t : 0][ui.in.sel_pat % NPATT], (ui.in.sel_bar * 16 + i) % NSTEP);
}
/* The selection: the steps a step editor owns, kept past the keys that took it. Taken once, when the editor opens, the
 * context with it (the track, scene, pattern, bar and page an edit lands in); then changed by the keys the editor gives
 * that meaning (Q1: a press replaces, keys down together add), without reading it back into held. Only an editor makes
 * one here: a plain kit hold puts its key on a step for the knobs and owns nothing. */
static void sel_capture(void)
{
    if (!ui.in.held)
        return;                                  /* (no step down: nothing to own) */
    ui.in.sel = ui.in.held;
    ui.in.sel_first = ui.in.held_first;
    ui.in.sel_bar = ui.in.bar;
    ui.in.sel_pat = (uint8_t)cur_pat(sel_trk());
    ui.in.sel_trk = (uint8_t)sel_trk();
    ui.in.sel_scene = (uint8_t)cur_scene();
    ui.in.sel_page = ui.page;
    ui.in.sel_kit = (uint8_t)is_drum(sel_trk());
}
static void sel_release(void)                        /* the editor's exits: the steps are no one's again */
{
    ui.in.sel = 0;
    ui.in.sel_first = 0;
}
/* the selected step the screens name, as held_first names a hold: the one first pressed while it stays selected, else
 * the first left (0xFF: no selection; never a scan of a zero mask) */
static int sel_first_step(void)
{
    if (!ui.in.sel)
        return 0xFF;
    if (ui.in.sel >> ui.in.sel_first & 1u)
        return ui.in.sel_first;
    return __builtin_ctz(ui.in.sel);
}
/* The steps an edit lands on: the selection while an editor or the steps' own list owns one, else the keys still down
 * on Steps. Its reference step is the selection's while there is one, else the first key held. */
static uint16_t ed_steps(void) { return ui.in.sel ? ui.in.sel : ui.in.held; }
static int ed_first(void) { return ui.in.sel ? sel_first_step() : ui.in.held_first; }
/* the reference step a screen shows, the first cell when nothing owns one (a screen drawn before the capture) */
static int ed_ref(void) { const int f = ed_first(); return f == 0xFF ? 0 : f; }
/* the steps a white key writes while an editor or the steps' own list owns them: Q1 (a press replaces, keys down
 * together add), no note, length, paste or copy. Chord mode's keys are notes: it writes the chord there */
static int ed_sel_keys(void) { return lst.step || (ui.in.ed && ui.in.ed != ED_CHORD); }
/* An editor's exits from outside it (a context that moved, a take, HOME's later): the steps are no one's again, the
 * mode they were edited in and the steps' own list close, and a key still down for them is no longer theirs - its
 * release is no tap, no length, no copy. A note a key played still lets go: it is the key's, not the editor's, but a
 * chord it counted is over and its release must not move another session's count. Only the steps' own list closes: any
 * other belongs to its page. */
static void midi_chord_end(void);                /* (midicc.c: the chord's MIDI notes, later released, count nothing) */
/* The chord a session counted is over, whichever way chord mode is left (HOME, a context that moved, another editor
 * chosen over it): a key or a MIDI note still down for it is no longer the new session's count - its release still lets
 * its note go, and moves nothing. ed_open calls it on a switch, so the next session starts a fresh chord. */
static void chord_session_end(void)
{
    for (int k = 0; k < NKEYS; k++)
        if (ui.kmode[k] == KM_STEPCHORD)
            ui.kmode[k] = KM_STEPNOTE;
    ui.in.chord_down = 0;
    midi_chord_end();
}
static void mv_end(void);
static void ed_end(void)
{
    int step_key = 0;
    mv_end();                                        /* (a move or paste preview commits before the context goes) */
    for (int k = 0; k < NKEYS; k++)
        if (ui.kmode[k] == KM_STEP) {
            ui.kmode[k] = KM_IDLE;
            step_key = 1;
        } else if (ui.kmode[k] == KM_STEPSEL)
            ui.kmode[k] = KM_IDLE;               /* (the steps' list's key: its release is not the new context's, and
                                                  * must not write either - not even the length of a new gesture) */
    if (step_key)
        ui.wv_step = 0xFF;                       /* (WEAVE's step, if a key was one: its release is what put the next
                                                  * key back at a first step, not at this one's end) */
    /* (the steps' own list, as it was opened: a page's own stays its page's) */
    if (lst.open && lst.step) {
        lst.open = 0;
        lst.step = 0;
    }
    ui.in.held = 0;
    ui.in.step_arm = 0;
    ui.in.held_pg = 0;
    ui.in.len_key = 0;
    ui.in.ed = ED_NONE;
    ui.in.chance = 0;
    ui.in.chord_pool = 0;
    chord_session_end();
    ui.in.edpg = 0;
    sel_release();
}
/* An editor opens on the steps (one at a time): a genuine entry takes the held steps and their context once
 * (sel_capture) and cancels a copy a tap armed; a switch from another editor keeps the selection and its context and
 * changes only the mode, the lock page and the mode's own state. */
static void ed_open(int mode, int pg)
{
    ui.in.held_pg = 0;
    if (!ui.in.ed && !ui.in.sel) {
        sel_capture();
        ui.in.tap_copy = 0;
    }
    if (ui.in.ed == ED_CHORD && mode != ED_CHORD)
        chord_session_end();                     /* (its keys and MIDI notes are no longer the next session's: a
                                                  * release of one must not count against the new chord) */
    if (mode == ED_CHORD) {
        if (ui.in.ed != ED_CHORD) {
            ui.in.chord_down = 0;
            ui.in.chord_pool = (uint8_t)(pl_type(sel_trk()) == PL_RAND);
        }
    } else
        ui.in.chord_pool = 0;
    ui.in.ed = (uint8_t)mode;
    ui.in.edpg = (uint8_t)pg;
    ui.in.chance = 0;                            /* (the tricks' first page: SELECT's ring sets Chances after) */
}
/* The steps' own list closed by one of its exits (HOME, the page's button, an action, a cancellation): the selection is
 * an editor's and stays if one is under it (latched or not); on its own the list gives the steps up with the hold it
 * took them from, and their releases write nothing more. */
static void list_step_end(void)
{
    lst.open = 0;
    lst.step = 0;
    if (ui.in.ed)
        return;                              /* (the editor under it keeps its steps) */
    if (!ui.in.held)
        ui.in.edpg = 0;                          /* (a kit's page is the hold's, and the hold is over) */
    ui.in.held_used |= (uint8_t)(ui.in.held != 0);
    ui.in.len_key = 0;
    sel_release();
}
/* any list closed by an exit of its own (the steps' own takes their selection with them) */
static void list_end(void)
{
    if (lst.step)
        list_step_end();
    else
        lst.open = 0;
}
/* The selection still is the steps of the context it was taken in: its track, its scene (a scene moves a track's
 * pattern, or does not), the pattern actually playing (a cue alone waits for its bar), the bar shown and the page
 * under it; a lock editor keeps the kind of page it opened on (a kit's needs a kit still, on a page that can hold one;
 * a melodic track's Steps); tricks on either kind of page; chord mode its own (a melodic sequenced track's Steps,
 * the player's kind it opened for).
 * 0: it is. 1: it was not, and it has just ended. ui.c's input, ui_frame and midicc.c ask before an edit lands. */
static int ed_check(void)
{
    int bad;
    if (!ui.in.sel)
        return 0;
    bad = ui.in.sel_trk != sel_trk() || ui.in.sel_scene != cur_scene() || ui.in.sel_pat != cur_pat(sel_trk()) ||
          ui.in.sel_bar != ui.in.bar || ui.in.sel_page != ui.page || pat_none(sel_trk());   /* ("-": no steps) */
    if (!bad && (ui.in.ed == ED_LOCK || ui.in.ed == ED_TRICK))
        bad = !is_seqt(sel_trk()) || is_drum(sel_trk()) != ui.in.sel_kit ||
              !(steps_page(ui.page) || (ui.in.sel_kit && kit_btn_page()));
    if (!bad && ui.in.ed == ED_CHORD)
        bad = ui.page != P_STEPS || !is_seqt(sel_trk()) || is_drum(sel_trk()) ||
              (pl_type(sel_trk()) == PL_RAND) != ui.in.chord_pool;
    if (!bad)
        return 0;
    ed_end();
    return 1;
}
static int home_held(void) { return ui.btn >> B_HOME & 1u; }
static int glo_held(void) { return ui.btn >> B_GLO & 1u; }
/* REC held: its knobs are the record settings while stopped and on Steps and Bar; on a sound page while playing,
 * the page's own, recorded as they turn (a punch-in of motion, as the keys punch in notes) */
static int list_proj(void);
static int rec_settings(void)                        /* (not on a saved project's row: REC deletes it) */
{
    return (ui.btn >> B_REC & 1u) && !home_held() && list_proj() < 0 && (!playing() || steps_page(ui.page));
}
static int kit_slot(int t)                           /* a kit track's place among the kits (scene_t kmute), -1 none */
{
    int k = 0;
    if (!is_drum(t))
        return -1;
    for (int i = 0; i < t; i++)
        k += is_drum(i);
    return k < NKITM ? k : -1;
}
static int pl_lock_page(void)                       /* (a held step's Players pages: the lock editor on one) */
{
    return ui.in.ed == ED_LOCK && ui.in.edpg >= P_PLAYERS + 1 && ui.in.edpg <= P_PLAYERS3 + 1;
}
/* a track's player (a kit has none); on a held step's Players pages, the step's own when it has a lock (the pages
 * follow it: an arp's second page on a step locked to arp) */
static int pl_type(int t)
{
    if (is_aux(t) || is_drum(t))
        return PL_OFF;
    if ((pl_lock_page() || ui.in.ed == ED_TRICK) && t == sel_trk()) {   /* (its tricks too: the dots count its pages) */
        const int st = step_shown(ed_ref()), ln = lfind(t, cur_pat(t), TP_PLAYER, st);
        if (ln >= 0 && pats.lane[ln].val[LV(st)] != LOCK_NONE)
            return pats.lane[ln].val[LV(st)] % NPL;
    }
    return proj.trk[t].par[TP_PLAYER] % NPL;
}
static int inst_trk(void) { return is_aux(sel_trk()) ? ui.last_inst % NTRK : sel_trk(); }   /* the keys' instrument */
static int band_trk(void) { return mod_sel() ? ui.last_inst % NTRK : inst_trk(); }   /* the Band page's track: always T1-T8 */
static int fx_page(int p) { return p == P_FX1 || p == P_FX2; }
static int fx_pg(int t) { return t == AUX_FX1 ? P_FX1 : P_FX2; }   /* an effect track's own page */
/* the track a page's knobs edit: the FX pages their effect track, Character, Insert 2 and Sends the instrument */
static int page_trk(int p)
{
    return p == P_FX1 ? AUX_FX1 : p == P_FX2 ? AUX_FX2
         : p == P_SENDS || p == P_CHARACTER || p == P_INSERT2 ? inst_trk() : sel_trk();
}
/* ---- a slot page: one code for five places ----
 * Insert 1 (the instrument's character), Insert 2 (the instrument's bus slot), FX I and FX II (the two sends, GLO's) and
 * Master FX are one page: the effect's name, what it does, its picture, its three knobs and its fourth (the
 * mix; a send's the return), the SEL extras and the catalog (PRESETS, SEL). Each place keeps its numbers where its
 * store does -- a track's par (TP_CAMT.. / TP_I2EF.. / TP_E1..) or the master's MS_* -- so the page asks the place for
 * a value instead of holding one: SL_* is the slot's order (efx.h efx_slot_t's: the effect, its mode, its three knobs,
 * its mix, its extras), and slot_id the parameter a place keeps each in. The list offers what may sit in the place
 * (slot_offers) and what the pool would give it (engine.h eng_slot_fits: the engine's own efx_fit), and a refusal says
 * NO MEMORY and the effect's name (1482b9e's convention). */
enum { SL_EF, SL_MODE, SL_K1, SL_K2, SL_K3, SL_MIX, SL_X1, SL_X2, SL_X3, SL_X4, NSL };
static int slot_page(int p) { return p == P_CHARACTER || p == P_INSERT2 || fx_page(p) || p == P_MASTER2; }
/* the track whose par holds the page's values (-1: the master's own) */
static int slot_trk(int p) { return p == P_FX1 ? AUX_FX1 : p == P_FX2 ? AUX_FX2 : p == P_MASTER2 ? -1 : inst_trk(); }
/* the master's values the slot's j is, upstream's MS_SLOT order made ours (SL_*): the effect, its mode (the reverb's type,
 * which the master keeps in its first extra, as a send keeps it apart), the three knobs, the mix and the four extras.
 * Every id is under 22: a uint8_t holds them (-Wconstant-conversion) */
static const uint8_t MS_SLOT[NSL] = {MS_CTYPE, MS_CX1, MS_CAMT, MS_CTONE, MS_CK3, MS_CMIX, MS_CX1, MS_CX2, MS_CX3, MS_CX4};
/* the parameter a page's value j is (a track's par id), -1 where its place keeps it elsewhere or has none: a send's
 * mix is its wet whole, its return level is TP_LEVEL; a send's effect's four kernel knobs are TP_E1..E4 and its first
 * extra is TP_E4 (engine.c send_setup), so the delay's fine and width are where that mapping puts them. A send's second
 * and third extras (the gate's SMOOTH and SWING, the phaser's STYLE and SYNC) are the X2 and X3 of the Insert 2 ids: an
 * FX track has no Insert 2, so those two bytes are free there, and the delay's width and the reverb's damp keep theirs
 * (spec, Options (c)); the delay's WOBBLE and SMEAR are its X3 and X4 (spec 2026-12-18) */
static int slot_id(int p, int ef, int j)
{
    static const int16_t I1[NSL] = {TP_CTYPE, TP_S1MODE, TP_CAMT, TP_CTONE, TP_S1K3, TP_CMIX, TP_S1X1, TP_S1X2, TP_S1X3,
                                    TP_S1X4};   /* (landing 3 of 90: Insert 1's ten, as Insert 2's) */
    static const int16_t I2[NSL] = {TP_I2EF, TP_I2MODE, TP_I2K1, TP_I2K2, TP_I2K3, TP_I2MIX, TP_I2X1, TP_I2X2, TP_I2X3,
                                    TP_I2X4};
    if (j < 0 || j >= NSL || p == P_MASTER2)
        return -1;
    if (p == P_CHARACTER)
        return I1[j];
    if (p == P_INSERT2)
        return I2[j];
    switch (j) {                                          /* (a send) */
    case SL_EF: return TP_ENGINE;
    case SL_MODE: return TP_FXMODE;
    case SL_K1: return TP_E1;
    case SL_K2: return ef == EF_DELAY ? TP_E3 : TP_E2;
    case SL_K3: return ef == EF_DELAY ? TP_E4 : TP_E3;
    case SL_MIX: return TP_LEVEL;                         /* (a send's fourth knob: its return) */
    case SL_X1: return ef == EF_DELAY ? TP_E2 : ef == EF_REVERB ? TP_FXMODE : TP_E4;
    case SL_X2: return ef == EF_DELAY ? TP_FX_WIDTH : ef == EF_REVERB ? TP_E4 : TP_I2X2;
    case SL_X3: return ef == EF_REVERB ? -1 : TP_I2X3;   /* (the reverb uses no third; the delay's WOBBLE is Insert
                                                           * 2's X3, free on an FX track, as the gate's SWING) */
    case SL_X4: return ef == EF_DELAY ? TP_I2X4 : -1;     /* (the delay's SMEAR, X4) */
    default: return -1;
    }
}
/* the effect the page's place holds (a catalog id) */
static int slot_ef(int p)
{
    const int id = slot_id(p, EF_OFF, SL_EF);
    int ef;
    if (p == P_MASTER2)
        ef = proj.master[MS_CTYPE];
    else
        ef = proj.trk[slot_trk(p)].par[id];
    return ef < NEF ? ef : EF_OFF;               /* (a byte past the catalog, from a corrupt store: no effect -- the engine's
                                                  * reading too, synth.c ins_tell, never a wrap onto another effect) */
}
/* the effect's mode (the reverb's type): a track's own TP_FXMODE / TP_I2MODE byte, the master's first extra (the reverb's
 * alone: another effect's first extra is not a mode) */
static int slot_mode(int p)
{
    const int id = slot_id(p, 0, SL_MODE);
    if (p == P_MASTER2)
        return slot_ef(p) == EF_REVERB ? efx_mode_run(proj.master[MS_CX1]) : 0;
    return id < 0 ? 0 : efx_mode_run(proj.trk[slot_trk(p)].par[id]);
}
/* the value the page's place holds at j (0 where it has none) */
static int slot_get(int p, int j)
{
    const int trk = slot_trk(p), ef = slot_ef(p), id = slot_id(p, ef, j);
    if (p == P_MASTER2)
        return j == SL_EF ? ef : j > SL_EF && j < NSL ? proj.master[MS_SLOT[j]] : 0;
    if (id < 0)
        return j == SL_EF ? ef : 0;
    return proj.trk[trk].par[id];
}
/* what may sit in a page's place at all: Insert 1 any effect of the catalog (LOOM 543e088's list_slot, landing 3 of 90),
 * a `voice` entry running there on the voices; Insert 2 and the sends are bus stages, and a voice entry (ring, tape) has
 * a pitch to bend that a stage has not (efx.h) -- except a kit's Insert 2, a pair that is the catalog's whole
 * (upstream's: its stage takes ring and tape), and the master's, a pair too */
static int slot_offers(int p, int ef)
{
    if (ef < 0 || ef >= NEF)
        return 0;
    if (p == P_CHARACTER)
        return 1;
    if (p == P_MASTER2 || (p == P_INSERT2 && is_drum(slot_trk(p))))
        return 1;
    return !EFX[ef].voice;
}
/* the engine's spelling of the page's place (engine.h eng_slot_has / eng_slot_fits), and whether it holds its run */
static int slot_host_place(int p) { return p == P_MASTER2 ? ENGP_MSTR : p == P_FX1 ? ENGP_FX1 : p == P_FX2 ? ENGP_FX2 : slot_trk(p); }
static int slot_host_which(int p) { return p == P_INSERT2 ? 1 : 0; }
static int slot_held(int p) { return eng_slot_has(slot_host_place(p), slot_host_which(p)); }
static int slot_fits(int p, int ef, int mode)
{
    return eng_slot_fits(slot_host_place(p), slot_host_which(p), ef, mode);
}
/* the slot page a SEL list belongs to: the page itself, or an effect track's own (its EDIT list is its slot's) */
static int list_slot_pg(void) { return slot_page(ui.page) ? ui.page : is_fx(sel_trk()) ? fx_pg(sel_trk()) : -1; }
static int kit_x_page(int t)                         /* a kit whose key shown has eight knobs: its
                                                      * knobs 5..8 on Engine 2 (TP_DRUMX) */
{
    return t < NTRK && proj.trk[t].par[TP_ENGINE] == EG_DRUMLINE &&
           dm_knobs(proj.trk[t].par[TP_DRUM(ui.in.dsound % DL_NSOUND, DP_MODEL)] % NDM) > 4;
}
static int x_page(int t)                             /* the engine has a second page of knobs (TP_X1..X4) */
{
    int e = t < NTRK ? proj.trk[t].par[TP_ENGINE] : -1;
    /* (felt's: stretch, motion or pick, width, hammer; pm's: floor, keyscale; the pulse's: osc 2, osc 3, ring, saw; lofi's:
     * crush, table, step; frames': its scan envelope; h1's: the instrument and its algorithm; vox's: air, human) */
    return e == EG_MIDI || e == EG_HYBRID || e == EG_PM || e == EG_PULSE || e == EG_LOFI || e == EG_FRAMES || e == EG_H1 ||
           e == EG_VOX || kit_x_page(t);
}
/* Page list and count for button group g on the current track (single source of truth for group_n & grp_page). */
static __attribute__((noinline)) int grp_pages(int g, const uint8_t **out)
{
    static const uint8_t P_ENG1[] = {P_ENGINE};
    static const uint8_t P_BRN[] = {P_ENGINE, P_PLAY, P_SUB};
    static const uint8_t P_ENGP[] = {P_ENGINE, P_SUB, P_PLAY, P_PLAY2};   /* (a kit's key of eight knobs, a MIDI track) */
    static const uint8_t P_ENP[] = {P_ENV, P_FILTER, P_ENV2, P_MENV1, P_MENV2};
    static const uint8_t P_FXP[] = {P_CHARACTER, P_INSERT2, P_SENDS, P_THROWS};
    static const uint8_t P_FXN[] = {P_CHARACTER, P_SENDS, P_THROWS};
    static const uint8_t GLP[9] = {P_MIX, P_FX1, P_FX2, P_MASTER, P_MASTER2, P_MFILT, P_MASTER3, P_GLFO, P_STATUS};
    static const uint8_t P_ARPP[] = {P_PLAYERS, P_WEAVE, P_PLAYERS2, P_PLAYERS3};
    static const uint8_t P_ARPO[] = {P_PLAYERS, P_WEAVE, P_PLAYERS2};
    static const uint8_t P_ARPK[] = {P_PLAYERS, P_WEAVE};
    static const uint8_t P_WVO[] = {P_WEAVE};
    static const uint8_t P_THR[] = {P_THROWS}, P_NFX[] = {P_NOFX, P_THROWS};
    const int trk = sel_trk(), b = PAGE_BTN[g].btn;
    *out = 0;
    switch (b) {
    case B_SEQ:
        return trk == AUX_WEAVE ? 1 : PAGE_BTN[g].n;
    case B_EDIT:
        if (trk == AUX_PUNCH) { *out = P_THR; return 1; }
        if (trk == AUX_WEAVE) return 1;
        if (trk == AUX_BRAIN) { *out = P_BRN; return 3; }
        if (is_aux(trk)) return 2;
        if ((is_drum(trk) || is_midi(trk)) && x_page(trk)) { *out = P_ENGP; return 4; }
        return x_page(trk) ? 4 : 3;
    case B_ENV:
        if (is_midi(trk)) { *out = P_ENG1; return 1; }
        if (is_drum(trk)) return 4;
        *out = P_ENP; return 5;
    case B_LFO:
        if (!is_aux(trk) && proj.trk[trk].par[TP_LTYPE] == LT_OFF) return 1;
        return PAGE_BTN[g].n;
    case B_FX:
        if (is_midi(trk) || trk == AUX_PUNCH) { *out = P_THR; return 1; }
        if (trk == AUX_BRAIN || trk == AUX_WEAVE) { *out = P_NFX; return 2; }   /* (no sound of their own to put
                                                      * through one) */
        if (is_aux(trk)) { *out = P_FXN; return 3; }
        *out = P_FXP; return 4;
    case B_GLO:
        *out = GLP;
        return DEBUG_BUILD ? (int)sizeof GLP : (int)sizeof GLP - 1;
    case B_ARP:
        if (is_aux(trk) || is_drum(trk)) { *out = P_WVO; return 1; }
        if (pl_type(trk) == PL_OFF) { *out = P_ARPK; return 2; }
        if (pl_type(trk) == PL_ARP || pl_type(trk) == PL_RAND) { *out = P_ARPP; return 4; }
        *out = P_ARPO; return 3;
    default:
        return PAGE_BTN[g].n;
    }
}
static int group_n(int g)
{
    const uint8_t *p;
    return grp_pages(g, &p);
}
/* a button's i-th page now (ARP's depend on the player: Weave second on every track, the arp's Hold after it; a kit,
 * the conductor and the throws only Weave), and a page's place among them (-1: not one of them now) */
/* a track's weave (its settings' rsv[0..2]): the track woven in + 1 (0: none), its pattern, the rule */
static int wv_from(int t) { return t < NSEQT && proj.trk[t].wv_from <= NSEQT ? proj.trk[t].wv_from : 0; }
static int wv_pat(int t) { return proj.trk[t].wv_pat % NPATT; }
static int wv_rule(int t) { return proj.trk[t].wv_rule % NWV; }
static int wv_cued(int t) { return proj.trk[t].wv_plays & 1u; }   /* PLAYS: 0 always, 1 only on the WEAVE track */
/* the arp's KEYS (its Hold page's KNOB 2; proj.trk[t].wv_plays bit 3, upstream's rsv[3]): notes, or chords: each key
 * gives the arp the strum's chord on that key (seq.h player_t arp_chords; #50) */
#define ARP_CHORDS 8u
static int arp_chords(int t) { return (proj.trk[t].wv_plays & ARP_CHORDS) != 0; }
/* a track's group, drums or melodic: the throws it takes, its fills, the master filter it goes through. A kit's always
 * drums; a synth track's Play 2 GROUP (proj.trk[t].wv_plays bits 1-2: 0 and 2 melodic, 1 drums: a project saved before
 * has 0, the throws as they were; upstream's, less its slice track, drums by default: this firmware has no slice engine).
 * A MIDI track has none */
#define GRP_SHIFT 1
static int trk_drums(int t)
{
    return t < NTRK && (proj.trk[t].par[TP_ENGINE] == EG_DRUMLINE ||
                        (proj.trk[t].par[TP_ENGINE] != EG_MIDI && (proj.trk[t].wv_plays >> GRP_SHIFT & 3u) == 1u));
}
static int grp_knob(int t) { return t < NTRK && !is_drum(t) && !is_midi(t); }   /* (Play 2's KNOB 1) */
static int wv_kind(int t) { return t == AUX_PUNCH ? WK_FX : is_drum(t) ? WK_KIT : WK_MEL; }
/* "T2 P5": track t's pattern p (0-based); its end */
static __attribute__((noinline)) char *trk_pat(char *o, int t, int p)
{
    return num_s((uint32_t)p + 1u, bpe_cat(s_cat(o, TRACK_NAME[t]), S_P));
}
static int grp_page(int g, int i)
{
    const uint8_t *p;
    const int n = grp_pages(g, &p);
    return p ? p[i >= 0 && i < n ? i : 0] : PAGE_BTN[g].first + i;
}
static int grp_index(int p)
{
    int g = page_group(p), n = group_n(g);
    for (int i = 0; i < n; i++)
        if (grp_page(g, i) == p)
            return i;
    return -1;
}
/* the TP_* a page's knob k edits, -1 none */
static int fx_ef_of(int trk);
static int slot_page_param(int p, int k)              /* (a slot page's four knobs: its three and the mix) */
{
    return slot_id(p, slot_ef(p), k == 3 ? SL_MIX : SL_K1 + k);
}
/* an FX track's page 2: high-pass, low-pass, the feed into FX II, a delay's PING WIDTH -- its knobs (tp_page_param)
 * and their names (the page's, and a MOD lane's: fx_p2_knob, so a knob added here is a lane's target and named) */
static const int16_t FX_P2[4] = {TP_FENV, TP_CUT, TP_SEND2, TP_FX_WIDTH};
static const char *const FX_P2_NAME[4] = {"LOW CUT", "HIGH CUT", "TO FX II", "WIDTH"};
/* a wave's or a drift's LFO moves one target (TP_LDEST's module, TP_LX its control): LFO's KNOB 4, TP_LX, turns through all
 * the modules' (ui.c lfo_turn), and LFO 2's KNOB 1, TP_LDEST, only its start, on each note or free */
__attribute__((noinline)) static int lfo_aims(const uint8_t *par) { const int lt = par[TP_LTYPE] % NLT; return lt == LT_WAVE || lt == LT_DRIFT; }
static int tp_page_param(int p, int k, int trk)
{
    static const int16_t M[][4] = {
        {TP_E1, TP_E2, TP_E3, TP_E4}, {TP_VMODE, TP_PORTA, TP_BEND, TP_OCT}, {-1, -1, TP_HPF, TP_VOLUME},   /* (Play: the octave fourth; Play 2: the low
                                                      * cut and the volume, knob 1 free: upstream's 66a56eb, a MIDI track's as it was) */
        {TP_X1, TP_X2, TP_X3, TP_X4},
        {TP_A, TP_D, TP_S, TP_R},
        {TP_CUT, TP_RES, TP_FENV, TP_KTRK}, {TP_FA, TP_FD, TP_FS, TP_FR}, {TP_CUT, TP_RES, TP_FENV, TP_KTRK},
        {-1, -1, -1, -1}, {-1, -1, -1, -1},  /* (Mod env 1, 2: below) */
        {-1, -1, -1, -1}, {-1, -1, -1, -1},  /* (Insert 1 and Insert 2: their slots', slot_page_param) */
        {TP_SEND1, TP_SEND2, TP_PAN, TP_LEVEL},
        {-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1},   /* (FX I, FX II, Throws: their slots', or none) */
        {TP_LTYPE, TP_LSPEED, TP_LAMT, TP_LDEST},
        {TP_LX, TP_LX2, -1, -1}, {TP_PLAYER, TP_P1, TP_P2, TP_P3}, {TP_AP1, TP_AP2, TP_AP3, TP_AP4},
        {TP_P4, -1, -1, -1}, {-1, -1, -1, -1}, {TP_SEND1, TP_SEND2, TP_PAN, TP_LEVEL}};
    if (p < P_ENGINE || p > P_MIX || p == P_THROWS || p == P_WEAVE || k < 0 || k > 3)
        return -1;
    if (p == P_MENV1 || p == P_MENV2) {              /* attack, decay, release, amount (TARGET, SUSTAIN, LOOP: the
                                                      * SEL list's, list_menv): sustain 0 by default, so an ADR */
        static const uint8_t MK[4] = {ME_A, ME_D, ME_R, ME_AMT};
        return is_aux(trk) || is_drum(trk) || is_midi(trk) ? -1 : TP_ME(p - P_MENV1, MK[k]);
    }
    if (slot_page(p))                                /* (a slot's: its effect's knobs, its mixer's and its extras') */
        return slot_page_param(p, k);
    if (p == P_ENGINE && is_fx(trk))                 /* (an effect track's Engine page: its own slot's four) */
        return slot_page_param(fx_pg(trk), k);
    if (p == P_SENDS)                                /* (a kit's: the key's own, below) */
        return is_aux(trk) ? -1 : is_drum(trk) && k < 2 ? TP_DRUM(ui.in.dsound % DL_NSOUND, DP_SEND1 + k)
                                                        : M[p - P_ENGINE][k];
    if (p == P_CHARACTER)                            /* (a kit's: the whole kit's, after its bus filter) */
        return is_aux(trk) ? -1 : M[p - P_ENGINE][k];
    if (is_aux(trk)) {
        if (p == P_MIX)                              /* (the conductor and the throws: no sound, no fader) */
            return k == 3 && is_fx(trk) ? TP_LEVEL : -1;
        if (trk == AUX_BRAIN && (p == P_ENGINE || p == P_SUB))   /* key, scale, hear, snap; the Follow page: its track */
            return p == P_SUB ? (k ? -1 : TP_E1) : k < 3 ? TP_E2 + k : TP_BSNAP;
        if (p == P_ENGINE)
            return trk == AUX_WEAVE && k ? -1 : TP_E1 + k;
        if (p == P_PLAY && is_fx(trk))               /* an FX track's page 2 (FX_P2): the feed on FX I's alone, the
                                                      * width with a delay */
            return k == 2 && trk != AUX_FX1 ? -1 : k == 3 && fx_ef_of(trk) != EF_DELAY ? -1 : FX_P2[k];
        return -1;
    }
    if (proj.trk[trk].par[TP_ENGINE] == EG_H1 && (p == P_ENGINE || p == P_SUB))   /* h1: the instrument and its
                                                  * algorithm first, the sound's identity; the
                                                  * instrument's own four knobs on Sub */
        return p == P_ENGINE ? (k < 2 ? TP_X1 + k : -1) : TP_E1 + k;
    if (is_drum(trk)) {
        static const struct { uint8_t pg; int8_t dp[4]; } DPG[] = {
            {P_ENGINE, {DP_K1, DP_K2, DP_K3, DP_K4}},
            {P_PLAY,   {DP_MODEL, DP_RANDOM, DP_PAN, DP_VOLUME}},
            {P_ENV,    {DP_ATTACK, DP_HOLD, DP_DECAY, DP_LAG}},
            {P_FILTER, {DP_CUT, DP_RES, DP_FENV, DP_DRIVE}},
            {P_PLAY2,  {DP_SEND1, DP_SEND2, -1, -1}},
        };
        const int key = ui.in.dsound % DL_NSOUND;
        if (p == P_SUB)                              /* the key's knobs 5..8 (a model's with eight) */
            return kit_x_page(trk) ? TP_DRUMX(key, k) : -1;
        for (uint32_t i = 0; i < sizeof DPG / sizeof DPG[0]; i++)
            if (DPG[i].pg == p)
                return DPG[i].dp[k] < 0 ? -1 : TP_DRUM(key, DPG[i].dp[k]);
        if (p == P_MIX)                              /* (a kit has no track sends: FX, Sends has its keys') */
            return k < 2 ? -1 : M[p - P_ENGINE][k];
        if (p == P_ENV2)                             /* the key's filter envelope: attack, decay, its reach (Filter's env) */
            return k < 2 ? TP_DFE(key, k) : k == 2 ? TP_DRUM(key, DP_FENV) : -1;
        if (p >= P_PLAYERS && p <= P_PLAYERS3)       /* a kit: no player (its page shows it off) */
            return -1;
    }
    if (p == P_SUB && !x_page(trk))
        return -1;
    if (pl_type(trk) == PL_RAND) {                  /* random: P1..P3, AP1..AP4, octave */
        if (p == P_PLAYERS)
            return TP_PLAYER + k;
        if (p == P_PLAYERS2)
            return TP_AP1 + k;
        if (p == P_PLAYERS3)
            return k == 0 ? TP_P4 : k == 1 ? TP_RUP : -1;   /* the octaves down and up */
    }
    if (p == P_PLAYERS2 && pl_type(trk) != PL_ARP)
        return k == 0 ? TP_P4 : -1;
    if (p == P_PLAYERS3 && pl_type(trk) != PL_ARP)
        return -1;
    if (proj.trk[trk].par[TP_ENGINE] == EG_MIDI && (p == P_PLAY || p == P_PLAY2)) {   /* MIDI's as they were: the volume
                                                      * on Play, the octave alone on Play 2 (no voice to filter: no low cut) */
        static const int16_t MP[2][4] = {{TP_VMODE, TP_PORTA, TP_BEND, TP_VOLUME}, {TP_OCT, -1, -1, -1}};
        return MP[p == P_PLAY2][k];
    }
    if (((p == P_LFO && k == 3) || (p == P_LFO2 && !k)) && lfo_aims(proj.trk[trk].par))
        return p == P_LFO ? TP_LX : TP_LDEST;
    return M[p - P_ENGINE][k];
}

/* a pen for smooth curves: pen_to draws an anti-aliased line from the last point (pen_up lifts it) */
typedef struct { float x, y, px, py; int down, steep; } pen_t;   /* (px, py: the last segment's start; steep: its axis,
                                                                 * -1 none yet) */
static void pen_up(pen_t *p) { p->down = 0; }
static void pen_to(pen_t *p, float x, float y, uint16_t c)
{
    if (p->down) {
        int st = f_abs(y - p->y) > f_abs(x - p->x);
        if (p->steep >= 0 && st != p->steep)     /* the curve turns to the other axis: the last segment's end column too */
            cv_line_ex(p->px, p->py, p->x, p->y, c, 1.7f, 1);
        p->steep = cv_line_ex(p->x, p->y, x, y, c, 1.7f, 0);
        p->px = p->x, p->py = p->y;
    } else
        p->steep = -1;
    p->x = x, p->y = y, p->down = 1;
}
static float ease_exp(float t)                       /* 1 -> 0 along an exponential, reaching 0 at t = 1 */
{
    static const float E4 = 0.0183156f;              /* exp(-4) */
    return (fm_expf(-4.0f * t) - E4) / (1.0f - E4);
}

/* ---------------------------------------------------------- alerts --- */
#define AL_X 28
static void alert_box(int kind)
{
    uint16_t fill = kind == AL_ASK ? K_REC : kind == AL_NO ? K_PANEL2 : K_PANEL;
    uint16_t edge = kind == AL_ASK ? K_TEXT : kind == AL_NO ? K_TEXT : K_DIM;
    uint16_t badge = kind == AL_ASK ? K_BG : kind == AL_NO ? K_TEXT : K_DIM;
    uint16_t mark = kind == AL_ASK ? K_REC : K_BG;
    int32_t bx = 6, by = (HDR_H - 16) / 2;
    cv_round(1, 1, 238, HDR_H - 2, 7, edge);
    cv_round(2, 2, 236, HDR_H - 4, 6, fill);
    cv_round(bx, by, 16, 16, 8, badge);
    if (kind == AL_DONE) {
        for (int j = 0; j < 3; j++)
            cv_rect(bx + 4 + j, by + 7 + j, 2, 2, mark);
        for (int j = 0; j < 5; j++)
            cv_rect(bx + 7 + j, by + 9 - j, 2, 2, mark);
    } else if (kind == AL_UNDO || kind == AL_REDO) {
        int f = kind == AL_REDO, o = f ? -1 : 1;
        cv_rect(bx + 5 + o, by + 5, 6, 2, mark);
        cv_rect(bx + (f ? 4 : 10) + o, by + 5, 2, 6, mark);
        cv_rect(bx + 5 + o, by + 9, 6, 2, mark);
        for (int j = 0; j < 3; j++)
            cv_rect(bx + (f ? 13 - j : 2 + j) + o, by + 6 - j, 1, 2 * j + 1, mark);
    } else
        text_c_b(bx + 8, cap_y(by, 16, &LFONT_B), &LFONT_B, kind == AL_ASK ? S_LIT_8 : kind == AL_NO ? S_LIT_9 : S_I, mark);
}
static void tempo_text(char *t)                      /* "120.0" */
{
    char *e = num_s(proj.tempo_x10 / 10u, t);
    *e++ = '.';
    num_s(proj.tempo_x10 % 10u, e);
}
/* the engine's meters (eng_peak, the loudest since the last look), taken once a frame for everything that reads them:
 * the header's meter, the Mix page, the engine pictures */
static uint16_t ui_peak[NALLTRK];
static uint8_t ui_ghost[NTRK];                   /* (eng_ghost, taken with the meters) */
static void meters_take(void)
{
    for (int t = 0; t < NALLTRK; t++) {
        ui_peak[t] = eng_peak[t];
        eng_peak[t] = 0;
    }
    for (int t = 0; t < NTRK; t++) {
        ui_ghost[t] = eng_ghost[t];
        eng_ghost[t] = 0;
    }
}
static float lin_db(float g);
/* ---- what the render writes and the pages draw: one moment's a frame ---- */
/* The audio render writes the sequencer's and the engine's state from its interrupt, mid-draw, and a page taller than
 * the strip is drawn once a band, three times a frame (gfx_bands): a page reading that state live drew one moment's
 * top third and another's bottom third -- the waveforms, the kit's pads, the arp's key, the MIDI light, the MOD track,
 * the playheads (tools/lint_band_reads.py). So the pages draw `drawn`, taken once a frame by drawn_take (ui.c, before
 * the frame's follow-ups and its draws) under the lock: one moment, every track's and every band's. What fades is
 * worked out from it and the frame's clock (drawn.now), from the hit's own moment -- never eased in a draw, and never
 * by writing the render's value back (the pads' ease did, and a hit landing between its read and its write was lost).
 * Two takes stay their own: MOD VIEW's lanes (mv_take: their values and targets one moment's, at its own pace) and the
 * pictures' scope and wave (the picture that shows one takes it once a frame: too large to copy every frame) */
#define ARP_LIT_STEPS 4                              /* the arp's light (pl_light): 4 steps over 200 ms */
#define ARP_LIT_MS    200
typedef struct {                                     /* (a player, as the Players page draws it: the frame's copy, not
                                                      * the whole player -- the RAM is the pool's) */
    uint8_t held[16], nheld;
    uint8_t arp_note;
    uint8_t arp_att;                                 /* (every note on, counted: the attack, for the same pitch and a
                                                      * restart alike -- a long gate's off and on can both fall inside
                                                      * a frame, and arp_pos restarts with a phrase) */
    uint8_t chord[SN * 2], nchord;
    uint32_t phys[4];
    uint32_t on[4];                                  /* (the pitches the track holds now, after the conductor and the
                                                      * player, bit note: engine_trk_held; LOOM 2b0f32c3) */
} pl_drawn_t;
static struct {
    uint32_t now;                                    /* the frame's clock (ms), read after the moments below */
    uint8_t step[NSEQT];                             /* the playheads (eng_step) */
    uint32_t tick;                                   /* the sixteenths (seq.step_tick: WEAVE's Steps) */
    uint8_t mod_pat, mod_pos;                        /* the MOD pattern playing and its step (S27) */
    uint8_t mod_n, mod_own;                          /* MOD VIEW's lanes: their count, owners and targets (mv_take's
                                                      * moment, with their values: S27) */
    uint16_t mod_tgt[NMODL];
    uint8_t drum_lvl[NDRUM];                         /* the selected kit's last hits, 255 full, and their moments */
    uint32_t drum_ms[NDRUM];
    uint32_t midi_ms;                                /* the selected track's last note out (its port light) */
    pl_drawn_t pl;                                   /* the selected track's player (Players) */
    uint32_t nstep;                                  /* the selected track's steps since its step 1 (seq.h nstep: a
                                                      * drum of its own length's light, shown_pos), and it weaving */
    uint8_t wv;
} drawn;
/* (LOOM 3aacb093) the steps sound snd (0..10; 0xFF: the whole pattern) of track trk's pattern pt goes round: a kit
 * sound's own length as it plays (pattern.h LANE_DLEN, no longer than the pattern), else the pattern's */
static int snd_len(int trk, int pt, int snd)
{
    const tpat_t *tp = &pats.pat[trk % NSEQT][pt % NPATT];
    const int n = snd < NDRUM && is_drum(trk) ? drum_len_plays(drum_len(pats.lane, trk, pt % NPATT, snd), tp) : 0;
    return n ? n : tp_len(tp);
}
/* the steps the notes shown go round after, and where they are: the drum shown's own (shown_own, 0 none), or the
 * pattern's */
static int shown_own(int trk)
{
    return is_drum(trk) ? drum_len_plays(drum_len(pats.lane, trk, cur_pat(trk), ui.in.dsound % NDRUM), tpat(trk)) : 0;
}
static int shown_len(int trk) { const int n = shown_own(trk); return n ? n : tp_len(tpat(trk)); }
static int shown_pos(int trk)
{
    const int n = shown_own(trk);
    return n && trk == sel_trk() && !drawn.wv ? (int)(drawn.nstep % (uint32_t)n) : drawn.step[trk % NSEQT];
}
/* the arp's light: the key its note sounds now, eased out rather than cut, so a fast arp does not strobe the Players
 * page (4 steps over 200 ms -- past a 1/16's 125 ms at 120 BPM with room for the clock's jitter, so the light is still
 * up when the next note lands; at a 1/8 or slower it dims out between notes, which is what a slow arp should show).
 * Advanced once a frame by drawn_take, from its copy (bands_forget forgets it: pl_started, pl_trk, pl_oct, pl_att,
 * pl_lit) */
static uint8_t pl_started;
static int8_t pl_trk = -1;
static int8_t pl_oct = 0x7F;                        /* (signed, as ui.oct is: octave -1 is not 255) */
static uint8_t pl_att;                              /* (the arp's attack count its light last came from) */
static uint8_t pl_lit[27];                          /* each key's light, ARP_LIT_STEPS down to 0 */
#ifdef PLAT_HOST
static uint32_t pl_lights;                          /* (the tests' count: how often an attack lit a key) */
#endif
static void pl_light(int trk)
{
    static uint32_t lit_ms, lit_acc;
    uint32_t el, d;
    int i, k;
    el = pl_started ? drawn.now - lit_ms : 0;
    lit_ms = drawn.now;
    pl_started = 1;
    if (pl_trk != trk || pl_oct != ui.oct) {         /* (another track or octave: these lights are the old keys') */
        pl_trk = (int8_t)trk;
        pl_oct = ui.oct;
        pl_att = 0;
        for (i = 0; i < 27; i++)
            pl_lit[i] = 0;
    }
    lit_acc += (el > 1000u ? 1000u : el) * ARP_LIT_STEPS;   /* the light eases out by time, whatever the frame rate
                                                            * -- aged before the new note is lit, so that one is full */
    d = lit_acc / ARP_LIT_MS;
    lit_acc %= ARP_LIT_MS;
    if (d > ARP_LIT_STEPS)
        d = ARP_LIT_STEPS;
    if (d)
        for (i = 0; i < 27; i++)
            pl_lit[i] = (uint8_t)(pl_lit[i] > d ? pl_lit[i] - d : 0u);
    k = (int)drawn.pl.arp_note - (KEY_BASE + ui.oct * 12);
    if (drawn.pl.arp_note && k >= 0 && k < 27 &&     /* the note sounding now: its key goes full -- a new attack,
                                                       * whatever its pitch and however the phrase started */
        drawn.pl.arp_att != pl_att) {
        pl_lit[k] = ARP_LIT_STEPS;
#ifdef PLAT_HOST
        pl_lights++;                                 /* (the tests count the attacks the light came from) */
#endif
    }
    pl_att = drawn.pl.arp_att;
}
static void drawn_take(void)
{
    int trk = sel_trk(), i;
    const player_t *pr = &seq.player[trk < NTRK ? trk : 0];
    uint32_t irq = plat_lock();                      /* (one moment's: a few hundred bytes, the render held off for
                                                      * them; the player's arp note and its attack count read as one) */
    for (int t = 0; t < NSEQT; t++) {
        drawn.step[t] = eng_step[t];
    }
    if (trk < NSEQT) {                               /* (the sequencer's count, a look-ahead's block on at most) */
        drawn.nstep = seq.t[trk].nstep;
        drawn.wv = seq.t[trk].wv_on;
    }
    drawn.tick = seq.step_tick;
    drawn.mod_pat = seq.mod_pat;
    drawn.mod_pos = seq.mod_pos;
    for (int k = 0; k < NDRUM; k++) {
        drawn.drum_lvl[k] = eng_drum_hit[k];
        drawn.drum_ms[k] = eng_drum_hit_ms[k];
    }
    drawn.midi_ms = eng_midi_hit_ms[trk < NTRK ? trk : 0];
    drawn.pl.nheld = pr->nheld;
    drawn.pl.arp_att = pr->arp_att;
    drawn.pl.arp_note = (uint8_t)pr->arp_note;
    drawn.pl.nchord = pr->nchord;
    for (i = 0; i < 16; i++) {
        drawn.pl.held[i] = pr->held[i];
    }
    for (i = 0; i < SN * 2; i++)
        drawn.pl.chord[i] = pr->chord[i];
    for (i = 0; i < 4; i++)
        drawn.pl.phys[i] = pr->phys[i];
    if (trk < NTRK && !is_drum(trk))
        engine_trk_held(trk, drawn.pl.on);
    else
        memset(drawn.pl.on, 0, sizeof drawn.pl.on);
    drawn.now = plat_ms();                           /* (after the moments: a hit stamped before it is never later) */
    plat_unlock(irq);
    pl_light(trk);
}
/* a pad's flash and the MIDI port's light as the frame draws them: the level at the hit eased out by its age, the
 * pads' 0.6 a millisecond (10 a frame at 60 frames/s) and the port's 1.2 (lit ~179 ms: its picture is lit above 40),
 * whatever the frame rate, and every band of the frame the same */
static uint32_t pad_lvl(int k)
{
    uint32_t el = drawn.now - drawn.drum_ms[k], d = (el > 1000u ? 1000u : el) * 3u / 5u;
    return drawn.drum_lvl[k] > d ? drawn.drum_lvl[k] - d : 0u;
}
static uint32_t pad_a(int k) { return pad_lvl(k) >= 200u ? 16u : pad_lvl(k) * 16u / 200u; }   /* its ink, of 16 */
/* the selected kit's drum k hit just now: its black key's flash (leds; LOOM 12fb38fb's pad_hit, read from the frame's
 * copy of the engine's moment of the hit, drawn.drum_ms, as the pads are, for upstream's fade loop) */
static int pad_hit(int k) { return drawn.drum_ms[k] && drawn.now - drawn.drum_ms[k] < 70u; }
static uint32_t midi_lit(void)                      /* (the selected track's: the MIDI page's) */
{
    uint32_t el = drawn.now - drawn.midi_ms, d = (el > 1000u ? 1000u : el) * 6u / 5u;
    return d < 255u ? 255u - d : 0u;
}
/* the header's meter, before the track's pill: what the track plays now (its level after the fader, falling 24 dB
 * a second, -45 to -9 dB: activity more than level; the aux tracks make no sound: what they do now lights it). 0 .. HM_H pixels */
#define HM_H 17
static int hdr_meter(int trk)
{
    static float db = -60.0f;
    static uint32_t last;
    uint32_t now = plat_ms(), dt = now - last;
    float v;
    last = now;
    if (trk >= NTRK && !is_fx(trk)) {            /* COND, THROW: a step with something on it, playing; WEAVE: a
                                                  * track weaving */
        const step_t *st;
        if (trk == AUX_WEAVE)
            return (seq.wv_live | (playing() ? seq.wv_rec : 0)) ? HM_H : 0;
        if (!playing() || trk >= NSEQT)
            return 0;
        st = pst(tpat(trk), drawn.step[trk] % NSTEP);
        return step_empty(st) ? 0 : HM_H;
    }
    v = lin_db((float)ui_peak[trk] * (1.0f / 16383.5f));
    db = fm_maxf(v, db - (float)(dt > 1000u ? 1000u : dt) * 0.024f);
    if (db <= -45.0f)
        return 0;
    return 1 + (int)((fm_minf(db, -9.0f) + 45.0f) * (float)(HM_H - 1) / 36.0f);
}
/* the battery, small and upright at the header's right (plat_battery): three bars from the foot, red at one or none;
 * a USB host powering the FM-1, a bolt instead. 7 wide; -1 (not read yet): nothing */
#define BATT_W (LARGE ? 10 : 7)                 /* (large type: half as big again, rows 3..25) */
static void draw_batt(int32_t x, int b)
{
    uint16_t c = b >= 0 && b <= 1 ? K_REC : K_DIM;
    if (LARGE) {                                     /* the nub, the body 20 px, three bars 4 px; charging: the bolt */
        cv_round(x + 3, 3, 4, 3, 0, c);
        cv_round(x, 6, BATT_W, 20, 2, c);
        ui_r(x + 1, 7, BATT_W - 2, HRC(18, 1, CK_BG));
        if (b == 4) {
            cv_linef((float)x + 6.4f, 9.0f, (float)x + 2.6f, 16.5f, K_TEXT, 1.6f);
            cv_linef((float)x + 2.6f, 16.5f, (float)x + 6.4f, 13.5f, K_TEXT, 1.6f);
            cv_linef((float)x + 6.4f, 13.5f, (float)x + 2.3f, 23.0f, K_TEXT, 1.6f);
            return;
        }
        for (int i = 0; i < b && i < 3; i++)
            cv_rect(x + 2, 20 - i * 6, BATT_W - 4, 4, b <= 1 ? K_REC : K_TEXT);
        return;
    }
    cv_round(x + 2, 3, 3, 2, 0, c);              /* the nub; all of it rows 3..17, by the tempo's digits (6..16) */
    cv_round(x, 5, BATT_W, 13, 1, c);
    ui_r(x + 1, 6, BATT_W - 2, HRC(11, 0, CK_BG));
    if (b == 4) {
        cv_linef((float)x + 4.3f, 7.0f, (float)x + 1.7f, 12.0f, K_TEXT, 1.2f);   /* (about column x + 3, the middle) */
        cv_linef((float)x + 1.7f, 12.0f, (float)x + 4.3f, 10.0f, K_TEXT, 1.2f);
        cv_linef((float)x + 4.3f, 10.0f, (float)x + 1.5f, 16.0f, K_TEXT, 1.2f);
        return;
    }
    for (int i = 0; i < b && i < 3; i++)
        cv_rect(x + 2, 14 - i * 3, BATT_W - 4, 2, b <= 1 ? K_REC : K_TEXT);
}
#ifdef PLAT_HOST
static int msg_too_wide;                         /* hints and messages that did not fit (the host fails on them) */
#endif
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
static void hdr_cut_(const felucca_font_t *f, const char *s, int32_t room)   /* a message's part cut in the header */
{
    static char last[64];
    if (text_w(f, s) <= room || !strncmp(last, s, sizeof last - 1u))
        return;
    strncpy(last, s, sizeof last - 1u);
    printf("  FAIL message cut in the header: %s\n", s);
    msg_too_wide++;
}
#endif
/* The title follows the four step knobs. A latched editor has its own selection in the tag. */
static int step_held(void)
{
    return steps_page(ui.page) && ui.in.held && is_seqt(sel_trk()) && !ui.in.edpg && ui.in.ed != ED_TRICK && !rec_settings();
}
static const char *page_title(void)
{
    static char t[12];
    if (!step_held()) {
        if (ui.page != P_SONG || proj_slot >= NPROJ)        /* (no slot: "Song" as it was) */
            return page_name_of(ui.page, sel_trk());
        char *e = s_cat(t, page_name_of(ui.page, sel_trk()));   /* the Song page names the open project's slot */
        *e++ = ' ';
        num_s((uint32_t)proj_slot + 1u, e);
        return t;
    }
    const int n = __builtin_popcount(ui.in.held);
    if (n > 1)
        bpe_cat(num_s((uint32_t)n, t), S_STEPS);
    else
        num_s((uint32_t)step_shown(ui.in.held_first) + 1u, bpe_cat(t, S_STEP_2));
    return t;
}

/* Keep the header out of ui_frame for flash size (SYNC, 2026-12-14). */
static __attribute__((noinline)) void draw_header(void)
{
    char t[40];
    int mh = 0;
    int msg = plat_ms() < ui.msg_until, rec = recording(), ext = seq.ext, ask = ui.ask, cnt = seq.count_in;
    int pk = BT_PASSKEY();                     /* a pairing's code, waiting to be typed on the phone */
    uint32_t h = hash_u(2166136261u + (uint32_t)(pk + 1) + ((uint32_t)lst.bt << 24) + ((uint32_t)(lst.open ? lst.sub : 0) << 16), ui.page | (uint32_t)msg << 8 | (uint32_t)ui.dirty << 9 | (uint32_t)rec << 11 |
                                         (uint32_t)ext << 12 | (uint32_t)ask << 14 | (uint32_t)proj.tempo_x10 << 16);
    h = hash_u(h, (uint32_t)(plat_battery() + 1));
    h = hash_u(h, (uint32_t)proj_slot);
    h = hash_u(h, (uint32_t)cnt | (uint32_t)playing() << 8 | (uint32_t)is_drum(sel_trk()) << 9 |
                      (uint32_t)page_trk(ui.page) << 10 | (uint32_t)trk_ink(page_trk(ui.page)) << 16);
    h = hash_u(h, (uint32_t)cur_scene() | (uint32_t)seq.rec_wait << 8);
    if (step_held())
        h = hash_u(h, (uint32_t)ui.in.held | (uint32_t)ui.in.bar << 16);
    if (msg)
        h = hash_u(h, ui.msg_until ^ (uint32_t)ui.msg_no << 31);
    if (ask)
        h = hash_s(h, ui.ask_q);
    meters_take();
    if (((ui.page >= P_STEPS && ui.page <= P_PLAYERS3) || ui.page == P_WEAVE) &&
        (ui.page != P_THROWS || sel_trk() == AUX_PUNCH) && !fx_page(ui.page))
        mh = hdr_meter(page_trk(ui.page));
    h = hash_u(h, (uint32_t)mh);
    if (h == ui.sig[0])
        return;
    ui.sig[0] = h;
    cv_begin(240, HDR_H, K_BG);
    if (pk >= 0) {                                   /* (first: a pairing waits only so long) */
        int32_t x;
        alert_box(AL_INFO);
        x = ui_tb(AL_X, 4, S_PIN, FSPEC(FT_B, AL_L, CK_TEXT));
        for (int i = 5, v = pk; i >= 0; i--, v /= 10)
            t[i] = (char)('0' + v % 10);
        t[6] = 0;
        ui_t(x + 8, 4, t, FSPEC(FT_B, AL_L, CK_TEXT));
    } else if (ask) {
        alert_box(AL_ASK);
        if (text_w(&FONT_B, ui.ask_q) <= 206)
            ui_t(AL_X, 4, ui.ask_q, FSPEC(FT_B, AL_L, CK_BG));   /* (the ground on red: the text's ink is 2.6:1 there) */
        else if (text_w(&FONT_S, ui.ask_q) <= 208)
            ui_t(AL_X, 5, ui.ask_q, FSPEC(FT_S, AL_L, CK_BG));
        else
            ui_tf(AL_X, 5, ui.ask_q, FWCAP(FT_XS, 232 - AL_X, CK_BG, 0));
    } else if (cnt && playing()) {
        int32_t x = ui_tb(8, 4, S_COUNT_IN_2, FSPEC(FT_B, AL_L, CK_TEXT));
        num_s((uint32_t)cnt, t);
        ui_t(x + 8, 4, t, FSPEC(FT_B, AL_L, CK_REC));
        ui_r(222, 8, 9, HRC(9, 4, CK_REC));
    } else if (msg) {
        int no = ui.msg_no;
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
#define hdr_cut(f, s, room) hdr_cut_(f, s, room)
#else
#define hdr_cut(f, s, room) ((void)0)
#endif
        int32_t x;
        alert_box(no ? AL_NO : ui.msg_kind);
        {   /* (large type: a long first part a size down, the second after it as room allows) */
            const felucca_font_t *mf = LARGE && text_w(&FONT_B, ui.msg[0]) > 140 ? &LFONT_B : &FONT_B;
            x = cv_text(AL_X, LARGE ? cap_y(0, HDR_H, mf) : 4, mf, ui.msg[0], K_TEXT);
        }
        {   /* the second part smaller when it does not fit (cut only past the smallest) */
            const uint16_t c2 = no ? K_TEXT : K_DIM;   /* (a refusal's box is the lighter panel) */
            int32_t room = 232 - (x + 8);
            const felucca_font_t *f = text_w(&FONT_B, ui.msg[1]) <= room ? &FONT_B
                                    : text_w(&FONT_S, ui.msg[1]) <= room ? &FONT_S
                                    : !LARGE || text_w(&FONT_XS, ui.msg[1]) <= room ? &FONT_XS
                                    : text_w(&LFONT_S, ui.msg[1]) <= room ? &LFONT_S : &LFONT_XS;   /* (large: 15, 12) */
            if (LARGE && f == &LFONT_XS && text_w(f, ui.msg[1]) > room) {   /* (two lines of 12 px in the 30) */
                char l1[48];
                uint32_t n = 0, cut = 0;
                for (; ui.msg[1][n] && n < sizeof l1 - 1u; n++) {
                    l1[n] = ui.msg[1][n];
                    l1[n + 1] = 0;
                    if (l1[n] == ' ' && text_w(f, l1) <= room)
                        cut = n;
                }
                if (cut) {
                    l1[cut] = 0;
                    cv_text(x + 8, 2, f, l1, c2);
                    hdr_cut(f, ui.msg[1] + cut + 1, room);
                    text_fit(x + 8, 14, f, ui.msg[1] + cut + 1, room, c2);
                } else {
                    hdr_cut(f, ui.msg[1], room);
                    text_fit(x + 8, cap_y(0, HDR_H, f), f, ui.msg[1], room, c2);
                }
            } else {
                if (LARGE)                           /* (the normal header's check: ui.c say_as) */
                    hdr_cut(f, ui.msg[1], room);
                text_fit(x + 8, LARGE ? cap_y(0, HDR_H, f) : f == &FONT_XS ? 6 : 4, f, ui.msg[1], room, c2);
            }
        }
    } else if (seq.rec_wait && playing()) {      /* recording on the first note: waiting for it */
        ui_tb(8, 4, S_PLAY_A_NOTE, FSPEC(FT_B, AL_L, CK_TEXT));
        ui_r(222, 8, 9, HRC(9, 4, CK_REC));
    } else {
        int32_t r = 232, x = 8, py = LARGE ? 3 : 4, ph = LARGE ? 24 : 17;   /* (large type: taller pills, 30 px) */
        const char *bn = BTN_LABEL[PAGE_BTN[page_group(ui.page)].btn];
        const char *pn = lst.open ? list_title() : page_title();
        int32_t w = text_w(&FONT_XS, bn) + 6;
        if (((ui.page >= P_STEPS && ui.page <= P_PLAYERS3) || ui.page == P_WEAVE || ui.page == P_MOD ||
             ui.page == P_NOFX) &&
            (ui.page != P_THROWS || sel_trk() == AUX_PUNCH) && !fx_page(ui.page)) {   /* a track's page (the MOD track's:
                                                      * its own pill; FX I and II: GLO's, named by their title) */
            int pt = ui.page == P_MOD ? AUX_BRAIN : page_trk(ui.page);
            const char *tn = ui.page == P_MOD ? "MOD" : TRACK_NAME[pt];
            int32_t tw = text_w(&FONT_XS, tn) + 10;
            ui_r(x, py, 5, HRC(ph, 2, CK_PANEL));      /* the meter's well, then its level from the foot */
            if (mh)
                cv_round(x, py + ph - mh * ph / HM_H, 5, mh * ph / HM_H, 2, trk_ink(pt));
            x += 9;
            cv_round(x, py, tw, ph, ph / 2, trk_ink(pt));
            ui_t(x + 5, cap_y(py, ph, &FONT_XS) - 1, tn, FSPEC(FT_XS, AL_L, CK_BG));
            x += tw + 5;
        }
        if (LARGE)
            w += 4;
        {   /* large type: the button's pill gives way when the page's name would not fit even a size down */
            char tt[12];
            int32_t room;
            if (ext)
                bpe_cat(tt, S_EXT);
            else
                tempo_text(tt);
            room = r - (plat_battery() >= 0 ? BATT_W + 5 : 0) - text_w(&FONT_S, tt) - 8 - x;
            if (!LARGE || w + 6 + text_w(&LFONT_B, pn) <= room) {
                ui_r(x, py, w, HRC(ph, 3, CK_DIM));
                ui_r(x + 1, py + 1, w - 2, HRC(ph - 2, 2, CK_BG));
                ui_t(x + (LARGE ? 5 : 3), cap_y(py, ph, &FONT_XS) - 1, bn, FSPEC(FT_XS, AL_L, CK_DIM));
                x += w + 6;
            }
        }
        {   /* the page's name (large type: a size down when it would meet the tempo, the battery) */
            const felucca_font_t *nf = &FONT_B;
            if (LARGE) {
                char tt[12];
                if (ext)
                    bpe_cat(tt, S_EXT);
                else
                    tempo_text(tt);
                int32_t room = r - (plat_battery() >= 0 ? BATT_W + 5 : 0) - text_w(&FONT_S, tt) - 8 - x - (rec ? 16 : 0);
                if (text_w(nf, pn) > room)
                    nf = &LFONT_B;
                if (text_w(nf, pn) > room) {         /* (still too long: as far as it goes) */
                    x = text_fit(x, cap_y(0, HDR_H, nf), nf, pn, room, K_TEXT);
                    nf = 0;
                }
            }
            if (nf)
                x = cv_text(x, LARGE ? cap_y(0, HDR_H, nf) : 4, nf, pn, K_TEXT);   /* (pn: page_name_of) */
        }
        if (plat_battery() >= 0) {               /* the battery at the right, by the tempo */
            r -= BATT_W;
            draw_batt(r, plat_battery());
            r -= 5;
        }
        if (ext)
            bpe_cat(t, S_EXT);
        else
            tempo_text(t);
        r -= text_w(&FONT_S, t);
        ui_t(r, LARGE ? cap_y(0, HDR_H, &FONT_S) : 4, t, FSPEC(FT_S, AL_L, CK_TEXT));
        r -= 6;
        if (rec) {                                   /* (before the scene: the scene gives way) */
            r -= 10;
            ui_r(r, HDR_H / 2 - 4, 9, HRC(9, 4, CK_REC));
            r -= 6;
        }
        num_s((uint32_t)cur_scene() + 1u, bpe_cat(t, S_S));   /* the scene playing, on every page */
        if (r - text_w(&FONT_S, t) >= x + 6) {
            r -= text_w(&FONT_S, t);
            ui_t(r, LARGE ? cap_y(0, HDR_H, &FONT_S) : 4, t, FSPEC(FT_S, AL_L, CK_DIM));
            r -= 6;
        }
        if (ui.dirty && LARGE && r - 8 >= x + 4)    /* large type: unsaved, a dot */
            ui_r(r - 7, HDR_H / 2 - 3, 7, HRC(7, 3, CK_DIM));
        else if (ui.dirty && r - text_w(&FONT_XS, "unsaved") >= x + 6)   /* (where it fits: a long name before it) */
            ui_tb(r - text_w(&FONT_XS, "unsaved"), 5, S_UNSAVED, FSPEC(FT_XS, AL_L, CK_DIM));
    }
    cv_blit(0, 0);
}

/* ------------------------------------------------------- MOD VIEW --- */
/* MOD VIEW (Setup; proj.rsv[3] MOD_VIEW_OFF): what the LFOs and the envelopes do inside the selected track's newest
 * voice, drawn while it sounds (silent: what its free-running LFO and the shared LFO do): a tick on a knob an LFO
 * moves, the Filter page's curve at the cutoff as it sounds, a dot on the Envelope pages' curves. The engine writes it
 * once a block (synth.h synth_mod); mv is the screen's copy, taken every other frame (so the pictures redraw at 30
 * fps at most, and only for a change they show). Off while the audio's load is high: over MV_GUARD_ON % until under
 * MV_GUARD_OFF % (the guard's average) */
#define MV_GUARD_ON (80u << 8)                      /* the guard's average, Q8: in whole percent 80.x % reads 80 and
                                                     * the guard would never trip */
#define MV_GUARD_OFF (70u << 8)
static synth_mod_t mv = {.of = NTRK, .mp = {-1, -1}};   /* (a frame before the first snapshot ticks nothing) */
static uint8_t mv_guard;
static uint32_t mv_sus;                             /* (when the Envelope page's note reached its sustain, ms | 1; 0 not in it) */
static int32_t mv_fc, mv_dot = -1;                  /* (the host's checks: the Filter curve's cutoff, x; the
                                                     * Envelope page's dot, x; -1: none drawn) */
#ifdef PLAT_HOST
static char env_cap[40];                            /* (the host's check: the Envelope pages' caption as last drawn) */
#endif
static float mv_menv(int p)                         /* what the mod envelopes add to parameter p now (knob units; the
                                                     * cutoff's is in mv.tick already, S9) */
{
    return (p == mv.mp[0] ? mv.moff[0] : 0.0f) + (p == mv.mp[1] ? mv.moff[1] : 0.0f);
}
static int mod_view(void) { return !(proj.rsv[3] & MOD_VIEW_OFF) && !mv_guard; }
/* the MOD lanes' values as MOD VIEW shows them (the knobs' words and bars, the pictures): taken each frame, or four
 * times a second while the audio's load is over MV_SLOW % (a glide moves them every block: each frame the knob band
 * and a page's curves drawn again, the main loop's time the audio's busy blocks leave it) */
#define MV_SLOW (60u << 8)                          /* (the guard's average, Q8, as MV_GUARD_ON: S12) */
static uint8_t mv_snap[NMODL];
static uint32_t mv_snap_ms;
#ifdef PLAT_HOST
static uint32_t mv_takes;                           /* (the host's check: the takes, mvreset from 0) */
#endif
static void mv_take(uint32_t ld)
{
    const uint32_t now = plat_ms();
    uint32_t irq;
    if (ld > MV_SLOW && now - mv_snap_ms < 250u)
        return;
    mv_snap_ms = now;
#ifdef PLAT_HOST
    mv_takes++;
#endif
    irq = plat_lock();                               /* (ours, S27: the lanes' count, owners and targets taken with
                                                      * their values, one moment's: the interrupt moves them all) */
    drawn.mod_n = seq.mod_n;
    drawn.mod_own = seq.mod_own;
    for (int i = 0; i < NMODL; i++) {
        drawn.mod_tgt[i] = seq.mod_tgt[i];
        mv_snap[i] = i < drawn.mod_n ? seq.lrt[seq.mod_lane[i] % NLANE].applied : LOCK_NONE;
    }
    plat_unlock(irq);
}
static int mv_value(int tgt, int p)                 /* the value MOD VIEW shows on (tgt, p), -1 none
                                                     * (seq_mod_value's) */
{
    const uint16_t key = (uint16_t)(tgt << 9 | p);
    for (int i = 0; i < drawn.mod_n && i < NMODL; i++)
        if ((drawn.mod_own >> i & 1u) && drawn.mod_tgt[i] == key)
            return mv_snap[i] == LOCK_NONE ? -1 : mv_snap[i];
    return -1;
}
/* what the pages can show: MOD VIEW on, the guard clear, and a sequencer track whose engine has voices of its own
 * (a kit's and a MIDI track's modulation is their own pages' business, upstream's design too) */
static int mod_shows(void)
{
    int trk = sel_trk();
    return mod_view() && trk < NTRK && eg_synth(proj.trk[trk].par[TP_ENGINE]);
}
static void mod_take(void)
{
    int trk = sel_trk(), want;
    uint32_t ld = eng_guard_avg_q8();                /* (engine.c: the load the overload guard averages) */
    mv_fc = mv_dot = -1;                             /* (what draws this frame sets them: the last frame's are gone) */
    if (ld > MV_GUARD_ON)
        mv_guard = 1;
    else if (ld < MV_GUARD_OFF)
        mv_guard = 0;
    mv_take(ld);
    want = mod_shows();
    synth_mod.trk = (uint8_t)(want ? trk : 0xFF);
    if (!want) {                                     /* off at once, not a frame of the last values */
        mv.of = NTRK;
        return;
    }
    if (ui.frame & 1u)
        return;
    synth_mod_snapshot(&mv);                     /* (synth.c: the publisher's sequence, and one whole copy of it) */
    if (mv.of != trk)
        mv.of = NTRK;
}

/* ----------------------------------------------------------- knobs --- */
typedef struct {
    const char *name;
    char val[24];
    int32_t num, max;
    int32_t live;                                    /* (max > 0) a lock or a motion's value now, as num; -1 none: a dot */
    int32_t mod;                                     /* (max > 0) MOD VIEW: 1 + an LFO's value now, as num; 0 none: a tick */
    uint8_t ctr;                                     /* the bar from its centre (a master filter's: LP to the left, HP
                                                      * to the right, off a mark at the centre) */
    uint8_t lst;                                     /* its value a choice from a list, not an amount: where it is in the list
                                                      * (knob_bar: a pill an option, or a thumb) */
    uint8_t glb;                                     /* the project's, on a page in the track's colors: its bar in the project's */
} knob_t;
/* 4-arg knob setter (fits r0..r3, zero stack spill on pi32v2); kv0 for bar-less knobs. */
static __attribute__((noinline)) void kv_bar(knob_t *k, const char *name, const char *val, uint32_t nm)
{
    uint32_t i;
    k->name = name;
    for (i = 0; i < sizeof k->val - 1u && val[i]; i++)
        k->val[i] = val[i];
    k->val[i] = 0;
    k->num = (int16_t)(nm & 0xFFFFu);
    k->max = (uint16_t)(nm >> 16);
}
static __attribute__((noinline)) void kv0(knob_t *k, const char *name, const char *val) { kv_bar(k, name, val, 0u); }
static inline void kv(knob_t *k, const char *name, const char *val, int32_t num, int32_t max)
{
    if (!num && !max)
        kv0(k, name, val);
    else
        kv_bar(k, name, val, ((uint32_t)(uint16_t)(int16_t)num) | ((uint32_t)(uint16_t)max << 16));
}
static __attribute__((noinline)) void kn(knob_t *k, const char *name, int32_t v, int32_t max)
{
    k->name = name;
    num_i(v, k->val);
    k->num = v;
    k->max = max;
}
/* the Euclid page's (P_EUC): the entry it shows (a kit: the key shown; a synth track: its one), and its values (none: 0)
 * on the pattern shown; the length its hits go round (its own, else the pattern's loop) */
static int eu_entry(int trk) { return is_drum(trk) ? ui.in.dsound % NDRUM : 0; }
static int eu_get(int trk, int f)
{
    const int v = lane_val(pats.lane, NLANE, trk, cur_pat(trk), LANE_EUC, f == EU_NOTE ? EU_NOTE : EU_AT(eu_entry(trk)) + f);
    return v == LOCK_NONE ? 0 : v;
}
/* Euclid hits step s (the entry shown), by its place in the pattern's loop (its own length: the first round from the
 * loop's start, as it plays once the pattern starts) */
static int eu_step(int trk, int s)
{
    const int k = eu_get(trk, EU_PULSES), own = eu_get(trk, EU_LEN);
    int f, e;
    if (!k)
        return 0;
    pat_loop(tpat(trk), &f, &e);
    if (s < f || s >= e)
        return 0;
    return eu_hit(k, own ? own : e - f, eu_get(trk, EU_ROT), own ? (s - f) % own : s - f);
}
static int eu_len(int trk)
{
    int f, e;
    pat_loop(tpat(trk), &f, &e);
    return eu_get(trk, EU_LEN) ? eu_get(trk, EU_LEN) : e - f;
}
/* the master filter's three knobs (fx.h MS_DFILT, MS_MELF, MS_MFILT): which (0 drums, 1 melodic, 2 mix; -1 another) */
static int mfilt_k(int m) { return m == MS_DFILT ? 0 : m == MS_MELF ? 1 : m == MS_MFILT ? 2 : -1; }
/* a master filter's knob: "LP 5.8 kHz", "off", "HP 120 Hz" (LOOM fa088b9) */
static void mfilt_text(int v, char *t)
{
    float hz = master_filter_hz(v);
    char *e;
    if (hz == 0.0f) {
        bpe_cat(t, S_OFF);
        return;
    }
    e = bpe_cat(t, hz < 0.0f ? S_HP : S_LP);
    hz = hz < 0.0f ? -hz : hz;
    if (hz < 1000.0f) {
        bpe_cat(num_i((int32_t)(hz + 0.5f), e), S_HZ);
    } else {
        int32_t d = (int32_t)(hz * 0.01f + 0.5f);   /* (tenths of a kHz) */
        e = num_i(d / 10, e);
        *e++ = '.';
        bpe_cat(num_i(d % 10, e), S_KHZ);
    }
}
/* its knob: "drum LP" "5.8 kHz", "melodic" "off", "mix HP" "120 Hz" */
static void mfilt_knob(knob_t *k, int m, int v)
{
    static const char *const NM[3][3] = {{"drums", "drum LP", "drum HP"}, {"melodic", "mel LP", "mel HP"},
                                         {"mix", "mix LP", "mix HP"}};
    const float hz = master_filter_hz(v);
    const int f = mfilt_k(m);
    char t[16];
    mfilt_text(v, t);
    kv(k, NM[f][hz > 0.0f ? 1 : hz < 0.0f ? 2 : 0], hz != 0.0f ? t + 3 : t, v, 127);
    k->ctr = 1;
}
/* the master's pump: its depth (0 .. 24 dB), its source, its release */
static void pump_text(int v, char *t)
{
    int d = (v * 240 + 63) / 127;
    char *e = num_i(d / 10, t);
    *e++ = '.';
    e = num_i(d % 10, e);
    bpe_cat(e, S_DB);
}
static const char *pump_by_text(int v, char *t)
{
    if (v == PB_KICK)
        return "kick";
    if (v == PB_METRO)
        return "metronome";
    num_i(v - PB_T1 + 1, bpe_cat(t, S_T));
    return t;
}
static __attribute__((noinline)) void kname_raw(knob_t *k, const char *name, const char *const *names, uint32_t vn)
{
    const int v = (int16_t)(vn & 0xFFFFu), n = (int)(vn >> 16), c = clampi(v, 0, n - 1);
    kv_bar(k, name, names[c], (uint32_t)(uint16_t)c | ((uint32_t)(uint16_t)(n > 1 ? n - 1 : 0) << 16));
    k->lst = 1;
}
static inline void kname(knob_t *k, const char *name, const char *const *names, int v, int n)
{
    kname_raw(k, name, names, ((uint32_t)(uint16_t)(int16_t)v) | ((uint32_t)(uint16_t)n << 16));
}
static const char *short_name(const char *n)        /* a knob name short enough for the strip */
{
    return s_eq(n, "frequency") ? "freq" : s_eq(n, "modulation") ? "mod" : s_eq(n, "feedback") ? "feedback"
           : s_eq(n, "envelope") ? "env" : s_eq(n, "keytrack") ? "keytrack" : n;
}
/* a track parameter's knob: its name and value as synth.c prints them (the value v, or the track's) */
static void kpar_val(knob_t *k, const uint8_t *par, int p, int v);
static void ktp_val(knob_t *k, int trk, int p, int v) { kpar_val(k, proj.trk[trk].par, p, v); }
/* a parameter's knob read through par (a track's, or one made up for its texts: the shared pump's) */
static void kpar_val(knob_t *k, const uint8_t *par, int p, int v)
{
    const tp_info_t *in = tp_info_par(p, par);
    char num[16], unit[6], val[24], *e;
    if (!in->name || !in->name[0] || s_eq(in->name, "-"))
        return;
    tp_text_par(p, v, par, num, unit);
    e = s_cat(val, num);
    if (unit[0]) {
        if (unit[0] != '%')
            e = bpe_cat(e, S_LIT);
        s_cat(e, unit);
    }
    kv(k, short_name(in->name), val, v - in->lo, in->hi - in->lo);
    if (p == TP_LDEST && in->hi == NLD - 1)          /* (the LFO's start: one of two) */
        k->num = v >= LD_FREE, k->max = 1;
    if (p == TP_LX && lfo_aims(par)) {               /* (the LFO's target: its place among all the track has) */
        int m, x, n = 0;
        k->num = 0;
        for (int i = 0; i < NLFO_TARGET; i++)
            if (lfo_target_at(par, i, &m, &x)) {
                if (x == v && (par[TP_ENGINE] == EG_MIDI || m == (par[TP_LDEST] & 3)))
                    k->num = n;
                n++;
            }
        k->max = n - 1;
    }
    k->ctr = in->kind == PK_BIP || in->kind == PK_BIPST || in->kind == PK_CENT;   /* (a value either side of a centre,
                                                  * an amount, semitones or cents: filled from it, #110) */
    k->lst = in->kind == PK_NAMES || in->kind == PK_SWITCH || p == TP_CHAN || s_eq(in->name, "target") ||
             (in->hi == NMIDI_CC - 1 && in->kind == PK_NUM);   /* (numbers that pick: a
                                                  * channel, a target, a way to play, the MIDI engine's CCs) */
}
static void ktp(knob_t *k, int trk, int p)
{
    if (p >= 0 && p < NTP) {
        int lv = engine_live(trk, p);
        ktp_val(k, trk, p, proj.trk[trk].par[p]);
        if (lv >= 0 && k->max > 0 && !((p == TP_LX || p == TP_LDEST) && lfo_aims(proj.trk[trk].par))) {   /* the base shown, the locked value now a dot on its bar */
            const tp_info_t *in = tp_info_par(p, proj.trk[trk].par);
            lv -= in->lo;
            k->live = lv < 0 ? 0 : lv > k->max ? k->max : lv;
        }
        if (mv.of == trk && k->max > 0) {        /* MOD VIEW: an LFO moves it, a tick where it has it now */
            int m = p == TP_CUT && (mv.lp == TP_CUT || mv.gp == TP_CUT || mv.mp[0] == TP_CUT || mv.mp[1] == TP_CUT)
                        ? f_floor(mv.tick + 0.5f)    /* (the cutoff's tick is absolute: its own clamp order) */
                        : f_floor((p == mv.lp ? mv.loff : 0.0f) + (p == mv.gp ? mv.goff : 0.0f) + mv_menv(p) + 0.5f);
            if (p == mv.lp || p == mv.gp || p == mv.mp[0] || p == mv.mp[1])
                k->mod = 1 + clampi(m + (p == TP_CUT ? 0 : k->live >= 0 ? k->live : k->num), 0, k->max);
        }
    }
}
/* ---------------------------------------------------------- the MOD track --- */
/* its page (P_MOD) edits the scene's MOD pattern (a scene with none, "-": the one edited last, ui.mod_pat); ALGORITHM
 * picks one of its lanes (ui.mod_lane). A lane's target: a parameter of T1-T8, FX I or FX II, or the master's
 * (MODT_MST: fx.h MS_*) (LOOM 0c03d2b) */
static int mod_pat_now(void)
{
    int m = pats.scene_mod[cur_scene()];
    return m ? (m - 1) % NPATT : ui.mod_pat % NPATT;
}
static int mod_none(void) { return !pats.scene_mod[cur_scene()]; }   /* the scene's MOD pattern "-": no lanes shown */
static const char *const LANE_SHAPE_NAME[NLS] = {"step", "ramp", "slow start", "slow end", "smooth"};   /* (LS_*) */
static int mod_lanes_now(uint8_t *ix) { return mod_none() ? 0 : mod_lanes(pats.lane, mod_pat_now(), ix); }
/* the step KNOB 4 sets with none held: the one last tapped on the lane picked (-1: none, or the lane or the length
 * changed since) */
static int mod_tap_step(int l)
{
    const int st = ui.mod_tap - 1;
    return l >= 0 && ui.mod_tap && ui.mod_tap_l == l + 1 && st < md_len(&pats.mod[mod_pat_now()]) ? st : -1;
}
static int mod_lane_now(void)                        /* the lane picked: its pool index, -1 none */
{
    uint8_t ix[NMODL];
    int n = mod_lanes_now(ix);
    return n ? ix[ui.mod_lane < n ? ui.mod_lane : n - 1] : -1;
}
static int mod_val(int tgt, int p) { return tgt == MODT_MST ? proj.master[p % NMS] : proj.trk[tgt % NALLTRK].par[p % NTP]; }
/* (a track's range as a lock on it is held to, project.c lock_range: an instrument's tp_info_par, an aux track's
 * 0 to its knob's top, aux_top -- FX I and FX II 127 -- since tp_info_par takes an effect track's catalog id for an
 * engine number, 17ad4874, ac7a318e) */
static int mod_lo(int tgt, int p)
{
    int lo, hi;
    if (tgt == MODT_MST)
        return 0;
    lock_range(tgt % NALLTRK, p, &lo, &hi);
    return lo;
}
static int mod_hi(int tgt, int p)
{
    int lo, hi;
    if (tgt == MODT_MST)
        return master_max(p);
    lock_range(tgt % NALLTRK, p, &lo, &hi);
    return hi;
}
static void slot_knob_v(knob_t *k, int pg, int j, int v);
/* a slot's knob a lane can take (Insert 1, Insert 2, FX I, FX II): the slot page whose j it is (SL_K1 .. SL_K3,
 * SL_MIX, an extra), -2 a slot's it is but not one a lane takes, -1 no slot's. Upstream's tp_info_par names a slot's
 * knobs by its effect (slot_info); ours names them generically (synth.c INS_P) and takes an FX track's effect for an
 * engine, so the slot page's own words judge them here: a knob its effect names, not a list's (EK_LIST, upstream's
 * PK_NAMES), not the reverb's type nor a named extra (the phaser's STYLE and SYNC: efx_extra_name, spec §3), none while
 * the slot is off; the mix always. *j: the slot's j */
static int mod_slot_pg(int tgt, int p, int *j)
{
    static const uint8_t PG[2] = {P_CHARACTER, P_INSERT2};
    uint8_t keep = proj.trk_sel;
    int r = -1;
    proj.trk_sel = (uint8_t)tgt;                     /* (Insert 1 and 2 are the instrument picked's: slot_trk) */
    for (int q = 0; q < 2 && r < 0; q++) {
        const int pg = tgt == AUX_FX1 || tgt == AUX_FX2 ? (q ? -1 : fx_pg(tgt)) : PG[q];
        const int ef = pg < 0 ? EF_OFF : slot_ef(pg), mode = pg < 0 ? 0 : slot_mode(pg);
        for (int i = SL_K1; pg >= 0 && i < NSL && r < 0; i++) {
            const int x = i <= SL_K3 ? i - SL_K1 : 3 + i - SL_X1;
            const char *w = i == SL_MIX ? "mix" : efx_knob_word(ef, mode, x);
            if (slot_id(pg, ef, i) != p)
                continue;
            *j = i;
            r = i == SL_MIX || (ef != EF_OFF && w && w[0] != '-' && !(x < 3 && EFX[ef].kind[x] == EK_LIST) &&
                                !(i == SL_X1 && ef == EF_REVERB) && !(x >= 3 && efx_extra_name(ef, x - 3, 0)))
                    ? pg : -2;
        }
    }
    proj.trk_sel = keep;
    return r;
}
/* the knob of FX track trk's page 2 that edits p (FX_P2), -1 none: a lane's target there is what the page edits */
static int fx_p2_knob(int trk, int p)
{
    for (int k = 0; k < 4; k++)
        if (tp_page_param(P_PLAY, k, trk) == p)
            return k;
    return -1;
}
/* a target a lane can take: a knob of a sound, an effect or the master, or an instrument track's player (not what picks
 * an engine, an effect, a type, a model, a channel, a route; not one nothing reads: spec §7, S10) */
static int mod_target_ok(int tgt, int p)
{
    const tp_info_t *in;
    int j, pg;
    if (tgt == MODT_MST)                             /* (and Master FX's named extras, the phaser's STYLE and SYNC, while
                                                      * its effect names them: as a slot's, mod_slot_pg) */
        return p >= 0 && p < NMS && p != MS_CTYPE && p != MS_PUMP_BY && p != MS_PUMP_ACC &&
               !((p == MS_CX2 || p == MS_CX3) && efx_extra_name(proj.master[MS_CTYPE], p - MS_CX1, 0));
    if ((tgt < 0 || tgt >= NTRK) && tgt != AUX_FX1 && tgt != AUX_FX2)
        return 0;
    if (((p >= TP_PLAYER && p <= TP_AP4) || p == TP_RUP) && (tgt >= NTRK || is_drum(tgt)))
        return 0;                                    /* (the player and its settings: an instrument track's; the
                                                      * sequencer keeps them, seq.c s_pp) */
    if (p == TP_KNOTE && is_drum(tgt))
        return 0;                                    /* (a kit's first MIDI note: routing, read by no voice) */
    if (p < 0 || p >= NTP || p == TP_ENGINE || p == TP_CHAN || p == TP_BRAIN || p == TP_LTYPE ||
        p == TP_FTYPE || p == TP_CTYPE || p == TP_I2EF ||
        (tp_is_dkey(p) && ((p - TP_DRUM0) % DP_N == DP_MODEL || (p - TP_DRUM0) % DP_N == DP_FTYPE)))
        return 0;
    if (p == TP_BEND)                                /* read only by the Play page's words (tp_page_param's Play
                                                     * row; 61's S21) */
        return 0;
    if (p == TP_ME(0, ME_TGT) || p == TP_ME(1, ME_TGT))   /* a mod envelope's target: a choice, a ramp walks it (S10) */
        return 0;
    if (p >= TP_ME0 && p < TP_DFE0 && (tgt >= NTRK || is_drum(tgt) || is_midi(tgt)))   /* the mod envelopes run on a synth voice: a kit,
                                                      * a MIDI track and an effect track have none (S10) */
        return 0;
    if (p == TP_O2FINE)                              /* knit's, which this tree has not: nothing reads it */
        return 0;
    if (is_drum(tgt) && (p == TP_SEND1 || p == TP_SEND2 || (p >= TP_LTYPE && p <= TP_LX2)))
        return 0;                                    /* a kit: its sends are its keys' (61's K9), and its voices are
                                                     * drumline.c's, which name none of the voice LFO's bytes (synth.c
                                                     * reads them for its own voices; the kits read the shared LFO's,
                                                     * 61's B1) */
    if (is_drum(tgt) && (p == TP_PORTA || p == TP_VOLUME || (p >= TP_FA && p <= TP_FR) || p == TP_HPF))
        return 0;                                    /* a kit: the synth voice's glide, volume, filter envelope and low
                                                     * cut (synth.c's voices: P(s, v->trk, TP_PORTA), pf(.. TP_VOLUME),
                                                     * P(s, trk, TP_HPF)), no kit page's and no drumline.c byte */
    if (is_drum(tgt) && p >= TP_A && p <= TP_R)     /* a kit's own envelope (lag, attack, random, length): played as
                                                     * saved, on no page since its Filter env page became the key's
                                                     * (upstream LOOM 3e210782) */
        return 0;
    if (!is_drum(tgt) && tp_dkey(p) >= 0)
        return 0;                                    /* a kit key's, on a track that is no kit: drumline.c's, no synth
                                                     * voice's */
    if (is_midi(tgt) && midi_knob(p) < 0)            /* a MIDI track: no sound (synth.c:2069-2076 skips it), its notes
                                                     * out from the project's bytes (seq.c:495-497): its eight CC
                                                     * knobs alone */
        return 0;
    if ((pg = mod_slot_pg(tgt, p, &j)) != -1)        /* a slot's knob, as its page names it */
        return pg >= 0;
    if (tgt == AUX_FX1 || tgt == AUX_FX2)            /* an FX track's own: what its page 2 edits (low cut, high cut,
                                                      * FX I's feed; a delay's width is its slot's, above) */
        return fx_p2_knob(tgt, p) >= 0;
    in = tp_info_par(p, proj.trk[tgt].par);
    if ((p >= TP_PLAYER && p <= TP_P4) || (p >= TP_AP1 && p <= TP_AP4) || p == TP_RUP)
        return in && in->name && in->name[0] && in->name[0] != '-';   /* (the player's: named values too, step by step
                                                      * as a lock; seq.c s_pp reads them: they were the project's bytes
                                                      * alone before LOOM 60b44919) */
    return in && in->name && in->name[0] && in->name[0] != '-' && in->kind != PK_NAMES;
}
/* a target's knob: its name and the value v as its page shows them */
static void mod_knob_v(knob_t *k, int tgt, int p, int v)
{
    if (tgt != MODT_MST) {
        int j, pg = mod_slot_pg(tgt, p, &j);
        if (pg >= 0) {                               /* a slot's: as its page says it */
            uint8_t keep = proj.trk_sel;
            proj.trk_sel = (uint8_t)tgt;
            slot_knob_v(k, pg, j, v);
            proj.trk_sel = keep;
        } else if (tgt == AUX_FX1 || tgt == AUX_FX2) {   /* an FX track's page 2 (draw's P_PLAY) */
            const int j2 = fx_p2_knob(tgt, p);
            if (j2 >= 0)
                kn(k, FX_P2_NAME[j2], v, 127);
        } else
            ktp_val(k, tgt, p, v);
        return;
    }
    for (int j = 0; j < NSL; j++)
        if (MS_SLOT[j] == p && j != SL_EF && j != SL_MODE) {   /* Master FX's knobs: as its page says them */
            slot_knob_v(k, P_MASTER2, j, v);
            if (k->name)
                return;
        }
    if (mfilt_k(p) >= 0)
        mfilt_knob(k, p, v);
    else if (p == MS_PUMP) {
        char t[12];
        pump_text(v, t);
        kv(k, MS_NAME[p], t, v, 127);
    } else
        kn(k, MS_NAME[p % NMS], v, master_max(p));
}
/* its name: "T2 cutoff", "T1 hat decay", "FX I time", "master mix" (the knob's name: drum LP / HP, mix LP / HP
 * name the filter's side now; the lane's is the knob's: "master melodic") */
static void mod_tgt_name(int tgt, int p, char *t)
{
    knob_t k;
    char *e;
    memset(&k, 0, sizeof k);
    mod_knob_v(&k, tgt, p, tgt == MODT_MST && mfilt_k(p) >= 0 ? MS_FILT_OFF : mod_val(tgt, p));
    e = bpe_cat(s_cat(t, tgt == MODT_MST ? "master" : TRACK_NAME[tgt % NALLTRK]), S_LIT);
    if (tgt < NTRK && tp_dkey(p) >= 0)   /* a kit key's: which */
        e = bpe_cat(s_cat(e, DL_SOUND_NAME[tp_dkey(p)]), S_LIT);
    s_cat(e, k.name ? k.name : "?");
}
/* the pages a lane's target is picked from (the SEL list's ADD LANE): a track's sound pages (EDIT's, ENV's, Insert 1
 * and 2, Sends, LFO's), an FX track's two, the master's four; each with a knob a lane can take */
static int mod_page_param(int tgt, int pg, int k)
{
    uint8_t keep = proj.trk_sel;
    int p;
    if (tgt == MODT_MST)
        return pg == P_MASTER2 ? MS_SLOT[k == 3 ? SL_MIX : SL_K1 + k] : mst_m(pg, k);
    proj.trk_sel = (uint8_t)tgt;                     /* (the pages' knobs are the track picked's) */
    p = tp_page_param(pg, k, tgt);
    proj.trk_sel = keep;
    return p;
}
/* knob k of the page shown: its target (*tgt a track, MODT_MST the master) and parameter, -1 none (a list, a lock or
 * step editor, a page of no sound) */
static int knob_target(int k, int *tgt)
{
    int pg = ui.page, trk = sel_trk();
    if (lst.open || ui.in.edpg || ui.in.held || ui.in.ed == ED_TRICK || rec_settings() || k < 0 || k > 3)
        return -1;
    if (pg == P_MASTER || pg == P_MASTER2 || pg == P_MFILT || pg == P_MASTER3 || (pg == P_THROWS && k > 0)) {
        *tgt = MODT_MST;
        return mod_page_param(MODT_MST, pg, k);
    }
    if (pg == P_FX1 || pg == P_FX2)
        trk = pg == P_FX1 ? AUX_FX1 : AUX_FX2;
    *tgt = trk;
    return tp_page_param(pg, k, trk);
}
/* the MOD VIEW of a knob a MOD lane holds (mv_value): the value playing (its words, its bar), the knob's own a
 * tick on the bar */
static void kmod(knob_t *k, int tgt, int p)
{
    knob_t m;
    const int v = mv_value(tgt, p), own = k->num;
    if (v < 0 || k->max <= 0 || !k->name)
        return;
    memset(&m, 0, sizeof m);
    mod_knob_v(&m, tgt, p, v);                       /* (ours: a track's too, so a slot's knob and an FX track's page 2
                                                      * read as their pages say them, S28's mod_knob_v) */
    if (!m.name)
        return;
    memcpy(k->val, m.val, sizeof k->val);
    k->num = m.num;
    k->live = -1;
    k->mod = 1 + clampi(own, 0, k->max);
}
/* a track's values (or the master's: trk MODT_MST, NMS of them) with MOD VIEW's: the values the MOD lanes play on it
 * (the pictures': a filter's curve, a slot's picture at the value it sounds at) */
static const uint8_t *mod_shown(int trk, const uint8_t *par, uint8_t *buf, int n)
{
    int any = 0;
    if (!drawn.mod_own || !mod_view())
        return par;
    for (int i = 0; i < drawn.mod_n; i++) {
        const int tg = drawn.mod_tgt[i] >> 9, p = drawn.mod_tgt[i] & 511;
        const int v = i < NMODL ? mv_snap[i] : LOCK_NONE;
        if (!(drawn.mod_own >> i & 1u) || tg != trk || p >= n || v == LOCK_NONE)
            continue;
        if (!any)
            memcpy(buf, par, (size_t)n);
        any = 1;
        buf[p] = (uint8_t)v;
    }
    return any ? buf : par;
}
static int mod_pages(int tgt, uint8_t *out)
{
    static const uint8_t BT[5] = {B_EDIT, B_ENV, B_FX, B_LFO, B_ARP}, MP[4] = {P_MASTER, P_MASTER2, P_MFILT, P_MASTER3};
    uint8_t keep = proj.trk_sel, all[24];
    int n = 0, m = 0;
    if (tgt == MODT_MST)
        for (int i = 0; i < 4; i++)
            all[n++] = MP[i];
    else if (tgt == AUX_FX1 || tgt == AUX_FX2) {
        all[n++] = P_ENGINE;
        all[n++] = P_PLAY;
    } else {
        proj.trk_sel = (uint8_t)tgt;
        for (uint32_t b = 0; b < 5; b++)
            for (uint32_t g = 0; g < NPAGE_BTN; g++)
                if (PAGE_BTN[g].btn == BT[b] && PAGE_BTN[g].first != P_MOD)
                    for (int i = 0; i < group_n((int)g) && n < 24; i++) {
                        int pg = grp_page((int)g, i);
                        if (pg != P_FX1 && pg != P_FX2 && pg != P_THROWS)
                            all[n++] = (uint8_t)pg;
                    }
        proj.trk_sel = keep;
    }
    for (int i = 0; i < n; i++) {
        int any = 0;
        for (int k = 0; k < 4; k++)
            any |= mod_target_ok(tgt, mod_page_param(tgt, all[i], k));
        if (any)
            out[m++] = all[i];
    }
    return m;
}
static int mod_tgt_at(int i)                         /* a target's place in TRACK's choices: T1-T8, FX I, FX II, the
                                                      * master */
{
    i %= NTRK + 3;
    return i < NTRK ? i : i == NTRK ? AUX_FX1 : i == NTRK + 1 ? AUX_FX2 : MODT_MST;
}
static int mod_tgt_place(int tgt) { return tgt == MODT_MST ? NTRK + 2 : tgt == AUX_FX1 ? NTRK : tgt == AUX_FX2 ? NTRK + 1 : tgt; }
static int mod_pick_tgt(void) { return mod_tgt_at(ui.mpick_t); }   /* ADD LANE's track */
/* target (tgt, p)'s page (its place among mod_pages, *pg the page) and knob (0..3), -1 none of them shows it */
static int mod_locate(int tgt, int p, int *pi, int *pg)
{
    uint8_t pl[24];
    const int n = mod_pages(tgt, pl);
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 4; k++)
            if (mod_page_param(tgt, pl[i], k) == p) {
                *pi = i;
                *pg = pl[i];
                return k;
            }
    return -1;
}
/* ADD LANE's target as picked: its parameter, -1 none (*pg: its page) */
static int mod_pick_param(int *pg)
{
    uint8_t pl[24];
    int tgt = mod_pick_tgt(), n = mod_pages(tgt, pl), p;
    *pg = n ? pl[ui.mpick_p % n] : -1;
    if (!n)
        return -1;
    p = mod_page_param(tgt, *pg, ui.mpick_k & 3);
    return mod_target_ok(tgt, p) ? p : -1;
}
/* a length in steps, from quarter steps: "1/2", "1", "1 1/2", "8"; 0: the pattern's note length, "1/2 auto" */
static void quarters_text(int q, char *t)
{
    static const char *const Q[4] = {"", "1/4", "1/2", "3/4"};
    char *e = t;
    *t = 0;
    if (q >= 4) {
        e = num_s((uint32_t)q / 4u, t);
        if (q & 3)
            e = bpe_cat(e, S_LIT);
    }
    if (q & 3 || !q)
        s_cat(e, q ? Q[q & 3] : "0");
}
static void step_len_text(int len, char *t, int nlen)
{
    if (len) {
        quarters_text(step_len_q(len), t);
        return;
    }
    if (nlen == 25 || nlen == 50 || nlen == 75 || nlen == 100)
        quarters_text(nlen / 25, t);
    else
        bpe_cat(num_s((uint32_t)nlen, t), S_LIT_12);
    bpe_cat(t + s_len(t), S_AUTO);
}
static void cond_text(int c, char *t)
{
    if (!c)
        bpe_cat(t, S_ALWAYS);
    else if (c < COND_AB)
        bpe_cat(num_s((uint32_t)c, t), S_LIT_12);
    else if (c == COND_NFILL)
        bpe_cat(t, S_NOT_FILL);
    else if (c >= COND_FILL) {
        t = bpe_cat(t, c < COND_LAST ? S_FILL : S_LAST);
        if ((c - COND_FILL) & 3)
            bpe_cat(num_s(100u - 25u * (uint32_t)((c - COND_FILL) & 3), bpe_cat(t, S_LIT)), S_LIT_12);
    } else {
        int a, b;
        cond_ab(c - COND_AB, &a, &b);
        num_s((uint32_t)b, bpe_cat(num_s((uint32_t)a, t), S_LIT_3));
    }
}
static const char *comp_val_text(int comp, int v, char *t)
{
    switch (comp) {
    case SC_VELOCITY: return VEL_VAL[clampi(v, 0, 9)];
    case SC_RAMP_UP: case SC_RAMP_DOWN: case SC_RANDOM: return bpe_str(RAMP_VAL_OFF[clampi(v, 0, 9)], t);
    case SC_PORTAMENTO: return PORTA_VAL[clampi(v, 0, 9)];
    case SC_BEND: return bpe_str(BEND_VAL_OFF[clampi(v, 0, 9)], t);
    case SC_TONALITY: return bpe_str(TON_VAL_OFF[clampi(v, 0, 9)], t);
    case SC_JUMP:                                    /* "to 13", "to 49": a beat (0..3, then 10..69), or a move */
        if (v >= 4 && v <= 9)
            return bpe_str(JUMP_MOVE_OFF[v - 4], t);
        num_s((uint32_t)(v < 4 ? v * 4 : (clampi(v, 10, JUMP_LAST) - 6) * 4) + 1u, bpe_cat(t, S_TO));
        return t;
    case SC_SKIP_LOCK: case SC_SKIP_COMP: case SC_SKIP: {   /* "on 4", "not 4", "1st/4" of the cycle */
        int n = (int)SK_N((uint32_t)v), m = (int)SK_MODE((uint32_t)v);
        char *e;
        if (n >= SC_RANDOM_VAL)
            return "random";
        e = bpe_cat(t, m == 0 ? S_ON_2 : m == 1 ? S_NOT : S_1ST_OF);
        num_s((uint32_t)n + 1u, e);
        return t;
    }
    default:
        if (v >= SC_RANDOM_VAL)
            return "random";
        num_s((uint32_t)v + 1u, t);
        return t;
    }
}
/* ---- a kit's hits: each sound on a step its own chance and tricks (pattern.h LANE_HIT0 lanes into pats.hit) ---- */
static void hit_of_step(const step_t *st, hit_t *h)
{
    h->cond = st->cond;
    h->comp = st->comp;
    h->cval = st->cval;
    h->comp2 = st->comp2;
    h->cval2 = st->cval2;
}
/* sound snd (0..)'s settings on step s of pattern pt, as it plays: its own, or the step's */
static void hit_get(int trk, int pt, int s, int snd, hit_t *h)
{
    const hit_t *o = step_hit(&pats, trk, pt, s, snd);
    if (o)
        *h = *o;
    else
        hit_of_step(pst(&pats.pat[trk][pt], s), h);
}
/* a held step's chance and tricks are the sound shown's, on a kit step it is on; else the step's own (a synth's, an
 * empty kit step's: its jump) */
static int hit_edits(int trk, int s) { return is_drum(trk) && kit_has(pst(tpat(trk), s), ui.in.dsound % NDRUM + 1); }
static void hit_view(int trk, int s, hit_t *h)   /* what the knobs show for step s */
{
    if (hit_edits(trk, s))
        hit_get(trk, cur_pat(trk), s, ui.in.dsound % NDRUM, h);
    else
        hit_of_step(pst(tpat(trk), s), h);
}
/* what step s's cell marks: a chance on any of its sounds; the tricks of the sound shown, or of the first with any */
static void hit_marks(int trk, int pt, int s, const step_t *st, hit_t *h)
{
    uint32_t m = is_drum(trk) ? kit_mask(st) : 0u;
    int cond = 0, shown = ui.in.dsound % NDRUM;
    hit_t o;
    hit_of_step(st, h);
    if (!m)
        return;
    h->comp = h->comp2 = 0;
    if (m >> shown & 1u) {
        hit_get(trk, pt, s, shown, &o);
        h->comp = o.comp, h->cval = o.cval, h->comp2 = o.comp2, h->cval2 = o.cval2;
    }
    for (; m; m &= m - 1u) {
        hit_get(trk, pt, s, __builtin_ctz(m), &o);
        if (!cond)
            cond = o.cond;
        if (!h->comp && !h->comp2)
            h->comp = o.comp, h->cval = o.cval, h->comp2 = o.comp2, h->cval2 = o.cval2;
    }
    h->cond = (uint8_t)cond;          /* the first sound's with one (its mark) */
}
static int hit_same(const hit_t *a, const hit_t *b)
{
    return a->cond == b->cond && a->comp == b->comp && a->cval == b->cval && a->comp2 == b->comp2 && a->cval2 == b->cval2;
}
/* (local fork) the hit entries a lane image points at: img's n bytes (a count, then the lanes; cut short at a run's
 * end, the rest zeros) */
static uint64_t hits_img(const uint8_t *img, uint32_t n)
{
    uint64_t used = 0;
    if (!n || img[0] > UNDO_LANES)
        return 0;
    for (uint32_t k = 0, at = 1; k < img[0] && at < n; k++, at += sizeof(lane_t)) {
        lane_t l;
        memset(&l, 0, sizeof l);
        memcpy(&l, img + at, n - at < sizeof l ? n - at : sizeof l);
        if (lane_is_hit(l.param))
            for (int i = 0; i < PAGE_STEPS; i++)
                if (l.val[i] < NHIT)
                    used |= 1ull << l.val[i];
    }
    return used;
}
/* (local fork) the hit entries stage i's lanes point at: its copy's, or its lane run's both sides */
static uint64_t undo_hits(int i)
{
    uint32_t n, b = 0;
    int st;
    uh_key_t k;
    const uint8_t *p = uh_body(i, &n, &st, &k);
    uint64_t used = 0;
    if (!p || k.kind != U_PAT || !k.n)
        return 0;
    if (st != UH_PATCH)
        return n >= UNDO_PAT + UNDO_IMG ? hits_img(p + UNDO_PAT, UNDO_IMG) : 0;
    while (b + UH_RUN <= n) {
        uint32_t off = p[b] | p[b + 1] << 8, len = p[b + 2] | p[b + 3] << 8;
        if (off < UNDO_PAT) {
            b += UH_RUN + len;
            continue;
        }
        used |= hits_img(p + b + UH_RUN, len) | hits_img(p + b + UH_RUN + len, len);   /* (after, before) */
        b += UH_RUN + 2 * len;
    }
    return used;
}
/* (ours) the trick chances (TC_OF: pats.tcond entries) the steps in stage i's image name: an undo brings those steps back,
 * so the entry they point at must not be taken by another chance (ui.c tc_index). bits 1..NTCOND; a run of a patch holds
 * the bytes the stage restores, whole or from the middle of a step: each byte's place in its step says whether it is a
 * comp or a comp2 */
static uint32_t tcond_img(const uint8_t *img, uint32_t off, uint32_t n)
{
    uint32_t used = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t o = off + i;
        if (o >= TPAT_SET && o < UNDO_PAT) {
            const uint32_t f = (o - TPAT_SET) % (uint32_t)sizeof(step_t);
            if (f == offsetof(step_t, comp) || f == offsetof(step_t, comp2))
                used |= 1u << TC_OF(img[i]);
        }
    }
    return used;
}
static uint32_t undo_tconds(int i)
{
    uint32_t n, b = 0, used = 0;
    int st;
    uh_key_t k;
    const uint8_t *p = uh_body(i, &n, &st, &k);
    if (!p || k.kind != U_PAT || !k.n)
        return 0;
    if (st != UH_PATCH)
        return tcond_img(p, 0, n < UNDO_PAT ? n : UNDO_PAT);
    while (b + UH_RUN <= n) {
        uint32_t off = p[b] | p[b + 1] << 8, len = p[b + 2] | p[b + 3] << 8;
        if (off < UNDO_PAT) {
            used |= tcond_img(p + b + UH_RUN, off, len);
            b += UH_RUN + len;
        } else
            b += UH_RUN + 2 * len;
    }
    return used;
}
/* the hit entries a lane or the undo history still names (hits_gc's set, read only: the paste's preflight asks it
 * before a command opens a stage; lanes and hit records are the main loop's alone) */
static uint64_t hits_used(void)
{
    uint64_t used = 0;
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && lane_is_hit(pats.lane[k].param))
            for (int i = 0; i < PAGE_STEPS; i++)
                if (pats.lane[k].val[i] < NHIT)
                    used |= 1ull << pats.lane[k].val[i];
    for (int i = 0; i < uh_count(); i++)        /* (local fork) every stage, to undo and to redo */
        used |= undo_hits(i);
    return used;
}
/* the entries no lane points at (the undo history's lanes count: undoing brings them back) are free again */
static void hits_gc(void)
{
    uint64_t used = hits_used();
    for (int k = 0; k < NHIT; k++)
        if (!(used >> k & 1u))
            memset(&pats.hit[k], 0, sizeof pats.hit[k]);
}
/* the settings a paste needs can take this many entries: the unreferenced ones (plain already, or reclaimable by
 * hits_gc), less any an entry already holds (hit_intern reuses it). The history's pinned ones and live lanes stay. */
static int hits_room(const hit_t *need, int n)
{
    const uint64_t used = hits_used();
    int room = 0;
    for (int k = 0; k < NHIT; k++) {
        int same = 0;
        if (used >> k & 1u)
            continue;
        for (int i = 0; i < n && !same; i++)
            same = hit_same(&pats.hit[k], &need[i]);
        room += !same;
    }
    return room;
}
/* the entry of these settings (an entry once pointed at never changes: the interrupt may be reading it), -1 none left */
static int hit_intern(const hit_t *h)
{
    int k, f = -1;
    for (k = 0; k < NHIT; k++) {
        if (hit_same(&pats.hit[k], h))
            return k;
        if (f < 0 && hit_plain(&pats.hit[k]))
            f = k;
    }
    while (f < 0) {
        hits_gc();
        for (k = 0; k < NHIT && f < 0; k++)
            if (hit_plain(&pats.hit[k]))
                f = k;
        if (f < 0 && !uh_drop_for_room())        /* (local fork) the history holds them all: its oldest give way, */
            break;                               /* never the newest UNDO_FLOOR */
    }
    if (f >= 0)
        pats.hit[f] = *h;
    return f;
}
static void lane_drop_empty(int ln)              /* a lane with no step left on it goes (the lanes are few) */
{
    for (int i = 0; i < PAGE_STEPS; i++)
        if (pats.lane[ln].val[i] != LOCK_NONE)
            return;
    lclear(ln);
}
enum { HIT_OK, HIT_NO_LANE, HIT_NO_ROOM };
/* sound snd (0..) on step s of pattern pt gets these settings (plain: none of its own). The step's own settings,
 * while it still has any, go to each of its sounds first (as their own), so the others keep playing as they did */
static int hit_put(int trk, int pt, int s, int snd, const hit_t *h)
{
    step_t *st = pstw(&pats.pat[trk][pt], s);
    hit_t sh;
    int ln, k;
    hit_of_step(st, &sh);
    if (!hit_plain(&sh)) {
        uint32_t m = kit_mask(st);
        if ((k = hit_intern(&sh)) < 0)
            return HIT_NO_ROOM;
        for (; m; m &= m - 1u)
            if (!step_hit(&pats, trk, pt, s, __builtin_ctz(m))) {
                if ((ln = lalloc(trk, pt, (int)(LANE_HIT0 + (unsigned)__builtin_ctz(m)), s)) < 0)
                    return HIT_NO_LANE;
                pats.lane[ln].val[LV(s)] = (uint8_t)k;
            }
        st->comp = st->comp2 = SC_NONE;           /* (every sound has it now: the step's own goes) */
        st->cval = st->cval2 = 0;
        st->cond = 0;
    }
    ln = lfind(trk, pt, (int)(LANE_HIT0 + (unsigned)snd), s);
    if (hit_plain(h)) {
        if (ln >= 0) {
            pats.lane[ln].val[LV(s)] = LOCK_NONE;
            lane_drop_empty(ln);
        }
        return HIT_OK;
    }
    if ((k = hit_intern(h)) < 0)
        return HIT_NO_ROOM;
    if (ln < 0 && (ln = lalloc(trk, pt, (int)(LANE_HIT0 + (unsigned)snd), s)) < 0)
        return HIT_NO_LANE;
    pats.lane[ln].val[LV(s)] = (uint8_t)k;
    return HIT_OK;
}
static void hit_sound_off(int trk, int pt, int s, int snd)   /* a sound taken off a step: its settings and pitch there go */
{
    for (int i = 0; i < 2; i++) {
        int ln = lfind(trk, pt, (int)((i ? LANE_TUNE0 : LANE_HIT0) + (unsigned)snd), s);
        if (ln >= 0) {
            pats.lane[ln].val[LV(s)] = LOCK_NONE;
            lane_drop_empty(ln);
        }
    }
}

static void step_knobs(knob_t *k)
{
    const tpat_t *tp = tpat(sel_trk());
    const step_t *st = pst(tp, step_shown(ui.in.held_first));
    char t[16];
    if (is_drum(sel_trk())) {                         /* a kit: the velocity of the sound shown (its own, or the step's) */
        int own = kit_has(st, ui.in.dsound % NDRUM + 1) ? step_vel(pats.lane, sel_trk(), cur_pat(sel_trk()),
                                                              step_shown(ui.in.held_first), ui.in.dsound % NDRUM) : 0;
        kn(&k[0], "VELOCITY", own ? own : st->vel, 127);
    } else
        kn(&k[0], "VELOCITY", st->vel, 127);
    if (ui.in.held_pg) {                              /* its second page */
        char *e = t;
        t[0] = 0;
        if (st->nudge > 0)
            e = bpe_cat(e, S_LIT_5);
        num_i(st->nudge, e);
        kv(&k[0], "NUDGE", t, st->nudge + 12, 24);
        k[0].ctr = 1;
        return;
    }
    t[0] = 0;
    step_len_text(st->len, t, tp->nlen);
    kv(&k[1], "LENGTH", t, st->len, step_len_code(tp_len(tp) * 4));
    t[0] = 0;
    {
        hit_t h;
        hit_view(sel_trk(), step_shown(ui.in.held_first), &h);   /* (a kit: the sound shown's) */
        cond_text(h.cond, t);
        kv(&k[2], "CHANCE", t, h.cond, COND_END - 1);
        k[2].lst = 1;
    }
    if (is_drum(sel_trk())) {                         /* the sound shown's pitch (its own, or the step's): semitones */
        int sh = step_shown(ui.in.held_first), own = kit_has(st, ui.in.dsound % NDRUM + 1) ?
            step_tune_own(pats.lane, sel_trk(), cur_pat(sel_trk()), sh, ui.in.dsound % NDRUM) : LOCK_NONE;
        int semi = own != LOCK_NONE ? own - TUNE_0 : step_tune(pats.lane, sel_trk(), cur_pat(sel_trk()), sh);
        char *e = t;
        if (semi > 0)
            e = bpe_cat(e, S_LIT_5);
        bpe_cat(num_i(semi, e), S_ST);
        kv(&k[3], "PITCH", t, semi + TUNE_MAX, 2 * TUNE_MAX);
        k[3].ctr = 1;
    } else if (content_kind(sel_trk()) == CK_EFFECT) {   /* a throw's step: its effect (id + 1, as the SEL list and the
                                                          * copy's line read it), never the id as a pitch; "mel" the
                                                          * melodic octave's (words.tsv says "melodic") */
        int fx = st->note[0] - 1;
        if (!st->note[0])
            bpe_cat(t, S_LIT_10);
        else if (PX_VALID(fx))
            s_cat(s_cat(t, PUNCH_NAME[fx & 15]), fx >= PX_MEL ? " mel" : "");
        else
            bpe_cat(t, S_FX);
        kv(&k[3], "EFFECT", t, st->note[0], 127);
    } else {                                          /* the step's (first) note */
        int n = 0;
        for (int i = 0; i < SN && !n; i++)
            n = st->note[i];
        if (n && pl_type(sel_trk()) == PL_RAND)
            bpe_cat(t, S_ON);                           /* (a random slot: its pitch is drawn) */
        else if (n)
            note_name(n, t);
        else
            bpe_cat(t, S_LIT_10);
        kv(&k[3], "PITCH", t, n, 127);
    }
}
/* ARP on selected steps: the strip shows the first step's tricks and their values. */
static void comp_knobs(knob_t *k)
{
    hit_t h;                                          /* (a kit: the sound shown's) */
    char t[16];
    hit_view(sel_trk(), step_shown(ed_ref()), &h);
    for (int i = 0; i < 2; i++) {
        const uint8_t c = (uint8_t)SC_OF(i ? h.comp2 : h.comp), v = i ? h.cval2 : h.cval,
                      tc = (uint8_t)TC_OF(i ? h.comp2 : h.comp);
        kv(&k[i * 2], i ? "TRICK 2" : "TRICK 1", c ? bpe_str(COMP_NAME_OFF[c % NSC], t) : "-", c, NSC - 1);
        k[i * 2].lst = 1;
        if (ui.in.chance) {                      /* its chance (#75): as a step's */
            static char ct[2][16];
            const int cv = tc ? pats.tcond[tc - 1] : 0;
            ct[i][0] = 0;
            cond_text(cv, ct[i]);
            if (c) {
                kv(&k[i * 2 + 1], "CHANCE", ct[i], cv, COND_END - 1);
                k[i * 2 + 1].lst = 1;
            } else
                kv0(&k[i * 2 + 1], "CHANCE", "-");
        } else if (c) {
            const int vn = sc_is_skip(c) ? (int)SK_MODE(v) * 10 + (int)SK_N(v) : v;
            const int vm = sc_is_skip(c) ? 29 : c == SC_JUMP ? JUMP_LAST : 9;
            kv(&k[i * 2 + 1], "VALUE", comp_val_text(c, v, t), vn, vm);
            k[i * 2 + 1].lst = 1;                /* (a named value of the trick's: a choice) */
        } else
            kv0(&k[i * 2 + 1], "VALUE", "-");
    }
}
/* the lock editor: a step held + EDIT / ENV / FX / LFO: that page's four, with the lock's value ("-": none) */
static void lock_knobs(knob_t *k)
{
    int trk = sel_trk(), pg = ui.in.edpg - 1, step = step_shown(ed_ref());   /* (lock pages are the track's own) */
    for (int i = 0; i < 4; i++) {
        int p = tp_page_param(pg, i, trk), ln;
        const int gate = (pg == P_INSERT2 && i < 2 && slot_ef(pg) == EF_GATE) ||
                         (pg == P_CHARACTER && i < 3 && slot_ef(pg) > EF_SAMPLER);   /* (the gate's pattern and rate,
                                                  * and Insert 1's knobs while it holds an effect past the character's
                                                  * seven: named as the slot page names them -- Insert 2's bytes are
                                                  * plain numbers to synth.c's INS_P, Insert 1's first two the
                                                  * character's amount and tone) */
        if (p < 0)
            continue;
        if (pl_lock_page()) {                        /* (Players: the knobs as the step's player names them) */
            uint8_t pp[NTP];
            memcpy(pp, proj.trk[trk].par, NTP);
            pp[TP_PLAYER] = (uint8_t)pl_type(trk);
            ln = lfind(trk, cur_pat(trk), p, step);
            kpar_val(&k[i], pp, p, ln < 0 || pats.lane[ln].val[LV(step)] == LOCK_NONE ? pp[p] : pats.lane[ln].val[LV(step)]);
            if (k[i].name && (ln < 0 || pats.lane[ln].val[LV(step)] == LOCK_NONE))
                kv0(&k[i], k[i].name, "-");       /* (no lock: the lane is empty) */
            continue;
        }
        ktp(&k[i], trk, p);
        if (gate)
            slot_knob_v(&k[i], pg, SL_K1 + i, proj.trk[trk].par[p]);
        if (!k[i].name)
            continue;
        ln = lfind(trk, cur_pat(trk), p, step);
        if (ln < 0 || pats.lane[ln].val[LV(step)] == LOCK_NONE) {
            kv0(&k[i], k[i].name, "-");          /* (no lock: the lane is empty) */
            continue;
        }
        if (p == TP_LX && lfo_aims(proj.trk[trk].par)) {   /* (the target: its module's lock too) */
            const int ld = lfind(trk, cur_pat(trk), TP_LDEST, step);
            if (ld >= 0 && pats.lane[ld].val[LV(step)] != LOCK_NONE) {
                uint8_t pp[NTP];
                memcpy(pp, proj.trk[trk].par, NTP);
                pp[TP_LDEST] = pats.lane[ld].val[LV(step)];
                kpar_val(&k[i], pp, p, pats.lane[ln].val[LV(step)]);
                continue;
            }
        }
        if (gate) {
            slot_knob_v(&k[i], pg, SL_K1 + i, pats.lane[ln].val[LV(step)]);
            continue;
        }
        ktp_val(&k[i], trk, p, pats.lane[ln].val[LV(step)]);
        if (s_eq(k[i].val, "-")) {               /* the stored mode makes the knob inert (tp_info_par's dashes) and this
                                                   * page's "-" is "no lock", so the lock's value is named from the
                                                   * knob's plain list (tp_info: the names the mode it plays gives it)
                                                   * behind `*`, a mark no value starts with (the faces are ASCII
                                                   * 32..126, so no `·`, and a `.` would read as a decimal point on
                                                   * duty's "75%"), drawn in K_REC as a lock is. The byte acts again
                                                   * under its mode, which is why it is shown and not dropped */
            char t[24];
            const tp_info_t *pn = tp_info(p, proj.trk[trk].par[TP_ENGINE]);
            int v = pats.lane[ln].val[LV(step)];
            char *e = bpe_cat(t, S_LIT_13);
            if (pn->kind == PK_NAMES && pn->names && v >= pn->lo && v <= pn->hi)
                s_cat(e, pn->names[v - pn->lo]);
            else
                num_i(v, e);
            kv0(&k[i], k[i].name, t);
        }
    }
}
/* an FX track's effect: the project's own two bytes (TP_ENGINE the catalog's id, TP_FXMODE the reverb's mode), read
 * as the slot page reads it -- they are the send's only identity, and fx.h's pick is the kernels', made inside the slot
 * (efx.c efx_slot_set, the runner). How the screen names it: "drive", or "reverb PSX hall" */
static int fx_ef_of(int trk) { return slot_ef(fx_pg(trk)); }
static const char *fx_label(int trk)
{
    static char t[24];
    const int ef = fx_ef_of(trk);
    if (ef != EF_REVERB)
        return EFX[ef].name;
    s_cat(bpe_cat(s_cat(t, EFX[EF_REVERB].name), S_LIT), RV_NAME[efx_mode_run(proj.trk[trk].par[TP_FXMODE])]);
    return t;
}
/* an effect's four knobs, 00..99; the delay's time as a note ("1/8D", or what the line plays: "1/4 as 1/8") and its
 * fine in % */
static char *dl_name(char *o, int d, int h)
{
    o = num_s((uint32_t)DIV_NOTE[d] << h, bpe_cat(o, S_1));
    if (DIV_MARK[d])
        *o++ = DIV_MARK[d], *o = 0;
    return o;
}
/* a catalog knob's value as a slot page prints it: efx.h's EK_* kinds -- a plain number 00..99, a percentage, the
 * bipolar about 64, an LFO's rate as the synth's LFO speed prints (PK_HZ_SYNC: a division, or Hz), one of a list by its
 * name (efx_list_name). The character's own rows print as the tree's character always has (a low-pass's Hz, the ring's
 * ratio: tp_text_par, with the type its par carries). A division (the delay's time, the gate's rate) never comes here:
 * slot_knob_v names its note itself (dl_name) */
static void slot_text(int ef, int k, int v, char *num, char *unit)
{
    unit[0] = 0;
    if (ef <= EF_SAMPLER) {                            /* (the character's seven, off among them) */
        uint8_t cp[NTP] = {0};                         /* (whole: tp_info_par reads the player and the LFO type too) */
        cp[TP_CTYPE] = (uint8_t)ef;
        tp_text_par(k == 0 ? TP_CAMT : TP_CTONE, v, cp, num, unit);
        return;
    }
    switch (ef >= 0 && ef < NEF && k >= 0 && k < 3 ? EFX[ef].kind[k] : EK_NN) {
    case EK_PCT:
        num_i((v * 100 + 63) / 127, num);
        bpe_cat(unit, S_LIT_12);
        break;
    case EK_BIP:
        if (v - 64 > 0)
            num_i(v - 64, bpe_cat(num, S_LIT_5));
        else
            num_i(v - 64, num);
        break;
    case EK_SYNC:                                      /* (the LFO's speed's own text: tp_text's PK_HZ_SYNC) */
        tp_text(TP_LSPEED, v, EG_HYBRID, num, unit);
        break;
    case EK_LIST:
        s_cat(num, efx_list_name(ef, k, v));
        break;
    default: {                                         /* (00..99, as the effect pages have printed them) */
        int d = (v * 100 + 64) / 128;
        char *e = num_i(d / 10, num);
        num_i(d % 10, e);
        break;
    }
    }
}
/* a slot page's four knobs: the effect's three as the catalog names them (the plate's second is "motion", the SPU
 * modes' and lush's "decay": efx.h efx_knob_word), the fourth its mix -- a send's the return, which is the level it
 * comes back at -- and the delay's time as what the line plays ("1/4 as 1/8": too long for the run it holds). A knob a
 * lock holds shows the lock's value, as every other page's do. slot_knob_v: the page's j (SL_K1 .. SL_K3, SL_MIX, an
 * extra SL_X1 .. SL_X4, as its SEL row says it) at the value v; no name where the place has no such knob (MOD's
 * mod_knob_v asks it for Master FX's and a slot's targets, spec S11) */
static void slot_knob_v(knob_t *k, int pg, int j, int v)
{
    const int ef = slot_ef(pg), mode = slot_mode(pg), i = j - SL_K1;
    char t[24], num[16], unit[6], *e;
    const char *w;
    if (j == SL_MIX) {                                 /* the mix (a send's: its return, a level) */
        bpe_cat(num_i((v * 100 + 63) / 127, num), S_LIT_12);
        kv(k, pg == P_FX1 || pg == P_FX2 ? "return" : "mix", num, v, 127);
        return;
    }
    if (j >= SL_X1 && j <= SL_X4) {                    /* an extra: its word, its share (the reverb's type: its name) */
        w = efx_knob_word(ef, mode, 3 + j - SL_X1);
        if (!w || s_eq(w, "-"))
            return;
        if (j == SL_X1 && ef == EF_REVERB) {
            kv(k, w, RV_NAME[efx_mode_run(v)], efx_mode_run(v), NRV - 1);
            k->lst = 1;
            return;
        }
        if (efx_extra_name(ef, j - SL_X1, v)) {      /* (a named extra, the phaser's STYLE and SYNC: as the type) */
            const int x = j - SL_X1, top = efx_extra_top(ef, x);
            kv(k, w, efx_extra_name(ef, x, v), clampi(v, 0, top), top);
            k->lst = 1;
            return;
        }
        bpe_cat(num_i((v * 100 + 63) / 127, num), S_LIT_12);
        kv(k, short_name(w), num, v, 127);
        return;
    }
    if (j < SL_K1 || j > SL_K3)
        return;
    w = efx_knob_word(ef, mode, i);
    if (ef == EF_OFF && i < 2)                         /* (off: the place's own first two are still the character's --
                                                        * an amount and a tone set before a type is chosen) */
        w = i == 0 ? "amount" : "tone";
    if (!w || s_eq(w, "-"))
        return;                                        /* (no such knob: empty, as the catalog has it) */
    if (EFX[ef].kind[i] == EK_DIV) {                   /* a division (the delay's time, the gate's rate): a note -- and
                                                        * the delay's time what its line plays, which reads its X1 as
                                                        * its fine (the gate's X1 is its vary: no " as") */
        int d = fx_delay_div(v), h = ef == EF_DELAY ? fx_delay_halves(v, slot_get(pg, SL_X1), seq_tempo(&seq)) : 0;
        e = dl_name(t, d, 0);
        if (h)
            dl_name(bpe_cat(e, S_AS), d, h);
        kv(k, short_name(w), t, d, FX_DL_N - 1);
        k->lst = 1;                                    /* (the delay's divisions) */
        return;
    }
    if (ef == EF_DELAY && i == 1 && v >= 127) {        /* repeats at the top: held (fx_delay_fb 1; upstream's slot_knobs) */
        kv(k, short_name(w), "hold", 127, 127);
        return;
    }
    slot_text(ef, i, v, num, unit);
    e = s_cat(t, num);
    if (unit[0])
        s_cat(unit[0] != '%' ? bpe_cat(e, S_LIT) : e, unit);
    if (EFX[ef].kind[i] == EK_LIST) {                  /* (juno's modes, the gate's patterns: a choice) */
        const int top = ef == EF_JUNO && i == 0 ? 2 : ef == EF_GATE && i == 0 ? EFX_NGATE - 1 : 127;
        kv(k, short_name(w), t, clampi(v, 0, top), top);
        k->lst = 1;
        return;
    }
    kv(k, short_name(w), t, v, 127);
}
static void slot_knobs(knob_t *k, int pg)
{
    const int ef = slot_ef(pg), trk = slot_trk(pg);
    for (int i = 0; i < 4; i++) {
        int j = i == 3 ? SL_MIX : SL_K1 + i, id = slot_id(pg, ef, j), lv;
        slot_knob_v(&k[i], pg, j, slot_get(pg, j));
        lv = trk >= 0 && id >= 0 ? engine_live(trk, id) : -1;
        if (lv >= 0 && k[i].max > 0)                   /* (a lock's value: a dot; the delay's time a list's, none) */
            k[i].live = clampi(lv, 0, 127);
        if (id >= 0 && mv.of == trk && k[i].max > 0 && (id == mv.lp || id == mv.gp)) {   /* MOD VIEW: the track's LFO
                                                  * (or the shared one) on an insert's knob, a tick where it has it now
                                                  * (LOOM cb4b5740: the voice's controls reach every insert knob) */
            const int m = f_floor((id == mv.lp ? mv.loff : 0.0f) + (id == mv.gp ? mv.goff : 0.0f) + 0.5f);
            k[i].mod = 1 + clampi(m + (k[i].live >= 0 ? k[i].live : k[i].num), 0, k[i].max);
        }
    }
}
static void slot_knobs_pg(knob_t *k) { slot_knobs(k, ui.page); }   /* (a slot page's four: ui.c PAGES) */
static void aux_engine_knobs(knob_t *k, int trk)
{
    static const struct { const char *const *tab; uint8_t p, n, mask; } BK[4] = {
        {NOTE_NAME, TP_E2, 12, 0xFFu}, {BS_NAME, TP_E3, NBS, 0xFFu},
        {LINK_NAME, TP_E4, 9, 0xFFu},  {ONOFF, TP_BSNAP, 2, 1u},
    };
    const uint8_t *par = proj.trk[trk].par;
    if (trk == AUX_BRAIN) {
        for (int i = 0; i < 4; i++)
            kname(&k[i], BRAIN_KNOB[i], BK[i].tab, par[BK[i].p] & BK[i].mask, BK[i].n);
    } else if (trk == AUX_WEAVE) {
        kname(&k[0], "latch", ONOFF, par[TP_E1], 2);
    } else {
        slot_knobs(k, fx_pg(trk));                   /* (an effect track's Engine page: its slot's four) */
    }
}
/* playing, another pattern cued for the track: it comes at the bar */
static int pat_cued(int trk) { return playing() && seq.pcue[trk] < NPATT && seq.pcue[trk] != cur_pat(trk); }
/* a track's pattern on a knob; cued: "1>2" until the bar, under its own name */
static void k_pat(knob_t *k, int trk, const char *name, const char *cued)
{
    if (pat_cued(trk)) {
        char c[8], *ce = num_s((uint32_t)cur_pat(trk) + 1u, c);
        *ce++ = '>';
        num_s((uint32_t)seq.pcue[trk] + 1u, ce);
        kv(k, cued, c, seq.pcue[trk] + 1, NPATT);
    } else if (pat_none(trk))
        kv(k, name, "-", 0, NPATT);              /* (no pattern: the track stopped) */
    else
        kn(k, name, cur_pat(trk) + 1, NPATT);
    k->lst = 1;                                      /* (a pattern picked, not an amount) */
}
/* the MOD page's knobs: KNOB 1 the scene's MOD pattern ("-" none), 2 its length, 3 its scale, 4 the lane's value on
 * the step last tapped; a step held: KNOB 4 the lane's value there ("-" none) */
static void mod_knobs(knob_t *k)
{
    const int pt = mod_pat_now(), sm = pats.scene_mod[cur_scene()], l = mod_lane_now();
    const modpat_t *mp = &pats.mod[pt];
    if (ui.in.held) {
        if (l >= 0) {
            const lane_t *L = &pats.lane[l];
            const int tg = lane_mod_tgt(L), v = mval(l, step_shown(ui.in.held_first));
            mod_knob_v(&k[3], tg, L->param, v == LOCK_NONE ? mod_val(tg, L->param) : v);
            if (v == LOCK_NONE)
                kv0(&k[3], k[3].name, "-");
        }
        return;
    }
    {
        static char pn[6];
        pn[0] = 0;
        num_s((uint32_t)pt + 1u, bpe_cat(pn, S_P_2));
        kv(&k[0], "PATTERN", sm ? pn : "-", sm, NPATT);
        k[0].lst = 1;
    }
    if (!sm)                                         /* (none: KNOB 1 alone) */
        return;
    kn(&k[1], "PAT LEN", md_len(mp), MOD_STEPS);
    kname(&k[2], "SCALE", TS_NAME, mp->scale, NTS);
    if (l >= 0 && !(seq.rec && playing())) {         /* KNOB 4 sets the lane's value on the step last tapped ("-" none
                                                      * there; "STEP -": none tapped) */
        static char sn[10];
        const lane_t *L = &pats.lane[l];
        const int tg = lane_mod_tgt(L), st = mod_tap_step(l), v = st < 0 ? LOCK_NONE : mval(l, st);
        mod_knob_v(&k[3], tg, L->param, v == LOCK_NONE ? mod_val(tg, L->param) : v);
        sn[0] = 0;
        if (st < 0)
            bpe_cat(sn, S_STEP_3);
        else
            num_s((uint32_t)st + 1u, bpe_cat(sn, S_STEP_4));
        k[3].name = sn;
        if (v == LOCK_NONE)
            kv0(&k[3], sn, "-");
    } else if (l >= 0) {                             /* REC while playing: the target's own, written as it turns */
        const lane_t *L = &pats.lane[l];
        const int tg = lane_mod_tgt(L);
        mod_knob_v(&k[3], tg, L->param, mod_val(tg, L->param));
        if (mod_view())                              /* MOD VIEW: the value playing, the knob's own a tick */
            kmod(&k[3], tg, L->param);
        else if (tg != MODT_MST && k[3].max > 0) {   /* the MOD lane's value now: a dot on its bar */
            int lv = engine_live(tg, L->param);
            if (lv >= 0)
                k[3].live = clampi(lv - mod_lo(tg, L->param), 0, k[3].max);
        }
    }
}
/* a page's own parts, side by side (ui.c PAGES); a null part: the shared code (the sound pages': tp_page_param). (ours,
 * ui_page_t: pattern.h's page_t is a pattern's 64 steps) */
typedef struct {
    void (*knobs)(knob_t *k);                        /* what its four knobs show */
    void (*knob)(int k, int32_t e);                  /* a knob turned (e accelerated) */
    void (*preset)(int d);                           /* PRESETS turned one on (1) or back (-1) */
} ui_page_t;
static const ui_page_t PAGES[NPAGES];
static void page_knobs(knob_t *k)
{
    int trk = sel_trk(), p = ui.page;
    const tpat_t *tp = tpat(trk);
    memset(k, 0, 4 * sizeof k[0]);
    for (int i = 0; i < 4; i++)
        k[i].live = -1;
    if (rec_settings()) {                            /* REC held: the record settings */
        static const char *const CIN[NCIN] = {"off", "1 bar", "2 bars", "first note"};
        static const char *const MODE[NRECMODE] = {"auto", "overdub", "replace", "extend"};
        kname(&k[0], "CLICK", METRO_NAME, METRO_POS[proj.metronome < SEQ_NMETRO ? proj.metronome : SEQ_METRO_REC], SEQ_NMETRO);
        kname(&k[1], "COUNT", CIN, count_in(), NCIN);
        if (is_seqt(trk))
            kn(&k[2], "QUANT", tp->quant, 100);
        kname(&k[3], "MODE", MODE, rec_mode(), NRECMODE);
        return;
    }
    if (ui.in.edpg) {
        lock_knobs(k);
        return;
    }
    if (ui.in.ed == ED_TRICK) {
        comp_knobs(k);
        return;
    }
    if (step_held()) {
        step_knobs(k);
        return;
    }
    if (trk == AUX_BRAIN && p == P_SUB) {            /* the Follow page: the track whose notes set the chords */
        kname(&k[0], "FOLLOW", LINK_NAME, proj.trk[AUX_BRAIN].par[TP_E1] % 9u, 9);
        return;
    }
    if (PAGES[p].knobs)                              /* a page with its own (ui.c; then MOD VIEW's, below) */
        PAGES[p].knobs(k);
    else if (p == P_ENGINE && is_aux(trk))
        aux_engine_knobs(k, trk);
    else if (p == P_PLAY && is_fx(trk)) {
        const uint8_t *par = proj.trk[trk].par;
        for (int i = 0; i < 4; i++) {
            int param = tp_page_param(p, i, trk);
            if (param >= 0)
                kn(&k[i], FX_P2_NAME[i], par[param], 127);
        }
    } else {
        int source = p == P_SENDS ? inst_trk() : trk;
        if (!is_aux(source) || p == P_MIX)
            for (int i = 0; i < 4; i++)
                ktp(&k[i], source, tp_page_param(p, i, source));
        if (p == P_SENDS) {
            k[0].name = "fx I";
            k[1].name = "fx II";
        } else if (p == P_MIX && !is_aux(trk)) {
            k[0].name = "FX I";
            k[1].name = "FX II";
        } else if (p == P_PLAY2 && grp_knob(trk)) {   /* KNOB 1: the track's group (trk_drums) */
            kv(&k[0], "GROUP", trk_drums(trk) ? "drums" : "melodic", trk_drums(trk), 1);
            k[0].lst = 1;
        } else if (p == P_PLAYERS3 && pl_type(trk) == PL_ARP) {   /* KNOB 2: the arp's keys (arp_chords) */
            kv(&k[1], "KEYS", arp_chords(trk) ? "chords" : "notes", arp_chords(trk), 1);
            k[1].lst = 1;
        }
        else if (p == P_PLAYERS && pl_type(trk) == PL_STRUM && proj.trk[trk].par[TP_P3] == CH_HELD) {   /* KNOB 4, chord,
                                                      * on held: the held chord's name ("m9"), or how many notes it has
                                                      * (drawn.pl: the frame's copy of the player) */
            const pl_drawn_t *pl = &drawn.pl;
            const int nc = pl->nchord < SN * 2 ? pl->nchord : SN * 2;
            const char *nm = nc ? chord_shape_name(pl->chord, nc) : 0;
            static char hn[12];
            hn[0] = 0;
            if (nm)
                s_cat(hn, nm);
            else if (nc)
                bpe_cat(num_s((uint32_t)nc, hn), S_NOTES_2);
            else
                bpe_cat(hn, S_HELD);
            kv(&k[3], "chord", hn, CH_HELD, NCHORD - 1);
        }
    }
    if (drawn.mod_own && mod_view())             /* MOD VIEW: a knob a MOD lane holds shows the value playing */
        for (int i = 0, tg; i < 4; i++) {
            int q = knob_target(i, &tg);
            if (q >= 0)
                kmod(&k[i], tg, q);
        }
}
/* a knob in large type (72 px): its name in lower case at 18 px (two words too wide: a line each at 15; one word too
 * wide: 15), its value at 31 (a number with a unit: the unit at 15 after it; a word too wide: 23, then two lines, then
 * 18), the bar at the foot */
#define KL_LW 55                                     /* large type: a knob's label (with 2 px to spare), its value */
#define KL_VW 50                                     /* (no separators: the knobs 58 px apart, the gaps between them) */
static void knob_tick(const knob_t *k, int32_t x, int32_t w, int32_t y)   /* MOD VIEW's tick across a knob's bar (x, w
                                                                         * wide): 2 px wide, 9 tall, where an LFO has it */
{
    if (!k->mod)
        return;
    x += w * (k->mod - 1) / k->max;
    ui_r(x - 1, y, 4, HRC(11, 0, CK_PANEL));
    ui_r(x, y + 1, 2, HRC(9, 0, CK_TEXT));
}
#define KNOB_PILLS 5                                 /* a list of this many options or fewer: a pill each; 6 and more: a thumb */
#define KNOB_THUMB 10                                /* the thumb's width */
/* a knob's bar (x, w wide, at y): a list's position or an amount's share from the left (ctr: from the centre) */
static void knob_bar(const knob_t *k, int32_t x, int32_t w, int32_t y, int hot)
{
    const uint16_t c = hot ? K_SEL : k->glb ? theme->aux : K_NOW;
    if (k->max <= 0)
        return;
    const int32_t bw = w * clampi(k->num, 0, k->max) / k->max;
    if (k->lst) {                                    /* a list's knob: where it is in its options (#106) */
        const int n = k->max + 1, at = clampi(k->num, 0, k->max);
        if (n <= KNOB_PILLS)                         /* a pill for each option, this one lit (as the page dots) */
            for (int i = 0; i < n; i++) {
                const int32_t x0 = x + i * (w + 2) / n, x1 = x + (i + 1) * (w + 2) / n - 2;
                cv_round(x0, y, x1 - x0, 6, 3, i == at ? c : K_LINE);
            }
        else {                                       /* more: a thumb along a thin track, as a scroll bar's */
            ui_r(x, y + 2, w, HRC(2, 0, CK_LINE));
            cv_round(x + (w - KNOB_THUMB) * at / k->max, y, KNOB_THUMB, 6, 3, c);
        }
    } else {                                         /* an amount: the bar, filled to it */
        ui_r(x, y, w, HRC(6, 3, CK_LINE));
        if (k->ctr) {                                /* (the centre: half the knob's travel) */
            const int32_t m = x + w / 2, at = x + bw;
            if (at < m - 3)
                cv_round(at, y, m - at, 6, 3, c);
            else if (at > m + 3)
                cv_round(m, y, at - m, 6, 3, c);
            else
                cv_round(m - 3, y, 6, 6, 3, c);
        } else if (bw > 0)
            cv_round(x, y, bw < 6 ? 6 : bw, 6, 3, c);
    }
}
static void knob_large(int32_t cx, const knob_t *k, int hot, uint16_t vc)
{
    char nm[24], a[24];
    const char *v = k->val;
    uint32_t i, sp;
    int32_t w;
    for (i = 0; k->name[i] && i < sizeof nm - 1u; i++)
        nm[i] = (char)(k->name[i] >= 'A' && k->name[i] <= 'Z' ? k->name[i] + 32 : k->name[i]);
    nm[i] = 0;
    if (i > 2 && nm[i - 1] == '%' && nm[i - 2] == ' ' && text_w(&FONT_XS, nm) > KL_LW - 2)
        nm[i - 2] = 0;                               /* ("new beat": the value says the %) */
    if (text_w(&FONT_XS, nm) > KL_LW - 2 && s_len(nm) > 4) {   /* a few pixels too wide: the letters 1 px closer */
        loom_track = 1;
        if (text_w(&FONT_XS, nm) > KL_LW - 2)
            loom_track = 0;
    }
    if (text_w(&FONT_XS, nm) <= KL_LW - 2) {
        text_c(cx, cap_y(1, 22, &FONT_XS), &FONT_XS, nm, hot ? K_TEXT : K_DIM);
        loom_track = 0;
    }
    else if (nm[sp = (uint32_t)s_find_sp(nm)]) {
        nm[sp] = 0;
        text_c(cx, 0, &LFONT_S, nm, hot ? K_TEXT : K_DIM);
        text_c(cx, 12, &LFONT_S, nm + sp + 1, hot ? K_TEXT : K_DIM);
    } else
        text_fit(cx - (text_w(&LFONT_S, nm) < KL_LW ? text_w(&LFONT_S, nm) : KL_LW) / 2, cap_y(1, 22, &LFONT_S), &LFONT_S,
                 nm, KL_LW, hot ? K_TEXT : K_DIM);
    sp = (uint32_t)s_find_sp(v);
    for (i = 0; i < sp && i < sizeof a - 1u; i++)
        a[i] = v[i];
    a[i] = 0;
    if (text_w(&FONT_M, v) <= KL_VW)
        text_c(cx, cap_y(26, 34, &FONT_M), &FONT_M, v, vc);
    else if (v[sp] && v[sp + 1] >= 'A' && s_len(v + sp + 1) <= 3 && (a[0] <= '9' || a[0] == '-' || a[0] == '+') &&
             text_w(&FONT_M, a) + 2 + text_w(&LFONT_XS, v + sp + 1) - (int32_t)s_len(a) + 1 <= KL_VW) {
        /* a number and its unit (331 ms, 2.9 kHz: three letters at most): the number at 31 with the unit at 15, or
         * at 23 with the unit at 12 */
        int big = text_w(&FONT_M, a) + 3 + text_w(&LFONT_S, v + sp + 1) <= KL_VW;
        const felucca_font_t *f = &FONT_M, *u = big ? &LFONT_S : &LFONT_XS;
        int32_t x, y = cap_y(26, 34, f), gap = big ? 3 : 2;
        if (!big && text_w(f, a) + gap + text_w(u, v + sp + 1) > KL_VW)
            loom_track = 1;                          /* (a pixel or two over: the digits 1 px closer) */
        w = text_w(f, a) + gap + text_w(u, v + sp + 1);
        x = cv_text(cx - w / 2, y, f, a, vc) + gap;
        loom_track = 0;
        cv_text(x, y + f->h - u->h - (big ? 3 : 2), u, v + sp + 1, K_DIM);
    }
    else if (v[sp]) {                                /* two words: two lines */
        text_fit(cx - (text_w(&FONT_XS, a) < KL_VW ? text_w(&FONT_XS, a) : KL_VW) / 2, 25, &FONT_XS, a, KL_VW, vc);
        text_fit(cx - (text_w(&FONT_XS, v + sp + 1) < KL_VW ? text_w(&FONT_XS, v + sp + 1) : KL_VW) / 2, 42, &FONT_XS,
                 v + sp + 1, KL_VW, vc);
    } else if (text_w(&FONT_XS, v) <= KL_VW)
        text_c(cx, cap_y(26, 34, &FONT_XS), &FONT_XS, v, vc);
    else {                                           /* (15 px; a pixel or two over: the letters 1 px closer) */
        loom_track = text_w(&LFONT_S, v) > KL_VW;
        text_fit(cx - (text_w(&LFONT_S, v) < KL_VW ? text_w(&LFONT_S, v) : KL_VW) / 2, cap_y(26, 34, &LFONT_S), &LFONT_S,
                 v, KL_VW, vc);
        loom_track = 0;
    }
    if (k->max > 0) {
        knob_bar(k, cx - 24, 48, 61, hot);      /* (1 px up from the hints: 62 sat on them; 60 met a two-line value's second line) */
        if (k->live >= 0) {
            int32_t lx = cx - 24 + 42 * k->live / k->max;
            ui_r(lx - 1, 59, 8, HRC(10, 4, CK_BG));
            ui_r(lx, 60, 6, HRC(8, 3, CK_REC));
        }
        knob_tick(k, cx - 24, 46, 58);               /* (over the dot's edge where they meet: a lock and an LFO can
                                                      * both show, upstream's order) */
    }
}
static void draw_knobs(void)
{
    knob_t k[4];
    uint32_t h = hash_u(2166136261u, ui.page | (uint32_t)ui.touched << 8), i;
    int now_touch = plat_ms() < ui.touch_until;
    page_knobs(k);
    for (i = 0; i < 4; i++) {
        h = hash_s(h, k[i].val);
        h = hash_s(h, k[i].name);
        h = hash_u(h, (uint32_t)k[i].num << 8 | (uint32_t)(k[i].name != 0) | (uint32_t)(k[i].live + 1) << 20);
        if (k[i].mod)
            h = hash_u(h, (uint32_t)k[i].mod);
    }
    h = hash_u(h, (uint32_t)now_touch | (uint32_t)ui.in.edpg << 1);
    if (h == ui.sig[2])
        return;
    ui.sig[2] = h;
    cv_begin(240, KNB_H, K_BG);
    if (!(k[0].name || k[1].name || k[2].name || k[3].name)) {
        cv_blit(0, KNB_Y);
        return;
    }
    ui_r(4, 0, 232, HRC(KNB_H - 2, 6, CK_PANEL));
    for (i = 0; i < 4; i++) {
        int32_t x = (int32_t)i * 60, cx = LARGE ? 33 + (int32_t)i * 58 : x + 30, nw;   /* (large: 58 apart in the panel) */
        int hot = now_touch && ui.touched == (int)i, lock = ui.in.edpg && !s_eq(k[i].val, "-");
        uint16_t vc = hot ? K_SEL : lock ? K_REC : K_TEXT;
        if (i && !LARGE)                             /* (large type: the gaps alone) */
            ui_r(x, 10, 1, HRC(KNB_H - 22, 0, CK_LINE));
        if (!k[i].name)
            continue;
        if (LARGE) {
            knob_large(cx, &k[i], hot, vc);
            continue;
        }
        if (vc == K_REC)                             /* a lock's value: red is read on the ground, not on the panel */
            ui_r(cx - 27, 14, 54, HRC(23, 4, CK_BG));
        nw = text_w(&FONT_XS, k[i].name);
        if (nw > 46)
            nw = 46;
        text_fit(cx - nw / 2, -1, &FONT_XS, k[i].name, 46, hot ? K_TEXT : K_DIM);   /* (1 px up: "target" clear of a
                                                  * two-line value's first; LOOM d5df7f17) */
        if (upper_only(k[i].val) && text_w(&FONT_M, k[i].val) <= 48)   /* (48 px: clear of the panel's sides) */
            text_c(cx, cap_y(12, 28, &FONT_M), &FONT_M, k[i].val, vc);
        else if (text_w(&FONT_B, k[i].val) <= 48)
            text_c(cx, cap_y(12, 28, &FONT_B), &FONT_B, k[i].val, vc);
        else if (text_w(&FONT_XS, k[i].val) <= 48)
            text_c(cx, cap_y(12, 28, &FONT_XS), &FONT_XS, k[i].val, vc);
        else if (k[i].val[s_find_sp(k[i].val)]) {   /* two words: two lines ("ramp" / "down") */
            char a[24];
            const char *sp = k[i].val + s_find_sp(k[i].val);
            uint32_t n = (uint32_t)(sp - k[i].val) < sizeof a - 1u ? (uint32_t)(sp - k[i].val) : sizeof a - 1u;
            for (uint32_t j = 0; j < n; j++)
                a[j] = k[i].val[j];
            a[n] = 0;
            text_fit(cx - (text_w(&FONT_XS, a) < 48 ? text_w(&FONT_XS, a) : 48) / 2, 12, &FONT_XS, a, 48, vc);
            text_fit(cx - (text_w(&FONT_XS, sp + 1) < 48 ? text_w(&FONT_XS, sp + 1) : 48) / 2, 24, &FONT_XS, sp + 1, 48, vc);
        } else
            text_fit(cx - 24, cap_y(12, 28, &FONT_XS), &FONT_XS, k[i].val, 48, vc);
        if (k[i].max > 0) {
            knob_bar(&k[i], cx - 22, 44, 39, hot);   /* (2 px up from the hints: 41 sat on them) */
            if (k[i].live >= 0) {                    /* a lock or a motion holds it now: where, a dot on the bar */
                int32_t lx = cx - 22 + 38 * k[i].live / k[i].max;
                ui_r(lx - 1, 37, 8, HRC(10, 4, CK_BG));
                ui_r(lx, 38, 6, HRC(8, 3, CK_REC));
            }
            knob_tick(&k[i], cx - 22, 42, 36);    /* an LFO moves it: where it is now, a tick across the bar */
        }
    }
    cv_blit(0, KNB_Y);
}

/* ------------------------------------------------- tag, footer, cards --- */
static void track_crumb(char *t)
{
    int trk = sel_trk();
    char *e = s_cat(t, TRACK_NAME[trk]);
    if (!is_aux(trk)) {
        e = bpe_cat(e, S_LIT);
        e = s_cat(e, EG_NAME[proj.trk[trk].par[TP_ENGINE] % NENGINE]);
    }
    if (pat_none(trk))                               /* ("-": the track stopped in this scene; nothing woven plays) */
        e = bpe_cat(e, S_LIT_14);
    else if (is_seqt(trk)) {
        e = num_s((uint32_t)cur_pat(trk) + 1u, bpe_cat(e, S_P_3));
        if (pat_cued(trk))                           /* cued: it comes at the bar */
            e = num_s((uint32_t)seq.pcue[trk] + 1u, bpe_cat(e, S_NEXT_P));
        if (seq.wv_always >> trk & 1u)               /* its weave plays (PLAYS always): not all it plays is in its steps */
            e = trk_pat(bpe_cat(e, S_WOVEN_2), wv_from(trk) - 1, wv_pat(trk));
    }
    num_s((uint32_t)cur_scene() + 1u, bpe_cat(e, S_S_2));
}
/* a track's name and, an instrument's, its engine ("T4 lace"): the start of a page's tag */
static char *trk_eng(char *t, int trk)
{
    char *e = s_cat(t, TRACK_NAME[trk]);
    if (trk >= 0 && trk < NTRK) {
        e = bpe_cat(e, S_LIT);
        e = s_cat(e, EG_NAME[proj.trk[trk].par[TP_ENGINE] % NENGINE]);
    }
    return e;
}
/* the open project's stored name for display ("" when none or the default NEW) */
static const char *proj_name_text(char *b)
{
    int i;
    for (i = 0; i < NAME_LEN && proj.name[i]; i++)
        b[i] = proj.name[i];
    b[i] = 0;
    if (!b[0] || s_eq(b, "NEW"))
        b[0] = 0;
    return b;
}
/* the name when it is the Song page's tag having it (not REC held or a step editor's tag) */
static const char *song_tag_name(char *nm)
{
    if (rec_settings() || ui.in.ed || ui.page != P_SONG) {
        nm[0] = 0;
        return nm;
    }
    return proj_name_text(nm);
}
/* track t's sound for the screen: its name, else its engine's */
static const char *track_sound(int t, char nm[NAME_LEN + 1])
{
    memcpy(nm, proj.trk[t].name, NAME_LEN);
    nm[NAME_LEN] = 0;
    return nm[0] ? nm : EG_NAME[proj.trk[t].par[TP_ENGINE] % NENGINE];
}
/* Band's right side (ui.c band_at ..): the picked track's place in its list, the seven rows round it. They walk every
 * preset, a kit of no kit's name against every kit, so the place is looked for again only when what it depends on moved */
#define BAND_ROWS 7
static int trk_entry(int trk);
static int band_at(int *n);
static void band_rows(int16_t *row, int at, int n);
static const char *band_eng_name(int i);
static const char *preset_name(int i, char *t);
static uint8_t band_keep;                            /* the tracks kept, a bit each: neither RANDOMIZE PRESET nor RANDOMIZE
                                                      * T2 TO T8 changes them. In no project and no undo: another
                                                      * project clears it (ui.c after_load) */
static uint8_t band_picked[NTRK];                    /* the role a track's sound was picked under on Band: 1 + RL_*, 0
                                                      * none (ROLE all). It counts while the sound the track has now
                                                      * has that role (ui.c trk_role), so no undo, load or knob has to
                                                      * see to it. Kept and cleared as band_keep is */
static struct { uint8_t role, eng; } band_list[NTRK];   /* the list each track was turned to by hand on Band: 1 + band_role
                                                      * (0: none, it follows the track's sound) and band_eng. It counts
                                                      * while it holds the track's sound (ui.c band_follow). Kept and
                                                      * cleared as band_keep is */
static int rnd_free(int t) { return !(band_keep >> t & 1u) && !is_drum(t) && !is_midi(t); }   /* RANDOMIZE T2 TO T8 may
                                                      * change track t */
static const char OCT_N[5][3] = {"-2", "-1", "", "+1", "+2"};   /* TP_OCT's */
static const char *band_oct(int t)                   /* track t's octave as Band shows and says it: "" at 0, and on a kit
                                                      * and a MIDI track, which have none */
{
    return is_drum(t) || is_midi(t) ? "" : OCT_N[proj.trk[t].par[TP_OCT] % 5];
}
static uint8_t band_gen;                             /* the presets there are, or the picked track, may be others: counted on */
static struct { uint32_t h, k, p; int16_t at, n; uint8_t f; } band_seen;   /* (k: the key; h, p: with a kit's sounds,
                                                      * as looked for and as last read, f the frame they came) */
#ifdef PLAT_HOST
static uint32_t band_looks;                          /* (the tests' count: how often the place was looked for) */
#endif
static uint32_t band_see(void)                       /* band_seen as it is now; a key for what the list shows */
{
    const int t = band_trk();
    int n;
    const uint8_t *par = proj.trk[t].par;
    char nm[NAME_LEN + 1];
    uint32_t k, h = hash_u(hash_u(2166136261u, (uint32_t)band_gen | (uint32_t)t << 8 | (uint32_t)trk_entry(t) << 16),
                        (uint32_t)ui.band_role | (uint32_t)ui.band_eng << 8 | (uint32_t)ui.preset_own << 16 |
                            (uint32_t)ui.pick_kit << 24);
    k = h = hash_s(hash_u(h, ui.preset_i), track_sound(t, nm));
    for (int i = 0; is_drum(t) && i < NTP; i++)      /* (a kit of no kit's name is found by its sounds) */
        h = hash_u(h, par[i]);
    if (k == band_seen.k && h != band_seen.p) {      /* (its sounds moving, a CC: looked for once still for two frames) */
        band_seen.p = h;
        band_seen.f = (uint8_t)ui.frame;
    }
    if (k != band_seen.k || (h != band_seen.h && (uint8_t)(ui.frame - band_seen.f) >= 2u)) {
        band_seen.k = k;
        band_seen.h = h;
        band_seen.at = (int16_t)band_at(&n);
        band_seen.n = (int16_t)n;
#ifdef PLAT_HOST
        band_looks++;
#endif
    }
    return hash_u(k, (uint32_t)(band_seen.at + 1) | (uint32_t)band_seen.n << 16);
}
static void page_tag(char *t)
{
    char *e;
    *t = 0;
    if (rec_settings()) {
        bpe_cat(t, S_RECORD_SETTINGS);
        return;
    }
    if (ui.page == P_MOD) {                          /* MOD>P2>S3>T2 cutoff (a step held: >step 5) */
        int l = mod_lane_now();
        e = mod_none() ? bpe_cat(t, S_MOD_NONE) : num_s((uint32_t)mod_pat_now() + 1u, bpe_cat(t, S_MOD_P));
        e = num_s((uint32_t)cur_scene() + 1u, bpe_cat(e, S_S_2));
        if (ui.in.held)
            e = num_s((uint32_t)step_shown(ui.in.held_first) + 1u, bpe_cat(e, S_STEP_5));
        if (l >= 0)
            mod_tgt_name(lane_mod_tgt(&pats.lane[l]), pats.lane[l].param, bpe_cat(e, S_LIT_7));
        return;
    }
    /* A kit sound page takes the same selection tag as Steps while a step editor owns it. */
    switch (ui.in.ed ? P_STEPS : ui.page) {
    case P_ARRANGE:                                  /* the track ALGORITHM picked, as Mix's (#108: which engine it is,
                                                  * the lanes left as they are); the MOD track picked: the scene */
        if (mod_sel())
            e = num_s((uint32_t)cur_scene() + 1u, bpe_cat(t, S_S));
        else {
            track_crumb(t);
            e = t + s_len(t);
        }
        if (seq.cue != 0xFFu && seq.cue != seq.scene)
            num_s((uint32_t)seq.cue + 1u, bpe_cat(e, S_NEXT_S));
        break;
    case P_BAND: {                                   /* bass 15/22, all -/157 (not in the list), kit 2/9, midi */
        const int trk = band_trk();
        band_see();
        e = s_cat(t, is_drum(trk) || is_midi(trk) ? EG_NAME[proj.trk[trk].par[TP_ENGINE]]
                     : ui.band_role ? RL_NAME[ui.band_role - 1] : "all");
        if (band_seen.n) {
            e = bpe_cat(e, S_LIT);
            e = band_seen.at < 0 ? bpe_cat(e, S_LIT_10) : num_s((uint32_t)band_seen.at + 1u, e);
            num_s((uint32_t)band_seen.n, bpe_cat(e, S_LIT_21));
        }
        break;
    }
    case P_EUC:
        track_crumb(t);
        if (is_drum(sel_trk()))
            s_cat(bpe_cat(t + s_len(t), S_LIT_7), DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]);
        break;
    case P_SONG: {                                   /* (a longer song: the slots shown, 16 to a page, of them all) */
        char nm[NAME_LEN + 1];
        char *s = *song_tag_name(nm) ? s_cat(s_cat(t, nm), ">slots ") : bpe_cat(t, S_SONG_SLOTS);
        int top = (ui.name_slot <= pats.song.len ? ui.name_slot : pats.song.len) / 16 * 16;
        if (pats.song.len >= 16 && top < pats.song.len) {
            int end = top + 16 < pats.song.len ? top + 16 : pats.song.len;
            e = num_s((uint32_t)end, bpe_cat(num_s((uint32_t)top + 1u, s), S_LIT_10));
            num_s((uint32_t)pats.song.len, bpe_cat(e, S_OF));
        } else {
            e = num_s((uint32_t)pats.song.len, s);
            if (top && top >= pats.song.len)        /* (the end cell alone on its page: 16, 32 or 48 slots) */
                bpe_cat(e, S_END_2);
        }
        break;
    }
    case P_STEPS: case P_BAR: {
        const uint16_t steps = ed_steps();               /* (an editor's selection; the keys down are only its
                                                  * fallback) */
        track_crumb(t);
        if (ui.in.edpg) {
            int lp = ui.in.edpg - 1;
            e = num_s((uint32_t)step_shown(ed_ref()) + 1u, bpe_cat(t + s_len(t), S_STEP_5));
            if (is_drum(sel_trk()) && (lp == P_ENGINE || lp == P_SUB || lp == P_PLAY || lp == P_PLAY2 || lp == P_ENV ||
                                       lp == P_FILTER || lp == P_SENDS))
                e = s_cat(bpe_cat(e, S_LIT_7), DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]);   /* the key the locks reach (its
                                                      * sends too: on a step with two sounds, PRESETS picks) */
            s_cat(bpe_cat(e, S_LIT_7), page_name_of(lp, sel_trk()));
        } else if (steps & (steps - 1u))               /* several: how many (the knobs show the first's values) */
            bpe_cat(num_s((uint32_t)__builtin_popcount(steps), bpe_cat(t + s_len(t), S_LIT_7)), S_STEPS);
        else if (steps) {
            e = num_s((uint32_t)step_shown(ed_ref()) + 1u, bpe_cat(t + s_len(t), S_STEP_5));
            if (hit_edits(sel_trk(), step_shown(ed_ref())))   /* a kit: the sound its knobs reach */
                s_cat(bpe_cat(e, S_LIT_7), DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]);
        }
        if (ui.in.ed == ED_TRICK && !ui.in.edpg && (!is_drum(sel_trk()) || ui.in.chance))
            bpe_cat(t + s_len(t), ui.in.chance ? S_CHANCES : S_TRICKS);   /* (the first of a held step's ARP pages, the dots
                                                      * after: LOOM 0df6fc9b, 5f622c09) */
        break;
    }
    case P_ENGINE: case P_PLAY: case P_PLAY2: case P_SUB: case P_ENV: case P_FILTER: case P_ENV2: case P_KITF: case P_MENV1:
    case P_MENV2: case P_LFO: case P_LFO2:
        track_crumb(t);
        if (is_drum(sel_trk()))                      /* the key the knobs edit (the kit's own pages: the whole kit) */
            s_cat(bpe_cat(t + s_len(t), S_LIT_7), ui.page == P_KITF ? "all sounds"
                                             : DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]);
        break;
    case P_SENDS:                                    /* T4 lace>sends: the track and its engine, as elsewhere (#108) */
        e = bpe_cat(trk_eng(t, inst_trk()), S_SENDS);
        if (is_drum(inst_trk()))                     /* a kit's sends are its keys': the one shown */
            s_cat(bpe_cat(e, S_LIT_7), DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]);
        break;
    case P_CHARACTER: case P_INSERT2: case P_FX1: case P_FX2: case P_MASTER2: {   /* T2>drive, FX II>reverb>PSX hall */
        const int pg = ui.page, ef = slot_ef(pg), st = slot_trk(pg), mode = slot_mode(pg);
        e = s_cat(bpe_cat(st < 0 ? s_cat(t, "master") : trk_eng(t, st), S_LIT_7), EFX[ef].name);   /* (T4 lace>drive, #108) */
        if (ef == EF_REVERB)
            s_cat(bpe_cat(e, S_LIT_7), RV_NAME[efx_mode_run(mode)]);
        break;
    }
    case P_MASTER: case P_MFILT: case P_MASTER3: case P_GLFO: case P_STATUS:
        bpe_cat(t, S_ALL_TRACKS);
        break;
    default:
        track_crumb(t);
        break;
    }
}
static void steps_head(int trk, char *nm, char *t);
/* the header tag's "reverb" segment dropped ("FX II>reverb>PSX space echo" -> "FX II>PSX space echo"), if it has
 * one. The effect's own name says it, and at "PSX space echo"'s length the segment that went was the send's (0533455) */
static int tag_reverb_dropped(const char *v, char *o)
{
    int i = 0, n = 0, b;
    while (v[i] && v[i] != '>')
        i++;
    if (v[i] != '>')
        return 0;
    b = i + 1;
    if (!(v[b] == 'r' && v[b + 1] == 'e' && v[b + 2] == 'v' && v[b + 3] == 'e' && v[b + 4] == 'r' &&
          v[b + 5] == 'b' && v[b + 6] == '>'))
        return 0;
    for (i = 0; i < b - 1; i++)                   /* the first segment, without its '>' */
        o[n++] = v[i];
    for (i = b + 7; v[i]; i++)                    /* and what follows it */
        o[n++] = v[i];
    o[n] = 0;
    return n > 0;
}
static uint32_t tag_drop;                         /* the segments the drawn tag lost (host: expect tagdrop) */
static int lock_page(int p, int trk);
/* the pages SELECT turns now and the one shown, as the dots and the screen reader count them: the button's own (*n, *d as
 * they come), a held step's two, its tricks' one, its locks' (the module's, as ui.c's input turns them: the group's
 * pages that hold a lock, so FX's Insert 1, Insert 2 and Sends, an aux track's two), REC's settings one (LOOM 43758e41,
 * which counts FX's as three after P_CHARACTER: ours skip a page with no lock as the turn does) */
static void pages_now(int *n, int *d)
{
    if (ui.in.edpg) {
        const int g = page_group(ui.in.edpg - 1), trk = sel_trk(), gn = group_n(g);
        int c = 0, at = 0;
        for (int j = 0; j < gn; j++)
            if (lock_page(grp_page(g, j), trk)) {
                if (grp_page(g, j) == ui.in.edpg - 1)
                    at = c;
                c++;
            }
        *n = c, *d = at;
    } else if (step_held())
        *n = 2, *d = ui.in.held_pg;
    if (ui.in.ed == ED_TRICK || rec_settings())
        *n = ui.in.ed == ED_TRICK && !rec_settings() ? 2 : 1, *d = ui.in.ed == ED_TRICK && ui.in.chance;   /* (tricks, their chances) */
    if ((ui.in.ed == ED_TRICK || pl_lock_page()) && !is_drum(sel_trk()) && !rec_settings()) {   /* a held step's ARP: its
                                                  * tricks, their chances, then its Players pages with knobs for its
                                                  * player (ui.c's ring; LOOM 0df6fc9b, 5f622c09) */
        *n = 2, *d = ui.in.ed == ED_TRICK && ui.in.chance;
        for (int pg = P_PLAYERS; pg <= P_PLAYERS3; pg++)
            if (tp_page_param(pg, 0, sel_trk()) >= 0) {
                if (ui.in.edpg == pg + 1)
                    *d = *n;
                ++*n;
            }
    }
}
/* step record on a play page or Band: the cursor's bar as 16 cells in the tag's place (over the picture it covered the
 * conductor's tracks and more, and stayed there after REC), so the keys' writes are not blind. 1: it is shown */
static int rec_strip(void)
{
    const int trk = sel_trk(), b = ui.cursor / 16;
    const tpat_t *tp;
    uint32_t h;
    if (!ui.rec_armed || playing() || !is_seqt(trk) ||
        (ui.page != P_BAND && (ui.page < P_ENGINE || ui.page > P_PLAYERS3)))
        return 0;
    tp = tpat(trk);
    h = hash_u(hash_u(2166136261u, 0x55u), (uint32_t)ui.cursor | (uint32_t)trk << 8 | (uint32_t)LARGE << 16);
    h = hash_u(h, (uint32_t)tp_len(tp));
    for (int i = 0; i < 16; i++)
        h = hash_u(h, !step_empty(pst(tp, b * 16 + i)));
    if (h == ui.sig[3])
        return 1;
    ui.sig[3] = h;
    cv_begin(240, TAG_H, K_BG);
    for (int i = 0; i < 16; i++) {
        const int st = b * 16 + i;
        const int32_t x = 8 + i * 14, y = (TAG_H - 10) / 2;
        const uint16_t c = st >= tp_len(tp) ? K_BG : !step_empty(pst(tp, st)) ? K_TINT : K_PANEL;   /* (as Steps) */
        cv_round(x, y, 12, 10, 2, c);
        if (st == ui.cursor)
            cv_frame(x - 1, y - 1, 14, 12, 3, K_REC, c), cv_frame(x, y, 12, 10, 2, c == K_PANEL ? c : K_BG, c);
    }
    cv_blit(0, TAG_Y);
    return 1;
}
#ifdef PLAT_HOST
static int strip_shown;                              /* the strip is in the tag's place (host: expect recstrip) */
#endif
static void draw_tag(void)
{
    char t[80], *v = t;
    int g = page_group(ui.page), n = group_n(g), d = grp_index(ui.page);
    int32_t r = 232, x, w;
    uint32_t h;
    int big = band != &BANDS[0], st = big && steps_page(ui.page) && is_seqt(sel_trk()) && sel_trk() != AUX_WEAVE;
    char nm[NAME_LEN + 2], hd[48], pn[NAME_LEN + 1];
    int nb = 0, pb = -1, ny = big ? 1 : -2;
#ifdef PLAT_HOST
    strip_shown = rec_strip();
    if (strip_shown)
        return;
#else
    if (rec_strip())
        return;
#endif
    if (rec_settings())
        big = st = 0;                                /* the alternate band normally puts bars or scenes here */
    pages_now(&n, &d);
    page_tag(t);
    if (*song_tag_name(pn))                          /* (a named Song tag: y -1 keeps parentheses' first row at 0) */
        ny = big ? 1 : -1;
    h = hash_s(hash_u(2166136261u, ui.page | (uint32_t)n << 8 | (uint32_t)big << 7 | (uint32_t)(d + 1) << 16), t);
    if (big && ui.page == P_ARRANGE) {               /* (the scenes there: which, cued, their use) */
        h = hash_u(h, (uint32_t)cur_scene() | (uint32_t)seq.cue << 8 | (uint32_t)(seq_cue_left(&seq) + 1) << 16 |
                          (uint32_t)(ui.scene_pg & 1) << 30);
        h = hash_u(h, seq.cue_end);
        for (int i = 0; i < NSCENE; i++)
            h = hash_u(h, pats.scene[i].used);
    }
    if (st) {                                        /* large type, Steps: the sound and the bars here */
        const tpat_t *tp = tpat(sel_trk());
        steps_head(sel_trk(), nm, hd);
        nb = (tp_len(tp) + 15) / 16;
        pb = playing() ? drawn.step[sel_trk()] / 16 : -1;
        h = hash_s(hash_s(hash_u(h, (uint32_t)nb | (uint32_t)(pb + 1) << 8 | (uint32_t)ui.in.bar << 16), nm), hd);
    }
    if (h == ui.sig[3])
        return;
    ui.sig[3] = h;
    cv_begin(240, TAG_H, K_BG);
    if (n > 1) {
        r -= n * 9 - 3;
        for (int i = 0; i < n; i++)
            cv_round(r + i * 9, big ? 9 : 3, 6, 6, 3, i == d ? K_TEXT : K_LINE);
        r -= 8;
    }
    tag_drop = 0;
    if (big && ui.page == P_ARRANGE) {
        int sc = cur_scene(), cue = seq.cue, left = seq_cue_left(&seq);
        char q[24], *e;
        for (int i = NSCENE - 1; i >= 0; i--) {      /* the 32 scenes, two rows of 16 (used: dim; this: bright) */
            int32_t dx = r - 96 + (i % 16) * 6, dy = 4 + (i / 16) * 8;
            cv_round(dx, dy, 5, 5, 1, pats.scene[i].used ? (i == sc ? K_NOW : K_DIM) : K_LINE);
            if (i == cue && cue != sc)
                ui_fr(dx, dy, 5, HFR(5, 1, CK_TEXT, CK_BG));
        }
        ui_r(r - 100, 4 + (ui.scene_pg & 1) * 8, 2, HRC(5, 0, CK_TEXT));   /* (the white keys' 16, OCT: marked at the left) */
        e = num_s((uint32_t)sc + 1u, bpe_cat(q, S_SCENE_4));
        if (cue != 0xFF && cue != sc) {              /* a scene cued: to which, when (beats left; the pattern's end) */
            e = num_s((uint32_t)cue + 1u, bpe_cat(e, S_LIT_15));
            if (left >= 0)
                s_cat(num_s((uint32_t)(left + 4) / 4, bpe_cat(e, S_IN)), "");
            else if (seq.cue_end)
                bpe_cat(e, S_AT_END);
        }
        text_fit(8, cap_y(0, TAG_H, &FONT_S), &FONT_S, q, r - 104, cue != 0xFF && cue != sc ? K_TEXT : K_DIM);
        cv_blit(0, TAG_Y);
        return;
    }
    if (st) {
        const int g = ui.in.bar / NBAR * NBAR;          /* (the four bars of the group shown: 1-4, 5-8 ..) */
        for (int b = g + NBAR - 1; b >= g; b--) {    /* the bars, right to left before the dots */
            uint16_t c = b < nb ? K_DIM : K_LINE, f = b == pb ? K_NOW : c;
            char q[4];
            r -= 20;
            cv_round(r, 2, 18, 20, 4, f);
            if (b == ui.in.bar)
                cv_frame(r, 2, 18, 20, 4, K_SEL, f);
            num_s((uint32_t)b + 1u, q);
            text_c(r + 9, cap_y(2, 20, &FONT_XS), &FONT_XS, q, f == K_LINE ? K_TEXT : K_BG);
        }
        x = 8;
        const int32_t hw = hd[0] ? text_w(&FONT_S, hd) + 8 : 0;   /* (the note whole, the name in what is left: SEQ's
                                                      * third page's dot cut C4 to C) */
        if (nm[0])
            x = ui_tf(x, cap_y(0, TAG_H, &FONT_S), nm, FWCAP(FT_S, r - 6 - x - hw < 80 ? (r - 6 - x - hw > 24 ? r - 6 - x - hw : 24) : 80, CK_TEXT, 0)) + 8;
        if (hd[0])
            ui_tf(x, cap_y(0, TAG_H, &FONT_S), hd, FWCAP(FT_S, r - 6 - x, CK_DIM, 0));
        cv_blit(0, TAG_Y);
        return;
    }
    {   /* "reverb" between the send's name and its effect is the one segment the page itself already says: it goes
         * before the send's own name does */
        char q[64];
        if (s_len(v) < sizeof q && tag_reverb_dropped(v, q) && segs_w(&FONT_XS, q) <= r - 16)
            for (int i = 0; (v[i] = q[i]) != 0; i++)
                ;
    }
    while ((w = segs_w(&FONT_XS, v)) > r - 16 && *v) {
        char *c = v;
        while (*c && *c != '>')
            c++;
        if (*c)
            v = c + 1;
        else
            v[s_len(v) - 1] = 0;
        tag_drop++;
    }
    x = r - w;
    segs(x, ny, &FONT_XS, v, K_TEXT);
    if (x - 16 >= 24)
        ui_r(8, big ? 12 : 6, x - 16, HRC(1, 0, CK_LINE));
    cv_blit(0, TAG_Y);
}

/* the footer: what the keys do here; a list, a question, a card: what does what */
/* a slot page's hint: PRESET the catalog, then what SEL has: the effect's extras by their own words, and a send's
 * filter beside them. Three items fit the line (the delay's five do not: the keys' line goes) */
static int page_proj(void)                           /* a page of the whole project, not of a track (page_ink) */
{
    return ui.page == P_SONG || ui.page == P_THROWS || (page_group(ui.page) == G_GLO && ui.page != P_MIX);
}
static void slot_hint(char *t)
{
    const int pg = ui.page, ef = slot_ef(pg), mode = slot_mode(pg);
    int n = 0;
    char *e = bpe_cat(t, S_PRESET_EFFECT);
    for (int x = 3; x < 7; x++) {
        const char *w = efx_knob_word(ef, mode, x);
        if (w && !(page_proj() && n == (fx_page(pg) ? 1 : 2)))   /* (room for the track the keys play: two in all,
                                                      * a send's filter one of them) */
            e = s_cat(bpe_cat(e, n++ ? S_LIT_2 : S_SEL), w);
    }
    if (pg == P_FX1 || pg == P_FX2)
        e = bpe_cat(bpe_cat(e, n ? S_LIT_2 : S_SEL), S_FILTER_2), n++;
    if (n < 3)
        bpe_cat(e, S_KEYS_PLAY);
}
/* Does HOME + KNOB 2 currently fine-adjust PAT LEN? Used for the panel hints. */
static int pat_len_hint(void)
{
    int drum = 0;
    for (int k = 0; !drum && steps_page(ui.page) && !ui.in.held && is_drum(sel_trk()) && k < NKEYS; k++)
        if (ui.kmode[k] == KM_SOUND && (ui.keys >> k & 1u))
            drum = 1;
    return !ui.in.held && !rec_settings() && !ui.in.edpg && ui.in.ed != ED_TRICK && !drum &&
           (ui.page == P_MOD ? !mod_none() : ui.page == P_STEPS && is_seqt(sel_trk()) && !pat_none(sel_trk()));
}
/* "KEYS play" at the end of a hint with no track named on the page: the one they play after it, "KEYS play T3" (bot_part
 * draws it as the header's pill, #114) */
static int keys_play(const char *s, uint32_t n) { return n >= 9 && !memcmp(s, "KEYS play", 9); }
static void foot_trk(char *t)
{
    const uint32_t n = s_len(t);
    const int trk = sel_trk();                       /* (COND, THROW and WEAVE: their own keys; an FX track's play the last) */
    if (page_proj() && !lst.open && n >= 9 && keys_play(t + n - 9, 9))
        s_cat(s_cat(t + n, " "), TRACK_NAME[is_fx(trk) ? inst_trk() : trk]);
}
static int list_proj(void)                           /* the saved project the list is on (PROJECTS), from 0; -1 none */
{
    const int s = lst.open && lst.n && lst.row[lst.sel].kind == LK_ACTION ? lst.row[lst.sel].id - A_PROJ1 : -1;
    return s >= 0 && s < NPROJ && project_exists(s) ? s : -1;
}
static void page_footer_str(char *t)
{
    int trk = sel_trk();
    *t = 0;
    if (ui.ask) {
        if (plat_ms() < ui.msg_until) {
            s_cat(bpe_cat(s_cat(t, ui.msg[0]), S_LIT), ui.msg[1]);
            upcase(t);
        } else
            bpe_cat(t, S_SEL_YES_HOME_NO);
        return;
    }
    if (list_proj() >= 0) {                          /* (PROJECTS, a saved one) */
        bpe_cat(t, S_SEL_LOAD_REC_DELETE_HOME_BACK);
        return;
    }
    if (rec_settings()) {                            /* REC held: its knobs, and step record */
        bpe_cat(t, playing() ? S_KNOBS_SET_UP_RECORDING_KEYS_RECORD_PLAY_KEEP_RECORDING   /* (REC + PLAY: it stays on) */
                             : S_KNOBS_SET_UP_RECORDING_PLAY_RECORD);
        return;
    }
    if ((ui.btn >> B_REC & 1u) && !home_held()) {    /* (playing, a sound page: the knobs record; HOME held: nothing) */
        bpe_cat(t, S_KNOBS_RECORD_MOTION_KEYS_NOTES_PLAY_KEEP_RECORDING);
        return;
    }
    if (ui.card) {
        bpe_cat(t, S_LET_GO_TO_CLOSE_THE_HELP);
        return;
    }
    if (lst.open && lst.n) {
        int k = lst.row[lst.sel].kind;
        if (lst.bt && k == LK_ACTION && lst.row[lst.sel].id == A_BT_DEV) {
            bpe_cat(t, S_SEL_CONNECT_HOME_BACK);
            return;
        }
        if (k == LK_NOTE || lst.row[lst.sel].off) {
            bpe_cat(t, S_HOME_BACK);
            return;
        }
        if (k == LK_MENU) {
            bpe_cat(t, S_SEL_OPEN_HOME_BACK);
            return;
        }
        if (lst.row[lst.sel].kind == LK_ACTION && lst.row[lst.sel].id == A_MOD_LANE) {   /* (a MOD lane's row: SEL picks
                                                  * it; a knob whose number is the action's is a knob) */
            bpe_cat(t, S_SEL_CHOOSE_LANE_HOME_BACK);
            return;
        }
        if (k == LK_KNOB && lst.row[lst.sel].id == (P_LFO << 2 | 3) && lfo_aims(proj.trk[sel_trk()].par)) {
            bpe_cat(t, S_ALGO_CHANGE_SEL_TARGETS);   /* (the LFO's target: SEL lists them) */
            return;
        }
        bpe_cat(t, k == LK_ACTION ? S_SEL_CONFIRM_HOME_BACK                   /* (the menu's rules: an action, a */
                 : k == LK_PICK && !pick_sets(lst.row[lst.sel].id) ? S_ALGO_SET_SEL_CONFIRM_HOME_BACK   /* choice, a */
                 : S_ALGO_CHANGE_SEL_BACK);                /* setting or a knob's row) */
        return;
    }
    if (ui.undo_tip && (int32_t)(ui.undo_tip - plat_ms()) > 0 && !ui.btn && !ui.in.held && !lst.open && !ui.in.ed) {
        bpe_cat(t, S_GLO_OCT_UNDO);               /* (an edit undo takes back, a while: ui.c say_as; LOOM 74aac00's
                                                  * HOME+REC, our undo's keys; a latched editor keeps its own line,
                                                  * where its HOME is the exit) */
        return;
    }
    if (ui.freeplay && ui.page == P_STEPS && !ui.btn) {
        bpe_cat(t, S_KEYS_PLAY_SEQ_EDIT_STEPS);
        return;
    }
    if (!ui.any_btn && ui.page == P_STEPS && !ui.in.held && !ui.in.ed) {
        bpe_cat(t, S_WHITE_STEPS_PLAY_PLAY_HOLD_A_BUTTON_FOR_HELP);
        return;
    }
    if (home_held()) {                           /* (local fork) KNOBS fine only where a knob has it, and never a reset
                                                  * where one is not offered: a latched editor's knobs are the lock's or
                                                  * the trick's with HOME or without it (ui.c knob_do), and a kit's
                                                  * temporary page's are its locks' */
        if (ui.in.ed == ED_LOCK || ui.in.ed == ED_TRICK)
            bpe_cat(t, S_HOME_DONE);              /* (its knobs are the lock's or the trick's either way, so they are
                                                  * not claimed; the tap that lets go still ends the editor) */
        else if (ui.in.edpg)
            bpe_cat(t, S_HOME_KNOBS_LOCK);
        else if (pat_len_hint())
            bpe_cat(t, S_HOME_KNOB_2_FINE_LENGTH);
        else
            bpe_cat(t, ui.page == P_ARRANGE ? S_HOME_KNOBS_FINE : S_HOME_KNOBS_RESET);
        return;
    }
    if (ui.in.ed == ED_LOCK || ui.in.ed == ED_TRICK) {
        bpe_cat(t, ui.in.ed == ED_TRICK ? ui.in.chance ? S_KNOB_2_4_EACH_TRICK_S_CHANCE_SELECT_PAGE_HOME_DONE : is_drum(trk) ? S_KNOB_1_3_TRICK_KNOB_2_4_VALUE_SELECT_CHANCE_HOME_DONE : S_KNOB_1_3_TRICK_KNOB_2_4_VALUE_SELECT_CHANCE_PLAYER_HOME_DO : ui.in.held ? S_KNOBS_LOCK_SELECT_PAGE_HOME_DONE : S_KNOBS_LOCK_SELECT_PAGE_SEL_KNOB_CLEAR_HOME_DONE);
        return;
    }
    if (page_btn_held(B_EDIT) && !is_aux(trk)) {
        bpe_cat(t, S_KEYS_PLAY_2);                       /* (EDIT held on its pages: ALGORITHM turns the engine, enc_line) */
        return;
    }
    if (is_drum(trk) && kit_btn_page() && !ui.rec_armed) {   /* a kit's sound pages: what PRESET does here, then the
                                                      * keys (kit_step_keys: a step held, the knobs lock it); their
                                                      * button held, the keys play */
        if (page_btn_held(PAGE_BTN[page_group(ui.page)].btn)) {
            bpe_cat(t, S_KEYS_PLAY_2);
            return;
        }
        if (kit_step_keys() && ui.in.held) {
            bpe_cat(t, S_KNOBS_SET_LOCKS_PAGE_BUTTON_TO_LATCH);
            return;
        }
        bpe_cat(bpe_cat(t, ui.page == P_FILTER ? S_PRESET_TYPE : ui.page == P_KITF ? S_PRESET_ON_OFF : slot_page(ui.page) ? S_PRESET_EFFECT_2 : S_PRESET_NEXT_KIT), kit_step_keys() ? S_BLACK_CHOOSE_SOUND_WHITE_SET_ITS_STEPS : S_BLACK_CHOOSE_SOUND_KEYS_PLAY);
        return;
    }
    {
        static const struct { uint8_t pg; uint16_t sid; } PF_DIRECT[] = {
            {P_SONG, S_WHITE_ADD_SCENE_PLAY_SONG_OCT_1_16_17_32},
            {P_THROWS, S_KEYS_HOLD_TO_THROW_REC_HOLD_TO_RECORD},
            {P_WEAVE, S_BLACK_CHOOSE_TRACK_TO_WEAVE_IN_WHITE_CHOOSE_ITS_PATTERN},
            {P_MASTER3, S_SEL_SET_PUMP_AND_LEVEL_KEYS_PLAY},
            {P_GLFO, S_BLACK_CHOOSE_TRACKS_WHITE_KIT_SOUND_12_FOR_ALL},
            {P_NOFX, S_KEYS_PLAY_2}, {P_MASTER, S_KEYS_PLAY_2}, {P_MFILT, S_KEYS_PLAY_2}, {P_STATUS, S_KEYS_PLAY_2}, {P_SENDS, S_KEYS_PLAY_2},
        };
        for (uint32_t i = 0; i < sizeof PF_DIRECT / sizeof PF_DIRECT[0]; i++)
            if (PF_DIRECT[i].pg == ui.page &&
                !(ui.page == P_THROWS && trk == AUX_PUNCH && ui.rec_armed)) {   /* (step record: below) */
                bpe_cat(t, PF_DIRECT[i].sid);
                return;
            }
    }
    switch (ui.page) {
    case P_ARRANGE:
        for (int i = 0; i < NKEYS; i++)             /* a kit's black key held: its sounds' mutes on the white keys */
            if (ui.kmode[i] == KM_MUTE && (ui.keys >> i & 1u) && is_drum(ui.knote[i] & 0x7F)) {
                bpe_cat(t, ui.knote[i] & 0x80 ? S_WHITE_MUTE_A_SOUND_LET_GO_WHEN_DONE : S_WHITE_MUTE_A_SOUND_LET_GO_TO_MUTE_THE_KIT);
                return;
            }
        bpe_cat(bpe_cat(t, (proj.rsv[2] & SCENES_AT_END) && !(proj.rsv[3] & SCENES_AT_BARS) ? S_WHITE_CUE_SCENE_AT_T1_END_BLACK_MUTE_ALGO_TRACK_OCT : S_WHITE_CUE_SCENE_TAP_TWICE_TO_JUMP_BLACK_MUTE_ALGO_TRACK_OC), ui.scene_pg ? S_1_16 : S_17_32);          /* (the scenes OCT puts on the keys) */
        break;
    case P_EUC:
        if (!is_seqt(trk) || is_aux(trk))
            bpe_cat(t, S_ALGO_CHOOSE_ANOTHER_TRACK);
        else
            bpe_cat(t, is_drum(trk) ? S_BLACK_CHOOSE_SOUND_KEYS_PLAY : S_KEYS_SET_THE_NOTE);
        break;
    case P_STEPS: case P_BAR:
        if (trk == AUX_WEAVE && steps_page(ui.page))
            bpe_cat(t, ui.wv_step < WV_NSTEP ? S_BLACK_1_10_CHOOSE_TRACKS_WHITE_SET_END : S_WHITE_TAP_TO_ADD_AGAIN_TO_CLEAR);
        else if (!is_seqt(trk))
            bpe_cat(t, S_ALGO_CHOOSE_ANOTHER_TRACK);
        else if (ui.in.ed == ED_CHORD && ui.page == P_STEPS)
            bpe_cat(t, ui.in.chord_pool ? S_KEYS_CHOOSE_NOTES_HOME_DONE : S_KEYS_CHOOSE_CHORD_HOME_DONE);
        else if (ui.in.len_key && (ui.in.held >> (ui.in.len_key - 1) & 1u))
            bpe_cat(t, S_LET_GO_TO_SET_LENGTH_KNOBS_BOTH_STEPS);
        else if (step_held() && ui.in.held_pg)
            bpe_cat(t, S_KNOB_1_NUDGE_SELECT_PAGE_WHITE_LENGTH_OCT_MOVE);
        else if (ui.in.held && is_drum(trk))
            bpe_cat(t, S_OCT_MOVE_BLACK_ADD_SOUND_ARP_TRICKS_EDIT_ENV_FX_LFO_LOCK);
        else if (ui.in.held & (ui.in.held - 1u))
            bpe_cat(t, S_WHITE_ADD_STEPS_ARP_TRICKS_EDIT_ENV_FX_LFO_LOCK_SEQ_NOTES);
        else if (ui.in.held)
            bpe_cat(t, S_OCT_MOVE_WHITE_LENGTH_ARP_TRICKS_EDIT_ENV_FX_LFO_LOCK_SEQ);
        else if (ui.rec_armed)
            bpe_cat(t, S_KEYS_WRITE_OCT_MOVE_REC_OCT_CLEAR_REC_DONE);
        else if (rec_live())
            bpe_cat(t, S_KEYS_RECORD_REC_STOP);
        else if (ui.in.tap_copy)
            bpe_cat(t, S_WHITE_PASTE_SEQ_HOLD_TO_CHOOSE_NOTES);
        else if (ui.btn >> B_SEQ & 1u)
            bpe_cat(t, is_drum(trk) ? S_KEYS_CHOOSE_SOUND : S_KEYS_CHOOSE_NOTES_OCT_SHIFT_OCTAVE);
        else if (steps_page(ui.page) && tp_len(tpat(trk)) > 16)   /* a longer pattern: its other bars (a tester looked
                                                      * in SEL's list for the second) */
            bpe_cat(t, is_drum(trk) ? S_WHITE_STEPS_BLACK_SOUND_OCT_BARS_SEQ_HOLD_TO_CHOOSE_SOUND : S_WHITE_STEPS_OCT_BARS_SEQ_HOLD_TO_CHOOSE_NOTES);
        else if (is_drum(trk))
            bpe_cat(t, S_WHITE_STEPS_BLACK_SOUND_SEQ_HOLD_TO_CHOOSE_SOUND);
        else
            bpe_cat(t, ui.page == P_BAR ? S_WHITE_STEPS_SEQ_HOLD_TO_CHOOSE_NOTES : S_WHITE_STEPS_HOLD_TO_COPY_SEQ_HOLD_TO_CHOOSE_NOTES);
        break;
    case P_MIX:
        for (int i = 0; i < NKEYS; i++)             /* a kit's black key held: its keys' audio on the white keys */
            if (ui.kmode[i] == KM_SOLO && (ui.keys >> i & 1u) && (ui.knote[i] & 0x7F) < NTRK &&
                is_drum(ui.knote[i] & 0x7F)) {
                bpe_cat(t, S_WHITE_MUTE_A_SOUND_LET_GO_WHEN_DONE);
                return;
            }
        bpe_cat(t, S_BLACK_MUTE_SEL_BLACK_WET_ONLY_HOME_BLACK_SOLO);
        break;
    case P_MOD:
        bpe_cat(t, ui.mod_learn ? S_TURN_ANY_KNOB_TO_LEARN_IT_SEL_LANES : mod_none() ? S_KNOB_1_CHOOSE_A_MOD_PATTERN : mod_lane_now() < 0 ? S_SEL_ADD_A_LANE_SEL_THEN_TURN_A_KNOB_TO_LEARN : ui.in.held ? S_KNOB_4_SET_STEP_VALUE_SEL_CLEAR_IT : S_WHITE_ADD_A_VALUE_HOLD_TO_SET_IT_PRESET_SHAPE_OCT_BAR);
        break;
    case P_CHARACTER: case P_INSERT2: case P_FX1: case P_FX2: case P_MASTER2:   /* a slot: the catalog, its extras */
        slot_hint(t);
        break;
    default:
        if (ui.rec_armed)
            bpe_cat(t, S_KEYS_WRITE_OCT_MOVE_REC_OCT_CLEAR_REC_DONE);
        else if (trk == AUX_BRAIN)
            bpe_cat(t, ui.page == P_PLAY ? S_BLACK_ROUTE_TRACK : ui.page == P_SUB ? S_BLACK_CHOOSE_SOURCE : S_KEYS_CHORD);
        else if (trk == AUX_WEAVE)
            bpe_cat(t, S_WHITE_1_10_WEAVE_A_TRACK_REC_RECORD);
        else if (is_aux(trk))
            s_cat(bpe_cat(t, S_KEYS_PLAY_3), TRACK_NAME[ui.last_inst % NTRK]);
        else if (ui.page == P_BAND)                  /* (a kit and a MIDI track: no octave; a kit's white keys do nothing) */
            bpe_cat(t, is_drum(trk) ? S_BLACK_CHOOSE_SOUND : is_midi(trk) ? S_KEYS_PLAY_2 : S_OCT_TRACK_OCTAVE_KEYS_PLAY);
        else if (ui.page >= P_PLAYERS && ui.page <= P_PLAYERS3 && pl_type(trk) == PL_STRUM)
            bpe_cat(t, S_KEY_STRUM_THE_CHORD_KEYS_TOGETHER_SET_CHORD);
        else if (ui.page >= P_PLAYERS && ui.page <= P_PLAYERS3 && pl_type(trk) == PL_ARP)
            bpe_cat(t, S_KEYS_HOLD_NOTES_TO_ARPEGGIATE);
        else if (ui.page >= P_PLAYERS && ui.page <= P_PLAYERS3 && pl_type(trk) == PL_RAND)
            bpe_cat(t, S_HOLD_A_STEP_SEQ_FOR_THE_POOL_WHITE_STEPS_ON_OR_OFF);
        else if (ui.page == P_ENGINE)
            bpe_cat(t, S_PRESET_NEXT_SOUND_EDIT_ALGO_ENGINE);
        else if (ui.page == P_FILTER)
            bpe_cat(t, S_PRESET_FILTER_TYPE_KEYS_PLAY);
        else if (ui.page == P_ENV)
            bpe_cat(t, S_KEYS_PLAY_REC_HOLD_TO_RECORD);
        else if (ui.page == P_LFO)
            bpe_cat(t, S_KEYS_PLAY_REC_HOLD_TO_RECORD);
        else
            bpe_cat(t, S_KEYS_PLAY_REC_HOLD_TO_RECORD);
        break;
    }
}
static void page_footer(char *t)
{
    page_footer_str(t);
    foot_trk(t);
}
static void enc_line(char *t)
{
    int g = page_group(ui.page), n = group_n(g), p = ui.page, trk = sel_trk();
    char *e = t;
    *t = 0;
    if (ui.ask || (lst.open && lst.n) || ui.card || ui.in.ed == ED_TRICK)   /* (a step's tricks: their knobs
                                                  * alone, page_footer) */
        return;
    if (home_held()) {
        bpe_cat(t, pat_len_hint() ? S_SELECT_TEMPO_KNOB_2_FINE_LENGTH
                 : ui.page == P_ARRANGE ? S_SELECT_TEMPO_WHITE_TAPS_TEMPO   /* (Arrange's white keys tap the tempo: the
                                                  * scene cue gives way there, where the keys are scenes anyway) */
                                     : S_SELECT_TEMPO_PRESET_SCENE);
        return;
    }
    if (page_btn_held(B_EDIT) && !is_aux(trk)) {   /* EDIT held: ALGORITHM turns the engine (ui.c; a tester didn't find
                                                      * it, LOOM 6fa858c, 2026-12-04) */
        bpe_cat(t, n > 1 ? S_SELECT_PAGE_ALGO_CHANGE_ENGINE : S_ALGO_CHANGE_ENGINE);
        return;
    }
    if (p == P_ARRANGE)                              /* (ALGO track: with its own hints, page_footer; LOOM ffa84e0) */
        return;
    if (ui.in.ed && !steps_page(p)) {
        bpe_cat(t, S_SELECT_PAGE_ALGO_TRACK_PRESET_SOUND);
        return;
    }
    if (n > 1 && !rec_settings() && p != P_BAND)   /* SELECT names what it turns to where that is the point of the page
                                                  * (Band: its four hints fill the two rows) */
        e = bpe_cat(t, p == P_CHARACTER ? S_SELECT_INSERT_2 : p == P_SENDS || p == P_NOFX ? S_SELECT_THROWS : p == P_ENV ? S_SELECT_FILTER : p == P_LFO ? S_SELECT_MORE_KNOBS : S_SELECT_PAGE);
    if (p != P_ARRANGE && p != P_SONG && (p != P_THROWS || trk == AUX_PUNCH) && (p < P_MASTER || p == P_NOFX))
        e = bpe_cat(e, *t ? S_ALGO_TRACK : S_ALGO_TRACK_2);
    if (p == P_THROWS && !rec_settings())
        e = bpe_cat(e, *t ? S_TOP_KEY_BOTH : S_TOP_KEY_BOTH_2);
    if (p == P_MOD)
        e = bpe_cat(e, *t ? S_ALGO_LANE_TRACK : S_ALGO_NEXT_LANE_OR_TRACK);
    {
        const char *a = p == P_ARRANGE ? "scene" : p == P_SONG ? "slot"
                        : steps_page(p) && is_drum(trk) ? "sound"
                        : steps_page(p) && is_seqt(trk) ? "pattern"
                        : (p == P_ENGINE || p == P_PLAY || p == P_ENV || p == P_ENV2) && is_drum(trk) ? "key"
                        : (p == P_ENGINE && is_fx(trk)) || slot_page(p) ? "effect"
                        : p == P_BAND && !is_midi(trk) ? "sound"
                        : p == P_MIX ? "track" : 0;   /* (Engine, Filter, a slot's: the footer says it too) */
        if (a)
            s_cat(bpe_cat(e, *t ? S_PRESET_2 : S_PRESET_3), a);
    }
}
#define BOT_LH 16
#define BOT_PH 15
#define BOT_PAD 3
#define BOT_PAD_E 5
#define BOT_JOB 3
#define BOT_GAP 10
#define BOT_X 6
#define BOT_W 228
#define BOT_PARTS 8
static const char *const CTL_WORD[] = {"SELECT", "ALGO", "PRESET", "SEL", "HOME", "REC", "PLAY", "OCT", "KEYS", "WHITE",
                                       "BLACK", "SAVE", "EDIT", "SEQ", "ENV", "FX", "LFO", "ARP", "GLO", "KNOBS"};
static int ctl_is(const char *s, uint32_t n)
{
    for (uint32_t i = 0; i < sizeof CTL_WORD / sizeof CTL_WORD[0]; i++) {
        const char *w = CTL_WORD[i];
        uint32_t j = 0;
        while (j < n && w[j] && w[j] == s[j])
            j++;
        if (j == n && !w[j])
            return 1;
    }
    return 0;
}
static uint32_t ctl_len(const char *s)
{
    uint32_t n = 0, a = 0;
    if (s[0] == 'O' && s[1] == 'C' && s[2] == 'T' && (s[3] == '+' || s[3] == '-') && (s[4] == ' ' || !s[4]))
        return 4;                                    /* "OCT+ rest": one control, its sign part of the name */
    if (s[0] == 'T' && s[1] == 'O' && s[2] == 'P' && s[3] == ' ' && s[4] == 'K')
        return 7;                                    /* "TOP KEY both" (Throws) */
    for (;; n++)
        if (s[n] == '+' || s[n] == ' ' || !s[n]) {
            if (n == a || !ctl_is(s + a, n - a))
                return 0;
            if (s[n] != '+')
                return n;
            a = n + 1;
        }
}
static int s_has_q(const char *s)                   /* a label with a Q: its tail needs the pixel below */
{
    for (; *s; s++)
        if (*s == 'Q')
            return 1;
    return 0;
}
static int32_t bot_part(int32_t x, int32_t y, const char *s, uint32_t n, const felucca_font_t *job, int draw)
{
    char b[48];
    uint32_t c = ctl_len(s), a = 0, i;
    int32_t x0 = x;
    if (c > n)
        c = 0;
    for (i = 0; c && i <= c; i++)
        if (i == c || (s[i] == '+' && !(i == 3 && s[0] == 'O'))) {     /* ("OCT+": its sign is part of the name) */
            uint32_t k;
            int32_t w;
            for (k = 0; k < i - a && k < sizeof b - 1u; k++)
                b[k] = s[a + k];
            b[k] = 0;
            int enc = s_eq(b, "SELECT") || s_eq(b, "ALGO") || s_eq(b, "PRESET") || s_eq(b, "KNOBS");
            int32_t pad = enc ? BOT_PAD_E : BOT_PAD;
            w = text_w(&FONT_XS, b) + 2 * pad;
            if (draw) {
                ui_r(x, y, w, HRC(BOT_PH, enc ? 7 : 2, CK_TEXT));
                ui_r(x + 1, y + 1, w - 2, HRC(BOT_PH - 2, enc ? 6 : 1, CK_BG));
                ui_t(x + pad, cap_y(y, BOT_PH, &FONT_XS) - (s_has_q(b) ? 1 : 0), b, FSPEC(FT_XS, AL_L, CK_TEXT));   /* (Q's tail) */
            }
            x += w;
            if (i < c) {
                if (draw)
                    ui_tb(x + 2, cap_y(y, BOT_PH, &FONT_XS), S_LIT_5, FSPEC(FT_XS, AL_L, CK_TEXT));
                x += text_w(&FONT_XS, "+") + 4;
            }
            a = i + 1;
        }
    if (c) {
        c++;
        if (c >= n)
            return x - x0;
        x += BOT_JOB;
    }
    const char *pill = c && n >= 12 && keys_play(s, n) && s[9] == ' ' ? s + 10 : 0;   /* "KEYS play T3": the track in its pill */
    const uint32_t pn = pill ? n - 10 : 0;
    if (pill)
        n = 10;
    for (i = 0; c + i < n && i < sizeof b - 1u; i++)
        b[i] = s[c + i];
    b[i] = 0;
    if (draw)
        cv_text(x, cap_y(y, BOT_PH, job), job, b, c ? K_TEXT : K_DIM);
    x += text_w(job, b);
    if (pill) {
        char tn[8];
        for (i = 0; i < pn && i < sizeof tn - 1u; i++)
            tn[i] = pill[i];
        tn[i] = 0;
        const int32_t w = text_w(&FONT_XS, tn) + 8;
        if (draw) {
            cv_round(x, y, w, BOT_PH, BOT_PH / 2, trk_ink(pn == 2 ? tn[1] - '1' : NTRK));   /* (T1-T8, else COND, THROW, WEAVE) */
            ui_t(x + 4, cap_y(y, BOT_PH, &FONT_XS), tn, FSPEC(FT_XS, AL_L, CK_BG));
        }
        x += w;
    }
    return x - x0;
}
static int ne0(const char *e)
{
    int n = *e != 0;
    for (; *e; e++)
        n += *e == '|';
    return n;
}
typedef struct { const char *s[BOT_PARTS]; uint32_t n[BOT_PARTS]; int32_t w[BOT_PARTS]; int cnt; } bot_t;
static void bot_split(bot_t *p, const char *t, const felucca_font_t *job)
{
    while (*t && p->cnt < BOT_PARTS) {
        uint32_t n = 0;
        while (t[n] && t[n] != '|')
            n++;
        p->s[p->cnt] = t;
        p->n[p->cnt] = n;
        p->w[p->cnt] = bot_part(0, 0, t, n, job, 0);
        p->cnt++;
        t += n;
        if (*t)
            t++;
    }
}
static int32_t bot_w(const bot_t *p, int a, int b)
{
    int32_t w = 0;
    for (int i = a; i < b; i++)
        w += p->w[i] + (i > a ? BOT_GAP : 0);
    return w;
}
static void bot_line(const bot_t *p, int a, int b, int32_t y, const felucca_font_t *job)
{
    int32_t tw = 0, gap = 0, x = BOT_X;
    for (int i = a; i < b; i++)
        tw += p->w[i];
    if (b - a > 1) {
        gap = (BOT_W - tw) / (b - a - 1);
        gap = gap > 28 ? 28 : gap;
    }
    for (int i = a; i < b; i++)
        x += bot_part(x, y, p->s[i], p->n[i], job, 1) + gap;
}
static void draw_footer_as(void);
static void draw_footer(void) { draw_footer_as(); }   /* (large type's swap gone: rated-320) */
static void draw_footer_as(void)
{
    char t[80], e[64];
    int list = lst.open && !ui.card, ne = 0, split = -1, k;
    const felucca_font_t *job = &FONT_S;
    bot_t p;
    uint32_t h = hash_u(2166136261u, (uint32_t)list);
    page_footer(t);
    enc_line(e);
    if (list || (ui.in.ed == ED_LOCK && !home_held()))  /* the lock footer already includes SELECT page */
        *e = 0;
    h = hash_s(h, t);
    h = hash_s(h ^ 0x80u, e);
    if (h == ui.sig[4])
        return;
    ui.sig[4] = h;
    if (ENC_Y == FOOT_Y && !list) {                  /* one row (large type, Steps): the page's own hints, the
                                                      * encoders' and "hold a button" in the cards */
        char *c, *o;
        for (c = o = t; *c; ) {                      /* (the footer's parts without "hold a button for help") */
            char *e2 = c;
            while (*e2 && *e2 != '|')
                e2++;
            if (!(e2 - c == 22 && c[0] == 'h' && c[5] == 'a' && c[7] == 'b')) {
                if (o != t)
                    *o++ = '|';
                while (c < e2)
                    *o++ = *c++;
            }
            c = *e2 ? e2 + 1 : e2;
        }
        *o = 0;
        for (int f = 0; f < 2; f++) {
            job = f ? &FONT_XS : &FONT_S;
            memset(&p, 0, sizeof p);
            bot_split(&p, t, job);
            if (bot_w(&p, 0, p.cnt) <= BOT_W)
                break;
        }
        while (p.cnt > 1 && bot_w(&p, 0, p.cnt) > BOT_W)
            p.cnt--;                                 /* (the rest: hold a button) */
        cv_begin(240, BOT_LH, K_BG);
        bot_line(&p, 0, p.cnt, 0, job);
        cv_blit(0, FOOT_Y);
        return;
    }
    for (int f = 0; f < 2 && split < 0; f++)
        for (int drop = 0; drop <= ne0(e) && split < 0; drop++) {
            job = f ? &FONT_XS : &FONT_S;
            memset(&p, 0, sizeof p);
            bot_split(&p, e, job);
            p.cnt -= drop;
            ne = p.cnt;
            bot_split(&p, t, job);
            if (bot_w(&p, 0, p.cnt) <= BOT_W)
                split = 0;
            else if (!list)
                for (int d = 0; d < p.cnt && split < 0; d++)
                    for (int sg = -1; sg <= 1 && split < 0; sg += 2) {
                        k = ne + sg * d;
                        if (k > 0 && k < p.cnt && bot_w(&p, 0, k) <= BOT_W && bot_w(&p, k, p.cnt) <= BOT_W)
                            split = k;
                    }
        }
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    if (split < 0 || job != &FONT_S) {
        printf("  FAIL bottom lines too wide: %s / %s\n", e, t);
        msg_too_wide++;
    }
#endif
    if (split < 0)
        split = p.cnt > 1 ? ne > 0 && ne < p.cnt ? ne : 1 : 0;
    if (list) {
        cv_begin(240, BOT_LH, K_BG);
        bot_line(&p, 0, p.cnt, 0, job);
        cv_blit(0, FOOT_Y);
        return;
    }
    cv_begin(240, 2 * BOT_LH, K_BG);
    if (!split)
        bot_line(&p, 0, p.cnt, BOT_LH / 2, job);
    else {
        bot_line(&p, 0, split, 0, job);
        bot_line(&p, split, p.cnt, BOT_LH, job);
    }
    cv_blit(0, ENC_Y);
}

/* the help cards: a button held alone for a second says what it does on this page */
#define PG(p) (1ull << (p))                          /* (more than 32 pages: 64 bits) */
_Static_assert(NPAGES <= 64, "PG: a page's bit in a 64-bit mask");
#define PG_ANY (~0ull)
#define PG_STEPS (PG(P_STEPS) | PG(P_BAR))
#define PG_SOUND (PG(P_ENGINE) | PG(P_PLAY) | PG(P_PLAY2) | PG(P_SUB) | PG(P_ENV) | PG(P_ENV2) | PG(P_KITF) | PG(P_FILTER) | \
                  PG(P_MENV1) | PG(P_MENV2) | \
                  PG(P_CHARACTER) | PG(P_LFO) | PG(P_LFO2))
#if 0 /* CARD rows: {button, pages, title, line 1, line 2 or 0}; tools/gen_cards.py packs their text into cards.h */
    {B_SEQ, PG(P_MOD), "MOD lanes", "Each lane moves a knob over the pattern's steps. Tap a step for",
     "a value, or hold it and turn KNOB 4. SEL adds lanes, ALGO switches."},
    {B_SEQ, PG(P_STEPS), "Chord", "Hold a melodic step and tap SEQ. Release the step.",
     "Play a chord or pick pool notes. HOME ends the edit."},
    {B_SEQ, PG(P_EUC), "Euclid", "Spreads pulses evenly across your pattern.", "PULSES adds hits. OFFSET moves them."},
    {B_SEQ, PG_ANY, "Steps", "The white keys are the bar's 16 steps. Hold SEQ and play notes,",
     "then press steps to write them. Hold several to edit them all."},
    {B_EDIT, PG_STEPS, "Lock", "Hold a step and press EDIT, ENV, FX or LFO to edit that step.",
     "Let go. Turn to lock, SEL + knob to clear. HOME ends edits."},
    {B_EDIT, PG_ANY, "Engine", "PRESET picks sounds. Kit: step then EDIT latches locks.",
     "Hold EDIT to play the keys. Turn ALGORITHM to change the engine."},
    {B_ENV, PG(P_MENV1) | PG(P_MENV2), "Mod env", "It moves one knob of the sound from each note's start.",
     "Press SEL for its target, sustain and loop."},
    {B_ENV, PG_ANY, "Envelopes", "Shapes each note: amp, filter and two mod envelopes.",
     "PRESET changes the filter type."},
    {B_FX, PG_ANY, "Effects", "Two inserts, the sends and the throws. Keys play throws.",
     "Press PRESET for the effect, SEL for its extras."},
    {B_LFO, PG_ANY, "LFO", "Turn KNOB 1 for the type and the others to shape it.", "Turn SELECT for two more knobs."},
    {B_ARP, PG_STEPS, "Tricks", "Hold a step, tap ARP and let go. HOME ends edits.",
     "KNOBS 1 3 tricks, 2 4 values. SELECT: its player."},
    {B_ARP, PG_ANY, "Players", "Plays the notes you hold as an arp, a strum, held or at random.",
     "Random: tap steps on or off. Hold one and press SEQ for the pool."},
    {B_GLO, PG(P_MFILT), "Master filter", "KNOB 1 for drums, KNOB 2 for melodic, KNOB 3 for the mix.",
     "Left is low-pass, right high-pass. KNOB 4 sets resonance."},
    {B_GLO, ~PG(P_MIX), "Mutes", "Hold GLO: tap black keys to mute tracks. Add HOME to solo one.",
     "Hold a kit's and press white keys to mute its sounds."},
    {B_GLO, PG_ANY, "Mix", "Black keys mute. Hold SEL for wet only, HOME to solo.",
     "Kit key held: white mutes sounds. SELECT: FX, master, Setup."},
    {B_HOME, PG_ANY, "Arrange", "Press white keys for scenes and black keys to mute tracks.",
     "Close lists and edits with HOME. Hold it as a shift key."},
    {B_SEL, PG_STEPS, "Steps", "Tap SEL for a list. In locks, release the steps,",
     "then hold SEL and turn a knob to clear its lock."},
    {B_SEL, PG_SOUND | PG(P_INSERT2) | PG(P_SENDS), "Clear", "SEL + knob clears its pattern automation.",
     "In locks, let go first. Only selected steps clear."},
    {B_SEL, PG_ANY, "Lists", "Actions come first, then knobs. Press SEL to run an action.",
     "Turn SELECT to move and ALGORITHM to change a value."},
    {B_SAVE, PG_STEPS, "Save", "Tap to save. The step list has CLEAR LOCKS.",
     "Hold SAVE and press white key 1 to 8 to save to that slot."},
    {B_SAVE, PG_SOUND, "Save", "Tap to save the project.",
     "Hold SAVE and press a white key to save the sound as a preset."},
    {B_SAVE, PG_ANY, "Save", "Tap to save now.", "Hold SAVE and press white key 1 to 8 to save to that slot."},
    {B_REC, PG_ANY, "Recording", "While playing, tap REC to record. Tap again to stop.",
     "Stopped: tap REC to write steps, or hold it to set up recording."},
    {B_PLAY, PG(P_SONG), "Play", "Press to play the song from the chosen slot. Press again to stop.", "Hold SEQ and press PLAY to loop the change into the slot."},
    {B_PLAY, PG_ANY, "Play", "Press to start or stop. Press twice quickly to play from the top.", "Hold GLO and PLAY: the song from its start."},
    {B_OCTDN, PG_STEPS, "Bar", "Goes to the previous bar. Hold a step and tap to move it back.",
     "In step record, press to go back."},
    {B_OCTUP, PG_STEPS, "Bar", "Goes to the next bar. Hold a step and tap to move it on.",
     "In step record, press to go forward."},
    {B_OCTDN, PG(P_BAND), "Track octave", "Press to move a synth track's notes an octave, two at most.",
     "Hold SEQ for the keyboard's octave, GLO to undo and redo."},
    {B_OCTUP, PG(P_BAND), "Track octave", "Press to move a synth track's notes an octave, two at most.",
     "Hold SEQ for the keyboard's octave, GLO to undo and redo."},
    {B_OCTDN, PG_ANY, "Octave", "Press to move the keys down an octave.", "Hold GLO and press it to undo."},
    {B_OCTUP, PG_ANY, "Octave", "Press to move the keys up an octave.", "Hold GLO and press it to redo."},
#endif /* CARD rows */
#define LOOM_CARDS_TABLE
#include "cards.h"
#undef LOOM_CARDS_TABLE
#define NCARDS (sizeof CARD / sizeof CARD[0])
/* Unpack help card i's title, l1, and optional l2 (NULL when empty) into caller-owned buf[CARD_BUF_MAX]. */
static void card_unpack(int i, char *buf, const char **title, const char **l1, const char **l2)
{
    const uint8_t *src = BPE_TEXT + CARD[i].off;
    char *p = buf;
    *title = p;
    p = bpe_next(p, CARD_BUF_MAX, &src) + 1;
    *l1 = p;
    p = bpe_next(p, (uint32_t)(buf + CARD_BUF_MAX - p), &src) + 1;
    *l2 = p;
    bpe_next(p, (uint32_t)(buf + CARD_BUF_MAX - p), &src);
    if (!(*l2)[0])
        *l2 = 0;
}
static int card_find(int btn)
{
    for (uint32_t i = 0; i < NCARDS; i++)
        if (CARD[i].btn == btn && (CARD[i].pages >> ui.page & 1u))
            return (int)i;
    return -1;
}
/* a card's band: the main band (large type: down to the hints, over the tag and the knobs), its lines' pitch */
#define CARD_H (LARGE ? ENC_Y - MAIN_Y : MAIN_H)
#define CARD_LH (LARGE ? FONT_S.h + 1 : 17)
/* where a card's text ends (the box's top in *top): both lines wrapped at 200 px */
static int32_t card_end_text(const char *l1, const char *l2, int32_t *top)
{
    int32_t n = wrap_do(0, 0, 200, &FONT_S, l1, 0, 0) / CARD_LH +
                (l2 ? wrap_do(0, 0, 200, &FONT_S, l2, 0, 0) / CARD_LH : 0);
    int32_t bh = 42 + (n - 1) * CARD_LH + (l2 ? 4 : 0), t = 4 + (CARD_H - 8 - bh) / 2;
    if (t < 10)
        t = 10;
    *top = t;
    return t + 30 + n * CARD_LH + (l2 ? 4 : 0);
}
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
static void cards_audit(void)                  /* every card on every page it is shown: its text fits the box */
{
    char buf[CARD_BUF_MAX];
    const char *title, *l1, *l2;
    for (uint32_t i = 0; i < NCARDS; i++) {
        int32_t top;
        card_unpack((int)i, buf, &title, &l1, &l2);
        {                                       /* (the packed text unpacks to the rows' own: gen_cards.py) */
            const char *ss[3] = {title, l1, l2};
            for (int f = 0; f < 3; f++) {
                const char *sf = ss[f], *w = CARD_PLAIN[i][f];
                if (!sf != !w || (sf && strcmp(sf, w))) {
                    printf("  FAIL card %u's string %d unpacks as \"%s\", not \"%s\"\n", (unsigned)i, f,
                           sf ? sf : "(none)", w ? w : "(none)");
                    msg_too_wide++;
                }
            }
        }
        if (card_end_text(l1, l2, &top) - 1 > CARD_H - 4) {
            printf("  FAIL card too long: %s (%s)\n", title, l1);
            msg_too_wide++;
        }
    }
}
#endif
static void card_paint(int i);
static void draw_card(void)
{
    int i = card_find(ui.card - 1);
    uint32_t h = hash_u(hash_u(2166136261u, 0xCAu), ui.card + ((uint32_t)ui.page << 8));
    if (h == ui.sig[1])
        return;
    ui.sig[1] = h;
    if (LARGE)
        ui.sig[2] = ui.sig[3] = 0;                   /* (the tag and the knobs under it: drawn again after it) */
    cv_begin(240, (uint32_t)CARD_H, K_BG);           /* (local fork: in bands, large type's taller one too; upstream: in two goes) */
    card_paint(i);
    cv_blit(0, MAIN_Y);
}
static void card_paint(int i)
{
    int32_t x, y;
    char buf[CARD_BUF_MAX];
    const char *title = 0, *l1 = 0, *l2 = 0;
    ui_r(8, 4, 224, HRC(CARD_H - 8, 8, CK_PANEL));
    {
        int32_t top = 4 + (CARD_H - 8 - 20) / 2;
        if (i >= 0) {
            card_unpack(i, buf, &title, &l1, &l2);
            card_end_text(l1, l2, &top);
        } else if (top < 10)
            top = 10;
        x = pill_o(18, top, 0, BTN_LABEL[(ui.card - 1) % NB], K_TEXT, K_TEXT);
        y = top + 30;
    }
    if (i >= 0) {
        ui_t(x + 10, cap_y(y - 30, 20, &FONT_B), title, FSPEC(FT_B, AL_L, CK_TEXT));
        ui_r(18, y - 6, 204, HRC(1, 0, CK_DIM));
        y = wrap(20, y, 200, &FONT_S, l1, K_TEXT);
        if (l2)
            y = wrap(20, y + 4, 200, &FONT_S, l2, K_DIM);
    }
}

/* ------------------------------------------------------------- lists --- */
static const char *row_name(int i, char *buf)
{
    return lst.row[i].bpe ? bpe_str(lst.row[i].u.off, buf) : lst.row[i].u.name;
}
/* 4-arg core row builder (fits r0..r3): offs = name_off | (val_off << 16) (BPE_PTR -> use ptr), ki = kind | (id << 8). */
static __attribute__((noinline)) void list_add_raw(const char *name, const char *val, uint32_t offs, uint32_t ki)
{
    uint16_t no = (uint16_t)offs, vo = (uint16_t)(offs >> 16);
    if (lst.n >= LIST_ROWS)
        return;
    if (no != BPE_PTR) {
        lst.row[lst.n].u.off = no;
        lst.row[lst.n].bpe = 1;
    } else {
        lst.row[lst.n].u.name = name;
        lst.row[lst.n].bpe = 0;
    }
    lst.row[lst.n].val[0] = 0;
    if (vo == BPE_NULL)
        ;
    else if (vo != BPE_PTR)
        bpe_cat_n(lst.row[lst.n].val, vo, sizeof lst.row[0].val);
    else if (val)
        for (int i = 0; i < (int)sizeof lst.row[0].val - 1 && val[i]; i++)
            lst.row[lst.n].val[i] = val[i], lst.row[lst.n].val[i + 1] = 0;
    lst.row[lst.n].kind = (uint8_t)ki;
    lst.row[lst.n].id = (uint8_t)(ki >> 8);
    lst.row[lst.n].off = 0;
    lst.row[lst.n].note = 0;
    lst.n++;
}
static void list_add(const char *name, const char *val, int kind, int id)
{
    list_add_raw(name, val, BPE_PTR | ((uint32_t)BPE_PTR << 16), (uint32_t)kind | ((uint32_t)id << 8));
}
static void list_add_b(uint16_t off, const char *val, int kind, int id)
{
    list_add_raw(0, val, (uint32_t)off | ((uint32_t)BPE_PTR << 16), (uint32_t)kind | ((uint32_t)id << 8));
}
static void list_add_bb(uint16_t off, uint16_t voff, int kind, int id)
{
    list_add_raw(0, 0, (uint32_t)off | ((uint32_t)voff << 16), (uint32_t)kind | ((uint32_t)id << 8));
}
/* Rows with a standard action label share the lookup and append code. */
__attribute__((noinline)) static void list_named(int action, const char *value, int kind)
{
    list_add_b(ACTION_NAME_OFF[action], value, kind, action);
}
__attribute__((noinline)) static void list_named_b(int action, uint16_t voff, int kind)
{
    list_add_bb(ACTION_NAME_OFF[action], voff, kind, action);
}
static void list_off(void) { if (lst.n) lst.row[lst.n - 1].off = 1; }   /* the row just added: there, not usable now */
static void list_menu(const char *name, const char *val, int sm) { list_add(name, val, LK_MENU, sm); }
static const char *list_title(void)               /* the header's name for the list open (and the reader's) */
{
    if (lst.bt)
        return lst.bt == 1 ? "Audio devices" : "MIDI devices";
    if (lst.sub >= SM_PAGE)
        return page_name_of(lst.sub - SM_PAGE, sel_trk());
    if (lst.sub)
        return SM_NAME[lst.sub];
    return page_name_of(ui.page, sel_trk());
}
static void list_actions(const uint8_t *actions)
{
    for (; *actions != UINT8_MAX; actions++)
        list_named(*actions, 0, LK_ACTION);
}
/* the bit-flag settings (proj.rsv[rsv]): their rows for list_settings/list_home and their turns (ui.c list_change_do).
 * inv: a set bit means off; off_s/on_s: the row's words in the cold string pool */
typedef struct { uint8_t id, rsv, bit, inv; uint16_t off_s, on_s; } bit_set_t;
static const bit_set_t BIT_SET[] = {
    {A_CC_OUT,     2, CC_OUT_OFF,    1, S_OFF, S_ON},
    {A_SCENES_OUT, 2, SCENES_OUT,    0, S_OFF, S_ON},
    {A_CC_IN,      3, CC_IN_ENDLESS, 0, S_ABSOLUTE, S_RELATIVE},
    {A_OTHER_CH,   3, OTHER_CH_OFF,  0, S_PLAY_SELECTED, S_IGNORE},
    {A_MOD_VIEW,   3, MOD_VIEW_OFF,  1, S_OFF, S_ON},
    {A_AUTOSAVE,   2, AUTOSAVE_OFF,  1, S_OFF, S_ON},
    {A_LOOP_FREE,  2, LOOP_FREE,     0, S_BACK_IN_TIME, S_WHERE_IT_LEFT},
};
/* SWITCH SCENES AT: when a scene's key lands (engine.h SCENE_*), in the list's order: next bar, 2 bars, 4 bars, T1 end */
static const uint8_t SCENE_AT[4] = {SCENE_BAR, SCENE_BARS2, SCENE_BARS4, SCENE_END};
static int scene_at(void)
{
    const int end = (proj.rsv[2] & SCENES_AT_END) != 0;
    return proj.rsv[3] & SCENES_AT_BARS ? 1 + end : end ? 3 : 0;
}
static uint16_t scene_at_name(int when)              /* on Arrange and as a key is pressed */
{
    return when == SCENE_END ? S_AT_T1_END : when == SCENE_BARS4 ? S_4_BARS : when == SCENE_BARS2 ? S_2_BARS : S_NEXT_BAR;
}
static __attribute__((noinline)) void list_bit_sets(int from, int n)
{
    for (int i = from; i < from + n; i++) {
        const bit_set_t *b = &BIT_SET[i];
        const int on = ((proj.rsv[b->rsv] & b->bit) != 0) ^ b->inv;
        list_named_b(b->id, on ? b->on_s : b->off_s, LK_PICK);
    }
}
static void proj_slot_text(int slot, char *t)     /* "Proj 2", "Proj 3 (open)", "Proj 1 (empty)": a project is its slot
                                                   * (no names) */
{
    char *e = num_s((uint32_t)slot + 1u, bpe_cat(t, S_PROJECT_2));
    if (slot == proj_slot)
        bpe_cat(e, S_OPEN);
    else if (!project_exists(slot))
        bpe_cat(e, S_EMPTY_2);
}
/* the kits (a kit track's SELECT list): the factory kits (project.c NFKITS, kit_name: Loom, then tools/gen_kits.py's),
 * then the user's (project.c user_kit_name) */
#define NKITS (NFKITS + NUSER_KITS)
static void kit_label(int k, char *t)              /* "Loom", "K2 deep", "K3 (empty)" */
{
    if (k < NFKITS) {
        s_cat(t, kit_name(k));
        return;
    }
    k -= NFKITS;
    t = num_s((uint32_t)k + 1u, bpe_cat(t, S_K));
    if (user_kit_name[k][0])
        s_cat(bpe_cat(t, S_LIT), user_kit_name[k]);
    else
        bpe_cat(t, S_EMPTY_2);
}
static void list_midi_ch(int trk)                  /* the track's MIDI channel: its notes and CCs out, and in */
{
    char v[4];
    num_s((uint32_t)tp_midi_ch(proj.trk[trk].par, trk) + 1u, v);
    list_named(A_MIDI_CH, v, LK_PICK);
}
static void list_midi_out(int trk)                 /* the track's notes out, on its channel (with Setup's NOTES) */
{
    list_named_b(A_MIDI_OUT, proj.trk[trk].par[TP_CHAN] & 1u ? S_ON : S_OFF, LK_PICK);
    list_midi_ch(trk);
}
static void list_clip_step(void)                   /* a held step's list, after its notes: clear it, copy it, paste a
                                                    * step, its locks cleared */
{
    static const uint8_t A0[] = {A_CLEAR_STEP, A_COPY_STEP, UINT8_MAX};
    static const uint8_t AP[2] = {A_PASTE_STEP, A_PASTE_LOCKS};
    const int ok = clip_ok && clip_kind == CK_STEP;
    list_actions(A0);
    for (int i = 0; i < 2; i++) {
        list_named_b(AP[i], ok ? BPE_NULL : S_NO_COPY, LK_ACTION);
        if (!ok)
            list_off();
    }
    list_named(A_CLEAR_STEP_LOCKS, 0, LK_ACTION);
}
/* the Bluetooth lists (GLO's AUDIO DEVICE and MIDI DEVICE, SEL): a first line that says what to do, then the
 * devices (audio: the remembered ones first), each labelled */
static char bt_note[32];
static void list_note(uint16_t off)              /* (BPE_NULL: none yet) */
{
    bt_note[0] = 0;
    if (off != BPE_NULL)
        bpe_cat_n(bt_note, off, sizeof bt_note);
    list_add(bt_note, 0, LK_NOTE, 0);
}
static void list_bt_audio(void)
{
    int st = BTA(state)(), n = 0, i, k, look = st == PLAT_BTA_SCANNING || audio_blk_owner() != 1;   /* (or the radio not yet Bluetooth's) */
    list_note(BPE_NULL);
    for (i = 0; n < BT_ROWS && BTA(known)(i, bt_nm[n]); i++, n++) {
        bt_ix[n] = (uint8_t)(0x80 | i);
        list_add(bt_nm[n], i == bt.cur && st != PLAT_BTA_OFF && st != PLAT_BTA_SCANNING && st != PLAT_BTA_NONE &&
                           st != PLAT_BTA_FOUND ? bt_state_word(st) : "paired", LK_ACTION, A_BT_DEV);
    }
    k = n;
    for (i = 0; n < BT_ROWS && BTA(found)(i, bt_nm[n]); i++) {
        int seen = 0;
        for (int j = 0; j < k; j++)                  /* (a remembered one found again: its row already) */
            seen |= s_eq(bt_nm[j], bt_nm[n]);
        if (seen)
            continue;
        bt_ix[n] = (uint8_t)i;
        list_add(bt_nm[n++], "new", LK_ACTION, A_BT_DEV);
    }
    bpe_cat(bt_note, look ? n ? S_CHOOSE_ONE_AND_PRESS_SEL : S_LOOKING_FOR_DEVICES : n ? S_CHOOSE_ONE_AND_PRESS_SEL : S_NONE_FOUND_TURN_ON_PAIRING);
    list_named(A_BT_LOOK, look ? "looking" : "", LK_ACTION);
    if (k) {
        char nm[17];
        if (ui.pick_bt >= k)
            ui.pick_bt = 0;
        BTA(known)(ui.pick_bt, nm);
        list_named(A_BT_FORGET, nm, LK_PICK);
    }
}
static void list_bt_dev(void)
{
    int n;
    if (btdev_busy()) {
        list_note(btdev_ready() ? S_PRESS_SEL_TO_DISCONNECT : S_CONNECTING_2);
        list_named(A_BT_DISCONNECT, btdev_name(), LK_ACTION);
        return;
    }
    list_note(BPE_NULL);
    for (n = 0; n < BT_ROWS && btdev_found(n, bt_nm[n], 0); n++)
        list_add(bt_nm[n], "found", LK_ACTION, A_BT_DEV);
    bpe_cat(bt_note, n ? S_CHOOSE_ONE_AND_PRESS_SEL : plat_ms() - bt.t0 < 8000u ? S_LOOKING_FOR_MIDI_DEVICES : S_NONE_FOUND_YET_IS_IT_ON);
}
/* the first empty pattern of a track (its steps all empty), not the one shown; -1 none */
/* (ours) the pattern a track's weave takes its B from, when that is the track's own (WITH its own track): KEEP AS PATTERN
 * must not write into it while it weaves; -1 otherwise */
static int weave_own_b(int trk) { return wv_from(trk) == trk + 1 ? wv_pat(trk) : -1; }
static int pat_first_empty(int trk, int skip)   /* skip: a pattern it may not name (-1 none) */
{
    for (int p = 0; p < NPATT; p++) {
        int empty = p != cur_pat(trk) && p != skip &&
                    lfind(trk, p, LANE_EUC, 0) < 0;   /* (ours) a Euclid is the pattern's content: COPY TO
                                                                     * EMPTY would clear it, KEEP WEAVE play it under the weave */
        for (int i = 0; i < NSTEP && empty; i++)
            empty = step_empty(pst(&pats.pat[trk][p], i));
        if (empty)
            return p;
    }
    return -1;
}
static void list_head(const char *t) { list_add(t, 0, LK_HEAD, 0); }   /* (a plain string: the reader keeps its
                                                  * pointer, ui.c list_sec, so never a packed one) */
/* SEL on the LFO's TARGET: every target the track has, in groups, the one in use marked (ui.c list_sel) */
__attribute__((noinline)) static void list_lfo_targets(int trk)
{
    const uint8_t *par = proj.trk[trk].par;
    static const char *const G[4] = {0, "envelope", "filter", "sound"};
    int m, x, was = -1;
    for (int i = 0; i < NLFO_TARGET; i++) {
        const char *nm = lfo_target_at(par, i, &m, &x);
        const int g = m == LD_AMP && x > 2 ? 4 + (x > 5) : m;
        if (!nm)
            continue;
        if (g != was && !is_midi(trk))
            list_head(g == 4 ? "insert 1" : g == 5 ? "insert 2" : G[g] ? G[g] : EG_NAME[par[TP_ENGINE] % NENGINE]);
        was = g;
        list_add(nm, x == par[TP_LX] && (is_midi(trk) || m == (par[TP_LDEST] & 3)) ? "in use" : 0, LK_ACTION, A_EFFECT);
    }
}
static void list_page_knobs(int p, uint32_t mask)  /* page P's knobs (bit i: knob i) not listed yet */
{
    knob_t k[4];
    uint8_t keep = ui.page;
    ui.page = (uint8_t)p;
    page_knobs(k);
    ui.page = keep;
    for (int i = 0; i < 4; i++) {
        int seen = 0;
        if (!(mask >> i & 1u) || !k[i].name)
            continue;
        for (int j = 0; j < lst.n; j++)          /* (a knob twice on a page, or on Steps and Bar: GROOVE; on two
                                                  * pages of one name, two things: the filter envelope's attack) */
        { char rb[BPE_STR_MAX + 1];
            seen |= lst.row[j].kind == LK_KNOB && ((lst.row[j].id >> 2) == p || (steps_page(lst.row[j].id >> 2) &&
                    steps_page(p))) && s_eq(row_name(j, rb), k[i].name) && s_eq(lst.row[j].val, k[i].val); }
        if (!seen)
            list_add(k[i].name, k[i].val, LK_KNOB, p << 2 | i);
    }
}
/* a slot's value pr past its page's knobs (a track's values par; none: "-"), its name in capitals: its list row */
static void list_slot_row(const uint8_t *par, int pr, char *nm, int act)
{
    const tp_info_t *in = tp_info_par(pr, par);
    char num[16], unit[6], vt[16];
    if (in->name[0] == '-')
        return;
    for (int c = 0; c < 11 && in->name[c]; c++)
        nm[c] = (char)(in->name[c] >= 'a' && in->name[c] <= 'z' ? in->name[c] - 32 : in->name[c]), nm[c + 1] = 0;
    tp_text_par(pr, par[pr], par, num, unit);
    vt[0] = 0;
    s_cat(unit[0] ? s_cat(s_cat(vt, num), unit[0] == '%' ? "" : " ") : s_cat(vt, num), unit);
    list_add(nm, vt, LK_PICK, act);
}
static void list_page_section(int p)              /* a page's knobs under its name (none new: no name) */
{
    int n = lst.n;
    list_head(page_name_of(p, sel_trk()));
    list_page_knobs(p, 15u);
    if (lst.n == n + 1)
        lst.n = (uint8_t)n;
}
static const uint8_t ME_ROW[3] = {ME_TGT, ME_S, ME_LOOP};   /* a mod envelope's SEL rows (A_ME_TGT1 ..: three each) */
static void list_menv(int e)                     /* mod envelope e's rows: TARGET, SUSTAIN, LOOP */
{
    static char nm[3][12];
    for (int r = 0; r < 3; r++)
        list_slot_row(proj.trk[sel_trk()].par, TP_ME(e, ME_ROW[r]), nm[r], A_ME_TGT1 + e * 3 + r);
}
static int pick_amount(int v) { return v ? v : 1; }   /* SHIFT NOTES', ROTATE's amount (never 0) */
/* the MOD page's list, in sections: "lanes" (each its target, glide or step; SEL picks it), "this lane: N, target"
 * (GLIDE / STEP; its target: TRACK, PAGE and KNOB, ALGORITHM moves the lane there at once, its steps and values kept;
 * LEARN: the next knob turned by hand; REMOVE, CLEAR), "new lane" (TRACK, PAGE and KNOB: ALGORITHM; ADD LANE; LEARN:
 * the next knob turned by hand). The scene's MOD pattern "-": a note */
static const char *const MOD_ROW[NMODL] = {"LANE 1", "LANE 2", "LANE 3", "LANE 4", "LANE 5", "LANE 6", "LANE 7", "LANE 8"};
static void list_mod_target(int tg, int p, int ida)   /* TRACK, PAGE, KNOB of target (tg, p): ids ida, + 1, + 2 */
{
    char t[24];
    int pg = -1, pi;
    if (p >= 0 && ida == A_MOD_TTRK)
        mod_locate(tg, p, &pi, &pg);
    else if (ida == A_MOD_TRK)
        p = mod_pick_param(&pg);
    {                                                /* "T5 hybrid - name": its engine and its sound (LOOM dce199b6) */
        char tr[8 + 12 + NAME_LEN];
        char *e = s_cat(tr, tg == MODT_MST ? "master" : TRACK_NAME[tg]);
        if (tg < NTRK) {
            const char *eg = EG_NAME[proj.trk[tg].par[TP_ENGINE] % NENGINE], *nm = proj.trk[tg].name;
            const int own = nm[0] && !s_eq(nm, eg);
            e = s_cat(bpe_cat(e, S_LIT), LARGE && own ? nm : eg);   /* (large type: room for the sound's name alone) */
            if (own && !LARGE)
                s_cat(bpe_cat(e, S_LIT_16), nm);
        }
        list_add_b(ACTION_NAME_OFF[ida], tr, LK_PICK, ida);
    }
    {                                                /* the page, with what it holds: "Insert 2 (phaser)", "Engine
                                                      * (knit)", "Filter (lp24)", "Players (arp)" (LOOM a543ed69, 130a966c) */
        char pn[32];
        char *e = s_cat(pn, pg < 0 ? "-" : page_name_of(pg, tg == MODT_MST ? 0 : tg));
        const char *w = 0;
        if (tg < NTRK) {
            const uint8_t *par = proj.trk[tg].par;
            if (pg == P_CHARACTER || pg == P_INSERT2) {
                const int ef = par[pg == P_CHARACTER ? TP_CTYPE : TP_I2EF];
                w = EFX[ef < NEF ? ef : EF_OFF].name;
            } else if (pg == P_ENGINE)
                w = EG_NAME[par[TP_ENGINE] % NENGINE];
            else if (pg == P_FILTER) {
                const tp_info_t *in = tp_info_par(TP_FTYPE, par);
                if (in->kind == PK_NAMES && in->names)
                    w = in->names[par[TP_FTYPE] % (in->hi + 1)];
            } else if (pg >= P_PLAYERS && pg <= P_PLAYERS3)
                w = tp_info_par(TP_PLAYER, par)->names[par[TP_PLAYER] % NPL];
        }
        if (w)
            bpe_cat(s_cat(bpe_cat(e, S_LIT_23), w), S_LIT_17);
        list_add_b(ACTION_NAME_OFF[ida + 1], pn, LK_PICK, ida + 1);
    }
    t[0] = 0;
    if (p >= 0)
        mod_tgt_name(tg, p, t);
    list_add_b(ACTION_NAME_OFF[ida + 2], p >= 0 ? t + s_len(tg == MODT_MST ? "master " : TRACK_NAME[tg]) + (tg != MODT_MST)
                                          : "-", LK_PICK, ida + 2);
}
static void list_mod(void)
{
    static char th[40];
    uint8_t ix[NMODL];
    char t[24], at[24];
    const int n = mod_lanes_now(ix), l = mod_lane_now();
    int pg, p;
    list_head("lanes");
    if (mod_none()) {
        list_add_bb(S_NO_MOD_PATTERN_YET, S_TURN_KNOB_1, LK_NOTE, 0);
        return;
    }
    if (!n)
        list_add_bb(S_NO_LANES_YET, S_ADD_ONE_BELOW, LK_NOTE, 0);
    for (int i = 0; i < n; i++) {                    /* "T2 cutoff, glide" */
        mod_tgt_name(lane_mod_tgt(&pats.lane[ix[i]]), pats.lane[ix[i]].param, t);
        s_cat(bpe_cat(t + s_len(t), S_LIT_2), LANE_SHAPE_NAME[lane_shape(&pats.lane[ix[i]])]);
        list_add(MOD_ROW[i], t, LK_ACTION, A_MOD_LANE);
    }
    if (l >= 0) {                                    /* "this lane: 2, T2 cutoff" (the heads' face has no middle dot) */
        const lane_t *L = &pats.lane[l];
        th[0] = 0;
        mod_tgt_name(lane_mod_tgt(L), L->param,
                     bpe_cat(num_s((uint32_t)ui.mod_lane % NMODL + 1u, bpe_cat(th, S_LANE_2)), S_LIT_2));
        list_head(th);
        list_named(A_MOD_KIND, LANE_SHAPE_NAME[lane_shape(L)], LK_PICK);
        list_mod_target(lane_mod_tgt(L), L->param, A_MOD_TTRK);
        list_named_b(A_MOD_TLEARN, ui.mod_learn == 2 ? S_TURN_A_KNOB : S_FROM_A_KNOB, LK_ACTION);
        {
            static const uint8_t MR[] = {A_MOD_REMOVE, A_MOD_CLEAR, UINT8_MAX};
            list_actions(MR);
        }
    }
    list_head("new lane");
    list_mod_target(mod_pick_tgt(), -1, A_MOD_TRK);
    p = mod_pick_param(&pg);
    at[0] = 0;
    if (p < 0 || n >= NMODL)
        bpe_cat(at, p < 0 ? S_NONE_ON_THAT_KNOB : S_ALL_EIGHT_USED);
    else
        mod_tgt_name(mod_pick_tgt(), p, at);
    list_named(A_MOD_ADD, at, LK_ACTION);
    list_named_b(A_MOD_LEARN, ui.mod_learn == 1 ? S_TURN_A_KNOB : S_FROM_A_KNOB, LK_ACTION);
}
static void list_paste(int ok, uint16_t what)   /* PASTE: whole or its locks only; nothing of the kind copied: dimmed */
{
    list_named_b(A_PASTE, !ok ? S_NOTHING_COPIED : ui.pick_paste & 1u ? S_LOCKS_ONLY : what, ok ? LK_PICK : LK_ACTION);
    if (!ok)
        list_off();
}
/* Steps and Bar: the pattern's actions, then the bar's */
static void list_steps(int trk)
{
    static const uint8_t BA[] = {A_CLEAR_BAR, A_DUP_BAR, A_DEL_BAR, UINT8_MAX};
    static char bar_t[8];
    char v[16];
    int to = pat_first_empty(trk, -1), paste = clip_ok && clip_kind != CK_STEP;   /* (a step pastes onto steps held) */
    list_head("pattern");
    if (to >= 0)
        num_s((uint32_t)to + 1u, bpe_cat(v, S_P_2));
    else
        bpe_cat(v, S_ALL_FULL);
    list_named(A_COPY_EMPTY, v, LK_ACTION);
    list_named(A_COPY_PAT, 0, LK_ACTION);
    list_paste(paste && clip_kind == CK_PAT, S_PATTERN_2);
    list_named_b(A_CLEAR, CLEAR_WHAT[ui.pick_clear % 3u], LK_PICK);
    if (is_drum(trk)) {                              /* the key shown, alone: "CLEAR HAT" (LOOM c354626b; a tester: the
                                                      * hats cleared at once, 2026-12-15) */
        static char cs_t[20];
        char *e = bpe_cat(cs_t, S_CLEAR);
        for (const char *n = DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]; *n; n++)
            *e++ = *n >= 'a' && *n <= 'z' ? (char)(*n - 32) : *n;
        *e = 0;
        list_add(cs_t, 0, LK_ACTION, A_CLEAR_SOUND);
    }
    {
        int r = pick_amount(ui.pick_rot);
        num_s((uint32_t)(r < 0 ? -r : r), bpe_cat(v, r < 0 ? S_L : S_R));
        list_named(A_ROTATE, v, LK_PICK);
    }
    if (!is_drum(trk) && trk != AUX_PUNCH) {         /* (a kit's notes are its sounds, THROW's its effects) */
        int s = pick_amount(ui.pick_shift);
        num_s((uint32_t)(s < 0 ? -s : s), bpe_cat(v, s < 0 ? S_LIT_10 : S_LIT_5));
        list_named(A_SHIFT, v, LK_PICK);
    }
    list_named(A_DOUBLE, 0, LK_ACTION);
    num_s((uint32_t)ui.in.bar + 1u, bpe_cat(bar_t, S_BAR_3));
    list_head(bar_t);
    list_named(A_COPY_BAR, 0, LK_ACTION);
    list_paste(paste && clip_kind == CK_BAR, S_BAR_2);
    list_actions(BA);
}
/* the projects (GLO's PROJECTS, and HOME's list: this tree's projects were there; LOOM 481c9e7): the slots, the open one
 * marked, each with its tempo and scenes as saved, then SAVE TO and NEW PROJECT */
static const uint16_t PROJ_OPEN[NPROJ] = {S_PROJ_1_OPEN, S_PROJ_2_OPEN, S_PROJ_3_OPEN, S_PROJ_4_OPEN,
                                          S_PROJ_5_OPEN, S_PROJ_6_OPEN, S_PROJ_7_OPEN, S_PROJ_8_OPEN};
static void proj_summary(int slot, char *t)        /* "122 bpm, 4 scenes", "98.5 bpm", "empty" */
{
    uint16_t tx;
    uint8_t ns;
    char *e;
    if (!project_slot_info(slot, &tx, &ns)) {
        bpe_cat(t, S_EMPTY_3);
        return;
    }
    if (!tx) {                                     /* (a project this build cannot read: its slot is held) */
        bpe_cat(t, S_NOT_READABLE);
        return;
    }
    e = num_s(tx / 10u, t);
    if (tx % 10u) {
        *e++ = '.';
        e = num_s(tx % 10u, e);
    }
    e = bpe_cat(e, S_BPM);
    if (ns)                                        /* (0: saved before the count was kept) */
        bpe_cat(num_s(ns, bpe_cat(e, S_LIT_2)), ns == 1 ? S_SCENE_5 : S_SCENES_3);
}
static void list_projects(void)
{
    char v[24];                                    /* (list_add copies a value) */
    for (int s = 0; s < NPROJ; s++) {
        v[0] = 0;
        proj_summary(s, v);
        if (s == proj_slot)
            list_add_b(PROJ_OPEN[s], v, LK_ACTION, A_PROJ1 + s);
        else
            list_add_b(ACTION_NAME_OFF[A_PROJ1 + s], v, LK_ACTION, A_PROJ1 + s);
    }
    v[0] = 0;
    proj_slot_text(ui.pick_save % NPROJ, v);
    list_named(A_SAVE_TO, v, LK_PICK);
    list_named(A_NEW_PROJ, 0, LK_ACTION);
}
/* RANDOMIZE T2 TO T8, on HOME's three pages: how many of them are kept; dimmed when it could change none */
static void list_rnd_tracks(void)
{
    char v[12];
    int kept = 0, any = 0;
    v[0] = 0;
    for (int t = 1; t < NTRK; t++) {
        kept += band_keep >> t & 1;
        any |= rnd_free(t);
    }
    if (!any)
        bpe_cat(v, S_NONE_FREE);
    else if (kept)
        bpe_cat(num_s((uint32_t)kept, v), S_KEPT_2);
    list_named(A_RANDOM_SOUNDS, v, LK_ACTION);
    if (!any)
        list_off();
}
/* Band: the picked track's rows, then the band's */
static void list_band(void)
{
    const int trk = band_trk(), kept = band_keep >> trk & 1;
    uint16_t why = BPE_NULL;
    band_see();
    if (kept)
        why = S_KEPT;
    else if (band_seen.n <= (band_seen.at >= 0))
        why = band_seen.n ? S_NO_OTHER : S_NO_PRESETS_2;
    list_head("band");
    if (why == BPE_NULL)
        list_named(A_RANDOM_PRESET, TRACK_NAME[trk], LK_ACTION);
    else {
        list_named_b(A_RANDOM_PRESET, why, LK_ACTION);
        list_off();
    }
    list_named_b(A_KEEP, kept ? S_ON : S_OFF, LK_PICK);
    list_rnd_tracks();
}
/* HOME: the page's own first (Song: the song; Arrange: the scenes; Band: the band, and neither of those), then the
 * projects */
static void list_home(int keep)
{
    static const uint8_t SA[] = {A_INSERT_SLOT, A_DUP_SLOT, A_DELETE_SLOT, A_CLEAR_SONG, UINT8_MAX};
    char scl_t[12];
    if (keep == P_BAND)
        list_band();
    else for (int i = 0; i < 2; i++)
        if ((i == 0) == (keep == P_SONG)) {
            list_head("song");
            list_named(A_PLAY_SONG, 0, LK_ACTION);
            list_named_b(A_LOOP_LEAD, loop_lead == 2 ? S_2_BARS : loop_lead == 8 ? S_8_BARS : S_4_BARS, LK_PICK);
            {                                        /* the slot picked: a riser into it, its tail after (none:
                                                      * "-", the rows in their places) */
                const song_slot_t *sl = ui.name_slot < pats.song.len ? &pats.song.slot[ui.name_slot] : 0;
                list_named(A_RISE, sl ? RISE_NAME[sl->rise] : "-", LK_PICK);
                if (!sl)
                    list_off();
                list_named(A_TAIL, sl && sl->rise ? TAIL_NAME[slot_tail(sl)] : "-", LK_PICK);
                if (!sl || !sl->rise)
                    list_off();
            }
            list_actions(SA);
        } else {
            list_head("scenes");
            list_named_b(A_SCENE_AT, scene_at() == 3 ? S_T1_END : scene_at_name(SCENE_AT[scene_at()]), LK_PICK);
            list_named(A_METER, METER_NAME[meter_of(pats.song.meter)], LK_PICK);
            list_named(A_COPY_SCENE, 0, LK_ACTION);
            scl_t[0] = 0;
            if (scene_clip && scene_clip - 1 != cur_scene() && pats.scene[scene_clip - 1].used) {
                num_s((uint32_t)scene_clip, bpe_cat(scl_t, S_FROM_S));
                list_named(A_PASTE_SCENE, scl_t, LK_ACTION);
            } else {
                list_named_b(A_PASTE_SCENE, scene_clip ? S_COPIED_FROM_HERE : S_NOTHING_COPIED, LK_ACTION);
                list_off();
            }
            list_named(A_CLEAR_SCENE, 0, LK_ACTION);
        }
    list_head("project");
    list_projects();
    if (keep != P_BAND)
        list_rnd_tracks();
    list_named(A_PANIC, 0, LK_ACTION);
}
/* PASTE SOUND, from the track copied (none, or another kind: there, dimmed) */
static void list_paste_sound(int paste, int sc, uint16_t nm_off)   /* (nm_off: PASTE SOUND, a kit's PASTE KIT) */
{
    char from_t[12];
    from_t[0] = 0;
    if (paste) {
        num_s((uint32_t)sc + 1u, bpe_cat(from_t, S_FROM_T));
        list_add_b(nm_off, from_t, LK_ACTION, A_PASTE_SOUND);
        return;
    }
    list_add_bb(nm_off, snd_clip && sc == sel_trk() ? S_COPIED_FROM_HERE : S_NOTHING_COPIED, LK_ACTION, A_PASTE_SOUND);
    list_off();
}
/* EDIT: the sound's actions (EDIT only: the other buttons' lists are their knobs) */
static void list_slot(int pg);
static void list_sound(int trk)
{
    static char nm[NTRK][16];                    /* (its rows' names: list_add keeps the pointer) */
    char t[24];                                  /* (list_add copies a value) */
    int sc = snd_clip ? snd_clip - 1 : -1, paste = sc >= 0 && sc != trk && sc < NTRK && is_drum(sc) == is_drum(trk);
    if (trk == AUX_BRAIN) {
        list_head("follow");
        for (int tr = 0; tr < NTRK; tr++) {
            bpe_cat(num_s((uint32_t)tr + 1u, bpe_cat(nm[tr], S_T)), S_FOLLOWS);
            list_add(nm[tr], FOLLOW_NAME[proj.trk[tr].par[TP_BRAIN] % NBM], LK_PICK, A_FOLLOW);
        }
    } else if (is_fx(trk)) {                      /* an effect track: its slot's own list (the catalog, the extras, the
                                                  * filter it feeds) */
        list_slot(fx_pg(trk));
        return;
    } else if (is_drum(trk)) {                     /* the drum shown first (edited most: its play mode, COPY SOUND for
                                                    * that drum), then the kit (COPY KIT for all eleven), then MIDI (LOOM
                                                    * 2456c372) */
        const int k = ui.in.dsound % DL_NSOUND;
        list_head(DL_SOUND_NAME[k]);
        list_add_b(ACTION_NAME_OFF[A_PLAYMODE], PM_NAME[proj.trk[trk].par[TP_DRUM(k, DP_MODE)] % NPM], LK_PICK, A_PLAYMODE);
        list_add_b(ACTION_NAME_OFF[A_COPY_SOUND], 0, LK_ACTION, A_COPY_KEY);
        if (key_clip && key_clip - 1 < NTRK && is_drum(key_clip - 1) && (key_clip - 1 != trk || key_clip_k != k)) {
            char *e = bpe_cat(t, S_FROM);
            if (key_clip - 1 != trk)
                e = bpe_cat(num_s((uint32_t)key_clip, bpe_cat(e, S_T)), S_LIT);
            s_cat(e, DL_SOUND_NAME[key_clip_k % DL_NSOUND]);
            list_add_b(ACTION_NAME_OFF[A_PASTE_SOUND], t, LK_ACTION, A_PASTE_KEY);
        } else {
            list_add_bb(ACTION_NAME_OFF[A_PASTE_SOUND], key_clip ? S_COPIED_FROM_HERE : S_NOTHING_COPIED, LK_ACTION, A_PASTE_KEY);
            list_off();
        }
        list_head("kit");
        if (!kaud.on && !kaud.soon)                  /* (a visit's start: on the stored kit the track has, or custom) */
            ui.pick_kit = kit_stored(trk);
        if (ui.pick_kit >= NKITS)
            bpe_cat(t, S_CUSTOM);
        else
            kit_label(ui.pick_kit, t);
        list_named(A_KIT, t, LK_PICK);
        list_named(A_ENGINE, EG_NAME[ui.pick_engine % NENGINE], LK_PICK);
        kit_label(NFKITS + ui.pick_kslot % NUSER_KITS, t);
        list_named(A_SAVE_KIT, t, LK_PICK);
        list_add_b(S_RANDOMIZE_KIT, 0, LK_ACTION, A_SCRAMBLE);
        list_add_b(ACTION_NAME_OFF[A_COPY_KEY], 0, LK_ACTION, A_COPY_SOUND);   /* (A_COPY_KEY's name is COPY KIT: a
                                                    * kit's COPY SOUND, all eleven; the drum's own is COPY SOUND) */
        list_paste_sound(paste, sc, ACTION_NAME_OFF[A_PASTE_KEY]);   /* (PASTE KIT) */
        list_midi_out(trk);
        {                                            /* FIRST NOTE: its sounds' MIDI notes from there up (#81): "C2 (36)",
                                                      * the number too (Yamaha's names are an octave off LOOM-8's) */
            const int n0 = kit_note0(proj.trk[trk].par);
            bpe_cat(num_s((uint32_t)n0, bpe_cat(note_name(n0, t), S_LIT_23)), S_LIT_17);
            list_named(A_KNOTE, t, LK_PICK);
        }
    } else if (!is_aux(trk)) {
        static const uint8_t EA[] = {A_INIT, A_SCRAMBLE, A_COPY_SOUND, UINT8_MAX};
        list_head("sound");                          /* (the engine first: it decides the presets; LOOM 2456c372) */
        list_named(A_ENGINE, EG_NAME[ui.pick_engine % NENGINE], LK_PICK);
        if (preset_at(ui.pick_preset % NPRESETS))
            list_named(A_PRESET, preset_at(ui.pick_preset % NPRESETS)->name, LK_PICK);
        list_head("edit");                           /* (what is done to the sound, apart from what it is; LOOM e62a379a) */
        {                                            /* "U3 BASS 2", "U4 (empty)": as the kits' (upstream e6d6a8a) */
            int u = ui.pick_slot % NUSER_PRESETS, i = 0;
            char *e = num_s((uint32_t)u + 1u, bpe_cat(t, S_U));
            e = bpe_cat(e, S_LIT);
            if (user_name[u][0])
                for (; i < NAME_LEN && user_name[u][i]; i++)
                    *e++ = user_name[u][i];
            else {
                static const char empty[] = "(empty)";
                for (; empty[i]; i++)
                    *e++ = empty[i];
            }
            *e = 0;
        }
        list_named(A_SAVE_PRESET, t, LK_PICK);
        list_actions(EA);
        list_paste_sound(paste, sc, ACTION_NAME_OFF[A_PASTE_SOUND]);
        list_named(A_FOLLOW, FOLLOW_NAME[proj.trk[trk].par[TP_BRAIN] % NBM], LK_PICK);
        if (is_midi(trk)) {                          /* its knobs' CCs (its notes always go out: no MIDI OUT) */
            list_head("MIDI");
            list_midi_ch(trk);
            for (int k = 0; k < 8; k++) {
                num_s(proj.trk[trk].par[midi_cc_par(k)] % NMIDI_CC, t);
                list_add_b(MIDI_CC_ROW[k], t, LK_PICK, A_MIDI_CC);
            }
        } else
            list_midi_out(trk);
    }
}
/* a GLO page's own rows under PROJECTS and SETTINGS: its knobs (Master out: the pump and the level too; Debug: none
 * here, its knobs under ADVANCED) (LOOM 8965f3a1) */
static void list_glo_page(int p)
{
    char by[8], rel[12], lev[8];                     /* (list_add copies a value) */
    if (p == P_STATUS)
        return;
    list_page_section(p);
    if (p == P_MASTER3) {
        char *e = num_i((int32_t)(master_pump_ms(proj.master[MS_PUMP_REL]) + 0.5f), rel);
        bpe_cat(e, S_MS);
        num_i(proj.master[MS_LEVEL], lev);
        list_named(A_PUMP_BY, pump_by_text(proj.master[MS_PUMP_BY], by), LK_PICK);
        list_named(A_PUMP_REL, rel, LK_PICK);
        list_named(A_PUMP_ACC, proj.master[MS_PUMP_ACC] ? "on" : "off", LK_PICK);
        list_named(A_LEVEL, lev, LK_PICK);
    }
}
/* SETTINGS and its submenus: the FM-1's own settings (project.c DEV_BITS: kept across projects). Ours: AUDIO TO
 * (Setup's fourth knob) at the top level beside the level row of the destination it shows (USB AUDIO or BT AUDIO; none
 * on FM-1), the audio device in BLUETOOTH, no CPU, no LARGE TYPE */
static void list_settings(int sm)
{
    char t[24];                                      /* (list_add copies a value) */
    switch (sm) {
    case SM_SETTINGS: {
        static const uint8_t SMS[4] = {SM_MIDI, SM_SCREEN, SM_PLAYING, SM_ADVANCED};
#if FM1B_USB_HOST
        list_named_b(A_USB_HOST, proj.rsv[9] & USB_HOST_ON ? S_HOST : S_STANDARD, LK_PICK);
#endif
        list_page_knobs(P_SETUP, 8u);                /* AUDIO TO: the knob's row, its words FM-1, BT, USB */
        {   /* the level row of the destination AUDIO TO shows (none on FM-1: it has no other output) */
            const int to = audio_to_shown();
            if (to == AT_USB)
                list_add_bb(S_USB_AUDIO, USBA_NAME[proj.usb_full & 1u], LK_PICK, A_USB_AUDIO);
            else if (to == AT_BT)
                list_add_bb(S_BT_AUDIO, USBA_NAME[audio_bt_full()], LK_PICK, A_USB_AUDIO);
        }
        t[0] = 0;
        bpe_cat(bpe_cat(s_cat(t, "MIDI "), bt.midi ? S_ON : S_OFF), audio_to() == AT_BT ? S_AUDIO_ON : S_AUDIO_OFF);
        list_menu(SM_NAME[SM_BT], t, SM_BT);         /* (a row's name is drawn in capitals) */
        for (int i = 0; i < (DEBUG_BUILD ? 4 : 3); i++)
            list_menu(SM_NAME[SMS[i]], 0, SMS[i]);
        list_add("VERSION " APP_VERSION, 0, LK_NOTE, 0);
        break;
    }
    case SM_BT:                                      /* (MIDI on / off and where its device is chosen, then audio's) */
        list_named(A_BT_MIDI, bt.midi ? "on" : "off", LK_PICK);
        bt_dev_text(t, "choose", "BT MIDI off");
        list_named(A_BT_DEVICE, t, LK_ACTION);
        bt_adev_text(t);
        list_named(A_BT_ADEV, t, LK_ACTION);
        break;
    case SM_MIDI:
        list_page_knobs(P_SETUP, 6u);                /* CLOCK, NOTES OUT */
        {   /* SYNC: the steps before (+) or after a clock followed, ms (auto: 75 before a Bluetooth clock; LOOM 624c6806) */
            static char sy[8];
            const int i = proj.rsv[9] / SYNC_AT, ms = SYNC_MS[i];
            if (!i)
                s_cat(sy, "auto");
            else
                s_cat(num_i(ms, ms > 0 ? s_cat(sy, "+") : sy), " ms");
            list_named(A_SYNC, sy, LK_PICK);
        }
        list_bit_sets(0, 4);
        break;
    case SM_SCREEN:
        list_page_knobs(P_SETUP, 1u);                /* LIGHTS */
        list_named(A_CONTENT_LED, CONTENT_LED_NAME[content_led()], LK_PICK);
        list_named(A_THEME, THEME_OF_PROJ()->name, LK_PICK);
        list_bit_sets(4, 1);
        break;
    case SM_PLAYING:
        list_bit_sets(5, 2);
        list_named_b(A_AUDITION, AUDITION_TEXT[audition()], LK_PICK);   /* (the kit's: KIT's row loads as the knob rests) */
        break;
    case SM_ADVANCED:                                /* (a debug build's: Debug's knobs) */
        if (DEBUG_BUILD)
            list_page_knobs(P_STATUS, 15u);
        break;
    }
}
static int page_has_knobs(int p)                  /* page P shows a knob */
{
    knob_t k[4];
    uint8_t keep = ui.page;
    int n = 0;
    ui.page = (uint8_t)p;
    page_knobs(k);
    ui.page = keep;
    for (int i = 0; i < 4; i++)
        n += k[i].name != 0;
    return n;
}
static void list_tidy(void);
/* a slot page's list: the catalog in its groups (the one in use marked; "no memory" beside what would find none where
 * the slot is, and refused when picked: engine.h eng_slot_fits), the effect's extras under "more knobs", and a send's
 * filter with FX I's feed into FX II. A row is a value to turn by ALGORITHM (a pick) and SEL applies it */
static void list_slot(int pg)
{
    static char nm[4][10];                        /* (its extras' words in capitals: the rows keep the names they were
                                                   * added by, and list_add copies the values) */
    char num[16];
    const int ef = slot_ef(pg), mode = slot_mode(pg), trk = slot_trk(pg);
    int g = EFG_NONE, x, n = 0;                   /* (off is no group: no bare rule above it, as upstream's list) */
    for (int o = 0; o < NEF; o++) {                /* (upstream's order, under its groups: efx.h EF_ORDER) */
        const int e = EF_ORDER[o], em = e == EF_REVERB ? EFX[EF_REVERB].xdef[0] : 0;
        if (!slot_offers(pg, e))
            continue;
        if (EFX[e].group != g)
            list_head(EFG_NAME[g = EFX[e].group]);
        list_add(EFX[e].name, e == ef ? "in use" : slot_fits(pg, e, em) ? 0 : "no memory", LK_ACTION, A_EFFECT);
    }
    if (efx_knob_word(ef, mode, 3))
        list_head("more knobs");
    for (x = 0; x < 4; x++) {
        const char *w = efx_knob_word(ef, mode, 3 + x);
        int j = SL_X1 + x, v;
        char *e;
        if (!w)
            continue;
        if (j == SL_X1 && ef == EF_REVERB)        /* (the type: the slot's mode, which the place keeps apart) */
            v = slot_get(pg, SL_MODE);
        else
            v = slot_get(pg, j);
        for (e = nm[n]; *w && e < nm[n] + 9; w++)    /* (its word in capitals, as a row's) */
            *e++ = (char)(*w >= 'a' && *w <= 'z' ? *w - 32 : *w);
        *e = 0;
        if (j == SL_X1 && ef == EF_REVERB)         /* (the type: its name; a named extra -- the phaser's STYLE and SYNC,
                                                    * efx_extra_name -- its; every other extra, its share) */
            s_cat(num, RV_NAME[efx_mode_run(v)]);
        else if (efx_extra_name(ef, x, v))
            s_cat(num, efx_extra_name(ef, x, v));
        else
            bpe_cat(num_i((v * 100 + 63) / 127, num), S_LIT_12);
        list_add(nm[n], num, LK_PICK, A_SLOT_X1 + x);
        n++;
    }
    if (pg == P_FX1 || pg == P_FX2) {             /* (a send's own: its filter, and FX I's feed into FX II) */
        static const uint8_t FP[3] = {TP_FENV, TP_CUT, TP_SEND2};
        const uint8_t *par = proj.trk[trk].par;
        char v[8];
        list_head("send");
        for (int i = 0; i < (trk == AUX_FX1 ? 3 : 2); i++) {
            num_s(par[FP[i]], v);
            list_named(A_FX_HP + i, v, LK_PICK);
        }
    }
}
/* A held step's own list: its rows are the step's notes and actions, and only SEL on a step hold or on a step editor's
 * selection opens one - not a kit page's button held (the keys play the kit then), not once a take owns the keys.
 * list_build takes this branch and list_open records it on lst.step, so what the list is stays what it was when it
 * opened */
static int step_list_now(void)
{
    return (steps_page(ui.page) || kit_step_keys()) && (ui.in.sel || ui.in.held) && is_seqt(sel_trk());
}
/* The rows are a step's: the recorded ownership while a list is open (a page button held or REC does not turn the rows
 * a page's), and, for the host's listdump, what would open now */
static int step_list_rows(void) { return lst.open ? lst.step : step_list_now(); }
/* A step's REMOVE row: the note or sound it takes off the step, kept by number because the display may repeat (every
 * random-player row says "slot") */
static void list_remove_row(const char *name, int note)
{
    const uint8_t n = lst.n;
    list_add(name, 0, LK_ACTION, A_REMOVE_NOTE);
    if (lst.n != n)
        lst.row[n].note = (uint8_t)note;
}
/* A step's list rebuilt: the row it had picked is the one it names (an action by kind and ID, a REMOVE row by the note or
 * sound), else the first action, CLEAR STEP; picking another never runs anything */
static void step_list_pick(uint8_t kind, uint8_t id, uint8_t note)
{
    int f = -1;
    for (int r = 0; r < lst.n && f < 0; r++)
        if (lst.row[r].kind == kind && lst.row[r].id == id && (id != A_REMOVE_NOTE || lst.row[r].note == note))
            f = r;
    for (int r = 0; r < lst.n && f < 0; r++)
        if (lst.row[r].kind == LK_ACTION && lst.row[r].id == A_CLEAR_STEP)
            f = r;
    if (f >= 0) {
        lst.sel = (uint8_t)f;
        list_scroll(0);
    }
}
static void list_build(void)
{
    int keep = ui.page, g = page_group(keep), trk = sel_trk(), b = PAGE_BTN[g].btn, knobs = 1;
    static char rm[NDRUM][16];
    /* A step's rows follow its selection, and SETTINGS can gain or lose a level row on an AUDIO TO SysEx.
     * Keep the pick by kind and ID (a step's REMOVE row by its note or sound). */
    const uint8_t old_n = lst.n;
    uint8_t pk = 0, pk_kind = 0, pk_id = 0, pk_note = 0;
    if (lst.open && (lst.step || lst.sub == SM_SETTINGS) && lst.sel < lst.n) {
        const int r = lst.sel;
        pk = (uint8_t)(lst.row[r].kind != LK_HEAD);
        pk_kind = lst.row[r].kind;
        pk_id = lst.row[r].id;
        pk_note = lst.row[r].note;
    }
    lst.n = 0;
    if (lst.bt) {
        if (lst.bt == 1)
            list_bt_audio();
        else
            list_bt_dev();
        if (lst.hold && !list_refind(LK_ACTION, A_BT_LOOK))   /* (LOOK AGAIN, activated: a scan's restart drops the
                                                  * found rows under it, and its place then names FORGET) */
            lst.hold = 0;
        if (lst.hold)
            return;
        if (lst.sel >= lst.n)
            lst.sel = (uint8_t)(lst.n ? lst.n - 1 : 0);
        if (lst.row[lst.sel].kind == LK_NOTE && lst.n > 1)
            lst.sel = 1;                             /* (the note is never picked) */
        return;
    }
    if (lst.sub) {                                   /* a page's knobs or a submenu of GLO's */
        if (lst.sub >= SM_PAGE) {
            const int p = lst.sub - SM_PAGE;
            list_page_knobs(p, 15u);
            if (b == B_ENV && (p == P_MENV1 || p == P_MENV2))   /* (its target, sustain, loop) */
                list_menv(p - P_MENV1);
        } else if (lst.sub == SM_LFOT)
            list_lfo_targets(trk);
        else if (lst.sub == SM_PROJECTS)
            list_projects();
        else
            list_settings(lst.sub);
        list_tidy();
        if (lst.sub == SM_SETTINGS && pk && lst.n != old_n && !list_refind(pk_kind, pk_id) &&
            pk_kind == LK_PICK && pk_id == A_USB_AUDIO)
            list_refind(LK_KNOB, P_SETUP << 2 | 3);   /* the level row itself went away: AUDIO TO */
        return;
    }
    if (step_list_rows()) {                        /* a step held or selected + SEL: its notes, to remove (a kit's sound
                                                      * pages too, as Steps: the knobs' pages are the lock editor's then,
                                                      * lock_knobs) */
        const step_t *st = pst(tpat(trk), step_shown(ed_first()));
        if (is_drum(trk)) {                           /* each sound on the step, by key */
            for (int i = 1, r = 0; i <= NDRUM; i++)
                if (kit_has(st, i)) {
                    s_cat(bpe_cat(rm[r], S_REMOVE), DL_SOUND_NAME[i - 1]);
                    list_remove_row(rm[r++], i);
                }
        } else {
            for (int i = 0; i < SN && st->note[i]; i++) {
                char *e = bpe_cat(rm[i], S_REMOVE);
                if (trk == AUX_PUNCH)
                    s_cat(e, PX_VALID(st->note[i] - 1) ? PUNCH_NAME[(st->note[i] - 1) & 15] : "fx");
                else if (pl_type(trk) == PL_RAND)
                    bpe_cat(e, S_SLOT);
                else
                    note_name(st->note[i], e);
                list_remove_row(rm[i], st->note[i]);
            }
        }
        list_clip_step();
        if (pk)                                      /* the row it named, else the first action (CLEAR STEP) */
            step_list_pick(pk_kind, pk_id, pk_note);
        return;
    }
    if (keep == P_MOD) {
        list_mod();
        knobs = 0;
    } else if (steps_page(keep) && trk == AUX_WEAVE) {     /* WEAVE: its pattern cleared */
        list_named(A_CLEAR_NOTES, 0, LK_ACTION);
    } else if (steps_page(keep)) {
        if (is_seqt(trk))
            list_steps(trk);
    } else if (keep == P_WEAVE) {
        char keep_t[12];
        if (wv_from(trk)) {
            int to = pat_first_empty(trk, weave_own_b(trk));
            if (to >= 0)
                num_s((uint32_t)to + 1u, bpe_cat(keep_t, S_P_2));
            else
                bpe_cat(keep_t, S_ALL_FULL);
            list_named(A_WEAVE, keep_t, LK_ACTION);
        } else {
            list_named_b(A_WEAVE, S_NO_WEAVE, LK_ACTION);
            list_off();
        }
    } else if (b == B_HOME) {
        list_home(keep);
    } else if (b == B_GLO) {                         /* PROJECTS and SETTINGS from every GLO page, then the page's own */
        char pj[24];                                 /* (list_add copies a value) */
        pj[0] = 0;
        if (proj_slot < NPROJ)
            bpe_cat(num_s((uint32_t)proj_slot + 1u, bpe_cat(pj, S_PROJECT_2)), S_OPEN_2);
        else
            bpe_cat(pj, S_NOT_SAVED_2);
        list_menu(SM_NAME[SM_PROJECTS], pj, SM_PROJECTS);
        list_menu(SM_NAME[SM_SETTINGS], 0, SM_SETTINGS);
        if (slot_page(keep)) {                       /* (FX I, FX II, Master FX: the catalog, then the page's knobs, as
                                                      * a slot page's list is here) */
            list_slot(keep);
            list_page_section(keep);
        } else
            list_glo_page(keep);
        knobs = 0;
    } else if (slot_page(keep)) {                   /* a slot: the catalog, the effect's extras, a send's filter */
        list_slot(keep);
    } else if (keep == P_SENDS) {                   /* the two effects the sends feed: their pages (GLO's), by name */
        list_named(A_GO_FX1, fx_label(AUX_FX1), LK_ACTION);
        list_named(A_GO_FX2, fx_label(AUX_FX2), LK_ACTION);
    } else if ((keep == P_ENV || keep == P_FILTER || keep == P_ENV2 || keep == P_KITF) && !is_aux(trk)) {
        int fq = ftype_param(trk, keep);
        const tp_info_t *fi = tp_info_par(fq, proj.trk[trk].par);
        if (is_drum(trk)) {                          /* the key's filter and the kit's bus (on: dynamic, or off), on
                                                      * all four pages */
            fq = TP_DRUM(ui.in.dsound % DL_NSOUND, DP_FTYPE);
            fi = tp_info_par(fq, proj.trk[trk].par);
            list_add_b(S_SOUND_FILTER, fi->names[proj.trk[trk].par[fq] % (fi->hi + 1u)], LK_PICK, A_FTYPE);
            list_named(A_KIT_FILTER, proj.trk[trk].par[TP_FTYPE] == FT_DYNAMIC ? "on" : "off", LK_PICK);
        } else
            list_named(A_FTYPE, fi->names[proj.trk[trk].par[fq] % (fi->hi + 1u)], LK_PICK);
    } else if (b == B_EDIT) {
        list_sound(trk);
    }
    if (knobs) {                                     /* the button's knobs, page by page (FX, FX I, FX II, the master's
                                                      * colour -- a slot page's list is its own -- the page's own) */
        if (b == B_FX || fx_page(keep) || slot_page(keep))
            list_page_section(keep);
        else if (lst.n) {                            /* actions above: each page's knobs one level down */
            list_head("knobs");
            for (int gi = 0; gi < group_n(g); gi++) {
                const int pg = grp_page(g, gi);
                if (!page_has_knobs(pg))
                    continue;
                list_menu(page_name_of(pg, trk), 0, SM_PAGE + pg);
            }
        } else                                       /* knobs alone (LFO, ARP): page by page, as they are */
            for (int gi = 0; gi < group_n(g); gi++) {
                const int pg = grp_page(g, gi);
                list_page_section(pg);
                if (b == B_ENV && (pg == P_MENV1 || pg == P_MENV2))   /* (its target, sustain, loop) */
                    list_menv(pg - P_MENV1);
            }
    }
    list_tidy();
}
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
static void glyph_menu(int32_t x, int32_t y, uint16_t c)   /* a submenu: a chevron, 6 by 11 */
{
    for (int j = 0; j < 6; j++) {
        cv_rect(x + j, y + j, 2, 1, c);
        cv_rect(x + j, y + 10 - j, 2, 1, c);
    }
}
static void glyph_pick(int32_t x, int32_t y, uint16_t c)
{
    for (int j = 0; j < 4; j++)
        cv_rect(x + j, y + j, 1, 9 - 2 * j, c);
}
#define LIST_Y HDR_H
#define LIST_H (FOOT_Y - LIST_Y)
#define LIST_VIS (LARGE ? LIST_H : LIST_SHOWN * LIST_RH)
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
    char rbuf[BPE_STR_MAX + 1];
    const char *rname = row_name(i, rbuf);
    if (k == LK_HEAD) {                          /* a section's name: small, a rule after it */
        int32_t e = ui_t(10, cap_y(y, LIST_HH, &FONT_XS) - 1, rname, FSPEC(FT_XS, AL_L, CK_DIM));
        if (e + 6 < 226)
            ui_r(e + 6, y + LIST_HH / 2, 226 - (e + 6), HRC(1, 0, CK_FAINT));
        return;
    }
    if (k == LK_NOTE) {
        ui_t(14, ty, rname, FSPEC(FT_S, AL_L, CK_DIM));
        return;
    }
    cv_round(6, y, 222, LIST_RH - 1, 5, on ? K_TEXT : K_PANEL);
    {   /* every row alike: its name regular, in capitals; its value bold; at the right ↵ where SEL carries it out
         * (an action, a choice), ▸ where ALGORITHM changes it at once and SEL only leaves (a setting, a knob) */
        char nm[24];
        uint32_t j;
        int now = k == LK_KNOB || (k == LK_PICK && pick_sets(lst.row[i].id));
        int32_t ne, room, w;
        for (j = 0; rname[j] && j < sizeof nm - 1u; j++)
            nm[j] = (char)(rname[j] >= 'a' && rname[j] <= 'z' ? rname[j] - 32 : rname[j]);
        nm[j] = 0;
        ne = cv_text(14, ty, &FONT_S, nm, fg);
        room = 202 - (ne + 6);
        if (*v && room > 8) {                    /* (too long bold: regular, then 15 px, then cut) */
            const felucca_font_t *vf = text_w(&FONT_B, v) <= room ? &FONT_B : text_w(&FONT_S, v) <= room ? &FONT_S
                                     : text_w(&LFONT_S, v) <= room ? &LFONT_S : &LFONT_XS;
            w = text_w(vf, v);
            text_fit(202 - (w < room ? w : room), vf != &FONT_B && vf != &FONT_S ? cap_y(y, LIST_RH - 1, vf) - 1
                                                  : ty - (LARGE && vf == &FONT_B),   /* (large: its descenders clear) */
                     vf, v, room, fg);
        }
        if (no)
            ;
        else if (k == LK_MENU)
            glyph_menu(212, ty + 2, fg);
        else if (now)
            glyph_pick(213, ty + 3, fg);
        else
            glyph_enter(208, ty + 3, fg);
    }
}
/* The scrollbar crosses row boundaries; every changed rectangle repaints its own slice. */
static void list_paint_scroll(int32_t y, int32_t all, int32_t by, int32_t bh)
{
    if (all > LIST_VIS) {
        ui_r(232, 1 - y, 4, HRC(LIST_VIS - 2, 2, CK_PANEL));
        ui_r(232, 1 + by - y, 4, HRC(bh, 2, CK_FAINT));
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
        { char rb[BPE_STR_MAX + 1];
            rh[i] = hash_s(hash_s(rh[i], row_name(i, rb)), lst.row[i].val); }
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

/* ------------------------------------------------------- the pages --- */
#ifdef PLAT_HOST
static uint32_t main_draws;                          /* (the tests' count: how often a page cleared the main band) */
static uint32_t cell_draws;                          /* (and how many cells the playhead's own path drew: celldraws) */
#endif
static uint32_t cell_frame = 0xFFFFFFFFu;            /* the frame the playhead's cells were last drawn alone in */
static int begin_main(uint32_t h)
{
    if (h == ui.sig[1])
        return 0;
    ui.sig[1] = h;
#ifdef PLAT_HOST
    main_draws++;
#endif
    cv_begin(240, MAIN_H, K_BG);
    return 1;
}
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
            bpe_cat(nm, tr == AUX_BRAIN ? S_CO : S_TH);
        cv_round(x + 3, y + 3, 20, 17, 4, ink);
        ui_t(x + 13, cap_y(y + 3, 17, &LFONT_S), nm, FSPEC(FT_LS, AL_C, CK_BG));
        num_s((uint32_t)pt + 1u, bpe_cat(t, S_P_2));
        pf = text_w(&FONT_XS, t) <= cw - 28 ? &FONT_XS : &LFONT_S;
        text_c(x + 33, cap_y(y + 3, 17, pf), pf, t, muted ? K_DIM : K_TEXT);
        if (muted)
            ui_tb(x + 4, y + 20, S_MUTE, FSPEC(FT_LXS, AL_L, CK_DIM));
        else if (tr < NTRK && kit_slot(tr) >= 0 && seq.kmute[kit_slot(tr)]) {
            bpe_cat(num_s((uint32_t)__builtin_popcount(seq.kmute[kit_slot(tr)]), t), S_OFF_2);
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
        cv_rect(4, foot - m, 3, m, muted ? K_FAINT : trk_ink(t));
}
static void draw_arrange(void)
{
    enum { BAR_X = 54, BAR_W = 136 - BAR_X };       /* room for the header's marks and "mute" before the rule at 168 */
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
        num_s((uint32_t)tr + 1u, bpe_cat(nm, S_T));
        const int sel = tr == sel_trk() && !mod_sel();   /* the track picked: its name and pattern on its color (#114) */
        const uint16_t tk = muted ? K_DIM : trk_ink(tr), tc = sel ? K_BG : tk;
        if (sel)
            cv_round(9, y - 1, 39, 11, 3, muted ? K_DIM : tk);
        text_c(17, y - 3, &FONT_XS, nm, tc);
        track_meter(tr, y + 5, mh[tr], muted);
        if (none)
            bpe_cat(t, S_LIT_10);
        else
            num_s((uint32_t)pt + 1u, bpe_cat(t, S_P_2));
        text_c(37, y - 3, &FONT_XS, t, tc);
        if (!none)
            arrange_bar(tr, BAR_X, y + 3, BAR_W, len, pos, muted, occ >> tr & 1u);
        if (muted && !none)                          /* ("-": not a mute, the track stopped) */
            ui_tb(140, y - 5, S_MUTE, FSPEC(FT_XS, AL_L, CK_DIM));   /* (centred on its row's line) */
        else if (!none && kit_slot(tr) >= 0 && seq.kmute[kit_slot(tr)]) {   /* its sounds the scene mutes: how many */
            char ko[12];
            bpe_cat(num_s((uint32_t)__builtin_popcount(seq.kmute[kit_slot(tr)]), ko), S_OFF_2);
            ui_t(140, y - 5, ko, FSPEC(FT_XS, AL_L, CK_DIM));
        }
    }
    for (int i = 0; i < 3; i++) {                    /* COND, THROW and the MOD track, side by side under them */
        const int mod = i == 2, tr = NTRK + i, m = pats.scene_mod[sc] % (NPATT + 1);
        const int none = mod ? !m : pat_none(tr), muted = seq.mute >> (mod ? MOD_BIT : tr) & 1u;
        const int len = none ? 0 : mod ? md_len(&pats.mod[m - 1]) : tp_len(tpat(tr));
        const int sel = mod ? mod_sel() : tr == sel_trk() && !mod_sel();
        const int32_t x = 9 + i * 53, y = 103;
        const uint16_t tk = muted || none ? K_FAINT : theme->aux, tc = sel ? K_BG : muted || none ? K_DIM : tk;   /* lint_contrast: tk draws lines, tc the text */
        if (sel)
            cv_round(x, y - 1, 39, 11, 3, muted || none ? K_DIM : tk);
        text_c_b(x + 8, y - 3, &FONT_XS, mod ? S_MD : i ? S_TH : S_CO, tc);
        if (none)
            bpe_cat(t, S_LIT_10);
        else
            num_s((uint32_t)(mod ? m : seq.ppat[tr] % NPATT + 1), bpe_cat(t, S_P_2));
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
    ui_r(168, 4, 1, HRC(112, 0, CK_LINE));
    ui_tb(204, 8, cue == 0xFF || cue == sc ? S_SCENE_3 : scene_at_name(seq.cue_end + 1), FSPEC(FT_XS, AL_C, CK_DIM));
    num_s((uint32_t)sc + 1u, t);
    text_c(204, 24, &FONT_L, t, playing() ? K_NOW : K_TEXT);
    if (cue != 0xFF && cue != sc) {
        num_s((uint32_t)cue + 1u, t);
        ui_t(204, 62, t, FSPEC(FT_B, AL_C, CK_TEXT));
        if (left >= 0) {                         /* when it comes: the beats left, a bar counting down */
            int span = seq.cue_end == 1 ? (int)seq.bar_len : (int)seq_bar_six(&pats) * (seq.cue_end ? seq.cue_end : 1), beats = (left + 4) / 4;
            int32_t w = 48 * (left + 1) / (span > 0 ? span : 16);
            bpe_cat(num_s((uint32_t)beats, bpe_cat(t, S_IN_2)), beats == 1 ? S_BEAT : S_BEATS);
            ui_t(204, 74, t, FSPEC(FT_XS, AL_C, CK_DIM));
            ui_r(180, 87, 48, HRC(2, 0, CK_PANEL2));
            ui_r(180, 87, w < 48 ? w : 48, HRC(2, 0, CK_NOW));   /* (ours: left is the sequencer's latched bar, span the
                                                  * stored one's, a sixteenth apart after a change from 7/4 to 3/4) */
        }
    } else if (meter_of(pats.song.meter) != MET_44)   /* (its time signature, 4/4 not said) */
        ui_t(204, 62, METER_NAME[meter_of(pats.song.meter)], FSPEC(FT_XS, AL_C, CK_DIM));
    for (int i = 0; i < NSCENE; i++) {               /* the 32 scenes, the white keys' page marked at its left */
        int32_t x = 176 + (i % 8) * 7, y = 92 + (i / 8) * 7;
        cv_round(x, y, 5, 5, 1, pats.scene[i].used ? (i == sc ? K_NOW : K_DIM) : K_LINE);
        if (i == cue && cue != sc)
            ui_fr(x, y, 5, HFR(5, 1, CK_TEXT, CK_BG));
    }
    ui_r(172, 92 + ui.scene_pg * 14, 2, HRC(12, 0, CK_DIM));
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
        h = hash_u(h, sg->slot[i].scene | (uint32_t)sg->slot[i].rep << 8 | (uint32_t)sg->slot[i].rise << 16);
    if (!begin_main(h))
        return;
    if (!sg->len) {
        ui_tb(120, LY(40, 18), S_NO_SCENES_IN_THE_SONG_YET, FSPEC(FT_B, AL_C, CK_TEXT));
        text_c_b(120, LY(62, 48), LY(&FONT_S, F_CAP), ui.scene_pg ? S_PRESS_A_WHITE_KEY_TO_ADD_SCENE_17_32 : S_PRESS_A_WHITE_KEY_TO_ADD_SCENE_1_16, K_DIM);
        cv_blit(0, MAIN_Y);
        return;
    }
    for (int i = top; i < top + 16 && i <= sg->len; i++) {
        int32_t x = 8 + (i - top) % 4 * 57, y = 6 + (i - top) / 4 * 27;
        int on = seq.song_on && playing() && i == pp;
        if (i == sg->len) {
            cv_frame(x, y, 52, 22, 5, i == cur ? K_SEL : K_LINE, K_BG);
            ui_tb(x + 26, y + 3, sg->loop ? S_LOOP : S_END, FSPEC(FT_XS, AL_C, CK_DIM));
            continue;
        }
        cv_round(x, y, 52, 22, 5, on || i == cur ? (i == cur ? K_SEL : K_NOW) : K_PANEL);
        if (on || i == cur)                          /* (the frame: the playing one's ink, the picked one's) */
            ui_r(x + 2, y + 2, 48, HRC(18, 4, CK_PANEL));
        if (on) {                                    /* playing: a bar along its foot fills as it plays, to the step */
            ui_r(x + 6, y + 17, 40, HRC(3, 0, CK_PANEL2));
            if (fill > 0)
                ui_r(x + 6, y + 17, fill * 40 / 48, HRC(3, 0, CK_NOW));
        }
        num_s((uint32_t)sg->slot[i].scene + 1u, bpe_cat(t, S_S));
        ui_t(x + 6, y + 3, t, FSPEC(FT_B, AL_L, CK_TEXT));
        if (sg->slot[i].rise)                        /* a riser into it: a wedge rising to its left edge */
            for (int c = 0; c < 5; c++)
                ui_r(x - 5 + c, y + 20 - (c * 2 + 2), 1, HRC(c * 2 + 2, 0, CK_NOW));
        num_s((uint32_t)sg->slot[i].rep, t);         /* its bars (the BARS knob names them) */
        text_r(x + 47, y + 4, &FONT_XS, t, on ? K_TEXT : K_DIM);
    }
    if (seq.cl_on && playing() && seq.cl_slot < sg->len) {   /* a change looping (SEQ + PLAY): into which slot, under
                                                              * the slots shown (four rows: no room, the header said it) */
        int rows = ((sg->len - top < 16 ? sg->len - top : 15) / 4) + 1;
        int32_t y = (int32_t)MAIN_H - (int32_t)FONT_XS.h;
        if (y >= 6 + (rows - 1) * 27 + 22 + 2) {
            num_s((uint32_t)seq.cl_slot + 1u, bpe_cat(t, S_LOOPING_INTO_SLOT));
            ui_t(8, y, t, FSPEC(FT_XS, AL_L, CK_NOW));
        }
    }
    cv_blit(0, MAIN_Y);
}

/* Steps: what a press writes and the bars' squares, then the bar's 16 cells */
#define ST_X 4
#define ST_CW 29
/* large type: the sound and the bars on the tag (tag_steps), the cells shorter and their rows closer (today's faces) */
#define ST_Y (LARGE ? 2 : 22)       /* (large type: 2 px under the header) */
#define ST_CH 46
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
static const char *const CH_SUF[CQ_N - 1] = {"", "m", "7", "maj7", "m7", "dim", "aug", "sus2", "sus4", "dim7",
                                             "m7b5", "6", "m6", "add9", "madd9", "7sus4", "mMaj7", "5", "9", "m9"};
static const char *const CH_SHORT[CQ_N - 1] = {"", "m", "7", "M7", "m7", "o", "+", "s2", "s4", "o7",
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
static const char *chord_shape_name(const uint8_t *notes, int n)
{
    int root = 0, sh = chord_find(notes, n, &root);
    return !sh ? 0 : sh == CQ_MAJ ? "maj" : CH_SUF[sh - 1];
}
/* a chord's name ("Cm7", "Bdim7") after "chord: " and before its notes, or nothing when its notes make no shape */
static char *chord_name(const uint8_t *notes, int n, char *e)
{
    int root = 0, sh = chord_shape(notes, n, &root);
    return sh ? bpe_cat(s_cat(s_cat(e, NOTE_NAME[root]), CH_SUF[sh - 1]), S_LIT_18) : e;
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
            e = bpe_cat(e, S_LIT);
        e = note_name(notes[i], e);
        more = e;
        if (nall - (shown + 1)) {
            e = bpe_cat(e, S_LIT_PLUS);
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
        e = bpe_cat(e, S_LIT_PLUS);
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
            e = bpe_cat(e, S_LIT_PLUS);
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
 * new one are drawn each into a canvas of its own (27 x 46) and sent whole, one transfer each (~0.5 ms); anything else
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
            num_s((uint32_t)more, bpe_cat(t, S_LIT_5));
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
    if (!begin_main(h))
        return;
    cells_whole(still, h, pos);
    num_s((uint32_t)pats.scene[cur_scene()].weave % NPATT + 1u, bpe_cat(t, S_WEAVE_P));
    if (band == &BANDS[0])                           /* (large type: the cells from the top; the knob says the pattern) */
        ui_t(ST_X + 2, 0, t, FSPEC(FT_XS, AL_L, CK_TEXT));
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
            s_cat(nm, EG_NAME[proj.trk[trk].par[TP_ENGINE] % NENGINE]);
    }
    if (copy_step_live(trk)) {                    /* the copy: the step it came from, then its content, then
                                                  * whatever room is left for the name - the notes, a kit's the
                                                  * sounds on it, a throw's the effect. The tail is written first, so a
                                                  * cut never takes it: the line is 162 px from x=6 to the bar
                                                  * squares (176), the name is cut at 60, and the content gets the
                                                  * rest */
        const step_t *st = pst(&pats.pat[clip_trk][clip_pat], clip_from);
        char *b;
        int32_t room;
        int n = 0;
        b = num_s((uint32_t)clip_from + 1u, bpe_cat(t, S_S));
        b = bpe_cat(b, S_LIT_4);                   /* (s_cat writes at the pointer: b, not t) */
        if (content_kind(clip_trk) == CK_SOUNDS) {   /* (a kit's step holds sound bits: its key names, by key;
                                                      * the model is the track's knob, not the step's) */
            uint32_t m = kit_mask(st);
            for (int k = 0; k < NDRUM; k++)
                if ((m >> k & 1u) && (int32_t)(b - t) + (n ? 1 : 0) + (int32_t)s_len(DL_SOUND_NAME[k]) <= 34) {
                    if (n++)                    /* (t is 40: 34 leaves the cut its " ...") */
                        b = bpe_cat(b, S_LIT);
                    b = s_cat(b, DL_SOUND_NAME[k]);
                }
        } else if (content_kind(clip_trk) == CK_EFFECT) {   /* (a throw's step holds an effect id + 1, as ui.in.rem_fx
                                                             * does: the THROW page's words for that effect) */
            int fx = st->note[0] - 1;
            if (PX_VALID(fx)) {
                n = 1;
                b = s_cat(b, PUNCH_NAME[fx & 15]);
                b = bpe_cat(b, fx >= PX_MEL ? S_MELODIC_2 : S_DRUMS_2);
            }
        } else
            for (int i = 0; i < SN && st->note[i]; i++) {
                if (n++)
                    b = bpe_cat(b, S_LIT);
                b = note_name(st->note[i], b);
            }
        if (!n)                                /* (the source was cleared since it was copied) */
            b = bpe_cat(b, S_LIT_10);
        cut_dots(nm, 60, NAME_LEN + 2);        /* (the callers' buffers: nm is NAME_LEN + 2, t is 40) */
        room = 154 - text_w(&FONT_XS, nm);     /* (168 − x, x = 6 + the name + 8) */
        cut_dots(t, room, 40);
        return;
    }
    if (!is_aux(trk)) {
        if (is_drum(trk)) {
            e = s_cat(t, DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]);
            if (shown_own(trk))                      /* (its own length: "hat 12") */
                num_s((uint32_t)shown_own(trk), bpe_cat(e, S_LIT));
            return;
        }
    } else if (trk == AUX_PUNCH) {
        e = bpe_cat(t, S_FX_2);
        if (ui.in.rem_fx && PX_VALID(ui.in.rem_fx - 1))
        {
            e = s_cat(e, PUNCH_NAME[(ui.in.rem_fx - 1) & 15]);
            if (ui.px_mode & PXB_ON)
                s_cat(e, " (both)");
            else
                bpe_cat(e, ui.in.rem_fx - 1 >= PX_MEL ? S_MELODIC_2 : S_DRUMS_2);
        }
        else
            bpe_cat(e, S_PLAY_A_KEY_ON_EDIT_FIRST);
        return;
    } else
        e = bpe_cat(t, S_CHORD_2);
    for (int i = 0; i < ui.in.nrem && i < SN && (is_aux(trk) || pl_type(trk) != PL_RAND); i++) {
        if (i)
            e = bpe_cat(e, S_LIT);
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
     * at the left, the tricks' letters at the right), the length's bar (42-43). A line is at most ST_TW wide. */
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
            text_c_b(x + ST_MID, y + ST_L1, &FONT_XS, S_ON, implicit ? dim : fg);
            if (!implicit) {                     /* its register: the octave its note sets (4: C4, a plain tap) */
                char o[4];
                num_i((st->note[0] ? st->note[0] : 60) / 12 - 1, o);
                cell_line2(x, y, o, dim, bg);
            }
        } else if (trk == AUX_PUNCH) {
            int fx = st->note[0] - 1;
            /* the effect in capitals (no descender to meet the line under it), three letters, over its group */
            static const char *const PX_CELL[NPUNCH] = {"MUT", "STU", "REP", "ECH", "BLD", "FLR", "JMB", "WBL",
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
                     * 27 px cell (29 apart) whose line is ST_TW (21) clear of a held cell's frame. Upstream checks
                     * none of them: madd9 runs into the cells either side, m7b5 to this one's edge, add9 onto a
                     * held cell's frame, mM7 flush against it. The name is not lost: the chord editor and the strum
                     * player name it in full (chord_name) */
                    if (text_w(&FONT_XS, l2) > ST_TW)
                        cell_note(st->note[0], l1), num_s((uint32_t)nn - 1u, bpe_cat(l2, S_LIT_5));
                } else
                    cell_note(st->note[lo], l2), c2 = dim;
            } else {                             /* the first note; under it the second, or "+3": three more */
                cell_note(st->note[0], l1);
                if (nn == 2)
                    cell_note(st->note[1], l2);
                else if (nn > 2)
                    num_s((uint32_t)nn - 1u, bpe_cat(l2, S_LIT_5));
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
static void draw_steps_as(void);
static void draw_steps(void) { draw_steps_as(); }   /* (large type's swap gone: rated-320) */
static void draw_steps_as(void)
{
    if (sel_trk() == AUX_WEAVE) {
        draw_weave_steps();
        return;
    }
    if (pat_none(sel_trk())) {                   /* "-": no pattern in this scene, so no steps to show */
        const uint32_t h = hash_u(hash_u(2166136261u, 0x58u), (uint32_t)sel_trk() | (uint32_t)cur_scene() << 4);
        char t[64];                                  /* (a track's name and the 49 characters after it) */
        if (!begin_main(h))
            return;
        ui_tb(12, LY(40, 6), S_NO_PATTERN_2, FSPEC(FT_L, AL_L, CK_TEXT));   /* (large type: above the sound's row) */
        t[0] = 0;
        bpe_cat(s_cat(t, TRACK_NAME[sel_trk()]), S_IS_STOPPED_IN_THIS_SCENE_TURN_KNOB_1_TO_CHOOSE);
        wrap(12, LY(80, 40), 216, LARGE ? &LFONT_S : &FONT_XS, t, K_DIM);
        cv_blit(0, MAIN_Y);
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
    h = hash_pat(h, tp);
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
        ui_tb(120, 62, S_HAS_NO_STEPS_TURN_ALGORITHM, FSPEC(FT_S, AL_C, CK_DIM));
        cv_blit(0, MAIN_Y);
        return;
    }
    for (int i = 0; i < 16; i++)
        h = hash_u(h, step_has_lock(pats.lane, trk, pt, ui.in.bar * 16 + i));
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
    if (!begin_main(h))
        return;
    cells_whole(still, h, pos);
    if (band == &BANDS[0]) {                         /* the sound and what a step takes (large type: on the tag) */
        char nm[NAME_LEN + 2];
        int32_t x = ST_X + 2;
        steps_head(trk, nm, t);
        const int32_t lim = copy_step_live(trk) ? 168 : nm[0] ? 168 : 232,
                      tw = t[0] ? text_w(&FONT_XS, t) + 8 : 0;   /* (the note whole, the name in what is left: a long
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
            int32_t x = 175 + (b - g) * 15;          /* (14 wide: two digits from bar 10) */
            const uint16_t f = b == pb && playing() ? K_NOW : b < nb ? K_DIM : K_LINE;
            cv_round(x - 1, 0, 14, 15, 4, f);
            if (b == ui.in.bar)
                cv_frame(x - 1, 0, 14, 15, 4, K_SEL, f);
            num_s((uint32_t)b + 1u, t);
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

/* the engines' pictures (local fork, rated-320, 2026-11-03: the synth engines' drawn models gave way to their waveform,
 * pic_scope; the sample, slice, kit and MIDI pictures stay, each follows its four knobs, p[TP_E1..E4], 0..127) */
/* the engine pictures move while the track sounds and rest when it is quiet: their clock (pic_f) runs only then, and
 * pic_lvl is the track's level (eng_peak, held and falling: a plucked string rings and settles with its note) */
static uint32_t pic_f;
static float pic_lvl;
/* pic_clock's own: the frame it last ran in, the phase in frames and the speed 0..1 it eases, and the track they are for
 * (file scope, not the function's: a reset starts the frame count over and these must go with it — bands_forget) */
static uint32_t pic_last;
static float pic_ft, pic_spd;
static int pic_shown = -1;
/* (the load guard) the frames picture's phase while MOD VIEW is held off by the load: the one moment it was at when the
 * guard tripped, not advanced, used by both the redraw comparison and the drawing. Every MOD VIEW value stops under the
 * guard, and this picture's ripple is one of them; the knob's values still change, so an explicit edit still draws it.
 * bands_forget clears it with the rest (a reset starts the frame count over) */
static uint32_t wt_still_f;
static int wt_still_on;
/* (local fork, rated-320) the synth engines' picture: the track's voices summed as they sound (synth.c's scope: before
 * the pan, the sends), about two periods of its lowest note (scope_view.h: a low one, half of what is read), held still
 * from frame to frame, so a held note or chord stands and a knob's turn shows in a few frames; the height follows the
 * loudest. No voice: the line alone. Read once a frame (every band of the frame draws the same wave, as everything
 * drawn_take copies: read again in each 40-row band, the wave tore across them) */
static void pic_scope(int32_t x0, int32_t y0, int32_t w, int32_t h)
{
    static scope_view_t v;
    static uint32_t read_frame = 0xFFFFFFFFu;
    static int8_t trk = -1;
    const float cy = (float)(y0 + h / 2), amp = (float)(h / 2 - 6);
    pen_t pn = {0};
    ui_r(x0, y0 + h / 2, w, HRC(1, 0, CK_LINE));
    if (w > SV_W)
        w = SV_W;
    if (read_frame != ui.frame) {
        static int16_t sb[SCOPE_SHOW];
        float hz = 0.0f;
        int n = engine_scope_read(sb, SCOPE_SHOW, &hz);
        if (trk != sel_trk() || ui.frame - read_frame > 30u)   /* (another track, or back on the page: nothing to follow) */
            v.on = 0;
        trk = (int8_t)sel_trk();
        read_frame = ui.frame;
        scope_view(&v, sb, hz > 0.0f ? n : 0, hz > 0.0f ? (int)((float)SCOPE_RATE / hz + 0.5f) : 0);
    }
    for (int32_t x = 0; v.on && x <= w; x++)
        pen_to(&pn, (float)(x0 + x), cy - (float)v.y[x] * (1.0f / 16384.0f) * amp, v.loud ? K_NOW : K_DIM);
}

/* the drumline: eleven pads, each key's model, the shown one ringed, hits flashing (pad_a: drawn_take's) */
#define PIC_VEILED 0xFFFFFFFFu                       /* pic_drumline's f: a silent kit's faint pads */
static void pic_drumline(int32_t x0, int32_t y0, int32_t w, int32_t h, const uint8_t *p, uint32_t f)
{
    int32_t pw = w / 6, ph = h / 2;
    for (int k = 0; k < DL_NSOUND; k++) {
        int32_t x = x0 + (k % 6) * pw + 2, y = y0 + (k / 6) * ph + 2;
        if (f == PIC_VEILED) {                       /* a silent kit: the pads faint and bare, under kit_silent_veil */
            cv_rect(x, y, pw - 4, ph - 4, col_mix(K_PANEL, K_BG, 10));
            continue;
        }
        uint32_t a = pad_a(k);                       /* the flash fades (a retrigger brightens it: no dark frame
                                                      * between two hits) */
        static const char *const PAD[] = {"kick", "snare", "hat", "clap", "shakr", "tamb", "strng", "cong", "tom", "fm",
                                             "-", "xkick", "xsnr", "xhat", "xclap", "xtom", "xrim", "xfm",
                                             "xnois", "clang", "sophi"};   /* (10, the sample model's hole: "-" is its
                                                                                 * label; a saved kit, a lane or a
                                                                                 * host script can still hold it) */
        static const char *const PAD4[] = {"kick", "snr", "hat", "clap", "shk", "tmb", "strg", "cga", "tom", "fm",
                                              "-", "xkck", "xsnr", "xhat", "xclp", "xtom", "xrim", "xfm",
                                              "xnoi", "clng", "soph"};   /* (large type:
                                                                                         * four letters at most) */
        _Static_assert(sizeof PAD / sizeof PAD[0] == NDM && sizeof PAD4 / sizeof PAD4[0] == NDM, "a pad name for each model");
        const char *nm = (LARGE ? PAD4 : PAD)[p[TP_DRUM(k, DP_MODEL)] % NDM];
        char t[4];
        uint16_t base = k == ui.in.dsound ? K_PANEL2 : K_PANEL;
        /* (between its two colors the flash is as light as either ink: black or white there, whichever is read) */
        const uint16_t fill = col_mix(base, K_NOW, a), fg = !a ? K_TEXT : a == 16u ? K_BG : ink_on(fill);
        cv_round(x, y, pw - 4, ph - 4, 4, fill);
        if (k == ui.in.dsound)
            cv_frame(x, y, pw - 4, ph - 4, 4, K_SEL, fill);
        if (LARGE) {                                 /* large type: the name alone, the pads in the black keys' order */
            const felucca_font_t *pf = text_w(&FONT_XS, nm) <= pw - 8 ? &FONT_XS : &LFONT_S;   /* (2 px each side) */
            text_c(x + (pw - 4) / 2, cap_y(y, ph - 4, pf), pf, nm, fg);
            continue;
        }
        {
            int32_t tw = text_w(&FONT_XS, nm);
            text_fit(tw <= pw - 9 ? x + (pw - 4 - tw) / 2 : x + 3, y + (ph - 4) / 2 - 6, &FONT_XS, nm, pw - 9, fg);
        }
        num_s((uint32_t)k + 1u, t);
        cv_text(x + 3, y, &FONT_XS, t, !a && k != ui.in.dsound ? K_DIM : fg);
    }
}
/* a silent kit (three kits sound at once): over its faint pads (pic_drumline PIC_VEILED), a box saying why */
static void kit_silent_veil(int32_t x0, int32_t y0, int32_t w, int32_t h)
{
    int32_t bw = w - 40, bh = LARGE ? 64 : 46, bx = x0 + (w - bw) / 2, by = y0 + (h - bh) / 2;
    ui_fr(bx, by, bw, HFR(bh, 6, CK_REC, CK_BG));
    ui_tb(bx + bw / 2, by + (LARGE ? 8 : 6), S_SILENT, FSPEC(FT_B, AL_C, CK_REC));
    ui_tb(bx + bw / 2, by + (LARGE ? 36 : 26), S_ONLY_3_KITS_PLAY, FSPEC(FT_S, AL_C, CK_TEXT));
}
static void pic_clock(int trk)                       /* (the clock eases out: its speed follows the sound up at once and
                                                      * down over ~half a second, so a picture slows to rest, not stops) */
{
    float q = (float)ui_peak[trk] * (1.0f / 16383.5f);   /* (meters_take's) */
    if (trk == pic_shown && ui.frame == pic_last)    /* once a frame (a draw may run more than once in one) */
        return;
    if (trk != pic_shown) {                          /* another track: its own level and speed, not the last one's fade */
        pic_shown = trk;
        pic_lvl = 0.0f;
        pic_spd = q > 0.005f ? 1.0f : 0.0f;
    }
    pic_lvl = fm_maxf(fm_minf(q * 2.0f, 1.0f), pic_lvl * 0.86f);
    if (pic_lvl < 0.01f)
        pic_lvl = 0.0f;
    pic_spd += ((pic_lvl > 0.0f ? 1.0f : 0.0f) - pic_spd) * (pic_lvl > 0.0f ? 0.5f : 0.06f);
    if (pic_spd < 0.02f && pic_lvl <= 0.0f)
        pic_spd = 0.0f;
    pic_ft += pic_spd * (float)(ui.frame - pic_last);
    if (pic_ft >= 16777216.0f)                       /* (a float counts whole frames exactly to 2^24) */
        pic_ft -= 16777216.0f;
    pic_f = (uint32_t)pic_ft;
    pic_last = ui.frame;
}
#ifdef PLAT_HOST
/* (frames.xy) the between-slice fixture's state (par_now: a lock landing inside one banded draw) */
static int wt_between_p = -1, wt_between_v, wt_between_landed;
static uint32_t wt_between_frame = 0xFFFFFFFFu;
static int wt_between_reads;
#endif
/* a track's parameters as they sound now: its own, a lock's or a motion's value over each (engine_live): what the
 * pages' pictures draw, so a recorded motion moves them as it plays back (one buffer: one track at a time) */
static const uint8_t *par_now(int trk)
{
    static uint8_t now[NTP];
    const uint8_t *par = proj.trk[trk].par;
    for (int i = 0; i < NTP; i++) {
        int lv = engine_live(trk, i);
        now[i] = lv >= 0 ? (uint8_t)lv : par[i];
    }
    for (int k = 0; mv.of == trk && k < 2; k++)      /* MOD VIEW: a mod envelope's knob where it sounds (the scan's frame) */
        if (mv.mp[k] >= 0 && mv.mp[k] < NTP) {
            const tp_info_t *in = tp_info_par(mv.mp[k], par);
            now[mv.mp[k]] = (uint8_t)clampi(now[mv.mp[k]] + f_floor(mv.moff[k] + 0.5f), in->lo, in->hi);
        }
#ifdef PLAT_HOST
    /* (frames.xy) the between-slice fixture: a lock's new value, landing on this function's second read of the frame it
     * is armed in and staying — a lane's step changing inside one banded draw, which the interrupt writes and this
     * reread carries. 0: none. It is here because here is where the frames picture's bytes are read a slice at a time;
     * the device never sees it */
    if (wt_between_p >= 0 && wt_between_p < NTP) {
        if (wt_between_landed)
            now[wt_between_p] = (uint8_t)wt_between_v;
        else {
            if (wt_between_frame != ui.frame) {
                wt_between_frame = ui.frame;
                wt_between_reads = 0;
            }
            if (++wt_between_reads > 1) {
                wt_between_landed = 1;
                now[wt_between_p] = (uint8_t)wt_between_v;
            }
        }
    }
#endif
    return now;
}
/* the wavetable engine's picture (upstream's pic_wave, b164205 app/pages.c:3910): its values, one moment's */
typedef struct { int table; float scan, warp, depth, rate; } wave_t;
/* those values: the sounding voice's when MOD VIEW is reading this track (the engine's tuple, from one copy of
 * synth_mod), the panel's otherwise — every one of them from one side or the other and never a mix. The gate is
 * of == trk && fr_ok and not fr_ok alone: with MOD VIEW off the engine publishes nothing and mod_take clears only of,
 * so a stale tuple would draw another moment's data. The voice's three are wt_prep's own numbers, read out of the
 * voice's ex[] (a second derivation could disagree with it in the low bits, and then the picture would not be the
 * sound); the panel's are what wt_prep would make of the four bytes at any note's rate, upstream's formulas. The table
 * is the one wt_table_of names either way: two bytes can name one table, and the hash takes the table it names */
static wave_t wave_now(int trk, const uint8_t *p)
{
    wave_t v;
    if (mv.of == trk && mv.fr_ok) {
        v.table = wt_table_of((int)mv.fr_table);
        v.scan = mv.fr_scan01;
        v.warp = mv.fr_warp;
        v.depth = mv.fr_depth;
        v.rate = mv.fr_rate;
    } else {
        float dr = (float)p[TP_E4] * (1.0f / 127.0f);
        v.table = wt_table_of(p[TP_E1]);
        v.scan = (float)p[TP_E2] * (1.0f / 127.0f);
        v.warp = 0.5f + (float)p[TP_E3] * (1.0f / 127.0f) * 0.45f; /* (frames.h wt_prep's ex[4]) */
        v.depth = dr * dr * 0.6f;                                 /* (ex[6]) */
        v.rate = dr > 0.001f ? fm_exp2f(-7.0f + 8.0f * dr) : 0.0f; /* (ex[5] / ex[0]: the ripple's own cycle) */
    }
    return v;
}
/* the frames picture's values for this frame and track, resolved once: par_now() rereads the interrupt's locks and
 * motions on every call, and a banded canvas calls draw_engine once a slice, so a lock landing inside one banded draw
 * would give the band's later slices a different moment — the band would hold a mix, and the next frame (whose first
 * slice already reads the new value, as the record does) would skip it and leave the mix on the screen. One resolution,
 * and every slice of the frame compares and draws it, so the record begin_main_wave keeps and the pixels it blits are
 * always the same moment's. Everything else the picture reads is settled before the first slice too: mv in mod_take
 * (before any drawing), pic_f in pic_clock (once a frame), and the track and the page in the input (before the draw) —
 * which is why the frame and the track are the whole key */
static wave_t wave_frame;
static uint32_t wave_frame_n = 0xFFFFFFFFu;
static int wave_frame_trk = -1;
static wave_t wave_this_frame(int trk, const uint8_t *p)
{
    if (wave_frame_n != ui.frame || wave_frame_trk != trk) {
        wave_frame_n = ui.frame;
        wave_frame_trk = trk;
        wave_frame = wave_now(trk, p);
    }
    return wave_frame;
}
/* (ui_init) everything the bands remember against the frame counter, forgotten: a reset starts it over (ui_init zeroes
 * ui.frame), so a value keyed on the old numbers can be taken as this frame's — the frames picture would paint the
 * moment before the reset (res 1's first Engine frame: the pre-reset scan, 2,686 wrong bytes), and the pictures' clock
 * would read a negative delta (last 211 against frame 0, with the speed still up: the phase driven to 4,278,190,080,
 * about 255 draws to come back). ui.sig is zeroed with the rest of ui, so the bands are drawn again either way; it is
 * these memories that must not survive */
static void bands_forget(void)
{
    wave_frame_n = 0xFFFFFFFFu;
    wave_frame_trk = -1;
    pl_started = 0;                                  /* (a reset starts ui.frame over: these memories must not match) */
    pl_trk = -1;
    pl_oct = 0x7F;
    pl_att = 0;
    for (int i = 0; i < 27; i++)
        pl_lit[i] = 0;
    pic_last = 0;
    pic_ft = 0.0f;
    pic_spd = 0.0f;
    pic_shown = -1;
    pic_lvl = 0.0f;
    pic_f = 0;
    wt_still_on = 0;
}
/* the two pictures the same: every value to the bit (the drawing takes nothing else) */
static int wave_is(const wave_t *a, const wave_t *b)
{
    return a->table == b->table && a->scan == b->scan && a->warp == b->warp && a->depth == b->depth &&
           a->rate == b->rate;
}
/* the wavetable band's own "this is already drawn", the one page whose picture does not go through begin_main's 32-bit
 * key: four floats and a table index have no injective 32-bit encoding, and a collision leaves a changed picture undrawn
 * (two legal silent settings, (4,61,27,0) and (5,73,117,0), did) — so the values and the clock's state are compared
 * exactly against what the band holds. h is everything else the band shows (the track, the engine, the page's sound,
 * the track's name) and is the framework's witness that the band is still this page's, as it is for every page: another
 * page's draw replaces ui.sig[1], so the band is drawn again even when these values have not moved.
 * A banded canvas is drawn in several passes with the signatures restored between them (gfx_bands), which is why a
 * second call in the same frame draws: it is the next slice's, and only a frame the values have not moved in is one
 * draw. wt_pic_table / wt_pic_draws are the host's checks: the table the band keyed and drew (wt_table_of's, never the
 * raw byte — the clamp lives here, where the key and the drawing are), and how many frames it has been drawn in; the
 * device has neither, nor the two stores */
static wave_t drawn_wave;                        /* (the values the band holds) */
static uint32_t drawn_clock;                     /* (pic_f while the ripple is in the picture; else WT_NO_CLOCK) */
static uint32_t drawn_frame;                     /* (the frame the band was last drawn in) */
static int drawn_ok;
#ifdef PLAT_HOST
static int32_t wt_pic_table = -1;
static uint32_t wt_pic_draws;
#endif
#define WT_NO_CLOCK 0xFFFFFFFFu
static int begin_main_wave(uint32_t h, const wave_t *v, uint32_t f)
{
    uint32_t clock = v->rate > 0.0f ? f : WT_NO_CLOCK;   /* (the ripple slides only while the clock runs) */
    if (drawn_ok && ui.sig[1] == h && drawn_clock == clock && wave_is(&drawn_wave, v) && drawn_frame != ui.frame)
        return 0;                                    /* (this frame has not drawn it, and nothing it shows moved) */
    drawn_ok = 1;
    drawn_wave = *v;
    drawn_clock = clock;
#ifdef PLAT_HOST
    wt_pic_table = v->table;
#endif
    if (drawn_frame != ui.frame) {                   /* (a frame's first draw of it: the rest are its slices) */
        drawn_frame = ui.frame;
#ifdef PLAT_HOST
        wt_pic_draws++;
#endif
    }
    ui.sig[1] = h;
    cv_begin(240, MAIN_H, K_BG);
    return 1;
}
/* the table's sixteen frames stacked front (scan 0) to back, faint; the frame the scan reads drawn bright at its place
 * in the stack, bent about warp (frames.h wt_run) and pushed by the ripple's second cycle, which slides at rate while
 * the track sounds (f: pic_clock). The read is the engine's own (synth.h wt_value), so the picture cannot be a scale of
 * its own */
static void pic_wave(int32_t x0, int32_t y0, int32_t w, int32_t h, wave_t v, uint32_t f)
{
    float wp = v.warp, ka = 0.5f / wp, kb = 0.5f / (1.0f - wp);
    float depth = v.depth, rate = v.rate, mp0 = (float)f / 90.0f;
    int32_t dx = 40, dy = 22, ww = w - dx;
    float amp = (float)(h - dy - 6) / 2.0f, cy0 = (float)(y0 + h) - amp - 3.0f;
    if (!synth_wt)                       /* no tables (the region has none): no curve, and no word or fallback in its place */
        return;
    for (int32_t fr = WT_FRAMES - 1; fr >= 0; fr--) {
        pen_t pn = {0};
        float d = (float)fr / (float)(WT_FRAMES - 1), ox = (float)x0 + d * (float)dx, cy = cy0 - d * (float)dy;
        for (int32_t x = 0; x <= ww; x += 3)
            pen_to(&pn, ox + (float)x, cy - wt_value(v.table, d, (float)x / (float)ww) * amp, K_FAINT);
    }
    {
        pen_t pn = {0};
        float ox = (float)x0 + v.scan * (float)dx, cy = cy0 - v.scan * (float)dy;
        for (int32_t x = 0; x <= ww; x++) {
            float ph = (float)x / (float)ww, q = ph < wp ? ph * ka : 0.5f + (ph - wp) * kb;
            if (rate > 0.0f)
                q += depth * fm_sin_turns(mp0 + ph * rate);
            pen_to(&pn, ox + (float)x, cy - wt_value(v.table, v.scan, q) * amp, K_NOW);
        }
    }
}
/* the MIDI engine: a MIDI port in the middle, lit as a note goes out; its eight knobs' values as thin bars either
 * side, four and four, each with its CC under it, the page's four bright */
static void pic_midi(int32_t x0, int32_t y0, const uint8_t *p, int second, int hit)
{
    static const int8_t PIN[5][2] = {{-13, 0}, {-9, -9}, {0, -13}, {9, -9}, {13, 0}};   /* DIN-5, 180 degrees */
    int32_t cx = 120, cy = y0 + 30;
    char t[8];
    for (int k = 0; k < 8; k++) {
        int v = p[k < 4 ? TP_E1 + k : TP_X1 + k - 4], hb = 1 + v * 55 / 127, on = (k >= 4) == (second != 0);
        int32_t x = k < 4 ? x0 + k * 20 : 2 * cx - 4 - x0 - (7 - k) * 20;   /* (the right four: the left's mirror) */
        ui_r(x, y0, 4, HRC(56, 2, CK_LINE));
        cv_round(x, y0 + 56 - hb, 4, hb, 2, on ? K_NOW : K_FAINT);
        num_s(p[midi_cc_par(k)] % NMIDI_CC, t);
        text_c(x + 2, y0 + 62, &FONT_XS, t, on ? K_TEXT : K_DIM);
    }
    cv_round(cx - 25, cy - 25, 50, 50, 25, hit > 40 ? K_NOW : K_LINE);
    cv_round(cx - 21, cy - 21, 42, 42, 21, hit > 40 ? K_NOW : K_BG);
    cv_round(cx - 3, cy + 18, 6, 5, 1, hit > 40 ? K_BG : K_LINE);   /* the key */
    for (int i = 0; i < 5; i++)
        cv_round(cx + PIN[i][0] - 2, cy + PIN[i][1] - 2, 5, 5, 2, hit > 40 ? K_BG : K_TEXT);
}
/* (local fork) the synth engines' picture is their waveform (pic_scope): the scope runs only while a frame draws it
 * (scope_idle: else the voices of the track last shown were copied for nothing). frames is not one of them: its picture
 * is the table (pic_wave) and needs no capture */
static uint32_t scope_seen = 0xFFFFFFFFu;
static int eg_scoped(int e) { return eg_synth(e) && e != EG_FRAMES; }
static void scope_idle(void)                     /* (once a frame, after the drawing) */
{
    if (scope_seen != ui.frame)
        engine_scope(-1);
}
static void draw_engine(void)
{
    int trk = sel_trk(), eg = proj.trk[trk].par[TP_ENGINE] % NENGINE;
    const uint8_t *p = par_now(trk);
    wave_t wv = {0, 0.0f, 0.0f, 0.0f, 0.0f};       /* (frames: one moment's values, for the hash and the drawing) */
    uint32_t h, pf;
    int pic_moves = eg != EG_FRAMES && eg != EG_DRUMLINE;   /* (its picture follows the clock and the level: the two
                                                      * pictures that do not -- the wavetable's and the kit's -- keep
                                                      * both out of the band's key, so the page is not redrawn for a
                                                      * phase it never draws) */
    engine_scope(eg_scoped(eg) ? trk : -1);
    scope_seen = ui.frame;
    pic_clock(trk);
    pf = pic_f;
    if (eg == EG_FRAMES && mv_guard) {               /* the guard holds MOD VIEW off: the picture's phase is the one
                                                      * moment it was at, for the comparison and the drawing alike
                                                      * (the knob's values can still change, and still draw) */
        if (!wt_still_on) {
            wt_still_f = pic_f;
            wt_still_on = 1;
        }
        pf = wt_still_f;
    } else {
        wt_still_on = 0;
    }
    h = hash_u(hash_u(2166136261u, 0xE0u), (uint32_t)trk | (uint32_t)eg << 4 | (uint32_t)ui.in.dsound << 8 |
                                          (pic_moves ? (pic_f / 2) << 12 : 0u));
    if (eg == EG_FRAMES) {                           /* the wavetable picture follows the voice, not the clock: its
                                                      * values (the voice's, or the panel's when MOD VIEW is not reading
                                                      * it) and, while the ripple slides, the frame it is at. They are
                                                      * not in this key at all — begin_main_wave compares them, and the
                                                      * clock with them, exactly. pic_lvl and the clock are the other
                                                      * engines' (the picture does not read them), so they are not
                                                      * hashed here either */
        wv = wave_this_frame(trk, p);                /* (once a frame: the slices draw one moment) */
    } else {
        if (pic_moves)                               /* (hashed, the level and the clock cleared the kit's page on
                                                      * every frame of a playing kit and drew it anew, its pads'
                                                      * own flashes aside) */
            h = hash_u(h, (uint32_t)(pic_lvl * 32.0f));
        for (int i = 0; i < 4; i++)
            h = hash_u(h, p[TP_E1 + i]);
    }
    if (eg == EG_MIDI) {                             /* (the second page's values, the eight CCs, which page; a note
                                                      * out: the port lit, its own moment aged -- not the draw's, which
                                                      * a banded page runs three times, and not the time since the
                                                      * page last drew, which may be an hour) */
        h = hash_u(h, midi_lit() > 40);
    }
    if (eg == EG_MIDI)
        for (int k = 0; k < 8; k++)
            h = hash_u(h, (uint32_t)p[k < 4 ? TP_E1 + k : TP_X1 + k - 4] | (uint32_t)p[midi_cc_par(k)] << 8 |
                              (uint32_t)ui.page << 16);
    if (eg == EG_DRUMLINE) {
        for (int k = 0; k < DL_NSOUND; k++)          /* (the pad's ink, of 16 -- the level under it moves on every
                                                      * frame and a pad draws the same above 200, so the level in the
                                                      * key redrew the page through a hit's first 92 ms for nothing) */
            h = hash_u(h, p[TP_DRUM(k, DP_MODEL)] | pad_a(k) << 8);
        if (eg == EG_DRUMLINE)
            h = hash_u(h, eng_kit_silent >> trk & 1u);   /* a kit with no drum unit: its page says so (engine.c NDL) */
    }
    h = hash_s(h, proj.trk[trk].name);
    if (eg == EG_FRAMES ? !begin_main_wave(h, &wv, pf) : !begin_main(h))
        return;
    ui_t(10, 2, EG_NAME[eg], FSPEC(FT_B, AL_L, CK_TEXT));
    if (eg == EG_MIDI) {                             /* where its notes and CCs go */
        char ch[16];
        num_s((uint32_t)trk + 1u, bpe_cat(ch, S_CHANNEL));
        ui_t(60, 6, ch, FSPEC(FT_S, AL_L, CK_DIM));
    }
    {
        char nm[NAME_LEN + 1];
        for (int i = 0; i < NAME_LEN; i++)
            nm[i] = proj.trk[trk].name[i];
        nm[NAME_LEN] = 0;
        if (nm[0])
            ui_t(230, 3, nm, FSPEC(FT_S, AL_R, CK_DIM));
    }
    switch (eg) {
    case EG_MIDI: pic_midi(24, 30, p, ui.page == P_SUB, (uint8_t)midi_lit()); break;
    case EG_FRAMES: pic_wave(20, 24, 200, PIC_H, wv, pf); break;
    case EG_DRUMLINE: {                              /* the kit (large type: the pads fill the band, 4 px in) */
        int silent = eng_kit_silent >> trk & 1u;     /* a fourth kit: no drum unit for it (engine.c NDL) */
        if (LARGE)
            pic_drumline(2, 26, 236, MAIN_H - 26, p, silent ? PIC_VEILED : pic_f);
        else
            pic_drumline(10, 26, 220, 90, p, silent ? PIC_VEILED : pic_f);
        if (silent)
            kit_silent_veil(LARGE ? 2 : 10, 26, LARGE ? 236 : 220, LARGE ? MAIN_H - 26 : 90);
        break;
    }
    default: pic_scope(20, 24, 200, PIC_H); break;  /* every other voice engine: the hybrid, PM, the pulse, lofi, h1
                                                      * (the default, so a new engine is never drawn as the kit) */
    }
    cv_blit(0, MAIN_Y);
}

/* the aux tracks' pages */
/* the conductor in large type (82 px): the key at 20 px (its own knobs show it at 31 on Engine), with the degree on
 * Engine; then what the page says (12 px, as the hints), and the tracks that follow as today's 22 px chips */
static void brain_large(const uint8_t *p, int key, int sc, int deg, int src)
{
    char t[48], *e;
    int32_t cy;                                      /* the chips' row */
    e = bpe_cat(s_cat(t, NOTE_NAME[key]), S_LIT);
    s_cat(e, BS_NAME[sc]);
    ui_t(12, cap_y(0, 26, &FONT_B), t, FSPEC(FT_B, AL_L, CK_TEXT));
    if (ui.page == P_PLAY) {
        cv_text_b(12, 28, F_CAP, S_PRESS_BLACK_KEYS_1_TO_8_TO_ROUTE_TRACKS, K_DIM);
        cv_text_b(12, 42, F_CAP, S_TRACKS_THAT_FOLLOW, K_DIM);
        cy = 58;
    } else if (ui.page == P_SUB) {                   /* (the follow track's name: on its knob, and in the line) */
        /* (what the chips are: Engine says it over the same chips; here the follow track's two lines) */
        if (!src)
            cv_text_b(12, 29, F_CAP, S_WITH_FOLLOW_OFF_THE_CONDUCTOR_S, K_DIM), cv_text_b(12, 41, F_CAP, S_OWN_KEYS_AND_STEPS_SET_THE_CHORDS, K_DIM);
        else if (is_drum(src - 1)) {
            bpe_cat(s_cat(t, TRACK_NAME[src - 1]), S_IS_A_KIT_SO_IT_HAS_NO_NOTES);
            cv_text(12, 29, F_CAP, t, K_REC);
        } else {
            bpe_cat(s_cat(t, TRACK_NAME[src - 1]), S_S_NOTES_SET_THE_CHORD);
            cv_text(12, 29, F_CAP, t, K_DIM);
            cv_text_b(12, 41, F_CAP, S_PLAY_CHORDS_OR_A_BASS_LINE_ON_IT, K_DIM);
        }
        cy = 58;
    } else {
        e = bpe_cat(t, S_DEGREE);
        if (deg > 0)
            e = bpe_cat(e, S_LIT_5);
        num_i(deg, e);
        text_r(230, cap_y(0, 26, &FONT_B), &FONT_B, t, deg ? K_NOW : K_DIM);
        {   /* under the degree: a link, and the active chord's tones (what harmony plays) left of it */
            int32_t r = 230;
            if (p[TP_E4]) {
                ui_t(r, 30, LINK_NAME[p[TP_E4] % 9], FSPEC(FT_XS, AL_R, CK_DIM));
                r -= text_w(&FONT_XS, LINK_NAME[p[TP_E4] % 9]) + 4;
                ui_tb(r, 30, S_HEARD_ON, FSPEC(FT_XS, AL_R, CK_DIM));
                r -= text_w(&FONT_XS, "heard on") + 8;
            }
            if (seq.brain_chord) {
                char cb[24], *q = cb;
                *q = 0;
                for (int i = 0; i < SN; i++) {
                    int v = (int)(seq.brain_chord >> (8 * i) & 0xFFu);
                    if (!v)
                        continue;
                    if (q != cb)
                        q = bpe_cat(q, S_LIT);
                    q = s_cat(q, NOTE_NAME[v % 12]);
                }
                ui_t(r, 30, cb, FSPEC(FT_XS, AL_R, CK_DIM));
            }
        }
        cv_text_b(12, 36, F_CAP, src ? S_TRACKS_THAT_FOLLOW_THE_SOURCE_IN_COLOR : S_TRACKS_THAT_FOLLOW, K_DIM);
        cy = 52;
    }
    for (int i = 0; i < NTRK; i++) {                 /* (as today's: 22 px, 27 apart) */
        int32_t x = 12 + i * 27;
        int m = proj.trk[i].par[TP_BRAIN] % NBM;
        num_s((uint32_t)i + 1u, t);
        if (src == i + 1) {
            cv_round(x, cy, 22, 22, 5, trk_ink(i));
            ui_t(x + 11, cap_y(cy, 22, &FONT_B), t, FSPEC(FT_B, AL_C, CK_BG));
            continue;
        }
        if (m == BM_DIATONIC || m == BM_HARMONY)
            ui_r(x, cy, 22, HRC(22, 5, CK_TEXT));
        else if (m == BM_TRANSPOSE || m == BM_DEGREE)
            ui_fr(x, cy, 22, HFR(22, 5, CK_TEXT, CK_BG));
        else
            ui_fr(x, cy, 22, HFR(22, 5, CK_LINE, CK_BG));
        if (m >= BM_HARMONY)                          /* the harmony modes: a bar under the number (as today's) */
            cv_rect(x + 6, cy + 18, 10, 2, m == BM_HARMONY ? K_BG : K_TEXT);
        text_c(x + 11, cap_y(cy, 22, &FONT_B), &FONT_B, t, m == BM_DIATONIC || m == BM_HARMONY ? K_BG : m ? K_TEXT : K_DIM);
    }
}
/* a page's title (FONT_B) and the line that says what it does: today under it; large type, right-aligned on the title's
 * line when it fits there (else under it). Returns the y under them */
static int32_t title_sub(const char *title, uint16_t sub_off, uint16_t sc)
{
    char sub[BPE_STR_MAX + 1];
    bpe_cat(sub, sub_off);
    int32_t tw = ui_t(12, LY(4, cap_y(0, 26, &FONT_B)), title, FSPEC(FT_B, AL_L, CK_TEXT));
    if (!LARGE) {
        cv_text(12, 24, F_CAP, sub, sc);
        return 40;
    }
    if (tw + 10 + text_w(F_CAP, sub) <= 230) {
        text_r(230, cap_y(0, 26, F_CAP), F_CAP, sub, sc);
        return 28;
    }
    cv_text(12, 25, F_CAP, sub, sc);
    return 40;
}
static void draw_brain(void)
{
    const uint8_t *p = proj.trk[AUX_BRAIN].par;
    int key = seq.brain_key % 12, sc = seq.brain_scale % NBS, deg = (int8_t)seq.brain_deg, src = p[TP_E1] % 9u;
    uint32_t chord = seq.brain_chord;
    uint32_t h = hash_u(hash_u(hash_u(2166136261u, 0xB0u), (uint32_t)key | (uint32_t)sc << 4 |
                                          (uint32_t)(deg + 64) << 8 | (uint32_t)src << 16 | (uint32_t)ui.page << 20 |
                                          (uint32_t)p[TP_E4] << 26), chord);
    char t[48], *e;
    for (int i = 0; i < NTRK; i++)
        h = hash_u(h, proj.trk[i].par[TP_BRAIN] | (uint32_t)is_drum(i) << 4);
    if (!begin_main(h))
        return;
    if (LARGE) {
        brain_large(p, key, sc, deg, src);
        cv_blit(0, MAIN_Y);
        return;
    }
    {                                                /* the headline: the chord when it has a name ("Am7", then
                                                      * "in C major" smaller), else, or on the scene's home triad, the
                                                      * key and scale (LOOM 81f24644) */
        uint8_t nt[SN];
        int n = 0, root = 0, sh;
        for (int i = 0; i < SN; i++)
            if (chord >> (8 * i) & 0xFFu)
                nt[n++] = (uint8_t)(chord >> (8 * i));
        sh = brain_headline_shape(nt, n, &root);
        if (sh) {
            int32_t x;
            s_cat(s_cat(t, NOTE_NAME[root]), CH_SUF[sh - 1]);
            x = ui_t(12, 4, t, FSPEC(FT_L, AL_L, CK_TEXT));
            s_cat(bpe_cat(s_cat(s_cat(t, "in "), NOTE_NAME[key]), S_LIT), BS_NAME[sc]);
            ui_t(x + 8, 14, t, FSPEC(FT_LXS, AL_L, CK_DIM));
        } else {
            s_cat(bpe_cat(s_cat(t, NOTE_NAME[key]), S_LIT), BS_NAME[sc]);
            ui_t(12, 4, t, FSPEC(FT_L, AL_L, CK_TEXT));
        }
    }
    if (src) {
        s_cat(bpe_cat(t, S_CHORDS_FROM), TRACK_NAME[src - 1]);
        text_r(230, LY(6, 3), F_CAP, t, K_DIM);
    }
    if (ui.page == P_PLAY) {
        cv_text_b(12, LY(44, 34), F_CAP, S_PRESS_BLACK_KEYS_1_TO_8_TO_ROUTE_TRACKS, K_DIM);
    } else if (ui.page == P_SUB) {
        if (!src)
            cv_text_b(12, LY(34, 35), F_CAP, S_WITH_FOLLOW_OFF_THE_CONDUCTOR_S, K_DIM), cv_text_b(12, LY(48, 46), F_CAP, S_OWN_KEYS_AND_STEPS_SET_THE_CHORDS, K_DIM);
        else if (is_drum(src - 1)) {
            bpe_cat(s_cat(t, TRACK_NAME[src - 1]), S_IS_A_KIT_SO_IT_HAS_NO_NOTES);
            cv_text(12, LY(40, 38), F_CAP, t, K_REC);
        } else {
            bpe_cat(s_cat(t, TRACK_NAME[src - 1]), S_S_NOTES_SET_THE_CHORD);
            ui_t(12, 34, t, FSPEC(FT_XS, AL_L, CK_DIM));
            ui_tb(12, 48, S_PLAY_CHORDS_OR_A_BASS_LINE_ON_IT, FSPEC(FT_XS, AL_L, CK_DIM));
        }
    } else {
        e = bpe_cat(t, S_DEGREE);
        if (deg > 0)
            e = bpe_cat(e, S_LIT_5);
        num_i(deg, e);
        cv_text(12, 44, &FONT_B, t, deg ? K_NOW : K_DIM);
        if (chord) {                         /* the active chord: the tones harmony plays */
            char cb[24];
            char *q = cb;
            *q = 0;
            for (int i = 0; i < SN; i++) {
                int v = (int)(chord >> (8 * i) & 0xFFu);
                if (!v)
                    continue;
                if (q != cb)
                    q = bpe_cat(q, S_LIT);
                q = s_cat(q, NOTE_NAME[v % 12]);
            }
            ui_t(230, 44, cb, FSPEC(FT_XS, AL_R, CK_DIM));
        }
        if (p[TP_E4]) {                      /* top right, under "chords from" when that shows (upstream 7c411e07:
                                              * it overlapped the chord's tones) */
            int32_t ky = src ? 20 : 6;
            ui_t(230, ky, LINK_NAME[p[TP_E4] % 9], FSPEC(FT_XS, AL_R, CK_DIM));
            ui_tb(230 - text_w(&FONT_XS, LINK_NAME[p[TP_E4] % 9]) - 4, ky, S_HEARD_ON, FSPEC(FT_XS, AL_R, CK_DIM));
        }
    }
    {   /* large type, Follow: "tracks that / follow" at the chips' left (the lines above taken) */
        int side = LARGE && ui.page == P_SUB;
        if (side)
            cv_text_b(4, 60, F_CAP, S_TRACKS_THAT, K_DIM), cv_text_b(4, 69, F_CAP, src ? S_FOLLOW_3 : S_FOLLOW_2, K_DIM);
        else
            cv_text_b(12, LY(70, 48), F_CAP, src ? S_TRACKS_THAT_FOLLOW_THE_SOURCE_IN_COLOR : S_TRACKS_THAT_FOLLOW, K_DIM);
    }
    for (int i = 0; i < NTRK; i++) {
        int32_t x = 12 + i * 27;
        int m = proj.trk[i].par[TP_BRAIN] % NBM;
        num_s((uint32_t)i + 1u, t);
        if (src == i + 1) {                          /* the FOLLOW track: the chords come from it */
            cv_round(x, LY(86, 63), LY(22, 18), LY(22, 18), 5, trk_ink(i));
            text_c(x + LY(11, 9), LY(90, 64), LY(&FONT_B, &LFONT_B), t, K_BG);
            continue;
        }
        if (m == BM_DIATONIC || m == BM_HARMONY)
            ui_r(x, 86, 22, HRC(22, 5, CK_TEXT));
        else if (m == BM_TRANSPOSE || m == BM_DEGREE)
            ui_fr(x, 86, 22, HFR(22, 5, CK_TEXT, CK_BG));
        else
            ui_fr(x, 86, 22, HFR(22, 5, CK_LINE, CK_BG));
        if (m >= BM_HARMONY)                          /* the harmony modes: a bar under the number */
            cv_rect(x + 6, 104, 10, 2, m == BM_HARMONY ? K_BG : K_TEXT);
        text_c(x + 11, 90, &FONT_B, t, m == BM_DIATONIC || m == BM_HARMONY ? K_BG : m ? K_TEXT : K_DIM);
    }
    cv_blit(0, MAIN_Y);
}
/* Throws: the octave once, as both octaves throw the same: each key named, its two lights the drums' (the lower
 * octave's keys) and the melodic tracks' (the upper's) (#86) */
static void punch_lights(int32_t cx, int32_t y, int32_t w, int d, int m, uint32_t off)
{
    if (off == CK_BG) {                              /* a key that throws: its lit light in a ring of the ground, clear of the
                                                      * key's color in every theme (an unlit one is the ground's itself) */
        if (d)
            ui_r(cx - w - 2, y - 1, w + 2, HRC(8, 3, CK_BG));
        if (m)
            ui_r(cx, y - 1, w + 2, HRC(8, 3, CK_BG));
    }
    ui_r(cx - w - 1, y, w, HRC(6, 2, d ? CK_NOW : off));
    ui_r(cx + 1, y, w, HRC(6, 2, m ? CK_NOW : off));
}
static void draw_punch(void)
{
    enum { WP = 34 };                                /* the white keys' pitch */
    const int32_t ky = LY(38, 31), wh = LY(50, 34), bh = LY(30, 21);   /* the keys' top, their heights */
    const uint32_t dm = eng_punch_drum, mm = eng_punch_mel;
    const int both = (ui.px_mode & (PXB_ON | PXB_HELD)) != 0;
    const int day = theme_day();                     /* (the white keys are the light ones in every theme) */
    const uint16_t hi = day ? K_BG : K_TEXT, lo = day ? K_TEXT : K_BG;
    const uint16_t ivory = col_mix(hi, lo, 3), down = col_mix(hi, lo, 9);   /* (a key that throws: darker, its lights
                                                      * clear on it) */
    if (!begin_main(hash_u(hash_u(2166136261u, 0xD0u), dm ^ (mm << 12) ^ (uint32_t)both << 31)))
        return;
    punch_lights(18, LY(6, 3), 8, 1, both, CK_LINE);        /* which light is whose (white 16: a key throws at both) */
    ui_tb(32, LY(1, 0), S_DRUMS, FSPEC(FT_LXS, AL_L, CK_DIM));
    punch_lights(222, LY(6, 3), 8, both, 1, CK_LINE);
    ui_tb(208, LY(1, 0), S_MELODIC, FSPEC(FT_LXS, AL_R, CK_DIM));
    {                                                /* the top key's: a throw at both groups, on or off */
        const int32_t w = LY(44, 54), h = LY(16, 14), x = 121 - w / 2;
        if (both)
            ui_r(x, 0, w, HRC(h, 4, CK_NOW));
        else
            ui_fr(x, 0, w, HFR(h, 4, CK_LINE, CK_BG));
        ui_t(x + w / 2, cap_y(0, h, &FONT_XS), "BOTH", FSPEC(FT_LXS, AL_C, both ? CK_BG : CK_DIM));
    }
    for (int b = 0; b < 2; b++)                      /* the white keys, then the black over them */
        for (int k = 0; k < 12; k++) {
            int w = 0;
            while (WHITE_K[w] < k)
                w++;
            if ((WHITE_K[w] != k) != b)
                continue;
            const int fx = punch_of_key(k) & 15, d = dm >> fx & 1u, m = mm >> fx & 1u;
            const char *n = PUNCH_NAME[fx];
            const uint32_t c = d || m ? CK_TEXT : CK_DIM;
            if (b) {
                const int32_t cx = 1 + w * WP;
                cv_round(cx - 11, ky - 1, 22, bh + 1, 3, K_BG);
                ui_fr(cx - 10, ky - 1, 20, HFR(bh, 3, d || m ? CK_TEXT : CK_LINE, d || m ? CK_LINE : day ? CK_TEXT : CK_BG));
                punch_lights(cx, ky + bh - LY(11, 9), 6, d, m, d || m ? CK_BG : CK_LINE);
                ui_t(cx, ky - LY(16, 17), n, FSPEC(FT_LXS, AL_C, c));
            } else {
                const int32_t cx = 1 + w * WP + WP / 2;
                cv_round(cx - 16, ky, 32, wh, 3, d || m ? down : ivory);
                punch_lights(cx, ky + wh - LY(11, 9), 11, d, m, d || m ? CK_BG : CK_DIM);
                ui_t(cx + (w == 1 ? -2 : w == 2 ? 2 : w == 6 ? -3 : 0), ky + wh, n, FSPEC(FT_LXS, AL_C, c));
            }
        }
    cv_blit(0, MAIN_Y);
}
static void draw_play(void)
{
    int trk = sel_trk();
    const uint8_t *p = par_now(trk);
    uint32_t h = hash_u(hash_u(2166136261u, 0x9Au), (uint32_t)trk | (uint32_t)p[TP_VMODE] << 4 | (uint32_t)eng_voices << 24);
    char t[40];
    if (!begin_main(h))
        return;
    int vm = p[TP_VMODE] % NVM;
    const uint16_t sub = vm == VM_POLY ? S_UP_TO_6_NOTES_AT_ONCE
                       : vm == VM_MONO ? S_ONE_VOICE_EACH_NOTE_RESTARTS
                       : vm == VM_LEGATO ? S_ONE_VOICE_HELD_KEYS_GLIDE
                       : vm == VM_RETRIG ? S_ONE_VOICE_EACH_NOTE_FROM_SILENCE : S_HELD_CHORDS_GLIDE_TO_THE_NEXT;
    int32_t ty;
    if (LARGE)                                       /* (large type: the line on the title's, right) */
        ty = title_sub(tp_info_par(TP_VMODE, p)->names[vm], sub, K_DIM);
    else {
        ui_t(12, 6, tp_info_par(TP_VMODE, p)->names[vm], FSPEC(FT_B, AL_L, CK_TEXT));
        cv_text_b(12, 26, F_CAP, sub, K_DIM);
        ty = 0;
    }
    for (int v = 0; v < NVOICE; v++)                 /* (large type: the dots as big as the line's room allows) */
        cv_round(12 + v * LY(13, 16), LY(50, ty + 8), LY(10, 13), LY(10, 13), 3, v < eng_voices ? K_NOW : K_LINE);
    num_s((uint32_t)eng_voices, bpe_cat(t, S_VOICES_SOUNDING));
    cv_text(12, LY(66, ty + 28), LY(F_CAP, &FONT_XS), t, K_DIM);
    cv_blit(0, MAIN_Y);
}
/* Play 2: the track's volume, a wedge of sixteen bars lit up to it (as the knob turns, or motion moves it) */
static void draw_volume(void)
{
    int trk = sel_trk(), v = par_now(trk)[TP_VOLUME], lit = (v * 16 + 63) / 127;
    uint32_t h = hash_u(hash_u(2166136261u, 0x0Du), (uint32_t)trk | (uint32_t)v << 4);
    int32_t top, base;
    if (!begin_main(h))
        return;
    top = title_sub("volume", S_THE_SOUNDS_OWN_LEVEL_BEFORE_MIXS, K_DIM) + 8;
    base = MAIN_H - 10;
    for (int i = 0; i < 16; i++) {                   /* (each bar taller: louder to the right) */
        int32_t bh = 6 + (base - top - 6) * i / 15;
        cv_round(12 + i * 14, base - bh, 10, bh, 3, i < lit ? K_NOW : K_LINE);
    }
    cv_blit(0, MAIN_Y);
}
/* a MIDI track's Play 2: the sound's octave, five places, the one now lit */
static void draw_play2(void)
{
    static const uint16_t WHAT[5] = {S_TWO_OCTAVES_DOWN_SUB, S_AN_OCTAVE_DOWN_BASS, S_AS_PLAYED,
                                     S_AN_OCTAVE_UP, S_TWO_OCTAVES_UP};
    int trk = sel_trk(), o = proj.trk[trk].par[TP_OCT] % 5;
    uint32_t h = hash_u(hash_u(2166136261u, 0x0Cu), (uint32_t)trk | (uint32_t)o << 4);
    if (!begin_main(h))
        return;
    ui_tb(12, 6, S_OCTAVE_2, FSPEC(FT_B, AL_L, CK_TEXT));
    ui_tb(12, 26, WHAT[o], FSPEC(FT_XS, AL_L, CK_DIM));
    for (int i = 0; i < 5; i++) {
        int x = 24 + i * 40;
        cv_round(x, 52, 32, 24, 5, i == o ? K_NOW : K_LINE);
        text_c(x + 16, 57, &FONT_XS, i == 2 ? "0" : OCT_N[i], i == o ? K_BG : K_DIM);
    }
    cv_blit(0, MAIN_Y);
}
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
/* the instrument's character stage: its type, what it does, and a picture of it (synth.c char_picture: the
 * transfer curve, a crushed or ring-modulated wave, the tilt's response), dry dimmed behind */
/* a slot page, one code for five places (pages.c's slot_*): the effect's name, what it does, the line that says where
 * it runs, and its picture -- the character's curve with the dry one faint behind it (char_picture), the pool's five as
 * the FX pages have drawn them. An effect the pool refused says so (not playing: no memory) */
static uint16_t slot_why(int pg)                     /* why the page's place is silent, BPE_NULL: it plays. A kit with no
                                                      * drum unit runs no slot, Insert 1 or 2 (engine.c NDL, the
                                                      * stretch's dl_rehome mask): said ahead of the memory test, whose
                                                      * "no memory" would be the wrong reason there */
{
    const int trk = slot_trk(pg);
    if ((pg == P_CHARACTER || pg == P_INSERT2) && trk >= 0 && trk < NTRK && is_drum(trk) && (eng_kit_silent >> trk & 1u))
        return S_NOT_PLAYING_NO_DRUM_UNIT;
    return slot_held(pg) ? BPE_NULL : S_NOT_PLAYING_NO_MEMORY;
}
static float pic_atan(float x)                       /* atan x, x >= 0 (a picture's: about 0.001 rad; upstream's) */
{
    int inv = x > 1.0f;
    float y, x2;
    if (inv)
        x = 1.0f / x;
    x2 = x * x;
    y = x * (0.99997726f + x2 * (-0.33262347f + x2 * (0.19354346f + x2 * (-0.11643287f + x2 * (0.05265332f -
                                                                                              x2 * 0.01172120f)))));
    return inv ? 1.57079633f - y : y;
}
/* (ours) a slot's value j as its picture draws it: slot_get's, from a track's values v (mod_shown's: MOD VIEW's); the
 * master's (v 0) slot_get's own, as upstream's picture leaves Master FX's */
static int slot_seen(int p, int j, const uint8_t *v)
{
    const int ef = slot_ef(p), id = slot_id(p, ef, j);
    if (!v || id < 0)
        return slot_get(p, j);
    return v[id];
}
static void draw_slot_pg(int pg)
{
        const int ef = slot_ef(pg), mode = slot_mode(pg), trk = slot_trk(pg);
    const int send = pg == P_FX1 || pg == P_FX2, mst = pg == P_MASTER2, drum = trk >= 0 && is_drum(trk);
    const int nomem = !slot_held(pg);
    const uint16_t why = slot_why(pg);
    int32_t x0 = 128, y0 = 8, w = 100, hh = 96;
    uint32_t h = hash_u(hash_u(2166136261u, 0xC4u + (uint32_t)pg), (uint32_t)ef | (uint32_t)mode << 8);
    uint8_t cp[TP_CMIX + 1], ms[NTP];
    const uint8_t *sv = mst ? 0 : mod_shown(trk, proj.trk[trk].par, ms, NTP);   /* (MOD VIEW: at the values the MOD
                                                      * lanes play) */
    char t[64];
    for (int i = 0; i <= TP_CMIX; i++)
        cp[i] = 0;
    if (send)
        h = hash_u(h, (uint32_t)slot_seen(pg, SL_MIX, sv) << 16 | (uint32_t)slot_seen(pg, SL_X1, sv) << 24);
    else
        for (int i = 0; i < 4; i++)
            h = hash_u(h, (uint32_t)slot_seen(pg, SL_K1 + i, sv));
    h = hash_u(hash_u(h, (uint32_t)trk + 2 | (uint32_t)nomem << 8 | (uint32_t)why << 9), (uint32_t)ui.frame / 3);
    cp[TP_CTYPE] = (uint8_t)ef;
    cp[TP_CAMT] = (uint8_t)slot_seen(pg, SL_K1, sv);
    cp[TP_CTONE] = (uint8_t)slot_seen(pg, SL_K2, sv);
    cp[TP_CMIX] = (uint8_t)slot_seen(pg, SL_MIX, sv);
    if (!begin_main(h))
        return;
    s_cat(t, EFX[ef].name);
    t[0] = (char)(t[0] - 32);                        /* (its name a title: "Reverb") */
    ui_t(12, 4, t, FSPEC(FT_L, AL_L, CK_TEXT));
    if (ef == EF_REVERB) {                           /* "Reverb" then its type under it */
        ui_r(12, 40 + FONT_B.h / 2, 4, HRC(4, 2, CK_DIM));
        ui_t(20, 38, RV_NAME[efx_mode_run(mode)], FSPEC(FT_B, AL_L, CK_TEXT));
    } else
        wrap_b(12, 38, 108, &FONT_XS, ABOUT_OFF[ef], K_DIM);
    if (mst)
        bpe_cat(t, S_ON_THE_WHOLE_MIX);
    else if (send)
        bpe_cat(t, pg == P_FX1 ? S_SEND_I : S_SEND_II);
    else if (pg == P_INSERT2)
        bpe_cat(s_cat(bpe_cat(t, S_ON_2), TRACK_NAME[trk]), S_S_BUS_AFTER_INSERT_1);
    else if (drum)
        bpe_cat(s_cat(bpe_cat(t, S_ON_ALL_OF), TRACK_NAME[trk]), S_S_KEYS);
    else
        bpe_cat(s_cat(bpe_cat(t, S_ON_2), TRACK_NAME[trk]), EFX[ef].voice ? S_S_VOICES : S_S_BUS);
    if (why != BPE_NULL)                         /* (not playing: the note's place; where it sits, the foot) */
        wrap_b(12, 74, 80, &FONT_XS, why, K_TEXT);
    else                                         /* where it is: at the foot, clear of the picture (#113) */
        ui_t(12, 88, t, FSPEC(FT_XS, AL_L, CK_DIM));
    {   /* the picture: the character's curve, or the row's own (upstream's draw_slot) */
        int32_t cy = y0 + hh / 2;
        if (ef <= EF_SAMPLER) {
            uint8_t dry[TP_CMIX + 1];
            float ys[101], ds[101];
            pen_t pd = {0}, pn = {0};
            const int pt = ef == EF_TILT || ef == EF_CRUSH || ef == EF_RING || ef == EF_SAMPLER;
            int32_t i;
            for (i = 0; i <= TP_CMIX; i++)
                dry[i] = cp[i];
            dry[TP_CMIX] = 0;                        /* the dry curve: the same with the mix at 0 */
            ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
            if (!pt)
                ui_r(x0 + w / 2, y0, 1, HRC(hh, 0, CK_LINE));
            for (i = 0; i <= w; i++) {
                float u = pt ? (float)i / (float)w : (float)i * 2.0f / (float)w - 1.0f;
                float y = fm_clampf(char_picture(cp, u), -1.2f, 1.2f), d = fm_clampf(char_picture(dry, u), -1.2f, 1.2f);
                ys[i] = (float)cy - y * (float)(hh / 2 - 6) / 1.2f;
                ds[i] = (float)cy - d * (float)(hh / 2 - 6) / 1.2f;
            }
            if (ef != EF_OFF)
                for (i = 0; i <= w; i++)
                    pen_to(&pd, (float)(x0 + i), ds[i], K_FAINT);
            for (i = 0; i < w; i++) {                /* between the curve and the axis, the track's colour thinned */
                int32_t yt = f_floor(ys[i] + 0.5f);
                if (yt < cy)
                    ui_r(x0 + i, yt, 1, HRC(cy - yt, 0, CK_TINT));
                else if (yt > cy)
                    ui_r(x0 + i, cy + 1, 1, HRC(yt - cy, 0, CK_TINT));
            }
            for (i = 0; i <= w; i++)
                pen_to(&pn, (float)(x0 + i), ys[i], ef == EF_OFF ? K_DIM : K_NOW);
        } else if (ef == EF_CHORUS || ef == EF_JUNO) {   /* its two taps' delays over two cycles, crossing
                                                      * (upstream's): the chorus's apart by its depth; juno's wide in I
                                                      * and II, narrow in I+II (only the mode moves it, its byte modulo 3
                                                      * as the kernel's) */
            const float dm = ef == EF_JUNO ? (slot_seen(pg, SL_K1, sv) % 3 == 2 ? 0.15f : 0.9f)
                                           : 0.1f + 0.9f * ((float)slot_seen(pg, SL_K2, sv) / 127.0f);
            pen_t pl = {0}, pr = {0};
            ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
            for (int32_t i = 0; i <= w; i++) {
                float ph = 2.0f * (float)i / (float)w, tri = 4.0f * fm_fabsf(ph - fm_floorf(ph + 0.5f)) - 1.0f;
                pen_to(&pr, (float)(x0 + i), (float)cy + tri * dm * (float)(hh / 2 - 8), K_FAINT);
                pen_to(&pl, (float)(x0 + i), (float)cy - tri * dm * (float)(hh / 2 - 8), K_NOW);
            }
        } else if (ef == EF_DELAY) {                 /* the note, then its repeats at its time, each lower by repeats
                                                      * (upstream's, at this tree's feedback: fx.c's 0.95 x the repeats
                                                      * knob, so the picture shows what plays; the first repeat the mix) */
            const int dv = fx_delay_div(slot_seen(pg, SL_K1, sv));
            const float fb = 0.95f * ((float)slot_seen(pg, SL_K2, sv) / 127.0f);
            const int32_t gap = (int32_t)(160.0f / (float)DIV_NOTE[dv] *
                                          (DIV_MARK[dv] == 'T' ? 0.667f : DIV_MARK[dv] ? 1.5f : 1.0f)) + 3;
            float lv = 1.0f;
            ui_r(x0, y0 + hh - 4, w, HRC(1, 0, CK_LINE));
            for (int32_t x = 0; x <= w && lv > 0.02f; x += gap) {
                const int32_t bh = (int32_t)(lv * (float)(hh - 12));
                cv_rect(x0 + x, y0 + hh - 4 - bh, 3, bh, x ? K_NOW : K_DIM);
                lv = x ? lv * fb : (float)slot_seen(pg, SL_MIX, sv) / 127.0f;
            }
        } else if (ef == EF_LOFI) {                  /* a sine held in steps, the rate's (upstream's) */
            const int32_t st = 4 + (int32_t)((1.0f - (float)slot_seen(pg, SL_K1, sv) / 127.0f) * 12.0f);
            for (int32_t x = 0; x < w; x += st)
                ui_r(x0 + x, cy - (int32_t)(fm_sin_turns((float)x / (float)w) * (float)(hh / 2 - 8)), st, HRC(3, 0, CK_NOW));
        } else if (ef == EF_GATE) {                  /* its 16 steps, each its open part as high as it lets through
                                                      * (upstream's, d3c06339: its pattern, vary, length and mix) */
            const float k2 = (float)slot_seen(pg, SL_K3, sv) / 127.0f, mix = (float)slot_seen(pg, SL_MIX, sv) / 127.0f;
            uint8_t lv[16];
            efx_gate_levels(slot_seen(pg, SL_K1, sv), slot_seen(pg, SL_X1, sv), lv);
            for (int32_t i = 0; i < 16; i++) {
                const float hi = (float)(hh - 8);
                const int32_t sh = (int32_t)((1.0f - mix) * hi);
                const int32_t op = (int32_t)((1.0f - mix + mix * (float)lv[i] / 255.0f) * hi);
                ui_r(x0 + 2 + i * 6, y0 + hh - 4 - sh, 5, HRC(sh + 1, 0, CK_LINE));
                cv_rect(x0 + 2 + i * 6, y0 + hh - 4 - op, 1 + (int32_t)(k2 * 4.0f + 0.5f), op, i & 3 ? K_DIM : K_NOW);
            }
        } else if (ef == EF_TREMOLO) {               /* each side's level over two cycles, the right's faint
                                                      * (upstream's: its depth and pan) */
            const float d = (float)slot_seen(pg, SL_K2, sv) * (0.5f / 127.0f);
            const float pn = (float)slot_seen(pg, SL_K3, sv) * (0.5f / 127.0f);
            pen_t pl = {0}, pr = {0};
            ui_r(x0, y0 + hh - 4, w, HRC(1, 0, CK_LINE));
            for (int32_t i = 0; i <= w; i++) {
                float ph = 2.0f * (float)i / (float)w;
                float gl = 1.0f - d - d * fm_sin_turns(ph), gr = 1.0f - d - d * fm_sin_turns(ph + pn);
                pen_to(&pr, (float)(x0 + i), (float)(y0 + hh - 4) - gr * (float)(hh - 12), K_FAINT);
                pen_to(&pl, (float)(x0 + i), (float)(y0 + hh - 4) - gl * (float)(hh - 12), K_NOW);
            }
        } else if (ef == EF_PHASER || ef == EF_UNIVIBE || ef == EF_AUTOWAH) {   /* the response, 20 Hz .. 20 kHz:
                                                      * the sweep's middle bright, its ends faint (upstream's: the
                                                      * phaser's by its frequency and depth, univibe's by its depth and
                                                      * vibrato, autowah's by its reso) */
            static const float UV[4] = {1.0f, 0.068f, 0.032f, 3.19f};   /* (univibe's stages: dsp/efx_ins.c UV_R) */
            const float k0 = (float)slot_seen(pg, SL_K1, sv) / 127.0f, k1 = (float)slot_seen(pg, SL_K2, sv) / 127.0f;
            const float k2 = (float)slot_seen(pg, SL_K3, sv) / 127.0f;
            const float fq = ef == EF_PHASER ? 100.0f * fm_exp2f(k0 * 5.64f) : 0.0f;   /* (the send's: dsp/fx.c) */
            ui_r(x0, y0 + hh - 4, w, HRC(1, 0, CK_LINE));
            for (int c = 0; c < 3; c++) {
                pen_t pn = {0};
                const float u = c == 0 ? 0.5f : c == 1 ? 0.0f : 1.0f;   /* (where in the sweep) */
                const float fc = ef == EF_PHASER ? fq * fm_exp2f(k1 * 3.0f * (2.0f * u - 1.0f))
                               : ef == EF_UNIVIBE ? 220.0f * fm_exp2f(k1 * 3.2f * u * u) : 180.0f * fm_exp2f(4.3f * u);
                for (int32_t i = 0; i <= w; i++) {
                    const float f = 20.0f * fm_exp2f((float)i / (float)w * 9.97f);
                    float m;
                    if (ef == EF_AUTOWAH) {
                        const float r = f / fc, kq = 2.0f - 1.9f * k1, a = 1.0f - r * r;
                        m = fm_minf(fm_rsqrtf(a * a + kq * kq * r * r) * 0.35f, 1.0f);
                    } else {
                        const float wet = ef == EF_PHASER ? 0.5f : 0.5f + 0.5f * k2;
                        float ph = 0.0f;
                        for (int st = 0; st < 4; st++)
                            ph -= 2.0f * pic_atan(f / (fc * (ef == EF_PHASER ? 1.0f : UV[st])));
                        {
                            const float re = 1.0f - wet + wet * fm_cosf(ph), im = wet * fm_sinf(ph);
                            m = fm_sqrtf(re * re + im * im);
                        }
                    }
                    pen_to(&pn, (float)(x0 + i), (float)(y0 + hh - 4) - m * (float)(hh - 12), c ? K_FAINT : K_NOW);
                }
            }
        } else if (ef == EF_RAT) {                   /* the clip's curve at its gain, the dry line faint (upstream's:
                                                      * its distort) */
            const float g = 1.0f + 60.0f * ((float)slot_seen(pg, SL_K1, sv) / 127.0f);
            float top;
            pen_t pd = {0}, pn = {0};
            {
                float a2 = g * g, sq = fm_rsqrtf(1.0f + a2 * a2);
                top = g * sq * fm_rsqrtf(sq);
            }
            ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
            ui_r(x0 + w / 2, y0, 1, HRC(hh, 0, CK_LINE));
            for (int32_t i = 0; i <= w; i++) {
                float x = (float)i * 2.0f / (float)w - 1.0f, u = g * x, a2 = u * u, sq = fm_rsqrtf(1.0f + a2 * a2);
                pen_to(&pd, (float)(x0 + i), (float)cy - x * (float)(hh / 2 - 6), K_FAINT);
                pen_to(&pn, (float)(x0 + i), (float)cy - u * sq * fm_rsqrtf(sq) / top * (float)(hh / 2 - 6), K_NOW);
            }
        } else if (ef == EF_RUMBLE) {                /* the hit, then the low tail rising as the duck lets go and
                                                      * fading by its decay (2 s across), its waves slower lower
                                                      * (upstream's: its decay, tone and mix) */
            const float k0 = (float)slot_seen(pg, SL_K1, sv) / 127.0f, k1 = (float)slot_seen(pg, SL_K2, sv) / 127.0f;
            const float mx = (float)slot_seen(pg, SL_MIX, sv) / 127.0f, rt = 0.4f * fm_exp2f(k0 * 4.3f);
            const float cyc = 3.0f + 9.0f * k1;
            pen_t pt = {0}, pb = {0};
            ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
            ui_r(x0, y0 + 4, 3, HRC(hh - 8, 0, CK_DIM));
            for (int32_t i = 4; i <= w; i++) {
                float tt = 2.0f * (float)(i - 4) / (float)(w - 4), du = fm_minf(tt * 8.0f, 1.0f);
                float a = mx * du * du * fm_exp2f(-9.966f * tt / rt) * (float)(hh / 2 - 6), wv = fm_sin_turns(tt * cyc);
                pen_to(&pt, (float)(x0 + i), (float)cy - a * wv, K_NOW);
                pen_to(&pb, (float)(x0 + i), (float)cy + a * wv * 0.6f, K_FAINT);
            }
        } else if (ef == EF_REVERB) {                /* rings spreading out, fainter as they go, wider by its size
                                                      * (upstream's) */
            const float k0 = (float)slot_seen(pg, SL_K1, sv) / 127.0f;
            for (int k = 0; k < 6; k++) {
                float rr = 8.0f + (float)k * (4.0f + 4.0f * k0);
                pen_t pn = {0};
                for (int i = 0; i <= 48; i++) {
                    float u = (float)i / 48.0f;
                    pen_to(&pn, (float)(x0 + w / 2) + rr * fm_sin_turns(u + 0.25f), (float)cy + rr * 0.5f * fm_sin_turns(u),
                           k & 1 ? K_DIM : K_NOW);
                }
            }
        }
    }
    cv_blit(0, MAIN_Y);
}
static void draw_sends(void)                         /* the instrument's two sends (a kit's: the key's), named with
                                                      * the effects on them */
{
    int trk = inst_trk(), key = ui.in.dsound % DL_NSOUND, drum = is_drum(trk);
    const uint8_t *p = par_now(trk), *sv = drum ? p + TP_DRUM(key, DP_SEND1) : p + TP_SEND1;
    uint32_t h = hash_u(hash_u(2166136261u, 0x5Eu), (uint32_t)trk | (uint32_t)sv[0] << 4 | (uint32_t)sv[1] << 12 |
                                          (uint32_t)p[TP_LEVEL] << 28);
    char t[32];
    h = hash_u(h, proj.trk[AUX_FX1].par[TP_ENGINE] | (uint32_t)proj.trk[AUX_FX2].par[TP_ENGINE] << 8 |
                      (uint32_t)(drum ? key + 1 : 0) << 16);
    if (!begin_main(h))
        return;
    bpe_cat(s_cat(t, drum ? DL_SOUND_NAME[key] : TRACK_NAME[trk]), S_SENDS_TO);
    ui_t(12, 4, t, FSPEC(FT_B, AL_L, CK_TEXT));
    for (int i = 0; i < 2; i++) {
        int32_t y = 40 + i * 32, v = sv[i] * 132 / 127;
        if (LARGE) {                                 /* large type: the name and the effect on a line, the send under */
            y = 28 + i * 27;
            v = sv[i] * 216 / 127;
            ui_tb(12, y - 2, i == 0 ? S_FX_I : S_FX_II, FSPEC(FT_S, AL_L, CK_TEXT));
            ui_t(228, y, fx_label(AUX_FX1 + i), FSPEC(FT_XS, AL_R, CK_DIM));
            ui_r(12, y + 19, 216, HRC(6, 3, CK_LINE));
            if (v > 0)
                ui_r(12, y + 19, v < 6 ? 6 : v, HRC(6, 3, CK_NOW));
            continue;
        }
        ui_tb(12, y - 2, i == 0 ? S_FX_I : S_FX_II, FSPEC(FT_S, AL_L, CK_TEXT));
        ui_t(12, y + 11, fx_label(AUX_FX1 + i), FSPEC(FT_XS, AL_L, CK_DIM));
        ui_r(92, y + 3, 132, HRC(8, 4, CK_LINE));
        if (v > 0)
            ui_r(92, y + 3, v < 8 ? 8 : v, HRC(8, 4, CK_NOW));
    }
    if (!LARGE && MAIN_H - 17 >= 96)                 /* (the effects are shared: a tester looked for them here,
                                                      * LOOM 3c38fcb, 2026-12-04; where there is room under FX II) */
        ui_tb(12, MAIN_H - 17, S_SET_UP_FX_I_AND_FX_II_ON_GLO, FSPEC(FT_XS, AL_L, CK_DIM));
    cv_blit(0, MAIN_Y);
}
/* a pump's record (the track LFO's and the shared LFO's pages): how far it ducked (0..1) over the last 208 frame
 * pairs, the newest at the right, a line hanging from the top (no duck) and a dot at now; key: whose (a track, NTRK the
 * shared LFO), a new one starting flat */
static void duck_trace(int key, float v, int32_t x0, int32_t top, int32_t w, int32_t span)
{
    static uint8_t rec[208];
    static uint32_t at;
    static int16_t who = -1;
    const uint32_t now = ui.frame / 2u;
    uint32_t n = now - at;
    uint8_t q = (uint8_t)(v <= 0.0f ? 0 : v >= 1.0f ? 255 : (int)(v * 255.0f));
    pen_t pn = {0};
    if (w > 208)
        w = 208;
    if (key != who) {
        who = (int16_t)key;
        memset(rec, 0, sizeof rec);
        n = 1;
    }
    at = now;
    if (n > (uint32_t)w)
        n = (uint32_t)w;
    if (n) {
        for (int32_t x = 0; x < w; x++)
            rec[x] = x + (int32_t)n < w ? rec[x + n] : q;
    }
    ui_r(x0, top, w, HRC(1, 0, CK_LINE));
    for (int32_t x = 0; x < w; x++)
        pen_to(&pn, (float)(x0 + x), (float)top + (float)rec[x] * (float)span * (1.0f / 255.0f), K_NOW);
    ui_r(x0 + w - 3, top + rec[w - 1] * span / 255 - 3, 6, HRC(6, 3, CK_TEXT));
}
/* an LFO shape at phase ph (0..1), -1..1: 0 sine, 1 saw (falling), 2 exponential, 3 square, 4 blip, 5 ramp (rising) */
static float lfo_shape_v(int shape, float ph)
{
    switch (shape) {
    case 1: return 1.0f - 2.0f * ph;
    case 2: return 2.0f * fm_exp2f(-8.0f * ph) - 1.0f;
    case 3: return ph < 0.5f ? 1.0f : -1.0f;
    case 4: return ph < 0.08f ? 1.0f : -1.0f;
    case 5: return 2.0f * ph - 1.0f;
    default: return fm_sin_turns(ph);
    }
}
static void draw_lfo(void)
{
    int trk = sel_trk();
    const uint8_t *p = par_now(trk);
    int lt = p[TP_LTYPE] % NLT, sh = p[TP_LX2];
    uint32_t h = hash_u(hash_u(2166136261u, 0x1Fu), (uint32_t)trk | (uint32_t)lt << 4 | (uint32_t)p[TP_LAMT] << 8 |
                                          (uint32_t)sh << 16 | (lt ? ui.frame / 2 : 0u) << 24);
    int32_t x0 = 16, y0 = 12, w = 208, hh = 84, cy = y0 + hh / 2, amp = 6 + p[TP_LAMT] * (hh / 2 - 8) / 127;
    uint32_t r = 12345u;
    if (!begin_main(h))
        return;
    ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
    if (lt == LT_OFF)
        ui_tb(120, 40, S_LFO_OFF_2, FSPEC(FT_S, AL_C, CK_DIM));
    if (lt == LT_PUMP) {                          /* a pump: a record of its duck, scrolling (duck_trace) */
        duck_trace(trk, engine_duck_now(trk), x0, y0 + 6, w, hh - 12);
        ui_tb(x0, y0 + hh + 3, S_PUMPS_THIS_TRACK_S_VOLUME, FSPEC(FT_XS, AL_L, CK_DIM));
        cv_blit(0, MAIN_Y);
        return;
    }
    {
        pen_t pn = {0};
        float scroll = (float)(ui.frame / 2u) * 2.0f;     /* the curve slides left as it runs */
        (void)r;
        for (int32_t x = 0; lt && x <= w; x++) {
            float u = (float)x + scroll, v;              /* v: -1..1 */
            if (lt == LT_WAVE && sh == 4) {              /* random: a held value a cycle (128 px), stepped */
                uint32_t k = (uint32_t)(u / 128.0f), h0 = (k * 2654435761u) >> 8;
                v = (float)(h0 & 1023u) / 511.5f - 1.0f;
            } else if (lt == LT_WAVE || lt == LT_WOBBLE) /* their shapes (synth.c lfo_wave_value, lfo_wave_trem) */
                v = lfo_shape_v(lt == LT_WAVE ? (sh & 3) == 1 ? 0 : (sh & 3) == 0 ? 3 : (sh & 3) == 2 ? 5 : 1 : sh,
                                u / 128.0f - fm_floorf(u / 128.0f));
            else if (lt == LT_DRIFT) {                   /* a held random value every 24 px, slewed between */
                uint32_t k = (uint32_t)(u / 24.0f), h0 = (k * 2654435761u) >> 8, h1 = ((k + 1u) * 2654435761u) >> 8;
                float t = (u - (float)k * 24.0f) / 24.0f, s0 = (float)(h0 & 1023u) / 511.5f - 1.0f,
                      s1 = (float)(h1 & 1023u) / 511.5f - 1.0f;
                t = t * t * (3.0f - 2.0f * t);
                v = s0 + (s1 - s0) * t;
            } else {                                     /* pump: down at once, back up exponentially */
                float t = (u - fm_floorf(u / 48.0f) * 48.0f) / 48.0f;
                v = 1.0f - 2.0f * ease_exp(t);
            }
            pen_to(&pn, (float)(x0 + x), (float)cy - v * (float)amp, K_NOW);
        }
    }
    if (lt == LT_WAVE || lt == LT_DRIFT) {
        char t[48], num[16], unit[6], *e = bpe_cat(t, S_TO);
        const int mod = p[TP_LDEST] & 3;
        if (!is_midi(trk) && mod != LD_AMP)      /* ("to filter cutoff", "to pitch"; a MIDI track's: "to cc 74, free") */
            e = bpe_cat(s_cat(e, mod == LD_SYNTH ? EG_NAME[p[TP_ENGINE] % NENGINE] : mod == LD_ENV ? "envelope" : "filter"),
                        S_LIT);
        else if (!is_midi(trk) && p[TP_LX] > 2)      /* ("to insert 1, delay time") */
            e = s_cat(s_cat(e, p[TP_LX] < 6 ? "insert 1" : "insert 2"), ", ");
        tp_text_par(TP_LX, p[TP_LX], p, num, unit);
        e = s_cat(e, num);
        if (is_midi(trk) ? p[TP_LDEST] : p[TP_LDEST] >= LD_FREE)
            bpe_cat(e, S_FREE);
        ui_t(x0, y0 + hh + 3, t, FSPEC(FT_XS, AL_L, CK_DIM));
    } else if (lt)
        ui_t(x0, y0 + hh + 3, tp_info_par(TP_LTYPE, p)->names[lt], FSPEC(FT_XS, AL_L, CK_DIM));
    cv_blit(0, MAIN_Y);
}
#define BLACK_KEY(n) ((0x54Au >> ((n) % 12)) & 1)          /* C# D# F# G# A#: a black key's semitones */
/* a drawn key at rest, and one sounding or pressed: a light theme's black keys are its text's color, so theirs is the
 * ground's */
static uint16_t key_rest(int blk) { return !blk ? K_PANEL2 : theme_day() ? K_TEXT : K_BG; }
static uint16_t key_lit(int blk) { return blk && theme_day() ? K_BG : K_TEXT; }
static void black_key(int32_t x, int32_t y, int32_t h, uint16_t c, int rest)   /* outlined at rest, and when it is the ground */
{
    if (rest || c == K_BG)
        cv_frame(x, y, 9, h, 2, !rest ? K_TEXT : c == K_BG ? K_DIM : K_LINE, c);
    else
        cv_round(x, y, 9, h, 2, c);
}
#ifdef PLAT_HOST
static int pages_arp_lit(int note)                  /* (the tests' arlitN: the light on the key showing note, -1 off) */
{
    int k = note - (KEY_BASE + pl_oct * 12);
    return k < 0 || k >= 27 ? -1 : pl_lit[k];
}
#endif
#ifdef PLAT_HOST
static char play_line[64];                           /* the Players line as last drawn, and the keys lit (expect playline, */
static uint32_t play_hi;                             /* playhi) */
#endif
static int pl_on(int n) { return n >= 0 && n < 128 && (drawn.pl.on[n >> 5] >> (n & 31) & 1u); }
static void draw_players(void)
{
    int trk = sel_trk(), pl = pl_type(trk);
    const pl_drawn_t *pr;
    uint32_t h;
    char t[64], *e;
    uint8_t nt[16];
    int nn = 0, nall = 0, off_lo = 0, off_hi = 0;
    const int base = KEY_BASE + ui.oct * 12;
    const felucca_font_t *lf = LY(&FONT_S, &FONT_XS);
    pr = &drawn.pl;
    h = hash_u(hash_u(2166136261u, 0x9Cu), (uint32_t)trk | (uint32_t)pl << 4 | (uint32_t)arp_chords(trk) << 7 | (uint32_t)pr->nheld << 8 |
                                          (uint32_t)pr->nchord << 12 | (uint32_t)pr->chord[0] << 24);
    for (int i = 0; i < 16; i++)
        h = hash_u(h, pr->held[i]);
    for (int i = 0; i < SN * 2; i++)
        h = hash_u(h, pr->chord[i]);
    for (int i = 0; i < 4; i++)
        h = hash_u(hash_u(h, pr->phys[i]), pr->on[i]);
    for (int k = 0; k < 27; k++)                     /* (the arp's light: what the keys' inks are made of) */
        h = hash_u(h, pl_lit[k]);
    h = hash_u(h, (uint32_t)ui.oct + 8u | (uint32_t)proj.trk[trk].par[TP_P3] << 8);   /* (strum's chord knob: its line) */
    if (!begin_main(h))
        return;
    if (is_drum(trk)) {
        ui_tb(12, 4, S_NO_PLAYER, FSPEC(FT_B, AL_L, CK_DIM));
        cv_text_b(12, 24, F_CAP, S_KITS_PLAY_SOUNDS_NOT_NOTES_SO_THEY_HAVE_NO_PLAYER, K_DIM);
        cv_text_b(12, LY(48, 40), LY(&FONT_S, F_CAP), S_PRESS_SELECT_FOR_WEAVE, K_DIM);
        cv_blit(0, MAIN_Y);
        return;
    }
    int32_t ty = title_sub(tp_info_par(TP_PLAYER, proj.trk[trk].par)->names[pl],
                           pl == PL_OFF ? S_KEYS_PLAY_NORMALLY : pl == PL_ARP ? arp_chords(trk) ? S_EACH_KEY_ADDS_ITS_CHORDS_NOTES
                           : S_HELD_NOTES_PLAY_ONE_AFTER_ANOTHER
                           : pl == PL_STRUM ? S_ONE_KEY_STRUMS_THE_CHORD_SEVERAL_SET_IT
                           : pl == PL_RAND ? S_PLAYS_NOTES_FROM_THE_POOL_AT_RANDOM : S_EACH_NOTE_HOLDS_UNTIL_THE_NEXT, K_DIM);
    const int dial = pl == PL_STRUM ? proj.trk[trk].par[TP_P3] : CH_HELD;   /* (KNOB 4's shape: no held chord shown) */
    for (int n = 0; n < 128; n++)
        if (pl_on(n)) {
            nall++;
            if (nn < 16)
                nt[nn++] = (uint8_t)n;
            off_lo |= n < base, off_hi |= n >= base + 27;
        }
    e = bpe_cat(t, nn ? is_midi(trk) ? S_SENT_2 : S_HELD_3 : pl == PL_STRUM ? S_CHORD_2 : S_HELD_2);
    if (nn) {                                        /* what the track holds now, over the shape or the keys */
        if (nn == nall && (e = chord_name(nt, nn, e))[-1] == ' ' && e[-2] == ' ')
            e[-1] = 0;                               /* (one space before the first note) */
        chord_notes(t, nt, nn, nall, lf, 216, (int)sizeof t);
    } else if (dial > CH_HELD && dial < NCHORD) {
        e = bpe_cat(s_cat(e, CHORD_N[dial]), dial < CH_FIXED ? S_IN_THE_SCALE_ON_ANY_KEY
                                         : dial == CH_COND ? S_THE_CONDUCTORS_CHORD : S_ON_ANY_KEY);
    } else if (pl == PL_STRUM) {
        const int nc = pr->nchord < SN * 2 ? pr->nchord : SN * 2;
        chord_name(pr->chord, nc, e);
        chord_notes(t, pr->chord, nc, nc, lf, 216, (int)sizeof t);
    } else {
        for (int i = 0; i < pr->nheld && i < 8; i++) {
            if (i)
                e = bpe_cat(e, S_LIT);
            e = note_name(pr->held[i], e);
        }
        if (!pr->nheld)
            e = bpe_cat(e, S_LIT_10);
    }
#ifdef PLAT_HOST
    memcpy(play_line, t, sizeof play_line);
    play_hi = 0;
    for (int k = 0; k < 27; k++)
        play_hi |= (uint32_t)pl_on(base + k) << k;
#endif
    text_fit(12, LY(48, ty), lf, t, 216, K_TEXT);
    {   /* the keys as they are under the hands (F3 .. G5 at this octave): down (held, or latched by hold) in the track's
         * ink, the notes the track holds now bright (whoever plays them: a step, the keys, MIDI in), the strum's chord marked under its keys (large type: shorter) */
        int wi = 0;
        int32_t wx[27], y0 = LY(64, ty + 21), wh = LY(44, MAIN_H - ty - 29), bh = LY(27, (MAIN_H - ty - 29) * 3 / 5), ww = 13;
        uint16_t ink = trk_ink(trk);
        for (int k = 0; k < 27; k++)                 /* the white keys first, then the black on top */
            wx[k] = BLACK_KEY(base + k) ? 6 + wi * ww + 2 - 4 : 6 + (wi++) * ww + 2;
        for (int pass = 0; pass < 2; pass++)
            for (int k = 0; k < 27; k++) {
                int n = base + k, blk = BLACK_KEY(n), down = 0, snd = pl_on(n), ch = 0;
                uint32_t lit;
                if (blk != pass)
                    continue;
                for (int i = 0; i < pr->nheld && i < 16; i++)
                    down |= pr->held[i] == n;
                down |= n < 128 && (pr->phys[n >> 5] >> (n & 31) & 1u);
                for (int i = 0; i < pr->nchord && i < SN * 2; i++)
                    ch |= pr->chord[i] == n;
                lit = pl_lit[k];                     /* the arp's note, easing out (a cut switched it and strobed) */
                uint16_t c = snd ? key_lit(blk) : down ? ink : key_rest(blk);
                if (lit)
                    c = col_mix(c, key_lit(blk), lit * (16u / ARP_LIT_STEPS));
                if (blk)
                    black_key(wx[k], y0, bh, c, !snd && !down && !lit);
                else
                    cv_round(wx[k], y0, ww - 1, wh, 2, c);
                if (ch && pl == PL_STRUM && dial == CH_HELD)   /* the chord a key strums: a dot under each of its notes */
                    cv_round(wx[k] + (blk ? 2 : 3), blk ? y0 + bh + 3 : y0 + wh + 3, 5, 4, 2, ink);
            }
        for (int i = 0; i < pr->nheld && i < 16; i++)    /* a note off these keys (another octave): an arrow */
            off_lo |= pr->held[i] < base, off_hi |= pr->held[i] >= base + 27;
        if (off_lo)
            cv_text_b(2, LY(48, ty), &FONT_XS, S_LIT_6, ink);
        if (off_hi)
            cv_text_b(229, LY(48, ty), &FONT_XS, S_LIT_7, ink);
    }
    cv_blit(0, MAIN_Y);
}
/* the pitch classes a random track may use at present (the pool picker's dots): its follow mode's notes */
static int rand_in_scale(int t, int pc)
{
    int mode = proj.trk[t].par[TP_BRAIN] % NBM;
    if (!((seq.brain_route >> t) & 1u) || mode == BM_NO)
        return 0;
    if (mode >= BM_HARMONY && seq.brain_chord) {
        for (int i = 0; i < SN; i++) {
            int n = (int)(seq.brain_chord >> (8 * i)) & 0xFF;
            if (n && n % 12 == pc)
                return 1;
        }
        return 0;
    }
    return (BRAIN_SCALE[seq.brain_scale % NBS] >> (((pc - seq.brain_key) % 12 + 12) % 12)) & 1u;
}
/* the random pool picker (chord mode on a PL_RAND track): the keys toggle pitch classes of the current
 * pattern's pool; a dot under a key marks the notes the track's follow mode allows */
static void draw_step_pool(void)
{
    int trk = sel_trk(), pat = ui.in.sel_pat % NPATT;
    uint16_t pool = lane_pool_get(pats.lane, trk, pat);
    uint32_t h = hash_u(hash_u(hash_u(2166136261u, 0xC4u),
                               (uint32_t)trk | (uint32_t)pat << 4 | (uint32_t)ui.oct << 12), pool);
    char t[48], *e;
    for (int i = 0; i < NKEYS; i++)
        h = hash_u(h, ui.kmode[i] == KM_STEPCHORD ? (uint32_t)ui.knote[i] + 1u : 0u);
    h = hash_u(hash_u(h, seq.brain_chord), (uint32_t)seq.brain_key | (uint32_t)seq.brain_scale << 8 |
                                                  (uint32_t)seq.brain_route << 16);
    if (!begin_main(h))
        return;
    num_s((uint32_t)pat + 1u, bpe_cat(t, S_POOL_P));
    ui_t(12, 4, t, FSPEC(FT_B, AL_L, CK_REC));
    ui_tb(12 + text_w(&FONT_B, t) + 8, 4, S_HOME_TO_EXIT, FSPEC(FT_XS, AL_L, CK_DIM));
    e = bpe_cat(t, S_NOTES_3);
    if (!pool)
        e = bpe_cat(e, S_ALL);
    else {
        int any = 0;
        for (int i = 0; i < 12; i++)
            if (pool >> i & 1u) {
                if (any)
                    e = bpe_cat(e, S_LIT);
                e = note_name(60 + i, e);
                any = 1;
            }
    }
    ui_tf(12, 24, t, FWCAP(FT_S, 216, CK_TEXT, 0));
    {
        int base = KEY_BASE + ui.oct * 12, wi = 0;
        int32_t wx[27], y0 = 48, wh = 44, bh = 27, ww = 13;
        uint16_t ink = trk_ink(trk);
        for (int k = 0; k < 27; k++)
            wx[k] = BLACK_KEY(base + k) ? 6 + wi * ww + 2 - 4 : 6 + (wi++) * ww + 2;
        for (int pass = 0; pass < 2; pass++)
            for (int k = 0; k < 27; k++) {
                int n = base + k, blk = BLACK_KEY(n), on = 0, down = 0, sc = rand_in_scale(trk, n % 12);
                if (blk != pass)
                    continue;
                on = (pool >> (n % 12)) & 1u;
                for (int i = 0; i < NKEYS; i++)
                    down |= ui.kmode[i] == KM_STEPCHORD && ui.knote[i] == n;
                {
                    uint16_t c = down ? key_lit(blk) : on ? ink : key_rest(blk);
                    if (blk)
                        black_key(wx[k], y0, bh, c, !down);
                    else
                        cv_round(wx[k], y0, ww - 1, wh, 2, c);
                    if (sc)                           /* a note the follow mode allows: a dot under its key */
                        ui_r(wx[k] + (blk ? 2 : 3), y0 + wh + 3, 5, HRC(3, 0, CK_NOW));
                }
            }
    }
    cv_blit(0, MAIN_Y);
}
/* chord mode (a step held, SEQ tapped), on Steps: the keys are a keyboard (Players') writing the held step's chord
 * instead of playing it. Shown in red (K_REC), as every lock is: the step's own notes lit in the track's ink, a key
 * still down bright, so the chord being built is always legible, not "in limbo" */
static void draw_step_chord(void)
{
    int trk = sel_trk(), first = sel_first_step();
    const step_t *st;
    uint32_t h;
    int s;
    if (first == 0xFF)
        first = 0;                               /* (drawn before an editor's first capture: the first cell) */
    s = ui.in.sel_bar * 16 + first;
    st = pst(&pats.pat[is_seqt(trk) ? trk : 0][ui.in.sel_pat % NPATT], (ui.in.sel_bar * 16 + first) % NSTEP);   /* (read: drawing takes no page) */
    h = hash_u(hash_u(2166136261u, 0xC2u), (uint32_t)trk | (uint32_t)s << 5 | (uint32_t)ui.oct << 13);
    char t[48], *e;
    uint8_t nt[SN];
    int any = 0;
    for (int i = 0; i < SN; i++)
        h = hash_u(h, st->note[i]);
    for (int i = 0; i < NKEYS; i++)
        h = hash_u(h, ui.kmode[i] == KM_STEPCHORD ? (uint32_t)ui.knote[i] + 1u : 0u);
    if (!begin_main(h))
        return;
    num_s((uint32_t)s + 1u, bpe_cat(t, S_STEP_4));
    ui_t(12, 4, t, FSPEC(FT_B, AL_L, CK_REC));
    ui_tb(12 + text_w(&FONT_B, t) + 8, 4, S_HOME_TO_EXIT, FSPEC(FT_XS, AL_L, CK_DIM));
    for (int i = 0; i < SN; i++)
        if (st->note[i])
            nt[any++] = st->note[i];
    e = chord_name(nt, any, bpe_cat(t, S_CHORD_2));
    any = 0;
    for (int i = 0; i < SN; i++)
        if (st->note[i]) {
            if (any)
                e = bpe_cat(e, S_LIT);
            e = note_name(st->note[i], e);
            any = 1;
        }
    if (!any)
        e = bpe_cat(e, S_LIT_10);
    ui_tf(12, 24, t, FWCAP(FT_S, 216, CK_TEXT, 0));
    {
        int base = KEY_BASE + ui.oct * 12, wi = 0;
        int32_t wx[27], y0 = 48, wh = 44, bh = 27, ww = 13;
        uint16_t ink = trk_ink(trk);
        for (int k = 0; k < 27; k++)
            wx[k] = BLACK_KEY(base + k) ? 6 + wi * ww + 2 - 4 : 6 + (wi++) * ww + 2;
        for (int pass = 0; pass < 2; pass++)
            for (int k = 0; k < 27; k++) {
                int n = base + k, blk = BLACK_KEY(n), on = 0, down = 0;
                if (blk != pass)
                    continue;
                for (int i = 0; i < SN; i++)
                    on |= st->note[i] == n;
                for (int i = 0; i < NKEYS; i++)
                    down |= ui.kmode[i] == KM_STEPCHORD && ui.knote[i] == n;
                {
                    uint16_t c = down ? key_lit(blk) : on ? ink : key_rest(blk);
                    if (blk)
                        black_key(wx[k], y0, bh, c, !on && !down);
                    else
                        cv_round(wx[k], y0, ww - 1, wh, 2, c);
                }
            }
    }
    cv_blit(0, MAIN_Y);
}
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
static void draw_mix(void)
{
    static float m_db[NALLTRK], m_hold[NALLTRK];
    static uint32_t m_hold_ms[NALLTRK], m_last;
    static const char *const SHORT_NM[NALLTRK] = {"1", "2", "3", "4", "5", "6", "7", "8", "CO", "TH", "F1", "F2", "WV"};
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
        if (t < NTRK && ui_ghost[t] && lev_now(t))   /* a muted track's steps: a meter in grey all the same (at its
                                                      * fader, less for a softer step), an empty track's none */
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
    static const char *const MARK_NM[3] = {"0", "-12", "-24"};
    for (int i = 0; i < 3; i++)                  /* the scale, at the right */
        ui_t(236, y0 - mix_y((float)MARK[i]) - 4, MARK_NM[i], FSPEC(FT_XS, AL_R, CK_DIM));
    for (int t = 0; t < NALLTRK; t++) {
        if (COL[t] < 0)
            continue;
        int32_t x = 4 + COL[t] * 18 + (COL[t] >= 8 ? 14 : 0);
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
            text_c_b(x + 7, 94, &FONT_XS, S_W, trk_ink(t));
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
        text_r_b(236, 104, &FONT_XS, ui.solo_lat ? S_SOLO : S_SOLO_2, ui.solo_lat ? K_SEL : K_TEXT);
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
    int32_t x0 = 16, y0 = 12, w = 208, hh = 84, cy = y0 + hh / 2;
    int pv = pg == 2 ? (int)(eng_pump_db * (float)(hh - 10) / 24.0f)   /* the pump's duck, now (pixels) */
                     : (int)(eng_clip * (float)(hh - 10));   /* how deep CLIP is clipping, now (its ceiling: all) */
    for (int i = 0; i < NMS; i++)
        h = hash_u(h, m[i]);
    h = hash_u(h, (uint32_t)pv);
    if (!begin_main(h))
        return;
    if (pg == 0)
        w = 150;                                     /* (CLIP, KNOB 4, its column on the right) */
    ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
    if (pg == 0) {
        pen_t pn = {0};
        const int32_t cx = 186, v = m[MS_CLIP] * (hh - 10) / 127;
        ui_r(cx, y0, 30, HRC(hh, 4, CK_PANEL));        /* CLIP: its drive up from the bottom, as Master out's knobs; */
        ui_r(cx, y0 + hh - v, 30, HRC(v, 4, CK_NOW));
        if (pv > 0)                                  /* how deep it clips now, hanging from the top, as the pump's
                                                      * duck */
            ui_r(cx + 4, y0 + 2, 22, HRC(pv < hh - 4 ? pv : hh - 4, 3, CK_NOW_M));
        ui_tb(cx + 15, y0 + hh + 3, m[MS_CLIP] ? S_DRIVE : S_DRIVE_OFF, FSPEC(FT_XS, AL_C, CK_DIM));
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
        ui_tb(x0, y0 + hh + 3, S_64_KEEPS_A_BAND_FLAT, FSPEC(FT_XS, AL_L, CK_DIM));
    } else {
        static const char *const NM[4] = {"drums", "melodic", "comp", "pump"};   /* (the knobs' names, MS_NAME) */
        for (int i = 0; i < 4; i++) {
            int32_t x = x0 + i * 52, v = m[MS_PERC + i] * (hh - 10) / 127;
            ui_r(x + 8, y0, 30, HRC(hh, 4, CK_PANEL));
            cv_round(x + 8, y0 + hh - v, 30, v, 4, i == 2 ? K_NOW_M : K_NOW);
            if (i == 3 && pv > 0)                    /* the pump: its duck now, hanging from the top */
                ui_r(x + 12, y0 + 2, 22, HRC(pv < hh - 4 ? pv : hh - 4, 3, CK_NOW_M));
            ui_t(x + 23, y0 + hh + 3, NM[i], FSPEC(FT_XS, AL_C, CK_DIM));
        }
    }
    cv_blit(0, MAIN_Y);
}
/* Master filter: each filter's response (fx.c master_filter_db), 20 Hz .. 20 kHz across, +12 .. -24 dB down; the
 * drums', the melodic group's and the mix's, one above the other, their knobs' words beside (LOOM fa088b9) */
static void draw_mfilt(void)
{
    static const char *const NM[3] = {"drums", "melodic", "mix"};
    uint8_t ms[NMS];
    const uint8_t *m = mod_shown(MODT_MST, proj.master, ms, NMS);   /* (MOD VIEW: as the MOD lanes play them) */
    uint32_t h = hash_u(hash_u(2166136261u, 0x3Bu), (uint32_t)m[MS_DFILT] | (uint32_t)m[MS_MELF] << 8 |
                                                     (uint32_t)m[MS_MFILT] << 16 | (uint32_t)m[MS_FRES] << 24);
    const int32_t x0 = 16, w = 208, y0 = LARGE ? 2 : 10, gap = 4;
    const int32_t ph = (MAIN_H - y0 - 2 * gap - 6) / 3 < 30 ? (MAIN_H - y0 - 2 * gap - 6) / 3 : 30;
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
            ui_r(x0 + 6, ty, text_w(&FONT_XS, NM[j]) + 4, HRC(FONT_XS.h, 0, CK_PANEL));
            ui_r(x0 + w - 10 - tw, ty, tw + 4, HRC(FONT_XS.h, 0, CK_PANEL));
            ui_t(x0 + 8, ty, NM[j], FSPEC(FT_XS, AL_L, CK_DIM));
            text_r(x0 + w - 8, ty, &FONT_XS, t, on ? K_TEXT : K_DIM);
        }
    }
    cv_blit(0, MAIN_Y);
}
static const felucca_font_t *setup_f;                /* setup_row's face (0: FONT_S) */
static void setup_row(int32_t y, uint16_t name, const char *val)
{
    const felucca_font_t *f = setup_f ? setup_f : &FONT_S;
    cv_text_b(12, y, f, name, K_DIM);
    text_r(228, y, f, val, K_TEXT);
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
    int32_t x0 = 16, w = 208, cy = 40;
    pen_t pn = {0};
    char t[24];
    if (!begin_main(h))
        return;
    if (!sh) {
        ui_tb(120, 24, S_THE_SHARED_LFO_IS_OFF, FSPEC(FT_B, AL_C, CK_TEXT));
        ui_tb(120, 50, S_TURN_KNOB_1_TO_CHOOSE_A_SHAPE, FSPEC(FT_S, AL_C, CK_DIM));
    } else if (sh - 1 == GS_PUMP) {              /* a pump: a record of its duck, scrolling (duck_trace) */
        duck_trace(NTRK, -engine_glfo_now(), x0, cy - 24, w, 48);
        bpe_cat(t, S_DUCKS_THE_VOLUME);
        ui_t(16, 72, t, FSPEC(FT_XS, AL_L, CK_DIM));
        {
            int ks = g[TP_P1];
            char kt[24];
            s_cat(bpe_cat(kt, S_KITS), ks >= 1 && ks <= NDRUM ? DL_SOUND_NAME[ks - 1] : "all sounds");
            ui_t(224, 72, kt, FSPEC(FT_XS, AL_R, CK_DIM));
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
        s_cat(bpe_cat(t, S_MOVES), GLFO_DEST[g[TP_LDEST] % NGD]);
        ui_t(16, 72, t, FSPEC(FT_XS, AL_L, CK_DIM));
        {                                         /* (on a kit: the sound it moves) */
            int ks = g[TP_P1];
            char kt[24];
            s_cat(bpe_cat(kt, S_KITS), ks >= 1 && ks <= NDRUM ? DL_SOUND_NAME[ks - 1] : "all sounds");
            ui_t(224, 72, kt, FSPEC(FT_XS, AL_R, CK_DIM));
        }
    }
    for (int i = 0; i < NTRK; i++) {             /* the tracks it moves: black keys 1-8 */
        int32_t x = 16 + i * 26, on = route >> i & 1;
        cv_round(x, 90, 22, 16, 4, on ? trk_ink(i) : K_PANEL);
        text_c(x + 11, 92, &FONT_XS, TRACK_NAME[i], on ? K_BG : K_DIM);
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
    e = bpe_cat(e, S_PEAK_2);
    e = num_s(peak, e);
    bpe_cat(e, S_LIT_12);
    setup_row(LY(2, 1), S_AUDIO_LOAD_2, t);
    e = num_s((uint32_t)eng_voices, t);
    e = bpe_cat(e, S_OF);
    e = num_s((uint32_t)eng_voices_max, e);
    setup_row(LY(18, 14), S_VOICES, t);
    setup_row(LY(34, 27), S_SECOND_CORE, CORE2_NAME[engine_core2_state() & 3]);
    num_s(eng_guard_count, t);
    setup_row(50, S_GUARD_TRIPS, t);
    num_s(xr, t);
    setup_row(66, S_DROPOUTS_2, t);
    setup_row(LY(82, 53), S_VERSION, APP_VERSION);
    e = num_s((uint32_t)(uh_nst - uh_undone), t);    /* (local fork) the undo stages held, of UNDO_N */
    e = bpe_cat(e, S_LIT_19);
    e = num_s(uh_undone, e);
    e = bpe_cat(e, S_OF);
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
    cv_text(8, y - LARGE, LY(&FONT_XS, F_CAP), label, lc);   /* (large type: the label small, as the cells) */
    for (int j = 0; j < 16; j++) {               /* the bar shown (OCT): steps bar * 16 .., a shorter pattern round again */
        int32_t x = 54 + j * 11;
        int i = bar * 16 + j;
        step_t w;
        const step_t *st = &w, *own = pst(a, i % (tp_len(a) ? tp_len(a) : 1));
        uint16_t c;
        if (p)
            st = pst(p, i % (tp_len(p) ? tp_len(p) : 1));
        else
            weave_step(&pats, a, ka, b, kb, rule, (uint32_t)i, &w);
        c = step_empty(st) ? K_PANEL : p ? (p == a ? ca : cb) : memcmp(&w, own, sizeof w) ? cb : ca;
        cv_round(x, y + 1, 9, 10, 2, c);
        if (j % 4 == 0 && step_empty(st))
            ui_r(x + 4, y + 9, 1, HRC(2, 0, CK_LINE));     /* (the beats, where nothing is) */
    }
}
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
/* a text cut to w px, as many letters as fit. The layout audit cannot see a cut made here (text_fit reports its own) */
static void cut_to(char *s, int32_t w)
{
    for (uint32_t n = s_len(s); n && text_w(&FONT_XS, s) > w;)
        s[--n] = 0;
}
#define BAND_NAME_W 67                               /* Band's columns: a track's sound, the list, and what a row of the */
#define BAND_LIST_W 105                              /* list leaves around its two names (every factory name fits whole: */
#define BAND_LIST_PAD 13                             /* tools/lint_band_names.py reads these) */
/* a row of a list of sounds, at -3..3 from the one in the middle, which is filled if it is the one there is (on): its name,
 * its engine at the right ("": none), the name fading outward as far as it is still read */
static void draw_sound(int32_t x, int32_t w, int at, int on, char *nm, const char *eg)
{
    const int32_t y = 52 + at * 16, ty = cap_y(y, 14, &FONT_XS), ew = text_w(&FONT_XS, eg);
    const uint32_t d = at ? (uint32_t)(at < 0 ? -at : at) : !on;
    if (!d)
        ui_r(x, y, w, HRC(15, 3, CK_SEL));
    cut_to(nm, w - BAND_LIST_PAD - ew);
    cv_text(x + 4, ty, &FONT_XS, nm, d ? ink_mix(K_TEXT, d == 3 ? 11u : 18u - 3u * d) : K_BG);
    cv_text(x + w - 4 - ew, ty, &FONT_XS, eg, d ? K_DIM : K_PANEL2);
}
/* Band: the eight tracks' sounds, their meters (Arrange's), octaves and what is kept, the picked track's row on its color; its
 * list */
static void draw_band(void)
{
    const int pick = band_trk();
    char nm[NAME_LEN + 6];                           /* ("U64 " and a name) */
    int mh[NTRK];
    uint32_t h = track_meters(mh, hash_u(hash_u(band_see(), 0x62u), band_keep | (uint32_t)seq.mute << 8));
    for (int t = 0; t < NTRK; t++)
        h = hash_u(hash_s(h, track_sound(t, nm)), (uint32_t)proj.trk[t].par[TP_ENGINE] | (uint32_t)proj.trk[t].par[TP_OCT] << 8);
    if (!begin_main(h))
        return;
    for (int t = 0; t < NTRK; t++) {
        const int32_t y = 4 + t * 14, ty = cap_y(y, 14, &FONT_XS);
        const uint16_t ink = trk_ink(t), tc = t == pick ? K_BG : ink;
        const uint32_t c = t == pick ? CK_BG : CK_TEXT;
        if (t == pick)
            cv_round(9, y + 1, 114, 14, 3, ink);       /* (clear of the descenders above) */
        track_meter(t, y + 11, mh[t], (int)(seq.mute >> t & 1u));
        cv_text(12, ty, &FONT_XS, TRACK_NAME[t], tc);
        s_cat(nm, track_sound(t, nm));
        cut_to(nm, BAND_NAME_W);
        ui_t(29, ty, nm, FSPEC(FT_XS, AL_L, c));
        ui_t(111, ty, band_oct(t), FSPEC(FT_XS, AL_R, c));
        if (band_keep >> t & 1u)
            ui_r(114, y + 4, 5, HRC(5, 2, c));
    }
    ui_r(127, 6, 1, HRC(108, 0, CK_LINE));
    if (band_seen.n) {
        const int kit = is_drum(pick);
        int16_t row[BAND_ROWS];
        band_rows(row, band_seen.at, band_seen.n);
        for (int i = 0; i < BAND_ROWS; i++)
            if (row[i] >= 0) {
                if (kit)
                    kit_label(row[i], nm);
                else
                    s_cat(nm, preset_name(row[i], nm));
                draw_sound(131, BAND_LIST_W, i - BAND_ROWS / 2, band_seen.at >= 0, nm, kit ? "" : band_eng_name(row[i]));
            }
    } else {
        ui_tb(184, 44, S_NO_PRESETS_2, FSPEC(FT_XS, AL_C, CK_DIM));
        if (is_midi(pick))
            ui_tb(184, 60, S_ON_A_MIDI_TRACK, FSPEC(FT_XS, AL_C, CK_DIM));
    }
    cv_blit(0, MAIN_Y);
}
static void draw_page(void)
{
    int trk = sel_trk();
    if (ui.card) {
        draw_card();
        return;
    }
    if (lst.open) {
        draw_list();
        return;
    }
    switch (ui.page) {
    case P_ARRANGE: draw_arrange(); break;
    case P_SONG: draw_song(); break;
    case P_BAND: draw_band(); break;
    case P_EUC: draw_euclid(trk); break;
    case P_STEPS: case P_BAR:                        /* (P_BAR: SEQ's second page of knobs, the same steps) */
        if (ui.in.ed == ED_CHORD && is_seqt(trk) && !is_drum(trk))
            if (ui.in.chord_pool)
                draw_step_pool();
            else
                draw_step_chord();
        else
            draw_steps();
        break;
    case P_CHARACTER: case P_INSERT2: case P_FX1: case P_FX2: case P_MASTER2:
        draw_slot_pg(ui.page);
        break;
    case P_SENDS: draw_sends(); break;
    case P_ENGINE: case P_PLAY: case P_PLAY2: case P_SUB: case P_ENV: case P_ENV2: case P_KITF: case P_FILTER: case P_LFO:
    case P_LFO2: case P_MENV1: case P_MENV2: case P_PLAYERS: case P_PLAYERS2: case P_PLAYERS3:
        if (trk == AUX_BRAIN)
            draw_brain();
        else if (trk == AUX_WEAVE)
            draw_weave_play();
        else if (is_aux(trk))
            draw_slot_pg(fx_pg(trk));            /* (an effect track's Engine page: its slot's) */
        else if (ui.page == P_ENGINE || (is_drum(trk) && (ui.page == P_PLAY || ui.page == P_SUB)))
            draw_engine();
        else if (ui.page == P_PLAY)
            draw_play();
        else if (ui.page == P_PLAY2 && is_drum(trk))
            draw_sends();
        else if (ui.page == P_PLAY2 && is_midi(trk))
            draw_play2();
        else if (ui.page == P_PLAY2)
            draw_volume();
        else if (ui.page == P_SUB)
            draw_sub();
        else if (ui.page == P_ENV && is_drum(trk))
            draw_key_env();
        else if (ui.page == P_ENV2 && is_drum(trk))
            draw_key_fenv();
        else if (ui.page == P_ENV || ui.page == P_ENV2 || ui.page == P_MENV1 || ui.page == P_MENV2)
            draw_env(ui.page == P_ENV ? 0 : ui.page == P_ENV2 ? 1 : 2 + ui.page - P_MENV1);
        else if (ui.page == P_FILTER || ui.page == P_KITF)
            draw_filter();
        else if (ui.page == P_LFO || ui.page == P_LFO2)
            draw_lfo();
        else
            draw_players();
        break;
    case P_MIX: draw_mix(); break;
    case P_THROWS: draw_punch(); break;
    case P_WEAVE: draw_weave(); break;
    case P_NOFX: draw_nofx(); break;
    case P_MASTER: case P_MASTER3: draw_master(); break;
    case P_MFILT: draw_mfilt(); break;
    case P_GLFO: draw_glfo(); break;
    case P_MOD: draw_mod(); break;
    default: draw_status(); break;
    }
}
