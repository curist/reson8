# SPDX-License-Identifier: MPL-2.0
"""Their LOFI against ours, patch for patch: one page, five pairs, Felucca-Engines' LOFI factory patches against the
five `lofi` presets that ship them (tools/presets/lofi.py), on each patch's own gesture.

    faithful  their engine against our `lofi` engine as the firmware plays it. A `keep` here says the sound that was
              kept is the sound the FM-1 plays: the landing shipped their five factory patches as these presets, so
              each row is our voice around our engine with that patch's values, beside their engine playing the patch
              itself.

Our side is tools/render_par.sh's `--preset` - the real voice path, the preset's own bytes, nothing set by hand. The
page the spike wrote rendered our `lofi/float` rung instead; with the engine the rung is what was heard, and the
preset is what a player hears (the section's second page retired with the section-as-mode option, design §9). One
choice is the page's: no `--key-pan`. The rung's voice carried the section's X3 as the hybrid's per-key pan and the
presets are centred, so the page compares the sounds a player will hear rather than the capture's voice;
tools/lofi_ref.py --check is where that pan comes back, because there the rung's own render is what is compared.

Their side is their fixed-point engine (build/felucca/fe_render, tools/fe_render.c with their sources included by
path), their patch's TONE byte on E7 and their vibrato and arpeggio off (the gestures here carry the motion). Both
sides are dry and summed to mono at 44.1 kHz, at one loudness a pair, A and B in a random order (key.json - not to be
opened before the marks are in), one A = B control a page. Nothing is ported: their sources are included by path,
outside this tree, and their FX sends are not rendered.

The pair, the WAVs and the page are tools/round_page.py's, as every listening round's are.

Renders go to build/chip/faithful/{listen/NN-A.wav, listen/NN-B.wav, index.html, key.json}.
    tools/chip_ladder.sh [--page faithful] [--check]
    uv run --no-project --with numpy python tools/chip_ladder.py [--page faithful] [--check]
    --page faithful is the one page and the default (it names build/chip/faithful, its store and its seed)
    --check  verifies every row and exits non-zero on a fault (no page is written); it makes our renderer current once
             through tools/render_par.sh and renders through build/host/render_par after that, so only theirs has to
             exist beforehand

`--check`'s hooks are three negative controls, each a way this page could quietly measure nothing. Every row's preset
is a factory preset of lofi's engine, and carries the row's TONE byte in E4 (a name of another engine's would leave
our engine out of the pair while the row still sounded; a preset whose tone had drifted from the row's byte would
compare a patch at a tone the row does not play). E4 reaches lofi's engine: the row's render at tone 0 differs from
the row's, so the presets' TONE one-pole is in the sound rather than a byte nothing reads. And the five presets are
five sounds: each rendered on the first row's events and held against the first's, because the rows' own events
differ anyway and would pass that without saying anything.

Four limits, said on the page as well. Our side is our voice: the patch's values in our engine - our envelopes at
their times, our filter, and on STEP the engine's own STEP, their staircase and divider (design §6), so that row pairs
two implementations of one model rather than two shapes. Neither side has motion, their vibrato and arpeggio switched
off and our LFO off. Their FX sends (chorus, delay, reverb) are not rendered, so their side is drier and tamer than in
Felucca. And the page says nothing about cost - that is measured separately.
"""
import json, re, subprocess, sys, tempfile
from pathlib import Path
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import round_page as rp  # noqa: E402  (the pair, the WAVs, the key and the page every listening round shares)

R = Path(__file__).resolve().parents[1]
OUT = R / "build/chip"
FE = R / "build/felucca/fe_render"          # tools/fe_render.c, built with their sources by path
RENDER = R / "tools/render_par.sh"          # this tree's voice path, dry (it regenerates build/gen/presets.h and
                                            # rebuilds build/host/render_par before every render: ~1.2 s a render)
PAR = R / "build/host/render_par"           # what RENDER leaves built: --check's renderer once fresh() has run
CURRENT = False                             # (PAR then holds this tree's sources: fresh() sets it)
GEN = R / "tools/gen_presets.py"            # the recipe table the renderer's PRESETS are made from
TONE = 3                                    # the knob carrying their TONE: E4 (tools/presets/lib.py KNOBS["lofi"]
                                            # is chip wave duty tone)

# their VIB (E5) and ARP (E6) off on every row: motion is ours either way, and the gestures below carry the
# arpeggios in their notes
THEIR_OFF = ["--param", "5=0", "--param", "6=0"]

# their five LOFI factory patches (src/eng_lofi.c LOFI_PRESETS): their preset index and name, their TONE byte (E7)
# which rides on both sides, the gesture, the events, and `factory`: the landing's preset that carries this patch
# (tools/presets/lofi.py, which is where those bytes now live) - our side of the row.
#
# STEP LEAD's note is the one row whose pair is a model against itself: our `step lead` is the engine's STEP, their
# staircase, frame clock and divider (design §6), so the difference marked there is the implementation's, not the
# shape's.
PATCHES = [
    {"preset": 0, "label": "PULSE LD", "factory": "pulse ld", "tone": 127, "gesture": "a 4-bit lead line",
     "events": "0:60:100:600 700:63:100:600 1400:67:100:600 2100:72:100:900"},
    {"preset": 1, "label": "WAVE BASS", "factory": "wave bass", "tone": 90,
     "gesture": "a half-rate triangle bass riff",
     "events": "0:36:100:400 450:36:100:400 900:43:100:400 1400:36:100:800"},
    {"preset": 2, "label": "ARP 8BIT", "factory": "arp 8bit", "tone": 110, "gesture": "an 8-bit arpeggio",
     "events": "0:60:100:105 125:64:100:105 250:67:100:105 375:72:100:105 500:60:100:105 625:64:100:105 "
               "750:67:100:105 875:72:100:105 1000:60:100:105 1125:64:100:105 1250:67:100:105 1375:72:100:105"},
    {"preset": 3, "label": "WAVE LEAD", "factory": "wave lead", "tone": 110, "gesture": "a wave-RAM lead",
     "events": "0:67:100:900 1000:65:100:900 2000:64:100:1200"},
    {"preset": 4, "label": "STEP LEAD", "factory": "step lead", "tone": 127, "gesture": "one sustained note",
     "events": "0:60:100:2000",
     "note": "our STEP is the engine's own, their staircase in our voice, so the pair is one model in two "
             "implementations"},
]

LEDE = ("<b>Five pairs</b> — Felucca-Engines' LOFI, all five of its factory patches, each against our <b>lofi</b> "
        "engine as the firmware plays it: the factory preset that ships that patch (`pulse ld`, `wave bass`, "
        "`arp 8bit`, `wave lead`, `step lead`), so what you mark is what the FM-1 plays. A and B are in a random order "
        "(one row is a control you won't be told about). Switch between A and B while it plays; the position carries "
        "over. Mark every row, press <b>Show my marks</b> and paste the line into the chat. Reveal only after that."
        "<br><br>This page asks <b>is it their sound?</b> — their engine against ours, patch for patch. Four limits, "
        "so nothing is over-read. Our side is <b>our voice</b>: the patch's values in our engine — our envelopes at "
        "their times, our filter, and on STEP the engine's own STEP, their staircase and divider, so that row pairs "
        "two implementations of one model rather than two shapes. Neither side has <b>motion</b>: their vibrato and "
        "arpeggio are switched off and our LFO is off (the arpeggios here are in the notes). Their <b>FX sends</b> "
        "(chorus, delay, reverb) are not rendered, so their side is drier and tamer than in Felucca. And <b>the page "
        "says nothing about cost</b>: that is measured separately.")

TITLE = ("Is it their sound?", "RESON-8 · Felucca-Engines' LOFI against our lofi")
PAGE = "faithful"                            # the one page (--page's only choice, and its default); the section's
                                            # retired with the section-as-mode option


def theirs(spec):
    """Felucca-Engines' own engine on the row's patch, VIB and ARP off and TONE at the row's byte; returns the audio,
    the patch's name and its eight bytes, as fe_render printed them"""
    with tempfile.NamedTemporaryFile(suffix=".wav", dir=OUT, delete=False) as f:
        path = Path(f.name)
    try:
        r = subprocess.run([str(FE), "--engine", "LOFI", "--preset", str(spec["preset"]), *THEIR_OFF,
                            "--param", f"7={spec['tone']}", "--out", str(path), spec["events"]],
                           capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"chip_ladder: LOFI {spec['preset']}: {r.stderr.strip()}")
        m = re.match(r'^\S+ "([^"]+)" \d+ params ((?:-?\d+ ){7}-?\d+)', r.stdout)   # (the line it played, as printed)
        if not m:
            sys.exit(f"chip_ladder: LOFI {spec['preset']}: fe_render said {r.stdout.strip()!r}")
        return rp.rd_float_wav(path), m.group(1), [int(v) for v in m.group(2).split()]
    finally:
        path.unlink(missing_ok=True)


def fresh():
    """--check's renderer: tools/render_par.sh regenerates build/gen/presets.h and recompiles the voice path on every
    call (~1.2 s of a --check run's ~24 s, spent over ~20 renders), and one call leaves build/host/render_par as that
    path built from this tree's sources - so --check makes it current here, once, and renders through the binary
    afterwards. Keeping it current is the one thing a direct call cannot do, so this call is not optional; page()
    keeps the wrapper per render instead, where a stale binary must never reach the page"""
    global CURRENT
    with tempfile.NamedTemporaryFile(suffix=".f32", dir=OUT) as f:
        r = subprocess.run([str(RENDER), f.name, "--preset", PATCHES[0]["factory"], "0:60:100:100"],
                           capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"chip_ladder: render_par: {r.stderr.strip()}")
    CURRENT = True


def ours(factory, events, sets=()):
    """our side of a pair: one of our `lofi` presets through the voice path, the real one with the preset's own bytes
    (`sets` is for hooks()'s one knob; the page plays the preset as it ships), through build/host/render_par once
    fresh() has made it current and through tools/render_par.sh until then"""
    with tempfile.NamedTemporaryFile(suffix=".f32", dir=OUT) as f:
        r = subprocess.run([str(PAR if CURRENT else RENDER), f.name, "--preset", factory, *sets, events],
                           capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"chip_ladder: render_par {factory}: {r.stderr.strip()}")
        return np.fromfile(f.name, dtype="<f4").astype(float)


def labels(spec):
    """the row's two sides as the page's key names them: their patch, and our preset by the name the FM-1 shows"""
    return f"LOFI {spec['label']}", f"our lofi {spec['factory']}"


def question(spec):
    """the row as the page asks it; the one row whose pair is a model against itself says why in its own name"""
    q = f"{spec['gesture']} — LOFI {spec['label']} against our {spec['factory']}"
    return f"{q}; {spec['note']}" if "note" in spec else q


def sound(spec, label):
    """the render a side's label names, rebuilt from the row's own preset and events: one place decides what each
    label plays, so the page's audio and its key cannot drift apart (check() rebuilds both sides through this and
    holds the page's WAVs to it)"""
    return theirs(spec)[0] if label == labels(spec)[0] else ours(spec["factory"], spec["events"])


def presets():
    """the factory presets as the recipes make them (tools/gen_presets.py --json), by the name the FM-1 shows; their
    recipe word for lofi's engine is EG_LOFI's (tools/presets/lib.py ENGINES is synth.h's EG_* list)"""
    r = subprocess.run([sys.executable, str(GEN), "--json"], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"chip_ladder: gen_presets --json: {r.stderr.strip()}")
    return {p["name"]: p for p in json.loads(r.stdout)}


def hooks(heard):
    """The three ways this page could quietly measure nothing, gated once, on (the row's spec, our side's audio):
    every row's preset exists, is lofi's and holds the row's TONE byte; E4 reaches lofi's engine; and the five presets
    are five sounds. A run that lost any of them would still write five pairs and they would say nothing about our
    engine."""
    made = presets()
    for spec, _ in heard:
        p = made.get(spec["factory"])
        if p is None or p["engine"] != "lofi":
            sys.exit(f"chip_ladder: {spec['label']}: our side is preset {spec['factory']!r}, which is "
                     f"{(p or {}).get('engine', 'nothing')!r}, not lofi's (EG_LOFI)")
        if p["knobs"][TONE] != spec["tone"]:
            sys.exit(f"chip_ladder: {spec['label']}: our preset {spec['factory']!r} is at tone {p['knobs'][TONE]}, but "
                     f"the row plays their patch at TONE {spec['tone']}: our side has drifted from the bytes compared")
    for spec, was in heard:
        if np.array_equal(was, ours(spec["factory"], spec["events"], ["--set", "e4=0"])):
            sys.exit(f"chip_ladder: {spec['label']}: E4 does not reach lofi's engine, so the preset's TONE is not in "
                     "the sound")
    first, first_events = heard[0][0]["factory"], heard[0][0]["events"]
    one = ours(first, first_events)
    for spec, _ in heard[1:]:
        if np.array_equal(ours(spec["factory"], first_events), one):
            sys.exit(f"chip_ladder: {spec['label']}: {spec['factory']} renders as {first}: the five rows "
                     "are one sound, not five")


def pair_row(spec, sides):
    """one row as the listener hears it (round_page.pair) from {label: its render}, and the two sides it was built
    from - check() holds the page's WAVs to those"""
    la, lb = labels(spec)
    a, b, gain = rp.pair(sides[la], sides[lb])
    return {"row": {"section": f"LOFI {spec['label']}", "question": question(spec), "A": la, "B": lb,
                    "a": a, "b": b, "gain": gain},
            "sides": sides, "spec": spec}


def check(built, name):
    """the page's hooks, then every row: both sides sounding, one loudness, peaks at -1 dBFS, each side's audio the
    sound its label names, and their three parameters as fe_render printed them"""
    heard = []
    for r in built:
        row, spec = r["row"], r["spec"]
        tags = f"{name}: {row['question']}"
        rp.check_row(row, r["sides"][row["A"]], r["sides"][row["B"]], tags)
        was = {}
        for side in ("A", "B"):                  # (either side may be A: that is the round)
            if row[side] not in labels(spec):
                sys.exit(f"chip_ladder: {tags}: {side} is labelled {row[side]!r}, which is neither side")
            was[side] = sound(spec, row[side])
            if np.corrcoef(row[side.lower()][:len(was[side])], was[side])[0, 1] < 0.999:
                sys.exit(f"chip_ladder: {tags}: {side} is labelled {row[side]!r} but is not that render")
        heard.append((spec, was["A"] if row["A"] == labels(spec)[1] else was["B"]))
    hooks(heard)
    for r, (spec, _) in zip(built, heard):
        row = r["row"]
        _, seen, par = theirs(spec)
        if seen != spec["label"]:
            sys.exit(f"chip_ladder: {name}: {row['question']}: LOFI preset {spec['preset']} is \"{seen}\", not "
                     f"\"{spec['label']}\"")
        if par[5:8] != [0, 0, spec["tone"]]:
            sys.exit(f"chip_ladder: {name}: {row['question']}: fe_render played VIB {par[5]} ARP {par[6]} "
                     f"TONE {par[7]}")
        print(f"  {row['section']}: {row['question']}\n"
              f"    their {seen}: VIB {par[5]} ARP {par[6]} TONE {par[7]}; our {spec['factory']}, as it ships\n"
              f"    {len(r['sides'][row['A']]) / 44100:.2f} s vs {len(r['sides'][row['B']]) / 44100:.2f} s, "
              f"matched at {row['gain']:.2f}x, "
              f"peaks {20 * np.log10(max(np.abs(row['a']).max(), np.abs(row['b']).max())):.1f} dBFS")
    rp.control_row(built[0]["row"])            # (page() builds the same row: the gate exercises what it prints)
    print(f"{name}: {len(built) + 1} rows check out (the last a control)")


def page(args):
    if args.check:
        fresh()                                 # (one build, then the binary: see fresh())
    built = []
    for p in PATCHES:
        spec = dict(p)
        la, lb = labels(spec)
        built.append(pair_row(spec, {la: theirs(spec)[0], lb: ours(spec["factory"], spec["events"])}))
    if args.check:
        check(built, args.page)
        return
    rp.page({"out": OUT / args.page, "store": f"ppl-draft:chip-{args.page}:v2", "title": TITLE[0],
             "eyebrow": TITLE[1], "lede": LEDE, "rows": [r["row"] for r in built], "rng": f"chip-{args.page}"})


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description="Their LOFI against our lofi presets, blind pairs: their five patches")
    ap.add_argument("--page", default=PAGE, choices=[PAGE],
                    help=f"the page to write, {PAGE} (the only one): it names build/chip/<page>, its store and its "
                         "seed")
    ap.add_argument("--check", action="store_true", help="verify the rows, write no page")
    args = ap.parse_args(argv)
    for f in (FE, RENDER):
        if not f.exists():
            sys.exit(f"chip_ladder: {f} is missing (tools/chip_ladder.sh builds theirs; render_par.sh builds ours)")
    OUT.mkdir(parents=True, exist_ok=True)
    page(args)


if __name__ == "__main__":
    main(sys.argv[1:])
