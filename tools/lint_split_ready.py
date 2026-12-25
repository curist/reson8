#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The first core's pair: the drums' scratch ends before the first core's first pair use, and nothing uses it as
scratch again until the shared track is posted (app/engine.c render_sub).

Why: the drums use the first core's bus pair as their scratch -- its left side is the kicks' feed (synth_kit_scratch:
app/engine.c render_drums, drum_slots) -- and the first core's voices render into that pair. A pair is cleared where a
track begins in it: by a track's first take (app/dsp/synth.c synth_take_voice, on a pair holding no track) and by a
track render's synth_bus_begin (the drums group's synth_render_trk). So the drums' remains need no clear of their own,
only to be done before the pair's first use.
The retired first rule: until step 7 (spec 4.7 item 2) a stretch cleared the pairs itself -- synth_prepare the second
core's, synth_split_ready the first core's after the drums -- and this lint held render_drums, then synth_split_ready,
then the first core's voices (2026-11-29: removing that call left make test and make check green). Those clears were
redundant once the voice queue's take cleared a pair at a track's first voice, and went; tests/host/bus_test.c's
dirty_pair_first_take holds what replaced them (both pairs dirty at a stretch's start, the takes give the clean pairs'
sink, bit for bit), and engine.c's host check that both pairs hold no track as a stretch starts.
The rule: in render_sub, from the first core's first pair use -- VOICE: the drums group's synth_render_trk(SY, 0, ...)
(the device's only range render until step 7's Task 14: its synth_render_on, now the host's), its first take from the
queue, ws_take0k() (ws_take0() before the voice queue), or a first synth_take_voice(SY, 0, ...); the core also as
ENG_CORE(0, ...): tools/lint_eng_core.py --
  * no render_drums( call anywhere after it: the drums render, and their scratch ends, before the pair's first use;
  * until synth_join_post (which posts the shared track the pair holds across the wait), no synth_kit_scratch( call
    and no call of a function of the file that reaches one (drum_slots, a helper: the file's functions read for it,
    transitively). The first core's kit post comes after synth_join_post (spec 1.5's order); the second core's (dg_post,
    when the first core's drums group is in) can run before it, which is why drum_post reaches no scratch of the first
    core's pair and the slots are drum_slots', the first core's alone.
A render_sub without render_drums, without a first pair use, or with no synth_join_post after it fails too: the shape
this rule reads is gone.
Each finding is one line: file:line: what failed. Exit 1 with them; quiet when clean. It reads the code, not comments.

    tools/lint_split_ready.py [--root DIR] [FILE ...]   (make lint; the default is app/engine.c under the repo, or
                                                         under --root for a test's copy)
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import csrc  # noqa: E402
from csrc import line_of  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
FILE = "app/engine.c"
FUNC = "render_sub"

HEAD = re.compile(rf"^[A-Za-z_][\w \t\*]*?\b{FUNC}[ \t]*\(")
DRUMS = re.compile(r"\brender_drums[ \t]*\(")
CORE0 = r"[ \t]*SY[ \t]*,[ \t]*(?:ENG_CORE[ \t]*\([ \t]*)?0[ \t]*,"   # (the core 0, or ENG_CORE(0, ...): lint_eng_core)
VOICE = re.compile(rf"\bws_take0k?[ \t]*\(|\bsynth_render_trk[ \t]*\({CORE0}|\bsynth_take_voice[ \t]*\({CORE0}")
POST = re.compile(r"\bsynth_join_post[ \t]*\(")
SCRATCH = "synth_kit_scratch"
CALL = re.compile(r"\b([A-Za-z_]\w*)[ \t]*\(")


def scratch_users(code):
    """the file's functions that reach synth_kit_scratch, transitively, and the call itself"""
    fns = {n: code[b0:b1] for n, (_, b0, b1) in csrc.functions(code).items()}
    users = {SCRATCH}
    grew = True
    while grew:
        grew = False
        for name, body in fns.items():
            if name not in users and any(c.group(1) in users for c in CALL.finditer(body)):
                users.add(name)
                grew = True
    return users


def body_of(code):
    """(start, end) offsets of render_sub's own code -- its head's opening brace to its match -- or None"""
    at = 0
    for line in code.splitlines(True):
        m = HEAD.match(line)
        if m and not line.rstrip().endswith(";"):
            start = at + line.find("{", m.end())
            if start < at or line.find("{", m.end()) < 0:     # a head whose brace is on a later line
                start = code.find("{", at + m.end())
            depth = 0
            for j in range(start, len(code)):
                depth += ({ "{": 1, "}": -1}).get(code[j], 0)
                if depth == 0:
                    return start, j + 1
            return None
        at += len(line)
    return None


def check(src, code, findings):
    """The drums' scratch against the first core's first pair use in render_sub, one finding a line it is not"""
    path = str(src)
    span = body_of(code)
    if span is None:
        findings.append(f"{path}:1: {FUNC} was not read: it is gone, or no longer in the shape this lint reads -- "
                        f"the drums' scratch against the first core's pair (the drums, its first use, the shared "
                        f"track's post) is unchecked")
        return None
    start, end = span
    body = code[start:end]
    drums = DRUMS.search(body)
    voice = VOICE.search(body)

    def at(m):
        return line_of(code, start + m.start())

    if drums is None:
        findings.append(f"{path}:{line_of(code, start)}: {FUNC} no longer calls render_drums: the drums render on "
                        f"the first core before its pair's first use, and their scratch is that pair -- the order this "
                        f"rule reads is gone")
        return None
    if voice is None:
        findings.append(f"{path}:{line_of(code, start)}: {FUNC}'s first core's voices were not read (no drums "
                        f"group's synth_render_trk(SY, 0, ...), no ws_take0k() and no synth_take_voice(SY, 0, ...)): "
                        f"the drums cannot be held to end before the pair's first use")
        return None
    for d in DRUMS.finditer(body, voice.start()):
        findings.append(f"{path}:{at(d)}: render_drums is called after the first core's first pair use "
                        f"({at(voice)}): the drums' scratch is that pair, so they would write into a track it holds, or "
                        f"render after the voices they come before (a pair is cleared only at a track's first take or "
                        f"a range render's synth_bus_begin: nothing clears the drums' remains after them)")
    post = POST.search(body, voice.end())
    if post is None:
        findings.append(f"{path}:{at(voice)}: {FUNC}'s first core uses its pair but no synth_join_post follows: the "
                        f"shared track the pair holds across the wait is never posted, and the pair's use as the "
                        f"drums' scratch after it cannot be held to come after the post")
        return None
    users = scratch_users(code)
    for c in CALL.finditer(body, voice.start(), post.start()):
        if c.group(1) in users and c.group(1) != "render_drums" and c.start() > voice.start():
            via = "" if c.group(1) == SCRATCH else f" (through {c.group(1)}, which reaches {SCRATCH})"
            findings.append(f"{path}:{at(c)}: {c.group(1)} is called between the first core's first pair use "
                            f"({at(voice)}) and synth_join_post ({at(post)}){via}: the first core's pair holds a "
                            f"track there (the shared one across the wait), and the drums' scratch would overwrite it "
                            f"(spec 1.5: the kit's post after the shared track's)")


def main(argv):
    global ROOT
    args = list(argv)
    if args[:1] == ["--root"]:            # (a test's copy of the tree: the rule over the real file, edited)
        if len(args) < 2:
            print("lint_split_ready: --root wants a directory")
            return 1
        ROOT = Path(args[1]).resolve()
        args = args[2:]
    paths = [Path(p) for p in args] if args else [ROOT / FILE]
    findings = []
    for p in paths:
        try:
            code = csrc.blank(p.read_text(errors="replace"))   # (prose and literals: no code)
        except OSError as e:
            print(f"lint_split_ready: {e}")
            return 1
        rel = p.resolve().relative_to(ROOT) if p.resolve().is_relative_to(ROOT) else p
        check(rel, code, findings)
    if findings:
        for f in findings:
            print(f)
        return 1
    print(f"Split scratch: {len(paths)} file(s), render_sub's drums before the first core's first pair use, and no "
          f"drums' scratch until the shared track is posted.")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
