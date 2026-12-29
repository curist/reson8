/* SPDX-License-Identifier: MPL-2.0 */
/* Power cuts and failed writes in a project's saves, through the app's own project.c over fm1-base's storage.c on a
 * simulated flash. A project is written object by object, object 0 (the commit) last, so at any step the flash must hold
 * one whole save of it: its settings with its own patterns.
 *   - a save cut at its steps, the project loaded again, the next save cut at its steps, loaded, a third: always a whole
 *     save, never older than the last one that was finished; the pool roomy and with no sector to spare
 *   - after one cut, the reload and then other saves (a user preset, another slot's, the touch of a load)
 *   - a slot that is not the open one: SAVE TO over it cut, the open project saved on, SAVE TO cut again
 *   - a write that fails without a cut (an error, or one that does not read back: with a whole copy left and with none),
 *     then saved again in the same session, that cut too
 *   - a store cut under a build whose copies carry no stamp; a deleted slot, used again
 *   - such a store loaded, then user presets saved and the power cut, the project never saved; one bad read at the load
 *   - object 0's copy gone bad in the session, then the settings alone saved, or a load's touch
 *   - the first save to an empty slot cut: the pool's room as before it
 *   - a backup taken after SAVE TO was cut, restored on another FM-1
 *   - what an ordinary save costs: its erases and programs
 * A cut leaves its own step not done or half done. engine.c and project.c are included for their statics, as heal_test
 * includes them.
 *   tests/host/save_cuts_test.sh */
/* hybrid-region: none -- nothing here renders (tools/lint_hybrid_region.py) */
/* region-base: none -- nothing here renders */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "app.h"
#include "engine.h"
#include "efx.h"

/* the platform the engine asks for: nothing runs */
static void host_midi_out(uint32_t pkt) { (void)pkt; }
uint32_t plat_cycles(void) { return 0; }
uint32_t plat_ms(void) { return 0; }
int plat_cpu2_barred(void) { return 0; }
int plat_cpu2_on(void) { return 0; }
int plat_cpu2_busy(void) { return 0; }
void plat_cpu2_sync(void) {}
int plat_host_core(void) { return 0; }
uint32_t plat_lock(void) { return 0; }
void plat_unlock(uint32_t f) { (void)f; }
#if FM1B_UAC_CH > 2
int16_t *plat_usb_ch(uint32_t off, uint32_t *run) { (void)off; *run = 0; return 0; }
#endif
int plat_midi_in(uint32_t *pkt, int *port) { (void)pkt; (void)port; return 0; }
void plat_log(const char *line) { (void)line; }

/* the flash. Step `cut_at` (an erase or a program) and all after it do not happen: the power is gone; half: that step is
 * half done. fail: that one step goes wrong and the session goes on */
enum { F_NONE, F_ERROR, F_LOST, F_DEAF };             /* an error returned, nothing written; said done, nothing written;
                                                       * done, and the reads after it wrong until the save ends */
static uint8_t nor[0x100000];
static int ops, erases, cut_at = -1, half, fail_at = -1, fail_how, deaf, dead;
static uint32_t blind_at;                             /* the next read over this offset comes back wrong, once (0 none) */
static uint8_t op_kind[4096];                         /* what each step was: 'E', 'P' a payload page, 'H' a header */
static int st_read(uint32_t off, void *dst, uint32_t n)
{
    memcpy(dst, nor + off, n);
    if (deaf && n == 32u)
        ((uint8_t *)dst)[0] ^= 1u;
    if (blind_at && blind_at - off < n)
        ((uint8_t *)dst)[blind_at - off] ^= 1u, blind_at = 0;
    return 0;
}
static int step(char kind, int *part)                 /* 0: do it; else return -9 (after half of it, *part) */
{
    *part = 0;
    if (dead)
        return -9;
    op_kind[ops & 4095] = (uint8_t)kind;
    if (ops++ == cut_at) {
        dead = 1;
        *part = half;
        return -9;
    }
    return 0;
}
static int st_erase(uint32_t off)
{
    int part, rc = step('E', &part);
    if (!rc && ops - 1 == fail_at && fail_how != F_DEAF)
        return fail_how == F_ERROR ? -9 : 0;
    if (!rc || part)
        memset(nor + off + (part ? 2048 : 0), 0xFF, part ? 2048 : 4096);
    erases += !rc;
    return rc;
}
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    int part, rc = step(n == 32u && !(off & 0xFFFu) ? 'H' : 'P', &part);
    if (!rc && ops - 1 == fail_at) {
        if (fail_how != F_DEAF)
            return fail_how == F_ERROR ? -9 : 0;
        deaf = 1;
    }
    for (uint32_t i = 0; i < (rc ? part ? n / 2u : 0u : n); i++)
        nor[off + i] &= ((const uint8_t *)src)[i];
    return rc;
}
#include "storage.c"
int plat_store_load(uint32_t obj, void *dst, uint32_t max) { return st_load(obj, dst, max); }
int plat_store_load_prev(uint32_t obj, void *dst, uint32_t max) { return st_load_prev(obj, dst, max); }
int plat_store_begin(uint32_t by, uint32_t drop) { return st_pool_begin(by, drop); }
int loom_store_save(uint32_t obj, const void *src, uint32_t len) { return st_save(obj, src, len); }

#include "../../app/engine.c"
#include "../../app/project.c"
#include "res_fixture.h"

static int bad;
static void check(const char *what, int ok)
{
    printf("%-86s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

/* version v of a project: the tempo says it, and the patterns (over three or four objects) are its own from page `from`
 * on, so a stream object before them may stay as it was */
#define NVER 64
#define NSTEPS_IN 12                                  /* the pages with notes in them: three stream objects */
static uint32_t ver_sum[NVER];
static uint32_t pats_sum(void) { return ct_crc32((const uint8_t *)&pats, sizeof pats); }
static void make(int v, int pages)
{
    uint32_t x = 0x9E3779B1u * (uint32_t)(v + 1);
    patterns_init(&pats);
    for (int k = 0; k < pages; k++) {
        const int same = k < pages / 2 && !(v & 1);   /* (half the versions share their first pages) */
        uint32_t y = same ? 77u + (uint32_t)k : x + (uint32_t)k * 7919u;
        pats.pat[k / NPATT][k % NPATT].pg[0] = (uint8_t)(k + 1);
        for (int i = 0; i < PAGE_STEPS; i++) {
            step_t *s = &pats.page[k].st[i];
            y = y * 1664525u + 1013904223u;
            s->note[0] = (uint8_t)(1u + (y >> 9) % 120u);
            s->note[1] = (uint8_t)(1u + (y >> 17) % 120u);
            s->vel = (uint8_t)(1u + (y >> 24) % 127u);
            s->len = (uint8_t)((y >> 5) % 16u);
        }
    }
    patterns_clamp();
    proj.tempo_x10 = (uint16_t)(1000 + v);
    ver_sum[v] = pats_sum();
}
static int save_ver(int slot, int v, int pages) { make(v, pages); return project_save(slot); }

static void power_on(void)                            /* the RAM as at the start; the flash as it is */
{
    cut_at = fail_at = -1, half = dead = deaf = 0, blind_at = 0;
    memset(stored_known, 0, sizeof stored_known);
    memset(stored_hash, 0xA5, sizeof stored_hash);
    slot_known = 0;
    save_open = 0;
    proj_slot = NPROJ;
    memset(&loaded, 0, sizeof loaded);
    st_pool_scan = APP_STORE_POOL_OLD;
    st_pool_boot();
}
/* the version slot holds, loaded: -1 not whole (its patterns another save's or none), -2 nothing there */
static int load_ver(int slot)
{
    int rc = project_load(slot), v;
    if (rc)
        return rc == -1 && proj_slot < NPROJ ? -2 : -1;
    v = (int)proj.tempo_x10 - 1000;
    return v >= 0 && v < NVER && ver_sum[v] == pats_sum() ? v : -1;
}
static int boot_ver(int slot) { power_on(); return load_ver(slot); }

/* another slot's songs: raw objects (a song of n sectors each), so the pool has exactly `room` sectors free */
static uint8_t raw_buf[ST_PAYLOAD_MAX];
static int raw_n;
static const uint8_t *raw_of(int i)
{
    for (uint32_t k = 0; k < 600u; k++)
        raw_buf[k] = (uint8_t)((uint32_t)i * 37u + k * 11u + (k >> 7));
    return raw_buf;
}
static void raw_fill(int room)
{
    for (raw_n = 0; st_pool_room() > room; raw_n++)
        if (st_save((uint32_t)OBJ_PROJ(3 + raw_n / PROJ_NOBJ, raw_n % PROJ_NOBJ), raw_of(raw_n), 600u))
            break;
}
static int raw_ok(void)                               /* the other slots' as they were */
{
    static uint8_t got[ST_PAYLOAD_MAX];
    for (int i = 0; i < raw_n; i++)
        if (st_load((uint32_t)OBJ_PROJ(3 + i / PROJ_NOBJ, i % PROJ_NOBJ), got, sizeof got) != 600 ||
            memcmp(got, raw_of(i), 600u))
            return 0;
    return 1;
}
static void wipe(void) { memset(nor, 0xFF, sizeof nor); power_on(); raw_n = 0; }

static void unstamp(void)                             /* the copies as a build before the stamps wrote them */
{
    for (uint32_t i = 0; i < APP_STORE_POOL_N; i++) {
        st_hdr_t h;
        memcpy(&h, nor + APP_STORE_POOL_BASE + i * ST_SECTOR, sizeof h);
        if (h.magic != ST_MAGIC || h.hcrc != st_crc32(&h, sizeof h - 4u))
            continue;
        h.rsv[0] = 0xFFFFFFFFu;
        h.hcrc = st_crc32(&h, sizeof h - 4u);
        memcpy(nor + APP_STORE_POOL_BASE + i * ST_SECTOR, &h, sizeof h);
    }
}
typedef struct { uint8_t pool[APP_STORE_POOL_N * 4096u]; } snap_t;
static void snap(snap_t *s) { memcpy(s->pool, nor + APP_STORE_POOL_BASE, sizeof s->pool); }
static void back(const snap_t *s) { memcpy(nor + APP_STORE_POOL_BASE, s->pool, sizeof s->pool); }

/* the steps worth a cut in the save just run: each erase, header and first page after an erase, and the last */
static int cuts_of(int *at, int max)
{
    int n = 0;
    for (int i = 0; i < ops && i < 4096 && n < max; i++)
        if (op_kind[i] != 'P' || (i && op_kind[i - 1] == 'E'))
            at[n++] = i;
    return n;
}
#define MAXCUT 64
static int cleaned;                                   /* cuts inside the erase of a cut save's leftovers */
static int lost, runs, refused, lost_mid;             /* (lost_mid: by the other saves alone, no second cut) */
static void judge(int got, int older, int newer, const char *where, int a, int b, int c)
{
    runs++;
    if ((got == older || got == newer) && raw_ok())
        return;
    if (lost++ < 3)
        printf("  %s: cut %d, %d, %d: loads %d, not %d or %d\n", where, a, b, c, got, older, newer);
}
/* saves of slot 1 cut one after another, reloaded between. mid: what the session does after the first reload, before the
 * next save (0 nothing) */
static void cut_chain(const char *where, int pages, int spare, void (*mid)(int), int stride)
{
    static snap_t s0, s1, s2;
    int at1[MAXCUT], at2[MAXCUT], at3[MAXCUT], n1, n2, n3, v1, v2, v3, need;
    lost = runs = refused = lost_mid = 0;
    wipe();
    save_ver(1, 1, pages);
    need = save_objects();
    raw_fill(need + spare);
    if (mid)                                          /* (the whole save's copies then in the pool's first sectors: of */
        save_ver(1, 0, pages);                        /* equal ones it takes the first) */
    save_ver(1, 2, pages);                            /* (the copies before the current ones are there, as in use) */
    snap(&s0);
    if (boot_ver(1) != 2)
        lost++;
    ops = 0;
    refused += save_ver(1, 3, pages) != 0;
    n1 = cuts_of(at1, MAXCUT);
    for (int i = 0; i < n1; i++) {
        back(&s0), boot_ver(1);
        ops = 0, cut_at = at1[i], half = i & 1;
        save_ver(1, 3, pages);
        judge(v1 = boot_ver(1), 2, 3, where, i, -1, -1);
        if (mid) {
            int was = lost;
            mid(i);
            judge(boot_ver(1), v1, v1, where, i, -2, -1);
            lost_mid += lost != was;
        }
        if (v1 < 0)
            continue;
        snap(&s1);
        ops = 0;
        refused += save_ver(1, 4, pages) != 0;
        judge(boot_ver(1), 4, 4, where, i, 999, -1);
        n2 = cuts_of(at2, MAXCUT);
        for (int j = i % stride; j < n2; j += stride) {
            back(&s1), boot_ver(1);
            cleaned += op_kind[at2[j]] == 'E' && op_kind[at2[j] + 1] != 'P';   /* (an erase no page follows) */
            ops = 0, cut_at = at2[j], half = (i ^ j) & 1;
            save_ver(1, 4, pages);
            judge(v2 = boot_ver(1), v1, 4, where, i, j, -1);
            if (v2 < 0)
                continue;
            snap(&s2);
            ops = 0;
            refused += save_ver(1, 5, pages) != 0;
            judge(boot_ver(1), 5, 5, where, i, j, 999);
            n3 = cuts_of(at3, MAXCUT);
            for (int k = (i + j) % 7; k < n3; k += 7) {
                back(&s2), boot_ver(1);
                ops = 0, cut_at = at3[k], half = k & 1;
                save_ver(1, 5, pages);
                judge(v3 = boot_ver(1), v2, 5, where, i, j, k);
            }
        }
    }
    printf("  %s: %d loads, the first save cut at %d steps: %d lost", where, runs, n1, lost);
    printf(mid ? ", %d with no second cut\n" : "\n", lost_mid);
}
static void mid_preset(int i)                         /* user presets saved: each takes a sector of the pool */
{
    user_preset_t u;
    memset(&u, 0, sizeof u);
    memcpy(u.par, proj.trk[1].par, NTP_SOUND);
    u.engine = proj.trk[1].par[TP_ENGINE];
    for (int k = 0; k < 4; k++) {
        u.name[0] = (char)('A' + (i + k) % 26);
        user_preset_set((k & 1) * 32, &u);
    }
}
static void mid_other(int i)                          /* another slot's song saved again, object by object */
{
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < raw_n && k < 4; k++)
            st_save((uint32_t)OBJ_PROJ(3, k), raw_of(k), 600u);
}
static void mid_touch(int i)                          /* the load from PROJECTS: the settings alone */
{
    if (project_touch(1))
        lost++;
}

/* slot 1's project not the open one: the open one (slot 0) is saved over it, cut; the unit starts on slot 0 */
static void save_to(int spare)
{
    static snap_t s0, s1;
    int at1[MAXCUT], at2[MAXCUT], n1, n2;
    lost = runs = refused = 0;
    wipe();
    save_ver(1, 1, NSTEPS_IN);
    save_ver(1, 2, NSTEPS_IN);
    save_ver(0, 10, NSTEPS_IN);
    raw_fill(save_objects() + spare);
    snap(&s0);
    ops = 0;
    boot_ver(0);
    refused += save_ver(1, 3, NSTEPS_IN) != 0;
    n1 = cuts_of(at1, MAXCUT);
    for (int i = 0; i < n1; i++) {
        int v1;
        back(&s0), boot_ver(0);
        ops = 0, cut_at = at1[i], half = i & 1;
        save_ver(1, 3, NSTEPS_IN);
        judge(boot_ver(0), 10, 10, "SAVE TO, the open one", i, -1, -1);
        for (int k = 0; k < 3; k++)                   /* (the open project saved on: it needs the pool's room) */
            refused += save_ver(0, 11 + k, NSTEPS_IN) != 0;
        snap(&s1);
        judge(v1 = boot_ver(1), 2, 3, "SAVE TO, one cut", i, -1, -1);
        back(&s1), boot_ver(0);
        ops = 0;
        refused += save_ver(1, 4, NSTEPS_IN) != 0;
        n2 = cuts_of(at2, MAXCUT);
        for (int j = i % 2; j < n2; j += 2) {
            back(&s1), boot_ver(0);
            ops = 0, cut_at = at2[j], half = j & 1;
            save_ver(1, 4, NSTEPS_IN);
            judge(boot_ver(1), v1, 4, "SAVE TO, two cuts", i, j, -1);
        }
    }
}

/* a write of the save goes wrong and the session goes on: saved again (the same edits, or more), cut */
static void failed(int how, int spare)
{
    static snap_t s0;
    int at1[MAXCUT], at2[MAXCUT], n1, n2;
    lost = runs = refused = 0;
    wipe();
    save_ver(1, 1, NSTEPS_IN);
    raw_fill(save_objects() + spare);
    save_ver(1, 2, NSTEPS_IN);
    snap(&s0);
    boot_ver(1);
    ops = 0;
    save_ver(1, 3, NSTEPS_IN);
    n1 = cuts_of(at1, MAXCUT);
    for (int i = 0; i < n1; i++)
        for (int again = 3; again <= 4; again++) {    /* (3: the retry of the very same project) */
            n2 = 1;
            for (int j = -1; j < n2; j += 1 + (j >= 0)) {
                int rc, was;
                back(&s0), boot_ver(1);
                ops = 0, fail_at = at1[i], fail_how = how;
                rc = save_ver(1, 3, NSTEPS_IN);
                fail_at = -1, deaf = 0;
                was = rc ? 2 : 3;
                if (rc && project_store_err() == 0)
                    lost++;                           /* (a failure must say why) */
                ops = 0, cut_at = j < 0 ? -1 : at2[j], half = j & 1;
                rc = save_ver(1, again, NSTEPS_IN);
                if (j < 0) {                          /* the retry whole; its steps are the ones cut next */
                    refused += rc != 0;
                    n2 = cuts_of(at2, MAXCUT);
                    judge(boot_ver(1), again, again, "failed, saved again", i, -1, how);
                } else {                              /* (object 0 not read back may be whole: then 3 is the last) */
                    int v = boot_ver(1);
                    judge(v, v == 3 ? 3 : was, again, "failed, saved again, cut", i, j, how);
                }
            }
        }
}

/* a store an older build cut (no stamps), loaded: the copies the load had to take are the current ones from then on, so
 * other saves leave them, though the project itself is never saved */
static void old_store(void)
{
    static snap_t s0;
    int at[MAXCUT], n, need;
    lost = runs = 0;
    wipe();
    save_ver(1, 1, NSTEPS_IN);
    need = save_objects();
    save_ver(1, 2, NSTEPS_IN);
    raw_fill(need);
    snap(&s0);
    ops = 0;
    save_ver(1, 3, NSTEPS_IN);
    n = cuts_of(at, MAXCUT);
    for (int i = 0; i < n; i++) {
        int v;
        back(&s0), boot_ver(1);
        ops = 0, cut_at = at[i], half = i & 1;
        save_ver(1, 3, NSTEPS_IN);
        unstamp();
        judge(v = boot_ver(1), 2, 3, "an older build's cut store", i, -1, -1);
        mid_preset(i);
        judge(boot_ver(1), v, v, "... loaded, presets saved, cut", i, -2, -1);
    }
}
static uint32_t obj0_byte(int slot)                   /* the flash offset of a byte of its object 0's current copy */
{
    st_hdr_t h;
    const int c = st_current((uint32_t)OBJ_PROJ(slot, 0), &h);
    return st_sector((uint32_t)OBJ_PROJ(slot, 0), (uint32_t)c) + ST_PAYLOAD_OFF + 44u;
}
/* version v's patterns kept, the settings alone changed: version w */
static void settings_alone(int v, int w) { proj.tempo_x10 = (uint16_t)(1000 + w); ver_sum[w] = ver_sum[v]; }

int main(void)
{
    char what[120];
    static snap_t s;
    int v, n;
    project_blank();
    wipe();
    v = save_ver(1, 1, NSTEPS_IN);
    printf("  a project of %d objects, %u B packed (%d)\n", save_objects(), (unsigned)packed_len, v);
    check("a project saved loads as it was", v == 0 && boot_ver(1) == 1);
    {   /* what an ordinary save costs. The figures are those of a save of every object: an erase each, a program a
         * page and one a header; nothing else erased, the first save after a start or the tenth */
        int ok = 1;
        for (int k = 0; k < 10; k++) {
            int e = 0, want_e = 0, want_o = 0;
            make(20 + 2 * k + 1, NSTEPS_IN);
            ops = erases = 0;
            ok &= project_save(1) == 0;
            for (int q = 0; q < PROJ_NOBJ; q++) {
                int len = st_size((uint32_t)OBJ_PROJ(1, q));
                if (len > 0)
                    want_e++, want_o += 2 + (len + 255) / 256;
            }
            e = erases;
            ok &= e == want_e && ops == want_o;
            if (!k)
                printf("  a save: %d erases, %d flash steps (%d and %d wanted)\n", e, ops, want_e, want_o);
        }
        check("an ordinary save: an erase an object written, and no other", ok);
    }
    for (int spare = 0; spare <= 12; spare += spare ? 9 : 3) {
        cut_chain("cuts", NSTEPS_IN, spare, 0, 2);
        snprintf(what, sizeof what, "three saves cut one after another, %d sectors to spare: always a whole save", spare);
        check(what, !lost && !refused && runs > 150);
    }
    check("... cuts inside the erase of what a cut save left among them", cleaned > 20);
    cut_chain("cuts and presets", NSTEPS_IN, 2, mid_preset, 4);
    check("one cut, then user presets saved, then more cuts: a whole save", !lost && !refused);
    cut_chain("cuts and another slot", NSTEPS_IN, 0, mid_other, 4);
    check("one cut, then another slot's saves, then more cuts: a whole save", !lost && !refused);
    cut_chain("cuts and the touch", NSTEPS_IN, 0, mid_touch, 4);
    check("one cut, then the load's touch, then more cuts: a whole save", !lost && !refused);
    for (int spare = 0; spare <= 6; spare += 6) {
        save_to(spare);
        snprintf(what, sizeof what, "SAVE TO over another slot cut, twice, the open one saved between, %d to spare", spare);
        check(what, !lost && !refused && runs > 60);
    }
    failed(F_ERROR, 0);
    check("a write that fails with an error, then saved again and cut: a whole save", !lost && !refused);
    failed(F_LOST, 0);
    check("... that did not take (not read back, no copy left)", !lost && !refused);
    failed(F_DEAF, 0);
    check("... that took but did not read back (a whole copy left)", !lost && !refused);

    {   /* a save refused (the pool too full for it) after a cut one: nothing lost, and it works once there is room */
        int at[MAXCUT];
        lost = 0;
        wipe();
        save_ver(1, 1, 8);
        raw_fill(save_objects());
        save_ver(1, 2, 8);
        snap(&s);
        ops = 0;
        save_ver(1, 3, 8);
        n = cuts_of(at, MAXCUT);
        for (int i = 0; i < n - 1; i++) {             /* (not its last step: that is the commit) */
            back(&s), boot_ver(1);
            ops = 0, cut_at = at[i];
            save_ver(1, 3, 8);
            v = boot_ver(1);
            lost += save_ver(1, 4, NSTEPS_IN) != -7 || boot_ver(1) != v || !raw_ok();
            lost += save_ver(1, 5, 8) != 0 || boot_ver(1) != 5 || !raw_ok();
        }
        check("a cut save, then one too big (MEMORY FULL): the project as it was, and saves again", !lost && n > 3);
    }
    {   /* a slot deleted, the delete cut at every step, then used again */
        lost = 0;
        wipe();
        for (int k = 1; k <= 9; k++)                  /* (its object 0 far on) */
            save_ver(1, k, NSTEPS_IN);
        snap(&s);
        ops = 0;
        project_delete(1);
        n = ops;
        for (int i = 0; i <= n; i++) {
            back(&s), boot_ver(0);
            ops = 0, cut_at = i, half = i & 1;
            project_delete(1);
            v = boot_ver(1);
            lost += v != 9 && v != 8 && v != -2 && v != -1;
            boot_ver(0);
            for (int k = 12; k < 25; k++)
                lost += save_ver(1, k, k & 2 ? NSTEPS_IN : 8) != 0 || boot_ver(1) != k;
        }
        check("a slot deleted, that cut anywhere, saves thirteen projects after", !lost && n > 3);
    }
    {   /* a store an older build cut: its copies carry no stamp. Each loads through the copies before, the load's touch and
         * other saves leave it whole, and so does a cut of the next save */
        int at[MAXCUT], at2[MAXCUT], n2;
        static snap_t s1;
        lost = 0;
        wipe();
        save_ver(1, 1, NSTEPS_IN);
        save_ver(1, 2, NSTEPS_IN);
        snap(&s);
        ops = 0;
        save_ver(1, 3, NSTEPS_IN);
        n = cuts_of(at, MAXCUT);
        for (int i = 0; i < n; i++) {
            back(&s), boot_ver(1);
            ops = 0, cut_at = at[i], half = i & 1;
            save_ver(1, 3, NSTEPS_IN);
            unstamp();
            lost += (v = boot_ver(1)) != 2 && v != 3;
            if (i & 1)
                lost += project_touch(1) != 0 || boot_ver(1) != v;
            snap(&s1);
            ops = 0;
            lost += save_ver(1, 4, NSTEPS_IN) != 0 || boot_ver(1) != 4;
            n2 = cuts_of(at2, MAXCUT);
            for (int j = 0; j < n2; j++) {
                int got;
                back(&s1), boot_ver(1);
                ops = 0, cut_at = at2[j], half = j & 1;
                save_ver(1, 4, NSTEPS_IN);
                got = boot_ver(1);
                lost += got != v && got != 4;
            }
        }
        check("a store cut under a build without the stamps, then cut again: a whole save", !lost && n > 3);
    }
    old_store();
    check("such a store loaded, then user presets saved, no sector to spare: as it loaded", !lost && runs > 6);
    {   /* a whole store without stamps, object 0 read wrong once at the load, which then finds the save before: nothing of
         * the newer one may go */
        int first;
        wipe();
        save_ver(1, 1, NSTEPS_IN);
        save_ver(1, 2, NSTEPS_IN);
        unstamp();
        power_on();
        blind_at = obj0_byte(1);
        first = load_ver(1);
        check("one bad read of object 0 at a load erases nothing", first == 1 && !blind_at && boot_ver(1) == 2);
    }
    {   /* object 0's current copy goes bad after the load. The settings alone changed: a save writes the patterns too (the
         * store takes the ones there for a cut save's), a touch writes nothing */
        int rc;
        wipe();
        save_ver(1, 1, NSTEPS_IN);
        save_ver(1, 2, NSTEPS_IN);
        snap(&s);
        boot_ver(1);
        nor[obj0_byte(1)] ^= 0x10u;
        settings_alone(2, 40);
        rc = project_save(1);
        check("object 0 gone bad in the session, the settings saved: the project whole", rc == 0 && boot_ver(1) == 40);
        back(&s), boot_ver(1);
        nor[obj0_byte(1)] ^= 0x10u;
        settings_alone(2, 41);
        rc = project_touch(1);
        v = boot_ver(1);
        check("... a load's touch: refused, the save before is there", rc != 0 && v == 1);
    }
    {   /* the first save to an empty slot, cut before its commit: what it wrote is nobody's, so the other slots' room is
         * what it was */
        int at[MAXCUT], room;
        lost = 0;
        wipe();
        save_ver(0, 10, NSTEPS_IN);
        snap(&s);
        room = st_pool_room();
        ops = 0;
        save_ver(1, 3, NSTEPS_IN);
        n = cuts_of(at, MAXCUT);
        for (int i = 0; i < n - 1; i++) {
            back(&s), boot_ver(0);
            ops = 0, cut_at = at[i], half = i & 1;
            save_ver(1, 3, NSTEPS_IN);
            lost += boot_ver(0) != 10 || st_pool_room() != room || project_exists(1);
        }
        check("the first save to an empty slot cut: the room as before it", !lost && n > 3);
    }
    {   /* a backup reads each object's current copy: after SAVE TO over a closed slot was cut, those are one whole save */
        static uint8_t img[OBJ_NOBJ][ST_PAYLOAD_MAX];
        static int len[OBJ_NOBJ];
        int at[MAXCUT];
        lost = 0;
        wipe();
        save_ver(1, 1, NSTEPS_IN);
        save_ver(1, 2, NSTEPS_IN);
        save_ver(0, 10, NSTEPS_IN);
        snap(&s);
        ops = 0;
        save_ver(1, 3, NSTEPS_IN);
        n = cuts_of(at, MAXCUT);
        for (int i = 0; i < n; i++) {
            back(&s), boot_ver(0);
            ops = 0, cut_at = at[i], half = i & 1;
            save_ver(1, 3, NSTEPS_IN);
            boot_ver(0);
            for (uint32_t o = OBJ_PROJ0; o < OBJ_UP0; o++)
                len[o] = st_load(o, img[o], sizeof img[o]);
            wipe();
            for (uint32_t o = OBJ_PROJ0; o < OBJ_UP0; o++)
                if (len[o] > 0)
                    lost += st_save(o, img[o], (uint32_t)len[o]) != 0;
            v = boot_ver(1);
            lost += (v != 2 && v != 3) || boot_ver(0) != 10;
        }
        check("SAVE TO cut, then a backup, restored on an empty store: whole projects", !lost && n > 3);
    }
    printf(bad ? "FAILED\n" : "all ok\n");
    return bad != 0;
}
