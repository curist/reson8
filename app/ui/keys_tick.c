/* SPDX-License-Identifier: MPL-2.0 */
/* The input's keys_tick.c: the played keys on time, from the 1 kHz tick; a key up. A part of ui.c, which says the order. */

/* ---- the keys on time (LOOM e8292bc): the 1 kHz tick (app_tick, the timer interrupt, nested in the render) reads the
 * keys and plays a key's note the moment it goes down, so a heavy frame or a late render never delays the keys' sound
 * or where live recording puts them (seq_key, in the render, takes the note as it drains it). The main loop says each
 * pass what each key would play (tk_predict: key_plays); it reads the keys as the tick saw them (tk_keys), so it
 * finds each press already played (tk_take) and does the rest (the chord, the display, the reader, step record). A
 * press it routes elsewhere after all has its note taken back (tk_settle; the host fails a scenario that does: tk_miss).
 * Step record while stopped, the brain, WEAVE and the throws stay the main loop's */
#define TK_PACK(t, n) ((uint16_t)(((unsigned)(t) << 8 | (unsigned)(n)) + 1u))
static volatile uint8_t tk_trk;             /* (main loop -> tick) the track the keys play now */
static volatile uint8_t tk_note[NKEYS];     /* (main loop -> tick) what each key's press plays on it, + 1; 0 none (so
                                             * the zeroed .bss is "none" until the first tk_predict: the splash) */
static volatile uint16_t tk_on[NKEYS];      /* (tick -> main loop) what the tick played at the key's last press; 0 none */
static volatile uint32_t tk_keys;           /* (tick -> main loop) the keys down, as the tick last read them */
static uint32_t tk_mine;                    /* (main loop) the keys held whose note the tick plays (KM_PLAY's) */
#ifdef PLAT_HOST
static uint32_t tk_miss, tk_fast;           /* presses the tick played wrongly / played at once (host.c) */
static uint8_t tk_frozen;                   /* (host.c tkfreeze: tk_predict does nothing, so a prediction goes stale) */
#endif
static int key_plays(int k, int *tr, int *nt);
void app_tick(void)
{
    uint32_t now = plat_keys(), ch = now ^ tk_keys;
    for (int k = 0; ch; k++, ch >>= 1) {
        uint16_t r;
        if (!(ch & 1u))
            continue;
        if (now >> k & 1u) {                     /* down: its note now, if it plays one */
            uint8_t t = tk_trk, n = tk_note[k];
            r = n ? TK_PACK(t, n - 1u) : 0;
            tk_on[k] = r;
            if (r)
                engine_key(t, n - 1u, 1, 127);
        } else if ((r = tk_on[k]) != 0)          /* up: what it played, off (on the track it played on) */
            engine_key((r - 1u) >> 8, (r - 1u) & 0xFFu, 0, 0);
    }
    tk_keys = now;                               /* (last: the main loop never sees a press the tick has not) */
}
/* keyboard_down's own note: the tick's, if it played exactly this one (the main loop then sends nothing). The read and
 * the bit under the lock: a re-press by the tick in between would otherwise be taken for this press */
static int tk_take(int k, int trk, int note)
{
    uint32_t f;
    int mine;
    if ((unsigned)trk > 255u || (unsigned)note > 254u)   /* (past TK_PACK's range, tk_predict's: nothing matches) */
        return 0;
    f = plat_lock();
    mine = tk_on[k] == TK_PACK(trk, note);
    if (mine)
        tk_mine |= 1u << k;
    plat_unlock(f);
#ifdef PLAT_HOST
    tk_fast += (uint32_t)mine;
#endif
    return mine;
}
/* after key_down: a note the tick played that the press did not turn out to play, taken back (under the lock: the
 * key's release may come in between). If the key is already up, the tick has sent its off: only forget it (a second
 * off could end another voice of the note, and a take would record it) */
static void tk_settle(int k)
{
    uint32_t f = plat_lock();
    uint16_t r = tk_on[k];
    if (r && !(tk_mine >> k & 1u)) {
        tk_on[k] = 0;                            /* (its release then sends nothing) */
        if (tk_keys >> k & 1u) {
            engine_key((r - 1u) >> 8, (r - 1u) & 0xFFu, 0, 0);
#ifdef PLAT_HOST
            tk_miss++;
#endif
        }
    }
    plat_unlock(f);
}
/* app_panic (a restore, a resource write, an update: the platform's own screens run, the main loop reads no keys): no
 * key plays until the next tk_predict, which only ui_frame / ui_input_only make, after app_ui_init */
void ui_keys_quiet(void)
{
    uint32_t f = plat_lock();
    for (int k = 0; k < NKEYS; k++)
        tk_note[k] = 0;
    plat_unlock(f);
}
/* every key's prediction, for the tick (the main loop, after its input): one track, a note a key, written together */
static void tk_predict(void)
{
    uint8_t n[NKEYS], t = 0;
#ifdef PLAT_HOST
    if (tk_frozen)
        return;
#endif
    for (int k = 0; k < NKEYS; k++) {
        int tr, nt;
        n[k] = 0;
        if (key_plays(k, &tr, &nt) && nt >= 0 && nt < 255) {
            n[k] = (uint8_t)(nt + 1);
            t = (uint8_t)tr;
        }
    }
    uint32_t f = plat_lock();
    tk_trk = t;
    for (int k = 0; k < NKEYS; k++)
        tk_note[k] = n[k];
    plat_unlock(f);
}
/* what key_down(k) would play now: 1, the track and the note, when the press reaches keyboard_down's own note
 * (KM_PLAY). key_down's order and conditions, then keyboard_down's, nothing else (no side effects): the tick plays it at
 * once (app_tick). Keep in step with both: every host scenario fails on a press predicted wrongly (tk_miss) */
static int key_plays(int k, int *tr, int *nt)
{
    int trk = sel_trk(), w = ordinal(WHITE_K, 16, k), b = ordinal(BLACK_K, 11, k), p = ui.page;
    if (ui.ask || (ui.btn & (1u << B_SAVE | 1u << B_GLO)))   /* (GLO held: Mix's mutes, silent) */
        return 0;
    if (sel_key(k))                              /* the steps' own list or a latched lock / trick editor: it changes
                                                  * the selection, and plays nothing */
        return 0;
    if (band_idle_key(w))
        return 0;
    if (!lst.open) {
        if (home_held())
            return 0;
        if (p == P_GLFO && ((w >= 0 && w < NDRUM + 1) || (b >= 0 && b < NTRK)))
            return 0;
        if (p == P_ARRANGE || p == P_SONG || p == P_MOD || p == P_WEAVE || p == P_THROWS)
            return 0;
        if (steps_page(p) && trk == AUX_WEAVE)
            return 0;
        if (steps_page(p) && is_seqt(trk) && free_keys()) {
            /* (free play: keyboard_down's) */
        } else if (steps_page(p)) {
            if (!is_seqt(trk) || (p == P_STEPS && ui.in.ed == ED_CHORD && !is_drum(trk)) ||
                !((ui.btn >> B_SEQ & 1u) || recording()) || pat_none(trk))   /* ("-": key_down's NO PATTERN) */
                return 0;
            if (b >= 0 && is_drum(trk) && (ui.btn >> B_SEQ & 1u) && !ui.in.held && !recording())
                return 0;                        /* (a kit, SEQ held: a black key picks its sound, silent: key_down) */
        } else if (p == P_MIX) {
            if (b >= 0 || mix_kit_hold() >= 0)   /* (a kit's black key held: the white keys mute its keys) */
                return 0;
        } else if (p < P_MASTER) {
            if (trk == AUX_BRAIN && (p == P_PLAY || p == P_SUB))
                return 0;
            if (w >= 0 && kit_step_keys())
                return 0;
            if (w >= 0 && kit_none_page() && ((ui.btn >> B_SEQ & 1u) || recording()))
                return 0;                        /* ("-": key_down's NO PATTERN) */
        }
    }
    /* keyboard_down */
    if (trk == AUX_BRAIN || trk == AUX_WEAVE || trk == AUX_PUNCH)
        return 0;
    if (ui.rec_armed && !playing())              /* (step record: the main loop's) */
        return 0;
    if (is_aux(trk))
        trk = inst_trk();
    if (b >= 0 && is_drum(trk) && (ui.btn >> B_SEQ & 1u) && !rec_live() && !steps_page(ui.page))
        return 0;                                /* (a kit's page, SEQ held: a black key picks, silent: keyboard_down) */
    *tr = trk;
    *nt = is_drum(trk) ? key_sound(k) : key_note(k);
    return 1;
}
#define STEP_TAP_MS 700u                         /* a step's key let go sooner: a tap (toggles the step) */
static __attribute__((noinline)) void key_up(int k)
{
    int trk = sel_trk(), m = ui.kmode[k];
    ui.kmode[k] = KM_NONE;
    switch (m) {
    case KM_MUTE: {                               /* a kit track's black key on Arrange: its mute, if no sound was */
        int b = ui.knote[k] & 0x7F;
        if (!(ui.knote[k] & 0x80) && b < NSEQT && is_drum(b)) {
            set_mute(b, !(seq.mute >> b & 1u));
            say_bs(seq.mute >> b & 1u ? S_MUTED : S_UNMUTED, TRACK_NAME[b]);
        }
        break;
    }
    case KM_PLAY:
        if (tk_mine >> k & 1u)                   /* (the tick sent its off at the release: app_tick) */
            tk_mine &= ~(1u << k);
        else
            engine_key(is_aux(trk) ? inst_trk() : trk, ui.knote[k], 0, 0);
        chord_del(ui.knote[k]);
        if (ui.rec_armed && !playing())
            step_rec_key_up();
        break;
    case KM_STEPCHORD:
        engine_key(trk, ui.knote[k], 0, 0);
        if (!ui.in.chord_pool)
            step_chord_key_up();
        break;
    case KM_STEPNOTE:                            /* (a chord this key counted is over: its note lets go alone) */
        engine_key(trk, ui.knote[k], 0, 0);
        break;
    case KM_STEPSEL: {                           /* a step key of the steps' own list or a latched editor: its bit down,
                                                  * nothing written */
        int w = ordinal(WHITE_K, 16, k);
        if (w < 0)
            break;
        if (mv_key_release(w))
            break;
        if (smv.on && !smv.rot && !smv.keys) {   /* (PASTE STEP's preview ended by the release: no tap writes) */
            step_let_go(w);
            if (!ui.in.held)
                mv_end();
            break;
        }
        step_let_go(w);
        break;
    }
    case KM_STEP: {
        int w = ordinal(WHITE_K, 16, k);
        if (w < 0)
            break;
        if (mv_key_release(w))              /* (a moved step's original key: nothing toggles) */
            break;
        if (smv.on && !smv.rot && !smv.keys) {   /* (PASTE STEP's preview: the release ends it, toggles nothing) */
            ui.in.step_arm &= (uint16_t)~(1u << w);
            ui.in.held &= (uint16_t)~(1u << w);
            if (!ui.in.held) {
                lst.open = 0;
                ui.in.held_pg = 0;
                step_last_go();
                mv_end();
            } else
                for (int i = 0; i < 16; i++)
                    if (ui.in.held >> i & 1u) {
                        ui.in.held_first = (uint8_t)i;
                        break;
                    }
            ui.touched = -1;
            break;
        }
        if ((lst.open && lst.step) || ui.in.ed) {   /* the steps' own list or a latched lock / trick editor: the release
                                                  * writes nothing; the list and the editor stay */
            step_let_go(w);
            break;
        }
        if (ui.page == P_MOD) {                  /* the MOD page's step let go: a tap a value, or none */
            if (!ui.in.held_used && !ui.in.held_multi && plat_ms() - ui.key_t[k] < STEP_TAP_MS)
                mod_step_tap(w);
            ui.in.held &= (uint16_t)~(1u << w);
            for (int i = 0; ui.in.held && i < 16; i++)
                if (ui.in.held >> i & 1u) {
                    ui.in.held_first = (uint8_t)i;
                    break;
                }
            ui.touched = -1;
            break;
        }
        if (sel_trk() == AUX_WEAVE) {            /* WEAVE's step let go: a tap adds or clears */
            wvpat_t *wp = &pats.weave[pats.scene[cur_scene()].weave % NPATT];
            int s = ui.in.bar % NBAR * 16 + w;
            if (s == ui.wv_step && !ui.in.held_used && plat_ms() - ui.key_t[k] < STEP_TAP_MS) {
                wv_step_t *st = &wp->st[s];
                uint32_t m;
                undo_arr();
                m = wv_mask(st) ? 0u : (ui.wv_last ? ui.wv_last : 1u);
                st->m1 = (uint8_t)(m >> 8);
                st->m0 = (uint8_t)m;
                st->len = m ? 4 : 0;
                mark_dirty();
            }
            if (s == ui.wv_step)
                ui.wv_step = 0xFF;
            break;
        }
        if (ui.in.len_key && (ui.in.held >> (ui.in.len_key - 1) & 1u) && (w == ui.in.len_key - 1 || w == ui.in.held_first)) {
            if (!ui.in.held_used)                   /* a later step let go (or the first) with nothing edited: the
                                                  * first's length to it; else both were edited, as a pair */
                step_length_to(ui.in.len_key - 1);
            ui.in.held_used = 1;
            ui.in.len_key = 0;
        }
        if (!ui.in.held_used && !ui.in.held_multi && plat_ms() - ui.key_t[k] < STEP_TAP_MS && !tap_copy_at(w))
            step_toggle(w);                      /* a tap: pasted, refused, or the step's own (a hold was copied while
                                                  * it was still down, holds(): its release only lets go) */
        ui.in.step_arm &= (uint16_t)~(1u << w);
        ui.in.held &= (uint16_t)~(1u << w);
        if (!ui.in.held) {                          /* the last key of a plain hold */
            lst.open = 0;                           /* (a page's own list, opened over this hold: let go, and it goes) */
            ui.in.held_pg = 0;
            step_last_go();
        } else
            for (int i = 0; i < 16; i++)
                if (ui.in.held >> i & 1u) {
                    ui.in.held_first = (uint8_t)i;
                    break;
                }
        ui.touched = -1;
        break;
    }
    case KM_WEAVE:
        weave_key(k, 0);
        break;
    case KM_PUNCH:
        punch_key(k, 0);
        if (ui.rec_armed && !playing() && trk == AUX_PUNCH && !home_held() && k != PXB_KEY)
            step_rec_key_up();
        break;
    case KM_BRAIN:
        engine_brain_key(ui.knote[k], 0);
        chord_del(ui.knote[k]);
        if (ui.rec_armed && !playing())
            step_rec_key_up();
        break;
    case KM_SOUND:
        engine_key(trk, ui.knote[k], 0, 0);
        break;
    case KM_SOLO: {                               /* Mix: a track's black key (the mixer's: audio): a press mutes it,
                                                  * or ends a solo (HOME + black key solos: mix_key) */
        int b = ui.knote[k];
        if (b >= NTRK)                            /* (FX I and II, or a kit's keys were muted while it was held) */
            break;
        if (ui.solo) {
            solo_end();
            say_bs(S_SOLO_OFF, 0);
        } else {                                  /* (muted, or on again from muted or wet only) */
            mix_put(b, proj.mixm[b] == MIX_ON ? MIX_MUTE : MIX_ON);
            mix_say(b);
        }
        break;
    }
    default:
        break;
    }
}
