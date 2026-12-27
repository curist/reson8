/* SPDX-License-Identifier: MPL-2.0 */
/* The tail pool: a released note rings on in one of TAIL_N slots (synth.c tail_t), and its voice is free. A slot is not a
 * voice: it holds only what is left of the note, and makes it a cheaper way. What is the same for every engine is here: which
 * note moves and when (tail_sweep), what of the track it follows (tail_follow), the read from 22,050 Hz and the gains
 * (tail_render), and its end. An engine that opts in is in TAIL_EG and brings its part of tail_t's union and, a case each in
 * the switches here:
 *   fits   whether a note can go now, past what is asked of every engine (tail_fits)
 *   take   its part from the voice's row and its first samples, or 0 while the note must stay (tail_sweep)
 *   move   the pitch by a ratio, the release, its knobs, and what it cannot follow (away: tail_follow)
 *   run    m samples at 22,050 Hz, the low cut on them (tail_run), its level kept (tail_lvl)
 * They are the hybrid's (hybrid.h hyb_slot_t: the note's partials as resonators, no filter), VOX's (vox.h vox_slot_t: a cycle of
 * its settled sound, looped, and after it the voice's low-pass, tail_flt_t) and the pulse's (pulse_tail.h: its stack with its
 * filter and envelopes; it runs at 44,100 Hz too, where its filter is open).
 *
 * What a slot cannot play on stays in its voice, as every note does without a pool: a track of one voice (its next key takes
 * the note over), a character, a mod envelope, a bend or glide on its way; of the hybrid's, a note whose attack is still
 * sounding or whose partials have a change of rate ahead that would be heard (it goes when there is none: mostly within a second
 * of the strike; a bowed or blown one goes at once), a filter, an LFO; of VOX's, one with breath or still scooping up, any filter but a low-pass, an LFO; the pulse's are in
 * pulse_tail.h.
 *
 * What moves later it follows: at each chunk's start, where a voice makes its own (voice_chunk), tail_follow reads the same
 * plan of the track, so the volume, the pan, a mute, a bend, the octave, the release, the low cut, the decay and the damper
 * (the pedal) reach it from the same locks, lanes and throws, and VOX's and the pulse's own knobs, cutoff and resonance. The
 * hybrid's tone is the strike's in a voice too; its slot does not follow the stretch, a filter, or an LFO of the track's own
 * but on the volume, the pan, the pitch, the release and the resonance. VOX's does not follow the breath (the same knob, X1),
 * another type of filter, or an LFO but on those, the cutoff, the filter envelope's reach and the key tracking. No slot follows a character that runs in the voice (ring,
 * tape). Where a lock or a MOD lane of the project can put on what the engine's slot doesn't follow, in any of the track's
 * patterns, its notes keep their voices (synth_tails_keep); where one can move the damper, the release or the octave, the hybrid's decaying
 * notes wait for their partials' last rate. Put on by hand, or by a sound picked, it fades the track's tails
 * out over TAIL_AWAY.
 *
 * A costly start belongs to the slot's first render (tail_render: VOX's cycle), which either core takes, not to tail_sweep.
 *
 * tail_sweep and tail_end run on the first core between renders; a slot is an item of the cores' queue (synth.h NITEM), and
 * a render touches the slot alone. */
#ifdef PLAT_HOST
HOST_INSTR int synth_host_tails = TAIL_N;            /* (the slots in use: 0 is the sound without the pool) */
#define TAIL_SLOTS synth_host_tails
#else
#define TAIL_SLOTS TAIL_N
#endif
#define TAIL_QUIET 4.46683592e-4f                    /* (-67 dB) a slot whose level is under it ends: 30 dB lower
                                                      * before an effect that lifts what is quiet (trk_lifts) */
#define TAIL_FADE 4                                  /* a slot ended early: its gains to 0 over the next three chunks, 4.4 ms
                                                      * (retrig's time, RT_FLOOR_S), so nothing of the low cut's is left */
#define TAIL_AWAY 42                                 /* the same for a filter or character put on the track: 60 ms */

/* the slot's note faded out from its next chunk on (the load, the panic) */
static void tail_end(tail_t *z)
{
    if (tail_on(z) && (!z->fade || z->fade > TAIL_FADE))
        z->fade = TAIL_FADE;
}
/* the slot whose note is the quietest, if quieter than below, one on its way out aside; -1 none */
static int tail_quiet(const synth_t *s, float below)
{
    int i, best = -1;
    for (i = 0; i < TAIL_N; i++)
        if (tail_on(&s->tail[i]) && !s->tail[i].fade && tail_level(&s->tail[i]) < below) {
            below = tail_level(&s->tail[i]);
            best = i;
        }
    return best;
}
/* whether a slot of the engine plays on through a filter of the type (none: FT_DYNAMIC) */
static int tail_filters(int engine, int type)
{
    return type == FT_DYNAMIC || (engine == EG_VOX && (type == FT_LP12 || type == FT_LP24));
}

/* a voice's low-pass in a slot (flt_step at the tail's rate): the states carried over with the envelope on them, the
 * coefficients made a chunk at a time and only while something moves. One wide open (15 kHz or more) is left
 * out, its states kept where the sound is for when it closes */
static __attribute__((minsize, noinline)) void tail_flt_set(tail_flt_t *f, float kq)
{
    const float hz = 50.0f * sy_qexp2(f->cut + f->env * f->oct), r = fm_minf(fm_maxf(hz, 50.0f), 9900.0f) * (2.0f * INV_SR);
    float a3;
    f->on = f->type != FT_DYNAMIC && hz < 15000.0f;
    f->kq = kq;
    qm_tpt(r, kq, &f->a1, &f->a2, &a3);
    if (f->type == FT_LP24)
        qm_tpt(r, 1.41421356f, &f->b1, &f->b2, &a3);
}
/* a stage's low-pass over n samples */
static __attribute__((noinline)) void tail_svf(float *s, float a1, float a2, float *x, int n)
{
    const float g = a2 / a1;
    float u = s[0], w = s[1];
    int i = (n + 1) >> 1;
#define SVF_STEP(i) do { \
        const float band = a1 * (u + g * (x[i] - w)), d = g * band, low = w + d; \
        u = band + band - u; \
        w = low + d; \
        x[i] = low; \
    } while (0)
    if (n & 1) {                                     /* (two samples a turn: an odd one is the first turn's second) */
        x--;
        goto odd;
    }
    if (i)
        do {
            SVF_STEP(0);
odd:
            SVF_STEP(1);
            x += 2;
        } while (--i);
#undef SVF_STEP
    s[0] = fm_flush(u);
    s[1] = fm_flush(w);
}
/* a stage's states from the voice's rate to the slot's: what they stand for is the band and the low after the last sample x
 * (s0 the band and g times the high, s1 the low and g times the band; g is a2 / a1). owed: x has not been through yet. Where
 * the voice's cannot tell the two apart, or the slot's stage would ring at its rate's end (7.8 kHz up), it starts settled on
 * x. Returns that low */
static __attribute__((minsize, noinline)) float tail_svf_take(float *s, float a1, float a2, float k, float g2, float x, int owed)
{
    const float g = a2 / a1, d = 1.0f + g * (g - k);
    float v1 = 0.0f, v2 = x;
    if (owed) {
        tail_svf(s, a1, a2, &v2, 1);
        v1 = (s[1] - v2) / g;
    } else if (d > 0.02f) {
        v1 = (s[0] - g * (x - s[1])) / d;
        v2 = s[1] - g * v1;
    }
    s[0] = g2 < 2.0f ? v1 + g2 * (x - k * v1 - v2) : 0.0f;
    s[1] = g2 < 2.0f ? v2 + g2 * v1 : x;
    return v2;
}
/* x: the engine's last sample at 22,050 Hz with the envelope, amp, on, owed: its frame is still to come. The voice's low cut
 * comes before its filter and the slot's after, so the lows it took go back into the states. Returns the filter's last
 * output */
static __attribute__((minsize, noinline)) float tail_flt_take(tail_flt_t *f, const voice_t *v, float amp, float x, int owed)
{
    const float low = v->c.hpk > 0.0f ? (v->hp[0] + v->hp[1]) * amp : 0.0f;
    float y = x;
    int i;
    f->type = v->c.ftype;
    f->cut = v->c.cut_oct;
    f->env = v->flt.level;
    f->oct = v->c.fenv_oct;
    tail_flt_set(f, v->c.kq);
    for (i = 0; i < 4; i++)
        f->f[i] = v->f[i] * amp + (i & 1 ? low : 0.0f);
    if (f->type != FT_DYNAMIC) {                     /* (one left out too: the voice's lags a little) */
        y = tail_svf_take(f->f, v->a1, v->a2, f->kq, f->a2 / f->a1, x, owed);
        if (f->type == FT_LP24)
            y = tail_svf_take(f->f + 2, v->b1, v->b2, 1.41421356f, f->b2 / f->b1, y, owed);
    }
    return y;
}
/* the cutoff's octaves at a note of the track, on their way from what they were */
static __attribute__((minsize, noinline)) float tail_cutoff(const voice_plan_t *q, float note, float was)
{
    return glide_to(was, q->flt.cut + q->flt.ktrk * (note - 60.0f) * (1.0f / 12.0f));
}
/* a chunk's turn: moved, the plan's or the resonance res since the last; vg the velocity's gain (tail_sweep), which the filter
 * envelope's depth has the velocity from */
static __attribute__((minsize, noinline)) void tail_flt_move(tail_flt_t *f, const voice_plan_t *q, int moved, float note, float res,
                                                             float vg)
{
    const float was = f->cut;
    if (moved) {
        f->type = q->flt.ftype;
        f->oct = q->flt.fenv * (0.5f + 0.5f * qm_sqrt((vg - 0.25f) * (1.0f / 0.75f)));
    }
    f->cut = tail_cutoff(q, note, was);
    f->env = f->env < 1e-4f ? 0.0f : f->env * q->env.c[7] * q->env.c[7] * q->env.c[7] * q->env.c[7];
    if (moved || f->cut != was || (f->env != 0.0f && f->oct != 0.0f))
        tail_flt_set(f, res == q->flt.res ? q->flt.kq : res_kq(res));
}
static __attribute__((minsize, noinline)) void tail_flt_run(tail_flt_t *f, float *x, int n)
{
    if (n <= 0)
        return;
    if (!f->on) {
        f->f[1] = f->f[3] = x[n - 1];
        f->f[0] = f->f[2] = 0.0f;
    } else {
        tail_svf(f->f, f->a1, f->a2, x, n);
        if (f->type == FT_LP24)
            tail_svf(f->f + 2, f->b1, f->b2, x, n);
    }
}
/* the voice's low cut (low_cut) on n tail samples: each of its two low-passes takes the two output samples of a tail's as one
 * step, the first of them halfway from the last tail sample (hx: each one's last input). What a stage leaves of its input,
 * x less the low-pass, is p of what it left before and the rest of the input's step, as its gain at 0 Hz is 1 */
static __attribute__((noinline)) void tail_cut(tail_t *z, float *t, int n)
{
    const float k = z->hpk, p = (1.0f - k) * (1.0f - k), c = 1.0f - k - k * (1.0f - k) * 0.5f;
    float x0, x1 = z->hx[0], u0, u1 = z->hx[1], v = u1 - z->hp[1];
    int i = (n + 1) >> 1;
    if (n <= 0)
        return;
    if (k <= 0.0f) {
        z->hp[0] = z->hp[1] = 0.0f;
        z->hx[0] = z->hx[1] = t[n - 1];
        return;
    }
#define CUT_STEP(i, x, u, x1, u1) do { \
        x = t[i]; \
        u = p * u1 + c * (x - x1); \
        v = p * v + c * (u - u1); \
        t[i] = v; \
    } while (0)
    if (n & 1) {                                     /* (as in tail_svf) */
        x0 = x1;
        u0 = u1;
        t--;
        goto odd;
    }
    do {
        CUT_STEP(0, x0, u0, x1, u1);
odd:
        CUT_STEP(1, x1, u1, x0, u0);
        t += 2;
    } while (--i);
#undef CUT_STEP
    z->hp[0] = fm_flush(x1 - u1);
    z->hp[1] = fm_flush(u1 - v);
    z->hx[0] = x1;
    z->hx[1] = u1;
}
/* whether the pool can play on the released note of a voice, whatever its engine */
static __attribute__((minsize)) int tail_fits(const synth_t *s, const voice_t *v)
{
    const trk_plan_t *tp = &s->pl.t[v->trk < NTRK ? v->trk : 0];
    return v->trk < NTRK && !(s->tail_keep >> v->trk & 1) && !v->steal_phase && !v->fresh && v->o[0] <= 0.5f &&
           vm_polyphonic(P_far(&s->pl, v->trk, TP_VMODE)) && v->c.ctype == CT_OFF &&
           tp->me_p[0] == LD_NONE && tp->me_p[1] == LD_NONE && v->me[0].level == 0.0f && v->me[1].level == 0.0f &&   /* (a mod
                                                      * envelope or what a lock left of one, */
           tp->pb_step == 0.0f && fm_fabsf(v->pitch_cur - v->pitch) <= 0.005f;   /* a bend, a glide) */
}
static __attribute__((minsize)) int plain_tail_fits(const synth_t *s, const voice_t *v)   /* and the hybrid's and VOX's own */
{
    return tail_filters(v->engine, v->c.ftype) && P_far(&s->pl, v->trk, TP_LTYPE) == LT_OFF &&
           !(s->pl.t[v->trk].mv | (s->pl.gmask >> v->trk & 1) | v->gl_part) &&   /* (an LFO) */
           P_far(&s->pl, v->trk, TP_X1) == s->pl.par[v->trk][TP_X1];
}
/* a slot's first samples, n of its two made (the other in its first render): the voice's low cut goes on in it, the envelope
 * on its states. They stand after the voice's last sample, which t[0] is when the read is half past it; else it is the next */
static __attribute__((minsize)) void tail_first(tail_t *z, const voice_t *v, float amp, float *t, int n)
{
    z->hp[0] = z->hp[1] = z->hx[0] = z->hx[1] = 0.0f;
    if (z->hpk > 0.0f) {
        const float k = z->half ? 0.0f : z->hpk, x = t[0];
        z->hp[0] = v->hp[0] * amp;
        z->hp[1] = v->hp[1] * amp;
        z->hp[0] += k * (x - z->hp[0]);
        z->hp[1] += k * (x - z->hp[0] - z->hp[1]);
        z->hx[0] = x;
        z->hx[1] = x - z->hp[0];
        t[0] = z->hx[1] - z->hp[1];
        tail_cut(z, t + 1, n - 1);
    }
    z->cur = t[0];
    z->nxt = t[1];
}
/* the hybrid's note into the slot, its first two samples made; 0: it stays */
static __attribute__((minsize)) int hyb_tail_take(tail_t *z, const voice_t *v, float amp, int late)
{
    float t[4];                                      /* (hyb_slot_run clears four at a time) */
    int half;
    if (!hyb_slot_take(&z->hyb, (const hyb_voice_t *)(const void *)v->own->x, v->c.ex, amp, v->c.env[3], late, &half))
        return 0;
    hyb_slot_run(&z->hyb, t, 2);
    z->half = (uint8_t)half;
    tail_first(z, v, amp, t, 2);
    return 1;
}
/* VOX's: its cycle, and the second sample, are made in the slot's first render (tail_render) */
static __attribute__((minsize)) int vox_tail_take(tail_t *z, const voice_t *v, float amp)
{
    const vox_t *x = (const vox_t *)(const void *)v->own->x;
    const int left = SY_CHUNK - v->pos % SY_CHUNK;
    float end = v->amp.level * v->steal_gain, t[2] = {0.0f, 0.0f};
    int k;
    for (k = left / SUB; k > 0 && v->pos % SY_CHUNK; k--)
        end *= v->c.env[3];
    if (!vox_slot_take(&z->vox, x, v->pitch_cur + v->c.pitch_off * 0.01f, (int)v->c.ek[VOX_VIB_K], (int)v->c.ex[VOX_HUMAN_K], amp,
                       left, end))
        return 0;
    t[0] = tail_flt_take(&z->vflt, v, amp, x->last * amp, x->half);
    z->half = !x->half;                              /* (it owes its last half-rate sample, or that one is out) */
    tail_first(z, v, amp, t, 1);
    return 1;
}
/* m samples of the slot's engine into t, the low cut on them */
static void tail_run(tail_t *z, float *t, int m)
{
    switch (z->engine) {
    case EG_PULSE: pulse_tail_run(z, t, m); break;
    case EG_VOX:
        vox_slot_run(&z->vox, t, m);
        tail_flt_run(&z->vflt, t, m);
        tail_cut(z, t, m);
        break;
    default:
        hyb_slot_run(&z->hyb, t, m);
        tail_cut(z, t, m);
        break;
    }
}
#define TAIL_EG (1u << EG_HYBRID | 1u << EG_PULSE | 1u << EG_VOX)   /* the engines with a tail */
/* the engine knob that spreads the keys, by its place in KB_P: the pulse's E4, the hybrid's X3 */
static inline int tail_width(int engine) { return engine == EG_PULSE ? 3 : 6; }
/* the released notes the pool can play on, into the free slots; their voices free */
static __attribute__((minsize, noinline)) void tail_sweep(synth_t *s)
{
    int i, j = 0;
    if (s->tail_shut)
        return;
    EACH_VOICE(i, sounding(s)) {
        voice_t *v = &s->v[i];
        const float amp = v->amp_cur * v->steal_gain;
        tail_t *z;
        int ok;
        if (v->amp.stage != ENV_RELEASE || !(TAIL_EG >> v->engine & 1u) || !tail_fits(s, v))
            continue;
        ok = v->engine == EG_PULSE ? pulse_tail_fits(s, v) : plain_tail_fits(s, v);
        if (!ok)
            continue;
        while (j < TAIL_SLOTS && tail_on(&s->tail[j]))
            j++;
        if (j >= TAIL_SLOTS)
            return;
        z = &s->tail[j];
        z->hpk = v->c.hpk;
        z->half = 0;
        switch (v->engine) {
        case EG_PULSE: pulse_tail_take(z, v, amp); break;
        case EG_VOX: ok = s->pl.vox && vox_tail_take(z, v, amp); break;
        default: ok = hyb_tail_take(z, v, amp, s->tail_late >> v->trk & 1); break;
        }
        if (!ok)
            continue;
        z->engine = v->engine;
        z->trk = v->trk;
        z->note = v->note;
        if (v->engine != EG_VOX)
            z->hyb.width = (uint8_t)v->c.ex[tail_width(v->engine)];
        z->pos = (uint8_t)v->pos;
        z->ck = v->ck;
        z->fade = 0;
        z->gen = (uint8_t)(s->pl.t[v->trk].cq_gen - 1);
        z->gl = v->c.mute ? 0.0f : v->c.gl;
        z->gr = v->c.mute ? 0.0f : v->c.gr;
        z->glc = v->glc;
        z->grc = v->grc;
        z->gls = (z->gl - z->glc) / (float)(SY_CHUNK - z->pos);   /* (a gain on its way is there at the chunk's end) */
        z->grs = (z->gr - z->grc) / (float)(SY_CHUNK - z->pos);
        z->vg = 0.25f + 0.75f * v->vel * v->vel;
        z->res = v->c.kres * 0.25f;
        z->tsec = v->tsec;
        z->pit = v->pitch_cur + v->c.pitch_off * 0.01f;
        z->shown = v->amp.level / fm_maxf(tail_lvl(z), 1e-9f);
        z->cost_m = v->engine == EG_VOX ? v->cost_m : v->cost_m * 0.5f;   /* (a guess, until its first render) */
        v->amp.stage = v->flt.stage = ENV_OFF;
        v->amp.level = v->flt.level = v->amp_cur = v->amp_step = 0.0f;
        s->vsnd &= ~VBIT(i);
    }
}
/* parameter p of the track under the track's own LFO (off, on destination d), 0..127 */
static __attribute__((minsize, noinline)) float tail_par(const synth_plan_t *pl, int trk, int p, float off)
{
    return fm_clampf((float)P_far(pl, trk, p) + off, 0.0f, 127.0f);
}
/* a chunk's turn: the values voice_chunk makes for a voice of the track (chunk_plan, chunk_lfo, chunk_bend), those a
 * tail hears. The gains ramp over the chunk */
static __attribute__((minsize, noinline)) void tail_follow(const synth_plan_t *pl, tail_t *z)
{
    const trk_plan_t *tp = &pl->t[z->trk];
    const voice_plan_t *q = &tp->set;
    voice_plan_t mine;
    const int k = z->ck < pl->nck ? z->ck : pl->nck - 1, trk = z->trk, oc = P_far(pl, trk, TP_OCT);
    const int moves = tp->mv | (pl->gmask >> trk & 1), own = P_far(pl, trk, TP_ENGINE) == z->engine;   /* (another engine's
                                                      * knobs mean something else: it keeps what it had) */
    const uint8_t *kb = own ? tp->kb : 0;
    const int d = moves ? tp->ldest : LD_NONE;
    float pit, rel, kr = 1.0f, off = 0.0f, lenv = 1.0f, g = 0.0f, lvl, quiet = AMP_TAIL_END;   /* (where a voice ends) */
    int gd = -1, away, again;
    z->ck++;
    if (moves) {
        static const uint8_t PUT[] = {TP_CUT, TP_RES, 0, TP_PAN};   /* (GD_*: a parameter of the plan's, or not) */
        int gt = 0;
        if (tp->lf_in > 0.0f || tp->lf_out > 0.0f)
            lenv = lfo_fade(tp, z->tsec);
        off = tp->loff[k] * lenv;
        if (pl->gmask >> trk & 1 && (g = pl->goff[k]) != 0.0f) {
            gd = glfo_dest(pl->par[SY_GLFO_TRK]);
            gt = gd <= GD_PAN ? PUT[gd] : 0;
        }
        if (d >= 0 || gt) {                     /* (chunk_lfo's way: the plan's, with what they move in its place) */
            mine = *q;
            q = &mine;
            if (gt)
                plan_put(tp, &mine, gt, tail_par(pl, trk, gt, 0.0f), g);
            if (d >= 0)                              /* (both on one: over the other's) */
                plan_put(tp, &mine, d, tail_par(pl, trk, d, off), d == gt ? g : 0.0f);
        }
    }
    z->tsec += CHUNK_S;
    again = moves || z->gen != (uint8_t)tp->cq_gen;
    if (again) {
        const float res = fm_minf(fm_maxf(q->flt.res, 0.0f), 1.0f);
        float l = q->gain.l, r = q->gain.r, x;
        z->hpk = q->flt.hpk;
        if (z->engine != EG_VOX) {
            if (kb)
                z->hyb.width = kb[tail_width(z->engine)];
            if (z->hyb.width) {
                x = q->gain.pan + note_pan(z->engine, z->note, z->pul.vi, z->hyb.width);   /* (vi: the pulse's alone reads it) */
                pan_gains(x, &l, &r);
            }
        }
        z->res = glide_to(z->res, res);
        x = z->vg * q->gain.vol * q->gain.vol * (1.0f - (1.0f - tp->lgain[k]) * lenv) * (1.0f - 0.6f * z->res);
        if (gd == GD_VOL)
            x *= fm_minf(fm_maxf(1.0f + g * (1.0f / 127.0f), 0.0f), 2.0f);
        if (q->flt.mute)
            x = 0.0f;
#ifdef PLAT_HOST
        if (!(synth_host_solo >> trk & 1u))
            x = 0.0f;
#endif
        z->gl = l * x * FQ_ONE(FQ_TRK);
        z->gr = r * x * FQ_ONE(FQ_TRK);
        z->gen = (uint8_t)(tp->cq_gen - (moves || z->res != res));
    }
    pit = (float)tp->bend_c + tp->pb_base + tp->pb_step * (float)(k + 1);
    if (moves)
        pit += tp->lpitch[k] * lenv + ((d == LD_PITCH ? off : 0.0f) + (gd == GD_PITCH ? g : 0.0f)) * (1200.0f / 127.0f);
    pit = (float)z->note + (pit + (float)((oc > 4 ? 4 : oc) - 2) * 1200.0f) * 0.01f;
    if (fm_fabsf(pit - z->pit) > 0.005f) {           /* (half a cent, as hyb_tune) */
        kr = sy_qexp2((pit - z->pit) * (1 / 12.0f));
        z->pit = pit;
    }
    rel = q->env.c[3];
    away = !tail_filters(z->engine, q->flt.ftype);
    switch (z->engine) {
    case EG_PULSE:
        pulse_tail_move(tp, q, z, kb, kr, d);
        away = !pulse_tail_plays(&z->pul.g, q->flt.ftype) || tp->lx_on;
        break;
    case EG_VOX:
        vox_slot_move(&z->vox, pl->vox, z->pit, kb, rel * rel * rel * rel);
        tail_flt_move(&z->vflt, q, again, (float)z->note, z->res, z->vg);
        away |= kb && ((d >= TP_E1 && d <= TP_E4) || tp->lx_on);   /* (an LFO on a knob of its own, put on by hand) */
        break;
    default:
        hyb_slot_move(&z->hyb, kr, rel, kb);
        quiet = TAIL_QUIET;
        break;
    }
    lvl = tail_lvl(z);
    if (lvl < quiet && (lvl < quiet * (1.0f / 32.0f) || !trk_lifts(pl, trk)))
        tail_end(z);
    if (!z->fade && (away || (tp->mv & CP_RUN)))     /* (a character its voices would run) */
        z->fade = TAIL_AWAY;
    if (z->fade) {                                   /* (on its way out: a share of what is left, all of it in the last chunk) */
        const float left = (float)--z->fade;
        z->gl = z->glc * (left - 1.0f) / left;
        z->gr = z->grc * (left - 1.0f) / left;
    }
    z->gls = (z->gl - z->glc) * (1.0f / SY_CHUNK);
    z->grs = (z->gr - z->grc) * (1.0f / SY_CHUNK);
}
/* n output samples from the tail's t (t[0] and t[1] the two the read stands between), through the gains into the bus pair l, r.
 * A tail sample goes through the gains once: an output sample on it is that, one between two is their mean (of halves: what
 * is converted is half a sample, so no sum of two passes an int32). Returns the
 * largest of the samples (fq_mag), which no mean passes: tail_render has the range from it */
static uint32_t tail_out(const float *t, const tail_t *z, float *l, float *r, int n)
{
    float gl = z->glc * 0.5f, gr = z->grc * 0.5f, a = *t++;
    float ls = z->gls * 0.5f, rs = z->grs * 0.5f;
    uint32_t m = fq_mag(a);
    int32_t pl, pr, q;
    int i;
    if (z->half) {                                   /* (the read is past t[0], and the gains' place with it) */
        gl -= ls;
        gr -= rs;
    }
    ls += ls;
    rs += rs;
    pl = fq_cvt(a * gl);
    pr = fq_cvt(a * gr);
#define NEXT() (a = *t++, gl += ls, gr += rs, m = fq_mag(a) > m ? fq_mag(a) : m)
#define MEAN(o, p, g) (q = fq_cvt(a * (g)), fq_add(&(o), (uint32_t)(p) + (uint32_t)q), (p) = q)
#define TWO(i) do { \
        NEXT(); \
        fq_add(&l[i], (uint32_t)pl << 1); \
        MEAN(l[(i) + 1], pl, gl); \
        fq_add(&r[i], (uint32_t)pr << 1); \
        MEAN(r[(i) + 1], pr, gr); \
    } while (0)
    if (z->half && n) {
        NEXT();
        MEAN(l[0], pl, gl);
        MEAN(r[0], pr, gr);
        l++, r++, n--;
    }
    i = (n + 2) >> 2;
    if (n & 2) {                                     /* (four a turn: two over are the first turn's second half) */
        l -= 2, r -= 2;
        goto two;
    }
    if (i)
        do {
            TWO(0);
two:
            TWO(2);
            l += 4, r += 4;
        } while (--i);
    if (n & 1) {
        fq_add(l, (uint32_t)pl << 1);
        fq_add(r, (uint32_t)pr << 1);
    }
#undef TWO
#undef MEAN
#undef NEXT
    return m;
}
/* n output samples of a slot that runs at 44,100 Hz */
static uint32_t tail_out_full(const float *t, const tail_t *z, float *l, float *r, int n)
{
    const float ls = z->gls, rs = z->grs;
    float gl = z->glc, gr = z->grc;
    uint32_t m = 0;
    int i = (n + 1) >> 1;
#define FULL_OUT(i) do { \
        const float a = t[i]; \
        m = fq_mag(a) > m ? fq_mag(a) : m; \
        fq_add(&l[i], (uint32_t)fq_cvt(a * gl)); \
        fq_add(&r[i], (uint32_t)fq_cvt(a * gr)); \
        gl += ls; \
        gr += rs; \
    } while (0)
    if (n & 1) {
        t--, l--, r--;
        goto odd;
    }
    if (i)
        do {
            FULL_OUT(0);
odd:
            FULL_OUT(1);
            t += 2, l += 2, r += 2;
        } while (--i);
#undef FULL_OUT
    return m;
}
/* whether samples up to the magnitude m stay within the sinks' limit through the chunk's gains. They are not negative, so
 * they order as their bits do, a NaN over the numbers */
static inline __attribute__((always_inline)) int tail_in_range(const tail_t *z, uint32_t m)
{
    const int32_t a = (int32_t)fq_get(&z->glc), b = (int32_t)fq_get(&z->grc), c = (int32_t)fq_get(&z->gl),
                  d = (int32_t)fq_get(&z->gr), e = a > b ? a : b, f = c > d ? c : d;
    return FQ_MAG_CLEAR(fq_unmag(m) * fq_unmag((uint32_t)(e > f ? e : f)));
}
/* a slot's n frames into a core's bus pair, chunk by chunk (voice_render's place for a voice) */
static __attribute__((noinline)) void tail_render(const synth_plan_t *restrict pl, tail_t *restrict z, const core_own_t *co,
                                                  float (*restrict pair)[SYN_BUS], uint32_t n)
{
    float *l = pair[0], *r = pair[1], t[SY_CHUNK + 7];
    const uint32_t t0 = co->clk ? co->clk() : 0u, all = n;
    const int engine = z->engine;
    if (engine == EG_VOX && vox_slot_new(&z->vox)) {   /* (its cycle, and the sample tail_sweep left) */
        vox_slot_start(&z->vox, pl->vox);
        tail_run(z, &z->nxt, 1);
    }
    while (n && tail_on(z)) {
        const int m = SY_CHUNK - z->pos < (int)n ? SY_CHUNK - z->pos : (int)n;
        uint32_t big;
        if (z->pos == 0)
            tail_follow(pl, z);
        t[0] = z->cur;
        if (z->engine == EG_PULSE && z->pul.full) {  /* (its cur, mid and nxt are three samples on end) */
            t[1] = z->pul.mid;
            t[2] = z->nxt;
            tail_run(z, t + 3, m);
            big = tail_out_full(t, z, l, r, m);
            z->cur = t[m];
            z->pul.mid = t[m + 1];
            z->nxt = t[m + 2];
        } else {
            const int adv = (z->half + m) >> 1;
            t[1] = z->nxt;
            tail_run(z, t + 2, adv);
            big = tail_out(t, z, l, r, m);
            z->cur = t[adv];
            z->nxt = t[adv + 1];
            z->half = (z->half + m) & 1;
        }
        if (__builtin_expect(!tail_in_range(z, big), 0))
            *co->fq = 1u;
        z->glc += z->gls * (float)m;
        z->grc += z->grs * (float)m;
        z->pos = (uint8_t)(z->pos + m);
        if (z->pos >= SY_CHUNK) {
            z->pos = 0;
            z->gls = z->grs = 0.0f;
            z->glc = z->gl;
            z->grc = z->gr;
            if (z->fade == 1)
                z->engine = 0;
        }
        l += m, r += m, n -= (uint32_t)m;
    }
    if (co->clk) {
        const uint32_t tk = co->clk() - t0;
        if (all >= 32u)                              /* (a running mean of a frame's, as a voice's) */
            z->cost_m += ((float)tk / (float)all - z->cost_m) * 0.25f;
        *co->tails += tk;
        co->prof[engine < NENGINE ? engine : 0] += tk;
    }
}
