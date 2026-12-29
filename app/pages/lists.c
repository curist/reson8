/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' lists.c: the SEL lists' rows. A part of pages.c, which says the order. */

/* ------------------------------------------------------------- lists --- */
static __attribute__((noinline)) void list_add(text_in name, text_in val, int kind, int id)   /* (its name's bytes stay where they are) */
{
    if (lst.n >= LIST_ROWS)
        return;
    lst.row[lst.n].name = name.t;
    s_cat_n(lst.row[lst.n].val, val, sizeof lst.row[0].val);
    lst.row[lst.n].kind = (uint8_t)kind;
    lst.row[lst.n].id = (uint8_t)id;
    lst.row[lst.n].off = 0;
    lst.row[lst.n].note = 0;
    lst.row[lst.n].two = 0;
    lst.n++;
}
/* Rows with a standard action label share the lookup and append code. */
__attribute__((noinline)) static void list_named(int action, text_in value, int kind)
{
    list_add(TXT(ACTION_NAME_OFF[action]), value, kind, action);
}
static void list_off(void) { if (lst.n) lst.row[lst.n - 1].off = 1; }   /* the row just added: there, not usable now */
static __attribute__((noinline)) void list_two(int on)   /* the row just added has two values: on or off, a switch SEL
                                                  * flips (two other words, standard / host: a setting as any) */
{
    const char *v = lst.n ? lst.row[lst.n - 1].val : "";
    if (v[0] == 'o' && (v[1] == 'f' || (v[1] == 'n' && !v[2])))
        lst.row[lst.n - 1].two = on ? 2 : 1;
}
static __attribute__((noinline)) void list_onoff(int id, int on)   /* a setting that is on or off */
{
    list_named(id, on ? T(on) : T(off), LK_PICK);
    list_two(on);
}
static void list_menu(text_in name, text_in val, int sm) { list_add(name, val, LK_MENU, sm); }
static text_t list_title(void)                    /* the header's name for the list open (and the reader's) */
{
    if (lst.bt)
        return lst.bt == 1 ? T(Audio_Devices) : T(MIDI_Devices);
    if (lst.sub >= SM_PAGE)
        return page_name_of(lst.sub - SM_PAGE, sel_trk());
    if (lst.sub)
        return nm_at(SM_NAME, lst.sub);
    return page_name_of(ui.page, sel_trk());
}
static void list_actions(const uint8_t *actions)
{
    for (; *actions != UINT8_MAX; actions++)
        list_named(*actions, 0, LK_ACTION);
}
/* the bit-flag settings (proj.rsv[rsv]): their rows for list_settings/list_home and their turns (ui/lists.c list_change_do).
 * inv: a set bit means off; off_s/on_s: the row's words in the cold string pool */
typedef struct { uint8_t id, rsv, bit, inv; name_t off_s, on_s; } bit_set_t;
static const bit_set_t BIT_SET[] = {
    {A_CC_OUT,     2, CC_OUT_OFF,    1, N_S_OFF, N_S_ON},
    {A_SCENES_OUT, 2, SCENES_OUT,    0, N_S_OFF, N_S_ON},
    {A_CC_IN,      3, CC_IN_ENDLESS, 0, N_S_ABSOLUTE, N_S_RELATIVE},
    {A_OTHER_CH,   3, OTHER_CH_OFF,  0, N_S_PLAY_SELECTED, N_S_IGNORE},
    {A_MOD_VIEW,   3, MOD_VIEW_OFF,  1, N_S_OFF, N_S_ON},
    {A_AUTOSAVE,   2, AUTOSAVE_OFF,  1, N_S_OFF, N_S_ON},
    {A_LOOP_FREE,  2, LOOP_FREE,     0, N_S_BACK_IN_TIME, N_S_WHERE_IT_LEFT},
};
/* SWITCH SCENES AT: when a scene's key lands (engine.h SCENE_*), in the list's order: next bar, 2 bars, 4 bars, T1 end */
static const uint8_t SCENE_AT[4] = {SCENE_BAR, SCENE_BARS2, SCENE_BARS4, SCENE_END};
static int scene_at(void)
{
    const int end = (proj.rsv[2] & SCENES_AT_END) != 0;
    return proj.rsv[3] & SCENES_AT_BARS ? 1 + end : end ? 3 : 0;
}
static text_t scene_at_name(int when)              /* on Arrange and as a key is pressed */
{
    return when == SCENE_END ? S_AT_T1_END : when == SCENE_BARS4 ? S_4_BARS : when == SCENE_BARS2 ? S_2_BARS : S_NEXT_BAR;
}
static __attribute__((noinline)) void list_bit_sets(int from, int n)
{
    for (int i = from; i < from + n; i++) {
        const bit_set_t *b = &BIT_SET[i];
        const int on = ((proj.rsv[b->rsv] & b->bit) != 0) ^ b->inv;
        list_named(b->id, TXT(on ? b->on_s : b->off_s), LK_PICK);
        list_two(on);
    }
}
static void proj_slot_text(int slot, char *t)     /* "Project 2", "Project 3 (open)", "Project 1 (empty)": a project is its slot
                                                   * (no names) */
{
    char *e = num_s((uint32_t)slot + 1u, s_cat(t, S_PROJECT_2));
    if (slot == proj_slot)
        s_cat(e, S_OPEN);
    else if (!project_exists(slot))
        s_cat(e, S_EMPTY_2);
}
/* the kits (a kit track's SELECT list): the factory kits (project.c NFKITS, kit_name: Loom, then tools/gen_kits.py's),
 * then the user's (project.c user_kit_name) */
#define NKITS (NFKITS + NUSER_KITS)
static void kit_label(int k, char *t)              /* "Loom", "K2 deep", "K3 (empty)" */
{
    if (k < NFKITS) {
        s_cat(t, kit_name(k));
        return;
    }
    k -= NFKITS;
    t = num_s((uint32_t)k + 1u, s_cat(t, S_K));
    if (user_kit_name[k][0])
        s_cat(s_cat(t, S_LIT), user_kit_name[k]);
    else
        s_cat(t, S_EMPTY_2);
}
static void list_midi_ch(int trk)                  /* the track's MIDI channel: its notes and CCs out, and in */
{
    char v[4];
    num_s((uint32_t)tp_midi_ch(proj.trk[trk].par, trk) + 1u, v);
    list_named(A_MIDI_CH, v, LK_PICK);
}
static void list_midi_out(int trk)                 /* the track's notes out, on its channel (with Setup's NOTES) */
{
    list_onoff(A_MIDI_OUT, proj.trk[trk].par[TP_CHAN] & 1u);
    list_midi_ch(trk);
}
static void list_clip_step(void)                   /* a held step's list, after its notes: clear it, copy it, paste a
                                                    * step, its locks cleared */
{
    static const uint8_t A0[] = {A_CLEAR_STEP, A_COPY_STEP, UINT8_MAX};
    static const uint8_t AP[2] = {A_PASTE_STEP, A_PASTE_LOCKS};
    const int ok = clip_ok && clip_kind == CK_STEP;
    list_actions(A0);
    for (int i = 0; i < 2; i++) {
        list_named(AP[i], ok ? 0 : S_NO_COPY, LK_ACTION);
        if (!ok)
            list_off();
    }
    list_named(A_CLEAR_STEP_LOCKS, 0, LK_ACTION);
}
/* the Bluetooth lists (GLO's AUDIO DEVICE and MIDI DEVICE, SEL): a first line that says what to do, then the
 * devices (audio: the remembered ones first), each labelled */
static char bt_note[32];
static void list_note(text_t t)                 /* (0: none yet) */
{
    s_cat_n(bt_note, t, sizeof bt_note);
    list_add(bt_note, 0, LK_NOTE, 0);
}
static void list_bt_audio(void)
{
    int st = BTA(state)(), n = 0, i, k, look = st == PLAT_BTA_SCANNING || audio_blk_owner() != 1;   /* (or the radio not yet Bluetooth's) */
    list_note(0);
    for (i = 0; n < BT_ROWS && BTA(known)(i, bt_nm[n]); i++, n++) {
        bt_ix[n] = (uint8_t)(0x80 | i);
        list_add(bt_nm[n], i == bt.cur && st != PLAT_BTA_OFF && st != PLAT_BTA_SCANNING && st != PLAT_BTA_NONE &&
                           st != PLAT_BTA_FOUND ? bt_state_word(st) : T(paired), LK_ACTION, A_BT_DEV);
    }
    k = n;
    for (i = 0; n < BT_ROWS && BTA(found)(i, bt_nm[n]); i++) {
        int seen = 0;
        for (int j = 0; j < k; j++)                  /* (a remembered one found again: its row already) */
            seen |= s_eq(bt_nm[j], bt_nm[n]);
        if (seen)
            continue;
        bt_ix[n] = (uint8_t)i;
        list_add(bt_nm[n++], T(new), LK_ACTION, A_BT_DEV);
    }
    s_cat(bt_note, look ? n ? S_CHOOSE_ONE_AND_PRESS_SEL : S_LOOKING_FOR_DEVICES : n ? S_CHOOSE_ONE_AND_PRESS_SEL : S_NONE_FOUND_TURN_ON_PAIRING);
    list_named(A_BT_LOOK, look ? T(looking) : TXT(NM_BLANK), LK_ACTION);
    if (k) {
        char nm[17];
        if (ui.pick_bt >= k)
            ui.pick_bt = 0;
        BTA(known)(ui.pick_bt, nm);
        list_named(A_BT_FORGET, nm, LK_PICK);
    }
}
static void list_bt_dev(void)
{
    int n;
    if (btdev_busy()) {
        list_note(btdev_ready() ? S_PRESS_SEL_TO_DISCONNECT : S_CONNECTING_2);
        list_named(A_BT_DISCONNECT, btdev_name(), LK_ACTION);
        return;
    }
    list_note(0);
    for (n = 0; n < BT_ROWS && btdev_found(n, bt_nm[n], 0); n++)
        list_add(bt_nm[n], T(found), LK_ACTION, A_BT_DEV);
    s_cat(bt_note, n ? S_CHOOSE_ONE_AND_PRESS_SEL : plat_ms() - bt.t0 < 8000u ? S_LOOKING_FOR_MIDI_DEVICES : S_NONE_FOUND_YET_IS_IT_ON);
}
/* the first empty pattern of a track (its steps all empty), not the one shown; -1 none */
/* (ours) the pattern a track's weave takes its B from, when that is the track's own (WITH its own track): KEEP AS PATTERN
 * must not write into it while it weaves; -1 otherwise */
static int weave_own_b(int trk) { return wv_from(trk) == trk + 1 ? wv_pat(trk) : -1; }
static int pat_first_empty(int trk, int skip)   /* skip: a pattern it may not name (-1 none) */
{
    for (int p = 0; p < NPATT; p++) {
        int empty = p != cur_pat(trk) && p != skip &&
                    lfind(trk, p, LANE_EUC, 0) < 0;   /* (ours) a Euclid is the pattern's content: COPY TO
                                                                     * EMPTY would clear it, KEEP WEAVE play it under the weave */
        for (int i = 0; i < NSTEP && empty; i++)
            empty = step_empty(pst(&pats.pat[trk][p], i));
        if (empty)
            return p;
    }
    return -1;
}
static void list_head(text_in t) { list_add(t, 0, LK_HEAD, 0); }   /* (the reader keeps it: ui/speak.c list_sec) */
static void list_head_slot(text_t t)              /* "slot 2", "end of slot 2" (ours: kept in the row's own value) */
{
    char *v = lst.row[lst.n].val, *e;
    list_head(v);
    e = s_cat(v, t);
    if (ui.name_slot < pats.song.len)
        num_s((uint32_t)ui.name_slot + 1u, e);
}
static __attribute__((noinline)) void list_pick_none(int action, text_t v)   /* a setting; "-" (S_LIT_10): not usable now */
{
    list_named(action, v, LK_PICK);
    if (v == S_LIT_10)
        list_off();
}
/* SEL on the LFO's TARGET: every target the track has, in groups, the one in use marked (ui/actions.c list_sel) */
__attribute__((noinline)) static void list_lfo_targets(int trk)
{
    const uint8_t *par = proj.trk[trk].par;
    NAMES_H(LFO_GROUP, 3, "envelope", "filter", "sound");
    int m, x, was = -1;
    for (int i = 0; i < NLFO_TARGET; i++) {
        text_t nm = lfo_target_at(par, i, &m, &x);
        const int g = m == LD_AMP && x > 2 ? 4 + (x > 5) : m;
        if (!nm)
            continue;
        if (g != was && !is_midi(trk))
            list_head(g == 4 ? T(insert_1) : g == 5 ? T(insert_2) : g ? nm_at(LFO_GROUP, g - 1) : nm_at(EG_NAME, par[TP_ENGINE] % NENGINE));
        was = g;
        list_add(nm, x == par[TP_LX] && (is_midi(trk) || m == (par[TP_LDEST] & 3)) ? T(in_use) : 0, LK_ACTION, A_EFFECT);
    }
}
static void list_page_knobs(int p, uint32_t mask)  /* page P's knobs (bit i: knob i) not listed yet */
{
    knob_t k[4];
    uint8_t keep = ui.page;
    ui.page = (uint8_t)p;
    page_knobs(k);
    ui.page = keep;
    for (int i = 0; i < 4; i++) {
        int seen = 0;
        if (!(mask >> i & 1u) || !k[i].name)
            continue;
        for (int j = 0; j < lst.n; j++)          /* (a knob twice on a page, or on Steps and Bar: GROOVE; on two
                                                  * pages of one name, two things: the filter envelope's attack) */
            seen |= lst.row[j].kind == LK_KNOB && ((lst.row[j].id >> 2) == p || (steps_page(lst.row[j].id >> 2) &&
                    steps_page(p))) && s_eq(lst.row[j].name, k[i].name) && s_eq(lst.row[j].val, k[i].val);
        if (!seen) {
            list_add(k[i].name, k[i].val, LK_KNOB, p << 2 | i);
            if (k[i].max == 1)                       /* (on or off: a switch) */
                list_two(k[i].num);
        }
    }
}
/* a slot's value pr past its page's knobs (a track's values par; none: "-"), its name in capitals: its list row */
static void list_slot_row(const uint8_t *par, int pr, char *nm, int act)
{
    const tp_info_t *in = tp_info_par(pr, par);
    char num[16], unit[6], vt[16];
    if (NM_IS_NONE(in->name))
        return;
    s_cat_n(nm, TXT(in->name), 12u);
    upcase(nm);
    tp_text_par(pr, par[pr], par, num, unit);
    vt[0] = 0;
    s_cat(unit[0] ? s_cat(s_cat(vt, num), unit[0] == '%' ? "" : " ") : s_cat(vt, num), unit);
    list_add(nm, vt, LK_PICK, act);
    if (in->hi - in->lo == 1)
        list_two(par[pr] != in->lo);
}
static void list_page_section(int p)              /* a page's knobs under its name (none new: no name) */
{
    int n = lst.n;
    list_head(page_name_of(p, sel_trk()));
    list_page_knobs(p, 15u);
    if (lst.n == n + 1)
        lst.n = (uint8_t)n;
}
static const uint8_t ME_ROW[3] = {ME_TGT, ME_S, ME_LOOP};   /* a mod envelope's SEL rows (A_ME_TGT1 ..: three each) */
static void list_menv(int e)                     /* mod envelope e's rows: TARGET, SUSTAIN, LOOP */
{
    static char nm[3][12];
    for (int r = 0; r < 3; r++)
        list_slot_row(proj.trk[sel_trk()].par, TP_ME(e, ME_ROW[r]), nm[r], A_ME_TGT1 + e * 3 + r);
}
static int pick_amount(int v) { return v ? v : 1; }   /* SHIFT NOTES', ROTATE's amount (never 0) */
/* the MOD page's list, in sections: "lanes" (each its target, glide or step; SEL picks it), "this lane: N, target"
 * (GLIDE / STEP; its target: TRACK, PAGE and KNOB, ALGORITHM moves the lane there at once, its steps and values kept;
 * LEARN: the next knob turned by hand; REMOVE, CLEAR), "new lane" (TRACK, PAGE and KNOB: ALGORITHM; ADD LANE; LEARN:
 * the next knob turned by hand). The scene's MOD pattern "-": a note */
NAMES_H(MOD_ROW, NMODL, "LANE 1", "LANE 2", "LANE 3", "LANE 4", "LANE 5", "LANE 6", "LANE 7", "LANE 8");
static void list_mod_target(int tg, int p, int ida)   /* TRACK, PAGE, KNOB of target (tg, p): ids ida, + 1, + 2 */
{
    char t[MOD_NAME];
    int pg = -1, pi;
    if (p >= 0 && ida == A_MOD_TTRK)
        mod_locate(tg, p, &pi, &pg);
    else if (ida == A_MOD_TRK)
        p = mod_pick_param(&pg);
    {                                                /* "T5 hybrid - name": its engine and its sound (LOOM dce199b6) */
        char tr[8 + 12 + NAME_LEN];
        char *e = s_cat(tr, tg == MODT_MST ? "master" : TRACK_NAME[tg]);
        if (tg < NTRK) {
            const text_t eg = nm_at(EG_NAME, proj.trk[tg].par[TP_ENGINE] % NENGINE);
            const char *nm = proj.trk[tg].name;
            const int own = nm[0] && !s_eq(nm, eg);
            e = s_cat(s_cat(e, S_LIT), LARGE && own ? PLAIN(nm) : eg);   /* (large type: room for the sound's name alone) */
            if (own && !LARGE)
                s_cat(s_cat(e, S_LIT_16), nm);
        }
        list_add(TXT(ACTION_NAME_OFF[ida]), tr, LK_PICK, ida);
    }
    {                                                /* the page, with what it holds: "Insert 2 (phaser)", "Engine
                                                      * (knit)", "Filter (lp24)", "Players (arp)" (LOOM a543ed69, 130a966c) */
        char pn[32];
        char *e = s_cat(pn, pg < 0 ? TXT(NM_NONE) : page_name_of(pg, tg == MODT_MST ? 0 : tg));
        text_t w = 0;
        if (tg < NTRK) {
            const uint8_t *par = proj.trk[tg].par;
            if (pg == P_CHARACTER || pg == P_INSERT2) {
                const int ef = par[pg == P_CHARACTER ? TP_CTYPE : TP_I2EF];
                w = TXT(EFX[ef < NEF ? ef : EF_OFF].name);
            } else if (pg == P_ENGINE)
                w = nm_at(EG_NAME, par[TP_ENGINE] % NENGINE);
            else if (pg == P_FILTER) {
                const tp_info_t *in = tp_info_par(TP_FTYPE, par);
                if (in->kind == PK_NAMES && in->names)
                    w = nm_at(in->names, par[TP_FTYPE] % (in->hi + 1));
            } else if (pg >= P_PLAYERS && pg <= P_PLAYERS3)
                w = nm_at(tp_info_par(TP_PLAYER, par)->names, par[TP_PLAYER] % NPL);
        }
        if (w)
            s_cat(s_cat(s_cat(e, S_LIT_23), w), S_LIT_17);
        list_add(TXT(ACTION_NAME_OFF[ida + 1]), pn, LK_PICK, ida + 1);
    }
    t[0] = 0;
    if (p >= 0)
        mod_tgt_name(tg, p, t);
    list_add(TXT(ACTION_NAME_OFF[ida + 2]), p >= 0 ? t + s_len(tg == MODT_MST ? "master " : TRACK_NAME[tg]) + (tg != MODT_MST)
                                          : "-", LK_PICK, ida + 2);
}
static void list_mod(void)
{
    static char th[40];
    uint8_t ix[NMODL];
    char t[MOD_NAME + 12], at[MOD_NAME];             /* (t: the name, ", " and a shape's) */
    const int n = mod_lanes_now(ix), l = mod_lane_now();
    int pg, p;
    list_head(T(lanes));
    if (mod_none()) {
        list_add(S_NO_MOD_PATTERN_YET, S_TURN_KNOB_1, LK_NOTE, 0);
        return;
    }
    if (!n)
        list_add(S_NO_LANES_YET, S_ADD_ONE_BELOW, LK_NOTE, 0);
    for (int i = 0; i < n; i++) {                    /* "T2 cutoff, glide" */
        mod_tgt_name(lane_mod_tgt(&pats.lane[ix[i]]), pats.lane[ix[i]].param, t);
        s_cat(s_cat(t + s_len(t), S_LIT_2), nm_at(LANE_SHAPE_NAME, lane_shape(&pats.lane[ix[i]])));
        list_add(nm_at(MOD_ROW, i), t, LK_ACTION, A_MOD_LANE);
    }
    if (l >= 0) {                                    /* "this lane: 2, T2 cutoff" (the heads' face has no middle dot) */
        const lane_t *L = &pats.lane[l];
        th[0] = 0;
        mod_tgt_name(lane_mod_tgt(L), L->param,
                     s_cat(num_s((uint32_t)ui.mod_lane % NMODL + 1u, s_cat(th, S_LANE_2)), S_LIT_2));
        list_head(th);
        list_named(A_MOD_KIND, nm_at(LANE_SHAPE_NAME, lane_shape(L)), LK_PICK);
        list_mod_target(lane_mod_tgt(L), L->param, A_MOD_TTRK);
        list_named(A_MOD_TLEARN, ui.mod_learn == 2 ? S_TURN_A_KNOB : S_FROM_A_KNOB, LK_ACTION);
        {
            static const uint8_t MR[] = {A_MOD_REMOVE, A_MOD_CLEAR, UINT8_MAX};
            list_actions(MR);
        }
    }
    list_head(T(new_lane));
    list_mod_target(mod_pick_tgt(), -1, A_MOD_TRK);
    p = mod_pick_param(&pg);
    at[0] = 0;
    if (p < 0 || n >= NMODL)
        s_cat(at, p < 0 ? S_NONE_ON_THAT_KNOB : S_ALL_EIGHT_USED);
    else
        mod_tgt_name(mod_pick_tgt(), p, at);
    list_named(A_MOD_ADD, at, LK_ACTION);
    list_named(A_MOD_LEARN, ui.mod_learn == 1 ? S_TURN_A_KNOB : S_FROM_A_KNOB, LK_ACTION);
}
static void list_paste(int ok, text_t what)   /* PASTE: whole or its locks only; nothing of the kind copied: dimmed */
{
    list_named(A_PASTE, !ok ? S_NOTHING_COPIED : ui.pick_paste & 1u ? S_LOCKS_ONLY : what, ok ? LK_PICK : LK_ACTION);
    if (!ok)
        list_off();
}
/* Steps and Bar: the pattern's actions, then the bar's */
static void list_steps(int trk)
{
    static const uint8_t BA[] = {A_CLEAR_BAR, A_DUP_BAR, A_DEL_BAR, UINT8_MAX};
    static char bar_t[8];
    char v[16];
    int to = pat_first_empty(trk, -1), paste = clip_ok && clip_kind != CK_STEP;   /* (a step pastes onto steps held) */
    list_head(T(pattern));
    if (to >= 0)
        num_s((uint32_t)to + 1u, s_cat(v, S_P_2));
    else
        s_cat(v, S_ALL_FULL);
    list_named(A_COPY_EMPTY, v, LK_ACTION);
    list_named(A_COPY_PAT, 0, LK_ACTION);
    list_paste(paste && clip_kind == CK_PAT, S_PATTERN_2);
    list_named(A_CLEAR, TXT(CLEAR_WHAT[ui.pick_clear % 3u]), LK_PICK);
    if (is_drum(trk)) {                              /* the key shown, alone: "CLEAR HAT" (LOOM c354626b; a tester: the
                                                      * hats cleared at once, 2026-12-15) */
        static char cs_t[20];
        s_cat(s_cat(cs_t, S_CLEAR), TXT(DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]));
        upcase(cs_t);
        list_add(cs_t, 0, LK_ACTION, A_CLEAR_SOUND);
    }
    {
        int r = pick_amount(ui.pick_rot);
        num_s((uint32_t)(r < 0 ? -r : r), s_cat(v, r < 0 ? S_L : S_R));
        list_named(A_ROTATE, v, LK_PICK);
    }
    if (!is_drum(trk) && trk != AUX_PUNCH) {         /* (a kit's notes are its sounds, THROW's its effects) */
        int s = pick_amount(ui.pick_shift);
        num_s((uint32_t)(s < 0 ? -s : s), s_cat(v, s < 0 ? S_LIT_10 : S_LIT_5));
        list_named(A_SHIFT, v, LK_PICK);
    }
    list_named(A_DOUBLE, 0, LK_ACTION);
    num_s((uint32_t)ui.in.bar + 1u, s_cat(bar_t, S_BAR_3));
    list_head(bar_t);
    list_named(A_LOOP_BAR, bar_loop(trk) == ui.in.bar ? T(on) : T(off), LK_ACTION);
    list_named(A_COPY_BAR, 0, LK_ACTION);
    list_paste(paste && clip_kind == CK_BAR, S_BAR_2);
    list_actions(BA);
}
/* the projects (GLO's PROJECTS, and HOME's list: this tree's projects were there; LOOM 481c9e7): the slots, the open one
 * marked, each with its tempo and scenes as saved, then SAVE TO and NEW PROJECT */
static void proj_summary(int slot, char *t)        /* "122 bpm, 4 scenes", "98.5 bpm", "empty" */
{
    uint16_t tx;
    uint8_t ns;
    char *e;
    if (!project_slot_info(slot, &tx, &ns)) {
        s_cat(t, S_EMPTY_3);
        return;
    }
    if (!tx) {                                     /* (a project this build cannot read: its slot is held) */
        s_cat(t, S_NOT_READABLE);
        return;
    }
    e = num_s(tx / 10u, t);
    if (tx % 10u) {
        *e++ = '.';
        e = num_s(tx % 10u, e);
    }
    e = s_cat(e, S_BPM);
    if (ns)                                        /* (0: saved before the count was kept) */
        s_cat(num_s(ns, s_cat(e, S_LIT_2)), ns == 1 ? S_SCENE_5 : S_SCENES_3);
}
static void list_projects(void)
{
    char v[32];                                    /* (list_add copies a value) */
    for (int s = 0; s < NPROJ; s++) {
        v[0] = 0;
        /* the open one's: "open, 98.5 bpm, 2 scenes" (after its name there is no room for both) */
        proj_summary(s, s == proj_slot ? s_cat(v, S_OPEN_3) : v);
        list_named(A_PROJ1 + s, v, LK_ACTION);
    }
    v[0] = 0;
    proj_slot_text(ui.pick_save % NPROJ, v);
    list_named(A_SAVE_TO, v, LK_PICK);
    list_named(A_NEW_PROJ, 0, LK_ACTION);
}
/* RANDOMIZE T2 TO T8, on HOME's three pages: how many of them are kept; dimmed when it could change none */
static void list_rnd_tracks(void)
{
    char v[12];
    int kept = 0, any = 0;
    v[0] = 0;
    for (int t = 1; t < NTRK; t++) {
        kept += band_keep >> t & 1;
        any |= rnd_free(t);
    }
    if (!any)
        s_cat(v, S_NONE_FREE);
    else if (kept)
        s_cat(num_s((uint32_t)kept, v), S_KEPT_2);
    list_named(A_RANDOM_SOUNDS, v, LK_ACTION);
    if (!any)
        list_off();
}
/* Band: the picked track's rows, then the band's */
static void list_band(void)
{
    const int trk = band_trk(), kept = band_keep >> trk & 1;
    text_t why = 0;
    band_see();
    if (kept)
        why = S_KEPT;
    else if (band_seen.n <= (band_seen.at >= 0))
        why = band_seen.n ? S_NO_OTHER : S_NO_PRESETS_2;
    list_head(T(band));
    if (!why)
        list_named(A_RANDOM_PRESET, TRACK_NAME[trk], LK_ACTION);
    else {
        list_named(A_RANDOM_PRESET, why, LK_ACTION);
        list_off();
    }
    list_onoff(A_KEEP, kept);
    list_rnd_tracks();
}
/* HOME: the page's own first (Song: the song; Arrange: the scenes; Band: the band, and neither of those), then the
 * projects */
static void list_home(int keep)
{
    static const uint8_t SA[] = {A_INSERT_SLOT, A_DUP_SLOT, A_DELETE_SLOT, UINT8_MAX};
    char scl_t[12];
    if (keep == P_BAND)
        list_band();
    else for (int i = 0; i < 2; i++)
        if ((i == 0) == (keep == P_SONG)) {
            list_head(T(song));
            list_named(A_PLAY_SONG, 0, LK_ACTION);
            list_named(A_LOOP_LEAD, loop_lead == 2 ? S_2_BARS : loop_lead == 8 ? S_8_BARS : S_4_BARS, LK_PICK);
            list_named(A_CLEAR_SONG, 0, LK_ACTION);
            {                                        /* the slot picked, then its end: a riser with its tail into the
                                                      * next slot, or a cut (none: "-", the rows in their places) */
                const song_slot_t *sl = ui.name_slot < pats.song.len ? &pats.song.slot[ui.name_slot] : 0;
                const int e = sl ? slot_ending(sl) : END_NONE;
                list_head_slot(S_SLOT_2);
                list_actions(SA);
                list_head_slot(S_END_OF_SLOT);
                list_pick_none(A_RISE, sl ? TXT(END_NAME[e]) : S_LIT_10);
                list_pick_none(A_CUT, e ? TXT(END_LEN[e - 1][(e == END_RISER ? sl->rise : slot_tail(sl)) - 1]) : S_LIT_10);
                list_pick_none(A_TAIL, e == END_RISER ? TXT(TAIL_NAME[slot_tail(sl)]) : S_LIT_10);
            }
        } else {
            list_head(T(scenes));
            list_named(A_SCENE_AT, scene_at() == 3 ? S_T1_END : scene_at_name(SCENE_AT[scene_at()]), LK_PICK);
            list_named(A_METER, METER_NAME[meter_of(pats.song.meter)], LK_PICK);
            list_named(A_COPY_SCENE, 0, LK_ACTION);
            scl_t[0] = 0;
            if (scene_clip && scene_clip - 1 != cur_scene() && pats.scene[scene_clip - 1].used) {
                num_s((uint32_t)scene_clip, s_cat(scl_t, S_FROM_S));
                list_named(A_PASTE_SCENE, scl_t, LK_ACTION);
            } else {
                list_named(A_PASTE_SCENE, scene_clip ? S_COPIED_FROM_HERE : S_NOTHING_COPIED, LK_ACTION);
                list_off();
            }
            list_named(A_CLEAR_SCENE, 0, LK_ACTION);
        }
    list_head(T(project));
    list_projects();
    if (keep != P_BAND)
        list_rnd_tracks();
    list_named(A_PANIC, 0, LK_ACTION);
}
/* PASTE SOUND, from the track copied (none, or another kind: there, dimmed) */
static void list_paste_sound(int paste, int sc, name_t nm)   /* (nm: PASTE SOUND, a kit's PASTE KIT) */
{
    char from_t[12];
    from_t[0] = 0;
    if (paste) {
        num_s((uint32_t)sc + 1u, s_cat(from_t, S_FROM_T));
        list_add(TXT(nm), from_t, LK_ACTION, A_PASTE_SOUND);
        return;
    }
    list_add(TXT(nm), snd_clip && sc == sel_trk() ? S_COPIED_FROM_HERE : S_NOTHING_COPIED, LK_ACTION, A_PASTE_SOUND);
    list_off();
}
/* EDIT: the sound's actions (EDIT only: the other buttons' lists are their knobs) */
static void list_slot(int pg);
static void list_sound(int trk)
{
    static char nm[NTRK][16];                    /* (its rows' names: list_add keeps the pointer) */
    char t[24];                                  /* (list_add copies a value) */
    int sc = snd_clip ? snd_clip - 1 : -1, paste = sc >= 0 && sc != trk && sc < NTRK && is_drum(sc) == is_drum(trk);
    if (trk == AUX_BRAIN) {
        list_head(T(follow));
        for (int tr = 0; tr < NTRK; tr++) {
            s_cat(num_s((uint32_t)tr + 1u, s_cat(nm[tr], S_T)), S_FOLLOWS);
            list_add(nm[tr], nm_at(FOLLOW_NAME, proj.trk[tr].par[TP_BRAIN] % NBM), LK_PICK, A_FOLLOW);
        }
    } else if (is_fx(trk)) {                      /* an effect track: its slot's own list (the catalog, the extras, the
                                                  * filter it feeds) */
        list_slot(fx_pg(trk));
        return;
    } else if (is_drum(trk)) {                     /* the drum shown first (edited most: its play mode, COPY SOUND for
                                                    * that drum), then the kit (COPY KIT for all eleven), then MIDI (LOOM
                                                    * 2456c372) */
        const int k = ui.in.dsound % DL_NSOUND;
        list_head(TXT(DL_SOUND_NAME[k]));
        list_add(TXT(ACTION_NAME_OFF[A_PLAYMODE]), nm_at(PM_NAME, proj.trk[trk].par[TP_DRUM(k, DP_MODE)] % NPM), LK_PICK, A_PLAYMODE);
        list_add(TXT(ACTION_NAME_OFF[A_COPY_SOUND]), 0, LK_ACTION, A_COPY_KEY);
        if (key_clip && key_clip - 1 < NTRK && is_drum(key_clip - 1) && (key_clip - 1 != trk || key_clip_k != k)) {
            char *e = s_cat(t, S_FROM);
            if (key_clip - 1 != trk)
                e = s_cat(num_s((uint32_t)key_clip, s_cat(e, S_T)), S_LIT);
            s_cat(e, TXT(DL_SOUND_NAME[key_clip_k % DL_NSOUND]));
            list_add(TXT(ACTION_NAME_OFF[A_PASTE_SOUND]), t, LK_ACTION, A_PASTE_KEY);
        } else {
            list_add(TXT(ACTION_NAME_OFF[A_PASTE_SOUND]), key_clip ? S_COPIED_FROM_HERE : S_NOTHING_COPIED, LK_ACTION, A_PASTE_KEY);
            list_off();
        }
        list_head(T(kit));
        if (!kaud.on && !kaud.soon)                  /* (a visit's start: on the stored kit the track has, or custom) */
            ui.pick_kit = kit_stored(trk);
        if (ui.pick_kit >= NKITS)
            s_cat(t, S_CUSTOM);
        else
            kit_label(ui.pick_kit, t);
        list_named(A_KIT, t, LK_PICK);
        list_named(A_ENGINE, nm_at(EG_NAME, ui.pick_engine % NENGINE), LK_PICK);
        kit_label(NFKITS + ui.pick_kslot % NUSER_KITS, t);
        list_named(A_SAVE_KIT, t, LK_PICK);
        list_add(S_RANDOMIZE_KIT, 0, LK_ACTION, A_SCRAMBLE);
        list_add(TXT(ACTION_NAME_OFF[A_COPY_KEY]), 0, LK_ACTION, A_COPY_SOUND);   /* (A_COPY_KEY's name is COPY KIT: a
                                                    * kit's COPY SOUND, all eleven; the drum's own is COPY SOUND) */
        list_paste_sound(paste, sc, ACTION_NAME_OFF[A_PASTE_KEY]);   /* (PASTE KIT) */
        list_midi_out(trk);
        {                                            /* FIRST NOTE: its sounds' MIDI notes from there up (#81): "C2 (36)",
                                                      * the number too (Yamaha's names are an octave off LOOM-8's) */
            const int n0 = kit_note0(proj.trk[trk].par);
            s_cat(num_s((uint32_t)n0, s_cat(note_name(n0, t), S_LIT_23)), S_LIT_17);
            list_named(A_KNOTE, t, LK_PICK);
        }
    } else if (!is_aux(trk)) {
        static const uint8_t EA[] = {A_INIT, A_SCRAMBLE, A_COPY_SOUND, UINT8_MAX};
        list_head(T(sound));                          /* (the engine first: it decides the presets; LOOM 2456c372) */
        list_named(A_ENGINE, nm_at(EG_NAME, ui.pick_engine % NENGINE), LK_PICK);
        if (preset_eg(ui.pick_preset % NPRESETS) >= 0) {
            char nm[PRESET_NAME];
            list_named(A_PRESET, preset_text(ui.pick_preset % NPRESETS, nm), LK_PICK);
        }
        list_head(T(edit));                           /* (what is done to the sound, apart from what it is; LOOM e62a379a) */
        {                                            /* "U3 BASS 2", "U4 (empty)": as the kits' (upstream e6d6a8a) */
            int u = ui.pick_slot % NUSER_PRESETS, i = 0;
            char *e = num_s((uint32_t)u + 1u, s_cat(t, S_U));
            e = s_cat(e, S_LIT);
            if (user_name[u][0])
                for (; i < NAME_LEN && user_name[u][i]; i++)
                    *e++ = user_name[u][i];
            else {
                static const char empty[] = "(empty)";
                for (; empty[i]; i++)
                    *e++ = empty[i];
            }
            *e = 0;
        }
        list_named(A_SAVE_PRESET, t, LK_PICK);
        list_actions(EA);
        list_paste_sound(paste, sc, ACTION_NAME_OFF[A_PASTE_SOUND]);
        list_named(A_FOLLOW, nm_at(FOLLOW_NAME, proj.trk[trk].par[TP_BRAIN] % NBM), LK_PICK);
        if (is_midi(trk)) {                          /* its knobs' CCs (its notes always go out: no MIDI OUT) */
            list_head(T(MIDI));
            list_midi_ch(trk);
            for (int k = 0; k < 8; k++) {
                num_s(proj.trk[trk].par[midi_cc_par(k)] % NMIDI_CC, t);
                list_add(TXT(MIDI_CC_ROW[k]), t, LK_PICK, A_MIDI_CC);
            }
        } else
            list_midi_out(trk);
    }
}
/* a GLO page's own rows under PROJECTS and SETTINGS: its knobs (Master Out: the pump and the level too; Debug: none
 * here, its knobs under ADVANCED) (LOOM 8965f3a1) */
static void list_glo_page(int p)
{
    char by[8], rel[12], lev[8];                     /* (list_add copies a value) */
    if (p == P_STATUS)
        return;
    list_page_section(p);
    if (p == P_MASTER3) {
        char *e = num_i((int32_t)(master_pump_ms(proj.master[MS_PUMP_REL]) + 0.5f), rel);
        s_cat(e, S_MS);
        num_i(proj.master[MS_LEVEL], lev);
        list_named(A_PUMP_BY, pump_by_text(proj.master[MS_PUMP_BY], by), LK_PICK);
        list_named(A_PUMP_REL, rel, LK_PICK);
        list_onoff(A_PUMP_ACC, proj.master[MS_PUMP_ACC]);
        list_named(A_LEVEL, lev, LK_PICK);
    }
}
/* SETTINGS and its submenus: the FM-1's own settings (project.c DEV_BITS: kept across projects). Ours: AUDIO TO
 * (Setup's fourth knob) at the top level beside the level row of the destination it shows (USB AUDIO or BT AUDIO; none
 * on FM-1), the audio device in BLUETOOTH, no CPU, no LARGE TYPE */
static void list_settings(int sm)
{
    char t[24];                                      /* (list_add copies a value) */
    switch (sm) {
    case SM_SETTINGS: {
        static const uint8_t SMS[4] = {SM_MIDI, SM_SCREEN, SM_PLAYING, SM_ADVANCED};
#if FM1B_USB_HOST
        list_named(A_USB_HOST, proj.rsv[9] & USB_HOST_ON ? S_HOST : S_STANDARD, LK_PICK);
#endif
        list_page_knobs(P_SETUP, 8u);                /* AUDIO TO: the knob's row, its words FM-1, BT, USB */
        {   /* the level row of the destination AUDIO TO shows (none on FM-1: it has no other output) */
            const int to = audio_to_shown();
            if (to == AT_USB)
                list_add(S_USB_AUDIO, TXT(USBA_NAME[USBA_AT(proj.usb_full)]), LK_PICK, A_USB_AUDIO);
            else if (to == AT_BT)
                list_add(S_BT_AUDIO, TXT(USBA_NAME[audio_bt_full()]), LK_PICK, A_USB_AUDIO);
        }
        t[0] = 0;
        s_cat(s_cat(s_cat(t, "MIDI "), bt.midi ? S_ON : S_OFF), audio_to() == AT_BT ? S_AUDIO_ON : S_AUDIO_OFF);
        list_menu(nm_at(SM_NAME, SM_BT), t, SM_BT);         /* (a row's name is drawn in capitals) */
        for (int i = 0; i < (DEBUG_BUILD ? 4 : 3); i++)
            list_menu(nm_at(SM_NAME, SMS[i]), 0, SMS[i]);
        list_add("VERSION " APP_VERSION, 0, LK_NOTE, 0);
        break;
    }
    case SM_BT:                                      /* (MIDI on / off and where its device is chosen, then audio's) */
        list_onoff(A_BT_MIDI, bt.midi);
        bt_dev_text(t, T(choose), T(BT_MIDI_off));
        list_named(A_BT_DEVICE, t, LK_ACTION);
        bt_adev_text(t);
        list_named(A_BT_ADEV, t, LK_ACTION);
        break;
    case SM_MIDI:
        list_page_knobs(P_SETUP, 6u);                /* CLOCK, NOTES OUT */
        {   /* SYNC: the steps before (+) or after a clock followed, ms (auto: 75 before a Bluetooth clock; LOOM 624c6806) */
            static char sy[8];
            const int i = proj.rsv[9] / SYNC_AT, ms = SYNC_MS[i];
            if (!i)
                s_cat(sy, "auto");
            else
                s_cat(num_i(ms, ms > 0 ? s_cat(sy, "+") : sy), " ms");
            list_named(A_SYNC, sy, LK_PICK);
        }
        list_bit_sets(0, 4);
        break;
    case SM_SCREEN:
        list_page_knobs(P_SETUP, 1u);                /* LIGHTS */
        list_named(A_CONTENT_LED, nm_at(CONTENT_LED_NAME, content_led()), LK_PICK);
        list_two(content_led());
        list_named(A_THEME, TXT(THEME_OF_PROJ()->name), LK_PICK);
        list_bit_sets(4, 1);
        break;
    case SM_PLAYING:
        list_bit_sets(5, 2);
        list_named(A_AUDITION, TXT(AUDITION_TEXT[audition()]), LK_PICK);   /* (the kit's: KIT's row loads as the knob rests) */
        break;
    case SM_ADVANCED:                                /* (a debug build's: Debug's knobs) */
        if (DEBUG_BUILD)
            list_page_knobs(P_STATUS, 15u);
        break;
    }
}
static int page_has_knobs(int p)                  /* page P shows a knob */
{
    knob_t k[4];
    uint8_t keep = ui.page;
    int n = 0;
    ui.page = (uint8_t)p;
    page_knobs(k);
    ui.page = keep;
    for (int i = 0; i < 4; i++)
        n += k[i].name != 0;
    return n;
}
static void list_tidy(void);
/* a slot page's list: the catalog in its groups (the one in use marked; "no memory" beside what would find none where
 * the slot is, and refused when picked: engine.h eng_slot_fits), the effect's extras under "more knobs", and a send's
 * filter with FX 1's feed into FX 2. A row is a value to turn by ALGORITHM (a pick) and SEL applies it */
static void list_slot(int pg)
{
    static char nm[4][10];                        /* (its extras' words in capitals: the rows keep the names they were
                                                   * added by, and list_add copies the values) */
    char num[16];
    const int ef = slot_ef(pg), mode = slot_mode(pg), trk = slot_trk(pg);
    int g = EFG_NONE, x, n = 0;                   /* (off is no group: no bare rule above it, as upstream's list) */
    for (int o = 0; o < NEF; o++) {                /* (upstream's order, under its groups: efx.h EF_ORDER) */
        const int e = EF_ORDER[o], em = e == EF_REVERB ? EFX[EF_REVERB].xdef[0] : 0;
        if (!slot_offers(pg, e))
            continue;
        if (EFX[e].group != g)
            list_head(nm_at(EFG_NAME, g = EFX[e].group));
        list_add(TXT(EFX[e].name), e == ef ? T(in_use) : slot_fits(pg, e, em) ? 0 : T(no_memory), LK_ACTION, A_EFFECT);
    }
    if (efx_knob_word(ef, mode, 3))
        list_head(T(more_knobs));
    for (x = 0; x < 4; x++) {
        const text_t w = efx_knob_word(ef, mode, 3 + x);
        int j = SL_X1 + x, v;
        if (!w)
            continue;
        if (j == SL_X1 && ef == EF_REVERB)        /* (the type: the slot's mode, which the place keeps apart) */
            v = slot_get(pg, SL_MODE);
        else
            v = slot_get(pg, j);
        s_cat_n(nm[n], w, sizeof nm[0]);             /* (its word in capitals, as a row's) */
        upcase(nm[n]);
        if (j == SL_X1 && ef == EF_REVERB)         /* (the type: its name; a named extra -- the phaser's STYLE and SYNC,
                                                    * efx_extra_name -- its; every other extra, its share) */
            s_cat(num, nm_at(RV_NAME, efx_mode_run(v)));
        else if (efx_extra_named(ef, x))
            s_cat(num, efx_extra_name(ef, x, v));
        else
            s_cat(num_i((v * 100 + 63) / 127, num), S_LIT_12);
        list_add(nm[n], num, LK_PICK, A_SLOT_X1 + x);
        n++;
    }
    if (pg == P_FX1 || pg == P_FX2) {             /* (a send's own: its filter, and FX 1's feed into FX 2) */
        static const uint8_t FP[3] = {TP_FENV, TP_CUT, TP_SEND2};
        const uint8_t *par = proj.trk[trk].par;
        char v[8];
        list_head(T(send));
        for (int i = 0; i < (trk == AUX_FX1 ? 3 : 2); i++) {
            num_s(par[FP[i]], v);
            list_named(A_FX_HP + i, v, LK_PICK);
        }
    }
}
/* A held step's own list: its rows are the step's notes and actions, and only SEL on a step hold or on a step editor's
 * selection opens one - not a kit page's button held (the keys play the kit then), not once a take owns the keys.
 * list_build takes this branch and list_open records it on lst.step, so what the list is stays what it was when it
 * opened */
static int step_list_now(void)
{
    return (steps_page(ui.page) || kit_step_keys()) && (ui.in.sel || ui.in.held) && is_seqt(sel_trk());
}
/* The rows are a step's: the recorded ownership while a list is open (a page button held or REC does not turn the rows
 * a page's), and, for the host's listdump, what would open now */
static int step_list_rows(void) { return lst.open ? lst.step : step_list_now(); }
/* A step's REMOVE row: the note or sound it takes off the step, kept by number because the display may repeat (every
 * random-player row says "slot") */
static void list_remove_row(const char *name, int note)
{
    const uint8_t n = lst.n;
    list_add(name, 0, LK_ACTION, A_REMOVE_NOTE);
    if (lst.n != n)
        lst.row[n].note = (uint8_t)note;
}
/* A step's list rebuilt: the row it had picked is the one it names (an action by kind and ID, a REMOVE row by the note or
 * sound), else the first action, CLEAR STEP; picking another never runs anything */
static void step_list_pick(uint8_t kind, uint8_t id, uint8_t note)
{
    int f = -1;
    for (int r = 0; r < lst.n && f < 0; r++)
        if (lst.row[r].kind == kind && lst.row[r].id == id && (id != A_REMOVE_NOTE || lst.row[r].note == note))
            f = r;
    for (int r = 0; r < lst.n && f < 0; r++)
        if (lst.row[r].kind == LK_ACTION && lst.row[r].id == A_CLEAR_STEP)
            f = r;
    if (f >= 0) {
        lst.sel = (uint8_t)f;
        list_scroll(0);
    }
}
static void list_build(void)
{
    int keep = ui.page, g = page_group(keep), trk = sel_trk(), b = PAGE_BTN[g].btn, knobs = 1;
    static char rm[NDRUM][16];
    /* A step's rows follow its selection, and SETTINGS can gain or lose a level row on an AUDIO TO SysEx.
     * Keep the pick by kind and ID (a step's REMOVE row by its note or sound). */
    const uint8_t old_n = lst.n;
    uint8_t pk = 0, pk_kind = 0, pk_id = 0, pk_note = 0;
    if (lst.open && (lst.step || lst.sub == SM_SETTINGS) && lst.sel < lst.n) {
        const int r = lst.sel;
        pk = (uint8_t)(lst.row[r].kind != LK_HEAD);
        pk_kind = lst.row[r].kind;
        pk_id = lst.row[r].id;
        pk_note = lst.row[r].note;
    }
    lst.n = 0;
    if (lst.bt) {
        if (lst.bt == 1)
            list_bt_audio();
        else
            list_bt_dev();
        if (lst.hold && !list_refind(LK_ACTION, A_BT_LOOK))   /* (LOOK AGAIN, activated: a scan's restart drops the
                                                  * found rows under it, and its place then names FORGET) */
            lst.hold = 0;
        if (lst.hold)
            return;
        if (lst.sel >= lst.n)
            lst.sel = (uint8_t)(lst.n ? lst.n - 1 : 0);
        if (lst.row[lst.sel].kind == LK_NOTE && lst.n > 1)
            lst.sel = 1;                             /* (the note is never picked) */
        return;
    }
    if (lst.sub) {                                   /* a page's knobs or a submenu of GLO's */
        if (lst.sub >= SM_PAGE) {
            const int p = lst.sub - SM_PAGE;
            list_page_knobs(p, 15u);
            if (b == B_ENV && (p == P_MENV1 || p == P_MENV2))   /* (its target, sustain, loop) */
                list_menv(p - P_MENV1);
        } else if (lst.sub == SM_LFOT)
            list_lfo_targets(trk);
        else if (lst.sub == SM_PROJECTS)
            list_projects();
        else
            list_settings(lst.sub);
        list_tidy();
        if (lst.sub == SM_SETTINGS && pk && lst.n != old_n && !list_refind(pk_kind, pk_id) &&
            pk_kind == LK_PICK && pk_id == A_USB_AUDIO)
            list_refind(LK_KNOB, P_SETUP << 2 | 3);   /* the level row itself went away: AUDIO TO */
        return;
    }
    if (step_list_rows()) {                        /* a step held or selected + SEL: its notes, to remove (a kit's sound
                                                      * pages too, as Steps: the knobs' pages are the lock editor's then,
                                                      * lock_knobs) */
        const step_t *st = pst(tpat(trk), step_shown(ed_first()));
        if (is_drum(trk)) {                           /* each sound on the step, by key */
            for (int i = 1, r = 0; i <= NDRUM; i++)
                if (kit_has(st, i)) {
                    s_cat(s_cat(rm[r], S_REMOVE), TXT(DL_SOUND_NAME[i - 1]));
                    list_remove_row(rm[r++], i);
                }
        } else {
            for (int i = 0; i < SN && st->note[i]; i++) {
                char *e = s_cat(rm[i], S_REMOVE);
                if (trk == AUX_PUNCH)
                    s_cat(e, PX_VALID(st->note[i] - 1) ? nm_at(PUNCH_NAME, (st->note[i] - 1) & 15) : T(fx));
                else if (pl_type(trk) == PL_RAND)
                    s_cat(e, S_SLOT);
                else
                    note_name(st->note[i], e);
                list_remove_row(rm[i], st->note[i]);
            }
        }
        list_clip_step();
        if (pk)                                      /* the row it named, else the first action (CLEAR STEP) */
            step_list_pick(pk_kind, pk_id, pk_note);
        return;
    }
    if (keep == P_MOD) {
        list_mod();
        knobs = 0;
    } else if (steps_page(keep) && trk == AUX_WEAVE) {     /* WEAVE: its pattern cleared */
        list_named(A_CLEAR_NOTES, 0, LK_ACTION);
    } else if (steps_page(keep)) {
        if (is_seqt(trk))
            list_steps(trk);
    } else if (keep == P_WEAVE) {
        char keep_t[12];
        if (wv_from(trk)) {
            int to = pat_first_empty(trk, weave_own_b(trk));
            if (to >= 0)
                num_s((uint32_t)to + 1u, s_cat(keep_t, S_P_2));
            else
                s_cat(keep_t, S_ALL_FULL);
            list_named(A_WEAVE, keep_t, LK_ACTION);
        } else {
            list_named(A_WEAVE, S_NO_WEAVE, LK_ACTION);
            list_off();
        }
    } else if (b == B_HOME) {
        list_home(keep);
    } else if (b == B_GLO) {                         /* PROJECTS and SETTINGS from every GLO page, then the page's own */
        char pj[24];                                 /* (list_add copies a value) */
        pj[0] = 0;
        if (proj_slot < NPROJ)
            s_cat(num_s((uint32_t)proj_slot + 1u, s_cat(pj, S_PROJECT_2)), S_OPEN_2);
        else
            s_cat(pj, S_NOT_SAVED_2);
        list_menu(nm_at(SM_NAME, SM_PROJECTS), pj, SM_PROJECTS);
        list_menu(nm_at(SM_NAME, SM_SETTINGS), 0, SM_SETTINGS);
        if (slot_page(keep)) {                       /* (FX 1, FX 2, Master FX: the catalog, then the page's knobs, as
                                                      * a slot page's list is here) */
            list_slot(keep);
            list_page_section(keep);
        } else
            list_glo_page(keep);
        knobs = 0;
    } else if (slot_page(keep)) {                   /* a slot: the catalog, the effect's extras, a send's filter */
        list_slot(keep);
    } else if (keep == P_SENDS) {                   /* the two effects the sends feed: their pages (GLO's), by name */
        list_named(A_GO_FX1, fx_label(AUX_FX1), LK_ACTION);
        list_named(A_GO_FX2, fx_label(AUX_FX2), LK_ACTION);
    } else if ((keep == P_ENV || keep == P_FILTER || keep == P_ENV2 || keep == P_KITF) && !is_aux(trk)) {
        int fq = ftype_param(trk, keep);
        const tp_info_t *fi = tp_info_par(fq, proj.trk[trk].par);
        if (is_drum(trk)) {                          /* the key's filter and the kit's bus (on: dynamic, or off), on
                                                      * all four pages */
            fq = TP_DRUM(ui.in.dsound % DL_NSOUND, DP_FTYPE);
            fi = tp_info_par(fq, proj.trk[trk].par);
            list_add(S_SOUND_FILTER, nm_at(fi->names, proj.trk[trk].par[fq] % (fi->hi + 1u)), LK_PICK, A_FTYPE);
            const int kf = proj.trk[trk].par[TP_FTYPE] == FT_DYNAMIC;
            list_onoff(A_KIT_FILTER, kf);
        } else
            list_named(A_FTYPE, nm_at(fi->names, proj.trk[trk].par[fq] % (fi->hi + 1u)), LK_PICK);
    } else if (b == B_EDIT) {
        list_sound(trk);
    }
    if (knobs) {                                     /* the button's knobs, page by page (FX, FX 1, FX 2, the master's
                                                      * colour -- a slot page's list is its own -- the page's own) */
        if (b == B_FX || fx_page(keep) || slot_page(keep))
            list_page_section(keep);
        else if (lst.n) {                            /* actions above: each page's knobs one level down */
            list_head(T(knobs));
            for (int gi = 0; gi < group_n(g); gi++) {
                const int pg = grp_page(g, gi);
                if (!page_has_knobs(pg))
                    continue;
                list_menu(page_name_of(pg, trk), 0, SM_PAGE + pg);
            }
        } else                                       /* knobs alone (LFO, ARP): page by page, as they are */
            for (int gi = 0; gi < group_n(g); gi++) {
                const int pg = grp_page(g, gi);
                list_page_section(pg);
                if (b == B_ENV && (pg == P_MENV1 || pg == P_MENV2))   /* (its target, sustain, loop) */
                    list_menv(pg - P_MENV1);
            }
    }
    list_tidy();
}
