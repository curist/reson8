/* SPDX-License-Identifier: MPL-2.0 */
/* The chip's sample-rate converter, JL_SRC (RESON-8's local addition, 2026-12-18,
 * docs/superpowers/specs/2026-12-18-bt-rate-hw-src-design.md). One job at a time: two channels interleaved, its DMA
 * reading `in` and writing `out` while the cores run on. A stream of them, a job a block: fm1_srcs.h.
 * The register use is read from the AC79 SDK's cpu/wl82/liba/cpu.a member src.c.o (LLVM bitcode, Apache-2.0:
 * src_resample): CON0 bits 0-2 channels - 1, 3 start, 6 clear pending, 7 pending, 8-24 the phase, 26-30 the filter
 * offset; CON1 out_rate << 16 | in_rate; CON2 / CON3 the channel and sample steps in samples (in, out); the lengths in
 * frames, and when a job ends the frames left (it ends when the input is used or the output is full); FLTB the
 * history, FM1_SRC_HIST halfwords, 2-byte aligned, kept between jobs with the phase and the offset. Interrupt 58 on pending:
 * not used here (a job is collected a block later). The DMA's barriers are the BSP's (fm1_usb.h, fm1_sd_hw.h): csync
 * before the start bit, ssync at the end before the output is read (the SDK's job runs an OS call either side). */
#pragma once
#include <stdint.h>

#ifndef FM1_SRC_R                                  /* (a host test's model of the registers: bsp/tests/src_model.h) */
#define FM1_SRC_R(o) (*(volatile uint32_t *)(0x14300u + (o)))
#endif
#ifdef __PI32V2__
#define FM1_SRC_CSYNC() __asm__ volatile("csync" ::: "memory")
#define FM1_SRC_SSYNC() __asm__ volatile("ssync" ::: "memory")
#else
#define FM1_SRC_CSYNC() ((void)0)
#define FM1_SRC_SSYNC() ((void)0)
#endif
#define FM1_SRC_CON0 FM1_SRC_R(0x00u)
#define FM1_SRC_CON1 FM1_SRC_R(0x04u)
#define FM1_SRC_CON2 FM1_SRC_R(0x08u)
#define FM1_SRC_CON3 FM1_SRC_R(0x0Cu)
#define FM1_SRC_IADR FM1_SRC_R(0x10u)
#define FM1_SRC_ILEN FM1_SRC_R(0x14u)
#define FM1_SRC_OADR FM1_SRC_R(0x18u)
#define FM1_SRC_OLEN FM1_SRC_R(0x1Cu)
#define FM1_SRC_FADR FM1_SRC_R(0x20u)
#define FM1_SRC_HIST 48u                           /* the history's halfwords, the SDK's (src.h fltb_buf[24 * 2]).
                                                    * A running job given CON0 = 0 is not halted: it runs on and
                                                    * writes its history far past them (unit 1, 2026-12-20: index
                                                    * 194-214; inside bt_rate_hw.c's brh at NOINIT's top that reached
                                                    * the queue count and the vectors, the install-start
                                                    * crash). So no register is written while a job runs, as
                                                    * the SDK does: fm1_srcs.c leaves a hung job running, its
                                                    * user silent */

struct fm1_src_st { uint32_t phase, off; };        /* a stream's state between jobs (0, 0: a new stream) */

#define FM1_SRC_RATIO(out, in) ((uint32_t)(out) << 16 | (uint32_t)(in))   /* CON1: `out` frames for every `in` */

/* a job: n_in frames from in, at most out_cap frames to out, at `ratio` (FM1_SRC_RATIO); hist and st the stream's. The
 * converter idle (no job started, or the last one done): its CON0 = 0 first is no stop */
static inline void fm1_src_start(uint32_t ratio, const int16_t *in, uint32_t n_in, int16_t *out, uint32_t out_cap,
                                 uint16_t *hist, const struct fm1_src_st *st)
{
    FM1_SRC_CON0 = 0;
    FM1_SRC_FADR = (uint32_t)(uintptr_t)hist;
    FM1_SRC_CON0 = (st->off & 31u) << 26 | (st->phase & 0x1FFFFu) << 8 | 1u;   /* two channels */
    FM1_SRC_CON1 = ratio;
    FM1_SRC_CON2 = 1u << 16 | 2u;
    FM1_SRC_CON3 = 1u << 16 | 2u;
    FM1_SRC_OLEN = out_cap;
    FM1_SRC_OADR = (uint32_t)(uintptr_t)out;
    FM1_SRC_ILEN = n_in;
    FM1_SRC_IADR = (uint32_t)(uintptr_t)in;
    FM1_SRC_CON0 |= 64u;                           /* (a stale pending cleared) */
    FM1_SRC_CSYNC();                               /* in, hist and the registers written before the DMA starts (the
                                                    * caller's plain stores too: the clobber keeps them above) */
    FM1_SRC_CON0 |= 8u;
}
static inline int fm1_src_done(void) { return (FM1_SRC_CON0 & 0x80u) != 0; }
/* the job's end, once fm1_src_done: frames out, input frames left, the stream's state out; the converter stopped. The
 * lengths are read first, then CON0, as the SDK's src_resample_cbuf does (its src_resample reads CON0 first): pending
 * set, the job is over and the three describe it whichever comes first. A running job is never ended or stopped:
 * CON0 = 0 does not halt it (FM1_SRC_HIST). */
static inline void fm1_src_end(uint32_t out_cap, uint32_t *n_out, uint32_t *n_left, struct fm1_src_st *st)
{
    FM1_SRC_SSYNC();                               /* (the DMA's writes to out seen before the caller reads it) */
    *n_out = out_cap - FM1_SRC_OLEN;
    *n_left = FM1_SRC_ILEN;
    uint32_t c = FM1_SRC_CON0;
    st->phase = c >> 8 & 0x1FFFFu;
    st->off = c >> 26 & 31u;
    FM1_SRC_CON0 = c | 64u;
    FM1_SRC_CON0 = 0;
}
