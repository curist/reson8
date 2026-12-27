/* SPDX-License-Identifier: MPL-2.0 */
/* An install cut off at any flash operation is finished by running the update loader (bsp/loader/ldr_core.c) again with
 * the same package. The real loader and the real staging (bsp/chip/ota.c) on a model of the flash, with the package as
 * built and the loader's own flags (the build's loader/defines.txt), so the map is the product's, whatever it is.
 *
 * The device: OLD, a package with a smaller application (its area ends below FL_APP_END), installed; saved objects in
 * the store pool above it; another build's two resource regions; saved objects in the calibration, the user kits and
 * the Bluetooth settings; then the update's first step as the application runs it (ota_session), which leaves the
 * staged loader and the update record. The classic and the fast install are each run once uncut, then for every erase
 * and every page program k: again from the start, the power gone at k, power on, the loader again (while the update
 * record is there, as the SPL decides it), and the flash compared with the uncut install's. The power goes just before
 * k (the state after k - 1) and in the middle of it, in the ways listed at tear_t.
 *
 * At every cut, and after every resume: only the areas an install may write have changed; and the update record is
 * whole with its staged loader whole, or the install was already complete. A sample of cuts is cut a second time while
 * it resumes.
 *
 *   cc $(cat build/app/loader/defines.txt) -o ldr_cut_test base/tests/ldr_cut_test.c
 *   ldr_cut_test OLD.fwsc NEW.fwsc [STEP]      every operation, cut in every way (some five minutes); with STEP the
 *                                              slot switch's erases, the first and last sectors of the application
 *                                              and of each region and the finish so, and of the rest every STEP-th,
 *                                              cut before it and in one other way in turn
 *
 * bsp/tests/ldr_bounds_test.c cuts installs too: a synthetic package, a sample of the operations and one way to tear
 * them, to hold every write to its bounds. This one is about the end state, on the product's own map and package. */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../bsp/chip/fm1_flash_policy.h"      /* FL_IN, FL_DATA_LO */
#include "../bsp/loader/ldr_range.h"           /* the loader's driver guard */

#ifndef LDR_CLEAR_END
#error "ldr_cut_test: build it with the loader's flags (build/app/loader/defines.txt): app_end and app_clear_end"
#endif
#define FELUCCA_ID "ota-FM-1_900"
#define FELUCCA_OTA_DRYRUN 0
#define LDR_FAST_CHUNK 4096u                   /* (as loader.c) */
#define OTA_FRAME_MAX 4200u

#define NOR_SIZE 0x100000u
#define SEC 0x1000u
#define REC_SEC 0xE4000u                       /* the staging's last sector, with the update record at +0xF00 */

static uint8_t nor[NOR_SIZE], start[NOR_SIZE], want[NOR_SIZE], want_clean[NOR_SIZE];
static uint8_t *logical;                       /* the package as the host serves it */
static size_t logical_len;
static uint32_t fl_off, fl_len, tbl_len;
static uint8_t tbl[256 * 6];                   /* the host's table for the fast install */

/* ---- the host ---- */
static uint8_t rx[4900];
static uint32_t rx_len, rx_full, now_ms;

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

static int ota_wire_send(const uint8_t *p, uint32_t n)
{
    static uint8_t m[4200];
    uint8_t u[64];
    uint32_t addr, len, i, s = 0, acc = 0, nb = 0, o = 0;
    for (i = 1; i + 1 < n; i++) {
        acc |= (uint32_t)p[i] << nb;
        nb += 7;
        if (nb >= 8) { u[o++] = (uint8_t)acc; acc >>= 8; nb -= 8; }
    }
    if (u[2] != 0x30) return 0;                /* the identity, the progress: nothing to answer */
    addr = u[7] | u[8] << 8 | u[9] << 16 | (uint32_t)u[10] << 24;
    len = u[11] | u[12] << 8 | u[13] << 16;
    if (len > 4096u) { printf("a read of %u bytes\n", len); exit(1); }
    memcpy(m, "\x00\x59\x30", 3);
    m[3] = (uint8_t)(len + 8); m[4] = (uint8_t)((len + 8) >> 8); m[5] = 0; m[6] = 0;
    memcpy(m + 7, &addr, 4);
    m[11] = (uint8_t)len; m[12] = (uint8_t)(len >> 8); m[13] = 0;
    if (addr >= 0xE0000000u) {
        memset(m + 14, 0, len);
        memcpy(m + 14, "success", 8);
    } else if (addr >= 0xD0000000u) {
        if (addr != 0xD0000000u + fl_off || len != tbl_len) { printf("a table read at %#x +%#x\n", addr, len); exit(1); }
        memcpy(m + 14, tbl, len);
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

/* ---- the flash ---- */
/* what the power leaves of the operation it goes in: a torn erase leaves cells anywhere between their old value, the
 * all-zero state an erase starts by programming, and erased; a torn program has cleared some of the bits it would */
typedef enum { T_CLEAN, T_HEAD, T_TAIL, T_BITS, T_ZERO, T_N } tear_t;
static const char *const TEAR[T_N] = {"before it", "its first half done", "its second half done", "some bits done",
                                      "its sector all 0 (an erase)"};
typedef struct { uint32_t off, erase; } op_t;
enum { UNCUT, RESUME, OTHER, LISTS };
static op_t ops[LISTS][8192];                  /* the operations of the uncut install, of a resume, of any other run */
static uint32_t op_n, op_list, cut_at, w_lo, w_hi, started;
static tear_t cut_how;
static jmp_buf cut_jmp;
static int bad;

static uint32_t rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static void flash_tear(uint32_t off, const uint8_t *p, uint32_t n)      /* p 0: an erase */
{
    uint32_t i;
    rng = off * 2654435761u + op_n + 1u;
    if (!rng) rng = 1;
    for (i = 0; i < n; i++) {
        uint8_t done = p ? nor[off + i] & p[i] : 0xFFu, m = 0;
        if (cut_how == T_HEAD) m = i < n / 2u ? 0xFF : 0;
        if (cut_how == T_TAIL) m = i >= n / 2u ? 0xFF : 0;
        if (cut_how == T_BITS) m = (uint8_t)(rnd() >> 11);
        if (cut_how == T_ZERO) { nor[off + i] = 0; continue; }
        nor[off + i] = (uint8_t)((nor[off + i] & ~m) | (done & m));
    }
}
static int flash_op(uint32_t off, const uint8_t *p, uint32_t n)
{
    uint32_t i;
    if (!LDR_RANGE_OK(off, n, w_lo, w_hi) || (p ? (off & 0xFFu) + n > 256u : off & 0xFFFu))
        return -1;                             /* (the driver refuses it) */
    if (op_n == cut_at) {
        flash_tear(off, p, n);
        longjmp(cut_jmp, 1);
    }
    if (op_n >= sizeof ops[0] / sizeof ops[0][0]) { printf("more than %u operations\n", op_n); exit(1); }
    ops[op_list][op_n].off = off;
    ops[op_list][op_n++].erase = !p;
    for (i = 0; i < n; i++)
        nor[off + i] = p ? nor[off + i] & p[i] : 0xFFu;                 /* NOR: a program only clears bits */
    return 0;
}
static int flash_read(uint32_t off, void *p, uint32_t n)
{
    if (off >= NOR_SIZE || n > NOR_SIZE - off) return -1;
    memcpy(p, nor + off, n);
    return 0;
}
/* the running application's side (the staging, and its clean-up at a start): never cut here */
static int ota_erase(uint32_t off)
{
    if (!FL_IN(off, SEC, 0xE0000u, 0xE5000u)) { printf("the staging erases %#x\n", off); exit(1); }
    memset(nor + off, 0xFF, SEC);
    return 0;
}
static int ota_prog(uint32_t off, const void *p, uint32_t n)
{
    uint32_t i;
    if (!FL_IN(off, n, 0xE0000u, 0xE5000u)) { printf("the staging programs %#x\n", off); exit(1); }
    for (i = 0; i < n; i++) nor[off + i] &= ((const uint8_t *)p)[i];
    return 0;
}
static int ota_fread(uint32_t off, void *p, uint32_t n) { return flash_read(off, p, n); }
static void ota_show(uint32_t step, int32_t code) { (void)step; (void)code; }
static void ota_commit(const uint8_t *parm) { (void)parm; }
#define OTA_CRC16_FAST crc16_fast              /* (from tables: thousands of whole packages) */
#define LDR_CRC32_FAST crc32_fast
#include "../bsp/chip/ota.c"

static int ldr_fread(uint32_t off, void *p, uint32_t n) { return flash_read(off, p, n); }
static int ldr_erase(uint32_t off) { return flash_op(off, 0, SEC); }
static int ldr_prog(uint32_t off, const void *p, uint32_t n) { return flash_op(off, p, n); }
static int ldr_erase_begin(uint32_t off) { return flash_op(off, 0, SEC); }
static int ldr_erase_end(void) { return 0; }
static void ldr_record_clear(void) {}
static void ldr_progress(uint32_t done, uint32_t total) { (void)done; (void)total; }
static void ldr_res_window(uint32_t lo, uint32_t hi) { w_lo = lo; w_hi = hi; }
#include "../bsp/loader/ldr_core.c"
#include "../bsp/tests/crc_fast.h"

/* ---- packages ---- */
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
/* the first entry of that type: its offset (0: none), length and flash address */
static uint32_t entry(const uint8_t *lg, uint32_t type, uint32_t *len, uint32_t *at)
{
    uint8_t h[0x400];
    uint32_t i;
    memcpy(h, lg, sizeof h);
    ota_jl_enc(h, 0x40);
    for (i = 0; i < ota_rd16(h + 8); i++) {
        uint8_t *e = h + 0x40 + i * 0x50u;
        ota_jl_enc(e, 0x50);
        if (ota_rd16(e) == type) {
            *len = ota_rd32(e + 12);
            *at = ota_rd32(e + LDR_RES_AT);
            return ota_rd32(e + 8);
        }
    }
    *len = *at = 0;
    return 0;
}

/* ---- the device ---- */
static uint32_t old_end, a_off, a_len, a_at, b_off, b_len, b_at, stage_end;   /* a, b: the two regions */

static void save_at(uint32_t at, uint32_t obj)           /* a saved object (device/storage.c: header, payload at +256) */
{
    uint32_t i;
    memset(nor + at, 0xFF, SEC);
    memset(nor + at, 0, 32);
    for (i = 256; i < 3000u; i++) nor[at + i] = (uint8_t)rnd();
    ota_wr32(nor + at, LDR_ST_MAGIC);
    ota_wr16(nor + at + 4, obj);
    ota_wr32(nor + at + 8, 7);
    ota_wr32(nor + at + 12, 3000u - 256u);
    ota_wr32(nor + at + 16, ldr_crc32(nor + at + 256, 3000u - 256u));
    ota_wr32(nor + at + 28, ldr_crc32(nor + at, 28));
}
static int saves(uint32_t lo, uint32_t hi)
{
    int n = 0;
    for (; lo < hi; lo += SEC) n += ldr_record(nor + lo, LDR_ST_MAGIC);
    return n;
}
static void device(const uint8_t *old, uint32_t old_off)
{
    uint32_t s, i;
    rng = 77;
    memset(nor, 0xFF, sizeof nor);
    for (i = 0xE5000u; i < NOR_SIZE; i++) nor[i] = (uint8_t)rnd();      /* the radio's band and all else up there */
    memcpy(nor, old + old_off, old_end);
    for (s = old_end; s < LDR_CLEAR_END; s += SEC)       /* the old pool: every fifth sector free */
        if ((s >> 12) % 5u) save_at(s, s >> 12);
    for (s = 0xDC000u; s < 0xE0000u; s += SEC) save_at(s, s >> 12);
    save_at(0xFC000u, 0xFC);
    /* the regions: another build's, run A's commit record valid over it, one sector of each as in the new package */
    memcpy(nor + a_at, logical + a_off, a_len);
    memcpy(nor + b_at, logical + b_off, b_len);
    for (i = 0; i < a_len; i++) if (i >= 32u && i >> 12 != 3u) nor[a_at + i] ^= 0x35;
    for (i = 0; i < b_len; i++) if (i >> 12 != 3u) nor[b_at + i] ^= 0x35;
    ota_wr32(nor + a_at + 8, ldr_crc32(nor + a_at + 32, ota_rd32(nor + a_at + 4)));
    ota_wr32(nor + a_at + 28, ldr_crc32(nor + a_at, 28));
}

/* ---- power ---- */
#define NO_CUT 0xFFFFFFFFu
static int rec_there(void) { return ldr_is_record(nor + OTA_RES); }
/* the loader from a power-on, cut at its operation at: 1 cut, else 0 and *rc the session's code. Its RAM is not what
 * the last run left: that power is gone */
static int loader(int fast, uint32_t list, uint32_t at, tear_t how, int *rc)
{
    memset(ldr_hdr, 0xA5, sizeof ldr_hdr);
    memset(ldr_sec, 0xA5, sizeof ldr_sec);
    memset(ldr_cur, 0xA5, sizeof ldr_cur);
    memset(ota_dec, 0xA5, sizeof ota_dec);
    rx_full = op_n = w_lo = w_hi = ota_deadline = 0;
    op_list = list;
    cut_at = at;
    cut_how = how;
    ldr_fast_on = (uint8_t)fast;
    started++;
    if (setjmp(cut_jmp))
        return 1;
    *rc = ldr_session();
    return 0;
}

static void fail(const char *what, const char *where, uint32_t at)
{
    if (++bad <= 20) printf("  FAIL %s: %s (%#x)\n", where, what, at);
}
static uint32_t differs(const uint8_t *a, uint32_t lo, uint32_t hi)     /* the first byte of nor unlike a, 0: none */
{
    if (!memcmp(nor + lo, a + lo, hi - lo)) return 0;
    while (nor[lo] == a[lo]) lo++;
    return lo;
}

/* after a cut or a finished install: what no install may write is as it was, and the record brings a whole loader back
 * or there is nothing left to do */
static void check_state(const char *where)
{
    uint32_t at;
    if ((at = differs(start, 0, 0x4000u))) fail("the bootloader's head changed", where, at);
    if ((at = differs(start, a_at + a_len, 0xE0000u))) fail("the calibration or the user kits changed", where, at);
    if ((at = differs(start, 0xE5000u, 0xEA000u))) fail("the radio's band or the free sectors changed", where, at);
    if ((at = differs(start, b_at + b_len, NOR_SIZE))) fail("Bluetooth's settings or above changed", where, at);
    if ((at = differs(start, 0xE0000u, stage_end))) fail("the staged loader changed", where, at);
    if (!rec_there() && ((at = differs(want, 0, REC_SEC)) || (at = differs(want, REC_SEC + SEC, NOR_SIZE))))
        fail("the update record is gone and the install is not complete", where, at);
}

/* power on after a cut: the SPL runs the loader while the record is there, else the application, which clears the
 * staging at its start (ota_boot_cleanup). The flash must come out as the uncut install's, byte for byte. The one
 * difference allowed is in the record's own sector, 0xE4000, before that clean-up: a cut in its erase can take the
 * record and leave the rest of the sector, and nothing but the application's start then has it to clear */
static void power_on(int fast, const char *where)
{
    int rc = 0;
    uint32_t at;
    if (rec_there()) {
        loader(fast, OTHER, NO_CUT, T_CLEAN, &rc);
        if (rc) fail("the resumed install failed", where, (uint32_t)rc);
        if (rec_there()) fail("the update record is still there after the resume", where, OTA_RES);
        if ((at = differs(want, 0, NOR_SIZE))) fail("the flash is not the uncut install's", where, at);
        check_state(where);
    }
    ota_boot_cleanup();
    if ((at = differs(want_clean, 0, NOR_SIZE))) fail("the flash is not the uncut install's, started once", where, at);
}

/* the operations never sampled away: the slot switch's erases, the first and last sectors of the application and of
 * each region, and whatever comes after the last region */
static int always(const op_t *o)
{
    const uint32_t s = o->off & ~0xFFFu;
    return (s >= FL_APP_END && s < LDR_CLEAR_END) || s == 0x4000u || s == FL_APP_END - SEC || s == a_at ||
           s == a_at + a_len - SEC || s == b_at || s == b_at + b_len - SEC || s == REC_SEC;
}

static void name_cut(char *b, size_t n, const char *m, const op_t *o, uint32_t k, tear_t how)
{
    snprintf(b, n, "%s, cut at operation %u, %s %#x, %s", m, k, o->erase ? "erase" : "program", o->off, TEAR[how]);
}

static void sweep(int fast, uint32_t step)
{
    const char *m = fast ? "fast" : "classic";
    static uint8_t mid[NOR_SIZE];
    uint32_t n, k, how, cuts = 0, points = 0, resumed = 0, doubles = 0, i, n_app = 0, n_clear = 0, n_reg = 0, n_rec = 0;
    char where[192], w2[320];
    int rc = -1;
    memcpy(nor, start, sizeof nor);
    loader(fast, UNCUT, NO_CUT, T_CLEAN, &rc);
    n = op_n;
    memcpy(want, nor, sizeof want);
    snprintf(where, sizeof where, "%s, uncut", m);
    if (rc) fail("the install failed", where, (uint32_t)rc);
    /* the uncut install is the package's in every area, so the comparisons below are with the right thing */
    if (memcmp(nor + 0x4000, logical + fl_off + 0x4000, FL_APP_END - 0x4000u)) fail("the application", where, 0x4000);
    if (memcmp(nor + a_at, logical + a_off, a_len)) fail("run A", where, a_at);
    if (memcmp(nor + b_at, logical + b_off, b_len)) fail("run B", where, b_at);
    if (saves(FL_APP_END, LDR_CLEAR_END)) fail("a saved object is left in the pool", where, FL_APP_END);
    for (i = FL_APP_END; i < LDR_CLEAR_END; i++) if (nor[i] != 0xFF) { fail("the pool is not erased", where, i); break; }
    if (rec_there()) fail("the update record is still there", where, OTA_RES);
    check_state(where);
    ota_boot_cleanup();
    memcpy(want_clean, nor, sizeof want_clean);
    for (k = 0; k < n; k++) {
        const uint32_t o = ops[UNCUT][k].off;
        *(o < FL_APP_END ? &n_app : o < LDR_CLEAR_END ? &n_clear : o >= REC_SEC && o < REC_SEC + SEC ? &n_rec : &n_reg) += 1;
    }
    if (!n_app || n_clear != (LDR_CLEAR_END - FL_APP_END) / SEC || !n_reg || !n_rec)
        fail("an install that skips a stage: this sweep would not cover it", where, n);

    for (k = 0; k < n; k++) {
        const op_t o = ops[UNCUT][k];
        const int all = step == 1u || always(&o);
        if (!all && k % step) continue;
        points++;
        for (how = T_CLEAN; how < T_N; how++) {
            if (how == T_ZERO && !o.erase) continue;
            if (!all && how != T_CLEAN && how != 1u + k / step % (o.erase ? T_N - 1u : T_ZERO - 1u)) continue;
            name_cut(where, sizeof where, m, &o, k, (tear_t)how);
            memcpy(nor, start, sizeof nor);
            if (!loader(fast, OTHER, k, (tear_t)how, &rc)) { fail("the install was not cut", where, k); continue; }
            cuts++;
            check_state(where);
            resumed += (uint32_t)rec_there();
            power_on(fast, where);
        }
    }

    /* cut again in the resume: 16 first cuts, 16 second ones in each */
    for (i = 0; i < 16u; i++) {
        uint32_t j, r;
        k = i * (n - 1u) / 15u;
        how = i % T_ZERO;
        name_cut(where, sizeof where, m, &ops[UNCUT][k], k, (tear_t)how);
        memcpy(nor, start, sizeof nor);
        loader(fast, OTHER, k, (tear_t)how, &rc);
        if (!rec_there()) continue;
        memcpy(mid, nor, sizeof mid);
        loader(fast, RESUME, NO_CUT, T_CLEAN, &rc);
        r = op_n;
        for (j = 0; j < 16u; j++) {
            const uint32_t k2 = r > 1u ? j * (r - 1u) / 15u : 0;
            const op_t o2 = ops[RESUME][k2];
            const tear_t h2 = (tear_t)((i + j) % (o2.erase ? T_N : T_ZERO));
            memcpy(nor, mid, sizeof nor);
            if (!loader(fast, OTHER, k2, h2, &rc)) { fail("the resume was not cut", where, k2); continue; }
            snprintf(w2, sizeof w2, "%s; its resume cut at %u, %s %#x, %s", where, k2, o2.erase ? "erase" : "program",
                     o2.off, TEAR[h2]);
            doubles++;
            check_state(w2);
            power_on(fast, w2);
        }
    }
    printf("  %-8s %u operations (%u pool erases, %u in the application, %u in the regions, %u on the record)\n", m, n,
           n_clear, n_app, n_reg, n_rec);
    printf("  %-8s cut at %u of them, %u cuts: %u resumed, %u already complete; %u cut twice\n", m, points, cuts, resumed,
           cuts - resumed, doubles);
}

int main(int argc, char **argv)
{
    uint8_t *old;
    size_t old_len;
    uint32_t old_off, len, at, k, step;
    if (argc < 3) { printf("usage: ldr_cut_test OLD.fwsc NEW.fwsc [STEP]\n"); return 2; }
    step = argc > 3 ? (uint32_t)strtoul(argv[3], 0, 0) : 1u;
    if (!step) step = 1;
    if (crc_fast_check()) { printf("LOADER CUT TEST FAILED: the checksums from tables are not the firmware's\n"); return 1; }
    old = load_logical(argv[1], &old_len);
    logical = load_logical(argv[2], &logical_len);
    old_off = entry(old, 0, &old_end, &at);
    fl_off = entry(logical, 0, &fl_len, &at);
    a_off = entry(logical, LDR_RES_TYPE, &a_len, &a_at);
    b_off = entry(logical, LDR_XRES_TYPE, &b_len, &b_at);
    printf("  application to %#x over one to %#x, pool cleared to %#x, regions %#x +%#x, %#x +%#x\n",
           (unsigned)FL_APP_END, old_end, (unsigned)LDR_CLEAR_END, a_at, a_len, b_at, b_len);
    if (!old_off || !fl_off || fl_len != FL_APP_END || (fl_len & 0xFFFu) || old_end >= FL_APP_END || !a_off || !b_off) {
        printf("LOADER CUT TEST FAILED: not this loader's package over a smaller application's, with both regions\n");
        return 1;
    }
    tbl_len = (fl_len >> 12) * 6u;
    for (k = 0; k < fl_len >> 12; k++) {
        ota_wr16(tbl + k * 6u, ota_crc16(logical + fl_off + k * SEC, SEC, 0));
        ota_wr32(tbl + k * 6u + 2, ldr_crc32(logical + fl_off + k * SEC, SEC));
    }
    device(old, old_off);
    memcpy(start, nor, sizeof start);
    if (ota_session() || !rec_there()) { printf("LOADER CUT TEST FAILED: the staging\n"); return 1; }
    if (differs(start, 0, 0xE0000u) || differs(start, 0xE5000u, NOR_SIZE)) fail("the staging wrote elsewhere", "stage", 0);
    memcpy(start, nor, sizeof start);
    (void)entry(logical, 100, &len, &at);
    stage_end = OTA_AREA + len;
    /* the finish erases the record's sector: a cut in that erase can leave the record, so no loader may reach into it */
    if (stage_end > REC_SEC) fail("the staged loader reaches into the update record's sector", "stage", stage_end);
    if (saves(old_end, LDR_CLEAR_END) < 10) fail("no saved objects in the old pool", "device", old_end);
    sweep(0, step);
    sweep(1, step);
    printf("%s (%u loader runs)\n", bad ? "LOADER CUT TEST FAILED" : "loader cut test passed", started);
    return bad != 0;
}
