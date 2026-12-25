/* SPDX-License-Identifier: MPL-2.0 */
/* The input's saves.c: what is saved and loaded: user presets, kits, projects. A part of ui.c, which says the order. */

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
/* A load selects the project's track, and a track has different pages (pages/slots.c grp_pages): keep the page when the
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
