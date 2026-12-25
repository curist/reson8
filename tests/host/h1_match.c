/* SPDX-License-Identifier: MPL-2.0 */
/* The h1 engine's kernels (app/dsp/h1/) against h1's own code (tests/host/h1_ref): cases.txt's rows played through
 * H1_INST[] exactly as h1_ref.c plays them through h1's InstDefs — block every 32 frames, note at the row's frames,
 * render 32 at a time, each case its own parameter buffer — written to OUT/<name>.f32 for h1_match.sh to compare
 * with the goldens byte for byte; and the instruments' table checked. An instrument with clocks (h1's phases shared by
 * its voices: PIP's pwm_ph) has them as the track does (synth.c): from zero at a case's start, copied into the voice's
 * parameters at each note before block() (seed), moved on after each block() by the block's step (clock) — the same
 * arithmetic h1's block() does on its file static, so the samples are h1's. INK's stroke start (h1's file-scope
 * ink_last) is the same kind of word: `last` begins at the instrument's last_init (h1's 60) and each note() leaves
 * h1's ink_last = v.target behind it (h1's own last line, which the adapter writes at the request instead).
 * An 'off@F' row's gate is 0 from frame F on, as in h1_ref.c; an 'algo@F A' row's block at frame F is algorithm A's
 * (before block(), so the parameters it derives are the new one's) and the warm note() goes in after it, the row's
 * draws swapped as retrig@'s; a 'late' row's riser clock (ORBIT's, its second) starts at H1C_LATE_AT; KOI's water is inside its render, where h1_ref.c runs h1's post after each block.
 * A block's `moved` is the engine's: all at a note or an algorithm, a knob row's own that changed at its frame, 0 on
 * every other block, so an instrument that keeps what its knobs made (TURBO, KOI) is held to the goldens on what it kept.
 *   build/host/h1_match CASES OUT */
#include "h1/h1_inst.h"
#include "h1_ref/cases.h"

static int g_bad, g_ck;

static void ck(const char *what, int ok)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    g_bad += !ok;
    g_ck++;
}

static void play(const h1c_t *c, f32 *out)
{
    const h1_inst_t *in = H1_INST[c->inst];
    union { uint8_t b[H1_PAR_MAX]; f32 f; uint64_t a; } par;   /* (uint64_t: aligned for any parameter struct) */
    h1_voice_t v;
    h1_blk_t b;
    f32 clk[H1_NCLK] = {0};
    if (c->ev == H1C_LATE)
        clk[1] = H1C_LATE_AT;                    /* (ORBIT's riser: h1_ref.c's orbit_reset) */
    f32 last = in->last_init ? in->last_init[0] : 0.0f;
    int f, i;
    memset(&par, 0, sizeof par);
    memset(&v, 0, sizeof v);
    memset(&b, 0, sizeof b);
    b.algo = c->algo;
    b.sr = H1C_SR;
    b.isr = 1.0f / H1C_SR;
    b.bpm = 120.0f;
    for (i = 0; i < 4; i++)
        b.k[i] = (f32)c->k[i] * (1.0f / 127.0f);
    v.idx = (uint8_t)c->idx;
    v.vel = (uint8_t)c->vel;
    v.note = (uint8_t)c->note;
    v.pitch = v.target = (f32)c->note;
    v.r1 = c->r1;
    v.r2 = c->r2;
    for (f = 0; f < c->frames; f += H1_CTRL) {
        int at_note = f == 0 || ((c->ev == H1C_RETRIG || c->ev == H1C_ALGO) && f == c->ev_at);
        b.moved = at_note ? H1_MOVED_ALL : 0;
        if (c->ev == H1C_KNOBS && f == c->ev_at)
            for (i = 0; i < 4; i++) {
                b.k[i] = (f32)c->ek[i] * (1.0f / 127.0f);
                b.moved |= (c->ek[i] != c->k[i]) << i;
            }
        if (c->ev == H1C_ALGO && f == c->ev_at)
            b.algo = c->ek[0];                   /* (before block(): the parameters block() derives are the new one's) */
        if (c->ev == H1C_OFF && f == c->ev_at)
            v.gate = 0;
        b.step = (f32)H1_CTRL * b.isr;
        if (at_note && in->seed)
            in->seed(par.b, clk, last);
        in->block(par.b, &b);
        if (in->clock)
            in->clock(clk, b.k, b.step, b.bpm);
        if (at_note) {
            if (f) {                             /* (a retrigger or an algo@ draws r1 and r2 again, as h1's voice_on does at
                                                  * every note: the row's pair, swapped) */
                v.r1 = c->r2;
                v.r2 = c->r1;
            }
            v.gate = 1;
            v.age = 0.0f;
            in->note(&v, par.b, &b);
            last = v.target;                     /* (h1's ink_last = v->target: where the next cold note starts) */
        }
        in->render(&v, par.b, &b, out + f, H1_CTRL);
        v.age += (f32)H1_CTRL * b.isr;
        v.env = 1.0f;
    }
}

/* The kernel gate also plays algorithms absent from the panel, such as TIDE's FOG. */
static int has_algo(const h1_inst_t *in, int a)
{
    if (a < 0)
        return 0;
    for (int i = 0; i < in->nalgo; i++)
        if (a <= in->hidx[i])
            return 1;
    return 0;
}
static int valid_case(const h1c_t *row)
{
    if (row->inst < 0 || row->inst >= H1_NINST)
        return 0;
    return has_algo(H1_INST[row->inst], row->algo) &&
           (row->ev != H1C_ALGO || has_algo(H1_INST[row->inst], row->ek[0]));
}

int main(int argc, char **argv)
{
    static h1c_t rows[H1C_MAX];
    static f32 out[H1C_FRAMES];
    int n, i, fits = 1;
    if (argc != 3) {
        fprintf(stderr, "usage: h1_match CASES OUT\n");
        return 2;
    }
    n = h1c_read(argv[1], rows, H1C_MAX);
    if (n < 0)
        return 1;
    h1_init();
    for (i = 0; i < n; i++) {
        if (!valid_case(&rows[i])) {
            fprintf(stderr, "h1-match: %s: no such instrument or algorithm\n", rows[i].name);
            return 1;
        }
        play(&rows[i], out);
        if (h1c_write(argv[2], &rows[i], out))
            return 1;
    }
    for (i = 0; i < H1_NINST; i++)
        fits &= H1_INST[i]->par_size <= H1_PAR_MAX;
    ck("h1: every par_size fits H1_PAR_MAX", fits);
    ck("h1: TIDE's names", !strcmp(H1_INST[H1_TIDE]->name, "tide") && !strcmp(H1_INST[H1_TIDE]->knob[0], "glow") &&
                               !strcmp(H1_INST[H1_TIDE]->knob[1], "halo") && !strcmp(H1_INST[H1_TIDE]->knob[2], "drift") &&
                               !strcmp(H1_INST[H1_TIDE]->knob[3], "surge") && !strcmp(H1_INST[H1_TIDE]->algo[0], "moon") &&
                               !strcmp(H1_INST[H1_TIDE]->algo[5], "comet") &&
                               !strcmp(H1_INST[H1_TIDE]->algo[6], "abyss") && H1_INST[H1_TIDE]->nalgo == 7 &&
                               H1_INST[H1_TIDE]->hidx[5] == 6 && H1_INST[H1_TIDE]->hidx[6] == 7);
    ck("h1: KNOT's names", !strcmp(H1_INST[H1_KNOT]->name, "knot") && !strcmp(H1_INST[H1_KNOT]->knob[0], "bloom") &&
                               !strcmp(H1_INST[H1_KNOT]->knob[1], "ring") && !strcmp(H1_INST[H1_KNOT]->knob[2], "twist") &&
                               !strcmp(H1_INST[H1_KNOT]->knob[3], "warp") && !strcmp(H1_INST[H1_KNOT]->algo[0], "pure") &&
                               !strcmp(H1_INST[H1_KNOT]->algo[7], "void") && H1_INST[H1_KNOT]->nalgo == 8);
    ck("h1: PIP's names, its CRUNCH the Character's, its clock and seed",
       H1_PIP == 2 && !strcmp(H1_INST[H1_PIP]->name, "pip") && !strcmp(H1_INST_N[H1_PIP], "pip") &&
           !strcmp(H1_INST[H1_PIP]->knob[0], "shape") && !strcmp(H1_INST[H1_PIP]->knob[1], "wobble") &&
           !strcmp(H1_INST[H1_PIP]->knob[2], "zap") && !strcmp(H1_INST[H1_PIP]->knob[3], "crunch") &&
           !strcmp(H1_INST[H1_PIP]->algo[0], "pulse") && !strcmp(H1_INST[H1_PIP]->algo[2], "pwm") &&
           !strcmp(H1_INST[H1_PIP]->algo[7], "duo") && H1_INST[H1_PIP]->nalgo == 8 && H1_INST[H1_PIP]->hidx[7] == 7 &&
           H1_INST[H1_PIP]->cut_knob == -1 && H1_INST[H1_PIP]->res_knob == -1 && H1_INST[H1_PIP]->char_knob == 3 &&
           H1_INST[H1_PIP]->clock && H1_INST[H1_PIP]->seed);
    ck("h1: TIDE and KNOT have no clock, no seed, no Character knob",
       !H1_INST[H1_TIDE]->clock && !H1_INST[H1_TIDE]->seed && H1_INST[H1_TIDE]->char_knob == -1 &&
           !H1_INST[H1_KNOT]->clock && !H1_INST[H1_KNOT]->seed && H1_INST[H1_KNOT]->char_knob == -1);
    const h1_inst_t *lava = H1_INST[H1_LAVA];
    static const char *const lava_knobs[] = {"fold", "heat", "lean", "sub"};
    static const char *const lava_algos[] = {"molten", "acid", "square", "growl", "reed", "hollow", "shred", "quake", "hoover"};
    ck("h1: LAVA's slot, names, clock, seed and filter", H1_LAVA == 3 && H1_NINST == 10 &&
       !strcmp(lava->name, "lava") && !strcmp(H1_INST_N[H1_LAVA], "lava") && lava->nalgo == H1_NALGO &&
       lava->cut_knob == -1 && lava->res_knob == -1 && lava->char_knob == -1 && lava->clock && lava->seed);
    for (i = 0; i < 4; i++)
        ck("h1: LAVA knob name", !strcmp(lava->knob[i], lava_knobs[i]));
    for (i = 0; i < H1_NALGO; i++)
        ck("h1: LAVA algorithm name and index", lava->algo[i] && !strcmp(lava->algo[i], lava_algos[i]) && lava->hidx[i] == i);
    const h1_inst_t *turbo = H1_INST[H1_TURBO];
    static const char *const turbo_knobs[] = {"chorus", "tape", "glare", "drive"};
    static const char *const turbo_algos[] = {"cruise", "keys", "slap", "brass", "mall", "lead", "arcade", "night"};
    static const uint8_t turbo_knob0[] = {45, 20, 55, 25};
    ck("h1: TURBO's slot, names, clock, seed and filter", H1_TURBO == 4 && H1_NINST == 10 &&
       !strcmp(turbo->name, "turbo") && !strcmp(H1_INST_N[H1_TURBO], "turbo") && turbo->nalgo == 8 &&
       turbo->cut_knob == -1 && turbo->res_knob == -1 && turbo->char_knob == -1 && turbo->clock && turbo->seed);
    for (i = 0; i < 4; i++)
        ck("h1: TURBO knob name and default", !strcmp(turbo->knob[i], turbo_knobs[i]) && turbo->knob0[i] == turbo_knob0[i]);
    for (i = 0; i < 8; i++)
        ck("h1: TURBO algorithm name and index", turbo->algo[i] && !strcmp(turbo->algo[i], turbo_algos[i]) && turbo->hidx[i] == i);
    const h1_inst_t *koi = H1_INST[H1_KOI];
    static const char *const koi_knobs[] = {"mallet", "ripple", "linger", "sink"};
    static const char *const koi_algos[] = {"pan", "tongue", "kalimba", "marimba", "drops", "gamelan", "bowl", "rain"};
    static const uint8_t koi_knob0[] = {50, 30, 50, 8};
    ck("h1: KOI's slot, names, no clock, no seed, no filter knob", H1_KOI == 5 && H1_NINST == 10 &&
       !strcmp(koi->name, "koi") && !strcmp(H1_INST_N[H1_KOI], "koi") && koi->nalgo == 8 &&
       koi->cut_knob == -1 && koi->res_knob == -1 && koi->char_knob == -1 && !koi->clock && !koi->seed);
    for (i = 0; i < 4; i++)
        ck("h1: KOI knob name and default", !strcmp(koi->knob[i], koi_knobs[i]) && koi->knob0[i] == koi_knob0[i]);
    for (i = 0; i < 8; i++)
        ck("h1: KOI algorithm name and index", koi->algo[i] && !strcmp(koi->algo[i], koi_algos[i]) && koi->hidx[i] == i);
    const h1_inst_t *urchin = H1_INST[H1_URCHIN];
    static const char *const urchin_knobs[] = {"ratio", "depth", "fuzz", "tail"};
    static const char *const urchin_algos[] = {"keys", "bell", "bass", "brass", "organ", "glass", "metal", "chaos"};
    static const uint8_t urchin_knob0[] = {20, 45, 8, 45};
    ck("h1: URCHIN's slot, names, no clock, no seed, no filter knob", H1_URCHIN == 6 && H1_NINST == 10 &&
       !strcmp(urchin->name, "urchin") && !strcmp(H1_INST_N[H1_URCHIN], "urchin") && urchin->nalgo == 8 &&
       urchin->cut_knob == -1 && urchin->res_knob == -1 && urchin->char_knob == -1 && !urchin->clock && !urchin->seed);
    for (i = 0; i < 4; i++)
        ck("h1: URCHIN knob name and default", !strcmp(urchin->knob[i], urchin_knobs[i]) && urchin->knob0[i] == urchin_knob0[i]);
    for (i = 0; i < 8; i++)
        ck("h1: URCHIN algorithm name and index",
           urchin->algo[i] && !strcmp(urchin->algo[i], urchin_algos[i]) && urchin->hidx[i] == i);
    const h1_inst_t *ink = H1_INST[H1_INK];
    static const char *const ink_knobs[] = {"slide", "shake", "press", "dry"};
    static const char *const ink_algos[] = {"brush", "reed", "flute", "erhu", "whistle", "theremin", "fuzz", "glitch"};
    static const uint8_t ink_knob0[] = {35, 30, 50, 10};
    ck("h1: INK's slot, names, its PRESS the track's cutoff, its stroke the track's", H1_INK == 7 && H1_NINST == 10 &&
       !strcmp(ink->name, "ink") && !strcmp(H1_INST_N[H1_INK], "ink") && ink->nalgo == 8 &&
       ink->cut_knob == 2 && ink->cut_span == 4.6f && ink->res_knob == -1 && ink->char_knob == -1 && !ink->clock &&
       ink->seed && ink->last_init && ink->last_init[0] == 60.0f && ink->par_size == 24);
    for (i = 0; i < 4; i++)
        ck("h1: INK knob name and default", !strcmp(ink->knob[i], ink_knobs[i]) && ink->knob0[i] == ink_knob0[i]);
    for (i = 0; i < 8; i++)
        ck("h1: INK algorithm name and index",
           ink->algo[i] && !strcmp(ink->algo[i], ink_algos[i]) && ink->hidx[i] == i);
    const h1_inst_t *haunt = H1_INST[H1_HAUNT];
    static const char *const haunt_knobs[] = {"fog", "dread", "shiver", "depth"};
    static const char *const haunt_algos[] = {"seance", "crypt", "wraith", "static", "choir", "bells", "deep", "void"};
    static const uint8_t haunt_knob0[] = {35, 30, 20, 30};
    ck("h1: HAUNT's slot, names, clock and seed, no filter knob", H1_HAUNT == 8 && H1_NINST == 10 &&
       !strcmp(haunt->name, "haunt") && !strcmp(H1_INST_N[H1_HAUNT], "haunt") && haunt->nalgo == 8 &&
       haunt->cut_knob == -1 && haunt->res_knob == -1 && haunt->char_knob == -1 && haunt->clock && haunt->seed &&
       !haunt->last_init);
    for (i = 0; i < 4; i++)
        ck("h1: HAUNT knob name and default", !strcmp(haunt->knob[i], haunt_knobs[i]) && haunt->knob0[i] == haunt_knob0[i]);
    for (i = 0; i < 8; i++)
        ck("h1: HAUNT algorithm name and index",
           haunt->algo[i] && !strcmp(haunt->algo[i], haunt_algos[i]) && haunt->hidx[i] == i);
    const h1_inst_t *orbit = H1_INST[H1_ORBIT];
    static const char *const orbit_knobs[] = {"sweep", "spin", "shimmer", "gravity"};
    static const char *const orbit_algos[] = {"nebula", "drift", "pulsar", "comet", "quasar", "radio", "warp", "hole"};
    static const uint8_t orbit_knob0[] = {55, 30, 35, 15};
    ck("h1: ORBIT's slot, names, clocks and seed, no filter knob", H1_ORBIT == 9 && H1_NINST == 10 &&
       !strcmp(orbit->name, "orbit") && !strcmp(H1_INST_N[H1_ORBIT], "orbit") && orbit->nalgo == 8 &&
       orbit->cut_knob == -1 && orbit->res_knob == -1 && orbit->char_knob == -1 && orbit->clock && orbit->seed &&
       !orbit->last_init);
    for (i = 0; i < 4; i++)
        ck("h1: ORBIT knob name and default", !strcmp(orbit->knob[i], orbit_knobs[i]) && orbit->knob0[i] == orbit_knob0[i]);
    for (i = 0; i < 8; i++)
        ck("h1: ORBIT algorithm name and index",
           orbit->algo[i] && !strcmp(orbit->algo[i], orbit_algos[i]) && orbit->hidx[i] == i);
    printf("h1-match: %d cases rendered, %d checks%s\n", n, g_ck, g_bad ? ", FAILED" : "");
    return g_bad != 0;
}
