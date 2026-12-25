/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' draw_engine.c: the Engine page and its pictures. A part of pages.c, which says the order. */

/* the engines' pictures (local fork, rated-320, 2026-11-03: the synth engines' drawn models gave way to their waveform,
 * pic_scope; the sample, slice, kit and MIDI pictures stay, each follows its four knobs, p[TP_E1..E4], 0..127) */
/* the engine pictures move while the track sounds and rest when it is quiet: their clock (pic_f) runs only then, and
 * pic_lvl is the track's level (eng_peak, held and falling: a plucked string rings and settles with its note) */
static uint32_t pic_f;
static float pic_lvl;
/* pic_clock's own: the frame it last ran in, the phase in frames and the speed 0..1 it eases, and the track they are for
 * (file scope, not the function's: a reset starts the frame count over and these must go with it — bands_forget) */
static uint32_t pic_last;
static float pic_ft, pic_spd;
static int pic_shown = -1;
/* (the load guard) the frames picture's phase while MOD VIEW is held off by the load: the one moment it was at when the
 * guard tripped, not advanced, used by both the redraw comparison and the drawing. Every MOD VIEW value stops under the
 * guard, and this picture's ripple is one of them; the knob's values still change, so an explicit edit still draws it.
 * bands_forget clears it with the rest (a reset starts the frame count over) */
static uint32_t wt_still_f;
static int wt_still_on;
/* (local fork, rated-320) the synth engines' picture: the track's voices summed as they sound (synth.c's scope: before
 * the pan, the sends), about two periods of its lowest note (scope_view.h: a low one, half of what is read), held still
 * from frame to frame, so a held note or chord stands and a knob's turn shows in a few frames; the height follows the
 * loudest. No voice: the line alone. Read once a frame (every band of the frame draws the same wave, as everything
 * drawn_take copies: read again in each 40-row band, the wave tore across them) */
static void pic_scope(int32_t x0, int32_t y0, int32_t w, int32_t h)
{
    static scope_view_t v;
    static uint32_t read_frame = 0xFFFFFFFFu;
    static int8_t trk = -1;
    const float cy = (float)(y0 + h / 2), amp = (float)(h / 2 - 6);
    pen_t pn = {0};
    ui_r(x0, y0 + h / 2, w, HRC(1, 0, CK_LINE));
    if (w > SV_W)
        w = SV_W;
    if (read_frame != ui.frame) {
        static int16_t sb[SCOPE_SHOW];
        float hz = 0.0f;
        int n = engine_scope_read(sb, SCOPE_SHOW, &hz);
        if (trk != sel_trk() || ui.frame - read_frame > 30u)   /* (another track, or back on the page: nothing to follow) */
            v.on = 0;
        trk = (int8_t)sel_trk();
        read_frame = ui.frame;
        scope_view(&v, sb, hz > 0.0f ? n : 0, hz > 0.0f ? (int)((float)SCOPE_RATE / hz + 0.5f) : 0);
    }
    for (int32_t x = 0; v.on && x <= w; x++)
        pen_to(&pn, (float)(x0 + x), cy - (float)v.y[x] * (1.0f / 16384.0f) * amp, v.loud ? K_NOW : K_DIM);
}

/* the drumline: eleven pads, each key's model, the shown one ringed, hits flashing (pad_a: drawn_take's) */
#define PIC_VEILED 0xFFFFFFFFu                       /* pic_drumline's f: a silent kit's faint pads */
static void pic_drumline(int32_t x0, int32_t y0, int32_t w, int32_t h, const uint8_t *p, uint32_t f)
{
    int32_t pw = w / 6, ph = h / 2;
    for (int k = 0; k < DL_NSOUND; k++) {
        int32_t x = x0 + (k % 6) * pw + 2, y = y0 + (k / 6) * ph + 2;
        if (f == PIC_VEILED) {                       /* a silent kit: the pads faint and bare, under kit_silent_veil */
            cv_rect(x, y, pw - 4, ph - 4, col_mix(K_PANEL, K_BG, 10));
            continue;
        }
        uint32_t a = pad_a(k);                       /* the flash fades (a retrigger brightens it: no dark frame
                                                      * between two hits) */
        static const char *const PAD[] = {"kick", "snare", "hat", "clap", "shakr", "tamb", "strng", "cong", "tom", "fm",
                                             "-", "xkick", "xsnr", "xhat", "xclap", "xtom", "xrim", "xfm",
                                             "xnois", "clang", "sophi"};   /* (10, the sample model's hole: "-" is its
                                                                                 * label; a saved kit, a lane or a
                                                                                 * host script can still hold it) */
        static const char *const PAD4[] = {"kick", "snr", "hat", "clap", "shk", "tmb", "strg", "cga", "tom", "fm",
                                              "-", "xkck", "xsnr", "xhat", "xclp", "xtom", "xrim", "xfm",
                                              "xnoi", "clng", "soph"};   /* (large type:
                                                                                         * four letters at most) */
        _Static_assert(sizeof PAD / sizeof PAD[0] == NDM && sizeof PAD4 / sizeof PAD4[0] == NDM, "a pad name for each model");
        const char *nm = (LARGE ? PAD4 : PAD)[p[TP_DRUM(k, DP_MODEL)] % NDM];
        char t[4];
        uint16_t base = k == ui.in.dsound ? K_PANEL2 : K_PANEL;
        /* (between its two colors the flash is as light as either ink: black or white there, whichever is read) */
        const uint16_t fill = col_mix(base, K_NOW, a), fg = !a ? K_TEXT : a == 16u ? K_BG : ink_on(fill);
        cv_round(x, y, pw - 4, ph - 4, 4, fill);
        if (k == ui.in.dsound)
            cv_frame(x, y, pw - 4, ph - 4, 4, K_SEL, fill);
        if (LARGE) {                                 /* large type: the name alone, the pads in the black keys' order */
            const felucca_font_t *pf = text_w(&FONT_XS, nm) <= pw - 8 ? &FONT_XS : &LFONT_S;   /* (2 px each side) */
            text_c(x + (pw - 4) / 2, cap_y(y, ph - 4, pf), pf, nm, fg);
            continue;
        }
        {
            int32_t tw = text_w(&FONT_XS, nm);
            text_fit(tw <= pw - 9 ? x + (pw - 4 - tw) / 2 : x + 3, y + (ph - 4) / 2 - 6, &FONT_XS, nm, pw - 9, fg);
        }
        num_s((uint32_t)k + 1u, t);
        cv_text(x + 3, y, &FONT_XS, t, !a && k != ui.in.dsound ? K_DIM : fg);
    }
}
/* a silent kit (three kits sound at once): over its faint pads (pic_drumline PIC_VEILED), a box saying why */
static void kit_silent_veil(int32_t x0, int32_t y0, int32_t w, int32_t h)
{
    int32_t bw = w - 40, bh = LARGE ? 64 : 46, bx = x0 + (w - bw) / 2, by = y0 + (h - bh) / 2;
    ui_fr(bx, by, bw, HFR(bh, 6, CK_REC, CK_BG));
    ui_tb(bx + bw / 2, by + (LARGE ? 8 : 6), S_SILENT, FSPEC(FT_B, AL_C, CK_REC));
    ui_tb(bx + bw / 2, by + (LARGE ? 36 : 26), S_ONLY_3_KITS_PLAY, FSPEC(FT_S, AL_C, CK_TEXT));
}
static void pic_clock(int trk)                       /* (the clock eases out: its speed follows the sound up at once and
                                                      * down over ~half a second, so a picture slows to rest, not stops) */
{
    float q = (float)ui_peak[trk] * (1.0f / 16383.5f);   /* (meters_take's) */
    if (trk == pic_shown && ui.frame == pic_last)    /* once a frame (a draw may run more than once in one) */
        return;
    if (trk != pic_shown) {                          /* another track: its own level and speed, not the last one's fade */
        pic_shown = trk;
        pic_lvl = 0.0f;
        pic_spd = q > 0.005f ? 1.0f : 0.0f;
    }
    pic_lvl = fm_maxf(fm_minf(q * 2.0f, 1.0f), pic_lvl * 0.86f);
    if (pic_lvl < 0.01f)
        pic_lvl = 0.0f;
    pic_spd += ((pic_lvl > 0.0f ? 1.0f : 0.0f) - pic_spd) * (pic_lvl > 0.0f ? 0.5f : 0.06f);
    if (pic_spd < 0.02f && pic_lvl <= 0.0f)
        pic_spd = 0.0f;
    pic_ft += pic_spd * (float)(ui.frame - pic_last);
    if (pic_ft >= 16777216.0f)                       /* (a float counts whole frames exactly to 2^24) */
        pic_ft -= 16777216.0f;
    pic_f = (uint32_t)pic_ft;
    pic_last = ui.frame;
}
#ifdef PLAT_HOST
/* (frames.xy) the between-slice fixture's state (par_now: a lock landing inside one banded draw) */
static int wt_between_p = -1, wt_between_v, wt_between_landed;
static uint32_t wt_between_frame = 0xFFFFFFFFu;
static int wt_between_reads;
#endif
/* a track's parameters as they sound now: its own, a lock's or a motion's value over each (engine_live): what the
 * pages' pictures draw, so a recorded motion moves them as it plays back (one buffer: one track at a time) */
static const uint8_t *par_now(int trk)
{
    static uint8_t now[NTP];
    const uint8_t *par = proj.trk[trk].par;
    for (int i = 0; i < NTP; i++) {
        int lv = engine_live(trk, i);
        now[i] = lv >= 0 ? (uint8_t)lv : par[i];
    }
    for (int k = 0; mv.of == trk && k < 2; k++)      /* MOD VIEW: a mod envelope's knob where it sounds (the scan's frame) */
        if (mv.mp[k] >= 0 && mv.mp[k] < NTP) {
            const tp_info_t *in = tp_info_par(mv.mp[k], par);
            now[mv.mp[k]] = (uint8_t)clampi(now[mv.mp[k]] + f_floor(mv.moff[k] + 0.5f), in->lo, in->hi);
        }
#ifdef PLAT_HOST
    /* (frames.xy) the between-slice fixture: a lock's new value, landing on this function's second read of the frame it
     * is armed in and staying — a lane's step changing inside one banded draw, which the interrupt writes and this
     * reread carries. 0: none. It is here because here is where the frames picture's bytes are read a slice at a time;
     * the device never sees it */
    if (wt_between_p >= 0 && wt_between_p < NTP) {
        if (wt_between_landed)
            now[wt_between_p] = (uint8_t)wt_between_v;
        else {
            if (wt_between_frame != ui.frame) {
                wt_between_frame = ui.frame;
                wt_between_reads = 0;
            }
            if (++wt_between_reads > 1) {
                wt_between_landed = 1;
                now[wt_between_p] = (uint8_t)wt_between_v;
            }
        }
    }
#endif
    return now;
}
/* the wavetable engine's picture (upstream's pic_wave, b164205 app/pages.c:3910): its values, one moment's */
typedef struct { int table; float scan, warp, depth, rate; } wave_t;
/* those values: the sounding voice's when MOD VIEW is reading this track (the engine's tuple, from one copy of
 * synth_mod), the panel's otherwise — every one of them from one side or the other and never a mix. The gate is
 * of == trk && fr_ok and not fr_ok alone: with MOD VIEW off the engine publishes nothing and mod_take clears only of,
 * so a stale tuple would draw another moment's data. The voice's three are wt_prep's own numbers, read out of the
 * voice's ex[] (a second derivation could disagree with it in the low bits, and then the picture would not be the
 * sound); the panel's are what wt_prep would make of the four bytes at any note's rate, upstream's formulas. The table
 * is the one wt_table_of names either way: two bytes can name one table, and the hash takes the table it names */
static wave_t wave_now(int trk, const uint8_t *p)
{
    wave_t v;
    if (mv.of == trk && mv.fr_ok) {
        v.table = wt_table_of((int)mv.fr_table);
        v.scan = mv.fr_scan01;
        v.warp = mv.fr_warp;
        v.depth = mv.fr_depth;
        v.rate = mv.fr_rate;
    } else {
        float dr = (float)p[TP_E4] * (1.0f / 127.0f);
        v.table = wt_table_of(p[TP_E1]);
        v.scan = (float)p[TP_E2] * (1.0f / 127.0f);
        v.warp = 0.5f + (float)p[TP_E3] * (1.0f / 127.0f) * 0.45f; /* (frames.h wt_prep's ex[4]) */
        v.depth = dr * dr * 0.6f;                                 /* (ex[6]) */
        v.rate = dr > 0.001f ? fm_exp2f(-7.0f + 8.0f * dr) : 0.0f; /* (ex[5] / ex[0]: the ripple's own cycle) */
    }
    return v;
}
/* the frames picture's values for this frame and track, resolved once: par_now() rereads the interrupt's locks and
 * motions on every call, and a banded canvas calls draw_engine once a slice, so a lock landing inside one banded draw
 * would give the band's later slices a different moment — the band would hold a mix, and the next frame (whose first
 * slice already reads the new value, as the record does) would skip it and leave the mix on the screen. One resolution,
 * and every slice of the frame compares and draws it, so the record begin_main_wave keeps and the pixels it blits are
 * always the same moment's. Everything else the picture reads is settled before the first slice too: mv in mod_take
 * (before any drawing), pic_f in pic_clock (once a frame), and the track and the page in the input (before the draw) —
 * which is why the frame and the track are the whole key */
static wave_t wave_frame;
static uint32_t wave_frame_n = 0xFFFFFFFFu;
static int wave_frame_trk = -1;
static wave_t wave_this_frame(int trk, const uint8_t *p)
{
    if (wave_frame_n != ui.frame || wave_frame_trk != trk) {
        wave_frame_n = ui.frame;
        wave_frame_trk = trk;
        wave_frame = wave_now(trk, p);
    }
    return wave_frame;
}
/* (ui_init) everything the bands remember against the frame counter, forgotten: a reset starts it over (ui_init zeroes
 * ui.frame), so a value keyed on the old numbers can be taken as this frame's — the frames picture would paint the
 * moment before the reset (res 1's first Engine frame: the pre-reset scan, 2,686 wrong bytes), and the pictures' clock
 * would read a negative delta (last 211 against frame 0, with the speed still up: the phase driven to 4,278,190,080,
 * about 255 draws to come back). ui.sig is zeroed with the rest of ui, so the bands are drawn again either way; it is
 * these memories that must not survive */
static void bands_forget(void)
{
    wave_frame_n = 0xFFFFFFFFu;
    wave_frame_trk = -1;
    pl_started = 0;                                  /* (a reset starts ui.frame over: these memories must not match) */
    pl_trk = -1;
    pl_oct = 0x7F;
    pl_att = 0;
    for (int i = 0; i < 27; i++)
        pl_lit[i] = 0;
    pic_last = 0;
    pic_ft = 0.0f;
    pic_spd = 0.0f;
    pic_shown = -1;
    pic_lvl = 0.0f;
    pic_f = 0;
    wt_still_on = 0;
}
/* the two pictures the same: every value to the bit (the drawing takes nothing else) */
static int wave_is(const wave_t *a, const wave_t *b)
{
    return a->table == b->table && a->scan == b->scan && a->warp == b->warp && a->depth == b->depth &&
           a->rate == b->rate;
}
/* the wavetable band's own "this is already drawn", the one page whose picture does not go through begin_main's 32-bit
 * key: four floats and a table index have no injective 32-bit encoding, and a collision leaves a changed picture undrawn
 * (two legal silent settings, (4,61,27,0) and (5,73,117,0), did) — so the values and the clock's state are compared
 * exactly against what the band holds. h is everything else the band shows (the track, the engine, the page's sound,
 * the track's name) and is the framework's witness that the band is still this page's, as it is for every page: another
 * page's draw replaces ui.sig[1], so the band is drawn again even when these values have not moved.
 * A banded canvas is drawn in several passes with the signatures restored between them (gfx_bands), which is why a
 * second call in the same frame draws: it is the next slice's, and only a frame the values have not moved in is one
 * draw. wt_pic_table / wt_pic_draws are the host's checks: the table the band keyed and drew (wt_table_of's, never the
 * raw byte — the clamp lives here, where the key and the drawing are), and how many frames it has been drawn in; the
 * device has neither, nor the two stores */
static wave_t drawn_wave;                        /* (the values the band holds) */
static uint32_t drawn_clock;                     /* (pic_f while the ripple is in the picture; else WT_NO_CLOCK) */
static uint32_t drawn_frame;                     /* (the frame the band was last drawn in) */
static int drawn_ok;
#ifdef PLAT_HOST
static int32_t wt_pic_table = -1;
static uint32_t wt_pic_draws;
#endif
#define WT_NO_CLOCK 0xFFFFFFFFu
static int begin_main_wave(uint32_t h, const wave_t *v, uint32_t f)
{
    uint32_t clock = v->rate > 0.0f ? f : WT_NO_CLOCK;   /* (the ripple slides only while the clock runs) */
    if (drawn_ok && ui.sig[1] == h && drawn_clock == clock && wave_is(&drawn_wave, v) && drawn_frame != ui.frame)
        return 0;                                    /* (this frame has not drawn it, and nothing it shows moved) */
    drawn_ok = 1;
    drawn_wave = *v;
    drawn_clock = clock;
#ifdef PLAT_HOST
    wt_pic_table = v->table;
#endif
    if (drawn_frame != ui.frame) {                   /* (a frame's first draw of it: the rest are its slices) */
        drawn_frame = ui.frame;
#ifdef PLAT_HOST
        wt_pic_draws++;
#endif
    }
    ui.sig[1] = h;
    cv_begin(240, MAIN_H, K_BG);
    return 1;
}
/* the table's sixteen frames stacked front (scan 0) to back, faint; the frame the scan reads drawn bright at its place
 * in the stack, bent about warp (frames.h wt_run) and pushed by the ripple's second cycle, which slides at rate while
 * the track sounds (f: pic_clock). The read is the engine's own (synth.h wt_value), so the picture cannot be a scale of
 * its own */
static void pic_wave(int32_t x0, int32_t y0, int32_t w, int32_t h, wave_t v, uint32_t f)
{
    float wp = v.warp, ka = 0.5f / wp, kb = 0.5f / (1.0f - wp);
    float depth = v.depth, rate = v.rate, mp0 = (float)f / 90.0f;
    int32_t dx = 40, dy = 22, ww = w - dx;
    float amp = (float)(h - dy - 6) / 2.0f, cy0 = (float)(y0 + h) - amp - 3.0f;
    if (!synth_wt)                       /* no tables (the region has none): no curve, and no word or fallback in its place */
        return;
    for (int32_t fr = WT_FRAMES - 1; fr >= 0; fr--) {
        pen_t pn = {0};
        float d = (float)fr / (float)(WT_FRAMES - 1), ox = (float)x0 + d * (float)dx, cy = cy0 - d * (float)dy;
        for (int32_t x = 0; x <= ww; x += 3)
            pen_to(&pn, ox + (float)x, cy - wt_value(v.table, d, (float)x / (float)ww) * amp, K_FAINT);
    }
    {
        pen_t pn = {0};
        float ox = (float)x0 + v.scan * (float)dx, cy = cy0 - v.scan * (float)dy;
        for (int32_t x = 0; x <= ww; x++) {
            float ph = (float)x / (float)ww, q = ph < wp ? ph * ka : 0.5f + (ph - wp) * kb;
            if (rate > 0.0f)
                q += depth * fm_sin_turns(mp0 + ph * rate);
            pen_to(&pn, ox + (float)x, cy - wt_value(v.table, v.scan, q) * amp, K_NOW);
        }
    }
}
/* the MIDI engine: a MIDI port in the middle, lit as a note goes out; its eight knobs' values as thin bars either
 * side, four and four, each with its CC under it, the page's four bright */
static void pic_midi(int32_t x0, int32_t y0, const uint8_t *p, int second, int hit)
{
    static const int8_t PIN[5][2] = {{-13, 0}, {-9, -9}, {0, -13}, {9, -9}, {13, 0}};   /* DIN-5, 180 degrees */
    int32_t cx = 120, cy = y0 + 30;
    char t[8];
    for (int k = 0; k < 8; k++) {
        int v = p[k < 4 ? TP_E1 + k : TP_X1 + k - 4], hb = 1 + v * 55 / 127, on = (k >= 4) == (second != 0);
        int32_t x = k < 4 ? x0 + k * 20 : 2 * cx - 4 - x0 - (7 - k) * 20;   /* (the right four: the left's mirror) */
        ui_r(x, y0, 4, HRC(56, 2, CK_LINE));
        cv_round(x, y0 + 56 - hb, 4, hb, 2, on ? K_NOW : K_FAINT);
        num_s(p[midi_cc_par(k)] % NMIDI_CC, t);
        text_c(x + 2, y0 + 62, &FONT_XS, t, on ? K_TEXT : K_DIM);
    }
    cv_round(cx - 25, cy - 25, 50, 50, 25, hit > 40 ? K_NOW : K_LINE);
    cv_round(cx - 21, cy - 21, 42, 42, 21, hit > 40 ? K_NOW : K_BG);
    cv_round(cx - 3, cy + 18, 6, 5, 1, hit > 40 ? K_BG : K_LINE);   /* the key */
    for (int i = 0; i < 5; i++)
        cv_round(cx + PIN[i][0] - 2, cy + PIN[i][1] - 2, 5, 5, 2, hit > 40 ? K_BG : K_TEXT);
}
/* (local fork) the synth engines' picture is their waveform (pic_scope): the scope runs only while a frame draws it
 * (scope_idle: else the voices of the track last shown were copied for nothing). frames is not one of them: its picture
 * is the table (pic_wave) and needs no capture */
static uint32_t scope_seen = 0xFFFFFFFFu;
static int eg_scoped(int e) { return eg_synth(e) && e != EG_FRAMES; }
static void scope_idle(void)                     /* (once a frame, after the drawing) */
{
    if (scope_seen != ui.frame)
        engine_scope(-1);
}
static void draw_engine(void)
{
    int trk = sel_trk(), eg = proj.trk[trk].par[TP_ENGINE] % NENGINE;
    const uint8_t *p = par_now(trk);
    wave_t wv = {0, 0.0f, 0.0f, 0.0f, 0.0f};       /* (frames: one moment's values, for the hash and the drawing) */
    uint32_t h, pf;
    int pic_moves = eg != EG_FRAMES && eg != EG_DRUMLINE;   /* (its picture follows the clock and the level: the two
                                                      * pictures that do not -- the wavetable's and the kit's -- keep
                                                      * both out of the band's key, so the page is not redrawn for a
                                                      * phase it never draws) */
    engine_scope(eg_scoped(eg) ? trk : -1);
    scope_seen = ui.frame;
    pic_clock(trk);
    pf = pic_f;
    if (eg == EG_FRAMES && mv_guard) {               /* the guard holds MOD VIEW off: the picture's phase is the one
                                                      * moment it was at, for the comparison and the drawing alike
                                                      * (the knob's values can still change, and still draw) */
        if (!wt_still_on) {
            wt_still_f = pic_f;
            wt_still_on = 1;
        }
        pf = wt_still_f;
    } else {
        wt_still_on = 0;
    }
    h = hash_u(hash_u(2166136261u, 0xE0u), (uint32_t)trk | (uint32_t)eg << 4 | (uint32_t)ui.in.dsound << 8 |
                                          (pic_moves ? (pic_f / 2) << 12 : 0u));
    if (eg == EG_FRAMES) {                           /* the wavetable picture follows the voice, not the clock: its
                                                      * values (the voice's, or the panel's when MOD VIEW is not reading
                                                      * it) and, while the ripple slides, the frame it is at. They are
                                                      * not in this key at all — begin_main_wave compares them, and the
                                                      * clock with them, exactly. pic_lvl and the clock are the other
                                                      * engines' (the picture does not read them), so they are not
                                                      * hashed here either */
        wv = wave_this_frame(trk, p);                /* (once a frame: the slices draw one moment) */
    } else {
        if (pic_moves)                               /* (hashed, the level and the clock cleared the kit's page on
                                                      * every frame of a playing kit and drew it anew, its pads'
                                                      * own flashes aside) */
            h = hash_u(h, (uint32_t)(pic_lvl * 32.0f));
        for (int i = 0; i < 4; i++)
            h = hash_u(h, p[TP_E1 + i]);
    }
    if (eg == EG_MIDI) {                             /* (the second page's values, the eight CCs, which page; a note
                                                      * out: the port lit, its own moment aged -- not the draw's, which
                                                      * a banded page runs three times, and not the time since the
                                                      * page last drew, which may be an hour) */
        h = hash_u(h, midi_lit() > 40);
    }
    if (eg == EG_MIDI)
        for (int k = 0; k < 8; k++)
            h = hash_u(h, (uint32_t)p[k < 4 ? TP_E1 + k : TP_X1 + k - 4] | (uint32_t)p[midi_cc_par(k)] << 8 |
                              (uint32_t)ui.page << 16);
    if (eg == EG_DRUMLINE) {
        for (int k = 0; k < DL_NSOUND; k++)          /* (the pad's ink, of 16 -- the level under it moves on every
                                                      * frame and a pad draws the same above 200, so the level in the
                                                      * key redrew the page through a hit's first 92 ms for nothing) */
            h = hash_u(h, p[TP_DRUM(k, DP_MODEL)] | pad_a(k) << 8);
        if (eg == EG_DRUMLINE)
            h = hash_u(h, eng_kit_silent >> trk & 1u);   /* a kit with no drum unit: its page says so (engine.c NDL) */
    }
    h = hash_s(h, proj.trk[trk].name);
    if (eg == EG_FRAMES ? !begin_main_wave(h, &wv, pf) : !begin_main(h))
        return;
    ui_t(10, 2, EG_NAME[eg], FSPEC(FT_B, AL_L, CK_TEXT));
    if (eg == EG_MIDI) {                             /* where its notes and CCs go */
        char ch[16];
        num_s((uint32_t)trk + 1u, bpe_cat(ch, S_CHANNEL));
        ui_t(60, 6, ch, FSPEC(FT_S, AL_L, CK_DIM));
    }
    {
        char nm[NAME_LEN + 1];
        for (int i = 0; i < NAME_LEN; i++)
            nm[i] = proj.trk[trk].name[i];
        nm[NAME_LEN] = 0;
        if (nm[0])
            ui_t(230, 3, nm, FSPEC(FT_S, AL_R, CK_DIM));
    }
    switch (eg) {
    case EG_MIDI: pic_midi(24, 30, p, ui.page == P_SUB, (uint8_t)midi_lit()); break;
    case EG_FRAMES: pic_wave(20, 24, 200, PIC_H, wv, pf); break;
    case EG_DRUMLINE: {                              /* the kit (large type: the pads fill the band, 4 px in) */
        int silent = eng_kit_silent >> trk & 1u;     /* a fourth kit: no drum unit for it (engine.c NDL) */
        if (LARGE)
            pic_drumline(2, 26, 236, MAIN_H - 26, p, silent ? PIC_VEILED : pic_f);
        else
            pic_drumline(10, 26, 220, 90, p, silent ? PIC_VEILED : pic_f);
        if (silent)
            kit_silent_veil(LARGE ? 2 : 10, 26, LARGE ? 236 : 220, LARGE ? MAIN_H - 26 : 90);
        break;
    }
    default: pic_scope(20, 24, 200, PIC_H); break;  /* every other voice engine: the hybrid, PM, the pulse, lofi, h1
                                                      * (the default, so a new engine is never drawn as the kit) */
    }
    cv_blit(0, MAIN_Y);
}
