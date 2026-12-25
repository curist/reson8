/* SPDX-License-Identifier: MPL-2.0 */
/* The pluck splash's model (docs/superpowers/specs/2026-11-20-pluck-splash-design.md): ten strings under the name,
 * still, pulled, vibrating, then frozen on an angular ridge emblem picked by a seed (a new one every boot). Pure: no
 * platform calls, so the host test (tests/host/splash_test.c) runs it against the lab's model (tools/splash_lab.html).
 * Heights are px, up positive; t is ms from the splash's first main-loop frame. */
#pragma once
#include <stdint.h>

#define SP_N 10                    /* strings */
#define SP_W 132                   /* their length, px: columns 0 .. SP_W */
#define SP_X0 54                   /* the first column's x on the screen */
#define SP_Y0 91                   /* the first string's y (the name's ink ends at 74, then 16 px) */
#define SP_DY 10                   /* string to string */
#define SP_NAME_Y 50               /* the name's top (FONT_L) */
#define SP_NAME_INK 74             /* the name's last ink row: no string's resting pixel at or above it */
#define SP_T_STILL 300             /* the phases, ms */
#define SP_T_PULL 50
#define SP_T_RING 750
#define SP_T_HOLD 500             /* (500 ms of the emblem before the UI, and the name's colour drains through it) */
#define SP_T_END (SP_T_STILL + SP_T_PULL + SP_T_RING + SP_T_HOLD)

typedef struct {
    int16_t lo, hi;                /* the ink: rows [lo, hi) */
    int16_t clr0, clr1;            /* the occlusion, drawn first: rows [clr0, clr1) to the background */
} sp_span_t;

/* string i's heights d at t (each frame visits the strings in order, top to bottom: a string's emblem is kept clear
 * of the one above it, so it is worked out from that one's, carried in two rows; nothing per string is stored) */
typedef void (*sp_row_fn)(int i, const float d[SP_W + 1], void *ctx);

void sp_build(uint32_t seed);                                  /* this boot's emblem: its vertices */
void sp_frame(uint32_t t_ms, sp_row_fn row, void *ctx);        /* every string at t, in order */
void sp_column(int i, int x, const float d[SP_W + 1], sp_span_t *s);   /* column x of string i, from its heights d */

/* The name's gradient (docs/superpowers/specs/2026-11-24-name-gradient-design.md): the pluck flash, the owner's
 * numbers (2026-11-24; the lab's nameColor in tools/splash_lab.html). The name is one ink per pixel, so a gradient is a
 * colour per column: a glyph's coverage blends it as it blends the ink. Redrawn from the pull to the freeze, its ink
 * box only (app/app.c splash_name_frame), which is 109 x 21 px: 4,578 B a frame. */
#define SPN_W 109                  /* the ink box: px (the glyph box is 111 wide; the ink is its x 1..109) */
#define SPN_H 21                   /* its rows: 4..24 of FONT_L's 32 */
#define SPN_X 65                   /* its place on the screen: x 65..173, y 54..74 (the name, centred) */
#define SPN_Y 54
#define SPN_BOX 111                /* the lab's NAME.w: the ramp is spread over the whole glyph box */
#define SPN_TX (-1)                /* where the text is drawn into that box's canvas: the box's own origin */
#define SPN_TY (-4)
#define SPN_HUE0 24.0f             /* the wheel's start, degrees */
#define SPN_SPREAD 120.0f          /* across the name */
#define SPN_HOLD 150               /* ms: the name is the ink this long after the power-on draw (the white logo, as the
                                    * splash has always begun), and the hue is frozen with it */
#define SPN_FADE 150               /* ms: then the resting colour fades in, reaching it exactly as the strings are pulled
                                    * (SPN_HOLD + SPN_FADE == SP_T_STILL, which the host test pins) */
#define SPN_CYCLE 1400u            /* ms: one full hue turn, from the end of the hold */
#define SPN_DECAY 400.0f           /* ms: the flash's time constant, from the release */
#define SPN_REST 0.45f             /* the colour the arrival fades in to, while the strings are being pulled */
#define SPN_END 0.0f               /* the colour the decay lands on: 0 is the ink, so the arc closes on the white logo */
#define SPN_SAT 0.7f               /* the lab's saturation and lightness */
#define SPN_LIGHT 0.6f
#define SPN_INK_R 235              /* the ink the ramp starts from (app/app.c SP_INK) */
#define SPN_INK_G 235
#define SPN_INK_B 238

/* the name's colour at t: SPN_W triples of 8-bit rgb, and the amount of colour (0..256: 0 for the ink through the
 * hold, so nothing is redrawn and the power-on splash's white name stays; then SPN_REST as the fade lands, 256 at the
 * pluck's release, and back toward SPN_REST as it decays). `t` is the splash's clock, which starts at the main loop's
 * first frame. */
int spn_ramp(uint32_t t_ms, uint8_t *rgb);

/* one pixel of the box: the glyph's coverage as the canvas holds it (white over black: 5, 6, 5 bits) at column x, row y,
 * into the column's colour there (rgb: that column's triple), dithered and quantised back to 565 */
uint16_t spn_shade(uint16_t cov, const uint8_t *rgb, int x, int y);
