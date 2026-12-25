/* SPDX-License-Identifier: MPL-2.0 */
/* Fe_render: one Felucca-Engines patch, one phrase, one WAV — for the owner's ear (the round in
 * docs/superpowers/specs/2026-11-21-felucca-lofi-wheel-listen-design.md).
 *
 * Felucca-Engines' sources are included at build time and never copied here:
 *   FE=../Felucca-Engines cc -O2 -std=c99 -Ibuild/felucca -I$FE/src -o build/felucca/fe_render tools/fe_render.c
 * with the tables made by their own generator:
 *   python3 $FE/tools/gen_engine_tables.py --fs 44100 build/felucca/fe_tables.h
 *
 * This file is the host their src/felucca_engine.h documents: the types it needs before it, a voice, an ADSR,
 * the per-block modulation and the hooks. It is NOT their host (tests/fe_host.c): the ADSR times use our own
 * mapping (app/dsp/synth.c's env_seconds, 1 ms .. 10 s over 0..127) so that a listening row compares the
 * engines rather than two arbitrary envelope curves.
 *
 *   fe_render --engine LOFI --preset 1 --out x.wav "0:60:100:2000 2000:64:100:600"
 *   fe_render --engine LOFI --preset 0 --param 5=0 --param 6=0 --param 7=127 --out x.wav "0:60:100:600"
 *   fe_render --list
 *   fe_render --engine WHEEL --name "JAZZ PERC" --out x.wav "0:60:100:2000"
 * --param N=V writes one of the patch's eight parameters (E0..E7) after the preset is copied, and every value the
 * render played is printed in the patch line ("params 0 0 32 0 0 0 0 127") so a check can assert what it heard.
 * The phrase is t_ms:note:vel:len_ms, the grammar tools/render_par takes, so one string drives both sides.
 * Output is a 32-bit float WAV (mono in both channels) at their own scale: out[] / 32768. Float because a chord
 * of their voices passes 1.0 before any loudness match; the round's page owns the level.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NVOICE 8
#define NPART 1
#include "fe_tables.h"                 /* (FS, CTL, SINE, PITCH_OCT, SVF_G, TANH_Q15) — build/felucca */
#include "felucca_engine.h"            /* their src/ — the contract this host implements */

/* ------------------------------------------------------------- the host --- */
enum { P_ATK, P_REL, P_FTYPE, P_E0, P_E1, P_E2, P_E3, P_E4, P_E5, P_E6, P_E7, P_COUNT };
typedef struct track {
    int16_t p[P_COUNT];
    voice_t v[NVOICE];
} track_t;
static track_t trk[NPART];             /* (WHEEL finds its part as t - trk) */

#include "dsp.c"
#include "eng_analog.c"
#include "eng_lofi.c"
#include "eng_trio.c"
#include "eng_wheel.c"
#include "eng_noise.c"
#include "eng_phase.c"

static const struct { const char *name; const engine_t *e; } ENGS[] = {
    {"ANALOG", &ENG_ANALOG}, {"LOFI", &ENG_LOFI}, {"TRIO", &ENG_TRIO},
    {"WHEEL", &ENG_WHEEL},   {"NOISE", &ENG_NOISE}, {"PHASE", &ENG_PHASE},
};

#define Q24_FULL (1 << 24)
static int32_t g_env[4];               /* the patch's ATK DEC SUS REL, 0..127 (their preset bytes) */
static uint32_t g_age;

/* our own envelope times (app/dsp/synth.c: env_seconds, 1 ms .. 10 s over 0..127) */
static double env_secs(int v)
{
    double p = (double)v / 127.0;
    return p < 0.001 ? 0.001 : 0.001 * pow(2.0, p * 13.2877124);
}

/* one control tick (a block) of the ADSR, in Q24: attack linear to full, decay to the sustain, release to 0
 * (the shapes app/dsp/synth.c's env_step uses) */
static int32_t env_tick(voice_t *v, double atk_step, double dec_coef, int32_t sus, double rel_coef)
{
    if (!v->active)
        return 0;
    switch (v->stage) {
    case 1:                                    /* attack */
        v->env += (int32_t)(atk_step * Q24_FULL);
        if (v->env >= Q24_FULL) {
            v->env = Q24_FULL;
            v->stage = 2;
        }
        break;
    case 2:                                    /* decay, then sustain */
        v->env = sus + (int32_t)((double)(v->env - sus) * dec_coef);
        if (v->env <= sus + (Q24_FULL >> 8))
            v->env = sus;
        break;
    case 3:                                    /* release */
        v->env = (int32_t)((double)v->env * rel_coef);
        if (v->env < (Q24_FULL >> 8)) {
            v->env = 0;
            v->stage = 0;
            v->active = 0;
        }
        break;
    default:
        v->env = 0;
        break;
    }
    return v->env >> 9;                        /* Q15, as their amp hook wants */
}

/* ----------------------------------------------------------- the phrase --- */
typedef struct { long t; int on, note, vel; } ev_t;
#define MAX_EV 4096
static ev_t ev[MAX_EV];
static int nev;

static int ev_cmp(const void *a, const void *b)
{
    const ev_t *x = a, *y = b;
    if (x->t != y->t)
        return x->t < y->t ? -1 : 1;
    return x->on - y->on;                      /* (an off before an on at the same sample) */
}

static void parse_phrase(const char *s)
{
    const char *q = s;
    for (;;) {
        int t, note, vel, len, used = 0;
        long on, off;
        while (*q == ' ' || *q == '\t')
            q++;
        if (!*q)
            break;
        if (sscanf(q, "%d:%d:%d:%d%n", &t, &note, &vel, &len, &used) != 4 || used <= 0) {
            fprintf(stderr, "fe_render: an event is t_ms:note:vel:len_ms (at \"%s\")\n", q);
            exit(2);
        }
        q += used;
        if (nev + 2 > MAX_EV) {
            fprintf(stderr, "fe_render: too many events\n");
            exit(2);
        }
        on = (long)((double)t * FS / 1000.0);
        off = (long)((double)(t + len) * FS / 1000.0);
        ev[nev++] = (ev_t){on, 1, note, vel};
        ev[nev++] = (ev_t){off, 0, note, vel};
    }
}

/* a WAV header, then float samples */
static void write_wav(const char *path, const float *st, long frames)
{
    uint32_t data = (uint32_t)frames * 2u * 4u, riff = 36u + data, fmt = 16u, sz = 4u;
    uint16_t chan = 2, one = 1, bits = 32, align = 8, block = 8;
    uint32_t rate = (uint32_t)FS, byte_rate = (uint32_t)FS * 8u;
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "fe_render: cannot write %s\n", path);
        exit(2);
    }
    fwrite("RIFF", 1, 4, f), fwrite(&riff, 4, 1, f), fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt, 4, 1, f), fwrite(&one, 2, 1, f), fwrite(&chan, 2, 1, f), fwrite(&rate, 4, 1, f);
    fwrite(&byte_rate, 4, 1, f), fwrite(&align, 2, 1, f), fwrite(&bits, 2, 1, f);
    fwrite("fact", 1, 4, f), fwrite(&sz, 4, 1, f), fwrite(&data, 4, 1, f);
    fwrite("data", 1, 4, f), fwrite(&data, 4, 1, f);
    fwrite(st, sizeof(float) * 2u, (size_t)frames, f);
    fclose(f);
    (void)block;
}

int main(int argc, char **argv)
{
    const engine_t *e = 0;
    const char *out = 0, *phrase = 0, *want_name = 0;
    int param[8], want_preset = -1, a, i;
    track_t *t = &trk[0];
    int32_t acc[CTL];
    float *buf = 0;
    long cap = 0, total = 0, k;
    double atk_step, dec_coef, rel_coef;
    int32_t sus;
    int peak = 0;

    for (i = 0; i < 8; i++)
        param[i] = -1;                          /* (unset: the preset's own value plays) */

    for (a = 1; a < argc; a++) {
        const char *w = argv[a];
        if (!strcmp(w, "--list")) {
            for (i = 0; i < (int)(sizeof ENGS / sizeof ENGS[0]); i++) {
                uint32_t j;
                printf("%s", ENGS[i].name);
                for (j = 0; j < ENGS[i].e->npresets; j++)
                    printf("  %u=%s", j, ENGS[i].e->presets[j].name);
                printf("\n");
            }
            return 0;
        } else if (!strcmp(w, "--engine") && a + 1 < argc) {
            const char *n = argv[++a];
            for (i = 0; i < (int)(sizeof ENGS / sizeof ENGS[0]); i++)
                if (!strcmp(n, ENGS[i].name))
                    e = ENGS[i].e;
            if (!e) {
                fprintf(stderr, "fe_render: unknown engine %s (try --list)\n", n);
                return 2;
            }
        } else if (!strcmp(w, "--preset") && a + 1 < argc) {
            want_preset = atoi(argv[++a]);
        } else if (!strcmp(w, "--name") && a + 1 < argc) {
            want_name = argv[++a];
        } else if (!strcmp(w, "--param") && a + 1 < argc) {
            const char *kv = argv[++a], *eq = strchr(kv, '=');
            int n, v;
            if (!eq || eq - kv != 1 || kv[0] < '0' || kv[0] > '7') {
                fprintf(stderr, "fe_render: --param wants N=V, N one of E0..E7 (at \"%s\")\n", kv);
                return 2;
            }
            n = kv[0] - '0';
            v = atoi(eq + 1);
            if (v < 0 || v > 127) {
                fprintf(stderr, "fe_render: --param N=V takes V 0..127 (at \"%s\")\n", kv);
                return 2;
            }
            param[n] = v;
        } else if (!strcmp(w, "--out") && a + 1 < argc) {
            out = argv[++a];
        } else if (w[0] != '-') {
            phrase = w;                         /* (one argument may hold the whole phrase) */
        } else {
            fprintf(stderr, "fe_render: unknown option %s\n", w);
            return 2;
        }
    }
    if (!e || !out || !phrase) {
        fprintf(stderr, "usage: fe_render --engine NAME (--preset N | --name TEXT) [--param N=V ...] --out FILE "
                        "\"t:note:vel:len ...\"\n"
                        "       fe_render --list\n");
        return 2;
    }

    /* the patch: the engine's eight parameters, its envelope, its filter type */
    if (want_name) {
        uint32_t j;
        for (j = 0; j < e->npresets; j++)
            if (!strcmp(want_name, e->presets[j].name))
                want_preset = (int)j;
        if (want_preset < 0) {
            fprintf(stderr, "fe_render: %s has no preset \"%s\" (try --list)\n", e->name, want_name);
            return 2;
        }
    }
    if (want_preset < 0)
        want_preset = 0;
    if ((uint32_t)want_preset >= e->npresets) {
        fprintf(stderr, "fe_render: %s has %u presets\n", e->name, (unsigned)e->npresets);
        return 2;
    }
    memset(t, 0, sizeof *t);
    memset(drw_t, 0, sizeof drw_t);             /* (WHEEL's own state: from power-on) */
    memset(drw_v, 0, sizeof drw_v);
    {
        const preset_t *pr = &e->presets[want_preset];
        for (i = 0; i < 8; i++)
            t->p[P_E0 + i] = pr->e[i];
        t->p[P_ATK] = pr->env[0];
        t->p[P_REL] = pr->env[3];
        t->p[P_FTYPE] = 0;
        for (i = 0; i < 4; i++)
            g_env[i] = pr->env[i];
        for (i = 0; i < 8; i++)                 /* --param, after the preset: the eight bytes the render plays */
            if (param[i] >= 0)
                t->p[P_E0 + i] = (int16_t)param[i];
        printf("%s \"%s\" %u params", e->name, pr->name, (unsigned)want_preset);
        for (i = 0; i < 8; i++)
            printf(" %d", (int)t->p[P_E0 + i]);
        printf(" ");
    }
    atk_step = (double)CTL / (env_secs((int)g_env[0]) * (double)FS);
    dec_coef = exp(-6.9 * (double)CTL / (env_secs((int)g_env[1]) * (double)FS));
    rel_coef = exp(-6.9 * (double)CTL / (env_secs((int)g_env[3]) * (double)FS));
    sus = (int32_t)((double)g_env[2] / 127.0 * (double)Q24_FULL);

    parse_phrase(phrase);
    qsort(ev, (size_t)nev, sizeof ev[0], ev_cmp);

    /* render: a block at a time, the phrase's ons and offs as their sample comes */
    {
        int next = 0, sounding = 1;
        long hard = ev[nev - 1].t + (long)(6.0 * FS);
        while ((sounding || next < nev) && total < hard) {    /* (a gap is not the end of the phrase) */
            /* the events that fall in this block */
            while (next < nev && ev[next].t < total + CTL) {
                ev_t *x = &ev[next++];
                if (x->on) {
                    voice_t *v = 0;
                    int j;
                    for (j = 0; j < NVOICE; j++)
                        if (!t->v[j].active && (!v || t->v[j].age > v->age))
                            v = &t->v[j];
                    if (!v) {               /* all eight sound: the oldest gives way */
                        v = &t->v[0];
                        for (j = 1; j < NVOICE; j++)
                            if (t->v[j].age < v->age)
                                v = &t->v[j];
                    }
                    {
                        int sounding_now = v->active && v->stage != 0;
                        uint32_t ph0 = v->ph[0], ph1 = v->ph[1], ph2 = v->ph[2];
                        int32_t s[8];
                        memcpy(s, v->s, sizeof s);
                        v->note = (uint8_t)x->note;
                        v->vel = (uint8_t)x->vel;
                        v->gate = 1;
                        v->active = 1;
                        v->stage = 1;
                        v->age = ++g_age;
                        v->pitch16 = v->pitch_cur = (int32_t)x->note * 16;
                        v->fine = 0;
                        v->mvel = (uint8_t)x->vel;
                        v->mrnd = (int16_t)((v->age * 2654435761u) >> 16);
                        if (!sounding_now)
                            v->env = v->env_out = 0;
                        e->note_on(t, v);
                        if (sounding_now) { /* a retrigger keeps what the engine says it keeps */
                            uint32_t b;
                            v->ph[0] = ph0, v->ph[1] = ph1, v->ph[2] = ph2;
                            for (b = 0; b < 8u; b++)
                                if (b != 2u && b != 3u && (e->keep >> b & 1u))
                                    v->s[b] = s[b];
                        }
                    }
                } else {
                    int j;
                    for (j = 0; j < NVOICE; j++)
                        if (t->v[j].active && t->v[j].gate && t->v[j].note == x->note) {
                            t->v[j].gate = 0;
                            t->v[j].stage = 3;
                        }
                }
            }
            if (e->block)
                e->block(t);
            memset(acc, 0, sizeof acc);
            sounding = 0;
            for (i = 0; i < NVOICE; i++) {
                voice_t *v = &t->v[i];
                vmod_t m;
                int32_t amp;
                uint32_t base;
                if (!v->active)
                    continue;
                amp = env_tick(v, atk_step, dec_coef, sus, rel_coef);
                if (e->amp)
                    amp = e->amp(t, v, amp);
                if (!v->active) {
                    v->env_out = 0;
                    continue;
                }
                sounding = 1;
                base = pitch_inc((uint32_t)clamp(v->pitch16, 0, 2047));
                memset(&m, 0, sizeof m);
                m.inc = base + (uint32_t)((int32_t)(base >> 12) * v->fine);
                m.pitch16 = v->pitch16;
                m.amp0 = v->env_out;
                m.amp1 = amp;
                m.envq15 = amp;
                m.cutoff = 0;                              /* the engines add these to their own patch's */
                m.shape = (int32_t)64 << 8;                /* parameters: 0 and 64<<8 are no modulation */
                v->env_out = amp;
                e->render(t, v, acc, CTL, &m);
            }
            if (total + CTL > cap) {
                cap = cap ? cap * 2 : 65536;
                buf = realloc(buf, (size_t)cap * 2u * sizeof(float));
                if (!buf) {
                    fprintf(stderr, "fe_render: out of memory\n");
                    return 2;
                }
            }
            for (k = 0; k < CTL; k++) {
                float x = (float)acc[k] * (1.0f / 32768.0f);
                if (acc[k] > peak)
                    peak = acc[k];
                else if (-acc[k] > peak)
                    peak = -acc[k];
                buf[total * 2 + 0] = x;
                buf[total * 2 + 1] = x;
                total++;
            }
        }
    }

    write_wav(out, buf, total);
    printf("%ld %.3f s peak %.1f dBFS\n", total, (double)total / (double)FS,
           peak > 0 ? 20.0 * log10((double)peak / 32768.0) : -99.0);
    free(buf);
    return 0;
}
