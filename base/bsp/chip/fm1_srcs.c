/* SPDX-License-Identifier: MPL-2.0 */
/* The chip's rate converter, a job a block (fm1_srcs.h). In one unit of a build (device/unity.c). A host test includes it
 * with a converter of its own: SRCS_START(s, in, n, out, room), SRCS_DONE(), SRCS_END(room, n_out, n_left, st), and a
 * clock SRCS_NOW() of SRCS_TICKS_US a microsecond */
#include "fm1_srcs.h"
#ifndef SRCS_START
#include "fm1_time.h"
#define SRCS_START(s, in, n, out, room) fm1_src_start((s)->ratio, (in), (n), (out), (room), (s)->hist, &(s)->st)
#define SRCS_DONE() fm1_src_done()
#define SRCS_END(room, n_out, n_left, st) fm1_src_end((room), (n_out), (n_left), (st))
#ifndef SRCS_NOW
#define SRCS_NOW() fm1_ticks()
#endif
#define SRCS_TICKS_US FM1_TICKS_PER_US
#endif
#ifndef SRCS_HIST
#define SRCS_HIST FM1_SRC_HIST
#endif

struct fm1_srcs *volatile fm1_srcs_job;
int fm1_srcs_ready(const struct fm1_srcs *s)
{
    const struct fm1_srcs *const j = fm1_srcs_job;
    return !j || (j != s && SRCS_DONE());
}
static int srcs_wait(uint32_t us)                  /* 1: the job is done, at once or within us */
{
    uint32_t t0;
    if (SRCS_DONE())
        return 1;
    t0 = SRCS_NOW();
    while (!SRCS_DONE())
        if (SRCS_NOW() - t0 >= us * SRCS_TICKS_US)
            return SRCS_DONE();
    return 1;
}
uint32_t fm1_srcs_collect(struct fm1_srcs *s, uint32_t wait_us, uint32_t *n)
{
    uint32_t i, k, left, a = s->again;
    *n = 0;
    if (fm1_srcs_job && fm1_srcs_job != s) {       /* another user's last job: dropped once it is done */
        struct fm1_src_st st;
        if (!SRCS_DONE())
            return SRCS_RUNS;
        SRCS_END(0u, &k, &left, &st);
        fm1_srcs_job = 0;
    }
    if (s->busy && fm1_srcs_job != s)              /* (and ours, by them) */
        s->busy = s->stuck = 0, a = 1;
    if (s->busy) {
        if (!wait_us && !SRCS_DONE())
            return SRCS_RUNS;
        if (!s->stuck) {
            if (!SRCS_DONE())
                s->waits++;
            if (!srcs_wait(wait_us))
                s->timeouts++, s->stuck = 1;       /* (left running) */
        }
        if (s->stuck && !SRCS_DONE())
            return SRCS_RUNS;
        SRCS_END(s->room, &k, &left, &s->st);      /* (done: the converter idle) */
        s->busy = 0;
        fm1_srcs_job = 0;
        if (s->stuck)                              /* (its frames a block or more late: dropped, a new stream) */
            a = 1;
        else {
            s->left += left;
            *n = k <= s->room ? k : s->room;
        }
    }
    if (!a)
        return SRCS_ON;
    for (i = 0; i < SRCS_HIST; i++)                /* (no job runs) */
        s->hist[i] = 0;
    s->st.phase = s->st.off = 0;
    s->stuck = s->again = 0;
    *n = 0;
    return SRCS_NEW;
}
void fm1_srcs_start(struct fm1_srcs *s, const int16_t *in, uint32_t n, int16_t *out, uint32_t room)
{
    s->room = room;
    SRCS_START(s, in, n, out, room);
    s->busy = 1;
    fm1_srcs_job = s;
}
