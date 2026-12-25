/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_players.c: the LFO, the players and a step's notes. A part of pages.c, which says the order. */

/* an LFO shape at phase ph (0..1), -1..1: 0 sine, 1 saw (falling), 2 exponential, 3 square, 4 blip, 5 ramp (rising) */
static float lfo_shape_v(int shape, float ph)
{
    switch (shape) {
    case 1: return 1.0f - 2.0f * ph;
    case 2: return 2.0f * fm_exp2f(-8.0f * ph) - 1.0f;
    case 3: return ph < 0.5f ? 1.0f : -1.0f;
    case 4: return ph < 0.08f ? 1.0f : -1.0f;
    case 5: return 2.0f * ph - 1.0f;
    default: return fm_sin_turns(ph);
    }
}
static void draw_lfo(void)
{
    int trk = sel_trk();
    const uint8_t *p = par_now(trk);
    int lt = p[TP_LTYPE] % NLT, sh = p[TP_LX2];
    uint32_t h = hash_u(hash_u(2166136261u, 0x1Fu), (uint32_t)trk | (uint32_t)lt << 4 | (uint32_t)p[TP_LAMT] << 8 |
                                          (uint32_t)sh << 16 | (lt ? ui.frame / 2 : 0u) << 24);
    int32_t x0 = 16, y0 = 12, w = 208, hh = 84, cy = y0 + hh / 2, amp = 6 + p[TP_LAMT] * (hh / 2 - 8) / 127;
    uint32_t r = 12345u;
    if (!begin_main(h))
        return;
    ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
    if (lt == LT_OFF)
        ui_tb(120, 40, S_LFO_OFF_2, FSPEC(FT_S, AL_C, CK_DIM));
    if (lt == LT_PUMP) {                          /* a pump: a record of its duck, scrolling (duck_trace) */
        duck_trace(trk, engine_duck_now(trk), x0, y0 + 6, w, hh - 12);
        ui_tb(x0, y0 + hh + 3, S_PUMPS_THIS_TRACK_S_VOLUME, FSPEC(FT_XS, AL_L, CK_DIM));
        cv_blit(0, MAIN_Y);
        return;
    }
    {
        pen_t pn = {0};
        float scroll = (float)(ui.frame / 2u) * 2.0f;     /* the curve slides left as it runs */
        (void)r;
        for (int32_t x = 0; lt && x <= w; x++) {
            float u = (float)x + scroll, v;              /* v: -1..1 */
            if (lt == LT_WAVE && sh == 4) {              /* random: a held value a cycle (128 px), stepped */
                uint32_t k = (uint32_t)(u / 128.0f), h0 = (k * 2654435761u) >> 8;
                v = (float)(h0 & 1023u) / 511.5f - 1.0f;
            } else if (lt == LT_WAVE || lt == LT_WOBBLE) /* their shapes (synth.c lfo_wave_value, lfo_wave_trem) */
                v = lfo_shape_v(lt == LT_WAVE ? (sh & 3) == 1 ? 0 : (sh & 3) == 0 ? 3 : (sh & 3) == 2 ? 5 : 1 : sh,
                                u / 128.0f - fm_floorf(u / 128.0f));
            else if (lt == LT_DRIFT) {                   /* a held random value every 24 px, slewed between */
                uint32_t k = (uint32_t)(u / 24.0f), h0 = (k * 2654435761u) >> 8, h1 = ((k + 1u) * 2654435761u) >> 8;
                float t = (u - (float)k * 24.0f) / 24.0f, s0 = (float)(h0 & 1023u) / 511.5f - 1.0f,
                      s1 = (float)(h1 & 1023u) / 511.5f - 1.0f;
                t = t * t * (3.0f - 2.0f * t);
                v = s0 + (s1 - s0) * t;
            } else {                                     /* pump: down at once, back up exponentially */
                float t = (u - fm_floorf(u / 48.0f) * 48.0f) / 48.0f;
                v = 1.0f - 2.0f * ease_exp(t);
            }
            pen_to(&pn, (float)(x0 + x), (float)cy - v * (float)amp, K_NOW);
        }
    }
    if (lt == LT_WAVE || lt == LT_DRIFT) {
        char t[48], num[16], unit[6], *e = bpe_cat(t, S_TO);
        const int mod = p[TP_LDEST] & 3;
        if (!is_midi(trk) && mod != LD_AMP)      /* ("to filter cutoff", "to pitch"; a MIDI track's: "to cc 74, free") */
            e = bpe_cat(s_cat(e, mod == LD_SYNTH ? EG_NAME[p[TP_ENGINE] % NENGINE] : mod == LD_ENV ? "envelope" : "filter"),
                        S_LIT);
        else if (!is_midi(trk) && p[TP_LX] > 2)      /* ("to insert 1, delay time") */
            e = s_cat(s_cat(e, p[TP_LX] < 6 ? "insert 1" : "insert 2"), ", ");
        tp_text_par(TP_LX, p[TP_LX], p, num, unit);
        e = s_cat(e, num);
        if (is_midi(trk) ? p[TP_LDEST] : p[TP_LDEST] >= LD_FREE)
            bpe_cat(e, S_FREE);
        ui_t(x0, y0 + hh + 3, t, FSPEC(FT_XS, AL_L, CK_DIM));
    } else if (lt)
        ui_t(x0, y0 + hh + 3, tp_info_par(TP_LTYPE, p)->names[lt], FSPEC(FT_XS, AL_L, CK_DIM));
    cv_blit(0, MAIN_Y);
}
#define BLACK_KEY(n) ((0x54Au >> ((n) % 12)) & 1)          /* C# D# F# G# A#: a black key's semitones */
/* a drawn key at rest, and one sounding or pressed: a light theme's black keys are its text's color, so theirs is the
 * ground's */
static uint16_t key_rest(int blk) { return !blk ? K_PANEL2 : theme_day() ? K_TEXT : K_BG; }
static uint16_t key_lit(int blk) { return blk && theme_day() ? K_BG : K_TEXT; }
static void black_key(int32_t x, int32_t y, int32_t h, uint16_t c, int rest)   /* outlined at rest, and when it is the ground */
{
    if (rest || c == K_BG)
        cv_frame(x, y, 9, h, 2, !rest ? K_TEXT : c == K_BG ? K_DIM : K_LINE, c);
    else
        cv_round(x, y, 9, h, 2, c);
}
#ifdef PLAT_HOST
static int pages_arp_lit(int note)                  /* (the tests' arlitN: the light on the key showing note, -1 off) */
{
    int k = note - (KEY_BASE + pl_oct * 12);
    return k < 0 || k >= 27 ? -1 : pl_lit[k];
}
#endif
#ifdef PLAT_HOST
static char play_line[64];                           /* the Players line as last drawn, and the keys lit (expect playline, */
static uint32_t play_hi;                             /* playhi) */
#endif
static int pl_on(int n) { return n >= 0 && n < 128 && (drawn.pl.on[n >> 5] >> (n & 31) & 1u); }
static void draw_players(void)
{
    int trk = sel_trk(), pl = pl_type(trk);
    const pl_drawn_t *pr;
    uint32_t h;
    char t[64], *e;
    uint8_t nt[16];
    int nn = 0, nall = 0, off_lo = 0, off_hi = 0;
    const int base = KEY_BASE + ui.oct * 12;
    const felucca_font_t *lf = LY(&FONT_S, &FONT_XS);
    pr = &drawn.pl;
    h = hash_u(hash_u(2166136261u, 0x9Cu), (uint32_t)trk | (uint32_t)pl << 4 | (uint32_t)arp_chords(trk) << 7 | (uint32_t)pr->nheld << 8 |
                                          (uint32_t)pr->nchord << 12 | (uint32_t)pr->chord[0] << 24);
    for (int i = 0; i < 16; i++)
        h = hash_u(h, pr->held[i]);
    for (int i = 0; i < SN * 2; i++)
        h = hash_u(h, pr->chord[i]);
    for (int i = 0; i < 4; i++)
        h = hash_u(hash_u(h, pr->phys[i]), pr->on[i]);
    for (int k = 0; k < 27; k++)                     /* (the arp's light: what the keys' inks are made of) */
        h = hash_u(h, pl_lit[k]);
    h = hash_u(h, (uint32_t)ui.oct + 8u | (uint32_t)proj.trk[trk].par[TP_P3] << 8);   /* (strum's chord knob: its line) */
    if (!begin_main(h))
        return;
    if (is_drum(trk)) {
        ui_tb(12, 4, S_NO_PLAYER, FSPEC(FT_B, AL_L, CK_DIM));
        cv_text_b(12, 24, F_CAP, S_KITS_PLAY_SOUNDS_NOT_NOTES_SO_THEY_HAVE_NO_PLAYER, K_DIM);
        cv_text_b(12, LY(48, 40), LY(&FONT_S, F_CAP), S_PRESS_SELECT_FOR_WEAVE, K_DIM);
        cv_blit(0, MAIN_Y);
        return;
    }
    int32_t ty = title_sub(tp_info_par(TP_PLAYER, proj.trk[trk].par)->names[pl],
                           pl == PL_OFF ? S_KEYS_PLAY_NORMALLY : pl == PL_ARP ? arp_chords(trk) ? S_EACH_KEY_ADDS_ITS_CHORDS_NOTES
                           : S_HELD_NOTES_PLAY_ONE_AFTER_ANOTHER
                           : pl == PL_STRUM ? S_ONE_KEY_STRUMS_THE_CHORD_SEVERAL_SET_IT
                           : pl == PL_RAND ? S_PLAYS_NOTES_FROM_THE_POOL_AT_RANDOM : S_EACH_NOTE_HOLDS_UNTIL_THE_NEXT, K_DIM);
    const int dial = pl == PL_STRUM ? proj.trk[trk].par[TP_P3] : CH_HELD;   /* (KNOB 4's shape: no held chord shown) */
    for (int n = 0; n < 128; n++)
        if (pl_on(n)) {
            nall++;
            if (nn < 16)
                nt[nn++] = (uint8_t)n;
            off_lo |= n < base, off_hi |= n >= base + 27;
        }
    e = bpe_cat(t, nn ? is_midi(trk) ? S_SENT_2 : S_HELD_3 : pl == PL_STRUM ? S_CHORD_2 : S_HELD_2);
    if (nn) {                                        /* what the track holds now, over the shape or the keys */
        if (nn == nall && (e = chord_name(nt, nn, e))[-1] == ' ' && e[-2] == ' ')
            e[-1] = 0;                               /* (one space before the first note) */
        chord_notes(t, nt, nn, nall, lf, 216, (int)sizeof t);
    } else if (dial > CH_HELD && dial < NCHORD) {
        e = bpe_cat(s_cat(e, CHORD_N[dial]), dial < CH_FIXED ? S_IN_THE_SCALE_ON_ANY_KEY
                                         : dial == CH_COND ? S_THE_CONDUCTORS_CHORD : S_ON_ANY_KEY);
    } else if (pl == PL_STRUM) {
        const int nc = pr->nchord < SN * 2 ? pr->nchord : SN * 2;
        chord_name(pr->chord, nc, e);
        chord_notes(t, pr->chord, nc, nc, lf, 216, (int)sizeof t);
    } else {
        for (int i = 0; i < pr->nheld && i < 8; i++) {
            if (i)
                e = bpe_cat(e, S_LIT);
            e = note_name(pr->held[i], e);
        }
        if (!pr->nheld)
            e = bpe_cat(e, S_LIT_10);
    }
#ifdef PLAT_HOST
    memcpy(play_line, t, sizeof play_line);
    play_hi = 0;
    for (int k = 0; k < 27; k++)
        play_hi |= (uint32_t)pl_on(base + k) << k;
#endif
    text_fit(12, LY(48, ty), lf, t, 216, K_TEXT);
    {   /* the keys as they are under the hands (F3 .. G5 at this octave): down (held, or latched by hold) in the track's
         * ink, the notes the track holds now bright (whoever plays them: a step, the keys, MIDI in), the strum's chord marked under its keys (large type: shorter) */
        int wi = 0;
        int32_t wx[27], y0 = LY(64, ty + 21), wh = LY(44, MAIN_H - ty - 29), bh = LY(27, (MAIN_H - ty - 29) * 3 / 5), ww = 13;
        uint16_t ink = trk_ink(trk);
        for (int k = 0; k < 27; k++)                 /* the white keys first, then the black on top */
            wx[k] = BLACK_KEY(base + k) ? 6 + wi * ww + 2 - 4 : 6 + (wi++) * ww + 2;
        for (int pass = 0; pass < 2; pass++)
            for (int k = 0; k < 27; k++) {
                int n = base + k, blk = BLACK_KEY(n), down = 0, snd = pl_on(n), ch = 0;
                uint32_t lit;
                if (blk != pass)
                    continue;
                for (int i = 0; i < pr->nheld && i < 16; i++)
                    down |= pr->held[i] == n;
                down |= n < 128 && (pr->phys[n >> 5] >> (n & 31) & 1u);
                for (int i = 0; i < pr->nchord && i < SN * 2; i++)
                    ch |= pr->chord[i] == n;
                lit = pl_lit[k];                     /* the arp's note, easing out (a cut switched it and strobed) */
                uint16_t c = snd ? key_lit(blk) : down ? ink : key_rest(blk);
                if (lit)
                    c = col_mix(c, key_lit(blk), lit * (16u / ARP_LIT_STEPS));
                if (blk)
                    black_key(wx[k], y0, bh, c, !snd && !down && !lit);
                else
                    cv_round(wx[k], y0, ww - 1, wh, 2, c);
                if (ch && pl == PL_STRUM && dial == CH_HELD)   /* the chord a key strums: a dot under each of its notes */
                    cv_round(wx[k] + (blk ? 2 : 3), blk ? y0 + bh + 3 : y0 + wh + 3, 5, 4, 2, ink);
            }
        for (int i = 0; i < pr->nheld && i < 16; i++)    /* a note off these keys (another octave): an arrow */
            off_lo |= pr->held[i] < base, off_hi |= pr->held[i] >= base + 27;
        if (off_lo)
            cv_text_b(2, LY(48, ty), &FONT_XS, S_LIT_6, ink);
        if (off_hi)
            cv_text_b(229, LY(48, ty), &FONT_XS, S_LIT_7, ink);
    }
    cv_blit(0, MAIN_Y);
}
/* the pitch classes a random track may use at present (the pool picker's dots): its follow mode's notes */
static int rand_in_scale(int t, int pc)
{
    int mode = proj.trk[t].par[TP_BRAIN] % NBM;
    if (!((seq.brain_route >> t) & 1u) || mode == BM_NO)
        return 0;
    if (mode >= BM_HARMONY && seq.brain_chord) {
        for (int i = 0; i < SN; i++) {
            int n = (int)(seq.brain_chord >> (8 * i)) & 0xFF;
            if (n && n % 12 == pc)
                return 1;
        }
        return 0;
    }
    return (BRAIN_SCALE[seq.brain_scale % NBS] >> (((pc - seq.brain_key) % 12 + 12) % 12)) & 1u;
}
/* the random pool picker (chord mode on a PL_RAND track): the keys toggle pitch classes of the current
 * pattern's pool; a dot under a key marks the notes the track's follow mode allows */
static void draw_step_pool(void)
{
    int trk = sel_trk(), pat = ui.in.sel_pat % NPATT;
    uint16_t pool = lane_pool_get(pats.lane, trk, pat);
    uint32_t h = hash_u(hash_u(hash_u(2166136261u, 0xC4u),
                               (uint32_t)trk | (uint32_t)pat << 4 | (uint32_t)ui.oct << 12), pool);
    char t[48], *e;
    for (int i = 0; i < NKEYS; i++)
        h = hash_u(h, ui.kmode[i] == KM_STEPCHORD ? (uint32_t)ui.knote[i] + 1u : 0u);
    h = hash_u(hash_u(h, seq.brain_chord), (uint32_t)seq.brain_key | (uint32_t)seq.brain_scale << 8 |
                                                  (uint32_t)seq.brain_route << 16);
    if (!begin_main(h))
        return;
    num_s((uint32_t)pat + 1u, bpe_cat(t, S_POOL_P));
    ui_t(12, 4, t, FSPEC(FT_B, AL_L, CK_REC));
    ui_tb(12 + text_w(&FONT_B, t) + 8, 4, S_HOME_TO_EXIT, FSPEC(FT_XS, AL_L, CK_DIM));
    e = bpe_cat(t, S_NOTES_3);
    if (!pool)
        e = bpe_cat(e, S_ALL);
    else {
        int any = 0;
        for (int i = 0; i < 12; i++)
            if (pool >> i & 1u) {
                if (any)
                    e = bpe_cat(e, S_LIT);
                e = note_name(60 + i, e);
                any = 1;
            }
    }
    ui_tf(12, 24, t, FWCAP(FT_S, 216, CK_TEXT, 0));
    {
        int base = KEY_BASE + ui.oct * 12, wi = 0;
        int32_t wx[27], y0 = 48, wh = 44, bh = 27, ww = 13;
        uint16_t ink = trk_ink(trk);
        for (int k = 0; k < 27; k++)
            wx[k] = BLACK_KEY(base + k) ? 6 + wi * ww + 2 - 4 : 6 + (wi++) * ww + 2;
        for (int pass = 0; pass < 2; pass++)
            for (int k = 0; k < 27; k++) {
                int n = base + k, blk = BLACK_KEY(n), on = 0, down = 0, sc = rand_in_scale(trk, n % 12);
                if (blk != pass)
                    continue;
                on = (pool >> (n % 12)) & 1u;
                for (int i = 0; i < NKEYS; i++)
                    down |= ui.kmode[i] == KM_STEPCHORD && ui.knote[i] == n;
                {
                    uint16_t c = down ? key_lit(blk) : on ? ink : key_rest(blk);
                    if (blk)
                        black_key(wx[k], y0, bh, c, !down);
                    else
                        cv_round(wx[k], y0, ww - 1, wh, 2, c);
                    if (sc)                           /* a note the follow mode allows: a dot under its key */
                        ui_r(wx[k] + (blk ? 2 : 3), y0 + wh + 3, 5, HRC(3, 0, CK_NOW));
                }
            }
    }
    cv_blit(0, MAIN_Y);
}
/* chord mode (a step held, SEQ tapped), on Steps: the keys are a keyboard (Players') writing the held step's chord
 * instead of playing it. Shown in red (K_REC), as every lock is: the step's own notes lit in the track's ink, a key
 * still down bright, so the chord being built is always legible, not "in limbo" */
static void draw_step_chord(void)
{
    int trk = sel_trk(), first = sel_first_step();
    const step_t *st;
    uint32_t h;
    int s;
    if (first == 0xFF)
        first = 0;                               /* (drawn before an editor's first capture: the first cell) */
    s = ui.in.sel_bar * 16 + first;
    st = pst(&pats.pat[is_seqt(trk) ? trk : 0][ui.in.sel_pat % NPATT], (ui.in.sel_bar * 16 + first) % NSTEP);   /* (read: drawing takes no page) */
    h = hash_u(hash_u(2166136261u, 0xC2u), (uint32_t)trk | (uint32_t)s << 5 | (uint32_t)ui.oct << 13);
    char t[48], *e;
    uint8_t nt[SN];
    int any = 0;
    for (int i = 0; i < SN; i++)
        h = hash_u(h, st->note[i]);
    for (int i = 0; i < NKEYS; i++)
        h = hash_u(h, ui.kmode[i] == KM_STEPCHORD ? (uint32_t)ui.knote[i] + 1u : 0u);
    if (!begin_main(h))
        return;
    num_s((uint32_t)s + 1u, bpe_cat(t, S_STEP_4));
    ui_t(12, 4, t, FSPEC(FT_B, AL_L, CK_REC));
    ui_tb(12 + text_w(&FONT_B, t) + 8, 4, S_HOME_TO_EXIT, FSPEC(FT_XS, AL_L, CK_DIM));
    for (int i = 0; i < SN; i++)
        if (st->note[i])
            nt[any++] = st->note[i];
    e = chord_name(nt, any, bpe_cat(t, S_CHORD_2));
    any = 0;
    for (int i = 0; i < SN; i++)
        if (st->note[i]) {
            if (any)
                e = bpe_cat(e, S_LIT);
            e = note_name(st->note[i], e);
            any = 1;
        }
    if (!any)
        e = bpe_cat(e, S_LIT_10);
    ui_tf(12, 24, t, FWCAP(FT_S, 216, CK_TEXT, 0));
    {
        int base = KEY_BASE + ui.oct * 12, wi = 0;
        int32_t wx[27], y0 = 48, wh = 44, bh = 27, ww = 13;
        uint16_t ink = trk_ink(trk);
        for (int k = 0; k < 27; k++)
            wx[k] = BLACK_KEY(base + k) ? 6 + wi * ww + 2 - 4 : 6 + (wi++) * ww + 2;
        for (int pass = 0; pass < 2; pass++)
            for (int k = 0; k < 27; k++) {
                int n = base + k, blk = BLACK_KEY(n), on = 0, down = 0;
                if (blk != pass)
                    continue;
                for (int i = 0; i < SN; i++)
                    on |= st->note[i] == n;
                for (int i = 0; i < NKEYS; i++)
                    down |= ui.kmode[i] == KM_STEPCHORD && ui.knote[i] == n;
                {
                    uint16_t c = down ? key_lit(blk) : on ? ink : key_rest(blk);
                    if (blk)
                        black_key(wx[k], y0, bh, c, !on && !down);
                    else
                        cv_round(wx[k], y0, ww - 1, wh, 2, c);
                }
            }
    }
    cv_blit(0, MAIN_Y);
}
