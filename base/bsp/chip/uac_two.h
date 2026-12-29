/* SPDX-License-Identifier: MPL-2.0 */
/* The ten-channel input presented as a plain stereo one (usb.c's FELUCCA_UAC_2CH, included there; the switch is
 * usb_uac_stereo). At 44.1 kHz uac_tap writes the master's frames into the ring as they go out: nothing is converted. At
 * 48 kHz the chip's converter makes 160 frames of every 147, a job a half (fm1_srcs.h, the code Bluetooth's conversion runs
 * on too): uac_tap puts the render's half in one of UA_SRC_Q buffers, and TIMER5's poll (uac_src_poll, every 0.1 ms, never
 * waiting) collects the job that is done, 278 or 279 frames, and starts the next half. The job writes at the ring's own next
 * slots, so there is no queue behind it as Bluetooth's, and the CPU copies only what went past the ring's end.
 * Who writes what: the render uac.feed, ut.iw and at 44.1 kHz ua_w; TIMER5 ut.ir, ua_srcs' jobs and at 48 kHz ua_w.
 * A (re)start (uac.go 0 to 1, the render) resets them all, and only with no job of ours out: a job can not be stopped
 * and writes in the lent block until it is over. Whatever ends a stream (another alt, rate or configuration, a bus reset,
 * the switch, the block taken back) sets uac.go 0, and the poll drops what a job then brings; until it has, the input
 * sends silence. So a job's frames are always of the stream that started it. The ring's level: the frames out are 160 for
 * 147 in exactly (the phase runs on over the jobs), and the packets take the same ratio of the same crystal (uac_size). */
#define UA_SRC_JOB 82u           /* 48 kHz: the frames sent while a job runs (1.6 ms, measured rate, and a poll), more priming */
#define UA2_PRIME48 (UA_PRIME48 + UA_SRC_JOB)
/* the most frames in hand when a render may still feed: a half more than the ten channels' ring allows, so two renders that
 * come together (the audio ring catching up after a flash write) lose nothing */
#define UA2_FULL UA_N
#define UA2_FULL48 (UA2_FULL * 160u / 147u + UA_SRC_JOB)
_Static_assert(UA2_FULL48 + UA_REND48 + UA_MAXF48 < UA2_N, "the stereo ring holds the most in hand, a job and a packet");
_Static_assert(UA2_FULL + HALF_FRAMES + UA_MAXF < UA2_N, "... and at 44.1 kHz");
_Static_assert(UA_SRC_ROOM > UA_REND48, "a job's output never fills its room: it ends when its input is used");
#define UT_MEM() struct ua_two_mem *const m = (struct ua_two_mem *)(void *)ua_mem
static struct {
    volatile uint32_t iw, ir;    /* halves given to the converter, and taken by it (their difference: waiting or in work) */
    uint32_t in_n;               /* frames of the half uac_tap is filling */
    uint32_t at;                 /* the ring's slot the job writes from */
} ut;

static void uac_two_start(void)                         /* uac_render_start's */
{
    const uint32_t r48 = uac.r48;
    uint32_t i, r = ua_r, prime = r48 ? UA2_PRIME48 : UA_PRIME;
    UT_MEM();
    uac.feed = uac.alt && usb.config && uac.flowing && m != 0;
    if (!uac.feed) {
        uac.go = 0;
        return;
    }
    if (uac.go && uac.ring48 == r48) {
        const uint32_t q = ut.iw - ut.ir;
        if (r48 ? q >= UA_SRC_Q || ua_fill(ua_w, r) + q * UA_REND48 > UA2_FULL48 : ua_fill(ua_w, r) > UA2_FULL) {
            uac.overruns++;                             /* nobody reads (or the converter stands): drop the half */
            uac.feed = 0;
        }
        return;
    }
    uac.go = 0;
    RING_PUBLISH();
    if (r48 ? !fm1_srcs_ready(&ua_srcs) : fm1_srcs_job == &ua_srcs) {
        uac.feed = 0;                                   /* a job still runs (the last stream's, or Bluetooth's): silence */
        return;
    }
    for (i = 0; i < prime; i++)                         /* (re)start: silence ahead, then this render */
        m->ring[(r + i) % UA2_N] = 0;
    ua_srcs.hist = m->hist;
    ua_srcs.ratio = FM1_SRC_RATIO(160u, 147u);
    fm1_srcs_again(&ua_srcs);
    ut.iw = ut.ir = ut.in_n = 0;
    uac.ring48 = (uint8_t)r48;
    ua_w = ua_add(r, prime);
    RING_PUBLISH();
    uac.go = 1;
}

static inline __attribute__((always_inline)) uint32_t ua_frame(const int32_t *x)
{                                                       /* a frame, 24-bit as the I2S takes it, as the packet carries it */
    return (uint32_t)(uint16_t)uac_s16((x[0] + 128) >> 8) | (uint32_t)uac_s16((x[1] + 128) >> 8) << 16;
}
static void uac_two_tap(const int32_t *out, uint32_t n) /* uac_tap's (this render feeds: uac_two_start) */
{
    uint32_t i, w, k;
    UT_MEM();
    if (uac.ring48) {
        uint32_t *d = m->in[ut.iw % UA_SRC_Q] + ut.in_n;
        if (n > HALF_FRAMES - ut.in_n)
            n = HALF_FRAMES - ut.in_n;
        for (i = 0; i < n; i++)
            d[i] = ua_frame(out + 2u * i);
        ut.in_n += n;
        if (ut.in_n == HALF_FRAMES) {
            ut.in_n = 0;
            RING_PUBLISH();
            ut.iw++;                                    /* (TIMER5 starts it) */
        }
        return;
    }
    w = ua_w;
    for (i = 0, k = w % UA2_N; i < n; i++, k = k + 1u == UA2_N ? 0u : k + 1u)
        m->ring[k] = ua_frame(out + 2u * i);
    RING_PUBLISH();
    ua_w = ua_add(w, n);
}

static void uac_src_poll(void)                          /* TIMER5, whatever the port does: the converter's jobs */
{
    uint32_t k, i;
    UT_MEM();
    const uint32_t on = uac.go && uac.ring48 && m, had = fm1_srcs_job == &ua_srcs;
    if ((!had && (!on || ut.ir == ut.iw)) || fm1_srcs_collect(&ua_srcs, 0, &k) == SRCS_RUNS || !on)
        return;                                         /* (!on: a job of a stream that is over, dropped) */
    if (had) {
        for (i = UA2_N; i < ut.at + k; i++)             /* past the ring's end: to its start */
            m->ring[i - UA2_N] = m->ring[i];
        RING_PUBLISH();
        ua_w = ua_add(ua_w, k);
        ut.ir++;
    }
    if (ut.ir == ut.iw)
        return;
    ut.at = ua_w % UA2_N;
    fm1_srcs_start(&ua_srcs, (const int16_t *)m->in[ut.ir % UA_SRC_Q], HALF_FRAMES, (int16_t *)(m->ring + ut.at), UA_SRC_ROOM);
}

static uint32_t uac_two_packet(uint32_t *d)             /* uac_packet's, a frame a word */
{
    uint32_t n = uac_size(), r, fill, h, k, i, at, last;
    UT_MEM();
    if (!uac.go || !m) {
        for (i = 0; i < n; i++)
            d[i] = 0;
        return n;
    }
    r = ua_r;
    fill = ua_fill(ua_w, r);
    RING_PUBLISH();
    if (fill < uac.fill_lo)
        uac.fill_lo = fill;
    if (fill > uac.fill_hi)
        uac.fill_hi = fill;
    last = (uint32_t)(uint16_t)ua_last[0] | (uint32_t)(uint16_t)ua_last[1] << 16;
    h = uac.owe < n ? uac.owe : n;                      /* the rest of a hold first */
    uac.owe -= h;
    for (i = 0; i < h; i++)
        d[i] = last;
    k = fill < n - h ? fill : n - h;
    for (at = r % UA2_N; i < h + k; i++, at = at + 1u == UA2_N ? 0u : at + 1u)
        d[i] = m->ring[at];
    if (i < n) {                                        /* dry: hold the last frame, UA_HOLD more */
        uac.underruns++;
        uac.owe = UA_HOLD;
        last = i ? d[i - 1u] : last;
        for (; i < n; i++)
            d[i] = last;
    }
    ua_last[0] = (int16_t)d[n - 1u], ua_last[1] = (int16_t)(d[n - 1u] >> 16);
    RING_PUBLISH();
    ua_r = ua_add(r, k);
    uac.pkts++;
    uac.frames += n;
    return n;
}
