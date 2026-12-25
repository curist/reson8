/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8's input: the panel's buttons, keys and encoders, what they do on each page, and the screen reader.
 * Part of the unity build, after pages.c; the host simulator includes it too. The gestures are the OP-XY
 * notebook's, with HOME and GLO as shift keys and a held step as "what is on it":
 *
 *   HOME   Arrange (Song, Band); held: buttons and knobs only - + SELECT tempo, + K1 fine tempo, + PRESETS scene, + a white key
 *          on Arrange = a tap in quarter notes (the tempo)
 *   SEQ    Steps (Feel, Euclid)    EDIT Engine (Play; a drum key's pages)   ENV Envelope (filter envelope)
 *   FX     Filter (Sends)          LFO  LFO (LFO 2)        ARP  Players (its page 2, hold)
 *   GLO    Mix, Master, Setup, Status; held: the mixer's keys from any page (black keys mute, HOME + a black key
 *          solos, a kit's key + white keys mutes its sounds), + OCT- undo, + OCT+ redo (local fork), + PLAY the
 *          song from its start (any page, a press mid-song starting it again)
 *   PLAY   start (from the top: every track's step 1) / stop; REC + PLAY = live recording (stopped: waits for the
 *          first key; playing: keeps REC on); on the Song page the song from the slot picked, and with GLO held the
 *          song from its start on any page
 *   REC    while playing: a tap records, another stops it; holding records while held; stopped: a tap arms step record
 *   SAVE   save (held + white key: a slot, or a user preset on the sound pages)
 *   SELECT the button's pages     ALGORITHM the track      PRESETS the page's item     K1-K4 the page's four */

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
                                                     * header's own check, pages.c hdr_cut) */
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

/* ---------------------------------------------------- the engine glue --- */
static void apply_brain_to(int scene)             /* (the scene whose key and scale the knob's are stored into) */
{
    const uint8_t *p = proj.trk[AUX_BRAIN].par;
    uint16_t route = 0;
    seq.brain_src = p[TP_E1] % 9u;
    seq.brain_key = p[TP_E2] % 12u;
    seq.brain_scale = p[TP_E3] % NBS;
    seq.brain_link = p[TP_E4] % 9u;
    for (int t = 0; t < NTRK; t++)
        if (proj.trk[t].par[TP_BRAIN] % NBM && t + 1 != seq.brain_src)
            route |= (uint16_t)(1u << t);
    seq.brain_route = route;
    pats.scene[scene].brain_key = seq.brain_key;
    pats.scene[scene].brain_scale = seq.brain_scale;
}
static void apply_brain(void) { apply_brain_to(cur_scene()); }
/* the brain of a project just loaded (after_load, and boot's ui_init): the loaded project's scene is the one the engine's
 * queue has yet to switch to, cur_scene() is still the one before, and apply_brain would write the knob's key and scale
 * into that one. The scene's are the authority: the knob is set from them and written back into that scene */
static void apply_brain_loaded(void)
{
    const int ls = proj.scene < NSCENE ? proj.scene : 0;
    proj.trk[AUX_BRAIN].par[TP_E2] = pats.scene[ls].brain_key % 12u;
    proj.trk[AUX_BRAIN].par[TP_E3] = pats.scene[ls].brain_scale % NBS;
    apply_brain_to(ls);
}
static void apply_fx(int trk)
{
    const uint8_t *p = proj.trk[trk].par;    /* the engine's layout: TP_ENGINE the effect and TP_FXMODE the reverb's
                                              * mode (two bytes, handed on as they are: the send's slot is the
                                              * catalog's, and no legacy pick stands between them), E1..E4 its
                                              * knobs, FENV the high-pass, CUT the low-pass, X1 the delay's PING
                                              * WIDTH (SEND2: the feed, by engine_set) */
    engine_fx(trk - AUX_FX1, p[TP_ENGINE], p[TP_FXMODE], p + TP_E1, p[TP_FENV], p[TP_CUT], p[TP_FX_WIDTH],
              p[TP_I2X2], p[TP_I2X3], p[TP_I2X4]);
}
static void apply_aux(int trk)
{
    if (trk == AUX_BRAIN)
        apply_brain();
    else if (is_fx(trk))
        apply_fx(trk);
}
static int pat_edit(int trk, uint32_t ms);
static int tap_copy_at(int w);
static void undo_sound(int trk);
static void undo_sounds(int first, int n);
static void undo_master(void);
static void undo_arr(void);
static void undo_cond(void);
static void undo_aside(void);
static void browse_back(void);
static int act_res;
static void undo_xl(int first, int n, int mode);
static void undo_join(void);
static void undo_take_more(int trk, int pt, int take);
static void cc_in_drain(void);                    /* midicc.c: MIDI in's CCs, Program Changes, scene notes */
static void cc_out_param(int trk, int p);         /* midicc.c: a parameter changed (sent when by hand, CC OUT on) */
static void cc_out_master(int m);
static void cc_out_scene(int n);                  /* midicc.c: the scene playing changed */
static void cc_out_mutes(void);                   /* midicc.c: a track's mute changed: its CC 9 */
static void kits_check(void)                      /* three kits sound at once (engine.c NDL): one gone silent, however
                                                   * (the engine list, a preset, a kit, a load), is said */
{
    static uint8_t seen;
    uint8_t m = eng_kit_silent, n = (uint8_t)(m & ~seen);
    seen = m;
    for (int t = 0; t < NTRK; t++)
        if (n >> t & 1u) {
            char a[16];
            bpe_cat(s_cat(a, TRACK_NAME[t]), S_SILENT_2);
            say_no_sb(a, S_ONLY_3_KITS_PLAY);
            break;
        }
}
static uint8_t cc_hand;                           /* (midicc.c's: knob() and list_change() running) */
static void sound_reset(uint8_t *par, int engine, int was_kit)   /* the engine's defaults; MIDI OUT stays (routing, not
                                                  * sound); was_kit: the track was a kit before (set_tp writes the new
                                                  * engine's byte first: par[TP_ENGINE] is no witness) */
{
    int out = par[TP_CHAN], kn = was_kit && engine == EG_DRUMLINE ? par[TP_KNOTE] : 0;
    sound_default(par, engine);
    par[TP_CHAN] = (uint8_t)out;
    if (engine == EG_DRUMLINE)                    /* (TP_X4 is another engine's knob: only a kit's is the FIRST NOTE) */
        par[TP_KNOTE] = (uint8_t)kn;              /* (a kit's FIRST NOTE: routing too, kept on a kit) */
}
/* the meaning of one param under two par[] arrays: its name, its range, its format and its value list, the way the
 * screen reads them (tp_info_par), "-" being no meaning at all (NONE_P, an engine's unused second page). The name
 * alone is not enough: the LFO's parameter knob is "control" 0..3 everywhere and its list is the engine's */
static int same_param_info(unsigned p, const uint8_t *a_par, const uint8_t *b_par)
{
    const tp_info_t *a = tp_info_par((int)p, a_par), *b = tp_info_par((int)p, b_par);
    return !s_eq(a->name, "-") && !s_eq(b->name, "-") && s_eq(a->name, b->name) && a->lo == b->lo &&
           a->hi == b->hi && a->kind == b->kind && a->names == b->names;
}
#define UXL_SOUND 0                              /* undo_xl's pt: the lanes a sound taking a track clears (same kind) */
#define UXL_POOL 1                               /* ...: the pools alone (a track leaving the random player) */
#define UXL_KIND 2                               /* ...: across sound kinds, the pattern's Euclid with the locks */
static int xl_kind_mode(int trk, const uint8_t *to_par)   /* (ours) UXL_KIND when the sound's kind changes: its
                                                           * Euclid entry 0 is the kick on a kit and the note on a synth */
{
    return (to_par[TP_ENGINE] == EG_DRUMLINE) != is_drum(trk) ? UXL_KIND : UXL_SOUND;
}
static int xl_lane(const lane_t *l, int mode)   /* a lane such a change clears: a lock's (a param under NTP: its
                                                  * meaning is the sound's), a random pattern's pool, or with UXL_KIND
                                                  * a pattern's Euclid (ours, LANE_EUC: the sound's kind owns it and the
                                                  * U_XL stage holds it so an undo brings it back); UXL_POOL: the pools
                                                  * alone */
{
    return l->used && (l->param == LANE_POOL ||   /* (a kit's drum lengths, the other pattern-wide lane, are the
                                                  * pattern's: no sound or player clears them) */
                       (mode != UXL_POOL && ((int)l->param < NTP || (mode == UXL_KIND && l->param == LANE_EUC))));
}
static int pool_any(int trk)                     /* a pool lane of this track (its player changing frees them) */
{
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].trk == trk && xl_lane(&pats.lane[k], UXL_POOL))
            return 1;
    return 0;
}
/* (local fork, rated-320: the Jacquard plan of 2026-10-28) a lock belongs to the sound it was made under: a param's
 * meaning is the engine's, the player's or a MIDI CC's, so a sound taking a track drops every lock of it that the
 * other side does not name the same way, every pattern's (an undo of the change brings the sound and those lanes
 * back). to_par: that other side's par - the sound about to take the track, laid on the par it has now. (ours, S23)
 * A MOD lane on the track the same way: its knob is a param of the track's sound */
static int xl_dead(const lane_t *l, int trk, const uint8_t *to_par)
{
    if (l->used && l->param == LANE_EUC && l->trk == trk && xl_kind_mode(trk, to_par) == UXL_KIND)
        return 1;                                  /* (ours) Euclid's entry 0 is the kick on a kit and the note on a synth:
                                                    * a sound of the other kind drops it (LOOM leaves it) */
    if (!(l->used && (l->trk == trk || (lane_is_mod(l) && lane_mod_tgt(l) == trk)) && (int)l->param < NTP))
        return 0;
    if (l->param >= TP_ME0 && l->param < TP_DFE0)   /* (landing 6b, S14) the mod envelopes: same_param_info sees ME_P on every
                                                  * engine, so the rule is the engine's: a kit or MIDI has none (S10's
                                                  * refusal), the synth engines keep them between each other. Bounded
                                                  * at TP_DFE0: a kit's drum filter envelope lane is no mod envelope's,
                                                  * and unbounded it would be dropped on the way back to the kit (to_par
                                                  * is the kit) after ENGINE turned to a synth. PASTE SOUND and KIT on a
                                                  * kit go through kit_pack / kit_apply and never reach here */
        return to_par[TP_ENGINE] == EG_DRUMLINE || to_par[TP_ENGINE] == EG_MIDI;
    if ((l->param == TP_CAMT || l->param == TP_CTONE || (l->param >= TP_S1MODE && l->param < NTP)) &&
        to_par[TP_CTYPE] != proj.trk[trk].par[TP_CTYPE] &&
        (to_par[TP_CTYPE] > EF_SAMPLER || proj.trk[trk].par[TP_CTYPE] > EF_SAMPLER))
        return 1;                                /* (landing 3 of 90) Insert 1's knobs and its six: their words are its
                                                  * effect's (efx_knob_name), which same_param_info's INS_P does not see --
                                                  * a sound that brings another effect past the character's seven drops
                                                  * them (a delay's time is no drive's amount); between the character's
                                                  * types they keep, as before */
    return !same_param_info(l->param, proj.trk[trk].par, to_par);
}
/* (ours, S23) a lane U_XL's stage holds: xl_lane's of tracks first.. (n of them), and with a sound's (UXL_SOUND or
 * UXL_KIND, the Euclid lanes with the kind's) the MOD lanes on them (each pattern's, by its target) */
static int xl_in(const lane_t *l, int first, int n, int mode)
{
    int t = l->trk;
    if (lane_is_mod(l)) {
        if (mode == UXL_POOL)
            return 0;
        t = lane_mod_tgt(l);
    }
    return xl_lane(l, mode) && t >= first && t < first + n;
}
static int xl_drops(int trk, const uint8_t *to_par)   /* would it leave a lock behind? (the locks' stage opens
                                                  * only then: none to drop, no stage, so the sound still merges) */
{
    for (int k = 0; k < NLANE; k++)
        if (xl_dead(&pats.lane[k], trk, to_par))
            return 1;
    return 0;
}
static void x_locks_drop(int trk, const uint8_t *to_par)
{
    for (int k = 0; k < NLANE; k++)
        if (xl_dead(&pats.lane[k], trk, to_par))
            lclear(k);
}
/* A browse: PRESETS turned on Band on one track, however slowly, one undo step. Its step is the history's newest (a
 * sound's stage, the dropped locks' joined under it), closed at once, so no edit runs on into it; the next turn takes it
 * back before it loads (browse_back). BR_TOP says that newest step is the browse's: only band_preset sets it, and what
 * puts another there or ends the browse clears it (undo_run, do_undo, band_follow: a track picked, Band arrived on, a
 * project loaded there), so a step not its own is never taken back. No stage is evicted from the top */
enum { BR_TOP = 1, BR_TURN = 2, BR_LOAD = 4 };   /* BR_TURN: a turn of it, nothing loaded yet; BR_LOAD: its sound loading */
static uint8_t undo_browse;
/* (ours) the U_XL stage for the locks a sound change drops (no stage when none go: the sound still merges). In a turn of a
 * browse the browse's step is taken back first (browse_back), or the load refused: 0, said, nothing written. That is when it
 * drops a lock and the track has more lanes than a stage holds (its MOD lanes with them), so an undo would not bring them all
 * back. Judged with nothing taken back yet: on such a track no turn has dropped any, so the lanes are those the browse
 * started with, and the sound now reads each as that one did */
static int xl_stage(int trk, const uint8_t *to_par)
{
    if (undo_browse & BR_TURN) {
        int n = 0;
        for (int q = 0; q < NLANE; q++)
            n += xl_in(&pats.lane[q], trk, 1, xl_kind_mode(trk, to_par));
        if (n > UNDO_LANES && xl_drops(trk, to_par)) {
            say_no_bb(S_CAN_T_LOAD, S_CLEAR_LOCKS_FIRST);
            act_res = -1;                        /* (RANDOMIZE PRESET's row stays) */
            return 0;
        }
        browse_back();
    }
    if (xl_drops(trk, to_par)) {
        undo_xl(trk, 1, xl_kind_mode(trk, to_par));
        x_locks_drop(trk, to_par);
        undo_join();
    }
    return 1;
}
/* the track's par with a sound's kept range (NTP_SOUND) laid over its own: the par that sound leaves it with, or - the
 * range it had, over the par it has now - the par it had before (a preset writes that range alone, a track's sound
 * copy the same; the rest of the par is on both sides the same bytes) */
static uint8_t *par_sound(uint8_t *to, int trk, const uint8_t *sound, const uint8_t *me)
{
    memcpy(to, proj.trk[trk].par, NTP);
    memcpy(to, sound, NTP_SOUND);
    if (me)                                      /* (the mod envelopes, past NTP_SOUND, travel with a sound as the low cut does;
                                                  * me: the fourteen, NULL: the track's own stay (RANDOMIZE's undo stage) */
        memcpy(to + TP_ME0, me, NTP_ME);
    return to;
}
/* the engine after e, d engines one way or the other: the NUMBERS are the order (synth.h EG_*:
 * MIDI, the kit, then the voice engines) - the picker shows it rather than carrying one of its own. A number a subtraction left a hole is
 * stepped over (eg_valid), as model_next steps over the kit's. None past the ends: the last number it can reach, which
 * is where it started when the first step fails. Today no number is a hole, so the skip loops are unexercised
 * until one is; a turn that lands nowhere changes nothing and says nothing */
static int engine_next(int e, int d)
{
    int n = e;
    while (d > 0) {                              /* an engine at a time, the holes stepped over */
        do
            n++;
        while (n < NENGINE && !eg_valid(n));
        if (n >= NENGINE)
            return e;
        e = n;
        d--;
    }
    while (d < 0) {
        do
            n--;
        while (n >= 0 && !eg_valid(n));
        if (n < 0)
            return e;
        e = n;
        d++;
    }
    return e;
}
/* the model after m, d models one way or the other: a hole a subtraction leaves behind is not offered (drumline.h
 * dm_ok), as the engine picker skips one above. None past the ends: m */
static int model_next(int m, int d)
{
    int n = m;
    while (d > 0) {                              /* a model at a time, the holes stepped over */
        do
            n++;
        while (n < NDM && !dm_ok(n));
        if (n >= NDM)
            return m;
        m = n;
        d--;
    }
    while (d < 0) {
        do
            n--;
        while (n >= 0 && !dm_ok(n));
        if (n < 0)
            return m;
        m = n;
        d++;
    }
    return m;
}
/* (ours, S22) knob()'s takeover: the target it wrote the value playing into and the knob's own value before it. The
 * stage the turn opens (set_tp's, master_to's: after LEARN's, joined) must copy the knob's own, so an undo gives that
 * back, not the value taken over: take_stage puts it back just before the stage opens, and the turn writes over it */
static int16_t take_tg = -1;
static uint16_t take_p;
static uint8_t take_own;
static void take_stage(int tg, int p, uint8_t *at)
{
    if (take_tg == tg && take_p == p) {
        *at = take_own;
        take_tg = -1;
    }
}
static void load_preset(int trk, const preset_t *pr);
static void preset_say(int trk, int i);
static int h1_first_preset(int x1)               /* an h1 instrument's first factory preset (-1: none) */
{
    for (int i = 0; i < NPRESETS; i++) {
        const preset_t *pr = preset_at(i);
        if (pr && pr->par[TP_ENGINE] == EG_H1 && h1_clamp_inst(pr->par[TP_X1]) == h1_clamp_inst(x1))
            return i;
    }
    return -1;
}
static void set_tp(int trk, int p, int v)
{
    uint8_t *par = proj.trk[trk].par;
    int was_rand, learned = 0;
    const int was_kit = par[TP_ENGINE] == EG_DRUMLINE;   /* (the engine before this write: sound_reset's) */
    if (p < 0 || p >= NTP)
        return;
    if (ui.mod_learn && cc_hand)                 /* the MOD track's LEARN: this knob */
        learned = mod_learned(trk, p);
    if (!is_aux(trk)) {
        const tp_info_t *in = tp_info_par(p, par);
        v = clampi(v, in->lo, in->hi);
    } else
        v = clampi(v, 0, aux_top(trk, p));      /* (the knob's own top, project.c aux_top: the turn, lock_range and
                                                 * MOD's lanes read the same table, so no writer stores a byte the
                                                 * knob can never reach -- a conductor key of 100, wrapped by its
                                                 * readers to 4) */
    if (par[p] == v)
        return;
    if (learned)                                 /* (ours, S22: the knob's own stage joined to the lane's, so one
                                                  * undo takes the LEARN and its turn) */
        undo_join();
    take_stage(trk, p, &par[p]);                 /* (ours, S22: a takeover's stage copies the knob's own) */
    if (trk == AUX_BRAIN && (p == TP_E2 || p == TP_E3))
        undo_cond();                             /* (the key and scale: the scene's) */
    else {
        int x1p = !is_aux(trk) && par[TP_ENGINE] == EG_H1 && p == TP_X1 ? h1_first_preset(v) : -1;
        if ((p == TP_ENGINE && !is_aux(trk)) || x1p >= 0) {
            uint8_t to[NTP];                     /* (the sound the pick lays on the track: sound_reset, below; an h1
                                                  * instrument's: its first preset, load_preset's) */
            if (x1p >= 0)
                par_sound(to, trk, preset_at(x1p)->par, 0);
            else {
                memcpy(to, par, NTP);
                sound_reset(to, v, par[TP_ENGINE] == EG_DRUMLINE);
            }
            xl_stage(trk, to);                    /* (the locks' stage first, before the parameter is written: the
                                                  * sound's joins above it, so the pick and its own first preset are
                                                  * one group, one undo) */
        }
        undo_sound(trk);                         /* (before par[p] = v: its copy is the sound before the change) */
    }
    was_rand = !is_aux(trk) && !is_drum(trk) && par[TP_PLAYER] % NPL == PL_RAND;
    if (p == TP_LTYPE && !is_aux(trk)) {         /* another LFO type: a knob that means the same there keeps its
                                                  * value (wave and drift share speed, amount, dest, param); one
                                                  * that means another thing starts from its default */
        static const uint8_t LQ[5] = {TP_LSPEED, TP_LAMT, TP_LDEST, TP_LX, TP_LX2};
        const char *was[5];
        for (int i = 0; i < 5; i++)
            was[i] = tp_info_par(LQ[i], par)->name;
        par[p] = (uint8_t)v;
        engine_set(trk, p, v);
        for (int i = 0; i < 5; i++) {
            const tp_info_t *in = tp_info_par(LQ[i], par);
            if (!s_eq(was[i], in->name) || par[LQ[i]] < in->lo || par[LQ[i]] > in->hi)
                par[LQ[i]] = in->def;
            engine_set(trk, LQ[i], par[LQ[i]]);
        }
        mark_dirty();
        return;
    }
    if (p == TP_PLAYER && !is_aux(trk) && !is_drum(trk)) {   /* another player: as the LFO's types above, a knob
                                                  * that means the same there keeps its value, another starts from its
                                                  * default (the arp's gate after random's late %, or after none) */
        const char *was[8];
        for (int i = 0; i < 8; i++)
            was[i] = tp_info_par(TP_P1 + i, par)->name;
        par[p] = (uint8_t)v;
        for (int i = 0; i < 8; i++) {
            const tp_info_t *in = tp_info_par(TP_P1 + i, par);
            if (!s_eq(was[i], in->name) || par[TP_P1 + i] < in->lo || par[TP_P1 + i] > in->hi) {
                par[TP_P1 + i] = in->def;
                engine_set(trk, TP_P1 + i, in->def);
            }
        }
    }
    par[p] = (uint8_t)v;
    if (is_drum(trk) && tp_is_dkey(p) && (p - TP_DRUM0) % DP_N == DP_MODEL) {   /* another model on a key: its
                                                                                * own knobs from its defaults */
        int key = (p - TP_DRUM0) / DP_N;
        engine_set(trk, p, v);
        for (int k = 0; k < 4; k++) {
            par[TP_DRUM(key, DP_K1 + k)] = DM_DEFAULT[v % NDM][k];
            engine_set(trk, TP_DRUM(key, DP_K1 + k), par[TP_DRUM(key, DP_K1 + k)]);
            par[TP_DRUMX(key, k)] = DM_DEFAULT2[v % NDM][k];   /* (knobs 5..8: a model's with eight; else 0) */
            engine_set(trk, TP_DRUMX(key, k), par[TP_DRUMX(key, k)]);
        }
        mark_dirty();
        return;
    }
    if (!is_aux(trk) && par[TP_ENGINE] == EG_H1 && p == TP_X1) {   /* another h1 instrument: its first preset, the
                                                  * whole sound and its name, said as a PRESETS step says it, and
                                                  * PRESETS goes on from it; the undo stage above holds the sound before, and
                                                  * load_preset's merges into it (its locks dropped above) */
        static const uint8_t RS[5] = {TP_X2, TP_E1, TP_E2, TP_E3, TP_E4};
        int i = h1_first_preset(v);
        if (i >= 0) {
            load_preset(trk, preset_at(i));
            ui.preset_i = ui.pick_preset = (uint16_t)i;
            preset_say(trk, i);                  /* (as a PRESETS step says it: "LEAD 1/6 PIP PULSE") */
            return;
        }
        /* (an instrument without one: its own knobs and its first algorithm, from its defaults) */
        engine_set(trk, p, v);
        for (int k = 0; k < 5; k++) {
            par[RS[k]] = tp_info_par(RS[k], par)->def;
            engine_set(trk, RS[k], par[RS[k]]);
        }
        mark_dirty();
        return;
    }
    if (p == TP_ENGINE && !is_aux(trk)) {
        sound_reset(par, v, was_kit);
        memset(proj.trk[trk].name, 0, NAME_LEN);
        engine_set_all(trk);
        {                                        /* a kit has a page more under ENV: off it, back to the first */
            int g = page_group(ui.page);
            if (grp_index(ui.page) < 0)
                ui.page = (uint8_t)grp_page(g, 0);
        }
    } else
        engine_set(trk, p, v);
    if (p == TP_PLAYER && !is_aux(trk) && !is_drum(trk) && v == PL_RAND) {
        static const uint8_t SD[8] = {64, 32, 32, 0, 0, 16, 0, 0};   /* note, pitch, rhythm, oct down, time, length, vel, gate */
        for (int i = 0; i < 8; i++) {                                /* a new random track makes a phrase at once */
            par[TP_P1 + i] = SD[i];
            engine_set(trk, TP_P1 + i, SD[i]);
        }
        par[TP_RUP] = 0;                                             /* (oct up) */
        engine_set(trk, TP_RUP, 0);
    }
    if (p == TP_LDEST && !is_aux(trk) && par[TP_LX] > tp_info_par(TP_LX, par)->hi) {   /* another module: a control
                                                  * past its last (the synth's extras, #52) from its first */
        par[TP_LX] = 0;
        engine_set(trk, TP_LX, 0);
    }
    if (was_rand && (is_drum(trk) || par[TP_PLAYER] % NPL != PL_RAND)) {
        if (pool_any(trk)) {                     /* (its pool's lane: joined to the sound change's stage) */
            undo_join();
            undo_xl(trk, 1, UXL_POOL);
        }
        lane_pool_free(pats.lane, trk);          /* (another player, or an engine without one) */
    }
    if (is_aux(trk))
        apply_aux(trk);
    if (p == TP_BRAIN)
        apply_brain();
    cc_out_param(trk, p);
    mark_dirty();
}
static void tempo_store(int x10)                 /* (engine_tempo changes the rate only: playing, every track keeps
                                                  * its place) */
{
    x10 = clampi(x10, 400, 2200);
    proj.tempo_x10 = (uint16_t)x10;
    engine_tempo(x10);
    mark_setting();
}
static void tap_reset(void) { tap.taps = 0; }    /* the next tap starts a measurement */
static void set_tempo_x10(int x10)               /* the tempo set by hand: the taps start again */
{
    tap_reset();
    tempo_store(x10);
}
/* Arrange's white keys, HOME held (local fork): a key tapped in quarter notes. The first tap starts
 * a measurement, the second sets the tempo, each later one the mean of the last TAP_GAPS gaps; a gap more than a
 * third off that mean is a new tempo meant: the mean starts again from it. A gap under TAP_BOUNCE_MS is a bounce or
 * keys pressed together: no tap. After TAP_RESET_MS without one (or a load, the tempo turned), the next starts
 * again. Whole BPM, 40..220 as KNOB 1: a gap past either end gives that end. A MIDI clock in leads: no tap counts */
#define TAP_BOUNCE_MS 90u
static void tempo_tap(void)
{
    uint32_t now = plat_ms(), g = now - tap.last, sum = 0;
    int n, i, fresh = 0;
    if (seq.ext) {
        tap_reset();
        say_no_bb(S_MIDI_CLOCK_IN, S_IT_SETS_THE_TEMPO);
        return;
    }
    if (tap.taps && g < TAP_BOUNCE_MS)
        return;
    tap.last = now;
    if (!tap.taps || g > TAP_RESET_MS) {
        tap.taps = 1;
        return;
    }
    n = tap.taps - 1 < TAP_GAPS ? tap.taps - 1 : TAP_GAPS;   /* the gaps so far */
    for (i = 0; i < n; i++)
        sum += tap.gap[i];
    if (n && (g * 3u * (uint32_t)n < sum * 2u || g * 3u * (uint32_t)n > sum * 4u)) {
        n = 0;                                   /* a new tempo: from this gap alone */
        fresh = 1;
    }
    for (i = TAP_GAPS - 1; i > 0; i--)
        tap.gap[i] = tap.gap[i - 1];
    tap.gap[0] = (uint16_t)g;
    n = n < TAP_GAPS ? n + 1 : TAP_GAPS;
    for (i = 0, sum = 0; i < n; i++)
        sum += tap.gap[i];
    tap.taps = (uint8_t)(fresh ? 2 : tap.taps < 255 ? tap.taps + 1 : 255);   /* (a new tempo: two taps old) */
    tempo_store((int)((60000u * (uint32_t)n + sum / 2u) / sum) * 10);   /* (whole BPM: a tap is no finer; KNOB 1 with
                                                                        * HOME held still sets tenths) */
}
static void set_groove_type(int g)
{
    proj.groove = (uint8_t)clampi(g, 0, NGROOVE - 1);
    engine_groove(proj.groove);
    mark_setting();
}
/* Arrange: the key of a kit track's black key held (its white keys 1-11 then mute its sounds), -1 none */
static int kit_mute_hold(void)
{
    for (int i = 0; i < NKEYS; i++)
        if (ui.kmode[i] == KM_MUTE && (ui.keys >> i & 1u) && is_drum(ui.knote[i] & 0x7F))
            return i;
    return -1;
}
static void kit_sound_mute(int trk, int snd)     /* kit track trk's sound muted or back in the scene playing */
{
    int k = kit_slot(trk);
    uint16_t m;
    if (k < 0) {
        say_no_bb(S_NO_SOUND_MUTES, S_ONLY_ON_THE_FIRST_FOUR_KITS);
        return;
    }
    undo_aside();
    m = (uint16_t)(seq.kmute[k] ^ (1u << snd));
    seq.kmute[k] = m;
    pats.scene[cur_scene()].kmute[k] = m;
    mark_dirty();
    say_bs(m >> snd & 1u ? S_MUTED : S_UNMUTED, DL_SOUND_NAME[snd]);
}
static void set_mute(int trk, int on)            /* a track's note mute, in the scene playing (Arrange, CC 9) */
{
    uint16_t m;
    undo_aside();
    m = seq.mute;
    if (on)
        m |= (uint16_t)(1u << trk);
    else
        m &= (uint16_t)~(1u << trk);
    seq.mute = m;
    pats.scene[cur_scene()].mute = m;
    mark_dirty();
}
/* the Mix page's audio mutes (proj.mixm, mixk: the project's, never the scenes'): a track's channel on, muted (its dry
 * and its sends off: FX I and II ring out what they have) or wet only (its dry off, its sends on); a kit's keys one by
 * one. The notes play on (the scenes' mutes, Arrange's, stop them). Into the engine every frame (mix_send), a solo's
 * others muted there. Performance, like the scenes' mutes: outside the undo history (undo_aside) */
static int mix_keys(int t) { return proj.mixk[t][0] | proj.mixk[t][1] << 8; }
static void mix_send(void)
{
    for (int t = 0; t < NTRK; t++) {
        int st = proj.mixm[t] % 3u;
        if (ui.solo)                             /* (a solo: the others muted; one soloed is heard, wet only kept) */
            st = !(ui.solo >> t & 1u) ? MIX_MUTE : st == MIX_MUTE ? MIX_ON : st;
        engine_amix(t, st, mix_keys(t));
    }
}
static void mix_say(int t)
{
    say_bs(proj.mixm[t] == MIX_MUTE ? S_MUTED : proj.mixm[t] == MIX_WET ? S_WET_ONLY : S_UNMUTED, TRACK_NAME[t]);
}
static void solo_end(void);
static void mix_put(int t, int st)
{
    undo_aside();
    if (ui.solo_lat) {                           /* a mute changed: a double tap's solo ends first */
        ui.solo_lat = 0;
        solo_end();
    }
    proj.mixm[t] = (uint8_t)st;
    mark_dirty();
}
static int glo_mutes(void) { return (ui.btn >> B_GLO & 1u) && ui.page != P_MIX; }   /* GLO held off Mix: its mutes */
static void mix_sound(int t, int snd)            /* a kit's key muted at the mixer, or back */
{
    const int m = mix_keys(t) ^ 1 << snd;
    undo_aside();
    proj.mixk[t][0] = (uint8_t)m;
    proj.mixk[t][1] = (uint8_t)(m >> 8);
    mark_dirty();
    say_bs(m >> snd & 1 ? S_MUTED : S_UNMUTED, DL_SOUND_NAME[snd]);
}
/* Mix (or GLO held): the key of a kit's black key held (its white keys 1-11 then its keys' audio), -1 none */
static int mix_kit_hold(void)
{
    for (int i = 0; i < NKEYS; i++)
        if (ui.kmode[i] == KM_SOLO && (ui.keys >> i & 1u) && (ui.knote[i] & 0x7F) < NTRK && is_drum(ui.knote[i] & 0x7F))
            return i;
    return -1;
}
/* a preset is the sound (its sends too); the track's level and pan stay its own */
static void load_preset(int trk, const preset_t *pr)
{
    uint8_t *par = proj.trk[trk].par, to[NTP];
    if (!xl_stage(trk, par_sound(to, trk, pr->par, 0)))   /* (the locks it drops go in a stage below the sound's;
                                                  * none to drop: no stage, so the sound still merges) */
        return;
    undo_sound(trk);
    memcpy(par, pr->par, NTP_SOUND);
    slot1_defaults(par);                         /* (Insert 1's six: the preset keeps none, its effect's defaults) */
    par[TP_O2FINE] = 64;                         /* (the factory presets: no fine tune) */
    par[TP_HPF] = 0;                             /* (and no low cut: the factory sounds carry none) */
    menv_defaults(par);                          /* (nor mod envelopes: both off) */
    ui.preset_own = 0;
    {                                            /* (local fork: stops at the name's end; upstream read on past it) */
        int i = 0;
        for (; i < NAME_LEN && pr->name[i]; i++)
            proj.trk[trk].name[i] = pr->name[i];
        for (; i < NAME_LEN; i++)
            proj.trk[trk].name[i] = 0;
    }
    engine_set_all(trk);
    mark_dirty();
}
static int presets_all(void) { return NPRESETS + NUSER_PRESETS; }
/* the SEL list's PRESET row turned d from factory preset i: i + d round, or past it in d's direction to the first one
 * this build has (i itself when none other is there) */
static int preset_turn(int i, int d)
{
    const int s = d < 0 ? -1 : 1;
    for (int k = 0, j = i + d; k < NPRESETS; k++, j += s) {
        j = (j % NPRESETS + NPRESETS) % NPRESETS;
        if (preset_at(j))
            return j;
    }
    return i;
}
static const char *preset_name(int i, char *t)
{
    if (i < NPRESETS)
        return preset_at(i) ? preset_at(i)->name : "-";
    {
        int u = i - NPRESETS;
        char *e = num_s((uint32_t)u + 1u, bpe_cat(t, S_U));
        if (user_name[u][0]) {
            e = bpe_cat(e, S_LIT);
            for (int k = 0; k < NAME_LEN && user_name[u][k]; k++)
                *e++ = user_name[u][k];
            *e = 0;
        }
        return t;
    }
}
static int preset_engine(int i)                  /* a preset's engine (a user slot never saved, or a factory preset
                                                  * this build's set does not have: -1) */
{
    if (i < NPRESETS)
        return preset_at(i) ? preset_at(i)->par[TP_ENGINE] : -1;
    i -= NPRESETS;
    return user_name[i][0] ? user_engine[i] : -1;
}
static int name_is(const char *a, const char *b) /* two preset names (NAME_LEN, maybe unterminated) */
{
    for (int i = 0; i < NAME_LEN; i++) {
        if (a[i] != b[i])
            return 0;
        if (!a[i])
            return 1;
    }
    return 1;
}
static const char *preset_nm(int i) { return i < NPRESETS ? preset_at(i)->name : user_name[i - NPRESETS]; }   /* (one
                                                  * preset_engine has: its name alone) */
enum { BAND_H1 = EG_H1 - 1, NBAND_EG = BAND_H1 + H1_NINST };   /* the engines' entries: 0 all, hybrid to frames in EG_*'s
                                                  * order, then h1's instruments; past them MIDI's and the kit's own, in
                                                  * no list of Band's */
_Static_assert(EG_HYBRID == 2 && NENGINE == EG_H1 + 1, "eng_entry knows every engine, h1 the last");
static int eng_entry(int eg, int x1)             /* an engine's entry, on h1 its instrument's (eg -1: 0, no engine) */
{
    return eg == EG_H1 ? BAND_H1 + h1_clamp_inst(x1) : eg >= EG_HYBRID ? eg - 1
         : eg < 0 ? 0 : NBAND_EG + eg;
}
static int band_eng(int i)                       /* preset i's entry (0: not there) */
{
    const int eg = preset_engine(i);
    return eng_entry(eg, eg != EG_H1 ? 0 : i < NPRESETS ? preset_at(i)->par[TP_X1] : user_inst[i - NPRESETS]);
}
static const char *band_eng_word(int en)
{
    return !en ? "all" : en < BAND_H1 ? EG_NAME[en + 1] : H1_INST_N[en - BAND_H1];
}
static const char *band_eng_name(int i) { return band_eng_word(band_eng(i)); }   /* (a preset in the list) */
static int band_fits(int i, int role, int eng)   /* preset i has that role, main or second (-1: any; a user preset has
                                                  * none), and that entry's engine (0: any) */
{
    const int en = band_eng(i);
    return (eng ? en == eng : en && en < NBAND_EG) && (role < 0 || (i < NPRESETS && preset_has(preset_at(i), role)));
}
/* the presets of that role and engine (as band_fits), *n how many: the place of preset q among them, or (nth) the preset at
 * place q; -1 none */
static int preset_walk(int role, int eng, int q, int nth, int *n)
{
    int r = -1;
    *n = 0;
    for (int i = 0; i < presets_all(); i++)
        if (band_fits(i, role, eng)) {
            if ((nth ? *n : i) == q)
                r = nth ? i : *n;
            ++*n;
        }
    return r;
}
static int preset_apply(int trk, int i);
/* PRESETS: the next sound of the track's own engine (its factory presets, then the user presets saved from it);
 * the message says what it is for and where: "PAD 3/16 MUSLIN PAD" (a user preset: "PRESET 17/18") */
static int trk_entry(int trk)                    /* the track's own engine, and on h1 its own instrument (X1) */
{
    return eng_entry(proj.trk[trk].par[TP_ENGINE], proj.trk[trk].par[TP_X1]);
}
static int preset_is(int i, int trk)             /* the track's sound may be preset i: its engine and its name */
{
    return band_fits(i, -1, trk_entry(trk)) && name_is(preset_nm(i), proj.trk[trk].name);
}
static int preset_of(int trk, int last, int n)   /* the preset the track's sound is: last (-1: none) if it may be, else the
                                                  * first of the first n; -1 none */
{
    if (last >= 0 && last < presets_all() && preset_is(last, trk))
        return last;
    for (int i = 0; i < n; i++)
        if (preset_is(i, trk))
            return i;
    return -1;
}
static int list_step(int at, int d, int n)       /* PRESETS: d on from place at of n, round; from none (-1) the first, or
                                                  * turned left the last (d within n either way) */
{
    return ((at + (at < 0 && d < 0) + d) % n + n) % n;
}
static void preset_picked(int i)                 /* preset i just put on a track: PRESETS goes on from it */
{
    ui.preset_i = (uint16_t)i;
    ui.pick_preset = (uint16_t)(i < NPRESETS ? i : 0);
}
static void preset_say_at(int i, int role, int at, int n)   /* preset i, at place at of n: "PAD 3/16 MUSLIN PAD"; role:
                                                  * the list's (-1: the preset's main one) */
{
    char a[16], b[24];
    num_s((uint32_t)n, bpe_cat(num_s((uint32_t)at + 1u, bpe_cat(s_cat(a, i >= NPRESETS ? "PRESET" : RL_NAME[role < 0 ? preset_role(preset_at(i)) : role]), S_LIT)), S_LIT_21));
    say(a, preset_name(i, b));
}
static void preset_step(int trk, int d)
{
    const int eng = trk_entry(trk);
    int n, at, i;
    /* where it is: the preset picked last while the track still has it (its engine, on h1 its instrument, and its name:
     * a user preset keeps the name of the factory sound it came from, so by name alone it is that sound and its
     * neighbours came next; upstream fm1-loom 0352394), else the first factory one of that name */
    at = preset_walk(-1, eng, preset_of(trk, ui.preset_i, NPRESETS), 0, &n);
    if (!n) {
        say_no_bb(S_NO_PRESETS, proj.trk[trk].par[TP_ENGINE] == EG_H1 ? S_FOR_THIS_INSTRUMENT : S_FOR_THIS_ENGINE);
        return;
    }
    at = list_step(at, d, n);
    i = preset_walk(-1, eng, at, 1, &n);
    preset_apply(trk, i);
    preset_picked(i);
    preset_say_at(i, -1, at, n);
}
static void preset_say(int trk, int i)           /* the track's preset i, where it is among the track's own */
{
    int n;
    const int at = preset_walk(-1, trk_entry(trk), i, 0, &n);
    preset_say_at(i, -1, at, n);
}
static int preset_apply(int trk, int i)          /* 0: this build or the flash does not give it (a refused one, 1:
                                                  * xl_stage said why) */
{
    if (i < NPRESETS) {
        if (!preset_at(i))
            return 0;
        load_preset(trk, preset_at(i));
        return 1;
    }
    {
        user_preset_t up;                        /* (a user preset read from the flash: project.c user_preset_get) */
        uint8_t to[NTP], snd[NTP_SOUND];
        if (user_preset_get(i - NPRESETS, &up))
            return 0;
        memcpy(snd, up.par, NTP_SOUND);
        snd[TP_E1] = lofi_e1_load(up.engine, snd[TP_E1]);   /* (a byte stored before 2026-11-21) */
        par_sound(to, trk, snd, up.me);
        to[TP_ENGINE] = up.engine;
        memcpy(to + TP_S1MODE, &up.s1mode, NTP_S1);   /* (Insert 1's six, as the preset keeps them) */
        if (!xl_stage(trk, to))                  /* (the locks it drops, in a stage below the sound's) */
            return 1;
        undo_sound(trk);
        memcpy(proj.trk[trk].par, snd, NTP_SOUND);
        memcpy(proj.trk[trk].par + TP_S1MODE, &up.s1mode, NTP_S1);   /* (Insert 1's six: user_preset_t keeps them) */
        proj.trk[trk].par[TP_ENGINE] = up.engine;
        proj.trk[trk].par[TP_O2FINE] = up.o2fine;
        proj.trk[trk].par[TP_HPF] = up.hpf;
        memcpy(proj.trk[trk].par + TP_ME0, up.me, NTP_ME);
        memcpy(proj.trk[trk].name, up.name, NAME_LEN);
        ui.preset_own = 0;
        engine_set_all(trk);
        mark_dirty();
        return 1;
    }
}
/* ---- Band's list: every preset that fits its ROLE and ENGINE, the factory's then the user's, in their order; on a kit
 * track its kits, on a MIDI track none. Found by a walk over the presets (some 220), none kept */
static int band_any(int role, int eng)
{
    int n;
    preset_walk(role, eng, -1, 0, &n);
    return n;
}
static int band_sound(void)                      /* the preset the picked track's sound is: the one Band loaded, else the
                                                  * first of its engine and name (the factory's before the user's: a user
                                                  * preset keeps its factory sound's name); -1 none */
{
    return preset_of(band_trk(), ui.preset_own & 1u ? ui.preset_i : -1, presets_all());
}
static int trk_role(int trk, int i)              /* the role track trk's sound plays, preset i (preset_of; not a factory
                                                  * one: -1): the one it was picked under if it has it, else its main */
{
    const int was = band_picked[trk] - 1;
    if (i < 0 || i >= NPRESETS)
        return -1;
    return was >= 0 && preset_has(preset_at(i), was) ? was : preset_role(preset_at(i));
}
static void band_follow(void)                    /* a track picked, or Band arrived on: ROLE and ENGINE the track's own
                                                  * list (band_list) while it holds the track's sound, else that sound's
                                                  * role (trk_role) and all */
{
    const int trk = band_trk();
    int i;
    undo_browse = 0;
    ui.preset_own = 0;
    band_gen++;
    i = band_sound();
    if (band_list[trk].role && i >= 0 && band_fits(i, band_list[trk].role - 2, band_list[trk].eng)) {
        ui.band_role = (uint8_t)(band_list[trk].role - 1);
        ui.band_eng = band_list[trk].eng;
        return;
    }
    band_list[trk].role = 0;
    ui.band_role = (uint8_t)(trk_role(trk, i) + 1);
    ui.band_eng = 0;
}
static int kit_at(int trk, int *n);
static int kit_nth(int k);
static int kit_have(int k);
static int band_at(int *n)                       /* the picked track's place in the list (-1: not in it), *n its length */
{
    const int trk = band_trk();
    *n = 0;
    if (is_drum(trk))
        return kit_at(trk, n);
    if (is_midi(trk))
        return -1;
    return preset_walk(ui.band_role - 1, ui.band_eng, band_sound(), 0, n);
}
#ifdef PLAT_HOST
static int band_nth(int k)                       /* the list's k-th: a preset, on a kit track a kit (-1: none there): expect
                                                  * bandrow */
{
    const int trk = band_trk();
    int n;
    return is_drum(trk) ? kit_nth(k) : is_midi(trk) ? -1 : preset_walk(ui.band_role - 1, ui.band_eng, k, 1, &n);
}
#endif
/* the rows Band shows, in one walk: the list's (n > 0) round place at in the middle one, a preset or a kit each, -1 none; a
 * short list's entries once each. Not in it (at -1): round the first, which a turn right loads (list_step) and which
 * draw_band leaves unfilled until then */
static void band_rows(int16_t *row, int at, int n)
{
    const int kit = is_drum(band_trk()), m = n < BAND_ROWS ? n : BAND_ROWS, up = (m - 1) / 2;
    for (int i = 0; i < BAND_ROWS; i++)
        row[i] = -1;
    for (int i = 0, c = (at < 0 ? 0 : -at) + up + n; i < (kit ? NKITS : presets_all()); i++)
        if (kit ? kit_have(i) : band_fits(i, ui.band_role - 1, ui.band_eng)) {
            const int k = c++ % n;                   /* (its place after the first row's) */
            if (k < m)
                row[BAND_ROWS / 2 - up + k] = (int16_t)i;
        }
}

/* ------------------------------------------------------------- undo --- */
#define UNDO_RUN_MS 1000u
#define UNDO_REC_MS 3000u
static uint32_t undo_t;                          /* (local fork) the stage open: its last touch */
static uint8_t undo_take;                        /* (local fork) the stage open is a take's (rec_begin) */
static uint8_t undo_rec_trk, undo_rec_pat;       /* (local fork) the pattern the take records into (rec_begin) */
static uint8_t undo_rec_mod, undo_rec_mpat;      /* (ours, S22) a MOD take's stage the newest of its own, and its MOD
                                                  * pattern (opened by a move: mod_knob; gone with an undo or redo,
                                                  * do_undo, or any other stage opened above it, undo_run) */
static uint8_t undo_rec_own;                     /* (ours, S22) mod_knob's REC move opening its own stages (the
                                                  * take's, the knob's): they leave undo_rec_mod be */
static uint8_t undo_notes_only;                  /* (local fork) the next pattern stage holds its notes, not its
                                                  * lanes (a throw's: it writes notes alone, and a stage that small
                                                  * leaves the take its room) */
static uint8_t undo_t_xl;                        /* (local fork) undo_one's banner in t is a U_XL stage's */
static int lanes_get(int trk, int pt, lane_t *out, int max)   /* a pattern's lanes: how many (-1: more than max) */
{
    int n = 0;
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && pats.lane[k].trk == trk && pats.lane[k].pat == pt) {
            if (n < max)
                out[n] = pats.lane[k];
            n++;
        }
    return n > max ? -1 : n;
}
static void lanes_set(int trk, int pt, const lane_t *src, int n)   /* a pattern's lanes become these */
{
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && pats.lane[k].trk == trk && pats.lane[k].pat == pt) {
            int keep = 0;
            for (int i = 0; i < n; i++)
                keep |= src[i].param == pats.lane[k].param && lane_page(&src[i]) == lane_page(&pats.lane[k]);   /* (S9) */
            if (!keep)
                lclear(k);
        }
    for (int i = 0; i < n; i++) {
        int k = lalloc(trk, pt, src[i].param, lane_page(&src[i]) * PAGE_STEPS);
        if (k >= 0)
            memcpy(pats.lane[k].val, src[i].val, PAGE_STEPS);
    }
}
_Static_assert(NLANE <= 255, "an undo image's gen holds a lane's place in the pool (mod_lanes_get, undo_regs)");
/* (ours, S22) a MOD pattern's lanes: how many (-1: more than max); each lane's trk (its target) and pat (its pattern
 * and shape) as they are, and its gen, in the image, its place in the pool (the interrupt's generation is the live
 * lane's alone, lane_alloc's to bump): put back there, the page numbers the lanes as it did (mod_lanes_set) */
static int mod_lanes_get(int pt, lane_t *out, int max)
{
    int n = 0;
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && lane_is_mod(&pats.lane[k]) && lane_mod_pat(&pats.lane[k]) == pt) {
            if (n < max) {
                out[n] = pats.lane[k];
                out[n].gen = (uint8_t)k;
            }
            n++;
        }
    return n > max ? -1 : n;
}
static void mod_lanes_set(int pt, const lane_t *src, int n)   /* (ours, S22) a MOD pattern's lanes become these */
{
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && lane_is_mod(&pats.lane[k]) && lane_mod_pat(&pats.lane[k]) == pt) {
            int keep = 0;
            for (int i = 0; i < n; i++)
                keep |= src[i].trk == pats.lane[k].trk && src[i].param == pats.lane[k].param &&
                        lane_page(&src[i]) == lane_page(&pats.lane[k]);   /* (S9: a lane by its page too) */
            if (!keep)
                lclear(k);
        }
    for (int i = 0; i < n; i++) {                /* (a lane kept: its shape and values put back where it is) */
        int k = mod_lane_find(pats.lane, pt, lane_mod_tgt(&src[i]), src[i].param);
        if (k < 0)                               /* (a lane gone: back at its place in the pool when it is free) */
            k = lane_alloc_at(pats.lane, src[i].gen, src[i].trk, src[i].pat, src[i].param,
                              lane_page(&src[i]) * PAGE_STEPS);
        if (k >= 0) {
            pats.lane[k].pat = src[i].pat;
            memcpy(pats.lane[k].val, src[i].val, PAGE_STEPS);
        }
    }
}
/* (ours, S23; landing 6's final review) U_XL's room for MOD lanes: what the tracks' lanes (the locks, and across
 * kinds the Euclid lanes with them) leave of the image's UNDO_LANES, -1 when they alone overflow it. The locks come
 * first, so a change whose locks fit undoes them all whatever MOD lanes the tracks have (as before landing 6); the
 * MOD lanes then fill what is left in the pool's order.
 * Between a U_XL stage's two sides MOD lanes are only dropped, never added: an undo adds back the image's MOD lanes
 * not there (a kept one is left as it is), a redo drops those of the window not in the image (xl_mod_in) */
static int xl_room(uh_key_t k)
{
    int n = 0;
    for (int q = 0; q < NLANE; q++)
        n += xl_in(&pats.lane[q], k.trk, k.n, k.pt) && !lane_is_mod(&pats.lane[q]);
    return n > UNDO_LANES ? -1 : UNDO_LANES - n;
}
static int xl_mod_in(const lane_t *img, int n, const lane_t *l)   /* MOD lane l among an image's n lanes */
{
    for (int i = 0; i < n; i++)
        if (lane_is_mod(&img[i]) && img[i].trk == l->trk && img[i].param == l->param &&
            lane_mod_pat(&img[i]) == lane_mod_pat(l) && lane_page(&img[i]) == lane_page(l))
            return 1;
    return 0;
}
/* (ours, S1) a pattern's stage images it in proj_stage: its eight setting bytes, then its 256 steps through pat_st (a
 * quarter with no page reads as zeros; UNDO_PAT, pages.c). proj_stage is free here: every use is inside one call of the
 * undo's open, close or apply, none of which saves, restores or writes a resource, the other users of that buffer */
_Static_assert(UNDO_PAT <= sizeof proj_stage && TPAT_SET + NQUART * sizeof(page_t) == UNDO_PAT, "the pattern's image fits proj_stage");
static void undo_img_fill(int trk, int pt)
{
    const tpat_t *tp = &pats.pat[trk][pt];
    for (unsigned i = 0; i < TPAT_SET; i++)
        proj_stage[i] = ((const uint8_t *)tp)[i];
    for (int q = 0; q < NQUART; q++) {
        uint8_t *d = proj_stage + TPAT_SET + q * sizeof(page_t);
        if (pat_has(tp, q * PAGE_STEPS))
            memcpy(d, pst(tp, q * PAGE_STEPS), sizeof(page_t));
        else
            memset(d, 0, sizeof(page_t));
    }
}
static int undo_q_empty(int q)                   /* the image's quarter q holds nothing: it needs no page */
{
    const uint8_t *d = proj_stage + TPAT_SET + q * sizeof(page_t);
    for (unsigned i = 0; i < sizeof(page_t); i++)
        if (d[i])
            return 0;
    return 1;
}
static int undo_img_fits(int trk, int pt)        /* the pages the image needs (a quarter it fills that has none) are
                                                  * free, past another pattern's length (pat_pages_room), or are
                                                  * this pattern's own, an empty quarter's, let go */
{
    const tpat_t *tp = &pats.pat[trk][pt];
    int need = 0;
    for (int q = 0; q < NQUART; q++)
        need += !undo_q_empty(q) && !pat_has(tp, q * PAGE_STEPS);
    for (int q = 0; q < NQUART; q++)
        need -= undo_q_empty(q) && pat_has(tp, q * PAGE_STEPS);
    return need <= pat_pages_room(&pats, tp);
}
static void undo_img_put(int trk, int pt)        /* after an apply: the image back into the pattern, its settings never
                                                  * its page list, a quarter with steps through pat_stw, an empty one's
                                                  * page let go (pat_free_q zeroes it) */
{
    tpat_t *tp = &pats.pat[trk][pt];
    for (unsigned i = 0; i < TPAT_SET; i++)
        ((uint8_t *)tp)[i] = proj_stage[i];
    for (int q = 0; q < NQUART; q++)
        if (undo_q_empty(q))
            pat_free_q(&pats, tp, q);
    for (int q = 0; q < NQUART; q++)
        if (!undo_q_empty(q)) {
            step_t *d = pstw(tp, q * PAGE_STEPS);
            if (pat_has(tp, q * PAGE_STEPS))     /* (no page after all: the interrupt's recording took the last one) */
                memcpy(d, proj_stage + TPAT_SET + q * sizeof(page_t), sizeof(page_t));
        }
}
#define UARR_COND 1                               /* U_ARR's key n: the conductor's key and scale (a level of its own) */
#define UARR_METER 2                              /* (ours) U_ARR's key n: the time signature, with every length */
static lens_t met_lens;                          /* TIME SIGNATURE: every pattern's length as the list opened, and */
static uint8_t met_from = 0xFF;                  /* the signature then (0xFF: not changed since; list_open, an undo) */
static int undo_regs(uh_key_t k, uh_reg_t r[3], lane_t *lanes)   /* (local fork) a stage's regions (the same at open,
                                         * close and apply); a pattern's lanes, live as they are, into lanes' image */
{
    uint8_t *img = UNDO_CNT(lanes);
    int nl;
    switch (k.kind) {
    case U_PAT:
        undo_img_fill(k.trk, k.pt);
        r[0] = (uh_reg_t){proj_stage, UNDO_PAT, 0};
        if (!k.n)                                /* (more than UNDO_LANES at the start: the locks stay out of it) */
            return 1;
        memset(img, 0, UNDO_IMG);
        nl = lanes_get(k.trk, k.pt, lanes + 1, UNDO_LANES);
        img[0] = (uint8_t)nl;
        img[1 + (nl < 0 ? UNDO_LANES : nl) * sizeof(lane_t)] = 0xFFu;
        r[1] = (uh_reg_t){img, UNDO_IMG, 1};     /* (whole: a lane set comes back as it was, never mixed) */
        return 2;
    case U_SOUND:
        r[0] = (uh_reg_t){&proj.trk[k.trk], (uint16_t)(k.n * sizeof(trk_t)), 0};
        return 1;
    case U_MASTER:
        r[0] = (uh_reg_t){proj.master, NMS, 0};
        return 1;
    case U_XL: {                                 /* (local fork) the lanes a sound change clears: every lock or POOL
                                                  * lane of the tracks (k.pt UXL_POOL: the pools alone; UXL_KIND:
                                                  * across kinds, the Euclid lanes too), as one image (count
                                                  * first, 255: more than UNDO_LANES - a track with more locks
                                                  * than that has them in no stage); (ours, S23) then the MOD lanes on
                                                  * them in the pool's order while room is left (xl_room) */
        int nl = 0, room = xl_room(k), left = room;
        memset(img, 0, UNDO_IMG);
        for (int q = 0; room >= 0 && q < NLANE; q++) {
            const lane_t *l = &pats.lane[q];
            if (xl_in(l, k.trk, k.n, k.pt) && (!lane_is_mod(l) || left-- > 0)) {
                lanes[1 + nl] = *l;
                lanes[1 + nl].gen = (uint8_t)q;   /* (its place in the pool: mod_lanes_get's) */
                nl++;
            }
        }
        img[0] = (uint8_t)(room < 0 ? 255 : nl);
        img[1 + (room < 0 ? UNDO_LANES : nl) * sizeof(lane_t)] = 0xFFu;
        r[0] = (uh_reg_t){img, UNDO_IMG, 1};
        return 1;
    }
    case U_MOD:                                  /* (ours, S22) the MOD patterns and the scenes' MOD column (one run:
                                                  * project.c's assert), and MOD pattern k.pt's lanes when k.n */
        r[0] = (uh_reg_t){pats.mod, (uint16_t)(sizeof pats.mod + sizeof pats.scene_mod), 0};
        if (!k.n)
            return 1;
        memset(img, 0, UNDO_IMG);
        nl = mod_lanes_get(k.pt, lanes + 1, UNDO_LANES);
        img[0] = (uint8_t)nl;
        img[1 + (nl < 0 ? UNDO_LANES : nl) * sizeof(lane_t)] = 0xFFu;
        r[1] = (uh_reg_t){img, UNDO_IMG, 1};     /* (whole, as U_PAT's: a lane set comes back as it was) */
        return 2;
    default:
        if (k.kind == U_ARR && k.n == UARR_METER) {   /* (ours) every length as it is, then the song (its meter),
                                                  * both in the lanes image (UNDO_CNT(lanes): they fit), never the live
                                                  * song: an apply then changes no live byte, and undo_one writes the
                                                  * lengths before the meter (the sequencer's latch reads them) */
            lens_get(&pats, (lens_t *)img);
            memcpy(img + sizeof(lens_t), &pats.song, sizeof pats.song);
            r[0] = (uh_reg_t){img, sizeof(lens_t) + sizeof pats.song, 0};
            return 1;
        }
        r[0] = (uh_reg_t){&pats.song, sizeof pats.song, 0};
        r[1] = (uh_reg_t){pats.scene, sizeof pats.scene, 0};
        r[2] = (uh_reg_t){pats.weave, sizeof pats.weave, 0};
        return 3;
    }
}
static int undo_close(lane_t *lanes)              /* (local fork) the stage open, done: what it changed is kept (lanes:
                                                   * UNDO_BUF, the caller's, so the stack holds one); a take still
                                                   * recording stays whole (its undo takes all of it). 0: it changed
                                                   * nothing and is gone */
{
    uh_key_t k;
    uh_reg_t r[3];
    if (!uh_open_key(&k))
        return 1;
    if (undo_take && rec_live()) {
        uh_keep_full();
        return 1;
    }
    return uh_close(r, undo_regs(k, r, lanes));
}
/* ROTATE's count and what it turns. rot_snd: a kit's sound shown alone, else (0xFF) the whole pattern. rot_c is the
 * count for the pattern and sound whose key is rot_k (rot_key): kept through other edits (a changed length: on from
 * there), 0 for another key or a loaded project. smv.d is the part of it the open stage can still take back exactly
 * (rot_now; recording: none, each click starts from the pattern as it is, with what was recorded since). */
static int16_t rot_c;
static uint16_t rot_k;
static int rot_snd(void) { return is_drum(sel_trk()) ? ui.in.dsound % NDRUM : 0xFF; }
static uint16_t rot_key(void) { return (uint16_t)((sel_trk() * NPATT + cur_pat(sel_trk())) << 8 | rot_snd()); }
static int rot_open(void)                    /* a ROTATE preview is open on the key the count belongs to (a kit's whole-kit
                                              * SEL rotation too: the tag counts it on the sound shown) */
{
    return smv.on && smv.rot && smv.rk == rot_k;
}
static int rot_now(void)
{
    return rot_open() && !seq.rec && smv.snd == rot_snd() && smv.rk == rot_key() ? smv.d : 0;
}
static void rot_fold(void)                   /* a ROTATE preview ends (any way): its offset is the count's now, kept inside
                                              * the pattern's length */
{
    if (rot_open()) {
        const int n = snd_len((smv.rk >> 8) / NPATT, (smv.rk >> 8) % NPATT, smv.rk & 0xFF);   /* (a sound's own) */
        rot_c = (int16_t)((rot_c + smv.d) % n);
    }
}
/* smv's lifetime, in one place each. A stage (on, copy, snd, rot, rk, pg, src, strk, spt, d) is one open preview:
 * mv_begin or act_paste opens it, mv_stop ends it mid-gesture (another edit, undo, undo_aside, a load: the caller
 * closes the stage; a take's write, mv_written: the next edit does). The gesture (keys, set, base, first, d0) lives
 * from the first OCT (or the paste) until the last original key is let go, a fresh key goes down with none held, a bar
 * change, ed_end or a load: mv_end (or after_load's mv_forget) clears every field there and nowhere else. Mid-gesture
 * only do_undo narrows it (d or set), and mv_begin carries it on. ROTATE's preview is a stage with no gesture (no
 * keys): pat_rotate opens it, every end above closes it, and rot_fold (the one place) hands its offset to rot_c; rot_c
 * is cleared by pat_rotate (another key) and after_load. */
static void mv_stop(void)                    /* (the preview ends; the open stage is the caller's to close) */
{
    rot_fold();
    smv.on = 0;
}
static void mv_forget(void) { memset(&smv, 0, sizeof smv); }   /* (the gesture is over: nothing of it outlasts it) */
/* a write the open stage did not make (a take's, from the interrupt: seq.note_dirty) ends its preview: the stage stays
 * open and holds the write, and the next click or OCT starts from the pattern as it is (mv_put rebuilds from the
 * stage's image, which has none of it). Final review C1: a ROTATE click made during a take kept its stage open past
 * the take's end, and the next click rebuilt the pattern without what was recorded since */
static void mv_written(void)
{
    if (smv.on && seq.note_dirty)
        mv_stop();
}
static void mv_end(void)                     /* (a move/paste preview commits: its open stage closes, the gesture ends) */
{
    if (smv.on) {
        const int back = !smv.copy && smv.d == 0;
        rot_fold();
        smv.on = 0;
        if (back)                                /* (back at its offset zero: nothing to undo; the stage goes) */
            (void)uh_abort();
        else {
            lane_t lanes[UNDO_BUF];
            (void)undo_close(lanes);
        }
    }
    mv_forget();
}
static uint8_t undo_join_next;               /* (local fork) the next stage opened joins the one open now */
static void undo_join(void)   /* (local fork) the next stage opened is joined to the one open (one undo takes both;
                               * a group is two stages at most) */
{
    undo_join_next = 1;
}
static void undo_run(int kind, int trk, int n, int pt, uint32_t ms)   /* before a change: the stage open goes on (the
                                                  * same, touched within ms), or a new one starts */
{
    uint32_t now = plat_ms();
    lane_t lanes[UNDO_BUF];
    uh_reg_t r[3];
    uh_key_t k;
    int join = undo_join_next, nr, below;
    if (undo_browse != BR_LOAD)                  /* (another edit: a browse ends) */
        undo_browse = 0;
    const int moved = smv.on;                    /* (steps moved: their stage is theirs alone) */
    if (moved)
        mv_stop();
    undo_join_next = 0;                          /* (merged into the open stage, or spent below) */
    if (!moved && uh_open_key(&k) && k.kind == kind && k.trk == trk && (kind == U_PAT || k.n == n) && k.pt == pt &&
        (now - undo_t < ms || (undo_rec_own && undo_rec_mod))) {   /* (ours, S22: a MOD take's knob, its own stage
                                                  * open: the take's whole, however long between its moves) */
        undo_t = now;
        undo_notes_only = 0;
        dirty_allow();
        return;
    }
    below = undo_close(lanes);                   /* (0: it changed nothing and is gone) */
    undo_take = 0;
    if (!undo_rec_own)                           /* (ours, S22) another edit's stage above a MOD take's: the take's
                                                  * next write opens a stage of its own (mod_knob) */
        undo_rec_mod = 0;
    k = (uh_key_t){(uint8_t)kind, (uint8_t)trk, (uint8_t)n, (uint8_t)pt};
    if (kind == U_PAT)                           /* n: the stage has the pattern's locks */
        k.n = !undo_notes_only && lanes_get(trk, pt, lanes + 1, UNDO_LANES) >= 0;
    undo_notes_only = 0;
    nr = undo_regs(k, r, lanes);
    if (join && below)                           /* (the stage below went: no group to join) */
        k.kind |= UH_JOIN;
    uh_open(k, r, nr);
    undo_t = now;
    dirty_allow();
}
static void undo_pat(int trk, int pt, uint32_t ms)
{
    if (is_seqt(trk))
        undo_run(U_PAT, trk, 0, pt, ms);
}
/* "-" (no pattern) said, with where the pattern is picked from the page shown: Steps' KNOB 1, Arrange's KNOB 4 (a
 * sound page's KNOB 1 is a sound's) */
static void say_nopat(void)
{
    say_no_bb(S_NO_PATTERN, ui.page == P_STEPS ? S_TURN_KNOB_1 : ui.page == P_ARRANGE ? S_TURN_KNOB_4
                         : ui.page == P_BAR ? S_STEPS_KNOB_1 : S_SEQ_THEN_KNOB_1);   /* (Feel's KNOB 1 is GROOVE) */
}
/* (ours, R12) a kit's sound pages on "-": a white key down, playing (KM_PLAY) -- with it a knob, PRESET or SEL would
 * have been a step's edit there */
static int kit_none_held(void)
{
    if (!kit_none_page())
        return 0;
    for (int k = 0; k < NKEYS; k++)
        if ((ui.keys >> k & 1u) && ui.kmode[k] == KM_PLAY && ordinal(WHITE_K, 16, k) >= 0)
            return 1;
    return 0;
}
/* (ours, R11) the one way to the pattern an edit writes: track trk's pattern in this scene, its U_PAT stage opened (a
 * run of ms; 0 a stage of its own), and the pattern's number returned -- the only one the caller may write. -1 with
 * nothing opened: a track with no patterns, or a stopped one ("-": NO PATTERN said). tpat() is const: a write reaches
 * a pattern through this, and tools/lint_pattern_none.py refuses cur_pat()/tpat() on the way to a write */
static int pat_edit(int trk, uint32_t ms)
{
    if (!is_seqt(trk))
        return -1;
    if (pat_none(trk)) {
        say_nopat();
        return -1;
    }
    undo_pat(trk, cur_pat(trk), ms);             /* lint_none: the gate itself */
    return cur_pat(trk);
}
static uint8_t undo_kit_load;                     /* (a kit load's stage, and any sound's Band loads: its key's pt 1, so no
                                                   * knob's stage runs on from it, nor it from one: custom is that step's
                                                   * kit) */
static void undo_sounds(int first, int n)         /* tracks first.. (n of them) before a change to their sound (a
                                                  * take's stage stays whole: undo_close keeps it, so one undo takes
                                                  * all of the take) */
{
    undo_run(U_SOUND, first, n, undo_kit_load || undo_browse == BR_LOAD, UNDO_RUN_MS);
}
static void undo_sound(int trk) { undo_sounds(trk, 1); }
/* (local fork) the stage the next undo takes is the take's own pattern: open, kept whole, or under undone stages
 * (an undo mid-take leaves it undone, and then nothing may join it) */
static int undo_newest_is_take(void)
{
    uh_key_t k;
    return uh_peek(0, &k) && k.kind == U_PAT && k.trk == undo_rec_trk && k.pt == undo_rec_pat;
}
/* (local fork) a stage for what a take writes besides its first pattern (a throw's pattern, the pattern a pick or a
 * scene change moved it to): joined to the take's when that is the newest stage, so one undo takes both; its own
 * level otherwise. take: the take goes on here (kept whole); 0: it does not (a throw's: it closes into a small
 * patch as soon as the throw is let go, so the take keeps its room) */
static void undo_take_more(int trk, int pt, int take)
{
    int theirs = undo_newest_is_take();
    if (take)
        undo_take = 0;                           /* (the pattern it leaves gets no more writes: it closes into a
                                                  * patch, not a whole copy) */
    else
        undo_notes_only = 1;                     /* (a throw's stage: its notes alone, 782 B not 2,534) */
    if (theirs)
        undo_join();
    undo_pat(trk, pt, UNDO_REC_MS);              /* lint_none: a take's own pattern, named by its caller */
    if (take)
        undo_take = 1;                           /* (the take goes on here: kept whole while it does) */
}
static void undo_shut(void)                      /* (local fork) a throw's stage, closed here: its notes alone (one
                                                  * region: no lanes buffer, so the input frame stays small), so it
                                                  * shrinks to its patch at once and the take keeps its room */
{
    uh_key_t k;
    uh_reg_t r[1];
    if (!uh_open_key(&k) || k.kind != U_PAT || !k.n || k.trk != AUX_PUNCH)
        return;
    undo_img_fill(k.trk, k.pt);
    r[0] = (uh_reg_t){proj_stage, UNDO_PAT, 0};
    uh_close(r, 1);
}
static void undo_master(void)
{
    undo_run(U_MASTER, 0, 0, 0, UNDO_RUN_MS);
}
static void undo_arr(void)                        /* before a change to the song, the scenes or the weave */
{
    undo_run(U_ARR, 0, 0, 0, UNDO_RUN_MS);
}
static void undo_mod(int pt, int lanes, uint32_t ms)   /* (ours, S22) before a MOD edit: MOD pattern pt, with its lanes
                                                  * (lanes 1) or the patterns and the scenes' column alone (0) */
{
    undo_run(U_MOD, 0, lanes, pt, ms);
}
static void undo_handover(int from, int to)       /* before a clear of the scene playing, which hands over to scene to
                                                  * at once: U_ARR's key trk and pt, from + 1 and to + 1 (0: no
                                                  * handover), so its undo plays from again and its redo to (owner,
                                                  * 2026-12-05: the clear changed which scene plays) */
{
    undo_run(U_ARR, from + 1, 0, to + 1, UNDO_RUN_MS);
}
static void undo_xl(int first, int n, int mode)   /* (local fork) before the lanes a sound change clears (undo_join
                                                  * first: one undo takes both): a sound taking the tracks' (a lock or
                                                  * a pool; across kinds, its Euclid too) or a track leaving the random
                                                  * player's (UXL_POOL) */
{
    undo_run(U_XL, first, n, mode, UNDO_RUN_MS);
}
static void undo_cond(void)                       /* (local fork) before the conductor's key or scale: they are the
                                                  * scene's (apply_brain writes them there), so the scene undoes */
{
    undo_run(U_ARR, 0, UARR_COND, 0, UNDO_RUN_MS);
}
/* (ours) before a change of the time signature: a stage of the song (the meter) and every pattern's length, so an undo
 * and a redo give both back exactly. Upstream swaps the song back and re-fits the lengths from the meter it swapped
 * out, which is no inverse: a 256-step pattern made 252 by 7/4 comes back as 144 (9 bars of 28 taken as 9 of 16), a
 * 12-step one left alone in 4/4 and taken as a bar of 3/4 as 16. The steps past a shortened end are not in it (the
 * spec's "Undo (ours)": on a full pool a later write may take their page) */
static void undo_meter(void)
{
    undo_run(U_ARR, 0, UARR_METER, 0, UNDO_RUN_MS);
}
static void undo_aside(void)                      /* (local fork) before a saved change the history leaves out (a
                                                  * mute, a kit sound's mute, a pattern pick: performance, owner
                                                  * 2026-11-12): the stage open is done first, so its diff never holds
                                                  * this change (a take recording stays open: no scene bytes in it) */
{
    lane_t lanes[UNDO_BUF];
    if (smv.on)
        mv_stop();
    ui.in.held_pg = 0;
    (void)undo_close(lanes);
    dirty_allow();
}
static void weave_apply(int t);
/* (local fork) after a U_ARR undo or redo: the engine follows the fields of the playing scene the stage changed
 * (was: the scene before it). The rest play on as they are: a stage's diff holds only what its own edit changed
 * (a mute or a pick closes the stage open first, undo_aside), so nothing made since is taken back. Upstream copied
 * the whole live scene back over the slot for that, which also made an edit to the playing scene (PASTE SCENE, COPY
 * TO EMPTY) undo to nothing */
static void scene_follow(const scene_t *was)
{
    const scene_t *c = &pats.scene[cur_scene()];
    for (int t = 0; t < NSEQT; t++)
        if (c->pat[t] != was->pat[t]) {
            if (c->pat[t] == PAT_NONE || was->pat[t] == PAT_NONE) {   /* (ours) into "-": nothing cued, the line's
                                                  * flag stops it; out of it as pattern_step: that pattern from step 1 */
                seq.pcue[t] = 0xFF;
                if (c->pat[t] != PAT_NONE && c->pat[t] % NPATT != cur_pat(t))
                    seq_cue_pattern(&seq, t, c->pat[t] % NPATT);
            } else if (playing() && c->pat[t] % NPATT == cur_pat(t))
                seq.pcue[t] = 0xFF;              /* back to the one playing: nothing to cue (pattern_pick's rule) */
            else
                seq_cue_pattern(&seq, t, c->pat[t] % NPATT);
            ui.in.bar = 0;
        }
    if (c->mute != was->mute)
        seq.mute = c->mute;                      /* (a solo is the mixer's: it leaves the scene's mutes alone) */
    for (int k = 0; k < NKITM; k++)
        if (c->kmute[k] != was->kmute[k])
            seq.kmute[k] = c->kmute[k];
    if (c->brain_key != was->brain_key || c->brain_scale != was->brain_scale) {
        proj.trk[AUX_BRAIN].par[TP_E2] = c->brain_key % 12u;
        proj.trk[AUX_BRAIN].par[TP_E3] = c->brain_scale % NBS;
        apply_brain();
    }
    if (c->brain_deg != was->brain_deg)
        seq.brain_deg = c->brain_deg;
    if (c->weave != was->weave) {
        seq.wv_ppat = (uint8_t)(c->weave % NPATT);
        for (int t = 0; t < NSEQT; t++)
            weave_apply(t);
    }
}
/* (local fork) one stage of the history: peek it, apply it, run its follow-up, and write its banner into t (a
 * group's lower stage is what it says: undoing, that one comes last and overwrites; redoing, it comes first and the
 * upper's does not) */
static int undo_one(int redo, lane_t *lanes, char *t)   /* 1: it needed pages that are not free, and changed nothing */
{
    char b[24];
    uh_reg_t r[3];
    uh_key_t k;
    scene_t live;
    uint32_t used_was = 0;                       /* (the scenes that exist, before the undo or redo: a redo of a
                                                  * key's scene plays it) */
    int nr, cn;
    if (!uh_peek(redo, &k))
        return 0;
    b[0] = 0;
    live = pats.scene[cur_scene()];
    for (int i = 0; i < NSCENE; i++)
        used_was |= (uint32_t)pats.scene[i].used << i;
    nr = undo_regs(k, r, lanes);                 /* (the lanes live first: a swap stage takes them) */
    cn = ((k.kind == U_PAT || k.kind == U_MOD) && k.n) || k.kind == U_XL ? *UNDO_CNT(lanes) : 0;
    uh_apply(redo, r, nr);
    if (k.kind == U_PAT && !undo_img_fits(k.trk, k.pt)) {   /* (ours, S1) the stage applied to the image needs more
                                                  * pages than the pool has: applied back the other way, so its bytes and
                                                  * the cursor are as they were */
        uh_apply(!redo, r, nr);
        return 1;
    }
    switch (k.kind) {
    case U_PAT: {
        int nl = *UNDO_CNT(lanes);
        undo_img_put(k.trk, k.pt);
        if (k.n && cn <= UNDO_LANES && nl <= UNDO_LANES)   /* (more than UNDO_LANES now: the locks left as they are) */
            lanes_set(k.trk, k.pt, lanes + 1, nl);
        trk_pat(b, k.trk, k.pt);
        break;
    }
    case U_SOUND:
        proj.trk[AUX_BRAIN].par[TP_E2] = pats.scene[cur_scene()].brain_key % 12u;   /* (the key and scale are the
                                                  * scene's: apply_brain below must not write a restored one into it) */
        proj.trk[AUX_BRAIN].par[TP_E3] = pats.scene[cur_scene()].brain_scale % NBS;
        for (int i = 0; i < k.n; i++) {
            int tr = k.trk + i;
            engine_set_all(tr);
            if (tr < NSEQT)
                weave_apply(tr);             /* (the weave is the track's sound) */
            if (is_aux(tr))
                apply_aux(tr);
        }
        apply_brain();
        if (grp_index(ui.page) < 0)              /* (a kit has a page more under ENV: off it, back to the first) */
            ui.page = (uint8_t)grp_page(page_group(ui.page), 0);
        if (k.pt)                                /* (a load undone or redone: another sound than Band's pick, whatever
                                                  * its name; a knob's or OCT's leaves the pick. Each undone moves
                                                  * its bit up one, each redone down: the pick's own redone, bit 0.
                                                  * Past seven undone the bit is gone: the factory sound's place
                                                  * shows, redone or not) */
            ui.preset_own = (uint8_t)(redo ? ui.preset_own >> 1 : ui.preset_own << 1);
        if (k.n > 1)
            s_cat(bpe_cat(s_cat(b, TRACK_NAME[k.trk]), S_TO_2), TRACK_NAME[k.trk + k.n - 1]);
        else
            bpe_cat(s_cat(b, TRACK_NAME[k.trk]), S_SOUND_3);
        break;
    case U_MASTER:
        engine_master_all();
        bpe_cat(b, S_MASTER);
        break;
    case U_XL: {                                 /* the lanes the sound change cleared: cleared first, so a redo is
                                                  * exact too (it only re-adds); (ours, S23) a MOD lane only as
                                                  * xl_room says: never one the change kept */
        int nx = *UNDO_CNT(lanes);
        if (cn <= UNDO_LANES && nx <= UNDO_LANES) {
            int room = xl_room(k);               /* (the pool as the image read it before it was applied) */
            for (int q = 0; q < NLANE; q++) {
                const lane_t *l = &pats.lane[q];
                if (!xl_in(l, k.trk, k.n, k.pt))
                    continue;
                if (!lane_is_mod(l) || (room-- > 0 && redo && !xl_mod_in(lanes + 1, nx, l)))
                    lclear(q);
            }
            for (int i = 0; i < nx; i++) {
                const lane_t *l = lanes + 1 + i;
                int q;
                if (lane_is_mod(l) && mod_lane_find(pats.lane, lane_mod_pat(l), lane_mod_tgt(l), l->param) >= 0)
                    continue;                    /* (a MOD lane the change kept: as it is) */
                q = lane_alloc_at(pats.lane, l->gen, l->trk, l->pat, l->param, lane_page(l) * PAGE_STEPS);
                if (q >= 0)
                    memcpy(pats.lane[q].val, l->val, PAGE_STEPS);
            }
        }
        bpe_cat(s_cat(b, TRACK_NAME[k.trk]), S_LOCKS_2);
        break;
    }
    case U_MOD: {                                /* (ours, S22) the lanes through lane_alloc / lane_clear (lane_epoch),
                                                  * and the engine plans them again from where the pattern is */
        int nl = *UNDO_CNT(lanes);
        if (k.n && cn <= UNDO_LANES && nl <= UNDO_LANES)
            mod_lanes_set(k.pt, lanes + 1, nl);
        seq.mod_edit = 1;
        num_s((uint32_t)k.pt % NPATT + 1u, bpe_cat(b, S_MOD_P_2));
        break;
    }
    default: {
        int cur = cur_scene(), was = (int)(used_was >> cur & 1u), to = cur;
        scene_t *c = &pats.scene[cur];
        if (k.n == UARR_METER) {                 /* (ours) the time signature: the stage applied to its image alone
                                                  * (undo_regs), the lengths written back exactly, then the song with
                                                  * its meter byte last -- the list's order: the sequencer's latch
                                                  * (seq.c meter_latch, in the audio interrupt on this core: a compiler
                                                  * barrier orders the stores for it) reads the lengths. No scene bytes
                                                  * in the stage, nothing for the scene to follow */
            const uint8_t *im = UNDO_CNT(lanes), *sg = im + sizeof(lens_t);
            const size_t mo = offsetof(song_t, meter);
            lens_set(&pats, (const lens_t *)im);
            __asm__ volatile("" ::: "memory");
            memcpy(&pats.song, sg, mo);
            memcpy((uint8_t *)&pats.song + mo + 1u, sg + mo + 1u, sizeof pats.song - mo - 1u);
            __asm__ volatile("" ::: "memory");
            pats.song.meter = sg[mo];
            met_from = 0xFF;                     /* (defensive: list_open resets it too, and no undo reaches an open
                                                  * list's turns) */
            ui.in.bar = 0, ui.in.bar_cut = 0xFF; /* (as the list's change) */
            bpe_cat(b, S_TIME_SIGNATURE);
            break;
        }
        if (k.trk) {                             /* a clear's handover: the scene it left plays again, at once (the
                                                  * redo: the one it handed over to) */
            to = (redo ? k.pt : k.trk) - 1;
            if (to < NSCENE && pats.scene[to].used) {
                engine_scene(to, SCENE_NOW);
                proj.scene = (uint8_t)to;
            } else
                to = cur;
        } else if (was && !c->used) {            /* a scene the change made is gone with it: the one it was made
                                                  * over plays again, as a cleared scene's key hands over */
            to = -1;
            if (ui.scene_from < NSCENE && ui.scene_from != cur && pats.scene[ui.scene_from].used)
                to = ui.scene_from;              /* (the scene it was made from) */
            for (int d = 1; d < NSCENE && to < 0; d++)
                if (cur - d >= 0 && pats.scene[cur - d].used)
                    to = cur - d;
                else if (cur + d < NSCENE && pats.scene[cur + d].used)
                    to = cur + d;
            if (to >= 0) {
                engine_scene(to, SCENE_NOW);
                proj.scene = (uint8_t)to;
            } else
                to = cur;                        /* (nothing to hand over to: the only scene back, or none) */
        } else if (was)                          /* the engine follows what the stage changed in the scene playing */
            scene_follow(&live);                                        /* (the scene playing didn't exist before: the stage's own restore
                                                  * or removal stands, and the song may be playing it) */
        if (seq.cue < NSCENE && !pats.scene[seq.cue].used)
            engine_scene(to, SCENE_BAR);         /* (a cue on a scene the undo took: off, the one playing stays) */
        if (redo && to == cur) {                 /* a scene the redo brings back plays, as its key would (while
                                                  * playing, cued at the bar line; two in one stage: nowhere) */
            int n = -1, cnt = 0;
            for (int i = 0; i < NSCENE; i++)
                if (pats.scene[i].used && !(used_was >> i & 1u))
                    n = i, cnt++;
            if (cnt == 1) {
                engine_scene(n, playing() ? SCENE_AT[scene_at()] : SCENE_NOW);
                proj.scene = (uint8_t)n;
            }
        }
        if (ui.name_slot > pats.song.len)
            ui.name_slot = pats.song.len;
        bpe_cat(b, k.n == UARR_COND ? S_COND_KEY : S_SONG_AND_SCENES);
        break;
    }
    }
    if (redo ? (!t[0] || undo_t_xl) : !(k.kind == U_XL && t[0])) {   /* (a group says what its lower stage says,
                                                  * unless that is a U_XL: then the sound's) */
        int i = 0;
        while ((t[i] = b[i]) != 0)
            i++;
        undo_t_xl = (uint8_t)(k.kind == U_XL);
    }
    return 0;
}
static void browse_back(void)                    /* before a sound loads: in a turn of a browse, its step taken back, so the
                                                  * sound and the locks it started from are what the load goes over and
                                                  * its stage keeps. Quietly: no message, and the sound's bytes in the
                                                  * project alone, the load's engine_set_all the engine's only one: until
                                                  * then a step that plays can put a lock given back here on the sound
                                                  * still playing, the last one tried; the load ends that. What it leaves
                                                  * to redo goes as the load's stage opens */
{
    lane_t lanes[UNDO_BUF];
    uh_reg_t r[3];
    uh_key_t k;
    char t[24];
    const int was = undo_browse;
    if (!(was & BR_TURN))
        return;
    undo_browse = BR_LOAD;
    if (was & BR_TOP && uh_peek(0, &k)) {
        const int locks = uh_joined(0);
        uh_apply(0, r, undo_regs(k, r, lanes));
        if (locks)
            undo_one(0, lanes, t);
    }
}
static void do_undo(int redo)
{
    char t[24];
    lane_t lanes[UNDO_BUF];
    uh_key_t k;
    if (smv.on && !redo)
        smv.d = 0;                               /* (the open preview undone: its steps are back where this stage began) */
    else
        smv.set = 0;                             /* (another stage undone or redone: the next move starts from the steps
                                                  * shown, its keys kept) */
    mv_stop();                               /* (an open move/paste preview's stage is this undo's, closed here) */
    if (!smv.keys)
        mv_forget();                             /* (no original key down: the gesture, a paste's too, is over) */
    (void)undo_close(lanes);
    if (!uh_peek(redo, &k)) {
        say_no_bs(redo ? S_NOTHING_TO_REDO : S_NOTHING_TO_UNDO, 0);
        return;
    }
    t[0] = 0;
    {
        int more, done = 0, no = 0;
        do {                                     /* undoing: the upper stage first, then the one it is joined to; redoing:
                                                  * the lower first, then any joined to it */
            more = redo ? 0 : uh_joined(0);
            no = undo_one(redo, lanes, t);
            done += !no;
            if (redo)
                more = uh_joined(1);
        } while (more && !no);
        if (no) {                                /* (ours, S1) NO ROOM: a joined pair changes both or neither, so the
                                                  * stage already applied is taken back */
            char u[24];
            if (done)
                undo_one(!redo, lanes, u);
            say_no_bb(S_NO_ROOM, S_THE_PATTERNS_ARE_FULL);
            return;
        }
    }
    undo_t = 0;                                  /* (no edit goes on with it) */
    undo_rec_mod = 0;                            /* (ours, S22) a MOD take's next move opens a stage of its own */
    undo_browse = 0;
    dirty_allow();
    mark_dirty();
    say_bs(redo ? S_REDO : S_UNDO, t);
}

/* -------------------------------------------------------- transport --- */
#define PLAY_TWICE_MS 400u
/* a take, or step record, owns the white keys from here: a step held or pressed before it is dropped, so its release
 * writes nothing - not a toggle, not a paste - and the one stage the take opens is not split */
static void steps_let_go(void)
{
    ed_end();                                    /* (its steps, the editor over them, a step list and every release still
                                                  * armed for them go: a step held or pressed before the take writes
                                                  * nothing - not a toggle, not a paste - and the one stage the take
                                                  * opens is not split) */
    ui.in.held_used = 1;
    ui.in.held_multi = 0;
    ui.touched = -1;
}
/* the count-in: REC's knobs; 0, 1 or 2 bars, or CIN_NOTE: the transport waits for the first note, which lands on step 1 */
static void rec_begin(void)                      /* a take: one undo for it (and the punches close after it) */
{
    steps_let_go();
    undo_rec_mod = 0;
    if (sel_trk() == AUX_WEAVE) {                /* (local fork) a WEAVE take writes pats.weave: the arrangement's
                                                  * stage, which holds it */
        undo_run(U_ARR, 0, 0, 0, UNDO_REC_MS);
        undo_take = 1;
    } else if (mod_sel()) {                      /* (ours, S22) a MOD take: its stage opens at its first move
                                                  * (mod_knob), not on T1's pattern (sel_trk's, unused there) */
        undo_take = 0;
        undo_rec_trk = (uint8_t)AUX_MOD;
    } else {
        undo_pat(sel_trk(), cur_pat(sel_trk()), UNDO_REC_MS);   /* lint_none: a take's stage; on "-" the sequencer writes nothing (trk_off), it stays empty */
        undo_take = (uint8_t)is_seqt(sel_trk());   /* kept whole while it records (undo_close) */
        undo_rec_trk = (uint8_t)sel_trk();
        undo_rec_pat = (uint8_t)cur_pat(sel_trk());   /* lint_none: the take's pattern, as the stage above */
    }
    seq_rec(&seq, !playing() && count_in() == CIN_NOTE ? 2 : 1);
}
static uint8_t rec_use;                          /* the REC press did something else (a key, a knob): its release is not
                                                  * a tap but ends the take, as it always did (ours: upstream's
                                                  * 7f53fee3 latches a release under REC_TAP_MS whatever was done
                                                  * under the press, so a quick punch-in's take ran on, and REPLACE
                                                  * erased the steps it passed) */
static void rec_end(void)
{
    undo_t = plat_ms();
    seq_rec(&seq, 0);
    if (smv.on)                                  /* (a move/rotate preview opened during the take ends with it, whatever
                                                  * wrote under it: a lock at the value its parameter already had sets
                                                  * no note_dirty and runs no undo_run. The stage stays open and holds
                                                  * the take's writes; the next click starts from the pattern as it is.
                                                  * rec_begin's steps_let_go and undo_run leave none open at the start,
                                                  * and inside the take rot_now continues none. Final review C1
                                                  * residual) */
        mv_stop();
}
static void rec_off(void)
{
    ui.rec_latched = 0;
    ui.rec_held = 0;
    rec_use = 0;
    if (rec_live())
        rec_end();
}
/* the song from the slot the Song page picked (its first when the pick is past the song), as that page's PLAY starts
 * it: the slot's scene, from the top. `start` runs the transport here — stopping one that is already going, so a
 * press mid-song starts it again rather than stopping; the Song page's own PLAY leaves the start
 * to play_press()'s tail, after its REC handling. GLO + PLAY asks for the start (input). 0: there is no song, and
 * the message is the page's */
static int song_play(int start)
{
    int k;
    if (!pats.song.len) {
        say_no_bb(S_NO_SONG, ui.page == P_SONG ? S_PRESS_A_WHITE_KEY : BPE_NULL);
        return 0;
    }
    k = ui.name_slot < pats.song.len ? ui.name_slot : 0;
    if (start) {                                 /* the sequencer's own restart, in one request: the main loop must
                                                  * not publish the slot itself, or a bar line between those writes
                                                  * and the stop advances it (seq_test's song-start) */
        engine_song_start(k);
        if (rec_live() || ui.rec_latched)
            rec_off();                           /* (the take ends with the restart, as with a plain stop) */
        return 1;
    }
    seq.song_on = 1;
    seq.song_pos = (uint8_t)k;
    seq.song_rep = 0;
    engine_scene(pats.song.slot[k].scene % NSCENE, 0);
    return 1;
}
static void play_press(void)
{
    uint32_t now = plat_ms();
    int twice = now - ui.play_t < PLAY_TWICE_MS, rec_down = ui.btn >> B_REC & 1u;
    ui.play_t = now;
    if (playing()) {
        if (rec_down) {                          /* REC + PLAY while playing: recording stays on */
            ui.rec_latched = 1;
            ui.btn_used |= 1u << B_REC;
            rec_begin();
            say_bb(S_RECORDING, S_PRESS_REC_TO_STOP);
            return;
        }
        engine_transport(0);
        rec_off();
        return;
    }
    if (ui.page == P_SONG && (ui.btn >> B_SEQ & 1u) && !rec_down) {   /* SEQ + PLAY on Song: loop the change into the
                                                                       * slot picked */
        char t[24];
        int k;
        ui.btn_used |= 1u << B_SEQ;
        if (!pats.song.len) {
            say_no_bb(S_NO_SONG, S_PRESS_A_WHITE_KEY);
            return;
        }
        k = ui.name_slot < pats.song.len ? ui.name_slot : 0;
        seq_loop_change(&seq, k, loop_lead);
        num_s((uint32_t)pats.song.slot[k].scene % NSCENE + 1u, bpe_cat(num_s((uint32_t)loop_lead, t), S_BARS_INTO_S));
        say_bs(S_LOOPING, t);
        return;
    }
    if (ui.page == P_SONG) {
        if (!song_play(0))                       /* (from the slot picked, SLOT, else the first) */
            return;
    } else if (!twice)
        seq.song_on = 0;
    if (rec_down) {                              /* REC + PLAY stopped: live recording from step 1, at once */
        ui.btn_used |= 1u << B_REC;
        ui.rec_armed = 0;
        ui.rec_latched = 1;
        seq.count_in = (uint8_t)(count_in() == CIN_NOTE ? 0 : count_in());
        rec_begin();
        if (count_in() == CIN_NOTE)
            say_bb(S_RECORDING, S_PLAY_A_NOTE_TO_START);
        else
            say_bb(seq.count_in ? S_COUNT_IN : S_RECORDING, seq.count_in ? S_THEN_RECORDING : S_PRESS_REC_TO_STOP);
        engine_transport(3);
        return;
    }
    if (ui.rec_armed) {
        ui.rec_armed = 0;
        if (count_in() && pat_none(sel_trk())) { /* (ours) "-": step record's count-in would record into no pattern;
                                                  * nothing starts, and step record is off (said) */
            say_no_bb(S_NO_PATTERN, S_STEP_RECORD_OFF);
            return;
        }
        if (count_in()) {
            seq.count_in = (uint8_t)(count_in() == CIN_NOTE ? 0 : count_in());
            rec_begin();
            ui.rec_latched = 1;
        }
    }
    if ((ui.btn >> B_SEQ & 1u) && steps_page(ui.page) && is_seqt(sel_trk()) && ui.in.bar && !seq.rec && !seq.rec_wait) {
        char t[8];                               /* SEQ + PLAY: from the bar on screen (each track where it would be) */
        ui.btn_used |= 1u << B_SEQ;
        seq_start_at(&seq, sel_trk(), ui.in.bar * 16);
        num_s((uint32_t)ui.in.bar + 1u, t);
        say_bs(S_PLAY_FROM_BAR, t);
        return;
    }
    engine_transport(3);                         /* from a stop, always from the top: every track's step 1 */
}
#define REC_TAP_MS 400u                          /* REC held longer (to see its knobs): not a tap */
static void rec_tap(void)                        /* REC released, unused, while stopped */
{
    if (plat_ms() - ui.btn_t[B_REC] >= REC_TAP_MS)
        return;
    if (playing() || mod_sel())                  /* (the MOD track: no step record; REC held while playing writes) */
        return;
    if (!ui.rec_armed && pat_none(sel_trk())) {  /* (ours) "-": step record writes the selected track's pattern (not
                                                  * armed at all: an earlier refusal than step_rec_key's pat_edit) */
        say_nopat();
        return;
    }
    ui.rec_armed = (uint8_t)!ui.rec_armed;
    if (ui.rec_armed) {
        step_rec_start();
        say_bb(S_STEP_RECORD, S_PLAY_TO_ADD_NOTES);
    } else
        say_bs(S_RECORD_OFF, 0);
}
static void rec_down(void)                       /* REC pressed while playing: recording (a tap latches it, held it
                                                  * records until the release) */
{
    if (!playing())
        return;
    if (ui.rec_latched) {                        /* latched: a press turns it off */
        rec_off();
        say_bs(S_RECORD_OFF, 0);
        ui.btn_used |= 1u << B_REC;
        return;
    }
    ui.rec_held = 1;
    rec_use = 0;
    rec_begin();
    ui.btn_used |= 1u << B_REC;
}
static void rec_up(void)
{
    if (ui.rec_held && !ui.rec_latched) {
        if (!rec_use && !seq_rec_used(&seq) && plat_ms() - ui.btn_t[B_REC] < REC_TAP_MS) {   /* a tap that did
                                                                        * nothing: recording stays on until REC again
                                                                        * (upstream 7f53fee3) */
            ui.rec_latched = 1;
            say_bb(S_RECORDING, S_PRESS_REC_TO_STOP);
        } else
            rec_end();
    }
    ui.rec_held = 0;
}
/* REC held: the knobs are the record settings (turning one means the release does nothing else) */
static uint8_t rec_cin_auto;                     /* CLICK onto count only raised COUNT from off to 1 bar during this hold */
static void rec_knob(int k, int32_t e)
{
    int trk = sel_trk();
    if (k == 0) {
        int m = proj.metronome < SEQ_NMETRO ? proj.metronome : SEQ_METRO_REC;
        proj.metronome = METRO_AT[clampi((int)METRO_POS[m] + e, 0, SEQ_NMETRO - 1)];
        engine_metronome(proj.metronome);
        if (proj.metronome == SEQ_METRO_COUNT && !count_in()) {
            proj.rsv[0] = (uint8_t)((proj.rsv[0] & 0xF0u) | 1u);
            rec_cin_auto = 1;
        } else if (proj.metronome != SEQ_METRO_COUNT && rec_cin_auto) {
            proj.rsv[0] &= 0xF0u;
            rec_cin_auto = 0;
        }
    } else if (k == 1) {
        rec_cin_auto = 0;
        proj.rsv[0] = (uint8_t)clampi(count_in() + e, 0, NCIN - 1);
    } else if (k == 2) {                           /* (the pattern's quantise: content, undone with the pattern) */
        const int pt = pat_edit(trk, UNDO_RUN_MS);
        if (pt < 0)
            return;
        pats.pat[trk][pt].quant = (uint8_t)clampi(pats.pat[trk][pt].quant + e, 0, 100);
        mark_dirty();
        return;
    } else {
        rec_mode_set(clampi(rec_mode() + (e > 0 ? 1 : -1), 0, NRECMODE - 1));
        seq.rec_auto = (uint8_t)(rec_mode() == 0);
        seq.rec_replace = (uint8_t)(rec_mode() == 2);
        seq.rec_extend = (uint8_t)(rec_mode() == 3);
    }
    mark_setting();
}

/* ------------------------------------------------------------ steps --- */
static void step_say(int s, int on)
{
    char t[24];
    num_s((uint32_t)s + 1u, bpe_cat(t, S_STEP_7));
    bpe_cat(t + s_len(t), on ? S_ON_3 : S_OFF_2);
    if (ann_on()) {
        ann_say(t, 0, ANN_NOW);
        sp_said = 1;
    }
}
static void step_fresh_if_empty(step_t *st)      /* a step with no notes left forgets its length, nudge and comps */
{
    if (step_empty(st)) {
        memset(st, 0, sizeof *st);
        st->vel = 100;
    }
}
/* a step held past a tap with nothing edited meanwhile: it is copied - what COPY STEP writes - and it becomes what a
 * tap writes, until the line above the grid names something else: a note played (a kit: a sound picked), a menu copy,
 * leaving the page, a track of another content kind, chord mode or a project load. There is no exit press (the owner,
 * 2026-11-20): the copy is the tap's content, as the remembered notes are, and playing a note replaces it. T1-T8 only:
 * a kit's step copies as a synth's does, its sounds in place of its notes, and an aux track has no line to name one */
static void step_copy_arm(int w)                 /* (silent: the line above the grid names the copy, and that is the
                                                  * whole of its feedback - as chord mode's keys are, no message) */
{
    int trk = sel_trk(), s = step_shown(w);
    clip_ok = 1;
    clip_trk = (uint8_t)trk;
    clip_pat = (uint8_t)cur_pat(trk);
    clip_kind = CK_STEP;
    clip_from = (uint8_t)s;
    ui.in.tap_copy = 1;
}
/* a kit's shown key (ui.in.dsound): a new one is the kit's "a sound picked replaces the copy", as a note played is the
 * notes' (chord_remember). A key already shown is not a pick, and neither is a clamp to one (track_select) */
static void dsound_show(int key)
{
    if (ui.in.dsound != key)
        ui.in.tap_copy = 0;
    ui.in.dsound = (uint8_t)key;
}
static void drum_len_put(int pt, int n);
static void eu_put(int trk, int pt, int f, int v);
static void step_toggle(int i)
{
    int trk = sel_trk(), s = step_shown(i), pt = pat_edit(trk, UNDO_RUN_MS);
    tpat_t *tp;
    step_t *st;
    if (pt < 0)
        return;
    tp = &pats.pat[trk][pt];
    st = pstw(tp, s);
    if (is_drum(trk)) {
        if (step_empty(st))                      /* (a step added back starts fresh: no length or comps of the one removed) */
            memset(st, 0, sizeof *st);
        kit_toggle(st, ui.in.dsound + 1);
        if (!kit_has(st, ui.in.dsound + 1))
            hit_sound_off(trk, pt, s, ui.in.dsound % NDRUM);
        step_fresh_if_empty(st);
        step_say(s, kit_has(st, ui.in.dsound + 1));
    } else if (step_empty(st)) {
        uint8_t one = 0, two[2];
        if (trk == AUX_PUNCH) {
            if (!ui.in.rem_fx) {
                say_no_bb(S_NO_EFFECT_YET, S_CHOOSE_ONE_ON_EDIT_FIRST);
                return;
            }
            one = ui.in.rem_fx;
        } else if (pl_type(trk) == PL_RAND)
            one = ui.in.nrem ? ui.in.rem[0] : 60;      /* (a random slot's note only sets its register: the pitch is drawn) */
        two[0] = one;
        two[1] = (uint8_t)(((one - 1) ^ PX_MEL) + 1);   /* (the throw at both groups: white 16 on Throws) */
        if (one)
            step_set_notes(st, two, trk == AUX_PUNCH && ui.px_mode & PXB_ON ? 2 : 1, 100);
        else
            step_set_notes(st, ui.in.rem, ui.in.nrem ? ui.in.nrem : 1, 100);
        step_say(s, 1);
    } else {
        memset(st, 0, sizeof *st);
        st->vel = 100;
        step_say(s, 0);
    }
    if (s >= tp_len(tp))
        tp_len_set(tp, s + 1);
    if (s >= shown_len(trk))                     /* (past a drum's own length: longer too) */
        drum_len_put(pt, s + 1);
    mark_dirty();
}
static void step_length_to(int j)
{
    int trk = sel_trk(), s = step_shown(ui.in.held_first), e = step_shown(j), pt;
    step_t *st;
    char t[24];
    if (e <= s)
        return;
    if (step_empty(pst(tpat(trk), s))) {   /* an empty one: added, from here to there */
        step_toggle(ui.in.held_first);
        if (step_empty(pst(tpat(trk), s)))
            return;                              /* (THROW with no effect yet, or "-": said) */
    }
    if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0)
        return;
    st = pstw(&pats.pat[trk][pt], s);
    st->len = (uint8_t)step_len_code((e - s + 1) * 4);
    ui.in.held_used = 1;
    bpe_cat(num_s((uint32_t)(e - s + 1), t), S_STEPS);
    say_bs(S_LENGTH, t);
    mark_dirty();
}
/* a jump's value turned: in the order to 1, 5 .. 253 (values 0..3, 10..69; only the beats the pattern has), then
 * forward, back, fwd/back, stay, align, random (4..9) */
static int jump_turn(int v, int d, int len)
{
    enum { NB = NSTEP / 4 };                     /* the knob: the beats 1..64 (those the pattern has), then the moves */
    int beats = (len + 3) / 4, pos = v < 4 ? v : v >= 10 ? v - 6 : NB + v - 4, n = pos;
    do
        n += d;
    while (n >= beats && n < NB && n >= 0 && n <= NB + 5);
    if (n < 0 || n > NB + 5)
        return v;
    return n < 4 ? n : n < NB ? n + 6 : n - NB + 4;
}
/* a step held + ARP: its tricks on the knobs, on every step held: KNOB 1 / 3 the first / second trick (none, then
 * SC_*), KNOB 2 / 4 its value (0..8 = 1..9, 9 = random; the skips: their cycle 1..9 or random, in each of their
 * three modes). The interrupt reads comp then cval as two bytes: the kind goes off before its value changes and on
 * after, so it never pairs a kind with another's value */
/* a chance turned by e: always, 1..99 %, the A:B cycles, FILL, LAST, NOT FILL (a held step's KNOB 3, a trick's chance) */
static int cond_step(int c, int e)
{
    c = c < COND_AB ? c + e : COND_AB + clampi(c - COND_AB + e, -1, COND_END - COND_AB);
    if (c < 0)
        c = 0;
    if (c >= 100 && c < COND_AB)
        c = COND_AB;
    if (c == COND_AB - 1 && e < 0)
        c = 99;
    return c >= COND_END ? COND_END - 1 : c;
}
/* a trick's chance c as an entry of the project's (pats.tcond, #75): 0 always, 1..NTCOND the entry holding c (a free
 * one taken, the ones no trick points at freed first when none is free), -1 none left */
static int tc_index(int c)
{
    if (!c)
        return 0;
    for (int i = 0; i < NTCOND; i++)
        if (pats.tcond[i] == c)
            return i + 1;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < NTCOND; i++)
            if (!pats.tcond[i]) {
                pats.tcond[i] = (uint8_t)c;
                return i + 1;
            }
        uint32_t used = 0;
        hits_gc();                               /* (the kits' settings no lane points at: theirs go first) */
        for (int i = 0; i < uh_count(); i++)     /* (ours: upstream's one undo stage is a history here: every stage's steps,
                                                  * which an undo brings back) */
            used |= undo_tconds(i);
        for (int p = 0; p < NPAGE; p++)
            for (int s = 0; s < PAGE_STEPS; s++)
                used |= 1u << TC_OF(pats.page[p].st[s].comp) | 1u << TC_OF(pats.page[p].st[s].comp2);
        for (int h = 0; h < NHIT; h++)
            used |= 1u << TC_OF(pats.hit[h].comp) | 1u << TC_OF(pats.hit[h].comp2);
        for (int i = 0; i < NTCOND; i++)
            if (!(used >> (i + 1) & 1u))
                pats.tcond[i] = 0;
    }
    return -1;
}
static void hit_said(int r)                      /* hit_put's refusal, said */
{
    if (r == HIT_NO_LANE)
        say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
    else if (r == HIT_NO_ROOM)
        say_no_bb(S_NO_ROOM, S_TOO_MANY_DIFFERENT_HITS);
}
/* (on a kit step with the sound shown: that sound's tricks, its own; a step without it keeps its own) */
static void trick_knob(int k, int32_t e)
{
    int trk = sel_trk(), d = e > 0 ? 1 : -1, r = HIT_OK, pt = pat_edit(trk, UNDO_RUN_MS);
    const uint16_t steps = ed_steps();
    if (pt < 0)
        return;
    for (int i = 0; i < 16; i++)
        if (steps >> i & 1u) {
            int sh = step_shown(i), mine = hit_edits(trk, sh);
            step_t *st = pstw(&pats.pat[trk][pt], sh);
            hit_t h;
            uint8_t *kind, *val;
            int c;
            if (is_drum(trk) && !mine && !step_empty(st))
                continue;
            if (mine)
                hit_get(trk, pt, sh, ui.in.dsound % NDRUM, &h);
            kind = mine ? (k < 2 ? &h.comp : &h.comp2) : k < 2 ? &st->comp : &st->comp2;
            val = mine ? (k < 2 ? &h.cval : &h.cval2) : k < 2 ? &st->cval : &st->cval2;
            c = (int)SC_OF(*kind);
            const uint8_t tc = (uint8_t)(*kind & ~31u);   /* (its chance stays with it: none, none) */
            if (ui.in.chance) {                  /* the chance page: KNOB 2 / 4 the trick's chance, as a step's */
                if (!(k & 1) || !c)
                    continue;
                const int now = TC_OF(*kind) ? pats.tcond[TC_OF(*kind) - 1] : 0, nc = cond_step(now, d);
                if (nc == now)
                    continue;
                const int ix = tc_index(nc);
                if (ix < 0) {
                    say_no_bb(S_NO_ROOM, S_7_TRICK_CHANCES_IN_USE);
                    continue;
                }
                *kind = (uint8_t)(c | ix << 5);
            } else if (!(k & 1)) {
                int n = clampi(c + d, SC_NONE, NSC - 1);
                if (n == c)
                    continue;
                *kind = SC_NONE;
                *val = n ? SC_DEFAULT[n] : 0;
                *kind = (uint8_t)(n ? n | tc : SC_NONE);
            } else if (sc_is_skip(c)) {         /* the cycle and its mode as one turn: 1..9, random, in each mode */
                int pos = clampi((int)SK_MODE(*val) * 10 + (int)SK_N(*val) + d, 0, 29);
                uint8_t v = SK_VAL((uint32_t)(pos % 10), (uint32_t)(pos / 10));
                *kind = SC_NONE;
                *val = v;
                *kind = (uint8_t)(c | tc);
            } else if (c == SC_JUMP) {           /* the beats the pattern has (to 1, 5 ..), then the moves */
                int v = jump_turn(*val, d, tp_len(tpat(trk)));
                *kind = SC_NONE;
                *val = (uint8_t)v;
                *kind = (uint8_t)(c | tc);
            } else if (c) {
                uint8_t v = (uint8_t)clampi(*val + d, 0, 9);
                *kind = SC_NONE;
                *val = v;
                *kind = (uint8_t)(c | tc);
            } else
                continue;
            if (mine && r == HIT_OK)
                r = hit_put(trk, pt, sh, ui.in.dsound % NDRUM, &h);
        }
    ui.in.held_used = 1;
    touch(k);
    hit_said(r);
    mark_dirty();
}
/* KNOB 4 on a held kit step: the pitch of the sound shown (ui.in.dsound), semitones from its key's pitch (apart from
 * the key's own pitch and its locks). With other sounds on the step its own (a LANE_TUNE0 lane, only while it differs
 * from the step's), alone (or not on the step) the step's (LANE_TUNE), as KNOB 1's velocity (kit_vel; upstream
 * fm1-loom #43: the snare pitched down beside a clap moved the clap too) */
static void kit_pitch(int trk, int pt, int s, int e)
{
    step_t *st = pstw(&pats.pat[trk][pt], s);
    int snd = ui.in.dsound % NDRUM, on = lfind(trk, pt, (int)(LANE_TUNE0 + (unsigned)snd), s);
    int ln = lfind(trk, pt, LANE_TUNE, s), step = ln >= 0 && pats.lane[ln].val[LV(s)] != LOCK_NONE ?
                                                                pats.lane[ln].val[LV(s)] : TUNE_0;
    int own = on >= 0 ? pats.lane[on].val[LV(s)] : LOCK_NONE, v = clampi((own != LOCK_NONE ? own : step) + e,
                                                                     TUNE_0 - TUNE_MAX, TUNE_0 + TUNE_MAX);
    int alone = !kit_has(st, snd + 1) || __builtin_popcount(kit_mask(st)) < 2;
    /* the lane the edit lands in is made before the one it replaces is dropped: a refused edit leaves the pitch it was
     * meant to keep (a full pool used to clear the sound's own and then say NO LANE LEFT) */
    if (alone) {
        if (v != TUNE_0 && ln < 0 && (ln = lalloc(trk, pt, LANE_TUNE, s)) < 0) {
            say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
            return;
        }
        if (on >= 0) {
            pats.lane[on].val[LV(s)] = LOCK_NONE;
            lane_drop_empty(on);
        }
        if (ln >= 0) {
            pats.lane[ln].val[LV(s)] = (uint8_t)(v == TUNE_0 ? LOCK_NONE : v);
            lane_drop_empty(ln);                  /* (back to neutral: the step's lane goes with it) */
        }
        return;
    }
    if (v == step) {                  /* back to the step's: the sound's own goes */
        if (on >= 0) {
            pats.lane[on].val[LV(s)] = LOCK_NONE;
            lane_drop_empty(on);
        }
        return;
    }
    if (on < 0 && (on = lalloc(trk, pt, (int)(LANE_TUNE0 + (unsigned)snd), s)) < 0) {
        say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
        return;
    }
    pats.lane[on].val[LV(s)] = (uint8_t)v;
}
/* KNOB 4 on a held step: its pitch. A synth step's notes move together by semitones (a chord keeps its shape, and
 * stops at the keyboard's ends); a kit's, the sound shown's (kit_pitch) */
static void step_pitch(int trk, int pt, int s, int e)
{
    step_t *st = pstw(&pats.pat[trk][pt], s);
    if (is_drum(trk)) {
        kit_pitch(trk, pt, s, e);
        return;
    }
    for (int i = 0; i < SN; i++)
        if (st->note[i] && (st->note[i] + e < 1 || st->note[i] + e > 127))
            return;
    for (int i = 0; i < SN; i++)
        if (st->note[i])
            st->note[i] = (uint8_t)(st->note[i] + e);
}
/* KNOB 1 on a held kit step: the velocity of the sound shown (ui.in.dsound). With other sounds on the step its own (a
 * LANE_VEL0 lane, only while it differs from the step's), alone (or not on the step) the step's */
static void kit_vel(int trk, int pt, int s, int e)
{
    step_t *st = pstw(&pats.pat[trk][pt], s);
    int snd = ui.in.dsound % NDRUM, ln = lfind(trk, pt, (int)(LANE_VEL0 + (unsigned)snd), s);
    int own = ln >= 0 ? pats.lane[ln].val[LV(s)] : LOCK_NONE, v;
    if (!kit_has(st, snd + 1) || __builtin_popcount(kit_mask(st)) < 2) {
        st->vel = (uint8_t)clampi((own != LOCK_NONE ? own : st->vel) + e, 1, 127);
        if (ln >= 0)
            pats.lane[ln].val[LV(s)] = LOCK_NONE;
        return;
    }
    v = clampi((own != LOCK_NONE ? own : st->vel) + e, 1, 127);
    if (v == st->vel) {
        if (ln >= 0)
            pats.lane[ln].val[LV(s)] = LOCK_NONE;
        return;
    }
    if (ln < 0)
        ln = lalloc(trk, pt, (int)(LANE_VEL0 + (unsigned)snd), s);
    if (ln < 0) {
        say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
        return;
    }
    pats.lane[ln].val[LV(s)] = (uint8_t)v;
}
static void step_knob(int k, int32_t e)          /* k 4: its nudge (its second page) */
{
    int trk = sel_trk(), r = HIT_OK, pt = pat_edit(trk, UNDO_RUN_MS);
    if (pt < 0)
        return;
    for (int i = 0; i < 16; i++)
        if (ui.in.held >> i & 1u) {
            step_t *st = pstw(&pats.pat[trk][pt], step_shown(i));
            if (k == 0 && is_drum(trk))
                kit_vel(trk, pt, step_shown(i), (int)e);
            else if (k == 0)
                st->vel = (uint8_t)clampi(st->vel + e, 1, 127);
            else if (k == 4)
                st->nudge = (int8_t)clampi(st->nudge + e, -12, 12);
            else if (k == 1)
                st->len = (uint8_t)clampi(st->len + e, 0, step_len_code(tp_len(&pats.pat[trk][pt]) * 4));   /* (the pattern's
                                                                                                * length at most) */
            else if (k == 2) {                   /* the chance: a kit's sound shown's own (hit_edits) */
                int sh = step_shown(i), mine = hit_edits(trk, sh), c;
                hit_t h;
                if (is_drum(trk) && !mine && !step_empty(st))
                    continue;
                if (mine)
                    hit_get(trk, pt, sh, ui.in.dsound % NDRUM, &h);
                c = mine ? h.cond : st->cond;
                c = c < COND_AB ? c + (int)e : COND_AB + clampi(c - COND_AB + (int)e, -1, COND_END - COND_AB);
                if (c < 0)
                    c = 0;
                if (c >= 100 && c < COND_AB)
                    c = COND_AB;
                if (c == COND_AB - 1 && e < 0)
                    c = 99;
                if (c >= COND_END)
                    c = COND_END - 1;
                if (!mine)
                    st->cond = (uint8_t)c;
                else if (r == HIT_OK) {
                    h.cond = (uint8_t)c;
                    r = hit_put(trk, pt, sh, ui.in.dsound % NDRUM, &h);
                }
            } else
                step_pitch(trk, pt, step_shown(i), (int)e);
        }
    ui.in.held_used = 1;
    if (k < 4)
        touch(k);
    hit_said(r);
    mark_dirty();
}
/* ---- steps pasted (PASTE STEP): added to what is there, never over it ---- */
static int lock_portable(unsigned p, int from, int to);
static int step_val_put(int trk, int pt, unsigned param, int s, int v)   /* 0: no lane free */
{
    int k = v == LOCK_NONE ? lfind(trk, pt, (int)param, s)
                           : lalloc(trk, pt, (int)param, s);
    if (k < 0)
        return v == LOCK_NONE;
    pats.lane[k].val[LV(s)] = (uint8_t)v;
    if (v == LOCK_NONE)
        lane_drop_empty(k);
    return 1;
}
/* (LOOM 3aacb093) a kit sound's own length: its black key held on Steps or Feel (not a step, not an editor's), KNOB 2
 * its length */
static int drum_held(void)
{
    for (int k = 0; steps_page(ui.page) && !ui.in.held && is_drum(sel_trk()) && k < NKEYS; k++)
        if (ui.kmode[k] == KM_SOUND && (ui.keys >> k & 1u))
            return 1;
    return 0;
}
static void knob_drum_len(knob_t *k)                 /* a number, or past the highest PAT: the pattern's, whatever it is */
{
    const int n = drum_len(pats.lane, sel_trk(), cur_pat(sel_trk()), ui.in.dsound % NDRUM), top = tp_len(tpat(sel_trk())) + 1;
    char t[8];
    if (n)
        num_s((uint32_t)n, t);
    kv(k, "DRM LEN", n ? t : "PAT", n ? n : top, top);
}
static void drum_len_put(int pt, int n)              /* the drum shown's own length (0, or past DLEN_MAX: the pattern's)
                                                     * in pattern pt (pat_edit's) */
{
    /* lane-byte: own -- past DLEN_MAX is PAT, written as none */
    if (!step_val_put(sel_trk(), pt, LANE_DLEN, ui.in.dsound % NDRUM, n > 0 && n <= DLEN_MAX ? n : LOCK_NONE))
        say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
}
/* 1 .. the pattern's length (DLEN_MAX at most), then PAT. Leaving PAT starts from DLEN_MAX + 1 at most, so at PAT LEN
 * 255 and 256 the first click down is 254, not a 255 or 256 drum_len_put would turn back into PAT (the tag's dead knob) */
static void drum_len_turn(int e)
{
    const int own = shown_own(sel_trk()), top = tp_len(tpat(sel_trk())) + 1;
    const int n = clampi((own ? own : top < DLEN_MAX + 1 ? top : DLEN_MAX + 1) + e, 1, top), pt = pat_edit(sel_trk(), UNDO_RUN_MS);
    if (pt < 0)
        return;
    drum_len_put(pt, n == top ? 0 : n);
    mark_dirty();
}
/* step s's lanes all off (snd 0xFF), or a kit's sound's alone (its velocity, pitch, settings and its key's locks) */
static void step_vals_off(int trk, int pt, int s, int snd)
{
    for (int k = 0; k < NLANE; k++) {
        lane_t *l = &pats.lane[k];
        const unsigned p = l->param;
        if (l->trk == trk && l->pat == pt && lane_on(l, s) && !lane_is_pool(p) &&
            (snd == 0xFF || p == LANE_VEL0 + (unsigned)snd || p == LANE_TUNE0 + (unsigned)snd ||
             p == LANE_HIT0 + (unsigned)snd || tp_dkey((int)p) == snd)) {
            l->val[LV(s)] = LOCK_NONE;
            lane_drop_empty(k);
        }
    }
}
/* step s's sound snd's own velocity, pitch and hit settings alone: what a merge clears before adding the sound. Its
 * key's locks stay, so the destination's own are read by step_locks_add_src (the tag's step_vals_off cleared them too) */
static void step_hit_off(int trk, int pt, int s, int snd)
{
    for (int k = 0; k < NLANE; k++) {
        lane_t *l = &pats.lane[k];
        const unsigned p = l->param;
        if (l->trk == trk && l->pat == pt && lane_on(l, s) &&
            (p == LANE_VEL0 + (unsigned)snd || p == LANE_TUNE0 + (unsigned)snd || p == LANE_HIT0 + (unsigned)snd)) {
            l->val[LV(s)] = LOCK_NONE;
            lane_drop_empty(k);
        }
    }
}
enum { ADD_OK, ADD_FULL, ADD_LANES };
/* a source step and the lane values it carries at its step, copied out before any allocation can move an undo stage
 * (LOOM 3aacb093's snap_step and step_back): the step, its shared tune, each sound's velocity, pitch and hit, and the
 * other locks. The move's snapshot lives in uh_buf until close; the live source is copied the same way. */
typedef struct { uint16_t param; uint8_t val; } src_lock_t;
typedef struct {
    step_t a;
    uint8_t tune;
    uint8_t vel[NDRUM], tune0[NDRUM], hit[NDRUM];
    uint8_t nl;
    src_lock_t lk[NLANE];
} step_src_t;
static void src_init(step_src_t *S, const step_t *a)
{
    memset(S, 0, sizeof *S);
    S->a = *a;
    S->tune = LOCK_NONE;
    memset(S->vel, LOCK_NONE, sizeof S->vel);
    memset(S->tune0, LOCK_NONE, sizeof S->tune0);
    memset(S->hit, LOCK_NONE, sizeof S->hit);
}
static void src_lane(step_src_t *S, unsigned p, int v)
{
    if (p == LANE_TUNE)
        S->tune = (uint8_t)v;
    else if (p >= LANE_VEL0 && p < LANE_VEL0 + NDRUM)
        S->vel[p - LANE_VEL0] = (uint8_t)v;
    else if (p >= LANE_TUNE0 && p < LANE_TUNE0 + NDRUM)
        S->tune0[p - LANE_TUNE0] = (uint8_t)v;
    else if (p >= LANE_HIT0 && p < LANE_HIT0 + NDRUM)
        S->hit[p - LANE_HIT0] = (uint8_t)v;
    else if (!lane_is_note(p) && v != LOCK_NONE && S->nl < NLANE)
        S->lk[S->nl++] = (src_lock_t){(uint16_t)p, (uint8_t)v};
}
static void src_live(step_src_t *S, const step_t *a, const lane_t *L, int n, int at, int ap, int as)
{
    src_init(S, a);
    for (int k = 0; k < n; k++)
        if (L[k].used && lane_on(&L[k], as) && L[k].trk == at && L[k].pat == ap)
            src_lane(S, L[k].param, L[k].val[LV(as)]);
}
/* the bounded read of the open U_PAT stage's raw body: its key, region sizes and lane count checked here; the body
 * lives in uh_buf, so copy what is needed before an allocation may evict and keep no pointer across events */
static const uint8_t *mv_img, *mv_img_l;     /* (final review m1) a click's trial (mv_trial): the images pat_stage reads
                                              * in place of the open stage's, the pattern's and its lanes' */
static const uint8_t *stage_im(const uint8_t *body) { return mv_img ? mv_img_l : body + UNDO_PAT; }   /* the lanes' */
static int pat_stage(int trk, int pt, const uint8_t **body, int *nl)
{
    const uh_key_t want = {(uint8_t)U_PAT, (uint8_t)trk, 1, (uint8_t)pt};
    const uint8_t *b = mv_img ? mv_img : uh_open_body(&want, UNDO_PAT, UNDO_IMG), *im;
    int n;
    if (!b)
        return 0;
    im = stage_im(b);
    n = im[0];
    if (n < 0 || n > UNDO_LANES || im[1u + (unsigned)n * sizeof(lane_t)] != 0xFFu)
        return 0;
    for (unsigned i = 2u + (unsigned)n * sizeof(lane_t); i < UNDO_IMG; i++)
        if (im[i])
            return 0;
    *body = b;
    *nl = n;
    return 1;
}
static int src_stage(step_src_t *S, int trk, int pt, int as)
{
    const uint8_t *body, *im;
    int nl;
    if (as < 0 || as >= NSTEP || !pat_stage(trk, pt, &body, &nl))
        return 0;
    step_t a;
    memcpy(&a, body + TPAT_SET + (unsigned)as * sizeof(step_t), sizeof a);
    src_init(S, &a);
    im = stage_im(body);
    for (int k = 0; k < nl; k++) {
        lane_t l;
        memcpy(&l, im + 1u + (unsigned)k * sizeof(lane_t), sizeof l);
        if (l.trk == trk && l.pat == pt && lane_on(&l, as))
            src_lane(S, l.param, l.val[LV(as)]);
    }
    return 1;
}
/* a source with something for snd (0xFF: any) to carry: ROTATE passes every step of the pattern, a blank one by */
static int src_has(const step_src_t *S, int snd)
{
    if (snd != 0xFF) {
        if (kit_has(&S->a, snd + 1))
            return 1;
        for (int i = 0; i < S->nl; i++)
            if (tp_dkey((int)S->lk[i].param) == snd)
                return 1;
        return 0;
    }
    if (memcmp(&S->a, &STEP_NONE, sizeof S->a) || S->nl || S->tune != LOCK_NONE)
        return 1;
    for (int k = 0; k < NDRUM; k++)
        if (S->vel[k] != LOCK_NONE || S->tune0[k] != LOCK_NONE || S->hit[k] != LOCK_NONE)
            return 1;
    return 0;
}
static int step_locks_add_src(int trk, int pt, int s, const step_src_t *S, int at, int snd)
{
    int ok = 1;
    for (int i = 0; i < S->nl; i++) {
        const unsigned p = S->lk[i].param;
        int v = S->lk[i].val;
        if ((snd != 0xFF && tp_dkey((int)p) != snd) || lane_val(pats.lane, NLANE, trk, pt, p, s) != LOCK_NONE)
            continue;
        if (at != trk && (int)p < NTP) {          /* (another track's knob: same meaning here, and its range) */
            int lo, hi;
            if (!lock_portable(p, at, trk))
                continue;
            lock_range(trk, (int)p, &lo, &hi);
            v = clampi(v, lo, hi);
        }
        ok &= step_val_put(trk, pt, p, s, v);
    }
    return ok;
}
/* step src added to step s: the notes not there yet, and the locks where it has none. A step with notes keeps its own
 * velocity, length, nudge, chance and tricks; an empty one gets src's. A kit's: the sound snd (0xFF: all of them),
 * each with its own velocity, pitch, chance and tricks; the requested scope holds even when that sound is the source
 * step's only hit (the tag widened it to the whole step and copied every lock) */
static int step_add_core(int trk, int pt, int s, const step_src_t *S, int at, int snd)
{
    const step_t *a = &S->a;
    step_t *b = pstw(&pats.pat[trk][pt], s);
    int r = ADD_OK, whole = snd == 0xFF;
    if (!is_drum(trk)) {
        if (step_empty(b))
            *b = *a;
        else if (pl_type(trk) != PL_RAND)             /* (a random slot's note only sets its register) */
            for (int i = 0; i < SN && a->note[i]; i++) {
                int j = 0;
                while (j < SN && b->note[j] && b->note[j] != a->note[i])
                    j++;
                if (j == SN)
                    r = ADD_FULL;
                else
                    b->note[j] = a->note[i];
            }
    } else if (step_empty(a)) {
        if (step_empty(b))
            *b = *a;                                 /* (its jump) */
    } else
        for (uint32_t m = kit_mask(a) & (whole ? KIT_ALL : 1u << snd); m; m &= m - 1u) {
            const unsigned k = (unsigned)__builtin_ctz(m);
            int v = S->vel[k], tu = S->tune0[k];
            const int hi = S->hit[k], t0 = lane_val(pats.lane, NLANE, trk, pt, LANE_TUNE, s);
            hit_t h;
            if (kit_has(b, (int)k + 1))
                continue;                            /* (the same sound is there: it stays) */
            if (v == LOCK_NONE)
                v = a->vel;
            if (tu == LOCK_NONE)
                tu = S->tune;
            if (tu == TUNE_0)
                tu = LOCK_NONE;
            if (hi < NHIT && !hit_plain(&pats.hit[hi]))
                h = pats.hit[hi];
            else
                hit_of_step(a, &h);
            step_hit_off(trk, pt, s, (int)k);
            if (step_empty(b)) {
                step_t c = *a;
                kit_set(&c, 1u << k);
                c.vel = (uint8_t)v;
                c.cond = h.cond, c.comp = h.comp, c.cval = h.cval, c.comp2 = h.comp2, c.cval2 = h.cval2;
                *b = c;
                if (!step_val_put(trk, pt, LANE_TUNE, s, tu))
                    r = ADD_LANES;
                continue;
            }
            kit_add(b, (int)k + 1);
            if (!step_val_put(trk, pt, LANE_VEL0 + k, s, v == b->vel ? LOCK_NONE : v) ||
                !step_val_put(trk, pt, LANE_TUNE0 + k, s, tu == t0 ? LOCK_NONE : tu == LOCK_NONE ? TUNE_0 : tu) ||
                hit_put(trk, pt, s, (int)k, &h) != HIT_OK)
                r = ADD_LANES;
        }
    if (!step_locks_add_src(trk, pt, s, S, at, whole ? 0xFF : snd))
        r = ADD_LANES;
    return r;
}
static int step_add(int trk, int pt, int s, const step_t *a, const lane_t *L, int n, int at, int ap, int as, int snd)
{
    step_src_t S;
    src_live(&S, a, L, n, at, ap, as);
    return step_add_core(trk, pt, s, &S, at, snd);
}
/* the capacity a merge needs, read only: 0 refuse (why: CAP_*), 1 it fits. Pages the writes need, lanes the merge
 * makes (a lane the destination already has on that step is no new one), distinct hit records (the destination's own
 * settings, where hit_put splits them, too) against the entries no lane and no stage holds -- the history's pinned
 * entries stay -- and the undo's lane image on both sides of the edit. A split's temporary lane counts against the
 * pool but not against the image: hit_put may free it again in the same merge. */
enum { CAP_OK, CAP_ROOM, CAP_LANES, CAP_UNDO };
typedef struct { uint16_t param; uint8_t page; } lane_key_t;
typedef struct {
    lane_key_t pl[NLANE];                 /* the lanes the merge would make, once each */
    hit_t need[NHIT];                     /* the distinct hit records it needs */
    int npl, newl, keep, nneed, pages;    /* planned; new lanes at the peak; lanes left at the end; records; pages */
    int tune[NQUART];                     /* the shared tune the simulation leaves each quarter (-1: not written) */
    uint32_t qmask;                       /* the target quarters with no page, one bit each */
} cap_plan_t;
static int lane_planned(const lane_key_t *pl, int n, unsigned p, int s)
{
    for (int i = 0; i < n; i++)
        if (pl[i].param == p && pl[i].page == (unsigned)s / PAGE_STEPS % NQUART)
            return 1;
    return 0;
}
static int cap_lane(cap_plan_t *c, unsigned p, int s)   /* 0: the plan's own array is full (the merge cannot fit) */
{
    if (c->npl >= NLANE)
        return 0;
    c->pl[c->npl++] = (lane_key_t){(uint16_t)p, (uint8_t)((unsigned)s / PAGE_STEPS % NQUART)};
    return 1;
}
static int plan_lane(cap_plan_t *c, int trk, int pt, unsigned p, int s, int keep)
{
    if (lfind(trk, pt, (int)p, s) >= 0 || lane_planned(c->pl, c->npl, p, s))
        return 1;
    if (!cap_lane(c, p, s))
        return 0;
    c->newl++;
    c->keep += keep;
    return 1;
}
static int plan_tune(const cap_plan_t *c, int trk, int pt, int s)   /* the shared tune the merge has written so far */
{
    const int q = (unsigned)s / PAGE_STEPS % NQUART;
    return c->tune[q] >= 0 ? c->tune[q] : lane_val(pats.lane, NLANE, trk, pt, LANE_TUNE, s);
}
static void plan_tune_set(cap_plan_t *c, int s, int v)
{
    c->tune[(unsigned)s / PAGE_STEPS % NQUART] = v;
}
static void cap_hits(hit_t *need, int *n, const hit_t *h)
{
    if (hit_plain(h))
        return;
    for (int i = 0; i < *n; i++)
        if (hit_same(&need[i], h))
            return;
    if (*n < NHIT)
        need[(*n)++] = *h;
}
static int cap_locks(cap_plan_t *c, int trk, int pt, int s, const step_src_t *S, int at, int snd)
{
    for (int k = 0; k < S->nl; k++) {
        const unsigned p = S->lk[k].param;
        if ((snd != 0xFF && tp_dkey((int)p) != snd) || (at != trk && (int)p < NTP && !lock_portable(p, at, trk)))
            continue;
        if (!plan_lane(c, trk, pt, p, s, 1))
            return 0;
    }
    return 1;
}
/* the verdict on the plan as the store stands now: the lanes the target pattern holds on both sides of UNDO_LANES,
 * the pool's free lanes against the merge's peak, the pages the target quarters need, and the records it needs against
 * the entries no lane or stage holds. Nothing is written. */
static int cap_verdict(int trk, int pt, const cap_plan_t *c)
{
    int lanes = 0, fresh = 0;
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && pats.lane[k].trk == trk && pats.lane[k].pat == pt)
            lanes++;
    if (lanes > UNDO_LANES || lanes + c->keep > UNDO_LANES)
        return CAP_UNDO;
    if (c->newl > NLANE - lane_count(pats.lane))
        return CAP_LANES;
    if (c->pages > pat_pages_room(&pats, &pats.pat[trk][pt]))
        return CAP_ROOM;
    for (int i = 0; i < c->nneed; i++) {
        int have = 0;
        for (int k = 0; k < NHIT && !have; k++)
            have = hit_same(&pats.hit[k], &c->need[i]);
        fresh += !have;
    }
    if (fresh && fresh > hits_room(c->need, c->nneed))   /* (none fresh: no room asked, and no walk of every lane
                                                      * and stage for it -- a ROTATE click plans each step: final
                                                      * review m2) */
        return CAP_ROOM;
    return CAP_OK;
}
static void cap_refuse(int why)
{
    say_no_bb(S_CAN_T_PASTE, why == CAP_UNDO ? S_CLEAR_LOCKS_FIRST : S_NO_ROOM);
}
static int step_add_plan(int trk, int pt, const int *ts, int nt, const step_src_t *S, int at, int snd, cap_plan_t *c)
{
    const tpat_t *tp = &pats.pat[trk][pt];
    const step_t *a = &S->a;
    const int whole = snd == 0xFF;
    int why = CAP_OK;
    uint32_t qmask = 0, emask;
    memset(c, 0, sizeof *c);
    for (int q = 0; q < NQUART; q++)
        c->tune[q] = -1;
    for (int x = 0; x < nt; x++) {
        const int s = ts[x];
        const step_t *b = pst(tp, s);
        hit_t sh;
        int empty = step_empty(b), bvel = b->vel, split = 0;
        uint32_t emask0 = kit_mask(b);
        if (!pat_has(tp, s))
            qmask |= 1u << ((unsigned)s / PAGE_STEPS % NQUART);
        hit_of_step(b, &sh);
        if (!is_drum(trk)) {
            if (!cap_locks(c, trk, pt, s, S, at, 0xFF)) {
                why = CAP_LANES;
                goto done;
            }
            continue;
        }
        emask = emask0;
        if (!step_empty(a))
            for (uint32_t m = kit_mask(a) & (whole ? KIT_ALL : 1u << snd); m; m &= m - 1u) {
                const unsigned k = (unsigned)__builtin_ctz(m);
                int v = S->vel[k], tu = S->tune0[k];
                const int hi = S->hit[k], t0 = plan_tune(c, trk, pt, s);
                hit_t h;
                if (emask >> k & 1u)
                    continue;
                if (v == LOCK_NONE)
                    v = a->vel;
                if (tu == LOCK_NONE)
                    tu = S->tune;
                if (tu == TUNE_0)
                    tu = LOCK_NONE;
                if (hi < NHIT && !hit_plain(&pats.hit[hi]))
                    h = pats.hit[hi];
                else
                    hit_of_step(a, &h);
                if (empty) {                     /* the first sound fills the step: its settings become the step's */
                    if (tu != LOCK_NONE && !plan_lane(c, trk, pt, LANE_TUNE, s, 1)) {
                        why = CAP_LANES;
                        goto done;
                    }
                    plan_tune_set(c, s, tu);     /* (the sound's tune is the step's now: later sounds read this) */
                    empty = 0;
                    emask = 1u << k;
                    bvel = v;
                    sh = h;
                    continue;
                }
                emask |= 1u << k;
                if (!split && !hit_plain(&sh)) {   /* hit_put hands the step's own settings to its sounds first */
                    cap_hits(c->need, &c->nneed, &sh);
                    for (uint32_t q = emask; q; q &= q - 1u) {
                        const int j = __builtin_ctz((int)q);
                        const int keep = !(j == (int)k && hit_plain(&h));   /* (a plain new sound's lane goes again) */
                        if (!plan_lane(c, trk, pt, LANE_HIT0 + (unsigned)j, s, keep)) {
                            why = CAP_LANES;
                            goto done;
                        }
                    }
                    split = 1;
                }
                if (v != bvel && !plan_lane(c, trk, pt, LANE_VEL0 + k, s, 1)) {
                    why = CAP_LANES;
                    goto done;
                }
                {
                    const int tv = tu == t0 ? LOCK_NONE : tu == LOCK_NONE ? TUNE_0 : tu;
                    if (tv != LOCK_NONE && !plan_lane(c, trk, pt, LANE_TUNE0 + k, s, 1)) {
                        why = CAP_LANES;
                        goto done;
                    }
                }
                if (!hit_plain(&h)) {
                    cap_hits(c->need, &c->nneed, &h);
                    if (!plan_lane(c, trk, pt, LANE_HIT0 + k, s, 1)) {
                        why = CAP_LANES;
                        goto done;
                    }
                }
            }
        if (!cap_locks(c, trk, pt, s, S, at, whole ? 0xFF : snd)) {
            why = CAP_LANES;
            goto done;
        }
    }
done:
    c->qmask = qmask;
    c->pages = __builtin_popcount(qmask);
    if (why == CAP_OK)
        why = cap_verdict(trk, pt, c);
    return why;
}
static int step_add_fits(int trk, int pt, const int *ts, int nt, int at, int ap, int as, int snd, cap_plan_t *c)
{
    step_src_t S;
    const step_t *a = pst(&pats.pat[at][ap], as);
    int why;
    src_live(&S, a, pats.lane, NLANE, at, ap, as);
    why = step_add_plan(trk, pt, ts, nt, &S, at, snd, c);
    if (why != CAP_OK) {
        cap_refuse(why);
        return 0;
    }
    return 1;
}
/* ---- steps moved: each preview is rebuilt from the open U_PAT stage, restored then added at the new offset ---- */
static void step_wipe(int trk, int pt, int s)        /* step s empty, its lanes off */
{
    step_t *st = pstw(&pats.pat[trk][pt], s);
    step_vals_off(trk, pt, s, 0xFF);
    memset(st, 0, sizeof *st);
    st->vel = 100;
}
static step_t snap_step(int s)                       /* step s as the open undo stage has it (copied out whole) */
{
    int trk = sel_trk(), pt = cur_pat(trk);
    const uint8_t *body = 0;
    int nl;
    step_t z = STEP_NONE;
    if (s < 0 || s >= NSTEP || !pat_stage(trk, pt, &body, &nl))
        return z;
    memcpy(&z, body + TPAT_SET + (unsigned)s * sizeof(step_t), sizeof z);
    return z;
}
static void step_back(int trk, int pt, int s)        /* step s as it was before the move (the undo's stage) */
{
    const uint8_t *body, *im;
    int nl;
    step_t was;
    src_lock_t lk[NLANE];
    int n = 0;
    if (s < 0 || s >= NSTEP || !pat_stage(trk, pt, &body, &nl))
        return;
    memcpy(&was, body + TPAT_SET + (unsigned)s * sizeof(step_t), sizeof was);
    im = stage_im(body);
    for (int k = 0; k < nl; k++) {                   /* copy every value before any allocation moves the stage */
        lane_t l;
        memcpy(&l, im + 1u + (unsigned)k * sizeof(lane_t), sizeof l);
        if (l.trk == trk && l.pat == pt && lane_on(&l, s) && !lane_is_pool(l.param) && l.val[LV(s)] != LOCK_NONE)
            lk[n++] = (src_lock_t){l.param, l.val[LV(s)]};
    }
    step_vals_off(trk, pt, s, 0xFF);
    if (pat_has(&pats.pat[trk][pt], s) || !step_empty(&was))
        *pstw(&pats.pat[trk][pt], s) = was;
    for (int i = 0; i < n; i++)
        step_val_put(trk, pt, lk[i].param, s, lk[i].val);
}
static void eu_rotate(int trk, int d, int snd);
static int mv_len(void) { return snd_len(sel_trk(), cur_pat(sel_trk()), smv.snd); }   /* (a kit sound's own) */
static int mv_n(void) { return smv.rot ? mv_len() : 16; }   /* (ROTATE: every step of the pattern) */
static int mv_is(int i) { return smv.rot || (smv.set >> i & 1u); }
static int mv_at(int i, int d)                       /* where step i of them is, d steps on: round the pattern's ends */
{
    const int n0 = mv_len();
    int n = n0;
    if (!smv.rot && smv.base + (31 - __builtin_clz((uint32_t)smv.set)) >= n0)
        n = NSTEP;                                   /* (held past the pattern's end: round all 256) */
    return ((smv.base + i + smv.d0 + d) % n + n) % n;   /* (d0: where an earlier stage of this gesture left them) */
}
static int mv_restore_lanes(int trk, int pt)         /* the target pattern's lanes as the open stage has them */
{
    const uint8_t *body, *im;
    uint16_t sp[UNDO_LANES];
    uint8_t spg[UNDO_LANES];
    int nl;
    if (!pat_stage(trk, pt, &body, &nl))
        return 0;
    im = stage_im(body);
    for (int i = 0; i < nl; i++) {                   /* copy the keys before any lane allocation can evict */
        lane_t l;
        memcpy(&l, im + 1u + (unsigned)i * sizeof(lane_t), sizeof l);
        sp[i] = l.param;
        spg[i] = (uint8_t)lane_page(&l);
    }
    for (int k = 0; k < NLANE; k++)                  /* a lane the pattern did not have goes (as lanes_set) */
        if (pats.lane[k].used && pats.lane[k].trk == trk && pats.lane[k].pat == pt) {
            int keep = 0;
            for (int i = 0; i < nl; i++)
                keep |= sp[i] == pats.lane[k].param && spg[i] == lane_page(&pats.lane[k]);
            if (!keep)
                lclear(k);
        }
    for (int i = 0; i < nl; i++) {
        lane_t l;
        int k;
        if (!pat_stage(trk, pt, &body, &nl))         /* (validate again before each read) */
            return 0;
        im = stage_im(body);
        memcpy(&l, im + 1u + (unsigned)i * sizeof(lane_t), sizeof l);
        k = lfind(trk, pt, l.param, lane_page(&l) * PAGE_STEPS);
        if (k < 0)
            k = lalloc(trk, pt, l.param, lane_page(&l) * PAGE_STEPS);
        if (k >= 0)
            memcpy(pats.lane[k].val, l.val, PAGE_STEPS);
    }
    return 1;
}
/* the target pattern back as the open stage has it, from the previous preview's two places (origins and old dests) */
static int mv_restore(int trk, int pt)
{
    tpat_t *tp = &pats.pat[trk][pt];
    for (int q = 0; q < NQUART; q++)
        if (!(smv.pg >> q & 1u) && pat_has(tp, q * PAGE_STEPS))
            pat_free_q(&pats, tp, q);
    if (!mv_restore_lanes(trk, pt))
        return 0;
    for (int i = 0; i < mv_n(); i++)
        if (mv_is(i)) {
            step_back(trk, pt, mv_at(i, 0));
            if (!smv.rot)                            /* (ROTATE's places are its origins' own) */
                step_back(trk, pt, mv_at(i, smv.d));
        }
    return 1;
}
/* all of the target pattern back as the open stage has it (a refused preview's partial writes too) */
static int mv_reset(int trk, int pt)
{
    tpat_t *tp = &pats.pat[trk][pt];
    const uint8_t *body;
    int nl;
    for (int q = 0; q < NQUART; q++)
        if (!(smv.pg >> q & 1u) && pat_has(tp, q * PAGE_STEPS))
            pat_free_q(&pats, tp, q);
    if (!mv_restore_lanes(trk, pt))
        return 0;
    for (int q = 0; q < NQUART; q++)
        if (smv.pg >> q & 1u) {
            step_t *d = pstw(tp, q * PAGE_STEPS);
            if (!pat_has(tp, q * PAGE_STEPS) || !pat_stage(trk, pt, &body, &nl))
                return 0;
            memcpy(d, body + TPAT_SET + (unsigned)q * PAGE_STEPS * sizeof(step_t), PAGE_STEPS * sizeof(step_t));
        }
    return 1;
}
static int mv_apply(int trk, int pt, int d, int say) /* wipe origins, add the moved steps at offset d; -1 refused */
{
    int r = ADD_OK;
    const int same = !smv.copy || (smv.strk == trk && smv.spt == pt);
    if (!smv.copy && d)
        for (int i = 0; i < mv_n(); i++)
            if (mv_is(i)) {
                const int s = mv_at(i, 0);
                step_t *st;
                if (smv.rot && !pat_has(&pats.pat[trk][pt], s)) {   /* (ROTATE's every step: no page, no notes to wipe, and
                                                      * none to make for it) */
                    step_vals_off(trk, pt, s, smv.snd);
                    continue;
                }
                st = pstw(&pats.pat[trk][pt], s);
                if (smv.snd != 0xFF) {               /* only the selected sound: its hit, settings and own locks */
                    if (kit_has(st, smv.snd + 1))
                        kit_toggle(st, smv.snd + 1);
                    step_vals_off(trk, pt, s, smv.snd);
                    if (!kit_mask(st))
                        step_fresh_if_empty(st);
                } else
                    step_wipe(trk, pt, s);
            }
    if (smv.copy || d)
        for (int i = 0; i < mv_n(); i++)
            if (mv_is(i)) {
                const int from = smv.copy ? smv.src : mv_at(i, 0);
                const int dest = mv_at(i, d);
                step_src_t S;
                cap_plan_t plan;
                tpat_t *tp = &pats.pat[trk][pt];
                int why, q;
                uint32_t reserved = 0;
                if (same) {
                    if (!src_stage(&S, trk, pt, from))
                        return -1;
                } else
                    src_live(&S, pst(&pats.pat[smv.strk][smv.spt], from), pats.lane, NLANE,
                             smv.strk, smv.spt, from);
                if (smv.rot && !src_has(&S, smv.snd))
                    continue;                        /* (nothing of it to move: it needs no page, no lane, no plan) */
                why = step_add_plan(trk, pt, &dest, 1, &S, same ? trk : smv.strk, smv.snd, &plan);
                if (why != CAP_OK) {
                    if (say)
                        say_no_bb(S_CAN_T_MOVE, why == CAP_UNDO ? S_CLEAR_LOCKS_FIRST : S_NO_ROOM);
                    return -1;
                }
                for (q = 0; q < NQUART; q++)         /* reserve the target quarters' pages before the write */
                    if ((plan.qmask >> q & 1u) && !pat_has(tp, q * PAGE_STEPS)) {
                        pstw(tp, q * PAGE_STEPS);
                        if (pat_has(tp, q * PAGE_STEPS))
                            reserved |= 1u << q;
                        else {
                            for (int j = 0; j < NQUART; j++)
                                if (reserved >> j & 1u)
                                    pat_free_q(&pats, tp, j);
                            pat_no_room = 0;
                            if (say)
                                say_no_bb(S_CAN_T_MOVE, S_NO_ROOM);
                            return -1;
                        }
                    }
                q = step_add_core(trk, pt, dest, &S, same ? trk : smv.strk, smv.snd);
                r = q > r ? q : r;
            }
    return r;
}
static int mv_put(int d)                             /* rebuild the preview from the original and total offset d */
{
    const int trk = sel_trk(), pt = cur_pat(trk), oldd = smv.d;   /* lint_none: the move's pattern, its stage opened by mv_begin through pat_edit (smv.on) */
    hit_t hits0[NHIT];
    int r;
    memcpy(hits0, pats.hit, sizeof hits0);
    if (!mv_restore(trk, pt))
        return -1;
    r = mv_apply(trk, pt, d, 1);
    if (r < 0) {                                     /* refused: the last valid preview and offset stay */
        memcpy(pats.hit, hits0, sizeof hits0);
        pat_no_room = 0;
        (void)mv_reset(trk, pt);
        if (mv_apply(trk, pt, oldd, 0) < 0) {        /* (the old preview fits: it did before) */
            (void)mv_reset(trk, pt);
            smv.d = 0;
        } else if (smv.rot)                          /* (the last valid preview's offset too) */
            eu_rotate(trk, oldd, smv.snd);
        return -1;
    }
    smv.d = (int16_t)d;
    if (smv.rot)                                     /* (ours) Euclid's offset is the preview's too: mv_restore_lanes put
                                                      * the stage's back, so the total turn, not the click (LOOM 024298d7
                                                      * adds the click in pat_rotate; there the lanes are not restored) */
        eu_rotate(trk, d, smv.snd);
    dirty_allow();                                   /* (the open stage covers this preview, opened in its first frame) */
    mark_dirty();
    return r;
}
static void mv_said(int r, const char *did, const char *what)
{
    if (r == ADD_FULL)
        say_no_bb(S_STEP_FULL, S_4_NOTES_AT_MOST);
    else if (r == ADD_LANES)
        say_no_bb(S_LOCKS_FULL, S_SOME_LOCKS_LEFT_OUT);
    else
        say(did, what);
}
static void mv_setup(int copy, int snd, const __typeof__(smv) *was)   /* the preview's fields, the stage open */
{
    const int trk = sel_trk(), pt = cur_pat(trk);
    const __typeof__(smv) old = *was;
    const int cont = !copy && old.keys && old.set;   /* (an edit ended the preview, their keys are still down: the
                                                      * same steps, from where they are, the keys kept) */
    memset(&smv, 0, sizeof smv);
    smv.copy = (uint8_t)copy;
    smv.snd = (uint8_t)snd;
    smv.base = (uint8_t)(ui.in.bar * 16);
    smv.first = ui.in.held_first;
    smv.set = ui.in.held;
    smv.keys = old.keys;                             /* (the gesture's keys outlast every restart: an edit, an undo, a redo) */
    if (!cont && old.keys && ed_sel_keys())
        smv.set = ui.in.sel;                         /* (undone or redone mid-gesture: the steps shown are the ones) */
    if (cont) {
        smv.base = old.base;
        smv.first = old.first;
        smv.set = old.set;
        smv.keys = old.keys;
        smv.d0 = (int16_t)(old.d0 + old.d);
    }
    for (int q = 0; q < NQUART; q++)
        if (pat_has(&pats.pat[trk][pt], q * PAGE_STEPS))
            smv.pg |= (uint8_t)(1u << q);
    smv.src = clip_from;
    smv.strk = clip_trk;
    smv.spt = clip_pat;
    smv.d = 0;
    smv.on = 1;
}
static int mv_begin(int copy, int snd)               /* a fresh U_PAT stage holds the pattern before the move (1);
                                                      * 0: no room for its lanes; -1: "-" (pat_edit's refusal) */
{
    const int trk = sel_trk();
    const uint8_t *body;
    int nl, pt;
    const __typeof__(smv) old = smv;
    smv.on = 0;
    if ((pt = pat_edit(trk, 0)) < 0)
        return -1;                                   /* ("-": NO PATTERN said, no stage) */
    if (!pat_stage(trk, pt, &body, &nl)) {           /* (no stage or no room for its lanes: refuse) */
        lane_t lanes[UNDO_BUF];
        (void)undo_close(lanes);
        return 0;
    }
    mv_setup(copy, snd, &old);
    return 1;
}
/* (final review m1) a stage's opening drops a pending redo (uh_open), and uh_abort cannot bring it back: with a redo
 * pending, a click that would open a stage is first tried against the pattern's image in proj_stage and its lanes' on
 * the stack (what the stage would hold: pat_stage reads mv_img and mv_img_l in its place) and taken back as a refused
 * preview is (mv_reset). Refused there, it says why and opens nothing: the history is as it was. rot: ROTATE's click
 * (d its offset), else OCT's. 1: go on (no redo pending, or the trial passed: the click is made again, for real).
 * proj_stage is free here as in undo_img_fill: nothing in the trial saves, restores or writes a resource */
static int mv_trial(int snd, int rot, int d)
{
    const int trk = sel_trk(), pt = cur_pat(trk);   /* lint_none: a trial against the stage image, taken back (mv_reset); its callers, step_move and pat_rotate, refuse "-" first */
    const __typeof__(smv) old = smv;
    lane_t lanes[UNDO_BUF];
    uint8_t *img = UNDO_CNT(lanes);
    hit_t hits0[NHIT];
    uh_key_t k;
    int nl, r;
    if (!uh_peek(1, &k))
        return 1;
    memset(img, 0, UNDO_IMG);                        /* (the lanes' image as undo_regs makes it) */
    nl = lanes_get(trk, pt, lanes + 1, UNDO_LANES);
    if (nl < 0) {                                    /* (mv_begin's refusal: the stage could not hold its lanes) */
        say_no_bb(S_CAN_T_MOVE, S_CLEAR_LOCKS_FIRST);
        return 0;
    }
    img[0] = (uint8_t)nl;
    img[1 + nl * sizeof(lane_t)] = 0xFFu;
    undo_img_fill(trk, pt);
    mv_img = proj_stage;
    mv_img_l = img;
    mv_setup(0, snd, &old);
    if (rot) {
        smv.rot = 1;
        smv.rk = rot_key();
        smv.base = 0;
        d %= mv_len();
    }
    memcpy(hits0, pats.hit, sizeof hits0);
    r = mv_apply(trk, pt, d, 1);
    memcpy(pats.hit, hits0, sizeof hits0);
    pat_no_room = 0;
    (void)mv_reset(trk, pt);
    mv_img = mv_img_l = 0;
    smv = old;
    return r >= 0;
}
static void mv_follow(int trk)                       /* the display follows the first moved step, and holds every moved
                                                      * step in its bar (upstream's step_move: ui.held, every destination) */
{
    const int s = mv_at(smv.first, smv.d);
    uint16_t m = 0;
    for (int i = 0; i < mv_n(); i++)
        if (mv_is(i)) {
            const int ds = mv_at(i, smv.d);
            if (ds / 16 == s / 16)
                m |= (uint16_t)(1u << (ds % 16));
        }
    if (!m)
        m = (uint16_t)(1u << (s % 16));
    ui.in.bar = (uint8_t)(s / 16);
    ui.in.bar_cut = 0xFF;
    if (ed_sel_keys()) {                             /* the latched editor / step list follows the moved steps */
        ui.in.sel = m;
        ui.in.sel_first = (uint8_t)(s % 16);
        ui.in.sel_bar = ui.in.bar;
        ui.in.sel_pat = (uint8_t)cur_pat(trk);
        ui.in.sel_trk = (uint8_t)trk;
        ui.in.sel_scene = (uint8_t)cur_scene();
        ui.in.sel_page = ui.page;
        ui.in.held_first = (uint8_t)(s % 16);
    } else {
        ui.in.held = m;
        ui.in.held_first = (uint8_t)(s % 16);
    }
}
static void step_move(int d)                         /* a step held + OCT-/OCT+: it, and any held with it, a step on */
{
    const int trk = sel_trk();
    char t[12];
    int r;
    ui.in.held_used = 1;
    if (pat_none(trk)) {                         /* (ours) "-": refused before mv_trial's preview (pat_edit, in mv_begin,
                                                  * comes after it) */
        say_nopat();
        return;
    }
    mv_written();
    if (smv.on && smv.rot)
        mv_end();                                /* (a move is an edit: ROTATE's turn is over) */
    if (!smv.on) {
        const int snd = is_drum(trk) && !step_empty(pst(tpat(trk), step_shown(ui.in.held_first))) ?
                            ui.in.dsound % NDRUM : 0xFF;
        const int cont = smv.keys && smv.set;       /* (see mv_begin: the same gesture's steps, where they are) */
        const uint16_t shown = smv.keys && ed_sel_keys() ? ui.in.sel : ui.in.held;   /* (restarted after an undo or redo) */
        int any = 0;
        for (int i = 0; i < 16; i++)
            if (cont ? mv_is(i) : shown >> i & 1u) {
                const int sh = cont ? mv_at(i, smv.d) : step_shown(i);
                const step_t *st = pst(tpat(trk), sh);
                any |= snd != 0xFF ? kit_has(st, snd + 1) : !step_empty(st) || st->comp || st->comp2 ||
                                                             step_has_lock(pats.lane, trk, cur_pat(trk), sh);
            }
        if (!any) {
            if (snd != 0xFF)
                say_no_bs(S_NOT_ON_THIS_STEP, DL_SOUND_NAME[snd]);
            else
                say_no_bs(S_NOTHING_TO_MOVE, 0);
            return;
        }
        if (!mv_trial(snd, 0, d))
            return;                                  /* (refused before any stage: said, the history as it was) */
        if ((r = mv_begin(0, snd)) <= 0) {
            if (!r)                              /* (-1: "-", said) */
                say_no_bb(S_CAN_T_MOVE, S_CLEAR_LOCKS_FIRST);
            return;
        }
    }
    if (!smv.keys)
        smv.keys = ui.in.held;
    r = mv_put(smv.d + d);
    if (r < 0)
        return;                                      /* (refused: the last valid preview and offset stayed) */
    ui.in.held_pg = 0;
    ui.in.len_key = 0;
    ui.touched = -1;
    mv_follow(trk);
    num_s((uint32_t)mv_at(smv.first, smv.d) + 1u, bpe_cat(t, S_STEP_7));
    mv_said(r, "MOVED", t);
}
/* Euclid's hits turned with the steps (ROTATE, the Bar page's rotate knob): every entry of the pattern's, or a kit's
 * sound alone (snd 0..), d steps, round its length (its own, else the pattern's loop) */
static void eu_rotate(int trk, int d, int snd)
{
    const int pt = cur_pat(trk), ne = is_drum(trk) ? NDRUM : 1;   /* lint_none: the move's pattern, its stage opened by mv_begin through pat_edit (smv.on) */
    int f, e;
    pat_loop(tpat(trk), &f, &e);
    for (int k = 0; k < ne; k++) {
        const int pu = lane_val(pats.lane, NLANE, trk, pt, LANE_EUC, EU_AT(k) + EU_PULSES);
        int own = lane_val(pats.lane, NLANE, trk, pt, LANE_EUC, EU_AT(k) + EU_LEN), r, n;
        if ((snd != 0xFF && k != snd) || pu == LOCK_NONE || !pu)
            continue;
        r = lane_val(pats.lane, NLANE, trk, pt, LANE_EUC, EU_AT(k) + EU_ROT);
        n = own != LOCK_NONE && own ? own : e - f;
        r = n > 0 ? (((r == LOCK_NONE ? 0 : r) + d) % n + n) % n : 0;
        step_val_put(trk, pt, LANE_EUC, EU_AT(k) + EU_ROT, r ? lane_byte(r) : LOCK_NONE);
    }
}
/* the pattern (snd 0xFF), or a kit's sound alone, d steps along from where the turning started: back at 0 it is as it
 * was. One undo. 0: it could not (it said why; a pattern of one step has nothing to say) */
static int pat_rotate(int d, int snd)
{
    int r;
    if (pat_none(sel_trk())) {                   /* (ours) "-": refused before mv_trial's preview into pattern 1 (pat_edit,
                                                  * in mv_begin, comes after it); the turn's count untouched */
        say_nopat();
        return 0;
    }
    if (tp_len(tpat(sel_trk())) < 2)
        return 0;
    mv_written();
    if (rot_k != rot_key()) {                        /* (another pattern or sound: its count starts from 0) */
        mv_end();
        rot_k = rot_key();
        rot_c = 0;
    }
    if (!rot_now()) {                                /* (a stage of its own: this click, or the first of a turn) */
        mv_end();
        if (!mv_trial(snd, 1, d))
            return 0;                                /* (refused before any stage: said, the history as it was) */
        if ((r = mv_begin(0, snd)) <= 0) {
            if (!r)                              /* (-1: "-", said) */
                say_no_bb(S_CAN_T_MOVE, S_CLEAR_LOCKS_FIRST);
            return 0;
        }
        smv.rot = 1;
        smv.rk = rot_key();
        smv.base = 0;
    }
    r = mv_put((smv.d + d) % mv_len());
    if (r > 0) {                                     /* (not reached: every destination is an origin wiped before the adds, so
                                                      * no step is full, and step_add_plan's lanes are what step_add_core
                                                      * takes; were it, it says so and the row stays) */
        mv_said(r, "ROTATED", 0);
        return 0;
    }
    return r == ADD_OK;
}
/* a moved key let go: its original key bit, not the destination shown; 1: it was one of them. As upstream's KM_STEP
 * release, every moved step stays held (and edited) until the last original key is let go, which ends the gesture;
 * in an editor ui.in.held is the physical keys, so the key's own bit goes (its selection stays) */
static int mv_key_release(int w)
{
    if (!(smv.keys >> w & 1u))
        return 0;
    smv.keys &= (uint16_t)~(1u << w);
    ui.in.step_arm &= (uint16_t)~(1u << w);
    if (ed_sel_keys())
        ui.in.held &= (uint16_t)~(1u << w);
    ui.in.len_key = 0;
    ui.touched = -1;
    if (!smv.keys) {
        ui.in.held = 0;
        ui.in.held_pg = 0;
        ui.in.held_used = 1;
        mv_end();
    }
    return 1;
}
/* a page the lock editor can hold a knob of: one whose knob is a parameter at all (Throws holds the punch's, not
 * one, and a kit's Sends page its key's -- a parameter too) */
static int lock_page(int p, int trk)
{
    for (int k = 0; k < 4; k++)
        if (tp_page_param(p, k, trk) >= 0)
            return 1;
    return 0;
}
/* the top of an effect's knob k (0..2) as a turn holds it: a list's (EK_LIST) its names -- juno's mode its three,
 * 0..2, the gate's pattern its 24 (EFX_NGATE), as upstream's slot_info holds them; any other knob 127. The slot page's
 * turn and the lock editor's both ask it (a stored or locked byte past the top is still a name: juno's kernel reads it
 * modulo 3, the gate's plays pattern 0, "all") */
static int efx_knob_top(int ef, int k)
{
    if (!(ef > EF_OFF && ef < NEF && k >= 0 && k < 3 && EFX[ef].kind[k] == EK_LIST))
        return 127;
    return ef == EF_GATE ? EFX_NGATE - 1 : 2;
}
/* the LFO's start (TP_LDEST: on each note, or free) or its target (TP_LX: E places on in lfo_target_at's list, over
 * those the track has) turned from *mod (TP_LDEST's value) and *lx (TP_LX's), to their new ones */
__attribute__((noinline)) static void lfo_turn(const uint8_t *par, int p, int32_t e, int *mod, int *lx)
{
    const int midi = par[TP_ENGINE] == EG_MIDI, ld = *mod;
    int m, x, at = 0, d = e > 0 ? 1 : -1;
    if (p == TP_LDEST) {
        *mod = midi ? e > 0 : (ld & 3) | (e > 0 ? LD_FREE : 0);
        return;
    }
    for (int i = 0; i < NLFO_TARGET; i++) {      /* (its place, there still or not) */
        lfo_target_at(par, i, &m, &x);
        if (x == *lx && (midi || m == (ld & 3)))
            at = i;
    }
    for (int i = at + d; e && i >= 0 && i < NLFO_TARGET; i += d)
        if (lfo_target_at(par, i, &m, &x)) {
            *lx = x;
            if (!midi)
                *mod = m | (ld & LD_FREE);
            e -= d;
        }
}
__attribute__((noinline)) static void lfo_put(int trk, int mod, int lx)
{
    set_tp(trk, TP_LDEST, mod);                  /* (first: the control's range is its module's) */
    set_tp(trk, TP_LX, lx);
}
/* A turn always sets a lock, including at the lowest value. SEL + knob clears it (knob_clear). */
static void lock_knob(int k, int32_t e)
{
    int trk = sel_trk(), pt, p = tp_page_param(ui.in.edpg - 1, k, trk), ln, lo, hi;
    const uint16_t steps = ed_steps();
    const tp_info_t *in;
    if (p < 0)
        return;
    {                                            /* (a held step's Players pages: the step's player's ranges) */
        uint8_t pp[NTP];
        memcpy(pp, proj.trk[trk].par, NTP);
        if (pl_lock_page())
            pp[TP_PLAYER] = (uint8_t)pl_type(trk);
        in = tp_info_par(p, pp);                 /* (its name; the range: lock_range) */
        lock_range(trk, p, &lo, &hi);
        if (pl_lock_page()) {                    /* (lock_range reads the track's own player: the step's) */
            const tp_info_t *sin = tp_info_par(p, pp);
            /* lock-range: own -- an instrument's player settings (never an aux track's), by the step's own player */
            lo = sin->lo, hi = sin->hi;
        }
    }
    if (no_lock(proj.trk[trk].par, p)) {
        say_no_bs(S_NO_LOCK, in->name);
        ui.in.held_used = 1;
        return;
    }
    if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0) {
        ui.in.held_used = 1;
        return;
    }
    ln = lfind(trk, pt, p, step_shown(0));   /* (the steps held: the bar shown's, one page) */
    if (ln < 0)
        ln = lalloc(trk, pt, p, step_shown(0));
    if (ln < 0) {
        say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
        return;
    }
    for (int i = 0; i < 16; i++)
        if (steps >> i & 1u) {
            int s = step_shown(i), v = pats.lane[ln].val[LV(s)];
            if (is_drum(trk) && !steps_page(ui.page)) {   /* (a kit's sound pages: the key shown put on the step for
                                                  * its own knob; for the whole kit's, only on a step with no sound,
                                                  * so the lock has a hit, the step's own sounds left as they are) */
                step_t *st = pstw(&pats.pat[trk][pt], s);
                if (!kit_has(st, ui.in.dsound + 1) && (tp_dkey(p) >= 0 || !kit_mask(st))) {
                    if (step_empty(st))
                        memset(st, 0, sizeof *st);
                    kit_toggle(st, ui.in.dsound + 1);
                }
            }
            if (v == LOCK_NONE)
                v = proj.trk[trk].par[p];
            if (lfo_aims(proj.trk[trk].par) && (p == TP_LX || p == TP_LDEST)) {   /* (the LFO's target: its module's
                                                  * lock with it) */
                const uint8_t *par = proj.trk[trk].par;
                int m = par[TP_LDEST], x = par[TP_LX], was, lm = p == TP_LDEST ? ln : lfind(trk, pt, TP_LDEST, step_shown(0));
                if (lm >= 0 && pats.lane[lm].val[LV(s)] != LOCK_NONE)
                    m = pats.lane[lm].val[LV(s)];
                if (p == TP_LX)
                    x = v;
                was = m;
                lfo_turn(par, p, e, &m, &x);
                if (lm < 0 && m != was && (lm = lalloc(trk, pt, TP_LDEST, step_shown(0))) < 0) {
                    say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
                    return;
                }
                if (lm >= 0)
                    pats.lane[lm].val[LV(s)] = (uint8_t)m;
                if (p == TP_LX)
                    pats.lane[ln].val[LV(s)] = (uint8_t)x;
                continue;
            }
            const int i1k = p == TP_CAMT ? 0 : p == TP_CTONE ? 1 : p == TP_S1K3 ? 2 : -1;   /* (Insert 1's knob) */
            if ((p >= TP_I2K1 && p <= TP_I2K3) || i1k >= 0) {   /* (an insert's knob: a list's held to its names, by
                                                   * the effect the step plays -- its own lock of the effect, else the
                                                   * track's) */
                const int efp = i1k >= 0 ? TP_CTYPE : TP_I2EF;
                const int le = lfind(trk, pt, efp, s);
                const int ef = le >= 0 && pats.lane[le].val[LV(s)] != LOCK_NONE ? pats.lane[le].val[LV(s)]
                                                                           : proj.trk[trk].par[efp];
                const int top = efx_knob_top(ef, i1k >= 0 ? i1k : p - TP_I2K1);
                pats.lane[ln].val[LV(s)] = (uint8_t)clampi(v + e, lo, top < hi ? top : hi);
            } else
                pats.lane[ln].val[LV(s)] = (uint8_t)clampi(v + e, lo, hi);
        }
    ui.in.held_used = 1;
    touch(k);
    mark_dirty();
}
static void step_clear_locks_held(void)
{
    int trk = sel_trk(), pt = pat_edit(trk, UNDO_RUN_MS);
    const uint16_t steps = ed_steps();
    if (pt < 0)
        return;
    for (int i = 0; i < 16; i++)
        if (steps >> i & 1u)
            step_clear_locks(pats.lane, trk, pt, step_shown(i));
    ui.in.held_used = 1;
    say_bs(S_LOCKS_CLEARED, 0);
    mark_dirty();
}
static void step_clear_held(void)                /* a held step's list, CLEAR STEP: every held step's notes and locks,
                                                  * its own note lanes with them (upstream 7f53fee3; a kit's tune or a
                                                  * sound's own velocity left behind played on the next sound put there) */
{
    int trk = sel_trk(), pt = pat_edit(trk, UNDO_RUN_MS), n = 0, emptied_copy = 0;
    const uint16_t steps = ed_steps();
    tpat_t *tp;
    if (pt < 0)
        return;
    tp = &pats.pat[trk][pt];
    for (int i = 0; i < 16; i++)
        if (steps >> i & 1u) {
            const int s = step_shown(i);
            if (ui.in.tap_copy && clip_ok && clip_kind == CK_STEP && clip_trk == (uint8_t)trk &&
                clip_pat == (uint8_t)pt && clip_from == (uint8_t)s)
                emptied_copy = 1;                /* (the tap's copy is this step: it now copies nothing) */
            if (is_drum(trk) && pat_has(tp, s)) {
                const step_t *st = pst(tp, s);
                for (int k = 1; k <= NDRUM; k++)
                    if (kit_has(st, k))
                        hit_sound_off(trk, pt, s, k - 1);
            }
            if (pat_has(tp, s)) {                /* (no page taken for a step that had none: CLEAR on an empty step of an
                                                  * unallocated quarter took one away for nothing) */
                step_t *w = pstw(tp, s);
                memset(w, 0, sizeof *w);
                w->vel = 100;
            }
            step_clear_notes(pats.lane, trk, pt, s);
            step_clear_locks(pats.lane, trk, pt, s);
            n++;
        }
    if (emptied_copy)
        ui.in.tap_copy = 0;                      /* (a held step arms the tap's copy; clearing it leaves a copy of
                                                  * nothing, and taps then write nothing until a note is played) */
    ui.in.held_used = 1;
    say_bs(n > 1 ? S_STEPS_CLEARED : S_STEP_CLEARED, 0);
    mark_dirty();
}
/* step record: the cursor starts after the pattern's last written step (step 1 if it is empty or full) */
static void step_rec_start(void)
{
    int trk = sel_trk(), last = -1;
    const tpat_t *tp;
    steps_let_go();                              /* (its keys are the steps': a hold from before writes nothing) */
    ui.cursor = 0;
    ui.srec_down = 0;
    ui.srec_span = 0;
    if (!is_seqt(trk))
        return;
    tp = tpat(trk);
    for (int i = 0; i < tp_len(tp); i++)
        if (!step_empty(pst(tp, i)))
            last = i;
    if (last >= 0 && last < tp_len(tp) - 1)
        ui.cursor = (uint8_t)(last + 1);
    ui.in.bar = (uint8_t)(ui.cursor / 16);
}
/* a key while step record is armed: the first of a chord replaces the cursor step (a drum track adds its sound),
 * the others held with it join the same step; v is what the step holds (a note, a sound, an effect + 1, a
 * segment + 1); vel: the chord's first note's velocity is the step's (MIDI in's; 0, the keys': the step's 100) */
static void step_rec_key(int v, int vel)
{
    int trk = sel_trk(), pt;
    step_t *st;
    if (v <= 0 || v > 255 || (pt = pat_edit(trk, UNDO_RUN_MS)) < 0)   /* ("-" set while armed: NO PATTERN) */
        return;
    if (ui.cursor >= tp_len(&pats.pat[trk][pt]))
        ui.cursor = 0;
    if (!ui.srec_down) {
        ui.srec_span = !is_aux(trk) && !is_drum(trk);
        ui.srec_origin = ui.cursor;
        ui.srec_trk = (uint8_t)trk;
        ui.srec_pat = (uint8_t)pt;
    }
    st = pstw(&pats.pat[trk][pt], ui.srec_span && ui.srec_trk == trk && ui.srec_pat == (uint8_t)pt ? ui.srec_origin : ui.cursor);
    if (!ui.srec_down && !is_drum(trk)) {
        memset(st, 0, sizeof *st);                    /* (the step's components and locks go with it: a new note) */
        st->vel = 100;
    }
    if (is_drum(trk)) {
        if (kit_add(st, v))                           /* (a sound new on the step: none of an old one's settings) */
            hit_sound_off(trk, pt, ui.cursor, v - 1);
        if (!st->vel)
            st->vel = 100;
    } else {
        int has = 0, k;
        for (k = 0; k < SN; k++)
            has |= st->note[k] == v;
        for (k = 0; !has && k < SN; k++)
            if (!st->note[k]) {
                st->note[k] = (uint8_t)v;
                break;
            }
        if (!st->vel)
            st->vel = 100;
    }
    if (vel && !ui.srec_down)                    /* (the chord's first note) */
        st->vel = (uint8_t)vel;
    ui.srec_down++;
    mark_dirty();
}
static void step_rec_move(int d)                  /* the cursor a step on (a rest, or the chord written) or back */
{
    int trk = sel_trk(), len;
    char t[16];
    if (!is_seqt(trk))
        return;
    len = tp_len(tpat(trk)) ? tp_len(tpat(trk)) : 1;
    ui.srec_span = 0;
    ui.cursor = (uint8_t)((ui.cursor + d + len) % len);
    ui.in.bar = (uint8_t)(ui.cursor / 16);
    if (ann_on()) {
        num_s((uint32_t)ui.cursor + 1u, bpe_cat(t, S_STEP_7));
        ann_later(t, 0, 150u, plat_ms());
    }
}
static int step_rec_tie(int trk)
{
    unsigned span = ui.srec_span, len = tp_len(tpat(trk));
    char t[16];
    if (!ui.srec_down || !span || !len || ui.srec_trk != trk || ui.srec_pat != cur_pat(trk) ||
        ui.cursor != (ui.srec_origin + span - 1) % len)
        return 0;
    if (span < len) {
        const int pt = pat_edit(trk, UNDO_RUN_MS);   /* the gate: "-" refused, the same stage as the chord's */
        if (pt < 0)
            return 1;
        pstw(&pats.pat[trk][pt], ui.srec_origin)->len = (uint8_t)step_len_code((int)++span * 4);
        step_rec_move(1);
        ui.srec_span = (uint16_t)span;
        mark_dirty();
    }
    bpe_cat(num_s(span, t), S_STEPS);
    say("TIE", t);
    return 1;
}
static void step_rec_clear(void)                  /* REC held + OCT: the cursor's step emptied (a kit's: its sounds' own settings too) */
{
    int trk = sel_trk(), pt = pat_edit(trk, UNDO_RUN_MS);
    step_t *st;
    if (pt < 0)
        return;
    st = pstw(&pats.pat[trk][pt], ui.cursor);
    if (is_drum(trk))
        for (int k = 0; k < NDRUM; k++)
            if (kit_has(st, k + 1))
                hit_sound_off(trk, pt, ui.cursor, k);
    memset(st, 0, sizeof *st);
    st->vel = 100;
    mark_dirty();
}
static void step_rec_key_up(void)
{
    if (ui.srec_down && !--ui.srec_down)
        step_rec_move(1);
}
/* chord mode (a step held, SEQ tapped to turn it on): the keys write the chord onto the selection's steps instead
 * of playing or picking a step (a drum track already toggles its sounds with the held step's black keys: this
 * is melodic tracks only) - on, even past the step's own release, until HOME closes it. A fresh group of keys
 * (none of this chord's still down) replaces the notes the steps held (not their length, tricks, nudge or
 * locks: this edits an existing step, unlike step record's brand-new one); held together, they all land on it */
static void step_chord_key(int v)
{
    int trk = sel_trk();
    if (!is_seqt(trk) || is_drum(trk) || v <= 0 || v > 127)
        return;
    undo_pat(trk, ui.in.sel_pat % NPATT, UNDO_RUN_MS);   /* lint_none: the selection's pattern; ed_check ends the editor on "-" */
    for (int i = 0; i < 16; i++)
        if (ui.in.sel >> i & 1u) {
            step_t *st = chord_step(trk, i);
            int has = 0, k;
            if (!ui.in.chord_down)
                memset(st->note, 0, sizeof st->note);
            if (!st->vel)
                st->vel = 100;
            for (k = 0; k < SN; k++)
                has |= st->note[k] == v;
            for (k = 0; !has && k < SN; k++)
                if (!st->note[k]) {
                    st->note[k] = (uint8_t)v;
                    break;
                }
        }
    ui.in.chord_down++;
    ui.in.held_used = 1;
    mark_dirty();
}
static void step_chord_key_up(void)
{
    if (ui.in.chord_down)
        ui.in.chord_down--;
}

/* the random pool picker's key: a pitch class of the current pattern's pool (pattern.h LANE_POOL) */
static void pool_toggle(int trk, int pat, int pc)
{
    uint16_t m;
    if (!is_seqt(trk) || is_drum(trk))
        return;
    m = lane_pool_get(pats.lane, trk, pat) ^ (uint16_t)(1u << pc);
    undo_pat(trk, pat, UNDO_RUN_MS);             /* lint_none: the selection's pattern (ui.in.sel_pat); ed_check ends the editor on "-" */
    if (lane_pool_set(pats.lane, trk, pat, m) < 0)
        say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
    else
        mark_dirty();
}

/* ------------------------------------------------------------- keys --- */
static void chord_add(int note)
{
    for (int i = 0; i < ui.in.nchord; i++)
        if (ui.in.chord[i] == note)
            return;
    if (ui.in.nchord < 8)
        ui.in.chord[ui.in.nchord++] = (uint8_t)note;
}
static void chord_remember(int note)   /* the key's note into the chord down, and the chord is what a step writes next */
{
    ui.in.tap_copy = 0;                   /* (a note played names the notes again: that replaces the copy, which has no
                                        * exit press of its own - the owner, 2026-11-20) */
    chord_add(note);
    for (int i = 0; i < SN && i < ui.in.nchord; i++)
        ui.in.rem[i] = ui.in.chord[i];
    ui.in.nrem = (uint8_t)(ui.in.nchord > SN ? SN : ui.in.nchord);
}
static void chord_del(int note)
{
    for (int i = 0; i < ui.in.nchord; i++)
        if (ui.in.chord[i] == note) {
            for (int j = i; j + 1 < ui.in.nchord; j++)
                ui.in.chord[j] = ui.in.chord[j + 1];
            ui.in.nchord--;
            return;
        }
}
/* the throws on the keys (Throws, the THROW track): the lower octave the drums', the upper the melodic tracks'. White
 * 16 throws at both: held, for the throws under the hand (one held already gets the other group too); tapped, until it
 * is tapped again. ui.px_held: the keys down, as their throws' bits */
static uint32_t px_both(uint32_t m) { return ui.px_mode & (PXB_ON | PXB_HELD) ? m | (m & 0xFFFu) << 16 | m >> 16 : m; }
static void punch_sync(uint32_t was)             /* the keys' throws from WAS to what is held now (a latched one stays) */
{
    const uint32_t now = px_both(ui.px_held), d = (was ^ now) & ~ui.punch_latched;
    for (int fx = 0; fx < 32; fx++)
        if (d >> fx & 1u)
            engine_punch(fx, now >> fx & 1u, -1);
}
static void punch_key(int k, int on)
{
    const int fx = punch_of_key(k);
    const uint32_t was = px_both(ui.px_held);
    if (fx < 0 && k != PXB_KEY)
        return;
    if (rec_live()) {                            /* (local fork) it writes the throw track's pattern during a take:
                                                  * a level joined to the take's, closed as soon as it is let go */
        if (on)
            undo_take_more(AUX_PUNCH, cur_pat(AUX_PUNCH), 0);
        else
            undo_shut();
    }
    if (k == PXB_KEY) {
        if (on) {
            ui.px_mode = (uint8_t)((ui.px_mode & PXB_ON) | PXB_HELD | (ui.px_held ? PXB_USED : 0));
            ui.px_ms = plat_ms();
        } else {
            if (!(ui.px_mode & PXB_USED) && plat_ms() - ui.px_ms < 400u) {
                ui.px_mode ^= PXB_ON;
                say_bb(S_BOTH_GROUPS, ui.px_mode & PXB_ON ? S_ON : S_OFF);
            }
            ui.px_mode &= PXB_ON;
        }
        punch_sync(was);
        return;
    }
    if (!on) {
        ui.px_held &= ~(1u << fx);
        punch_sync(was);
        return;
    }
    punch_remember(fx + 1);                      /* (the effect kind's slot, and the copy a played throw replaces, as a
                                                  * note played replaces the notes' - chord_remember: it is the effect
                                                  * slice's whichever track is selected) */
    ui.px_mode |= ui.px_mode & PXB_HELD ? PXB_USED : 0;
    if (proj.trk[AUX_PUNCH].par[TP_E1]) {            /* latch: a press starts it, the next ends it (both groups': one of
                                                      * them off yet, both on) */
        const uint32_t m = px_both(1u << fx), off = (ui.punch_latched & m) == m;
        for (int i = 0; i < 32; i++)
            if (m >> i & 1u && (ui.punch_latched >> i & 1u) == off)
                engine_punch(i, !off, -1);
        ui.punch_latched = off ? ui.punch_latched & ~m : ui.punch_latched | m;
        return;
    }
    ui.px_held |= 1u << fx;
    punch_sync(was);
}
/* a song slot inserted at (added) or deleted from AT while the song plays: the slot playing keeps playing (a deleted
 * one: the slot now in its place comes at the bar line, for all its bars; bar_end stays put while song_rep > 1) */
static void song_edited(int at, int added)
{
    const song_t *sg = &pats.song;
    if (!seq.song_on || !playing())
        return;
    if (seq.cl_on && (added ? at <= seq.cl_slot : at < seq.cl_slot))   /* (a loop of a change: the same slot's) */
        seq.cl_slot = (uint8_t)(seq.cl_slot + (added ? 1 : -1));
    if (added ? at <= seq.song_pos : at < seq.song_pos)
        seq.song_pos = (uint8_t)(seq.song_pos + (added ? 1 : -1));
    else if (!added && at == seq.song_pos && at < sg->len)
        seq.song_rep = (uint8_t)((sg->slot[at].rep ? sg->slot[at].rep : 1) + 1);
}
/* a scene: stopped, at once; playing, cued (SCENE_BAR / SCENE_END; the scene playing while another waits:
 * the cue is off) */
static void scene_go(int n, int when)
{
    int cur = cur_scene();
    char t[16];
    if (!pats.scene[n].used) {
        undo_arr();
        ui.scene_from = (uint8_t)cur;            /* (what an undo of the scene made goes back to: a key's press, the
                                                  * PRESET knob's and MIDI's too) */
        pats.scene[n] = pats.scene[cur];
        pats.scene[n].used = 1;
        if (pats.scene_mod[n]) {                 /* (ours, S22: the scene's MOD column in a stage of its own above the
                                                  * scenes', opened once theirs is written, so one undo takes both;
                                                  * none when it changes nothing) */
            undo_join();
            undo_mod(mod_pat_now(), 0, UNDO_RUN_MS);
            pats.scene_mod[n] = 0;               /* (a new scene's MOD: none, "-") */
        }
        mark_dirty();
        num_s((uint32_t)n + 1u, bpe_cat(t, S_S));
        say_bs(S_NEW_SCENE, t);
    }
    engine_scene(n, playing() ? when : SCENE_NOW);
    proj.scene = (uint8_t)n;
    if (rec_live() && undo_take && undo_rec_trk < NSEQT) {   /* (local fork) the take goes on into the new scene's
                                                  * pattern for its track: its own stage, joined to the take's.
                                                  * engine_scene only queues the change, so cur_pat is the old one) */
        int np = pats.scene[n].pat[undo_rec_trk] < NPATT ? pats.scene[n].pat[undo_rec_trk] : 0;   /* ("-": 0, the
                                                  * sequencer's mapping) */
        undo_take_more(undo_rec_trk, np, 1);
        undo_rec_pat = (uint8_t)np;
    }
}
static int scene_when(void)                      /* SWITCH SCENES AT (HOME + PRESETS and the knob too, as the white
                                                  * keys: #54) */
{
    return SCENE_AT[scene_at()];
}
static int scene_aim(void) { return seq.cue < NSCENE ? seq.cue : cur_scene(); }   /* the knob steps from the cue */
static int scene_next(int d)                    /* PRESETS (HOME held anywhere, Arrange alone): the next scene in use
                                                 * from the cue, round; it makes none (a white key does: #28) */
{
    int n = scene_aim();
    for (int i = 0; i < NSCENE; i++) {
        n = ((n + d) % NSCENE + NSCENE) % NSCENE;
        if (pats.scene[n].used)
            break;
    }
    return n;
}
static void scene_key(int k, int w, int when)    /* a white key on Arrange; again while its scene waits: now */
{
    char t[8];
    ui.kmode[k] = KM_SCENE;
    ui.knote[k] = (uint8_t)w;
    ui.scene_from = (uint8_t)cur_scene();        /* (a long hold asks to clear it: scene_hold) */
    ui.scene_made = (uint8_t)!pats.scene[w].used;
    if (playing() && seq.cue == w && w != cur_scene())
        when = SCENE_NOW;
    else if (playing() && w != cur_scene()) {
        num_s((uint32_t)w + 1u, bpe_cat(t, S_S));
        {
            char wb[BPE_STR_MAX + 1];
            sp_msg(t, bpe_str(scene_at_name(when), wb), 0);
        }
    }
    scene_go(w, when);
}
/* a scene's key held to clear it: what its press did is taken back first, so the scene playing stays while LOOM-8
 * asks (a cue withdrawn; a scene the press made, a copy, empty again and the one before it back). 1: nothing to ask */
static int scene_hold(int w)
{
    int from = ui.scene_from;
    char t[8];
    if (seq.cue == w) {
        engine_scene(cur_scene(), SCENE_BAR);    /* (the scene playing again: the cue is off) */
        proj.scene = (uint8_t)cur_scene();       /* (and the project's: scene_go set it at the press; left there, a
                                                  * clear of the scene cued left it on a cleared scene) */
    }
    if (!ui.scene_made)
        return 0;
    if (cur_scene() == w && from < NSCENE && from != w) {
        engine_scene(from, SCENE_NOW);           /* (a copy of it: nothing changes to the ear) */
        proj.scene = (uint8_t)from;
    }
    pats.scene[w].used = 0;
    num_s((uint32_t)w + 1u, bpe_cat(t, S_S));
    say_bs(S_EMPTY, t);
    return 1;
}
static void track_select(int t)
{
    const int was_mod = mod_sel(), was_thr = proj.trk_sel == AUX_PUNCH, on_edit = page_group(ui.page) == G_EDIT;
    if (t != AUX_MOD)
        t = (t % NALLTRK + NALLTRK) % NALLTRK;
    if (t == proj.trk_sel)
        return;
    engine_keys_off(sel_trk());
    /* A key down, and the page an editor was opened on, name cells of the track they were pressed or opened on, not the
     * kind's slot: they never cross a track change, so they are cleared here first - in the slice that is about to be
     * put aside or kept, before the swap below (the fields sit in the slice for one struct, not to be carried) */
    ui.in.nchord = 0;
    ed_end();                                    /* (the selection with them: the steps were this track's) */
    if (was_mod) {                               /* (ours, beside S13) MOD let go: the slice is T1's kind's again,
                                                  * its own bar back (put aside on entering), no step of the Lanes
                                                  * page held in it */
        const int kd = content_kind(sel_trk());
        ui.in.step_arm = 0;
        ui.in.held_first = 0;
        ui.in.bar = kinds[kd].bar;
    } else if (ui.in.bar != ui.in.bar_cut)       /* the bar chosen, kept for the kind's next track (55332d1) */
        ui.in.bar_want = ui.in.bar;
    in_kind_swap(content_kind(sel_trk()), content_kind(t < NALLTRK ? t : 0));   /* (what the swap carries is the kind's
                                                  * slot: the copy, the remembered note, effect and shown sound, the
                                                  * bar; two tracks of one kind keep it - the carry a chord played on
                                                  * COND is what a pad track's tap writes. The MOD track: T1's,
                                                  * sel_trk's while it is picked) */
    proj.trk_sel = (uint8_t)t;
    if (!is_aux(t)) {
        ui.last_inst = (uint8_t)t;
        band_follow();
    }
    if (t == AUX_MOD) {                          /* LEARN stays armed off the MOD track (a knob on another track's page,
                                                  * #105); back on it with none turned, it ends. The MOD track: its
                                                  * page (Arrange, Song and GLO's stay) */
        ui.mod_learn = 0;
        int b = PAGE_BTN[page_group(ui.page)].btn;
        kinds[content_kind(sel_trk())].bar = ui.in.bar;   /* (ours) T1's kind's bar put aside: the Lanes page's
                                                  * steps are bars of their own, from bar 1 */
        ui.in.step_arm = 0;
        ui.in.held_first = 0;
        ui.in.bar = 0;
        if (b != B_HOME && b != B_GLO && ui.page != P_MOD) {
            ui.mod_from = ui.page;               /* (ALGORITHM past the MOD track comes back here: #54) */
            ui.page = P_MOD;
        }
    } else {                                     /* (ours, beside #54) a track with fewer pages: back to the button's
                                                  * first; off the MOD track, the page it was reached from */
        int g;
        if (was_mod && ui.page == P_MOD)         /* off the MOD track: the page it was reached from (#54: LFO, past
                                                  * MOD with ALGORITHM, came out on Steps) */
            ui.page = ui.mod_from > P_BAND && ui.mod_from != P_MOD ? ui.mod_from : P_STEPS;
        if ((ui.page == P_THROWS || ui.page == P_NOFX) && ui.alg_from)   /* the last track had no such page: the one turned from (#129) */
            ui.page = ui.alg_from;
        else if (was_thr && ui.page == P_THROWS && ui.thr_edit)   /* off the THROW track: EDIT's pages again */
            ui.page = P_ENGINE;
        ui.alg_from = 0;
        if (t == AUX_PUNCH)
            ui.thr_edit = (uint8_t)on_edit;
        g = page_group(ui.page);
        if (grp_index(ui.page) < 0) {
            const uint8_t pg = (uint8_t)grp_page(g, 0);
            if (pg == P_THROWS || pg == P_NOFX)
                ui.alg_from = ui.page;
            ui.page = pg;
        }
    }
    ui.touched = -1;
    if (t != AUX_MOD) {                          /* the bar shown inside the new track's pattern: past its end, a tap
                                                  * wrote a step there and made it longer, unasked (a tester's T2 grew
                                                  * to 32 from T1's bar 2, 2026-12-04). The bar chosen is kept, so a
                                                  * longer track further on shows it again (bar 2 of T3 and T5, past a
                                                  * 16-step T4); moved on the shorter one, the bar moved there counts.
                                                  * (Ours: the bar is the kind's, kinds[]) */
        ui.in.bar_cut = 0xFF;
        ui.in.bar = ui.in.bar_want;
        if (is_seqt(t) && ui.in.bar * 16 >= tp_len(tpat(t)))
            ui.in.bar = ui.in.bar_cut = (uint8_t)((tp_len(tpat(t)) - 1) / 16);
    }
    if (ui.rec_armed)
        step_rec_start();
    if (ui.in.dsound >= DL_NSOUND)
        ui.in.dsound = 0;
}
/* Band arrived on (or a project loaded there). Its track is one of T1-T8: with another picked (COND, THROW, WEAVE, MOD, an
 * effect's), the instrument played last. ROLE and ENGINE are its list's, or start from its sound as it is now (band_follow) */
static void band_pick(void)
{
    if (mod_sel() || is_aux(sel_trk()))
        track_select(band_trk());                /* (band_follow with it) */
    else
        band_follow();
}
/* ALGORITHM (and PRESETS on Mix) through the tracks the page has: Mix its strips (T1-T8, FX I, FX II), every other
 * page the tracks that play (T1-T8, the conductor, the throws, the weave), Band T1-T8
 * (MIXT's first eight) */
static void track_step(int e)
{
    static const uint8_t MIXT[10] = {0, 1, 2, 3, 4, 5, 6, 7, AUX_FX1, AUX_FX2};
    static const uint8_t SEQT[12] = {0, 1, 2, 3, 4, 5, 6, 7, AUX_BRAIN, AUX_PUNCH, AUX_WEAVE, AUX_MOD};
    const uint8_t *L = ui.page == P_MIX || ui.page == P_BAND ? MIXT : SEQT;
    int N = ui.page == P_MIX ? 10 : ui.page == P_BAND ? NTRK : 12, i, d = e > 0 ? 1 : -1, n = e > 0 ? e : -e,
        cur = mod_sel() && ui.page != P_MIX ? AUX_MOD : sel_trk();
    if (ui.page == P_MOD && mod_sel()) {         /* the MOD page: ALGORITHM through its lanes, then on to the tracks */
        uint8_t ix[NMODL];
        int nl = mod_lanes_now(ix), at = ui.mod_lane < nl ? ui.mod_lane : nl - 1;
        if (nl && at + d >= 0 && at + d < nl) {  /* (ours, S40: unsaid - the page names it, "2/3 smooth", and the
                                                  * reader reads the page again, sp_trk_sig) */
            ui.mod_lane = (uint8_t)(at + d);
            return;
        }
    }
    for (i = 0; i < N && L[i] != cur; i++)
        ;
    if (i == N) {                                /* (not in the list: from where it would sit) */
        for (i = 0; i < N && L[i] < cur; i++)
            ;
        if (d > 0)
            n--;
    }
    i = ((i + d * n) % N + N) % N;
    if (L[i] == AUX_WEAVE && ui.page == P_ARRANGE)   /* (Arrange has no WEAVE row: past it) */
        i = ((i + d) % N + N) % N;
    if (L[i] == AUX_MOD && page_group(ui.page) == G_GLO)   /* (nor GLO's pages anything of MOD's: its keys play T1 there) */
        i = ((i + d) % N + N) % N;
    if (L[i] == AUX_MOD)
        ui.mod_lane = (uint8_t)(d > 0 ? 0 : NMODL - 1);   /* (its first lane from below, its last from above) */
    track_select(L[i]);
}
static void solo_begin(int trk) { ui.solo |= (uint16_t)(1u << trk); }   /* a track joins the solo (Mix: the others
                                                  * muted at the mixer while it lasts, mix_send; the host's `solo`) */
static void solo_end(void)
{
    ui.solo_lat = 0;
    ui.solo = 0;
}
/* the keys as a keyboard for the selected track (the play pages; Steps with SEQ held or while recording): they
 * play it and set what a step press writes; step record writes the cursor step */
static void weave_key(int k, int on);           /* (below: the weave) */
/* a sound page's own button held on its pages (EDIT on Engine...): the keys play, and ALGORITHM turns EDIT's engine */
static int page_btn_held(int b)
{
    return (ui.btn >> b & 1u) && PAGE_BTN[page_group(ui.page)].btn == b;
}
static int tk_take(int k, int trk, int note);   /* (below key_down: the keys on time) */
static int free_keys(void)   /* free play on Steps, SEQ not held and not recording: the keys a keyboard (LOOM 45e16aed) */
{
    return ui.freeplay && ui.page == P_STEPS && !is_aux(sel_trk()) && !(ui.btn >> B_SEQ & 1u) && !ui.rec_armed &&
           !seq.rec && !seq.rec_wait;
}
static void keyboard_down(int k)
{
    int trk = sel_trk(), b = ordinal(BLACK_K, 11, k), srec = ui.rec_armed && !playing();
    if (trk == AUX_BRAIN) {
        ui.kmode[k] = KM_BRAIN;
        ui.knote[k] = (uint8_t)key_note(k);
        engine_brain_key(key_note(k), 1);
        chord_remember(key_note(k));
        if (srec)
            step_rec_key(key_note(k), 0);
        return;
    }
    if (trk == AUX_WEAVE) {                      /* the WEAVE track: white keys 1-10 weave T1-T8, COND, THROW */
        ui.kmode[k] = KM_WEAVE;
        weave_key(k, 1);
        return;
    }
    if (trk == AUX_PUNCH) {
        ui.kmode[k] = KM_PUNCH;
        punch_key(k, 1);
        if (srec) {                              /* (both groups': the other's too, on the step the keys write; white 16
                                                  * pressed after them, theirs) */
            const uint32_t m = px_both(k == PXB_KEY ? ui.px_held : punch_of_key(k) >= 0 ? 1u << punch_of_key(k) : 0);
            const int down = ui.srec_down + (k != PXB_KEY);
            for (int i = 0; i < 32; i++)
                if (m >> i & 1u)
                    step_rec_key(i + 1, 0);
            if (m)
                ui.srec_down = (uint8_t)down;    /* (the keys down, not the throws) */
        }
        return;
    }
    if (is_aux(trk))
        trk = inst_trk();                        /* FX tracks: the keys audition the instrument selected last */
    if (b >= 0 && is_drum(trk) && (ui.btn >> B_SEQ & 1u) && !srec && !rec_live() && !steps_page(ui.page)) {
        ui.kmode[k] = KM_IDLE;                   /* a kit's page, SEQ held: a black key picks the key it edits without a
                                                  * sound (as on Steps; alone it picks and plays it, playing too) */
        ui.btn_used |= 1u << B_SEQ;              /* (SEQ's release then stays on this page) */
        dsound_show(key_sound(k) - 1);
        say_bs(S_KEY, DL_SOUND_NAME[ui.in.dsound]);
        return;
    }
    {
        int note = is_drum(trk) ? key_sound(k) : key_note(k);
        ui.kmode[k] = KM_PLAY;
        ui.knote[k] = (uint8_t)note;
        if (!tk_take(k, trk, note))              /* (the tick played it at its press: app_tick) */
            engine_key(trk, note, 1, 127);
        chord_add(note);
        if (is_drum(trk)) {                      /* a drum key: its sound is the one shown (Steps with SEQ held; a
                                                  * black key on the sound pages picks the key the knobs edit) */
            if ((steps_page(ui.page) || b >= 0) && ui.in.dsound != note - 1) {   /* (a black key on a kit's page picks
                                                  * the key it edits and plays it, playing too: as on Steps, 2026-12-04) */
                dsound_show(note - 1);
                if (!steps_page(ui.page) || !playing())
                    say_bs(S_KEY, DL_SOUND_NAME[ui.in.dsound]);
            }
        } else if (!is_aux(sel_trk())) {
            chord_remember(note);
            if (ui.page == P_EUC && eu_get(trk, EU_PULSES) && !pat_none(trk)) {   /* (Euclid's note: the key played on its
                                                  * page; seam 7: one stage, with the step record's when armed) */
                const int pt = pat_edit(trk, UNDO_RUN_MS);
                if (pt >= 0) {
                    eu_put(trk, pt, EU_NOTE, note);
                    mark_dirty();
                }
            }
        }
        if (srec && !is_aux(sel_trk()))
            step_rec_key(note, 0);
    }
}
/* PAT LEN: HOME uses raw detents throughout; the ordinary (accelerated) turn keeps bar snapping above 64. */
static int len_turn(int n, int e, int clicks)
{
    const int b = (int)seq_bar_six(&pats);
    if (home_held())
        return clampi(n + clicks, 1, NSTEP);
    for (; e > 0; e--)
        n += n >= 64 ? b - n % b : 1;
    for (; e < 0; e++)
        n -= n > 64 ? (n % b ? n % b : b) : 1;
    return clampi(n, 1, NSTEP);
}
/* the last bar OCT reaches: the first four bars always, else one past the pattern's (to write one more), 16 at most */
static int bar_last(void)
{
    if (!is_seqt(sel_trk()))
        return NBAR - 1;                         /* (the WEAVE track: 64 steps) */
    int n = (tp_len(tpat(sel_trk())) + 15) / 16;
    return n < NBAR ? NBAR - 1 : n < NSTEP / 16 ? n : NSTEP / 16 - 1;
}
/* a picked row's result, as action_run reports it: it stayed where it is (refused, or done in place such as the lane
 * picked or a child list opened), it completed (the caller decides the exit: up one list, or a project's, all levels),
 * or it asked a question (the list waits under it, and the answer takes the same exit) */
enum { AR_STAY, AR_DONE, AR_ASK };
static int act_res;                               /* the operation running's own result: 0 it did what was asked, -1 it
                                                   * refused (a save that did not write, a paste of another kind, a full
                                                   * pool). A message alone is not a refusal: "PASTED, LOCKS FULL"
                                                   * completed. Only a completed row leaves the list */
static uint8_t pend_act, pend_list;               /* the row a question waits under: its action, and that a list's
                                                   * row asked it (not a shortcut's) */
static void list_done(int a);                     /* (below: where a completed row leaves the lists) */
static void ask_end(int yes);
static void act_clear_scene(void);
static void act_save_slot(int slot);
static void weave_set(int t, int from, int pat, int rule);   /* (below: the weave) */
static void pattern_octave(int t, int d);          /* (below) */
/* a white step key under the steps' own list or a latched lock / trick editor: it changes the selection instead of
 * writing a note or a step (Q1); the one predicate key_down and key_plays share (chord mode's keys are notes: it writes
 * the chord, so it is not one) */
static int sel_key(int k) { return ed_sel_keys() && ordinal(WHITE_K, 16, k) >= 0; }
/* Q1: the first white step key down replaces the selection, a key pressed while another step is down adds to it. Only
 * the keys down are held (ui.in.held): the selection stays when they are let go. */
static void step_sel_key(int k, int w)
{
    if (!ui.in.held && !(smv.on && smv.rot))
        mv_end();                                /* (nothing held: any gesture before is over; ROTATE's turn goes on) */
    if (ui.in.held && smv.keys) {                /* (steps moved: their original keys are still down) */
        ui.kmode[k] = KM_IDLE;
        return;
    }
    ui.kmode[k] = KM_STEPSEL;
    if (ui.in.held) {                            /* (another step down: it adds) */
        ui.in.sel |= (uint16_t)(1u << w);
        ui.in.held_multi = 1;
    } else {                                     /* (the first step down: it replaces) */
        ui.in.sel = (uint16_t)(1u << w);
        ui.in.sel_first = (uint8_t)w;
        ui.in.held_first = (uint8_t)w;
        ui.in.held_multi = 0;
    }
    ui.in.held |= (uint16_t)(1u << w);
    ui.in.held_used = 1;
    ui.touched = -1;
}
/* The last step key let go: an editor that owns the steps latches, so its page and its selection stay with it. With no
 * editor, the hold's temporary page and a selection only a temporary editor's list took end with the key. Closing a
 * page's own list is the caller's, not this: a KM_STEP key pressed first let go dismisses it as it always did, and the
 * steps' own keys do not dismiss a list they do not own (one that opened after HOME). */
static void step_last_go(void)
{
    if (ui.in.ed)
        return;                                  /* (an editor latches: its page and its steps are its own till it ends) */
    ui.in.edpg = 0;                              /* (a kit's temporary page lasts to the last release) */
    sel_release();                               /* (a selection a temporary editor's list took ends with it) */
}
static void step_let_go(int w)                    /* a step's key let go under the steps' own list or a latched lock /
                                                   * trick editor: its bit down, its release no tap, no length, no
                                                   * copy; the last one ends the hold's temporary page if neither owns
                                                   * the steps (HOME first) */
{
    ui.in.step_arm &= (uint16_t)~(1u << w);
    ui.in.len_key = 0;
    ui.in.held &= (uint16_t)~(1u << w);
    if (ui.in.held)
        ui.in.held_first = (uint8_t)__builtin_ctz(ui.in.held);
    else {
        ui.in.held_pg = 0;
        if (!(lst.open && lst.step))             /* (the steps' own list owns the selection: it stays until it closes) */
            step_last_go();
    }
    ui.touched = -1;
}
/* Keep the key handlers and button_up out of input: smaller linked code at -Oz (SYNC, 2026-12-14). */
/* Mix's keys, on Mix or with GLO held: 1 when k is one of them (FX I and II's, and the track picked, on Mix alone) */
static int mix_key(int k, int b, int w)
{
    static const uint8_t T[11] = {0, 1, 2, 3, 4, 5, 6, 7, AUX_FX1, AUX_FX2, 0xFF};
    const int on_mix = ui.page == P_MIX, kh = mix_kit_hold();
    if (b >= 0) {
        if (T[b] == 0xFF || (!on_mix && T[b] >= NTRK))
            return on_mix;
        ui.kmode[k] = KM_SOLO;                   /* a tap mutes its audio, a hold solos it (holds()); FX I and II:
                                                  * picked only (no mute) */
        ui.knote[k] = T[b];
        if (on_mix)
            track_select(T[b]);
        if (T[b] < NTRK && home_held()) {         /* HOME held: its solo on or off (it stays: SOLO; several: together) */
            ui.kmode[k] = KM_IDLE;
            ui.btn_used |= 1u << B_HOME;          /* (HOME's own release: nothing) */
            ui.solo ^= (uint16_t)(1u << T[b]);
            ui.solo_lat = ui.solo;
            if (ui.solo >> T[b] & 1u)
                say_bs(S_SOLO, TRACK_NAME[T[b]]);
            else
                say_bs(S_SOLO_OFF, 0);
            return 1;
        }
        if (T[b] < NTRK && (ui.btn >> B_SEL & 1u)) {   /* SEL held: wet only (again: on), at once */
            ui.kmode[k] = KM_IDLE;
            ui.solo_tap_trk = 0xFF;
            mix_put(T[b], proj.mixm[T[b]] == MIX_WET ? MIX_ON : MIX_WET);
            mix_say(T[b]);
        }
        return 1;
    }
    if (w >= 0 && kh >= 0) {                     /* a kit's black key held: white keys 1-11 its keys' audio */
        const int t = ui.knote[kh] & 0x7F;
        ui.knote[kh] |= 0x80;                    /* (its release then leaves the track as it is, and no solo) */
        if ((ui.solo & ~ui.solo_lat) >> t & 1u)
            ui.solo &= (uint16_t)~(1u << t);
        if (w < NDRUM)
            mix_sound(t, w);
        return 1;
    }
    return 0;
}
/* Band writes no steps: a kit's white keys (w: the white key, -1 a black one) do nothing there, its black keys pick and
 * play its sounds */
static int band_idle_key(int w) { return ui.page == P_BAND && w >= 0 && is_drum(sel_trk()); }
static __attribute__((noinline)) void key_down(int k)
{
    int trk = sel_trk(), w = ordinal(WHITE_K, 16, k), b = ordinal(BLACK_K, 11, k), p = ui.page;
    ui.kmode[k] = KM_NONE;
    ui.key_t[k] = plat_ms();
    if (ui.ask) {
        if (ui.ask_yes == act_clear_scene && w >= 0)   /* CLEAR SCENE?: a scene's key (that one again too) is no */
            ask_end(0);
        return;
    }
    if (ui.btn >> B_SAVE & 1u) {
        ui.kmode[k] = KM_SAVE;
        ui.knote[k] = (uint8_t)(w < 0 ? 255 : w);
        return;
    }
    if (ui.btn >> B_GLO & 1u) {                  /* GLO held: Mix's keys from any page, the page and the track kept (#71);
                                                  * the others nothing: no sound, no step, no selection's key */
        mix_key(k, b, w);
        return;
    }
    if (sel_key(k) && (lst.open || !home_held())) {   /* the same white keys on Steps and a kit's sound pages */
        step_sel_key(k, w);
        return;
    }
    if (band_idle_key(w)) {                      /* (a list open too) */
        ui.kmode[k] = KM_IDLE;
        return;
    }
    if (lst.open) {
        keyboard_down(k);
        return;
    }
    if (home_held()) {                           /* (HOME shifts the knobs and buttons; its white keys on Arrange tap
                                                  * the tempo and nothing else: no note, no step, nothing recorded; on
                                                  * Mix, HOME + a black key solos: mix_key) */
        if (p == P_ARRANGE && w >= 0)
            tempo_tap();
        if (p == P_MIX && b >= 0)
            mix_key(k, b, w);
        return;
    }
    if (p == P_GLFO && w >= 0 && w < NDRUM + 1) {   /* the shared LFO on a kit: white keys 1-11 its sound, 12 every one */
        set_tp(AUX_BRAIN, TP_P1, w == NDRUM ? 0 : w + 1);
        if (w == NDRUM)
            say_bb(S_KIT_SOUND, S_ALL);
        else
            say_bs(S_KIT_SOUND, DL_SOUND_NAME[w]);
        return;
    }
    if (p == P_GLFO && b >= 0 && b < NTRK) {     /* the shared LFO: black keys 1-8 the tracks it moves */
        int q = b < 4 ? TP_LX : TP_LX2, bit = 1 << (b & 3);
        uint8_t v = proj.trk[AUX_BRAIN].par[q];
        set_tp(AUX_BRAIN, q, (v & 15) ^ bit);
        say_bs(proj.trk[AUX_BRAIN].par[q] & bit ? S_LFO_ON : S_LFO_OFF, TRACK_NAME[b]);
        return;
    }
    if (p == P_ARRANGE || p == P_SONG) {
        if (w >= 0) {
            if (p == P_SONG) {
                song_t *sg = &pats.song;
                int at = ui.name_slot < sg->len ? ui.name_slot + 1 : sg->len;   /* after the slot picked (or at the end) */
                if (sg->len >= NSONG) {
                    say_no_bb(S_SONG_FULL, S_64_SLOTS_AT_MOST);
                    return;
                }
                undo_arr();
                for (int i = sg->len; i > at; i--)
                    sg->slot[i] = sg->slot[i - 1];
                sg->slot[at].scene = (uint8_t)(ui.scene_pg * 16 + w);
                sg->slot[at].rep = at ? sg->slot[at - 1].rep : SONG_REP_DEF;   /* the slot before's bars (the first: 4) */
                sg->slot[at].rise = 0;
                slot_tail_set(&sg->slot[at], 0);
                sg->len++;
                song_edited(at, 1);
                ui.name_slot = (uint8_t)at;              /* the knobs on the slot just added: its bars next */
                mark_dirty();
                {
                    char t[16];
                    num_s((uint32_t)sg->slot[at].scene + 1u, bpe_cat(t, S_S));
                    say_bs(S_INSERTED, t);
                }
                return;
            }
            {
                int kh = kit_mute_hold();
                if (p == P_ARRANGE && kh >= 0) {   /* a kit's black key held: white keys 1-11 its sounds' mutes */
                    ui.knote[kh] |= 0x80;            /* (its release then leaves the track as it is) */
                    if (w < NDRUM)
                        kit_sound_mute(ui.knote[kh] & 0x7F, w);
                    return;
                }
            }
            scene_key(k, ui.scene_pg * 16 + w, scene_when());
        } else if (b >= 0 && b < NSEQT) {
            ui.kmode[k] = KM_MUTE;
            ui.knote[k] = (uint8_t)b;
            if (is_drum(b))                         /* a kit: muted when let go, unless its sounds were (kit_mute_hold) */
                return;
            set_mute(b, !(seq.mute >> b & 1u));
            say_bs(seq.mute >> b & 1u ? S_MUTED : S_UNMUTED, TRACK_NAME[b]);
        } else if (b == MOD_BIT && p == P_ARRANGE) {   /* black key 11: the MOD track (its lanes freeze where they are) */
            set_mute(MOD_BIT, !(seq.mute >> MOD_BIT & 1u));
            say_bb(seq.mute >> MOD_BIT & 1u ? S_MUTED : S_UNMUTED, S_MOD);
        }
        return;
    }
    if (p == P_MOD) {                            /* the MOD page: white keys its steps (held: KNOB 4 their value) */
        if (w >= 0) {
            ui.kmode[k] = KM_STEP;
            if (!ui.in.held) {
                ui.in.held_first = (uint8_t)w;
                ui.in.held_used = 0;
                ui.in.held_multi = 0;
            } else
                ui.in.held_multi = 1;
            ui.in.held |= (uint16_t)(1u << w);
            ui.touched = -1;
        }
        return;
    }
    if (steps_page(p) && trk == AUX_WEAVE) {     /* WEAVE's steps: a tap adds the tracks last woven, again clears;
                                                  * held: black keys 1-10 its tracks, a later white key its end */
        wvpat_t *wp = &pats.weave[pats.scene[cur_scene()].weave % NPATT];
        if (w >= 0 && ui.wv_step >= WV_NSTEP) {
            ui.kmode[k] = KM_STEP;
            ui.wv_step = (uint8_t)(ui.in.bar % NBAR * 16 + w);
            ui.in.held_used = 0;
        } else if (w >= 0) {
            int s = ui.in.bar % NBAR * 16 + w, l = s - ui.wv_step + 1;
            ui.kmode[k] = KM_IDLE;
            if (l > 0) {
                undo_arr();
                wp->st[ui.wv_step].len = (uint8_t)(l > WV_NSTEP ? WV_NSTEP : l);
                ui.in.held_used = 1;
                mark_dirty();
            }
        } else if (b >= 0 && b < NSEQT && ui.wv_step < WV_NSTEP) {
            wv_step_t *st = &wp->st[ui.wv_step];
            uint32_t m = wv_mask(st) ^ 1u << b;
            undo_arr();
            ui.kmode[k] = KM_IDLE;
            st->m1 = (uint8_t)(m >> 8);
            st->m0 = (uint8_t)m;
            if (!st->len)
                st->len = 4;
            ui.in.held_used = 1;
            say_sb(TRACK_NAME[b], m >> b & 1u ? S_ADDED_TO_STEP : S_REMOVED_FROM_STEP);
            mark_dirty();
        }
        return;
    }
    if (steps_page(p)) {                         /* Steps and Bar */
        if (!is_seqt(trk))
            return;
        if (free_keys()) {                       /* free play: a keyboard (SEQ held: as without it, below) */
            keyboard_down(k);
            return;
        }
        if (pat_none(trk) && (w >= 0 || (ui.btn >> B_SEQ & 1u) || recording())) {   /* "-": no steps to write */
            ui.kmode[k] = KM_IDLE;
            say_nopat();
            return;
        }
        if (p == P_STEPS && ui.in.ed == ED_CHORD && !is_drum(trk)) {   /* chord mode: a key writes the chord */
            int note = key_note(k);
            ui.kmode[k] = KM_STEPCHORD;
            ui.knote[k] = (uint8_t)note;
            engine_key(trk, note, 1, 127);
            if (ui.in.chord_pool)
                pool_toggle(trk, ui.in.sel_pat % NPATT, note % 12);
            else
                step_chord_key(note);
            return;
        }
        if (b >= 0 && is_drum(trk) && !ui.in.held && (ui.btn >> B_SEQ & 1u) && !recording()) {
            ui.kmode[k] = KM_IDLE;               /* a kit, SEQ held: a black key picks its sound without a sound (the
                                                  * keys' other way round: below, a black key alone plays it) */
            dsound_show(b);
            say_bs(S_SOUND, DL_SOUND_NAME[ui.in.dsound]);
            return;
        }
        if ((ui.btn >> B_SEQ & 1u) || recording()) {   /* a keyboard: SEQ held, recording */
            keyboard_down(k);
            return;
        }
        if (w >= 0) {
            if (ui.in.held && smv.keys) {           /* (steps moved: their original keys are still down) */
                ui.kmode[k] = KM_IDLE;
                return;
            }
            if (!ui.in.held && !(smv.on && smv.rot))
                mv_end();                        /* (nothing held: any gesture before is over; ROTATE's turn goes on) */
            ui.kmode[k] = KM_STEP;
            ui.touched = -1;
            if (ui.in.held) {                       /* another step: held with the others (an edit now is on them
                                                  * all). The one held alone, a later key let go with nothing
                                                  * edited meanwhile was its length instead (key_up): len_key */
                int alone = !(ui.in.held & (ui.in.held - 1u));
                ui.in.len_key = (uint8_t)(alone && !ui.in.len_key && w > ui.in.held_first ? w + 1 : 0);
                if (ui.in.len_key)
                    ui.in.held_used = 0;            /* (what is edited from here decides it) */
                ui.in.held |= (uint16_t)(1u << w);
                ui.in.held_multi = 1;
                return;
            }
            ui.in.held = (uint16_t)(1u << w);
            ui.in.held_first = (uint8_t)w;
            ui.in.held_pg = 0;
            ui.in.held_used = 0;
            ui.in.held_multi = 0;
            ui.in.len_key = 0;
            return;
        }
        if (b >= 0 && ui.in.held && is_drum(trk)) {   /* the sound on the held steps, or off them (as on the first:
                                                  * a black key is a plain hold's gesture, never the editor's) */
            int on = !kit_has(pst(tpat(trk), step_shown(ui.in.held_first)), b + 1), pt;
            ui.kmode[k] = KM_STEPSOUND;
            if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0)
                return;
            for (int i = 0; i < 16; i++)
                if (ui.in.held >> i & 1u) {
                    step_t *st = pstw(&pats.pat[trk][pt], step_shown(i));
                    if (kit_has(st, b + 1) != on) {
                        kit_toggle(st, b + 1);
                        if (!on)
                            hit_sound_off(trk, pt, step_shown(i), b);
                    }
                }
            ui.in.held_used = 1;
            say_sb(DL_SOUND_NAME[b], ui.in.held & (ui.in.held - 1u) ? (on ? S_ADDED_TO_STEPS : S_REMOVED_FROM_STEPS)
                                                              : on ? S_ADDED_TO_STEP : S_REMOVED_FROM_STEP);
            mark_dirty();
            return;
        }
        if (b >= 0 && is_drum(trk) && !ui.in.held) {   /* a drum track: pick and hear the sound, playing too (a
                                                  * tester couldn't preview while it played, 2026-12-04; SEQ held: a
                                                  * pick alone, above) */
            ui.kmode[k] = KM_SOUND;
            dsound_show(b);
            ui.knote[k] = (uint8_t)(b + 1);
            engine_key(trk, b + 1, 1, 127);
            return;
        }
        ui.kmode[k] = KM_IDLE;                   /* (the other tracks' black keys: nothing, ALGORITHM picks a track) */
        return;
    }
    if (p == P_MIX) {
        if (mix_key(k, b, w))
            return;
        keyboard_down(k);                        /* (the white keys play: the keys play wherever a page gives them no
                                                  * job of their own) */
        return;
    }
    if (p == P_WEAVE) {                          /* ARP's Weave: black keys the track woven in (again: none), white its pattern */
        ui.kmode[k] = KM_IDLE;
        if (b >= 0 && b < NSEQT)
            weave_set(trk, wv_from(trk) == b + 1 ? 0 : b + 1, -1, -1);
        else if (w >= 0 && w < NPATT)
            weave_set(trk, wv_from(trk) ? -1 : trk + 1, w, -1);
        else
            return;
        if (wv_from(trk)) {
            char t[24];
            trk_pat(t, wv_from(trk) - 1, wv_pat(trk));
            say_bs(S_WOVEN_IN, t);
        } else
            say_bs(S_WEAVE_OFF, TRACK_NAME[trk]);
        return;
    }
    if (p == P_THROWS && trk != AUX_PUNCH) {     /* the throws' page: the keys fire them (punch_key; the THROW track's
                                                  * keys, below, write steps too) */
        ui.kmode[k] = KM_PUNCH;
        punch_key(k, 1);
        return;
    }
    if (p >= P_MASTER) {                         /* (the master pages, Setup: the keys play) */
        keyboard_down(k);
        return;
    }
    if (trk == AUX_BRAIN && p == P_PLAY) {       /* the brain's routing page: black keys toggle the followers */
        if (b >= 0 && b < NTRK) {
            ui.kmode[k] = KM_ROUTE;
            set_tp(b, TP_BRAIN, proj.trk[b].par[TP_BRAIN] ? 0 : 1);
            say_sb(TRACK_NAME[b], proj.trk[b].par[TP_BRAIN] ? S_FOLLOWS_CONDUCTOR : S_NOT_FOLLOWING);
        }
        return;
    }
    if (trk == AUX_BRAIN && p == P_SUB) {        /* the Follow page: a black key picks the chords' track (again: off) */
        if (b >= 0 && b < NTRK) {
            int src = proj.trk[AUX_BRAIN].par[TP_E1] % 9u == (unsigned)b + 1u ? 0 : b + 1;
            ui.kmode[k] = KM_ROUTE;
            set_tp(AUX_BRAIN, TP_E1, src);
            if (src)
                say_bs(S_FOLLOW, TRACK_NAME[b]);
            else
                say_bb(S_FOLLOW, S_OFF);
        }
        return;
    }
    if (w >= 0 && kit_none_page() && ((ui.btn >> B_SEQ & 1u) || recording())) {   /* (ours, R12) "-": what would
                                                  * write a step, refused as on Steps (no sound); a plain key plays */
        ui.kmode[k] = KM_IDLE;
        say_nopat();
        return;
    }
    if (w >= 0 && kit_step_keys()) {             /* a kit's sound pages: the key shown on the bar's steps. A tap toggles
                                                  * it (at the release, as on Steps); held, the knobs lock this page's
                                                  * knobs on the step (lock_knob: the key put on it if it has not) */
        ui.kmode[k] = KM_STEP;
        ui.touched = -1;
        if (!ui.in.held) {                       /* (the hold's first key: the page the knobs lock, kept till its last
                                                  * key lets go; a temporary page only - no editor is activated) */
            ui.in.held_first = (uint8_t)w;
            ui.in.held_used = 0;
            ui.in.held_multi = 0;
            ui.in.edpg = (uint8_t)(ui.page + 1);
        } else
            ui.in.held_multi = 1;
        ui.in.len_key = 0;
        ui.in.held |= (uint16_t)(1u << w);
        return;
    }
    keyboard_down(k);
}
/* ---- the keys on time (LOOM e8292bc): the 1 kHz tick (app_tick, the timer interrupt, nested in the render) reads the
 * keys and plays a key's note the moment it goes down, so a heavy frame or a late render never delays the keys' sound
 * or where live recording puts them (seq_key, in the render, takes the note as it drains it). The main loop says each
 * pass what each key would play (tk_predict: key_plays); it reads the keys as the tick saw them (tk_keys), so it
 * finds each press already played (tk_take) and does the rest (the chord, the display, the reader, step record). A
 * press it routes elsewhere after all has its note taken back (tk_settle; the host fails a scenario that does: tk_miss).
 * Step record while stopped, the brain, WEAVE and the throws stay the main loop's */
#define TK_PACK(t, n) ((uint16_t)(((unsigned)(t) << 8 | (unsigned)(n)) + 1u))
static volatile uint8_t tk_trk;             /* (main loop -> tick) the track the keys play now */
static volatile uint8_t tk_note[NKEYS];     /* (main loop -> tick) what each key's press plays on it, + 1; 0 none (so
                                             * the zeroed .bss is "none" until the first tk_predict: the splash) */
static volatile uint16_t tk_on[NKEYS];      /* (tick -> main loop) what the tick played at the key's last press; 0 none */
static volatile uint32_t tk_keys;           /* (tick -> main loop) the keys down, as the tick last read them */
static uint32_t tk_mine;                    /* (main loop) the keys held whose note the tick plays (KM_PLAY's) */
#ifdef PLAT_HOST
static uint32_t tk_miss, tk_fast;           /* presses the tick played wrongly / played at once (host.c) */
static uint8_t tk_frozen;                   /* (host.c tkfreeze: tk_predict does nothing, so a prediction goes stale) */
#endif
static int key_plays(int k, int *tr, int *nt);
void app_tick(void)
{
    uint32_t now = plat_keys(), ch = now ^ tk_keys;
    for (int k = 0; ch; k++, ch >>= 1) {
        uint16_t r;
        if (!(ch & 1u))
            continue;
        if (now >> k & 1u) {                     /* down: its note now, if it plays one */
            uint8_t t = tk_trk, n = tk_note[k];
            r = n ? TK_PACK(t, n - 1u) : 0;
            tk_on[k] = r;
            if (r)
                engine_key(t, n - 1u, 1, 127);
        } else if ((r = tk_on[k]) != 0)          /* up: what it played, off (on the track it played on) */
            engine_key((r - 1u) >> 8, (r - 1u) & 0xFFu, 0, 0);
    }
    tk_keys = now;                               /* (last: the main loop never sees a press the tick has not) */
}
/* keyboard_down's own note: the tick's, if it played exactly this one (the main loop then sends nothing). The read and
 * the bit under the lock: a re-press by the tick in between would otherwise be taken for this press */
static int tk_take(int k, int trk, int note)
{
    uint32_t f;
    int mine;
    if ((unsigned)trk > 255u || (unsigned)note > 254u)   /* (past TK_PACK's range, tk_predict's: nothing matches) */
        return 0;
    f = plat_lock();
    mine = tk_on[k] == TK_PACK(trk, note);
    if (mine)
        tk_mine |= 1u << k;
    plat_unlock(f);
#ifdef PLAT_HOST
    tk_fast += (uint32_t)mine;
#endif
    return mine;
}
/* after key_down: a note the tick played that the press did not turn out to play, taken back (under the lock: the
 * key's release may come in between). If the key is already up, the tick has sent its off: only forget it (a second
 * off could end another voice of the note, and a take would record it) */
static void tk_settle(int k)
{
    uint32_t f = plat_lock();
    uint16_t r = tk_on[k];
    if (r && !(tk_mine >> k & 1u)) {
        tk_on[k] = 0;                            /* (its release then sends nothing) */
        if (tk_keys >> k & 1u) {
            engine_key((r - 1u) >> 8, (r - 1u) & 0xFFu, 0, 0);
#ifdef PLAT_HOST
            tk_miss++;
#endif
        }
    }
    plat_unlock(f);
}
/* app_panic (a restore, a resource write, an update: the platform's own screens run, the main loop reads no keys): no
 * key plays until the next tk_predict, which only ui_frame / ui_input_only make, after app_ui_init */
void ui_keys_quiet(void)
{
    uint32_t f = plat_lock();
    for (int k = 0; k < NKEYS; k++)
        tk_note[k] = 0;
    plat_unlock(f);
}
/* every key's prediction, for the tick (the main loop, after its input): one track, a note a key, written together */
static void tk_predict(void)
{
    uint8_t n[NKEYS], t = 0;
#ifdef PLAT_HOST
    if (tk_frozen)
        return;
#endif
    for (int k = 0; k < NKEYS; k++) {
        int tr, nt;
        n[k] = 0;
        if (key_plays(k, &tr, &nt) && nt >= 0 && nt < 255) {
            n[k] = (uint8_t)(nt + 1);
            t = (uint8_t)tr;
        }
    }
    uint32_t f = plat_lock();
    tk_trk = t;
    for (int k = 0; k < NKEYS; k++)
        tk_note[k] = n[k];
    plat_unlock(f);
}
/* what key_down(k) would play now: 1, the track and the note, when the press reaches keyboard_down's own note
 * (KM_PLAY). key_down's order and conditions, then keyboard_down's, nothing else (no side effects): the tick plays it at
 * once (app_tick). Keep in step with both: every host scenario fails on a press predicted wrongly (tk_miss) */
static int key_plays(int k, int *tr, int *nt)
{
    int trk = sel_trk(), w = ordinal(WHITE_K, 16, k), b = ordinal(BLACK_K, 11, k), p = ui.page;
    if (ui.ask || (ui.btn & (1u << B_SAVE | 1u << B_GLO)))   /* (GLO held: Mix's mutes, silent) */
        return 0;
    if (sel_key(k))                              /* the steps' own list or a latched lock / trick editor: it changes
                                                  * the selection, and plays nothing */
        return 0;
    if (band_idle_key(w))
        return 0;
    if (!lst.open) {
        if (home_held())
            return 0;
        if (p == P_GLFO && ((w >= 0 && w < NDRUM + 1) || (b >= 0 && b < NTRK)))
            return 0;
        if (p == P_ARRANGE || p == P_SONG || p == P_MOD || p == P_WEAVE || p == P_THROWS)
            return 0;
        if (steps_page(p) && trk == AUX_WEAVE)
            return 0;
        if (steps_page(p) && is_seqt(trk) && free_keys()) {
            /* (free play: keyboard_down's) */
        } else if (steps_page(p)) {
            if (!is_seqt(trk) || (p == P_STEPS && ui.in.ed == ED_CHORD && !is_drum(trk)) ||
                !((ui.btn >> B_SEQ & 1u) || recording()) || pat_none(trk))   /* ("-": key_down's NO PATTERN) */
                return 0;
            if (b >= 0 && is_drum(trk) && (ui.btn >> B_SEQ & 1u) && !ui.in.held && !recording())
                return 0;                        /* (a kit, SEQ held: a black key picks its sound, silent: key_down) */
        } else if (p == P_MIX) {
            if (b >= 0 || mix_kit_hold() >= 0)   /* (a kit's black key held: the white keys mute its keys) */
                return 0;
        } else if (p < P_MASTER) {
            if (trk == AUX_BRAIN && (p == P_PLAY || p == P_SUB))
                return 0;
            if (w >= 0 && kit_step_keys())
                return 0;
            if (w >= 0 && kit_none_page() && ((ui.btn >> B_SEQ & 1u) || recording()))
                return 0;                        /* ("-": key_down's NO PATTERN) */
        }
    }
    /* keyboard_down */
    if (trk == AUX_BRAIN || trk == AUX_WEAVE || trk == AUX_PUNCH)
        return 0;
    if (ui.rec_armed && !playing())              /* (step record: the main loop's) */
        return 0;
    if (is_aux(trk))
        trk = inst_trk();
    if (b >= 0 && is_drum(trk) && (ui.btn >> B_SEQ & 1u) && !rec_live() && !steps_page(ui.page))
        return 0;                                /* (a kit's page, SEQ held: a black key picks, silent: keyboard_down) */
    *tr = trk;
    *nt = is_drum(trk) ? key_sound(k) : key_note(k);
    return 1;
}
#define STEP_TAP_MS 700u                         /* a step's key let go sooner: a tap (toggles the step) */
static __attribute__((noinline)) void key_up(int k)
{
    int trk = sel_trk(), m = ui.kmode[k];
    ui.kmode[k] = KM_NONE;
    switch (m) {
    case KM_MUTE: {                               /* a kit track's black key on Arrange: its mute, if no sound was */
        int b = ui.knote[k] & 0x7F;
        if (!(ui.knote[k] & 0x80) && b < NSEQT && is_drum(b)) {
            set_mute(b, !(seq.mute >> b & 1u));
            say_bs(seq.mute >> b & 1u ? S_MUTED : S_UNMUTED, TRACK_NAME[b]);
        }
        break;
    }
    case KM_PLAY:
        if (tk_mine >> k & 1u)                   /* (the tick sent its off at the release: app_tick) */
            tk_mine &= ~(1u << k);
        else
            engine_key(is_aux(trk) ? inst_trk() : trk, ui.knote[k], 0, 0);
        chord_del(ui.knote[k]);
        if (ui.rec_armed && !playing())
            step_rec_key_up();
        break;
    case KM_STEPCHORD:
        engine_key(trk, ui.knote[k], 0, 0);
        if (!ui.in.chord_pool)
            step_chord_key_up();
        break;
    case KM_STEPNOTE:                            /* (a chord this key counted is over: its note lets go alone) */
        engine_key(trk, ui.knote[k], 0, 0);
        break;
    case KM_STEPSEL: {                           /* a step key of the steps' own list or a latched editor: its bit down,
                                                  * nothing written */
        int w = ordinal(WHITE_K, 16, k);
        if (w < 0)
            break;
        if (mv_key_release(w))
            break;
        if (smv.on && !smv.rot && !smv.keys) {   /* (PASTE STEP's preview ended by the release: no tap writes) */
            step_let_go(w);
            if (!ui.in.held)
                mv_end();
            break;
        }
        step_let_go(w);
        break;
    }
    case KM_STEP: {
        int w = ordinal(WHITE_K, 16, k);
        if (w < 0)
            break;
        if (mv_key_release(w))              /* (a moved step's original key: nothing toggles) */
            break;
        if (smv.on && !smv.rot && !smv.keys) {   /* (PASTE STEP's preview: the release ends it, toggles nothing) */
            ui.in.step_arm &= (uint16_t)~(1u << w);
            ui.in.held &= (uint16_t)~(1u << w);
            if (!ui.in.held) {
                lst.open = 0;
                ui.in.held_pg = 0;
                step_last_go();
                mv_end();
            } else
                for (int i = 0; i < 16; i++)
                    if (ui.in.held >> i & 1u) {
                        ui.in.held_first = (uint8_t)i;
                        break;
                    }
            ui.touched = -1;
            break;
        }
        if ((lst.open && lst.step) || ui.in.ed) {   /* the steps' own list or a latched lock / trick editor: the release
                                                  * writes nothing; the list and the editor stay */
            step_let_go(w);
            break;
        }
        if (ui.page == P_MOD) {                  /* the MOD page's step let go: a tap a value, or none */
            if (!ui.in.held_used && !ui.in.held_multi && plat_ms() - ui.key_t[k] < STEP_TAP_MS)
                mod_step_tap(w);
            ui.in.held &= (uint16_t)~(1u << w);
            for (int i = 0; ui.in.held && i < 16; i++)
                if (ui.in.held >> i & 1u) {
                    ui.in.held_first = (uint8_t)i;
                    break;
                }
            ui.touched = -1;
            break;
        }
        if (sel_trk() == AUX_WEAVE) {            /* WEAVE's step let go: a tap adds or clears */
            wvpat_t *wp = &pats.weave[pats.scene[cur_scene()].weave % NPATT];
            int s = ui.in.bar % NBAR * 16 + w;
            if (s == ui.wv_step && !ui.in.held_used && plat_ms() - ui.key_t[k] < STEP_TAP_MS) {
                wv_step_t *st = &wp->st[s];
                uint32_t m;
                undo_arr();
                m = wv_mask(st) ? 0u : (ui.wv_last ? ui.wv_last : 1u);
                st->m1 = (uint8_t)(m >> 8);
                st->m0 = (uint8_t)m;
                st->len = m ? 4 : 0;
                mark_dirty();
            }
            if (s == ui.wv_step)
                ui.wv_step = 0xFF;
            break;
        }
        if (ui.in.len_key && (ui.in.held >> (ui.in.len_key - 1) & 1u) && (w == ui.in.len_key - 1 || w == ui.in.held_first)) {
            if (!ui.in.held_used)                   /* a later step let go (or the first) with nothing edited: the
                                                  * first's length to it; else both were edited, as a pair */
                step_length_to(ui.in.len_key - 1);
            ui.in.held_used = 1;
            ui.in.len_key = 0;
        }
        if (!ui.in.held_used && !ui.in.held_multi && plat_ms() - ui.key_t[k] < STEP_TAP_MS && !tap_copy_at(w))
            step_toggle(w);                      /* a tap: pasted, refused, or the step's own (a hold was copied while
                                                  * it was still down, holds(): its release only lets go) */
        ui.in.step_arm &= (uint16_t)~(1u << w);
        ui.in.held &= (uint16_t)~(1u << w);
        if (!ui.in.held) {                          /* the last key of a plain hold */
            lst.open = 0;                           /* (a page's own list, opened over this hold: let go, and it goes) */
            ui.in.held_pg = 0;
            step_last_go();
        } else
            for (int i = 0; i < 16; i++)
                if (ui.in.held >> i & 1u) {
                    ui.in.held_first = (uint8_t)i;
                    break;
                }
        ui.touched = -1;
        break;
    }
    case KM_WEAVE:
        weave_key(k, 0);
        break;
    case KM_PUNCH:
        punch_key(k, 0);
        if (ui.rec_armed && !playing() && trk == AUX_PUNCH && !home_held() && k != PXB_KEY)
            step_rec_key_up();
        break;
    case KM_BRAIN:
        engine_brain_key(ui.knote[k], 0);
        chord_del(ui.knote[k]);
        if (ui.rec_armed && !playing())
            step_rec_key_up();
        break;
    case KM_SOUND:
        engine_key(trk, ui.knote[k], 0, 0);
        break;
    case KM_SOLO: {                               /* Mix: a track's black key (the mixer's: audio): a press mutes it,
                                                  * or ends a solo (HOME + black key solos: mix_key) */
        int b = ui.knote[k];
        if (b >= NTRK)                            /* (FX I and II, or a kit's keys were muted while it was held) */
            break;
        if (ui.solo) {
            solo_end();
            say_bs(S_SOLO_OFF, 0);
        } else {                                  /* (muted, or on again from muted or wet only) */
            mix_put(b, proj.mixm[b] == MIX_ON ? MIX_MUTE : MIX_ON);
            mix_say(b);
        }
        break;
    }
    default:
        break;
    }
}

/* --------------------------------------------------------- buttons --- */
static void list_open(void);
static void bt_midi_set(int on);
static void list_sel(void);
static void list_back(void);
static int save_project(int slot);
static void save_user_preset(int slot);
static void app_usb_port(void);                  /* USB PORT changed (app.c): applied at once */
/* SETTINGS' AUTOSAVE on (1) or off (0): its row, and the settings frame (settings_sx.c). Saved at once when stopped
 * (off: nothing would save it); 0, or the save's failure (its own message said) */
static int autosave_set(int on)
{
    proj_flag(AUTOSAVE_OFF, !on);
    mark_setting();
    return !playing() && proj_slot < NPROJ ? save_project(proj_slot) : 0;
}
/* USB PORT changed: saved at once, stopped (the port changes now, and the FM-1 is often turned off or its cable
 * swapped next: before the autosave, which waits for the list to close). AUTOSAVE off, or playing: with the user's own
 * SAVE, or the autosave after the stop; a failed save is said (save_project) */
static void port_saved(void)
{
    mark_setting();
    if (!playing() && !(proj.rsv[2] & AUTOSAVE_OFF) && proj_slot < NPROJ)
        save_project(proj_slot);
}
static void page_button(int b)
{
    const int on_glo = page_group(ui.page) == G_GLO;
    const int kit_edit = ui.in.ed && !steps_page(ui.page) && kit_btn_page();
    const int fx_edit = b == B_EDIT && on_glo && is_fx(sel_trk());   /* (EDIT from Mix: the FX track's page 2) */
    if (mod_sel() && (b == B_SEQ || b == B_EDIT)) {   /* the MOD track: its one page (no sound to edit); leaving it
                                                       * with ALGORITHM, the button's page (#54) */
        ui.mod_from = b == B_EDIT ? P_ENGINE : P_STEPS;
        ui.page = P_MOD;
        ui.touched = -1;
        ui.in.held = 0;
        return;
    }
    if (b == B_SEQ && ui.page == P_STEPS && !ui.in.held && !ui.in.sel && !ui.in.ed && !ui.in.tap_copy && is_seqt(sel_trk()) &&
        !is_aux(sel_trk())) {   /* (a copy a tap armed: SEQ's own press changes nothing) */
        ui.freeplay = (uint8_t)!ui.freeplay;     /* free play: the keys play, the steps stay shown (SEQ blinks) */
        say_bb(S_FREE_PLAY, ui.freeplay ? S_ON : S_OFF);
        return;
    }
    if (mod_sel() && (b == B_ENV || b == B_FX || b == B_LFO || b == B_ARP))
        track_select(ui.last_inst);              /* (as the conductor's: the track played last) */
    if (b != B_GLO && !fx_edit && is_fx(sel_trk()) && !mod_sel())   /* (FX I and FX II are Mix's strips: elsewhere the
                                                  * instrument again) */
        track_select(ui.last_inst);
    if (is_aux(sel_trk()) && (b == B_ENV || b == B_LFO || (b == B_ARP && sel_trk() == AUX_WEAVE)))
        track_select(ui.last_inst);              /* (the conductor, the throws, WEAVE have no such page: the track
                                                  * played last, as Mix's FX strips do; each track's weave is its ARP's) */
    if (b == B_ENV && is_midi(sel_trk()))
        say_no_bb(S_NO_ENVELOPE, S_ON_A_MIDI_TRACK);
    for (uint32_t i = 0; i < NPAGE_BTN; i++)
        if (PAGE_BTN[i].btn == b) {
            const int on = page_group(ui.page) == (int)i, last = ui.pg_last[i & 7u];
            ui.alg_from = 0;                         /* (Throws, if it comes, by hand: ALGORITHM stays on it) */
            if (sel_trk() == AUX_PUNCH)
                ui.thr_edit = b == B_EDIT;
            if (!on && !fx_edit && last && page_group(last) == (int)i && grp_index(last) >= 0 &&
                !(kit_edit && last == P_THROWS)) {
                ui.page = (uint8_t)last;             /* the button's page last turned to, if the track has it; on one of
                                                      * its pages, its first (ours: a kit's latched steps never land on
                                                      * Throws, which has nothing to lock). So HOME twice is Arrange */
                if (last == P_BAND)
                    band_pick();
            } else {
                ui.page = (uint8_t)grp_page((int)i, fx_edit ? 1 : 0);
                if (on)
                    ui.pg_last[i & 7u] = ui.page;
            }
            ui.touched = -1;
            if (kit_edit && kit_btn_page()) {   /* own button again: first page. Another group keeps the steps too */
                ui.in.sel_page = ui.page;
                ed_open(ED_LOCK, ui.page + 1);
                return;
            }
            ed_end();                            /* (the page's steps, their list and their editor: leaving the page)
                                                  * - every page button ends them, as it always did */
            return;
        }
}
static void page_turn(int d)
{
    if (ui.in.ed == ED_TRICK)                    /* (its tricks: one page; a turn would leave the selection's page
                                                  * and end the editor) */
        return;
    if (step_held()) {                           /* a step held: its other page of knobs */
        ui.in.held_pg ^= 1;
        ui.in.held_used = 1;
        ui.touched = -1;
        return;
    }
    int g = page_group(ui.page), n = group_n(g), i = grp_index(ui.page);
    ui.alg_from = 0;
    ui.page = (uint8_t)grp_page(g, ((i < 0 ? 0 : i + d) % n + n) % n);
    if (ui.page == P_BAND)
        band_pick();
    if (g < 8)
        ui.pg_last[g] = ui.page;
    ui.touched = -1;
}
static void button_down(int b)
{
    if (b == B_PLAY)
        play_press();
}
static void say_octave(int o)                    /* "OCTAVE +1" */
{
    char t[3] = {o < 0 ? '-' : '+', (char)('0' + (o < 0 ? -o : o)), 0};
    say_bs(S_OCTAVE, t);
}
static void keys_octave(int d)                   /* the keyboard's octave */
{
    ui.oct = (int8_t)clampi(ui.oct + d, -4, 4);
    say_octave(ui.oct);
}
static void track_octave(int t, int d)           /* track t's octave (TP_OCT: its pattern moves with its keys); a kit and
                                                  * a MIDI track have none (only a synth voice reads it) */
{
    if (is_drum(t) || is_midi(t)) {
        say_no_bb(S_NO_OCTAVES, is_drum(t) ? S_ON_A_KIT : S_ON_A_MIDI_TRACK);
        return;
    }
    set_tp(t, TP_OCT, proj.trk[t].par[TP_OCT] + d);   /* (its range is set_tp's) */
    say_octave(proj.trk[t].par[TP_OCT] - 2);
}
static __attribute__((noinline)) void button_up(int b)
{
    if (lst.open && b == PAGE_BTN[page_group(ui.page)].btn && b != B_HOME) {
        ui.ask = 0;
        pend_list = 0;                           /* (a question taken away with the list navigates nothing) */
        list_end();
        return;
    }
    if (b != B_HOME && b != B_SEL && b != B_SAVE && b != B_REC && b != B_PLAY && b != B_OCTDN && b != B_OCTUP) {
        ui.ask = 0;
        pend_list = 0;
        list_end();
        page_button(b);
        return;
    }
    switch (b) {
    case B_REC:
        rec_tap();
        break;
    case B_SEL:
        if (ui.ask)
            ask_end(1);
        else if (lst.open)
            list_sel();
        else if (ui.page == P_MOD && ui.in.held)   /* the MOD page, steps held: their values gone */
            mod_clear_held();
        else
            list_open();
        break;
    case B_HOME:
        if (ui.ask)
            ask_end(0);                          /* a question: no, and one layer down */
        else if (lst.open)
            list_back();                         /* the list: closed (or one submenu up) */
        else if (ui.in.ed)
            ed_end();                            /* the latched editor: closed, and this tap opens no page */
        else
            page_button(B_HOME);
        break;
    case B_SAVE:
        if (lst.open && lst.bt && !ui.ask && lst.n && lst.row[lst.sel].id == A_BT_DEV) {   /* (a device: connect) */
            list_sel();
            break;
        }
        if (proj_slot >= NPROJ)                  /* no slot yet: the one SAVE TO shows (asked if it holds another) */
            act_save_slot(ui.pick_save % NPROJ);
        else if (save_project(proj_slot) == 0)
            say_bs(S_SAVED, 0);
        break;
    case B_OCTDN: case B_OCTUP: {
        int d = b == B_OCTUP ? 1 : -1;
        char t[12];
        if (ui.in.ed == ED_CHORD && ui.page == P_STEPS) {   /* chord mode: the keyboard's octave, not the step's nudge or bar */
            keys_octave(d);
            break;
        }
        if (ui.in.held && steps_page(ui.page) && is_seqt(sel_trk())) {   /* a step held: to the step before or after */
            step_move(d);
            break;
        }
        if (ui.rec_armed && !playing() && is_seqt(sel_trk())) {   /* OCT+ a step on, OCT- back a step, the steps kept;
                                                                    * REC held: OCT+ clears the step and goes on (a
                                                                    * rest), OCT- goes back and clears that one */
            int clr = ui.btn >> B_REC & 1u;
            if (pat_none(sel_trk())) {              /* (ours) "-" set while armed: no pattern's cursor to move or
                                                  * clear (said here, not after step_rec_clear's refusal: "CLEARED") */
                ui.btn_used |= (uint32_t)clr << B_REC;
                say_nopat();
                break;
            }
            if (clr) {
                ui.btn_used |= 1u << B_REC;         /* (REC's release: not a tap, step record stays on) */
                if (d < 0)
                    step_rec_move(-1);
                num_s((uint32_t)ui.cursor + 1u, bpe_cat(t, S_STEP_7));
                step_rec_clear();
                if (d > 0)
                    step_rec_move(1);
                say_bs(S_CLEARED, t);
                break;
            }
            if (d > 0 && step_rec_tie(sel_trk()))
                break;
            step_rec_move(d);
            num_s((uint32_t)ui.cursor + 1u, t);
            say_bs(d > 0 ? S_SKIP : S_BACK_2, t);
            break;
        }
        if (steps_page(ui.page) && (ui.btn >> B_SEQ & 1u)) {
            pattern_octave(sel_trk(), d);           /* SEQ held: the pattern's notes an octave down or up ("-":
                                                  * pat_edit's NO PATTERN) */
            break;
        }
        if (ui.page == P_ARRANGE || ui.page == P_SONG) {   /* the white keys' scenes: 1-16, 17-32 */
            ui.scene_pg = (uint8_t)(d > 0);
            say_bb(S_SCENES, ui.scene_pg ? S_17_TO_32 : S_1_TO_16);
            break;
        }
        if ((steps_page(ui.page) && !(ui.btn >> B_SEQ & 1u) && !ui.freeplay) || (ui.page == P_WEAVE && wv_from(sel_trk())) ||
            ui.page == P_MOD) {
            if (smv.on && !smv.rot)
                mv_end();                        /* (another bar: a paste preview ends, its stage commits) */
            ui.in.held_pg = 0;
            ui.in.bar_cut = 0xFF;                /* (a bar pressed for is the one chosen: track_select) */
            ui.in.bar = (uint8_t)clampi(ui.in.bar + d, 0, ui.page == P_MOD ? (md_len(&pats.mod[mod_pat_now()]) - 1) / 16
                                                                           : ui.page == P_WEAVE ? NBAR - 1 : bar_last());   /* (SEQ held: the keyboard's
                                                  * octave, below; Weave: the bar its rows show; the MOD page: its
                                                  * pattern's) */
            num_s((uint32_t)ui.in.bar + 1u, t);
            say_bs(S_BAR, t);
            break;
        }
        if (ui.page == P_BAND && !(ui.btn >> B_SEQ & 1u)) {   /* Band: the track's octave (SEQ held: the keyboard's) */
            track_octave(sel_trk(), d);
            break;
        }
        keys_octave(d);
        break;
    }
    default:
        break;
    }
}
#define CARD_MS 900u
#define KEY_LONG_MS 900u
static void holds(void)
{
    uint32_t now = plat_ms();
    for (int b = 0; b < NB; b++)
        if (ui.btn == 1u << b && !ui.keys && b != B_HOME && !(ui.btn_used >> b & 1u) &&
            now - ui.btn_t[b] >= CARD_MS) {
            ui.card = (uint8_t)(b + 1);
            ui.btn_used |= 1u << b;
        }
    if (home_held() && now - ui.btn_t[B_HOME] >= CARD_MS)
        ui.btn_used |= 1u << B_HOME;
    for (int k = 0; k < NKEYS; k++)              /* Steps: a step held still past a tap is copied while it is still
                                                  * down, once - the release only lets go (and a tap is a tap; the
                                                  * steps' own list's keys write nothing) */
        if ((ui.keys >> k & 1u) && ui.kmode[k] == KM_STEP && now - ui.key_t[k] >= STEP_TAP_MS && !lst.step &&
            !ui.in.ed && !ui.in.held_used && !ui.in.held_multi) {
            int w = ordinal(WHITE_K, 16, k), trk = sel_trk();
            if (w >= 0 && !(ui.in.step_arm >> w & 1u)) {
                ui.in.step_arm |= (uint16_t)(1u << w);   /* (this hold has been judged: never twice) */
                if (ui.page == P_STEPS && trk >= 0 &&
                    (trk < NTRK || trk == AUX_PUNCH || trk == AUX_BRAIN) &&   /* (the conductor's steps are notes) */
                    (ui.in.held >> w & 1u) &&       /* (still held: a track change drops the holds, and the step it would
                                                  * read is not the one held) */
                    !step_empty(pst(tpat(trk), step_shown(w))))
                    step_copy_arm(w);            /* copied (a kit's step too: its sounds, as a synth's its notes, a
                                                  * throw's the effect it holds) */
            }
        }
    for (int k = 0; k < NKEYS; k++)
        if ((ui.keys >> k & 1u) && ui.kmode[k] == KM_SCENE && now - ui.key_t[k] >= KEY_LONG_MS) {
            char q[32];
            ui.kmode[k] = KM_NONE;
            if (scene_hold(ui.knote[k]))
                continue;
            ui.ask_arg = ui.knote[k];
            num_s((uint32_t)ui.ask_arg + 1u, bpe_cat(q, S_CLEAR_SCENE));
            bpe_cat(q + s_len(q), S_LIT_8);
            {
                uint32_t i;
                for (i = 0; i < sizeof ui.ask_q - 1u && q[i]; i++)
                    ui.ask_q[i] = q[i];
                ui.ask_q[i] = 0;
            }
            ui.ask = 1;
            ui.ask_yes = act_clear_scene;
            ui.ask_no = 0;
            pend_list = 0;                       /* (a key's own question: answering it leaves no list anywhere) */
            ui.msg_until = now;
        }
}

/* -------------------------------------------------------------- knobs --- */
static int cued_pat(int trk);
static void pattern_pick(int trk, int p);
static void pattern_step(int trk, int d);
static void arrange_knobs(knob_t *k)
{
    int trk = sel_trk();
    char t[16];
    tempo_text(t);
    kv(&k[0], "TEMPO", t, (int)proj.tempo_x10 / 10 - 40, 180);
    kname(&k[1], "GROOVE", GR_NAME, proj.groove, NGROOVE);
    k[0].glb = k[1].glb = 1;
    if (mod_sel()) {                             /* the MOD track: its pattern in this scene ("-" none) */
        static char mpn[6];
        const int m = pats.scene_mod[cur_scene()];
        mpn[0] = 0;
        num_s((uint32_t)m, bpe_cat(mpn, S_P_2));
        kv(&k[3], "MOD PAT", m ? mpn : "-", m, NPATT);
        k[3].lst = 1;
    } else if (is_seqt(trk)) {
        static char pn[12];                      /* the track's pattern in this scene ("T2 PAT"; cued: "1>2"; a
                                                  * name of four or more characters is too wide for a knob with
                                                  * " PAT" after it: "PATTERN", as THROW's was) */
        kn(&k[2], "AMOUNT", tpat(trk)->groove, 198);
        k[2].num = tpat(trk)->groove + 99;
        k[2].ctr = 1;
        pn[0] = 0;
        if (s_len(TRACK_NAME[trk]) >= 4)
            bpe_cat(pn, S_PATTERN);
        else
            bpe_cat(s_cat(pn, TRACK_NAME[trk]), S_PAT);
        k_pat(&k[3], trk, pn, pn);
    }
}
static void arrange_knob(int k, int32_t e)
{
    int trk = sel_trk();
    if (mod_sel() && k >= 2) {                   /* the MOD track: KNOB 4 its pattern in this scene (none: "-") */
        int m = clampi(pats.scene_mod[cur_scene()] + (e > 0 ? 1 : -1), 0, NPATT);
        if (k == 3 && m != pats.scene_mod[cur_scene()]) {
            undo_mod(mod_pat_now(), 0, UNDO_RUN_MS);
            pats.scene_mod[cur_scene()] = (uint8_t)m;
            if (m)
                ui.mod_pat = (uint8_t)(m - 1);
            mark_dirty();
        }
        return;
    }
    if (k == 0) {
        if (seq.ext) {                           /* (a MIDI clock in leads: the tempo knob sets nothing, as Tempo's did) */
            say_no_bb(S_MIDI_CLOCK_IN, S_IT_SETS_THE_TEMPO);
            return;
        }
        set_tempo_x10((int)proj.tempo_x10 + (home_held() ? (int)e : (int)e * 10));
    }
    else if (k == 1)
        set_groove_type(proj.groove + (int)e);
    else if (k == 2) {
        const int pt = pat_edit(trk, UNDO_RUN_MS);
        if (pt < 0)
            return;
        pats.pat[trk][pt].groove = (int8_t)clampi(pats.pat[trk][pt].groove + e, -99, 99);
        mark_dirty();
    } else if (is_seqt(trk))                     /* the selected track's pattern in this scene (ALGORITHM picks the track) */
        pattern_step(trk, e > 0 ? 1 : -1);
}
static void band_knobs(knob_t *k)
{
    const int trk = band_trk();
    const char *role = "-", *eng = "-";
    uint32_t rn = 0, en = 0;
    if (!is_drum(trk) && !is_midi(trk)) {
        role = ui.band_role ? RL_NAME[ui.band_role - 1] : "all", rn = ui.band_role | (uint32_t)NRL << 16;
        eng = band_eng_word(ui.band_eng), en = ui.band_eng | (uint32_t)(NBAND_EG - 1) << 16;
    }
    kv_bar(&k[0], "ROLE", role, rn);
    kv_bar(&k[1], "ENGINE", eng, en);
    k[0].lst = k[1].lst = 1;
}
/* ROLE and ENGINE narrow the list, never the sound: all, then each with a preset beside the other knob's, those without
 * stepped over. ENGINE goes back to all only when nothing is left of it (the presets there are, changed since) */
static void band_knob(int k, int32_t e)
{
    const int trk = band_trk(), d = e > 0 ? 1 : -1, top = k ? NBAND_EG - 1 : NRL;
    uint8_t *at = k ? &ui.band_eng : &ui.band_role;
    int moved = 0;
    if (k > 1 || is_drum(trk) || is_midi(trk))
        return;
    for (; e; e -= d) {
        int v = *at + d;
        while (v > 0 && v <= top && !band_any(k ? ui.band_role - 1 : v - 1, k ? v : ui.band_eng))
            v += d;
        if (v < 0 || v > top)
            break;
        *at = (uint8_t)v;
        moved = 1;
    }
    if (ui.band_eng && !band_any(ui.band_role - 1, ui.band_eng))
        ui.band_eng = 0;
    if (moved) {
        band_list[trk].role = (uint8_t)(ui.band_role + 1);
        band_list[trk].eng = ui.band_eng;
    }
}
static void song_knobs(knob_t *k)
{
    const song_t *sg = &pats.song;
    int cur = ui.name_slot < sg->len ? ui.name_slot : sg->len;
    kn(&k[0], "SLOT", cur + 1, NSONG);
    k[0].lst = 1;
    if (cur < sg->len) {
        kn(&k[1], "SCENE", sg->slot[cur].scene + 1, NSCENE);
        k[1].lst = 1;
        kn(&k[2], "BARS", sg->slot[cur].rep, SONG_BARS);
    } else {
        kv0(&k[1], "SCENE", "-");
        kv0(&k[2], "BARS", "-");
    }
    kv(&k[3], "AT END", sg->loop ? "loop" : "stop", sg->loop != 0, 1);
    k[3].lst = 1;
}
static void song_knob(int k, int32_t e)
{
    song_t *sg = &pats.song;
    int cur = ui.name_slot <= sg->len ? ui.name_slot : sg->len;
    if (k == 0) {
        ui.name_slot = (uint8_t)clampi(cur + e, 0, sg->len);
        return;
    }
    if (k == 3) {
        undo_arr();
        sg->loop = (uint8_t)(e > 0);
        mark_dirty();
        return;
    }
    if (cur >= sg->len)
        return;
    undo_arr();
    if (k == 1)
        sg->slot[cur].scene = (uint8_t)clampi(sg->slot[cur].scene + e, 0, NSCENE - 1);
    else
        sg->slot[cur].rep = (uint8_t)clampi(sg->slot[cur].rep + e, 1, SONG_BARS);
    mark_dirty();
}
static int cued_pat(int trk)                     /* the pattern cued to come next, or the one playing */
{
    return playing() && seq.pcue[trk] < NPATT ? seq.pcue[trk] : cur_pat(trk);
}
/* the track's pattern in this scene d on (Arrange's KNOB 4, Steps' KNOB 1, PRESET on Steps out of "-"); below P1 on
 * tracks 1..8 "-": none, the track stopped from the next bar, and out of it that pattern from step 1. Adapted: a pick
 * is performance here, so "-" too takes no stage (undo_aside for upstream's undo_arr), and a take on the track goes on
 * into the pattern picked as pattern_pick's does */
static __attribute__((noinline)) void pattern_step(int trk, int d)
{
    uint8_t *sp = &pats.scene[cur_scene()].pat[trk];
    const int now = pat_none(trk) ? -1 : cued_pat(trk), to = clampi(now + d, trk < NTRK ? -1 : 0, NPATT - 1);
    if (to == now)
        return;
    if (to >= 0 && now >= 0) {
        pattern_pick(trk, to);
        return;
    }
    undo_aside();
    if (to >= 0 && rec_live() && trk == undo_rec_trk) {   /* (local fork) the take goes on into the pattern picked */
        undo_take_more(trk, to, 1);
        undo_rec_pat = (uint8_t)to;
    }
    *sp = (uint8_t)(to < 0 ? PAT_NONE : to);
    seq.pcue[trk] = 0xFF;
    if (to >= 0 && to != cur_pat(trk))
        seq_cue_pattern(&seq, trk, to);
    ui.in.bar = 0;
    {
        char pn[4] = {'P', (char)('1' + (to < 0 ? 0 : to)), 0, 0};
        say("PATTERN", to < 0 ? "none" : pn);
    }
    mark_dirty();
}
static void pattern_pick_do(int trk, int p)      /* (local fork) the pick, with no stage of its own: a caller whose
                                                  * edit it belongs to (COPY TO EMPTY) joins it to its own */
{
    pats.scene[cur_scene()].pat[trk] = (uint8_t)p;
    if (playing() && p == cur_pat(trk))
        seq.pcue[trk] = 0xFF;                    /* back to the one playing: nothing to cue */
    else
        seq_cue_pattern(&seq, trk, p);
    ui.in.bar = 0;
    mark_dirty();
}
static void pattern_pick(int trk, int p)
{
    p = clampi(p, 0, NPATT - 1);
    if (p == cued_pat(trk))
        return;
    undo_aside();
    if (rec_live() && trk == undo_rec_trk) {      /* (local fork) a take goes on into the pattern picked: its own
                                                  * stage, joined to the take's */
        undo_take_more(trk, p, 1);
        undo_rec_pat = (uint8_t)p;
    }
    pattern_pick_do(trk, p);
}
/* the pattern's notes N semitones up or down: a kit's (its sounds) and THROW's (effects) not, and nothing when a note
 * would leave MIDI's range. 1: moved. ms: the undo's run (0: a stage of its own) */
static int pattern_shift(int t, int n, uint32_t ms)
{
    int pt = cur_pat(t);
    tpat_t *tp;
    if (pat_none(t)) {                           /* (ours) "-" said first, before a kit's or the range's refusal */
        say_nopat();
        return 0;
    }
    if (!is_seqt(t) || is_drum(t) || t == AUX_PUNCH) {
        say_no_bb(n % 12 ? S_NO_TRANSPOSE : S_NO_OCTAVES, is_drum(t) ? S_ON_A_KIT : S_ON_THIS_TRACK);
        return 0;
    }
    tp = &pats.pat[t][pt];
    for (int s = 0; s < NSTEP; s++)
        for (int k = 0; k < SN; k++)
            if (pst(tp, s)->note[k] && (pst(tp, s)->note[k] + n < 1 || pst(tp, s)->note[k] + n > 127)) {
                say_no_bb(S_OUT_OF_RANGE, n > 0 ? S_A_NOTE_IS_TOO_HIGH : S_A_NOTE_IS_TOO_LOW);
                return 0;
            }
    if (pat_edit(t, ms) < 0)                     /* (pt: the pattern it returns, read before it for the range) */
        return 0;
    for (int s = 0; s < NSTEP; s++)
        for (int k = 0; k < SN; k++)
            if (pst(tp, s)->note[k])
                pstw(tp, s)->note[k] = (uint8_t)(pst(tp, s)->note[k] + n);
    mark_dirty();
    return 1;
}
/* the pattern's notes an octave up (d 1) or down (-1): one undo */
static void pattern_octave(int t, int d)
{
    char a[16];
    if (!pattern_shift(t, 12 * d, 0))
        return;
    trk_pat(a, t, cur_pat(t));
    say_bs(d > 0 ? S_OCTAVE_UP : S_OCTAVE_DOWN, a);
}
static void steps_knobs(knob_t *k)
{
    int trk = sel_trk();
    const tpat_t *tp = tpat(trk);
    if (trk == AUX_WEAVE) {                      /* its pattern (the scene's) and length; a step held: the step's */
        const wvpat_t *wp = &pats.weave[pats.scene[cur_scene()].weave % NPATT];
        kn(&k[0], "PATTERN", pats.scene[cur_scene()].weave % NPATT + 1, NPATT);
        k[0].lst = 1;
        if (ui.wv_step < WV_NSTEP)
            kn(&k[1], "STEP LEN", wp->st[ui.wv_step].len ? wp->st[ui.wv_step].len : 1, WV_NSTEP);
        else
            kn(&k[1], "PAT LEN", wp->len, WV_NSTEP);
        return;
    }
    if (!is_seqt(trk))
        return;
    k_pat(&k[0], trk, "PATTERN", "NEXT");
    kn(&k[1], "PAT LEN", tp_len(tp), NSTEP);
    if (drum_held())
        knob_drum_len(&k[1]);
    kname(&k[2], "SCALE", TS_NAME, TP_SC(tp), NTS);
    kname(&k[3], "PLAY DIR", DIR_NAME, (int)TP_DIR(tp), NDIR);   /* (GROOVE: Feel's KNOB 1; LOOM 4acea1c1, cac0c5be) */
}
static int32_t knob_raw;                        /* the raw detents of the knob turn in progress (HOME's fine step) */
static void steps_knob(int k, int32_t e)
{
    int trk = sel_trk(), pt;
    tpat_t *tp;
    if (trk == AUX_WEAVE) {                      /* WEAVE: KNOB 1 the scene's pattern, KNOB 2 its length (held: the step's) */
        scene_t *sc = &pats.scene[cur_scene()];
        wvpat_t *wp = &pats.weave[sc->weave % NPATT];
        int d = e > 0 ? 1 : -1;
        undo_arr();
        if (k == 0) {
            sc->weave = (uint8_t)clampi(sc->weave % NPATT + d, 0, NPATT - 1);
            seq.wv_ppat = sc->weave;
        } else if (k == 1 && ui.wv_step < WV_NSTEP && wv_mask(&wp->st[ui.wv_step])) {
            wp->st[ui.wv_step].len = (uint8_t)clampi(wp->st[ui.wv_step].len + d, 1, wp->len);
            ui.in.held_used = 1;
        } else if (k == 1)
            wp->len = (uint8_t)clampi(wp->len + d * (int)seq_bar_six(&pats), (int)seq_bar_six(&pats),
                                      WV_NSTEP - WV_NSTEP % (int)seq_bar_six(&pats));
        mark_dirty();
        return;
    }
    if (!is_seqt(trk))
        return;
    if (k == 0) {
        if (pat_none(trk) || cued_pat(trk) + (int)e < 0)
            pattern_step(trk, e > 0 ? 1 : -1);   /* (into or out of "-") */
        else
            pattern_pick(trk, cued_pat(trk) + (int)e);
        return;
    }
    if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0)
        return;
    tp = &pats.pat[trk][pt];
    if (k == 1) {
        tp_len_set(tp, len_turn(tp_len(tp), e, knob_raw));
        if (ui.in.bar * 16 >= tp_len(tp))
            ui.in.bar = (uint8_t)((tp_len(tp) - 1) / 16);
    } else if (k == 2)
        tp->scale = (uint8_t)(clampi((int)TP_SC(tp) + e, 0, NTS - 1) | (int)TP_DIR(tp) << 4);
    else                                         /* the play direction (#76; GROOVE is Feel's KNOB 1) */
        tp->scale = (uint8_t)(TP_SC(tp) | (uint32_t)clampi((int)TP_DIR(tp) + (e > 0 ? 1 : -1), 0, NDIR - 1) << 4);
    mark_dirty();
}
static void bar_knobs(knob_t *k)
{
    int trk = sel_trk();
    const tpat_t *tp = tpat(trk);
    char t[16];
    if (!is_seqt(trk))
        return;
    kn(&k[0], "GROOVE", tp->groove, 198);
    k[0].num = tp->groove + 99;
    k[0].ctr = 1;
    bpe_cat(num_s(tp->nlen, t), S_LIT_12);
    kv(&k[1], "GATE", t, tp->nlen, 100);   /* (the note length of steps with none of their own) */
    if (drum_held())
        knob_drum_len(&k[1]);
    if (lst.open)                                /* (the SEL list's alone: it only matters to a recording, and REC held
                                                  * has it) */
        kn(&k[2], "QUANT", tp->quant, 100);
    else {                                       /* how far it has been turned */
        char q[8];
        const int n = shown_len(trk);            /* (a kit sound's own length) */
        const int d = rot_k == rot_key() ? (rot_c + (rot_open() ? smv.d : 0)) % n : 0;
        num_i(d, d > 0 ? bpe_cat(q, S_LIT_5) : q);
        kv(&k[2], "ROTATE", q, d + n, 2 * n);
    }
    kn(&k[3], "RAMP", tp->shape, 100);
}
static void bar_knob(int k, int32_t e)
{
    int trk = sel_trk(), pt;
    tpat_t *tp;
    if (!is_seqt(trk))
        return;
    if (k == 2 && !lst.open) {
        (void)pat_rotate(e, rot_snd());
        return;
    }
    if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0)
        return;
    tp = &pats.pat[trk][pt];
    if (k == 0)
        tp->groove = (int8_t)clampi(tp->groove + e, -99, 99);
    else {
        /* k 1 GATE, k 2 QUANT (the list's row), k 3 RAMP */
        uint8_t *f = k == 1 ? &tp->nlen : k == 2 ? &tp->quant : &tp->shape;
        *f = (uint8_t)clampi(*f + e, 0, 100);
    }
    mark_dirty();
}
/* the Euclid page's knobs: PULSES (0 off, up to the length at most 254), LENGTH (0: the pattern's loop, else its own
 * 1..EU_MAX), OFFSET (round the length, stepping over 255), VELOCITY; of the key shown (a kit) or the track, on the
 * pattern shown. One undo a turn */
static void eu_put(int trk, int pt, int f, int v)
{
    if (!step_val_put(trk, pt, LANE_EUC, f == EU_NOTE ? EU_NOTE : EU_AT(eu_entry(trk)) + f,
                      v ? lane_byte(v) : LOCK_NONE))
        say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
}
static void eu_knobs(knob_t *k)
{
    const int trk = sel_trk();
    int n, ptop, otop;
    if (!is_seqt(trk) || is_aux(trk))
        return;
    n = eu_len(trk);
    ptop = n < LANE_BYTE_MAX ? n : LANE_BYTE_MAX;
    otop = (n < LANE_BYTE_MAX + 1 ? n : LANE_BYTE_MAX + 1) - 1;
    kn(&k[0], "PULSES", eu_get(trk, EU_PULSES) < ptop ? eu_get(trk, EU_PULSES) : ptop, ptop);
    if (eu_get(trk, EU_LEN))
        kn(&k[1], "LENGTH", eu_get(trk, EU_LEN), EU_MAX);
    else
        kv(&k[1], "LENGTH", "pattern", 0, EU_MAX);
    kn(&k[2], "OFFSET", eu_get(trk, EU_ROT) % (n > 0 ? n : 1), otop);
    kn(&k[3], "VELOCITY", eu_get(trk, EU_VEL) ? eu_get(trk, EU_VEL) : 100, 127);
}
static void eu_knob(int k, int32_t e)
{
    const int trk = sel_trk();
    int n, v, pt;
    if (!is_seqt(trk) || is_aux(trk))
        return;
    if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0)
        return;
    n = eu_len(trk);
    if (k == 0) {
        const int top = n < LANE_BYTE_MAX ? n : LANE_BYTE_MAX, cur = eu_get(trk, EU_PULSES);
        eu_put(trk, pt, EU_PULSES, clampi((cur < top ? cur : top) + (int)e, 0, top));
    } else if (k == 1)
        eu_put(trk, pt, EU_LEN, clampi(eu_get(trk, EU_LEN) + (int)e, 0, EU_MAX));   /* (the pulses and the turn
                                                  * kept as they are: eu_hit holds them to the length, so turning
                                                  * through a short one loses nothing) */
    else if (k == 2 && n > 0) {
        int r = ((eu_get(trk, EU_ROT) + (int)e) % n + n) % n;
        if (r > LANE_BYTE_MAX)
            r = e > 0 ? 0 : LANE_BYTE_MAX;
        eu_put(trk, pt, EU_ROT, r);
    } else if (k == 3) {
        v = clampi((eu_get(trk, EU_VEL) ? eu_get(trk, EU_VEL) : 100) + (int)e, 1, 127);
        eu_put(trk, pt, EU_VEL, v == 100 ? 0 : v);
    }
    mark_dirty();
}
static void glfo_knobs(knob_t *k)                /* the shared LFO (synth.h GS_*, GD_*): the conductor's slots */
{
    const uint8_t *g = proj.trk[AUX_BRAIN].par;
    static char rt[12];
    glfo_rate_text(g[TP_LSPEED], rt);
    kname(&k[0], "SHAPE", GLFO_SHAPE, g[TP_LTYPE] % (NGS + 1), NGS + 1);
    if (g[TP_LTYPE] == 1 + GS_PUMP) {                /* a pump: its source, depth, release (as a track's pump) */
        uint8_t pp[NTP] = {0};                       /* (a track's pump, for its knobs' texts: release in TP_LX; on the
                                                      * stack, not upstream's static: kv copies the text, and SRAM is
                                                      * the scarcer here) */
        pp[TP_LTYPE] = LT_PUMP;
        kpar_val(&k[1], pp, TP_LSPEED, g[TP_LSPEED] > DUCK_KICK ? DUCK_KICK : g[TP_LSPEED]);
        kpar_val(&k[2], pp, TP_LAMT, g[TP_LAMT]);
        kpar_val(&k[3], pp, TP_LX, g[TP_LDEST]);
        return;
    }
    kv(&k[1], "RATE", rt, g[TP_LSPEED], 127);
    kn(&k[2], "AMOUNT", (int)g[TP_LAMT] - 64, 127);
    k[2].num = g[TP_LAMT];
    k[2].ctr = 1;
    kname(&k[3], "TARGET", GLFO_DEST, g[TP_LDEST] % NGD, NGD);
}
static void glfo_knob(int k, int32_t e)          /* the shared LFO's knobs (synth.h: the conductor's LFO slots) */
{
    static const uint8_t P[4] = {TP_LTYPE, TP_LSPEED, TP_LAMT, TP_LDEST};
    const uint8_t *g = proj.trk[AUX_BRAIN].par;
    const int pump = g[TP_LTYPE] == 1 + GS_PUMP;  /* (a pump: source, depth, release) */
    int d = k == 1 || k == 2 || (pump && k == 3) ? (int)e : (e > 0 ? 1 : -1);   /* (e: knob() accelerated it) */
    if (k < 0 || k > 3)
        return;
    if (pump && k == 1)
        d = e > 0 ? 1 : -1;
    if (k == 0 && (g[TP_LTYPE] + d == 1 + GS_PUMP || pump)) {   /* into a pump, or out: the knobs' values for it */
        set_tp(AUX_BRAIN, TP_LTYPE, clampi(g[TP_LTYPE] + d, 0, aux_top(AUX_BRAIN, TP_LTYPE)));
        if (g[TP_LTYPE] == 1 + GS_PUMP) {
            set_tp(AUX_BRAIN, TP_LSPEED, DUCK_KICK);
            set_tp(AUX_BRAIN, TP_LAMT, 64);
            set_tp(AUX_BRAIN, TP_LDEST, 76);
        } else if (pump) {
            set_tp(AUX_BRAIN, TP_LSPEED, 4);
            set_tp(AUX_BRAIN, TP_LAMT, 64);
            set_tp(AUX_BRAIN, TP_LDEST, GD_CUT);
        }
        return;
    }
    set_tp(AUX_BRAIN, P[k], clampi(g[P[k]] + d, 0, aux_top(AUX_BRAIN, P[k])));   /* (the top: project.c aux_top) */
}
static void master_knobs(knob_t *k)
{
    for (int i = 0; i < 4; i++) {
        int m = mst_m(ui.page, i);
        if (m == MS_PUMP) {
            char t[12];
            pump_text(proj.master[m], t);
            kv(&k[i], MS_NAME[m], t, proj.master[m], 127);
        } else if (mfilt_k(m) >= 0) {
            mfilt_knob(&k[i], m, proj.master[m]);    /* (drum LP 5.8 kHz, melodic off, mix HP 120 Hz) */
        } else if (m == MS_CLIP && !proj.master[m])
            kv(&k[i], MS_NAME[m], "off", 0, 127);    /* (CLIP's drive: off at 0, else its number) */
        else
            kn(&k[i], MS_NAME[m], proj.master[m], 127);
    }
}
static void master_to(int m, int v)              /* a master value set (a knob's turn, its reset) */
{
    const int learned = ui.mod_learn && cc_hand && mod_learned(MODT_MST, m);   /* the MOD track's LEARN: this knob */
    v = clampi(v, 0, master_max(m));
    if (v == proj.master[m])
        return;                                  /* (a knob past its end: no undo step, no CC) */
    if (learned)                                 /* (ours, S22: as set_tp's) */
        undo_join();
    take_stage(MODT_MST, m, &proj.master[m]);    /* (ours, S22: a takeover's stage copies the knob's own) */
    undo_master();
    proj.master[m] = (uint8_t)v;
    engine_master(m, v);
    cc_out_master(m);
    mark_dirty();
}
static int centre_catch(int k, int v, int nv, int c);
static void master_knob(int k, int32_t e)
{
    int m = mst_m(ui.page, k), v = clampi(proj.master[m] + (int)e, 0, master_max(m));
    if (mfilt_k(m) >= 0)                         /* (the three filters: off in the middle) */
        v = centre_catch(k, proj.master[m], v, MS_FILT_OFF);
    master_to(m, v);
}

/* ---- a slot page's writers, one code for five places (pages.c has the readers and the drawing) ---- */
static void slot_put(int pg, int j, int v)       /* a slot value set: the track's parameter, or the master's */
{
    const int trk = slot_trk(pg), id = slot_id(pg, slot_ef(pg), j);
    if (pg == P_MASTER2) {                       /* (its values, by the one table: pages.c MS_SLOT) */
        if (j >= 0 && j < NSL)
            master_to(MS_SLOT[j], v);
        return;
    }
    if (id >= 0)
        set_tp(trk, id, v);
}
/* another effect in the page's slot: the effect and its mode, then the knobs, the extras and the mix at the catalog's
 * defaults -- a chorus at its own rate, a delay at its 1/8 and its fine's centre, the reverb in its plate. The mix stays
 * as the player had it (the balance is theirs), but a slot that was dry is heard: a track's insert at 100 % (127).
 * A send keeps its return: its mix is its wet whole, and the level it comes back at is the fader's */
static void slot_pick(int pg, int ef, int mode)
{
    uint8_t was = cc_hand;
    if (!slot_offers(pg, ef) || ef == slot_ef(pg))
        return;
    cc_hand = 1;                                 /* (by hand: a pick's writes go out as their CCs, as a knob's) */
    slot_put(pg, SL_EF, ef);
    slot_put(pg, SL_MODE, mode);
    for (int i = 0; i < 3; i++)
        slot_put(pg, SL_K1 + i, EFX[ef].def[i]);
    for (int x = 0; x < 4; x++) {
        const int j = SL_X1 + x;
        if (ef == EF_REVERB && x == 0) {         /* (its first extra is its type, the mode set above: the slot's own
                                                  * first extra byte, where the place keeps one, is not the effect's) */
            if (slot_id(pg, ef, j) >= 0 && slot_id(pg, ef, j) != slot_id(pg, ef, SL_MODE))
                slot_put(pg, j, 0);
            continue;
        }
        slot_put(pg, j, EFX[ef].xdef[x]);
    }
    if (pg != P_FX1 && pg != P_FX2 && slot_get(pg, SL_MIX) == 0)
        slot_put(pg, SL_MIX, 127);
    cc_hand = was;
    {                                                /* "3/19 fold": where it is in the list (#113), as a kit's */
        char t[24], *e = t;
        int at = 0;
        while (at < NEF - 1 && EF_ORDER[at] != ef)
            at++;
        if (ef != EF_OFF) {
            e = num_s((uint32_t)at, e);
            *e++ = '/';
            e = num_s(NEF - 1u, e);
            *e++ = ' ';
        }
        s_cat(e, EFX[ef].name);
        say_bs(S_EFFECT, t);
    }
}
/* the next effect of the catalog the place could hold and the pool would serve (PRESETS, and the list's picker): no
 * wrapping round, so the first and the last stop it, and an effect the pool would refuse is stepped past with NO MEMORY
 * and the first one passed said (1482b9e's convention) */
static void slot_effect(int pg, int d)
{
    const int ef = slot_ef(pg);
    int o = 0, t, passed = -1, mode = 0;
    while (o < NEF && EF_ORDER[o] != ef)         /* (the walk is upstream's order, the list's: efx.h EF_ORDER) */
        o++;
    for (;;) {
        o += d > 0 ? 1 : -1;
        if (o < 0 || o >= NEF) {                 /* (past the first or the last: it stays) */
            if (passed >= 0)
                say_no_bs(S_NO_MEMORY, EFX[passed].name);
            return;
        }
        t = EF_ORDER[o];
        if (!slot_offers(pg, t))                 /* (an effect this place has no room for by kind: stepped over) */
            continue;
        mode = t == EF_REVERB ? EFX[EF_REVERB].xdef[0] : 0;
        if (slot_fits(pg, t, mode))
            break;
        if (passed < 0)
            passed = t;
    }
    slot_pick(pg, t, mode);
    if (passed >= 0)                             /* (after the pick: its EFFECT line would otherwise take the
                                                  * refusal's place, and on the common path -- past a refused effect,
                                                  * landing on one that fits -- the player never read NO MEMORY. Said
                                                  * once, last, so the screen shows the refusal and the page's tag the
                                                  * effect picked, and the speech keeps both) */
        say_no_bs(S_NO_MEMORY, EFX[passed].name);
}
/* a reverb's type turned: its knobs and its damp at that type's own settings -- the plate's, the console's, lush's (lush
 * S's and shimmer's the same) -- upstream's rv_defaults (LOOM ui.c), the same table (fx.c FXT_DEFAULT's reverb row,
 * RV_SPU_DEFAULT, RV_LUSH_DEFAULT) */
static void rv_defaults(int pg, int md)
{
    static const uint8_t RVD[3][4] = {{100, 40, 44, 72}, {127, 64, 64, 0}, {64, 64, 56, 48}};
    static const uint8_t J[4] = {SL_K1, SL_K2, SL_K3, SL_X2};
    const uint8_t *d = RVD[md == RV_PLATE ? 0 : rv_lush(md) ? 2 : 1];
    for (int i = 0; i < 4; i++)
        slot_put(pg, J[i], d[i]);
}
/* a slot value j turned by hand: a delay's time a click a division (fx_delay_at), the reverb's type only the modes
 * that would find memory (a refused one stepped past, said), everything else its byte */
static void slot_turn(int pg, int j, int32_t e)
{
    const int trk = slot_trk(pg), ef = slot_ef(pg), d = e > 0 ? 1 : -1;
    int v, n;
    if (j == SL_X1 && ef == EF_REVERB)           /* (the type: the slot's mode, wherever the place keeps it) */
        j = SL_MODE;
    v = slot_get(pg, j);
    if (pg != P_MASTER2 && slot_id(pg, ef, j) < 0)   /* (the master's values are all there, MS_SLOT) */
        return;
    if (j >= SL_X1 && j <= SL_X4 && efx_extra_name(ef, j - SL_X1, 0) && v > efx_extra_top(ef, j - SL_X1))
        v = ef == EF_PHASER && j == SL_X2 ? 0 : efx_extra_top(ef, j - SL_X1);   /* (a named extra past its list -- a
                                                  * store's, the master's 127 -- turns from what it plays, as
                                                  * efx_extra_name names it: a STYLE the allpass phaser (phaser_mode),
                                                  * a SYNC 8 bars; so the NO MEMORY ask below sees that phaser too) */
    if (j == SL_MODE) {                          /* (the reverb's type: in the row's order, RV_ORDER -- lush S first,
                                                  * the plate last, LOOM e1bbf4ea -- never the numbers' a project saves;
                                                  * only the modes that would find memory there: a refused one stepped
                                                  * past and said) */
        int t = v, passed = -1, k, steps = e > 0 ? (int)e : -(int)e, at = 0;
        if (ef != EF_REVERB)
            return;
        while (at < NRV && RV_ORDER[at] != efx_mode_run(v))
            at++;                                /* (a byte past the modes plays the plate: it turns from there) */
        for (k = 0; k < steps; k++) {
            int na = at;
            for (;;) {
                na += d;
                if (na < 0 || na >= NRV)
                    break;                       /* (nothing further that way) */
                if (slot_fits(pg, EF_REVERB, RV_ORDER[na]))
                    break;
                if (passed < 0)
                    passed = RV_ORDER[na];       /* (the first one passed: said, as 1482b9e has it) */
            }
            if (na < 0 || na >= NRV)
                break;
            at = na;
            t = RV_ORDER[na];
        }
        if (passed >= 0)
            say_no_bs(S_NO_MEMORY, RV_NAME[passed]);
        if (t == v)
            return;
        n = t;
    } else if (j >= SL_K1 && j <= SL_K3 && ef > EF_OFF && ef < NEF && EFX[ef].kind[j - SL_K1] == EK_DIV)
        /* (a division -- the delay's time, the gate's rate (LOOM d3c06339) -- a click a division, the sample's or the
         * list's: a fast turn a few) */
        n = fx_delay_at(clampi(fx_delay_div(v) + d * (e > 0 ? (int)e : -(int)e), 0, FX_DL_N - 1));
    else
        n = v + (int)e;
    n = clampi(n, 0, j >= SL_K1 && j <= SL_K3 ? efx_knob_top(ef, j - SL_K1)
                     : j >= SL_X1 && j <= SL_X4 ? efx_extra_top(ef, j - SL_X1) : 127);   /* (a list's knob, juno's mode,
                                                  * and a named extra, the phaser's STYLE and SYNC: held to its names) */
    if (j == SL_X2 && ef == EF_PHASER && n > 0 && v == 0 && !slot_fits(pg, EF_PHASER, n)) {
        say_no_bb(S_NO_MEMORY, n == 1 ? S_JET : S_DEEP);   /* (jet and deep take a block of the pool: upstream's, 4734f38f
                                                  * ui.c slot_turn. The allpass phaser's block is theirs to keep, so
                                                  * this is a phaser that holds none) */
        return;
    }
    slot_put(pg, j, n);
    if (j == SL_MODE && ef == EF_REVERB)
        rv_defaults(pg, n);                      /* (a type starts at its own settings: upstream's, LOOM ui.c slot_turn) */
    else if (seq.rec && playing() && trk == sel_trk() && !is_aux(trk) && slot_id(pg, ef, j) >= 0 && !no_lock(proj.trk[trk].par, slot_id(pg, ef, j)))
        seq_rec_knob(&seq, trk, slot_id(pg, ef, j), proj.trk[trk].par[slot_id(pg, ef, j)]);
}
/* a slot page's knob k turned: its three and the mix (a send's fourth is its return level). A knob the effect has not
 * -- the character's third, off's three -- is empty on the page and inert here */
static void slot_knob_at(int pg, int k, int32_t e)
{
    const char *w;
    if (k < 0 || k > 3)
        return;
    if (k < 3) {
        w = efx_knob_word(slot_ef(pg), slot_mode(pg), k);
        if (slot_ef(pg) == EF_OFF ? k > 1 : !w || s_eq(w, "-"))
            return;
    }
    slot_turn(pg, k == 3 ? SL_MIX : SL_K1 + k, e);
}
static void slot_knob(int k, int32_t e) { slot_knob_at(ui.page, k, e); }
static void slot_preset(int d) { slot_effect(ui.page, d); }
static void setup_knobs(knob_t *k)
{
    kname(&k[0], "LIGHTS", LIGHTS_NAME, proj.lights, 3);
    kname(&k[1], "CLOCK", CLOCK_NAME, CLOCK_POS[proj.clock % SEQ_NCLK], SEQ_NCLK);
    kname(&k[2], "NOTES OUT", ONOFF, proj.send_notes != 0, 2);
    kname(&k[3], "AUDIO TO", AT_NAME, audio_to_shown(), 3);   /* (shown at once, the route 750 ms after the knob
                                                  * rests: audio_poll) */
}
static void setup_knob(int k, int32_t e)
{
    if (k == 0)
        proj.lights = (uint8_t)clampi(proj.lights + e, 0, 2);
    else if (k == 1)
        seq.clock = proj.clock = CLOCK_AT[clampi(CLOCK_POS[proj.clock % SEQ_NCLK] + (e > 0 ? 1 : -1), 0, SEQ_NCLK - 1)];
    else if (k == 2)
        seq.send_notes = proj.send_notes = (uint8_t)(e > 0);
    else {                                       /* AUDIO TO: stops at the ends, nothing set until it rests */
        audio_to_pick(clampi(audio_to_shown() + (e > 0 ? 1 : -1), AT_FM1, AT_USB));
        return;
    }
    mark_setting();
}
static void debug_knobs(knob_t *k)
{
    char sh[24];                                  /* (kv copies it: a stack buffer, so the page costs no RAM) */
    const uint32_t m = eng_slot_shed_mask();
    const int lv = eng_slot_shed, load = (int)((eng_guard_avg_q8() + 128u) >> 8);
    int t;
    char *e = sh;
    /* the ladder's level, then a character a track -- its own number where the ladder holds its insert dry, '.' where it
     * does not -- so every position is named, not counted (a "+4" said how many, never which). One character a track is
     * what the strip's 48 px hold for eight of them (draw_knobs fits a value to that width) */
    _Static_assert(NTRK <= 9, "the SHED text gives a track one character (its number): nine tracks at most");
    if (!lv)
        e = bpe_cat(e, S_OFF);
    else {
        static const char *const PRE[3] = {"I2 ", "I1+2 ", "VOX "};
        char num[2] = {'0', 0};
        e = s_cat(e, PRE[lv - 1]);
        for (t = 0; t < NTRK; t++) {
            num[0] = (char)('1' + t);
            e = s_cat(e, m >> t & 1u ? num : ".");
        }
    }
    kv(&k[1], "SHED", sh, lv, 3);
    kn(&k[2], "TRIPS", (int32_t)eng_slot_shed_count, 0);
    kn(&k[3], "LOAD", load, 100);                 /* (the guard's averaged load: MOD VIEW reads the same number) */
}
static void throws_knobs(knob_t *k)
{
    kname(&k[0], "LATCH", ONOFF, proj.trk[AUX_PUNCH].par[TP_E1] & 1u, 2);
    for (int i = 1; i < 4; i++) {                    /* the drums', the melodic tracks', the mix's filter ("drums" "off"
                                                      * here would read as muted) */
        static const char *const NM[3] = {"drum filt", "mel filt", "mix filt"};
        const int m = mst_m(P_THROWS, i);
        mfilt_knob(&k[i], m, proj.master[m]);
        if (master_filter_hz(proj.master[m]) == 0.0f)
            k[i].name = NM[i - 1];
    }
}
static void throws_knob(int k, int32_t e)
{
    if (k == 0)
        set_tp(AUX_PUNCH, TP_E1,
               clampi(proj.trk[AUX_PUNCH].par[TP_E1] + (e > 0 ? 1 : -1), 0, aux_top(AUX_PUNCH, TP_E1)));
    else
        master_knob(k, e);
}
static void weave_knobs(knob_t *k)               /* the track's weave: the track and pattern woven in, the rule */
{
    int trk = sel_trk(), f = wv_from(trk);
    static char wt[8];
    kv(&k[0], "FROM", f ? TRACK_NAME[f - 1] : "off", f, NSEQT);
    k[0].lst = 1;
    num_s((uint32_t)wv_pat(trk) + 1u, bpe_cat(wt, S_P_2));
    kv(&k[1], "PATTERN", f ? wt : "-", wv_pat(trk), NPATT - 1);
    k[1].lst = 1;
    kname(&k[2], "KEEP", WEAVE_NAME, wv_rule(trk), NWV);
    if (f) {
        static const char *const PLAYS[2] = {"always", "on WEAVE"};
        kname(&k[3], "PLAYS", PLAYS, wv_cued(trk), 2);
    }
}
static void weave_set(int t, int from, int pat, int rule);
static void weave_knob(int k, int32_t e)
{
    int trk = sel_trk();
    weave_set(trk, k == 0 ? clampi(wv_from(trk) + (e > 0 ? 1 : -1), 0, NSEQT) : -1,
              k == 1 ? clampi(wv_pat(trk) + (e > 0 ? 1 : -1), 0, NPATT - 1) : -1,
              k == 2 ? clampi(wv_rule(trk) + (e > 0 ? 1 : -1), 0, NWV - 1) : -1);
    if (k == 3 && wv_from(trk)) {                /* PLAYS: always, or only on the WEAVE track */
        proj.trk[trk].wv_plays = (uint8_t)((proj.trk[trk].wv_plays & ~1u) | (e > 0 ? 1u : 0u));   /* (bit 3: the arp's KEYS) */
        weave_set(trk, -1, -1, -1);              /* (applied, marked unsaved) */
    }
}

/* an aux track's knob: the parameter its page names, but for an effect track's Engine page, whose knobs are its
 * slot's -- what the page shows (pages.c page_knobs: aux_engine_knobs -> slot_knobs, and draw_page's draw_slot_pg), so
 * a turn there is the slot's own: a delay's time a click a division, the reverb's type only the modes that would find
 * memory, a lock recorded like any page's (slot_knob_at).
 *
 * The panel reaches that page only through a restore: page_button returns an FX track's selection to the instrument on
 * every button but GLO, so a player cannot select FX I and press EDIT -- but the project keeps the track it was saved
 * with, and a restore puts that track back under whatever page the UI was on. Hardware re-inits the UI after a restore
 * (base/device/main_fm1.c app_ui_init: "the screen again"); the simulator's sim_restore (base/host/plat_host.c) calls
 * app_backup_restored alone, so there an effect track sits on the instrument's Engine page and a knob turn lands here
 * (the re-review's repro: FX I saved in Mix, EDIT on an instrument, restore, K1 -- 83 to 97, a division, not 84). The
 * divergence is the platform's, recorded for the landing's record, not worked around here: the dispatch matches what
 * is drawn */
static void aux_knob(int trk, int k, int32_t e)
{
    const uint8_t *par = proj.trk[trk].par;
    int p;
    if (is_fx(trk) && ui.page == P_ENGINE) {
        slot_knob_at(fx_pg(trk), k, e);
        return;
    }
    p = tp_page_param(ui.page, k, trk);
    if (p < 0)
        return;
    set_tp(trk, p, clampi((trk == AUX_BRAIN && p == TP_BSNAP ? par[p] & 1 : par[p]) + e, 0, aux_top(trk, p)));   /* (the
                                               * top: project.c aux_top's, the one table lock_range reads too; snap:
                                               * the bit a project saved before it holds, the hybrid's 64 there) */
}
/* the LFO's target cleared at step s (its control's lock): its module's lock goes with it; its start cleared: the target's
 * module stays while the target is locked there */
__attribute__((noinline)) static void lfo_unlock(int trk, int pt, int p, int s)
{
    const uint8_t *par = proj.trk[trk].par;
    const int lx = lfind(trk, pt, TP_LX, s), lm = lfind(trk, pt, TP_LDEST, s);
    uint8_t *m;
    if (lm < 0)
        return;
    m = &pats.lane[lm].val[LV(s)];
    if (*m == LOCK_NONE)
        return;
    if (p == TP_LX)
        *m = (*m ^ par[TP_LDEST]) & LD_FREE ? (uint8_t)((*m & LD_FREE) | (par[TP_LDEST] & 3)) : LOCK_NONE;
    else
        *m = lx >= 0 && pats.lane[lx].val[LV(s)] != LOCK_NONE ? (uint8_t)((*m & 3) | (par[TP_LDEST] & LD_FREE)) : LOCK_NONE;
}
/* SEL + knob: the lock page's parameter on the selected steps, or the ordinary page's parameter across the
 * pattern (REC motion and hand-set locks). A step still down consumes the gesture in silence, including its tap.
 * A single SEL press can never widen a step edit to a pattern clear when a key or the editor lets go. */
static void knob_clear(int k)
{
    const int trk = sel_trk(), pt = cur_pat(trk);
    const uint16_t steps = ui.in.sel;
    int p, ln = -1;
    ui.btn_used |= 1u << B_SEL;
    if (ui.in.held) {
        ui.in.held_used = 1;
        ui.in.len_key = 0;
        return;
    }
    if (!is_seqt(trk) || (steps ? ui.in.ed != ED_LOCK : !ui.sel_pattern))
        return;
    if (pat_none(trk)) {                         /* (ours) "-": said before NO AUTOMATION (P1's lane is not the
                                                  * track's); pat_edit below is the write's own gate */
        say_nopat();
        return;
    }
    p = tp_page_param(steps ? ui.in.edpg - 1 : ui.page, k, trk);
    if (p < 0)
        return;
    if (steps)
        ln = lfind(trk, pt, p, step_shown(0));
    else
        for (int q = 0; q < NQUART && ln < 0; q++)
            ln = lfind(trk, pt, p, q * PAGE_STEPS);
    if (ln < 0) {
        say_no_bs(S_NO_AUTOMATION, tp_info_par(p, proj.trk[trk].par)->name);
        return;
    }
    const int aim = (p == TP_LX || p == TP_LDEST) && !is_midi(trk) && lfo_aims(proj.trk[trk].par);   /* (the LFO's target
                                                  * and start: lfo_unlock) */
    if (steps) {
        int changed = 0;
        for (int i = 0; i < 16; i++)
            if ((steps >> i & 1u) && pats.lane[ln].val[LV(step_shown(i))] != LOCK_NONE) {
                if (!changed && pat_edit(trk, UNDO_RUN_MS) < 0)   /* (pt is its pattern: the lane found in it) */
                    return;
                changed = 1;
                if (aim)
                    lfo_unlock(trk, pt, p, step_shown(i));
                if (!aim || p == TP_LX)
                    pats.lane[ln].val[LV(step_shown(i))] = LOCK_NONE;
            }
        if (!changed)
            return;
    } else {
        if (pat_edit(trk, UNDO_RUN_MS) < 0)
            return;
        for (int s = 0; aim && s < NQUART * PAGE_STEPS; s++)
            lfo_unlock(trk, pt, p, s);
        for (int q = 0; !(aim && p == TP_LDEST) && q < NQUART; q++)
            if ((ln = lfind(trk, pt, p, q * PAGE_STEPS)) >= 0)
                lclear(ln);
    }
    mark_dirty();
    say_bs(S_CLEARED, tp_info_par(p, proj.trk[trk].par)->name);
}
/* a knob's value after a turn of e: the parameter stepped, except a kit key's MODEL, which steps to the next model
 * this build plays (the picker never offers the hole 10: model_next) */
static int turned_value(int trk, int p, int32_t e)
{
    const uint8_t *par = proj.trk[trk].par;
    if (e && is_drum(trk) && tp_is_dkey(p) && (p - TP_DRUM0) % DP_N == DP_MODEL)
        return model_next(par[p] % NDM, (int)e);
    if (e && !is_aux(trk) && par[TP_ENGINE] == EG_H1 && p == TP_X2) {   /* an algorithm cut from the instrument ("-")
                                                  * keeps its number, and the knob steps over it */
        const tp_info_t *in = tp_info_par(p, par);
        int v = par[p], d = e > 0 ? 1 : -1, n = e > 0 ? (int)e : -(int)e;
        while (n > 0 && v + d >= in->lo && v + d <= in->hi) {
            v += d;
            if (in->names[v][0] != '-')
                n--;
        }
        return in->names[v][0] != '-' ? v : par[p];
    }
    return par[p] + (int)e;
}
/* the centre catch (a pan, a pitch about its middle): a knob turned through its centre c (or onto it) stops there and
 * holds for the next CATCH_N detents within CATCH_MS of each other (a sweep through the middle rests there; a value set
 * from MIDI lands as sent). A turn that lands more than CATCH_FAR past the middle goes there (a big turn meant for the
 * other side); one that starts at the centre is never held unless it lands there. v the value, nv the turn's
 * (upstream 3574aca, 541aca7) */
#define CATCH_N 2
#define CATCH_MS 400u
#define CATCH_FAR 16
static uint32_t cat_t;
static int centre_catch(int k, int v, int nv, int c)
{
    const uint32_t now = plat_ms();
    if (ui.cat_k != k + 1 || now - cat_t > CATCH_MS)
        ui.cat_k = 0;                            /* (another knob, or a pause: let go) */
    cat_t = now;
    if (v == c && ui.cat_k && ui.cat_n) {        /* (held: a detent spent) */
        ui.cat_n--;
        return c;
    }
    if (v != c && (nv - c) * (v - c) <= 0 && nv - c <= CATCH_FAR && c - nv <= CATCH_FAR) {   /* (through or onto the
                                                  * centre, not far past: there) */
        ui.cat_k = (uint8_t)(k + 1);
        ui.cat_n = CATCH_N;
        return c;
    }
    ui.cat_k = 0;
    return nv;
}
/* a track's parameter that is centred (a pan, a pitch about its middle: its default 64, bipolar): the catch's */
static int tp_centred(int trk, int p)
{
    const tp_info_t *in = tp_info_par(p, proj.trk[trk].par);
    return in && in->def == 64 && in->lo < 64 && in->hi > 64 &&
           (in->kind == PK_BIP || in->kind == PK_BIPST || in->kind == PK_CENT);
}
/* a track's parameter turned by hand on knob k: its value then (the centre catch on a centred one) */
static int tp_turn(int trk, int p, int k, int32_t e)
{
    const int nv = turned_value(trk, p, e);
    return tp_centred(trk, p) ? centre_catch(k, proj.trk[trk].par[p], nv, 64) : nv;
}
/* a parameter's default, for HOME + a knob: an instrument's tp_info's; an effect's knob the catalog's own (where the
 * send's ids put it: the delay's fine is TP_E2 and its repeats TP_E3), an FX strip's level, pan and sends a new
 * project's; -1 none */
static int knob_def(int trk, int p)
{
    const uint8_t *par = proj.trk[trk].par;
    if (is_drum(trk) && tp_is_dkey(p) && (p - TP_DRUM0) % DP_N == DP_MODEL)
        return -1;                               /* (a kit key's model: its own sound, no default to go back to) */
    if (!is_aux(trk))
        return tp_info_par(p, par)->def;
    if (!is_fx(trk))
        return -1;
    if (p >= TP_E1 && p <= TP_E4) {              /* (the effect's own, as its slot page reads them) */
        const int ef = fx_ef_of(trk), pg = fx_pg(trk);
        for (int j = SL_K1; j < NSL; j++)
            if (slot_id(pg, ef, j) == p)
                return j <= SL_K3 ? EFX[ef].def[j - SL_K1] : EFX[ef].xdef[j - SL_X1];
        return -1;
    }
    return p == TP_LEVEL ? 100 : p == TP_PAN ? 64 : p == TP_SEND1 || p == TP_SEND2 ? 0 : -1;
}
/* HOME held, a knob turned: that knob back to its default, said ("pan", "0"): a track's parameter, an effect's knob, a
 * master value (project_master_def). 0: not such a knob (Arrange's KNOB 1 is the tempo's tenths; Song, the steps,
 * Throws, Weave, the shared LFO, Setup, Debug): the knob as without HOME (upstream 3574aca) */
static int knob_reset(int k)
{
    int trk = sel_trk(), pg = ui.page, p, v;
    knob_t kk[4];
    if (pg == P_MASTER || pg == P_MFILT || pg == P_MASTER3 || (pg == P_THROWS && k > 0)) {
        const int m = mst_m(pg, k);
        master_to(m, project_master_def(m));
    } else if (slot_page(pg)) {                   /* a slot page's knob: the catalog's default, the mix's own */
        const int ef = slot_ef(pg), j = k == 3 ? SL_MIX : SL_K1 + k;
        if (pg != P_MASTER2 && slot_id(pg, ef, j) < 0)
            return 1;                            /* (no such knob: the third of the character's seven) */
        if (k == 3) {
            v = pg == P_MASTER2 ? project_master_def(MS_CMIX)
              : is_fx(slot_trk(pg)) ? knob_def(slot_trk(pg), slot_id(pg, ef, j)) : 127;   /* (inserts 100 %, sends their level, not 79 %: #112) */
            if (v < 0)
                return 1;
            slot_put(pg, j, v);
        }
        else if (ef != EF_OFF)
            slot_put(pg, j, EFX[ef].def[k]);         /* (the effect's own: the catalog's defaults) */
        else if (pg == P_MASTER2)
            slot_put(pg, j, project_master_def(MS_SLOT[j]));   /* (off: the master's own) */
        else if ((v = knob_def(slot_trk(pg), slot_id(pg, ef, j))) >= 0)
            slot_put(pg, j, v);                      /* (off: the parameter's own, a character's 64) */
        else
            return 1;
    } else if (!PAGES[pg].knob && pg >= P_ENGINE && pg <= P_MIX) {   /* (as knob_do finds the parameter) */
        if (pg == P_SENDS)
            trk = page_trk(pg);
        else if (is_aux(trk) && pg != P_MIX)
            return 0;                            /* (the conductor's and the throws' own knobs) */
        p = tp_page_param(pg, k, trk);
        if (p < 0 || (v = knob_def(trk, p)) < 0)
            return 1;
        if (!is_aux(trk) && !is_midi(trk) && (p == TP_LX || p == TP_LDEST) && lfo_aims(proj.trk[trk].par)) {
            const int o = proj.trk[trk].par[TP_LDEST];   /* (the target: the cutoff; the start: on each note) */
            lfo_put(trk, p == TP_LX ? LD_FILTER | (o & LD_FREE) : o & 3, p == TP_LX ? 0 : proj.trk[trk].par[TP_LX]);
        } else
            set_tp(trk, p, v);
    } else
        return 0;
    memset(kk, 0, sizeof kk);
    page_knobs(kk);
    say(kk[k].name ? kk[k].name : "RESET", kk[k].val);
    return 1;
}
static void knob_do(int k, int32_t e)
{
    int trk = sel_trk(), p;
    const int32_t one = e;
    knob_raw = one;
    if ((ui.btn >> B_SEL & 1u) && !lst.open && !ui.ask && ui.page != P_MOD) {
        knob_clear(k);
        return;
    }
    e = accel(EN_K1 + k, e);
    touch(k);
    if (home_held())                             /* (HOME as shift: its release opens no page) */
        ui.btn_used |= 1u << B_HOME;
    if (home_held() && !lst.open && !ui.ask && !ui.in.edpg && ui.in.ed != ED_TRICK && !(steps_page(ui.page) && ui.in.held) &&
        knob_reset(k))                           /* HOME held: reset an ordinary page knob */
        return;
    if (rec_settings()) {
        rec_knob(k, e);
        return;
    }
    if (kit_none_held()) {                       /* (ours, R12) "-": a key held + a knob would lock a step */
        say_nopat();
        return;
    }
    if (ui.in.edpg) {
        lock_knob(k, e);
        return;
    }
    if (ui.in.ed == ED_TRICK) {
        trick_knob(k, e);
        return;
    }
    if (steps_page(ui.page) && ui.in.held) {
        if (!ui.in.held_pg)
            step_knob(k, e);
        else if (!k)
            step_knob(4, one);                   /* (a tick a click, however fast) */
        return;
    }
    if (k == 1 && drum_held()) {                 /* a kit's black key held: its length */
        drum_len_turn((int)e);
        return;
    }
    if (PAGES[ui.page].knob) {                   /* a page with its own */
        PAGES[ui.page].knob(k, e);
        return;
    }
    if (ui.page == P_SENDS)                      /* the instrument's sends, pan and level (an effect track selected: the
                                                  * last one played) */
        trk = page_trk(ui.page);
    else if (is_aux(trk) && ui.page != P_MIX) {
        aux_knob(trk, k, e);
        return;
    }
    if (ui.page == P_PLAY2 && k == 0 && grp_knob(trk)) {   /* GROUP: drums or melodic (trk_drums) */
        const int d = e > 0;
        if (d != trk_drums(trk)) {
            undo_sound(trk);                     /* (the bits are the track's, as the arp's KEYS) */
            proj.trk[trk].wv_plays = (uint8_t)((proj.trk[trk].wv_plays & ~(3u << GRP_SHIFT)) | (d ? 1u : 2u) << GRP_SHIFT);
            say_bb(S_GROUP, d ? S_DRUMS : S_MELODIC);
            mark_dirty();
        }
        return;
    }
    if (ui.page == P_PLAYERS3 && k == 1 && pl_type(trk) == PL_ARP) {   /* the arp's KEYS: notes or chords */
        if ((e > 0) != arp_chords(trk)) {
            undo_sound(trk);                     /* (ours: the bit is the track's, as the weave's PLAYS) */
            proj.trk[trk].wv_plays ^= ARP_CHORDS;
            say_bb(S_KEYS, e > 0 ? S_CHORDS : S_NOTES);
            mark_dirty();
        }
        return;
    }
    p = tp_page_param(ui.page, k, trk);
    if (p < 0)
        return;
    if (!is_aux(trk) && (p == TP_LX || p == TP_LDEST) && lfo_aims(proj.trk[trk].par)) {
        int m = proj.trk[trk].par[TP_LDEST], x = proj.trk[trk].par[TP_LX];
        lfo_turn(proj.trk[trk].par, p, e, &m, &x);
        lfo_put(trk, m, x);
        if (p == TP_LX && seq.rec && playing() && !is_aux(sel_trk()))
            seq_rec_knob(&seq, trk, TP_LDEST, proj.trk[trk].par[TP_LDEST]);
    } else
        set_tp(trk, p, tp_turn(trk, p, k, e));
    if (seq.rec && playing() && !is_aux(sel_trk()) && !no_lock(proj.trk[trk].par, p))
        seq_rec_knob(&seq, trk, p, proj.trk[trk].par[p]);
}
/* ---------------------------------------------------------- the MOD track --- */
static void mod_edited(void)                     /* a lane's values or kind, the pattern's length or scale changed */
{
    seq.mod_edit = 1;                            /* (the engine plans the lanes again from where they are) */
    mark_dirty();
}
static void mod_set_shape(int l, int sh)         /* lane l (a pool index): its shape (LS_*) */
{
    static const char *const SAY[NLS] = {"STEP", "RAMP", "SLOW START", "SLOW END", "SMOOTH"};   /* (pages.c LANE_SHAPE_NAME) */
    char t[24];
    if (sh < 0 || sh >= NLS || lane_shape(&pats.lane[l]) == sh)
        return;
    undo_mod(lane_mod_pat(&pats.lane[l]), 1, UNDO_RUN_MS);   /* (ours, S22) */
    pats.lane[l].pat = (uint8_t)((pats.lane[l].pat & ~(LANE_GLIDE | LANE_SHAPE)) | lane_shape_bits(sh));
    mod_tgt_name(lane_mod_tgt(&pats.lane[l]), pats.lane[l].param, t);
    say(SAY[sh], t);
    mod_edited();
}
/* nudge one step st of MOD lane l by e (allocating its page lane if needed); 0 if pool full */
static int mod_step_nudge(int l, int st, int32_t e)
{
    const lane_t *L = &pats.lane[l];
    const int tg = lane_mod_tgt(L), p = L->param, hi = mod_hi(tg, p);
    const int j = mlpgw(l, st);
    int v;
    if (j < 0) {
        say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
        return 0;
    }
    v = pats.lane[j].val[LV(st)] == LOCK_NONE ? mod_val(tg, p) : pats.lane[j].val[LV(st)];
    pats.lane[j].val[LV(st)] = (uint8_t)clampi(v + (hi < 16 ? (e > 0 ? 1 : -1) : (int)e), mod_lo(tg, p), hi);
    return 1;
}
/* the MOD page's knobs: KNOB 1 the scene's MOD pattern, 2 its length, 3 its scale, 4 the lane's value on the step held
 * or last tapped (never the live knob: "we're just setting a value") */
static void mod_knob(int k, int32_t e)
{
    const int l = mod_lane_now(), pt = mod_pat_now();
    modpat_t *mp = &pats.mod[pt];
    if (ui.in.held) {                            /* a step held: KNOB 4 its value (none yet: from the knob's) */
        if (k != 3 || l < 0)
            return;
        undo_mod(pt, 1, UNDO_RUN_MS);            /* (ours, S22) */
        for (int i = 0; i < 16; i++)
            if ((ui.in.held >> i & 1u) && !mod_step_nudge(l, step_shown(i), e))
                break;
        ui.in.held_used = 1;
        mod_edited();
        return;
    }
    if (mod_none() && k)                         /* (the scene plays none: KNOB 1 picks one) */
        return;
    switch (k) {
    case 0: {                                    /* the scene's MOD pattern: none ("-"), P1..P8 (in at the bar) */
        int m = clampi(pats.scene_mod[cur_scene()] + (e > 0 ? 1 : -1), 0, NPATT);
        if (m == pats.scene_mod[cur_scene()])
            return;
        undo_mod(pt, 0, UNDO_RUN_MS);            /* (ours, S22: the scene's column, no lanes) */
        pats.scene_mod[cur_scene()] = (uint8_t)m;
        if (m)
            ui.mod_pat = (uint8_t)(m - 1);
        ui.mod_lane = 0;
        ui.in.bar = 0;
        break;
    }
    case 1:
        undo_mod(pt, 1, UNDO_RUN_MS);            /* (ours, S22) */
        md_len_set(mp, len_turn(md_len(mp), e, knob_raw));
        if (ui.in.bar * 16 >= md_len(mp))
            ui.in.bar = (uint8_t)((md_len(mp) - 1) / 16);
        seq.mod_edit = 1;
        break;
    case 2:
        undo_mod(pt, 1, UNDO_RUN_MS);            /* (ours, S22) */
        mp->scale = (uint8_t)clampi(mp->scale + (e > 0 ? 1 : -1), TS_1, NTS - 1);
        seq.mod_edit = 1;
        break;
    default: {                                   /* the lane's value on the step last tapped; REC while playing:
                                                  * the target's own knob, its moves written into the lane */
        lane_t *L;
        int tg, p, hi, n, st, at;
        uh_key_t ok;
        if (l < 0)
            return;
        if (!(seq.rec && playing())) {           /* (setting a value, not playing the parameter) */
            if ((st = mod_tap_step(l)) < 0) {
                say_no_bb(S_HOLD_A_STEP, S_OR_TAP_ONE_FIRST);
                return;
            }
            undo_mod(pt, 1, UNDO_RUN_MS);        /* (ours, S22) */
            if (mod_step_nudge(l, st, e))
                mod_edited();
            return;
        }
        L = &pats.lane[l];
        tg = lane_mod_tgt(L);
        p = L->param;
        hi = mod_hi(tg, p);
        {                                        /* (ours: the pattern and its step one moment's, as
                                                  * drawn_take's: the interrupt moves both) */
            uint32_t irq = plat_lock();
            at = seq.mod_pat == pt ? seq.mod_pos : NSTEP;
            plat_unlock(irq);
        }
        if (at < NSTEP && (!undo_rec_mod || undo_rec_mpat != pt)) {   /* (ours, S22) the take's stage, at its
                                                  * first move on this MOD pattern, before the knob's own: kept whole
                                                  * while it records (undo_close), so it holds every value the take
                                                  * writes there. Another pattern (a scene change mid-take), or after
                                                  * an undo or another edit's stage: a stage of its own, joined to the
                                                  * take's when that is the newest, as a pattern take's
                                                  * (undo_take_more) */
            if (undo_rec_mod && uh_peek(0, &ok) && ok.kind == U_MOD && ok.n && ok.pt == undo_rec_mpat)
                undo_join();
            undo_rec_own = 1;
            undo_mod(pt, 1, UNDO_REC_MS);
            undo_rec_own = 0;
            undo_take = 1;
            undo_rec_mod = 1;
            undo_rec_mpat = (uint8_t)pt;
        }
        n = seq_mod_value(&seq, tg, p);          /* (from the value playing: the knob takes over from there) */
        n = clampi((n >= 0 ? n : mod_val(tg, p)) + (hi < 16 ? (e > 0 ? 1 : -1) : (int)e), mod_lo(tg, p), hi);
        undo_rec_own = at < NSTEP;               /* (ours, S22: the knob's own stage, part of the take's move) */
        if (at < NSTEP && uh_peek(0, &ok) && ok.kind == U_MOD && ok.n && ok.pt == pt)   /* (ours, S22: the take's
                                                  * stage the newest, the knob's first stage joined to it, so one
                                                  * undo takes the take and the knob it moved; a stage of the knob's
                                                  * open already takes the move, undo_run) */
            undo_join();
        if (tg == MODT_MST)
            master_to(p, n);
        else
            set_tp(tg, p, n);
        undo_join_next = 0;                      /* (the knob at its end: no stage of its own, nothing to join) */
        undo_rec_own = 0;
        if (seq.rec && playing() && at < NSTEP && mlpgw(l, at) >= 0) {   /* REC: written as it turns */
            dirty_allow();                       /* (ours, S22: the take's stage, opened at its first move and kept
                                                  * whole, holds this write, as a pattern take's: seq.note_dirty) */
            pats.lane[mlpgw(l, at)].val[LV(at)] = (uint8_t)n;
            seq.mod_edit = 1;
        } else
            return;
        break;
    }
    }
    mark_dirty();
}
/* a step tapped: a value (the target's now), again: none */
static void mod_step_tap(int w)
{
    const int l = mod_lane_now(), st = ui.in.bar * 16 + w;
    char a[16], t[32];
    lane_t *L;
    if (l < 0) {
        say_no_bb(S_NO_LANE, S_PRESS_SEL_TO_ADD_ONE);
        return;
    }
    if (st >= md_len(&pats.mod[mod_pat_now()]))
        return;
    undo_mod(mod_pat_now(), 1, UNDO_RUN_MS);     /* (ours, S22) */
    L = &pats.lane[l];
    ui.mod_tap = (uint16_t)(st + 1);              /* (KNOB 4 sets its value from here: mod_knob) */
    ui.mod_tap_l = (uint8_t)(l + 1);
    num_s((uint32_t)st + 1u, bpe_cat(a, S_STEP_4));
    if (mval(l, st) != LOCK_NONE) {
        pats.lane[mlpg(l, st)].val[LV(st)] = LOCK_NONE;
        say_sb(a, S_VALUE_CLEARED);
    } else {
        knob_t kv0;
        const int j = mlpgw(l, st);
        if (j < 0) {
            say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
            return;
        }
        memset(&kv0, 0, sizeof kv0);
        pats.lane[j].val[LV(st)] = (uint8_t)mod_val(lane_mod_tgt(L), L->param);
        mod_knob_v(&kv0, lane_mod_tgt(L), L->param, pats.lane[j].val[LV(st)]);
        s_cat(bpe_cat(s_cat(t, kv0.name ? kv0.name : ""), S_LIT), kv0.val);
        say(a, t);
    }
    mod_edited();
}
static void mod_clear_held(void)                 /* SEL with steps held: their values gone */
{
    const int l = mod_lane_now();
    if (l < 0)
        return;
    undo_mod(mod_pat_now(), 1, UNDO_RUN_MS);     /* (ours, S22) */
    for (int i = 0; i < 16; i++)
        if (ui.in.held >> i & 1u)
            if (mlpg(l, step_shown(i)) >= 0)
                pats.lane[mlpg(l, step_shown(i))].val[LV(step_shown(i))] = LOCK_NONE;
    ui.in.held_used = 1;
    mod_edited();
    say_bb(S_CLEARED, S_STEP_VALUES);
}
static int mod_row_lane(void)                    /* the SEL list's row picked: which of the pattern's lanes */
{
    int i = 0;
    for (int r = 0; r < lst.sel; r++)
        i += lst.row[r].id == A_MOD_LANE;
    return i;
}
/* lane l (a pool index) to target (tg, p): its steps and values kept, clamped to the target's range; the old target
 * let go (its knob's value back). 0: the pattern has a lane on it already */
static int mod_retarget(int l, int tg, int p)
{
    char t[24];
    const int lo = mod_lo(tg, p), hi = mod_hi(tg, p), o = mod_lane_find(pats.lane, lane_mod_pat(&pats.lane[l]), tg, p);
    if (o >= 0 && o != l)                        /* (ours, S22: mod_lane_retarget's refusal, before the stage) */
        return 0;
    undo_mod(lane_mod_pat(&pats.lane[l]), 1, UNDO_RUN_MS);   /* (ours, S22) */
    if (mod_lane_retarget(pats.lane, l, tg, p) < 0)
        return 0;
    for (int q = 0; q < NQUART; q++) {           /* (every page's lane of it) */
        const int j = mlpg(l, q * PAGE_STEPS);
        for (int i = 0; j >= 0 && i < PAGE_STEPS; i++)
            if (pats.lane[j].val[i] != LOCK_NONE)
                pats.lane[j].val[i] = (uint8_t)clampi(pats.lane[j].val[i], lo, hi);
    }
    mod_edited();
    mod_tgt_name(tg, p, t);
    say_bs(S_TARGET, t);
    return 1;
}
/* target tg's first knob on its pages [from, from + np) (of pl) a lane can take that no lane of the pattern has: its
 * parameter, -1 none */
static int mod_free_knob(int tg, const uint8_t *pl, int from, int np)
{
    for (int q = from; q < from + np; q++)
        for (int k = 0; k < 4; k++) {
            const int p = mod_page_param(tg, pl[q], k);
            if (mod_target_ok(tg, p) && mod_lane_find(pats.lane, mod_pat_now(), tg, p) < 0)
                return p;
        }
    return -1;
}
/* the lane picked's TRACK, PAGE or KNOB (A_MOD_TTRK ..) moved d (+-1): the next track (its first page's first knob
 * free), page (its first knob free) or knob on the page there, skipping what has no knob a lane can take or a lane
 * already */
static void mod_retarget_step(int a, int d)
{
    const int l = mod_lane_now();
    uint8_t pl[24];
    int tg, pi = 0, pg, k, n, p = -1;
    if (l < 0)
        return;
    tg = lane_mod_tgt(&pats.lane[l]);
    k = mod_locate(tg, pats.lane[l].param, &pi, &pg);
    n = mod_pages(tg, pl);
    if (a == A_MOD_TTRK) {
        const int at = mod_tgt_place(tg);
        for (int j = 1; j < NTRK + 3 && p < 0; j++) {
            tg = mod_tgt_at((at + j * d + 2 * (NTRK + 3)) % (NTRK + 3));
            p = mod_free_knob(tg, pl, 0, mod_pages(tg, pl));
        }
    } else if (a == A_MOD_TPG) {
        for (int j = 1; j < n && p < 0; j++)
            p = mod_free_knob(tg, pl, (pi + j * d + 2 * n) % n, 1);
    } else if (k >= 0)
        for (int j = 1; j < 4 && p < 0; j++) {
            const int q = mod_page_param(tg, pl[pi], (k + j * d + 8) & 3);
            if (mod_target_ok(tg, q) && mod_lane_find(pats.lane, mod_pat_now(), tg, q) < 0)
                p = q;
        }
    if (p >= 0)
        mod_retarget(l, tg, p);
}
static void mod_select_lane(int l)               /* lane l (a pool index) the one picked */
{
    uint8_t ix[NMODL];
    const int n = mod_lanes_now(ix);
    for (int i = 0; i < n; i++)
        if (ix[i] == l)
            ui.mod_lane = (uint8_t)i;
}
/* a lane on the pattern edited for target (tg, p): ADD LANE's, or LEARN's; 1 = added */
static int mod_add(int tg, int p)
{
    uint8_t ix[NMODL];
    const int pt = mod_pat_now(), had = mod_lane_find(pats.lane, pt, tg, p) >= 0;
    int l;
    char t[24];
    if (!had && mod_lanes(pats.lane, pt, ix) >= NMODL) {   /* (ours, S22: mod_lane_add's two refusals, before the
                                                  * stage: -2, then the pool's -1) */
        say_no_bb(S_EIGHT_LANES, S_A_PATTERN_S_MOST);   /* (ours: upstream's "the most per pattern" is wider than our header) */
        return 0;
    }
    if (!had && lane_count(pats.lane) >= NLANE) {
        say_no_bb(S_LANES_FULL, S_96_LOCKS_AND_LANES);   /* (ours: upstream's "... at most" is wider than our header) */
        return 0;
    }
    undo_mod(pt, 1, UNDO_RUN_MS);                /* (ours, S22) */
    l = mod_lane_add(pats.lane, pt, tg, p, LS_SMOOTH);   /* (a new lane: smooth) */
    if (l < 0)
        return 0;
    mod_select_lane(l);
    mod_tgt_name(tg, p, t);
    say_bs(S_LANE_ADDED, t);
    mark_dirty();
    return 1;
}
/* (ours, S22) 1: learned, its stage open, which the knob's own joins */
static int mod_learned(int tg, int p)            /* LEARN armed, a knob turned by hand: its target a lane (or the lane
                                                  * picked's), the MOD page */
{
    const int re = ui.mod_learn == 2, l = mod_lane_now();
    ui.mod_learn = 0;
    if (!mod_target_ok(tg, p))
        return 0;
    if (re ? l >= 0 && (mod_retarget(l, tg, p) || (say_no_bb(S_ALREADY_A_LANE, S_ON_THAT_KNOB), 0)) : mod_add(tg, p)) {   /* (back to the Lanes page, the lane picked) */
        uint8_t keep = ui.mod_lane;
        track_select(AUX_MOD);
        if (ui.page != P_MOD)                    /* (ours, beside #54) the page it was turned on, which ALGORITHM past the
                                                  * MOD track comes back to: a GLO page records nothing in track_select,
                                                  * and this jump to the Lanes page would leave the last page there */
            ui.mod_from = ui.page;
        ui.page = P_MOD;
        ui.in.held = 0;
        ui.mod_lane = keep;
        return 1;
    }
    return 0;
}
static void knob(int k, int32_t e)               /* a knob turned by hand: what it changes goes out as its CC */
{
    uint8_t was = cc_hand;
    int tg, p = seq.mod_own && !home_held() && !(ui.btn >> B_SEL & 1u) ? knob_target(k, &tg) : -1, v;
    if (p >= 0 && (v = seq_mod_value(&seq, tg, p)) >= 0) {   /* a MOD lane holds it: the knob takes over from the
                                                  * value playing (its own value, turned, what MOD gives back to) */
        take_tg = (int16_t)tg;                   /* (ours, S22: the stage set_tp / master_to opens copies the knob's
                                                  * own, take_stage) */
        take_p = (uint16_t)p;
        take_own = (uint8_t)mod_val(tg, p);
        if (tg == MODT_MST)
            proj.master[p % NMS] = (uint8_t)v;
        else
            proj.trk[tg % NALLTRK].par[p % NTP] = (uint8_t)v;
    }
    cc_hand = 1;
    knob_do(k, e);
    cc_hand = was;
    if (take_tg >= 0) {                          /* (ours, S22) the turn wrote nothing (at its end, or LEARN
                                                  * refused it): the knob's own back, nothing left unstaged */
        if (mod_val(take_tg, take_p) == v) {
            if (take_tg == MODT_MST)
                proj.master[take_p % NMS] = take_own;
            else
                proj.trk[take_tg % NALLTRK].par[take_p % NTP] = take_own;
        }
        take_tg = -1;
    }
}
/* PRESETS, page by page (PAGES' preset; a page without: presets' own, below) */
static void kit_step(int trk, int d);
static void arrange_preset(int d) { scene_go(scene_next(d), scene_when()); }
static void song_preset(int d) { song_knob(0, d); }
static void band_next(int d)                     /* Band: the list's sound d on, loaded at once */
{
    const int trk = band_trk();
    int n, i = -1, at, left, from;
    int16_t row[BAND_ROWS];
    if (is_drum(trk)) {
        kit_step(trk, d);
        return;
    }
    at = band_at(&n);
    if (!n) {
        say_no_bb(S_NO_PRESETS, is_midi(trk) ? S_ON_A_MIDI_TRACK : BPE_NULL);
        return;
    }
    for (left = n, from = at; left; left--) {    /* (a user preset the flash does not give back: past it. The one it
                                                  * was on is tried only when no other is left, which is after a step of
                                                  * 1 or a list of one: a longer step goes past it on the way and ends
                                                  * short of where it began) */
        at = list_step(at, d, n);
        band_rows(row, at, n);
        i = row[BAND_ROWS / 2];
        if ((at != from || left == 1) && preset_apply(trk, i))
            break;
        d = d < 0 ? -1 : 1;
    }
    if (undo_browse != BR_LOAD)                  /* (none read, or xl_stage refused it: the place stays) */
        return;
    preset_picked(i);
    ui.preset_own = 1;
    band_picked[trk] = ui.band_role;
    preset_say_at(i, ui.band_role - 1, at, n);
}
static void band_preset(int d)                   /* a turn of a browse (undo_browse); while a take records, an ordinary
                                                  * stage, the take's never closed here */
{
    const int live = rec_live();
    if (!live && !undo_browse)
        undo_aside();                            /* (its first: an edit's stage still open is not the browse's) */
    undo_browse |= BR_TURN;
    band_next(d);
    if (undo_browse != BR_LOAD) {                /* (nothing loaded: as it was) */
        undo_browse &= BR_TOP;
        return;
    }
    undo_browse = !live;
    if (!live) {                                 /* (closed now; round to the sound it started from, or one the same, it is
                                                  * still the browse's step: its undo never takes an older one) */
        uh_keep = 1;
        undo_aside();
        uh_keep = 0;
    }
}
static int held_sounds(int trk, int d)           /* a kit's steps selected: their sounds in turn (the knobs reach
                                                  * the one shown); 0: none with a sound */
{
    uint32_t m = is_drum(trk) && ed_steps() ? kit_mask(pst(tpat(trk), step_shown(ed_first()))) : 0;
    int n = ui.in.dsound % NDRUM;
    if (!m)
        return 0;
    do
        n = (n + d + NDRUM) % NDRUM;
    while (!(m >> n & 1u));
    dsound_show(n);
    ui.in.held_used = 1;
    say_bs(S_SOUND, DL_SOUND_NAME[ui.in.dsound]);
    return 1;
}
static void steps_preset(int d)                  /* Steps and Bar */
{
    int trk = sel_trk();
    if (held_sounds(trk, d))
        ;
    else if ((ui.btn >> B_SEQ & 1u) && is_drum(trk))   /* SEQ held: the track's sound, a kit's the next kit */
        kit_step(trk, d);
    else if ((ui.btn >> B_SEQ & 1u) && !is_aux(trk))   /* SEQ held (the keys a keyboard): the track's sound */
        preset_step(trk, d);
    else if (pat_none(trk))                      /* (ours) out of "-" as KNOB 1: P1 */
        pattern_step(trk, d > 0 ? 1 : -1);
    else if (is_seqt(trk))                       /* (a kit's too: the black keys pick its sound) */
        pattern_pick(trk, cur_pat(trk) + d);
}
static void no_preset(int d) { (void)d; }
static void mod_preset(int d)                    /* the MOD page: the lane picked, its next shape (round: step, ramp,
                                                  * slow start, slow end, smooth) */
{
    const int l = mod_lane_now();
    if (l < 0)
        say_no_bb(S_NO_LANE, mod_none() ? S_TURN_KNOB_1_FOR_A_PATTERN : S_PRESS_SEL_TO_ADD_ONE);
    else
        mod_set_shape(l, (lane_shape(&pats.lane[l]) + (d < 0 ? NLS - 1 : 1)) % NLS);
}
static void no_knob(int k, int32_t e) { (void)k; (void)e; }   /* (Debug: readings only, nothing to turn) */
static void filter_preset(int d)                 /* the filter type (a kit: the key's; Kit filter: the bus on / off) */
{
    int trk = sel_trk();
    if (!is_aux(trk)) {
        const uint8_t *par = proj.trk[trk].par;
        int q = ftype_param(trk, ui.page), n = tp_info_par(q, par)->hi + 1;
        if (is_drum(trk) && q == TP_FTYPE) {
            set_tp(trk, TP_FTYPE, par[TP_FTYPE] == FT_DYNAMIC ? FT_LP24 : FT_DYNAMIC);
            say_bb(S_KIT_FILTER, par[TP_FTYPE] == FT_DYNAMIC ? S_ON : S_OFF);
            return;
        }
        set_tp(trk, q, (par[q] + d + n) % n);
        say_bs(S_FILTER, tp_info_par(q, par)->names[par[q] % n]);
    }
}
static void presets(int32_t e)
{
    int trk = sel_trk(), d = e > 0 ? 1 : -1;
    if (ui.ask)
        return;                              /* (a question is up: PRESETS must not run the row under it) */
    if (lst.open)                                /* a list: SEL runs a row, never a turn (one click of PRESETS ran
                                                  * COPY TO EMPTY; LOOM f0d4e8d) */
        return;
    if (kit_none_held()) {                       /* (ours, R12) "-": a held key's sounds are no step's */
        say_nopat();
        return;
    }
    if (kit_step_keys() && ed_steps()) {   /* a kit's sound pages, a step held: its sounds, as on
                                                             * Steps (none: nothing) */
        held_sounds(trk, d);
        return;
    }
    if (PAGES[ui.page].preset) {
        PAGES[ui.page].preset(d);
        return;
    }
    if (is_fx(trk))                              /* an effect track selected: its slot's effect */
        slot_effect(fx_pg(trk), d);
    else if (is_drum(trk) && ui.page >= P_ENGINE && ui.page <= P_PLAYERS3)   /* a kit's sound pages: the next kit, as
                                                                              * another engine's next preset; the black
                                                                              * keys pick the key */
        kit_step(trk, d);
    else if (!is_aux(trk) && ui.page >= P_ENGINE && ui.page <= P_PLAYERS3)
        preset_step(trk, d);
}

/* the pages' own parts (pages.c ui_page_t): what the knobs show beside what they turn, and PRESETS; a null part: the
 * shared code */
static const ui_page_t PAGES[NPAGES] = {
    [P_ARRANGE] = {arrange_knobs, arrange_knob, arrange_preset},
    [P_SONG] = {song_knobs, song_knob, song_preset},
    [P_BAND] = {band_knobs, band_knob, band_preset},
    [P_STEPS] = {steps_knobs, steps_knob, steps_preset},
    [P_BAR] = {bar_knobs, bar_knob, steps_preset},
    [P_EUC] = {eu_knobs, eu_knob, steps_preset},
    [P_FILTER] = {0, 0, filter_preset},
    [P_KITF] = {0, 0, filter_preset},
    [P_CHARACTER] = {slot_knobs_pg, slot_knob, slot_preset},
    [P_INSERT2] = {slot_knobs_pg, slot_knob, slot_preset},
    [P_FX1] = {slot_knobs_pg, slot_knob, slot_preset},
    [P_FX2] = {slot_knobs_pg, slot_knob, slot_preset},
    [P_THROWS] = {throws_knobs, throws_knob, no_preset},
    [P_WEAVE] = {weave_knobs, weave_knob, no_preset},
    [P_MIX] = {0, 0, track_step},
    [P_MASTER] = {master_knobs, master_knob, 0},
    [P_MASTER2] = {slot_knobs_pg, slot_knob, slot_preset},
    [P_MFILT] = {master_knobs, master_knob, 0},
    [P_MASTER3] = {master_knobs, master_knob, 0},
    [P_GLFO] = {glfo_knobs, glfo_knob, 0},
    [P_SETUP] = {setup_knobs, setup_knob, 0},
    [P_STATUS] = {debug_knobs, no_knob, 0},
    [P_MOD] = {mod_knobs, mod_knob, mod_preset},
};

/* ------------------------------------------------------------- lists --- */
static void ask(const char *q, void (*yes)(void))
{
    uint32_t i;
    for (i = 0; i < sizeof ui.ask_q - 1u && q[i]; i++)
        ui.ask_q[i] = q[i];
    ui.ask_q[i] = 0;
    ui.ask = 1;
    ui.ask_yes = yes;
    ui.ask_no = 0;
    ui.msg_until = plat_ms();
}
/* The answer: yes runs the operation where the list still is (never closing it first: a refusal keeps the rows it was
 * picked from), then leaves the list as that result and the row it came from say. No only takes the question away: the
 * list keeps its device, its slot and its row, which is found again by what it is (a scan moved the rows under it) */
static void ask_end(int yes)
{
    void (*f)(void) = ui.ask_yes, (*n)(void) = ui.ask_no;
    const int a = pend_act, from_list = pend_list;
    ui.ask = 0;
    ui.ask_yes = 0;
    ui.ask_no = 0;
    pend_list = 0;
    if (!yes) {
        if (from_list && lst.open && !list_refind(LK_ACTION, (uint8_t)a))
            list_refind(LK_PICK, (uint8_t)a);   /* (a question over a chosen row: FORGET, a project's slot) */
        if (n)
            n();
        return;
    }
    if (!f)
        return;
    act_res = 0;
    f();
    if (from_list && act_res == 0)
        list_done(a);
}
static void ask_b(uint16_t off, void (*yes)(void))
{
    char q[BPE_STR_MAX + 1];
    ask(bpe_str(off, q), yes);
}
static void ask_num(uint16_t pre_off, int n, void (*yes)(void))
{
    char q[32];
    num_s((uint32_t)n, bpe_cat(q, pre_off));
    bpe_cat(q + s_len(q), S_LIT_8);
    ask(q, yes);
}
/* Each list opens on the row used last, until the FM-1 is switched off: a button's own list (page_group; Band's apart
 * from Arrange's and Song's, so a project row used there is never what SEL twice on Band runs), a
 * submenu (SM_*, SM_PAGE + pg), a Bluetooth device list (audio, MIDI); the steps' own list keeps held_act below. A
 * row is found again by what it is (rows come and go: PASTE after a COPY, a device forgotten), and a row gone leaves
 * the list's first row picked */
#define LK_SUB NPAGE_BTN
#define LK_BT (LK_SUB + SM_LFOT + NPAGES)
#define LK_BAND (LK_BT + 2)
#define NLIST_MEM (LK_BAND + 1)
static struct { list_nm_t u; uint8_t kind, id, ok, bpe; } lst_mem[NLIST_MEM];
static char bt_mem_nm[2][sizeof bt_nm[0]];       /* the Bluetooth lists' remembered device rows (bt_nm is rebuilt) */
static uint8_t held_act;                          /* a held step's list: the action run last (not a REMOVE row: those
                                                   * name the step's own notes); 0: none yet */
static const char *list_sec;                    /* the reader: the section it named last (said again on entering
                                                 * another) */
static int list_key(void)                         /* -1: the steps' own list (held_act keeps its action) */
{
    if (lst.bt)
        return LK_BT + (int)lst.bt - 1;
    if (lst.step)
        return -1;
    if (lst.sub)
        return LK_SUB + (lst.sub >= SM_PAGE ? (int)lst.sub - SM_PAGE + SM_LFOT : (int)lst.sub - 1);
    return ui.page == P_BAND ? LK_BAND : page_group(ui.page);
}
/* the remembered row is the same row: its kind and id, and its label where rows share an id (a device, a lane, a
 * pick) - an action whose label changes with its state instead goes by kind and id (PROJ n (OPEN), CLEAR <sound>) */
static int list_mem_same(int r, int k)
{
    if (lst.row[r].kind != lst_mem[k].kind || lst.row[r].id != lst_mem[k].id)
        return 0;
    if (lst.row[r].kind == LK_ACTION &&
        ((lst_mem[k].id >= A_PROJ1 && lst_mem[k].id <= A_PROJ_LAST) || lst_mem[k].id == A_CLEAR_SOUND))
        return 1;
    return lst.row[r].bpe == lst_mem[k].bpe &&
           (lst.row[r].bpe ? lst.row[r].u.off == lst_mem[k].u.off
                           : (lst.row[r].u.name == lst_mem[k].u.name || s_eq(lst.row[r].u.name, lst_mem[k].u.name)));
}
static int list_mem_find(int k)
{
    if (k < 0 || !lst_mem[k].ok)
        return -1;
    for (int r = 0; r < lst.n; r++)
        if (list_mem_same(r, k))
            return r;
    return -1;
}
static void list_mark(void)
{
    int k = list_key();
    if (k < 0 || !lst.n)
        return;
    {
        const int r = lst.sel;
        if (lst.bt && lst.row[r].kind == LK_ACTION && lst.row[r].id == A_BT_DEV) {   /* (the device's name alone
                                                  * says which row: keep a copy, bt_nm is rebuilt by the scan) */
            char *dst = bt_mem_nm[lst.bt - 1];
            int i;
            for (i = 0; lst.row[r].u.name[i] && i < (int)sizeof bt_mem_nm[0] - 1; i++)
                dst[i] = lst.row[r].u.name[i];
            dst[i] = 0;
            lst_mem[k].u.name = dst;
            lst_mem[k].bpe = 0;
        } else {
            lst_mem[k].u = lst.row[r].u;
            lst_mem[k].bpe = lst.row[r].bpe;
        }
        lst_mem[k].kind = lst.row[r].kind;
        lst_mem[k].id = lst.row[r].id;
        lst_mem[k].ok = 1;
    }
}
static int list_pickable(int r) { return lst.row[r].kind != LK_NOTE && lst.row[r].kind != LK_HEAD; }
static void list_first(void)                      /* the first row that can be picked */
{
    for (int r = 0; r < lst.n; r++)
        if (list_pickable(r)) {
            lst.sel = (uint8_t)r;
            return;
        }
}
static void list_enter(int sm)                    /* SEL on a submenu's row: it opens on the row it had, else the first */
{
    int r;
    if (sm == SM_PAGE + P_BAND && ui.page != P_BAND)   /* (Band's knobs, from Arrange's or Song's list: an arrival) */
        band_pick();
    lst.sub = (uint8_t)sm;
    lst.step = 0;                                 /* (a submenu is the page's, never the steps' own list) */
    lst.sel = lst.top = 0;
    list_sec = 0;
    list_build();
    r = list_mem_find(list_key());
    if (r >= 0)
        lst.sel = (uint8_t)r;
    else
        list_first();
    list_scroll(1);
}
/* HOME in a list: up one (a device list to BLUETOOTH, a submenu to the list it came from, on its row); at the top,
 * the list closes (LOOM 8965f3a1) */
static void list_back(void)
{
    const int bt_was = lst.bt, sub_was = lst.sub;
    lst.hold = 0;                                /* (a row held in a device list is that list's) */
    if (bt_was)
        lst.bt = 0;
    else if (sub_was)
        lst.sub = (uint8_t)sm_parent(sub_was);
    else {
        list_end();
        return;
    }
    lst.sel = lst.top = 0;
    list_sec = 0;
    list_build();
    list_first();
    for (int r = 0; r < lst.n; r++)
        if (bt_was ? lst.row[r].kind == LK_ACTION && lst.row[r].id == (bt_was == 1 ? A_BT_ADEV : A_BT_DEVICE)
                   : sub_was == SM_LFOT ? lst.row[r].kind == LK_KNOB && lst.row[r].id == (P_LFO << 2 | 3)
                                        : lst.row[r].kind == LK_MENU && lst.row[r].id == sub_was) {
            lst.sel = (uint8_t)r;
            break;
        }
    list_scroll(1);
}
/* A completed row's exit: up one list (HOME's own step, and at the top the list closes). The project's three rows are
 * the exception: once the project is in place they close every level, keeping the page they were opened from (a
 * track page the loaded project has not moves in after_load). A list that a change of context closed while the
 * operation ran is left alone: the page it was on is already the one to stay */
static void list_done(int a)
{
    if (!lst.open)
        return;
    if (!(a >= A_PROJ1 && a <= A_PROJ_LAST) && a != A_SAVE_TO && a != A_NEW_PROJ) {
        list_back();
        return;
    }
    list_end();
}
static void list_open(void)
{
    int a = -1, k;
    if (((steps_page(ui.page) || ui.page == P_EUC) && pat_none(sel_trk())) || kit_none_held()) {   /* (ours) "-": no
                                                  * pattern for the steps' list to act on (Steps, Feel, Euclid; a kit's
                                                  * sound pages' held key, R12) */
        say_nopat();
        return;
    }
    met_from = 0xFF;
    lst.open = 1;
    ui.sig[1] = 0;                               /* the list replaces the previous page completely */
    lst.bt = 0;
    lst.sub = SM_TOP;
    lst.n = 0;                                   /* (no row of the list before: nothing to keep picked) */
    lst.sel = lst.top = 0;
    list_sec = 0;
    ui.pick_engine = proj.trk[sel_trk()].par[TP_ENGINE] % NENGINE;
    if (ui.page <= P_BAND && proj_slot < NPROJ)      /* (HOME's pages) SAVE TO starts on the slot open */
        ui.pick_save = proj_slot;
    lst.step = (uint8_t)step_list_now();         /* (what this list is recorded as: a take or a moved context that ends
                                                  * the step editor closes only that, not the page's own list) */
    list_build();
    if (!lst.n) {
        list_end();
        say_no_bb(S_LIST, S_NOTHING_HERE);
        return;
    }
    if (lst.step && !ui.in.sel) {                /* the list alone owns these steps: taken once, as an editor's are, and
                                                  * a copy a tap armed before is not what its keys write */
        sel_capture();
        ui.in.tap_copy = 0;
    }
    k = list_key();
    if (k >= 0 && lst_mem[k].ok && lst_mem[k].id != A_EFFECT)   /* the row used last (a slot's effects: the one in
                                                  * use, below) */
        a = list_mem_find(k);
    if (k < 0 && !lst.bt && held_act)            /* a held step's list: the action used last (CLEAR STEP, ...) */
        for (int r = 0; r < lst.n && a < 0; r++)
            if (lst.row[r].kind == LK_ACTION && lst.row[r].id == held_act)
                a = r;
    for (int r = 0; r < lst.n && a < 0; r++)     /* a slot's list starts on the effect in use */
        if (lst.row[r].kind == LK_ACTION && lst.row[r].id == A_EFFECT && s_eq(lst.row[r].val, "in use"))
            a = r;
    if (a < 0)                                   /* or the first row (the actions first, the knobs after) */
        list_first();
    else
        lst.sel = (uint8_t)a;
    list_scroll(1);
}
static void list_move(int d)
{
    int s, t, dir = d > 0 ? 1 : -1;
    lst.hold = 0;                                /* (the player moved: the row picked is the one turned to) */
    list_build();
    if (!lst.n)
        return;
    s = lst.sel;                                 /* (a step's list may have moved the pick to the row it names) */
    t = clampi(s + d, 0, lst.n - 1);
    while (t > 0 && t < lst.n - 1 && !list_pickable(t))   /* (a section's name, a Bluetooth list's first line: never
                                                         * picked) */
        t += dir;
    if (!list_pickable(t))
        t = s < lst.n ? s : lst.n - 1;
    for (int r = 0; r < lst.n && !list_pickable(t); r++)
        if (list_pickable(r))
            t = r;
    lst.sel = (uint8_t)t;
    list_scroll(0);
    list_mark();
}
static void list_follow_effect(void)             /* a slot's picker: the cursor to the effect the step applied, as
                                                  * list_open starts it -- the row under it and the effect in use agree,
                                                  * so SEL cannot replace the choice just auditioned */
{
    list_build();
    for (int r = 0; r < lst.n; r++)
        if (lst.row[r].kind == LK_ACTION && lst.row[r].id == A_EFFECT && s_eq(lst.row[r].val, "in use")) {
            lst.sel = (uint8_t)r;
            list_scroll(0);
            list_mark();
            return;
        }
}
static int list_follow_trk(void)
{
    char nb[BPE_STR_MAX + 1];
    const char *nm = row_name(lst.sel, nb);
    if (nm[0] == 'T' && nm[1] >= '1' && nm[1] <= '8' && nm[2] == ' ')
        return nm[1] - '1';
    return sel_trk();
}
/* HOME + ALGORITHM on a SEL list row that holds a sound's or the master's value: its default, as a knob's (#99).
 * 0: not such a row (a choice, a setting: it turns as without HOME) */
static int list_reset(int id)
{
    int t = sel_trk(), q;
    switch (id) {
    case A_PLAYMODE: q = TP_DRUM(ui.in.dsound % DL_NSOUND, DP_MODE); break;   /* (a kit's alone here) */
    case A_FTYPE: q = is_drum(t) ? TP_DRUM(ui.in.dsound % DL_NSOUND, DP_FTYPE) : ftype_param(t, ui.page); break;
    case A_ME_TGT1: case A_ME_SUS1: case A_ME_LOOP1: case A_ME_TGT2: case A_ME_SUS2: case A_ME_LOOP2:
        q = TP_ME((id - A_ME_TGT1) / 3, ME_ROW[(id - A_ME_TGT1) % 3]);
        break;
    case A_FX_HP: case A_FX_LP: case A_FX_SEND: {
        static const uint8_t FXQ[3] = {TP_FENV, TP_CUT, TP_SEND2};
        t = list_slot_pg() == P_FX2 ? AUX_FX2 : AUX_FX1;
        q = FXQ[id - A_FX_HP];
        break;
    }
    case A_KNOTE: q = TP_KNOTE; break;
    case A_MIDI_CC: {
        char nb[BPE_STR_MAX + 1];
        q = midi_cc_par((row_name(lst.sel, nb)[5] - '1') & 7);
        break;
    }
    case A_FOLLOW: t = list_follow_trk(); q = TP_BRAIN; break;
    case A_PUMP_BY: case A_PUMP_REL: case A_PUMP_ACC: case A_LEVEL: {
        static const uint8_t MID[4] = {MS_PUMP_BY, MS_PUMP_REL, MS_PUMP_ACC, MS_LEVEL};
        master_to(MID[id - A_PUMP_BY], project_master_def(MID[id - A_PUMP_BY]));
        return 1;
    }
    default: return 0;
    }
    set_tp(t, q, tp_info_par(q, proj.trk[t].par)->def);
    return 1;
}
static void list_change_do(int32_t e)
{
    int d = e > 0 ? 1 : -1, id;
    list_build();
    if (!lst.n || lst.row[lst.sel].off)          /* (a row not usable now: nothing to change) */
        return;
    id = lst.row[lst.sel].id;
    if (lst.row[lst.sel].kind == LK_KNOB) {
        uint8_t keep = ui.page;
        ui.page = (uint8_t)(id >> 2);
        if (home_held()) {                        /* HOME held: its default, as on the page's own knobs (#99) */
            ui.btn_used |= 1u << B_HOME;
            if (knob_reset(id & 3)) {
                ui.page = keep;
                ui.touched = -1;
                return;
            }
        }
        knob(id & 3, e);
        ui.page = keep;
        ui.touched = -1;
        return;
    }
    /* (a slot's effect rows are actions -- SEL picks, the "no memory" value dims -- but their value is the effect in
     * use, and ALGORITHM steps it as it did before the list held the catalog: the one branch whose action is a
     * choice) */
    if (lst.row[lst.sel].kind != LK_PICK && !(lst.row[lst.sel].kind == LK_ACTION && id == A_EFFECT && lst.sub != SM_LFOT))
        return;
    if (home_held()) {                            /* HOME held: a value's default (#99) */
        ui.btn_used |= 1u << B_HOME;
        if (list_reset(id))
            return;
    }
    for (uint32_t i = 0; i < sizeof BIT_SET / sizeof BIT_SET[0]; i++)
        if (BIT_SET[i].id == id) {
            const bit_set_t *b = &BIT_SET[i];
            if ((d > 0) ^ b->inv)
                proj.rsv[b->rsv] |= b->bit;
            else
                proj.rsv[b->rsv] &= (uint8_t)~b->bit;
            if (id == A_LOOP_FREE)
                seq.loop_free = (uint8_t)((proj.rsv[2] & LOOP_FREE) != 0);
            mark_setting();
            if (id == A_AUTOSAVE && !playing() && proj_slot < NPROJ)
                save_project(proj_slot);
            return;
        }
    if (id == A_SCENE_AT) {
        const int k = clampi(scene_at() + d, 0, 3);
        proj_flag(SCENES_AT_END, k > 1);
        proj.rsv[3] = (uint8_t)((proj.rsv[3] & ~SCENES_AT_BARS) | (k == 1 || k == 2 ? SCENES_AT_BARS : 0u));
        mark_setting();
        return;
    }
    {   /* simple uint8_t wrap/clamp pickers (flags: bit 0 = wrap, bit 2 = mod n first) */
        static const struct { uint8_t *p; uint8_t id, n, flags; } UPICK[] = {
            {&ui.pick_clear,  A_CLEAR,       3,             4},
            {&ui.pick_paste,  A_PASTE,       2,             0},
            {&ui.pick_slot,   A_SAVE_PRESET, NUSER_PRESETS, 1},
            {&ui.pick_kslot,  A_SAVE_KIT,    NUSER_KITS,    1},
            {&ui.pick_save,   A_SAVE_TO,     NPROJ,         1},
        };
        for (uint32_t i = 0; i < sizeof UPICK / sizeof UPICK[0]; i++)
            if (UPICK[i].id == id) {
                const uint8_t n = UPICK[i].n, fl = UPICK[i].flags;
                int v = *UPICK[i].p;
                if (fl & 4)
                    v = v < n ? v : (id == A_CLEAR ? v % n : 0);
                v = fl & 1 ? (v + d + n) % n : clampi(v + d, 0, n - 1);
                *UPICK[i].p = (uint8_t)v;
                return;
            }
    }
    switch (id) {
    case A_ENGINE: ui.pick_engine = (uint8_t)engine_next(ui.pick_engine, d); break;
    case A_KEEP: {
        const int m = 1 << band_trk();
        band_keep = (uint8_t)(d > 0 ? band_keep | m : band_keep & ~m);
        break;
    }
    case A_ROTATE: case A_SHIFT: {               /* how far: never 0 (left / down past 1 goes to -1) */
        int8_t *v = id == A_ROTATE ? &ui.pick_rot : &ui.pick_shift;
        int m = id == A_ROTATE ? 16 : 24, n = pick_amount(*v) + d;
        if (n == 0)
            n = d;
        *v = (int8_t)clampi(n, -m, m);
        break;
    }
    case A_MOD_KIND: {                           /* the lane picked: its shape, the next (right) or the one before
                                                  * (left), stopping at the ends */
        const int l = mod_lane_now();
        if (l >= 0)
            mod_set_shape(l, clampi(lane_shape(&pats.lane[l]) + (d > 0 ? 1 : -1), 0, NLS - 1));
        break;
    }
    case A_MOD_TTRK: case A_MOD_TPG: case A_MOD_TKNOB:   /* the lane picked to another target */
        mod_retarget_step(id, d > 0 ? 1 : -1);
        break;
    case A_MOD_TRK: case A_MOD_PG: {              /* another track (its first page), another page: its first knob a
                                                  * lane can take */
        uint8_t pl[24];
        int n, pg;
        if (id == A_MOD_TRK) {
            ui.mpick_t = (uint8_t)((ui.mpick_t + d + NTRK + 3) % (NTRK + 3));
            ui.mpick_p = 0;
        } else if ((n = mod_pages(mod_pick_tgt(), pl)) > 0)
            ui.mpick_p = (uint8_t)((ui.mpick_p % n + d + n) % n);
        for (ui.mpick_k = 0; ui.mpick_k < 3 && mod_pick_param(&pg) < 0; ui.mpick_k++)
            ;
        break;
    }
    case A_MOD_KNOB: {                           /* the page's next knob a lane can take */
        int pg;
        for (int i = 0; i < 4; i++) {
            ui.mpick_k = (uint8_t)((ui.mpick_k + d + 4) & 3);
            if (mod_pick_param(&pg) >= 0)
                break;
        }
        break;
    }
    case A_EFFECT:                               /* (the catalog's next effect the place can hold, as PRESETS steps) */
        slot_effect(list_slot_pg(), d);
        list_follow_effect();
        break;
    case A_ME_TGT1: case A_ME_SUS1: case A_ME_LOOP1: case A_ME_TGT2: case A_ME_SUS2: case A_ME_LOOP2: {
        const int mi = id - A_ME_TGT1, t = sel_trk(), q = TP_ME(mi / 3, ME_ROW[mi % 3]);
        const uint8_t *par = proj.trk[t].par;
        int v = par[q];
        if (mi % 3 == 1)                         /* SUSTAIN: as a knob */
            v += (int)accel(EN_ALGO, e);
        else if (mi % 3 == 2)                    /* LOOP: on, off */
            v = d > 0;
        else                                     /* TARGET: the next the engine has (off at either end) */
            do
                v = clampi(v + d, 0, menv_targets());
            while (v && v < menv_targets() && !menv_target_ok(par, v - 1));
        if (mi % 3 == 0 && v && !menv_target_ok(par, v - 1))
            v = par[q];                          /* (none further that way) */
        set_tp(t, q, v);
        break;
    }
    case A_SLOT_X1: case A_SLOT_X2: case A_SLOT_X3: case A_SLOT_X4:   /* a slot's SEL extras */
        slot_turn(list_slot_pg(), SL_X1 + id - A_SLOT_X1, accel(EN_ALGO, e));
        break;
    case A_PRESET: ui.pick_preset = (uint16_t)preset_turn(ui.pick_preset, d); break;
    case A_KIT: {                                /* the kits, custom first when edited; heard when the knob rests (#78) */
        const int t = sel_trk();
        if (!kaud.on && !kaud.soon) {
            kaud.from = ui.pick_kit;
            kaud.cust = (uint8_t)(is_drum(t) && kit_stored(t) >= NKITS);
        }
        {
            const int n = NKITS + kaud.cust, v = ui.pick_kit < n ? ui.pick_kit : 0;
            ui.pick_kit = (uint8_t)((v + d + n) % n);
        }
        if (is_drum(t) && audition()) {
            kaud.soon = 1;
            kaud.t = plat_ms();
        }
        break;
    }
    case A_USB_AUDIO: {                          /* the level row of the destination AUDIO TO shows */
        const int to = audio_to_shown();
        if (!d)
            break;
        if (to == AT_USB) {                      /* (0 follows volume, 1 full level) */
            if (proj.usb_full != (uint8_t)(d > 0)) {
                proj.usb_full = (uint8_t)(d > 0);
                mark_setting();
            }
        } else if (to == AT_BT) {                /* (BT_FOLLOW: down is follows volume, up is full level) */
            if ((proj.rsv[3] & BT_FOLLOW) != (d < 0 ? BT_FOLLOW : 0u)) {
                proj.rsv[3] = (uint8_t)(d < 0 ? proj.rsv[3] | BT_FOLLOW : proj.rsv[3] & ~BT_FOLLOW);
                mark_setting();
            }
        }
        break;
    }
    case A_BT_MIDI:
        if (bt.midi != (uint8_t)(d > 0))
            bt_midi_set(d > 0);
        break;
    case A_BT_FORGET: {
        int n = 0;
        while (n < 4 && BTA(known)(n, 0))
            n++;
        ui.pick_bt = (uint8_t)(n ? (ui.pick_bt + d + n) % n : 0);
        break;
    }
    case A_USB_HOST:                             /* USB PORT: the FM-1's setting, saved (every start the computer's
                                                  * first all the same: app.c usb_host_poll) */
        if (!(proj.rsv[9] & USB_HOST_ON) == (d > 0)) {   /* (as it is: no flash write) */
            proj.rsv[9] ^= USB_HOST_ON;
            port_saved();
        }
        app_usb_port();                          /* (always: a computer may have kept a saved host a device) */
        break;
    case A_METER: {                              /* TIME SIGNATURE: the patterns of whole bars with it, each from its
                                                  * length as the list opened (one passed on the way changes nothing) */
        const int to = clampi(meter_of(pats.song.meter) + d, 0, NMETER - 1);
        undo_meter();                            /* (ours: the lengths exact both ways, not re-fitted) */
        if (met_from == 0xFF) {
            met_from = pats.song.meter;
            lens_get(&pats, &met_lens);
        }
        meter_fit(&pats, &met_lens, met_from, to, 1);
        __asm__ volatile("" ::: "memory");       /* the lengths before the meter, never after: the sequencer latches
                                                  * the meter at its next sixteenth and reads the lengths there to
                                                  * put the tracks of whole bars back on the new bars (seq.c
                                                  * meter_latch); a meter seen with the old lengths places them on
                                                  * those */
        pats.song.meter = (uint8_t)to;
        if (ui.in.bar)
            ui.in.bar = 0, ui.in.bar_cut = 0xFF;
        mark_dirty();
        break;
    }
    case A_COUNT_IN:
        proj.rsv[0] = (uint8_t)clampi(count_in() + d, 0, NCIN - 1);
        mark_setting();
        break;
    case A_RISE: case A_TAIL:                    /* the slot picked's riser, its tail */
        if (ui.name_slot < pats.song.len) {
            song_slot_t *sl = &pats.song.slot[ui.name_slot];
            undo_arr();
            if (id == A_RISE)
                sl->rise = (uint8_t)clampi(sl->rise + d, 0, NRISE - 1);
            else
                slot_tail_set(sl, clampi(slot_tail(sl) + d, 0, NTAIL - 1));
            mark_dirty();
        }
        break;
    case A_LOOP_LEAD:                            /* (2, 4, 8 bars; not saved) */
        loop_lead = (uint8_t)(d > 0 ? (loop_lead < 8 ? loop_lead * 2 : 8) : (loop_lead > 2 ? loop_lead / 2 : 2));
        break;
    case A_THEME:
        theme_step(d);
        mark_setting();
        break;
    case A_LARGE_TYPE:                           /* (its faces from the resource region: "on: reinstall" without it) */
        large_type_set(d > 0);
        mark_setting();
        break;
    case A_PLAYMODE: {
        int t = sel_trk(), q = TP_DRUM(ui.in.dsound % DL_NSOUND, DP_MODE);
        set_tp(t, q, clampi(proj.trk[t].par[q] + d, 0, NPM - 1));
        break;
    }
    case A_FTYPE: {                              /* (a kit: the key's, KEY FILTER) */
        int t = sel_trk(), q = is_drum(t) ? TP_DRUM(ui.in.dsound % DL_NSOUND, DP_FTYPE) : ftype_param(t, ui.page);
        set_tp(t, q, clampi(proj.trk[t].par[q] + d, 0, tp_info_par(q, proj.trk[t].par)->hi));
        break;
    }
    case A_KIT_FILTER:                           /* the kit's bus: on (dynamic) / off */
        set_tp(sel_trk(), TP_FTYPE, d > 0 ? FT_DYNAMIC : FT_LP24);
        break;
    case A_FX_HP: case A_FX_LP: case A_FX_SEND: {   /* (a send's filter, and FX I's feed into FX II) */
        int ft = list_slot_pg() == P_FX2 ? AUX_FX2 : AUX_FX1;
        int q = id == A_FX_HP ? TP_FENV : id == A_FX_LP ? TP_CUT : TP_SEND2;
        set_tp(ft, q, proj.trk[ft].par[q] + (int)accel(EN_ALGO, e));
        break;
    }
    case A_MIDI_OUT:
        set_tp(sel_trk(), TP_CHAN, (proj.trk[sel_trk()].par[TP_CHAN] & ~1) | (d > 0));
        break;
    case A_KNOTE: {                              /* a kit's first MIDI note (synth.h TP_KNOTE): C1 = 0 stored */
        int t = sel_trk(), o = clampi((int8_t)proj.trk[t].par[TP_KNOTE] + (int)accel(EN_ALGO, e), KNOTE_LO, KNOTE_HI);
        set_tp(t, TP_KNOTE, (uint8_t)(int8_t)o);
        break;
    }
    case A_MIDI_CH: {                            /* the track's channel, 1..16 (its own: stored as 0) */
        int t = sel_trk(), v = proj.trk[t].par[TP_CHAN], c = clampi(tp_midi_ch(proj.trk[t].par, t) + d, 0, 15);
        set_tp(t, TP_CHAN, (v & 1) | (c == t ? 0 : (c + 1) << 1));
        break;
    }
    case A_MIDI_CC: {                            /* a MIDI track's knob's CC, 0..119 ("KNOB 3 CC") */
        char nb[BPE_STR_MAX + 1];
        int k = row_name(lst.sel, nb)[5] - '1', p = midi_cc_par(k & 7);
        set_tp(sel_trk(), p, clampi(proj.trk[sel_trk()].par[p] + (int)accel(EN_ALGO, e), 0, NMIDI_CC - 1));
        break;
    }
    case A_FOLLOW: {
        int t = list_follow_trk();
        set_tp(t, TP_BRAIN, (proj.trk[t].par[TP_BRAIN] % NBM + d + NBM) % NBM);
        break;
    }
    case A_PUMP_BY: case A_PUMP_REL: case A_PUMP_ACC: case A_LEVEL: {   /* the master out page's list */
        int m = id == A_PUMP_BY ? MS_PUMP_BY : id == A_PUMP_REL ? MS_PUMP_REL : id == A_PUMP_ACC ? MS_PUMP_ACC : MS_LEVEL;
        int v = clampi(proj.master[m] + (m == MS_PUMP_REL || m == MS_LEVEL ? (int)accel(EN_ALGO, e) : d), 0,
                       master_max(m));
        if (v != proj.master[m]) {
            undo_master();
            proj.master[m] = (uint8_t)v;
            engine_master(m, v);
            cc_out_master(m);
            mark_dirty();
        }
        break;
    }
    case A_AUDITION:
        proj.rsv[9] = (uint8_t)((proj.rsv[9] & ~(AUD_ALWAYS | AUD_NEVER)) |
                                (uint32_t)((clampi(audition() + d, 0, 2) + 2) % 3) * AUD_ALWAYS);
        mark_setting();
        break;
    case A_SYNC:                                 /* (rsv[9]'s high four bits: SYNC_MS's index, 0 auto; LOOM 624c6806) */
        proj.rsv[9] = (uint8_t)((proj.rsv[9] & (SYNC_AT - 1u)) |
                                (uint32_t)clampi((int)(proj.rsv[9] / SYNC_AT) + d, 0, 15) * SYNC_AT);
        mark_setting();
        break;
    case A_CONTENT_LED:                          /* (SETTINGS > SCREEN: the button content indicators, app.h content_led) */
        content_led_set(clampi(content_led() + d, 0, 1));
        mark_setting();
        break;
    default: break;
    }
}
static void list_change(int32_t e)               /* a SEL list row changed by hand: its CC (if any) goes out too */
{
    uint8_t was = cc_hand;
    cc_hand = 1;
    list_change_do(e);                            /* (calls knob() for LK_KNOB rows: its own wrapper leaves cc_hand be) */
    cc_hand = was;
}
static void act_clear_notes(void)
{
    const int pt = pat_edit(sel_trk(), UNDO_RUN_MS);
    if (pt < 0) {
        act_res = -1;
        return;
    }
    pat_free(&pats, &pats.pat[sel_trk()][pt]);     /* (its steps empty: no pages) */
    for (int k = 0; k < NLANE; k++)                /* (a kit's steps' notes: their tunes, their sounds' velocities) */
        if (pats.lane[k].used && pats.lane[k].trk == sel_trk() && pats.lane[k].pat == pt &&
            lane_is_note(pats.lane[k].param) && pats.lane[k].param != LANE_EUC)   /* (Euclid's stays: not a step's;
                                                  * PULSES 0 turns it off) */
            lclear(k);
    mark_dirty();
}
static void act_clear_locks(void)
{
    const int pt = pat_edit(sel_trk(), UNDO_RUN_MS);
    if (pt < 0) {
        act_res = -1;
        return;
    }
    pattern_clear_locks(pats.lane, sel_trk(), pt);
    mark_dirty();
}
/* a lock travels only where the destination reads that param the same way (same_param_info). The engine's own knobs
 * (TP_E1..E4, TP_X1..X4), the player's (P1..P4, RUP), a MIDI track's CC names, a kit key's knobs (named by its model)
 * and the LFO's parameter knob each get their meaning from elsewhere, so the whole info is the test. A lane that is no
 * knob - a kit's tune, a sound's own velocity, a hit setting, a random pattern's pool (LANE_*, past NTP) - is not a
 * lock and is never asked: it is copied as it always was */
static int lock_portable(unsigned p, int from, int to)
{
    if ((int)p >= NTP)
        return 1;
    if (no_lock(proj.trk[to].par, (int)p))   /* (a knob that takes no lock there: h1's X1, X2; the phaser's STYLE,
                                                  * SYNC) */
        return 0;
    return same_param_info(p, proj.trk[from].par, proj.trk[to].par);
}
/* a copy pastes onto a track of its own content and nowhere else, and a track with no content of that kind is never
 * either end */
static int kinds_paste(int from, int to)
{
    int k = content_kind(from);
    return k != CK_NONE && k == content_kind(to);
}
/* copy pattern steps and lanes from (st, sp) to (dt, dp); returns 1 if any lane ran out of room.
 * paste: a lane reaches its destination only where it reads the same (lock_portable) and is clamped to its range;
 * COPY TO EMPTY copies the track's own pattern, its lanes as they are */
__attribute__((noinline))
static int pat_copy_lanes(int st, int sp, int dt, int dp, int paste)
{
    int full = 0;
    if (pat_copy(&pats, &pats.pat[dt][dp], &pats.pat[st][sp]))
        pat_no_room = 1;
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && pats.lane[k].trk == dt && pats.lane[k].pat == dp)
            lclear(k);
    for (int k = 0; k < NLANE; k++) {
        const lane_t *l = &pats.lane[k];
        int d, isp, lo = 0, hi = 0;
        if (!l->used || l->trk != st || l->pat != sp || (paste && !lock_portable(l->param, st, dt)))
            continue;
        d = lalloc(dt, dp, l->param, lane_page(l) * PAGE_STEPS);
        if (d < 0) {
            full = 1;
            continue;
        }
        if (!paste) {
            memcpy(pats.lane[d].val, l->val, PAGE_STEPS);
            continue;
        }
        isp = (int)l->param < NTP;               /* (a note lane is no parameter: copied as it is) */
        if (isp)
            lock_range(dt, (int)l->param, &lo, &hi);
        for (int i = 0; i < PAGE_STEPS; i++) {
            int v = l->val[i];
            pats.lane[d].val[i] = (uint8_t)(isp && v != LOCK_NONE ? clampi(v, lo, hi) : v);
        }
    }
    return full;
}
/* PASTE: the pattern copied, its steps and its lanes (locks, motion, a kit's tunes) over this one's */
static void act_paste_pat(void)
{
    int trk = sel_trk(), pt = cur_pat(trk);
    if (clip_trk == trk && clip_pat == pt) {
        say_bb(S_PASTED, S_PATTERN_2);
        return;
    }
    if (!kinds_paste(clip_trk, trk)) {
        say_no_bb(S_CAN_T_PASTE, is_drum(clip_trk) ? S_A_KITS_PATTERN : is_drum(trk) ? S_ON_A_KIT : S_ON_THIS_TRACK);
        act_res = -1;
        return;
    }
    if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0) {
        act_res = -1;
        return;
    }
    {
        const int full = pat_copy_lanes(clip_trk, clip_pat, trk, pt, 1);
        mark_dirty();
        if (full)
            say_no_bb(S_PASTED_LOCKS_FULL, S_SOME_LOCKS_LEFT_OUT);
        else
            say_bb(S_PASTED, S_PATTERN_2);
    }
}
/* N steps of the copied pattern from FROM onto this pattern's AT, with their locks (a lane of this pattern the copy
 * has not: those steps unlocked); locks_only: the locks and motion alone (not a kit's tunes: they are notes).
 * Returns 0 when a lock found no lane free */
static void step_put(tpat_t *tp, int i, const step_t *v)   /* a step written: an empty one onto a quarter with no page needs none */
{
    if (!pat_has(tp, i) && !memcmp(v, &STEP_NONE, sizeof *v))
        return;
    *pstw(tp, i) = *v;
}
static int paste_steps(int trk, int pt, int at, int from, int n, int locks_only)
{
    tpat_t *dst = &pats.pat[trk][pt];
    const tpat_t *src = &pats.pat[clip_trk][clip_pat];
    uint32_t was[(NLANE + 31) / 32] = {0};       /* the lanes there are now: a lane made below (a page's, in this
                                                  * pattern) is no source */
    int ok = 1;
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used)
            was[k / 32] |= 1u << (k % 32);
    for (int k = 0; k < NLANE; k++) {
        lane_t *l = &pats.lane[k];
        if (l->used && l->trk == trk && l->pat == pt && !lane_is_pool(l->param) &&
            !(locks_only && lane_is_note(l->param)))
            for (int i = 0; i < n && at + i < NSTEP; i++)
                if (lane_on(l, at + i) && !(clip_trk == trk && clip_pat == pt && at + i >= from && at + i < from + n))
                    l->val[LV(at + i)] = LOCK_NONE;
    }
    for (int k = 0; k < NLANE; k++) {
        const lane_t *l = &pats.lane[k];
        int d, isp, lo = 0, hi = 0;
        if (!(was[k / 32] >> (k % 32) & 1u) || !l->used || l->trk != clip_trk || l->pat != clip_pat ||
            lane_is_pool(l->param) || (locks_only && lane_is_note(l->param)) ||
            !lock_portable(l->param, clip_trk, trk))   /* (another meaning there: the lock is left out - the step ends without it) */
            continue;
        isp = (int)l->param < NTP;               /* (a note lane is no parameter: copied as it is) */
        if (isp)
            lock_range(trk, (int)l->param, &lo, &hi);
        for (int i = 0; i < n && at + i < NSTEP && from + i < NSTEP; i++) {
            int v;
            if (!lane_on(l, from + i))
                continue;
            d = lalloc(trk, pt, l->param, at + i);   /* (the lane of the step's page) */
            if (d < 0) {
                ok = 0;                          /* (the pages that have their lane still get theirs) */
                continue;
            }
            v = l->val[LV(from + i)];
            pats.lane[d].val[LV(at + i)] = (uint8_t)(isp && v != LOCK_NONE ? clampi(v, lo, hi) : v);
        }
    }
    if (!locks_only)
        for (int i = 0; i < n && at + i < NSTEP && from + i < NSTEP; i++)
            step_put(dst, at + i, pst(src, from + i));
    return ok;
}
/* the copy in the tap's slot on the Steps page: a tap on an empty step pastes it there - the notes (a kit's: the
 * sounds, with each one's own settings), velocity, length, tricks and the locks, its own stale locks on that step
 * cleared first, as PASTE STEP - and the pattern grows to reach it, as a step written there would. 1: the tap was the
 * paste's (pasted, or said why not when the track's content kind changed under it); 0: no copy in the slot, or an
 * occupied step of a track this copy can paste onto - that tap is the clear's, as it is today */
static int tap_copy_at(int w)
{
    int trk = sel_trk(), s = step_shown(w), ok, pt;
    if (!copy_step_live(trk))
        return 0;                                /* (the page too: the frame's own invariant runs after input) */
    if (!kinds_paste(clip_trk, trk)) {            /* (the frame's invariant ends the copy on a track of another
                                                   * kind, so this is the same-frame guard: a track turned and a
                                                   * key let go in one frame) */
        say_no_bb(S_CAN_T_PASTE, is_drum(clip_trk) ? S_A_KITS_STEPS : S_ON_A_KIT);
        return 1;
    }
    if (!step_empty(pst(tpat(trk), s)))
        return 0;                                /* (an occupied step clears on the first tap: today's tap) */
    if ((pt = pat_edit(trk, 0)) < 0)             /* a stage of its own, never joined: a burst of pastes is a burst
                                                  * of levels, and a two-note step's patch is 18 B */
        return 1;
    ok = paste_steps(trk, pt, s, clip_from, 1, 0);
    if (s >= tp_len(&pats.pat[trk][pt]))
        tp_len_set(&pats.pat[trk][pt], s + 1);
    mark_dirty();
    if (!ok) {
        say_no_bb(S_PASTED_LOCKS_FULL, S_SOME_LOCKS_LEFT_OUT);
        return 1;
    }
    return 1;                                /* (silent: the cell shows the notes, as a written step does; the
                                              * refusals above still speak) */
}
#ifdef PLAT_HOST
static int host_paste_steal;                      /* host.c's "pastesteal N": pages taken after the simulation, before
                                                   * its pages are reserved (an interrupt's write, forced at the window) */
#endif
/* PASTE BAR (onto the bar shown, the pattern made long enough), PASTE STEP (onto each step held), PASTE LOCKS ONLY
 * (what was copied, its locks alone: a pattern's all of them) */
static void act_paste(int locks_only)
{
    int trk = sel_trk(), pt = cur_pat(trk), ok = 1;
    const uint16_t steps = ed_steps();
    ui.in.held_used = 1;                            /* (a step held: its release writes nothing) */
    if (pat_none(trk)) {                            /* (ours) "-": refused before the step paste's pages are reserved,
                                                  * ahead of its stage (pat_edit, below, gates the writes) */
        say_nopat();
        act_res = -1;
        return;
    }
    if (!kinds_paste(clip_trk, trk)) {
        say_no_bb(S_CAN_T_PASTE, is_drum(clip_trk) ? S_A_KITS_STEPS : is_drum(trk) ? S_ON_A_KIT : S_ON_THIS_TRACK);
        act_res = -1;
        return;
    }
    if (clip_kind == CK_STEP && !locks_only) {      /* the copied step added to each held one */
        int ts[16], nt = 0, here = 0;
        cap_plan_t plan;
        for (int i = 0; i < 16; i++)
            if (steps >> i & 1u) {
                const int s = step_shown(i);
                if (clip_trk == trk && clip_pat == pt && s == clip_from)
                    here = 1;                       /* (the source among the targets: it goes last, so all read it) */
                else
                    ts[nt++] = s;
            }
        if (here)
            ts[nt++] = clip_from;
        if (!nt) {
            say_no_bb(S_CAN_T_PASTE, S_NO_STEP_HELD);
            act_res = -1;
            return;
        }
        if (!step_add_fits(trk, pt, ts, nt, clip_trk, clip_pat, clip_from, 0xFF, &plan)) {
            act_res = -1;                       /* (the whole paste refused: no stage opened, nothing written; the row
                                                 * says why and stays, as kinds_paste's refusal above) */
            return;
        }
#ifdef PLAT_HOST
        while (host_paste_steal > 0) {          /* (the gap an interrupt's recording could use: the test takes it) */
            host_paste_steal--;
            pstw(&pats.pat[6][7], 0);
        }
#endif
        {
            tpat_t *tp = &pats.pat[trk][pt];
            const step_t a = *pst(&pats.pat[clip_trk][clip_pat], clip_from);
            uint32_t reserved = 0;
            int r = ADD_OK, failed = 0;
            /* the pages, taken before the stage opens: only a recording writes pages, and each pat_stw is atomic
             * inside pat_page_new. A reservation that finds none gives back the ones it took and refuses the whole
             * paste; lanes and hit records are the main loop's alone, so the preflight's verdict holds. */
            for (int q = 0; q < NQUART && !failed; q++)
                if ((plan.qmask >> q & 1u) && !pat_has(tp, q * PAGE_STEPS)) {
                    pstw(tp, q * PAGE_STEPS);
                    if (pat_has(tp, q * PAGE_STEPS))
                        reserved |= 1u << q;
                    else
                        failed = 1;
                }
            if (failed) {
                for (int q = 0; q < NQUART; q++)
                    if (reserved >> q & 1u)
                        pat_free_q(&pats, tp, q);
                pat_no_room = 0;                /* (the failed reservation's banner: the refusal speaks instead) */
                cap_refuse(CAP_ROOM);
                act_res = -1;
                return;
            }
            (void)pat_edit(trk, 0);             /* one fresh stage, never joined (pt: "-" refused above) */
            for (int x = 0; x < nt; x++) {
                const int q = step_add(trk, pt, ts[x], &a, pats.lane, NLANE, clip_trk, clip_pat, clip_from, 0xFF);
                r = q > r ? q : r;
            }
            mark_dirty();
            /* the paste is a copy preview in the move machinery: OCT then moves only what was pasted (its undo
             * stage is the pattern before the paste, already open here) */
            mv_forget();                        /* (a gesture of its own: nothing of an earlier one carries over) */
            smv.copy = 1;
            smv.snd = 0xFF;
            smv.base = (uint8_t)(ui.in.bar * 16);
            smv.first = ui.in.held_first;
            smv.set = steps;                    /* (every target written, the keys down or not) */
            for (int q = 0; q < NQUART; q++)
                if (pat_has(tp, q * PAGE_STEPS))
                    smv.pg |= (uint8_t)(1u << q);
            smv.src = clip_from;
            smv.strk = clip_trk;
            smv.spt = clip_pat;
            smv.on = 1;
            if (r == ADD_FULL)
                say_no_bb(S_STEP_FULL, S_4_NOTES_AT_MOST);
            else if (r == ADD_LANES)
                say_no_bb(S_LOCKS_FULL, S_SOME_LOCKS_LEFT_OUT);
            else
                say_bb(S_PASTED, S_STEP);
        }
        return;
    }
    if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0) {
        act_res = -1;
        return;
    }
    if (clip_kind == CK_STEP) {
        for (int i = 0; i < 16; i++)
            if (steps >> i & 1u)
                ok &= paste_steps(trk, pt, step_shown(i), clip_from, 1, locks_only);
        ui.in.held_used = 1;
    } else if (clip_kind == CK_BAR) {
        tpat_t *tp = &pats.pat[trk][pt];
        ok = paste_steps(trk, pt, ui.in.bar * 16, clip_from, 16, locks_only);
        if (!locks_only && tp_len(tp) < (ui.in.bar + 1) * 16)
            tp_len_set(tp, (ui.in.bar + 1) * 16);
    } else
        ok = paste_steps(trk, pt, 0, 0, NSTEP, 1);
    mark_dirty();
    if (!ok)
        say_no_bb(S_PASTED_LOCKS_FULL, S_SOME_LOCKS_LEFT_OUT);
    else
        say_bb(S_PASTED, locks_only ? S_LOCKS : clip_kind == CK_BAR ? S_BAR_2 : S_STEP);
}
/* a track's weave into the sequencer (pages.c wv_*), and a change to it: -1 leaves a value as it is */
static void weave_apply(int t)
{
    if (t < 0 || t >= NSEQT)
        return;
    seq.wv_pat[t] = (uint8_t)wv_pat(t);
    seq.wv_rule[t] = (uint8_t)wv_rule(t);
    seq.wv_from[t] = (uint8_t)wv_from(t);
    if (wv_from(t) && !wv_cued(t))               /* PLAYS always: it weaves once set up */
        seq.wv_always |= (uint16_t)(1u << t);
    else
        seq.wv_always &= (uint16_t)~(1u << t);
}
/* the WEAVE track's keys: a white key 1-10 weaves its track while held, or (latch) on with a tap, off with the next */
static void weave_key(int k, int on)
{
    int w = ordinal(WHITE_K, 16, k);
    uint16_t m;
    if (w < 0 || w >= NSEQT)
        return;
    m = (uint16_t)(1u << w);
    if (on)
        ui.wv_last = m;                          /* (what a tapped WEAVE step takes) */
    if (proj.trk[AUX_WEAVE].par[TP_E1]) {
        if (on)
            ui.wv_latched ^= m;
    } else if (on)
        ui.wv_held |= m;
    else
        ui.wv_held &= (uint16_t)~m;
    seq.wv_live = (uint16_t)(ui.wv_held | ui.wv_latched);
    if (on && !wv_from(w))
        say_no_sb(TRACK_NAME[w], S_SET_WEAVE_ON_THE_ARP_PAGE);
}
static void weave_set(int t, int from, int pat, int rule)
{
    if (t < 0 || t >= NSEQT)
        return;
    undo_sound(t);                               /* (local fork: the weave's fields are the track's sound) */
    if (from >= 0)
        proj.trk[t].wv_from = (uint8_t)from;
    if (pat >= 0)
        proj.trk[t].wv_pat = (uint8_t)pat;
    if (rule >= 0)
        proj.trk[t].wv_rule = (uint8_t)rule;
    weave_apply(t);
    mark_dirty();
}
/* SEL on Weave: KEEP AS PATTERN, the weave written whole into the track's first empty pattern */
static void act_keep_weave(void)
{
    int trk = sel_trk(), f = wv_from(trk), to = pat_first_empty(trk, weave_own_b(trk));   /* (ours: never the B it weaves) */
    char t[8];
    if (!f)
        return;
    if (pat_none(trk)) {                         /* (ours) "-": the track plays no pattern to weave (tpat: pattern 1) */
        say_nopat();
        act_res = -1;
        return;
    }
    if (to < 0) {
        say_no_bb(S_NO_EMPTY_PATTERN, S_CLEAR_ONE_FIRST);
        act_res = -1;
        return;
    }
    undo_pat(trk, to, UNDO_RUN_MS);              /* lint_none: the destination, an empty pattern the track does not play */
    pattern_woven(&pats, &pats.pat[trk][to], tpat(trk), wv_kind(trk), &pats.pat[f - 1][wv_pat(trk)], wv_kind(f - 1),
                  wv_rule(trk));                 /* (straight into the empty pattern: neither of the two it weaves) */
    mark_dirty();
    num_s((uint32_t)to + 1u, bpe_cat(t, S_P_2));
    say_bs(S_KEPT_AS, t);
}
/* COPY TO EMPTY: the pattern shown, with its locks, motion and loop, into the track's first empty pattern, which the
 * scene then plays (at the next bar while playing, as KNOB 1's pick): a variation to edit, the original kept. The
 * undo puts the scene back on the original */
static void act_copy_empty(void)
{
    int trk = sel_trk(), from = cur_pat(trk), to = pat_first_empty(trk, -1);   /* lint_none: from is the source, read ("-" refused below) */
    char t[8];
    int full;
    if (pat_none(trk)) {                         /* (ours) "-": no pattern to copy (cur_pat: pattern 1) */
        say_nopat();
        act_res = -1;
        return;
    }
    if (to < 0) {
        say_no_bb(S_NO_EMPTY_PATTERN, S_CLEAR_ONE_FIRST);
        act_res = -1;
        return;
    }
    /* (local fork) the copy and the pick it makes are one edit: the pattern's stage, the pick's joined to it */
    undo_pat(trk, to, UNDO_RUN_MS);              /* lint_none: the destination, an empty pattern, then picked */
    full = pat_copy_lanes(trk, from, trk, to, 0);
    undo_join();                                 /* (the pick's stage: the arrangement's, joined to the copy's) */
    undo_arr();
    pattern_pick_do(trk, to);
    num_s((uint32_t)to + 1u, bpe_cat(t, S_P_2));
    if (full)
        say_no_bb(S_COPIED_LOCKS_FULL, S_SOME_LOCKS_LEFT_OUT);
    else
        say_bs(S_COPIED_TO, t);
}
/* CLEAR BAR: the bar shown, its notes and locks (the pattern keeps its length) */
static void act_clear_bar(void)
{
    int trk = sel_trk(), pt = cur_pat(trk), b = ui.in.bar;
    tpat_t *tp = &pats.pat[trk][pt];
    char t[8];
    if (pat_edit(trk, UNDO_RUN_MS) < 0) {      /* (pt: the pattern it returns, read before it for the preflight) */
        act_res = -1;
        return;
    }
    for (int i = b * 16; i < b * 16 + 16 && pat_has(tp, i); i++) {   /* (no page: nothing there to clear) */
        memset(pstw(tp, i), 0, sizeof(step_t));
        pstw(tp, i)->vel = 100;
    }
    for (int k = 0; k < NLANE; k++)
        if (lane_on(&pats.lane[k], b * 16) && pats.lane[k].trk == trk && pats.lane[k].pat == pt &&
            !lane_is_pool(pats.lane[k].param))
            for (int i = b * 16; i < b * 16 + 16; i++)
                pats.lane[k].val[LV(i)] = LOCK_NONE;
    mark_dirty();
    num_s((uint32_t)b + 1u, bpe_cat(t, S_BAR_3));
    say_bs(S_CLEARED, t);
}
static void kit_pack(const uint8_t *par, const char *name, uint8_t *img);
static void kit_apply(int trk, const uint8_t *img);
/* PASTE SOUND: the track copied's sound onto this one, as a preset or a kit loads (the mix, players, MIDI OUT stay):
 * synth onto synth, kit onto kit */
static void act_paste_sound(void)
{
    int trk = sel_trk(), src = snd_clip - 1;
    char t[8];
    if (src < 0 || src >= NTRK || src == trk || is_drum(src) != is_drum(trk)) {
        act_res = -1;                            /* (no copy, or one of the other kind: the row stays, as it was) */
        return;
    }
    if (is_drum(trk)) {
        uint8_t img[KIT_IMG];
        kit_pack(proj.trk[src].par, proj.trk[src].name, img);
        kit_apply(trk, img);
    } else {
        uint8_t *par = proj.trk[trk].par, to[NTP];
        xl_stage(trk, par_sound(to, trk, proj.trk[src].par, proj.trk[src].par + TP_ME0));   /* (the locks it drops, in a stage below the
                                                  * sound's) */
        undo_sound(trk);
        memcpy(par, proj.trk[src].par, NTP_SOUND);
        memcpy(par + TP_S1MODE, proj.trk[src].par + TP_S1MODE, NTP_S1);   /* (Insert 1's six, with its effect) */
        par[TP_O2FINE] = proj.trk[src].par[TP_O2FINE];
        par[TP_HPF] = proj.trk[src].par[TP_HPF];
        memcpy(par + TP_ME0, proj.trk[src].par + TP_ME0, NTP_ME);
        memcpy(proj.trk[trk].name, proj.trk[src].name, NAME_LEN);
        engine_set_all(trk);
        mark_dirty();
    }
    num_s((uint32_t)src + 1u, bpe_cat(t, S_T));
    say_bs(S_PASTED, t);
}
/* PASTE DRUM: a kit key's sound (its model, knobs, envelope, filter, sends) onto the key shown */
static void act_paste_key(void)
{
    int trk = sel_trk(), src = key_clip - 1, k = ui.in.dsound % DL_NSOUND, sk = key_clip_k % DL_NSOUND;
    uint8_t *par = proj.trk[trk].par;
    if (src < 0 || src >= NTRK || !is_drum(src) || !is_drum(trk) || (src == trk && sk == k)) {
        act_res = -1;
        return;
    }
    undo_sound(trk);
    memcpy(par + TP_DRUM(k, 0), proj.trk[src].par + TP_DRUM(sk, 0), DP_N);
    memcpy(par + TP_DRUMX(k, 0), proj.trk[src].par + TP_DRUMX(sk, 0), DPX_N);
    memcpy(par + TP_DFE(k, 0), proj.trk[src].par + TP_DFE(sk, 0), DFE_N);
    engine_set_all(trk);
    mark_dirty();
    say_bs(S_PASTED, DL_SOUND_NAME[sk]);
}
/* PASTE SCENE: the scene copied (its patterns, mutes, the conductor's key, the weave) onto the scene playing, heard at
 * the next bar while playing */
static void act_paste_scene(void)
{
    int n = cur_scene(), src = scene_clip - 1;
    char t[8];
    if (src < 0 || src >= NSCENE || src == n || !pats.scene[src].used) {
        act_res = -1;
        return;
    }
    undo_arr();
    pats.scene[n] = pats.scene[src];
    pats.scene[n].used = 1;
    if (pats.scene_mod[n] != pats.scene_mod[src]) {   /* (ours, S22: as scene_go's) */
        undo_join();
        undo_mod(mod_pat_now(), 0, UNDO_RUN_MS);
        pats.scene_mod[n] = pats.scene_mod[src];
    }
    engine_scene(n, playing() ? SCENE_BAR : SCENE_NOW);
    mark_dirty();
    num_s((uint32_t)src + 1u, bpe_cat(t, S_S));
    say_bs(S_PASTED, t);
}
/* DUPLICATE BAR: the bar shown copied onto the next (its steps, not its locks). (ours) the page the copy needs is counted
 * before anything moves, as act_rotate's, act_double's and act_del_bar's: refused whole */
static void act_dup_bar(void)
{
    const int trk = sel_trk(), pt = cur_pat(trk);
    tpat_t *tp = &pats.pat[trk][pt];
    int b = ui.in.bar, any = 0;
    if (b >= NSTEP / 16 - 1) {
        say_no_bb(S_NO_ROOM, S_16_BARS_AT_MOST);
        act_res = -1;
        return;
    }
    for (int i = 0; !tp->pg[(b + 1) * 16 / PAGE_STEPS] && !any && i < 16; i++)   /* (a bar lies in one page) */
        any = !!memcmp(pst(tp, b * 16 + i), &STEP_NONE, sizeof(step_t));
    if (any > pat_pages_room(&pats, tp)) {
        say_no_bb(S_NO_ROOM, S_THE_PATTERNS_ARE_FULL);
        act_res = -1;
        return;
    }
    if (pat_edit(trk, UNDO_RUN_MS) < 0) {      /* (pt: the pattern it returns, read before it for the preflight) */
        act_res = -1;
        return;
    }
    for (int i = 0; i < 16; i++)
        step_put(tp, (b + 1) * 16 + i, pst(tp, b * 16 + i));
    if (tp_len(tp) < (b + 2) * 16)
        tp_len_set(tp, (b + 2) * 16);
    ui.in.bar = (uint8_t)(b + 1);
    mark_dirty();
    say_bb(S_DUPLICATED, S_BAR_2);
}
/* DELETE BAR: the bar shown taken out, the steps after it (and their locks) moved up a bar, the pattern a bar shorter;
 * from its end, its middle or its start; the last bar left is cleared instead (upstream LOOM 5188493, b37fede: the user,
 * 2026-12-04). (ours, S1) the pages and lanes the moved steps need are counted before anything moves: refused whole */
static void act_del_bar(void)
{
    int trk = sel_trk(), pt = cur_pat(trk), len, from, n, np = 0, need = 0, lanes = 0;
    tpat_t *tp = &pats.pat[trk][pt];
    uint16_t par[NLANE];                             /* (each parameter with a lane in the pattern, once) */
    char t[8];
    if (!is_seqt(trk))
        return;
    len = tp_len(tp);
    from = ui.in.bar * 16;
    if (len <= 16) {                                 /* (one bar: cleared, its notes and locks: the user wants it gone) */
        ui.in.bar = 0;
        act_clear_bar();
        return;
    }
    if (from >= len) {
        say_no_bb(S_NO_BAR_HERE, S_PAST_THE_PATTERN_S_END);
        act_res = -1;
        return;
    }
    n = len - from < 16 ? len - from : 16;          /* (a last bar shorter than 16 steps: what it has) */
    for (int k = 0; k < NLANE; k++) {
        const lane_t *l = &pats.lane[k];
        int seen = 0;
        if (!l->used || l->trk != trk || l->pat != pt || lane_is_pool(l->param))
            continue;
        for (int j = 0; j < np && !seen; j++)
            seen = par[j] == l->param;
        if (!seen)
            par[np++] = l->param;
    }
    for (int q = from / PAGE_STEPS; q * PAGE_STEPS < len - n; q++) {   /* what the moved steps need, before any moves: */
        const int lo = q * PAGE_STEPS > from ? q * PAGE_STEPS : from, hi = (q + 1) * PAGE_STEPS < len - n ? (q + 1) * PAGE_STEPS : len - n;
        int any = 0;
        for (int i = lo; !tp->pg[q] && !any && i < hi; i++)       /* a page where there is none */
            any = !!memcmp(pst(tp, i + n), &STEP_NONE, sizeof(step_t));
        need += any;
        for (int j = 0; j < np; j++) {               /* a lane where a parameter has none on the page */
            int lock = 0;
            for (int i = lo; lfind(trk, pt, par[j], lo) < 0 && !lock && i < hi; i++) {
                const int s = lfind(trk, pt, par[j], i + n);
                lock = s >= 0 && pats.lane[s].val[LV(i + n)] != LOCK_NONE;
            }
            lanes += lock;
        }
    }
    if (need > pat_pages_room(&pats, tp)) {
        say_no_bb(S_NO_ROOM, S_THE_PATTERNS_ARE_FULL);
        act_res = -1;
        return;
    }
    if (lanes > NLANE - lane_count(pats.lane)) {
        say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
        act_res = -1;
        return;
    }
    if (pat_edit(trk, UNDO_RUN_MS) < 0) {      /* (pt: the pattern it returns, read before it for the preflight) */
        act_res = -1;
        return;
    }
    for (int i = from; i < len; i++)
        if (i + n < len)
            step_put(tp, i, pst(tp, i + n));
        else if (pat_has(tp, i))
            memset(pstw(tp, i), 0, sizeof(step_t));
    for (int j = 0; j < np; j++)                     /* each parameter's values moved up the same, across its pages */
        for (int i = from; i < len; i++) {
            int s = i + n < len ? lfind(trk, pt, par[j], i + n) : -1, d;
            int v = s >= 0 ? pats.lane[s].val[LV(i + n)] : LOCK_NONE;
            d = v != LOCK_NONE ? lalloc(trk, pt, par[j], i) : lfind(trk, pt, par[j], i);
            if (d >= 0)
                pats.lane[d].val[LV(i)] = (uint8_t)v;
        }
    tp_len_set(tp, len - n);
    if (ui.in.bar * 16 >= len - n)
        ui.in.bar = (uint8_t)((len - n - 1) / 16);
    mark_dirty();
    num_s((uint32_t)from / 16u + 1u, bpe_cat(t, S_BAR_3));
    say_bs(S_DELETED, t);
}
static void act_double(void)                     /* the pattern twice as long, played twice (its locks too) */
{
    int trk = sel_trk(), pt = cur_pat(trk), need = 0, full = 0;
    tpat_t *tp = &pats.pat[trk][pt];
    int n = tp_len(tp) < 1 ? 1 : tp_len(tp);
    uint32_t was[(NLANE + 31) / 32] = {0};       /* the pattern's lanes now: a lane made below is no source */
    if (n * 2 > NSTEP) {
        say_no_bb(S_NO_ROOM, S_256_STEPS_AT_MOST);
        act_res = -1;
        return;
    }
    for (int q = n / PAGE_STEPS; q * PAGE_STEPS < n * 2; q++) {   /* the pages the copy needs, before any is taken */
        const int lo = q * PAGE_STEPS > n ? q * PAGE_STEPS : n, hi = (q + 1) * PAGE_STEPS < n * 2 ? (q + 1) * PAGE_STEPS : n * 2;
        int any = 0;
        for (int i = lo; !tp->pg[q] && !any && i < hi; i++)
            any = !!memcmp(pst(tp, i - n), &STEP_NONE, sizeof(step_t));
        need += any;
    }
    if (need > pat_pages_room(&pats, tp)) {
        say_no_bb(S_NO_ROOM, S_THE_PATTERNS_ARE_FULL);
        act_res = -1;
        return;
    }
    if (pat_edit(trk, UNDO_RUN_MS) < 0) {      /* (pt: the pattern it returns, read before it for the preflight) */
        act_res = -1;
        return;
    }
    for (int i = 0; i < n; i++)
        step_put(tp, n + i, pst(tp, i));
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used)
            was[k / 32] |= 1u << (k % 32);
    for (int k = 0; k < NLANE; k++)
        if ((was[k / 32] >> (k % 32) & 1u) && pats.lane[k].trk == trk && pats.lane[k].pat == pt &&
            !lane_is_pool(pats.lane[k].param))
            for (int i = 0; i < n; i++) {
                int d;
                if (!lane_on(&pats.lane[k], i) || pats.lane[k].val[LV(i)] == LOCK_NONE)
                    continue;
                d = lalloc(trk, pt, pats.lane[k].param, n + i);   /* (the lane of the copy's page) */
                if (d < 0) {
                    full = 1;                    /* (the pages that have their lane still get theirs) */
                    continue;
                }
                pats.lane[d].val[LV(n + i)] = pats.lane[k].val[LV(i)];
            }
    {
        int lf0, le0, lf1, le1;
        pat_loop(tp, &lf0, &le0);
        tp_len_set(tp, n * 2);
        pat_loop(tp, &lf1, &le1);
        /* (ours) DOUBLE plays the pattern twice: eu_hit(2k, 2n, r) is eu_hit(k, n, r) twice (seq_test t_eu_hit);
         * LOOM leaves 4 over 16 to become 4 over 32 */
        if (le1 - lf1 == 2 * (le0 - lf0)) {
            const int k = lfind(trk, pt, LANE_EUC, 0);
            for (int e = 0; k >= 0 && e < NDRUM; e++) {
                const int pu = pats.lane[k].val[EU_AT(e) + EU_PULSES], own = pats.lane[k].val[EU_AT(e) + EU_LEN];
                if (pu != LOCK_NONE && pu && (own == LOCK_NONE || own == 0))
                    pats.lane[k].val[EU_AT(e) + EU_PULSES] = (uint8_t)lane_byte(2 * pu);
            }
        }
    }
    mark_dirty();
    if (full)
        say_no_bb(S_DOUBLED_LOCKS_FULL, S_SOME_LOCKS_LEFT_OUT);
    else {
        char t[16];
        bpe_cat(num_s((uint32_t)n * 2u, t), S_STEPS);
        say_bs(S_DOUBLED, t);
    }
}
static void act_scramble(void)                   /* a random sound: the engine stays; a kit (RANDOMIZE KIT): its
                                                  * eleven sounds, each keeping its model (LOOM f0d4e8d) */
{
    int trk = sel_trk();
    uint8_t *par = proj.trk[trk].par;
    static const uint8_t P[] = {TP_E1, TP_E2, TP_E3, TP_E4, TP_CUT, TP_RES, TP_A, TP_D, TP_S, TP_R, TP_FENV, TP_LAMT};
    uint32_t r = plat_ms() * 2654435761u + ui.frame;
    int n = (int)sizeof P;
    undo_sound(trk);
    if (is_drum(trk)) {
        for (int key = 0; key < DL_NSOUND; key++)
        for (int k = 0; k < dm_knobs(par[TP_DRUM(key, DP_MODEL)] % NDM); k++) {   /* (a model with eight: all of them) */
            int q = k < 4 ? TP_DRUM(key, DP_K1 + k) : TP_DRUMX(key, k - 4);
            const tp_info_t *in = tp_info_par(q, par);
            r = r * 1664525u + 1013904223u;
            par[q] = (uint8_t)(in->lo + (int)((r >> 8) % (uint32_t)(in->hi - in->lo + 1)));
        }
        engine_set_all(trk);
        mark_dirty();
        return;
    }
    if (is_midi(trk)) {                          /* a MIDI track: its eight knobs (not their CCs), each sent */
        for (int k = 0; k < 8; k++) {
            int q = k < 4 ? TP_E1 + k : TP_X1 + k - 4;
            r = r * 1664525u + 1013904223u;
            par[q] = (uint8_t)((r >> 8) % 128u);
            engine_set(trk, q, par[q]);
        }
        mark_dirty();
        return;
    }
    for (int i = 0; i < n; i++) {
        const tp_info_t *in = tp_info_par(P[i], par);
        int span = (in->hi > 127 ? 127 : in->hi) - in->lo, v;   /* (the envelopes' long times by hand only) */
        r = r * 1664525u + 1013904223u;
        v = in->lo + (int)((r >> 8) % (uint32_t)(span + 1));
        if (P[i] == TP_A || P[i] == TP_S)
            v = in->lo + (v - in->lo) / 2 + (P[i] == TP_S ? span / 3 : 0);
        par[P[i]] = (uint8_t)clampi(v, in->lo, in->hi);
    }
    memset(proj.trk[trk].name, 0, NAME_LEN);
    engine_set_all(trk);
    mark_dirty();
}
static void do_save_preset(void) { save_user_preset(ui.ask_arg); }
static void save_user_preset(int slot)
{
    int trk = sel_trk();
    char t[16];
    if (is_aux(trk)) {
        act_res = -1;                            /* (an aux track has no sound to keep) */
        return;
    }
    user_preset_t up;
    memset(&up, 0, sizeof up);
    up.engine = proj.trk[trk].par[TP_ENGINE];
    memcpy(up.par, proj.trk[trk].par, NTP_SOUND);
    up.o2fine = proj.trk[trk].par[TP_O2FINE];
    up.hpf = proj.trk[trk].par[TP_HPF];
    memcpy(up.me, proj.trk[trk].par + TP_ME0, NTP_ME);
    memcpy(&up.s1mode, proj.trk[trk].par + TP_S1MODE, NTP_S1);
    memcpy(up.name, proj.trk[trk].name, NAME_LEN);
    if (!up.name[0])
        s_cat(up.name, EG_NAME[proj.trk[trk].par[TP_ENGINE] % NENGINE]);
    if (user_preset_set(slot, &up) != 0) {
        say_not_saved();
        act_res = -1;                            /* (the write did not take: the slot is still open to retry) */
        return;
    }
    num_s((uint32_t)slot + 1u, bpe_cat(t, S_U));
    say_bs(S_PRESET_SAVED, t);
}
static void act_save_preset(int slot)
{
    ui.ask_arg = (uint8_t)slot;
    if (user_name[slot][0])
        ask_num(S_REPLACE_USER_PRESET, slot + 1, do_save_preset);
    else
        do_save_preset();
}
/* the kits: a kit is a name, the track's sound (par[0..NTP_SOUND)), its keys (par[TP_DRUM0..TP_O2FINE)) and then its
 * drums' filter envelopes (par[TP_DFE0..], NTP_DFE): app.h KIT_IMG (KIT_LEN of it stored; project.c kit_save packs the
 * envelopes into the keys' bytes). Loading one keeps the track's mix, players and MIDI OUT */
static void kit_pack(const uint8_t *par, const char *name, uint8_t *img)
{
    memset(img, 0, NAME_LEN);
    for (int i = 0; i < NAME_LEN - 1 && name[i]; i++)
        img[i] = (uint8_t)name[i];
    memcpy(img + NAME_LEN, par, NTP_SOUND);
    memcpy(img + NAME_LEN + NTP_SOUND, par + TP_DRUM0, KIT_KEYS);
    memcpy(img + KIT_LEN, par + TP_DFE0, NTP_DFE);
}
/* a factory kit (project.c kit_factory_sound) as a kit image */
static void kit_factory(int k, uint8_t *img)
{
    uint8_t par[NTP];
    kit_factory_sound(k, par);
    kit_pack(par, kit_name(k), img);
}
static uint8_t kit_stored(int trk)                  /* the stored kit the track's kit is, by its sounds (the name aside; its
                                                  * first note, a routing like the channel, too): a factory kit, then the
                                                  * user's; NKITS: none, custom (LOOM bdcda0ba) */
{
    uint8_t own[KIT_IMG], img[KIT_IMG];
    kit_pack(proj.trk[trk].par, "", own);
    for (int k = 0; k < NKITS; k++) {
        if (k < NFKITS)
            kit_factory(k, img);
        else if (kit_load(k - NFKITS, img) < 0)
            continue;
        own[NAME_LEN + TP_KNOTE] = img[NAME_LEN + TP_KNOTE];
        if (!memcmp(img + NAME_LEN, own + NAME_LEN, KIT_IMG - NAME_LEN))
            return (uint8_t)k;
    }
    return NKITS;
}
/* KIT's audition (#78; LOOM 3f5a8341): a turn on the KIT row loads the kit it rests on, HEAR_MS after (kit_tick), so it's
 * heard on the running pattern; a visit is one undo step (each kit heard takes the last one's off first, kit_unvisit). SEL
 * keeps the kit; leaving the row any other way (HOME, another row, another track) undoes it: the kit there was. AUDITION
 * off: none */
static void kit_apply(int trk, const uint8_t *img)
{
    uint8_t *par = proj.trk[trk].par;
    browse_back();
    undo_kit_load = 1;                            /* (a step of its own, not run on from a knob turned just before: custom is
                                                   * this step's kit) */
    undo_sound(trk);
    undo_kit_load = 0;
    {
        const uint8_t kn = par[TP_KNOTE];         /* (a kit's FIRST NOTE is routing, as MIDI OUT: it stays) */
        memcpy(par, img + NAME_LEN, NTP_SOUND);
        par[TP_KNOTE] = kn;
    }
    slot1_defaults(par);                         /* (Insert 1's six: a kit keeps none, its effect's defaults) */
    par[TP_ENGINE] = EG_DRUMLINE;
    memcpy(par + TP_DRUM0, img + NAME_LEN + NTP_SOUND, KIT_KEYS);
    memcpy(par + TP_DFE0, img + KIT_LEN, NTP_DFE);
    kit_models_fix(par);                         /* (a model this build does not have: the kick) */
    memcpy(proj.trk[trk].name, img, NAME_LEN);
    proj.trk[trk].name[NAME_LEN - 1] = 0;
    engine_set_all(trk);
    mark_dirty();
}
static void act_kit(int k);
/* the visit's one undo step taken back, quietly (ours: the history keeps diffs, not one image, so each audition is taken
 * back before the next opens its own: a stage's runs hold what that load changed, never a later kit's) 1: it was ours */
static int kit_unvisit(void)
{
    lane_t lanes[UNDO_BUF];
    uh_key_t k;
    char t[24];
    if (uh_undone || uh_count() != kaud.nst)
        return 0;
    (void)undo_close(lanes);
    if (!uh_peek(0, &k) || k.kind != U_SOUND || k.trk != kaud.trk || undo_one(0, lanes, t))
        return 0;
    undo_t = 0;
    dirty_allow();
    mark_dirty();
    return 1;
}
static void kit_custom(void)                      /* custom back (the visit's step taken off: the kit as it was) */
{
    if (kaud.on)
        kit_unvisit();
    kaud.on = 0;
    say_bb(S_KIT, S_CUSTOM);
}
static int kaud_here(void)                        /* the KIT row of the list, on the track a kit was heard on */
{
    return lst.open && lst.n && lst.row[lst.sel].id == A_KIT && (!kaud.on || sel_trk() == kaud.trk);
}
static __attribute__((noinline)) void kit_tick(void)
{
    if (!kaud.soon && !kaud.on)
        return;
    if (!kaud_here()) {                           /* left without SEL: the kit there was (its undo step, if still ours) */
        if (kaud.on)
            kit_unvisit();
        ui.pick_kit = kaud.from;                  /* (the row where it was) */
        kaud.on = kaud.soon = 0;
        return;
    }
    if (kaud.soon && plat_ms() - kaud.t >= HEAR_MS) {
        kaud.soon = 0;
        if (ui.pick_kit >= NKITS) {               /* (custom: before any load, it's what plays) */
            if (kaud.on)
                kit_custom();
            return;
        }
        if (kaud.on && !kit_unvisit())            /* (the last heard kit's step off, its own to come) */
            kaud.on = 0;
        kaud.trk = (uint8_t)sel_trk();
        act_kit(ui.pick_kit % NKITS);
        kaud.nst = (uint8_t)uh_count();           /* (the visit's step: the history's top, what leaving takes back) */
        kaud.on = 1;
    }
}
static void act_kit(int k)
{
    uint8_t img[KIT_IMG];
    char t[24];
    int trk = sel_trk();
    if (!is_drum(trk))
        return;
    if (k < NFKITS)
        kit_factory(k, img);
    else if (kit_load(k - NFKITS, img) < 0) {
        kit_label(k, t);
        say_no_bs(S_NO_KIT, t);
        act_res = -1;
        return;
    }
    kit_apply(trk, img);
    kit_label(k, t);
    say_bs(S_KIT, t);
}
/* PRESETS on a kit track's sound pages: the next kit, as on other engines the next preset (the factory kits, then the
 * user's saved ones; "KIT 3/6 Loom"), loaded at once as a preset is; a run of turns is one undo step (kit_apply's
 * stage, pt 1, runs on within UNDO_RUN_MS). Where it is: the kit picked last while the track still has its name, else
 * the first of that name, else the kit its sounds are (LOOM 156ef246); edited (custom): from the first */
static int kit_have(int k) { return k < NFKITS || user_kit_name[k - NFKITS][0]; }
static int kit_named(int k, const char *nm) { return name_is(k < NFKITS ? kit_name(k) : user_kit_name[k - NFKITS], nm); }
static int kit_at(int trk, int *n)               /* the track's place among the kits there are (-1: custom), *n how many */
{
    int at = -1, k, last = ui.pick_kit % NKITS;
    if (!kit_have(last) || !kit_named(last, proj.trk[trk].name))
        last = -1;
    for (k = 0; k < NKITS && last < 0; k++)
        if (kit_have(k) && kit_named(k, proj.trk[trk].name))
            last = k;
    if (last < 0 && (k = kit_stored(trk)) < NKITS)   /* (no name of one: the kit its sounds are) */
        last = k;
    for (k = 0, *n = 0; k < NKITS; k++)
        if (kit_have(k)) {
            if (k == last)
                at = *n;
            ++*n;
        }
    return at;
}
static int kit_nth(int k)                        /* the k-th of them (-1: none there) */
{
    for (int i = 0; i < NKITS; i++)
        if (kit_have(i) && !k--)
            return i;
    return -1;
}
static void kit_step(int trk, int d)
{
    uint8_t img[KIT_IMG];
    char a[16], t[24];
    int all, at = kit_at(trk, &all), to = list_step(at, d, all), k = kit_nth(to);
    if (k < NFKITS)
        kit_factory(k, img);
    else if (kit_load(k - NFKITS, img) < 0) {
        kit_label(k, t);
        say_no_bs(S_NO_KIT, t);
        act_res = -1;
        return;
    }
    kit_apply(trk, img);
    ui.pick_kit = (uint8_t)k;
    num_s((uint32_t)all, bpe_cat(num_s((uint32_t)to + 1u, bpe_cat(a, S_KIT_4)), S_LIT_21));
    kit_label(k, t);
    say(a, t);
}
static void do_save_kit(void)
{
    uint8_t img[KIT_IMG];
    char nm[NAME_LEN], t[24];
    int trk = sel_trk(), slot = ui.ask_arg % NUSER_KITS;
    memcpy(nm, proj.trk[trk].name, NAME_LEN);
    nm[NAME_LEN - 1] = 0;
    if (!nm[0])
        num_s((uint32_t)slot + 1u, bpe_cat(nm, S_KIT_3));
    kit_pack(proj.trk[trk].par, nm, img);
    if (kit_save(slot, img) != 0) {
        say_not_saved();
        act_res = -1;
        return;
    }
    num_s((uint32_t)slot + 1u, bpe_cat(t, S_K));
    say_bs(S_KIT_SAVED, t);
}
static void act_save_kit(int slot)
{
    if (!is_drum(sel_trk()))
        return;
    ui.ask_arg = (uint8_t)slot;
    if (user_kit_name[slot][0])
        ask_num(S_REPLACE_KIT_K, slot + 1, do_save_kit);
    else
        do_save_kit();
}
static void do_clear_song(void)
{
    undo_arr();
    {
        const uint8_t m = pats.song.meter;       /* (the project's time signature stays) */
        memset(&pats.song, 0, sizeof pats.song);
        pats.song.meter = m;
    }
    ui.name_slot = 0;
    mark_dirty();
    say_bb(S_CLEARED, S_SONG);
}
/* clear a scene; the one playing hands over to the nearest other scene (below first) at once, or, the only one,
 * starts again plain: pattern 1 on every track, nothing muted */
static void act_clear_scene(void)
{
    int n = ui.ask_arg % NSCENE, to = -1;
    char t[16];
    if (n == cur_scene()) {
        if (ui.scene_from < NSCENE && ui.scene_from != n && pats.scene[ui.scene_from].used)
            to = ui.scene_from;                  /* (its key pressed and held: back to the scene before it) */
        for (int d = 1; d < NSCENE && to < 0; d++)
            if (n - d >= 0 && pats.scene[n - d].used)
                to = n - d;
            else if (n + d < NSCENE && pats.scene[n + d].used)
                to = n + d;
    }
    if (to >= 0 && to != ui.scene_from)          /* (back to the scene before its key's press: the press's own
                                                  * switch taken back, the gesture changed nothing that plays, so
                                                  * nor does its undo) */
        undo_handover(n, to);
    else
        undo_arr();
    if (seq.cue == n)
        engine_scene(cur_scene(), SCENE_BAR);    /* (cued: the cue is off) */
    if (n == cur_scene()) {
        if (to < 0) {
            memset(pats.scene[n].pat, 0, sizeof pats.scene[n].pat);   /* (the brain's key stays) */
            pats.scene[n].mute = 0;
            pats.scene[n].weave = 0;
            to = n;
        } else
            pats.scene[n].used = 0;
        engine_scene(to, SCENE_NOW);
        proj.scene = (uint8_t)to;
    } else
        pats.scene[n].used = 0;
    if (pats.scene_mod[n]) {                     /* (ours, S22: as scene_go's; upstream clears it in each branch, the
                                                  * engine's scene change being queued either way) */
        undo_join();
        undo_mod(mod_pat_now(), 0, UNDO_RUN_MS);
        pats.scene_mod[n] = 0;
    }
    mark_dirty();
    num_s((uint32_t)n + 1u, bpe_cat(t, S_S));
    say_bs(S_CLEARED, t);
}
static void act_clear_scene_ask(void)
{
    ui.ask_arg = (uint8_t)cur_scene();
    ui.scene_from = 0xFF;
    ask_num(S_CLEAR_SCENE, cur_scene() + 1, act_clear_scene);
}
/* the slot + 1 whose failed save was said, 0 none: the autosave tries again every few seconds and says it once */
static uint8_t save_said;
static __attribute__((noinline)) void say_save_failed(int rc)
{
    save_said = (uint8_t)(proj_slot + 1u);
    if (rc == -7)                                /* no room, in the project or in the store: a capacity refusal
                                                  * (project.c project_write), not a flash fault */
        say_no_bb(S_NOT_SAVED, S_MEMORY_FULL);
    else
        say_not_saved();
}
static int save_project(int slot)
{
    int rc;
    if (playing() && slot != proj_slot) {
        say_no_bb(S_STOP_FIRST, S_TO_SWITCH_PROJECTS);
        return -1;
    }
    if (rec_live()) {    /* a recording writes the patterns while they are packed: the copy would not match its CRC */
        say_no_bb(S_STOP_RECORDING, S_TO_SAVE);
        return -1;
    }
    rc = project_save(slot);
    if (rc != 0) {
        say_save_failed(rc);
        return rc;
    }
    proj_slot = (uint8_t)slot;
    save_said = 0;
    ui.dirty = 0;
    return 0;
}
static void do_save_slot(void)
{
    char t[16];
    if (save_project(ui.ask_arg) == 0) {         /* (0 alone: a refusal before the write leaves the slot open as it is,
                                                  * so a retry asks again and a save during playback is refused again) */
        num_s((uint32_t)ui.ask_arg + 1u, bpe_cat(t, S_SLOT_2));
        say_bs(S_SAVED, t);
    } else
        act_res = -1;
}
static void act_save_slot(int slot)
{
    ui.ask_arg = (uint8_t)slot;
    if (playing() && slot != proj_slot) {        /* (a slot it cannot write is refused, not asked about: the question
                                                  * is for a project that could be replaced) */
        do_save_slot();
        return;
    }
    if (project_exists(slot) && slot != proj_slot)
        ask_num(S_REPLACE_PROJECT, slot + 1, do_save_slot);
    else
        do_save_slot();
}
/* A load selects the project's track, and a track has different pages (pages.c grp_pages): keep the page when the
 * loaded track has it, else fall back as a track change does (track_select). The MOD track's Lanes page leaves for
 * the page it was reached from (or Steps), and a loaded MOD track takes a track page there or to Lanes */
static void page_after_load(void)
{
    if (ui.page == P_BAND)                       /* (Band keeps its page; its track is one of T1-T8) */
        band_pick();
    if (mod_sel()) {
        if (page_group(ui.page) != G_GLO && ui.page != P_ARRANGE && ui.page != P_SONG && ui.page != P_MOD) {
            ui.mod_from = ui.page;
            ui.page = P_MOD;
        }
        return;
    }
    if (ui.page == P_MOD)
        ui.page = (uint8_t)(ui.mod_from > P_BAND && ui.mod_from != P_MOD ? ui.mod_from : P_STEPS);
    if (grp_index(ui.page) < 0)
        ui.page = (uint8_t)grp_page(page_group(ui.page), 0);
}
static void after_load(void)
{
    band_keep = 0;
    memset(band_picked, 0, sizeof band_picked);
    memset(band_list, 0, sizeof band_list);
    int was = content_kind(sel_trk());           /* (the kind the UI was on: the loaded project selects its own track) */
    bt_keep();                                   /* (Bluetooth stays as it is, whichever project, a restored backup's
                                                  * store too: only the player changes AUDIO TO) */
    audio_to_keep();
    mv_stop();                                   /* (another project: nothing moved, its preview is gone) */
    mv_forget();
    rot_c = 0;                                   /* (and ROTATE's count with it) */
    project_apply();
    apply_brain_loaded();
    for (int t = 0; t < NSEQT; t++)
        weave_apply(t);
    engine_tempo(proj.tempo_x10);
    engine_groove(proj.groove);
    tap_reset();
    uh_clear();                                  /* (local fork: every undo level) */
    ed_end();                                    /* (a step still down, its list and its editor name cells of the
                                                  * project just left: the loaded one's edits start from nothing) */
    in_kind_swap(was, content_kind(sel_trk()));  /* (that slice back to its kind, then every kind's editing state
                                                  * restarts and the loaded project's track's kind is the one on) */
    in_kind_restart(&ui.in);
    for (int k = 0; k < NKINDS; k++)
        in_kind_restart(&kinds[k]);
    page_after_load();
    ui.touched = -1;
}
/* PROJECTS' row for a slot (HOME's list and GLO's); the touch (the slot that opens at power-on) only when `touch`: the audition's
 * reopening makes none */
static __attribute__((noinline)) void say_load_refused(int rc)   /* project_load's rc, not 0 */
{
    if (rc == -3)
        say_no_bb(S_PROJECT_DAMAGED, S_LEFT_AS_IT_WAS);
    else
        say_no_bb(rc == -2 ? S_NEWER_FORMAT : proj_slot >= NPROJ ? S_OLD_FORMAT : S_EMPTY_SLOT, S_DEFAULTS_LOADED);
}
static __attribute__((noinline)) void open_slot(int slot, int touch)
{
    char t[16];
    engine_transport(0);
    engine_panic();
    project_device_get();                        /* (Setup's settings and the theme are the FM-1's, not the project's:
                                                  * they stay, and the touch below keeps them in the slot that opens
                                                  * at power-on) */
    int rc;
    rc = project_load(slot);
    if (rc != 0) {
        project_device_put();
        say_load_refused(rc);
    } else {
        project_device_put();
        num_s((uint32_t)slot + 1u, bpe_cat(t, S_SLOT_2));
        say_bs(S_LOADED, t);
        if (touch)
            project_touch(slot);                 /* (the slot loaded last opens at power-on) */
    }
    if (proj_slot < NPROJ)                       /* (an older format's project: project_load left no slot) */
        proj_slot = (uint8_t)slot;
    after_load();
    save_said = 0;
    ui.dirty = 0;
}
static void do_load_proj(void) { open_slot(ui.ask_arg % NPROJ, 1); }
static uint32_t proj_seed = 1;
static uint32_t rnd_now(void) { return plat_ms() * 2654435761u ^ proj_seed++; }
static void act_random_preset(void)              /* RANDOMIZE PRESET: another of Band's list, never the one it has (its row is
                                                  * dimmed with no other). A turn of a browse of its own, so a step that
                                                  * nothing before or after runs on into: in a take, where band_preset
                                                  * closes none, undo_t says the open one's time is up */
{
    int n;
    const int at = band_at(&n);
    undo_browse = 0;
    undo_t = 0;
    band_preset(1 + (int)(rnd_now() % (uint32_t)(n - (at >= 0))));
    undo_browse = 0;
    undo_t = 0;
}
static void do_random_sounds(void)               /* HOME's RANDOMIZE T2 TO T8: each of them but the kept, the kits and the
                                                  * MIDI tracks another sound of its sound's role (trk_role; none: of its part in a
                                                  * new band), the patterns kept */
{
    uint8_t was[NTRK][NTP_SOUND], old[NTP];
    int xl = 0;
    uint32_t r = rnd_now();
    undo_sounds(1, NTRK - 1);
    for (int t = 1; t < NTRK; t++)               /* (a preset writes that range alone: the par it kept elsewhere it
                                                  * still has, so the sound it had is these bytes over the one it
                                                  * has now) */
        if (rnd_free(t)) {
            const uint8_t *to;
            memcpy(was[t], proj.trk[t].par, NTP_SOUND);
            r = project_random_sound(t, trk_role(t, preset_of(t, -1, NPRESETS)), r);
            to = par_sound(old, t, was[t], 0);
            xl |= xl_drops(t, to);
        }
    if (xl) {                                    /* (the locks it drops, joined to the sound change's stage) */
        undo_join();
        undo_xl(1, NTRK - 1, UXL_SOUND);         /* (a synth's sound for a synth's, each) */
    }
    for (int t = 1; t < NTRK; t++)               /* (the locks its new sound no longer reads the same way) */
        if (rnd_free(t)) {
            x_locks_drop(t, par_sound(old, t, was[t], 0));
            engine_set_all(t);
        }
    ui.preset_own = 0;
    mark_dirty();
    say_bb(S_RANDOMIZED, S_T2_TO_T8);
}
static int band_last = -1;                       /* the band NEW PROJECT drew last (-1: none since power-on) */
static void new_proj_at(int b, int at)           /* a new project, as band b (project.c project_band_apply), in slot at
                                                  * (-1: the first free one; none free, SAVE TO picks one) */
{
    engine_transport(0);
    engine_panic();
    project_defaults();
    project_band_apply(b);
    band_last = b;
    after_load();
    ui.dirty = 1;
    proj_slot = PROJ_NOSLOT;                     /* its slot: the first free one; none free, SAVE TO picks one */
    for (int s = NPROJ - 1; s >= 0; s--)
        if (at >= 0 ? s == at : !project_exists(s))
            proj_slot = (uint8_t)s;
    if (proj_slot < NPROJ) {
        char t[16];
        num_s((uint32_t)proj_slot + 1u, bpe_cat(t, S_SLOT_2));
        say_bs(S_NEW_PROJECT, t);
    } else
        say_bb(S_NEW_PROJECT, S_NO_FREE_SLOT);
}
static void new_proj_band(int b) { new_proj_at(b, -1); }
static void do_new_proj(void)                    /* a band of its own each time, never the last one again */
{
    new_proj_band(project_band_pick(rnd_now(), band_last));
}
static void do_new_proj_here(void)               /* PROJECTS' empty slot's row: a new project there, its own band */
{
    new_proj_at(project_band_pick(rnd_now(), band_last), ui.ask_arg % NPROJ);
}
/* PROJECTS' slot row (LOOM 481c9e7's act_project): an empty slot, a new project there, asked; a saved one, loaded, asked
 * first when the open project has unsaved changes. The open slot's own row loads it again, as its LOAD PROJECT row did here (the
 * unit tools' way to drop a hand edit: tools/demos/device_load.py), where upstream's does nothing */
static int act_project(int slot)
{
    ui.ask_arg = (uint8_t)slot;
    if (!project_exists(slot)) {
        ask_num(S_NEW_PROJECT_IN_PROJ, slot + 1, do_new_proj_here);
        return AR_ASK;
    }
    if (ui.dirty) {
        ask_b(S_LOSE_UNSAVED_CHANGES, do_load_proj);
        return AR_ASK;
    }
    do_load_proj();                              /* (an older slot loaded its defaults: the project is replaced, and the
                                                  * rows close as on any completed load) */
    return AR_DONE;
}
/* REC on a saved project in PROJECTS (LOOM 33d9ff05): deleted, asked first, the list left where it is. The open one:
 * the project used last opens in its place; none left that this build reads, a new one in its slot. Its edits not saved
 * go with it, so the question says it is the open one, and that it has them. Another's: the open project is not touched */
static void do_del_proj(void)
{
    const int slot = ui.ask_arg % NPROJ, open = slot == proj_slot;
    char t[12];
    if (open) {
        engine_transport(0);
        engine_panic();
    }
    num_s((uint32_t)slot + 1u, bpe_cat(t, S_PROJECT_N));
    if (project_delete(slot)) {
        say_no_bs(S_NOT_DELETED, t);
        return;
    }
    if (open) {
        const int next = project_last_slot();
        uint16_t tx;
        uint8_t ns;
        if (project_slot_info(next, &tx, &ns) && tx)   /* (0: one it cannot read) */
            open_slot(next, 1);
        else
            new_proj_at(project_band_pick(rnd_now(), band_last), slot);
    }
    say_bs(S_DELETED, t);
    ui.undo_tip = 0;                             /* (undo has edits, not projects) */
}
static void act_del_proj(int slot)
{
    if (playing() || rec_live()) {
        say_no_bb(S_STOP_FIRST, S_TO_DELETE);
        return;
    }
    ui.ask_arg = (uint8_t)slot;
    ask_num(slot != proj_slot ? S_DELETE_PROJECT : ui.dirty ? S_DELETE_OPEN_UNSAVED_PROJECT : S_DELETE_OPEN_PROJECT,
            slot + 1, do_del_proj);
}
static void act_remove_note(int row)             /* a step: the note or sound its row names off it (the row keeps that
                                                  * number: the random player's rows all say "slot") */
{
    int trk = sel_trk(), pt;
    const int s = step_shown(ed_first());
    const step_t *rd = pst(tpat(trk), s);
    step_t *st;
    const int note = row >= 0 && row < lst.n ? lst.row[row].note : 0;
    int has = 0;
    if (!note)
        return;
    if (is_drum(trk)) {                          /* the row's sound on the step */
        if (note > NDRUM || !kit_has(rd, note) || (pt = pat_edit(trk, UNDO_RUN_MS)) < 0)
            return;
        st = pstw(&pats.pat[trk][pt], s);
        kit_toggle(st, note);
        hit_sound_off(trk, pt, s, note - 1);
        step_fresh_if_empty(st);
        ui.in.held_used = 1;
        mark_dirty();
        say_bs(S_REMOVED, DL_SOUND_NAME[note - 1]);
        return;
    }
    for (int i = 0; i < SN; i++)                 /* (the row is the step's, unless it went stale: no note, nothing) */
        has |= rd->note[i] == note;
    if (!has || (pt = pat_edit(trk, UNDO_RUN_MS)) < 0)
        return;
    st = pstw(&pats.pat[trk][pt], s);
    step_toggle_note(st, (uint8_t)note);
    step_fresh_if_empty(st);
    ui.in.held_used = 1;
    mark_dirty();
    say_bs(S_REMOVED, 0);
}
/* ---- Bluetooth (bt.c): audio on or off, the lists' rows, and every frame what changed */
static void bt_midi_set(int on)                  /* GLO's BT MIDI: off ends its links and stops advertising (the audio
                                                  * goes on: the radio stays up for it) */
{
    bt.midi = (uint8_t)(on != 0);
    bt_keep();
    mark_setting();
    if (!on && lst.bt == 2)
        list_end();
    if (on || bt.radio_ready)                    /* during startup bt_poll applies MIDI off once the radio is ready */
        plat_ble_enable(on);
}
static void bt_list(int which)                   /* GLO's AUDIO DEVICE or MIDI DEVICE, SEL: its list */
{
    int r;
    if (which == 2 && plat_ble_linked() && !btdev_busy()) {   /* (one Bluetooth MIDI link at a time) */
        say_no_bb(S_NO_DEVICE, S_COMPUTER_CONNECTED);
        return;
    }
    lst.bt = (uint8_t)which;
    lst.sel = lst.top = 0;
    lst.hold = 0;
    ui.pick_bt = 0;
    bt.t0 = plat_ms();
    list_build();                                /* (on the row it had, else the first past the note) */
    r = list_mem_find(list_key());
    if (r >= 0)
        lst.sel = (uint8_t)r;
    else
        list_first();
    list_scroll(1);
}
static void do_bt_forget(void)
{
    int i = ui.ask_arg;
    char nm[17];
    if (!BTA(known)(i, nm)) {
        act_res = -1;                            /* (it went away under the question: nothing to forget) */
        return;
    }
    if (i == bt.cur && BTA(state)() != PLAT_BTA_OFF)
        BTA(hangup)();                           /* (the device forgotten plays no more) */
    BTA(forget)(i);
    bt.cur = (uint8_t)(i < bt.cur ? bt.cur - 1 : i == bt.cur ? 0 : bt.cur);
    say_bs(S_FORGOTTEN, nm);
}
/* A device's row, SEL (or SAVE): connect it. 1: the radio or the device took the request (what became of it is said
 * as the radio reports it, so a link that fails later only reports and leaves the list it was asked from); 0: nothing
 * was asked - a row that no longer names a device, the radio not up, or the computer's link - and the list stays */
static int bt_row(void)
{
    char nb[BPE_STR_MAX + 1];
    const char *nm = row_name(lst.sel, nb);
    int j = (int)((nm - bt_nm[0]) / (int)sizeof bt_nm[0]);
    if (j < 0 || j >= BT_ROWS)
        return 0;
    if (lst.bt == 2) {
        btdev_choose(j);
        if (btdev_save() == BTDEV_CONNECTING) {
            say_bs(S_CONNECTING_3, btdev_name());
            return 1;
        }
        say_no_bb(S_NO_DEVICE, S_SEARCH_AGAIN);
        return 0;
    }
    if (audio_blk_owner() != 1) {                /* (the block is not Bluetooth's yet: the radio is not up) */
        say_no_bb(S_BT_AUDIO, S_NOT_READY);
        return 0;
    }
    if (bt_ix[j] & 0x80) {                       /* a remembered device: the platform makes the one it pages the last
                                                  * one, so the row that names it is index 0's */
        if (BTA(reconnect)(bt_ix[j] & 0x7F) < 0) {
            say_no_bb(S_BT_AUDIO, S_NOT_READY);
            return 0;
        }
        bt.cur = 0;
    } else {
        bt.cur = 0;                              /* (a new one becomes the last one) */
        BTA(pick)(bt_ix[j]);
    }
    say_bs(S_CONNECTING_3, bt_nm[j]);
    return 1;
}
static void bt_poll(void)
{
    int st, pk, up, ev;
    if (!lst.open)
        lst.bt = 0;
    up = lst.open ? lst.bt : 0;
    if (!bt.radio_ready && plat_ble_radio() == BLE_READY) {   /* plat_ble_state reads OFF with BT MIDI off */
        bt.radio_ready = 1;
        if (!bt.midi)                            /* Bluetooth MIDI was off: off again (fm1-base starts it at every
                                                  * power-on; the radio stays up for the audio) */
            plat_ble_enable(0);
    }
    audio_poll();                                /* AUDIO TO: the knob's value, the block, the radio */
    if (up == 1 && audio_to() != AT_BT) {        /* the choice left Bluetooth: no devices to pick */
        list_end();
        up = 0;
    }
    if (up == 1 && audio_blk_owner() == 1 && !bt.looked) {   /* the audio list is up and the radio is Bluetooth's: look
                                                  * (not while a device is linked) */
        bt.looked = 1;
        st = BTA(state)();
        if (!bt_linking(st) && st != PLAT_BTA_STREAMING)
            BTA(scan)(1);
    } else if ((up != 1 || audio_blk_owner() != 1) && bt.looked) {   /* closed, or the radio going: stop looking */
        bt.looked = 0;
        if (BTA(state)() == PLAT_BTA_SCANNING)
            BTA(scan)(0);
    }
    bt.list = (uint8_t)up;
    st = BTA(state)();
    if (st != bt.was) {
        char nm[17];
        if (!BTA(known)(bt.cur, nm))
            nm[0] = 0;
        if (st == PLAT_BTA_STREAMING)
            say_bs(S_BT_AUDIO, nm);
        else if (st == PLAT_BTA_REFUSED)
            say_no_bb(S_BT_AUDIO, S_REFUSED);
        else if (st == PLAT_BTA_FAILED && (bt_linking(bt.was) || bt.was == PLAT_BTA_STREAMING))
            say_no_bb(S_BT_AUDIO, bt.was == PLAT_BTA_STREAMING ? S_LOST_FM_1 : S_NO_ANSWER);
        bt.was = (uint8_t)st;
    }
    btdev_page(up == 2);                         /* the MIDI devices: looked for while their list is up */
    while ((ev = btdev_event()) != BTDEV_NONE)
        if (ev == BTDEV_CONNECTED)
            say_bs(S_CONNECTED_2, btdev_name());
        else if (ev == BTDEV_NO_ANSWER || ev == BTDEV_LOST)
            say_no(btdev_word(ev), btdev_name());
    if (up == 2 && plat_ble_linked() && !btdev_busy()) {   /* a computer connected meanwhile: no devices */
        list_end();
        say_no_bb(S_NO_DEVICE, S_COMPUTER_CONNECTED);
    }
    pk = BT_PASSKEY();
    if (pk != bt.pin) {                          /* the pairing code, said digit by digit (the header shows it) */
        bt.pin = pk;
        if (pk >= 0) {
            char t[12];
            for (int i = 5, v = pk; i >= 0; i--, v /= 10)
                t[2 * i] = (char)('0' + v % 10), t[2 * i + 1] = ' ';
            t[11] = 0;
            sp_msg("PIN", t, ANN_NOW);
        }
    }
}

/* What a picked row's action did: completed (AR_DONE: the list's exit is the caller's, where a project's rows close
 * every level and the rest go up one), stayed (AR_STAY: refused, done in place, a lane picked, a child list opened) or
 * asked a question (AR_ASK: the list waits under it). act_res says whether a fallible operation within it refused */
static int action_run(int a)
{
    if (a == A_CLEAR)
        a = A_CLEAR_NOTES + ui.pick_clear % 3u;
    if (pick_sets(a))                            /* (ALGORITHM sets them; SEL leaves the list) */
        return AR_STAY;
    song_t *sg = &pats.song;
    int cur = ui.name_slot <= sg->len ? ui.name_slot : sg->len;
    switch (a) {
    case A_MOD_REMOVE: case A_MOD_CLEAR: {       /* the lane picked: gone, or its values */
        const int l = mod_lane_now();
        char t[24];
        if (l < 0)
            return AR_STAY;
        mod_tgt_name(lane_mod_tgt(&pats.lane[l]), pats.lane[l].param, t);
        undo_mod(lane_mod_pat(&pats.lane[l]), 1, UNDO_RUN_MS);   /* (ours, S22) */
        if (a == A_MOD_REMOVE) {
            lclear(l);
            if (ui.mod_lane)
                ui.mod_lane--;
        } else
            memset(pats.lane[l].val, LOCK_NONE, PAGE_STEPS);
        mod_edited();
        say_bs(a == A_MOD_REMOVE ? S_REMOVED : S_CLEARED, t);
        break;
    }
    case A_MOD_LANE: {                           /* SEL on a lane's row: that lane picked (its REMOVE and CLEAR) */
        uint8_t ix[NMODL];
        char t[24], w[8];
        const int i = mod_row_lane(), n = mod_lanes_now(ix);
        if (i >= n)
            return AR_STAY;
        ui.mod_lane = (uint8_t)i;
        mod_tgt_name(lane_mod_tgt(&pats.lane[ix[i]]), pats.lane[ix[i]].param, t);
        num_s((uint32_t)i + 1u, bpe_cat(w, S_LANE));
        say(w, t);
        return AR_STAY;                          /* (the list stays: this lane's actions under its name) */
    }
    case A_MOD_ADD: {
        int pg, p = mod_pick_param(&pg);
        if (p < 0) {
            say_no_bb(S_NO_KNOB, S_PICK_A_PAGE_AND_KNOB);   /* (ours: upstream's "choose a page and a knob" is wider than our header) */
            return AR_STAY;
        }
        return mod_add(mod_pick_tgt(), p) ? AR_DONE : AR_STAY;   /* (a full pool said why: the row stays) */
    }
    case A_MOD_LEARN: case A_MOD_TLEARN:          /* the next knob turned by hand: a new lane's target, or the
                                                  * lane picked's */
        ui.mod_learn = a == A_MOD_LEARN ? 1 : 2;
        say_bb(S_LEARN, S_TURN_A_KNOB_ON_ANY_PAGE);
        break;
    case A_CLEAR_NOTES: case A_CLEAR_LOCKS: case A_CLEAR_BOTH:
        if (a == A_CLEAR_NOTES && sel_trk() == AUX_WEAVE) {            /* WEAVE: the scene's weave pattern, empty */
            wvpat_t *wp = &pats.weave[pats.scene[cur_scene()].weave % NPATT];
            undo_arr();
            memset(wp->st, 0, sizeof wp->st);
            mark_dirty();
            say_bb(S_CLEARED, S_WEAVES);
            break;
        }
        if (a != A_CLEAR_LOCKS)
            act_clear_notes();
        if (act_res < 0)                         /* ("-": NO PATTERN said once, nothing cleared) */
            break;
        if (a != A_CLEAR_NOTES)
            act_clear_locks();
        if (act_res < 0)
            break;
        say_bb(S_CLEARED, CLEAR_WHAT[a - A_CLEAR_NOTES]);
        break;
    case A_COPY_PAT: case A_COPY_BAR: case A_COPY_STEP:
        clip_trk = (uint8_t)sel_trk();
        clip_pat = (uint8_t)cur_pat(sel_trk());
        clip_kind = a == A_COPY_PAT ? CK_PAT : a == A_COPY_BAR ? CK_BAR : CK_STEP;
        clip_from = (uint8_t)(a == A_COPY_BAR ? ui.in.bar * 16 : a == A_COPY_STEP ? step_shown(ed_first()) : 0);
        clip_ok = 1;
        ui.in.tap_copy = 0;                         /* (a copy from the menu is not what a tap writes: only the hold
                                                  * arms that, and a menu copy replaces the clipboard) */
        ui.in.held_used = 1;
        say_bb(S_COPIED, a == A_COPY_PAT ? S_PATTERN_2 : a == A_COPY_BAR ? S_BAR_2 : S_STEP);
        break;
    case A_PASTE_PAT: act_paste_pat(); break;
    case A_CLEAR_STEP_LOCKS: step_clear_locks_held(); break;
    case A_CLEAR_STEP: step_clear_held(); break;
    case A_CLEAR_SOUND: {                        /* a kit: the key shown off every step of the pattern, its settings
                                                  * and pitch on them with it (LOOM c354626b). Every step it has: as far
                                                  * as the pattern or its own length goes, whichever is longer (a drum's
                                                  * own length, LANE_DLEN, may hold steps past a shortened pattern) */
        const int trk = sel_trk(), pt = cur_pat(trk), snd = ui.in.dsound % NDRUM;
        tpat_t *tp = &pats.pat[trk][pt];
        const int own = drum_len(pats.lane, trk, pt, snd), len = own > tp_len(tp) ? own : tp_len(tp);
        int n = 0, lanes = 0, mine = 0;
        if (!is_drum(trk))
            break;
        for (int k = 0; k < NLANE; k++)          /* the undo's room: a pattern past UNDO_LANES has a stage without its
                                                  * locks, so the sound's settings and pitch would not come back (the
                                                  * paste's CAP_UNDO) */
            if (pats.lane[k].used && pats.lane[k].trk == trk && pats.lane[k].pat == pt) {
                lanes++;
                mine |= pats.lane[k].param == LANE_HIT0 + (unsigned)snd || pats.lane[k].param == LANE_TUNE0 + (unsigned)snd;
            }
        if (mine && lanes > UNDO_LANES) {
            say_no_bb(S_CAN_T_CLEAR, S_CLEAR_LOCKS_FIRST);
            act_res = -1;
            return AR_STAY;
        }
        if (pat_edit(trk, UNDO_RUN_MS) < 0) {     /* (pt: the pattern it returns, read before it for the preflight) */
            act_res = -1;
            return AR_STAY;
        }
        for (int s = 0; s < len; s++) {
            if (!kit_has(pst(tp, s), snd + 1))
                continue;
            step_t *st = pstw(tp, s);
            kit_toggle(st, snd + 1);
            hit_sound_off(trk, pt, s, snd);
            step_fresh_if_empty(st);
            n++;
        }
        if (n)
            mark_dirty();
        say_bs(n ? S_CLEARED : S_NOTHING_TO_CLEAR, DL_SOUND_NAME[snd % DL_NSOUND]);
        break;
    }
    case A_PASTE_BAR: case A_PASTE_STEP: case A_PASTE_LOCKS: act_paste(a == A_PASTE_LOCKS); break;
    case A_WEAVE: act_keep_weave(); break;
    case A_ROTATE: {                             /* (its steps one undo) */
        int r = pick_amount(ui.pick_rot);
        char t[12];
        mv_end();                                /* (a stage of its own: the knob goes on from it) */
        if (!pat_rotate(r, 0xFF)) {
            mv_end();                            /* (nothing moved: its stage goes, the history as it was) */
            return AR_STAY;                      /* (refused: it said why, and the list keeps its row) */
        }
        num_s((uint32_t)(r < 0 ? -r : r), bpe_cat(t, r < 0 ? S_LEFT : S_RIGHT));
        say_bs(S_ROTATED, t);
        break;
    }
    case A_SHIFT: {
        int v = pick_amount(ui.pick_shift);
        char t[12];
        if (pattern_shift(sel_trk(), v, 0)) {
            num_s((uint32_t)(v < 0 ? -v : v), bpe_cat(t, v < 0 ? S_LIT_10 : S_LIT_5));
            say_bs(S_SHIFTED, t);
        } else
            act_res = -1;                        /* (a kit, or a note out of range: it said why) */
        break;
    }
    case A_PASTE:
        if (ui.pick_paste & 1u)
            act_paste(1);
        else if (clip_kind == CK_BAR)
            act_paste(0);
        else
            act_paste_pat();
        break;
    case A_COPY_EMPTY: act_copy_empty(); break;
    case A_COPY_SOUND: snd_clip = (uint8_t)(sel_trk() + 1); say_bb(S_COPIED, is_drum(sel_trk()) ? S_KIT_2 : S_SOUND_2); break;
    case A_PASTE_SOUND: act_paste_sound(); break;
    case A_COPY_KEY:
        key_clip = (uint8_t)(sel_trk() + 1);
        key_clip_k = (uint8_t)(ui.in.dsound % DL_NSOUND);
        say_bs(S_COPIED, DL_SOUND_NAME[key_clip_k]);
        break;
    case A_PASTE_KEY: act_paste_key(); break;
    case A_COPY_SCENE: {
        char t[8];
        scene_clip = (uint8_t)(cur_scene() + 1);
        num_s((uint32_t)scene_clip, bpe_cat(t, S_S));
        say_bs(S_COPIED, t);
        break;
    }
    case A_PASTE_SCENE: act_paste_scene(); break;
    case A_CLEAR_BAR: act_clear_bar(); break;
    case A_DUP_BAR: act_dup_bar(); break;
    case A_DEL_BAR: act_del_bar(); break;
    case A_DOUBLE: act_double(); break;
    case A_ENGINE: {                             /* another engine: its first sound */
        int f = preset_first(ui.pick_engine);
        set_tp(sel_trk(), TP_ENGINE, ui.pick_engine);
        if (f >= 0) {
            preset_apply(sel_trk(), f);
            ui.preset_i = (uint16_t)f;
        }
        say_bs(S_ENGINE, EG_NAME[ui.pick_engine % NENGINE]);
        break;
    }
    case A_EFFECT: {                             /* a slot list's effect (its row's): the one the page holds is already in
                                                  * use, and one the pool would refuse says NO MEMORY (1482b9e) */
        const int pg = list_slot_pg();
        int ef = -1;
        char nb[BPE_STR_MAX + 1];
        for (int i = 0; i < NEF; i++)
            if (s_eq(row_name(lst.sel, nb), EFX[i].name)) {
                ef = i;
                break;
            }
        if (ef < 0)
            return AR_STAY;
        if (s_eq(lst.row[lst.sel].val, "no memory")) {
            say_no_bs(S_NO_MEMORY, EFX[ef].name);
            return AR_STAY;
        }
        slot_pick(pg, ef, ef == EF_REVERB ? EFX[EF_REVERB].xdef[0] : 0);
        break;                                   /* (a pick completed: the list goes up one; a refusal stayed) */
    }
    case A_PRESET:
        if (preset_at(ui.pick_preset % NPRESETS)) {
            load_preset(sel_trk(), preset_at(ui.pick_preset % NPRESETS));
            ui.preset_i = ui.pick_preset;
            say_bs(S_PRESET, preset_at(ui.pick_preset % NPRESETS)->name);
        }
        break;
    case A_SCRAMBLE: act_scramble(); say_bs(S_SCRAMBLED, 0); break;
    case A_SAVE_PRESET: act_save_preset(ui.pick_slot % NUSER_PRESETS); return ui.ask ? AR_ASK : AR_DONE;
    case A_KIT:                                  /* (heard already: kept as it is; else loaded now; custom: back) */
        if (ui.pick_kit >= NKITS) {
            if (kaud.on && kaud.soon)
                kit_custom();
        } else if (!kaud.on || kaud.soon) {
            if (kaud.on && !kit_unvisit())
                kaud.on = 0;
            act_kit(ui.pick_kit % NKITS);
        }
        kaud.on = kaud.soon = 0;
        break;
    case A_SAVE_KIT: act_save_kit(ui.pick_kslot % NUSER_KITS); return ui.ask ? AR_ASK : AR_DONE;
    case A_INIT:
        undo_sound(sel_trk());
        sound_reset(proj.trk[sel_trk()].par, proj.trk[sel_trk()].par[TP_ENGINE], is_drum(sel_trk()));
        memset(proj.trk[sel_trk()].name, 0, NAME_LEN);
        engine_set_all(sel_trk());
        mark_dirty();
        say_bs(S_RESET, EG_NAME[proj.trk[sel_trk()].par[TP_ENGINE] % NENGINE]);
        break;
    case A_REMOVE_NOTE: act_remove_note(lst.sel); break;
    case A_INSERT_SLOT: case A_DUP_SLOT: {
        int dup = a == A_DUP_SLOT;
        if (dup && cur >= sg->len) {
            say_no_bs(S_NO_SLOT_HERE, 0);
            return AR_STAY;
        }
        if (sg->len >= NSONG) {
            say_no_bb(S_SONG_FULL, S_64_SLOTS_AT_MOST);
            return AR_STAY;
        }
        int at = cur + dup;
        undo_arr();
        for (int i = sg->len; i > at; i--)
            sg->slot[i] = sg->slot[i - 1];
        if (dup)
            sg->slot[at] = sg->slot[cur];
        else {
            sg->slot[at].scene = (uint8_t)cur_scene();
            sg->slot[at].rep = at ? sg->slot[at - 1].rep : SONG_REP_DEF;
            sg->slot[at].rise = 0;
            slot_tail_set(&sg->slot[at], 0);
        }
        sg->len++;
        song_edited(at, 1);
        ui.name_slot = (uint8_t)at;
        mark_dirty();
        say_bb(dup ? S_DUPLICATED : S_INSERTED, dup ? S_SLOT : S_THIS_SCENE);
        break;
    }
    case A_DELETE_SLOT:
        if (cur >= sg->len) {
            say_no_bs(S_NO_SLOT_HERE, 0);
            return AR_STAY;
        }
        undo_arr();
        for (int i = cur; i + 1 < sg->len; i++)
            sg->slot[i] = sg->slot[i + 1];
        sg->len--;
        song_edited(cur, 0);
        mark_dirty();
        say_bb(S_DELETED, S_SLOT);
        break;
    case A_CLEAR_SONG: ask_b(S_CLEAR_THE_SONG, do_clear_song); return AR_ASK;
    case A_PLAY_SONG:                            /* (from the top: slot 1) */
        if (!pats.song.len) {                    /* (refused on its own row: the page, the slot and the transport are
                                                  * not touched, and the line is the refusal alone) */
            say_no_bs(S_NO_SONG, 0);
            return AR_STAY;
        }
        ui.page = ui.pg_last[0] = P_SONG;        /* (HOME's page last used) */
        ui.name_slot = 0;
        if (playing())
            engine_transport(0);
        play_press();
        break;
    case A_PROJ1: case A_PROJ1 + 1: case A_PROJ1 + 2: case A_PROJ1 + 3: case A_PROJ1 + 4: case A_PROJ1 + 5:
    case A_PROJ1 + 6: case A_PROJ_LAST:
        return act_project(a - A_PROJ1);
    case A_NEW_PROJ: ask_b(S_NEW_PROJECT_2, do_new_proj); return AR_ASK;
    case A_RANDOM_PRESET: act_random_preset(); break;
    case A_RANDOM_SOUNDS: ask_b(S_NEW_SOUNDS_ON_T2_TO_T8, do_random_sounds); return AR_ASK;
    case A_SAVE_TO: act_save_slot(ui.pick_save % NPROJ); return ui.ask ? AR_ASK : AR_DONE;
    case A_GO_FX1: case A_GO_FX2:                /* Sends: FX I's or FX II's page, GLO's */
        ui.page = ui.pg_last[G_GLO] = (uint8_t)(a == A_GO_FX1 ? P_FX1 : P_FX2);
        ui.touched = -1;
        break;
    case A_CLEAR_SCENE: act_clear_scene_ask(); return AR_ASK;
    case A_PANIC: engine_panic(); say_bs(S_ALL_NOTES_OFF, 0); break;
    case A_BT_ADEV:
        if (audio_to() != AT_BT) {
            say_no_bb(S_AUDIO_DEVICE, S_CHOOSE_BT_FIRST);
            return AR_STAY;
        }
        bt_list(1);
        return AR_STAY;
    case A_BT_DEVICE:
        if (!bt.midi) {
            say_no_bb(S_BT_MIDI_OFF, S_TURN_IT_ON_FIRST);
            return AR_STAY;
        }
        bt_list(2);
        return AR_STAY;
    case A_BT_DEV: return bt_row() ? AR_DONE : AR_STAY;   /* (accepted: up to BLUETOOTH on its DEVICE row) */
    case A_BT_LOOK:
        if (audio_blk_owner() != 1)              /* (the radio is the arbiter's: no scan without it) */
            return AR_STAY;
        if (bt_linking(BTA(state)()) || BTA(state)() == PLAT_BTA_STREAMING)
            BTA(hangup)();                       /* (looking ends the link: the radio does one or the other) */
        BTA(scan)(1);
        say_bb(S_LOOKING, S_FOR_DEVICES);   /* (short: two bold parts must fit the header's 232 px) */
        lst.hold = 1;                            /* (the restart drops the found rows: this one stays picked) */
        return AR_STAY;
    case A_BT_FORGET: {
        char q[32], nm[17];
        if (!BTA(known)(ui.pick_bt, nm))
            return AR_STAY;
        ui.ask_arg = ui.pick_bt;
        bpe_cat(s_cat(bpe_cat(q, S_FORGET), nm), S_LIT_8);
        ask(q, do_bt_forget);
        return AR_ASK;
    }
    case A_BT_DISCONNECT:
        if (btdev_save() == BTDEV_LET_GO) {
            say_bs(S_DISCONNECTED, btdev_name());
            return AR_DONE;                      /* (up to BLUETOOTH on MIDI DEVICE) */
        }
        return AR_STAY;
    default: return AR_STAY;
    }
    return AR_DONE;
}
/* SEL on the row picked: open its child, or run it and leave the lists as what it did says (a setting or a knob goes
 * up one, as ALGORITHM changed it; a completed action goes up one; the project's rows close every level; a refusal
 * stays on its row) */
static void list_sel(void)
{
    int r, a;
    list_build();
    if (!lst.n)
        return;
    if (lst.row[lst.sel].off) {                      /* (there, but not now: why) */
        char nb[BPE_STR_MAX + 1];
        say_no(row_name(lst.sel, nb), lst.row[lst.sel].val);
        return;
    }
    if (lst.row[lst.sel].kind == LK_MENU) {
        list_enter(lst.row[lst.sel].id);
        return;
    }
    if (lst.row[lst.sel].kind == LK_KNOB && lst.row[lst.sel].id == (P_LFO << 2 | 3) && lfo_aims(proj.trk[sel_trk()].par)) {
        list_enter(SM_LFOT);                         /* the LFO's TARGET: all of them, on the one in use */
        for (int r = 0; r < lst.n; r++)
            if (lst.row[r].val[0] == 'i')
                lst.sel = (uint8_t)r;
        list_scroll(1);
        return;
    }
    if (lst.sub == SM_LFOT) {                        /* one picked: the LFO moves it */
        const uint8_t *par = proj.trk[sel_trk()].par;
        int m, x, nth = 0;
        for (int i = 0; i < lst.sel; i++)        /* (the row's place among them: two may have one name) */
            nth += lst.row[i].kind == LK_ACTION;
        for (int i = 0; i < NLFO_TARGET; i++)
            if (lfo_target_at(par, i, &m, &x) && !nth--) {
                lfo_put(sel_trk(), is_midi(sel_trk()) ? par[TP_LDEST] : m | (par[TP_LDEST] & LD_FREE), x);
                break;
            }
        list_back();
        return;
    }
    if (lst.row[lst.sel].kind == LK_KNOB || (lst.row[lst.sel].kind == LK_PICK && pick_sets(lst.row[lst.sel].id))) {
        list_back();                                 /* (a setting or a knob: ALGORITHM changed it; SEL goes up one,
                                                      * and at the top that closes the list) */
        return;
    }
    a = lst.row[lst.sel].id;
    if (lst.row[lst.sel].kind == LK_ACTION && list_key() < 0 && !lst.bt && a != A_REMOVE_NOTE)
        held_act = (uint8_t)a;
    if (lst.row[lst.sel].kind != LK_ACTION && lst.row[lst.sel].kind != LK_PICK)
        return;
    act_res = 0;
    pend_act = (uint8_t)a;
    pend_list = 1;                               /* (a question asked here is this row's: it waits under the list) */
    r = action_run(a);
    if (r == AR_DONE && act_res == 0)
        list_done(a);
    if (!ui.ask)
        pend_list = 0;                           /* (no question kept the row: the next one is its own) */
}

/* ------------------------------------------------------------- input --- */
static void save_key(int k)
{
    int w = ui.knote[k];
    if (w > 15)
        return;
    if (ui.page >= P_ENGINE && ui.page <= P_PLAYERS3 && ui.page != P_THROWS && !is_aux(sel_trk())) {
        act_save_preset(w);
        return;
    }
    if (w >= NPROJ) {
        say_no_bb(S_EIGHT_SLOTS, S_WHITE_KEYS_1_TO_8);
        return;
    }
    act_save_slot(w);
}
static void input(void)
{
    uint32_t btn = plat_buttons(), keys = tk_keys, ch, i;   /* (the keys as the tick saw them: app_tick) */
    int32_t e, ev[NE];
    int sel0;                                    /* (the steps an editor owned when this pass began) */
#ifdef PLAT_HOST
    dirty_ok = 0;                                /* (the guard: a frame's marks need a stage of the same frame) */
#endif
    sel0 = ui.in.sel != 0;
    ed_check();                                  /* (a context that moved between frames, before this pass's input is
                                                  * dispatched: the press is the new context's) */
    ch = btn ^ ui.btn;
    ui.btn = btn;
    if (ch || keys != ui.keys) {
        sp_in_t = plat_ms();
        ui.in_n++;
    }
    for (i = 0; i < NB; i++) {
        uint32_t m = 1u << i;
        int hold = i != B_PLAY;
        if (!(ch & m))
            continue;
        if (btn & m) {
            ui.any_btn = 1;
            ui.card = 0;
            ui.btn_used |= btn & ~m;
            ui.btn_used &= ~m;
            ui.btn_t[i] = plat_ms();
            if (i == B_SEL)
                ui.sel_pattern = !ed_steps() && !lst.open && !ui.ask && !sel0;
            if (i == B_HOME && ui.ask) {
                ask_end(0);
                ui.btn_used |= m;
                continue;
            }
            if ((i == B_OCTDN || i == B_OCTUP) && glo_held() && !ui.ask) {   /* (local fork: upstream's HOME +
                                                                              * REC / PLAY) */
                do_undo(i == B_OCTUP);
                ui.btn_used |= m | 1u << B_GLO;
                continue;
            }
            if (i == B_REC && list_proj() >= 0) {   /* PROJECTS: REC deletes the one chosen (asked: REC again is nothing) */
                if (!ui.ask)
                    act_del_proj(list_proj());
                ui.btn_used |= m;
                continue;
            }
            if (i == B_PLAY && (ui.btn >> B_SEL & 1u) && !ui.ask) {   /* SEL held + PLAY: every sound stops at once
                                                  * (the song plays on; upstream f5dd18c) */
                engine_panic();
                say_bs(S_ALL_NOTES_OFF, 0);
                ui.btn_used |= m | 1u << B_SEL;
                continue;
            }
            if (i == B_PLAY && glo_held()) {    /* (ours) GLO + PLAY: the song from its start, from any page — the
                                                 * Song page's PLAY without leaving the page; a question keeps both
                                                 * (never the ordinary PLAY, which honours a held REC) */
                if (!ui.ask)
                    song_play(1);
                ui.btn_used |= m | 1u << B_GLO;
                continue;
            }

            /* the editor buttons, after the top layer's own controls: a list open keeps every button of its page for
             * itself (SEQ closes only the list; any other turns the page and ends the editor under it) */
            if (!lst.open && !ui.ask && ui.in.held && !ui.in.ed && ui.in.edpg &&
                ui.kmode[WHITE_K[ui.in.held_first]] == KM_STEP && PAGE_BTN[page_group(ui.page)].btn == i) {
                /* Only a plain kit step can latch, never a selection key left down by a closed list.
                 * Keep the temporary page even when SELECT has turned it away from the page shown. */
                ui.page = ui.in.edpg - 1;
                ed_open(ED_LOCK, ui.in.edpg);
                ui.in.held_used = 1;
                ui.touched = -1;
                ui.btn_used |= m;
                continue;
            }
            if (!lst.open && !ui.ask && ed_steps() && (steps_page(ui.page) || ui.in.ed) && i == B_ARP &&
                is_seqt(sel_trk())) {                /* the steps' tricks: they stay open past the release */
                ed_open(ED_TRICK, 0);
                ui.in.held_used = 1;
                ui.touched = -1;
                ui.btn_used |= m;
                continue;
            }
            if (!lst.open && !ui.ask && (ui.in.held || ui.in.sel) && steps_page(ui.page) &&
                (i == B_EDIT || i == B_ENV || i == B_FX || i == B_LFO) && !is_aux(sel_trk())) {
                ed_open(ED_LOCK, 1 + (i == B_EDIT ? P_ENGINE : i == B_ENV ? P_ENV
                                      : i == B_FX ? (is_drum(sel_trk()) ? P_SENDS : P_CHARACTER) : P_LFO));
                if (is_drum(sel_trk())) {           /* a kit's locks reach the key the step plays: the one shown
                                                     * if the step has it, else the step's first */
                    const step_t *st = pst(tpat(sel_trk()), step_shown(ed_first()));
                    if (!kit_has(st, ui.in.dsound + 1) && kit_first(st))
                        ui.in.dsound = (uint8_t)(kit_first(st) - 1);
                }
                ui.in.held_used = 1;
                ui.touched = -1;
                ui.btn_used |= m;
                continue;
            }
            if (!lst.open && !ui.ask && ui.page == P_STEPS && i == B_SEQ && is_seqt(sel_trk()) &&
                !is_drum(sel_trk()) && (ui.in.held || ui.in.sel)) {   /* chord mode: the keys write onto the steps, and
                                                         * it stays past their release; HOME turns it off (Q2) */
                if (ui.in.ed == ED_CHORD) {          /* (a repeated tap: nothing changes, the press and its release
                                                      * consumed) */
                    ui.btn_used |= m;
                    continue;
                }
                ed_open(ED_CHORD, 0);
                say_bb(ui.in.chord_pool ? S_POOL : S_CHORD, S_ON);
                ui.in.held_used = 1;
                ui.touched = -1;
                ui.btn_used |= m;
                continue;
            }
            if (i == B_REC)
                rec_cin_auto = 0;
            if (i == B_REC && playing() && !ui.ask && !home_held()) {   /* (HOME held: its keys tap, so a take
                                                                          * started here records nothing and, in
                                                                          * REPLACE, would only clear steps) */
                rec_down();
                continue;
            }
            if (!hold)
                button_down((int)i);
        } else {
            if (ui.card == i + 1u)
                ui.card = 0;
            if (i == B_REC)
                rec_cin_auto = 0;
            if (i == B_REC && ui.rec_held) {
                rec_up();
                continue;
            }
            if (hold && !(ui.btn_used & m))
                button_up((int)i);
        }
    }
    if ((btn & (1u << B_OCTDN | 1u << B_OCTUP)) == (1u << B_OCTDN | 1u << B_OCTUP))
        ui.btn_used |= 1u << B_OCTDN | 1u << B_OCTUP;
    holds();
    ch = keys ^ ui.keys;
    ui.keys = keys;
    for (i = 0; i < NKEYS; i++)
        if (ch >> i & 1u) {
            if (keys >> i & 1u) {
                ui.card = 0;
                ui.btn_used |= btn;
                if (ui.rec_held)
                    rec_use = 1;                     /* (a key under REC: a held take, not a tap) */
                tk_mine &= ~(1u << i);           /* (mine only if this press makes it so: a restore's ui_init
                                                  * drops kmode, not this bit) */
                key_down((int)i);
                tk_settle((int)i);
            } else {
                if (ui.kmode[i] == KM_SAVE) {
                    ui.kmode[i] = KM_NONE;
                    save_key((int)i);
                } else
                    key_up((int)i);
            }
        }
    if (ed_steps())
        ui.sel_pattern = 0;
    for (i = 0; i < NE; i++)
        if ((ev[i] = plat_enc((int)i)) != 0) {
            sp_in_t = plat_ms();
            ui.in_n++;
            ui.card = 0;
            ui.btn_used |= btn;
            if (ui.rec_held)
                rec_use = 1;                     /* (a knob under REC: a held take, not a tap; upstream's latched it, and
                                                  * REPLACE then erased the steps the take passed) */
        }
    if (btn || keys || ch)
        ui.act_t = plat_ms();
    if (ui.ask)
        return;
    if ((e = ev[EN_SELECT]) != 0 && !lst.open && (ui.in.ed == ED_TRICK || (pl_lock_page() && !is_drum(sel_trk())))) {
        /* held steps' ARP: tricks, their chances, then the steps' Players pages (locks: the player and its knobs), the
         * ones with knobs for the step's player; a kit's: tricks and chances (ours: the latched editors, ed_open) */
        static const uint8_t RING[5] = {0, 0, P_PLAYERS + 1, P_PLAYERS2 + 1, P_PLAYERS3 + 1};
        const int nr = is_drum(sel_trk()) ? 2 : 5;
        int i = ui.in.ed == ED_TRICK ? ui.in.chance : ui.in.edpg - 1 - P_PLAYERS + 2;
        for (int n = 0; n < nr; n++) {
            i = ((i + (e > 0 ? 1 : -1)) % nr + nr) % nr;
            if (i < 2)
                break;
            ui.in.edpg = RING[i];                /* (pl_type: the step's player decides which have knobs) */
            if (tp_page_param(RING[i] - 1, 0, sel_trk()) >= 0)
                break;
        }
        ed_open(i < 2 ? ED_TRICK : ED_LOCK, RING[i]);
        ui.in.chance = (uint8_t)(i == 1);
        ui.touched = -1;
        e = 0;
    }
    if (e && ui.in.edpg && !lst.open) {          /* the lock editor: the module's other pages
                                                  * (the track's own); a list open over it keeps SELECT for its rows.
                                                  * The pages are the group's own (grp_page/group_n) and not an
                                                  * arithmetic over the enum: a kit's FX is a synth track's: Insert 1,
                                                  * Insert 2 and Sends (an aux track has no Insert 2); Throws holds
                                                  * no knob to lock. The enum's order is not the group's, so the
                                                  * offsets stepped a track onto a page it does not have (the
                                                  * review, round 1) */
        const int g = page_group(ui.in.edpg - 1), n = group_n(g), d = e > 0 ? 1 : -1;
        int i = grp_index(ui.in.edpg - 1), j = i < 0 ? 0 : i, s;
        for (s = 0; s < n; s++) {
            j = ((j + d) % n + n) % n;
            if (lock_page(grp_page(g, j), sel_trk()))
                break;
        }
        ui.in.edpg = (uint8_t)(grp_page(g, j) + 1);
        if (ui.in.ed == ED_LOCK && !steps_page(ui.page))
            ui.in.sel_page = ui.page = ui.in.edpg - 1;
        e = 0;
    }
    if (e) {
        if (home_held())
            set_tempo_x10((int)proj.tempo_x10 + accel(EN_SELECT, e) * 10);
        else if (lst.open)
            list_move(e);
        else
            page_turn(e > 0 ? 1 : -1);
    }
    if ((e = ev[EN_ALGO]) != 0) {
        if (lst.open)
            list_change(e);
        else if (page_btn_held(B_EDIT) && !is_aux(sel_trk())) {   /* EDIT held: ALGORITHM picks the engine */
            ui.pick_engine = (uint8_t)engine_next(proj.trk[sel_trk()].par[TP_ENGINE], e > 0 ? 1 : -1);
            if (ui.pick_engine != proj.trk[sel_trk()].par[TP_ENGINE])
                action_run(A_ENGINE);
        } else
            track_step((int)e);
    }
    if ((e = ev[EN_PRESET]) != 0) {
        if (home_held())
            scene_go(scene_next(e > 0 ? 1 : -1), scene_when());
        else
            presets(e);
    }
    ed_check();                                  /* (after SELECT's page, ALGORITHM's track and PRESETs' pattern or
                                                  * scene: an editor over them ends before a knob writes) */
    for (i = 0; i < 4; i++)
        if ((e = ev[EN_K1 + i]) != 0) {
            if (lst.open && !ui.card)
                continue;
            if ((sel0 && !ui.in.sel) || ed_check())   /* (the editor these turns were for is over - one of them, or
                                                       * the pass before, ended it: a turn belongs to the controls it
                                                       * showed, not the ones the move exposed) */
                continue;
            knob((int)i, e);
        }
    ed_check();                                  /* (a knob that picked a pattern: an editor over it ends now) */
}

/* ------------------------------------------------------------- lights --- */
/* a kit with some of its sounds muted, not all (off: their bits): its black key flashes, dark a third of the time */
static int part_dark(int t, int off)
{
    const int all = (1 << NDRUM) - 1;
    return is_drum(t) && (off & all) && (off & all) != all && plat_ms() % 600u >= 400u;
}
#define BLACK_MASK 0x0252A52Au                   /* bits of BLACK_K[0..10] */
/* a kit's black key held on Arrange, Mix or with GLO: its sounds on white keys 1-11, lit unless off (muted), dark for
 * a moment as each plays (#88: on the white keys a glow and a flash look alike) */
static uint32_t kit_held_keys(uint32_t off)
{
    uint32_t m = 0;
    for (int i = 0; i < NDRUM; i++)
        if (!(off >> i & 1u) && !(playing() && pad_hit(i)))
            m |= 1u << WHITE_K[i];
    return m;
}
/* the selected track's buttons whose pages hold something (tracks 1-8: SEQ steps, a player or weave, an LFO,
 * an Insert 1 or Insert 2 effect or sends), shown at the quarter level when CONTENT LED is on */
static uint32_t trk_btn_content(int t)
{
    const uint8_t *p = proj.trk[t].par;
    uint32_t m = 0;
    if (!pat_none(t) && arrange_has_steps(tpat(t)))
        m |= 1u << B_SEQ;
    if (wv_from(t) || (!is_drum(t) && p[TP_PLAYER] % NPL != PL_OFF))
        m |= 1u << B_ARP;
    if (p[TP_LTYPE] % NLT != LT_OFF)
        m |= 1u << B_LFO;
    if (!is_midi(t)) {
        int has = (p[TP_CTYPE] > EF_OFF && p[TP_CTYPE] < NEF) || (p[TP_I2EF] > EF_OFF && p[TP_I2EF] < NEF);
        if (!has && is_drum(t)) {
            for (int k = 0; k < NDRUM; k++)
                if (p[TP_DRUM(k, DP_SEND1)] || p[TP_DRUM(k, DP_SEND2)]) {
                    has = 1;
                    break;
                }
        } else if (!has)
            has = p[TP_SEND1] || p[TP_SEND2];
        if (has)
            m |= 1u << B_FX;
    }
    return m;
}
static void leds(void)
{
    uint32_t b = 0, k = 0, dim = 0, mid = 0, i;
    int trk = sel_trk(), rec = recording(), mixk = ui.page == P_MIX;
    const int kh = ui.page == P_ARRANGE ? kit_mute_hold() : -1;
    const int mkh = mixk ? mix_kit_hold() : -1, gkh = mix_kit_hold();   /* (gkh: Mix's, or GLO held elsewhere) */
    eng_hit_trk = (int8_t)(kh >= 0 ? ui.knote[kh] & 0x7F : gkh >= 0 ? ui.knote[gkh] & 0x7F : proj.trk_sel);
    if (playing())
        b |= 1u << B_PLAY;
    if (rec)
        b |= 1u << B_REC;
    if (ui.dirty)
        b |= 1u << B_SAVE;
    b |= 1u << PAGE_BTN[page_group(ui.page)].btn;   /* (by the group: FX I and FX II light GLO) */
    if (ui.freeplay && (plat_ms() / 250u & 1u))
        b &= ~(1u << B_SEQ);                     /* free play: SEQ blinks */
    if (proj.lights) {
        if ((steps_page(ui.page) || kit_step_keys() || kit_none_page()) && is_seqt(trk)) {   /* (a kit's sound pages: its
                                                  * steps too; on "-" (R12) the black keys' glow only: no steps there) */
            const tpat_t *tp = tpat(trk);
            const int ph = shown_pos(trk), slen = shown_len(trk);   /* (the step the screen draws: a drum's own) */
            const int nosteps = kit_none_page();
            for (i = 0; !nosteps && i < 16; i++) {
                int s = ui.in.bar * 16 + (int)i;
                if ((steps_page(ui.page) ? step_on(pst(tp, s), trk) : kit_has(pst(tp, s), ui.in.dsound + 1)) && s < slen)
                    mid |= 1u << WHITE_K[i];         /* (the steps with notes: the mid level, brighter than the glow; a
                                                      * kit's sound pages: the steps of the key shown) */
                if (playing() && s == ph)
                    k |= 1u << WHITE_K[i];
            }
            for (i = 0; !nosteps && i < 16; i++)   /* the steps an editor owns: lit as the held keys are */
                if (ed_steps() >> i & 1u)
                    k |= 1u << WHITE_K[i];
            for (i = 0; is_drum(trk) && i < NDRUM; i++) {   /* a kit's keys: the glow, dark when muted; a flash as each
                                                      * plays; the one shown lit, dark for its flash */
                const int slot = kit_slot(trk), hit = playing() && pad_hit((int)i);
                if (i == ui.in.dsound % NDRUM ? !hit : hit)
                    k |= 1u << BLACK_K[i];
                else if (!hit && !(slot >= 0 && slot < NKITM && seq.kmute[slot] >> i & 1u) && !(mix_keys(trk) >> i & 1))
                    dim |= 1u << BLACK_K[i];
            }
            k |= ui.keys;
        } else if (ui.page == P_MOD) {           /* the MOD page: the steps the lane picked has a value on, the playhead */
            const int l = mod_lane_now(), pt = mod_pat_now(), len = md_len(&pats.mod[pt]);
            for (i = 0; i < 16; i++) {
                int st = ui.in.bar * 16 + (int)i;
                if (l >= 0 && st < len && mval(l, st) != LOCK_NONE)
                    mid |= 1u << WHITE_K[i];
                if (playing() && seq.mod_pat == pt && st == seq.mod_pos)
                    k |= 1u << WHITE_K[i];
            }
            k |= ui.keys;
        } else if (ui.page == P_GLFO) {          /* the shared LFO: the tracks it moves, the kit sound (12: all) */
            int ks = proj.trk[AUX_BRAIN].par[TP_P1], kit = 0;   /* (the tracks and, with a kit among those it moves, its
                                                  * sounds to choose: the glow) */
            for (i = 0; i < NTRK; i++)
                if (glfo_route() >> i & 1u) {
                    k |= 1u << BLACK_K[i];
                    kit |= is_drum((int)i);
                } else
                    dim |= 1u << BLACK_K[i];
            for (i = 0; kit && i <= NDRUM; i++)
                if ((int)i == (ks >= 1 && ks <= NDRUM ? ks - 1 : NDRUM))
                    k |= 1u << WHITE_K[i];
                else
                    dim |= 1u << WHITE_K[i];
            k |= ui.keys;
        } else if (kh >= 0) {                    /* a kit's black key held on Arrange: its sounds in the scene */
            const int ks = kit_slot(ui.knote[kh] & 0x7F);
            k |= kit_held_keys(ks < 0 ? 0u : seq.kmute[ks]);
            k |= 1u << kh;
        } else if (ui.page == P_ARRANGE) {       /* the page of scenes on the white keys (scene_pg) */
            int f = ui.scene_pg * 16;
            for (i = 0; i < 16; i++)
                if (pats.scene[f + i].used)
                    dim |= 1u << WHITE_K[i];
            if (cur_scene() / 16 == ui.scene_pg)
                k |= 1u << WHITE_K[cur_scene() % 16];
            if (playing() && seq.cue < NSCENE && seq.cue / 16 == ui.scene_pg && seq.cue != cur_scene() &&
                (seq.step_tick & 3u) < 2u)
                k |= 1u << WHITE_K[seq.cue % 16];        /* the scene cued blinks on the beat */
            for (i = 0; i <= MOD_BIT; i++)           /* a track's black key: off muted, full the selected, mid the rest
                                                      * (11: the MOD track); a kit with some sounds muted flashes */
                if (i < NTRK && kit_slot((int)i) >= 0 && part_dark((int)i, seq.kmute[kit_slot((int)i)]))
                    continue;
                else if (!(seq.mute >> i & 1u)) {
                    if (i == MOD_BIT ? mod_sel() : (int)i == trk && !mod_sel())
                        k |= 1u << BLACK_K[i];
                    else
                        mid |= 1u << BLACK_K[i];
                }
        } else if (mkh >= 0) {                   /* a kit's black key held on Mix: its keys heard */
            k |= kit_held_keys((uint32_t)mix_keys(ui.knote[mkh] & 0x7F)) | 1u << mkh;
        } else if (mixk) {
            k |= ui.keys;                         /* (white keys: play, same as every other page; the black ones below) */
        } else {
            if (ui.page >= P_PLAYERS && ui.page <= P_PLAYERS3 && trk < NTRK && !is_drum(trk))
                for (i = 0; i < 27; i++) {       /* Players: the notes the track holds, a key down that is none of them
                                                  * the glow (as its keyboard; LOOM 2b0f32c3) */
                    if (pl_on(KEY_BASE + ui.oct * 12 + (int)i))
                        k |= 1u << i;
                    else if (ui.keys >> i & 1u)
                        dim |= 1u << i;
                }
            else
                k |= ui.keys;
            if (trk == AUX_BRAIN) {               /* the conductor: the key its degree stands for (pressing it sets
                                                  * this degree), the same note in other octaves at the mid level */
                int r = seq_brain_root(&seq);
                for (i = 0; i < 27; i++) {
                    int d = key_note((int)i) - r;
                    if (!d)
                        k |= 1u << i;
                    else if (d % 12 == 0)
                        mid |= 1u << i;
                }
                if (ui.page == P_PLAY || ui.page == P_SUB) {   /* its black keys choose tracks: those that follow it, or
                                                  * the one it follows, lit; the others that can, the glow */
                    for (i = 0; i < 11; i++)
                        k &= ~(1u << BLACK_K[i]), mid &= ~(1u << BLACK_K[i]);
                    for (i = 0; i < NTRK; i++)
                        if (ui.page == P_PLAY ? (int)(seq.brain_route >> i & 1u) : proj.trk[AUX_BRAIN].par[TP_E1] == i + 1u)
                            k |= 1u << BLACK_K[i];
                        else if (!is_drum((int)i) && !is_midi((int)i))
                            dim |= 1u << BLACK_K[i];
                    k |= ui.keys;
                }
            }
        }
        if (sel_trk() == AUX_WEAVE && !steps_page(ui.page) && ui.page != P_WEAVE) {   /* its tracks' keys, the glow; lit
                                                  * weaving */
            for (i = 0; i < NSEQT; i++)
                if ((seq.wv_live | seq.wv_rec) >> i & 1u)
                    k |= 1u << WHITE_K[i];
                else
                    dim |= 1u << WHITE_K[i];
        }
        if (ui.page == P_WEAVE) {                /* ARP's Weave: the tracks and the patterns to weave in, the one woven lit */
            for (i = 0; i < 11; i++)
                k &= ~(1u << BLACK_K[i]), mid &= ~(1u << BLACK_K[i]);
            for (i = 0; i < 16; i++)
                k &= ~(1u << WHITE_K[i]), mid &= ~(1u << WHITE_K[i]);
            for (i = 0; i < NSEQT; i++)
                if (wv_from(trk) == (int)i + 1)
                    k |= 1u << BLACK_K[i];
                else
                    dim |= 1u << BLACK_K[i];
            for (i = 0; i < NPATT; i++)
                if (wv_from(trk) && wv_pat(trk) == (int)i)
                    k |= 1u << WHITE_K[i];
                else
                    dim |= 1u << WHITE_K[i];
            k |= ui.keys;
        }
        if (glo_mutes() && plat_ms() - ui.btn_t[B_GLO] >= 250u) {   /* GLO held (not a tap): the mixer's mutes */
            k &= ~BLACK_MASK;
            mid &= ~BLACK_MASK;
            dim &= ~BLACK_MASK;
            mixk = 1;
            if (gkh >= 0) {                      /* a kit's held: its keys heard */
                for (i = 0; i < 16; i++)
                    k &= ~(1u << WHITE_K[i]), mid &= ~(1u << WHITE_K[i]), dim &= ~(1u << WHITE_K[i]);
                k |= kit_held_keys((uint32_t)mix_keys(ui.knote[gkh] & 0x7F));
            }
        }
        if (mixk && mkh < 0) {                   /* Mix's black keys: T1-T8 off muted at the mixer (or out of a solo),
                                                  * dim wet only, full the selected, mid the rest; on Mix FX I and FX II
                                                  * too; a kit with some of its keys muted flashes */
            static const uint8_t MT[10] = {0, 1, 2, 3, 4, 5, 6, 7, AUX_FX1, AUX_FX2};
            for (i = 0; i < (ui.page == P_MIX ? 10u : NTRK); i++) {
                const int st = MT[i] >= NTRK ? MIX_ON : eng_amix[MT[i]];   /* (as mix_send gave the engine) */
                if (MT[i] < NTRK && st != MIX_MUTE && part_dark(MT[i], mix_keys(MT[i])))
                    continue;
                if (st == MIX_WET)
                    dim |= 1u << BLACK_K[i];
                else if (st == MIX_ON && MT[i] == trk)
                    k |= 1u << BLACK_K[i];
                else if (st == MIX_ON)
                    mid |= 1u << BLACK_K[i];
            }
        }
        if (!glo_mutes() && (ui.page == P_THROWS || sel_trk() == AUX_PUNCH)) {   /* the throws in effect */
            for (i = 0; i < 24; i++) {
                int fx = punch_of_key((int)i);
                if (fx >= 0 && (fx < PX_MEL ? (eng_punch_drum >> fx & 1u) : (eng_punch_mel >> (fx - PX_MEL) & 1u)))
                    k |= 1u << i;
                else if (fx >= 0 && !steps_page(ui.page))   /* (a key that throws: the glow) */
                    dim |= 1u << i;
            }
            if (!steps_page(ui.page)) {          /* (the top key: both groups; lit while held, blinking while tapped on;
                                                  * on Steps it is step 16) */
                if (ui.px_mode & PXB_HELD || (ui.px_mode && (plat_ms() / 250u & 1u)))
                    k |= 1u << PXB_KEY;
                else
                    dim |= 1u << PXB_KEY;
            }
        }
    }
    {
        uint32_t content = proj.trk_sel < NTRK ? trk_btn_content(trk) : 0u;
        const int cl = content_led();
        if (ui.freeplay)                         /* free play's blink keeps SEQ's dark half dark */
            content &= ~(1u << B_SEQ);
        const uint32_t cbtn = cl ? content : 0u;
        loom_lights(b, k, proj.lights == 1, (dim | mid) & ~k, rec, cbtn);
        plat_lights_mid(0, mid & ~k);
        plat_lights_qtr(cbtn, 0);
    }
}

/* ------------------------------------------------------ screen reader --- */
#define SP_IN_MS 400u
static struct {
    uint32_t page, trk, kh[4], lh, nh;
    int16_t tempo;
    int8_t playing;
    uint8_t started, step, scene;
} sp PLAT_POOL;
static char sp_buf[ANN_MAX + 1] PLAT_POOL;
static uint32_t sp_n;
static void sp_cat(const char *s)
{
    while (s && *s && sp_n < ANN_MAX)
        sp_buf[sp_n++] = *s++;
    sp_buf[sp_n] = 0;
}
static __attribute__((noinline)) void sp_cat_b(uint16_t off)
{
    if (sp_n <= ANN_MAX)
        sp_n = (uint32_t)(bpe_cat_n(sp_buf + sp_n, off, ANN_MAX + 1u - sp_n) - sp_buf);
}
static void sp_int(int v)
{
    char b[12];
    if (v < 0) {
        sp_cat_b(S_MINUS);
        v = -v;
    }
    num_s((uint32_t)v, b);
    sp_cat(b);
}
static void sp_end(const char *s)
{
    while (sp_n && sp_buf[sp_n - 1] == ' ')
        sp_n--;
    sp_buf[sp_n] = 0;
    if (sp_n && sp_buf[sp_n - 1] != '.' && sp_buf[sp_n - 1] != '?' && sp_buf[sp_n - 1] != ':' && sp_buf[sp_n - 1] != ',')
        sp_cat(s);   /* (after a comma: a space, no stop: a help card's first line ending mid-sentence; LOOM 44dbf976) */
    else if (sp_n)
        sp_cat_b(S_LIT);
}
static void sp_text(const char *s)
{
    for (; s && *s && sp_n < ANN_MAX; s++)
        if (*s == '>' || *s == '|')
            sp_cat_b(S_LIT_2);
        else if (*s != ' ' || (sp_n && sp_buf[sp_n - 1] != ' '))
            sp_buf[sp_n++] = *s;
    while (sp_n && sp_buf[sp_n - 1] == ' ')
        sp_n--;
    sp_buf[sp_n] = 0;
}
static void sp_note(const char *s)
{
    int k = 1, ok = s[0] >= 'A' && s[0] <= 'G';
    if (ok && (s[1] == '#' || s[1] == 'b'))
        k = 2;
    for (int j = k; ok && s[j]; j++)
        ok = (s[j] >= '0' && s[j] <= '9') || (s[j] == '-' && j == k);
    if (!ok || !s[k]) {
        sp_text(s);
        return;
    }
    sp_buf[sp_n < ANN_MAX ? sp_n++ : sp_n] = s[0];
    sp_buf[sp_n] = 0;
    if (k == 2)
        sp_cat(s[1] == '#' ? " sharp" : " flat");
    sp_cat(s[k] == '-' ? " minus " : " ");
    sp_cat(s + k + (s[k] == '-'));
}
static void sp_msg(const char *a, const char *b, uint32_t flags)
{
    char t[100];
    uint32_t i, k = 0;
    if (!ann_on())
        return;
    for (i = 0; i < 48u && a && a[i]; i++)
        t[k++] = a[i];
    if (b && b[0] && k)
        t[k++] = ' ';
    for (i = 0; i < 48u && b && b[i]; i++)
        t[k++] = b[i];
    while (k && t[k - 1] == '.')
        k--;
    t[k] = 0;
    sp_n = 0;
    sp_text(t);
    ann_say(sp_buf, 0, flags);
    sp_said = 1;
}
static void sp_value(const knob_t *k)
{
    const char *v = k->val;
    if (s_eq(v, "-")) {
        sp_cat_b(S_NONE);
        return;
    }
    if (v[0] == '*') {                            /* (the lock editor's: a lock on a knob its mode makes inert) */
        sp_cat_b(S_LOCKED);
        sp_text(v + 1);
        return;
    }
    if (k->name && s_eq(k->name, "pan")) {
        if (v[0] == 'C' && !v[1])
            sp_cat_b(S_CENTER);
        else if (v[0] == 'L' || v[0] == 'R') {
            sp_cat(v[0] == 'L' ? "left " : "right ");
            sp_cat(v + 1);
        } else
            sp_text(v);
        return;
    }
    sp_note(v);
}
static void sp_knob(const knob_t *k)
{
    sp_text(k->name);
    sp_cat_b(S_LIT);
    sp_value(k);
}
static void sp_parts(const char *s)
{
    while (*s) {
        uint32_t n = 0, c = ctl_len(s), colon = 0;
        while (s[n] && s[n] != '|')
            n++;
        for (uint32_t j = c; j < n; j++)
            colon |= s[j] == ':';
        if (c) {
            for (uint32_t a = 0, j = 0; j <= c; j++)
                if (j == c || (s[j] == '+' && !(j == 3 && s[0] == 'O'))) {
                    char w[8];
                    uint32_t m = j - a < 7u ? j - a : 7u;
                    for (uint32_t q = 0; q < m; q++)
                        w[q] = s[a + q];
                    w[m] = 0;
                    if (a)
                        sp_cat_b(S_AND);
                    sp_cat(s_eq(w, "KEYS") ? "keys" : s_eq(w, "WHITE") ? "white keys" : s_eq(w, "BLACK") ? "black keys"
                           : s_eq(w, "PRESET") ? "PRESETS" : s_eq(w, "KNOBS") ? "knobs" : w);
                    a = j + 1;
                }
            if (!colon)
                sp_cat_b(S_LIT_3);
        }
        for (uint32_t j = c; j < n && sp_n < ANN_MAX; j++)
            sp_buf[sp_n++] = s[j];
        sp_buf[sp_n] = 0;
        sp_end(". ");
        s += n;
        if (*s == '|')
            s++;
    }
}
static void sp_page(void)
{
    int g = page_group(ui.page), n = group_n(g), d = grp_index(ui.page), any = 0;
    char t[80];
    knob_t k[4];
    pages_now(&n, &d);
    sp_cat(page_title());
    if (n > 1) {
        sp_cat_b(S_PAGE);
        sp_int(d + 1);
        sp_cat_b(S_OF);
        sp_int(n);
    } else
        sp_cat_b(S_PAGE_2);
    if (ui.page == P_BAND) {                         /* T3 rubber, octave +1, kept: its tag names no track */
        const int trk = band_trk();
        sp_end(". ");
        sp_cat(TRACK_NAME[trk]);
        sp_cat_b(S_LIT);
        sp_text(track_sound(trk, t));
        if (*band_oct(trk)) {
            sp_cat_b(S_OCTAVE_3);
            sp_cat(band_oct(trk));
        }
        if (band_keep >> trk & 1u)
            sp_cat_b(S_KEPT_3);
    }
    page_tag(t);
    if (*t) {
        sp_cat(". ");
        sp_text(t);
    }
    page_knobs(k);
    for (int i = 0; i < 4; i++)
        if (k[i].name) {
            sp_cat_b(any++ ? S_LIT_2 : S_LIT_4);
            sp_knob(&k[i]);
        }
    if (sel_trk() == AUX_BRAIN && (ui.page == P_ENGINE || ui.page == P_PLAY || ui.page == P_SUB)) {   /* (as
                                                  * draw_brain: a named chord, the key and scale, then the tones) */
        uint8_t nt[SN];
        const uint32_t chord = seq.brain_chord;
        int nn = 0, root = 0, sh;
        for (int i = 0; i < SN; i++)
            if (chord >> (8 * i) & 0xFFu)
                nt[nn++] = (uint8_t)(chord >> (8 * i));
        sh = brain_headline_shape(nt, nn, &root);
        sp_cat(". ");
        if (sh) {
            sp_cat(NOTE_NAME[root]);
            sp_cat(CH_SUF[sh - 1]);
            sp_cat(" in ");
        }
        sp_cat(NOTE_NAME[seq.brain_key % 12]);
        sp_cat_b(S_LIT);
        sp_cat(BS_NAME[seq.brain_scale % NBS]);
        for (int i = 0; i < nn; i++) {
            sp_cat_b(i ? S_LIT : S_LIT_2);
            sp_cat(NOTE_NAME[nt[i] % 12]);
        }
    }
}
static void sp_state(void)
{
    sp_cat_b(playing() ? S_PLAYING : S_STOPPED);
    if (rec_live())
        sp_cat_b(S_RECORDING_2);
    if (ui.rec_armed)
        sp_cat_b(S_STEP_RECORD_2);
    sp_cat_b(S_TEMPO);
    sp_int((int)(proj.tempo_x10 / 10u));
    sp_cat_b(S_SCENE);
    sp_int(cur_scene() + 1);
}
static void sp_main(void)
{
    int trk = sel_trk();
    if (ui.page == P_EUC && pat_none(trk)) {     /* (ours, seam 20: "-" as Steps says; PRESET picks the pattern here) */
        sp_cat_b(S_NO_PATTERN_3);
        sp_cat(TRACK_NAME[trk]);
        sp_cat_b(S_IS_STOPPED_IN_THIS_SCENE_TURN_PRESET_TO_CHOOSE);
    } else if (ui.page == P_EUC && is_seqt(trk) && !is_aux(trk)) {   /* (as its page shows: how many over how many) */
        const int n = eu_len(trk), k = eu_get(trk, EU_PULSES) < n ? eu_get(trk, EU_PULSES) : n;
        if (is_drum(trk)) {
            sp_cat(DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]);
            sp_cat_b(S_LIT_4);
        }
        if (k) {
            sp_int(k);
            sp_cat_b(S_OF);
            sp_int(n);
            sp_cat_b(S_SPREAD_ACROSS_YOUR_PATTERN);
        } else
            sp_cat_b(S_OFF_TURN_PULSES_TO_ADD_HITS);
    } else if (ui.page == P_EUC) {                 /* (as its page says: not a track with a Euclid) */
        sp_cat_b(S_EUCLID_WORKS_ON_T1_TO_T8);
    } else if (steps_page(ui.page) && pat_none(trk)) {  /* (as its page says: "No pattern", why, what to do) */
        sp_cat_b(S_NO_PATTERN_3);
        sp_cat(TRACK_NAME[trk]);
        sp_cat_b(S_IS_STOPPED_IN_THIS_SCENE_TURN_KNOB_1_TO_CHOOSE);
    } else if (steps_page(ui.page) && is_seqt(trk)) {
        const tpat_t *tp = tpat(trk);
        int n = 0;
        sp_cat_b(S_STEPS_ON);
        for (int s = 0; s < tp_len(tp); s++)
            if (step_on(pst(tp, s), trk) && n < 16) {
                if (n++)
                    sp_cat_b(S_LIT_2);
                sp_int(s + 1);
            }
        if (!n)
            sp_cat_b(S_NONE);
    } else if (ui.page >= P_PLAYERS && ui.page <= P_PLAYERS3 && trk < NTRK && !is_drum(trk)) {   /* (on request: the
                                                  * notes the track holds now, not every arp note) */
        int n = 0;
        if (is_midi(trk))
            sp_cat_b(S_SENT_2);
        for (int i = 0; i < 128; i++)
            if (pl_on(i)) {
                char b[8];
                if (n++)
                    sp_cat_b(S_LIT_2);
                note_name(i, b);
                sp_cat(b);
            }
        if (!n)
            sp_cat_b(S_NONE);
    } else if (ui.page == P_MOD) {               /* the lane picked: which, glide or step, its values' steps */
        const int l = mod_lane_now();
        char t[24];
        int n = 0;
        if (l < 0) {
            sp_cat_b(mod_none() ? S_NO_MOD_PATTERN_IN_THIS_SCENE_KNOB_1_PICKS_ONE : S_NO_LANES);
            return;
        }
        mod_tgt_name(lane_mod_tgt(&pats.lane[l]), pats.lane[l].param, t);
        sp_text(t);
        sp_cat_b(S_LIT_2);
        sp_cat(LANE_SHAPE_NAME[lane_shape(&pats.lane[l])]);
        sp_cat_b(S_VALUES_ON);
        for (int s = 0; s < md_len(&pats.mod[mod_pat_now()]); s++)
            if (n < 16 && mval(l, s) != LOCK_NONE) {
                if (n++)
                    sp_cat_b(S_LIT_2);
                sp_int(s + 1);
            }
        if (!n)
            sp_cat_b(S_NONE);
    } else if (ui.page == P_MIX) {               /* the mixer's: muted, wet only, the solo */
        static const uint16_t H[3] = {S_SOLO_3, S_MUTED_AT_THE_MIXER, S_WET_ONLY_2};
        for (int st = 0; st < 3; st++) {
            int n = 0;
            for (int t = 0; t < NTRK; t++)
                if (st ? proj.mixm[t] == st : ui.solo >> t & 1u) {
                    sp_cat_b(n++ ? S_LIT_2 : H[st]);
                    sp_cat(TRACK_NAME[t]);
                }
            if (n)
                sp_cat(". ");
        }
        for (int t = 0; t < NTRK; t++)           /* a kit's keys muted there */
            if (is_drum(t) && mix_keys(t)) {
                sp_cat(TRACK_NAME[t]);
                sp_cat_b(S_KEYS_MUTED);
                for (int i = 0, n = 0; i < NDRUM; i++)
                    if (mix_keys(t) >> i & 1) {
                        if (n++)
                            sp_cat_b(S_LIT_2);
                        sp_cat(DL_SOUND_NAME[i]);
                    }
                sp_cat(". ");
            }
    } else if (ui.page == P_ARRANGE) {
        int n = 0;
        sp_cat_b(S_MUTED_2);
        for (int t = 0; t <= MOD_BIT; t++)
            if (seq.mute >> t & 1u) {
                if (n++)
                    sp_cat_b(S_LIT_2);
                sp_cat(t == MOD_BIT ? "MOD" : TRACK_NAME[t]);
            }
        if (!n)
            sp_cat_b(S_NONE);
    } else if (ui.page == P_ENGINE && !is_aux(trk)) {
        sp_cat_b(S_ENGINE_2);
        sp_cat(EG_NAME[proj.trk[trk].par[TP_ENGINE] % NENGINE]);
    } else if (ui.page == P_STATUS) {
        sp_cat_b(S_AUDIO_LOAD);
        sp_int((int)plat_cpu_pct());
        sp_cat_b(S_PERCENT_VOICES);
        sp_int(eng_voices);
        if (eng_voices_max < NVOICE) {           /* the rest of the page: the guard's limits, the peak since last said */
            sp_cat_b(S_OF);
            sp_int(eng_voices_max);
        }
        sp_cat_b(S_PEAK);
        sp_int((int)status_peak);
        status_peak = 0;
        sp_cat_b(S_PERCENT_GUARD_TRIPS);
        sp_int((int)eng_guard_count);
        sp_cat_b(S_DROPOUTS);
        sp_int((int)plat_xruns());
        sp_cat_b(S_UNDO_2);                       /* (local fork) the levels held, of UNDO_N */
        sp_int(uh_nst - uh_undone);
        sp_cat_b(S_REDO_2);
        sp_int(uh_undone);
        sp_cat_b(S_OF);
        sp_int(UNDO_N);
    }
}
static int sp_list(void) { return lst.open && lst.n && !ui.card; }
static void sp_row(void)
{
    int i = lst.sel, n = 0, at = 0;
    const char *v = lst.row[i].val, *sec = 0;
    for (int r = 0; r < lst.n; r++)              /* N of M: the rows, not the sections' names */
        if (lst.row[r].kind != LK_HEAD) {
            n++;
            at += r <= i;
        } else if (r < i)
            sec = lst.row[r].u.name;
    if (sec && sec != list_sec) {                /* a section entered: its name first */
        sp_text(sec);
        sp_end(". ");
    }
    list_sec = sec;
    if (lst.row[i].kind == LK_KNOB) {
        knob_t kb;
        memset(&kb, 0, sizeof kb);
        kb.name = lst.row[i].u.name;
        s_cat(kb.val, v);
        sp_knob(&kb);
    } else {
        char nb[BPE_STR_MAX + 1];
        sp_text(row_name(i, nb));
        if (*v) {
            sp_cat_b(S_LIT);
            sp_text(v);
        }
        if (lst.row[i].off)
            sp_cat_b(S_NOT_AVAILABLE);
        else if (lst.row[i].kind == LK_ACTION)
            sp_cat_b(S_ACTION);
        else if (lst.row[i].kind == LK_MENU)
            sp_cat_b(S_MENU);
    }
    sp_cat_b(S_LIT_2);
    sp_int(at);
    sp_cat_b(S_OF);
    sp_int(n);
}
static void sp_front(int all)
{
    sp_n = 0;
    sp_buf[0] = 0;
    if (ui.ask) {
        sp_text(ui.ask_q);
        sp_end(". ");
        char p[BPE_STR_MAX + 1];
        sp_parts(bpe_str(S_SEL_YES_HOME_NO, p));
    } else if (ui.card) {
        int c = card_find(ui.card - 1);
        char cb[CARD_BUF_MAX];
        const char *ct = 0, *c1 = 0, *c2 = 0;
        sp_cat(BTN_LABEL[(ui.card - 1) % NB]);
        sp_cat_b(S_BUTTON);
        if (c >= 0) {
            card_unpack(c, cb, &ct, &c1, &c2);
            sp_end(". ");
            sp_cat(ct);
            sp_end(". ");
            sp_cat(c1);
            if (c2) {
                sp_end(". ");
                sp_cat(c2);
            }
        }
    } else if (sp_list()) {
        sp_text(list_title());
        sp_cat_b(S_LIST_2);
        if (lst.bt && lst.row[0].kind == LK_NOTE) {   /* (what to do first) */
            char nb[BPE_STR_MAX + 1];
            sp_text(row_name(0, nb));
            sp_end(". ");
            if (lst.sel == 0)
                return;
        }
        sp_row();
        return;
    } else {
        sp_page();
        if (all) {
            sp_end(". ");
            sp_state();
            sp_end(". ");
            sp_main();
        }
    }
    sp_end(".");
    while (sp_n && sp_buf[sp_n - 1] == ' ')
        sp_n--;
    sp_buf[sp_n] = 0;
}
static void sp_controls(void)
{
    char t[80];
    sp_n = 0;
    sp_buf[0] = 0;
    if (ui.ask || ui.card)
        return;
    page_footer(t);
    sp_parts(t);
    if (!sp_list()) {
        enc_line(t);
        sp_parts(t);
    }
    while (sp_n && sp_buf[sp_n - 1] == ' ')
        sp_n--;
    sp_buf[sp_n] = 0;
}
static uint32_t sp_page_sig(void)
{
    uint32_t h = hash_u(2166136261u, ui.page);
    h = hash_u(h, (uint32_t)sp_list() | (uint32_t)ui.card << 3 | (uint32_t)ui.ask << 8 | (uint32_t)ui.in.edpg << 12 |
                      (uint32_t)(ui.in.held != 0) << 16 | (uint32_t)ui.in.ed << 17 | (uint32_t)(ui.in.sel != 0) << 19 |
                      (uint32_t)lst.bt << 20 | (uint32_t)ui.in.held_pg << 21);
    h = hash_u(h, (uint32_t)ed_steps() | (uint32_t)ed_ref() << 16);   /* (the selection's steps and its reference: the
                                                  * crumb names a step, counts them or moves) */
    if (ui.page == P_SONG) {                          /* the Song page tag names the open project's slot/name */
        char nm[NAME_LEN + 1];
        h = hash_s(h, song_tag_name(nm));
    }
    return ui.ask ? hash_s(h, ui.ask_q) : h;
}
static uint32_t sp_trk_sig(void)                 /* (ours, S40) the Lanes page: the lane picked, its words again */
{
    if (ui.page == P_MOD)
        return hash_u(2166136261u, (uint32_t)(mod_lane_now() + 1));
    return ui.page >= P_BAND && ui.page <= P_MIX ? hash_u(2166136261u, (uint32_t)sel_trk()) : 0u;
}
static uint32_t sp_knob_sig(const knob_t *k) { return k->name ? hash_s(hash_s(2166136261u, k->name), k->val) : 0u; }
static uint32_t sp_row_sig(void)
{
    if (!sp_list())
        return 0;
    { char nb[BPE_STR_MAX + 1];
      return hash_s(hash_s(hash_u(2166136261u, lst.sel), row_name(lst.sel, nb)), lst.row[lst.sel].val); }
}
static uint32_t sp_note_sig(void)                /* a Bluetooth list's first line (it changes as the scan goes) */
{
    { char nb[BPE_STR_MAX + 1];
      return lst.open && lst.bt && lst.n && lst.row[0].kind == LK_NOTE ? hash_s(2166136261u, row_name(0, nb)) : 0u; }
}
static void sp_snap(void)
{
    knob_t k[4];
    page_knobs(k);
    for (int i = 0; i < 4; i++)
        sp.kh[i] = sp_knob_sig(&k[i]);
    if (lst.open)
        list_build();
    sp.lh = sp_row_sig();
    sp.nh = sp_note_sig();
    sp.page = sp_page_sig();
    sp.trk = sp_trk_sig();
    sp.tempo = (int16_t)(proj.tempo_x10 / 10u);
    sp.scene = (uint8_t)cur_scene();
}
static int sp_knobs_changed(int input)
{
    knob_t k[4];
    uint32_t now = plat_ms();
    int any = 0;
    page_knobs(k);
    sp_n = 0;
    sp_buf[0] = 0;
    for (int i = 0; i < 4; i++) {
        uint32_t h = sp_knob_sig(&k[i]);
        if (h == sp.kh[i])
            continue;
        sp.kh[i] = h;
        if (!k[i].name || !(input || (ui.touched == i && (int32_t)(ui.touch_until - now) > 0)))
            continue;
        if (any++)
            sp_cat_b(S_LIT_2);
        sp_knob(&k[i]);
    }
    return any;
}
static void speak(void)
{
    uint32_t now = plat_ms(), pg, tr;
    int where = ann_where(), said = sp_said, input = now - sp_in_t < SP_IN_MS;
    sp_said = 0;
    if (!ann_on()) {
        sp.started = 0;
        sp.step = 0;
        return;
    }
    if (!sp.started || where) {
        sp.started = 1;
        sp.playing = (int8_t)playing();
        sp_snap();
        sp_front(1);
        ann_say(sp_buf, 0, ANN_NOW);
        sp.step = 1;
        return;
    }
    if (sp.step) {
        sp_controls();
        sp.step = 0;
        if (sp_n)
            ann_say(sp_buf, 0, 0);
    }
    if (playing() != sp.playing) {
        sp.playing = (int8_t)playing();
        ann_say(playing() ? (seq.count_in ? "Play, count-in" : "Play") : "Stop", 0, said ? 0 : ANN_NOW);
    }
    if (cur_scene() != sp.scene) {
        sp.scene = (uint8_t)cur_scene();
        sp_n = 0;
        sp_cat_b(S_SCENE_2);
        sp_int(sp.scene + 1);
        ann_say(sp_buf, 0, 0);
    }
    pg = sp_page_sig();
    tr = sp_trk_sig();
    if (said) {
        if (pg != sp.page && !ui.ask) {
            sp_front(0);
            ann_later(sp_buf, 0, 200u, now);
        } else if (pg == sp.page && tr == sp.trk && !ui.ask && !ui.card && !sp_list() && input && sp_knobs_changed(0))
            ann_later(sp_buf, 0, 120u, now);
        sp_snap();
        return;
    }
    if (pg != sp.page || tr != sp.trk) {
        int at_once = (ui.ask || ui.card) && pg != sp.page;
        sp_snap();
        sp_front(0);
        if (at_once)
            ann_say(sp_buf, 0, ANN_NOW);
        else
            ann_later(sp_buf, ANN_NOW, 200u, now);
        sp.step = 0;
        return;
    }
    if (ui.ask || ui.card)
        return;
    if (home_held()) {                           /* the tempo, else a knob HOME shifts (knit's osc 2 fine) */
        int tempo = (int)(proj.tempo_x10 / 10u), knobs = sp_knobs_changed(input);
        if (tempo != sp.tempo) {
            sp.tempo = (int16_t)tempo;
            sp_n = 0;
            sp_cat_b(S_TEMPO_2);
            sp_int(tempo);
            ann_later(sp_buf, ANN_NOW, 120u, now);
        } else if (knobs)
            ann_later(sp_buf, ANN_NOW, 120u, now);
        return;
    }
    sp.tempo = (int16_t)(proj.tempo_x10 / 10u);
    if (sp_list()) {
        uint32_t h;
        list_build();
        uint32_t nh = sp_note_sig();
        h = sp_row_sig();
        if (h != sp.lh || nh != sp.nh) {         /* the row picked, and a Bluetooth list's first line as it changes */
            sp_n = 0;
            sp_buf[0] = 0;
            if (nh != sp.nh && nh) {
                char nb[BPE_STR_MAX + 1];
                sp_text(row_name(0, nb));
                sp_end(". ");
            }
            if (h != sp.lh && lst.row[lst.sel].kind != LK_NOTE)
                sp_row();
            sp.lh = h;
            sp.nh = nh;
            ann_later(sp_buf, ANN_NOW, 120u, now);
        }
        return;
    }
    if (sp_knobs_changed(input))
        ann_later(sp_buf, ANN_NOW, 120u, now);
}

#ifdef PLAT_HOST
static void sp_print(const char *kind, const char *t) { printf("%s\t%s\n", kind, t); }
static void dump_rows(int sm, int depth)          /* (speak_dump: a list's rows, then its submenus' rows) */
{
    uint8_t sub[12];
    int n = 0;
    lst.sub = (uint8_t)sm;
    list_build();
    list_sec = 0;
    for (int r = 0; r < lst.n; r++) {
        if (lst.row[r].kind == LK_HEAD)
            continue;
        if (lst.row[r].kind == LK_MENU && n < 12)
            sub[n++] = lst.row[r].id;
        lst.sel = (uint8_t)r;
        sp_n = 0;
        sp_row();
        sp_print("ROW", sp_buf);
    }
    for (int i = 0; i < n && depth < 3; i++)
        dump_rows(sub[i], depth + 1);
}
static void speak_dump(void)
{
    static const char *const MSG[][2] = {
        {"SAVED", 0}, {"NOT SAVED", "flash error 7"}, {"UNDO", "T1 P1"}, {"REDO", "T1 P1"}, {"NOTHING TO UNDO", 0},
        {"NOTHING TO REDO", 0}, {"COUNT-IN", "then recording"}, {"RECORDING", "press REC to stop"}, {"RECORDING", "play a note to start"}, {"SOLO", "T1"}, {"PLAY FROM BAR", "2"},
        {"SOLO OFF", 0}, {"RECORDING", "play to start"},
        {"RECORD OFF", 0}, {"STEP RECORD", "play to add notes"},
        {"LENGTH", "to step 4"}, {"NUDGE", "+2"}, {"MOVED", "step 18"}, {"NOTHING TO MOVE", 0}, {"NOT ON THIS STEP", "snare"},
        {"CAN'T MOVE", "clear locks first"}, {"CAN'T MOVE", "NO ROOM"}, {"CAN'T LOAD", "clear locks first"}, {"LOCKS FULL", "some locks left out"},
        {"NO LANE LEFT", "clear locks first"}, {"LOCKS CLEARED", 0}, {"NEW SCENE", "S3"}, {"MUTED", "T1"}, {"UNMUTED", "T1"},
        {"INSERTED", "S2"}, {"T3", 0}, {"SOUND", "snare"}, {"KEY", "snare"}, {"SCALE", "1/2"}, {"BAR", "2"}, {"CURSOR", "5"},
        {"OCTAVE", "+1"}, {"PRESET", "U3 knit"}, {"EFFECT", "delay"}, {"CLEARED", "notes"}, {"COPIED", "pattern"},
        {"PASTED", "pattern"}, {"WOVEN", "copied rhythm"}, {"ROTATED", "forward"}, {"DUPLICATED", "bar"}, {"NO ROOM", "16 bars at most"},
        {"SCRAMBLED", 0}, {"PRESET SAVED", "U2"}, {"RESET", "knit"}, {"SONG FULL", "64 slots at most"}, {"NO SLOT HERE", 0},
        {"NO SONG", "press a white key"}, {"LOADED", "slot 2"}, {"EMPTY SLOT", "defaults loaded"}, {"OLD FORMAT", "defaults loaded"},
        {"NEWER FORMAT", "defaults loaded"}, {"PROJECT DAMAGED", "left as it was"}, {"NEW PROJECT", "unsaved"}, {"RANDOMIZED", "T2 to T8"}, {"SCENE IN USE", "choose another first"}, {"ALL NOTES OFF", 0},
        {"STOP FIRST", "to switch projects"}, {"STOP FIRST", "to delete"}, {"DELETED", "project 8"}, {"NOT DELETED", "project 8"}, {"EIGHT SLOTS", "white keys 1 to 8"}, {"ENGINE", "jacquard"}, {"LIST", "nothing here"},
        {"DELETED", "slot"}, {"REMOVED", 0}, {"NO EFFECT YET", "choose one on EDIT first"}, {"NO SEGMENT YET", "choose one on EDIT first"},
        {"snare", "added to step"}, {"snare", "removed from step"}, {"T2", "follows conductor"}, {"T2", "not following"},
        {"BT AUDIO", "refused"}, {"BT AUDIO", "lost"}, {"BT AUDIO", "no answer"}, {"CONNECTING", "Speaker"},
        {"CONNECTED", 0}, {"NO ANSWER", 0}, {"DEVICE LOST", 0}, {"DISCONNECTED", 0}, {"FORGOTTEN", "Speaker"},
        {"NO DEVICE", "computer connected"}, {"NO DEVICE", "search again"}, {"LOOKING", "for devices"},
        {"PIN", "0 4 2 6 1 3"}, {"BT MIDI", "on"}, {"BT MIDI", "off"}, {"BT MIDI OFF", "turn it on first"}, {"looking for devices...", 0}, {"choose one and press SEL", 0},
        {"choose one and press SEL", 0}, {"none found. Turn on pairing", 0}, {"Press SEL to disconnect", 0},
        {"connecting...", 0}, {"looking for MIDI devices...", 0}, {"none found yet. Is it on?", 0}};
    static const char *const ASK[] = {"DELETE PROJECT 2?", "DELETE OPEN PROJECT 2?", "DELETE OPEN, UNSAVED PROJECT 2?", "CLEAR SCENE 3?", "REPLACE USER PRESET 2?", "REPLACE PROJECT 2?", "REPLACE KIT K2?",
                                      "LOSE UNSAVED CHANGES?", "NEW PROJECT?", "CLEAR THE SONG?",
                                      "NEW SOUNDS ON T2 TO T8?", "FORGET Speaker?"};
    uint8_t keep_page = ui.page, keep_trk = proj.trk_sel, keep_lst = lst.open, keep_card = ui.card;
    knob_t k[4];
    char t[64];
    for (int trk = 0; trk < NALLTRK; trk += (trk == 1 ? NTRK - 1 : 1)) {
        proj.trk_sel = (uint8_t)trk;
        for (int p = 0; p < NPAGES; p++) {
            ui.page = (uint8_t)p;
            sp_front(0);
            sp_print("SCREEN", sp_buf);
            page_knobs(k);
            for (int i = 0; i < 4; i++) {
                if (!k[i].name)
                    continue;
                for (int d = -1; d <= 1; d += 2) {
                    accel_off = 1;
                    knob(i, d);
                    page_knobs(k);
                    sp_n = 0;
                    sp_knob(&k[i]);
                    sp_print("KNOB", sp_buf);
                    knob(i, -d);
                    accel_off = 0;
                }
            }
            lst.open = 1;
            dump_rows(SM_TOP, 0);
            lst.sub = SM_TOP;
            lst.open = 0;
            for (int b = 0; b < NB; b++)
                if (card_find(b) >= 0) {
                    ui.card = (uint8_t)(b + 1);
                    sp_front(0);
                    sp_print("CARD", sp_buf);
                }
            ui.card = 0;
        }
    }
    proj.trk_sel = keep_trk;
    ui.page = keep_page;
    for (uint32_t i = 0; i < sizeof MSG / sizeof MSG[0]; i++) {
        char *e = s_cat(t, MSG[i][0]);
        if (MSG[i][1])
            s_cat(bpe_cat(e, S_LIT), MSG[i][1]);
        sp_n = 0;
        sp_text(t);
        sp_print("MSG", sp_buf);
    }
    for (uint32_t i = 0; i < sizeof ASK / sizeof ASK[0]; i++) {
        sp_n = 0;
        sp_text(ASK[i]);
        sp_end(". ");
        sp_parts("SEL yes|HOME no");
        sp_print("ASK", sp_buf);
    }
    for (int c = 1; c < NSC; c++) {                  /* the components and every value */
        char cb[16];
        bpe_str(COMP_NAME_OFF[c], cb);
        sp_n = 0;
        sp_text(cb);
        sp_cat_b(S_ON_THE_STEP);
        sp_print("MSG", sp_buf);
        for (int v = 0; v < 10; v++) {
            char vt[16];
            sp_n = 0;
            const char *val = comp_val_text(c, sc_is_skip(c) ? (int)SK_VAL((uint32_t)v, 0) : v, vt);
            sp_text(cb);
            sp_cat_b(S_LIT);
            sp_text(s_eq(val, cb) ? "any" : val);
            sp_print("MSG", sp_buf);
        }
    }
    for (int c = SC_SKIP_LOCK; c <= SC_SKIP; c++)
        for (int m = 1; m < 3; m++) {
            char vt[16], cb[16];
            sp_n = 0;
            sp_text(bpe_str(COMP_NAME_OFF[c], cb));
            sp_cat_b(S_LIT);
            sp_text(comp_val_text(c, (int)SK_VAL(3u, (uint32_t)m), vt));
            sp_print("MSG", sp_buf);
        }
    for (int i = 0; i < NPUNCH; i++) {
        sp_n = 0;
        sp_text(PUNCH_NAME[i]);
        sp_print("MSG", sp_buf);
    }
    sp_front(1);
    sp_print("WHERE", sp_buf);
    lst.open = keep_lst;
    ui.card = keep_card;
    ui.dirty = 0;
}
#endif

void ui_init(void)
{
    memset(&ui, 0, sizeof ui);
    memset(&lst, 0, sizeof lst);
    /* a button held across this screen starting again belongs to whatever was up before it, not to this one: it was
     * already taken (the restore's question takes HOME itself), and its release must not act here. This is the one
     * place that guarantees it, so every caller of app_ui_init gets it: boot, a restore whatever its answer, an update
     * that did not happen, a resource write. Without it a button still down when the question answered was a fresh
     * press to the next frame, and releasing it navigated a page (HOME: Arrange to Song) right after NOTHING CHANGED */
    ui.btn = plat_buttons();
    ui.btn_used = ui.btn;
    bands_forget();                              /* (what the bands remember against ui.frame: it starts over) */
    tap_reset();
    ui.touched = -1;
    ui.solo_tap_trk = 0xFF;
    bt.midi = (uint8_t)((proj.rsv[2] & BT_MIDI_OFF) == 0);   /* (Bluetooth MIDI as it was: on unless switched off) */
    bt.pin = -1;
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    cards_audit();
#endif
    ui.page = P_ARRANGE;                         /* (power-on: HOME's Arrange) */
    memset(kinds, 0, sizeof kinds);
    for (int k = 0; k < NKINDS; k++) {           /* (each kind's slot begins with C4 remembered) */
        kinds[k].rem[0] = 60;
        kinds[k].nrem = 1;
        kinds[k].bar_cut = 0xFF;
    }
    ui.in = kinds[content_kind(sel_trk())];
    ui.wv_step = 0xFF;
    ui.act_t = plat_ms();
    for (int t = 0; t < NSEQT; t++)
        weave_apply(t);
    ui.scene_seen = 0xFF;
    ui.scene_from = 0xFF;
    ui.last_inst = (uint8_t)(is_aux(sel_trk()) ? 0 : sel_trk());
    apply_brain_loaded();
    engine_tempo(proj.tempo_x10);
    engine_groove(proj.groove);
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
    if (getenv("LOOM_THEME"))                        /* the host's screenshots in another theme */
        proj.rsv[1] = (uint8_t)(THEME_SET | (uint32_t)atoi(getenv("LOOM_THEME")) % NTHEMES);
    theme = THEME_OF_PROJ();
#endif
}
void ui_clear(void) { lcd_fill(0, 0, 240, 240, K_BG); }   /* the screen, for the UI to draw on (app.c: after ui_init, or
                                                           * at the splash's end) */

/* autosave: a change is saved AUTOSAVE_MS after the last touch, when stopped and silent (a flash write cuts the
 * audio: no voice sounding, the output under -60 dB for about half a second, tails and echoes gone), not recording,
 * nothing asked or typed, and the project has a slot; quietly ("unsaved" goes), but a save that fails is said, once until
 * one works */
#define AUTOSAVE_MS 3000u
#define AUTOSAVE_QUIET 90u                       /* blocks of quiet (256 samples: about 0.5 s) */
static void autosave(void)
{
    int rc;
    if (!ui.dirty || (proj.rsv[2] & AUTOSAVE_OFF) || proj_slot >= NPROJ || playing() || rec_live() || ui.ask || lst.open ||
        ui.btn || ui.keys || plat_ms() - ui.act_t < AUTOSAVE_MS || eng_voices || eng_quiet < AUTOSAVE_QUIET)
        return;
    rc = project_save(proj_slot);
    if (rc == 0) {
        save_said = 0;
        ui.dirty = 0;
        return;
    }
    ui.act_t = plat_ms();                        /* (a failed or held write: try again later) */
    if (save_said != proj_slot + 1u && project_store_err() != 13)   /* (13: held while a backup streams, no failure) */
        say_save_failed(rc);
}
#ifdef PLAT_HOST
static void host_cell_check(void);                /* (host.c cellcheck) */
#endif
void ui_frame(void)
{
    input();
    aud_tick();
    bt_poll();
    kit_tick();
    if (ui.freeplay && (ui.page != P_STEPS || !is_seqt(sel_trk()) || is_aux(sel_trk())))
        ui.freeplay = 0;                         /* (free play lives on Steps: any way off it ends it) */
    if (tap.taps && plat_ms() - tap.last > TAP_RESET_MS)
        tap_reset();                             /* (no tap for a while: the next one starts again) */
    ed_check();                                  /* (a context that moved between frames: a scene or pattern the song
                                                  * or a knob took, a player turned, an engine turned kit - the editor
                                                  * and the steps' own list end together, and their releases write
                                                  * nothing) */
    if (ui.in.tap_copy && ui.page != P_STEPS)
        ui.in.tap_copy = 0;                      /* (the copy ends when it leaves Steps, the page that names it: its slot
                                                  * is the kind's, so a track of another kind puts it aside and gives it
                                                  * back, and a copy of another kind is not what a tap writes here
                                                  * anyway (copy_step_live, pages.c). The SEL list's copy stays) */
    if (playing() != ui.playing) {
        ui.playing = (uint8_t)playing();
        if (!ui.playing)
            rec_off();
    }
    cc_out_mutes();
    mix_send();
    kits_check();
    for (int t = 0; t < NTRK; t++)               /* each track's arp KEYS for the sequencer (140b9ab) */
        seq.player[t].arp_chords = (uint8_t)arp_chords(t);
    for (int t = 0; t < NTRK; t++)               /* each synth track's group for the sequencer (a MIDI track's: none) */
        seq.t[t].perc = (uint8_t)(is_midi(t) ? 0 : proj.trk[t].wv_plays >> GRP_SHIFT & 3u);
    if (cur_scene() != ui.scene_seen) {
        if (ui.scene_seen != 0xFF)               /* not boot's first catch-up: no Program Change for that */
            cc_out_scene(cur_scene());            /* (MIDI: its Program Change, midicc.c) */
        ui.scene_seen = (uint8_t)cur_scene();
        ui.scene_pg = (uint8_t)(cur_scene() / 16);   /* (the keys follow the scene playing to its page) */
        proj.trk[AUX_BRAIN].par[TP_E2] = pats.scene[cur_scene()].brain_key % 12u;
        proj.trk[AUX_BRAIN].par[TP_E3] = pats.scene[cur_scene()].brain_scale % NBS;
        if (ui.in.bar * 16 >= tp_len(tpat(sel_trk())))
            ui.in.bar = 0;
    }
    eng_midi_trk = proj.rsv[3] & OTHER_CH_OFF ? 0xFFu : (uint8_t)inst_trk();   /* channels 12-16's track (none: OTHER
                                                 * CHANNELS ignore), for the interrupt's midi_in */
#ifdef PLAT_HOST
    dirty_ok = 0;                                /* (MIDI in is a frame of its own for the guard) */
#endif
    cc_in_drain();                               /* MIDI in: the CC map, the scenes (midicc.c) */
    drawn_take();                                /* (what the render writes, as this frame follows, draws and lights
                                                  * it: one moment's) */
    if (seq.rec && playing() && steps_page(ui.page) && is_seqt(sel_trk()) && !ui.in.held &&
        drawn.step[sel_trk()] / 16 != ui.in.bar) { /* live recording: the bar shown follows the playhead (the user,
                                                  * 2026-12-04: a take that grows the pattern shows its new bars) */
        ui.in.bar = ui.in.bar_want = (uint8_t)(drawn.step[sel_trk()] / 16);
        ui.in.bar_cut = 0xFF;
    }
    ed_check();                                  /* (the frame's own asynchronous changes - the scene or the pattern a
                                                  * cue brought in, the bar a take moved to - before anything below
                                                  * draws or predicts from them) */
    if (pat_no_room) {                           /* a step written with no page free (pattern.c pat_stw): it went nowhere */
        pat_no_room = 0;
        say_no_bb(S_NO_ROOM, S_THE_PATTERNS_ARE_FULL);
    }
    if (seq.note_dirty) {                        /* (local fork) a take wrote notes or the weave */
        mv_written();                            /* (an open move/rotate preview: the write is not its) */
        seq.note_dirty = 0;
        dirty_allow();
        mark_dirty();
    }
    {                                            /* where live recording writes: REPLACE clears only that track (a THROW
                                                  * take: the throws; a WEAVE take records no track's steps) */
        int st = sel_trk();
        seq.rec_target = (uint8_t)(st == AUX_BRAIN || st == AUX_PUNCH ? st : st == AUX_WEAVE ? 0xFF : inst_trk());
    }
    seq.rec_auto = (uint8_t)(rec_mode() == 0);
    seq.rec_replace = (uint8_t)(rec_mode() == 2);
    seq.rec_extend = (uint8_t)(rec_mode() == 3);
    ink_follow();
    if (ui.wv_latched && !proj.trk[AUX_WEAVE].par[TP_E1]) {   /* latch off: the latched weaves end */
        ui.wv_latched = 0;
        seq.wv_live = ui.wv_held;
    }
    autosave();
    mod_take();                                  /* (MOD VIEW: the engine's values for this frame's pictures) */
    tk_predict();                                /* (what each key plays next, for the tick: after everything this frame
                                                  * changes, before its draw) */
    draw_header();
    if (lst.open && !ui.card)
        draw_list();                              /* row canvases fit the strip: no replay of the whole list */
    else
        gfx_bands(draw_page, ui.sig, sizeof ui.sig / sizeof ui.sig[0], GB_MAIN);
#ifdef PLAT_HOST
    if (cell_frame == ui.frame)
        host_cell_check();                       /* (cellcheck: the cells drawn alone against the page drawn whole) */
#endif
    if (!(lst.open && !ui.card) && !(ui.card && band != &BANDS[0])) {   /* (large type: a card over them too) */
        draw_tag();
        gfx_bands(draw_knobs, ui.sig, sizeof ui.sig / sizeof ui.sig[0], GB_KNOBS);   /* (local fork: in bands) */
    }
    draw_footer();
    leds();
    speak();
    ann_tick(plat_ms());
    scope_idle();
    ui.frame++;
}

void ui_input_only(void) { input(); tk_predict(); /* (what each key plays next: the tick's) */ }
void ui_input_swallow(void)                      /* the splash's frames (app.c): what is pressed or turned now does
                                                  * nothing, then or after (a button held through the end is used; a
                                                  * key held is not a new press; the detents are read and dropped) */
{
    ui.btn = plat_buttons();
    ui.btn_used |= ui.btn;
    ui.keys = tk_keys;
    for (int e = 0; e < NE; e++)
        (void)plat_enc(e);
}
void ui_redraw(void)                             /* every band drawn again at the next frame (their signatures forgotten) */
{
    for (uint32_t i = 0; i < sizeof ui.sig / sizeof ui.sig[0]; i++)
        ui.sig[i] = 0;
}
