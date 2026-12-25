/* SPDX-License-Identifier: MPL-2.0 */
/* The format's container (container.h): the frame, its section table, the validator and the app's one CRC-32. The
 * bodies are project.c's; this unit never reads one, only says where it is and that its bytes are intact when its CRC
 * is checked (by the consumer, when it uses the body).
 *
 * The validator's order is fixed, so a test that mutates one word knows which error it gets: n >= CT_HEAD -> magic ->
 * version -> count -> table fits -> hdr_crc -> entries. Version precedes count so a newer version reads as "newer",
 * never as "corrupt". Count precedes hdr_crc here, where the design lists the CRC first (§5): the table the CRC
 * covers is as long as the count says, so an out-of-range count cannot be CRC-verified within the frame's bounds at
 * all; both answers are corrupt to every consumer.
 *
 * A version is in CT_VERSION_MIN..CT_VERSION or the object is not this reader's: the old end is read because a
 * version 1 object converts (project.c project_upgrade), the new end refused because nothing here knows what it
 * means. The version stops here: it is not handed to a consumer (container.h's ct_head_t), so no reader can key a
 * meaning on it. */
#include "container.h"

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/* zlib's CRC-32 (the polynomial reflected, 4 bits a step: no 256-entry table in flash) */
uint32_t ct_crc32_more(uint32_t c, const uint8_t *p, uint32_t n)
{
    static const uint32_t T[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};
    c = ~c;
    while (n--) {
        c ^= *p++;
        c = (c >> 4) ^ T[c & 15u];
        c = (c >> 4) ^ T[c & 15u];
    }
    return ~c;
}

uint32_t ct_crc32(const uint8_t *p, uint32_t n) { return ct_crc32_more(0u, p, n); }

uint32_t ct_size(unsigned count) { return CT_HEAD + CT_ENT * (uint32_t)count; }

const ct_ent_t *ct_find(const ct_head_t *h, uint32_t tag)
{
    for (unsigned i = 0; i < h->count; i++)
        if ((h->ent[i].tag & ~CT_ARENA) == (tag & ~CT_ARENA))
            return &h->ent[i];
    return 0;
}

int ct_parse_frame(const uint8_t *p, uint32_t n, uint32_t magic, ct_head_t *h)
{
    uint32_t count, i, j, tlen, version;
    if (n < CT_HEAD)
        return CT_BAD_TABLE;
    if (rd32(p) != magic)
        return CT_BAD_MAGIC;
    version = rd16(p + 4);
    if (version < CT_VERSION_MIN || version > CT_VERSION)
        return CT_BAD_VERSION;
    count = rd16(p + 6);
    if (count < 1u || count > CT_MAX)
        return CT_BAD_COUNT;
    tlen = CT_ENT * count;
    if (n - CT_HEAD < tlen)
        return CT_BAD_TABLE;
    if (ct_crc32_more(ct_crc32(p, 16u), p + CT_HEAD, tlen) != rd32(p + 16))
        return CT_BAD_HDR_CRC;
    h->arena_len = rd32(p + 8);
    h->arena_crc = rd32(p + 12);

    h->version = (unsigned)version;
    h->count = (unsigned)count;
    for (i = 0; i < count; i++) {
        const uint8_t *e = p + CT_HEAD + CT_ENT * i;
        h->ent[i].tag = rd32(e);
        h->ent[i].off = rd32(e + 4);
        h->ent[i].len = rd32(e + 8);
        h->ent[i].crc = rd32(e + 12);
    }
    for (i = 0; i < count; i++) {                     /* a body is not empty, and an arena one is inside the arena */
        const ct_ent_t *e = &h->ent[i];
        if (!e->len)
            return CT_BAD_ENTRY;
        if ((e->tag & CT_ARENA) && (e->off > h->arena_len || e->len > h->arena_len - e->off))
            return CT_BAD_ENTRY;
    }
    for (i = 0; i < count; i++)                       /* one section a tag, whichever space it is in */
        for (j = 0; j < i; j++)
            if ((h->ent[i].tag & ~CT_ARENA) == (h->ent[j].tag & ~CT_ARENA))
                return CT_DUP_TAG;
    return CT_OK;
}

int ct_parse(const uint8_t *p, uint32_t n, uint32_t magic, ct_head_t *h)
{
    uint32_t i, j, cap;
    int rc = ct_parse_frame(p, n, magic, h);
    if (rc != CT_OK)
        return rc;
    /* every inline body inside the object, by subtraction (a wrapped off is out, never a sum that wraps) */
    cap = n - ct_size(h->count);
    for (i = 0; i < h->count; i++) {
        const ct_ent_t *e = &h->ent[i];
        if (!(e->tag & CT_ARENA) && (e->off > cap || e->len > cap - e->off))
            return CT_BAD_ENTRY;
    }
    for (i = 0; i < h->count; i++)                    /* no two bodies of a space overlap */
        for (j = 0; j < i; j++)
            if ((h->ent[i].tag & CT_ARENA) == (h->ent[j].tag & CT_ARENA) &&
                h->ent[i].off < h->ent[j].off + h->ent[j].len &&
                h->ent[j].off < h->ent[i].off + h->ent[i].len)
                return CT_OVERLAP;
    return CT_OK;
}

uint32_t ct_write_head(uint8_t *p, uint32_t magic, ct_head_t *h)
{
    unsigned i;
    wr32(p, magic);
    wr16(p + 4, (uint16_t)CT_VERSION);
    wr16(p + 6, (uint16_t)h->count);
    wr32(p + 8, h->arena_len);
    wr32(p + 12, h->arena_crc);
    for (i = 0; i < h->count; i++) {
        uint8_t *e = p + CT_HEAD + CT_ENT * i;
        wr32(e, h->ent[i].tag);
        wr32(e + 4, h->ent[i].off);
        wr32(e + 8, h->ent[i].len);
        wr32(e + 12, h->ent[i].crc);
    }
    wr32(p + 16, ct_crc32_more(ct_crc32(p, 16u), p + CT_HEAD, CT_ENT * (uint32_t)h->count));
    return ct_size(h->count);
}

uint32_t ct_put(uint8_t *p, uint32_t base, ct_head_t *h, uint32_t tag, const void *body, uint32_t len)
{
    uint32_t at = 0, off;
    unsigned i;
    if (h->count >= CT_MAX)                           /* (the caller counted the sections first: never here) */
        return base;
    for (i = 0; i < h->count; i++)                    /* this space's cursor, from the bodies before it */
        if ((h->ent[i].tag & CT_ARENA) == (tag & CT_ARENA))
            at += h->ent[i].len;
    off = at;
    if (!(tag & CT_ARENA)) {
        const uint8_t *b = body, *e = b + len;
        uint8_t *d = p + base + off;
        while (b < e)                                /* (no libc in the firmware: the SDK's headers hold no string.h
                                                      * for this unit, and a body is a few KB at most) */
            *d++ = *b++;
    }
    h->ent[h->count].tag = tag;
    h->ent[h->count].off = off;
    h->ent[h->count].len = len;
    h->ent[h->count].crc = ct_crc32((const uint8_t *)body, len);
    h->count++;
    return (tag & CT_ARENA) ? off + len : base + off + len;
}
