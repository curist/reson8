/* SPDX-License-Identifier: MPL-2.0 */
/* The format's container (app/container.c): the frame, its section table and its validator, against the matrix the
 * design names (docs/superpowers/specs/2026-11-17-format-v1-design.md 5). The unit links nothing but itself, so this
 * is built with container.c alone: it owns the app's one CRC-32. The presets object's shape is here too (the user
 * presets' records inline, a record's engine byte where the store's load reads it); what a load makes of an engine
 * this build lacks is tests/host/sections_test.py's.
 *   sh tests/host/container_test.sh */
#include <stdio.h>
#include <string.h>
#include "container.h"
#include "plat.h"
#include "app.h"                                /* (user_preset_t, UP_PER, UP_LEN: the user presets' object) */

static int fails;

static void check(const char *name, int ok)
{
    if (ok) {
        printf("  ok    %s\n", name);
    } else {
        printf("  FAIL  %s\n", name);
        fails++;
    }
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void mut16(uint8_t *p, uint32_t at, uint16_t v)
{
    p[at] = (uint8_t)v;
    p[at + 1] = (uint8_t)(v >> 8);
}

static void mut32(uint8_t *p, uint32_t at, uint32_t v)
{
    p[at] = (uint8_t)v;
    p[at + 1] = (uint8_t)(v >> 8);
    p[at + 2] = (uint8_t)(v >> 16);
    p[at + 3] = (uint8_t)(v >> 24);
}

/* the header CRC after a mutation of the header or the table: bytes 0..15 and the whole table */
static void restamp(uint8_t *p)
{
    uint32_t count = (uint32_t)p[6] | (uint32_t)p[7] << 8;
    mut32(p, 16, ct_crc32_more(ct_crc32(p, 16), p + CT_HEAD, CT_ENT * count));
}

static uint8_t obj[4096];
static uint8_t arena[256];
static uint8_t setg[160];

/* a good two-section project: SETG inline (160 B), PATT in the arena (64 B); its end */
static uint32_t good(uint8_t *p)
{
    ct_head_t h;
    uint32_t end;
    memset(&h, 0, sizeof h);
    for (uint32_t i = 0; i < sizeof arena; i++)
        arena[i] = (uint8_t)(i * 7u + 1u);
    for (uint32_t i = 0; i < sizeof setg; i++)
        setg[i] = (uint8_t)(i * 13u + 3u);
    h.arena_len = sizeof arena;
    h.arena_crc = ct_crc32(arena, (uint32_t)sizeof arena);
    memset(p, 0, ct_size(2) + sizeof setg);
    end = ct_put(p, ct_size(2), &h, CT_SETG, setg, (uint32_t)sizeof setg);
    ct_put(p, ct_size(2), &h, CT_PATT | CT_ARENA, arena, (uint32_t)sizeof arena);
    ct_write_head(p, CT_MAGIC_PROJ, &h);
    return end;
}

int main(void)
{
    ct_head_t h;
    uint32_t end;

    /* the CRC the unit owns: zlib's own check value */
    check("crc 123456789", ct_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u);
    check("crc in two parts", ct_crc32_more(ct_crc32((const uint8_t *)"1234", 4), (const uint8_t *)"56789", 5) ==
                              0xCBF43926u);

    end = good(obj);
    check("good", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_OK && h.count == 2);
    check("head size", end == ct_size(2) + sizeof setg && ct_size(2) == 52u);
    check("arena words", h.arena_len == sizeof arena && h.arena_crc == ct_crc32(arena, (uint32_t)sizeof arena));
    check("logical find", ct_find(&h, CT_PATT) != NULL && (ct_find(&h, CT_PATT)->tag & CT_ARENA) != 0);
    check("setg body", ct_find(&h, CT_SETG) != NULL && ct_find(&h, CT_SETG)->off == 0 &&
                       ct_find(&h, CT_SETG)->len == sizeof setg &&
                       ct_find(&h, CT_SETG)->crc == ct_crc32(setg, (uint32_t)sizeof setg));
    check("setg bytes", memcmp(obj + ct_size(2), setg, sizeof setg) == 0);

    end = good(obj);
    check("magic", ct_parse(obj, end, CT_MAGIC_PRES, &h) == CT_BAD_MAGIC);

    end = good(obj);
    mut16(obj, 4, CT_VERSION + 1u);
    check("version", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_BAD_VERSION);
    end = good(obj);
    mut16(obj, 4, CT_VERSION);                     /* (this build's: the frame's own) */
    restamp(obj);
    check("version this", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_OK);
    end = good(obj);
    mut16(obj, 4, 1);                              /* (format v1: read, and the reader converts it -- project.c) */
    restamp(obj);
    check("version 1", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_OK);
    end = good(obj);
    mut16(obj, 4, 0);                              /* (never a version: refused, not read as the oldest) */
    check("version 0", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_BAD_VERSION);

    end = good(obj);
    mut32(obj, 16, 0);
    check("hdr crc", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_BAD_HDR_CRC);

    end = good(obj);
    mut16(obj, 6, 0);
    restamp(obj);
    check("count 0", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_BAD_COUNT);

    end = good(obj);
    mut16(obj, 6, 9);
    restamp(obj);
    check("count 9", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_BAD_COUNT);

    end = good(obj);
    check("short table", ct_parse(obj, CT_HEAD + 8, CT_MAGIC_PROJ, &h) == CT_BAD_TABLE);

    end = good(obj);
    check("short head", ct_parse(obj, CT_HEAD - 1, CT_MAGIC_PROJ, &h) == CT_BAD_TABLE);

    end = good(obj);
    mut32(obj, CT_HEAD + 4, 0xFFFFFFF0u);            /* the first entry's off */
    restamp(obj);
    check("wrapped off", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_BAD_ENTRY);

    end = good(obj);
    mut32(obj, CT_HEAD + 4, (uint32_t)sizeof setg - 4u);   /* the inline body's last bytes */
    restamp(obj);
    check("inline len past the end", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_BAD_ENTRY);

    end = good(obj);
    mut32(obj, CT_HEAD + CT_ENT + 4, 0u);                       /* the arena entry: off 0, ... */
    mut32(obj, CT_HEAD + CT_ENT + 8, (uint32_t)sizeof arena + 1u);   /* ... len one past the arena */
    restamp(obj);
    check("arena len past the arena", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_BAD_ENTRY);

    end = good(obj);
    mut32(obj, CT_HEAD + CT_ENT, CT_KITS);           /* a second inline section at the first body's bytes */
    mut32(obj, CT_HEAD + CT_ENT + 4, 0u);
    mut32(obj, CT_HEAD + CT_ENT + 8, 8u);
    restamp(obj);
    check("overlap", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_OVERLAP);

    end = good(obj);
    mut32(obj, CT_HEAD, CT_PATT);                    /* the inline section takes the arena one's tag */
    restamp(obj);
    check("duplicate", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_DUP_TAG);

    end = good(obj);
    mut32(obj, CT_HEAD + 8, 0u);                     /* the SETG body's len */
    restamp(obj);
    check("zero len", ct_parse(obj, end, CT_MAGIC_PROJ, &h) == CT_BAD_ENTRY);

    {   /* an unknown section: parsed, findable, and its bytes are where it says */
        ct_head_t u;
        uint8_t p[256], body[6] = {1, 2, 3, 4, 5, 6};
        uint32_t e;
        memset(&u, 0, sizeof u);
        memset(p, 0, sizeof p);
        ct_put(p, ct_size(1), &u, CT_SETG, setg, (uint32_t)sizeof setg);
        ct_write_head(p, CT_MAGIC_PROJ, &u);
        e = ct_size(1) + (uint32_t)sizeof setg;
        check("one section", ct_parse(p, e, CT_MAGIC_PROJ, &u) == CT_OK && u.count == 1);
        memset(&u, 0, sizeof u);
        ct_put(p, ct_size(2), &u, CT_SETG, setg, 4u);
        ct_put(p, ct_size(2), &u, 0x5A5A5A5Au, body, (uint32_t)sizeof body);   /* 'ZZZZ' */
        ct_write_head(p, CT_MAGIC_PROJ, &u);
        e = ct_size(2) + 4u + (uint32_t)sizeof body;
        check("unknown tag parses", ct_parse(p, e, CT_MAGIC_PROJ, &u) == CT_OK &&
                                    ct_find(&u, 0x5A5A5A5Au) != NULL &&
                                    rd32(p + ct_size(2) + u.ent[1].off) == 0x04030201u);
    }

    {   /* a user presets' object (OBJ_UP0, OBJ_UP1): RSPR with one PRES of 32 records, in the shape the store's load reads
         * them -- app.h's user_preset_t, 74 B: a name of 12, the engine at 12, the sound's 39 bytes, the fine tune, the
         * low cut, the mod envelopes' 14, Insert 1's six. The second record is on engine 200, past the offered engines in dsp/synth.h;
         * what a load does with it -- not offered, its bytes kept (app/project.c user_preset_from, eg_valid) -- is
         * pinned through the simulator by tests/host/sections_test.py's unknown_engine_preset_case, since this unit
         * links container.c alone. (The presets object holds KITS alone since the user presets have their own) */
        static uint8_t pres[sizeof(user_preset_t) * UP_PER];
        const uint32_t E = (uint32_t)sizeof(user_preset_t);
        uint32_t end;
        _Static_assert(sizeof(user_preset_t) == 74 && UP_PER == 32, "a user preset is 74 B, 32 an object");
        memset(pres, 0, sizeof pres);
        memcpy(pres, "one", 3);
        pres[12] = 12;
        memcpy(pres + E, "two", 3);
        pres[E + 12] = 200;                      /* no engine has 200, past the offered engines */
        memcpy(pres + 31 * E, "last", 4);
        pres[31 * E + 12] = 12;
        memset(obj, 0, sizeof obj);
        memset(&h, 0, sizeof h);
        ct_put(obj, ct_size(1), &h, CT_PRES, pres, (uint32_t)sizeof pres);
        ct_write_head(obj, CT_MAGIC_PRES, &h);
        end = ct_size(1) + (uint32_t)sizeof pres;
        check("user presets' object", ct_parse(obj, end, CT_MAGIC_PRES, &h) == CT_OK && h.count == 1 &&
                                          end <= PLAT_STORE_MAX);
        check("user presets: the records, their engine byte where the load reads it",
              ct_find(&h, CT_PRES) && ct_find(&h, CT_PRES)->off == 0 &&
                  ct_find(&h, CT_PRES)->len == UP_LEN &&
                  obj[ct_size(1) + 12] == 12 && obj[ct_size(1) + E + 12] == 200 &&
                  obj[ct_size(1) + 31 * E + 12] == 12);
    }

    if (fails) {
        printf("container: %d failed\n", fails);
        return 1;
    }
    printf("container: all checks ok\n");
    return 0;
}
