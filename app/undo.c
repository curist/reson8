/* SPDX-License-Identifier: MPL-2.0 */
/* (local fork, rated-320, from the 2026-10-24 work, tag
 * undo-patches-20261024) LOOM-8's undo history: stages in one buffer, oldest first from offset 0, free space always at
 * the end. A stage is a header (its key, its state, its size) and a body. While open (the change going on) the body is
 * a raw copy of its regions from before; closing turns it into a patch, runs of [offset u16][len u16][before], or keeps
 * the raw copy (a swap stage) when the patch is no smaller or has no room. Undo and redo swap a run's bytes with the
 * live ones (the stage then holds the other side): only what the stage changed, so changes made outside undo are
 * kept. After its regions a stage may hold records (UH_REC), the caller's to add, drop and swap with what they stand
 * for, in any state of the stage: UH_RHEAD bytes each, the first byte's top five bits how many fours of bytes follow
 * (16 at most: 70 bytes, a lane), or UH_R15 as the first byte and 15 in all (a step). A cursor counts the undone stages
 * at the top; a new stage drops them. At most UNDO_N stages; the newest UNDO_FLOOR are never evicted (the buffer holds
 * that many of the largest without records) but by a stage whose records need their room, or for want of the room
 * records took. Two stages can be joined (UH_JOIN): they undo, redo and evict together, unless the upper's records leave
 * the lower no room. No allocation: the caller names its regions at open, close and apply (the same ones, in the same
 * order). */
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
#define UH_REC 0x80u                        /* a key's n: the stage takes records */
#define UH_RHEAD 6u
#define UH_R15 5u
#define UH_RLEN(p) ((p)[0] == UH_R15 ? 15u : UH_RHEAD + ((p)[0] >> 3) * 4u)
typedef struct { void *p; uint16_t n; } uh_reg_t;   /* a region */
typedef struct { uint8_t kind, trk, n, pt; } uh_key_t;   /* (as it lies in a header) */

/* header: kind, trk, n, pt, then size (header included) in 14 bits and the state in the top 2 (a U_ARR copy of
 * 2,532 B fits beside it), then its records' bytes among them */
#define UH_HDR 8u
enum { UH_OPEN, UH_PATCH, UH_SWAP };
#define UH_RUN 4u                            /* a run's header: offset, length (then the bytes) */
typedef char uh_fits[UH_BYTES < 16384u ? 1 : -1];   /* a size fits its 14 bits */

static uint8_t uh_buf[UH_BYTES] CR_UNDO;
static uint16_t uh_used;                     /* bytes held */
static uint8_t uh_nst, uh_undone;            /* stages held; the undone ones among them (at the top) */
static uint8_t uh_pushed;                    /* the open stage's opening pushed older ones out */
static uint8_t uh_try;                       /* (the caller's, around an open) the stage may be dropped again (uh_abort): the
                                              * undone ones stay under it until uh_settle, if there is room */
static uint8_t uh_held;                      /* the undone stages so kept, right below the newest */
static uint8_t uh_keep;                      /* (the caller's, around a close) a stage that changed nothing is kept too:
                                              * a browse's (ui/presets.c band_preset), whose BR_TOP says the newest stage is its
                                              * own. Dropped, the next turn would take back the step before it */
static uint8_t uh_spare = 0xFF;              /* (the caller's) a kind whose stage, the oldest, stays while another can go in
                                              * its place: a take's while it records. 0xFF none */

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
static void uh_key(int i, uh_key_t *k)       /* stage i's key */
{
    memcpy(k, uh_buf + uh_at(i), sizeof *k);
    k->kind &= 0x7f;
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
static void uh_cut(uint32_t at, uint32_t n)  /* n bytes at offset at go; the rest move down */
{
    uh_down(uh_buf + at, uh_buf + at + n, uh_used - at - n);
    uh_used = (uint16_t)(uh_used - n);
}
static uint32_t uh_recs(uint32_t at)         /* the bytes of the records of the stage at offset at */
{
    return (uint32_t)(uh_buf[at + 6] | uh_buf[at + 7] << 8);
}
static void uh_cut_stages(int j, int k)      /* the k stages from j go, the ones above move down */
{
    const uint32_t at = uh_at(j);
    uh_cut(at, uh_at(j + k) - at);
    uh_nst = (uint8_t)(uh_nst - k);
}
static void uh_settle(void)                  /* the newest stage stays: the undone ones kept under it go */
{
    uh_cut_stages(uh_nst - 1 - uh_held, uh_held);
    uh_held = 0;
}
static void uh_clear(void)
{
    uh_used = 0;
    uh_nst = 0;
    uh_undone = 0;
    uh_held = 0;
    uh_pushed = 0;
}
#define UH_JOIN 0x80u                        /* in a stage's kind: joined to the stage below (one undo takes both;
                                              * a group is two stages at most) */
static int uh_group(int i)                   /* the stages of the group whose lower one is stage i */
{
    return i + 1 < uh_nst && (uh_buf[uh_at(i + 1)] & UH_JOIN) ? 2 : 1;
}
static int uh_next(void) { return uh_nst - 1 - uh_undone; }   /* the stage the next undo takes (the open one; or the one
                                              * below the undone ones, which move as its records come and go) */
static int uh_which(int redo)                /* the stage the next undo (redo 1: redo) takes; -1 none */
{
    const int i = uh_next() + redo;
    return i < uh_nst ? i : -1;
}
static int uh_joined(int redo)               /* it has the join bit */
{
    const int i = uh_which(redo);
    return i >= 0 && uh_buf[uh_at(i)] >> 7;
}
static int uh_evict(int i)                   /* the oldest group under stage i goes (uh_spare's not, while another can):
                                              * how many stages went */
{
    int j = i > 1 && (uh_buf[0] & 0x7f) == uh_spare, k = uh_group(j);
    if (j + k > i)
        j = 0, k = uh_group(0);
    uh_cut_stages(j, k);
    return k;
}
static void uh_drop(int i)                   /* stage i alone goes; the one joined to it stays, joined to none */
{
    if (i + 1 < uh_nst)
        uh_buf[uh_at(i + 1)] &= 0x7f;
    uh_cut_stages(i, 1);
}
static void uh_undone_go(int k)              /* the last k to redo go */
{
    uh_undone = (uint8_t)(uh_undone - k);
    uh_cut_stages(uh_nst - k, k);
}
static void uh_top_go(void)                  /* the undone stages at the top, the last to redo: its group whole, so no half
                                              * a redo is left */
{
    uh_undone_go(uh_undone > 1 && (uh_buf[uh_at(uh_nst - 1)] & UH_JOIN) ? 2 : 1);
}
static uint32_t uh_make(uh_key_t k, uint32_t n, int state, int under)   /* a new stage of n bytes, no records yet, under the
                                              * newest or (under 0) above it; what was undone goes, and the oldest for its
                                              * room. Where its body is */
{
    uint32_t at;
    uh_undone_go(uh_undone);                 /* (a new change: what was undone can't come back) */
    while (uh_used + n > UH_BYTES || uh_nst >= UNDO_N) {   /* (into the floor only for room records took: UH_BYTES
                                              * holds it without) */
        uh_evict(uh_nst - under);
        uh_pushed = 1;
    }
    at = uh_at(uh_nst - under);
    for (uint32_t i = uh_used; i-- > at;)
        uh_buf[i + n] = uh_buf[i];
    uh_used = (uint16_t)(uh_used + n);
    uh_nst++;
    memcpy(uh_buf + at, &k, sizeof k);
    uh_buf[at + 6] = uh_buf[at + 7] = 0;
    uh_set(at, n, state);
    return at + UH_HDR;
}
static int uh_open(uh_key_t k, const uh_reg_t *r, int nr)
{
    uint32_t n = UH_HDR + uh_total(r, nr), at;
    if (n > UH_BYTES) {                      /* a change kept from no stage: the older ones can't be trusted */
        uh_clear();
        return 0;
    }
    if (uh_undone && uh_try && uh_used + n <= UH_BYTES && uh_nst < UNDO_N) {
        uh_held = uh_undone;
        uh_undone = 0;
    }
    if (uh_nst && uh_state(at = uh_at(uh_nst - 1)) == UH_OPEN)
        uh_set(at, uh_size(at), UH_SWAP);   /* left open (not closed): its raw copy still undoes it */
    uh_pushed = 0;
    at = uh_make(k, n, UH_OPEN, 0);
    if ((k.kind & UH_JOIN) && (uh_nst < 2 || (uh_buf[uh_at(uh_nst - 2)] & UH_JOIN)))
        uh_buf[at - UH_HDR] &= 0x7f;         /* no stage below, or it is itself joined: two at most */
    for (int i = 0; i < nr; i++) {
        memcpy(uh_buf + at, r[i].p, r[i].n);
        at += r[i].n;
    }
    return 1;
}
/* Read-only view of the newest stage's raw body while it is open: a stage with records, its key want's (but for n) and
 * its state UH_OPEN (not closed, swapped or undone), its regions n0 bytes; 0: not such an open stage. The pointer lives
 * in uh_buf until the next open, close, apply or eviction: uh_evict compacts the buffer, so copy out any value before an
 * allocation that may evict (hit_intern's uh_drop_for_room). Never keep it across events or read a closed patch
 * instead. */
static const uint8_t *uh_open_body(const uh_key_t *want, uint32_t n0)
{
    uint32_t at;
    if (!uh_nst || uh_undone || uh_state(at = uh_at(uh_nst - 1)) != UH_OPEN)
        return 0;
    if ((uh_buf[at] & (uint8_t)~UH_JOIN) != want->kind || uh_buf[at + 1] != want->trk || !(uh_buf[at + 2] & UH_REC) ||
        uh_buf[at + 3] != want->pt || uh_size(at) - UH_HDR - uh_recs(at) != n0)
        return 0;
    return uh_buf + at + UH_HDR;
}
static int uh_open_key(uh_key_t *k)
{
    if (!uh_nst || uh_undone || uh_state(uh_at(uh_nst - 1)) != UH_OPEN)
        return 0;
    uh_key(uh_nst - 1, k);
    return 1;
}
static void uh_run(uint8_t *out, uint32_t off, const uint8_t *before, uint32_t n)
{
    out[0] = (uint8_t)off;
    out[1] = (uint8_t)(off >> 8);
    out[2] = (uint8_t)n;
    out[3] = (uint8_t)(n >> 8);
    memcpy(out + UH_RUN, before, n);
}
static uint32_t uh_diff(const uint8_t *raw, const uh_reg_t *r, int nr, uint8_t *out)   /* the patch's size,
                                  * and built into out when there is one (never over raw) */
{
    uint32_t size = 0, off = 0;
    for (int k = 0; k < nr; k++) {
        const uint8_t *was = raw + off, *live = r[k].p;
        uint32_t n = r[k].n, i = 0, j;
        while (i < n) {                      /* runs of changed bytes, unchanged ones never written back */
            if (was[i] == live[i]) {
                i++;
                continue;
            }
            for (j = i; j < n && was[j] != live[j]; j++)
                ;
            if (out)
                uh_run(out + size, off + i, was + i, j - i);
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
    uint32_t at, raw, n, p, t;               /* (t: the records' bytes, after the raw copy's n: as they are, kept) */
    if (!uh_nst || uh_undone || uh_state(at = uh_at(uh_nst - 1)) != UH_OPEN)
        return 1;
    t = uh_recs(at);
    n = uh_size(at) - UH_HDR - t;
    if (n != uh_total(r, nr)) {              /* not the regions it opened on: keep the copy as it is */
        uh_set(at, uh_size(at), UH_SWAP);
        return 1;
    }
    p = uh_diff(uh_buf + at + UH_HDR, r, nr, 0);
    if (!p && !t && (uh_keep || (uh_pushed && uh_nst <= UNDO_FLOOR))) {   /* nothing changed, but its opening pushed one
                                             * out: kept (an undo of it does nothing), so the floor's three stay */
        uh_set(at, n + UH_HDR, UH_SWAP);
        return 1;
    }
    if (!p && !t) {                          /* nothing changed: no stage */
        uh_used = (uint16_t)at;
        uh_nst--;
        return 0;
    }
    if (p >= n || UH_HDR + n + t + p > UH_BYTES) {   /* no smaller, or no room to build it even alone: the raw copy */
        uh_set(at, uh_size(at), UH_SWAP);
        return 1;
    }
    while (uh_used + p > UH_BYTES) {         /* room after the raw copy to build in: the oldest go, never the floor */
        if (uh_nst - uh_group(0) < UNDO_FLOOR) {
            uh_set(at, uh_size(at), UH_SWAP);
            return 1;
        }
        uh_evict(uh_nst - 1);
        at = uh_at(uh_nst - 1);
    }
    raw = at + UH_HDR;
    (void)uh_diff(uh_buf + raw, r, nr, uh_buf + raw + n + t);   /* (the same live bytes: the caller holds the lock) */
    uh_down(uh_buf + raw, uh_buf + raw + n + t, p);
    uh_down(uh_buf + raw + p, uh_buf + raw + n, t);
    uh_set(at, UH_HDR + p + t, UH_PATCH);
    uh_used = (uint16_t)(raw + p + t);
    return 1;
}
static int uh_peek(int redo, uh_key_t *k)
{
    const int i = uh_which(redo);
    if (i < 0)
        return 0;
    uh_key(i, k);
    return 1;
}
static void uh_xch(uint8_t *x, uint8_t *y, uint32_t n)   /* n bytes change places */
{
    for (; n--; x++, y++) {
        const uint8_t c = *x;
        *x = *y;
        *y = c;
    }
}
static void uh_apply(int redo, const uh_reg_t *r, int nr)
{
    uint32_t at, end, b;
    if (uh_which(redo) < 0)
        return;
    at = uh_at(uh_which(redo));
    end = at + uh_size(at) - uh_recs(at);
    b = at + UH_HDR;
    if (uh_state(at) == UH_PATCH) {
        while (b < end) {
            uint32_t off = uh_buf[b] | uh_buf[b + 1] << 8, n = uh_buf[b + 2] | uh_buf[b + 3] << 8;
            for (int k = 0; k < nr; off -= r[k].n, k++)
                if (off < r[k].n) {          /* a run never crosses regions */
                    if (off + n <= r[k].n)   /* swapped: the stage then holds the other side */
                        uh_xch((uint8_t *)r[k].p + off, uh_buf + b + UH_RUN, n);
                    break;
                }
            b += UH_RUN + n;
        }
    } else if (end - b == uh_total(r, nr)) { /* a swap (or one left open: its copy is the before) */
        for (int k = 0; k < nr; b += r[k].n, k++)
            uh_xch(r[k].p, uh_buf + b, r[k].n);
        uh_set(at, uh_size(at), UH_SWAP);
    }                                        /* (its records: the caller's to swap) */
    uh_undone = (uint8_t)(redo ? uh_undone - 1 : uh_undone + 1);
}
static int uh_count(void) { return uh_nst; }
static int uh_slip(uh_key_t k, int under)    /* a stage of records alone (its caller's to add), closed: the newest, or right
                                              * under the open one, which stays open. Which it is */
{
    uh_make(k, UH_HDR, UH_SWAP, under);
    return uh_nst - 1 - under;
}
static uint8_t *uh_rec(int i, uint32_t o)    /* the record o bytes into those of stage i (0: the oldest; the next one: its
                                              * UH_RLEN on); 0 past the last. Good until the buffer moves, as uh_open_body's */
{
    const uint32_t at = uh_at(i), n = uh_recs(at);
    return o < n ? uh_buf + at + uh_size(at) - n + o : 0;
}
static uint8_t *uh_rec_size(int i, uint32_t o, uint32_t was, uint32_t now)   /* stage i's record at o, was bytes long,
                                              * now now: 0 bytes before, a new one there; 0 bytes now, it goes. Room is
                                              * made for it whatever goes but the stages above: the redo kept under a stage
                                              * being tried, the oldest groups, the last redos, then the stage it is joined
                                              * to (i is another's then). The caller writes the bytes that came. The
                                              * record; 0, as it was: no room, for a stage with others above */
{
    uint32_t at, a;
    while (uh_used + now > UH_BYTES + was) {
        if (uh_held) {
            i -= uh_held;
            uh_settle();
        } else if (i >= uh_group(0))
            i -= uh_evict(i);
        else if (uh_undone)
            uh_top_go();
        else if (i)
            uh_drop(0), i = 0;
        else
            return 0;
    }
    at = uh_at(i);
    a = at + uh_size(at) - uh_recs(at) + o;
    if (now < was)
        uh_cut(a + now, was - now);
    else {
        for (uint32_t i = uh_used; i-- > a + was;)
            uh_buf[i + now - was] = uh_buf[i];
        uh_used = (uint16_t)(uh_used + now - was);
    }
    uh_set(at, uh_size(at) + now - was, uh_state(at));
    was = uh_recs(at) + now - was;
    uh_buf[at + 6] = (uint8_t)was;
    uh_buf[at + 7] = (uint8_t)(was >> 8);
    return uh_buf + a;
}
static int uh_abort(void)                    /* the newest open stage dropped without a diff (a preview that returned
                                              * to where the pattern was): 1 dropped, 0 no open stage */
{
    uint32_t at;
    if (!uh_nst || uh_undone || uh_state(at = uh_at(uh_nst - 1)) != UH_OPEN)
        return 0;
    uh_used = (uint16_t)at;
    uh_nst--;
    uh_undone = uh_held;                     /* (what was undone before it can be redone again) */
    uh_held = 0;
    return 1;
}
static int uh_drop_for_room(void)            /* one stage less: an undone one first, else the oldest, never the newest
                                              * UNDO_FLOOR; 0: none may go */
{
    if (uh_held) {
        uh_settle();
        return 1;
    }
    if (uh_undone) {
        uh_top_go();
        return 1;
    }
    if (uh_nst - uh_group(0) < UNDO_FLOOR)   /* (a group goes whole: never split into the floor) */
        return 0;
    uh_evict(uh_nst - 1);
    return 1;
}
static const uint8_t *uh_body(int i, uint32_t *n, int *state, uh_key_t *k)   /* stage i's body (0: the oldest), 0
                                              * past the last: a raw copy (open, swap) or the runs (patch), n bytes; its records follow */
{
    uint32_t at;
    if (i < 0 || i >= uh_nst)
        return 0;
    at = uh_at(i);
    uh_key(i, k);
    *n = uh_size(at) - UH_HDR - uh_recs(at);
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
