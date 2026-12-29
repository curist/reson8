/* SPDX-License-Identifier: MPL-2.0 */
/* The factory presets as the app reads them (app/presets.c over instruments.c, included for their statics) against the table they are packed
 * from (tools/gen_presets.py's PRESETS[]): every one byte for byte, in order, backwards and in any order with the other
 * reads between; each engine's first alone without the region, with a damaged pack, and with a region from before the
 * packing (plain preset_t), whose build in turn takes no pack. Then packs cut short and overwritten, past the CRC: each
 * lies against an unreadable page, so one byte read past its end stops the test, and a preset between two canaries.
 *   presets_test presets.bin */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "../../app/instruments.c"
#include "../../app/presets.c"
#include "presets.h"                            /* PRESETS[], the table */

_Static_assert(sizeof PRESETS / sizeof PRESETS[0] == NPRESETS_ALL, "the table and presets_meta.h are of one run");

/* a region whose directory has one entry, the presets' */
#define AT (HBS_HEAD + HBS_ENT)
static uint8_t *res;                            /* the payload, 0 for no region */
static uint32_t res_len;
const uint8_t *plat_res(uint32_t *len) { *len = res_len; return res; }
const uint8_t *plat_res_at(uint32_t off, uint32_t n) { return res && off <= res_len && n <= res_len - off ? res + off : 0; }

static int fails;
static void check(const char *what, int ok)
{
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    fails += !ok;
}
static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }
static void region(const void *b, uint32_t n)
{
    static uint8_t pay[AT + sizeof PRESETS + 1] __attribute__((aligned(4)));
    memset(pay, 0, sizeof pay);
    put32(pay, HBS_MAGIC);
    pay[4] = HBS_VERSION;
    pay[6] = 1;
    put32(pay + 8, AT);
    pay[HBS_HEAD + 2] = HBS_FAM_PRESETS;
    put32(pay + HBS_HEAD + 4, AT);
    put32(pay + HBS_HEAD + 8, n);
    memcpy(pay + AT, b, n);
    res = pay;
    res_len = AT + n;
}
static uint32_t rnd(void)
{
    static uint32_t r = 2463534242u;
    r ^= r << 13, r ^= r >> 17, r ^= r << 5;
    return r;
}
/* preset k by every way there is; there: the build has it */
static int same(int k, int there)
{
    static const preset_t NONE;
    const preset_t *t = there ? &PRESETS[k] : &NONE;
    preset_t p;
    char nm[PRESET_NAME];
    int ok;
    memset(&p, 0xA5, sizeof p);
    ok = preset_get(k, &p) == there && !memcmp(&p, t, sizeof p);
    ok &= preset_eg(k) == (there ? t->par[TP_ENGINE] : -1) && preset_roles(k) == t->roles;
    ok &= preset_inst(k) == (there && t->par[TP_ENGINE] == EG_H1 ? t->par[TP_X1] : 0);
    memset(nm, 0xA5, sizeof nm);
    ok &= preset_text(k, nm) == nm && !memcmp(nm, t->name, sizeof nm);
    if (!ok)
        printf("        preset %d, \"%s\"\n", k, t->name);
    return ok;
}
static int first_of(int e)                          /* the table's first of an engine */
{
    for (int k = 0; k < NPRESETS; k++)
        if (PRESETS[k].par[TP_ENGINE] == e)
            return k;
    return -1;
}
static int firsts(void)
{
    int ok = preset_first(-1) == -1 && preset_first(NENGINE) == -1;
    for (int e = 0; e < NENGINE; e++)
        ok &= preset_first(e) == first_of(e);
    return ok;
}
static int all_there(void)
{
    int ok = firsts();
    for (int k = 0; k < NPRESETS; k++)
        ok &= same(k, 1);
    return ok;
}
static int few_there(void)                          /* each engine's first, and no other (from the last, so what was read
                                                     * just before a change of pack is asked for first) */
{
    int ok = 1, n = 0;
    for (int k = NPRESETS - 1; k >= 0; k--) {
        const int there = first_of(PRESETS[k].par[TP_ENGINE]) == k;
        ok &= same(k, there);
        n += there;
    }
    return ok && n > 1 && firsts();
}
/* every read there is, of a pack that may be anything: no answer is right or wrong, but nothing outside is touched */
static int survives(const uint8_t *b, uint32_t len, int step)
{
    struct { uint8_t a[16]; preset_t p; uint8_t b[16]; } s;
    struct { uint8_t a[16]; char n[PRESET_NAME]; uint8_t b[16]; } t;
    int ok = 1;
    memset(&pk, 0, sizeof pk);
    pk.b = b;
    pk.len = len;
    memset(&s, 0xA5, sizeof s);
    memset(&t, 0xA5, sizeof t);
    for (int k = -1; k <= NPRESETS; k += step) {
        preset_get(k, &s.p);
        preset_text(k, t.n);
        (void)(preset_eg(k) + preset_inst(k) + preset_roles(k));
        ok &= !s.p.name[PRESET_NAME - 1] && !t.n[PRESET_NAME - 1];
    }
    preset_first(EG_H1);
    for (int i = 0; i < 16; i++)
        ok &= s.a[i] == 0xA5 && s.b[i] == 0xA5 && t.a[i] == 0xA5 && t.b[i] == 0xA5;
    return ok;
}

int main(int argc, char **argv)
{
    static uint8_t pack[PRESETS_LEN + 1];
    const size_t page = (size_t)sysconf(_SC_PAGESIZE), room = (PRESETS_LEN + page - 1) / page * page;
    uint8_t *map, *end;
    FILE *f = argc == 2 ? fopen(argv[1], "rb") : 0;
    int ok;
    if (!f || fread(pack, 1, sizeof pack, f) != PRESETS_LEN) {
        printf("FAIL presets_test: no presets.bin of %u B\n", PRESETS_LEN);
        return 1;
    }
    fclose(f);

    region(pack, PRESETS_LEN);
    presets_find();
    check("every preset is the table's, in order", all_there());
    ok = 1;
    for (int k = NPRESETS - 1; k >= 0; k--)
        ok &= same(k, 1);
    check("   ...backwards", ok);
    for (int i = 0; i < 20000; i++) {
        preset_t p;
        char nm[PRESET_NAME];
        const int k = (int)(rnd() % NPRESETS_ALL), j = (int)(rnd() % NPRESETS_ALL);
        switch (rnd() % 4u) {                       /* (another's read first: by its name, whole, its engine, or none) */
        case 0: ok &= !strcmp(preset_text(j, nm), PRESETS[j].name); break;
        case 1: ok &= preset_get(j, &p) && !memcmp(&p, &PRESETS[j], sizeof p); break;
        case 2: ok &= preset_eg(j) == PRESETS[j].par[TP_ENGINE]; break;
        default: break;
        }
        ok &= same(k, 1);
    }
    check("   ...in any order, others read between", ok);
    check("no preset before the first or past the last", preset_eg(-1) == -1 && preset_eg(NPRESETS) == -1 &&
          preset_eg(0x3FFF) == -1 && preset_roles(-1) == 0);

    ok = same(NPRESETS - 1, 1);
    res = 0;
    presets_find();
    check("no region: each engine's first alone", ok && few_there());
    ok = 1;
    for (uint32_t i = 0; i < PRESETS_LEN; i += 97) {
        region(pack, PRESETS_LEN);
        res[AT + i] ^= 0x10u;
        presets_find();
        ok &= pk.b == PRESETS_CORE;
    }
    check("a damaged byte: the same", ok && few_there());
    region(pack, PRESETS_LEN - 1);
    presets_find();
    check("a pack a byte short: the same", few_there());
    region(PRESETS, sizeof PRESETS);
    presets_find();
    check("a region from before the packing: the same", few_there());
    check("   ...which that build itself takes",
          instr_presets(sizeof PRESETS, hbs_crc32((const uint8_t *)PRESETS, sizeof PRESETS)) == res + AT);
    region(pack, PRESETS_LEN);
    check("   ...and no pack", !instr_presets(sizeof PRESETS, hbs_crc32((const uint8_t *)PRESETS, sizeof PRESETS)));
    presets_find();
    check("the region again: all of them", all_there());

    map = mmap(0, room + page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (map == MAP_FAILED || mprotect(map + room, page, PROT_NONE)) {
        printf("FAIL presets_test: no guard page\n");
        return 1;
    }
    end = map + room;
    ok = 1;
    for (uint32_t len = 0; len <= PRESETS_LEN; len += len < 512u ? 1u : 13u) {
        memcpy(end - len, pack, len);
        ok &= survives(end - len, len, 7);
    }
    check("cut short anywhere: no byte outside read or written", ok);
    for (int r = 0; r < 3000; r++) {                /* (a few bytes, half the time in the head, the groups and the codes) */
        memcpy(end - PRESETS_LEN, pack, PRESETS_LEN);
        for (uint32_t i = 1u + rnd() % 8u; i; i--)
            end[-(int)PRESETS_LEN + (int)(rnd() % (rnd() & 1u ? PRESETS_LEN : 600u))] = (uint8_t)rnd();
        ok &= survives(end - PRESETS_LEN, PRESETS_LEN, 11);
    }
    check("   ...overwritten: the same", ok);
    for (int r = 0; r < 1000; r++) {
        for (uint32_t i = 0; i < 700u; i++)
            end[(int)i - 700] = (uint8_t)rnd();
        ok &= survives(end - 700, 700, 11);
    }
    memset(end - 700, 0xFF, 700);
    ok &= survives(end - 700, 700, 1);
    check("   ...no pack at all: the same", ok);
    printf(fails ? "presets: %d FAILED\n" : "presets: ok\n", fails);
    return fails != 0;
}
