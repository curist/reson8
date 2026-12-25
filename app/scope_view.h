/* SPDX-License-Identifier: MPL-2.0 */
/* The Engine page's waveform, held still from frame to frame (pages/draw_engine.c pic_scope; no drawing here, so
 * tests/host/scope_view_test.c runs it alone). A chord has no period near its lowest note's, so a crossing found afresh
 * each frame lands somewhere else each time and the picture flashes. The wave is drawn instead from where it is most like
 * the one on the screen, then eased a little (a frame is four fifths its own: at half, the wave dragged
 * behind the sound). */
#ifndef SCOPE_VIEW_H
#define SCOPE_VIEW_H
#include <stdint.h>
#include "fastmath.h"

#define SV_W 200                         /* the picture's columns, less one */
#define SV_STEP 4                        /* the match reads every fourth */
typedef struct {
    int16_t y[SV_W + 1];                 /* the wave on the screen, -1..1 in Q14 */
    uint8_t on, loud;                    /* one is there to follow; drawn bright */
    float pk;                            /* the height it is drawn to: up at once, down in a few frames */
    float lev;                           /* the level its brightness goes by: down slowly, so it does not flicker */
} scope_view_t;

/* how like the picture the wave from s on is (its samples at j): their product over s's length, squared, its sign kept */
static float sv_like(const scope_view_t *v, const int16_t *s, const int16_t *j)
{
    float d = 0.0f, e = 1.0f;
    for (int c = 0; c <= SV_W / SV_STEP; c++) {
        float a = (float)s[j[c]];
        d += a * (float)v->y[c * SV_STEP];
        e += a * a;
    }
    return (d < 0.0f ? -d : d) * d / e;
}
/* the place in the period before the last span samples to draw from, with nothing on the screen to follow: the steepest
 * rising crossing (none: the latest) */
static int sv_crossing(const int16_t *s, int n, int span, int per)
{
    int at = n - 1 - span, rise = -1;
    for (int i = at, lo = at - per; i > 0 && i >= lo; i--)
        if (s[i - 1] < 0 && s[i] >= 0 && s[i] - s[i - 1] > rise) {
            rise = s[i] - s[i - 1];
            at = i;
        }
    return at;
}
/* a frame's samples (n, the latest last; per: the lowest note's period in them) into the picture; too few: none */
static void scope_view(scope_view_t *v, const int16_t *s, int n, int per)
{
    int span = 2 * per, at, i;
    float pk = 0.0f, lev, top;
    if (n < 64 || per < 1) {
        v->on = 0;
        return;
    }
    span = span > n / 2 ? n / 2 : span < 32 ? 32 : span;   /* (half at most: the rest is where to look) */
    if (!v->on)
        at = sv_crossing(s, n, span, per);
    else {
        int16_t j[SV_W / SV_STEP + 1];
        float best = -1e30f, q;
        int mid;
        for (i = 0; i <= SV_W / SV_STEP; i++)
            j[i] = (int16_t)((i * (span - 1) + SV_W / SV_STEP / 2) / (SV_W / SV_STEP));
        for (at = mid = n - 1 - span, i = mid; i >= 0; i -= 2)   /* (every other place, then the two beside the best) */
            if ((q = sv_like(v, s + i, j)) > best) {
                best = q;
                mid = i;
            }
        for (at = mid, i = mid - 1; i <= mid + 1; i += 2)
            if (i >= 0 && i <= n - 1 - span && (q = sv_like(v, s + i, j)) > best) {
                best = q;
                at = i;
            }
    }
    for (i = 0; i < span; i++) {
        float a = (float)(s[at + i] < 0 ? -s[at + i] : s[at + i]);
        pk = a > pk ? a : pk;
    }
    lev = pk;
    if (v->on && pk < v->pk)
        pk = v->pk + (pk - v->pk) * 0.4f;
    v->pk = pk;
    v->lev = v->on && lev < v->lev ? v->lev + (lev - v->lev) * 0.15f : lev;
    v->loud = v->lev > (v->on && v->loud ? 1024.0f : 2048.0f);  /* (dim under -24 dB, bright until -30: no flicker between) */
    top = 16384.0f / fm_maxf(pk, 3277.0f);                  /* (a tenth of full scale at least: a quiet tail shrinks) */
    for (i = 0; i <= SV_W; i++) {
        float t = (float)i * (float)(span - 1) * (1.0f / (float)SV_W);
        int k = (int)t;
        float a = (float)s[at + k], y = (a + ((float)s[at + k + 1] - a) * (t - (float)k)) * top;
        v->y[i] = (int16_t)(v->on ? (float)v->y[i] + (y - (float)v->y[i]) * 0.8f : y);
    }
    v->on = 1;
}
#endif
