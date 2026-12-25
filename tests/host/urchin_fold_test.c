/* SPDX-License-Identifier: MPL-2.0 */
/* URCHIN's bounded sine fold (app/dsp/h1/urchin.c qsin_fold) against h1's fold, on the domain the port claims for it:
 * for every binary32 p in [-0.5, 1.5), qsin_fold(p) must be qsin_x(p - floor(p + 0.5)) bit for bit, and the floor must
 * be 0 or 1 there (which is what makes the bounded fold "p or p - 1" at all). h1's fold is written here as the call to
 * tsin() it replaces, so the comparison is against qsin.h's own code, not a restatement of it.
 *
 * The domain is swept in three pieces: every binary32 value of [0.25, 1.0) (the whole doubling band the 0.5 threshold
 * sits in -- exhaustive, so no rounding of p + 0.5f near 1.0f goes unseen), the named points at the domain's ends and
 * around the threshold including its neighbours and 0.5f itself, and a coarse walk of [-0.5, 1.5) outside that band
 * (every 4,096th value), which is all the rest of the domain can need once the threshold's own band is exhaustive. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "../../app/dsp/h1/urchin.c"

static int bad;
static uint32_t bits(f32 x)
{
    uint32_t u;
    memcpy(&u, &x, sizeof u);
    return u;
}

/* h1's own fold, as tsin does it */
static f32 h1_fold(f32 p) { return tsin(p); }

/* one comparison; the floor's value is part of the claim */
static void one(f32 p)
{
    f32 fl = floorf(p + 0.5f), want = qsin_x(p - fl), got = qsin_fold(p);
    if (fl != 0.0f && fl != 1.0f) {
        printf("urchin_fold: p %.9g: floor %.9g is not 0 or 1 -- the bound does not hold\n", (double)p, (double)fl);
        bad++;
    }
    if (bits(got) != bits(want)) {
        printf("urchin_fold: p %.9g (0x%08lx): got 0x%08lx, want 0x%08lx (floor %.1f)\n", (double)p,
               (unsigned long)bits(p), (unsigned long)bits(got), (unsigned long)bits(want), (double)fl);
        bad++;
    }
    if (bits(got) != bits(h1_fold(p))) {
        printf("urchin_fold: p %.9g: not tsin's\n", (double)p);
        bad++;
    }
}

int main(void)
{
    printf("urchin_fold: exhaustive over [0.25, 1.0)\n");
    {
        long n = 0;
        uint32_t u;
        /* every binary32 in [0.25, 1.0): 0x3E800000 .. 0x3F7FFFFF */
        for (u = 0x3E800000u; u < 0x3F800000u; u++) {
            f32 p;
            memcpy(&p, &u, sizeof p);
            one(p);
            n++;
        }
        printf("  %ld values\n", n);
    }
    printf("urchin_fold: the named points\n");
    {
        static const f32 pts[] = {
            -0.5f, -0.49999997f, -0.25f, -0.0f, 0.0f, 0.25f, 0.375f,
            0x1.fffffap-2f, 0x1.fffffcp-2f,   /* two and one ulp below the threshold: p + 0.5f rounds below 1 */
            0x1.fffffep-2f,               /* THE threshold: p + 0.5f ties at 1 - 2^-25 and rounds up to 1.0f */
            0.5f,                         /* p + 0.5f is 1.0f: the fold's p - 1 */
            0x1.000002p-1f, 0.75f, 1.0f, 1.25f,
            0x1.7ffffcp-0f, 0x1.7ffffep-0f,   /* the last two binary32 below 1.5 (the domain is open there) */
        };
        unsigned i;
        /* 1.5 itself is outside the domain: there the floor is 2 and the bounded fold is wrong, which is why the
         * claim is [-0.5, 1.5) and every caller's argument is strictly inside it */
        printf("  (1.5 excluded: floor 2, outside the domain)\n");
        for (i = 0; i < sizeof pts / sizeof pts[0]; i++) {
            printf("  p %.9g (0x%08lx) -> 0x%08lx\n", (double)pts[i], (unsigned long)bits(pts[i]),
                   (unsigned long)bits(qsin_fold(pts[i])));
            one(pts[i]);
        }
    }
    printf("urchin_fold: a walk of [-0.5, 1.5) outside the band\n");
    {
        long n = 0;
        /* negatives: [-0.5, 0) every 4,096th value of the magnitude */
        uint32_t u;
        for (u = 0x00000000u; u < 0x3F000000u; u += 4096u) {          /* [0, 0.5) */
            f32 p;
            memcpy(&p, &u, sizeof p);
            one(p);
            one(-p);
            n += 2;
        }
        for (u = 0x3F800000u; u < 0x3FC00000u; u += 4096u) {          /* [1.0, 1.5) */
            f32 p;
            memcpy(&p, &u, sizeof p);
            one(p);
            n++;
        }
        printf("  %ld values\n", n);
    }
    if (bad) {
        printf("urchin_fold: %d FAILED\n", bad);
        return 1;
    }
    printf("urchin_fold: the fold is h1's on [-0.5, 1.5)\n");
    return 0;
}
