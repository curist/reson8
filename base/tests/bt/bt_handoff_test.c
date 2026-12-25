/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Host test of the Bluetooth audio's block handoff (bt/br/bt_handoff.h, rated-320 2026-11-04): the audio interrupt
 * hands each block to whichever core is free to encode it (the app's second core, plat_bta_encode), and sends what was
 * encoded at the next block's start, itself (the radio's queue keeps one writer on one core); a block nobody took is
 * encoded there too, one a core took and never finished is dropped. The samples reach the encoder in order, clipped
 * to 16 bits, each once; the encoded units go out in order, each once. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define BH_FRAMES 8u                                /* (a short block for the test: two units of 4 frames) */
#define BH_UNIT 4u
#define BH_UNIT_BYTES 16u
static uint32_t encs, sends;
static int16_t got[64 * 2];                         /* what went out, in order (the "encoder" passes the samples on) */
static uint32_t ngot;
#define BH_ENC1(pcm, out) (encs++, memcpy((out), (pcm), 16u), 16u)
#define BH_EMIT1(out, len) (sends++, memcpy(got + 2u * ngot, (out), (len)), ngot += (len) / 4u)
#include "../../bt/br/bt_handoff.h"

static int fails;
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    fails += !ok;
}

static struct bt_hand h;
static void block(int32_t base)                     /* one block, in pieces of 3 + 5 frames, as the render feeds it */
{
    int32_t pcm[2u * BH_FRAMES];
    uint32_t i;
    for (i = 0; i < BH_FRAMES; i++)
        pcm[2u * i] = base + (int32_t)i, pcm[2u * i + 1u] = -(base + (int32_t)i);
    bh_put(&h, pcm, 3);
    bh_put(&h, pcm + 6, 5);
}

int main(void)
{
    int32_t big[4] = {40000, -40000, 7, -7};
    bh_reset(&h);
    block(100);
    check("a full block is handed off, not encoded in the interrupt", encs == 0 && h.st == BH_READY);
    bh_take(&h);
    check("a core takes it: its two units encoded, nothing sent yet", encs == 2 && sends == 0 && h.st == BH_DONE);
    bh_take(&h);
    check("nothing more to take: no encode", encs == 2);
    block(200);
    check("the next block's start sends them, in order", sends == 2 && ngot == 8 && got[0] == 100 && got[1] == -100 &&
          got[14] == 107 && got[15] == -107 && h.st == BH_READY);
    block(300);
    check("a block nobody took: encoded and sent at the next block's start", encs == 4 && ngot == 16 && got[16] == 200 &&
          h.st == BH_READY);
    bh_take(&h);
    block(400);
    check("... then the next taken and sent: in order", ngot == 24 && got[32] == 300 && got[47] == -307);
    h.st = BH_TAKEN;                                 /* (a core took it and stopped: given up, plat_cpu2_wait -1) */
    block(500);
    check("a block taken and never finished: dropped, the next one handed off", ngot == 24 && h.st == BH_READY);
    bh_take(&h);
    block(600);
    check("... and the one after it encoded and sent", ngot == 32 && got[48] == 500);
    bh_reset(&h);
    bh_put(&h, big, 2);
    check("a reset: nothing kept, the half block put after it kept", h.n == 2 && h.st == BH_IDLE);
    bh_reset(&h);
    {
        int32_t pcm[2u * BH_FRAMES];
        uint32_t i;
        for (i = 0; i < BH_FRAMES; i++)
            pcm[2u * i] = big[i & 1u ? 1 : 0], pcm[2u * i + 1u] = big[i & 1u ? 3 : 2];
        bh_put(&h, pcm, BH_FRAMES);
    }
    bh_take(&h);
    bh_put(&h, big, 1);
    check("samples clipped to 16 bits", got[2u * 32u] == 32767 && got[2u * 33u] == -32768 && got[2u * 32u + 1u] == 7);
    printf("%s\n", fails ? "bt_handoff: FAILED" : "bt_handoff: all passed");
    return fails != 0;
}
