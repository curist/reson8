/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* The Bluetooth audio's block handoff (rated-320, 2026-11-04): the audio interrupt copies each rendered block here
 * (bh_put, the first core), whichever core is free encodes it (bh_take: the app's second core at the start of its
 * job, plat_bta_encode), and the interrupt sends what was encoded at the next block's start: the SBC encoder (~10 %
 * of the first core while streaming) no longer runs after the render on the first core alone, and the radio's queue
 * keeps its one writer on the first core (a block the second core handles badly can spoil that
 * block's sound, never the queue). A block nobody took is encoded at the
 * next block's start (one core, or an app without the call); one a core took and never finished (given up:
 * plat_cpu2_wait -1) is dropped. One block's buffers are enough: the next block is put after the render, which waits
 * for the second core's job. bh_take runs on one core at a time (the second's job, or the first once it is over).
 *
 * The includer defines BH_ENC1(pcm, out) -> bytes (BH_UNIT frames encoded into out, at most BH_UNIT_BYTES) and
 * BH_EMIT1(out, bytes) (one encoded unit sent), and BH_SYNC() (the cores' barrier) where two cores share it.
 * With BH_RATE(pcm, n) (a block resampled in place, n frames -> n or n - 1), a block is not whole units: the frames
 * short of a unit are carried to the next block, in front of it (docs/superpowers/specs/2026-12-16-bt-true-rate-design.md). */
#pragma once
#include <stdint.h>
#include "bt_frames.h"

#ifndef BH_FRAMES
#define BH_FRAMES HALF_FRAMES                      /* a block (main_fm1.c: 256 frames, 5.8 ms) */
#endif
#ifndef BH_SYNC
#define BH_SYNC() ((void)0)
#endif
#define BH_UNITS (BH_FRAMES / BH_UNIT)
_Static_assert(BH_FRAMES % BH_UNIT == 0, "bt_handoff.h: whole units a block");
#ifndef BH_RATE_DROP                               /* the includer's converter told a taken block was dropped (it may be
                                                    * mid-job: bt_rate_hw.c resets once its job is done) */
#define BH_RATE_DROP()
#endif
#ifdef BH_RATE                                     /* the includer's converter: BH_RATE(pcm, n) resamples n frames in place
                                                     * -> the frames out (bt_rate_block); then a block is not whole units */
#define BH_CARRY (BH_UNIT - 1u)                    /* the frames short of a unit, carried to the next block */
#else
#define BH_CARRY 0u
#endif
_Static_assert(BH_CARRY < BH_UNIT, "bt_handoff.h: a carry under a unit (a block: at most BH_UNITS units)");

enum { BH_IDLE, BH_READY, BH_TAKEN, BH_DONE };
struct bt_hand {
    int16_t pcm[2u * (BH_CARRY + BH_FRAMES)] __attribute__((aligned(4)));   /* the block, 16-bit stereo (bt_sbc.c
                                                    * sbc_pcm_zero reads a frame as words: 4-aligned, as upstream's
                                                    * ba_pcm_acc); the first BH_CARRY frames are the carry's room, the
                                                    * frames at BH_CARRY - c the carried ones */
    uint8_t out[BH_UNITS][BH_UNIT_BYTES];          /* it encoded */
    uint16_t out_len[BH_UNITS];
    uint32_t n;                                    /* frames put of the block being filled */
#ifdef BH_RATE
    uint32_t c;                                    /* (the frames carried, 0..BH_CARRY) */
#endif
    uint32_t fb, drop;                             /* (rated-320, the log) blocks encoded here at bh_put (nobody took
                                                    * them), blocks dropped (taken, never finished) */
#ifdef BH_RATE
    uint32_t one, blk;                             /* (the log: blocks sent, at least one unit, and the one-unit
                                                    * blocks among them; a zero-unit block sent nothing, in neither) */
#endif
    volatile uint8_t st;
};

static inline void bh_reset(struct bt_hand *h)    /* not streaming: nothing kept */
{
    h->n = 0;
#ifdef BH_RATE
    h->c = 0;
#endif
    h->st = BH_IDLE;
    BH_SYNC();
}

static inline void bh_take(struct bt_hand *h)     /* any core: the handed-off block encoded, if one is */
{
    uint32_t u;
#ifdef BH_RATE
    uint32_t c, m, k;
    const int16_t *p;
#endif
    BH_SYNC();
    if (h->st != BH_READY)
        return;
    h->st = BH_TAKEN;
    BH_SYNC();
#ifdef BH_RATE
    c = h->c;                                      /* (once: the carry and its copy bounded by this call's own values) */
    m = BH_RATE(h->pcm + 2u * BH_CARRY, BH_FRAMES);    /* (in place; the hook's contract: m <= BH_FRAMES) */
    BH_SYNC();
    if (h->st != BH_TAKEN)                         /* dropped meanwhile (bh_put): the block, its carry and pcm are the
                                                    * next block's now; nothing written back (review 2026-12-18) */
        return;
    p = h->pcm + 2u * (BH_CARRY - c);
    k = (c + m) / BH_UNIT;                         /* 0..BH_UNITS ((BH_CARRY + BH_FRAMES) / BH_UNIT is BH_UNITS): 1 or 2
                                                    * in a steady stream, 0 when m is small (bt_rate_hw.c: a job that
                                                    * left frames, a short queue) */
    for (u = 0; u < BH_UNITS; u++)
        h->out_len[u] = u < k ? (uint16_t)BH_ENC1(p + 2u * BH_UNIT * u, h->out[u]) : 0u;
    c = c + m - k * BH_UNIT;                       /* (c + m) mod BH_UNIT: under a unit */
    bt_frames_copy(h->pcm + 2u * (BH_CARRY - c), p + 2u * BH_UNIT * k, c);   /* the rest in front of the next block */
    BH_SYNC();
    if (h->st != BH_TAKEN)                         /* (dropped during the encode: as above) */
        return;
    h->c = c;
#else
    for (u = 0; u < BH_UNITS; u++)
        h->out_len[u] = (uint16_t)BH_ENC1(h->pcm + 2u * BH_UNIT * u, h->out[u]);
#endif
    BH_SYNC();
    h->st = BH_DONE;
    BH_SYNC();
}

static inline void bh_put(struct bt_hand *h, const int32_t *pcm, uint32_t n)   /* the audio interrupt */
{
    uint32_t i;
    if (h->n == 0) {                               /* a new block: the last one out first */
        BH_SYNC();
        if (h->st == BH_READY) {
            h->fb++;
            bh_take(h);                            /* (nobody took it: here) */
        } else if (h->st == BH_TAKEN) {
            h->drop++;
#ifdef BH_RATE
            h->c = 0;
            BH_RATE_DROP();
#endif
        }
        if (h->st == BH_DONE) {
            uint32_t u = 0;
            for (i = 0; i < BH_UNITS; i++)
                if (h->out_len[i] && h->out_len[i] <= BH_UNIT_BYTES) {
                    BH_EMIT1(h->out[i], h->out_len[i]);
                    u++;
                }
#ifdef BH_RATE
            h->blk += u != 0u;
            h->one += u == 1u;
#else
            (void)u;
#endif
        }
        h->st = BH_IDLE;                           /* (sent; or taken and never finished: dropped) */
    }
    for (i = 0; i < n && h->n < BH_FRAMES; i++, h->n++) {
        int32_t l = pcm[2u * i], r = pcm[2u * i + 1u];
        h->pcm[2u * (BH_CARRY + h->n)] = (int16_t)(l < -32768 ? -32768 : l > 32767 ? 32767 : l);
        h->pcm[2u * (BH_CARRY + h->n) + 1u] = (int16_t)(r < -32768 ? -32768 : r > 32767 ? 32767 : r);
    }
    if (h->n == BH_FRAMES) {                       /* full: handed off */
        h->n = 0;
        BH_SYNC();
        h->st = BH_READY;
        BH_SYNC();
    }
}
