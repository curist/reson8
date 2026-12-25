/* SPDX-License-Identifier: MPL-2.0 */
/* The input's mod.c: the MOD track's editors. A part of ui.c, which says the order. */

/* ---------------------------------------------------------- the MOD track --- */
static void mod_edited(void)                     /* a lane's values or kind, the pattern's length or scale changed */
{
    seq.mod_edit = 1;                            /* (the engine plans the lanes again from where they are) */
    mark_dirty();
}
static void mod_set_shape(int l, int sh)         /* lane l (a pool index): its shape (LS_*) */
{
    static const char *const SAY[NLS] = {"STEP", "RAMP", "SLOW START", "SLOW END", "SMOOTH"};   /* (pages/mod_lanes.c LANE_SHAPE_NAME) */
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
