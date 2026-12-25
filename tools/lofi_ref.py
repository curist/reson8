#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The landing's fidelity reference, and the gate that reads it (spec
docs/superpowers/specs/2026-11-21-lofi-engine-landing-design.md). tools/chip_ladder.py's `faithful` page played their
five LOFI factory patches against our `lofi/float` rung inside the default hybrid voice; this captured that page's our
side as the sound the landing had to keep, and checks the landing against it.

The rows are the ladder's PATCHES, played as its spec_of()/rung() played them: our voice, their patch's envelope
times, the section's four X bytes and their TONE on E4, then the row's events - no value is chosen here.

The capture is closed, with the rung it rendered: `--capture` rendered each row twice through `--spike lofi/float`
(tools/render_par.sh, which rebuilds build/host/render_par and regenerates build/gen/presets.h) and wrote each
render's SHA-256 to tests/host/lofi_ref.json, and the rung went with the landing (record 42). So a capture says so and
writes nothing rather than failing inside render_par on a rung that no longer exists - tests/host/lofi_ref.json is the
evidence that capture made, and it carries its own `about` line and the compiler's `--version` line beside the hashes
(the hashes are that compiler's output: a different or upgraded `cc` shifts all five at once, which without the line
would read as the kernel's regression).

The reference was re-baselined once (2026-11-29, the track bus, landing 2a): the level's product moved from each voice's
gain to the bus, a reassociation of the same computation, so the four matching rows re-rendered through their factory
presets -- the largest sample difference against the build before it was 5.36e-7, -125.4 dBFS from full scale (PULSE
LD), the settled stretches -141 dBFS. The `about` line in the JSON carries that; STEP's hash is still the rung's.

`--check` is the gate that evidence is for: every row rendered through the landing's factory preset, as the engine
itself rather than through a rung, and hashed against it.

  uv run --no-project --with numpy python tools/lofi_ref.py --check
"""
import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
from pathlib import Path

R = Path(__file__).resolve().parents[1]
REF = R / "tests/host/lofi_ref.json"
RENDER = R / "tools/render_par.sh"          # (it rebuilds build/host/render_par and regenerates build/gen/presets.h)

# their five LOFI factory patches as the ladder reads them: the preset index into their LOFI_PRESETS (src/eng_lofi.c),
# the name, their TONE byte (E7, carried on E4), their envelope bytes (ATK DEC SUS REL), the events, the four X bytes
# the capture's rung carried, and `factory`: the landing's preset that carries this patch (tools/presets/lofi.py, which
# is where those bytes now live), the one thing --check renders. Copied from tools/chip_ladder.py's PATCHES; its
# gesture and note fields are its page's, not a render's, and stay there. The TONE and envelope bytes are the closed
# capture's record - --check renders the preset alone.
PATCHES = [
    {"preset": 0, "label": "PULSE LD", "factory": "pulse ld", "tone": 127, "env": (0, 60, 90, 30),
     "events": "0:60:100:600 700:63:100:600 1400:67:100:600 2100:72:100:900", "x": (16, 0, 32, 0)},
    {"preset": 1, "label": "WAVE BASS", "factory": "wave bass", "tone": 90, "env": (0, 50, 70, 20),
     "events": "0:36:100:400 450:36:100:400 900:43:100:400 1400:36:100:800", "x": (17, 1, 0, 0)},
    {"preset": 2, "label": "ARP 8BIT", "factory": "arp 8bit", "tone": 110, "env": (0, 60, 80, 40),
     "events": "0:60:100:105 125:64:100:105 250:67:100:105 375:72:100:105 500:60:100:105 625:64:100:105 "
               "750:67:100:105 875:72:100:105 1000:60:100:105 1125:64:100:105 1250:67:100:105 1375:72:100:105",
     "x": (18, 0, 96, 0)},
    {"preset": 3, "label": "WAVE LEAD", "factory": "wave lead", "tone": 110, "env": (0, 70, 90, 30),
     "events": "0:67:100:900 1000:65:100:900 2000:64:100:1200", "x": (0, 4, 92, 0)},
    {"preset": 4, "label": "STEP LEAD", "factory": "step lead", "tone": 127, "env": (0, 64, 127, 55),
     "events": "0:60:100:2000", "x": (16, 0, 40, 0)},
]
# the one row `--check` expects to differ: STEP is the mode the ladder's page stood in for, and the landing ships it as
# their own model (design §6), so the row captured through `lofi/float`'s ADSR is not the sound the preset makes - the
# STEP round is that row's gate instead (design §11 item 8). Any other row differing is a fault, never accepted.
EXEMPT = "STEP LEAD"


def render(p, args):
    """one render of row p through tools/render_par.sh, as the file's own bytes (mono float32 at 44.1 kHz)"""
    out = R / "build"
    out.mkdir(exist_ok=True)
    with tempfile.NamedTemporaryFile(suffix=".f32", dir=out) as f:
        r = subprocess.run([str(RENDER), f.name] + args, capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f"lofi_ref: render_par {p['label']}: {r.stderr.strip()}")
        return Path(f.name).read_bytes()


def capture():
    """closed, with the rung it rendered (lofi/float): the reference it wrote is evidence, and re-rendering it over the
    tree it judges would erase that - so a capture says why it cannot run rather than failing inside render_par on a
    rung that no longer exists"""
    sys.exit("lofi_ref: --capture is closed: it rendered the five rows through the spike's `lofi/float` rung, which "
             "went with the lofi engine. tests/host/lofi_ref.json is the evidence it wrote, and --check is what reads "
             "it (rerendering it over the tree it judges would erase it).")


def check():
    """the landing's gate: each row rendered through its factory preset - the engine itself, no rung - and its hash
    against the captured one. Four must be identical; EXEMPT is the row allowed to differ, and any other difference (a
    fifth match among them: a STEP render that did not move) is a fault in the preset's bytes or in the engine.

    The pan comes with the row. The ladder's page carried the section's four bytes on our voice's X page, and X3 there
    is also the hybrid's width - its key pan - so every note of a captured render is panned by hyb_key_pan(note, x3)
    (the mono sum takes 1 - cos(pan * pi / 4) of it: symmetric about note 60, quadratic in the distance from it, up to
    0.5 % at two octaves). A preset cannot say that: its pan is the track's, and TP_PAN is not a preset's byte. So
    --key-pan replays it (tools/render_par.c, synth.c's pan site) and what is compared is the engine's sound; without
    it the four would miss by that pan alone - WAVE BASS, whose x3 is 0, is the row that matches without it."""
    if not REF.exists():
        sys.exit(f"lofi_ref: no reference ({REF.relative_to(R)}): the capture that wrote it is closed (its rung went "
                 "with the landing), so --check has nothing to read")
    doc = json.loads(REF.read_text())
    patch = {p["label"]: p for p in PATCHES}
    same, differ = 0, []
    for row in doc["rows"]:
        p = patch.get(row["label"])
        if p is None:
            sys.exit(f"lofi_ref: {row['label']}: the reference has a row PATCHES does not")
        now = hashlib.sha256(render(p, ["--preset", p["factory"], "--key-pan", str(p["x"][2]),
                                        row["events"]])).hexdigest()
        if now == row["sha256"]:
            same += 1
        else:
            differ.append((row["label"], row["sha256"], now))
    for label, want, now in differ:
        print(f"lofi_ref: {label}: {want} captured, {now} through "
              f"{patch[label]['factory']}{' (STEP, on purpose)' if label == EXEMPT else ''}")
    if len(differ) == 1 and differ[0][0] == EXEMPT:
        print(f"lofi_ref: {same} of {len(doc['rows'])} identical, {EXEMPT.lower()} differs (STEP)")
        return 0
    sys.exit(f"lofi_ref: the presets are not the sounds that were heard: {same} of {len(doc['rows'])} identical, and "
             f"the only row allowed to differ is {EXEMPT.lower()}")


def main(argv):
    ap = argparse.ArgumentParser(description="The five staircase rows, hashed: the landing's fidelity reference")
    ap.add_argument("--capture", action="store_true",
                    help="closed (it rendered a rung that went with the landing): says so and writes nothing")
    ap.add_argument("--check", action="store_true",
                    help="render each row through its factory preset and compare with the captured hash")
    args = ap.parse_args(argv)
    if args.capture and args.check:
        ap.error("--capture and --check are different runs: one wrote the reference, the other reads it")
    if not args.capture and not args.check:
        ap.error("nothing to do: --capture or --check")
    if args.check:
        return check()
    capture()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
