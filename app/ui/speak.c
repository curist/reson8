/* SPDX-License-Identifier: MPL-2.0 */
/* The input's speak.c: the screen reader. A part of ui.c, which says the order. */

/* ------------------------------------------------------ screen reader --- */
#define SP_IN_MS 400u
static struct {
    uint32_t page, trk, kh[4], lh, nh;
    int16_t tempo;
    int8_t playing;
    uint8_t started, step, scene;
} sp PLAT_POOL;
static char sp_buf[ANN_MAX + 1] PLAT_POOL;
static uint32_t sp_n;
static void sp_cat(const char *s)
{
    while (s && *s && sp_n < ANN_MAX)
        sp_buf[sp_n++] = *s++;
    sp_buf[sp_n] = 0;
}
static __attribute__((noinline)) void sp_cat_b(uint16_t off)
{
    if (sp_n <= ANN_MAX)
        sp_n = (uint32_t)(bpe_cat_n(sp_buf + sp_n, off, ANN_MAX + 1u - sp_n) - sp_buf);
}
static void sp_int(int v)
{
    char b[12];
    if (v < 0) {
        sp_cat_b(S_MINUS);
        v = -v;
    }
    num_s((uint32_t)v, b);
    sp_cat(b);
}
static void sp_end(const char *s)
{
    while (sp_n && sp_buf[sp_n - 1] == ' ')
        sp_n--;
    sp_buf[sp_n] = 0;
    if (sp_n && sp_buf[sp_n - 1] != '.' && sp_buf[sp_n - 1] != '?' && sp_buf[sp_n - 1] != ':' && sp_buf[sp_n - 1] != ',')
        sp_cat(s);   /* (after a comma: a space, no stop: a help card's first line ending mid-sentence; LOOM 44dbf976) */
    else if (sp_n)
        sp_cat_b(S_LIT);
}
static void sp_text(const char *s)
{
    for (; s && *s && sp_n < ANN_MAX; s++)
        if (*s == '>' || *s == '|')
            sp_cat_b(S_LIT_2);
        else if (*s != ' ' || (sp_n && sp_buf[sp_n - 1] != ' '))
            sp_buf[sp_n++] = *s;
    while (sp_n && sp_buf[sp_n - 1] == ' ')
        sp_n--;
    sp_buf[sp_n] = 0;
}
static void sp_note(const char *s)
{
    int k = 1, ok = s[0] >= 'A' && s[0] <= 'G';
    if (ok && (s[1] == '#' || s[1] == 'b'))
        k = 2;
    for (int j = k; ok && s[j]; j++)
        ok = (s[j] >= '0' && s[j] <= '9') || (s[j] == '-' && j == k);
    if (!ok || !s[k]) {
        sp_text(s);
        return;
    }
    sp_buf[sp_n < ANN_MAX ? sp_n++ : sp_n] = s[0];
    sp_buf[sp_n] = 0;
    if (k == 2)
        sp_cat(s[1] == '#' ? " sharp" : " flat");
    sp_cat(s[k] == '-' ? " minus " : " ");
    sp_cat(s + k + (s[k] == '-'));
}
static void sp_msg(const char *a, const char *b, uint32_t flags)
{
    char t[100];
    uint32_t i, k = 0;
    if (!ann_on())
        return;
    for (i = 0; i < 48u && a && a[i]; i++)
        t[k++] = a[i];
    if (b && b[0] && k)
        t[k++] = ' ';
    for (i = 0; i < 48u && b && b[i]; i++)
        t[k++] = b[i];
    while (k && t[k - 1] == '.')
        k--;
    t[k] = 0;
    sp_n = 0;
    sp_text(t);
    ann_say(sp_buf, 0, flags);
    sp_said = 1;
}
static void sp_value(const knob_t *k)
{
    const char *v = k->val;
    if (s_eq(v, "-")) {
        sp_cat_b(S_NONE);
        return;
    }
    if (v[0] == '*') {                            /* (the lock editor's: a lock on a knob its mode makes inert) */
        sp_cat_b(S_LOCKED);
        sp_text(v + 1);
        return;
    }
    if (k->name && s_eq(k->name, "pan")) {
        if (v[0] == 'C' && !v[1])
            sp_cat_b(S_CENTER);
        else if (v[0] == 'L' || v[0] == 'R') {
            sp_cat(v[0] == 'L' ? "left " : "right ");
            sp_cat(v + 1);
        } else
            sp_text(v);
        return;
    }
    sp_note(v);
}
static void sp_knob(const knob_t *k)
{
    sp_text(k->name);
    sp_cat_b(S_LIT);
    sp_value(k);
}
static void sp_parts(const char *s)
{
    while (*s) {
        uint32_t n = 0, c = ctl_len(s), colon = 0;
        while (s[n] && s[n] != '|')
            n++;
        for (uint32_t j = c; j < n; j++)
            colon |= s[j] == ':';
        if (c) {
            for (uint32_t a = 0, j = 0; j <= c; j++)
                if (j == c || (s[j] == '+' && !(j == 3 && s[0] == 'O'))) {
                    char w[8];
                    uint32_t m = j - a < 7u ? j - a : 7u;
                    for (uint32_t q = 0; q < m; q++)
                        w[q] = s[a + q];
                    w[m] = 0;
                    if (a)
                        sp_cat_b(S_AND);
                    sp_cat(s_eq(w, "KEYS") ? "keys" : s_eq(w, "WHITE") ? "white keys" : s_eq(w, "BLACK") ? "black keys"
                           : s_eq(w, "PRESET") ? "PRESETS" : s_eq(w, "KNOBS") ? "knobs" : w);
                    a = j + 1;
                }
            if (!colon)
                sp_cat_b(S_LIT_3);
        }
        for (uint32_t j = c; j < n && sp_n < ANN_MAX; j++)
            sp_buf[sp_n++] = s[j];
        sp_buf[sp_n] = 0;
        sp_end(". ");
        s += n;
        if (*s == '|')
            s++;
    }
}
static void sp_page(void)
{
    int g = page_group(ui.page), n = group_n(g), d = grp_index(ui.page), any = 0;
    char t[80];
    knob_t k[4];
    pages_now(&n, &d);
    sp_cat(page_title());
    if (n > 1) {
        sp_cat_b(S_PAGE);
        sp_int(d + 1);
        sp_cat_b(S_OF);
        sp_int(n);
    } else
        sp_cat_b(S_PAGE_2);
    if (ui.page == P_BAND) {                         /* T3 rubber, octave +1, kept: its tag names no track */
        const int trk = band_trk();
        sp_end(". ");
        sp_cat(TRACK_NAME[trk]);
        sp_cat_b(S_LIT);
        sp_text(track_sound(trk, t));
        if (*band_oct(trk)) {
            sp_cat_b(S_OCTAVE_3);
            sp_cat(band_oct(trk));
        }
        if (band_keep >> trk & 1u)
            sp_cat_b(S_KEPT_3);
    }
    page_tag(t);
    if (*t) {
        sp_cat(". ");
        sp_text(t);
    }
    page_knobs(k);
    for (int i = 0; i < 4; i++)
        if (k[i].name) {
            sp_cat_b(any++ ? S_LIT_2 : S_LIT_4);
            sp_knob(&k[i]);
        }
    if (sel_trk() == AUX_BRAIN && (ui.page == P_ENGINE || ui.page == P_PLAY || ui.page == P_SUB)) {   /* (as
                                                  * draw_brain: a named chord, the key and scale, then the tones) */
        uint8_t nt[SN];
        const uint32_t chord = seq.brain_chord;
        int nn = 0, root = 0, sh;
        for (int i = 0; i < SN; i++)
            if (chord >> (8 * i) & 0xFFu)
                nt[nn++] = (uint8_t)(chord >> (8 * i));
        sh = brain_headline_shape(nt, nn, &root);
        sp_cat(". ");
        if (sh) {
            sp_cat(NOTE_NAME[root]);
            sp_cat(CH_SUF[sh - 1]);
            sp_cat(" in ");
        }
        sp_cat(NOTE_NAME[seq.brain_key % 12]);
        sp_cat_b(S_LIT);
        sp_cat(BS_NAME[seq.brain_scale % NBS]);
        for (int i = 0; i < nn; i++) {
            sp_cat_b(i ? S_LIT : S_LIT_2);
            sp_cat(NOTE_NAME[nt[i] % 12]);
        }
    }
}
static void sp_state(void)
{
    sp_cat_b(playing() ? S_PLAYING : S_STOPPED);
    if (rec_live())
        sp_cat_b(S_RECORDING_2);
    if (ui.rec_armed)
        sp_cat_b(S_STEP_RECORD_2);
    sp_cat_b(S_TEMPO);
    sp_int((int)(proj.tempo_x10 / 10u));
    sp_cat_b(S_SCENE);
    sp_int(cur_scene() + 1);
}
static void sp_main(void)
{
    int trk = sel_trk();
    if (ui.page == P_EUC && pat_none(trk)) {     /* (ours, seam 20: "-" as Steps says; PRESET picks the pattern here) */
        sp_cat_b(S_NO_PATTERN_3);
        sp_cat(TRACK_NAME[trk]);
        sp_cat_b(S_IS_STOPPED_IN_THIS_SCENE_TURN_PRESET_TO_CHOOSE);
    } else if (ui.page == P_EUC && is_seqt(trk) && !is_aux(trk)) {   /* (as its page shows: how many over how many) */
        const int n = eu_len(trk), k = eu_get(trk, EU_PULSES) < n ? eu_get(trk, EU_PULSES) : n;
        if (is_drum(trk)) {
            sp_cat(DL_SOUND_NAME[ui.in.dsound % DL_NSOUND]);
            sp_cat_b(S_LIT_4);
        }
        if (k) {
            sp_int(k);
            sp_cat_b(S_OF);
            sp_int(n);
            sp_cat_b(S_SPREAD_ACROSS_YOUR_PATTERN);
        } else
            sp_cat_b(S_OFF_TURN_PULSES_TO_ADD_HITS);
    } else if (ui.page == P_EUC) {                 /* (as its page says: not a track with a Euclid) */
        sp_cat_b(S_EUCLID_WORKS_ON_T1_TO_T8);
    } else if (steps_page(ui.page) && pat_none(trk)) {  /* (as its page says: "No pattern", why, what to do) */
        sp_cat_b(S_NO_PATTERN_3);
        sp_cat(TRACK_NAME[trk]);
        sp_cat_b(S_IS_STOPPED_IN_THIS_SCENE_TURN_KNOB_1_TO_CHOOSE);
    } else if (steps_page(ui.page) && is_seqt(trk)) {
        const tpat_t *tp = tpat(trk);
        int n = 0;
        sp_cat_b(S_STEPS_ON);
        for (int s = 0; s < tp_len(tp); s++)
            if (step_on(pst(tp, s), trk) && n < 16) {
                if (n++)
                    sp_cat_b(S_LIT_2);
                sp_int(s + 1);
            }
        if (!n)
            sp_cat_b(S_NONE);
    } else if (ui.page >= P_PLAYERS && ui.page <= P_PLAYERS3 && trk < NTRK && !is_drum(trk)) {   /* (on request: the
                                                  * notes the track holds now, not every arp note) */
        int n = 0;
        if (is_midi(trk))
            sp_cat_b(S_SENT_2);
        for (int i = 0; i < 128; i++)
            if (pl_on(i)) {
                char b[8];
                if (n++)
                    sp_cat_b(S_LIT_2);
                note_name(i, b);
                sp_cat(b);
            }
        if (!n)
            sp_cat_b(S_NONE);
    } else if (ui.page == P_MOD) {               /* the lane picked: which, glide or step, its values' steps */
        const int l = mod_lane_now();
        char t[24];
        int n = 0;
        if (l < 0) {
            sp_cat_b(mod_none() ? S_NO_MOD_PATTERN_IN_THIS_SCENE_KNOB_1_PICKS_ONE : S_NO_LANES);
            return;
        }
        mod_tgt_name(lane_mod_tgt(&pats.lane[l]), pats.lane[l].param, t);
        sp_text(t);
        sp_cat_b(S_LIT_2);
        sp_cat(LANE_SHAPE_NAME[lane_shape(&pats.lane[l])]);
        sp_cat_b(S_VALUES_ON);
        for (int s = 0; s < md_len(&pats.mod[mod_pat_now()]); s++)
            if (n < 16 && mval(l, s) != LOCK_NONE) {
                if (n++)
                    sp_cat_b(S_LIT_2);
                sp_int(s + 1);
            }
        if (!n)
            sp_cat_b(S_NONE);
    } else if (ui.page == P_MIX) {               /* the mixer's: muted, wet only, the solo */
        static const uint16_t H[3] = {S_SOLO_3, S_MUTED_AT_THE_MIXER, S_WET_ONLY_2};
        for (int st = 0; st < 3; st++) {
            int n = 0;
            for (int t = 0; t < NTRK; t++)
                if (st ? proj.mixm[t] == st : ui.solo >> t & 1u) {
                    sp_cat_b(n++ ? S_LIT_2 : H[st]);
                    sp_cat(TRACK_NAME[t]);
                }
            if (n)
                sp_cat(". ");
        }
        for (int t = 0; t < NTRK; t++)           /* a kit's keys muted there */
            if (is_drum(t) && mix_keys(t)) {
                sp_cat(TRACK_NAME[t]);
                sp_cat_b(S_KEYS_MUTED);
                for (int i = 0, n = 0; i < NDRUM; i++)
                    if (mix_keys(t) >> i & 1) {
                        if (n++)
                            sp_cat_b(S_LIT_2);
                        sp_cat(DL_SOUND_NAME[i]);
                    }
                sp_cat(". ");
            }
    } else if (ui.page == P_ARRANGE) {
        int n = 0;
        sp_cat_b(S_MUTED_2);
        for (int t = 0; t <= MOD_BIT; t++)
            if (seq.mute >> t & 1u) {
                if (n++)
                    sp_cat_b(S_LIT_2);
                sp_cat(t == MOD_BIT ? "MOD" : TRACK_NAME[t]);
            }
        if (!n)
            sp_cat_b(S_NONE);
    } else if (ui.page == P_ENGINE && !is_aux(trk)) {
        sp_cat_b(S_ENGINE_2);
        sp_cat(EG_NAME[proj.trk[trk].par[TP_ENGINE] % NENGINE]);
    } else if (ui.page == P_STATUS) {
        sp_cat_b(S_AUDIO_LOAD);
        sp_int((int)plat_cpu_pct());
        sp_cat_b(S_PERCENT_VOICES);
        sp_int(eng_voices);
        if (eng_voices_max < NVOICE) {           /* the rest of the page: the guard's limits, the peak since last said */
            sp_cat_b(S_OF);
            sp_int(eng_voices_max);
        }
        sp_cat_b(S_PEAK);
        sp_int((int)status_peak);
        status_peak = 0;
        sp_cat_b(S_PERCENT_GUARD_TRIPS);
        sp_int((int)eng_guard_count);
        sp_cat_b(S_DROPOUTS);
        sp_int((int)plat_xruns());
        sp_cat_b(S_UNDO_2);                       /* (local fork) the levels held, of UNDO_N */
        sp_int(uh_nst - uh_undone);
        sp_cat_b(S_REDO_2);
        sp_int(uh_undone);
        sp_cat_b(S_OF);
        sp_int(UNDO_N);
    }
}
static int sp_list(void) { return lst.open && lst.n && !ui.card; }
static void sp_row(void)
{
    int i = lst.sel, n = 0, at = 0;
    const char *v = lst.row[i].val, *sec = 0;
    for (int r = 0; r < lst.n; r++)              /* N of M: the rows, not the sections' names */
        if (lst.row[r].kind != LK_HEAD) {
            n++;
            at += r <= i;
        } else if (r < i)
            sec = lst.row[r].u.name;
    if (sec && sec != list_sec) {                /* a section entered: its name first */
        sp_text(sec);
        sp_end(". ");
    }
    list_sec = sec;
    if (lst.row[i].kind == LK_KNOB) {
        knob_t kb;
        memset(&kb, 0, sizeof kb);
        kb.name = lst.row[i].u.name;
        s_cat(kb.val, v);
        sp_knob(&kb);
    } else {
        char nb[BPE_STR_MAX + 1];
        sp_text(row_name(i, nb));
        if (*v) {
            sp_cat_b(S_LIT);
            sp_text(v);
        }
        if (lst.row[i].off)
            sp_cat_b(S_NOT_AVAILABLE);
        else if (lst.row[i].kind == LK_ACTION)
            sp_cat_b(S_ACTION);
        else if (lst.row[i].kind == LK_MENU)
            sp_cat_b(S_MENU);
    }
    sp_cat_b(S_LIT_2);
    sp_int(at);
    sp_cat_b(S_OF);
    sp_int(n);
}
static void sp_front(int all)
{
    sp_n = 0;
    sp_buf[0] = 0;
    if (ui.ask) {
        sp_text(ui.ask_q);
        sp_end(". ");
        char p[BPE_STR_MAX + 1];
        sp_parts(bpe_str(S_SEL_YES_HOME_NO, p));
    } else if (ui.card) {
        int c = card_find(ui.card - 1);
        char cb[CARD_BUF_MAX];
        const char *ct = 0, *c1 = 0, *c2 = 0;
        sp_cat(BTN_LABEL[(ui.card - 1) % NB]);
        sp_cat_b(S_BUTTON);
        if (c >= 0) {
            card_unpack(c, cb, &ct, &c1, &c2);
            sp_end(". ");
            sp_cat(ct);
            sp_end(". ");
            sp_cat(c1);
            if (c2) {
                sp_end(". ");
                sp_cat(c2);
            }
        }
    } else if (sp_list()) {
        sp_text(list_title());
        sp_cat_b(S_LIST_2);
        if (lst.bt && lst.row[0].kind == LK_NOTE) {   /* (what to do first) */
            char nb[BPE_STR_MAX + 1];
            sp_text(row_name(0, nb));
            sp_end(". ");
            if (lst.sel == 0)
                return;
        }
        sp_row();
        return;
    } else {
        sp_page();
        if (all) {
            sp_end(". ");
            sp_state();
            sp_end(". ");
            sp_main();
        }
    }
    sp_end(".");
    while (sp_n && sp_buf[sp_n - 1] == ' ')
        sp_n--;
    sp_buf[sp_n] = 0;
}
static void sp_controls(void)
{
    char t[80];
    sp_n = 0;
    sp_buf[0] = 0;
    if (ui.ask || ui.card)
        return;
    page_footer(t);
    sp_parts(t);
    if (!sp_list()) {
        enc_line(t);
        sp_parts(t);
    }
    while (sp_n && sp_buf[sp_n - 1] == ' ')
        sp_n--;
    sp_buf[sp_n] = 0;
}
static uint32_t sp_page_sig(void)
{
    uint32_t h = hash_u(2166136261u, ui.page);
    h = hash_u(h, (uint32_t)sp_list() | (uint32_t)ui.card << 3 | (uint32_t)ui.ask << 8 | (uint32_t)ui.in.edpg << 12 |
                      (uint32_t)(ui.in.held != 0) << 16 | (uint32_t)ui.in.ed << 17 | (uint32_t)(ui.in.sel != 0) << 19 |
                      (uint32_t)lst.bt << 20 | (uint32_t)ui.in.held_pg << 21);
    h = hash_u(h, (uint32_t)ed_steps() | (uint32_t)ed_ref() << 16);   /* (the selection's steps and its reference: the
                                                  * crumb names a step, counts them or moves) */
    if (ui.page == P_SONG) {                          /* the Song page tag names the open project's slot/name */
        char nm[NAME_LEN + 1];
        h = hash_s(h, song_tag_name(nm));
    }
    return ui.ask ? hash_s(h, ui.ask_q) : h;
}
static uint32_t sp_trk_sig(void)                 /* (ours, S40) the Lanes page: the lane picked, its words again */
{
    if (ui.page == P_MOD)
        return hash_u(2166136261u, (uint32_t)(mod_lane_now() + 1));
    return ui.page >= P_BAND && ui.page <= P_MIX ? hash_u(2166136261u, (uint32_t)sel_trk()) : 0u;
}
static uint32_t sp_knob_sig(const knob_t *k) { return k->name ? hash_s(hash_s(2166136261u, k->name), k->val) : 0u; }
static uint32_t sp_row_sig(void)
{
    if (!sp_list())
        return 0;
    { char nb[BPE_STR_MAX + 1];
      return hash_s(hash_s(hash_u(2166136261u, lst.sel), row_name(lst.sel, nb)), lst.row[lst.sel].val); }
}
static uint32_t sp_note_sig(void)                /* a Bluetooth list's first line (it changes as the scan goes) */
{
    { char nb[BPE_STR_MAX + 1];
      return lst.open && lst.bt && lst.n && lst.row[0].kind == LK_NOTE ? hash_s(2166136261u, row_name(0, nb)) : 0u; }
}
static void sp_snap(void)
{
    knob_t k[4];
    page_knobs(k);
    for (int i = 0; i < 4; i++)
        sp.kh[i] = sp_knob_sig(&k[i]);
    if (lst.open)
        list_build();
    sp.lh = sp_row_sig();
    sp.nh = sp_note_sig();
    sp.page = sp_page_sig();
    sp.trk = sp_trk_sig();
    sp.tempo = (int16_t)(proj.tempo_x10 / 10u);
    sp.scene = (uint8_t)cur_scene();
}
static int sp_knobs_changed(int input)
{
    knob_t k[4];
    uint32_t now = plat_ms();
    int any = 0;
    page_knobs(k);
    sp_n = 0;
    sp_buf[0] = 0;
    for (int i = 0; i < 4; i++) {
        uint32_t h = sp_knob_sig(&k[i]);
        if (h == sp.kh[i])
            continue;
        sp.kh[i] = h;
        if (!k[i].name || !(input || (ui.touched == i && (int32_t)(ui.touch_until - now) > 0)))
            continue;
        if (any++)
            sp_cat_b(S_LIT_2);
        sp_knob(&k[i]);
    }
    return any;
}
static void speak(void)
{
    uint32_t now = plat_ms(), pg, tr;
    int where = ann_where(), said = sp_said, input = now - sp_in_t < SP_IN_MS;
    sp_said = 0;
    if (!ann_on()) {
        sp.started = 0;
        sp.step = 0;
        return;
    }
    if (!sp.started || where) {
        sp.started = 1;
        sp.playing = (int8_t)playing();
        sp_snap();
        sp_front(1);
        ann_say(sp_buf, 0, ANN_NOW);
        sp.step = 1;
        return;
    }
    if (sp.step) {
        sp_controls();
        sp.step = 0;
        if (sp_n)
            ann_say(sp_buf, 0, 0);
    }
    if (playing() != sp.playing) {
        sp.playing = (int8_t)playing();
        ann_say(playing() ? (seq.count_in ? "Play, count-in" : "Play") : "Stop", 0, said ? 0 : ANN_NOW);
    }
    if (cur_scene() != sp.scene) {
        sp.scene = (uint8_t)cur_scene();
        sp_n = 0;
        sp_cat_b(S_SCENE_2);
        sp_int(sp.scene + 1);
        ann_say(sp_buf, 0, 0);
    }
    pg = sp_page_sig();
    tr = sp_trk_sig();
    if (said) {
        if (pg != sp.page && !ui.ask) {
            sp_front(0);
            ann_later(sp_buf, 0, 200u, now);
        } else if (pg == sp.page && tr == sp.trk && !ui.ask && !ui.card && !sp_list() && input && sp_knobs_changed(0))
            ann_later(sp_buf, 0, 120u, now);
        sp_snap();
        return;
    }
    if (pg != sp.page || tr != sp.trk) {
        int at_once = (ui.ask || ui.card) && pg != sp.page;
        sp_snap();
        sp_front(0);
        if (at_once)
            ann_say(sp_buf, 0, ANN_NOW);
        else
            ann_later(sp_buf, ANN_NOW, 200u, now);
        sp.step = 0;
        return;
    }
    if (ui.ask || ui.card)
        return;
    if (home_held()) {                           /* the tempo, else a knob HOME shifts (knit's osc 2 fine) */
        int tempo = (int)(proj.tempo_x10 / 10u), knobs = sp_knobs_changed(input);
        if (tempo != sp.tempo) {
            sp.tempo = (int16_t)tempo;
            sp_n = 0;
            sp_cat_b(S_TEMPO_2);
            sp_int(tempo);
            ann_later(sp_buf, ANN_NOW, 120u, now);
        } else if (knobs)
            ann_later(sp_buf, ANN_NOW, 120u, now);
        return;
    }
    sp.tempo = (int16_t)(proj.tempo_x10 / 10u);
    if (sp_list()) {
        uint32_t h;
        list_build();
        uint32_t nh = sp_note_sig();
        h = sp_row_sig();
        if (h != sp.lh || nh != sp.nh) {         /* the row picked, and a Bluetooth list's first line as it changes */
            sp_n = 0;
            sp_buf[0] = 0;
            if (nh != sp.nh && nh) {
                char nb[BPE_STR_MAX + 1];
                sp_text(row_name(0, nb));
                sp_end(". ");
            }
            if (h != sp.lh && lst.row[lst.sel].kind != LK_NOTE)
                sp_row();
            sp.lh = h;
            sp.nh = nh;
            ann_later(sp_buf, ANN_NOW, 120u, now);
        }
        return;
    }
    if (sp_knobs_changed(input))
        ann_later(sp_buf, ANN_NOW, 120u, now);
}

#ifdef PLAT_HOST
static void sp_print(const char *kind, const char *t) { printf("%s\t%s\n", kind, t); }
static void dump_rows(int sm, int depth)          /* (speak_dump: a list's rows, then its submenus' rows) */
{
    uint8_t sub[12];
    int n = 0;
    lst.sub = (uint8_t)sm;
    list_build();
    list_sec = 0;
    for (int r = 0; r < lst.n; r++) {
        if (lst.row[r].kind == LK_HEAD)
            continue;
        if (lst.row[r].kind == LK_MENU && n < 12)
            sub[n++] = lst.row[r].id;
        lst.sel = (uint8_t)r;
        sp_n = 0;
        sp_row();
        sp_print("ROW", sp_buf);
    }
    for (int i = 0; i < n && depth < 3; i++)
        dump_rows(sub[i], depth + 1);
}
static void speak_dump(void)
{
    static const char *const MSG[][2] = {
        {"SAVED", 0}, {"NOT SAVED", "flash error 7"}, {"UNDO", "T1 P1"}, {"REDO", "T1 P1"}, {"NOTHING TO UNDO", 0},
        {"NOTHING TO REDO", 0}, {"COUNT-IN", "then recording"}, {"RECORDING", "press REC to stop"}, {"RECORDING", "play a note to start"}, {"SOLO", "T1"}, {"PLAY FROM BAR", "2"},
        {"SOLO OFF", 0}, {"RECORDING", "play to start"},
        {"RECORD OFF", 0}, {"STEP RECORD", "play to add notes"},
        {"LENGTH", "to step 4"}, {"NUDGE", "+2"}, {"MOVED", "step 18"}, {"NOTHING TO MOVE", 0}, {"NOT ON THIS STEP", "snare"},
        {"CAN'T MOVE", "clear locks first"}, {"CAN'T MOVE", "NO ROOM"}, {"CAN'T LOAD", "clear locks first"}, {"LOCKS FULL", "some locks left out"},
        {"NO LANE LEFT", "clear locks first"}, {"LOCKS CLEARED", 0}, {"NEW SCENE", "S3"}, {"MUTED", "T1"}, {"UNMUTED", "T1"},
        {"INSERTED", "S2"}, {"T3", 0}, {"SOUND", "snare"}, {"KEY", "snare"}, {"SCALE", "1/2"}, {"BAR", "2"}, {"CURSOR", "5"},
        {"OCTAVE", "+1"}, {"PRESET", "U3 knit"}, {"EFFECT", "delay"}, {"CLEARED", "notes"}, {"COPIED", "pattern"},
        {"PASTED", "pattern"}, {"WOVEN", "copied rhythm"}, {"ROTATED", "forward"}, {"DUPLICATED", "bar"}, {"NO ROOM", "16 bars at most"},
        {"SCRAMBLED", 0}, {"PRESET SAVED", "U2"}, {"RESET", "knit"}, {"SONG FULL", "64 slots at most"}, {"NO SLOT HERE", 0},
        {"NO SONG", "press a white key"}, {"LOADED", "slot 2"}, {"EMPTY SLOT", "defaults loaded"}, {"OLD FORMAT", "defaults loaded"},
        {"NEWER FORMAT", "defaults loaded"}, {"PROJECT DAMAGED", "left as it was"}, {"NEW PROJECT", "unsaved"}, {"RANDOMIZED", "T2 to T8"}, {"SCENE IN USE", "choose another first"}, {"ALL NOTES OFF", 0},
        {"STOP FIRST", "to switch projects"}, {"STOP FIRST", "to delete"}, {"DELETED", "project 8"}, {"NOT DELETED", "project 8"}, {"EIGHT SLOTS", "white keys 1 to 8"}, {"ENGINE", "jacquard"}, {"LIST", "nothing here"},
        {"DELETED", "slot"}, {"REMOVED", 0}, {"NO EFFECT YET", "choose one on EDIT first"}, {"NO SEGMENT YET", "choose one on EDIT first"},
        {"snare", "added to step"}, {"snare", "removed from step"}, {"T2", "follows conductor"}, {"T2", "not following"},
        {"BT AUDIO", "refused"}, {"BT AUDIO", "lost"}, {"BT AUDIO", "no answer"}, {"CONNECTING", "Speaker"},
        {"CONNECTED", 0}, {"NO ANSWER", 0}, {"DEVICE LOST", 0}, {"DISCONNECTED", 0}, {"FORGOTTEN", "Speaker"},
        {"NO DEVICE", "computer connected"}, {"NO DEVICE", "search again"}, {"LOOKING", "for devices"},
        {"PIN", "0 4 2 6 1 3"}, {"BT MIDI", "on"}, {"BT MIDI", "off"}, {"BT MIDI OFF", "turn it on first"}, {"looking for devices...", 0}, {"choose one and press SEL", 0},
        {"choose one and press SEL", 0}, {"none found. Turn on pairing", 0}, {"Press SEL to disconnect", 0},
        {"connecting...", 0}, {"looking for MIDI devices...", 0}, {"none found yet. Is it on?", 0}};
    static const char *const ASK[] = {"DELETE PROJECT 2?", "DELETE OPEN PROJECT 2?", "DELETE OPEN, UNSAVED PROJECT 2?", "CLEAR SCENE 3?", "REPLACE USER PRESET 2?", "REPLACE PROJECT 2?", "REPLACE KIT K2?",
                                      "LOSE UNSAVED CHANGES?", "NEW PROJECT?", "CLEAR THE SONG?",
                                      "NEW SOUNDS ON T2 TO T8?", "FORGET Speaker?"};
    uint8_t keep_page = ui.page, keep_trk = proj.trk_sel, keep_lst = lst.open, keep_card = ui.card;
    knob_t k[4];
    char t[64];
    for (int trk = 0; trk < NALLTRK; trk += (trk == 1 ? NTRK - 1 : 1)) {
        proj.trk_sel = (uint8_t)trk;
        for (int p = 0; p < NPAGES; p++) {
            ui.page = (uint8_t)p;
            sp_front(0);
            sp_print("SCREEN", sp_buf);
            page_knobs(k);
            for (int i = 0; i < 4; i++) {
                if (!k[i].name)
                    continue;
                for (int d = -1; d <= 1; d += 2) {
                    accel_off = 1;
                    knob(i, d);
                    page_knobs(k);
                    sp_n = 0;
                    sp_knob(&k[i]);
                    sp_print("KNOB", sp_buf);
                    knob(i, -d);
                    accel_off = 0;
                }
            }
            lst.open = 1;
            dump_rows(SM_TOP, 0);
            lst.sub = SM_TOP;
            lst.open = 0;
            for (int b = 0; b < NB; b++)
                if (card_find(b) >= 0) {
                    ui.card = (uint8_t)(b + 1);
                    sp_front(0);
                    sp_print("CARD", sp_buf);
                }
            ui.card = 0;
        }
    }
    proj.trk_sel = keep_trk;
    ui.page = keep_page;
    for (uint32_t i = 0; i < sizeof MSG / sizeof MSG[0]; i++) {
        char *e = s_cat(t, MSG[i][0]);
        if (MSG[i][1])
            s_cat(bpe_cat(e, S_LIT), MSG[i][1]);
        sp_n = 0;
        sp_text(t);
        sp_print("MSG", sp_buf);
    }
    for (uint32_t i = 0; i < sizeof ASK / sizeof ASK[0]; i++) {
        sp_n = 0;
        sp_text(ASK[i]);
        sp_end(". ");
        sp_parts("SEL yes|HOME no");
        sp_print("ASK", sp_buf);
    }
    for (int c = 1; c < NSC; c++) {                  /* the components and every value */
        char cb[16];
        bpe_str(COMP_NAME_OFF[c], cb);
        sp_n = 0;
        sp_text(cb);
        sp_cat_b(S_ON_THE_STEP);
        sp_print("MSG", sp_buf);
        for (int v = 0; v < 10; v++) {
            char vt[16];
            sp_n = 0;
            const char *val = comp_val_text(c, sc_is_skip(c) ? (int)SK_VAL((uint32_t)v, 0) : v, vt);
            sp_text(cb);
            sp_cat_b(S_LIT);
            sp_text(s_eq(val, cb) ? "any" : val);
            sp_print("MSG", sp_buf);
        }
    }
    for (int c = SC_SKIP_LOCK; c <= SC_SKIP; c++)
        for (int m = 1; m < 3; m++) {
            char vt[16], cb[16];
            sp_n = 0;
            sp_text(bpe_str(COMP_NAME_OFF[c], cb));
            sp_cat_b(S_LIT);
            sp_text(comp_val_text(c, (int)SK_VAL(3u, (uint32_t)m), vt));
            sp_print("MSG", sp_buf);
        }
    for (int i = 0; i < NPUNCH; i++) {
        sp_n = 0;
        sp_text(PUNCH_NAME[i]);
        sp_print("MSG", sp_buf);
    }
    sp_front(1);
    sp_print("WHERE", sp_buf);
    lst.open = keep_lst;
    ui.card = keep_card;
    ui.dirty = 0;
}
#endif
