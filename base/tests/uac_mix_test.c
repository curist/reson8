/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal */
/* USB audio around a render block (device/uac_mix.h) on felucca-bsp's own usb.c (uac_tap, uac_play): the USB recording
 * holds the app's render alone, never the computer's audio; the computer's audio comes in at plat_usb_play_gain's level
 * times MASTER (the square of its position), with USB AUDIO full after the tap at MASTER over both; muted, uac_play
 * still reads its ring (the read position moves as at any level, the stream stays primed).
 *   cc -Ibsp/chip -Ibsp/boards/fm1 tests/uac_mix_test.c [-DTEST_NO_OUT]   (TEST_NO_OUT: without usb_audio_out) */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#define FELUCCA_UAC 1
#ifdef TEST_NO_OUT
#define FELUCCA_UAC_OUT 0
#else
#define FELUCCA_UAC_OUT 1
#endif
#define FELUCCA_UAC_48K 0
#ifdef TEST_CH10
#define FELUCCA_UAC_CH 10
#define FELUCCA_UAC_DEEP 1
#endif
#define HALF_FRAMES 256u
static void fm1_delay_ms(uint32_t ms) { (void)ms; }
#define FELUCCA_UAC_CLOCK() 0u                  /* (the packets' clock: no packets here) */
#include "usb.c"
#include "../device/uac_mix.h"

#define N 32u
#define APP 500000                      /* the app's render, 24-bit */
#define PC 1000                         /* the computer's audio, 16-bit: 256000 at 24-bit as sent */
static int fails;
static void check(int ok, const char *what, long got, long want)
{
    if (!ok) {
        printf("FAIL %s: got %ld, want %ld\n", what, got, want);
        fails++;
    }
}
static int near(long a, long b) { return a - b < 2 && b - a < 2; }
/* the recorded frame's L at ring index w: the multichannel ring's channel 0 (this fork's ten-channel capture), or the
 * interleaved ring's low half (fm1-base's). The multichannel ring's frames are not a power of two (UA_N), so it is
 * indexed by w % UA_N, as uac_tap writes it; the interleaved one is a power of two and the mask is its cheap form */
#ifdef TEST_CH10
#define ua_ring ua_ring_s                               /* (the static ring: the driver's functions read it as a local, FELUCCA_UAC_MEM) */
#endif
static int16_t rec_l(uint32_t w)
{
#ifdef TEST_CH10
    return ua_ring[w % UA_N][0];
#else
    return (int16_t)(ua_ring[w & (UA_N - 1u)] & 0xFFFFu);
#endif
}

#if FELUCCA_UAC_OUT
static void feed(uint32_t n)            /* the computer's packets into the output ring */
{
    uint32_t i;
    for (i = 0; i < n; i++)
        uo_ring[(uo_w + i) & (UO_N - 1u)] = (uint32_t)(uint16_t)PC | (uint32_t)(uint16_t)(-PC) << 16;
    uo_w += n;
}
#endif

/* one block: the app's render at its level, then uac_mix; *rec the recorded frame (16-bit L), out the output's L, R */
static void block(uint32_t gain, uint32_t master, int full, uint32_t play, int32_t *l, int32_t *r, int32_t *rec)
{
    int32_t o[2u * N];
    uint32_t i, w = ua_w;
    for (i = 0; i < N; i++)
        o[2u * i] = o[2u * i + 1u] = APP;
#if FELUCCA_UAC_OUT
    feed(N);
#endif
#ifdef TEST_CH10
    for (i = 0; i < N; i++) {
        uint32_t run, c;
        int16_t *q = uac_ch_frame(i, &run);
        for (c = 0; c < 8; c++)
            q[c] = (int16_t)(100 * c + i);
    }
#endif
#ifdef TEST_SPLIT
    uac_tap(o, N);                     /* produced now; the output block may be consumed later */
    check(ua_w == w + N, "capture publishes before output", ua_w - w, N);
    uac_output(o, N, gain, master, full, play);
#else
    uac_mix(o, N, gain, master, full, play);
#endif
    for (i = 1; i < N; i++)
        check(o[2u * i] == o[0] && o[2u * i + 1u] == o[1], "a block's frames alike", o[2u * i], o[0]);
    *l = o[0];
    *r = o[1];
#ifdef TEST_CH10
    *rec = ua_ring[w % UA_N][0];
    for (i = 0; i < N; i++)
        for (uint32_t c = 0; c < 8; c++)
            check(ua_ring[(w + i) % UA_N][c + 2] == (int16_t)(100 * c + i),
                  "track channel stays with its master frame", ua_ring[(w + i) % UA_N][c + 2], 100 * c + i);
#else
    *rec = rec_l(w);
#endif
    check(ua_w == w + N, "the recording took the block", (long)(ua_w - w), N);
    ua_r = ua_w;                        /* the computer read it */
}

/* USB AUDIO full, MASTER moved since the last block (its gain g0, 1/4096): the speaker slides frame by frame to the
 * new gain, the last frame at it, and the recording still takes the render at full level */
static void slide(uint32_t g0, uint32_t gain, uint32_t master)
{
    int32_t o[2u * N];
    uint32_t i, w = ua_w;
    const long d = ((long)APP * gain - (long)APP * g0) / 4096 / (long)N;
    for (i = 0; i < N; i++)
        o[2u * i] = o[2u * i + 1u] = APP;
#if FELUCCA_UAC_OUT
    feed(N);
#endif
#ifdef TEST_SPLIT
    uac_tap(o, N);                     /* the capture at production, as block() publishes it (the fork's split path
                                        * publishes in uac_tap; upstream's uac_mix taps inside) */
    uac_output(o, N, gain, master, 1, 0);
#else
    uac_mix(o, N, gain, master, 1, 0);
#endif
    check(near(o[0], (long)APP * g0 / 4096 + d), "slide: the first frame a step from the last block's", o[0],
          (long)APP * g0 / 4096 + d);
    check(near(o[2u * (N - 1u)], (long)APP * gain / 4096), "slide: the last frame at the new gain", o[2u * (N - 1u)],
          (long)APP * gain / 4096);
    for (i = 1; i < N; i++) {
        check(near(o[2u * i] - o[2u * (i - 1u)], d), "slide: even steps", o[2u * i] - o[2u * (i - 1u)], d);
        check(o[2u * i + 1u] == o[2u * i], "slide: L and R alike", o[2u * i + 1u], o[2u * i]);
    }
    check(rec_l(w) == (APP + 128) >> 8, "slide: the recording at full level", rec_l(w), (APP + 128) >> 8);
    ua_r = ua_w;
}

/* ring_out's own sequence after a Bluetooth block, both ways it ends (uac_mix.h uac_bt_block; main_fm1.c ring_out):
 * the block is mixed for the Bluetooth feed at unity with no speaker stage, MASTER is put on afterwards -- flat, once --
 * or the local output is muted, and the slide keeps the speaker's own level so the first local block after Bluetooth
 * starts at MASTER, not at the feed's unity. */
static void bt_then_local(void)
{
    int32_t o[2u * N];
    uint32_t i;
    const uint32_t q = 1024u;                   /* MASTER at a quarter */

    /* streamed: the local output muted, then the first local block at MASTER 0 */
    for (i = 0; i < N; i++)
        o[2u * i] = o[2u * i + 1u] = APP;
    uac_bt_block(o, N, 0, 0);                   /* the speaker's own level for it: MASTER 0 */
    for (i = 0; i < 2u * N; i++)
        o[i] = 0;                               /* it went to Bluetooth: the FM-1's own output muted */
    for (i = 0; i < N; i++)
        o[2u * i] = o[2u * i + 1u] = APP;
    uac_mix(o, N, 0, 0, 1, 0);                  /* the first local block after it */
    for (i = 0; i < N; i++)
        check(o[2u * i] == 0 && o[2u * i + 1u] == 0, "after a Bluetooth block: the first local frame at MASTER 0 silent",
              o[2u * i], 0);

    /* unstreamed: the feed did not take it, so MASTER goes on the whole block once, flat (the mix left it at unity:
     * had the slide run on it, MASTER would be on twice and the block would ramp) */
    for (i = 0; i < N; i++)
        o[2u * i] = o[2u * i + 1u] = APP;
    uac_bt_block(o, N, 0, q);
    for (i = 0; i < 2u * N; i++)
        o[i] = (int32_t)((float)o[i] * (float)q * (1.0f / 4096.0f));
    for (i = 0; i < N; i++)
        check(near(o[2u * i], (long)APP * (long)q / 4096), "after a Bluetooth block: an unstreamed one flat at MASTER",
              o[2u * i], (long)APP * (long)q / 4096);
}

/* The render's gain choice and the unstreamed Bluetooth recovery (uac_mix.h uac_render_gain, uac_bt_local): the
 * destination that can use the setting decides -- a set USB AUDIO full bit must not force a Bluetooth block to unity,
 * and Bluetooth full must not raise a follows-volume USB block to unity. An unstreamed Bluetooth block gets MASTER
 * flat only if it was rendered at unity (a follows-volume block already carries MASTER). */
static void bt_levels(void)
{
    int32_t o[2u * N];
    uint32_t i;

    check(uac_render_gain(1, 1, 1, 1024u) == 4096u, "render gain: BT full, USB full",
          (long)uac_render_gain(1, 1, 1, 1024u), 4096u);
    check(uac_render_gain(1, 1, 0, 1024u) == 4096u, "render gain: BT full, USB follows",
          (long)uac_render_gain(1, 1, 0, 1024u), 4096u);
    check(uac_render_gain(1, 0, 1, 1024u) == 1024u, "render gain: BT follows, USB full ignored",
          (long)uac_render_gain(1, 0, 1, 1024u), 1024u);
    check(uac_render_gain(1, 0, 0, 1024u) == 1024u, "render gain: BT follows, USB follows",
          (long)uac_render_gain(1, 0, 0, 1024u), 1024u);
    check(uac_render_gain(0, 1, 1, 1024u) == 4096u, "render gain: not feeding BT, USB full, BT full ignored",
          (long)uac_render_gain(0, 1, 1, 1024u), 4096u);
    check(uac_render_gain(0, 1, 0, 1024u) == 1024u, "render gain: not feeding BT, BT full ignored",
          (long)uac_render_gain(0, 1, 0, 1024u), 1024u);
    check(uac_render_gain(0, 0, 1, 1024u) == 4096u, "render gain: USB full",
          (long)uac_render_gain(0, 0, 1, 1024u), 4096u);
    check(uac_render_gain(0, 0, 0, 1024u) == 1024u, "render gain: USB follows",
          (long)uac_render_gain(0, 0, 0, 1024u), 1024u);

    for (i = 0; i < N; i++)
        o[2u * i] = o[2u * i + 1u] = APP;
    uac_bt_local(o, 2u * N, 0, 2048u);
    for (i = 0; i < N; i++)
        check(o[2u * i] == APP && o[2u * i + 1u] == APP, "bt local: a follows-volume block left at MASTER",
              o[2u * i], APP);

    for (i = 0; i < N; i++)
        o[2u * i] = o[2u * i + 1u] = APP;
    uac_bt_local(o, 2u * N, 1, 2048u);
    for (i = 0; i < 2u * N; i++)
        check(near(o[i], APP / 2), "bt local: a unity block flat at MASTER", o[i], APP / 2);
}

int main(void)
{
    int32_t l, r, rec;
    const int32_t rec_app = (APP + 128) >> 8;
    usb.config = 1;
#ifdef TEST_CH10
    ua_w = ua_r = UA_N - N / 2u;       /* first capture straddles the multichannel ring's wrap */
#endif
    uac.feed = 1;                       /* the computer records */
#if FELUCCA_UAC_OUT
    uo.alt = 1;                         /* the computer plays */
    feed(UO_TGT);                       /* primed */
    block(4096, 4096, 0, 4096, &l, &r, &rec);   /* MASTER up, the computer at unity */
    check(uo.go == 1, "primed", uo.go, 1);
    check(near(l, APP + PC * 256), "unity: the output's L", l, APP + PC * 256);
    check(near(r, APP - PC * 256), "unity: the output's R", r, APP - PC * 256);
    check(rec == rec_app, "unity: the recording, the app alone", rec, rec_app);

    block(4096, 4096, 0, 2048, &l, &r, &rec);   /* half */
    check(near(l, APP + PC * 128), "half: the output", l, APP + PC * 128);
    check(rec == rec_app, "half: the recording", rec, rec_app);

    block(1024, 2048, 0, 4096, &l, &r, &rec);   /* MASTER at half its travel: the square, a quarter (the app's own
                                                 * render would be at 1024 too: here it is given at full, as a stand-in) */
    check(near(l, APP + PC * 64), "MASTER half: the computer at a quarter", l, APP + PC * 64);

    {   /* muted: nothing added, and the ring read as at any level */
        uint32_t r0 = uo_r, r1, under = uo.underruns;
        block(4096, 4096, 0, 4096, &l, &r, &rec);
        r1 = uo_r;
        block(4096, 4096, 0, 0, &l, &r, &rec);
        check(l == APP && r == APP, "muted: the app alone out", l, APP);
        check(rec == rec_app, "muted: the recording", rec, rec_app);
        check(uo.go == 1 && uo.underruns == under, "muted: still primed", uo.go, 1);
        check(uo_r - r1 + 1u >= r1 - r0 && uo_r - r1 <= r1 - r0 + 1u, "muted: the ring read as at unity",
              (long)(uo_r - r1), (long)(r1 - r0));
        check(uo_w - uo_r < UO_TGT + N, "muted: the ring does not fill", (long)(uo_w - uo_r), UO_TGT);
    }

    /* USB AUDIO full: the render (at 4096) recorded, then the computer's at its level, then MASTER over both, slid
     * from where the last block left it (4096) */
    slide(4096, 1024, 2048);
    block(1024, 2048, 1, 4096, &l, &r, &rec);
    check(rec == rec_app, "full: the recording at full level, the app alone", rec, rec_app);
    check(near(l, (APP + PC * 256) / 4), "full: MASTER over both", l, (APP + PC * 256) / 4);
    block(1024, 2048, 1, 0, &l, &r, &rec);
    check(near(l, APP / 4), "full, muted: MASTER over the app", l, APP / 4);
    check(rec == rec_app, "full, muted: the recording", rec, rec_app);

    uo.alt = 0;                         /* the computer stopped playing: the app alone */
    block(4096, 4096, 0, 4096, &l, &r, &rec);
    check(l == APP, "not playing: the app alone", l, APP);
#else
    block(4096, 4096, 0, 4096, &l, &r, &rec);   /* without usb_audio_out: the app, recorded, as ever */
    check(l == APP && r == APP && rec == rec_app, "no output: the app alone", l, APP);
    slide(4096, 1024, 2048);
    block(1024, 2048, 1, 0, &l, &r, &rec);
    check(rec == rec_app && near(l, APP / 4), "no output, full: recorded at full, MASTER after", l, APP / 4);
#endif
    bt_then_local();
    bt_levels();
    printf(fails ? "uac_mix: %d failed\n" : "uac_mix: all passed\n", fails);
    return fails != 0;
}
