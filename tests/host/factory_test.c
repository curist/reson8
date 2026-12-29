/* SPDX-License-Identifier: MPL-2.0 */
/* The factory preset list itself: the hybrid's ten, then PM's twelve, the
 * pulse's seventeen, lofi's eleven, the frames' twenty-nine, h1 and VOX
 * (tools/presets/: felt.py .. vox.py; the generated table is the
 * factory's). Its first fifty presets are frozen whole in tests/fixtures/factory_prefix.ref. The region's
 * directory is the instruments' (app/instruments.c, tests/host/instr_test.sh), and a driver that asks for it reads the
 * payload the package carries (tests/host/res_fixture.h).
 *   factory_test             the checks
 *   factory_test --prefix    the first fifty rows, as the reference file holds them (freeze a deliberate change
 *                            with `build/host/factory_test --prefix > tests/fixtures/factory_prefix.ref`) */
/* hybrid-region: none -- the preset table read, nothing rendered (tools/lint_hybrid_region.py) */
/* region-base: none -- nothing rendered: its build does not link synth.c, so there is no synth_wt to set (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "synth.h"
#include "presets.h"                            /* build/gen: tools/gen_presets.py's table (synth.c's own, unlinked here) */

static int bad;
static void check(const char *what, int ok)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    bad |= !ok;
}

/* the factory list's first fifty presets, frozen whole: one line a preset — its name, its role (and a second after a
 * slash) and its engine
 * by the words (synth.h RL_* / EG_*, through synth.c's RL_NAME / EG_NAME; restated here because this unit links no
 * synth.c) and every NTP_SOUND byte in hex. The words as well as the numbers, because the sound gates read the role
 * and a role that moves in synth.h's list is a change too. */
#define PREFIX_N 50
static const char *const ROLE_NAME[] = {"bass", "lead", "pad", "keys", "pluck", "bell", "stab", "strings",
                                        "brass", "voice", "chord", "fx", "drum", "loop"};
static const char *const ENGINE_NAME[] = {"midi", "kit", "hybrid", "pm", "pulse", "lofi", "frames"};
static const char *const PREFIX = "tests/fixtures/factory_prefix.ref";

static int word_of(const char *const *names, int n, const char *w)
{
    int i;
    for (i = 0; i < n; i++)
        if (!strcmp(names[i], w))
            return i;
    return -1;
}

/* the place of the preset of that name; -1 none */
static int at(const char *name)
{
    for (int k = 0; k < (int)(sizeof PRESETS / sizeof PRESETS[0]); k++)
        if (!strcmp(PRESETS[k].name, name))
            return k;
    printf("    no preset \"%s\"\n", name);
    return -1;
}
/* its sound; the first preset's when there is none (said by at) */
static const preset_t *named(const char *name) { return &PRESETS[at(name) < 0 ? 0 : at(name)]; }

static const char *roles_of(char ro[24], int k)       /* "strings", or with a second role "strings/lead" */
{
    const int r2 = role_2nd(PRESETS[k].roles);
    snprintf(ro, 24, "%s%s%s", ROLE_NAME[role_main(PRESETS[k].roles)], r2 < 0 ? "" : "/", r2 < 0 ? "" : ROLE_NAME[r2]);
    return ro;
}

static void prefix_line(FILE *f, int k)
{
    int p;
    char ro[24];
    fprintf(f, "%s|%s|%s|", PRESETS[k].name, roles_of(ro, k), ENGINE_NAME[PRESETS[k].par[TP_ENGINE]]);
    for (p = 0; p < NTP_SOUND; p++)
        fprintf(f, "%02x%s", PRESETS[k].par[p], p + 1 < NTP_SOUND ? " " : "");
    fputc('\n', f);
}

/* every row of the frozen prefix against the table's own: name, role, engine, every sound byte */
static int prefix_ok(void)
{
    char ln[1024];
    FILE *f = fopen(PREFIX, "r");
    int k = 0, ok = 1;
    if (!f) {                                     /* (tracked: a missing reference is a failure, not a skip) */
        printf("    %s: cannot be read\n", PREFIX);
        return 0;
    }
    while (fgets(ln, sizeof ln, f) && ok) {
        char *c = ln, *name, *role, *eng, *bytes, *end;
        char ro[24];
        int p, e;
        if (*c == '#' || *c == '\n')
            continue;
        if (k >= PREFIX_N) {
            printf("    %s: more than %d rows\n", PREFIX, PREFIX_N);
            ok = 0;
            break;
        }
        name = c;
        if (!(c = strchr(c, '|'))) { ok = 0; break; }
        *c++ = 0;
        role = c;
        if (!(c = strchr(c, '|'))) { ok = 0; break; }
        *c++ = 0;
        eng = c;
        if (!(c = strchr(c, '|'))) { ok = 0; break; }
        *c++ = 0;
        bytes = c;
        e = word_of(ENGINE_NAME, (int)(sizeof ENGINE_NAME / sizeof ENGINE_NAME[0]), eng);
        if (strcmp(name, PRESETS[k].name) || strcmp(role, roles_of(ro, k)) || e != (int)PRESETS[k].par[TP_ENGINE]) {
            printf("    preset %d: %s|%s|%s, the table's %s|%s|%s\n", k, name, role, eng, PRESETS[k].name,
                   ro, ENGINE_NAME[PRESETS[k].par[TP_ENGINE]]);
            ok = 0;
            break;
        }
        for (p = 0; p < NTP_SOUND; p++) {
            char *tok = bytes;
            unsigned long v;
            while (*tok == ' ' || *tok == '\t')   /* (the bytes are one space apart; the first is not led) */
                tok++;
            v = strtoul(tok, &end, 16);
            if (end == tok || v != PRESETS[k].par[p]) {
                if (end == tok)
                    printf("    preset %d \"%s\": parameter %d is missing, the table's %d\n", k, name, p,
                           PRESETS[k].par[p]);
                else
                    printf("    preset %d \"%s\": parameter %d is %.*s, the table's %d\n", k, name, p,
                           (int)(end - tok), tok, PRESETS[k].par[p]);
                ok = 0;
                break;
            }
            bytes = end;
        }
        while (*bytes == ' ' || *bytes == '\t' || *bytes == '\n' || *bytes == '\r')
            bytes++;
        if (ok && *bytes) {
            printf("    preset %d \"%s\": more than %d sound bytes\n", k, name, NTP_SOUND);
            ok = 0;
        }
        k++;
    }
    fclose(f);
    if (ok && k != PREFIX_N) {
        printf("    %s: %d rows, %d expected\n", PREFIX, k, PREFIX_N);
        ok = 0;
    }
    return ok;
}

/* the eleven lofi presets, by main role (gen_presets.py ordered) and in the recipe's order within one (tools/presets/lofi.py): the landing's five, then
 * the owner's two ear rounds' five (four from the six-candidate round, one from the 1-bit round), then the owner's
 * "soft keys" (2026-12-07) */
static const char *const LOFI[] = {
    "pulse ld", "wave lead", "step lead", "saw lead", "stair wob", "vox lead", "sq 50", "soft keys",
    "arp 8bit", "noise perc", "wave bass"};

/* the twenty-nine frames presets, by main role and in the recipe's order within one (tools/presets/frames.py): our LOOM fork's jacquard set, all
 * of it at 83f206e, every value the fork's; its own sound is renamed with the engine, and "nasal brass" is the fork's
 * "trumpet" (this tree's "trumpet" is the hybrid's). The first eleven, then the fork's 2026-10-28 round's six and its
 * 2026-10-29 round's twelve (the scan-envelope patches) */
static const char *const FRAMES[] = {
    "frames", "glass keys", "octave keys", "soft square", "digi pluck", "sitar", "vowel pluck", "bent pluck",
    "shimmer", "prime bell", "vowel pad", "octave pad", "spiral pad", "fib bloom", "grain pad", "robot vox",
    "yow", "nasal brass", "throat stab", "grit stab", "chip lead", "nasal lead", "wah lead", "growl", "wobble",
    "throat bass", "fold punch", "radio", "chirp zap"};

/* "pulse ld"'s par, byte by byte, as its recipe writes it: the panel's four values, the page's neutral voice (the
 * filter open and unpitched, the LFO and the character off, no sends) and the second page at 0. A value the recipe
 * leaves out is the engine's default, which is why this is the recipe and not a render's choices. */
static const unsigned char PULSE_LD[][2] = {
    {TP_E1, 0}, {TP_E2, 0}, {TP_E3, 1}, {TP_E4, 127},
    {TP_VMODE, VM_POLY}, {TP_PORTA, 0}, {TP_BEND, 2}, {TP_VOLUME, 100},
    {TP_A, 0}, {TP_D, 60}, {TP_S, 90}, {TP_R, 30},
    {TP_FA, 0}, {TP_FD, 60}, {TP_FS, 0}, {TP_FR, 40},
    {TP_CUT, 127}, {TP_RES, 0}, {TP_FENV, 64}, {TP_KTRK, 64}, {TP_FTYPE, FT_LP24},
    {TP_SEND1, 0}, {TP_SEND2, 0},
    {TP_LTYPE, LT_OFF}, {TP_LSPEED, 3}, {TP_LAMT, 64}, {TP_LDEST, LD_FILTER}, {TP_LX, 0}, {TP_LX2, 1},
    {TP_CTYPE, CT_OFF}, {TP_CAMT, 64}, {TP_CTONE, 64}, {TP_CMIX, 127},
    {TP_X1, 0}, {TP_X2, 0}, {TP_X3, 0}, {TP_X4, 0}, {TP_OCT, 2},
};

/* "noise perc"'s par, byte by byte, as its recipe writes it (the ear round's table): 8-bit depth, the noise wave, tone
 * 100, the crush at 40; the same neutral voice `pulse ld` takes, and octave 0 (the stored 2), a pluck role's own */
static const unsigned char NOISE_PERC[][2] = {
    {TP_E1, 2}, {TP_E2, 3}, {TP_E3, 0}, {TP_E4, 100},
    {TP_VMODE, VM_POLY}, {TP_PORTA, 0}, {TP_BEND, 2}, {TP_VOLUME, 100},
    {TP_A, 0}, {TP_D, 20}, {TP_S, 0}, {TP_R, 15},
    {TP_FA, 0}, {TP_FD, 60}, {TP_FS, 0}, {TP_FR, 40},
    {TP_CUT, 127}, {TP_RES, 0}, {TP_FENV, 64}, {TP_KTRK, 64}, {TP_FTYPE, FT_LP24},
    {TP_SEND1, 0}, {TP_SEND2, 0},
    {TP_LTYPE, LT_OFF}, {TP_LSPEED, 3}, {TP_LAMT, 64}, {TP_LDEST, LD_FILTER}, {TP_LX, 0}, {TP_LX2, 1},
    {TP_CTYPE, CT_OFF}, {TP_CAMT, 64}, {TP_CTONE, 64}, {TP_CMIX, 127},
    {TP_X1, 40}, {TP_X2, 0}, {TP_X3, 0}, {TP_X4, 0}, {TP_OCT, 2},
};

/* "step lead"'s par, byte by byte, as its recipe writes it: E1 3 is `step` (E1's four positions since 2026-11-21: the
 * `1bit` position between `8bit` and `step` was dropped, so every STEP recipe moved from 4 to 3), the pulse, duty 25 %,
 * tone open, STEP's divider at 8 (`d7`), the same neutral voice `pulse ld` takes and the lead's own envelope */
static const unsigned char STEP_LEAD[][2] = {
    {TP_E1, 3}, {TP_E2, 0}, {TP_E3, 1}, {TP_E4, 127},
    {TP_VMODE, VM_POLY}, {TP_PORTA, 0}, {TP_BEND, 2}, {TP_VOLUME, 100},
    {TP_A, 0}, {TP_D, 64}, {TP_S, 127}, {TP_R, 55},
    {TP_FA, 0}, {TP_FD, 60}, {TP_FS, 0}, {TP_FR, 40},
    {TP_CUT, 127}, {TP_RES, 0}, {TP_FENV, 64}, {TP_KTRK, 64}, {TP_FTYPE, FT_LP24},
    {TP_SEND1, 0}, {TP_SEND2, 0},
    {TP_LTYPE, LT_OFF}, {TP_LSPEED, 3}, {TP_LAMT, 64}, {TP_LDEST, LD_FILTER}, {TP_LX, 0}, {TP_LX2, 1},
    {TP_CTYPE, CT_OFF}, {TP_CAMT, 64}, {TP_CTONE, 64}, {TP_CMIX, 127},
    {TP_X1, 0}, {TP_X2, 0}, {TP_X3, 8}, {TP_X4, 0}, {TP_OCT, 2},
};

static int matches(const uint8_t *p, const unsigned char (*kv)[2], int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (p[kv[i][0]] != kv[i][1])
            return 0;
    return 1;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--prefix")) {   /* the frozen prefix's own rows, to write it */
        int i;
        printf("# SPDX-License-Identifier: MPL-2.0\n"
               "# the factory list's first %d presets, frozen whole (tests/host/factory_test.c): one line a preset, its\n"
               "# name, role and engine by the words synth.h's RL_* / EG_* tables give them, then every NTP_SOUND byte in\n"
               "# hex. Written from the table before the frames recipes landed (2026-11-23, Task 6 of the frames\n"
               "# engine's landing), widened from 37 to 39 by the bass spike's two (2026-11-24) and\n"
               "# to 40 by lofi's \"soft keys\" (2026-12-07), to 43 by the curated sets' three hybrid presets at 6..8\n"
               "# (2026-12-09: the lofi rows they pushed past 40 kept), to 49 by the strings and chord files' six\n"
               "# on the pulse (2026-12-23), to 50 by the cello, put in groups the same day (gen_presets.py\n"
               "# ordered), and compared row by row from then on;\n"
               "# a deliberate\n"
               "# change re-freezes it with\n"
               "#   build/host/factory_test --prefix > %s\n", PREFIX_N, PREFIX);
        for (i = 0; i < PREFIX_N && i < (int)(sizeof PRESETS / sizeof PRESETS[0]); i++)
            prefix_line(stdout, i);
        return 0;
    }
    static const struct { const char *name; uint8_t inst, algo; } chords[] = {
        {"sun stab", 0, 1},
        {"cut glass", 6, 5},
        {"pinwheel", 1, 5},
        {"snap lead", 0, 1},
        {"velvet keys", 6, 0},
        {"soft brass", 4, 3},
        {"pocket stab", 2, 0},
        {"tin bell", 6, 1},
        {"sour pair", 0, 5},
        {"duck dive", 0, 4},
    };
    enum { H1_CHORDS = (int)(sizeof chords / sizeof chords[0]), FACTORY_COUNT = 132 + H1_CHORDS + 15 + 7 + 8 + 8 + 7 };
    /* NPRESETS, spelled with sizeof because this unit links no synth.c (synth.h declares them, the generated header
     * defines the table) */
    int n = (int)(sizeof PRESETS / sizeof PRESETS[0]);
    int k, named_chip = 0;
    {   /* the engines' groups, in order, each from the sound a new project has on it; the hybrid's in families, each with its
         * set's number, which is not its place */
        static const struct { const char *name; int engine, n; } first[] = {
            {"grand", EG_HYBRID, 10}, {"e-piano", EG_PM, 12}, {"reed", EG_PULSE, 17}, {"pulse ld", EG_LOFI, 11},
            {"aah pad", EG_VOX, 22}, {"frames", EG_FRAMES, 29}, {"moon", EG_H1, 86}};
        static const struct { const char *name; int set; } hyb[] = {
            {"grand", 0}, {"ep200", 6}, {"nylon", 1}, {"steel", 8}, {"bass", 2}, {"harp", 7}, {"violin", 5}, {"cello", 9},
            {"flute", 3}, {"trumpet", 4}};
        int ok = n == FACTORY_COUNT, e, p = 0;
        for (e = 0; e < (int)(sizeof first / sizeof first[0]); e++) {
            ok &= at(first[e].name) == p;
            for (k = 0; k < first[e].n && p < n; k++, p++)
                ok &= PRESETS[p].par[TP_ENGINE] == first[e].engine;
        }
        check("each engine's presets are together, from the one a new project has: \"grand\", \"e-piano\", \"reed\", "
              "\"pulse ld\", \"frames\", \"moon\", \"aah pad\"", ok && p == n);
        for (ok = 1, k = 0; k < 10; k++)
            ok &= !strcmp(PRESETS[k].name, hyb[k].name) && PRESETS[k].par[TP_E1] == hyb[k].set;
        check("the hybrid's ten in families (keys, guitars, bass, harp, strings, winds), each on its own set", ok);
    }
    check("the whole first fifty presets are tests/fixtures/factory_prefix.ref's, row by row: name, role, "
          "engine and every sound byte", prefix_ok());
    {
        int ok = 1;
        for (k = 0; k < 11; k++)
            ok &= !strcmp(PRESETS[at(LOFI[0]) + k].name, LOFI[k]) && PRESETS[at(LOFI[0]) + k].par[TP_ENGINE] == EG_LOFI;
        check("lofi's eleven: the leads from \"pulse ld\", then keys, plucks and the bass", ok);
    }
    {
        int ok = n == FACTORY_COUNT;
        for (k = 0; k < 29; k++)
            ok &= at(FRAMES[k]) == at(FRAMES[0]) + k && named(FRAMES[k])->par[TP_ENGINE] == EG_FRAMES;
        check("the frames' twenty-nine: the keys from \"frames\", then plucks, bells, pads, voices, brass, stabs, leads, basses "
              "and effects", ok);
    }
    {   /* h1's first twenty-one (tools/presets/h1.py): TIDE's seven, KNOT's eight and PIP's six (LEAP and DUO on X2 only:
         * twins of pip pulse), each instrument's together with what came later (gen_presets.py ordered) */
        static const char *const H1N[21] = {"moon", "sun", "storm", "comet", "abyss", "eclipse", "aurora", "pure",
                                            "knot bell", "glass", "knot organ", "gong", "box", "chime", "void",
                                            "pip pulse", "pip stairs", "pip pwm", "pip triad", "pip wave", "pip noise"};
        static const char *const from[3] = {"moon", "pure", "pip pulse"};
        int ok = n == FACTORY_COUNT;
        for (k = 0; k < 21; k++) {
            const int x1 = k >= 15 ? 2 : k >= 7, in = k - (x1 == 2 ? 15 : x1 ? 7 : 0);
            ok &= at(H1N[k]) == at(from[x1]) + in && named(H1N[k])->par[TP_ENGINE] == EG_H1 &&
                  named(H1N[k])->par[TP_X1] == x1;
        }
        for (k = 1; k < n; k++)
            ok &= PRESETS[k].par[TP_ENGINE] != EG_H1 || PRESETS[k - 1].par[TP_ENGINE] != EG_H1 ||
                  PRESETS[k].par[TP_X1] >= PRESETS[k - 1].par[TP_X1];
        check("h1's by instrument, TIDE's from \"moon\", KNOT's from \"pure\", PIP's from \"pip pulse\", each in its order", ok);
    }
    {
        static const char *const names[] = {"lava molten", "lava square", "lava growl", "lava reed",
                                            "lava hollow", "lava shred", "lava quake", "lava hoover"};
        static const uint8_t x2[] = {0, 2, 3, 4, 5, 6, 7, 8};
        int ok = n == FACTORY_COUNT;
        for (k = 0; k < 8 && at(names[0]) + k < n; k++) {
            const preset_t *p = &PRESETS[at(names[0]) + k];
            ok &= !strcmp(p->name, names[k]) && p->par[TP_ENGINE] == EG_H1 && p->par[TP_X1] == 3 &&
                  p->par[TP_X2] == x2[k] && p->par[TP_FTYPE] == FT_DYNAMIC && p->par[TP_CTYPE] == CT_OFF;
        }
        check("LAVA's eight presets follow PIP, with ACID on X2 only and the track filter open", ok);
    }
    {
        static const char *const names[] = {"cruise", "turbo keys", "turbo slap", "turbo mall", "turbo lead", "arcade",
                                            "turbo night"};
        static const uint8_t x2[] = {0, 1, 2, 4, 5, 6, 7};
        int ok = n == FACTORY_COUNT;
        for (k = 0; k < 7 && at(names[0]) + k < n; k++) {
            const preset_t *p = &PRESETS[at(names[0]) + k];
            ok &= !strcmp(p->name, names[k]) && p->par[TP_ENGINE] == EG_H1 && p->par[TP_X1] == 4 &&
                  p->par[TP_X2] == x2[k] && p->par[TP_FTYPE] == FT_DYNAMIC && p->par[TP_CTYPE] == CT_OFF;
        }
        check("TURBO's seven presets follow LAVA, with the track filter open", ok);
    }
    {
        static const char *const names[] = {"handpan", "tongue drum", "kalimba", "marimba", "koi drops", "gamelan",
                                            "koi bowl", "koi rain"};
        int ok = n == FACTORY_COUNT;
        for (k = 0; k < 8 && at(names[0]) + k < n; k++) {
            const preset_t *p = &PRESETS[at(names[0]) + k];
            ok &= !strcmp(p->name, names[k]) && p->par[TP_ENGINE] == EG_H1 && p->par[TP_X1] == 5 &&
                  p->par[TP_X2] == k && p->par[TP_FTYPE] == FT_DYNAMIC && p->par[TP_CTYPE] == CT_OFF;
        }
        check("KOI's eight presets follow TURBO, one an algorithm, X2 0..7, and the track filter open", ok);
    }
    {
        static const char *const names[] = {"urchin keys", "urchin bell", "urchin bass", "brass stack",
                                            "organ stack", "crystal", "metal gear", "chaos"};
        int ok = n == FACTORY_COUNT;
        for (k = 0; k < 8 && at(names[0]) + k < n; k++) {
            const preset_t *p = &PRESETS[at(names[0]) + k];
            ok &= !strcmp(p->name, names[k]) && p->par[TP_ENGINE] == EG_H1 && p->par[TP_X1] == 6 &&
                  p->par[TP_X2] == k && p->par[TP_FTYPE] == FT_DYNAMIC && p->par[TP_CTYPE] == CT_OFF;
        }
        check("URCHIN's eight presets follow KOI, one an algorithm, X2 0..7, and the track filter open", ok);
    }
    {
        static const char *const names[] = {"ink brush", "ink reed", "ink flute", "ink erhu", "ink whistle",
                                            "theremin", "ink fuzz", "ink glitch"};
        int ok = n == FACTORY_COUNT;
        for (k = 0; k < 8 && at(names[0]) + k < n; k++) {   /* (FLUTE, WHISTLE and THEREMIN bypassed h1's filter: OPEN) */
            const preset_t *p = &PRESETS[at(names[0]) + k];
            ok &= !strcmp(p->name, names[k]) && p->par[TP_ENGINE] == EG_H1 && p->par[TP_X1] == 7 &&
                  p->par[TP_X2] == k &&
                  p->par[TP_FTYPE] == (k == 2 || k == 4 || k == 5 ? FT_DYNAMIC : FT_LP24) &&
                  p->par[TP_CTYPE] == CT_OFF;
        }
        check("INK's eight presets follow URCHIN, one an algorithm, X2 0..7, the track filter on the five that had "
              "h1's, and open for FLUTE, WHISTLE and THEREMIN", ok);
    }
    {
        static const char *const names[] = {"seance", "crypt", "wraith", "static", "haunt choir", "haunt bells",
                                            "haunt deep", "haunt void"};
        int ok = n == FACTORY_COUNT;
        for (k = 0; k < 8 && at(names[0]) + k < n; k++) {
            const preset_t *p = &PRESETS[at(names[0]) + k];
            ok &= !strcmp(p->name, names[k]) && p->par[TP_ENGINE] == EG_H1 && p->par[TP_X1] == 8 &&
                  p->par[TP_X2] == k && p->par[TP_FTYPE] == FT_DYNAMIC && p->par[TP_CTYPE] == CT_OFF;
        }
        check("HAUNT's eight presets follow INK, one an algorithm, X2 0..7, and the track filter open", ok);
    }
    {
        static const struct { const char *name; int algo; } row[] = {
            {"nebula", 0}, {"orbit drift", 1}, {"pulsar", 2}, {"orbit comet", 3}, {"quasar", 4}, {"orbit radio", 5},
            {"orbit hole", 7}};
        int ok = n == FACTORY_COUNT;
        for (k = 0; k < 7 && at(row[0].name) + k < n; k++) {
            const preset_t *p = &PRESETS[at(row[0].name) + k];
            ok &= !strcmp(p->name, row[k].name) && p->par[TP_ENGINE] == EG_H1 && p->par[TP_X1] == 9 &&
                  p->par[TP_X2] == row[k].algo && p->par[TP_FTYPE] == FT_DYNAMIC && p->par[TP_CTYPE] == CT_OFF;
        }
        check("ORBIT's seven presets follow HAUNT, one an algorithm but for WARP, and the track filter open", ok);
    }
    {
        int ok = n == FACTORY_COUNT;
        for (k = 0; k < H1_CHORDS; k++) {
            const preset_t *p = named(chords[k].name);
            ok &= !strcmp(p->name, chords[k].name) && p->par[TP_ENGINE] == EG_H1 && p->par[TP_X1] == chords[k].inst &&
                  p->par[TP_X2] == chords[k].algo && p->par[TP_VMODE] == VM_POLY;
        }
        check("the ten H1 chord sounds, each polyphonic on its instrument and algorithm", ok);
    }
    {
        static const char *const names[] = {"aah pad", "ooh choir", "hum lead", "vox stab",
                                            "monastery", "seraph", "alto", "vox keys", "dew", "undertone",
                                            "vox brass", "soul chop", "bloom", "velvet vox", "pulse choir"};
        static const int roles[] = {RL_PAD, RL_PAD, RL_LEAD, RL_STAB, RL_PAD, RL_PAD, RL_LEAD, RL_KEYS,
                                    RL_PLUCK, RL_BASS, RL_BRASS, RL_STAB, RL_PAD, RL_KEYS, RL_PAD};
        static const uint8_t modes[] = {VM_POLY, VM_POLY, VM_LEGATO, VM_POLY, VM_POLY, VM_POLY, VM_LEGATO,
                                        VM_POLY, VM_POLY, VM_LEGATO, VM_POLY, VM_POLY, VM_POLY, VM_POLY, VM_POLY};
        const preset_t *p[15];                       /* (as the recipes list them; by role in the table) */
        int ok = n == FACTORY_COUNT;
        for (k = 0; ok && k < 15; k++)
            p[k] = named(names[k]), ok = !strcmp(p[k]->name, names[k]) && role_main(p[k]->roles) == roles[k] &&
                                         p[k]->par[TP_ENGINE] == EG_VOX && p[k]->par[TP_VMODE] == modes[k];
        check("VOX's four original sounds (two pads, a legato lead and a poly stab) and the eleven expansion sounds, each its "
              "role and voice mode", ok);
        if (ok) {
            const uint8_t *stab = p[3]->par;
            check("VOX's first pad is a dry source with a reverb send",
                  p[0]->par[TP_E1] == 64 && !p[0]->par[TP_X1] && p[0]->par[TP_X2] == 64 && p[0]->par[TP_SEND2]);
            check("ooh choir sits between u and o, with breath, and hum lead glides",
                  p[1]->par[TP_E1] == 16 && p[1]->par[TP_X1] && p[2]->par[TP_PORTA]);
            check("vox stab closes a toward o on the first quarter of a synced sine",
                  stab[TP_E1] == 64 && stab[TP_LTYPE] == LT_WAVE && stab[TP_LDEST] == LD_SYNTH &&
                  stab[TP_LX] == 0 && stab[TP_LX2] == 1 && stab[TP_LSPEED] == 3 && stab[TP_LAMT] == 48);
            check("VOX expansion: monastery and seraph at BODY's ends, alto and undertone legato",
                  p[4]->par[TP_E2] < 32 && p[5]->par[TP_E2] > 96 && p[6]->par[TP_PORTA] &&
                  p[9]->par[TP_OCT] == 0);
            check("VOX expansion: keys, pluck, brass filter, tape, drive and the three wave LFOs",
                  p[7]->par[TP_E1] > 64 && p[8]->par[TP_D] > 80 && p[9]->par[TP_CTYPE] == CT_DRIVE &&
                  p[10]->par[TP_FTYPE] == FT_LP24 && p[10]->par[TP_FENV] == 74 &&
                  p[11]->par[TP_LTYPE] == LT_WAVE && p[11]->par[TP_LAMT] == 34 &&
                  p[12]->par[TP_LTYPE] == LT_WAVE && p[12]->par[TP_LDEST] == LD_SYNTH + LD_FREE &&
                  p[13]->par[TP_CTYPE] == CT_TAPE && p[13]->par[TP_FTYPE] == FT_LP12 &&
                  p[14]->par[TP_LTYPE] == LT_WAVE && p[14]->par[TP_LSPEED] == 4);
        }
    }
    {   /* VOX's softer and smaller voices: the bytes their listening rounds chose */
        static const struct { const char *name; int role; uint8_t mode, e[4], x[4]; } soft[7] = {
            {"far aah", RL_LEAD, VM_LEGATO, {65, 180, 96, 15}, {0, 35, 9, 4}},
            {"far choir", RL_PAD, VM_POLY, {65, 180, 96, 15}, {0, 35, 9, 4}},
            {"low voice", RL_LEAD, VM_LEGATO, {55, 29, 46, 31}, {0, 47, 58, 18}},
            {"closed hum", RL_LEAD, VM_LEGATO, {26, 117, 39, 17}, {0, 40, 98, 94}},
            {"murmur", RL_LEAD, VM_LEGATO, {44, 98, 37, 8}, {0, 16, 86, 58}},
            {"light voice", RL_LEAD, VM_LEGATO, {50, 112, 64, 11}, {0, 24, 0, 0}},
            {"low swell", RL_PAD, VM_POLY, {24, 128, 61, 8}, {0, 33, 61, 28}}};
        int ok = n == FACTORY_COUNT, moves = 0;
        for (k = 0; k < 7; k++) {
            const preset_t *p = named(soft[k].name);
            ok &= !strcmp(p->name, soft[k].name) && role_main(p->roles) == soft[k].role && p->par[TP_ENGINE] == EG_VOX &&
                  p->par[TP_VMODE] == soft[k].mode && !memcmp(p->par + TP_E1, soft[k].e, 4) && !memcmp(p->par + TP_X1, soft[k].x, 4) &&
                  p->par[TP_X1] == 0 && p->par[TP_SEND2] >= 49;
            moves += p->par[TP_LTYPE] != LT_OFF;
        }
        check("VOX's seven softer voices: their knobs, no breath, a reverb send", ok);
        check("the murmur's LFO alone moves one: a free sine on close, 33 and 85",
              moves == 1 && named("murmur")->par[TP_LTYPE] == LT_WAVE && named("murmur")->par[TP_LDEST] == LD_SYNTH + LD_FREE &&
              named("murmur")->par[TP_LX] == 7 && named("murmur")->par[TP_LX2] == 1 && named("murmur")->par[TP_LSPEED] == 33 &&
              named("murmur")->par[TP_LAMT] == 85);
    }
    {   /* tools/presets/strings.py and chord.py */
        static const struct { const char *name; int role, engine, x1, x2, oct; } added[] = {
            {"ensemble", RL_STRINGS, EG_PULSE, 0, 0, 2},                /* (X1, X2: osc 2 and 3, semitones + 25) */
            {"string box", RL_STRINGS, EG_PULSE, 25 + 12, 0, 2},        /* an octave */
            {"rave chord", RL_CHORD, EG_PULSE, 25 + 7, 25 + 15, 2},     /* fifth, minor tenth */
            {"organ chord", RL_CHORD, EG_PULSE, 25 + 7, 25 + 16, 2},    /* fifth, major tenth */
            {"deep chord", RL_CHORD, EG_PULSE, 25 + 3, 25 + 14, 2},     /* minor third, ninth */
            {"glow chord", RL_CHORD, EG_PULSE, 25 + 4, 25 + 11, 2},     /* major third, major seventh */
            {"low strings", RL_STRINGS, EG_H1, 0, 1, 1}};              /* (X1, X2: TIDE, SUN), an octave down */
        int ok = n == FACTORY_COUNT;
        for (k = 0; ok && k < (int)(sizeof added / sizeof added[0]); k++) {
            const preset_t *p = named(added[k].name);
            ok = !strcmp(p->name, added[k].name) && role_main(p->roles) == added[k].role && p->par[TP_ENGINE] == added[k].engine &&
                 p->par[TP_VMODE] == VM_POLY && p->par[TP_X1] == added[k].x1 && p->par[TP_X2] == added[k].x2 &&
                 p->par[TP_OCT] == added[k].oct;
        }
        check("the three strings and four chords, poly: each chord's two intervals, and low "
              "strings on TIDE's SUN an octave down", ok);
    }
    {   /* the second roles: these, and no other preset has one */
        static const struct { const char *name; int role, second; } two[] = {
            {"violin", RL_STRINGS, RL_LEAD}, {"cello", RL_STRINGS, RL_LEAD}, {"trumpet", RL_BRASS, RL_LEAD},
            {"wide pad", RL_PAD, RL_STRINGS}, {"ensemble", RL_STRINGS, RL_PAD}, {"pulse stab", RL_STAB, RL_CHORD},
            {"noise perc", RL_PLUCK, RL_DRUM}, {"aah pad", RL_PAD, RL_VOICE}, {"ooh choir", RL_PAD, RL_VOICE},
            {"monastery", RL_PAD, RL_VOICE}, {"seraph", RL_PAD, RL_VOICE}, {"far choir", RL_PAD, RL_VOICE}, {"low swell", RL_PAD, RL_VOICE},
            {"hum lead", RL_LEAD, RL_VOICE},
            {"alto", RL_LEAD, RL_VOICE}, {"far aah", RL_LEAD, RL_VOICE}, {"low voice", RL_LEAD, RL_VOICE},
            {"closed hum", RL_LEAD, RL_VOICE}, {"murmur", RL_LEAD, RL_VOICE}, {"light voice", RL_LEAD, RL_VOICE},
            {"sour pair", RL_LEAD, RL_STAB}, {"koi bowl", RL_PAD, RL_BELL},
            {"ink erhu", RL_LEAD, RL_STRINGS}, {"theremin", RL_PAD, RL_LEAD},
            {"orbit drift", RL_PAD, RL_STRINGS}};
        const int m = (int)(sizeof two / sizeof two[0]);
        int ok = 1, at = 0;
        for (k = 0; k < n; k++) {
            const preset_t *p = &PRESETS[k];
            if (role_2nd(p->roles) < 0)
                continue;
            ok &= at < m && !strcmp(p->name, two[at].name) && role_main(p->roles) == two[at].role &&
                  role_2nd(p->roles) == two[at].second && role_has(p->roles, two[at].role) && role_has(p->roles, two[at].second) &&
                  !role_has(p->roles, RL_LOOP);
            if (!ok)
                printf("    second role %d: %s\n", at, p->name);
            at++;
        }
        check("twenty-five presets have a second role, each its own", ok && at == m);
    }
    {   /* the scan envelope: the twelve recipes from the fork's 2026-10-29 round carry an x= (TP_X1, the scan env at
         * the note's start), and no frames preset before them does -- the part of the engine no shipped sound had used
         * (frames landing record §9) */
        int ok = 1, nscan = 0;
        static const char *const first17[] = {"frames", "vowel pad", "glass keys", "growl", "wobble", "octave pad",
                                              "spiral pad", "chip lead", "shimmer", "nasal lead", "digi pluck", "throat bass",
                                              "throat stab", "radio", "robot vox", "nasal brass", "sitar"};
        for (k = 0; k < n; k++) {
            int scan = PRESETS[k].par[TP_X1] != 0, old = 0;
            if (PRESETS[k].par[TP_ENGINE] != EG_FRAMES)
                continue;
            for (int j = 0; j < 17; j++)
                old |= !strcmp(PRESETS[k].name, first17[j]);
            ok &= scan == !old;
            nscan += scan;
        }
        check("the frames' twelve scan-envelope presets, and only those (not the first eleven or the "
              "2026-10-28 round's six)", ok && nscan == 12);
    }
    check("\"pulse ld\"'s par is its recipe's bytes (the panel, the neutral voice, the second page at 0)",
          matches(named("pulse ld")->par, PULSE_LD, (int)(sizeof PULSE_LD / sizeof PULSE_LD[0])));
    check("\"noise perc\"'s par is the ear round's bytes",
          matches(named("noise perc")->par, NOISE_PERC, (int)(sizeof NOISE_PERC / sizeof NOISE_PERC[0])));
    check("\"step lead\"'s par is its recipe's bytes, E1 3 (step) among them",
          matches(named("step lead")->par, STEP_LEAD, (int)(sizeof STEP_LEAD / sizeof STEP_LEAD[0])));
    /* (2026-11-21: one chip family, one engine: lofi's, not the pulse's too) */
    for (k = 0; k < n; k++)
        named_chip |= !strcmp(PRESETS[k].name, "chip");
    check("no preset named \"chip\": the pulse's retired for lofi's", !named_chip);
    puts(bad ? "FACTORY FAILED" : "factory: all presets");
    return bad;
}
