/* SPDX-License-Identifier: MPL-2.0 */
/* The input's say.c: what the header says of an act, the undo guard's mark, a turn's acceleration. A part of ui.c, which says the order. */

static void speak(void);
static void step_rec_start(void);
static void sp_msg(text_in a, text_in b, uint32_t flags);
static uint8_t sp_said;
static uint32_t sp_in_t;

static void say_as(text_in a, text_in b, uint32_t flags)
{
    sp_msg(a, b, flags);
    s_cat_n(ui.msg[0], a, sizeof ui.msg[0]);
    s_cat_n(ui.msg[1], b, sizeof ui.msg[1]);
    upcase(ui.msg[0]);
    upcase(ui.msg[1]);
    ui.msg_until = until_in(1300u);
    ui.msg_no = 0;
    {
        static const name_t DONE[] = {N_S_SAVED, N_S_CLEARED, N_S_COPIED, N_S_PASTED, N_S_ROTATED, N_S_DUPLICATED, N_S_RECORDED, N_S_LOCKS_CLEARED, N_S_STEP_CLEARED, N_S_STEPS_CLEARED, N_S_NEW_PROJECT, N_S_LOADED, N_S_SCRAMBLED, N_S_RESET, N_S_INSERTED, N_S_DELETED, N_S_PRESET_SAVED, N_S_ALL_NOTES_OFF, N_S_REMOVED, N_S_WOVEN};
        const char *m = ui.msg[0];
        ui.msg_kind = AL_INFO;
        if (m[0] == 'U' && m[1] == 'N' && m[2] == 'D' && m[3] == 'O')
            ui.msg_kind = AL_UNDO;
        else if (m[0] == 'R' && m[1] == 'E' && m[2] == 'D' && m[3] == 'O')
            ui.msg_kind = AL_REDO;
        else
            for (uint32_t k = 0; k < sizeof DONE / sizeof DONE[0]; k++)
                if (s_starts(m, TXT(DONE[k]))) {
                    ui.msg_kind = AL_DONE;
                    break;
                }
        ui.undo_tip = 0;
        if (ui.msg_kind != AL_UNDO && ui.msg_kind != AL_REDO) {   /* an edit undo takes back: the footer says how,
                                                      * a while (LOOM 74aac00) */
            static const name_t UNDOABLE[] = {N_S_CLEARED, N_S_PASTED, N_S_ROTATED, N_S_DUPLICATED, N_S_DOUBLED, N_S_REMOVED, N_S_SCRAMBLED, N_S_RESET, N_S_DELETED, N_S_INSERTED, N_S_SHIFTED, N_S_WOVEN};
            for (uint32_t k = 0; k < sizeof UNDOABLE / sizeof UNDOABLE[0]; k++)
                if (s_starts(m, TXT(UNDOABLE[k]))) {
                    ui.undo_tip = until_in(3500u);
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
static __attribute__((noinline)) void say(text_in a, text_in b) { say_as(a, b, ANN_NOW); }
static int mod_learned(int tg, int p);           /* (the MOD track's editors: below, beside the pages' knobs) */
static void mod_step_tap(int w);
static void mod_clear_held(void);
static __attribute__((noinline)) void say_no(text_in a, text_in b)
{
    say_as(a, b, ANN_NOW | ANN_KEEP);
    ui.msg_no = 1;
    ui.msg_until = until_in(2000u);
}
static void say_not_saved(void)                 /* "flash error 7": the number says why (project.c store_err);
                                                 * a failure with no code recorded says "flash error" as it did */
{
    char t[24];
    int n = project_store_err();
    if (n <= 0) {
        say_no(S_NOT_SAVED, S_FLASH_ERROR);
        return;
    }
    num_s((uint32_t)n, s_cat(t, S_FLASH_ERROR_2));
    say_no(S_NOT_SAVED, t);
}
void ui_say(text_in a, text_in b) { say(a, b); }
text_t ui_page_name(void) { return page_name_of(ui.page, sel_trk()); }   /* the underlying page, even while a step has the title */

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
    ui.touch_until = until_in(900u);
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
