/* SPDX-License-Identifier: MPL-2.0 */
/* One reconnect budget, shared by boot/manual reconnect and the page after pairing.
 * Three attempts total. Wait 3 s and 6 s after failure, never while an attempt is active. */
#pragma once
#include <stdint.h>
typedef struct { uint32_t failed_at; uint8_t attempt, waiting; } bta_retry_t;
static void bta_retry_stop(bta_retry_t *r) { r->attempt = r->waiting = 0; }
static void bta_retry_start(bta_retry_t *r) { r->attempt = 1; r->waiting = 0; }
/* 1: page again; -1: exhausted; 0: no action. Unsigned elapsed time tolerates timer wrap. */
static int bta_retry_poll(bta_retry_t *r, uint32_t now, int failed, int streaming, int remembered)
{
    if (!r->attempt)
        return 0;
    if (streaming) {
        bta_retry_stop(r);
        return 0;
    }
    if (!remembered || (failed && r->attempt >= 3u)) {
        bta_retry_stop(r);
        return -1;
    }
    if (!failed) {
        r->waiting = 0;
        return 0;
    }
    if (!r->waiting) {
        r->failed_at = now;
        r->waiting = 1;
        return 0;
    }
    if (now - r->failed_at < (3000u << (r->attempt - 1u)))
        return 0;
    r->attempt++;
    r->waiting = 0;
    return 1;
}
/* The link's own log lines (the retries say only what failed): 1 and out written when it starts streaming ("audio:
 * streaming to NAME", the remembered device's name, else its address as printed, NAP first) or stops ("audio: stream
 * ended"); 0 in between. was: the last state, kept by the caller. out: 38 bytes at most (a 16-character name). */
static int bta_stream_say(uint8_t *was, int streaming, const uint8_t addr[6], const char *name, char *out)
{
    const char *t = streaming ? "audio: streaming to " : "audio: stream ended";
    if (!streaming == !*was)
        return 0;
    *was = (uint8_t)!!streaming;
    while (*t)
        *out++ = *t++;
    if (streaming && name && *name)
        for (int i = 0; i < 16 && name[i]; i++)
            *out++ = name[i];
    else if (streaming)
        for (int i = 5; i >= 0; i--) {
            *out++ = "0123456789ABCDEF"[addr[i] >> 4];
            *out++ = "0123456789ABCDEF"[addr[i] & 15u];
            if (i)
                *out++ = ':';
        }
    *out = 0;
    return 1;
}
