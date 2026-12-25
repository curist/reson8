/* SPDX-License-Identifier: MPL-2.0 */
/* The pluck splash's model (app/splash.c) against the lab's (tests/fixtures/splash_ref.h, tools/splash_ref.mjs) and the
 * owner's rules (docs/superpowers/specs/2026-11-20-pluck-splash-design.md 1): still before the pull, frozen on the
 * emblem at the end, straight segments, and the frozen strings never touching each other or the name.
 *   sh tests/host/splash_test.sh */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "splash.h"
#include "splash_ref.h"

static int fails;
static float rows[SP_N][SP_W + 1];                  /* the frame sp_frame gave, every string */
static void keep(int i, const float d[SP_W + 1], void *ctx)
{
    (void)ctx;
    memcpy(rows[i], d, sizeof rows[i]);
}
static void frame(uint32_t t) { sp_frame(t, keep, 0); }
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL " __VA_ARGS__); printf("\n"); } } while (0)

static void ref_match(void)
{
    for (int s = 0; s < SPR_NSEEDS; s++) {
        sp_build(SPR_SEED[s]);
        for (int k = 0; k <= SPR_NTIMES; k++) {
            frame(k ? SPR_TIME[k - 1] : 100000u);
            for (int i = 0; i < SP_N; i++) {
                float worst = 0, tol = k ? 0.05f : 0.01f;
                for (int x = 0; x <= SP_W; x++)
                    worst = fmaxf(worst, fabsf(rows[i][x] - SPR[s][i][k][x]));
                CHECK(worst <= tol, "ref_match seed %u string %d %s%u: off by %.4f px", SPR_SEED[s], i,
                      k ? "t " : "rest", k ? SPR_TIME[k - 1] : 0u, worst);
            }
        }
    }
}

static void flat_before(void)
{
    sp_build(18918);
    for (uint32_t t = 0; t < SP_T_STILL; t += 299) {
        frame(t);
        for (int i = 0; i < SP_N; i++)
            for (int x = 0; x <= SP_W; x++)
                CHECK(rows[i][x] == 0.0f, "flat_before string %d t %u x %d: %.3f", i, t, x, rows[i][x]);
    }
}

static void frozen_after(void)
{
    static float a[SP_N][SP_W + 1], b[SP_N][SP_W + 1];
    sp_build(43220);
    frame(SP_T_STILL + SP_T_PULL + SP_T_RING);
    memcpy(a, rows, sizeof a);
    frame(SP_T_END);
    memcpy(b, rows, sizeof b);
    frame(5000);
    CHECK(!memcmp(a, b, sizeof a) && !memcmp(a, rows, sizeof a), "frozen_after");
}

/* the frame as the device draws it (top to bottom, each column's occlusion then its ink) into an owner map */
static signed char own[240][240];
static void raster(uint32_t t, int *clr_top)
{
    sp_span_t s;
    memset(own, -1, sizeof own);
    *clr_top = 240;
    frame(t);
    for (int i = 0; i < SP_N; i++) {
        for (int x = 0; x <= SP_W; x++) {
            sp_column(i, x, rows[i], &s);
            for (int y = s.clr0; y < s.clr1; y++)
                if (y >= 0 && y < 240) {
                    own[y][SP_X0 + x] = -1;
                    if (y < *clr_top)
                        *clr_top = y;
                }
            for (int y = s.lo; y < s.hi; y++)
                if (y >= 0 && y < 240)
                    own[y][SP_X0 + x] = (signed char)i;
        }
    }
}

static void no_touch(void)
{
    static const int NB[4][2] = {{1, 0}, {0, 1}, {1, 1}, {1, -1}};
    int bad_seeds = 0, clr;
    for (uint32_t n = 0; n <= 10000u; n++) {
        uint32_t seed = n == 10000u ? 0xFFFFFFFFu : n;
        int touch = 0, high = 0;
        sp_build(seed);
        raster(SP_T_END, &clr);
        for (int y = 1; y < 239; y++)
            for (int x = 1; x < 239; x++) {
                int o = own[y][x];
                if (o < 0)
                    continue;
                if (y <= SP_NAME_INK)
                    high++;
                for (int k = 0; k < 4; k++) {
                    int q = own[y + NB[k][1]][x + NB[k][0]];
                    if (q >= 0 && q != o)
                        touch++;
                }
            }
        if (touch || high) {
            if (bad_seeds++ < 5)
                printf("  seed %u: %d touching, %d in the name's rows\n", seed, touch, high);
        }
    }
    CHECK(!bad_seeds, "no_touch: %d of 10001 seeds", bad_seeds);
}

static void straight(void)
{
    sp_build(7);
    for (int k = 0; k < 2; k++) {
        uint32_t t = k ? 600u : 330u;
        frame(t);
        for (int i = 0; i < SP_N; i++) {
            int kinks = 0;
            const float *d = rows[i];
            for (int x = 1; x < SP_W; x++)
                if (fabsf(d[x - 1] - 2 * d[x] + d[x + 1]) > 1e-3f)
                    kinks++;
            /* corners only: 2 per peak and valley (9 vertices) and the ends' 2, a few more where the clearance cut in */
            CHECK(kinks <= 40, "straight string %d t %u: %d kinked columns", i, t, kinks);
        }
    }
}

static void name_kept(void)                         /* the frames redraw rows SP_NAME_INK + 1 down only (app.c) */
{
    int high = 0, n;
    for (n = 0; n < 1000; n++) {
        sp_build((uint32_t)n * 2654435761u);
        for (uint32_t t = SP_T_STILL; t <= SP_T_END; t += 4) {
            int clr;
            raster(t, &clr);
            if (clr <= SP_NAME_INK)
                high++;
            for (int y = 0; y <= SP_NAME_INK; y++)
                for (int x = 0; x < 240; x++)
                    if (own[y][x] >= 0)
                        high++;
        }
    }
    CHECK(!high, "name_kept: %d pixels or occlusions in the name's rows", high);
}

static void name_ramp(void)                         /* the lab's nameColor (splash_ref.h) against spn_ramp */
{
    uint8_t rgb[SPN_W * 3];
    CHECK(SPN_W == SPR_NW, "name_ramp: SPN_W %d, the reference's %d", SPN_W, SPR_NW);
    for (int k = 0; k < SPR_NNAME; k++) {
        spn_ramp(SPR_NAME_T[k], rgb);                  /* (the amount is name_arrival's; here the colour is) */
        for (int x = 0; x < SPN_W; x++)
            for (int j = 0; j < 3; j++) {
                int d = (int)rgb[x * 3 + j] - SPR_NAME[k][x][j];
                CHECK(d <= 2 && d >= -2, "name_ramp t %u column %d channel %d: %d, the lab's %d", SPR_NAME_T[k], x, j,
                      rgb[x * 3 + j], SPR_NAME[k][x][j]);
            }
    }
}

/* the arrival: the ink through SPN_HOLD — so the power-on splash's white name is what stays on screen, the frames
 * drawing nothing — then the resting colour fades in, landing exactly as the strings are pulled; the pull swells it to
 * full and it decays back toward the resting colour */
static void name_arrival(void)
{
    static const int ink[3] = {SPN_INK_R, SPN_INK_G, SPN_INK_B};
    uint8_t rgb[SPN_W * 3];
    const int rest = (int)(SPN_REST * 256.0f + 0.5f);
    CHECK(SPN_HOLD + SPN_FADE == SP_T_STILL, "name_arrival: the fade lands at %d ms, the pull at %d", SPN_HOLD + SPN_FADE,
          SP_T_STILL);
    for (uint32_t t = 0; t <= SPN_HOLD; t += SPN_HOLD) {
        CHECK(spn_ramp(t, rgb) == 0, "name_arrival t %u: the amount is %d, not the ink", t, spn_ramp(t, rgb));
        for (int x = 0; x < SPN_W; x++)
            for (int j = 0; j < 3; j++)
                CHECK(rgb[x * 3 + j] == ink[j], "name_arrival t %u column %d: %d, not the ink %d", t, x,
                      rgb[x * 3 + j], ink[j]);
    }
    CHECK(spn_ramp(SP_T_STILL, rgb) == rest, "name_arrival: the fade lands at %d, not the resting %d",
          spn_ramp(SP_T_STILL, rgb), rest);
    CHECK(spn_ramp(SP_T_STILL + SP_T_PULL, rgb) == 256, "name_arrival: the release is not at full");
    /* the arc closes on the ink: at the UI it is nearly the white logo, and it is the ink a second on */
    CHECK(spn_ramp(SP_T_END, rgb) <= 26, "name_arrival: the arc ends at %d, not near the ink", spn_ramp(SP_T_END, rgb));
    CHECK(spn_ramp(SP_T_END + 2000, rgb) <= 2, "name_arrival: it never comes to rest on the ink (%d)",
          spn_ramp(SP_T_END + 2000, rgb));
}

/* the recolour pass itself (app/app.c splash_name_frame, app/splash.c spn_shade): a white canvas pixel at the glyph's
 * coverage becomes the column's colour there. The dither is dispersed (both codes of a colour appear, with change of
 * sign) and unbiased (the tile's mean is the colour's own); 5-6-5 out, with a zero left black. */
static void name_shade(void)
{
    static const uint8_t rgb[3] = {202, 102, 42};         /* 25.25, 25.5, 5.25 of the panel's codes: between two */
    int codes[16], n25 = 0, n26 = 0, flips = 0;
    CHECK(spn_shade(0x0000u, rgb, 1, 2) == 0, "name_shade: no coverage is not black");
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            const uint16_t p = spn_shade(0xFFFFu, rgb, x, y), r = (uint16_t)(p >> 11);
            const int g = (p >> 5) & 63, b = p & 31;
            CHECK(r == 25 || r == 26, "name_shade x %d y %d: red %d, not 25 or 26", x, y, r);
            CHECK(g == 25 || g == 26, "name_shade x %d y %d: green %d, not 25 or 26", x, y, g);
            CHECK(b == 5 || b == 6, "name_shade x %d y %d: blue %d, not 5 or 6", x, y, b);
            codes[(y << 2) | x] = (int)r;
            r == 26 ? n26++ : n25++;
        }
    for (int i = 1; i < 16; i++)
        if ((codes[i] > 25) != (codes[i - 1] > 25))
            flips++;
    CHECK(n25 && n26, "name_shade: the dither puts nothing between the codes (%d, %d)", n25, n26);
    CHECK(flips >= 4, "name_shade: the dither is not dispersed (%d changes in the tile)", flips);
    CHECK(n26 <= 6, "name_shade: the dither brightens (%d of 16 at the upper code, 25.25 expected)", n26);
    /* the lab's blend, not a normalised 5-bit code: full white at 8 of 15 is 136 in 8 bits (code 17), not 132/16, and
     * the faintest fringe (1 of 15) is 17 (code 2), not 16 */
    {
        static const uint8_t white[3] = {255, 255, 255};
        CHECK((spn_shade((uint16_t)(16u << 11), white, 0, 0) >> 11) == 17, "name_shade: 8 of 15 at full colour is not 17");
        CHECK((spn_shade((uint16_t)(2u << 11), white, 0, 0) >> 11) == 2, "name_shade: 1 of 15 at full colour is not 2");
    }
    /* half coverage (the glyph's 8 of 15): the colour at half, within a code of it */
    {
        const uint16_t cov = (uint16_t)(16u << 11 | 33u << 5 | 16u), p = spn_shade(cov, rgb, 0, 0);
        CHECK((p >> 11) == 13, "name_shade: half coverage red %d, not 13", p >> 11);
        CHECK((p & 31) == 2 || (p & 31) == 3, "name_shade: half coverage blue %d, not 2 or 3", p & 31);
    }
}

int main(void)
{
    ref_match();
    flat_before();
    frozen_after();
    no_touch();
    straight();
    name_kept();
    name_ramp();
    name_arrival();
    name_shade();
    printf(fails ? "splash: %d failed\n" : "splash: ok\n", fails);
    return fails != 0;
}
