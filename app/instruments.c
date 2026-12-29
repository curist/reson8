/* SPDX-License-Identifier: MPL-2.0 */
/* The instruments' directory (instruments.h): whether the region holds one this build reads, its entry count, and the
 * finder hyb_resolve asks for a set (dsp/hybrid.c's hyb_bank_hook). The region is the platform's (base/device/res.c):
 * plat_res already answers 0 unless the region holds this build's payload whole, so what is left to refuse is the
 * directory's own shape and an entry's bounds. Every byte is read through plat_res_at: a span that straddles the cut
 * between the two runs answers 0, so a record, its IMA stream or its checkpoints that crosses the cut makes that entry
 * unusable while the directory itself stays valid.
 *
 * The checks run on every call: the region can be written again under the app (the host's RES_REQ, res.c), so an
 * answer is never held across a call. A caller on the audio path's neighbours reads the header once per call by
 * design, not through a cache: hyb_resolve keeps the parsed sets, and asks this file once a set. */
#include "instruments.h"
#include "plat.h"

/* the readers carry the directory's prefix: the unity build (app.c) is container.c's too, with its own rd16/rd32 */
static uint32_t hbs_rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

static uint32_t hbs_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* the count the payload's header declares and the payload's logical length, when it holds a directory this build
 * reads; 0 otherwise. The order is the header's: a short payload first (nothing else may be read), then magic,
 * version, then the header's own consistency and the table's fit. The header and the table are run A's; a table that
 * straddles the cut is unreadable and refuses the bank. */
static int hbs_head(uint32_t *count, uint32_t *plen)
{
    uint32_t len, n, table;
    const uint8_t *h;
    if (!plat_res(&len) || len < HBS_HEAD)
        return 0;
    h = plat_res_at(0, HBS_HEAD);
    if (!h)
        return 0;
    if (hbs_rd32(h) != HBS_MAGIC || hbs_rd16(h + 4) != HBS_VERSION)
        return 0;
    n = hbs_rd16(h + 6);
    if (n > (len - HBS_HEAD) / HBS_ENT)            /* the table fits the payload the platform vouched for */
        return 0;
    table = HBS_HEAD + HBS_ENT * n;
    if (hbs_rd32(h + 8) != table)                  /* and the header's own length is the directory's */
        return 0;
    if (!plat_res_at(HBS_HEAD, table - HBS_HEAD))  /* the directory itself sits whole in one run */
        return 0;
    *count = n;
    *plen = len;
    return 1;
}

int instr_ok(void)
{
    uint32_t n, len;
    return hbs_head(&n, &len);
}

int instr_count(void)
{
    uint32_t n, len;
    return hbs_head(&n, &len) ? (int)n : 0;
}

/* the set entry `e` of the directory (plen bytes), its fields checked against the payload the way every finder here
 * needs: the one place an entry's bounds are judged, so instr_find and instr_builtin cannot differ on them. The
 * record, the IMA stream and the checkpoints each have to lie wholly in one run. */
static const uint8_t *hbs_set(uint32_t plen, const uint8_t *e, uint32_t *len, const uint8_t **adp,
                              const uint32_t **ck, uint32_t *n)
{
    uint32_t ro, rl, ao, ns, co, nck;
    const uint8_t *rec, *ra, *rc;

    ro = hbs_rd32(e + 4);                          /* the record */
    rl = hbs_rd32(e + 8);
    ao = hbs_rd32(e + 12);                         /* the IMA bytes: (ns + 1) / 2 of them */
    ns = hbs_rd32(e + 16);
    co = hbs_rd32(e + 20);                         /* the checkpoints: (ns + 127) / 128 u32s */
    if ((ro & 3u) || (co & 3u))                    /* the u32 arrays the readers take are aligned */
        return 0;
    if (ro > plen || rl < 32u || rl > plen - ro)
        return 0;
    if (ao > plen || ns > 2u * (plen - ao))        /* (before nck's arithmetic: ns is the payload's, not the field's) */
        return 0;
    nck = (ns + 127u) / 128u;
    if (co > plen || nck > (plen - co) / 4u)
        return 0;
    rec = plat_res_at(ro, rl);
    ra = plat_res_at(ao, (ns + 1u) / 2u);
    rc = plat_res_at(co, nck * 4u);
    if (!rec || !ra || !rc || (((uintptr_t)rec | (uintptr_t)rc) & 3u))
        return 0;
    *len = rl;
    *adp = ra;
    *ck = (const uint32_t *)(const void *)rc;
    *n = ns;
    return rec;
}

/* Only keyed and held instrument entries address sets. The other families are shared assets. */
static const uint8_t *hbs_by_identity(uint32_t identity, uint32_t *len, const uint8_t **adp, const uint32_t **ck,
                                      uint32_t *n)
{
    uint32_t count, plen, i;

    if (!hbs_head(&count, &plen))
        return 0;
    for (i = 0; i < count; i++) {
        const uint8_t *e = plat_res_at(HBS_HEAD + HBS_ENT * i, HBS_ENT);

        if (!e)
            continue;
        if (hbs_rd16(e) == identity && (e[2] == 1 || e[2] == 2))
            return hbs_set(plen, e, len, adp, ck, n);
    }
    return 0;                                      /* no such entry: the exciter */
}

const uint8_t *instr_find(int identity, uint32_t *len, const uint8_t **adp, const uint32_t **ck, uint32_t *n)
{
    /* identity 1 is the builtin's (instr_builtin answers it, apart: this one must not, or every piano note would parse
     * into the shared expansion). Identity 0 is the tables' entry, which is not a set: refused here by the same test. */
    if (identity <= 1 || identity > 0xFFFF)
        return 0;
    return hbs_by_identity((uint32_t)identity, len, adp, ck, n);
}

const uint8_t *instr_builtin(uint32_t *len, const uint8_t **adp, const uint32_t **ck, uint32_t *n)
{
    return hbs_by_identity(1u, len, adp, ck, n);
}

static const int8_t *hbs_pcm(uint8_t family, uint32_t bytes)
{
    uint32_t count, plen, i;

    if (!hbs_head(&count, &plen))
        return 0;
    for (i = 0; i < count; i++) {
        const uint8_t *e = plat_res_at(HBS_HEAD + HBS_ENT * i, HBS_ENT);
        uint32_t ro, rl;
        const uint8_t *pcm;

        if (!e || e[2] != family)
            continue;
        ro = hbs_rd32(e + 4);
        rl = hbs_rd32(e + 8);
        if ((ro & 3u) || rl != bytes || ro > plen || rl > plen - ro)
            return 0;
        pcm = plat_res_at(ro, rl);
        if (!pcm || ((uintptr_t)pcm & 3u))
            return 0;
        return (const int8_t *)(const void *)pcm;
    }
    return 0;
}

const int8_t *instr_wavetables(void)
{
    return hbs_pcm(HBS_FAM_WT, HBS_WT_BYTES);
}

const int8_t *instr_pick(void)
{
    return hbs_pcm(HBS_FAM_PICK, HBS_PICK_BYTES);
}

const uint8_t *instr_bigface(uint32_t n)
{
    uint32_t count, plen, i;

    if (!hbs_head(&count, &plen))
        return 0;
    for (i = 0; i < count; i++) {
        const uint8_t *e = plat_res_at(HBS_HEAD + HBS_ENT * i, HBS_ENT);
        uint32_t ro, rl;

        if (!e || e[2] != HBS_FAM_FONT)
            continue;
        ro = hbs_rd32(e + 4);
        rl = hbs_rd32(e + 8);
        if (rl != n || ro > plen || rl > plen - ro)   /* exactly this build's faces, whole, in place */
            return 0;
        return plat_res_at(ro, rl);
    }
    return 0;                                      /* no font: the small face stands in (gfx_loom.c) */
}

/* CRC-32 as zlib's (reflected, 0xEDB88320), a bit at a time: run over the presets once a find, on the main loop */
static uint32_t hbs_crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

const uint8_t *instr_presets(uint32_t n, uint32_t crc)
{
    uint32_t count, plen, i;

    if (!hbs_head(&count, &plen))
        return 0;
    for (i = 0; i < count; i++) {
        const uint8_t *e = plat_res_at(HBS_HEAD + HBS_ENT * i, HBS_ENT), *p;
        uint32_t ro, rl;

        if (!e || e[2] != HBS_FAM_PRESETS)
            continue;
        ro = hbs_rd32(e + 4);
        rl = hbs_rd32(e + 8);
        if (rl != n || ro > plen || rl > plen - ro)   /* exactly this build's set, whole, in place */
            return 0;
        p = plat_res_at(ro, rl);
        return p && hbs_crc32(p, rl) == crc ? p : 0;   /* (and its own bytes: another build's, or damaged, is none) */
    }
    return 0;                                      /* no presets: the built-in few (presets.c) */
}

const int16_t *instr_vox(void)
{
    uint32_t count, plen, i;

    if (!hbs_head(&count, &plen))
        return 0;
    for (i = 0; i < count; i++) {
        const uint8_t *e = plat_res_at(HBS_HEAD + HBS_ENT * i, HBS_ENT);
        uint32_t ro, rl;
        const uint8_t *p;

        if (!e || e[2] != HBS_FAM_VOX)
            continue;
        ro = hbs_rd32(e + 4);
        rl = hbs_rd32(e + 8);
        if ((ro & 1u) || rl != HBS_VOX_BYTES || ro > plen || rl > plen - ro)   /* exactly the table, whole, in place */
            return 0;
        p = plat_res_at(ro, rl);
        if (!p || ((uintptr_t)p & 1u))
            return 0;
        return (const int16_t *)(const void *)p;
    }
    return 0;                                      /* no glottal table: VOX is silent */
}
