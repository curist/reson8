/* SPDX-License-Identifier: MPL-2.0 */
/* The pulse's part of the tail pool (tail.h; a piece of synth.c, as tail.h is): a released note's stack, its filter and its
 * envelopes run on in a slot (pulse.h pulse_slot_t). The stack is a ramp and its jumps, so its cost hardly depends on the
 * voices, and with the filter down (PULSE_HALF_HZ) the whole slot runs at 22,050 Hz; a lock, an LFO or a lane that opens the
 * filter brings it back to 44,100.
 *
 * What a voice of the pulse in release follows, it follows, once a chunk: the width, the detune, the voices, the spread, the
 * intervals and the saw; the cutoff, the resonance, the envelope's reach, the keytrack, the low cut, the filter's release and
 * its type; the pitch, the gains and the release; the track's LFO and the shared one on any of these. Not the ring, the
 * noise or the ladder (it hears its level, and here the envelope comes before the filter): a note with one of these stays in its
 * voice, as one of a track that can be given one does (engine.c tails_kept), and one put on by hand fades the tails out */
#define PULSE_HALF_HZ 4500.0f                        /* half the rate from here down, */
#define PULSE_FULL_HZ 5500.0f                        /* and the full one from here up */
#define PULSE_TAIL_REL 0.9753f                       /* the quickest release a slot takes, a sub-block: 0.1 s. A shorter one
                                                      * is over before its voice is missed */
#define PULSE_TAIL_OCT 0.25f                         /* the filter's envelope may move the cutoff this much a chunk, the slot's
                                                      * step: a note whose filter still falls faster waits in its voice */

static void tail_cut(tail_t *z, float *t, int n);
static float tail_cutoff(const voice_plan_t *q, float note, float was);

/* whether the slot can play on what a voice or a slot sounds now */
static int pulse_tail_plays(const pulse_pad_t *g, int ftype)
{
    return ftype != FT_LADDER && !(!g->plain && (g->ringed || g->o3 == PULSE_IV_NOISE));
}
static __attribute__((minsize, noinline)) int pulse_tail_fits(const synth_t *s, const voice_t *v)
{
    const trk_plan_t *tp = &s->pl.t[v->trk];
    const float f = v->c.env[7] * v->c.env[7];
    return v->own->meng_was == EG_PULSE && s->pl.par[v->trk][TP_ENGINE] == EG_PULSE && !tp->lx_on &&
           pulse_tail_plays((const pulse_pad_t *)(const void *)v->own->x, v->c.ftype) && v->c.env[3] >= PULSE_TAIL_REL &&
           v->flt.level * (1.0f - f * f) * fm_fabsf(v->c.fenv_oct) < PULSE_TAIL_OCT;
}
/* what the oscillators' steps are made of moved: their turns' lengths and the sum's climb */
static __attribute__((minsize, noinline)) void pulse_tail_turns(pulse_slot_t *p)
{
    const pulse_pad_t *g = &p->g;
    const int k = g->plain ? 1 : g->k;
    p->slope = 0.0f;
    for (int i = 0; i < k; i++) {
        const int o = g->plain ? 0 : g->o[i];
        const float inc = (float)(int32_t)g->inc[o];     /* (at most 0.45 of a turn: pulse_inc_of) */
        p->per[o] = 4294967296.0f / fm_maxf(inc, 1.0f);
        p->slope += pulse_lv_of(g, o)->as * inc;
    }
}
/* the phases on by d half samples at 44,100 Hz. To half the rate it is one on, as the run starts half a sample of its own before
 * its first, and two back a stage of the filter, whose missing zero had that delay */
static __attribute__((minsize, noinline)) void pulse_tail_shift(pulse_pad_t *g, int d)
{
    for (int i = 0; i < PULSE_NOSC; i++)
        g->p[i] += (g->inc[i] >> 1) * (uint32_t)d;
}
/* to half the rate: the slot's cur and nxt are two samples apart (tail_render), the last stage's last two outputs; lp24's first
 * stage's are found from its state, v2 its output and v1 its band-pass, which is the output's slope */
static __attribute__((minsize, noinline)) void pulse_tail_halve(tail_t *z)
{
    pulse_slot_t *p = &z->pul;
    const float g = p->a[1] / p->a[0], w = p->hz * (6.28318531f / 22050.0f);
    const float v1 = (p->f[0] + g * (p->f[1] - p->u)) / (1.0f - g * p->kq + g * g), v2 = p->f[1] - g * v1;
    p->f[0] = v2;
    p->f[1] = v2 - w * (v1 - 0.5f * w * (p->u - p->kq * v1 - v2));
    p->f[2] = z->nxt;
    p->f[3] = z->cur;
    pulse_tail_shift(&p->g, p->ftype == FT_LP24 ? -3 : -1);
    p->full = 0;
}
/* and back: a stage's state (flt_step's two) from its last two outputs y and y1, its input u */
static __attribute__((minsize, noinline)) void pulse_tail_state(float *f, float y, float y1, float u, float kq, float w)
{
    const float h = 0.25f * w, g = h * (1.0f + h * h * (1.0f / 3.0f));
    const float v1 = (y - y1 + 0.5f * w * w * (u - y)) / (w * (1.0f + 0.5f * kq * w));
    f[0] = v1 + g * (u - kq * v1 - y);
    f[1] = y + g * v1;
}
static __attribute__((minsize, noinline)) void pulse_tail_whole(tail_t *z)
{
    pulse_slot_t *p = &z->pul;
    const float w = p->hz * (6.28318531f / 22050.0f), a = p->f[0], b = p->f[1], c = p->f[2], d = p->f[3];
    if (p->ftype == FT_LP24) {
        pulse_tail_state(p->f, a, b, p->u, p->kq, w);
        pulse_tail_state(p->f + 2, c, d, a, 1.41421356f, w);
        pulse_tail_shift(&p->g, 2);
    } else {
        pulse_tail_state(p->f, c, d, p->u, p->kq, w);
    }
    p->mid = 0.5f * (z->cur + z->nxt);
    pulse_tail_shift(&p->g, 1);
    p->full = 1;
}
/* m samples of the slot into t: the stack, the low cut, the filter */
static __attribute__((noinline)) void pulse_tail_run(tail_t *z, float *t, int m)
{
    pulse_slot_t *p = &z->pul;
    if (m <= 0)
        return;
    pulse_slot_osc(p, t, m);
    if (p->full) {
        z->hx[0] = t[m - 1];                         /* (what tail_cut goes on from) */
        if (z->hpk > 0.0f)
            low_cut(z->hpk, z->hp, t, m, m);
        else
            z->hp[0] = z->hp[1] = 0.0f;
        z->hx[1] = z->hx[0] - z->hp[0];
        p->u = t[m - 1];
        flt_pass(p->a, p->f, p->kq, p->ftype, t, m, m);
    } else {
        const float was = p->f[0];                   /* (the second stage's last input) */
        const int two = p->ftype == FT_LP24;
        tail_cut(z, t, m);
        p->u = pulse_slot_lp(p->a, two ? p->f : p->f + 2, p->u, t, m);
        if (two)
            pulse_slot_lp(p->a + 3, p->f + 2, was, t, m);
    }
}
/* the note of voice v into the slot, its first three samples made: tail_sweep, which has set the slot's common part */
static __attribute__((minsize, noinline)) void pulse_tail_take(tail_t *z, const voice_t *v, float amp)
{
    pulse_slot_t *p = &z->pul;
    const int left = SY_CHUNK - v->pos;
    float t[7], lvl = v->amp.level, fl = v->flt.level;
    int i;
    p->g = *(const pulse_pad_t *)(const void *)v->own->x;
    p->g.p[0] = p->g.z.ph.i.p;
    pulse_tail_shift(&p->g, -1);
    pulse_tail_turns(p);
    if (v->pos)                                      /* (the envelopes' steps the chunk still has; its start makes four) */
        for (i = left / SUB; i > 0; i--) {
            lvl *= v->c.env[3];
            fl *= v->c.env[7];
        }
    p->lvl = lvl;
    p->fl = fl;
    p->e = amp;
    p->es = v->pos ? (lvl * v->steal_gain - amp) / (float)left : 0.0f;
    p->rel = v->c.env[3];
    for (i = 0; i < 6; i++)
        p->a[i] = v->fa[i];
    for (i = 0; i < 4; i++)
        p->f[i] = v->f[i] * amp;
    z->hp[0] = v->hp[0] * amp;
    z->hp[1] = v->hp[1] * amp;
    p->kq = v->c.kq;
    p->res = -1.0f;                                  /* (the first chunk makes the coefficients) */
    p->cut = v->c.cut_oct;
    p->hz = v->fhz;
    p->fv = 0.5f + 0.5f * v->vel;
    p->full = 1;
    p->ftype = v->c.ftype;
    p->vi = v->vi;
    p->kb_at = v->kb_at;
    pulse_tail_run(z, t, 3);
    z->cur = t[0];
    p->mid = t[1];
    z->nxt = t[2];
}
/* a chunk's turn (tail_follow): q the plan's set-up with what an LFO moves in its place, the track's one d; kb the track's knobs,
 * 0 while it plays another engine; kr the pitch's ratio to the last chunk's */
static __attribute__((minsize, noinline)) void pulse_tail_move(const trk_plan_t *tp, const voice_plan_t *q, tail_t *z,
                                                               const uint8_t *kb, float kr, int d)
{
    pulse_slot_t *p = &z->pul;
    pulse_pad_t *u = &p->g;
    const int knob = d >= TP_E1 && d <= TP_E3, two = q->flt.ftype == FT_LP24;
    float x, r;
    int i, top = 0;
    /* the amp envelope: four steps, a ramp across the chunk */
    r = q->env.c[3];
    p->rel = r;
    r *= r;
    p->lvl *= r * r;
    /* the oscillators */
    if (kr != 1.0f) {
        for (i = 0; i < PULSE_NOSC; i++) {
            top |= u->inc[i] >= PULSE_INC_TOP;       /* (a step at its cap has lost its ratio to the note's) */
            u->inc[i] = (uint32_t)(int32_t)fm_minf((float)(int32_t)u->inc[i] * kr, 0.45f * 4294967296.0f);
        }
        u->z.inc *= kr;
    }
    if (kb && (knob || top || p->kb_at != tp->kb_gen)) {
        float e[4], ex[8];
        for (i = 0; i < 4; i++)
            e[i] = q->knob.ek[i] * (1.0f / 127.0f);
        for (i = 0; i < 8; i++)
            ex[i] = (float)kb[i];
        pulse_moved(u, e, ex, u->z.inc * SY_SR, MV_ALL);
        p->kb_at = (uint8_t)(tp->kb_gen - knob);     /* (an LFO's: made once more when it is gone) */
        kr = 0.0f;
    }
    if (kr != 1.0f)
        pulse_tail_turns(p);
    /* the filter: its envelope's middle of the chunk, in the coefficients of all of it */
    p->cut = tail_cutoff(q, (float)z->note, p->cut);
    r = q->env.c[7] * q->env.c[7];
    p->fl *= r;
    x = p->cut + p->fl * q->flt.fenv * p->fv;
    p->fl = p->fl < 1e-4f ? 0.0f : p->fl * r;
    if (x != p->oct || z->res != p->res || q->flt.ftype != p->ftype) {
        const int low = q->flt.ftype == FT_LP12 || two, half = !p->full;
        const float hz = fm_minf(fm_maxf(50.0f * sy_qexp2(x), 50.0f), 20000.0f);
        if (half && (!low || hz > PULSE_FULL_HZ))
            pulse_tail_whole(z);
        else if (!half && low && hz < PULSE_HALF_HZ)
            pulse_tail_halve(z);
        else if (half && q->flt.ftype != p->ftype) {   /* (a second stage after the one there was, or without it) */
            if (two)
                p->f[0] = p->f[2], p->f[1] = p->f[3];
            pulse_tail_shift(u, two ? -2 : 2);
        }
        if (!p->full) {                              /* (a stage's slope goes with its cutoff, as in the voice's states: a
                                                      * cutoff that drops at once would run on past its level) */
            const float by = hz / p->hz;
            p->f[1] = p->f[0] - (p->f[0] - p->f[1]) * by;
            p->f[3] = p->f[2] - (p->f[2] - p->f[3]) * by;
        }
        if (z->res != p->res)
            p->kq = res_kq(z->res);
        p->oct = x;
        p->res = z->res;
        p->ftype = q->flt.ftype;
        p->hz = hz;
        /* (half the rate lifts the skirt as the cutoff nears it: it goes a little lower, a sharp peak hardly at all, and the
         * slot is within about a dB of the voice up to 6 kHz) */
        x = p->full ? fm_minf(hz, 0.45f * SY_SR) * INV_SR : hz * (1.0f - hz * hz * p->kq * 3.5e-9f) * (1.0f / 22050.0f);
        qm_tpt(x, p->kq, &p->a[0], &p->a[1], &p->a[2]);
        if (two)
            qm_tpt(x, 1.41421356f, &p->a[3], &p->a[4], &p->a[5]);
        if (!p->full)
            for (i = 0; i < 6; i += 3) {             /* (each stage's gain and two poles: 2 a3, 2 (a1 - a3), 2 k a2 - 1) */
                const float a1 = p->a[i], a2 = p->a[i + 1], a3 = p->a[i + 2];
                p->a[i] = 2.0f * a3;
                p->a[i + 1] = 2.0f * (a1 - a3);
                p->a[i + 2] = 2.0f * (i ? 1.41421356f : p->kq) * a2 - 1.0f;
            }
    }
    p->es = (p->lvl - p->e) * (p->full ? 1.0f / SY_CHUNK : 2.0f / SY_CHUNK);
}
