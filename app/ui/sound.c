/* SPDX-License-Identifier: MPL-2.0 */
/* The input's sound.c: a track's sound: its parameters set, the mixer, the presets and Band's list. A part of ui.c, which says the order. */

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
/* A browse: PRESETS, ROLE and ENGINE turned on Band on one track, however slowly, one undo step. Its step is the
 * history's newest (a sound's stage, the dropped locks' joined under it), closed at once, so no edit runs on into it; the
 * next turn takes it back before it loads (browse_back). BR_TOP says that newest step is the browse's: only band_preset
 * sets it, and what puts another there or ends the browse clears it (undo_run, do_undo, band_follow: a track picked, Band
 * arrived on, a project loaded there), so a step not its own is never taken back. No stage is evicted from the top */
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
