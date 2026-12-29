/* SPDX-License-Identifier: MPL-2.0 */
/* The factory presets, packed: the resource region's run B holds them all (tools/gen_presets.py pack() has the layout,
 * gen_instruments.py --presets puts them there), taken only whole, this build's length and CRC (instruments.c
 * instr_presets). Without them -- no region, a damaged one or another build's -- each engine's first is built in
 * (presets_fallback.h), a pack of the same kind, at its own index, and every other index is not there: PRESETS steps
 * over the few that are, a new project's band keeps the piano where its preset is missing.
 *
 * A sound is Huffman-coded (gap, value) pairs against its group's template, after upstream LOOM's preset_sound
 * (a7b5f554); an engine, an h1 instrument and the roles are read in place, so a walk over the presets unpacks none. All
 * of it is copied out, never pointed to, so nothing a caller holds changes at the next read. The main loop's alone (pk
 * remembers where the last read was): no interrupt and no second-core job reads a preset.
 *
 * Every byte comes through pk_byte, 0 past the end, and every loop ends by its own count, so bytes that are no pack give
 * a wrong sound at worst, never a read or a write outside. Part of the unity build. */
#include "instruments.h"
#include "dsp/synth.h"
#include "presets_fallback.h"                       /* build/app/gen: PRESETS_CORE */

/* the pack's head, u16s: its groups, then where the roles start, the gaps' code, the values' and the names', and the
 * common sound's bit; a group: u16 first, n, its sounds' bit, its names' bit, u8 engine, u8 instrument */
enum { PS_GROUPS = 0, PS_ROLES = 2, PS_GAPS = 4, PS_VALS = 6, PS_NAMES = 8, PS_BASE = 10, PS_HEAD = 12, PS_GROUP = 10 };

static struct {
    const uint8_t *b;                   /* the pack */
    uint32_t len;
    uint16_t first, n;                  /* the group the last preset looked for is in: its presets (n 0: none yet), */
    uint16_t roles, sounds, names;      /* where its roles start, and the bits where its sounds and its names do; */
    uint8_t eg, inst;                   /* its engine, and on h1 its instrument */
    uint16_t name_k, name_bit;          /* the next name to unpack in order, and its bit: a list's names run on */
} pk;

static uint32_t pk_byte(uint32_t at) { return at < pk.len ? pk.b[at] : 0u; }
static uint16_t pk_u16(uint32_t at) { return (uint16_t)(pk_byte(at) | pk_byte(at + 1u) << 8); }

void presets_find(void)
{
    memset(&pk, 0, sizeof pk);
    pk.b = instr_presets(PRESETS_LEN, PRESETS_CRC);
    pk.len = PRESETS_LEN;
    if (!pk.b) {
        pk.b = PRESETS_CORE;
        pk.len = sizeof PRESETS_CORE;
    }
}
static int pk_find(int k)                           /* preset k's group into pk: 0 when this build does not have it */
{
    uint32_t g = PS_HEAD, roles;
    if ((uint32_t)(k - pk.first) < pk.n)
        return 1;
    roles = pk_u16(PS_ROLES);
    for (uint32_t i = pk_u16(PS_GROUPS); i; i--, g += PS_GROUP) {
        const uint16_t first = pk_u16(g), n = pk_u16(g + 2u);
        if ((uint32_t)(k - first) < n) {
            pk.first = pk.name_k = first;
            pk.n = n;
            pk.roles = (uint16_t)roles;
            pk.sounds = pk_u16(g + 4u);
            pk.names = pk.name_bit = pk_u16(g + 6u);
            pk.eg = (uint8_t)pk_byte(g + 8u);
            pk.inst = (uint8_t)pk_byte(g + 9u);
            return 1;
        }
        roles += n;
    }
    return 0;
}
static uint32_t pk_sym(uint32_t table, uint16_t *bit)   /* the next symbol of a canonical Huffman code; 0 for no code */
{
    const uint8_t *const b = pk.b;                  /* (pk_byte's bound kept here, in line: this runs a bit at a time) */
    const uint32_t end = pk.len, tab = pk_u16(table), longest = pk_byte(tab);
    uint32_t code = 0, first = 0, at = tab + 1u + longest, in = *bit;
    for (uint32_t c = tab + 1u; c <= tab + longest; c++, in++) {
        const uint32_t n = c < end ? b[c] : 0u;
        code = code << 1 | (in >> 3 < end ? (uint32_t)b[in >> 3] >> (in & 7u) & 1u : 0u);
        if (code - first < n) {
            *bit = (uint16_t)(in + 1u);
            return pk_byte(at + code - first);
        }
        at += n;
        first = (first + n) << 1;
    }
    *bit = (uint16_t)in;
    return 0;
}
static void pk_pairs(uint16_t *bit, uint8_t *par)   /* one sound's pairs laid over par (0: passed over) */
{
    for (uint32_t i = pk_sym(PS_GAPS, bit); i < NTP_SOUND; i += 1u + pk_sym(PS_GAPS, bit)) {
        const uint32_t v = pk_sym(PS_VALS, bit);
        if (par)
            par[i] = (uint8_t)v;
    }
}

int preset_eg(int k) { return pk_find(k) ? pk.eg : -1; }
int preset_inst(int k) { return pk_find(k) ? pk.inst : 0; }
int preset_roles(int k) { return pk_find(k) ? (int)pk_byte(pk.roles + (uint32_t)(k - pk.first)) : 0; }
char *preset_text(int k, char *name)
{
    memset(name, 0, PRESET_NAME);
    if (!pk_find(k))
        return name;
    if (k < pk.name_k) {
        pk.name_k = pk.first;
        pk.name_bit = pk.names;
    }
    for (int more = 1; more; pk.name_k++) {         /* (the names before it in its group on the way, from the last one) */
        uint32_t c = 1;
        more = pk.name_k < k;
        for (uint32_t i = 0; c && i < PRESET_NAME; i++) {
            c = pk_sym(PS_NAMES, &pk.name_bit);
            if (!more && i < PRESET_NAME - 1u)
                name[i] = (char)c;
        }
    }
    return name;
}
int preset_get(int k, preset_t *p)
{
    uint16_t bit = pk_u16(PS_BASE);
    memset(p, 0, sizeof *p);
    if (!pk_find(k))
        return 0;
    pk_pairs(&bit, p->par);                         /* the common sound, the group's template, the presets before it */
    bit = pk.sounds;
    pk_pairs(&bit, p->par);
    for (int i = pk.first; i < k; i++)
        pk_pairs(&bit, 0);
    pk_pairs(&bit, p->par);
    preset_text(k, p->name);
    p->roles = (uint8_t)preset_roles(k);
    return 1;
}
int preset_first(int engine)
{
    for (uint32_t i = pk_u16(PS_GROUPS), g = PS_HEAD; i; i--, g += PS_GROUP)
        if ((int)pk_byte(g + 8u) == engine)
            return pk_u16(g);
    return -1;
}
