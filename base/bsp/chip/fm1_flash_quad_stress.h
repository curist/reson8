/* SPDX-License-Identifier: MPL-2.0 */
/* The flash read mode's stress hooks (FM1B_FLASH_QUAD_TEST=1: a test build, app/samples.c PROF part 14,
 * tools/flash_quad_stress.py). Main loop only, while the sound plays. */
#pragma once
#define FQ_SECTOR 4096u
static uint32_t fq_shadow[FQ_SECTOR / 4u], fq_rng = 1u;
static uint32_t fq_rand(void) { fq_rng ^= fq_rng << 13, fq_rng ^= fq_rng >> 17, fq_rng ^= fq_rng << 5; return fq_rng; }

RAMINL int fq_word(uint32_t w)                     /* the window off and on again with this command and its clocks */
{
    fl_saved_t s;
    int rc = fl_enter(&s);
    if (rc)
        return rc;
    s.sfc_con = (s.sfc_con & ~FQ_MASK) | w;
    fl_exit(&s);
    return 0;
}
static RAMFN int fq_set_ram(uint32_t w) { return fq_word(w); }
/* a sector copied in 6Bh, the mode as it was after */
static RAMFN int fq_copy_ram(uint32_t off, uint32_t *to)
{
    const uint32_t was = SFC_CON & FQ_MASK;
    uint32_t i;
    if (fq_word(FQ_OUT))
        return -1;
    fl_inval(off, FQ_SECTOR);
    for (i = 0; i < FQ_SECTOR / 4u; i++)
        to[i] = FQ_READ(FL_XIP(off) + 4u * i);
    fl_inval(off, FQ_SECTOR);
    return fq_word(was);
}
/* the control: the start's lines read in EBh a clock short, from RAM, and the mode put back. 1: the check tells */
static RAMFN uint32_t fq_control_ram(void)
{
    const uint32_t was = SFC_CON & FQ_MASK, want = fq_sum();
    uint32_t got;
    if (fq_word(0x00050581u))
        return 0;
    got = fq_sum();
    if (fq_word(was))
        return 0;
    return got != want && fq_sum() == want;
}
static RAMFN void fq_hang_ram(void)                 /* the window off, for good: the watchdog's */
{
    fl_saved_t s;
    (void)fl_enter(&s);
    for (;;)
        fl_csync();
}
static int fq_set(uint32_t w)
{
    uint32_t f = irq_save();
    int rc;
    FM1_FLASH_ENTER();
    rc = FL_FAR(fq_set_ram)(w);
    irq_restore(f);
    return rc;
}
static uint32_t fq_reads(uint32_t *v, uint32_t flip) /* v: bytes compared, wrong, the first: offset, want, got */
{
    uint32_t s, r, f, off, at, n, i, k, got, want;
    for (s = 0; s < 8u; s++) {
        off = FQ_FIRST + fq_rand() % ((FM1_FLASH_XIP_SIZE - FQ_FIRST) / FQ_SECTOR) * FQ_SECTOR;
        f = irq_save();
        FM1_FLASH_ENTER();
        i = (uint32_t)FL_FAR(fq_copy_ram)(off, fq_shadow);
        irq_restore(f);
        if (i) {
            v[1]++;
            return 5;
        }
        if (flip)                                   /* (the control: one bit of the copy) */
            fq_shadow[fq_rand() % (FQ_SECTOR / 4u)] ^= 1u << (fq_rand() & 31u);
        for (r = 0; r < 256u; r++) {
            const uint32_t x = fq_rand(), size = 1u << (x >> 28) % 3u;
            at = (x & (FQ_SECTOR - 1u)) & ~(size - 1u);
            n = 1u + (x >> 12 & 255u);
            if (at + n * size > FQ_SECTOR)
                n = (FQ_SECTOR - at) / size;
            f = irq_save();
            fl_inval(off + at, n * size);
            if (x & 1u << 24)                       /* (another place first: the address lines all move) */
                (void)*(const volatile uint8_t *)(uintptr_t)FL_XIP(FQ_FIRST + fq_rand() % (FM1_FLASH_XIP_SIZE - FQ_FIRST));
            for (i = 0; i < n; i++) {
                k = x & 1u << 25 ? n - 1u - i : i;  /* (forwards, or back) */
                k = at + k * size;
                if (size == 4u)
                    got = *(const volatile uint32_t *)(uintptr_t)FL_XIP(off + k), want = fq_shadow[k / 4u];
                else if (size == 2u)
                    got = *(const volatile uint16_t *)(uintptr_t)FL_XIP(off + k), want = ((const uint16_t *)fq_shadow)[k / 2u];
                else
                    got = *(const volatile uint8_t *)(uintptr_t)FL_XIP(off + k), want = ((const uint8_t *)fq_shadow)[k];
                if (got != want && !v[1]++)
                    v[2] = off + k, v[3] = want, v[4] = got;
            }
            irq_restore(f);
            v[0] += n * size;
        }
        fm1_wdt_feed();
    }
    return 5;
}
/* op 0 6Bh, 1 EBh, 2 as it is: v SFC_CON, the ID, fq_state, barred, the reset's cause; 3 reads (arg: a seed, 0 goes on);
 * 4 arg x 8 changes of mode, 6Bh and EBh in turn, EBh last; 5 a fault, arg 1 a jump to nowhere, 2 a hang, 3 a hang with
 * the window off, 4 a restart, the bar lifted (key 5Ah); 6 the control: a wrong clock seen. 3 with key 1: a flipped bit in each copy */
uint32_t plat_flash_quad_test(uint32_t op, uint32_t arg, uint32_t key, uint32_t *v)
{
    uint32_t i;
    for (i = 0; i < 5u; i++)
        v[i] = 0;
    if (op == 3u) {
        if (arg)
            fq_rng = arg * 2654435761u | 1u;
        return fq_reads(v, key == 1u);
    }
    if (op == 6u) {
        i = irq_save();
        FM1_FLASH_ENTER();
        v[0] = FL_FAR(fq_control_ram)();
        irq_restore(i);
        return 5;
    }
    if (op == 5u && key == 0x5Au) {
        if (arg == 1u)
            ((void (*)(void))(uintptr_t)0x01E00000u)();
        if (arg == 2u || arg == 3u) {
            (void)irq_save();
            FM1_FLASH_ENTER();
            if (arg == 3u)
                FL_FAR(fq_hang_ram)();
            for (;;)
                ;
        }
        if (arg == 4u) {                            /* (meant, as plat_restart: not a failed start; the bar lifted) */
            bootguard.pending = 0, fq_ni.barred = 0;
            fm1_reboot();
        }
    }
    if (op == 4u)
        for (i = 0; i < arg * 8u; i++)
            v[2] += (uint32_t)(fq_set(i & 1u ? FQ_IO : FQ_OUT) != 0);
    else if (op < 2u)
        (void)fq_set(op ? FQ_IO : FQ_OUT);
    i = v[2];
    v[0] = SFC_CON;
    {
        const uint32_t f = irq_save();
        FM1_FLASH_ENTER();
        v[1] = FL_FAR(fl_jedec_ram)();
        irq_restore(f);
    }
    v[2] = op == 4u ? i : fq_state, v[3] = fq_ni.barred, v[4] = fm1_boot.p3_rst;
    return 5;
}
