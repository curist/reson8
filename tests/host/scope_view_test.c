/* SPDX-License-Identifier: MPL-2.0 */
/* The Engine page's waveform from frame to frame (app/scope_view.h): 383 samples at 22,050 Hz read 45 times a second, as
 * the FM-1 reads them. What must hold: a note and a chord stand still, a knob's turn still shows, silence shows nothing. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "scope_view.h"

#define N 383
static int fails;
static void check(const char *what, int ok) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); fails += !ok; }
/* the notes hz[] from time t0, each with a second and third harmonic, at level lv */
static void wave(int16_t *s, const double *hz, int nn, double t0, double lv, double bright)
{
    for (int i = 0; i < N; i++) {
        double y = 0.0, t = t0 + i / 22050.0;
        for (int k = 0; k < nn; k++) {
            double p = 6.283185307 * hz[k] * t + k;
            y += sin(p) + bright * sin(2.0 * p + 0.7) + 0.3 * sin(3.0 * p + 1.9);
        }
        s[i] = (int16_t)(lv * y / nn * 12000.0);
    }
}
static double alike(const int16_t *a, const int16_t *b)
{
    double ab = 0.0, aa = 1.0, bb = 1.0;
    for (int i = 0; i <= SV_W; i++) {
        ab += (double)a[i] * b[i];
        aa += (double)a[i] * a[i];
        bb += (double)b[i] * b[i];
    }
    return ab / sqrt(aa * bb);
}
/* 90 frames of the notes: how alike two in a row are, after the first few: the mean, and the least */
static double steady(const double *hz, int nn, double *low)
{
    static scope_view_t v;
    int16_t s[N], was[SV_W + 1];
    double least = 1.0, sum = 0.0;
    memset(&v, 0, sizeof v);
    for (int f = 0; f < 90; f++) {
        memcpy(was, v.y, sizeof was);
        wave(s, hz, nn, f / 45.0, 1.0, 0.5);
        scope_view(&v, s, N, (int)(22050.0 / hz[0] + 0.5));
        if (f > 4) {
            double a = alike(v.y, was);
            least = a < least ? a : least;
            sum += a;
        }
    }
    *low = least;
    return sum / 85.0;
}
int main(void)
{
    static const double A4[1] = {440.0}, AM9[5] = {220.0, 261.63, 329.63, 392.0, 493.88}, MIN[3] = {293.66, 349.23, 440.0};
    static scope_view_t v;
    int16_t s[N], was[SV_W + 1];
    char what[96];
    double a, lo;
    int flips = 0, loud;
    a = steady(A4, 1, &lo);
    snprintf(what, sizeof what, "a held note stands still: %.2f, %.2f at the least", a, lo);
    check(what, lo > 0.95);
    a = steady(MIN, 3, &lo);
    snprintf(what, sizeof what, "a triad holds from frame to frame: %.2f, %.2f at the least", a, lo);
    check(what, a > 0.8 && lo > 0.4);
    a = steady(AM9, 5, &lo);
    snprintf(what, sizeof what, "a five-note chord holds: %.2f, %.2f at the least", a, lo);
    check(what, a > 0.7 && lo > 0.4);
    /* the sound changed: ten frames later the picture is the new sound's own */
    memset(&v, 0, sizeof v);
    for (int f = 0; f < 40; f++) {
        wave(s, A4, 1, f / 45.0, 1.0, f < 30 ? 0.0 : 1.5);
        scope_view(&v, s, N, 50);
        if (f == 29)
            memcpy(was, v.y, sizeof was);
    }
    check("a knob's turn shows", alike(v.y, was) < 0.9);
    /* a level hovering at the dim edge does not flicker */
    memset(&v, 0, sizeof v);
    for (int f = 0; f < 60; f++) {
        wave(s, A4, 1, f / 45.0, f & 1 ? 0.125 : 0.14, 0.5);
        loud = v.loud;
        scope_view(&v, s, N, 50);
        flips += f > 2 && v.loud != loud;
    }
    snprintf(what, sizeof what, "no flicker at the dim edge: %d changes", flips);
    check(what, flips == 0);
    /* the edges: nothing read, one sample a period, a period longer than the read, full scale */
    scope_view(&v, s, 0, 50);
    check("no voice, no wave", !v.on);
    for (int i = 0; i < N; i++)
        s[i] = i & 1 ? 32767 : -32767;
    for (int f = 0; f < 3; f++) {
        scope_view(&v, s, N, 1);
        scope_view(&v, s, N, 5000);
        scope_view(&v, s, 64, 5000);
    }
    check("the edges stay in the samples read", v.on);
    return fails != 0;
}
