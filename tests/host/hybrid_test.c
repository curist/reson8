/* SPDX-License-Identifier: MPL-2.0 */
/* The hybrid engine's set parser and resolution (app/dsp/hybrid.h, hybrid.c): the committed builtin parses and its
 * zone lookup answers, every corrupt or unknown record is refused whole and falls back to the builtin, and a later
 * minor's padded rows are skipped by the strides.
 *   tests/host/hybrid_test.sh */
/* hybrid-region: none -- its own records through its own hook (test_hook) (tools/lint_hybrid_region.py) */
#include <stdio.h>
#include <string.h>

#include <math.h>

#include "hybrid.h"
#include "hybrid_set.h"                       /* build/gen: tools/gen_hybrid.py (the builtin's bytes: what the region's entry must equal) */
#include "held_rec.h"                         /* build/host: tests/host/held_fixture.py (a synthetic held record) */
#include "held_ref.h"                         /* build/host: tests/host/held_fixture.py (the held twin's windows) */
#include "hybrid_ref.h"                       /* build/host: tests/host/hybrid_ref_c.py (the Python twin's windows) */
#include "sets_ref.h"                         /* build/host: tests/host/sets_ref_c.py (every region set's) */
#include "instr_count.h"                     /* instr_now (macOS: the process's instruction count) */
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "instruments.h"                      /* instr_find, the real finder (app/instruments.c) */
#include "instr_sets.h"                       /* build/gen: HYB_SETS, HYB_SET_ID (the sets hyb_resolve_all parses) */

static int bad;
static void check(const char *what, int ok)
{
    printf("%-78s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

static hyb_set_t s;                           /* the builtin, parsed */
static hyb_set_t t;                           /* a copy under test */
static uint8_t buf[8192];
static uint32_t blen;

static uint8_t *z0(int i)                     /* zone i's row in buf */
{
    return buf + s.zoff[i];
}

static uint32_t crc_bits(uint32_t c, uint8_t b)
{
    c ^= b;
    for (int k = 0; k < 8; k++)
        c = (c >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(c & 1));
    return c;
}

static uint32_t rec_crc(const uint8_t *r, uint32_t len)   /* the CRC field (28..31) taken as zero */
{
    uint32_t c = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < len; i++)
        c = crc_bits(c, i >= 28 && i < 32 ? 0 : r[i]);
    return ~c;
}

static void fix_crc(void)
{
    uint32_t c = rec_crc(buf, blen);
    buf[28] = (uint8_t)c, buf[29] = (uint8_t)(c >> 8), buf[30] = (uint8_t)(c >> 16), buf[31] = (uint8_t)(c >> 24);
}

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v), put16(p + 2, v >> 16);
}

static void copy_builtin(void)
{
    memcpy(buf, HYB_PIANO_REC, HYB_PIANO_REC_LEN);
    blen = HYB_PIANO_REC_LEN;
}

static int parse(const uint8_t *rec, uint32_t len, hyb_set_t *out)
{
    return hyb_parse(out, rec, len, HYB_PIANO_ADP, HYB_PIANO_CK, HYB_PIANO_N);
}

/* the bank hook: whatever the test injected, over the builtin's attack stream */
static const uint8_t *inj_rec;
static uint32_t inj_len;

static const uint8_t *test_hook(int identity, uint32_t *len, const uint8_t **adp, const uint32_t **ck, uint32_t *n)
{
    (void)identity;
    *len = inj_len, *adp = HYB_PIANO_ADP, *ck = HYB_PIANO_CK, *n = HYB_PIANO_N;
    return inj_rec;
}

static void inject(const uint8_t *rec, uint32_t len)
{
    inj_rec = rec, inj_len = len, hyb_bank_hook_set(test_hook);
}

/* the builtin's set (the generated header's arrays are `static`: each translation unit has its own copy, so a
 * pointer comparison across them proves nothing — the bytes do) */
static int is_builtin(const hyb_set_t *r)
{
    return r && r->nz == 8 && r->len == HYB_PIANO_REC_LEN && !memcmp(r->rec, HYB_PIANO_REC, HYB_PIANO_REC_LEN);
}

/* a mutated copy must be refused with `want`, and must make resolution fall back to the builtin */
static void refusal(const char *what, int want)
{
    char line[120];
    int e = parse(buf, blen, &t);
    const hyb_set_t *r;
    inject(buf, blen);
    r = hyb_resolve(HYB_ID_PIANO);
    hyb_bank_hook_set(0);
    snprintf(line, sizeof line, "refused whole: %s (%d)", what, e);
    check(line, e == want);
    snprintf(line, sizeof line, "   ...falls back to the builtin: %s", what);
    check(line, is_builtin(r));
}

static void parse_tests(void)
{
    static const int roots[8] = {27, 36, 48, 60, 70, 80, 90, 102};
    char what[120];
    int i;

    check("the committed builtin parses", parse(HYB_PIANO_REC, HYB_PIANO_REC_LEN, &s) == 0);
    check("it has 8 zones", s.nz == 8);
    for (i = 0; i < 8 && i < s.nz; i++) {
        snprintf(what, sizeof what, "zone %d's root is %d", i, roots[i]);
        check(what, hyb_z_root(&s, i) == roots[i]);
    }
    check("the attack stream: its samples, its own bytes",
          s.atk.n == HYB_PIANO_N && s.atk.adp == HYB_PIANO_ADP && s.atk.ck == HYB_PIANO_CK &&
          s.atk.split == HYB_PIANO_N);
    check("zone(note 60, vel 100) is root 60", hyb_z_root(&s, hyb_zone(&s, 60, 100)) == 60);
    check("zone(21, 1) is root 27 (the range's bottom)", hyb_z_root(&s, hyb_zone(&s, 21, 1)) == 27);
    check("zone(108, 127) is root 102 (the range's top)", hyb_z_root(&s, hyb_zone(&s, 108, 127)) == 102);
    check("zone(54, 64) is root 48 (a boundary ties to the lower)", hyb_z_root(&s, hyb_zone(&s, 54, 64)) == 48);
    check("zone(127, 64) falls to the nearest root, 102", hyb_z_root(&s, hyb_zone(&s, 127, 64)) == 102);
    check("zone(0, 64) is below the range: the nearest root, 27", hyb_z_root(&s, hyb_zone(&s, 0, 64)) == 27);
    {
        int same_len = 1;
        for (i = 0; i < s.nz; i++)
            same_len = same_len && (hyb_z_tx(&s, i) + hyb_z_L(&s, i)) == (int)hyb_z_n(&s, i);
        check("every zone's t_x + L is its attack's samples", same_len);
    }
    check("the first zone keeps 24 partials and 6 beats", hyb_z_nk(&s, 0) == 24 && hyb_z_nb(&s, 0) == 6);
    check("the treble zone keeps 3 partials and 3 beats", hyb_z_nk(&s, 7) == 3 && hyb_z_nb(&s, 7) == 3);
}

static void copy_held(void)
{
    memcpy(buf, HELD_REC, HELD_REC_LEN);
    blen = HELD_REC_LEN;
}

static void held_tests(void)
{
    hyb_set_t h;

    check("a held record (family 2, minor 1) parses", parse(HELD_REC, HELD_REC_LEN, &h) == 0);
    check("   ...it is held, with two zones and a 36 B zone stride", hyb_held(&h) == 1 && h.fam == HYB_FAM_HELD &&
          h.nz == 2 && h.zs == HYB_ZROW_HELD);
    check("   ...a zone's eight bytes: rate, depth, onset, full, slow c, slow dB, bright",
          hyb_z_vrate(&h, 0) == 110 && hyb_z_vdepth(&h, 0) == 60 && hyb_z_onset(&h, 0) == 30 &&
          hyb_z_full(&h, 0) == 80 && hyb_z_slowc(&h, 1) == 40 && hyb_z_slowdb(&h, 1) == 25 &&
          hyb_z_bright(&h, 1) == 20);
    check("   ...the partials after the wider row: n, level and the flick (i8)",
          hyb_p_n(&h, 0, 2) == 3 && hyb_p_level(&h, 0, 1) == 47 && hyb_p_flick(&h, 0, 0) == -127 &&
          hyb_p_flick(&h, 0, 1) == 0 && hyb_p_flick(&h, 0, 2) == 127 && hyb_p_flick(&h, 1, 0) == -53 &&
          hyb_p_flick(&h, 1, 1) == 9 && hyb_p_rate(&h, 1, 1, 2) == 0 && hyb_p_t2(&h, 1, 1) == 73);
    check("   ...the zone lookup still answers (note 60 is root 60)", hyb_z_root(&h, hyb_zone(&h, 60, 100)) == 60);
    check("the builtin is not held", parse(HYB_PIANO_REC, HYB_PIANO_REC_LEN, &t) == 0 && hyb_held(&t) == 0 &&
          t.fam == HYB_FAM_KEYS);

    copy_held(), buf[10] = 28, fix_crc();
    refusal("a held record whose zone stride is 28", HYB_E_STRIDE);
    copy_held(), buf[5] = 3, fix_crc();
    refusal("family 3", HYB_E_FAMILY);
    copy_held(), buf[4] = 0, fix_crc();
    refusal("a held record of minor 0", HYB_E_FAMILY);
    /* a well-formed held record that declares beating: zone 1 (the last, so its beat row is appended and no other row
     * moves) keeps two partials, one of them beating. The voice's beating and its motion share one union, so a held
     * voice could hold only one of them: the parser refuses the record */
    copy_held(), buf[h.zoff[1] + 6] = 1, memset(buf + blen, 0, h.bs), blen += h.bs, put32(buf + 24, blen), fix_crc();
    refusal("a held zone that declares beating", HYB_E_BEAT);
}

static void refusal_tests(void)
{
    held_tests();

    copy_builtin(), buf[3] = '2';
    refusal("a bad magic (HYB2)", HYB_E_MAGIC);

    copy_builtin(), z0(0)[10] ^= 0x40;
    refusal("a flipped byte", HYB_E_CRC);

    copy_builtin(), buf[12] = 1, fix_crc();
    refusal("a required flag v1 does not know", HYB_E_FLAGS);

    copy_builtin(), buf[5] = 9, fix_crc();
    refusal("an unknown family (9)", HYB_E_FAMILY);

    copy_builtin(), put16(buf + 16, 22000), fix_crc();
    refusal("an unpinned rate (22000)", HYB_E_PINNED);

    copy_builtin(), put16(buf + 18, 30001), fix_crc();
    refusal("an unpinned calibration peak", HYB_E_PINNED);

    copy_builtin(), buf[20] = 2, fix_crc();
    refusal("an unpinned crossfade rule", HYB_E_PINNED);

    copy_builtin(), buf[8] = 0, fix_crc();
    refusal("no zones", HYB_E_ZONES);

    copy_builtin(), buf[8] = HYB_MAX_ZONES + 1, fix_crc();
    refusal("more zones than HYB_MAX_ZONES", HYB_E_ZONES);

    copy_builtin(), put32(buf + 24, blen + 8);
    refusal("a length past the buffer", HYB_E_LEN);

    copy_builtin(), buf[9] = 16, fix_crc();
    refusal("a header stride shorter than the header", HYB_E_STRIDE);

    copy_builtin(), buf[10] = 24, fix_crc();
    refusal("a zone stride shorter than a zone's row", HYB_E_STRIDE);

    copy_builtin(), buf[11] = 8, fix_crc();
    refusal("a partial stride shorter than a partial", HYB_E_STRIDE);

    copy_builtin(), z0(0)[5] = HYB_MAX_K + 1, fix_crc();
    refusal("25 partials", HYB_E_K);

    copy_builtin(), z0(0)[6] = HYB_MAX_BEAT + 1, fix_crc();
    refusal("7 beating entries", HYB_E_BEAT);

    copy_builtin(), z0(0)[6] = z0(0)[5] + 1, fix_crc();      /* more beats than partials */
    refusal("more beats than partials", HYB_E_BEAT);

    copy_builtin(), put32(z0(0) + 16, HYB_MAX_ATTACK + 1), fix_crc();
    refusal("an attack over HYB_MAX_ATTACK", HYB_E_ATTACK);

    copy_builtin(), put32(z0(0) + 16, HYB_PIANO_N + 1), fix_crc();   /* past the stream's samples */
    refusal("an attack past the attack stream", HYB_E_ATTACK);

    copy_builtin(), put32(z0(0) + 12, 64), fix_crc();       /* not a multiple of SMP_BLK */
    refusal("an attack offset off a checkpoint", HYB_E_ALIGN);

    copy_builtin(), put16(z0(0) + 20, 1000), fix_crc();     /* t_x + L != the attack's samples */
    refusal("t_x + L not the attack's length", HYB_E_RANGE);

    copy_builtin(), z0(0)[1] = 200, fix_crc();              /* hi above the key range */
    refusal("a zone's hi past 127", HYB_E_RANGE);

    copy_builtin(), z0(0)[4] = 200, fix_crc();              /* root above the key range */
    refusal("a zone's root past 127", HYB_E_RANGE);

    copy_builtin(), z0(0)[28] = 0, fix_crc();               /* a partial with n 0 */
    refusal("a partial with n 0", HYB_E_RANGE);

    copy_builtin(), z0(0)[28 + 7] = 60, z0(0)[28 + 8] = 60, fix_crc();   /* t1 >= t2 */
    refusal("a partial whose t1 is not under its t2", HYB_E_RANGE);

    copy_builtin(), z0(0)[28 + 6] = 0x80, fix_crc();        /* the third stage's rate, a rise */
    refusal("a partial whose last stage rises", HYB_E_RANGE);

    copy_builtin(), memcpy(buf + HYB_PIANO_REC_LEN, "\x01\x00", 2), blen = HYB_PIANO_REC_LEN + 2;
    put16(buf + 24, blen), fix_crc();
    refusal("an extension record that is cut off", HYB_E_LEN);
}

static void optional_tests(void)
{
    copy_builtin(), put16(buf + 14, 1), fix_crc();
    check("an unknown optional flag parses", parse(buf, blen, &t) == 0);
    inject(buf, blen);
    {
        const hyb_set_t *r = hyb_resolve(HYB_ID_PIANO);
        check("   ...and resolves to the injected set, not the builtin", r && r->rec == buf && r->nz == 8);
    }
    hyb_bank_hook_set(0);
    copy_builtin(), put16(buf + 14, 0x8000), fix_crc();
    check("an optional flag's top bit parses too", parse(buf, blen, &t) == 0);
    copy_builtin(), put16(buf + 6, 2), fix_crc();           /* identity 2 */
    check("a set of another identity parses", parse(buf, blen, &t) == 0 && t.nz == 8);
    inject(buf, blen);
    check("   ...but resolves for its own identity", hyb_resolve(2) && hyb_resolve(2)->rec == buf);
    check("   ...and not for the piano's", is_builtin(hyb_resolve(HYB_ID_PIANO)));
    hyb_bank_hook_set(0);
}

/* a later minor's rows: 4 B of padding at the end of the header, of every zone row and of every partial */
static void stride_tests(void)
{
    static uint8_t out[8192];
    uint32_t o = 36;
    int i, j, same = 1;

    memcpy(out, HYB_PIANO_REC, 32);
    out[9] = 36, out[10] = 32, out[11] = 14, out[21] = 4;
    for (i = 0; i < s.nz; i++) {
        const uint8_t *z = HYB_PIANO_REC + s.zoff[i];
        int nk = z[5], nb = z[6];
        memcpy(out + o, z, 28), memset(out + o + 28, 0, 4), o += 32;
        for (j = 0; j < nk; j++, o += 14)
            memcpy(out + o, z + 28 + j * 10, 10), memset(out + o + 10, 0, 4);
        for (j = 0; j < nb; j++, o += 4)
            memcpy(out + o, z + 28 + nk * 10 + j * 2, 2), memset(out + o + 2, 0, 2);
    }
    put32(out + 24, o);
    memcpy(buf, out, o), blen = o, fix_crc();
    check("padded rows (36 / 32 / 14 B strides) parse", parse(buf, blen, &t) == 0);
    check("   ...to the same zones", t.nz == s.nz);
    for (i = 0; i < s.nz && i < t.nz; i++) {
        same = same && hyb_z_root(&t, i) == hyb_z_root(&s, i) && hyb_z_nk(&t, i) == hyb_z_nk(&s, i) &&
               hyb_z_nb(&t, i) == hyb_z_nb(&s, i);
        for (j = 0; j < hyb_z_nk(&s, i); j++)
            same = same && hyb_p_n(&t, i, j) == hyb_p_n(&s, i, j) && hyb_p_level(&t, i, j) == hyb_p_level(&s, i, j) &&
                   hyb_p_rate(&t, i, j, 1) == hyb_p_rate(&s, i, j, 1) && hyb_p_t2(&t, i, j) == hyb_p_t2(&s, i, j);
        for (j = 0; j < hyb_z_nb(&s, i); j++)
            same = same && hyb_b_rate(&t, i, j) == hyb_b_rate(&s, i, j) && hyb_b_depth(&t, i, j) == hyb_b_depth(&s, i, j);
    }
    check("   ...with the same roots, partials and beats, read through the padded rows", same);
}

static void no_builtin_test(void)
{
    hyb_bank_hook_set(0);
    hyb_test_drop_builtin();
    check("with the builtin dropped, resolve(1) is 0 (the exciter)", hyb_resolve(HYB_ID_PIANO) == 0);
    inject(HYB_PIANO_REC, HYB_PIANO_REC_LEN);
    check("   ...but a set from the bank still resolves", hyb_resolve(HYB_ID_PIANO) &&
                                                          hyb_resolve(HYB_ID_PIANO)->rec == HYB_PIANO_REC);
    hyb_bank_hook_set(0);
}


/* ---- the builtin from the region: a boot without it, its repair, and no second parse */

static int counted_builtin_calls;
static const uint8_t *counting_builtin(uint32_t *len, const uint8_t **adp, const uint32_t **ck, uint32_t *n)
{
    counted_builtin_calls++;
    return instr_builtin(len, adp, ck, n);
}

static const uint8_t *absent_builtin(uint32_t *len, const uint8_t **adp, const uint32_t **ck, uint32_t *n)
{
    (void)len, (void)adp, (void)ck, (void)n;
    return 0;
}

static void builtin_region_tests(void)
{
    uint32_t len = 0, n = 0;
    const uint8_t *adp = 0, *rec;
    const uint32_t *ck = 0;
    const hyb_set_t *r;
    const hyb_set_t *first;

    rec = instr_builtin(&len, &adp, &ck, &n);
    hyb_bank_hook_set(0);
    check("the region has the builtin's entry (what the hook answers)", rec != 0 && len == HYB_PIANO_REC_LEN);
    /* a boot without the region: the hook answers 0 */
    hyb_test_unread_builtin();
    hyb_builtin_hook = absent_builtin;
    hyb_init();
    check("a hook answering 0: hyb_init leaves the builtin dropped, resolve(1) is the exciter", hyb_resolve(HYB_ID_PIANO) == 0);
    hyb_builtin_retry();                                    /* (still absent: nothing parses, still the exciter) */
    check("   ...and a retry while it is still absent changes nothing", hyb_resolve(HYB_ID_PIANO) == 0);
    /* the region repaired: the retry parses it */
    hyb_builtin_hook = instr_builtin;
    hyb_builtin_retry();
    r = hyb_resolve(HYB_ID_PIANO);
    check("the hook set to the region's and hyb_builtin_retry(): resolve(1) is the builtin", is_builtin(r));
    check("   ...parsed in place from the region (its rec is the pointer instr_builtin answers)", r && r->rec == rec);
    first = r;
    /* a parsed piano is not parsed again */
    counted_builtin_calls = 0;
    hyb_builtin_hook = counting_builtin;
    hyb_builtin_retry();
    check("with the state at 1, a second retry does not call the hook", counted_builtin_calls == 0);
    check("   ...and the set is unchanged", hyb_resolve(HYB_ID_PIANO) == first && first->rec == rec);
    hyb_init();
    check("   ...nor does hyb_init", counted_builtin_calls == 0 && hyb_resolve(HYB_ID_PIANO) == first);
    /* no hook at all: a boot without one reads as dropped */
    hyb_test_unread_builtin();
    hyb_builtin_hook = 0;
    hyb_init();
    check("no hook at all: hyb_init drops the builtin, resolve(1) is the exciter", hyb_resolve(HYB_ID_PIANO) == 0);
    hyb_builtin_hook = instr_builtin;
    hyb_test_unread_builtin();
    hyb_init();
    check("restored: the next init parses the region's piano", is_builtin(hyb_resolve(HYB_ID_PIANO)));
    hyb_test_drop_builtin();                                /* (as no_builtin_test left it: the voice tests expect it) */
}

/* ---- the voice: the attack, the join against the Python twin, colour, damper, retrigger, bend, ends, the exciter */

#define SEC 44100
#define MAXS (SEC * 22)
static hyb_set_t bs;                          /* the builtin, parsed for the voice's tests */
static hyb_voice_t hv;
static hyb_work_t hw;
static smp_cache_t sc;
static float sig[MAXS], sig2[MAXS];
static const hyb_par_t P0 = {64, 64, 64, 64, 64, 0, 64};

static float rms_db(const float *x, int from, int len)
{
    double s = 0.0;
    if (len <= 0 || from < 0)
        return -200.0f;
    for (int i = 0; i < len; i++)
        s += (double)x[from + i] * (double)x[from + i];
    return (float)(10.0 * log10(s / (double)len + 1e-24));
}

/* one chunk: 0 once the voice has ended */
static int chunk(float *dst, int i, int n, const hyb_par_t *p, float semis, int held)
{
    int m = n - i < SY_CHUNK ? n - i : SY_CHUNK;
    return hyb_render(&hv, &hw, &sc, p, semis, held, dst + i, m);
}

static float max_step(const float *x, int from, int len)
{
    float m = 0.0f;
    for (int i = from + 1; i < from + len && i < MAXS; i++) {
        float d = fabsf(x[i] - x[i - 1]);
        if (d > m)
            m = d;
    }
    return m;
}

/* a 1 Hz bin's Goertzel power at f */
static float mag2_at(const float *x, int n, float f)
{
    float w = 2.0f * (float)M_PI * f / 44100.0f, cw = cosf(w), s1 = 0.0f, s2 = 0.0f, s0;
    for (int i = 0; i < n; i++) {
        s0 = x[i] + 2.0f * cw * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return s1 * s1 + s2 * s2 - 2.0f * cw * s1 * s2;
}

/* a band's energy: 10 Hz bins from lo to hi (a Goertzel a bin, the band summed) */
static float band_db(const float *x, int from, int n, float lo, float hi)
{
    double s = 0.0;
    int bins = 0;
    for (float f = lo; f <= hi; f += 10.0f, bins++)
        s += (double)mag2_at(x + from, n, f);
    return (float)(10.0 * log10(s / (bins > 0 ? bins : 1) + 1e-30));
}

/* the strongest bin in [guess - span, guess + span], refined parabolically */
static float peak_hz(const float *x, int from, int n, float guess, float span)
{
    float best = 0.0f, bf = guess, p[3] = {0.0f, 0.0f, 0.0f};
    for (float f = guess - span; f <= guess + span; f += 0.5f) {
        float v = mag2_at(x + from, n, f);
        if (v > best)
            best = v, bf = f;
    }
    for (int i = 0; i < 3; i++)
        p[i] = mag2_at(x + from, n, bf + (float)(i - 1) * 0.5f);
    {
        float d = p[0] - 2.0f * p[1] + p[2];
        if (d < 0.0f)
            bf += 0.5f * (p[0] - p[2]) / d * 0.5f;
    }
    return bf;
}

/* a 16-bit mono WAV at 44.1 kHz, for a listen (build/host: the plan's join cases) */
static void write_wav(const char *path, const float *x, int n)
{
    FILE *f = fopen(path, "wb");
    unsigned char h[44];
    unsigned int dat = (unsigned int)n * 2u, i;
    if (!f)
        return;
    memcpy(h, "RIFF", 4), i = 36u + dat, memcpy(h + 4, &i, 4), memcpy(h + 8, "WAVEfmt ", 8);
    i = 16u, memcpy(h + 16, &i, 4), i = 1u, memcpy(h + 20, &i, 2), i = 1u, memcpy(h + 22, &i, 2);
    i = 44100u, memcpy(h + 24, &i, 4), i = 88200u, memcpy(h + 28, &i, 4), i = 2u, memcpy(h + 32, &i, 2);
    i = 16u, memcpy(h + 34, &i, 2), memcpy(h + 36, "data", 4), memcpy(h + 40, &dat, 4);
    fwrite(h, 1, sizeof h, f);
    for (i = 0; (int)i < n; i++) {
        float v = x[i] * 30000.0f;
        int s = (int)(v < -32768.0f ? -32768.0f : v > 32767.0f ? 32767.0f : v);
        short q = (short)s;
        fputc(q & 0xFF, f), fputc((q >> 8) & 0xFF, f);
    }
    fclose(f);
}

static void voice_join_tests(void)
{
    char what[128];
    for (int c = 0; c < REF_NCASES; c++) {
        const ref_case_t *r = &REF_CASES[c];
        float step_c, step_p = r->after_db - r->before_db;
        int n = SEC * 21 / 10;
        smp_cache_reset(&sc);
        hyb_start(&hv, &bs, r->midi, r->vel, &P0, (float)r->midi, 0);
        for (int i = 0; i < n; i += SY_CHUNK)
            if (!chunk(sig, i, n, &P0, (float)r->midi, 1))
                break;
        {
            char path[64];
            snprintf(path, sizeof path, "build/host/hybrid_%d_%d.wav", r->midi, r->vel);
            write_wav(path, sig, n);
        }
        step_c = rms_db(sig, r->x1, 441) - rms_db(sig, r->x0 - 441, 441);
        snprintf(what, sizeof what, "join at MIDI %d vel %d: %+.2f dB (python %+.2f)", r->midi, r->vel, step_c, step_p);
        check(what, fabsf(step_c - step_p) <= 0.1f);
        for (int a = 0; a < r->n_at; a++) {
            float got = rms_db(sig, (int)(r->at[a] * 44100.0f + 0.5f), 2205);
            snprintf(what, sizeof what, "   MIDI %d vel %d at %.1f s: %+.2f dB (python %+.2f)", r->midi, r->vel,
                     r->at[a], got, r->at_db[a]);
            check(what, fabsf(got - r->at_db[a]) <= 0.5f);
        }
    }
}

/* Every region set against its own committed fixture (tools/hybrid_cal.reference's windows for the C renderer, written
 * by tools/hybrid_cal.py --set <name> into tests/fixtures/<name>_ref.json): the design's "the C voice against the Python
 * reference per set". The set is loaded from the generated region by identity -- the path the firmware takes -- and each
 * case's note renders at the fixture's velocity on the knobs' measured defaults (P0: motion 64). */
static void region_set_tests(void)
{
    char what[160];
    int have = -1, bad = -1, sets_ok = 0;
    hyb_set_t rs;
    for (int c = 0; c < SET_REF_NCASES; c++) {
        const set_ref_case_t *r = &SET_REF_CASES[c];
        uint32_t len = 0, n = 0;
        const uint8_t *adp = 0;
        const uint32_t *ck = 0;
        float step_c, step_p;
        int nn = SEC * 21 / 10;
        if (r->identity == bad)                          /* (a set that would not load: none of its cases run, so no case */
            continue;                                    /*  ever renders from a set that is not there) */
        if (r->identity != have) {
            const uint8_t *rec = instr_find(r->identity, &len, &adp, &ck, &n);
            int ok = rec != 0 && hyb_parse(&rs, rec, len, adp, ck, n) == 0;   /* (its own stream, not the piano's) */
            snprintf(what, sizeof what, "%s: identity %d in the region, parses (%s)", r->name, r->identity,
                     ok ? (hyb_held(&rs) ? "held" : "keyed") : "no");
            check(what, ok);
            have = r->identity;
            if (!ok) {
                bad = r->identity;
                continue;
            }
            sets_ok++;
        }
        if (r->root != hyb_z_root(&rs, hyb_zone(&rs, r->midi, r->vel))) {
            snprintf(what, sizeof what, "   %s %d/%d: the fixture's root %d is the zone's", r->name, r->midi, r->vel,
                     r->root);
            check(what, 0);
            continue;
        }
        memset(sig, 0, sizeof(float) * (size_t)nn);       /* (a voice that ends early leaves silence, not the last case) */
        smp_cache_reset(&sc);
        hyb_start(&hv, &rs, r->midi, r->vel, &P0, (float)r->midi, 0);
        for (int i = 0; i < nn; i += SY_CHUNK)
            if (!chunk(sig, i, nn, &P0, (float)r->midi, 1))
                break;
        step_c = rms_db(sig, r->x1, 441) - rms_db(sig, r->x0 - 441, 441);
        step_p = r->after_db - r->before_db;
        snprintf(what, sizeof what, "   %s %d/%d: join %+.2f dB (python %+.2f)", r->name, r->midi, r->vel, step_c,
                 step_p);
        check(what, fabsf(step_c - step_p) <= 0.1f);
        for (int a = 0; a < r->n_at; a++) {
            float got = rms_db(sig, (int)(r->at[a] * 44100.0f + 0.5f), 2205);
            snprintf(what, sizeof what, "      %s %d/%d at %.1f s: %+.2f dB (python %+.2f)", r->name, r->midi, r->vel,
                     r->at[a], got, r->at_db[a]);
            check(what, fabsf(got - r->at_db[a]) <= 0.5f);
        }
    }
    snprintf(what, sizeof what, "every region set with a committed fixture is gated (%d of %d, the region holds %d entries: the sets, the piano's, the tables' and the glottal table's)",
             sets_ok, SET_REF_NSETS, instr_count());
    check(what, sets_ok == SET_REF_NSETS && instr_count() == SET_REF_NSETS + 4);   /* + piano, wavetables, pick and glottal table */
}

static void voice_colour_tests(void)
{
    int n = SEC * 3 / 10;                     /* 0.3 s */
    float b20, b100;

    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 20, &P0, 60.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig, i, n, &P0, 60.0f, 1);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig2, i, n, &P0, 60.0f, 1);
    b20 = band_db(sig, 0, n, 2000.0f, 4000.0f) - rms_db(sig, 0, n);
    b100 = band_db(sig2, 0, n, 2000.0f, 4000.0f) - rms_db(sig2, 0, n);
    {
        char what[128];
        snprintf(what, sizeof what, "colour: 2-4 kHz at velocity 20 is %.1f dB under velocity 100", b100 - b20);
        check(what, b100 - b20 >= 15.0f);
    }
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 127, &P0, 60.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig2, i, n, &P0, 60.0f, 1);
    /* The corner used to switch itself off at exactly 96: a two-pole 10 kHz cut removed by one MIDI step, a step in
     * the sound (2026-11-17). The law now runs through 96 and past it, so no adjacent velocity steps the 4-6 kHz band
     * by more than 1 dB, and the top of the range is the unfiltered sample. */
    {
        static const int VEL[] = { 90, 94, 95, 96, 100, 104, 110, 118, 127 };
        float prev = 0.0f, worst = 0.0f;
        int first = 1;
        for (int k = 0; k < (int)(sizeof VEL / sizeof VEL[0]); k++) {
            float b;
            smp_cache_reset(&sc);
            hyb_start(&hv, &bs, 60, VEL[k], &P0, 60.0f, 0);
            for (int i = 0; i < n; i += SY_CHUNK)
                chunk(sig, i, n, &P0, 60.0f, 1);
            b = band_db(sig, 0, n, 4000.0f, 6000.0f) - rms_db(sig, 0, n);
            if (!first) {
                float d = b - prev;
                if (d < 0.0f)
                    d = -d;
                if (d > worst)
                    worst = d;
            }
            prev = b, first = 0;
        }
        {
            char what[128];
            snprintf(what, sizeof what, "colour: no velocity step over 1 dB in 4-6 kHz across 90..127 (worst %.2f dB)", worst);
            check(what, worst <= 1.0f);
        }
        /* velocity 127 runs no colour filter: the unfiltered sample */
        smp_cache_reset(&sc);
        hyb_start(&hv, &bs, 60, 127, &P0, 60.0f, 0);
        check("colour: velocity 127 is the unfiltered sample (no colour filter)", hv.fc == 0.0f);
    }
}

/* E2 (tone) tilts the whole note at any velocity, step velocity 100 included (it used to scale the velocity's colour
 * alone, which is off from 96 up: there it did nothing); X4 (the hammer) is the strike, louder and brighter, the tail
 * left as it was. The band balance is 2-4 kHz against 200-700 Hz, the attack its first 30 ms, the tail 0.2-0.6 s */
static float balance_db(const float *x, int from, int len)
{
    return band_db(x, from, len, 2000.0f, 4000.0f) - band_db(x, from, len, 200.0f, 700.0f);
}
static void voice_tone_hammer_tests(void)
{
    static const int KN[3] = {0, 64, 127};
    char what[160];
    int n = SEC * 6 / 10, a0 = 0, an = 1323, t0 = SEC / 5, tn = SEC * 2 / 5;
    float bal[2][3][2], lvl[3][2];                  /* [tone|hammer][knob][attack|tail]; the hammer's levels */

    for (int w = 0; w < 2; w++)
        for (int k = 0; k < 3; k++) {
            hyb_par_t p = P0;
            if (w == 0)
                p.tone = (uint8_t)KN[k];
            else
                p.hammer = (uint8_t)KN[k];
            smp_cache_reset(&sc);
            hyb_start(&hv, &bs, 60, 100, &p, 60.0f, 0);
            for (int i = 0; i < n; i += SY_CHUNK)
                chunk(sig, i, n, &p, 60.0f, 1);
            bal[w][k][0] = balance_db(sig, a0, an);
            bal[w][k][1] = balance_db(sig, t0, tn);
            if (w == 1)
                lvl[k][0] = rms_db(sig, a0, an), lvl[k][1] = rms_db(sig, t0, tn);
        }
    snprintf(what, sizeof what, "tone at velocity 100: the tail's highs %+.1f dB at 0, %+.1f dB at 127 (from 64)",
             (double)(bal[0][0][1] - bal[0][1][1]), (double)(bal[0][2][1] - bal[0][1][1]));
    check(what, bal[0][0][1] - bal[0][1][1] <= -6.0f && bal[0][2][1] - bal[0][1][1] >= 4.0f);
    snprintf(what, sizeof what, "tone at velocity 100: the attack's highs %+.1f dB at 0, %+.1f dB at 127 (from 64)",
             (double)(bal[0][0][0] - bal[0][1][0]), (double)(bal[0][2][0] - bal[0][1][0]));
    check(what, bal[0][0][0] - bal[0][1][0] <= -6.0f && bal[0][2][0] - bal[0][1][0] >= 4.0f);
    snprintf(what, sizeof what, "hammer: the strike %+.1f dB at 0, %+.1f dB at 127 (from 64)",
             (double)(lvl[0][0] - lvl[1][0]), (double)(lvl[2][0] - lvl[1][0]));
    check(what, lvl[0][0] - lvl[1][0] <= -8.0f && lvl[2][0] - lvl[1][0] >= 8.0f);
    snprintf(what, sizeof what, "hammer: the strike's highs %+.1f dB at 0, %+.1f dB at 127 (from 64)",
             (double)(bal[1][0][0] - bal[1][1][0]), (double)(bal[1][2][0] - bal[1][1][0]));
    check(what, bal[1][0][0] - bal[1][1][0] <= -4.0f && bal[1][2][0] - bal[1][1][0] >= 2.0f);
    snprintf(what, sizeof what, "hammer: the tail as it was (%+.2f, %+.2f dB; highs %+.2f, %+.2f dB)",
             (double)(lvl[0][1] - lvl[1][1]), (double)(lvl[2][1] - lvl[1][1]), (double)(bal[1][0][1] - bal[1][1][1]),
             (double)(bal[1][2][1] - bal[1][1][1]));
    check(what, fabsf(lvl[0][1] - lvl[1][1]) <= 0.2f && fabsf(lvl[2][1] - lvl[1][1]) <= 0.2f &&
                    fabsf(bal[1][0][1] - bal[1][1][1]) <= 0.2f && fabsf(bal[1][2][1] - bal[1][1][1]) <= 0.2f);
}

/* the slope over [t0, t1] (dB/s), from 20 ms windows at each end */
static float slope(const float *x, float t0, float t1)
{
    int a = (int)(t0 * 44100.0f), b = (int)(t1 * 44100.0f);
    return (rms_db(x, b, 882) - rms_db(x, a, 882)) / (t1 - t0);
}

static void voice_damper_tests(void)
{
    char what[128];
    int n = SEC * 3 / 2;
    hyb_par_t p = P0;
    float held, rel, lv;

    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 48, 100, &p, 48.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig, i, n, &p, 48.0f, 1);
    held = slope(sig, 1.05f, 1.2f);            /* (the released one is under the end, -67 dB, by 1.3 s) */

    p = P0;
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 48, 100, &p, 48.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig2, i, n, &p, 48.0f, i < SEC);
    rel = slope(sig2, 1.05f, 1.2f);
    snprintf(what, sizeof what, "damper: E4 64, MIDI 48 released: %.0f dB/s steeper than held", held - rel);
    check(what, fabsf((held - rel) - 150.0f) <= 15.0f);

    for (int pass = 0; pass < 2; pass++) {
        int note = pass ? 96 : 48;
        p = P0;
        p.damper = pass ? 64 : 127;            /* (127: the pedal down; 96: above the damped range) */
        smp_cache_reset(&sc);
        hyb_start(&hv, &bs, note, 100, &p, (float)note, 0);
        for (int i = 0; i < n; i += SY_CHUNK)
            chunk(sig, i, n, &p, (float)note, i < SEC);
        smp_cache_reset(&sc);
        hyb_start(&hv, &bs, note, 100, &p, (float)note, 0);
        for (int i = 0; i < n; i += SY_CHUNK)
            chunk(sig2, i, n, &p, (float)note, 1);
        lv = rms_db(sig, (int)(1.35f * 44100.0f), 882) - rms_db(sig2, (int)(1.35f * 44100.0f), 882);
        snprintf(what, sizeof what, "damper: MIDI %d, E4 %d released is %+.1f dB of held", note, pass ? 64 : 127, lv);
        check(what, fabsf(lv) <= 1.0f);
    }
}

static void voice_pedal_tests(void)
{
    char what[128];
    int n = SEC * 3;
    hyb_par_t p = P0;
    float s1, s2, s3, step1, step2, before;

    p.damper = 127;
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 48, 100, &p, 48.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK) {
        if (i >= 2 * SEC)
            p.damper = 64;                     /* the pedal lifts: the ringing notes damp from here */
        if (i >= 24 * SEC / 10)
            p.damper = 127;
        chunk(sig, i, n, &p, 48.0f, i < SEC);
    }
    hyb_par_t hq = P0;
    hq.damper = 127;
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 48, 100, &hq, 48.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig2, i, n, &hq, 48.0f, 1);

    s1 = rms_db(sig, (int)(1.9f * 44100.0f), 882) - rms_db(sig2, (int)(1.9f * 44100.0f), 882);
    snprintf(what, sizeof what, "pedal: 1.9 s (pedal down) is %+.1f dB of held", s1);
    check(what, fabsf(s1) <= 1.0f);
    s2 = slope(sig2, 2.05f, 2.2f) - slope(sig, 2.05f, 2.2f);   /* (by 2.3 s it is under the end) */
    snprintf(what, sizeof what, "pedal: after the lift, %.0f dB/s steeper", s2);
    check(what, fabsf(s2 - 150.0f) <= 15.0f);
    s3 = slope(sig, 2.5f, 2.9f) - slope(sig2, 2.5f, 2.9f);
    snprintf(what, sizeof what, "pedal: pressed again, %.1f dB/s of held after 2.5 s", s3);
    check(what, fabsf(s3) <= 5.0f);
    {
        int c1 = (2 * SEC / SY_CHUNK + 1) * SY_CHUNK, c2 = (24 * SEC / 10 / SY_CHUNK + 1) * SY_CHUNK;
        before = max_step(sig, c1 - SEC, SEC);
        step1 = max_step(sig, c1 - 8, 16);
        step2 = max_step(sig, c2 - 8, 16);
    }
    snprintf(what, sizeof what, "pedal: no step at the lift, on the chunk it changes on (%.4f, %.4f vs %.4f)", step1, step2,
             before);
    check(what, step1 <= before * 1.05f && step2 <= before * 1.05f);
}

static void voice_retrigger_tests(void)
{
    char what[128];
    int n = SEC;
    float a1, a2;

    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0, retrig = 0; i < n; i += SY_CHUNK) {
        if (!retrig && i >= SEC / 2)
            retrig = 1, hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 1);   /* (a chunk boundary, not the exact sample) */
        chunk(sig, i, n, &P0, 60.0f, 1);
    }
    {
        int at = (SEC / 2 / SY_CHUNK + 1) * SY_CHUNK;
        float b = max_step(sig, at - 441, 441), a = max_step(sig, at - 1, 129);   /* the step into it */
        snprintf(what, sizeof what, "retrigger: no step (%.4f after vs %.4f in the 10 ms before)", (double)a, (double)b);
        check(what, a <= b * 1.05f);
    }
    a1 = rms_db(sig, 441, 2205);
    a2 = rms_db(sig, SEC / 2 + 441, 2205);
    /* the re-strike adds its attack to the tail still ringing (a pencil test: the sum may only be louder, never
     * quieter, which is what an attenuated attack would give) */
    snprintf(what, sizeof what, "retrigger: the new attack is %+.2f dB of the first (the ringing tail adds)", a2 - a1);
    check(what, a2 - a1 >= -0.5f && a2 - a1 <= 2.5f);
}

static void voice_bend_tests(void)
{
    char what[128];
    int n = SEC * 2;
    float peak_bent, peak_flat, lv;

    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK) {
        float semis = i >= SEC && i < SEC * 3 / 2 ? 62.0f : 60.0f;   /* +200 cents, then back */
        chunk(sig, i, n, &P0, semis, 1);
    }
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig2, i, n, &P0, 60.0f, 1);
    lv = rms_db(sig, SEC, 2205) - rms_db(sig, SEC - 2205, 2205) -
         (rms_db(sig2, SEC, 2205) - rms_db(sig2, SEC - 2205, 2205));   /* (less the unbent note's own change there) */
    snprintf(what, sizeof what, "bend: the level across the bend is %+.2f dB of the unbent's", lv);
    check(what, fabsf(lv) <= 0.5f);
    peak_bent = peak_hz(sig, SEC * 16 / 10, 8192, 260.0f, 12.0f);
    peak_flat = peak_hz(sig2, SEC * 16 / 10, 8192, 260.0f, 12.0f);
    {
        float cents = 1200.0f * log2f(peak_bent / peak_flat);
        snprintf(what, sizeof what, "bend: back to %.2f Hz (unbent %.2f), %+.1f cents apart", peak_bent, peak_flat,
                 (double)cents);
        check(what, fabsf(cents) <= 1.0f);
    }
}

static void voice_extreme_tests(void)
{
    static const int notes[4] = {0, 21, 108, 127};
    static const int vels[2] = {1, 127};
    static const int tones[2] = {0, 127};
    char what[128];
    int n = SEC;                                  /* (a full second: MIDI 0's join is at 0.28 s) */

    for (int a = 0; a < 4; a++)
        for (int b = 0; b < 2; b++)
            for (int c = 0; c < 2; c++) {
                hyb_par_t p = P0;
                int ok = 1;
                p.tone = (uint8_t)tones[c];
                smp_cache_reset(&sc);
                hyb_start(&hv, &bs, notes[a], vels[b], &p, (float)notes[a], 0);
                for (int i = 0; i < n; i += SY_CHUNK) {
                    if (!chunk(sig, i, n, &p, (float)notes[a], 1))
                        break;
                    for (int j = 0; j < SY_CHUNK && i + j < n; j++)
                        if (!(sig[i + j] == sig[i + j]) || fabsf(sig[i + j]) >= 4.0f)
                            ok = 0;
                }
                snprintf(what, sizeof what, "extremes: MIDI %d vel %d tone %d is finite and bounded", notes[a], vels[b],
                         tones[c]);
                check(what, ok);
                /* and the exciter, at the same extremes: no set at all */
                ok = 1;
                p.tone = (uint8_t)tones[c];
                smp_cache_reset(&sc);
                hyb_start(&hv, 0, notes[a], vels[b], &p, (float)notes[a], 0);
                for (int i = 0; i < n; i += SY_CHUNK) {
                    if (!chunk(sig, i, n, &p, (float)notes[a], 1))
                        break;
                    for (int j = 0; j < SY_CHUNK && i + j < n; j++)
                        if (!(sig[i + j] == sig[i + j]) || fabsf(sig[i + j]) >= 4.0f)
                            ok = 0;
                }
                snprintf(what, sizeof what, "extremes: the exciter at MIDI %d vel %d tone %d too", notes[a], vels[b],
                         tones[c]);
                check(what, ok);
            }
}


/* A kept tail's stage edges are the tail's own zone's join, not the new attack's. A cross-zone re-strike replaces
 * `ts0` (the attack's join) while the tail keeps `tzi`, so an edge derived from `ts0` moves under the joined tail and
 * re-judges its stages: the guitar's zone 0 joins at 1323 source samples, the note-60 zone at 1544 */
static void voice_restrike_edge_test(void)
{
    static hyb_set_t g;
    const uint8_t *rec, *adp = 0;
    const uint32_t *ck = 0;
    uint32_t len = 0, n = 0;
    char what[160];
    float e1;
    int tz;

    rec = instr_find(2, &len, &adp, &ck, &n);            /* the guitar: zones 0 and 3 join at different samples */
    if (!rec || len > sizeof buf) {
        check("a kept tail's stage edges stay the tail's (the guitar parses)", 0);
        return;
    }
    memcpy(buf, rec, len), blen = len;
    buf[buf[9] + buf[10] + 7] = 1;                       /* its first partial: a 10 ms edge, under both joins, so the
                                                          * join is what the edge clamps to */
    fix_crc();
    if (hyb_parse(&g, buf, blen, adp, ck, n) != 0) {
        check("a kept tail's stage edges stay the tail's (the guitar parses)", 0);
        return;
    }
    smp_cache_reset(&sc);
    memset(&hv, 0, sizeof hv);
    hyb_start(&hv, &g, 33, 100, &P0, 33.0f, 0);
    for (int i = 0; i < SEC / 4; i += SY_CHUNK)          /* past the join: the tail is on */
        chunk(sig, i, SEC / 4, &P0, 33.0f, 1);
    tz = hv.tzi, e1 = hyb_test_e1(&hv, 0);
    hyb_start(&hv, &g, 60, 100, &P0, 60.0f, 1);          /* a cross-zone re-strike: the tail is kept */
    snprintf(what, sizeof what, "a kept tail's stage edges stay the tail's: zone %d's %.0f, the re-strike's zone %d "
             "joins at %.0f, e1 %.0f -> %.0f", tz, (double)e1, (int)hv.zi, (double)(float)hyb_z_tx(&g, hv.zi),
             (double)e1, (double)hyb_test_e1(&hv, 0));
    check(what, hv.tail_on && hv.tzi == tz && hv.zi != tz && hyb_test_e1(&hv, 0) == e1);
}

static void voice_restrike_tests(void)
{
    char what[128];
    int n = SEC;

    /* across zones (zone 102's 3 partials, then zone 60's 24) on a dirty slot: finite all the way */
    memset(&hv, 0xFF, sizeof hv);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 102, 100, &P0, 102.0f, 0);
    for (int i = 0, done = 0; i < n; i += SY_CHUNK) {
        if (!done && i >= SEC / 5)
            done = 1, hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 1);
        chunk(sig, i, n, &P0, 60.0f, 1);
    }
    {
        int ok = 1;
        float mx = 0.0f;
        for (int i = 0; i < n; i++) {
            if (!(sig[i] == sig[i]) || fabsf(sig[i]) > 4.0f)
                ok = 0;
            if (fabsf(sig[i]) > mx)
                mx = fabsf(sig[i]);
        }
        snprintf(what, sizeof what, "re-strike across zones on a dirty slot: finite, peak %.2f at %.2f s", (double)mx,
                 0.99);
        check(what, ok);
    }

    /* a re-strike at 20 ms, inside the attack: the old attack fades out, no step */
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0, done = 0; i < n; i += SY_CHUNK) {
        if (!done && i >= 896)
            done = 1, hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 1);
        chunk(sig, i, n, &P0, 60.0f, 1);
    }
    {
        int at = 896;
        float before = max_step(sig, at - 441, 441), after = max_step(sig, at - 1, 129);   /* the step into it */
        snprintf(what, sizeof what, "re-strike inside the attack: no step (%.4f vs %.4f before)", after, before);
        check(what, after <= before * 1.05f);
    }

    /* the same, changing velocity (the normal case): the old attack's own colour and level, not the new note's */
    for (int pass = 0; pass < 2; pass++) {
        int v0 = pass ? 30 : 100, v1 = pass ? 100 : 30, at = 896;
        float before, after;
        smp_cache_reset(&sc);
        hyb_start(&hv, &bs, 60, v0, &P0, 60.0f, 0);
        for (int i = 0, done = 0; i < n; i += SY_CHUNK) {
            if (!done && i >= at)
                done = 1, hyb_start(&hv, &bs, 60, v1, &P0, 60.0f, 1);
            chunk(sig, i, n, &P0, 60.0f, 1);
        }
        before = max_step(sig, at - 441, 441);
        {
            /* either note's own steps are the reference: the soft one alone is too small a yard for a loud one */
            float nw = max_step(sig, at + 441, 441);
            if (nw > before)
                before = nw;
        }
        after = max_step(sig, at - 1, 129);
        snprintf(what, sizeof what, "re-strike at velocity %d then %d: no step (%.4f vs %.4f around it)", v0, v1,
                 (double)after, (double)before);
        check(what, after <= before * 1.05f);
    }

    /* a re-strike before the join: the tail is a new one, so it comes in on the crossfade, not at full weight */
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0, done = 0; i < n; i += SY_CHUNK) {
        if (!done && i >= 800)
            done = 1, hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 1);
        chunk(sig, i, n, &P0, 60.0f, 1);
    }
    {
        float onset = max_step(sig, 2560, 160), before = max_step(sig, 441, 2000);
        snprintf(what, sizeof what, "re-strike before the join: the tail's onset (%.4f) is no step (%.4f)",
                 (double)onset, (double)before);
        check(what, onset <= before * 1.05f);
    }

    /* a bend of +12 semitones at 15 ms: the attack is not cut, no gap before the tail */
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0; i < SEC / 2; i += SY_CHUNK)
        chunk(sig, i, SEC / 2, &P0, i >= 704 ? 72.0f : 60.0f, 1);
    {
        int zeros = 0, worst = 0, ok = 1;
        for (int i = 1000; i < 4000; i++) {
            zeros = sig[i] == 0.0f ? zeros + 1 : 0;
            if (zeros > worst)
                worst = zeros;
        }
        ok = worst < 12;
        snprintf(what, sizeof what, "bend inside the attack: the longest run of zeros is %d samples", worst);
        check(what, ok);
        {
            /* a bend legitimately raises the sample-to-sample slope, so the level is what must not break */
            float b = rms_db(sig, 704 - 44, 44), a = rms_db(sig, 704, 44);
            snprintf(what, sizeof what, "bend inside the attack: the level is %+.2f dB across it", a - b);
            check(what, fabsf(a - b) <= 3.0f);
        }
    }
}

static void voice_benddown_tests(void)
{
    char what[128];
    int n = SEC / 2;
    float plain;

    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig2, i, n, &P0, 60.0f, 1);
    plain = rms_db(sig2, 3 * SEC / 10, 4410);
    for (int pass = 0; pass < 2; pass++) {
        float b = pass ? -2.0f : -12.0f;
        int zeros = 0, worst = 0;
        smp_cache_reset(&sc);
        hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
        for (int i = 0; i < n; i += SY_CHUNK)
            chunk(sig, i, n, &P0, i >= 704 ? 60.0f + b : 60.0f, 1);
        for (int i = 704; i < n; i++) {
            zeros = sig[i] == 0.0f ? zeros + 1 : 0;
            if (zeros > worst)
                worst = zeros;
        }
        snprintf(what, sizeof what, "bend %+.0f semitones inside the attack: 0.3 s is %+.1f dB of unbent, %d zeros",
                 (double)b, (double)(rms_db(sig, 3 * SEC / 10, 4410) - plain), worst);
        check(what, fabsf(rms_db(sig, 3 * SEC / 10, 4410) - plain) <= 3.0f && worst < 12);
    }
}


static void voice_gain_tests(void)                 /* the zone gain: on the whole voice once, and never twice */
{
    char what[128];
    int n = SEC / 2, at = 896;
    hyb_set_t bg;
    float plain, loud, before, after;

    copy_builtin();
    put16(buf + s.zoff[3] + 10, 600);              /* (0.01 dB units: zone 3 at +6 dB; the builtin's are all 0) */
    fix_crc();
    check("a set with a +6 dB zone parses", parse(buf, blen, &bg) == 0 && hyb_z_gain(&bg, 3) == 600);

    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig2, i, n, &P0, 60.0f, 1);
    plain = rms_db(sig2, SEC / 10, 2205);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bg, 60, 100, &P0, 60.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig, i, n, &P0, 60.0f, 1);
    loud = rms_db(sig, SEC / 10, 2205);
    snprintf(what, sizeof what, "the zone's gain is on the whole voice: %+.1f dB for +6 dB", (double)(loud - plain));
    check(what, fabsf(loud - plain - 6.0f) <= 0.2f);

    smp_cache_reset(&sc);
    hyb_start(&hv, &bg, 60, 100, &P0, 60.0f, 0);
    for (int i = 0, done = 0; i < n; i += SY_CHUNK) {
        if (!done && i >= at)
            done = 1, hyb_start(&hv, &bg, 60, 100, &P0, 60.0f, 1);
        chunk(sig, i, n, &P0, 60.0f, 1);
    }
    before = max_step(sig, at - 441, 441);
    after = max_step(sig, at - 1, 129);
    snprintf(what, sizeof what, "a +6 dB zone: the re-strike is no step (%.4f vs %.4f before)", (double)after,
             (double)before);
    check(what, after <= before * 1.05f);
}

static void voice_prejoin_tests(void)              /* a re-strike before the join is a fresh note's tail */
{
    char what[128];
    int n = SEC / 2, at = 896, ok = 1;
    float worst = 0.0f;

    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig2, i, n, &P0, 60.0f, 1);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0, done = 0; i < n; i += SY_CHUNK) {
        if (!done && i >= at)
            done = 1, hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 1);
        chunk(sig, i, n, &P0, 60.0f, 1);
    }
    for (int b = 0; b < 6; b++) {                  /* the join and after, at the same attack position (+at) */
        float f = rms_db(sig2, 2636 + b * 200, 200), r = rms_db(sig, 2636 + b * 200 + at, 200);
        if (fabsf(f - r) > fabsf(worst))
            worst = f - r;
        if (fabsf(f - r) > 0.5f)
            ok = 0;
    }
    snprintf(what, sizeof what, "re-strike before the join: its crossfade and tail are a fresh note's (%+.1f dB worst)",
             (double)worst);
    check(what, ok);
}

/* the set-up's wait (hyb_due): the partials a note's first chunks owe are set up at its fifth, or at the join, or when the
 * decay moves, and nothing may differ from setting up each chunk what it owes (hyb_test_setup_from(0)): the samples, the
 * level sum the end test reads and each partial's step. Every set, notes whose join comes in the first chunk and long
 * after, a glide that brings it forward, knobs and pitch moved in each of the first chunks, a re-strike before the join */
static uint32_t due_run(const hyb_set_t *s, int note, int c, int from)
{
    static hyb_voice_t h;
    static hyb_work_t w;
    static smp_cache_t sc;
    hyb_par_t p = {64, (uint8_t)(c & 1 ? 0 : 64), 64, 64, 64, 64, 64};
    float semis = (float)note - (c & 2 ? 30.0f : 0.0f), o[SY_CHUNK];   /* (30 down, the join comes 5 times as late) */
    uint32_t crc = 0xFFFFFFFFu;
    int live = 1;
    hyb_test_setup_from(from);
    smp_cache_reset(&sc);
    h = (hyb_voice_t){0};
    hyb_start(&h, s, note, 100, &p, semis, 0);
    for (int n = 0; n < SY_CHUNK * (c & 2 ? 400 : 32) && live; n += SY_CHUNK / 2) {
        const int at = n / (SY_CHUNK / 2);
        if ((c >> 2) && at == 2 * (c >> 2))         /* (from chunk 1, 2 or 3 on: the decay up, half a chunk on) */
            p.decay = 127;
        if ((c >> 2) && at == 2 * (c >> 2) + 2)     /* (and back, a chunk later, with the stretch and the pitch) */
            p.decay = (uint8_t)(c & 1 ? 0 : 64), p.stretch = (uint8_t)(64 + (c >> 2)), semis += c & 2 ? 0.0f : 7.0f;
        if (c == 14 && at == 5)
            hyb_start(&h, s, note, 90, &p, semis, 1);
        if (c == 15)
            semis += 1.5f;
        live = hyb_render(&h, &w, &sc, &p, semis, 1, o, SY_CHUNK / 2);
        for (int i = 0; i < SY_CHUNK / 2 * 4; i++)
            crc = crc_bits(crc, ((const uint8_t *)o)[i]);
        for (int q = 0; h.tail_on && q < h.nk; q++)
            for (int i = 0; i < 4; i++)
                crc = crc_bits(crc, ((const uint8_t *)&h.stp[q])[i]);
        for (int i = 0; h.tail_on && i < 4; i++)
            crc = crc_bits(crc, ((const uint8_t *)&h.lvl)[i]);
    }
    hyb_test_setup_from(4);
    return crc;
}
static void voice_due_tests(void)
{
    static uint8_t rec[4096];
    int n = 0, same = 0;
    hyb_bank_hook_set(instr_find);
    hyb_resolve_all();
    for (int id = 0; id <= (int)HYB_SETS; id++) {   /* (0: the piano at the slowest rate, whose step
                                                     * rounds to 1 at a low pitch and decay) */
        const hyb_set_t *s = id <= HYB_ID_PIANO ? &bs : hyb_lookup(id);
        hyb_set_t slow;
        if (!s || s->len > sizeof rec) {
            n++;
            continue;
        }
        if (!id) {
            slow = *s;
            memcpy(rec, s->rec, s->len);
            slow.rec = rec;
            for (int z = 0; z < s->nz; z++)
                for (int q = 0; q < hyb_z_nk(s, z); q++) {
                    uint8_t *r = rec + (hyb_prow(s, z, q) - s->rec);
                    memset(r + 4, 1, 3);
                    if (q == 1)
                        r[0] = 255;                 /* (off at the join, which makes every other partial's step again) */
                }
            s = &slow;
        }
        for (int note = 24; note <= 108; note += 6)
            for (int c = 0; c < 16; c++)
                n++, same += due_run(s, note, c, 4) == due_run(s, note, c, 0);
    }
    hyb_bank_hook_set(0);
    hyb_instr_forget();
    check("due: the set-up's wait moves no sample, level or step (every set, joins from the first chunk on)",
          n == same && n == ((int)HYB_SETS + 1) * 15 * 16);
}

static void voice_hammer_tests(void)
{
    char what[128];
    int n = SEC / 2;

    for (int pass = 0; pass < 6; pass++) {         /* (the hammer's two ends, each at tone 0, 64 and 127: the tilt
                                                    * the tail takes at its start is the attack's by the join) */
        hyb_par_t p = P0;
        int ox = 2636;                             /* MIDI 60's crossfade (t_x / inc) */
        float before, after;
        p.hammer = pass & 1 ? 0 : 127;
        p.tone = (uint8_t)(pass < 2 ? 64 : pass < 4 ? 0 : 127);
        smp_cache_reset(&sc);
        hyb_start(&hv, &bs, 60, 100, &p, 60.0f, 0);
        for (int i = 0; i < n; i += SY_CHUNK)
            chunk(sig, i, n, &p, 60.0f, 1);
        /* "no step at the hand-over": what the knob does to the attack before it, or the tail after it, is the
         * reference (hammer 0 takes the attack to an eighth before the ramp; 127 to eight times) */
        before = max_step(sig, 441, ox - 882 - 441);
        {
            float tail = max_step(sig, ox + 882, 2205);
            if (tail > before)
                before = tail;
        }
        after = max_step(sig, ox - 882, 1764);
        snprintf(what, sizeof what, "hammer %d tone %d: no step at the crossfade (%.4f vs %.4f local)", p.hammer,
                 p.tone, (double)after, (double)before);
        check(what, after <= before * 1.35f);
    }
}

/* render until the voice ends: the samples it took (n if it did not) */
static int until_end(int n, int note, int vel, const hyb_par_t *p, int rel_at)
{
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, note, vel, p, (float)note, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        if (!chunk(sig, i, n, p, (float)note, rel_at < 0 || i < rel_at))
            return i + SY_CHUNK;
    return n;
}

static void voice_end_tests(void)
{
    char what[128];
    int t;

    t = until_end(SEC * 3, 60, 100, &P0, SEC / 2);
    snprintf(what, sizeof what, "ends: a note released at 0.5 s is over at %.2f s", (double)t / 44100.0);
    check(what, t < SEC * 3);
    t = until_end(SEC * 20, 96, 100, &P0, -1);
    snprintf(what, sizeof what, "ends: MIDI 96 held is over at %.2f s", (double)t / 44100.0);
    check(what, t < SEC * 20);
    t = until_end(SEC * 10, 21, 100, &P0, -1);
    check("ends: MIDI 21 held still sounds at 10 s", t >= SEC * 10);
    {                                          /* no partial rings on for minutes (zone 70's 929 Hz had 317 s to -60) */
        int worst = 0, at = 0;
        for (int note = 21; note <= 108; note += 3) {
            t = until_end(SEC * 60, note, 127, &P0, -1);
            if (t > worst)
                worst = t, at = note;
        }
        snprintf(what, sizeof what, "ends: every third key held at 127 is over by %.1f s (MIDI %d; < 60 s)",
                 (double)worst / 44100.0, at);
        check(what, worst < SEC * 60);
    }
}

/* the same note at note, held, in calls of 16 (sig) and in calls of m1, m2 alternating (sig2): a slice of one
 * voice's output, the cut the only difference. 1 when they are bit for bit the same, else the first sample that is not */
static int split_differs(int note, int m1, int m2, int n)
{
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, note, 100, &P0, (float)note, 0);
    for (int i = 0; i < n; i += 16)
        hyb_render(&hv, &hw, &sc, &P0, (float)note, 1, sig + i, 16);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, note, 100, &P0, (float)note, 0);
    for (int i = 0, j = 0; i < n; j++) {
        int m = j & 1 ? m2 : m1;
        hyb_render(&hv, &hw, &sc, &P0, (float)note, 1, sig2 + i, m);
        i += m;
    }
    for (int i = 0; i < n; i++)
        if (memcmp(&sig[i], &sig2[i], sizeof *sig) != 0)
            return i + 1;                            /* (1-based: 0 is "the same") */
    return 0;
}

/* the synth cuts a call wherever an event lands (a stretch), so felt's calls can be any length: calls of 5 and 11
 * render what calls of 16 do (a call that starts at a half sample interpolates from the tail sample two back: tprev2),
 * and so does a call of one sample, which steps the tail a quarter of a sample at 11.025 kHz and half at 22.05 and so
 * puts a block's start on every offset the cell grid has, in both tails. A beating partial's gain follows that grid,
 * and a cell the call cuts in two must continue its ramp: this is what says the grid is the voice's, not the call's */
static void voice_split_tests(void)
{
    int at;
    char what[128];
    at = split_differs(60, 5, 11, SEC * 2);
    snprintf(what, sizeof what, "split calls: 5 + 11 render as 16 (first different sample %d of %d)", at ? at - 1 : 0, SEC * 2);
    check(what, at == 0);
    at = split_differs(60, 1, 1, SEC / 4);           /* (the 4x tail: 16 tail samples a cell) */
    snprintf(what, sizeof what, "split calls: one sample renders as 16, 4x tail (first different sample %d of %d)", at ? at - 1 : 0, SEC / 4);
    check(what, at == 0);
    at = split_differs(80, 1, 1, SEC / 4);           /* (the half-rate tail: 32) */
    snprintf(what, sizeof what, "split calls: one sample renders as 16, half rate (first different sample %d of %d)", at ? at - 1 : 0, SEC / 4);
    check(what, at == 0);
}

/* a fresh note's attack in parts (hyb_fresh: up to the join, the crossfade, the rest of the call) is the general loop's
 * (hyb_restrike, every sample testing everything), bit for bit: every key at both tail rates, with the tilt and the
 * hammer neutral and not, the join and the attack's end landing anywhere in a call, a glide across them (so the tail
 * starts before the weight does, and after), a pitch where the attack is read sample on sample, and a release that ends
 * the voice inside the attack or soon after it */
static void voice_fresh_tests(void)
{
    static const hyb_par_t PS[] = {{64, 64, 64, 64, 64, 0, 64}, {100, 64, 0, 64, 64, 0, 64}, {64, 64, 64, 64, 64, 0, 127},
                                   {90, 0, 0, 64, 64, 0, 10}, {20, 64, 64, 100, 64, 0, 64}};
    int bad_at = 0, joined = 0, ended = 0, two = 0, runs = 0;
    char what[160];
    for (int note = 21; note <= 108 && !bad_at; note++)
        for (int k = 0; k < (int)(sizeof PS / sizeof *PS) && !bad_at; k++) {
            const int bend = (note + k) % 4, len = SEC / 2, step = 1 + (note * 7 + k * 13) % SY_CHUNK;
            for (int pass = 0; pass < 2; pass++) {
                float *dst = pass ? sig2 : sig;
                float semis = (float)note;
                int i, live = 1;
                if (bend == 3)                       /* (the zone's own pitch: a step of exactly half a sample) */
                    semis = (float)hyb_z_root(&bs, hyb_zone(&bs, note, 100)) +
                            (float)hyb_z_fine(&bs, hyb_zone(&bs, note, 100)) * 0.001f;
                hyb_test_general = pass;
                smp_cache_reset(&sc);
                hyb_start(&hv, &bs, note, 100, &PS[k], semis, 0);
                memset(dst, 0, (size_t)len * sizeof *dst);
                for (i = 0; i < len && live; i += step) {
                    int m = len - i < step ? len - i : step;
                    live = hyb_render(&hv, &hw, &sc, &PS[k], semis, i < 1500, dst + i, m);
                    if (bend == 1 || bend == 2)
                        semis += (bend == 1 ? -0.004f : 0.004f) * (float)m;
                }
                if (!pass)
                    joined += hv.apos >= hv.ts0, ended += !live, two += hv.two, runs++;
            }
            for (int i = 0; i < len && !bad_at; i++)
                if (memcmp(&sig[i], &sig2[i], sizeof *sig) != 0)
                    bad_at = note * 1000000 + i + 1;
        }
    hyb_test_general = 0;
    snprintf(what, sizeof what, "a fresh note in parts is the general loop's (%d notes, first different: note %d sample %d)",
             runs, bad_at / 1000000, bad_at ? bad_at % 1000000 - 1 : 0);
    check(what, !bad_at);
    snprintf(what, sizeof what, "...past the join in %d, ended in %d, the 4x tail in %d", joined, ended, two);
    check(what, joined > runs / 2 && ended > 0 && two > 0 && two < runs);
}

static const hyb_set_t *any_set(int id)             /* the piano or a region set, parsed here (the registry left alone) */
{
    static hyb_set_t f;
    uint32_t len = 0, n = 0;
    const uint8_t *adp = 0, *rec;
    const uint32_t *ck = 0;
    if (id == HYB_ID_PIANO)
        return &bs;
    rec = instr_find(id, &len, &adp, &ck, &n);
    return rec && hyb_parse(&f, rec, len, adp, ck, n) == 0 ? &f : 0;
}

/* the tail's rate is chosen by bounds that settle most partials (hyb_tail_rate): every set, note, stretch and first
 * pitch chooses what the whole count by the partials' own frequencies does */
static void voice_tail_rate_test(void)
{
    static const float off[] = {0.0f, -24.0f, -3.3f, 0.37f, 7.0f, 24.0f};
    int n[2] = {0, 0}, wrong = 0;
    char what[128];
    for (int id = 1; id <= HYB_INSTR_MAX + 1; id++) {
        const hyb_set_t *set = any_set(id);
        for (int note = 0; set && note < 128; note++)
            for (int x1 = 0; x1 < 128; x1 += x1 < 126 ? 9 : 1)
                for (int o = 0; o < 6; o++) {
                    hyb_par_t p = P0;
                    float x, semis = (float)note + off[o];
                    p.stretch = (uint8_t)x1;
                    hyb_start(&hv, set, note, 100, &p, semis, 0);
                    hyb_render(&hv, &hw, &sc, &p, semis, 1, &x, 1);
                    wrong += hv.two != (hyb_test_lost(&hv) <= 2);
                    n[hv.two]++;
                }
    }
    snprintf(what, sizeof what, "the tail's rate is the whole count's: %d wrong of %d full, %d half", wrong, n[0], n[1]);
    check(what, wrong == 0 && n[0] > 1000 && n[1] > 1000);
}

/* the decay on the held sets: a swell to where the note holds, so over 64 it is 64's, sample for sample (it was as loud as
 * the knob had it, 200 and more at flute's 100), and under it no louder */
static void held_decay_test(void)
{
    static const uint8_t DEC[4] = {64, 100, 127, 20};
    int sets = 0, same = 1, under = 1;
    for (int id = 0; id < 16; id++) {
        const hyb_set_t *set = any_set(id);
        if (!set || !hyb_held(set))
            continue;
        sets++;
        for (int note = 50; note <= 86; note += 12) {
            static float x[4][SEC];
            float pk[4] = {0};
            for (int d = 0; d < 4; d++) {
                hyb_par_t p = P0;
                p.decay = DEC[d];
                smp_cache_reset(&sc);
                memset(&hv, 0, sizeof hv);
                hyb_start(&hv, set, note, 100, &p, (float)note, 0);
                for (int i = 0; i + SY_CHUNK <= SEC; i += SY_CHUNK)
                    hyb_render(&hv, &hw, &sc, &p, (float)note, 1, x[d] + i, SY_CHUNK);
                for (int i = 0; i < SEC / SY_CHUNK * SY_CHUNK; i++)
                    pk[d] = fmaxf(pk[d], fabsf(x[d][i]));
            }
            same &= pk[0] > 0.0f && !memcmp(x[0], x[1], sizeof x[0]) && !memcmp(x[0], x[2], sizeof x[0]);
            under &= pk[3] <= 1.1f * pk[0];
        }
    }
    check("the held sets: the decay over 64 is 64's", sets >= 4 && same);
    check("the held sets: the decay under 64 is no louder", sets >= 4 && under);
}

/* hyb_tune remakes a voice's numbers only when an input moved, so each input is moved alone, before the join and after
 * it, on both tail rates and a held set, and the samples are those of the tune that remade them every chunk (its
 * hashes: a sample that moves here is a change of sound, not a pin to take again) */
static void voice_tune_inputs_test(void)
{
    static const struct { int id, note; const char *name; } V[3] = {
        {1, 48, "half rate"}, {1, 84, "full rate"}, {4, 65, "held"}};
    static const char *const M[5] = {"still", "pitch", "decay", "stretch", "vibrato, re-strikes"};
    static const uint32_t want[3][5] = {
        {0xca77f1cau, 0xd8a9bbe3u, 0x50453157u, 0xa37f16eau, 0x2ebd857bu},
        {0xcba0c54bu, 0x5f65140eu, 0xfa1a8c30u, 0xbd2a06f3u, 0x793881d1u},
        {0x8638eb4cu, 0x9878d6f6u, 0x8638eb4cu, 0x11f87726u, 0x07eadc9du}};
    char what[128];
    for (int v = 0; v < 3; v++)
        for (int k = 0; k < 5; k++) {
            const hyb_set_t *set = any_set(V[v].id);
            hyb_par_t p = P0;
            float semis = (float)V[v].note;
            uint32_t h = 2166136261u;
            smp_cache_reset(&sc);
            memset(&hv, 0, sizeof hv);
            hyb_start(&hv, set, V[v].note, 100, &p, semis, 0);
            for (int c = 0; c < 1200; c++) {
                float x[SY_CHUNK];
                int turn = c == 5 || c == 11 || c == 700;   /* (partials half set up; set up, before the join; the tail) */
                if (k == 1 && turn)
                    semis += c == 5 ? 9.0f : c == 11 ? -0.7f : -14.0f;   /* (partials off at the join, back after) */
                if (k == 2 && turn)
                    p.decay = c == 5 ? 100 : c == 11 ? 90 : 30;
                if (k == 3 && turn)
                    p.stretch = c == 5 ? 127 : c == 11 ? 20 : 64;
                if (k == 4) {
                    semis = (float)V[v].note + 0.3f * (float)(c % 20 < 10 ? c % 10 : 10 - c % 10) * 0.1f;
                    if (c == 8 || c == 500 || c == 503)
                        hyb_start(&hv, set, V[v].note, 80, &p, semis, 1);
                }
                hyb_render(&hv, &hw, &sc, &p, semis, 1, x, SY_CHUNK);
                for (int i = 0; i < SY_CHUNK; i++) {
                    uint32_t b;
                    memcpy(&b, &x[i], 4);
                    for (int j = 0; j < 4; j++)
                        h = (h ^ (b >> (8 * j) & 255u)) * 16777619u;
                }
            }
            snprintf(what, sizeof what, "tune: %s, %s: 0x%08x", V[v].name, M[k], h);
            check(what, h == want[v][k]);
        }
}

static void voice_misc_tests(void)
{
    char what[128];
    int n = SEC / 2;

    snprintf(what, sizeof what, "size: hyb_voice_t is %u B of the %d B block a voice owns",
             (unsigned)sizeof(hyb_voice_t), HYB_VOICE);
    check(what, sizeof(hyb_voice_t) <= HYB_VOICE);

    /* a dirty slot renders as a zeroed one: hyb_start writes every field */
    memset(&hv, 0, sizeof hv);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig, i, n, &P0, 60.0f, 1);
    memset(&hv, 0xFF, sizeof hv);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (int i = 0; i < n; i += SY_CHUNK)
        chunk(sig2, i, n, &P0, 60.0f, 1);
    check("dirty slot: 0xFF then hyb_start renders as a zeroed one",
          memcmp(sig, sig2, (size_t)n * sizeof *sig) == 0);

    /* the exciter: no set, an 8 ms burst that ends */
    smp_cache_reset(&sc);
    hyb_start(&hv, 0, 60, 100, &P0, 60.0f, 0);
    {
        int live = 1, first = -1, last = -1;
        for (int i = 0; i < SEC / 10 && live; i += SY_CHUNK) {
            live = chunk(sig, i, SEC / 10, &P0, 60.0f, 1);
            for (int j = 0; j < SY_CHUNK; j++) {
                float v = sig[i + j];
                if (!(v == v) || fabsf(v) > 4.0f)
                    first = -2;                   /* (not finite, or not bounded: the check below fails) */
                if (v != 0.0f)
                    first = first < 0 && first != -2 ? i + j : first, last = i + j;
            }
        }
        snprintf(what, sizeof what, "exciter: %.1f ms of sound, finite and bounded", 1000.0 * (double)(last - first) / 44100.0);
        check(what, !live && first >= 0 && last - first >= (int)(0.005 * 44100) && last - first <= (int)(0.010 * 44100));
    }
}

/* the loudest sample of a window */
static float peak_db(const float *x, int from, int len)
{
    float m = 0.0f;
    for (int i = 0; i < len && from + i < MAXS; i++)
        if (fabsf(x[from + i]) > m)
            m = fabsf(x[from + i]);
    return m > 0.0f ? (float)(20.0 * log10((double)m)) : -200.0f;
}

/* a released, damped voice re-struck: the new attack plays at its own level, the old tail goes from the level the damper left it at,
 * with no step, and the note's body is as loud as the first one's, however many times over */
static void voice_restrike_damp_tests(void)
{
    char what[128];
    int i, k, rs = (SEC * 45 / 100) & ~(SY_CHUNK - 1);   /* (a chunk boundary: the boundary sits between chunks) */
    float fresh[8], rest[8], after, stepb, stepa, worst = 0.0f;
    hyb_par_t hm = P0;

    memset(&hv, 0, sizeof hv);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (k = 0; k < 8; k++) {                        /* a fresh note: the levels a re-strike's attack should reach */
        hyb_render(&hv, &hw, &sc, &P0, 60.0f, 1, sig2 + k * SY_CHUNK, SY_CHUNK);
        fresh[k] = peak_db(sig2, k * SY_CHUNK, SY_CHUNK);
    }
    memset(&hv, 0, sizeof hv);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (i = 0; i < rs; i += SY_CHUNK)
        hyb_render(&hv, &hw, &sc, &P0, 60.0f, i < SEC * 3 / 10, sig + i, SY_CHUNK);   /* 0.3 s held, 0.15 released */
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 1);     /* re-struck while the damped tail still rings */
    for (; i < rs + 8 * SY_CHUNK; i += SY_CHUNK) {
        hyb_render(&hv, &hw, &sc, &P0, 60.0f, 1, sig + i, SY_CHUNK);
        rest[(i - rs) / SY_CHUNK] = peak_db(sig, i, SY_CHUNK);
    }
    for (k = 2; k < 8; k++)                          /* (0 and 1 hold the tail's own level: not the attack's) */
        if (fabsf(rest[k] - fresh[k]) > worst)
            worst = fabsf(rest[k] - fresh[k]);
    snprintf(what, sizeof what, "damped re-strike: the new attack plays at its own level (%.1f dB at the worst)", 
             (double)worst);
    check(what, worst <= 2.5f);

    /* and the tail under it does not jump: with the new attack muted (its gain zeroed after the re-strike) the tail is
     * the only sound, and it must be the tail a re-strike-free render carries on with, faded out over four chunks */
    memset(&hv, 0, sizeof hv);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &hm, 60.0f, 0);
    for (i = 0; i < rs; i += SY_CHUNK)
        hyb_render(&hv, &hw, &sc, &hm, 60.0f, i < SEC * 3 / 10, sig2 + i, SY_CHUNK);
    for (; i < rs + 10 * SY_CHUNK; i += SY_CHUNK)    /* (the damper frozen: nothing else moves) */
        hyb_render(&hv, &hw, &sc, &hm, 60.0f, 1, sig2 + i, SY_CHUNK);
    for (k = 0; k < 10 * SY_CHUNK; k++)
        sig2[rs + k] *= k < 4 * SY_CHUNK ? 1.0f - (float)k / (float)(4 * SY_CHUNK) : 0.0f;
    memset(&hv, 0, sizeof hv);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &hm, 60.0f, 0);
    for (i = 0; i < rs; i += SY_CHUNK)
        hyb_render(&hv, &hw, &sc, &hm, 60.0f, i < SEC * 3 / 10, sig + i, SY_CHUNK);
    hyb_start(&hv, &bs, 60, 100, &hm, 60.0f, 1);     /* the re-strike at the same point */
    hv.gaink = 0.0f;
    for (; i < rs + 10 * SY_CHUNK; i += SY_CHUNK)
        hyb_render(&hv, &hw, &sc, &hm, 60.0f, 1, sig + i, SY_CHUNK);
    after = 0.0f;
    for (k = 0; k < 10 * SY_CHUNK; k++)
        after = fmaxf(after, fabsf(sig[rs + k] - sig2[rs + k]));
    stepb = max_step(sig, rs - 2 * SY_CHUNK, 2 * SY_CHUNK);
    stepa = max_step(sig, rs, 2 * SY_CHUNK);
    snprintf(what, sizeof what,
             "damped re-strike: the old tail is a re-strike-free render's, faded out (%.6f apart, step %.4f vs %.4f)",
             (double)after, (double)stepa, (double)stepb);
    check(what, after <= 1e-5f && stepa <= stepb * 1.5f);

    /* four notes, each let go 0.1 s before the next, and held into the next: the last one's body is as loud as the first's (it
     * was 44 dB under it), of a keyed sound and of a held one, whose tail goes on under the new attack (its motion too) */
    for (k = 0; k < 4; k++) {
        const hyb_set_t *set = k & 1 ? any_set(4) : &bs;
        const int len = (SEC / 2) & ~(SY_CHUNK - 1), note = k & 1 ? 72 : 60;
        memset(&hv, 0, sizeof hv);
        smp_cache_reset(&sc);
        for (i = 0; i < 4 * len; i += SY_CHUNK) {
            if (i % len == 0)
                hyb_start(&hv, set, note, 100, &P0, (float)note, i > 0);
            hyb_render(&hv, &hw, &sc, &P0, (float)note, k > 1 || i % len < SEC * 4 / 10, sig + i, SY_CHUNK);
        }
        after = rms_db(sig, 3 * len + SEC * 3 / 10, SEC / 20) - rms_db(sig, SEC * 3 / 10, SEC / 20);
        snprintf(what, sizeof what, "re-strikes, %s, %s: the fourth note's body is %+.2f dB of the first's",
                 k & 1 ? "held set" : "keyed", k > 1 ? "never let go" : "damped", (double)after);
        check(what, fabsf(after) <= (k & 1 ? 2.0f : 0.1f));
    }
}

/* a keyed re-strike onto another zone: the note's tail is its own zone's, pitch and gain, as a cold note's */
static void voice_restrike_zone_tests(void)
{
    char what[128];
    int i, z1, z2;
    float a, b2;

    hyb_set_t bg;

    z1 = hyb_zone(&bs, 84, 100);
    z2 = hyb_zone(&bs, 36, 100);
    copy_builtin();
    put16(buf + s.zoff[z1] + 10, 600);                /* the tail's zone at +6 dB (the builtin's are all 0) */
    fix_crc();
    check("restrike onto another zone: the +6 dB set parses",
          z2 >= 0 && z1 >= 0 && z1 != z2 && parse(buf, blen, &bg) == 0 && hyb_z_gain(&bg, z1) == 600);
    memset(&hv, 0, sizeof hv);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bg, 84, 100, &P0, 84.0f, 0);
    for (i = 0; i < SEC * 3 / 10; i += SY_CHUNK)
        chunk(sig, i, SEC * 6 / 10, &P0, 84.0f, 1);
    hyb_start(&hv, &bg, 36, 100, &P0, 36.0f, 1);      /* the re-strike, in another zone */
    for (; i < SEC * 6 / 10; i += SY_CHUNK)
        chunk(sig, i, SEC * 6 / 10, &P0, 36.0f, 1);
    a = rms_db(sig, SEC * 45 / 100, SEC * 15 / 100);    /* the tail alone (the new attack is over by then) */

    memset(&hv, 0, sizeof hv);
    smp_cache_reset(&sc);
    for (i = 0; i < SEC * 3 / 10; i += SY_CHUNK)
        ;
    hyb_start(&hv, &bg, 36, 100, &P0, 36.0f, 0);      /* the same note cold, at the same place */
    for (; i < SEC * 6 / 10; i += SY_CHUNK)
        chunk(sig2, i, SEC * 6 / 10, &P0, 36.0f, 1);
    b2 = rms_db(sig2, SEC * 45 / 100, SEC * 15 / 100);
    snprintf(what, sizeof what,
             "restrike onto zone %d from zone %d (+6 dB): the tail is a cold note's (%.2f dB apart)", z2, z1,
             (double)(a - b2));
    check(what, fabsf(a - b2) <= 0.1f);
}

/* a block another engine last wrote is no tail to keep: its bytes are not this voice's state (the tag and h->s say
 * so), and a zeroed block starts afresh, so retrig = 1 on either needs no kept tail */
static void voice_slot_owner_tests(void)
{
    int i;

    memset(&hv, 0, sizeof hv);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);
    for (i = 0; i < SEC / 5; i += SY_CHUNK)
        chunk(sig, i, SEC / 5, &P0, 60.0f, 1);
    memset(&hv, 0, sizeof hv);                        /* (the block zeroed: another engine's last owner) */
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 1);      /* "was sounding", on a block with no tail of its own */
    for (i = 0; i < 4 * SY_CHUNK; i += SY_CHUNK)
        chunk(sig, i, 4 * SY_CHUNK, &P0, 60.0f, 1);
    memset(&hv, 0, sizeof hv);
    smp_cache_reset(&sc);
    hyb_start(&hv, &bs, 60, 100, &P0, 60.0f, 0);      /* the same, a new note */
    for (i = 0; i < 4 * SY_CHUNK; i += SY_CHUNK)
        chunk(sig2, i, 4 * SY_CHUNK, &P0, 60.0f, 1);
    check("slot owner: retrig on a zeroed block renders as a new note",
          memcmp(sig, sig2, 4 * SY_CHUNK * sizeof *sig) == 0);
}

/* the 4x read four samples a group (hyb_read4s) is hyb_read4 sample by sample, bit for bit, from every phase and for
 * every length a call has, and writes nothing past its m; a re-strike's [lo, hi) (hyb_inside) is exactly the samples
 * its guard lets through (bo 2), inside the call's m */
static void read4_tests(void)
{
    float t[SY_CHUNK / 2 + 2], o[SY_CHUNK + 1];
    int same = 1, inside = 1;
    for (int j = 0; j < SY_CHUNK / 2 + 2; j++)      /* (no two alike, both signs) */
        t[j] = sinf(1.7f * (float)j + 0.3f) * (float)(j + 1);
    for (int p = 0; p < 4; p++)
        for (int m = 0; m <= SY_CHUNK; m++) {
            for (int n = 0; n <= SY_CHUNK; n++)
                o[n] = 1e9f;
            hyb_test_read4s(t, 2, p, o, m);
            for (int n = 0; n < m; n++) {          /* sample n at t[2 + (p + n) / 4], phase (p + n) & 3 */
                float r = hyb_test_read4(t, 2 + (p + n) / 4, (p + n) & 3);
                same &= memcmp(&o[n], &r, sizeof r) == 0;
            }
            for (int n = m; n <= SY_CHUNK; n++)
                same &= o[n] == 1e9f;
        }
    check("4x read: four a group is the per-sample read, bit for bit (phases 0..3, 0..64 samples)", same);
    for (int x0 = -8; x0 <= 8; x0++)
        for (int need = 0; need <= SY_CHUNK / 2 + 2; need++)
            for (int m = 0; m <= SY_CHUNK; m++) {
                int lo, hi;
                hyb_test_inside(x0, need, m, &lo, &hi);
                inside &= lo >= 0 && hi <= m;
                for (int n = 0; n < m; n++) {
                    int kk = (n + x0) >> 2;
                    inside &= (n >= lo && n < hi) == (kk - 2 + 2 >= 0 && kk + 3 + 2 < need);
                }
            }
    check("4x read: a re-strike's [lo, hi) is its guard's samples (x0 -8..8, need 0..34, 0..64 samples)", inside);
}

/* the cost: a held voice rendered as the synth calls it (eng_run: SUB, 16 samples a call), in instructions an output
 * sample on the host (macOS only: elsewhere instr_now is a clock). On the FM-1 a host instruction of the synth's DSP
 * costs ~2.7 cycles, so 160 instructions a sample is ~4 points of a core. C4 and C2 have the most partials (12) and 6
 * beatings. */
static void voice_cost_tests(void)
{
#ifdef __APPLE__
    static const int notes[2] = {60, 36};
    char what[128];
    float o[16];
    for (int j = 0; j < 2; j++) {
        uint64_t a;
        double per;
        smp_cache_reset(&sc);
        hyb_start(&hv, &bs, notes[j], 100, &P0, (float)notes[j], 0);
        for (int i = 0; i < SEC / 2; i += 16)        /* (past the attack and the join) */
            hyb_render(&hv, &hw, &sc, &P0, (float)notes[j], 1, o, 16);
        a = instr_now();
        for (int i = 0; i < SEC * 2; i += 16)
            hyb_render(&hv, &hw, &sc, &P0, (float)notes[j], 1, o, 16);
        per = (double)(instr_now() - a) / (double)(SEC * 2);
        snprintf(what, sizeof what, "cost: MIDI %d held, 16 samples a call: %.0f instructions a sample (<= 160)",
                 notes[j], per);
        check(what, per <= 160.0);
    }
#endif
}

/* ---- the keyed family, bit for bit (Review Focus 5): the CRC-32 of 2 s of output (calls of 16, as eng_run makes
 * them), taken from the voice before the held family's change, when HYB_KMAX was 12 — the width it is again, so these
 * are also the values across the one-cap change. The piano's low zones carry 24 partials and play 12; the guitar and the
 * bass are the region's. A changed value means the keyed voice moved */
static uint32_t render_crc(const hyb_set_t *set, int note, int bend_at, int rel_at)
{
    uint32_t c = 0xFFFFFFFFu;
    int n = SEC * 2;
    smp_cache_reset(&sc);
    memset(&hv, 0, sizeof hv);
    hyb_start(&hv, set, note, 100, &P0, (float)note, 0);
    for (int i = 0; i < n; i += 16) {
        float semis = (float)note + (bend_at >= 0 && i >= bend_at ? 2.0f : 0.0f);
        hyb_render(&hv, &hw, &sc, &P0, semis, rel_at < 0 || i < rel_at, sig + i, 16);
    }
    for (int i = 0; i < n; i++) {
        uint8_t b[4];
        memcpy(b, &sig[i], 4);
        for (int k = 0; k < 4; k++)
            c = crc_bits(c, b[k]);
    }
    return ~c;
}

static void keyed_crc_tests(void)
{
    /* (re-pinned 2026-12-17, the cheap-maths sweep: the partials' pitch by qm_exp2_fine, their rotations by qm_res_cos and
     * qm_renorm, their steps by qm_decay -- every CRC moved by design; dsp_hash's note holds the drift. Were 118F1709,
     * 55D92A8A, 616B3FB1, BE71CC17, 47C502CC, AB031D3F, A6027ECE, 64078F7B) */
    static const struct { int id, note, bend_at, rel_at; uint32_t crc; } want[] = {
        {1, 21, -1, -1, 0xCE57C04Bu}, {1, 60, -1, -1, 0xE322DB3Bu}, {1, 65, -1, -1, 0x866CBEE6u},
        {1, 60, SEC / 2, SEC * 6 / 5, 0xAB61C713u}, {2, 52, -1, -1, 0xB9D8A1F1u}, {2, 40, SEC / 2, SEC, 0xBF59D6D0u},
        {3, 33, -1, -1, 0x3F3C7599u}, {3, 28, -1, SEC, 0x2C8634B2u},
    };
    char what[128];
    for (unsigned j = 0; j < sizeof want / sizeof want[0]; j++) {
        hyb_set_t k;
        const hyb_set_t *set = &bs;
        uint32_t got;
        if (want[j].id != HYB_ID_PIANO) {
            uint32_t len = 0, n = 0;
            const uint8_t *adp = 0;
            const uint32_t *ck = 0;
            const uint8_t *rec = instr_find(want[j].id, &len, &adp, &ck, &n);
            if (!rec || hyb_parse(&k, rec, len, adp, ck, n) != 0) {
                check("keyed CRC: the region's set parses", 0);
                continue;
            }
            set = &k;
        }
        got = render_crc(set, want[j].note, want[j].bend_at, want[j].rel_at);
        snprintf(what, sizeof what, "keyed bit for bit: set %d MIDI %d%s%s, 2 s: CRC %08X", want[j].id, want[j].note,
                 want[j].bend_at >= 0 ? " bent" : "", want[j].rel_at >= 0 ? " released" : "", (unsigned)got);
        check(what, got == want[j].crc);
    }
}

/* ---- the held voice (design §5b; the plan's Task 4): HELD_VREC's two zones against the Python twin, the family's
 * cap, and the review's focus: a note held for minutes, a release, a bend over the vibrato, the motion knob */
static hyb_set_t hset;                        /* HELD_VREC over its own attacks */

static void held_start(const hyb_set_t *set, int note, const hyb_par_t *p)
{
    smp_cache_reset(&sc);
    memset(&hv, 0, sizeof hv);
    hyb_start(&hv, set, note, 100, p, (float)note, 0);
}

/* n samples of a held note in calls of 16 (eng_run's), the pitch semis; 0 once it ended */
static int held_run(float *dst, int from, int n, const hyb_par_t *p, float semis, int held)
{
    for (int i = from; i < from + n; i += 16)
        if (!hyb_render(&hv, &hw, &sc, p, semis, held, dst + i, 16))
            return 0;
    return 1;
}

/* the pitch track (cents from f, every 5 ms) of x[from, from + n): the fundamental heterodyned to 0 Hz at f, two
 * one-period boxes (they null every harmonic of f), its phase's step over 5 ms. Returns the points */
static int pitch_track(const float *x, int from, int n, float f, float *cents)
{
    static double br[MAXS], bi[MAXS];
    const int per = (int)(44100.0f / f + 0.5f), hop = 220;
    const double w = 2.0 * M_PI * (double)f / 44100.0;
    double sr = 0.0, si = 0.0, tr = 0.0, ti = 0.0, pr = 0.0, pim = 0.0;
    int m = 0, have = 0;
    for (int i = 0; i < n; i++) {                 /* the first box */
        sr += (double)x[from + i] * cos(w * i), si -= (double)x[from + i] * sin(w * i);
        if (i >= per)
            sr -= (double)x[from + i - per] * cos(w * (i - per)), si += (double)x[from + i - per] * sin(w * (i - per));
        br[i] = sr, bi[i] = si;
    }
    for (int i = 0; i < n; i++) {                 /* the second, and the phase's step every hop */
        tr += br[i], ti += bi[i];
        if (i >= per)
            tr -= br[i - per], ti -= bi[i - per];
        if (i >= 2 * per && (i - 2 * per) % hop == 0) {
            if (have) {
                double d = atan2(ti * pr - tr * pim, tr * pr + ti * pim);
                cents[m++] = (float)(1200.0 * log2(((double)f + d / (2.0 * M_PI) * 44100.0 / hop) / (double)f));
            }
            pr = tr, pim = ti, have = 1;
        }
    }
    return m;
}

/* the vibrato band of a pitch track: what a 300 ms moving average leaves (the slow drift taken off), its std */
static float vib_std(const float *c, int m)
{
    double s = 0.0, s2 = 0.0;
    int k = 0;
    for (int i = 30; i < m - 30; i++, k++) {
        double a = 0.0, v;
        for (int j = i - 30; j < i + 30; j++)
            a += (double)c[j];
        v = (double)c[i] - a / 60.0;
        s += v, s2 += v * v;
    }
    return k > 1 ? (float)sqrt(s2 / k - (s / k) * (s / k)) : 0.0f;
}

/* the vibrato band's frequency (Hz): the track's points minus their 60-point mean (as vib_std takes it), its upward
 * zero crossings interpolated between the two points that straddle each sign change, and the frequency from the first
 * to the last of them ((n - 1) / (t_last - t_first); a point is 220 / 44100 s). Counting whole crossings over 3 s
 * cannot carry the rate's ratios: the fixture's 10 / 19 / 34 put twice the rate at 1.79 */
static float vib_hz(const float *c, int m)
{
    int nc = 0;
    float t0 = 0.0f, t1 = 0.0f, pv = 0.0f, pt = 0.0f;
    for (int i = 30; i < m - 30; i++) {
        double a = 0.0;
        float v, t;
        for (int j = i - 30; j < i + 30; j++)
            a += (double)c[j];
        v = (float)((double)c[i] - a / 60.0), t = (float)i * (220.0f / 44100.0f);
        if (i > 30 && pv < 0.0f && v >= 0.0f) {      /* (an upward crossing: interpolated between the two points) */
            float tx = pt + (t - pt) * (0.0f - pv) / (v - pv);
            if (!nc)
                t0 = tx;
            t1 = tx, nc++;
        }
        pv = v, pt = t;
    }
    return nc > 1 && t1 > t0 ? (float)(nc - 1) / (t1 - t0) : 0.0f;
}

/* the held quiet cut (the plan's Task 5c): a held note never decays, so a held voice cuts a partial only -60 dB under
 * its loudest (HYB_QUIET_HELD), not the keyed -40 dB, and never while its stage 0 still rises (it is judged at its held
 * level). HELD_QREC's harmonic 7 (about 48 dB under) sounds the whole note, as the twin's, its harmonic 8 (about 66 dB
 * under) is cut, its harmonic 9 (joining about 69 dB under, held about 48 dB under) sounds; QREC - QREC0 (all three at
 * level 255) is harmonics 7 and 9 */
static void held_quiet_tests(void)
{
    char what[180];
    static float d[MAXS];
    hyb_set_t q, q0;
    hyb_par_t p = P0;
    int ok = hyb_parse(&q, HELD_QREC, HELD_QREC_LEN, HELD_ADP, HELD_CK, HELD_N) == 0 &&
             hyb_parse(&q0, HELD_QREC0, HELD_QREC0_LEN, HELD_ADP, HELD_CK, HELD_N) == 0, on7 = 0, on8 = 1, on9 = 0,
        n7 = -1, n8 = -1, n9 = -1;
    float worst = 0.0f, wa = 0.0f, wb = 0.0f;
    check("the quiet record (HELD_QREC, HELD_QREC0) parses over the voice's attacks", ok);
    if (!ok)
        return;
    for (int j = 0; j < hyb_z_nk(&q, 0); j++)
        n7 = hyb_p_n(&q, 0, j) == 7 ? j : n7, n8 = hyb_p_n(&q, 0, j) == 8 ? j : n8,
        n9 = hyb_p_n(&q, 0, j) == 9 ? j : n9;
    p.motion = 64;
    held_start(&q0, 60, &p);
    held_run(d, 0, SEC * 41 / 10, &p, 60.0f, 1);
    held_start(&q, 60, &p);
    held_run(sig, 0, SEC * 41 / 10, &p, 60.0f, 1);
    on7 = hyb_on(&hv, n7), on8 = hyb_on(&hv, n8), on9 = hyb_on(&hv, n9);
    for (int i = 0; i < SEC * 41 / 10; i++)
        sig2[i] = sig[i] - d[i];
    for (int k = 0; k < 4; k++) {
        float got = rms_db(sig2, (int)(HELD_AT[k] * 44100.0f + 0.5f), 2205), e = fabsf(got - HELD_QDB[k]);
        if (e >= worst)
            worst = e, wa = got, wb = HELD_QDB[k];
    }
    snprintf(what, sizeof what, "held quiet cut: harmonic 7 (~48 dB under the loudest) still on at 4.1 s, harmonic 8 "
             "(~66 dB under) cut");
    check(what, on7 && !on8);
    snprintf(what, sizeof what, "   ...harmonic 9 (joining ~69 dB under, rising to ~48 dB under) still on at 4.1 s");
    check(what, on9);
    snprintf(what, sizeof what, "   ...harmonics 7 and 9 (QREC - QREC0) 0.5 1 2 4 s within %.3f dB of the twin (%+.2f / "
             "%+.2f)", worst, wa, wb);
    check(what, worst <= 0.1f && wb > -80.0f);
}

/* A released held voice on the one-rate path. No kernel case of Task 1 did: the flute is two-rate at C4 and at A3, and
 * at F4 (note 65) every partial but three sits under HYB_TAIL11, so it takes hyb_seg at 22.05 kHz and its release runs
 * the damper over a held tail (the case the review found missing; its render is tests/fixtures/hybrid_kernel.ref's
 * `fl-f4-release`) */
static void held_one_rate_test(void)
{
    static hyb_set_t f;
    const uint8_t *rec, *adp = 0;
    const uint32_t *ck = 0;
    uint32_t len = 0, n = 0;
    char what[160];
    int end = -1, rel = SEC * 2;

    rec = instr_find(4, &len, &adp, &ck, &n);            /* the flute */
    if (!rec || hyb_parse(&f, rec, len, adp, ck, n) != 0) {
        check("a released held voice on the one-rate path (the flute parses)", 0);
        return;
    }
    held_start(&f, 65, &P0);
    held_run(sig, 0, rel, &P0, 65.0f, 1);
    snprintf(what, sizeof what, "the flute at F4 is held, joined and one-rate (two %d, tail %d)", (int)hv.two,
             (int)hv.tail_on);
    check(what, hv.held == 1 && hv.tail_on == 1 && hv.two == 0);
    for (int i = rel; i < rel + SEC * 3; i += 16)
        if (!hyb_render(&hv, &hw, &sc, &P0, 65.0f, 0, sig + i, 16)) {
            end = i + 16;
            break;
        }
    snprintf(what, sizeof what, "   ...and its release (the damper) ends it within 3 s (%.2f s after the key-up)",
             end > 0 ? (double)(end - rel) / SEC : -1.0);
    check(what, end > 0 && end - rel <= SEC * 3);
}

static void held_voice_tests(void)
{
    char what[160];
    static float trk[4096];
    hyb_par_t p = P0;
    const float f60 = 261.625565f;

    check("the voice's held record parses over its own attacks",
          hyb_parse(&hset, HELD_VREC, HELD_VREC_LEN, HELD_ADP, HELD_CK, HELD_N) == 0 && hyb_held(&hset));
    {                                          /* the cap is the family's */
        hyb_set_t w;
        int z21 = hyb_zone(&bs, 21, 100);
        held_start(&bs, 21, &P0);
        snprintf(what, sizeof what, "the cap: the piano's MIDI 21 zone carries %d partials and plays %d (keyed: %d)",
                 hyb_z_nk(&bs, z21), hv.nk, HYB_KMAX_KEYS);
        check(what, hyb_z_nk(&bs, z21) == 24 && hv.nk == HYB_KMAX_KEYS && !hv.held);
        check("   ...a held zone of 20 carries 20 and plays 12 (HYB_KMAX: the clamp)",
              hyb_parse(&w, HELD_WREC, HELD_WREC_LEN, HELD_ADP, HELD_CK, HELD_N) == 0 &&
              hyb_z_nk(&w, 0) == 20 && (held_start(&w, 60, &P0), hv.nk == HYB_KMAX && hv.held));
        {                                      /* the fixture's contract: the twelve are the fundamental and the seven
                                                * over 3.4 kHz, so the held 22.05 kHz tail is this case's */
            int over = 0;
            for (int q = 0; q < hv.nk; q++)
                over += (float)hyb_p_n(&w, 0, q) * f60 > 3400.0f;
            snprintf(what, sizeof what, "   ...and they are the fundamental and %d over 3.4 kHz (the 22.05 kHz tail)", over);
            check(what, hyb_p_n(&w, 0, 0) == 1 && hv.nk == 12 && over == 7);
        }
        {                                      /* the clamp is a truncation: trimmed to the twelve rows it plays, the
                                                * record renders bit for bit as the twenty-row one does (a set's
                                                * author obeys the cap by trimming the record, so the two must agree) */
            hyb_set_t a, b;
            int ok = hyb_parse(&a, HELD_WREC, HELD_WREC_LEN, HELD_ADP, HELD_CK, HELD_N) == 0 &&
                     hyb_parse(&b, HELD_W12, HELD_W12_LEN, HELD_ADP, HELD_CK, HELD_N) == 0;
            p.motion = 64;
            held_start(&a, 60, &p);
            ok &= held_run(sig, 0, SEC * 2, &p, 60.0f, 1);
            held_start(&b, 60, &p);
            ok &= held_run(sig2, 0, SEC * 2, &p, 60.0f, 1);
            check("   ...and trimmed to its first twelve rows it renders bit for bit the same",
                  ok && hyb_z_nk(&a, 0) == 20 && hyb_z_nk(&b, 0) == 12 && memcmp(sig, sig2, sizeof(float) * SEC * 2) == 0);
        }
    }
    for (int a = 0; a < 3; a++)                /* the twin: every note at every motion, 50 ms windows */
        for (int b = 0; b < 3; b++) {
            float worst = 0.0f, wa = 0.0f, wb = 0.0f;
            p.motion = (uint8_t)HELD_MOTIONS[b];
            held_start(&hset, HELD_NOTES[a], &p);
            held_run(sig, 0, SEC * 41 / 10, &p, (float)HELD_NOTES[a], 1);
            for (int k = 0; k < 4; k++) {
                float got = rms_db(sig, (int)(HELD_AT[k] * 44100.0f + 0.5f), 2205), d = fabsf(got - HELD_DB[a][b][k]);
                if (d >= worst)
                    worst = d, wa = got, wb = HELD_DB[a][b][k];
            }
            snprintf(what, sizeof what, "held: MIDI %d motion %d, 0.5 1 2 4 s within %.3f dB of the twin (%+.2f / %+.2f)",
                     HELD_NOTES[a], HELD_MOTIONS[b], worst, wa, wb);
            check(what, worst <= 0.1f);
        }
    {                                          /* the held 22.05 kHz tail (twelve of twenty partials, seven over 3.4
                                                * kHz) and the 11.025 kHz tail's line (a partial 20 cents under 3,400 Hz) */
        static const char *const nm[2] = {"HELD_WREC (twelve of twenty, 22.05 kHz)", "HELD_EREC (the 3.4 kHz line)"};
        const uint8_t *rec[2] = {HELD_WREC, HELD_EREC};
        const uint32_t len[2] = {HELD_WREC_LEN, HELD_EREC_LEN};
        for (int c = 0; c < 2; c++) {
            hyb_set_t x;
            float worst = 0.0f;
            int ok = hyb_parse(&x, rec[c], len[c], HELD_ADP, HELD_CK, HELD_N) == 0, two;
            p.motion = 64;
            held_start(&x, 60, &p);
            held_run(sig, 0, SEC * 41 / 10, &p, 60.0f, 1);
            two = hv.two;
            for (int k = 0; k < 4; k++)
                worst = fmaxf(worst, fabsf(rms_db(sig, (int)(HELD_AT[k] * 44100.0f + 0.5f), 2205) - HELD_XDB[c][k]));
            snprintf(what, sizeof what, "held: %s MIDI 60 motion 64 within %.3f dB of the twin, %s kHz", nm[c], worst,
                     two ? "11.025" : "22.05");
            check(what, ok && worst <= 0.1f && two == (c == 1));
            if (c == 1) {                      /* the partial on the line: never gated, never a jump */
                float lv[96], med, lo = 1e9f, bound = 0.0f, st;
                int nf = 0;
                for (int i = SEC; i + 2205 <= SEC * 3 && nf < 96; i += SEC / 40)
                    lv[nf++] = band_db(sig, i, 2205, 3300.0f, 3440.0f);
                {
                    float srt[96];
                    memcpy(srt, lv, sizeof(float) * (size_t)nf);
                    for (int a = 1; a < nf; a++)
                        for (int b = a; b > 0 && srt[b] < srt[b - 1]; b--) {
                            float tmp = srt[b];
                            srt[b] = srt[b - 1], srt[b - 1] = tmp;
                        }
                    med = srt[nf / 2];
                }
                for (int i = 0; i < nf; i++)
                    lo = fminf(lo, lv[i]);
                for (int q = 0; q < hyb_z_nk(&x, 0); q++)   /* (each partial's steepest, at its loudest: the flicker
                                                               * at 40 cents, the breath at 3 dB, the pitch 2 % up) */
                    bound += powf(10.0f, (-(float)hyb_p_level(&x, 0, q) * 0.5f +
                                          fminf(6.0f, fabsf((float)hyb_p_flick(&x, 0, q)) * 0.01f * 40.0f) + 3.0f) /
                                         20.0f) *
                             2.0f * (float)M_PI * 261.63f * (float)hyb_p_n(&x, 0, q) * 1.02f / 44100.0f;
                st = max_step(sig, SEC, SEC * 2);
                snprintf(what, sizeof what, "   ...its 3.3-3.44 kHz band over 1-3 s: lowest %+.1f dB of its median, "
                         "largest step %.4f (bound %.4f)", lo - med, st, bound);
                check(what, lo - med >= -3.0f && st <= bound);
            }
        }
        {                                      /* the 22.05 kHz tail held and bent: its vibrato and its rate kept */
            hyb_set_t x;
            float v;
            hyb_parse(&x, HELD_WREC, HELD_WREC_LEN, HELD_ADP, HELD_CK, HELD_N);
            held_start(&x, 60, &p);
            held_run(sig, 0, SEC * 3 / 2, &p, 60.0f, 1);
            held_run(sig, SEC * 3 / 2, SEC * 2, &p, 62.0f, 1);
            v = vib_std(trk, pitch_track(sig, SEC * 2, SEC * 3 / 2, f60 * powf(2.0f, 2.0f / 12.0f), trk));
            snprintf(what, sizeof what, "held 22.05 kHz, bent +2 at 1.5 s: vibrato band %.1f cents after, the tail at "
                     "%.0f Hz, finite", v, (double)hyb_trate(&hv));
            check(what, v > 5.0f && !hv.two && hyb_trate(&hv) == 22050.0f && isfinite(rms_db(sig, SEC * 3, SEC / 2)));
        }
    }
    {                                          /* Review Focus 1: five minutes held */
        double e4 = 0.0, e290 = 0.0;
        int fin = 1, alive = 1;
        static float o[16];
        p.motion = 64;
        held_start(&hset, 60, &p);
        for (long i = 0; i < 300L * SEC; i += 16) {
            alive &= hyb_render(&hv, &hw, &sc, &p, 60.0f, 1, o, 16);
            for (int j = 0; j < 16; j++) {
                fin &= isfinite(o[j]) && fabsf(o[j]) <= 1.0f;
                if (i >= 4L * SEC && i < 14L * SEC)
                    e4 += (double)o[j] * (double)o[j];
                if (i >= 290L * SEC)
                    e290 += (double)o[j] * (double)o[j];
            }
        }
        snprintf(what, sizeof what, "held 300 s: 290-300 s is %+.2f dB of 4-14 s, every sample finite, still sounding",
                 10.0 * log10(e290 / e4));
        check(what, fin && alive && fabs(10.0 * log10(e290 / e4)) <= 1.0);
    }
    {                                          /* Review Focus 2: released, the damper ends it */
        int end = -1;
        p.motion = 64;
        held_start(&hset, 60, &p);
        held_run(sig, 0, SEC * 2, &p, 60.0f, 1);
        for (int i = SEC * 2; i < SEC * 6; i += 16)
            if (!hyb_render(&hv, &hw, &sc, &p, 60.0f, 0, sig + i, 16)) {
                end = i + 16;
                break;
            }
        snprintf(what, sizeof what, "held, released at 2 s (damper 64): over %.2f s later", (double)(end - SEC * 2) / SEC);
        check(what, end > 0 && end - SEC * 2 <= SEC * 3);
    }
    {                                          /* Review Focus 3: a bend keeps the vibrato and the tail's rate */
        int two, m;
        float trate, v;
        p.motion = 64;
        held_start(&hset, 60, &p);
        held_run(sig, 0, SEC * 3 / 2, &p, 60.0f, 1);
        two = hv.two, trate = hyb_trate(&hv);
        held_run(sig, SEC * 3 / 2, SEC * 2, &p, 62.0f, 1);
        m = pitch_track(sig, SEC * 2, SEC * 3 / 2, f60 * powf(2.0f, 2.0f / 12.0f), trk);
        v = vib_std(trk, m);
        snprintf(what, sizeof what, "held, bent +2 at 1.5 s: the vibrato band's std %.1f cents after, the tail at %.0f Hz "
                 "throughout", v, (double)hyb_trate(&hv));
        check(what, v > 5.0f && hv.two == two && hyb_trate(&hv) == trate);
    }
    {                                          /* Review Focus 4: the knob */
        float v0, v64, v127, s64, s127, sst;
        p.motion = 0;
        held_start(&hset, 60, &p);
        held_run(sig, 0, SEC * 3, &p, 60.0f, 1);
        v0 = vib_std(trk, pitch_track(sig, SEC, SEC * 2, f60, trk));
        p.motion = 64;
        held_start(&hset, 60, &p);
        held_run(sig, 0, SEC * 3, &p, 60.0f, 1);
        v64 = vib_std(trk, pitch_track(sig, SEC, SEC * 2, f60, trk));
        s64 = max_step(sig, SEC * 3 / 2, SEC * 3 / 2);
        p.motion = 127;
        held_start(&hset, 60, &p);
        held_run(sig, 0, SEC * 3, &p, 60.0f, 1);
        v127 = vib_std(trk, pitch_track(sig, SEC, SEC * 2, f60, trk));
        s127 = max_step(sig, SEC * 3 / 2, SEC * 3 / 2);
        snprintf(what, sizeof what, "motion 0: the vibrato band's std %.2f cents (straight)", v0);
        check(what, v0 < 1.0f);
        snprintf(what, sizeof what, "motion 127: %.1f cents, %.2fx motion 64's %.1f", v127, v127 / v64, v64);
        check(what, v127 / v64 >= 1.8f && v127 / v64 <= 2.2f);
        p.motion = 64;
        held_start(&hset, 60, &p);
        held_run(sig, 0, SEC * 2, &p, 60.0f, 1);
        p.motion = 127;
        held_run(sig, SEC * 2, SEC, &p, 60.0f, 1);
        sst = max_step(sig, SEC * 3 / 2, SEC * 3 / 2);
        snprintf(what, sizeof what, "motion 64 -> 127 at 2 s: the largest step %.5f (the note's own: %.5f at 64, %.5f "
                 "at 127)", sst, s64, s127);
        check(what, sst <= fmaxf(s64, s127));
    }
    {                                          /* the rate (X1 on a held set, the stretch byte read as one): half to
                                                * twice the record's own, the depth and the notes as they were */
        float r0, r64, r127, d64, d127, s64, s127, sst;
        int fin = 1;
        const int cut = (SEC * 2 + 15) / 16 * 16;   /* (held_run's calls are 16 samples: where its 2 s ends) */
        p.motion = 64;
        p.stretch = 0;
        held_start(&hset, 60, &p);
        held_run(sig, 0, SEC * 41 / 10, &p, 60.0f, 1);
        r0 = vib_hz(trk, pitch_track(sig, SEC, SEC * 2, f60, trk));
        p.stretch = 64;
        held_start(&hset, 60, &p);
        held_run(sig, 0, SEC * 41 / 10, &p, 60.0f, 1);
        {                                      /* (1-3 s of the 4.1 s render: the onset's ramp is out of the estimate) */
            int m = pitch_track(sig, SEC, SEC * 2, f60, trk);
            r64 = vib_hz(trk, m);
            d64 = vib_std(trk, m);
            s64 = max_step(sig, SEC * 19 / 10, SEC / 5);
        }
        p.stretch = 127;
        held_start(&hset, 60, &p);
        held_run(sig, 0, SEC * 41 / 10, &p, 60.0f, 1);
        {                                      /* (the same window: the two rates are compared to each other) */
            int m = pitch_track(sig, SEC, SEC * 2, f60, trk);
            r127 = vib_hz(trk, m);
            d127 = vib_std(trk, m);
            s127 = max_step(sig, SEC * 19 / 10, SEC / 5);
        }
        snprintf(what, sizeof what, "held: rate 127 is %.2fx rate 64's %.2f Hz", r127 / r64, r64);
        check(what, r127 / r64 >= 1.8f && r127 / r64 <= 2.2f);
        snprintf(what, sizeof what, "held: rate 0 is %.2fx rate 64's", r0 / r64);
        check(what, r0 / r64 >= 0.42f && r0 / r64 <= 0.58f);
        snprintf(what, sizeof what, "held: rate 127, the depth kept (%.1f cents, %.1f %% of 64's %.1f)", d127,
                 100.0f * d127 / d64, d64);
        check(what, fabsf(d127 / d64 - 1.0f) <= 0.25f);
        p.motion = 0;                          /* (the rate must not leak into the drift or the breath) */
        held_start(&hset, 60, &p);
        held_run(sig, 0, SEC * 3, &p, 60.0f, 1);
        for (int i = 0; i < SEC * 3; i++)
            fin &= isfinite(sig[i]);
        {
            float v = vib_std(trk, pitch_track(sig, SEC, SEC * 2, f60, trk));
            snprintf(what, sizeof what, "held: motion 0 at rate 127 is straight: the band's std %.2f cents", v);
            check(what, v < 1.0f && fin);
        }
        p.motion = 64;                         /* (the knob mid-note, on a sounding vibrato: no phase jump, and
                                                * the note really speeds up) */
        p.stretch = 64;
        held_start(&hset, 60, &p);
        held_run(sig, 0, cut, &p, 60.0f, 1);
        p.stretch = 127;
        held_run(sig, cut, SEC * 3 - cut, &p, 60.0f, 1);
        {
            float before = vib_hz(trk, pitch_track(sig, SEC, SEC * 9 / 10, f60, trk)),
                  after = vib_hz(trk, pitch_track(sig, SEC * 21 / 10, SEC * 9 / 10, f60, trk));
            snprintf(what, sizeof what, "held: rate 64 -> 127 at 2 s on one note: %.2f Hz before, %.2f Hz after "
                     "(%.2fx)", before, after, after / before);
            check(what, after / before >= 1.8f && after / before <= 2.2f);
        }
        sst = max_step(sig, SEC * 19 / 10, SEC / 5);
        snprintf(what, sizeof what, "held: rate 64 -> 127 at 2 s: the largest step %.5f (steady: %.5f at 64, %.5f "
                 "at 127)", sst, s64, s127);
        check(what, sst <= fmaxf(s64, s127));
        {                                      /* the stretch byte is the rate's alone on a held voice: a record whose b7
                                                * is not 0 is neither retuned by X1 mid-note nor read as a stretch at the
                                                * note's start (HELD_REC's zone carries 3165) */
            hyb_set_t x;
            int ok = hyb_parse(&x, HELD_REC, HELD_REC_LEN, HELD_ADP, HELD_CK, HELD_N) == 0, zi;
            p.motion = 0;
            p.stretch = 64;
            held_start(&x, 60, &p);
            zi = hv.tzi;
            ok &= held_run(sig2, 0, SEC * 3, &p, 60.0f, 1);   /* (the steady note: 64 from its start) */
            held_start(&x, 60, &p);
            ok &= held_run(sig, 0, cut, &p, 60.0f, 1);
            p.stretch = 127;
            ok &= held_run(sig, cut, SEC * 3 - cut, &p, 60.0f, 1);
            snprintf(what, sizeof what, "held: X1 64 -> 127 at 2 s changes no sample (b7 %d, all %d)",
                     hyb_z_b7(&x, zi), SEC * 3);
            check(what, ok && memcmp(sig, sig2, sizeof(float) * SEC * 3) == 0);
            p.stretch = 127;                   /* (and at the note's start, hyb_start's read: the stretch is neutral) */
            held_start(&x, 60, &p);
            ok &= held_run(sig, 0, SEC * 3, &p, 60.0f, 1);
            snprintf(what, sizeof what, "held: X1 127 from the start changes no sample (b7 %d)", hyb_z_b7(&x, zi));
            check(what, ok && hyb_z_b7(&x, zi) == 3165 && memcmp(sig, sig2, sizeof(float) * SEC * 3) == 0);
        }
        {                                      /* the twin, at both ends of the knob */
            for (int i = 0; i < (int)(sizeof HELD_RATES / sizeof HELD_RATES[0]); i++) {
                float worst = 0.0f;
                p.motion = 64;
                p.stretch = HELD_RATES[i];
                held_start(&hset, 60, &p);
                held_run(sig, 0, SEC * 41 / 10, &p, 60.0f, 1);
                for (int k = 0; k < (int)(sizeof HELD_AT / sizeof HELD_AT[0]); k++)
                    worst = fmaxf(worst, fabsf(rms_db(sig, (int)(HELD_AT[k] * 44100.0f + 0.5f), 2205) - HELD_RDB[i][k]));
                snprintf(what, sizeof what, "held: MIDI 60 rate %d, 0.5 1 2 4 s within %.3f dB of the twin",
                         HELD_RATES[i], worst);
                check(what, worst <= 0.1f);
            }
        }
        p.stretch = 64;
    }
    held_quiet_tests();
}

/* ---- the instruments (design §5.2): the real finder over the region's payload (app/instruments.c), one parse a slot, a refusal
 * remembered, and the identity-1/out-of-range path still the hook's then the builtin's */
static int instr_calls;

static const uint8_t *counted(int identity, uint32_t *len, const uint8_t **adp, const uint32_t **ck, uint32_t *n)
{
    instr_calls++;
    return instr_find(identity, len, adp, ck, n);
}

/* a region lacking one identity inside the slots (HYB_INSTR_MAX + 1, the last slot's): since the curated sets
 * (2026-12-09) identities 2..9 fill every slot, so a real one the region lacks no longer exists to ask for */
static const uint8_t *lacking(int identity, uint32_t *len, const uint8_t **adp, const uint32_t **ck, uint32_t *n)
{
    instr_calls++;
    return identity == HYB_INSTR_MAX + 1 ? 0 : instr_find(identity, len, adp, ck, n);
}

static void instr_tests(void)
{
    uint32_t len = 0, n = 0;
    const uint8_t *adp = 0, *rec;
    const uint32_t *ck = 0;
    const hyb_set_t *a, *b;

    rec = instr_find(2, &len, &adp, &ck, &n);
    check("the finder: the region's guitar, identity 2 (a record, its stream, its samples)",
          rec && len >= HYB_HDR && adp && ck && n > 0 && rec[0] == 'H' && rec[1] == 'Y');
    check("   ...and identity 1 answered 0 at once, the builtin never shadowed",
          instr_find(HYB_ID_PIANO, &len, &adp, &ck, &n) == 0);
    /* an identity the region lacks: the region's sets are identities 2..count - 1 (tools/instruments.py's rule; the piano's entry is 1, the tables' 0) */
    check("   ...and an identity the region lacks", instr_find(instr_count() + 2, &len, &adp, &ck, &n) == 0);

    hyb_instr_forget();
    instr_calls = 0;
    hyb_bank_hook_set(counted);
    a = hyb_resolve(2);
    check("an instrument parses once, from the finder (six zones)", a && a->nz == 6 && instr_calls == 1);
    b = hyb_resolve(2);
    check("   ...and the next note is the slot: no hook call, the same set", b == a && instr_calls == 1);
    check("   ...and identity 1 is still the builtin", is_builtin(hyb_resolve(HYB_ID_PIANO)));

    hyb_instr_forget();
    hyb_bank_hook_set(lacking);
    instr_calls = 0;
    check("an identity the region lacks is the exciter", hyb_resolve(HYB_INSTR_MAX + 1) == 0 && instr_calls == 1);
    check("   ...refused once, not retried on the next note", hyb_resolve(HYB_INSTR_MAX + 1) == 0 && instr_calls == 1);
    hyb_bank_hook_set(counted);
    check("an identity past the instruments' slots is the exciter", hyb_resolve(HYB_INSTR_MAX + 2) == 0);

    rec = instr_find(2, &len, &adp, &ck, &n);   /* (the entry is well formed; the record's CRC is not) */
    ((uint8_t *)rec)[29] ^= 1u;
    hyb_instr_forget();
    instr_calls = 0;
    check("a set hyb_parse refuses is the exciter, refused once", hyb_resolve(2) == 0 && instr_calls == 1);
    check("   ...and not retried on the next note", hyb_resolve(2) == 0 && instr_calls == 1);
    ((uint8_t *)rec)[29] ^= 1u;

    hyb_instr_forget();
    instr_calls = 0;
    check("hyb_instr_forget: the region was written, so the next note parses again",
          hyb_resolve(2) != 0 && instr_calls == 1);
    hyb_bank_hook_set(0);
    hyb_instr_forget();
}

/* ---- the render's side (spec 4.6): hyb_lookup writes nothing -- not a parse, not a refusal remembered, not the
 * builtin read -- so two cores can look up one slot at once; hyb_resolve_all, the main loop's, parses every declared
 * set again after a forget, as app_init does at boot */
static uint8_t snap_a[HYB_TEST_CACHE_MAX], snap_b[HYB_TEST_CACHE_MAX];

static void lookup_writes_nothing(void)
{
    const hyb_set_t *g, *p;
    size_t na, nb;

    hyb_instr_forget();
    hyb_bank_hook_set(lacking);               /* (HYB_INSTR_MAX + 1 missing, the rest the region's) */
    g = hyb_resolve(2);                       /* parsed: identity 2 */
    check("lookup: the guitar parsed first (the main loop's resolve)", g && g->nz == 6);
    check("   ...and the last slot's identity refused (the region lacks it)", hyb_resolve(HYB_INSTR_MAX + 1) == 0);
    instr_calls = 0;
    na = hyb_test_cache(snap_a, sizeof snap_a);
    check("lookup: a parsed set is its slot", hyb_lookup(2) == g);
    check("lookup: a missing set (refused) is the exciter", hyb_lookup(HYB_INSTR_MAX + 1) == 0);
    check("lookup: a set past the slots is the exciter", hyb_lookup(HYB_INSTR_MAX + 2) == 0);
    check("lookup: an unparsed set (identity 3) is the exciter, not parsed", hyb_lookup(3) == 0);
    check("lookup: identity 1 is the builtin", is_builtin(hyb_lookup(HYB_ID_PIANO)));
    nb = hyb_test_cache(snap_b, sizeof snap_b);
    check("lookup: the finder never called", instr_calls == 0);
    check("lookup_writes_nothing: no byte of the cache changed (sets, states, builtin)",
          na == nb && na > 0 && !memcmp(snap_a, snap_b, na));
    hyb_test_unread_builtin();                /* (a builtin not read yet: a lookup does not read it either) */
    na = hyb_test_cache(snap_a, sizeof snap_a);
    p = hyb_lookup(HYB_ID_PIANO);
    nb = hyb_test_cache(snap_b, sizeof snap_b);
    check("   ...nor reads an unread builtin (the exciter until hyb_init)",
          p == 0 && na == nb && !memcmp(snap_a, snap_b, na));
    hyb_init();
    check("   ...which hyb_init then parses", is_builtin(hyb_lookup(HYB_ID_PIANO)));
    hyb_bank_hook_set(0);
    check("lookup: no finder bound: a slot is not looked at, the builtin still answers",
          hyb_lookup(2) == 0 && is_builtin(hyb_lookup(HYB_ID_PIANO)));
    hyb_instr_forget();
}

static void resolve_all_after_forget(void)
{
    const hyb_set_t *before[HYB_SETS];
    const uint8_t *rec[HYB_SETS];
    int i, same = 1, gone = 1;

    hyb_instr_forget();
    hyb_bank_hook_set(instr_find);
    check("resolve_all: every declared set parses (boot)",
          hyb_resolve_all() == 1 && hyb_instr_parsed() == (int)HYB_SETS - 1);
    for (i = 1; i < (int)HYB_SETS; i++) {
        before[i] = hyb_lookup((int)HYB_SET_ID[i]);
        rec[i] = before[i] ? before[i]->rec : 0;
        if (!before[i])
            same = 0;
    }
    check("   ...and each looks up as a set", same);
    hyb_instr_forget();
    for (i = 1; i < (int)HYB_SETS; i++)
        if (hyb_lookup((int)HYB_SET_ID[i]))
            gone = 0;
    check("forget: every set is not ready (a lookup is the exciter)", gone && hyb_instr_parsed() == 0);
    check("resolve_all_after_forget: all parse again",
          hyb_resolve_all() == 1 && hyb_instr_parsed() == (int)HYB_SETS - 1);
    for (i = 1; i < (int)HYB_SETS; i++) {
        const hyb_set_t *a = hyb_lookup((int)HYB_SET_ID[i]);
        if (a != before[i] || !a || a->rec != rec[i])
            same = 0;
    }
    check("   ...every declared set looks up as before (its slot, its record)", same);
    check("   ...and the piano stays the builtin", is_builtin(hyb_lookup(HYB_ID_PIANO)));
    hyb_bank_hook_set(lacking);
    hyb_instr_forget();
    check("resolve_all: a declared set the region lacks (the last slot's) says so, the others parse",
          hyb_resolve_all() == 0 && hyb_instr_parsed() == (int)HYB_SETS - 2 && hyb_lookup(HYB_INSTR_MAX + 1) == 0);
    hyb_bank_hook_set(0);
    hyb_instr_forget();
}

/* ---- the set-up's table (voice-path ownership spec 4, Task 8e): hyb_tab_fill copies what hyb_lookup answers for every
 * index a note's E1 can give (a byte: 0..255, identity 1 + it), and hyb_tab_at reads it back as hy_run does -- in four
 * registry states: the builtin parsed with its identity inside the slots (a slot's answer may shadow it), parsed with it
 * past the slots, not parsed (dropped, unread), and no finder bound */
static int tab_agrees(const char *state)
{
    hyb_tab_t tb;
    char what[120];
    int e0, same = 1, at = -1;
    uint32_t g = hyb_gen, got = hyb_tab_fill(&tb);
    for (e0 = 0; e0 <= 255; e0++)
        if (hyb_tab_at(&tb, e0) != hyb_lookup(HYB_ID_PIANO + e0)) {
            same = 0;
            if (at < 0)
                at = e0;
        }
    snprintf(what, sizeof what, "hyb_tab_matches_lookup: %s (first apart: %d)", state, at);
    check(what, same && got == g);
    return same;
}

static void hyb_tab_matches_lookup(void)
{
    hyb_instr_forget();
    hyb_bank_hook_set(lacking);                /* (the region's sets but the last slot's: one slot refused) */
    hyb_resolve_all();
    hyb_test_builtin_id(5);                    /* inside the slots: identity 5 is slot 3's, parsed */
    tab_agrees("the builtin parsed, its identity 5 (a slot's)");
    hyb_test_builtin_id(HYB_INSTR_MAX + 1);    /* the refused slot's identity: the exciter, not the builtin */
    tab_agrees("the builtin parsed, its identity 9 (the refused slot's)");
    hyb_test_builtin_id(HYB_INSTR_MAX + 2);    /* the first identity past the slots */
    tab_agrees("the builtin parsed, its identity 10 (past the slots)");
    hyb_test_builtin_id(256);                  /* E1 255's */
    tab_agrees("the builtin parsed, its identity 256 (past the slots)");
    hyb_test_builtin_id(300);                  /* past every index */
    tab_agrees("the builtin parsed, its identity 300 (no index reaches it)");
    hyb_test_builtin_id(HYB_ID_PIANO);
    tab_agrees("the builtin parsed, its identity 1");
    hyb_test_drop_builtin();
    tab_agrees("the builtin dropped (state -1)");
    hyb_test_builtin_id(HYB_INSTR_MAX + 2);
    tab_agrees("the builtin dropped, its identity past the slots");
    hyb_test_unread_builtin();
    tab_agrees("the builtin unread (state 0), its identity past the slots");
    hyb_test_builtin_id(HYB_ID_PIANO);
    hyb_init();                                /* (parsed again) */
    hyb_bank_hook_set(0);
    tab_agrees("no finder bound");
    hyb_test_builtin_id(HYB_INSTR_MAX + 2);
    tab_agrees("no finder bound, the builtin's identity past the slots");
    hyb_test_builtin_id(HYB_ID_PIANO);
    hyb_instr_forget();
}

/* each store to an input of hyb_lookup moves hyb_gen (the set-up refills its table only when it moved), and the counter
 * stays in 0..0x7FFFFFFF: it never holds UINT32_MAX, the set-up's "never filled" */
static void hyb_gen_bumps(void)
{
    uint32_t g;
#define MOVES(what, stmt) do { g = hyb_gen; stmt; check("hyb_gen_bumps: " what, hyb_gen != g); } while (0)
    MOVES("the setter (a finder)", hyb_bank_hook_set(counted));
    MOVES("the setter (the same finder again)", hyb_bank_hook_set(counted));
    MOVES("the setter (0)", hyb_bank_hook_set(0));
    hyb_bank_hook_set(lacking);
    hyb_instr_forget();
    MOVES("hyb_resolve parsing a slot", hyb_resolve(2));
    MOVES("hyb_resolve refusing a slot", hyb_resolve(HYB_INSTR_MAX + 1));
    MOVES("hyb_instr_forget", hyb_instr_forget());
    MOVES("hyb_test_drop_builtin", hyb_test_drop_builtin());
    MOVES("hyb_test_unread_builtin", hyb_test_unread_builtin());
    MOVES("hyb_init (from unread: parsed)", hyb_init());
    MOVES("hyb_test_builtin_id", hyb_test_builtin_id(HYB_ID_PIANO));
    hyb_test_unread_builtin();
    MOVES("hyb_resolve's hyb_init (from unread)", hyb_resolve(HYB_INSTR_MAX + 2));
    hyb_test_drop_builtin();
    MOVES("hyb_builtin_retry (from dropped: parsed)", hyb_builtin_retry());
    hyb_gen = 0x7FFFFFFFu;
    hyb_instr_forget();
    check("hyb_gen_bumps: the counter wraps inside 0..0x7FFFFFFF (never UINT32_MAX)", hyb_gen == 0u);
#undef MOVES
    hyb_bank_hook_set(0);
    hyb_instr_forget();
}

int main(void)
{
    hyb_builtin_hook = instr_builtin;      /* (the builtin piano is the region's: as app_init sets it) */
    hyb_init();                            /* (the rate codes' table: a voice reads the record's codes through it) */
    parse_tests();
    refusal_tests();
    optional_tests();
    instr_tests();                         /* (before no_builtin_test: the builtin is alive) */
    lookup_writes_nothing();
    resolve_all_after_forget();
    hyb_tab_matches_lookup();
    hyb_gen_bumps();
    stride_tests();
    no_builtin_test();
    builtin_region_tests();
    check("the builtin parses for the voice's tests", parse(HYB_PIANO_REC, HYB_PIANO_REC_LEN, &bs) == 0);
    voice_join_tests();
    region_set_tests();                    /* every region set's own fixture */
    voice_colour_tests();
    voice_tone_hammer_tests();
    voice_damper_tests();
    voice_pedal_tests();
    voice_retrigger_tests();
    voice_bend_tests();
    voice_restrike_edge_test();
    voice_restrike_tests();
    voice_benddown_tests();
    voice_gain_tests();
    voice_prejoin_tests();
    voice_due_tests();
    voice_hammer_tests();
    voice_extreme_tests();
    voice_end_tests();
    voice_misc_tests();
    voice_split_tests();
    voice_fresh_tests();
    voice_tail_rate_test();
    held_decay_test();
    voice_tune_inputs_test();
    voice_restrike_damp_tests();
    voice_restrike_zone_tests();
    voice_slot_owner_tests();
    read4_tests();
    keyed_crc_tests();
    held_one_rate_test();
    held_voice_tests();
    voice_cost_tests();
    printf("%s\n", bad ? "HYBRID TESTS FAILED" : "all hybrid tests passed");
    return bad != 0;
}
