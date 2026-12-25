/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' drawn.c: the frame's one copy of what the render writes, the alerts and the header. A part of pages.c, which says the order. */

/* ---------------------------------------------------------- alerts --- */
#define AL_X 28
static void alert_box(int kind)
{
    uint16_t fill = kind == AL_ASK ? K_REC : kind == AL_NO ? K_PANEL2 : K_PANEL;
    uint16_t edge = kind == AL_ASK ? K_TEXT : kind == AL_NO ? K_TEXT : K_DIM;
    uint16_t badge = kind == AL_ASK ? K_BG : kind == AL_NO ? K_TEXT : K_DIM;
    uint16_t mark = kind == AL_ASK ? K_REC : K_BG;
    int32_t bx = 6, by = (HDR_H - 16) / 2;
    cv_round(1, 1, 238, HDR_H - 2, 7, edge);
    cv_round(2, 2, 236, HDR_H - 4, 6, fill);
    cv_round(bx, by, 16, 16, 8, badge);
    if (kind == AL_DONE) {
        for (int j = 0; j < 3; j++)
            cv_rect(bx + 4 + j, by + 7 + j, 2, 2, mark);
        for (int j = 0; j < 5; j++)
            cv_rect(bx + 7 + j, by + 9 - j, 2, 2, mark);
    } else if (kind == AL_UNDO || kind == AL_REDO) {
        int f = kind == AL_REDO, o = f ? -1 : 1;
        cv_rect(bx + 5 + o, by + 5, 6, 2, mark);
        cv_rect(bx + (f ? 4 : 10) + o, by + 5, 2, 6, mark);
        cv_rect(bx + 5 + o, by + 9, 6, 2, mark);
        for (int j = 0; j < 3; j++)
            cv_rect(bx + (f ? 13 - j : 2 + j) + o, by + 6 - j, 1, 2 * j + 1, mark);
    } else
        text_c_b(bx + 8, cap_y(by, 16, &LFONT_B), &LFONT_B, kind == AL_ASK ? S_LIT_8 : kind == AL_NO ? S_LIT_9 : S_I, mark);
}
static void tempo_text(char *t)                      /* "120.0" */
{
    char *e = num_s(proj.tempo_x10 / 10u, t);
    *e++ = '.';
    num_s(proj.tempo_x10 % 10u, e);
}
/* the engine's meters (eng_peak, the loudest since the last look), taken once a frame for everything that reads them:
 * the header's meter, the Mix page, the engine pictures */
static uint16_t ui_peak[NALLTRK];
static uint8_t ui_ghost[NTRK];                   /* (eng_ghost, taken with the meters) */
static void meters_take(void)
{
    for (int t = 0; t < NALLTRK; t++) {
        ui_peak[t] = eng_peak[t];
        eng_peak[t] = 0;
    }
    for (int t = 0; t < NTRK; t++) {
        ui_ghost[t] = eng_ghost[t];
        eng_ghost[t] = 0;
    }
}
static float lin_db(float g);
/* ---- what the render writes and the pages draw: one moment's a frame ---- */
/* The audio render writes the sequencer's and the engine's state from its interrupt, mid-draw, and a page taller than
 * the strip is drawn once a band, three times a frame (gfx_bands): a page reading that state live drew one moment's
 * top third and another's bottom third -- the waveforms, the kit's pads, the arp's key, the MIDI light, the MOD track,
 * the playheads (tools/lint_band_reads.py). So the pages draw `drawn`, taken once a frame by drawn_take (ui.c, before
 * the frame's follow-ups and its draws) under the lock: one moment, every track's and every band's. What fades is
 * worked out from it and the frame's clock (drawn.now), from the hit's own moment -- never eased in a draw, and never
 * by writing the render's value back (the pads' ease did, and a hit landing between its read and its write was lost).
 * Two takes stay their own: MOD VIEW's lanes (mv_take: their values and targets one moment's, at its own pace) and the
 * pictures' scope and wave (the picture that shows one takes it once a frame: too large to copy every frame) */
#define ARP_LIT_STEPS 4                              /* the arp's light (pl_light): 4 steps over 200 ms */
#define ARP_LIT_MS    200
typedef struct {                                     /* (a player, as the Players page draws it: the frame's copy, not
                                                      * the whole player -- the RAM is the pool's) */
    uint8_t held[16], nheld;
    uint8_t arp_note;
    uint8_t arp_att;                                 /* (every note on, counted: the attack, for the same pitch and a
                                                      * restart alike -- a long gate's off and on can both fall inside
                                                      * a frame, and arp_pos restarts with a phrase) */
    uint8_t chord[SN * 2], nchord;
    uint32_t phys[4];
    uint32_t on[4];                                  /* (the pitches the track holds now, after the conductor and the
                                                      * player, bit note: engine_trk_held; LOOM 2b0f32c3) */
} pl_drawn_t;
static struct {
    uint32_t now;                                    /* the frame's clock (ms), read after the moments below */
    uint8_t step[NSEQT];                             /* the playheads (eng_step) */
    uint32_t tick;                                   /* the sixteenths (seq.step_tick: WEAVE's Steps) */
    uint8_t mod_pat, mod_pos;                        /* the MOD pattern playing and its step (S27) */
    uint8_t mod_n, mod_own;                          /* MOD VIEW's lanes: their count, owners and targets (mv_take's
                                                      * moment, with their values: S27) */
    uint16_t mod_tgt[NMODL];
    uint8_t drum_lvl[NDRUM];                         /* the selected kit's last hits, 255 full, and their moments */
    uint32_t drum_ms[NDRUM];
    uint32_t midi_ms;                                /* the selected track's last note out (its port light) */
    pl_drawn_t pl;                                   /* the selected track's player (Players) */
    uint32_t nstep;                                  /* the selected track's steps since its step 1 (seq.h nstep: a
                                                      * drum of its own length's light, shown_pos), and it weaving */
    uint8_t wv;
} drawn;
/* (LOOM 3aacb093) the steps sound snd (0..10; 0xFF: the whole pattern) of track trk's pattern pt goes round: a kit
 * sound's own length as it plays (pattern.h LANE_DLEN, no longer than the pattern), else the pattern's */
static int snd_len(int trk, int pt, int snd)
{
    const tpat_t *tp = &pats.pat[trk % NSEQT][pt % NPATT];
    const int n = snd < NDRUM && is_drum(trk) ? drum_len_plays(drum_len(pats.lane, trk, pt % NPATT, snd), tp) : 0;
    return n ? n : tp_len(tp);
}
/* the steps the notes shown go round after, and where they are: the drum shown's own (shown_own, 0 none), or the
 * pattern's */
static int shown_own(int trk)
{
    return is_drum(trk) ? drum_len_plays(drum_len(pats.lane, trk, cur_pat(trk), ui.in.dsound % NDRUM), tpat(trk)) : 0;
}
static int shown_len(int trk) { const int n = shown_own(trk); return n ? n : tp_len(tpat(trk)); }
static int shown_pos(int trk)
{
    const int n = shown_own(trk);
    return n && trk == sel_trk() && !drawn.wv ? (int)(drawn.nstep % (uint32_t)n) : drawn.step[trk % NSEQT];
}
/* the arp's light: the key its note sounds now, eased out rather than cut, so a fast arp does not strobe the Players
 * page (4 steps over 200 ms -- past a 1/16's 125 ms at 120 BPM with room for the clock's jitter, so the light is still
 * up when the next note lands; at a 1/8 or slower it dims out between notes, which is what a slow arp should show).
 * Advanced once a frame by drawn_take, from its copy (bands_forget forgets it: pl_started, pl_trk, pl_oct, pl_att,
 * pl_lit) */
static uint8_t pl_started;
static int8_t pl_trk = -1;
static int8_t pl_oct = 0x7F;                        /* (signed, as ui.oct is: octave -1 is not 255) */
static uint8_t pl_att;                              /* (the arp's attack count its light last came from) */
static uint8_t pl_lit[27];                          /* each key's light, ARP_LIT_STEPS down to 0 */
#ifdef PLAT_HOST
static uint32_t pl_lights;                          /* (the tests' count: how often an attack lit a key) */
#endif
static void pl_light(int trk)
{
    static uint32_t lit_ms, lit_acc;
    uint32_t el, d;
    int i, k;
    el = pl_started ? drawn.now - lit_ms : 0;
    lit_ms = drawn.now;
    pl_started = 1;
    if (pl_trk != trk || pl_oct != ui.oct) {         /* (another track or octave: these lights are the old keys') */
        pl_trk = (int8_t)trk;
        pl_oct = ui.oct;
        pl_att = 0;
        for (i = 0; i < 27; i++)
            pl_lit[i] = 0;
    }
    lit_acc += (el > 1000u ? 1000u : el) * ARP_LIT_STEPS;   /* the light eases out by time, whatever the frame rate
                                                            * -- aged before the new note is lit, so that one is full */
    d = lit_acc / ARP_LIT_MS;
    lit_acc %= ARP_LIT_MS;
    if (d > ARP_LIT_STEPS)
        d = ARP_LIT_STEPS;
    if (d)
        for (i = 0; i < 27; i++)
            pl_lit[i] = (uint8_t)(pl_lit[i] > d ? pl_lit[i] - d : 0u);
    k = (int)drawn.pl.arp_note - (KEY_BASE + ui.oct * 12);
    if (drawn.pl.arp_note && k >= 0 && k < 27 &&     /* the note sounding now: its key goes full -- a new attack,
                                                       * whatever its pitch and however the phrase started */
        drawn.pl.arp_att != pl_att) {
        pl_lit[k] = ARP_LIT_STEPS;
#ifdef PLAT_HOST
        pl_lights++;                                 /* (the tests count the attacks the light came from) */
#endif
    }
    pl_att = drawn.pl.arp_att;
}
static void drawn_take(void)
{
    int trk = sel_trk(), i;
    const player_t *pr = &seq.player[trk < NTRK ? trk : 0];
    uint32_t irq = plat_lock();                      /* (one moment's: a few hundred bytes, the render held off for
                                                      * them; the player's arp note and its attack count read as one) */
    for (int t = 0; t < NSEQT; t++) {
        drawn.step[t] = eng_step[t];
    }
    if (trk < NSEQT) {                               /* (the sequencer's count, a look-ahead's block on at most) */
        drawn.nstep = seq.t[trk].nstep;
        drawn.wv = seq.t[trk].wv_on;
    }
    drawn.tick = seq.step_tick;
    drawn.mod_pat = seq.mod_pat;
    drawn.mod_pos = seq.mod_pos;
    for (int k = 0; k < NDRUM; k++) {
        drawn.drum_lvl[k] = eng_drum_hit[k];
        drawn.drum_ms[k] = eng_drum_hit_ms[k];
    }
    drawn.midi_ms = eng_midi_hit_ms[trk < NTRK ? trk : 0];
    drawn.pl.nheld = pr->nheld;
    drawn.pl.arp_att = pr->arp_att;
    drawn.pl.arp_note = (uint8_t)pr->arp_note;
    drawn.pl.nchord = pr->nchord;
    for (i = 0; i < 16; i++) {
        drawn.pl.held[i] = pr->held[i];
    }
    for (i = 0; i < SN * 2; i++)
        drawn.pl.chord[i] = pr->chord[i];
    for (i = 0; i < 4; i++)
        drawn.pl.phys[i] = pr->phys[i];
    if (trk < NTRK && !is_drum(trk))
        engine_trk_held(trk, drawn.pl.on);
    else
        memset(drawn.pl.on, 0, sizeof drawn.pl.on);
    drawn.now = plat_ms();                           /* (after the moments: a hit stamped before it is never later) */
    plat_unlock(irq);
    pl_light(trk);
}
/* a pad's flash and the MIDI port's light as the frame draws them: the level at the hit eased out by its age, the
 * pads' 0.6 a millisecond (10 a frame at 60 frames/s) and the port's 1.2 (lit ~179 ms: its picture is lit above 40),
 * whatever the frame rate, and every band of the frame the same */
static uint32_t pad_lvl(int k)
{
    uint32_t el = drawn.now - drawn.drum_ms[k], d = (el > 1000u ? 1000u : el) * 3u / 5u;
    return drawn.drum_lvl[k] > d ? drawn.drum_lvl[k] - d : 0u;
}
static uint32_t pad_a(int k) { return pad_lvl(k) >= 200u ? 16u : pad_lvl(k) * 16u / 200u; }   /* its ink, of 16 */
/* the selected kit's drum k hit just now: its black key's flash (leds; LOOM 12fb38fb's pad_hit, read from the frame's
 * copy of the engine's moment of the hit, drawn.drum_ms, as the pads are, for upstream's fade loop) */
static int pad_hit(int k) { return drawn.drum_ms[k] && drawn.now - drawn.drum_ms[k] < 70u; }
static uint32_t midi_lit(void)                      /* (the selected track's: the MIDI page's) */
{
    uint32_t el = drawn.now - drawn.midi_ms, d = (el > 1000u ? 1000u : el) * 6u / 5u;
    return d < 255u ? 255u - d : 0u;
}
/* the header's meter, before the track's pill: what the track plays now (its level after the fader, falling 24 dB
 * a second, -45 to -9 dB: activity more than level; the aux tracks make no sound: what they do now lights it). 0 .. HM_H pixels */
#define HM_H 17
static int hdr_meter(int trk)
{
    static float db = -60.0f;
    static uint32_t last;
    uint32_t now = plat_ms(), dt = now - last;
    float v;
    last = now;
    if (trk >= NTRK && !is_fx(trk)) {            /* COND, THROW: a step with something on it, playing; WEAVE: a
                                                  * track weaving */
        const step_t *st;
        if (trk == AUX_WEAVE)
            return (seq.wv_live | (playing() ? seq.wv_rec : 0)) ? HM_H : 0;
        if (!playing() || trk >= NSEQT)
            return 0;
        st = pst(tpat(trk), drawn.step[trk] % NSTEP);
        return step_empty(st) ? 0 : HM_H;
    }
    v = lin_db((float)ui_peak[trk] * (1.0f / 16383.5f));
    db = fm_maxf(v, db - (float)(dt > 1000u ? 1000u : dt) * 0.024f);
    if (db <= -45.0f)
        return 0;
    return 1 + (int)((fm_minf(db, -9.0f) + 45.0f) * (float)(HM_H - 1) / 36.0f);
}
/* the battery, small and upright at the header's right (plat_battery): three bars from the foot, red at one or none;
 * a USB host powering the FM-1, a bolt instead. 7 wide; -1 (not read yet): nothing */
#define BATT_W (LARGE ? 10 : 7)                 /* (large type: half as big again, rows 3..25) */
static void draw_batt(int32_t x, int b)
{
    uint16_t c = b >= 0 && b <= 1 ? K_REC : K_DIM;
    if (LARGE) {                                     /* the nub, the body 20 px, three bars 4 px; charging: the bolt */
        cv_round(x + 3, 3, 4, 3, 0, c);
        cv_round(x, 6, BATT_W, 20, 2, c);
        ui_r(x + 1, 7, BATT_W - 2, HRC(18, 1, CK_BG));
        if (b == 4) {
            cv_linef((float)x + 6.4f, 9.0f, (float)x + 2.6f, 16.5f, K_TEXT, 1.6f);
            cv_linef((float)x + 2.6f, 16.5f, (float)x + 6.4f, 13.5f, K_TEXT, 1.6f);
            cv_linef((float)x + 6.4f, 13.5f, (float)x + 2.3f, 23.0f, K_TEXT, 1.6f);
            return;
        }
        for (int i = 0; i < b && i < 3; i++)
            cv_rect(x + 2, 20 - i * 6, BATT_W - 4, 4, b <= 1 ? K_REC : K_TEXT);
        return;
    }
    cv_round(x + 2, 3, 3, 2, 0, c);              /* the nub; all of it rows 3..17, by the tempo's digits (6..16) */
    cv_round(x, 5, BATT_W, 13, 1, c);
    ui_r(x + 1, 6, BATT_W - 2, HRC(11, 0, CK_BG));
    if (b == 4) {
        cv_linef((float)x + 4.3f, 7.0f, (float)x + 1.7f, 12.0f, K_TEXT, 1.2f);   /* (about column x + 3, the middle) */
        cv_linef((float)x + 1.7f, 12.0f, (float)x + 4.3f, 10.0f, K_TEXT, 1.2f);
        cv_linef((float)x + 4.3f, 10.0f, (float)x + 1.5f, 16.0f, K_TEXT, 1.2f);
        return;
    }
    for (int i = 0; i < b && i < 3; i++)
        cv_rect(x + 2, 14 - i * 3, BATT_W - 4, 2, b <= 1 ? K_REC : K_TEXT);
}
#ifdef PLAT_HOST
static int msg_too_wide;                         /* hints and messages that did not fit (the host fails on them) */
#endif
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
static void hdr_cut_(const felucca_font_t *f, const char *s, int32_t room)   /* a message's part cut in the header */
{
    static char last[64];
    if (text_w(f, s) <= room || !strncmp(last, s, sizeof last - 1u))
        return;
    strncpy(last, s, sizeof last - 1u);
    printf("  FAIL message cut in the header: %s\n", s);
    msg_too_wide++;
}
#endif
/* The title follows the four step knobs. A latched editor has its own selection in the tag. */
static int step_held(void)
{
    return steps_page(ui.page) && ui.in.held && is_seqt(sel_trk()) && !ui.in.edpg && ui.in.ed != ED_TRICK && !rec_settings();
}
static const char *page_title(void)
{
    static char t[12];
    if (!step_held()) {
        if (ui.page != P_SONG || proj_slot >= NPROJ)        /* (no slot: "Song" as it was) */
            return page_name_of(ui.page, sel_trk());
        char *e = s_cat(t, page_name_of(ui.page, sel_trk()));   /* the Song page names the open project's slot */
        *e++ = ' ';
        num_s((uint32_t)proj_slot + 1u, e);
        return t;
    }
    const int n = __builtin_popcount(ui.in.held);
    if (n > 1)
        bpe_cat(num_s((uint32_t)n, t), S_STEPS);
    else
        num_s((uint32_t)step_shown(ui.in.held_first) + 1u, bpe_cat(t, S_STEP_2));
    return t;
}

/* Keep the header out of ui_frame for flash size (SYNC, 2026-12-14). */
static __attribute__((noinline)) void draw_header(void)
{
    char t[40];
    int mh = 0;
    int msg = plat_ms() < ui.msg_until, rec = recording(), ext = seq.ext, ask = ui.ask, cnt = seq.count_in;
    int pk = BT_PASSKEY();                     /* a pairing's code, waiting to be typed on the phone */
    uint32_t h = hash_u(2166136261u + (uint32_t)(pk + 1) + ((uint32_t)lst.bt << 24) + ((uint32_t)(lst.open ? lst.sub : 0) << 16), ui.page | (uint32_t)msg << 8 | (uint32_t)ui.dirty << 9 | (uint32_t)rec << 11 |
                                         (uint32_t)ext << 12 | (uint32_t)ask << 14 | (uint32_t)proj.tempo_x10 << 16);
    h = hash_u(h, (uint32_t)(plat_battery() + 1));
    h = hash_u(h, (uint32_t)proj_slot);
    h = hash_u(h, (uint32_t)cnt | (uint32_t)playing() << 8 | (uint32_t)is_drum(sel_trk()) << 9 |
                      (uint32_t)page_trk(ui.page) << 10 | (uint32_t)trk_ink(page_trk(ui.page)) << 16);
    h = hash_u(h, (uint32_t)cur_scene() | (uint32_t)seq.rec_wait << 8);
    if (step_held())
        h = hash_u(h, (uint32_t)ui.in.held | (uint32_t)ui.in.bar << 16);
    if (msg)
        h = hash_u(h, ui.msg_until ^ (uint32_t)ui.msg_no << 31);
    if (ask)
        h = hash_s(h, ui.ask_q);
    meters_take();
    if (((ui.page >= P_STEPS && ui.page <= P_PLAYERS3) || ui.page == P_WEAVE) &&
        (ui.page != P_THROWS || sel_trk() == AUX_PUNCH) && !fx_page(ui.page))
        mh = hdr_meter(page_trk(ui.page));
    h = hash_u(h, (uint32_t)mh);
    if (h == ui.sig[0])
        return;
    ui.sig[0] = h;
    cv_begin(240, HDR_H, K_BG);
    if (pk >= 0) {                                   /* (first: a pairing waits only so long) */
        int32_t x;
        alert_box(AL_INFO);
        x = ui_tb(AL_X, 4, S_PIN, FSPEC(FT_B, AL_L, CK_TEXT));
        for (int i = 5, v = pk; i >= 0; i--, v /= 10)
            t[i] = (char)('0' + v % 10);
        t[6] = 0;
        ui_t(x + 8, 4, t, FSPEC(FT_B, AL_L, CK_TEXT));
    } else if (ask) {
        alert_box(AL_ASK);
        if (text_w(&FONT_B, ui.ask_q) <= 206)
            ui_t(AL_X, 4, ui.ask_q, FSPEC(FT_B, AL_L, CK_BG));   /* (the ground on red: the text's ink is 2.6:1 there) */
        else if (text_w(&FONT_S, ui.ask_q) <= 208)
            ui_t(AL_X, 5, ui.ask_q, FSPEC(FT_S, AL_L, CK_BG));
        else
            ui_tf(AL_X, 5, ui.ask_q, FWCAP(FT_XS, 232 - AL_X, CK_BG, 0));
    } else if (cnt && playing()) {
        int32_t x = ui_tb(8, 4, S_COUNT_IN_2, FSPEC(FT_B, AL_L, CK_TEXT));
        num_s((uint32_t)cnt, t);
        ui_t(x + 8, 4, t, FSPEC(FT_B, AL_L, CK_REC));
        ui_r(222, 8, 9, HRC(9, 4, CK_REC));
    } else if (msg) {
        int no = ui.msg_no;
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
#define hdr_cut(f, s, room) hdr_cut_(f, s, room)
#else
#define hdr_cut(f, s, room) ((void)0)
#endif
        int32_t x;
        alert_box(no ? AL_NO : ui.msg_kind);
        {   /* (large type: a long first part a size down, the second after it as room allows) */
            const felucca_font_t *mf = LARGE && text_w(&FONT_B, ui.msg[0]) > 140 ? &LFONT_B : &FONT_B;
            x = cv_text(AL_X, LARGE ? cap_y(0, HDR_H, mf) : 4, mf, ui.msg[0], K_TEXT);
        }
        {   /* the second part smaller when it does not fit (cut only past the smallest) */
            const uint16_t c2 = no ? K_TEXT : K_DIM;   /* (a refusal's box is the lighter panel) */
            int32_t room = 232 - (x + 8);
            const felucca_font_t *f = text_w(&FONT_B, ui.msg[1]) <= room ? &FONT_B
                                    : text_w(&FONT_S, ui.msg[1]) <= room ? &FONT_S
                                    : !LARGE || text_w(&FONT_XS, ui.msg[1]) <= room ? &FONT_XS
                                    : text_w(&LFONT_S, ui.msg[1]) <= room ? &LFONT_S : &LFONT_XS;   /* (large: 15, 12) */
            if (LARGE && f == &LFONT_XS && text_w(f, ui.msg[1]) > room) {   /* (two lines of 12 px in the 30) */
                char l1[48];
                uint32_t n = 0, cut = 0;
                for (; ui.msg[1][n] && n < sizeof l1 - 1u; n++) {
                    l1[n] = ui.msg[1][n];
                    l1[n + 1] = 0;
                    if (l1[n] == ' ' && text_w(f, l1) <= room)
                        cut = n;
                }
                if (cut) {
                    l1[cut] = 0;
                    cv_text(x + 8, 2, f, l1, c2);
                    hdr_cut(f, ui.msg[1] + cut + 1, room);
                    text_fit(x + 8, 14, f, ui.msg[1] + cut + 1, room, c2);
                } else {
                    hdr_cut(f, ui.msg[1], room);
                    text_fit(x + 8, cap_y(0, HDR_H, f), f, ui.msg[1], room, c2);
                }
            } else {
                if (LARGE)                           /* (the normal header's check: ui/say.c say_as) */
                    hdr_cut(f, ui.msg[1], room);
                text_fit(x + 8, LARGE ? cap_y(0, HDR_H, f) : f == &FONT_XS ? 6 : 4, f, ui.msg[1], room, c2);
            }
        }
    } else if (seq.rec_wait && playing()) {      /* recording on the first note: waiting for it */
        ui_tb(8, 4, S_PLAY_A_NOTE, FSPEC(FT_B, AL_L, CK_TEXT));
        ui_r(222, 8, 9, HRC(9, 4, CK_REC));
    } else {
        int32_t r = 232, x = 8, py = LARGE ? 3 : 4, ph = LARGE ? 24 : 17;   /* (large type: taller pills, 30 px) */
        const char *bn = BTN_LABEL[PAGE_BTN[page_group(ui.page)].btn];
        const char *pn = lst.open ? list_title() : page_title();
        int32_t w = text_w(&FONT_XS, bn) + 6;
        if (((ui.page >= P_STEPS && ui.page <= P_PLAYERS3) || ui.page == P_WEAVE || ui.page == P_MOD ||
             ui.page == P_NOFX) &&
            (ui.page != P_THROWS || sel_trk() == AUX_PUNCH) && !fx_page(ui.page)) {   /* a track's page (the MOD track's:
                                                      * its own pill; FX I and II: GLO's, named by their title) */
            int pt = ui.page == P_MOD ? AUX_BRAIN : page_trk(ui.page);
            const char *tn = ui.page == P_MOD ? "MOD" : TRACK_NAME[pt];
            int32_t tw = text_w(&FONT_XS, tn) + 10;
            ui_r(x, py, 5, HRC(ph, 2, CK_PANEL));      /* the meter's well, then its level from the foot */
            if (mh)
                cv_round(x, py + ph - mh * ph / HM_H, 5, mh * ph / HM_H, 2, trk_ink(pt));
            x += 9;
            cv_round(x, py, tw, ph, ph / 2, trk_ink(pt));
            ui_t(x + 5, cap_y(py, ph, &FONT_XS) - 1, tn, FSPEC(FT_XS, AL_L, CK_BG));
            x += tw + 5;
        }
        if (LARGE)
            w += 4;
        {   /* large type: the button's pill gives way when the page's name would not fit even a size down */
            char tt[12];
            int32_t room;
            if (ext)
                bpe_cat(tt, S_EXT);
            else
                tempo_text(tt);
            room = r - (plat_battery() >= 0 ? BATT_W + 5 : 0) - text_w(&FONT_S, tt) - 8 - x;
            if (!LARGE || w + 6 + text_w(&LFONT_B, pn) <= room) {
                ui_r(x, py, w, HRC(ph, 3, CK_DIM));
                ui_r(x + 1, py + 1, w - 2, HRC(ph - 2, 2, CK_BG));
                ui_t(x + (LARGE ? 5 : 3), cap_y(py, ph, &FONT_XS) - 1, bn, FSPEC(FT_XS, AL_L, CK_DIM));
                x += w + 6;
            }
        }
        {   /* the page's name (large type: a size down when it would meet the tempo, the battery) */
            const felucca_font_t *nf = &FONT_B;
            if (LARGE) {
                char tt[12];
                if (ext)
                    bpe_cat(tt, S_EXT);
                else
                    tempo_text(tt);
                int32_t room = r - (plat_battery() >= 0 ? BATT_W + 5 : 0) - text_w(&FONT_S, tt) - 8 - x - (rec ? 16 : 0);
                if (text_w(nf, pn) > room)
                    nf = &LFONT_B;
                if (text_w(nf, pn) > room) {         /* (still too long: as far as it goes) */
                    x = text_fit(x, cap_y(0, HDR_H, nf), nf, pn, room, K_TEXT);
                    nf = 0;
                }
            }
            if (nf)
                x = cv_text(x, LARGE ? cap_y(0, HDR_H, nf) : 4, nf, pn, K_TEXT);   /* (pn: page_name_of) */
        }
        if (plat_battery() >= 0) {               /* the battery at the right, by the tempo */
            r -= BATT_W;
            draw_batt(r, plat_battery());
            r -= 5;
        }
        if (ext)
            bpe_cat(t, S_EXT);
        else
            tempo_text(t);
        r -= text_w(&FONT_S, t);
        ui_t(r, LARGE ? cap_y(0, HDR_H, &FONT_S) : 4, t, FSPEC(FT_S, AL_L, CK_TEXT));
        r -= 6;
        if (rec) {                                   /* (before the scene: the scene gives way) */
            r -= 10;
            ui_r(r, HDR_H / 2 - 4, 9, HRC(9, 4, CK_REC));
            r -= 6;
        }
        num_s((uint32_t)cur_scene() + 1u, bpe_cat(t, S_S));   /* the scene playing, on every page */
        if (r - text_w(&FONT_S, t) >= x + 6) {
            r -= text_w(&FONT_S, t);
            ui_t(r, LARGE ? cap_y(0, HDR_H, &FONT_S) : 4, t, FSPEC(FT_S, AL_L, CK_DIM));
            r -= 6;
        }
        if (ui.dirty && LARGE && r - 8 >= x + 4)    /* large type: unsaved, a dot */
            ui_r(r - 7, HDR_H / 2 - 3, 7, HRC(7, 3, CK_DIM));
        else if (ui.dirty && r - text_w(&FONT_XS, "unsaved") >= x + 6)   /* (where it fits: a long name before it) */
            ui_tb(r - text_w(&FONT_XS, "unsaved"), 5, S_UNSAVED, FSPEC(FT_XS, AL_L, CK_DIM));
    }
    cv_blit(0, 0);
}
