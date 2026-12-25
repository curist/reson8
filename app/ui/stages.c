/* SPDX-License-Identifier: MPL-2.0 */
/* The input's stages.c: the undo history's stages: what each holds, opened, closed and put back (../undo.c keeps the history). A part of ui.c, which says the order. */

/* ------------------------------------------------------------- undo --- */
#define UNDO_RUN_MS 1000u
#define UNDO_REC_MS 3000u
static uint32_t undo_t;                          /* (local fork) the stage open: its last touch */
static uint8_t undo_take;                        /* (local fork) the stage open is a take's (rec_begin) */
static uint8_t undo_rec_trk, undo_rec_pat;       /* (local fork) the pattern the take records into (rec_begin) */
static uint8_t undo_rec_mod, undo_rec_mpat;      /* (ours, S22) a MOD take's stage the newest of its own, and its MOD
                                                  * pattern (opened by a move: mod_knob; gone with an undo or redo,
                                                  * do_undo, or any other stage opened above it, undo_run) */
static uint8_t undo_rec_own;                     /* (ours, S22) mod_knob's REC move opening its own stages (the
                                                  * take's, the knob's): they leave undo_rec_mod be */
static uint8_t undo_notes_only;                  /* (local fork) the next pattern stage holds its notes, not its
                                                  * lanes (a throw's: it writes notes alone, and a stage that small
                                                  * leaves the take its room) */
static uint8_t undo_t_xl;                        /* (local fork) undo_one's banner in t is a U_XL stage's */
static int lanes_get(int trk, int pt, lane_t *out, int max)   /* a pattern's lanes: how many (-1: more than max) */
{
    int n = 0;
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && pats.lane[k].trk == trk && pats.lane[k].pat == pt) {
            if (n < max)
                out[n] = pats.lane[k];
            n++;
        }
    return n > max ? -1 : n;
}
static void lanes_set(int trk, int pt, const lane_t *src, int n)   /* a pattern's lanes become these */
{
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && pats.lane[k].trk == trk && pats.lane[k].pat == pt) {
            int keep = 0;
            for (int i = 0; i < n; i++)
                keep |= src[i].param == pats.lane[k].param && lane_page(&src[i]) == lane_page(&pats.lane[k]);   /* (S9) */
            if (!keep)
                lclear(k);
        }
    for (int i = 0; i < n; i++) {
        int k = lalloc(trk, pt, src[i].param, lane_page(&src[i]) * PAGE_STEPS);
        if (k >= 0)
            memcpy(pats.lane[k].val, src[i].val, PAGE_STEPS);
    }
}
_Static_assert(NLANE <= 255, "an undo image's gen holds a lane's place in the pool (mod_lanes_get, undo_regs)");
/* (ours, S22) a MOD pattern's lanes: how many (-1: more than max); each lane's trk (its target) and pat (its pattern
 * and shape) as they are, and its gen, in the image, its place in the pool (the interrupt's generation is the live
 * lane's alone, lane_alloc's to bump): put back there, the page numbers the lanes as it did (mod_lanes_set) */
static int mod_lanes_get(int pt, lane_t *out, int max)
{
    int n = 0;
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && lane_is_mod(&pats.lane[k]) && lane_mod_pat(&pats.lane[k]) == pt) {
            if (n < max) {
                out[n] = pats.lane[k];
                out[n].gen = (uint8_t)k;
            }
            n++;
        }
    return n > max ? -1 : n;
}
static void mod_lanes_set(int pt, const lane_t *src, int n)   /* (ours, S22) a MOD pattern's lanes become these */
{
    for (int k = 0; k < NLANE; k++)
        if (pats.lane[k].used && lane_is_mod(&pats.lane[k]) && lane_mod_pat(&pats.lane[k]) == pt) {
            int keep = 0;
            for (int i = 0; i < n; i++)
                keep |= src[i].trk == pats.lane[k].trk && src[i].param == pats.lane[k].param &&
                        lane_page(&src[i]) == lane_page(&pats.lane[k]);   /* (S9: a lane by its page too) */
            if (!keep)
                lclear(k);
        }
    for (int i = 0; i < n; i++) {                /* (a lane kept: its shape and values put back where it is) */
        int k = mod_lane_find(pats.lane, pt, lane_mod_tgt(&src[i]), src[i].param);
        if (k < 0)                               /* (a lane gone: back at its place in the pool when it is free) */
            k = lane_alloc_at(pats.lane, src[i].gen, src[i].trk, src[i].pat, src[i].param,
                              lane_page(&src[i]) * PAGE_STEPS);
        if (k >= 0) {
            pats.lane[k].pat = src[i].pat;
            memcpy(pats.lane[k].val, src[i].val, PAGE_STEPS);
        }
    }
}
/* (ours, S23; landing 6's final review) U_XL's room for MOD lanes: what the tracks' lanes (the locks, and across
 * kinds the Euclid lanes with them) leave of the image's UNDO_LANES, -1 when they alone overflow it. The locks come
 * first, so a change whose locks fit undoes them all whatever MOD lanes the tracks have (as before landing 6); the
 * MOD lanes then fill what is left in the pool's order.
 * Between a U_XL stage's two sides MOD lanes are only dropped, never added: an undo adds back the image's MOD lanes
 * not there (a kept one is left as it is), a redo drops those of the window not in the image (xl_mod_in) */
static int xl_room(uh_key_t k)
{
    int n = 0;
    for (int q = 0; q < NLANE; q++)
        n += xl_in(&pats.lane[q], k.trk, k.n, k.pt) && !lane_is_mod(&pats.lane[q]);
    return n > UNDO_LANES ? -1 : UNDO_LANES - n;
}
static int xl_mod_in(const lane_t *img, int n, const lane_t *l)   /* MOD lane l among an image's n lanes */
{
    for (int i = 0; i < n; i++)
        if (lane_is_mod(&img[i]) && img[i].trk == l->trk && img[i].param == l->param &&
            lane_mod_pat(&img[i]) == lane_mod_pat(l) && lane_page(&img[i]) == lane_page(l))
            return 1;
    return 0;
}
/* (ours, S1) a pattern's stage images it in proj_stage: its eight setting bytes, then its 256 steps through pat_st (a
 * quarter with no page reads as zeros; UNDO_PAT, pages.c). proj_stage is free here: every use is inside one call of the
 * undo's open, close or apply, none of which saves, restores or writes a resource, the other users of that buffer */
_Static_assert(UNDO_PAT <= sizeof proj_stage && TPAT_SET + NQUART * sizeof(page_t) == UNDO_PAT, "the pattern's image fits proj_stage");
static void undo_img_fill(int trk, int pt)
{
    const tpat_t *tp = &pats.pat[trk][pt];
    for (unsigned i = 0; i < TPAT_SET; i++)
        proj_stage[i] = ((const uint8_t *)tp)[i];
    for (int q = 0; q < NQUART; q++) {
        uint8_t *d = proj_stage + TPAT_SET + q * sizeof(page_t);
        if (pat_has(tp, q * PAGE_STEPS))
            memcpy(d, pst(tp, q * PAGE_STEPS), sizeof(page_t));
        else
            memset(d, 0, sizeof(page_t));
    }
}
static int undo_q_empty(int q)                   /* the image's quarter q holds nothing: it needs no page */
{
    const uint8_t *d = proj_stage + TPAT_SET + q * sizeof(page_t);
    for (unsigned i = 0; i < sizeof(page_t); i++)
        if (d[i])
            return 0;
    return 1;
}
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
static void undo_img_put(int trk, int pt)        /* after an apply: the image back into the pattern, its settings never
                                                  * its page list, a quarter with steps through pat_stw, an empty one's
                                                  * page let go (pat_free_q zeroes it) */
{
    tpat_t *tp = &pats.pat[trk][pt];
    for (unsigned i = 0; i < TPAT_SET; i++)
        ((uint8_t *)tp)[i] = proj_stage[i];
    for (int q = 0; q < NQUART; q++)
        if (undo_q_empty(q))
            pat_free_q(&pats, tp, q);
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
static int undo_regs(uh_key_t k, uh_reg_t r[3], lane_t *lanes)   /* (local fork) a stage's regions (the same at open,
                                         * close and apply); a pattern's lanes, live as they are, into lanes' image */
{
    uint8_t *img = UNDO_CNT(lanes);
    int nl;
    switch (k.kind) {
    case U_PAT:
        undo_img_fill(k.trk, k.pt);
        r[0] = (uh_reg_t){proj_stage, UNDO_PAT, 0};
        if (!k.n)                                /* (more than UNDO_LANES at the start: the locks stay out of it) */
            return 1;
        memset(img, 0, UNDO_IMG);
        nl = lanes_get(k.trk, k.pt, lanes + 1, UNDO_LANES);
        img[0] = (uint8_t)nl;
        img[1 + (nl < 0 ? UNDO_LANES : nl) * sizeof(lane_t)] = 0xFFu;
        r[1] = (uh_reg_t){img, UNDO_IMG, 1};     /* (whole: a lane set comes back as it was, never mixed) */
        return 2;
    case U_SOUND:
        r[0] = (uh_reg_t){&proj.trk[k.trk], (uint16_t)(k.n * sizeof(trk_t)), 0};
        return 1;
    case U_MASTER:
        r[0] = (uh_reg_t){proj.master, NMS, 0};
        return 1;
    case U_XL: {                                 /* (local fork) the lanes a sound change clears: every lock or POOL
                                                  * lane of the tracks (k.pt UXL_POOL: the pools alone; UXL_KIND:
                                                  * across kinds, the Euclid lanes too), as one image (count
                                                  * first, 255: more than UNDO_LANES - a track with more locks
                                                  * than that has them in no stage); (ours, S23) then the MOD lanes on
                                                  * them in the pool's order while room is left (xl_room) */
        int nl = 0, room = xl_room(k), left = room;
        memset(img, 0, UNDO_IMG);
        for (int q = 0; room >= 0 && q < NLANE; q++) {
            const lane_t *l = &pats.lane[q];
            if (xl_in(l, k.trk, k.n, k.pt) && (!lane_is_mod(l) || left-- > 0)) {
                lanes[1 + nl] = *l;
                lanes[1 + nl].gen = (uint8_t)q;   /* (its place in the pool: mod_lanes_get's) */
                nl++;
            }
        }
        img[0] = (uint8_t)(room < 0 ? 255 : nl);
        img[1 + (room < 0 ? UNDO_LANES : nl) * sizeof(lane_t)] = 0xFFu;
        r[0] = (uh_reg_t){img, UNDO_IMG, 1};
        return 1;
    }
    case U_MOD:                                  /* (ours, S22) the MOD patterns and the scenes' MOD column (one run:
                                                  * project.c's assert), and MOD pattern k.pt's lanes when k.n */
        r[0] = (uh_reg_t){pats.mod, (uint16_t)(sizeof pats.mod + sizeof pats.scene_mod), 0};
        if (!k.n)
            return 1;
        memset(img, 0, UNDO_IMG);
        nl = mod_lanes_get(k.pt, lanes + 1, UNDO_LANES);
        img[0] = (uint8_t)nl;
        img[1 + (nl < 0 ? UNDO_LANES : nl) * sizeof(lane_t)] = 0xFFu;
        r[1] = (uh_reg_t){img, UNDO_IMG, 1};     /* (whole, as U_PAT's: a lane set comes back as it was) */
        return 2;
    default:
        if (k.kind == U_ARR && k.n == UARR_METER) {   /* (ours) every length as it is, then the song (its meter),
                                                  * both in the lanes image (UNDO_CNT(lanes): they fit), never the live
                                                  * song: an apply then changes no live byte, and undo_one writes the
                                                  * lengths before the meter (the sequencer's latch reads them) */
            lens_get(&pats, (lens_t *)img);
            memcpy(img + sizeof(lens_t), &pats.song, sizeof pats.song);
            r[0] = (uh_reg_t){img, sizeof(lens_t) + sizeof pats.song, 0};
            return 1;
        }
        r[0] = (uh_reg_t){&pats.song, sizeof pats.song, 0};
        r[1] = (uh_reg_t){pats.scene, sizeof pats.scene, 0};
        r[2] = (uh_reg_t){pats.weave, sizeof pats.weave, 0};
        return 3;
    }
}
static int undo_close(lane_t *lanes)              /* (local fork) the stage open, done: what it changed is kept (lanes:
                                                   * UNDO_BUF, the caller's, so the stack holds one); a take still
                                                   * recording stays whole (its undo takes all of it). 0: it changed
                                                   * nothing and is gone */
{
    uh_key_t k;
    uh_reg_t r[3];
    if (!uh_open_key(&k))
        return 1;
    if (undo_take && rec_live()) {
        uh_keep_full();
        return 1;
    }
    return uh_close(r, undo_regs(k, r, lanes));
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
/* a write the open stage did not make (a take's, from the interrupt: seq.note_dirty) ends its preview: the stage stays
 * open and holds the write, and the next click or OCT starts from the pattern as it is (mv_put rebuilds from the
 * stage's image, which has none of it). Final review C1: a ROTATE click made during a take kept its stage open past
 * the take's end, and the next click rebuilt the pattern without what was recorded since */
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
        else {
            lane_t lanes[UNDO_BUF];
            (void)undo_close(lanes);
        }
    }
    mv_forget();
}
static uint8_t undo_join_next;               /* (local fork) the next stage opened joins the one open now */
static void undo_join(void)   /* (local fork) the next stage opened is joined to the one open (one undo takes both;
                               * a group is two stages at most) */
{
    undo_join_next = 1;
}
static void undo_run(int kind, int trk, int n, int pt, uint32_t ms)   /* before a change: the stage open goes on (the
                                                  * same, touched within ms), or a new one starts */
{
    uint32_t now = plat_ms();
    lane_t lanes[UNDO_BUF];
    uh_reg_t r[3];
    uh_key_t k;
    int join = undo_join_next, nr, below;
    if (undo_browse != BR_LOAD)                  /* (another edit: a browse ends) */
        undo_browse = 0;
    const int moved = smv.on;                    /* (steps moved: their stage is theirs alone) */
    if (moved)
        mv_stop();
    undo_join_next = 0;                          /* (merged into the open stage, or spent below) */
    if (!moved && uh_open_key(&k) && k.kind == kind && k.trk == trk && (kind == U_PAT || k.n == n) && k.pt == pt &&
        (now - undo_t < ms || (undo_rec_own && undo_rec_mod))) {   /* (ours, S22: a MOD take's knob, its own stage
                                                  * open: the take's whole, however long between its moves) */
        undo_t = now;
        undo_notes_only = 0;
        dirty_allow();
        return;
    }
    below = undo_close(lanes);                   /* (0: it changed nothing and is gone) */
    undo_take = 0;
    if (!undo_rec_own)                           /* (ours, S22) another edit's stage above a MOD take's: the take's
                                                  * next write opens a stage of its own (mod_knob) */
        undo_rec_mod = 0;
    k = (uh_key_t){(uint8_t)kind, (uint8_t)trk, (uint8_t)n, (uint8_t)pt};
    if (kind == U_PAT)                           /* n: the stage has the pattern's locks */
        k.n = !undo_notes_only && lanes_get(trk, pt, lanes + 1, UNDO_LANES) >= 0;
    undo_notes_only = 0;
    nr = undo_regs(k, r, lanes);
    if (join && below)                           /* (the stage below went: no group to join) */
        k.kind |= UH_JOIN;
    uh_open(k, r, nr);
    undo_t = now;
    dirty_allow();
}
static void undo_pat(int trk, int pt, uint32_t ms)
{
    if (is_seqt(trk))
        undo_run(U_PAT, trk, 0, pt, ms);
}
/* "-" (no pattern) said, with where the pattern is picked from the page shown: Steps' KNOB 1, Arrange's KNOB 4 (a
 * sound page's KNOB 1 is a sound's) */
static void say_nopat(void)
{
    say_no_bb(S_NO_PATTERN, ui.page == P_STEPS ? S_TURN_KNOB_1 : ui.page == P_ARRANGE ? S_TURN_KNOB_4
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
static void undo_sounds(int first, int n)         /* tracks first.. (n of them) before a change to their sound (a
                                                  * take's stage stays whole: undo_close keeps it, so one undo takes
                                                  * all of the take) */
{
    undo_run(U_SOUND, first, n, undo_kit_load || undo_browse == BR_LOAD, UNDO_RUN_MS);
}
static void undo_sound(int trk) { undo_sounds(trk, 1); }
/* (local fork) the stage the next undo takes is the take's own pattern: open, kept whole, or under undone stages
 * (an undo mid-take leaves it undone, and then nothing may join it) */
static int undo_newest_is_take(void)
{
    uh_key_t k;
    return uh_peek(0, &k) && k.kind == U_PAT && k.trk == undo_rec_trk && k.pt == undo_rec_pat;
}
/* (local fork) a stage for what a take writes besides its first pattern (a throw's pattern, the pattern a pick or a
 * scene change moved it to): joined to the take's when that is the newest stage, so one undo takes both; its own
 * level otherwise. take: the take goes on here (kept whole); 0: it does not (a throw's: it closes into a small
 * patch as soon as the throw is let go, so the take keeps its room) */
static void undo_take_more(int trk, int pt, int take)
{
    int theirs = undo_newest_is_take();
    if (take)
        undo_take = 0;                           /* (the pattern it leaves gets no more writes: it closes into a
                                                  * patch, not a whole copy) */
    else
        undo_notes_only = 1;                     /* (a throw's stage: its notes alone, 782 B not 2,534) */
    if (theirs)
        undo_join();
    undo_pat(trk, pt, UNDO_REC_MS);              /* lint_none: a take's own pattern, named by its caller */
    if (take)
        undo_take = 1;                           /* (the take goes on here: kept whole while it does) */
}
static void undo_shut(void)                      /* (local fork) a throw's stage, closed here: its notes alone (one
                                                  * region: no lanes buffer, so the input frame stays small), so it
                                                  * shrinks to its patch at once and the take keeps its room */
{
    uh_key_t k;
    uh_reg_t r[1];
    if (!uh_open_key(&k) || k.kind != U_PAT || !k.n || k.trk != AUX_PUNCH)
        return;
    undo_img_fill(k.trk, k.pt);
    r[0] = (uh_reg_t){proj_stage, UNDO_PAT, 0};
    uh_close(r, 1);
}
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
    undo_run(U_MOD, 0, lanes, pt, ms);
}
static void undo_handover(int from, int to)       /* before a clear of the scene playing, which hands over to scene to
                                                  * at once: U_ARR's key trk and pt, from + 1 and to + 1 (0: no
                                                  * handover), so its undo plays from again and its redo to (owner,
                                                  * 2026-12-05: the clear changed which scene plays) */
{
    undo_run(U_ARR, from + 1, 0, to + 1, UNDO_RUN_MS);
}
static void undo_xl(int first, int n, int mode)   /* (local fork) before the lanes a sound change clears (undo_join
                                                  * first: one undo takes both): a sound taking the tracks' (a lock or
                                                  * a pool; across kinds, its Euclid too) or a track leaving the random
                                                  * player's (UXL_POOL) */
{
    undo_run(U_XL, first, n, mode, UNDO_RUN_MS);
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
                                                  * this change (a take recording stays open: no scene bytes in it) */
{
    lane_t lanes[UNDO_BUF];
    if (smv.on)
        mv_stop();
    ui.in.held_pg = 0;
    (void)undo_close(lanes);
    dirty_allow();
}
static void weave_apply(int t);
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
static int undo_one(int redo, lane_t *lanes, char *t)   /* 1: it needed pages that are not free, and changed nothing */
{
    char b[24];
    uh_reg_t r[3];
    uh_key_t k;
    scene_t live;
    uint32_t used_was = 0;                       /* (the scenes that exist, before the undo or redo: a redo of a
                                                  * key's scene plays it) */
    int nr, cn;
    if (!uh_peek(redo, &k))
        return 0;
    b[0] = 0;
    live = pats.scene[cur_scene()];
    for (int i = 0; i < NSCENE; i++)
        used_was |= (uint32_t)pats.scene[i].used << i;
    nr = undo_regs(k, r, lanes);                 /* (the lanes live first: a swap stage takes them) */
    cn = ((k.kind == U_PAT || k.kind == U_MOD) && k.n) || k.kind == U_XL ? *UNDO_CNT(lanes) : 0;
    uh_apply(redo, r, nr);
    if (k.kind == U_PAT && !undo_img_fits(k.trk, k.pt)) {   /* (ours, S1) the stage applied to the image needs more
                                                  * pages than the pool has: applied back the other way, so its bytes and
                                                  * the cursor are as they were */
        uh_apply(!redo, r, nr);
        return 1;
    }
    switch (k.kind) {
    case U_PAT: {
        int nl = *UNDO_CNT(lanes);
        undo_img_put(k.trk, k.pt);
        if (k.n && cn <= UNDO_LANES && nl <= UNDO_LANES)   /* (more than UNDO_LANES now: the locks left as they are) */
            lanes_set(k.trk, k.pt, lanes + 1, nl);
        trk_pat(b, k.trk, k.pt);
        break;
    }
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
            s_cat(bpe_cat(s_cat(b, TRACK_NAME[k.trk]), S_TO_2), TRACK_NAME[k.trk + k.n - 1]);
        else
            bpe_cat(s_cat(b, TRACK_NAME[k.trk]), S_SOUND_3);
        break;
    case U_MASTER:
        engine_master_all();
        bpe_cat(b, S_MASTER);
        break;
    case U_XL: {                                 /* the lanes the sound change cleared: cleared first, so a redo is
                                                  * exact too (it only re-adds); (ours, S23) a MOD lane only as
                                                  * xl_room says: never one the change kept */
        int nx = *UNDO_CNT(lanes);
        if (cn <= UNDO_LANES && nx <= UNDO_LANES) {
            int room = xl_room(k);               /* (the pool as the image read it before it was applied) */
            for (int q = 0; q < NLANE; q++) {
                const lane_t *l = &pats.lane[q];
                if (!xl_in(l, k.trk, k.n, k.pt))
                    continue;
                if (!lane_is_mod(l) || (room-- > 0 && redo && !xl_mod_in(lanes + 1, nx, l)))
                    lclear(q);
            }
            for (int i = 0; i < nx; i++) {
                const lane_t *l = lanes + 1 + i;
                int q;
                if (lane_is_mod(l) && mod_lane_find(pats.lane, lane_mod_pat(l), lane_mod_tgt(l), l->param) >= 0)
                    continue;                    /* (a MOD lane the change kept: as it is) */
                q = lane_alloc_at(pats.lane, l->gen, l->trk, l->pat, l->param, lane_page(l) * PAGE_STEPS);
                if (q >= 0)
                    memcpy(pats.lane[q].val, l->val, PAGE_STEPS);
            }
        }
        bpe_cat(s_cat(b, TRACK_NAME[k.trk]), S_LOCKS_2);
        break;
    }
    case U_MOD: {                                /* (ours, S22) the lanes through lane_alloc / lane_clear (lane_epoch),
                                                  * and the engine plans them again from where the pattern is */
        int nl = *UNDO_CNT(lanes);
        if (k.n && cn <= UNDO_LANES && nl <= UNDO_LANES)
            mod_lanes_set(k.pt, lanes + 1, nl);
        seq.mod_edit = 1;
        num_s((uint32_t)k.pt % NPATT + 1u, bpe_cat(b, S_MOD_P_2));
        break;
    }
    default: {
        int cur = cur_scene(), was = (int)(used_was >> cur & 1u), to = cur;
        scene_t *c = &pats.scene[cur];
        if (k.n == UARR_METER) {                 /* (ours) the time signature: the stage applied to its image alone
                                                  * (undo_regs), the lengths written back exactly, then the song with
                                                  * its meter byte last -- the list's order: the sequencer's latch
                                                  * (seq.c meter_latch, in the audio interrupt on this core: a compiler
                                                  * barrier orders the stores for it) reads the lengths. No scene bytes
                                                  * in the stage, nothing for the scene to follow */
            const uint8_t *im = UNDO_CNT(lanes), *sg = im + sizeof(lens_t);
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
            bpe_cat(b, S_TIME_SIGNATURE);
            break;
        }
        if (k.trk) {                             /* a clear's handover: the scene it left plays again, at once (the
                                                  * redo: the one it handed over to) */
            to = (redo ? k.pt : k.trk) - 1;
            if (to < NSCENE && pats.scene[to].used) {
                engine_scene(to, SCENE_NOW);
                proj.scene = (uint8_t)to;
            } else
                to = cur;
        } else if (was && !c->used) {            /* a scene the change made is gone with it: the one it was made
                                                  * over plays again, as a cleared scene's key hands over */
            to = -1;
            if (ui.scene_from < NSCENE && ui.scene_from != cur && pats.scene[ui.scene_from].used)
                to = ui.scene_from;              /* (the scene it was made from) */
            for (int d = 1; d < NSCENE && to < 0; d++)
                if (cur - d >= 0 && pats.scene[cur - d].used)
                    to = cur - d;
                else if (cur + d < NSCENE && pats.scene[cur + d].used)
                    to = cur + d;
            if (to >= 0) {
                engine_scene(to, SCENE_NOW);
                proj.scene = (uint8_t)to;
            } else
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
                engine_scene(n, playing() ? SCENE_AT[scene_at()] : SCENE_NOW);
                proj.scene = (uint8_t)n;
            }
        }
        if (ui.name_slot > pats.song.len)
            ui.name_slot = pats.song.len;
        bpe_cat(b, k.n == UARR_COND ? S_COND_KEY : S_SONG_AND_SCENES);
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
    lane_t lanes[UNDO_BUF];
    uh_reg_t r[3];
    uh_key_t k;
    char t[24];
    const int was = undo_browse;
    if (!(was & BR_TURN))
        return;
    undo_browse = BR_LOAD;
    if (was & BR_TOP && uh_peek(0, &k)) {
        const int locks = uh_joined(0);
        uh_apply(0, r, undo_regs(k, r, lanes));
        if (locks)
            undo_one(0, lanes, t);
    }
}
static void do_undo(int redo)
{
    char t[24];
    lane_t lanes[UNDO_BUF];
    uh_key_t k;
    if (smv.on && !redo)
        smv.d = 0;                               /* (the open preview undone: its steps are back where this stage began) */
    else
        smv.set = 0;                             /* (another stage undone or redone: the next move starts from the steps
                                                  * shown, its keys kept) */
    mv_stop();                               /* (an open move/paste preview's stage is this undo's, closed here) */
    if (!smv.keys)
        mv_forget();                             /* (no original key down: the gesture, a paste's too, is over) */
    (void)undo_close(lanes);
    if (!uh_peek(redo, &k)) {
        say_no_bs(redo ? S_NOTHING_TO_REDO : S_NOTHING_TO_UNDO, 0);
        return;
    }
    t[0] = 0;
    {
        int more, done = 0, no = 0;
        do {                                     /* undoing: the upper stage first, then the one it is joined to; redoing:
                                                  * the lower first, then any joined to it */
            more = redo ? 0 : uh_joined(0);
            no = undo_one(redo, lanes, t);
            done += !no;
            if (redo)
                more = uh_joined(1);
        } while (more && !no);
        if (no) {                                /* (ours, S1) NO ROOM: a joined pair changes both or neither, so the
                                                  * stage already applied is taken back */
            char u[24];
            if (done)
                undo_one(!redo, lanes, u);
            say_no_bb(S_NO_ROOM, S_THE_PATTERNS_ARE_FULL);
            return;
        }
    }
    undo_t = 0;                                  /* (no edit goes on with it) */
    undo_rec_mod = 0;                            /* (ours, S22) a MOD take's next move opens a stage of its own */
    undo_browse = 0;
    dirty_allow();
    mark_dirty();
    say_bs(redo ? S_REDO : S_UNDO, t);
}
