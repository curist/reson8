/* SPDX-License-Identifier: MPL-2.0 */
/* The input's lists.c: the SEL lists: questions, a list opened, moved and closed, a row's value changed. A part of ui.c, which says the order. */

/* ------------------------------------------------------------- lists --- */
static void ask(text_in q, void (*yes)(void))
{
    s_cat_n(ui.ask_q, q, sizeof ui.ask_q);
    ui.ask = 1;
    ui.ask_yes = yes;
    ui.ask_no = 0;
    ui.msg_until = 0;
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
static void ask_num(text_t pre, int n, void (*yes)(void))
{
    char q[32];
    num_s((uint32_t)n, s_cat(q, pre));
    s_cat(q + s_len(q), S_LIT_8);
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
static struct { text_t name; uint8_t kind, id, ok; } lst_mem[NLIST_MEM];
static char bt_mem_nm[2][sizeof bt_nm[0]];       /* the Bluetooth lists' remembered device rows (bt_nm is rebuilt) */
static uint8_t held_act;                          /* a held step's list: the action run last (not a REMOVE row: those
                                                   * name the step's own notes); 0: none yet */
static text_t list_sec;                         /* the reader: the section it named last (said again on entering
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
 * pick) - an action whose label changes with its state instead goes by kind and id (CLEAR <sound>) */
static int list_mem_same(int r, int k)
{
    if (lst.row[r].kind != lst_mem[k].kind || lst.row[r].id != lst_mem[k].id)
        return 0;
    if (lst.row[r].kind == LK_ACTION && lst_mem[k].id == A_CLEAR_SOUND)
        return 1;
    return lst.row[r].name == lst_mem[k].name || s_eq(lst.row[r].name, lst_mem[k].name);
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
            s_cat_n(bt_mem_nm[lst.bt - 1], lst.row[r].name, sizeof bt_mem_nm[0]);
            lst_mem[k].name = PLAIN(bt_mem_nm[lst.bt - 1]);
        } else
            lst_mem[k].name = lst.row[r].name;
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
 * operation ran is left alone: the page it was on is already the one to stay. A device forgotten keeps its list, to
 * choose another, and looks for devices afresh (LOOM 02289fb3) */
static void bt_list(int which);                      /* (ui/bluetooth.c) */
static void list_done(int a)
{
    if (!lst.open)
        return;
    if (a == A_BT_FORGET) {
        bt.looked = 0;
        bt_list(1);
        return;
    }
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
        say_no(S_LIST, S_NOTHING_HERE);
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
    char u[TXT_MAX];
    const char *nm = txt(lst.row[lst.sel].name, u);
    if (nm[0] == 'T' && nm[1] >= '1' && nm[1] <= '8' && nm[2] == ' ')
        return nm[1] - '1';
    return sel_trk();
}
/* the parameter a SEL list row edits, and its track; -1: not such a row. One place for the row's turn and its default */
static int list_row_par(int id, int *trk)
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
        char u[TXT_MAX];
        q = midi_cc_par((txt(lst.row[lst.sel].name, u)[5] - '1') & 7);
        break;
    }
    case A_FOLLOW: t = list_follow_trk(); q = TP_BRAIN; break;
    default: return -1;
    }
    *trk = t;
    return q;
}
static int list_row_master(int id)               /* ... the master value it edits; -1: not such a row */
{
    static const uint8_t MID[4] = {MS_PUMP_BY, MS_PUMP_REL, MS_PUMP_ACC, MS_LEVEL};
    return id == A_PUMP_BY || id == A_PUMP_REL || id == A_PUMP_ACC || id == A_LEVEL ? MID[id - A_PUMP_BY] : -1;
}
/* HOME + ALGORITHM on a SEL list row that holds a sound's or the master's value: its default, as a knob's (#99).
 * 0: not such a row (a choice, a setting: it turns as without HOME) */
static int list_reset(int id)
{
    int t, q = list_row_par(id, &t), m = list_row_master(id);
    if (m >= 0)
        master_to(m, project_master_def(m));
    else if (q >= 0)
        set_tp(t, q, tp_info_par(q, proj.trk[t].par)->def);
    return m >= 0 || q >= 0;
}
static void list_change_do(int32_t e)
{
    int d = e > 0 ? 1 : -1, id, t = 0, q;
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
    q = list_row_par(id, &t);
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
        const int mi = id - A_ME_TGT1;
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
        if (to == AT_USB) {                      /* (follows volume, full level, stereo: it stops at each end) */
            static const uint8_t AT[3] = {USBA_FOLLOW, USBA_FULL, USBA_STEREO};
            const int v = (int)USBA_AT(proj.usb_full) + d;
            const uint8_t u = AT[v < 0 ? 0 : v > 2 ? 2 : v];
            if (proj.usb_full != u) {
                proj.usb_full = u;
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
    case A_RISE: case A_TAIL: case A_CUT:        /* how the slot picked ends: ENDING, RISER TAIL, LENGTH */
        if (ui.name_slot < pats.song.len) {
            song_slot_t *sl = &pats.song.slot[ui.name_slot];
            undo_arr();
            if (id == A_RISE) {                  /* ENDING: a riser or a cut starts at its shortest */
                const int was = slot_ending(sl), e = clampi(was + d, 0, NENDING - 1);
                if (e != was) {
                    sl->rise = e == END_RISER;
                    slot_tail_set(sl, e == END_CUT);
                }
            } else if (id == A_CUT) {            /* LENGTH: the riser's or the cut's */
                if (sl->rise)
                    sl->rise = (uint8_t)clampi(sl->rise + d, 1, NRISE - 1);
                else if (slot_tail(sl))
                    slot_tail_set(sl, clampi(slot_tail(sl) + d, 1, NCUT - 1));
            } else if (sl->rise)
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
    case A_PLAYMODE: case A_FTYPE:               /* (a kit: the key's own, KEY FILTER; the ends are set_tp's) */
        set_tp(t, q, proj.trk[t].par[q] + d);
        break;
    case A_FX_HP: case A_FX_LP: case A_FX_SEND:  /* (a send's filter, and FX 1's feed into FX 2) */
    case A_MIDI_CC:                              /* a MIDI track's knob's CC, 0..119 ("KNOB 3 CC") */
        set_tp(t, q, proj.trk[t].par[q] + (int)accel(EN_ALGO, e));
        break;
    case A_KIT_FILTER:                           /* the kit's bus: on (dynamic) / off */
        set_tp(sel_trk(), TP_FTYPE, d > 0 ? FT_DYNAMIC : FT_LP24);
        break;
    case A_MIDI_OUT:
        set_tp(sel_trk(), TP_CHAN, (proj.trk[sel_trk()].par[TP_CHAN] & ~1) | (d > 0));
        break;
    case A_KNOTE: {                              /* a kit's first MIDI note (synth.h TP_KNOTE): C1 = 0 stored */
        int o = clampi((int8_t)proj.trk[t].par[q] + (int)accel(EN_ALGO, e), KNOTE_LO, KNOTE_HI);
        set_tp(t, q, (uint8_t)(int8_t)o);
        break;
    }
    case A_MIDI_CH: {                            /* the track's channel, 1..16 (its own: stored as 0) */
        int t = sel_trk(), v = proj.trk[t].par[TP_CHAN], c = clampi(tp_midi_ch(proj.trk[t].par, t) + d, 0, 15);
        set_tp(t, TP_CHAN, (v & 1) | (c == t ? 0 : (c + 1) << 1));
        break;
    }
    case A_FOLLOW:
        set_tp(t, q, (proj.trk[t].par[q] % NBM + d + NBM) % NBM);
        break;
    case A_PUMP_BY: case A_PUMP_REL: case A_PUMP_ACC: case A_LEVEL: {   /* the master out page's list */
        int m = list_row_master(id);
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
