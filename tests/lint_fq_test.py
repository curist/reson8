#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_fq.py: no direct float write into an integer sink before its settle.

Fixtures are small C files with a sink listed the way tools/lint_fq.py lists the tree's: a root holding the sink and
the functions it passes it to. The helpers' adds, a zeroing, a write after the settle, a write into another buffer, a
function outside the closure and a waived write with its reason pass; `+=`, `-=`, `=`, add_in and add_glide into the
sink (in the root, or two calls down through a parameter, or through `l + i`), a waiver with no reason and a root gone
each fail, one line, at the line that is wrong. Then the tree's own sinks pass.

  uv run --no-project python tests/lint_fq_test.py
"""
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import lint_fq  # noqa: E402

SINK = {"name": "the bus", "file": "synth.c", "expr": "s->bus", "roots": {"render": ("l", "r"), "bus_voice": ()},
        "why": "(fixture)"}

GOOD = """\
static void loop(float *xl, float *l, float *r, int k)
{
    fq_rng_t g = {0, 0};
    for (int j = 0; j < k; j++) {
        xl[j] = xl[j] * 0.5f;             /* (not the sink: the engine's scratch) */
        fq_put(&l[j], xl[j], &g);
        fq_put(&r[j], xl[j], &g);
    }
    fq_rng_end(&g, 0);
}
static void samples(float *l, float *r, int m)
{
    float bl[64];
    for (int i = 0; i < m; i += 16)
        loop(bl, l + i, r + i, 16);
}
static void render(synth_t *s, float *l, float *r, int n)
{
    samples(l, r, n);
}
static void bus_voice(synth_t *s, int c, int n)
{
    int j;
    for (j = 0; j < n; j++)
        s->bus[c][0][j] = s->bus[c][1][j] = 0.0f;
    render(s, s->bus[c][0], s->bus[c][1], n);
}
static void bus_out(synth_t *s, int c, float *l, int n)
{
    float *bl = s->bus[c][0];
    int j;
    for (j = 0; j < n; j++)
        fq_add(&bl[j], fq_get(&s->bus[1][0][j]));   /* (the cores' join, through a local alias) */
    fq_settle(bl, 24, n);
    for (j = 0; j < n; j++)
        l[j] += bl[j];                     /* (after the settle) */
}
"""


def lint(text, sink=SINK):
    with tempfile.TemporaryDirectory(prefix="lint_fq_") as d:
        Path(d, "synth.c").write_text(text)
        import io
        import contextlib
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = lint_fq.run((sink,), Path(d))
        return rc, out.getvalue()


bad = 0


def expect(name, text, fails, at=None, sink=SINK):
    global bad
    rc, out = lint(text, sink)
    ok = (rc != 0) == fails
    lines = [x for x in out.splitlines() if x.strip()]
    if ok and fails:
        ok = len(lines) == 1 and (at is None or f"synth.c:{at}:" in lines[0])
    print(f"{name:<60} {'ok' if ok else 'FAIL'}")
    if not ok:
        print("    " + out.replace("\n", "\n    "))
        bad += 1


def line(text, needle):
    return text.splitlines().index(next(x for x in text.splitlines() if needle in x)) + 1


expect("the helpers, a zeroing, a settled read: clean", GOOD, False)
AT = GOOD.replace("static void loop(float *xl, float *l, float *r, int k)", "static void loop(float *xl, float *l, float *r, "
                  "int k, volatile uint8_t *fq)").replace("    fq_rng_end(&g, 0);\n", "    fq_rng_end_at(&g, fq);\n")
expect("fq_rng_end_at (the core context's flag) as fq_rng_end: clean", AT, False)
t = AT.replace("        fq_put(&l[j], xl[j], &g);\n", "        l[j] += xl[j];\n")
expect("`+=` beside fq_rng_end_at", t, True, line(t, "l[j] += xl[j]"))
t = GOOD.replace("        fq_put(&l[j], xl[j], &g);\n", "        l[j] += xl[j];\n")
expect("`+=` two calls down, through a parameter", t, True, line(t, "l[j] += xl[j]"))
t = GOOD.replace("        fq_put(&r[j], xl[j], &g);\n", "        r[j] -= xl[j];\n")
expect("`-=` through a parameter", t, True, line(t, "r[j] -= xl[j]"))
t = GOOD.replace("        fq_put(&l[j], xl[j], &g);\n", "        l[j] = xl[j];\n")
expect("`=` (not a zeroing) through a parameter", t, True, line(t, "        l[j] = xl[j];"))
t = GOOD.replace("    samples(l, r, n);\n", "    samples(l, r, n);\n    add_in(l, r, n);\n")
expect("add_in into the sink in the root", t, True, line(t, "add_in(l"))
t = GOOD.replace("    samples(l, r, n);\n", "    samples(l, r, n);\n    add_glide(l + 4, r, n, 0.5f, 0.5f);\n")
expect("add_glide into `l + 4` in the root", t, True, line(t, "add_glide("))
t = GOOD.replace("    render(s, s->bus[c][0], s->bus[c][1], n);\n",
                 "    render(s, s->bus[c][0], s->bus[c][1], n);\n    s->bus[c][0][3] += 1.0f;\n")
expect("`+=` on the sink's own expression", t, True, line(t, "s->bus[c][0][3] += 1.0f"))
t = GOOD.replace("        fq_put(&l[j], xl[j], &g);\n",
                 "        l[j] += xl[j];   /* lint_fq: waived -- the fixture's reason */\n")
expect("a waived write with its reason: clean", t, False)
t = GOOD.replace("        fq_put(&l[j], xl[j], &g);\n", "        l[j] += xl[j];   /* lint_fq: waived */\n")
expect("a waiver with no reason", t, True, line(t, "lint_fq: waived"))
t = GOOD.replace("        fq_put(&l[j], xl[j], &g);\n", "        /* l[j] += xl[j]; */ fq_put(&l[j], xl[j], &g);\n")
expect("a write in a comment is not read: clean", t, False)
t = GOOD.replace("        fq_add(&bl[j], fq_get(&s->bus[1][0][j]));", "        bl[j] += s->bus[1][0][j];")
expect("a float join through a local alias (bl = s->bus[c][0])", t, True, line(t, "bl[j] += s->bus[1][0][j];"))
t = GOOD.replace("    float *bl = s->bus[c][0];\n", "    float *bl;\n    bl = s->bus[c][0];\n").replace(
    "        fq_add(&bl[j], fq_get(&s->bus[1][0][j]));", "        bl[j] -= 1.0f;")
expect("`-=` through an alias assigned apart from its declaration", t, True, line(t, "bl[j] -= 1.0f;"))
t = GOOD.replace("static void render(", "static void render_all(")
expect("a root gone", t, True, 1)
t = GOOD.replace("    for (j = 0; j < n; j++)\n        s->bus[c][0][j] = s->bus[c][1][j] = 0.0f;\n",
                 "    for (j = 0; j < n; j++)\n        s->bus[c][0][j] = s->bus[c][1][j] = 0.5f;\n")
expect("a non-zero `=` on the sink's own expression", t, True, line(t, "= 0.5f"))
# a sink named by a global (the engine's mel_l, s1): matched whole, never inside a longer name; a call after its settle
# hands a float, not the sink; a call before it hands the sink
GLOBAL = {"name": "the sends", "file": "synth.c", "exprs": ("s1",), "roots": {}, "why": "(fixture)"}
GOOD_G = """\
static float s1[64], ts1[64], c2_s1[64];
static void add_in(float *dst, const float *src, int n)
{
    for (int i = 0; i < n; i++)
        dst[i] += src[i];
}
static void kit_post(float *s1, float *s2, const float *ts1, int n)
{
    for (int i = 0; i < n; i++) {
        s1[i] += ts1[i];
        s2[i] += ts1[i];
    }
}
static void glide(float *s1, int n)
{
    for (int i = 0; i < n; i++)
        s1[i] += 1.0f;
}
static void stretch(int n)
{
    for (int i = 0; i < n; i++)
        s1[i] = ts1[i] = c2_s1[i] = 0.0f;
    for (int i = 0; i < n; i++)
        fq_add(&s1[i], fq_get(&c2_s1[i]));
    ts1[0] += 1.0f;
    c2_s1[0] += 1.0f;
    kit_post(ts1, c2_s1, ts1, n);
    fq_settle(s1, 22, n);
    add_in(s1, ts1, n);
}
"""
expect("a global sink: longer names (ts1, c2_s1) and a call after the settle: clean", GOOD_G, False, sink=GLOBAL)
t = GOOD_G.replace("    kit_post(ts1, c2_s1, ts1, n);\n", "    glide(s1, n);\n")
expect("a parameter named as the sink, handed the sink itself: the write found", t, True,
       line(t, "        s1[i] += 1.0f;"), sink=GLOBAL)
t = GOOD_G.replace("    fq_settle(s1, 22, n);\n    add_in(s1, ts1, n);\n", "    add_in(s1, ts1, n);\n    fq_settle(s1, 22, n);\n")
rc_, out_ = lint(t, GLOBAL)
ok_ = rc_ != 0 and f"synth.c:{line(t, 'add_in(s1, ts1, n);')}:" in out_ and f"synth.c:{line(t, 'dst[i] += src[i];')}:" in out_
print(f"{'a global sink handed to add_in before its settle (the call, its add)':<60} {'ok' if ok_ else 'FAIL'}")
if not ok_:
    print("    " + out_.replace("\n", "\n    "))
    bad += 1
# the settle in a callee (the engine's grp_settle joins and settles): the call is the settle -- a float add after it is
# clean, one before it fails; a callee that settles a parameter settles the sink its caller hands it; fixq.h's fused
# fq_settle_join4 settles its first four arguments, not the join's buffers or the floats it adds
GOOD_C = """\
static float s1[64], ts1[64], c2_s1[64];
static void add_in(float *dst, const float *src, int n)
{
    for (int i = 0; i < n; i++)
        dst[i] += src[i];
}
static void join(int n)
{
    for (int i = 0; i < n; i++)
        fq_add(&s1[i], 1u);
    fq_settle(s1, 22, n);
}
static void settle_one(float *x, int n)
{
    fq_settle(x, 22, n);
}
static void fused(float *x, int n)
{
    fq_settle_join4(ts1, x, ts1, x, c2_s1, c2_s1, c2_s1, c2_s1, 0, 0, 22, 22, n);
}
static void stretch(int n)
{
    for (int i = 0; i < n; i++)
        s1[i] = 0.0f;
    join(n);
    add_in(s1, ts1, n);
}
static void other(int n)
{
    settle_one(s1, n);
    add_in(s1, ts1, n);
}
static void third(int n)
{
    fused(s1, n);
    add_in(s1, ts1, n);
}
"""
expect("a global sink settled in a callee, through a parameter, fused: clean", GOOD_C, False, sink=GLOBAL)
for name_, old_, new_, at_ in (
        ("a float add before the callee that settles (the call, its add)", "    join(n);\n    add_in(s1, ts1, n);\n",
         "    add_in(s1, ts1, n);\n    join(n);\n", 0),
        ("a callee settling another buffer is no settle (the call, its add)", "    settle_one(s1, n);\n",
         "    settle_one(ts1, n);\n", 1),
        ("a sink as the fused settle's join, not its settled (the call, its add)",
         "    fq_settle_join4(ts1, x, ts1, x, c2_s1, c2_s1, c2_s1, c2_s1, 0, 0, 22, 22, n);", "    fq_settle_join4(ts1, c2_s1, ts1, c2_s1, x, x, x, x, 0, 0, 22, 22, n);",
         None)):
    t = GOOD_C.replace(old_, new_)
    at_ = line(t, "    fused(s1, n);") + 1 if at_ is None else at_ + t[:t.index(new_)].count("\n") + 1
    assert t.splitlines()[at_ - 1].strip() == "add_in(s1, ts1, n);", (name_, t.splitlines()[at_ - 1])
    rc_, out_ = lint(t, GLOBAL)
    ok_ = rc_ != 0 and f"synth.c:{at_}:" in out_ and f"synth.c:{line(t, 'dst[i] += src[i];')}:" in out_
    print(f"{name_:<60} {'ok' if ok_ else 'FAIL'}")
    if not ok_:
        print("    " + out_.replace("\n", "\n    "))
        bad += 1
rc, out = 0, ""
import io
import contextlib
buf = io.StringIO()
with contextlib.redirect_stdout(buf):
    rc = lint_fq.main([])
print(f"{'the tree: ' + (buf.getvalue().strip().splitlines() or [''])[-1][:50]:<60} {'ok' if rc == 0 else 'FAIL'}")
if rc:
    print("    " + buf.getvalue().replace("\n", "\n    "))
    bad += 1
# the tree's own sinks, each mutated: a real integer add turned back into a float add fails, at its line (the tree
# unmutated is clean, above, so every finding is the mutation's: a helper reached from several sinks, add_glide_q, is
# named once for each, and add_in's own add is named beside the call that hands it the sink). The last is a float add
# placed between mel_l's settle and s1's: each sink is cut at its own settle, so it fails)
srcs = {f: (ROOT / f).read_text() for f in ("app/dsp/synth.c", "app/engine.c")}
for f, old_, new_, name in (
        ("app/dsp/synth.c", "        fq_put(&l[j], ol, &g);", "        l[j] += ol;", "out_mono's left add"),
        ("app/dsp/synth.c", "            fq_add(&bl[0], fq_get(&jl[0]));",
         "            bl[0] += jl[0];", "synth_join_begin's join"),
        ("app/dsp/synth.c", "            fq_put(&l[j], b * glc, &g); \\\n", "            l[j] += b * glc; \\\n",
         "out_mono's steady add"),
        ("app/dsp/synth.c", "            fq_put(&r[j], or_, &g);\n        }\n    fq_rng_end_at(&g, co->fq);",
         "            r[j] += or_;\n        }\n    fq_rng_end_at(&g, co->fq);", "out_mono's right add"),
        ("app/dsp/synth.c", "        fq_add(&l[i], (uint32_t)fq_cvt(a)); \\\n", "        l[i] += a; \\\n",
         "synth_bus_out's add into the group"),
        ("app/dsp/synth.c", "        fq_add(&s[0], (uint32_t)fq_cvt(mono[0] * b));", "        s[0] += mono[0] * b;",
         "synth_bus_out's send"),
        ("app/dsp/synth.c", "                    fq_put(&s2[at + j], mono * b2, &gs);\n                continue;",
         "                    s2[at + j] += mono * b2;\n                continue;", "bus_out_any's send"),
        ("app/engine.c", "    fq_settle_join4(mel_l, mel_r, s1, s2,",
         "    add_in(mel_l, c2_l, n);\n    fq_settle_join4(mel_l, mel_r, s1, s2,",
         "grp_settle's join as add_in before its settle"),
        ("app/engine.c", "                fq_put(&dst[0], src[0] * ck, &q);", "                dst[0] += src[0] * ck;",
         "add_glide_q's add (a return)"),
        ("app/engine.c", "                fq_put(&d2[i], (rl[i] + rr[i]) * sd, &q);",
         "                d2[i] += (rl[i] + rr[i]) * sd;", "ret_into's FX I into FX II"),
        ("app/engine.c", "    grp_settle(n, !(gf_d | gf_m) && (dsn_w[0] | dsn_w[1]));", "    add_in(s1, c2_s1, n);",
         "grp_settle's join and settle as add_in"),
        ("app/engine.c", "    fq_settle_join4(mel_l, mel_r, s1, s2,",
         "    add_in(s1, dsn1, n);\n    fq_settle_join4(mel_l, mel_r, s1, s2,",
         "the drums' sends into s1 after mel_l's settle, before s1's")):
    src = srcs[f]
    if old_ not in src:
        print(f"{'the tree: ' + name + ' not found to mutate':<60} FAIL")
        bad += 1
        continue
    t = src.replace(old_, new_, 1)
    with tempfile.TemporaryDirectory(prefix="lint_fq_tree_") as d:
        for g, x in srcs.items():
            (Path(d) / g).parent.mkdir(parents=True, exist_ok=True)
            (Path(d) / g).write_text(t if g == f else x)
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            rc = lint_fq.run(lint_fq.SINKS, Path(d))
    want = f"{f}:{t[:t.index(new_)].count(chr(10)) + 1}:"
    got = buf.getvalue().strip().splitlines()
    ok = rc != 0 and any(want in g for g in got)
    print(f"{'the tree, ' + name + ' a float add again':<60} {'ok' if ok else 'FAIL'}")
    if not ok:
        print("    " + buf.getvalue().replace("\n", "\n    "))
        bad += 1
print(f"lint_fq_test: {'all passed' if not bad else f'{bad} failed'}")
sys.exit(1 if bad else 0)
