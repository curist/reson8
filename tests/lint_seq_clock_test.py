#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_seq_clock.py: the sequencer's countdowns come from positions, its deadlines are declared once.

Fixtures are small C snippets, each in its own directory: a countdown built with `carry + a length`, one assigned a
bare `carry`, one accumulated in place, a countdown field SEQ_DEADLINES does not name, and a field the countdown pass
counts down outside the list (the step roll's sroll_left's shape) -- each fails, one line, at its own line. The five
allowlisted carry forms pass, each with the reason that lets it, and a third `carry +` in six_tick fails (the
allowlist is exact); the offs' `off_at` and the kit's `sub` pass as allowlisted fields. A bar hard-coded as 16 on the
bar's counters fails (SPP's `const int bar = 16`, a mask, a counter times 16u, and each spelling: % 16u, * 16, 16 *,
* 32u, a cast, line & 15u, a tick difference % 384u or % 384, bars_in * 32); bar_now's and bar_steps' own and
fire_fills' waived `% 16` pass. Then the tree's own app/seq/ passes: 5 carry + sites, 8 countdowns in the list, age and
rec_age the pass's own; a bar waiver whose site vanished fails there, and SPP's bar of 16 put back fails.

  uv run --no-project python tests/lint_seq_clock_test.py
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/lint_seq_clock.py"

CARRY_PLUS = """\
static void fire_step(seq_t *s, int t, const seq_sink_t *o)
{
    tr->to_next = carry + L;
}
"""

SIX_TICK = """\
static void six_tick(seq_t *s, const seq_sink_t *o)
{
    uint32_t carry = s->six_to_next < SEQ_DUE ? s->six_to_next : 0;
    if (s->count_in) {
        s->six_to_next = carry + s->six_cur;
        return;
    }
    s->six_to_next = carry + s->six_cur;
}
"""

SIX_TICK_THIRD = SIX_TICK.replace("    s->six_to_next = carry + s->six_cur;\n}\n",
                                  "    s->six_to_next = carry + s->six_cur;\n    s->six_to_next = carry + s->six_cur;\n}\n")

ARP_FIRE = """\
static void arp_fire(seq_t *s, int t, const seq_sink_t *o)
{
    pl->arp_to_next = live_less(s, carry + Pq);
}
"""

ROLL_FIRE = """\
static void roll_fire(seq_t *s, int t, const seq_sink_t *o)
{
    pl->roll_to_next = live_less(s, carry + frac_q8(span, i, 63u) - frac_q8(span, i - (uint32_t)roll, 63u));
}
"""

SROLL_FIRE = """\
static void step_roll_fire(seq_t *s, int t, const seq_sink_t *o)
{
    pl->sroll_to_next = carry + frac_q8(pl->sroll_span, i, 63u) - frac_q8(pl->sroll_span, j, 63u);
}
"""

BARE_CARRY = """\
static void fire_step(seq_t *s, int t, const seq_sink_t *o)
{
    tr->to_next = s->ext ? NEVER : carry;
}
"""

ACCUM = """\
void seq_advance(seq_t *s, uint32_t k, const seq_sink_t *o)
{
    uint32_t dq = k << 8;
    s->clk_to_next += (int32_t)dq;
}
"""

# a struct with a countdown the source file's list does not name (and two the list names by other means)
FIELDS_H = """\
typedef struct {
    uint32_t off_at;                  /* the offs' table: allowlisted */
    uint32_t tag;
} seq_off_t;

typedef struct {
    uint32_t sub;                     /* the kit's sounds: allowlisted */
} kit_rt_t;

typedef struct {
    uint32_t to_next;
    uint32_t sub_to_next;
} seq_trk_t;
"""

LIST_C = """\
#define SEQ_TRACK_DEADLINES(X) \\
    X(SD_MIN_EVENT, SD_DEC_COUNT, SD_FIRE_STEP, SD_PLAYING, tr->to_next, fire_step) \\
    X(SD_MIN_EVENT, SD_DEC_SUB, SD_FIRE_SUB, SD_PLAYING, tr->sub_to_next, fire_sub)

#define SEQ_DEADLINES(X) \\
    SEQ_TRACK_DEADLINES(X)
"""

FIELDS_FOO_H = FIELDS_H.replace("    uint32_t sub_to_next;\n",
                                "    uint32_t sub_to_next;\n    uint32_t foo_to_next;\n")
FIELDS_LISTED_C = LIST_C.replace("    X(SD_MIN_EVENT, SD_DEC_SUB, SD_FIRE_SUB, SD_PLAYING, tr->sub_to_next, fire_sub)",
                                 "    X(SD_MIN_EVENT, SD_DEC_SUB, SD_FIRE_SUB, SD_PLAYING, tr->sub_to_next, fire_sub) \\\n"
                                 "    X(SD_MIN_EVENT, SD_DEC_COUNT, SD_FIRE_COUNT, SD_ANY, tr->foo_to_next, fire_step)")

# a countdown the pass counts down by hand, and one an op= grows: sroll_left's shape, the one the name rule misses
DEC_PASS_UNLISTED = """\
void seq_advance(seq_t *s, uint32_t k, const seq_sink_t *o)
{
    uint32_t dq = k << 8;
    int t;
    for (t = 0; t < NSEQT; t++) {
        seq_trk_t *tr = &s->t[t];
        SEQ_TRACK_DEADLINES(SD_DEC_ENTRY)
        s->player[t].sroll_left = s->player[t].sroll_left > dq ? s->player[t].sroll_left - dq : 0;
    }
    SEQ_SIX_DEADLINES(SD_DEC_ENTRY)
}
"""

DEC_PASS_ALLOWED = """\
void seq_advance(seq_t *s, uint32_t k, const seq_sink_t *o)
{
    uint32_t dq = k << 8;
    int t, i;
    for (t = 0; t < NSEQT; t++) {
        seq_trk_t *tr = &s->t[t];
        SEQ_TRACK_DEADLINES(SD_DEC_ENTRY)
        tr->age += dq;
    }
    SEQ_SIX_DEADLINES(SD_DEC_ENTRY)
    for (i = 0; i < 8; i++)
        if (s->rec_note[i])
            s->rec_age[i] += dq;
    SEQ_CLK_DEADLINES(SD_DEC_ENTRY)
}
"""

# (d) the bar: a bar hard-coded as 16 on the bar's counters (round R's SPP wrote `const int bar = 16` after the time
# signature was planned), in the shapes the sequencer had: a constant bar, a mask, a modulo, a multiple of 16
BAR_SIXTEEN = """\
static void do_start(seq_t *s, int from_top, const seq_sink_t *o)
{
    const int bar = 16;
    int bars = spp / bar;
}
"""

BAR_MASK = """\
static void six_tick(seq_t *s, const seq_sink_t *o)
{
    s->bar16 = (uint8_t)(s->bar_six & 15);
}
"""

BAR_TIMES = """\
static uint32_t to_change(const seq_t *s)
{
    uint32_t left = (s->song_rep > 1 ? s->song_rep - 1u : 0u) * 16u + in_bar;
    return left;
}
"""

# each spelling of a bar of 16 on its own (the u suffix either way, both operand orders), and the two operators whose
# operands are a line or a tick difference: fire_step's old `% 384u` and SPP's `bars_in * 32`
BAR_SPELLINGS = {
    "% 16u": "    uint32_t x = s->step_tick % 16u;\n",
    "* 16": "    uint32_t x = s->in_bar * 16;\n",
    "16 *": "    uint32_t x = 16 * s->count_in;\n",
    "* 32u": "    uint32_t x = s->bar_six * 32u;\n",
    "16u * (cast)": "    uint32_t x = 16u * (uint32_t)s->cl_left;\n",
    "line & 15u": "    int x = !(line & 15u);\n",
    "% 384u": "    int x = (next - line_base(s)) % 384u == 0u;\n",
    "% 384": "    int x = (next - line_base(s)) % 384 == 0;\n",
    "bars_in * 32": "    int32_t h = (int32_t)bars_in * 32;\n",
}


def spelled(body):
    return "static void six_tick(seq_t *s, const seq_sink_t *o)\n{\n" + body + "}\n"


BAR_OWN = """\
static uint32_t bar_now(const seq_t *s) { return 16u * (uint32_t)s->in_bar / 16u; }
static int bar_steps(const seq_t *s, const tpat_t *p)
{
    return s->bar16 % 16;
}
"""

FILLS = """\
static void fire_fills(seq_t *s, const seq_sink_t *o)
{
    int t, b = s->bar16 % 16;
}
"""


def lint(files):
    """The lint over a fixture directory: (exit code, its output). A file named seq.c gets the tree's allowlists"""
    with tempfile.TemporaryDirectory(prefix="lint_seq_clock_") as d:
        paths = []
        for name, text in files.items():
            (Path(d) / name).write_text(text)
            paths.append(str(Path(d) / name))
        r = subprocess.run([sys.executable, str(TOOL), *paths], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def lint_tree():
    r = subprocess.run([sys.executable, str(TOOL)], cwd=ROOT, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def lint_copy(edits):
    """The lint over a copy of the tree's app/seq/ with `edits` applied ((file, old, new) each): (code, output).
    --root makes the copy *the* tree, so the allowlist's exactness and the vanished-list checks are exercised"""
    with tempfile.TemporaryDirectory(prefix="lint_seq_clock_tree_") as d:
        for name in ("app/seq/seq.c", "app/seq/seq.h"):
            (Path(d) / name).parent.mkdir(parents=True, exist_ok=True)
            (Path(d) / name).write_text((ROOT / name).read_text())
        for name, old, new in edits:
            f = Path(d) / name
            text = f.read_text()
            assert old in text, f"the fixture's edit is not in {name}: {old!r}"
            f.write_text(text.replace(old, new, 1))
        r = subprocess.run([sys.executable, str(TOOL), "--root", d], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def case(label, files, want, needle=None, count=None):
    """Run a fixture (or the tree, files = None) and hold the lint to `want`: exit 1 with `needle` at `count` lines,
    or exit 0 with one summary line and no finding"""
    code, out = lint_tree() if files is None else lint(files)
    lines = [ln for ln in out.splitlines() if ln.strip()]
    if want == "fail":
        assert code == 1, f"{label}: expected exit 1, got {code}: {out}"
        hits = [ln for ln in lines if needle in ln]
        assert hits, f"{label}: no line names {needle!r}: {out}"
        if count is not None:
            assert len(hits) == count, f"{label}: {len(hits)} lines name {needle!r}, wanted {count}: {out}"
        for ln in hits:
            assert re.match(r".+\.[ch]:\d+: ", ln), f"{label}: not a file:line: what failed: {ln}"
    else:
        assert code == 0, f"{label}: expected exit 0, got {code}: {out}"
        assert len(lines) == 1, f"{label}: a clean run says one line: {out}"
    print(f"  ok   {label}")


def main():
    case("carry-plus: a countdown built with carry + a length fails", {"seq.c": CARRY_PLUS},
         "fail", "a countdown built with carry + a length", count=1)
    case("allowlist: six_tick's two arms (the clock itself) pass", {"seq.c": SIX_TICK}, "pass")
    case("allowlist: arp_fire's phrase clock passes", {"seq.c": ARP_FIRE}, "pass")
    case("allowlist: roll_fire's telescoping difference passes", {"seq.c": ROLL_FIRE}, "pass")
    case("allowlist: step_roll_fire's telescoping difference passes", {"seq.c": SROLL_FIRE}, "pass")
    case("allowlist exact: a third carry + in six_tick fails", {"seq.c": SIX_TICK_THIRD},
         "fail", "a countdown built with carry + a length", count=1)
    case("bare-carry: to_next = s->ext ? NEVER : carry fails", {"seq.c": BARE_CARRY},
         "fail", "assigned a bare carry", count=1)
    case("accum: clk_to_next += fails (and clk_to_next -= is named as not one)", {"seq.c": ACCUM},
         "fail", "accumulated in place", count=1)
    case("accum: the finding says why clk_to_next -= (int32_t)dq is not one",
         {"seq.c": ACCUM}, "fail", "keeps a tick's lateness", count=1)
    case("fields: a countdown field the list does not name fails",
         {"seq.h": FIELDS_FOO_H, "seq.c": LIST_C}, "fail", "seq_trk_t.foo_to_next", count=1)
    case("fields: a list that names them all passes, off_at and sub allowlisted",
         {"seq.h": FIELDS_FOO_H, "seq.c": FIELDS_LISTED_C}, "pass")
    case("dec-pass: a countdown counted down outside the list fails (sroll_left's shape)",
         {"seq.c": DEC_PASS_UNLISTED}, "fail", "counts sroll_left down", count=1)
    case("dec-pass: age and rec_age are the pass's own, allowlisted", {"seq.c": DEC_PASS_ALLOWED}, "pass")
    case("bar: a bar of 16 sixteenths (SPP's `const int bar = 16`) fails", {"seq.c": BAR_SIXTEEN},
         "fail", "a bar hard-coded as 16", count=1)
    case("bar: a counter masked to 16 (bar_six & 15) fails", {"seq.c": BAR_MASK},
         "fail", "a bar hard-coded as 16", count=1)
    case("bar: a counter in a group times 16u (the song's repeats) fails", {"seq.c": BAR_TIMES},
         "fail", "a bar hard-coded as 16", count=1)
    for label, body in BAR_SPELLINGS.items():
        case(f"bar: {label} fails", {"seq.c": spelled(body)}, "fail", "a bar hard-coded as 16", count=1)
    case("bar: bar_now and bar_steps are the bar's own", {"seq.c": BAR_OWN}, "pass")
    case("bar: fire_fills' % 16 (its figures are 16 sixteenths) passes, waived", {"seq.c": FILLS}, "pass")
    case("tree: app/seq/seq.c and seq.h pass, and the list is what it declares", None, "pass")
    # the tree's own file, in a copy --root points at: the allowlist's exactness both ways, and the list's presence
    code, out = lint_copy([("app/seq/seq.c", "live_less(s, carry + Pq)", "live_less(s, Pq)")])
    assert code == 1 and "arp_fire #1 entry (carry + Pq) finds no site" in out, (
        f"allowlist stale: a site that vanished did not fail the entry: {out}")
    print("  ok   tree-copy: an allowlist entry whose site vanished fails")
    code, out = lint_copy([("app/seq/seq.c", "    X(SD_MIN_EVENT, SD_DEC_COUNT, SD_FIRE_STEP, SD_PLAYING, tr->to_next, fire_step) \\\n", "")])
    assert code == 1 and "seq_trk_t.to_next is a countdown that SEQ_DEADLINES does not name" in out, (
        f"tree-copy: a field dropped from the list did not fail: {out}")
    print("  ok   tree-copy: a countdown dropped from the list fails")
    code, out = lint_copy([("app/seq/seq.c", "b = s->bar16 % 16;", "b = s->bar16;")])
    assert code == 1 and "the bar waiver's fire_fills #1 entry (s->bar16 % 16) finds no site" in out, (
        f"tree-copy: a bar waiver whose site vanished did not fail: {out}")
    print("  ok   tree-copy: a bar waiver whose site vanished fails")
    code, out = lint_copy([("app/seq/seq.c", "const int bar = (int)bar_now(s);", "const int bar = 16;")])
    assert code == 1 and re.search(r"app/seq/seq\.c:\d+: a bar hard-coded as 16 \(bar = 16: const int bar = 16;\)", out), (
        f"tree-copy: SPP's bar of 16 put back did not fail: {out}")
    print("  ok   tree-copy: SPP's bar of 16 put back fails")
    print("lint_seq_clock: ok")


if __name__ == "__main__":
    main()
