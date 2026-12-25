/* SPDX-License-Identifier: MPL-2.0 */
/* The input's lights.c: the lights. A part of ui.c, which says the order. */

/* ------------------------------------------------------------- lights --- */
/* a kit with some of its sounds muted, not all (off: their bits): its black key flashes, dark a third of the time */
static int part_dark(int t, int off)
{
    const int all = (1 << NDRUM) - 1;
    return is_drum(t) && (off & all) && (off & all) != all && plat_ms() % 600u >= 400u;
}
#define BLACK_MASK 0x0252A52Au                   /* bits of BLACK_K[0..10] */
/* a kit's black key held on Arrange, Mix or with GLO: its sounds on white keys 1-11, lit unless off (muted), dark for
 * a moment as each plays (#88: on the white keys a glow and a flash look alike) */
static uint32_t kit_held_keys(uint32_t off)
{
    uint32_t m = 0;
    for (int i = 0; i < NDRUM; i++)
        if (!(off >> i & 1u) && !(playing() && pad_hit(i)))
            m |= 1u << WHITE_K[i];
    return m;
}
/* the selected track's buttons whose pages hold something (tracks 1-8: SEQ steps, a player or weave, an LFO,
 * an Insert 1 or Insert 2 effect or sends), shown at the quarter level when CONTENT LED is on */
static uint32_t trk_btn_content(int t)
{
    const uint8_t *p = proj.trk[t].par;
    uint32_t m = 0;
    if (!pat_none(t) && arrange_has_steps(tpat(t)))
        m |= 1u << B_SEQ;
    if (wv_from(t) || (!is_drum(t) && p[TP_PLAYER] % NPL != PL_OFF))
        m |= 1u << B_ARP;
    if (p[TP_LTYPE] % NLT != LT_OFF)
        m |= 1u << B_LFO;
    if (!is_midi(t)) {
        int has = (p[TP_CTYPE] > EF_OFF && p[TP_CTYPE] < NEF) || (p[TP_I2EF] > EF_OFF && p[TP_I2EF] < NEF);
        if (!has && is_drum(t)) {
            for (int k = 0; k < NDRUM; k++)
                if (p[TP_DRUM(k, DP_SEND1)] || p[TP_DRUM(k, DP_SEND2)]) {
                    has = 1;
                    break;
                }
        } else if (!has)
            has = p[TP_SEND1] || p[TP_SEND2];
        if (has)
            m |= 1u << B_FX;
    }
    return m;
}
static void leds(void)
{
    uint32_t b = 0, k = 0, dim = 0, mid = 0, i;
    int trk = sel_trk(), rec = recording(), mixk = ui.page == P_MIX;
    const int kh = ui.page == P_ARRANGE ? kit_mute_hold() : -1;
    const int mkh = mixk ? mix_kit_hold() : -1, gkh = mix_kit_hold();   /* (gkh: Mix's, or GLO held elsewhere) */
    eng_hit_trk = (int8_t)(kh >= 0 ? ui.knote[kh] & 0x7F : gkh >= 0 ? ui.knote[gkh] & 0x7F : proj.trk_sel);
    if (playing())
        b |= 1u << B_PLAY;
    if (rec)
        b |= 1u << B_REC;
    if (ui.dirty)
        b |= 1u << B_SAVE;
    b |= 1u << PAGE_BTN[page_group(ui.page)].btn;   /* (by the group: FX I and FX II light GLO) */
    if (ui.freeplay && (plat_ms() / 250u & 1u))
        b &= ~(1u << B_SEQ);                     /* free play: SEQ blinks */
    if (proj.lights) {
        if ((steps_page(ui.page) || kit_step_keys() || kit_none_page()) && is_seqt(trk)) {   /* (a kit's sound pages: its
                                                  * steps too; on "-" (R12) the black keys' glow only: no steps there) */
            const tpat_t *tp = tpat(trk);
            const int ph = shown_pos(trk), slen = shown_len(trk);   /* (the step the screen draws: a drum's own) */
            const int nosteps = kit_none_page();
            for (i = 0; !nosteps && i < 16; i++) {
                int s = ui.in.bar * 16 + (int)i;
                if ((steps_page(ui.page) ? step_on(pst(tp, s), trk) : kit_has(pst(tp, s), ui.in.dsound + 1)) && s < slen)
                    mid |= 1u << WHITE_K[i];         /* (the steps with notes: the mid level, brighter than the glow; a
                                                      * kit's sound pages: the steps of the key shown) */
                if (playing() && s == ph)
                    k |= 1u << WHITE_K[i];
            }
            for (i = 0; !nosteps && i < 16; i++)   /* the steps an editor owns: lit as the held keys are */
                if (ed_steps() >> i & 1u)
                    k |= 1u << WHITE_K[i];
            for (i = 0; is_drum(trk) && i < NDRUM; i++) {   /* a kit's keys: the glow, dark when muted; a flash as each
                                                      * plays; the one shown lit, dark for its flash */
                const int slot = kit_slot(trk), hit = playing() && pad_hit((int)i);
                if (i == ui.in.dsound % NDRUM ? !hit : hit)
                    k |= 1u << BLACK_K[i];
                else if (!hit && !(slot >= 0 && slot < NKITM && seq.kmute[slot] >> i & 1u) && !(mix_keys(trk) >> i & 1))
                    dim |= 1u << BLACK_K[i];
            }
            k |= ui.keys;
        } else if (ui.page == P_MOD) {           /* the MOD page: the steps the lane picked has a value on, the playhead */
            const int l = mod_lane_now(), pt = mod_pat_now(), len = md_len(&pats.mod[pt]);
            for (i = 0; i < 16; i++) {
                int st = ui.in.bar * 16 + (int)i;
                if (l >= 0 && st < len && mval(l, st) != LOCK_NONE)
                    mid |= 1u << WHITE_K[i];
                if (playing() && seq.mod_pat == pt && st == seq.mod_pos)
                    k |= 1u << WHITE_K[i];
            }
            k |= ui.keys;
        } else if (ui.page == P_GLFO) {          /* the shared LFO: the tracks it moves, the kit sound (12: all) */
            int ks = proj.trk[AUX_BRAIN].par[TP_P1], kit = 0;   /* (the tracks and, with a kit among those it moves, its
                                                  * sounds to choose: the glow) */
            for (i = 0; i < NTRK; i++)
                if (glfo_route() >> i & 1u) {
                    k |= 1u << BLACK_K[i];
                    kit |= is_drum((int)i);
                } else
                    dim |= 1u << BLACK_K[i];
            for (i = 0; kit && i <= NDRUM; i++)
                if ((int)i == (ks >= 1 && ks <= NDRUM ? ks - 1 : NDRUM))
                    k |= 1u << WHITE_K[i];
                else
                    dim |= 1u << WHITE_K[i];
            k |= ui.keys;
        } else if (kh >= 0) {                    /* a kit's black key held on Arrange: its sounds in the scene */
            const int ks = kit_slot(ui.knote[kh] & 0x7F);
            k |= kit_held_keys(ks < 0 ? 0u : seq.kmute[ks]);
            k |= 1u << kh;
        } else if (ui.page == P_ARRANGE) {       /* the page of scenes on the white keys (scene_pg) */
            int f = ui.scene_pg * 16;
            for (i = 0; i < 16; i++)
                if (pats.scene[f + i].used)
                    dim |= 1u << WHITE_K[i];
            if (cur_scene() / 16 == ui.scene_pg)
                k |= 1u << WHITE_K[cur_scene() % 16];
            if (playing() && seq.cue < NSCENE && seq.cue / 16 == ui.scene_pg && seq.cue != cur_scene() &&
                (seq.step_tick & 3u) < 2u)
                k |= 1u << WHITE_K[seq.cue % 16];        /* the scene cued blinks on the beat */
            for (i = 0; i <= MOD_BIT; i++)           /* a track's black key: off muted, full the selected, mid the rest
                                                      * (11: the MOD track); a kit with some sounds muted flashes */
                if (i < NTRK && kit_slot((int)i) >= 0 && part_dark((int)i, seq.kmute[kit_slot((int)i)]))
                    continue;
                else if (!(seq.mute >> i & 1u)) {
                    if (i == MOD_BIT ? mod_sel() : (int)i == trk && !mod_sel())
                        k |= 1u << BLACK_K[i];
                    else
                        mid |= 1u << BLACK_K[i];
                }
        } else if (mkh >= 0) {                   /* a kit's black key held on Mix: its keys heard */
            k |= kit_held_keys((uint32_t)mix_keys(ui.knote[mkh] & 0x7F)) | 1u << mkh;
        } else if (mixk) {
            k |= ui.keys;                         /* (white keys: play, same as every other page; the black ones below) */
        } else {
            if (ui.page >= P_PLAYERS && ui.page <= P_PLAYERS3 && trk < NTRK && !is_drum(trk))
                for (i = 0; i < 27; i++) {       /* Players: the notes the track holds, a key down that is none of them
                                                  * the glow (as its keyboard; LOOM 2b0f32c3) */
                    if (pl_on(KEY_BASE + ui.oct * 12 + (int)i))
                        k |= 1u << i;
                    else if (ui.keys >> i & 1u)
                        dim |= 1u << i;
                }
            else
                k |= ui.keys;
            if (trk == AUX_BRAIN) {               /* the conductor: the key its degree stands for (pressing it sets
                                                  * this degree), the same note in other octaves at the mid level */
                int r = seq_brain_root(&seq);
                for (i = 0; i < 27; i++) {
                    int d = key_note((int)i) - r;
                    if (!d)
                        k |= 1u << i;
                    else if (d % 12 == 0)
                        mid |= 1u << i;
                }
                if (ui.page == P_PLAY || ui.page == P_SUB) {   /* its black keys choose tracks: those that follow it, or
                                                  * the one it follows, lit; the others that can, the glow */
                    for (i = 0; i < 11; i++)
                        k &= ~(1u << BLACK_K[i]), mid &= ~(1u << BLACK_K[i]);
                    for (i = 0; i < NTRK; i++)
                        if (ui.page == P_PLAY ? (int)(seq.brain_route >> i & 1u) : proj.trk[AUX_BRAIN].par[TP_E1] == i + 1u)
                            k |= 1u << BLACK_K[i];
                        else if (!is_drum((int)i) && !is_midi((int)i))
                            dim |= 1u << BLACK_K[i];
                    k |= ui.keys;
                }
            }
        }
        if (sel_trk() == AUX_WEAVE && !steps_page(ui.page) && ui.page != P_WEAVE) {   /* its tracks' keys, the glow; lit
                                                  * weaving */
            for (i = 0; i < NSEQT; i++)
                if ((seq.wv_live | seq.wv_rec) >> i & 1u)
                    k |= 1u << WHITE_K[i];
                else
                    dim |= 1u << WHITE_K[i];
        }
        if (ui.page == P_WEAVE) {                /* ARP's Weave: the tracks and the patterns to weave in, the one woven lit */
            for (i = 0; i < 11; i++)
                k &= ~(1u << BLACK_K[i]), mid &= ~(1u << BLACK_K[i]);
            for (i = 0; i < 16; i++)
                k &= ~(1u << WHITE_K[i]), mid &= ~(1u << WHITE_K[i]);
            for (i = 0; i < NSEQT; i++)
                if (wv_from(trk) == (int)i + 1)
                    k |= 1u << BLACK_K[i];
                else
                    dim |= 1u << BLACK_K[i];
            for (i = 0; i < NPATT; i++)
                if (wv_from(trk) && wv_pat(trk) == (int)i)
                    k |= 1u << WHITE_K[i];
                else
                    dim |= 1u << WHITE_K[i];
            k |= ui.keys;
        }
        if (glo_mutes() && plat_ms() - ui.btn_t[B_GLO] >= 250u) {   /* GLO held (not a tap): the mixer's mutes */
            k &= ~BLACK_MASK;
            mid &= ~BLACK_MASK;
            dim &= ~BLACK_MASK;
            mixk = 1;
            if (gkh >= 0) {                      /* a kit's held: its keys heard */
                for (i = 0; i < 16; i++)
                    k &= ~(1u << WHITE_K[i]), mid &= ~(1u << WHITE_K[i]), dim &= ~(1u << WHITE_K[i]);
                k |= kit_held_keys((uint32_t)mix_keys(ui.knote[gkh] & 0x7F));
            }
        }
        if (mixk && mkh < 0) {                   /* Mix's black keys: T1-T8 off muted at the mixer (or out of a solo),
                                                  * dim wet only, full the selected, mid the rest; on Mix FX I and FX II
                                                  * too; a kit with some of its keys muted flashes */
            static const uint8_t MT[10] = {0, 1, 2, 3, 4, 5, 6, 7, AUX_FX1, AUX_FX2};
            for (i = 0; i < (ui.page == P_MIX ? 10u : NTRK); i++) {
                const int st = MT[i] >= NTRK ? MIX_ON : eng_amix[MT[i]];   /* (as mix_send gave the engine) */
                if (MT[i] < NTRK && st != MIX_MUTE && part_dark(MT[i], mix_keys(MT[i])))
                    continue;
                if (st == MIX_WET)
                    dim |= 1u << BLACK_K[i];
                else if (st == MIX_ON && MT[i] == trk)
                    k |= 1u << BLACK_K[i];
                else if (st == MIX_ON)
                    mid |= 1u << BLACK_K[i];
            }
        }
        if (!glo_mutes() && (ui.page == P_THROWS || sel_trk() == AUX_PUNCH)) {   /* the throws in effect */
            for (i = 0; i < 24; i++) {
                int fx = punch_of_key((int)i);
                if (fx >= 0 && (fx < PX_MEL ? (eng_punch_drum >> fx & 1u) : (eng_punch_mel >> (fx - PX_MEL) & 1u)))
                    k |= 1u << i;
                else if (fx >= 0 && !steps_page(ui.page))   /* (a key that throws: the glow) */
                    dim |= 1u << i;
            }
            if (!steps_page(ui.page)) {          /* (the top key: both groups; lit while held, blinking while tapped on;
                                                  * on Steps it is step 16) */
                if (ui.px_mode & PXB_HELD || (ui.px_mode && (plat_ms() / 250u & 1u)))
                    k |= 1u << PXB_KEY;
                else
                    dim |= 1u << PXB_KEY;
            }
        }
    }
    {
        uint32_t content = proj.trk_sel < NTRK ? trk_btn_content(trk) : 0u;
        const int cl = content_led();
        if (ui.freeplay)                         /* free play's blink keeps SEQ's dark half dark */
            content &= ~(1u << B_SEQ);
        const uint32_t cbtn = cl ? content : 0u;
        loom_lights(b, k, proj.lights == 1, (dim | mid) & ~k, rec, cbtn);
        plat_lights_mid(0, mid & ~k);
        plat_lights_qtr(cbtn, 0);
    }
}
