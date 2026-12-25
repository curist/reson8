/* SPDX-License-Identifier: MPL-2.0 */
/* The input's say.c: what the header says of an act, the undo guard's mark, a turn's acceleration. A part of ui.c, which says the order. */

static void speak(void);
static void step_rec_start(void);
static void sp_msg(const char *a, const char *b, uint32_t flags);
static uint8_t sp_said;
static uint32_t sp_in_t;

static void say_as(const char *a, const char *b, uint32_t flags)
{
    uint32_t i;
    sp_msg(a, b, flags);
    for (i = 0; i < sizeof ui.msg[0] - 1u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < sizeof ui.msg[1] - 1u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    upcase(ui.msg[0]);
    upcase(ui.msg[1]);
    ui.msg_until = plat_ms() + 1300u;
    ui.msg_no = 0;
    {
        static const uint16_t DONE[] = {S_SAVED, S_CLEARED, S_COPIED, S_PASTED, S_ROTATED, S_DUPLICATED, S_RECORDED, S_LOCKS_CLEARED, S_STEP_CLEARED, S_STEPS_CLEARED, S_NEW_PROJECT, S_LOADED, S_SCRAMBLED, S_RESET, S_INSERTED, S_DELETED, S_PRESET_SAVED, S_ALL_NOTES_OFF, S_REMOVED, S_WOVEN};
        const char *m = ui.msg[0];
        ui.msg_kind = AL_INFO;
        if (m[0] == 'U' && m[1] == 'N' && m[2] == 'D' && m[3] == 'O')
            ui.msg_kind = AL_UNDO;
        else if (m[0] == 'R' && m[1] == 'E' && m[2] == 'D' && m[3] == 'O')
            ui.msg_kind = AL_REDO;
        else
            for (uint32_t k = 0; k < sizeof DONE / sizeof DONE[0]; k++)
                if (bpe_has_prefix(m, DONE[k])) {
                    ui.msg_kind = AL_DONE;
                    break;
                }
        ui.undo_tip = 0;
        if (ui.msg_kind != AL_UNDO && ui.msg_kind != AL_REDO) {   /* an edit undo takes back: the footer says how,
                                                      * a while (LOOM 74aac00) */
            static const uint16_t UNDOABLE[] = {S_CLEARED, S_PASTED, S_ROTATED, S_DUPLICATED, S_DOUBLED, S_REMOVED, S_SCRAMBLED, S_RESET, S_DELETED, S_INSERTED, S_SHIFTED, S_WOVEN};
            for (uint32_t k = 0; k < sizeof UNDOABLE / sizeof UNDOABLE[0]; k++)
                if (bpe_has_prefix(m, UNDOABLE[k])) {
                    ui.undo_tip = plat_ms() + 3500u;
                    break;
                }
        }
    }
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    if (!LARGE && 8 + text_w(&FONT_B, ui.msg[0]) + 8 + text_w(&FONT_B, ui.msg[1]) > 232) {   /* (large type: the
                                                     * header's own check, pages/drawn.c hdr_cut) */
        printf("  FAIL message too wide for the header: %s %s\n", ui.msg[0], ui.msg[1]);
        msg_too_wide++;
    }
#endif
}
static void say(const char *a, const char *b) { say_as(a, b, ANN_NOW); }
static int mod_learned(int tg, int p);           /* (the MOD track's editors: below, beside the pages' knobs) */
static void mod_step_tap(int w);
static void mod_clear_held(void);
static void say_no(const char *a, const char *b)
{
    say_as(a, b, ANN_NOW | ANN_KEEP);
    ui.msg_no = 1;
    ui.msg_until = plat_ms() + 2000u;
}
/* 3-arg BPE alert unpacker (fits r0..r2): offs = oa | (ob << 16); BPE_PTR -> use s, BPE_NULL -> NULL. */
static __attribute__((noinline)) void say_b_as(uint32_t offs, const char *s, int as)
{
    char ba[BPE_STR_MAX + 1], bb[BPE_STR_MAX + 1];
    uint16_t oa = (uint16_t)offs, ob = (uint16_t)(offs >> 16);
    const char *a = oa == BPE_PTR ? s : bpe_str(oa, ba);
    const char *b = ob == BPE_PTR ? s : ob == BPE_NULL ? 0 : bpe_str(ob, bb);
    if (as)
        say_no(a, b);
    else
        say(a, b);
}
static __attribute__((noinline)) void say_bb(uint16_t a, uint16_t b) { say_b_as((uint32_t)a | ((uint32_t)b << 16), 0, 0); }
static __attribute__((noinline)) void say_no_bb(uint16_t a, uint16_t b) { say_b_as((uint32_t)a | ((uint32_t)b << 16), 0, 1); }
static __attribute__((noinline)) void say_bs(uint16_t a, const char *b) { say_b_as((uint32_t)a | ((uint32_t)BPE_PTR << 16), b, 0); }
static __attribute__((noinline)) void say_no_bs(uint16_t a, const char *b) { say_b_as((uint32_t)a | ((uint32_t)BPE_PTR << 16), b, 1); }
static __attribute__((noinline)) void say_sb(const char *a, uint16_t b) { say_b_as((uint32_t)BPE_PTR | ((uint32_t)b << 16), a, 0); }
static __attribute__((noinline)) void say_no_sb(const char *a, uint16_t b) { say_b_as((uint32_t)BPE_PTR | ((uint32_t)b << 16), a, 1); }
static void say_not_saved(void)                 /* "flash error 7": the number says why (project.c store_err);
                                                 * a failure with no code recorded says "flash error" as it did */
{
    char t[24];
    int n = project_store_err();
    if (n <= 0) {
        say_no_bb(S_NOT_SAVED, S_FLASH_ERROR);
        return;
    }
    num_s((uint32_t)n, bpe_cat(t, S_FLASH_ERROR_2));
    say_no_bs(S_NOT_SAVED, t);
}
void ui_say(const char *a, const char *b) { say(a, b); }
const char *ui_page_name(void) { return page_name_of(ui.page, sel_trk()); }   /* the underlying page, even while a step has the title */

#define SONG_REP_DEF 4                           /* a song's first slot: four bars */
/* (local fork) the undo guard, in the simulator only: a saved change marked in an input frame that opened, merged
 * into or applied no undo stage is counted (expect dirtywarn) and its line printed ("PROBE unsaved with no stage").
 * A change the history leaves out on purpose (a mute, a pick, a setting), or one marked from outside an input frame
 * (a take, the undo itself), calls dirty_allow() first. Its limits: it sees a mark with no stage, not
 * a stage with the wrong region, and not a write that never marks at all. */
#ifdef PLAT_HOST
int dirty_warns;
static uint8_t dirty_ok;
static void dirty_allow(void) { dirty_ok = 1; }
#else
static void dirty_allow(void) {}
#endif
static void mark_dirty_at(const char *file, int line)
{
#ifdef PLAT_HOST
    if (!dirty_ok) {
        printf("PROBE unsaved with no stage: %s:%d\n", file, line);
        dirty_warns++;
    }
#else
    (void)file;
    (void)line;
#endif
    ui.dirty = 1;
    ui.act_t = plat_ms();
}
#define mark_dirty() mark_dirty_at(__FILE__, __LINE__)
static void mark_setting(void)                    /* (local fork) a change to the settings header (proj up to trk:
                                                  * tempo, groove, the clock, the theme, the flags ...): saved, never
                                                  * undone, so no stage, on purpose */
{
    dirty_allow();
    mark_dirty();
}
int ui_dirty(void) { return ui.dirty; }
int ui_asking(void) { return ui.ask; }

static uint8_t accel_off;
#ifdef PLAT_HOST
#define ACCEL_OFF (accel_off || plat_host_exact)  /* the simulator's "spin": exactly the steps given */
#else
#define ACCEL_OFF accel_off
#endif
static int32_t accel(int role, int32_t s)
{
    uint32_t now = plat_ms(), dt = now - ui.enc_t[role], a = (uint32_t)(s < 0 ? -s : s), m;
    ui.enc_t[role] = now;
    if (!a || ACCEL_OFF)
        return s;
    if (a > 1)
        dt /= a;
    m = dt < 15u ? 6u : dt < 30u ? 4u : dt < 60u ? 2u : 1u;
    return s * (int32_t)m;
}
static void touch(int k)
{
    ui.touched = (int8_t)k;
    ui.touch_until = plat_ms() + 900u;
}
static int ordinal(const uint8_t *t, int n, int k)
{
    for (int i = 0; i < n; i++)
        if (t[i] == k)
            return i;
    return -1;
}
static int key_note(int k) { return KEY_BASE + k + ui.oct * 12; }
/* a drum track's keys: the 11 keys on the black keys, spread over the white keys too (a key is note 1..11,
 * as the steps hold it) */
static int key_sound(int k)
{
    int b = ordinal(BLACK_K, 11, k);
    if (b >= 0)
        return b + 1;
    return ordinal(WHITE_K, 16, k) % DL_NSOUND + 1;
}
