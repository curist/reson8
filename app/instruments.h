/* SPDX-License-Identifier: MPL-2.0 */
/* The instruments' directory in the resource region (docs/superpowers/specs/2026-11-17-hybrid-band-region-design.md
 * 4): the header that says which instrument sets the region holds, and the two questions the app asks of it. The
 * region is retired as the sampler's (the factory samples' bytes become the instruments'), so the payload it carries from
 * here on is this directory: the header, the table of entries, then the records and their attacks. The whole payload
 * is what fm1-base's device/res.c verifies against this build's length and CRC-32, so the directory adds no second
 * check of its own; the entries' fields and what they address are Phase 2's.
 *
 *   off  0  u32 magic      'HBS1'
 *   off  4  u16 version    HBS_VERSION (2)
 *   off  6  u16 count      entries, 0 when the region holds none
 *   off  8  u32 len        the directory's own bytes: HBS_HEAD + HBS_ENT * count, never the payload's
 *   off 12  u32 reserved   0
 *   off 16  count x { HBS_ENT B }  an entry (the 4-byte fields are 4-aligned: 16 + 24 * i is)
 *     off 0 u16 identity   the record's own: 1 is the builtin piano's (instr_builtin), 2.. the sets', 0 the tables'
 *     off 2 u8  family     HYB_FAM_KEYS or HYB_FAM_HELD (hyb_parse checks it again), or HBS_FAM_WT for the tables
 *     off 3 u8  flags      0: a reader ignores it, never refuses on it
 *     off 4 u32 rec_off    the HYB1 record, from the payload's first byte, 4-aligned
 *     off 8 u32 rec_len    its bytes
 *     off 12 u32 adp_off   the attack stream's IMA bytes: (n + 1) / 2 of them
 *     off 16 u32 n         the stream's samples; its checkpoints (n + 127) / 128, derived, never stored
 *     off 20 u32 ck_off    those checkpoints, 4-aligned
 *   The tables' entry (HBS_FAM_WT, identity 0): rec_off and rec_len address the frames wavetables' HBS_WT_BYTES bytes
 *   (WT's order, int8), 4-aligned; adp_off, n and ck_off are 0.
 *   The font's entry (HBS_FAM_FONT, identity 0, after the tables'): rec_off and rec_len address the bold
 *   and the two big faces, one after the other (loom_font.h LFONT_BIG_LEN bytes), 4-aligned; adp_off, n and ck_off are 0.
 *   The presets' entry (HBS_FAM_PRESETS, identity 0, after the font's): rec_off and rec_len address the factory presets,
 *   packed (presets_meta.h PRESETS_LEN, their CRC PRESETS_CRC; app/presets.c), 4-aligned; adp_off, n and ck_off are 0.
 *   The guitar pick entry (HBS_FAM_PICK, identity 0, after the presets') addresses four ticks and four scrapes,
 *   signed 8-bit PCM, 4-aligned. adp_off, n and ck_off are 0.
 *   The glottal table's entry (HBS_FAM_VOX, identity 0, after the pick entry): rec_off and rec_len address VOX's Q15
 *   glottal table (vox_tab.h VOX_GLOT_BYTES, its levels' bytes, little-endian), 4-aligned; adp_off, n and ck_off are
 *   0.
 *
 * The payload is read in place through plat_res at APP_RES_BASE + 32 (the platform's own header is not ours), so
 * these offsets are the payload's first bytes. The sets follow the table; instr_find addresses one, hyb_parse is the
 * judge of what it addresses (dsp/hybrid.c). */
#pragma once
#include <stdint.h>

#define HBS_VERSION 2u          /* 2: the builtin piano's entry (identity 1) and the tables' (family HBS_FAM_WT) */
#define HBS_MAGIC 0x31534248u   /* "HBS1" */
#define HBS_HEAD 16u            /* the header */
#define HBS_ENT 24u             /* an entry: identity, family, flags and five u32s */
#define HBS_FAM_WT 3u           /* the family of the tables' entry (HYB_FAM_KEYS is 1, HYB_FAM_HELD 2) */
#define HBS_FAM_FONT 4u         /* the bold and the two big faces (tools/gen_font.py REGION, gen_instruments.py --font;
                                 * upstream LOOM 4dbbc8f1's LFL1): identity 0, rec_off/rec_len its bytes; a build that
                                 * does not know the family never asks for it */
#define HBS_FAM_PRESETS 5u      /* the factory presets, packed (tools/gen_presets.py --region, gen_instruments.py --presets):
                                 * identity 0, rec_off/rec_len the pack's bytes. Every build asks for its own length and
                                 * CRC, so one that kept them as plain preset_t takes no pack and the other way round */
#define HBS_FAM_VOX 6u          /* the glottal table's bytes (tools/gen_vox.py --region, gen_instruments.py --vox):
                                 * identity 0, rec_off/rec_len the Q15 int16 levels (vox_tab.h VOX_GLOT_BYTES) */
#define HBS_FAM_PICK 7u         /* the guitars' shared pick.pcm (gen_instruments.py --pick) */
#define HBS_PICK_BYTES 3328u
#define HBS_WT_BYTES 36864u     /* the tables' bytes: WT_NTABLE * WT_NFRAME * WT_FRAME (a literal: no generated header here;
                                 * tests/host/instr_test.c and tools/gen_instruments.py hold it to the tables) */
#define HBS_VOX_BYTES 5390u     /* the glottal table's bytes: 2,695 Q15 int16 (a literal: no generated header here;
                                 * tests/host/vox_test.c and tools/gen_vox.py hold it to the table) */

/* 1 when the region holds a directory this build reads: one whose header parses and whose table fits inside the
 * payload the platform vouches for. 0 for no region, another build's, a torn or short one, a newer version. */
int instr_ok(void);
/* the directory's entries: 0 when it holds none, or when there is no directory to read (instr_ok 0). Safe in either
 * order: it makes the same checks, so a caller never has to ask first. */
int instr_count(void);

/* the set `identity` addresses, in hyb_bank_hook's shape (dsp/hybrid.h): the record's bytes, its length, its IMA
 * stream, its checkpoints and the stream's samples -- or 0 (no region, no such entry, an entry whose fields run
 * outside the payload). Identity 1 is answered 0 at once: the builtin is never shadowed by the region. Offsets are
 * checked against the payload's length; what the record says about itself is hyb_parse's to refuse. */
const uint8_t *instr_find(int identity, uint32_t *len, const uint8_t **adp, const uint32_t **ck, uint32_t *n);
/* the builtin piano's entry (identity 1), in instr_find's shape and with its bounds checks, or 0 when the region has none:
 * hyb_bank_hook's builtin twin. instr_find never answers identity 1: that is what keeps a piano note off the render path's
 * shared expansion. */
const uint8_t *instr_builtin(uint32_t *len, const uint8_t **adp, const uint32_t **ck, uint32_t *n);
/* the frames wavetables, in place (HBS_WT_BYTES int8s in WT's order), or 0 unless the region holds an HBS_FAM_WT entry of
 * exactly that many bytes, 4-aligned and inside the payload. instr_find never answers that entry. */
const int8_t *instr_wavetables(void);
/* The complete guitar pick bank in place, or 0 for clean attacks. */
const int8_t *instr_pick(void);
/* the bold and the two big faces in place (app/gfx_loom.c loom_bigface), or 0 unless the region holds an HBS_FAM_FONT
 * entry of exactly n bytes inside the payload, wholly in one run */
const uint8_t *instr_bigface(uint32_t n);
/* the factory presets' pack in place (app/presets.c presets_find), or 0 unless the region holds an HBS_FAM_PRESETS
 * entry of exactly n bytes, wholly in one run, whose CRC-32 (zlib's) is crc: this build's own, checked once a call */
const uint8_t *instr_presets(uint32_t n, uint32_t crc);
/* the glottal table in place (HBS_VOX_BYTES of Q15 int16, little-endian: app/dsp/vox.c reads it through synth_vox), or 0
 * unless the region holds an HBS_FAM_VOX entry of exactly that many bytes, 2-aligned and inside the payload. instr_find
 * never answers that entry. */
const int16_t *instr_vox(void);
