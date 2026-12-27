/* SPDX-License-Identifier: MPL-2.0 */
/* The flash window read in quad I/O (EBh: the address on four wires) in place of the boot loader's quad output (6Bh: the
 * address on one). A cache miss at a scattered address costs about 80 cycles less; line after line it is the same. EBh's
 * continuous form is never used: the flash driver does not handle it, and a reset could leave the part in it.
 *
 * The mode is SFC_CON's command (bits 8-11) and dummy clocks (16-19); the words are the AC79 SDK's (4_1_0_0 and 4_1_1_0).
 * fl_enter / fl_exit put back whatever mode they find, and the boot loader writes 6Bh at every start.
 *
 * fq_on_ram: 254 lines over the whole window summed in 6Bh, the mode changed, the same lines read again from the part and
 * its ID asked; anything different and 6Bh is back before any code runs from the window. Interrupts off, core 1 idle.
 * Include after fm1_flash.h. */
#pragma once
#include "fm1_flash.h"

#define FQ_MASK 0x000F0F81u                        /* dummy clocks, command, on */
#define FQ_OUT  0x00080381u                        /* 6Bh */
#define FQ_IO   0x00060581u                        /* EBh */
#define FQ_FIRST 0x4000u                           /* (fm1_xip.h: the window's first offset) */
#define FQ_LINES 254u
#define FQ_STEP  0xFE0u                            /* (a line's multiple, no power of two: every cache set, every address bit) */
#ifndef FQ_READ
#define FQ_READ(a) (*(const volatile uint32_t *)(uintptr_t)(a))
#endif
_Static_assert(FQ_FIRST + (FQ_LINES - 1u) * FQ_STEP + 32u <= FM1_FLASH_XIP_SIZE, "the lines are in the window");
enum { FQ_ON = 1, FQ_DIFFERS = 2, FQ_ID = 3, FQ_MODE = 4 };   /* on; or 6Bh, as: a line read wrong, the ID did, not 6Bh before */

RAMINL uint32_t fq_sum(void)
{
    uint32_t i, k, s = 0x811C9DC5u;
    for (i = 0; i < FQ_LINES; i++) {
        fl_inval(FQ_FIRST + i * FQ_STEP, 32u);
        for (k = 0; k < 32u; k += 4u)
            s = (s << 5 | s >> 27) ^ FQ_READ(FL_XIP(FQ_FIRST + i * FQ_STEP) + k);
    }
    return s;
}
/* The read, the switch and the read again are turns of one loop: RAM code may not call, so each use of fq_sum, fl_enter and
 * fl_exit is a copy of it (968 B when each step was written out) */
static RAMFN __attribute__((minsize)) int fq_on_ram(uint32_t jedec)
{
    fl_saved_t s;
    uint32_t want = 0, got, id, i;
    int rc = FQ_ON, turn;
    if ((SFC_CON & FQ_MASK) != FQ_OUT || !fm1_flash_access_ok())
        return FQ_MODE;
    for (turn = 0;; turn++) {                      /* 0: in 6Bh, 1: in EBh, 2: back in 6Bh */
        got = fq_sum();
        if (rc != FQ_ON)
            return rc;                             /* (the lines read wrong have left the data cache) */
        if (!turn)
            want = got;
        else if (got != want)
            rc = FQ_DIFFERS;
        if (fl_enter(&s))
            return FQ_MODE;                        /* (not reached: the gate was open above) */
        if (turn) {
            fl_cs(0); fl_tx(0x9F);
            for (id = 0, i = 0; i < 3u; i++)
                id = id << 8 | fl_rx();
            fl_cs(1);
            if (id != jedec) {                     /* (the part took the command for an address: FFh ends that) */
                fl_cs(0); fl_tx(0xFF); fl_cs(1);
                rc = FQ_ID;
            }
        }
        s.sfc_con = (s.sfc_con & ~FQ_MASK) | (rc == FQ_ON ? FQ_IO : FQ_OUT);
        fl_exit(&s);
        if (turn && rc == FQ_ON)
            return rc;
    }
}
