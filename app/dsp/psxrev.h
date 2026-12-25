/* SPDX-License-Identifier: MIT */
/* The PlayStation's SPU reverb, for LOOM-8's reverb modes. Included by fx.c only (static code, no unit of
 * its own).
 *
 * Ported from schwung-psxverb (src/dsp/psxverb.c), Copyright (c) 2025 Charles Vestal, MIT License (the
 * licence text: LICENSING.md). The register sets are psx-spx's "SPU Reverb Examples" (the nine of them;
 * psxverb carries six), the formula psx-spx's "SPU Reverb Formula", as psxverb runs it:
 *
 *   [mLSAME] = (Lin + [dLSAME]*vWALL - [mLSAME-1])*vIIR + [mLSAME-1]       and the same for R, and the
 *   [mLDIFF] = (Lin + [dRDIFF]*vWALL - [mLDIFF-1])*vIIR + [mLDIFF-1]       crossed pair (R-to-L, L-to-R)
 *   Lout = vCOMB1*[mLCOMB1] + vCOMB2*[mLCOMB2] + vCOMB3*[mLCOMB3] + vCOMB4*[mLCOMB4]
 *   Lout -= vAPF1*[mLAPF1-dAPF1]; [mLAPF1] = Lout; Lout = Lout*vAPF1 + [mLAPF1-dAPF1]     (then APF2)
 *
 * at 22.05 kHz on an int16 work area written with saturation, every address relative to a base that moves
 * one sample a tick. The changes for LOOM-8:
 *   - the send is mono: one decimator (Lin = Rin), two interpolators;
 *   - the resampling is the SPU's own 39-tap half-band FIR (psx-spx, "Reverb Buffer Resampling"):
 *     psxverb's table has every side tap negative and its interpolator's second phase all zeros, which
 *     leaves every other output sample silent;
 *   - the addresses scale by "size": x1 is psxverb's (a register = one sample), x4 the console's (the
 *     registers count 8-byte units: 4 samples; psx-spx, DuckStation); the IIR's "-1" stays one sample;
 *   - "decay" is psxverb's: the wall feedback 0.5x .. x1 (the knob's middle) .. 0.99 / |vWALL| (at most
 *     x10), held within +-0.995; "damp" closes vIIR (the reflections' low-pass); "tone" is the plate's
 *     tilt on the return;
 *   - the work area is the FX slot's reverb line (FX_RV_LEN, a power of two: the addresses wrap by mask;
 *     every mode at x4 fits, its largest address 1FFFh x 4 = 32764 < 32768, so no two addresses alias);
 *   - "size" glides: spu_tick_m is spu_tick with its addresses between samples (the reads interpolated, the
 *     writes at the nearest), a tick at a time (fx.c's SPU_DS), so a turn warps the tail instead of jumping it;
 *   - the input and output volumes (vLIN, vRIN 8000h = -1, the output -1) are folded into one gain a
 *     mode (SPU_GAIN), which evens the modes' levels out.
 * A mode change (fx_set) clears the work area from the interrupt, a slice a block, the return silent
 * meanwhile. */

/* psx-spx's register order: dAPF1 dAPF2 vIIR vCOMB1 vCOMB2 vCOMB3 vCOMB4 vWALL | vAPF1 vAPF2 mLSAME mRSAME
 * mLCOMB1 mRCOMB1 mLCOMB2 mRCOMB2 | dLSAME dRSAME mLDIFF mRDIFF mLCOMB3 mRCOMB3 mLCOMB4 mRCOMB4 |
 * dLDIFF dRDIFF mLAPF1 mRAPF1 mLAPF2 mRAPF2 (vLIN vRIN: 8000h in all of them, left out) */
enum { R_DAPF1, R_DAPF2, R_VIIR, R_VCOMB1, R_VCOMB2, R_VCOMB3, R_VCOMB4, R_VWALL, R_VAPF1, R_VAPF2,
       R_MLSAME, R_MRSAME, R_MLCOMB1, R_MRCOMB1, R_MLCOMB2, R_MRCOMB2, R_DLSAME, R_DRSAME, R_MLDIFF, R_MRDIFF,
       R_MLCOMB3, R_MRCOMB3, R_MLCOMB4, R_MRCOMB4, R_DLDIFF, R_DRDIFF, R_MLAPF1, R_MRAPF1, R_MLAPF2, R_MRAPF2, NREG };
static const uint16_t SPU_REG[NSPU][NREG] = {
    {0x007D, 0x005B, 0x6D80, 0x54B8, 0xBED0, 0x0000, 0x0000, 0xBA80, 0x5800, 0x5300, 0x04D6, 0x0333, 0x03F0, 0x0227,
     0x0374, 0x01EF, 0x0334, 0x01B5, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x01B4, 0x0136,
     0x00B8, 0x005C},                                                               /* room        26C0h bytes */
    {0x0033, 0x0025, 0x70F0, 0x4FA8, 0xBCE0, 0x4410, 0xC0F0, 0x9C00, 0x5280, 0x4EC0, 0x03E4, 0x031B, 0x03A4, 0x02AF,
     0x0372, 0x0266, 0x031C, 0x025D, 0x025C, 0x018E, 0x022F, 0x0135, 0x01D2, 0x00B7, 0x018F, 0x00B5, 0x00B4, 0x0080,
     0x004C, 0x0026},                                                               /* studio S    1F40h */
    {0x00B1, 0x007F, 0x70F0, 0x4FA8, 0xBCE0, 0x4510, 0xBEF0, 0xB4C0, 0x5280, 0x4EC0, 0x0904, 0x076B, 0x0824, 0x065F,
     0x07A2, 0x0616, 0x076C, 0x05ED, 0x05EC, 0x042E, 0x050F, 0x0305, 0x0462, 0x02B7, 0x042F, 0x0265, 0x0264, 0x01B2,
     0x0100, 0x0080},                                                               /* studio M    4840h */
    {0x00E3, 0x00A9, 0x6F60, 0x4FA8, 0xBCE0, 0x4510, 0xBEF0, 0xA680, 0x5680, 0x52C0, 0x0DFB, 0x0B58, 0x0D09, 0x0A3C,
     0x0BD9, 0x0973, 0x0B59, 0x08DA, 0x08D9, 0x05E9, 0x07EC, 0x04B0, 0x06EF, 0x03D2, 0x05EA, 0x031D, 0x031C, 0x0238,
     0x0154, 0x00AA},                                                               /* studio L    6FE0h */
    {0x01A5, 0x0139, 0x6000, 0x5000, 0x4C00, 0xB800, 0xBC00, 0xC000, 0x6000, 0x5C00, 0x15BA, 0x11BB, 0x14C2, 0x10BD,
     0x11BC, 0x0DC1, 0x11C0, 0x0DC3, 0x0DC0, 0x09C1, 0x0BC4, 0x07C1, 0x0A00, 0x06CD, 0x09C2, 0x05C1, 0x05C0, 0x041A,
     0x0274, 0x013A},                                                               /* hall        ADE0h */
    {0x0017, 0x0013, 0x70F0, 0x4FA8, 0xBCE0, 0x4510, 0xBEF0, 0x8500, 0x5F80, 0x54C0, 0x0371, 0x02AF, 0x02E5, 0x01DF,
     0x02B0, 0x01D7, 0x0358, 0x026A, 0x01D6, 0x011E, 0x012D, 0x00B1, 0x011F, 0x0059, 0x01A0, 0x00E3, 0x0058, 0x0040,
     0x0028, 0x0014},                                                               /* half echo   3C00h */
    {0x033D, 0x0231, 0x7E00, 0x5000, 0xB400, 0xB000, 0x4C00, 0xB000, 0x6000, 0x5400, 0x1ED6, 0x1A31, 0x1D14, 0x183B,
     0x1BC2, 0x16B2, 0x1A32, 0x15EF, 0x15EE, 0x1055, 0x1334, 0x0F2D, 0x11F6, 0x0C5D, 0x1056, 0x0AE1, 0x0AE0, 0x07A2,
     0x0464, 0x0232},                                                               /* space echo  F6C0h */
    {0x0001, 0x0001, 0x7FFF, 0x7FFF, 0x0000, 0x0000, 0x0000, 0x8100, 0x0000, 0x0000, 0x1FFF, 0x0FFF, 0x1005, 0x0005,
     0x0000, 0x0000, 0x1005, 0x0005, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x1004, 0x1002,
     0x0004, 0x0002},                                                               /* chaos echo  18040h */
    {0x0001, 0x0001, 0x7FFF, 0x7FFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x1FFF, 0x0FFF, 0x1005, 0x0005,
     0x0000, 0x0000, 0x1005, 0x0005, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x1004, 0x1002,
     0x0004, 0x0002},                                                               /* one echo    18040h */
};
#define SPU_MASK (FX_RV_LEN - 1)
_Static_assert((FX_RV_LEN & SPU_MASK) == 0, "FX_RV_LEN must be a power of two");
_Static_assert(0x1FFF * 4 + 1 < FX_RV_LEN, "the SPU modes at x4 do not fit FX_RV_LEN");
/* the return's level a mode (the output volume, EVOL, a game's choice on the console): each mode's tail near
 * the plate's on a phrase (tests/host/fx_render.c), so a change of mode does not jump; the half echo and
 * the chaos echo feed back hardest */
static const float SPU_GAIN[NSPU] = {1.6f, 0.65f, 1.0f, 1.03f, 1.0f, 0.39f, 0.93f, 0.54f, 1.36f};
#define SPU_CLEAR 2048                /* samples of the work area cleared a block after a mode change */
#define SPU_DS 0.25f                  /* the size's glide a tick: its farthest address half a sample */
static int32_t spu_top(int mode)              /* the mode's largest address at x4 */
{
    const uint16_t *R = SPU_REG[mode - 1];
    int32_t m = 0;
    int i;
    for (i = R_MLSAME; i < NREG; i++)
        m = R[i] > (uint16_t)m ? R[i] : m;
    return m * 4;
}

/* the SPU's 39-tap half-band FIR (psx-spx), Q15: the centre 4000h and the odd taps either side of it */
static const float SPU_HB[10] = {0x2806 / 32768.0f, -0x0B90 / 32768.0f, 0x0534 / 32768.0f, -0x0268 / 32768.0f,
                                 0x010A / 32768.0f, -0x0067 / 32768.0f, 0x0023 / 32768.0f, -0x000A / 32768.0f,
                                 0x0002 / 32768.0f, -0x0001 / 32768.0f};

#define SPU_PAST 19                   /* the ticks before its own the half-band reads */

typedef struct {
    int32_t a[NREG];                  /* the addresses at the size now (samples) and the dAPF displacements */
    float size;                       /* the size they are at (0: none yet) */
    float viir, vwall, vapf1, vapf2, vcomb[4];
    float in[2][64];                  /* the decimator's input (mono), 44.1 kHz: a tick's first samples, its second */
    float up[2][64];                  /* the interpolators' input, 22.05 kHz, a side (1/32768). All four run on from w, the last
                                       * SPU_PAST ticks before it; near the end those move to the start (spu_room) */
    float tl, th, tr, thr;            /* the tone's states */
    uint32_t base;
    int32_t clear;                    /* samples of the work area still to clear */
    int32_t quiet;                    /* 44.1 kHz samples since anything but zero was written or came in */
    uint8_t w, phase, mode;           /* (phase 1: a tick has its first sample, at in[0][w]) */
} spu_t;

/* the registers at a size (x1 .. x4; worked out when it moves) and the volumes at decay / damp */
static void spu_derive(spu_t *s, int mode, float size, float decay, float damp)
{
    const uint16_t *R = SPU_REG[mode - 1];
    float w = (float)(int16_t)R[R_VWALL] * (1.0f / 32768.0f), aw = fm_fabsf(w), mx, sc;
    int i;
    if (size != s->size) {
        s->size = size;
        for (i = 0; i < NREG; i++)
            if (i >= R_MLSAME || i == R_DAPF1 || i == R_DAPF2)
                s->a[i] = (int32_t)((float)R[i] * size + 0.5f);
    }
    mx = aw > 1e-5f ? fm_clampf(0.99f / aw, 0.5f, 10.0f) : 1.0f;        /* psxverb's v2_update_decay */
    sc = decay <= 0.5f ? 0.5f + decay : 1.0f + (decay - 0.5f) * 2.0f * (mx - 1.0f);
    s->vwall = fm_clampf(w * sc, -0.995f, 0.995f);
    s->viir = (float)(int16_t)R[R_VIIR] * (1.0f / 32768.0f) * (1.0f - 0.85f * damp);
    s->vapf1 = (float)(int16_t)R[R_VAPF1] * (1.0f / 32768.0f);
    s->vapf2 = (float)(int16_t)R[R_VAPF2] * (1.0f / 32768.0f);
    for (i = 0; i < 4; i++)
        s->vcomb[i] = (float)(int16_t)R[R_VCOMB1 + i] * (1.0f / 32768.0f);
}

static void spu_reset(spu_t *s, int mode)
{
    int i;
    for (i = 0; i < 64; i++)
        s->in[0][i] = s->in[1][i] = s->up[0][i] = s->up[1][i] = 0.0f;
    s->tl = s->th = s->tr = s->thr = 0.0f;
    s->size = 0.0f;
    s->base = 0;
    s->w = SPU_PAST;
    s->phase = 0;
    s->mode = (uint8_t)mode;
    s->clear = FX_RV_LEN;
    s->quiet = FX_RV_LEN * 2;
}

static inline uint32_t spu_at(uint32_t base, int32_t off)   /* an address on the ring (the offsets wrap by mask, so
                                                             * a negative one reads the line's end) */
{
    return (base + (uint32_t)off) & SPU_MASK;
}
static inline float spu_rd(const int16_t *w, uint32_t base, int32_t off)
{
    return (float)w[spu_at(base, off)] * (1.0f / 32768.0f);
}
static inline int32_t spu_wr(int16_t *w, uint32_t base, int32_t off, float v)
{
    int32_t k = (int32_t)(v * 32768.0f);
    k = k > 32767 ? 32767 : k < -32768 ? -32768 : k;
    w[spu_at(base, off)] = (int16_t)k;
    return k;
}

/* a read left in the area's units (spu_rd without its 2^-15): for a read whose first use is a product, the coefficient
 * takes the 2^-15 instead (spu_k15) -- a power of two moves through a product exactly, so the product is the same */
static inline float spu_rw(const int16_t *w, uint32_t base, int32_t off)
{
    return (float)w[spu_at(base, off)];
}
/* the products' coefficients with the reads' 2^-15 in them: vWALL, then vCOMB1..4 (spu_tick's k) */
static inline void spu_k15(const spu_t *s, float k[5])
{
    int i;
    k[0] = s->vwall * (1.0f / 32768.0f);
    for (i = 0; i < 4; i++)
        k[1 + i] = s->vcomb[i] * (1.0f / 32768.0f);
}

/* one 22.05 kHz tick: x the decimated send (vLIN applied); the two outputs, before the interpolators; k spu_k15's.
 * Returns the bits of everything written (0: the tick wrote only zeros) */
static __attribute__((noinline)) int32_t spu_tick(spu_t *s, int16_t *w, float x, const float *k, float *lo, float *ro)
{
    const int32_t *a = s->a;
    const uint32_t b = s->base;
    const float vw = k[0], vi = s->viir;
    float iir, l, r, d;
    int32_t any = 0;
    iir = spu_rd(w, b, a[R_MLSAME] - 1);
    any |= spu_wr(w, b, a[R_MLSAME], (x + spu_rw(w, b, a[R_DLSAME]) * vw - iir) * vi + iir);
    iir = spu_rd(w, b, a[R_MRSAME] - 1);
    any |= spu_wr(w, b, a[R_MRSAME], (x + spu_rw(w, b, a[R_DRSAME]) * vw - iir) * vi + iir);
    iir = spu_rd(w, b, a[R_MLDIFF] - 1);
    any |= spu_wr(w, b, a[R_MLDIFF], (x + spu_rw(w, b, a[R_DRDIFF]) * vw - iir) * vi + iir);
    iir = spu_rd(w, b, a[R_MRDIFF] - 1);
    any |= spu_wr(w, b, a[R_MRDIFF], (x + spu_rw(w, b, a[R_DLDIFF]) * vw - iir) * vi + iir);
    l = k[1] * spu_rw(w, b, a[R_MLCOMB1]) + k[2] * spu_rw(w, b, a[R_MLCOMB2]) + k[3] * spu_rw(w, b, a[R_MLCOMB3]) +
        k[4] * spu_rw(w, b, a[R_MLCOMB4]);
    r = k[1] * spu_rw(w, b, a[R_MRCOMB1]) + k[2] * spu_rw(w, b, a[R_MRCOMB2]) + k[3] * spu_rw(w, b, a[R_MRCOMB3]) +
        k[4] * spu_rw(w, b, a[R_MRCOMB4]);
    d = spu_rd(w, b, a[R_MLAPF1] - a[R_DAPF1]);
    l -= s->vapf1 * d;
    any |= spu_wr(w, b, a[R_MLAPF1], l);
    l = l * s->vapf1 + d;
    d = spu_rd(w, b, a[R_MRAPF1] - a[R_DAPF1]);
    r -= s->vapf1 * d;
    any |= spu_wr(w, b, a[R_MRAPF1], r);
    r = r * s->vapf1 + d;
    d = spu_rd(w, b, a[R_MLAPF2] - a[R_DAPF2]);
    l -= s->vapf2 * d;
    any |= spu_wr(w, b, a[R_MLAPF2], l);
    l = l * s->vapf2 + d;
    d = spu_rd(w, b, a[R_MRAPF2] - a[R_DAPF2]);
    r -= s->vapf2 * d;
    any |= spu_wr(w, b, a[R_MRAPF2], r);
    r = r * s->vapf2 + d;
    s->base = (b + 1u) & SPU_MASK;
    *lo = l;
    *ro = r;
    return any;
}

/* The tick's stages on a piece of n ticks, one after another (spu_piece), from s->base, in the area's units (1/32768:
 * a power of two moves through the products exactly, so the words are spu_tick's). An address runs on in the piece
 * straight, cut where the ring's end comes (spu_run) */
#define SPU_PIECE 16                  /* the ticks of a piece at most */
static inline int spu_run(int n, uint32_t at)
{
    const int k = FX_RV_LEN - (int)at;
    return n < k ? n : k;
}
static inline int32_t spu_sat(float v)
{
    int32_t k = (int32_t)v;
    return k > 32767 ? 32767 : k < -32768 ? -32768 : k;
}

/* two of the four reflections: x and the wall's words (dl, dr) through vIIR into ml, mr (registers). Whether the last
 * tick's word at ml is anything but zero */
static __attribute__((noinline)) int spu_walls(const spu_t *s, int16_t *w, const float *x, int n, int ml, int dl,
                                               int mr, int dr)
{
    const float vw = s->vwall, vi = s->viir;
    uint32_t a = spu_at(s->base, s->a[ml]), b = spu_at(s->base, s->a[dl]), c = spu_at(s->base, s->a[mr]),
             d = spu_at(s->base, s->a[dr]);
    float l = spu_rw(w, a, -1), r = spu_rw(w, c, -1);
    while (n > 0) {
        const int k = spu_run(spu_run(spu_run(spu_run(n, a), b), c), d);
        int16_t *pa = w + a, *pc = w + c;
        const int16_t *pb = w + b, *pd = w + d;
        int i;
        for (i = k; i > 0; i--) {
            const float in = *x++;
            int32_t v = spu_sat((in + (float)*pb++ * vw - l) * vi + l);
            *pa++ = (int16_t)v;
            l = (float)v;
            v = spu_sat((in + (float)*pd++ * vw - r) * vi + r);
            *pc++ = (int16_t)v;
            r = (float)v;
        }
        a = spu_at(a, k);
        b = spu_at(b, k);
        c = spu_at(c, k);
        d = spu_at(d, k);
        n -= k;
    }
    return l != 0.0f;
}

/* a side's four combs (0 the left, 1 the right) */
static __attribute__((noinline)) void spu_combs(const spu_t *s, const int16_t *w, int side, float *restrict o, int n)
{
    const float v0 = s->vcomb[0], v1 = s->vcomb[1], v2 = s->vcomb[2], v3 = s->vcomb[3];
    const int32_t *r = s->a + side;
    uint32_t a = spu_at(s->base, r[R_MLCOMB1]), b = spu_at(s->base, r[R_MLCOMB2]), c = spu_at(s->base, r[R_MLCOMB3]),
             d = spu_at(s->base, r[R_MLCOMB4]);
    while (n > 0) {
        const int k = spu_run(spu_run(spu_run(spu_run(n, a), b), c), d);
        const int16_t *pa = w + a, *pb = w + b, *pc = w + c, *pd = w + d;
        int i;
        for (i = k; i > 0; i--)
            *o++ = v0 * (float)*pa++ + v1 * (float)*pb++ + v2 * (float)*pc++ + v3 * (float)*pd++;
        a = spu_at(a, k);
        b = spu_at(b, k);
        c = spu_at(c, k);
        d = spu_at(d, k);
        n -= k;
    }
}

/* both sides' allpass (0 the first, 1 the second), in place */
static __attribute__((noinline)) void spu_allpass(const spu_t *s, int16_t *w, int which, float *restrict l,
                                                  float *restrict r, int n)
{
    const float v = which ? s->vapf2 : s->vapf1;
    const int32_t m = s->a[R_MLAPF1 + 2 * which], q = s->a[R_MRAPF1 + 2 * which], e = s->a[R_DAPF1 + which];
    uint32_t a = spu_at(s->base, m), b = spu_at(s->base, m - e), c = spu_at(s->base, q), d = spu_at(s->base, q - e);
    while (n > 0) {
        const int k = spu_run(spu_run(spu_run(spu_run(n, a), b), c), d);
        int16_t *pa = w + a, *pc = w + c;
        const int16_t *pb = w + b, *pd = w + d;
        int i;
        for (i = k; i > 0; i--) {
            float t = (float)*pb++, y = *l - v * t;
            *pa++ = (int16_t)spu_sat(y);
            *l++ = y * v + t;
            t = (float)*pd++;
            y = *r - v * t;
            *pc++ = (int16_t)spu_sat(y);
            *r++ = y * v + t;
        }
        a = spu_at(a, k);
        b = spu_at(b, k);
        c = spu_at(c, k);
        d = spu_at(d, k);
        n -= k;
    }
}

/* the ticks at a piece's end that wrote only zeros, n the most: looked for from the end, so a sounding piece costs a
 * look or two and the loops count nothing (no word of a piece is written twice: spu_piece) */
static __attribute__((noinline, minsize)) int spu_still(const spu_t *s, const int16_t *w, int n)
{
    static const uint8_t WR[8] = {R_MLSAME, R_MRSAME, R_MLDIFF, R_MRDIFF, R_MLAPF1, R_MRAPF1, R_MLAPF2, R_MRAPF2};
    int t, i;
    for (t = 0; t < n; t++)
        for (i = 0; i < 8; i++)
            if (w[spu_at(s->base, s->a[WR[i]] + n - 1 - t)])
                return t;
    return n;
}

/* n ticks of the modes room to space echo at a size at rest, a stage at a time, the sides out into l and r. The stages
 * share one area, so they may run apart, and the combs first, only while no word one of them reads or writes is another's
 * within the piece's ticks. Studio S to space echo: the nearest are 45 ticks apart (at x1; studio S's left combs and
 * crossed reflections). The room writes both crossed reflections at one address, which the second right allpass reads a
 * tick or a few before: there they go last, a tick at a time (the rest: 230 or more). The chaos echo's and the one echo's
 * are 1 to 4 apart (spu_near): spu_tick. tests/host/fx_test.c holds this to spu_tick at every mode's sizes */
static inline int spu_near(int mode) { return mode >= RV_CHAOS_ECHO; }
static void spu_piece(spu_t *s, int16_t *w, const float *x, float *l, float *r, int n, int any)
{
    const uint32_t base = s->base;
    const int room = s->mode == RV_ROOM;
    int i, still = n;
    spu_combs(s, w, 0, l, n);
    spu_combs(s, w, 1, r, n);
    spu_walls(s, w, x, n, R_MLSAME, R_DLSAME, R_MRSAME, R_DRSAME);
    if (!room)
        spu_walls(s, w, x, n, R_MLDIFF, R_DRDIFF, R_MRDIFF, R_DLDIFF);
    spu_allpass(s, w, 0, l, r, n);
    spu_allpass(s, w, 1, l, r, n);
    for (i = 0; room && i < n; i++) {
        s->base = (base + (uint32_t)i) & SPU_MASK;
        if (spu_walls(s, w, x + i, 1, R_MLDIFF, R_DRDIFF, R_MRDIFF, R_DLDIFF))
            still = n - 1 - i;                /* (a word the second one writes over) */
    }
    s->base = base;
    if (any) {
        s->quiet = 0;
    } else {
        const int k = spu_still(s, w, n);
        still = k < still ? k : still;
        s->quiet = still == n ? s->quiet + 2 * n : 2 * still;
    }
    s->base = (base + (uint32_t)n) & SPU_MASK;
}

/* a read between samples (the SPU's while its size glides; from-1 an address before the ring: the line's end) */
static inline float spu_rdf(const int16_t *w, uint32_t base, float p)
{
    int32_t i;
    float fr, a0, a1;
    if (p < 0.0f)
        p += (float)FX_RV_LEN;
    i = (int32_t)p;
    fr = p - (float)i;
    a0 = spu_rd(w, base, i);
    a1 = spu_rd(w, base, i + 1);
    return a0 + fr * (a1 - a0);
}

/* spu_tick with its size gliding (sz, the last tick's szp): its addresses between samples, the reads interpolated,
 * the writes at the nearest (a write a sample further on than the last tick's fills the sample it would skip with the
 * last one's: no slot keeps the area's sound from a lap before) */
static __attribute__((noinline)) int32_t spu_tick_m(spu_t *s, int16_t *w, float x, float sz, float szp, float *lo,
                                                    float *ro)
{
    const uint16_t *R = SPU_REG[s->mode - 1];
    const uint32_t b = s->base;
    const float vw = s->vwall, vi = s->viir;
    float iir, l, r, d, a[NREG];
    int32_t any = 0;
    uint32_t fill = 0;
    int i;
    for (i = 0; i < NREG; i++)
        a[i] = (float)R[i] * sz;
#define RDF(p) spu_rdf(w, b, (p))
#define WRF(i, v) (any |= spu_wr(w, b, (int32_t)(a[i] + 0.5f), (v)))
    for (i = R_MLSAME; i < NREG; i++) {        /* (a write a sample further on: the slot it skips, the last one's sample
                                                * again before anything reads it, the mean of the two after) */
        const int32_t m_ = (int32_t)(a[i] + 0.5f), mp_ = (int32_t)((float)R[i] * szp + 0.5f);
        if (m_ > mp_ && (i == R_MLSAME || i == R_MRSAME || i == R_MLDIFF || i == R_MRDIFF || i >= R_MLAPF1)) {
            w[spu_at(b, m_ - 1)] = w[spu_at(b, m_ - 2)];
            fill |= 1u << i;
        }
    }
    {
        static const uint8_t WR_RD[4][2] = {
            {R_MLSAME, R_DLSAME}, {R_MRSAME, R_DRSAME}, {R_MLDIFF, R_DRDIFF}, {R_MRDIFF, R_DLDIFF}
        };
        static const uint8_t ML[4] = {R_MLCOMB1, R_MLCOMB2, R_MLCOMB3, R_MLCOMB4};
        static const uint8_t MR[4] = {R_MRCOMB1, R_MRCOMB2, R_MRCOMB3, R_MRCOMB4};
#ifdef __clang__
#pragma clang loop unroll(disable)
#endif
        for (int k = 0; k < 4; k++) {
            iir = RDF(a[WR_RD[k][0]] - 1.0f);
            WRF(WR_RD[k][0], (x + RDF(a[WR_RD[k][1]]) * vw - iir) * vi + iir);
        }
        l = r = 0.0f;
#ifdef __clang__
#pragma clang loop unroll(disable)
#endif
        for (int k = 0; k < 4; k++) {
            float lv = s->vcomb[k] * RDF(a[ML[k]]);
            l = k ? l + lv : lv;
        }
#ifdef __clang__
#pragma clang loop unroll(disable)
#endif
        for (int k = 0; k < 4; k++) {
            float rv = s->vcomb[k] * RDF(a[MR[k]]);
            r = k ? r + rv : rv;
        }
    }
#ifdef __clang__
#pragma clang loop unroll(disable)
#endif
    for (int k = 0; k < 2; k++) {
        const float va = k ? s->vapf2 : s->vapf1;
        const float da = a[k ? R_DAPF2 : R_DAPF1];
        const int ml = k ? R_MLAPF2 : R_MLAPF1, mr = k ? R_MRAPF2 : R_MRAPF1;
        d = RDF(a[ml] - da);
        l -= va * d;
        WRF(ml, l);
        l = l * va + d;
        d = RDF(a[mr] - da);
        r -= va * d;
        WRF(mr, r);
        r = r * va + d;
    }
#undef RDF
#undef WRF
    for (i = R_MLSAME; fill && i < NREG; i++)
        if (fill >> i & 1u) {
            const int32_t m_ = (int32_t)(a[i] + 0.5f);
            w[spu_at(b, m_ - 1)] = (int16_t)(((int32_t)w[spu_at(b, m_ - 1)] + (int32_t)w[spu_at(b, m_)]) >> 1);
        }
    s->base = (b + 1u) & SPU_MASK;
    *lo = l;
    *ro = r;
    return any;
}

/* room in the four lines for a piece's ticks (n at most, and a first sample waiting for the next) */
static inline uint32_t spu_room(spu_t *s, int n)
{
    uint32_t w = s->w;
    int c, i;
    if (w + (uint32_t)n < 64u)
        return w;
    for (c = 0; c < 4; c++) {
        float *l = c < 2 ? s->in[c] : s->up[c - 2];
        for (i = 0; i <= SPU_PAST; i++)
            l[i] = l[w - SPU_PAST + (uint32_t)i];
    }
    return SPU_PAST;
}

/* the half-band on n ticks: y = g * (hc * c + the ten pairs of side taps), z a tick's oldest (19 before it), c its
 * centre tap. Both ways: the decimator's side taps are all second samples and its centre a first one, 9 ticks back;
 * an interpolator's sample between two inputs has no centre (hc 0). Two passes of five pairs, whose numbers fit the
 * registers */
static __attribute__((noinline)) void spu_fir(const float *z, const float *c, float hc, float g, float *restrict y,
                                              int n)
{
    int t;
    for (t = 0; t < n; t++) {
        const float *p = z + t;
        float v = hc * c[t];
        v += SPU_HB[0] * (p[10] + p[9]);
        v += SPU_HB[1] * (p[11] + p[8]);
        v += SPU_HB[2] * (p[12] + p[7]);
        v += SPU_HB[3] * (p[13] + p[6]);
        v += SPU_HB[4] * (p[14] + p[5]);
        y[t] = v;
    }
    for (t = 0; t < n; t++) {
        const float *p = z + t;
        float v = y[t];
        v += SPU_HB[5] * (p[15] + p[4]);
        v += SPU_HB[6] * (p[16] + p[3]);
        v += SPU_HB[7] * (p[17] + p[2]);
        v += SPU_HB[8] * (p[18] + p[1]);
        v += SPU_HB[9] * (p[19] + p[0]);
        y[t] = v * g;
    }
}
