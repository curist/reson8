/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' knob_text.c: a knob's value in words. A part of pages.c, which says the order. */

/* ----------------------------------------------------------- knobs --- */
typedef struct {
    const char *name;
    char val[24];
    int32_t num, max;
    int32_t live;                                    /* (max > 0) a lock or a motion's value now, as num; -1 none: a dot */
    int32_t mod;                                     /* (max > 0) MOD VIEW: 1 + an LFO's value now, as num; 0 none: a tick */
    uint8_t ctr;                                     /* the bar from its centre (a master filter's: LP to the left, HP
                                                      * to the right, off a mark at the centre) */
    uint8_t lst;                                     /* its value a choice from a list, not an amount: where it is in the list
                                                      * (knob_bar: a pill an option, or a thumb) */
    uint8_t glb;                                     /* the project's, on a page in the track's colors: its bar in the project's */
} knob_t;
/* 4-arg knob setter (fits r0..r3, zero stack spill on pi32v2); kv0 for bar-less knobs. */
static __attribute__((noinline)) void kv_bar(knob_t *k, const char *name, const char *val, uint32_t nm)
{
    uint32_t i;
    k->name = name;
    for (i = 0; i < sizeof k->val - 1u && val[i]; i++)
        k->val[i] = val[i];
    k->val[i] = 0;
    k->num = (int16_t)(nm & 0xFFFFu);
    k->max = (uint16_t)(nm >> 16);
}
static __attribute__((noinline)) void kv0(knob_t *k, const char *name, const char *val) { kv_bar(k, name, val, 0u); }
static inline void kv(knob_t *k, const char *name, const char *val, int32_t num, int32_t max)
{
    if (!num && !max)
        kv0(k, name, val);
    else
        kv_bar(k, name, val, ((uint32_t)(uint16_t)(int16_t)num) | ((uint32_t)(uint16_t)max << 16));
}
static __attribute__((noinline)) void kn(knob_t *k, const char *name, int32_t v, int32_t max)
{
    k->name = name;
    num_i(v, k->val);
    k->num = v;
    k->max = max;
}
/* the Euclid page's (P_EUC): the entry it shows (a kit: the key shown; a synth track: its one), and its values (none: 0)
 * on the pattern shown; the length its hits go round (its own, else the pattern's loop) */
static int eu_entry(int trk) { return is_drum(trk) ? ui.in.dsound % NDRUM : 0; }
static int eu_get(int trk, int f)
{
    const int v = lane_val(pats.lane, NLANE, trk, cur_pat(trk), LANE_EUC, f == EU_NOTE ? EU_NOTE : EU_AT(eu_entry(trk)) + f);
    return v == LOCK_NONE ? 0 : v;
}
/* Euclid hits step s (the entry shown), by its place in the pattern's loop (its own length: the first round from the
 * loop's start, as it plays once the pattern starts) */
static int eu_step(int trk, int s)
{
    const int k = eu_get(trk, EU_PULSES), own = eu_get(trk, EU_LEN);
    int f, e;
    if (!k)
        return 0;
    pat_loop(tpat(trk), &f, &e);
    if (s < f || s >= e)
        return 0;
    return eu_hit(k, own ? own : e - f, eu_get(trk, EU_ROT), own ? (s - f) % own : s - f);
}
static int eu_len(int trk)
{
    int f, e;
    pat_loop(tpat(trk), &f, &e);
    return eu_get(trk, EU_LEN) ? eu_get(trk, EU_LEN) : e - f;
}
/* the master filter's three knobs (fx.h MS_DFILT, MS_MELF, MS_MFILT): which (0 drums, 1 melodic, 2 mix; -1 another) */
static int mfilt_k(int m) { return m == MS_DFILT ? 0 : m == MS_MELF ? 1 : m == MS_MFILT ? 2 : -1; }
/* a master filter's knob: "LP 5.8 kHz", "off", "HP 120 Hz" (LOOM fa088b9) */
static void mfilt_text(int v, char *t)
{
    float hz = master_filter_hz(v);
    char *e;
    if (hz == 0.0f) {
        bpe_cat(t, S_OFF);
        return;
    }
    e = bpe_cat(t, hz < 0.0f ? S_HP : S_LP);
    hz = hz < 0.0f ? -hz : hz;
    if (hz < 1000.0f) {
        bpe_cat(num_i((int32_t)(hz + 0.5f), e), S_HZ);
    } else {
        int32_t d = (int32_t)(hz * 0.01f + 0.5f);   /* (tenths of a kHz) */
        e = num_i(d / 10, e);
        *e++ = '.';
        bpe_cat(num_i(d % 10, e), S_KHZ);
    }
}
/* its knob: "drum LP" "5.8 kHz", "melodic" "off", "mix HP" "120 Hz" */
static void mfilt_knob(knob_t *k, int m, int v)
{
    static const char *const NM[3][3] = {{"drums", "drum LP", "drum HP"}, {"melodic", "mel LP", "mel HP"},
                                         {"mix", "mix LP", "mix HP"}};
    const float hz = master_filter_hz(v);
    const int f = mfilt_k(m);
    char t[16];
    mfilt_text(v, t);
    kv(k, NM[f][hz > 0.0f ? 1 : hz < 0.0f ? 2 : 0], hz != 0.0f ? t + 3 : t, v, 127);
    k->ctr = 1;
}
/* the master's pump: its depth (0 .. 24 dB), its source, its release */
static void pump_text(int v, char *t)
{
    int d = (v * 240 + 63) / 127;
    char *e = num_i(d / 10, t);
    *e++ = '.';
    e = num_i(d % 10, e);
    bpe_cat(e, S_DB);
}
static const char *pump_by_text(int v, char *t)
{
    if (v == PB_KICK)
        return "kick";
    if (v == PB_METRO)
        return "metronome";
    num_i(v - PB_T1 + 1, bpe_cat(t, S_T));
    return t;
}
static __attribute__((noinline)) void kname_raw(knob_t *k, const char *name, const char *const *names, uint32_t vn)
{
    const int v = (int16_t)(vn & 0xFFFFu), n = (int)(vn >> 16), c = clampi(v, 0, n - 1);
    kv_bar(k, name, names[c], (uint32_t)(uint16_t)c | ((uint32_t)(uint16_t)(n > 1 ? n - 1 : 0) << 16));
    k->lst = 1;
}
static inline void kname(knob_t *k, const char *name, const char *const *names, int v, int n)
{
    kname_raw(k, name, names, ((uint32_t)(uint16_t)(int16_t)v) | ((uint32_t)(uint16_t)n << 16));
}
static const char *short_name(const char *n)        /* a knob name short enough for the strip */
{
    return s_eq(n, "frequency") ? "freq" : s_eq(n, "modulation") ? "mod" : s_eq(n, "feedback") ? "feedback"
           : s_eq(n, "envelope") ? "env" : s_eq(n, "keytrack") ? "keytrack" : n;
}
/* a track parameter's knob: its name and value as synth.c prints them (the value v, or the track's) */
static void kpar_val(knob_t *k, const uint8_t *par, int p, int v);
static void ktp_val(knob_t *k, int trk, int p, int v) { kpar_val(k, proj.trk[trk].par, p, v); }
/* a parameter's knob read through par (a track's, or one made up for its texts: the shared pump's) */
static void kpar_val(knob_t *k, const uint8_t *par, int p, int v)
{
    const tp_info_t *in = tp_info_par(p, par);
    char num[16], unit[6], val[24], *e;
    if (!in->name || !in->name[0] || s_eq(in->name, "-"))
        return;
    tp_text_par(p, v, par, num, unit);
    e = s_cat(val, num);
    if (unit[0]) {
        if (unit[0] != '%')
            e = bpe_cat(e, S_LIT);
        s_cat(e, unit);
    }
    kv(k, short_name(in->name), val, v - in->lo, in->hi - in->lo);
    if (p == TP_LDEST && in->hi == NLD - 1)          /* (the LFO's start: one of two) */
        k->num = v >= LD_FREE, k->max = 1;
    if (p == TP_LX && lfo_aims(par)) {               /* (the LFO's target: its place among all the track has) */
        int m, x, n = 0;
        k->num = 0;
        for (int i = 0; i < NLFO_TARGET; i++)
            if (lfo_target_at(par, i, &m, &x)) {
                if (x == v && (par[TP_ENGINE] == EG_MIDI || m == (par[TP_LDEST] & 3)))
                    k->num = n;
                n++;
            }
        k->max = n - 1;
    }
    k->ctr = in->kind == PK_BIP || in->kind == PK_BIPST || in->kind == PK_CENT;   /* (a value either side of a centre,
                                                  * an amount, semitones or cents: filled from it, #110) */
    k->lst = in->kind == PK_NAMES || in->kind == PK_SWITCH || p == TP_CHAN || s_eq(in->name, "target") ||
             (in->hi == NMIDI_CC - 1 && in->kind == PK_NUM);   /* (numbers that pick: a
                                                  * channel, a target, a way to play, the MIDI engine's CCs) */
}
static void ktp(knob_t *k, int trk, int p)
{
    if (p >= 0 && p < NTP) {
        int lv = engine_live(trk, p);
        ktp_val(k, trk, p, proj.trk[trk].par[p]);
        if (lv >= 0 && k->max > 0 && !((p == TP_LX || p == TP_LDEST) && lfo_aims(proj.trk[trk].par))) {   /* the base shown, the locked value now a dot on its bar */
            const tp_info_t *in = tp_info_par(p, proj.trk[trk].par);
            lv -= in->lo;
            k->live = lv < 0 ? 0 : lv > k->max ? k->max : lv;
        }
        if (mv.of == trk && k->max > 0) {        /* MOD VIEW: an LFO moves it, a tick where it has it now */
            int m = p == TP_CUT && (mv.lp == TP_CUT || mv.gp == TP_CUT || mv.mp[0] == TP_CUT || mv.mp[1] == TP_CUT)
                        ? f_floor(mv.tick + 0.5f)    /* (the cutoff's tick is absolute: its own clamp order) */
                        : f_floor((p == mv.lp ? mv.loff : 0.0f) + (p == mv.gp ? mv.goff : 0.0f) + mv_menv(p) + 0.5f);
            if (p == mv.lp || p == mv.gp || p == mv.mp[0] || p == mv.mp[1]) {
                const int own = k->live >= 0 ? k->live : k->num;
                const int top = k->max > 127 && p == TP_E2 && own <= 127 ? 127 : k->max;   /* (vox's body: the most it is
                                                  * moved to while its own value is not past 127, synth.c ek_top) */
                k->mod = 1 + clampi(m + (p == TP_CUT ? 0 : own), 0, top);
            }
        }
    }
}
