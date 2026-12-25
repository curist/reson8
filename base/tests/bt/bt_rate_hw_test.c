/* SPDX-License-Identifier: MPL-2.0 */
/* Host tests of bt/br/bt_rate_hw.c, the converter's queue one block behind (design 2026-12-18-bt-rate-hw-src-design.md,
 * "Where it runs", "A dropped block"), with a fake converter: frames through one for one, except a scripted job that
 * gives one frame more (its first again) or holds its last back for the next job, and a job not done for a few reads.
 * Its clock is a tick a read, so a bound in microseconds is that many reads.
 * As the chip, a job ends when its input is used or its output full: it never writes past its room, and leaves the
 * input it did not take (n_left). A running job (started, not done) is never to be touched: a start over it (the
 * chip's CON0 = 0 first, which does not halt it: docs/reson8/92), or a write to its input, its output room or its
 * history, is counted (fk.running). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct fm1_src_st { uint32_t phase, off; };
#define FK_ROOM 0x7777                               /* (a job's output room before it writes: never a frame) */
static struct {
    const int16_t *in;
    int16_t *out;
    uint16_t *hist;
    uint32_t n, cap, busy, not_done, starts, running, extra, hold, held_on, full;
    int16_t held[2], snap[2u * 256u];
} fk;
static void fk_touched(void)                        /* (a running job's input, room or history written: counted once) */
{
    uint32_t i;
    int t = 0;
    if (!fk.busy || !fk.not_done)
        return;
    t = memcmp(fk.snap, fk.in, 4u * fk.n) != 0 || fk.hist[0] != (uint16_t)fk.starts;
    for (i = 0; i < 2u * fk.cap; i++)
        t |= fk.out[i] != FK_ROOM;
    if (t)
        fk.running++, memcpy(fk.snap, fk.in, 4u * fk.n), fk.hist[0] = (uint16_t)fk.starts;
}
static void fk_start(const int16_t *in, uint32_t n, int16_t *out, uint32_t cap, uint16_t *hist)
{
    uint32_t i;
    fk.running += fk.busy && fk.not_done;           /* (the chip's start writes CON0 = 0 first: a stop) */
    fk.in = in, fk.n = n, fk.out = out, fk.cap = cap, fk.hist = hist, fk.busy = 1, fk.starts++;
    memcpy(fk.snap, in, 4u * n);
    for (i = 0; i < 2u * cap; i++)
        out[i] = FK_ROOM;
    hist[0] = (uint16_t)fk.starts;                  /* (the job's history, as the chip writes it) */
}
void brh_drop(void);
static uint32_t fk_drop_in_done;                    /* (core 0's drop landing while the call waits for its job) */
static int fk_done(void)
{
    if (fk_drop_in_done)
        fk_drop_in_done = 0, brh_drop();
    fk_touched();
    return fk.not_done ? (fk.not_done--, 0) : 1;
}
static int fk_put(uint32_t *k, int16_t l, int16_t r)   /* a frame out, if the job's room has it (never past cap) */
{
    if (*k >= fk.cap)
        return 0;
    fk.out[2u * *k] = l, fk.out[2u * *k + 1u] = r, ++*k;
    return 1;
}
static void fk_end(uint32_t *n_out, uint32_t *n_left)   /* as the chip: a job ends when its input is used or its
                                                         * output full, the input not taken left */
{
    uint32_t k = 0, i;
    fk_touched();
    if (fk.held_on && fk_put(&k, fk.held[0], fk.held[1]))
        fk.held_on = 0;
    if (fk.extra && fk.n)                               /* (one frame more: the first again, ahead of the input) */
        fk_put(&k, fk.in[0], fk.in[1]);
    for (i = 0; i < fk.n; i++) {
        if (fk.hold && i == fk.n - 1u) {
            fk.held[0] = fk.in[2u * i], fk.held[1] = fk.in[2u * i + 1u], fk.held_on = 1;
            continue;
        }
        if (!fk_put(&k, fk.in[2u * i], fk.in[2u * i + 1u]))
            break;
    }
    fk.full += i < fk.n;                                /* (the queue gave less room than the job's output) */
    fk.extra = fk.hold = 0;
    *n_out = k, *n_left = fk.n - i, fk.busy = 0;
}
#define BRH_START(in, n, out, cap, hist, st) ((void)(st), fk_start((in), (n), (out), (cap), (hist)))
#define BRH_DONE() fk_done()
#define BRH_END(cap, n_out, n_left, st) ((void)(cap), (void)(st), fk_end((n_out), (n_left)))
static uint32_t fk_clock;                           /* (one tick a read: BRH_WAIT_US reads before a job is given up) */
#define BRH_NOW() (fk_clock++)
#define BRH_TICKS_US 1u
#define BRH_SPARE
#include "../../bt/br/bt_rate_hw.c"

#define N 256u
#define V(x) ((int16_t)(((x) & 0x3FFF) + 1))           /* frame x as a sample: never 0 (silence is 0) */
static int16_t pcm[2u * N];
static int32_t next_in, next_out;            /* frame numbers: in, and the next expected out (-1 before the first) */
static uint32_t silent, bad, max_out;
static uint32_t full_ok;                       /* (jobs a case lets fill their room: 0 but in frames_left) */
static void fill(uint32_t n)                   /* one block of numbered frames (L = number, R = -number) */
{
    for (uint32_t i = 0; i < n; i++)
        pcm[2u * i] = V(next_in), pcm[2u * i + 1u] = (int16_t)-V(next_in), next_in++;
}
static uint32_t run(uint32_t n)
{
    uint32_t i, m;
    fill(n);
    m = brh_block(pcm, n);
    if (m > max_out)
        max_out = m;
    for (i = 0; i < m; i++) {
        if (pcm[2u * i] == 0 && pcm[2u * i + 1u] == 0 && next_out < 0) {
            silent++;
            continue;
        }
        if (next_out < 0)
            next_out = 0;
        if (pcm[2u * i] != V(next_out) || pcm[2u * i + 1u] != (int16_t)-V(next_out))
            bad++, next_out = (next_out & ~0x3FFF) | (pcm[2u * i] - 1);   /* (counted once, then on from the frame seen) */
        next_out++;
    }
    return m;
}
static void fresh(void)
{
    memset(&fk, 0, sizeof fk);
    brh_reset();
    next_in = 0, next_out = -1, silent = bad = max_out = full_ok = 0;
}
static int quiet(void)                         /* one call: a whole block of silence back, the block's frames lost */
{
    uint32_t i, m;
    int q;
    fill(N);
    m = brh_block(pcm, N);
    q = m == N;
    for (i = 0; i < 2u * m; i++)
        q &= pcm[i] == 0;
    return q;
}
static int check(const char *name, int ok)    /* (and no job's output outgrew the room the queue gave it, and no
                                                * running job was touched) */
{
    ok = ok && fk.full == full_ok && fk.running == 0u;
    printf("%-16s %s\n", name, ok ? "ok" : "FAIL");
    return !ok;
}
int main(void)
{
    int fail = 0;
    uint32_t i;

    fresh();                                   /* identity: silence first, then every frame once, in order */
    for (i = 0; i < 1000u; i++)
        run(N);
    fail |= check("identity", silent == N && bad == 0 && max_out <= N && next_out == (int32_t)(999u * N));

    fresh();                                   /* a job one frame over: queued, handed on later, in order */
    for (i = 0; i < 20u; i++) {
        if (i == 5u)
            fk.extra = 1;
        run(N);
    }
    fail |= check("surplus_queued", bad == 1 && max_out <= N && brh_q_frames() == 1u);

    fresh();                                   /* a job one frame short: its frame comes with the next */
    for (i = 0; i < 20u; i++) {
        if (i == 5u)
            fk.hold = 1;
        run(N);
    }
    fail |= check("short_job", bad == 0 && max_out <= N && next_out == (int32_t)(19u * N - 1u));

    fresh();                                   /* a job not done at the next call: waited for, counted, intact */
    brh_waits = 0;
    for (i = 0; i < 20u; i++) {
        if (i == 7u)
            fk.not_done = 3;
        run(N);
    }
    fail |= check("late_job_waits", brh_waits == 1u && bad == 0 && next_out == (int32_t)(19u * N));

    fresh();                                   /* a job late by most of the bound (blocks back to back after the
                                                * audio interrupt was held off): waited out, never stopped */
    brh_timeouts = 0;
    for (i = 0; i < 20u; i++) {
        if (i == 7u)
            fk.not_done = BRH_WAIT_US - 10u;
        run(N);
    }
    fail |= check("late_job_no_stop", brh_timeouts == 0u && bad == 0 &&
                                          next_out == (int32_t)(19u * N));

    fresh();                                   /* a job not done within BRH_WAIT_US: given up within it, left
                                                * running, silence */
    brh_timeouts = 0;
    for (i = 0; i < 6u; i++)
        run(N);
    {
        uint32_t starts = fk.starts;
        int q;
        fk.not_done = 10u * BRH_WAIT_US;
        q = quiet();
        fail |= check("timeout_silence", brh_timeouts == 1u && fk.starts == starts && q &&
                                             fk.not_done + BRH_WAIT_US + 4u >= 10u * BRH_WAIT_US);   /* (gave up within
                                                                                          * BRH_WAIT_US reads and a few) */
    }

    fresh();                                   /* a job late past the bound, done three calls later: silence, a look a
                                                * call, nothing started or copied; then a new stream from that call's
                                                * block (silence, then its frames on) */
    brh_timeouts = 0;
    for (i = 0; i < 6u; i++)
        run(N);
    {
        uint32_t starts = fk.starts;
        int q, ok;
        int32_t from;
        fk.not_done = 10u * BRH_WAIT_US;
        q = quiet();
        fk.not_done = 2;
        q &= quiet();
        ok = fk.not_done == 1u;                /* (one look, no second wait) */
        q &= quiet();
        ok &= fk.starts == starts && brh_timeouts == 1u;
        from = next_in;
        q &= quiet();                          /* done: ended, its frames dropped, this block the stream's first */
        ok &= fk.starts == starts + 1u;
        next_out = from, bad = 0;
        for (i = 0; i < 5u; i++)
            run(N);
        fail |= check("late_past_bound", q && ok && bad == 0 && brh_timeouts == 1u && next_out == from + (int32_t)(5u * N));
    }

    fresh();                                   /* a job never done: silence every call, never stopped or restarted */
    brh_timeouts = 0;
    for (i = 0; i < 6u; i++)
        run(N);
    {
        uint32_t starts = fk.starts;
        int q = 1;
        fk.not_done = 1000000u;
        for (i = 0; i < 50u; i++)
            q &= quiet();
        fail |= check("never_done", q && fk.starts == starts && brh_timeouts == 1u &&
                                        fk.not_done + BRH_WAIT_US + 4u + 49u >= 1000000u);
    }

    fresh();                                   /* a drop while the call waits: pcm untouched, nothing handed back */
    for (i = 0; i < 6u; i++)
        run(N);
    {
        uint32_t m;
        int same = 1;
        fk.not_done = 2;
        fk_drop_in_done = 1;
        fill(N);
        int16_t before[2u * N];
        memcpy(before, pcm, sizeof before);
        m = brh_block(pcm, N);
        same = memcmp(before, pcm, sizeof before) == 0;
        fail |= check("drop_during_call", m == 0u && same);
    }

    fresh();                                   /* a drop: the next call waits the job out and ends it, silence, then
                                                * on from its block */
    for (i = 0; i < 10u; i++)
        run(N);
    brh_drop();
    fk.not_done = 5;
    {
        int32_t from = next_in;
        int q = quiet();
        next_out = from;                       /* the frames from the dropped call's own block on */
        bad = 0;
        for (i = 0; i < 5u; i++)
            run(N);
        fail |= check("drop_resets", q && bad == 0);
    }

    fresh();                                   /* a drop with the job running past the bound: silence until it is
                                                * done, then the reset, silence, and on from that call's block */
    brh_timeouts = 0;
    for (i = 0; i < 10u; i++)
        run(N);
    brh_drop();
    fk.not_done = 1000000u;
    {
        uint32_t starts = fk.starts;
        int32_t from;
        int q = quiet() & quiet() & quiet();
        int ok = fk.starts == starts;
        fk.not_done = 0;
        from = next_in;
        q &= quiet();
        ok &= fk.starts == starts + 1u;
        next_out = from, bad = 0;
        for (i = 0; i < 5u; i++)
            run(N);
        fail |= check("drop_running", q && ok && bad == 0 && brh_timeouts == 1u);
    }

    fresh();                                   /* a new stream with a job out, still running: waited out, ended,
                                                * silence first */
    for (i = 0; i < 4u; i++)
        run(N);
    {
        fk.not_done = 5;
        brh_reset();
        next_out = -1, silent = 0, bad = 0;
        int32_t from = next_in;
        run(N);
        int ok = silent == N;
        next_out = from, bad = 0;
        for (i = 0; i < 3u; i++)
            run(N);
        fail |= check("reset_mid_job", ok && bad == 0);
    }

    fresh();                                   /* a new stream with a job running past the bound: the reset waits for
                                                * it, silence until it is done, then silence first and on from that
                                                * call's block */
    brh_timeouts = 0;
    for (i = 0; i < 4u; i++)
        run(N);
    {
        uint32_t starts = fk.starts;
        int32_t from;
        int q, ok;
        fk.not_done = 1000000u;
        brh_reset();
        ok = fk.starts == starts;
        q = quiet() & quiet();
        ok &= fk.starts == starts;
        fk.not_done = 0;
        from = next_in;
        q &= quiet();
        ok &= fk.starts == starts + 1u;
        next_out = from, bad = 0;
        for (i = 0; i < 3u; i++)
            run(N);
        fail |= check("reset_running", q && ok && bad == 0 && brh_timeouts == 1u);
    }

    fresh();                                   /* a job one frame over, every block: the queue grows a frame a
                                                * block until a job's output fills its room; then the input it
                                                * did not take is left, counted, and skipped (design "The bytes":
                                                * left frames are lost and should be 0), never sent twice */
    brh_left = 0;
    {
        static int32_t seen[64u * N];
        uint32_t ns = 0, m, dups = 0, skips = 0, back = 0;
        for (i = 0; i < 44u; i++) {
            if (i >= 1u && i <= 40u)
                fk.extra = 1;                  /* (the job this call ends: jobs 0..39, full from job 24, room 256) */
            fill(N);
            m = brh_block(pcm, N);
            for (uint32_t j = 0; j < m; j++)
                if (pcm[2u * j] || pcm[2u * j + 1u])
                    seen[ns++] = pcm[2u * j] - 1;
        }
        for (i = 1; i < ns; i++) {
            if (seen[i] == seen[i - 1u])
                dups++;
            else if (seen[i] < seen[i - 1u])
                back++;
            else
                skips += (uint32_t)(seen[i] - seen[i - 1u] - 1);
        }
        printf("frames_left: left %u skips %u dups %u back %u full %u\n", (unsigned)brh_left, (unsigned)skips,
               (unsigned)dups, (unsigned)back, (unsigned)fk.full);
        full_ok = brh_left;
        fail |= check("frames_left", brh_left == 16u && skips == brh_left && dups == 40u && back == 0u && seen[0] == 0);
    }

    printf(fail ? "BT RATE HW TEST FAILED\n" : "bt rate hw test passed\n");
    return fail;
}
