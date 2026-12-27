/* SPDX-License-Identifier: MPL-2.0 */
/* The pages' mod_view.c: MOD VIEW: the values as the modulation moves them. A part of pages.c, which says the order. */

/* ------------------------------------------------------- MOD VIEW --- */
/* MOD VIEW (Setup; proj.rsv[3] MOD_VIEW_OFF): what the LFOs and the envelopes do inside the selected track's newest
 * voice, drawn while it sounds (silent: what its free-running LFO and the shared LFO do): a tick on a knob an LFO
 * moves, the Filter page's curve at the cutoff as it sounds, a dot on the Envelope pages' curves. The engine writes it
 * once a block (synth.h synth_mod); mv is the screen's copy, taken every other frame (so the pictures redraw at 30
 * fps at most, and only for a change they show). Off while the audio's load is high: over MV_GUARD_ON % until under
 * MV_GUARD_OFF % (the guard's average) */
#define MV_GUARD_ON (80u << 8)                      /* the guard's average, Q8: in whole percent 80.x % reads 80 and
                                                     * the guard would never trip */
#define MV_GUARD_OFF (70u << 8)
static synth_mod_t mv = {.of = NTRK, .mp = {-1, -1}};   /* (a frame before the first snapshot ticks nothing) */
static uint8_t mv_guard;
static uint32_t mv_sus;                             /* (when the Envelope page's note reached its sustain, ms_stamp; 0 not in it) */
static int32_t mv_fc, mv_dot = -1;                  /* (the host's checks: the Filter curve's cutoff, x; the
                                                     * Envelope page's dot, x; -1: none drawn) */
#ifdef PLAT_HOST
static char env_cap[40];                            /* (the host's check: the Envelope pages' caption as last drawn) */
#endif
static float mv_menv(int p)                         /* what the mod envelopes add to parameter p now (knob units; the
                                                     * cutoff's is in mv.tick already, S9) */
{
    return (p == mv.mp[0] ? mv.moff[0] : 0.0f) + (p == mv.mp[1] ? mv.moff[1] : 0.0f);
}
static int mod_view(void) { return !(proj.rsv[3] & MOD_VIEW_OFF) && !mv_guard; }
/* the MOD lanes' values as MOD VIEW shows them (the knobs' words and bars, the pictures): taken each frame, or four
 * times a second while the audio's load is over MV_SLOW % (a glide moves them every block: each frame the knob band
 * and a page's curves drawn again, the main loop's time the audio's busy blocks leave it) */
#define MV_SLOW (60u << 8)                          /* (the guard's average, Q8, as MV_GUARD_ON: S12) */
static uint8_t mv_snap[NMODL];
static uint32_t mv_snap_ms;
#ifdef PLAT_HOST
static uint32_t mv_takes;                           /* (the host's check: the takes, mvreset from 0) */
#endif
static void mv_take(uint32_t ld)
{
    const uint32_t now = plat_ms();
    uint32_t irq;
    if (ld > MV_SLOW && now - mv_snap_ms < 250u)
        return;
    mv_snap_ms = now;
#ifdef PLAT_HOST
    mv_takes++;
#endif
    irq = plat_lock();                               /* (ours, S27: the lanes' count, owners and targets taken with
                                                      * their values, one moment's: the interrupt moves them all) */
    drawn.mod_n = seq.mod_n;
    drawn.mod_own = seq.mod_own;
    for (int i = 0; i < NMODL; i++) {
        drawn.mod_tgt[i] = seq.mod_tgt[i];
        mv_snap[i] = i < drawn.mod_n ? seq.lrt[seq.mod_lane[i] % NLANE].applied : LOCK_NONE;
    }
    plat_unlock(irq);
}
static int mv_value(int tgt, int p)                 /* the value MOD VIEW shows on (tgt, p), -1 none
                                                     * (seq_mod_value's) */
{
    const uint16_t key = (uint16_t)(tgt << 9 | p);
    for (int i = 0; i < drawn.mod_n && i < NMODL; i++)
        if ((drawn.mod_own >> i & 1u) && drawn.mod_tgt[i] == key)
            return mv_snap[i] == LOCK_NONE ? -1 : mv_snap[i];
    return -1;
}
/* what the pages can show: MOD VIEW on, the guard clear, and a sequencer track whose engine has voices of its own
 * (a kit's and a MIDI track's modulation is their own pages' business, upstream's design too) */
static int mod_shows(void)
{
    int trk = sel_trk();
    return mod_view() && trk < NTRK && eg_synth(proj.trk[trk].par[TP_ENGINE]);
}
static void mod_take(void)
{
    int trk = sel_trk(), want;
    uint32_t ld = eng_guard_avg_q8();                /* (engine.c: the load the overload guard averages) */
    mv_fc = mv_dot = -1;                             /* (what draws this frame sets them: the last frame's are gone) */
    if (ld > MV_GUARD_ON)
        mv_guard = 1;
    else if (ld < MV_GUARD_OFF)
        mv_guard = 0;
    mv_take(ld);
    want = mod_shows();
    synth_mod.trk = (uint8_t)(want ? trk : 0xFF);
    if (!want) {                                     /* off at once, not a frame of the last values */
        mv.of = NTRK;
        return;
    }
    if (ui.frame & 1u)
        return;
    synth_mod_snapshot(&mv);                     /* (synth.c: the publisher's sequence, and one whole copy of it) */
    if (mv.of != trk)
        mv.of = NTRK;
}
