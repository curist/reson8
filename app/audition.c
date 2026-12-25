/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal */
/* The audition: a project sent over USB-MIDI (samples.c's AUD_BEGIN, AUD_DATA, AUD_END) and opened from RAM, as a
 * project with no slot (project.c project_take_*): the store is never written, so no backup, restore or question is
 * needed (docs/superpowers/specs/2026-12-06-audition-design.md). Object 0 is gathered in proj_stage and taken when
 * whole; the arena's objects go to project_take_arena frame by frame, in order. From there on the player's project is
 * gone from RAM: any failure opens its slot again from the store, as PROJECTS' slot row does (open_slot, no touch).
 * Part of the app's unity build, after samples.c. */
#define AUD_TIMEOUT_MS 3000u                    /* with no frame from the computer, the audition is given up */
/* AUD_DONE: applied, open with no slot (AUD_END leave comes back) */
enum { AUD_IDLE, AUD_OBJ0, AUD_ARENA, AUD_DONE, AUD_HELD };   /* (AUD_HELD: failed while the store was held) */
static struct {
    uint32_t len0, crc0, len1, crc1;            /* BEGIN: object 0's length and CRC, the arena's */
    uint32_t got, crc;                          /* the bytes taken of object 0, then of the arena; its CRC so far */
    uint32_t t;                                 /* the last frame's time */
    uint8_t st, taken, slot;                    /* the state; project_take_obj0 has run and the player's project is not
                                                 * back yet; the player's slot, to come back to */
} aud;

/* a backup or restore takes the store (and lends proj_stage): a transfer under way ends there, with no header and no
 * reopening yet (the store streams). With the player's project already gone it is a failed one: AUD_HELD, which the
 * release answers by opening the remembered slot (a backup only reads); a restore's end (aud_restored) opens its own.
 * An applied project (AUD_DONE) stays as it is */
static void aud_held(void)
{
    if (aud.st == AUD_OBJ0 || aud.st == AUD_ARENA)
        aud.st = aud.taken ? AUD_HELD : AUD_IDLE;
}
static void aud_restored(void)
{
    if (aud.taken && proj_slot == PROJ_NOSLOT)
        proj_slot = aud.slot;                    /* (the reload opens proj_slot) */
    aud.taken = 0;
    aud.st = AUD_IDLE;
}
static __attribute__((noinline)) void aud_back(void)   /* the player's project again, from its slot */
{
    project_device_put();                        /* (the FM-1's own settings, noted before it was taken) */
    open_slot(aud.slot, 0);
    aud.taken = 0;
}
static __attribute__((noinline)) int aud_fail(int rc)   /* ends it; the player's project, once gone, comes back */
{
    aud.st = AUD_IDLE;
    if (aud.taken) {
        aud_back();
        say_no_bb(S_AUDITION, S_FAILED);
    }
    return rc;
}
static void aud_released(void)                   /* the store is free again */
{
    if (aud.st == AUD_HELD) {
        aud.st = AUD_OBJ0;                       /* (aud_fail ends a transfer: this was one) */
        aud_fail(0);
    }
}
void aud_tick(void)
{
    if ((aud.st == AUD_OBJ0 || aud.st == AUD_ARENA) && plat_ms() - aud.t > AUD_TIMEOUT_MS)
        aud_fail(0);
}
static uint32_t aud_num(const uint8_t *a)        /* five groups of seven bits, the lowest first */
{
    return (uint32_t)a[0] | (uint32_t)a[1] << 7 | (uint32_t)a[2] << 14 | (uint32_t)a[3] << 21 | (uint32_t)a[4] << 28;
}
static int aud_begin(const uint8_t *a, uint32_t na)
{
    if (aud.st == AUD_OBJ0 || aud.st == AUD_ARENA)
        aud_fail(0);                             /* (a new one while one runs: the first is given up) */
    aud.st = AUD_IDLE;
    aud.taken = 0;
    if (na < 20u)
        return 5;
    aud.len0 = aud_num(a), aud.crc0 = aud_num(a + 5), aud.len1 = aud_num(a + 10), aud.crc1 = aud_num(a + 15);
    if (!aud.len0 || aud.len0 > PLAT_STORE_MAX || aud.len1 > NSTREAM * PLAT_STORE_MAX)
        return 6;
    if (playing() || seq.rec)
        return 1;
    if (ui.dirty || proj_slot >= NPROJ)          /* (no slot: nothing to come back to) */
        return 2;
    engine_transport(0);
    engine_panic();
    aud.st = AUD_OBJ0;
    aud.got = 0;
    aud.slot = proj_slot;
    aud.t = plat_ms();
    return 0;
}
static int aud_data(const uint8_t *a, uint32_t na)
{
    uint32_t obj, off, n, i, k;
    uint8_t *d = proj_stage;                     /* (the arena's pieces too: object 0 is taken by then) */
    if (aud.st != AUD_OBJ0 && aud.st != AUD_ARENA)
        return 7;
    if (na < 4u)
        return aud_fail(5);
    obj = a[0], off = (uint32_t)a[1] | (uint32_t)a[2] << 7 | (uint32_t)a[3] << 14;
    a += 4, na -= 4u;
    n = na / 8u * 7u + (na % 8u ? na % 8u - 1u : 0u);   /* (a group: high bits, up to 7 bytes) */
    if (aud.st == AUD_OBJ0 ? obj != 0u || off != aud.got || n > aud.len0 - aud.got
                           : obj != 1u + aud.got / PLAT_STORE_MAX || off != aud.got % PLAT_STORE_MAX ||
                                 n > aud.len1 - aud.got || n > PLAT_STORE_MAX - off)
        return aud_fail(5);
    aud.t = plat_ms();
    if (aud.st == AUD_OBJ0)
        d += aud.got;
    for (i = 0; i < n; i++) {
        k = i % 7u;
        d[i] = (uint8_t)(a[i / 7u * 8u + 1u + k] | (a[i / 7u * 8u] >> k & 1u) << 7);
    }
    if (aud.st == AUD_ARENA) {
        if (project_take_arena(d, n, aud.got == 0u))
            return aud_fail(6);
        aud.crc = ct_crc32_more(aud.crc, d, n);
    }
    aud.got += n;
    if (aud.st == AUD_OBJ0 && aud.got == aud.len0) {
        if (ct_crc32(proj_stage, aud.len0) != aud.crc0)
            return aud_fail(4);                  /* (nothing of the open project has changed) */
        project_device_get();
        aud.taken = 1;                           /* (from here on the open project is the audition's, whole or not) */
        if (project_take_obj0(proj_stage, aud.len0))
            return aud_fail(6);
        aud.st = AUD_ARENA;
        aud.got = aud.crc = 0;
    }
    return 0;
}
static int aud_end(const uint8_t *a, uint32_t na)
{
    if (!na)
        return aud_fail(5);
    if (a[0] == 1u) {                            /* leave: the player's project again */
        if (aud.st != AUD_OBJ0 && aud.st != AUD_ARENA && !(aud.taken && proj_slot == PROJ_NOSLOT))
            return 7;                            /* (nothing to leave, or the player saved it into a slot) */
        aud.st = AUD_IDLE;
        if (aud.taken)
            aud_back();
        return 0;
    }
    if (aud.st != AUD_ARENA)
        return aud.st == AUD_OBJ0 ? aud_fail(5) : 7;
    if (aud.got != aud.len1)
        return aud_fail(5);
    if (aud.crc != aud.crc1)
        return aud_fail(4);
    if (project_take_end())
        return aud_fail(6);
    project_device_put();
    after_load();
    ui.dirty = 1;                                /* (unsaved: a PROJECTS slot row asks, and SAVE asks for a slot) */
    say_bb(S_AUDITION, S_FROM_USB);
    aud.st = AUD_DONE;
    return 0;
}
static int aud_open(void) { return aud.st == AUD_OBJ0 || aud.st == AUD_ARENA; }
static int aud_cmd(uint32_t cmd, const uint8_t *a, uint32_t na)
{
    if (store_held)
        return aud_held(), 3;                    /* (a backup or restore has the store) */
    return cmd == SB_AUD_BEGIN ? aud_begin(a, na) : cmd == SB_AUD_DATA ? aud_data(a, na) : aud_end(a, na);
}
