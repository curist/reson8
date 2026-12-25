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
