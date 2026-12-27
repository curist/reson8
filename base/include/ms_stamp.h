/* SPDX-License-Identifier: MPL-2.0 */
/* A millisecond stamp kept for a later "how long ago" test (plat_ms() and fm1_ms alike): never 0, which stays "not
 * set", and never ahead of the clock -- at most 1 ms old. ms | 1 was 1 ms ahead on an even ms, so a test in that same
 * millisecond, now - stamp >= N unsigned, wrapped and passed at once */
#ifndef MS_STAMP_H
#define MS_STAMP_H
#include <stdint.h>

static inline uint32_t ms_stamp(uint32_t ms) { return (ms - 1u) | 1u; }
#endif
