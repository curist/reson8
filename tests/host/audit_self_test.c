/* SPDX-License-Identifier: MPL-2.0 */
/* The host audit's own test (app/dsp/audit.h; docs/superpowers/specs/2026-12-11-voice-path-ownership-design.md 7):
 * one synth with a sounding voice on each core, a posted track with the scope on it and the USB tap, a kit's ring and
 * slots, run clean -- every bracket's writes its call's own, so the run passes and its counts print at the exit
 * (LOOM_AUDIT=1, which tests/host/audit_test.sh sets) -- and then one stray write per kind of memory, each planted
 * through audit_plant inside one bracket in a forked child, which must leave with exit 1 naming the symbol it wrote.
 * The plants are named by kind, so a later rename of the storage keeps them. A bracket with no write exits 0, and a
 * bracket begun twice fails. The voice bracket's identity seam (audit_check_voice: the call's own v, its own the
 * ground truth's synth_vown[vi]) takes the right voice and refuses a neighbour's or a swapped own; the voice_own_swapped
 * plant meets the bracket's failure through it. The core context's (audit_check_core: the call's own co is
 * &core_own[c], each field c's storage) likewise, with the core_ctx_wrong plant; and before any prepare, the contexts'
 * static initialisers pass it, and a bracketed render on each core is untimed (no clock until a set-up stores one) and
 * flags no other core. The sink's (audit_check_sink: a public wrapper's binding built for its own core and track, a
 * kit's for no core; a post's group sink the caller's, its track field its track, and its sink not registered to the
 * other core: synth_host_sink_core) likewise, with the sink_ctx_wrong_core, sink_ctx_wrong_trk, sink_ctx_wrong_sink
 * and sink_ctx_wrong_trk_field plants, each failure naming the field that was wrong. A track posted twice in one
 * stretch (synth_bus_out's host check: by the other core, or by the same one) aborts naming the track and both cores,
 * and one post a stretch on either core, a prepare between, passes. It includes synth.c (its statics and private
 * types), as eng_bench.c does.
 *   tests/host/audit_test.sh */
#ifndef SYNTH_C
#define SYNTH_C "../../app/dsp/synth.c"
#endif
#include SYNTH_C
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>
#include "res_fixture.h"                       /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "res_base.h"                          /* res_base(): the frames wavetables, from the region */
#include "instruments.h"                       /* instr_find: the hybrid's sets, as the firmware finds them */

#define NB 256
static uint8_t par[NTRK + 1][NTP];
static _Alignas(16) uint8_t smem[SYNTH_BYTES];
static synth_t *S = (synth_t *)smem;
static float L[NB], R[NB], S1[NB], S2[NB], KL[NB], KR[NB];
static fq_sink_t KP = {L, R, S1, S2, FQ_GRP, FQ_SND};   /* (the seam's and the plants' post sink: unregistered) */
static fq_sink_t KQ = {KL, KR, S1, S2, FQ_GRP, FQ_SND};   /* (another sink, not the caller's) */
static float ML[NB], MR[NB], MS1[NB], MS2[NB];
static fq_sink_t KM = {ML, MR, MS1, MS2, FQ_GRP, FQ_SND};   /* (SK_MEL's stand-in: registered as core 0's) */
static int16_t tapbuf[NB][NTRK];                /* (the USB tap's: in the checked range, so its column is held too) */
static _Alignas(16) int16_t pool[4 * EFX_INS_N];  /* (the efx pool, the foreign-run plants': in the checked range) */
static const int16_t *run_a, *run_b;            /* (track 2's slot's run and track 3's: foreign_runs) */

/* each plant: its name, the kind of bracket it writes in, and where (from the bracket's call) */
enum { P_NONE, P_OTHER_VOICE, P_OTHER_VOICE_STATE, P_OTHER_VOICE_ROW, P_OTHER_VOICE_CACHE, P_OTHER_CORE_FLAG,
       P_OTHER_CORE_PROF, P_OTHER_CORE_PAIR, P_PLAN, P_OTHER_TRACK_SINK, P_UNLISTED_GLOBAL, P_VOICE_WRITES_K,
       P_OTHER_TRACK_RUN_STALE, P_OTHER_TRACK_RUN_REBOUND, P_VOICE_OWN_SWAPPED, P_CORE_CTX_WRONG,
       P_SINK_CTX_WRONG_CORE, P_SINK_CTX_WRONG_TRK, P_SINK_CTX_WRONG_SINK, P_SINK_CTX_WRONG_TRK_FIELD, P_N };
static const struct { const char *name; int kind; } PLANT[P_N] = {
    {"none", -1},
    {"other_voice", AUDIT_VOICE},         {"other_voice_state", AUDIT_VOICE}, {"other_voice_row", AUDIT_VOICE},
    {"other_voice_cache", AUDIT_VOICE},   {"other_core_flag", AUDIT_VOICE},   {"other_core_prof", AUDIT_VOICE},
    {"other_core_pair", AUDIT_VOICE},     {"plan", AUDIT_VOICE},              {"other_track_sink", AUDIT_POST},
    {"unlisted_global", AUDIT_VOICE},     {"voice_writes_k", AUDIT_VOICE},
    {"other_track_run_stale", AUDIT_RING}, {"other_track_run_rebound", AUDIT_RING},
    {"voice_own_swapped", AUDIT_VOICE},   {"core_ctx_wrong", AUDIT_VOICE},
    {"sink_ctx_wrong_core", AUDIT_POST},  {"sink_ctx_wrong_trk", AUDIT_POST},
    {"sink_ctx_wrong_sink", AUDIT_POST},  {"sink_ctx_wrong_trk_field", AUDIT_POST},
};
HOST_INSTR static int planting;                 /* (a child's: the plant it carries, once -- HOST_INSTR, so its own
                                                 * reset inside the bracket is not a stray write of its own) */

/* a byte of p flipped (it changes, whatever it held), and the line the audit must print for it on stderr first */
static void flip(const char *kind, const char *sym, const void *base, const void *p)
{
    fprintf(stderr, "want: audit FAIL %s %s+%lu\n", kind, sym,
            (unsigned long)((const uint8_t *)p - (const uint8_t *)base));
    *(volatile uint8_t *)p ^= 0x5Au;
}
static void plant(int kind, const void *sv, int vi, int c, int trk)
{
    synth_t *s = (synth_t *)(uintptr_t)sv;
    const char *k = kind == AUDIT_VOICE ? "voice" : kind == AUDIT_POST ? "post" : kind == AUDIT_RING ? "ring" : "slots";
    const int p = planting;
    if (!p || PLANT[p].kind != kind || (p == P_SINK_CTX_WRONG_SINK && c != 1))   /* (that one: a post on core 1) */
        return;
    planting = 0;
    switch (p) {
    case P_OTHER_VOICE:       flip(k, "smem", smem, &s->v[vi ^ 1]); break;
    case P_OTHER_VOICE_STATE: flip(k, "synth_vown", synth_vown, &synth_vown[vi ^ 1].meng_was); break;
    case P_OTHER_VOICE_ROW:   flip(k, "vx", vx, vx[vi ^ 1]); break;
    case P_OTHER_VOICE_CACHE: flip(k, "synth_vown", synth_vown, &synth_vown[vi ^ 1].sc); break;
    case P_OTHER_CORE_FLAG:   flip(k, "fq_flag", (const void *)fq_flag, (const void *)&fq_flag[1 - c]); break;
    case P_OTHER_CORE_PROF:   flip(k, "synth_prof", (const void *)synth_prof, (const void *)synth_prof[1 - c]); break;
    case P_OTHER_CORE_PAIR:   flip(k, "smem", smem, s->bus[1 - c]); break;
    case P_PLAN:              flip(k, "smem", smem, &s->pl.bpm); break;
    case P_OTHER_TRACK_SINK:  flip(k, "smem", smem, &s->tk[trk ^ 1]); break;
    case P_UNLISTED_GLOBAL:   flip(k, "scope_trk", &scope_trk, &scope_trk); break;
    case P_VOICE_WRITES_K:    flip(k, "sr_l", sr_l, sr_l); break;
    case P_OTHER_TRACK_RUN_STALE: flip(k, "pool", pool, run_b + 3); break;
    case P_VOICE_OWN_SWAPPED:                   /* (a hook cannot change the argument the bracket checks: the bracket's
                                                 * own check, called with the neighbour's voice, as a swapped argument
                                                 * would meet it) */
        fprintf(stderr, "want: audit FAIL voice own: voice %d's call handed s->v[%d], its own synth_vown[%d]\n", vi,
                vi ^ 1, vi ^ 1);
        audit_voice_arg(AUDIT_AT_ON, s, vi, &s->v[vi ^ 1]);
        break;
    case P_CORE_CTX_WRONG:                      /* (the same for the core context: core 1's call handed core 0's) */
        fprintf(stderr, "want: audit FAIL core own: core 1's call handed core_own[0]\n");
        audit_core_arg(AUDIT_AT_ON, 1, &core_own[0]);
        break;
    case P_SINK_CTX_WRONG_CORE: {               /* (a post's binding built for the other core: the wrapper's own assert,
                                                 * called with it, as a binding of the wrong core would meet it) */
        const sink_bind_t w = sink_bind(s, 1 - c, trk, &KP);
        fprintf(stderr, "want: audit FAIL sink own: post track %d core %d's call handed core %d's pair\n", trk, c,
                1 - c);
        audit_sink_ctx(AUDIT_POST, &w, s, c, trk, &KP);
        break;
    }
    case P_SINK_CTX_WRONG_TRK: {                /* (the same, built for the next track) */
        const sink_bind_t w = sink_bind(s, c, (trk + 1) % NTRK, &KP);
        fprintf(stderr, "want: audit FAIL sink own: post track %d core %d's call handed track %d's sink\n", trk, c,
                (trk + 1) % NTRK);
        audit_sink_ctx(AUDIT_POST, &w, s, c, trk, &KP);
        break;
    }
    case P_SINK_CTX_WRONG_SINK: {               /* (a post on core 1 handed SK_MEL's stand-in, registered as core 0's:
                                                 * its binding the caller's, the sink the other core's) */
        sink_bind_t w;
        synth_host_sink_core(&KM, 0);
        w = sink_bind(s, c, trk, &KM);
        fprintf(stderr, "want: audit FAIL sink own: post track %d core %d's call handed core 0's group sink\n", trk,
                c);
        audit_sink_ctx(AUDIT_POST, &w, s, c, trk, &KM);
        break;
    }
    case P_SINK_CTX_WRONG_TRK_FIELD: {          /* (the binding's track field another track's) */
        sink_bind_t w = sink_bind(s, c, trk, &KP);
        w.x.trk = (trk + 1) % NTRK;
        fprintf(stderr, "want: audit FAIL sink own: post track %d core %d's call handed track %d in its trk field\n",
                trk, c, (trk + 1) % NTRK);
        audit_sink_ctx(AUDIT_POST, &w, s, c, trk, &KP);
        break;
    }
    case P_OTHER_TRACK_RUN_REBOUND: {           /* (track 2's slot made to name track 3's run inside its bracket) */
        uint8_t *m = s->sl[trk][0];
        size_t o;
        for (o = 0; o + sizeof run_a <= EFX_SLOT_BYTES; o += sizeof run_a)   /* (its mem, found by value: the struct
                                                                              * is efx.c's own) */
            if (!memcmp(m + o, &run_a, sizeof run_a)) {
                memcpy(m + o, &run_b, sizeof run_b);
                break;
            }
        flip(k, "pool", pool, run_b + 3);
        break;
    }
    }
}
/* the foreign-run plants' pool: track 2's first slot (the kit's, whose ring bracket runs no slot) given a run, then
 * track 3's first another -- after a pool reset when stale, so track 3's is the very run track 2's slot still names */
static void foreign_runs(int stale)
{
    static const uint8_t ph[4] = {50, 90, 50, 127};
    efx_slot_t *a = synth_slot(S, 2, 0), *b = synth_slot(S, 3, 0);
    efx_pool_set(pool, 4);
    efx_slot_set(a, EF_PHASER, 0, ph);
    efx_slot_alloc(a, EFXP_TRACK);
    while (efx_clear_step() > 0)
        ;
    run_a = efx_host_run(a);
    if (stale)
        efx_pool_reset();
    efx_slot_set(b, EF_PHASER, 0, ph);
    efx_slot_alloc(b, EFXP_TRACK);
    while (efx_clear_step() > 0)
        ;
    run_b = efx_host_run(b);
    if (!run_a || !run_b || (run_a == run_b) != stale) {
        fprintf(stderr, "audit_self_test: the foreign runs not as planned (track 2's %p, track 3's %p)\n",
                (const void *)run_a, (const void *)run_b);
        _exit(2);
    }
}

/* the synth: track 0 and 1 each a chord on the hybrid, track 2 a kit's slots; the scope on track 1, the tap on */
static void setup(void)
{
    int t;
    for (t = 0; t < NTRK; t++)
        sound_default(par[t], EG_HYBRID);
    synth_init(S, par);
    synth_tempo(S, 120.0f);
    synth_note_on(S, 0, 48, 100, 0, 1);
    synth_note_on(S, 0, 55, 90, 0, 2);
    synth_note_on(S, 1, 60, 110, 0, 3);
    synth_note_on(S, 1, 64, 80, 0, 4);
    synth_scope_track(S, 1);
    synth_tap[0] = (synth_tap_t){&tapbuf[0][0], &tapbuf[0][0], NB, NTRK, 32767.0f};
    synth_tap[1] = (synth_tap_t){&tapbuf[0][0], &tapbuf[0][0], NB, NTRK, 32767.0f};
}
/* a block as the engine renders it: track 0 on the first core, track 1 on the second (each its lead's group whole, then
 * posted), a kit's ring and slots on track 2; wet: track 0 on its wet-only fade (bus_out_any) */
static void block(int wet)
{
    static fq_sink_t k = {L, R, S1, S2, FQ_GRP, FQ_SND};
    int t, c = 0;
    memset(L, 0, sizeof L), memset(R, 0, sizeof R), memset(S1, 0, sizeof S1), memset(S2, 0, sizeof S2);
    synth_prepare(S, NB);
    if (wet)
        S->tk[0].wetq = 128;
    for (t = 0; t < 2; t++)
        if (S->lead[t] >= 0) {
            synth_render_on(S, t, S->lead[t], S->lead[t] + 1, &k, NB);
            c |= 1 << t;
        }
    if (c != 3) {
        fprintf(stderr, "audit_self_test: no sounding voice on each core (tracks' leads %d %d)\n", S->lead[0],
                S->lead[1]);
        exit(2);
    }
    synth_kit_ring(S, 2, 0, NB);
    synth_kit_slots(S, 2, KL, KR, 0, NB);
}
/* before any prepare (setup's synth_init and notes only): each core's context as its static initialisers made it passes
 * the seam, and a bracketed render on each core -- its group set here as a prepare would, with the plan's one chunk --
 * is untimed (no clock stored: the clock below never runs, both cores' worst triples stay 0) and flags no other core */
HOST_INSTR static uint32_t pre_ticks;
static uint32_t pre_clk(void) { return pre_ticks += 7u; }
static int before_prepare(void)
{
    static fq_sink_t k = {L, R, S1, S2, FQ_GRP, FQ_SND};
    int t, vi, c, bad = 0;
    for (c = 0; c < 2; c++)
        if (audit_check_core(c, &core_own[c]) || core_own[c].clk) {
            printf("  FAIL before any prepare: core %d's context (seam %d, clk %s)\n", c,
                   audit_check_core(c, &core_own[c]), core_own[c].clk ? "set" : "0");
            bad = 1;
        }
    for (t = 0; t < NTRK; t++)
        S->lead[t] = -1;
    for (vi = 0; vi < NVOICE; vi++) {
        const voice_t *v = &S->v[vi];
        S->grp[vi] = (uint8_t)(v->trk < NTRK && v_sounding(v) ? v->trk + 1 : 0);
        if (S->grp[vi] && S->lead[v->trk] < 0)
            S->lead[v->trk] = (int8_t)vi;
    }
    S->pl.nck = 1;
    synth_clock = pre_clk;                       /* (set, but no prepare stores it) */
    for (c = 0; c < 2; c++) {
        memset((void *)synth_vworst, 0, sizeof synth_vworst);
        fq_flag[0] = fq_flag[1] = 0u;
        memset(L, 0, sizeof L), memset(R, 0, sizeof R), memset(S1, 0, sizeof S1), memset(S2, 0, sizeof S2);
        if (S->lead[c] < 0) {
            printf("  FAIL before any prepare: no sounding voice on track %d\n", c);
            bad = 1;
            continue;
        }
        synth_render_on(S, c, S->lead[c], S->lead[c] + 1, &k, NB);
        if (pre_ticks || synth_vworst[0][0] || synth_vworst[0][1] || synth_vworst[0][2] || synth_vworst[1][0] ||
            synth_vworst[1][1] || synth_vworst[1][2] || fq_flag[1 - c]) {
            printf("  FAIL before any prepare: a render on core %d: clock ticks %u, worst (%u %u %u) (%u %u %u), "
                   "core %d's flag %u\n", c, pre_ticks, synth_vworst[0][0], synth_vworst[0][1], synth_vworst[0][2],
                   synth_vworst[1][0], synth_vworst[1][1], synth_vworst[1][2], 1 - c, fq_flag[1 - c]);
            bad = 1;
        }
    }
    synth_clock = 0;
    fq_flag[0] = fq_flag[1] = 0u;
    if (!bad)
        printf("  ok   before any prepare: each core's context passes its seam, no clock; a bracketed render on each "
               "is untimed and flags no other core\n");
    return bad;
}
/* the run under synth_render (the host's: synth_render_on into its sr_* sinks, which stay in the checked range) */
static void render_k(void)
{
    memset(L, 0, sizeof L), memset(R, 0, sizeof R), memset(S1, 0, sizeof S1), memset(S2, 0, sizeof S2);
    synth_prepare(S, NB);
    synth_render(S, 0, NVOICE, L, R, S1, S2, NB);
}

/* the audit's failure lines in a child's stderr (a line that begins with it: the plant's want is not one) */
static int fails(const char *out)
{
    int n = !strncmp(out, "audit FAIL", 10);
    while ((out = strstr(out, "\naudit FAIL")) != 0)
        n++, out++;
    return n;
}
/* the child's run: its exit status, and its stderr into buf */
static int child(int p, int what, char *buf, size_t cap)
{
    int fd[2], st;
    ssize_t got;
    size_t at = 0;
    pid_t pid;
    fflush(stdout);
    fflush(stderr);
    if (pipe(fd))
        return -1;
    if (!(pid = fork())) {
        close(fd[0]);
        dup2(fd[1], 2);
        planting = p;
        audit_plant = plant;
        if (what == 0) {                         /* a plant's: a block (synth_render's for voice_writes_k) */
            if (p == P_OTHER_TRACK_RUN_STALE || p == P_OTHER_TRACK_RUN_REBOUND)
                foreign_runs(p == P_OTHER_TRACK_RUN_STALE);
            if (p == P_VOICE_WRITES_K)
                render_k();
            else
                block(0);
        } else if (what == 3 || what == 4) {     /* track 1 posted once a stretch on each core, then twice in one:
                                                  * by the other core (3), by the same one (4) */
            static fq_sink_t k = {L, R, S1, S2, FQ_GRP, FQ_SND};
            synth_prepare(S, NB);
            synth_bus_out(S, 0, 1, &k, NB);
            synth_prepare(S, NB);
            synth_bus_out(S, 1, 1, &k, NB);
            fprintf(stderr, "once a stretch: passed\n");
            synth_bus_out(S, what == 3 ? 0 : 1, 1, &k, NB);
        } else if (what == 1) {                  /* a bracket with nothing written */
            audit_begin(AUDIT_VOICE, S, 0, 0, 0, NB, 0, 0);
            audit_end();
        } else {                                 /* a bracket begun twice */
            audit_begin(AUDIT_VOICE, S, 0, 0, 0, NB, 0, 0);
            audit_begin(AUDIT_POST, S, -1, 0, 0, NB, 0, 0);
        }
        fflush(stderr);
        _exit(planting ? 3 : 0);                 /* (3: the plant's bracket never came) */
    }
    close(fd[1]);
    while (at + 1 < cap && (got = read(fd[0], buf + at, cap - 1 - at)) > 0)
        at += (size_t)got;
    buf[at] = 0;
    close(fd[0]);
    if (waitpid(pid, &st, 0) != pid)
        return -1;
    if (WIFSIGNALED(st))                         /* (an abort: 128 + the signal, as a shell says it) */
        return 128 + WTERMSIG(st);
    if (!WIFEXITED(st))
        return -1;
    return WEXITSTATUS(st);
}

int main(void)
{
    static char out[8192];
    int p, b, rc, bad = 0;
    const char *e = getenv("LOOM_AUDIT");
    res_base();                                  /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    hyb_bank_hook_set(instr_find);               /* (the hybrid's region sets, as the firmware finds them) */
    hyb_resolve_all();                           /* (as app_init: the render parses no set) */
    if (!e || strcmp(e, "1")) {
        fprintf(stderr, "audit_self_test: run it with LOOM_AUDIT=1 (tests/host/audit_test.sh)\n");
        return 2;
    }
    setup();
    bad |= before_prepare();
    setup();                                     /* (again: that render ran before any set-up, so its hybrid notes took
                                                  * the exciter -- the set-up's table of sets is not filled yet -- and
                                                  * ended; the blocks below start from a set-up, as the host's rule asks) */
    for (b = 0; b < 4; b++)                      /* clean: the counts' (the summary at the exit) */
        block(b == 2);
    render_k();
    printf("  ok   clean: every bracket's writes its call's own\n");
    {                                            /* the voice bracket's identity seam (0: good) */
        voice_own_t *const o = S->v[1].own;
        int good = audit_check_voice(S, 1, &S->v[1]), nb = audit_check_voice(S, 1, &S->v[0]),
            nb2 = audit_check_voice(S, 0, &S->v[1]), out = audit_check_voice(S, NVOICE, &S->v[1]), sw;
        S->v[1].own = &synth_vown[0];            /* (voice 1 itself, its own swapped for voice 0's) */
        sw = audit_check_voice(S, 1, &S->v[1]);
        S->v[1].own = o;
        if (!good && nb && nb2 && out && sw)
            printf("  ok   voice_own_swapped (the seam): it takes voice 1 and refuses its neighbour or a swapped own\n");
        else {
            printf("  FAIL voice_own_swapped (the seam): its answers (1, v[1]) %d (1, v[0]) %d (0, v[1]) %d (NVOICE) %d "
                   "(1, own swapped) %d\n", good, nb, nb2, out, sw);
            bad = 1;
        }
    }
    {                                            /* the core context's seam (0: good) */
        volatile uint8_t *const f = core_own[1].fq;
        int g0 = audit_check_core(0, &core_own[0]), g1 = audit_check_core(1, &core_own[1]),
            w10 = audit_check_core(1, &core_own[0]), w01 = audit_check_core(0, &core_own[1]),
            out = audit_check_core(2, &core_own[1]), fq;
        core_own[1].fq = &fq_flag[0];            /* (core 1's own context, built with core 0's flag) */
        fq = audit_check_core(1, &core_own[1]);
        core_own[1].fq = f;
        if (!g0 && !g1 && w10 && w01 && out && fq)
            printf("  ok   core_ctx_wrong (the seam): it takes each core's own and refuses the other's, or core 0's "
                   "flag in core 1's\n");
        else {
            printf("  FAIL core_ctx_wrong (the seam): its answers (0, own) %d (1, own) %d (1, core 0's) %d "
                   "(0, core 1's) %d (2) %d (1, core 0's flag) %d\n", g0, g1, w10, w01, out, fq);
            bad = 1;
        }
    }
    {                                            /* the sink's binding seam (0: good): each kind's own, and a binding
                                                  * built for the other core, the next track, a kit given a core or a
                                                  * post none, or one field another's */
        sink_bind_t g0 = sink_bind(S, 0, 1, &KP), g1 = sink_bind(S, 1, 1, &KP), k2 = sink_bind(S, -1, 2, 0), f = g1,
                    sc = g1, tp, kc = sink_bind(S, 0, 2, &KP), m0, m1, tf = g1, kk = k2, kt = k2;
        int good, core, trk, kit, field, sink;
        synth_host_sink_core(&KM, 0);            /* (SK_MEL's stand-in: core 0's) */
        m0 = sink_bind(S, 0, 1, &KM);
        m1 = sink_bind(S, 1, 1, &KM);
        f.x.fq = &fq_flag[0];                    /* (core 1's, with core 0's flag) */
        sc.x.scoped ^= 1u;                       /* (the scope's flag of another track) */
        tp = g0;
        tp.tp = &S->pl.t[0];                     /* (track 1's, with track 0's plan) */
        tf.x.trk = 2;                            /* (track 1's, its track field track 2) */
        kk.x.k = &KP;                            /* (a kit's, with a group sink) */
        kt.x.trk = 1;                            /* (a kit's, with a track field) */
        good = audit_check_sink(AUDIT_POST, &g0, S, 0, 1, &KP) + audit_check_sink(AUDIT_POST, &g1, S, 1, 1, &KP) +
               audit_check_sink(AUDIT_RING, &k2, S, -1, 2, 0) + audit_check_sink(AUDIT_SLOTS, &k2, S, -1, 2, 0) +
               audit_check_sink(AUDIT_POST, &m0, S, 0, 1, &KM);
        core = !!audit_check_sink(AUDIT_POST, &g0, S, 1, 1, &KP) + !!audit_check_sink(AUDIT_POST, &g1, S, 0, 1, &KP) +
               !!audit_check_sink(AUDIT_POST, &g1, S, 2, 1, &KP);
        trk = !!audit_check_sink(AUDIT_POST, &g0, S, 0, 0, &KP) + !!audit_check_sink(AUDIT_RING, &k2, S, -1, 3, 0) +
              !!audit_check_sink(AUDIT_SLOTS, &k2, S, -1, 1, 0) + !!audit_check_sink(AUDIT_SLOTS, &k2, S, -1, NTRK, 0);
        kit = !!audit_check_sink(AUDIT_RING, &kc, S, -1, 2, 0) + !!audit_check_sink(AUDIT_SLOTS, &kc, S, 0, 2, 0) +
              !!audit_check_sink(AUDIT_POST, &k2, S, 0, 2, &KP) + !!audit_check_sink(AUDIT_RING, &kk, S, -1, 2, 0) +
              !!audit_check_sink(AUDIT_SLOTS, &kt, S, -1, 2, 0);
        field = !!audit_check_sink(AUDIT_POST, &f, S, 1, 1, &KP) + !!audit_check_sink(AUDIT_POST, &sc, S, 1, 1, &KP) +
                !!audit_check_sink(AUDIT_POST, &tp, S, 0, 1, &KP) + !!audit_check_sink(AUDIT_POST, &tf, S, 1, 1, &KP);
        sink = !!audit_check_sink(AUDIT_POST, &g1, S, 1, 1, &KQ) + !!audit_check_sink(AUDIT_POST, &m1, S, 1, 1, &KM);
        if (!good && core == 3 && trk == 4 && kit == 5 && field == 4 && sink == 2)
            printf("  ok   sink_ctx_wrong_core, _trk, _sink, _trk_field (the seam): it takes each kind's own and refuses "
                   "another core's, another track's, a kit's given a core, a sink or a track, a field another's, a "
                   "sink not the caller's or the other core's\n");
        else {
            printf("  FAIL sink_ctx_wrong_* (the seam): own %d (0), wrong core %d/3, wrong track %d/4, kit %d/5, "
                   "field %d/4, sink %d/2\n", good, core, trk, kit, field, sink);
            bad = 1;
        }
    }
    for (p = 1; p < P_N; p++) {
        const char *w;
        char want[160];
        rc = child(p, 0, out, sizeof out);
        w = strstr(out, "want: ");
        if (w) {
            size_t n = strcspn(w + 6, "\n");
            snprintf(want, sizeof want, "%.*s\n", (int)n, w + 6);
        }
        if (rc == 1 && w && fails(out) == 1 && strstr(w + 6 + strlen(want) - 1, want)) {   /* (the audit's line, after
                                                                             * the want, and no other) */
            printf("  ok   %s: %s", PLANT[p].name, want);
            continue;
        }
        printf("  FAIL %s: exit %d, %s\n%s", PLANT[p].name, rc, w ? "not the line it wants" : "no plant ran", out);
        bad = 1;
    }
    for (b = 3; b <= 4; b++) {                   /* a track posted twice in one stretch */
        const char *want = b == 3 ? "synth_bus_out: track 1 posted twice in one stretch: core 0, after core 1's post"
                                  : "synth_bus_out: track 1 posted twice in one stretch: core 1, after core 1's post";
        rc = child(P_NONE, b, out, sizeof out);
        if (rc == 128 + SIGABRT && strstr(out, "once a stretch: passed") && strstr(out, want))
            printf("  ok   posted_twice_%s: %s\n", b == 3 ? "other_core" : "same_core", want);
        else {
            printf("  FAIL posted_twice_%s: exit %d, wants \"%s\"\n%s", b == 3 ? "other_core" : "same_core", rc, want,
                   out);
            bad = 1;
        }
    }
    rc = child(P_NONE, 1, out, sizeof out);
    if (rc == 0 && !strstr(out, "audit FAIL"))
        printf("  ok   a bracket with no write: exit 0\n");
    else {
        printf("  FAIL a bracket with no write: exit %d\n%s", rc, out);
        bad = 1;
    }
    rc = child(P_NONE, 2, out, sizeof out);
    if (rc == 1 && strstr(out, "audit FAIL") && strstr(out, "begun while"))
        printf("  ok   a bracket begun twice: %s", strstr(out, "audit FAIL"));
    else {
        printf("  FAIL a bracket begun twice: exit %d\n%s", rc, out);
        bad = 1;
    }
    return bad;
}
