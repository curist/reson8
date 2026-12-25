#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Build the measure_load --only busy workload as an offline project: its engines on their measured sounds
(measure_load.sh's SOUND16: pm e-piano on T3, the pulse's reed on T4 and T6, the hybrid's grand on T5).

Run with the simulator built: busy_project.py OUT_DIR [--samples BANK.bin].
Restore busy.loom8 with fm1_backup.py, confirm SEL on the device, load slot 1,
then run measure_load.sh --only busy --prepared --tempos 120,180.
The backup temporarily replaces projects/presets; back up the device first.
No MIDI, flashing, sample upload, or device restore happens in this script.
"""
import argparse
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WHITE = [0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26]
DRUMS = [(0, (0, 6, 8, 11)), (1, (4, 12, 15)),
         (2, (0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13, 15)), (3, (6, 14)),
         (4, (4, 12)), (5, (15,)), (6, (13,)), (7, (3, 7, 10)),
         (8, (1, 5, 9, 11, 13, 15)), (9, (0,)), (10, (10,))]


def setup():
    lines = ["projnew", "bpm 120", "cores 1"]
    # A new project has Loom's default kit. The unused tracks (2, 7, 8) are made deterministic too.
    for track, sound in ((2, "grand"), (3, "e-piano"), (4, "reed"), (5, "grand"),
                         (6, "reed"), (7, "grand"), (8, "grand")):
        lines += [f"preset {track} {sound}", f"knob {track} vmode poly"]
    for key, steps in DRUMS:
        lines += [f"hits 1 1 {key + 1} " + "".join("x" if s in steps else "." for s in range(16))]

    def chord(track, step, keys, length=1):
        # One-step UI taps leave len=0 (the pattern's 50% note length), not an explicit full step.
        note_length = 0 if length == 1 else length
        notes = " ".join(str(53 + WHITE[k]) for k in keys)
        lines.append(f"notes {track} 1 {step + 1} {note_length} 100 {notes}")

    for step in range(0, 16, 2):
        chord(3, step, (0, 2, 4, 6))
    for step in range(16):
        chord(4, step, ((0, 4, 7, 4)[step % 4],))
    for step in (0, 4, 8, 12):
        chord(5, step, (7, 9, 11), 2)
    for step in (2, 6, 10, 14):
        chord(6, step, (2, 4, 6))
    for step, keys in zip((0, 4, 8, 12), ((0, 2, 4), (5, 7, 9), (3, 5, 7), (4, 6, 8))):
        chord(9, step, keys)
    lines += ["pat 9 1 16 4", "expect par3.engine 3", "expect par4.engine 4",   # (synth.h: pm, the pulse,
              "expect par5.engine 2", "expect par6.engine 4",                      # the hybrid)
              "expect filled3 8", "expect filled4 16", "expect filled5 4",
              "expect filled6 4", "expect filled9 4",
              "expect mute 0", "expect tempo 120", "projsave 1 busy", "wait 200"]
    return lines


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("--samples", type=Path, help="existing bank for simulator playback; never uploaded")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    host = ROOT / "build/app/host/reson8_host"
    if not host.exists():
        parser.error("build the host simulator first")
    prefix = [f"samples {args.samples.resolve()}"] if args.samples else []
    backup = out / "busy.loom8"
    script = out / "busy.xy"
    script.write_text("\n".join(prefix + setup() + [f"backup {backup}"]) + "\n")
    env = {**os.environ, "LOOM_LOAD": "0"}
    result = subprocess.run([str(host), str(script), str(out)], cwd=ROOT, env=env,
                            capture_output=True, text=True)
    (out / "build.log").write_text(result.stdout + result.stderr)
    if result.returncode or not backup.exists():
        raise SystemExit(f"benchmark generation failed: {out / 'build.log'}")
    # Read the serialized project back and verify its steps, not just the in-memory setup.
    verify = out / "verify.xy"
    verify.write_text("\n".join(prefix + [f"restore {backup}", "expect restore_rc 0",
        "projload 1", "wait 500",
        "expect tempo 120", "expect filled3 8", "expect filled4 16", "expect filled5 4",
        "expect filled6 4", "expect filled9 4", f"dump {out / 'busy.txt'} open"]) + "\n")
    result = subprocess.run([str(host), str(verify), str(out)], cwd=ROOT, env=env,
                            capture_output=True, text=True)
    (out / "verify.log").write_text(result.stdout + result.stderr)
    if result.returncode or not (out / "busy.txt").exists():
        raise SystemExit(f"benchmark restore verification failed: {out / 'verify.log'}")
    print(f"Benchmark backup: {backup} (slot 1, starts at 120 BPM)")
    print(f"Verified project dump: {out / 'busy.txt'}")


if __name__ == "__main__":
    main()
