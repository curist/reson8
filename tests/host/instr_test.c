/* SPDX-License-Identifier: MPL-2.0 */
/* The instruments' directory (app/instruments.c): the header's checks against a payload the test provides, in place of the
 * region (plat_res below), and the payload tools/gen_instruments.py writes. The unit links nothing but itself: instruments.c reads
 * the region through plat_res and nothing else.
 *   sh tests/host/instr_test.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "instruments.h"
#include "app.h"                             /* APP_RES_SECTORS: `pay` is the region's payload at most */
#include "fm1_res.h"                         /* FM1B_RES_LEN, FM1B_RES_CUT: the fixture's payload and cut */
#include "wavetables.h"                      /* WT_NTABLE, WT_NFRAME, WT_FRAME: the tables' size */
#include "wavetables_data.h"                 /* WT: the tables the region's bytes are checked against */
#include "hybrid_set.h"                      /* HYB_PIANO_*: the builtin piano the region's entry is checked against */

/* HBS_WT_BYTES is a literal so that instruments.c needs no generated header; this is where it meets the tables */
_Static_assert(HBS_WT_BYTES == WT_NTABLE * WT_NFRAME * WT_FRAME, "the directory's table size is the tables' size");

static const uint8_t *g_res;
static uint32_t g_len;
static uint32_t g_cut;                       /* 0: one run (cut == len); else the cut between the two runs */

const uint8_t *plat_res(uint32_t *len)
{
    if (len)
        *len = g_res ? g_len : 0u;
    return g_res;
}

const uint8_t *plat_res_at(uint32_t off, uint32_t n)
{
    uint32_t cut = g_cut ? g_cut : g_len;
    if (!g_res)
        return 0;
    if (off <= cut && n <= cut - off)
        return g_res + off;
    if (g_cut && off >= g_cut && off - g_cut <= g_len - g_cut &&
        n <= (g_len - g_cut) - (off - g_cut))
        return g_res + off;
    return 0;
}

static int fails;

static void check(const char *name, int want_ok, int want_count)
{
    int ok = instr_ok(), count = instr_count();
    if (ok == want_ok && count == want_count) {
        printf("  ok    %s (ok %d, count %d)\n", name, ok, count);
    } else {
        printf("  FAIL  %s: ok %d count %d, wanted ok %d count %d\n", name, ok, count, want_ok, want_count);
        fails++;
    }
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put16(uint8_t *p, uint32_t at, uint16_t v)
{
    p[at] = (uint8_t)v;
    p[at + 1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t at, uint32_t v)
{
    p[at] = (uint8_t)v;
    p[at + 1] = (uint8_t)(v >> 8);
    p[at + 2] = (uint8_t)(v >> 16);
    p[at + 3] = (uint8_t)(v >> 24);
}

static uint8_t pay[FM1B_RES_LEN];            /* the logical payload: run A, then run B when there is one */

/* the header alone, count 0: a region that holds no sets, which is valid (one run: cut == len) */
static void good(void)
{
    memset(pay, 0, sizeof pay);
    put32(pay, 0, HBS_MAGIC);
    put16(pay, 4, HBS_VERSION);
    put16(pay, 6, 0);
    put32(pay, 8, HBS_HEAD);
    put32(pay, 12, 0);
    g_res = pay;
    g_len = HBS_HEAD;
    g_cut = 0;
}

/* the payload the generator wrote, whole: read here so the test needs no second copy of the 16 bytes */
static int read_file(const char *path, uint8_t *p, uint32_t cap, uint32_t *n)
{
    FILE *f = fopen(path, "rb");
    long size;
    if (!f)
        return -1;
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0 ||
        (size_t)size > cap || fread(p, 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        return -1;
    }
    fclose(f);
    *n = (uint32_t)size;
    return 0;
}

/* the finder: found (1) or refused (0), and a found set's own agreement with the entry that addressed it */
static void found(const char *name, int identity, int want)
{
    uint32_t len = 0, n = 0;
    const uint8_t *adp = 0;
    const uint32_t *ck = 0;
    const uint8_t *rec = instr_find(identity, &len, &adp, &ck, &n);
    int ok = rec != 0;

    if (ok)                                     /* what it answered lies inside the payload it read */
        ok = adp && ck && n > 0 && len >= 32u && (uint32_t)(rec - g_res) + len <= g_len &&
             (uint32_t)(adp - g_res) + (n + 1u) / 2u <= g_len;
    if (ok == want) {
        printf("  ok    %s (%s)\n", name, ok ? "found" : "refused");
    } else {
        printf("  FAIL  %s: %s, wanted %s\n", name, ok ? "found" : "refused", want ? "found" : "refused");
        fails++;
    }
}

/* one entry in a 140 B payload: identity 2, a record at 40..72, 128 IMA samples (64 B) at 72..136, a checkpoint at
 * 136. Each case then moves one field outside what the payload vouches for. */
static void expect(const char *name, int ok);

static void one_entry(uint32_t rec_off, uint32_t rec_len, uint32_t adp_off, uint32_t n, uint32_t ck_off)
{
    good();
    put16(pay, 6, 1);
    put32(pay, 8, HBS_HEAD + HBS_ENT);
    put16(pay, HBS_HEAD, 2);
    pay[HBS_HEAD + 2] = 1;                      /* family: hyb_parse's to check */
    put32(pay, HBS_HEAD + 4, rec_off);
    put32(pay, HBS_HEAD + 8, rec_len);
    put32(pay, HBS_HEAD + 12, adp_off);
    put32(pay, HBS_HEAD + 16, n);
    put32(pay, HBS_HEAD + 20, ck_off);
    g_len = 140;
}

/* the same one entry with two runs: the directory ends at 40 B in run A and the cut is at 64, so the entry's own
 * offsets can lie in run B or cross the cut */
static void one_entry_two(uint32_t rec_off, uint32_t rec_len, uint32_t adp_off, uint32_t n, uint32_t ck_off)
{
    one_entry(rec_off, rec_len, adp_off, n, ck_off);
    g_len = 400;
    g_cut = 64;
}

/* the entry's spans against the two runs: wholly in B answers, any span crossing the cut refuses the entry while the
 * directory stays valid */
static void cut_cases(void)
{
    one_entry_two(200, 32, 232, 256, 360);
    found("two runs: a record, its IMA stream and checkpoints all in B", 2, 1);
    expect("   ...and the directory in A stays valid", instr_ok() && instr_count() == 1);

    one_entry_two(56, 32, 72, 128, 360);
    found("two runs: a record straddling the cut is refused", 2, 0);
    expect("   ...and the directory in A stays valid", instr_ok() && instr_count() == 1);

    one_entry_two(200, 32, 56, 128, 360);
    found("two runs: an IMA stream straddling the cut is refused", 2, 0);
    expect("   ...and the directory in A stays valid", instr_ok() && instr_count() == 1);

    one_entry_two(200, 32, 232, 256, 60);
    found("two runs: checkpoints straddling the cut are refused", 2, 0);
    expect("   ...and the directory in A stays valid", instr_ok() && instr_count() == 1);

    {                                           /* the tables' bytes in B, their entry in A: the accessor answers B */
        good();
        put16(pay, 6, 1);
        put32(pay, 8, HBS_HEAD + HBS_ENT);
        put16(pay, HBS_HEAD, 0);
        pay[HBS_HEAD + 2] = HBS_FAM_WT;
        put32(pay, HBS_HEAD + 4, 1000);
        put32(pay, HBS_HEAD + 8, HBS_WT_BYTES);
        g_len = 1000 + HBS_WT_BYTES;
        g_cut = 64;
        expect("two runs: the wavetables' bytes in B are answered through the accessor",
               instr_wavetables() == (const int8_t *)(const void *)(pay + 1000));
    }
    good();
}

/* the bold and big faces' entry (family HBS_FAM_FONT, identity 0: gen_instruments.py --font, upstream LOOM 4dbbc8f1's LFL1):
 * there, its bytes in B answered in place; missing, another length, past the payload, across the cut: 0, so
 * gfx_loom.c draws the small face instead. A set's finder never answers it */
static void font_cases(void)
{
    uint32_t len = 0, n = 0;
    const uint8_t *adp = 0;
    const uint32_t *ck = 0;
    good();
    put16(pay, 6, 1);
    put32(pay, 8, HBS_HEAD + HBS_ENT);
    put16(pay, HBS_HEAD, 0);
    pay[HBS_HEAD + 2] = HBS_FAM_FONT;
    put32(pay, HBS_HEAD + 4, 200);
    put32(pay, HBS_HEAD + 8, 100);
    g_len = 300;
    g_cut = 64;
    expect("font: its bytes in B answered in place", instr_bigface(100) == pay + 200);
    expect("   ...another build's length: 0", instr_bigface(99) == 0 && instr_bigface(101) == 0);
    expect("   ...never a set: instr_find(0) and instr_builtin answer 0",
           instr_find(0, &len, &adp, &ck, &n) == 0 && instr_builtin(&len, &adp, &ck, &n) == 0);
    put16(pay, HBS_HEAD, 1);                    /* (even under the piano's identity) */
    expect("   ...a font entry with identity 1 is no piano", instr_builtin(&len, &adp, &ck, &n) == 0);
    put16(pay, HBS_HEAD, 0);
    put32(pay, HBS_HEAD + 4, 250);
    expect("font: past the payload's end: 0", instr_bigface(100) == 0);
    put32(pay, HBS_HEAD + 4, 40);
    expect("font: straddling the cut between the runs: 0", instr_bigface(100) == 0);
    put32(pay, HBS_HEAD + 4, 200);
    pay[HBS_HEAD + 2] = HBS_FAM_WT;
    expect("font: no entry of family HBS_FAM_FONT (a region without it): 0", instr_bigface(100) == 0);
    pay[HBS_HEAD + 2] = HBS_FAM_FONT;
    g_res = 0;
    expect("font: no region: 0", instr_bigface(100) == 0);
    good();
}

/* CRC-32 as zlib's (instruments.c's own is static) */
static uint32_t crc32_of(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

/* the factory presets' entry (family HBS_FAM_PRESETS, identity 0: gen_instruments.py --presets): there, its bytes in B
 * answered in place for this build's length and CRC; another length, another CRC (a damaged byte, another build's set),
 * past the payload, across the cut, no entry, no region: 0, so project.c uses its built-in few. Never a set */
static void presets_cases(void)
{
    uint32_t len = 0, n = 0, crc;
    const uint8_t *adp = 0;
    const uint32_t *ck = 0;
    good();
    put16(pay, 6, 1);
    put32(pay, 8, HBS_HEAD + HBS_ENT);
    put16(pay, HBS_HEAD, 0);
    pay[HBS_HEAD + 2] = HBS_FAM_PRESETS;
    put32(pay, HBS_HEAD + 4, 200);
    put32(pay, HBS_HEAD + 8, 104);
    for (uint32_t i = 0; i < 104; i++)
        pay[200 + i] = (uint8_t)(i * 37u + 5u);
    crc = crc32_of(pay + 200, 104);
    g_len = 304;
    g_cut = 64;
    expect("presets: their bytes in B answered in place", instr_presets(104, crc) == pay + 200);
    expect("   ...another build's length: 0", instr_presets(103, crc) == 0 && instr_presets(105, crc) == 0);
    expect("   ...another CRC (another build's set): 0", instr_presets(104, crc ^ 1u) == 0);
    pay[250] ^= 0x10u;
    expect("   ...a damaged byte: 0", instr_presets(104, crc) == 0);
    pay[250] ^= 0x10u;
    expect("   ...never a set: instr_find(0) and instr_builtin answer 0",
           instr_find(0, &len, &adp, &ck, &n) == 0 && instr_builtin(&len, &adp, &ck, &n) == 0);
    put16(pay, HBS_HEAD, 1);
    expect("   ...a presets entry with identity 1 is no piano", instr_builtin(&len, &adp, &ck, &n) == 0);
    put16(pay, HBS_HEAD, 0);
    put32(pay, HBS_HEAD + 4, 204);
    expect("presets: past the payload's end: 0", instr_presets(104, crc) == 0);
    put32(pay, HBS_HEAD + 4, 40);
    expect("presets: straddling the cut between the runs: 0", instr_presets(104, crc32_of(pay + 40, 104)) == 0);
    put32(pay, HBS_HEAD + 4, 200);
    pay[HBS_HEAD + 2] = HBS_FAM_FONT;
    expect("presets: no entry of family HBS_FAM_PRESETS (a region without them): 0", instr_presets(104, crc) == 0);
    pay[HBS_HEAD + 2] = HBS_FAM_PRESETS;
    expect("presets: restored, answered again", instr_presets(104, crc) == pay + 200);
    g_res = 0;
    expect("presets: no region: 0", instr_presets(104, crc) == 0);
    good();
}

/* the glottal table's entry (family HBS_FAM_VOX, identity 0: gen_vox.py --region, gen_instruments.py --vox): there,
 * its bytes in B answered in place; missing, short, an odd offset, past the payload, across the cut, no region: 0.
 * Never a set */
static void vox_cases(void)
{
    uint32_t len = 0, n = 0;
    const uint8_t *adp = 0;
    const uint32_t *ck = 0;

    good();
    put16(pay, 6, 1);
    put32(pay, 8, HBS_HEAD + HBS_ENT);
    put16(pay, HBS_HEAD, 0);
    pay[HBS_HEAD + 2] = HBS_FAM_VOX;
    put32(pay, HBS_HEAD + 4, 200);
    put32(pay, HBS_HEAD + 8, HBS_VOX_BYTES);
    g_len = 200 + HBS_VOX_BYTES;
    g_cut = 64;
    expect("vox: the glottal table in B answered in place", instr_vox() == (const int16_t *)(const void *)(pay + 200));
    expect("   ...never a set: instr_find(0) and instr_builtin answer 0",
           instr_find(0, &len, &adp, &ck, &n) == 0 && instr_builtin(&len, &adp, &ck, &n) == 0);
    put16(pay, HBS_HEAD, 1);
    expect("   ...a vox entry with identity 1 is no piano", instr_builtin(&len, &adp, &ck, &n) == 0);
    put16(pay, HBS_HEAD, 0);
    put32(pay, HBS_HEAD + 8, HBS_VOX_BYTES - 1u);
    expect("vox: a short entry (one byte short): 0", instr_vox() == 0);
    put32(pay, HBS_HEAD + 8, HBS_VOX_BYTES);
    put32(pay, HBS_HEAD + 4, 199);             /* odd, but inside the payload: the alignment check refuses it */
    expect("vox: an odd offset: 0", instr_vox() == 0);
    put32(pay, HBS_HEAD + 4, g_len - 2u);      /* even, but its record runs past the payload */
    expect("vox: past the payload's end: 0", instr_vox() == 0);
    put32(pay, HBS_HEAD + 4, 40);
    expect("vox: straddling the cut between the runs: 0", instr_vox() == 0);
    put32(pay, HBS_HEAD + 4, 200);
    pay[HBS_HEAD + 2] = HBS_FAM_PRESETS;
    expect("vox: no entry of family HBS_FAM_VOX (a region without it): 0", instr_vox() == 0);
    pay[HBS_HEAD + 2] = HBS_FAM_VOX;
    g_res = 0;
    expect("vox: no region: 0", instr_vox() == 0);
    good();
}

/* The guitars' pick bank (HBS_FAM_PICK). Only the whole bank in place is answered. Anything else
 * leaves the guitars clean, and the entry is never a set. */
static void pick_cases(void)
{
    uint32_t len = 0, n = 0;
    const uint8_t *adp = 0;
    const uint32_t *ck = 0;

    good();
    put16(pay, 6, 1);
    put32(pay, 8, HBS_HEAD + HBS_ENT);
    put16(pay, HBS_HEAD, 0);
    pay[HBS_HEAD + 2] = HBS_FAM_PICK;
    put32(pay, HBS_HEAD + 4, 200);
    put32(pay, HBS_HEAD + 8, HBS_PICK_BYTES);
    g_len = 200 + HBS_PICK_BYTES;
    g_cut = 64;
    expect("pick: the bank in B answered in place", instr_pick() == (const int8_t *)(const void *)(pay + 200));
    expect("   ...never a set: instr_find(0) and instr_builtin answer 0",
           instr_find(0, &len, &adp, &ck, &n) == 0 && instr_builtin(&len, &adp, &ck, &n) == 0);
    put16(pay, HBS_HEAD, 2);
    expect("   ...a pick entry with the guitar's identity is no guitar", instr_find(2, &len, &adp, &ck, &n) == 0);
    put16(pay, HBS_HEAD, 0);
    put32(pay, HBS_HEAD + 8, HBS_PICK_BYTES - 4u);
    expect("pick: a short bank (one word short): 0", instr_pick() == 0);
    put32(pay, HBS_HEAD + 8, HBS_PICK_BYTES + 4u);
    expect("pick: a long bank (another build's): 0", instr_pick() == 0);
    put32(pay, HBS_HEAD + 8, HBS_PICK_BYTES);
    put32(pay, HBS_HEAD + 4, 202);
    expect("pick: an offset off 4-byte alignment: 0", instr_pick() == 0);
    put32(pay, HBS_HEAD + 4, g_len - HBS_PICK_BYTES + 4u);
    expect("pick: past the payload's end: 0", instr_pick() == 0);
    put32(pay, HBS_HEAD + 4, 40);
    g_len = 40 + HBS_PICK_BYTES;
    expect("pick: straddling the cut between the runs: 0", instr_pick() == 0);
    g_len = 200 + HBS_PICK_BYTES;
    put32(pay, HBS_HEAD + 4, 200);
    pay[HBS_HEAD + 2] = HBS_FAM_VOX;
    expect("pick: no entry of family HBS_FAM_PICK (a region without it): 0", instr_pick() == 0);
    pay[HBS_HEAD + 2] = HBS_FAM_PICK;
    expect("pick: restored, answered again", instr_pick() == (const int8_t *)(const void *)(pay + 200));
    g_res = 0;
    expect("pick: no region: 0", instr_pick() == 0);
    good();
}

/* the piano's entry, identity 1: instr_builtin answers what gen_hybrid.py compiles in, byte for byte (upstream 9cd658e) */
static void builtin_cases(void)
{
    uint32_t len = 0, n = 0;
    const uint8_t *adp = 0, *rec;
    const uint32_t *ck = 0;
    int ok;

    rec = instr_builtin(&len, &adp, &ck, &n);
    ok = rec && len == sizeof HYB_PIANO_REC && !memcmp(rec, HYB_PIANO_REC, sizeof HYB_PIANO_REC) &&
         n == HYB_PIANO_N && adp && !memcmp(adp, HYB_PIANO_ADP, sizeof HYB_PIANO_ADP) &&
         ck && !memcmp(ck, HYB_PIANO_CK, sizeof HYB_PIANO_CK);
    if (ok)
        printf("  ok    instr_builtin: the piano's record (%u B), %u samples, IMA stream and checkpoints are hybrid_set.h's\n",
               len, n);
    else {
        printf("  FAIL  instr_builtin: the piano's entry does not equal hybrid_set.h's HYB_PIANO_*\n");
        fails++;
    }
    ok = (((uintptr_t)rec | (uintptr_t)ck) & 3u) == 0;
    if (ok)
        printf("  ok    ...and the record and the checkpoints are 4-aligned in place\n");
    else {
        printf("  FAIL  ...the record or the checkpoints are not 4-aligned\n");
        fails++;
    }
}

static void expect(const char *name, int ok)
{
    if (ok)
        printf("  ok    %s\n", name);
    else {
        printf("  FAIL  %s\n", name);
        fails++;
    }
}

/* the tables' entry (family HBS_FAM_WT, identity 0): its own bytes, and what instr_wavetables refuses */
static void wavetables_cases(void)
{
    const int8_t *wt = instr_wavetables();
    uint8_t keep[sizeof pay];
    uint32_t keep_len = g_len, i, e = 0, count = instr_count();

    expect("instr_wavetables: the tables, HBS_WT_BYTES long and equal to WT's bytes",
           wt && !memcmp(wt, &WT[0][0][0], HBS_WT_BYTES) && (((uintptr_t)wt - (uintptr_t)g_res) & 3u) == 0);
    memcpy(keep, pay, keep_len);
    for (i = 0; i < count; i++)                 /* find the tables' entry */
        if (pay[HBS_HEAD + HBS_ENT * i + 2] == HBS_FAM_WT)
            e = HBS_HEAD + HBS_ENT * i;
    expect("   ...its entry is identity 0, family HBS_FAM_WT", e && !(pay[e] | pay[e + 1]) && rd32(pay + e + 8) == HBS_WT_BYTES);

    put32(pay, e + 8, HBS_WT_BYTES - 1u);
    expect("a tables' entry one byte short: instr_wavetables answers 0", instr_wavetables() == 0);
    put32(pay, e + 8, HBS_WT_BYTES + 1u);
    expect("a tables' entry one byte long: instr_wavetables answers 0", instr_wavetables() == 0);
    memcpy(pay, keep, keep_len);
    put32(pay, e + 8, HBS_WT_BYTES);
    put32(pay, e + 4, g_len - HBS_WT_BYTES + 4u);   /* 4-aligned, but its end runs 4 B past the payload */
    expect("a tables' entry whose rec_off + rec_len runs past the payload: 0", instr_wavetables() == 0);
    memcpy(pay, keep, keep_len);
    put32(pay, e + 4, rd32(pay + e + 4) + 1u);
    expect("a tables' entry off 4-byte alignment: 0", instr_wavetables() == 0);
    memcpy(pay, keep, keep_len);
    pay[e + 2] = 1;                              /* family keys, not the tables */
    expect("no entry of family HBS_FAM_WT: instr_wavetables answers 0", instr_wavetables() == 0);
    memcpy(pay, keep, keep_len);

    {                                           /* the piano's entry gone (its identity moved): instr_builtin answers 0 */
        uint32_t len = 0, n = 0, p = 0;
        const uint8_t *adp = 0;
        const uint32_t *ck = 0;
        for (i = 0; i < count; i++)
            if ((pay[HBS_HEAD + HBS_ENT * i] | (uint32_t)pay[HBS_HEAD + HBS_ENT * i + 1] << 8) == 1u)
                p = HBS_HEAD + HBS_ENT * i;
        expect("the piano's entry is there", p != 0);
        put16(pay, p, 9);
        expect("no piano entry: instr_builtin answers 0", instr_builtin(&len, &adp, &ck, &n) == 0);
        memcpy(pay, keep, keep_len);
        put32(pay, p + 4, 2u);                  /* off 4-byte alignment */
        expect("a piano entry off 4-byte alignment: instr_builtin answers 0", instr_builtin(&len, &adp, &ck, &n) == 0);
        memcpy(pay, keep, keep_len);
        put32(pay, p + 8, g_len);               /* a record running past the payload */
        expect("a piano record past the payload: instr_builtin answers 0", instr_builtin(&len, &adp, &ck, &n) == 0);
        memcpy(pay, keep, keep_len);
    }
    expect("restored: the tables and the piano answer again", instr_wavetables() != 0);
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: instr_test TOOLS_GEN_INSTRUMENTS_OUTPUT\n");
        return 2;
    }

    good();
    check("count 0", 1, 0);
    font_cases();
    presets_cases();
    vox_cases();
    pick_cases();

    good();
    put32(pay, 0, 0x30534248u);   /* "HBS0" */
    check("magic HBS0", 0, 0);

    good();
    put16(pay, 4, 3);
    check("version 3", 0, 0);

    good();
    put16(pay, 4, 1);
    check("version 1, the one before the piano's and the tables' entries", 0, 0);

    good();
    check("version 2, this build's", 1, 0);

    good();
    put16(pay, 6, 1);
    check("count 1, len 16", 0, 0);

    /* one entry, and the payload exactly as long as the table needs: the positive case (the count is what a
     * caller reads, so it must not answer 0 for a directory that holds one) */
    good();
    put16(pay, 6, 1);
    put32(pay, 8, HBS_HEAD + HBS_ENT);
    g_len = HBS_HEAD + HBS_ENT;
    check("count 1, len 40", 1, 1);

    /* one byte short of that: the table's last entry does not fit, so the boundary refuses (a torn or truncated
     * payload, which the platform's CRC cannot see once a host writes a shorter file) */
    good();
    put16(pay, 6, 1);
    put32(pay, 8, HBS_HEAD + HBS_ENT);
    g_len = HBS_HEAD + HBS_ENT - 1u;
    check("count 1, len 39", 0, 0);

    good();
    g_len = HBS_HEAD - 4u;
    check("len 12", 0, 0);

    g_res = 0;
    g_len = 0;
    check("no region", 0, 0);

    if (read_file(argv[1], pay, (uint32_t)FM1B_RES_CUT, &g_len) != 0) {
        printf("  FAIL  %s: cannot read it\n", argv[1]);
        fails++;
    } else {
        g_cut = (uint32_t)FM1B_RES_CUT;
#if FM1B_RES2_LEN
        {
            uint32_t n2 = 0;
            if (argc < 3 || read_file(argv[2], pay + FM1B_RES_CUT, (uint32_t)FM1B_RES2_LEN, &n2) != 0 ||
                g_len != FM1B_RES_CUT || n2 != FM1B_RES2_LEN) {
                printf("  FAIL  run B: cannot read %s\n", argc < 3 ? "(no second file)" : argv[2]);
                fails++;
            } else {
                g_len = FM1B_RES_LEN;
            }
        }
#endif
        g_res = pay;
        check("tools/gen_instruments.py's payload: the directory holds its sets", 1, (int)(pay[6] | (uint32_t)pay[7] << 8));
        found("its guitar, by identity 2", 2, 1);
        found("its bass, by identity 3", 3, 1);
        found("its EP200, by identity 7", 7, 1);
        found("its harp, by identity 8", 8, 1);
        found("its steel-string, by identity 9", 9, 1);
        found("its cello, by identity 10", 10, 1);
        {                                       /* (the entry's record length is the record's own at its offset 24) */
            uint32_t len = 0, n = 0;
            const uint8_t *adp = 0, *rec;
            const uint32_t *ck = 0;
            rec = instr_find(2, &len, &adp, &ck, &n);
            if (rec && rd32(rec + 24) == len && rec[0] == 'H' && rec[1] == 'Y')
                printf("  ok    the entry's rec_len (%u B) is the record's own, and the bytes say HYB1\n", len);
            else {
                printf("  FAIL  the entry's rec_len and the record's own length disagree\n");
                fails++;
            }
        }
        found("   ...and the builtin's identity is answered 0 at once", 1, 0);
        found("   ...and the tables' identity (0) is answered 0 too: they are not a set", 0, 0);
        found("   ...and an identity the region lacks", instr_count() + 2, 0);  /* (the sets are 2..count - 1: of the count, identity 1 is the piano's entry and identity 0 the tables') */
        builtin_cases();
        wavetables_cases();
        {                                       /* the glottal table's entry (family HBS_FAM_VOX, identity 0) */
            const int16_t *vox = instr_vox();
            uint32_t e = 0, ei, nent = pay[6] | (uint32_t)pay[7] << 8;
            for (ei = 0; ei < nent; ei++)
                if (pay[HBS_HEAD + HBS_ENT * ei + 2] == HBS_FAM_VOX)
                    e = HBS_HEAD + HBS_ENT * ei;
            expect("instr_vox: the glottal table in place, 2-aligned", vox && (((uintptr_t)vox) & 1u) == 0);
            expect("   ...its entry is identity 0, family HBS_FAM_VOX, rec_len HBS_VOX_BYTES",
                   e && !(pay[e] | pay[e + 1]) && rd32(pay + e + 8) == HBS_VOX_BYTES);
        }
        {                                       /* the guitars' one pick bank */
            const int8_t *pick = instr_pick();
            uint32_t e = 0, ei, nent = pay[6] | (uint32_t)pay[7] << 8, at = 0;
            for (ei = 0; ei < nent; ei++)
                if (pay[HBS_HEAD + HBS_ENT * ei + 2] == HBS_FAM_PICK)
                    e = HBS_HEAD + HBS_ENT * ei, at++;
            expect("instr_pick: one entry, identity 0, the whole bank in place",
                   pick && at == 1 && !(pay[e] | pay[e + 1]) && rd32(pay + e + 8) == HBS_PICK_BYTES &&
                   (const uint8_t *)(const void *)pick == pay + rd32(pay + e + 4));
#if FM1B_RES2_LEN
            expect("   ...its bytes in run A", e && rd32(pay + e + 4) + HBS_PICK_BYTES <= (uint32_t)FM1B_RES_CUT);
#endif
        }
    }

    /* the header's own length is the directory's, not the payload's */
    good();
    put16(pay, 6, 1);
    g_len = HBS_HEAD + HBS_ENT;
    check("count 1, the header's len still 16", 0, 0);

    one_entry(40, 32, 72, 128, 136);
    found("one entry, every field inside the payload", 2, 1);
    one_entry(41, 32, 72, 128, 136);
    found("a record off 4-byte alignment", 2, 0);
    one_entry(40, 200, 72, 128, 136);
    found("a record that runs past the payload", 2, 0);
    one_entry(40, 16, 72, 128, 136);
    found("a record shorter than a HYB1 header", 2, 0);
    one_entry(40, 32, 141, 128, 136);
    found("an attack stream past the payload", 2, 0);
    one_entry(40, 32, 72, 0x40000000u, 136);
    found("a sample count the payload cannot hold", 2, 0);
    one_entry(40, 32, 72, 128, 137);
    found("checkpoints off 4-byte alignment", 2, 0);
    one_entry(40, 32, 72, 128, 140);
    found("checkpoints past the payload", 2, 0);
    one_entry(40, 32, 72, 128, 136);
    found("identity 1, with a row of its own in the region", 1, 0);

    cut_cases();

    if (fails) {
        printf("instruments: %d FAIL\n", fails);
        return 1;
    }
    printf("instruments: all ok\n");
    return 0;
}
