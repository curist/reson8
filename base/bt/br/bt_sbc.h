/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* The SBC encoder the A2DP stream sends (bt_acl.c): AOSP's (Android's Bluedroid, bt/sbc/, Apache-2.0, Broadcom 1999-2012)
 * behind this interface, set as the FM-1 configures the stream: 44.1 / 48 kHz, 16 blocks, 8 subbands, joint stereo or
 * stereo, loudness. Our own encoder of before wrote frames no decoder takes (2026-10-20: libsbc refused every one: the
 * header's codes, no CRC, the quantisation); AOSP's decodes clean with libsbc (two tones back at 0.1 %, -57 dB between
 * the channels) and with AOSP's own decoder (tests/bt_sbc_test.c). */
#ifndef BT_SBC_H
#define BT_SBC_H
#include <stdint.h>
#include "sbc/sbc_encoder.h"

#define BT_SBC_SUBBANDS 8
#define BT_SBC_BLOCKS 16
#define BT_SBC_CHANNELS 2
#define BT_SBC_SAMPLES_PER_FRAME (BT_SBC_BLOCKS * BT_SBC_SUBBANDS)  /* 128 stereo frames */

struct bt_sbc_ctx {
    SBC_ENC_PARAMS p;
};

/* the encoder set: sample rate 44100 or 48000, bitpool 2..53 (the stream's agreed maximum), joint stereo or stereo,
 * the bits given out by SNR or by loudness: as SET_CONFIGURATION agreed */
void bt_sbc_init(struct bt_sbc_ctx *ctx, uint32_t sample_rate, uint8_t bitpool, uint8_t joint_stereo, uint8_t snr);
/* one frame from 128 stereo samples (16-bit, L R interleaved) into out -> its bytes */
uint32_t bt_sbc_encode(struct bt_sbc_ctx *ctx, const int16_t *pcm, uint8_t *out);
/* a frame's length for this bitpool (44.1 / 48 kHz, 16 blocks, 8 subbands) */
uint32_t bt_sbc_frame_len(uint8_t bitpool, uint8_t joint_stereo);

/* RESON-8's rate converter (bt_rate_block.c): the I2S clock to the stream's 44,100, 2499 of 2500 frames (the chip's
 * converter on the device, upstream's bt_rate.c on the host) */
void bt_rate_reset(void);                          /* a new stream: the converter from silence */
uint32_t bt_rate_block(int16_t *pcm, uint32_t n);  /* n stereo frames resampled in place -> at most n frames out (the
                                                     * host: n or n - 1; the device: a block behind, the rest queued) */
void bt_rate_drop(void);                           /* a taken block dropped (bt_handoff.h): the next call resets */
#ifdef __PI32V2__
struct fm1_srcs;
const struct fm1_srcs *bt_rate_stream(void);       /* the converter's stream (chip/fm1_srcs.h), for the log's aud enc0: its
                                                    * waits, left and timeouts, only added to, read there as differences */
#endif
#ifdef __PI32V2__                                  /* the chip's converter (bt_rate_hw.c): a block behind, half its history
                                                    * (24 frames, an estimate: not measured) and the queue's mean (1) */
#define BT_RATE_LAG (256u + 24u + 1u)
#else
#define BT_RATE_LAG 6u                             /* the filter's delay in frames (~5.5 rounded; the design's latency) */
#endif

/* NOINIT's spare room (plat.h's PLAT_SPARE; the same section, repeated because neither this unit nor the Bluetooth host
 * tests include plat.h): outside the SRAM budget, zeroed at boot as .bss */
#ifdef __PI32V2__
#define BT_SPARE __attribute__((section(".spare")))
#else
#define BT_SPARE
#endif

#endif
