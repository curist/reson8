/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal */
/* USB audio around one render block (main_fm1.c render_block; tests/uac_mix_test.c), in this order:
 *   1. the USB recording (usb_audio_in: uac_tap) takes the app's render alone, so recording the FM-1 never records
 *      the computer's own playback;
 *   2. the computer's audio (usb_audio_out: uac_play) is added for the speaker and headphones, at plat_usb_play_gain's
 *      level times MASTER's (the square of its position). uac_play runs at level 0 too: it still reads the ring, so its
 *      rate tracking stays locked and turning it up again starts in step;
 *   3. with USB AUDIO full (plat_usb_audio_full; the render came at 4096), MASTER for the speaker after the tap, over
 *      both: the computer's audio was added at plat_usb_play_gain's level alone, MASTER here, slid across the block
 *      from the last block's.
 * The Bluetooth feed's block is rendered at unity only when plat_bt_audio_full is on (uac_render_gain: the destination
 * that can use the setting decides); otherwise it renders at MASTER's gain like the speaker does. uac_bt_block mixes it
 * without the speaker stage, and the unstreamed local recovery (uac_bt_local) applies MASTER flat only to a unity block:
 * a follows-volume block already carries it.
 * The includer has uac_tap and uac_play (bsp/chip/usb.c) when FELUCCA_UAC / FELUCCA_UAC_OUT are on. */
#ifndef FM1B_UAC_MIX_H
#define FM1B_UAC_MIX_H
#include <stdint.h>

/* the speaker's own MASTER gain the last block it applied to used (-1: none yet): the slide's starting point */
static float uac_master_last = -1.0f;
static inline void uac_master_note(uint32_t gain) { uac_master_last = (float)gain * (1.0f / 4096.0f); }

/* The render's gain for one block: the destination that can use the setting decides. With the Bluetooth feed on
 * (bt_feed), its mode (bt_full) chooses and USB's bit is ignored; otherwise USB's (usb_full) does. A full-level
 * destination renders at unity (4096); only the local output gets MASTER after the tap. A follows-volume one renders
 * at MASTER's gain. Called once per app_render, not for a silent block while the radio calibrates. */
static inline uint32_t uac_render_gain(int bt_feed, int bt_full, int usb_full, uint32_t gain)
{
    const int full = bt_feed ? bt_full : usb_full;
#ifdef APP_GAIN_REBASE
    /* A full-level render left the app's glide at unity: never feed its decay to Bluetooth, even on reconnect.
     * Remember the mode, not a gain of 4096: turning MASTER down from the top must still glide. */
    static uint8_t was_full;
    if (was_full && bt_feed && !full)
        app_gain_rebase(gain);
    was_full = (uint8_t)(full != 0);
#endif
    return full ? 4096u : gain;
}

/* o: n stereo frames of the render (24-bit, as the I2S takes them; at 4096 when full, else at gain); gain: MASTER's gain
 * (APP_GAIN), put on after the tap when full; master: MASTER's position 0..4096; play_q12: the computer's audio's level,
 * 0 muted .. 4096 as sent */
static inline void uac_output(int32_t *o, uint32_t n, uint32_t gain, uint32_t master, int full, uint32_t play_q12)
{
#if FELUCCA_UAC_OUT
    uac_play(o, n, full ? play_q12 : (master * master >> 12) * play_q12 >> 12);   /* the computer's audio, at MASTER */
#else
    (void)master, (void)play_q12;
#endif
    {   /* the speaker and headphones: MASTER after the tap, slid frame by frame from the last block's gain to this
         * one's (one gain a block stepped once a block while the pot turned: a zipper); the first block takes it */
        const float g = (float)gain * (1.0f / 4096.0f);
        if (full) {
            const float g0 = uac_master_last < 0.0f ? g : uac_master_last, d = (g - g0) / (float)n;
            uint32_t i;
            for (i = 0; i < n; i++) {
                const float gi = g0 + d * (float)(i + 1u);
                o[2u * i] = (int32_t)((float)o[2u * i] * gi);
                o[2u * i + 1u] = (int32_t)((float)o[2u * i + 1u] * gi);
            }
        }
        uac_master_last = g;                        /* (not full too: the app's render was at it) */
    }
}
/* A block rendered for the Bluetooth feed (at unity when plat_bt_audio_full is on, else at MASTER's gain), with the
 * speaker's MASTER put on afterwards by the caller only for a unity block (or the local output muted): the computer's
 * audio at its level, and no speaker stage at all -- the slide neither runs (the caller's multiply is the speaker's
 * gain for a unity block) nor keeps the unity this mix was given. The slide resumes from the speaker's own gain, so
 * the next local block after Bluetooth starts where MASTER is, not at full level (main_fm1.c ring_out, render_block). */
static inline void uac_bt_block(int32_t *o, uint32_t n, uint32_t play_q12, uint32_t gain)
{
#if FELUCCA_UAC_OUT
    uac_play(o, n, play_q12);                   /* (the same level the full path gives it: MASTER is not applied here) */
#else
    (void)o, (void)n, (void)play_q12;
#endif
    uac_master_note(gain);
}
/* The unstreamed Bluetooth block's local recovery: a block rendered for the Bluetooth feed at unity (bt_unity) was not
 * taken by the feed, so the FM-1's own output gets it with MASTER put on flat; a follows-volume block was already
 * rendered at MASTER's gain and is left unchanged. */
static inline void uac_bt_local(int32_t *o, uint32_t n, int bt_unity, uint32_t gain)
{
    uint32_t i;
    if (!bt_unity)
        return;
    {
        const float g = (float)gain * (1.0f / 4096.0f);
        for (i = 0; i < n; i++)
            o[i] = (int32_t)((float)o[i] * g);
    }
}
/* Record beside the render, then apply the output-only stages. The audio ring uses uac_output at consumption
 * after recording multichannel frames at production, keeping master and track channels on the same block. */
static inline void uac_mix(int32_t *o, uint32_t n, uint32_t gain, uint32_t master, int full, uint32_t play_q12)
{
#if FELUCCA_UAC
    uac_tap(o, n);
#endif
    uac_output(o, n, gain, master, full, play_q12);
}

#endif
