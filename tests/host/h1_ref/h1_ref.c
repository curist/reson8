/* SPDX-License-Identifier: MPL-2.0 */
/* The h1 gate's reference: h1's own TIDE, KNOT, PIP, LAVA, TURBO, KOI, URCHIN, INK, HAUNT and ORBIT (h1/, copied unchanged
 * from h1 c7734d9) played through cases.txt, each case's samples written to OUT/<name>.f32. h1's synth.c is not linked (its
 * engine, sequencer and state are not the kernel's): this driver does what its voice path does for one voice
 * (synth.c:1594 block, :281 note, :1653-1678 voice_block), and holds the one thing of synth.c the kernels read, the
 * sine table, built by h1's own dsp_init (synth.c:127-131, copied below). KOI's water (its post, SINK) is run on the
 * voice's block after each render, as the port runs it inside the voice (the KOI plan, 2026-12-09-h1-koi.md): h1's post
 * filters l and r, r a copy that is thrown away; PIP's post is our Character, never the kernel's, and is not run.
 * URCHIN has neither of those — no post, no clock, no state of its own beyond the voice — so its row is h1's render
 * alone; INK has no post and no clock either, but its ink_last (where the next stroke slides from) is a file static
 * that carries between the cases one process plays, so ink_reset() puts it back at h1's 60 before each INK case
 * (patches/ink-reset.patch); HAUNT's hum_ph is another, and haunt_reset() puts it back at 0; ORBIT's
 * two clocks are too, and orbit_reset() sets them: at 0, or a 'late' row's riser at H1C_LATE_AT, just under its turn. An 'off@F' row's gate is 0 from frame F on (h1's voice_off); an 'algo@F A' row's block
 * at frame F is algorithm A's and a warm note() goes in after it. PIP's picture names two things of h1's main loop
 * (opt[], eng_post: its hidden one-up cue) and INK's reads st, h1's one global state (core/h1.c, which this does not
 * link), all defined below only so they link: nothing calls a picture here.
 *   build/host/h1_ref CASES OUT */
#include "h1/internal.h"
#include "h1/dsp.h"
#include "cases.h"

f32 sin_tab[SIN_N + 1];

void dsp_init(void)                              /* (h1 c7734d9 core/synth.c:127-131) */
{
    int i;
    for (i = 0; i <= SIN_N; i++)
        sin_tab[i] = sin_turns((f32)i / (f32)SIN_N);
}

uint8_t opt[NOPT];                               /* (PIP's picture reads them; the picture never runs here) */
H1State st;                                      /* (INK's picture reads it; h1's, defined in core/h1.c, not linked:
                                                  * the picture never runs here) */
void eng_post(int type, int a) { (void)type; (void)a; }
void pip_reset(void);                            /* (patches/pip-reset.patch: PIP's instrument-wide state from zero) */

void lava_reset(void);
void turbo_reset(void);
void koi_reset(void);                            /* (patches/koi-reset.patch: SINK's water from zero) */
void ink_reset(void);                            /* (patches/ink-reset.patch: INK's stroke start at h1's 60) */
void haunt_reset(void);                          /* (patches/haunt-reset.patch: HAUNT's hum from its start) */
void orbit_reset(f32 rise);                      /* (patches/orbit-reset.patch: ORBIT's clocks, the riser's at rise) */

static const InstDef *const REF[] = {&inst_tide, &inst_knot, &inst_pip, &inst_lava, &inst_turbo, &inst_koi,
                                     &inst_urchin, &inst_ink, &inst_haunt, &inst_orbit};

static void play(const h1c_t *c, f32 *out)
{
    const InstDef *d = REF[c->inst];
    Voice v;
    Blk b;
    int f, i;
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
    for (f = 0; f < c->frames; f += CTRL) {
        int at_note = f == 0 || ((c->ev == H1C_RETRIG || c->ev == H1C_ALGO) && f == c->ev_at);
        if (c->ev == H1C_KNOBS && f == c->ev_at)
            for (i = 0; i < 4; i++)
                b.k[i] = (f32)c->ek[i] * (1.0f / 127.0f);
        if (c->ev == H1C_ALGO && f == c->ev_at)
            b.algo = c->ek[0];                   /* (before block(): the parameters block() derives are the new one's) */
        if (c->ev == H1C_OFF && f == c->ev_at)
            v.gate = 0;
        b.step = (f32)CTRL * b.isr;
        d->block(&b);
        if (at_note) {
            if (f) {                             /* (a retrigger or an algo@ draws r1 and r2 again, as h1's voice_on does at
                                                  * every note: the row's pair, swapped) */
                v.r1 = c->r2;
                v.r2 = c->r1;
            }
            v.gate = 1;
            v.age = 0.0f;
            d->note(&v, &b);
        }
        d->render(&v, &b, out + f, CTRL);
        if (c->inst == 5) {                      /* KOI: its water on the voice's block */
            f32 r[CTRL];
            memcpy(r, out + f, sizeof r);
            d->post(&b, out + f, r, CTRL);
        }
        v.age += (f32)CTRL * b.isr;
        v.env = 1.0f;                            /* (held: the kernels read env only at a note) */
    }
}

int main(int argc, char **argv)
{
    static h1c_t rows[H1C_MAX];
    static f32 out[H1C_FRAMES];
    int n, i;
    if (argc != 3) {
        fprintf(stderr, "usage: h1_ref CASES OUT\n");
        return 2;
    }
    n = h1c_read(argv[1], rows, H1C_MAX);
    if (n < 0)
        return 1;
    dsp_init();
    for (i = 0; i < n; i++) {
        if (rows[i].inst < 0 || rows[i].inst >= (int)(sizeof REF / sizeof REF[0]) ||
            rows[i].algo < 0 || rows[i].algo >= NALGO || !REF[rows[i].inst]->algo[rows[i].algo] ||
            (rows[i].ev == H1C_ALGO &&
             (rows[i].ek[0] < 0 || rows[i].ek[0] >= NALGO || !REF[rows[i].inst]->algo[rows[i].ek[0]]))) {
            fprintf(stderr, "h1-ref: %s: no such instrument or algorithm\n", rows[i].name);
            return 1;
        }
        if (rows[i].inst == 2)                   /* (h1's pwm_ph is a file static: a case starts from a fresh h1) */
            pip_reset();
        if (rows[i].inst == 3)
            lava_reset();
        if (rows[i].inst == 4)
            turbo_reset();
        if (rows[i].inst == 5)
            koi_reset();
        if (rows[i].inst == 7)                   /* (h1's ink_last is a file static: a case starts from a fresh h1,
                                                  * its stroke at 60) */
            ink_reset();
        if (rows[i].inst == 8)
            haunt_reset();
        if (rows[i].inst == 9)
            orbit_reset(rows[i].ev == H1C_LATE ? H1C_LATE_AT : 0.0f);
        play(&rows[i], out);
        if (h1c_write(argv[2], &rows[i], out))
            return 1;
    }
    printf("h1-ref: %d cases rendered\n", n);
    return 0;
}
