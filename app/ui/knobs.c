/* SPDX-License-Identifier: MPL-2.0 */
/* The input's knobs.c: KNOB 1-4 on each page, and their defaults. A part of ui.c, which says the order. */

/* -------------------------------------------------------------- knobs --- */
static int cued_pat(int trk);
static void pattern_pick(int trk, int p);
static void pattern_step(int trk, int d);
static void arrange_knobs(knob_t *k)
{
    int trk = sel_trk();
    char t[16];
    tempo_text(t);
    kv(&k[0], T(TEMPO), t, (int)proj.tempo_x10 / 10 - 40, 180);
    kname(&k[1], T(GROOVE), GR_NAME, proj.groove, NGROOVE);
    k[0].glb = k[1].glb = 1;
    if (mod_sel()) {                             /* the MOD track: its pattern in this scene ("-" none) */
        static char mpn[6];
        const int m = pats.scene_mod[cur_scene()];
        mpn[0] = 0;
        num_s((uint32_t)m, s_cat(mpn, S_P_2));
        kv(&k[3], T(MOD_PAT), m ? mpn : "-", m, NPATT);
        k[3].lst = 1;
    } else if (is_seqt(trk)) {
        static char pn[12];                      /* the track's pattern in this scene ("T2 PAT"; cued: "1>2"; a
                                                  * name of four or more characters is too wide for a knob with
                                                  * " PAT" after it: "PATTERN", as THROW's was) */
        kn(&k[2], T(AMOUNT), tpat(trk)->groove, 198);
        k[2].num = tpat(trk)->groove + 99;
        k[2].ctr = 1;
        pn[0] = 0;
        if (s_len(TRACK_NAME[trk]) >= 4)
            s_cat(pn, S_PATTERN);
        else
            s_cat(s_cat(pn, TRACK_NAME[trk]), S_PAT);
        k_pat(&k[3], trk, pn, pn);
    }
}
static void arrange_knob(int k, int32_t e)
{
    int trk = sel_trk();
    if (mod_sel() && k >= 2) {                   /* the MOD track: KNOB 4 its pattern in this scene (none: "-") */
        int m = clampi(pats.scene_mod[cur_scene()] + (e > 0 ? 1 : -1), 0, NPATT);
        if (k == 3 && m != pats.scene_mod[cur_scene()]) {
            undo_mod(mod_pat_now(), 0, UNDO_RUN_MS);
            pats.scene_mod[cur_scene()] = (uint8_t)m;
            if (m)
                ui.mod_pat = (uint8_t)(m - 1);
            mark_dirty();
        }
        return;
    }
    if (k == 0) {
        if (seq.ext) {                           /* (a MIDI clock in leads: the tempo knob sets nothing, as Tempo's did) */
            say_no(S_MIDI_CLOCK_IN, S_IT_SETS_THE_TEMPO);
            return;
        }
        set_tempo_x10((int)proj.tempo_x10 + (home_held() ? (int)e : (int)e * 10));
    }
    else if (k == 1)
        set_groove_type(proj.groove + (int)e);
    else if (k == 2) {
        const int pt = pat_edit(trk, UNDO_RUN_MS);
        if (pt < 0)
            return;
        pats.pat[trk][pt].groove = (int8_t)clampi(pats.pat[trk][pt].groove + e, -99, 99);
        mark_dirty();
    } else if (is_seqt(trk))                     /* the selected track's pattern in this scene (ALGORITHM picks the track) */
        pattern_step(trk, e > 0 ? 1 : -1);
}
static void band_knobs(knob_t *k)
{
    const int trk = band_trk();
    text_t role = TXT(NM_NONE), eng = role;
    uint32_t rn = 0, en = 0;
    if (!is_drum(trk) && !is_midi(trk)) {
        role = ui.band_role ? nm_at(RL_NAME, ui.band_role - 1) : T(all), rn = ui.band_role | (uint32_t)NRL << 16;
        eng = band_eng_word(ui.band_eng), en = ui.band_eng | (uint32_t)(NBAND_EG - 1) << 16;
    }
    kv_bar(&k[0], T(ROLE), role, rn);
    kv_bar(&k[1], T(ENGINE), eng, en);
    k[0].lst = k[1].lst = 1;
}
/* ROLE and ENGINE narrow the list: all, then each with a preset beside the other knob's, those without stepped over. ENGINE
 * goes back to all only when nothing is left of it (the presets there are, changed since). A list turned to that lacks the
 * track's sound loads its first, a turn of the browse as PRESETS'; both at all, every sound is in it, one no preset is
 * named as too, and none loads */
static void band_preset(int d);
static void band_knob(int k, int32_t e)
{
    const int trk = band_trk(), d = e > 0 ? 1 : -1, top = k ? NBAND_EG - 1 : NRL;
    uint8_t *at = k ? &ui.band_eng : &ui.band_role;
    int moved = 0, n;
    if (k > 1 || is_drum(trk) || is_midi(trk))
        return;
    for (; e; e -= d) {
        int v = *at + d;
        while (v > 0 && v <= top && !band_any(k ? ui.band_role - 1 : v - 1, k ? v : ui.band_eng))
            v += d;
        if (v < 0 || v > top)
            break;
        *at = (uint8_t)v;
        moved = 1;
    }
    if (ui.band_eng && !band_any(ui.band_role - 1, ui.band_eng))
        ui.band_eng = 0;
    if (moved) {
        band_list[trk].role = (uint8_t)(ui.band_role + 1);
        band_list[trk].eng = ui.band_eng;
        if ((ui.band_role || ui.band_eng) && band_at(&n) < 0)
            band_preset(1);
    }
}
static void song_knobs(knob_t *k)
{
    const song_t *sg = &pats.song;
    int cur = ui.name_slot < sg->len ? ui.name_slot : sg->len;
    kn(&k[0], T(SLOT), cur + 1, NSONG);
    k[0].lst = 1;
    if (cur < sg->len) {
        kn(&k[1], T(SCENE), sg->slot[cur].scene + 1, NSCENE);
        k[1].lst = 1;
        kn(&k[2], T(BARS), sg->slot[cur].rep, SONG_BARS);
    } else {
        kv0(&k[1], T(SCENE), "-");
        kv0(&k[2], T(BARS), "-");
    }
    kv(&k[3], T(AT_END), sg->loop ? T(loop) : T(stop), sg->loop != 0, 1);
    k[3].lst = 1;
}
static void song_knob(int k, int32_t e)
{
    song_t *sg = &pats.song;
    int cur = ui.name_slot <= sg->len ? ui.name_slot : sg->len;
    if (k == 0) {
        ui.name_slot = (uint8_t)clampi(cur + e, 0, sg->len);
        return;
    }
    if (k == 3) {
        undo_arr();
        sg->loop = (uint8_t)(e > 0);
        mark_dirty();
        return;
    }
    if (cur >= sg->len)
        return;
    undo_arr();
    if (k == 1)
        sg->slot[cur].scene = (uint8_t)clampi(sg->slot[cur].scene + e, 0, NSCENE - 1);
    else
        sg->slot[cur].rep = (uint8_t)clampi(sg->slot[cur].rep + e, 1, SONG_BARS);
    mark_dirty();
}
static int cued_pat(int trk)                     /* the pattern cued to come next, or the one playing */
{
    return playing() && seq.pcue[trk] < NPATT ? seq.pcue[trk] : cur_pat(trk);
}
/* the track's pattern in this scene d on (Arrange's KNOB 4, Steps' KNOB 1, PRESET on Steps out of "-"); below P1 on
 * tracks 1..8 "-": none, the track stopped from the next bar, and out of it that pattern from step 1. Adapted: a pick
 * is performance here, so "-" too takes no stage (undo_aside for upstream's undo_arr) */
static __attribute__((noinline)) void pattern_step(int trk, int d)
{
    uint8_t *sp = &pats.scene[cur_scene()].pat[trk];
    const int now = pat_none(trk) ? -1 : cued_pat(trk), to = clampi(now + d, trk < NTRK ? -1 : 0, NPATT - 1);
    if (to == now)
        return;
    if (to >= 0 && now >= 0) {
        pattern_pick(trk, to);
        return;
    }
    undo_aside();
    *sp = (uint8_t)(to < 0 ? PAT_NONE : to);
    seq.pcue[trk] = 0xFF;
    if (to >= 0 && to != cur_pat(trk))
        seq_cue_pattern(&seq, trk, to);
    ui.in.bar = 0;
    {
        char pn[4] = {'P', (char)('1' + (to < 0 ? 0 : to)), 0, 0};
        say("PATTERN", to < 0 ? "none" : pn);
    }
    mark_dirty();
}
static void pattern_pick_do(int trk, int p)      /* (local fork) the pick, with no stage of its own: a caller whose
                                                  * edit it belongs to (COPY TO EMPTY) joins it to its own */
{
    pats.scene[cur_scene()].pat[trk] = (uint8_t)p;
    if (playing() && p == cur_pat(trk))
        seq.pcue[trk] = 0xFF;                    /* back to the one playing: nothing to cue */
    else
        seq_cue_pattern(&seq, trk, p);
    ui.in.bar = 0;
    mark_dirty();
}
static void pattern_pick(int trk, int p)
{
    p = clampi(p, 0, NPATT - 1);
    if (p == cued_pat(trk))
        return;
    undo_aside();
    pattern_pick_do(trk, p);
}
/* the pattern's notes N semitones up or down: a kit's (its sounds) and THROW's (effects) not, and nothing when a note
 * would leave MIDI's range. 1: moved. ms: the undo's run (0: a stage of its own) */
static int pattern_shift(int t, int n, uint32_t ms)
{
    int pt = cur_pat(t);
    tpat_t *tp;
    if (pat_none(t)) {                           /* (ours) "-" said first, before a kit's or the range's refusal */
        say_nopat();
        return 0;
    }
    if (!is_seqt(t) || is_drum(t) || t == AUX_PUNCH) {
        say_no(n % 12 ? S_NO_TRANSPOSE : S_NO_OCTAVES, is_drum(t) ? S_ON_A_KIT : S_ON_THIS_TRACK);
        return 0;
    }
    tp = &pats.pat[t][pt];
    for (int s = 0; s < NSTEP; s++)
        for (int k = 0; k < SN; k++)
            if (pst(tp, s)->note[k] && (pst(tp, s)->note[k] + n < 1 || pst(tp, s)->note[k] + n > 127)) {
                say_no(S_OUT_OF_RANGE, n > 0 ? S_A_NOTE_IS_TOO_HIGH : S_A_NOTE_IS_TOO_LOW);
                return 0;
            }
    if (pat_edit(t, ms) < 0)                     /* (pt: the pattern it returns, read before it for the range) */
        return 0;
    for (int s = 0; s < NSTEP; s++)
        for (int k = 0; k < SN; k++)
            if (pst(tp, s)->note[k])
                pstw(tp, s)->note[k] = (uint8_t)(pst(tp, s)->note[k] + n);
    mark_dirty();
    return 1;
}
/* the pattern's notes an octave up (d 1) or down (-1): one undo */
static void pattern_octave(int t, int d)
{
    char a[16];
    if (!pattern_shift(t, 12 * d, 0))
        return;
    trk_pat(a, t, cur_pat(t));
    say(d > 0 ? S_OCTAVE_UP : S_OCTAVE_DOWN, a);
}
static void steps_knobs(knob_t *k)
{
    int trk = sel_trk();
    const tpat_t *tp = tpat(trk);
    if (trk == AUX_WEAVE) {                      /* its pattern (the scene's) and length; a step held: the step's */
        const wvpat_t *wp = &pats.weave[pats.scene[cur_scene()].weave % NPATT];
        kn(&k[0], T(PATTERN), pats.scene[cur_scene()].weave % NPATT + 1, NPATT);
        k[0].lst = 1;
        if (ui.wv_step < WV_NSTEP)
            kn(&k[1], T(STEP_LEN), wp->st[ui.wv_step].len ? wp->st[ui.wv_step].len : 1, WV_NSTEP);
        else
            kn(&k[1], T(PAT_LEN), wp->len, WV_NSTEP);
        return;
    }
    if (!is_seqt(trk))
        return;
    k_pat(&k[0], trk, T(PATTERN), T(NEXT));
    kn(&k[1], T(PAT_LEN), tp_len(tp), NSTEP);
    if (drum_held())
        knob_drum_len(&k[1]);
    kname(&k[2], T(SCALE), TS_NAME, TP_SC(tp), NTS);
    kname(&k[3], T(DIRECTION), DIR_NAME, (int)TP_DIR(tp), NDIR);   /* (GROOVE: Feel's KNOB 1; LOOM 4acea1c1, cac0c5be) */
}
static int32_t knob_raw;                        /* the raw detents of the knob turn in progress (HOME's fine step) */
static void steps_knob(int k, int32_t e)
{
    int trk = sel_trk(), pt;
    tpat_t *tp;
    if (trk == AUX_WEAVE) {                      /* WEAVE: KNOB 1 the scene's pattern, KNOB 2 its length (held: the step's) */
        scene_t *sc = &pats.scene[cur_scene()];
        wvpat_t *wp = &pats.weave[sc->weave % NPATT];
        int d = e > 0 ? 1 : -1;
        undo_arr();
        if (k == 0) {
            sc->weave = (uint8_t)clampi(sc->weave % NPATT + d, 0, NPATT - 1);
            seq.wv_ppat = sc->weave;
        } else if (k == 1 && ui.wv_step < WV_NSTEP && wv_mask(&wp->st[ui.wv_step])) {
            wp->st[ui.wv_step].len = (uint8_t)clampi(wp->st[ui.wv_step].len + d, 1, wp->len);
            ui.in.held_used = 1;
        } else if (k == 1)
            wp->len = (uint8_t)clampi(wp->len + d * (int)seq_bar_six(&pats), (int)seq_bar_six(&pats),
                                      WV_NSTEP - WV_NSTEP % (int)seq_bar_six(&pats));
        mark_dirty();
        return;
    }
    if (!is_seqt(trk))
        return;
    if (k == 0) {
        if (pat_none(trk) || cued_pat(trk) + (int)e < 0)
            pattern_step(trk, e > 0 ? 1 : -1);   /* (into or out of "-") */
        else
            pattern_pick(trk, cued_pat(trk) + (int)e);
        return;
    }
    if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0)
        return;
    tp = &pats.pat[trk][pt];
    if (k == 1) {
        tp_len_set(tp, len_turn(tp_len(tp), e, knob_raw));
        if (ui.in.bar * 16 >= tp_len(tp))
            ui.in.bar = (uint8_t)((tp_len(tp) - 1) / 16);
    } else if (k == 2)
        tp->scale = (uint8_t)(clampi((int)TP_SC(tp) + e, 0, NTS - 1) | (int)TP_DIR(tp) << 4);
    else                                         /* the play direction (#76; GROOVE is Feel's KNOB 1) */
        tp->scale = (uint8_t)(TP_SC(tp) | (uint32_t)clampi((int)TP_DIR(tp) + (e > 0 ? 1 : -1), 0, NDIR - 1) << 4);
    mark_dirty();
}
static void bar_knobs(knob_t *k)
{
    int trk = sel_trk();
    const tpat_t *tp = tpat(trk);
    char t[16];
    if (!is_seqt(trk))
        return;
    kn(&k[0], T(GROOVE), tp->groove, 198);
    k[0].num = tp->groove + 99;
    k[0].ctr = 1;
    s_cat(num_s(tp->nlen, t), S_LIT_12);
    kv(&k[1], T(GATE), t, tp->nlen, 100);   /* (the note length of steps with none of their own) */
    if (drum_held())
        knob_drum_len(&k[1]);
    if (lst.open)                                /* (the SEL list's alone: it only matters to a recording, and REC held
                                                  * has it) */
        kn(&k[2], T(QUANT), tp->quant, 100);
    else {                                       /* how far it has been turned */
        char q[8];
        const int n = shown_len(trk);            /* (a kit sound's own length) */
        const int d = rot_k == rot_key() ? (rot_c + (rot_open() ? smv.d : 0)) % n : 0;
        num_i(d, d > 0 ? s_cat(q, S_LIT_5) : q);
        kv(&k[2], T(ROTATE), q, d + n, 2 * n);
    }
    kn(&k[3], T(RAMP), tp->shape, 100);
}
static void bar_knob(int k, int32_t e)
{
    int trk = sel_trk(), pt;
    tpat_t *tp;
    if (!is_seqt(trk))
        return;
    if (k == 2 && !lst.open) {
        (void)pat_rotate(e, rot_snd());
        return;
    }
    if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0)
        return;
    tp = &pats.pat[trk][pt];
    if (k == 0)
        tp->groove = (int8_t)clampi(tp->groove + e, -99, 99);
    else {
        /* k 1 GATE, k 2 QUANT (the list's row), k 3 RAMP */
        uint8_t *f = k == 1 ? &tp->nlen : k == 2 ? &tp->quant : &tp->shape;
        *f = (uint8_t)clampi(*f + e, 0, 100);
    }
    mark_dirty();
}
/* the Euclid page's knobs: PULSES (0 off, up to the length at most 254), LENGTH (0: the pattern's loop, else its own
 * 1..EU_MAX), OFFSET (round the length, stepping over 255), VELOCITY; of the key shown (a kit) or the track, on the
 * pattern shown. One undo a turn */
static void eu_put(int trk, int pt, int f, int v)
{
    if (!step_val_put(trk, pt, LANE_EUC, f == EU_NOTE ? EU_NOTE : EU_AT(eu_entry(trk)) + f,
                      v ? lane_byte(v) : LOCK_NONE))
        say_no(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
}
static void eu_knobs(knob_t *k)
{
    const int trk = sel_trk();
    int n, ptop, otop;
    if (!is_seqt(trk) || is_aux(trk))
        return;
    n = eu_len(trk);
    ptop = n < LANE_BYTE_MAX ? n : LANE_BYTE_MAX;
    otop = (n < LANE_BYTE_MAX + 1 ? n : LANE_BYTE_MAX + 1) - 1;
    kn(&k[0], T(PULSES), eu_get(trk, EU_PULSES) < ptop ? eu_get(trk, EU_PULSES) : ptop, ptop);
    if (eu_get(trk, EU_LEN))
        kn(&k[1], T(LENGTH), eu_get(trk, EU_LEN), EU_MAX);
    else
        kv(&k[1], T(LENGTH), T(pattern), 0, EU_MAX);
    kn(&k[2], T(OFFSET), eu_get(trk, EU_ROT) % (n > 0 ? n : 1), otop);
    kn(&k[3], T(VELOCITY), eu_get(trk, EU_VEL) ? eu_get(trk, EU_VEL) : 100, 127);
}
static void eu_knob(int k, int32_t e)
{
    const int trk = sel_trk();
    int n, v, pt;
    if (!is_seqt(trk) || is_aux(trk))
        return;
    if ((pt = pat_edit(trk, UNDO_RUN_MS)) < 0)
        return;
    n = eu_len(trk);
    if (k == 0) {
        const int top = n < LANE_BYTE_MAX ? n : LANE_BYTE_MAX, cur = eu_get(trk, EU_PULSES);
        eu_put(trk, pt, EU_PULSES, clampi((cur < top ? cur : top) + (int)e, 0, top));
    } else if (k == 1)
        eu_put(trk, pt, EU_LEN, clampi(eu_get(trk, EU_LEN) + (int)e, 0, EU_MAX));   /* (the pulses and the turn
                                                  * kept as they are: eu_hit holds them to the length, so turning
                                                  * through a short one loses nothing) */
    else if (k == 2 && n > 0) {
        int r = ((eu_get(trk, EU_ROT) + (int)e) % n + n) % n;
        if (r > LANE_BYTE_MAX)
            r = e > 0 ? 0 : LANE_BYTE_MAX;
        eu_put(trk, pt, EU_ROT, r);
    } else if (k == 3) {
        v = clampi((eu_get(trk, EU_VEL) ? eu_get(trk, EU_VEL) : 100) + (int)e, 1, 127);
        eu_put(trk, pt, EU_VEL, v == 100 ? 0 : v);
    }
    mark_dirty();
}
static void glfo_knobs(knob_t *k)                /* the shared LFO (synth.h GS_*, GD_*): the conductor's slots */
{
    const uint8_t *g = proj.trk[AUX_BRAIN].par;
    static char rt[12];
    glfo_rate_text(g[TP_LSPEED], rt);
    kname(&k[0], T(SHAPE), GLFO_SHAPE, g[TP_LTYPE] % (NGS + 1), NGS + 1);
    if (g[TP_LTYPE] == 1 + GS_PUMP) {                /* a pump: its source, depth, release (as a track's pump) */
        uint8_t pp[NTP] = {0};                       /* (a track's pump, for its knobs' texts: release in TP_LX; on the
                                                      * stack, not upstream's static: kv copies the text, and SRAM is
                                                      * the scarcer here) */
        pp[TP_LTYPE] = LT_PUMP;
        kpar_val(&k[1], pp, TP_LSPEED, g[TP_LSPEED] > DUCK_KICK ? DUCK_KICK : g[TP_LSPEED]);
        kpar_val(&k[2], pp, TP_LAMT, g[TP_LAMT]);
        kpar_val(&k[3], pp, TP_LX, g[TP_LDEST]);
        return;
    }
    kv(&k[1], T(RATE), rt, g[TP_LSPEED], 127);
    kn(&k[2], T(AMOUNT), (int)g[TP_LAMT] - 64, 127);
    k[2].num = g[TP_LAMT];
    k[2].ctr = 1;
    kname(&k[3], T(TARGET), GLFO_DEST, g[TP_LDEST] % NGD, NGD);
}
static void glfo_knob(int k, int32_t e)          /* the shared LFO's knobs (synth.h: the conductor's LFO slots) */
{
    static const uint8_t P[4] = {TP_LTYPE, TP_LSPEED, TP_LAMT, TP_LDEST};
    const uint8_t *g = proj.trk[AUX_BRAIN].par;
    const int pump = g[TP_LTYPE] == 1 + GS_PUMP;  /* (a pump: source, depth, release) */
    int d = k == 1 || k == 2 || (pump && k == 3) ? (int)e : (e > 0 ? 1 : -1);   /* (e: knob() accelerated it) */
    if (k < 0 || k > 3)
        return;
    if (pump && k == 1)
        d = e > 0 ? 1 : -1;
    if (k == 0 && (g[TP_LTYPE] + d == 1 + GS_PUMP || pump)) {   /* into a pump, or out: the knobs' values for it */
        set_tp(AUX_BRAIN, TP_LTYPE, clampi(g[TP_LTYPE] + d, 0, aux_top(AUX_BRAIN, TP_LTYPE)));
        if (g[TP_LTYPE] == 1 + GS_PUMP) {
            set_tp(AUX_BRAIN, TP_LSPEED, DUCK_KICK);
            set_tp(AUX_BRAIN, TP_LAMT, 64);
            set_tp(AUX_BRAIN, TP_LDEST, 76);
        } else if (pump) {
            set_tp(AUX_BRAIN, TP_LSPEED, 4);
            set_tp(AUX_BRAIN, TP_LAMT, 64);
            set_tp(AUX_BRAIN, TP_LDEST, GD_CUT);
        }
        return;
    }
    set_tp(AUX_BRAIN, P[k], clampi(g[P[k]] + d, 0, aux_top(AUX_BRAIN, P[k])));   /* (the top: project.c aux_top) */
}
static void master_knobs(knob_t *k)
{
    for (int i = 0; i < 4; i++) {
        int m = mst_m(ui.page, i);
        if (m == MS_PUMP) {
            char t[12];
            pump_text(proj.master[m], t);
            kv(&k[i], TXT(MS_NAME[m]), t, proj.master[m], 127);
        } else if (mfilt_k(m) >= 0) {
            mfilt_knob(&k[i], m, proj.master[m]);    /* (drum LP 5.8 kHz, melodic off, mix HP 120 Hz) */
        } else if (m == MS_CLIP && !proj.master[m])
            kv(&k[i], TXT(MS_NAME[m]), T(off), 0, 127);    /* (CLIP's drive: off at 0, else its number) */
        else
            kn(&k[i], TXT(MS_NAME[m]), proj.master[m], 127);
    }
}
static void master_to(int m, int v)              /* a master value set (a knob's turn, its reset) */
{
    const int learned = ui.mod_learn && cc_hand && mod_learned(MODT_MST, m);   /* the MOD track's LEARN: this knob */
    v = clampi(v, 0, master_max(m));
    if (v == proj.master[m])
        return;                                  /* (a knob past its end: no undo step, no CC) */
    if (learned)                                 /* (ours, S22: as set_tp's) */
        undo_join();
    take_stage(MODT_MST, m, &proj.master[m]);    /* (ours, S22: a takeover's stage copies the knob's own) */
    undo_master();
    proj.master[m] = (uint8_t)v;
    engine_master(m, v);
    cc_out_master(m);
    mark_dirty();
}
static int centre_catch(int k, int v, int nv, int c);
static void master_knob(int k, int32_t e)
{
    int m = mst_m(ui.page, k), v = clampi(proj.master[m] + (int)e, 0, master_max(m));
    if (mfilt_k(m) >= 0)                         /* (the three filters: off in the middle) */
        v = centre_catch(k, proj.master[m], v, MS_FILT_OFF);
    master_to(m, v);
}

/* ---- a slot page's writers, one code for five places (pages.c has the readers and the drawing) ---- */
static void slot_put(int pg, int j, int v)       /* a slot value set: the track's parameter, or the master's */
{
    const int trk = slot_trk(pg), id = slot_id(pg, slot_ef(pg), j);
    if (pg == P_MASTER2) {                       /* (its values, by the one table: pages/slots.c MS_SLOT) */
        if (j >= 0 && j < NSL)
            master_to(MS_SLOT[j], v);
        return;
    }
    if (id >= 0)
        set_tp(trk, id, v);
}
/* another effect in the page's slot: the effect and its mode, then the knobs, the extras and the mix at the catalog's
 * defaults -- a chorus at its own rate, a delay at its 1/8 and its fine's centre, the reverb in its plate. The mix stays
 * as the player had it (the balance is theirs), but a slot that was dry is heard: a track's insert at 100 % (127).
 * A send keeps its return: its mix is its wet whole, and the level it comes back at is the fader's */
static void slot_pick(int pg, int ef, int mode)
{
    uint8_t was = cc_hand;
    if (!slot_offers(pg, ef) || ef == slot_ef(pg))
        return;
    cc_hand = 1;                                 /* (by hand: a pick's writes go out as their CCs, as a knob's) */
    slot_put(pg, SL_EF, ef);
    slot_put(pg, SL_MODE, mode);
    for (int i = 0; i < 3; i++)
        slot_put(pg, SL_K1 + i, EFX[ef].def[i]);
    for (int x = 0; x < 4; x++) {
        const int j = SL_X1 + x;
        if (ef == EF_REVERB && x == 0) {         /* (its first extra is its type, the mode set above: the slot's own
                                                  * first extra byte, where the place keeps one, is not the effect's) */
            if (slot_id(pg, ef, j) >= 0 && slot_id(pg, ef, j) != slot_id(pg, ef, SL_MODE))
                slot_put(pg, j, 0);
            continue;
        }
        slot_put(pg, j, EFX[ef].xdef[x]);
    }
    if (pg != P_FX1 && pg != P_FX2 && slot_get(pg, SL_MIX) == 0)
        slot_put(pg, SL_MIX, 127);
    cc_hand = was;
    {                                                /* "3/19 fold": where it is in the list (#113), as a kit's */
        char t[24], *e = t;
        int at = 0;
        while (at < NEF - 1 && EF_ORDER[at] != ef)
            at++;
        if (ef != EF_OFF) {
            e = num_s((uint32_t)at, e);
            *e++ = '/';
            e = num_s(NEF - 1u, e);
            *e++ = ' ';
        }
        s_cat(e, TXT(EFX[ef].name));
        say(S_EFFECT, t);
    }
}
/* the next effect of the catalog the place could hold and the pool would serve (PRESETS, and the list's picker): no
 * wrapping round, so the first and the last stop it, and an effect the pool would refuse is stepped past with NO MEMORY
 * and the first one passed said (1482b9e's convention) */
static void slot_effect(int pg, int d)
{
    const int ef = slot_ef(pg);
    int o = 0, t, passed = -1, mode = 0;
    while (o < NEF && EF_ORDER[o] != ef)         /* (the walk is upstream's order, the list's: efx.h EF_ORDER) */
        o++;
    for (;;) {
        o += d > 0 ? 1 : -1;
        if (o < 0 || o >= NEF) {                 /* (past the first or the last: it stays) */
            if (passed >= 0)
                say_no(S_NO_MEMORY, TXT(EFX[passed].name));
            return;
        }
        t = EF_ORDER[o];
        if (!slot_offers(pg, t))                 /* (an effect this place has no room for by kind: stepped over) */
            continue;
        mode = t == EF_REVERB ? EFX[EF_REVERB].xdef[0] : 0;
        if (slot_fits(pg, t, mode))
            break;
        if (passed < 0)
            passed = t;
    }
    slot_pick(pg, t, mode);
    if (passed >= 0)                             /* (after the pick: its EFFECT line would otherwise take the
                                                  * refusal's place, and on the common path -- past a refused effect,
                                                  * landing on one that fits -- the player never read NO MEMORY. Said
                                                  * once, last, so the screen shows the refusal and the page's tag the
                                                  * effect picked, and the speech keeps both) */
        say_no(S_NO_MEMORY, TXT(EFX[passed].name));
}
/* a reverb's type turned: its knobs and its damp at that type's own settings -- the plate's, the console's, lush's (lush
 * S's and shimmer's the same) -- upstream's rv_defaults (LOOM ui.c), the same table (fx.c FXT_DEFAULT's reverb row,
 * RV_SPU_DEFAULT, RV_LUSH_DEFAULT) */
static void rv_defaults(int pg, int md)
{
    static const uint8_t RVD[3][4] = {{100, 40, 44, 72}, {127, 64, 64, 0}, {64, 64, 56, 48}};
    static const uint8_t J[4] = {SL_K1, SL_K2, SL_K3, SL_X2};
    const uint8_t *d = RVD[md == RV_PLATE ? 0 : rv_lush(md) ? 2 : 1];
    for (int i = 0; i < 4; i++)
        slot_put(pg, J[i], d[i]);
}
/* a slot value j turned by hand: a delay's time a click a division (fx_delay_at), the reverb's type only the modes
 * that would find memory (a refused one stepped past, said), everything else its byte */
static void slot_turn(int pg, int j, int32_t e)
{
    const int trk = slot_trk(pg), ef = slot_ef(pg), d = e > 0 ? 1 : -1;
    int v, n;
    if (j == SL_X1 && ef == EF_REVERB)           /* (the type: the slot's mode, wherever the place keeps it) */
        j = SL_MODE;
    v = slot_get(pg, j);
    if (pg != P_MASTER2 && slot_id(pg, ef, j) < 0)   /* (the master's values are all there, MS_SLOT) */
        return;
    if (j >= SL_X1 && j <= SL_X4 && efx_extra_named(ef, j - SL_X1) && v > efx_extra_top(ef, j - SL_X1))
        v = ef == EF_PHASER && j == SL_X2 ? 0 : efx_extra_top(ef, j - SL_X1);   /* (a named extra past its list -- a
                                                  * store's, the master's 127 -- turns from what it plays, as
                                                  * efx_extra_name names it: a STYLE the allpass phaser (phaser_mode),
                                                  * a SYNC 8 bars; so the NO MEMORY ask below sees that phaser too) */
    if (j == SL_MODE) {                          /* (the reverb's type: in the row's order, RV_ORDER -- lush S first,
                                                  * the plate last, LOOM e1bbf4ea -- never the numbers' a project saves;
                                                  * only the modes that would find memory there: a refused one stepped
                                                  * past and said) */
        int t = v, passed = -1, k, steps = e > 0 ? (int)e : -(int)e, at = 0;
        if (ef != EF_REVERB)
            return;
        while (at < NRV && RV_ORDER[at] != efx_mode_run(v))
            at++;                                /* (a byte past the modes plays the plate: it turns from there) */
        for (k = 0; k < steps; k++) {
            int na = at;
            for (;;) {
                na += d;
                if (na < 0 || na >= NRV)
                    break;                       /* (nothing further that way) */
                if (slot_fits(pg, EF_REVERB, RV_ORDER[na]))
                    break;
                if (passed < 0)
                    passed = RV_ORDER[na];       /* (the first one passed: said, as 1482b9e has it) */
            }
            if (na < 0 || na >= NRV)
                break;
            at = na;
            t = RV_ORDER[na];
        }
        if (passed >= 0)
            say_no(S_NO_MEMORY, nm_at(RV_NAME, passed));
        if (t == v)
            return;
        n = t;
    } else if (j >= SL_K1 && j <= SL_K3 && ef > EF_OFF && ef < NEF && EFX[ef].kind[j - SL_K1] == EK_DIV)
        /* (a division -- the delay's time, the gate's rate (LOOM d3c06339) -- a click a division, the sample's or the
         * list's: a fast turn a few) */
        n = fx_delay_at(clampi(fx_delay_div(v) + d * (e > 0 ? (int)e : -(int)e), 0, FX_DL_N - 1));
    else
        n = v + (int)e;
    n = clampi(n, 0, j >= SL_K1 && j <= SL_K3 ? efx_knob_top(ef, j - SL_K1)
                     : j >= SL_X1 && j <= SL_X4 ? efx_extra_top(ef, j - SL_X1) : 127);   /* (a list's knob, juno's mode,
                                                  * and a named extra, the phaser's STYLE and SYNC: held to its names) */
    if (j == SL_X2 && ef == EF_PHASER && n > 0 && v == 0 && !slot_fits(pg, EF_PHASER, n)) {
        say_no(S_NO_MEMORY, n == 1 ? S_JET : S_DEEP);   /* (jet and deep take a block of the pool: upstream's, 4734f38f
                                                  * ui.c slot_turn. The allpass phaser's block is theirs to keep, so
                                                  * this is a phaser that holds none) */
        return;
    }
    slot_put(pg, j, n);
    if (j == SL_MODE && ef == EF_REVERB)
        rv_defaults(pg, n);                      /* (a type starts at its own settings: upstream's, LOOM ui.c slot_turn) */
    else if (trk == sel_trk())
        rec_lock(trk, slot_id(pg, ef, j));
}
/* a slot page's knob k turned: its three and the mix (a send's fourth is its return level). A knob the effect has not
 * -- the character's third, off's three -- is empty on the page and inert here */
static void slot_knob_at(int pg, int k, int32_t e)
{
    text_t w;
    if (k < 0 || k > 3)
        return;
    if (k < 3) {
        w = efx_knob_word(slot_ef(pg), slot_mode(pg), k);
        if (slot_ef(pg) == EF_OFF ? k > 1 : !w || s_eq(w, "-"))
            return;
    }
    slot_turn(pg, k == 3 ? SL_MIX : SL_K1 + k, e);
}
static void slot_knob(int k, int32_t e) { slot_knob_at(ui.page, k, e); }
static void slot_preset(int d) { slot_effect(ui.page, d); }
static void setup_knobs(knob_t *k)
{
    kname(&k[0], T(LIGHTS), LIGHTS_NAME, proj.lights, 3);
    kname(&k[1], T(CLOCK), CLOCK_NAME, CLOCK_POS[proj.clock % SEQ_NCLK], SEQ_NCLK);
    kname(&k[2], T(NOTES_OUT), ONOFF, proj.send_notes != 0, 2);
    kname(&k[3], T(AUDIO_TO), AT_NAME, audio_to_shown(), 3);   /* (shown at once, the route 750 ms after the knob
                                                  * rests: audio_poll) */
}
static void setup_knob(int k, int32_t e)
{
    if (k == 0)
        proj.lights = (uint8_t)clampi(proj.lights + e, 0, 2);
    else if (k == 1)
        seq.clock = proj.clock = CLOCK_AT[clampi(CLOCK_POS[proj.clock % SEQ_NCLK] + (e > 0 ? 1 : -1), 0, SEQ_NCLK - 1)];
    else if (k == 2)
        seq.send_notes = proj.send_notes = (uint8_t)(e > 0);
    else {                                       /* AUDIO TO: stops at the ends, nothing set until it rests */
        audio_to_pick(clampi(audio_to_shown() + (e > 0 ? 1 : -1), AT_FM1, AT_USB));
        return;
    }
    mark_setting();
}
static void debug_knobs(knob_t *k)
{
    char sh[24];                                  /* (kv copies it: a stack buffer, so the page costs no RAM) */
    const uint32_t m = eng_slot_shed_mask();
    const int lv = eng_slot_shed, load = (int)((eng_guard_avg_q8() + 128u) >> 8);
    int t;
    char *e = sh;
    /* the ladder's level, then a character a track -- its own number where the ladder holds its insert dry, '.' where it
     * does not -- so every position is named, not counted (a "+4" said how many, never which). One character a track is
     * what the strip's 48 px hold for eight of them (draw_knobs fits a value to that width) */
    _Static_assert(NTRK <= 9, "the SHED text gives a track one character (its number): nine tracks at most");
    if (!lv)
        e = s_cat(e, S_OFF);
    else {
        NAMES_H(SHED_PRE, 3, "I2 ", "I1+2 ", "VOX ");
        char num[2] = {'0', 0};
        e = s_cat(e, nm_at(SHED_PRE, lv - 1));
        for (t = 0; t < NTRK; t++) {
            num[0] = (char)('1' + t);
            e = s_cat(e, m >> t & 1u ? num : ".");
        }
    }
    kv(&k[1], T(SHED), sh, lv, 3);
    kn(&k[2], T(TRIPS), (int32_t)eng_slot_shed_count, 0);
    kn(&k[3], T(LOAD), load, 100);                 /* (the guard's averaged load: MOD VIEW reads the same number) */
}
static void throws_knobs(knob_t *k)
{
    kname(&k[0], T(LATCH), ONOFF, proj.trk[AUX_PUNCH].par[TP_E1] & 1u, 2);
    for (int i = 1; i < 4; i++) {                    /* the drums', the melodic tracks', the mix's filter ("drums" "off"
                                                      * here would read as muted) */
        NAMES_H(THROWS_NM, 3, "drum filter", "mel filter", "mix filter");
        const int m = mst_m(P_THROWS, i);
        mfilt_knob(&k[i], m, proj.master[m]);
        if (master_filter_hz(proj.master[m]) == 0.0f)
            k[i].name = nm_at(THROWS_NM, i - 1);
    }
}
static void throws_knob(int k, int32_t e)
{
    if (k == 0)
        set_tp(AUX_PUNCH, TP_E1,
               clampi(proj.trk[AUX_PUNCH].par[TP_E1] + (e > 0 ? 1 : -1), 0, aux_top(AUX_PUNCH, TP_E1)));
    else
        master_knob(k, e);
}
static void weave_knobs(knob_t *k)               /* the track's weave: the track and pattern woven in, the rule */
{
    int trk = sel_trk(), f = wv_from(trk);
    static char wt[8];
    kv(&k[0], T(FROM), f ? PLAIN(TRACK_NAME[f - 1]) : T(off), f, NSEQT);
    k[0].lst = 1;
    num_s((uint32_t)wv_pat(trk) + 1u, s_cat(wt, S_P_2));
    kv(&k[1], T(PATTERN), f ? wt : "-", wv_pat(trk), NPATT - 1);
    k[1].lst = 1;
    kname(&k[2], T(KEEP), WEAVE_NAME, wv_rule(trk), NWV);
    if (f) {
        NAMES_H(WEAVE_PLAYS, 2, "always", "on WEAVE");
        kname(&k[3], T(PLAYS), WEAVE_PLAYS, wv_cued(trk), 2);
    }
}
static void weave_set(int t, int from, int pat, int rule);
static void weave_knob(int k, int32_t e)
{
    int trk = sel_trk();
    weave_set(trk, k == 0 ? clampi(wv_from(trk) + (e > 0 ? 1 : -1), 0, NSEQT) : -1,
              k == 1 ? clampi(wv_pat(trk) + (e > 0 ? 1 : -1), 0, NPATT - 1) : -1,
              k == 2 ? clampi(wv_rule(trk) + (e > 0 ? 1 : -1), 0, NWV - 1) : -1);
    if (k == 3 && wv_from(trk)) {                /* PLAYS: always, or only on the WEAVE track */
        proj.trk[trk].wv_plays = (uint8_t)((proj.trk[trk].wv_plays & ~1u) | (e > 0 ? 1u : 0u));   /* (bit 3: the arp's KEYS) */
        weave_set(trk, -1, -1, -1);              /* (applied, marked unsaved) */
    }
}

/* an aux track's knob: the parameter its page names, but for an effect track's Engine page, whose knobs are its
 * slot's -- what the page shows (pages/knobs.c page_knobs: aux_engine_knobs -> slot_knobs, and draw_page's draw_slot_pg), so
 * a turn there is the slot's own: a delay's time a click a division, the reverb's type only the modes that would find
 * memory, a lock recorded like any page's (slot_knob_at).
 *
 * The panel reaches that page only through a restore: page_button returns an FX track's selection to the instrument on
 * every button but GLO, so a player cannot select FX 1 and press EDIT -- but the project keeps the track it was saved
 * with, and a restore puts that track back under whatever page the UI was on. Hardware re-inits the UI after a restore
 * (base/device/main_fm1.c app_ui_init: "the screen again"); the simulator's sim_restore (base/host/plat_host.c) calls
 * app_backup_restored alone, so there an effect track sits on the instrument's Engine page and a knob turn lands here
 * (the re-review's repro: FX 1 saved in Mix, EDIT on an instrument, restore, K1 -- 83 to 97, a division, not 84). The
 * divergence is the platform's, recorded for the landing's record, not worked around here: the dispatch matches what
 * is drawn */
static void aux_knob(int trk, int k, int32_t e)
{
    const uint8_t *par = proj.trk[trk].par;
    int p;
    if (is_fx(trk) && ui.page == P_ENGINE) {
        slot_knob_at(fx_pg(trk), k, e);
        return;
    }
    p = tp_page_param(ui.page, k, trk);
    if (p < 0)
        return;
    set_tp(trk, p, clampi((trk == AUX_BRAIN && p == TP_BSNAP ? par[p] & 1 : par[p]) + e, 0, aux_top(trk, p)));   /* (the
                                               * top: project.c aux_top's, the one table lock_range reads too; snap:
                                               * the bit a project saved before it holds, the hybrid's 64 there) */
}
/* the LFO's target cleared at step s (its control's lock): its module's lock goes with it; its start cleared: the target's
 * module stays while the target is locked there */
__attribute__((noinline)) static void lfo_unlock(int trk, int pt, int p, int s)
{
    const uint8_t *par = proj.trk[trk].par;
    const int lx = lfind(trk, pt, TP_LX, s), lm = lfind(trk, pt, TP_LDEST, s);
    uint8_t *m;
    if (lm < 0)
        return;
    m = &pats.lane[lm].val[LV(s)];
    if (*m == LOCK_NONE)
        return;
    if (p == TP_LX)
        *m = (*m ^ par[TP_LDEST]) & LD_FREE ? (uint8_t)((*m & LD_FREE) | (par[TP_LDEST] & 3)) : LOCK_NONE;
    else
        *m = lx >= 0 && pats.lane[lx].val[LV(s)] != LOCK_NONE ? (uint8_t)((*m & 3) | (par[TP_LDEST] & LD_FREE)) : LOCK_NONE;
}
/* SEL + knob: the lock page's parameter on the selected steps, or the ordinary page's parameter across the
 * pattern (REC motion and hand-set locks). A step still down consumes the gesture in silence, including its tap.
 * A single SEL press can never widen a step edit to a pattern clear when a key or the editor lets go. */
static void knob_clear(int k)
{
    const int trk = sel_trk(), pt = cur_pat(trk);
    const uint16_t steps = ui.in.sel;
    int p, ln = -1;
    ui.btn_used |= 1u << B_SEL;
    if (ui.in.held) {
        ui.in.held_used = 1;
        ui.in.len_key = 0;
        return;
    }
    if (!is_seqt(trk) || (steps ? ui.in.ed != ED_LOCK : !ui.sel_pattern))
        return;
    if (pat_none(trk)) {                         /* (ours) "-": said before NO AUTOMATION (P1's lane is not the
                                                  * track's); pat_edit below is the write's own gate */
        say_nopat();
        return;
    }
    p = tp_page_param(steps ? ui.in.edpg - 1 : ui.page, k, trk);
    if (p < 0)
        return;
    if (steps)
        ln = lfind(trk, pt, p, step_shown(0));
    else
        for (int q = 0; q < NQUART && ln < 0; q++)
            ln = lfind(trk, pt, p, q * PAGE_STEPS);
    if (ln < 0) {
        say_no(S_NO_AUTOMATION, TXT(tp_info_par(p, proj.trk[trk].par)->name));
        return;
    }
    const int aim = (p == TP_LX || p == TP_LDEST) && !is_midi(trk) && lt_aims(ed_par(trk, TP_LTYPE));   /* (the LFO's target
                                                  * and start: lfo_unlock) */
    if (steps) {
        int changed = 0;
        for (int i = 0; i < 16; i++)
            if ((steps >> i & 1u) && pats.lane[ln].val[LV(step_shown(i))] != LOCK_NONE) {
                if (!changed && pat_edit(trk, UNDO_RUN_MS) < 0)   /* (pt is its pattern: the lane found in it) */
                    return;
                changed = 1;
                if (aim)
                    lfo_unlock(trk, pt, p, step_shown(i));
                if (!aim || p == TP_LX)
                    pats.lane[ln].val[LV(step_shown(i))] = LOCK_NONE;
            }
        if (!changed)
            return;
    } else {
        if (pat_edit(trk, UNDO_RUN_MS) < 0)
            return;
        for (int s = 0; aim && s < NQUART * PAGE_STEPS; s++)
            lfo_unlock(trk, pt, p, s);
        for (int q = 0; !(aim && p == TP_LDEST) && q < NQUART; q++)
            if ((ln = lfind(trk, pt, p, q * PAGE_STEPS)) >= 0)
                lclear(ln);
    }
    mark_dirty();
    say(S_CLEARED, TXT(tp_info_par(p, proj.trk[trk].par)->name));
}
/* a knob's value after a turn of e: the parameter stepped, except a kit key's MODEL, which steps to the next model
 * this build plays (the picker never offers the hole 10: model_next) */
static int turned_value(int trk, int p, int32_t e)
{
    const uint8_t *par = proj.trk[trk].par;
    if (e && is_drum(trk) && tp_is_dkey(p) && (p - TP_DRUM0) % DP_N == DP_MODEL)
        return model_next(par[p] % NDM, (int)e);
    if (e && !is_aux(trk) && par[TP_ENGINE] == EG_H1 && p == TP_X2) {   /* an algorithm cut from the instrument ("-")
                                                  * keeps its number, and the knob steps over it */
        const tp_info_t *in = tp_info_par(p, par);
        int v = par[p], d = e > 0 ? 1 : -1, n = e > 0 ? (int)e : -(int)e;
        while (n > 0 && v + d >= in->lo && v + d <= in->hi) {
            v += d;
            if (txt0(nm_at(in->names, v)) != '-')
                n--;
        }
        return txt0(nm_at(in->names, v)) != '-' ? v : par[p];
    }
    if (p == TP_RUP && par[TP_PLAYER] == PL_ARP) {   /* the arp's hits: up to its steps (more, STEPS turned down since,
                                                  * play them all: down from there) */
        const int n = arp_steps(trk);
        return clampi((par[p] < n ? par[p] : n) + (int)e, 0, n);
    }
    return par[p] + (int)e;
}
/* the arp's two knobs of its Hold page that are no parameter but bits of wv_plays, turned by e: KNOB 2, KEYS (notes or
 * chords), and KNOB 4, STEPS (its default is its most). 0: another knob (page pg, knob k) */
static int arp_bits_turn(int pg, int trk, int k, int e)
{
    uint8_t *w = &proj.trk[trk].wv_plays;
    unsigned v = *w & ~ARP_CHORDS;
    if (pg != P_PLAYERS3 || !(k & 1) || pl_type(trk) != PL_ARP)
        return 0;
    if (k == 1)
        v |= e > 0 ? ARP_CHORDS : 0u;
    else
        v = (*w & 15u) | (unsigned)clampi((*w >> 4) + e, 1, ARP_STEPS - 1) << 4;
    if (v != *w) {
        undo_sound(trk);                         /* (ours: the bits are the track's, as the weave's PLAYS) */
        *w = (uint8_t)v;
        if (k == 1)
            say(S_KEYS, e > 0 ? S_CHORDS : S_NOTES);
        mark_dirty();
    }
    return 1;
}
/* the centre catch (a pan, a pitch about its middle): a knob turned through its centre c (or onto it) stops there and
 * holds for the next CATCH_N detents within CATCH_MS of each other (a sweep through the middle rests there; a value set
 * from MIDI lands as sent). A turn that lands more than CATCH_FAR past the middle goes there (a big turn meant for the
 * other side); one that starts at the centre is never held unless it lands there. v the value, nv the turn's
 * (upstream 3574aca, 541aca7) */
#define CATCH_N 2
#define CATCH_MS 400u
#define CATCH_FAR 16
static uint32_t cat_t;
static int centre_catch(int k, int v, int nv, int c)
{
    const uint32_t now = plat_ms();
    if (ui.cat_k != k + 1 || now - cat_t > CATCH_MS)
        ui.cat_k = 0;                            /* (another knob, or a pause: let go) */
    cat_t = now;
    if (v == c && ui.cat_k && ui.cat_n) {        /* (held: a detent spent) */
        ui.cat_n--;
        return c;
    }
    if (v != c && (nv - c) * (v - c) <= 0 && nv - c <= CATCH_FAR && c - nv <= CATCH_FAR) {   /* (through or onto the
                                                  * centre, not far past: there) */
        ui.cat_k = (uint8_t)(k + 1);
        ui.cat_n = CATCH_N;
        return c;
    }
    ui.cat_k = 0;
    return nv;
}
/* a track's parameter that is centred (a pan, a pitch about its middle: its default 64, bipolar): the catch's */
static int tp_centred(int trk, int p)
{
    const tp_info_t *in = tp_info_par(p, proj.trk[trk].par);
    return in && in->def == 64 && in->lo < 64 && in->hi > 64 &&
           (in->kind == PK_BIP || in->kind == PK_BIPST || in->kind == PK_CENT);
}
/* a track's parameter turned by hand on knob k: its value then (the centre catch on a centred one) */
static int tp_turn(int trk, int p, int k, int32_t e)
{
    const int nv = turned_value(trk, p, e);
    return tp_centred(trk, p) ? centre_catch(k, proj.trk[trk].par[p], nv, 64) : nv;
}
/* a parameter's default, for HOME + a knob: an instrument's tp_info's; an effect's knob the catalog's own (where the
 * send's ids put it: the delay's fine is TP_E2 and its repeats TP_E3), an FX strip's level, pan and sends a new
 * project's; -1 none */
static int knob_def(int trk, int p)
{
    const uint8_t *par = proj.trk[trk].par;
    if (is_drum(trk) && tp_is_dkey(p) && (p - TP_DRUM0) % DP_N == DP_MODEL)
        return -1;                               /* (a kit key's model: its own sound, no default to go back to) */
    if (!is_aux(trk))
        return tp_info_par(p, par)->def;
    if (!is_fx(trk))
        return -1;
    if (p >= TP_E1 && p <= TP_E4) {              /* (the effect's own, as its slot page reads them) */
        const int ef = fx_ef_of(trk), pg = fx_pg(trk);
        for (int j = SL_K1; j < NSL; j++)
            if (slot_id(pg, ef, j) == p)
                return j <= SL_K3 ? EFX[ef].def[j - SL_K1] : EFX[ef].xdef[j - SL_X1];
        return -1;
    }
    return p == TP_LEVEL ? 100 : p == TP_PAN ? 64 : p == TP_SEND1 || p == TP_SEND2 ? 0 : -1;
}
/* HOME held, a knob turned: that knob back to its default, said ("pan", "0"): a track's parameter, an effect's knob, a
 * master value (project_master_def). 0: not such a knob (Arrange's KNOB 1 is the tempo's tenths; Song, the steps,
 * Throws, Weave, the shared LFO, Setup, Debug): the knob as without HOME (upstream 3574aca) */
static int knob_reset(int k)
{
    int trk = sel_trk(), pg = ui.page, p, v;
    knob_t kk[4];
    if (pg == P_MASTER || pg == P_MFILT || pg == P_MASTER3 || (pg == P_THROWS && k > 0)) {
        const int m = mst_m(pg, k);
        master_to(m, project_master_def(m));
    } else if (slot_page(pg)) {                   /* a slot page's knob: the catalog's default, the mix's own */
        const int ef = slot_ef(pg), j = k == 3 ? SL_MIX : SL_K1 + k;
        if (pg != P_MASTER2 && slot_id(pg, ef, j) < 0)
            return 1;                            /* (no such knob: the third of the character's seven) */
        if (k == 3) {
            v = pg == P_MASTER2 ? project_master_def(MS_CMIX)
              : is_fx(slot_trk(pg)) ? knob_def(slot_trk(pg), slot_id(pg, ef, j)) : 127;   /* (inserts 100 %, sends their level, not 79 %: #112) */
            if (v < 0)
                return 1;
            slot_put(pg, j, v);
        }
        else if (ef != EF_OFF)
            slot_put(pg, j, EFX[ef].def[k]);         /* (the effect's own: the catalog's defaults) */
        else if (pg == P_MASTER2)
            slot_put(pg, j, project_master_def(MS_SLOT[j]));   /* (off: the master's own) */
        else if ((v = knob_def(slot_trk(pg), slot_id(pg, ef, j))) >= 0)
            slot_put(pg, j, v);                      /* (off: the parameter's own, a character's 64) */
        else
            return 1;
    } else if (!PAGES[pg].knob && pg >= P_ENGINE && pg <= P_MIX) {   /* (as knob_do finds the parameter) */
        if (pg == P_SENDS)
            trk = page_trk(pg);
        else if (is_aux(trk) && pg != P_MIX)
            return 0;                            /* (the conductor's and the throws' own knobs) */
        p = tp_page_param(pg, k, trk);
        if (k == 3 && arp_bits_turn(pg, trk, k, ARP_STEPS))
            ;                                    /* (its default is its most) */
        else if (p < 0 || (v = knob_def(trk, p)) < 0)
            return 1;
        else if (!is_aux(trk) && !is_midi(trk) && (p == TP_LX || p == TP_LDEST) && lfo_aims(proj.trk[trk].par)) {
            const int o = proj.trk[trk].par[TP_LDEST];   /* (the target: the cutoff; the start: on each note) */
            lfo_put(trk, p == TP_LX ? LD_FILTER | (o & LD_FREE) : o & 3, p == TP_LX ? 0 : proj.trk[trk].par[TP_LX]);
        } else
            set_tp(trk, p, v);
    } else
        return 0;
    memset(kk, 0, sizeof kk);
    page_knobs(kk);
    say(kk[k].name ? kk[k].name : S_RESET, kk[k].val);
    return 1;
}
static void knob_do(int k, int32_t e)
{
    int trk = sel_trk(), p;
    const int32_t one = e;
    knob_raw = one;
    if ((ui.btn >> B_SEL & 1u) && !lst.open && !ui.ask && ui.page != P_MOD) {
        knob_clear(k);
        return;
    }
    e = accel(EN_K1 + k, e);
    touch(k);
    if (home_held())                             /* (HOME as shift: its release opens no page) */
        ui.btn_used |= 1u << B_HOME;
    if (home_held() && !lst.open && !ui.ask && !ui.in.edpg && ui.in.ed != ED_TRICK && !(steps_page(ui.page) && ui.in.held) &&
        knob_reset(k))                           /* HOME held: reset an ordinary page knob */
        return;
    if (rec_settings()) {
        rec_knob(k, e);
        return;
    }
    if (kit_none_held()) {                       /* (ours, R12) "-": a key held + a knob would lock a step */
        say_nopat();
        return;
    }
    if (ui.in.edpg) {
        lock_knob(k, e);
        return;
    }
    if (ui.in.ed == ED_TRICK) {
        trick_knob(k, e);
        return;
    }
    if (steps_page(ui.page) && ui.in.held) {
        if (!ui.in.held_pg)
            step_knob(k, e);
        else if (!k)
            step_knob(4, one);                   /* (a tick a click, however fast) */
        return;
    }
    if (k == 1 && drum_held()) {                 /* a kit's black key held: its length */
        drum_len_turn((int)e);
        return;
    }
    if (PAGES[ui.page].knob) {                   /* a page with its own */
        PAGES[ui.page].knob(k, e);
        return;
    }
    if (ui.page == P_SENDS)                      /* the instrument's sends, pan and level (an effect track selected: the
                                                  * last one played) */
        trk = page_trk(ui.page);
    else if (is_aux(trk) && ui.page != P_MIX) {
        aux_knob(trk, k, e);
        return;
    }
    if (ui.page == P_PLAY2 && k == 0 && grp_knob(trk)) {   /* GROUP: drums or melodic (trk_drums) */
        const int d = e > 0;
        if (d != trk_drums(trk)) {
            undo_sound(trk);                     /* (the bits are the track's, as the arp's KEYS) */
            proj.trk[trk].wv_plays = (uint8_t)((proj.trk[trk].wv_plays & ~(3u << GRP_SHIFT)) | (d ? 1u : 2u) << GRP_SHIFT);
            say(S_GROUP, d ? S_DRUMS : S_MELODIC);
            mark_dirty();
        }
        return;
    }
    if (arp_bits_turn(ui.page, trk, k, (int)e))
        return;
    p = tp_page_param(ui.page, k, trk);
    if (p < 0)
        return;
    if (!is_aux(trk) && (p == TP_LX || p == TP_LDEST) && lfo_aims(proj.trk[trk].par)) {
        int m = proj.trk[trk].par[TP_LDEST], x = proj.trk[trk].par[TP_LX];
        lfo_turn(proj.trk[trk].par, p, e, &m, &x);
        lfo_put(trk, m, x);
        if (p == TP_LX)
            rec_lock(trk, TP_LDEST);
    } else
        set_tp(trk, p, tp_turn(trk, p, k, e));
    rec_lock(trk, p);
}
