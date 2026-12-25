/* SPDX-License-Identifier: MPL-2.0 */
/* The division list: every note length the delay's time and the arp's rate name, once. An entry is its period in
 * sixteenths as num / den (a dotted note 3/2 of its plain one, a triplet 2/3), the note and mark of its name ("1/"
 * note, then T, D or none), and the name itself. The delay's eleven come first, in the delay's own order (fx.c's
 * DL_DIV takes exactly those); the two the arp adds follow them. The arp reads the list through ARP_ORDER, its own
 * order, which is upstream LOOM's: the slowest, 1/4D, first. A speed saved is its position in ARP_ORDER.
 * Includes stdint.h alone, so seq.c, fx.c and synth.c all read it and no one of them needs another's file. */
#pragma once
#include <stdint.h>

/* the delay's divisions: 1/32, 1/16T, 1/32D, 1/16, 1/8T, 1/16D, 1/8, 1/4T, 1/8D, 1/4, 1/4D */
#define DIVS_DELAY(X)                                                                                                \
    X(DIV_32, 1, 2, 32, 0, "1/32") X(DIV_16T, 2, 3, 16, 'T', "1/16T") X(DIV_32D, 3, 4, 32, 'D', "1/32D")             \
    X(DIV_16, 1, 1, 16, 0, "1/16") X(DIV_8T, 4, 3, 8, 'T', "1/8T") X(DIV_16D, 3, 2, 16, 'D', "1/16D")                \
    X(DIV_8, 2, 1, 8, 0, "1/8") X(DIV_4T, 8, 3, 4, 'T', "1/4T") X(DIV_8D, 3, 1, 8, 'D', "1/8D")                      \
    X(DIV_4, 4, 1, 4, 0, "1/4") X(DIV_4D, 6, 1, 4, 'D', "1/4D")
/* the two the delay has no knob for */
#define DIVS_EXTRA(X) X(DIV_32T, 1, 3, 32, 'T', "1/32T") X(DIV_64, 1, 4, 64, 0, "1/64")

#define DIV_ID(id, num, den, note, mark, name) id,
#define DIV_NUMV(id, num, den, note, mark, name) num,
#define DIV_DENV(id, num, den, note, mark, name) den,
#define DIV_NOTEV(id, num, den, note, mark, name) note,
#define DIV_MARKV(id, num, den, note, mark, name) mark,
enum { DIVS_DELAY(DIV_ID) DIVS_EXTRA(DIV_ID) DIV_N };                     /* 13 */
__attribute__((unused)) static const uint8_t DIV_NUM[DIV_N] = {DIVS_DELAY(DIV_NUMV) DIVS_EXTRA(DIV_NUMV)};
__attribute__((unused)) static const uint8_t DIV_DEN[DIV_N] = {DIVS_DELAY(DIV_DENV) DIVS_EXTRA(DIV_DENV)};
__attribute__((unused)) static const uint8_t DIV_NOTE[DIV_N] = {DIVS_DELAY(DIV_NOTEV) DIVS_EXTRA(DIV_NOTEV)};
__attribute__((unused)) static const char DIV_MARK[DIV_N] = {DIVS_DELAY(DIV_MARKV) DIVS_EXTRA(DIV_MARKV)};

/* the arp's rate, slowest first (upstream's order): its division and its name, which is written here because the
 * preprocessor cannot turn an id into its entry's string */
#define ARP_ORDER(Y)                                                                                                 \
    Y(DIV_4D, "1/4D") Y(DIV_4, "1/4") Y(DIV_8D, "1/8D") Y(DIV_4T, "1/4T") Y(DIV_8, "1/8") Y(DIV_16D, "1/16D")        \
    Y(DIV_8T, "1/8T") Y(DIV_16, "1/16") Y(DIV_16T, "1/16T") Y(DIV_32, "1/32") Y(DIV_32T, "1/32T") Y(DIV_64, "1/64")
#define ARP_IDX(id, name) id,
#define ARP_CNT(id, name) +1
#define ARP_NAME(id, name) name,
enum { DIV_NARP = 0 ARP_ORDER(ARP_CNT) };                                 /* 12 */
__attribute__((unused)) static const uint8_t ARP_DIV[DIV_NARP] = {ARP_ORDER(ARP_IDX)};
#define ARPSPD_NAMES {ARP_ORDER(ARP_NAME)}
