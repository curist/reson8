/* SPDX-License-Identifier: MPL-2.0 */
/* The hybrid engine (hybrid.h): its set parser and resolution, and its voice (hyb_start, hyb_render). The builtin's
 * bytes are the resource region's identity-1 entry (app/instruments.c's instr_builtin, which the app sets as
 * hyb_builtin_hook; tools/gen_hybrid.py's bytes, the set tools/hybrid_cal.py committed); the other sets come from the
 * bank through hyb_bank_hook. */
#include <stddef.h>
#include "hybrid.h"
#include "audit.h"                                 /* HOST_INSTR: the host's hyb_setup_from */
#include "fastmath.h"
#include "qmath.h"                                   /* the audio path's maths: a partial's pitch by the
                                                     * fine exp2 (several factors), its rotation by qm_res_cos */
#include "instr_sets.h"                            /* build/gen: HYB_SETS, HYB_SET_ID (hyb_resolve_all's sets; here,
                                                    * not app.c's, so the host programs binding the finder reach it) */

static hyb_bank_fn hyb_bank_hook;                  /* (hyb_bank_hook_set: the setter moves hyb_gen) */
volatile uint32_t hyb_gen;

hyb_builtin_fn hyb_builtin_hook;

static hyb_set_t hyb_builtin;
static hyb_set_t hyb_exp;                          /* the hook's answer for identity 1 or outside the instruments' range */
static volatile int hyb_builtin_state;             /* 0 unread, 1 parsed, -1 dropped, corrupt or not in the region (the
                                                    * set-up reads it, hyb_tab_fill: hyb_builtin_retry's last store) */
static int hyb_builtin_id;

static void hyb_np_fill(void);                     /* (below: the rate codes' table, filled on the init path) */

/* a store to an input of hyb_tab_fill made: hyb_gen moves after it, behind the compiler barrier hyb_builtin_retry's state
 * uses (the set-up reads the counter first, then the inputs) */
static void hyb_bump(void)
{
    __asm__ volatile("" ::: "memory");
    hyb_gen = (hyb_gen + 1u) & 0x7FFFFFFFu;
}

static const int8_t *volatile hyb_pick_pcm;

void hyb_pick_set(const int8_t *pcm)
{
    hyb_pick_pcm = pcm;
    hyb_bump();
}

void hyb_bank_hook_set(hyb_bank_fn fn)
{
    hyb_bank_hook = fn;
    hyb_bump();
}

/* the instruments' parsed sets, one a slot (design §5.2): indexed by identity - 2, and never reused -- a voice holds its
 * set for its whole life, so there is nothing to evict, no LRU and no walk of the sounding voices. 0 empty, 1 parsed,
 * 2 refused (a set that failed hyb_parse: one parse a boot, not one a note). Written on the main loop only
 * (hyb_resolve, hyb_instr_forget); the set-up reads the state unlocked (hyb_lookup, from hyb_tab_fill), so a parse
 * stores it last */
static hyb_set_t hyb_instr[HYB_INSTR_MAX];
static volatile uint8_t hyb_instr_on[HYB_INSTR_MAX];

/* CRC-32 (IEEE), the record's own field taken as zero: boot-time only, so no table */
static uint32_t crc_bits(uint32_t c, uint8_t b)
{
    c ^= b;
    for (int k = 0; k < 8; k++)
        c = (c >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(c & 1));
    return c;
}

static uint32_t rec_crc(const uint8_t *r, uint32_t len)
{
    uint32_t c = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < len; i++)
        c = crc_bits(c, i >= 28 && i < 32 ? 0 : r[i]);
    return ~c;
}

int hyb_parse(hyb_set_t *s, const uint8_t *rec, uint32_t len, const uint8_t *adp, const uint32_t *ck, uint32_t n)
{
    uint32_t o, ln;
    int nz, i;

    if (!s)
        return HYB_E_ARG;
    *s = (hyb_set_t){0};                            /* (no libc here: the firmware is freestanding) */
    if (!rec || !adp || !ck || len < HYB_HDR)
        return HYB_E_ARG;
    if (rec[0] != 'H' || rec[1] != 'Y' || rec[2] != 'B' || rec[3] != '1')
        return HYB_E_MAGIC;
    nz = rec[8];
    ln = hyb_u32(rec + 24);
    if (rec[9] < HYB_HDR || rec[10] < HYB_ZROW || rec[11] < HYB_PROW || rec[21] < HYB_BROW)
        return HYB_E_STRIDE;
    if (ln < HYB_HDR || ln > len)
        return HYB_E_LEN;
    if (rec_crc(rec, ln) != hyb_u32(rec + 28))
        return HYB_E_CRC;
    if (hyb_u16(rec + 12))                          /* a required flag v1 does not know: refused */
        return HYB_E_FLAGS;
    if (rec[5] != HYB_FAM_KEYS && rec[5] != HYB_FAM_HELD)   /* an unknown family is never played with the wrong model */
        return HYB_E_FAMILY;
    if (rec[5] == HYB_FAM_HELD) {                   /* the held family is minor 1 or later, with its wider zone row */
        if (rec[4] < 1)
            return HYB_E_FAMILY;
        if (rec[10] < HYB_ZROW_HELD)
            return HYB_E_STRIDE;
    }
    if (hyb_u16(rec + 16) != HYB_RATE || hyb_u16(rec + 18) != HYB_PEAK || rec[20] != HYB_XFADE)
        return HYB_E_PINNED;                        /* the voice assumes these (the calibration pins them) */
    if (nz < 1 || nz > HYB_MAX_ZONES)
        return HYB_E_ZONES;
    o = rec[9];
    for (i = 0; i < nz; i++) {
        const uint8_t *z;
        uint32_t nk, nb, off, an, tx, L;

        if (o + rec[10] > ln)
            return HYB_E_LEN;
        z = rec + o;
        nk = z[5], nb = z[6];
        off = hyb_u32(z + 12), an = hyb_u32(z + 16);
        tx = hyb_u16(z + 20), L = hyb_u16(z + 22);
        if (z[0] > z[1] || z[1] > 127 || z[2] > z[3] || z[3] > 127 || z[4] > 127)
            return HYB_E_RANGE;
        if (nk < 1 || nk > HYB_MAX_K)
            return HYB_E_K;
        if (nb > HYB_MAX_BEAT || nb > nk)
            return HYB_E_BEAT;
        if (rec[5] == HYB_FAM_HELD && nb)           /* a held zone declares no beating: the voice's beating and its
                                                     * motion share one union (hyb_voice_t) */
            return HYB_E_BEAT;
        if (off % SMP_BLK)
            return HYB_E_ALIGN;
        if (an < 1 || an > HYB_MAX_ATTACK || off > n || an > n - off)
            return HYB_E_ATTACK;
        if (L < 1 || tx + L != an)
            return HYB_E_RANGE;
        if (o > 0xFFFFu)                            /* (zoff is a u16: refuse, never truncate) */
            return HYB_E_LEN;
        s->zoff[i] = (uint16_t)o;
        o += rec[10];
        if (o + nk * rec[11] + nb * rec[21] > ln)
            return HYB_E_LEN;
        for (uint32_t j = 0; j < nk; j++) {
            const uint8_t *p = rec + o + j * rec[11];
            if (p[0] < 1 || p[7] >= p[8])
                return HYB_E_RANGE;
            if ((int8_t)p[6] < 0)                   /* a rising last stage never ends, and a voice must end */
                return HYB_E_RANGE;
        }
        o += nk * rec[11] + nb * rec[21];
    }
    while (o < ln) {                                /* the extension area: skipped by its length */
        uint32_t e;
        if (o + 4 > ln)
            return HYB_E_LEN;
        e = hyb_u16(rec + o + 2);
        if (o + 4 + e > ln)
            return HYB_E_LEN;
        o += 4 + e;
    }
    s->rec = rec;
    s->len = ln;
    s->nz = (uint8_t)nz;
    s->fam = rec[5];
    s->pick = (uint8_t)(hyb_guitar((int)hyb_u16(rec + 6)) ? hyb_u16(rec + 6) : 0u);
    s->zs = rec[10], s->ps = rec[11], s->bs = rec[21];
    s->atk.adp = adp;
    s->atk.adp2 = 0;
    s->atk.ck = ck;
    s->atk.n = n;
    s->atk.split = n;                            /* (one stream: no second window to run on into) */
    return 0;
}

/* the builtin from the hook into hyb_builtin: 1 when it parsed (hyb_builtin_id set), 0 for no hook, no entry or a refusal */
static int hyb_builtin_load(void)
{
    uint32_t len = 0, n = 0;
    const uint8_t *adp = 0;
    const uint32_t *ck = 0;
    const uint8_t *r = hyb_builtin_hook ? hyb_builtin_hook(&len, &adp, &ck, &n) : 0;

    if (!r || len < HYB_HDR || hyb_parse(&hyb_builtin, r, len, adp, ck, n) != 0)
        return 0;
    hyb_builtin_id = hyb_u16(r + 6);
    return 1;
}

void hyb_init(void)
{
    hyb_np_fill();
    if (hyb_builtin_state)
        return;
    if (hyb_builtin_load()) {
        __asm__ volatile("" ::: "memory");          /* (the id and the set before the state, as the retry does) */
        hyb_builtin_state = 1;
    } else {
        hyb_builtin_state = -1;
    }
    hyb_bump();
}

/* A piano missing at boot, retried on the main loop (app_ui_init: the region may be there now). Only from -1, and a
 * parsed piano is never parsed again: hyb_parse clears its set first and a sounding voice reads it all through its
 * render. The set-up reads hyb_builtin_state with no lock (hyb_tab_fill), so the state is the last store, behind a
 * compiler barrier (the tree's idiom, RING_BARRIER in base/device/audio_ring.c): the set and the id are whole before
 * it reads 1, and until then a note gets the exciter. */
void hyb_builtin_retry(void)
{
    if (hyb_builtin_state != -1)
        return;
    if (!hyb_builtin_load())
        return;
    __asm__ volatile("" ::: "memory");
    hyb_builtin_state = 1;
    hyb_bump();
}

const hyb_set_t *hyb_resolve(int identity)
{
    int slot = identity - 2;
    int inst = hyb_bank_hook && slot >= 0 && slot < HYB_INSTR_MAX;

    if (inst && hyb_instr_on[slot] == 1)
        return &hyb_instr[slot];                    /* parsed once: no hook call, no flash read, no parse */
    if (inst && hyb_instr_on[slot] == 2)
        return 0;                                  /* refused once: the exciter, not retried on every note */
    if (hyb_bank_hook) {
        uint32_t len = 0, n = 0;
        const uint8_t *adp = 0;
        const uint32_t *ck = 0;
        const uint8_t *r = hyb_bank_hook(identity, &len, &adp, &ck, &n);

        if (r && len >= HYB_HDR && hyb_u16(r + 6) == (uint32_t)identity) {   /* (a set of another identity is not this
                                                                              * note's: the builtin may still be) */
            hyb_set_t *dst = inst ? &hyb_instr[slot] : &hyb_exp;
            if (hyb_parse(dst, r, len, adp, ck, n) == 0) {
                if (inst) {
                    __asm__ volatile("" ::: "memory");      /* (the set whole before its state: hyb_builtin_retry's) */
                    hyb_instr_on[slot] = 1;
                    hyb_bump();
                }
                return dst;
            }
        }
        if (inst) {                             /* nothing found, or a record hyb_parse refused: remembered, so a */
            hyb_instr_on[slot] = 2;             /* note on this set costs one call once, not one a note */
            hyb_bump();
        }
    }
    hyb_init();
    if (hyb_builtin_state > 0 && hyb_builtin_id == identity)
        return &hyb_builtin;
    return 0;                                       /* the exciter */
}

/* the set-up's (hyb_tab_fill, the only caller: the render reads the table it fills): what hyb_resolve would answer,
 * from what the main loop parsed, writing nothing -- no hook call, no parse, no refusal remembered, no builtin read
 * (synth_init's hyb_init reads it) -- so it may ask for any slot while the main loop works. A set not parsed (yet, or
 * since a forget) is a miss: the builtin if the identity is its, else the exciter */
const hyb_set_t *hyb_lookup(int identity)
{
    int slot = identity - 2;

    if (hyb_bank_hook && slot >= 0 && slot < HYB_INSTR_MAX) {
        int on = hyb_instr_on[slot];
        if (on == 1)
            return &hyb_instr[slot];
        if (on == 2)
            return 0;                               /* (refused: the exciter, as hyb_resolve answers it) */
    }
    if (hyb_builtin_state > 0 && hyb_builtin_id == identity)
        return &hyb_builtin;
    return 0;
}

/* every declared set but the piano (index 0: the builtin's, which the finder never answers) parsed into its slot, on
 * the main loop: app_init at boot, app_ui_init after a forget, and every host program that binds the finder. 1 when all
 * parsed */
int hyb_resolve_all(void)
{
    int ok = 1;
    for (unsigned i = 1; i < HYB_SETS; i++)
        if (!hyb_resolve((int)HYB_SET_ID[i]))
            ok = 0;
    return ok;
}

void hyb_instr_forget(void)
{
    for (int i = 0; i < HYB_INSTR_MAX; i++)
        hyb_instr_on[i] = 0;
    hyb_bump();
}

uint32_t hyb_tab_fill(hyb_tab_t *t)
{
    const uint32_t g = hyb_gen;
    int i;
    __asm__ volatile("" ::: "memory");              /* (the counter before the inputs: hyb_gen's order) */
    for (i = 0; i <= HYB_INSTR_MAX; i++)
        t->set[i] = hyb_lookup(HYB_ID_PIANO + i);
    if (hyb_builtin_state > 0 && hyb_builtin_id - HYB_ID_PIANO > HYB_INSTR_MAX) {
        t->past_id = hyb_builtin_id;               /* (hyb_lookup's builtin, gated as it gates it: no slot is there) */
        t->past_set = &hyb_builtin;
    } else {
        t->past_id = 0;                            /* (HYB_ID_PIANO + a byte is 1..256: no index reaches 0) */
        t->past_set = 0;
    }
    t->pick = hyb_pick_pcm;
    return g;
}

#ifdef PLAT_HOST
int hyb_instr_parsed(void)                          /* (the host's expect instr_parsed) the sets parsed and kept */
{
    int n = 0;
    for (int i = 0; i < HYB_INSTR_MAX; i++)
        n += hyb_instr_on[i] == 1;
    return n;
}
#endif

int hyb_zone(const hyb_set_t *s, int note, int vel)
{
    int best = -1, bestd = 0;

    if (!s || !s->rec)
        return -1;
    for (int i = 0; i < s->nz; i++) {                /* the zone the note and velocity are in: every note's search, so
                                                      * the row is read in place (hyb_row16's reason) */
        const uint8_t *z = s->rec + s->zoff[i];
        if (note >= z[0] && note <= z[1] && vel >= z[2] && vel <= z[3])
            return i;
    }
    for (int i = 0; i < s->nz; i++) {                /* none: the nearest root's (a tie to the lower) */
        int r = hyb_z_root(s, i), d = r > note ? r - note : note - r;
        if (vel < hyb_z_vlo(s, i) || vel > hyb_z_vhi(s, i))
            continue;
        if (best < 0 || d < bestd || (d == bestd && r < hyb_z_root(s, best)))
            best = i, bestd = d;
    }
    if (best < 0)
        for (int i = 0; i < s->nz; i++) {            /* no layer covers the velocity: ignore it */
            int r = hyb_z_root(s, i), d = r > note ? r - note : note - r;
            if (best < 0 || d < bestd || (d == bestd && r < hyb_z_root(s, best)))
                best = i, bestd = d;
        }
    return best;
}

#ifdef PLAT_HOST
#include <string.h>                                 /* (memcpy: hyb_test_cache) */
void hyb_test_drop_builtin(void)
{
    hyb_builtin_state = -1;
    hyb_bump();
}

void hyb_test_unread_builtin(void)
{
    hyb_builtin_state = 0;
    hyb_bump();
}

void hyb_test_builtin_id(int id)
{
    hyb_builtin_id = id;
    hyb_bump();
}

size_t hyb_test_cache(uint8_t *dst, size_t cap)    /* every byte of the cache, in a fixed order (0: cap too small) */
{
    size_t n = 0;
    int st = hyb_builtin_state;
    uint8_t on[HYB_INSTR_MAX];
#define HYB_SNAP(p, k) do { if (n + (k) > cap) return 0; memcpy(dst + n, (p), (k)); n += (k); } while (0)
    for (int i = 0; i < HYB_INSTR_MAX; i++)
        on[i] = hyb_instr_on[i];
    HYB_SNAP(hyb_instr, sizeof hyb_instr);
    HYB_SNAP(on, sizeof on);
    HYB_SNAP(&hyb_exp, sizeof hyb_exp);
    HYB_SNAP(&hyb_builtin, sizeof hyb_builtin);
    HYB_SNAP(&st, sizeof st);
    HYB_SNAP(&hyb_builtin_id, sizeof hyb_builtin_id);
#undef HYB_SNAP
    return n;
}
#endif

/* ---- the voice (render_record in tools/hybrid_cal.py is the float64 twin: same inputs, same windows) */

#define HYB_FMAX 10000.0f                       /* a phasor runs only below this, at the frequency it plays */
#define HYB_END 4.46683592e-4f                  /* -67 dBFS: the partials' summed level that ends a voice (about
                                                 * -70 dBFS of the engine's output; the mix's gains take it lower). An
                                                 * absolute floor under a rate damper (E4: hyb_dstep), so a note whose own
                                                 * partials have decayed reaches it sooner once the key is let go: a
                                                 * long hold's release is shorter (on the host:
                                                 * 380 ms at a 1 s hold, 60 ms at 13 s, E4 at 64). A held instrument's
                                                 * level does not decay, so its release does not shrink (460 ms at 3 s
                                                 * and 13 s); with the damper off (E4 127) a short hold never reaches
                                                 * this floor, so the amp envelope's own release ends the voice (~940 ms
                                                 * at r 90) -- a long one still does (a struck note's decay crosses it
                                                 * during a 30 s hold, measured) */
#define HYB_QUIET 1e-2f                         /* -40 dB under the loudest partial: a partial stops there for good */
#define HYB_QUIET_HELD 1e-3f                    /* a held voice's: -60 dB (a held note never decays, so a partial
                                                 * 40-60 dB under sounds the whole note: the calibration kept it) */
#define HYB_NP 8.6858896f                       /* nepers a dB */
#define HYB_OUT 44100.0f
#define HYB_TAIL11 3400.0f                      /* Hz: a voice renders its tail at half the rate when at most
                                                 * HYB_TWO_LOST of its partials sit above this */
#define HYB_TWO_LOST 2                          /* the partials a voice may leave out to take the half rate */
#define HYB_FADE 64                             /* SMP_SWITCH: a retrigger's attack fades in over this */
#define HYB_LEAVE (4 * SY_CHUNK)                 /* a keyed sound's old tail fades out over this under a re-strike (5.8 ms),
                                                 * and the new one is made after it: every set joins later (60 ms) */
#define HYB_PIECES (SY_CHUNK / HYB_SUB + 1)      /* the pieces a call of a chunk is cut in, at most */
#define HYB_DAMP_KEEP 1e-3f                     /* -60 dB: a tail the damper has taken this far is no tail to keep */
/* the held family's motion (design §4, §5b): tools/hybrid_held.py's constants (tools/hybrid_cal.py held_motion: the
 * twin) */
#define HYB_HELD_NYQ 0.48f                      /* a held partial bent to this share of the tail's rate: stopped */
#define HYB_FLICK_MAX 6.0f                      /* dB: a partial's flicker, at most this either way (FLICK_MAX_DB) */
#define HYB_WANDER_RATE 0.05f                   /* the breath's wander of the vibrato's rate (WANDER[0]) */
#define HYB_WANDER_DEPTH 0.2f                   /* and of its depth (WANDER[1]) */
#define HYB_MK 0.0472234811f                    /* the motion knob's slew a chunk: 1 - exp(-chunk / 30 ms) */
/* the breath's four noises (n0 the vibrato's rate, n1 its depth, n2 the pitch's drift, n3 the level), each two
 * one-poles at the chunk rate at LP_HZ 0.7, 0.5, 0.4, 0.6 Hz: a = 1 - exp(-2 pi f 64 / 44100), and the factor that
 * makes the cascade unit variance on uniform noise, sqrt(12 (2 - a)^3 / (a (1 + (1 - a)^2))) (tools/hybrid_cal.py
 * noise_coef, in float64) */
static const float hyb_nlp[4] = {0.00636259086f, 0.00454884993f, 0.00364073833f, 0.00545613386f};
static const float hyb_nsc[4] = {86.7180489f, 102.60635f, 114.717458f, 93.6662825f};
/* the tail as two-pole real recurrences, y[n+1] = 2 Re(p) y[n] - |p|^2 y[n-1], four partials a pass:
 * the same partials as phasors turned by p, with 2 multiplies a step instead of 4. A partial's state is then
 * (y[n], y[n-1]) in re/im from the tail's start; where the phasor is needed (a stage's or the pitch's new p, the level
 * check) it is recovered: z = y[n] + i (|p|^2 y[n-1] - y[n] Re p) / Im p */
static inline void hyb_coef(hyb_voice_t *h, int q)
{
    float c = hyb_crot(h, q), s = hyb_srot(h, q);
    h->pk1[q] = 2.0f * c;
    h->pk2[q] = c * c + s * s;
}
static inline void hyb_zget(const hyb_voice_t *h, int q, float *zr, float *zi)
{
    float y = h->re[q], yp = h->im[q], c = hyb_crot(h, q), s = hyb_srot(h, q);
    *zr = y;
    *zi = s != 0.0f ? (h->pk2[q] * yp - y * c) / s : 0.0f;
}
static inline void hyb_zset(hyb_voice_t *h, int q, float zr, float zi)
{
    float c = hyb_crot(h, q), s = hyb_srot(h, q);
    h->re[q] = zr;
    h->im[q] = h->pk2[q] > 0.0f ? (zr * c + zi * s) / h->pk2[q] : 0.0f;
}

/* a partial gone for good: off after the join with its phasor zeroed (the quiet cut, the denormal kill, a held voice's
 * Nyquist). Nothing turns it on again -- hyb_tune's retune keeps such a one off, and hyb_setup runs only before the join
 * -- and no output reads an off partial, so hyb_tune skips its stage, its step and its beating phasor's renormalising
 * (the cell's turn, in the RAM code, still turns it: a test there is no cheaper than the turn) */
static inline int hyb_dead(const hyb_voice_t *h, int q)
{
    return h->tail_on && !hyb_on(h, q) && h->re[q] == 0.0f && h->im[q] == 0.0f;
}

static void hyb_silence(float *out, int m)
{
    for (int n = 0; n < m; n++)
        out[n] = 0.0f;
}

/* a rate code (sgn(v)(2^(|v|/16) - 1) dB/s) into nepers/s */
static float hyb_rate_np(int code)
{
    float r = qm_exp2((float)(code < 0 ? -code : code) * (1.0f / 16.0f)) - 1.0f;
    return (code < 0 ? -r : r) * (1.0f / HYB_NP);
}

/* The record's rate codes as the values a voice reads: a voice keeps the codes (rk) and the one table holds what
 * hyb_rate_np makes of each, so an entry is the very bits the stored field had. Filled once, in hyb_init, by that same
 * function, indexed by the code's own byte (0..127 are codes 0..127, 128..255 are -128..-1): one load, no branch, and a
 * region record's -128 stays in bounds. */
static float hyb_np[256];
static int hyb_np_on;

static void hyb_np_fill(void)
{
    if (hyb_np_on)
        return;
    for (int c = 0; c < 256; c++)
        hyb_np[c] = hyb_rate_np(c < 128 ? c : c - 256);     /* (the code's byte: -128..-1 wrap to 128..255) */
    hyb_np_on = 1;
}

/* a partial's recurrence and a beating one's gain, each through one pointer: the arrays they lie in follow one another
 * in hyb_voice_t, so partial q's are at fixed distances from its first (an index into each array would be an address each,
 * more than the registers hold) */
#define HYB_AT(f, base) ((int)((offsetof(hyb_voice_t, f) - offsetof(hyb_voice_t, base)) / sizeof(float)))
enum { HR_YP = HYB_AT(im, re), HR_K1 = HYB_AT(pk1, re), HR_K2 = HYB_AT(pk2, re), HR_STP = HYB_AT(stp, re),
       HR_CU = HYB_AT(cu, re), HR_SU = HYB_AT(su, re), HR_WGT = HYB_AT(wgt, re), HR_E1 = HYB_AT(e1, re),
       HR_E2 = HYB_AT(e2, re) };
enum { HB_SIN = HYB_AT(bsin, bcos), HB_BR = HYB_AT(br, bcos), HB_BI = HYB_AT(bi, bcos), HB_BR2 = HYB_AT(br2, bcos),
       HB_BI2 = HYB_AT(bi2, bcos), HB_DEP = HYB_AT(bdep, bcos) };
enum { HYB_RE = offsetof(hyb_voice_t, re), HYB_BCOS = offsetof(hyb_voice_t, bcos) };   /* (bytes) */
static inline __attribute__((always_inline)) float *hyb_rec(hyb_voice_t *h, int q)
{
    return (float *)((uintptr_t)h + HYB_RE) + q;
}
static inline __attribute__((always_inline)) float *hyb_beat(hyb_voice_t *h, int b)
{
    return (float *)((uintptr_t)h + HYB_BCOS) + b;
}

/* a partial's stage rate, nepers/s, from the code it keeps: one load, no branch (the table holds both signs, indexed by
 * the code's byte), and exact, because its entry is what hyb_rate_np made of that code */
static inline float hyb_rate(const hyb_voice_t *h, int q, int st)
{
    return hyb_np[(uint8_t)h->rk[q][st]];
}

/* a partial's stage edges (source samples): hyb_setup's two lines, kept as the floats they made. Recomputing them from
 * a record code is a flash read and two multiplies for every partial every chunk (hyb_hold, hyb_stage), and the unit
 * measured that at most of the engine's 4 % the cut had cost */
static inline float hyb_e1(const hyb_voice_t *h, int q)
{
    return h->e1[q];
}
static inline float hyb_e2(const hyb_voice_t *h, int q)
{
    return h->e2[q];
}

/* the colour filter's corner: 1.41 f0 for the softest (velocity 32 and below), opened log-linearly to 10 kHz at
 * velocity 96, and past it by that same slope, so a hard note keeps the little top the law leaves it instead of the
 * bypass the early return used to give at exactly 96 (a two-pole 10 kHz corner is 6 dB down there: one MIDI step
 * made a step in the sound). The filter is a cut, so the top of its range is the raw recording. E2 (tone) below 64
 * adds its own share of the range to the velocity's, at any velocity: 0 the whole of it, the softest's 1.41 f0 (it
 * once scaled the velocity's share, which is none from 96 up, where a step's notes play: it did nothing there) */
#define HYB_COLOUR_OFF 18000.0f                 /* Hz: past this the cut is under a dB where the ear is, so drop it */
static float hyb_corner(float f0, int vel, int tone)
{
    float dark = tone < 64 ? (float)(64 - tone) * (1.0f / 64.0f) : 0.0f;
    float octs = qm_log2(HYB_FMAX / (1.41f * f0)) * fm_minf(1.0f, (float)(96 - vel) * (1.0f / 64.0f) + dark), corner;
    corner = HYB_FMAX * qm_exp2(-octs);
    return corner < HYB_COLOUR_OFF ? corner : 0.0f;
}

/* the tilt, after the colour: v + t (v - lp(v)), lp a one-pole at 1 kHz, so the lows stay and the highs go by 1 + t:
 * t -1 the one-pole alone (6 dB an octave down past 1 kHz), 0 the recording, 4 a shelf 14 dB up. E2 (tone) above 64
 * sets it at any velocity, 127 +4 (below 64 E2 is the colour's, hyb_corner). X4 (the hammer) adds its own on the
 * attack, +-2 at the strike, gone by the join as its gain is; the sum held at -1 or above (below it, the highs would
 * come back inverted). The tail's partials take E2's response at note start, as they take the colour's */
#define HYB_TILT_A 0.13290f                     /* 1 - exp(-2 pi 1000 / 44100): the one-pole's coefficient */
static float hyb_tilt(int tone)
{
    return tone <= 64 ? 0.0f : (float)(tone - 64) * (4.0f / 63.0f);
}

static float hyb_one_pole(float fc) { return qm_coef(2.0f * FM_PI * fc / HYB_OUT); }

/* the same two-pole response at hz: what a partial gets at note start (its level and its phase) */
static void hyb_colour_at(float hz, float a, float *cr, float *ci)
{
    float w = hz / HYB_OUT, c, s;                                     /* (turns) */
    qm_sin_res_cos(w, &s, &c);
    float dr = 1.0f - (1.0f - a) * c, di = (1.0f - a) * s, den = dr * dr + di * di;
    float hr = a * dr / den, hi = -a * di / den;
    *cr = hr * hr - hi * hi;
    *ci = 2.0f * hr * hi;
}

/* the damper: 100 dB/s to MIDI 24, rising to 150 at 36 and up (E4 scales it: 127 none, 64 as measured) */
static float hyb_sigma(int note)
{
    return note <= 24 ? 100.0f : note >= 36 ? 150.0f : 100.0f + 50.0f * (float)(note - 24) * (1.0f / 12.0f);
}

/* A zone's row and a partial's are read in place where a note starts: this file's note code is built for size
 * (tools/size_fns.py), where every accessor (hyb_z_*, hyb_p_*) is a call, two with its hyb_u16. These two are not */
static inline __attribute__((always_inline)) uint32_t hyb_row16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}
static inline __attribute__((always_inline)) uint32_t hyb_row32(const uint8_t *p)
{
    return hyb_row16(p) | (hyb_row16(p + 2) << 16);
}

static float hyb_zone_f0(const hyb_set_t *s, int zi)
{
    const uint8_t *z = hyb_zrow(s, zi);
    return 440.0f * qm_exp2_fine((float)((int)z[4] - 69) * (1.0f / 12.0f) +
                             (float)(int16_t)hyb_row16(z + 8) * (1.0f / 12000.0f));
}

static float hyb_partial_hz(const hyb_set_t *s, int zi, int q, float stretch, float f0)
{
    float n = (float)hyb_p_n(s, zi, q), b = (float)hyb_z_b7(s, zi) * 1e-7f;
    return n * f0 * qm_sqrt_fine(1.0f + b * stretch * n * n) *
           qm_exp2_fine((float)hyb_p_dev(s, zi, q) * (1.0f / 1200.0f));
}

/* partial q's played frequency as the last tune left it (not stored: it is a pure function of the last retune's
 * pitch ratio and stretch, and only the set-up reads it) */
static float hyb_hz(const hyb_voice_t *h, int q)
{
    return hyb_partial_hz(h->s, h->tzi, q, h->stretch_was, h->f0) * h->rho_was;
}

/* keeping partial b's beating rate (Hz, not scaled by rho) as the record's 0.03 Hz code says it: not stored (it is
 * the same bytes for every note of the set, and only the join and a retune read it) */
static inline float hyb_brate(const hyb_voice_t *h, int b)
{
    return (float)hyb_b_rate(h->s, h->tzi, b) * 0.03f;
}

/* the stage a partial is in: 0 below its t1, 1 below its t2, 2 after (source samples) */
static void hyb_stage(hyb_voice_t *h, int q, float tsrc)
{
    float e1 = hyb_e1(h, q), e2 = hyb_e2(h, q);
    h->pst[q] = tsrc < e1 ? 0 : tsrc < e2 ? 1 : 2;
}

static void hyb_step(hyb_voice_t *h, int q)
{
    float zr = 0.0f, zi = 0.0f;
    if (h->tail_on)
        hyb_zget(h, q, &zr, &zi);                    /* (the phasor under the old p) */
    h->stp[q] = qm_decay(hyb_rate(h, q, h->pst[q]) * h->decayk * (h->held ? 1.0f : h->rho) * (1.0f / hyb_trate(h)));
    hyb_coef(h, q);
    if (h->tail_on)
        hyb_zset(h, q, zr, zi);
}

/* the tail at the join, j0 tail samples in (a fractional one when t_x/rho is not a whole sample) */
static float hyb_hgain(const hyb_voice_t *h, int q);
static void hyb_tail_begin(hyb_voice_t *h, float j0)
{
    const float sr = h->held ? 1.0f : h->rho;        /* (a held tail's stages run in the record's time) */
    for (int q = 0; q < h->nk; q++) {
        if (!hyb_on(h, q))
            continue;
        {
            /* (j0: source samples, the record's rate) */
            const float hz = hyb_partial_hz(h->s, h->tzi, q, h->stretch_was, h->f0);
            float ph = hz * h->rho_was * (1.0f / HYB_RATE22) * j0;       /* (turns; the pitch as the last tune left it) */
            float cp, sp, r = h->re[q], m = h->im[q];
            float e = 0.0f;
            qm_sin_res_cos(ph, &sp, &cp);
            h->re[q] = r * cp - m * sp;
            h->im[q] = r * sp + m * cp;
            /* the envelope at the first sample: its stages up to t_x + rho*j0 */
            {
                float t = h->ts0 + sr * j0;
                float e1 = hyb_e1(h, q), e2 = hyb_e2(h, q);
                float r0 = hyb_rate(h, q, 0), r1 = hyb_rate(h, q, 1), r2 = hyb_rate(h, q, 2);
                float lo = h->ts0, hi = e1 > lo ? e1 : lo;
                float term = r0 * (t < lo ? 0.0f : t > hi ? hi - lo : t - lo);
                lo = hi, hi = e2 > lo ? e2 : lo;
                term += r1 * (t > lo ? (t > hi ? hi - lo : t - lo) : 0.0f);
                lo = hi;
                term += r2 * (t > lo ? t - lo : 0.0f);
                e = term * (1.0f / HYB_RATE22);      /* the envelope's clock is in seconds */
            }
            e = qm_exp(-e * h->decayk);             /* (the envelope at the join: the phasor's magnitude from here) */
            if (h->held) {
                e *= hyb_hgain(h, q);                /* (and a held partial's flicker and breath, this chunk's) */
                h->hz[q] = hz;
            }
            h->re[q] *= e;
            h->im[q] *= e;
            hyb_stage(h, q, h->ts0 + sr * j0);
            hyb_step(h, q);
        }
    }
    for (int b = 0; b < h->nb; b++) {
        float ph = hyb_brate(h, b) * j0 * (1.0f / HYB_RATE22);        /* (turns) */
        qm_sin_res_cos(ph, &h->bi[b], &h->br[b]);
        h->br2[b] = h->br[b] * h->bcos[b] - h->bi[b] * h->bsin[b];
        h->bi2[b] = h->br[b] * h->bsin[b] + h->bi[b] * h->bcos[b];
    }
    h->cell0 = h->tk;                                /* (the cell grid starts at the join's first sample) */
    h->tsrc = h->ts0 + sr * j0;
    for (int q = 0; q < h->nk; q++)                  /* (the phasors become their last two samples) */
        hyb_zset(h, q, h->re[q], h->im[q]);
    h->tail_on = 1;
    h->edge = -1.0f;                                 /* (the next chunk's hyb_tail_move finds it) */
}

/* a beating phasor's turn, at a cell's end */
static inline __attribute__((always_inline)) void hyb_turn(float *b)
{
    const float r = b[HB_BR2], m = b[HB_BI2], c = b[0], s = b[HB_SIN];
    b[HB_BR] = r, b[HB_BI] = m;
    b[HB_BR2] = r * c - m * s;
    b[HB_BI2] = r * s + m * c;
}

/* the join at tail sample k: what is left of the set-up (a join sooner than its pace), then the tail's start */
static void hyb_setup(hyb_voice_t *h, int q);
static inline void hyb_join(hyb_voice_t *h, int k)
{
    const float j0 = (float)k - h->tstart;
    while (h->ready < h->nk)
        hyb_setup(h, h->ready++);
    hyb_tail_begin(h, (j0 > 0.0f ? j0 : 0.0f) * hyb_ssrc(h));   /* (source samples) */
}

/* n tail samples at the tail's rate into t, the partials as two-pole recurrences: the beating ones first, two a
 * pass, then the plain ones three a pass (independent chains: the FM-1's float latency), each t[i] summed in the
 * partials' order from 0.0f. The loops take two samples a pass to an end pointer, the second sample's y[n + 2] made
 * into the older state's register (the roles swap, no moves): every sample is the expression it was, so how the
 * partials and the samples are grouped into passes moves no bit. A beating partial's gain follows the voice's own cell
 * grid, never a block's bounds: off is t[0]'s place in its cell, the phasor is turned once at each cell's end, and the
 * gain ramps across the cell between the two turns, so a cell a call cuts in two carries on rather than restarting. A
 * pass goes through all its cells, its recurrences in registers from one to the next */
static inline __attribute__((always_inline)) void hyb_beats(hyb_voice_t *h, int qa, int qb, float *x, int n, int off,
                                                            int cell, float icell, int two)
{
    float *ra = hyb_rec(h, qa), *rb = hyb_rec(h, qb), *ba = hyb_beat(h, qa), *bb = hyb_beat(h, qb);
    float y1 = ra[0], p1 = ra[HR_YP], y2 = 0.0f, p2 = 0.0f;
    const float k1 = ra[HR_K1], l1 = ra[HR_K2];
    float k2 = 0.0f, l2 = 0.0f;
    if (two)
        y2 = rb[0], p2 = rb[HR_YP], k2 = rb[HR_K1], l2 = rb[HR_K2];
    for (;;) {
        const float da = ba[HB_DEP], db = two ? bb[HB_DEP] : 0.0f;
        float g1 = 1.0f + da * ba[HB_BI], dg1 = (1.0f + da * ba[HB_BI2] - g1) * icell, g2 = 0.0f, dg2 = 0.0f;
        int len = cell - off, i = off;
        const int ends = len <= n;
        if (two)
            g2 = 1.0f + db * bb[HB_BI], dg2 = (1.0f + db * bb[HB_BI2] - g2) * icell;
        if (!ends)
            len = n;
        n -= len;
        /* (a piece of a cell climbs from the cell's start, not from the piece's: so a cell the call cuts in two cannot
         * move a gain. The first piece starts mid-cell only after a cut, and climbing costs an add a sample it skips) */
        for (; i >= 4; i -= 4) {
            g1 += dg1, g2 += dg2, g1 += dg1, g2 += dg2;
            g1 += dg1, g2 += dg2, g1 += dg1, g2 += dg2;
        }
        for (; i > 0; i--)
            g1 += dg1, g2 += dg2;
        for (const float *e = x + (len & ~1); x < e; x += 2) {
            float n1 = k1 * y1 - l1 * p1, n2 = k2 * y2 - l2 * p2;
            x[0] = two ? (x[0] + y1 * g1) + y2 * g2 : x[0] + y1 * g1;
            g1 += dg1, g2 += dg2;
            p1 = k1 * n1 - l1 * y1, p2 = k2 * n2 - l2 * y2;
            x[1] = two ? (x[1] + n1 * g1) + n2 * g2 : x[1] + n1 * g1;
            g1 += dg1, g2 += dg2;
            y1 = p1, p1 = n1, y2 = p2, p2 = n2;
        }
        if (len & 1) {
            float n1 = k1 * y1 - l1 * p1, n2 = k2 * y2 - l2 * p2;
            x[0] = two ? (x[0] + y1 * g1) + y2 * g2 : x[0] + y1 * g1;
            p1 = y1, y1 = n1, p2 = y2, y2 = n2;
            x++;
        }
        if (ends) {
            hyb_turn(ba);
            if (two)
                hyb_turn(bb);
        }
        if (!n)
            break;
        off = 0;
    }
    ra[0] = y1, ra[HR_YP] = p1;
    if (two)
        rb[0] = y2, rb[HR_YP] = p2;
}
static void hyb_tail_block(hyb_voice_t *h, float *t, int n, int off)
{
    const int cell = h->two ? 16 : 32;               /* (the tail samples a chunk of output holds) */
    const float icell = h->two ? (1.0f / 16.0f) : (1.0f / 32.0f);
    const uint32_t plain = 0xFFFFFFFFu >> h->nb;     /* (the partials past the beating ones, the lowest) */
    uint32_t set = h->on & ~plain;

    if (h->held || h->edge != HYB_NO_EDGE) {         /* the tail's clock: source samples a tail sample, two at the half
                                                      * rate (a held tail's stages run in the record's time). A keyed
                                                      * tail with no stage left reads it no more */
        const float d = (h->held ? 1.0f : h->rho) * hyb_ssrc(h);
        float c = h->tsrc;
        int i = n;
        for (; i >= 4; i -= 4)
            c += d, c += d, c += d, c += d;
        for (; i > 0; i--)
            c += d;
        h->tsrc = c;
    }
    {
        float *z = t;
        int i = n;
        for (; i >= 4; i -= 4, z += 4)
            z[0] = 0.0f, z[1] = 0.0f, z[2] = 0.0f, z[3] = 0.0f;
        for (; i > 0; i--)
            *z++ = 0.0f;
    }
    while (set) {                                    /* the beating ones, two a pass */
        const int a = hyb_take(&set);
        if (!set) {
            hyb_beats(h, a, a, t, n, off, cell, icell, 0);
            break;
        }
        hyb_beats(h, a, hyb_take(&set), t, n, off, cell, icell, 1);
    }
    set = ~h->on & ~plain;                           /* (an off partial's phasor turns too: a bend may bring it back) */
    if (set && off + n >= cell)
        do {
            float *b = hyb_beat(h, hyb_take(&set));
            for (int i = off + n; i >= cell; i -= cell)
                hyb_turn(b);
        } while (set);
    set = h->on & plain;
    while (set) {
        float *a = hyb_rec(h, hyb_take(&set)), *b, *c;
        float y1 = a[0], p1 = a[HR_YP], y2, p2, y3, p3;
        const float a1 = a[HR_K1], b1 = a[HR_K2];
        float *x = t;
        const float *e = t + (n & ~1);
        if (!set) {
            for (; x < e; x += 2) {
                float n1 = a1 * y1 - b1 * p1;
                x[0] += y1;
                p1 = a1 * n1 - b1 * y1;
                x[1] += n1;
                y1 = p1, p1 = n1;
            }
            if (n & 1) {
                float n1 = a1 * y1 - b1 * p1;
                x[0] += y1;
                p1 = y1, y1 = n1;
            }
            a[0] = y1, a[HR_YP] = p1;
            break;
        }
        b = hyb_rec(h, hyb_take(&set));
        y2 = b[0], p2 = b[HR_YP];
        const float a2 = b[HR_K1], b2 = b[HR_K2];
        if (!set) {
            for (; x < e; x += 2) {
                float n1 = a1 * y1 - b1 * p1, n2 = a2 * y2 - b2 * p2;
                x[0] = (x[0] + y1) + y2;
                p1 = a1 * n1 - b1 * y1, p2 = a2 * n2 - b2 * y2;
                x[1] = (x[1] + n1) + n2;
                y1 = p1, p1 = n1, y2 = p2, p2 = n2;
            }
            if (n & 1) {
                float n1 = a1 * y1 - b1 * p1, n2 = a2 * y2 - b2 * p2;
                x[0] = (x[0] + y1) + y2;
                p1 = y1, y1 = n1, p2 = y2, y2 = n2;
            }
            a[0] = y1, a[HR_YP] = p1, b[0] = y2, b[HR_YP] = p2;
            break;
        }
        c = hyb_rec(h, hyb_take(&set));
        y3 = c[0], p3 = c[HR_YP];
        const float a3 = c[HR_K1], b3 = c[HR_K2];
        for (; x < e; x += 2) {
            float n1 = a1 * y1 - b1 * p1, n2 = a2 * y2 - b2 * p2, n3 = a3 * y3 - b3 * p3;
            x[0] = ((x[0] + y1) + y2) + y3;
            p1 = a1 * n1 - b1 * y1, p2 = a2 * n2 - b2 * y2, p3 = a3 * n3 - b3 * y3;
            x[1] = ((x[1] + n1) + n2) + n3;
            y1 = p1, p1 = n1, y2 = p2, p2 = n2, y3 = p3, p3 = n3;
        }
        if (n & 1) {
            float n1 = a1 * y1 - b1 * p1, n2 = a2 * y2 - b2 * p2, n3 = a3 * y3 - b3 * p3;
            x[0] = ((x[0] + y1) + y2) + y3;
            p1 = y1, y1 = n1, p2 = y2, y2 = n2, p3 = y3, y3 = n3;
        }
        a[0] = y1, a[HR_YP] = p1, b[0] = y2, b[HR_YP] = p2, c[0] = y3, c[HR_YP] = p3;
    }
}

/* Eight unpitched contacts cut before the notes in Meta Steel Guitar (tools/hybrid_pick.py).
 * The centre is the original recording. Each side brings up a different group of four.
 * Voice age advances on poly starts. Mono re-strikes keep that age, so count them here.
 * A deterministic sequence keeps the two render cores independent. */
void hyb_pick_start(hyb_pick_t *p, const hyb_voice_t *h, int id, int knob, uint32_t age)
{
    if (h->retrig && p->now.step && p->now.pos >= 0)
        p->old = p->now;
    else
        p->old.step = 0;
    p->strike = h->retrig ? p->strike + 1 : age;
    p->now.step = 0;
    if (h->exc || !hyb_guitar(id) || knob == 64)
        return;

    uint32_t r = (p->strike + 31u * h->note) * 2654435761u;
    float touch = (float)h->vel * (1.0f / 127.0f);
    float amount = knob < 64 ? (float)(64 - knob) / 64.0f : (float)(knob - 64) / 63.0f;
    /* A slower, softer contact on nylon. Harder strokes travel faster. Keep the
     * contact close to its own rate even at the ends of the keyboard. */
    float speed = (id == HYB_ID_STEEL ? 0.90f : 0.80f) + 0.22f * touch +
                  fm_clampf((float)(h->note - 55) * 0.004f, -0.08f, 0.10f) +
                  (float)((int)((r >> 16) & 255u) - 128) * 0.0008f;
    p->now.step = (uint16_t)(32768.0f * speed);
    p->now.take = (uint16_t)((r >> 30) + (knob > 64 ? 4u : 0u));
    /* Place the end of contact at the first strong string transient. Milliseconds
     * to |sample| >= 0.1 on the six roots at velocity 96, rounded. Follow the
     * recording's initial pitch ratio, bounded even on a deep downward glide.
     * A take longer than that lead starts with the note and overlaps the pluck. */
    static const uint8_t onset[2][6] = {{13, 27, 3, 19, 10, 16}, {54, 46, 44, 14, 28, 27}};
    int ms = h->zi < 6 ? onset[id == HYB_ID_STEEL][h->zi] : 0;
    float at = fm_minf(0.090f * HYB_OUT, (float)ms * (0.001f * HYB_RATE22) / h->ainc);
    int length = knob < 64 ? HYB_PICK_SHORT : HYB_PICK_LONG;
    p->now.pos = (int32_t)fm_minf(0.0f, (float)length * 65536.0f - at * (float)p->now.step);
    p->now.gain = (id == HYB_ID_STEEL ? 0.0030f : 0.0022f) * amount * touch *
                  (0.42f + (float)(((r >> 8) ^ (r >> 20)) & 255u) * 0.0030f);
}

static inline void hyb_contact(hyb_contact_t *c, const int8_t *pcm, float *out, int m, uint32_t fade)
{
    int k = c->take;
    const int8_t *x = pcm + (k < 4 ? k * HYB_PICK_SHORT : 4 * HYB_PICK_SHORT + (k - 4) * HYB_PICK_LONG);
    int32_t end = ((k < 4 ? HYB_PICK_SHORT : HYB_PICK_LONG) - 1) << 16;
    int32_t pos = c->pos;
    int j = 0;
    if (pos < 0) {
        if (pos + m * c->step <= 0) {
            c->pos = pos + m * c->step;
            return;
        }
        for (; pos < 0; j++)
            pos += c->step;
    }
    for (; j < m; j++) {
        float a = x[pos >> 16], b = x[(pos >> 16) + 1];
        float y = a + (b - a) * ((float)(pos & 65535u) * (1.0f / 65536.0f));
        out[j] += y * c->gain * (fade ? (float)fade * (1.0f / HYB_FADE) : 1.0f);
        pos += c->step;
        if (pos >= end || (fade && !--fade)) {
            c->step = 0;
            break;
        }
    }
    c->pos = pos;
}

void hyb_pick_mix(hyb_pick_t *p, const int8_t *pcm, float *out, int m, uint32_t i)
{
    if (!pcm) {
        p->now.step = p->old.step = 0;
        return;
    }
    if (p->now.step)
        hyb_contact(&p->now, pcm, out, m, 0);
    if (p->old.step && i < HYB_FADE)
        hyb_contact(&p->old, pcm, out, m, HYB_FADE - i);
}

/* a zone row's pitch ratio at semis */
static float hyb_row_ratio(const uint8_t *z, float semis)
{
    return qm_exp2_fine((semis - (float)(int)z[4]) * (1.0f / 12.0f) -
                        (float)(int16_t)hyb_row16(z + 8) * (1.0f / 12000.0f));
}

/* a knob's factor, 2^((v - 64) k): exactly 1 at the middle, as qm_exp2 is there (of +0, on the host and the device) */
static float hyb_knob2(int v, float k)
{
    return v == 64 ? 1.0f : qm_exp2((float)(v - 64) * k);
}

/* a kept tail's weight under a re-strike, g the new attack's hand-over (0..1). A held sound's partials do not decay: its tail is
 * the new note's body too, and rises to full as the attack hands over to it (left at the damper's level, each note of a mono
 * line was quieter than the last). A keyed one's have decayed, so it only fades out, and hyb_tail_new makes the note its own */
static inline __attribute__((always_inline)) float hyb_kept(const hyb_voice_t *h, float g)
{
    if (h->held)
        return h->k_tw + (1.0f - h->k_tw) * g;
    return h->i < HYB_LEAVE ? h->k_tw * (1.0f - (float)h->i * (1.0f / (float)HYB_LEAVE)) : 0.0f;
}

/* a new tail, of the attack's zone: the attack's ratio and gain are its own. At a note's start, or (hyb_retuned) once a keyed
 * sound's old one has faded out under a re-strike */
static void __attribute__((noinline)) hyb_tail_new(hyb_voice_t *h, const hyb_par_t *p, int motion)
{
    const hyb_set_t *s = h->s;
    const uint8_t *z = hyb_zrow(s, h->zi);
    h->tzi = h->zi;
    h->f0 = hyb_zone_f0(s, h->zi);
    h->stretch_was = -1.0f;                          /* (no stretch: the next tune makes the ratios again) */
    h->rho = h->rho_was = h->rt_was = hyb_row_ratio(z, h->semis_was);
    h->t_gain = h->gaink;
    {                                                /* the cap is the families': both play HYB_KMAX (12) today; the
                                                      * branch stays as the invariant a -D variant would vary */
        int cap = h->held ? HYB_KMAX : HYB_KMAX_KEYS;
        h->nk = (uint8_t)(z[5] < cap ? z[5] : cap);
    }
    h->nb = z[6];
    h->tk = 0;
    h->tpos = 0.0f;
    for (int j = 0; j < HYB_TH; j++)
        h->th[j] = 0.0f;
    h->tsrc = h->ts0;
    h->two = 0, h->rated = 0;                        /* (the first tune chooses the tail's rate, and makes tstart) */
    h->tail_on = 0;
    h->lvl = 1.0f;
    h->k_tail = 0;
    if (h->held) {                                   /* the motion starts with the tail (a kept one carries it on) */
        h->mc = 0;
        h->vph = 0.0f;
        h->mk = (float)motion * (1.0f / 64.0f);
        h->mv = h->mb = 0.0f;
        for (int i = 0; i < 4; i++) {
            h->nx[i] = (uint32_t)h->note * 4u + (uint32_t)i + 1u;   /* (a chord's notes move apart) */
            h->ny1[i] = h->ny2[i] = 0.0f;
        }
    }
    /* the partials are set up before the join (hyb_due), not here: none is heard before the join */
    h->ready = h->owed = 0;
    h->on = 0;
    h->st_stretch = h->held ? 64 : p->stretch;       /* (a held voice's stretch is neutral: X1 is its vibrato's rate) */
    h->st_rho = h->rho;
    h->step_rho = -1.0f;
    {
        const uint8_t *r = z + s->zs + (uint32_t)z[5] * s->ps;   /* (hyb_brow: rate, depth) */
        for (int b = 0; b < h->nb; b++, r += s->bs) {
            h->bdep[b] = (float)(int)r[1] * (1.0f / 255.0f) * 0.6f * (float)motion * (1.0f / 64.0f);
            h->br[b] = 1.0f;                         /* (its turn and its next cell's: the first chunk's retune) */
            h->bi[b] = 0.0f;
        }
    }
}

void hyb_start(hyb_voice_t *h, const hyb_set_t *s, int note, int vel, const hyb_par_t *p, float semis, int retrig)
{
    int zi = s ? hyb_zone(s, note, vel) : -1;
    /* a felt voice's tail is here to keep; the tag and h->s say whose it is (a block another engine last wrote has
     * its own bytes), so the bounds are checked too */
    int keep = retrig && s && h->tag == HYB_TAG && h->live && h->s == s && h->nk > 0 && h->nk <= HYB_KMAX &&
               h->nb <= HYB_MAX_BEAT && h->zi < s->nz && h->tzi < s->nz;
    const float damp_was = h->damp;                  /* (a re-strike of a released voice: the damper's level) */
    float tail_was = damp_was;                       /* (and its tail's) */
    const uint8_t *z;                                /* the attack's zone row */
    float rho;

    h->k_n = 0;                                      /* (with k_tail 0 too, nothing reads the other k_ fields) */
    if (keep) {
        const int again = h->retrig && h->k_tail;    /* (struck again with a kept tail still on its way) */
        h->k_g0 = 1.0f;
        h->k_tail = h->tail_on;                      /* (a tail that has not started is no sound to keep) */
        if (h->apos < (float)h->an) {                /* a re-strike inside the attack: 64 samples of it fade out */
            float g0 = (h->apos - h->ts0) * h->gl, hk = (h->ts0 - h->apos) * h->glr;
            h->k_g0 = g0 < 0.0f ? 0.0f : g0 > 1.0f ? 1.0f : g0;
            hk = hk > 1.0f ? 1.0f : hk < 0.0f ? 0.0f : hk;
            hk = hk * (2.0f - hk);
            h->k_ham = (1.0f + (h->hammerk - 1.0f) * hk) * damp_was;
            h->k_tilt = h->tilt + h->htilt * hk;
            h->k_lt = h->lt;
            h->k_apos = h->apos, h->k_lp1 = h->lp1, h->k_lp2 = h->lp2, h->k_fc = h->fc;
            h->k_gain = h->gaink, h->k_ainc = h->ainc;
            h->k_off = h->zoff, h->k_an = h->an, h->k_n = HYB_FADE;
        }
        tail_was *= again ? hyb_kept(h, h->k_g0) : h->k_g0;
    } else
        h->k_tail = 0;
    h->tag = HYB_TAG;
    h->retrig = (uint8_t)keep;
    h->live = 1;
    h->rel = 0;
    h->i = 0;
    h->tune_at = 0;                                  /* (the first render tunes) */
    h->dstep_k = HYB_NO_KNOB;                        /* (the damper's step follows the note) */
    h->note = (uint8_t)(note < 0 ? 0 : note > 127 ? 127 : note);
    h->vel = (uint8_t)(vel < 0 ? 0 : vel > 127 ? 127 : vel);
    h->damp = 1.0f;
    h->lp1 = h->lp2 = h->lt = 0.0f;
    h->apos = 0.0f;
    /* X4's hammer: the strike's gain, x1/8 .. x8 (64 x1), and its tilt (hyb_tilt) */
    h->hammerk = hyb_knob2(p->hammer, 3.0f / 64.0f);
    h->tilt = hyb_tilt(p->tone);
    h->htilt = (float)((int)p->hammer - 64) * (2.0f / 64.0f);
    if (h->htilt < -1.0f - h->tilt)
        h->htilt = -1.0f - h->tilt;
    h->decayk = hyb_knob2(p->decay, 2.0f / 64.0f);
    h->decay_was = p->decay;
    h->s = s;
    /* the damper across a re-strike: it is off again, and a kept tail carries on from the level the damper left it at, so
     * nothing steps (hyb_kept). A tail the damper has taken below -60 dB is no sound to keep: that
     * re-strike starts a fresh tail (nothing audible is cut) */
    if (keep && h->k_tail && tail_was <= HYB_DAMP_KEEP)
        h->k_tail = 0;
    h->k_tw = tail_was;
    h->k_mot = p->motion;
    h->tzi = (uint8_t)(keep && h->k_tail ? h->tzi : (zi < 0 ? 0 : zi));   /* (a tail that never sounded is a new one) */
    if (zi < 0) {                                    /* no set, or no zone: the exciter */
        h->exc = 1;
        h->live = 1;
        h->held = 0;
        h->zi = 0;
        h->nk = h->nb = 0;
        h->tail_on = 0;
        h->tk = 0;
        h->tpos = 0.0f;
        h->fc = 0.0f;
        {
            float nf = 440.0f * qm_exp2((float)(h->note - 69) * (1.0f / 12.0f));
            float c = hyb_corner(nf, h->vel, p->tone);
            if (c > 0.0f)
                h->fc = hyb_one_pole(c);
        }
        h->exn = (uint32_t)(0.008f * HYB_OUT);
        h->exseed = 0x6D2B79F5u + (uint32_t)h->note * 2654435761u + (uint32_t)h->vel;
        h->gaink = (float)h->vel * (1.0f / 127.0f);
        return;
    }
    h->exc = 0;
    h->zi = (uint8_t)zi;
    h->held = (uint8_t)hyb_held(s);
    if (h->held && h->decayk > 1.0f)                 /* (its stages are a swell to where it holds: more of it is only louder,
                                                      * without a limit) */
        h->decayk = 1.0f;
    z = hyb_zrow(s, zi);
    h->zoff = hyb_row32(z + 12);                     /* (hyb_z_off, hyb_z_n) */
    h->an = hyb_row32(z + 16);
    h->gaink = qm_db2lin((float)(int16_t)hyb_row16(z + 10) * 0.01f);
    rho = hyb_row_ratio(z, semis);
    h->ainc = rho * (HYB_RATE22 / HYB_OUT);
    h->ts0 = (float)(int)hyb_row16(z + 20);          /* the join's source time (samples) */
    {
        const float lsrc = (float)(int)hyb_row16(z + 22), lh = fm_minf(lsrc, h->ts0 > 1.0f ? h->ts0 : 1.0f);
        h->gl = 1.0f / lsrc;
        h->glr = lh == lsrc ? h->gl : 1.0f / lh;     /* (zone 27's L runs past its t_x) */
    }
    {
        float f0 = hyb_zone_f0(s, zi), fc = hyb_corner(f0, h->vel, p->tone);
        h->fc = fc > 0.0f ? hyb_one_pole(fc) : 0.0f;
        if (!h->k_tail)                              /* (a kept tail has joined: that word is its cell0) */
            h->f0 = f0;
    }
    h->semis_was = semis;                            /* (hyb_tune's ratios at this pitch, by its own expressions: its
                                                      * first chunk makes them again only at another pitch) */
    h->stretch_was = -1.0f;                          /* (no stretch: the first chunk retunes) */
    if (h->k_tail) {                                 /* the tail goes on exactly where it was, only the attack restarts:
                                                      * nk, nb and t_gain are its own zone's still, which the attack's
                                                      * may not be (a keyed one only to its fade's end: hyb_tail_new) */
        h->rho = h->rho_was = h->rt_was = hyb_row_ratio(hyb_zrow(s, h->tzi), semis);
        return;
    }
    hyb_tail_new(h, p, p->motion);
}

/* partial q, set up as hyb_start and the chunks' tunes since would have left it (hyb_due says when). Before the join a partial's state is remade from scratch by each tune that touches it, from the voice's values
 * alone: its start (st_stretch, st_rho, fc), the last retune (rho_was, stretch_was) and the last step (step_decayk,
 * step_rho; the stage is the join's, tsrc = ts0). So it is computed here in one go, the same bits */
static void hyb_setup(hyb_voice_t *h, int q)
{
    const hyb_set_t *s = h->s;
    const uint8_t *r = hyb_prow(s, h->tzi, q);
    const float st = (float)(int)h->st_stretch * (1.0f / 64.0f);
    float hz = hyb_partial_hz(s, h->tzi, q, st, h->f0) * h->st_rho;
    {                                                /* hyb_start's */
        float level = (float)(int)r[1], phase = (float)(int)r[2];
        float cr = qm_db2lin(-level * 0.5f), ci, ph = phase * (1.0f / 256.0f);   /* (turns) */
        h->rk[q][0] = (int8_t)r[4];
        h->rk[q][1] = (int8_t)r[5];
        h->rk[q][2] = (int8_t)r[6];
        h->e1[q] = fm_maxf((float)(int)r[7] * 0.01f * HYB_RATE22, h->ts0);
        h->e2[q] = fm_maxf((float)(int)r[8] * 0.01f * HYB_RATE22, h->e1[q]);
        {
            float sp, cp;
            qm_sin_res_cos(ph, &sp, &cp);
            ci = cr * sp;
            cr *= cp;
        }
        if (h->fc > 0.0f) {
            float hr, hi;
            hyb_colour_at(hz, h->fc, &hr, &hi);
            {
                float nr = cr * hr - ci * hi;
                ci = cr * hi + ci * hr;
                cr = nr;
            }
        }
        if (h->tilt != 0.0f) {                       /* E2's tilt: 1 + t (1 - H), H the one-pole's response */
            float w = hz / HYB_OUT, b = 1.0f - HYB_TILT_A;                 /* (turns) */
            float cw, sw;
            qm_sin_res_cos(w, &sw, &cw);
            float dr = 1.0f - b * cw, di = b * sw, den = dr * dr + di * di;
            float gr = 1.0f + h->tilt * (1.0f - HYB_TILT_A * dr / den), gi = h->tilt * HYB_TILT_A * di / den;
            float nr = cr * gr - ci * gi;
            ci = cr * gi + ci * gr;
            cr = nr;
        }
        h->re[q] = cr;
        h->im[q] = ci;
        h->wgt[q] = qm_sqrt(cr * cr + ci * ci);
    }
    {                                                /* the last retune's (hyb_tune) */
        float cw, sw;
        if (h->stretch_was != st || h->rho_was != h->st_rho)   /* (a pitch or a stretch moved since) */
            hz = hyb_hz(h, q);
        qm_sin_res_cos(hz / hyb_trate(h), &sw, &cw);
        float u = qm_renorm(cw * cw + sw * sw);
        hyb_on_set(h, q, hz < (h->two ? HYB_TAIL11 : HYB_FMAX));
        h->cu[q] = cw * u;
        h->su[q] = sw * u;
    }
    hyb_stage(h, q, h->tsrc);                        /* the last step's (hyb_step) */
    h->stp[q] = qm_decay(hyb_rate(h, q, h->pst[q]) * h->step_decayk * (h->held ? 1.0f : h->step_rho) *
                        (1.0f / hyb_trate(h)));
    hyb_coef(h, q);
}

/* A note's partials come due HYB_SETUP a chunk before the join (none is heard before it), so a chord's start does not set
 * up all of them in one block; the join sets up what is left. At each chunk's turn, before its tune: the first
 * HYB_SETUP_FROM chunks only count (owed), so the block a note starts in, a song's slowest, runs none of it, and the
 * chunk after them sets up all that is owed: hyb_tune sums their levels there (every fourth chunk). A decay knob that
 * moves before then brings them forward: a step that rounds to 1 is made again at each chunk's decay (hyb_tune), so it
 * has to be there for the chunk that moves */
#define HYB_SETUP 2
#ifndef PLAT_HOST
#define HYB_SETUP_FROM 4
#else
HOST_INSTR static uint32_t hyb_setup_from = 4;                /* (the host's: 0 sets up each chunk what it owes, the order the wait
                                                    * must not be heard against: hybrid_test.c voice_due_tests) */
#define HYB_SETUP_FROM hyb_setup_from
void hyb_test_setup_from(int chunks) { hyb_setup_from = (uint32_t)chunks; }
#endif
static void __attribute__((noinline)) hyb_due(hyb_voice_t *h, const hyb_par_t *p)
{
    if (h->i >= HYB_SETUP_FROM * SY_CHUNK || p->decay != h->decay_was)
        while (h->ready < h->owed && h->ready < h->nk)
            hyb_setup(h, h->ready++);
    h->owed += HYB_SETUP;
}

/* ---- the held family's motion (design §4, §5b; tools/hybrid_cal.py held_motion and _render_held are the twin).
 * Once a chunk: the vibrato and the breath's drift are a bend the voice makes itself (hyb_seg adds hyb_motion's cents
 * to the note's semitones and hyb_tune retunes past half a cent, as for a bend), and each partial's level is set to its
 * envelope times its flicker and breath (hyb_hold). Out of line, in the flash: a keyed voice never calls them */

/* a held partial's gain this chunk: its flicker (flick x the pitch's offset, clamped) and the breath, tilted up the
 * partials by bright */
static inline float hyb_hgain_at(const hyb_voice_t *h, const uint8_t *row, float bright, int q)
{
    float f = fm_clampf((float)(int8_t)row[9] * 0.01f * h->mv, -HYB_FLICK_MAX, HYB_FLICK_MAX);
    float tilt = h->nk > 1 ? bright * (float)q / (float)(h->nk - 1) : 0.0f;
    return qm_db2lin(f + h->mb * (1.0f + tilt));
}
static float hyb_hgain(const hyb_voice_t *h, int q)
{
    return hyb_hgain_at(h, hyb_prow(h->s, h->tzi, q), (float)hyb_z_bright(h->s, h->tzi) * (1.0f / 32.0f), q);
}

/* this chunk's motion: the vibrato (its onset's envelope, its rate and depth wandering with the breath, the knob's
 * depth slewed), the drift and the breath's level into mv and mb; the noises step after they are read (all 0 at the
 * start, so the tail's rate is chosen at the note's own pitch). The pitch's offset, semitones.
 * On a held voice X1 is the vibrato's rate: the stretch byte read that way (2^((X1 - 64) / 64) of the record's own,
 * exactly 1 at 64, the presets'), so it is live and phase-continuous (vph's increment, never latched at the start). A
 * keyed voice never gets here; its X1 stays hyb_partial_hz's stretch */
static float __attribute__((noinline)) hyb_motion(hyb_voice_t *h, const hyb_par_t *p)
{
    const hyb_set_t *s = h->s;
    const int z = h->tzi;
    const float dt = (float)SY_CHUNK / HYB_OUT, t = (float)h->mc * dt;
    const float on = (float)hyb_z_onset(s, z) * 0.01f, full = (float)hyb_z_full(s, z) * 0.01f;
    const float rk = p->stretch == 64 ? 1.0f : qm_exp2((float)((int)p->stretch - 64) * (1.0f / 64.0f));
    float n[4], env;
    for (int i = 0; i < 4; i++)
        n[i] = h->ny2[i] * hyb_nsc[i];
    env = full > on ? fm_clampf((t - on) / (full - on), 0.0f, 1.0f) : t >= full ? 1.0f : 0.0f;
    h->mk += ((float)p->motion * (1.0f / 64.0f) - h->mk) * HYB_MK;   /* (a knob's step, lock or LFO: no click) */
    h->mv = env * (float)hyb_z_vdepth(s, z) * 0.25f * h->mk * (1.0f + HYB_WANDER_DEPTH * n[1]) * qm_sin_turns(h->vph) +
            (float)hyb_z_slowc(s, z) * 0.05f * n[2];
    h->mb = (float)hyb_z_slowdb(s, z) * 0.02f * n[3];
    h->vph += (float)hyb_z_vrate(s, z) * 0.05f * rk * (1.0f + HYB_WANDER_RATE * n[0]) * dt;
    h->vph -= fm_floorf(h->vph);                     /* (wrapped: a note held for minutes keeps its precision) */
    for (int i = 0; i < 4; i++) {
        float u;
        h->nx[i] = h->nx[i] * 1664525u + 1013904223u;
        u = (float)(h->nx[i] >> 8) * (1.0f / 16777216.0f) - 0.5f;
        h->ny1[i] += hyb_nlp[i] * (u - h->ny1[i]);
        h->ny2[i] += hyb_nlp[i] * (h->ny1[i] - h->ny2[i]);
    }
    h->mc++;
    return h->mv * 0.01f;
}

/* each sounding partial's magnitude set to what it should be now: |c| (wgt) x its stages' envelope at tsrc x this
 * chunk's gain. Setting it, not stepping it by a ratio, is what holds a note for minutes: a last rate of 0 turns the
 * phasor by |p|^2 = 1 to the float's rounding, and every retune rounds again; this takes both away once a chunk */
static void __attribute__((noinline)) hyb_hold(hyb_voice_t *h)
{
    const float t = h->tsrc, ts0 = h->ts0, decayk = h->decayk;
    const float bright = (float)hyb_z_bright(h->s, h->tzi) * (1.0f / 32.0f);
    const uint8_t *rows = hyb_prow(h->s, h->tzi, 0);  /* (each partial's row, read in place) */
    const uint32_t ps = h->s->ps;
    for (uint32_t set = h->on; set;) {
        const int q = hyb_take(&set);
        float *r = hyb_rec(h, q);
        const float zr = r[0], stp = r[HR_STP], c = r[HR_CU] * stp, d = r[HR_SU] * stp;
        const float zi = d != 0.0f ? (r[HR_K2] * r[HR_YP] - zr * c) / d : 0.0f;   /* (hyb_zget) */
        float a = qm_sqrt(zr * zr + zi * zi), lo, hi, term;
        if (a <= 0.0f)
            continue;
        /* (hyb_tail_begin's envelope, at tsrc) */
        lo = ts0, hi = r[HR_E1] > lo ? r[HR_E1] : lo;
        term = hyb_rate(h, q, 0) * (t < lo ? 0.0f : t > hi ? hi - lo : t - lo);
        lo = hi, hi = r[HR_E2] > lo ? r[HR_E2] : lo;
        term += hyb_rate(h, q, 1) * (t > lo ? (t > hi ? hi - lo : t - lo) : 0.0f);
        lo = hi;
        term += hyb_rate(h, q, 2) * (t > lo ? t - lo : 0.0f);
        a = r[HR_WGT] * qm_exp(-term * (1.0f / HYB_RATE22) * decayk) *
            hyb_hgain_at(h, rows + (uint32_t)q * ps, bright, q) / a;
        r[0] *= a;
        r[HR_YP] *= a;
    }
}

/* the tail's rate, once for the voice (its first tune): 11.025 kHz when at most HYB_TWO_LOST of its partials would sit
 * above HYB_TAIL11. Most are far from the line, so a bound on hyb_partial_hz's factors settles them without its root
 * and its exponential: 2^(dev / 1200) of a signed byte is 0.9287 .. 1.0761, and the root is 1 .. 1 + half its term;
 * the 1.08 and 0.92 below hold those with 0.3 % to spare, far over the maths' errors. The scan stops at the partial
 * that settles the answer (the record's order is by strength, not by pitch). The beating's turn a cell depends on the
 * record and this rate alone, so it is made here too */
static int hyb_lost(const hyb_voice_t *h, int q, float stretch, float f0, float rt)
{
    const float n = (float)hyb_p_n(h->s, h->tzi, q), hz = n * f0 * rt;
    const float x = (float)hyb_z_b7(h->s, h->tzi) * 1e-7f * stretch * n * n;
    if (hz * 1.08f * (1.0f + 0.5f * x) < HYB_TAIL11)
        return 0;
    return hz * 0.92f > HYB_TAIL11 || hyb_partial_hz(h->s, h->tzi, q, stretch, f0) * rt > HYB_TAIL11;
}
static void __attribute__((noinline)) hyb_tail_rate(hyb_voice_t *h, float stretch, float rt)
{
    const float f0 = h->f0;                          /* (a tail with no rate yet has not joined) */
    int lost = 0;
    for (int q = 0; q < h->nk && lost <= HYB_TWO_LOST; q++)
        lost += hyb_lost(h, q, stretch, f0, rt);
    h->two = lost <= HYB_TWO_LOST ? 1 : 0;
    h->rated = 1;
    h->tstart = (h->ts0 - h->apos) / (h->rho * hyb_ssrc(h));   /* (the join, in the tail's own samples: apos is 0 at a
                                                      * note's start) */
    for (int b = 0; b < h->nb; b++)                  /* (a cell's step: the gain is ramped, the phasor turned once) */
        qm_sin_res_cos(hyb_brate(h, b) / hyb_trate(h) * (float)(h->two ? 16 : 32), &h->bsin[b], &h->bcos[b]);   /* (turns) */
}

/* partial q's rotation a tail sample at hz */
static inline __attribute__((always_inline)) void hyb_turned(hyb_voice_t *h, int q, float hz, float trate)
{
    float cw, sw, u;
    qm_sin_res_cos(hz / trate, &sw, &cw);
    u = qm_renorm(cw * cw + sw * sw);                /* (of unit length: the magnitude is the decay's) */
    h->cu[q] = cw * u;
    h->su[q] = sw * u;
}

/* a held tail bent to rho_was. It keeps the partials it joined with (its vibrato crosses the line every cycle: re-gating
 * would chatter and bring a frozen phase back); only a pitch near the tail's Nyquist cuts one, for good, as the quiet cut
 * does. So those that sound are all there is to bend */
static void __attribute__((noinline)) hyb_bend(hyb_voice_t *h)
{
    const float trate = hyb_trate(h), rho = h->rho_was;
    for (uint32_t set = h->on; set;) {
        const int q = hyb_take(&set);
        const float hz = h->hz[q] * rho;
        float zr, zi;
        if (hz >= HYB_HELD_NYQ * trate) {
            hyb_on_set(h, q, 0), h->re[q] = h->im[q] = 0.0f;
            continue;
        }
        hyb_zget(h, q, &zr, &zi);
        hyb_turned(h, q, hz, trate);
        hyb_coef(h, q);
        hyb_zset(h, q, zr, zi);
    }
}

/* the first nq partials' rotations at rho_was and stretch_was, after either moved (a held tail's: hyb_bend) */
static void __attribute__((noinline)) hyb_retune(hyb_voice_t *h, int nq)
{
    const float f0 = h->tail_on ? hyb_zone_f0(h->s, h->tzi) : h->f0;
    const float fmax = h->two ? HYB_TAIL11 : HYB_FMAX, trate = hyb_trate(h);
    for (int q = 0; q < nq; q++) {
        float hz = hyb_partial_hz(h->s, h->tzi, q, h->stretch_was, f0) * h->rho_was;
        float zr = 0.0f, zi = 0.0f;
        hyb_on_set(h, q, hz < fmax && !(h->tail_on && h->re[q] == 0.0f && h->im[q] == 0.0f));
        if (h->tail_on)
            hyb_zget(h, q, &zr, &zi);
        hyb_turned(h, q, hz, trate);
        hyb_coef(h, q);
        if (h->tail_on)
            hyb_zset(h, q, zr, zi);
    }
    if (h->tail_on)                                  /* (before the join no phasor turns: hyb_tail_begin makes them) */
        for (int b = 0; b < h->nb; b++) {
            h->br2[b] = h->br[b] * h->bcos[b] - h->bi[b] * h->bsin[b];   /* (the next cell's, from this one's) */
            h->bi2[b] = h->br[b] * h->bsin[b] + h->bi[b] * h->bcos[b];
        }
}

/* hyb_tune's inputs moved (the pitch, the decay or the stretch knob; a note's first chunk moves the stretch: hyb_start's
 * stretch_was): the ratios, the tail's rate and the rotations made from them. 1 when every partial steps this chunk */
static int __attribute__((noinline)) hyb_moved(hyb_voice_t *h, const hyb_par_t *p, float semis, float stretch)
{
    const int moved = semis != h->semis_was;
    int redo = 0;

    if (moved) {
        const float ra = hyb_row_ratio(hyb_zrow(h->s, h->zi), semis);
        h->semis_was = semis;
        h->rt_was = h->tzi == h->zi ? ra : hyb_row_ratio(hyb_zrow(h->s, h->tzi), semis);
        h->ainc = ra * (HYB_RATE22 / HYB_OUT);       /* the attack: its own zone's pitch */
    }
    const float rt = h->rt_was;
    if (!h->rated)
        hyb_tail_rate(h, stretch, rt);
    if (p->decay != h->decay_was && !h->held) {     /* (a held voice keeps its note's: hyb_hold's envelope is made
                                                      * with it, and the glide was stepped with it) */
        h->decayk = qm_exp2((float)((int)p->decay - 64) * (2.0f / 64.0f));
        h->decay_was = p->decay;
    }
    if (stretch != h->stretch_was || (moved && fm_fabsf(qm_log2(rt / h->rho_was)) > 0.5f / 1200.0f)) {
        const int nq = h->tail_on ? h->nk : h->ready;   /* (before the join: the partials set up so far) */
        h->rho_was = rt;
        h->stretch_was = stretch;
        if (h->held && h->tail_on)
            hyb_bend(h);
        else if (nq)
            hyb_retune(h, nq);
    }
    if (rt != h->rho) {
        h->rho = rt;
        if (!h->held)                                /* (a held voice's steps are the record's time: they stay) */
            redo = 1;                                /* (the steps scale with the pitch: redo them; stp keeps its
                                                      * value, so the turn a step reads before it is the one the
                                                      * field held) */
        h->step_rho = -1.0f;
    }
    if (h->step_rho < 0.0f) {                        /* (every partial steps this chunk: hyb_setup's inputs) */
        h->step_decayk = h->decayk;
        h->step_rho = h->rho;
    }
    return redo;
}

/* the level's chunk, every fourth (by the sample, so a call's length does not move it) */
static inline int hyb_level_turn(const hyb_voice_t *h) { return ((h->i / SY_CHUNK) & 3u) == 0; }

/* what moves by itself once the tail sounds, a chunk: the stages (redo: every partial steps), at the level's turn the
 * level, the denormal kill and the quiet cut, then the beating phasors' length. Out of hyb_tune, so that a chunk before
 * the join touches none of it */
static void __attribute__((noinline)) hyb_tail_move(hyb_voice_t *h, int redo)
{
    const int lv = hyb_level_turn(h);
    float lvl = 0.0f, top = 0.0f;
    float la[HYB_MAX_K];                         /* (each partial's level, for the cut below) */
    float edge = HYB_NO_EDGE;
    /* no level due, no step to redo and no partial at the end of its stage: nothing in the loop would move */
    const int all = lv || (redo && !h->held) || !(h->tsrc < h->edge);
    for (int q = all ? 0 : h->nk; q < h->nk; q++) {
        int was = h->pst[q];
        float a = 0.0f;
        if (hyb_dead(h, q)) {                    /* (its stage, step and level are read by nothing again) */
            if (lv)
                la[q] = 0.0f;
            continue;
        }
        if (lv) {
            float zr, zi;
            hyb_zget(h, q, &zr, &zi);
            a = qm_sqrt(zr * zr + zi * zi);
        }
        hyb_stage(h, q, h->tsrc);
        if (h->pst[q] != was || ((h->stp[q] == 1.0f || redo) && !h->held))   /* (a held partial's hold is stp
                                                                                * 1 itself, not a step to redo) */
            hyb_step(h, q);
        if (h->stp[q] == 1.0f && !h->held)
            edge = -1.0f;                        /* (stepped again every chunk) */
        else if (h->pst[q] < 2)
            edge = fm_minf(edge, h->pst[q] ? hyb_e2(h, q) : hyb_e1(h, q));
        if (lv) {
            if (a < 1e-30f * h->wgt[q])
                h->re[q] = h->im[q] = a = 0.0f;  /* (a denormal in the long tail costs the core) */
            if (hyb_on(h, q)) {
                lvl += a;
                top = fm_maxf(top, a);
            }
            la[q] = a;
        }
    }
    if (all)
        h->edge = edge;
    if (lv) {                                    /* a partial HYB_QUIET (held: HYB_QUIET_HELD) under the loudest
                                                  * is masked: it stops (zeroed: a bend keeps it off), and its
                                                  * turn's cost with it. A held partial whose stage 0 still rises
                                                  * is judged at its held level: not cut on the way up */
        const float cut = top * (h->held ? HYB_QUIET_HELD : HYB_QUIET);
        for (int q = 0; q < h->nk; q++)
            if (hyb_on(h, q) && la[q] < cut && !(h->held && h->pst[q] == 0 && h->rk[q][0] < 0)) {
                lvl -= la[q];
                hyb_on_set(h, q, 0);
                h->re[q] = h->im[q] = 0.0f;
            }
        h->lvl = lvl;                            /* (the end test's, every fourth chunk: Σ wgt × envelope) */
    }
    if (h->held)
        hyb_hold(h);
    for (int b = 0; b < h->nb; b++) {                /* (the beating's phasor drifts as the partials' do) */
        if (hyb_dead(h, b))
            continue;
        float n2 = h->br[b] * h->br[b] + h->bi[b] * h->bi[b];
        float m2 = h->br2[b] * h->br2[b] + h->bi2[b] * h->bi2[b];
        if (n2 > 0.0f) {                             /* (turned by a unit rotation: n2 stays within 1e-5 of 1) */
            float g = qm_renorm(n2);
            h->br[b] *= g;
            h->bi[b] *= g;
        }
        if (m2 > 0.0f) {
            float g = qm_renorm(m2);
            h->br2[b] *= g;
            h->bi2[b] *= g;
        }
    }
}

/* once a chunk: a short test of the inputs (hyb_moved remakes what hangs on them), then what moves by itself. Before
 * the join that is the partials' set-up as it comes due (hyb_due); after it the stages, the levels and the beating's length */
static void hyb_tune(hyb_voice_t *h, const hyb_par_t *p, float semis)
{
    const float stretch = h->held ? 1.0f : (float)p->stretch * (1.0f / 64.0f);   /* (neutral on a held voice: X1 is
                                                                            * its vibrato's rate, not the stretch) */
    int q, redo = 0;                                 /* (a pitch change: every partial steps this chunk) */

    if (!h->tail_on && h->ready < h->nk)
        hyb_due(h, p);
    if (semis != h->semis_was || stretch != h->stretch_was || (p->decay != h->decay_was && !h->held))
        redo = hyb_moved(h, p, semis, stretch);
    if (h->tail_on) {
        hyb_tail_move(h, redo);
        return;
    }
    /* Nothing of the partials is heard yet: tsrc stands at ts0, so no stage changes, and re, im are as hyb_setup
     * left them, their length wgt. Only a new pitch steps them, or a new decay one whose step was exactly 1 (with
     * neither, stepping that one again makes the 1 it has). The beating's phasors are hyb_tail_begin's to make */
    if (!h->held && (redo || h->decayk != h->step_decayk))
        for (q = 0; q < h->ready; q++)
            if (redo || h->stp[q] == 1.0f)
                hyb_step(h, q);
    if (hyb_level_turn(h)) {
        float lvl = 0.0f;
        for (q = 0; q < h->ready; q++)
            if (hyb_on(h, q))
                lvl += h->wgt[q];
        h->lvl = lvl;                            /* (the end test's, until the first level after the join) */
    }
}

/* the exciter (no set, or no zone): 8 ms of noise through the colour filter. Out of line, in the flash (a fallback,
 * kept out of the RAM code) */
static int __attribute__((noinline)) hyb_exciter(hyb_voice_t *h, float *out, int m)
{
    int n;
    for (n = 0; n < m; n++) {
        float v = 0.0f;
        if (h->exn) {
            float fade = (float)h->exn < 0.25f * 0.008f * HYB_OUT ? (float)h->exn / (0.25f * 0.008f * HYB_OUT) : 1.0f;
            h->exseed ^= h->exseed << 13, h->exseed ^= h->exseed >> 17, h->exseed ^= h->exseed << 5;
            v = ((float)(int32_t)h->exseed * (1.0f / 2147483648.0f)) * fade * h->gaink;
            if (h->fc > 0.0f) {
                h->lp1 += h->fc * (v - h->lp1);
                h->lp2 += h->fc * (h->lp1 - h->lp2);
                v = h->lp2;                     /* (a cascade of y += a(x - y) has unity DC gain) */
            }
            h->exn--;
            h->i++;                             /* (the samples it played: the synth's end of a longer call) */
        }
        out[n] = v;
    }
    if (!h->exn)
        h->live = 0;
    return h->live;
}

/* the damper's gain a sample for a released key (1 when it does not damp): sig dB a second, as qm_decay of its nepers a
 * sample (the gain's deviation from 1 kept). Out of line, in the flash: in the RAM code qm_decay would be inlined there,
 * and with it into every other caller */
static float __attribute__((noinline)) hyb_dstep(const hyb_voice_t *h, const hyb_par_t *p)
{
    float sig = hyb_sigma(h->note) * (127.0f - (float)p->damper) * (1.0f / 63.0f);
    return sig > 0.0f ? qm_decay(sig * (0.115129255f / HYB_OUT)) : 1.0f;   /* (ln 10 / 20: dB to nepers) */
}
/* the same, made when the note or the knob is another */
static inline float hyb_damper(hyb_voice_t *h, const hyb_par_t *p)
{
    if (h->dstep_k != p->damper) {
        h->dstep = hyb_dstep(h, p);
        h->dstep_k = p->damper;
    }
    return h->dstep;
}

/* (HYB_TAIL11) the 4x read: an 11.025 kHz tail at 44.1 kHz, six taps (three either side of the sample before the
 * position) from a Kaiser-windowed sinc (beta 6, three either side), each phase's taps summing to one: flat to 3 kHz,
 * the first image 47 dB down there and 30 dB at 3.4 kHz; phase 0 is the sample itself, exactly */
static const float hyb_tap4[4][6] = {
    { 0.000000000f, 0.000000000f, 1.000000000f, 0.000000000f, 0.000000000f, 0.000000000f},
    { 0.032464713f, -0.131378357f, 0.886154097f, 0.267983452f, -0.067837522f, 0.012613617f},
    { 0.029736053f, -0.133863467f, 0.604127414f, 0.604127414f, -0.133863467f, 0.029736053f},
    { 0.012613617f, -0.067837522f, 0.267983452f, 0.886154097f, -0.131378357f, 0.032464713f},
};
static inline float hyb_read4(const float *t, int k, int p)
{
    const float *c;
    if (!p)
        return t[k];                                  /* (phase 0 needs no tap) */
    c = hyb_tap4[p];
    return ((c[0] * t[k - 2] + c[1] * t[k - 1]) + (c[2] * t[k] + c[3] * t[k + 1])) + (c[4] * t[k + 2] + c[5] * t[k + 3]);
}

/* m samples of the 4x read into o[], the first at t[k] phase p (a quarter a sample, so sample n is at k + (p + n) / 4,
 * phase (p + n) & 3): one at a time to the next phase 0, then whole groups of four (one k: its six taps loaded once
 * for all four, read before any is stored), then the rest one at a time. The same taps in the same order: the same
 * bits as hyb_read4 sample by sample. Each is stored as (0 + v tg) d, the tail alone's product; with 1 and 1 that is v,
 * a -0 made +0, which the sums it goes into make of it too */
static void __attribute__((noinline)) hyb_read4s(const float *t, int k, int p, float *o, int m, float tg, float d)
{
    int n = 0;
    while (n < m) {
        if (!p && m - n >= 4) {
            float v0 = t[k], v1 = hyb_read4(t, k, 1), v2 = hyb_read4(t, k, 2), v3 = hyb_read4(t, k, 3);
            o[n] = (0.0f + v0 * tg) * d, o[n + 1] = (0.0f + v1 * tg) * d;
            o[n + 2] = (0.0f + v2 * tg) * d, o[n + 3] = (0.0f + v3 * tg) * d;
            n += 4, k++;
            continue;
        }
        o[n++] = (0.0f + hyb_read4(t, k, p) * tg) * d;
        if (++p == 4)
            p = 0, k++;
    }
}

/* a re-strike's 4x read is guarded (hyb_restrike: kk - 2 + bo >= 0 && kk + 3 + bo < need, kk = (n + x0) >> 2): the
 * samples [lo, hi) of its m that pass. bo is the guard's, 2 for the 4x read */
static inline void hyb_inside(int x0, int need, int m, int *lo, int *hi)
{
    const int bo = 2, l = 4 * (2 - bo) - x0, e = 4 * (need - 3 - bo) - x0;
    *lo = l > 0 ? l : 0;
    *hi = e < m ? e : m;
}

#ifdef PLAT_HOST
float hyb_test_read4(const float *t, int k, int p)
{
    return hyb_read4(t, k, p);
}

void hyb_test_read4s(const float *t, int k, int p, float *o, int m)
{
    hyb_read4s(t, k, p, o, m, 1.0f, 1.0f);
}

void hyb_test_inside(int x0, int need, int m, int *lo, int *hi)
{
    hyb_inside(x0, need, m, lo, hi);
}

int hyb_test_lost(const hyb_voice_t *h)              /* hyb_tail_rate's count, every partial by hyb_partial_hz itself */
{
    const float f0 = hyb_zone_f0(h->s, h->tzi);
    int lost = 0;
    for (int q = 0; q < h->nk; q++)
        lost += hyb_partial_hz(h->s, h->tzi, q, h->stretch_was, f0) * h->rt_was > HYB_TAIL11;
    return lost;
}

float hyb_test_e1(const hyb_voice_t *h, int q)
{
    return hyb_e1(h, q);
}
#endif

/* hyb_seg's samples under a re-strike (the old attack fading out under the new, or a kept tail ramping up): the
 * general loop, out of line and built for size on the FM-1 (tools/size_fns.py: a re-struck note's samples until its
 * tail sounds alone, and with a kept tail every sample to the note's end). The 4x read's samples inside need, [lo, hi),
 * are in out[] already (hyb_seg4's); the others read here one at a time, guarded. x0, need and m must be hyb_seg4's
 * own, computed exactly as it does: a wider range here would read samples of out[] nobody wrote */
static int __attribute__((noinline)) hyb_restrike(hyb_voice_t *h, hyb_work_t *w, smp_cache_t *c, float *out, int m,
                                                int k0, int need, float dstep)
{
    int n, lo = 0, hi = 0;
    const int two = h->two, bo = two ? 2 : 0, shift = two ? 2 : 1;
    const int x0 = (int)((h->tpos - (float)k0) * (two ? 4.0f : 2.0f) + 0.5f);
    if (two)
        hyb_inside(x0, need, m, &lo, &hi);
    for (n = 0; n < m; n++) {
        int x = n + x0, kk = x >> shift;
        int k = kk + bo;
        float tl = two ? (n >= lo && n < hi ? out[n]
                          : kk - 2 + bo >= 0 && kk + 3 + bo < need ? hyb_read4(w->tail, k, x & 3) : 0.0f)
                       : (kk >= 0 && kk + 1 < need ? w->tail[kk] + (x & 1 ? 0.5f : 0.0f) * (w->tail[kk + 1] - w->tail[kk])
                                                  : 0.0f);
        float g = (h->apos - h->ts0) * h->gl, att = 0.0f, old = 0.0f, tg, fade = 1.0f;

        if (g < 0.0f)
            g = 0.0f;
        else if (g > 1.0f)
            g = 1.0f;
        tg = g;
        if (h->retrig) {                             /* a re-strike: the old sound fades as the new one fades in,
                                                      * the tail from the weight it had at the re-strike */
            fade = (float)h->i < (float)HYB_FADE ? (float)h->i * (1.0f / (float)HYB_FADE) : 1.0f;
            if (h->k_tail)                           /* (a tail already sounding) */
                tg = hyb_kept(h, g);
        }
        if (h->apos < (float)h->an) {            /* (source position: a downward bend must not cut it) */
            int32_t ia = (int32_t)h->apos;
            float fa = h->apos - (float)ia;
            float v = smp_one(c, &h->s->atk, (int32_t)(h->zoff + (uint32_t)ia));
            if (fa > 0.0f)
                v += fa * (smp_one(c, &h->s->atk, (int32_t)(h->zoff + (uint32_t)ia + 1)) - v);
            if (h->fc > 0.0f) {
                h->lp1 += h->fc * (v - h->lp1);
                h->lp2 += h->fc * (h->lp1 - h->lp2);
                v = h->lp2;
            }
            {
                /* X4's hammer, ramped back to 1 over the crossfade so the hand-over never steps (eased: it holds
                 * longer near the strike); the tilt's amount with it, E2's alone by the join */
                float hk = (h->ts0 - h->apos) * h->glr;
                hk = hk > 1.0f ? 1.0f : hk < 0.0f ? 0.0f : hk;
                hk = hk * (2.0f - hk);
                h->lt += HYB_TILT_A * (v - h->lt);
                v += (h->tilt + h->htilt * hk) * (v - h->lt);
                v *= 1.0f + (h->hammerk - 1.0f) * hk;
            }
            att = v;
            h->apos += h->ainc;
            if (h->k_n) {                            /* a re-strike inside the attack: the old one fades under it */
                int32_t ig = (int32_t)h->k_apos;
                float fg = h->k_apos - (float)ig, kg = (float)h->k_n * (1.0f / (float)HYB_FADE);
                if (ig < (int32_t)h->k_an) {
                    old = smp_one(c, &h->s->atk, (int32_t)(h->k_off + (uint32_t)ig));
                    if (fg > 0.0f)
                        old += fg * (smp_one(c, &h->s->atk, (int32_t)(h->k_off + (uint32_t)ig + 1)) - old);
                    if (h->k_fc > 0.0f) {            /* (the old attack's own colour, not the new note's) */
                        h->k_lp1 += h->k_fc * (old - h->k_lp1);
                        h->k_lp2 += h->k_fc * (h->k_lp1 - h->k_lp2);
                        old = h->k_lp2;
                    }
                    h->k_lt += HYB_TILT_A * (old - h->k_lt);   /* (and its tilt) */
                    old += h->k_tilt * (old - h->k_lt);
                }
                old *= kg * h->k_ham * (1.0f - h->k_g0) * h->k_gain;   /* (its own weights, its own gain) */
                h->k_apos += h->k_ainc;
                h->k_n--;
            }
        }
        out[n] = (att * (1.0f - g) * fade * h->gaink + old + tl * tg * h->t_gain) * h->damp;
        h->damp *= dstep;
        h->i++;
        if (h->apos >= (float)h->an && h->lvl * h->damp < HYB_END) {
            for (int j = n + 1; j < m; j++)
                out[j] = 0.0f;
            h->live = 0;
            return 0;
        }
    }
    h->tpos += hyb_tstep(h) * (float)m;
    return 1;
}

#ifdef PLAT_HOST
#include "audit.h"                                   /* HOST_INSTR */
HOST_INSTR int hyb_test_general;                     /* 1: every note through hyb_restrike's loop, which makes a fresh one's
                                                      * samples too (the tests' reference for hyb_fresh) */
#define HYB_FRESH(h) (!(h)->retrig && !hyb_test_general)
#else
#define HYB_FRESH(h) (!(h)->retrig)                  /* (no re-strike: hyb_fresh's) */
#endif

/* 1 when a call that reads the tail up to its sample k (the last it needs) starts before the join and k is before the
 * tail's start: every tail sample it could ask for is 0 (what a voice keeps of a tail not started is too), so none is
 * made and the tail's clock moves on. The caller zeroes the tail where it does read it */
static inline int hyb_quiet(hyb_voice_t *h, int k)
{
    if (h->tail_on || !((float)k < h->tstart) || !(h->apos < h->ts0))
        return 0;
    if (k >= (int)h->tk)
        h->tk = (uint32_t)k + 1;
    return 1;
}

/* a fresh note's samples (no re-strike) while its attack is read, from h->apos to lim (at or before the next edge: the
 * window's, the join, the attack's end) or to out[m]: the count so far, at least one more than n. w[ia] is the attack's
 * sample ia, w[ia + 1] its neighbour. hyb_restrike's expressions with the terms that are nothing here left out, the
 * same bits:
 * - the read is made in the stream's units and scaled last (2^-15: a power of two moves no rounding), and a whole
 *   position takes its 0 x the neighbour. v is never -0 (the read's is not, and x + y is -0 only when both are);
 * - before the join (join 0) apos < ts0, so the weight is 0: att * (1 - 0) is att, and the tail's product is a zero (a
 *   tail is finite) added to a sum its + 0.0f keeps from -0;
 * - from it on (join 1) apos is in [ts0, an) and gl = 1 / (an - ts0), so the weight is in [0, 1] unclamped and the
 *   hammer's ramp is 0: its gain is 1, its tilt none. out[] holds the tail's samples there;
 * - shaped 0 is no tilt and no hammer: v + 0 (v - lt) and v x 1 are v. lt is not kept then: its one other reader, a
 *   re-strike's old attack, takes it times the same tilt, 0 */
static inline __attribute__((always_inline)) int hyb_attack(hyb_voice_t *h, const int16_t *w, float lim, float *out, int n,
                                                            int m, float dstep, int shaped, int join)
{
    const float ainc = h->ainc, fc = h->fc, gaink = h->gaink, ts0 = h->ts0, gl = h->gl, tgain = h->t_gain;
    const float glr = h->glr, hm = h->hammerk - 1.0f, tilt = h->tilt, htilt = h->htilt;
    float apos = h->apos, lp1 = h->lp1, lp2 = h->lp2, lt = h->lt, damp = h->damp;
    float *o = out + n;
    const float *e = out + m;
    do {
        const int32_t ia = (int32_t)apos;
        const float fa = apos - (float)ia;
        const int16_t *b = w + ia;
        float v = ((float)b[0] + fa * (float)(b[1] - b[0])) * (1.0f / 32768.0f);
        if (fc > 0.0f) {
            lp1 += fc * (v - lp1);
            lp2 += fc * (lp1 - lp2);
            v = lp2;
        }
        if (shaped) {
            lt += HYB_TILT_A * (v - lt);
            if (join) {
                v += tilt * (v - lt);
            } else {
                /* X4's hammer, ramped back to 1 by the join (hyb_restrike) */
                float hk = (ts0 - apos) * glr;
                hk = hk > 1.0f ? 1.0f : hk;
                hk = hk * (2.0f - hk);
                v += (tilt + htilt * hk) * (v - lt);
                v *= 1.0f + hm * hk;
            }
        }
        if (join) {
            const float g = (apos - ts0) * gl;
            *o = (v * (1.0f - g) * gaink + 0.0f + *o * g * tgain) * damp;
        } else {
            *o = (v * gaink + 0.0f) * damp;
        }
        damp *= dstep;
        apos += ainc;
        o++;
    } while (o != e && apos < lim);
    h->apos = apos, h->lp1 = lp1, h->lp2 = lp2, h->lt = lt, h->damp = damp;
    return (int)(o - out);
}

/* hyb_attack's samples for most of a note's first blocks: before the join, no tilt or hammer, the colour filter on, the
 * damper at 1 and still. Two a turn, while the second is before lim too (apos only rises): then so is the first, and one
 * test holds both. The count so far; what is left of the run is hyb_attack's */
static inline __attribute__((always_inline)) int hyb_attack2(hyb_voice_t *h, const int16_t *w, float lim, float *out, int n,
                                                             int m)
{
    const float ainc = h->ainc, fc = h->fc, gaink = h->gaink, unit = 1.0f / 32768.0f;
    float apos = h->apos, lp1 = h->lp1, lp2 = h->lp2;
    float *o = out + n;
    const float *e = out + m - 1;
    for (; o < e; o += 2) {
        const float next = apos + ainc;
        const int32_t ia = (int32_t)apos, ib = (int32_t)next;
        const int16_t *a = w + ia, *b = w + ib;
        float v;
        if (!(next < lim))
            break;
        v = ((float)a[0] + (apos - (float)ia) * (float)(a[1] - a[0])) * unit;
        lp1 += fc * (v - lp1);
        lp2 += fc * (lp1 - lp2);
        o[0] = lp2 * gaink + 0.0f;
        v = ((float)b[0] + (next - (float)ib) * (float)(b[1] - b[0])) * unit;
        lp1 += fc * (v - lp1);
        lp2 += fc * (lp1 - lp2);
        o[1] = lp2 * gaink + 0.0f;
        apos = next + ainc;
    }
    h->apos = apos, h->lp1 = lp1, h->lp2 = lp2;
    return (int)(o - out);
}

/* a fresh note (no re-strike fading under it), both tail rates': join 0 its samples before the join, up to m of them (the
 * count: no tail is read), join 1 the m from there, out[] holding the tail's (0: the voice ended in them, the rest
 * zeroes). Each run of hyb_attack ends where a sample's own test of apos would find the edge */
static int __attribute__((noinline)) hyb_fresh(hyb_voice_t *h, smp_cache_t *c, float *out, int m, float dstep, int join)
{
    const smp_t *as = &h->s->atk;
    const float an = (float)h->an, stop = join ? an : h->ts0;
    const int shaped = h->tilt != 0.0f || (!join && (h->htilt != 0.0f || h->hammerk != 1.0f));
    const int plain = !join && !shaped && dstep == 1.0f && h->damp == 1.0f && h->fc > 0.0f;
    int n = 0;
    while (n < m && h->apos < stop) {
        /* the cache's window (smp_one's test: b[SMP_WIN] is the next window's first, so a sample's neighbour is in it).
         * The zone's samples are inside the stream (hyb_parse) */
        const int32_t ix = (int32_t)(h->zoff + (uint32_t)(int32_t)h->apos);
        int32_t w0;
        const int16_t *w;
        float lim;
        if (c->s != as || ix < c->w || ix - c->w >= SMP_WIN)
            smp_fill(c, as, ix & ~(SMP_WIN - 1));
        w0 = c->w - (int32_t)h->zoff;                /* (the window's first, counted from the zone's) */
        w = (const int16_t *)((uintptr_t)c->b - (uintptr_t)w0 * sizeof *w);
        lim = fm_minf(stop, (float)(w0 + SMP_WIN));
        if (plain) {
            n = hyb_attack2(h, w, lim, out, n, m);
            if (n == m || !(h->apos < lim))
                continue;
        }
        n = join ? shaped ? hyb_attack(h, w, lim, out, n, m, dstep, 1, 1) : hyb_attack(h, w, lim, out, n, m, dstep, 0, 1)
                 : shaped ? hyb_attack(h, w, lim, out, n, m, dstep, 1, 0) : hyb_attack(h, w, lim, out, n, m, dstep, 0, 0);
    }
    h->i += (uint32_t)n;
    if (!join)
        return n;
    if (h->apos >= an) {                             /* the attack read to its end: the tail at the weight it stopped at */
        const float tgain = h->t_gain, lvl = h->lvl;
        float d = h->damp, g = (h->apos - h->ts0) * h->gl;
        int ended = n && lvl * d < HYB_END;          /* (the end test after each sample, the attack's last one too) */
        const int from = n;
        if (g > 1.0f)
            g = 1.0f;
        while (n < m && !ended) {
            out[n] = (0.0f + out[n] * g * tgain) * d;
            d *= dstep;
            n++;
            ended = lvl * d < HYB_END;
        }
        h->damp = d;
        h->i += (uint32_t)(n - from);
        if (ended) {
            hyb_silence(out + n, m - n);
            h->live = 0;
            return 0;
        }
    }
    return 1;
}

/* The one-rate tail read at the output's rate, half a tail sample a step: sample n is t[(n + ph) / 2] and, at an odd
 * (n + ph), half the way to the next. Four a turn, each tail sample loaded once. Stored as hyb_read4s stores. (A tail
 * is finite, so an even sample is its tail sample: the interpolation's 0 x the way to the next adds a zero) */
static void __attribute__((noinline)) hyb_read2s(const float *t, int ph, float *out, int m, float tg, float d)
{
#define HYB_PUT(v) ((0.0f + (v) * tg) * d)
    const float *e = out + m;
    float a = *t++;
    if (ph && m > 0) {
        const float b = *t++;
        *out++ = HYB_PUT(a + 0.5f * (b - a));
        a = b;
    }
    for (; e - out >= 4; out += 4, t += 2) {
        const float b = t[0], c = t[1];
        out[0] = HYB_PUT(a);
        out[1] = HYB_PUT(a + 0.5f * (b - a));
        out[2] = HYB_PUT(b);
        out[3] = HYB_PUT(b + 0.5f * (c - b));
        a = c;
    }
    for (; out != e; out++) {
        *out = HYB_PUT(a);
        if (++out == e)
            break;
        *out = HYB_PUT(a + 0.5f * (*t - a));
        a = *t++;
    }
#undef HYB_PUT
}

/* m samples of the tail alone under a moving damper, or with its end due: out[] holds the tail's samples. The end test
 * follows each sample, by the level lvl; the damper only falls (its step is at most 1), so four samples are tested by
 * their last, and only the four the note ends in go one at a time. The samples played: with live 0 the voice ended in
 * them */
static int __attribute__((noinline)) hyb_damped(hyb_voice_t *h, float *out, int m, float dstep, float lvl)
{
    const float tg = h->t_gain;
    float d = h->damp, *o = out, *e = out + m;
    while (e - o >= 4) {
        const float d1 = d * dstep, d2 = d1 * dstep, d3 = d2 * dstep, d4 = d3 * dstep;
        if (lvl * d4 < HYB_END)
            break;
        o[0] = (0.0f + o[0] * tg) * d;
        o[1] = (0.0f + o[1] * tg) * d1;
        o[2] = (0.0f + o[2] * tg) * d2;
        o[3] = (0.0f + o[3] * tg) * d3;
        d = d4, o += 4;
    }
    while (o != e && h->live) {
        *o = (0.0f + *o * tg) * d;
        d *= dstep, o++;
        h->live = !(lvl * d < HYB_END);
    }
    h->damp = d;
    return (int)(o - out);
}

/* the tail's samples a call reads again, from sample k to tk - 1, into tail: how many; and what it leaves of its own
 * (end: one past its last) for the next */
static inline __attribute__((always_inline)) int hyb_again(const hyb_voice_t *h, float *tail, int k)
{
    const int have = (int)h->tk - k;                 /* (HYB_TH at most) */
    const float *t = h->th + HYB_TH - have;
    for (int n = have; n > 0; n--)
        *tail++ = *t++;
    return have > 0 ? have : 0;
}
static inline __attribute__((always_inline)) void hyb_keep(hyb_voice_t *h, const float *end)
{
    h->th[6] = end[-1], h->th[5] = end[-2];
    if (h->two)                                      /* (a 4x read's call has seven samples at least) */
        h->th[4] = end[-3], h->th[3] = end[-4], h->th[2] = end[-5], h->th[1] = end[-6], h->th[0] = end[-7];
}

/* the length of the piece a call of m starts with: to where calls of a sub-block each would have retuned (hyb_render_at) */
static inline __attribute__((always_inline)) int hyb_piece(const hyb_voice_t *h, int m, int ph)
{
    if (h->i < h->tune_at) {
        uint32_t d = h->tune_at - h->i;              /* (samples to the turn; then on to a sub-block's start) */
        uint32_t e = d + (uint32_t)((HYB_SUB - (int)((ph + d) % HYB_SUB)) % HYB_SUB);
        if (e < (uint32_t)m)
            return (int)e;
    }
    return m;
}
static inline __attribute__((always_inline)) void hyb_retuned(hyb_voice_t *h, const hyb_par_t *p, float semis)
{
    if (h->i >= h->tune_at) {                        /* the coefficients once a chunk (SY_CHUNK: the control rate), not
                                                      * once a call: eng_run calls with SUB samples */
        if (h->k_tail && !h->held && h->i >= HYB_LEAVE) {
            hyb_tail_new(h, p, h->k_mot);
            h->retrig = h->k_n != 0;                 /* (from here a fresh note's loops) */
        }
        hyb_tune(h, p, h->held ? semis + hyb_motion(h, p) : semis);   /* (a held voice bends itself) */
        h->tune_at = h->i + SY_CHUNK;
    }
}

/* the tail alone: the attack read to its end, the crossfade done, no old attack fading under a re-strike and no kept tail
 * ramping up. It stays so to the voice's end (the exciter has no tail) */
static inline __attribute__((always_inline)) int hyb_is_alone(const hyb_voice_t *h)
{
    return h->live && h->tail_on && h->apos >= (float)h->an && !h->k_n && !(h->retrig && h->k_tail) &&
           (h->apos - h->ts0) * h->gl >= 1.0f;
}
/* the rest of a call (m samples, a chunk at most) for the tail alone, both rates': what hyb_seg's loops make then, the
 * same bits, without their attack's and re-strike's work. The attack term is 0 there and the tail's weight exactly 1, and
 * (0 + 0) + x is kept as 0 + x (it makes -0 into +0). The tail's samples are made piece by piece, a retune between two,
 * into one run; the read and the gain then go over the call once */
static int __attribute__((noinline)) hyb_alone(hyb_voice_t *h, hyb_work_t *w, const hyb_par_t *p, float semis, int held,
                                               float *out, int m, int ph)
{
    const int two = h->two, bo = two ? 2 : 0;        /* (bo: the samples before k0 the 4x read needs) */
    const int k0 = (int)h->tpos, from = k0 - bo;
    const float step = two ? 0.25f : 0.5f;
    const uint32_t i0 = h->i;
    int len[HYB_PIECES], np = 0, n = 0, still;
    float lvl[HYB_PIECES], dstep = 1.0f;

    h->rel = !held;
    if (h->rel && h->note < 89)                      /* the damper: a per-output-sample gain (state, not t - t_off) */
        dstep = hyb_damper(h, p);
    still = dstep == 1.0f;                           /* (the damper still, and no end due) */
    hyb_again(h, w->tail, from);
    while (n < m) {
        const int b = hyb_piece(h, m - n, ph);
        int k;
        hyb_retuned(h, p, semis);
        k = (int)(h->tpos + step * (float)(n + b - 1)) + (two ? 5 : 2);   /* (one past the read's last sample) */
        if (k > (int)h->tk) {
            hyb_tail_block(h, &w->tail[(int)h->tk - from], k - (int)h->tk,
                           (int)((h->tk - h->cell0) & (two ? 15u : 31u)));   /* (its place in the cell) */
            h->tk = (uint32_t)k;
        }
        still &= h->lvl * h->damp >= HYB_END;
        lvl[np] = h->lvl, len[np++] = b;
        n += b, ph = (ph + b) % HYB_SUB, h->i += (uint32_t)b;
    }
    hyb_keep(h, w->tail + ((int)h->tk - from));
    {
        const float tg = still ? h->t_gain : 1.0f, d = still ? h->damp : 1.0f;
        if (two)
            hyb_read4s(w->tail, bo, (int)((h->tpos - (float)k0) * 4.0f + 0.5f), out, m, tg, d);
        else                                         /* (tpos: a whole or a half) */
            hyb_read2s(w->tail, h->tpos != (float)k0, out, m, tg, d);
    }
    h->tpos += step * (float)m;
    if (!still) {
        n = 0;
        for (int j = 0; j < np && h->live; j++)
            n += hyb_damped(h, out + n, len[j], dstep, lvl[j]);
        if (!h->live) {
            h->i = i0 + (uint32_t)n;
            hyb_silence(out + n, m - n);
            return 0;
        }
    }
    return 1;
}

/* (out of line: inlined into hyb_render_at's loop it compiles slower). hyb_seg calls it only for a tail at the quarter
 * rate (h->two), so two is 1 here as a constant: the loops below test nothing for the other rate */
static int __attribute__((noinline)) hyb_seg4(hyb_voice_t *h, hyb_work_t *w, smp_cache_t *c, const hyb_par_t *p,
                                              int held, float *out, int m)
{
    const int bo = 2;                                /* (the samples before k0 the 4x read needs: from th) */
    int k0, need, n, x0, lo, hi, quiet;
    float dstep = 1.0f;

    if (!h->live) {
        hyb_silence(out, m);
        return 0;
    }
    h->rel = !held;                                   /* (the tune ran: hyb_seg's, before it dispatched here) */
    if (h->rel && h->note < 89)                      /* the damper: a per-output-sample gain (state, not t - t_off) */
        dstep = hyb_damper(h, p);
    k0 = (int)h->tpos;
    x0 = (int)((h->tpos - (float)k0) * 4.0f + 0.5f);
    {
        need = (int)(h->tpos + 0.25f * (float)(m - 1)) - k0 + 7;
        if (need > SY_CHUNK / 2 + 2)
            need = SY_CHUNK / 2 + 2;
        quiet = hyb_quiet(h, k0 + need - 1 - bo);
        /* (the join's first index was the last chunk's, and the read reaches up to four back) */
        for (n = quiet ? need : hyb_again(h, w->tail, k0 - bo); n < need; n++) {
            int k = k0 + n - bo;
            if (!h->tail_on && (float)k < h->tstart && h->apos < h->ts0) {
                w->tail[n] = 0.0f;
                h->tk = (uint32_t)k + 1;
                continue;
            }
            if (!h->tail_on)                         /* (the attack reached t_x first: a bend or a glide outran it) */
                hyb_join(h, k);
            hyb_tail_block(h, &w->tail[n], need - n, (int)((h->tk - h->cell0) & 15u));   /* (the block's place in the
                                                                                          * 4x tail's 16-sample cell) */
            h->tk = (uint32_t)(k0 + need - bo);
            hyb_keep(h, w->tail + need);
            break;
        }
    }
    const int restrike = !HYB_FRESH(h);
    lo = 0, hi = m;                                  /* the 4x read of the loops below into out[] ahead (each sample
                                                      * stored before its own); for a re-strike only those whose
                                                      * read stays inside need, for a fresh note those from
                                                      * the join on: [lo, hi) */
    if (restrike)
        hyb_inside(x0, need, m, &lo, &hi);
    else if (h->apos < h->ts0) {           /* (a fresh note before the join: no tail is read) */
        lo = hyb_fresh(h, c, out, m, dstep, 0);
        if (lo == m) {
            h->tpos += 0.25f * (float)m;
            return 1;
        }
    }
    if (quiet)
        hyb_silence(w->tail, need);
    if (lo < hi)
        hyb_read4s(w->tail, ((lo + x0) >> 2) + bo, (lo + x0) & 3, out + lo, hi - lo, 1.0f, 1.0f);
    if (!restrike) {                                 /* (a fresh note from the join on) */
        if (!hyb_fresh(h, c, out + lo, m - lo, dstep, 1))
            return 0;
        h->tpos += 0.25f * (float)m;
        return 1;
    }
    return hyb_restrike(h, w, c, out, m, k0, need, dstep);
}

/* (out of line: inlined into hyb_render_at's loop it compiles slower) */
static int __attribute__((noinline)) hyb_seg(hyb_voice_t *h, hyb_work_t *w, smp_cache_t *c, const hyb_par_t *p,
                                             float semis, int held, float *out, int m)
{
    int k0, need, n, quiet;
    float dstep = 1.0f;

    if (!h->live) {
        hyb_silence(out, m);
        return 0;
    }
    if (h->exc)                                      /* the exciter: 8 ms of noise through the colour filter */
        return hyb_exciter(h, out, m);
    h->rel = !held;
    hyb_retuned(h, p, semis);
    if (h->two)                                      /* (the tail at half the rate: its own loops, 4x read) */
        return hyb_seg4(h, w, c, p, held, out, m);
    if (h->rel && h->note < 89)                      /* the damper: a per-output-sample gain (state, not t - t_off) */
        dstep = hyb_damper(h, p);
    k0 = (int)h->tpos;
    need = (int)(h->tpos + 0.5f * (float)(m - 1)) + 2 - k0;
    if (need > SY_CHUNK / 2 + 2)
        need = SY_CHUNK / 2 + 2;
    quiet = hyb_quiet(h, k0 + need - 1);
    /* (the join's first index was the last chunk's, for interpolation) */
    for (n = quiet ? need : hyb_again(h, w->tail, k0); n < need; n++) {
        int k = k0 + n;
        if (!h->tail_on && (float)k < h->tstart && h->apos < h->ts0) {
            w->tail[n] = 0.0f;
            h->tk = (uint32_t)k + 1;
            continue;
        }
        if (!h->tail_on)                             /* (the attack reached t_x first: a bend or a glide outran it) */
            hyb_join(h, k);
        hyb_tail_block(h, &w->tail[n], need - n, (int)((h->tk - h->cell0) & 31u));   /* (its place in the 32-sample cell) */
        h->tk = (uint32_t)(k0 + need);
        hyb_keep(h, w->tail + need);
        break;
    }
    if (HYB_FRESH(h)) {                              /* a fresh note: up to the join, then with the tail's samples */
        n = h->apos < h->ts0 ? hyb_fresh(h, c, out, m, dstep, 0) : 0;
        if (n < m) {
            const int x = n + (h->tpos != (float)k0);   /* (the tail's place: as in the loop above) */
            if (quiet)
                hyb_silence(w->tail, need);
            hyb_read2s(w->tail + (x >> 1), x & 1, out + n, m - n, 1.0f, 1.0f);
            if (!hyb_fresh(h, c, out + n, m - n, dstep, 1))
                return 0;
        }
        h->tpos += 0.5f * (float)m;
        return 1;
    }
    if (quiet)
        hyb_silence(w->tail, need);
    return hyb_restrike(h, w, c, out, m, k0, need, dstep);
}

/* a call of any length (eng_run's for a whole stretch): cut where calls of a sub-block each would have retuned (a
 * chunk's turn, tune_at, falls inside it: the first sub-block start at or after it), so the coefficients change at the
 * same samples; between, one segment renders its tail as one block. A voice's output does not
 * depend on how a call is cut otherwise (voice_split_tests) */
int hyb_render_at(hyb_voice_t *h, hyb_work_t *w, smp_cache_t *c, const hyb_par_t *p, float semis, int held,
                  float *out, int m, int ph)
{
    while (m > 0) {
        int b = m;
        if (hyb_is_alone(h))
            return hyb_alone(h, w, p, semis, held, out, m, ph);
        if (h->live && !h->exc)
            b = hyb_piece(h, m, ph);
        if (!hyb_seg(h, w, c, p, semis, held, out, b)) {
            for (int j = b; j < m; j++)
                out[j] = 0.0f;
            return 0;
        }
        out += b;
        m -= b;
        ph = (ph + b) % HYB_SUB;
    }
    return 1;
}

int hyb_render(hyb_voice_t *h, hyb_work_t *w, smp_cache_t *c, const hyb_par_t *p, float semis, int held, float *out,
               int m)
{
    return hyb_render_at(h, w, c, p, semis, held, out, m, 0);
}

/* ---- a released note in the tail pool (hybrid.h hyb_slot_t) ---- */
/* a voice or a slot seen from its partial q: that one stands first in each float array, so one register reaches all of them (an
 * index apiece is an address apiece, most of them on the stack) */
#define HYB_FROM(T, z, q) ((T *)(void *)((float *)(uintptr_t)(z) + (q)))
/* the damper's gain a tail sample (hyb_dstep, two output samples) */
static __attribute__((minsize, noinline)) float hyb_slot_damp(int note, int damper)
{
    const float sig = note < 89 ? hyb_sigma(note) * (127.0f - (float)damper) * (1.0f / 63.0f) : 0.0f;
    const float d = sig > 0.0f ? qm_decay(sig * (0.115129255f / HYB_OUT)) : 1.0f;
    return d * d;
}
/* the release a tail sample, from a sub-block's: the 8th root */
static __attribute__((minsize, noinline)) float hyb_slot_rel(float rel)
{
    return qm_sqrt_fine(qm_sqrt_fine(qm_sqrt_fine(rel)));
}
static __attribute__((minsize, noinline)) float hyb_slot_fall(float r)   /* a cell of 32 samples at radius r */
{
    for (int i = 0; i < 5; i++)
        r *= r;
    return r;
}
/* partial q's radius now: a beating one's is its cell's */
static inline __attribute__((always_inline)) float hyb_slot_rad(const hyb_slot_t *z, int q) { return q < z->nb ? z->rc[q] : z->r[q]; }
/* partial q's radius, its phase kept (yp is Re(z / p)) */
static __attribute__((minsize, noinline)) void hyb_slot_rad_set(hyb_slot_t *z, int q, float r)
{
    z->yp[q] *= hyb_slot_rad(z, q) / r;
    if (q < HYB_MAX_BEAT)                            /* (the others there too: a pass reads three from one place) */
        z->rc[q] = r;
    if (q >= z->nb)
        z->r[q] = r;
}
#define HYB_SLOT_STAGE 5.8f                      /* nepers: a change of rate this far down (-50 dB) is not heard */
/* a held note's vibrato, for its slot to go on with (without the breath, whose level and drift stand) */
static __attribute__((minsize, noinline)) void hyb_slot_vib(hyb_slot_t *z, const hyb_voice_t *h, const float *ex)
{
    const float dt = (float)SY_CHUNK / HYB_OUT, cents = (float)hyb_z_vdepth(h->s, h->tzi) * 0.25f;
    const float on = (float)hyb_z_onset(h->s, h->tzi) * 0.01f, full = (float)hyb_z_full(h->s, h->tzi) * 0.01f;
    z->vph = h->vph;
    z->vrate = (float)hyb_z_vrate(h->s, h->tzi) * 0.05f * dt;
    z->ins = 1.0f / fm_maxf(full - on, 1e-3f);
    z->in = ((float)h->mc * dt - on) * z->ins;
    z->ins *= dt;
    z->vdep = cents * (1.0f / 1200.0f);
    z->mk = h->mk;
    z->vib = z->vdep * z->mk * fm_clampf(z->in - z->ins, 0.0f, 1.0f) * qm_sin_turns(z->vph - z->vrate + 1.0f);
    z->x1 = (uint8_t)ex[4];
    z->mot = (uint8_t)ex[5];
    z->swell = 0;
    for (int q = 0; q < h->nk; q++)                  /* (the first to end: the stage between is 10 ms) */
        if (hyb_on(h, q) && h->pst[q] < 2) {
            const int k = 1 + (int)(((h->pst[q] ? hyb_e2(h, q) : hyb_e1(h, q)) - h->tsrc) * (1.0f / (SY_CHUNK / 2)));
            if (k > 0 && (!z->swell || k < z->swell))
                z->swell = (uint16_t)k;
        }
}
__attribute__((minsize)) int hyb_slot_take(hyb_slot_t *z, const hyb_voice_t *h, const float *ex, float amp, float rel, int late,
                                            int *ph)
{
    const int decay = (int)ex[2], damper = (int)ex[3];
    float rr, damp, x, in, f0, top = 0.0f;
    const float g = h->t_gain * h->damp;
    int q, i, n = 0, back, pos;
    if (!hyb_is_alone(h))
        return 0;
    rr = hyb_slot_rel(rel);
    damp = hyb_slot_damp(h->note, damper);
    for (q = 0; q < h->nk; q++) {                    /* (a partial's rate changes twice as it rings, and one may grow
                                                      * at first: none goes before its last, falling one, unless the
                                                      * release has it out of hearing by the change, and no song can move
                                                      * that (late). A beat about as
                                                      * deep as its partial takes it through zero, which no radius
                                                      * follows) */
        if (!hyb_on(h, q))
            continue;
        if (q < h->nb && h->bdep[q] > 0.95f)
            return 0;
        if (h->held) {                               /* (its swell's stages end together, and then it holds: the slot can) */
            if (hyb_rate(h, q, 2) != 0.0f)
                return 0;
        } else if (h->pst[q] < 2) {
            const float to = (h->pst[q] ? hyb_e2(h, q) : hyb_e1(h, q)) - h->tsrc;
            if (late || h->stp[q] == 1.0f || (1.0f - damp * rr) * to < HYB_SLOT_STAGE * h->rho_was)
                return 0;
        } else if (h->stp[q] >= 1.0f)
            return 0;
    }
    x = ((float)h->tk - h->tpos) * hyb_ssrc(h);      /* (tail samples at 22,050 Hz the state is ahead of the read) */
    back = (int)x;
    *ph = x > (float)back;                           /* (the read is half a sample past this one) */
    back += *ph;
    pos = (int)((h->tk - h->cell0) & (h->two ? 15u : 31u)) * (h->two ? 2 : 1) - back;
    in = pos > 0 ? (float)pos * (1.0f / 32.0f) : 0.0f;   /* (how far the read is into the voice's cell) */
    f0 = hyb_zone_f0(h->s, h->tzi) * h->rho_was * (1.0f / HYB_RATE22);
    z->nb = 0;
    z->lvl = 0.0f;
    for (i = 0; i < 4 * HYB_KMAX; i++)               /* (a pass of hyb_slot_osc takes three: none of theirs is left over) */
        z->part[i] = 0.0f;
    for (q = 0; q < h->nk; q++) {
        const hyb_voice_t *hq = HYB_FROM(const hyb_voice_t, h, q);
        hyb_slot_t *zn = HYB_FROM(hyb_slot_t, z, n);
        float a, b, c = hq->cu[0], s = hq->su[0], m = hq->stp[0], ga = g, most = 1.0f;
        if (!hyb_on(h, q))
            continue;
        hyb_zget(h, q, &a, &b);
        if (h->two) {                                /* half the angle: the sine first, the cosine from it (its place
                                                      * near 1 sets a low note's pitch) */
            const float ch = qm_sqrt_fine(0.5f * (1.0f + c));
            s = s / (2.0f * ch);
            c = 1.0f - s * s / (1.0f + ch);
            m = qm_sqrt_fine(m);
        }
        for (i = 0; i < back; i++) {
            const float t = a * c + b * s;
            b = b * c - a * s;
            a = t;
        }
        if (q < h->nb) {                             /* (its cells start here, from where the voice's has come to) */
            const float b0 = hq->br[0], b1 = hq->bi[0];
            zn->dep[0] = hq->bdep[0];
            zn->br[0] = b0 + (hq->br2[0] - b0) * in;
            zn->bi[0] = b1 + (hq->bi2[0] - b1) * in;
            zn->bcos[0] = hq->bcos[0];
            zn->bsin[0] = hq->bsin[0];
            x = 1.0f + zn->dep[0] * zn->bi[0];
            ga *= x;
            most = (1.0f + zn->dep[0]) / x;          /* (the level counts a beat at its top) */
            z->nb++;
        }
        if (h->held)
            z->flick[n] = (int8_t)hyb_prow(h->s, h->tzi, q)[9];
        a = a * ga * amp;
        b = b * ga * amp;
        m = m * damp * rr;
        z->lvl += qm_sqrt(a * a + b * b) * most;
        top = fm_maxf(top, m);
        zn->r[0] = m;
        zn->co[0] = c;
        zn->w[0] = hyb_partial_hz(h->s, h->tzi, q, h->stretch_was, f0);
        if (q < h->nb)
            zn->rc[0] = m;
        zn->y[0] = a;
        zn->yp[0] = (a * c + b * s) / m;
        n++;
    }
    z->n = (uint8_t)n;
    z->left = 0;
    for (n = z->nb; n < HYB_MAX_BEAT; n++)           /* (hyb_slot_rad_set) */
        z->rc[n] = z->r[n];
    z->fall = hyb_slot_fall(top);
    z->rel = rel;
    z->bent = 1.0f;
    z->dec = (uint8_t)decay;
    z->dmp = (uint8_t)damper;
    z->key = h->note;
    z->held = h->held;
    if (h->held)
        hyb_slot_vib(z, h, ex);
    return z->n;
}
/* a cell's turn: the gain of the beating partials of the pass from q over the next 32 samples as their radii */
static __attribute__((minsize, noinline)) void hyb_slot_cell(hyb_slot_t *z, int q)
{
    for (const int end = q + 3; q < end && q < z->nb; q++) {
        const float br = z->br[q], bi = z->bi[q], b2 = br * z->bsin[q] + bi * z->bcos[q];
        const float d = (1.0f + z->dep[q] * b2) / fm_maxf(1.0f + z->dep[q] * bi, 0.03f) - 1.0f;
        z->br[q] = br * z->bcos[q] - bi * z->bsin[q];
        z->bi[q] = b2;
        hyb_slot_rad_set(z, q, z->r[q] * (1.0f + d * (1.0f / 32.0f) * (1.0f - d * 0.484375f)));
    }
}
/* an angle in turns -> its cosine, from the half's sine (near 1 it sets a low note's pitch); *sn its sine */
static __attribute__((minsize, noinline)) float hyb_slot_cos(float w, float *sn)
{
    float s, c;
    qm_sincos_turns(w * 0.5f, &s, &c);
    *sn = 2.0f * s * c;
    return 1.0f - 2.0f * s * s;
}
static __attribute__((minsize, noinline)) float hyb_slot_ext(const hyb_slot_t *z, float rel, int damper)   /* the fall that is every
                                                      * partial's, a sample */
{
    return hyb_slot_rel(rel) * hyb_slot_damp(z->key, damper);
}
__attribute__((minsize)) void hyb_slot_move(hyb_slot_t *z, float kr, float rel, const uint8_t *kb)
{
    const int decay = kb ? kb[2] : z->dec, damper = kb ? kb[3] : z->dmp;
    int q;
    if (z->held) {                                   /* (as hyb_motion's, without the breath; past half a cent, hyb_tune) */
        float v;
        if (kb)
            z->x1 = kb[4], z->mot = kb[5];
        z->mk += ((float)z->mot * (1.0f / 64.0f) - z->mk) * HYB_MK;
        v = z->vdep * z->mk * fm_clampf(z->in, 0.0f, 1.0f) * qm_sin_turns(z->vph);
        z->in = fm_minf(z->in + z->ins, 1.0f);
        z->vph += z->vrate * (z->x1 == 64 ? 1.0f : qm_exp2((float)(z->x1 - 64) * (1.0f / 64.0f)));
        z->vph -= fm_floorf(z->vph);
        if (kr != 1.0f || fm_fabsf(v - z->vib) > 0.5f / 1200.0f) {
            kr *= qm_exp2(v - z->vib);
            for (q = 0; q < z->n; q++) {             /* (its partials' levels with it, in steps as hyb_hold's) */
                const float k = (float)z->flick[q] * 12.0f, m = HYB_FLICK_MAX;
                const float g = qm_db2lin(fm_clampf(k * v, -m, m) - fm_clampf(k * z->vib, -m, m));
                z->y[q] *= g;
                z->yp[q] *= g;
            }
            z->vib = v;
        }
        if (z->swell && !--z->swell) {               /* (its partials hold now: the fall is the release's and the damper's) */
            z->fall = hyb_slot_ext(z, z->rel, z->dmp);
            for (q = 0; q < z->n; q++)
                hyb_slot_rad_set(z, q, z->fall);
            for (q = 0; q < z->n; q++)
                z->r[q] = z->fall;
            z->fall = hyb_slot_fall(z->fall);
        }
    }
    if (kr == 1.0f && rel == z->rel && damper == z->dmp)
        return;
    {   /* the fall: the release and the damper are every partial's; the decay and the pitch scale each one's own rate, a
         * new decay only with a new pitch (hyb_moved, hyb_step: a settled partial steps for no other). A held note's
         * swell goes by neither: it runs in the record's time, at the decay it was struck with */
        const float ext0 = hyb_slot_ext(z, z->rel, z->dmp);
        const float ext = rel == z->rel && damper == z->dmp ? ext0 : hyb_slot_ext(z, rel, damper);
        const float kd = z->held ? 1.0f
                                 : kr * (kr != 1.0f && decay != z->dec ? qm_exp2((float)(decay - z->dec) * (2.0f / 64.0f)) : 1.0f);
        float top = 0.0f;
        for (q = 0; q < z->n; q++) {
            hyb_slot_t *zq = HYB_FROM(hyb_slot_t, z, q);
            const float was = zq->r[0], e0 = 1.0f - was / ext0, e = z->held ? e0 : fm_maxf(e0, 0.0f);   /* (one let go as it
                                                      * still grew stops growing, but a swell) */
            const float l = -kd * e * (1.0f + e * (0.5f + e * (1.0f / 3.0f)));
            const float r = (1.0f + l * (1.0f + l * (0.5f + l * (1.0f / 6.0f)))) * ext;
            hyb_slot_rad_set(z, q, q < z->nb ? zq->rc[0] * r / was : r);
            zq->r[0] = r;
            top = fm_maxf(top, r);
        }
        z->fall = hyb_slot_fall(top);
        z->rel = rel;
        z->dmp = (uint8_t)damper;
    }
    if (kr != 1.0f) {                                /* the angles, each partial's place and its fall kept */
        const float was = z->bent;
        z->dec = (uint8_t)decay;
        z->bent = was * kr;
        for (q = 0; q < z->n; q++) {
            hyb_slot_t *zq = HYB_FROM(hyb_slot_t, z, q);
            const float r = hyb_slot_rad(z, q), w = zq->w[0] * z->bent;
            float s, b;
            hyb_slot_cos(zq->w[0] * was, &s);
            if (s < 1e-6f)
                continue;
            b = (zq->yp[0] * r - zq->y[0] * zq->co[0]) / s;
            zq->co[0] = hyb_slot_cos(w, &s);
            if (w >= 0.5f)                           /* (past what 22,050 Hz holds: silent) */
                zq->y[0] = b = 0.0f;
            zq->yp[0] = (zq->y[0] * zq->co[0] + b * s) / r;
        }
    }
}
/* m samples of the three partials at p (y, yp, r and co, each HYB_KMAX on from the last), their radii at r, added to o. Three
 * hold every register but two (four at a time had 18 stack accesses in 63 instructions), so the compiler is kept from
 * working ahead */
#ifdef PLAT_HOST
#define IN_ORDER(a, b, c) ((void)0)
#else
#define IN_ORDER(a, b, c) fm1_in_order(&a, &b, &c)
#endif
static __attribute__((noinline)) void hyb_slot_osc(float *p, const float *r, float *o, int m)
{
    const float r0 = r[0], r1 = r[1], r2 = r[2];
    const float ka = 2.0f * r0 * p[3 * HYB_KMAX], la = r0 * r0, kb = 2.0f * r1 * p[3 * HYB_KMAX + 1], lb = r1 * r1,
                kc = 2.0f * r2 * p[3 * HYB_KMAX + 2], lc = r2 * r2;
    float a = p[0], A = p[HYB_KMAX], b = p[1], B = p[HYB_KMAX + 1], c = p[2], C = p[HYB_KMAX + 2];
    const float *const end = o + (m & ~3);
#define ONE(i, a, b, c, A, B, C) \
        o[i] += a + b + c; \
        IN_ORDER(A, B, C); \
        A = ka * a - la * A; \
        B = kb * b - lb * B; \
        C = kc * c - lc * C
#pragma clang loop unroll(disable)
    for (; o < end; o += 4) {
        ONE(0, a, b, c, A, B, C);
        ONE(1, A, B, C, a, b, c);
        ONE(2, a, b, c, A, B, C);
        ONE(3, A, B, C, a, b, c);
    }
#pragma clang loop unroll(disable)
    for (m &= 3; m > 0; m--, o++) {
        float x;
        o[0] += a + b + c;
        x = ka * a - la * A, A = a, a = x;
        x = kb * b - lb * B, B = b, b = x;
        x = kc * c - lc * C, C = c, c = x;
    }
#undef ONE
    p[0] = a, p[HYB_KMAX] = A;
    p[1] = b, p[HYB_KMAX + 1] = B;
    p[2] = c, p[HYB_KMAX + 2] = C;
}
_Static_assert(offsetof(hyb_slot_t, yp) - offsetof(hyb_slot_t, part) == 4 * HYB_KMAX &&
                   offsetof(hyb_slot_t, r) - offsetof(hyb_slot_t, part) == 8 * HYB_KMAX &&
                   offsetof(hyb_slot_t, co) - offsetof(hyb_slot_t, part) == 12 * HYB_KMAX, "hyb_slot_osc reads them from one pointer");
/* a pass with a beating partial stops at the cell's end, the others go straight through */
void hyb_slot_run(hyb_slot_t *z, float *t, int m)
{
    const int left = z->left, turn = left < m;
    int q, i;
    for (i = 0; i < m; i += 4)
        t[i] = t[i + 1] = t[i + 2] = t[i + 3] = 0.0f;
    if (turn)
        z->lvl *= z->fall;
    for (q = 0; q < z->n; q += 3) {                  /* (unused partials are zeros) */
        float *const p = z->part + q;
        const float *r = p + 2 * HYB_KMAX;
        int at = 0;
        if (q < z->nb) {
            r = z->rc + q;
            if (turn) {
                hyb_slot_osc(p, r, t, left);
                hyb_slot_cell(z, q);
                at = left;
            }
        }
        hyb_slot_osc(p, r, t + at, m - at);
    }
    z->left = (uint8_t)((left - m) & 31);
}
