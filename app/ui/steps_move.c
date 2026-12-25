/* SPDX-License-Identifier: MPL-2.0 */
/* The input's steps_move.c: steps moved and rotated, previewed from the open stage. A part of ui.c, which says the order. */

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
    const uint8_t *body;
    step_t z = STEP_NONE;
    if (s < 0 || s >= NSTEP || !(body = pat_stage(trk, pt)))
        return z;
    memcpy(&z, body + TPAT_SET + (unsigned)s * sizeof(step_t), sizeof z);
    return z;
}
static void step_back(int trk, int pt, int s)        /* step s as it was before the move; its locks are mv_restore_lanes',
                                                      * which leaves each lane in its place of the pool: the stages below
                                                      * know a lane by it, and a move back at its offset zero leaves none */
{
    const step_t was = snap_step(s);
    if (pat_has(&pats.pat[trk][pt], s) || !step_empty(&was))
        *pstw(&pats.pat[trk][pt], s) = was;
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
    lane_t l;
    int q;
    if (!pat_stage(trk, pt))
        return 0;
    for (int k = 0; k < NLANE; k++)                  /* a lane where the pattern had none goes */
        if (pats.lane[k].used && pats.lane[k].trk == trk && pats.lane[k].pat == pt && !lane_noted(uh_next(), k))
            lclear(k);
    for (uint32_t o = 0; lane_rec(uh_next(), &o, &l);)   /* (nothing here moves the stage) */
        if ((q = lane_place(uh_next(), &l)) >= 0)
            lane_put(pats.lane, q, &l);
    return 1;
}
/* the target pattern back as the open stage has it, from the previous preview's two places (origins and old dests) */
static int mv_restore(int trk, int pt)
{
    tpat_t *tp = &pats.pat[trk][pt];
    pages_go(tp, ~(uint32_t)smv.pg);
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
    pages_go(tp, ~(uint32_t)smv.pg);
    if (!mv_restore_lanes(trk, pt))
        return 0;
    for (int q = 0; q < NQUART; q++)
        if (smv.pg >> q & 1u) {
            step_t *d = pstw(tp, q * PAGE_STEPS);
            if (!pat_has(tp, q * PAGE_STEPS) || !(body = pat_stage(trk, pt)))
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
                        say_no_bb(S_CAN_T_MOVE, S_NO_ROOM);
                    return -1;
                }
                for (q = 0; q < NQUART; q++)         /* reserve the target quarters' pages before the write */
                    if ((plan.qmask >> q & 1u) && !pat_has(tp, q * PAGE_STEPS)) {
                        pstw(tp, q * PAGE_STEPS);
                        if (pat_has(tp, q * PAGE_STEPS))
                            reserved |= 1u << q;
                        else {
                            pages_go(tp, reserved);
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
        } else if (smv.rot && oldd)                  /* (the last valid preview's offset too) */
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
static int mv_begin(int snd)                         /* a fresh U_PAT stage holds the pattern before the move, and the
                                                      * preview's fields are set; 0: "-" (pat_edit's refusal). The first
                                                      * mv_put of it is a try (mv_tried): what was undone can be redone
                                                      * until then */
{
    const int trk = sel_trk();
    const __typeof__(smv) old = smv;
    const int cont = old.keys && old.set;            /* (an edit ended the preview, their keys are still down: the
                                                      * same steps, from where they are, the keys kept) */
    int pt;
    smv.on = 0;
    uh_try = 1;
    pt = pat_edit(trk, 0);
    uh_try = 0;
    if (pt < 0)
        return 0;                                    /* ("-": NO PATTERN said, no stage) */
    memset(&smv, 0, sizeof smv);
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
        smv.d0 = (int16_t)(old.d0 + old.d);
    }
    for (int q = 0; q < NQUART; q++)
        if (pat_has(&pats.pat[trk][pt], q * PAGE_STEPS))
            smv.pg |= (uint8_t)(1u << q);
    smv.on = 1;
    return 1;
}
static void mv_tried(int r, const __typeof__(smv) *old)   /* the first mv_put of a stage said r: refused (-1, the
                                                      * pattern as it was), the stage goes, the history and the gesture
                                                      * as they were; else it stays, and what was undone goes */
{
    if (r < 0) {
        (void)uh_abort();
        smv = *old;
    } else
        uh_settle();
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
    int r, first;
    ui.in.held_used = 1;
    if (pat_none(trk)) {                         /* (ours) "-": refused before the steps are looked at (pat_edit, in
                                                  * mv_begin, comes after) */
        say_nopat();
        return;
    }
    mv_written();
    if (smv.on && smv.rot)
        mv_end();                                /* (a move is an edit: ROTATE's turn is over) */
    const __typeof__(smv) old = smv;
    first = !smv.on;
    if (first) {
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
        if (!mv_begin(snd))
            return;                                  /* ("-", said) */
    }
    if (!smv.keys)
        smv.keys = ui.in.held;
    r = mv_put(smv.d + d);
    if (first)
        mv_tried(r, &old);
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
    int r, first;
    if (pat_none(sel_trk())) {                   /* (ours) "-": refused before pattern 1 is looked at (pat_edit, in
                                                  * mv_begin, comes after); the turn's count untouched */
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
    first = !rot_now();
    if (first)                                       /* (a stage of its own: this click, or the first of a turn) */
        mv_end();
    const __typeof__(smv) old = smv;
    if (first) {
        if (!mv_begin(snd))
            return 0;                                /* ("-", said) */
        smv.rot = 1;
        smv.rk = rot_key();
        smv.base = 0;
    }
    r = mv_put((smv.d + d) % mv_len());
    if (first)
        mv_tried(r, &old);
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
