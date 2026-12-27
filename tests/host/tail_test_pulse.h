/* SPDX-License-Identifier: MPL-2.0 */
/* The pulse's tails (app/dsp/pulse_tail.h): a part of tail_test.c, on its takes and measures. A voice's phases go with the
 * note, so a tail is its voice's waveform, not only its level; what is left between them is
 *   the saw's aliases, which the voice has and a slot hardly (its error on high notes, and all there is of a high note under a
 *   low cutoff), and the skirt of a filter near half the rate (tone).
 *   tone     the largest difference of an octave from the note up to 6 kHz, while it is within 36 dB of the whole */
#define IV_NOISE 50                              /* TP_X2: past its intervals (pulse.h PULSE_IV_NOISE) */
static double octave_energy(const float *x, uint32_t n, double lo, double hi)
{
    const uint32_t w = 2048;
    double s = 0.0, m;
    for (uint32_t o = 0; o + w <= n; o += 2 * w)
        for (double f = ceil(lo * w / 44100.0); f < hi * w / 44100.0; f += 1.0)
            phase_at(x + o, w, f / (double)w, &m), s += m;
    return s;
}
static double tone(int note, uint32_t at, uint32_t n)
{
    const double f0 = 440.0 * pow(2.0, (note - 69.0) / 12.0) * 0.84;
    const double all = octave_energy(A.l + at, n, f0, 6000.0);
    double worst = 0.0;
    for (double f = f0; f < 4200.0; f *= 2.0) {
        const double hi = f * 2.0 < 6000.0 ? f * 2.0 : 6000.0;
        const double a = octave_energy(A.l + at, n, f, hi), b = octave_energy(B.l + at, n, f, hi);
        if (a > all * 2.5e-4 && fabs(dbp(b / a)) > fabs(worst))
            worst = dbp(b / a);
    }
    return worst;
}
/* a pulse sound with its release and what else is asked (v < 0: as the preset has it) */
typedef struct { const char *name; int r, p, v, p2, v2; } psound_t;
static void psound(const psound_t *s)
{
    sounds(s->name);
    if (s->r >= 0)
        par[0][TP_R] = (uint8_t)s->r;
    if (s->v >= 0)
        par[0][s->p] = (uint8_t)s->v;
    if (s->v2 >= 0)
        par[0][s->p2] = (uint8_t)s->v2;
}
#define AS(name, r) {name, r, 0, -1, 0, -1}

/* every preset that qualifies, low to high, let go early and late */
static void pulse_match(void)
{
    static const struct { psound_t s; double err, win, tone; } T[] = {
        {AS("wide pad", -1), -24, 0.45, 1.3}, {AS("ensemble", -1), -22, 0.35, 1.3},
        {AS("deep chord", -1), -9, 0.7, 1.3}, {AS("glow chord", -1), -13, 1.7, 1.3},
        {AS("supersaw", 96), -27, 0.25, 1.3}, {AS("rave chord", 96), -18, 0.55, 1.3},
        {AS("organ chord", 96), -10, 0.4, 1.3}, {AS("pulse stab", 96), -18, 0.5, 1.3},
        {AS("pulse brass", 96), -22, 0.2, 1.3}, {AS("pulse pluck", 96), -7, 1.1, 1.3},
        {AS("reed", 96), -10, 0.15, 1.3}, {AS("pulse lead", 96), -5, 0.25, 1.3},
        {{"supersaw", 106, TP_CUT, 69, TP_E3, 5}, -12, 0.95, 1.3}, {{"supersaw", 96, TP_CUT, 118, 0, -1}, -50, 0.1, 1.3},
        {{"supersaw", 96, TP_HPF, 60, TP_RES, 90}, -16, 0.5, 1.3}, {{"supersaw", 96, TP_FTYPE, FT_LP12, TP_CUT, 70}, -12, 0.75, 1.3},
        {{"supersaw", 96, TP_FTYPE, FT_HP12, TP_CUT, 60}, -40, 0.2, 1.3}, {{"supersaw", 96, TP_FTYPE, FT_BP12, TP_CUT, 80}, -40, 0.15, 1.3},
        {{"supersaw", 96, TP_FENV, 20, TP_CUT, 90}, -14, 0.7, 1.3}   /* (the filter closes as it rings) */, {AS("supersaw", 127), -26, 0.2, 1.3}};
    char what[96];
    printf("%-34s %8s %7s %6s %6s\n", "a pulse tail in a slot", "error dB", "window", "tone", "step");
    for (int i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        double err = -200.0, win = 0.0, tn = 0.0, st = 0.0;
        int went = 1;
        for (int late = 0; late < 2; late++)
            for (int note = 28; note <= 100; note += 12) {
                const uint32_t hold = MS(late ? 1100 : 90);
                double e, w, o;
                psound(&T[i].s);
                for (int k = 0; k < 2; k++) {
                    rec_t *x = k ? &B : &A;
                    start(x, k ? TAIL_N : 0);
                    synth_note_on(S, 0, note, 100, 0, 1);
                    go(x, hold);
                    synth_note_off(S, 0, 1);
                    go(x, 2 * N);                    /* (a filter that still falls holds it a moment) */
                    if (k)
                        for (int b = 0; b < 40 && slots_used() == 0; b++)
                            go(x, N);
                    went &= !k || (in_pool(note) >= 0 && in_voice(note) < 0);
                    go(x, hold + MS(900) - x->n);
                }
                const match_t m = match(100, hold);
                e = m.err, w = fabs(m.win), o = fabs(tone(note, hold, MS(500)));
                if (getenv("V"))
                    printf("      %-14s %3d %-5s %7.1f %6.2f %6.2f %6.2f\n", T[i].s.name, note, late ? "late" : "early", e, m.win, o, m.step);
                err = fmax(err, e), win = fmax(win, w), tn = fmax(tn, o);
                st = fmax(st, (double)(step(B.l + hold - 64, 320) / step(A.l + hold - 1024, 2048)));
            }
        printf("%-13s r %3d, %3d at %3d, %3d at %3d %8.1f %7.2f %6.2f %6.2f\n", T[i].s.name, T[i].s.r, T[i].s.p, T[i].s.v,
               T[i].s.p2, T[i].s.v2, err, win, tn, st);
        snprintf(what, sizeof what, "%s (%d): its tail in a slot as in its voice", T[i].s.name, i);
        check(what, went && err < T[i].err && win < T[i].win && tn < T[i].tone && st < 1.4);
    }
}
/* what a slot doesn't play on: the note stays in its voice, the same samples */
static void pulse_stays(void)
{
    static const struct { const char *what; psound_t s; } T[] = {
        {"a ring", AS("metal ring", 110)}, {"tape", AS("string box", 110)}, {"legato", {"supersaw", 110, TP_VMODE, VM_LEGATO, 0, -1}},
        {"the ladder", {"supersaw", 110, TP_FTYPE, FT_LADDER, 0, -1}}, {"the noise", {"supersaw", 110, TP_X2, IV_NOISE, 0, -1}},
        {"a release under 0.1 s", {"supersaw", 20, 0, -1, 0, -1}}, {"an LFO past its four knobs", {"ensemble", 110, TP_LDEST, LD_SYNTH, TP_LX, 4}}};
    char what[96];
    for (int i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        psound(&T[i].s);
        if (T[i].s.p2 == TP_LX)
            par[0][TP_LTYPE] = LT_WAVE, par[0][TP_LAMT] = 60;
        const int moved = pair(52, 100, MS(700), MS(600));
        snprintf(what, sizeof what, "%s: the note stays in its voice", T[i].what);
        check(what, !moved && !slots_used() && same(&A, &B, A.n) && peak(A.l + MS(700), 64) > 1e-3f);
    }
    /* a filter that falls fast: in its voice until it is slow enough, then a slot */
    psound(&(psound_t){"supersaw", 110, TP_FENV, 127, TP_FD, 50});
    par[0][TP_FR] = 45, par[0][TP_FS] = 127, par[0][TP_CUT] = 50;
    start(&B, TAIL_N);
    synth_note_on(S, 0, 52, 100, 0, 1);
    go(&B, MS(300));
    synth_note_off(S, 0, 1);
    go(&B, N);
    const int waits = slots_used() == 0;
    go(&B, MS(900));
    check("a filter still falling fast: its voice first, a slot after", waits && slots_used() == 1);
}

/* ---- what a slot follows ---- */
enum { PF_LOCK, PF_RAMP, PF_BACK, PF_BEND, PF_MUTE, PF_LFO, PF_GLFO, PF_ENGINE };
typedef struct { const char *what; int k, p, v, p2, v2; double err, win, click; } pf_t;
static int pulse_take(rec_t *o, int slots, const psound_t *s, const pf_t *f, int note)
{
    int in;
    psound(s);
    start(o, slots);
    synth_note_on(S, 0, note, 100, 0, 1);
    go(o, MS(400));
    synth_note_off(S, 0, 1);
    go(o, 8 * N);
    change = o->n;
    in = in_pool(note) >= 0 && in_voice(note) < 0;
    for (int t = 0; t < 120; t++) {
        const int g = t < 60 ? t : 60;
        switch (f ? f->k : -1) {
        case PF_LOCK:
            synth_lock(S, 0, f->p, f->v);
            if (f->p2)
                synth_lock(S, 0, f->p2, f->v2);
            break;
        case PF_RAMP: synth_lock(S, 0, f->p, par[0][f->p] + (f->v - par[0][f->p]) * g / 60); break;
        case PF_BACK: synth_lock(S, 0, f->p, t < 40 ? f->v : LOCK_NONE); break;
        case PF_BEND: synth_perf(S, 0)->pitch_c = (int16_t)(f->v * sin(t * 0.1)); break;
        case PF_MUTE: synth_perf(S, 0)->mute = t < 30; break;
        case PF_LFO:
            par[0][TP_LTYPE] = LT_WAVE, par[0][TP_LSPEED] = 60, par[0][TP_LAMT] = (uint8_t)f->v2;
            par[0][TP_LX] = (uint8_t)f->v, par[0][TP_LDEST] = (uint8_t)f->p;
            break;
        case PF_GLFO:
            par[SY_GLFO_TRK][TP_LTYPE] = 1 + GS_SINE, par[SY_GLFO_TRK][TP_LSPEED] = 90, par[SY_GLFO_TRK][TP_LAMT] = 90;
            par[SY_GLFO_TRK][TP_LX] = 1, par[SY_GLFO_TRK][TP_LDEST] = (uint8_t)f->v;
            break;
        case PF_ENGINE: par[0][TP_ENGINE] = EG_VOX, par[0][TP_E1] = 3, par[0][TP_E4] = 127; break;
        default: break;
        }
        go(o, N);
    }
    return in;
}
static void pulse_follows(void)
{
    static const psound_t AT[] = {{"supersaw", 110, TP_CUT, 74, TP_RES, 60}, AS("wide pad", 110), {"supersaw", 110, TP_CUT, 112, 0, -1}};
    static const int NOTE[] = {45, 57, 52};
    static const pf_t F[] = {
        {"the width of the pulse (E1)", PF_LOCK, TP_E1, 110, 0, 0, -29, 0.15, 0.1},
        {"the detune (E2)", PF_RAMP, TP_E2, 120, 0, 0, -28, 0.2, 0.1},
        {"the voices (E3)", PF_LOCK, TP_E3, 5, 0, 0, -10, 0.6, 0.4},
        {"the spread (E4)", PF_LOCK, TP_E4, 127, 0, 0, -28, 0.15, 0.1},
        {"the first interval (X1)", PF_LOCK, TP_X1, 32, 0, 0, -10, 0.4, 0.45},
        {"the second interval (X2)", PF_LOCK, TP_X2, 20, 0, 0, -12, 0.3, 0.35},
        {"the saw (X4)", PF_LOCK, TP_X4, 20, 0, 0, -29, 0.15, 0.1},
        {"the cutoff at once, down", PF_LOCK, TP_CUT, 40, 0, 0, -34, 0.3, 0.15},
        {"the cutoff at once, up", PF_LOCK, TP_CUT, 120, 0, 0, -35, 0.15, 0.1},
        {"the cutoff swept up", PF_RAMP, TP_CUT, 127, 0, 0, -27, 0.15, 0.18},
        {"the cutoff swept down", PF_RAMP, TP_CUT, 20, 0, 0, -31, 0.45, 0.1},
        {"the cutoff up and back", PF_BACK, TP_CUT, 118, 0, 0, -30, 0.15, 0.1},
        {"the resonance", PF_LOCK, TP_RES, 120, 0, 0, -21, 0.35, 0.18},
        {"the resonance and the cutoff", PF_LOCK, TP_RES, 110, TP_CUT, 95, -17, 0.6, 0.22},
        {"the envelope's reach", PF_LOCK, TP_FENV, 110, 0, 0, -27, 0.15, 0.15},
        {"the envelope's reach, down", PF_LOCK, TP_FENV, 10, 0, 0, -27, 0.15, 0.6},
        {"the filter's release", PF_LOCK, TP_FR, 60, TP_FENV, 100, -28, 0.15, 0.12},
        {"the keytrack", PF_LOCK, TP_KTRK, 127, 0, 0, -29, 0.15, 0.1},
        {"a gentler low-pass", PF_LOCK, TP_FTYPE, FT_LP12, 0, 0, -25, 0.15, 0.1},
        {"a high-pass", PF_LOCK, TP_FTYPE, FT_HP12, 0, 0, -13, 0.7, 0.1},
        {"a band-pass", PF_LOCK, TP_FTYPE, FT_BP12, 0, 0, -14, 0.6, 0.15},
        {"the filter's type and back", PF_BACK, TP_FTYPE, FT_LP12, 0, 0, -20, 0.2, 0.35},
        {"the low cut", PF_LOCK, TP_HPF, 80, 0, 0, -23, 0.2, 0.12},
        {"the release", PF_LOCK, TP_R, 70, 0, 0, -27, 0.35, 0.1},
        {"the release, longer", PF_LOCK, TP_R, 122, 0, 0, -28, 0.15, 0.1},
        {"the volume", PF_RAMP, TP_VOLUME, 20, 0, 0, -29, 0.15, 0.1},
        {"the pan", PF_LOCK, TP_PAN, 20, 0, 0, -28, 0.15, 0.1},
        {"the octave", PF_BACK, TP_OCT, 3, 0, 0, -12, 0.25, 0.22},
        {"a bend", PF_BEND, 0, 300, 0, 0, -20, 0.2, 0.2},
        {"a mute and back", PF_MUTE, 0, 0, 0, 0, -25, 0.7, 0.1},
        {"the track's LFO on the cutoff", PF_LFO, LD_FILTER, 0, 0, 90, -28, 0.3, 0.12},
        {"the track's LFO on the width", PF_LFO, LD_SYNTH, 0, 0, 90, -28, 0.15, 0.12},
        {"the track's LFO on the pitch", PF_LFO, LD_AMP, 1, 0, 20, -18, 0.25, 0.12},
        {"the shared LFO on the cutoff", PF_GLFO, 0, GD_CUT, 0, 0, -28, 0.3, 0.12},
        {"another engine on the track", PF_ENGINE, 0, 0, 0, 0, -28, 0.15, 0.1},
    };
    char what[96];
    printf("%-34s %8s %7s %6s %7s\n", "a pulse slot follows", "error dB", "window", "click", "change");
    for (int i = 0; i < (int)(sizeof F / sizeof F[0]); i++) {
        double err = -200.0, win = 0.0, click = 0.0, heard = -200.0;
        int in = 1;
        for (int j = 0; j < (int)(sizeof AT / sizeof AT[0]); j++) {
            pf_t f = F[i];
            if (f.k == PF_LFO)
                f.v2 = F[i].v2;
            pulse_take(&C, 0, &AT[j], 0, NOTE[j]);
            pulse_take(&A, 0, &AT[j], &f, NOTE[j]);
            in &= pulse_take(&B, TAIL_N, &AT[j], &f, NOTE[j]);
            const double e = error_db(change), w = fabs(match(100, change).win), c = clicks();
            for (uint32_t o = change; o < A.n; o++)
                C.l[o] -= A.l[o], C.r[o] -= A.r[o];
            const double h = dbp((sum2(C.l + change, A.n - change) + sum2(C.r + change, A.n - change)) / (double)A.n);
            if (getenv("V"))
                printf("      %-30s %d %7.1f %6.2f %6.3f %7.1f\n", f.what, j, e, w, c, h);
            err = fmax(err, e), win = fmax(win, w), click = fmax(click, c), heard = fmax(heard, h);
        }
        printf("%-34s %8.1f %7.2f %6.3f %7.1f\n", F[i].what, err, win, click, heard);
        snprintf(what, sizeof what, "a pulse slot follows %s, as the voice", F[i].what);
        check(what, in && err < F[i].err && win < F[i].win && click < F[i].click && (heard > -60.0 || F[i].k == PF_ENGINE));
    }
}

/* ---- the hand-over, the ends ---- */
static void pulse_hand_over(void)
{
    static const struct { psound_t s; int note; } AT[] = {
        {{"supersaw", 110, TP_CUT, 74, TP_HPF, 50}, 45}, {AS("supersaw", 110), 64}, {AS("reed", 110), 76}, {AS("glow chord", 110), 57}};
    char what[96];
    for (int i = 0; i < (int)(sizeof AT / sizeof AT[0]); i++) {
        double worst = -200.0, st = 0.0;
        int moved = 1;
        psound(&AT[i].s);
        for (uint32_t k = 0; k < 128; k++) {
            const uint32_t hold = MS(20) + k;    /* (its attack may still rise) */
            pair(AT[i].note, 100, hold + (k & 1 ? MS(300) : 0), MS(20));
            moved &= slots_used() == 1;
            /* 64 frames before to 250 after: the first chunk, and the first of the half rate's after it */
            const uint32_t at = hold + (k & 1 ? MS(300) : 0);
            for (uint32_t o = at - 64; o + 64 < at + 256; o += 32)
                st = fmax(st, (double)step(B.l + o, 65) / fmax((double)step(A.l + at - 512, 1024), 1e-9));
            worst = fmax(worst, error_db(at));
        }
        printf("    %s %d let go at each of 128 frames: error %.1f dB at most, step %.3f\n", AT[i].s.name, AT[i].note, worst, st);
        snprintf(what, sizeof what, "%s %d: the same wherever in a chunk it is let go", AT[i].s.name, AT[i].note);
        check(what, moved && worst < -12.0 && st < 1.15);
    }
    /* a gain on its way as the note goes */
    static const struct { const char *what; int from, to, mute; } G[] = {
        {"the volume down", 110, 20, 0}, {"the volume up", 30, 120, 0}, {"a mute", 110, 110, 1}};
    for (int i = 0; i < 3; i++) {
        double worst = 0.0;
        int went = 1;
        for (uint32_t k = 0; k < 64; k += 3) {
            double e[2];
            for (int m = 0; m < 2; m++) {
                rec_t *o = m ? &B : &A;
                psound(&(psound_t){"supersaw", 110, TP_CUT, 60, TP_VOLUME, G[i].from});
                start(o, m ? TAIL_N : 0);
                synth_note_on(S, 0, 48, 120, 0, 1);
                go(o, MS(400));
                synth_lock(S, 0, TP_VOLUME, G[i].to);
                synth_perf(S, 0)->mute = (uint8_t)G[i].mute;
                go(o, k + 1);
                synth_note_off(S, 0, 1);
                go(o, MS(20));
                went &= !m || slots_used() == 1;
                e[m] = top_step(o, MS(400), MS(19));
                synth_perf(S, 0)->mute = 0;
            }
            worst = fmax(worst, e[1] / e[0]);
        }
        printf("    supersaw, %s as it goes: the largest step %.3f of the voice's\n", G[i].what, worst);
        snprintf(what, sizeof what, "supersaw, %s as the note goes to a slot: no click", G[i].what);
        check(what, went && worst < 1.25);
    }
}
static void pulse_ends(void)
{
    static const struct { psound_t s; int drive; } T[] = {
        {{"supersaw", 90, TP_VOLUME, 127, 0, -1}, 0}, {{"supersaw", 90, TP_VOLUME, 127, 0, -1}, 127},
        {{"wide pad", 80, TP_CUT, 40, TP_RES, 127}, 0}, {{"glow chord", 90, TP_VOLUME, 127, 0, -1}, 0}};
    static const struct { const char *what; int p, v, p2, v2; } AW[] = {
        {"the ladder", TP_FTYPE, FT_LADDER, 0, 0}, {"the noise", TP_X2, IV_NOISE, 0, 0}, {"the ring", TP_X1, 32, TP_X3, 90},
        {"tape", TP_CTYPE, CT_TAPE, TP_CMIX, 127}};
    char what[96];
    for (int i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        double e[2] = {0, 0}, len[2] = {0, 0};
        int over = 1;
        for (int note = 36; note <= 76; note += 8) {
            psound(&T[i].s);
            if (T[i].drive)
                par[0][TP_CTYPE] = CT_DRIVE, par[0][TP_CAMT] = 127, par[0][TP_CTONE] = 64, par[0][TP_CMIX] = 127;
            pair(note, 110, MS(400), LEN - MS(400) - N);
            for (int m = 0; m < 2; m++) {
                const rec_t *o = m ? &B : &A;
                const uint32_t k = end_of(o);
                over &= k + 64 < o->n;
                e[m] = fmax(e[m], (double)peak(o->l + k - 44, 44));
                len[m] = fmax(len[m], (double)(k - MS(400)) / 44.1);
            }
            over &= !synth_voices_used(S);
        }
        printf("    %s, drive %d: over in %.0f ms (the voice %.0f), its last millisecond at most %.6f (%.6f)\n", T[i].s.name,
               T[i].drive, len[1], len[0], e[1], e[0]);
        snprintf(what, sizeof what, "%s (%d): a slot ends, as quietly as a voice", T[i].s.name, i);
        check(what, over && e[1] < fmax(e[0] * 1.5, 1.5e-4) && len[1] > len[0] - 20.0 && len[1] < len[0] + 150.0);
    }
    for (int i = 0; i < (int)(sizeof AW / sizeof AW[0]); i++) {
        psound(&(psound_t){"supersaw", 120, 0, -1, 0, -1});
        start(&B, TAIL_N);
        synth_note_on(S, 0, 52, 110, 0, 1);
        go(&B, MS(500));
        synth_note_off(S, 0, 1);
        go(&B, 4 * N);
        const int went = slots_used() == 1;
        const uint32_t at = B.n;
        par[0][AW[i].p] = (uint8_t)AW[i].v;
        if (AW[i].p2)
            par[0][AW[i].p2] = (uint8_t)AW[i].v2;
        go(&B, MS(30));
        const int early = slots_used();
        go(&B, MS(50));
        const double was = top_step(&B, at - MS(20), MS(20)), now = top_step(&B, at, MS(79));
        printf("    %s put on a pulse track: slots %d, then %d; the largest step %.3f of before's\n", AW[i].what, early,
               slots_used(), now / was);
        snprintf(what, sizeof what, "%s put on by hand: the pulse's tail fades out, no click", AW[i].what);
        check(what, went && early == 1 && slots_used() == 0 && now < was * 1.3);
    }
}
/* the same samples whatever the stretches, but for the rounding of a sum that starts anew at each */
static void pulse_lengths(void)
{
    static const int ODD[] = {1, 37, 218, 3, 129, 64, 7, 255, 96, 0}, ONES[] = {1, 0};
    static const int *const CUT[2] = {ODD, ONES};
    double worst = -200.0;
    for (int k = 0; k < 2; k++)
        for (int c = 40; c <= 110; c += 35)
            for (int m = 0; m < 2; m++) {
                rec_t *o = m ? &B : &A;
                psound(&(psound_t){"supersaw", 100, TP_CUT, c, TP_HPF, 40});
                cuts = m ? CUT[k] : WHOLE;
                start(o, TAIL_N);
                synth_note_on(S, 0, 50, 100, 0, 1);
                go(o, MS(200) + 43);
                synth_note_off(S, 0, 1);
                go(o, MS(700));
                if (m)
                    worst = fmax(worst, error_db(0));
            }
    cuts = WHOLE;
    printf("    a pulse slot in other stretches: %.1f dB apart\n", worst);
    check("a pulse slot sounds the same whatever the stretches", worst < -60.0);
}
/* every pulse knob moved at random under the tails: finite, no growth, the slots used and all over at the end */
static int pulse_random(void)
{
    static const char *const NAME[8] = {"supersaw", "wide pad", "ensemble", "glow chord", "reed", "rave chord", "grand", "supersaw"};
    static const uint16_t K[] = {TP_E1, TP_E2, TP_E3, TP_E4, TP_X1, TP_X2, TP_X3, TP_X4, TP_CUT, TP_RES, TP_FENV, TP_KTRK, TP_FTYPE, TP_HPF,
                                 TP_FR, TP_R, TP_VOLUME, TP_PAN, TP_OCT, TP_LTYPE};
    float top[2] = {0, 0};
    int ok = 1, flag = 0;
    for (int m = 0; m < 2; m++) {
        uint32_t held[NTRK] = {0}, tag = 0, most = 0;
        memset(par, 0, sizeof par);
        for (int t = 0; t < NTRK; t++)
            sound(t, NAME[t]), par[t][TP_R] = (uint8_t)(70 + 6 * t), par[t][TP_VOLUME] = 50;
        start(&B, m ? TAIL_N : 0);
        rng = 7;
        for (int e = 0; e < 4000; e++) {
            const int t = (int)rnd(NTRK), k = (int)rnd(sizeof K / sizeof K[0]), v = (int)rnd(128), what = (int)rnd(8);
            if (what < 4)
                synth_lock(S, t, K[k], v & 1 ? LOCK_NONE : K[k] == TP_FTYPE ? v % NFT : K[k] == TP_OCT ? v % 5 :
                           K[k] == TP_LTYPE ? v % NLT : K[k] == TP_X1 ? v % 50 : K[k] == TP_X2 ? v % 51 :
                           K[k] == TP_E3 ? v % 7 : K[k] == TP_VOLUME ? v / 2 : v);
            else if (what == 4)
                synth_perf(S, t)->pitch_c = (int16_t)(v < 64 ? 0 : (v - 96) * 40);
            else {
                if (held[t])
                    synth_note_off(S, t, held[t]);
                held[t] = 0;
                if (v & 3)
                    synth_note_on(S, t, 24 + v * 80 / 128, 1 + v, 0, held[t] = ++tag);
            }
            for (uint32_t q = 1 + rnd(4); q; q--) {
                go(0, 1 + rnd(N));
                for (int i = 0; i < N; i++)
                    ok &= isfinite(L[i]) && isfinite(R[i]);
                top[m] = fmaxf(top[m], peak(L, N));
            }
            most = (uint32_t)slots_used() > most ? (uint32_t)slots_used() : most;
        }
        synth_all_off(S, -1);
        for (int b = 0; b < 172 * 60 && synth_voices_used(S); b++)
            go(0, N);
        if (!m)
            flag = fq_flag_take();
        ok &= !synth_voices_used(S) && (!m || most == TAIL_N);
    }
    printf("    random pulse playing: a sink's flag without the pool %d; peak %.2f, without the pool %.2f\n", flag, (double)top[1], (double)top[0]);
    return ok && top[1] < 1.5f * top[0];
}
static void pulse_tails(void)
{
    pulse_match();
    pulse_stays();
    pulse_follows();
    pulse_hand_over();
    pulse_ends();
    pulse_lengths();
    check("random pulse playing: finite, bounded, every slot used and all of them end", pulse_random());
}
