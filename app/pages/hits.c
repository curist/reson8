/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' hits.c: a kit's hits: each sound on a step its own chance and tricks. A part of pages.c, which says the order. */

/* ---- a kit's hits: each sound on a step its own chance and tricks (pattern.h LANE_HIT0 lanes into pats.hit) ---- */
static void hit_of_step(const step_t *st, hit_t *h)
{
    h->cond = st->cond;
    h->comp = st->comp;
    h->cval = st->cval;
    h->comp2 = st->comp2;
    h->cval2 = st->cval2;
}
/* sound snd (0..)'s settings on step s of pattern pt, as it plays: its own, or the step's */
static void hit_get(int trk, int pt, int s, int snd, hit_t *h)
{
    const hit_t *o = step_hit(&pats, trk, pt, s, snd);
    if (o)
        *h = *o;
    else
        hit_of_step(pst(&pats.pat[trk][pt], s), h);
}
/* a held step's chance and tricks are the sound shown's, on a kit step it is on; else the step's own (a synth's, an
 * empty kit step's: its jump) */
static int hit_edits(int trk, int s) { return is_drum(trk) && kit_has(pst(tpat(trk), s), ui.in.dsound % NDRUM + 1); }
static void hit_view(int trk, int s, hit_t *h)   /* what the knobs show for step s */
{
    if (hit_edits(trk, s))
        hit_get(trk, cur_pat(trk), s, ui.in.dsound % NDRUM, h);
    else
        hit_of_step(pst(tpat(trk), s), h);
}
/* what step s's cell marks: a chance on any of its sounds; the tricks of the sound shown, or of the first with any */
static void hit_marks(int trk, int pt, int s, const step_t *st, hit_t *h)
{
    uint32_t m = is_drum(trk) ? kit_mask(st) : 0u;
    int cond = 0, shown = ui.in.dsound % NDRUM;
    hit_t o;
    hit_of_step(st, h);
    if (!m)
        return;
    h->comp = h->comp2 = 0;
    if (m >> shown & 1u) {
        hit_get(trk, pt, s, shown, &o);
        h->comp = o.comp, h->cval = o.cval, h->comp2 = o.comp2, h->cval2 = o.cval2;
    }
    for (; m; m &= m - 1u) {
        hit_get(trk, pt, s, __builtin_ctz(m), &o);
        if (!cond)
            cond = o.cond;
        if (!h->comp && !h->comp2)
            h->comp = o.comp, h->cval = o.cval, h->comp2 = o.comp2, h->cval2 = o.cval2;
    }
    h->cond = (uint8_t)cond;          /* the first sound's with one (its mark) */
}
static int hit_same(const hit_t *a, const hit_t *b)
{
    return a->cond == b->cond && a->comp == b->comp && a->cval == b->cval && a->comp2 == b->comp2 && a->cval2 == b->cval2;
}
/* (local fork) the hit entries a lane image points at: img's n bytes (a count, then the lanes; cut short at a run's
 * end, the rest zeros) */
static uint64_t hits_img(const uint8_t *img, uint32_t n)
{
    uint64_t used = 0;
    if (!n || img[0] > UNDO_LANES)
        return 0;
    for (uint32_t k = 0, at = 1; k < img[0] && at < n; k++, at += sizeof(lane_t)) {
        lane_t l;
        memset(&l, 0, sizeof l);
        memcpy(&l, img + at, n - at < sizeof l ? n - at : sizeof l);
        if (lane_is_hit(l.param))
            for (int i = 0; i < PAGE_STEPS; i++)
                if (l.val[i] < NHIT)
                    used |= 1ull << l.val[i];
    }
    return used;
}
/* (local fork) the hit entries stage i's lanes point at: its copy's, or its lane run's both sides */
static uint64_t undo_hits(int i)
{
    uint32_t n, b = 0;
    int st;
    uh_key_t k;
    const uint8_t *p = uh_body(i, &n, &st, &k);
    uint64_t used = 0;
    if (!p || k.kind != U_PAT || !k.n)
        return 0;
    if (st != UH_PATCH)
        return n >= UNDO_PAT + UNDO_IMG ? hits_img(p + UNDO_PAT, UNDO_IMG) : 0;
    while (b + UH_RUN <= n) {
        uint32_t off = p[b] | p[b + 1] << 8, len = p[b + 2] | p[b + 3] << 8;
        if (off < UNDO_PAT) {
            b += UH_RUN + len;
            continue;
        }
        used |= hits_img(p + b + UH_RUN, len) | hits_img(p + b + UH_RUN + len, len);   /* (after, before) */
        b += UH_RUN + 2 * len;
    }
    return used;
}
/* (ours) the trick chances (TC_OF: pats.tcond entries) the steps in stage i's image name: an undo brings those steps back,
 * so the entry they point at must not be taken by another chance (ui/steps.c tc_index). bits 1..NTCOND; a run of a patch holds
 * the bytes the stage restores, whole or from the middle of a step: each byte's place in its step says whether it is a
 * comp or a comp2 */
static uint32_t tcond_img(const uint8_t *img, uint32_t off, uint32_t n)
{
    uint32_t used = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t o = off + i;
        if (o >= TPAT_SET && o < UNDO_PAT) {
            const uint32_t f = (o - TPAT_SET) % (uint32_t)sizeof(step_t);
            if (f == offsetof(step_t, comp) || f == offsetof(step_t, comp2))
                used |= 1u << TC_OF(img[i]);
        }
    }
    return used;
}
static uint32_t undo_tconds(int i)
{
    uint32_t n, b = 0, used = 0;
    int st;
    uh_key_t k;
    const uint8_t *p = uh_body(i, &n, &st, &k);
    if (!p || k.kind != U_PAT || !k.n)
        return 0;
    if (st != UH_PATCH)
        return tcond_img(p, 0, n < UNDO_PAT ? n : UNDO_PAT);
    while (b + UH_RUN <= n) {
        uint32_t off = p[b] | p[b + 1] << 8, len = p[b + 2] | p[b + 3] << 8;
        if (off < UNDO_PAT) {
            used |= tcond_img(p + b + UH_RUN, off, len);
            b += UH_RUN + len;
        } else
            b += UH_RUN + 2 * len;
    }
    return used;
}
/* the hit entries a lane or the undo history still names (hits_gc's set, read only: the paste's preflight asks it
 * before a command opens a stage; lanes and hit records are the main loop's alone) */
static uint64_t hits_used(void)
{
    uint64_t used = 0;
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && lane_is_hit(pats.lane[k].param))
            for (int i = 0; i < PAGE_STEPS; i++)
                if (pats.lane[k].val[i] < NHIT)
                    used |= 1ull << pats.lane[k].val[i];
    for (int i = 0; i < uh_count(); i++)        /* (local fork) every stage, to undo and to redo */
        used |= undo_hits(i);
    return used;
}
/* the entries no lane points at (the undo history's lanes count: undoing brings them back) are free again */
static void hits_gc(void)
{
    uint64_t used = hits_used();
    for (int k = 0; k < NHIT; k++)
        if (!(used >> k & 1u))
            memset(&pats.hit[k], 0, sizeof pats.hit[k]);
}
/* the settings a paste needs can take this many entries: the unreferenced ones (plain already, or reclaimable by
 * hits_gc), less any an entry already holds (hit_intern reuses it). The history's pinned ones and live lanes stay. */
static int hits_room(const hit_t *need, int n)
{
    const uint64_t used = hits_used();
    int room = 0;
    for (int k = 0; k < NHIT; k++) {
        int same = 0;
        if (used >> k & 1u)
            continue;
        for (int i = 0; i < n && !same; i++)
            same = hit_same(&pats.hit[k], &need[i]);
        room += !same;
    }
    return room;
}
/* the entry of these settings (an entry once pointed at never changes: the interrupt may be reading it), -1 none left */
static int hit_intern(const hit_t *h)
{
    int k, f = -1;
    for (k = 0; k < NHIT; k++) {
        if (hit_same(&pats.hit[k], h))
            return k;
        if (f < 0 && hit_plain(&pats.hit[k]))
            f = k;
    }
    while (f < 0) {
        hits_gc();
        for (k = 0; k < NHIT && f < 0; k++)
            if (hit_plain(&pats.hit[k]))
                f = k;
        if (f < 0 && !uh_drop_for_room())        /* (local fork) the history holds them all: its oldest give way, */
            break;                               /* never the newest UNDO_FLOOR */
    }
    if (f >= 0)
        pats.hit[f] = *h;
    return f;
}
static void lane_drop_empty(int ln)              /* a lane with no step left on it goes (the lanes are few) */
{
    for (int i = 0; i < PAGE_STEPS; i++)
        if (pats.lane[ln].val[i] != LOCK_NONE)
            return;
    lclear(ln);
}
enum { HIT_OK, HIT_NO_LANE, HIT_NO_ROOM };
/* sound snd (0..) on step s of pattern pt gets these settings (plain: none of its own). The step's own settings,
 * while it still has any, go to each of its sounds first (as their own), so the others keep playing as they did */
static int hit_put(int trk, int pt, int s, int snd, const hit_t *h)
{
    step_t *st = pstw(&pats.pat[trk][pt], s);
    hit_t sh;
    int ln, k;
    hit_of_step(st, &sh);
    if (!hit_plain(&sh)) {
        uint32_t m = kit_mask(st);
        if ((k = hit_intern(&sh)) < 0)
            return HIT_NO_ROOM;
        for (; m; m &= m - 1u)
            if (!step_hit(&pats, trk, pt, s, __builtin_ctz(m))) {
                if ((ln = lalloc(trk, pt, (int)(LANE_HIT0 + (unsigned)__builtin_ctz(m)), s)) < 0)
                    return HIT_NO_LANE;
                pats.lane[ln].val[LV(s)] = (uint8_t)k;
            }
        st->comp = st->comp2 = SC_NONE;           /* (every sound has it now: the step's own goes) */
        st->cval = st->cval2 = 0;
        st->cond = 0;
    }
    ln = lfind(trk, pt, (int)(LANE_HIT0 + (unsigned)snd), s);
    if (hit_plain(h)) {
        if (ln >= 0) {
            pats.lane[ln].val[LV(s)] = LOCK_NONE;
            lane_drop_empty(ln);
        }
        return HIT_OK;
    }
    if ((k = hit_intern(h)) < 0)
        return HIT_NO_ROOM;
    if (ln < 0 && (ln = lalloc(trk, pt, (int)(LANE_HIT0 + (unsigned)snd), s)) < 0)
        return HIT_NO_LANE;
    pats.lane[ln].val[LV(s)] = (uint8_t)k;
    return HIT_OK;
}
static void hit_sound_off(int trk, int pt, int s, int snd)   /* a sound taken off a step: its settings and pitch there go */
{
    for (int i = 0; i < 2; i++) {
        int ln = lfind(trk, pt, (int)((i ? LANE_TUNE0 : LANE_HIT0) + (unsigned)snd), s);
        if (ln >= 0) {
            pats.lane[ln].val[LV(s)] = LOCK_NONE;
            lane_drop_empty(ln);
        }
    }
}
