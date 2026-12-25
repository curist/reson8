/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal */
/* The backlight's PWM (plat.h plat_backlight, plat_fm1.c bl_tick) and the rule its levels must keep: PA2 lit on `level`
 * of every 16 ticks of TIMER5, the ticks taken in bit-reversed order so the lit ones are spread as evenly as can be.
 *
 * What matters to the FM-1's driver is the longest run of dark ticks: it latches the backlight off for good once PA2
 * stays dark for over about half a millisecond (level 2's 0.7 ms gaps did, on the user's unit, 2026-12-06), and only a
 * power-off brings it back - not a restart, not a panel init. The run depends on the level and on TIMER5's rate, which
 * this base sets at 10, 5 or 2 kHz (unity.c FM1B_T5_HZ), so the lowest level a build may take comes from the rate: 4 at
 * 10 kHz (3 dark ticks, 300 us), 8 at 5 kHz (1 tick, 200 us: level 4 would be 600 us), and full at 2 kHz (one dark tick
 * is 500 us by itself). Upstream's constant 4 assumed the 10 kHz tick (round 2026-12-07's review).
 *
 * The state machine is here, not in plat_fm1.c, so tests/backlight_floor_test.c drives the firmware's own code with
 * BL_WRITE stubbed: the levels, the tick, and the window a flash erase stops the tick in. */
#ifndef FM1_BL_PWM_H
#define FM1_BL_PWM_H
#include <stdint.h>
#include "plat.h"

/* the phases in the order the tick visits them (0 8 4 12 2 10 ...): phase n is lit while bl_rev16[n] < level */
static const uint8_t bl_rev16[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};

/* the longest run of dark ticks at a level, in ticks (0 at full, and 16 at 0) */
static inline int bl_dark_run(int level)
{
    int ph, run = 0, longest = 0;
    for (ph = 0; ph < 32; ph++) {                     /* (16 twice: a run across the wrap is one run) */
        if ((int)bl_rev16[ph & 15] < level)
            run = 0;
        else if (++run > longest)
            longest = run;
    }
    return longest > 16 ? 16 : longest;
}

/* the longest dark spell at a level and tick rate, us */
static inline uint32_t bl_dark_us(int level, uint32_t hz) { return (uint32_t)bl_dark_run(level) * 1000000u / hz; }

/* a dark spell over this is a gamble on the driver's ~0.5 ms: 300 us leaves room for the tick's own lateness */
#define BL_DARK_OK_US 300u

/* the lowest level a tick rate may run: the first one whose dark spell is within BL_DARK_OK_US, full if none is */
static inline int bl_floor(uint32_t hz)
{
    int lv;
    for (lv = (int)PLAT_BACKLIGHT_MIN; lv < (int)PLAT_BACKLIGHT_FULL; lv++)
        if (bl_dark_us(lv, hz) <= BL_DARK_OK_US)
            return lv;
    return (int)PLAT_BACKLIGHT_FULL;
}

/* what the app and the tick share: the level asked for (clamped to the floor), whether PA2 is lit as this code last
 * left it, and the phase the tick is at. The two IRQ-free writes of level and lit are the tick's too, so volatile */
typedef struct {
    volatile uint8_t level, lit, ph;
} bl_state_t;

/* PA2, as the platform switches the backlight (plat_fm1.c fm1_lcd_backlight): a test defines its own */
#ifndef BL_WRITE
#define BL_WRITE(on) fm1_lcd_backlight(on)
#endif

static inline void bl_set(bl_state_t *s, uint32_t level, int floor_)
{
    s->level = (uint8_t)(level > PLAT_BACKLIGHT_FULL ? PLAT_BACKLIGHT_FULL
                         : level < (uint32_t)floor_ ? (uint32_t)floor_ : level);
}

/* the tick's step (TIMER5's ISR): the phase advances and PA2 follows - every tick while dimmed (a flash window may have
 * lit it), and at full only if the pin is dark (it is, until the panel's init or a relight lights it) */
static inline void bl_step(bl_state_t *s)
{
    uint32_t lv = s->level, want, ph = ((uint32_t)s->ph + 1u) & 15u;
    s->ph = (uint8_t)ph;
    want = bl_rev16[ph] < lv;
    if (lv < PLAT_BACKLIGHT_FULL || !s->lit) {
        BL_WRITE(want);
        s->lit = (uint8_t)want;
    }
}

/* PA2 lit while the tick that dims it has stopped (a flash window, unity.c FM1_FLASH_ENTER; the radio's start,
 * radio.c): while the app has dimmed it, and whenever the tick last left it dark - a level asked for a moment ago has
 * not reached PA2 yet, and the window's own length is a dark spell to the driver. At full, with it lit, nothing is
 * written, and that is what the boot relies on: lcd_start holds the backlight off until lcd_finish, and a store check's
 * flash window runs between them (2026-12-07). */
static inline void bl_relight(bl_state_t *s)
{
    if (s->level < PLAT_BACKLIGHT_FULL || !s->lit) {
        BL_WRITE(1);
        s->lit = 1;
    }
}

/* the platform's relight, for the hooks that are not this file's (FM1_FLASH_ENTER, radio.c) */
void plat_backlight_relight(void);

#endif
