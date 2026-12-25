/* SPDX-License-Identifier: MPL-2.0 */
/* The input's steps_rec.c: a held step's locks, and step record. A part of ui.c, which says the order. */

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
