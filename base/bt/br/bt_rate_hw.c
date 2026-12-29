/* SPDX-License-Identifier: MPL-2.0 */
/* The chip converter's queue, one block behind (docs/superpowers/specs/2026-12-18-bt-rate-hw-src-design.md, "Where it
 * runs", "The bytes", "A dropped block"). The converter's side is the BSP's (chip/fm1_srcs.h: the job collected, its wait,
 * its end, a new stream); here is what Bluetooth does with it. Each call collects the job the last call started (its
 * frames already at the queue's tail), takes this block into the input buffer, hands back at most n frames from the queue
 * into pcm, and starts this block's job writing past what still waits. The converter may give a frame more or less than a
 * job took: the queue keeps the difference, so a call returns n or a frame either side and nothing is lost. A stream's
 * first call (after brh_reset or brh_drop) returns silence, as every call does while a job not done within BRH_WAIT_US
 * still runs, or the last one of the converter's other user (the USB input at 48 kHz): a hung converter leaves Bluetooth audio silent, never writes past its buffers.
 * A host test brings its converter: BRH_START(in, n, out, cap, hist, st), BRH_DONE(), BRH_END(cap, &n_out, &n_left, st),
 * a clock BRH_NOW() in BRH_TICKS_US a microsecond, and BRH_SPARE, where the state lives (NOINIT's spare room on the
 * device). */
#include "bt_frames.h"
#ifndef BRH_HIST_N
#define BRH_HIST_N 48u                             /* the history's halfwords (the device: chip/fm1_src.h FM1_SRC_HIST,
                                                    * the SDK's 48) */
#endif
#ifdef BRH_START                                   /* (a host test's converter: the shared code compiled here, on it) */
#define SRCS_START(s, in, n, out, room) BRH_START((in), (n), (out), (room), (s)->hist, &(s)->st)
#define SRCS_DONE BRH_DONE
#define SRCS_END BRH_END
#define SRCS_NOW BRH_NOW
#define SRCS_TICKS_US BRH_TICKS_US
#define SRCS_HIST BRH_HIST_N
#define BRH_RATIO 0u
#include "../../bsp/chip/fm1_srcs.c"
#else
#include "fm1_srcs.h"
#define BRH_RATIO FM1_SRC_RATIO(2499u, 2500u)
#endif
#define BRH_MAX 256u                               /* frames a call (the handoff's block) */
#define BRH_ROOM 264u                              /* a job's output room: its block and a few over */
#define BRH_QCAP 280u                              /* the queue: what waits (a few frames) and a job's room */
#define BRH_WAIT_US 200u                           /* a job not done this long is left running (stuck: a look a call
                                                    * after). A block (5.8 ms) apart it is done; after the audio
                                                    * interrupt was held off (a flash erase, ~18 ms) the blocks come
                                                    * back to back and a job can still run at the next call: 20 us past
                                                    * 256 reads at most (unit 1, 2026-12-20). 200 us: a hung converter,
                                                    * never a busy one */

static struct {
    int16_t in[BRH_MAX * 2u];
    int16_t q[BRH_QCAP * 2u];
    struct fm1_srcs s;                             /* the converter's stream */
    uint32_t qn, first;                            /* (brh_block's alone) */
} brh BRH_SPARE;
/* the converter's history, in the app's RAM, apart from brh (at NOINIT's top, after brh's own fields, a stopped job's
 * far writes reached the queue count and the vectors above it) */
static uint16_t brh_hist[BRH_HIST_N] __attribute__((aligned(4)));
#define brh_waits brh.s.waits                      /* (the log's: jobs not done by the next call, input frames left, jobs */
#define brh_left brh.s.left                        /* left running past BRH_WAIT_US) */
#define brh_timeouts brh.s.timeouts

void brh_reset(void)                               /* a new stream: the next call resets, once no job runs */
{
    brh.s.hist = brh_hist;
    brh.s.ratio = BRH_RATIO;
    fm1_srcs_again(&brh.s);
}
void brh_drop(void) { fm1_srcs_again(&brh.s); }    /* (bh_put's drop: the same) */
static inline uint32_t brh_q_frames(void) { return brh.qn; }

uint32_t brh_block(int16_t *pcm, uint32_t n)
{
    uint32_t k, m, r;
    const uint32_t a = brh.s.again;
    if (n > BRH_MAX)
        n = BRH_MAX;
    r = fm1_srcs_collect(&brh.s, BRH_WAIT_US, &k); /* the last block's job: its frames are at the queue's tail */
    if (r == SRCS_RUNS) {                          /* running: its input, room and history left alone, silence */
        if (brh.s.again && !a)                     /* (a drop during this call: pcm is the next block's, left alone) */
            return 0;
        bt_frames_zero(pcm, n);
        return n;
    }
    brh.qn += k;
    if (r == SRCS_NEW)                             /* a new stream (no job runs): this call's block its first */
        brh.qn = 0, brh.first = 1;
    if (brh.s.again)                               /* a drop landed during this call: pcm is the next block's now, left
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
    fm1_srcs_start(&brh.s, brh.in, n, brh.q + 2u * brh.qn, BRH_QCAP - brh.qn < BRH_ROOM ? BRH_QCAP - brh.qn : BRH_ROOM);
    return m;
}
