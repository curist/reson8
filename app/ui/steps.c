/* SPDX-License-Identifier: MPL-2.0 */
/* The input's steps.c: a step's own values: its length, chance, trick, pitch and velocity. A part of ui.c, which says the order. */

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
                used |= tcond_step(&pats.page[p].st[s]);
        for (uint8_t r = seq.tk_r; r != seq.tk_w; r++)   /* (after the steps: what a take
                                                  * wrote since is here) */
            if (seq.tk[r % TK_RING].what == TK_STEP)
                used |= tcond_step((const step_t *)seq.tk[r % TK_RING].was);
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
