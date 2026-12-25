/* SPDX-License-Identifier: MPL-2.0 */
/* (local fork, rated-320: RATED-320.md "Undo"; from the 2026-10-24 work, tag
 * undo-patches-20261024) LOOM-8's undo history: stages in one buffer, oldest first from offset 0, free space always at
 * the end. A stage is a header (its key, its state, its size) and a body. While open (the change going on) the body is
 * a raw copy of its regions from before; closing turns it into a patch, runs of [offset u16][len u16][before], or keeps
 * the raw copy (a swap stage) when the patch is no smaller or has no room. Undo and redo swap a run's bytes with the
 * live ones (the stage then holds the other side): only what the stage changed, so changes made outside undo are
 * kept. A whole region's run is [offset][len][after][before], written, not swapped: the live set may have grown
 * past the run since (a lock added outside any stage), and a swap could not keep it. A cursor counts the undone
 * stages at the top; a new stage drops them. At most UNDO_N stages; the newest UNDO_FLOOR are never evicted (the
 * buffer holds that many of the largest). Two stages can be joined (UH_JOIN): they undo, redo and evict together, and
 * the floor guarantees the newest group whole. No allocation: the caller names its regions at open, close and apply
 * (the same ones, in the same order). */
#include <stdint.h>

#ifndef UH_BYTES
#define UH_BYTES 2544u                      /* (pages.c sets it: UNDO_FLOOR of the largest stage) */
#endif
#ifndef CR_UNDO
#define CR_UNDO                             /* (app.h places it: the cache RAM) */
#endif
#ifndef UNDO_N
#define UNDO_N 16                           /* stages at most */
#endif
#ifndef UNDO_FLOOR
#define UNDO_FLOOR 3                        /* stages never evicted: the newest, whatever their size */
#endif
typedef struct { void *p; uint16_t n; uint8_t whole; } uh_reg_t;   /* a region; whole: changed at all = all of it
                                                                     * (up to the zeros both sides end in) */
typedef struct { uint8_t kind, trk, n, pt; } uh_key_t;

/* header: kind, trk, n, pt, then size (header included) in 14 bits and the state in the top 2 (a U_ARR copy of
 * 2,532 B fits beside it) */
#define UH_HDR 6u
enum { UH_OPEN, UH_PATCH, UH_SWAP };
#define UH_RUN 4u                            /* a run's header: offset, length (then the bytes) */
typedef char uh_fits[UH_BYTES < 16384u ? 1 : -1];   /* a size fits its 14 bits */

static uint8_t uh_buf[UH_BYTES] CR_UNDO;
static uint16_t uh_used;                     /* bytes held */
static uint8_t uh_nst, uh_undone;            /* stages held; the undone ones among them (at the top) */
static uint8_t uh_pushed;                    /* the open stage's opening pushed older ones out */
static uint8_t uh_keep;                      /* (the caller's, around a close) a stage that changed nothing is kept too:
                                              * a browse's (ui.c band_preset), whose BR_TOP says the newest stage is its
                                              * own. Dropped, the next turn would take back the step before it */

static uint32_t uh_size(uint32_t at) { return (uint32_t)(uh_buf[at + 4] | (uh_buf[at + 5] & 0x3f) << 8); }
static int uh_state(uint32_t at) { return uh_buf[at + 5] >> 6; }
static void uh_set(uint32_t at, uint32_t size, int state)
{
    uh_buf[at + 4] = (uint8_t)size;
    uh_buf[at + 5] = (uint8_t)(size >> 8 | (uint32_t)state << 6);
}
static uint32_t uh_at(int i)                 /* stage i's offset (0: the oldest) */
{
    uint32_t at = 0;
    while (i-- > 0)
        at += uh_size(at);
    return at;
}
static uint32_t uh_total(const uh_reg_t *r, int nr)
{
    uint32_t n = 0;
    for (int i = 0; i < nr; i++)
        n += r[i].n;
    return n;
}

static void uh_down(uint8_t *d, const uint8_t *s, uint32_t n)   /* bytes moved down the buffer (the FM-1's libc has
                                                                 * no memmove) */
{
    while (n--)
        *d++ = *s++;
}
static void uh_clear(void)
{
    uh_used = 0;
    uh_nst = 0;
    uh_undone = 0;
    uh_pushed = 0;
}
#define UH_JOIN 0x80u                        /* in a stage's kind: joined to the stage below (one undo takes both;
                                              * a group is two stages at most) */
static int uh_group0(void)                   /* the oldest group's stages: 2 when stage 1 is joined to stage 0 */
{
    return uh_nst > 1 && (uh_buf[uh_at(1)] & UH_JOIN) ? 2 : 1;
}
static int uh_joined(int redo)               /* the stage the next undo (redo) takes has the join bit */
{
    int i = redo ? uh_nst - uh_undone : uh_nst - 1 - uh_undone;
    if (redo ? !uh_undone : uh_undone >= uh_nst)
        return 0;
    return (uh_buf[uh_at(i)] & UH_JOIN) != 0;
}
static void uh_evict(void)                   /* the oldest group goes; the rest move down */
{
    uint32_t n = 0;
    int k = uh_group0();                     /* (counted first: once one has gone, the next is the oldest) */
    for (int i = 0; i < k; i++)
        n += uh_size(n);                     /* (each size at the offset the ones before it end at) */
    uh_down(uh_buf, uh_buf + n, uh_used - n);
    uh_used = (uint16_t)(uh_used - n);
    uh_nst = (uint8_t)(uh_nst - k);
}
static int uh_open(uh_key_t k, const uh_reg_t *r, int nr)
{
    uint32_t n = UH_HDR + uh_total(r, nr), at;
    if (n > UH_BYTES) {                      /* a change kept from no stage: the older ones can't be trusted */
        uh_clear();
        return 0;
    }
    if (uh_undone) {                         /* a new change: what was undone can't come back */
        uh_used = (uint16_t)uh_at(uh_nst - uh_undone);
        uh_nst = (uint8_t)(uh_nst - uh_undone);
        uh_undone = 0;
    }
    if (uh_nst && uh_state(at = uh_at(uh_nst - 1)) == UH_OPEN)
        uh_set(at, uh_size(at), UH_SWAP);   /* left open (not closed): its raw copy still undoes it */
    uh_pushed = 0;
    while (uh_used + n > UH_BYTES || uh_nst >= UNDO_N) {   /* (never into the floor: UH_BYTES holds it) */
        uh_evict();
        uh_pushed = 1;
    }
    at = uh_used;
    if ((k.kind & UH_JOIN) && (!uh_nst || (uh_buf[uh_at(uh_nst - 1)] & UH_JOIN)))
        k.kind &= (uint8_t)~UH_JOIN;         /* no stage below, or it is itself joined: two at most */
    uh_buf[at] = k.kind;
    uh_buf[at + 1] = k.trk;
    uh_buf[at + 2] = k.n;
    uh_buf[at + 3] = k.pt;
    uh_set(at, n, UH_OPEN);
    at += UH_HDR;
    for (int i = 0; i < nr; i++) {
        memcpy(uh_buf + at, r[i].p, r[i].n);
        at += r[i].n;
    }
    uh_used = (uint16_t)(uh_used + n);
    uh_nst++;
    return 1;
}
/* Read-only view of the newest stage's raw body while it is open: its key must be exactly want, its state UH_OPEN
 * (not closed, swapped or undone) and its body the two named regions (n0 bytes, then n1 bytes when want->n says the
 * stage has a second region; otherwise n0 alone). 0: not such an open stage. The pointer lives in uh_buf until the
 * next open, close, apply or eviction: uh_evict compacts the buffer, so copy out any value before an allocation that
 * may evict (hit_intern's uh_drop_for_room). Never keep it across events or read a closed patch instead. */
static const uint8_t *uh_open_body(const uh_key_t *want, uint32_t n0, uint32_t n1)
{
    uint32_t at, n;
    if (!want || (!want->n && n1) || !uh_nst || uh_undone || uh_state(at = uh_at(uh_nst - 1)) != UH_OPEN)
        return 0;
    if ((uh_buf[at] & (uint8_t)~UH_JOIN) != want->kind || uh_buf[at + 1] != want->trk ||
        uh_buf[at + 2] != want->n || uh_buf[at + 3] != want->pt)
        return 0;
    n = uh_size(at) - UH_HDR;
    if (n != n0 + (want->n ? n1 : 0u))
        return 0;
    return uh_buf + at + UH_HDR;
}
static int uh_open_key(uh_key_t *k)
{
    uint32_t at;
    if (!uh_nst || uh_undone || uh_state(at = uh_at(uh_nst - 1)) != UH_OPEN)
        return 0;
    k->kind = uh_buf[at] & (uint8_t)~UH_JOIN;
    k->trk = uh_buf[at + 1];
    k->n = uh_buf[at + 2];
    k->pt = uh_buf[at + 3];
    return 1;
}
static void uh_run(uint8_t *out, uint32_t off, const uint8_t *after, const uint8_t *before, uint32_t n)
{                                            /* (after 0: a swapped run, the before bytes only) */
    out[0] = (uint8_t)off;
    out[1] = (uint8_t)(off >> 8);
    out[2] = (uint8_t)n;
    out[3] = (uint8_t)(n >> 8);
    if (after) {
        memcpy(out + UH_RUN, after, n);
        out += n;
    }
    memcpy(out + UH_RUN, before, n);
}
static uint32_t uh_diff(const uint8_t *raw, const uh_reg_t *r, int nr, uint8_t *out, uint32_t cap)   /* the
                                  * patch's size, and built into out when there is one (never over raw; a run past cap
                                  * bytes of out is counted, not written: live bytes may change between two reads) */
{
    uint32_t size = 0, off = 0;
    for (int k = 0; k < nr; k++) {
        const uint8_t *was = raw + off, *live = r[k].p;
        uint32_t n = r[k].n, i = 0, j;
        if (r[k].whole) {                    /* one run or none: from its start to the last byte either side
                                              * holds (zeros past both, padding, never written) */
            if (memcmp(was, live, n)) {
                uint32_t e = n;
                while (!was[e - 1] && !live[e - 1])
                    e--;
                if (out && size + UH_RUN + 2 * e <= cap)
                    uh_run(out + size, off, live, was, e);
                size += UH_RUN + 2 * e;
            }
            off += n;
            continue;
        }
        while (i < n) {                      /* runs of changed bytes, unchanged ones never written back */
            if (was[i] == live[i]) {
                i++;
                continue;
            }
            for (j = i; j < n && was[j] != live[j]; j++)
                ;
            if (out && size + UH_RUN + (j - i) <= cap)
                uh_run(out + size, off + i, 0, was + i, j - i);
            size += UH_RUN + (j - i);
            i = j;
        }
        off += n;
    }
    return size;
}
static int uh_close(const uh_reg_t *r, int nr)   /* 0: what it closed changed nothing and is gone (a join must not
                                                  * land on an older stage then); 1: a stage is there */
{
    uint32_t at, raw, n, p;
    if (!uh_nst || uh_undone || uh_state(at = uh_at(uh_nst - 1)) != UH_OPEN)
        return 1;
    n = uh_size(at) - UH_HDR;
    if (n != uh_total(r, nr)) {              /* not the regions it opened on: keep the copy as it is */
        uh_set(at, n + UH_HDR, UH_SWAP);
        return 1;
    }
    p = uh_diff(uh_buf + at + UH_HDR, r, nr, 0, 0);
    if (!p && (uh_keep || (uh_pushed && uh_nst <= UNDO_FLOOR))) {   /* nothing changed, but its opening pushed one
                                             * out: kept (an undo of it does nothing), so the floor's three stay */
        uh_set(at, n + UH_HDR, UH_SWAP);
        return 1;
    }
    if (!p) {                                /* nothing changed: no stage */
        uh_used = (uint16_t)at;
        uh_nst--;
        return 0;
    }
    if (p >= n || UH_HDR + n + p > UH_BYTES) {   /* no smaller, or no room to build it even alone: the raw copy */
        uh_set(at, n + UH_HDR, UH_SWAP);
        return 1;
    }
    while (uh_used + p > UH_BYTES) {         /* room after the raw copy to build in: the oldest go, never the floor */
        if (uh_nst - uh_group0() < UNDO_FLOOR) {
            uh_set(at, n + UH_HDR, UH_SWAP);
            return 1;
        }
        uh_evict();
        at = uh_at(uh_nst - 1);
    }
    raw = at + UH_HDR;
#ifdef UH_TEST_BETWEEN
    UH_TEST_BETWEEN();
#endif
    if (uh_diff(uh_buf + raw, r, nr, uh_buf + raw + n, UH_BYTES - (raw + n)) != p) {   /* (live bytes changed
                                             * between the two reads: the copy, still whole before the build, stays) */
        uh_set(at, n + UH_HDR, UH_SWAP);
        return 1;
    }
    uh_down(uh_buf + raw, uh_buf + raw + n, p);
    uh_set(at, UH_HDR + p, UH_PATCH);
    uh_used = (uint16_t)(raw + p);
    return 1;
}
static int uh_peek(int redo, uh_key_t *k)
{
    int i = redo ? uh_nst - uh_undone : uh_nst - 1 - uh_undone;
    uint32_t at;
    if (redo ? !uh_undone : uh_undone >= uh_nst)
        return 0;
    at = uh_at(i);
    k->kind = uh_buf[at] & (uint8_t)~UH_JOIN;
    k->trk = uh_buf[at + 1];
    k->n = uh_buf[at + 2];
    k->pt = uh_buf[at + 3];
    return 1;
}
static void uh_apply(int redo, const uh_reg_t *r, int nr)
{
    uint32_t at, end, b;
    if (redo ? !uh_undone : uh_undone >= uh_nst)
        return;
    at = uh_at(redo ? uh_nst - uh_undone : uh_nst - 1 - uh_undone);
    end = at + uh_size(at);
    b = at + UH_HDR;
    if (uh_state(at) == UH_PATCH) {
        while (b < end) {
            uint32_t off = uh_buf[b] | uh_buf[b + 1] << 8, n = uh_buf[b + 2] | uh_buf[b + 3] << 8;
            uint32_t len = n;
            for (int k = 0; k < nr; off -= r[k].n, k++)
                if (off < r[k].n) {          /* a run never crosses regions */
                    if (r[k].whole) {        /* written: after, or before */
                        len = 2 * n;
                        if (off + n <= r[k].n)
                            memcpy((uint8_t *)r[k].p + off, uh_buf + b + UH_RUN + (redo ? 0 : n), n);
                    } else if (off + n <= r[k].n)   /* swapped: the stage then holds the other side */
                        for (uint8_t *x = (uint8_t *)r[k].p + off, *y = uh_buf + b + UH_RUN, *e = y + n; y < e;
                             x++, y++) {
                            uint8_t c = *x;
                            *x = *y;
                            *y = c;
                        }
                    break;
                }
            b += UH_RUN + len;
        }
    } else if (end - b == uh_total(r, nr)) { /* a swap (or one left open: its copy is the before) */
        for (int k = 0; k < nr; k++)
            for (uint8_t *x = r[k].p, *y = x + r[k].n; x < y; x++, b++) {
                uint8_t c = *x;
                *x = uh_buf[b];
                uh_buf[b] = c;
            }
        uh_set(at, uh_size(at), UH_SWAP);
    }
    uh_undone = (uint8_t)(redo ? uh_undone - 1 : uh_undone + 1);
}
static int uh_count(void) { return uh_nst; }
static void uh_keep_full(void)               /* the open stage kept whole, never closed (a take going on past the
                                              * next stage: undoing it takes all of it) */
{
    uint32_t at;
    if (uh_nst && !uh_undone && uh_state(at = uh_at(uh_nst - 1)) == UH_OPEN)
        uh_set(at, uh_size(at), UH_SWAP);
}
static int uh_abort(void)                    /* the newest open stage dropped without a diff (a preview that returned
                                              * to where the pattern was): 1 dropped, 0 no open stage */
{
    uint32_t at;
    if (!uh_nst || uh_undone || uh_state(at = uh_at(uh_nst - 1)) != UH_OPEN)
        return 0;
    uh_used = (uint16_t)at;
    uh_nst--;
    return 1;
}
static int uh_drop_for_room(void)            /* one stage less: an undone one first, else the oldest, never the newest
                                              * UNDO_FLOOR; 0: none may go */
{
    if (uh_undone) {                         /* (an undone group goes whole: no half a redo left) */
        int k = uh_undone > 1 && (uh_buf[uh_at(uh_nst - 1)] & UH_JOIN) ? 2 : 1;
        uh_nst = (uint8_t)(uh_nst - k);
        uh_undone = (uint8_t)(uh_undone - k);
        uh_used = (uint16_t)uh_at(uh_nst);
        return 1;
    }
    if (uh_nst - uh_group0() < UNDO_FLOOR)   /* (a group goes whole: never split into the floor) */
        return 0;
    uh_evict();
    return 1;
}
static const uint8_t *uh_body(int i, uint32_t *n, int *state, uh_key_t *k)   /* stage i's body (0: the oldest), 0
                                              * past the last: a raw copy (open, swap) or the runs (patch) */
{
    uint32_t at;
    if (i < 0 || i >= uh_nst)
        return 0;
    at = uh_at(i);
    k->kind = uh_buf[at] & (uint8_t)~UH_JOIN;
    k->trk = uh_buf[at + 1];
    k->n = uh_buf[at + 2];
    k->pt = uh_buf[at + 3];
    *n = uh_size(at) - UH_HDR;
    *state = uh_state(at);
    return uh_buf + at + UH_HDR;
}
static void uh_stats(int *done, int *undone, uint32_t *used, uint32_t *largest)
{
    uint32_t at = 0, big = 0;
    for (int i = 0; i < uh_nst; i++) {
        uint32_t n = uh_size(at);
        if (n > big)
            big = n;
        at += n;
    }
    *done = uh_nst - uh_undone;
    *undone = uh_undone;
    *used = uh_used;
    *largest = big;
}
