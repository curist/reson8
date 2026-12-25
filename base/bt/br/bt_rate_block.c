/* SPDX-License-Identifier: MPL-2.0 */
/* RESON-8's Bluetooth rate converter block (docs/superpowers/specs/2026-12-16-bt-true-rate-design.md, and on the device
 * 2026-12-18-bt-rate-hw-src-design.md): the I2S clock is 24 MHz / 544 = 44,117.647 Hz and the A2DP stream 44,100, 2499
 * of 2500 frames. Built beside the encoder it feeds (bt_sbc.c's -O2 unit); the frames short of an SBC unit are carried
 * by bt_handoff.h (BH_RATE, "The carry"). On the device the chip's converter does it a block behind (bt_rate_hw.c on
 * chip/fm1_src.h: no CPU work in the conversion). On the host upstream's kernel does it in place (bt_rate.c, fm1-base
 * fe97483, the next tap row read directly: bt_rate_step reads BR_TAPS[s->step + 1u]), the tests' reference. */
#include "bt_sbc.h"                                /* BT_SPARE, the two declarations (guarded: bt_sbc.c has it already) */
#ifdef __PI32V2__                                  /* the device: the chip's converter, a block behind (design 2026-12-18) */
#include "fm1_src.h"
#include "fm1_time.h"
#define BRH_START(in, n, out, cap, hist, st) fm1_src_start((in), (n), (out), (cap), (hist), (st))
#define BRH_DONE() fm1_src_done()
#define BRH_END(cap, n_out, n_left, st) fm1_src_end((cap), (n_out), (n_left), (st))
#define BRH_NOW() fm1_ticks()
#define BRH_TICKS_US FM1_TICKS_PER_US
#define BRH_HIST_N FM1_SRC_HIST
#define BRH_SPARE BT_SPARE                         /* NOINIT's spare room, beside ba_hand (design, "The bytes") */
#include "bt_rate_hw.c"
void bt_rate_reset(void) { brh_reset(); }
void bt_rate_drop(void) { brh_drop(); }
uint32_t bt_rate_block(int16_t *pcm, uint32_t n) { return brh_block(pcm, n); }
#else                                              /* the host: upstream's kernel (the tests' reference) */
#include "bt_rate.c"                               /* upstream's kernel, one line fixed: the next tap row read directly
                                                    * (fm1-base fe97483) */
#define BRB_S struct bt_rate                       /* (the kernel this file drives: Task 5's spike maps K2 here) */
#define BRB_INIT bt_rate_init
#define BRB_PUT bt_rate_put
static BRB_S bt_rate_s BT_SPARE;                   /* NOINIT's spare room, beside ba_hand (design, "Where the bytes go") */
void bt_rate_reset(void) { BRB_INIT(&bt_rate_s); }
uint32_t bt_rate_block(int16_t *pcm, uint32_t n)  /* in place: frame k out is written after frame i >= k is read */
{
    uint32_t i, k = 0;
    for (i = 0; i < n; i++)
        k += (uint32_t)BRB_PUT(&bt_rate_s, pcm[2u * i], pcm[2u * i + 1u], pcm + 2u * k);
    return k;
}
void bt_rate_drop(void) {}
#endif
