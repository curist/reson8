/* SPDX-License-Identifier: MPL-2.0 */
/* A stream through the chip's rate converter (fm1_src.h), a job a block: the last block's job is collected when the next
 * block comes, so the conversion takes no CPU and the output is a block behind. RESON-8's local addition, taken out of
 * its Bluetooth rate converter (bt/br/bt_rate_hw.c, docs/superpowers/specs/2026-12-18-bt-rate-hw-src-design.md); one
 * compiled copy, fm1_srcs.c. Two users: Bluetooth audio (2499:2500, bt_rate_hw.c) and the USB input at 48 kHz (160:147,
 * uac_two.h), each a struct of its own. What it takes care of: the bounded wait for a job, one left running, the frames really
 * written, the phase, offset and history between jobs, and a new stream. The buffers and what is done with the frames
 * are the user's.
 * The rule of it all: a running job is never stopped, restarted, or its input, room or history written. CON0 = 0 does not
 * halt it, the job runs on and its history pointer far past the halfwords a job needs (seen on a unit). So one not done in
 * time is left running and the user makes silence until it is done; then a new stream.
 * One converter: only one user plays at a time (the app lends its audio block to one or the other: AUDIO TO), and the two
 * never call at once. But a job outlives its stream, running or done and never collected. So whoever collects next first
 * deals with a job of another's: running, it is left alone (SRCS_RUNS); done, it is dropped, and its owner begins a new
 * stream when it comes back. fm1_srcs_job is whose job is out. */
#pragma once
#include <stdint.h>
#ifndef SRCS_START                                 /* (a host test brings its own converter: fm1_srcs.c) */
#include "fm1_src.h"
#endif

struct fm1_srcs {
    uint16_t *hist;                                /* the history, FM1_SRC_HIST halfwords, 4-aligned: the user's, set with
                                                    * ratio before the first call. Apart from this struct and from
                                                    * anything a stopped job's far writes must not reach */
    uint32_t ratio;                                /* frames out << 16 | frames in */
    struct fm1_src_st st;
    uint32_t room, busy, stuck;                    /* the job out: its output's frames; there is one; left running */
    volatile uint32_t again;                       /* a new stream asked (fm1_srcs_again, any context; cleared by the
                                                    * collect that begins it) */
    volatile uint32_t waits, left, timeouts;       /* for a log: jobs not done when collected, input frames left, jobs left
                                                    * running past the wait. Only added to: read as differences */
};
enum { SRCS_RUNS,                                  /* a job still runs: leave every buffer alone */
       SRCS_ON,                                    /* the converter is idle, *n frames of the last job in its room */
       SRCS_NEW };                                 /* idle, a new stream from here: no frames, state and history zero */
/* what the last job gave (above); a job not done is waited for, wait_us at most, then left running (its frames, late,
 * are dropped). wait_us 0, for a user that looks often: SRCS_RUNS at once, as often as it takes, and the frames whole */
uint32_t fm1_srcs_collect(struct fm1_srcs *s, uint32_t wait_us, uint32_t *n);
/* the next job, after a collect that did not say SRCS_RUNS: n frames from in, at most room to out */
extern struct fm1_srcs *volatile fm1_srcs_job;     /* whose job is out, running or not collected yet (0: none) */
int fm1_srcs_ready(const struct fm1_srcs *s);      /* 1: no job of s is out, and no other's runs (nothing is touched) */
void fm1_srcs_start(struct fm1_srcs *s, const int16_t *in, uint32_t n, int16_t *out, uint32_t room);
static inline void fm1_srcs_again(struct fm1_srcs *s) { s->again = 1; }   /* the next collect begins a new stream */
