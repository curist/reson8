/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_slot.c: a slot's page and the sends. A part of pages.c, which says the order. */

/* the instrument's character stage: its type, what it does, and a picture of it (synth.c char_picture: the
 * transfer curve, a crushed or ring-modulated wave, the tilt's response), dry dimmed behind */
/* a slot page, one code for five places (pages.c's slot_*): the effect's name, what it does, the line that says where
 * it runs, and its picture -- the character's curve with the dry one faint behind it (char_picture), the pool's five as
 * the FX pages have drawn them. An effect the pool refused says so (not playing: no memory) */
static uint16_t slot_why(int pg)                     /* why the page's place is silent, BPE_NULL: it plays. A kit with no
                                                      * drum unit runs no slot, Insert 1 or 2 (engine.c NDL, the
                                                      * stretch's dl_rehome mask): said ahead of the memory test, whose
                                                      * "no memory" would be the wrong reason there */
{
    const int trk = slot_trk(pg);
    if ((pg == P_CHARACTER || pg == P_INSERT2) && trk >= 0 && trk < NTRK && is_drum(trk) && (eng_kit_silent >> trk & 1u))
        return S_NOT_PLAYING_NO_DRUM_UNIT;
    return slot_held(pg) ? BPE_NULL : S_NOT_PLAYING_NO_MEMORY;
}
static float pic_atan(float x)                       /* atan x, x >= 0 (a picture's: about 0.001 rad; upstream's) */
{
    int inv = x > 1.0f;
    float y, x2;
    if (inv)
        x = 1.0f / x;
    x2 = x * x;
    y = x * (0.99997726f + x2 * (-0.33262347f + x2 * (0.19354346f + x2 * (-0.11643287f + x2 * (0.05265332f -
                                                                                              x2 * 0.01172120f)))));
    return inv ? 1.57079633f - y : y;
}
/* (ours) a slot's value j as its picture draws it: slot_get's, from a track's values v (mod_shown's: MOD VIEW's); the
 * master's (v 0) slot_get's own, as upstream's picture leaves Master FX's */
static int slot_seen(int p, int j, const uint8_t *v)
{
    const int ef = slot_ef(p), id = slot_id(p, ef, j);
    if (!v || id < 0)
        return slot_get(p, j);
    return v[id];
}
static void draw_slot_pg(int pg)
{
        const int ef = slot_ef(pg), mode = slot_mode(pg), trk = slot_trk(pg);
    const int send = pg == P_FX1 || pg == P_FX2, mst = pg == P_MASTER2, drum = trk >= 0 && is_drum(trk);
    const int nomem = !slot_held(pg);
    const uint16_t why = slot_why(pg);
    int32_t x0 = 128, y0 = 8, w = 100, hh = 96;
    uint32_t h = hash_u(hash_u(2166136261u, 0xC4u + (uint32_t)pg), (uint32_t)ef | (uint32_t)mode << 8);
    uint8_t cp[TP_CMIX + 1], ms[NTP];
    const uint8_t *sv = mst ? 0 : mod_shown(trk, proj.trk[trk].par, ms, NTP);   /* (MOD VIEW: at the values the MOD
                                                      * lanes play) */
    char t[64];
    for (int i = 0; i <= TP_CMIX; i++)
        cp[i] = 0;
    if (send)
        h = hash_u(h, (uint32_t)slot_seen(pg, SL_MIX, sv) << 16 | (uint32_t)slot_seen(pg, SL_X1, sv) << 24);
    else
        for (int i = 0; i < 4; i++)
            h = hash_u(h, (uint32_t)slot_seen(pg, SL_K1 + i, sv));
    h = hash_u(hash_u(h, (uint32_t)trk + 2 | (uint32_t)nomem << 8 | (uint32_t)why << 9), (uint32_t)ui.frame / 3);
    cp[TP_CTYPE] = (uint8_t)ef;
    cp[TP_CAMT] = (uint8_t)slot_seen(pg, SL_K1, sv);
    cp[TP_CTONE] = (uint8_t)slot_seen(pg, SL_K2, sv);
    cp[TP_CMIX] = (uint8_t)slot_seen(pg, SL_MIX, sv);
    if (!begin_main(h))
        return;
    s_cat(t, EFX[ef].name);
    t[0] = (char)(t[0] - 32);                        /* (its name a title: "Reverb") */
    ui_t(12, 4, t, FSPEC(FT_L, AL_L, CK_TEXT));
    if (ef == EF_REVERB) {                           /* "Reverb" then its type under it */
        ui_r(12, 40 + FONT_B.h / 2, 4, HRC(4, 2, CK_DIM));
        ui_t(20, 38, RV_NAME[efx_mode_run(mode)], FSPEC(FT_B, AL_L, CK_TEXT));
    } else
        wrap_b(12, 38, 108, &FONT_XS, ABOUT_OFF[ef], K_DIM);
    if (mst)
        bpe_cat(t, S_ON_THE_WHOLE_MIX);
    else if (send)
        bpe_cat(t, pg == P_FX1 ? S_SEND_I : S_SEND_II);
    else if (pg == P_INSERT2)
        bpe_cat(s_cat(bpe_cat(t, S_ON_2), TRACK_NAME[trk]), S_S_BUS_AFTER_INSERT_1);
    else if (drum)
        bpe_cat(s_cat(bpe_cat(t, S_ON_ALL_OF), TRACK_NAME[trk]), S_S_KEYS);
    else
        bpe_cat(s_cat(bpe_cat(t, S_ON_2), TRACK_NAME[trk]), EFX[ef].voice ? S_S_VOICES : S_S_BUS);
    if (why != BPE_NULL)                         /* (not playing: the note's place; where it sits, the foot) */
        wrap_b(12, 74, 80, &FONT_XS, why, K_TEXT);
    else                                         /* where it is: at the foot, clear of the picture (#113) */
        ui_t(12, 88, t, FSPEC(FT_XS, AL_L, CK_DIM));
    {   /* the picture: the character's curve, or the row's own (upstream's draw_slot) */
        int32_t cy = y0 + hh / 2;
        if (ef <= EF_SAMPLER) {
            uint8_t dry[TP_CMIX + 1];
            float ys[101], ds[101];
            pen_t pd = {0}, pn = {0};
            const int pt = ef == EF_TILT || ef == EF_CRUSH || ef == EF_RING || ef == EF_SAMPLER;
            int32_t i;
            for (i = 0; i <= TP_CMIX; i++)
                dry[i] = cp[i];
            dry[TP_CMIX] = 0;                        /* the dry curve: the same with the mix at 0 */
            ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
            if (!pt)
                ui_r(x0 + w / 2, y0, 1, HRC(hh, 0, CK_LINE));
            for (i = 0; i <= w; i++) {
                float u = pt ? (float)i / (float)w : (float)i * 2.0f / (float)w - 1.0f;
                float y = fm_clampf(char_picture(cp, u), -1.2f, 1.2f), d = fm_clampf(char_picture(dry, u), -1.2f, 1.2f);
                ys[i] = (float)cy - y * (float)(hh / 2 - 6) / 1.2f;
                ds[i] = (float)cy - d * (float)(hh / 2 - 6) / 1.2f;
            }
            if (ef != EF_OFF)
                for (i = 0; i <= w; i++)
                    pen_to(&pd, (float)(x0 + i), ds[i], K_FAINT);
            for (i = 0; i < w; i++) {                /* between the curve and the axis, the track's colour thinned */
                int32_t yt = f_floor(ys[i] + 0.5f);
                if (yt < cy)
                    ui_r(x0 + i, yt, 1, HRC(cy - yt, 0, CK_TINT));
                else if (yt > cy)
                    ui_r(x0 + i, cy + 1, 1, HRC(yt - cy, 0, CK_TINT));
            }
            for (i = 0; i <= w; i++)
                pen_to(&pn, (float)(x0 + i), ys[i], ef == EF_OFF ? K_DIM : K_NOW);
        } else if (ef == EF_CHORUS || ef == EF_JUNO) {   /* its two taps' delays over two cycles, crossing
                                                      * (upstream's): the chorus's apart by its depth; juno's wide in I
                                                      * and II, narrow in I+II (only the mode moves it, its byte modulo 3
                                                      * as the kernel's) */
            const float dm = ef == EF_JUNO ? (slot_seen(pg, SL_K1, sv) % 3 == 2 ? 0.15f : 0.9f)
                                           : 0.1f + 0.9f * ((float)slot_seen(pg, SL_K2, sv) / 127.0f);
            pen_t pl = {0}, pr = {0};
            ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
            for (int32_t i = 0; i <= w; i++) {
                float ph = 2.0f * (float)i / (float)w, tri = 4.0f * fm_fabsf(ph - fm_floorf(ph + 0.5f)) - 1.0f;
                pen_to(&pr, (float)(x0 + i), (float)cy + tri * dm * (float)(hh / 2 - 8), K_FAINT);
                pen_to(&pl, (float)(x0 + i), (float)cy - tri * dm * (float)(hh / 2 - 8), K_NOW);
            }
        } else if (ef == EF_DELAY) {                 /* the note, then its repeats at its time, each lower by repeats
                                                      * (upstream's, at this tree's feedback: fx.c's 0.95 x the repeats
                                                      * knob, so the picture shows what plays; the first repeat the mix) */
            const int dv = fx_delay_div(slot_seen(pg, SL_K1, sv));
            const float fb = 0.95f * ((float)slot_seen(pg, SL_K2, sv) / 127.0f);
            const int32_t gap = (int32_t)(160.0f / (float)DIV_NOTE[dv] *
                                          (DIV_MARK[dv] == 'T' ? 0.667f : DIV_MARK[dv] ? 1.5f : 1.0f)) + 3;
            float lv = 1.0f;
            ui_r(x0, y0 + hh - 4, w, HRC(1, 0, CK_LINE));
            for (int32_t x = 0; x <= w && lv > 0.02f; x += gap) {
                const int32_t bh = (int32_t)(lv * (float)(hh - 12));
                cv_rect(x0 + x, y0 + hh - 4 - bh, 3, bh, x ? K_NOW : K_DIM);
                lv = x ? lv * fb : (float)slot_seen(pg, SL_MIX, sv) / 127.0f;
            }
        } else if (ef == EF_LOFI) {                  /* a sine held in steps, the rate's (upstream's) */
            const int32_t st = 4 + (int32_t)((1.0f - (float)slot_seen(pg, SL_K1, sv) / 127.0f) * 12.0f);
            for (int32_t x = 0; x < w; x += st)
                ui_r(x0 + x, cy - (int32_t)(fm_sin_turns((float)x / (float)w) * (float)(hh / 2 - 8)), st, HRC(3, 0, CK_NOW));
        } else if (ef == EF_GATE) {                  /* its 16 steps, each its open part as high as it lets through
                                                      * (upstream's, d3c06339: its pattern, vary, length and mix) */
            const float k2 = (float)slot_seen(pg, SL_K3, sv) / 127.0f, mix = (float)slot_seen(pg, SL_MIX, sv) / 127.0f;
            uint8_t lv[16];
            efx_gate_levels(slot_seen(pg, SL_K1, sv), slot_seen(pg, SL_X1, sv), lv);
            for (int32_t i = 0; i < 16; i++) {
                const float hi = (float)(hh - 8);
                const int32_t sh = (int32_t)((1.0f - mix) * hi);
                const int32_t op = (int32_t)((1.0f - mix + mix * (float)lv[i] / 255.0f) * hi);
                ui_r(x0 + 2 + i * 6, y0 + hh - 4 - sh, 5, HRC(sh + 1, 0, CK_LINE));
                cv_rect(x0 + 2 + i * 6, y0 + hh - 4 - op, 1 + (int32_t)(k2 * 4.0f + 0.5f), op, i & 3 ? K_DIM : K_NOW);
            }
        } else if (ef == EF_TREMOLO) {               /* each side's level over two cycles, the right's faint
                                                      * (upstream's: its depth and pan) */
            const float d = (float)slot_seen(pg, SL_K2, sv) * (0.5f / 127.0f);
            const float pn = (float)slot_seen(pg, SL_K3, sv) * (0.5f / 127.0f);
            pen_t pl = {0}, pr = {0};
            ui_r(x0, y0 + hh - 4, w, HRC(1, 0, CK_LINE));
            for (int32_t i = 0; i <= w; i++) {
                float ph = 2.0f * (float)i / (float)w;
                float gl = 1.0f - d - d * fm_sin_turns(ph), gr = 1.0f - d - d * fm_sin_turns(ph + pn);
                pen_to(&pr, (float)(x0 + i), (float)(y0 + hh - 4) - gr * (float)(hh - 12), K_FAINT);
                pen_to(&pl, (float)(x0 + i), (float)(y0 + hh - 4) - gl * (float)(hh - 12), K_NOW);
            }
        } else if (ef == EF_PHASER || ef == EF_UNIVIBE || ef == EF_AUTOWAH) {   /* the response, 20 Hz .. 20 kHz:
                                                      * the sweep's middle bright, its ends faint (upstream's: the
                                                      * phaser's by its frequency and depth, univibe's by its depth and
                                                      * vibrato, autowah's by its reso) */
            static const float UV[4] = {1.0f, 0.068f, 0.032f, 3.19f};   /* (univibe's stages: dsp/efx_ins.c UV_R) */
            const float k0 = (float)slot_seen(pg, SL_K1, sv) / 127.0f, k1 = (float)slot_seen(pg, SL_K2, sv) / 127.0f;
            const float k2 = (float)slot_seen(pg, SL_K3, sv) / 127.0f;
            const float fq = ef == EF_PHASER ? 100.0f * fm_exp2f(k0 * 5.64f) : 0.0f;   /* (the send's: dsp/fx.c) */
            ui_r(x0, y0 + hh - 4, w, HRC(1, 0, CK_LINE));
            for (int c = 0; c < 3; c++) {
                pen_t pn = {0};
                const float u = c == 0 ? 0.5f : c == 1 ? 0.0f : 1.0f;   /* (where in the sweep) */
                const float fc = ef == EF_PHASER ? fq * fm_exp2f(k1 * 3.0f * (2.0f * u - 1.0f))
                               : ef == EF_UNIVIBE ? 220.0f * fm_exp2f(k1 * 3.2f * u * u) : 180.0f * fm_exp2f(4.3f * u);
                for (int32_t i = 0; i <= w; i++) {
                    const float f = 20.0f * fm_exp2f((float)i / (float)w * 9.97f);
                    float m;
                    if (ef == EF_AUTOWAH) {
                        const float r = f / fc, kq = 2.0f - 1.9f * k1, a = 1.0f - r * r;
                        m = fm_minf(fm_rsqrtf(a * a + kq * kq * r * r) * 0.35f, 1.0f);
                    } else {
                        const float wet = ef == EF_PHASER ? 0.5f : 0.5f + 0.5f * k2;
                        float ph = 0.0f;
                        for (int st = 0; st < 4; st++)
                            ph -= 2.0f * pic_atan(f / (fc * (ef == EF_PHASER ? 1.0f : UV[st])));
                        {
                            const float re = 1.0f - wet + wet * fm_cosf(ph), im = wet * fm_sinf(ph);
                            m = fm_sqrtf(re * re + im * im);
                        }
                    }
                    pen_to(&pn, (float)(x0 + i), (float)(y0 + hh - 4) - m * (float)(hh - 12), c ? K_FAINT : K_NOW);
                }
            }
        } else if (ef == EF_RAT) {                   /* the clip's curve at its gain, the dry line faint (upstream's:
                                                      * its distort) */
            const float g = 1.0f + 60.0f * ((float)slot_seen(pg, SL_K1, sv) / 127.0f);
            float top;
            pen_t pd = {0}, pn = {0};
            {
                float a2 = g * g, sq = fm_rsqrtf(1.0f + a2 * a2);
                top = g * sq * fm_rsqrtf(sq);
            }
            ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
            ui_r(x0 + w / 2, y0, 1, HRC(hh, 0, CK_LINE));
            for (int32_t i = 0; i <= w; i++) {
                float x = (float)i * 2.0f / (float)w - 1.0f, u = g * x, a2 = u * u, sq = fm_rsqrtf(1.0f + a2 * a2);
                pen_to(&pd, (float)(x0 + i), (float)cy - x * (float)(hh / 2 - 6), K_FAINT);
                pen_to(&pn, (float)(x0 + i), (float)cy - u * sq * fm_rsqrtf(sq) / top * (float)(hh / 2 - 6), K_NOW);
            }
        } else if (ef == EF_RUMBLE) {                /* the hit, then the low tail rising as the duck lets go and
                                                      * fading by its decay (2 s across), its waves slower lower
                                                      * (upstream's: its decay, tone and mix) */
            const float k0 = (float)slot_seen(pg, SL_K1, sv) / 127.0f, k1 = (float)slot_seen(pg, SL_K2, sv) / 127.0f;
            const float mx = (float)slot_seen(pg, SL_MIX, sv) / 127.0f, rt = 0.4f * fm_exp2f(k0 * 4.3f);
            const float cyc = 3.0f + 9.0f * k1;
            pen_t pt = {0}, pb = {0};
            ui_r(x0, cy, w, HRC(1, 0, CK_LINE));
            ui_r(x0, y0 + 4, 3, HRC(hh - 8, 0, CK_DIM));
            for (int32_t i = 4; i <= w; i++) {
                float tt = 2.0f * (float)(i - 4) / (float)(w - 4), du = fm_minf(tt * 8.0f, 1.0f);
                float a = mx * du * du * fm_exp2f(-9.966f * tt / rt) * (float)(hh / 2 - 6), wv = fm_sin_turns(tt * cyc);
                pen_to(&pt, (float)(x0 + i), (float)cy - a * wv, K_NOW);
                pen_to(&pb, (float)(x0 + i), (float)cy + a * wv * 0.6f, K_FAINT);
            }
        } else if (ef == EF_REVERB) {                /* rings spreading out, fainter as they go, wider by its size
                                                      * (upstream's) */
            const float k0 = (float)slot_seen(pg, SL_K1, sv) / 127.0f;
            for (int k = 0; k < 6; k++) {
                float rr = 8.0f + (float)k * (4.0f + 4.0f * k0);
                pen_t pn = {0};
                for (int i = 0; i <= 48; i++) {
                    float u = (float)i / 48.0f;
                    pen_to(&pn, (float)(x0 + w / 2) + rr * fm_sin_turns(u + 0.25f), (float)cy + rr * 0.5f * fm_sin_turns(u),
                           k & 1 ? K_DIM : K_NOW);
                }
            }
        }
    }
    cv_blit(0, MAIN_Y);
}
static void draw_sends(void)                         /* the instrument's two sends (a kit's: the key's), named with
                                                      * the effects on them */
{
    int trk = inst_trk(), key = ui.in.dsound % DL_NSOUND, drum = is_drum(trk);
    const uint8_t *p = par_now(trk), *sv = drum ? p + TP_DRUM(key, DP_SEND1) : p + TP_SEND1;
    uint32_t h = hash_u(hash_u(2166136261u, 0x5Eu), (uint32_t)trk | (uint32_t)sv[0] << 4 | (uint32_t)sv[1] << 12 |
                                          (uint32_t)p[TP_LEVEL] << 28);
    char t[32];
    h = hash_u(h, proj.trk[AUX_FX1].par[TP_ENGINE] | (uint32_t)proj.trk[AUX_FX2].par[TP_ENGINE] << 8 |
                      (uint32_t)(drum ? key + 1 : 0) << 16);
    if (!begin_main(h))
        return;
    bpe_cat(s_cat(t, drum ? DL_SOUND_NAME[key] : TRACK_NAME[trk]), S_SENDS_TO);
    ui_t(12, 4, t, FSPEC(FT_B, AL_L, CK_TEXT));
    for (int i = 0; i < 2; i++) {
        int32_t y = 40 + i * 32, v = sv[i] * 132 / 127;
        if (LARGE) {                                 /* large type: the name and the effect on a line, the send under */
            y = 28 + i * 27;
            v = sv[i] * 216 / 127;
            ui_tb(12, y - 2, i == 0 ? S_FX_I : S_FX_II, FSPEC(FT_S, AL_L, CK_TEXT));
            ui_t(228, y, fx_label(AUX_FX1 + i), FSPEC(FT_XS, AL_R, CK_DIM));
            ui_r(12, y + 19, 216, HRC(6, 3, CK_LINE));
            if (v > 0)
                ui_r(12, y + 19, v < 6 ? 6 : v, HRC(6, 3, CK_NOW));
            continue;
        }
        ui_tb(12, y - 2, i == 0 ? S_FX_I : S_FX_II, FSPEC(FT_S, AL_L, CK_TEXT));
        ui_t(12, y + 11, fx_label(AUX_FX1 + i), FSPEC(FT_XS, AL_L, CK_DIM));
        ui_r(92, y + 3, 132, HRC(8, 4, CK_LINE));
        if (v > 0)
            ui_r(92, y + 3, v < 8 ? 8 : v, HRC(8, 4, CK_NOW));
    }
    if (!LARGE && MAIN_H - 17 >= 96)                 /* (the effects are shared: a tester looked for them here,
                                                      * LOOM 3c38fcb, 2026-12-04; where there is room under FX II) */
        ui_tb(12, MAIN_H - 17, S_SET_UP_FX_I_AND_FX_II_ON_GLO, FSPEC(FT_XS, AL_L, CK_DIM));
    cv_blit(0, MAIN_Y);
}
/* a pump's record (the track LFO's and the shared LFO's pages): how far it ducked (0..1) over the last 208 frame
 * pairs, the newest at the right, a line hanging from the top (no duck) and a dot at now; key: whose (a track, NTRK the
 * shared LFO), a new one starting flat */
static void duck_trace(int key, float v, int32_t x0, int32_t top, int32_t w, int32_t span)
{
    static uint8_t rec[208];
    static uint32_t at;
    static int16_t who = -1;
    const uint32_t now = ui.frame / 2u;
    uint32_t n = now - at;
    uint8_t q = (uint8_t)(v <= 0.0f ? 0 : v >= 1.0f ? 255 : (int)(v * 255.0f));
    pen_t pn = {0};
    if (w > 208)
        w = 208;
    if (key != who) {
        who = (int16_t)key;
        memset(rec, 0, sizeof rec);
        n = 1;
    }
    at = now;
    if (n > (uint32_t)w)
        n = (uint32_t)w;
    if (n) {
        for (int32_t x = 0; x < w; x++)
            rec[x] = x + (int32_t)n < w ? rec[x + n] : q;
    }
    ui_r(x0, top, w, HRC(1, 0, CK_LINE));
    for (int32_t x = 0; x < w; x++)
        pen_to(&pn, (float)(x0 + x), (float)top + (float)rec[x] * (float)span * (1.0f / 255.0f), K_NOW);
    ui_r(x0 + w - 3, top + rec[w - 1] * span / 255 - 3, 6, HRC(6, 3, CK_TEXT));
}
