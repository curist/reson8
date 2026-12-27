/* SPDX-License-Identifier: MPL-2.0 */
/* fm1_flash_quad.h on a model of the part: EBh is kept only if every line and the ID read right, and 6Bh is back otherwise */
#include <stdint.h>
#define FM1_CPU1 1
#include <stdio.h>
#include <stdlib.h>
static uint32_t cfg, core, c1, regs[7], buf, nbuf, bad_line, bad_id, reads_io, ffs;
static uint8_t enc;
static volatile uint32_t *reg32(uint32_t a)
{
    switch (a) {
    case 0x40200u: return &regs[0];
    case 0x11C00u: regs[1] |= 0x8000u; return &regs[1];      /* (always done) */
    case 0x11C08u: {                                         /* 9Fh written, then write and read a byte, three times */
        static const uint32_t ID[3] = {0x85, 0x60, 0x14};
        if (nbuf == 1u && buf == 0xFFu) ffs++;
        buf = nbuf >= 1u && nbuf < 7u ? ID[(nbuf - 1u) / 2u] ^ bad_id : 0;
        nbuf++;
        return &buf;
    }
    case 0x5101Cu: return &regs[2];
    case 0x500C0u: if (nbuf == 1u && buf == 0xFFu) ffs++; nbuf = 0; return &regs[3];
    case 0x500C8u: return &regs[4];
    case 0x1EEE008u: return &regs[5];
    case 0x10804u: return &regs[6];
    default: fprintf(stderr, "register %x\n", a); abort();
    }
}
#define REG32(a) (*reg32(a))
#define FM1_FLASH_REG8(a) enc
#define FM1_FLASH_FLUSHINV(a) ((void)(a))
#define FM1_FLASH_ICFG_READ() cfg
#define FM1_FLASH_ICFG_WRITE(v) (cfg = (v))
#define FM1_FLASH_SYNC() ((void)0)
#define FM1_FLASH_CORE() core
#define FM1_FLASH_C1_CON c1
#define RAMFN __attribute__((noinline))
static uint32_t model_read(uint32_t a)
{
    const uint32_t io = (regs[0] >> 8 & 15u) == 5u;
    reads_io += io;
    if (a < 0x02000000u || a >= 0x020FC000u)                /* outside the window */
        abort();
    return a * 2654435761u ^ (io && bad_line && (a - 0x02000000u) / 0xFE0u == bad_line - 1u ? 0x100u : 0u);
}
#define FQ_READ(a) model_read(a)
#include "fm1_flash_quad.h"
static unsigned fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)
static void reset(uint32_t con)
{
    unsigned i;
    for (i = 0; i < 7u; i++) regs[i] = 0;
    regs[0] = con, regs[5] = 0x4000u, cfg = 0, core = 0, c1 = 0x01000002u;
    bad_line = bad_id = reads_io = nbuf = ffs = 0;
}
int main(void)
{
    uint32_t i;
    reset(0x009803B5u);
    CHECK(fq_on_ram(0x856014u) == FQ_ON);
    CHECK(regs[0] == 0x009605B5u);                          /* every other bit as the boot loader left it */
    CHECK(reads_io == FQ_LINES * 8u && ffs == 0);
    CHECK(fl_jedec_ram() == 0x856014u && regs[0] == 0x009605B5u);   /* the driver keeps the mode */
    CHECK(fq_on_ram(0x856014u) == FQ_MODE && regs[0] == 0x009605B5u);
    for (i = 1; i <= FQ_LINES; i++) {                       /* any one line wrong */
        reset(0x009803B5u);
        bad_line = i;
        CHECK(fq_on_ram(0x856014u) == FQ_DIFFERS && regs[0] == 0x009803B5u);
    }
    reset(0x009803B5u);
    bad_id = 1;
    CHECK(fq_on_ram(0x856014u) == FQ_ID && regs[0] == 0x009803B5u);
    reset(0x009607B5u);                                     /* a continuous mode, or any other: left alone */
    CHECK(fq_on_ram(0x856014u) == FQ_MODE && regs[0] == 0x009607B5u);
    reset(0x009803B5u);
    cfg = 0x300u;                                           /* the interrupts on: refused */
    CHECK(fq_on_ram(0x856014u) == FQ_MODE && regs[0] == 0x009803B5u);
    puts(fails ? "flash quad: FAILED" : "flash quad: ok");
    return fails != 0;
}
