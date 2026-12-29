/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' slots.c: a slot page's readers, one code for five places, and the pages' groups. A part of pages.c, which says the order. */

/* ---- a slot page: one code for five places ----
 * Insert 1 (the instrument's character), Insert 2 (the instrument's bus slot), FX 1 and FX 2 (the two sends, GLO's) and
 * Master FX are one page: the effect's name, what it does, its picture, its three knobs and its fourth (the
 * mix; a send's the return), the SEL extras and the catalog (PRESETS, SEL). Each place keeps its numbers where its
 * store does -- a track's par (TP_CAMT.. / TP_I2EF.. / TP_E1..) or the master's MS_* -- so the page asks the place for
 * a value instead of holding one: SL_* is the slot's order (efx.h efx_slot_t's: the effect, its mode, its three knobs,
 * its mix, its extras), and slot_id the parameter a place keeps each in. The list offers what may sit in the place
 * (slot_offers) and what the pool would give it (engine.h eng_slot_fits: the engine's own rule), and a refusal says
 * NO MEMORY and the effect's name (1482b9e's convention). */
enum { SL_EF, SL_MODE, SL_K1, SL_K2, SL_K3, SL_MIX, SL_X1, SL_X2, SL_X3, SL_X4, NSL };
static int slot_page(int p) { return p == P_CHARACTER || p == P_INSERT2 || fx_page(p) || p == P_MASTER2; }
/* the track whose par holds the page's values (-1: the master's own) */
static int slot_trk(int p) { return p == P_FX1 ? AUX_FX1 : p == P_FX2 ? AUX_FX2 : p == P_MASTER2 ? -1 : inst_trk(); }
/* the master's values the slot's j is, upstream's MS_SLOT order made ours (SL_*): the effect, its mode (the reverb's type,
 * which the master keeps in its first extra, as a send keeps it apart), the three knobs, the mix and the four extras.
 * Every id is under 22: a uint8_t holds them (-Wconstant-conversion) */
static const uint8_t MS_SLOT[NSL] = {MS_CTYPE, MS_CX1, MS_CAMT, MS_CTONE, MS_CK3, MS_CMIX, MS_CX1, MS_CX2, MS_CX3, MS_CX4};
/* the parameter a page's value j is (a track's par id), -1 where its place keeps it elsewhere or has none: a send's
 * mix is its wet whole, its return level is TP_LEVEL; a send's effect's four kernel knobs are TP_E1..E4 and its first
 * extra is TP_E4 (engine.c send_setup), so the delay's fine and width are where that mapping puts them. A send's second
 * and third extras (the gate's SMOOTH and SWING, the phaser's STYLE and SYNC) are the X2 and X3 of the Insert 2 ids: an
 * FX track has no Insert 2, so those two bytes are free there, and the delay's width and the reverb's damp keep theirs
 * (spec, Options (c)); the delay's WOBBLE and SMEAR are its X3 and X4 (spec 2026-12-18) */
static int slot_id(int p, int ef, int j)
{
    static const int16_t I1[NSL] = {TP_CTYPE, TP_S1MODE, TP_CAMT, TP_CTONE, TP_S1K3, TP_CMIX, TP_S1X1, TP_S1X2, TP_S1X3,
                                    TP_S1X4};   /* (landing 3 of 90: Insert 1's ten, as Insert 2's) */
    static const int16_t I2[NSL] = {TP_I2EF, TP_I2MODE, TP_I2K1, TP_I2K2, TP_I2K3, TP_I2MIX, TP_I2X1, TP_I2X2, TP_I2X3,
                                    TP_I2X4};
    if (j < 0 || j >= NSL || p == P_MASTER2)
        return -1;
    if (p == P_CHARACTER)
        return I1[j];
    if (p == P_INSERT2)
        return I2[j];
    switch (j) {                                          /* (a send) */
    case SL_EF: return TP_ENGINE;
    case SL_MODE: return TP_FXMODE;
    case SL_K1: return TP_E1;
    case SL_K2: return ef == EF_DELAY ? TP_E3 : TP_E2;
    case SL_K3: return ef == EF_DELAY ? TP_E4 : TP_E3;
    case SL_MIX: return TP_LEVEL;                         /* (a send's fourth knob: its return) */
    case SL_X1: return ef == EF_DELAY ? TP_E2 : ef == EF_REVERB ? TP_FXMODE : TP_E4;
    case SL_X2: return ef == EF_DELAY ? TP_FX_WIDTH : ef == EF_REVERB ? TP_E4 : TP_I2X2;
    case SL_X3: return ef == EF_REVERB ? -1 : TP_I2X3;   /* (the reverb uses no third; the delay's WOBBLE is Insert
                                                           * 2's X3, free on an FX track, as the gate's SWING) */
    case SL_X4: return ef == EF_DELAY ? TP_I2X4 : -1;     /* (the delay's SMEAR, X4) */
    default: return -1;
    }
}
/* the effect the page's place holds (a catalog id) */
static int slot_ef(int p)
{
    const int id = slot_id(p, EF_OFF, SL_EF);
    int ef;
    if (p == P_MASTER2)
        ef = proj.master[MS_CTYPE];
    else
        ef = proj.trk[slot_trk(p)].par[id];
    return ef < NEF ? ef : EF_OFF;               /* (a byte past the catalog, from a corrupt store: no effect -- the engine's
                                                  * reading too, synth.c ins_tell, never a wrap onto another effect) */
}
/* the effect's mode (the reverb's type): a track's own TP_FXMODE / TP_I2MODE byte, the master's first extra (the reverb's
 * alone: another effect's first extra is not a mode) */
static int slot_mode(int p)
{
    const int id = slot_id(p, 0, SL_MODE);
    if (p == P_MASTER2)
        return slot_ef(p) == EF_REVERB ? efx_mode_run(proj.master[MS_CX1]) : 0;
    return id < 0 ? 0 : efx_mode_run(proj.trk[slot_trk(p)].par[id]);
}
/* the value the page's place holds at j (0 where it has none) */
static int slot_get(int p, int j)
{
    const int trk = slot_trk(p), ef = slot_ef(p), id = slot_id(p, ef, j);
    if (p == P_MASTER2)
        return j == SL_EF ? ef : j > SL_EF && j < NSL ? proj.master[MS_SLOT[j]] : 0;
    if (id < 0)
        return j == SL_EF ? ef : 0;
    return proj.trk[trk].par[id];
}
/* what may sit in a page's place at all: Insert 1 any effect of the catalog (LOOM 543e088's list_slot, landing 3 of 90),
 * a `voice` entry running there on the voices; Insert 2 and the sends are bus stages, and a voice entry (ring, tape) has
 * a pitch to bend that a stage has not (efx.h) -- except a kit's Insert 2, a pair that is the catalog's whole
 * (upstream's: its stage takes ring and tape), and the master's, a pair too */
static int slot_offers(int p, int ef)
{
    if (ef < 0 || ef >= NEF)
        return 0;
    if (p == P_CHARACTER)
        return 1;
    if (p == P_MASTER2 || (p == P_INSERT2 && is_drum(slot_trk(p))))
        return 1;
    return !EFX[ef].voice;
}
/* the engine's spelling of the page's place (engine.h eng_slot_has / eng_slot_fits), whether it has the memory to play,
 * and the time its delay plays while there is none for v (eng_slot_time) */
static int slot_host_place(int p) { return p == P_MASTER2 ? ENGP_MSTR : p == P_FX1 ? ENGP_FX1 : p == P_FX2 ? ENGP_FX2 : slot_trk(p); }
static int slot_host_which(int p) { return p == P_INSERT2 ? 1 : 0; }
static int slot_held(int p) { return eng_slot_has(slot_host_place(p), slot_host_which(p)); }
static int slot_time(int p, int v) { return eng_slot_time(slot_host_place(p), slot_host_which(p), v); }
static int slot_fits(int p, int ef, int mode)
{
    return eng_slot_fits(slot_host_place(p), slot_host_which(p), ef, mode);
}
/* the slot page a SEL list belongs to: the page itself, or an effect track's own (its EDIT list is its slot's) */
static int list_slot_pg(void) { return slot_page(ui.page) ? ui.page : is_fx(sel_trk()) ? fx_pg(sel_trk()) : -1; }
static int kit_x_page(int t)                         /* a kit whose key shown has eight knobs: its
                                                      * knobs 5..8 on Engine 2 (TP_DRUMX) */
{
    return t < NTRK && proj.trk[t].par[TP_ENGINE] == EG_DRUMLINE &&
           dm_knobs(ed_par(t, TP_DRUM(ui.in.dsound % DL_NSOUND, DP_MODEL)) % NDM) > 4;
}
static int x_page(int t)                             /* the engine has a second page of knobs (TP_X1..X4) */
{
    int e = t < NTRK ? proj.trk[t].par[TP_ENGINE] : -1;
    /* (felt's: stretch, motion or pick, width, hammer; pm's: floor, keyscale; the pulse's: osc 2, osc 3, ring, saw; lofi's:
     * crush, table, step; frames': its scan envelope; h1's: the instrument and its algorithm; vox's: air, human, soft, close) */
    return e == EG_MIDI || e == EG_HYBRID || e == EG_PM || e == EG_PULSE || e == EG_LOFI || e == EG_FRAMES || e == EG_H1 ||
           e == EG_VOX || kit_x_page(t);
}
/* Page list and count for button group g on the current track (single source of truth for group_n & grp_page). */
static __attribute__((noinline)) int grp_pages(int g, const uint8_t **out)
{
    static const uint8_t P_ENG1[] = {P_ENGINE};
    static const uint8_t P_BRN[] = {P_ENGINE, P_PLAY, P_SUB};
    static const uint8_t P_ENGP[] = {P_ENGINE, P_SUB, P_PLAY, P_PLAY2};   /* (a kit's key of eight knobs, a MIDI track) */
    static const uint8_t P_ENP[] = {P_ENV, P_FILTER, P_ENV2, P_MENV1, P_MENV2};
    static const uint8_t P_FXP[] = {P_CHARACTER, P_INSERT2, P_SENDS, P_THROWS};
    static const uint8_t P_FXN[] = {P_CHARACTER, P_SENDS, P_THROWS};
    static const uint8_t GLP[9] = {P_MIX, P_FX1, P_FX2, P_MASTER, P_MASTER2, P_MFILT, P_MASTER3, P_GLFO, P_STATUS};
    static const uint8_t P_ARPP[] = {P_PLAYERS, P_WEAVE, P_PLAYERS2, P_PLAYERS3};
    static const uint8_t P_ARPO[] = {P_PLAYERS, P_WEAVE, P_PLAYERS2};
    static const uint8_t P_ARPK[] = {P_PLAYERS, P_WEAVE};
    static const uint8_t P_WVO[] = {P_WEAVE};
    static const uint8_t P_THR[] = {P_THROWS}, P_NFX[] = {P_NOFX, P_THROWS};
    const int trk = sel_trk(), b = PAGE_BTN[g].btn;
    *out = 0;
    switch (b) {
    case B_SEQ:
        return trk == AUX_WEAVE ? 1 : PAGE_BTN[g].n;
    case B_EDIT:
        if (trk == AUX_PUNCH) { *out = P_THR; return 1; }
        if (trk == AUX_WEAVE) return 1;
        if (trk == AUX_BRAIN) { *out = P_BRN; return 3; }
        if (is_aux(trk)) return 2;
        if ((is_drum(trk) || is_midi(trk)) && x_page(trk)) { *out = P_ENGP; return 4; }
        return x_page(trk) ? 4 : 3;
    case B_ENV:
        if (is_midi(trk)) { *out = P_ENG1; return 1; }
        if (is_drum(trk)) return 4;
        *out = P_ENP; return 5;
    case B_LFO:
        if (!is_aux(trk) && ed_par(trk, TP_LTYPE) == LT_OFF) return 1;
        return PAGE_BTN[g].n;
    case B_FX:
        if (is_midi(trk) || trk == AUX_PUNCH) { *out = P_THR; return 1; }
        if (trk == AUX_BRAIN || trk == AUX_WEAVE) { *out = P_NFX; return 2; }   /* (no sound of their own to put
                                                      * through one) */
        if (is_aux(trk)) { *out = P_FXN; return 3; }
        *out = P_FXP; return 4;
    case B_GLO:
        *out = GLP;
        return DEBUG_BUILD ? (int)sizeof GLP : (int)sizeof GLP - 1;
    case B_ARP:
        if (is_aux(trk) || is_drum(trk)) { *out = P_WVO; return 1; }
        if (pl_type(trk) == PL_OFF) { *out = P_ARPK; return 2; }
        if (pl_type(trk) == PL_ARP || pl_type(trk) == PL_RAND) { *out = P_ARPP; return 4; }
        *out = P_ARPO; return 3;
    default:
        return PAGE_BTN[g].n;
    }
}
static int group_n(int g)
{
    const uint8_t *p;
    return grp_pages(g, &p);
}
/* a button's i-th page now (ARP's depend on the player: Weave second on every track, the arp's Hold after it; a kit,
 * the conductor and the throws only Weave), and a page's place among them (-1: not one of them now) */
/* a track's weave (its settings' rsv[0..2]): the track woven in + 1 (0: none), its pattern, the rule */
static int wv_from(int t) { return t < NSEQT && proj.trk[t].wv_from <= NSEQT ? proj.trk[t].wv_from : 0; }
static int wv_pat(int t) { return proj.trk[t].wv_pat % NPATT; }
static int wv_rule(int t) { return proj.trk[t].wv_rule % NWV; }
static int wv_cued(int t) { return proj.trk[t].wv_plays & 1u; }   /* PLAYS: 0 always, 1 only on the WEAVE track */
/* the arp's KEYS (its Hold page's KNOB 2; proj.trk[t].wv_plays bit 3, upstream's rsv[3]): notes, or chords: each key
 * gives the arp the strum's chord on that key (seq.h player_t arp_chords; #50) */
#define ARP_CHORDS 8u
static int arp_chords(int t) { return (proj.trk[t].wv_plays & ARP_CHORDS) != 0; }
/* the arp's STEPS (the same page's KNOB 4; wv_plays' high four bits, 2..16 as 1..15): its HITS, KNOB 3 (TP_RUP), are
 * spread over them. Always set on T1..T8: 0 is a save from before them (project.c hits_from_old) */
static int arp_steps(int t) { return (proj.trk[t].wv_plays >> 4) + 1; }
/* a track's group, drums or melodic: the throws it takes, its fills, the master filter it goes through. A kit's always
 * drums; a synth track's Play 2 GROUP (proj.trk[t].wv_plays bits 1-2: 0 and 2 melodic, 1 drums: a project saved before
 * has 0, the throws as they were; upstream's, less its slice track, drums by default: this firmware has no slice engine).
 * A MIDI track has none */
#define GRP_SHIFT 1
static int trk_drums(int t)
{
    return t < NTRK && (proj.trk[t].par[TP_ENGINE] == EG_DRUMLINE ||
                        (proj.trk[t].par[TP_ENGINE] != EG_MIDI && (proj.trk[t].wv_plays >> GRP_SHIFT & 3u) == 1u));
}
static int grp_knob(int t) { return t < NTRK && !is_drum(t) && !is_midi(t); }   /* (Play 2's KNOB 1) */
static int wv_kind(int t) { return t == AUX_PUNCH ? WK_FX : is_drum(t) ? WK_KIT : WK_MEL; }
/* "T2 P5": track t's pattern p (0-based); its end */
static __attribute__((noinline)) char *trk_pat(char *o, int t, int p)
{
    return num_s((uint32_t)p + 1u, s_cat(s_cat(o, TRACK_NAME[t]), S_P));
}
static int grp_page(int g, int i)
{
    const uint8_t *p;
    const int n = grp_pages(g, &p);
    return p ? p[i >= 0 && i < n ? i : 0] : PAGE_BTN[g].first + i;
}
static int grp_index(int p)
{
    int g = page_group(p), n = group_n(g);
    for (int i = 0; i < n; i++)
        if (grp_page(g, i) == p)
            return i;
    return -1;
}
/* the TP_* a page's knob k edits, -1 none */
static int fx_ef_of(int trk);
static int slot_page_param(int p, int k)              /* (a slot page's four knobs: its three and the mix) */
{
    return slot_id(p, slot_ef(p), k == 3 ? SL_MIX : SL_K1 + k);
}
/* an FX track's page 2: high-pass, low-pass, the feed into FX 2, a delay's PING WIDTH -- its knobs (tp_page_param)
 * and their names (the page's, and a MOD lane's: fx_p2_knob, so a knob added here is a lane's target and named) */
static const int16_t FX_P2[4] = {TP_FENV, TP_CUT, TP_SEND2, TP_FX_WIDTH};
NAMES_H(FX_P2_NAME, 4, "LOW CUT", "HIGH CUT", "SEND TO FX 2", "WIDTH");
/* a wave's or a drift's LFO moves one target (TP_LDEST's module, TP_LX its control): LFO's KNOB 4, TP_LX, turns through all
 * the modules' (ui/steps_rec.c lfo_turn), and LFO 2's KNOB 1, TP_LDEST, only its start, on each note or free */
static int lt_aims(int lt) { return lt == LT_WAVE || lt == LT_DRIFT; }
__attribute__((noinline)) static int lfo_aims(const uint8_t *par) { return lt_aims(par[TP_LTYPE]); }
static int tp_page_param(int p, int k, int trk)
{
    static const int16_t M[][4] = {
        {TP_E1, TP_E2, TP_E3, TP_E4}, {TP_VMODE, TP_PORTA, TP_BEND, TP_OCT}, {-1, -1, TP_HPF, TP_VOLUME},   /* (Play: the octave fourth; Play 2: the low
                                                      * cut and the volume, knob 1 free: upstream's 66a56eb, a MIDI track's as it was) */
        {TP_X1, TP_X2, TP_X3, TP_X4},
        {TP_A, TP_D, TP_S, TP_R},
        {TP_CUT, TP_RES, TP_FENV, TP_KTRK}, {TP_FA, TP_FD, TP_FS, TP_FR}, {TP_CUT, TP_RES, TP_FENV, TP_KTRK},
        {-1, -1, -1, -1}, {-1, -1, -1, -1},  /* (Mod Env 1, 2: below) */
        {-1, -1, -1, -1}, {-1, -1, -1, -1},  /* (Insert 1 and Insert 2: their slots', slot_page_param) */
        {TP_SEND1, TP_SEND2, TP_PAN, TP_LEVEL},
        {-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1},   /* (FX 1, FX 2, Throws: their slots', or none) */
        {TP_LTYPE, TP_LSPEED, TP_LAMT, TP_LDEST},
        {TP_LX, TP_LX2, -1, -1}, {TP_PLAYER, TP_P1, TP_P2, TP_P3}, {TP_AP1, TP_AP2, TP_AP3, TP_AP4},
        {TP_P4, -1, TP_RUP, -1}, {-1, -1, -1, -1}, {TP_SEND1, TP_SEND2, TP_PAN, TP_LEVEL}};
    if (p < P_ENGINE || p > P_MIX || p == P_THROWS || p == P_WEAVE || k < 0 || k > 3)
        return -1;
    if (p == P_MENV1 || p == P_MENV2) {              /* attack, decay, release, amount (TARGET, SUSTAIN, LOOP: the
                                                      * SEL list's, list_menv): sustain 0 by default, so an ADR */
        static const uint8_t MK[4] = {ME_A, ME_D, ME_R, ME_AMT};
        return is_aux(trk) || is_drum(trk) || is_midi(trk) ? -1 : TP_ME(p - P_MENV1, MK[k]);
    }
    if (slot_page(p))                                /* (a slot's: its effect's knobs, its mixer's and its extras') */
        return slot_page_param(p, k);
    if (p == P_ENGINE && is_fx(trk))                 /* (an effect track's Engine page: its own slot's four) */
        return slot_page_param(fx_pg(trk), k);
    if (p == P_SENDS)                                /* (a kit's: the key's own, below) */
        return is_aux(trk) ? -1 : is_drum(trk) && k < 2 ? TP_DRUM(ui.in.dsound % DL_NSOUND, DP_SEND1 + k)
                                                        : M[p - P_ENGINE][k];
    if (p == P_CHARACTER)                            /* (a kit's: the whole kit's, after its bus filter) */
        return is_aux(trk) ? -1 : M[p - P_ENGINE][k];
    if (is_aux(trk)) {
        if (p == P_MIX)                              /* (the conductor and the throws: no sound, no fader) */
            return k == 3 && is_fx(trk) ? TP_LEVEL : -1;
        if (trk == AUX_BRAIN && (p == P_ENGINE || p == P_SUB))   /* key, scale, hear, snap; the Follow page: its track */
            return p == P_SUB ? (k ? -1 : TP_E1) : k < 3 ? TP_E2 + k : TP_BSNAP;
        if (p == P_ENGINE)
            return trk == AUX_WEAVE && k ? -1 : TP_E1 + k;
        if (p == P_PLAY && is_fx(trk))               /* an FX track's page 2 (FX_P2): the feed on FX 1's alone, the
                                                      * width with a delay */
            return k == 2 && trk != AUX_FX1 ? -1 : k == 3 && fx_ef_of(trk) != EF_DELAY ? -1 : FX_P2[k];
        return -1;
    }
    if (proj.trk[trk].par[TP_ENGINE] == EG_H1 && (p == P_ENGINE || p == P_SUB))   /* h1: the instrument and its
                                                  * algorithm first, the sound's identity; the
                                                  * instrument's own four knobs on Sub */
        return p == P_ENGINE ? (k < 2 ? TP_X1 + k : -1) : TP_E1 + k;
    if (is_drum(trk)) {
        static const struct { uint8_t pg; int8_t dp[4]; } DPG[] = {
            {P_ENGINE, {DP_K1, DP_K2, DP_K3, DP_K4}},
            {P_PLAY,   {DP_MODEL, DP_RANDOM, DP_PAN, DP_VOLUME}},
            {P_ENV,    {DP_ATTACK, DP_HOLD, DP_DECAY, DP_LAG}},
            {P_FILTER, {DP_CUT, DP_RES, DP_FENV, DP_DRIVE}},
            {P_PLAY2,  {DP_SEND1, DP_SEND2, -1, -1}},
        };
        const int key = ui.in.dsound % DL_NSOUND;
        if (p == P_SUB)                              /* the key's knobs 5..8 (a model's with eight) */
            return kit_x_page(trk) ? TP_DRUMX(key, k) : -1;
        for (uint32_t i = 0; i < sizeof DPG / sizeof DPG[0]; i++)
            if (DPG[i].pg == p)
                return DPG[i].dp[k] < 0 ? -1 : TP_DRUM(key, DPG[i].dp[k]);
        if (p == P_MIX)                              /* (a kit has no track sends: FX, Sends has its keys') */
            return k < 2 ? -1 : M[p - P_ENGINE][k];
        if (p == P_ENV2)                             /* the key's filter envelope: attack, decay, its reach (Filter's env) */
            return k < 2 ? TP_DFE(key, k) : k == 2 ? TP_DRUM(key, DP_FENV) : -1;
        if (p >= P_PLAYERS && p <= P_PLAYERS3)       /* a kit: no player (its page shows it off) */
            return -1;
    }
    if (p == P_SUB && !x_page(trk))
        return -1;
    if (pl_type(trk) == PL_RAND) {                  /* random: P1..P3, AP1..AP4, octave */
        if (p == P_PLAYERS)
            return TP_PLAYER + k;
        if (p == P_PLAYERS2)
            return TP_AP1 + k;
        if (p == P_PLAYERS3)
            return k == 0 ? TP_P4 : k == 1 ? TP_RUP : -1;   /* the octaves down and up */
    }
    if (p == P_PLAYERS2 && pl_type(trk) != PL_ARP)
        return k == 0 ? TP_P4 : -1;
    if (p == P_PLAYERS3 && pl_type(trk) != PL_ARP)
        return -1;
    if (proj.trk[trk].par[TP_ENGINE] == EG_MIDI && (p == P_PLAY || p == P_PLAY2)) {   /* MIDI's as they were: the volume
                                                      * on Play, the octave alone on Play 2 (no voice to filter: no low cut) */
        static const int16_t MP[2][4] = {{TP_VMODE, TP_PORTA, TP_BEND, TP_VOLUME}, {TP_OCT, -1, -1, -1}};
        return MP[p == P_PLAY2][k];
    }
    if (((p == P_LFO && k == 3) || (p == P_LFO2 && !k)) && lt_aims(ed_par(trk, TP_LTYPE)))
        return p == P_LFO ? TP_LX : TP_LDEST;
    return M[p - P_ENGINE][k];
}

/* a pen for smooth curves: pen_to draws an anti-aliased line from the last point (pen_up lifts it) */
typedef struct { float x, y, px, py; int down, steep; } pen_t;   /* (px, py: the last segment's start; steep: its axis,
                                                                 * -1 none yet) */
static void pen_up(pen_t *p) { p->down = 0; }
static void pen_to(pen_t *p, float x, float y, uint16_t c)
{
    if (p->down) {
        int st = f_abs(y - p->y) > f_abs(x - p->x);
        if (p->steep >= 0 && st != p->steep)     /* the curve turns to the other axis: the last segment's end column too */
            cv_line_ex(p->px, p->py, p->x, p->y, c, 1.7f, 1);
        p->steep = cv_line_ex(p->x, p->y, x, y, c, 1.7f, 0);
        p->px = p->x, p->py = p->y;
    } else
        p->steep = -1;
    p->x = x, p->y = y, p->down = 1;
}
/* a line through a height a column, from x0 over w pixels */
static __attribute__((noinline)) void cols_line(const float *ys, int32_t x0, int32_t w, uint16_t c)
{
    pen_t pn = {0};
    for (int32_t x = 0; x <= w; x++)
        pen_to(&pn, (float)(x0 + x), ys[x], c);
}
static float ease_exp(float t)                       /* 1 -> 0 along an exponential, reaching 0 at t = 1 */
{
    static const float E4 = 0.0183156f;              /* exp(-4) */
    return (fm_expf(-4.0f * t) - E4) / (1.0f - E4);
}
