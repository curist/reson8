/* SPDX-License-Identifier: MPL-2.0 */
/* (rated-320, 2026-11-04) the audio interrupt's time, piece by piece, and the radio's interrupts against it, in
 * fm1_ticks() (24 MHz): kept in RAM by the interrupts, read and cleared by the log (fm1_remote.py log: "aud" lines), so
 * a reading costs the audio nothing while it plays. render_block's pieces: app_render, uac_mix, the Bluetooth feed and
 * the zeroing after it, the whole; IRQ 40 (BR/EDR, priority 5 over audio's 3): all of it, the part inside
 * render_block, its slowest; the clock latch's waits; the last block the DMA overtook (its whole, app, the radio in
 * it). Firmware only (the unity build). */
#pragma once
#include <stdint.h>
#define FM1B_APROF 1
struct fm1b_aprof {
    uint32_t blocks, all_sum, all_max, app_sum, app_max, mix_sum, mix_max, feed_sum, feed_max;
    uint32_t i40_n, i40_sum, i40_max, i40_in, i40_in_sum, blk_i40;
    uint32_t latch_n, latch_sum, latch_max;
    uint32_t late_n, late_all, late_app, late_i40, all_last, app_last;
    volatile uint32_t in_audio;                    /* (render_block running: IRQ 40 inside it) */
};
static struct fm1b_aprof fm1b_ap;
#define AP_ADD(s, m, d) do { uint32_t d_ = (d); fm1b_ap.s += d_; if (d_ > fm1b_ap.m) fm1b_ap.m = d_; } while (0)
