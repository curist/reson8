/* SPDX-License-Identifier: MPL-2.0 */
/* A host model of JL_SRC, the chip's rate converter, behind chip/fm1_src.h's registers (FM1_SRC_R): two channels,
 * CON1's ratio, a job of 5.5 us a frame out (docs/ACCEL.md: 875 cycles a sample a channel at 320 MHz) on the test's clock
 * (src_run). It keeps the rules the chip punishes, counted in src.bad: a register written while a job runs (CON0 = 0 does
 * not stop one), the job's input or history touched before it ends, a stream's phase, offset or history not those the last
 * job left (or all zero: a new stream), an output that fills its room. The room is filled with SRC_POISON at the start and
 * written only when the job ends, so frames taken early show. The filter: 24 taps a channel (the history's 48 halfwords), a
 * windowed sinc, or with src.fast the frame in its middle */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define SRC_POISON 0x7A7A
#define SRC_TAPS 24u
static struct {
    uint32_t r[9], was[9];                              /* the registers; and as the running job found them */
    uint32_t run, slow;                                 /* a job runs; us more than it takes (a test's) */
    uint64_t now, until;                                /* us */
    uint32_t phase, off;                                /* what the last job left */
    uint32_t jobs, bad, fast;
    uint64_t in, out;                                   /* frames taken and written, since src_model_reset */
    int16_t snap[2u * 256u];
    uint16_t hist[2u * SRC_TAPS];
} src;
static void *src_ptr(uint32_t a)                        /* (a register's 32 bits: the rest is any static object's) */
{
    return (void *)(((uintptr_t)&src & ~(uintptr_t)0xFFFFFFFFu) | a);
}
static void src_bad(const char *what)
{
    if (!src.bad++)
        printf("converter: %s\n", what);
}
static double src_tap(uint32_t k, double fr)            /* the sinc's tap k at fraction fr past the middle */
{
    const double x = (double)k - (SRC_TAPS / 2.0 - 1.0) - fr, w = x / (SRC_TAPS / 2.0), pi = 3.14159265358979323846;
    if (w <= -1.0 || w >= 1.0)
        return 0;
    return (fabs(x) < 1e-9 ? 1.0 : sin(pi * x) / (pi * x)) * (0.42 + 0.5 * cos(pi * w) + 0.08 * cos(2 * pi * w));
}
static void src_end(void)
{
    const uint32_t up = src.r[1] >> 16, down = src.r[1] & 0xFFFFu, n = src.was[5], cap = src.was[7];
    const int16_t *in = src_ptr(src.r[4]);
    int16_t *out = src_ptr(src.r[6]), h[2u * SRC_TAPS];
    uint32_t i, k, c, m = 0, p = src.was[0] >> 8 & 0x1FFFFu;
    if (memcmp(in, src.snap, 4u * n))
        src_bad("the input changed while its job ran");
    if (memcmp(src_ptr(src.r[8]), src.hist, sizeof src.hist))
        src_bad("the history changed while its job ran");
    for (i = 0; i < 2u * cap; i++)
        if (out[i] != SRC_POISON) {
            src_bad("the output's room written while its job ran");
            break;
        }
    memcpy(h, src.hist, sizeof h);
    for (i = 0; i < n; i++) {
        memmove(h, h + 2, sizeof h - 4u);
        h[2u * SRC_TAPS - 2u] = in[2u * i], h[2u * SRC_TAPS - 1u] = in[2u * i + 1u];
        for (; p < up; p += down, m++)
            for (c = 0; c < 2u && m < cap; c++) {
                double v = 0;
                if (src.fast)
                    v = h[2u * (SRC_TAPS / 2u) + c];
                else
                    for (k = 0; k < SRC_TAPS; k++)
                        v += h[2u * k + c] * src_tap(k, (double)p / up);
                out[2u * m + c] = (int16_t)lrint(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
        p -= up;
    }
    if (m >= cap)
        src_bad("the output filled its room");
    memcpy(src.hist, h, sizeof h);
    memcpy(src_ptr(src.r[8]), h, sizeof h);
    src.phase = p, src.off = (src.off + 1u) & 31u;
    src.in += n, src.out += m;
    src.r[5] = 0, src.r[7] = cap - m;
    src.r[0] = src.off << 26 | src.phase << 8 | 0x80u | 1u;
    src.run = 0;
}
static void src_settle(void)                            /* what was written since the last look, then the clock */
{
    uint32_t i, st, fresh = 1;
    const uint16_t *h;
    if (src.run) {
        if (memcmp(src.r, src.was, sizeof src.r)) {
            src_bad("a register written while a job runs");
            memcpy(src.r, src.was, sizeof src.r);
        }
        if (src.now >= src.until)
            src_end();
        return;
    }
    if (src.r[0] & 0x40u)
        src.r[0] &= ~0xC0u;
    if (!(src.r[0] & 8u))
        return;
    memcpy(src.was, src.r, sizeof src.r);
    memcpy(src.snap, src_ptr(src.r[4]), 4u * src.r[5]);
    h = src_ptr(src.r[8]);
    st = src.r[0] >> 8 & 0x1FFFFu;
    for (i = 0; i < 2u * SRC_TAPS; i++)
        fresh &= h[i] == 0;
    if (!(fresh && !st && !(src.r[0] >> 26 & 31u)) &&
        (st != src.phase || (src.r[0] >> 26 & 31u) != src.off || memcmp(h, src.hist, sizeof src.hist)))
        src_bad("neither a new stream nor the last job's state");
    if (fresh && !st)
        src.off = 0;
    memcpy(src.hist, h, sizeof src.hist);
    for (i = 0; i < 2u * src.r[7]; i++)
        ((int16_t *)src_ptr(src.r[6]))[i] = SRC_POISON;
    src.jobs++;
    src.run = 1;
    src.until = src.now + src.r[5] * (src.r[1] >> 16) * 55u / ((src.r[1] & 0xFFFFu) * 10u) + src.slow;
}
static volatile uint32_t *src_reg(uint32_t o)
{
    src_settle();
    return (volatile uint32_t *)&src.r[o / 4u];
}
static void src_run(uint32_t us) { src_settle(); src.now += us; src_settle(); }
#define FM1_SRC_R(o) (*src_reg(o))
