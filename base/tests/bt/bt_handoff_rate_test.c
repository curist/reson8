/* SPDX-License-Identifier: MPL-2.0 */
/* Host tests of bt_handoff.h's rate hook and carry (design 2026-12-16-bt-true-rate-design.md, "The carry"): a block
 * resampled in place before the encode, one or two units a block, the frames short of a unit carried to the next block.
 * Built twice: bt_handoff_carry (a fake BH_RATE that drops every tenth input frame by a running count, or gives 0 frames
 * for a zero-unit block, blocks of 8 frames) and bt_handoff_rate (-DBH_REAL=1: the real converter in bt_rate_block.c, blocks of 256 frames, 1,250 blocks
 * of a sine plus a low-level square, its frames bit for bit the kernel's). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef BH_REAL
#include <math.h>
#define BH_FRAMES 256u
#define BH_UNIT 128u
#define BH_UNIT_BYTES (BH_UNIT * 4u)
#define NF 320000u
static int16_t got[2u * NF];
static uint32_t ngot, emits;
static uint32_t bad_units, bad_c;
#define BH_ENC1(pcm, out) (memcpy((out), (pcm), BH_UNIT_BYTES), BH_UNIT_BYTES)
#define BH_EMIT1(out, len) (emits++, memcpy(got + 2u * ngot, (out), (len)), ngot += (len) / 4u)
#include "../../bt/br/bt_rate_block.c"            /* (BT_SPARE empty on the host: the kernel and its state) */
#define BH_RATE(pcm, n) bt_rate_block((pcm), (n))
#include "../../bt/br/bt_handoff.h"
#else
#define BH_FRAMES 8u
#define BH_UNIT 4u
#define BH_UNIT_BYTES 16u
static int16_t got[2u * 4096u];
static uint32_t ngot, emits;
static uint32_t fake_n;                            /* (input frames seen: every tenth dropped, across blocks) */
static int16_t kept[4096u];                        /* (the frames the fake keeps, in order: their l values) */
static uint32_t nkept;
static void (*mid_rate)(void);                     /* (core 0's drop landing while the rate step runs) */
static uint32_t rate_zero;                         /* (the next call returns 0 frames: bt_rate_hw.c after a drop) */
static uint32_t fake_rate(int16_t *pcm, uint32_t n)
{
    uint32_t i, k = 0;
    if (mid_rate)
        mid_rate(), mid_rate = 0;
    if (rate_zero)
        return rate_zero = 0, 0u;
    for (i = 0; i < n; i++) {
        fake_n++;
        if (fake_n % 10u == 0u)
            continue;
        if (k != i) {
            pcm[2u * k] = pcm[2u * i];
            pcm[2u * k + 1u] = pcm[2u * i + 1u];
        }
        kept[nkept++] = pcm[2u * k];
        k++;
    }
    return k;
}
#define BH_RATE(pcm, n) fake_rate((pcm), (n))
static uint32_t drop_hooks;                        /* (BH_RATE_DROP: the converter told of a dropped block) */
#define BH_RATE_DROP() (drop_hooks++)
#define BH_ENC1(pcm, out) (memcpy((out), (pcm), 16u), 16u)
#define BH_EMIT1(out, len) (emits++, memcpy(got + 2u * ngot, (out), (len)), ngot += (len) / 4u)
#include "../../bt/br/bt_handoff.h"
#endif

static int fails;
#ifndef BH_REAL
static struct bt_hand *mid_h;                      /* (the handoff a mid_rate drop lands on) */
static void mid_drop(void)                         /* core 0's drop path, as bh_put does it, while core 1 resamples */
{
    mid_h->drop++;
    mid_h->c = 0;
    mid_h->st = BH_IDLE;
}
#endif
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    fails += !ok;
}

int main(void)
{
    static struct bt_hand h;
    bh_reset(&h);
#ifdef BH_REAL
    static int16_t in_l[NF], in_r[NF], ref_l[NF], ref_r[NF];
    uint32_t i, b, nref = 0;
    BRB_S ref;
    for (i = 0; i < NF; i++) {
        double t = (double)i / 44100.0;
        double s = 14000.0 * sin(2.0 * 3.14159265358979323846 * 1000.0 * t);
        double q = ((i / 50u) & 1u) ? 700.0 : -700.0;
        double sr = 9000.0 * sin(2.0 * 3.14159265358979323846 * 1700.0 * t + 0.7);
        double qr = ((i / 37u) & 1u) ? -400.0 : 400.0;
        double vl = s + q, vr = sr + qr;
        in_l[i] = (int16_t)(vl > 32767.0 ? 32767.0 : vl < -32768.0 ? -32768.0 :
                            vl < 0.0 ? vl - 0.5 : vl + 0.5);
        in_r[i] = (int16_t)(vr > 32767.0 ? 32767.0 : vr < -32768.0 ? -32768.0 :
                            vr < 0.0 ? vr - 0.5 : vr + 0.5);
    }
    BRB_INIT(&ref);
    for (i = 0; i < NF; i++) {
        int16_t o[2];
        if (BRB_PUT(&ref, in_l[i], in_r[i], o)) {
            ref_l[nref] = o[0];
            ref_r[nref] = o[1];
            nref++;
        }
    }
    check("the kernel passes 2499 of 2500 frames (320,000 -> 319,872)", nref == 319872u);
    bt_rate_reset();
    for (b = 0; b < 1250u; b++) {
        int32_t pcm[2u * BH_FRAMES];
        uint32_t k, u = 0;
        int one_here = 0;
        for (k = 0; k < BH_FRAMES; k++) {
            pcm[2u * k] = in_l[b * BH_FRAMES + k];
            pcm[2u * k + 1u] = in_r[b * BH_FRAMES + k];
        }
        bh_put(&h, pcm, BH_FRAMES);
        bh_take(&h);
        for (k = 0; k < BH_UNITS; k++)
            if (h.out_len[k])
                u++;
        if (u < 1u || u > 2u)
            bad_units++;
        if (h.c >= BH_UNIT)
            bad_c++;
        if (u == 1u) {
            one_here = 1;
            check("the 2,500th frame makes block 10 the one single-unit block, c 0 -> 127", b == 9u && h.c == 127u);
        }
        if (b == 9u && !one_here)
            check("the 2,500th frame makes block 10 the one single-unit block, c 0 -> 127", 0);
    }
    {
        int32_t dummy[2] = {0, 0};
        bh_put(&h, dummy, 1u);                     /* (the flush: the last block's units go out) */
    }
    check("2,499 units sent (319,872 frames)", emits == 2499u && ngot == 319872u);
    check("h.blk == 1250 and h.one == 1 (the unit's log counts)", h.blk == 1250u && h.one == 1u);
    check("h.c == 0 at the end", h.c == 0u);
    check("every block had 1 or 2 units and c stayed under 128", bad_units == 0u && bad_c == 0u);
    {
        int ok = ngot == nref;
        for (i = 0; ok && i < nref; i++)
            if (got[2u * i] != ref_l[i] || got[2u * i + 1u] != ref_r[i])
                ok = 0;
        check("frames sent equal the kernel's frame by frame, bit for bit, in order", ok);
    }
    printf("%s\n", fails ? "bt_handoff_rate: FAILED" : "bt_handoff_rate: all passed");
#else
    int32_t pcm[2u * BH_FRAMES];
    uint32_t b, i, seq = 1;
    uint32_t drop_idx = 0, drop_c = 0, final_c;
    int any_one = 0, bad_units = 0, bad_c = 0;
    for (b = 0; b < 200u; b++) {
        uint32_t u = 0;
        if (b == 98u) {                            /* (the 99th block: taken and never finished, two frames carried in) */
            for (i = 0; i < BH_FRAMES; i++, seq++) {
                pcm[2u * i] = (int32_t)seq;
                pcm[2u * i + 1u] = -(int32_t)seq;
            }
            bh_put(&h, pcm, BH_FRAMES);
            drop_c = h.c;
            drop_idx = nkept - drop_c;
            h.st = BH_TAKEN;                       /* (a core took it and stopped, as bt_handoff_test.c) */
            continue;
        }
        for (i = 0; i < BH_FRAMES; i++, seq++) {
            pcm[2u * i] = (int32_t)seq;
            pcm[2u * i + 1u] = -(int32_t)seq;
        }
        bh_put(&h, pcm, BH_FRAMES);
        if (b == 99u) {
            check("a block taken and never finished: dropped, its carry discarded (c == 0), drop == 1",
                  h.c == 0u && h.drop == 1u && drop_c != 0u);
            check("the drop told to the converter once (BH_RATE_DROP)", drop_hooks == 1u);
        }
        bh_take(&h);
        for (i = 0; i < BH_UNITS; i++)
            if (h.out_len[i])
                u++;
        if (u != 1u && u != 2u)
            bad_units++;
        if (h.c >= BH_UNIT)
            bad_c++;
        any_one |= u == 1u;
    }
    check("every block's units number 1 or 2 and h.c < BH_UNIT after every take",
          bad_units == 0u && bad_c == 0u);
    final_c = h.c;
    {
        int32_t one[2] = {9999, -9999};
        bh_put(&h, one, 1u);                       /* (the flush: the last block's units go out) */
    }
    check("at least one block emitted a single unit", any_one && h.one > 0u);
    check("h.blk counts the blocks sent and the units sent are 2 x blk - one",
          h.blk == 199u && emits == 2u * h.blk - h.one);
    {
        uint32_t k = 0, ok = 1, nexp = 0;
        for (i = 0; i < nkept; i++) {
            if (i >= drop_idx && i < drop_idx + drop_c)
                continue;                          /* (the c frames carried into the dropped block) */
            if (i >= nkept - final_c)
                continue;                          /* (the last c still carried) */
            if (k >= ngot || got[2u * k] != kept[i] || got[2u * k + 1u] != -kept[i])
                ok = 0;
            k++;
            nexp++;
        }
        if (k != ngot)
            ok = 0;
        check("the frames sent are the kept sequence in order, none twice, none missing", ok);
        (void)nexp;
    }
    {                                              /* a drop landing while the rate step runs: the take abandons the
                                                    * block (no carry written back, not DONE) */
        for (i = 0; i < BH_FRAMES; i++, seq++) {
            pcm[2u * i] = (int32_t)seq;
            pcm[2u * i + 1u] = -(int32_t)seq;
        }
        bh_put(&h, pcm, BH_FRAMES);
        mid_h = &h;
        mid_rate = mid_drop;
        bh_take(&h);
        check("a drop during the rate step: the take abandons it (c stays 0, not DONE)",
              h.c == 0u && h.st != BH_DONE);
    }
    bh_reset(&h);
    check("bh_reset leaves h.c == 0 and h.n == 0", h.c == 0u && h.n == 0u);
    {
        uint32_t before = ngot;
        int ok = 1;
        for (i = 0; i < BH_FRAMES; i++) {
            pcm[2u * i] = 40000;
            pcm[2u * i + 1u] = -40000;
        }
        bh_put(&h, pcm, BH_FRAMES);
        bh_take(&h);
        {
            int32_t one[2] = {1, -1};
            bh_put(&h, one, 1u);
        }
        if (ngot == before)
            ok = 0;
        for (i = before; ok && i < ngot; i++)
            if (got[2u * i] != 32767 || got[2u * i + 1u] != -32768)
                ok = 0;
        check("samples clipped to 16 bits on the way in (40000 -> 32767)", ok);
    }
    bh_reset(&h);
    {                                              /* a block of no units (the rate step gave 0 frames, nothing
                                                    * carried): nothing sent, counted in neither one nor blk */
        uint32_t one0 = h.one, blk0 = h.blk, emits0 = emits;
        int32_t one[2] = {1, -1};
        for (i = 0; i < BH_FRAMES; i++) {
            pcm[2u * i] = 5;
            pcm[2u * i + 1u] = -5;
        }
        bh_put(&h, pcm, BH_FRAMES);
        rate_zero = 1;
        bh_take(&h);
        bh_put(&h, one, 1u);                       /* (the flush: the block's units, none, go out) */
        check("a zero-unit block: nothing sent, not counted in one or blk",
              emits == emits0 && h.one == one0 && h.blk == blk0);
    }
    printf("%s\n", fails ? "bt_handoff_carry: FAILED" : "bt_handoff_carry: all passed");
#endif
    return fails != 0;
}
