#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The sequencer's countdowns are written from positions, and its deadlines are declared once (app/seq).

Why: on 2026-11-26 eight timing faults landed in app/seq, and the countdown-shaped ones were a countdown grown by a
length, or accumulated in place, instead of written from the position the event holds, so an event a tempo change or a
stall had moved drifted, burst or never came (the fixes: 06bed4b9, c73ddd7b, c76cd427; 06bed4b9 also fixed a rounding
fault -- six_q8 / 2u * halves, 1/256 short at an odd six_q8 -- which these rules do not catch, and the property tests
do). Stage 6 (2026-11-28) derived every
countdown from a position and made SEQ_DEADLINES the one list of the deadlines; this lint keeps both:
  (a) no countdown built as `carry + ...`, none assigned a bare `carry`, none accumulated in place (`_to_next +=`,
      `_to_off +=`). The allowlist is matched first, each entry with the reason it is legitimate. It is exact both
      ways: an entry that finds no site fails too, so the list cannot rot. `clk_to_next -= (int32_t)dq` is not an
      accumulation and is not failed: it keeps a tick's lateness (a stretch's end can leave one due just short of a
      period), not a scheduled length added to a countdown (spec §2). A bare carry is the old
      `to_next = s->ext ? NEVER : carry`: stopped, a countdown is NEVER, and running, it is written from a position.
  (b) every integer-typed `*_to_next` / `*_to_off` field of player_t, seq_trk_t and seq_t, and seq_off_t.off_at and
      kit_rt_t.sub, is named in SEQ_DEADLINES or allowlisted with its reason: a deadline outside the list is counted
      down by seq_advance's pass and fired by nothing.
  (c) every field seq_advance's countdown pass counts down is named in SEQ_DEADLINES or allowlisted. This is the
      check the name rule cannot make: the step roll's sroll_left was a countdown with neither suffix, and only
      reading the pass itself would have found a new one (spec stage 6; plan re-read item 5).
  (d) the bar is the time signature's (bar_now, bar_steps), never 16 sixteenths written out: in app/seq/seq.c, outside
      bar_now and bar_steps, no `& 15`, `% 16`, `% 384`, `16 *`, `* 16` or `* 32` (each with or without its `u`) with one
      of the bar's counters for an operand (step_tick, in_bar, bar_six, bar16, countin_six, count_in, a slot's rep or
      the song's song_rep, cl_left, a pointer's spp and the bars it gives, bars_in; a sixteenth that may be a line,
      line, and a tick difference from the lines' origin, line_base -- fire_step's old `% 384u` and SPP's old
      `bars_in * 32` had only these for operands; an operand in parentheses, or a cast's, counts if it holds one),
      and no `bar = 16`. Comparisons with 16 (`countin_six >= 16`) and `16u - x` are not read. It
      recurred: round R's SPP port wrote `const int bar = 16` (2026-12-16) after the time signature was planned (spec
      2026-12-16-meter-and-no-pattern, "A lint"). The waivers are matched first, exact both ways, each with its reason.
Each finding is one line: file:line: what failed, and when it failed before. Exit 1 with them; quiet when clean.
The tree's own app/seq/seq.c is the file the allowlists describe: there, a vanished list or pass fails too. A FILE
named on the command line (a fixture) is checked for the rules it does contain. It reads the code, not comments.

    tools/lint_seq_clock.py [--root DIR] [FILE ...]      (make lint; the default is app/seq/seq.c and app/seq/seq.h
                                                          under the repo, or under --root for a test's copy)
"""
import re
import sys
from collections import namedtuple
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FILES = ["app/seq/seq.c", "app/seq/seq.h"]
TREE, TREE_H = "app/seq/seq.c", "app/seq/seq.h"    # what the allowlists and the "is it still there" findings describe
FAULTS = "the eight timing faults of 2026-11-26 (06bed4b9, c73ddd7b, c76cd427)"

# ------------------------------------------------------------------ the allowlists, matched first
# (file, function, the occurrence in that function, a snippet of its line, why it is legitimate)
CarryOk = namedtuple("CarryOk", "file func nth code why")
CARRY_OK = [
    CarryOk(TREE, "six_tick", 1, "six_to_next = carry + s->six_cur",
            "the clock itself: the count-in's sixteenth is the last one's carry plus its own length (spec §4)"),
    CarryOk(TREE, "six_tick", 2, "six_to_next = carry + s->six_cur",
            "the clock itself: the sixteenth's own countdown, the one every position is measured in (six_cur)"),
    CarryOk(TREE, "arp_fire", 1, "carry + Pq",
            "the phrase clock: a phrase that lost the transport's grid times its next note from its own start, and "
            "T's difference telescopes, so nothing accumulates (spec §2)"),
    CarryOk(TREE, "roll_fire", 1, "carry + frac_q8(span",
            "a live roll: note k's gap is its own fractions' difference over the step at the tempo now -- a "
            "telescoping difference, not a length added to a countdown (spec §2)"),
    CarryOk(TREE, "step_roll_fire", 1, "carry + frac_q8(pl->sroll_span",
            "a step roll: the same difference, over the span and amount its strum froze (spec §2)"),
]
# (file, field, why it may be outside SEQ_DEADLINES): the pass counts it down, but it is no deadline
DEC_OK = [
    (TREE, "age",
     "not a deadline: the samples since the step fired, the origin its hits' fractions count from (spec §2)"),
    (TREE, "rec_age", "not a deadline: the samples since a live-recorded note began"),
    (TREE, "key_gap", "not a deadline: the samples since the track's last live key press, the key-group window's clock"),
]
# (struct, field, why the list does not name it): countdowns whose entry names a table or a companion field
FIELD_OK = [
    ("seq_off_t", "off_at",
     "the offs' entry names the table (X(..., tr->off, fire_off)): SD_DEC_OFFS and SD_MIN_OFFS count each pending "
     "entry's off_at down through off_mask"),
    ("kit_rt_t", "sub",
     "the kit's sounds share their track's entry (X(..., tr->sub_to_next, fire_sub)): SD_DEC_SUB counts them down "
     "through s->ksub, and kit_sub_next folds the soonest into tr->sub_to_next"),
]

# (file, function, the occurrence in that function, a snippet of its line, why it may count 16): the bar's waivers
BarOk = namedtuple("BarOk", "file func nth code why")
BAR_OK = [
    BarOk(TREE, "fire_fills", 1, "s->bar16 % 16",
          "upstream's (a552ed2e): the fills' figures (snares in eighths then sixteenths, a kick on the beats) are 16 "
          "sixteenths long in every time signature, so a bar of 12 plays their first 12"),
]
BAR_OWN = {"bar_now", "bar_steps"}     # the bar's own: where its length is read
BAR_WHEN = ("round R's SPP port wrote `const int bar = 16` (2026-12-16) after the time signature was planned, and a "
            "3/4 song drifts against its own arrangement when anything counts 16")

Src = namedtuple("Src", "path name code")          # a file as read: its path, its basename, its code (comments blanked)

CARRY = re.compile(r"\bcarry\s*\+")
COUNTDOWN = re.compile(r"(?:^|_)to_(?:next|off)$")
LVALUE = r"[A-Za-z_]\w*(?:[ \t]*(?:->|\.)[ \t]*[A-Za-z_]\w*|\[[^]\n]*\])*"
ASSIGN = re.compile(rf"(?P<lv>{LVALUE})[ \t]*=(?!=)[ \t]*(?P<rhs>[^;]*)")
ACCUM = re.compile(rf"(?P<lv>{LVALUE})[ \t]*\+=")
DEC_CALL = re.compile(rf"\bdec[ \t]*\([ \t]*&?[ \t]*(?P<lv>{LVALUE})")
DEF = re.compile(r"^[A-Za-z_][\w \t\*]*?\b(?P<name>[A-Za-z_]\w*)[ \t]*\(")
NOT_A_NAME = {"void", "int", "char", "const", "static", "unsigned", "signed", "volatile", "long", "short"}
DEC_ENTRY = re.compile(r"\w*_DEADLINES[ \t]*\([ \t]*SD_DEC_ENTRY[ \t]*\)")
DEFINE = re.compile(r"^[ \t]*#[ \t]*define[ \t]+SEQ_\w*DEADLINES[ \t]*\([ \t]*X[ \t]*\)")
X_ENTRY = re.compile(r"(?<![A-Za-z_])X\((?P<args>[^)]*)\)")
BAR_COUNTERS = re.compile(r"(?<![\w])(?:step_tick|in_bar|bar_six|bar16|countin_six|count_in|rep|song_rep|cl_left|spp"
                          r"|line|line_base|bars_in)(?![\w])")
BAR_OPS = re.compile(r"&[ \t]*15u?(?![\w])|%[ \t]*16u?(?![\w])|%[ \t]*384u?(?![\w])|(?<![\w])16u?[ \t]*\*(?![=*])"
                     r"|\*[ \t]*16u?(?![\w])|\*[ \t]*32u?(?![\w])")
BAR_SIXTEEN = re.compile(r"(?<![\w])bar[ \t]*=(?!=)[ \t]*16(?![\w])")
OPERAND = re.compile(rf"{LVALUE}")
CAST = re.compile(r"\([ \t]*(?:const[ \t]+)?[A-Za-z_]\w*[ \t]*\**[ \t]*\)")
TYPEDEF = re.compile(r"typedef[ \t]+struct[ \t]*\{(?P<body>[^{}]*?)\}[ \t]*(?P<name>[A-Za-z_]\w*)[ \t]*;", re.S)
STRUCTS = ("player_t", "seq_trk_t", "seq_t", "seq_off_t", "kit_rt_t")
TYPE_WORDS = {"volatile", "const", "unsigned", "signed", "long", "short", "struct", "enum"}
INT_TYPES = {"uint8_t", "uint16_t", "uint32_t", "uint64_t", "int8_t", "int16_t", "int32_t", "int64_t", "int",
             "char", "short", "long", "size_t", "bool", "_Bool", "uintptr_t"}


def blank_comments(text):
    """The code with each comment's characters blanked: offsets and line numbers kept, prose never read as code"""
    out, i = [], 0
    for m in re.finditer(r"/\*.*?\*/|//[^\n]*", text, re.S):
        out.append(text[i:m.start()])
        out.append(re.sub(r"[^\n]", " ", m.group(0)))
        i = m.end()
    out.append(text[i:])
    return "".join(out)


def line_of(code, offset):
    return code.count("\n", 0, offset) + 1


def field_of(lvalue):
    """The member a lvalue names: its last `->` / `.` part, without an index"""
    return re.split(r"->|\.", lvalue)[-1].split("[")[0].strip()


def display(src):
    try:
        return str(src.path.resolve().relative_to(ROOT))
    except ValueError:
        return str(src.path)


def in_file(src, rel):
    """Whether the allowlists' `rel` is the file this source is, by name: a fixture of that name gets its entries"""
    return src.name == Path(rel).name


def is_tree(src, rel=TREE):
    """Whether this is the tree's own file (by path, not by name): a copy of seq.c is checked, not certified"""
    return src.path.resolve() == (ROOT / rel).resolve()


def function_heads(code):
    """(line, name) for each function definition: a head at column 0, `;` not its last character"""
    heads = []
    for i, line in enumerate(code.splitlines(), 1):
        m = DEF.match(line)
        if m and not line.rstrip().endswith(";") and m.group("name") not in NOT_A_NAME:
            heads.append((i, m.group("name")))
    return heads


def func_at(heads, line):
    name = None
    for ln, n in heads:
        if ln > line:
            break
        name = n
    return name


def x_entries(code):
    """SEQ_DEADLINES' entries: (line, field argument) for each X(...) in a `#define SEQ_...DEADLINES(X)` block"""
    entries, inside = [], False
    for i, line in enumerate(code.splitlines(), 1):
        cont = line.rstrip().endswith("\\")
        if inside:
            for m in X_ENTRY.finditer(line):
                args = [a.strip() for a in m.group("args").split(",")]
                if len(args) >= 5:
                    entries.append((i, args[4]))
            inside = cont
        elif DEFINE.match(line):
            inside = cont
    return entries


def struct_fields(code):
    """(line, struct, field, integer_typed) for each field of the structs this rule is about"""
    out = []
    for m in TYPEDEF.finditer(code):
        name = m.group("name")
        if name not in STRUCTS:
            continue
        body, at = m.group("body"), m.start("body")
        for decl in body.split(";"):
            here, at = at, at + len(decl) + 1
            if not decl.strip() or decl.lstrip().startswith("#"):
                continue
            toks = decl.split()
            i = 0
            while i < len(toks) and toks[i] in TYPE_WORDS:
                i += 1
            if i >= len(toks):
                continue
            integer = any(w in INT_TYPES for w in toks[:i + 1])
            for part in " ".join(toks[i + 1:]).split(","):
                fm = re.match(r"(?P<ptr>\(?\*?)[ \t]*(?P<n>[A-Za-z_]\w*)", part.strip())
                if fm and "*" not in fm.group("ptr"):
                    out.append((line_of(code, here), name, fm.group("n"), integer))
    return out


def dec_pass(code):
    """The countdown pass: the code between its first and its last SEQ_..._DEADLINES(SD_DEC_ENTRY) expansion, those
    expansions blanked -- so the hand-written decrements among them are what is left to read. (offset, text)"""
    ms = list(DEC_ENTRY.finditer(code))
    if not ms:
        return None, 0
    start, end = ms[0].start(), ms[-1].end()
    body = DEC_ENTRY.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), code[start:end])
    return body, start


def statements(body):
    """(offset, text) for each ; statement of a block"""
    out, pos = [], 0
    for stmt in body.split(";"):
        out.append((pos, stmt))
        pos += len(stmt) + 1
    return out


def self_countdown(stmt):
    """A countdown counted down by hand in the pass: X = X > dq ? X - dq : 0 -- an assignment, not an op="""
    m = ASSIGN.search(stmt)
    if not m:
        return []
    field = field_of(m.group("lv"))
    return [m] if re.search(rf"\b{re.escape(field)}\b[ \t]*-[ \t]*dq", m.group("rhs")) else []


def check_carry(src, findings):
    """(a) the carry form -- the allowlist first, each site with the reason it is legitimate -- and, in the tree's
    own file, the allowlist's exactness: a stale entry fails as a site does"""
    heads, seen, sites = function_heads(src.code), {}, []
    for i, line in enumerate(src.code.splitlines(), 1):
        for _ in CARRY.finditer(line):
            func = func_at(heads, i)
            seen[func] = seen.get(func, 0) + 1
            sites.append((i, func, seen[func], line))
    used = set()
    for line, func, nth, text in sites:
        hit = next((e for e in CARRY_OK if in_file(src, e.file) and e.func == func and e.nth == nth), None)
        if hit is not None and hit.code in text:
            used.add(hit)
            continue
        findings.append(f"{display(src)}:{line}: a countdown built with carry + a length ({text.strip()}); "
                        f"{FAULTS} all came from this -- a countdown is written from its position")
    for e in CARRY_OK:
        if not is_tree(src, e.file) or e in used:
            continue
        head = next((ln for ln, n in heads if n == e.func), 1)
        which = ("no longer describes the site there"
                 if any(func == e.func and nth == e.nth for _, func, nth, _ in sites) else "finds no site")
        findings.append(f"{display(src)}:{head}: the carry allowlist's {e.func} #{e.nth} entry ({e.code}) {which}: "
                        f"{e.why} -- re-read it, or prune it")
    return len(sites)


def check_accum(src, findings):
    """(a) a countdown accumulated in place"""
    for m in ACCUM.finditer(src.code):
        if COUNTDOWN.search(field_of(m.group("lv"))):
            findings.append(
                f"{display(src)}:{line_of(src.code, m.start())}: a countdown accumulated in place "
                f"({re.sub(r'[ \t]+', ' ', m.group(0))} ...); a countdown is written from its position, never grown "
                f"by a length -- the MIDI clock's old clk_to_next += was one, and {FAULTS} came from this class "
                f"(clk_to_next -= (int32_t)dq is not one: it keeps a tick's lateness, not a scheduled length)")


def check_bare_carry(src, findings):
    """(a) a countdown assigned a bare carry"""
    for m in ASSIGN.finditer(src.code):
        field = field_of(m.group("lv"))
        if not COUNTDOWN.search(field):
            continue
        rhs = m.group("rhs").strip()
        if (rhs.split(":")[-1].strip() if "?" in rhs else rhs) == "carry":     # a ternary's last arm
            findings.append(
                f"{display(src)}:{line_of(src.code, m.start())}: {field} assigned a bare carry ({rhs}); stopped, a "
                f"countdown is NEVER, and running one is written from its position -- the old "
                f"to_next = s->ext ? NEVER : carry was this, and {FAULTS} came from this class")


def check_fields(src, listed, findings):
    """(b) the declarations are the list"""
    for line, struct, field, integer in struct_fields(src.code):
        if not integer or field in listed or not COUNTDOWN.search(field):
            continue
        if any(s == struct and f == field for s, f, _ in FIELD_OK):
            continue
        findings.append(
            f"{display(src)}:{line}: {struct}.{field} is a countdown that SEQ_DEADLINES does not name; a deadline "
            f"outside the one list is counted down by seq_advance's pass and fired by nothing -- {FAULTS} were "
            f"countdowns nothing kept")


def check_dec_pass(src, listed, findings):
    """(c) the countdown pass's fields are the list"""
    body, start = dec_pass(src.code)
    if body is None:
        return 0, 0
    found, read = 0, 0
    for stmt_off, stmt in statements(body):
        if "dq" not in stmt:
            continue
        for m in list(ACCUM.finditer(stmt)) + list(DEC_CALL.finditer(stmt)) + self_countdown(stmt):
            read += 1
            field = field_of(m.group("lv"))
            if field in listed or any(f == field and in_file(src, file) for file, f, _ in DEC_OK):
                continue
            findings.append(
                f"{display(src)}:{line_of(src.code, start + stmt_off + m.start())}: seq_advance's countdown pass "
                f"counts {field} down, but SEQ_DEADLINES does not name it; the name rule alone misses a countdown "
                f"with neither suffix -- the step roll's sroll_left was one until stage 6 (2026-11-28), and a "
                f"countdown outside the one list is how 06bed4b9, c73ddd7b and c76cd427 happened")
            found += 1
    return found, read


def group_before(text, end):
    """The operand that ends at text[:end] on its line: a balanced (...) group or a lvalue"""
    i = end
    while i > 0 and text[i - 1] in " \t":
        i -= 1
    if i and text[i - 1] == ")":
        depth, j = 0, i - 1
        while j >= 0:
            depth += {")": 1, "(": -1}.get(text[j], 0)
            if depth == 0:
                return text[j:i]
            j -= 1
        return text[:i]
    m = re.search(rf"(?:{LVALUE})$", text[:i])
    return m.group(0) if m else ""


def group_after(text, start):
    """The operand that starts at text[start:] on its line: a balanced (...) group, a cast with its operand, or a lvalue"""
    i, out = start, ""
    while i < len(text) and text[i] in " \t":
        i += 1
    while i < len(text) and text[i] == "(":
        depth, j = 0, i
        while j < len(text):
            depth += {"(": 1, ")": -1}.get(text[j], 0)
            if depth == 0:
                break
            j += 1
        group, i = text[i:j + 1], j + 1
        out += group
        if not CAST.fullmatch(group):
            return out                    # (a group, not a cast: the operand)
        while i < len(text) and text[i] in " \t":
            i += 1
    m = OPERAND.match(text, i)
    return out + (m.group(0) if m else "")


def check_bar(src, findings):
    """(d) a bar hard-coded as 16: the waivers first, each with its reason, and in the tree's own file their exactness"""
    heads, seen, sites = function_heads(src.code), {}, []
    lines = src.code.splitlines()
    for i, line in enumerate(lines, 1):
        func = func_at(heads, i)
        if func in BAR_OWN:
            continue
        hits = [m.group(0) for m in BAR_SIXTEEN.finditer(line)]
        for m in BAR_OPS.finditer(line):
            if BAR_COUNTERS.search(group_before(line, m.start())) or BAR_COUNTERS.search(group_after(line, m.end())):
                hits.append(re.sub(r"[ \t]+", " ", m.group(0)))
        for what in hits:
            seen[func] = seen.get(func, 0) + 1
            sites.append((i, func, seen[func], line, what))
    used = set()
    for line, func, nth, text, what in sites:
        hit = next((e for e in BAR_OK if in_file(src, e.file) and e.func == func and e.nth == nth), None)
        if hit is not None and hit.code in text:
            used.add(hit)
            continue
        findings.append(f"{display(src)}:{line}: a bar hard-coded as 16 ({what}: {text.strip()}); the bar is the time "
                        f"signature's (bar_now, bar_steps) -- {BAR_WHEN}")
    for e in BAR_OK:
        if not is_tree(src, e.file) or e in used:
            continue
        head = next((ln for ln, n in heads if n == e.func), 1)
        which = ("no longer describes the site there"
                 if any(func == e.func and nth == e.nth for _, func, nth, _, _ in sites) else "finds no site")
        findings.append(f"{display(src)}:{head}: the bar waiver's {e.func} #{e.nth} entry ({e.code}) {which}: "
                        f"{e.why} -- re-read it, or prune it")
    return len(used)


def main(argv):
    global ROOT
    args = list(argv)
    if args[:1] == ["--root"]:            # (a test's copy of the tree: the allowlists' exactness is checked there)
        if len(args) < 2:
            print("lint_seq_clock: --root wants a directory")
            return 1
        ROOT = Path(args[1]).resolve()
        args = args[2:]
    paths = [Path(p) for p in args] if args else [ROOT / f for f in FILES]
    sources = []
    for p in paths:
        try:
            sources.append(Src(p, p.name, blank_comments(p.read_text(errors="replace"))))
        except OSError as e:
            print(f"lint_seq_clock: {e}")
            return 1
    entries = [e for src in sources for e in x_entries(src.code)]
    listed = {field_of(f) for _, f in entries}
    findings, sites, allowed, waived = [], 0, 0, 0
    for src in sources:
        sites += check_carry(src, findings)
        check_accum(src, findings)
        check_bare_carry(src, findings)
        if src.name == Path(TREE).name:    # (the bar's rule is seq.c's: the header declares, it counts nothing)
            waived += check_bar(src, findings)
        check_fields(src, listed, findings)
        found, read = check_dec_pass(src, listed, findings)
        allowed += read - found
        if is_tree(src):                   # the tree's own file must still be what this lint reads
            if not x_entries(src.code):
                findings.append(f"{display(src)}:1: SEQ_DEADLINES' X(...) entries were not read: the one list of the "
                                f"deadlines is gone, or no longer in the shape this lint reads")
            if dec_pass(src.code)[0] is None:
                findings.append(f"{display(src)}:1: seq_advance's countdown pass was not read: its "
                                f"SEQ_..._DEADLINES(SD_DEC_ENTRY) expansions are gone")
        if is_tree(src, TREE_H) and not [m for m in TYPEDEF.finditer(src.code) if m.group("name") in STRUCTS]:
            findings.append(f"{display(src)}:1: player_t, seq_trk_t, seq_t, seq_off_t and kit_rt_t were not read: "
                            f"the declarations are no longer in the shape this lint reads")
    if findings:
        for f in findings:
            print(f)
        return 1
    print(f"Sequencer clock: {sites} carry + sites, all allowlisted; {len(listed)} countdown fields declared once "
          f"in {len(entries)} entries; {allowed} hand-written decrements in the pass, allowlisted; no bar of 16 "
          f"({waived} waived).")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
