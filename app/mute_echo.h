/* SPDX-License-Identifier: MPL-2.0 */
/* The small ring that recognises a mute's CC coming back to us.
 *
 * A controller or a DAW that mirrors MIDI OUT sends back the values this firmware sent, in order, a few hundred
 * milliseconds later. A mute is a switch (midicc.c cc_on), so an echo of a value whose state still holds changes
 * nothing — but one that arrives after the hand moved on re-applies the old state and sends its own CC back. So the
 * values that really went out are kept here, each for MUTE_ECHO_MS, and an incoming one that matches **the oldest
 * still-live entry** is taken for that echo, once.
 *
 * Oldest first is the point: a mirror echoes in order, so the ring is a queue, not a set. Scanning the slots in
 * address order instead lets an old echo consume a newer send's entry once the ring has wrapped (tests/host/
 * mute_echo_test.c), which leaves the newer echo unmatched and a stale one applied.
 *
 * Known limits, stated rather than implied: an entry lives MUTE_ECHO_MS; the ring holds MUTE_ECHO_N sends; each send is
 * recognised once. A mirror that echoes the same value twice, or more than MUTE_ECHO_N sends inside the window, can
 * still land a stale value; and a hand pressing, inside the window, exactly a value just sent is taken for its echo
 * (one turn lost, never a loop — a value that repeats the state changes nothing, so no CC is sent for it). */
#pragma once
#include <stdint.h>

#define MUTE_ECHO_MS 300u
#define MUTE_ECHO_N 8u

typedef struct {
    uint32_t t;                    /* when it went out (0: the slot is free) */
    uint8_t trk, val;
} mute_echo_t;

typedef struct {
    mute_echo_t e[MUTE_ECHO_N];
    uint8_t next;                  /* where the next send goes: the oldest slot */
} mute_echo_ring_t;

/* a value that really went out (the caller asks the CC send first: only a delivered one can come back) */
static inline void mute_echo_add(mute_echo_ring_t *r, int trk, int val, uint32_t now)
{
    r->e[r->next].t = now ? now : 1u;      /* (0 is the free marker; a send at the epoch keeps 1) */
    r->e[r->next].trk = (uint8_t)trk;
    r->e[r->next].val = (uint8_t)val;
    r->next = (uint8_t)((r->next + 1u) % MUTE_ECHO_N);
}

/* 1 = this was one of our echoes (and its entry is consumed); 0 = it is the player's */
static inline int mute_echo_take(mute_echo_ring_t *r, int trk, int val, uint32_t now)
{
    for (uint32_t k = 0; k < MUTE_ECHO_N; k++) {
        mute_echo_t *s = &r->e[(r->next + k) % MUTE_ECHO_N];
        if (!s->t || s->trk != (uint8_t)trk || s->val != (uint8_t)val || now - s->t > MUTE_ECHO_MS)
            continue;
        s->t = 0;
        return 1;
    }
    return 0;
}
