/* SPDX-License-Identifier: MPL-2.0 */
/* VOX's tails in the pool (app/dsp/vox.h vox_slot_t), part of tail_test.c. A slot loops one cycle of the voice's sound under
 * the same gestures, and the voice's own formants wander on, so samples part within a second and levels are the measure:
 *   bands    the rms difference of 27 third-octave levels, 93 ms windows, those within 40 dB of the loudest
 *   level    the largest difference in level over 100 ms, while the full tail is over -72 dBFS
 * and beside them the same between two full voices that differ in their random draws alone */
#define VF 4096
static void vf_fft(double *re, double *im)
{
    for (int i = 1, j = 0; i < VF; i++) {
        int b = VF >> 1;
        for (; j & b; b >>= 1)
            j ^= b;
        j ^= b;
        if (i < j) {
            double t = re[i];
            re[i] = re[j], re[j] = t;
            t = im[i], im[i] = im[j], im[j] = t;
        }
    }
    for (int len = 2; len <= VF; len <<= 1)
        for (int i = 0; i < VF; i += len)
            for (int k = 0; k < len / 2; k++) {
                const double a = -6.283185307179586 * k / len, c = cos(a), s = sin(a);
                double *p = &re[i + k], *q = &im[i + k], *u = &re[i + k + len / 2], *v = &im[i + k + len / 2];
                const double x = *u * c - *v * s, y = *u * s + *v * c;
                *u = *p - x, *v = *q - y, *p += x, *q += y;
            }
}
enum { VBANDS = 27 };
static void vf_bands(const float *x, double *e)
{
    static double re[VF], im[VF];
    for (int i = 0; i < VF; i++)
        re[i] = (double)x[i] * (0.5 - 0.5 * cos(6.283185307 * i / VF)), im[i] = 0.0;
    vf_fft(re, im);
    for (int b = 0; b < VBANDS; b++) {
        const int lo = (int)(4.0 * pow(2.0, (4 + b) / 3.0)), hi = (int)(4.0 * pow(2.0, (5 + b) / 3.0));
        e[b] = 0.0;
        for (int i = lo; i < hi && i < VF / 2; i++)
            e[b] += re[i] * re[i] + im[i] * im[i];
    }
}
typedef struct { double bands, level, step; } vmatch_t;   /* (step: the hand-over's largest, in parts of the full one's) */
static vmatch_t vmatch(const rec_t *a, const rec_t *b, uint32_t at)
{
    vmatch_t m = {0.0, 0.0, 0.0};
    int n = 0;
    for (uint32_t o = at; o + VF <= a->n; o += VF) {
        double x[VBANDS], y[VBANDS], top = 0.0;
        if (dbp(sum2(a->l + o, VF) / VF) < -72.0)
            break;
        vf_bands(a->l + o, x), vf_bands(b->l + o, y);
        for (int k = 0; k < VBANDS; k++)
            top = fmax(top, x[k]);
        for (int k = 0; k < VBANDS; k++)
            if (x[k] > top * 1e-4) {
                const double d = dbp((y[k] + 1e-12) / (x[k] + 1e-12));
                m.bands += d * d, n++;
            }
    }
    m.bands = n ? sqrt(m.bands / n) : 99.0;
    for (uint32_t o = at; o + MS(100) <= a->n; o += MS(100)) {
        const double p = sum2(a->l + o, MS(100)), q = sum2(b->l + o, MS(100));
        if (dbp(p / MS(100)) > -72.0 && fabs(dbp(q / p)) > fabs(m.level))
            m.level = dbp(q / p);
    }
    m.step = (double)(step(b->l + at - 256, 768) / step(a->l + at - 256, 768));
    return m;
}
static int vpair(int note, int vel, uint32_t hold, uint32_t tail)
{
    int moved = 0;
    for (int k = 0; k < 3; k++) {
        rec_t *o = k == 2 ? &C : k ? &B : &A;
        start(o, k == 1 ? TAIL_N : 0);
        if (k == 2) {                            /* (another draw: the voice's second note) */
            synth_note_on(S, 0, 60, 1, 0, 9);
            go(0, 7 * N);
            synth_cut(S);
        }
        synth_note_on(S, 0, note, vel, 0, 1);
        go(o, hold);
        synth_note_off(S, 0, 1);
        go(o, 1);
        if (k == 1)
            moved = in_pool(note) >= 0 && in_voice(note) < 0;
        go(o, tail - 1);
    }
    return moved && same(&A, &B, hold);
}
/* the presets whose notes can go, on a poly track (the legato ones are not: one_voice's reason), and each's limits */
static const struct { const char *name; double bands, mean, level; } VP[] = {
    {"aah pad", 3.0, 1.4, 1.2}, {"monastery", 3.0, 1.5, 1.2}, {"alto", 2.5, 1.0, 1.1}, {"vox keys", 3.0, 1.0, 0.8},
    {"dew", 1.0, 0.5, 0.8}, {"undertone", 1.0, 0.5, 0.8}, {"vox brass", 1.6, 0.8, 0.8}, {"far aah", 3.2, 1.2, 1.0},
    {"far choir", 3.2, 1.2, 1.0}, {"low voice", 3.0, 1.0, 0.8}, {"closed hum", 1.8, 0.8, 0.8}, {"light voice", 1.8, 0.8, 0.8},
    {"low swell", 1.8, 0.9, 0.8}};
enum { NVP = sizeof VP / sizeof VP[0] };
static void poly(const char *name)               /* a preset on a poly track */
{
    sounds(name);
    par[0][TP_VMODE] = VM_POLY;
}
static void vox_matches(void)
{
    static const int NOTE[] = {36, 45, 52, 60, 64, 69, 74, 79}, HOLD[] = {300, 700, 2000};
    char what[96];
    printf("%-12s %6s %6s %6s %6s %5s  (other draws: mean, level)\n", "vox", "bands", "mean", "level", "step", "notes");
    for (int i = 0; i < NVP; i++) {
        double w = 0.0, sum = 0.0, lv = 0.0, st = 0.0, sum2_ = 0.0, lv2 = 0.0;
        int n = 0, low = 1, went = 1;
        for (int h = 0; h < 3; h++)
            for (int k = 0; k < 8; k++) {
                const uint32_t at = MS(HOLD[h]) + 37u * (uint32_t)k;
                vmatch_t m, c;
                int mv;
                poly(VP[i].name);
                mv = vpair(NOTE[k], 100, at, MS(1500));
                if (!mv) {                       /* (too low for the cycle: in its voice, the same samples) */
                    low &= NOTE[k] <= 52 && same(&A, &B, A.n);
                    continue;
                }
                m = vmatch(&A, &B, at), c = vmatch(&A, &C, at);
                if (m.bands > 90.0)              /* (silent by then: dew after two seconds) */
                    continue;
                n++;
                w = fmax(w, m.bands), sum += m.bands, lv = fmax(lv, fabs(m.level)), st = fmax(st, m.step);
                sum2_ += c.bands, lv2 = fmax(lv2, fabs(c.level));
            }
        went = n >= 12;
        printf("%-12s %6.2f %6.2f %6.2f %6.2f %5d  (%.2f, %.2f)\n", VP[i].name, w, sum / n, lv, st, n, sum2_ / n, lv2);
        snprintf(what, sizeof what, "%s: into a slot, but a note too low", VP[i].name);
        check(what, went && low);
        snprintf(what, sizeof what, "%s: its tail as the full one", VP[i].name);
        check(what, w <= VP[i].bands && sum / n <= VP[i].mean && lv <= VP[i].level);
        snprintf(what, sizeof what, "%s: no step at the hand-over", VP[i].name);
        check(what, st <= 1.5);
    }
}
/* let go at each place of two chunks, bare, through a low cut and through each low-pass at three cutoffs */
static void vox_places(void)
{
    static const struct { const char *name; int note, hpf, type, cut; } T[] = {
        {"aah pad", 57, 0, FT_DYNAMIC, 0}, {"aah pad", 57, 70, FT_DYNAMIC, 0}, {"far choir", 64, 0, FT_LP12, 50},
        {"far choir", 64, 60, FT_LP12, 92}, {"vox brass", 70, 0, FT_LP24, 100}, {"vox brass", 50, 0, FT_LP24, 110},
        {"low swell", 48, 60, FT_LP24, 70}, {"monastery", 72, 0, FT_LP12, 114}};
    char what[96];
    for (int i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        double worst = 0.0;
        int went = 1;
        poly(T[i].name);
        par[0][TP_HPF] = (uint8_t)T[i].hpf, par[0][TP_FTYPE] = (uint8_t)T[i].type, par[0][TP_CUT] = (uint8_t)T[i].cut;
        for (uint32_t k = 0; k < 128; k++) {
            const uint32_t at = MS(400) + k;
            went &= vpair(T[i].note, 100, at, MS(40));
            /* (the note's own steepest is measured over some turns of it: A's 20 ms about the place) */
            worst = fmax(worst, (double)(step(B.l + at - 2, 100) / step(A.l + at - MS(10), MS(20))));
        }
        printf("    %s %d, low cut %d, filter %d at %d: the largest step %.2f of the full one's\n", T[i].name, T[i].note, T[i].hpf,
               T[i].type, T[i].cut, worst);
        snprintf(what, sizeof what, "%s %d, filter %d: no step wherever in a chunk it is let go", T[i].name, T[i].note, T[i].type);
        check(what, went && worst <= 1.5);
    }
}
/* what keeps a vox note in its voice */
static void vox_stays(void)
{
    static const struct { const char *what; int p, v; } T[] = {
        {"breath", TP_X1, 40}, {"the ladder", TP_FTYPE, FT_LADDER}, {"a high-pass", TP_FTYPE, FT_HP12},
        {"a band-pass", TP_FTYPE, FT_BP12}, {"low and band-pass", TP_FTYPE, FT_LPBP}, {"legato", TP_VMODE, VM_LEGATO},
        {"tape", TP_CTYPE, CT_TAPE}, {"ring", TP_CTYPE, CT_RING}, {"an LFO", TP_LTYPE, LT_WAVE}};
    char what[96];
    for (int i = -1; i < (int)(sizeof T / sizeof T[0]); i++) {
        int mv;
        poly("aah pad");
        if (i >= 0)
            par[0][T[i].p] = (uint8_t)T[i].v;
        if (i >= 0 && T[i].p == TP_CTYPE)
            par[0][TP_CAMT] = 60, par[0][TP_CTONE] = 64, par[0][TP_CMIX] = 127;
        if (i >= 0 && T[i].p == TP_LTYPE)
            par[0][TP_LSPEED] = 60, par[0][TP_LAMT] = 80, par[0][TP_LDEST] = TP_E1, par[0][TP_LX] = 1;
        mv = vpair(60, 100, MS(700), MS(600));
        snprintf(what, sizeof what, "vox stays in its voice: %s", i < 0 ? "(nothing in the way: it goes)" : T[i].what);
        check(what, i < 0 ? mv : !mv && same(&A, &B, A.n));
    }
    poly("aah pad");
    vpair(60, 100, MS(20), MS(600));             /* (the scoop into the note) */
    {
        uint32_t k = MS(20);
        while (k < A.n && A.l[k] == B.l[k])
            k++;
        printf("    let go after 20 ms: in its voice %u ms more\n", (k - MS(20)) * 10 / 441);
        check("vox stays in its voice while it scoops into the note", k > MS(40));
    }
}
/* what moves under a tail, in a slot as in the voice: the change against the same in the voice, and against a slot that does
 * not hear of it, which has to be told apart (moved) */
enum { VF_VOL, VF_PAN, VF_MUTE, VF_JUMP, VF_FAR, VF_OCT_DN, VF_OCT_UP, VF_R, VF_HPF, VF_CUT, VF_CUT_SWEEP, VF_CUT_PERF, VF_RES,
       VF_E1, VF_E1_SWEEP, VF_E1_LANE, VF_E2, VF_E3, VF_X3, VF_X4, VF_ALL, VF_VIB, VF_HUMAN, VF_GCUT, VF_FIFTH, VF_ENGINE,
       VF_LFENV, VF_LKTRK };
static void vfollow_block(int k, int t)
{
    perf_t *p = synth_perf(S, 0);
    const int g = t < 60 ? t : 60;
    switch (k) {
    case VF_VOL: synth_lock(S, 0, TP_VOLUME, par[0][TP_VOLUME] * (90 - g) / 90); break;
    case VF_PAN: synth_lock(S, 0, TP_PAN, 64 + g); break;
    case VF_MUTE: p->mute = t < 40; break;
    case VF_JUMP: p->pitch_c = 200; break;
    case VF_FIFTH: p->pitch_c = 700; break;
    case VF_FAR: p->pitch_c = (int16_t)(-20 * g); break;
    case VF_OCT_DN: synth_lock(S, 0, TP_OCT, 1); break;
    case VF_OCT_UP: synth_lock(S, 0, TP_OCT, 3); break;
    case VF_R: synth_lock(S, 0, TP_R, 80); break;
    case VF_HPF: synth_lock(S, 0, TP_HPF, 90); break;
    case VF_CUT: synth_lock(S, 0, TP_CUT, 60); break;
    case VF_CUT_SWEEP: synth_lock(S, 0, TP_CUT, 100 - g); break;
    case VF_CUT_PERF: p->cut = (int8_t)(-g / 2); break;
    case VF_RES: synth_lock(S, 0, TP_RES, 110); break;
    case VF_E1: synth_lock(S, 0, TP_E1, 0); break;
    case VF_E1_SWEEP: synth_lock(S, 0, TP_E1, 64 + g); break;
    case VF_E1_LANE: synth_lock(S, 0, TP_E1, 64 + (int)(50.0 * sin(t * 0.05))); break;
    case VF_E2: synth_lock(S, 0, TP_E2, 110); break;
    case VF_E3: synth_lock(S, 0, TP_E3, 5); break;
    case VF_X3: synth_lock(S, 0, TP_X3, 127); break;
    case VF_X4: synth_lock(S, 0, TP_X4, 127); break;
    case VF_ALL: vfollow_block(VF_E1_LANE, t), vfollow_block(VF_JUMP, t), vfollow_block(VF_VOL, t); break;
    case VF_VIB: synth_lock(S, 0, TP_E4, 127); break;
    case VF_HUMAN: synth_lock(S, 0, TP_X2, 127); break;
    case VF_GCUT:
        par[SY_GLFO_TRK][TP_LTYPE] = 1 + GS_SINE, par[SY_GLFO_TRK][TP_LSPEED] = 70, par[SY_GLFO_TRK][TP_LAMT] = 127;
        par[SY_GLFO_TRK][TP_LX] = 1, par[SY_GLFO_TRK][TP_LDEST] = GD_CUT;
        break;
    case VF_LFENV: case VF_LKTRK:                /* (the track's own, put on by hand: a note let go under one stays) */
        par[0][TP_LTYPE] = LT_WAVE, par[0][TP_LSPEED] = 70, par[0][TP_LAMT] = 127;
        par[0][TP_LDEST] = LD_FILTER, par[0][TP_LX] = k == VF_LFENV ? 2 : 3;
        break;
    case VF_ENGINE: par[0][TP_ENGINE] = EG_HYBRID, par[0][TP_E1] = par[0][TP_E3] = 10; break;
    default: break;
    }
}
static int vfollow_take(rec_t *o, int slots, int k, const char *name, int note)   /* 1: in a slot at the change */
{
    int in;
    poly(name);
    par[0][TP_R] = 110;
    if (k == VF_CUT || k == VF_CUT_SWEEP || k == VF_CUT_PERF || k == VF_RES || k == VF_GCUT)
        par[0][TP_FTYPE] = FT_LP24, par[0][TP_CUT] = 100;
    if (k == VF_RES || k == VF_GCUT)
        par[0][TP_CUT] = 70;
    if (k == VF_LFENV || k == VF_LKTRK) {
        par[0][TP_FTYPE] = FT_LP24, par[0][TP_CUT] = 60, par[0][TP_KTRK] = 64;
        par[0][TP_FENV] = 80, par[0][TP_FS] = 127, par[0][TP_FR] = 110;
    }
    start(o, slots);
    synth_note_on(S, 0, note, 100, 0, 1);
    go(o, MS(500));
    synth_note_off(S, 0, 1);
    go(o, 8 * N);
    change = o->n;
    in = in_pool(note) >= 0 && in_voice(note) < 0;
    for (int t = 0; t < 170; t++) {
        if (o != &C)
            vfollow_block(k, t);
        go(o, N);
    }
    return in;
}
static void vox_follows(void)
{
    static const struct { int k; const char *what; double bands, level, click; } T[] = {
        {VF_VOL, "the volume down", 2, 1, 0.3}, {VF_PAN, "the pan", 2, 1, 0.3}, {VF_MUTE, "a mute that comes back", 6, 1.2, 0.3},
        {VF_JUMP, "a bend at once", 1.5, 0.8, 0.45}, {VF_FAR, "a bend an octave down", 1.6, 1.2, 0.4},
        {VF_FIFTH, "a fifth up at once", 3, 1, 0.3},
        {VF_OCT_DN, "the octave down", 1.7, 1.1, 0.8}, {VF_OCT_UP, "the octave up", 3.2, 1, 0.35},
        {VF_R, "a shorter release", 2, 1, 0.3}, {VF_HPF, "the low cut at once", 2, 1, 0.3},
        {VF_CUT, "the cutoff at once", 2.3, 1, 0.3}, {VF_CUT_SWEEP, "the cutoff down", 2, 1, 0.3},
        {VF_CUT_PERF, "the performance's cutoff", 2, 1, 0.3}, {VF_RES, "the resonance", 2, 1, 0.3},
        {VF_E1, "the vowel at once", 2.6, 1, 0.35}, {VF_E1_SWEEP, "the vowel up", 2.6, 1.6, 0.45},
        {VF_E1_LANE, "the vowel to and fro", 2.4, 1, 0.45}, {VF_E2, "the body", 2, 1, 0.3}, {VF_E3, "the effort", 2, 1, 0.3},
        {VF_X3, "soft", 2, 1, 0.3}, {VF_X4, "close", 2, 1, 0.3}, {VF_ALL, "the vowel, a bend and the volume", 4.2, 1.2, 0.45},
        {VF_VIB, "the vibrato", 2.4, 1.6, 0.35}, {VF_HUMAN, "human", 2.4, 1.6, 0.35},
        {VF_GCUT, "the shared LFO on the cutoff", 2, 1, 0.3}, {VF_ENGINE, "another engine on the track", 2, 1, 0.3},
        {VF_LFENV, "an LFO on the filter envelope", 2, 1, 0.3}, {VF_LKTRK, "an LFO on the key tracking", 2, 1, 0.3}};
    static const struct { const char *name; int note; } AT[] = {{"monastery", 48}, {"aah pad", 57}, {"far choir", 67}};
    char what[96];
    printf("%-34s %6s %6s %6s   %s\n", "a vox slot follows", "bands", "level", "click", "against a slot that does not: bands, level");
    for (int i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        double b = 0.0, l = 0.0, c = 0.0, nb = 0.0, nl = 0.0;
        int in = 1;
        for (int j = 0; j < 3; j++) {
            vmatch_t m;
            vfollow_take(&A, 0, T[i].k, AT[j].name, AT[j].note);
            in &= vfollow_take(&B, TAIL_N, T[i].k, AT[j].name, AT[j].note);
            in &= vfollow_take(&C, TAIL_N, T[i].k, AT[j].name, AT[j].note);
            m = vmatch(&A, &B, change);
            if (getenv("V"))
                printf("      %-28s %-10s %.2f %.2f %.3f\n", T[i].what, AT[j].name, m.bands, m.level, clicks());
            b = fmax(b, m.bands), l = fmax(l, fabs(m.level)), c = fmax(c, clicks());
            m = vmatch(&A, &C, change);
            nb = fmax(nb, m.bands), nl = fmax(nl, fabs(m.level));
        }
        printf("%-34s %6.2f %6.2f %6.3f   %.2f %.2f\n", T[i].what, b, l, c, nb, nl);
        snprintf(what, sizeof what, "a vox slot follows %s, as the voice", T[i].what);
        check(what, in && b <= T[i].bands && l <= T[i].level);
        snprintf(what, sizeof what, "a vox slot follows %s: no click", T[i].what);
        check(what, c <= T[i].click);
        snprintf(what, sizeof what, "a vox slot follows %s: one that does not is told apart", T[i].what);
        check(what, T[i].k == VF_ENGINE || nb > T[i].bands || nl > T[i].level);
    }
}
/* a note's level at the end, under a filter closed or put on by hand, and the take a slot is lost in */
static void vox_put_on(void)
{
    static const char *const WHAT[3] = {"the ladder is", "an LFO on the vowel is", "an LFO on human is"};
    char what[96];
    for (int k = 0; k < 3; k++) {
        double top;
        poly("aah pad");
        par[0][TP_R] = 110;
        for (int m = 0; m < 2; m++) {
            rec_t *o = m ? &B : &A;
            par[0][TP_FTYPE] = FT_DYNAMIC, par[0][TP_LTYPE] = LT_OFF;
            start(o, m ? TAIL_N : 0);
            synth_note_on(S, 0, 57, 100, 0, 1);
            go(o, MS(500));
            synth_note_off(S, 0, 1);
            go(o, 8 * N);
            change = o->n;
            if (!k)
                par[0][TP_FTYPE] = FT_LADDER, par[0][TP_CUT] = 90;
            else
                par[0][TP_LTYPE] = LT_WAVE, par[0][TP_LSPEED] = 70, par[0][TP_LAMT] = 127, par[0][TP_LDEST] = LD_SYNTH,
                par[0][TP_LX] = k == 1 ? 0 : 5;
            go(o, MS(200));
        }
        top = (double)step(A.l + change - 8 * N, 8 * N);
        snprintf(what, sizeof what, "a vox slot fades out when %s put on by hand, without a step", WHAT[k]);
        check(what, !slots_used() && peak(B.l + change + MS(75), MS(100)) == 0.0f &&
                        (double)step(B.l + change, MS(100)) <= 1.2 * top);
    }
}
