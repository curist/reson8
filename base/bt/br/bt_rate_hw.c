/* SPDX-License-Identifier: MPL-2.0 */
/* The chip converter's queue, one block behind (docs/superpowers/specs/2026-12-18-bt-rate-hw-src-design.md, "Where it
 * runs", "The bytes", "A dropped block"). Each call ends the job the last call started (its frames already at the
 * queue's tail), takes this block into the input buffer, hands back at most n frames from the queue into pcm, and
 * starts this block's job writing past what still waits. The converter may give a frame more or less than a job took:
 * the queue keeps the difference, so a call returns n or a frame either side and nothing is lost. A stream's first
 * call (after brh_reset or brh_drop: a flag, the reset itself here once no job runs) returns silence.
 * The includer gives the converter: BRH_START(in, n, out, cap, hist, st), BRH_DONE(), BRH_END(cap, &n_out, &n_left,
 * st) (chip/fm1_src.h on the device, a fake in tests/bt/bt_rate_hw_test.c), a clock BRH_NOW() in BRH_TICKS_US a
 * microsecond, and BRH_SPARE, where the state lives (NOINIT's spare room on the device).
 * A running job is never stopped, restarted, or its input, room or history written: CON0 = 0 does not halt it, the
 * job runs on and its history pointer far past the halfwords a job needs (unit 1, 2026-12-20, docs/reson8/92). One
 * not done within BRH_WAIT_US is left running: silence until it is done, then a new stream. A hung converter leaves
 * Bluetooth audio silent, never writes past its buffers. */
#include "bt_frames.h"
#define BRH_MAX 256u                               /* frames a call (the handoff's block) */
#define BRH_ROOM 264u                              /* a job's output room: its block and a few over */
#define BRH_QCAP 280u                              /* the queue: what waits (a few frames) and a job's room */
#ifndef BRH_HIST_N
#define BRH_HIST_N 48u                             /* the history's halfwords (the device: chip/fm1_src.h FM1_SRC_HIST,
                                                    * the SDK's 48) */
#endif
#define BRH_WAIT_US 200u                           /* a job not done this long is left running (stuck: a look a call
                                                    * after). A block (5.8 ms) apart it is done; after the audio
                                                    * interrupt was held off (a flash erase, ~18 ms) the blocks come
                                                    * back to back and a job can still run at the next call: 20 us past
                                                    * 256 reads at most (unit 1, 2026-12-20). 200 us: a hung converter,
                                                    * never a busy one */

static struct {
    int16_t in[BRH_MAX * 2u];
    int16_t q[BRH_QCAP * 2u];
    struct fm1_src_st st;
    uint32_t qn, room, busy, stuck, first;         /* (brh_block's alone) */
    volatile uint32_t again;                       /* (a reset asked: set by brh_reset and brh_drop, either core;
                                                    * cleared by brh_block's reset) */
} brh BRH_SPARE;
/* the converter's history, in the app's RAM, apart from brh (at NOINIT's top, after brh's own fields, a stopped job's
 * far writes reached the queue count and the vectors above it: docs/reson8/92) */
static uint16_t brh_hist[BRH_HIST_N] __attribute__((aligned(4)));
volatile uint32_t brh_waits, brh_left, brh_timeouts;   /* (the log: jobs not done by the next call, input frames
                                                    * left, jobs left running past BRH_WAIT_US; only added to, on
                                                    * either core: the log reads differences, never clears) */

static int brh_wait(void)                          /* 1: the job is done, at once or within BRH_WAIT_US */
{
    uint32_t t0;
    if (BRH_DONE())
        return 1;
    t0 = BRH_NOW();
    while (!BRH_DONE())
        if (BRH_NOW() - t0 >= BRH_WAIT_US * BRH_TICKS_US)
            return BRH_DONE();
    return 1;
}
void brh_reset(void) { brh.again = 1; }            /* a new stream: the next call resets, once no job runs */
void brh_drop(void) { brh.again = 1; }             /* (bh_put's drop: the same) */
static inline uint32_t brh_q_frames(void) { return brh.qn; }

uint32_t brh_block(int16_t *pcm, uint32_t n)
{
    uint32_t i, k, left, m, a = brh.again;
    if (n > BRH_MAX)
        n = BRH_MAX;
    if (brh.busy) {                                /* the last block's job: its frames are at the queue's tail */
        if (!brh.stuck) {
            if (!BRH_DONE())
                brh_waits++;
            if (!brh_wait())
                brh_timeouts++, brh.stuck = 1;     /* (left running) */
        }
        if (brh.stuck && !BRH_DONE()) {            /* running: its input, room and history left alone, silence */
            if (brh.again && !a)                   /* (a drop during this call: pcm is the next block's, left alone) */
                return 0;
            bt_frames_zero(pcm, n);
            return n;
        }
        BRH_END(brh.room, &k, &left, &brh.st);     /* (done: the converter idle) */
        brh.busy = 0;
        if (brh.stuck)                             /* (its frames a block or more late: dropped, a new stream) */
            a = 1;
        else {
            brh_left += left;
            brh.qn += k <= brh.room ? k : brh.room;
        }
    }
    if (a) {                                       /* a new stream (no job runs): this call's block its first */
        for (i = 0; i < BRH_HIST_N; i++)
            brh_hist[i] = 0;
        brh.st.phase = brh.st.off = 0;
        brh.qn = brh.stuck = brh.again = 0;
        brh.first = 1;
    }
    if (brh.again)                                 /* a drop landed during this call: pcm is the next block's now, left
                                                    * alone (the next call resets) */
        return 0;
    bt_frames_copy(brh.in, pcm, n);
    if (brh.first) {                               /* a stream's first block: silence */
        brh.first = 0;
        bt_frames_zero(pcm, n);
        m = n;
    } else {
        m = brh.qn < n ? brh.qn : n;
        bt_frames_copy(pcm, brh.q, m);
        bt_frames_copy(brh.q, brh.q + 2u * m, brh.qn - m);
        brh.qn -= m;
    }
    brh.room = BRH_QCAP - brh.qn < BRH_ROOM ? BRH_QCAP - brh.qn : BRH_ROOM;
    BRH_START(brh.in, n, brh.q + 2u * brh.qn, brh.room, brh_hist, &brh.st);
    brh.busy = 1;
    return m;
}
