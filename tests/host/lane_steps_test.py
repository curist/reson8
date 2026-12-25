#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A lane holds the 64 values of one page of its pattern (pattern.h lane_t, `used` = 1 + the page), so a step's place in
val[] is LV(step), not the step: with a pattern past 64 steps, val[step] writes into the next lane and neither the
compiler nor a sanitizer sees it (the lanes are one array). Every subscript of a lane's `val` in app/ code (`.val[` and
`->val[`) must be LV(...) or an integer literal, or listed below by file and function with the reason it is a page's own
index. A memcpy / memset of a lane's val takes PAGE_STEPS, never NSTEP. Comments and strings don't count.
(Ours, S10 of the variable-patterns landing: the rule for a failure that compiles. Upstream has no such test.)
   tests/host/lane_steps_test.py [ROOT]"""
import re
import sys
from pathlib import Path

ROOT = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2]
# Each entry: how many non-LV subscripts the function has, and why each is not a step's place in a lane.
#   "own":  a page's own index, i < PAGE_STEPS: the whole lane is walked, or copied as one page (its page set by
#           lane_page / lane_alloc's step), never a step number
#   "text": a knob's or a list row's val, characters, not a lane
#   (a MOD lane's steps past 64 go through mod_val_at / mod_lane_pg / mod_lane_pgw, LV(step) on the page's lane)
REVIEWED = {
    "app/host.c": {"expect_more": 3,                              # own (expect lane), text (knobtext x2)
                   "song_cmd": 1,                                 # own (rawlane's k)
                   "steps_print": 2},                             # own (s < PAGE_STEPS, the lane's page added to the number)
    "app/dump.c": {"dump_patterns": 8},                           # own (a pattern-wide lane's field, EU_AT(sound) + field
                                                                  #  and EU_NOTE, never a step's place)
    "app/pages/knob_text.c": {"kv_bar": 2},                       # text
    "app/pages/knobs.c": {"draw_knobs": 2},                       # text
    "app/pages/lists.c": {"list_add_raw": 2},                     # text
    "app/pages/hits.c": {"hits_used": 2, "undo_hits": 2, "lane_drop_empty": 1},   # own (every value of every lane)
    "app/project.c": {"patterns_clamp": 15},                      # own (each lane's 64 values, whatever its page; a
                                                                  #  drum lengths lane's: a sound's byte, st < NDRUM; a
                                                                  #  Euclid lane's: its field, st < PAGE_STEPS)
    "app/seq/seq.c": {"drum_pos": 1,                             # own (a drum lengths lane's byte for sound i, i < NDRUM:
                                                                  #  pattern.h LANE_DLEN, never a step)
                        "eu_v": 2},                               # own (a Euclid lane's field, i <= EU_NOTE, never a step:
                                                                  #  its test and its read)
    "app/seq/pattern.c": {"lane_alloc": 1,                        # own (a new lane's 64 values to none)
                          "mod_lane_drop": 1,                     # own (a page's lane wiped)
                          "step_clear_notes": 1},                 # own (is any value of the lane left)
    "app/ui/edits.c": {"pat_copy_lanes": 2,                        # own (a lane copied as its page)
                       "act_double": 3},                           # own (Euclid's field, EU_AT(e) + a field, never a step)
    "app/ui/stages.c": {"lane_room": 1,                            # own (a lane's last value, from its end)
                        "take_xch": 1},                            # own (a take_t's at: seq.c noted it as LV(step))
    "app/ui/mod.c": {"mod_retarget": 3},                           # own (each page's lane, clamped)
}


def code_only(s):
    """comments, strings and characters as spaces, the lines kept"""
    pat = re.compile(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", re.S)
    return pat.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), s)


def subscripts(text):
    """[(function, subscript text)] for each lane val subscript in text; ('', ...) outside functions"""
    out, fn, name = [], "", ""
    for line in code_only(text).split("\n"):
        line = re.sub(r"__attribute__\s*\(\([^)]*\)\)\s*", "", line)
        m = re.match(r"^(?!typedef|struct \w+ {|enum|extern)[A-Za-z_][\w \t*(),]*?\b(\w+)\(", line)
        if m and line[:1].strip():
            name = m.group(1)
            if "{" in line:
                fn = name
        if line.startswith("{"):
            fn = name
        for m in re.finditer(r"(?:\.|->)val\s*\[", line):
            i, depth = m.end(), 1
            while i < len(line) and depth:
                depth += (line[i] == "[") - (line[i] == "]")
                i += 1
            out.append((fn, line[m.end():i - 1].strip() if depth == 0 else "?"))
        for m in re.finditer(r"(?:lane\[[^\]]*\]|\bL|\bl|\blane)\s*(?:\.|->)val\b(?!\s*\[)", line):    # (the whole array: a pointer to it, or a copy)
            if not re.search(r"\b(?:memcpy|memset|memcmp)\s*\(.*\bPAGE_STEPS\b|sizeof", line):
                out.append((fn, "<pointer>"))
        for m in re.finditer(r"\b(?:memcpy|memset)\s*\([^;]*\bval\b[^;]*\bNSTEP\b", line):
            out.append((fn, "NSTEP size"))
        if line.startswith("}") or (fn and line[:1].strip() and line.rstrip().endswith("}")):
            fn = ""
    return out


def ok(sub):
    return re.fullmatch(r"LV\(.*\)|\d+", sub) is not None


def main():
    bad, total, seen = 0, 0, {}
    files = [p for x in ("*.c", "*.h") for p in sorted((ROOT / "app").rglob(x))
             if not {"build", "web"} & set(p.relative_to(ROOT / "app").parts)]
    for p in files:
        for fn, sub in subscripts(p.read_text()):
            total += 1
            if not ok(sub):
                d = seen.setdefault(str(p.relative_to(ROOT)), {})
                d.setdefault(fn, []).append(sub)
    for f in sorted(set(seen) | set(REVIEWED)):
        got, want = seen.get(f, {}), REVIEWED.get(f, {})
        for fn in sorted(set(got) | set(want)):
            if len(got.get(fn, [])) != want.get(fn, 0):
                print(f"FAIL {f} {fn or '(outside functions)'}: val[{', '.join(got.get(fn, []))}] "
                      f"{len(got.get(fn, []))} times, reviewed {want.get(fn, 0)} (see this file's top)")
                bad += 1
    print(f"{total} lane val subscripts" + ("" if bad else ", every one LV(), a literal or reviewed"))
    return bad != 0


if __name__ == "__main__":
    sys.exit(main())
