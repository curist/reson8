/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 undo history tests: app/undo.c on its own, in a 256-byte buffer (UH_BYTES), over static arrays. Prints
 * "ok name" per test; exits 1 on the first failure. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "undo.c"

static const char *cur = "";
static uint8_t a[40], b[20], c[64], big[300];

static void fail(const char *what)
{
    printf("FAIL %s: %s\n", cur, what);
    exit(1);
}
#define CHECK(c) do { if (!(c)) fail(#c); } while (0)

static uh_key_t key(int kind, int trk)
{
    uh_key_t k = {(uint8_t)kind, (uint8_t)trk, 1, 0};
    return k;
}
static void reset(const char *name)
{
    cur = name;
    uh_clear();
    memset(a, 0, sizeof a);
    memset(b, 0, sizeof b);
    memset(c, 0, sizeof c);
    memset(big, 0, sizeof big);
}
static int done(void)
{
    int d, u;
    uint32_t used, largest;
    uh_stats(&d, &u, &used, &largest);
    return d;
}
static int undone(void)
{
    int d, u;
    uint32_t used, largest;
    uh_stats(&d, &u, &used, &largest);
    return u;
}
static void stage(const uh_reg_t *r, int nr, int i, uint8_t v)   /* one stage: a[i] = v */
{
    CHECK(uh_open(key(0, i), r, nr));
    a[i] = v;
    uh_close(r, nr);
}

static void t_one_stage(void)
{
    uh_reg_t r = {a, sizeof a};
    uint8_t was[40], now[40];
    uh_key_t k;
    reset("one_stage");
    for (int i = 0; i < 40; i++)
        a[i] = (uint8_t)i;
    memcpy(was, a, sizeof a);
    CHECK(uh_open(key(1, 2), &r, 1));
    a[3] = 100;
    a[4] = 101;
    a[30] = 102;
    uh_close(&r, 1);
    memcpy(now, a, sizeof a);
    CHECK(uh_peek(0, &k) && k.kind == 1 && k.trk == 2);
    CHECK(!uh_peek(1, &k));
    uh_apply(0, &r, 1);
    CHECK(!memcmp(a, was, sizeof a));
    CHECK(!uh_peek(0, &k));
    CHECK(uh_peek(1, &k) && k.kind == 1);
    uh_apply(1, &r, 1);
    CHECK(!memcmp(a, now, sizeof a));
    CHECK(done() == 1 && undone() == 0);
    printf("ok %s\n", cur);
}

static void t_regions(void)   /* two regions, one patch: offsets run across both */
{
    uh_reg_t r[2] = {{a, sizeof a}, {b, sizeof b}};
    reset("regions");
    CHECK(uh_open(key(0, 0), r, 2));
    a[39] = 1;
    b[0] = 2;
    b[19] = 3;
    uh_close(r, 2);
    uh_apply(0, r, 2);
    CHECK(a[39] == 0 && b[0] == 0 && b[19] == 0);
    uh_apply(1, r, 2);
    CHECK(a[39] == 1 && b[0] == 2 && b[19] == 3);
    printf("ok %s\n", cur);
}

static void t_levels(void)
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    reset("levels");
    for (int i = 0; i < 5; i++)
        stage(&r, 1, i, (uint8_t)(10 + i));
    for (int i = 4; i >= 0; i--) {
        CHECK(uh_peek(0, &k) && k.trk == i);
        uh_apply(0, &r, 1);
        CHECK(a[i] == 0);
        for (int j = 0; j < i; j++)
            CHECK(a[j] == 10 + j);
    }
    CHECK(!uh_peek(0, &k));
    for (int i = 0; i < 5; i++) {
        CHECK(uh_peek(1, &k) && k.trk == i);
        uh_apply(1, &r, 1);
        CHECK(a[i] == 10 + i);
    }
    CHECK(!uh_peek(1, &k));
    printf("ok %s\n", cur);
}

static void t_redo_dropped(void)
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    reset("redo_dropped");
    for (int i = 0; i < 3; i++)
        stage(&r, 1, i, (uint8_t)(10 + i));
    uh_apply(0, &r, 1);
    uh_apply(0, &r, 1);
    stage(&r, 1, 20, 7);
    CHECK(!uh_peek(1, &k));
    CHECK(done() == 2 && undone() == 0);
    CHECK(uh_peek(0, &k) && k.trk == 20);
    uh_apply(0, &r, 1);
    CHECK(uh_peek(0, &k) && k.trk == 0);
    printf("ok %s\n", cur);
}

static void t_evict(void)
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    int peak = 0;
    reset("evict");
    for (int i = 0; i < 40; i++) {
        stage(&r, 1, i, (uint8_t)(i + 1));
        if (done() > peak)
            peak = done();
    }
    CHECK(done() < 40 && done() == peak);   /* bounded: the oldest went, the count stays where it filled */
    CHECK(uh_peek(0, &k) && k.trk == 39);
    uh_apply(0, &r, 1);
    CHECK(a[39] == 0 && a[38] == 39);
    while (uh_peek(0, &k))
        uh_apply(0, &r, 1);
    CHECK(a[0] == 1);                       /* the oldest stage is gone: its change stays */
    CHECK(a[39 - peak + 1] == 0 && a[39 - peak] == 40 - peak);
    printf("ok %s\n", cur);
}

static void t_kept(void)
{
    uh_reg_t r = {a, sizeof a};
    reset("kept");
    stage(&r, 1, 0, 9);
    a[5] = 55;                              /* outside undo */
    uh_apply(0, &r, 1);
    CHECK(a[0] == 0 && a[5] == 55);
    uh_apply(1, &r, 1);
    CHECK(a[0] == 9 && a[5] == 55);
    printf("ok %s\n", cur);
}

static void t_swapped_redo(void)   /* a plain region's run is swapped: redo gives the state from before the undo */
{
    uh_reg_t r = {a, sizeof a};
    reset("swapped_redo");
    CHECK(uh_open(key(0, 0), &r, 1));
    a[2] = 7;
    a[3] = 8;
    uh_close(&r, 1);
    a[3] = 9;                               /* outside undo, inside the run */
    uh_apply(0, &r, 1);
    CHECK(a[2] == 0 && a[3] == 0);
    uh_apply(1, &r, 1);
    CHECK(a[2] == 7 && a[3] == 9);
    printf("ok %s\n", cur);
}

static void t_swap(void)
{
    uh_reg_t r = {big, 248};
    uint8_t was[248], now[248];
    uint32_t used, largest;
    int d, u;
    reset("swap");
    for (int i = 0; i < 248; i++)
        big[i] = (uint8_t)(i ^ 0x5a);
    memcpy(was, big, 248);
    CHECK(uh_open(key(3, 0), &r, 1));
    big[0] = 1;
    big[100] = 2;
    big[247] = 3;
    uh_close(&r, 1);
    memcpy(now, big, 248);
    uh_stats(&d, &u, &used, &largest);
    CHECK(d == 1 && used == UH_BYTES && largest == UH_BYTES);   /* no room for a patch: the raw copy stays */
    uh_apply(0, &r, 1);
    CHECK(!memcmp(big, was, 248));
    uh_apply(1, &r, 1);
    CHECK(!memcmp(big, now, 248));
    uh_apply(0, &r, 1);
    CHECK(!memcmp(big, was, 248));
    printf("ok %s\n", cur);
}

static void t_no_change(void)
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    uint32_t used, largest;
    int d, u;
    reset("no_change");
    CHECK(uh_open(key(0, 0), &r, 1));
    uh_close(&r, 1);
    CHECK(!uh_peek(0, &k));
    uh_stats(&d, &u, &used, &largest);
    CHECK(d == 0 && used == 0);
    printf("ok %s\n", cur);
}

static void t_too_big(void)
{
    uh_reg_t r = {big, sizeof big}, ra = {a, sizeof a};
    uh_key_t k;
    uint32_t used, largest;
    int d, u;
    reset("too_big");
    CHECK(!uh_open(key(0, 0), &r, 1));
    CHECK(!uh_peek(0, &k) && !uh_open_key(&k));
    uh_stats(&d, &u, &used, &largest);
    CHECK(d == 0 && u == 0 && used == 0);
    stage(&ra, 1, 0, 1);                    /* with history: an unrecorded change clears it */
    CHECK(!uh_open(key(0, 0), &r, 1));
    CHECK(!uh_peek(0, &k));
    printf("ok %s\n", cur);
}

static void t_continue(void)
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k = {0, 0, 0, 0}, in = {1, 5, 7, 3};
    reset("continue");
    CHECK(!uh_open_key(&k));
    CHECK(uh_open(in, &r, 1));
    CHECK(uh_open_key(&k) && k.kind == 1 && k.trk == 5 && k.n == 7 && k.pt == 3);
    a[1] = 4;
    uh_close(&r, 1);
    CHECK(!uh_open_key(&k));
    CHECK(uh_peek(0, &k) && k.trk == 5);
    printf("ok %s\n", cur);
}

static void t_open_left(void)   /* a stage left open works as a swap: undo it, or open the next over it */
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    reset("open_left");
    CHECK(uh_open(key(0, 1), &r, 1));
    a[1] = 5;
    uh_apply(0, &r, 1);
    CHECK(a[1] == 0 && !uh_open_key(&k));
    uh_apply(1, &r, 1);
    CHECK(a[1] == 5);
    CHECK(uh_open(key(0, 2), &r, 1));
    a[2] = 6;
    CHECK(uh_open(key(0, 3), &r, 1));
    a[3] = 7;
    uh_close(&r, 1);
    uh_apply(0, &r, 1);
    uh_apply(0, &r, 1);
    CHECK(a[1] == 5 && a[2] == 0 && a[3] == 0);
    uh_apply(0, &r, 1);
    CHECK(a[1] == 0);
    printf("ok %s\n", cur);
}

static void t_cap(void)   /* at most UNDO_N stages: the oldest go */
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    reset("cap");
    for (int i = 0; i < UNDO_N + 4; i++)
        stage(&r, 1, i, (uint8_t)(i + 1));
    CHECK(uh_count() == UNDO_N && done() == UNDO_N);
    for (int i = 0; i < UNDO_N; i++)
        uh_apply(0, &r, 1);
    CHECK(!uh_peek(0, &k));
    CHECK(a[3] == 4 && a[4] == 0);          /* the first four went: their changes stay */
    printf("ok %s\n", cur);
}

static void big_stage(uint8_t v)   /* every byte of c changed: no smaller as a patch (kept whole) */
{
    uh_reg_t r = {c, sizeof c};
    CHECK(uh_open(key(3, v), &r, 1));
    memset(c, v, sizeof c);
    uh_close(&r, 1);
}
static void t_floor(void)   /* big stages push the small ones out, never the newest UNDO_FLOOR */
{
    uh_reg_t r = {a, sizeof a}, rc = {c, sizeof c};
    uh_key_t k;
    reset("floor");
    for (int i = 0; i < 6; i++)
        stage(&r, 1, i, (uint8_t)(i + 1));
    big_stage(1);
    big_stage(2);
    big_stage(3);
    CHECK(uh_count() >= UNDO_FLOOR && uh_count() < 9);
    while (uh_drop_for_room())
        ;
    CHECK(uh_count() == UNDO_FLOOR);
    for (int v = 3; v > 3 - UNDO_FLOOR; v--) {        /* (the newest UNDO_FLOOR of the three big stages) */
        CHECK(uh_peek(0, &k) && k.kind == 3 && k.trk == v);
        uh_apply(0, &rc, 1);
        CHECK(c[0] == v - 1);
    }
    CHECK(!uh_peek(0, &k));
    printf("ok %s\n", cur);
}

static void t_drop_undone_first(void)   /* uh_drop_for_room: what was undone goes first */
{
    uh_reg_t r = {a, sizeof a};
    reset("drop_undone_first");
    for (int i = 0; i < 5; i++)
        stage(&r, 1, i, (uint8_t)(i + 1));
    uh_apply(0, &r, 1);
    uh_apply(0, &r, 1);
    CHECK(uh_drop_for_room() && undone() == 1 && done() == 3);
    CHECK(uh_drop_for_room() && undone() == 0 && done() == 3);
    while (uh_count() > UNDO_FLOOR)                   /* (down to the floor: what was undone went first) */
        CHECK(uh_drop_for_room());
    CHECK(!uh_drop_for_room() && uh_count() == UNDO_FLOOR);
    printf("ok %s\n", cur);
}

static void t_close_floor(void)   /* a patch with no room left: at the floor the raw copy stays, past it the oldest
                                   * go to make room (either way the undo is exact) */
{
    uh_reg_t r = {big, 100};
    uint8_t was[100];
    uint32_t used, largest;
    int d, u;
    reset("close_floor");
    big_stage(1);
    big_stage(2);
    memcpy(was, big, 100);
    CHECK(uh_open(key(0, 9), &r, 1));
    big[0] = 1;                              /* three runs: 15 B, more than the 4 B left */
    big[50] = 2;
    big[99] = 3;
    uh_close(&r, 1);
    uh_stats(&d, &u, &used, &largest);
    CHECK(d == UNDO_FLOOR && (used == 2 * (UH_HDR + 64) + UH_HDR + 100 ||      /* (the copy: the floor held) */
                              used == (UH_HDR + 64) + UH_HDR + 15));           /* (the patch: one evicted) */
    uh_apply(0, &r, 1);
    CHECK(!memcmp(big, was, 100));
    printf("ok %s\n", cur);
}

static void t_body(void)   /* uh_body: each stage's state and bytes (the kit hits' scan) */
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    uint32_t n;
    int st;
    const uint8_t *p;
    reset("body");
    stage(&r, 1, 2, 7);
    CHECK(uh_open(key(1, 4), &r, 1));
    p = uh_body(1, &n, &st, &k);
    CHECK(p && st == UH_OPEN && n == sizeof a && k.trk == 4 && p[2] == 7);
    p = uh_body(0, &n, &st, &k);
    CHECK(p && st == UH_PATCH && n == UH_RUN + 1 && p[0] == 2 && p[UH_RUN] == 0);
    CHECK(!uh_body(2, &n, &st, &k));
    printf("ok %s\n", cur);
}

static void rec_add(int fours, int v)       /* a record of v's, fours * 4 bytes past its head, after the others */
{
    uint8_t x[UH_RHEAD + 64];
    memset(x, v, sizeof x);
    x[0] = (uint8_t)(fours << 3);
    memcpy(uh_rec_size(uh_next(), uh_recs(uh_at(uh_next())), 0, UH_RLEN(x)), x, UH_RLEN(x));
}
static uint32_t rec_at(int i, int j)       /* where stage i's record j is among them */
{
    const uint8_t *p;
    uint32_t o = 0;
    while (j-- > 0 && (p = uh_rec(i, o)) != 0)
        o += UH_RLEN(p);
    return o;
}
static int rec_is(int i, int j, int fours, int v)
{
    const uint8_t *p = uh_rec(i, rec_at(i, j));
    if (!p || p[0] != fours << 3)
        return 0;
    for (uint32_t n = 1; n < UH_RLEN(p); n++)
        if (p[n] != v)
            return 0;
    return 1;
}

static void t_open_body(void)   /* the bounded read of the open stage: exact key, open state, region size; gone on close */
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k = {0, 1, UH_REC, 2}, w;
    const uint8_t *p;
    reset("open_body");
    for (int i = 0; i < 40; i++)
        a[i] = (uint8_t)(i + 3);
    CHECK(uh_open(k, &r, 1));
    p = uh_open_body(&k, 40);
    CHECK(p && p[0] == 3 && p[39] == 42);
    rec_add(0, 7);
    rec_add(1, 9);
    p = uh_open_body(&k, 40);
    CHECK(p && p[41] == 7 && p[47] == 9);   /* (the records follow the region) */
    CHECK(!uh_open_body(&k, 39) && !uh_open_body(&k, 48));
    w = k; w.kind = 3;  CHECK(!uh_open_body(&w, 40));   /* another kind */
    w = k; w.trk = 0;   CHECK(!uh_open_body(&w, 40));   /* another track */
    w = k; w.pt = 1;    CHECK(!uh_open_body(&w, 40));   /* another pattern */
    a[0] = 99;                                        /* changed while open: closing keeps the stage */
    CHECK(uh_close(&r, 1));
    CHECK(!uh_open_body(&k, 40));                 /* a closed patch is no open stage */
    uh_apply(0, &r, 1);                               /* undone: the stage is no longer open */
    CHECK(!uh_open_body(&k, 40));
    uh_apply(1, &r, 1);
    CHECK(!uh_open_body(&k, 40));
    k.n = 0;                                          /* a stage that takes no records is not one with them */
    CHECK(uh_open(k, &r, 1));
    CHECK(!uh_open_body(&k, 40));
    printf("ok %s\n", cur);
}

static void t_abort(void)   /* dropping an open preview stage leaves the history before it */
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    reset("abort");
    stage(&r, 1, 0, 5);
    CHECK(uh_open(key(0, 1), &r, 1));
    a[1] = 6;
    CHECK(uh_abort());                                /* the open stage goes without a diff */
    CHECK(uh_count() == 1 && !uh_open_key(&k));
    CHECK(uh_peek(0, &k) && k.trk == 0);
    CHECK(!uh_abort());                               /* nothing open */
    CHECK(uh_open(key(0, 2), &r, 1));
    a[2] = 7;
    CHECK(uh_abort());
    CHECK(uh_count() == 1 && a[1] == 6 && a[2] == 7); /* the live changes stay */
    printf("ok %s\n", cur);
}

static void t_floor_noop(void)   /* a stage that changed nothing, whose open pushed one out: kept, so three stay */
{
    uh_reg_t r = {big, 100};
    reset("floor_noop");
    big_stage(1);
    big_stage(2);
    big_stage(3);
    CHECK(uh_count() == 3);
    CHECK(uh_open(key(0, 9), &r, 1));        /* (108 B: the oldest goes to fit it) */
    uh_close(&r, 1);                         /* nothing changed */
    CHECK(uh_count() == UNDO_FLOOR && done() == UNDO_FLOOR);
    printf("ok %s\n", cur);
}

static void t_joined(void)   /* UH_JOIN: the stage the next undo takes says so, peek reports the plain kind, and
                              * both stages undo and redo as one */
{
    uh_reg_t r = {a, sizeof a}, rb = {b, sizeof b};
    uh_key_t k;
    reset("joined");
    CHECK(uh_open(key(1, 0), &r, 1));
    a[0] = 1;
    uh_close(&r, 1);
    CHECK(uh_open((uh_key_t){2 | UH_JOIN, 1, 1, 0}, &rb, 1));
    b[0] = 2;
    uh_close(&rb, 1);
    CHECK(uh_count() == 2 && done() == 2 && undone() == 0);
    CHECK(uh_joined(0) && !uh_joined(1));             /* (nothing undone: no redo to take) */
    CHECK(uh_peek(0, &k) && k.kind == 2);             /* the bit is not the kind */
    uh_apply(0, &rb, 1);                              /* (the upper first, do_undo's loop) */
    uh_apply(0, &r, 1);
    CHECK(a[0] == 0 && b[0] == 0 && undone() == 2);
    CHECK(!uh_joined(1));                             /* the lower is joined to nothing before it */
    uh_apply(1, &r, 1);
    CHECK(uh_joined(1));                              /* the upper is joined to the lower just redone */
    uh_apply(1, &rb, 1);
    CHECK(a[0] == 1 && b[0] == 2 && done() == 2);
    printf("ok %s\n", cur);
}

static void t_joined_evict(void)   /* eviction takes the oldest group whole */
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    int prev = 0, went = 0;
    reset("joined_evict");
    CHECK(uh_open(key(0, 0), &r, 1));
    a[0] = 1;
    uh_close(&r, 1);
    CHECK(uh_open((uh_key_t){0 | UH_JOIN, 1, 1, 0}, &r, 1));
    a[1] = 2;
    uh_close(&r, 1);
    for (int i = 0; i < 30 && !went; i++) {
        prev = uh_count();
        stage(&r, 1, 2 + i, (uint8_t)(i + 3));
        went = uh_count() < prev;                     /* two stages went at once */
    }
    CHECK(went);
    CHECK(uh_peek(0, &k) && k.trk != 0 && k.trk != 1); /* both joined stages went together */
    while (uh_peek(0, &k))
        uh_apply(0, &r, 1);
    CHECK(a[0] == 1 && a[1] == 2);                    /* their changes stay: the history has them no more */
    printf("ok %s\n", cur);
}

static void t_joined_open(void)   /* a join on an empty history, or on a stage itself joined, is dropped by uh_open */
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    reset("joined_open");
    CHECK(uh_open((uh_key_t){0 | UH_JOIN, 0, 1, 0}, &r, 1));
    a[0] = 1;
    uh_close(&r, 1);
    CHECK(uh_peek(0, &k) && k.kind == 0 && !uh_joined(0));
    CHECK(uh_open((uh_key_t){0 | UH_JOIN, 1, 1, 0}, &r, 1));
    a[1] = 2;
    uh_close(&r, 1);
    CHECK(uh_joined(0));                              /* the one below is plain: the join stands */
    CHECK(uh_open((uh_key_t){0 | UH_JOIN, 2, 1, 0}, &r, 1));
    a[2] = 3;
    uh_close(&r, 1);
    CHECK(!uh_joined(0));                             /* joined to a joined stage: a group is two at most */
    uh_apply(0, &r, 1);                               /* (the third its own level) */
    CHECK(a[2] == 0 && a[1] == 2);
    uh_apply(0, &r, 1);                               /* (the pair below) */
    uh_apply(0, &r, 1);
    CHECK(a[0] == 0 && a[1] == 0);
    printf("ok %s\n", cur);
}

static void t_joined_dangling(void)   /* uh_open keeps the bit even with no stage for it to join: whether the one
                                        * below closed empty is the caller's to see (undo_run drops the join then) */
{
    uh_reg_t ro = {b, sizeof b}, rx = {c, sizeof c}, rs = {a, sizeof a};
    reset("joined_dangling");
    CHECK(uh_open((uh_key_t){1, 0, 0, 0}, &ro, 1));
    b[0] = 1;
    uh_close(&ro, 1);
    CHECK(uh_open((uh_key_t){5, 0, 0, 0}, &rx, 1));   /* nothing changed: deleted on closing */
    uh_close(&rx, 1);
    CHECK(uh_count() == 1);
    CHECK(uh_open((uh_key_t){2 | UH_JOIN, 0, 1, 0}, &rs, 1));
    a[0] = 1;
    uh_close(&rs, 1);
    CHECK(uh_count() == 2 && uh_joined(0));
    printf("ok %s\n", cur);
}

static void t_joined_undone(void)   /* an undone group is dropped whole (no half a redo left) */
{
    uh_reg_t r = {a, sizeof a};
    reset("joined_undone");
    CHECK(uh_open(key(0, 0), &r, 1));
    a[0] = 1;
    uh_close(&r, 1);
    CHECK(uh_open((uh_key_t){0 | UH_JOIN, 1, 1, 0}, &r, 1));
    a[1] = 2;
    uh_close(&r, 1);
    uh_apply(0, &r, 1);
    uh_apply(0, &r, 1);
    CHECK(undone() == 2 && done() == 0);
    CHECK(uh_drop_for_room() && uh_count() == 0);     /* (both undone stages went: not one) */
    printf("ok %s\n", cur);
}

static void t_close_says(void)   /* uh_close says whether it deleted the stage it closed (a join must not land on an
                                  * older stage when it did) */
{
    uh_reg_t r = {a, sizeof a};
    reset("close_says");
    CHECK(uh_open(key(0, 0), &r, 1));
    CHECK(!uh_close(&r, 1));                          /* nothing changed: deleted */
    CHECK(uh_count() == 0);
    CHECK(uh_open(key(0, 0), &r, 1));
    a[3] = 9;
    CHECK(uh_close(&r, 1));                           /* closed: kept */
    CHECK(uh_count() == 1);
    printf("ok %s\n", cur);
}

static void t_keep(void)   /* uh_keep around a close: a stage that changed nothing is the newest all the same, so what takes
                            * the newest back (a browse's next turn) leaves the step before it alone */
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    reset("keep");
    stage(&r, 1, 0, 5);
    CHECK(uh_open(key(1, 3), &r, 1));
    uh_keep = 1;
    CHECK(uh_close(&r, 1));
    uh_keep = 0;
    CHECK(uh_count() == 2 && uh_peek(0, &k) && k.kind == 1 && k.trk == 3);
    uh_apply(0, &r, 1);
    CHECK(a[0] == 5 && done() == 1 && undone() == 1);
    uh_apply(1, &r, 1);
    CHECK(a[0] == 5 && done() == 2);
    CHECK(uh_open(key(1, 3), &r, 1));                 /* (without it: no stage) */
    CHECK(!uh_close(&r, 1) && uh_count() == 2);
    printf("ok %s\n", cur);
}

static void t_joined_floor(void)   /* a group is evicted whole or not at all: never split into the floor */
{
    uh_reg_t r = {a, sizeof a};
    reset("joined_floor");
    CHECK(uh_open(key(0, 0), &r, 1));
    a[0] = 1;
    uh_close(&r, 1);
    CHECK(uh_open((uh_key_t){0 | UH_JOIN, 1, 1, 0}, &r, 1));
    a[1] = 2;
    uh_close(&r, 1);
    for (int i = 2; i < UNDO_FLOOR; i++)              /* (the pair is 2: up to the floor, one at a time) */
        stage(&r, 1, i, (uint8_t)(i + 1));
    CHECK(uh_count() == UNDO_FLOOR && !uh_drop_for_room());            /* 3 - 2 < UNDO_FLOOR: the group stays */
    stage(&r, 1, UNDO_FLOOR, 7);
    CHECK(uh_count() == UNDO_FLOOR + 1 && !uh_drop_for_room());        /* still: 4 - 2 < UNDO_FLOOR */
    stage(&r, 1, UNDO_FLOOR + 1, 8);
    CHECK(uh_count() == UNDO_FLOOR + 2 && uh_drop_for_room() && uh_count() == UNDO_FLOOR);   /* 5 - 2 = 3 */
    printf("ok %s\n", cur);
}

static void t_records(void)   /* records: kept beside the patch or the raw copy, cut and swapped by the caller, whatever the
                                * stage's state; they alone keep a stage whose regions did not change */
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    uint32_t n;
    int st;
    const uint8_t *p;
    reset("records");
    CHECK(uh_open((uh_key_t){1, 0, UH_REC, 0}, &r, 1));
    for (int i = 0; i < 5; i++)
        rec_add(i, 10 * i);                               /* 6, 10, 14, 18, 22 bytes */
    a[7] = 1;
    uh_rec_size(0, rec_at(0, 3), 18, 0);
    uh_rec_size(0, 0, 6, 0);
    {
        uint8_t *q = uh_rec_size(0, rec_at(0, 1), 14, 22);   /* (the middle one longer) */
        q[0] = 4 << 3;
        memset(q + 14, 20, 8);
    }
    CHECK(uh_close(&r, 1));
    p = uh_body(0, &n, &st, &k);
    CHECK(st == UH_PATCH && n == UH_RUN + 1 && p[0] == 7 && k.n == UH_REC);   /* (n: the patch alone) */
    CHECK(rec_is(0, 0, 1, 10) && rec_is(0, 1, 4, 20) && rec_is(0, 2, 4, 40) && !uh_rec(0, 54));
    CHECK(uh_open((uh_key_t){1, 1, UH_REC, 0}, &r, 1));   /* (no smaller as a patch: a swap stage) */
    memset(a, 9, sizeof a);
    rec_add(1, 50);
    CHECK(uh_close(&r, 1));
    p = uh_body(1, &n, &st, &k);
    CHECK(st == UH_SWAP && n == sizeof a && rec_is(1, 0, 1, 50));
    CHECK(uh_open((uh_key_t){1, 2, UH_REC, 0}, &r, 1));   /* (the regions as they were) */
    rec_add(1, 60);
    CHECK(uh_close(&r, 1));
    CHECK(uh_open((uh_key_t){1, 3, UH_REC, 0}, 0, 0));    /* (no regions) */
    rec_add(1, 70);
    CHECK(uh_close(0, 0));
    CHECK(uh_count() == 4 && rec_is(2, 0, 1, 60) && rec_is(3, 0, 1, 70));
    uh_apply(0, 0, 0);
    uh_apply(0, &r, 1);
    CHECK(a[0] == 9);
    uh_apply(0, &r, 1);
    CHECK(a[0] == 0 && a[7] == 1 && rec_is(1, 0, 1, 50));
    uh_apply(0, &r, 1);
    CHECK(a[7] == 0 && undone() == 4 && rec_is(0, 2, 4, 40));
    uh_apply(1, &r, 1);
    uh_apply(1, &r, 1);
    CHECK(a[7] == 9 && rec_is(1, 0, 1, 50) && rec_is(2, 0, 1, 60));
    CHECK(uh_open((uh_key_t){1, 4, UH_REC, 0}, &r, 1));
    CHECK(uh_close(&r, 1) == 0 && uh_count() == 2);       /* (neither: no stage) */
    printf("ok %s\n", cur);
}

static void t_records_full(void)   /* a stage grows under an undone one, and one as large as the buffer pushes all
                                     * others out: the oldest, the redo above it, and at last the one it is joined to */
{
    uh_reg_t r = {a, sizeof a}, rb = {b, sizeof b};
    reset("records_full");
    stage(&r, 1, 0, 1);
    CHECK(uh_open((uh_key_t){1, 1, 0, 0}, &r, 1));
    a[1] = 2;
    uh_close(&r, 1);
    CHECK(uh_open((uh_key_t){2 | UH_JOIN, 2, UH_REC, 0}, &r, 1));
    a[2] = 3;
    rec_add(0, 1);
    uh_close(&r, 1);
    CHECK(uh_open(key(3, 3), &rb, 1));
    b[0] = 4;
    uh_close(&rb, 1);
    uh_apply(0, &rb, 1);
    rec_add(0, 2);                                    /* (in the middle: the undone one moves) */
    CHECK(rec_is(2, 0, 0, 1) && rec_is(2, 1, 0, 2) && uh_count() == 4);
    uh_apply(1, &rb, 1);
    CHECK(b[0] == 4);
    uh_apply(0, &rb, 1);
    CHECK(b[0] == 0);
    for (int i = 2; i < 40; i++)
        rec_add(0, i + 1);                            /* 8 + 5 + 40 * 6 = 253 of 256 */
    CHECK(uh_count() == 1 && !undone() && !uh_joined(0));
    for (int i = 0; i < 40; i++)
        CHECK(rec_is(0, i, 0, i + 1));
    uh_apply(0, &r, 1);
    CHECK(a[0] == 1 && a[1] == 2 && a[2] == 0);
    printf("ok %s\n", cur);
}

static int slip_add(int i, int v)           /* 15 bytes of v's to stage i */
{
    uint8_t *p = uh_rec_size(i, uh_recs(uh_at(i)), 0, 15);
    if (p) {
        memset(p, v, 15);
        p[0] = UH_R15;
    }
    return p != 0;
}
static int slip_is(int i, int j, int v)
{
    const uint8_t *p = uh_rec(i, (uint32_t)j * 15);
    return p && p[0] == UH_R15 && UH_RLEN(p) == 15 && p[1] == v && p[14] == v;
}
static void t_slip(void)      /* a stage of records alone, slipped under the open one, grows there; the open one's change and
                                * its close are as ever */
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    reset("slip");
    stage(&r, 1, 0, 1);
    CHECK(uh_open(key(1, 1), &r, 1));
    a[1] = 2;
    CHECK(uh_slip((uh_key_t){6, 0, UH_REC, 0}, 1) == 1 && uh_count() == 3);
    CHECK(slip_add(1, 10) && slip_add(1, 11));
    CHECK(uh_open_key(&k) && k.kind == 1);
    a[2] = 3;
    CHECK(uh_close(&r, 1));
    CHECK(slip_add(1, 12) && slip_is(1, 0, 10) && slip_is(1, 1, 11) && slip_is(1, 2, 12));
    uh_apply(0, &r, 1);
    CHECK(a[1] == 0 && a[2] == 0 && a[0] == 1 && uh_peek(0, &k) && k.kind == 6);
    uh_apply(0, 0, 0);
    uh_apply(0, &r, 1);
    CHECK(a[0] == 0 && undone() == 3);
    uh_apply(1, &r, 1);
    CHECK(uh_slip((uh_key_t){6, 0, UH_REC, 0}, 0) == 1 && uh_count() == 2 && !undone());   /* (the newest: the redo goes) */
    printf("ok %s\n", cur);
}
static void t_spare(void)      /* a kind spared: its stage, the oldest, stays while another can go, and goes with none left */
{
    uh_reg_t r = {a, sizeof a}, rc = {c, sizeof c};
    uh_key_t k;
    reset("spare");
    uh_spare = 6;
    CHECK(uh_slip((uh_key_t){6, 0, UH_REC, 0}, 0) == 0 && slip_add(0, 20));
    for (int i = 0; i < 40; i++)
        stage(&r, 1, i % 40, (uint8_t)(i + 1));
    CHECK(uh_count() > 2 && uh_peek(0, &k) && slip_is(0, 0, 20));
    while (slip_add(0, 21))                           /* (it grows: the others above it stay, and there is an end) */
        ;
    CHECK(slip_is(0, 0, 20) && uh_count() > 2);
    CHECK(uh_open((uh_key_t){1, 1, UH_REC, 0}, &rc, 1));   /* (one that needs its room) */
    CHECK(uh_count() == 1 || slip_is(0, 0, 20));
    for (int i = 0; i < 25; i++)
        rec_add(0, i);
    CHECK(uh_count() == 1 && uh_open_key(&k) && k.kind == 1);
    uh_spare = 0xFF;
    printf("ok %s\n", cur);
}
static void t_drop(void)      /* a stage in the middle goes alone; the one joined to it stays, joined to none */
{
    uh_reg_t r = {a, sizeof a};
    reset("drop");
    stage(&r, 1, 0, 1);
    CHECK(uh_slip((uh_key_t){6, 0, UH_REC, 0}, 0) == 1 && slip_add(1, 30));
    CHECK(uh_open((uh_key_t){1 | UH_JOIN, 1, 0, 0}, &r, 1));
    a[1] = 2;
    uh_close(&r, 1);
    CHECK(uh_joined(0));
    uh_drop(1);
    CHECK(uh_count() == 2 && !uh_joined(0));
    uh_apply(0, &r, 1);
    uh_apply(0, &r, 1);
    CHECK(a[0] == 0 && a[1] == 0 && undone() == 2);
    printf("ok %s\n", cur);
}

static void t_try(void)   /* uh_try around an open: the redo is there again when the stage is dropped, gone when it stays */
{
    uh_reg_t r = {a, sizeof a};
    uh_key_t k;
    for (int m = 0; m < 4; m++) {            /* 0 dropped, 1 it stays, 2 room needed, 3 more room than there is */
        reset(m == 0 ? "try_dropped" : m == 1 ? "try_stays" : m == 2 ? "try_room" : "try_grows");
        for (int i = 0; i < 4; i++)
            stage(&r, 1, i, (uint8_t)(i + 1));
        uh_apply(0, &r, 1);
        uh_apply(0, &r, 1);
        uh_try = 1;
        CHECK(uh_open((uh_key_t){7, 9, UH_REC, 0}, &r, 1));
        uh_try = 0;
        CHECK(uh_open_key(&k) && k.kind == 7 && uh_count() == 5);
        rec_add(0, 5);
        a[9] = 9;
        if (m == 1)
            uh_settle();
        if (m == 2)
            CHECK(uh_drop_for_room());
        for (int i = 0; m == 3 && i < 27; i++)
            rec_add(0, i);
        if (m) {
            CHECK(uh_open_key(&k) && k.kind == 7 && uh_count() == 3 && undone() == 0 && rec_is(2, 0, 0, 5));
            CHECK(uh_close(&r, 1));
            uh_apply(0, &r, 1);
            CHECK(a[9] == 0 && a[1] == 2);
        } else {
            a[9] = 0;
            CHECK(uh_abort());
            CHECK(uh_count() == 4 && undone() == 2);
            uh_apply(1, &r, 1);
            uh_apply(1, &r, 1);
            CHECK(a[2] == 3 && a[3] == 4 && !uh_peek(1, &k));
        }
        printf("ok %s\n", cur);
    }
}

int main(void)
{
    t_one_stage();
    t_regions();
    t_levels();
    t_redo_dropped();
    t_evict();
    t_kept();
    t_swapped_redo();
    t_swap();
    t_no_change();
    t_too_big();
    t_continue();
    t_open_left();
    t_cap();
    t_floor();
    t_drop_undone_first();
    t_close_floor();
    t_body();
    t_open_body();
    t_abort();
    t_floor_noop();
    t_joined();
    t_joined_evict();
    t_joined_open();
    t_joined_dangling();
    t_joined_floor();
    t_joined_undone();
    t_close_says();
    t_keep();
    t_records();
    t_records_full();
    t_slip();
    t_spare();
    t_drop();
    t_try();
    return 0;
}
