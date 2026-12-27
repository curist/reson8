#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""No direct float write into an integer sink before its settle (app/dsp/fixq.h; data-centric render spec 1.4).

Why: an integer sink is float storage holding an integer's bits from its zeroing to its one settle (fq_settle). Between
them it is touched only through fixq.h's helpers -- fq_put (a contribution, converted and ranged), fq_add, fq_get -- so
its value is the same whatever core added what in whatever order, and a contribution past the limit flags the block. A
float `+=` into it would add a float's bits to an integer's: a wrong sample on every block, never a crash, and no host
test that compares sounds within a tolerance would see a single voice's contribution go missing or turn to noise.
The check: for each listed sink, every function of its file that names one of the sink's expressions (a global's name,
such as the engine's s1, matched whole: never ts1 or c2_s1) -- unless that name is one of the function's own
parameters: a parameter shadows a global of the same name, so add_glide4's s1 is a kit's float send and not the
melodic group's sink, and such a function is no root of that sink's closure (settle_at reads `holds` unshadowed, which
is safe for the same reason in reverse: a function that cannot name the global cannot pass it as a parameter either);
the roots it lists with the parameters that hold the sink on entry; and every function they pass the sink to before
their own settle of it -- by an argument that names it, or that is one of the caller's own parameters holding it (a
parameter then holds it, and so on down the calls; an argument that is one of the caller's parameters and does not
hold the sink hands nothing on; after the settle it hands a float) -- the sink's closure. In each, a local pointed
at the sink
(`bl = s->bus[c][0]`, `float *pl = l + i`) holds it too. A write into the sink's expression or a name holding it,
before the function's first settle of it (fixq.h's fq_settle of it, or its fused fq_settle_join4 with it among the
four sinks it settles, or a call to a function of the file that settles it, its global or the parameter the call fills
with it), fails:
    x[i] +=   x[i] -=   x[i] = (anything but a zero)   *x = / *x += ...   add_in(x, ...)   add_glide(x, ...)
A zeroing (`= 0`, `= 0.0f`, a chain `a[i] = b[i] = 0.0f`) is the sink's start and passes. A legitimate exception carries a waiver on its line,
`lint_fq: waived -- <its reason>`; a waiver with no reason fails.
Each finding is one line: file:line: what failed. Exit 1 with them; quiet but for a summary when clean. It reads the
code, not comments.

    tools/lint_fq.py [--root DIR]      (make lint; the sinks are SINKS below, under the repo or under --root)
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from csrc import aliases, blank, calls, functions, holds, line_of, split_top  # noqa: E402,F401

ROOT = Path(__file__).resolve().parents[1]
# The sinks (a step adds its own): the file, the sink's expressions (a name, or an expression such as s->bus: matched
# whole, never inside a longer name -- s1 is not ts1 or c2_s1), the roots and the parameters of each that hold it on
# entry, and why it is a sink. A sink settled apart from its kin is listed alone, so each write is read up to its own
# sink's settle.
GROUP_WHY = ("The melodic group's sinks are integer (FQ_GRP, FQ_SND) from their zeroing: each core's synth_bus_out and "
             "ret_into add into its own (mel_*, s1 / s2 the first's, c2_* the second's) through fq_put, and "
             "grp_settle adds the second's into the first's and settles mel_*, s1, s2 once, in one pass (fixq.h's "
             "fq_settle_join4; data-centric render, step 4).")
SINKS = (
    {"name": "the track bus (s->bus)", "file": "app/dsp/synth.c", "expr": "s->bus",
     "roots": {"voice_render": ("pair",)},
     "why": "A voice adds into its track's bus as Q9.23 (FQ_TRK), and synth_bus_out settles the pair once, before the "
            "inserts (data-centric render, step 3)."},
    {"name": "a group's sinks as synth_bus_out has them (k->l, k->r, k->s1, k->s2)", "file": "app/dsp/synth.c",
     "exprs": ("k->l", "k->r", "k->s1", "k->s2"), "roots": {},
     "why": "synth_bus_out and bus_out_any add into the group's sinks they are handed (fq_sink_t) through fq_put when "
            "k->q is set; the engine settles them after its join. Only the q == 0 branch (a float group, the drums') "
            "adds floats, each line waived."},
) + tuple(
    {"name": f"the melodic group's {n}", "file": "app/engine.c", "expr": n, "roots": {}, "why": GROUP_WHY}
    for n in ("mel_l", "mel_r", "s1", "s2")
) + (
    {"name": "the second core's group sinks (c2_*)", "file": "app/engine.c",
     "exprs": ("c2_l", "c2_r", "c2_s1", "c2_s2"), "roots": {},
     "why": GROUP_WHY + " They are never settled: joined into the first core's, every write into them is an integer "
                        "one."},
)


def exprs_of(sink):
    """the sink's expressions: `exprs`, or the one `expr`"""
    return tuple(sink.get("exprs") or ((sink["expr"],) if sink.get("expr") else ()))


def expr_re(exprs):
    """an alternation matching any of the expressions whole (never inside a longer name)"""
    return "(?:" + "|".join(rf"(?<![\w>.]){re.escape(e)}\b" for e in exprs) + ")" if exprs else None

WAIVER = re.compile(r"lint_fq:\s*waived\b(?:\s*--\s*(?P<why>\S.*?))?\s*(?:\*/|$)")
DECL = re.compile(r"^\s*(?:static\s+|const\s+)*(?:float|double|int|unsigned|u?int(?:8|16|32|64)_t|char|void)\b")


def is_decl(body, at):
    """1: the match at `at` is inside a declaration (`float *pl = ...`): an alias made, not a write"""
    start = max(body.rfind(";", 0, at), body.rfind("{", 0, at), body.rfind("}", 0, at)) + 1
    return DECL.match(body[start:at]) is not None


def write_re(names, expr):
    """the writes into the sink this rule forbids, one alternation"""
    targets = [expr + r"(?:\s*\[[^\]]*\])*" if expr else None] + \
              [rf"(?<![\w>.]){re.escape(n)}" for n in sorted(names)]
    t = "(?:" + "|".join(x for x in targets if x) + ")"
    idx = r"(?:\s*(?:\+|-)\s*[^\[\];=]+?)?"         # (`l + i` as an argument: add_in(l + i, ...))
    return re.compile(
        rf"(?P<lhs>\*\s*\(?\s*{t}{idx}\s*\)?|{t}\s*\[[^\]]*\])\s*(?P<op>\+=|-=|\*=|/=|=(?!=))\s*(?P<rhs>[^;]*)"
        rf"|\b(?P<fn>add_in|add_glide)\s*\(\s*{t}{idx}\s*,")


ZERO = re.compile(r"^\s*(?:\([^()]*\)\s*)?(?:0|0\.0*f?|0\.f|0x0+)\s*$|"
                  r"^\s*(?:[A-Za-z_][\w\[\]\s>.-]*=\s*)+(?:0|0\.0*f?)\s*$")   # (a chain: a = b[i] = 0.0f)


SETTLES = {"fq_settle": 1, "fq_settle2_up4": 2, "fq_settle_join4": 4}   # fixq.h's settles: how many leading arguments each settles


def settle_at(body, names, expr, funcs=None, code=None, seen=()):
    """the offset of a body's first settle of the sink (its end, none): a settle of fixq.h's (SETTLES) with the sink
    among the arguments it settles, or a call to a function of the file that settles it -- the sink's global expression
    there, or the parameter an argument naming it fills (the engine's grp_settle joins and settles the group) --
    followed down the calls"""
    at = []
    for callee, args, off in calls(body):
        k = SETTLES.get(callee)
        if k is not None:
            if any(holds(a, names, expr) for a in args[:k]):
                at.append(off)
            continue
        if not funcs or callee not in funcs or callee in seen:
            continue
        ps, b0, b1 = funcs[callee]
        mine = {ps[i] for i, a in enumerate(args) if i < len(ps) and ps[i] and holds(a, names, expr)}
        if settle_at(code[b0:b1], mine, expr, funcs, code, seen + (callee,)) < b1 - b0:
            at.append(off)
    return min(at, default=len(body))


def names_sink(arg, names, expr, params):
    """an argument names the sink: never one that is one of the caller's own parameters -- a parameter shadows a
    global of the same name, so add_glide4's `s1` (a kit's float send) is not the group's sink"""
    a = arg.strip()
    if a in params:
        return a in names
    return holds(arg, names, expr)


def check_sink(path, text, code, sink, findings, stats):
    """one sink's closure in one file"""
    funcs = functions(code)
    exprs = exprs_of(sink)
    expr = expr_re(exprs)
    held = {}                                         # function -> the names holding the sink in it
    # a function's own parameter named exactly as one of the sink's expressions shadows it: that name there is the
    # parameter (add_glide4's s1/s2 are the kits' float sums, drum_post's dsn1/dsn2 handed in), not the sink, so the
    # function does not name the sink by it
    shadow = {f: {p for p in ps if p in exprs} for f, (ps, _, _) in funcs.items()}
    for f, (_, b0, b1) in funcs.items():              # every function naming the sink's expression is a root too
        ex = expr_re(tuple(e for e in exprs if e not in shadow[f]))
        if ex and re.search(ex, code[b0:b1]):
            held[f] = set()
    for root, params in sink["roots"].items():
        if root not in funcs:
            findings.append(f"{path}:1: {root} (a root of {sink['name']}'s closure) is not defined here: the rule "
                            f"cannot read the writes into the sink it holds -- it is gone, renamed, or no longer in "
                            f"the shape this lint reads")
            continue
        held[root] = held.get(root, set()) | set(params)
    todo = list(held)
    while todo:                                        # the closure: a call before the caller's settle whose argument
        f = todo.pop()                                 # names the sink (after it, the sink is float: no longer one)
        _, b0, b1 = funcs[f]
        held[f] = aliases(code[b0:b1], held[f], expr)
        end = settle_at(code[b0:b1], held[f], expr, funcs, code)
        for callee, args, at in calls(code[b0:b1]):
            if callee not in funcs or at >= end:
                continue
            ps = funcs[callee][0]
            got = {ps[i] for i, a in enumerate(args)
                   if i < len(ps) and ps[i] and names_sink(a, held[f], expr, funcs[f][0])}
            if got - held.get(callee, set()):
                held[callee] = held.get(callee, set()) | got
                todo.append(callee)
    lines = text.splitlines()
    for f, names in sorted(held.items()):
        _, b0, b1 = funcs[f]
        body = code[b0:b1]
        end = settle_at(body, names, expr, funcs, code)
        stats["functions"] += 1
        for m in write_re(names, expr).finditer(body[:end]):
            if m.group("op") == "=" and ZERO.match(m.group("rhs") or ""):
                continue
            if m.group("op") and m.group("lhs").lstrip().startswith("*") and is_decl(body, m.start()):
                continue
            ln = line_of(code, b0 + m.start())
            src = lines[ln - 1] if ln - 1 < len(lines) else ""
            w = WAIVER.search(src)
            if w and w.group("why"):
                stats["waived"] += 1
                continue
            what = (f"{m.group('fn')}() into" if m.group("fn") else f"`{m.group('op')}` on")
            if w:
                findings.append(f"{path}:{ln}: a lint_fq waiver with no reason ({f}): say why the write is not a "
                                f"float into {sink['name']} before its settle")
                continue
            findings.append(f"{path}:{ln}: {f}: {what} {sink['name']} (here `{m.group(0).strip()[:48]}`) -- a float "
                            f"write into an integer sink before its settle; add through fq_put / fq_add (fixq.h). "
                            f"{sink['why']}")


def main(argv):
    global ROOT
    args = list(argv)
    if args[:1] == ["--root"]:
        if len(args) < 2:
            print("lint_fq: --root wants a directory")
            return 1
        ROOT = Path(args[1]).resolve()
        args = args[2:]
    return run(SINKS, ROOT)


def run(sinks, root):
    findings, stats = [], {"functions": 0, "waived": 0}
    for sink in sinks:
        p = root / sink["file"]
        try:
            text = p.read_text(errors="replace")
        except OSError as e:
            print(f"lint_fq: {e}")
            return 1
        check_sink(sink["file"], text, blank(text), sink, findings, stats)
    if findings:
        for f in findings:
            print(f)
        return 1
    print(f"Integer sinks: {len(sinks)} listed, {stats['functions']} function(s) of their closures with no float "
          f"write before the settle ({stats['waived']} waived).")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
