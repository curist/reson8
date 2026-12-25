/* SPDX-License-Identifier: MPL-2.0 */
/* The format's container: a framed header, a table of sections, and the app's one CRC-32. A project object and the
 * presets object are containers; the bodies inside them are project.c's (docs/superpowers/specs/
 * 2026-11-17-format-v1-design.md 4, 5). A new field later is a new section with its own length and CRC, never a
 * format bump.
 *
 *   off  0  u32 magic      'RSN8' a project, 'RSPR' the presets object
 *   off  4  u16 version    CT_VERSION (3), and a reader takes CT_VERSION_MIN..CT_VERSION
 *   off  6  u16 count      sections, 1..CT_MAX
 *   off  8  u32 arena_len  raw bytes the arena yields (0: none)
 *   off 12  u32 arena_crc  CRC-32 of those raw bytes
 *   off 16  u32 hdr_crc    CRC-32 over bytes 0..15 and the whole table
 *   off 20  count x { u32 tag, u32 off, u32 len, u32 crc }
 *           then the inline bodies, in table order, back to back
 *
 * A tag's bit 31 (CT_ARENA) says its body is in the arena: `off` then counts from the arena's first raw byte. Clear,
 * the body is inline and `off` counts from CT_HEAD + CT_ENT * count. `len` and `crc` are the body's.
 *
 * Part of the app's unity build (app/app.c) and, on its own, of tests/host/container_test.c. */
#pragma once
#include <stdint.h>

#define CT_VERSION 3u                    /* 3: the engines' numbers in their order (synth.h eg_from_v2) */
#define CT_VERSION_MIN 1u               /* version 1 is format v1 (its objects: project.c converts one --
                                         * project_upgrade -- rather than refusing it, so a store saved before the
                                         * effects list still opens). A version past CT_VERSION is refused, never read
                                         * as something else (the store's rules) */
#define CT_MAGIC_PROJ 0x384E5352u       /* "RSN8" */
#define CT_MAGIC_PRES 0x52505352u       /* "RSPR" */
#define CT_ARENA 0x80000000u            /* bit 31 of a tag: the body is in the arena */
#define CT_MAX 8u
#define CT_HEAD 20u
#define CT_ENT 16u
#define CT_ARENA_MARK 0x314E5241u       /* "ARN1": the arena's first object begins with it */
/* the sections of format 1 (RESON-8's own; a tag is four ASCII letters, little endian) */
#define CT_SETG 0x47544553u             /* "SETG": a project's settings and its packed tracks, inline */
#define CT_PATT 0x54544150u             /* "PATT": the patterns, lanes, scenes and song, in the arena */
#define CT_PRES 0x53455250u             /* "PRES": the user presets, inline: an OBJ_UP object's 32 (app.h UP_LEN). Once the
                                         * presets object's 16; a save of that object drops it (no converter) */
#define CT_KITS 0x5354494Bu             /* "KITS": the user kits, inline */
#define CT_SLOT 0x534C4F54u             /* "TOLS": a project's Insert 2, ten bytes a track (synth.h TP_I2EF ..);
                                         * version 2's, and its absence is what makes an object version 1's
                                         * (project.c project_upgrade) */
#define CT_MIXR 0x5258494Du             /* "MIXR": the mixer, 24 B -- the eight tracks' states (app.h MIX_*), then the
                                         * eight key masks, a u16 each, little endian (bit k: key k + 1). Landing 7b's;
                                         * an object without it is every track on, no key muted */
#define CT_PRLC 0x434C5250u             /* "PRLC", "PRME": the presets object's user low cuts and mod envelopes until the
                                         * user presets moved to OBJ_UP0/1 (user_preset_t hpf, me): retired, known so a
                                         * save drops them rather than carry them */
#define CT_PRME 0x454D5250u
#define CT_MSTX 0x5854534Du             /* "MSTX": the master's values past sixteen (fx.h MS_CK3, MS_CX1 .. MS_CX4, MS_DFILT ..
                                         * MS_FRES), a byte each, 9 B (landing 5a's five, 5b's four filter values appended; a
                                         * shorter body is read as far as it goes); absent, each is its default */
/* Reserved for what comes later: SONG, SCEN, MISC. */

enum { CT_OK = 0, CT_BAD_MAGIC = -1, CT_BAD_VERSION = -2, CT_BAD_HDR_CRC = -3, CT_BAD_COUNT = -4,
       CT_BAD_TABLE = -5, CT_BAD_ENTRY = -6, CT_DUP_TAG = -7, CT_OVERLAP = -8 };

typedef struct {
    uint32_t tag, off, len, crc;
} ct_ent_t;

/* the parsed frame and table. The version is here for one converter, the engines' numbers (synth.h eg_from_v2): the same
 * byte, valid either way, names another engine before version 3. Any other changed meaning is carried by a converter keyed
 * on a section's absence, never on the version (project.c's store rules); the version 1 stride's key is CT_SLOT's absence */
typedef struct {
    unsigned version;
    uint32_t arena_len, arena_crc;
    unsigned count;
    ct_ent_t ent[CT_MAX];
} ct_head_t;

uint32_t ct_crc32(const uint8_t *p, uint32_t n);                  /* zlib's CRC-32, 4 bits per step */
uint32_t ct_crc32_more(uint32_t c, const uint8_t *p, uint32_t n); /* continued: crc(a then b) */
int ct_parse(const uint8_t *p, uint32_t n, uint32_t magic, ct_head_t *h);
int ct_parse_frame(const uint8_t *p, uint32_t n, uint32_t magic, ct_head_t *h);
/* ct_parse_frame: the header and the table only, everything checkable without the object's size — for a caller
 * that holds just the frame (dump.c dump_check). ct_parse does that and then the inline bounds and the
 * overlaps, so it needs the whole object. */
const ct_ent_t *ct_find(const ct_head_t *h, uint32_t tag);        /* logical tag: bit 31 masked */
uint32_t ct_size(unsigned count);                                 /* CT_HEAD + CT_ENT * count */
uint32_t ct_write_head(uint8_t *p, uint32_t magic, ct_head_t *h); /* stamps hdr_crc; -> ct_size(h->count) */
uint32_t ct_put(uint8_t *p, uint32_t base, ct_head_t *h, uint32_t tag, const void *body, uint32_t len);
/* base = the object offset of the first inline body (ct_size(count), fixed before any body is written); ct_put
 * records ent.off = at - base, and returns the body's end. Bodies must be written in table order: an inline body
 * goes into p, an arena body was written by the caller and only its place in the arena is recorded. */
