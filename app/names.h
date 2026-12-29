/* SPDX-License-Identifier: MPL-2.0 */
/* The names (the engines', the effects', the pages', a knob's and its values'): packed with the help texts, 2 bytes to
 * point at one and none for those in a table (upstream LOOM's app/names.h, 703c4904 on). tools/gen_cards.py reads every
 * NAMES(table, count, "a", "b", ...), NM(id) and T(id) in app/, puts their texts in the pool (pages/state.c BPE_TEXT)
 * and writes names_at.h: each one's place there.
 *   text_t          (ours) a text to show, packed or plain. It cannot be read, compared with "" or given to code that
 *                   wants a const char *: the compiler stops at each. A function that shows or compares texts takes a
 *                   text_in: a text_t or a const char *, whichever it is given, and reads it through txt()
 *   nm_at(table, i) the i-th name
 *   NM(low_cut)     "low cut" (a '_' for a space; other spellings: gen_cards.py SPELT), as a name_t: a struct's name;
 *                   NM_NONE "-", NM_BLANK "", 0 no text; NM_IS_NONE(n): it is NM_NONE or none, nothing unpacked
 *   NM_CC(74)       "cc 74", a MIDI controller's name: txt() spells it
 *   TXT(n)          a name_t as a text; NAME_OF(t) the name_t of a packed text
 *   T(low_cut)      "low cut" as a text: in place of a plain one, which takes its own bytes and a 4-byte address
 *   PLAIN(s)        a const char * as a text_t (its bytes must stay as long as it is shown)
 *   txt(t, b)       t to read by the character: unpacked into b (TXT_MAX) if it is packed, else t itself; 0: none
 *   txt0(t)         its first letter (0: none, "")
 * NAMES_H: a table of one file's (static) or a header's; NAMES_EXT(table, count): a table defined elsewhere;
 * NAMES_RAM(k): a table of text_t made in RAM, synth.c's NAMES_OWN[k].
 * Unpacking is the main loop's: nothing on the audio path may ask for a text (the simulator stops there).
 * The DSP's own tests (tests/host) and the tools that compile it alone (-DNAMES_PLAIN_C) have no pool: all of it is
 * plain C there, a NM() or T() with its '_'. */
#ifndef APP_NAMES_H
#define APP_NAMES_H
#include <stdint.h>
#ifdef __clang__                                      /* a packed text where a plain one is wanted: each an error */
#pragma clang diagnostic error "-Wincompatible-pointer-types"
#pragma clang diagnostic error "-Wpointer-type-mismatch"
#pragma clang diagnostic error "-Wcompare-distinct-pointer-types"
#pragma clang diagnostic error "-Wint-conversion"
#pragma clang diagnostic error "-Wformat"
#endif
#if __has_include("names_at.h") && !defined(NAMES_PLAIN_C)   /* the app's builds: tools/gen_cards.py ran */
typedef const struct text *text_t;                    /* (struct text is never defined) */
typedef union [[gnu::transparent_union]] { const char *s; text_t t; } text_in;   /* ([[ ]]: plat_host.c defines
                                                       * __attribute__ away) */
#define PLAIN(s) ((text_t)(const void *)(1 ? (s) : (const char *)0))
typedef int16_t name_t;                               /* a text's place in the pool; signed, as the CPU loads 16 bits in */
typedef int16_t names_t;                              /* one short instruction. A table's place (nm_at() alone reads it) */
#ifdef PLAT_WEB                                       /* a packed text's address is its place in the pool: no memory of */
#define TXT_BASE (1u << 31)                           /* the FM-1's or a computer's is there, but the browser's is */
#else
#define TXT_BASE 0u
#endif
#define TXT_AT(at) ((text_t)((at) ? (uintptr_t)TXT_BASE + (uintptr_t)(intptr_t)(int16_t)(at) : (uintptr_t)0))
#include "names_at.h"
#define NM(id) NM_##id
#define NM_IS_NONE(n) ((n) == NM_NONE || !(n))
#define TXT(n) TXT_AT(n)
#define T(id) TXT(NM(id))
#define NAME_OF(t) ((name_t)((uintptr_t)(t) - TXT_BASE))
#define NAMES_RAM0 (-256)                             /* (from here to -1, past every text's place: gen_cards.py TOP) */
#define NM_CC(cc) ((name_t)(-256 + (cc)))
#define NAMES_RAM(k) ((names_t)(NAMES_RAM0 + (k)))
#define NAMES(t, n, ...) _Static_assert(t##_COUNT == (n), #t ": a name for each")   /* (t: a macro of names_at.h) */
#define NAMES_EXT NAMES
#define NAMES_H NAMES
text_t nm_at(names_t t, uint32_t i);
const char *txt(text_in t, char b[static TXT_MAX]);
char txt0(text_in t);
#else
typedef const char *text_t, *text_in, *name_t;
typedef const char *const *names_t;
#define TXT_MAX 1
#define NM(id) #id
#define NM_NONE "-"
#define NM_BLANK ""
#define NM_IS_NONE(n) (!(n) || (n)[0] == '-')
#define NM_CC(cc) ((void)(cc), "cc")
#define PLAIN(s) (s)
#define TXT(n) (n)
#define T(id) #id
#define NAME_OF(t) (t)
#define NAMES_RAM(k) (NAMES_OWN[k])
#define NAMES(t, n, ...) const char *const t[n] = {__VA_ARGS__}
#define NAMES_H(t, n, ...) __attribute__((unused)) static const char *const t[n] = {__VA_ARGS__}
#define NAMES_EXT(t, n) extern const char *const t[n]
static inline text_t nm_at(names_t t, uint32_t i) { return t[i]; }
static inline const char *txt(text_in t, char *b) { (void)b; return t; }
static inline char txt0(text_in t) { return t ? *t : 0; }
#endif
extern const text_t *const NAMES_OWN[];               /* synth.c: its tables made in RAM */
#endif
