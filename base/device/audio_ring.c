/* SPDX-License-Identifier: MPL-2.0 */
/* The app's blocks rendered ahead of the audio DMA (fm1.toml audio_ring = N, FM1B_AUDIO_RING; local fork rated-320,
 * fm1-loom docs/superpowers/plans/2026-11-06-output-ring.md). The ring holds N blocks of app_render's output: SOFT0
 * (ring_produce, prio 2) renders one block per entry while there is room; ALNK0 (ring_consume, prio 3) takes the
 * oldest when the DMA frees a half, gives it to ring_out (the USB mix, the Bluetooth feed, the mute: everything after
 * app_render, at the DMA's pace as before) and copies it in. So a block may take longer than a half as long as the
 * ones around it are quicker. N halves more latency than the render into the DMA's half (5.8 ms each at 256
 * frames: a block waits behind N - 1 others, then is copied into the free half, which plays a half later), for N - 1
 * blocks of slack (a block must be ready at a boundary to be copied: at depth 1 a render has one half, as before;
 * measured 2026-11-06, depth 1 no better than none), and N x HALF_WORDS x 4 B of RAM.
 *
 * The ring starts full of silence, so its latency is fixed from the first half. With no block ready, the half is
 * left as it was (the audio of two halves before: a repeat, as a late render left it) and nothing rendered is
 * dropped: the stream then runs one half later against the wall clock, and the ring fills back to N.
 *
 * MIDI that the render sends (plat_midi_send inside ring_app) is held with its block and goes out when that block
 * is taken, in send order, so a sequencer's MIDI stays with its sound. MIDI from an interrupt that preempts the
 * render (the 1 kHz tick: the caller says so) or from the main loop goes out at once. A full queue sends everything
 * it holds, in order, before the new packet: early, never reordered.
 *
 * Single core: ALNK0 preempts SOFT0, never the other way, and each count has one writer (ring_w ring_produce's,
 * ring_r ring_consume's), so no locks but one: the MIDI queue's head moves in both (a full queue's flush in SOFT0,
 * the release in ALNK0), so the flush runs with interrupts off. The includer gives HALF_WORDS, abuf, ring_app,
 * ring_out, ring_pend, ring_midi_now, plat_lock and plat_unlock; tests/audio_ring_test.c does over a simulated DMA. */
#ifndef FM1B_AUDIO_RING
#error "audio_ring.c: FM1B_AUDIO_RING (1..3) not set"
#endif
#if FM1B_AUDIO_RING < 1 || FM1B_AUDIO_RING > 3
#error "audio_ring.c: FM1B_AUDIO_RING must be 1..3"
#endif
#define RING_N ((uint32_t)FM1B_AUDIO_RING)
#define RING_MIDI_N 32u

static int32_t ring_buf[RING_N][HALF_WORDS] __attribute__((aligned(4)));
static uint8_t ring_full[RING_N];                  /* per-block routing and gain flags from ring_app for ring_out */
static volatile uint32_t ring_w, ring_r;           /* blocks written, taken (free-running) */
static volatile uint8_t ring_rendering;
static uint32_t ring_midi_pkt[RING_MIDI_N];
static uint8_t ring_midi_blk[RING_MIDI_N], ring_midi_to[RING_MIDI_N];   /* the block (ring_w's low byte), where */
static uint32_t ring_midi_h, ring_midi_t;          /* the queue's head and tail (free-running) */
static struct {
    uint32_t under, midi_now;                      /* halves with no block ready; full MIDI queues sent early */
    uint8_t fill_min;                              /* the fewest blocks left after a take, since ring_stats_take */
} ring_stats;
static uint8_t ring_ahead_min;                     /* the same since ring_ahead_take (the app's guard, once a block) */

static void ring_init(void)
{
    uint32_t i, k;
    for (k = 0; k < RING_N; k++) {
        for (i = 0; i < HALF_WORDS; i++)
            ring_buf[k][i] = 0;
        ring_full[k] = 0;
    }
    ring_r = 0;
    ring_w = RING_N;                               /* primed: N blocks of silence ready */
    ring_rendering = 0;
    ring_midi_h = ring_midi_t = 0;
    ring_stats.under = ring_stats.midi_now = 0;
    ring_stats.fill_min = (uint8_t)RING_N;
    ring_ahead_min = (uint8_t)RING_N;
}

static void ring_stats_take(void) { ring_stats.fill_min = (uint8_t)RING_N; }
static uint32_t ring_ahead_take(void)              /* the fewest spare blocks at a take since the last call (and the
                                                    * blocks ready now if none was taken); 0: the ring ran dry */
{
    uint32_t a = ring_ahead_min, now = ring_w - ring_r;
    ring_ahead_min = (uint8_t)RING_N;
    return a < now ? a : now;
}

static void ring_midi_flush(void)                  /* everything held, in order (a full queue); interrupts off:
                                                    * ALNK0 releases from the same head and must not cut in */
{
    uint32_t f = plat_lock();
    while (ring_midi_h != ring_midi_t) {
        uint32_t i = ring_midi_h % RING_MIDI_N;
        ring_midi_h++;
        ring_midi_now(ring_midi_pkt[i], ring_midi_to[i]);
    }
    plat_unlock(f);
}
#define RING_BARRIER() __asm__ volatile("" ::: "memory")   /* the stores before it land before the count that publishes */

static int ring_midi_hold(uint32_t pkt, uint32_t to, int nested)   /* 1 held for the block being rendered */
{
    uint32_t i;
    if (!ring_rendering || nested)
        return 0;
    if (ring_midi_t - ring_midi_h >= RING_MIDI_N) {
        ring_stats.midi_now++;
        ring_midi_flush();
        return 0;
    }
    i = ring_midi_t % RING_MIDI_N;
    ring_midi_pkt[i] = pkt;
    ring_midi_to[i] = (uint8_t)to;
    ring_midi_blk[i] = (uint8_t)ring_w;
    RING_BARRIER();
    ring_midi_t++;
    return 1;
}

static uint32_t ring_consume(uint32_t half)        /* ALNK0: 1 a block taken, 0 none ready (the half as it was) */
{
    uint32_t r = ring_r, i, ready = ring_w - r;
    int32_t *b;
    volatile int32_t *dst;
    if (!ready) {
        ring_stats.under++;
        ring_stats.fill_min = 0;
        ring_ahead_min = 0;
        ring_pend();
        return 0;
    }
    while (ring_midi_h != ring_midi_t && ring_midi_blk[ring_midi_h % RING_MIDI_N] == (uint8_t)r) {
        i = ring_midi_h % RING_MIDI_N;
        ring_midi_h++;
        ring_midi_now(ring_midi_pkt[i], ring_midi_to[i]);
    }
    b = ring_buf[r % RING_N];
    ring_out(b, ring_full[r % RING_N]);
    dst = &abuf[half * HALF_WORDS];
    for (i = 0; i < HALF_WORDS; i++)
        dst[i] = b[i];
    ring_r = r + 1u;
    if (ready - 1u < ring_stats.fill_min)
        ring_stats.fill_min = (uint8_t)(ready - 1u);
    if (ready - 1u < ring_ahead_min)
        ring_ahead_min = (uint8_t)(ready - 1u);
    ring_pend();
    return 1;
}

static uint32_t ring_produce(void)                 /* SOFT0: one block if there is room; the blocks ready after */
{
    uint32_t w = ring_w, ready = w - ring_r;
    if (ready >= RING_N)
        return ready;
    ring_rendering = 1;
    ring_full[w % RING_N] = ring_app(ring_buf[w % RING_N]);
    ring_rendering = 0;
    RING_BARRIER();
    ring_w = w + 1u;                               /* published after the write */
    ready = w + 1u - ring_r;
    if (ready < RING_N)
        ring_pend();
    return ready;
}
