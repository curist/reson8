/* SPDX-License-Identifier: MPL-2.0 */
/* (local fork, rated-320) the simulator's dump: what a store holds, as text in the screen's words, one fact a line in a
 * fixed order, so two dumps diff into what changed (tools/loom_dump.py: a backup through this; the learning workshop's
 * baseline and checks; docs/superpowers/specs/2026-11-05-loom-dump-design.md). Included by host.c, so the statics of
 * project.c, pages.c and ui.c are at hand; nothing of it reaches the FM-1.
 *   dump OUT [open|1..8|all]     the open project (the one power-on opens: project_last_slot), a slot, or every slot
 *                                and then the user presets and kits, into the file OUT
 * A slot is loaded by project_load, as the FM-1 loads it; one this build cannot read is refused first, from its raw
 * container: another firmware's magic reads as empty, a version past this build's (container.h CT_VERSION) as newer -- a
 * version 1 object loads and is converted (project.c project_upgrade), and the dump shows the values it reads. */
typedef char dump_rsv_at[(offsetof(settings_t, rsv) == 32u) ? 1 : -1];   /* (loom_dump_test.py's byte 41: rsv[9]) */
typedef char dump_track_at[(offsetof(settings_t, trk) == 58u) ? 1 : -1]; /* packed settings: length at 58, LZ at 62 */
typedef char dump_user_engine_at[(offsetof(user_preset_t, engine) == 12u) ? 1 : -1];

static void dump_refuse(const char *why, int slot)
{
    printf("dump: refused: %s (slot %d)\n", why, slot + 1);
    exit(2);
}
/* the slot's object 0: 0 empty (or another firmware's), 1 this build's to load; refused when it is not. Acceptance
 * (the magic) is tested before the version: a text magic cannot be ordered numerically, so "newer" is only ever said
 * of an object this build recognises as ours */
static int dump_check(int slot)
{
    const uint8_t *s = store[OBJ_PROJ(slot, 0)];
    ct_head_t h;
    int n = store_len[OBJ_PROJ(slot, 0)], rc;
    if (n < (int)CT_HEAD)
        return 0;
    rc = ct_parse_frame(s, (uint32_t)n, CT_MAGIC_PROJ, &h);
    if (rc == CT_BAD_MAGIC)
        return 0;                                    /* (another firmware's: an empty slot) */
    if (rc == CT_BAD_VERSION)
        dump_refuse("a newer project format than this build's", slot);
    return 1;                                        /* ours: a corrupt frame comes out per slot, with
                                                      * project_load_why's reason, not as a refused dump */
}
/* the presets object: another firmware's reads as absent, a version this build does not read is refused (acceptance
 * before "newer", as dump_check), and an object without its sections is corrupt */
static void dump_presets_check(void)
{
    ct_head_t h;
    int n = store_len[OBJ_PRESETS], rc;
    if (n < (int)CT_HEAD)
        return;
    rc = ct_parse_frame(store[OBJ_PRESETS], (uint32_t)n, CT_MAGIC_PRES, &h);
    if (rc == CT_BAD_MAGIC)
        return;
    if (rc == CT_BAD_VERSION)
        dump_refuse("user presets of a newer format", -1);
}                                                /* (ours but corrupt: presets_load refuses it, and the dump says
                                                  * the presets are absent rather than refusing to be written) */


static const char *const DUMP_FLAG[8][3] = {   /* settings_t rsv[2]'s bits (app.h): name, off, on */
    {"rec", "", ""}, {"scene change", "", ""}, {"autosave", "on", "off"},
    {"loop throws", "held", "free"}, {"cc out", "on", "off"}, {"scenes out", "off", "on"},
    {"audio to", "", ""}, {"bt midi", "on", "off"}};   /* (bit 6: AUDIO TO, with rsv[3]'s AUDIO_FM1: dump_head) */
static const char *const DUMP_CIN[NCIN] = {"off", "1 bar", "2 bars", "on note"};
static const char *const DUMP_ONOFF[2] = {"off", "on"};

/* a project's stored name: printable ASCII as is, other bytes \xNN (text-decodable even if the loader cut a
 * multibyte sequence) */
static void dump_name_text(FILE *f, const char *s)
{
    int i;
    for (i = 0; i < NAME_LEN && s[i]; i++) {
        const unsigned c = (unsigned char)s[i];
        if (c >= 0x20u && c < 0x7fu && c != '\\')
            fputc((int)c, f);
        else if (c == '\\')
            fputs("\\\\", f);
        else
            fprintf(f, "\\x%02x", c);
    }
}
static void dump_head(FILE *f, int slot, int open, uint32_t fmt)
{
    int k;
    fprintf(f, "slot %d%s\n", slot + 1, open ? " (open)" : "");
    fprintf(f, "format %u\n", (unsigned)fmt);
    if (proj.name[0]) {
        fputs("name ", f);
        dump_name_text(f, proj.name);
        fputc('\n', f);
    }
    fprintf(f, "tempo %u.%u\n", proj.tempo_x10 / 10u, proj.tempo_x10 % 10u);
    fprintf(f, "groove %s\n", str(nm_at(GR_NAME, proj.groove % NGROOVE)));
    fprintf(f, "count-in %s\n", DUMP_CIN[count_in()]);
    fprintf(f, "metronome %s\n", proj.metronome == 2 ? "on" : proj.metronome == 1 ? "while recording" : "off");
    fprintf(f, "lights %s\n", proj.lights == 2 ? "keys only" : proj.lights == 1 ? "keys and glow" : "off");
    for (k = 0; k < 8; k++)
        if (k == 0)                               /* REC's mode: REC_REPLACE with rsv[3]'s REC_OVERDUB, REC_EXTEND */
            fprintf(f, "setting rec %s\n", (const char *const[NRECMODE]){"auto", "overdub", "replace", "extend"}[rec_mode()]);
        else if (k == 1)                          /* SWITCH SCENES AT: SCENES_AT_END with rsv[3]'s SCENES_AT_BARS */
            fprintf(f, "setting scene change %s\n", (const char *const[4]){"next bar", "2 bars", "4 bars", "T1 end"}[scene_at()]);
        else if (k == 6)                          /* AUDIO TO: AUDIO_FM1 wins, then BT_AUDIO_ON, else the computer */
            fprintf(f, "setting audio to %s\n", proj.rsv[3] & AUDIO_FM1 ? "fm1" : proj.rsv[2] & BT_AUDIO_ON ? "bt" : "usb");
        else
            fprintf(f, "setting %s %s\n", DUMP_FLAG[k][0], DUMP_FLAG[k][1 + ((proj.rsv[2] >> k) & 1u)]);
    fprintf(f, "setting cc in endless %s\n", DUMP_ONOFF[proj.rsv[3] & CC_IN_ENDLESS ? 1 : 0]);
    fprintf(f, "setting clock %s\n", str(nm_at(CLOCK_NAME, CLOCK_POS[proj.clock % SEQ_NCLK])));
    fprintf(f, "setting send notes %s\n", DUMP_ONOFF[proj.send_notes ? 1 : 0]);
    fprintf(f, "setting usb full %s\n", USBA_AT(proj.usb_full) == 2u ? "stereo" : DUMP_ONOFF[proj.usb_full ? 1 : 0]);
    fprintf(f, "scene start %u\n", proj.scene + 1u);
    for (k = 0; k < NMS; k++)
        if (MN[k][0] != '-')
            fprintf(f, "master %s %u\n", MN[k], proj.master[k]);
}
/* ---- tracks: T1..T8, then the aux tracks by a fixed name (theirs on screen can change with the FX picked) */
static const char *const DUMP_AUX[NALLTRK - NTRK] = {"conductor", "throws", "fx1", "fx2", "weave"};
static const char *dump_trk(int t, char *b)
{
    if (t >= NTRK)
        return DUMP_AUX[t - NTRK];
    num_s((uint32_t)t + 1u, s_cat(b, "T"));
    return b;
}
static int dump_kit(int t) { return t < NTRK && proj.trk[t].par[TP_ENGINE] == EG_DRUMLINE; }
/* a parameter's key: host.c's names (TPN, dK.DPN, dK.k5..k8, fine, rup): stable, a script's too */
static const char *dump_key(int p, char *b)
{
    b[0] = 0;
    if (p < TP_DRUM0)
        return s_cat(b, TPN[p]), b;
    if (tp_is_dkey(p)) {
        num_s((uint32_t)(p - TP_DRUM0) / DP_N + 1u, s_cat(b, "d"));
        s_cat(s_cat(b + s_len(b), "."), DPN[(p - TP_DRUM0) % DP_N]);
        return b;
    }
    if (tp_is_dknob2(p)) {
        num_s((uint32_t)(p - TP_DRUMX0) / DPX_N + 1u, s_cat(b, "d"));
        num_s((uint32_t)(p - TP_DRUMX0) % DPX_N + 5u, s_cat(b + s_len(b), ".k"));
        return b;
    }
    if (tp_is_dfe(p)) {
        num_s((uint32_t)(p - TP_DFE0) / DFE_N + 1u, s_cat(b, "d"));
        s_cat(b + s_len(b), (p - TP_DFE0) % DFE_N == DFE_D ? ".fdecay" : ".fattack");
        return b;
    }
    if (tp_appended_name(p))
        return s_cat(b, tp_appended_name(p)), b;
    return s_cat(b, p == TP_O2FINE ? "fine" : "rup"), b;
}
/* "cut (CUTOFF) 1.2 kHz": the key, the screen's label, the value as the screen shows it; v from par unless given */
static void dump_par(FILE *f, int p, int v, const uint8_t *par, int with_label)
{
    char k[24], num[16], unit[5];
    const tp_info_t *in = tp_info_par(p, par);
    dump_key(p, k);
    if (!in) {
        fprintf(f, "%s %d", k, v);
        return;
    }
    num[0] = unit[0] = 0;
    tp_text_par(p, v, par, num, unit);
    if (p == TP_LDEST && par[TP_ENGINE] != EG_MIDI && lfo_aims(par))   /* (its module too: the page shows its start alone) */
        s_cat(num, str(nm_at(tp_info(p, 0)->names, v % NLD)));
    if (with_label)
        fprintf(f, "%s (%s) ", k, in->name ? str(TXT(in->name)) : "");
    fprintf(f, "%s%s%s", num, unit[0] ? " " : "", unit);
}
static int dump_in_sound(int p)                 /* what a preset keeps (Insert 1's six: a user preset's own, a factory one's
                                                 * at its effect's defaults) */
{
    return (p > TP_ENGINE && p < NTP_SOUND) || p == TP_O2FINE || (p >= TP_ME0 && p < TP_DFE0) || (p >= TP_S1MODE && p < NTP);
}
static const uint8_t *dump_preset_par(int i, uint8_t *tmp)     /* a preset's sound, as preset_apply would load it */
{
    memset(tmp, 0, NTP);
    if (i < NPRESETS) {
        preset_t pr;
        preset_get(i, &pr);                                    /* (none: zeros) */
        memcpy(tmp, pr.par, NTP_SOUND);
        tmp[TP_O2FINE] = 64;
        menv_defaults(tmp);                                    /* (a factory preset: the envelopes off) */
        slot1_defaults(tmp);                                   /* (and Insert 1's six at its effect's defaults) */
    } else {
        user_preset_t u;
        if (user_preset_get(i - NPRESETS, &u))
            return tmp;
        memcpy(tmp, u.par, NTP_SOUND);
        tmp[TP_ENGINE] = u.engine;
        tmp[TP_E1] = lofi_e1_load(u.engine, tmp[TP_E1]);        /* (as preset_apply loads it: ui.c) */
        tmp[TP_O2FINE] = u.o2fine;
        memcpy(tmp + TP_ME0, u.me, NTP_ME);
        memcpy(tmp + TP_S1MODE, &u.s1mode, NTP_S1);
    }
    return tmp;
}
/* a knob of the sound that differs, among those the screen shows: one labelled "-" (an LFO off: its fields, which the
 * firmware zeroes after a load) is no knob there and no edit */
static int dump_differs(int p, const uint8_t *a, const uint8_t *b)
{
    const tp_info_t *in;
    if (!dump_in_sound(p) || a[p] == b[p])
        return 0;
    in = tp_info_par(p, a);
    return !in || !in->name || !NM_IS_NONE(in->name);
}
static int dump_diffs(const uint8_t *a, const uint8_t *b)
{
    int p, n = 0;
    for (p = 0; p < NTP; p++)
        n += dump_differs(p, a, b);
    return n;
}
static void dump_preset_name(FILE *f, int i)
{
    char nm[24];
    if (i < NPRESETS)
        fprintf(f, "factory #%d \"%s\"", i + 1, preset_name(i, nm));
    else
        fprintf(f, "user U%d \"%.*s\"", i - NPRESETS + 1, NAME_LEN, user_name[i - NPRESETS]);
}
/* the preset the track's name points at: the closest of those of that name on its engine (a tie: the first, so a
 * factory one, as ui.c's matching); -1 none. *ncand: how many there were */
static int preset_match(int trk, int *ncand)
{
    const trk_t *tr = &proj.trk[trk];
    uint8_t tmp[NTP];
    int i, best = -1, bd = 0;
    *ncand = 0;
    for (i = 0; i < presets_all(); i++) {
        char nm[PRESET_NAME];
        int d;
        if (preset_engine(i) != tr->par[TP_ENGINE])
            continue;
        if (!name_is(i < NPRESETS ? preset_text(i, nm) : user_name[i - NPRESETS], tr->name))
            continue;
        ++*ncand;
        d = dump_diffs(tr->par, dump_preset_par(i, tmp));
        if (best < 0 || d < bd)
            best = i, bd = d;
    }
    return best;
}
static void dump_tracks(FILE *f)
{
    char b[8];
    uint8_t ref[NTP];
    int t, p;
    for (t = 0; t < NALLTRK; t++) {
        const trk_t *tr = &proj.trk[t];
        const char *T = dump_trk(t, (b[0] = 0, b));
        int kit = dump_kit(t);
        if (t < NTRK) {
            fprintf(f, "%s engine %s\n", T, str(nm_at(EG_NAME, tr->par[TP_ENGINE] % NENGINE)));
            if (kit)
                fprintf(f, "%s kit \"%.*s\"\n", T, NAME_LEN, tr->name);
            else {
                int n, m = tr->name[0] ? preset_match(t, &n) : -1;
                if (m >= 0)
                    dump_preset_par(m, ref);
                else
                    sound_default(ref, tr->par[TP_ENGINE]);
                if (!tr->name[0])
                    fprintf(f, "%s preset none\n", T);
                else if (m < 0)
                    fprintf(f, "%s preset \"%.*s\" (no such preset now)\n", T, NAME_LEN, tr->name);
                else if (n == 1) {
                    fprintf(f, "%s preset ", T);
                    dump_preset_name(f, m);
                    fprintf(f, dump_diffs(tr->par, ref) ? " edited\n" : " as loaded\n");
                } else {
                    fprintf(f, "%s preset \"%.*s\" %d candidates; closest ", T, NAME_LEN, tr->name, n);
                    dump_preset_name(f, m);
                    fprintf(f, " (a guess)%s\n", dump_diffs(tr->par, ref) ? " edited" : " as loaded");
                }
                for (p = 0; p < NTP; p++)
                    if (dump_differs(p, tr->par, ref)) {
                        fprintf(f, "%s edited ", T);
                        dump_par(f, p, ref[p], tr->par, 1);
                        fputs(" -> ", f);
                        dump_par(f, p, tr->par[p], tr->par, 0);
                        fputc('\n', f);
                    }
                if (!is_midi(t)) {                   /* (its preset's role, a second one after a slash: "strings/lead";
                                                      * its octave is oct's line. KEEP and the role it was picked under
                                                      * on Band are in no project, so no backup has them) */
                    const int i = preset_of(t, -1, NPRESETS);
                    const int r2 = i < 0 ? -1 : role_2nd(preset_roles(i));
                    fprintf(f, "%s role %s%s%s\n", T, i < 0 ? "none" : str(nm_at(RL_NAME, role_main(preset_roles(i)))),
                            r2 < 0 ? "" : "/", r2 < 0 ? "" : str(nm_at(RL_NAME, r2)));
                }
            }
        } else
            fprintf(f, "%s name \"%.*s\"\n", T, NAME_LEN, tr->name);
        for (p = t < NTRK ? 1 : 0; p < NTP; p++) {   /* (an aux track's engine: a number, its FX pick) */
            if (!kit && tp_dkey(p) >= 0)
                continue;
            if (p == TP_FXMODE && t != AUX_FX1 && t != AUX_FX2)
                continue;                            /* (a send's reverb mode: nothing else has one) */
            if (p >= TP_I2EF && p < NTP && t >= NTRK &&
                !((t == AUX_FX1 || t == AUX_FX2) && (p == TP_I2X2 || p == TP_I2X3)))
                continue;                            /* (Insert 2: a track's, and the aux tracks are not tracks; but a
                                                      * send's extras are its X2 and X3, spec §4: those two print) */
            fprintf(f, "%s ", T);
            if (t < NTRK)
                dump_par(f, p, tr->par[p], tr->par, 1);
            else {
                char k[24];
                fprintf(f, "%s %d", dump_key(p, k), tr->par[p]);
            }
            fputc('\n', f);
        }
        if (tr->wv_from)
            fprintf(f, "%s weave with %s pattern %u by %s plays %s\n", T, dump_trk(tr->wv_from - 1, (b[0] = 0, b)),
                    tr->wv_pat + 1u, str(nm_at(WEAVE_NAME, tr->wv_rule % NWV)), tr->wv_plays & 1u ? "on weave only" : "always");
        else
            fprintf(f, "%s weave off\n", T);
        if (tr->par[TP_PLAYER] % NPL == PL_ARP)          /* (wv_plays bit 3: the arp's KEYS, pages/slots.c ARP_CHORDS) */
            fprintf(f, "%s arp keys %s\n", T, tr->wv_plays & 8u ? "chords" : "notes");
        if (tr->par[TP_PLAYER] % NPL == PL_ARP && t < NTRK && tr->wv_plays >> 4 != ARP_STEPS - 1)   /* (bits 4-7, its STEPS) */
            fprintf(f, "%s arp steps %d\n", T, (tr->wv_plays >> 4) + 1);
        if (t < NTRK && !kit && tr->par[TP_ENGINE] != EG_MIDI && tr->wv_plays >> 1 & 3u)   /* a synth track's group (bits 1-2,
                                                          * pages/slots.c GRP_SHIFT; the host's `group T drums|melodic`) */
            fprintf(f, "%s group %s\n", T, (tr->wv_plays >> 1 & 3u) == 1u ? "drums" : "melodic");
    }
}
/* ---- patterns: every sequenced track's eight, a filled step's facts on one line, its tricks and locks each on its own */
static void dump_len(FILE *f, int len)            /* a step's length in steps ("0.25"), or the pattern's */
{
    int q = step_len_q(len);
    if (!len)
        fputs("len pattern", f);
    else if (q % 4)
        fprintf(f, "len %d.%02d", q / 4, q % 4 * 25);
    else
        fprintf(f, "len %d", q / 4);
}
static void dump_trick(FILE *f, const char *at, int raw, int v)
{
    char t[24], c[24];
    const int comp = (int)SC_OF(raw), tc = (int)TC_OF(raw);
    t[0] = c[0] = 0;
    if (comp) {
        fprintf(f, "%s trick %s %s", at, str(TXT(COMP_NAME_OFF[comp % NSC])), str(comp_val_text(comp, v, t)));
        if (tc) {                                 /* (its own chance, #75) */
            cond_text(pats.tcond[tc - 1], c);
            fprintf(f, " chance %s", c);
        }
        fprintf(f, "\n");
    }
}
static void dump_cond(FILE *f, int c)
{
    char t[16];
    t[0] = 0;
    cond_text(c, t);
    fprintf(f, "cond %s", t);
}
static patterns_t dump_dflt;                      /* a fresh project's patterns (patterns_init: the conductor's scale 4) */
static int dump_pat_plain(int t, int k)           /* no step filled, no lane, and a fresh project's settings */
{
    const tpat_t *P = &pats.pat[t][k], *d = &dump_dflt.pat[t][k];
    int s;
    for (s = 0; s < NSTEP; s++)
        if (!step_empty(pat_st(&pats, P, s)))
            return 0;
    for (s = 0; s < NLANE; s++)
        if (pats.lane[s].used && pats.lane[s].trk == t && pats.lane[s].pat == k)
            return 0;
    return tp_len(P) == tp_len(d) && P->scale == d->scale && P->groove == d->groove && P->quant == d->quant &&
           P->nlen == d->nlen && P->shape == d->shape && P->lstart == d->lstart && P->lend == d->lend;
}
static void dump_lock(FILE *f, const char *at, int t, const lane_t *L, int v)
{
    unsigned p = L->param;
    if (lane_is_pool(p))
        return;
    if (p == LANE_TUNE)
        fprintf(f, "%s tune %+d\n", at, v - TUNE_0);
    else if (p >= LANE_VEL0 && p < LANE_VEL0 + NDRUM)
        fprintf(f, "%s d%u vel %d\n", at, p - LANE_VEL0 + 1u, v);
    else if (lane_is_hit(p)) {
        const hit_t *h = &pats.hit[v % NHIT];
        fprintf(f, "%s d%u own ", at, p - LANE_HIT0 + 1u);
        dump_cond(f, h->cond);
        fputc('\n', f);
        {
            char a2[40];
            snprintf(a2, sizeof a2, "%s d%u", at, p - LANE_HIT0 + 1u);
            dump_trick(f, a2, h->comp, h->cval);
            dump_trick(f, a2, h->comp2, h->cval2);
        }
    } else if (p < NTP) {
        fprintf(f, "%s lock ", at);
        dump_par(f, (int)p, v, proj.trk[t < NTRK ? t : 0].par, 1);
        fputc('\n', f);
    } else
        fprintf(f, "%s lane %u %d\n", at, p, v);
}
static void dump_patterns(FILE *f)
{
    char b[8], at[32];
    int t, k, s, l, n, nl, ord[NLANE];
    patterns_init(&dump_dflt);
    for (t = 0; t < NSEQT; t++)
        for (k = 0; k < NPATT; k++) {
            const tpat_t *P = &pats.pat[t][k];
            const char *T = dump_trk(t, (b[0] = 0, b));
            int from, to;
            for (l = nl = 0; l < NLANE; l++)           /* the pattern's lanes in their parameters' order, not their
                                                        * slots' (a lock cleared and set again may take another) */
                if (pats.lane[l].used && pats.lane[l].trk == t && pats.lane[l].pat == k) {
                    int i = nl++;
                    for (; i > 0 && pats.lane[ord[i - 1]].param > pats.lane[l].param; i--)
                        ord[i] = ord[i - 1];
                    ord[i] = l;
                }
            if (dump_pat_plain(t, k)) {
                fprintf(f, "%s P%d empty\n", T, k + 1);
                continue;
            }
            pat_loop(P, &from, &to);
            fprintf(f, "%s P%d len %u scale %s nlen %u groove %d quant %u shape %u loop %d-%d\n", T, k + 1, tp_len(P),
                    str(nm_at(TS_NAME, TP_SC(P) % NTS)), P->nlen, P->groove, P->quant, P->shape, from + 1, to);
            if (TP_DIR(P))                            /* (the play direction, kept in scale's bits 4-5) */
                fprintf(f, "%s P%d dir %s\n", T, k + 1, str(nm_at(DIR_NAME, TP_DIR(P) % NDIR)));
            for (l = 0; l < nl; l++)                  /* a kit's drum lengths: the pattern's, once (dN: sound N) */
                if (pats.lane[ord[l]].param == LANE_DLEN) {
                    fprintf(f, "%s P%d dlen", T, k + 1);
                    for (n = 0; n < NDRUM; n++)
                        if (drum_len(pats.lane, t, k, n))
                            fprintf(f, " d%d %d", n + 1, drum_len(pats.lane, t, k, n));
                    fputc('\n', f);
                }
            for (l = 0; l < nl; l++)                  /* a pattern's Euclid: the pattern's, once (pulses/length[+offset]
                                                      * [vel] per entry with PULSES; a synth's note last) */
                if (pats.lane[ord[l]].param == LANE_EUC) {
                    const lane_t *el = &pats.lane[ord[l]];
                    const int ne = dump_kit(t) ? NDRUM : 1, first = el->val[EU_AT(0) + EU_PULSES];
                    int any = first != LOCK_NONE && first;
                    for (n = 1; !any && n < ne; n++) {
                        const int pu = el->val[EU_AT(n) + EU_PULSES];
                        any = pu != LOCK_NONE && pu;
                    }
                    if (!any)
                        continue;
                    fprintf(f, "%s P%d euc", T, k + 1);
                    for (n = 0; n < ne; n++) {
                        const int pu = el->val[EU_AT(n) + EU_PULSES], le = el->val[EU_AT(n) + EU_LEN],
                                  ro = el->val[EU_AT(n) + EU_ROT], ve = el->val[EU_AT(n) + EU_VEL];
                        if (pu == LOCK_NONE || !pu)
                            continue;
                        if (dump_kit(t))
                            fprintf(f, " d%d", n + 1);
                        fprintf(f, " %d/", pu);
                        if (le == LOCK_NONE || !le)
                            fputc('p', f);
                        else
                            fprintf(f, "%d", le);
                        if (ro != LOCK_NONE)
                            fprintf(f, "+%d", ro);
                        if (ve != LOCK_NONE)
                            fprintf(f, " v%d", ve);
                    }
                    if (!dump_kit(t) && el->val[EU_NOTE] != LOCK_NONE) {
                        char nm[8];
                        nm[0] = 0;
                        note_name(el->val[EU_NOTE], nm);
                        fprintf(f, " %s", nm);
                    }
                    fputc('\n', f);
                }
            for (l = 0; l < nl; l++)                  /* a random track's pitch pool: the pattern's, once */
                if (pats.lane[ord[l]].param == LANE_POOL) {
                    uint32_t m = pats.lane[ord[l]].val[0] | (uint32_t)pats.lane[ord[l]].val[1] << 8;
                    fprintf(f, "%s P%d pool", T, k + 1);
                    for (n = 0; n < 12; n++)
                        if (m >> n & 1u)
                            fprintf(f, " %s", NOTE_NAME[n]);
                    fputc('\n', f);
                }
            for (s = 0; s < NSTEP; s++) {
                const step_t *st = pat_st(&pats, P, s);
                int locked = 0;
                snprintf(at, sizeof at, "%s P%d S%d", T, k + 1, s + 1);
                for (l = 0; l < nl; l++)
                    locked |= lane_on(&pats.lane[ord[l]], s) && !lane_is_pool(pats.lane[ord[l]].param) &&
                              pats.lane[ord[l]].val[LV(s)] != LOCK_NONE;
                if (step_empty(st) && !locked)
                    continue;
                if (!step_empty(st)) {
                    fprintf(f, "%s ", at);
                    if (t == AUX_PUNCH) {                /* a throw a note: PX_* + 1 (seq.c fire_aux) */
                        fputs("fx", f);
                        for (n = 0; n < SN; n++)
                            if (st->note[n]) {
                                int x = st->note[n] - 1;
                                if (PX_VALID(x))
                                    fprintf(f, " %s/%s", str(nm_at(PUNCH_NAME, x & 15)), x >= PX_MEL ? "melodic" : "drums");
                                else
                                    fprintf(f, " %d", st->note[n]);
                            }
                    } else if (dump_kit(t)) {
                        fputs("hits", f);
                        for (n = 1; n <= NDRUM; n++)
                            if (kit_has(st, n))
                                fprintf(f, " d%d %s", n, str(nm_at(DM_NAME, proj.trk[t].par[TP_DRUM(n - 1, DP_MODEL)] % NDM)));
                    } else {
                        char nm[8];
                        fputs("notes", f);
                        for (n = 0; n < SN; n++)
                            if (st->note[n]) {
                                nm[0] = 0;
                                note_name(st->note[n], nm);    /* (it returns the text's end) */
                                fprintf(f, " %s", nm);
                            }
                    }
                    fputc(' ', f);
                    dump_len(f, st->len);
                    fprintf(f, " vel %u ", st->vel);
                    if (st->nudge)
                        fprintf(f, "nudge %+d ", st->nudge);
                    dump_cond(f, st->cond);
                    fputc('\n', f);
                    dump_trick(f, at, st->comp, st->cval);
                    dump_trick(f, at, st->comp2, st->cval2);
                }
                for (l = 0; l < nl; l++)
                    if (lane_on(&pats.lane[ord[l]], s) && pats.lane[ord[l]].val[LV(s)] != LOCK_NONE)
                        dump_lock(f, at, t, &pats.lane[ord[l]], pats.lane[ord[l]].val[LV(s)]);
            }
        }
    for (k = 0; k < NPATT; k++) {                     /* the WEAVE track's: the tracks each step weaves */
        const wvpat_t *W = &pats.weave[k];
        int any = 0;
        for (s = 0; s < WV_NSTEP; s++)
            any |= wv_mask(&W->st[s]) != 0;
        if (!any && W->len == dump_dflt.weave[k].len) {
            fprintf(f, "weave P%d empty\n", k + 1);
            continue;
        }
        fprintf(f, "weave P%d len %u\n", k + 1, W->len);
        for (s = 0; s < WV_NSTEP; s++)
            if (wv_mask(&W->st[s])) {
                fprintf(f, "weave P%d S%d", k + 1, s + 1);
                for (n = 0; n < NSEQT; n++)
                    if (wv_mask(&W->st[s]) >> n & 1u)
                        fprintf(f, " %s", dump_trk(n, (b[0] = 0, b)));
                fprintf(f, " for %u\n", W->st[s].len ? W->st[s].len : 1u);
            }
    }
}
/* ---- scenes (the used ones) and the song */
static void dump_scenes(FILE *f)
{
    char b[8];
    int s, t, k;
    for (s = 0; s < NSCENE; s++) {
        const scene_t *S = &pats.scene[s];
        int any = 0;
        if (!S->used)
            continue;
        fprintf(f, "scene %d patterns", s + 1);
        for (t = 0; t < NSEQT; t++)
            if (S->pat[t] == PAT_NONE)               /* ("-": no pattern, the track stopped there) */
                fprintf(f, " %s -", dump_trk(t, (b[0] = 0, b)));
            else
                fprintf(f, " %s %u", dump_trk(t, (b[0] = 0, b)), S->pat[t] + 1u);
        fprintf(f, " weave %u\n", S->weave + 1u);
        fprintf(f, "scene %d mute", s + 1);
        for (t = 0; t < NSEQT; t++)
            if (S->mute >> t & 1u)
                fprintf(f, " %s", dump_trk(t, (b[0] = 0, b))), any = 1;
        if (S->mute >> MOD_BIT & 1u)                 /* (the MOD track's bit: scenemute's 11th character) */
            fputs(" mod", f), any = 1;
        fputs(any ? "\n" : " none\n", f);
        for (k = 0; k < NKITM; k++)
            if (S->kmute[k]) {
                fprintf(f, "scene %d kit %d mute", s + 1, k + 1);
                for (t = 0; t < NDRUM; t++)
                    if (S->kmute[k] >> t & 1u)
                        fprintf(f, " d%d", t + 1);
                fputc('\n', f);
            }
        fprintf(f, "scene %d conductor key %s scale %u degree %u\n", s + 1, NOTE_NAME[S->brain_key % 12], S->brain_scale,
                S->brain_deg);
    }
    for (s = 0; s < pats.song.len && s < NSONG; s++) {
        static const char *const TN[NTAIL] = {"cut", "beat", "bar", "2bars"};
        const song_slot_t *sl = &pats.song.slot[s];
        fprintf(f, "song %d scene %u bars %u", s + 1, sl->scene + 1u, sl->rep);
        if (sl->rise)                        /* (a riser at its end: its bars, 1 2 4, and its tail) */
            fprintf(f, " riser %u tail %s", sl->rise == 3 ? 4u : sl->rise, TN[slot_tail(sl)]);
        else if (slot_cut(sl))               /* (a cut there) */
            fprintf(f, " cut %s", (const char *const[]){"", "beat", "2beats", "bar"}[slot_cut(sl)]);
        fputc('\n', f);
    }
    if (pats.song.meter < NMETER && pats.song.meter != MET_44)   /* (the frozen dumps hold none) */
        fprintf(f, "song meter %s\n", METER_TXT[pats.song.meter]);
    fprintf(f, "song loop %s\n", pats.song.loop ? "on" : "off");
}
/* ---- the MOD track (ours, S24): in the words of the host commands that write it, so a dump replays. A pattern as
 * modpats_init leaves it, a scene with none and a project with no lane print nothing. The lanes by pattern, in the
 * pool's order (mod_lanes: the MOD page's), the values as numbers, sixteen steps a line (a script line's words) */
static void dump_mod(FILE *f)
{
    static const char *const MSC[NTS] = {"h", "1", "2", "3", "4", "5", "6", "8", "16"};   /* (host.c's SC: modpat's) */
    static const char *const MSH[NLS] = {"step", "linear", "ease_in", "ease_out", "smooth"};   /* (modlane's) */
    int k, s, i, j, nl;
    uint8_t ix[NMODL];
    for (k = 0; k < NPATT; k++)
        if (md_len(&pats.mod[k]) != 16 || pats.mod[k].scale != TS_1)
            fprintf(f, "modpat %d %u %s\n", k + 1, md_len(&pats.mod[k]), MSC[pats.mod[k].scale % NTS]);
    for (s = 0; s < NSCENE; s++)
        if (pats.scene_mod[s])
            fprintf(f, "scenemod %d %u\n", s + 1, pats.scene_mod[s]);
    for (k = 0; k < NPATT; k++) {
        nl = mod_lanes(pats.lane, k, ix);
        for (i = 0; i < nl; i++) {
            const lane_t *L = &pats.lane[ix[i]];
            int tg = lane_mod_tgt(L), n = 0;
            char tw[8], pw[24];
            if (tg == MODT_MST)
                snprintf(tw, sizeof tw, "mst"), snprintf(pw, sizeof pw, "%s", MN[L->param % NMS]);
            else
                snprintf(tw, sizeof tw, "%d", tg + 1), dump_key(L->param, pw);
            fprintf(f, "modlane %d %s %s %s\n", k + 1, tw, pw, MSH[lane_shape(L) % NLS]);
            for (j = 0; j < MOD_STEPS; j++) {      /* (the lane's pages together) */
                if (mod_val_at(pats.lane, ix[i], j) == LOCK_NONE)
                    continue;
                if (n % 16 == 0)
                    fprintf(f, "%smodval %d %s %s", n ? "\n" : "", k + 1, tw, pw);
                fprintf(f, " %d %u", j + 1, mod_val_at(pats.lane, ix[i], j));
                n++;
            }
            if (n)
                fputc('\n', f);
        }
    }
}
/* ---- the user presets and kits (dump all, after the slots) */
static void dump_user(FILE *f)
{
    uint8_t par[NTP], img[KIT_IMG];
    char T[24];
    int k, p;
    for (k = 0; k < NUSER_PRESETS; k++) {
        if (!user_name[k][0]) {
            fprintf(f, "user U%d empty\n", k + 1);
            continue;
        }
        fprintf(f, "user U%d \"%.*s\" engine %s\n", k + 1, NAME_LEN, user_name[k], str(nm_at(EG_NAME, user_engine[k] % NENGINE)));
        dump_preset_par(NPRESETS + k, par);
        snprintf(T, sizeof T, "user U%d", k + 1);
        for (p = 1; p < NTP; p++)
            if (dump_in_sound(p)) {
                fprintf(f, "%s ", T);
                dump_par(f, p, par[p], par, 1);
                fputc('\n', f);
            }
    }
    for (k = 0; k < NUSER_KITS; k++) {
        if (kit_load(k, img) < 0) {
            fprintf(f, "kit K%d empty\n", k + 1);
            continue;
        }
        memset(par, 0, sizeof par);
        memcpy(par, img + NAME_LEN, NTP_SOUND);
        par[TP_ENGINE] = EG_DRUMLINE;
        memcpy(par + TP_DRUM0, img + NAME_LEN + NTP_SOUND, KIT_KEYS);
        memcpy(par + TP_DFE0, img + KIT_LEN, NTP_DFE);   /* (the drums' filter envelopes, kit_load's) */
        kit_models_fix(par);                 /* (a model this build does not have: the kick) */
        fprintf(f, "kit K%d \"%.*s\"\n", k + 1, NAME_LEN, (const char *)img);
        snprintf(T, sizeof T, "kit K%d", k + 1);
        for (p = 1; p < NTP; p++)
            if (p < NTP_SOUND || tp_dkey(p) >= 0) {
                fprintf(f, "%s ", T);
                dump_par(f, p, par[p], par, 1);
                fputc('\n', f);
            }
    }
}
static void dump_slot(FILE *f, int slot, int open)
{
    const uint8_t *s = store[OBJ_PROJ(slot, 0)];
    uint32_t fmt;
    if (!dump_check(slot)) {
        fprintf(f, "slot %d: empty\n", slot + 1);
        return;
    }
    fmt = (uint32_t)s[4] | (uint32_t)s[5] << 8;    /* (the container's version: a u16, not the old u32 word) */
    if (project_load(slot) != 0) {                 /* settings or patterns the firmware rejects: it opens defaults,
                                                    * and this says which */
        fprintf(f, "slot %d: unreadable: %s; the FM-1 would open defaults\n", slot + 1, project_load_why());
        return;
    }
    dump_head(f, slot, open, fmt);
    dump_tracks(f);
    dump_patterns(f);
    dump_scenes(f);
    dump_mod(f);
}
static void dump_cmd(const char *out, const char *which)
{
    FILE *f;
    int open, s;
    for (s = 0; s < NPROJ; s++)                     /* (refused before anything is written) */
        dump_check(s);
    dump_presets_check();
    presets_load();                                 /* (the store's, not the boot's: the preset lines need them) */
    open = project_last_slot();
    f = fopen(out, "w");
    if (!f)
        host_die("dump: cannot write", out);
    if (!which[0] || !strcmp(which, "open"))
        dump_slot(f, open, 1);
    else if (!strcmp(which, "all")) {
        for (s = 0; s < NPROJ; s++) {
            if (s)
                fputc('\n', f);
            dump_slot(f, s, s == open);
        }
        fputc('\n', f);
        dump_user(f);
    }
    else if (isnum(which) && hnum(which) >= 1 && hnum(which) <= NPROJ)
        dump_slot(f, hnum(which) - 1, hnum(which) - 1 == open);
    else
        host_die("dump: open, 1..8 or all", which);
    fclose(f);
}
/* ---- (ours, landing 6: modundo.xy) the project in memory, not a slot: snap N keeps its dump, `expect snap N` compares
 * the dump now with it and prints the first line that differs, so an undo or a redo is checked against what it should
 * restore, read as the dump. Nothing is loaded or saved */
#define NSNAP 32
static char *dump_snaps[NSNAP];
static char *dump_live(void)
{
    char *s = 0;
    size_t n = 0;
    FILE *f = open_memstream(&s, &n);
    if (!f)
        host_die("snap: no memory", "");
    dump_head(f, 0, 1, 0);
    dump_tracks(f);
    dump_patterns(f);
    dump_scenes(f);
    dump_mod(f);
    fclose(f);
    return s;
}
static void snap_cmd(const char *a)                 /* snap N (1..NSNAP) */
{
    int k = hnum(a) - 1;
    if (!isnum(a) || k < 0 || k >= NSNAP)
        host_die("snap: 1..32", a);
    free(dump_snaps[k]);
    dump_snaps[k] = dump_live();
}
static int snap_expect(const char *a)               /* expect snap N: 1 when the dump now differs from snap N's */
{
    int k = hnum(a) - 1, ln = 1;
    char *now;
    const char *p, *q;
    if (!isnum(a) || k < 0 || k >= NSNAP || !dump_snaps[k]) {
        printf("FAIL snap %s: none kept\n", a);
        return 1;
    }
    now = dump_live();
    for (p = dump_snaps[k], q = now; *p && *p == *q; p++, q++)
        ln += *p == '\n';
    if (!*p && !*q) {
        printf("  ok snap %d\n", k + 1);
        free(now);
        return 0;
    }
    while (p > dump_snaps[k] && p[-1] != '\n')
        p--, q--;
    printf("FAIL snap %d: line %d is \"%.*s\", was \"%.*s\"\n", k + 1, ln, (int)strcspn(q, "\n"), q,
           (int)strcspn(p, "\n"), p);
    free(now);
    return 1;
}
