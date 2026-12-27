# SPDX-License-Identifier: MPL-2.0
"""songkit: a song for the host simulator written as Python, written out as a .xy score.

A song is tracks, clips and paragraphs:
  Clip       what one track plays in a paragraph, up to sixteen bars (a pattern holds NSTEP 256 steps)
  Track      a preset and its knobs; its distinct clips become its patterns, numbered in the order they are first used
  Paragraph  a scene: which track plays which clip, which tracks are muted; a track left out rests (an empty pattern:
             what it was sounding rings out), a muted one is silenced
  Song       the paragraphs in order under a project's name, played from the Song page with a scene check half a bar
             into each paragraph. Which slot it goes to on a unit is not the song's: tools/song_to_unit.py chooses

The pieces compose. A figure played over roots (line), voicings as stabs, picking or held chords, drums from step
strings, notes written out; clips layer (a + b) and follow one another (a.then(b)).

A song file builds its Song and calls song.main(): it writes the .xy into build/demos/scores/ (--out DIR elsewhere;
none is committed: tools/demo_scores.py makes them for what needs one), and with
--check renders it on the host with the peaks (synth voices, the modelled load) of each paragraph, and hears the mix:
each track rendered alone too (render.sh STEMS=1's stems, side by side), each paragraph prints every track's dB under
the mix while it sounds and warns of a track MIX_UNDER_DB or more under it, one that dies away under its own held
notes (MIX_HELD), and a gap in the mix (analyze.py's: 250 ms or more of silence). The levels are analyze.py's, run by
a Python with numpy and scipy (this one, else uv's); without one the peaks print alone.
tools/demos/rubber_squelch.py is one; tools/lint_demos_xy.py regenerates every one into a directory of its own.

Units: a step is a sixteenth, counted from 0 inside a clip (the score's steps count from 1; at(bar, step) counts
bars too); a length is in steps (0.25 a quarter of one); a velocity is 1..127; a porta is the trick's value 1..9, 0
none.

A step's A:B condition (Clip.chance) counts the track's passes of its pattern, and the count restarts only when the
track plays a different pattern (a rest is one): a pattern two consecutive paragraphs share keeps counting, so its
second paragraph does not begin at pass 1. Give the later paragraph a clip of its own (a different pattern) where its
conditions should start over.

What a project saves is a song's to write: a step's locks, condition, nudge and tricks (Clip.lock, .chance, .nudge,
.trick), a pattern's scale, note length, groove amount and lock shape (Clip.pattern), its record quantise
(Clip.record_quant), the project's groove type and master (Song.groove, Song.master), a track's knobs and
raw parameters. What is done while it plays is not: a throw, a key played, a scene switched by hand are gestures (the
host's throw, play and scene), and the weave, shot, key and tap scripts drive the UI; a score that wants them writes
them after the song's own lines.

Typed fields (each by name, checked when the score is built; `knobs=` and `params=` stay as the escape hatch):
  Slot(effect, k1, k2, k3, mix, extras, mode)   an effect in a place: Track insert1 and insert2 (the catalog; mode,
             three knobs, mix, four extras), fx (the send's slot of FX I / FX II
             as the panel maps it: a delay's knobs shift up one and its first extra is its feedback-side knob, a
             reverb's first extra is the mode byte and its second the fourth knob), and Master.fx (CLIP's neighbour:
             the master's effect, k3 and the extras after it; its first extra is a reverb's mode). Track lowcut: the
             low cut. A value is a number or a name of the knob's list (spaces as _).
  Master(eq, clip, fx, perc, mel, comp, pump, level)   the master's parts; Pump(amount, by, release, accent), by a
             track number, "kick" or "metro". Song.master takes this or the raw dict of mst names.
  Track mix ("on", "mute", "wet") and mixk (a kit's sounds muted at the mixer): the mixer's, saved in the project
             (MIXR). A solo is not saved (ui.solo): Song.solo is a gesture written after the song's own lines
  Paragraph kmute {kit: sounds} (the kit's place among the kits, 1..4: a scene's sound mutes; every paragraph writes
             its own once one does), cond Conductor(key, scale, degree) (a scene's conductor; an unset field keeps the
             paragraph before's), weave WeavePat (the WEAVE track's pattern the scene plays)
  Track weave (source track, its clip or pattern number, rule), weave_cued=True for PLAYS on WEAVE (default
             always). Set these after creating the tracks to weave a track with itself. woven(a, b, rule): a clip
             the host makes of two others; weave_pat(bars, steps): a WEAVE-track pattern
  Song.setup Setup(metronome, countin, recmode, sceneat), Song.loop (the song loops)
  Clip.euclid(sound, pulses, length, offset, vel, note): a Euclid entry of the pattern (SEQ's Euclid page; a kit's sound
             1..11, a synth track's 1 with its note), hits played with the steps, never written into them; Clip.drum_len
             (sound, steps): a kit sound's own length (DRM LEN; 0 the pattern's); Clip.direction: the pattern's play
             direction (PLAY DIR: forward reverse pingpong random). All three are the pattern's, not a step's: a clip that
             has them joins another (+) only where they agree, and follows none (then)
  Track group ("drums", "melodic"): a synth track's Play 2 GROUP, the bus and master filter it goes through (None:
             its engine's). Paragraph stop: the tracks the scene plays no pattern on ("-", the panel's No pattern: a track
             stopped, where one left out rests on an empty pattern and one muted keeps playing silenced)
  The MOD track (app/seq/pattern.h, the manual's "The MOD track"): mod_pat(length, scale, *lanes) a MOD pattern,
             length 1..256 MOD steps, scale the sixteenths a step (1 2 3 4 5 6 8 16: 16 a bar a step, so 256 steps are 256
             bars), at most 8 lanes; lane(target, param, shape, steps={step: v}, bars={bar: v}) a lane: target a Track
             (T1..T8, FX I, FX II) or "mst" (the master), param the host's name (a knob's, a kit key's dK.NAME, or a
             master name: lo mid hi dfilt melf mfilt fres ..), shape step ramp slow_start slow_end smooth (or the host's
             linear ease_in ease_out), values numbers by MOD step (0-based) or by bar from the pattern's start (turned
             into steps by the scale; a bar that falls between steps is refused). Paragraph mod: the MOD pattern its
             scene plays (None: none, as a new scene; two paragraphs with the same one carry it on across them, another
             starts it at step 1), modmute: MOD muted in the scene (scenemute's 11th character). A target the panel
             cannot make a lane of (pages/mod_lanes.c mod_target_ok, asked of the host's `modtargets` with the song's tracks set
             up: a choice such as an engine or a type, a player's knob, COND and THROW, the master's effect type, pump
             source and accent), a value outside the target's range, a step past the pattern's length, a ninth lane, a
             ninth MOD pattern, and the locks and MOD lanes together over the project's 96 lanes (the host counts them)
             are refused when the score is built. Song.lanes(): the lanes the project uses (locks, then with MOD's;
             None when the score writes no MOD, which the probe never counts)
Not here yet: the time signature (the host's `meter N/D`): songkit counts a bar as 16 steps throughout (clips, MOD
lanes by bar, the paragraphs' marks), so a meter needs that unit first.
Impossible from a score, so not here: the Setup flags past those (theme, large type, lights, clock, send notes, USB,
autosave, loop throws, CC out, scenes out, AUDIO TO, Bluetooth MIDI, CC in, MOD VIEW), user presets and kits, a kit
sound's tune lane, the starting scene and selected track, and a delay's ping width (it has no name in the host).
A scene's conductor degree is a state the panel cannot make (only this score writes one; the unit plays it).

Every name a song writes (knob, parameter, effect, groove, trick, scale, preset, band, value) is looked up in the host's
own `names` listing, run once per process (make host first), and a bad one fails the build with where it was used and
the nearest valid names.
"""
from __future__ import annotations

import argparse
import difflib
import functools
import json
import os
import re
import subprocess
import sys
import tempfile
from collections.abc import Iterable, Mapping, Sequence
from dataclasses import dataclass, field
from pathlib import Path
from dataclasses import replace
from typing import Literal, NamedTuple, TypeAlias

ROOT = Path(__file__).resolve().parents[2]
NOTE = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
FLAT = {"Db": "C#", "Eb": "D#", "Gb": "F#", "Ab": "G#", "Bb": "A#"}
NSTEP, NPATT, NTRK = 256, 8, 8                    # app/seq/pattern.h: steps a pattern, patterns a track, tracks
WV_NSTEP = 64                                     # the WEAVE track's steps a pattern (wvpat_t: four bars)
JUMP_LAST = 69                                    # a jump trick's last value, 0-based (steps 253: the host's 1..70)
COND, THROW, FX1, FX2 = 9, 10, 11, 12            # the tracks past the eight: the conductor and the throws are
PROJECT = "# songkit project: "                  # the score's line naming its project (song_to_unit.py reads it)
PROJECT_NAME = r"\S{1,15}"                       # a project's name on a unit: one word of 1..15 characters (the store's
                                                 # name field; song_to_unit.py refuses any other, so a Song does too)
NSEQ = THROW                                     # sequenced (a scene picks their patterns), the two FX take knobs
BAR = 16                                          # steps a bar
MAX_BARS = NSTEP // BAR                           # a clip's bars (patterns of 16 bars: format 37)
WV_BARS = WV_NSTEP // BAR

Pitch: TypeAlias = "str | int"                    # a name (C4 = 60, sharps or flats) or a MIDI number
Chord: TypeAlias = "tuple[Pitch, ...]"            # the notes struck together, low to high
Cell: TypeAlias = "tuple[int, int, float, int, int]"   # a figure's note: step, semitones over the root, len, vel, porta
Figure: TypeAlias = "Sequence[Cell]"              # one bar of a line
Written: TypeAlias = "tuple[int, int, float, int, Pitch | Chord]"   # notes(): bar, step, len, vel, a note or a chord
Hits: TypeAlias = "dict[int, str]"                # a kit's sound (1..11) -> one character a step
NUDGE = 12                                        # ticks either way (24 a step)
L_MAX = 511                                       # bytes of a score line the host reads (host.c words: a 512 buffer)
HOST = ROOT / "build/app/host/reson8_host"
WEAVE_RULES = ("bars", "steps", "rhythm", "pitch")   # (the host's weaveset / weave rules: host.c RN2; the test pins it)
KINDS = frozenset(("knob param kitknob mst engine value effect insert insert2 voicefx master fx groove trick padscale "
                   "condscale condmode throw preset band mixer scene setting").split())
MIX = ("on", "mute", "wet")
GROUPS = ("drums", "melodic")                     # a track's group (Play 2's GROUP; the host's `group`)
DIRS = ("forward", "reverse", "pingpong", "random")   # a pattern's play direction (pattern.h DIR_*; the host's `pdir`)
EU_MAX = 64                                       # a Euclid entry's own length (pattern.h EU_MAX)
DLEN_MAX = 254                                    # a drum's own length (pattern.h DLEN_MAX)                       # a track's channel at the mixer
METRONOME, COUNTIN = ("off", "rec", "on"), ("off", "1", "2", "note")
RECMODE, SCENEAT = ("auto", "overdub", "replace", "extend"), ("bar", "2", "4", "end")
NKIT = 4                                          # kit tracks a scene keeps sound mutes for (pattern.h NKITM)
NLANE, NMODL = 96, 8                              # the project's lanes (locks and MOD), a MOD pattern's lanes (pattern.h)
MOD_SCALES = (1, 2, 3, 4, 5, 6, 8, 16)            # sixteenths a MOD step (host.c modpat's SC from TS_1)
MOD_BIT = 10                                      # MOD's place in a scene's mute (pattern.h MOD_BIT: scenemute's 11th)
MOD_SHAPES = {"step": "step", "ramp": "linear", "linear": "linear", "glide": "linear", "slow_start": "ease_in",
              "ease_in": "ease_in", "slow_end": "ease_out", "ease_out": "ease_out", "smooth": "smooth"}


def norm(s: object) -> str:
    """a name as the host compares it: case-blind, '_' for ' '"""
    return str(s).replace("_", " ").casefold()


class Names:
    """the host's `names` listing: kind -> the names, and the value names of each knob"""

    def __init__(self, text: str) -> None:
        self.kind: dict[str, list[str]] = {}
        self.value: dict[str, list[str]] = {}
        self.engine: dict[int, str] = {}                  # (an engine's own number: the id a knob or param writes)
        for ln in text.splitlines():
            k, _, rest = ln.partition(" ")
            if k not in KINDS or not rest:
                continue
            if k == "value":
                knob, _, v = rest.partition(" ")
                self.value.setdefault(knob, []).append(v)
            elif k == "engine":
                num, _, nm = rest.partition(" ")
                if not nm or not num.isdigit():
                    raise RuntimeError("songkit: the host's `names` lists no engine numbers: rebuild the host "
                                       "(make host)")
                self.kind.setdefault(k, []).append(nm)
                self.engine[int(num)] = norm(nm)
            else:
                self.kind.setdefault(k, []).append(rest)
        missing = sorted((KINDS - {"value"}) - set(self.kind))
        if missing or not self.value:
            raise RuntimeError(f"songkit: the host's `names` lists no {', '.join(missing) or 'value'}: rebuild the "
                               "host (make host)")

    def has(self, kind: str, name: object) -> bool:
        return norm(name) in {norm(n) for n in self.kind.get(kind, ())}

    def check(self, kind: str, name: object, where: str, pool: Sequence[str] | None = None) -> None:
        """a name of that kind, or ValueError naming it, where it was used, and the nearest valid names"""
        pool = self.kind.get(kind, []) if pool is None else pool
        if norm(name) in {norm(n) for n in pool}:
            return
        near = difflib.get_close_matches(norm(name), [norm(n) for n in pool], 4, 0.4)
        raise ValueError(f"songkit: {where}: no {kind} {name!r}; "
                         + (f"nearest: {', '.join(near)}" if near else f"valid: {', '.join(list(pool)[:12])} ..."))


def first_tap(lines: Sequence[str]) -> int:
    """the first line of the song's own that taps a key: a score's checks, saves and lyric lines come after it (a
    comment cannot be one, whatever its text)"""
    return next((i for i, l in enumerate(lines) if l.split()[:1] == ["tap"]), len(lines))


def comments(*parts: object, wrap: int = 400) -> list[str]:
    """descriptive lines as the score writes them: every physical line starts with '#', each at most `wrap` characters
    -- a word wrapped, a word too long for the width cut, and an author's own newline followed -- so nothing descriptive
    can become a command, and the host's 20 KB line buffer can never cut one in two (plat_host.c: the rest of a cut
    line is read as another). A line may not begin with PROJECT: that line names the project, and song_to_unit.py takes
    the first one"""
    out: list[str] = []

    def add(text: str) -> None:
        line = f"# {text}".rstrip()
        if line.startswith(PROJECT):                  # (every chunk, not only the last one written)
            raise ValueError(f"songkit: a descriptive line may not begin with {PROJECT!r}: it names the project, and "
                             f"tools/song_to_unit.py reads the first one ({text[:60]!r})")
        out.append(line)

    for part in parts:
        for line in str(part).splitlines() or [""]:
            while len(line) > wrap:
                cut = line.rfind(" ", 0, wrap)
                cut = wrap if cut <= 0 else cut            # (no space to break at: cut the word)
                add(line[:cut])
                line = line[cut:].lstrip()
            add(line)
    return out or ["#"]


def shown(p: Path) -> str:
    """a path as a message names it: from the repository's root, or whole when it is somewhere else"""
    return str(p.relative_to(ROOT)) if p.is_relative_to(ROOT) else str(p)


def stale(host: Path) -> bool:
    """whether the simulator is older than its source: conservative globs over app/ and base/ and the tables the build
    generates (tools/loom_dump.py's list, the one statement of them), less the tools' scripts -- a generator reaches the
    host through the headers the build regenerates, so listing it here would call a host stale for editing a script it
    never read (songkit's own, say). Best effort, as loom_dump's is: it catches a source written after the build, not a
    binary copied in, not a mtime set back, and not a generator edited without a build (whose header would have
    changed). A glob may cover a file the host does not compile: that errs towards a rebuild, never towards stale"""
    sys.path.insert(0, str(ROOT / "tools"))
    import loom_dump  # noqa: E402
    return loom_dump.stale(host, [p for p in loom_dump.sources() if not p.is_relative_to(ROOT / "tools")])


@functools.cache
def names() -> Names:
    """the host's own listing of every name a score takes, read once (run the host's `names`) from the build the app's
    source makes: an older simulator would answer from another build's tables"""
    if not HOST.exists():
        raise RuntimeError(f"songkit: no host simulator at {shown(HOST)} (make host): its `names` checks "
                           "every name a song writes")
    if stale(HOST):
        raise RuntimeError(f"songkit: {shown(HOST)} is older than the app's source: ./build.sh --host "
                           "(its names, numbers and targets would be another build's)")
    with tempfile.TemporaryDirectory() as d:
        (Path(d) / "n.xy").write_text("wait 100\nnames\n")
        r = subprocess.run([str(HOST), str(Path(d) / "n.xy"), d], capture_output=True, text=True, timeout=120)
    if r.returncode:
        raise RuntimeError(f"songkit: the host's `names` failed (an old host?): rebuild the host (make host): "
                           f"{(r.stdout + r.stderr)[-300:]}")
    return Names(r.stdout)


def fx_picks() -> list[str]:
    """an FX track's effects as the host takes them: the listing's, and a PSX reverb also without its PSX"""
    return [x for f in names().kind["fx"] for x in (f, re.sub(r"^PSX ", "", f))]


@functools.cache
def analyze_python() -> list[str] | None:
    """a Python that runs analyze.py (numpy and scipy): this one if it has them, else uv's; None: neither"""
    if subprocess.run([sys.executable, "-c", "import numpy, scipy"], capture_output=True).returncode == 0:
        return [sys.executable]
    uv = ["uv", "run", "--no-project", "--with", "numpy", "--with", "scipy", "python"]
    try:
        ok = subprocess.run([*uv, "-c", "import numpy, scipy"], capture_output=True).returncode == 0
    except FileNotFoundError:
        ok = False
    return uv if ok else None


# --check's warnings on the mix (analyze.py levels()), set on Paper Lantern and Slow Tide's revival (2026-11-25), whose
# two faults were found by hand with stems. At the 2026-11-05 faders the quiet parts sat 16..27 dB under the mix while
# they sounded (pad 20..24, answers 16..21, chimes 19..26, percussion 25..27); set again, every part of the pair sits
# 13 dB under at most. Slow Tide's `shimmer` pad sounded through 35..40 % of its held chords (it fades within a few
# steps: 21 gaps in the mix); every other long note in the demos sounds through 53 % at least (mirrorball's T7, then
# whale's gong swell at 59 %), the pair's through 99 %. The limits sit between.
MIX_UNDER_DB = 18      # a track this far under the mix while it sounds is lost in it (an eighth of its amplitude)
MIX_HELD = 0.45        # a track sounding through less of its held notes than this dies away under them
MIX_HELD_STEPS = BAR // 2   # a note held this long or longer (steps) is one a part should sound through; a shorter
                            # one may be a hit written longer than it rings (harbor's muted guitar, porchlight's scratch)


def heard_notes(para: Mapping[str, object]) -> tuple[str, list[str]]:
    """a paragraph as analyze.py levels() hears it: each track's dB under the mix ("T5 12"), and the warnings: a
    track MIX_UNDER_DB or more under the mix, one sounding through less than MIX_HELD of its held notes, a gap in the
    mix (250 ms or longer of silence: analyze.py's)"""
    tracks = dict(sorted(para["tracks"].items(), key=lambda kv: int(kv[0][1:])))  # type: ignore[union-attr]
    low = [f"{t} {round(v['under'])} dB" for t, v in tracks.items() if v["under"] >= MIX_UNDER_DB]
    dies = [f"{t} {round(v['held'] * 100)} %" for t, v in tracks.items() if v.get("held", 1) < MIX_HELD]
    gaps = [f"{s:.2f} s ({n:.2f} s)" for s, n in para["gaps"]]                       # type: ignore[union-attr]
    warns = [f"{MIX_UNDER_DB} dB or more under the mix while it sounds: {', '.join(low)}"] if low else []
    warns += [f"sounds through under {round(MIX_HELD * 100)} % of its held notes (dies away under them): "
              f"{', '.join(dies)}"] if dies else []
    warns += [f"the mix is silent 250 ms or more at {', '.join(gaps)}"] if gaps else []
    return " ".join(f"{t} {round(v['under'])}" for t, v in tracks.items()), warns


def isnum(v: object) -> bool:
    return isinstance(v, int) or bool(re.fullmatch(r"-?\d+", str(v)))


def tok(p: object) -> str:
    """a parameter as a score names it: a number without its padding ("016" is 16's -- the host reads both alike, but
    the padding lengthens every line the name is repeated on, and a host line has 511 bytes)"""
    return str(int(str(p))) if isnum(p) else str(p)


def midi_key(k: object) -> int:
    """a conductor key as the knob's number: 0..11, or a note name C..B (sharps or flats)"""
    if isnum(k) and 0 <= int(str(k)) <= 11:
        return int(str(k))
    m = re.fullmatch(r"([A-G][#b]?)", str(k))
    if not m:
        raise ValueError(f"songkit: no conductor key {k!r} (0..11 or a note name C..B)")
    return NOTE.index(FLAT.get(m[1], m[1]))


def check_master(k: object, v: object) -> None:
    """a master name and its value: a number, or a word of its list (the effect's name, the pump's source, accent)"""
    n = names()
    n.check("mst", k, "the master")
    if isnum(v):
        return
    if norm(k) == "color":
        n.check("master", v, "the master's effect")
    elif norm(k) in ("pumpby", "accent"):
        n.check("value", v, f"the master's {k}", n.value.get(f"mst.{norm(k)}", []))
    else:
        raise ValueError(f"songkit: the master's {k} takes a number, not {v!r}")


@functools.cache
def param_no(n: object) -> int:
    """the host's own number for a parameter (its `paramno`): a name, a kit key's dK.NAME, or a number"""
    with tempfile.TemporaryDirectory() as d:
        (Path(d) / "p.xy").write_text(f"wait 100\nparamno {n}\n")
        r = subprocess.run([str(HOST), str(Path(d) / "p.xy"), d], capture_output=True, text=True, timeout=120)
    m = re.search(r"^pn \S+ (-?\d+)$", r.stdout, re.M)
    if not m:
        raise RuntimeError(f"songkit: the host's paramno did not number {n!r}: {(r.stdout + r.stderr)[-300:]}")
    return int(m[1])


@functools.cache
def param_name(n: object, where: str = "") -> str:
    """a parameter's name as the score writes it: the name given, or the host's name for a number (a score may write
    either), so a map or a lock that names a parameter by its number is validated as that parameter. A number the host
    has no parameter for is refused"""
    if not isnum(n):
        return str(n)
    nm = param_by_number().get(int(str(n)))
    if nm is None:
        raise ValueError(f"songkit: {where or 'a parameter'}: the host has no parameter {n}")
    return nm


@functools.cache
def param_by_number() -> dict[int, str]:
    """the host's name for each of its parameter numbers: paramno asked for every parameter it lists, and for each kit
    key's knobs as dK.NAME (the listing names those by `kitknob`; the host numbers them among the parameters)"""
    ps = names().kind["param"]
    kk = names().kind["kitknob"]
    ps = [*ps, *(f"d{k}.{x}" for k in range(1, 12) for x in kk)]
    got: dict[str, int] = {}
    for i in range(0, len(ps), 20):
        batch = ps[i:i + 20]
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "p.xy").write_text(f"wait 100\nparamno {' '.join(batch)}\n")
            r = subprocess.run([str(HOST), str(Path(d) / "p.xy"), d], capture_output=True, text=True, timeout=120)
        got |= {f[1]: int(f[2]) for f in (l.split() for l in r.stdout.splitlines()) if f and f[0] == "pn"}
    if len(got) < len(ps):
        raise RuntimeError(f"songkit: the host's paramno numbered {len(got)} of its {len(ps)} parameters")
    return {n: nm for nm, n in got.items()}


def engine_value(v: object, where: str) -> str:
    """an engine write's name: the host's own name for a synth engine's number, or the name as written. A number it
    names no engine for is refused -- nothing can say what the host would run (check_value refuses uN for it: a raw
    byte's spelling the host does not take there). An FX track's engine is the FX catalog, whose numbers are its own:
    they are left to the host"""
    n = int(str(v)) if isnum(v) else None
    if n is None:
        return norm(v)
    nm = names().engine.get(n)
    if nm is None:
        raise ValueError(f"songkit: {where}: the host names no engine {n} (it has "
                         f"{', '.join(names().engine[k] for k in sorted(names().engine))})")
    return nm


@functools.cache
def preset_octave(name: str) -> int:
    """a factory preset's octave, -2..2 (a bass's is -2: it sounds two octaves under the key)"""
    sys.path.insert(0, str(ROOT / "tools"))
    import gen_bands  # noqa: E402
    return next((p["octave"] for p in gen_bands.presets() if norm(p["name"]) == norm(name)), 0)


LOWEST = 21          # A0, 27.5 Hz: a note sounding under it is felt as nothing, and spends the mix's headroom


def check_low(t: Track, clips: Sequence[Clip], where: str) -> None:
    """no note sounding under A0: the octave (the preset's, else the score's oct) moves every written note. A bass
    preset's -2 took long_exposure's and waterdrum's written basses under 20 Hz (2026-12-09)"""
    off = preset_octave(t.preset) if t.preset else 0
    for k, v in (*t.knobs.items(), *t.params.items()):
        if norm(k) == "oct" and isnum(v):
            off = int(str(v)) - 2
    low = min((midi(n) for c in clips for e in c.notes for n in e.notes), default=None)
    if low is not None and low + 12 * off < LOWEST:
        raise ValueError(f"songkit: {where}: {name(low)} sounds {name(low + 12 * off)}, under {name(LOWEST)}: the octave "
                         f"is {off:+d} ({t.preset or 'the track'}'s); write the line higher or set params={{'oct': 2}}")


@functools.cache
def preset_engine(name: str) -> str | None:
    """a factory preset's engine (tools/gen_presets.py's table), None for a name it does not hold"""
    sys.path.insert(0, str(ROOT / "tools"))
    import gen_bands  # noqa: E402  (its presets(): gen_presets.load appends to a list, so once a process)
    return next((p["engine"] for p in gen_bands.presets() if norm(p["name"]) == norm(name)), None)


def engine_of(t: Track) -> str | None:
    """the engine the score's lines leave the track on, as the host's name for it: its preset's, then the `engine`
    knob's and a raw `params` write's, in the order a score writes them (a later one wins). The parameter is the
    host's own -- one number -- so a key spelled in another case or as the number is the same write; None when none of
    them writes it"""
    e = None if t.preset is None else preset_engine(t.preset)
    eng = param_no("engine")
    for k, v in (*t.knobs.items(), *t.params.items()):
        if norm(k) == "engine" or (isnum(k) and int(str(k)) == eng):
            e = engine_value(v, f"T{t.n} {k}")
    return e


def is_kit(t: Track) -> bool:
    """the panel's rule (pages/model.c is_drum: the drumline's engine is the kit), read off the score: the track's engine,
    else T1's (a new project's T1 is the band's kit); a synth track is the rest. A number the host does not name as an
    engine is no engine known"""
    e = engine_of(t)
    return t.n == 1 if e is None else e == "kit"


def check_voicefx(t: Track, effect: object, where: str) -> None:
    """Insert 2 of a synth track does not offer ring and tape (they run on the voices: the panel's slot_offers
    refuses them there and the engine would run them as off); a kit's offers the whole catalog"""
    if t.n <= NTRK and not is_kit(t) and norm(effect) in {norm(x) for x in names().kind["voicefx"]}:
        raise ValueError(f"songkit: {where}: {effect!r} is not offered on a synth track's Insert 2 (it runs on the "
                         "voices: Insert 1's place; the panel's list for a kit has it)")


def check_param(p: object, where: str) -> None:
    """a parameter by number or name: a track's, or a kit key's (dK.NAME, K 1..11)"""
    if isnum(p):
        check_param(param_name(p, where), where)
        return
    m = re.fullmatch(r"d(\d+)\.(\w+)", str(p))
    if m:
        if not 1 <= int(m[1]) <= 11:
            raise ValueError(f"songkit: {where}: no kit sound {m[1]} in {p!r} (1..11)")
        names().check("kitknob", m[2], where)
    else:
        names().check("knob", p, where)


def check_value(p: object, v: object, t: int, where: str) -> None:
    """a value: a number, or a name of the parameter's list (the effect catalog for an insert's effect, the FX
    catalog for an FX track's engine)"""
    n, p = names(), norm(param_name(p, where))
    if isnum(v) or (re.fullmatch(r"u\d+", str(v)) and p != "engine"):
        return
    m = re.fullmatch(r"d\d+\.(\w+)", p)
    if p in ("ctype", "i2ef"):
        n.check("insert" if p == "ctype" else "insert2", v, f"{where} {p}")
    elif p == "engine" and t >= FX1:
        n.check("fx", v, f"{where} {p}", fx_picks())
    elif p == "engine":
        n.check("engine", v, f"{where} {p}")
    else:
        pool = n.value.get(f"d.{m[1]}" if m else norm(p), [])
        if not pool:
            raise ValueError(f"songkit: {where}: {p} takes a number, not {v!r}")
        n.check("value", v, f"{where} {p}", pool)


@dataclass(frozen=True)
class Slot:
    """an effect in a place (Insert 1, Insert 2, an FX track, the master): the effect by its catalog name, its three
    knobs, mix (a send's: its return level), the extras in order x1..x4 (None skips one) and the mode (the reverb's
    type, Insert 2's only; an FX track's is its effect's name). A field left None is not written"""
    effect: str | None = None
    k1: int | str | None = None
    k2: int | str | None = None
    k3: int | str | None = None
    mix: int | str | None = None
    extras: tuple[int | str | None, ...] = ()
    mode: int | str | None = None


# a place's parameters for a Slot's effect, mode, k1..k3, mix and extras x1..x4 (None: the place has none)
Params: TypeAlias = "tuple[str | None, str | None, str | None, str | None, str | None, str | None, tuple[str, ...]]"
INSERT1: Params = ("ctype", "s1mode", "camt", "ctone", "s1k3", "cmix", ("s1x1", "s1x2", "s1x3", "s1x4"))
INSERT2: Params = ("i2ef", "i2mode", "i2k1", "i2k2", "i2k3", "i2mix", ("i2x1", "i2x2", "i2x3", "i2x4"))
MASTERFX: Params = ("color", None, "camount", "ctone", "ck3", "cmix", ("cx1", "cx2", "cx3", "cx4"))


def fx_params(effect: str | None) -> Params:
    """a send's parameters (pages/slots.c slot_id): a delay's two last knobs are E3 and E4 (its extras the E2, then the ping
    width, which has no name, then WOBBLE and SMEAR in Insert 2's X3 and X4, free on an FX track); a reverb's extras
    the mode byte and E4; any other's first extra E4"""
    e = norm(effect)
    if e == "delay":
        return ("engine", None, "e1", "e3", "e4", "level", ("e2", None, "i2x3", "i2x4"))
    if effect and e not in ("chorus", "lofi", "phaser"):          # (the reverbs: plate, PSX .., lush)
        return ("engine", None, "e1", "e2", "e3", "level", ("fxmode", "e4"))
    return ("engine", None, "e1", "e2", "e3", "level", ("e4",))


def slot_pairs(slot: Slot, params: Params, kind: str, where: str) -> list[tuple[str, int | str]]:
    """a slot as (parameter, value) in the order they are written: the effect first (it starts the others from its
    own defaults), then the mode, knobs, mix and extras"""
    ef, mode, k1, k2, k3, mix, xs = params
    out: list[tuple[str, int | str]] = []
    if slot.effect is not None:
        names().check(kind, slot.effect, f"{where} effect", fx_picks() if kind == "fx" else None)
        out.append((str(ef), slot.effect))
    wants = [(mode, slot.mode, "mode"), (k1, slot.k1, "k1"), (k2, slot.k2, "k2"), (k3, slot.k3, "k3"),
             (mix, slot.mix, "mix")]
    wants += [(xs[i] if i < len(xs) else None, v, f"extra {i + 1}") for i, v in enumerate(slot.extras)]
    for pname, v, what in wants:
        if v is None:
            continue
        if pname is None:
            raise ValueError(f"songkit: {where}: this place has no {what} ({slot})")
        out.append((pname, v))
    return out


@dataclass(frozen=True)
class Pump:
    """the master's pump: amount, what keys it (a track number, "kick" or "metro"), release, accent (True: a hit
    always pumps fully; False: by its velocity)"""
    amount: int | None = None
    by: int | str | None = None
    release: int | None = None
    accent: bool | None = None


@dataclass(frozen=True)
class Master:
    """the master as parts: eq (low, mid, high; 64 flat), clip (CLIP's drive), fx (Master FX, a Slot), perc and mel
    (the percussion and melodic buses' knobs), comp, pump, level"""
    eq: tuple[int | None, int | None, int | None] = (None, None, None)
    clip: int | None = None
    fx: Slot | None = None
    perc: int | None = None
    mel: int | None = None
    comp: int | None = None
    pump: Pump | None = None
    level: int | None = None

    def items(self) -> list[tuple[str, int | str]]:
        """the mst names and values, in the order a score writes them"""
        out: list[tuple[str, int | str]] = [(n, v) for n, v in zip(("lo", "mid", "hi"), self.eq) if v is not None]
        out += [("clip", self.clip)] if self.clip is not None else []
        if self.fx:
            out += slot_pairs(self.fx, MASTERFX, "master", "master fx")
        out += [(n, v) for n, v in (("perc", self.perc), ("mel", self.mel), ("comp", self.comp)) if v is not None]
        if self.pump:
            p = self.pump
            by = f"t{p.by}" if isinstance(p.by, int) else p.by
            out += [(n, v) for n, v in (("pump", p.amount), ("pumpby", by), ("release", p.release),
                                        ("accent", None if p.accent is None else "on" if p.accent else "off"))
                    if v is not None]
        out += [("level", self.level)] if self.level is not None else []
        return out


@dataclass(frozen=True)
class Conductor:
    """a scene's conductor: key (0..11 or a note name C..B), scale (a condscale name) and degree (scale steps of the
    chord's root from the tonic; a state the panel cannot make: only a score writes one). None keeps the paragraph
    before's"""
    key: int | str | None = None
    scale: str | None = None
    degree: int | None = None


@dataclass(frozen=True)
class Setup:
    """the project's Setup values a score can write: CLICK (off rec on), the count-in (off 1 2 note), REC's mode
    (overdub replace), where a scene's key waits (bar end)"""
    metronome: str | None = None
    countin: str | None = None
    recmode: str | None = None
    sceneat: str | None = None


@dataclass(frozen=True)
class WeavePat:
    """a pattern of the WEAVE track: `bars` 1..4 and its steps (step from 0, the tracks it plays, length in steps);
    tracks: "1,3" or a list of 1..8, "c" (the conductor), "t" (the throws)"""
    bars: int
    steps: tuple[tuple[int, str, int], ...] = ()


def weave_pat(bars: int, *steps: tuple[int, "str | Sequence[int | str]", int]) -> WeavePat:
    """a WEAVE-track pattern from (step, tracks, len) steps"""
    out = []
    for s, tr, ln in steps:
        ts = tr if isinstance(tr, str) else ",".join(str(x) for x in tr)
        if not 0 <= s < bars * BAR or not 1 <= ln <= WV_NSTEP or not re.fullmatch(r"([1-8]|c|t)(,([1-8]|c|t))*", ts):
            raise ValueError(f"songkit: a weave step {(s, tr, ln)} (step in the {bars} bars, tracks 1..8 c t, len 1..64)")
        out.append((s, ts, ln))
    if not 1 <= bars <= WV_BARS:
        raise ValueError(f"songkit: a weave pattern is 1..{WV_BARS} bars, not {bars}")
    return WeavePat(bars, tuple(out))


@dataclass(frozen=True)
class Lane:
    """a MOD lane: its target (a Track, its number, or "mst"), the parameter by the host's name, the shape (the
    host's word) and its values, as (step, value) by MOD step and as (bar, value) by bar; mod_pat turns bars into steps"""
    target: object
    param: str
    shape: str = "smooth"
    steps: tuple[tuple[int, int], ...] = ()
    bars: tuple[tuple[float, int], ...] = ()

    def word(self) -> str:
        """the target as modlane writes it: a track's number, or mst"""
        t = self.target
        return "mst" if isinstance(t, str) else str(t.n if isinstance(t, Track) else t)


def lane(target: object, param: str, shape: str = "smooth", steps: Mapping[int, int] | None = None,
         bars: Mapping[float, int] | None = None) -> Lane:
    """a MOD lane: target a Track (T1..T8, FX I, FX II), its number, or "mst" / "master"; param the host's name;
    shape step ramp slow_start slow_end smooth (the manual's; or linear ease_in ease_out); values by MOD step from 0
    or by bar from the pattern's start, numbers in the knob's own range"""
    n = target.n if isinstance(target, Track) else target
    if isinstance(n, str):
        if norm(n) not in ("mst", "master"):
            raise ValueError(f"songkit: a MOD lane's target is a track or \"mst\", not {target!r}")
        target = "mst"
    elif n not in (*range(1, NTRK + 1), FX1, FX2):
        raise ValueError(f"songkit: no MOD lane on track {n} (T1..T8, FX I {FX1}, FX II {FX2} or the master: "
                         "pages/mod_lanes.c mod_target_ok takes no COND, THROW or WEAVE)")
    sh = MOD_SHAPES.get(norm(shape).replace(" ", "_"))
    if sh is None:
        raise ValueError(f"songkit: no MOD lane shape {shape!r} (step ramp slow_start slow_end smooth)")
    vals = [*(steps or {}).values(), *(bars or {}).values()]
    if not vals:
        raise ValueError(f"songkit: a MOD lane on {param} with no values")
    if not all(isinstance(v, int) and 0 <= v <= 254 for v in vals):
        raise ValueError(f"songkit: a MOD lane's values are numbers (the knob's own units), not {vals}")
    return Lane(target, tok(param), sh, tuple(sorted((steps or {}).items())), tuple(sorted((bars or {}).items())))


@dataclass(frozen=True)
class ModPat:
    """a MOD pattern: `length` MOD steps (1..256), `scale` sixteenths a step, its lanes"""
    length: int
    scale: int
    lanes: tuple[Lane, ...] = ()

    def values(self, ln: Lane) -> dict[int, int]:
        """a lane's values by MOD step (0-based): its steps, and its bars turned into steps by the scale"""
        out = dict(ln.steps)
        for b, v in ln.bars:
            st = b * BAR / self.scale
            if st != int(st):
                raise ValueError(f"songkit: a MOD lane on {ln.param}: bar {b} falls between steps of {self.scale} "
                                 "sixteenths")
            if int(st) in out and out[int(st)] != v:
                raise ValueError(f"songkit: a MOD lane on {ln.param}: two values on step {int(st)}")
            out[int(st)] = v
        return out

    def lines(self, i: int) -> list[str]:
        """the score's lines writing this as MOD pattern i: modpat, then each lane and its values (sixteen a line, as
        the dump writes them)"""
        out = [f"modpat {i} {self.length} {self.scale}"]
        for ln in self.lanes:
            out.append(f"modlane {i} {ln.word()} {ln.param} {ln.shape}")
            vs = sorted(self.values(ln).items())
            for k in range(0, len(vs), 16):
                out.append(f"modval {i} {ln.word()} {ln.param} " + " ".join(f"{s + 1} {v}" for s, v in vs[k:k + 16]))
        return out


def mod_pat(length: int, scale: int, *lanes: Lane) -> ModPat:
    """a MOD pattern: `length` steps (1..256) of `scale` sixteenths each (1 2 3 4 5 6 8 16: 16 a bar a step), up to 8
    lanes, each on its own target and parameter"""
    if not 1 <= length <= NSTEP:
        raise ValueError(f"songkit: a MOD pattern is 1..{NSTEP} steps, not {length}")
    if scale not in MOD_SCALES:
        raise ValueError(f"songkit: a MOD pattern's scale is one of {MOD_SCALES} sixteenths a step, not {scale!r}")
    if len(lanes) > NMODL:
        raise ValueError(f"songkit: a MOD pattern has {NMODL} lanes at most, not {len(lanes)}")
    m = ModPat(length, scale, tuple(lanes))
    seen = set()
    for ln in lanes:
        key = (ln.word(), norm(ln.param))
        if key in seen:
            raise ValueError(f"songkit: two MOD lanes on {ln.word()} {ln.param} in one pattern")
        seen.add(key)
        for st in m.values(ln):
            if not 0 <= st < length:
                raise ValueError(f"songkit: a MOD lane on {ln.param}: step {st} past the pattern's {length} steps")
    return m


SN = 4                                            # notes a step holds (app/seq/pattern.h SN)


class NoteEvent(NamedTuple):
    """a step's notes in a clip"""
    step: int                                     # from the clip's start, 0-based
    len: float                                    # steps
    vel: int
    notes: Chord
    porta: int = 0                                # the porta trick's value, 0 none


class Mark(NamedTuple):
    """a step's lock, condition, nudge or trick, as the host's command takes it after the track, pattern and step"""
    step: int                                     # from the clip's start, 0-based
    kind: Literal["lock", "chance", "nudge", "trick"]
    args: tuple[str, ...]


def at(bar: int, step: int = 0) -> int:
    """a clip's step from its bar and the step in that bar"""
    return bar * BAR + step


def midi(n: Pitch) -> int:
    """a note as a number: 57, or a name, C4 = 60 (sharps or flats)"""
    if isinstance(n, int):
        return n
    m = re.fullmatch(r"([A-G][#b]?)(-?\d)", n)
    if not m:
        raise ValueError(f"songkit: no note {n!r}")
    return NOTE.index(FLAT.get(m[1], m[1])) + 12 * (int(m[2]) + 1)


def name(n: Pitch) -> str:
    n = midi(n)
    return f"{NOTE[n % 12]}{n // 12 - 1}"


def voicings(s: str) -> list[Chord]:
    """chords as note names, bars apart by |: "A4 C5 E5 | A4 C5 F5" """
    return [tuple(c.split()) for c in s.split("|")]


@dataclass(frozen=True)
class Clip:
    """what a track plays: `bars` long (1..16), its notes, its drum hits, its steps' marks and its pattern's options
    (the host's pat after the length: scale, note length %, groove amount, lock shape); a value, never changed once
    made: lock, chance, nudge, trick and pattern return a new clip"""
    bars: int = 1
    notes: tuple[NoteEvent, ...] = ()
    hits: Mapping[int, str] = field(default_factory=dict)
    marks: tuple[Mark, ...] = ()
    options: tuple[str, ...] = ()
    qpct: int | None = None                       # the pattern's record quantise, % (quant)
    woven: tuple[Clip, Clip, str] | None = None   # made by the host from two clips of the track (weave)
    eucs: Mapping[int, tuple[int, int, int, int, int | None]] = field(default_factory=dict)   # Euclid: entry -> (pulses,
                                                  # length, offset, vel, note); 0 the pattern's length, the vel 100
    dlens: Mapping[int, int] = field(default_factory=dict)   # a kit sound -> its own length in steps
    dir: str | None = None                        # the play direction (None: forward, as written)

    def __post_init__(self) -> None:
        if not 1 <= self.bars <= MAX_BARS:
            raise ValueError(f"songkit: a clip is 1..{MAX_BARS} bars, not {self.bars}")
        # a step holds one velocity, one length, one condition and SN notes (pattern.h); the host's `notes` line replaces
        # what the step holds and drops past the SN-th, and a second `chance` replaces the first, all without a word:
        # arcade's, dusk_dub's and funk_strut's second event on a step had silenced the first (2026-12-09)
        seen: dict[int, NoteEvent] = {}
        for e in self.notes:
            if len(e.notes) > SN:
                raise ValueError(f"songkit: step {e.step + 1} holds {len(e.notes)} notes {e.notes}; a step holds {SN}")
            if e.step in seen:
                raise ValueError(f"songkit: step {e.step + 1} written twice, {seen[e.step].notes} and {e.notes}: the "
                                 "second replaces the first; write one chord (one length, one velocity)")
            seen[e.step] = e
        conds = [(m.step, m.args[1:]) for m in self.marks if m.kind == "chance"]
        for k in {c for c in conds if conds.count(c) > 1}:
            raise ValueError(f"songkit: step {k[0] + 1} given two chances: a step holds one condition")
        for m in self.marks:
            if not 0 <= m.step < self.bars * BAR:
                raise ValueError(f"songkit: a {m.kind} on step {m.step}, past the clip's {self.bars} bars")
        if self.hits and any(e[4] is not None for e in self.eucs.values()):
            raise ValueError("songkit: a Euclid note is a synth track's; a kit's entries play their sounds")
        if self.notes and self.dlens:
            raise ValueError("songkit: a drum length is a kit's; this clip has notes")

    def _mark(self, step: int, kind: Literal["lock", "chance", "nudge", "trick"], *args: object) -> Clip:
        return replace(self, marks=self.marks + (Mark(step, kind, tuple(str(a) for a in args if a is not None)),))

    def lock(self, step: int, param: str, value: int | str) -> Clip:
        """a parameter lock on the step (the knob's name and value, as Track's knobs)"""
        return self._mark(step, "lock", tok(param), value)

    def chance(self, step: int, cond: int | str, sound: int | None = None) -> Clip:
        """the step plays `cond` % of the time, or "A:B" (the A-th of every B passes), or before a scene change: "FILL"
        (only in the bar before it), "LAST" (only on the pattern's last time round), "NOTFILL" (in every bar but the
        one before it); FILL and LAST also at 75, 50 or 25 % ("FILL50"). sound: a kit's own"""
        if not (0 <= cond <= 99 if isinstance(cond, int)
                else re.fullmatch(r"\d+:\d+|(FILL|LAST)(25|50|75)?|NOTFILL", cond)):
            # (100 is the host's first A:B, 1:2 (pattern.h COND_AB): a step marked 100 played once, then never)
            raise ValueError(f"songkit: a chance is 0..99, A:B, FILL, LAST or NOTFILL, not {cond!r} (always is no chance "
                             "written)")
        return self._mark(step, "chance", cond, sound)

    def nudge(self, step: int, ticks: int) -> Clip:
        """the step early (-) or late (+) by ticks, 24 a step"""
        if not -NUDGE <= ticks <= NUDGE:
            raise ValueError(f"songkit: a nudge is -{NUDGE}..{NUDGE} ticks, not {ticks}")
        return self._mark(step, "nudge", ticks)

    def trick(self, step: int, name: str, value: int, mode: int | None = None, sound: int | None = None) -> Clip:
        """a trick on the step at its value 1..9 (10 random); mode: a skip's (0 the last pass, 1 not the last, 2 only
        the first); sound: a kit's own"""
        if not 1 <= value <= (JUMP_LAST + 1 if name == "jump" else 10):
            raise ValueError(f"songkit: no trick {name} {value} (a value is 1..10, a jump's 1..{JUMP_LAST + 1}: its beats to "
                             "step 253, then the moves)")
        return self._mark(step, "trick", name, f"{value}:{mode}" if mode is not None else value, sound)

    def pattern(self, scale: str | int | None = None, nlen: int | None = None, groove: int | None = None,
                shape: int | None = None) -> Clip:
        """the pattern's scale (sixteenths a step: h 1 2 3 4 5 6 8 16), note length %, groove amount, lock shape; the
        host takes them in that order, so a later one needs the ones before it"""
        opts = [scale, nlen, groove, shape]
        while opts and opts[-1] is None:
            opts.pop()
        if None in opts:
            raise ValueError("songkit: a pattern option needs the ones before it (scale, nlen, groove, shape)")
        return replace(self, options=tuple(str(o) for o in opts))

    def euclid(self, sound: int, pulses: int, length: int = 0, offset: int = 0, vel: int = 0,
               note: Pitch | None = None) -> Clip:
        """a Euclid entry (SEQ's Euclid page): `pulses` hits spread evenly over `length` steps (0: the pattern's
        loop), turned by `offset` steps, at `vel` (0: 100). A kit's sound 1..11; a synth track's entry is 1, with its
        note. The host plays them with the steps and writes none into them"""
        if not 1 <= sound <= 11 or not 1 <= pulses <= 254 or not 0 <= length <= EU_MAX or not 0 <= offset <= 254 \
                or not 0 <= vel <= 127:
            raise ValueError(f"songkit: no Euclid {(sound, pulses, length, offset, vel)} (sound 1..11, pulses 1..254, "
                             f"length 0..{EU_MAX}, offset 0..254, vel 0..127)")
        if note is not None and sound != 1:
            raise ValueError("songkit: a synth track's Euclid entry is 1 (it has one, with its note)")
        if length and pulses > length:
            raise ValueError(f"songkit: Euclid {pulses} pulses in {length} steps")
        if sound in self.eucs:
            raise ValueError(f"songkit: Euclid entry {sound} given twice")
        return replace(self, eucs={**self.eucs, sound: (pulses, length, offset, vel,
                                                         None if note is None else midi(note))})

    def drum_len(self, sound: int, steps: int) -> Clip:
        """a kit sound's own length (Steps' DRM LEN): it goes round after `steps` steps, whatever the pattern's (0: the
        pattern's, PAT)"""
        if not 1 <= sound <= 11 or not 0 <= steps <= DLEN_MAX:
            raise ValueError(f"songkit: no drum length {steps} for sound {sound} (1..11, 0..{DLEN_MAX})")
        return replace(self, dlens={**self.dlens, sound: steps})

    def direction(self, d: str) -> Clip:
        """the pattern's play direction (Steps' PLAY DIR): forward reverse pingpong random"""
        if d not in DIRS:
            raise ValueError(f"songkit: no play direction {d!r} (one of {', '.join(DIRS)})")
        return replace(self, dir=None if d == "forward" else d)

    def record_quant(self, pct: int) -> Clip:
        """the pattern's record quantise, 0..100 %"""
        if not 0 <= pct <= 100:
            raise ValueError(f"songkit: a record quantise is 0..100 %, not {pct}")
        return replace(self, qpct=pct)

    @staticmethod
    def _options(a: Clip, b: Clip) -> tuple[str, ...]:
        if a.options and b.options and a.options != b.options:
            raise ValueError(f"songkit: two clips with other pattern options {a.options} {b.options}")
        return a.options or b.options

    @staticmethod
    def _joined(a: Clip, b: Clip) -> dict[str, object]:
        """the pattern values two clips share: record quantise, one of them's (a conflict is refused)"""
        if a.woven or b.woven:
            raise ValueError("songkit: a woven clip is made by the host and joins nothing")
        if a.qpct is not None and b.qpct is not None and a.qpct != b.qpct:
            raise ValueError(f"songkit: two clips with other record quantises {a.qpct} {b.qpct}")
        for what, x, y in (("Euclid entries", a.eucs, b.eucs), ("drum lengths", a.dlens, b.dlens)):
            if any(x[k] != y[k] for k in x.keys() & y.keys()):
                raise ValueError(f"songkit: two clips with other {what} {dict(x)} {dict(y)}")
        if a.dir and b.dir and a.dir != b.dir:
            raise ValueError(f"songkit: two clips with other play directions {a.dir} {b.dir}")
        return {"options": Clip._options(a, b), "qpct": a.qpct if a.qpct is not None else b.qpct,
                "eucs": {**a.eucs, **b.eucs}, "dlens": {**a.dlens, **b.dlens}, "dir": a.dir or b.dir}

    def __add__(self, o: Clip) -> Clip:
        """layered: both at once. A drum step either one hits is hit, o's character where both do; a step's marks are
        written self's then o's, as the host takes them -- the last write to a place wins, and a write can have side
        effects (a kit sound's own copies the step's settings first), so two marks are never merged into one"""
        hits = dict(self.hits)
        for k, v in o.hits.items():
            a = hits.get(k, "")
            n = max(len(a), len(v))
            hits[k] = "".join(y if y != "." else x for x, y in zip(a.ljust(n, "."), v.ljust(n, ".")))
        return Clip(max(self.bars, o.bars), self.notes + o.notes, hits, self.marks + o.marks, **self._joined(self, o))

    def then(self, o: Clip) -> Clip:
        """one after the other: `o` starts where this one ends"""
        if self.eucs or o.eucs or self.dlens or o.dlens or self.dir or o.dir:
            raise ValueError("songkit: Euclid, drum lengths and the play direction are a whole pattern's: set them on "
                             "the clip .then() made")
        d, n = self.bars * BAR, (self.bars + o.bars) * BAR
        hits = {k: (self.hits.get(k, "").ljust(d, ".") + o.hits.get(k, "")).ljust(n, ".")
                for k in {*self.hits, *o.hits}}
        return Clip(self.bars + o.bars, self.notes + tuple(e._replace(step=e.step + d) for e in o.notes), hits,
                    self.marks + tuple(m._replace(step=m.step + d) for m in o.marks), **self._joined(self, o))

    def lines(self, t: int, p: int) -> list[str]:
        """the score's lines writing this clip into track t's pattern p"""
        out = [f"hits {t} {p} {k} {self.hits[k]}" for k in sorted(self.hits)]
        for e in self.notes:
            out.append(f"notes {t} {p} {e.step + 1} {e.len:g} {e.vel} {' '.join(name(n) for n in e.notes)}")
            if e.porta:
                out.append(f"trick {t} {p} {e.step + 1} porta {e.porta}")
        out += [f"{m.kind} {t} {p} {m.step + 1} {' '.join(m.args)}" for m in self.marks]
        if self.qpct is not None:
            out.append(f"quant {t} {p} {self.qpct}")
        for e, (pu, ln, off, vel, nt) in sorted(self.eucs.items()):
            out.append(f"euc {t} {p} {e} {pu} {ln} {off} {vel}" + ("" if nt is None else f" {nt}"))
        out += [f"dlen {t} {p} {k} {v}" for k, v in sorted(self.dlens.items())]
        out += [f"pdir {t} {p} {self.dir}"] if self.dir else []
        return out


def rest(bars: int = 1) -> Clip:
    return Clip(bars)


def woven(a: Clip, b: Clip, rule: str) -> Clip:
    """a clip the host makes of two others of the same track woven by `rule` (bars steps rhythm pitch: the WEAVE
    page's); its length is the host's, which takes the woven pattern whole. Neither may be changed by a paragraph that
    plays only the result: both are written as patterns of the track"""
    if rule not in WEAVE_RULES:
        raise ValueError(f"songkit: no weave rule {rule!r} (one of {', '.join(WEAVE_RULES)})")
    return Clip(a.bars, woven=(a, b, rule))


def notes(cells: Iterable[Written], bars: int | None = None) -> Clip:
    """written out: (bar, step, len, vel, a note or a chord); `bars` defaults to the last bar written"""
    ev = [NoteEvent(b * BAR + s, ln, v, (nn,) if isinstance(nn, (str, int)) else tuple(nn))
          for b, s, ln, v, nn in cells]
    return Clip(bars or max(e.step for e in ev) // BAR + 1, tuple(ev))


def line(bars: Iterable[tuple[Pitch, Figure]]) -> Clip:
    """a figure a bar over its root: (root, figure), each of the figure's cells (step, semitones over the root, len,
    vel, porta)"""
    bars = list(bars)
    return Clip(len(bars), tuple(NoteEvent(b * BAR + s, ln, vel, (midi(root) + iv,), porta)
                                 for b, (root, fig) in enumerate(bars) for s, iv, ln, vel, porta in fig))


def held(vs: Sequence[Chord], every: int = 1, len_: float = 15.5, vel: int = 70) -> Clip:
    """a chord at the top of every `every` bars, held len_ steps"""
    return Clip(len(vs) * every, tuple(NoteEvent(b * every * BAR, len_, vel, tuple(ch)) for b, ch in enumerate(vs)))


def stabs(vs: Sequence[Chord], at: Sequence[int] = (6, 14), vel: tuple[int, int] = (80, 70),
          len_: float = 0.5) -> Clip:
    """each bar's chord struck short on the steps `at`, the first at vel[0], the rest at vel[1]"""
    return Clip(len(vs), tuple(NoteEvent(b * BAR + s, len_, vel[0] if i == 0 else vel[1], tuple(ch))
                               for b, ch in enumerate(vs) for i, s in enumerate(at)))


def picking(vs: Sequence[Chord], order: Sequence[int] = (0, 1, 2, 1), every: int = 2,
            vel: tuple[int, int] = (85, 70), len_: float = 1) -> Clip:
    """each bar's chord picked a note at a time, every `every` steps in `order`; vel[0] on the beat"""
    return Clip(len(vs), tuple(NoteEvent(b * BAR + s, len_, vel[0] if s % 4 == 0 else vel[1],
                                         (ch[order[(s // every) % len(order)]],))
                               for b, ch in enumerate(vs) for s in range(0, BAR, every)))


def drums(bars: int = 1, **sounds: str) -> Clip:
    """a kit's sounds as step strings by number (s1="x...x..."), each repeated to fill the clip: . none, x 100,
    X 127, o 80, g 45, 1..9 = 14..126 (the host's hits)"""
    hits: Hits = {}
    for k, v in sounds.items():
        if bars * BAR % len(v):
            raise ValueError(f"songkit: {k}'s {len(v)} steps don't fill {bars} bars")
        hits[int(k.lstrip("s"))] = v * (bars * BAR // len(v))
    return Clip(bars, hits=hits)


@dataclass(eq=False)                              # (by identity: a paragraph's plays and mutes key on the track)
class Track:
    n: int                                        # 1..8, COND, THROW, FX1, FX2
    preset: str | None                            # a factory preset; None keeps the new project's (T1: the kit)
    about: str = ""
    knobs: dict[str, int | str] = field(default_factory=dict)   # the host's knob names: level, cut, porta ...
    params: dict[str, int | str] = field(default_factory=dict)  # set as stored, not as the UI turns them (param)
    insert1: Slot | None = None                   # Insert 1 (the catalog, as Insert 2)
    insert2: Slot | None = None                   # Insert 2 (the catalog)
    fx: Slot | None = None                        # an FX track's slot (FX I / FX II), as a send takes it
    lowcut: int | None = None                     # the low cut
    mix: str | None = None                        # the mixer's: "on", "mute", "wet" (wet only); saved (MIXR)
    mixk: tuple[int, ...] | None = None           # a kit's sounds muted at the mixer; saved (MIXR)
    weave: tuple[Track, Clip | int, str] | None = None   # its weave: the source track, that track's clip or pattern, rule
    group: str | None = None                      # Play 2's GROUP: "drums" or "melodic" (None: the engine's)
    weave_cued: bool = False                      # ARP's Weave page, PLAYS on WEAVE

    def typed(self) -> list[tuple[str, int | str]]:
        """the typed fields as knob (name, value) writes: the low cut, Insert 1, Insert 2, the send's slot"""
        out: list[tuple[str, int | str]] = [("lowcut", self.lowcut)] if self.lowcut is not None else []
        where = f"T{self.n}"
        if self.insert1:
            out += slot_pairs(self.insert1, INSERT1, "insert", f"{where} insert1")
        if self.insert2:
            out += slot_pairs(self.insert2, INSERT2, "insert2", f"{where} insert2")
        if self.fx:
            ef = self.fx.effect or str(self.knobs.get("engine", ""))
            out += slot_pairs(self.fx, fx_params(ef), "fx", f"{where} fx")
        return out


@dataclass(eq=False)
class Paragraph:
    scene: int                                    # 1-based, in the order the paragraphs were made
    name: str
    bars: int                                     # its length in the song unless order() gives another
    plays: Mapping[Track, Clip]
    mute: frozenset[Track] = frozenset()
    about: str = ""
    kmute: Mapping[int, Iterable[int]] = field(default_factory=dict)   # {kit 1..4: its sounds 1..11 muted in the scene}
    cond: Conductor | None = None                 # the scene's conductor key, scale and degree
    weave: WeavePat | None = None                 # the WEAVE track's pattern the scene plays
    mod: ModPat | None = None                     # the MOD pattern the scene plays (None: none)
    modmute: bool = False                         # MOD muted in the scene
    stop: frozenset[Track] = frozenset()          # no pattern ("-"): the track stopped in the scene


@dataclass
class Song:
    name: str                                     # the score's file name and the render's
    title: str
    bpm: int
    project: str                                  # the project's name on a unit (song_to_unit.py saves it under it)
    band: str                                     # the new project it starts from (tools/bands.py: its kit, presets,
                                                  # mix): pinned, as NEW PROJECT draws one at random and whatever the
                                                  # song leaves unset (T1's kit above all) would be the draw's
    about: Sequence[str] = ()
    groove: str | None = None                     # the project's groove type: swing, lilt ...
    master: dict[str, int | str] | Master = field(default_factory=dict)  # master knobs (mst): lo mid hi color comp ...
    tracks: list[Track] = field(default_factory=list)
    parts: list[Paragraph] = field(default_factory=list)
    order_: list[tuple[Paragraph, int]] = field(default_factory=list)
    setup: Setup = Setup()                        # CLICK, count-in, REC's mode, where a scene's key waits
    loop: bool = False                            # the song loops
    solo: Sequence[Track] = ()                    # a gesture, written after the song's lines: not saved (ui.solo)
    source: str | None = None                     # script path for a song outside the demos directory
    _lanes: tuple[int, int] | None = field(default=None, init=False, repr=False)   # (the probe's count: lanes())

    def __post_init__(self) -> None:
        if not re.fullmatch(PROJECT_NAME, self.project):
            raise ValueError(f"songkit: project {self.project!r} is not one word of 1..15 characters "
                             "(tools/song_to_unit.py takes no other name for a project on a unit)")

    def track(self, n: int, preset: str | None = None, about: str = "",
              params: Mapping[str, int | str] | None = None, *, insert1: Slot | None = None,
              insert2: Slot | None = None, fx: Slot | None = None, lowcut: int | None = None, mix: str | None = None,
              mixk: Iterable[int] | None = None, weave: tuple[Track, Clip | int, str] | None = None,
              group: str | None = None, weave_cued: bool = False, **knobs: int | str) -> Track:
        if not 1 <= n <= FX2 or any(t.n == n for t in self.tracks):
            raise ValueError(f"songkit: track {n}")
        if (insert1 or insert2 or mix or mixk is not None) and n > NTRK:
            raise ValueError(f"songkit: T{n} has no inserts or mixer channel")
        if fx and n not in (FX1, FX2):
            raise ValueError(f"songkit: fx is the FX tracks' slot, not T{n}'s (insert1, insert2)")
        if mix is not None and mix not in MIX:
            raise ValueError(f"songkit: T{n} mix {mix!r}: one of {', '.join(MIX)}")
        if mixk is not None and not all(1 <= k <= 11 for k in mixk):
            raise ValueError(f"songkit: T{n} mixk: kit sounds are 1..11")
        if weave and (n > NSEQ or weave[0].n > NTRK):
            raise ValueError(f"songkit: T{n} weave: a sequenced track weaving a track 1..8's pattern")
        if weave and weave[2] not in WEAVE_RULES:
            raise ValueError(f"songkit: T{n} weave rule {weave[2]!r}: one of {', '.join(WEAVE_RULES)}")
        if group is not None and (n > NTRK or group not in GROUPS):
            raise ValueError(f"songkit: T{n} group {group!r}: one of {', '.join(GROUPS)}, on T1..T8")
        t = Track(n, preset, about, knobs, dict(params or {}), insert1, insert2, fx, lowcut, mix,
                  None if mixk is None else tuple(mixk), weave, group, weave_cued)
        self.tracks.append(t)
        return t

    def part(self, name: str, bars: int, plays: Mapping[Track, Clip], mute: Iterable[Track] = (),
             about: str = "", kmute: Mapping[int, Iterable[int]] | None = None, cond: Conductor | None = None,
             weave: WeavePat | None = None, mod: ModPat | None = None, modmute: bool = False,
             stop: Iterable[Track] = ()) -> Paragraph:
        """a paragraph: plays {track: clip}; a track neither playing nor muted rests. kmute {kit: sounds}: the kit's
        place among the kits (1..4) and the sounds muted in this scene; cond: this scene's conductor; weave: the WEAVE
        track's pattern it plays; mod: the MOD pattern it plays (mod_pat), modmute: MOD muted in it; stop: tracks 1..8
        that play no pattern in it ("-")"""
        stop = frozenset(stop)
        if any(t.n > NTRK or t in plays or t in mute for t in stop):
            raise ValueError("songkit: a stopped track (no pattern) is one of T1..T8, neither playing nor muted")
        if any(t.n > NSEQ for t in (*plays, *mute)):
            raise ValueError("songkit: the FX tracks play no patterns and have no mutes")
        if any(not 1 <= k <= NKIT or not all(1 <= s <= 11 for s in v) for k, v in (kmute or {}).items()):
            raise ValueError(f"songkit: kmute is {{kit 1..{NKIT}: sounds 1..11}}, not {dict(kmute or {})}")
        p = Paragraph(len(self.parts) + 1, name, bars, plays, frozenset(mute), about,
                      {k: tuple(v) for k, v in (kmute or {}).items()}, cond, weave, mod, modmute, stop)
        self.parts.append(p)
        return p

    def order(self, *ps: Paragraph | tuple[Paragraph, int]) -> None:
        """the song: paragraphs in order, each for its own bars, or (paragraph, bars)"""
        self.order_ = [p if isinstance(p, tuple) else (p, p.bars) for p in ps]

    @staticmethod
    def _key(c: Clip) -> tuple[object, ...]:
        """what makes two clips one pattern (equal clips share a pattern, not only the same one): the lines the score
        would write for it, in order -- the host's writes are not a set of independent ones (a later one wins a place,
        a kit sound's own copies the step's settings first), so a clip written in another order is another pattern"""
        if c.woven:
            return ("woven", Song._key(c.woven[0]), Song._key(c.woven[1]), c.woven[2])
        return (*c.lines(0, 0), c.bars, c.options)

    def _patterns(self) -> tuple[dict[int, list[Clip]], dict[tuple[int, int], int]]:
        """each track's patterns (P1 empty if it ever rests, then its clips by first use; a woven clip's two sources
        before it), and each paragraph's pattern for each track, by (scene, track)"""
        pats: dict[int, list[Clip]] = {}
        use: dict[tuple[int, int], int] = {}
        for t in self.tracks:
            if t.n > NSEQ:
                continue
            rests = any(t not in p.plays and t not in p.mute and t not in p.stop for p in self.parts)
            keys: list[tuple[object, ...]] = [()] if rests else []
            clips: list[Clip] = [Clip(WV_BARS)] if rests else []   # (a resting track's empty pattern: four bars as before)

            def reg(c: Clip) -> int:
                if c.woven:
                    reg(c.woven[0])
                    reg(c.woven[1])
                k = self._key(c)
                if k not in keys:
                    keys.append(k)
                    clips.append(c)
                return keys.index(k) + 1

            for p in self.parts:
                use[p.scene, t.n] = reg(p.plays[t]) if t in p.plays else 0 if t in p.stop else 1
            if len(clips) > NPATT:
                raise ValueError(f"songkit: track {t.n} needs {len(clips)} patterns, {NPATT} at most")
            pats[t.n] = clips
        return pats, use

    def _weaves(self) -> list[WeavePat]:
        """the WEAVE track's patterns by first use (an empty first one when some scene plays none)"""
        some = [p.weave for p in self.parts if p.weave]
        out: list[WeavePat] = [WeavePat(WV_BARS)] if some and len(some) < len(self.parts) else []
        for w in some:
            if w not in out:
                out.append(w)
        if len(out) > NPATT:
            raise ValueError(f"songkit: the WEAVE track needs {len(out)} patterns, {NPATT} at most")
        return out

    def _mods(self) -> list[ModPat]:
        """the MOD patterns by first use (a scene with none plays none: no empty one is needed)"""
        out: list[ModPat] = []
        for p in self.parts:
            if p.mod is not None and p.mod not in out:
                out.append(p.mod)
        if len(out) > NPATT:
            raise ValueError(f"songkit: the MOD track needs {len(out)} patterns, {NPATT} at most")
        return out

    def _mod_probe(self, data: list[str], mods: list[ModPat]) -> None:
        """the MOD lanes asked of the host with the song's tracks set up (its data lines): each lane's target and
        parameter as `modtargets` answers for it (pages/mod_lanes.c mod_target_ok, and the knob's range), its number from the host's
        `paramno` (never a table's order kept here), then the lanes written, counted with the locks against the 96"""
        n = names()
        for m in mods:
            for ln in m.lanes:
                if ln.word() == "mst":
                    n.check("mst", ln.param, "a MOD lane on the master")
                else:
                    check_param(ln.param, f"a MOD lane on T{ln.word()}")
        tw = sorted({ln.word() for m in mods for ln in m.lanes})
        params = sorted({str(ln.param) for m in mods for ln in m.lanes if ln.word() != "mst"})
        # (a line the host reads goes through host.c words' 512-byte buffer, and a score may name every kit key's knobs:
        #  a batch is short enough that no name is ever cut)
        batches = [params[i:i + 20] for i in range(0, len(params), 20)]
        mod_lines = [x for i, m in enumerate(mods, 1) for x in m.lines(i)]
        probe = [*data, *(f"paramno {' '.join(b)}" for b in batches),
                 *(f"modtargets {t}" for t in tw), "expect lanes <1000", *mod_lines, "expect lanes <1000"]
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "p.xy").write_text("\n".join(probe) + "\n")
            r = subprocess.run([str(HOST), str(Path(d) / "p.xy"), d], capture_output=True, text=True, timeout=300)
        nums = {norm(f[1]): int(f[2]) for f in (l.split() for l in r.stdout.splitlines()) if f and f[0] == "pn"}
        mt: dict[str, list[list[str]]] = {t: [] for t in tw}
        it = iter(tw)
        cur = None
        for l in r.stdout.splitlines():
            if l.startswith("mt 0 "):
                cur = next(it)
            if l.startswith("mt ") and cur:
                mt[cur].append(l.split())
        counts = [int(x) for x in re.findall(r"ok lanes == (\d+)", r.stdout)]
        if not counts:                                # (the host said nothing about the lanes: a crash, a changed word)
            raise RuntimeError(f"songkit: the MOD probe failed: {(r.stdout + r.stderr)[-500:]}")
        if "the lanes are full" in r.stdout:
            raise ValueError(f"songkit: the lanes: the locks take {counts[0]} of {NLANE}, "
                             f"and the MOD track's {sum(len(m.lanes) for m in mods)} lanes do not fit")
        if r.returncode or len(counts) != 2:
            raise RuntimeError(f"songkit: the MOD probe failed: {(r.stdout + r.stderr)[-500:]}")
        for i, m in enumerate(mods, 1):
            for ln in m.lanes:
                rows = mt.get(ln.word(), [])
                key = norm(ln.param)
                where = f"MOD pattern {i}: the lane on {'the master' if ln.word() == 'mst' else 'T' + ln.word()} " \
                        f"{ln.param}"
                if ln.word() == "mst":
                    row = next((x for x in rows if norm(x[9]) == key), None)
                else:
                    p = nums.get(key)                 # (the host's own number: paramno)
                    if p is None:
                        raise RuntimeError(f"songkit: {where}: the host's paramno named no number for it "
                                           f"({r.stdout[:300]})")
                    row = rows[p] if 0 <= p < len(rows) else None
                if row is None:
                    raise RuntimeError(f"songkit: {where}: the host's modtargets did not list it ({r.stdout[-300:]})")
                if row[2] != "1":
                    raise ValueError(f"songkit: {where}: not a MOD target here ({' '.join(row[10:])}: pages.c "
                                     "mod_target_ok refuses it: a choice, a player's knob, or nothing reads it)")
                lo, hi = int(row[6]), int(row[7])
                bad = {s: v for s, v in m.values(ln).items() if not lo <= v <= hi}
                if bad:
                    raise ValueError(f"songkit: {where}: values {bad} outside its {lo}..{hi}")
        self._lanes = (counts[0], counts[1])

    def lanes(self) -> tuple[int, int] | None:
        """the lanes the project uses, of the 96: the locks' (and a kit's per-sound steps'), and with MOD's; None for a
        score with no MOD, which the probe never counts (nothing to report, not a count of -1)"""
        if self._lanes is None:
            self.score()
        return self._lanes

    def _check(self, pats: dict[int, list[Clip]]) -> None:
        """every name the song writes, against the host's listing"""
        n = names()
        n.check("groove", self.groove, "the song's groove") if self.groove else None
        n.check("band", self.band, "the song's band")
        eng, i2ef = param_no("engine"), param_no("i2ef")     # (a knob may be written by its name or the host's number)
        for t in self.tracks:
            where = f"T{t.n}"
            if any(norm(k) == "engine" or (isnum(k) and int(str(k)) == eng) for k in (*t.knobs, *t.params)):
                # (a padded key is the number: tok() is what the score writes, and what the host reads)
                if t.n in (COND, THROW):
                    raise ValueError(f"songkit: {where} has no engine: a conductor's and a throw's knobs are their own, "
                                     "and nothing reads an engine there")
                if t.n <= NTRK:
                    engine_of(t)                      # (checked even where no Insert 2 asks: the score writes it)
            if t.preset:
                n.check("preset", t.preset, f"{where} preset")
            if t.group is not None and is_kit(t):
                raise ValueError(f"songkit: {where} group: a synth track's (a kit goes through the drums' bus)")
            if t.weave_cued and not t.weave:
                raise ValueError(f"songkit: {where} needs a weave to play on WEAVE")
            if t.n <= NTRK and not is_kit(t):
                check_low(t, [c for c in pats.get(t.n, []) if not c.woven], where)
            for k, v in (*t.knobs.items(), *t.typed()):
                check_param(k, f"{where} knob {k}")
                check_value(k, v, t.n, f"{where} knob")
                if param_no(tok(k)) == i2ef and not isnum(v):
                    check_voicefx(t, v, f"{where} insert2")
            for k, v in t.params.items():
                check_param(k, f"{where} param {k}")
                if not isnum(v):
                    raise ValueError(f"songkit: {where} param {k}: a number as stored, not {v!r} (knobs take names)")
            for i, c in enumerate(pats.get(t.n, []), 1):
                w = f"{where} pattern {i}"
                if c.options and not c.woven:
                    n.check("padscale", c.options[0], f"{w} scale")
                for m in c.marks:
                    mw = f"{w} step {m.step + 1} {m.kind}"
                    if m.kind == "trick":
                        n.check("trick", m.args[0], mw)
                    elif m.kind == "lock":
                        check_param(m.args[0], mw)
                        check_value(m.args[0], m.args[1], t.n, mw)
        for k, v in self._master_items():
            check_master(k, v)
        for p in self.parts:
            if p.cond and p.cond.scale is not None:
                n.check("condscale", p.cond.scale, f"scene {p.scene} ({p.name}) conductor scale")
        for what, val, pool in (("metronome", self.setup.metronome, METRONOME), ("countin", self.setup.countin, COUNTIN),
                                ("recmode", self.setup.recmode, RECMODE), ("sceneat", self.setup.sceneat, SCENEAT)):
            if val is not None and norm(val) not in pool:
                raise ValueError(f"songkit: setup {what} {val!r}: one of {', '.join(pool)}")

    def _master_items(self) -> list[tuple[str, int | str]]:
        return self.master.items() if isinstance(self.master, Master) else list(self.master.items())

    def _scenes(self, use: dict[tuple[int, int], int], n: int) -> list[str]:
        """each paragraph's scenedef and scenemute, with what a scenedef copies from the live state set first: a
        scene's kit mutes (once any paragraph has them, every one writes its own) and its conductor (an unset field
        keeps the paragraph before's). Then, if any of it was written, the first scene again with its state (see
        below)"""
        kits = sorted({k for p in self.parts for k in p.kmute})
        cond = any(p.cond for p in self.parts)
        cknobs = next((t.knobs for t in self.tracks if t.n == COND), {})
        live: dict[str, object] = {"key": cknobs.get("e2", 0), "scale": cknobs.get("e3", "major"), "deg": 0,
                                   **{f"k{k}": () for k in kits}}
        pool = names().kind["condscale"]
        if isnum(live["scale"]) and int(str(live["scale"])) < len(pool):
            live["scale"] = pool[int(str(live["scale"]))]

        eff: dict[int, dict[str, object]] = {}
        run = {f: live[f] for f in ("key", "scale", "deg")}
        for p in self.parts:                          # (each scene's conductor: what is set, else the one before's)
            c = p.cond or Conductor()
            run.update({f: v for f, v in (("key", c.key), ("scale", c.scale), ("deg", c.degree)) if v is not None})
            eff[p.scene] = dict(run) if cond else {}
            eff[p.scene].update({f"k{k}": tuple(sorted(set(p.kmute.get(k, ())))) for k in kits})

        def state(p: Paragraph) -> dict[str, object]:
            return eff[p.scene]

        def set_live(want: dict[str, object]) -> list[str]:
            out = []
            for f, v in want.items():
                if f == "key":
                    v = midi_key(v)
                if norm(live.get(f)) == norm(v):
                    continue
                live[f] = v
                out.append(f"knob {COND} e2 {v}" if f == "key" else f"condscale {v}" if f == "scale"
                           else f"conddeg {v}" if f == "deg"
                           else f"kmute {f[1:]} " + (" ".join(str(s) for s in v) if v else "none"))  # type: ignore
                if f == "deg":
                    out.append("wait 20")             # (the degree is a chord key through the engine's queue)
            return out

        def pats_line(p: Paragraph) -> str:
            return f"scenedef {p.scene} " + " ".join(str(use.get((p.scene, k), 1) or "-") for k in range(1, n + 1))

        w: list[str] = []
        sw = self._weaves()
        sm = self._mods()
        mmute = any(p.modmute for p in self.parts)        # (MOD's mute: scenemute's 11th character, once any has it)
        for p in self.parts:
            w += set_live(state(p))
            w.append(pats_line(p))
            w.append(f"scenemute {p.scene} " + "".join("x" if any(t.n == k for t in p.mute) else "."
                                                       for k in range(1, n + 1))
                     + (("." * (MOD_BIT - n) + ("x" if p.modmute else ".")) if mmute else ""))
            if p.mod is not None:
                w.append(f"scenemod {p.scene} {sm.index(p.mod) + 1}")
            if p.weave:
                w.append(f"sceneweave {p.scene} {sw.index(p.weave) + 1}")
        if (cond or kits) and self.parts:
            # The knob's key and scale (`knob COND e2`) are written into the scene that is current as they are set,
            # and the sets above went scene by scene. So the score ends with scene 1's own conductor and kit mutes
            # set and scene 1 defined once more: the project is saved on scene 1 with the knob holding scene 1's key
            # and scale (a load sets the knob from the saved scene's, ui/sound.c apply_brain_loaded). (No `scene 1`
            # gesture: the scene is current already, and song_to_unit.py leaves scene lines out)
            w += set_live(state(self.parts[0]))
            w.append(pats_line(self.parts[0]))
        return w

    def score(self, stats_each: bool = False) -> str:
        """the .xy; stats_each: the peaks read in each paragraph (check())"""
        pats, use = self._patterns()
        self._check(pats)
        total = sum(b for _, b in self.order_)
        w = comments(f"{self.title}, {self.bpm} BPM, {total} bars.", *self.about)
        for p in self.parts:
            w += comments(f" {p.scene:2} {p.name:8} ({p.bars}) {p.about}")
        w += comments("  ".join(f"T{t.n} {t.preset or 'kit'}" + (f" ({t.about})" if t.about else "")
                                for t in self.tracks))
        script = shown(Path(self.source).resolve()) if self.source else f"tools/demos/{self.name}.py"
        w += comments(f"Written by {script} (tools/demos/songkit.py); "
                      f"to a unit: tools/song_to_unit.py.")
        w.append(f"{PROJECT}{self.project}")
        w += ["wait 300", f"bandnew {self.band}", f"bpm {self.bpm}"]
        w += [f"groove {self.groove}"] if self.groove else []
        # a send's typed slot goes before the master's lines: any mst line resets the effects pool, which places FX I and
        # FX II at their default sizes, and a later longer delay time would then find no contiguous run of blocks
        for t in self.tracks:
            w += [f"knob {t.n} {tok(k)} {v}" for k, v in t.typed()] if t.fx else []
        w += [f"mst {k} {v}" for k, v in self._master_items()]
        for what in ("metronome", "countin", "recmode", "sceneat"):
            if getattr(self.setup, what) is not None:
                w.append(f"{what} {getattr(self.setup, what)}")
        for t in self.tracks:
            if t.preset:
                # (one word: the host's preset line reads the name's first word and takes the first preset holding it,
                # so "koi rain" loaded koi drops and "pulse lead" pulse bass (2026-12-09); it reads _ as a space)
                w.append(f"preset {t.n} {t.preset.replace(' ', '_')}")
            w += [f"knob {t.n} {tok(k)} {v}" for k, v in (*t.knobs.items(), *(() if t.fx else t.typed()))]
            w += [f"param {t.n} {tok(k)} {v}" for k, v in t.params.items()]
            if t.mix is not None:
                w.append(f"mix {t.n} {t.mix}")
            if t.mixk is not None:
                w.append(f"mixk {t.n} " + (" ".join(str(k) for k in t.mixk) or "none"))
            if t.group is not None:
                w.append(f"group {t.n} {t.group}")
        for t in self.tracks:
            keys = [self._key(c) for c in pats.get(t.n, [])]
            for i, c in enumerate(pats.get(t.n, []), 1):
                if c.woven:
                    a, b, rule = c.woven
                    w.append(f"weave {t.n} {i} {keys.index(self._key(a)) + 1} {keys.index(self._key(b)) + 1} {rule}")
                    continue
                w.append(" ".join([f"pat {t.n} {i} {c.bars * BAR}", *c.options]))   # (always: the default is a bar)
                w += c.lines(t.n, i)
        for i, wp in enumerate(self._weaves(), 1):
            w.append(f"wvpat {i} {wp.bars * BAR}")
            w += [f"wvstep {i} {s + 1} {tr} {ln}" for s, tr, ln in wp.steps]
        for t in self.tracks:
            if t.weave:
                src, c, rule = t.weave
                at_ = c if isinstance(c, int) else [self._key(x) for x in pats.get(src.n, [])].index(self._key(c)) + 1 \
                    if self._key(c) in [self._key(x) for x in pats.get(src.n, [])] else 0
                if not at_:
                    raise ValueError(f"songkit: T{t.n} weave: that clip is not one of T{src.n}'s patterns")
                w.append(f"weaveset {t.n} {src.n} {at_} {rule}")
                if t.weave_cued:
                    w.append(f"weaveplays {t.n} cued")
        mods = self._mods()
        if mods:                                      # (a project's data: before the first tap, as song_to_unit cuts)
            data = w[w.index(f"{PROJECT}{self.project}") + 1:]
            if self._lanes is None:
                self._mod_probe(data, mods)
            w += [x for i, m in enumerate(mods, 1) for x in m.lines(i)]
        n = max(t.n for t in self.tracks if t.n <= NSEQ)
        w += self._scenes(use, n)
        w += ["song " + " ".join(f"{p.scene}:{b}" for p, b in self.order_), f"songloop {int(self.loop)}",
              f"expect tempo {self.bpm}",
              f"# ---- played from the Song page (HOME, SELECT to Song, PLAY): tools/demos/render.sh {self.name}"]
        if self.solo:                                 # (a gesture: ui.solo, not in the project; the unit's file stops above)
            w.append("solo " + " ".join(str(t.n) for t in self.solo))
        w += ["tap HOME", "turn SELECT 1", "expect page Song", "stats reset", f"wav loom_demo_{self.name}.wav",
              "tap PLAY", "bars 0.5"]                # (each scene read half a bar into its paragraph)
        for p, b in self.order_:
            w += (["stats reset"] if stats_each else []) + [f"expect scene {p.scene}", f"bars {b}"]
            w += ["stats"] if stats_each else []
        w += ["wait 3000", "wavstop", "stats"]
        text = "\n".join(w) + "\n"
        for ln in text.splitlines():                  # (its physical lines: an author's newline cannot make a command
            if not ln.startswith("#") and len(ln.encode()) > L_MAX:     #  out of a comment, and a command the host cuts
                raise ValueError(f"songkit: a score line of {len(ln.encode())} bytes is past the {L_MAX} the host "   # is
                                 f"reads (host.c words): {ln[:60]}...")                                     # silently not it
        return text

    def main(self, argv: Sequence[str] | None = None) -> None:
        """the score into build/demos/scores/ (or --out's directory), and with --check its render on the host"""
        ap = argparse.ArgumentParser(prog=Path(sys.argv[0]).name, description=self.title)
        ap.add_argument("--out", type=Path, default=None, metavar="DIR",
                        help="where the score goes (default: build/demos/scores)")
        ap.add_argument("--check", action="store_true",
                        help="render it on the host: each paragraph's peaks and its tracks' levels under the mix")
        a = ap.parse_args(argv)
        out = (a.out or ROOT / "build/demos/scores") / f"{self.name}.xy"
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(self.score())
        print(f"{shown(out)}: {sum(b for _, b in self.order_)} bars")
        if a.check:
            self.check()

    def mod_roundtrip(self) -> list[str]:
        """the MOD track as the store keeps it: the score's project (to its first tap, as song_to_unit.py takes it)
        saved and dumped on the host; the dump's modpat, modlane, modval and scenemod lines against the score's (a
        pattern the dump leaves out as a new project's, 16 steps of a sixteenth, is not compared), and each scene's MOD
        mute. The differences, none when it round-trips"""
        sc = self.score().splitlines()
        cut = first_tap(sc)
        kinds = ("modpat", "modlane", "modval", "scenemod")
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "r.xy").write_text("\n".join([*sc[:cut], "wait 50", "projsave 1", "wait 100",
                                                     f"dump {d}/dump.txt 1"]) + "\n")
            r = subprocess.run([str(HOST), str(Path(d) / "r.xy"), d], capture_output=True, text=True, timeout=300)
            if r.returncode or not (Path(d) / "dump.txt").exists():
                return [f"the host: {(r.stdout + r.stderr)[-400:]}"]
            dump = (Path(d) / "dump.txt").read_text().splitlines()
        def named(line: str) -> str:
            """a lane's line with its parameter as the host names it: the score may write it by number (65 is d1.cut),
            the dump names it, and the store holds the number either way"""
            f = line.split()
            if f[0] in ("modlane", "modval") and f[2] != "mst":
                f[3] = norm(param_name(f[3], "a MOD lane"))
            return " ".join(f)

        want = sorted(named(l) for l in sc[:cut] if l.split()[0] in kinds and not re.fullmatch(r"modpat \d+ 16 1", l))
        got = sorted(named(l) for l in dump if l.split()[:1] and l.split()[0] in kinds)
        out = [f"written, not in the dump: {l}" for l in want if l not in got]
        out += [f"in the dump, not written: {l}" for l in got if l not in want]
        for p in self.parts:
            ml = next((l for l in dump if l.startswith(f"scene {p.scene} mute")), "")
            if ml.endswith(" mod") != p.modmute:
                out.append(f"scene {p.scene}'s MOD mute: {ml!r}")
        return out

    def check(self) -> None:
        """the score rendered on the host with the peaks of each paragraph (build/app/host/reson8_host); with a MOD
        track, its round trip through the store first (mod_roundtrip) and the lanes the project uses"""
        if self._mods():
            bad = self.mod_roundtrip()
            if bad:
                sys.exit("check: the MOD track does not round-trip:\n  " + "\n  ".join(bad))
            lanes = self.lanes()
            if lanes is not None:                     # (the score above wrote its MOD: the probe counted)
                lk, al = lanes
                print(f"  MOD: {len(self._mods())} patterns round-trip; lanes {al} of {NLANE} ({lk} locks, "
                      f"{al - lk} MOD)")
        d = ROOT / "build/demos" / f"check_{self.name}"
        d.mkdir(parents=True, exist_ok=True)
        (d / "song.xy").write_text(self.score(stats_each=True))
        r = subprocess.run([str(ROOT / "build/app/host/reson8_host"), str(d / "song.xy"), str(d)],
                           capture_output=True, text=True)
        stats = [l for l in r.stdout.splitlines() if l.startswith("stats:")]
        if r.returncode or "FAIL" in r.stdout:
            sys.exit(f"check: {(r.stdout + r.stderr)[-800:]}")
        heard = self.hear(d)
        warned = 0
        for i, ((p, _), s) in enumerate(zip(self.order_, stats)):
            v = re.search(r"peak synth voices (\d+) \(of (\d+)\)", s)
            ld = re.search(r"model load peak (\d+) %", s)
            if not (v and ld):
                sys.exit(f"check: no peaks in {s!r}")
            levels, warns = heard_notes(heard[i]) if heard else ("", [])
            print(f"  {p.scene:2} {p.name:8} voices {v[1]:>2} of {v[2]}  load {ld[1]:>3} %"
                  + (f"  under the mix: {levels}" if levels else ""))
            for w in warns:
                print(f"       warning: {w}")
            warned += len(warns)
        if heard:
            print(f"  the mix: {warned or 'no'} warning{'s' * (warned != 1)} (stems: {shown(d / 'stems')})")
        print(f"  the render: {(d / f'loom_demo_{self.name}.wav').relative_to(ROOT)}")

    def hear(self, d: Path) -> list[dict] | None:
        """the mix heard, paragraph by paragraph (analyze.py levels(): the gaps, each track's level under the mix and
        how much of its held notes it sounds through): each track alone with its FX returns (render.sh STEMS=1's
        stems, rendered side by side into d/stems) against the render d/song.xy made. None, and a note why, when no
        Python can run analyze.py"""
        py = analyze_python()
        if py is None:
            print("  (the mix not heard: no Python with numpy and scipy, and no uv to make one)")
            return None
        wav = f"loom_demo_{self.name}.wav"
        played = sorted({t.n for p, _ in self.order_ for t in p.plays if t.n <= NTRK})
        procs = []
        for n in played:
            o = d / "stems" / f"T{n}"
            o.mkdir(parents=True, exist_ok=True)
            procs.append(subprocess.Popen([str(HOST), str(d / "song.xy"), str(o)], stdout=subprocess.DEVNULL,
                                          stderr=subprocess.DEVNULL,
                                          env={**os.environ, "LOOM_LOAD": "0", "LOOM_MST": "raw",
                                               "LOOM_SOLO": f"{n},fx1,fx2"}))
        if any(p.wait() for p in procs):
            sys.exit(f"check: a stem did not render (the host under LOOM_SOLO, into {shown(d / 'stems')})")
        spec = {"mix": str(d / wav), **self.mix_spec(),
                "stems": {f"T{n}": str(d / "stems" / f"T{n}" / wav) for n in played}}
        (d / "levels.json").write_text(json.dumps(spec))
        r = subprocess.run([*py, str(ROOT / "tools/demos/analyze.py"), "--levels", str(d / "levels.json")],
                           capture_output=True, text=True)
        if r.returncode:
            sys.exit(f"check: analyze.py --levels: {(r.stdout + r.stderr)[-800:]}")
        return json.loads(r.stdout)

    def mix_spec(self) -> dict[str, list]:
        """what analyze.py's levels() is told of the song: `marks`, the paragraphs' starts and the song's end (s, from
        PLAY, which the render starts with); `plays`, each paragraph's tracks that play; `held`, each paragraph's
        {track: [[from, to] s, ...]}, the spans its notes of MIX_HELD_STEPS or longer are held as written (a pattern's
        scale applied, a clip shorter than its paragraph repeated; a note with a condition left out, as it may not
        play; a woven clip's notes are the host's, so none)"""
        sixteenth = 60 / self.bpm / 4
        marks, plays, held = [0.0], [], []
        for p, b in self.order_:
            s0, s1 = marks[-1], marks[-1] + b * BAR * sixteenth
            marks.append(s1)
            plays.append([f"T{t.n}" for t in p.plays if t.n <= NTRK])
            spans: dict[str, list[list[float]]] = {}
            for t, c in p.plays.items():
                if t.n > NTRK or c.woven:
                    continue
                o = c.options[0] if c.options else "1"
                step = sixteenth * (0.5 if o == "h" else int(o))
                period = c.bars * BAR * step
                cond = {m.step for m in c.marks if m.kind == "chance"}
                ss = sorted((s0 + k * period + e.step * step, s0 + k * period + (e.step + e.len) * step)
                            for k in range(int((s1 - s0) // period) + 1) for e in c.notes
                            if e.step not in cond and e.len >= MIX_HELD_STEPS)
                merged: list[list[float]] = []
                for f, e in ss:
                    if f >= s1:
                        break
                    if merged and f <= merged[-1][1]:
                        merged[-1][1] = max(merged[-1][1], min(e, s1))
                    else:
                        merged.append([f, min(e, s1)])
                if merged:
                    spans[f"T{t.n}"] = merged
            held.append(spans)
        return {"marks": marks, "plays": plays, "held": held}


    def host_reads(self, reads: Sequence[str], track: int | None = None, tag: str = "reads") -> list[int]:
        """the song played on the host from the Song page's PLAY, then `reads` (score lines whose reads are each an
        `expect heldT >-1` or `expect voices >-1`, which pass and print the value): the values, in order. With
        `track`, that track's notes alone (every other track's notes, hits, tricks and locks taken out). A demo's
        --check reads its carries this way (slackwater, late_landing); the probe's score is
        build/demos/check_<name>/<tag>.xy"""
        lines = self.score().splitlines()
        cut = next(i for i, l in enumerate(lines) if l.startswith("tap HOME"))
        keep = [l for l in lines[:cut] if track is None or not re.match(r"(notes|hits|trick|lock) (\d+) ", l)
                or re.match(rf"(notes|hits|trick|lock) {track} ", l)]
        keep += ["tap HOME", "turn SELECT 1", "expect page Song", "tap PLAY", *reads]
        d = ROOT / "build/demos" / f"check_{self.name}"
        d.mkdir(parents=True, exist_ok=True)
        (d / f"{tag}.xy").write_text("\n".join(keep) + "\n")
        r = subprocess.run([str(HOST), str(d / f"{tag}.xy"), str(d)], capture_output=True, text=True,
                           env={**os.environ, "LOOM_LOAD": "0"})
        got = [int(v) for v in re.findall(r"ok (?:held\d|voices) == (-?\d+)", r.stdout)]
        want = sum(1 for l in reads if re.match(r"expect (?:held\d|voices) >-1$", l))
        if r.returncode or "FAIL" in r.stdout or len(got) != want:
            sys.exit(f"{tag}: {(r.stdout + r.stderr)[-800:]}")
        return got
