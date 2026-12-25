# SPDX-License-Identifier: MPL-2.0
"""The landed engines sound exactly as the rungs the owner marked (docs/superpowers/plans/2026-11-17-pm-pulse-landing.md
Task 4; spec docs/superpowers/specs/2026-11-17-pm-pulse-landing-design.md §8). Each of the seventeen factory presets on PM
and the pulse is rendered twice through tools/render_par.c, which plays track 2's dry voice through the real voice
path:

  A  the preset itself, on its engine (EG_PM, EG_PULSE), at the patch's own octave (oct=2: a bass role's -2 is the
     preset's, not the patch's);
  B  the spike hook playing the frozen patch: the hybrid's defaults (sound_default(EG_HYBRID)) plus the bytes below,
     on the rung that ships (pulse/naive; PM's is pm/int-dcsel since the owner's blind pair of 2026-11-18 told it
     from pm/int on no row: the DC blocker only at ratios 0.5 and 1), as the bake-off rendered it (round 1,
     docs/reson8/30-engine-spikes-round-1.md). E2 there is the spike's 0..127 knob, (int)(e2/127 * 7.999) into the
     eight ratios, where the engine's is the list index.

and the two float32 files must be equal byte for byte. FROZEN is the round's record: a row that differs is fixed in the
recipe (tools/presets/pm.py, pulse.py) or in the engine, never here.
  uv run --no-project python tests/host/engines_match.py      (tests/host/engines_match.sh)"""
import json
import os
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

FROZEN = {
    # the keys presets' release lengthened, 60 -> 104 (~1.9 s): e-piano and dusty keys, a retune of
    # their round-1 patches -- the of-chords comparison showed the short tail made chords dry
    "e-piano": ("pm/int-dcsel", {"e1": 64, "e2": 24, "e3": 73, "e4": 82, "x1": 45, "a": 0, "d": 105, "s": 35, "r": 104}),
    "pm pluck": ("pm/int-dcsel", {"e1": 74, "e2": 56, "e4": 61, "x1": 38, "a": 0, "d": 80, "s": 10, "r": 60}),
    "e-bass": ("pm/int-dcsel", {"e1": 64, "e2": 8, "e3": 127, "vmode": 1, "a": 0, "d": 70, "s": 90, "r": 40, "cut": 100, "fenv": 70, "fa": 0, "fd": 50, "fs": 40}),
    "bell": ("pm/int-dcsel", {"e1": 84, "e2": 71, "e4": 104, "x1": 0, "a": 0, "d": 100, "s": 60, "r": 80}),
    "pm pad": ("pm/int-dcsel", {"e1": 38, "e2": 40, "e4": 0, "x1": 127, "a": 80, "d": 80, "s": 127, "r": 90, "cut": 90}),
    "pm lead": ("pm/int-dcsel", {"e1": 89, "e2": 40, "e3": 122, "vmode": 1, "ftype": 2, "cut": 100, "res": 40, "ltype": 2, "lamt": 72, "lx": 60, "ldest": 64, "lx2": 1}),
    "pm brass": ("pm/int-dcsel", {"e1": 64, "e2": 24, "e3": 127, "a": 20, "d": 70, "s": 100, "r": 50, "cut": 90, "fenv": 90, "fa": 40, "fd": 70, "fs": 60}),
    "mallet": ("pm/int-dcsel", {"e1": 80, "e2": 87, "e3": 0, "e4": 39, "x1": 0, "a": 0, "d": 95, "s": 0, "r": 80}),
    "clav": ("pm/int-dcsel", {"e1": 85, "e2": 24, "e3": 110, "e4": 55, "x1": 55, "a": 0, "d": 70, "s": 30, "r": 30, "ftype": 3, "cut": 30, "volume": 127}),
    # organ's fade and shape set, 0 and unset (a saw) before: the vibrato is there from the note, as a rotor's
    "organ": ("pm/int-dcsel", {"e1": 40, "e2": 56, "e3": 20, "e4": 0, "x1": 127, "a": 5, "d": 64, "s": 127, "r": 30, "ltype": 2, "lamt": 70, "lx": 64, "lx2": 0, "ldest": 64, "lspeed": 90}),
    "digital": ("pm/int-dcsel", {"e1": 100, "e2": 24, "e3": 127, "e4": 72, "x1": 60, "a": 0, "d": 70, "s": 60, "r": 40}),
    "dusty keys": ("pm/int-dcsel", {"e1": 64, "e2": 24, "e3": 73, "e4": 82, "x1": 45, "a": 0, "d": 105, "s": 35, "r": 104, "ctype": 6, "camt": 70, "ctone": 60, "cmix": 100}),
    "pulse bass": ("pulse/naive", {"e1": 0, "vmode": 1, "ftype": 0, "cut": 80, "res": 20, "fenv": 90, "fa": 0, "fd": 50, "fs": 40, "a": 0, "d": 70, "s": 100, "r": 40}),
    "pulse lead": ("pulse/naive", {"e1": 56, "ftype": 2, "cut": 100, "res": 50, "ltype": 2, "lamt": 72, "lx": 60, "ldest": 64}),
    "pulse brass": ("pulse/naive", {"e1": 14, "cut": 85, "fenv": 100, "fa": 30, "fd": 60, "fs": 70, "a": 10, "d": 60, "s": 100, "r": 40}),
    "pulse pluck": ("pulse/naive", {"e1": 42, "ftype": 0, "cut": 50, "res": 50, "fenv": 110, "fa": 0, "fd": 45, "fs": 0, "a": 0, "d": 60, "s": 40, "r": 40}),
    "reed": ("pulse/naive", {"e1": 0, "ftype": 2, "cut": 70, "a": 30, "d": 64, "s": 120, "r": 50, "ltype": 2, "lamt": 70, "lx": 60, "ldest": 64, "lx2": 1}),
}

# (pulse pad, round 1's seventh pulse patch, was cut on 2026-11-18: the bake-off's hook had scaled its PWM by the
# hybrid's E1 range to 2/127, so the sound marked was a steady pulse, and its real PWM at the patch's own depth was not
# one the owner would keep. A pad is left to a better-suited engine.)

# the pad engine's own presets (the pulse pad's spec §7, chosen by): they use the
# knobs round 1's spike never had (E2..E4, the X page), so no frozen patch can render them; dsp_hash fingerprints them
PAD = ("wide pad", "supersaw", "pulse stab", "metal ring")
# the bass articulation spike's two (docs/reson8/45): drafts on the pulse, chosen
# by ear against the presets nearest them; no round-1 patch to render them against, so dsp_hash fingerprints them
BASS = ("rubber", "squelch")
# the strings and the one-key chords (tools/presets/strings.py, chord.py): the pad's knobs again, dsp_hash's to pin
SECTION = ("ensemble", "string box", "rave chord", "organ chord", "deep chord", "glow chord")

# four registers, a chord, an overlap that retriggers a mono voice
PHRASE = ("0:48:100:500 600:60:80:500 1200:72:120:500 1800:96:100:500 2400:48:100:1200 2400:60:100:1200 "
          "2400:64:100:1200 2400:67:100:1200 3800:40:100:400 4000:43:100:400")


def main():
    fails = 0
    if len(FROZEN) != 17:
        print(f"engines_match: FROZEN has {len(FROZEN)} rows, 17 wanted")
        return 1
    py = os.environ.get("PYTHON", "python3")
    presets = json.loads(subprocess.check_output([py, "tools/gen_presets.py", "--json"], cwd=ROOT))
    names = {p["name"] for p in presets}
    for name in FROZEN:
        if name not in names:
            print(f"  FAIL {name}: not a factory preset")
            fails += 1
    for name in PAD + BASS:
        if name not in names:
            print(f"  FAIL {name}: not a factory preset")
            fails += 1
    for p in presets:                            # (and the other way: no PM or pulse preset without its frozen patch)
        if p["engine"] in ("pm", "pulse") and p["name"] not in FROZEN and p["name"] not in PAD + BASS + SECTION:
            print(f"  FAIL {p['name']}: a {p['engine']} preset with no frozen patch here")
            fails += 1
    # build render_par once (render_par.sh builds it and needs arguments: an unknown --preset exits 2, after building)
    subprocess.run(["sh", "tools/render_par.sh"], cwd=ROOT, capture_output=True)
    exe = os.path.join(ROOT, "build", "host", "render_par")
    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build", "host")) as tmp:
        for name, (rung, frozen) in FROZEN.items():
            a, b = os.path.join(tmp, "a.f32"), os.path.join(tmp, "b.f32")
            ra = subprocess.run([exe, a, "--preset", name, "--set", "oct=2", PHRASE], capture_output=True, text=True)
            sets = [w for k, v in frozen.items() for w in ("--set", f"{k}={v}")]
            rb = subprocess.run([exe, b, "--spike", rung, *sets, PHRASE], capture_output=True, text=True)
            if ra.returncode or rb.returncode:
                print(f"  FAIL {name}: render failed: {(ra.stderr or rb.stderr).strip()}")
                fails += 1
                continue
            da, db = open(a, "rb").read(), open(b, "rb").read()
            same = da == db and len(da) > 0
            if not same:
                import struct
                n = min(len(da), len(db)) // 4
                fa = struct.unpack(f"{n}f", da[:n * 4])
                fb = struct.unpack(f"{n}f", db[:n * 4])
                first = next((i for i in range(n) if fa[i] != fb[i]), n)
                worst = max((abs(x - y) for x, y in zip(fa, fb)), default=0.0)
                print(f"  FAIL {name} ({rung}): differs: {len(da)} / {len(db)} B, first at sample {first}, worst {worst:.3g}")
                fails += 1
            else:
                print(f"  ok   {name} ({rung}): {len(da) // 4} samples bit-identical")
    print("engines_match: " + ("FAILED" if fails else "the seventeen presets are their frozen patches, bit for bit"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
