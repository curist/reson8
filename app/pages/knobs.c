/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' knobs.c: the four knobs of each page, and their strip. A part of pages.c, which says the order. */

static void step_knobs(knob_t *k)
{
    const tpat_t *tp = tpat(sel_trk());
    const step_t *st = pst(tp, step_shown(ui.in.held_first));
    char t[16];
    if (is_drum(sel_trk())) {                         /* a kit: the velocity of the sound shown (its own, or the step's) */
        int own = kit_has(st, ui.in.dsound % NDRUM + 1) ? step_vel(pats.lane, sel_trk(), cur_pat(sel_trk()),
                                                              step_shown(ui.in.held_first), ui.in.dsound % NDRUM) : 0;
        kn(&k[0], "VELOCITY", own ? own : st->vel, 127);
    } else
        kn(&k[0], "VELOCITY", st->vel, 127);
    if (ui.in.held_pg) {                              /* its second page */
        char *e = t;
        t[0] = 0;
        if (st->nudge > 0)
            e = bpe_cat(e, S_LIT_5);
        num_i(st->nudge, e);
        kv(&k[0], "NUDGE", t, st->nudge + 12, 24);
        k[0].ctr = 1;
        return;
    }
    t[0] = 0;
    step_len_text(st->len, t, tp->nlen);
    kv(&k[1], "LENGTH", t, st->len, step_len_code(tp_len(tp) * 4));
    t[0] = 0;
    {
        hit_t h;
        hit_view(sel_trk(), step_shown(ui.in.held_first), &h);   /* (a kit: the sound shown's) */
        cond_text(h.cond, t);
        kv(&k[2], "CHANCE", t, h.cond, COND_END - 1);
        k[2].lst = 1;
    }
    if (is_drum(sel_trk())) {                         /* the sound shown's pitch (its own, or the step's): semitones */
        int sh = step_shown(ui.in.held_first), own = kit_has(st, ui.in.dsound % NDRUM + 1) ?
            step_tune_own(pats.lane, sel_trk(), cur_pat(sel_trk()), sh, ui.in.dsound % NDRUM) : LOCK_NONE;
        int semi = own != LOCK_NONE ? own - TUNE_0 : step_tune(pats.lane, sel_trk(), cur_pat(sel_trk()), sh);
        char *e = t;
        if (semi > 0)
            e = bpe_cat(e, S_LIT_5);
        bpe_cat(num_i(semi, e), S_ST);
        kv(&k[3], "PITCH", t, semi + TUNE_MAX, 2 * TUNE_MAX);
        k[3].ctr = 1;
    } else if (content_kind(sel_trk()) == CK_EFFECT) {   /* a throw's step: its effect (id + 1, as the SEL list and the
                                                          * copy's line read it), never the id as a pitch; "mel" the
                                                          * melodic octave's (words.tsv says "melodic") */
        int fx = st->note[0] - 1;
        if (!st->note[0])
            bpe_cat(t, S_LIT_10);
        else if (PX_VALID(fx))
            s_cat(s_cat(t, PUNCH_NAME[fx & 15]), fx >= PX_MEL ? " mel" : "");
        else
            bpe_cat(t, S_FX);
        kv(&k[3], "EFFECT", t, st->note[0], 127);
    } else {                                          /* the step's (first) note */
        int n = 0;
        for (int i = 0; i < SN && !n; i++)
            n = st->note[i];
        if (n && pl_type(sel_trk()) == PL_RAND)
            bpe_cat(t, S_ON);                           /* (a random slot: its pitch is drawn) */
        else if (n)
            note_name(n, t);
        else
            bpe_cat(t, S_LIT_10);
        kv(&k[3], "PITCH", t, n, 127);
    }
}
/* ARP on selected steps: the strip shows the first step's tricks and their values. */
static void comp_knobs(knob_t *k)
{
    hit_t h;                                          /* (a kit: the sound shown's) */
    char t[16];
    hit_view(sel_trk(), step_shown(ed_ref()), &h);
    for (int i = 0; i < 2; i++) {
        const uint8_t c = (uint8_t)SC_OF(i ? h.comp2 : h.comp), v = i ? h.cval2 : h.cval,
                      tc = (uint8_t)TC_OF(i ? h.comp2 : h.comp);
        kv(&k[i * 2], i ? "TRICK 2" : "TRICK 1", c ? bpe_str(COMP_NAME_OFF[c % NSC], t) : "-", c, NSC - 1);
        k[i * 2].lst = 1;
        if (ui.in.chance) {                      /* its chance (#75): as a step's */
            static char ct[2][16];
            const int cv = tc ? pats.tcond[tc - 1] : 0;
            ct[i][0] = 0;
            cond_text(cv, ct[i]);
            if (c) {
                kv(&k[i * 2 + 1], "CHANCE", ct[i], cv, COND_END - 1);
                k[i * 2 + 1].lst = 1;
            } else
                kv0(&k[i * 2 + 1], "CHANCE", "-");
        } else if (c) {
            const int vn = sc_is_skip(c) ? (int)SK_MODE(v) * 10 + (int)SK_N(v) : v;
            const int vm = sc_is_skip(c) ? 29 : c == SC_JUMP ? JUMP_LAST : 9;
            kv(&k[i * 2 + 1], "VALUE", comp_val_text(c, v, t), vn, vm);
            k[i * 2 + 1].lst = 1;                /* (a named value of the trick's: a choice) */
        } else
            kv0(&k[i * 2 + 1], "VALUE", "-");
    }
}
/* the lock editor: a step held + EDIT / ENV / FX / LFO: that page's four, with the lock's value ("-": none) */
static void lock_knobs(knob_t *k)
{
    int trk = sel_trk(), pg = ui.in.edpg - 1, step = step_shown(ed_ref());   /* (lock pages are the track's own) */
    for (int i = 0; i < 4; i++) {
        int p = tp_page_param(pg, i, trk), ln;
        const int gate = (pg == P_INSERT2 && i < 2 && slot_ef(pg) == EF_GATE) ||
                         (pg == P_CHARACTER && i < 3 && slot_ef(pg) > EF_SAMPLER);   /* (the gate's pattern and rate,
                                                  * and Insert 1's knobs while it holds an effect past the character's
                                                  * seven: named as the slot page names them -- Insert 2's bytes are
                                                  * plain numbers to synth.c's INS_P, Insert 1's first two the
                                                  * character's amount and tone) */
        if (p < 0)
            continue;
        if (pl_lock_page()) {                        /* (Players: the knobs as the step's player names them) */
            uint8_t pp[NTP];
            memcpy(pp, proj.trk[trk].par, NTP);
            pp[TP_PLAYER] = (uint8_t)pl_type(trk);
            ln = lfind(trk, cur_pat(trk), p, step);
            kpar_val(&k[i], pp, p, ln < 0 || pats.lane[ln].val[LV(step)] == LOCK_NONE ? pp[p] : pats.lane[ln].val[LV(step)]);
            if (k[i].name && (ln < 0 || pats.lane[ln].val[LV(step)] == LOCK_NONE))
                kv0(&k[i], k[i].name, "-");       /* (no lock: the lane is empty) */
            continue;
        }
        ktp(&k[i], trk, p);
        if (gate)
            slot_knob_v(&k[i], pg, SL_K1 + i, proj.trk[trk].par[p]);
        if (!k[i].name)
            continue;
        ln = lfind(trk, cur_pat(trk), p, step);
        if (ln < 0 || pats.lane[ln].val[LV(step)] == LOCK_NONE) {
            kv0(&k[i], k[i].name, "-");          /* (no lock: the lane is empty) */
            continue;
        }
        if (p == TP_LX && lfo_aims(proj.trk[trk].par)) {   /* (the target: its module's lock too) */
            const int ld = lfind(trk, cur_pat(trk), TP_LDEST, step);
            if (ld >= 0 && pats.lane[ld].val[LV(step)] != LOCK_NONE) {
                uint8_t pp[NTP];
                memcpy(pp, proj.trk[trk].par, NTP);
                pp[TP_LDEST] = pats.lane[ld].val[LV(step)];
                kpar_val(&k[i], pp, p, pats.lane[ln].val[LV(step)]);
                continue;
            }
        }
        if (gate) {
            slot_knob_v(&k[i], pg, SL_K1 + i, pats.lane[ln].val[LV(step)]);
            continue;
        }
        ktp_val(&k[i], trk, p, pats.lane[ln].val[LV(step)]);
        if (s_eq(k[i].val, "-")) {               /* the stored mode makes the knob inert (tp_info_par's dashes) and this
                                                   * page's "-" is "no lock", so the lock's value is named from the
                                                   * knob's plain list (tp_info: the names the mode it plays gives it)
                                                   * behind `*`, a mark no value starts with (the faces are ASCII
                                                   * 32..126, so no `·`, and a `.` would read as a decimal point on
                                                   * duty's "75%"), drawn in K_REC as a lock is. The byte acts again
                                                   * under its mode, which is why it is shown and not dropped */
            char t[24];
            const tp_info_t *pn = tp_info(p, proj.trk[trk].par[TP_ENGINE]);
            int v = pats.lane[ln].val[LV(step)];
            char *e = bpe_cat(t, S_LIT_13);
            if (pn->kind == PK_NAMES && pn->names && v >= pn->lo && v <= pn->hi)
                s_cat(e, pn->names[v - pn->lo]);
            else
                num_i(v, e);
            kv0(&k[i], k[i].name, t);
        }
    }
}
/* an FX track's effect: the project's own two bytes (TP_ENGINE the catalog's id, TP_FXMODE the reverb's mode), read
 * as the slot page reads it -- they are the send's only identity, and fx.h's pick is the kernels', made inside the slot
 * (efx.c efx_slot_set, the runner). How the screen names it: "drive", or "reverb PSX hall" */
static int fx_ef_of(int trk) { return slot_ef(fx_pg(trk)); }
static const char *fx_label(int trk)
{
    static char t[24];
    const int ef = fx_ef_of(trk);
    if (ef != EF_REVERB)
        return EFX[ef].name;
    s_cat(bpe_cat(s_cat(t, EFX[EF_REVERB].name), S_LIT), RV_NAME[efx_mode_run(proj.trk[trk].par[TP_FXMODE])]);
    return t;
}
/* an effect's four knobs, 00..99; the delay's time as a note ("1/8D", or what the line plays: "1/4 as 1/8") and its
 * fine in % */
static char *dl_name(char *o, int d, int h)
{
    o = num_s((uint32_t)DIV_NOTE[d] << h, bpe_cat(o, S_1));
    if (DIV_MARK[d])
        *o++ = DIV_MARK[d], *o = 0;
    return o;
}
/* a catalog knob's value as a slot page prints it: efx.h's EK_* kinds -- a plain number 00..99, a percentage, the
 * bipolar about 64, an LFO's rate as the synth's LFO speed prints (PK_HZ_SYNC: a division, or Hz), one of a list by its
 * name (efx_list_name). The character's own rows print as the tree's character always has (a low-pass's Hz, the ring's
 * ratio: tp_text_par, with the type its par carries). A division (the delay's time, the gate's rate) never comes here:
 * slot_knob_v names its note itself (dl_name) */
static void slot_text(int ef, int k, int v, char *num, char *unit)
{
    unit[0] = 0;
    if (ef <= EF_SAMPLER) {                            /* (the character's seven, off among them) */
        uint8_t cp[NTP] = {0};                         /* (whole: tp_info_par reads the player and the LFO type too) */
        cp[TP_CTYPE] = (uint8_t)ef;
        tp_text_par(k == 0 ? TP_CAMT : TP_CTONE, v, cp, num, unit);
        return;
    }
    switch (ef >= 0 && ef < NEF && k >= 0 && k < 3 ? EFX[ef].kind[k] : EK_NN) {
    case EK_PCT:
        num_i((v * 100 + 63) / 127, num);
        bpe_cat(unit, S_LIT_12);
        break;
    case EK_BIP:
        if (v - 64 > 0)
            num_i(v - 64, bpe_cat(num, S_LIT_5));
        else
            num_i(v - 64, num);
        break;
    case EK_SYNC:                                      /* (the LFO's speed's own text: tp_text's PK_HZ_SYNC) */
        tp_text(TP_LSPEED, v, EG_HYBRID, num, unit);
        break;
    case EK_LIST:
        s_cat(num, efx_list_name(ef, k, v));
        break;
    default: {                                         /* (00..99, as the effect pages have printed them) */
        int d = (v * 100 + 64) / 128;
        char *e = num_i(d / 10, num);
        num_i(d % 10, e);
        break;
    }
    }
}
/* a slot page's four knobs: the effect's three as the catalog names them (the plate's second is "motion", the SPU
 * modes' and lush's "decay": efx.h efx_knob_word), the fourth its mix -- a send's the return, which is the level it
 * comes back at -- and the delay's time as what the line plays ("1/4 as 1/8": too long for the run it holds). A knob a
 * lock holds shows the lock's value, as every other page's do. slot_knob_v: the page's j (SL_K1 .. SL_K3, SL_MIX, an
 * extra SL_X1 .. SL_X4, as its SEL row says it) at the value v; no name where the place has no such knob (MOD's
 * mod_knob_v asks it for Master FX's and a slot's targets, spec S11) */
static void slot_knob_v(knob_t *k, int pg, int j, int v)
{
    const int ef = slot_ef(pg), mode = slot_mode(pg), i = j - SL_K1;
    char t[24], num[16], unit[6], *e;
    const char *w;
    if (j == SL_MIX) {                                 /* the mix (a send's: its return, a level) */
        bpe_cat(num_i((v * 100 + 63) / 127, num), S_LIT_12);
        kv(k, pg == P_FX1 || pg == P_FX2 ? "return" : "mix", num, v, 127);
        return;
    }
    if (j >= SL_X1 && j <= SL_X4) {                    /* an extra: its word, its share (the reverb's type: its name) */
        w = efx_knob_word(ef, mode, 3 + j - SL_X1);
        if (!w || s_eq(w, "-"))
            return;
        if (j == SL_X1 && ef == EF_REVERB) {
            kv(k, w, RV_NAME[efx_mode_run(v)], efx_mode_run(v), NRV - 1);
            k->lst = 1;
            return;
        }
        if (efx_extra_name(ef, j - SL_X1, v)) {      /* (a named extra, the phaser's STYLE and SYNC: as the type) */
            const int x = j - SL_X1, top = efx_extra_top(ef, x);
            kv(k, w, efx_extra_name(ef, x, v), clampi(v, 0, top), top);
            k->lst = 1;
            return;
        }
        bpe_cat(num_i((v * 100 + 63) / 127, num), S_LIT_12);
        kv(k, short_name(w), num, v, 127);
        return;
    }
    if (j < SL_K1 || j > SL_K3)
        return;
    w = efx_knob_word(ef, mode, i);
    if (ef == EF_OFF && i < 2)                         /* (off: the place's own first two are still the character's --
                                                        * an amount and a tone set before a type is chosen) */
        w = i == 0 ? "amount" : "tone";
    if (!w || s_eq(w, "-"))
        return;                                        /* (no such knob: empty, as the catalog has it) */
    if (EFX[ef].kind[i] == EK_DIV) {                   /* a division (the delay's time, the gate's rate): a note -- and
                                                        * the delay's time what its line plays, which reads its X1 as
                                                        * its fine (the gate's X1 is its vary: no " as") */
        int d = fx_delay_div(v), h = ef == EF_DELAY ? fx_delay_halves(v, slot_get(pg, SL_X1), seq_tempo(&seq)) : 0;
        e = dl_name(t, d, 0);
        if (h)
            dl_name(bpe_cat(e, S_AS), d, h);
        kv(k, short_name(w), t, d, FX_DL_N - 1);
        k->lst = 1;                                    /* (the delay's divisions) */
        return;
    }
    if (ef == EF_DELAY && i == 1 && v >= 127) {        /* repeats at the top: held (fx_delay_fb 1; upstream's slot_knobs) */
        kv(k, short_name(w), "hold", 127, 127);
        return;
    }
    slot_text(ef, i, v, num, unit);
    e = s_cat(t, num);
    if (unit[0])
        s_cat(unit[0] != '%' ? bpe_cat(e, S_LIT) : e, unit);
    if (EFX[ef].kind[i] == EK_LIST) {                  /* (juno's modes, the gate's patterns: a choice) */
        const int top = ef == EF_JUNO && i == 0 ? 2 : ef == EF_GATE && i == 0 ? EFX_NGATE - 1 : 127;
        kv(k, short_name(w), t, clampi(v, 0, top), top);
        k->lst = 1;
        return;
    }
    kv(k, short_name(w), t, v, 127);
}
static void slot_knobs(knob_t *k, int pg)
{
    const int ef = slot_ef(pg), trk = slot_trk(pg);
    for (int i = 0; i < 4; i++) {
        int j = i == 3 ? SL_MIX : SL_K1 + i, id = slot_id(pg, ef, j), lv;
        slot_knob_v(&k[i], pg, j, slot_get(pg, j));
        lv = trk >= 0 && id >= 0 ? engine_live(trk, id) : -1;
        if (lv >= 0 && k[i].max > 0)                   /* (a lock's value: a dot; the delay's time a list's, none) */
            k[i].live = clampi(lv, 0, 127);
        if (id >= 0 && mv.of == trk && k[i].max > 0 && (id == mv.lp || id == mv.gp)) {   /* MOD VIEW: the track's LFO
                                                  * (or the shared one) on an insert's knob, a tick where it has it now
                                                  * (LOOM cb4b5740: the voice's controls reach every insert knob) */
            const int m = f_floor((id == mv.lp ? mv.loff : 0.0f) + (id == mv.gp ? mv.goff : 0.0f) + 0.5f);
            k[i].mod = 1 + clampi(m + (k[i].live >= 0 ? k[i].live : k[i].num), 0, k[i].max);
        }
    }
}
static void slot_knobs_pg(knob_t *k) { slot_knobs(k, ui.page); }   /* (a slot page's four: ui.c PAGES) */
static void aux_engine_knobs(knob_t *k, int trk)
{
    static const struct { const char *const *tab; uint8_t p, n, mask; } BK[4] = {
        {NOTE_NAME, TP_E2, 12, 0xFFu}, {BS_NAME, TP_E3, NBS, 0xFFu},
        {LINK_NAME, TP_E4, 9, 0xFFu},  {ONOFF, TP_BSNAP, 2, 1u},
    };
    const uint8_t *par = proj.trk[trk].par;
    if (trk == AUX_BRAIN) {
        for (int i = 0; i < 4; i++)
            kname(&k[i], BRAIN_KNOB[i], BK[i].tab, par[BK[i].p] & BK[i].mask, BK[i].n);
    } else if (trk == AUX_WEAVE) {
        kname(&k[0], "latch", ONOFF, par[TP_E1], 2);
    } else {
        slot_knobs(k, fx_pg(trk));                   /* (an effect track's Engine page: its slot's four) */
    }
}
/* playing, another pattern cued for the track: it comes at the bar */
static int pat_cued(int trk) { return playing() && seq.pcue[trk] < NPATT && seq.pcue[trk] != cur_pat(trk); }
/* a track's pattern on a knob; cued: "1>2" until the bar, under its own name */
static void k_pat(knob_t *k, int trk, const char *name, const char *cued)
{
    if (pat_cued(trk)) {
        char c[8], *ce = num_s((uint32_t)cur_pat(trk) + 1u, c);
        *ce++ = '>';
        num_s((uint32_t)seq.pcue[trk] + 1u, ce);
        kv(k, cued, c, seq.pcue[trk] + 1, NPATT);
    } else if (pat_none(trk))
        kv(k, name, "-", 0, NPATT);              /* (no pattern: the track stopped) */
    else
        kn(k, name, cur_pat(trk) + 1, NPATT);
    k->lst = 1;                                      /* (a pattern picked, not an amount) */
}
/* the MOD page's knobs: KNOB 1 the scene's MOD pattern ("-" none), 2 its length, 3 its scale, 4 the lane's value on
 * the step last tapped; a step held: KNOB 4 the lane's value there ("-" none) */
static void mod_knobs(knob_t *k)
{
    const int pt = mod_pat_now(), sm = pats.scene_mod[cur_scene()], l = mod_lane_now();
    const modpat_t *mp = &pats.mod[pt];
    if (ui.in.held) {
        if (l >= 0) {
            const lane_t *L = &pats.lane[l];
            const int tg = lane_mod_tgt(L), v = mval(l, step_shown(ui.in.held_first));
            mod_knob_v(&k[3], tg, L->param, v == LOCK_NONE ? mod_val(tg, L->param) : v);
            if (v == LOCK_NONE)
                kv0(&k[3], k[3].name, "-");
        }
        return;
    }
    {
        static char pn[6];
        pn[0] = 0;
        num_s((uint32_t)pt + 1u, bpe_cat(pn, S_P_2));
        kv(&k[0], "PATTERN", sm ? pn : "-", sm, NPATT);
        k[0].lst = 1;
    }
    if (!sm)                                         /* (none: KNOB 1 alone) */
        return;
    kn(&k[1], "PAT LEN", md_len(mp), MOD_STEPS);
    kname(&k[2], "SCALE", TS_NAME, mp->scale, NTS);
    if (l >= 0 && !(seq.rec && playing())) {         /* KNOB 4 sets the lane's value on the step last tapped ("-" none
                                                      * there; "STEP -": none tapped) */
        static char sn[10];
        const lane_t *L = &pats.lane[l];
        const int tg = lane_mod_tgt(L), st = mod_tap_step(l), v = st < 0 ? LOCK_NONE : mval(l, st);
        mod_knob_v(&k[3], tg, L->param, v == LOCK_NONE ? mod_val(tg, L->param) : v);
        sn[0] = 0;
        if (st < 0)
            bpe_cat(sn, S_STEP_3);
        else
            num_s((uint32_t)st + 1u, bpe_cat(sn, S_STEP_4));
        k[3].name = sn;
        if (v == LOCK_NONE)
            kv0(&k[3], sn, "-");
    } else if (l >= 0) {                             /* REC while playing: the target's own, written as it turns */
        const lane_t *L = &pats.lane[l];
        const int tg = lane_mod_tgt(L);
        mod_knob_v(&k[3], tg, L->param, mod_val(tg, L->param));
        if (mod_view())                              /* MOD VIEW: the value playing, the knob's own a tick */
            kmod(&k[3], tg, L->param);
        else if (tg != MODT_MST && k[3].max > 0) {   /* the MOD lane's value now: a dot on its bar */
            int lv = engine_live(tg, L->param);
            if (lv >= 0)
                k[3].live = clampi(lv - mod_lo(tg, L->param), 0, k[3].max);
        }
    }
}
/* a page's own parts, side by side (ui.c PAGES); a null part: the shared code (the sound pages': tp_page_param). (ours,
 * ui_page_t: pattern.h's page_t is a pattern's 64 steps) */
typedef struct {
    void (*knobs)(knob_t *k);                        /* what its four knobs show */
    void (*knob)(int k, int32_t e);                  /* a knob turned (e accelerated) */
    void (*preset)(int d);                           /* PRESETS turned one on (1) or back (-1) */
} ui_page_t;
static const ui_page_t PAGES[NPAGES];
static void page_knobs(knob_t *k)
{
    int trk = sel_trk(), p = ui.page;
    const tpat_t *tp = tpat(trk);
    memset(k, 0, 4 * sizeof k[0]);
    for (int i = 0; i < 4; i++)
        k[i].live = -1;
    if (rec_settings()) {                            /* REC held: the record settings */
        static const char *const CIN[NCIN] = {"off", "1 bar", "2 bars", "first note"};
        static const char *const MODE[NRECMODE] = {"auto", "overdub", "replace", "extend"};
        kname(&k[0], "CLICK", METRO_NAME, METRO_POS[proj.metronome < SEQ_NMETRO ? proj.metronome : SEQ_METRO_REC], SEQ_NMETRO);
        kname(&k[1], "COUNT", CIN, count_in(), NCIN);
        if (is_seqt(trk))
            kn(&k[2], "QUANT", tp->quant, 100);
        kname(&k[3], "MODE", MODE, rec_mode(), NRECMODE);
        return;
    }
    if (ui.in.edpg) {
        lock_knobs(k);
        return;
    }
    if (ui.in.ed == ED_TRICK) {
        comp_knobs(k);
        return;
    }
    if (step_held()) {
        step_knobs(k);
        return;
    }
    if (trk == AUX_BRAIN && p == P_SUB) {            /* the Follow page: the track whose notes set the chords */
        kname(&k[0], "FOLLOW", LINK_NAME, proj.trk[AUX_BRAIN].par[TP_E1] % 9u, 9);
        return;
    }
    if (PAGES[p].knobs)                              /* a page with its own (ui.c; then MOD VIEW's, below) */
        PAGES[p].knobs(k);
    else if (p == P_ENGINE && is_aux(trk))
        aux_engine_knobs(k, trk);
    else if (p == P_PLAY && is_fx(trk)) {
        const uint8_t *par = proj.trk[trk].par;
        for (int i = 0; i < 4; i++) {
            int param = tp_page_param(p, i, trk);
            if (param >= 0)
                kn(&k[i], FX_P2_NAME[i], par[param], 127);
        }
    } else {
        int source = p == P_SENDS ? inst_trk() : trk;
        if (!is_aux(source) || p == P_MIX)
            for (int i = 0; i < 4; i++)
                ktp(&k[i], source, tp_page_param(p, i, source));
        if (p == P_SENDS) {
            k[0].name = "fx I";
            k[1].name = "fx II";
        } else if (p == P_MIX && !is_aux(trk)) {
            k[0].name = "FX I";
            k[1].name = "FX II";
        } else if (p == P_PLAY2 && grp_knob(trk)) {   /* KNOB 1: the track's group (trk_drums) */
            kv(&k[0], "GROUP", trk_drums(trk) ? "drums" : "melodic", trk_drums(trk), 1);
            k[0].lst = 1;
        } else if (p == P_PLAYERS3 && pl_type(trk) == PL_ARP) {   /* KNOB 2: the arp's keys (arp_chords) */
            kv(&k[1], "KEYS", arp_chords(trk) ? "chords" : "notes", arp_chords(trk), 1);
            k[1].lst = 1;
        }
        else if (p == P_PLAYERS && pl_type(trk) == PL_STRUM && proj.trk[trk].par[TP_P3] == CH_HELD) {   /* KNOB 4, chord,
                                                      * on held: the held chord's name ("m9"), or how many notes it has
                                                      * (drawn.pl: the frame's copy of the player) */
            const pl_drawn_t *pl = &drawn.pl;
            const int nc = pl->nchord < SN * 2 ? pl->nchord : SN * 2;
            const char *nm = nc ? chord_shape_name(pl->chord, nc) : 0;
            static char hn[12];
            hn[0] = 0;
            if (nm)
                s_cat(hn, nm);
            else if (nc)
                bpe_cat(num_s((uint32_t)nc, hn), S_NOTES_2);
            else
                bpe_cat(hn, S_HELD);
            kv(&k[3], "chord", hn, CH_HELD, NCHORD - 1);
        }
    }
    if (drawn.mod_own && mod_view())             /* MOD VIEW: a knob a MOD lane holds shows the value playing */
        for (int i = 0, tg; i < 4; i++) {
            int q = knob_target(i, &tg);
            if (q >= 0)
                kmod(&k[i], tg, q);
        }
}
/* a knob in large type (72 px): its name in lower case at 18 px (two words too wide: a line each at 15; one word too
 * wide: 15), its value at 31 (a number with a unit: the unit at 15 after it; a word too wide: 23, then two lines, then
 * 18), the bar at the foot */
#define KL_LW 55                                     /* large type: a knob's label (with 2 px to spare), its value */
#define KL_VW 50                                     /* (no separators: the knobs 58 px apart, the gaps between them) */
static void knob_tick(const knob_t *k, int32_t x, int32_t w, int32_t y)   /* MOD VIEW's tick across a knob's bar (x, w
                                                                         * wide): 2 px wide, 9 tall, where an LFO has it */
{
    if (!k->mod)
        return;
    x += w * (k->mod - 1) / k->max;
    ui_r(x - 1, y, 4, HRC(11, 0, CK_PANEL));
    ui_r(x, y + 1, 2, HRC(9, 0, CK_TEXT));
}
#define KNOB_PILLS 5                                 /* a list of this many options or fewer: a pill each; 6 and more: a thumb */
#define KNOB_THUMB 10                                /* the thumb's width */
/* a knob's bar (x, w wide, at y): a list's position or an amount's share from the left (ctr: from the centre) */
static void knob_bar(const knob_t *k, int32_t x, int32_t w, int32_t y, int hot)
{
    const uint16_t c = hot ? K_SEL : k->glb ? theme->aux : K_NOW;
    if (k->max <= 0)
        return;
    const int32_t bw = w * clampi(k->num, 0, k->max) / k->max;
    if (k->lst) {                                    /* a list's knob: where it is in its options (#106) */
        const int n = k->max + 1, at = clampi(k->num, 0, k->max);
        if (n <= KNOB_PILLS)                         /* a pill for each option, this one lit (as the page dots) */
            for (int i = 0; i < n; i++) {
                const int32_t x0 = x + i * (w + 2) / n, x1 = x + (i + 1) * (w + 2) / n - 2;
                cv_round(x0, y, x1 - x0, 6, 3, i == at ? c : K_LINE);
            }
        else {                                       /* more: a thumb along a thin track, as a scroll bar's */
            ui_r(x, y + 2, w, HRC(2, 0, CK_LINE));
            cv_round(x + (w - KNOB_THUMB) * at / k->max, y, KNOB_THUMB, 6, 3, c);
        }
    } else {                                         /* an amount: the bar, filled to it */
        ui_r(x, y, w, HRC(6, 3, CK_LINE));
        if (k->ctr) {                                /* (the centre: half the knob's travel) */
            const int32_t m = x + w / 2, at = x + bw;
            if (at < m - 3)
                cv_round(at, y, m - at, 6, 3, c);
            else if (at > m + 3)
                cv_round(m, y, at - m, 6, 3, c);
            else
                cv_round(m - 3, y, 6, 6, 3, c);
        } else if (bw > 0)
            cv_round(x, y, bw < 6 ? 6 : bw, 6, 3, c);
    }
}
static void knob_large(int32_t cx, const knob_t *k, int hot, uint16_t vc)
{
    char nm[24], a[24];
    const char *v = k->val;
    uint32_t i, sp;
    int32_t w;
    for (i = 0; k->name[i] && i < sizeof nm - 1u; i++)
        nm[i] = (char)(k->name[i] >= 'A' && k->name[i] <= 'Z' ? k->name[i] + 32 : k->name[i]);
    nm[i] = 0;
    if (i > 2 && nm[i - 1] == '%' && nm[i - 2] == ' ' && text_w(&FONT_XS, nm) > KL_LW - 2)
        nm[i - 2] = 0;                               /* ("new beat": the value says the %) */
    if (text_w(&FONT_XS, nm) > KL_LW - 2 && s_len(nm) > 4) {   /* a few pixels too wide: the letters 1 px closer */
        loom_track = 1;
        if (text_w(&FONT_XS, nm) > KL_LW - 2)
            loom_track = 0;
    }
    if (text_w(&FONT_XS, nm) <= KL_LW - 2) {
        text_c(cx, cap_y(1, 22, &FONT_XS), &FONT_XS, nm, hot ? K_TEXT : K_DIM);
        loom_track = 0;
    }
    else if (nm[sp = (uint32_t)s_find_sp(nm)]) {
        nm[sp] = 0;
        text_c(cx, 0, &LFONT_S, nm, hot ? K_TEXT : K_DIM);
        text_c(cx, 12, &LFONT_S, nm + sp + 1, hot ? K_TEXT : K_DIM);
    } else
        text_fit(cx - (text_w(&LFONT_S, nm) < KL_LW ? text_w(&LFONT_S, nm) : KL_LW) / 2, cap_y(1, 22, &LFONT_S), &LFONT_S,
                 nm, KL_LW, hot ? K_TEXT : K_DIM);
    sp = (uint32_t)s_find_sp(v);
    for (i = 0; i < sp && i < sizeof a - 1u; i++)
        a[i] = v[i];
    a[i] = 0;
    if (text_w(&FONT_M, v) <= KL_VW)
        text_c(cx, cap_y(26, 34, &FONT_M), &FONT_M, v, vc);
    else if (v[sp] && v[sp + 1] >= 'A' && s_len(v + sp + 1) <= 3 && (a[0] <= '9' || a[0] == '-' || a[0] == '+') &&
             text_w(&FONT_M, a) + 2 + text_w(&LFONT_XS, v + sp + 1) - (int32_t)s_len(a) + 1 <= KL_VW) {
        /* a number and its unit (331 ms, 2.9 kHz: three letters at most): the number at 31 with the unit at 15, or
         * at 23 with the unit at 12 */
        int big = text_w(&FONT_M, a) + 3 + text_w(&LFONT_S, v + sp + 1) <= KL_VW;
        const felucca_font_t *f = &FONT_M, *u = big ? &LFONT_S : &LFONT_XS;
        int32_t x, y = cap_y(26, 34, f), gap = big ? 3 : 2;
        if (!big && text_w(f, a) + gap + text_w(u, v + sp + 1) > KL_VW)
            loom_track = 1;                          /* (a pixel or two over: the digits 1 px closer) */
        w = text_w(f, a) + gap + text_w(u, v + sp + 1);
        x = cv_text(cx - w / 2, y, f, a, vc) + gap;
        loom_track = 0;
        cv_text(x, y + f->h - u->h - (big ? 3 : 2), u, v + sp + 1, K_DIM);
    }
    else if (v[sp]) {                                /* two words: two lines */
        text_fit(cx - (text_w(&FONT_XS, a) < KL_VW ? text_w(&FONT_XS, a) : KL_VW) / 2, 25, &FONT_XS, a, KL_VW, vc);
        text_fit(cx - (text_w(&FONT_XS, v + sp + 1) < KL_VW ? text_w(&FONT_XS, v + sp + 1) : KL_VW) / 2, 42, &FONT_XS,
                 v + sp + 1, KL_VW, vc);
    } else if (text_w(&FONT_XS, v) <= KL_VW)
        text_c(cx, cap_y(26, 34, &FONT_XS), &FONT_XS, v, vc);
    else {                                           /* (15 px; a pixel or two over: the letters 1 px closer) */
        loom_track = text_w(&LFONT_S, v) > KL_VW;
        text_fit(cx - (text_w(&LFONT_S, v) < KL_VW ? text_w(&LFONT_S, v) : KL_VW) / 2, cap_y(26, 34, &LFONT_S), &LFONT_S,
                 v, KL_VW, vc);
        loom_track = 0;
    }
    if (k->max > 0) {
        knob_bar(k, cx - 24, 48, 61, hot);      /* (1 px up from the hints: 62 sat on them; 60 met a two-line value's second line) */
        if (k->live >= 0) {
            int32_t lx = cx - 24 + 42 * k->live / k->max;
            ui_r(lx - 1, 59, 8, HRC(10, 4, CK_BG));
            ui_r(lx, 60, 6, HRC(8, 3, CK_REC));
        }
        knob_tick(k, cx - 24, 46, 58);               /* (over the dot's edge where they meet: a lock and an LFO can
                                                      * both show, upstream's order) */
    }
}
static void draw_knobs(void)
{
    knob_t k[4];
    uint32_t h = hash_u(2166136261u, ui.page | (uint32_t)ui.touched << 8), i;
    int now_touch = plat_ms() < ui.touch_until;
    page_knobs(k);
    for (i = 0; i < 4; i++) {
        h = hash_s(h, k[i].val);
        h = hash_s(h, k[i].name);
        h = hash_u(h, (uint32_t)k[i].num << 8 | (uint32_t)(k[i].name != 0) | (uint32_t)(k[i].live + 1) << 20);
        if (k[i].mod)
            h = hash_u(h, (uint32_t)k[i].mod);
    }
    h = hash_u(h, (uint32_t)now_touch | (uint32_t)ui.in.edpg << 1);
    if (h == ui.sig[2])
        return;
    ui.sig[2] = h;
    cv_begin(240, KNB_H, K_BG);
    if (!(k[0].name || k[1].name || k[2].name || k[3].name)) {
        cv_blit(0, KNB_Y);
        return;
    }
    ui_r(4, 0, 232, HRC(KNB_H - 2, 6, CK_PANEL));
    for (i = 0; i < 4; i++) {
        int32_t x = (int32_t)i * 60, cx = LARGE ? 33 + (int32_t)i * 58 : x + 30, nw;   /* (large: 58 apart in the panel) */
        int hot = now_touch && ui.touched == (int)i, lock = ui.in.edpg && !s_eq(k[i].val, "-");
        uint16_t vc = hot ? K_SEL : lock ? K_REC : K_TEXT;
        if (i && !LARGE)                             /* (large type: the gaps alone) */
            ui_r(x, 10, 1, HRC(KNB_H - 22, 0, CK_LINE));
        if (!k[i].name)
            continue;
        if (LARGE) {
            knob_large(cx, &k[i], hot, vc);
            continue;
        }
        if (vc == K_REC)                             /* a lock's value: red is read on the ground, not on the panel */
            ui_r(cx - 27, 14, 54, HRC(23, 4, CK_BG));
        nw = text_w(&FONT_XS, k[i].name);
        if (nw > 46)
            nw = 46;
        text_fit(cx - nw / 2, -1, &FONT_XS, k[i].name, 46, hot ? K_TEXT : K_DIM);   /* (1 px up: "target" clear of a
                                                  * two-line value's first; LOOM d5df7f17) */
        if (upper_only(k[i].val) && text_w(&FONT_M, k[i].val) <= 48)   /* (48 px: clear of the panel's sides) */
            text_c(cx, cap_y(12, 28, &FONT_M), &FONT_M, k[i].val, vc);
        else if (text_w(&FONT_B, k[i].val) <= 48)
            text_c(cx, cap_y(12, 28, &FONT_B), &FONT_B, k[i].val, vc);
        else if (text_w(&FONT_XS, k[i].val) <= 48)
            text_c(cx, cap_y(12, 28, &FONT_XS), &FONT_XS, k[i].val, vc);
        else if (k[i].val[s_find_sp(k[i].val)]) {   /* two words: two lines ("ramp" / "down") */
            char a[24];
            const char *sp = k[i].val + s_find_sp(k[i].val);
            uint32_t n = (uint32_t)(sp - k[i].val) < sizeof a - 1u ? (uint32_t)(sp - k[i].val) : sizeof a - 1u;
            for (uint32_t j = 0; j < n; j++)
                a[j] = k[i].val[j];
            a[n] = 0;
            text_fit(cx - (text_w(&FONT_XS, a) < 48 ? text_w(&FONT_XS, a) : 48) / 2, 12, &FONT_XS, a, 48, vc);
            text_fit(cx - (text_w(&FONT_XS, sp + 1) < 48 ? text_w(&FONT_XS, sp + 1) : 48) / 2, 24, &FONT_XS, sp + 1, 48, vc);
        } else
            text_fit(cx - 24, cap_y(12, 28, &FONT_XS), &FONT_XS, k[i].val, 48, vc);
        if (k[i].max > 0) {
            knob_bar(&k[i], cx - 22, 44, 39, hot);   /* (2 px up from the hints: 41 sat on them) */
            if (k[i].live >= 0) {                    /* a lock or a motion holds it now: where, a dot on the bar */
                int32_t lx = cx - 22 + 38 * k[i].live / k[i].max;
                ui_r(lx - 1, 37, 8, HRC(10, 4, CK_BG));
                ui_r(lx, 38, 6, HRC(8, 3, CK_REC));
            }
            knob_tick(&k[i], cx - 22, 42, 36);    /* an LFO moves it: where it is now, a tick across the bar */
        }
    }
    cv_blit(0, KNB_Y);
}
