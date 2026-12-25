/* SPDX-License-Identifier: MPL-2.0 */
/* The input's edits.c: the edits a list's row makes: clear, copy, paste, bars, scramble. A part of ui.c, which says the order. */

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
