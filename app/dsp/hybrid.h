/* SPDX-License-Identifier: MPL-2.0 */
/* The hybrid engine's instrument sets: one versioned record (HYB1) and one IMA attack stream, parsed at boot
 * and resolved by identity. tools/hybrid_cal.py writes the record. The builtin
 * piano is the region's, read in place (app/instruments.c instr_builtin, hyb_builtin_hook; hyb_builtin_retry
 * parses it again once the region is written).
 *
 * Every field is read through the strides the header declares, so a later minor appends fields and v1 skips them.
 * Counts are the record's own and are checked against the HYB_MAX_* capabilities; a record over a limit or
 * otherwise corrupt is refused whole, never truncated, and resolution falls back (the builtin, then the exciter). A
 * zone is reached with hyb_zone() (an index, -1 for none) and its fields with the accessors below.
 *   tests/host/hybrid_test.sh */
#ifndef HYB_H
#define HYB_H

#include "../names.h"                             /* (instr_sets.h names the sets with it) */
#include "sample.h"                               /* smp_t */

#define HYB_MAX_ZONES 32
#define HYB_MAX_K 24                               /* a record's partials at most: the parser's limit, in flash */
#ifndef HYB_KMAX                                  /* (a -D names a variant for the cut-cost tests and a blind round.
                                                    * It must reach EVERY translation unit: hybrid.c and synth.c are
                                                    * compiled apart and both assert this struct's size. HYB_KMAX_KEYS
                                                    * is defined from it now, so pass -DHYB_KMAX_KEYS=12 with it or
                                                    * the keyed family widens too and the piano's render changes.) */
#define HYB_KMAX 12                                /* a voice's partials at most, the record's strongest first (that
                                                    * ordering is the generator's, tools/hybrid_cal.py): the rest wait
                                                    * in the record, so the voice's state is this wide. Both families
                                                    * play this: no set has had a thirteenth partial since the violin
                                                    * landed at 12 (2026-11-19), and one width instead of sixteen is
                                                    * 4,096 B of the voice pool back (256 B x sixteen voices) */
#endif
#ifndef HYB_KMAX_KEYS
#define HYB_KMAX_KEYS HYB_KMAX                     /* the keyed family's cap: the same width, kept as its own name so
                                                    * the call sites and the tests read the family they mean (the
                                                    * piano's low zones still carry 24 and play twelve of them) */
#endif
#define HYB_VOICE 960                              /* the bytes a hybrid voice's state may take: sixteen of them are
                                                    * 15,360 B, which is what sixteen voices at once costs. At
                                                    * HYB_KMAX 12 the state measures 944 B on the host (align 8) and
                                                    * 932 on the target (align 4), so this is the host's plus 16 B of
                                                    * margin for a build that packs differently: raise it with any
                                                    * wider HYB_KMAX (synth.h VOICE_EXTRA with it). The state cut
                                                    * (docs/superpowers/plans/2026-11-19-hyb-voice-state-cut.md)
                                                    * took it from 1,344 B; the unit then showed its chunk-rate
                                                    * recomputes cost the load, and the edges went back to floats */
#define HYB_MAX_BEAT 6
#define HYB_MAX_ATTACK 8192
#define HYB_INSTR_MAX 9                           /* the region's sets, a slot each (the slot a parse gets; a voice
                                                   * holds its set for its whole life, so a slot is never reused).
                                                   * Full: identities 2..10 take all nine, and one more set costs
                                                   * another hyb_set_t of SRAM */
#define HYB_MINOR 0                               /* what v1 reads: a later minor only appends */
#define HYB_FAM_KEYS 1
#define HYB_FAM_HELD 2                            /* a held record is minor 1 or later (hyb_parse refuses minor 0) */
#define HYB_ID_PIANO 1
#define HYB_RATE 22050                            /* the attack's and the tail's rate (pinned) */
#define HYB_RATE22 22050.0f                       /* the tail's rate as a voice reads it (hyb_trate): full, and */
#define HYB_RATE11 11025.0f                       /* at half -- hyb_tune chooses it once for the voice */
#define HYB_PEAK 30000                            /* the calibration peak (pinned) */
#define HYB_XFADE 1                               /* the crossfade rule (pinned) */
#define HYB_TAG 0xC1                              /* hyb_voice_t's owner tag (a block another engine may have written) */

/* v1's row sizes: a declared stride below one cannot hold it */
#define HYB_HDR 32
#define HYB_ZROW 28
#define HYB_ZROW_HELD 36                          /* a held zone row: v1's 28, then eight bytes (bytes 28..34 below, 35 is 0) */
#define HYB_PROW 10
#define HYB_BROW 2

/* hyb_parse's refusals (0 is a parsed set); every one leaves the set unusable and resolution falling back */
enum {
    HYB_E_ARG = -1, HYB_E_MAGIC = -2, HYB_E_STRIDE = -3, HYB_E_LEN = -4, HYB_E_CRC = -5, HYB_E_FLAGS = -6,
    HYB_E_FAMILY = -7, HYB_E_PINNED = -8, HYB_E_ZONES = -9, HYB_E_K = -10, HYB_E_BEAT = -11, HYB_E_ALIGN = -12,
    HYB_E_ATTACK = -13, HYB_E_RANGE = -14
};

typedef struct {
    const uint8_t *rec;                           /* the record's bytes (a const table, or the bank) */
    uint32_t len;                                 /* its length, as its header declares it */
    smp_t atk;                                    /* the whole attack stream: the zones' attacks in turn, no loop */
    uint8_t nz;
    uint8_t fam;                                  /* the record's family: HYB_FAM_KEYS or HYB_FAM_HELD */
    uint8_t zs, ps, bs;                           /* the strides the record declares */
    uint8_t pick;                                 /* the record's identity when it plays a pick (hyb_guitar), else 0 */
    uint16_t zoff[HYB_MAX_ZONES];                 /* each zone's row, found once here */
} hyb_set_t;

/* a record into a set: 0, or a HYB_E_* (the stream's samples n bound the zones' attack offsets) */
int hyb_parse(hyb_set_t *s, const uint8_t *rec, uint32_t len, const uint8_t *adp, const uint32_t *ck, uint32_t n);
void hyb_init(void);                              /* parses the builtin, once (synth init) */
const hyb_set_t *hyb_resolve(int identity);       /* the expansion if the bank hook finds one that parses, else the
                                                   * builtin for its identity, else 0 (the exciter). The main loop's: it
                                                   * parses into the shared slots, its state the last store */
const hyb_set_t *hyb_lookup(int identity);        /* the set-up's table's (hyb_tab_fill): hyb_resolve's answer from what
                                                   * is parsed, writing nothing (a set not parsed is a miss: the builtin
                                                   * or the exciter) */
int hyb_resolve_all(void);                        /* every declared set (HYB_SET_ID from 1) resolved, the main loop's:
                                                   * at boot, after a forget, and beside every binding of the finder
                                                   * (the render parses none: tools/lint_hybrid_region.py). 1: all
                                                   * parsed */
/* the expansion's finder (app_init: instr_find; the host programs: theirs, or 0), set only through the setter, which
 * moves hyb_gen: hyb_lookup reads it, so the set-up's table follows it */
typedef const uint8_t *(*hyb_bank_fn)(int identity, uint32_t *len, const uint8_t **adp, const uint32_t **ck,
                                      uint32_t *n);
void hyb_bank_hook_set(hyb_bank_fn fn);           /* any finder, 0 included */
/* the registry's generation (voice-path ownership spec 4): moved after each store to an input of hyb_lookup (the
 * finder, a slot's state, the builtin's state and identity), behind hyb_builtin_retry's compiler barrier. It counts in
 * 0..0x7FFFFFFF, so it never holds UINT32_MAX (the set-up's "never filled") */
extern volatile uint32_t hyb_gen;
/* what hyb_lookup answers for every identity a note's E1 can name (HYB_ID_PIANO + e0, e0 a byte), made by the set-up
 * (synth_prepare, when hyb_gen moved) and read by the render (hy_run: hyb_tab_at) instead of the registry: set[0] the
 * builtin's identity, set[1..9] the slots', and past the slots the builtin's when its identity is there (past_id,
 * past_set), else past_id is an identity no index reaches and every such index is the exciter */
typedef struct {
    const hyb_set_t *set[HYB_INSTR_MAX + 1];
    int past_id;
    const hyb_set_t *past_set;
    const int8_t *pick;                            /* shared guitar contacts, 0 without the resource */
} hyb_tab_t;
/* the table filled from the registry: hyb_gen read first (the value returned), then the inputs, so a store that lands
 * during a fill leaves the returned value behind and the next set-up fills again */
uint32_t hyb_tab_fill(hyb_tab_t *t);
/* the set a note at E1 e0 plays: hyb_lookup(HYB_ID_PIANO + e0)'s answer, from the table (e0 a byte; the unsigned compare
 * keeps any other value off set[]) */
static inline const hyb_set_t *hyb_tab_at(const hyb_tab_t *t, int e0)
{
    return (unsigned)e0 <= HYB_INSTR_MAX ? t->set[e0] : HYB_ID_PIANO + e0 == t->past_id ? t->past_set : 0;
}
/* the builtin piano's finder, in hyb_bank_fn's shape without the identity (it is always 1): the region's entry, or 0.
 * Set by the app (app_init: instr_builtin) and by every host program that needs the piano (tests/host/res_base.h, or
 * itself); with none, or one answering 0, the builtin is -1 and its notes take the exciter. */
typedef const uint8_t *(*hyb_builtin_fn)(uint32_t *len, const uint8_t **adp, const uint32_t **ck, uint32_t *n);
extern hyb_builtin_fn hyb_builtin_hook;
/* a piano missing at boot, tried again (app_ui_init, the main loop): does something only from the dropped state, and
 * publishes the parsed set to the other core behind a compiler barrier, the state last */
void hyb_builtin_retry(void);
/* the region was written under the app: the parsed sets go, lookups miss until hyb_resolve_all parses them again
 * (app_ui_init). A voice holds its set for its whole life, so no voice of a set may sound from here to its re-parse:
 * the device's app_ui_init cuts the voices and waits out the render in between (app.c) */
void hyb_instr_forget(void);
#ifdef PLAT_HOST
int hyb_instr_parsed(void);                         /* the host's: the sets parsed and kept */
#endif

/* zone i of a set (-1: none), or the zone a note and velocity resolve to */
int hyb_zone(const hyb_set_t *s, int note, int vel);

static inline uint32_t hyb_u16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static inline uint32_t hyb_u32(const uint8_t *p) { return hyb_u16(p) | (hyb_u16(p + 2) << 16); }
static inline const uint8_t *hyb_zrow(const hyb_set_t *s, int i) { return s->rec + s->zoff[i]; }

static inline int hyb_z_lo(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[0]; }
static inline int hyb_z_hi(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[1]; }
static inline int hyb_z_vlo(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[2]; }
static inline int hyb_z_vhi(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[3]; }
static inline int hyb_z_root(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[4]; }
static inline int hyb_z_nk(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[5]; }
static inline int hyb_z_nb(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[6]; }
static inline int hyb_z_fine(const hyb_set_t *s, int i) { return (int16_t)hyb_u16(hyb_zrow(s, i) + 8); }
static inline int hyb_z_gain(const hyb_set_t *s, int i) { return (int16_t)hyb_u16(hyb_zrow(s, i) + 10); }
static inline uint32_t hyb_z_off(const hyb_set_t *s, int i) { return hyb_u32(hyb_zrow(s, i) + 12); }
static inline uint32_t hyb_z_n(const hyb_set_t *s, int i) { return hyb_u32(hyb_zrow(s, i) + 16); }
static inline int hyb_z_tx(const hyb_set_t *s, int i) { return (int)hyb_u16(hyb_zrow(s, i) + 20); }
static inline int hyb_z_L(const hyb_set_t *s, int i) { return (int)hyb_u16(hyb_zrow(s, i) + 22); }
static inline int hyb_z_b7(const hyb_set_t *s, int i) { return (int)hyb_u16(hyb_zrow(s, i) + 24); }
static inline int hyb_z_resid(const hyb_set_t *s, int i) { return (int8_t)hyb_zrow(s, i)[26]; }
/* a held zone's eight bytes (family 2 only: a keyed row ends at 28 and these read the next row's bytes) */
static inline int hyb_z_vrate(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[28]; }   /* vibrato rate, 0.05 Hz */
static inline int hyb_z_vdepth(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[29]; }  /* vibrato depth, 0.25 cent */
static inline int hyb_z_onset(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[30]; }   /* 10 ms from note start */
static inline int hyb_z_full(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[31]; }    /* 10 ms, >= onset */
static inline int hyb_z_slowc(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[32]; }   /* 0.05 cent */
static inline int hyb_z_slowdb(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[33]; }  /* 0.02 dB */
static inline int hyb_z_bright(const hyb_set_t *s, int i) { return hyb_zrow(s, i)[34]; }  /* 1/32 */

static inline const uint8_t *hyb_prow(const hyb_set_t *s, int i, int j)
{
    return hyb_zrow(s, i) + s->zs + (uint32_t)j * s->ps;
}
static inline const uint8_t *hyb_brow(const hyb_set_t *s, int i, int j)
{
    return hyb_prow(s, i, 0) + (uint32_t)hyb_z_nk(s, i) * s->ps + (uint32_t)j * s->bs;
}
static inline int hyb_p_n(const hyb_set_t *s, int i, int j) { return hyb_prow(s, i, j)[0]; }
static inline int hyb_p_level(const hyb_set_t *s, int i, int j) { return hyb_prow(s, i, j)[1]; }
static inline int hyb_p_phase(const hyb_set_t *s, int i, int j) { return hyb_prow(s, i, j)[2]; }
static inline int hyb_p_dev(const hyb_set_t *s, int i, int j) { return (int8_t)hyb_prow(s, i, j)[3]; }
static inline int hyb_p_rate(const hyb_set_t *s, int i, int j, int stage)
{
    return (int8_t)hyb_prow(s, i, j)[4 + stage];
}
static inline int hyb_p_t1(const hyb_set_t *s, int i, int j) { return hyb_prow(s, i, j)[7]; }
static inline int hyb_p_t2(const hyb_set_t *s, int i, int j) { return hyb_prow(s, i, j)[8]; }
static inline int hyb_p_flick(const hyb_set_t *s, int i, int j) { return (int8_t)hyb_prow(s, i, j)[9]; }  /* held: 0.01 dB per cent */
/* 1 for a held record (family 2) */
static inline int hyb_held(const hyb_set_t *s) { return s->fam == HYB_FAM_HELD; }
static inline int hyb_b_rate(const hyb_set_t *s, int i, int j) { return hyb_brow(s, i, j)[0]; }
static inline int hyb_b_depth(const hyb_set_t *s, int i, int j) { return hyb_brow(s, i, j)[1]; }

/* ---- the voice: the attack through a sample cache, the tail as decaying phasors at 22,050 Hz */

typedef struct { uint8_t tone, decay, damper, stretch, motion, width, hammer; } hyb_par_t;   /* 64: as measured. On a
                                * held set (family 2) X1 is not the stretch but the vibrato's rate (hyb_motion) */

/* The guitars use X2 for pick contact. The two one-shots live in the synth's engine
 * state so even a re-strike with an old contact fading out fits the same voice. */
enum { HYB_PICK_SHORT = 192, HYB_PICK_LONG = 640 };
void hyb_pick_set(const int8_t *pcm);              /* publish instr_pick() with the sets */
#define HYB_ID_GUITAR 2
#define HYB_ID_STEEL 9
static inline int hyb_guitar(int id) { return id == HYB_ID_GUITAR || id == HYB_ID_STEEL; }

typedef struct {
    float gain;
    int32_t pos;                                 /* Q16 samples, negative until contact */
    uint16_t step, take;                         /* Q16 step (zero when silent), take 0..7 */
} hyb_contact_t;
typedef struct {
    hyb_contact_t now, old;
    uint32_t strike;
} hyb_pick_t;

/* X3's width: the key's place in the image, -1..1, from the raw knob (0..127). 0 = every key centred, 64 =
 * half, 127 = the keyboard's whole spread; centred on C4 and key-relative (the 8 zones share recordings, so a key's
 * place can only come from its note), 48 semitones reaching the limit at C8, so A0 stops at -0.8125. The synth adds it
 * to the track's pan and clamps the sum (synth.c voice_chunk): one pan of the whole mono voice, never a second signal */
static inline float hyb_key_pan(int note, int width)
{
    float off = (float)(note - 60) / 48.0f;
    off = off < -1.0f ? -1.0f : off > 1.0f ? 1.0f : off;
    return off * (float)width / 127.0f;
}

#ifndef SY_CHUNK
#define SY_CHUNK 64                               /* synth.h's control rate (a chunk of output samples) */
#endif
#define HYB_TH 7                                  /* (hyb_voice_t th) */
typedef struct { float tail[SY_CHUNK / 2 + 2]; } hyb_work_t;   /* a core's working memory (synth.c meng_work) */

typedef struct {
    const hyb_set_t *s;
    float re[HYB_KMAX], im[HYB_KMAX];            /* each partial's last two tail samples (y[n], y[n-1]): the two-pole
                                                   * recurrence's state, from the tail's start */
    float pk1[HYB_KMAX], pk2[HYB_KMAX];          /* the recurrence's 2 Re(p), |p|^2 for p = crot + i srot */
    float stp[HYB_KMAX];                         /* the stage's decay a tail sample */
    float cu[HYB_KMAX], su[HYB_KMAX];            /* (cos, sin) of its phase step, of unit length */
    float wgt[HYB_KMAX];                         /* |c| at the note start: the end test's weights */
    float e1[HYB_KMAX], e2[HYB_KMAX];            /* its stage edges (source samples): the record's hundredths of a
                                                   * second, clamped to the join when the partial is set up (kept, not
                                                   * recomputed: hyb_hold reads them for every partial every chunk) */
    int8_t rk[HYB_KMAX][3];                      /* its three stages' rate codes (the record's, hyb_rate_np's input):
                                                   * hyb_rate reads them through the one table, branchless */
    /* Three states no voice holds at once, so they share one union: a keyed voice's beating, a held voice's motion,
     * and the exciter's noise. They cannot meet: a held zone declares no beating (hyb_parse refuses one, HYB_E_BEAT),
     * only a held voice runs the motion, the exciter has no set and no partials, and a kept tail keeps its set, so it
     * keeps its family. The motion's members are declared here, with the rest of the voice after them. */
    union {
        struct {                                 /* (keyed) the beating, cell by cell */
            float bcos[HYB_MAX_BEAT], bsin[HYB_MAX_BEAT];   /* rotation per cell (a chunk of output: 16 tail samples
                                                             * at 11.025 kHz, 32 at 22.05) */
            float br[HYB_MAX_BEAT], bi[HYB_MAX_BEAT];       /* its phasor at the cell's first sample */
            float br2[HYB_MAX_BEAT], bi2[HYB_MAX_BEAT];     /* and at the next cell's: the gain ramps between them */
            float bdep[HYB_MAX_BEAT];                       /* its depth */
        };
        struct {                                 /* (held) the motion, once a chunk */
            uint32_t mc;                         /* the chunks since the motion started */
            uint32_t nx[4];                      /* the breath's four noises: the generators, */
            float ny1[4], ny2[4];                /* their two one-poles */
            float vph, mk;                       /* the vibrato's phase (turns, wrapped), the motion knob slewed */
            float mv, mb;                        /* this chunk's pitch offset (cents) and breath level (dB) */
            float hz[HYB_KMAX];                  /* (from the join) each sounding partial's frequency at the zone's own
                                                  * pitch: the motion bends every chunk, and only the ratio moves */
        };
        struct {                                 /* (the exciter) */
            uint32_t exn, exseed;                /* its samples, its noise */
        };
    };
    union {
        float f0;                                /* (before the join) the tail's zone's pitch, hyb_zone_f0 of tzi: the
                                                   * partials' set-up and the join read it, */
        uint32_t cell0;                          /* (from it) the tail sample the cells are counted from: the join's
                                                   * first, hyb_tail_begin's to write once the partials have started */
    };
    uint8_t pst[HYB_KMAX];
    uint32_t on;                                 /* the partials that sound, a set: partial 0 the top bit (hyb_on), so
                                                   * the loops over them take a leading zero count and no test */
    uint32_t zoff, an;                           /* the zone's attack: offset in the stream, samples */
    float rho, rho_was, stretch_was, ts0, tsrc, tpos, tstart;   /* the pitch, the join, the tail's clocks */
    float semis_was, rt_was;                     /* hyb_tune's last pitch and the tail's ratio at it (the same input,
                                                   * the same exponential: kept, not redone each chunk) */
    union {
        float st_rho;                            /* (before the join) hyb_start's pitch ratio */
        float edge;                              /* (from it) a chunk before this source sample moves no stage
                                                   * (hyb_tail_move): HYB_NO_EDGE when no partial has one left */
    };
    float step_decayk, step_rho;                 /* (before the join) the last stage step's decay and pitch (< 0: none) */
    float lvl;                                   /* the partials' summed level (the end test; once a chunk) */
    uint32_t tk;                                 /* the next tail sample index to render */
    float th[HYB_TH];                            /* the tail's last samples, tk - 1 the last: a call reads again what
                                                   * the one before made past its own end (the 4x read seven at most, the
                                                   * 2x two) */
    float ainc, apos, gl, glr;                   /* the attack: increment, position, the crossfade's slope (source
                                                   * samples), its slope for the hammer's ramp */
    float k_apos, k_lp1, k_lp2, k_g0, k_ham;     /* a re-strike in the attack: the old one fading out, its weights */
    float k_tw;                                  /* a kept tail's weight at the re-strike, the damper's level in it
                                                  * (hyb_kept says where it goes from there) */
    float k_lt, k_tilt;                          /* its tilt's state and amount (as they were at the re-strike) */
    float k_fc, k_gain, k_ainc;                  /* the old attack's own colour, gain and increment */
    float t_gain;                                /* the tail's zone gain (it keeps the zone it was born in) */
    uint32_t k_off, k_an;
    float lp1, lp2, fc, hammerk, gaink, damp, decayk;
    float lt, tilt, htilt;                       /* the tilt (E2's tone, X4's brightness: hyb_tilt): its one-pole's
                                                   * state, E2's amount, X4's on the attack at the strike */
    uint32_t i;                                  /* output samples since the (re)start */
    uint32_t tune_at;                            /* the sample (of i) at which hyb_tune runs next: once a chunk */
    float dstep;                                 /* the damper's gain a sample at the knob dstep_k (hyb_dstep) */
    /* The rest is a byte a field, in one block, and the fields above are grouped by size: the struct then packs with
     * no hole between them (the tail's padding is the only slack left). Order here follows the bytes' size, not what
     * they are about. */
    uint16_t k_n;
    uint8_t note, vel;
    uint8_t nk, nb, live, rel, exc, retrig, tail_on;
    uint8_t zi;                                  /* the attack's zone */
    uint8_t tzi;                                 /* the tail's zone (the voice's own: a re-strike keeps it) */
    uint8_t tag;                                 /* HYB_TAG: this slot's last owner was a felt voice */
    uint8_t decay_was;                           /* the decay knob decayk was made from */
    uint8_t ready;                               /* (before the join) the partials set up so far (hyb_setup) */
    uint8_t owed;                                /* (before the join) those due by now (hyb_due) */
    uint8_t st_stretch;                          /* (before the join) hyb_start's stretch, the knob's byte */
    uint8_t dstep_k;                             /* the damper knob dstep was made at (HYB_NO_KNOB: none yet) */
    uint8_t two, rated;                          /* the tail renders at 11.025 kHz (read out 4x); chosen once for this
                                                   * voice, from the partials it plays */
    uint8_t k_mot;                               /* (keyed) the motion the new tail starts with (hyb_tail_new) */
    uint8_t k_tail;                              /* its tail was sounding (else the new note's crossfade rules) */
    uint8_t held;                                /* the tail's set is held (family 2): the motion runs, the stages are
                                                   * the record's time (not scaled by rho) */
} hyb_voice_t;

#define HYB_NO_EDGE 3.0e38f
#define HYB_NO_KNOB 255
/* partial q's bit of the set (on) */
static inline __attribute__((always_inline)) uint32_t hyb_bit(int q) { return 0x80000000u >> q; }
static inline __attribute__((always_inline)) int hyb_on(const hyb_voice_t *h, int q) { return (h->on & hyb_bit(q)) != 0; }
static inline __attribute__((always_inline)) void hyb_on_set(hyb_voice_t *h, int q, int on)
{
    h->on = on ? h->on | hyb_bit(q) : h->on & ~hyb_bit(q);
}
/* the set's first partial, taken from it (set: not empty) */
static inline __attribute__((always_inline)) int hyb_take(uint32_t *set)
{
    int q = __builtin_clz(*set);
    *set &= ~hyb_bit(q);
    return q;
}

/* Set up after hyb_start. Mix at output rate using the voice's sample clock before the render. */
void hyb_pick_start(hyb_pick_t *p, const hyb_voice_t *h, int id, int knob, uint32_t age);
void hyb_pick_mix(hyb_pick_t *p, const int8_t *pcm, float *out, int m, uint32_t i);

/* The tail's clocks and its turn, derived rather than stored (they were fields before the voice's state cut,
 * docs/superpowers/plans/2026-11-19-hyb-voice-state-cut.md): `two` picks the constants, and the turn is the one
 * multiply the tail itself does (the decay folded into cu and su), so recomputing it is the same bits. */
static inline float hyb_trate(const hyb_voice_t *h) { return h->two ? HYB_RATE11 : HYB_RATE22; }   /* Hz */
static inline float hyb_tstep(const hyb_voice_t *h) { return h->two ? 0.25f : 0.5f; }   /* output samples a tail one */
static inline float hyb_ssrc(const hyb_voice_t *h) { return h->two ? 2.0f : 1.0f; }     /* source samples a tail one */
static inline float hyb_crot(const hyb_voice_t *h, int q) { return h->cu[q] * h->stp[q]; }
static inline float hyb_srot(const hyb_voice_t *h, int q) { return h->su[q] * h->stp[q]; }

_Static_assert(HYB_KMAX <= HYB_MAX_K, "a voice cannot hold more partials than a record may declare");
_Static_assert(HYB_KMAX_KEYS <= HYB_KMAX, "the keyed family's cap is inside the voice");

_Static_assert(sizeof(hyb_voice_t) <= HYB_VOICE, "a hybrid voice stays inside the state sixteen of them cost");
/* HYB_VOICE is the block sixteen voices reserve, not sizeof of this struct (synth.c's vx[NVOICE][VOICE_EXTRA]): the
 * constants are what the RAM follows, so both move together (HYB_KMAX 12: 944 B measured on the host and 932 on the
 * target, 960 B the block; the state cut measured both, and the row was 1,344 before it) */

/* a note: the zone for note and velocity (no set, or no zone: the exciter); retrig: the voice was sounding */
void hyb_start(hyb_voice_t *h, const hyb_set_t *s, int note, int vel, const hyb_par_t *p, float semis, int retrig);
/* m samples into out[] at semis (the note with bend, glide: semitones), the key held or not; m is at most
 * SY_CHUNK; 0 once the voice has ended (the samples of that call are still to be mixed) */
int hyb_render(hyb_voice_t *h, hyb_work_t *w, smp_cache_t *c, const hyb_par_t *p, float semis, int held, float *out,
               int m);
/* the same, ph samples into the synth's sub-block (SUB: HYB_SUB) at its first sample: a call may span sub-blocks, and
 * renders what calls of a sub-block each would, bit for bit (it retunes where they would: the first sub-block start
 * at or after a chunk's turn). hyb_render is ph 0 */
#define HYB_SUB 16
int hyb_render_at(hyb_voice_t *h, hyb_work_t *w, smp_cache_t *c, const hyb_par_t *p, float semis, int held,
                  float *out, int m, int ph);

/* a released note as bare resonators at 22,050 Hz: the hybrid's part of a slot of the tail pool (tail.h) */
typedef struct {
    uint8_t n, nb, left;                         /* the partials, the beating ones the first nb; samples to the next cell */
    uint8_t dec, dmp, key;                       /* the knobs' bytes; the key struck, whose damping it keeps when carried */
    uint8_t width;                               /* the key pan's width it had last from its own engine (tail.h) */
    uint8_t held;                                /* a held note, with its vibrato */
    union {
        struct {
            float y[HYB_KMAX], yp[HYB_KMAX];     /* each partial's next sample and the one before it */
            float r[HYB_KMAX], co[HYB_KMAX];     /* its radius a sample (decay, release and damper), the cos of its angle */
        };
        float part[4 * HYB_KMAX];                /* (the four) */
    };
    float w[HYB_KMAX];                           /* its angle at the hand-over, in turns */
    float rc[HYB_MAX_BEAT];                      /* a beating one's radius in this cell of 32 samples: r and its gain's way, */
    union {                                      /* (a held zone has no beating) */
        struct {                                 /* and its beat: the depth, the phasor, the phasor's step a cell */
            float dep[HYB_MAX_BEAT], br[HYB_MAX_BEAT], bi[HYB_MAX_BEAT], bcos[HYB_MAX_BEAT], bsin[HYB_MAX_BEAT];
        };
        struct {                                 /* a held note's vibrato: 0..1, its step a chunk with the knob at 64, its */
            float vph, vrate, vdep, mk, vib;     /* depth in octaves, the knob's share of it on its way, what w has of it */
            float in, ins;                       /* how far it has come in (1: whole), and a chunk's step of that */
            uint16_t swell;                      /* the chunks to its level's last stage, which holds (0: there) */
            uint8_t x1, mot;                     /* the two knobs, its rate and its share */
            int8_t flick[HYB_KMAX];              /* each partial's level with it, 0.01 dB a cent */
        };
    };
    float lvl, fall;                             /* the sum of the amplitudes; what is left of it after a cell */
    float rel;                                   /* the release r was made with (with dmp: r's part that is every partial's) */
    float bent;                                  /* the pitch over the hand-over's */
} hyb_slot_t;
/* the voice's note into z: amp its envelope's level, rel its release (a sub-block's multiplier), ex its knobs (voice_t's
 * c.ex). 0: its sound is not its resonators' alone (yet), and it stays. *ph: the read stands half a sample past the next one */
int hyb_slot_take(hyb_slot_t *z, const hyb_voice_t *h, const float *ex, float amp, float rel, int late, int *ph);
/* what moved since: the pitch by the ratio kr (1: it stands), the release, the engine's eight knobs (0: what they were) */
void hyb_slot_move(hyb_slot_t *z, float kr, float rel, const uint8_t *kb);
void hyb_slot_run(hyb_slot_t *z, float *t, int m);   /* m samples into t, at most 32; it clears
                                                  * t to the next multiple of four */

#ifdef PLAT_HOST
void hyb_test_drop_builtin(void);                 /* the tests' no-builtin case (no symbol in the firmware) */
void hyb_test_unread_builtin(void);               /* the builtin back to unread (state 0): a boot, again */
void hyb_test_builtin_id(int id);                 /* the builtin's identity, set (a builtin past the slots or in one) */
#include <stddef.h>
#define HYB_TEST_CACHE_MAX 16384u
size_t hyb_test_cache(uint8_t *dst, size_t cap);  /* the cache's bytes (the sets, their states, the builtin): a lookup's
                                                   * test that it wrote none */
int hyb_test_lost(const hyb_voice_t *h);            /* its partials above HYB_TAIL11 at the last tune, all counted */
void hyb_test_setup_from(int chunks);              /* the chunks a note's set-up waits (hyb_due); 0: none, as owed */
float hyb_test_e1(const hyb_voice_t *h, int q);   /* a partial's first stage edge (a kept tail's must not move) */
float hyb_test_read4(const float *t, int k, int p);                  /* the 4x read's one sample, */
void hyb_test_read4s(const float *t, int k, int p, float *o, int m);   /* its m from t[k] phase p, */
extern int hyb_test_general;                         /* 1: a fresh note through the general loop, hyb_fresh's reference */
void hyb_test_inside(int x0, int need, int m, int *lo, int *hi);       /* a re-strike's guarded [lo, hi) */
#endif

#endif
