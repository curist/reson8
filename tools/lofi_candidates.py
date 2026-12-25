# SPDX-License-Identifier: MPL-2.0
"""lofi's candidates by ear: a page a round - six pairs for the engine's unused corners, four shapes for its 1-bit depth.

lofi (engine 5, app/dsp/lofi.h) landed on five presets (tools/presets/lofi.py), and those five use part of their panel:
depths `4bit` `4b/2` `8bit` `step` and never `1bit`, waves `pulse` `tri` `wram` and never `saw` or `noise`, crush 0 on
every one, two of the sixteen wave tables (`sq50`, `voxa`) and two of STEP's thirty-two values (`const`, `d7`). The
owner asked to hear the corners the presets leave, as a comparison for character: this page asks, pair by pair, whether
a candidate offers something a player would use - differently enough from the sound beside it to earn a preset - and
not whether it reproduces anything.

    crush bass  a 4b/2 triangle with the half-rate hold and a hard crush (X1 96) - a gritty sub
    noise perc  the noise source with a percussive envelope (`arp 8bit`'s own, tightened)
    saw lead    the bright saw at 4-bit depth
    stair wob   STEP's triangle on a looping divider (X3 20, `l4`) - a 240 Hz wobble
    1bit bass   1-bit depth, whose quarter-scale DC is kept as theirs is - a clangy bass
    vox lead    a high wave table (`voxo`) with a touch of crush - a vocal-ish lead

Both sides are our voice through tools/render_par.sh, dry, centred, at 44.1 kHz. The existing side is the preset as it
ships (`--preset <name>`, nothing set by hand). The candidate side is `pulse ld` - the panel's neutral voice: chip
`4bit`, wave `pulse`, duty `25%`, tone open, no crush, no table, no step, the open filter, no character - with the
row's bytes written over it (`--set e1=… --set x1=… --set a=…`, and the voice's line and octave). render_par applies
the preset before the sets (tools/render_par.c: the preset at 199, the sets at 225), so the order on the line is not
what decides the sound; what decides it is that the sets are passed at all, which `--check` holds with the neighbour's
own render and with the row's character byte, moved.

One loudness a pair, A and B in a random order (key.json - not to be opened before the marks are in). The page's
control is round_page's own: the first row's existing side, `wave bass`, against itself, appended as the seventh row.
It is a real A = B, which is all a control is asked to be; the page never says which row it is.

Host-only, and the page's own rows only: a candidate the owner kept earns its preset in tools/presets/lofi.py (the
four of the round of 2026-11-21, byte for byte as the page played them - `--verify` holds that), and the two rejected
are no presets at all. Nothing here is built for a unit, installed or measured on one.

The second round (`--round onebit`, build/lofi/1bit) is the owner's, after that round's marks: the one candidate it
cut, `1bit bass` (1-bit, 12.5 % pulse, tone 70), was cut as unpleasant - at 1 bit the depth keeps its DC, the
reference's own, and a quarter scale on a narrow duty reads as dirt on a bass. So this page asked whether the depth
could work at all in other shapes, four candidates each beside an existing lofi preset:

    sq 1bit     1-bit at 50 % duty, tone 60 - the pulse's mean is taken off analytically, so this one is DC-free: a
                plain dark square
    wram 1bit   1-bit reads a nibble's top bit, so the table sets the duty - a narrow, table-defined square no other
                setting reaches
    buzz 1bit   the `buzz` table at 1 bit - a grain rather than a duty
    crush sq    `sq 1bit` with the coarse crush on (X1 96: a 13-sample hold) - the chiptune rasp, and the one row where
                crush bites on a 1-bit sound

Its two 1-bit pulse rows are at E3 3, the panel's 50 %, not the E3 2 the brief first named: the non-STEP duties are
12.5/25/37.5/50 % (`lofi_duty`), and at 1 bit E3 2 measures a quarter-scale DC where 3 measures none - the DC-free
square is the whole reason `sq 1bit` exists. `--check` holds that with each render's mean, holds the crush's hold to
changing the sound, and states the round's two inertness notes: the quantiser is a no-op on the noise source (the same
render at 4bit, 4b/2 and 8bit, byte for byte), while 1 bit was the one depth that was not inert on it - the LFSR
stepped on every reload there and only on a wrap inside the hold elsewhere, which is why that depth's removal took its
noise rate with it (lofi.h) - and no row's bytes are the rejected `1bit bass`'s.

Renders go to build/lofi/candidates/{listen/NN-A.wav, listen/NN-B.wav, index.html, key.json} for the six, and
build/lofi/1bit/{the same} for the four. The second page is history now: the owner dropped the `1bit` depth on
2026-11-21 (E1's four positions are `4bit` `4b/2` `8bit` `step`, and a stored 3 is `step`), so `--round onebit`
refuses a rebuild rather than render STEP under a 1-bit row's name - the page in build/lofi/1bit is the round as it was
played. Its marks are in, though: the owner kept one row, `sq 1bit`, which ships as lofi's `sq 50`, and `--verify`
still runs for that (see below); `--check` stays refused, because it renders the rows.
    uv run --no-project --with numpy python tools/lofi_candidates.py [--round six | --round onebit] [--check | --verify]
    --check  verifies every row and exits non-zero on a fault (no page is written)

`--check`'s hooks are the ways this page could quietly say nothing. A candidate's sets dropped would render `pulse ld`
in both slots and the row would still sound, so every candidate must differ from `pulse ld` alone and from the preset
beside it (by construction: not the same samples, correlation under 0.999, and a difference well above the noise) - row
2's noise in particular must not be row 2's neighbour - and the same bytes with `--preset` after them on the line must
render identically, which is what says the sets land after the preset and not under it. A character byte the engine does not read in that
configuration would leave the row carrying a label it does not play, so each row's own byte moved must change the
sound (X1 on row 1, E2 on 2 and 3, X3 on 4, E1 on 5, X2 on 6). E4 (tone) is the one continuous knob and reaches the
one-pole on every row, so the same byte at 0 must change every row: that is what says the sets are in the sound rather
than in the argument list. And the six candidates must be six sounds: each rendered on one gesture of the check's own
and held against the others, because the rows' own gestures differ anyway and would pass that without saying anything.
The control is bit-identical by construction (round_page.control_row), and `--check` builds the row the page appends.

`--verify` is the gate the marks set, and the only thing that says the shipped sound is the sound the owner heard: for
each candidate the round kept (`SHIPPED`), the page's own render - the row's bytes over the neutral voice, on the row's
events - and the factory preset of that name on the same events must be byte-identical. A preset's bytes can be edited
away from the page's without any page changing, and this is what would catch it. Each candidate the round rejected
(`NOT_SHIPPED`) must have no preset of its name, and that is a fault, not a report: a rejected candidate coming back as
a factory preset is the round's answer overruled without a new one. The two reasons are not one - `crush bass` was
heard as `wave bass` (the page's closest pair), `1bit bass` was cut by the owner as unpleasant - so each says its own.

`--verify` with `--round onebit` is the six's way round with one thing forced on it, because that page's marks are in
but the depth it played no longer exists. The one row the owner kept must be the factory preset it ships as - `sq 1bit`
is `sq 50` - rendering it byte for byte at the depth that survives (`4bit`; at 50 % duty the depth was inert, so the
row is the same sound at 0, 1 and 2), and the three he did not keep must be no presets at all. Rendering that row is
what `--check` may not do any more, so `--verify` does it alone, on the row's own events.
"""
import subprocess, sys, tempfile
from pathlib import Path
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import round_page as rp  # noqa: E402  (the pair, the WAVs, the key and the page every listening round shares)

R = Path(__file__).resolve().parents[1]
OUT = R / "build/lofi"
RENDER = R / "tools/render_par.sh"          # this tree's voice path, dry (it rebuilds build/host/render_par each call)
PAR = R / "build/host/render_par"           # what RENDER leaves built: --check's renderer once fresh() has run
CURRENT = False                             # (PAR then holds this tree's sources: fresh() sets it)

NEUTRAL = "pulse ld"                        # the panel's neutral voice: chip 4bit, wave pulse, duty 25%, tone open
NEUTRAL_SETS = (("ltype", 0), ("oct", 2))   # its line and octave, where the candidates are played
PANEL = ("e1", "e2", "e3", "e4", "x1", "x2", "x3")      # the knobs this page writes: chip wave duty tone, crush
                                                        # table step; a row's bytes, in the panel's own order

# the six candidates, in the page's own order: the existing preset each stands nearest, the row's bytes and amp
# envelope, the gesture, and the byte that carries its character with a value it reads differently - `live` is what
# `--check` moves to prove the engine reads that byte rather than a name
CANDIDATES = [
    {"name": "crush bass", "near": "wave bass", "section": "bass riff",
     "question": "two notes at 36, 600 ms each",
     "bytes": {"e1": 1, "e2": 1, "e3": 0, "e4": 60, "x1": 96, "x2": 0, "x3": 0}, "amp": (0, 50, 70, 20),
     "live": ("x1", 0), "events": "0:36:110:600 700:36:110:600"},
    {"name": "noise perc", "near": "arp 8bit", "section": "percussion",
     "question": "four 150 ms hits at 60, 100, 110 and 90",
     "bytes": {"e1": 2, "e2": 3, "e3": 0, "e4": 100, "x1": 40, "x2": 0, "x3": 0}, "amp": (0, 20, 0, 15),
     "live": ("e2", 0), "events": "0:60:120:150 250:60:100:150 500:60:110:150 750:60:90:150"},
    {"name": "saw lead", "near": "wave lead", "section": "lead line",
     "question": "60 then 62, 700 ms each",
     "bytes": {"e1": 0, "e2": 2, "e3": 1, "e4": 80, "x1": 0, "x2": 0, "x3": 0}, "amp": (0, 60, 90, 30),
     "live": ("e2", 3), "events": "0:60:110:700 800:62:110:700"},
    {"name": "stair wob", "near": "step lead", "section": "staircase",
     "question": "one note at 55 held 1.8 s",
     "bytes": {"e1": 3, "e2": 1, "e3": 1, "e4": 90, "x1": 0, "x2": 0, "x3": 20}, "amp": (0, 64, 127, 40),
     "live": ("x3", 0), "events": "0:55:110:1800"},
    {"name": "1bit bass", "near": "wave bass", "section": "bass line",
     "question": "36 then 43, 900 ms each",
     "bytes": {"e1": 3, "e2": 0, "e3": 0, "e4": 70, "x1": 0, "x2": 0, "x3": 0}, "amp": (0, 50, 70, 20),
     "live": ("e1", 0), "events": "0:36:110:900 1000:43:110:900"},
    {"name": "vox lead", "near": "wave lead", "section": "lead line",
     "question": "67 then 65, 900 ms each",
     "bytes": {"e1": 0, "e2": 4, "e3": 1, "e4": 110, "x1": 16, "x2": 12, "x3": 0}, "amp": (0, 70, 90, 30),
     "live": ("x2", 0), "events": "0:67:110:900 1000:65:110:900"},
]

ONE_GESTURE = "0:48:110:1200"               # (the checks' own: not any row's, and only to prove the rows are sounds)

# the round's verdict, by candidate name: what earned a preset in tools/presets/lofi.py, and what did
# not, each with the reason --verify reports and faults on if a preset ever carries the name
SHIPPED = ("noise perc", "saw lead", "stair wob", "vox lead")
NOT_SHIPPED = (("crush bass", "heard as a duplicate of `wave bass`, the page's closest pair"),
               ("1bit bass", "cut by the owner as unpleasant"))

TITLE = "Does the candidate earn a preset?"
EYEBROW = "RESON-8 · six candidates for lofi, each beside the preset it stands nearest"
LEDE = ("<b>Six pairs</b> — a candidate sound for the lofi engine beside an existing lofi preset, on a gesture that "
        "suits the pair, and one row that is the same sound twice, which you won't be told about. A and B are in a "
        "random order. Switch between A and B while it plays; the position carries over. Mark every row, press "
        "<b>Show my marks</b> and paste the line into the chat. Reveal only after that."
        "<br><br>This page asks <b>does the candidate (one of each pair) offer something you would use?</b> Is it "
        "different enough from the sound beside it to earn a preset, or does it duplicate it?")

# ---- the 1-bit round: four shapes for the depth the first round's `1bit bass` was cut on --------------------------
# CLOSED to a rebuild (2026-11-21, after the marks): the owner dropped the 1-bit position, so these rows' `e1` 3 is not
# a depth any more - E1's four positions are 0 `4bit`, 1 `4b/2`, 2 `8bit`, 3 `step` since then, and a stored 3 is `step`
# (synth.c lofi_e1_load; record 42's addendum). The table is kept as the round was played, and the page is not rebuilt:
# these bytes would render STEP, not 1 bit. Its marks are in, so `--verify` still runs; `--check` does not.
# The first round cut `1bit bass` (1-bit, 12.5 % pulse, tone 70) as unpleasant: at 1 bit the depth keeps its DC - the
# reference's own, a quarter scale on a narrow duty - and on a bass it reads as dirt. These four are the depth in other
# shapes, each beside the preset it stands nearest. Their two 1-bit pulse rows are at E3 3, the panel's 50 %: the
# non-STEP duties are 12.5/25/37.5/50 % (lofi_duty), and at 1 bit E3 2 keeps a quarter-scale DC where 3 keeps none,
# which check_onebit measures. `crush sq` is `sq 1bit` with the coarse crush on, so it takes the same duty.
ONEBIT_CANDIDATES = [
    # (E1 is inert at 50 % - a 50 % pulse swings exactly ±1, so every depth gives the same samples - which is why the
    # byte this row's live check moves is the duty)
    {"name": "sq 1bit", "near": "pulse ld", "section": "lead line",
     "question": "60 then 62, 700 ms each",
     "bytes": {"e1": 3, "e2": 0, "e3": 3, "e4": 60, "x1": 0, "x2": 0, "x3": 0}, "amp": (0, 60, 100, 30),
     "live": ("e3", 2), "events": "0:60:110:700 800:62:110:700"},
    {"name": "wram 1bit", "near": "vox lead", "section": "lead line",
     "question": "64 then 67, 700 ms each",
     "bytes": {"e1": 3, "e2": 4, "e3": 1, "e4": 80, "x1": 0, "x2": 1, "x3": 0}, "amp": (0, 60, 90, 30),
     "live": ("x2", 0), "events": "0:64:110:700 800:67:110:700"},
    {"name": "buzz 1bit", "near": "vox lead", "section": "lead line",
     "question": "64 then 62, 700 ms each",
     "bytes": {"e1": 3, "e2": 4, "e3": 1, "e4": 90, "x1": 0, "x2": 14, "x3": 0}, "amp": (0, 64, 100, 30),
     "live": ("x2", 0), "events": "0:64:110:700 800:62:110:700"},
    # (the same phrase and the same preset as the first row: the two 1-bit squares stand side by side on one gesture)
    {"name": "crush sq", "near": "pulse ld", "section": "lead line, the same phrase again",
     "question": "60 then 62, 700 ms each",
     "bytes": {"e1": 3, "e2": 0, "e3": 3, "e4": 70, "x1": 96, "x2": 0, "x3": 0}, "amp": (0, 50, 90, 25),
     "live": ("x1", 0), "events": "0:60:110:700 800:62:110:700"},
]

# the sound the round before this one cut, whose bytes no row may be: 1-bit depth, 12.5 % pulse, tone 70
REJECTED = {"e1": 3, "e2": 0, "e3": 0, "e4": 70}
# the round's verdict (record 42's addendum): one row was kept - `sq 1bit`, the 50 % pulse at tone
# 60 - and it ships as lofi's `sq 50`, at the depth that survives. It is `4bit` because at 50 % duty a pulse already
# swings exactly ±1: the row renders byte for byte the same at 4bit, 4b/2 and 8bit (the page's `--check` printed it),
# and at the `1bit` depth too (task 13's report re-rendered the pre-removal build, which still had that position). So
# `--verify` renders the row with E1 0, this engine's own byte for that sound, and holds `sq 50` to it byte for byte.
# The other three were not kept and may be no presets: at 1 bit the depth is audible where a table's top bit sets the
# duty, and there the owner preferred `vox lead` (twice); `crush sq` is the kept square with the coarse crush on.
ONEBIT_SHIPPED = {"sq 1bit": "sq 50"}
ONEBIT_NOT_SHIPPED = (("wram 1bit", "not kept: at 1 bit the table sets the duty, and the owner preferred `vox lead`"),
                      ("buzz 1bit", "not kept: the same, a grain rather than a duty, and `vox lead` was preferred"),
                      ("crush sq", "not kept: `sq 1bit` with the coarse crush on; the plain square is the one that ships"))
ONEBIT_DEPTH = 0        # (E1 0 `4bit`: the byte that sound has now; the row's 3 named the `1bit` position that is gone)
NOISE = "0:60:120:150 250:60:100:150"       # (the check's noise gesture: the hit `noise perc` is played on)
ONEBIT_TITLE = "Can the 1-bit depth work at all?"
ONEBIT_EYEBROW = "RESON-8 · four shapes for lofi's 1-bit depth, each beside an existing lofi preset"
ONEBIT_LEDE = ("<b>Four pairs</b> — a candidate sound for the lofi engine beside an existing lofi preset, on a short "
               "phrase, and one row that is the same sound twice, which you won't be told about. A and B are in a "
               "random order. Switch between A and B while it plays; the position carries over. Mark every row, press "
               "<b>Show my marks</b> and paste the line into the chat. Reveal only after that."
               "<br><br>The first 1-bit candidate was <b>cut as unpleasant</b>: at 1 bit the depth keeps its DC "
               "— the reference's own — and on a bass with a narrow duty that reads as dirt. These four are the same "
               "depth in other shapes, so the page asks <b>can the 1-bit depth work at all?</b> Is any of these a "
               "sound you would use — different enough from the preset beside it to earn a preset — or does the depth "
               "still read as dirt?")


def fresh():
    """--check's renderer: tools/render_par.sh regenerates build/gen/presets.h and recompiles the voice path on every
    call (~1.2 s of a run's ~50 renders), and one call leaves build/host/render_par as that path built from this
    tree's sources - so --check makes it current here, once, and renders through the binary afterwards. Keeping it
    current is the one thing a direct call cannot do, so this call is not optional; page() keeps the wrapper per
    render instead, where a stale binary must never reach the page"""
    global CURRENT
    render(["--preset", NEUTRAL, "0:60:100:100"], NEUTRAL)
    CURRENT = True


def render(args, name):
    """one render of the row's events through the voice path, as mono float: through build/host/render_par once
    fresh() has made it current, and through tools/render_par.sh until then"""
    with tempfile.NamedTemporaryFile(suffix=".f32", dir=OUT) as f:
        r = subprocess.run([str(PAR if CURRENT else RENDER), f.name, *args], capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"lofi_candidates: {name}: {r.stderr.strip()}")
        return np.fromfile(f.name, dtype="<f4").astype(float)


def sets(spec, live=None):
    """the row's bytes as render_par's --set words: the seven panel bytes, then the amp envelope, then the neutral
    voice's line and octave - built from the table, so a row cannot carry a byte the table does not; `live` moves the
    one byte --check reads the engine through"""
    v = {k: spec["bytes"][k] for k in PANEL}                # (no byte the table lacks, none of the seven missing)
    a, d, s, r = spec["amp"]
    v.update({"a": a, "d": d, "s": s, "r": r})
    v.update(dict(NEUTRAL_SETS))
    if live:
        v[live[0]] = live[1]
    words = []
    for k, val in v.items():
        words += ["--set", f"{k}={val}"]
    return words


def candidate(spec, live=None, gesture=None):
    """the candidate side: the panel's neutral voice with the row's bytes written over it, on the row's gesture (or on
    `gesture`, which is how the six are held to one gesture)"""
    return render(["--preset", NEUTRAL, *sets(spec, live), gesture or spec["events"]], spec["name"])


def near(spec):
    """the existing side: the preset as it ships, nothing set by hand"""
    return render(["--preset", spec["near"], spec["events"]], spec["near"])


def labels(spec):
    """the row's two sides as the page's key names them; nothing here reaches the page itself"""
    return f"our lofi {spec['near']}", f"candidate {spec['name']}"


def sound(spec, label):
    """the render a side's label names, rebuilt from the row's own table: one place decides what each label plays, so
    the page's audio and its key cannot drift apart"""
    return near(spec) if label == labels(spec)[0] else candidate(spec)


def differ(x, y):
    """two renders padded to one length, and how far apart they are: their correlation, and the difference's RMS in
    dB off the first's"""
    n = max(len(x), len(y))
    x, y = np.pad(x, (0, n - len(x))), np.pad(y, (0, n - len(y)))
    corr = float(np.corrcoef(x, y)[0, 1])
    return corr, float(20 * np.log10(max(np.sqrt(np.mean((x - y) ** 2)), 1e-12) /
                                     max(np.sqrt(np.mean(x ** 2)), 1e-12)))


def build(cands):
    """a page's rows, from its candidate table: the preset beside the candidate on the row's gesture, one loudness a
    pair; the sides are kept by their label - check() re-renders each side from the label and holds the page's WAVs to
    it"""
    built = []
    for spec in cands:
        la, lb = labels(spec)
        x, y = near(spec), candidate(spec)
        a, b, gain = rp.pair(x, y)
        built.append({"row": {"section": spec["section"], "question": spec["question"], "A": la, "B": lb,
                              "a": a, "b": b, "gain": gain},
                      "sides": {la: x, lb: y}, "spec": spec})
    return built


def hooks(built):
    """the ways a page could quietly say nothing, gated once: a candidate's sets dropped or not landing after the
    preset; a character byte the engine does not read in that configuration; a tone byte that is not in the sound; and
    rows that are one sound. Each would still write sounding pairs, and they would say nothing about the engine."""
    cands = [r["spec"] for r in built]
    for r in built:
        spec = r["spec"]
        cand = r["sides"][labels(spec)[1]]
        plain = render(["--preset", NEUTRAL, spec["events"]], NEUTRAL)
        corr, _ = differ(cand, plain)
        if np.array_equal(cand, plain) or corr > 0.999:
            sys.exit(f"lofi_candidates: {spec['name']}: the candidate's sets are not in the render - it is `{NEUTRAL}`"
                     " as it ships, so the row compares the neutral voice with the neighbour")
        late = render([*sets(spec), spec["events"], "--preset", NEUTRAL], spec["name"])
        if not np.array_equal(cand, late):                  # (the order on the line is not what decides the sound:
            sys.exit(f"lofi_candidates: {spec['name']}: the sets do not land after the preset - the row's bytes and "
                     "`--preset` in another order render differently, so a row could compare the neutral voice twice")
        moved = candidate(spec, spec["live"])
        if np.array_equal(cand, moved):
            sys.exit(f"lofi_candidates: {spec['name']}: {spec['live'][0].upper()} {spec['bytes'][spec['live'][0]]} -> "
                     f"{spec['live'][1]} does not change the sound, so the row does not play the byte it is named for")
        tone0 = candidate(spec, ("e4", 0))
        if np.array_equal(cand, tone0):
            sys.exit(f"lofi_candidates: {spec['name']}: E4 does not reach the one-pole, so the row's tone is not in "
                     "the sound")
    heard = [candidate(spec, gesture=ONE_GESTURE) for spec in cands]
    for i, one in enumerate(heard):
        for j in range(i + 1, len(heard)):
            corr, _ = differ(one, heard[j])
            if abs(corr) > 0.99:
                sys.exit(f"lofi_candidates: {cands[i]['name']} and {cands[j]['name']} are one sound "
                         f"(correlation {corr:+.3f} on one gesture): the {len(heard)} rows are not as many sounds")


def check(built):
    """every row: both sides sounding, one loudness, peaks at -1 dBFS, each side the render its label names, and the
    two sides distinct by construction - then the hooks, and the control the page appends (row 1's existing side,
    `wave bass`, against itself), which is bit-identical by construction"""
    for r in built:
        row, spec = r["row"], r["spec"]
        tags = f"candidates: {row['section']} - {row['question']}"
        rp.check_row(row, r["sides"][row["A"]], r["sides"][row["B"]], tags)
        for side in ("A", "B"):                  # (either side may be A: that is the round)
            if row[side] not in labels(spec):
                sys.exit(f"lofi_candidates: {tags}: {side} is labelled {row[side]!r}, which is neither side")
            was = sound(spec, row[side])
            if np.corrcoef(row[side.lower()][:len(was)], was)[0, 1] < 0.999:
                sys.exit(f"lofi_candidates: {tags}: {side} is labelled {row[side]!r} but is not that render")
        for side in (row["A"], row["B"]):
            peak = np.abs(r["sides"][side]).max()
            if not peak < 1.0:
                sys.exit(f"lofi_candidates: {tags}: {side} clips in its own render ({peak:.3f})")
        x, y = r["sides"][labels(spec)[0]], r["sides"][labels(spec)[1]]
        corr, depth = differ(x, y)
        if np.array_equal(x, y) or corr > 0.999 or depth < -30.0:   # (row 1 is the closest of the six at about -19 dB:
                                                                    # grit, not silence - the ear decides whether it
                                                                    # earns a preset)
            sys.exit(f"lofi_candidates: {tags}: the candidate is the sound beside it (correlation {corr:+.3f}, "
                     f"{depth:.1f} dB apart)")
        bytes_ = " ".join(f"{k.upper()} {spec['bytes'][k]}" for k in PANEL)
        print(f"  {row['section']}: {row['question']} - {spec['near']} against {spec['name']}\n"
              f"    {bytes_}; amp {spec['amp']}; the pair {corr:+.3f} correlated, {depth:.1f} dB apart\n"
              f"    {len(x) / 44100:.2f} s vs {len(y) / 44100:.2f} s, matched at {row['gain']:.2f}x, peaks "
              f"{20 * np.log10(max(np.abs(row['a']).max(), np.abs(row['b']).max())):.1f} dBFS")
    hooks(built)
    control = rp.control_row(built[0]["row"])    # (page() appends the same row: the gate exercises what it prints)
    print(f"    the control, a seventh row: {control['A']} against itself, bit-identical "
          f"({np.array_equal(control['a'], control['b'])})")
    print(f"candidates: {len(built) + 1} rows check out (the last a control)")


def verify():
    """--verify: the four the round kept are factory presets rendering the page's candidates byte for byte, and the two it
    rejected are no presets at all; a fault either way"""
    import gen_presets                           # (the recipe table render_par's PRESETS are made from)
    names = [p["name"] for p in gen_presets.load()]
    for nm, why in NOT_SHIPPED:
        if nm in names:
            sys.exit(f"lofi_candidates: \"{nm}\" is a factory preset, and the round's answer was no: {why}")
        print(f"  {nm}: not shipped - {why}")
    unknown = sorted(set(SHIPPED) - {spec["name"] for spec in CANDIDATES})
    if unknown:                                  # (a name the table dropped or misspelt would otherwise print a clean 4)
        sys.exit(f"lofi_candidates: SHIPPED names no candidate row has: {', '.join(unknown)}")
    for spec in CANDIDATES:
        if spec["name"] not in SHIPPED:
            continue
        if spec["name"] not in names:
            sys.exit(f"lofi_candidates: the round kept \"{spec['name']}\" and no factory preset has that name")
        cand, shipped = candidate(spec), render(["--preset", spec["name"], spec["events"]], spec["name"])
        if not np.array_equal(cand, shipped):
            sys.exit(f"lofi_candidates: \"{spec['name']}\" does not render what the page played: the preset and the "
                     f"candidate differ (peak {np.abs(cand - shipped).max():.6g} on {len(cand)} samples)")
        print(f"  {spec['name']}: the factory preset is the page's candidate, byte for byte "
              f"({len(cand) / 44100:.2f} s, peak {np.abs(cand).max():.3f})")
    print(f"verify: {len(SHIPPED)} of {len(CANDIDATES)} candidates ship and render the page's bytes; "
          f"{len(NOT_SHIPPED)} rejected, no preset")


def dc(x):
    """a render's mean as a fraction of its RMS: the 1-bit depth's DC is what this round is about, and a mean off the
    whole render says it without depending on how much silence the tail adds"""
    return float(np.mean(x)) / max(float(np.sqrt(np.mean(x ** 2))), 1e-12)


def side(built, name):
    """one candidate's own render by the round's name for it, with its spec: for the checks that hold two candidates
    against each other"""
    for r in built:
        if r["spec"]["name"] == name:
            return r["spec"], r["sides"][labels(r["spec"])[1]]
    sys.exit(f"lofi_candidates: no candidate named {name!r} on this page")


def check_onebit(built):
    """every row as check() holds it - both sides sounding, one loudness, peaks at -1 dBFS, each side the render its
    label names, the two sides distinct, and no row's candidate the render of another row's on the same gesture (row 1
    and row 4 share one phrase, so a page that lost the crush would repeat row 1) - then the 1-bit round's own gates:
    the DC of `sq 1bit` against the same row at 12.5 % (the duty `1bit bass` was cut for, and the way this page could
    quietly play a narrow pulse instead), the crush on row 4 really biting, and the round's two inertness notes. Each
    of them fails on a page that would still sound."""
    earlier = []
    for r in built:
        row, spec = r["row"], r["spec"]
        tags = f"onebit: {row['section']} - {row['question']}"
        rp.check_row(row, r["sides"][row["A"]], r["sides"][row["B"]], tags)
        for name in ("A", "B"):                # (either side may be A: that is the round)
            if row[name] not in labels(spec):
                sys.exit(f"lofi_candidates: {tags}: {name} is labelled {row[name]!r}, which is neither side")
            was = sound(spec, row[name])
            if np.corrcoef(row[name.lower()][:len(was)], was)[0, 1] < 0.999:
                sys.exit(f"lofi_candidates: {tags}: {name} is labelled {row[name]!r} but is not that render")
        for name in (row["A"], row["B"]):
            peak = np.abs(r["sides"][name]).max()
            if not peak < 1.0:
                sys.exit(f"lofi_candidates: {tags}: {name} clips in its own render ({peak:.3f})")
        x, y = r["sides"][labels(spec)[0]], r["sides"][labels(spec)[1]]
        corr, depth = differ(x, y)
        if np.array_equal(x, y) or corr > 0.999 or depth < -30.0:
            sys.exit(f"lofi_candidates: {tags}: the candidate is the sound beside it (correlation {corr:+.3f}, "
                     f"{depth:.1f} dB apart)")
        for was_spec, was in earlier:
            if np.array_equal(y, was):
                sys.exit(f"lofi_candidates: {tags}: the candidate renders what {was_spec['name']}'s does on its own "
                         "gesture - the row is a duplicate")
        earlier.append((spec, y))
        rx, ry = np.sqrt(np.mean(x ** 2)), np.sqrt(np.mean(y ** 2))
        bytes_ = " ".join(f"{k.upper()} {spec['bytes'][k]}" for k in PANEL)
        print(f"  {row['section']}: {row['question']} - {spec['near']} against {spec['name']}\n"
              f"    {bytes_}; amp {spec['amp']}\n"
              f"    A mean {np.mean(x):+.5f} rms {rx:.4f} peak {np.abs(x).max():.3f} | "
              f"B mean {np.mean(y):+.5f} rms {ry:.4f} peak {np.abs(y).max():.3f}\n"
              f"    the candidate {corr:+.3f} correlated with its preset, its RMS "
              f"{20 * np.log10(max(ry, 1e-12) / max(rx, 1e-12)):+.1f} dB, their difference {depth:.1f} dB off the "
              f"preset's; matched at {row['gain']:.2f}x, peaks "
              f"{20 * np.log10(max(np.abs(row['a']).max(), np.abs(row['b']).max())):.1f} dBFS")
    hooks(built)

    sq_spec, sq = side(built, "sq 1bit")
    narrow = candidate(sq_spec, ("e3", 0))      # (the same row at 12.5 %: `1bit bass`'s duty, and a page that
    d, dn = dc(sq), dc(narrow)                   # rendered a narrow pulse would land here)
    if abs(dn) < 0.1:
        sys.exit(f"lofi_candidates: the 12.5 % 1-bit reference keeps {dn:+.4f} of its RMS, not the quarter scale a "
                 "narrow 1-bit pulse keeps: the DC hook's reference is not the defect it exists to catch")
    if abs(d) > abs(dn) / 20:
        sys.exit(f"lofi_candidates: `sq 1bit` keeps a DC of {d:+.5f} of its RMS where a 12.5 % 1-bit pulse keeps "
                 f"{dn:+.5f}: the row plays a narrow duty, not the 50 % that makes it DC-free")
    print(f"    sq 1bit's DC is {abs(dn) / max(abs(d), 1e-12):.0f}x under a 12.5 % 1-bit pulse's ({d:+.5f} against "
          f"{dn:+.5f} of RMS) - the 50 % duty is why")
    wide = candidate(sq_spec, ("e1", 0))         # (the same row at 4bit: a 50 % pulse swings exactly ±1, so the
    print(f"    sq 1bit's depth is inert on a 50 % pulse: E1 0 and E1 3 are "    # quantiser has nothing left to round)
          f"{'one render, byte for byte' if np.array_equal(sq, wide) else 'not one render'}, so the row is the "
          f"square's shape, not the quantiser")

    cr_spec, cr = side(built, "crush sq")
    flat = candidate(cr_spec, ("x1", 0))         # (the same bytes with the crush off: 13 samples of hold against 1)
    if np.array_equal(cr, flat):
        sys.exit("lofi_candidates: X1 96 does not change `crush sq`: the crush does not bite on this row, so its name "
                 "is not in the sound - without it the row is row 1's square, which is what the hold-less page would "
                 "play")
    corr, depth = differ(flat, cr)
    c2, d2 = differ(sq, cr)
    print(f"    crush sq: the crush bites - X1 96 against X1 0 {corr:+.3f} correlated, {depth:.1f} dB apart; and the "
          f"row is not row 1 ({c2:+.3f}, {d2:.1f} dB)")

    noise = {n: render(["--preset", "noise perc", "--set", f"e1={n}", NOISE], "noise perc") for n in range(4)}
    if not (np.array_equal(noise[0], noise[1]) and np.array_equal(noise[0], noise[2])):
        sys.exit("lofi_candidates: the noise source renders differently at 4bit, 4b/2 and 8bit: the quantiser is not "
                 "a no-op on a source that is already ±1, so the round's note about it is wrong")
    corr, _ = differ(noise[0], noise[3])
    print("    the noise source at 4bit, 4b/2 and 8bit is one render, byte for byte (the quantiser is a no-op on ±1); "
          f"1bit is not: the LFSR steps on every reload there and only on a wrap inside the hold elsewhere "
          f"({corr:+.3f} against the 4bit render)")

    for r in built:
        if all(r["spec"]["bytes"][k] == v for k, v in REJECTED.items()):
            sys.exit(f"lofi_candidates: {r['spec']['name']}'s bytes are `1bit bass`'s (E1 3 E2 0 E3 0 E4 70), the "
                     "candidate the owner cut as unpleasant: this page asks about other shapes, not that one")
    print("    no row's bytes are the rejected `1bit bass`'s (E1 3, E2 0, E3 0, E4 70)")

    control = rp.control_row(built[0]["row"])    # (page() appends the same row: the gate exercises what it prints)
    print(f"    the control, a fifth row: {control['A']} against itself, bit-identical "
          f"({np.array_equal(control['a'], control['b'])})")
    print(f"onebit: {len(built) + 1} rows check out (the last a control)")


def onebit_played(spec):
    """a row of the 1-bit round as the depth that survives: E1 written ONEBIT_DEPTH over the table's 3, which named
    the `1bit` position this engine no longer has. It is the same sound because the depth was inert there - a 50 %
    pulse had the same samples at 1 bit, 4bit, 4b/2 and 8bit - and it is the only way this row can be rendered now"""
    return candidate(spec, ("e1", ONEBIT_DEPTH))


def verify_onebit():
    """--verify for the 1-bit round: its marks are in, so this is the six's gate with one difference forced on it - the
    depth the page played is gone. The one row the owner kept is a factory preset (`sq 1bit` shipped as `sq 50`) and
    must render the row byte for byte, at the depth that survives; the three he did not keep must be no presets at all.
    A row cannot be held against a preset's own sound the way the six's can: the other three rows' sounds are the depth
    as it was, which no render can produce any more, so the gate on them is their absence by name"""
    import gen_presets                           # (the recipe table render_par's PRESETS are made from)
    names = [p["name"] for p in gen_presets.load()]
    for nm, why in ONEBIT_NOT_SHIPPED:
        if nm in names:
            sys.exit(f"lofi_candidates: \"{nm}\" is a factory preset, and the round's answer was no: {why}")
        print(f"  {nm}: not shipped - {why}")
    unknown = sorted(set(ONEBIT_SHIPPED) - {spec["name"] for spec in ONEBIT_CANDIDATES})
    if unknown:                                  # (a name the table dropped or misspelt would otherwise print nothing)
        sys.exit(f"lofi_candidates: ONEBIT_SHIPPED names no candidate row has: {', '.join(unknown)}")
    for cand_name, shipped in ONEBIT_SHIPPED.items():
        spec = next(s for s in ONEBIT_CANDIDATES if s["name"] == cand_name)
        if shipped not in names:
            sys.exit(f"lofi_candidates: the round kept \"{cand_name}\" and no factory preset named \"{shipped}\" "
                     "carries it")
        played, got = onebit_played(spec), render(["--preset", shipped, spec["events"]], shipped)
        if not np.array_equal(played, got):
            sys.exit(f"lofi_candidates: \"{shipped}\" does not render what \"{cand_name}\" played: the preset and "
                     f"the row differ (peak {np.abs(played - got).max():.6g} on {len(played)} samples)")
        print(f"  {shipped}: the factory preset is \"{cand_name}\"'s row, byte for byte at E1 {ONEBIT_DEPTH} "
              f"({len(got) / 44100:.2f} s, peak {np.abs(got).max():.3f})")
    print(f"verify: {len(ONEBIT_SHIPPED)} of {len(ONEBIT_CANDIDATES)} candidates ship and render the row's bytes; "
          f"{len(ONEBIT_NOT_SHIPPED)} not kept, no preset")


# the two pages this tool holds, each with its own table, prose, page and gate: `six` is the round whose marks are in
# (its four presets ship, and its --verify holds them to the page's bytes), `onebit` is the owner's second page, whose
# marks are in too (its one keep ships as `sq 50`) but whose bytes name a depth that is gone, so only its --verify runs.
SETS = {
    "six": {"candidates": CANDIDATES, "out": OUT / "candidates", "store": "ppl-draft:lofi-candidates:v2",
            "title": TITLE, "eyebrow": EYEBROW, "lede": LEDE, "rng": "lofi-candidates",
            "check": check, "verify": verify,
            # its `1bit bass` row is a depth this engine no longer has (2026-11-21: E1's four positions end at `step`,
            # so that row's `e1` 3 renders STEP), and its marks are in, so the page is kept as it was played and not
            # rebuilt; --verify still runs, because its four keeps ship and are held to their bytes
            "closed": "this round's `1bit bass` row is the depth the owner dropped (2026-11-21, record 42's "
                      "addendum): its `e1` 3 is `step` now. The page in build/lofi/candidates is the round as it was "
                      "played; it is not rebuilt and its --check does not run. Its --verify does: four of its six "
                      "ship, byte for byte"},
    "onebit": {"candidates": ONEBIT_CANDIDATES, "out": OUT / "1bit", "store": "ppl-draft:lofi-1bit:v2",
               "title": ONEBIT_TITLE, "eyebrow": ONEBIT_EYEBROW, "lede": ONEBIT_LEDE, "rng": "lofi-1bit",
               "check": check_onebit, "verify": verify_onebit,
               # its bytes are the five-position list's, which the owner removed (2026-11-21): a rebuild would render
               # STEP under every row's name, so a page and a --check are refused rather than answer a question that is
               # gone. --verify is not: the marks are in, and it renders the one kept row at the depth that survives
               "closed": "the owner dropped the `1bit` depth (2026-11-21, record 42's addendum): this round's bytes are "
                         "the five-position list's and would render STEP now. The page in build/lofi/1bit is the round "
                         "as it was played; it is not rebuilt and its --check does not run. Its --verify does: the "
                         "marks are in, and the one keep ships as `sq 50`"},
}


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description="lofi's candidates beside the presets they stand nearest, blind pairs")
    ap.add_argument("--round", choices=sorted(SETS), default="six",
                    help="which page: six (the engine's unused corners, marked) or onebit (four shapes for its depth)")
    ap.add_argument("--check", action="store_true", help="verify the rows, write no page")
    ap.add_argument("--verify", action="store_true", help="the page's verdict against tools/presets/lofi.py")
    args = ap.parse_args(argv)
    S = SETS[args.round]
    if S.get("closed") and not args.verify:      # (a closed round's page and --check render rows it cannot: see SETS)
        sys.exit(f"lofi_candidates: --round {args.round} is closed to a rebuild: {S['closed']}")
    OUT.mkdir(parents=True, exist_ok=True)
    if args.check or args.verify:
        fresh()
    if args.verify:
        S["verify"]()
        return
    built = build(S["candidates"])
    if args.check:
        S["check"](built)
        return
    rp.page({"out": S["out"], "store": S["store"], "title": S["title"], "eyebrow": S["eyebrow"],
             "lede": S["lede"], "rows": [r["row"] for r in built], "rng": S["rng"]})


if __name__ == "__main__":
    main(sys.argv[1:])
