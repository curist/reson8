/* SPDX-License-Identifier: MPL-2.0 */
/* (local fork, rated-320) the eight project slots on upstream's pooled store: fm1-base's
 * device/storage.c on app.h's own map against a simulated NOR flash, saving as project.c does (the pool's room checked
 * first: a save needs a sector for each object it writes, or nothing is written: MEMORY FULL).
 *   - eight songs of two sectors (the settings, one stream object: what the owner's songs take) fit, and every one
 *     can be saved again and again
 *   - how many fit of three and of five sectors each; the worst song
 *   - a save refused leaves every song as it was; an empty object gives its sectors back
 *   - the user presets' two objects (OBJ_UP0, OBJ_UP1) in the pool too: what still fits, and both kinds saved again
 *     and again among each other
 *   - a save cut before its object 0 (its commit) leaves the project before whole, however full the pool is, and so do
 *     the saves after it, of any slot (app.h APP_STORE_POOL_COMMIT; saved without it, the same saves lose patterns).
 *     project.c's own saves, cut at their steps: save_cuts_test.c */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static uint8_t nor[0x100000];
static int st_read(uint32_t off, void *dst, uint32_t n) { memcpy(dst, nor + off, n); return 0; }
static int st_erase(uint32_t off) { memset(nor + off, 0xFF, 4096); return 0; }
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *s = src;
    for (uint32_t i = 0; i < n; i++)
        nor[off + i] &= s[i];
    return 0;
}
#include "plat.h"
#include "app.h"
static int saving, saving_on = 1;                /* (project.c's save_open: the slot + 1) */
int project_saving(uint32_t obj) { return saving_on && APP_STORE_POOL_COMMIT(obj) == (uint32_t)OBJ_PROJ(saving - 1, 0); }
#include "storage.c"

_Static_assert(NPROJ == 8, "eight slots");
_Static_assert(APP_STORE_POOL_N == 38u && APP_RES_SECTORS == 19u, "the pool's 38 sectors, then run A's 19");
_Static_assert(APP_STORE_POOL_BASE == 0xA3000u && APP_RES_BASE == APP_STORE_POOL_BASE + APP_STORE_POOL_N * 4096u,
               "the pool 0xA3000..0xC9000 up to where the sounds start");
_Static_assert(APP_RES_BASE == 0xC9000u && APP_RES_BASE + APP_RES_SECTORS * 4096u == 0xDC000u,
               "run A 0xC9000..0xDC000, clear of the panel calibration at 0xDC000");

static int bad;
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}
static uint8_t want[NPROJ][PROJ_NOBJ][ST_PAYLOAD_MAX];
static int want_len[NPROJ][PROJ_NOBJ];
static void fill(uint8_t *p, int len, uint32_t salt)
{
    for (int i = 0; i < len; i++)
        p[i] = (uint8_t)(salt * 131u + (uint32_t)i * 7u + ((uint32_t)i >> 8));
}
/* a song of n sectors, as project.c saves it: room for all of them first, else nothing written */
static int save_song(int slot, int n, uint32_t salt)
{
    if (st_pool_room() < n)
        return -7;
    for (int k = 0; k < n; k++) {
        int len = k ? 3000 : 1000;
        fill(want[slot][k], len, salt + (uint32_t)k);
        if (st_save((uint32_t)OBJ_PROJ(slot, k), want[slot][k], (uint32_t)len))
            return -1;
        want_len[slot][k] = len;
    }
    return 0;
}
static int all_load(void)
{
    static uint8_t got[ST_PAYLOAD_MAX];
    for (int s = 0; s < NPROJ; s++)
        for (int k = 0; k < PROJ_NOBJ; k++) {
            int n = st_load((uint32_t)OBJ_PROJ(s, k), got, sizeof got);
            if (want_len[s][k] ? n != want_len[s][k] || memcmp(got, want[s][k], (size_t)n) : n >= 0)
                return 0;
        }
    return 1;
}
static void wipe(void)
{
    memset(nor, 0xFF, sizeof nor);
    memset(want_len, 0, sizeof want_len);
    st_pool_boot();
}
/* the user presets' two objects saved (OBJ_UP0, OBJ_UP1: 2,404 B each, a sector each in the pool, app.h UP_LEN) */
static uint8_t up_want[2][ST_PAYLOAD_MAX];
static int with_up;
static int up_save(uint32_t salt)
{
    for (int o = 0; o < 2; o++) {
        fill(up_want[o], 2404, salt + (uint32_t)o);
        if (st_save((uint32_t)(OBJ_UP0 + o), up_want[o], 2404u))
            return -1;
    }
    return 0;
}
static int up_load(void)
{
    static uint8_t got[ST_PAYLOAD_MAX];
    for (int o = 0; o < 2; o++)
        if (st_load((uint32_t)(OBJ_UP0 + o), got, sizeof got) != 2404 || memcmp(got, up_want[o], 2404))
            return 0;
    return 1;
}
/* songs of n sectors each until one no longer fits, each kept saveable: how many (with_up: the user presets' objects
 * saved first) */
static int songs_of(int n)
{
    int fit = 0;
    wipe();
    if (with_up && up_save(77u))
        return -1;
    for (int s = 0; s < NPROJ; s++) {
        if (st_pool_room() < 2 * n)                  /* (it, and then its own next save) */
            break;
        if (save_song(s, n, (uint32_t)s * 10u))
            break;
        fit++;
    }
    return fit;
}
/* random saves as project.c's: the patterns' objects in turn (one whose bytes are the same not written), object 0 the
 * commit, then the objects a longer project had dropped; projects that grow and shrink, the user presets saved among
 * them, one save in four cut before its commit. After each object, before the commit, the project before must still load;
 * after each save, cut or not, every project. How many saves lost one; *full: how many ran with over half the pool in
 * use */
static uint32_t rng;
static uint32_t rnd(uint32_t n) { return rng = rng * 1664525u + 1013904223u, (rng >> 10) % n; }
static int cut_saves(int saves, int top, int *full)
{
    static uint8_t old[PROJ_NOBJ][ST_PAYLOAD_MAX], got[ST_PAYLOAD_MAX];
    int lost = 0;
    rng = 4711u + (uint32_t)top;
    wipe();
    *full = 0;
    for (int i = 0; i < saves; i++) {
        const int s = (int)rnd(NPROJ), n = 2 + (int)rnd((uint32_t)top - 1u);
        const int cut = rnd(4) ? 0 : 1 + (int)rnd((uint32_t)n);   /* (before its cut-th object; n: the commit) */
        int was = 0, gone = 0;
        if (rnd(8) == 0 && st_pool_room() >= 2)
            up_save(rng);
        if (st_pool_begin((uint32_t)OBJ_PROJ(s, 0), 0) < n)
            continue;                                /* (MEMORY FULL: nothing written) */
        *full += st_pool_room() * 2 < (int)APP_STORE_POOL_N;
        for (int k = 0; k < PROJ_NOBJ && want_len[s][k]; k++, was++)
            memcpy(old[k], want[s][k], (size_t)want_len[s][k]);
        saving = s + 1;
        for (int j = 1; j <= n; j++) {
            const int k = j % n;                     /* (1 .. n - 1, then 0) */
            const uint32_t o = (uint32_t)OBJ_PROJ(s, k), len = 40u;
            int rc;
            if (was && j == cut)
                break;
            if (k && k < was && rnd(4) == 0)
                continue;
            fill(want[s][k], (int)len, rng);
            rc = st_save(o, want[s][k], len);
            if (rc)
                return -1;
            want_len[s][k] = (int)len;
            for (int q = 0; k && q < was; q++)
                gone |= st_load((uint32_t)OBJ_PROJ(s, q), got, sizeof got) != 40 || memcmp(got, old[q], 40);
        }
        saving = 0;
        lost += gone;
        if (was && cut) {                            /* (the power gone: the project before is what is there) */
            for (int k = 0; k < PROJ_NOBJ; k++) {
                want_len[s][k] = k < was ? 40 : 0;
                memcpy(want[s][k], old[k], 40);
            }
            if (gone || !saving_on)                  /* (lost, and counted: the slot starts again) */
                for (int k = 0; k < PROJ_NOBJ; k++)
                    st_save((uint32_t)OBJ_PROJ(s, k), 0, 0), want_len[s][k] = 0;
            if (!all_load())
                return -1;
            continue;
        }
        for (int k = n; k < was; k++) {
            st_save((uint32_t)OBJ_PROJ(s, k), 0, 0);
            want_len[s][k] = 0;
        }
        if (!all_load())
            return -1;
    }
    return lost;
}
int main(void)
{
    uint32_t salt = 1000;
    int ok = 1;
    wipe();
    for (int s = 0; s < NPROJ; s++)
        ok &= save_song(s, 2, (uint32_t)s * 10u) == 0;
    check("eight songs of two sectors fit", ok && all_load());
    printf("  room left: %d of %u sectors\n", st_pool_room(), APP_STORE_POOL_N);
    check("22 sectors spare beyond the songs' own", st_pool_room() == 22);
    ok = 1;
    for (int i = 0; i < 400 && ok; i++) {
        int s = i * 5 % NPROJ;
        ok &= save_song(s, 2, salt++) == 0 && all_load();
    }
    check("every one saved again, 400 saves, all load after each", ok);
    check("one may grow to four sectors, room for the next save", save_song(3, 4, salt++) == 0 && all_load());
    wipe();
    printf("  songs that fit and stay saveable: %d of 2 sectors, %d of 3, %d of 4, %d of 5, %d of 7\n", songs_of(2), songs_of(3),
           songs_of(4), songs_of(5), songs_of(7));
    check("of three sectors: eight", songs_of(3) == 8);
    check("of four sectors: eight", songs_of(4) == 8);
    check("of five sectors: six", songs_of(5) == 6);
    check("of seven sectors (a full slot): four", songs_of(7) == 4);
    /* the user presets' two objects in the pool too (OBJ_UP0, OBJ_UP1; LOOM b471084): a sector each once saved */
    with_up = 1;
    printf("  with both user presets' objects: %d of 2 sectors, %d of 3, %d of 4, %d of 5, %d of 7\n", songs_of(2),
           songs_of(3), songs_of(4), songs_of(5), songs_of(7));
    check("with the user presets' objects, of four sectors: eight", songs_of(4) == 8);
    check("... of five sectors: six (as without them)", songs_of(5) == 6);
    check("... of seven sectors (a full slot): four (as without them)", songs_of(7) == 4);
    with_up = 0;
    wipe();
    ok = up_save(5u) == 0;
    for (int s = 0; s < NPROJ; s++)
        ok &= save_song(s, 4, (uint32_t)s * 10u) == 0;
    for (int i = 0; i < 200 && ok; i++)                  /* (a preset saved again and again among the songs' saves) */
        ok &= up_save(100u + (uint32_t)i) == 0 && save_song(i % NPROJ, 4, salt++) == 0 && up_load() && all_load();
    check("eight four-sector songs and both preset objects, 200 saves of each kind: all load", ok);
    printf("  room left: %d of %u sectors\n", st_pool_room(), APP_STORE_POOL_N);
    /* the pool full: 5-sector songs until none fits (seven: 35 sectors held, three spare) and a save that needs four refused */
    wipe();
    for (int s = 0; s < NPROJ; s++)
        save_song(s, 5, (uint32_t)s * 10u);
    {
        int r0 = st_pool_room();
        check("a save with no room refused (MEMORY FULL)", r0 < 4 && save_song(0, 4, 999u) == -7);
        check("... every song as it was", st_pool_room() == r0 && all_load());
    }
    /* an empty object frees its sector */
    {
        int r0 = st_pool_room();
        st_save((uint32_t)OBJ_PROJ(0, 1), 0, 0);
        want_len[0][1] = 0;
        check("an emptied object gives its sectors back", st_pool_room() > r0 && all_load());
    }
    {
        int full = 0, lost = 0, bare = 0, f, l;
        for (int top = 3; top <= PROJ_NOBJ; top++) {
            l = cut_saves(500, top, &f);
            lost = l < 0 || lost < 0 ? -1 : lost + l, full += f;
            saving_on = 0;
            l = cut_saves(500, top, &f);
            saving_on = 1;
            bare = l < 0 || bare < 0 ? -1 : bare + l;
        }
        printf("  2500 random saves, %d with over half the pool in use: %d lost patterns to a cut (%d "
               "without the stamps)\n", full, lost, bare);
        check("a cut before the commit leaves the project before whole", lost == 0 && full > 1000);
        check("... and without the stamps it does not (the check can fail)", bare > 100);
    }
    printf(bad ? "FAILED\n" : "all ok\n");
    return bad != 0;
}
