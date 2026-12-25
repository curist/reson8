/* SPDX-License-Identifier: MPL-2.0 */
/* The resource region's validator and transfer: fm1-base's device/res.c on a simulated NOR (the whole 1 MiB, as
 * store8_test.c does: res.c addresses the flash absolutely, APP_RES_BASE = 0xC9000; with a second run run B is at
 * fm1_res.h's FM1B_RES2_BASE = 0xEA000). A good record - the build's magic, length, payload CRC-32 and the header's own
 * CRC-32 - is the only one plat_res answers; a wrong magic, length, payload CRC or header CRC, a torn payload, an erased
 * region and another build's record (its own record valid, over a different length) all give 0. With two runs both
 * records must check: A committed without B is no readable bank either. plat_res_at answers a span only when it lies
 * wholly in one run; the cut is never bridged.
 *
 * The simulated NOR enforces what the device's flash does (a program stays inside one 256-byte page, run A writes only
 * through the store's calls in the data area, run B only through plat_data_erase/plat_data_write), records every
 * programmed byte, can fail a write part-way (a torn write) and can serve a chunk with a forbidden run B tail pair
 * (0x00/0x00: a bit-subset of "A"/"T").
 *
 * res.c has no #include lines and takes its symbols from the build (backup.c's RS_*, app.h's region and store map,
 * plat.h's data window, the generated fm1_res.h), so this file defines them before including it, and the flash and
 * the RS hooks are here. The payload is the fixture res_test.sh's split generator wrote: build/res-test-two/instr_res.bin
 * (run A, the instruments' directory) and, when fm1_res.h has FM1B_RES2_LEN, build/res-test-two/instr_res2.bin (run B).
 * Compiled twice by res_test.sh: with -Ibuild/res-test-one (one run) and -Ibuild/res-test-two (two runs). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* --- what the build defines for device/res.c --- */
#define FM1B_BACKUP 1
#define ST_SECTOR 4096u
#define PLAT_DATA_LO 0x9F000u
#define PLAT_DATA_HI 0xE0000u
#define APP_STORE_POOL
#define APP_STORE_POOL_BASE 0x9F000u
#define APP_STORE_POOL_N 42u
#define APP_RES_BASE 0xC9000u
#define APP_RES_SECTORS 19u
#define APP_RES2_BASE 0xEA000u
#define APP_RES2_SECTORS 18u
#define RS_OK_ADDR 0xC0000000u
#define RS_FAIL_ADDR 0xCF000000u
enum { RS_E_SIZE = 1, RS_E_FETCH, RS_E_HEAD, RS_E_OBJ, RS_E_CRC, RS_E_TOTAL, RS_E_ERASE, RS_E_PROG, RS_E_VERIFY,
       RS_E_PLAYING, RS_E_NO, RS_E_COMMIT };

#include "fm1_res.h"   /* FM1B_RES_LEN/CRC/CUT/CRC_A/BASE, and RES2 when two runs: tests/host/res_test.sh */

/* --- the flash: one 1 MiB NOR, as store8_test.c's store --- */
static uint8_t nor[0x100000];
static uint8_t touched[0x100000];                  /* every byte a program wrote (res_rx's own bytes only) */
static uint32_t st_pool_scan = APP_STORE_POOL_N;   /* the store's move finished: res.c's APP_STORE_POOL branch */
static int nor_violations;                         /* a write across a page or outside its run's calls */
static long fault_after = -1;                      /* fail the program after this many bytes (-1: never) */
static long written_bytes;                         /* how many bytes the NOR has programmed so far */
static int fail_tail_at = -1;                      /* rs_fetch turns this logical pair into 0x00/0x00 */
static int cross_cut_fetches;

static uint32_t crc32(const void *p, uint32_t n)   /* zlib's CRC-32 */
{
    const uint8_t *b = p;
    uint32_t c = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {
        c ^= b[i];
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
static uint32_t st_crc32(const void *p, uint32_t n) { return crc32(p, n); }

static int in_range(uint32_t off, uint32_t n, uint32_t lo, uint32_t hi)
{
    return off >= lo && off <= hi && n <= hi - off;
}
static int store_ok(uint32_t off, uint32_t n)   /* FL_STORE_OK: the data area, GLOB and AUTO; never USR */
{
    return in_range(off, n, PLAT_DATA_LO, PLAT_DATA_HI) || in_range(off, n, 0xE5000u, 0xE7000u) ||
           in_range(off, n, 0xFC000u, 0xFF000u);
}
static int data_ok(uint32_t off, uint32_t n)    /* PLAT_DATA_OK: the data area, XDATA0, XDATA1 and XDATA2 */
{
    return in_range(off, n, PLAT_DATA_LO, PLAT_DATA_HI) || in_range(off, n, 0x97000u, 0x97000u) ||
           in_range(off, n, 0xE5000u, 0xFC000u) || in_range(off, n, 0xFC000u, 0xFF000u);
}
static int st_read(uint32_t off, void *dst, uint32_t n)
{
    if (off > sizeof nor || n > sizeof nor - off)
        return -1;
    memcpy(dst, nor + off, n);
    return 0;
}
static int st_erase(uint32_t off)
{
    if ((off & 0xFFFu) || !store_ok(off, ST_SECTOR)) {
        nor_violations++;
        return -1;
    }
    memset(nor + off, 0xFF, ST_SECTOR);
    return 0;
}
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *s = src;
    uint32_t k = n;
    if (!n)
        return 0;
    if ((off & 0xFFu) + n > 256u || !store_ok(off, n)) {   /* one page, and the store's own range */
        nor_violations++;
        return -1;
    }
    if (fault_after >= 0) {
        if (written_bytes >= fault_after)
            return -1;
        if ((long)k > fault_after - written_bytes)
            k = (uint32_t)(fault_after - written_bytes);
    }
    for (uint32_t i = 0; i < k; i++) {
        nor[off + i] &= s[i];
        touched[off + i] = 1;
    }
    written_bytes += (long)k;
    return k == n ? 0 : -1;
}
static int plat_data_erase(uint32_t off)
{
    if ((off & 0xFFFu) || !data_ok(off, ST_SECTOR)) {
        nor_violations++;
        return -1;
    }
    memset(nor + off, 0xFF, ST_SECTOR);
    return 0;
}
static int plat_data_write(uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *s = src;
    uint32_t k = n;
    if (!n)
        return 0;
    if ((off & 0xFFu) + n > 256u || !data_ok(off, n)) {    /* one page, and a data window (USR is XDATA1) */
        nor_violations++;
        return -1;
    }
    if (fault_after >= 0) {
        if (written_bytes >= fault_after)
            return -1;
        if ((long)k > fault_after - written_bytes)
            k = (uint32_t)(fault_after - written_bytes);
    }
    for (uint32_t i = 0; i < k; i++) {
        nor[off + i] &= s[i];
        touched[off + i] = 1;
    }
    written_bytes += (long)k;
    return k == n ? 0 : -1;
}
static const uint8_t *plat_data(uint32_t off) { return data_ok(off, 1u) ? nor + off : 0; }

/* --- the host's push: rs_fetch serves the logical payload A then B; other RS hooks inert --- */
static uint8_t src[FM1B_RES_LEN];                  /* the logical payload the fixture holds */
static int rs_fetch(uint32_t addr, uint8_t *dst, uint32_t n)
{
    if (addr > FM1B_RES_LEN || n > FM1B_RES_LEN - addr)
        return -1;
    memcpy(dst, src + addr, n);
    if (addr < FM1B_RES_CUT && addr + n > FM1B_RES_CUT)
        cross_cut_fetches++;
    if (fail_tail_at >= 0) {
        const uint32_t f = (uint32_t)fail_tail_at;
        for (uint32_t i = 0; i < n; i++)
            if (addr + i == f || addr + i == f + 1u)
                dst[i] = 0x00u;
    }
    return 0;
}
static int rs_note(uint32_t addr) { (void)addr; return 0; }
static int rs_playing(void) { return 0; }
static void rs_begin(void) {}
static void rs_show(uint32_t pct) { (void)pct; }
static void rs_screen(const char *a, const char *b) { (void)a; (void)b; }
static int ota_read(uint32_t addr, uint8_t *dst, uint32_t n) { (void)addr; (void)dst; (void)n; return -1; }
static uint8_t bu_buf[512] __attribute__((aligned(4)));   /* res_rx's 512-byte fetch */
static uint8_t st_buf[256] __attribute__((aligned(4)));   /* (res_rx writes through it 256 bytes at a time: fm1-base
                                                         * 20c0a45; the device's is storage.c's, plat_store_buf) */

#include "res.c"

static int bad;
static void check(const char *what, int ok)
{
    printf("%-78s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

static void stub_reset(void)
{
    memset(touched, 0, sizeof touched);
    nor_violations = 0;
    fault_after = -1;
    written_bytes = 0;
    fail_tail_at = -1;
    cross_cut_fetches = 0;
}
static void region_reset(void)
{
    memset(nor, 0xFF, sizeof nor);
    stub_reset();
    res_check();
}

/* the fixture's payloads: run A, and run B when the header has one */
#ifndef RES_TEST_A
#define RES_TEST_A "build/res-test-two/instr_res.bin"
#endif
#ifndef RES_TEST_B
#define RES_TEST_B "build/res-test-two/instr_res2.bin"
#endif

static int load_payloads(void)
{
    FILE *f = fopen(RES_TEST_A, "rb");
    size_t n;
    if (!f) {
        fprintf(stderr, "no %s: run tests/host/res_test.sh first\n", RES_TEST_A);
        return -1;
    }
    n = fread(src, 1, (size_t)FM1B_RES_CUT, f);
    fclose(f);
    if (n != FM1B_RES_CUT) {
        fprintf(stderr, "%s: %zu B: not run A's %u B\n", RES_TEST_A, n, (unsigned)FM1B_RES_CUT);
        return -1;
    }
#if FM1B_RES2_LEN
    f = fopen(RES_TEST_B, "rb");
    if (!f) {
        fprintf(stderr, "no %s: run tests/host/res_test.sh first\n", RES_TEST_B);
        return -1;
    }
    n = fread(src + FM1B_RES_CUT, 1, (size_t)FM1B_RES2_LEN, f);
    fclose(f);
    if (n != FM1B_RES2_LEN || crc32(src + FM1B_RES_CUT, FM1B_RES2_LEN) != FM1B_RES2_CRC) {
        fprintf(stderr, "%s: not run B's %u B, CRC %08X\n", RES_TEST_B, (unsigned)FM1B_RES2_LEN,
                (unsigned)FM1B_RES2_CRC);
        return -1;
    }
#endif
    if (crc32(src, FM1B_RES_CUT) != FM1B_RES_CRC_A || crc32(src, FM1B_RES_LEN) != FM1B_RES_CRC) {
        fprintf(stderr, "the fixture payloads are not fm1_res.h's\n");
        return -1;
    }
    return 0;
}

static void place_payloads(void)
{
    memcpy(nor + APP_RES_BASE + RES_HEAD, src, FM1B_RES_CUT);
#if FM1B_RES2_LEN
    memcpy(nor + FM1B_RES2_BASE + RES_HEAD, src + FM1B_RES_CUT, FM1B_RES2_LEN);
#endif
}

/* the commit record over len bytes of payload, CRC-32 crc: its own header CRC-32 valid */
static void commit_at(uint32_t base, uint32_t magic, uint32_t len, uint32_t crc)
{
    res_hdr_t h;
    memset(&h, 0, sizeof h);
    h.magic = magic, h.len = len, h.crc = crc;
    h.hcrc = st_crc32(&h, sizeof h - 4u);
    memcpy(nor + base, &h, sizeof h);
}
static void header_put_at(uint32_t base, uint32_t off, uint32_t v)
{
    res_hdr_t h;
    memcpy(&h, nor + base, sizeof h);
    memcpy((uint8_t *)&h + off, &v, sizeof v);
    memcpy(nor + base, &h, sizeof h);
}
#define HDR_HCRC 28u

static void good_region(void)
{
    region_reset();
    place_payloads();
    commit_at(APP_RES_BASE, RES_MAGIC, FM1B_RES_CUT, FM1B_RES_CRC_A);
#if FM1B_RES2_LEN
    commit_at(FM1B_RES2_BASE, RES_MAGIC, FM1B_RES2_LEN, FM1B_RES2_CRC);
#endif
    res_check();
}

#define NULL_AND_LEN0(what) do {                                           \
        uint32_t len_ = 0x5A5A5A5Au;                                       \
        const uint8_t *p_ = plat_res(&len_);                               \
        check(what ": plat_res 0", p_ == 0);                               \
        check(what ": *len 0", len_ == 0u);                                \
    } while (0)

static void validation_cases(void)
{
    uint32_t len;
    const uint8_t *p;

    /* the records the build writes */
    good_region();
    len = 0x5A5A5A5Au;
    p = plat_res(&len);
    check("good record: plat_res answers run A's payload in place", p == nor + APP_RES_BASE + RES_HEAD);
    check("good record: len is the logical payload's length", len == FM1B_RES_LEN);
#if FM1B_RES2_LEN
    check("two runs: the logical length is run A's plus run B's", len == FM1B_RES_CUT + FM1B_RES2_LEN &&
          FM1B_RES2_LEN > 0u);
#else
    check("one run: the logical length is run A's (CUT == LEN)", len == FM1B_RES_CUT && FM1B_RES_CUT == FM1B_RES_LEN);
#endif

    /* spans: inside a run answers; across the cut or past its end answers 0 */
    good_region();
    check("spans: the header's start answers", plat_res_at(0, 16) == nor + APP_RES_BASE + RES_HEAD);
    check("spans: A's tail answers", plat_res_at(FM1B_RES_CUT - 8, 8) == nor + APP_RES_BASE + RES_HEAD + FM1B_RES_CUT - 8);
    check("spans: all of run A answers", plat_res_at(0, FM1B_RES_CUT) == nor + APP_RES_BASE + RES_HEAD);
    check("spans: (CUT - 4, 8) answers 0", plat_res_at(FM1B_RES_CUT - 4, 8) == 0);
#if FM1B_RES2_LEN
    check("two runs: (CUT, 8) answers run B's start", plat_res_at(FM1B_RES_CUT, 8) == nor + FM1B_RES2_BASE + RES_HEAD);
    check("two runs: a span at B's start answers run B", plat_res_at(FM1B_RES_CUT, 16) == nor + FM1B_RES2_BASE + RES_HEAD);
    check("two runs: B's tail answers", plat_res_at(FM1B_RES_CUT + FM1B_RES2_LEN - 8, 8) ==
          nor + FM1B_RES2_BASE + RES_HEAD + FM1B_RES2_LEN - 8);
    check("two runs: all of run B answers", plat_res_at(FM1B_RES_CUT, FM1B_RES2_LEN) == nor + FM1B_RES2_BASE + RES_HEAD);
    check("two runs: the whole logical payload straddles the cut: 0", plat_res_at(0, FM1B_RES_LEN) == 0);
    check("two runs: a span one byte over the cut: 0", plat_res_at(FM1B_RES_CUT - 1, 2) == 0);
    check("two runs: a span past run B's end: 0", plat_res_at(FM1B_RES_CUT + FM1B_RES2_LEN - 4, 8) == 0);
    check("two runs: a span at run B's end with n > 0: 0", plat_res_at(FM1B_RES_CUT + FM1B_RES2_LEN, 8) == 0);
#else
    check("spans: (CUT, 8) answers 0", plat_res_at(FM1B_RES_CUT, 8) == 0);
    check("one run: the whole payload answers as one span", plat_res_at(0, FM1B_RES_LEN) == nor + APP_RES_BASE + RES_HEAD);
#endif

    /* a wrong magic (the header CRC-32 valid, so only the magic is wrong); in two runs run B stays valid */
    good_region();
    commit_at(APP_RES_BASE, RES_MAGIC ^ 1u, FM1B_RES_CUT, FM1B_RES_CRC_A);
    res_check();
    NULL_AND_LEN0("wrong A magic");

    good_region();
    commit_at(APP_RES_BASE, RES_MAGIC, FM1B_RES_CUT - 1u, FM1B_RES_CRC_A);
    res_check();
    NULL_AND_LEN0("wrong A length");

    good_region();
    commit_at(APP_RES_BASE, RES_MAGIC, FM1B_RES_CUT, FM1B_RES_CRC_A ^ 1u);
    res_check();
    NULL_AND_LEN0("wrong A payload CRC-32");

    /* a wrong header CRC-32: the last word written, so an interrupted commit */
    good_region();
    header_put_at(APP_RES_BASE, HDR_HCRC, st_crc32(nor + APP_RES_BASE, RES_HEAD - 4u) ^ 1u);
    res_check();
    NULL_AND_LEN0("wrong A header CRC-32");

    /* the last payload byte flipped: the record is whole, the payload is not */
    good_region();
    nor[APP_RES_BASE + RES_HEAD + FM1B_RES_CUT - 1u] ^= 1u;
    res_check();
    NULL_AND_LEN0("torn A: last payload byte flipped");

    /* erased: never written, or erased by a failed install */
    region_reset();
    NULL_AND_LEN0("erased region");

    /* another build's: its own record checks, over a different length */
    region_reset();
    memset(nor + APP_RES_BASE + RES_HEAD, 0x5A, 40960u);
    commit_at(APP_RES_BASE, RES_MAGIC, 40960u, st_crc32(nor + APP_RES_BASE + RES_HEAD, 40960u));
    res_check();
    NULL_AND_LEN0("another build's record");

#if FM1B_RES2_LEN
    /* run B's record must check too: wrong magic, length, CRC-32 or header, a torn payload, or absent */
    good_region();
    commit_at(FM1B_RES2_BASE, RES_MAGIC ^ 1u, FM1B_RES2_LEN, FM1B_RES2_CRC);
    res_check();
    NULL_AND_LEN0("wrong B magic");

    good_region();
    commit_at(FM1B_RES2_BASE, RES_MAGIC, FM1B_RES2_LEN - 1u, FM1B_RES2_CRC);
    res_check();
    NULL_AND_LEN0("wrong B length");

    good_region();
    commit_at(FM1B_RES2_BASE, RES_MAGIC, FM1B_RES2_LEN, FM1B_RES2_CRC ^ 1u);
    res_check();
    NULL_AND_LEN0("wrong B payload CRC-32");

    good_region();
    header_put_at(FM1B_RES2_BASE, HDR_HCRC, st_crc32(nor + FM1B_RES2_BASE, RES_HEAD - 4u) ^ 1u);
    res_check();
    NULL_AND_LEN0("wrong B header CRC-32");

    good_region();
    nor[FM1B_RES2_BASE + RES_HEAD + FM1B_RES2_LEN - 1u] ^= 1u;
    res_check();
    NULL_AND_LEN0("torn B: last payload byte flipped");

    region_reset();
    place_payloads();
    commit_at(APP_RES_BASE, RES_MAGIC, FM1B_RES_CUT, FM1B_RES_CRC_A);
    res_check();
    NULL_AND_LEN0("A committed with B absent");
#endif
}

static void write_cases(void)
{
    int begun = 0, rc;
    uint32_t len;
    const uint8_t *p;
    res_hdr_t h;

    region_reset();
    rc = res_rx(FM1B_RES_LEN, FM1B_RES_CRC, &begun);
    check("write: res_rx of the build's logical payload succeeds", rc == 0 && begun == 1);
    check("write: no program crossed a NOR page or left its run's calls", nor_violations == 0);
    res_check();
    len = 0;
    p = plat_res(&len);
    check("write: the written bank is readable", p == nor + APP_RES_BASE + RES_HEAD && len == FM1B_RES_LEN);
    check("write: run A's payload lands byte for byte", !memcmp(nor + APP_RES_BASE + RES_HEAD, src, FM1B_RES_CUT));
    memcpy(&h, nor + APP_RES_BASE, sizeof h);
    check("write: run A's record is magic, CUT, CRC_A and its own CRC",
          h.magic == RES_MAGIC && h.len == FM1B_RES_CUT && h.crc == FM1B_RES_CRC_A &&
          h.hcrc == st_crc32(&h, sizeof h - 4u));
#if FM1B_RES2_LEN
    check("write: run B's payload lands byte for byte",
          !memcmp(nor + FM1B_RES2_BASE + RES_HEAD, src + FM1B_RES_CUT, FM1B_RES2_LEN));
    check("write: a 512-byte pull straddled the cut", cross_cut_fetches == 1);
    check("write: the bytes either side of the cut landed in their own runs",
          !memcmp(nor + APP_RES_BASE + RES_HEAD + FM1B_RES_CUT - 8, src + FM1B_RES_CUT - 8, 8) &&
          !memcmp(nor + FM1B_RES2_BASE + RES_HEAD, src + FM1B_RES_CUT, 8));
    memcpy(&h, nor + FM1B_RES2_BASE, sizeof h);
    check("write: run B's record is magic, RES2_LEN, RES2_CRC and its own CRC",
          h.magic == RES_MAGIC && h.len == FM1B_RES2_LEN && h.crc == FM1B_RES2_CRC &&
          h.hcrc == st_crc32(&h, sizeof h - 4u));
    check("write: spans answer over the written bank",
          plat_res_at(FM1B_RES_CUT - 4, 4) == nor + APP_RES_BASE + RES_HEAD + FM1B_RES_CUT - 4 &&
          plat_res_at(FM1B_RES_CUT, 4) == nor + FM1B_RES2_BASE + RES_HEAD &&
          plat_res_at(FM1B_RES_CUT - 4, 8) == 0);
#endif
}

static void torn_cases(void)
{
    int begun = 0, rc;

    /* fail after some bytes of run B have been written: run A's payload is whole, no record is down yet */
#if FM1B_RES2_LEN
    int erased = 1;
    region_reset();
    fault_after = (long)FM1B_RES_CUT + 1000;
    rc = res_rx(FM1B_RES_LEN, FM1B_RES_CRC, &begun);
    check("torn B write: res_rx fails (RS_E_PROG)", rc == RS_E_PROG && begun == 1);
    check("torn B write: bytes went down before the failure (run A whole, run B partly)",
          written_bytes > (long)FM1B_RES_CUT && written_bytes <= (long)FM1B_RES_CUT + 1000 &&
          written_bytes < (long)FM1B_RES_LEN);
    for (uint32_t i = 0; i < RES_HEAD; i++)
        if (nor[APP_RES_BASE + i] != 0xFFu)
            erased = 0;
    res_check();
    check("torn B write: run A's record was never written", erased);
    check("torn B write: no readable bank", plat_res(NULL) == 0);
#endif

    /* torn during run A's payload */
    region_reset();
    fault_after = 500;
    rc = res_rx(FM1B_RES_LEN, FM1B_RES_CRC, &begun);
    check("torn A write: res_rx fails (RS_E_PROG)", rc == RS_E_PROG && begun == 1);
    check("torn A write: bytes went down before the failure", written_bytes > 0 && written_bytes <= 500);
    res_check();
    check("torn A write: no readable bank", plat_res(NULL) == 0);
}

static void rejected_tail_case(void)
{
#if FM1B_RES2_LEN
    int begun = 0, rc, untouched = 1;
    const uint32_t p0 = 0xF06u - RES_HEAD;          /* run B's first sector tail in run B's payload */
    const uint32_t lo = FM1B_RES_CUT + p0;
    const uint32_t off = lo & ~511u;                /* the 512-byte pull that carries the tail pair */
    const uint32_t b0 = off > FM1B_RES_CUT ? off : FM1B_RES_CUT;
    const uint32_t b1 = off + 512u < FM1B_RES_LEN ? off + 512u : FM1B_RES_LEN;

    check("rejected tail: the pair lies wholly in this 512-byte pull and in run B",
          p0 + 1u < FM1B_RES2_LEN && (lo & 511u) != 511u && b0 >= FM1B_RES_CUT);
    region_reset();
    fail_tail_at = (int)lo;
    rc = res_rx(FM1B_RES_LEN, FM1B_RES_CRC, &begun);
    check("rejected tail: res_rx refuses the chunk before programming it", rc == RS_E_CRC && begun == 1);
    check("rejected tail: the NOR stub saw no page or range violation", nor_violations == 0);
    for (uint32_t o = b0; o < b1; o++) {
        const uint32_t at = FM1B_RES2_BASE + RES_HEAD + (o - FM1B_RES_CUT);
        if (touched[at] || nor[at] != 0xFFu)
            untouched = 0;
    }
    check("rejected tail: nothing of the refused chunk was programmed", untouched);
    res_check();
    check("rejected tail: no readable bank", plat_res(NULL) == 0);
#else
    (void)0;
#endif
}

int main(void)
{
    if (load_payloads()) {
        fprintf(stderr, "the fixture payloads are not the %u-byte payload fm1_res.h names\n",
                (unsigned)FM1B_RES_LEN);
        return 2;
    }

    validation_cases();
    write_cases();
    torn_cases();
    rejected_tail_case();

    printf("%s (%s)\n", bad ? "FAIL" : "ok",
#if FM1B_RES2_LEN
           "two runs"
#else
           "one run"
#endif
    );
    return bad != 0;
}
