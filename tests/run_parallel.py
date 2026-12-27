#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""make test and make test-base: RESON-8's own tests, and fm1-base's, side by side.

tests/run_tests.sh stays the definition of which tests exist and what each one runs (LIST=1 prints the names in its
order, ONLY=NAME runs one); this runs them at once, TEST_JOBS at a time (default: every core; TEST_JOBS=1 for one at
a time), each test's output in build/app/tests/NAME.out and the test's own log in NAME.log.

    tests/run_parallel.py            every test
    tests/run_parallel.py NAME...    those alone (what they wait for is not run for them)
    tests/run_parallel.py --base [NAME...]   fm1-base's suite the same way: base/tests/run_tests.sh, its outputs and
                                     logs in base/template/build/tests

One at a time the suite was some 225 s of compiling and rendering on one core. What lets the tests share a run:
 * the generators write build/gen's headers whole or not at all (tools/gen_out.py), and the tests' compiler renames
   each program into place (tools/hcc): a test reading a header or running a program another test is rewriting sees
   the old file or the new one, never half of one;
 * build/gen is emptied once and the host simulator built once, before any test starts (tests/host/loom_dump_test.py
   refuses a reson8_host older than the app's source, so nothing may rebuild it under a running test);
 * the tests that read another's files, or write the same ones, wait for it (AFTER);
 * fm1-base's tests that build in one app's directory go one at a time, in the suite's order (LINES), whatever became
   of the one before;
 * the longest chains start first: each run keeps how long each test took (build/app/tests/times.json), and a test's
   rank is its own time plus the longest chain of tests waiting on it.

A test that runs past TEST_TIMEOUT seconds (default 180, fm1-base's 300: the slowest took ~62 s) is killed with everything it started
and fails as timed out. A hang is a failure to examine, not a run to wait out: on 2026-12-18 a hung slew_test held
`make test` for 20 minutes with no line said. Each test runs in its own process group, so a Ctrl-C (or a TERM) on the
run reaches none of them: the run kills every one still running before it exits, rather than leave them writing
build/host and build/app/tests under the next run.
"""
import fnmatch
import json
import os
import re
import signal
import subprocess
import sys
import threading
import time
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# Tests that share files, each with the tests it must run after. A scenario restores what a generator wrote; a picture
# or audio check reads what its scenarios dumped; dsp-quick builds and writes dsp-hash's files under the same names.
AFTER = {
    "scenario-slots_wipe": ("empty-backup",),
    "scenario-backup_v1": ("backup-v1",),
    "usb-channels": ("scenario-usbtracks",),
    "capture-compare": ("scenario-usbtracks",),
    "frames-pic": ("scenario-frames", "scenario-frames_reset"),
    "kit-silent-pic": ("scenario-kits4",),
    "arrange-bars-pic": ("scenario-arrange_bars",),
    "slot-pic": tuple(f"scenario-insert2_{e}" for e in ("tremolo", "autowah", "univibe", "juno", "rat", "rumble", "older")),
    "h1-voicepath": ("scenario-h1",),
    "dsp-quick": ("dsp-hash",),
    "audit": ("efx",),
}
# The browser build (emu) regenerates build/app/gen as a host build does, and the host's users call a host older than
# those headers stale (tools/loom_dump.py): it runs after all of them.
LAST = ("emu",)
# the script's own build of the host: done here, once, before every test
HOST_BUILD = "host-build"


# fm1-base's: a test that reads what another made
BASE_AFTER = {
    "bsp-usb-descriptors": ("bsp-usb-uac-*",),
    "backup-tool": ("backup",),
    "backup-page": ("backup",),
    "mirror-viewer": ("mirror",),
    "mirror-png": ("mirror",),
    "sd-example": ("sd",),
}
# and those that build in the same directory, or run what is built there while another may build it again: the template's
# (every build of it, --host, --web or --rfm1, writes its build/gen), the fonts', and each test app two tests build
BASE_LINES = (
    ("mirror", "template", "template-companion", "headphones", "rfm1", "host-data", "host-data-bits", "emu", "emu-build",
     "emu-parts", "emu_*", "emu-plain", "host-xdata2", "host-flash-dump", "flash-image", "host-flash-load",
     "host-crashlog", "host-dbgstats"),
    ("font-trim", "font-pack", "font-cache"),
    ("sysex-app", "emu-sysex"),
    ("companion", "companion-web"),
    ("backup-app", "emu_backup"),
    ("dim-app", "emu_dim"),
)


@dataclass
class Suite:
    script: str                                        # which tests there are, and what each runs
    out: Path                                          # NAME.out, NAME.log, times.json
    after: dict[str, tuple[str, ...]]
    limit: float                                       # TEST_TIMEOUT's default
    lines: tuple[tuple[str, ...], ...] = ()
    last: tuple[str, ...] = ()
    env: dict[str, str] = field(default_factory=dict)

    @property
    def times(self) -> Path:
        return self.out / "times.json"


OWN = Suite("tests/run_tests.sh", ROOT / "build/app/tests", AFTER, 180, last=LAST,
            env={"CC": os.environ.get("CC") or str(ROOT / "tools/hcc")})
BASE = Suite("base/tests/run_tests.sh", ROOT / "base/template/build/tests", BASE_AFTER, 300, lines=BASE_LINES)


def build_hosts(env: dict[str, str]) -> bool:
    """make test's: once, before any test, an empty build/gen, then the simulators"""
    subprocess.run(["rm", "-rf", str(ROOT / "build/gen")], check=True)
    (ROOT / "build/gen").mkdir(parents=True)
    # the Bluetooth host (build/app/host-bt/reson8_host: c2_seed and shuffle tests run it, never build), then the plain
    # one: every host build regenerates build/app/gen, and the plain host's users call a host older than it stale
    return all(subprocess.run(["sh", "tools/build.sh", "--host"], cwd=ROOT, env=e).returncode == 0
               for e in ({**env, "FM1B_BT_AUDIO_SIM": "1"}, env))


def build_template(env: dict[str, str]) -> bool:
    """fm1-base's: the template's simulator. Its package is not built: the vendored template's firmware build does not
    complete in this tree, so the update path's tests (update-loader, ota-entry) say they are skipped"""
    return subprocess.run([env.get("PYTHON") or "python3", "tools/build.py", "template", "--host"], cwd=ROOT / "base",
                          env=env, stdout=subprocess.DEVNULL).returncode == 0


def matching(names: list[str], patterns: tuple[str, ...]) -> list[str]:
    return [n for n in names if any(fnmatch.fnmatchcase(n, p) for p in patterns)]


def suite_list(suite: Suite) -> tuple[list[str], str]:
    """the tests' names in run_tests.sh's order, and what else LIST=1 printed (its notes: a test it skips, and why)"""
    r = subprocess.run(["sh", suite.script], cwd=ROOT, env={**os.environ, "LIST": "1"}, capture_output=True,
                       text=True)
    lines = r.stdout.splitlines()
    names = [ln for ln in lines if re.fullmatch(r"[A-Za-z0-9_.-]+", ln)]
    notes = "".join(ln + "\n" for ln in lines if not re.fullmatch(r"[A-Za-z0-9_.-]+", ln)) + r.stderr
    return names, notes


def main(argv: list[str]) -> int:
    suite = OWN
    if argv[:1] == ["--base"]:
        suite, argv = BASE, argv[1:]
    out_dir, times = suite.out, suite.times
    names, notes = suite_list(suite)
    sys.stdout.write(notes)
    names = [n for n in names if n != HOST_BUILD]
    if argv:
        unknown = [n for n in argv if n not in names]
        if unknown:
            print("no such test: " + " ".join(unknown) + f" (LIST=1 sh {suite.script} names them)")
            return 2
        names = [n for n in names if n in argv]
    jobs = max(1, int(os.environ.get("TEST_JOBS") or os.cpu_count() or 4))
    limit = float(os.environ.get("TEST_TIMEOUT") or suite.limit)
    env = {**os.environ, **suite.env}

    # what each test waits for, among the ones running
    chosen = set(names)
    wait = {n: set(matching(names, suite.after.get(n, ()))) for n in names}
    for n in suite.last:
        if n in chosen:
            wait[n] = chosen - {n}
    behind: dict[str, set[str]] = {n: set() for n in names}   # (the one before it in each of its lines: finished, ok or not)
    for line in suite.lines:
        members = matching(names, line)
        for a, b in zip(members, members[1:]):
            behind[b].add(a)
    after = {n: [m for m in names if n in wait[m] or n in behind[m]] for n in names}   # (who waits on n)
    try:
        took = json.loads(times.read_text())
    except (OSError, ValueError):
        took = {}
    rank: dict[str, float] = {}

    def rank_of(n: str) -> float:                       # (own time + the longest chain waiting on it)
        if n not in rank:
            rank[n] = took.get(n, 1.0) + max((rank_of(m) for m in after[n] if m not in suite.last), default=0.0)
        return rank[n]
    order = sorted(names, key=lambda n: (-rank_of(n), names.index(n)))

    stray = ROOT / "app/build"   # lint_build_out: the check that a run makes none (every output under build/app)
    had_stray = stray.exists()
    out_dir.mkdir(parents=True, exist_ok=True)
    if not (build_template if suite is BASE else build_hosts)(env):
        print("  FAIL host-build")
        print("TESTS FAILED")
        return 1

    lock = threading.Condition()
    state = {n: "wait" for n in names}                 # wait, run, ok, fail, skip
    t0 = time.monotonic()
    live: set[subprocess.Popen] = set()                # the tests running now (each its own process group)
    live_lock = threading.Lock()
    stopping = threading.Event()                       # (set once the run is being interrupted: start nothing more)

    def kill_live() -> None:
        with live_lock:
            stopping.set()
            procs = list(live)
        for p in procs:
            try:
                os.killpg(p.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        for p in procs:
            p.wait()

    def finished(n: str, ok: bool, text: str) -> None:
        with lock:
            state[n] = "ok" if ok else "fail"
            sys.stdout.write(text)
            sys.stdout.flush()
            lock.notify_all()

    def run(n: str) -> None:
        start = time.monotonic()
        out = out_dir / f"{n}.out"
        with open(out, "w") as f:                      # (its own process group: a timeout kills all it started)
            with live_lock:
                if stopping.is_set():
                    return
                p = subprocess.Popen(["sh", suite.script], cwd=ROOT, env={**env, "ONLY": n}, stdout=f,
                                     stderr=subprocess.STDOUT, close_fds=False, start_new_session=True)
                live.add(p)
            try:
                rc = p.wait(timeout=limit)
            except subprocess.TimeoutExpired:
                os.killpg(p.pid, signal.SIGKILL)
                p.wait()
                rc = None
            finally:
                with live_lock:
                    live.discard(p)
        if stopping.is_set():                          # (killed by the interrupt: not a result)
            return
        took[n] = round(time.monotonic() - start, 2)
        text = out.read_text(errors="replace")
        rel = out.relative_to(ROOT)
        if rc is None:
            finished(n, False, f"  FAIL {n}: timed out after {limit:.0f} s, killed (TEST_TIMEOUT; see {rel})\n")
        elif rc == 0 and re.search(rf"^  ok   {re.escape(n)}$", text, re.M):
            finished(n, True, f"  ok   {n}\n")
        elif m := re.search(r"^  FAIL .*", text, re.M | re.S):
            body = "".join(ln + "\n" for ln in m.group(0).splitlines()   # (the script's own summary and notes: not its)
                           if ln != "TESTS FAILED" and not ln.startswith("  skip "))
            finished(n, False, body)
        else:                                          # (neither line: the suite ran nothing for it -- never a quiet pass)
            finished(n, False, f"  FAIL {n}: the suite ran nothing for it (see {rel})\n")

    def term(_sig, _frame):                            # (a TERM unwinds as a Ctrl-C does, through the finally below)
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, term)

    threads = []
    try:
        with lock:
            while True:
                for n in order:                        # (a test whose prerequisite failed does not run)
                    if state[n] == "wait" and any(state[d] in ("fail", "skip") for d in wait[n]):
                        state[n] = "skip"
                        not_ok = ", ".join(sorted(d for d in wait[n] if state[d] != "ok"))
                        sys.stdout.write(f"  FAIL {n}: not run, {not_ok} failed first\n")
                running = sum(1 for s in state.values() if s == "run")
                ready = [n for n in order if state[n] == "wait" and all(state[d] == "ok" for d in wait[n])
                         and all(state[d] not in ("wait", "run") for d in behind[n])]
                for n in ready[:jobs - running]:
                    state[n] = "run"
                    t = threading.Thread(target=run, args=(n,), daemon=True)
                    t.start()
                    threads.append(t)
                if not any(s in ("wait", "run") for s in state.values()):
                    break
                lock.wait()
        for t in threads:
            t.join()
    except KeyboardInterrupt:
        print("\n  interrupted: killing the tests still running")
        return 130
    finally:
        kill_live()                                    # (none left on a finished run)

    try:                                               # (the next run's ranks: this run's times, the others kept)
        old = json.loads(times.read_text()) if times.exists() else {}
        times.write_text(json.dumps({**old, **took}, indent=0, sort_keys=True) + "\n")
    except (OSError, ValueError):
        pass
    failed = [n for n, s in state.items() if s != "ok"]
    if stray.exists() and not had_stray:               # (a test or a tool that wrote under app/: the run fails)
        print(f"  FAIL {stray.relative_to(ROOT)}: this run made it (every build output goes under build/app)")
        failed.append(str(stray.relative_to(ROOT)))
    print(f"  tests: {len(names)} in {time.monotonic() - t0:.1f} s, {jobs} at a time")
    if failed:
        print("TESTS FAILED: " + " ".join(failed))
        return 1
    print("all tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
