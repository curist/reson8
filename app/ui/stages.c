/* SPDX-License-Identifier: MPL-2.0 */
/* The input's stages.c: the undo history's stages: what each holds, opened, closed and put back (../undo.c keeps the history). A part of ui.c, which says the order. */

/* ------------------------------------------------------------- undo --- */
#define UNDO_RUN_MS 1000u
static uint32_t undo_t;                          /* (local fork) the stage open: its last touch */
enum { TAKE_NEW, TAKE_ON, TAKE_LOST };
static uint8_t undo_take;                        /* the take's stage: it opens at the next thing written; it is the history's
                                                  * newest U_TAKE and grows; none for this take, it did not fit */
static uint8_t undo_rec_own;                     /* (ours, S22) mod_knob's REC move opening the knob's own stage */
static uint8_t undo_t_xl;                        /* (local fork) undo_one's banner in t is a U_XL stage's */
/* ---- a stage's lanes: its records (pages/state.c lane_rec) ---- */
static unsigned lane_owner(const lane_t *l)      /* the pattern, or the MOD pattern, a lane is of */
{
    return lane_is_mod(l) ? 0xFF00u | (unsigned)lane_mod_pat(l) : (unsigned)l->trk << 8 | l->pat;
}
static int lane_of(const lane_t *l, const uh_key_t *k)   /* a lane of stage k's pattern */
{
    return l->used && lane_owner(l) == (k->kind == U_MOD ? 0xFF00u | k->pt : (unsigned)k->trk << 8 | k->pt);
}
static int lane_noted(int i, int q)              /* stage i has a record for place q of the pool */
{
    const uint8_t *p;
    for (uint32_t o = 0; (p = uh_rec(i, o)) != 0; o += UH_RLEN(p))
        if (REC_LANE(p) && p[offsetof(lane_t, gen)] == q)
            return 1;
    return 0;
}
static uint8_t lane_room(const lane_t *l)        /* a record's first byte for l: its page, and room up to its last value */
{
    int n = l->used ? PAGE_STEPS : 0;
    while (n && l->val[n - 1] == LOCK_NONE)
        n--;
    return (uint8_t)((n + 3) / 4 << 3 | l->used);
}
/* a record of place q for stage i: its lane, or (was 0) that there was none. take: a take's stage, with room for any
 * values, and those the interrupt changed since (still in seq's ring) as they were. 0: no room for it */
static int lane_note(int i, int q, int was, int take)
{
    const uint32_t irq = plat_lock();
    lane_t l;
    uint8_t *p;
    take_ahead(1);
    l = pats.lane[q];
    take_ahead(0);
    plat_unlock(irq);
    l.gen = (uint8_t)q;
    if (!was)
        l.used = 0;
    l.used = take ? l.used | PAGE_STEPS / 4 << 3 : lane_room(&l);
    p = uh_rec_size(i, uh_recs(uh_at(i)), 0, UH_RLEN(&l.used));
    if (p)
        memcpy(p, &l, UH_RLEN(&l.used));
    return p != 0;
}
static void lanes_note(const uh_key_t *k, int was)   /* the lanes of its pattern it has no record of: as it opens (was),
                                                  * and those there since (was 0) */
{
    for (int q = 0; q < NLANE; q++)
        if (lane_of(&pats.lane[q], k) && !lane_noted(uh_next(), q))
            lane_note(uh_next(), q, was, 0);
}
static int lane_place(int i, const lane_t *l);
/* the records of the stage the next undo takes made ready for it: the lanes made since it opened noted (as it closes),
 * each record with room for the lane now in its place; closing, those the change left as they were go. All before the
 * undo moves anything */
static void lanes_since(const uh_key_t *k, int close)
{
    lane_t l, now;
    uint8_t *p;
    uint32_t at = 0, o = 0;
    if (close)
        lanes_note(k, 0);
    for (; (p = lane_rec(uh_next(), &o, &l)) != 0; at = o) {
        const int q = lane_place(uh_next(), &l);
        const uint32_t n = o - at;
        uint8_t room;
        if (q < 0)
            continue;
        now = pats.lane[q];
        now.gen = l.gen;
        room = lane_room(&now);
        if (close && !memcmp(&now, &l, sizeof l)) {
            uh_rec_size(uh_next(), at, n, 0);
            o = at;
        } else if (room >> 3 > p[0] >> 3) {
            l.used |= room & 0xF8u;
            o = at + UH_RLEN(&l.used);
            memcpy(uh_rec_size(uh_next(), at, n, UH_RLEN(&l.used)), &l, UH_RLEN(&l.used));
        }
    }
}
/* where stage i's record l goes: its place in the pool; the place of the same lane, if a write no stage holds made it
 * again elsewhere; the first free one, if such a write put another pattern's lane there. -1: nowhere (none was there,
 * and none of this pattern's is now; or none is free) */
static int lane_place(int i, const lane_t *l)
{
    int q = l->used ? lane_find(pats.lane, l->trk, l->pat, l->param, lane_page(l) * PAGE_STEPS) : -1;
    if (q >= 0 && !lane_noted(i, q))
        return q;
    q = l->gen;
    if (!pats.lane[q].used || lane_owner(&pats.lane[q]) == lane_owner(l))
        return q;
    for (q = l->used ? 0 : NLANE; q < NLANE && pats.lane[q].used; q++)
        ;
    return q < NLANE ? q : -1;
}
static int lanes_fit(int i)                      /* each lane stage i brings back has a place in the pool, and each it
                                                  * takes away room in its record */
{
    lane_t l;
    const uint8_t *p;
    int need = 0;
    for (uint32_t o = 0; (p = lane_rec(i, &o, &l)) != 0;) {
        const int q = lane_place(i, &l);
        need += l.used && pats.lane[l.gen].used && lane_owner(&pats.lane[l.gen]) != lane_owner(&l);
        if (q >= 0 && lane_room(&pats.lane[q]) >> 3 > p[0] >> 3)
            return 0;
    }
    return need <= NLANE - lane_count(pats.lane);
}
static void lanes_swap(int i)                    /* stage i's lanes and the pool's change places: an undo, a redo */
{
    lane_t l, was;
    uint8_t *p;
    for (uint32_t o = 0; (p = lane_rec(i, &o, &l)) != 0;) {
        const int q = lane_place(i, &l);
        if (q < 0)
            continue;
        was = pats.lane[q];
        if (!was.used) {                         /* (none there: whose place it is stays known) */
            was = l;
            was.used = 0;
        }
        lane_put(pats.lane, q, &l);
        was.gen = (uint8_t)q;
        was.used |= p[0] & 0xF8u;                /* (its room stays) */
        memcpy(p, &was, UH_RLEN(p));
    }
}
/* (ours, S1) a pattern's stage images it in proj_stage: its eight setting bytes, then its 256 steps through pat_st (a
 * quarter with no page reads as zeros; UNDO_PAT, pages.c). proj_stage is free here: every use is inside one call of the
 * undo's open, close or apply, none of which saves, restores or writes a resource, the other users of that buffer */
_Static_assert(UNDO_PAT <= sizeof proj_stage && TPAT_SET + NQUART * sizeof(page_t) == UNDO_PAT, "the pattern's image fits proj_stage");
static void undo_img_fill(int trk, int pt)
{
    const tpat_t *tp = &pats.pat[trk][pt];
    for (unsigned i = 0; i < TPAT_SET; i++)
        proj_stage[i] = i == offsetof(tpat_t, lstart) || i == offsetof(tpat_t, lend) ? 0 : ((const uint8_t *)tp)[i];   /* (LOOP
                                                  * BAR is no edit) */
    for (int q = 0; q < NQUART; q++) {
        uint8_t *d = proj_stage + TPAT_SET + q * sizeof(page_t);
        if (pat_has(tp, q * PAGE_STEPS))
            memcpy(d, pst(tp, q * PAGE_STEPS), sizeof(page_t));
        else
            memset(d, 0, sizeof(page_t));
    }
}
static int page_zero(const void *p)              /* 64 steps that hold nothing: they need no page */
{
    const uint32_t *w = p;
    for (unsigned i = 0; i < sizeof(page_t) / 4u; i++)
        if (w[i])
            return 0;
    return 1;
}
static int undo_q_empty(int q) { return page_zero(proj_stage + TPAT_SET + q * sizeof(page_t)); }   /* the image's quarter q */
static int undo_img_fits(int trk, int pt)        /* the pages the image needs (a quarter it fills that has none) are
                                                  * free, past another pattern's length (pat_pages_room), or are
                                                  * this pattern's own, an empty quarter's, let go */
{
    const tpat_t *tp = &pats.pat[trk][pt];
    int need = 0;
    for (int q = 0; q < NQUART; q++)
        need += !undo_q_empty(q) && !pat_has(tp, q * PAGE_STEPS);
    for (int q = 0; q < NQUART; q++)
        need -= undo_q_empty(q) && pat_has(tp, q * PAGE_STEPS);
    return need <= pat_pages_room(&pats, tp);
}
static void pages_go(tpat_t *tp, uint32_t set)   /* the pages of the pattern's quarters in set are free again */
{
    for (int q = 0; q < NQUART; q++)
        if (set >> q & 1u)
            pat_free_q(&pats, tp, q);
}
static void undo_img_put(int trk, int pt)        /* after an apply: the image back into the pattern, its settings never
                                                  * its page list, a quarter with steps through pat_stw, an empty one's
                                                  * page let go (pat_free_q zeroes it) */
{
    tpat_t *tp = &pats.pat[trk][pt];
    uint32_t empty = 0;
    for (unsigned i = 0; i < TPAT_SET; i++)
        if (i != offsetof(tpat_t, lstart) && i != offsetof(tpat_t, lend))   /* (LOOP BAR: as it is now) */
            ((uint8_t *)tp)[i] = proj_stage[i];
    for (int q = 0; q < NQUART; q++)
        empty |= (uint32_t)undo_q_empty(q) << q;
    pages_go(tp, empty);
    for (int q = 0; q < NQUART; q++)
        if (!undo_q_empty(q)) {
            step_t *d = pstw(tp, q * PAGE_STEPS);
            if (pat_has(tp, q * PAGE_STEPS))     /* (no page after all: the interrupt's recording took the last one) */
                memcpy(d, proj_stage + TPAT_SET + q * sizeof(page_t), sizeof(page_t));
        }
}
#define UARR_COND 1                               /* U_ARR's key n: the conductor's key and scale (a level of its own) */
#define UARR_METER 2                              /* (ours) U_ARR's key n: the time signature, with every length */
static lens_t met_lens;                          /* TIME SIGNATURE: every pattern's length as the list opened, and */
static uint8_t met_from = 0xFF;                  /* the signature then (0xFF: not changed since; list_open, an undo) */
static int undo_regs(uh_key_t k, uh_reg_t r[3])  /* (local fork) a stage's regions (the same at open, close and apply) */
{
    switch (k.kind) {
    case U_PAT:
        undo_img_fill(k.trk, k.pt);
        r[0] = (uh_reg_t){proj_stage, UNDO_PAT};
        return 1;
    case U_SOUND:
        r[0] = (uh_reg_t){&proj.trk[k.trk], (uint16_t)(k.n * sizeof(trk_t))};
        return 1;
    case U_MASTER:
        r[0] = (uh_reg_t){proj.master, NMS};
        return 1;
    case U_XL:                                   /* (its lanes alone: xl_drop) */
    case U_TAKE:                                 /* (its records alone: take_swap) */
        return 0;
    case U_MOD:                                  /* (ours, S22) the MOD patterns and the scenes' MOD column (one run:
                                                  * project.c's assert) */
        r[0] = (uh_reg_t){pats.mod, (uint16_t)(sizeof pats.mod + sizeof pats.scene_mod)};
        return 1;
    default:
        if (k.kind == U_ARR && k.n == UARR_METER) {   /* (ours) every length as it is, then the song (its meter),
                                                  * both in proj_stage (as undo_img_fill), never the live song: an
                                                  * apply then changes no live byte, and undo_one writes the
                                                  * lengths before the meter (the sequencer's latch reads them) */
            _Static_assert(sizeof(lens_t) + sizeof pats.song <= sizeof proj_stage, "the time signature's image fits proj_stage");
            lens_get(&pats, (lens_t *)proj_stage);
            memcpy(proj_stage + sizeof(lens_t), &pats.song, sizeof pats.song);
            r[0] = (uh_reg_t){proj_stage, sizeof(lens_t) + sizeof pats.song};
            return 1;
        }
        r[0] = (uh_reg_t){&pats.song, sizeof pats.song};
        r[1] = (uh_reg_t){pats.scene, sizeof pats.scene};
        r[2] = (uh_reg_t){pats.weave, sizeof pats.weave};
        return 3;
    }
}
/* a thing a take writes and the bytes noted for it (a take_t, or its record) change places. 0: a step on no page, and
 * none is free: neither changed */
static int take_xch(uint8_t *p)
{
    uint8_t *x = &pats.lane[p[1]].val[p[2]];
    int n = 1;
    if (p[0] >= TK_STEP) {
        tpat_t *tp = &pats.pat[p[1] / NPATT][p[1] % NPATT];
        x = &tp->nst;
        if (p[0] == TK_STEP) {
            n = sizeof(step_t);
            if (!pat_has(tp, p[2])) {
                if (!memcmp(p + offsetof(take_t, was), &STEP_NONE, sizeof(step_t)))
                    return 1;
                if (!pat_pages_free(&pats))
                    return 0;
            }
            x = (uint8_t *)pstw(tp, p[2]);
        } else if (p[0] == TK_WEAVE) {
            x = (uint8_t *)&pats.weave[p[1]].st[p[2]];
            n = sizeof(wv_step_t);
        }
    }
    uh_xch(x, p + offsetof(take_t, was), (uint32_t)n);
    return 1;
}
/* what is still in seq's ring as it was before, from the newest to the oldest, and (back 0) as it is again: under the lock */
static void take_ahead(int back)
{
    uint8_t n = (uint8_t)(seq.tk_w - seq.tk_r), i = back ? seq.tk_w : seq.tk_r;
    for (; n--; i = (uint8_t)(i + !back))
        (void)take_xch(&seq.tk[(i = (uint8_t)(i - !!back)) % TK_RING].what);
}
static int undo_shut(void)                        /* (local fork) the stage open, done: what it changed is kept, without what
                                                   * a take wrote since. 0: it changed nothing and is gone */
{
    uh_key_t k;
    uh_reg_t r[3];
    uint32_t irq;
    int kept;
    if (!uh_open_key(&k))
        return 1;
    if (k.n & UH_REC)
        lanes_since(&k, 1);
    irq = plat_lock();
    take_ahead(1);
    kept = uh_close(r, undo_regs(k, r));
    take_ahead(0);
    plat_unlock(irq);
    return kept;
}
static void take_drain(void);
static int undo_close(void)                       /* the same, a take's writes until now out of it */
{
    take_drain();
    return undo_shut();
}
/* ROTATE's count and what it turns. rot_snd: a kit's sound shown alone, else (0xFF) the whole pattern. rot_c is the
 * count for the pattern and sound whose key is rot_k (rot_key): kept through other edits (a changed length: on from
 * there), 0 for another key or a loaded project. smv.d is the part of it the open stage can still take back exactly
 * (rot_now; recording: none, each click starts from the pattern as it is, with what was recorded since). */
static int16_t rot_c;
static uint16_t rot_k;
static int rot_snd(void) { return is_drum(sel_trk()) ? ui.in.dsound % NDRUM : 0xFF; }
static uint16_t rot_key(void) { return (uint16_t)((sel_trk() * NPATT + cur_pat(sel_trk())) << 8 | rot_snd()); }
static int rot_open(void)                    /* a ROTATE preview is open on the key the count belongs to (a kit's whole-kit
                                              * SEL rotation too: the tag counts it on the sound shown) */
{
    return smv.on && smv.rot && smv.rk == rot_k;
}
static int rot_now(void)
{
    return rot_open() && !seq.rec && smv.snd == rot_snd() && smv.rk == rot_key() ? smv.d : 0;
}
static void rot_fold(void)                   /* a ROTATE preview ends (any way): its offset is the count's now, kept inside
                                              * the pattern's length */
{
    if (rot_open()) {
        const int n = snd_len((smv.rk >> 8) / NPATT, (smv.rk >> 8) % NPATT, smv.rk & 0xFF);   /* (a sound's own) */
        rot_c = (int16_t)((rot_c + smv.d) % n);
    }
}
/* smv's lifetime, in one place each. A stage (on, copy, snd, rot, rk, pg, src, strk, spt, d) is one open preview:
 * mv_begin or act_paste opens it, mv_stop ends it mid-gesture (another edit, undo, undo_aside, a load: the caller
 * closes the stage; a take's write, mv_written: the next edit does). The gesture (keys, set, base, first, d0) lives
 * from the first OCT (or the paste) until the last original key is let go, a fresh key goes down with none held, a bar
 * change, ed_end or a load: mv_end (or after_load's mv_forget) clears every field there and nowhere else. Mid-gesture
 * only do_undo narrows it (d or set), and mv_begin carries it on. ROTATE's preview is a stage with no gesture (no
 * keys): pat_rotate opens it, every end above closes it, and rot_fold (the one place) hands its offset to rot_c; rot_c
 * is cleared by pat_rotate (another key) and after_load. */
static void mv_stop(void)                    /* (the preview ends; the open stage is the caller's to close) */
{
    rot_fold();
    smv.on = 0;
}
static void mv_forget(void) { memset(&smv, 0, sizeof smv); }   /* (the gesture is over: nothing of it outlasts it) */
/* a write the open stage did not make (a take's, from the interrupt: seq.note_dirty) ends its preview: the next click or
 * OCT starts from the pattern as it is (mv_put rebuilds from the stage's image, which has none of it). Final review C1: a
 * ROTATE click made during a take kept its stage open past the take's end, and the next click rebuilt the pattern without
 * what was recorded since */
static void mv_written(void)
{
    if (smv.on && seq.note_dirty)
        mv_stop();
}
static void mv_end(void)                     /* (a move/paste preview commits: its open stage closes, the gesture ends) */
{
    if (smv.on) {
        const int back = !smv.copy && smv.d == 0;
        rot_fold();
        smv.on = 0;
        if (back)                                /* (back at its offset zero: nothing to undo; the stage goes) */
            (void)uh_abort();
        else
            (void)undo_close();
    }
    mv_forget();
}
/* ---- a take's stage (U_TAKE): everything a recording wrote, on any track, pattern and scene, one undo. The interrupt puts
 * what a thing was in seq's ring before it writes it (seq.h take_t); the main loop, whose the history is, takes it from
 * there: before any stage opens, closes or is applied, and every frame. The first note of a thing is what was there before
 * the take. The stage opens at the first and grows where it is, under those opened since: a sound turned in the take is
 * a step of its own above it. After an undo, or an edit by hand that may hold the same thing, the take goes on in
 * another stage, on top: undone in the order they were made, each gives back what it found */
static int take_apart(const uh_key_t *k, int what, int who)   /* stage k may hold it too */
{
    return what == TK_LOCK    ? k->n & UH_REC
           : k->kind == U_ARR ? what != TK_STEP
                              : k->kind == U_PAT && k->trk * NPATT + k->pt == who;
}
static void take_lose(void)                      /* no room for it (or for what a frame wrote): it goes whole, half a take
                                                  * undone being worse than none; said once */
{
    int i = undo_take == TAKE_ON ? uh_next() : -1;
    while (i >= 0 && uh_buf[uh_at(i)] != U_TAKE)
        i--;
    if (i >= 0)
        uh_drop(i);
    if (undo_take != TAKE_LOST)
        say_no(S_NO_UNDO, S_FOR_THIS_RECORDING);
    undo_take = TAKE_LOST;
}
static int take_top(void)                        /* the next undo's is a take's stage */
{
    uh_key_t k;
    return uh_peek(0, &k) && k.kind == U_TAKE;
}
static void browse_end(void)                     /* (another stage is the newest from here) */
{
    if (undo_browse != BR_LOAD)
        undo_browse = 0;
}
static int take_into(int what, int who)          /* the stage a thing the take writes goes into; -1: the take has none */
{
    uh_key_t k;
    int i = uh_next(), under;
    if (undo_take == TAKE_ON) {
        for (; i >= 0; i--) {
            uh_key(i, &k);
            if (k.kind == U_TAKE)
                return i;
            if (take_apart(&k, what, who))
                break;
        }
        if (i < 0)                               /* (pushed out) */
            take_lose();
    }
    if (undo_take == TAKE_LOST)
        return -1;
    under = uh_open_key(&k) && (k.kind == U_SOUND || k.kind == U_MASTER) && !uh_joined(0);   /* (a knob being turned: its
                                                  * step stays the newest, open, however the take's writes fall among its
                                                  * clicks) */
    if (!under) {
        if (smv.on)
            mv_stop();
        (void)undo_shut();
        browse_end();
    }
    undo_take = TAKE_ON;
    return uh_slip((uh_key_t){U_TAKE, 0, UH_REC, 0}, under);
}
static void take_keep(const uint8_t *e, int was)   /* what a take_t says a thing was, kept unless it is already (a lane whole;
                                                  * was 0: there was none) */
{
    const int i = take_into(e[0], e[1]);
    const uint8_t *p;
    uint32_t o = 0;
    if (i < 0)
        return;
    if (e[0] == TK_LOCK) {
        if (lane_noted(i, e[1]) || lane_note(i, e[1], was, 1))
            return;
    } else {
        for (; (p = uh_rec(i, o)) != 0; o += UH_RLEN(p))
            if (!memcmp(p, e, offsetof(take_t, was)))
                return;
        if ((p = uh_rec_size(i, o, 0, UH_RLEN(e))) != 0) {
            memcpy((uint8_t *)p, e, UH_RLEN(e));
            return;
        }
    }
    take_lose();
}
static void take_drain(void)
{
    const int n = uh_nst;
    if (seq.tk_lost) {                           /* (one did not fit: what the others were is no use without it) */
        seq.tk_r = seq.tk_w;
        seq.tk_lost = 0;
        take_lose();
    }
    while (seq.tk_r != seq.tk_w) {
        take_keep(&seq.tk[seq.tk_r % TK_RING].what, 1);
        seq.tk_r = (uint8_t)(seq.tk_r + 1u);     /* (the interrupt writes over it from here) */
    }
    kaud.nst = (uint8_t)(kaud.nst + uh_nst - n); /* (a kit being heard: its step is still the newest, kit_unvisit) */
}
/* the lane a take's lock goes on, for the caller to write: q, or (-1) one made for step of trk's pattern pat; noted first.
 * -1: none left */
static int take_lane(int q, int trk, int pat, int param, int step)
{
    uint8_t e[2] = {TK_LOCK};
    const int was = q >= 0;
    take_drain();
    if (!was) {
        if (lane_count(pats.lane) >= NLANE)
            return -1;
        (void)take_into(TK_LOCK, 0);             /* (a stage that closes for it closes before the lane is there) */
        q = lalloc(trk, pat, param, step);
    }
    e[1] = (uint8_t)q;
    take_keep(e, was);
    dirty_allow();
    return q;
}
static void rec_lock(int trk, int param)         /* a knob or a CC while a take plays: its value a lock on the step playing */
{
    const uint8_t *par = proj.trk[trk].par;
    int p, q;
    if (!seq.rec || !playing() || is_aux(trk) || param < 0 || no_lock(par, param) ||
        (p = seq_rec_at(&seq, trk, param)) < 0 ||
        (q = take_lane(lfind(trk, seq.ppat[trk], param, p), trk, seq.ppat[trk], param, p)) < 0)   /* lint_none: the take's, on "-" seq_rec_at says -1 */
        return;
    pats.lane[q].val[LV(p)] = par[param] > 254 ? 254 : par[param];
    seq.rec_used = 1;                            /* (a knob's motion in the take: its REC press is not a tap either) */
}
/* stage i's steps, weave steps and lengths and the live ones change places: an undo, a redo; the same again takes it
 * back. Its lanes are lanes_swap's. 0: it needs more pages than are free */
static int take_swap(int i)
{
    uint8_t *p;
    int ok = 1;
    for (uint32_t o = 0; (p = uh_rec(i, o)) != 0; o += UH_RLEN(p))
        if (!REC_LANE(p))
            ok &= take_xch(p);
    return ok;
}
static void take_pages(void)                     /* the pages it left empty are free again */
{
    for (tpat_t *tp = pats.pat[0]; tp < pats.pat[NSEQT]; tp++)
        for (int q = 0; q < NQUART; q++)
            if (pat_has(tp, q * PAGE_STEPS) && page_zero(pst(tp, q * PAGE_STEPS)))
                pat_free_q(&pats, tp, q);
}
static uint8_t undo_join_next;               /* (local fork) the next stage opened joins the one open now */
static void undo_join(void)   /* (local fork) the next stage opened is joined to the one open (one undo takes both;
                               * a group is two stages at most) */
{
    undo_join_next = 1;
}
static void undo_run(int kind, int trk, int n, int pt, uint32_t ms)   /* before a change: the stage open goes on (the
                                                  * same, touched within ms), or a new one starts. n: UH_REC, one that
                                                  * holds lanes */
{
    uint32_t now = plat_ms(), irq;
    uh_reg_t r[3];
    uh_key_t k;
    int join = undo_join_next, nr, below;
    if (!join)                                   /* (a take's stage never comes between two joined ones) */
        take_drain();
    browse_end();
    const int moved = smv.on;                    /* (steps moved: their stage is theirs alone) */
    if (moved)
        mv_stop();
    undo_join_next = 0;                          /* (merged into the open stage, or spent below) */
    if (!moved && uh_open_key(&k) && k.kind == kind && k.trk == trk && k.n == n && k.pt == pt &&
        (now - undo_t < ms || undo_rec_own)) {   /* (ours, S22: a MOD take's knob: one step however
                                                  * long between its moves) */
        undo_t = now;
        dirty_allow();
        return;
    }
    below = undo_shut();                         /* (0: it changed nothing and is gone) */
    k = (uh_key_t){(uint8_t)kind, (uint8_t)trk, (uint8_t)n, (uint8_t)pt};
    irq = plat_lock();
    take_ahead(1);                               /* (a take's note since the drain: after this stage opened) */
    nr = undo_regs(k, r);
    if (join && below)                           /* (the stage below went: no group to join) */
        k.kind |= UH_JOIN;
    uh_open(k, r, nr);
    take_ahead(0);
    plat_unlock(irq);
    k.kind = (uint8_t)kind;
    if (kind == U_PAT || (kind == U_MOD && n))
        lanes_note(&k, 1);
    undo_t = now;
    dirty_allow();
}
static void undo_pat(int trk, int pt, uint32_t ms)
{
    if (is_seqt(trk))
        undo_run(U_PAT, trk, UH_REC, pt, ms);
}
/* "-" (no pattern) said, with where the pattern is picked from the page shown: Steps' KNOB 1, Arrange's KNOB 4 (a
 * sound page's KNOB 1 is a sound's) */
static void say_nopat(void)
{
    say_no(S_NO_PATTERN, ui.page == P_STEPS ? S_TURN_KNOB_1 : ui.page == P_ARRANGE ? S_TURN_KNOB_4
                         : ui.page == P_BAR ? S_STEPS_KNOB_1 : S_SEQ_THEN_KNOB_1);   /* (Feel's KNOB 1 is GROOVE) */
}
/* (ours, R12) a kit's sound pages on "-": a white key down, playing (KM_PLAY) -- with it a knob, PRESET or SEL would
 * have been a step's edit there */
static int kit_none_held(void)
{
    if (!kit_none_page())
        return 0;
    for (int k = 0; k < NKEYS; k++)
        if ((ui.keys >> k & 1u) && ui.kmode[k] == KM_PLAY && ordinal(WHITE_K, 16, k) >= 0)
            return 1;
    return 0;
}
/* (ours, R11) the one way to the pattern an edit writes: track trk's pattern in this scene, its U_PAT stage opened (a
 * run of ms; 0 a stage of its own), and the pattern's number returned -- the only one the caller may write. -1 with
 * nothing opened: a track with no patterns, or a stopped one ("-": NO PATTERN said). tpat() is const: a write reaches
 * a pattern through this, and tools/lint_pattern_none.py refuses cur_pat()/tpat() on the way to a write */
static int pat_edit(int trk, uint32_t ms)
{
    if (!is_seqt(trk))
        return -1;
    if (pat_none(trk)) {
        say_nopat();
        return -1;
    }
    undo_pat(trk, cur_pat(trk), ms);             /* lint_none: the gate itself */
    return cur_pat(trk);
}
static uint8_t undo_kit_load;                     /* (a kit load's stage, and any sound's Band loads: its key's pt 1, so no
                                                   * knob's stage runs on from it, nor it from one: custom is that step's
                                                   * kit) */
static void undo_sounds(int first, int n)         /* tracks first.. (n of them) before a change to their sound */
{
    undo_run(U_SOUND, first, n, undo_kit_load || undo_browse == BR_LOAD, UNDO_RUN_MS);
}
static void undo_sound(int trk) { undo_sounds(trk, 1); }
static void undo_master(void)
{
    undo_run(U_MASTER, 0, 0, 0, UNDO_RUN_MS);
}
static void undo_arr(void)                        /* before a change to the song, the scenes or the weave */
{
    undo_run(U_ARR, 0, 0, 0, UNDO_RUN_MS);
}
static void undo_mod(int pt, int lanes, uint32_t ms)   /* (ours, S22) before a MOD edit: MOD pattern pt, with its lanes
                                                  * (lanes 1) or the patterns and the scenes' column alone (0) */
{
    undo_run(U_MOD, 0, lanes ? UH_REC : 0, pt, ms);
}
static void undo_handover(int from, int to)       /* before a clear of the scene playing, which hands over to scene to
                                                  * at once: U_ARR's key trk and pt, from + 1 and to + 1 (0: no
                                                  * handover), so its undo plays from again and its redo to (owner,
                                                  * 2026-12-05: the clear changed which scene plays) */
{
    undo_run(U_ARR, from + 1, 0, to + 1, UNDO_RUN_MS);
}
/* lane k's value on step s (-1: all of them) goes, in a stage that holds the lanes a sound change touches alone, however many they
 * are: opened at the first (*n: 0, or 2 to join it to the one open; then 1), closed by the caller (undo_join first: one
 * undo takes both). A sound taking a track clears the locks and MOD lanes it can't read, a track leaving the random player
 * its pools; a lane left with no value is freed */
static void xl_drop(int k, int s, int trk, int *n)
{
    if (*n != 1) {
        if (*n)
            undo_join();
        undo_run(U_XL, trk, UH_REC, 0, 0);
        *n = 1;
    }
    if (!lane_noted(uh_next(), k))
        lane_note(uh_next(), k, 1, 0);
    if (s >= 0)
        pats.lane[k].val[LV(s)] = LOCK_NONE;
    else
        memset(pats.lane[k].val, LOCK_NONE, PAGE_STEPS);
    lane_drop_empty(k);
}
static void undo_cond(void)                       /* (local fork) before the conductor's key or scale: they are the
                                                  * scene's (apply_brain writes them there), so the scene undoes */
{
    undo_run(U_ARR, 0, UARR_COND, 0, UNDO_RUN_MS);
}
/* (ours) before a change of the time signature: a stage of the song (the meter) and every pattern's length, so an undo
 * and a redo give both back exactly. Upstream swaps the song back and re-fits the lengths from the meter it swapped
 * out, which is no inverse: a 256-step pattern made 252 by 7/4 comes back as 144 (9 bars of 28 taken as 9 of 16), a
 * 12-step one left alone in 4/4 and taken as a bar of 3/4 as 16. The steps past a shortened end are not in it (the
 * spec's "Undo (ours)": on a full pool a later write may take their page) */
static void undo_meter(void)
{
    undo_run(U_ARR, 0, UARR_METER, 0, UNDO_RUN_MS);
}
static void undo_aside(void)                      /* (local fork) before a saved change the history leaves out (a
                                                  * mute, a kit sound's mute, a pattern pick: performance, owner
                                                  * 2026-11-12): the stage open is done first, so its diff never holds
                                                  * this change */
{
    if (smv.on)
        mv_stop();
    ui.in.held_pg = 0;
    (void)undo_close();
    dirty_allow();
}
static void weave_apply(int t);
static void scene_to(int n, int when)             /* the engine and the project go to scene n */
{
    engine_scene(n, when);
    proj.scene = (uint8_t)n;
}
static int scene_heir(int n)                      /* the scene that plays once scene n is gone: the one its key was pressed
                                                  * from (or it was made from), else the nearest in use; -1 none */
{
    if (ui.scene_from < NSCENE && ui.scene_from != n && pats.scene[ui.scene_from].used)
        return ui.scene_from;
    for (int d = 1; d < NSCENE; d++)
        if (n - d >= 0 && pats.scene[n - d].used)
            return n - d;
        else if (n + d < NSCENE && pats.scene[n + d].used)
            return n + d;
    return -1;
}
/* (local fork) after a U_ARR undo or redo: the engine follows the fields of the playing scene the stage changed
 * (was: the scene before it). The rest play on as they are: a stage's diff holds only what its own edit changed
 * (a mute or a pick closes the stage open first, undo_aside), so nothing made since is taken back. Upstream copied
 * the whole live scene back over the slot for that, which also made an edit to the playing scene (PASTE SCENE, COPY
 * TO EMPTY) undo to nothing */
static void scene_follow(const scene_t *was)
{
    const scene_t *c = &pats.scene[cur_scene()];
    for (int t = 0; t < NSEQT; t++)
        if (c->pat[t] != was->pat[t]) {
            if (c->pat[t] == PAT_NONE || was->pat[t] == PAT_NONE) {   /* (ours) into "-": nothing cued, the line's
                                                  * flag stops it; out of it as pattern_step: that pattern from step 1 */
                seq.pcue[t] = 0xFF;
                if (c->pat[t] != PAT_NONE && c->pat[t] % NPATT != cur_pat(t))
                    seq_cue_pattern(&seq, t, c->pat[t] % NPATT);
            } else if (playing() && c->pat[t] % NPATT == cur_pat(t))
                seq.pcue[t] = 0xFF;              /* back to the one playing: nothing to cue (pattern_pick's rule) */
            else
                seq_cue_pattern(&seq, t, c->pat[t] % NPATT);
            ui.in.bar = 0;
        }
    if (c->mute != was->mute)
        seq.mute = c->mute;                      /* (a solo is the mixer's: it leaves the scene's mutes alone) */
    for (int k = 0; k < NKITM; k++)
        if (c->kmute[k] != was->kmute[k])
            seq.kmute[k] = c->kmute[k];
    if (c->brain_key != was->brain_key || c->brain_scale != was->brain_scale) {
        proj.trk[AUX_BRAIN].par[TP_E2] = c->brain_key % 12u;
        proj.trk[AUX_BRAIN].par[TP_E3] = c->brain_scale % NBS;
        apply_brain();
    }
    if (c->brain_deg != was->brain_deg)
        seq.brain_deg = c->brain_deg;
    if (c->weave != was->weave) {
        seq.wv_ppat = (uint8_t)(c->weave % NPATT);
        for (int t = 0; t < NSEQT; t++)
            weave_apply(t);
    }
}
/* (local fork) one stage of the history: peek it, apply it, run its follow-up, and write its banner into t (a
 * group's lower stage is what it says: undoing, that one comes last and overwrites; redoing, it comes first and the
 * upper's does not) */
static int undo_one(int redo, char *t)            /* 1: it needed pages or lanes that are not free, and changed nothing */
{
    char b[24];
    uh_reg_t r[3];
    uh_key_t k;
    scene_t live;
    uint32_t used_was = 0;                       /* (the scenes that exist, before the undo or redo: a redo of a
                                                  * key's scene plays it) */
    uint32_t irq;
    int nr, i, no = 0;
    if (!uh_peek(redo, &k))
        return 0;
    b[0] = 0;
    live = pats.scene[cur_scene()];
    for (int i = 0; i < NSCENE; i++)
        used_was |= (uint32_t)pats.scene[i].used << i;
    if (!redo && (k.n & UH_REC))
        lanes_since(&k, 0);
    i = uh_next() + redo;
    if (!lanes_fit(i))
        return 1;
    irq = plat_lock();                           /* (one moment's: a take's note since the drain lands after it) */
    take_ahead(1);
    nr = undo_regs(k, r);
    uh_apply(redo, r, nr);
    if (k.kind == U_PAT ? !undo_img_fits(k.trk, k.pt) : k.kind == U_TAKE && !take_swap(i)) {
        uh_apply(!redo, r, nr);                  /* (ours, S1) it needs more pages than the pool has: applied back the other
                                                  * way, so its bytes and the cursor are as they were */
        no = 1;
        if (k.kind == U_TAKE)
            (void)take_swap(i);
    } else if (k.kind == U_PAT)
        undo_img_put(k.trk, k.pt);
    if (k.kind == U_TAKE)
        take_pages();
    take_ahead(0);
    plat_unlock(irq);
    if (no)
        return 1;
    lanes_swap(i);
    switch (k.kind) {
    case U_PAT:
        trk_pat(b, k.trk, k.pt);
        break;
    case U_TAKE:
        s_cat(b, S_RECORDING);
        break;
    case U_SOUND:
        proj.trk[AUX_BRAIN].par[TP_E2] = pats.scene[cur_scene()].brain_key % 12u;   /* (the key and scale are the
                                                  * scene's: apply_brain below must not write a restored one into it) */
        proj.trk[AUX_BRAIN].par[TP_E3] = pats.scene[cur_scene()].brain_scale % NBS;
        for (int i = 0; i < k.n; i++) {
            int tr = k.trk + i;
            engine_set_all(tr);
            if (tr < NSEQT)
                weave_apply(tr);             /* (the weave is the track's sound) */
            if (is_aux(tr))
                apply_aux(tr);
        }
        apply_brain();
        if (grp_index(ui.page) < 0)              /* (a kit has a page more under ENV: off it, back to the first) */
            ui.page = (uint8_t)grp_page(page_group(ui.page), 0);
        if (k.pt)                                /* (a load undone or redone: another sound than Band's pick, whatever
                                                  * its name; a knob's or OCT's leaves the pick. Each undone moves
                                                  * its bit up one, each redone down: the pick's own redone, bit 0.
                                                  * Past seven undone the bit is gone: the factory sound's place
                                                  * shows, redone or not) */
            ui.preset_own = (uint8_t)(redo ? ui.preset_own >> 1 : ui.preset_own << 1);
        if (k.n > 1)
            s_cat(s_cat(s_cat(b, TRACK_NAME[k.trk]), S_TO_2), TRACK_NAME[k.trk + k.n - 1]);
        else
            s_cat(s_cat(b, TRACK_NAME[k.trk]), S_SOUND_3);
        break;
    case U_MASTER:
        engine_master_all();
        s_cat(b, S_MASTER);
        break;
    case U_XL:                                   /* the lanes a sound change cleared */
        s_cat(s_cat(b, TRACK_NAME[k.trk]), S_LOCKS_2);
        break;
    case U_MOD:                                  /* (ours, S22) the engine plans the lanes again from where the pattern is */
        seq.mod_edit = 1;
        num_s((uint32_t)k.pt % NPATT + 1u, s_cat(b, S_MOD_P_2));
        break;
    default: {
        int cur = cur_scene(), was = (int)(used_was >> cur & 1u), to = cur;
        scene_t *c = &pats.scene[cur];
        if (k.n == UARR_METER) {                 /* (ours) the time signature: the stage applied to its image alone
                                                  * (undo_regs), the lengths written back exactly, then the song with
                                                  * its meter byte last -- the list's order: the sequencer's latch
                                                  * (seq.c meter_latch, in the audio interrupt on this core: a compiler
                                                  * barrier orders the stores for it) reads the lengths. No scene bytes
                                                  * in the stage, nothing for the scene to follow */
            const uint8_t *im = proj_stage, *sg = im + sizeof(lens_t);
            const size_t mo = offsetof(song_t, meter);
            lens_set(&pats, (const lens_t *)im);
            __asm__ volatile("" ::: "memory");
            memcpy(&pats.song, sg, mo);
            memcpy((uint8_t *)&pats.song + mo + 1u, sg + mo + 1u, sizeof pats.song - mo - 1u);
            __asm__ volatile("" ::: "memory");
            pats.song.meter = sg[mo];
            met_from = 0xFF;                     /* (defensive: list_open resets it too, and no undo reaches an open
                                                  * list's turns) */
            ui.in.bar = 0, ui.in.bar_cut = 0xFF; /* (as the list's change) */
            s_cat(b, S_TIME_SIGNATURE);
            break;
        }
        if (k.trk) {                             /* a clear's handover: the scene it left plays again, at once (the
                                                  * redo: the one it handed over to) */
            to = (redo ? k.pt : k.trk) - 1;
            if (to < NSCENE && pats.scene[to].used)
                scene_to(to, SCENE_NOW);
            else
                to = cur;
        } else if (was && !c->used) {            /* a scene the change made is gone with it: the one it was made
                                                  * over plays again, as a cleared scene's key hands over */
            to = scene_heir(cur);
            if (to >= 0)
                scene_to(to, SCENE_NOW);
            else
                to = cur;                        /* (nothing to hand over to: the only scene back, or none) */
        } else if (was)                          /* the engine follows what the stage changed in the scene playing */
            scene_follow(&live);                                        /* (the scene playing didn't exist before: the stage's own restore
                                                  * or removal stands, and the song may be playing it) */
        if (seq.cue < NSCENE && !pats.scene[seq.cue].used)
            engine_scene(to, SCENE_BAR);         /* (a cue on a scene the undo took: off, the one playing stays) */
        if (redo && to == cur) {                 /* a scene the redo brings back plays, as its key would (while
                                                  * playing, cued at the bar line; two in one stage: nowhere) */
            int n = -1, cnt = 0;
            for (int i = 0; i < NSCENE; i++)
                if (pats.scene[i].used && !(used_was >> i & 1u))
                    n = i, cnt++;
            if (cnt == 1) {
                scene_to(n, playing() ? SCENE_AT[scene_at()] : SCENE_NOW);
            }
        }
        if (ui.name_slot > pats.song.len)
            ui.name_slot = pats.song.len;
        s_cat(b, k.n == UARR_COND ? S_COND_KEY : S_SONG_AND_SCENES);
        break;
    }
    }
    if (redo ? (!t[0] || undo_t_xl) : !(k.kind == U_XL && t[0])) {   /* (a group says what its lower stage says,
                                                  * unless that is a U_XL: then the sound's) */
        int i = 0;
        while ((t[i] = b[i]) != 0)
            i++;
        undo_t_xl = (uint8_t)(k.kind == U_XL);
    }
    return 0;
}
static void browse_back(void)                    /* before a sound loads: in a turn of a browse, its step taken back, so the
                                                  * sound and the locks it started from are what the load goes over and
                                                  * its stage keeps. Quietly: no message, and the sound's bytes in the
                                                  * project alone, the load's engine_set_all the engine's only one: until
                                                  * then a step that plays can put a lock given back here on the sound
                                                  * still playing, the last one tried; the load ends that. What it leaves
                                                  * to redo goes as the load's stage opens */
{
    uh_reg_t r[3];
    uh_key_t k;
    char t[24];
    int was;
    if (!(undo_browse & BR_TURN))
        return;
    take_drain();
    was = undo_browse;
    undo_browse = BR_LOAD;
    if (was & BR_TOP && uh_peek(0, &k)) {
        const int locks = uh_joined(0);
        uh_apply(0, r, undo_regs(k, r));
        if (locks)
            undo_one(0, t);
    }
}
static void do_undo(int redo)
{
    char t[24];
    uh_key_t k;
    if (smv.on && !redo)
        smv.d = 0;                               /* (the open preview undone: its steps are back where this stage began) */
    else
        smv.set = 0;                             /* (another stage undone or redone: the next move starts from the steps
                                                  * shown, its keys kept) */
    mv_stop();                               /* (an open move/paste preview's stage is this undo's, closed here) */
    if (!smv.keys)
        mv_forget();                             /* (no original key down: the gesture, a paste's too, is over) */
    (void)undo_close();
    if (!uh_peek(redo, &k)) {
        say_no(redo ? S_NOTHING_TO_REDO : S_NOTHING_TO_UNDO, 0);
        return;
    }
    t[0] = 0;
    {
        int more, done = 0, no = 0;
        do {                                     /* undoing: the upper stage first, then the one it is joined to; redoing:
                                                  * the lower first, then any joined to it */
            more = redo ? 0 : uh_joined(0);
            no = undo_one(redo, t);
            done += !no;
            if (redo)
                more = uh_joined(1);
        } while (more && !no);
        if (no) {                                /* (ours, S1) NO ROOM: a joined pair changes both or neither, so the
                                                  * stage already applied is taken back */
            char u[24];
            if (done)
                undo_one(!redo, u);
            say_no(S_NO_ROOM, S_THE_PATTERNS_ARE_FULL);
            return;
        }
    }
    if (undo_take == TAKE_ON)                    /* (a take going on: what it writes next is a stage of its own) */
        undo_take = TAKE_NEW;
    undo_t = 0;                                  /* (no edit goes on with it) */
    undo_browse = 0;
    dirty_allow();
    mark_dirty();
    say(redo ? S_REDO : S_UNDO, t);
}
