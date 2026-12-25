/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal */
/* The backlight against the FM-1's latch (device/bl_pwm.h; plat.h plat_backlight), through the firmware's own state
 * machine with PA2 stubbed: the longest run of dark ticks at a level, the lowest level each TIMER5 rate may run, and
 * the moments a flash window or the radio's start stops the tick in. The driver latches off for good after about
 * 0.5 ms dark, so no rate may sit at a level whose longest dark spell is over 300 us: at 10 kHz level 4 (3 ticks,
 * 300 us); at 5 kHz level 8 (1 tick, 200 us), because level 4's three ticks would be 600 us; at 2 kHz full, one dark
 * tick being 500 us by itself. Round 2026-12-07's review measured 300, 600 and 1,500 us for the unguarded levels, and
 * a dark PA2 left that way by a window after the app asked for full. */
#include <stdio.h>
#include "plat.h"

static int pa2 = -1, writes;                         /* the stubbed pin, and the writes made to it */
#define BL_WRITE(on) do { pa2 = (on); writes++; } while (0)
#include "bl_pwm.h"

static int fails;

static void eq(const char *what, long got, long want)
{
    printf("%-56s %5ld%s\n", what, got, got == want ? "" : "  FAIL");
    fails += got != want;
}

static bl_state_t bl;

static void fresh(void)                              /* as a start is: full, lit, phase 0 (plat.h, plat_fm1.c bl_s) */
{
    bl.level = PLAT_BACKLIGHT_FULL, bl.lit = 1, bl.ph = 0;
    pa2 = -1, writes = 0;
}

static int dark(void)                                /* a tick that leaves PA2 dark, if there is one: 1 if it did */
{
    int i;
    for (i = 0; i < 16; i++) {
        bl_step(&bl);
        if (!pa2)
            return 1;
    }
    return 0;
}

int main(void)
{
    eq("level 4's longest dark run, ticks", bl_dark_run(4), 3);
    eq("level 8's longest dark run, ticks", bl_dark_run(8), 1);
    eq("level 15's longest dark run, ticks", bl_dark_run(15), 1);
    eq("level 16's longest dark run, ticks", bl_dark_run(16), 0);
    eq("level 4 at 10 kHz, us", (long)bl_dark_us(4, 10000), 300);
    eq("level 4 at 5 kHz would be, us", (long)bl_dark_us(4, 5000), 600);
    eq("level 8 at 5 kHz, us", (long)bl_dark_us(8, 5000), 200);
    eq("level 8 at 2 kHz would be, us", (long)bl_dark_us(8, 2000), 500);
    eq("the floor at 10 kHz", (long)bl_floor(10000), 4);
    eq("the floor at 5 kHz", (long)bl_floor(5000), 8);
    eq("the floor at 2 kHz", (long)bl_floor(2000), 16);

    /* the level an app asks for is the nearest the rate allows (seeded away from each answer, so a setter that does
     * nothing fails) */
    fresh();
    bl_set(&bl, 8, 4);
    eq("the seed is dim", bl.level, 8);
    bl_set(&bl, 0, bl_floor(2000));
    eq("level 0 at 2 kHz is the floor", bl.level, 16);
    bl_set(&bl, 0, bl_floor(5000));
    eq("level 0 at 5 kHz is the floor", bl.level, 8);
    bl_set(&bl, 99, bl_floor(5000));
    eq("level 99 is full", bl.level, 16);

    /* the boot's own hold: at full and lit, a flash window writes nothing (lcd_start to lcd_finish) */
    fresh();
    bl_relight(&bl);
    eq("a window at full, lit: writes", writes, 0);
    eq("a window at full, lit: PA2 untouched", pa2, -1);
    bl_step(&bl);                                    /* (the tick at full goes on by the phase, writing nothing) */
    eq("a tick at full: writes", writes, 0);
    eq("a tick at full: the phase moved on", bl.ph, 1);

    /* dimmed: a window lights it, and the tick that resumes drives the phase on (2 lit, 3 dark again) */
    fresh();
    bl_set(&bl, 8, 4);
    eq("dimmed: a dark tick comes", dark(), 1);      /* (phase 1, PA2 dark) */
    eq("dimmed: the dark tick is phase 1", bl.ph, 1);
    bl_relight(&bl);
    eq("dimmed, dark: the window lit it", pa2, 1);
    writes = 0;
    bl_step(&bl);                                    /* (the tick resumes: phase 2, lit at level 8) */
    eq("dimmed: the tick resumes at phase 2", bl.ph, 2);
    eq("dimmed: and writes PA2 lit", writes, 1);
    eq("dimmed: PA2 lit", pa2, 1);
    bl_step(&bl);                                    /* (phase 3: dark again, the PWM's own dark) */
    eq("dimmed: phase 3 drives it dark", pa2, 0);

    /* the level asked for a moment ago has not reached PA2: full while the tick left it dark, then a window */
    fresh();
    bl_set(&bl, 8, 4);
    eq("dimmed: a dark tick comes", dark(), 1);
    bl_set(&bl, PLAT_BACKLIGHT_FULL, 4);             /* (the app asks for full) */
    writes = 0;
    bl_relight(&bl);
    eq("full while dark: the window writes PA2", writes, 1);
    eq("full while dark: lit", pa2, 1);
    bl_step(&bl);
    eq("full after it: the tick writes nothing more", writes, 1);

    /* at 2 kHz nothing dims, so nothing ever leaves PA2 dark (seeded dim: the clamp is what keeps it lit) */
    fresh();
    bl_set(&bl, 8, 4);
    eq("2 kHz: seeded dim", bl.level, 8);
    bl_set(&bl, 0, bl_floor(2000));
    eq("2 kHz: the floor is full", bl.level, 16);
    eq("2 kHz: no dark tick", dark(), 0);
    eq("2 kHz: no write at all (PA2 is the panel's)", writes, 0);
    eq("2 kHz: and never left dark by us", bl.lit, 1);

    printf("backlight floor: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
