/* SPDX-License-Identifier: MPL-2.0 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../device/bta_retry.h"
int main(void)
{
    bta_retry_t r = {0};
    assert(!bta_retry_poll(&r, 50000, 1, 0, 1));
    bta_retry_start(&r);
    assert(!bta_retry_poll(&r, 100, 0, 0, 1));
    assert(!bta_retry_poll(&r, 20000, 0, 0, 1)); /* an active attempt never gets interrupted */
    assert(!bta_retry_poll(&r, 30000, 1, 0, 1)); /* delay starts at failure, not paging */
    assert(!bta_retry_poll(&r, 32999, 1, 0, 1));
    assert(bta_retry_poll(&r, 33000, 1, 0, 1) == 1 && r.attempt == 2);
    assert(!bta_retry_poll(&r, 50000, 0, 0, 1));
    assert(!bta_retry_poll(&r, 60000, 1, 0, 1));
    assert(!bta_retry_poll(&r, 65999, 1, 0, 1));
    assert(bta_retry_poll(&r, 66000, 1, 0, 1) == 1 && r.attempt == 3);
    assert(bta_retry_poll(&r, 70000, 1, 0, 1) == -1 && !r.attempt);
    assert(!bta_retry_poll(&r, 99999, 1, 0, 1)); /* no fourth attempt */
    bta_retry_start(&r);
    assert(!bta_retry_poll(&r, 100, 1, 0, 1));
    assert(!bta_retry_poll(&r, 4000, 0, 1, 1) && !r.attempt); /* success cancels */
    bta_retry_start(&r);
    assert(bta_retry_poll(&r, 0, 0, 0, 0) == -1 && !r.attempt);
    bta_retry_start(&r);
    assert(!bta_retry_poll(&r, UINT32_MAX - 999u, 1, 0, 1));
    assert(!bta_retry_poll(&r, 1999u, 1, 0, 1));
    assert(bta_retry_poll(&r, 2000u, 1, 0, 1) == 1); /* wrap */
    bta_retry_stop(&r); /* off / scan / hangup / forget cancel */
    assert(!bta_retry_poll(&r, 9000, 1, 0, 1));
    bta_retry_start(&r); /* a new explicit reconnect gets a fresh budget */
    assert(r.attempt == 1 && !r.waiting);
    {   /* the link's own lines: one when it starts streaming (to whom), one when it stops, nothing in between */
        uint8_t was = 0;
        const uint8_t a[6] = {0x56, 0x34, 0x12, 0xBC, 0x9A, 0x78};  /* (air order: LAP first) */
        char out[40];
        assert(!bta_stream_say(&was, 0, a, "A2+", out));
        assert(bta_stream_say(&was, 1, a, "A2+", out) && !strcmp(out, "audio: streaming to A2+"));
        assert(!bta_stream_say(&was, 1, a, "A2+", out));
        assert(bta_stream_say(&was, 0, a, "A2+", out) && !strcmp(out, "audio: stream ended"));
        assert(bta_stream_say(&was, 1, a, "", out) && !strcmp(out, "audio: streaming to 78:9A:BC:12:34:56"));
        assert(bta_stream_say(&was, 0, a, 0, out));
        assert(bta_stream_say(&was, 1, a, 0, out) && !strcmp(out, "audio: streaming to 78:9A:BC:12:34:56"));
        assert(bta_stream_say(&was, 0, a, "Sixteen-chars-xx", out) && bta_stream_say(&was, 1, a, "Sixteen-chars-xx", out)
               && !strcmp(out, "audio: streaming to Sixteen-chars-xx") && strlen(out) < sizeof out);
    }
    puts("bta_retry: all passed");
    return 0;
}
