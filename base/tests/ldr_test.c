/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Host test of the Felucca update loader (bsp/loader/ldr_core.c): a fake
 * host serves a package over the SysEx protocol, the "device" flash starts as
 * another package's flash.bin (as if that firmware were installed).
 *   ldr_test OLD.fwsc NEW.fwsc         (the loader built with this build's FL_APP_END/LDR_CLEAR_END;
 *                                       the old package's own flash.bin length is read from its entry) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef FL_APP_END
#define FL_APP_END 0x93000u                    /* the app area's end (tools/build.py app_end: a bigger slot) */
#endif
/* the data area's start (felucca-bsp LDR_DATA_LO, plat.h PLAT_DATA_LO): above the app area, and never below the
 * stock data area's first sector */
#define TEST_DATA_LO (FL_APP_END > 0x97000u ? FL_APP_END : 0x97000u)
#define SEED_BYTE 0xA5u                        /* the old data area's bytes on the device, outside the old package */
#define FELUCCA_ID "ota-FM-1_900"
#define FELUCCA_OTA_DRYRUN 0

static uint8_t nor[0x100000], *logical;
static size_t logical_len;
static uint8_t rx[1024];
static uint32_t rx_len, rx_full, now_ms, requests, erases, bad_range, record_cleared, f0_asked, w_lo, w_hi;
static uint32_t pool_erases, prog_b;

static uint32_t pack7(const uint8_t *in, uint32_t n, uint8_t *out)
{
    uint32_t acc = 0, nb = 0, o = 0;
    while (n--) {
        acc |= (uint32_t)*in++ << nb;
        nb += 8;
        while (nb >= 7) { out[o++] = acc & 0x7F; acc >>= 7; nb -= 7; }
    }
    if (nb) out[o++] = acc & 0x7F;
    return o;
}
static uint32_t unpack7h(const uint8_t *in, uint32_t n, uint8_t *out)
{
    uint32_t acc = 0, nb = 0, o = 0;
    while (n--) {
        acc |= (uint32_t)*in++ << nb;
        nb += 7;
        if (nb >= 8) { out[o++] = (uint8_t)acc; acc >>= 8; nb -= 8; }
    }
    return o;
}

static int ota_wire_send(const uint8_t *p, uint32_t n)
{
    uint8_t u[64], m[600];
    uint32_t addr, len, i, s = 0;
    unpack7h(p + 1, n - 2, u);
    if (u[2] == 0x11) return 0;
    addr = u[7] | u[8] << 8 | u[9] << 16 | (uint32_t)u[10] << 24;
    len = u[11] | u[12] << 8 | u[13] << 16;
    requests++;
    memcpy(m, "\x00\x59\x30", 3);
    m[3] = (uint8_t)(len + 8); m[4] = (uint8_t)((len + 8) >> 8); m[5] = 0; m[6] = 0;
    memcpy(m + 7, &addr, 4);
    m[11] = (uint8_t)len; m[12] = (uint8_t)(len >> 8); m[13] = 0;
    if (addr >= 0xE0000000u) {
        f0_asked += addr == 0xF0000000u;
        memset(m + 14, 0, len);
        memcpy(m + 14, "success", 8);
    } else {
        if (addr + len > logical_len) { printf("read past the package %#x\n", addr); exit(1); }
        memcpy(m + 14, logical + addr, len);
    }
    for (i = 6; i < 14 + len; i++) s += m[i];
    m[14 + len] = (uint8_t)~s;
    rx_len = pack7(m, 15 + len, rx);
    rx_full = 1;
    return 0;
}
static int ota_frame_get(const uint8_t **p, uint32_t *n) { if (!rx_full) return 0; *p = rx; *n = rx_len; return 1; }
static void ota_frame_done(void) { rx_full = 0; }
static uint32_t ota_now_ms(void) { return now_ms; }
static void ota_idle(void) { now_ms++; }
static int ota_erase(uint32_t off) { (void)off; return -1; }
static int ota_prog(uint32_t off, const void *p, uint32_t n) { (void)off; (void)p; (void)n; return -1; }
static int ota_fread(uint32_t off, void *p, uint32_t n) { memcpy(p, nor + off, n); return 0; }
static void ota_show(uint32_t step, int32_t code) { (void)step; (void)code; }
static void ota_commit(const uint8_t *parm) { (void)parm; }
#include "../bsp/chip/ota.c"

static int all(uint32_t lo, uint32_t hi, uint8_t v)
{
    uint32_t i;
    for (i = lo; i < hi; i++)
        if (nor[i] != v)
            return 0;
    return 1;
}
static int ldr_fread(uint32_t off, void *p, uint32_t n) { memcpy(p, nor + off, n); return 0; }
static int ldr_erase(uint32_t off)
{
    /* the data area starts where the app area ends (at least 0x97000); only a window the loader opened may erase
     * there: the slot switch's clear [FL_APP_END, LDR_CLEAR_END), run A and run B */
    if (off < 0x4000u || off >= 0xFC000u || (off & 0xFFFu) || (off >= TEST_DATA_LO && off < 0xE0000u &&
                                                               !(w_hi && off >= w_lo && off < w_hi))) bad_range++;
    if (off < 0x4000u) { printf("ERASE IN THE HEAD %#x\n", off); exit(1); }
    erases++;
#ifdef LDR_CLEAR_END
    if (off >= FL_APP_END && off < LDR_CLEAR_END)
        pool_erases++;
#endif
    memset(nor + off, 0xFF, 0x1000);
    return 0;
}
static int ldr_prog(uint32_t off, const void *p, uint32_t n)
{
    const uint8_t *s = p;
    uint32_t i;
    if (off < 0x4000u || ((off & 0xFFu) + n) > 256u ||
        (off + n > FL_APP_END && !(w_hi && off >= w_lo && off + n <= w_hi))) bad_range++;   /* (the app; the resources) */
    if (off >= 0xEA000u && off < 0xFC000u)
        prog_b += n;
    for (i = 0; i < n; i++) nor[off + i] &= s[i];
    return 0;
}
static void ldr_record_clear(void) { record_cleared++; }
static void ldr_progress(uint32_t done, uint32_t total) { (void)done; (void)total; }
static void ldr_res_window(uint32_t lo, uint32_t hi) { w_lo = lo; w_hi = hi; }
#include "../bsp/loader/ldr_core.c"

static uint8_t *load_logical(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *raw = malloc(0x200000), *lg;
    size_t n, i;
    if (!f) { perror(path); exit(2); }
    n = fread(raw, 1, 0x200000, f);
    fclose(f);
    lg = malloc(n);
    for (i = 0; i < 20; i++) memcpy(lg + i * 47, raw + i * 48, 47);
    memcpy(lg + 20 * 47, raw + 20 * 48, n - 20 * 48);
    *len = n - 20;
    free(raw);
    return lg;
}

/* flash.bin's offset and its own length in the logical image (each package's own slot, not this build's) */
static uint32_t flash_off(const uint8_t *lg, uint32_t *flen)
{
    uint8_t h[0x400];
    uint32_t i, n;
    memcpy(h, lg, sizeof h);
    ota_jl_enc(h, 0x40);
    n = ota_rd16(h + 8);
    for (i = 0; i < n; i++) {
        uint8_t *e = h + 0x40 + i * 0x50u;
        ota_jl_enc(e, 0x50);
        if (ota_rd16(e) == 0) {
            *flen = ota_rd32(e + 12);
            return ota_rd32(e + 8);
        }
    }
    *flen = 0;
    return 0;
}

/* the package's res.bin entry (fm1pkg_make.py --res): its offset, length and flash address; 0 when it has none */
static uint32_t res_entry(const uint8_t *lg, uint32_t *size, uint32_t *base)
{
    uint8_t h[0x400];
    uint32_t off;
    memcpy(h, lg, sizeof h);
    ota_jl_enc(h, 0x40);
    for (off = 0; off < ota_rd16(h + 8); off++)
        ota_jl_enc(h + 0x40 + off * 0x50u, 0x50);
    ldr_res_entry(h, &off, size, base);
    return off;
}

/* a type-102 extra region's offset, size and encrypted entry position (0x40 + i*0x50), at want_base (or any) */
static int xres_entry(const uint8_t *lg, uint32_t want_base, uint32_t *off, uint32_t *size, uint32_t *entry_at)
{
    uint8_t h[0x400];
    uint32_t i, n;
    memcpy(h, lg, sizeof h);
    ota_jl_enc(h, 0x40);
    n = ota_rd16(h + 8);
    for (i = 0; i < n; i++) {
        uint8_t *e = h + 0x40 + i * 0x50u;
        ota_jl_enc(e, 0x50);
        if (ota_rd16(e) == 102u && (want_base == 0xFFFFFFFFu || ota_rd32(e + 0x14) == want_base)) {
            *off = ota_rd32(e + 8);
            *size = ota_rd32(e + 12);
            if (entry_at) *entry_at = 0x40u + i * 0x50u;
            return 1;
        }
    }
    return 0;
}

static int check(const char *what, int ok) { printf("%-56s %s\n", what, ok ? "ok" : "FAIL"); return ok ? 0 : 1; }

/* the device before an install: OLD's own flash.bin (its entry's length, not this build's slot), the old data area
 * above it seeded separately (the old pool and region's sectors), and the update record staged at 0xE4F00 */
static void seed_device(const uint8_t *old, uint32_t ofo, uint32_t old_flen)
{
    uint8_t r[112] = {0};
    memset(nor, 0xFF, sizeof nor);
    memset(nor + old_flen, SEED_BYTE, 0xFC000u - old_flen);
    memcpy(nor, old + ofo, old_flen);
    r[2] = 0x0D; r[3] = 0x5A; r[4] = 0x01; r[5] = 0x5A; r[6] = 0x41; r[7] = 0x54;
    ota_wr16(r, ota_crc16(r + 2, 78, 0));
    memcpy(nor + 0xE4F00, r, sizeof r);
}

/* a USR extra region's sector tail pair 0x00/0x00 (a bit-subset of "A"/"T", not literal "AT") in sector k: the
 * loader refuses the fetched sector before programming it, leaving the run's first sector blank (uncommitted), though
 * the whole-span CRC16 is made to match so the tail check is what stops it (spec §4). k = 0 is the commit sector; a
 * later k exercises the per-fetched-sector guard in ldr_xres's write loop. */
static int tail_case(const uint8_t *old, uint32_t ofo, uint32_t old_flen, uint32_t k, const char *what)
{
    uint8_t *bad, *save, e[0x50];
    uint32_t xo, xs, xat;
    int rc, ok;
    if (!xres_entry(logical, 0xEA000u, &xo, &xs, &xat) || xs < (k + 1u) * 0x1000u || xo + (k + 1u) * 0x1000u > logical_len)
        return 0;                            /* (a package with no run B or no such sector: nothing here to regress) */
    bad = malloc(logical_len);
    memcpy(bad, logical, logical_len);
    bad[xo + k * 0x1000u + 0xF06u] = 0x00u;
    bad[xo + k * 0x1000u + 0xF07u] = 0x00u;
    memcpy(e, bad + xat, 0x50);              /* make the UFW entry's CRC16 match: only the tail rule can stop it */
    ota_jl_enc(e, 0x50);
    ota_wr16(e + 4, ota_crc16(bad + xo, xs, 0));
    ota_jl_enc(e, 0x50);
    memcpy(bad + xat, e, 0x50);
    {                                        /* and the header's CRCs over the entry list and itself */
        uint8_t h[0x40];
        uint32_t n;
        memcpy(h, bad, 0x40);
        ota_jl_enc(h, 0x40);
        n = ota_rd16(h + 8);
        ota_wr16(h + 2, ota_crc16(bad + 0x40, n * 0x50u, 0));
        ota_wr16(h, ota_crc16(h + 2, 0x3Eu, 0));
        ota_jl_enc(h, 0x40);
        memcpy(bad, h, 0x40);
    }
    save = logical;
    logical = bad;
    seed_device(old, ofo, old_flen);
    erases = requests = bad_range = f0_asked = record_cleared = pool_erases = prog_b = 0;
    rc = ldr_session();
    ok = rc == 0 && bad_range == 0 && all(0xEA000u, 0xEB000u, 0xFFu);   /* the first sector stays uncommitted/blank */
    if (k > 0) {
        /* the bad sector is not programmed; the good sector before it came from the package, so the loop reached it */
        ok &= all(0xEA000u + k * 0x1000u, 0xEA000u + (k + 1u) * 0x1000u, SEED_BYTE);
        ok &= !memcmp(nor + 0xEA000u + 0x1000u, bad + xo + 0x1000u, 0x1000u);
    }
    logical = save;
    free(bad);
    return check(what, ok);
}

int main(int argc, char **argv)
{
    size_t olen;
    uint8_t *old, head[0x4000];
    uint32_t ofo, nfo, old_flen, new_flen;
    uint32_t rs = 0, rb = 0, ro = 0, xo = 0, xs = 0, xat = 0, has_b = 0;
    int bad = 0, rc;
    if (argc < 3) { printf("usage: ldr_test OLD.fwsc NEW.fwsc\n"); return 2; }
    old = load_logical(argv[1], &olen);
    logical = load_logical(argv[2], &logical_len);
    ofo = flash_off(old, &old_flen);
    nfo = flash_off(logical, &new_flen);
    ro = res_entry(logical, &rs, &rb);
    has_b = (uint32_t)xres_entry(logical, 0xEA000u, &xo, &xs, &xat);
    /* device: OLD installed (its own flash.bin length), the old data area seeded, a valid update record at 0xE4F00 */
    seed_device(old, ofo, old_flen);
    memcpy(head, nor, sizeof head);
    pool_erases = prog_b = 0;
    rc = ldr_session();
    printf("  rc %d, %u requests, %u sector erases\n", rc, requests, erases);
    bad += check("install completes", rc == 0);
    bad += check("the new package's flash.bin is this loader's slot", new_flen == FL_APP_END);
    bad += check("app area == the new package's flash.bin", !memcmp(nor + 0x4000, logical + nfo + 0x4000, FL_APP_END - 0x4000));
    bad += check("flash head [0, 0x4000) untouched", !memcmp(nor, head, sizeof head));
    bad += check("finish asked (0xF0000000)", f0_asked >= 1);
    bad += check("update record cleared (RAM + flash)", record_cleared && nor[0xE4F06] == 0xFF);
    bad += check("no write outside the allowed windows", bad_range == 0);
    if (ro)
        bad += check("its resource region written after the app", !memcmp(nor + rb, logical + ro, rs));
    if (has_b)
        bad += check("run B written at USR (its packaged bytes)", !memcmp(nor + 0xEA000u, logical + xo, xs));
#ifdef LDR_CLEAR_END
    {
        const uint32_t n_clear = (LDR_CLEAR_END - FL_APP_END) / 0x1000u;
        bad += check("the slot switch erased exactly the pool's sectors",
#ifdef TEST_POOL_N                                  /* (the app's own figure, from its build) */
                     n_clear == TEST_POOL_N &&
#endif
                     pool_erases == n_clear && all(FL_APP_END, LDR_CLEAR_END, 0xFFu));
        bad += check("neighbours preserved (calibration/presets, FL_AUTO/trim, staging head, USR tail)",
                     all(0xDC000u, 0xE0000u, SEED_BYTE) && all(0xE0000u, 0xE4000u, SEED_BYTE) &&
                     all(0xE5000u, 0xEA000u, SEED_BYTE) &&
                     (!has_b || all(0xEA000u + xs, 0xFC000u, SEED_BYTE)));
    }
#endif
    /* same package again: nothing to erase; with a nonempty new pool, no byte of run B and the pool left as it was */
#ifdef LDR_CLEAR_END
    memset(nor + FL_APP_END, 0x5A, LDR_CLEAR_END - FL_APP_END);
#endif
    erases = 0; requests = 0; pool_erases = 0; prog_b = 0;
    rc = ldr_session();
    bad += check("re-run with the same package erases nothing", rc == 0 && erases == 0);
#ifdef LDR_CLEAR_END
    bad += check("same-slot reinstall with a nonempty pool: no run B byte programmed", prog_b == 0);
    bad += check("same-slot reinstall with a nonempty pool: the pool untouched",
                 all(FL_APP_END, LDR_CLEAR_END, 0x5Au));
#endif
    /* a package for another chip key is refused before any erase */
    {
        uint8_t save = logical[nfo + 0x4000 + 5];
        logical[nfo + 0x4000 + 5] ^= 0x5A;           /* app area head no longer decrypts */
        seed_device(old, ofo, old_flen);
        erases = 0;
        rc = ldr_session();
        bad += check("foreign key / damaged app head refused, nothing erased", rc == -6 && erases == 0);
        logical[nfo + 0x4000 + 5] = save;
    }
#ifdef LDR_CLEAR_END
    /* the clear happens only over a valid smaller installed head: an invalid installed head leaves the pool alone */
    seed_device(old, ofo, old_flen);
    nor[0x4000u + 5u] ^= 0x5Au;                      /* installed app_area_head no longer decrypts */
    pool_erases = 0;
    rc = ldr_session();
    bad += check("invalid installed head: install completes, the pool not cleared",
                 rc == 0 && pool_erases == 0 && all(FL_APP_END, LDR_CLEAR_END, SEED_BYTE));
#endif
    bad += tail_case(old, ofo, old_flen, 0, "run B first-sector tail 0x00/0x00 refused, run uncommitted");
    bad += tail_case(old, ofo, old_flen, xs ? xs / 0x1000u - 1u : 1u,
                     "run B later-sector tail 0x00/0x00 refused before write");
    printf("%s\n", bad ? "LOADER TEST FAILED" : "loader test passed");
    return bad != 0;
}
