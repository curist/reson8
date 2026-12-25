/* SPDX-License-Identifier: MPL-2.0 */
/* app/mute_echo.h: the ring that tells a mute's own CC coming back from the player's hand. The review of the
 * 2026-11-27 round found the order wrong (slots scanned in address order let an old echo take a newer send's entry
 * once the ring had wrapped); these cases pin the queue's behaviour. */
#include <stdio.h>
#include <string.h>
#include "mute_echo.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

int main(void)
{
    mute_echo_ring_t r;
    /* a send is its echo, once: the second copy is the player's */
    memset(&r, 0, sizeof r);
    mute_echo_add(&r, 1, 127, 1000);
    CHECK(mute_echo_take(&r, 1, 127, 1050) == 1, "the echo was not taken");
    CHECK(mute_echo_take(&r, 1, 127, 1080) == 0, "the same value was taken twice");

    /* a different track, or a different value, is not an echo */
    memset(&r, 0, sizeof r);
    mute_echo_add(&r, 1, 127, 1000);
    CHECK(mute_echo_take(&r, 2, 127, 1010) == 0, "another track's value was taken");
    CHECK(mute_echo_take(&r, 1, 0, 1010) == 0, "another value was taken");
    CHECK(mute_echo_take(&r, 1, 127, 1010) == 1, "its own echo was missed after those");

    /* past the window the entry is the player's again */
    memset(&r, 0, sizeof r);
    mute_echo_add(&r, 1, 127, 1000);
    CHECK(mute_echo_take(&r, 1, 127, 1000 + MUTE_ECHO_MS) == 1, "an entry at exactly the window was refused");
    memset(&r, 0, sizeof r);
    mute_echo_add(&r, 1, 127, 1000);
    CHECK(mute_echo_take(&r, 1, 127, 1000 + MUTE_ECHO_MS + 1) == 0, "an expired entry was taken");

    /* the ring wraps: a full cycle of sends leaves the oldest gone, and the live ones still match */
    memset(&r, 0, sizeof r);
    for (int i = 0; i < (int)MUTE_ECHO_N; i++)
        mute_echo_add(&r, 1, i & 1, 1000 + (uint32_t)i);
    CHECK(mute_echo_take(&r, 1, 0, 1010 + MUTE_ECHO_N) == 1, "a live entry after the wrap was missed");
    CHECK(mute_echo_take(&r, 1, 0, 1010 + MUTE_ECHO_N) == 1, "the next live entry of the same value was missed");

    /* the order: oldest first, after the ring has wrapped. The review's case: seven priming sends put the cursor at
     * slot 7, four sends of alternating values fill 7, 0, 1, 2, and one in-order echo each arrives 220 ms after its
     * own send, so every echo is inside the window. Scanning by address takes the *newer* 0 first, leaves the older 0
     * to be found by the third echo after it has expired, and that echo is applied as the player's: a state change and
     * a CC out. Oldest first consumes each send with its own echo */
    memset(&r, 0, sizeof r);
    for (int i = 0; i < (int)MUTE_ECHO_N - 1; i++)       /* prime: the cursor stops at slot 7 */
        mute_echo_add(&r, 2, 3, 900 + (uint32_t)i);
    CHECK(r.next == MUTE_ECHO_N - 1, "the priming did not leave the cursor at slot 7 (%u)", r.next);
    mute_echo_add(&r, 1, 0, 1000);
    mute_echo_add(&r, 1, 127, 1060);
    mute_echo_add(&r, 1, 0, 1120);
    mute_echo_add(&r, 1, 127, 1180);
    CHECK(mute_echo_take(&r, 1, 0, 1220) == 1, "the first echo (0) was not taken");
    CHECK(mute_echo_take(&r, 1, 127, 1280) == 1, "the second echo (127) was not taken");
    CHECK(mute_echo_take(&r, 1, 0, 1340) == 1, "the third echo (0) was not taken: it landed as the player's");
    CHECK(mute_echo_take(&r, 1, 127, 1400) == 1, "the fourth echo (127) was not taken");
    CHECK(mute_echo_take(&r, 1, 0, 1450) == 0, "a fifth 0 was taken (no send of its own is left)");

    if (fails) {
        printf("mute_echo_test: %d failure(s)\n", fails);
        return 1;
    }
    printf("mute_echo_test: all passed\n");
    return 0;
}
