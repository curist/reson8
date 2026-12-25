/* SPDX-License-Identifier: MPL-2.0 */
/* The pluck splash's model (splash.h; docs/superpowers/specs/2026-11-20-pluck-splash-design.md 3), the lab's
 * (tools/splash_lab.html: build, displace and drawFrame's columns, angular motion, free ridges) draw for draw, so a
 * seed gives the lab's emblem. The owner's settings (2026-11-20) are the constants below. */
#include "splash.h"
#ifdef SP_FAST                     /* (the app: fastmath's; the host test: libm's, as the lab's are) */
#include "fastmath.h"
#define sp_cos fm_cosf
#define sp_exp fm_expf
#else
#include <math.h>
#define sp_cos cosf
#define sp_exp expf
#endif

#define SP_AMP 17.0f               /* the ridge's height, px */
#define SP_AT 0.5f                 /* its centre, of the length */
#define SP_PEAKS 5
#define SP_SPREAD 0.42f            /* the peaks' cluster, of the length */
#define SP_JITTER 0.75f            /* the peaks' variation */
#define SP_FOCUS 0.85f             /* the middle strings' emphasis */
#define SP_LIM 7.0f                /* a string's rest under the one above's: spacing 10 - thickness 1 - clear 2 */
#define SP_CAP0 14.0f              /* the first string's under the name: gap 16 - clear 2 */
#define SP_KICK 1.5f               /* the pull's overshoot */
#define SP_FREQ 7.0f               /* Hz */
#define SP_DAMP 14.0f              /* /s */
#define SP_STAGGER 3.0f            /* ms a string from the middle */
#define SP_WOBBLE 10.0f            /* ms: the vertices' lag, spread */
#define SP_NV (2 + 2 * SP_PEAKS - 1)   /* the ends, the peaks and the valleys between them */

/* nothing is kept but the seed: each frame makes the vertices again, string by string, in the lab's order of draws
 * (about two hundred draws and ten small sorts a frame), so the splash holds no RAM once it is over; its rows live on
 * the main loop's stack while a frame is drawn */
static uint32_t sp_seed;

typedef struct {
    float x[SP_NV], h[SP_NV], lag[SP_NV];          /* the vertices: column, height px, lag ms */
} sp_str_t;

static float sp_r(uint32_t *s)                     /* the lab's rng: s = s * 1664525 + 1013904223, s / 2^32 */
{
    *s = *s * 1664525u + 1013904223u;
    return (float)*s * (1.0f / 4294967296.0f);
}

void sp_build(uint32_t seed) { sp_seed = seed; }

/* string i's vertices, its peaks drawn from s (the strings' common stream, string 0's first), its lags from a stream
 * of its own (seed * 31 + i) */
static void sp_string(int i, uint32_t *s, sp_str_t *v)
{
    float d = (i > 4 ? i - 4.5f : 4.5f - i) / 4.5f, w = (1 - SP_FOCUS) + SP_FOCUS * sp_exp(-3 * d * d);
    float ph[SP_NV];
    uint32_t ls = sp_seed * 31u + (uint32_t)i;
    int n = 0;
    v->x[n] = 0, ph[n++] = 0;
    for (int k = 0; k < SP_PEAKS; k++) {           /* each peak jittered, the middle one the highest; a valley after */
        float base = SP_AT + (float)(k - (SP_PEAKS - 1) / 2) * (SP_SPREAD / SP_PEAKS);
        float xk = base + (sp_r(s) - 0.5f) * 0.25f * SP_JITTER, hk;
        xk = xk < 0.08f ? 0.08f : xk > 0.92f ? 0.92f : xk;
        hk = k == (SP_PEAKS - 1) / 2 ? 1.0f : 0.35f + 0.5f * sp_r(s);   /* (the lab's order: this draw first) */
        hk *= 1 + (sp_r(s) - 0.5f) * SP_JITTER;
        v->x[n] = xk * SP_W, ph[n++] = hk;
        if (k < SP_PEAKS - 1) {
            v->x[n] = (xk + SP_SPREAD / SP_PEAKS * 0.5f) * SP_W;
            ph[n++] = (sp_r(s) - 0.3f) * 0.35f * SP_JITTER;
        }
    }
    v->x[n] = SP_W, ph[n++] = 0;
    for (int a = 1; a < n; a++)                    /* by x, stable (the lab's sort) */
        for (int b = a; b > 0 && v->x[b - 1] > v->x[b]; b--) {
            float t = v->x[b];
            v->x[b] = v->x[b - 1], v->x[b - 1] = t;
            t = ph[b], ph[b] = ph[b - 1], ph[b - 1] = t;
        }
    if (!ls)
        ls = 1u;
    for (int k = 0; k < n; k++) {
        v->h[k] = ph[k] * SP_AMP * w;
        v->lag[k] = (sp_r(&ls) - 0.5f) * SP_WOBBLE;
    }
}

/* the polyline through h at the vertices' columns vx, columns 0 .. SP_W */
static void sp_line(const float *vx, const float *h, float *out)
{
    int j = 0;
    float x0 = vx[0], k = vx[1] > x0 ? (h[1] - h[0]) / (vx[1] - x0) : 0, h0 = vx[1] > x0 ? h[0] : h[1];
    for (int x = 0; x <= SP_W; x++) {
        if (j < SP_NV - 2 && (float)x > vx[j + 1]) {   /* the next segment (a divide a segment, not a column) */
            while (j < SP_NV - 2 && (float)x > vx[j + 1])
                j++;
            x0 = vx[j];
            k = vx[j + 1] > x0 ? (h[j + 1] - h[j]) / (vx[j + 1] - x0) : 0;
            h0 = vx[j + 1] > x0 ? h[j] : h[j + 1];
        }
        out[x] = h0 + k * ((float)x - x0);
    }
}

static float sp_smooth(float a, float b, float x)
{
    float t = (x - a) / (b - a);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return t * t * (3 - 2 * t);
}

void sp_frame(uint32_t t_ms, sp_row_fn row, void *ctx)
{
    float rest[2][SP_W + 1], d[SP_W + 1], line[SP_W + 1];   /* the string above's rest and this one's; at t */
    const float t = (float)t_ms, te = SP_T_STILL + SP_T_PULL + SP_T_RING;
    uint32_t s = sp_seed ? sp_seed : 1u;
    sp_str_t v;
    for (int i = 0; i < SP_N; i++) {
        float *up = rest[(i + 1) & 1], *me = rest[i & 1];
        float t0 = SP_T_STILL + SP_STAGGER * (i > 4 ? i - 4.5f : 4.5f - i), tr = t0 + SP_T_PULL;
        sp_string(i, &s, &v);
        sp_line(v.x, v.h, d);                   /* the shape, then kept clear of the string above (or the name) */
        for (int x = 0; x <= SP_W; x++) {
            float cap = SP_CAP0;
            if (i) {
                cap = 1e9f;
                for (int k = -2; k <= 2; k++) {
                    int xx = x + k < 0 ? 0 : x + k > SP_W ? SP_W : x + k;
                    if (up[xx] + SP_LIM < cap)
                        cap = up[xx] + SP_LIM;
                }
            }
            me[x] = d[x] > cap ? cap : d[x];
            if (i && me[x] < up[x] - 2 * SP_AMP)
                me[x] = up[x] - 2 * SP_AMP;
        }
        if (t <= t0) {                             /* still */
            for (int x = 0; x <= SP_W; x++)
                d[x] = 0;
        } else if (t >= te) {                      /* frozen on the emblem */
            for (int x = 0; x <= SP_W; x++)
                d[x] = me[x];
        } else {                                   /* pulled, or swinging about the emblem: only the vertices move */
            float h[SP_NV], fix = t < tr ? (t - t0) / SP_T_PULL : 1, fade = 1 - sp_smooth(te - SP_T_RING * 0.15f, te, t);
            for (int k = 0; k < SP_NV; k++) {
                float hk = v.h[k];
                if (t < tr) {
                    float u = 1 - (t - t0) / SP_T_PULL;
                    h[k] = hk * SP_KICK * (1 - u * u * u);
                } else {
                    float tau = (t - tr - (v.lag[k] > 0 ? v.lag[k] : 0)) * 0.001f;
                    tau = tau > 0 ? tau : 0;
                    h[k] = hk * (1 + (SP_KICK - 1) * sp_cos(6.2831853f * SP_FREQ * tau) * sp_exp(-SP_DAMP * tau) * fade);
                }
            }
            for (int x = 0; x <= SP_W; x++)        /* (the clearance's cut, before the line overwrites the shape) */
                d[x] = (me[x] - d[x]) * fix;
            sp_line(v.x, h, line);
            for (int x = 0; x <= SP_W; x++)
                d[x] += line[x];
        }
        row(i, d, ctx);
    }
}

static int sp_round(float v) { return (int)(v + 0.5f + 1024.0f) - 1024; }   /* the lab's Math.round */
static int sp_ceil(float v) { int n = (int)(v + 1024.0f) - 1024; return (float)n < v ? n + 1 : n; }

void sp_column(int i, int x, const float d[SP_W + 1], sp_span_t *s)
{
    float base = (float)(SP_Y0 + i * SP_DY), y = base - d[x];
    float yl = x ? base - d[x - 1] : y, yr = x < SP_W ? base - d[x + 1] : y;
    float ml = (y + yl) * 0.5f, mr = (y + yr) * 0.5f;
    float lo = y < ml ? y : ml, hi = y > ml ? y : ml;
    lo = mr < lo ? mr : lo;
    hi = (mr > hi ? mr : hi) + 1;                  /* (thickness 1) */
    s->clr0 = (int16_t)sp_ceil(hi);                /* the occlusion: down to the string's own line */
    s->clr1 = (int16_t)(base + 1);
    s->lo = (int16_t)sp_round(lo);
    s->hi = (int16_t)sp_round(hi);
    if (s->hi <= s->lo)
        s->hi = (int16_t)(s->lo + 1);
}

/* The name's gradient (splash.h; the lab's nameColor and hsl2rgb, tools/splash_lab.html): the pluck flash. The splash
 * has always begun with the name in the ink, so it stays that for SPN_HOLD; then SPN_REST of its colour fades in over
 * SPN_FADE, landing exactly as the strings are pulled; the pull swells it to full and it decays from the release back
 * toward SPN_REST: exp(-(t - the release) / SPN_DECAY). The hue turns once a cycle from the end of the hold, and is
 * spread across the name, so a letter further along is further round the wheel. 0..256, 0 = the ink (nothing to draw). */
static int spn_amt(uint32_t t)
{
    const uint32_t t0 = SP_T_STILL + SP_T_PULL;
    float a;
    int q;
    if (t < SP_T_STILL)
        a = SPN_REST * sp_smooth((float)SPN_HOLD, (float)(SPN_HOLD + SPN_FADE), (float)t);
    else if (t < t0)
        a = SPN_REST + (1.0f - SPN_REST) * ((float)(t - SP_T_STILL) / (float)SP_T_PULL);
    else
        a = SPN_END + (1.0f - SPN_END) * sp_exp(-(float)(t - t0) / SPN_DECAY);
    q = (int)(a * 256.0f + 0.5f);
    return q < 0 ? 0 : q > 256 ? 256 : q;
}

/* the lab's hsl2rgb at SPN_SAT, SPN_LIGHT: h in degrees, o the 8-bit rgb */
static void spn_hsl(float h, uint8_t *o)
{
    const float q = SPN_LIGHT < 0.5f ? SPN_LIGHT * (1 + SPN_SAT) : SPN_LIGHT + SPN_SAT - SPN_LIGHT * SPN_SAT;
    const float p = 2 * SPN_LIGHT - q;
    h = h / 360.0f;
    h = h - (float)(int)h;                            /* (h >= 0 here: the hue it is given never is negative) */
    for (int j = 0; j < 3; j++) {
        float k = h + (j == 0 ? 1.0f / 3.0f : j == 2 ? -1.0f / 3.0f : 0.0f), v;
        k = k + 1.0f;
        k = k - (float)(int)k;                        /* (the lab's (k + 1) % 1) */
        v = k < 1.0f / 6.0f ? p + (q - p) * 6.0f * k
          : k < 0.5f ? q
          : k < 2.0f / 3.0f ? p + (q - p) * (2.0f / 3.0f - k) * 6.0f : p;
        o[j] = (uint8_t)(v * 255.0f + 0.5f);
    }
}

int spn_ramp(uint32_t t, uint8_t *rgb)
{
    const int k = spn_amt(t);
    const float ph = (t > SPN_HOLD ? (float)(t - SPN_HOLD) : 0.0f) / (float)SPN_CYCLE;
    for (int x = 0; x < SPN_W; x++) {
        uint8_t c[3];
        spn_hsl(SPN_HUE0 + SPN_SPREAD * ((float)(x + 1) / (float)(SPN_BOX - 1)) + 360.0f * ph, c);
        for (int j = 0; j < 3; j++) {
            const int ink = j == 0 ? SPN_INK_R : j == 1 ? SPN_INK_G : SPN_INK_B;
            rgb[x * 3 + j] = (uint8_t)((ink * (256 - k) + c[j] * k) >> 8);
        }
    }
    return k;
}

/* One canvas pixel of the name: the glyph's coverage, as the canvas holds it (white over black: 5, 6, 5 bits), becomes
 * the column's colour there, and an ordered dither rides on it before the quantisation back to 565. The tile is the
 * lab's dispersed 4x4 (tools/splash_lab.html BAYER), its offsets half a step of each channel's own: R and B step 8 in
 * 8-bit units, so -4..3; G steps 4, so -2..1. Half a step and not a step, so the tile's mean is 0 and nothing
 * brightens; the rounding is what the dither needs (a colour exactly on a code stays on it). */
static const int8_t spn_drb[16] = {-4, 0, -3, 1, 2, -2, 3, -1, -3, 1, -4, 0, 3, -1, 2, -2};
static const int8_t spn_dg[16] = {-2, 0, -2, 0, 1, -1, 1, -1, -2, 0, -2, 0, 1, -1, 1, -1};
static int spn_clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

uint16_t spn_shade(uint16_t cov, const uint8_t *rgb, int x, int y)
{
    const int b = ((y & 3) << 2) | (x & 3);
    /* the glyph's alpha nibble: loom_text stores floor(31 * a / 15) in the white pixel's red, and 15/31 of that rounds
     * back to a for every a 1..15 (the floor leaves under half a step), so the lab's blend c * a / 15 comes back exact
     * -- normalising the 5-bit code instead would under-blend the middle coverages by 3 % (136 -> 132 at 8 of 15) */
    int a = (15 * (cov >> 11) + 15) / 31;
    /* /15 in a reciprocal (4369/65536), rounded, then half a step added for the quantisation below */
    int r = spn_clamp((int)(((uint32_t)rgb[0] * (uint32_t)a * 4369u + 32768u) >> 16)) + 4 + spn_drb[b];
    int g = spn_clamp((int)(((uint32_t)rgb[1] * (uint32_t)a * 4369u + 32768u) >> 16)) + 2 + spn_dg[b];
    int bl = spn_clamp((int)(((uint32_t)rgb[2] * (uint32_t)a * 4369u + 32768u) >> 16)) + 4 + spn_drb[b];
    r >>= 3, g >>= 2, bl >>= 3;
    return (uint16_t)((r > 31 ? 31 : r) << 11 | (g > 63 ? 63 : g) << 5 | (bl > 31 ? 31 : bl));
}
