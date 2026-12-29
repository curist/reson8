/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' tag.c: the tag: track, pattern, scene, the page's dots. A part of pages.c, which says the order. */

/* ------------------------------------------------- tag, footer, cards --- */
static void track_crumb(char *t)
{
    int trk = sel_trk();
    char *e = s_cat(t, TRACK_NAME[trk]);
    if (!is_aux(trk)) {
        e = s_cat(e, S_LIT);
        e = s_cat(e, nm_at(EG_NAME, proj.trk[trk].par[TP_ENGINE] % NENGINE));
    }
    if (pat_none(trk))                               /* ("-": the track stopped in this scene; nothing woven plays) */
        e = s_cat(e, S_LIT_14);
    else if (is_seqt(trk)) {
        e = num_s((uint32_t)cur_pat(trk) + 1u, s_cat(e, S_P_3));
        if (pat_cued(trk))                           /* cued: it comes at the bar */
            e = num_s((uint32_t)seq.pcue[trk] + 1u, s_cat(e, S_NEXT_P));
        if (seq.wv_always >> trk & 1u)               /* its weave plays (PLAYS always): not all it plays is in its steps */
            e = trk_pat(s_cat(e, S_WOVEN_2), wv_from(trk) - 1, wv_pat(trk));
    }
    num_s((uint32_t)cur_scene() + 1u, s_cat(e, S_S_2));
}
/* a track's name and, an instrument's, its engine ("T4 lace"): the start of a page's tag */
static char *trk_eng(char *t, int trk)
{
    char *e = s_cat(t, TRACK_NAME[trk]);
    if (trk >= 0 && trk < NTRK) {
        e = s_cat(e, S_LIT);
        e = s_cat(e, nm_at(EG_NAME, proj.trk[trk].par[TP_ENGINE] % NENGINE));
    }
    return e;
}
/* the open project's stored name for display ("" when none or the default NEW) */
static const char *proj_name_text(char *b)
{
    int i;
    for (i = 0; i < NAME_LEN && proj.name[i]; i++)
        b[i] = proj.name[i];
    b[i] = 0;
    if (!b[0] || s_eq(b, "NEW"))
        b[0] = 0;
    return b;
}
/* the name when it is the Song page's tag having it (not REC held or a step editor's tag) */
static const char *song_tag_name(char *nm)
{
    if (rec_settings() || ui.in.ed || ui.page != P_SONG) {
        nm[0] = 0;
        return nm;
    }
    return proj_name_text(nm);
}
/* track t's sound for the screen: its name, else its engine's */
static text_t track_sound(int t, char nm[NAME_LEN + 1])
{
    memcpy(nm, proj.trk[t].name, NAME_LEN);
    nm[NAME_LEN] = 0;
    return nm[0] ? PLAIN(nm) : nm_at(EG_NAME, proj.trk[t].par[TP_ENGINE] % NENGINE);
}
/* Band's right side (ui/sound.c band_at ..): the picked track's place in its list, the seven rows round it. They walk every
 * preset, a kit of no kit's name against every kit, so the place is looked for again only when what it depends on moved */
#define BAND_ROWS 7
static int trk_entry(int trk);
static int band_at(int *n);
static void band_rows(int16_t *row, int at, int n);
static text_t band_eng_name(int i);
static const char *preset_name(int i, char *t);
static uint8_t band_keep;                            /* the tracks kept, a bit each: neither RANDOMIZE PRESET nor RANDOMIZE
                                                      * T2 TO T8 changes them. In no project and no undo: another
                                                      * project clears it (ui/saves.c after_load) */
static uint8_t band_picked[NTRK];                    /* the role a track's sound was picked under on Band: 1 + RL_*, 0
                                                      * none (ROLE all). It counts while the sound the track has now
                                                      * has that role (ui/sound.c trk_role), so no undo, load or knob has to
                                                      * see to it. Kept and cleared as band_keep is */
static struct { uint8_t role, eng; } band_list[NTRK];   /* the list each track was turned to by hand on Band: 1 + band_role
                                                      * (0: none, it follows the track's sound) and band_eng. It counts
                                                      * while it holds the track's sound (ui/sound.c band_follow). Kept and
                                                      * cleared as band_keep is */
static int rnd_free(int t) { return !(band_keep >> t & 1u) && !is_drum(t) && !is_midi(t); }   /* RANDOMIZE T2 TO T8 may
                                                      * change track t */
static const char OCT_TAG[5][3] = {"-2", "-1", "", "+1", "+2"};   /* TP_OCT's */
static const char *band_oct(int t)                   /* track t's octave as Band shows and says it: "" at 0, and on a kit
                                                      * and a MIDI track, which have none */
{
    return is_drum(t) || is_midi(t) ? "" : OCT_TAG[proj.trk[t].par[TP_OCT] % 5];
}
static uint8_t band_gen;                             /* the presets there are, or the picked track, may be others: counted on */
static struct { uint32_t h, k, p; int16_t at, n; uint8_t f; } band_seen;   /* (k: the key; h, p: with a kit's sounds,
                                                      * as looked for and as last read, f the frame they came) */
#ifdef PLAT_HOST
static uint32_t band_looks;                          /* (the tests' count: how often the place was looked for) */
#endif
static uint32_t band_see(void)                       /* band_seen as it is now; a key for what the list shows */
{
    const int t = band_trk();
    int n;
    const uint8_t *par = proj.trk[t].par;
    char nm[NAME_LEN + 1];
    uint32_t k, h = hash_u(hash_u(2166136261u, (uint32_t)band_gen | (uint32_t)t << 8 | (uint32_t)trk_entry(t) << 16),
                        (uint32_t)ui.band_role | (uint32_t)ui.band_eng << 8 | (uint32_t)ui.preset_own << 16 |
                            (uint32_t)ui.pick_kit << 24);
    k = h = hash_s(hash_u(h, ui.preset_i), track_sound(t, nm));
    for (int i = 0; is_drum(t) && i < NTP; i++)      /* (a kit of no kit's name is found by its sounds) */
        h = hash_u(h, par[i]);
    if (k == band_seen.k && h != band_seen.p) {      /* (its sounds moving, a CC: looked for once still for two frames) */
        band_seen.p = h;
        band_seen.f = (uint8_t)ui.frame;
    }
    if (k != band_seen.k || (h != band_seen.h && (uint8_t)(ui.frame - band_seen.f) >= 2u)) {
        band_seen.k = k;
        band_seen.h = h;
        band_seen.at = (int16_t)band_at(&n);
        band_seen.n = (int16_t)n;
#ifdef PLAT_HOST
        band_looks++;
#endif
    }
    return hash_u(k, (uint32_t)(band_seen.at + 1) | (uint32_t)band_seen.n << 16);
}
static void page_tag(char *t)
{
    char *e;
    *t = 0;
    if (rec_settings()) {
        s_cat(t, S_RECORD_SETTINGS);
        return;
    }
    if (ui.page == P_MOD) {                          /* MOD>P2>S3>T2 cutoff (a step held: >step 5) */
        int l = mod_lane_now();
        e = mod_none() ? s_cat(t, S_MOD_NONE) : num_s((uint32_t)mod_pat_now() + 1u, s_cat(t, S_MOD_P));
        e = num_s((uint32_t)cur_scene() + 1u, s_cat(e, S_S_2));
        if (ui.in.held)
            e = num_s((uint32_t)step_shown(ui.in.held_first) + 1u, s_cat(e, S_STEP_5));
        if (l >= 0)
            mod_tgt_name(lane_mod_tgt(&pats.lane[l]), pats.lane[l].param, s_cat(e, S_LIT_7));
        return;
    }
    /* A kit sound page takes the same selection tag as Steps while a step editor owns it. */
    switch (ui.in.ed ? P_STEPS : ui.page) {
    case P_ARRANGE:                                  /* the track ALGORITHM picked, as Mix's (#108: which engine it is,
                                                  * the lanes left as they are); the MOD track picked: the scene */
        if (mod_sel())
            e = num_s((uint32_t)cur_scene() + 1u, s_cat(t, S_S));
        else {
            track_crumb(t);
            e = t + s_len(t);
        }
        if (seq.cue != 0xFFu && seq.cue != seq.scene)
            num_s((uint32_t)seq.cue + 1u, s_cat(e, S_NEXT_S));
        break;
    case P_BAND: {                                   /* bass 15/22, all -/157 (not in the list), kit 2/9, midi */
        const int trk = band_trk();
        band_see();
        e = s_cat(t, is_drum(trk) || is_midi(trk) ? nm_at(EG_NAME, proj.trk[trk].par[TP_ENGINE])
                     : ui.band_role ? nm_at(RL_NAME, ui.band_role - 1) : T(all));
        if (band_seen.n) {
            e = s_cat(e, S_LIT);
            e = band_seen.at < 0 ? s_cat(e, S_LIT_10) : num_s((uint32_t)band_seen.at + 1u, e);
            num_s((uint32_t)band_seen.n, s_cat(e, S_LIT_21));
        }
        break;
    }
    case P_EUC:
        track_crumb(t);
        if (is_drum(sel_trk()))
            s_cat(s_cat(t + s_len(t), S_LIT_7), TXT(DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]));
        break;
    case P_SONG: {                                   /* (a longer song: the slots shown, 16 to a page, of them all) */
        char nm[NAME_LEN + 1];
        char *s = *song_tag_name(nm) ? s_cat(s_cat(t, nm), ">slots ") : s_cat(t, S_SONG_SLOTS);
        int top = (ui.name_slot <= pats.song.len ? ui.name_slot : pats.song.len) / 16 * 16;
        if (pats.song.len >= 16 && top < pats.song.len) {
            int end = top + 16 < pats.song.len ? top + 16 : pats.song.len;
            e = num_s((uint32_t)end, s_cat(num_s((uint32_t)top + 1u, s), S_LIT_10));
            num_s((uint32_t)pats.song.len, s_cat(e, S_OF));
        } else {
            e = num_s((uint32_t)pats.song.len, s);
            if (top && top >= pats.song.len)        /* (the end cell alone on its page: 16, 32 or 48 slots) */
                s_cat(e, S_END_2);
        }
        break;
    }
    case P_STEPS: case P_BAR: {
        const uint16_t steps = ed_steps();               /* (an editor's selection; the keys down are only its
                                                  * fallback) */
        track_crumb(t);
        if (ui.in.edpg) {
            int lp = ui.in.edpg - 1;
            e = num_s((uint32_t)step_shown(ed_ref()) + 1u, s_cat(t + s_len(t), S_STEP_5));
            if (is_drum(sel_trk()) && (lp == P_ENGINE || lp == P_SUB || lp == P_PLAY || lp == P_PLAY2 || lp == P_ENV ||
                                       lp == P_FILTER || lp == P_SENDS))
                e = s_cat(s_cat(e, S_LIT_7), TXT(DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]));   /* the key the locks reach (its
                                                      * sends too: on a step with two sounds, PRESETS picks) */
            s_cat(s_cat(e, S_LIT_7), page_name_of(lp, sel_trk()));
        } else if (steps & (steps - 1u))               /* several: how many (the knobs show the first's values) */
            s_cat(num_s((uint32_t)__builtin_popcount(steps), s_cat(t + s_len(t), S_LIT_7)), S_STEPS);
        else if (steps) {
            e = num_s((uint32_t)step_shown(ed_ref()) + 1u, s_cat(t + s_len(t), S_STEP_5));
            if (hit_edits(sel_trk(), step_shown(ed_ref())))   /* a kit: the sound its knobs reach */
                s_cat(s_cat(e, S_LIT_7), TXT(DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]));
        }
        if (ui.in.ed == ED_TRICK && !ui.in.edpg && (!is_drum(sel_trk()) || ui.in.chance))
            s_cat(t + s_len(t), ui.in.chance ? S_CHANCES : S_TRICKS);   /* (the first of a held step's ARP pages, the dots
                                                      * after: LOOM 0df6fc9b, 5f622c09) */
        break;
    }
    case P_ENGINE: case P_PLAY: case P_PLAY2: case P_SUB: case P_ENV: case P_FILTER: case P_ENV2: case P_KITF: case P_MENV1:
    case P_MENV2: case P_LFO: case P_LFO2:
        track_crumb(t);
        if (is_drum(sel_trk()))                      /* the key the knobs edit (the kit's own pages: the whole kit) */
            s_cat(s_cat(t + s_len(t), S_LIT_7), ui.page == P_KITF ? T(all_sounds)
                                             : TXT(DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]));
        break;
    case P_SENDS:                                    /* T4 lace>sends: the track and its engine, as elsewhere (#108) */
        e = s_cat(trk_eng(t, inst_trk()), S_SENDS);
        if (is_drum(inst_trk()))                     /* a kit's sends are its keys': the one shown */
            s_cat(s_cat(e, S_LIT_7), TXT(DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]));
        break;
    case P_CHARACTER: case P_INSERT2: case P_FX1: case P_FX2: case P_MASTER2: {   /* T2>drive, FX 2>reverb>PSX hall */
        const int pg = ui.page, ef = slot_ef(pg), st = slot_trk(pg), mode = slot_mode(pg);
        e = s_cat(s_cat(st < 0 ? s_cat(t, "master") : trk_eng(t, st), S_LIT_7), TXT(EFX[ef].name));   /* (T4 lace>drive, #108) */
        if (ef == EF_REVERB)
            s_cat(s_cat(e, S_LIT_7), nm_at(RV_NAME, efx_mode_run(mode)));
        break;
    }
    case P_MASTER: case P_MFILT: case P_MASTER3: case P_GLFO: case P_STATUS:
        s_cat(t, S_ALL_TRACKS);
        break;
    default:
        track_crumb(t);
        break;
    }
}
static void steps_head(int trk, char *nm, char *t);
/* the header tag's "reverb" segment dropped ("FX 2>reverb>PSX space echo" -> "FX 2>PSX space echo"), if it has
 * one. The effect's own name says it, and at "PSX space echo"'s length the segment that went was the send's (0533455) */
static int tag_reverb_dropped(const char *v, char *o)
{
    int i = 0, n = 0, b;
    while (v[i] && v[i] != '>')
        i++;
    if (v[i] != '>')
        return 0;
    b = i + 1;
    if (!(v[b] == 'r' && v[b + 1] == 'e' && v[b + 2] == 'v' && v[b + 3] == 'e' && v[b + 4] == 'r' &&
          v[b + 5] == 'b' && v[b + 6] == '>'))
        return 0;
    for (i = 0; i < b; i++)                       /* the first segment and its '>' */
        o[n++] = v[i];
    for (i = b + 7; v[i]; i++)                    /* and what follows it */
        o[n++] = v[i];
    o[n] = 0;
    return n > 0;
}
static uint32_t tag_drop;                         /* the segments the drawn tag lost (host: expect tagdrop) */
static int lock_page(int p, int trk);
/* the pages SELECT turns now and the one shown, as the dots and the screen reader count them: the button's own (*n, *d as
 * they come), a held step's two, its tricks' one, its locks' (the module's, as ui/input.c's input turns them: the group's
 * pages that hold a lock, so FX's Insert 1, Insert 2 and Sends, an aux track's two), REC's settings one (LOOM 43758e41,
 * which counts FX's as three after P_CHARACTER: ours skip a page with no lock as the turn does) */
static void pages_now(int *n, int *d)
{
    if (ui.in.edpg) {
        const int g = page_group(ui.in.edpg - 1), trk = sel_trk(), gn = group_n(g);
        int c = 0, at = 0;
        for (int j = 0; j < gn; j++)
            if (lock_page(grp_page(g, j), trk)) {
                if (grp_page(g, j) == ui.in.edpg - 1)
                    at = c;
                c++;
            }
        *n = c, *d = at;
    } else if (step_held())
        *n = 2, *d = ui.in.held_pg;
    if (ui.in.ed == ED_TRICK || rec_settings())
        *n = ui.in.ed == ED_TRICK && !rec_settings() ? 2 : 1, *d = ui.in.ed == ED_TRICK && ui.in.chance;   /* (tricks, their chances) */
    if ((ui.in.ed == ED_TRICK || pl_lock_page()) && !is_drum(sel_trk()) && !rec_settings()) {   /* a held step's ARP: its
                                                  * tricks, their chances, then its Players pages with knobs for its
                                                  * player (ui.c's ring; LOOM 0df6fc9b, 5f622c09) */
        *n = 2, *d = ui.in.ed == ED_TRICK && ui.in.chance;
        for (int pg = P_PLAYERS; pg <= P_PLAYERS3; pg++)
            if (tp_page_param(pg, 0, sel_trk()) >= 0) {
                if (ui.in.edpg == pg + 1)
                    *d = *n;
                ++*n;
            }
    }
}
/* step record on a play page or Band: the cursor's bar as 16 cells in the tag's place (over the picture it covered the
 * conductor's tracks and more, and stayed there after REC), so the keys' writes are not blind. 1: it is shown */
static int rec_strip(void)
{
    const int trk = sel_trk(), b = ui.cursor / 16;
    const tpat_t *tp;
    uint32_t h;
    if (!ui.rec_armed || playing() || !is_seqt(trk) ||
        (ui.page != P_BAND && (ui.page < P_ENGINE || ui.page > P_PLAYERS3)))
        return 0;
    tp = tpat(trk);
    h = hash_u(hash_u(2166136261u, 0x55u), (uint32_t)ui.cursor | (uint32_t)trk << 8 | (uint32_t)LARGE << 16);
    h = hash_u(h, (uint32_t)tp_len(tp));
    for (int i = 0; i < 16; i++)
        h = hash_u(h, !step_empty(pst(tp, b * 16 + i)));
    if (h == ui.sig[3])
        return 1;
    ui.sig[3] = h;
    cv_begin(240, TAG_H, K_BG);
    for (int i = 0; i < 16; i++) {
        const int st = b * 16 + i;
        const int32_t x = 1 + i * 15, y = (TAG_H - 10) / 2;
        const uint16_t c = st >= tp_len(tp) ? K_BG : !step_empty(pst(tp, st)) ? K_TINT : K_PANEL;   /* (as Steps) */
        cv_round(x, y, 13, 10, 2, c);
        if (st == ui.cursor)
            cv_frame(x - 1, y - 1, 15, 12, 3, K_REC, c), cv_frame(x, y, 13, 10, 2, c == K_PANEL ? c : K_BG, c);
    }
    cv_blit(0, TAG_Y);
    return 1;
}
#ifdef PLAT_HOST
static int strip_shown;                              /* the strip is in the tag's place (host: expect recstrip) */
#endif
static void draw_tag(void)
{
    char t[80], *v = t;
    int g = page_group(ui.page), n = group_n(g), d = grp_index(ui.page);
    int32_t r = 239, x, w;
    uint32_t h;
    int big = band != &BANDS[0], st = big && steps_page(ui.page) && is_seqt(sel_trk()) && sel_trk() != AUX_WEAVE;
    char nm[NAME_LEN + 2], hd[48], pn[NAME_LEN + 1];
    int nb = 0, pb = -1, ny = big ? 1 : -2;
#ifdef PLAT_HOST
    strip_shown = rec_strip();
    if (strip_shown)
        return;
#else
    if (rec_strip())
        return;
#endif
    if (rec_settings())
        big = st = 0;                                /* the alternate band normally puts bars or scenes here */
    pages_now(&n, &d);
    page_tag(t);
    if (*song_tag_name(pn))                          /* (a named Song tag: y -1 keeps parentheses' first row at 0) */
        ny = big ? 1 : -1;
    h = hash_s(hash_u(2166136261u, ui.page | (uint32_t)n << 8 | (uint32_t)big << 7 | (uint32_t)(d + 1) << 16), t);
    if (big && ui.page == P_ARRANGE) {               /* (the scenes there: which, cued, their use) */
        h = hash_u(h, (uint32_t)cur_scene() | (uint32_t)seq.cue << 8 | (uint32_t)(seq_cue_left(&seq) + 1) << 16 |
                          (uint32_t)(ui.scene_pg & 1) << 30);
        h = hash_u(h, seq.cue_end);
        for (int i = 0; i < NSCENE; i++)
            h = hash_u(h, pats.scene[i].used);
    }
    if (st) {                                        /* large type, Steps: the sound and the bars here */
        const tpat_t *tp = tpat(sel_trk());
        steps_head(sel_trk(), nm, hd);
        nb = (tp_len(tp) + 15) / 16;
        pb = playing() ? drawn.step[sel_trk()] / 16 : -1;
        h = hash_s(hash_s(hash_u(h, (uint32_t)nb | (uint32_t)(pb + 1) << 8 | (uint32_t)ui.in.bar << 16), nm), hd);
    }
    if (h == ui.sig[3])
        return;
    ui.sig[3] = h;
    cv_begin(240, TAG_H, K_BG);
    if (n > 1) {
        r -= n * 9 - 3;
        for (int i = 0; i < n; i++)
            cv_round(r + i * 9, big ? 9 : 3, 6, 6, 3, i == d ? K_TEXT : K_LINE);
        r -= 8;
    }
    tag_drop = 0;
    if (big && ui.page == P_ARRANGE) {
        int sc = cur_scene(), cue = seq.cue, left = seq_cue_left(&seq);
        char q[24], *e;
        for (int i = NSCENE - 1; i >= 0; i--) {      /* the 32 scenes, two rows of 16 (used: dim; this: bright) */
            int32_t dx = r - 96 + (i % 16) * 6, dy = 4 + (i / 16) * 8;
            cv_round(dx, dy, 5, 5, 1, pats.scene[i].used ? (i == sc ? K_NOW : K_DIM) : K_LINE);
            if (i == cue && cue != sc)
                ui_fr(dx, dy, 5, HFR(5, 1, CK_TEXT, CK_BG));
        }
        ui_r(r - 100, 4 + (ui.scene_pg & 1) * 8, 2, HRC(5, 0, CK_TEXT));   /* (the white keys' 16, OCT: marked at the left) */
        e = num_s((uint32_t)sc + 1u, s_cat(q, S_SCENE_4));
        if (cue != 0xFF && cue != sc) {              /* a scene cued: to which, when (beats left; the pattern's end) */
            e = num_s((uint32_t)cue + 1u, s_cat(e, S_LIT_15));
            if (left >= 0)
                s_cat(num_s((uint32_t)(left + 4) / 4, s_cat(e, S_IN)), "");
            else if (seq.cue_end)
                s_cat(e, S_AT_END);
        }
        text_fit(1, cap_y(0, TAG_H, &FONT_S), &FONT_S, q, r - 104, cue != 0xFF && cue != sc ? K_TEXT : K_DIM);
        cv_blit(0, TAG_Y);
        return;
    }
    if (st) {
        const int g = ui.in.bar / NBAR * NBAR;          /* (the four bars of the group shown: 1-4, 5-8 ..) */
        for (int b = g + NBAR - 1; b >= g; b--) {    /* the bars, right to left before the dots */
            uint16_t c = b < nb ? K_DIM : K_LINE, f = b == pb ? K_NOW : c;
            char q[4];
            r -= 20;
            cv_round(r, 2, 18, 20, 4, f);
            if (b == ui.in.bar)
                cv_frame(r, 2, 18, 20, 4, K_SEL, f);
            num_s((uint32_t)b + 1u, q);
            text_c(r + 9, cap_y(2, 20, &FONT_XS), &FONT_XS, q, f == K_LINE ? K_TEXT : K_BG);
        }
        x = 2;                                       /* (2: a j's tail starts before its place) */
        const int32_t hw = hd[0] ? text_w(&FONT_S, hd) + 8 : 0;   /* (the note whole, the name in what is left: SEQ's
                                                      * third page's dot cut C4 to C) */
        if (nm[0])
            x = ui_tf(x, cap_y(0, TAG_H, &FONT_S), nm, FWCAP(FT_S, r - 6 - x - hw < 80 ? (r - 6 - x - hw > 24 ? r - 6 - x - hw : 24) : 80, CK_TEXT, 0)) + 8;
        if (hd[0])
            ui_tf(x, cap_y(0, TAG_H, &FONT_S), hd, FWCAP(FT_S, r - 6 - x, CK_DIM, 0));
        cv_blit(0, TAG_Y);
        return;
    }
    {   /* "reverb" between the send's name and its effect is the one segment the page itself already says: it goes
         * before the send's own name does */
        char q[64];
        if (s_len(v) < sizeof q && tag_reverb_dropped(v, q) && segs_w(&FONT_XS, q) <= r)
            for (int i = 0; (v[i] = q[i]) != 0; i++)
                ;
    }
    while ((w = segs_w(&FONT_XS, v)) > r && *v) {
        char *c = v;
        while (*c && *c != '>')
            c++;
        if (*c)
            v = c + 1;
        else
            v[s_len(v) - 1] = 0;
        tag_drop++;
    }
    x = r - w;
    segs(x, ny, &FONT_XS, v, K_TEXT);
    if (x >= 32)
        ui_r(0, big ? 12 : 6, x - 8, HRC(1, 0, CK_LINE));
    cv_blit(0, TAG_Y);
}

/* the footer: what the keys do here; a list, a question, a card: what does what */
/* a slot page's hint: PRESET the catalog, then what SEL has: the effect's extras by their own words, and a send's
 * filter beside them. Three items fit the line (the delay's five do not: the keys' line goes) */
