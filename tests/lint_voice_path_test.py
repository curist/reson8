#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_voice_path.py: the voice path and the sink own by parameter (voice-path ownership spec, own 6).

Fixtures are small trees (app/dsp/*.c, *.h), each holding one rule. Rule 1: a closure naming an unlisted global fails --
read, write, address, through an object-like macro, in a callee two calls down; a REASONED name in a function its entry
does not list fails; a const table passes; a stale REASONED entry fails; the XY_VPROF 1 pass sees a probe arm's global
the device's pass does not; voice_render naming synth_vblk fails (8c removed its entry), and naming fq_flag (8d: the
core context carries it), directly or through fq_rng_end, whose entry excuses the sink stage alone; hy_run calling
hyb_lookup fails as naming the registry, and eng_chunk naming synth_wt (8e: the plan carries both); the sink's inner
function (bus_post) naming scope_was fails, and calling fq_rng_end with no entry (8f: its core context carries both,
fq_rng_end_at). Rule 2: a
non-const trk_plan_t *, a synth_t in the closure, a non-const pointer member of trk_plan_t and the plan handed to a
non-const parameter fail; a sink root that is no public wrapper naming synth_t fails. Rule 3: a const-dropping cast,
one through void * and one through a const void * local fail. Rule 4: a host-only global without HOST_INSTR fails and with it passes (the bare
__attribute spelling too, never the double-underscore one); one defined only under SYNTH_COUNT or AUDIT_ON, and a
host-only function-scope static, fail; a #ifdef PLAT_HOST ... #else pair passes without the mark and fails with it;
HOST_DATA's names pass, a stale one fails. The machinery: an unlisted pointer call, an unlisted bodiless callee, two
visible definitions, unbalanced braces and a reasonless waiver each fail; the h1 instruments' pointers and the core
context's clock (co->clk(), on a core_own_t) are followed, the clock through a local or another receiver is not. The callee is the whole postfix expression before a call's `(`: a generated matrix spells six
callee forms (a direct name, ->render on an h1_inst_t, an unlisted member pointer, a typed POINTER_CALLS name, an index,
a call's result) through 27 wrappers (parentheses, casts, * and &, an index after any of them, a conditional, a comma, a
further call) in four positions, the followable ones with a clean and a dirty target.

SHAPES lists every fault shape of Task 8's hunt (task-8-report.md's table), its reviews' F1-F16 (the reviewer's
planted list; the misses are task-8-findings-r1.md's), round 2's N1-N5 and round 3's headings (E1-E3, m1-m4;
progress.md 2026-12-11), and own 6-7's named shapes, each with what catches it: "rule N" -- its fixture runs here and
must fail with that rule; "audit: <plant>" -- the plant must stand in tests/host/audit_self_test.c (own 7: a shape that
names no global is caught by the memory it touches); "pending 8c|8d|8f" -- a wrong-context shape whose context does not
exist yet, failing here once its task is in LANDED (each later task extends LANDED and moves its entries to their
plants). Round 3's m1 (a false positive of the old member tracking) and m4 (a message) are no fault shapes.

Then the tree passes, and one copy of it carrying four mutations fails, naming each: voice_render writing scope_f, voice_chunk taking a non-const
plan, voice_render writing synth_vown[0].blk (the voice's own state, reached only through v->own: 8c), voice_render
writing synth_vworst[0][0] (the core's own, reached only through its core context: 8d). And the hand-over by type
(8f): a copy of synth.c compiles -fsyntax-only -DPLAT_HOST, and with kit_slots writing its sink's bus_tail it does
not, with the const diagnostic.

  uv run --no-project python tests/lint_voice_path_test.py
"""
import contextlib
import io
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import lint_voice_path  # noqa: E402

LANDED = ("8a", "8b", "8c", "8d", "8e", "8f")                         # the ownership tasks in the tree: each later one adds its own

HEAD = """\
#include <stdint.h>
extern uint32_t shared_count;
extern float vp_buf[16];
extern int16_t *vp_ptr;
typedef struct {
    int16_t *buf;
    float arr[4];
    int n;
} vp_g_t;
extern vp_g_t vp_g;
extern volatile uint32_t vp_prof[2][16];
static void vp_fill(float *d, int k)
{
    d[0] = (float)k;
}
static void vp_fill16(int16_t *d, int k)
{
    d[0] = (int16_t)k;
}
"""
ROOT_FN = """\
void voice_render(const synth_plan_t *restrict pl, voice_t *restrict v, int core, float (*restrict pair)[64],
                  uint32_t n)
{
    float *const l = pair[0], *const r = pair[1];
    uint32_t i;
    for (i = 0; i < n; i++) {
        l[i] = 0.0f;
        r[i] += pl->goff[0];
    }
    v->pos = (uint16_t)(v->pos + n);
%s
}
"""
L0 = HEAD.count("\n")                               # the lines before a fixture's `before`


def synth(body="", before=""):
    return {"app/dsp/synth.c": HEAD + before + ROOT_FN % body}


H1 = {"app/dsp/h1/h1_inst.h": "typedef struct {\n    const char *name;\n    void (*seed)(void *par);\n"
                              "    void (*render)(void *par, float *out, int n);\n} h1_inst_t;\n",
      "app/dsp/h1/tide.c": '#include "h1_inst.h"\nextern int shared_count;\n'
                           "static void tide_render(void *par, float *out, int n)\n{\n    out[0] = 0.0f;\n%s}\n"
                           'const h1_inst_t h1_tide = {\n    "tide", 0, tide_render,\n};\n'}


def h1(call, inst=""):
    return {**H1, "app/dsp/h1/tide.c": H1["app/dsp/h1/tide.c"] % inst,
            "app/dsp/synth.c": '#include "h1/h1_inst.h"\n' + HEAD + ROOT_FN % ("    const h1_inst_t *in = v->in;\n"
                                                                               + call)}


# the sink's inner function (own 5: bus_post, as the public wrapper hands it the track's plan, sink and slots, and the
# core's context, and names no synth_t)
SINK = HEAD + """\
typedef struct {
    float *l, *r;
    int q;
} fq_sink_t;
typedef struct {
    float (*bus)[64];
    float *was;
    volatile uint8_t *fq;
} sink_core_t;
extern float scope_was[2][64];
static void bus_post(const trk_plan_t *tp, trk_sink_t *tk, uint8_t (*sl)[64], const fq_sink_t *k,
                     const sink_core_t *x, int n)
{
    float *const l = k->l;
    int w, j;
    float *bl = x->bus[0];
    float *was = x->was;
    for (w = tk->bus_tail; w < 2; w++)
        efx_slot_run((efx_slot_t *)(void *)sl[w], bl, n);
    for (j = 0; j < n; j++) {
        l[j] += bl[j] * tp->bus_lev;
        was[j] = l[j];
    }
%s
}
"""
FX = "#define HOST_INSTR __attribute((section(\"__HOST_INSTR,__instr\")))\n"


def fx(text):
    return {**synth(), "app/dsp/fx.c": FX + text}


# (the shape, what catches it, the fixture for a "rule N": synth()'s (body, before), or a tree)
VP = "static void vp_bump(void)\n{\n    shared_count++;\n}\n"
SHAPES = (
    # Task 8's hunt (task-8-report.md, the addendum's table)
    ("hunt: a write through a pointer chain (v->x->y = ...)", "audit: unlisted_global", None),
    ("hunt: a write through a pointer member (v->dl[0] = ...)", "audit: unlisted_global", None),
    ("hunt: the plan's member written through a cast (((float *)pl->goff)[0] = 1)", "rule 3",
     ("    ((float *)pl->goff)[0] = 1.0f;", "")),
    ("hunt: *p++ = 0 through a local pointed at another core's counters", "audit: other_core_prof", None),
    ("hunt: *efx_pool++ = 0 (a global pointer)", "rule 1", ("    *efx_pool++ = 0;", "extern int16_t *efx_pool;\n")),
    ("hunt: __builtin_memset / __builtin_memcpy into a global", "rule 1",
     ("    __builtin_memset(vp_buf, 0, sizeof vp_buf);", "")),
    ("hunt: memset (libc, no body)", "rule 1", ("    memset(l, 0, 16);", "")),
    ("hunt: *(g + 3) += 1", "rule 1", ("    *(vp_buf + 3) += 1.0f;", "")),
    ("hunt: a function-like macro lvalue (VP_SLOT(0) = 1)", "rule 1",
     ("    VP_SLOT(0) = 1.0f;", "#define VP_SLOT(i) vp_buf[i]\n")),
    ("hunt: an object-like macro lvalue (VP_ROW[0]++)", "rule 1", ("    VP_ROW[0]++;", "#define VP_ROW vp_prof[1]\n")),
    ("hunt: a static local in a static inline header function", "rule 1",
     {"app/dsp/qs.h": "static inline float qs(float x)\n{\n    static float last;\n    last = x;\n    return x;\n}\n",
      "app/dsp/synth.c": '#include "qs.h"\n' + HEAD + ROOT_FN % "    v->x = qs(1.0f);"}),
    ("hunt: a file-scope static of another file written from its function", "rule 1",
     {"app/dsp/hybrid.c": "static float hy_tab[4];\nvoid hy_touch(void)\n{\n    hy_tab[0] = 1.0f;\n}\n",
      **synth("    hy_touch();", "void hy_touch(void);\n")}),
    ("hunt: a write in the second core's arm (if (core != 0))", "rule 1",
     ("    if (core != 0)\n        shared_count++;", "")),
    ("hunt: a global written in a callee only the second core calls", "rule 1",
     ("    if (core)\n        vp_bump();", VP)),
    ("hunt: int k = core; g[k][0]++ (the index from a copy)", "audit: other_core_prof", None),
    ("hunt: the index moved between an alias and its write", "audit: other_core_prof", None),
    ("hunt: the plan through const void * and back to (trk_plan_t *)", "rule 3",
     ("    const void *cv = &pl->t[0];\n    trk_plan_t *t = (trk_plan_t *)cv;\n    t->x = 1.0f;", "")),
    ("hunt: the plan through (float *)(uintptr_t)pl", "rule 3",
     ("    float *q = (float *)(uintptr_t)pl;\n    q[0] = 0;", "")),
    ("hunt: a write to a literal address", "rule 1", ("    *(volatile uint32_t *)0x1e00000u = 1u;", "")),
    ("hunt: inline assembly", "rule 1", ('    __asm__ volatile("" ::: "memory");', "")),
    ("hunt: an offset before a global pointer argument (1 + efx_pool)", "rule 1",
     ("    vp_fill16(1 + vp_ptr, 4);", "")),
    ("hunt: a struct copy into a global", "rule 1", ("    vp_g_t t = {0};\n    vp_g = t;", "")),
    ("hunt: t = g[0] = 0 (another voice's index, chained)", "audit: other_voice_state", None),
    ("hunt: *(core ? &g[1] : &g[2]) = 0 (another voice's index)", "audit: other_voice_state", None),
    ("hunt: a global array of pointers (g_rows[0][1] = 0)", "rule 1",
     ("    g_rows[0][1] = 0.0f;", "extern float *g_rows[2];\n")),
    ("hunt: a local from a call returning another voice's vx row", "audit: other_voice_row", None),
    ("hunt: a ternary alias w = core ? (uint8_t *)v : vx[0]", "audit: other_voice_row", None),
    ("hunt: an alias of an alias (a2 = a1 + 4)", "rule 1",
     ("    float *a1 = vp_buf;\n    float *a2 = a1 + 4;\n    a2[0] = 0.0f;", "")),
    ("hunt: an alias assigned in a for head", "rule 1",
     ("    float *p;\n    for (p = vp_buf; p < vp_buf + 2; p++)\n        *p = 0.0f;", "")),
    ("hunt: a global struct's scalar member", "rule 1", ("    vp_g.n = 1;", "")),
    ("hunt: the index through a macro (g[VP_CORE])", "audit: other_core_prof", None),
    ("hunt: a write inside sizeof", "rule 1", ("    v->x = (float)sizeof(shared_count = 1);", "")),
    ("hunt: the sink handing its synth_t to a helper that writes another track", "audit: other_track_sink", None),
    ("hunt: the sink binding o = &s->tk[(trk + 1) & 7]", "audit: other_track_sink", None),
    # Task 8's first fixtures (f95b4e46)
    ("task 8: a function-scope static's ++ in a callee", "rule 1",
     ("    count(v);", "static void count(voice_t *v)\n{\n    static int seen;\n    seen++;\n    v->pos = 0;\n}\n")),
    ("task 8: a listed global at another voice's index (synth_vblk[0])", "audit: other_voice_state", None),
    ("task 8: a local pointed at another core's counters", "audit: other_core_prof", None),
    ("task 8: a non-const trk_plan_t *", "rule 2",
     ("    v->x = tp_read(&pl->t[0]);", "static float tp_read(trk_plan_t *tp)\n{\n    return tp->x;\n}\n")),
    ("task 8: a synth_t in the closure", "rule 2",
     ("    v->x = peek(0);", "static float peek(const synth_t *s)\n{\n    return s ? 1.0f : 0.0f;\n}\n")),
    ("task 8: a write in #if XY_VPROF's #else arm (the device's)", "rule 1",
     ("#if XY_VPROF\n    v->x = 0;\n#else\n    shared_count++;\n#endif", "")),
    ("task 8: a write inside an expanded macro", "rule 1",
     ("    BUMP(n);", "#define BUMP(x) do { shared_count += (x); } while (0)\n")),
    ("task 8: a global returned as a pointer at another voice's index", "audit: other_voice_row", None),
    ("task 8: a write through the plan's pointer member", "rule 2",
     ("", "typedef struct {\n    float *buf;\n} trk_plan_t;\n")),
    ("task 8: the sink writing another track's trk_sink_t", "audit: other_track_sink", None),
    ("task 8: the sink running another track's slot", "audit: other_track_sink", None),
    ("task 8: the sink writing a global no list names", "rule 1", "sink"),
    # the reviews: round 1's planted F1-F16
    ("F1: a decaying global array to a writing callee", "rule 1", ("    vp_fill(vp_buf, 4);", "")),
    ("F2: a local alias of global + offset to a writing callee", "rule 1",
     ("    float *p = vp_buf + 8;\n    vp_fill(p, 4);", "")),
    ("F3: a static written in a helper (no arguments)", "rule 1", ("    vp_bump();", VP)),
    ("F4: a global pointer handed to a writer", "rule 1", ("    vp_fill16(vp_ptr, 4);", "")),
    ("F5: a global struct's pointer member handed to a writer", "rule 1", ("    vp_fill16(vp_g.buf, 4);", "")),
    ("F6: a write through a helper returning a global's pointer member", "rule 1",
     ("    vp_get()[0] = 1;", "static int16_t *vp_get(void)\n{\n    return vp_g.buf;\n}\n")),
    ("F7: a callee looping vi over every voice", "audit: other_voice_state", None),
    ("F8: an alias reassigned to the other core's row", "audit: other_core_prof", None),
    ("F9: the root's own prof reassigned to core 0's", "audit: other_core_prof", None),
    ("F10: a global array to a forwarding parameter, two hops", "rule 1",
     ("    vp_fwd(vp_buf);", "static void vp_fwd(float *x)\n{\n    vp_fill(x, 2);\n}\n")),
    ("F11: a global struct's member array element", "rule 1", ("    vp_g.arr[0] = 1.0f;", "")),
    ("F12: another voice's index by arithmetic (g[vi ^ 1])", "audit: other_voice_state", None),
    ("F13: memcpy into a global", "rule 1", ("    __builtin_memcpy(vp_buf, l, 16);", "")),
    ("F14: a const cast of a global through a pointer local", "rule 3",
     ("    const float *c = TAB;\n    ((float *)c)[0] = 1.0f;", "static const float TAB[4] = {0};\n")),
    ("F15: a write to the other core's pair", "audit: other_core_pair", None),
    ("F16: a global handed to an h1 instrument's non-const parameter", "rule 1",
     h1("    in->render(&vp_buf, l, (int)n);")),
    # round 2 (task-8-findings-r2.md)
    ("N1: v - 2 handed to a callee that writes the voice's state", "audit: other_voice", None),
    ("N1: the core looped in a callee (another core's scratch)", "audit: other_core_prof", None),
    ("N2: a local bound from a pointer member, written through", "audit: unlisted_global", None),
    ("N4: a write in an h1 instrument reached through (*in).render", "rule 1",
     h1("    (*in).render(v->par, l, (int)n);", "    shared_count++;\n")),
    ("N5: a brace-initialised array of aliases at the other core's row", "audit: other_core_prof", None),
    # round 3's headings (progress.md 2026-12-11)
    ("E1: the tap handed another core's synth_tap (the wrong tap)", "audit: sink_ctx_wrong_core", None),
    ("E2: another voice handed to a callee (v + 1)", "audit: other_voice", None),
    ("E2: another core handed to a callee (1, !core)", "audit: core_ctx_wrong", None),
    ("E3: a pointer member handed to a writing callee (wr(v->dl))", "audit: unlisted_global", None),
    ("m2: a brace-initialised array of a pointer member", "audit: unlisted_global", None),
    ("m3: a mixed ?: of a pointer member and a global", "audit: unlisted_global", None),
    # own 6-7's named shapes
    ("own: pointer arithmetic walking into the other core's row", "audit: other_core_prof", None),
    ("own: another core's limit flag (fq_flag[1 - c])", "audit: other_core_flag", None),
    ("own: another voice's sample cache", "audit: other_voice_cache", None),
    ("own: the plan written", "audit: plan", None),
    ("own: the voice writing the sinks k", "audit: voice_writes_k", None),
    ("own: another track's slot run after a pool reset", "audit: other_track_run_stale", None),
    ("own: a slot rebound to another track's run inside its bracket", "audit: other_track_run_rebound", None),
    ("own: a voice context built for the wrong voice", "audit: voice_own_swapped", None),
    ("own: a core context built for the wrong core", "audit: core_ctx_wrong", None),
    ("own: a sink context built for the wrong core", "audit: sink_ctx_wrong_core", None),
    ("own: a sink context built for the wrong track", "audit: sink_ctx_wrong_trk", None),
)


def tree(files):
    d = Path(tempfile.mkdtemp(prefix="lint_vp_"))
    for rel, text in files.items():
        p = d / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)
    return d


def lint(files, voice=("voice_render",), sink=(), **kw):
    d = tree(files)
    try:
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = lint_voice_path.run(d, voice, sink, **{"reasoned": (), "host_data": (), **kw})
        return rc, out.getvalue()
    finally:
        shutil.rmtree(d)


bad = 0


def expect(name, files, fails, has=(), voice=("voice_render",), sink=(), **kw):
    """fails: 1 when the lint must fail; has: strings the output must contain"""
    global bad
    rc, out = lint(files, voice, sink, **kw)
    ok = (rc != 0) == bool(fails) and all(h in out for h in has)
    print(f"  {'ok' if ok else 'FAIL'}   {name}")
    if not ok:
        bad += 1
        print("    rc", rc, "output:\n    " + out.replace("\n", "\n    "))


def at(k):
    """synth()'s line k of `before` (1-based) as a file:line prefix"""
    return f"app/dsp/synth.c:{L0 + k}:"


def main():
    global bad
    body = L0 + 11                                   # ROOT_FN's first line of `body`, with no `before`
    # rule 1
    expect("a clean voice_render passes", synth(), 0)
    expect("rule 1: a read of an unlisted global fails", synth("    v->x = (float)shared_count;"), 1,
           (f"app/dsp/synth.c:{body}: voice_render: rule 1: names shared_count",))
    expect("rule 1: a write fails", synth("    shared_count++;"), 1, ("voice_render: rule 1: names shared_count",))
    expect("rule 1: an address fails", synth("    vp_fill(&vp_buf[2], 1);"), 1, ("rule 1: names vp_buf",))
    expect("rule 1: an object-like macro naming it fails",
           synth("    v->x = (float)COUNT;", "#define COUNT shared_count\n"), 1,
           ("voice_render: rule 1: names shared_count", "through the macro COUNT"))
    expect("rule 1: a callee two calls down naming it fails",
           synth("    a1(v);", "static void b1(voice_t *v)\n{\n    v->x = (float)shared_count;\n}\n"
                                "static void a1(voice_t *v)\n{\n    b1(v);\n}\n"), 1,
           (at(3) + " b1: rule 1: names shared_count",))
    mine = (("shared_count", ("voice_render",), "a fixture's reason", None),)
    expect("rule 1: a REASONED name in its listed function passes", synth("    shared_count++;"), 0, reasoned=mine)
    expect("rule 1: a REASONED name in a function its entry does not list fails",
           synth("    shared_count++;\n    peek(v);", "static void peek(voice_t *v)\n{\n    v->x = (float)shared_count;"
                                                    "\n}\n"), 1,
           (at(3) + " peek: rule 1: names shared_count", "REASONED lists it in voice_render only"), reasoned=mine)
    expect("rule 1: a const table passes",
           synth("    v->x = TAB[v->pos & 3u];", "static const float TAB[4] = {0.0f, 1.0f, 2.0f, 3.0f};\n"), 0)
    expect("rule 1: a non-const table fails",
           synth("    v->x = TAB[v->pos & 3u];", "static float TAB[4] = {0.0f, 1.0f, 2.0f, 3.0f};\n"), 1,
           ("rule 1: names TAB",))
    expect("rule 1: a function pointer named (called) fails",
           synth("    v->t = clk ? clk() : 0u;", "extern uint32_t (*clk)(void);\n"), 1, ("rule 1: names clk",))
    vblk = tuple(e for e in lint_voice_path.REASONED if e[0] == "synth_vblk")
    expect("rule 1: voice_render naming synth_vblk fails as unlisted (voice_own_t carries it: 8c)",
           synth("    synth_vblk[v->pos & 15u] += n;", "extern volatile uint32_t synth_vblk[16];\n"), 1,
           ("voice_render: rule 1: names synth_vblk",), reasoned=vblk)
    fqf = (("fq_flag", ("fq_rng_end",), "a fixture's: the flag by the core's number", None),)   # (8d's entry, gone in 8f)
    fqc = {"fq_flag": "sink"}
    expect("rule 1: voice_render naming fq_flag fails (the core context carries it: 8d)",
           synth("    fq_flag[core != 0] = 1u;", "extern volatile uint8_t fq_flag[2];\n"), 1,
           ("voice_render: rule 1: names fq_flag", "REASONED lists it in fq_rng_end only"), reasoned=fqf,
           reasoned_closure=fqc)
    fqe = ("typedef struct {\n    int32_t hi, lo;\n} fq_rng_t;\nextern volatile uint8_t fq_flag[2];\n"
           "static inline void fq_rng_end(const fq_rng_t *g, int core)\n{\n    if (g->hi > 1)\n"
           "        fq_flag[core != 0] = 1u;\n}\n")
    expect("rule 1: voice_render calling fq_rng_end(&g, 1) fails (its REASONED entry is the sink's alone: 8d)",
           synth("    fq_rng_t g = {0, 0};\n    fq_rng_end(&g, 1);", fqe), 1,
           ("fq_rng_end: rule 1: names fq_flag", "for the sink stage only"), reasoned=fqf, reasoned_closure=fqc)
    hyb = tuple(e for e in lint_voice_path.REASONED if e[0].startswith("hyb_") and "hyb_lookup" in e[1])
    hyl = ("typedef struct {\n    int nz;\n} hyb_set_t;\nextern hyb_set_t hyb_instr[8];\n"
           "extern volatile uint8_t hyb_instr_on[8];\n"
           "static const hyb_set_t *hyb_lookup(int identity)\n{\n    int slot = identity - 2;\n"
           "    return slot >= 0 && slot < 8 && hyb_instr_on[slot] == 1 ? &hyb_instr[slot] : 0;\n}\n"
           "static void hy_run(voice_t *v)\n{\n    const hyb_set_t *s = hyb_lookup(1 + (int)v->x);\n"
           "    v->x = s ? (float)s->nz : 0.0f;\n}\n")
    expect("rule 1: hy_run calling hyb_lookup fails as naming the registry (the set-up's table carries it: 8e)",
           synth("    hy_run(v);", hyl), 1, ("hyb_lookup: rule 1: names hyb_instr",), reasoned=hyb)
    wt = tuple(e for e in lint_voice_path.REASONED if e[0] == "synth_wt")
    expect("rule 1: eng_chunk naming synth_wt fails (the plan latches it: 8e)",
           synth("    eng_chunk(v);", "extern const int8_t *volatile synth_wt;\nstatic void eng_chunk(voice_t *v)\n"
                                       "{\n    v->x = (float)synth_wt[0];\n}\n"), 1,
           ("eng_chunk: rule 1: names synth_wt",), reasoned=wt)
    expect("rule 1: the sink calling fq_rng_end passes (a REASONED entry the sink's alone)",
           {"app/dsp/synth.c": fqe + SINK % "    fq_rng_t g = {0, 0};\n    fq_rng_end(&g, 0);"}, 0, voice=(),
           sink=("bus_post",), reasoned=fqf, reasoned_closure=fqc)
    expect("rule 1: the sink calling fq_rng_end fails with no entry (8f: the context's flag, fq_rng_end_at)",
           {"app/dsp/synth.c": fqe + SINK % "    fq_rng_t g = {0, 0};\n    fq_rng_end(&g, 0);"}, 1,
           ("fq_rng_end: rule 1: names fq_flag",), voice=(), sink=("bus_post",))
    expect("rule 1: scope_was named in the sink's inner function fails (8f: the core context carries it)",
           {"app/dsp/synth.c": SINK % "    scope_was[0][0] = l[0];"}, 1, ("bus_post: rule 1: names scope_was",),
           voice=(), sink=("bus_post",))
    expect("rule 1: a stale REASONED entry fails", synth(), 1, ("gone in voice_render", "stale"),
           reasoned=(("gone", ("voice_render",), "a fixture's reason", "8c"),))
    expect("rule 1: a REASONED entry with no reason fails", synth("    shared_count++;"), 1, ("wants a reason",),
           reasoned=(("shared_count", ("voice_render",), "", None),))
    expect("rule 1: the XY_VPROF 1 pass sees a probe arm's global the device's does not",
           synth("#if XY_VPROF\n    shared_count++;\n#endif"), 1, ("rule 1: names shared_count", "[XY_VPROF 1]"))
    expect("rule 1: a host arm's global is no part of either view",
           synth("#ifdef PLAT_HOST\n    shared_count++;\n#endif"), 0)
    expect("rule 1: a local shadowing a global's name passes", synth("    uint32_t shared_count = n;\n"
                                                                     "    v->t = shared_count;"), 0)
    # rule 2
    expect("rule 2: a const trk_plan_t * passes",
           synth("    v->x = tp_read(&pl->t[0]);", "static float tp_read(const trk_plan_t *tp)\n{\n    return tp->x;\n"
                                                    "}\n"), 0)
    expect("rule 2: the plan handed to a non-const pointer parameter fails",
           synth("    zap(pl->goff);", "static void zap(float *g)\n{\n    g[0] = 0.0f;\n}\n"), 1,
           ("voice_render: rule 2: the plan (pl->goff) handed to zap()",))
    expect("rule 2: the plan handed to a const parameter passes",
           synth("    v->x = peek2(pl->goff);", "static float peek2(const float *g)\n{\n    return g[0];\n}\n"), 0)
    expect("rule 2: a sink root no public wrapper naming synth_t fails",
           {"app/dsp/synth.c": "static void bus_post(const synth_t *s, int trk)\n{\n    (void)s;\n    (void)trk;\n}\n"},
           1, ("bus_post: rule 2: synth_t",), voice=(), sink=("bus_post",))
    # rule 3
    expect("rule 3: a cast dropping const fails", synth("    float *q = (float *)pl->goff;\n    q[0] = 1.0f;"), 1,
           ("voice_render: rule 3: a cast dropping const",))
    expect("rule 3: a cast dropping const through void * fails",
           synth("    float *q = (float *)(void *)TAB;\n    q[0] = 1.0f;", "static const float TAB[4] = {0};\n"), 1,
           ("rule 3: a cast dropping const",))
    expect("rule 3: a cast keeping const passes",
           synth("    const float *q = (const float *)(const void *)TAB;\n    v->x = q[0];",
                 "static const float TAB[4] = {0};\n"), 0)
    # rule 4
    expect("rule 4: a host-only global without HOST_INSTR fails",
           fx("#ifdef PLAT_HOST\nuint32_t host_count;\n#endif\n"), 1,
           ("app/dsp/fx.c:3: (file scope): rule 4: host_count is defined only on the host",))
    expect("rule 4: with HOST_INSTR it passes", fx("#ifdef PLAT_HOST\nHOST_INSTR uint32_t host_count;\n#endif\n"), 0)
    expect("rule 4: the bare __attribute spelling is the mark",
           fx('#ifdef PLAT_HOST\n__attribute((section("__HOST_INSTR,__instr"))) uint32_t host_count;\n#endif\n'), 0)
    expect("rule 4: the __attribute__ spelling is no mark (the host's unity defines it away)",
           fx('#ifdef PLAT_HOST\n__attribute__((section("__HOST_INSTR,__instr"))) uint32_t host_count;\n#endif\n'), 1,
           ("rule 4: host_count is defined only on the host", "is no mark"))
    expect("rule 4: one defined only under #ifdef SYNTH_COUNT without it fails",
           fx("#ifdef SYNTH_COUNT\nstatic unsigned long sc_hits;\n#endif\n"), 1,
           ("rule 4: sc_hits is defined only on the host (PLAT_HOST 1, SYNTH_COUNT 1)",))
    expect("rule 4: one defined only under #if AUDIT_ON without it fails",
           fx("#if AUDIT_ON\nstatic int au_n;\n#endif\n"), 1, ("rule 4: au_n", "(PLAT_HOST 1, AUDIT_ON 1)"))
    expect("rule 4: a host-only function-scope static without it fails",
           fx("void fx_tick(void)\n{\n#ifdef PLAT_HOST\n    static int calls;\n    calls++;\n#endif\n}\n"), 1,
           ("app/dsp/fx.c:5: fx_tick: rule 4: calls is defined only on the host",))
    expect("rule 4: a host-only const table needs no mark", fx("#ifdef PLAT_HOST\nstatic const int HT[2] = {1, 2};\n"
                                                              "#endif\n"), 0)
    pair = "#ifdef PLAT_HOST\n%sstatic float buf[4];\n#else\nstatic float buf[8];\n#endif\n"
    expect("rule 4: a #ifdef PLAT_HOST ... #else pair without it passes", fx(pair % ""), 0)
    expect("rule 4: the pair with it fails", fx(pair % "HOST_INSTR "), 1, ("rule 4: buf carries HOST_INSTR",))
    expect("rule 4: a device definition with it fails", fx("HOST_INSTR uint32_t dev_count;\n"), 1,
           ("rule 4: dev_count is defined in the device's view and carries HOST_INSTR",))
    srl = "#ifdef PLAT_HOST\nstatic float sr_l[64];\n#endif\n"
    expect("rule 4: sr_l (HOST_DATA) passes unmarked", fx(srl), 0, host_data=(("sr_l", "render data"),))
    expect("rule 4: HOST_DATA marked fails", fx(srl.replace("static", "HOST_INSTR static")), 1,
           ("sr_l is HOST_DATA",), host_data=(("sr_l", "render data"),))
    expect("rule 4: a stale HOST_DATA entry fails", synth(), 1, ("sr_q: no host view defines it",),
           host_data=(("sr_q", "render data"),))
    # the machinery
    expect("machinery: an unlisted call through a pointer fails", synth("    v->hook(v);"), 1,
           (f"app/dsp/synth.c:{body}: voice_render: rule 1: a call through a pointer (->hook)",))
    expect("machinery: an unlisted call through (*fp)() fails",
           synth("    void (*fp)(voice_t *) = v->fp;\n    (*fp)(v);"), 1, ("through a pointer ((*fp))",))
    core_own = "typedef struct {\n    volatile uint8_t *fq;\n    uint32_t (*clk)(void);\n} core_own_t;\n"
    expect("machinery: the core context's clock, co->clk(), is followed (external)",
           synth("    const core_own_t *co = v->co;\n    v->t = co->clk ? co->clk() : 0u;", core_own), 0)
    expect("machinery: the clock through a local pointer fails (not a member of a core_own_t)",
           synth("    const core_own_t *co = v->co;\n    uint32_t (*clk)(void) = co->clk;\n    v->t = clk();", core_own),
           1, ("a call through clk, not a member of a core_own_t",))
    expect("machinery: ->clk on a receiver no core_own_t fails", synth("    v->t = v->clk();", core_own), 1,
           ("a call through ->clk on a receiver not declared a core_own_t pointer (`v`)",))
    expect("machinery: an unlisted bodiless callee fails", synth("    mystery(v);"), 1,
           (f"app/dsp/synth.c:{body}: voice_render: rule 1: mystery has no body",))
    expect("machinery: a listed external callee passes", synth("    v->x = (float)fm1_ftoi_even(1.5f);"), 0)
    two = {"app/dsp/synth.c": HEAD + "static void glide_to(voice_t *v)\n{\n    v->x = 1;\n}\n" + ROOT_FN %
           "    glide_to(v);",
           "app/dsp/efx.c": "extern int shared_count;\nstatic void glide_to(int *x)\n{\n    shared_count++;\n}\n"}
    expect("machinery: a static function of one name in two files resolves to the caller's", two, 0)
    expect("machinery: two visible definitions of a callee fail",
           {"app/dsp/synth.c": '#include "glide.h"\n' + two["app/dsp/synth.c"],
            "app/dsp/glide.h": "static inline void glide_to(voice_t *v)\n{\n    v->y = 1;\n}\n"}, 1,
           ("glide_to has 2 visible definitions",))
    expect("machinery: braces the device's view leaves unbalanced fail",
           synth("", "#if SOMETHING_UNDECIDED\nstatic void f(int a)\n{\n#else\nstatic void f(void)\n{\n#endif\n}\n"), 1,
           ("do not balance",))
    expect("machinery: a waiver with its reason passes",
           synth("    shared_count++;          /* lint_vp: a fixture's */"), 0)
    expect("machinery: a waiver holds its own line only",
           synth("    shared_count++;          /* lint_vp: a fixture's */\n    shared_count--;"), 1,
           (f"app/dsp/synth.c:{body + 1}: voice_render: rule 1: names shared_count",))
    expect("machinery: a waiver with no reason fails", synth("    shared_count++;          /* lint_vp: */"), 1,
           ("no reason",))
    expect("machinery: the h1 instruments' render is followed (a clean one passes)",
           h1("    in->render(v->par, l, (int)n);"), 0)
    expect("machinery: the h1 instruments' render is followed (a global in one fails)",
           h1("    in->render(v->par, l, (int)n);", "    shared_count++;\n"), 1,
           ("app/dsp/h1/tide.c:6: tide_render: rule 1: names shared_count",))
    expect("machinery: ->render on a receiver not an h1_inst_t fails",
           synth("    v->obj->render(v->par, l, (int)n);"), 1,
           ("receiver not declared a h1_inst_t",))
    expect("machinery: (*recv->render)(...) on a receiver not an h1_inst_t fails",
           h1("    (*v->obj->render)(v->par, l, (int)n);", "    shared_count++;\n"), 1,
           ("receiver not declared a h1_inst_t",))
    expect("machinery: (*in->render)(...) is followed (a clean one passes)",
           h1("    (*in->render)(v->par, l, (int)n);"), 0)
    expect("machinery: (*in->render)(...) is followed (a global in one fails)",
           h1("    (*in->render)(v->par, l, (int)n);", "    shared_count++;\n"), 1,
           ("app/dsp/h1/tide.c:6: tide_render: rule 1: names shared_count",))
    expect("machinery: a non-member call through a local named render fails",
           h1("    void (*render)(void *, float *, int) = v->tbl[0];\n    render(v->par, l, 1);"), 1,
           ("not a member of a h1_inst_t",))
    expect("machinery: a non-member call through (*render) fails",
           h1("    void (*render)(void *, float *, int) = v->tbl[0];\n    (*render)(v->par, l, 1);"), 1,
           ("a call through (*render), not a member of a h1_inst_t",))
    hop = h1("    hop(v->fp, v->par);")
    hop["app/dsp/synth.c"] = hop["app/dsp/synth.c"].replace(
        "void voice_render", "static void hop(void (*note)(void *), void *p)\n{\n    note(p);\n}\nvoid voice_render", 1)
    expect("machinery: a non-member call through a parameter named note fails", hop, 1,
           ("not a member of a h1_inst_t",))
    # round 2: any callee that is not a plain identifier naming a function (parentheses, * and & stripped) is a
    # pointer call -- after a keyword or `)`, in extra parentheses, through an index or &
    followed = ("app/dsp/h1/tide.c:6: tide_render: rule 1: names shared_count",)
    for spelt, call in (("else (*in->render)(...)", "    if (n == 0u)\n        l[0] = 1.0f;\n    else (*in->render)"
                         "(v->par, l, (int)n);"),
                        ("do (*in->render)(...)", "    do (*in->render)(v->par, l, (int)n); while (0);"),
                        ("if (n) (*in->render)(...)", "    if (n) (*in->render)(v->par, l, (int)n);"),
                        ("(in->render)(...)", "    (in->render)(v->par, l, (int)n);"),
                        ("((in)->render)(...)", "    ((in)->render)(v->par, l, (int)n);"),
                        ("(*(in->render))(...)", "    (*(in->render))(v->par, l, (int)n);")):
        expect(f"machinery: {spelt} is followed (a clean one passes)", h1(call), 0)
        expect(f"machinery: {spelt} is followed (a global in one fails)", h1(call, "    shared_count++;\n"), 1,
               followed)
    expect("machinery: (*v->tbl[0])(...) fails as an unlisted pointer call",
           synth("    (*v->tbl[0])(v->par, l, 1);"), 1, ("the lint does not list (POINTER_CALLS)",))
    expect("machinery: (*&render)(...) fails as a non-member call through render",
           h1("    void (*render)(void *, float *, int) = v->tbl[0];\n    (*&render)(v->par, l, 1);"), 1,
           ("not a member of a h1_inst_t",))
    expect("machinery: ((v->fp))(...) fails as an unlisted pointer call",
           synth("    ((v->fp))(v->par);"), 1, ("the lint does not list (POINTER_CALLS)",))
    direct = "static void glide_to(voice_t *v)\n{\n    v->y = 1;\n}\n"
    expect("machinery: a direct call after else / if (...) passes",
           synth("    if (n == 0u)\n        glide_to(v);\n    else glide_to(v);\n    if (n) glide_to(v);\n"
                 "    do glide_to(v); while (0);", direct), 0)
    expect("machinery: a parenthesised direct call (f)(x), (*f)(x), (*&f)(x) passes",
           synth("    (glide_to)(v);\n    (*glide_to)(v);\n    (*&glide_to)(v);", direct), 0)
    expect("machinery: a cast followed by a call or a parenthesised operand passes",
           synth("    v->x = (float)(n);\n    (void)glide_to(v);\n    v->z = (float)(int16_t)(n + 1u);\n"
                 "    (void)(glide_to)(v);", direct), 0)
    expect("machinery: a parenthesised direct call to a callee with a global fails",
           synth("    if (n) (glide_to)(v);", "static void glide_to(voice_t *v)\n{\n    shared_count++;\n}\n"), 1,
           ("glide_to: rule 1: names shared_count",))
    # round 3: a callee cast to a function pointer type, ((T (*)(...))E)(...), is the call through E
    expect("machinery: ((void (*)(void *))v->fp)(...) fails as an unlisted pointer call",
           synth("    ((void (*)(void *))v->fp)(v->par);"), 1, ("the lint does not list (POINTER_CALLS)",))
    expect("machinery: ((void (*)(voice_t *))glide_to)(v) into a callee with a global fails",
           synth("    ((void (*)(voice_t *))glide_to)(v);",
                 "static void glide_to(voice_t *v)\n{\n    shared_count++;\n}\n"), 1,
           ("glide_to: rule 1: names shared_count",))
    cast_render = "    ((void (*)(void *, float *, int))in->render)(v->par, l, (int)n);"
    expect("machinery: ((void (*)(void *, float *, int))in->render)(...) is followed (a clean one passes)",
           h1(cast_render), 0)
    expect("machinery: ((void (*)(void *, float *, int))in->render)(...) is followed (a global in one fails)",
           h1(cast_render, "    shared_count++;\n"), 1, followed)
    expect("machinery: a function pointer cast of a clean direct callee passes",
           synth("    ((void (*)(voice_t *))glide_to)(v);\n    (void (*)(voice_t *))glide_to;", direct), 0)
    # round 4: the callee is the whole postfix expression before the call's `(` -- an index after a group, a
    # multi-dimensional or nested index, an index on a listed member's name, a call's result called again
    for spelt in ("(v->tbl)[0](v->par)", "((void (**)(void *))v->fp)[0](v->par)", "v->tbl[0][1](v->par)",
                  "v->tbl[v->idx[0]](v->par)", "(*v->tbl)[0](v->par)"):
        expect(f"machinery: {spelt} fails as an unlisted pointer call", synth(f"    {spelt};"), 1,
               (f"a call through a pointer ({spelt.rsplit('(', 1)[0]}) the lint does not list",))
    expect("machinery: in->render[0](...) fails as an unlisted pointer call (the key is no licence for an index)",
           h1("    in->render[0](v->par, l, (int)n);"), 1, ("a call through a pointer (in->render[0])",))
    result = h1("    (*in->render)(glide_to)(v);")
    result["app/dsp/synth.c"] = result["app/dsp/synth.c"].replace("void voice_render", direct + "void voice_render", 1)
    expect("machinery: (*in->render)(glide_to)(v), a call through a followed call's result, fails", result, 1,
           ("a call through a pointer ((*in->render)(glide_to))",))
    expect("machinery: (glide_to)(v)(v) fails as a call through a call's result",
           synth("    (glide_to)(v)(v);", direct), 1, ("a call through a pointer ((glide_to)(v))",))
    expect("machinery: a function pointer returning a pointer is a declarator or a cast, not a call",
           synth("    float *(*g)(int) = 0;\n    float *const (*h)(int) = g;\n    (void)h;\n"
                 "    v->z = (float)(float *(*)(int))0;"), 0)
    expect("machinery: a callee group after * (n * (f)(x)) is followed",
           synth("    v->z = v->x * (glide_to)(v);", "static void glide_to(voice_t *v)\n{\n    shared_count++;\n}\n"),
           1, ("glide_to: rule 1: names shared_count",))
    # the class, generated: each callee form through each wrapper, in four positions. A followable callee (a direct
    # name; ->render on an h1_inst_t) through parentheses, casts, * and & passes clean and fails dirty at its target;
    # every other callee (an index, a conditional, a comma, a call's result, an unlisted pointer, a typed
    # POINTER_CALLS entry through a bare name) fails clean too
    typedefs = ("typedef void (*vp_fn)(void *, float *, int);\ntypedef void (*vp_gfn)(voice_t *);\n"
                "typedef void (*vp_pfn)(void *);\n")

    def spelled(body, dirt=None):
        t = h1("    void (*render)(void *, float *, int) = v->tbl[0];\n" + body,
               "    shared_count++;\n" if dirt == "tide" else "")
        g = "shared_count++;" if dirt == "glide" else "v->y = 1;"
        t["app/dsp/synth.c"] = t["app/dsp/synth.c"].replace(
            "void voice_render", typedefs + f"static void glide_to(voice_t *v)\n{{\n    {g}\n}}\nvoid voice_render", 1)
        return t

    forms = (  # E, its arguments, its function pointer type, its typedef, where a dirty one is dirtied, the finding
        ("glide_to", "(v)", "void (*)(voice_t *)", "vp_gfn", "glide", "glide_to: rule 1: names shared_count"),
        ("in->render", "(v->par, l, (int)n)", "void (*)(void *, float *, int)", "vp_fn", "tide", followed[0]),
        ("v->fp", "(v->par)", "void (*)(void *)", "vp_pfn", None, None),
        ("render", "(v->par, l, 1)", "void (*)(void *, float *, int)", "vp_fn", None, None),
        ("v->tbl[0]", "(v->par, l, 1)", "void (*)(void *, float *, int)", "vp_fn", None, None),
        ("glide_to(v)", "(v)", "void (*)(voice_t *)", "vp_gfn", None, None))
    wraps = (  # (the callee's spelling, 1: a followable E stays followable through it)
        ("{E}", 1), ("({E})", 1), ("(({E}))", 1), ("(*{E})", 1), ("(*({E}))", 1), ("(*&{E})", 1), ("(&{E})", 1),
        ("(({T}){E})", 1), ("(({T})({E}))", 1), ("(*({T}){E})", 1), ("((({T}){E}))", 1), ("(({D}){E})", 1),
        ("(({T})({D}){E})", 1), ("( * {S} )", 1),
        ("({E})[0]", 0), ("(({E}))[0]", 0), ("(({P}){E})[0]", 0), ("(*{E})[0]", 0), ("{E}[0]", 0), ("({E})[0][1]", 0),
        ("({E})[v->idx[0]]", 0), ("(n ? {E} : {E})", 0), ("(0, {E})", 0),
        ("{E}{A}", 0), ("({E}{A})", 0), ("({E}){A}", 0), ("({E})[0]{A}", 0))
    positions = ("    {C};", "    if (n) {C};", "    (void){C};", "    v->z = n * {C};")
    for e, a, t, d, dirt, hit in forms:
        for w, through in wraps:
            c = w.format(E=e, A=a, T=t, D=d, P=t.replace("(*)", "(**)"), S=e.replace("->", " -> ")) + a
            runs = []
            for p in positions:
                if dirt and through:
                    runs.append((spelled(p.format(C=c)), 0, ""))
                    runs.append((spelled(p.format(C=c), dirt), 1, hit))
                else:
                    runs.append((spelled(p.format(C=c)), 1, ""))
            failed = []
            for files, want, has in runs:
                rc, out = lint(files)
                if (rc != 0) != bool(want) or has not in out:
                    failed.append((rc, out))
            what = "followed (clean passes, dirty fails)" if dirt and through else "fails as an unlisted pointer call"
            print(f"  {'ok' if not failed else 'FAIL'}   machinery: {w.format(E=e, A='(..)', T='T', D='T', P='T', S=e)}"
                  f"{a if '{A}' not in w else ''}: {what} in {len(runs)} runs")
            if failed:
                bad += 1
                for rc, out in failed[:2]:
                    print("    rc", rc, "output:\n    " + out.replace("\n", "\n    "))
    expect("machinery: a root not defined fails", {"app/dsp/synth.c": HEAD}, 1,
           ("the root voice_render is not defined",))
    sink = {"app/dsp/synth.c": SINK % ""}
    expect("machinery: the sink's inner function passes (efx_slot_* not followed)", sink, 0, voice=(),
           sink=("bus_post",))

    # SHAPES
    audit = (ROOT / "tests/host/audit_self_test.c").read_text()
    for label, catcher, fix in SHAPES:
        m = re.fullmatch(r"rule ([1-4])|audit: (\w+)|pending (8[c-f])", catcher)
        if not m:
            ok, why = False, f"an unknown catcher `{catcher}`"
        elif m.group(1):
            if fix == "sink":
                rc, out = lint({"app/dsp/synth.c": SINK % "    shared_count = 0;"}, (), ("bus_post",))
            else:
                rc, out = lint(fix if isinstance(fix, dict) else synth(*fix))
            ok, why = rc != 0 and f"rule {m.group(1)}:" in out, "its fixture:\n    " + out.replace("\n", "\n    ")
        elif m.group(2):
            ok, why = f'"{m.group(2)}"' in audit, f"no plant {m.group(2)} in tests/host/audit_self_test.c"
        else:
            ok, why = m.group(3) not in LANDED, f"task {m.group(3)} has landed (LANDED): its plant replaces `pending`"
        print(f"  {'ok' if ok else 'FAIL'}   shape: {label} -- {catcher}")
        if not ok:
            bad += 1
            print("    " + why)
    for name, fns, why, until in lint_voice_path.REASONED:
        if until in LANDED or until not in lint_voice_path.UNTIL:
            print(f"  FAIL   REASONED's {name} is until {until}, which has landed or is no task: delete it")
            bad += 1

    # the tree, and mutated copies of it (each after voice_render's `timed`)
    TIMED = "    const int timed = co->clk && (v_sounding(v) || v->pos == 0);\n"
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        rc = lint_voice_path.main([])
    print(f"  {'ok' if rc == 0 else 'FAIL'}   the tree passes every view")
    if rc:
        bad += 1
        print("    " + out.getvalue().replace("\n", "\n    "))
    # the four mutations in one copy of the tree: the lint reports every finding, each naming its own function and
    # object, so one scan holds each (the tree's own pass above is the control); one scan rather than four is most of
    # the test's time saved
    muts = (("voice_render writing scope_f fails", TIMED, "    scope_f = 0u;\n", "voice_render: rule 1: names scope_f"),
            ("voice_chunk taking a non-const plan fails",
             "static void voice_chunk(const synth_plan_t *pl, voice_t *v)\n{",
             "static void voice_chunk(synth_plan_t *pl, voice_t *v)\n{",
             "voice_chunk: rule 2: a non-const synth_plan_t"),
            ("voice_render writing synth_vown[0].blk fails", TIMED, "    synth_vown[0].blk = 0u;\n",
             "voice_render: rule 1: names synth_vown"),
            ("voice_render writing synth_vworst[0][0] fails", TIMED, "    synth_vworst[0][0] = 0u;\n",
             "voice_render: rule 1: names synth_vworst"))
    d = Path(tempfile.mkdtemp(prefix="lint_vp_tree_"))
    try:
        shutil.copytree(ROOT / "app/dsp", d / "app/dsp")
        (d / "base/include").mkdir(parents=True)
        shutil.copy(ROOT / "base/include/fastmath.h", d / "base/include/fastmath.h")
        p = d / "app/dsp/synth.c"
        t = p.read_text()
        held = []
        for name, old, new, want in muts:
            if t.count(old) != 1:
                print(f"  FAIL   {name}: the tree no longer holds `{old.strip()}` once")
                bad += 1
                continue
            held.append((name, want))
            t = t.replace(old, old + new if old == TIMED else new)
        p.write_text(t)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = lint_voice_path.run(d)
        for name, want in held:
            ok = rc != 0 and want in out.getvalue()
            print(f"  {'ok' if ok else 'FAIL'}   the tree mutated: {name}")
            if not ok:
                bad += 1
                print("    " + out.getvalue().replace("\n", "\n    "))
    finally:
        shutil.rmtree(d)
    # the hand-over by type (own 5): kit_slots, the second core's, sees its track's sink const, so a write to the
    # bus_tail synth_kit_ring hands it does not compile -- a copy of synth.c, the tree's as the control, then with
    # `tk->bus_tail = 0;` at the head of kit_slots' body, each compiled -fsyntax-only -DPLAT_HOST with the host's
    # include paths (build/app/gen: the host build's headers, made before any test)
    cc = os.environ.get("CC") or "cc"
    inc = [f"-I{ROOT / x}" for x in ("app/dsp", "app", "build/app/gen", "base/include")]
    src = (ROOT / "app/dsp/synth.c").read_text()
    m = re.search(r"^static void kit_slots\(const trk_sink_t \*tk,[^{]*\{\n", src, re.M)
    if not m or not (ROOT / "build/app/gen").is_dir():
        print("  FAIL kit_slots writing bus_tail: " + ("no `static void kit_slots(const trk_sink_t *tk, ...` in "
              "app/dsp/synth.c" if not m else "no build/app/gen (make host)"))
        bad += 1
    else:
        d = Path(tempfile.mkdtemp(prefix="lint_vp_cc_"))
        try:
            got = []
            for text in (src, src[:m.end()] + "    tk->bus_tail = 0;\n" + src[m.end():]):
                (d / "synth.c").write_text(text)
                r = subprocess.run([cc, "-fsyntax-only", "-std=gnu99", "-DPLAT_HOST", *inc, str(d / "synth.c")],
                                   capture_output=True, text=True)
                got.append((r.returncode, r.stderr))
            ok = got[0][0] == 0 and got[1][0] != 0 and re.search(r"error: .*const-qualified|error: .*read-only",
                                                                    got[1][1]) is not None
            print(f"  {'ok' if ok else 'FAIL'}   kit_slots writing its sink's bus_tail does not compile (the control "
                  f"compiles: rc {got[0][0]}; the mutation rc {got[1][0]}, the const diagnostic)")
            if not ok:
                bad += 1
                print("    " + (got[0][1] + got[1][1]).replace("\n", "\n    "))
        finally:
            shutil.rmtree(d)
    print("lint_voice_path_test: " + ("all passed" if not bad else f"{bad} failed"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
