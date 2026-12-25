/* SPDX-License-Identifier: MPL-2.0 */
/* audio_ring (device/audio_ring.c, FM1B_AUDIO_RING): the app's blocks rendered ahead of the audio DMA, over a simulated
 * one. ring_app writes a block of its sequence number (1, 2, 3, ...) and returns a scripted full flag; ring_out logs
 * the block it is given and the half it plays at; ring_midi_now logs what goes out and when. Built once per depth
 * (-DFM1B_AUDIO_RING=1, 2, 3). Checks: the ring starts primed with silence; blocks play in order, none skipped or
 * doubled; a slow block borrows from the ring; an underrun leaves the half as it was and delays the stream by one
 * half, every time; the ring never holds more than its depth; one block per produce call; each block's full flag
 * travels with it; MIDI sent while rendering a block goes out when that block is taken, in order, MIDI from an
 * interrupt inside the render (the tick) goes out at once, and a full queue never reorders. Not the chip: on the FM-1
 * the DMA and SOFT0 are main_fm1.c's. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define HALF_WORDS 16u
static int32_t abuf[2u * HALF_WORDS];

static uint32_t seq_next, half_clock, pends, app_calls;
static uint8_t full_script[512];
static void (*app_hook)(uint32_t seq);               /* MIDI sent from inside a render */
static int32_t out_seq[1024];                         /* by half: the block played there, -1 none (underrun) */
static uint8_t out_full[1024];
static uint32_t midi_log[256], midi_at[256], midi_n;

static uint8_t ring_app(int32_t *o)
{
    uint32_t i, s = ++seq_next;
    app_calls++;
    for (i = 0; i < HALF_WORDS; i++)
        o[i] = (int32_t)s;
    if (app_hook)
        app_hook(s);
    return full_script[s & 511u];
}
static void ring_out(int32_t *o, uint8_t full)
{
    out_seq[half_clock] = o[0];
    out_full[half_clock] = full;
}
static void ring_pend(void) { pends++; }
static uint32_t lock_depth, sent_unlocked_in_flush;
static uint8_t in_flush_check;
static uint32_t plat_lock(void) { lock_depth++; return 1; }   /* interrupts off (ALNK0 cannot run) */
static void plat_unlock(uint32_t f) { (void)f; lock_depth--; }
static void ring_midi_now(uint32_t pkt, uint32_t to)
{
    (void)to;
    if (in_flush_check && !lock_depth)
        sent_unlocked_in_flush++;
    midi_log[midi_n] = pkt;
    midi_at[midi_n++] = half_clock;
}

#include "audio_ring.c"

#define N FM1B_AUDIO_RING
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL N=%u %s:%d: ", N, __func__, __LINE__); printf(__VA_ARGS__); \
                                       printf("\n"); fails++; } } while (0)

static void reset(void)
{
    seq_next = half_clock = pends = app_calls = midi_n = 0;
    memset(full_script, 0, sizeof full_script);
    memset(out_seq, 0xFF, sizeof out_seq);
    memset(out_full, 0, sizeof out_full);
    memset(abuf, 0, sizeof abuf);
    app_hook = 0;
    ring_init();
}
static uint32_t consume(void)                         /* the DMA freed a half: ALNK0 */
{
    uint32_t ok = ring_consume(half_clock & 1u);
    half_clock++;
    return ok;
}
static void refill(void)                              /* SOFT0 runs until the ring is full */
{
    while (ring_produce() < N)
        ;
}
static void send(uint32_t pkt, int nested)            /* plat_midi_send */
{
    if (!ring_midi_hold(pkt, 0, nested))
        ring_midi_now(pkt, 0);
}

static void primed(void)
{
    uint32_t i;
    reset();
    for (i = 0; i < N; i++)
        CHECK(consume() == 1, "half %u not ready", i);
    for (i = 0; i < N; i++)
        CHECK(out_seq[i] == 0, "half %u played %d, not silence", i, out_seq[i]);
    CHECK(ring_stats.under == 0, "under %u", ring_stats.under);
    CHECK(app_calls == 0, "rendered %u before any produce", app_calls);
}

static void in_order(void)
{
    uint32_t h;
    reset();
    for (h = 0; h < 100u; h++) {
        consume();
        ring_produce();
    }
    for (h = 0; h < 100u; h++)
        CHECK(out_seq[h] == (h < N ? 0 : (int32_t)(h - N + 1u)), "half %u played %d", h, out_seq[h]);
    CHECK(ring_stats.under == 0, "under %u", ring_stats.under);
}

static void borrow(void)
{
    uint32_t h;
    if (N < 2)
        return;
    reset();
    for (h = 0; h < 10u; h++) {
        consume();
        ring_produce();
    }
    ring_stats_take();
    consume();                                        /* the block being rendered takes two halves */
    consume();
    refill();
    for (h = 0; h < 30u; h++) {
        consume();
        ring_produce();
    }
    CHECK(ring_stats.under == 0, "under %u", ring_stats.under);
    CHECK(ring_stats.fill_min == N - 2u, "fill_min %u", ring_stats.fill_min);
    for (h = N; h < half_clock; h++)
        CHECK(out_seq[h] == (int32_t)(h - N + 1u), "half %u played %d", h, out_seq[h]);
}

static void stall(uint32_t halves)                    /* a render that takes this many halves */
{
    uint32_t i;
    for (i = 0; i < halves; i++)
        consume();
    refill();
}
static void check_timeline(void)                      /* block k plays at half k + N - 1 + the underruns before it */
{
    uint32_t h, under = 0, k = 0;
    for (h = 0; h < half_clock; h++) {
        if (out_seq[h] < 0) {
            under++;
            continue;
        }
        if (h < N) {
            CHECK(out_seq[h] == 0, "half %u played %d, not silence", h, out_seq[h]);
            continue;
        }
        k++;
        CHECK(out_seq[h] == (int32_t)k, "half %u played %d, want block %u", h, out_seq[h], k);
        CHECK(h == k + N - 1u + under, "block %u at half %u, want %u", k, h, k + N - 1u + under);
    }
    CHECK(under == ring_stats.under, "%u halves without a block, under says %u", under, ring_stats.under);
}

static void underrun_timeline(void)
{
    uint32_t h, mark;
    reset();
    for (h = 0; h < 10u; h++) {
        consume();
        ring_produce();
    }
    mark = half_clock;
    stall(N + 1u);                                    /* one half more than the ring holds */
    CHECK(ring_stats.under == 1, "under %u", ring_stats.under);
    CHECK(abuf[((mark + N) & 1u) * HALF_WORDS] == out_seq[mark + N - 2u], "the late half was written: %d, held %d",
          abuf[((mark + N) & 1u) * HALF_WORDS], out_seq[mark + N - 2u]);
    CHECK(out_seq[mark + N] < 0, "half %u played %d", mark + N, out_seq[mark + N]);
    for (h = 0; h < 10u; h++) {
        consume();
        ring_produce();
    }
    check_timeline();
}

static void repeated_underruns(void)
{
    uint32_t h, s;
    reset();
    for (s = 0; s < 5u; s++) {
        for (h = 0; h < 40u; h++) {
            consume();
            ring_produce();
        }
        stall(N + 1u);
        CHECK(ring_produce() == N, "ring not full again after underrun %u", s);
    }
    for (h = 0; h < 10u; h++) {
        consume();
        ring_produce();
    }
    CHECK(ring_stats.under == 5, "under %u", ring_stats.under);
    check_timeline();
}

static void never_over_full(void)
{
    uint32_t p, i;
    reset();
    p = pends;
    CHECK(ring_produce() == N, "a primed ring is full");
    CHECK(app_calls == 0, "rendered into a full ring");
    CHECK(pends == p, "pended on a full ring");
    for (i = 0; i < 50u; i++) {
        consume();
        consume();
        CHECK(ring_produce() <= N, "ready over depth");
        refill();
        CHECK(ring_produce() == N && app_calls == seq_next, "over depth");
    }
}

static void one_block_per_entry(void)
{
    uint32_t i;
    reset();
    for (i = 0; i < N; i++)
        consume();                                    /* the ring empty */
    app_calls = 0;
    ring_produce();
    CHECK(app_calls == 1, "%u blocks in one entry", app_calls);
    CHECK(pends == (N == 1 ? 1u : N + 1u), "pends %u: one per consume, again while room remains", pends);
}

static void full_flag_follows_block(void)
{
    uint32_t h;
    reset();
    for (h = 1; h < 200u; h++)
        full_script[h] = (uint8_t)((h * 7u) % 3u == 0u);
    for (h = 0; h < 100u; h++) {
        consume();
        ring_produce();
    }
    for (h = N; h < 100u; h++)
        CHECK(out_full[h] == full_script[out_seq[h]], "half %u block %d full %u", h, out_seq[h], out_full[h]);
}

static uint32_t midi_block_from;
static void midi_two_per_block(uint32_t s)
{
    if (s >= midi_block_from) {
        send(0x900000u | s, 0);
        send(0x800000u | s, 0);
    }
}
static void midi_held_to_its_block(void)
{
    uint32_t h, i;
    reset();
    midi_block_from = 3;
    app_hook = midi_two_per_block;
    for (h = 0; h < 40u; h++) {
        consume();
        ring_produce();
    }
    CHECK(midi_n > 0, "nothing sent");
    for (i = 0; i < midi_n; i++) {
        uint32_t s = midi_log[i] & 0xFFFFu, want = s + N - 1u;
        CHECK(midi_at[i] == want, "block %u's packet out at half %u, its block plays at %u", s, midi_at[i], want);
        CHECK(midi_log[i] == ((i & 1u ? 0x800000u : 0x900000u) | (midi_block_from + i / 2u)), "packet %u out of order", i);
    }
    CHECK(!ring_midi_hold(0x90, 0, 0), "held outside a render");
}

static void midi_tick_inside(uint32_t s)
{
    send(0x900000u | s, 0);
    send(0xF80000u | s, 1);                           /* the 1 kHz tick, preempting the render */
}
static void midi_tick_inside_render_is_live(void)
{
    uint32_t i, ticks = 0, held = 0;
    reset();
    consume();
    app_hook = midi_tick_inside;
    ring_produce();                                   /* block 1, rendered while the stream is at half 1 */
    app_hook = 0;
    for (i = 0; i < midi_n; i++)
        if ((midi_log[i] >> 16) == 0xF8u) {
            ticks++;
            CHECK(midi_at[i] == 1, "the tick's packet out at half %u, not at once", midi_at[i]);
        }
    CHECK(ticks == 1, "tick packets %u", ticks);
    for (i = 0; i < 2u * N + 2u; i++)
        consume(), ring_produce();
    for (i = 0; i < midi_n; i++)
        if ((midi_log[i] >> 16) == 0x90u) {
            held++;
            CHECK(midi_at[i] == N, "the render's packet out at half %u, its block plays at %u", midi_at[i], N);
        }
    CHECK(held == 1, "render packets %u", held);
}

static uint32_t sent_seq[64], sent_n;
static void midi_overflow_hook(uint32_t s)
{
    uint32_t i;
    if (s == 5)
        for (i = 0; i < 20u; i++)
            send(sent_seq[sent_n++] = 0x900000u | (i << 8), 0);
    if (s == 6)
        for (i = 0; i < 13u; i++)
            send(sent_seq[sent_n++] = 0x800000u | (i << 8), 0);
}
static void midi_overflow_keeps_order(void)
{
    uint32_t h, i, j;
    if (N < 2)
        return;
    reset();
    sent_n = 0;
    app_hook = midi_overflow_hook;
    for (h = 0; h < 40u; h++) {
        consume();
        ring_produce();
    }
    CHECK(midi_n == sent_n && sent_n == 33u, "sent %u, out %u", sent_n, midi_n);
    for (i = 0; i < midi_n && i < sent_n; i++)
        CHECK(midi_log[i] == sent_seq[i], "out %u is %06x, sent %06x", i, midi_log[i], sent_seq[i]);
    for (i = 0; i < midi_n; i++)                       /* every note-off after its note-on */
        if ((midi_log[i] >> 16) == 0x80u)
            for (j = i + 1u; j < midi_n; j++)
                CHECK(midi_log[j] != (0x900000u | (midi_log[i] & 0xFFFFu)), "note %02x off before on", (midi_log[i] >> 8) & 0xFFu);
    CHECK(ring_stats.midi_now == 1, "midi_now %u", ring_stats.midi_now);
}

/* ALNK0 (ring_consume) also releases from the queue's head: an overflow's flush must not be interrupted by it,
 * or a block's packets go out around the one being flushed (a note-off before its note-on) */
static void midi_flush_under_lock(void)
{
    uint32_t h;
    if (N < 2)
        return;
    reset();
    sent_n = 0;
    sent_unlocked_in_flush = 0;
    app_hook = midi_overflow_hook;
    for (h = 0; h < 6u; h++) {                         /* up to block 6's render, which overflows */
        consume();
        in_flush_check = 1;
        ring_produce();
        in_flush_check = 0;
    }
    CHECK(ring_stats.midi_now == 1, "midi_now %u", ring_stats.midi_now);
    CHECK(sent_unlocked_in_flush == 1, "%u packets sent with interrupts on: only the new one, after the flush",
          sent_unlocked_in_flush);                    /* (the queue is empty by then: nothing to overtake it) */
    CHECK(lock_depth == 0, "lock left taken");
}

/* what the app's guard reads once a block (ring_ahead_take): the fewest spare blocks left at a take since its last
 * read, the read resetting it; 0 when a take emptied the ring or found it empty */
static void ahead_take(void)
{
    uint32_t h;
    reset();
    for (h = 0; h < 10u; h++) {
        consume();
        ring_produce();
    }
    ring_ahead_take();
    consume();
    ring_produce();
    CHECK(ring_ahead_take() == N - 1u, "steady: %u", N - 1u);
    consume();
    consume();
    CHECK(ring_ahead_take() == (N >= 2 ? N - 2u : 0u), "two takes, no render between");
    refill();
    consume();
    CHECK(ring_ahead_take() == N - 1u, "reset by the read");
    stall(N + 1u);
    CHECK(ring_ahead_take() == 0, "an underrun");
}

int main(void)
{
    primed();
    in_order();
    borrow();
    underrun_timeline();
    repeated_underruns();
    never_over_full();
    one_block_per_entry();
    full_flag_follows_block();
    midi_held_to_its_block();
    midi_tick_inside_render_is_live();
    midi_overflow_keeps_order();
    midi_flush_under_lock();
    ahead_take();
    if (fails)
        return 1;
    printf("audio_ring N=%u: ok\n", N);
    return 0;
}
