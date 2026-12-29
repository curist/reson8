/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' cards.c: the help cards (tools/gen_cards.py reads the rows here). A part of pages.c, which says the order. */

/* the help cards: a button held alone for a second says what it does on this page */
#define PG(p) (1ull << (p))                          /* (more than 32 pages: 64 bits) */
_Static_assert(NPAGES <= 64, "PG: a page's bit in a 64-bit mask");
#define PG_ANY (~0ull)
#define PG_STEPS (PG(P_STEPS) | PG(P_BAR))
#define PG_SOUND (PG(P_ENGINE) | PG(P_PLAY) | PG(P_PLAY2) | PG(P_SUB) | PG(P_ENV) | PG(P_ENV2) | PG(P_KITF) | PG(P_FILTER) | \
                  PG(P_MENV1) | PG(P_MENV2) | \
                  PG(P_CHARACTER) | PG(P_LFO) | PG(P_LFO2))
#if 0 /* CARD rows: {button, pages, title, line 1, line 2 or 0}; tools/gen_cards.py packs their text into cards.h */
    {B_SEQ, PG(P_MOD), "MOD lanes", "Each lane moves a knob over the steps. Tap a step for a value,",
     "or hold it and turn KNOB 4. SEL adds lanes, ALGORITHM picks one."},
    {B_SEQ, PG(P_STEPS), "Chord", "Hold a melodic step and tap SEQ. Release the step.",
     "Play a chord or pick pool notes. HOME ends the edit."},
    {B_SEQ, PG(P_EUC), "Euclid", "Spreads pulses evenly across your pattern.", "PULSES adds hits. OFFSET moves them."},
    {B_SEQ, PG_ANY, "Steps", "The white keys are the bar's 16 steps. Hold SEQ and play notes,",
     "then press steps to write them. Hold several to edit them all."},
    {B_EDIT, PG_STEPS, "Lock", "Hold a step and press EDIT, ENV, FX or LFO to edit that step.",
     "Let go. Turn to lock, SEL + knob to clear. HOME ends edits."},
    {B_EDIT, PG_ANY, "Engine", "PRESETS picks sounds. Kit: step then EDIT latches locks.",
     "Hold EDIT to play the keys. Turn ALGORITHM to change the engine."},
    {B_ENV, PG(P_MENV1) | PG(P_MENV2), "Mod Env", "It moves one knob of the sound from each note's start.",
     "Press SEL for its target, sustain and loop."},
    {B_ENV, PG_ANY, "Envelopes", "Shapes each note: amp, filter and two mod envelopes.",
     "PRESETS changes the filter type."},
    {B_FX, PG_ANY, "Effects", "Two inserts, the sends and the throws. Keys play throws.",
     "Press PRESETS for the effect, SEL for its extras."},
    {B_LFO, PG_ANY, "LFO", "Turn KNOB 1 for the type and the others to shape it.", "Turn SELECT for two more knobs."},
    {B_ARP, PG_STEPS, "Tricks", "Hold a step, tap ARP and let go. HOME ends edits.",
     "KNOBS 1 3 tricks, 2 4 values. SELECT: its player."},
    {B_ARP, PG_ANY, "Players", "Plays the notes you hold as an arp, a strum, held or at random.",
     "Random: tap steps on or off. Hold one and press SEQ for the pool."},
    {B_GLO, PG(P_MFILT), "Master Filter", "KNOB 1 for drums, KNOB 2 for melodic, KNOB 3 for the mix.",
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
    uint32_t at = CARD[i].off;
    char *p = buf;
    *title = p;
    p = bpe_next(p, CARD_BUF_MAX, &at) + 1;
    *l1 = p;
    p = bpe_next(p, (uint32_t)(buf + CARD_BUF_MAX - p), &at) + 1;
    *l2 = p;
    bpe_next(p, (uint32_t)(buf + CARD_BUF_MAX - p), &at);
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
/* where a card's text ends (the box's top in *top): both lines wrapped at CARD_W */
#define CARD_W 216
static int32_t card_end_text(const char *l1, const char *l2, int32_t *top)
{
    int32_t n = wrap_do(0, 0, CARD_W, &FONT_S, l1, 0, 0) / CARD_LH +
                (l2 ? wrap_do(0, 0, CARD_W, &FONT_S, l2, 0, 0) / CARD_LH : 0);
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
/* nm_at under names_long: table t's longest name */
static uint32_t name_longest(names_t t, uint32_t i)
{
    size_t was = 0;
    for (uint32_t k = 0; k < sizeof NAMES_PLAIN / sizeof NAMES_PLAIN[0]; k++)
        if (NAMES_PLAIN[k].of == t && strlen(NAMES_PLAIN[k].s) > was) {
            was = strlen(NAMES_PLAIN[k].s);
            i = NAMES_PLAIN[k].i;
        }
    return i;
}
/* host.c's "texts": a packed text unpacks to s, in a buffer of each length up to its own and past it: as much of it as
 * fits, its 0, nothing after */
static int text_audit(text_t t, const char *s)
{
    const uint32_t len = s_len(s);
    char u[TXT_MAX];
    for (uint32_t lim = 1; lim <= len + 2u; lim++) {
        char b[TXT_MAX + 3];
        const uint32_t fits = len < lim ? len : lim - 1u;
        memset(b, 1, sizeof b);
        const char *e = s_cat_n(b, t, lim);
        if (e != b + fits || memcmp(b, s, fits) || b[fits] || b[fits + 1u] != 1) {
            printf("  FAIL \"%s\" into %u bytes\n", s, (unsigned)lim);
            return 0;
        }
    }
    return !strcmp(txt(t, u), s) && s_eq(t, s) && txt0(t) == s[0];
}
/* every string, every name of every table (asked for in several orders: nm_at keeps places) and every CC. -> how many */
static int texts_audit(void)
{
    const int n = (int)(sizeof TEXT_PLAIN / sizeof TEXT_PLAIN[0]), m = (int)(sizeof NAMES_PLAIN / sizeof NAMES_PLAIN[0]);
    for (int i = 0; i < n; i++)
        if (!text_audit(TXT_AT(TEXT_PLAIN[i].at), TEXT_PLAIN[i].s))
            return 0;
    for (int by = 1; by < 60; by += 7)
        for (int i = 0; i < m; i++) {
            const int k = i * by % m;                /* (m is no multiple of them: every one) */
            if (m % by == 0 && by > 1)
                break;
            if (!text_audit(nm_at(NAMES_PLAIN[k].of, NAMES_PLAIN[k].i), NAMES_PLAIN[k].s))
                return 0;
        }
    for (int c = 0; c < 128; c++) {
        char s[8];
        snprintf(s, sizeof s, "cc %d", c);
        if (!text_audit(TXT(NM_CC(c)), s))
            return 0;
    }
    return n + m + 128;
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
    ui_r(0, 4, 240, HRC(CARD_H - 8, 8, CK_PANEL));
    {
        int32_t top = 4 + (CARD_H - 8 - 20) / 2;
        if (i >= 0) {
            card_unpack(i, buf, &title, &l1, &l2);
            card_end_text(l1, l2, &top);
        } else if (top < 10)
            top = 10;
        x = pill_o(10, top, 0, nm_at(BTN_LABEL, (ui.card - 1) % NB), K_TEXT, K_TEXT);
        y = top + 30;
    }
    if (i >= 0) {
        ui_t(x + 10, cap_y(y - 30, 20, &FONT_B), title, FSPEC(FT_B, AL_L, CK_TEXT));
        ui_r(10, y - 6, 220, HRC(1, 0, CK_DIM));
        y = wrap(12, y, CARD_W, &FONT_S, l1, K_TEXT);
        if (l2)
            y = wrap(12, y + 4, CARD_W, &FONT_S, l2, K_DIM);
    }
}
