/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' mod_lanes.c: the MOD track's lanes, their targets and values. A part of pages.c, which says the order. */

/* ---------------------------------------------------------- the MOD track --- */
/* its page (P_MOD) edits the scene's MOD pattern (a scene with none, "-": the one edited last, ui.mod_pat); ALGORITHM
 * picks one of its lanes (ui.mod_lane). A lane's target: a parameter of T1-T8, FX 1 or FX 2, or the master's
 * (MODT_MST: fx.h MS_*) (LOOM 0c03d2b) */
static int mod_pat_now(void)
{
    int m = pats.scene_mod[cur_scene()];
    return m ? (m - 1) % NPATT : ui.mod_pat % NPATT;
}
static int mod_none(void) { return !pats.scene_mod[cur_scene()]; }   /* the scene's MOD pattern "-": no lanes shown */
NAMES_H(LANE_SHAPE_NAME, NLS, "step", "ramp", "slow start", "slow end", "smooth");   /* (LS_*) */
static int mod_lanes_now(uint8_t *ix) { return mod_none() ? 0 : mod_lanes(pats.lane, mod_pat_now(), ix); }
/* the step KNOB 4 sets with none held: the one last tapped on the lane picked (-1: none, or the lane or the length
 * changed since) */
static int mod_tap_step(int l)
{
    const int st = ui.mod_tap - 1;
    return l >= 0 && ui.mod_tap && ui.mod_tap_l == l + 1 && st < md_len(&pats.mod[mod_pat_now()]) ? st : -1;
}
static int mod_lane_now(void)                        /* the lane picked: its pool index, -1 none */
{
    uint8_t ix[NMODL];
    int n = mod_lanes_now(ix);
    return n ? ix[ui.mod_lane < n ? ui.mod_lane : n - 1] : -1;
}
static int mod_val(int tgt, int p) { return tgt == MODT_MST ? proj.master[p % NMS] : proj.trk[tgt % NALLTRK].par[p % NTP]; }
/* what a lane's value turns through: an instrument's knob as the track has it now (a player's or an LFO's is the current
 * one's, where the load keeps the widest: project.c lock_range), an aux track's 0 to its knob's top, aux_top -- FX 1 and
 * FX 2 127 -- since tp_info_par takes an effect track's catalog id for an engine number, 17ad4874, ac7a318e. A value
 * past it stays as it is until it is turned */
static int mod_lo(int tgt, int p) { return tgt < NTRK ? tp_info_par(p, proj.trk[tgt].par)->lo : 0; }
static int mod_hi(int tgt, int p)
{
    return tgt == MODT_MST ? master_max(p) : tgt < NTRK ? tp_info_par(p, proj.trk[tgt].par)->hi : aux_top(tgt, p);
}
static void slot_knob_v(knob_t *k, int pg, int j, int v);
/* a slot's knob a lane can take (Insert 1, Insert 2, FX 1, FX 2): the slot page whose j it is (SL_K1 .. SL_K3,
 * SL_MIX, an extra), -2 a slot's it is but not one a lane takes, -1 no slot's. Upstream's tp_info_par names a slot's
 * knobs by its effect (slot_info); ours names them generically (synth.c INS_P) and takes an FX track's effect for an
 * engine, so the slot page's own words judge them here: a knob its effect names, not a list's (EK_LIST, upstream's
 * PK_NAMES), not the reverb's type nor a named extra (the phaser's STYLE and SYNC: efx_extra_name, spec §3), none while
 * the slot is off; the mix always. *j: the slot's j */
static int mod_slot_pg(int tgt, int p, int *j)
{
    static const uint8_t PG[2] = {P_CHARACTER, P_INSERT2};
    uint8_t keep = proj.trk_sel;
    int r = -1;
    proj.trk_sel = (uint8_t)tgt;                     /* (Insert 1 and 2 are the instrument picked's: slot_trk) */
    for (int q = 0; q < 2 && r < 0; q++) {
        const int pg = tgt == AUX_FX1 || tgt == AUX_FX2 ? (q ? -1 : fx_pg(tgt)) : PG[q];
        const int ef = pg < 0 ? EF_OFF : slot_ef(pg), mode = pg < 0 ? 0 : slot_mode(pg);
        for (int i = SL_K1; pg >= 0 && i < NSL && r < 0; i++) {
            const int x = i <= SL_K3 ? i - SL_K1 : 3 + i - SL_X1;
            const text_t w = i == SL_MIX ? T(mix) : efx_knob_word(ef, mode, x);
            if (slot_id(pg, ef, i) != p)
                continue;
            *j = i;
            r = i == SL_MIX || (ef != EF_OFF && w && txt0(w) != '-' && !(x < 3 && EFX[ef].kind[x] == EK_LIST) &&
                                !(i == SL_X1 && ef == EF_REVERB) && !(x >= 3 && efx_extra_named(ef, x - 3)))
                    ? pg : -2;
        }
    }
    proj.trk_sel = keep;
    return r;
}
/* the knob of FX track trk's page 2 that edits p (FX_P2), -1 none: a lane's target there is what the page edits */
static int fx_p2_knob(int trk, int p)
{
    for (int k = 0; k < 4; k++)
        if (tp_page_param(P_PLAY, k, trk) == p)
            return k;
    return -1;
}
/* a target a lane can take: a knob of a sound, an effect or the master, or an instrument track's player (not what picks
 * an engine, an effect, a type, a model, a channel, a route; not one nothing reads: spec §7, S10) */
static int mod_target_ok(int tgt, int p)
{
    const tp_info_t *in;
    int j, pg;
    if (tgt == MODT_MST)                             /* (and Master FX's named extras, the phaser's STYLE and SYNC, while
                                                      * its effect names them: as a slot's, mod_slot_pg) */
        return p >= 0 && p < NMS && p != MS_CTYPE && p != MS_PUMP_BY && p != MS_PUMP_ACC &&
               !((p == MS_CX2 || p == MS_CX3) && efx_extra_named(proj.master[MS_CTYPE], p - MS_CX1));
    if ((tgt < 0 || tgt >= NTRK) && tgt != AUX_FX1 && tgt != AUX_FX2)
        return 0;
    if (((p >= TP_PLAYER && p <= TP_AP4) || p == TP_RUP) && (tgt >= NTRK || is_drum(tgt)))
        return 0;                                    /* (the player and its settings: an instrument track's; the
                                                      * sequencer keeps them, seq.c s_pp) */
    if (p == TP_KNOTE && is_drum(tgt))
        return 0;                                    /* (a kit's first MIDI note: routing, read by no voice) */
    if (p < 0 || p >= NTP || p == TP_ENGINE || p == TP_CHAN || p == TP_BRAIN || p == TP_LTYPE ||
        p == TP_FTYPE || p == TP_CTYPE || p == TP_I2EF ||
        (tp_is_dkey(p) && ((p - TP_DRUM0) % DP_N == DP_MODEL || (p - TP_DRUM0) % DP_N == DP_FTYPE)))
        return 0;
    if (p == TP_BEND)                                /* read only by the Play page's words (tp_page_param's Play
                                                     * row; 61's S21) */
        return 0;
    if (p == TP_ME(0, ME_TGT) || p == TP_ME(1, ME_TGT))   /* a mod envelope's target: a choice, a ramp walks it (S10) */
        return 0;
    if (p >= TP_ME0 && p < TP_DFE0 && (tgt >= NTRK || is_drum(tgt) || is_midi(tgt)))   /* the mod envelopes run on a synth voice: a kit,
                                                      * a MIDI track and an effect track have none (S10) */
        return 0;
    if (p == TP_O2FINE)                              /* knit's, which this tree has not: nothing reads it */
        return 0;
    if (is_drum(tgt) && (p == TP_SEND1 || p == TP_SEND2 || (p >= TP_LTYPE && p <= TP_LX2)))
        return 0;                                    /* a kit: its sends are its keys' (61's K9), and its voices are
                                                     * drumline.c's, which name none of the voice LFO's bytes (synth.c
                                                     * reads them for its own voices; the kits read the shared LFO's,
                                                     * 61's B1) */
    if (is_drum(tgt) && (p == TP_PORTA || p == TP_VOLUME || (p >= TP_FA && p <= TP_FR) || p == TP_HPF))
        return 0;                                    /* a kit: the synth voice's glide, volume, filter envelope and low
                                                     * cut (synth.c's voices: P(s, v->trk, TP_PORTA), pf(.. TP_VOLUME),
                                                     * P(s, trk, TP_HPF)), no kit page's and no drumline.c byte */
    if (is_drum(tgt) && p >= TP_A && p <= TP_R)     /* a kit's own envelope (lag, attack, random, length): played as
                                                     * saved, on no page since its Filter Env page became the key's
                                                     * (upstream LOOM 3e210782) */
        return 0;
    if (!is_drum(tgt) && tp_dkey(p) >= 0)
        return 0;                                    /* a kit key's, on a track that is no kit: drumline.c's, no synth
                                                     * voice's */
    if (is_midi(tgt) && midi_knob(p) < 0)            /* a MIDI track: no sound (synth.c:2069-2076 skips it), its notes
                                                     * out from the project's bytes (seq.c:495-497): its eight CC
                                                     * knobs alone */
        return 0;
    if ((pg = mod_slot_pg(tgt, p, &j)) != -1)        /* a slot's knob, as its page names it */
        return pg >= 0;
    if (tgt == AUX_FX1 || tgt == AUX_FX2)            /* an FX track's own: what its page 2 edits (low cut, high cut,
                                                      * FX 1's feed; a delay's width is its slot's, above) */
        return fx_p2_knob(tgt, p) >= 0;
    in = tp_info_par(p, proj.trk[tgt].par);
    if ((p >= TP_PLAYER && p <= TP_P4) || (p >= TP_AP1 && p <= TP_AP4) || p == TP_RUP)
        return in && !NM_IS_NONE(in->name) && in->name != NM_BLANK;   /* (the player's: named values too, step by step
                                                      * as a lock; seq.c s_pp reads them: they were the project's bytes
                                                      * alone before LOOM 60b44919) */
    return in && !NM_IS_NONE(in->name) && in->name != NM_BLANK && in->kind != PK_NAMES;
}
/* a target's knob: its name and the value v as its page shows them */
static void mod_knob_v(knob_t *k, int tgt, int p, int v)
{
    if (tgt != MODT_MST) {
        int j, pg = mod_slot_pg(tgt, p, &j);
        if (pg >= 0) {                               /* a slot's: as its page says it */
            uint8_t keep = proj.trk_sel;
            proj.trk_sel = (uint8_t)tgt;
            slot_knob_v(k, pg, j, v);
            proj.trk_sel = keep;
        } else if (tgt == AUX_FX1 || tgt == AUX_FX2) {   /* an FX track's page 2 (draw's P_PLAY) */
            const int j2 = fx_p2_knob(tgt, p);
            if (j2 >= 0)
                kn(k, nm_at(FX_P2_NAME, j2), v, 127);
        } else
            ktp_val(k, tgt, p, v);
        return;
    }
    for (int j = 0; j < NSL; j++)
        if (MS_SLOT[j] == p && j != SL_EF && j != SL_MODE) {   /* Master FX's knobs: as its page says them */
            slot_knob_v(k, P_MASTER2, j, v);
            if (k->name)
                return;
        }
    if (mfilt_k(p) >= 0)
        mfilt_knob(k, p, v);
    else if (p == MS_PUMP) {
        char t[12];
        pump_text(v, t);
        kv(k, TXT(MS_NAME[p]), t, v, 127);
    } else
        kn(k, TXT(MS_NAME[p % NMS]), v, master_max(p));
}
/* its name: "T2 cutoff", "T1 hat decay", "FX 1 time", "master mix" (the knob's name: drum LP / HP, mix LP / HP
 * name the filter's side now; the lane's is the knob's: "master melodic"). MOD_NAME: room for any, 19 characters at the
 * longest ("T1 shaker mod decay") and the end; tests/host/mod_targets_test.py holds every name to it */
#define MOD_NAME 24
static void mod_tgt_name(int tgt, int p, char *t)
{
    knob_t k;
    char *e;
    memset(&k, 0, sizeof k);
    mod_knob_v(&k, tgt, p, tgt == MODT_MST && mfilt_k(p) >= 0 ? MS_FILT_OFF : mod_val(tgt, p));
    e = s_cat(s_cat(t, tgt == MODT_MST ? "master" : TRACK_NAME[tgt % NALLTRK]), S_LIT);
    if (tgt < NTRK && tp_dkey(p) >= 0)   /* a kit key's: which */
        e = s_cat(s_cat(e, TXT(DL_SOUND_NAME[tp_dkey(p)])), S_LIT);
    s_cat(e, k.name ? k.name : PLAIN("?"));
}
/* the pages a lane's target is picked from (the SEL list's ADD LANE): a track's sound pages (EDIT's, ENV's, Insert 1
 * and 2, Sends, LFO's), an FX track's two, the master's four; each with a knob a lane can take */
static int mod_page_param(int tgt, int pg, int k)
{
    uint8_t keep = proj.trk_sel;
    int p;
    if (tgt == MODT_MST)
        return pg == P_MASTER2 ? MS_SLOT[k == 3 ? SL_MIX : SL_K1 + k] : mst_m(pg, k);
    proj.trk_sel = (uint8_t)tgt;                     /* (the pages' knobs are the track picked's) */
    p = tp_page_param(pg, k, tgt);
    proj.trk_sel = keep;
    return p;
}
/* knob k of the page shown: its target (*tgt a track, MODT_MST the master) and parameter, -1 none (a list, a lock or
 * step editor, a page of no sound) */
static int knob_target(int k, int *tgt)
{
    int pg = ui.page, trk = sel_trk();
    if (lst.open || ui.in.edpg || ui.in.held || ui.in.ed == ED_TRICK || rec_settings() || k < 0 || k > 3)
        return -1;
    if (pg == P_MASTER || pg == P_MASTER2 || pg == P_MFILT || pg == P_MASTER3 || (pg == P_THROWS && k > 0)) {
        *tgt = MODT_MST;
        return mod_page_param(MODT_MST, pg, k);
    }
    if (pg == P_FX1 || pg == P_FX2)
        trk = pg == P_FX1 ? AUX_FX1 : AUX_FX2;
    *tgt = trk;
    return tp_page_param(pg, k, trk);
}
/* the MOD VIEW of a knob a MOD lane holds (mv_value): the value playing (its words, its bar), the knob's own a
 * tick on the bar */
static void kmod(knob_t *k, int tgt, int p)
{
    knob_t m;
    const int v = mv_value(tgt, p), own = k->num;
    if (v < 0 || k->max <= 0 || !k->name)
        return;
    memset(&m, 0, sizeof m);
    mod_knob_v(&m, tgt, p, v);                       /* (ours: a track's too, so a slot's knob and an FX track's page 2
                                                      * read as their pages say them, S28's mod_knob_v) */
    if (!m.name)
        return;
    memcpy(k->val, m.val, sizeof k->val);
    k->num = m.num;
    k->live = -1;
    k->mod = 1 + clampi(own, 0, k->max);
}
/* a track's values (or the master's: trk MODT_MST, NMS of them) with MOD VIEW's: the values the MOD lanes play on it
 * (the pictures': a filter's curve, a slot's picture at the value it sounds at) */
static const uint8_t *mod_shown(int trk, const uint8_t *par, uint8_t *buf, int n)
{
    int any = 0;
    if (!drawn.mod_own || !mod_view())
        return par;
    for (int i = 0; i < drawn.mod_n; i++) {
        const int tg = drawn.mod_tgt[i] >> 9, p = drawn.mod_tgt[i] & 511;
        const int v = i < NMODL ? mv_snap[i] : LOCK_NONE;
        if (!(drawn.mod_own >> i & 1u) || tg != trk || p >= n || v == LOCK_NONE)
            continue;
        if (!any)
            memcpy(buf, par, (size_t)n);
        any = 1;
        buf[p] = (uint8_t)v;
    }
    return any ? buf : par;
}
static int mod_pages(int tgt, uint8_t *out)
{
    static const uint8_t BT[5] = {B_EDIT, B_ENV, B_FX, B_LFO, B_ARP}, MP[4] = {P_MASTER, P_MASTER2, P_MFILT, P_MASTER3};
    uint8_t keep = proj.trk_sel, all[24];
    int n = 0, m = 0;
    if (tgt == MODT_MST)
        for (int i = 0; i < 4; i++)
            all[n++] = MP[i];
    else if (tgt == AUX_FX1 || tgt == AUX_FX2) {
        all[n++] = P_ENGINE;
        all[n++] = P_PLAY;
    } else {
        proj.trk_sel = (uint8_t)tgt;
        for (uint32_t b = 0; b < 5; b++)
            for (uint32_t g = 0; g < NPAGE_BTN; g++)
                if (PAGE_BTN[g].btn == BT[b] && PAGE_BTN[g].first != P_MOD)
                    for (int i = 0; i < group_n((int)g) && n < 24; i++) {
                        int pg = grp_page((int)g, i);
                        if (pg != P_FX1 && pg != P_FX2 && pg != P_THROWS)
                            all[n++] = (uint8_t)pg;
                    }
        proj.trk_sel = keep;
    }
    for (int i = 0; i < n; i++) {
        int any = 0;
        for (int k = 0; k < 4; k++)
            any |= mod_target_ok(tgt, mod_page_param(tgt, all[i], k));
        if (any)
            out[m++] = all[i];
    }
    return m;
}
static int mod_tgt_at(int i)                         /* a target's place in TRACK's choices: T1-T8, FX 1, FX 2, the
                                                      * master */
{
    i %= NTRK + 3;
    return i < NTRK ? i : i == NTRK ? AUX_FX1 : i == NTRK + 1 ? AUX_FX2 : MODT_MST;
}
static int mod_tgt_place(int tgt) { return tgt == MODT_MST ? NTRK + 2 : tgt == AUX_FX1 ? NTRK : tgt == AUX_FX2 ? NTRK + 1 : tgt; }
static int mod_pick_tgt(void) { return mod_tgt_at(ui.mpick_t); }   /* ADD LANE's track */
/* target (tgt, p)'s page (its place among mod_pages, *pg the page) and knob (0..3), -1 none of them shows it */
static int mod_locate(int tgt, int p, int *pi, int *pg)
{
    uint8_t pl[24];
    const int n = mod_pages(tgt, pl);
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 4; k++)
            if (mod_page_param(tgt, pl[i], k) == p) {
                *pi = i;
                *pg = pl[i];
                return k;
            }
    return -1;
}
/* ADD LANE's target as picked: its parameter, -1 none (*pg: its page) */
static int mod_pick_param(int *pg)
{
    uint8_t pl[24];
    int tgt = mod_pick_tgt(), n = mod_pages(tgt, pl), p;
    *pg = n ? pl[ui.mpick_p % n] : -1;
    if (!n)
        return -1;
    p = mod_page_param(tgt, *pg, ui.mpick_k & 3);
    return mod_target_ok(tgt, p) ? p : -1;
}
/* a length in steps, from quarter steps: "1/2", "1", "1 1/2", "8"; 0: the pattern's note length, "1/2 auto" */
static void quarters_text(int q, char *t)
{
    static const char Q[4][4] = {"", "1/4", "1/2", "3/4"};
    char *e = t;
    *t = 0;
    if (q >= 4) {
        e = num_s((uint32_t)q / 4u, t);
        if (q & 3)
            e = s_cat(e, S_LIT);
    }
    if (q & 3 || !q)
        s_cat(e, q ? Q[q & 3] : "0");
}
static void step_len_text(int len, char *t, int nlen)
{
    if (len) {
        quarters_text(step_len_q(len), t);
        return;
    }
    if (nlen == 25 || nlen == 50 || nlen == 75 || nlen == 100)
        quarters_text(nlen / 25, t);
    else
        s_cat(num_s((uint32_t)nlen, t), S_LIT_12);
    s_cat(t + s_len(t), S_AUTO);
}
static void cond_text(int c, char *t)
{
    if (!c)
        s_cat(t, S_ALWAYS);
    else if (c < COND_AB)
        s_cat(num_s((uint32_t)c, t), S_LIT_12);
    else if (c == COND_NFILL)
        s_cat(t, S_NOT_FILL);
    else if (c >= COND_FILL) {
        t = s_cat(t, c < COND_LAST ? S_FILL : S_LAST);
        if ((c - COND_FILL) & 3)
            s_cat(num_s(100u - 25u * (uint32_t)((c - COND_FILL) & 3), s_cat(t, S_LIT)), S_LIT_12);
    } else {
        int a, b;
        cond_ab(c - COND_AB, &a, &b);
        num_s((uint32_t)b, s_cat(num_s((uint32_t)a, t), S_LIT_3));
    }
}
static text_t comp_val_text(int comp, int v, char *t)   /* (its own text, or in t) */
{
    switch (comp) {
    case SC_VELOCITY: return nm_at(VEL_VAL, clampi(v, 0, 9));
    case SC_RAMP_UP: case SC_RAMP_DOWN: case SC_RANDOM: return TXT(RAMP_VAL_OFF[clampi(v, 0, 9)]);
    case SC_PORTAMENTO: return nm_at(PORTA_VAL, clampi(v, 0, 9));
    case SC_BEND: return TXT(BEND_VAL_OFF[clampi(v, 0, 9)]);
    case SC_TONALITY: return TXT(TON_VAL_OFF[clampi(v, 0, 9)]);
    case SC_JUMP:                                    /* "to 13", "to 49": a beat (0..3, then 10..69), or a move */
        if (v >= 4 && v <= 9)
            return TXT(JUMP_MOVE_OFF[v - 4]);
        num_s((uint32_t)(v < 4 ? v * 4 : (clampi(v, 10, JUMP_LAST) - 6) * 4) + 1u, s_cat(t, S_TO));
        return PLAIN(t);
    case SC_SKIP_LOCK: case SC_SKIP_COMP: case SC_SKIP: {   /* "on 4", "not 4", "1st/4" of the cycle */
        int n = (int)SK_N((uint32_t)v), m = (int)SK_MODE((uint32_t)v);
        char *e;
        if (n >= SC_RANDOM_VAL)
            return T(random);
        e = s_cat(t, m == 0 ? S_ON_2 : m == 1 ? S_NOT : S_1ST_OF);
        num_s((uint32_t)n + 1u, e);
        return PLAIN(t);
    }
    default:
        if (v >= SC_RANDOM_VAL)
            return T(random);
        num_s((uint32_t)v + 1u, t);
        return PLAIN(t);
    }
}
