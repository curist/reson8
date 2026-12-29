/* SPDX-License-Identifier: MPL-2.0 */
/* The engine set as one definition (docs/superpowers/plans/2026-11-15-engine-subtraction.md, Task A): the numbers are
 * pinned, the set drives what is offered and what the firmware accepts, the picker walks the numbers, and nothing
 * outside that set is ever played as an engine. Written for the host: `sh tests/host/lineup_test.sh`.
 *
 * The set's assertions hold today and after every subtraction task; the fallback ones are the behaviour this test
 * changes (a number the firmware does not offer must fall back to the hybrid, never to knit). */
/* hybrid-region: none -- the engine numbering and parameter lists, nothing rendered (tools/lint_hybrid_region.py) */
/* region-base: none -- nothing rendered: the engine numbering and parameter lists only (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <string.h>
#include "synth.h"
#include "pulse.h"                            /* PULSE_IV_NAME: the pulse's intervals */
#include "lofi.h"                             /* CF_STEP, CW_WRAM: lofi's chip and its waves (lofi's E1, E2) */
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "instr_sets.h"                        /* HYB_SET_N: the hybrid's sets, the builtin first (the same table
                                                * synth.c includes; its statics are not visible from here) */

static int fails;

static void ck(int ok, const char *what)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        fails++;
}

/* the engines this firmware offers, written out here rather than built from the header: a list built from eg_valid
 * could not disagree with it */
static const uint8_t OFFERED[] = {EG_MIDI, EG_DRUMLINE, EG_HYBRID, EG_PM, EG_PULSE, EG_LOFI, EG_VOX, EG_FRAMES, EG_H1};
#define NOFFERED ((int)(sizeof OFFERED / sizeof OFFERED[0]))

static int offered(int e)
{
    int i;
    for (i = 0; i < NOFFERED; i++)
        if (OFFERED[i] == e)
            return 1;
    return 0;
}

/* a set's E1 by its name (a reordered table must not make the page's tests pass by accident) */
static int set_index(const char *name)
{
    int i;
    for (i = 0; i < (int)HYB_SETS; i++)
        if (!strcmp(HYB_SET_N[i], name))
            return i;
    return -1;
}

int main(void)
{
    uint8_t par[NTP];
    int e;

    /* the numbers are saved in projects and presets: a new engine takes the next, a removed one leaves a
     * hole, and a number that moves needs a converter (synth.h eg_from_v2) */
    ck(EG_MIDI == 0 && EG_DRUMLINE == 1 && EG_HYBRID == 2 && EG_PM == 3 && EG_PULSE == 4 && EG_LOFI == 5 &&
           EG_VOX == 6 && EG_FRAMES == 7 && EG_H1 == 8 && NENGINE == 9,
       "the engines' own numbers: midi 0, kit 1, hybrid 2, pm 3, pulse 4, lofi 5, vox 6, frames 7, h1 8");
    {
        int same = 1;
        for (e = 0; e < 256; e++)
            same = same && eg_from_v2((uint8_t)e) == (e == 6 ? EG_FRAMES : e == 7 ? EG_H1 : e == 8 ? EG_VOX : e);
        ck(same, "eg_from_v2: 6 is frames, 7 h1, 8 vox, every other byte as it was");
    }

    ck(EG_OFFERED == 0x1FF, "the offered set is numbers 0..8, a bit each and none beyond");

    /* VOX (engine 6, the engine plan's Task 4): its name, its knobs and its Sub page */
    {
        const tp_info_t *e1 = tp_info(TP_E1, EG_VOX), *e2 = tp_info(TP_E2, EG_VOX), *e3 = tp_info(TP_E3, EG_VOX);
        const tp_info_t *e4 = tp_info(TP_E4, EG_VOX), *x1 = tp_info(TP_X1, EG_VOX), *x2 = tp_info(TP_X2, EG_VOX);
        ck(!strcmp(EG_NAME[EG_VOX], "vox"), "EG_NAME[EG_VOX] is vox");
        ck(!strcmp(EG_KNOB[EG_VOX][0], "vowel") && !strcmp(EG_KNOB[EG_VOX][1], "body") &&
               !strcmp(EG_KNOB[EG_VOX][2], "effort") && !strcmp(EG_KNOB[EG_VOX][3], "vibrato"),
           "EG_KNOB[EG_VOX] is vowel body effort vibrato");
        ck(e1->hi == 127 && e1->def == 64 && e2->hi == 200 && e2->def == 64 && e3->hi == 127 && e3->def == 64 &&
               e4->hi == 127 && e4->def == 64 && e1->kind == PK_NN && e4->kind == PK_NN,
           "VOX's E1..E4 are 0..127 (body 0..200), default 64");
        ck(!strcmp(x1->name, "air") && x1->lo == 0 && x1->hi == 127 && x1->def == 0 &&
               !strcmp(x2->name, "human") && x2->lo == 0 && x2->hi == 127 && x2->def == 64 &&
               !strcmp(tp_info(TP_X3, EG_VOX)->name, "soft") && tp_info(TP_X3, EG_VOX)->hi == 127 &&
               tp_info(TP_X3, EG_VOX)->def == 0 && !strcmp(tp_info(TP_X4, EG_VOX)->name, "close") &&
               tp_info(TP_X4, EG_VOX)->hi == 127 && tp_info(TP_X4, EG_VOX)->def == 0,
           "the VOX X page: X1 air 0..127 at 0, X2 human 0..127 at 64, X3 soft and X4 close 0..127 at 0");
        ck(eg_valid(EG_VOX) && eg_synth(EG_VOX) && eg_meng(EG_VOX), "VOX is valid, a voice engine, a new engine");
    }

    /* the pulse (the pad's spec §4.1, Tasks 2-4): width, detune, voices (a list of seven), spread; its X page */
    ck(!strcmp(EG_NAME[EG_PULSE], "pulse"), "EG_NAME[EG_PULSE] is pulse");
    ck(!strcmp(EG_KNOB[EG_PULSE][0], "width") && !strcmp(EG_KNOB[EG_PULSE][1], "detune") &&
           !strcmp(EG_KNOB[EG_PULSE][2], "voices") && !strcmp(EG_KNOB[EG_PULSE][3], "spread"),
       "EG_KNOB[EG_PULSE] is width detune voices spread");
    ck(!strcmp(tp_info(TP_X1, EG_PULSE)->name, NM(osc_2)) && !strcmp(tp_info(TP_X2, EG_PULSE)->name, NM(osc_3)) &&
           !strcmp(tp_info(TP_X3, EG_PULSE)->name, "ring") && !strcmp(tp_info(TP_X4, EG_PULSE)->name, "saw"),
       "the pulse's X page: osc 2, osc 3, ring, saw");
    ck(tp_info(TP_X1, EG_PULSE)->hi == 49 && tp_info(TP_X2, EG_PULSE)->hi == 50 && tp_info(TP_X3, EG_PULSE)->hi == 127 &&
           tp_info(TP_X4, EG_PULSE)->hi == 127 && tp_info(TP_X1, EG_PULSE)->def == 0 && tp_info(TP_X4, EG_PULSE)->def == 0,
       "the pulse's X ranges: 0..49, 0..50, 0..127, 0..127; off by default");
    ck(!strcmp(PULSE_IV_NAME[0], "off") && !strcmp(PULSE_IV_NAME[1], "-24") && !strcmp(PULSE_IV_NAME[25], "0") &&
           !strcmp(PULSE_IV_NAME[49], "+24") && !strcmp(PULSE_IV_NAME[50], "noise"),
       "the intervals: off, -24 .. 0 (byte 25) .. +24, noise");
    ck(tp_info(TP_E2, EG_PULSE)->hi == 127 && tp_info(TP_E2, EG_PULSE)->def == 0, "the pulse's detune: 0..127, 0 by default");
    ck(tp_info(TP_E3, EG_PULSE)->hi == 6 && tp_info(TP_E3, EG_PULSE)->kind == PK_NAMES && tp_info(TP_E3, EG_PULSE)->def == 0 &&
           !strcmp(tp_info(TP_E3, EG_PULSE)->names[0], "1") && !strcmp(tp_info(TP_E3, EG_PULSE)->names[6], "7"),
       "the pulse's voices: a list 1..7, the byte its index, 1 by default");
    ck(tp_info(TP_E4, EG_PULSE)->hi == 127 && tp_info(TP_E4, EG_PULSE)->def == 0, "the pulse's spread: 0..127, 0 by default");
    ck(eg_valid(EG_PULSE) && eg_synth(EG_PULSE) && eg_meng(EG_PULSE), "the pulse is valid, a voice engine, a new engine");

    /* PM (2026-11-17, the landing): its name, its knobs, E2 a list of eight ratios, its own X page */
    {
        const tp_info_t *e2 = tp_info(TP_E2, EG_PM);
        ck(!strcmp(EG_NAME[EG_PM], "pm"), "EG_NAME[EG_PM] is pm");
        ck(!strcmp(EG_KNOB[EG_PM][0], "bright") && !strcmp(EG_KNOB[EG_PM][1], "ratio") &&
               !strcmp(EG_KNOB[EG_PM][2], "edge") && !strcmp(EG_KNOB[EG_PM][3], NM(fm_decay)),
           "EG_KNOB[EG_PM] is bright ratio edge fall");
        ck(e2->kind == PK_NAMES && e2->lo == 0 && e2->hi == 7 && e2->names && !strcmp(e2->names[0], "0.5") &&
               !strcmp(e2->names[4], "3.5") && !strcmp(e2->names[7], "7"),
           "tp_info(TP_E2, EG_PM) is a list of eight ratios, 0.5 .. 7");
        ck(!strcmp(tp_info(TP_X1, EG_PM)->name, NM(fm_hold)), "tp_info(TP_X1, EG_PM) is fm hold");
        ck(!strcmp(tp_info(TP_X2, EG_PM)->name, "keyscale"), "tp_info(TP_X2, EG_PM) is keyscale");
        ck(eg_valid(EG_PM) && eg_synth(EG_PM) && eg_meng(EG_PM), "PM is valid, a voice engine, a new engine");
    }

    /* lofi (2026-11-21, the landing): engine 5, their chip's panel as eight knobs — E1 the chip (the depths' three and
     * their STEP; its `1bit` went the same day), E2 the wave, E3 the duty, E4 the tone; X1 the
     * crush, X2 the wave RAM's table, X3 STEP's divider */
    {
        const tp_info_t *e1 = tp_info(TP_E1, EG_LOFI), *e2 = tp_info(TP_E2, EG_LOFI), *e3 = tp_info(TP_E3, EG_LOFI);
        const tp_info_t *x1 = tp_info(TP_X1, EG_LOFI), *x2 = tp_info(TP_X2, EG_LOFI), *x3 = tp_info(TP_X3, EG_LOFI);
        ck(NENGINE == 9 && EG_LOFI == 5, "NENGINE is 9 and lofi is engine 5");
        ck(!strcmp(EG_NAME[EG_LOFI], "lofi"), "EG_NAME[EG_LOFI] is lofi");
        ck(!strcmp(EG_KNOB[EG_LOFI][0], "chip") && !strcmp(EG_KNOB[EG_LOFI][1], "wave") &&
               !strcmp(EG_KNOB[EG_LOFI][2], "duty") && !strcmp(EG_KNOB[EG_LOFI][3], "tone"),
           "EG_KNOB[EG_LOFI] is chip wave duty tone");
        ck(e1->kind == PK_NAMES && e1->hi == CF_STEP && CF_STEP == 3 && !strcmp(e1->names[0], "4bit") &&
               !strcmp(e1->names[1], "4b/2") && !strcmp(e1->names[2], "8bit") && !strcmp(e1->names[3], "step"),
           "tp_info(TP_E1, EG_LOFI) is a list of four chips: 4bit 4b/2 8bit step");
        ck(e2->kind == PK_NAMES && e2->hi == CW_WRAM && !strcmp(e2->names[0], "pulse") &&
               !strcmp(e2->names[1], "tri") && !strcmp(e2->names[2], "saw") && !strcmp(e2->names[3], "noise") &&
               !strcmp(e2->names[4], "wram"),
           "tp_info(TP_E2, EG_LOFI) is a list of five waves: pulse tri saw noise wram");
        ck(e3->kind == PK_NAMES && e3->hi == 3 && !strcmp(e3->names[0], "12.5%") && !strcmp(e3->names[1], "25%") &&
               !strcmp(e3->names[2], "37.5%") && !strcmp(e3->names[3], "50%"),
           "tp_info(TP_E3, EG_LOFI) is the depths' four duties: 12.5% 25% 37.5% 50%");
        ck(e1->def == 0 && e2->def == 0 && e3->def == 1 && tp_info(TP_E4, EG_LOFI)->def == 127 &&
               !strcmp(x1->name, "crush") && x1->kind == PK_NN && x1->hi == 127 && x1->def == 0,
           "lofi's knobs: chip 4bit, wave pulse, duty 25 %, tone open; X1 crush 0..127 at 0");
        ck(x2->kind == PK_NAMES && x2->hi == 15 && !strcmp(x2->names[0], "sq50") && !strcmp(x2->names[3], "sine") &&
               !strcmp(x2->names[11], "voxa") && !strcmp(x2->names[15], "stair"),
           "tp_info(TP_X2, EG_LOFI) is the wave RAM's 16 tables: sq50 .. voxa .. stair, at 0");
        ck(x2->def == 0, "lofi's X2 is the first table by default");
        ck(x3->kind == PK_NAMES && x3->hi == 31 && !strcmp(x3->names[0], "const") && !strcmp(x3->names[1], "d0") &&
               !strcmp(x3->names[8], "d7") && !strcmp(x3->names[16], "d15") && !strcmp(x3->names[17], "l1") &&
               !strcmp(x3->names[31], "l15"),
           "tp_info(TP_X3, EG_LOFI) is STEP's 32 entries: const, d0..d15, l1..l15");
        ck(x3->def == 0, "lofi's X3 is const by default (no staircase)");
        ck(!strcmp(tp_info(TP_X4, EG_LOFI)->name, "-"), "tp_info(TP_X4, EG_LOFI) is - (unused)");
        ck(eg_valid(EG_LOFI) && eg_synth(EG_LOFI) && eg_meng(EG_LOFI), "lofi is valid, a voice engine, a new engine");
    }

    /* its plain sound: the four bytes, the X page at 0, and the octave as played */
    {
        static const uint8_t DEF[4] = {0, 0, 1, 127};
        uint8_t q[NTP];
        int k, ok = 1;
        sound_default(q, EG_LOFI);
        for (k = 0; k < 4; k++)
            ok &= q[TP_E1 + k] == DEF[k];
        ck(ok && q[TP_ENGINE] == EG_LOFI, "sound_default(lofi) is chip 4bit, wave pulse, duty 25 %, tone 127");
        ck(q[TP_X1] == 0 && q[TP_X2] == 0 && q[TP_X3] == 0 && q[TP_X4] == 0, "sound_default(lofi): the X page at 0");
        ck(q[TP_OCT] == 2, "sound_default(lofi): the octave as played (2)");
    }

    /* E3's four names follow E1 (their STEP's duties are not the depths'): a track-less ask keeps the depths', and a
     * byte past E1's list names STEP's, as the engine clamps it to STEP and plays STEP's */
    {
        const tp_info_t *i;
        sound_default(par, EG_LOFI);
        i = tp_info_par(TP_E3, par);
        ck(i->hi == 3 && !strcmp(i->names[2], "37.5%"), "tp_info_par(TP_E3, lofi with E1 4bit): the depths' 37.5 %");
        par[TP_E1] = CF_STEP;
        i = tp_info_par(TP_E3, par);
        ck(i->hi == 3 && !strcmp(i->names[0], "12.5%") && !strcmp(i->names[2], "50%") &&
               !strcmp(i->names[3], "75%"),
           "tp_info_par(TP_E3, lofi with E1 step): their 12.5% 25% 50% 75%");
        par[TP_E1] = 90;
        i = tp_info_par(TP_E3, par);
        ck(i->hi == 3 && !strcmp(i->names[0], "12.5%") && !strcmp(i->names[1], "25%") &&
               !strcmp(i->names[2], "50%") && !strcmp(i->names[3], "75%"),
           "tp_info_par(TP_E3, lofi with E1 90 past the list): STEP's names, the mode it plays");
        ck(!strcmp(tp_info(TP_E3, EG_LOFI)->names[2], "37.5%"),
           "tp_info(TP_E3, lofi) with no track: the depths' names still");
    }

    /* three of lofi's knobs act under one stored mode alone: E3's duty is read by the pulse's wave
     * branch, X2's table by the wave RAM, X3's step by the staircase only STEP runs. Under any other mode the panel
     * reads "-" a position and the knob still turns and still stores its byte: the range, the default and the name are
     * the knob's own in both states, so a preset's stored byte is inside the range the panel checks it against
     * (project.c settings_valid: past hi is the default, never a dash). The mode is clamped as the engine clamps it
     * (lofi_clamp), so a loose byte names the mode it plays. `tp_info` (no track) keeps the plain lists */
    {
        static const char *const DUTY4[4] = {"12.5%", "25%", "37.5%", "50%"};
        const tp_info_t *i;
        char what[112];
        int w, k, ok;
        sound_default(par, EG_LOFI);
        for (w = 0; w <= CW_WRAM; w++) {         /* E3: the pulse's four duties, "-" under every other wave */
            par[TP_E2] = (uint8_t)w;
            i = tp_info_par(TP_E3, par);
            ok = !strcmp(i->name, "duty") && i->lo == 0 && i->hi == 3 && i->def == 1 && i->kind == PK_NAMES;
            for (k = 0; k < 4; k++)
                ok &= !strcmp(i->names[k], w == CW_PLS ? DUTY4[k] : "-");
            snprintf(what, sizeof what, "tp_info_par(TP_E3, lofi wave %d) is %s", w,
                     w == CW_PLS ? "the depths' four duties" : "'-' four times (the duty is the pulse's)");
            ck(ok, what);
        }
        par[TP_E2] = CW_PLS;                     /* (E1's own two sets, with the wave they need under them) */
        par[TP_E1] = CF_STEP;
        i = tp_info_par(TP_E3, par);
        ck(i->hi == 3 && !strcmp(i->names[3], "75%"), "tp_info_par(TP_E3, lofi wave pulse at E1 step) is 75 % at 3");
        par[TP_E1] = CF_4BIT;
        i = tp_info_par(TP_E3, par);
        ck(i->hi == 3 && !strcmp(i->names[2], "37.5%"), "tp_info_par(TP_E3, lofi wave pulse at E1 4bit) is 37.5 % at 2");
        par[TP_E1] = CF_STEP;                    /* (the chip only renames the duty: the wave decides whether it is
                                                  * read, so the dashes win over STEP's four under another wave) */
        par[TP_E2] = CW_SAW;
        i = tp_info_par(TP_E3, par);
        ck(i->hi == 3 && !strcmp(i->names[0], "-") && !strcmp(i->names[1], "-") && !strcmp(i->names[2], "-") &&
               !strcmp(i->names[3], "-"),
           "tp_info_par(TP_E3, lofi E1 step under wave saw) is '-' four times, not STEP's duties");
        par[TP_E1] = CF_4BIT;
        for (w = 0; w <= CW_WRAM; w++) {         /* X2: the wave RAM's 16 tables, "-" under every other wave */
            par[TP_E2] = (uint8_t)w;
            i = tp_info_par(TP_X2, par);
            ok = !strcmp(i->name, "table") && i->lo == 0 && i->hi == 15 && i->def == 0 && i->kind == PK_NAMES;
            if (w == CW_WRAM) {
                ok &= !strcmp(i->names[0], "sq50") && !strcmp(i->names[3], "sine") && !strcmp(i->names[11], "voxa") &&
                      !strcmp(i->names[15], "stair");
            } else {
                for (k = 0; k <= 15; k++)
                    ok &= !strcmp(i->names[k], "-");
            }
            snprintf(what, sizeof what, "tp_info_par(TP_X2, lofi wave %d) is %s", w,
                     w == CW_WRAM ? "the wave RAM's 16 tables" : "'-' sixteen times (the table is the RAM's)");
            ck(ok, what);
        }
        par[TP_E2] = CW_PLS;
        for (w = 0; w <= CF_STEP; w++) {         /* X3: STEP's 32 entries, "-" under every other chip */
            par[TP_E1] = (uint8_t)w;
            i = tp_info_par(TP_X3, par);
            ok = !strcmp(i->name, "step") && i->lo == 0 && i->hi == 31 && i->def == 0 && i->kind == PK_NAMES;
            if (w == CF_STEP) {
                ok &= !strcmp(i->names[0], "const") && !strcmp(i->names[1], "d0") && !strcmp(i->names[8], "d7") &&
                      !strcmp(i->names[16], "d15") && !strcmp(i->names[17], "l1") &&
                      !strcmp(i->names[31], "l15");
            } else {
                for (k = 0; k <= 31; k++)
                    ok &= !strcmp(i->names[k], "-");
            }
            snprintf(what, sizeof what, "tp_info_par(TP_X3, lofi chip %d) is %s", w,
                     w == CF_STEP ? "STEP's 32 entries" : "'-' thirty-two times (the step is STEP's)");
            ck(ok, what);
        }
        par[TP_E1] = 90;                         /* (a loose chip byte: the engine clamps it to STEP, and so does
                                                  * the name - STEP's entries, not the dashes) */
        i = tp_info_par(TP_X3, par);
        ck(i->hi == 31 && !strcmp(i->names[0], "const") && !strcmp(i->names[31], "l15"),
           "tp_info_par(TP_X3, lofi chip 90 past the list) is STEP's entries (the mode it plays)");
        par[TP_E1] = CF_4BIT;                    /* (a loose wave byte, clamped to `wram`: the table is the RAM's and
                                                  * named, the duty is not the pulse's and dashes) */
        par[TP_E2] = 90;
        i = tp_info_par(TP_X2, par);
        ok = i->hi == 15 && !strcmp(i->names[0], "sq50") && !strcmp(i->names[11], "voxa");
        ck(ok && !strcmp(tp_info_par(TP_E3, par)->names[1], "-"),
           "tp_info_par(X2 and E3, lofi wave 90 past the list) is wram's tables and '-' for the duty");

        /* a stored byte is kept, not clamped away: 3 steps, the 16th table and `l15` are all inside their knob's own
         * lo..hi while the knob is inert */
        par[TP_E1] = CF_4BIT;
        par[TP_E2] = CW_TRI;
        par[TP_E3] = 3;
        par[TP_X2] = 15;
        par[TP_X3] = 31;
        ok = 1;
        for (k = 0; k < 3; k++) {
            int p3 = k == 0 ? TP_E3 : k == 1 ? TP_X2 : TP_X3;
            i = tp_info_par(p3, par);
            ok &= !strcmp(i->names[par[p3] - i->lo], "-") && par[p3] >= i->lo && par[p3] <= i->hi;
        }
        ck(ok, "an inert knob reads '-' and its stored byte is still inside the range the panel checks");

        ck(tp_info(TP_X2, EG_LOFI)->hi == 15 && !strcmp(tp_info(TP_X2, EG_LOFI)->names[0], "sq50") &&
               tp_info(TP_X3, EG_LOFI)->hi == 31 && !strcmp(tp_info(TP_X3, EG_LOFI)->names[0], "const"),
           "tp_info (no track) keeps the plain lists: X2's tables, X3's steps");
    }

    /* a number past the offered set is no engine: never offered, and a track that asks for it plays the hybrid (the
     * fallback every unknown number takes); 200 stays unknown when the next engines take 3 and 4. NENGINE and -1 are
     * what the API itself may be handed (one past the last engine, and a byte read as signed): both the hybrid's own
     * bytes, not merely its name (the roster's holes are eg_valid's business, not this fallback's) */
    {
        uint8_t hp[NTP], hy[NTP], lo[NTP], nb[NTP];
        sound_default(hp, 200);
        sound_default(hy, EG_HYBRID);
        sound_default(lo, -1);
        sound_default(nb, NENGINE);
        ck(!eg_valid(NENGINE) && !eg_valid(200) && !eg_valid(-1),
           "eg_valid(NENGINE), eg_valid(200) and eg_valid(-1) are false");
        ck(!eg_synth(NENGINE) && !eg_synth(200) && !eg_synth(-1),
           "eg_synth(NENGINE), eg_synth(200) and eg_synth(-1) are false");
        ck(hp[TP_ENGINE] == EG_HYBRID, "sound_default(200) falls back to the hybrid");
        ck(tp_info(TP_E1, 200) == tp_info(TP_E1, EG_HYBRID), "tp_info(200) shows the hybrid's first knob");
        ck(!memcmp(nb, hy, NTP_SOUND), "sound_default(NENGINE) is the hybrid's own bytes");
        ck(!memcmp(lo, hy, NTP_SOUND), "sound_default(-1) is the hybrid's own bytes");
    }

    /* one fact: eg_valid, the mask and the written-out set are the same engines, outside the range included */
    for (e = -2; e < NENGINE + 2; e++) {
        char what[96];
        snprintf(what, sizeof what, "eg_valid(%d) is %s", e, offered(e) ? "true" : "false");
        ck(eg_valid(e) == offered(e), what);
    }

    /* a voice engine: everything offered but the kit and MIDI */
    for (e = 0; e < NENGINE; e++) {
        char what[96];
        snprintf(what, sizeof what, "eg_synth(%d) is %s", e,
                 offered(e) && e != EG_DRUMLINE && e != EG_MIDI ? "true" : "false");
        ck(eg_synth(e) == (offered(e) && e != EG_DRUMLINE && e != EG_MIDI), what);
    }

    /* every voice engine is a new engine (drawn by its waveform, its state in the voice's block): synth.c's eng_run
     * calls meng_run with no test, on this */
    {
        int same = 1;
        for (e = -2; e < 300; e++)
            same = same && eg_synth(e) == eg_meng(e);
        ck(same, "eg_synth and eg_meng are the same set");
    }

    /* every offered engine has its table rows; every hole is named "-" (the tables keep NENGINE rows) */
    for (e = 0; e < NENGINE; e++) {
        char what[96];
        snprintf(what, sizeof what, "EG_NAME[%d] is %s", e, offered(e) ? "named" : "the hole");
        ck(offered(e) ? EG_NAME[e][0] != '-' : EG_NAME[e][0] == '-', what);
    }

    /* a number the firmware does not offer: its sound is the hybrid's, never knit's */
    sound_default(par, EG_HYBRID);
    ck(par[TP_ENGINE] == EG_HYBRID, "sound_default(hybrid) is the hybrid");

    sound_default(par, NENGINE);
    ck(par[TP_ENGINE] == EG_HYBRID, "sound_default(NENGINE) falls back to the hybrid");

    sound_default(par, -1);
    ck(par[TP_ENGINE] == EG_HYBRID, "sound_default(-1) falls back to the hybrid");

    /* and its knobs are the hybrid's, not knit's */
    ck(!strcmp(tp_info(TP_E1, NENGINE)->name, tp_info(TP_E1, EG_HYBRID)->name),
       "tp_info(NENGINE) shows the hybrid's knob");

    /* a held set's X1 is named for what it does there (the vibrato's rate, hybrid.c hyb_motion): the page takes the
     * set's family from HYB_SET_FAM, generated beside HYB_SET_N */
    {
        const tp_info_t *i;
        int piano = set_index("piano"), violin = set_index("violin"), flute = set_index("flute"),
            trumpet = set_index("trumpet");
        ck(piano >= 0 && violin >= 0 && flute >= 0 && trumpet >= 0 && violin < (int)HYB_SETS,
           "instr_sets.h names piano, violin, flute and trumpet (the tests find them by name)");
        sound_default(par, EG_HYBRID);
        par[TP_E1] = (uint8_t)piano;
        i = tp_info_par(TP_X1, par);
        ck(!strcmp(i->name, "stretch") && i->lo == 0 && i->hi == 127 && i->def == 64,
           "tp_info_par(TP_X1) on hybrid E1 piano is stretch");
        par[TP_E1] = (uint8_t)violin;
        i = tp_info_par(TP_X1, par);
        ck(!strcmp(i->name, "rate") && i->lo == 0 && i->hi == 127 && i->def == 64,
           "tp_info_par(TP_X1) on hybrid E1 violin is rate, 0..127, default 64");
        par[TP_E1] = (uint8_t)flute;
        i = tp_info_par(TP_X1, par);
        ck(!strcmp(i->name, "rate"), "tp_info_par(TP_X1) on hybrid E1 flute is rate");
        par[TP_E1] = (uint8_t)trumpet;
        i = tp_info_par(TP_X1, par);
        ck(!strcmp(i->name, "rate"), "tp_info_par(TP_X1) on hybrid E1 trumpet is rate");
        par[TP_E1] = (uint8_t)HYB_SETS;          /* (a project saved with a set this build lacks) */
        i = tp_info_par(TP_X1, par);
        ck(!strcmp(i->name, "stretch"), "tp_info_par(TP_X1) on hybrid E1 HYB_SETS (past the table) is stretch");
        par[TP_E1] = (uint8_t)violin;
        i = tp_info_par(TP_X2, par);
        ck(!strcmp(i->name, "motion"), "tp_info_par(TP_X2) on hybrid E1 violin is still motion");
        sound_default(par, EG_PULSE);            /* (another engine's E1 byte is no set at all) */
        par[TP_E1] = (uint8_t)violin;
        i = tp_info_par(TP_X1, par);
        ck(!strcmp(i->name, NM(osc_2)), "tp_info_par(TP_X1) on pulse with E1 5 is osc 2");
    }

    printf("%s\n", fails ? "lineup: FAILED" : "lineup: one engine set");
    return fails ? 1 : 0;
}
