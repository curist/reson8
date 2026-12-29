/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' model.c: what a page holds: the editors, the held steps, a page's name and place. A part of pages.c, which says the order. */

/* --------------------------------------------------------- the model --- */
/* the bands, top to bottom: the header, the main band (a page's picture), the tag, the knobs, the hints (the
 * encoders' line, the footer). Large type (Setup > SEL > LARGE TYPE, gfx_loom.c loom_type) gives the header, the
 * tag and the knobs more room and the picture less; the hints stay where and as they are. No band keeps a margin at
 * the screen's edges: the glass has its own frame */
typedef struct { int16_t hdr_h, main_y, main_h, tag_y, tag_h, knb_y, knb_h, enc_y, foot_y; } bands_t;
static const bands_t BANDS[3] = {{20, 20, 124, 144, 14, 158, 50, 208, 224},
                                 {30, 30, 82, 112, 24, 136, 72, 208, 224},
                                 {30, 30, 98, 128, 24, 152, 72, 224, 224}};   /* (large, Steps: one hint row) */
static const bands_t *band = &BANDS[0];
#define HDR_H (band->hdr_h)
#define MAIN_Y (band->main_y)
#define MAIN_H (band->main_h)
#define TAG_Y (band->tag_y)
#define TAG_H (band->tag_h)                          /* the small font's descenders fit */
#define KNB_Y (band->knb_y)
#define KNB_H (band->knb_h)
#define ENC_Y (band->enc_y)
#define FOOT_Y (band->foot_y)
#define LARGE (band != &BANDS[0])                    /* large type on (its faces there: gfx_loom.c lt_on) */
#define PIC_H (MAIN_H - 32)                          /* an engine's picture under its name */
#define PLOT_Y 12                                    /* a curve's top and height, the line that names it 3 px under it */
#define PLOT_H (MAIN_H - 36)
#define LY(a, b) (LARGE ? (b) : (a))                 /* a coordinate today, in large type */
#define F_CAP (&LFONT_XS)                            /* a page's explanation ("tracks that follow"): small in large type
                                                      * too, as the hints */
enum { AL_INFO, AL_DONE, AL_UNDO, AL_REDO, AL_ASK, AL_NO };

static int sel_trk(void) { return proj.trk_sel < NALLTRK ? proj.trk_sel : 0; }
static int mod_sel(void) { return proj.trk_sel == AUX_MOD; }   /* the MOD track picked (sel_trk: T1's, unused there) */
static int is_aux(int t) { return t >= NTRK; }
static int is_seqt(int t) { return t < NSEQT; }
static int steps_page(int p) { return p == P_STEPS || p == P_BAR; }   /* SEQ's step-writing pages: Steps and Feel; Euclid is its third, and writes no steps */
static int is_drum(int t) { return t < NTRK && proj.trk[t].par[TP_ENGINE] == EG_DRUMLINE; }
static int is_midi(int t) { return t < NTRK && proj.trk[t].par[TP_ENGINE] == EG_MIDI; }   /* (no sound: notes and CCs
                                                                                         * out, synth.h EG_MIDI) */
/* a step's content: what its note[] holds - pitches on a track of notes (an instrument's, a MIDI track's, the
 * conductor's: a chord is notes), a kit's sound bits (seq/pattern.h step_t), a throw's effect id. Own numbering: the
 * kit's bucket was NSEQT, which is AUX_FX1's track id, told apart only by is_seqt's range */
enum { CK_NOTES, CK_SOUNDS, CK_EFFECT, CK_NONE };
static int content_kind(int trk)
{
    if (is_drum(trk))
        return CK_SOUNDS;
    if (trk < NTRK || trk == AUX_BRAIN)
        return CK_NOTES;
    if (trk == AUX_PUNCH)
        return CK_EFFECT;
    return CK_NONE;                              /* (a WEAVE's steps are wvpat_t; the FX tracks' are not sequenced) */
}
typedef char in_kind_has_a_slice[NKINDS == CK_NONE + 1 ? 1 : -1];   /* (one slice each, the enum's numbering) */
/* the input state follows the kind of the track selected (track_select): this kind's slice goes back to its slot and the
 * next one's comes out, so a copy, a remembered note, a shown sound or a held chord crosses the tracks of one kind and a
 * track of another kind only puts it aside. Two tracks of one kind do not swap (a chord played on COND is what a pad
 * track's tap writes) */
static void in_kind_swap(int from, int to)
{
    if (to == from)
        return;
    kinds[from] = ui.in;
    ui.in = kinds[to];
}
static void in_kind_restart(in_kind_t *in)        /* a project load: the editing state ends, the session's remembered
                                                   * values (rem, rem_fx, dsound) stay for their kind */
{
    in->held = 0;
    in->step_arm = 0;
    in->sel = 0;
    in->sel_first = 0;
    in->sel_bar = 0;
    in->sel_pat = 0;
    in->sel_trk = 0;
    in->sel_scene = 0;
    in->sel_page = 0;
    in->sel_kit = 0;
    in->held_first = 0;
    in->held_pg = 0;
    in->held_used = 0;
    in->held_multi = 0;
    in->len_key = 0;
    in->tap_copy = 0;
    in->ed = ED_NONE;
    in->chance = 0;
    in->edpg = 0;
    in->chord_pool = 0;
    in->chord_down = 0;
    in->bar = 0;
}
/* The one slot a page writes for kind not selected: a throw played globally (the Throws page, or the throw track's own
 * pages) is the *effect* kind's remembered effect and replaces that kind's copy, whichever track is selected. The notes
 * (chord_remember) and the shown sound (dsound_show) are only ever written on a track of their own kind, so this is the
 * one write site off its slot's kind. */
static void punch_remember(int fx)
{
    if (content_kind(sel_trk()) == CK_EFFECT) {  /* (on the throw track the effect slice is the live one) */
        ui.in.rem_fx = (uint8_t)fx;
        ui.in.tap_copy = 0;
    } else {
        kinds[CK_EFFECT].rem_fx = (uint8_t)fx;
        kinds[CK_EFFECT].tap_copy = 0;
    }
}
/* a page's name: a drum track's Play page is its Sound page, its Filter Env page the key's */
static text_t page_name_of(int p, int trk)
{
    static const struct { uint8_t eg, pg; name_t name; } OV[] = {
        {EG_DRUMLINE, P_PLAY, NM(Sound)}, {EG_DRUMLINE, P_PLAY2, NM(Sends)},
        {EG_DRUMLINE, P_SUB, NM(Engine_2)}, {EG_MIDI, P_SUB, NM(Engine_2)},
    };
    if (trk == AUX_WEAVE && p == P_ENGINE)
        return T(Weave);
    if (trk == AUX_BRAIN && p == P_SUB)
        return T(Follow);
    if (trk == AUX_BRAIN && p == P_PLAY)             /* (which tracks follow it: black keys 1-8) */
        return T(Routing);
    if (trk < NTRK) {
        const uint8_t eg = proj.trk[trk].par[TP_ENGINE];
        if (p == P_PLAYERS3 && eg != EG_DRUMLINE && proj.trk[trk].par[TP_PLAYER] % NPL == PL_RAND)
            return T(Players_3);                      /* (the arp's page 3 is Hold) */
        for (uint32_t i = 0; i < sizeof OV / sizeof OV[0]; i++)
            if (OV[i].eg == eg && OV[i].pg == p)
                return TXT(OV[i].name);
    }
    return nm_at(PAGE_NAME, (uint32_t)p % NPAGES);
}
/* the filter type the Filter pages' PRESET and their list turn: a drum track's key's own (its Amp Env, Filter and
 * Filter Env pages), else the voice filter's (the kit bus's Kit Filter too) */
static int ftype_param(int trk, int page)
{
    if (is_drum(trk) && (page == P_ENV || page == P_FILTER || page == P_ENV2))
        return TP_DRUM(ui.in.dsound % DL_NSOUND, DP_FTYPE);
    return TP_FTYPE;
}
static int is_fx(int t) { return t == AUX_FX1 || t == AUX_FX2; }
static int cur_scene(void) { return seq.scene < NSCENE ? seq.scene : 0; }
static int cur_pat(int t) { return is_seqt(t) ? seq.ppat[t] % NPATT : 0; }
static __attribute__((noinline)) int pat_none(int t) { return t >= 0 && t < NTRK && pats.scene[cur_scene()].pat[t] == PAT_NONE; }   /* ("-": no pattern) */
static const tpat_t *tpat(int t) { return &pats.pat[is_seqt(t) ? t : 0][cur_pat(t)]; }
/* Global-free UI-layer wrappers for &pats / pats.lane (LOOM a67b418a). */
static __attribute__((noinline)) const step_t *pst(const tpat_t *tp, int i) { return pat_st(&pats, tp, i); }
static __attribute__((noinline)) step_t *pstw(tpat_t *tp, int i) { return pat_stw(&pats, tp, i); }
static __attribute__((noinline)) int lfind(int trk, int pat, int param, int step) { return lane_find(pats.lane, trk, pat, param, step); }
static __attribute__((noinline)) int lalloc(int trk, int pat, int param, int step) { return lane_alloc(pats.lane, trk, pat, param, step); }
static __attribute__((noinline)) void lclear(int k) { lane_clear(pats.lane, k); }
static __attribute__((noinline)) int mval(int k, int step) { return mod_val_at(pats.lane, k, step); }
static __attribute__((noinline)) int mlpg(int k, int step) { return mod_lane_pg(pats.lane, k, step); }
static __attribute__((noinline)) int mlpgw(int k, int step) { return mod_lane_pgw(pats.lane, k, step); }
static int playing(void) { return seq.playing; }
static int rec_live(void) { return seq.rec || seq.rec_wait; }   /* recording, or counting in */
static int recording(void) { return rec_live() || ui.rec_armed; }   /* (or step record armed) */
static int page_btn_held(int b);
static int pl_type(int t);
/* a kit's sound pages, EDIT's, ENV's, FX's and LFO's (one model on all four; EDIT's alone
 * before): the white keys put the key shown (black keys pick it) on the bar's steps, as Steps does; while recording,
 * or with the page's button held, they play the kit as before */
static int kit_btn_page(void)
{
    const int b = PAGE_BTN[page_group(ui.page)].btn;
    return (b == B_EDIT || b == B_ENV || b == B_FX || b == B_LFO) && ui.page != P_THROWS;
}
static int kit_step_keys(void)
{
    return is_drum(sel_trk()) && kit_btn_page() && !recording() && !pat_none(sel_trk()) &&   /* ("-": R12, the keys play) */
           (ui.in.sel || !page_btn_held(PAGE_BTN[page_group(ui.page)].btn));
}
/* (ours, R12) a kit's sound pages on a track stopped in this scene ("-"): no steps there, the white keys play the kit as
 * a key with no step meant; what would write (SEQ held, step record, recording, a held key's knob, PRESET or list)
 * says NO PATTERN, as upstream's Steps page does */
static int kit_none_page(void) { return is_drum(sel_trk()) && kit_btn_page() && pat_none(sel_trk()); }
static int step_shown(int i) { return ui.in.bar * 16 + i; }
/* LOOP BAR: the bar track trk's pattern loops, or will from the next bar line (seq.c seq_bar_go); -1 none */
static int bar_loop(int trk)
{
    const seq_trk_t *tr = &seq.t[trk];
    const int q = tr->bq_go != 0xFF && tr->bq_pat == cur_pat(trk);
    const int f = q ? tr->bq_f : tpat(trk)->lstart, e = q ? tr->bq_e : tpat(trk)->lend;
    return f || e ? f / 16 : -1;
}
static step_t *chord_step(int t, int i)              /* chord mode's cell i of the selection: in the bar and pattern
                                                      * the selection was taken in */
{
    return pstw(&pats.pat[is_seqt(t) ? t : 0][ui.in.sel_pat % NPATT], (ui.in.sel_bar * 16 + i) % NSTEP);
}
/* The selection: the steps a step editor owns, kept past the keys that took it. Taken once, when the editor opens, the
 * context with it (the track, scene, pattern, bar and page an edit lands in); then changed by the keys the editor gives
 * that meaning (Q1: a press replaces, keys down together add), without reading it back into held. Only an editor makes
 * one here: a plain kit hold puts its key on a step for the knobs and owns nothing. */
static void sel_capture(void)
{
    if (!ui.in.held)
        return;                                  /* (no step down: nothing to own) */
    ui.in.sel = ui.in.held;
    ui.in.sel_first = ui.in.held_first;
    ui.in.sel_bar = ui.in.bar;
    ui.in.sel_pat = (uint8_t)cur_pat(sel_trk());
    ui.in.sel_trk = (uint8_t)sel_trk();
    ui.in.sel_scene = (uint8_t)cur_scene();
    ui.in.sel_page = ui.page;
    ui.in.sel_kit = (uint8_t)is_drum(sel_trk());
}
static void sel_release(void)                        /* the editor's exits: the steps are no one's again */
{
    ui.in.sel = 0;
    ui.in.sel_first = 0;
}
/* the selected step the screens name, as held_first names a hold: the one first pressed while it stays selected, else
 * the first left (0xFF: no selection; never a scan of a zero mask) */
static int sel_first_step(void)
{
    if (!ui.in.sel)
        return 0xFF;
    if (ui.in.sel >> ui.in.sel_first & 1u)
        return ui.in.sel_first;
    return __builtin_ctz(ui.in.sel);
}
/* The steps an edit lands on: the selection while an editor or the steps' own list owns one, else the keys still down
 * on Steps. Its reference step is the selection's while there is one, else the first key held. */
static uint16_t ed_steps(void) { return ui.in.sel ? ui.in.sel : ui.in.held; }
static int ed_first(void) { return ui.in.sel ? sel_first_step() : ui.in.held_first; }
/* the reference step a screen shows, the first cell when nothing owns one (a screen drawn before the capture) */
static int ed_ref(void) { const int f = ed_first(); return f == 0xFF ? 0 : f; }
/* the steps a white key writes while an editor or the steps' own list owns them: Q1 (a press replaces, keys down
 * together add), no note, length, paste or copy. Chord mode's keys are notes: it writes the chord there */
static int ed_sel_keys(void) { return lst.step || (ui.in.ed && ui.in.ed != ED_CHORD); }
/* An editor's exits from outside it (a context that moved, a take, HOME's later): the steps are no one's again, the
 * mode they were edited in and the steps' own list close, and a key still down for them is no longer theirs - its
 * release is no tap, no length, no copy. A note a key played still lets go: it is the key's, not the editor's, but a
 * chord it counted is over and its release must not move another session's count. Only the steps' own list closes: any
 * other belongs to its page. */
static void midi_chord_end(void);                /* (midicc.c: the chord's MIDI notes, later released, count nothing) */
/* The chord a session counted is over, whichever way chord mode is left (HOME, a context that moved, another editor
 * chosen over it): a key or a MIDI note still down for it is no longer the new session's count - its release still lets
 * its note go, and moves nothing. ed_open calls it on a switch, so the next session starts a fresh chord. */
static void chord_session_end(void)
{
    for (int k = 0; k < NKEYS; k++)
        if (ui.kmode[k] == KM_STEPCHORD)
            ui.kmode[k] = KM_STEPNOTE;
    ui.in.chord_down = 0;
    midi_chord_end();
}
static void mv_end(void);
static void ed_end(void)
{
    int step_key = 0;
    mv_end();                                        /* (a move or paste preview commits before the context goes) */
    for (int k = 0; k < NKEYS; k++)
        if (ui.kmode[k] == KM_STEP) {
            ui.kmode[k] = KM_IDLE;
            step_key = 1;
        } else if (ui.kmode[k] == KM_STEPSEL)
            ui.kmode[k] = KM_IDLE;               /* (the steps' list's key: its release is not the new context's, and
                                                  * must not write either - not even the length of a new gesture) */
    if (step_key)
        ui.wv_step = 0xFF;                       /* (WEAVE's step, if a key was one: its release is what put the next
                                                  * key back at a first step, not at this one's end) */
    /* (the steps' own list, as it was opened: a page's own stays its page's) */
    if (lst.open && lst.step) {
        lst.open = 0;
        lst.step = 0;
    }
    ui.in.held = 0;
    ui.in.step_arm = 0;
    ui.in.held_pg = 0;
    ui.in.len_key = 0;
    ui.in.ed = ED_NONE;
    ui.in.chance = 0;
    ui.in.chord_pool = 0;
    chord_session_end();
    ui.in.edpg = 0;
    sel_release();
}
/* An editor opens on the steps (one at a time): a genuine entry takes the held steps and their context once
 * (sel_capture) and cancels a copy a tap armed; a switch from another editor keeps the selection and its context and
 * changes only the mode, the lock page and the mode's own state. */
static void ed_open(int mode, int pg)
{
    ui.in.held_pg = 0;
    if (!ui.in.ed && !ui.in.sel) {
        sel_capture();
        ui.in.tap_copy = 0;
    }
    if (ui.in.ed == ED_CHORD && mode != ED_CHORD)
        chord_session_end();                     /* (its keys and MIDI notes are no longer the next session's: a
                                                  * release of one must not count against the new chord) */
    if (mode == ED_CHORD) {
        if (ui.in.ed != ED_CHORD) {
            ui.in.chord_down = 0;
            ui.in.chord_pool = (uint8_t)(pl_type(sel_trk()) == PL_RAND);
        }
    } else
        ui.in.chord_pool = 0;
    ui.in.ed = (uint8_t)mode;
    ui.in.edpg = (uint8_t)pg;
    ui.in.chance = 0;                            /* (the tricks' first page: SELECT's ring sets Chances after) */
}
/* The steps' own list closed by one of its exits (HOME, the page's button, an action, a cancellation): the selection is
 * an editor's and stays if one is under it (latched or not); on its own the list gives the steps up with the hold it
 * took them from, and their releases write nothing more. */
static void list_step_end(void)
{
    lst.open = 0;
    lst.step = 0;
    if (ui.in.ed)
        return;                              /* (the editor under it keeps its steps) */
    if (!ui.in.held)
        ui.in.edpg = 0;                          /* (a kit's page is the hold's, and the hold is over) */
    ui.in.held_used |= (uint8_t)(ui.in.held != 0);
    ui.in.len_key = 0;
    sel_release();
}
/* any list closed by an exit of its own (the steps' own takes their selection with them) */
static void list_end(void)
{
    if (lst.step)
        list_step_end();
    else
        lst.open = 0;
}
/* The selection still is the steps of the context it was taken in: its track, its scene (a scene moves a track's
 * pattern, or does not), the pattern actually playing (a cue alone waits for its bar), the bar shown and the page
 * under it; a lock editor keeps the kind of page it opened on (a kit's needs a kit still, on a page that can hold one;
 * a melodic track's Steps); tricks on either kind of page; chord mode its own (a melodic sequenced track's Steps,
 * the player's kind it opened for).
 * 0: it is. 1: it was not, and it has just ended. ui/input.c's input, ui_frame and midicc.c ask before an edit lands. */
static int ed_check(void)
{
    int bad;
    if (!ui.in.sel)
        return 0;
    bad = ui.in.sel_trk != sel_trk() || ui.in.sel_scene != cur_scene() || ui.in.sel_pat != cur_pat(sel_trk()) ||
          ui.in.sel_bar != ui.in.bar || ui.in.sel_page != ui.page || pat_none(sel_trk());   /* ("-": no steps) */
    if (!bad && (ui.in.ed == ED_LOCK || ui.in.ed == ED_TRICK))
        bad = !is_seqt(sel_trk()) || is_drum(sel_trk()) != ui.in.sel_kit ||
              !(steps_page(ui.page) || (ui.in.sel_kit && kit_btn_page()));
    if (!bad && ui.in.ed == ED_CHORD)
        bad = ui.page != P_STEPS || !is_seqt(sel_trk()) || is_drum(sel_trk()) ||
              (pl_type(sel_trk()) == PL_RAND) != ui.in.chord_pool;
    if (!bad)
        return 0;
    ed_end();
    return 1;
}
static int home_held(void) { return ui.btn >> B_HOME & 1u; }
static int glo_held(void) { return ui.btn >> B_GLO & 1u; }
/* REC held: its knobs are the record settings while stopped and on Steps and Bar; on a sound page while playing,
 * the page's own, recorded as they turn (a punch-in of motion, as the keys punch in notes) */
static int list_proj(void);
static int rec_settings(void)                        /* (not on a saved project's row: REC deletes it) */
{
    return (ui.btn >> B_REC & 1u) && !home_held() && list_proj() < 0 && (!playing() || steps_page(ui.page));
}
static int kit_slot(int t)                           /* a kit track's place among the kits (scene_t kmute), -1 none */
{
    int k = 0;
    if (!is_drum(t))
        return -1;
    for (int i = 0; i < t; i++)
        k += is_drum(i);
    return k < NKITM ? k : -1;
}
static int pl_lock_page(void)                       /* (a held step's Players pages: the lock editor on one) */
{
    return ui.in.ed == ED_LOCK && ui.in.edpg >= P_PLAYERS + 1 && ui.in.edpg <= P_PLAYERS3 + 1;
}
/* a track's parameter that other knobs hang on (its player, its LFO's type, a kit key's model): while the lock editor or
 * the tricks are on its steps, the first one's own when it has a lock, so the pages follow what that step plays */
__attribute__((noinline))
static int ed_par(int t, int p)
{
    if ((ui.in.edpg || ui.in.ed == ED_TRICK) && t == sel_trk()) {
        const int st = step_shown(ed_ref()), ln = lfind(t, cur_pat(t), p, st);
        if (ln >= 0 && pats.lane[ln].val[LV(st)] != LOCK_NONE)
            return pats.lane[ln].val[LV(st)];
    }
    return proj.trk[t].par[p];
}
/* what step s of track t's pattern pt plays through, into pp: the sound par, the step's locks over it. 0: it has none */
__attribute__((noinline))
static int step_over(uint8_t *pp, const uint8_t *par, int t, int pt, int s)
{
    int any = 0;
    memcpy(pp, par, NTP);
    for (const lane_t *l = pats.lane; l < pats.lane + NLANE; l++)
        if (lane_on(l, s) && l->trk == t && l->pat == pt && l->param < NTP && l->val[LV(s)] != LOCK_NONE)
            pp[l->param] = l->val[LV(s)], any = 1;
    return any;
}
static void step_par(uint8_t *pp, int t, int pt, int s) { (void)step_over(pp, proj.trk[t].par, t, pt, s); }   /* (the track's own) */
/* a track's player (a kit has none); on a held step's Players pages and its tricks (the dots count its pages), the step's
 * (ed_par: an arp's second page on a step locked to arp) */
static int pl_type(int t)
{
    if (is_aux(t) || is_drum(t))
        return PL_OFF;
    return (pl_lock_page() || ui.in.ed == ED_TRICK ? ed_par(t, TP_PLAYER) : proj.trk[t].par[TP_PLAYER]) % NPL;
}
static int inst_trk(void) { return is_aux(sel_trk()) ? ui.last_inst % NTRK : sel_trk(); }   /* the keys' instrument */
static int band_trk(void) { return mod_sel() ? ui.last_inst % NTRK : inst_trk(); }   /* the Band page's track: always T1-T8 */
static int fx_page(int p) { return p == P_FX1 || p == P_FX2; }
static int fx_pg(int t) { return t == AUX_FX1 ? P_FX1 : P_FX2; }   /* an effect track's own page */
/* the track a page's knobs edit: the FX pages their effect track, Character, Insert 2 and Sends the instrument */
static int page_trk(int p)
{
    return p == P_FX1 ? AUX_FX1 : p == P_FX2 ? AUX_FX2
         : p == P_SENDS || p == P_CHARACTER || p == P_INSERT2 ? inst_trk() : sel_trk();
}
