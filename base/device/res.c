/* SPDX-License-Identifier: MPL-2.0 */
/* The resource region (fm1.toml resources = FILE, FM1B_RES): read-only data an app does not need to start (LOOM-8's
 * 909 samples), kept out of the image in sectors of the data area of the app's choosing (app.h APP_RES_BASE,
 * APP_RES_SECTORS) and read in place (plat_res, plat_res_at). After Melodee's resource region (firmware/src/res.c, by
 * Kerem Kilic, Ellic Studio; used under MPL-2.0 with permission): the build knows its payload's length and CRC-32
 * (build.py writes fm1_res.h from the file), so a firmware finds whether the region holds its own. The package carries
 * it and the update loader writes it after the app (felucca-bsp loader/ldr_core.c ldr_res, as Melodee's), from any
 * host; the host can also write it itself (tools/fm1_resources.py, fm1_install.py, the installer page: RES_REQ below),
 * and an update that keeps the payload keeps the region.
 * Missing, torn or another build's: plat_res 0, and the app does without (its own words for it).
 *
 * The region may be two runs (fm1_res.h FM1B_RES2_LEN): run A at APP_RES_BASE with A's payload (FM1B_RES_CUT bytes,
 * CRC-32 FM1B_RES_CRC_A), run B at FM1B_RES2_BASE with B's payload (FM1B_RES2_LEN bytes, FM1B_RES2_CRC). The logical
 * payload the host sends and plat_res reports the length of is A's bytes then B's (FM1B_RES_LEN, FM1B_RES_CRC); both
 * records must check before either run is readable. With one run CUT == LEN and only A exists.
 *
 * The transfer is the restore's (backup.c): the host's RES_REQ (length, CRC-32), then the device pulls the payload
 * with read requests (ota_read; addresses are the payload's offsets) and reports by reading RS_OK_ADDR or
 * RS_FAIL_ADDR | code. The device checks the request against its build first, so nothing is erased for another
 * build's file; one that holds it already answers at once. Run A's sector is erased and written with the store's calls
 * (st_erase/st_prog; the data area); run B's with plat_data_erase/plat_data_write (USR is outside FL_STORE_OK). Every
 * physical write splits at the cut and at the NOR's 256-byte page; each run is read back and verified before either
 * record goes down (A's first, then B's), and A's record only after its own span verifies. A run B sector whose bytes
 * at 0xF06/0xF07 are a bit-subset of "A"/"T" could read as an update request (a complete or a partially programmed
 * tail), so a fetched chunk carrying such a pair is refused before its bytes are programmed.
 *   APP_RES_BASE        header: magic, length, CRC-32 of the payload, header CRC (written last: the commit record)
 *   APP_RES_BASE + 32   the payload, read in place through the unencrypted window (plat_data)
 *   FM1B_RES2_BASE      run B's record and payload (when there is a second run)
 * A pooled store whose move from the A/B pairs has not finished (storage.c st_pool_boot) may still have projects in
 * the region's sectors: no write until it has. */
#define RES_REQ 0x44u                               /* the host's request (ota.c framing; backup.c's are 0x41..0x43) */
#define RES_HEAD 32u
#define RES_MAGIC 0x31534552u                       /* "RES1" */
#define RES_E_BUILD 20                              /* another build's resources */
#define RES_E_STORE 21                              /* the store's move into its pool not done (the next boot: again) */
#define RES_E_CHECK 22                              /* the payload as written does not check */
typedef struct { uint32_t magic, len, crc, rsv[4], hcrc; } res_hdr_t;
_Static_assert(sizeof(res_hdr_t) == RES_HEAD, "the resource commit record");
_Static_assert(FM1B_RES_LEN && RES_HEAD + FM1B_RES_CUT <= APP_RES_SECTORS * ST_SECTOR,
               "run A fits the region");
#if FM1B_RES2_LEN
_Static_assert(RES_HEAD + FM1B_RES2_LEN <= APP_RES2_SECTORS * ST_SECTOR, "run B fits its region");
_Static_assert(APP_RES2_BASE >= 0xEA000u && APP_RES2_BASE + APP_RES2_SECTORS * ST_SECTOR <= 0xFC000u &&
               !(APP_RES2_BASE & 0xFFFu), "run B: whole sectors of USR [0xEA000, 0xFC000)");
_Static_assert(FM1B_RES2_BASE == APP_RES2_BASE, "run B's package address is the one the app reads");
_Static_assert(FM1B_RES_LEN == FM1B_RES_CUT + FM1B_RES2_LEN, "the logical payload is run A then run B");
#else
_Static_assert(FM1B_RES_LEN == FM1B_RES_CUT && FM1B_RES_CRC == FM1B_RES_CRC_A, "one run is run A");
#endif
_Static_assert(FM1B_RES_BASE == APP_RES_BASE, "the package's region (build.py reads app.h) is the one the app reads");
_Static_assert(APP_RES_BASE >= PLAT_DATA_LO && APP_RES_BASE + APP_RES_SECTORS * ST_SECTOR <= PLAT_DATA_HI &&
               !(APP_RES_BASE & 0xFFFu), "the region: whole sectors of the data area");
#ifdef APP_STORE_POOL
_Static_assert(APP_RES_BASE >= APP_STORE_POOL_BASE + APP_STORE_POOL_N * ST_SECTOR ||
               APP_RES_BASE + APP_RES_SECTORS * ST_SECTOR <= APP_STORE_POOL_BASE, "the region is not the store's pool");
#endif

static uint8_t res_ok;                              /* the region holds this build's payload (res_check) */

/* one run's record at base: its header (magic, length, CRC-32 and the header's own CRC-32) and its payload as read */
static int res_rec_ok(uint32_t base, uint32_t len, uint32_t crc)
{
    res_hdr_t h;
    const uint8_t *p = plat_data(base + RES_HEAD);
    if (!p || st_read(base, &h, sizeof h) || h.magic != RES_MAGIC || h.hcrc != st_crc32(&h, sizeof h - 4u) ||
        h.len != len || h.crc != crc)
        return 0;
    return st_crc32(p, len) == crc; /* the payload as the app reads it */
}

static int res_valid(void)
{
    if (!res_rec_ok(APP_RES_BASE, FM1B_RES_CUT, FM1B_RES_CRC_A))
        return 0;
#if FM1B_RES2_LEN
    if (!res_rec_ok(FM1B_RES2_BASE, FM1B_RES2_LEN, FM1B_RES2_CRC))
        return 0;
#endif
    return 1;
}
static void res_check(void) { res_ok = (uint8_t)res_valid(); }

const uint8_t *plat_res(uint32_t *len)
{
    if (len)
        *len = res_ok ? FM1B_RES_LEN : 0u;
    return res_ok ? plat_data(APP_RES_BASE + RES_HEAD) : 0;
}

const uint8_t *plat_res_at(uint32_t off, uint32_t n)
{
    if (!res_ok)
        return 0;
    if (off <= FM1B_RES_CUT && n <= FM1B_RES_CUT - off)
        return plat_data(APP_RES_BASE + RES_HEAD + off);
#if FM1B_RES2_LEN
    if (off >= FM1B_RES_CUT && off - FM1B_RES_CUT <= FM1B_RES2_LEN &&
        n <= FM1B_RES2_LEN - (off - FM1B_RES_CUT))
        return plat_data(FM1B_RES2_BASE + RES_HEAD + (off - FM1B_RES_CUT));
#endif
    return 0;
}

#if FM1B_BACKUP                     /* the host's push is the restore's transfer (backup.c, unity.c): without one, the
                                     * region is read and checked, never written */
/* the bytes src[0 .. n) at run-relative payload offset off of base's run (RAM, st_buf): split at the NOR's 256-byte
 * page, and run B goes through plat_data_write (st_prog refuses USR: FL_STORE_OK is the data area, GLOB and AUTO) */
static int res_prog_run(uint32_t base, uint32_t off, const uint8_t *src, uint32_t n)
{
    uint32_t at = base + RES_HEAD + off;
    while (n) {
        uint32_t k = 256u - (at & 255u);
        if (k > n)
            k = n;
        /* (the driver wants RAM sources: an app's APP_BACKUP_BUF may lie in the cache's RAM, LOOM-8's, and every
         * write from it failed, 2026-12-08), through st_buf 256 bytes at a time (ST_BOUNCE) */
        for (uint32_t i = 0; i < k; i++)
            st_buf[i] = src[i];
#if FM1B_RES2_LEN
        if (base == FM1B_RES2_BASE) {
            if (plat_data_write(at, st_buf, k))
                return -1;
        } else
#endif
        if (st_prog(at, st_buf, k))
            return -1;
        at += k, src += k, n -= k;
    }
    return 0;
}

#if FM1B_RES2_LEN
/* a run B sector's tail bytes f6, f7 (wrapped offsets 0xF06, 0xF07) read as an update request under some complete or
 * partially programmed NOR state when they are a bit-subset of "A" (0x41) and "T" (0x54) -- the bootloader selects
 * the highest matching window; 0xFF stands for a byte past the payload, still erased in its sector */
static int res_tail_ok(uint8_t f6, uint8_t f7)
{
    return (f6 & ~0x41u) != 0 || (f7 & ~0x54u) != 0;
}

/* the fetched chunk [off, off + n) of the logical payload: 0 when it carries a run B sector's tail pair that could
 * read as a request (a pair split across two chunks cannot be judged here and is refused: unreachable today, since
 * the pair's logical offset is FM1B_RES_CUT + 3814 + 4096 k and ends a 512 B pull only when CUT = 281
 * (mod 512), while CUT is always a multiple of 4; the refusal stays so a change of either cannot let one through) */
static int res_chunk_ok(uint32_t off, uint32_t n)
{
    uint32_t k, ns = (RES_HEAD + FM1B_RES2_LEN + ST_SECTOR - 1u) / ST_SECTOR;

    for (k = 0; k < ns; k++) {
        uint32_t p = k * ST_SECTOR + 0xF06u - RES_HEAD;   /* that sector's 0xF06 in run B's payload */
        uint32_t lo;
        if (p >= FM1B_RES2_LEN)
            continue;                                     /* the tail bytes are padding, erased to 0xFF */
        lo = FM1B_RES_CUT + p;
        if (lo < off || lo >= off + n)
            continue;
        if (p + 1u < FM1B_RES2_LEN && lo + 1u >= off + n)
            return 0;                                     /* (one byte of the pair in this chunk: cannot judge) */
        {
            uint8_t f6 = bu_buf[lo - off];
            uint8_t f7 = p + 1u < FM1B_RES2_LEN ? bu_buf[lo - off + 1u] : 0xFFu;
            if (!res_tail_ok(f6, f7))
                return 0;
        }
    }
    return 1;
}
#endif

/* the host's RES_REQ: its payload of len bytes, CRC-32 crc. 0 (written, or there already) or an RS_E_* / RES_E_*
 * code; the host is told either way (rs_note). *begun: the screen was taken */
static int res_rx(uint32_t len, uint32_t crc, int *begun)
{
    uint32_t off, s, nsec = (RES_HEAD + FM1B_RES_CUT + ST_SECTOR - 1u) / ST_SECTOR;
#if FM1B_RES2_LEN
    uint32_t nsec2 = (RES_HEAD + FM1B_RES2_LEN + ST_SECTOR - 1u) / ST_SECTOR;
#endif
    res_hdr_t h;
    int rc = 0;
    *begun = 0;
    if (len != FM1B_RES_LEN || crc != FM1B_RES_CRC)
        rc = RES_E_BUILD;
    else if (res_ok)
        rc = 0;                                     /* (there already: nothing to do) */
    else if (rs_playing())
        rc = RS_E_PLAYING;
#ifdef APP_STORE_POOL
    else if (st_pool_scan != APP_STORE_POOL_N)
        rc = RES_E_STORE;
#endif
    else {
        *begun = 1;
        rs_begin();                                 /* (the app's sounds stopped: none reads the region now) */
        rs_screen("RESOURCES", "0%");
        res_ok = 0;
        for (s = 0; s < nsec && !rc; s++)
            if (st_erase(APP_RES_BASE + s * ST_SECTOR))
                rc = RS_E_ERASE;
#if FM1B_RES2_LEN
        for (s = 0; s < nsec2 && !rc; s++)
            if (plat_data_erase(FM1B_RES2_BASE + s * ST_SECTOR))
                rc = RS_E_ERASE;
#endif
        for (off = 0; off < len && !rc; off += 512u) {
            uint32_t n = len - off > 512u ? 512u : len - off;
            if (rs_fetch(off, bu_buf, n))
                rc = RS_E_FETCH;
#if FM1B_RES2_LEN
            else if (!res_chunk_ok(off, n))
                rc = RS_E_CRC;                      /* a run B tail that could read as a request */
#endif
            else {
                uint32_t a1 = off + n < FM1B_RES_CUT ? off + n : FM1B_RES_CUT;
                if (off < a1 && res_prog_run(APP_RES_BASE, off, bu_buf, a1 - off))
                    rc = RS_E_PROG;
#if FM1B_RES2_LEN
                {
                    uint32_t b0 = off > FM1B_RES_CUT ? off : FM1B_RES_CUT;
                    if (!rc && b0 < off + n &&
                        res_prog_run(FM1B_RES2_BASE, b0 - FM1B_RES_CUT, bu_buf + (b0 - off), off + n - b0))
                        rc = RS_E_PROG;
                }
#endif
                if (!rc && !(off & 0x1FFFu))
                    rs_show(off * 100u / len);
            }
        }
        if (!rc) {
            const uint8_t *p = plat_data(APP_RES_BASE + RES_HEAD);
            if (!p || st_crc32(p, FM1B_RES_CUT) != FM1B_RES_CRC_A)
                rc = RES_E_CHECK;
        }
#if FM1B_RES2_LEN
        if (!rc) {
            const uint8_t *p = plat_data(FM1B_RES2_BASE + RES_HEAD);
            if (!p || st_crc32(p, FM1B_RES2_LEN) != FM1B_RES2_CRC)
                rc = RES_E_CHECK;
        }
#endif
        if (!rc) {                                  /* A's record first, only after both runs verified */
            memset(&h, 0, sizeof h);
            h.magic = RES_MAGIC, h.len = FM1B_RES_CUT, h.crc = FM1B_RES_CRC_A;
            h.hcrc = st_crc32(&h, sizeof h - 4u);
            if (st_prog(APP_RES_BASE, &h, sizeof h))
                rc = RS_E_PROG;
        }
#if FM1B_RES2_LEN
        if (!rc) {
            memset(&h, 0, sizeof h);
            h.magic = RES_MAGIC, h.len = FM1B_RES2_LEN, h.crc = FM1B_RES2_CRC;
            h.hcrc = st_crc32(&h, sizeof h - 4u);
            if (plat_data_write(FM1B_RES2_BASE, &h, sizeof h))
                rc = RS_E_PROG;
        }
#endif
        res_check();
        if (!rc && !res_ok)
            rc = RES_E_CHECK;
        if (!rc)
            rs_show(100);
    }
    rs_note(rc ? RS_FAIL_ADDR | (uint32_t)rc : RS_OK_ADDR);
    return rc;
}
#endif
