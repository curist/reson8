/* SPDX-License-Identifier: MPL-2.0 */
/* The input's steps_paste.c: PASTE STEP: steps added to what is there, and whether they fit. A part of ui.c, which says the order. */

/* ---- steps pasted (PASTE STEP): added to what is there, never over it ---- */
static int lock_portable(unsigned p, int from, int to);
static int step_val_put(int trk, int pt, unsigned param, int s, int v)   /* 0: no lane free */
{
    int k = v == LOCK_NONE ? lfind(trk, pt, (int)param, s)
                           : lalloc(trk, pt, (int)param, s);
    if (k < 0)
        return v == LOCK_NONE;
    pats.lane[k].val[LV(s)] = (uint8_t)v;
    if (v == LOCK_NONE)
        lane_drop_empty(k);
    return 1;
}
/* (LOOM 3aacb093) a kit sound's own length: its black key held on Steps or Feel (not a step, not an editor's), KNOB 2
 * its length */
static int drum_held(void)
{
    for (int k = 0; steps_page(ui.page) && !ui.in.held && is_drum(sel_trk()) && k < NKEYS; k++)
        if (ui.kmode[k] == KM_SOUND && (ui.keys >> k & 1u))
            return 1;
    return 0;
}
static void knob_drum_len(knob_t *k)                 /* a number, or past the highest PAT: the pattern's, whatever it is */
{
    const int n = drum_len(pats.lane, sel_trk(), cur_pat(sel_trk()), ui.in.dsound % NDRUM), top = tp_len(tpat(sel_trk())) + 1;
    char t[8];
    if (n)
        num_s((uint32_t)n, t);
    kv(k, "DRM LEN", n ? t : "PAT", n ? n : top, top);
}
static void drum_len_put(int pt, int n)              /* the drum shown's own length (0, or past DLEN_MAX: the pattern's)
                                                     * in pattern pt (pat_edit's) */
{
    /* lane-byte: own -- past DLEN_MAX is PAT, written as none */
    if (!step_val_put(sel_trk(), pt, LANE_DLEN, ui.in.dsound % NDRUM, n > 0 && n <= DLEN_MAX ? n : LOCK_NONE))
        say_no_bb(S_NO_LANE_LEFT, S_CLEAR_LOCKS_FIRST);
}
/* 1 .. the pattern's length (DLEN_MAX at most), then PAT. Leaving PAT starts from DLEN_MAX + 1 at most, so at PAT LEN
 * 255 and 256 the first click down is 254, not a 255 or 256 drum_len_put would turn back into PAT (the tag's dead knob) */
static void drum_len_turn(int e)
{
    const int own = shown_own(sel_trk()), top = tp_len(tpat(sel_trk())) + 1;
    const int n = clampi((own ? own : top < DLEN_MAX + 1 ? top : DLEN_MAX + 1) + e, 1, top), pt = pat_edit(sel_trk(), UNDO_RUN_MS);
    if (pt < 0)
        return;
    drum_len_put(pt, n == top ? 0 : n);
    mark_dirty();
}
/* step s's lanes all off (snd 0xFF), or a kit's sound's alone (its velocity, pitch, settings and its key's locks) */
static void step_vals_off(int trk, int pt, int s, int snd)
{
    for (int k = 0; k < NLANE; k++) {
        lane_t *l = &pats.lane[k];
        const unsigned p = l->param;
        if (l->trk == trk && l->pat == pt && lane_on(l, s) && !lane_is_pool(p) &&
            (snd == 0xFF || p == LANE_VEL0 + (unsigned)snd || p == LANE_TUNE0 + (unsigned)snd ||
             p == LANE_HIT0 + (unsigned)snd || tp_dkey((int)p) == snd)) {
            l->val[LV(s)] = LOCK_NONE;
            lane_drop_empty(k);
        }
    }
}
/* step s's sound snd's own velocity, pitch and hit settings alone: what a merge clears before adding the sound. Its
 * key's locks stay, so the destination's own are read by step_locks_add_src (the tag's step_vals_off cleared them too) */
static void step_hit_off(int trk, int pt, int s, int snd)
{
    for (int k = 0; k < NLANE; k++) {
        lane_t *l = &pats.lane[k];
        const unsigned p = l->param;
        if (l->trk == trk && l->pat == pt && lane_on(l, s) &&
            (p == LANE_VEL0 + (unsigned)snd || p == LANE_TUNE0 + (unsigned)snd || p == LANE_HIT0 + (unsigned)snd)) {
            l->val[LV(s)] = LOCK_NONE;
            lane_drop_empty(k);
        }
    }
}
enum { ADD_OK, ADD_FULL, ADD_LANES };
/* a source step and the lane values it carries at its step, copied out before any allocation can move an undo stage
 * (LOOM 3aacb093's snap_step and step_back): the step, its shared tune, each sound's velocity, pitch and hit, and the
 * other locks. The move's snapshot lives in uh_buf until close; the live source is copied the same way. */
typedef struct { uint16_t param; uint8_t val; } src_lock_t;
typedef struct {
    step_t a;
    uint8_t tune;
    uint8_t vel[NDRUM], tune0[NDRUM], hit[NDRUM];
    uint8_t nl;
    src_lock_t lk[NLANE];
} step_src_t;
static void src_init(step_src_t *S, const step_t *a)
{
    memset(S, 0, sizeof *S);
    S->a = *a;
    S->tune = LOCK_NONE;
    memset(S->vel, LOCK_NONE, sizeof S->vel);
    memset(S->tune0, LOCK_NONE, sizeof S->tune0);
    memset(S->hit, LOCK_NONE, sizeof S->hit);
}
static void src_lane(step_src_t *S, unsigned p, int v)
{
    if (p == LANE_TUNE)
        S->tune = (uint8_t)v;
    else if (p >= LANE_VEL0 && p < LANE_VEL0 + NDRUM)
        S->vel[p - LANE_VEL0] = (uint8_t)v;
    else if (p >= LANE_TUNE0 && p < LANE_TUNE0 + NDRUM)
        S->tune0[p - LANE_TUNE0] = (uint8_t)v;
    else if (p >= LANE_HIT0 && p < LANE_HIT0 + NDRUM)
        S->hit[p - LANE_HIT0] = (uint8_t)v;
    else if (!lane_is_note(p) && v != LOCK_NONE && S->nl < NLANE)
        S->lk[S->nl++] = (src_lock_t){(uint16_t)p, (uint8_t)v};
}
static void src_live(step_src_t *S, const step_t *a, const lane_t *L, int n, int at, int ap, int as)
{
    src_init(S, a);
    for (int k = 0; k < n; k++)
        if (L[k].used && lane_on(&L[k], as) && L[k].trk == at && L[k].pat == ap)
            src_lane(S, L[k].param, L[k].val[LV(as)]);
}
/* the bounded read of the open U_PAT stage's raw body: its key, region sizes and lane count checked here; the body
 * lives in uh_buf, so copy what is needed before an allocation may evict and keep no pointer across events */
static const uint8_t *mv_img, *mv_img_l;     /* (final review m1) a click's trial (mv_trial): the images pat_stage reads
                                              * in place of the open stage's, the pattern's and its lanes' */
static const uint8_t *stage_im(const uint8_t *body) { return mv_img ? mv_img_l : body + UNDO_PAT; }   /* the lanes' */
static int pat_stage(int trk, int pt, const uint8_t **body, int *nl)
{
    const uh_key_t want = {(uint8_t)U_PAT, (uint8_t)trk, 1, (uint8_t)pt};
    const uint8_t *b = mv_img ? mv_img : uh_open_body(&want, UNDO_PAT, UNDO_IMG), *im;
    int n;
    if (!b)
        return 0;
    im = stage_im(b);
    n = im[0];
    if (n < 0 || n > UNDO_LANES || im[1u + (unsigned)n * sizeof(lane_t)] != 0xFFu)
        return 0;
    for (unsigned i = 2u + (unsigned)n * sizeof(lane_t); i < UNDO_IMG; i++)
        if (im[i])
            return 0;
    *body = b;
    *nl = n;
    return 1;
}
static int src_stage(step_src_t *S, int trk, int pt, int as)
{
    const uint8_t *body, *im;
    int nl;
    if (as < 0 || as >= NSTEP || !pat_stage(trk, pt, &body, &nl))
        return 0;
    step_t a;
    memcpy(&a, body + TPAT_SET + (unsigned)as * sizeof(step_t), sizeof a);
    src_init(S, &a);
    im = stage_im(body);
    for (int k = 0; k < nl; k++) {
        lane_t l;
        memcpy(&l, im + 1u + (unsigned)k * sizeof(lane_t), sizeof l);
        if (l.trk == trk && l.pat == pt && lane_on(&l, as))
            src_lane(S, l.param, l.val[LV(as)]);
    }
    return 1;
}
/* a source with something for snd (0xFF: any) to carry: ROTATE passes every step of the pattern, a blank one by */
static int src_has(const step_src_t *S, int snd)
{
    if (snd != 0xFF) {
        if (kit_has(&S->a, snd + 1))
            return 1;
        for (int i = 0; i < S->nl; i++)
            if (tp_dkey((int)S->lk[i].param) == snd)
                return 1;
        return 0;
    }
    if (memcmp(&S->a, &STEP_NONE, sizeof S->a) || S->nl || S->tune != LOCK_NONE)
        return 1;
    for (int k = 0; k < NDRUM; k++)
        if (S->vel[k] != LOCK_NONE || S->tune0[k] != LOCK_NONE || S->hit[k] != LOCK_NONE)
            return 1;
    return 0;
}
static int step_locks_add_src(int trk, int pt, int s, const step_src_t *S, int at, int snd)
{
    int ok = 1;
    for (int i = 0; i < S->nl; i++) {
        const unsigned p = S->lk[i].param;
        int v = S->lk[i].val;
        if ((snd != 0xFF && tp_dkey((int)p) != snd) || lane_val(pats.lane, NLANE, trk, pt, p, s) != LOCK_NONE)
            continue;
        if (at != trk && (int)p < NTP) {          /* (another track's knob: same meaning here, and its range) */
            int lo, hi;
            if (!lock_portable(p, at, trk))
                continue;
            lock_range(trk, (int)p, &lo, &hi);
            v = clampi(v, lo, hi);
        }
        ok &= step_val_put(trk, pt, p, s, v);
    }
    return ok;
}
/* step src added to step s: the notes not there yet, and the locks where it has none. A step with notes keeps its own
 * velocity, length, nudge, chance and tricks; an empty one gets src's. A kit's: the sound snd (0xFF: all of them),
 * each with its own velocity, pitch, chance and tricks; the requested scope holds even when that sound is the source
 * step's only hit (the tag widened it to the whole step and copied every lock) */
static int step_add_core(int trk, int pt, int s, const step_src_t *S, int at, int snd)
{
    const step_t *a = &S->a;
    step_t *b = pstw(&pats.pat[trk][pt], s);
    int r = ADD_OK, whole = snd == 0xFF;
    if (!is_drum(trk)) {
        if (step_empty(b))
            *b = *a;
        else if (pl_type(trk) != PL_RAND)             /* (a random slot's note only sets its register) */
            for (int i = 0; i < SN && a->note[i]; i++) {
                int j = 0;
                while (j < SN && b->note[j] && b->note[j] != a->note[i])
                    j++;
                if (j == SN)
                    r = ADD_FULL;
                else
                    b->note[j] = a->note[i];
            }
    } else if (step_empty(a)) {
        if (step_empty(b))
            *b = *a;                                 /* (its jump) */
    } else
        for (uint32_t m = kit_mask(a) & (whole ? KIT_ALL : 1u << snd); m; m &= m - 1u) {
            const unsigned k = (unsigned)__builtin_ctz(m);
            int v = S->vel[k], tu = S->tune0[k];
            const int hi = S->hit[k], t0 = lane_val(pats.lane, NLANE, trk, pt, LANE_TUNE, s);
            hit_t h;
            if (kit_has(b, (int)k + 1))
                continue;                            /* (the same sound is there: it stays) */
            if (v == LOCK_NONE)
                v = a->vel;
            if (tu == LOCK_NONE)
                tu = S->tune;
            if (tu == TUNE_0)
                tu = LOCK_NONE;
            if (hi < NHIT && !hit_plain(&pats.hit[hi]))
                h = pats.hit[hi];
            else
                hit_of_step(a, &h);
            step_hit_off(trk, pt, s, (int)k);
            if (step_empty(b)) {
                step_t c = *a;
                kit_set(&c, 1u << k);
                c.vel = (uint8_t)v;
                c.cond = h.cond, c.comp = h.comp, c.cval = h.cval, c.comp2 = h.comp2, c.cval2 = h.cval2;
                *b = c;
                if (!step_val_put(trk, pt, LANE_TUNE, s, tu))
                    r = ADD_LANES;
                continue;
            }
            kit_add(b, (int)k + 1);
            if (!step_val_put(trk, pt, LANE_VEL0 + k, s, v == b->vel ? LOCK_NONE : v) ||
                !step_val_put(trk, pt, LANE_TUNE0 + k, s, tu == t0 ? LOCK_NONE : tu == LOCK_NONE ? TUNE_0 : tu) ||
                hit_put(trk, pt, s, (int)k, &h) != HIT_OK)
                r = ADD_LANES;
        }
    if (!step_locks_add_src(trk, pt, s, S, at, whole ? 0xFF : snd))
        r = ADD_LANES;
    return r;
}
static int step_add(int trk, int pt, int s, const step_t *a, const lane_t *L, int n, int at, int ap, int as, int snd)
{
    step_src_t S;
    src_live(&S, a, L, n, at, ap, as);
    return step_add_core(trk, pt, s, &S, at, snd);
}
/* the capacity a merge needs, read only: 0 refuse (why: CAP_*), 1 it fits. Pages the writes need, lanes the merge
 * makes (a lane the destination already has on that step is no new one), distinct hit records (the destination's own
 * settings, where hit_put splits them, too) against the entries no lane and no stage holds -- the history's pinned
 * entries stay -- and the undo's lane image on both sides of the edit. A split's temporary lane counts against the
 * pool but not against the image: hit_put may free it again in the same merge. */
enum { CAP_OK, CAP_ROOM, CAP_LANES, CAP_UNDO };
typedef struct { uint16_t param; uint8_t page; } lane_key_t;
typedef struct {
    lane_key_t pl[NLANE];                 /* the lanes the merge would make, once each */
    hit_t need[NHIT];                     /* the distinct hit records it needs */
    int npl, newl, keep, nneed, pages;    /* planned; new lanes at the peak; lanes left at the end; records; pages */
    int tune[NQUART];                     /* the shared tune the simulation leaves each quarter (-1: not written) */
    uint32_t qmask;                       /* the target quarters with no page, one bit each */
} cap_plan_t;
static int lane_planned(const lane_key_t *pl, int n, unsigned p, int s)
{
    for (int i = 0; i < n; i++)
        if (pl[i].param == p && pl[i].page == (unsigned)s / PAGE_STEPS % NQUART)
            return 1;
    return 0;
}
static int cap_lane(cap_plan_t *c, unsigned p, int s)   /* 0: the plan's own array is full (the merge cannot fit) */
{
    if (c->npl >= NLANE)
        return 0;
    c->pl[c->npl++] = (lane_key_t){(uint16_t)p, (uint8_t)((unsigned)s / PAGE_STEPS % NQUART)};
    return 1;
}
static int plan_lane(cap_plan_t *c, int trk, int pt, unsigned p, int s, int keep)
{
    if (lfind(trk, pt, (int)p, s) >= 0 || lane_planned(c->pl, c->npl, p, s))
        return 1;
    if (!cap_lane(c, p, s))
        return 0;
    c->newl++;
    c->keep += keep;
    return 1;
}
static int plan_tune(const cap_plan_t *c, int trk, int pt, int s)   /* the shared tune the merge has written so far */
{
    const int q = (unsigned)s / PAGE_STEPS % NQUART;
    return c->tune[q] >= 0 ? c->tune[q] : lane_val(pats.lane, NLANE, trk, pt, LANE_TUNE, s);
}
static void plan_tune_set(cap_plan_t *c, int s, int v)
{
    c->tune[(unsigned)s / PAGE_STEPS % NQUART] = v;
}
static void cap_hits(hit_t *need, int *n, const hit_t *h)
{
    if (hit_plain(h))
        return;
    for (int i = 0; i < *n; i++)
        if (hit_same(&need[i], h))
            return;
    if (*n < NHIT)
        need[(*n)++] = *h;
}
static int cap_locks(cap_plan_t *c, int trk, int pt, int s, const step_src_t *S, int at, int snd)
{
    for (int k = 0; k < S->nl; k++) {
        const unsigned p = S->lk[k].param;
        if ((snd != 0xFF && tp_dkey((int)p) != snd) || (at != trk && (int)p < NTP && !lock_portable(p, at, trk)))
            continue;
        if (!plan_lane(c, trk, pt, p, s, 1))
            return 0;
    }
    return 1;
}
/* the verdict on the plan as the store stands now: the lanes the target pattern holds on both sides of UNDO_LANES,
 * the pool's free lanes against the merge's peak, the pages the target quarters need, and the records it needs against
 * the entries no lane or stage holds. Nothing is written. */
static int cap_verdict(int trk, int pt, const cap_plan_t *c)
{
    int lanes = 0, fresh = 0;
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && pats.lane[k].trk == trk && pats.lane[k].pat == pt)
            lanes++;
    if (lanes > UNDO_LANES || lanes + c->keep > UNDO_LANES)
        return CAP_UNDO;
    if (c->newl > NLANE - lane_count(pats.lane))
        return CAP_LANES;
    if (c->pages > pat_pages_room(&pats, &pats.pat[trk][pt]))
        return CAP_ROOM;
    for (int i = 0; i < c->nneed; i++) {
        int have = 0;
        for (int k = 0; k < NHIT && !have; k++)
            have = hit_same(&pats.hit[k], &c->need[i]);
        fresh += !have;
    }
    if (fresh && fresh > hits_room(c->need, c->nneed))   /* (none fresh: no room asked, and no walk of every lane
                                                      * and stage for it -- a ROTATE click plans each step: final
                                                      * review m2) */
        return CAP_ROOM;
    return CAP_OK;
}
static void cap_refuse(int why)
{
    say_no_bb(S_CAN_T_PASTE, why == CAP_UNDO ? S_CLEAR_LOCKS_FIRST : S_NO_ROOM);
}
static int step_add_plan(int trk, int pt, const int *ts, int nt, const step_src_t *S, int at, int snd, cap_plan_t *c)
{
    const tpat_t *tp = &pats.pat[trk][pt];
    const step_t *a = &S->a;
    const int whole = snd == 0xFF;
    int why = CAP_OK;
    uint32_t qmask = 0, emask;
    memset(c, 0, sizeof *c);
    for (int q = 0; q < NQUART; q++)
        c->tune[q] = -1;
    for (int x = 0; x < nt; x++) {
        const int s = ts[x];
        const step_t *b = pst(tp, s);
        hit_t sh;
        int empty = step_empty(b), bvel = b->vel, split = 0;
        uint32_t emask0 = kit_mask(b);
        if (!pat_has(tp, s))
            qmask |= 1u << ((unsigned)s / PAGE_STEPS % NQUART);
        hit_of_step(b, &sh);
        if (!is_drum(trk)) {
            if (!cap_locks(c, trk, pt, s, S, at, 0xFF)) {
                why = CAP_LANES;
                goto done;
            }
            continue;
        }
        emask = emask0;
        if (!step_empty(a))
            for (uint32_t m = kit_mask(a) & (whole ? KIT_ALL : 1u << snd); m; m &= m - 1u) {
                const unsigned k = (unsigned)__builtin_ctz(m);
                int v = S->vel[k], tu = S->tune0[k];
                const int hi = S->hit[k], t0 = plan_tune(c, trk, pt, s);
                hit_t h;
                if (emask >> k & 1u)
                    continue;
                if (v == LOCK_NONE)
                    v = a->vel;
                if (tu == LOCK_NONE)
                    tu = S->tune;
                if (tu == TUNE_0)
                    tu = LOCK_NONE;
                if (hi < NHIT && !hit_plain(&pats.hit[hi]))
                    h = pats.hit[hi];
                else
                    hit_of_step(a, &h);
                if (empty) {                     /* the first sound fills the step: its settings become the step's */
                    if (tu != LOCK_NONE && !plan_lane(c, trk, pt, LANE_TUNE, s, 1)) {
                        why = CAP_LANES;
                        goto done;
                    }
                    plan_tune_set(c, s, tu);     /* (the sound's tune is the step's now: later sounds read this) */
                    empty = 0;
                    emask = 1u << k;
                    bvel = v;
                    sh = h;
                    continue;
                }
                emask |= 1u << k;
                if (!split && !hit_plain(&sh)) {   /* hit_put hands the step's own settings to its sounds first */
                    cap_hits(c->need, &c->nneed, &sh);
                    for (uint32_t q = emask; q; q &= q - 1u) {
                        const int j = __builtin_ctz((int)q);
                        const int keep = !(j == (int)k && hit_plain(&h));   /* (a plain new sound's lane goes again) */
                        if (!plan_lane(c, trk, pt, LANE_HIT0 + (unsigned)j, s, keep)) {
                            why = CAP_LANES;
                            goto done;
                        }
                    }
                    split = 1;
                }
                if (v != bvel && !plan_lane(c, trk, pt, LANE_VEL0 + k, s, 1)) {
                    why = CAP_LANES;
                    goto done;
                }
                {
                    const int tv = tu == t0 ? LOCK_NONE : tu == LOCK_NONE ? TUNE_0 : tu;
                    if (tv != LOCK_NONE && !plan_lane(c, trk, pt, LANE_TUNE0 + k, s, 1)) {
                        why = CAP_LANES;
                        goto done;
                    }
                }
                if (!hit_plain(&h)) {
                    cap_hits(c->need, &c->nneed, &h);
                    if (!plan_lane(c, trk, pt, LANE_HIT0 + k, s, 1)) {
                        why = CAP_LANES;
                        goto done;
                    }
                }
            }
        if (!cap_locks(c, trk, pt, s, S, at, whole ? 0xFF : snd)) {
            why = CAP_LANES;
            goto done;
        }
    }
done:
    c->qmask = qmask;
    c->pages = __builtin_popcount(qmask);
    if (why == CAP_OK)
        why = cap_verdict(trk, pt, c);
    return why;
}
static int step_add_fits(int trk, int pt, const int *ts, int nt, int at, int ap, int as, int snd, cap_plan_t *c)
{
    step_src_t S;
    const step_t *a = pst(&pats.pat[at][ap], as);
    int why;
    src_live(&S, a, pats.lane, NLANE, at, ap, as);
    why = step_add_plan(trk, pt, ts, nt, &S, at, snd, c);
    if (why != CAP_OK) {
        cap_refuse(why);
        return 0;
    }
    return 1;
}
