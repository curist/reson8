#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""make lint: every lint rule, side by side, each in a process of its own.

The rules are independent scripts (each also runs alone, and tests/run_tests.sh runs some of them); this runs them all at
once with this interpreter and prints each one's output whole, in LINTS' order, under its name, so a failure reads as
it did one at a time. Exit 1 when any of them failed, naming them -- or when a tools/lint_*.py is not in LINTS (a rule
written and never run is no rule).

    tools/lint.py            (make lint, make check)
"""
import concurrent.futures
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# a new rule goes here (AGENTS.md: a recurring failure becomes a lint rule)
LINTS = (
    "tools/lint_hybrid_region.py",
    "tools/lint_glo_pages.py",
    "tools/lint_song_title.py",
    "tools/lint_seq_clock.py",
    "tools/lint_split_ready.py",
    "tools/lint_eng_core.py",
    "tools/lint_input_owners.py",
    "tools/lint_band_reads.py",
    "tools/lint_band_names.py",
    "tools/lint_contrast.py",
    "tools/lint_host_numbers.py",
    "tools/lint_master_ranges.py",
    "tools/lint_lock_ranges.py",
    "tools/lint_lane_bytes.py",
    "tools/lint_param_ranges.py",
    "tools/lint_demos_xy.py",
    "tools/lint_pattern_copy.py",
    "tools/lint_pattern_none.py",
    "tools/lint_fq.py",
    "tools/lint_voice_path.py",
    "tools/lint_sel_exits.py",
    "tools/lint_prof_reply.py",
    "tools/lint_qmath.py",
    "tools/lint_build_out.py",
    "tools/lint_personal_paths.py",
    "tools/lint_flash_windows.py",
    "tools/lint_ms_stamp.py",
    "tools/lint_deadline.py",
    "tests/host/lane_steps_test.py",
)


def run(script: str) -> tuple[int, str]:
    r = subprocess.run([sys.executable, script], cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       text=True, close_fds=False)
    return r.returncode, r.stdout


def main() -> int:
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
        results = list(ex.map(run, LINTS))
    failed = []
    for p in sorted((ROOT / "tools").glob("lint_*.py")):
        if f"tools/{p.name}" not in LINTS:
            failed.append(f"tools/{p.name} (not in tools/lint.py's LINTS: it never runs)")
    for script, (rc, out) in zip(LINTS, results):
        print(f"python {script}")
        if out:
            print(out, end="" if out.endswith("\n") else "\n")
        if rc:
            failed.append(script)
    for script in failed:
        print(f"  FAIL {script}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
