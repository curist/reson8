#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A songkit song as a video: the sound an attached FM-1 itself played (its USB audio, the master on channels 1 and
2), and beside it one or more of its pages, drawn by the host simulator from the same project.

  uv run --with mido --with python-rtmidi --with numpy python tools/song_video.py tools/demos/rubber_squelch.py \\
      [MORE_SCORE.py ...] --pages arrange,song,mix,lanes [-o DIR] [--fps 30] [--port NAME]
  ... tools/song_video.py --take build/video/take-<when> [--song NAME] --pages song,steps:T1
      (an earlier take's recordings again, with other pages; no unit needed)
  from song_video import record; record(song, pages=["arrange", "song"])     (a songkit.Song, from any Python)

A score is the path of a Python file that makes exactly one songkit.Song at its top level (tools/demos/*.py do); it is
imported, not run, so its own main() writes nothing.

The sound is the unit's, and nothing else: it can be capped by the unit's CPU and RAM (the voice cap, the guard, a
dropout), and the video keeps it that way. The screens are the simulator's, from the very project the unit played: the
song sent to a fresh simulator as the same SysEx frames, played from its Song page, one simulator a page (each moved to
its page after PLAY). The simulator renders the song too, and that render is the clock: its audio is lined up with the
unit's by cross-correlation (a sample's precision), the unit's clock drift against it measured and the video's time
scaled to the unit's, so the unit's audio is never resampled or edited. Where the unit's sound departs from the
simulator's (a dropout, a voice the cap took, randomness drawn differently, or a voice's state left by what played
before: a legato track's oscillator phase rides a whole section, 2026-12-06), the report says when, and the glitch scan
names the unit's breaks. The report (render-*/report.json) names the simulator's commit the screens came from.

The flow on the unit is an audition (tools/audition.py, app/audition.c): the songs are opened from RAM, with no slot,
and the unit's store is never written, so there is no restore and no SEL, and the run needs no one at the unit. Each
song's project is built on the host over build/gen/empty.bkp (slot 1 of a store, only to take its seven objects). The
unit is stopped and backed up (R8BK) first; the first song's BEGIN is refused while the open project has unsaved
changes (the tool says so and stops, nothing changed: save it first). Then for each song: its frames sent, AUDIO TO
(SETTINGS, GLO's SEL list) turned to USB and USB AUDIO to full level (both remembered from the first song), the Song page
reached from HOME, the song recorded with sox from the FM-1's audio input, PLAY tapped and the MIDI link closed while
it plays (no screen reader asking: the load as a player has it), and the audition left (the player's project comes
back, and with it the settings noted at BEGIN: a song is applied as unsaved, so the next BEGIN needs the leave). At the
end, or on any failure, the leave is sent and AUDIO TO and USB AUDIO are turned back if they are not as they were. A
second backup is compared with the first byte for byte: they differ only if something wrote the store, and the tool
then says so and exits 1 (--no-verify skips both backups). The host must be built from the firmware the unit runs
(the build does it from this tree).

A take (the backups, the songs' stores, the scores, the unit's recordings, the songs' lengths) stays in its directory,
so --take renders other pages from it without the unit. Pages: a page's name as the FM-1 shows it (steps, bar, arrange,
song, engine, output, sub, envelope, filter, sends, throws, players, mix, master-out, lanes, ...; "glo-lfo" for
GLO's LFO), with :T1 .. :T8 for the track it shows (the project's own otherwise). One page is 480 x 480, two side by
side, three or four a 2 x 2 grid, up to nine 3 x 3; each screen at twice its size, nearest neighbour.

Exit: 0 done, 1 failed, 2 bad arguments, 3 no FM-1.
"""
import argparse
import datetime
import importlib.util
import json
import os
import re
import select
import shutil
import signal
import subprocess
import sys
import threading
import time
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import audition  # noqa: E402
WS = ROOT.parent
HOST = ROOT / "build/app/host/reson8_host"
EMPTY = ROOT / "build/gen/empty.bkp"                 # (the store a song's objects are made over)
SR = 44100
W = 240
FRAME = W * W * 2                                    # (fbdump: RGB565, high byte first)
REC_DEVICE = os.environ.get("FM1_AUDIO", "RESON-8 FM-1")   # (the FM-1 as a Mac audio input; macOS keeps old names)
TAP_MS, TURN_MS = 80, 30                             # (plat_host.c: a tap runs 80 ms; a turn's detents TURN_MS apart)

# the button each page is under (app/pages/state.c PAGE_BTN, PAGE_NAME); the page within its group is found by asking
# the simulator, since a group's pages depend on the track (a kit's, a drums group's)
GROUP = {"HOME": ["Arrange", "Song", "Band"], "SEQ": ["Steps", "Bar", "Lanes"],
         "EDIT": ["Engine", "Notes", "Output", "Sub"],
         "ENV": ["Amp Env", "Filter", "Filter Env", "Kit Filter", "Mod Env 1", "Mod Env 2"],
         "FX": ["Insert 1", "Insert 2", "Sends", "Throws"], "LFO": ["LFO", "LFO 2"],
         "ARP": ["Players", "Players 2", "Hold", "Weave"],
         "GLO": ["Mix", "FX 1", "FX 2", "Master EQ", "Master FX", "Master Filter", "Master Out", "Debug"]}
PAGES = {re.sub(r"[ _]", "-", p.lower()): (btn, p) for btn, ps in GROUP.items() for p in ps}
PAGES["glo-lfo"] = ("GLO", "LFO")


def die(msg, rc=1):
    print(f"song_video: {msg}", file=sys.stderr)
    raise SystemExit(rc)


# ---------------------------------------------------------------- the pages ---
def parse_pages(text):
    out = []
    for item in [s.strip() for s in text.split(",") if s.strip()]:
        name, _, trk = item.partition(":")
        key = re.sub(r"[ _]", "-", name.lower())
        if key not in PAGES:
            die(f"no page {name!r}: one of {', '.join(sorted(PAGES))}", 2)
        t = None
        if trk:
            m = re.fullmatch(r"[Tt]?([1-8])", trk)
            if not m:
                die(f"{item!r}: the track is T1 .. T8", 2)
            t = int(m.group(1)) - 1
        btn, page = PAGES[key]
        out.append({"spec": item, "btn": btn, "page": page, "trk": t})
    if not 1 <= len(out) <= 9:
        die("one to nine pages", 2)
    return out


def sim(lines, outdir, check=True):
    """a simulator run of these script lines in outdir: its output"""
    outdir.mkdir(parents=True, exist_ok=True)
    xy = outdir / "run.xy"
    xy.write_text("\n".join(lines) + "\n")
    r = subprocess.run([str(HOST), str(xy), str(outdir)], capture_output=True, text=True,
                       env=dict(os.environ, LOOM_LOAD="0"))   # (the guard fed 0 %, not this computer's timing:
                                                               # the same render in every simulator, as render.sh)
    if check and re.search(r"^line \d+:", r.stdout, re.M):
        die(f"the simulator refused its script ({outdir}):\n" + r.stdout[-2000:])
    if check and re.search(r"^FAIL expect_sysex", r.stdout, re.M):
        die(f"the simulator refused the song's frames ({outdir}):\n" + r.stdout[-2000:])
    return r.stdout


_to_song = {}


def start_lines(store):
    """a fresh simulator given the song as the unit is: its frames as `sysex` lines (each answer checked), and
    HOME then SELECT tapped until its Song page shows (HOME goes to
    Arrange when none of its pages was used yet, or from one of them, and SELECT from Arrange to Song), where PLAY plays the song"""
    base = ["wait 300"]
    for f in audition.frames(*audition.objects(store, 1)):
        base += [f"sysex {f.hex(' ')}", f"expect_sysex F0 7D 46 4C {f[4]:02X} 00 F7", "sysex_out"]
    base.append("wait 3000")                                  # (past the header's AUDITION)
    key = str(store)
    if key not in _to_song:
        probe = list(base)
        for _ in range(4):
            probe += ["expect page Song", "tap HOME", "wait 200", "turn SELECT 1", "wait 200"]
        out = sim(probe, Path(store).parent / "tosong", check=False)
        if re.search(r"^FAIL expect_sysex", out, re.M):
            die(f"the simulator refused the song's frames ({store}):\n" + out[-1200:])
        names = re.findall(r'page "([^"]*)"', out)
        if "Song" not in names:
            die(f"{store}: HOME and SELECT never showed the Song page (it showed: {', '.join(names)})")
        _to_song[key] = names.index("Song")
    return base + ["tap HOME", "wait 200", "turn SELECT 1", "wait 200"] * _to_song[key] + ["expect page Song"]


def plan_nav(pg, store, work):
    """the moves from the Song page, PLAY tapped, to this page on its track: [(cmd, ms)], found by asking"""
    d = work / "nav"
    base = start_lines(store) + ["tap PLAY"]
    moves = [(f"tap {pg['btn']}", TAP_MS)]
    if pg["trk"] is not None and pg["btn"] not in ("HOME", "GLO"):
        out = sim(base + [m for m, _ in moves] + ["expect trk -1"], d, check=False)
        got = re.search(r"expect trk == -1, got (-?\d+)", out)
        if not got:
            die(f"{pg['spec']}: the simulator did not say the track:\n{out[-800:]}")
        cur, want = int(got.group(1)), pg["trk"] + 1   # (expect trk: T1 is 1; ALGO's order skips some numbers, so
        if cur != want:                                 # the detents are counted one at a time)
            step = 1 if want > cur else -1
            probe = [m for m, _ in moves]
            for _ in range(16):
                probe += [f"turn ALGO {step} {TURN_MS}", "expect trk -1"]
            got = [int(g) for g in re.findall(r"expect trk == -1, got (-?\d+)", sim(base + probe, d, check=False))]
            if want not in got:
                die(f"{pg['spec']}: ALGO never reached the track (it showed: {got})")
            n = got.index(want) + 1
            moves.append((f"turn ALGO {n * step} {TURN_MS}", TURN_MS * n))
    if pg["page"] == "Lanes":                        # (the MOD track's page: ALGO past T8, COND, THROW and WEAVE)
        probe = [m for m, _ in moves] + ["expect page ?"]
        for _ in range(14):
            probe += [f"turn ALGO 1 {TURN_MS}", "expect page ?"]
        names = re.findall(r'page "([^"]*)"', sim(base + probe, d, check=False))[1:]
        if "Lanes" not in names:
            die(f"{pg['spec']}: ALGO never reached the MOD track's Lanes "
                f"(it showed: {', '.join(dict.fromkeys(names))})")
        i = names.index("Lanes")
        return moves + ([(f"turn ALGO {i} {TURN_MS}", TURN_MS * i)] if i else [])
    probe = [m for m, _ in moves] + ["expect page ?"]
    for _ in range(10):
        probe += [f"turn SELECT 1 {TURN_MS}", "expect page ?"]
    names = re.findall(r'page "([^"]*)"', sim(base + probe, d, check=False))[1:]   # (after start_lines' Song)
    if pg["page"] not in names:
        die(f"{pg['spec']}: no page {pg['page']!r} under {pg['btn']} (it showed: {', '.join(dict.fromkeys(names))})")
    i = names.index(pg["page"])
    if i:
        moves.append((f"turn SELECT {i} {TURN_MS}", TURN_MS * i))
    return moves


def song_length(store, work, cap):
    """the song's length in the simulator, seconds (the transport stops at its end), and its render"""
    lines = start_lines(store) + ["wav song.wav", "tap PLAY"]
    for _ in range(cap):
        lines += ["wait 1000", "expect playing 1"]
    out = sim(lines + ["wavstop"], work / "song", check=True)
    marks = re.findall(r"^\s*(ok|FAIL) (?:expect )?playing ==", out, re.M)
    if "FAIL" not in marks:
        die(f"the song still played after {cap} s in the simulator (a looping song?): give --seconds")
    return marks.index("FAIL") + 1


# ----------------------------------------------------------------- the unit ---
AUDIO_TO = ["FM-1", "BT", "USB"]                     # (SETTINGS' AUDIO TO, in its order: app.h AT_*)


def audio_to(dl, want=None):
    """SETTINGS' AUDIO TO (GLO's SEL list) turned to want (the route follows 750 ms after ALGORITHM rests; none: only
    read): what it was"""
    m = re.search(r"AUDIO TO (FM-1|BT|USB)", dl.settings("AUDIO TO"))
    if not m:
        die("SETTINGS did not say AUDIO TO")
    if want and m.group(1) != want:
        dl.run("turn", "ALGO", AUDIO_TO.index(want) - AUDIO_TO.index(m.group(1)), "wait", 2500)
        s = dl.where()
        if f"AUDIO TO {want}" not in s:
            die(f"AUDIO TO did not turn to {want}: {s!r}")
    dl.run("tap", "GLO", "wait", 400)
    return m.group(1)


def usb_audio(dl, full=None):
    """SETTINGS' USB AUDIO (its value only while AUDIO TO is USB) turned to full (True) or to follow the volume (False),
    none: only read: whether it was full"""
    s = dl.settings("USB AUDIO")
    if "USB AUDIO stereo" in s:                      # (turning it drops USB for a second, this tool's MIDI with it)
        die("USB AUDIO is at stereo: turn it to full level on the FM-1 first (SETTINGS)")
    m = re.search(r"USB AUDIO (full level|follows volume)", s)
    if not m:
        die(f"SETTINGS has no USB AUDIO value: {s!r}")
    was = m.group(1) == "full level"
    if full is not None and was != full:
        dl.run("turn", "ALGO", 1 if full else -1, "wait", 300)
        now = dl.where()
        if ("USB AUDIO full level" in now) != full:
            die(f"USB AUDIO did not turn: {now!r}")
    dl.run("tap", "GLO", "wait", 400)
    return was


def song_page(dl):
    """HOME's pages until Song (HOME goes to Arrange, and SELECT from Arrange to Song)"""
    dl.arrange()
    s = ""
    for _ in range(3):
        dl.run("turn", "SELECT", 1, "wait", 300)
        s = dl.where()
        if dl.is_song_page(s):
            return s
    die(f"no Song page: {s!r}")


def load_score(path):
    """the one songkit.Song a score file makes at its top level (imported, so its main() does not run)"""
    path = Path(path).resolve()
    if path.suffix != ".py" or not path.is_file():
        die(f"{path}: not a score (a .py file making a songkit.Song)", 2)
    sys.path.insert(0, str(path.parent))             # (its `from songkit import ...`)
    spec = importlib.util.spec_from_file_location(f"score_{path.stem}", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    kit = sys.modules.get("songkit")
    found = [v for v in vars(mod).values() if kit and isinstance(v, kit.Song)]
    if len(found) != 1:
        die(f"{path}: {len(found)} songkit.Song objects at its top level, not one", 2)
    return found[0]


def prepare(songs, take, seconds=None):
    """each song's project built on the host over build/gen/empty.bkp, as tools/song_to_unit.py builds one, in slot 1
    of its own store (take/store-<name>/store.bin): {name: the store's path}. The unit never holds it: its objects are
    what is sent, and the simulator is sent the same"""
    import song_to_unit as su
    if not EMPTY.exists():
        die(f"no {EMPTY.relative_to(ROOT)}: the empty store the songs are made over", 2)
    if len({s.name for s in songs}) != len(songs):
        die("two songs with one name", 2)
    stores = {}
    for song in songs:
        if song.loop and not seconds:
            die(f"{song.name}: the song loops, so it never ends: give --seconds", 2)
        xy = take / f"{song.name}.xy"
        xy.write_text(song.score())
        try:
            stores[song.name] = su.build(EMPTY, [su.project(xy, 1)], take / f"store-{song.name}")
        except su.Refused as e:
            die(str(e))
    return stores


def backup(dl, path, port):
    """the unit's store (R8BK) into path, the MIDI link let go while it streams"""
    dl.disconnect()
    r = subprocess.run([sys.executable, str(ROOT / "base/tools/fm1_backup.py"), "backup", str(path), "--magic", "R8BK"]
                       + port)
    return r.returncode


def leave(dl):
    """the audition ended (the player's project back); a unit with none running answers rc 7, which is fine here"""
    try:
        audition.send(dl.d, [audition.leave_frame()])
    except audition.AuditionError as e:
        if e.rc != 7:
            raise


def settings_back(dl, to, full):
    """AUDIO TO and USB AUDIO as they were, turned only if they are not (USB AUDIO first: its row exists only while
    AUDIO TO is USB). Done while the audition is applied: there is no slot then, so nothing is autosaved"""
    if audio_to(dl) == "USB" and usb_audio(dl) != full:
        usb_audio(dl, full)
    if audio_to(dl) != to:
        audio_to(dl, to)
        print(f"  AUDIO TO back to {to}")


def unit_take(a, songs, take):
    """songs auditioned on the unit in turn, each recorded into take/<name>.wav: the store read before and after (a
    backup each, compared) and never written"""
    sys.path.insert(0, str(ROOT / "tools/demos"))
    import device_load as dl
    port = ["--port", a.port] if a.port else []
    stores = prepare(songs, take, a.seconds)
    info = {}
    for song in songs:
        n = a.seconds or song_length(stores[song.name], take / f"len-{song.name}", a.cap)
        info[song.name] = {"store": str(stores[song.name].relative_to(take)), "seconds": n}
        print(f"  {song.name}: {n} s in the simulator")
    try:
        dl.connect(tries=3)
    except SystemExit:
        die("no FM-1 on USB-MIDI", 3)
    print(f"  the FM-1: {dl.hello_name()!r}")
    dl.release_all()
    dl.stop()
    before = take / "unit-before.bin"
    if not a.no_verify:
        if backup(dl, before, port):
            die("the backup failed: nothing changed on the FM-1")
        print(f"  backed up: {before}")
        dl.connect()
    p = None
    was_to = was_full = None                         # (AUDIO TO and USB AUDIO as the player had them)
    sent = False
    try:
        for song in songs:
            dl.stop()
            sent = True
            try:
                audition.send(dl.d, audition.frames(*audition.objects(stores[song.name], 1)))
            except audition.AuditionError as e:
                if e.rc == 2 and song is songs[0]:
                    die("the open project has unsaved changes: save it first (nothing was changed)")
                raise
            if was_to is None:                       # (the first song: what the player had, read as it is turned)
                was_to = audio_to(dl, "USB")
                if was_to != "USB":
                    print(f"  AUDIO TO {was_to} -> USB for the take")
                was_full = usb_audio(dl, True)
            else:
                audio_to(dl, "USB")                  # (the leave brought the player's back)
                usb_audio(dl, True)
            song_page(dl)
            dl.release_all()
            rec = take / f"{song.name}.wav"
            p = subprocess.Popen(["sox", "-q", "-t", "coreaudio", REC_DEVICE, "-b", "16", str(rec)])
            time.sleep(1.5)                          # (the input open before the song starts)
            print(f"  {song.name}: playing")
            dl.run("tap", "PLAY", "wait", 300)
            dl.disconnect()                          # (nothing asked while it plays)
            time.sleep(info[song.name]["seconds"] + a.tail + 1.0)
            dl.connect()
            dl.stop()
            stop_rec(p)
            p = None
            settings_back(dl, was_to, was_full)      # (before the leave: with the player's slot open, a setting
            leave(dl)                                # turned would autosave it; the next BEGIN needs the leave)
            sent = False
            time.sleep(1.0)
            scan = subprocess.run([sys.executable, str(ROOT / "tools/demos/glitch_scan.py"), str(rec)],
                                  capture_output=True, text=True)
            info[song.name]["glitches"] = scan.stdout.strip() or scan.stderr.strip()
            print(f"  {song.name}: recorded, {rec} ({info[song.name]['glitches']})")
    finally:
        signal.signal(signal.SIGINT, signal.SIG_IGN)  # (the way back runs whole: a second ^C would leave it half done)
        if p:
            stop_rec(p)
        # (while an audition is applied, the settings first and then the leave: a setting turned after the leave
        # autosaves the player's own slot. Each has its own try, so neither skips the other, and the exception that
        # brought us here is not replaced)
        if sent:
            try:
                if not dl.d:
                    dl.connect()
                dl.stop()
                if was_to:
                    settings_back(dl, was_to, was_full)
            except (SystemExit, Exception) as e:
                print(f"  !! AUDIO TO / USB AUDIO may not be as they were ({was_to}, full {was_full}): turn SETTINGS' "
                      f"KNOB 4 back by hand ({e})")
            try:
                if not dl.d:
                    dl.connect()
                leave(dl)
            except (SystemExit, Exception) as e:
                print(f"  !! the audition may still run: tools/audition.py --leave ({e})")
        signal.signal(signal.SIGINT, signal.default_int_handler)
    (take / "take.json").write_text(json.dumps({"songs": info, "when": datetime.datetime.now().isoformat(
        timespec="seconds")}, indent=1) + "\n")
    if not a.no_verify:
        dl.disconnect()
        after = take / "unit-after.bin"
        if backup(dl, after, port):
            die(f"the second backup failed: compare {before} with the unit's store by hand")
        if before.read_bytes() != after.read_bytes():
            die(f"the unit's store changed: {before} and {after} differ (the audition must not write it)")
        print("  the store is as it was (the backups match byte for byte)")


def stop_rec(p):
    p.send_signal(signal.SIGINT)                     # (sox writes its header on SIGINT)
    try:
        p.wait(timeout=10)
    except subprocess.TimeoutExpired:
        p.kill()


# ----------------------------------------------------------- the screens ---
def relay(fifo, sink, need, done):
    """the frames from the simulator's fbdumps (each an open, a write and a close of fifo) into sink: the fifo held open
    both ways here the whole time, so a close between two frames never leaves the simulator writing to no reader"""
    fd = os.open(fifo, os.O_RDWR)
    got = 0
    try:
        while got < need:
            if select.select([fd], [], [], 0.5)[0]:
                b = os.read(fd, min(1 << 20, need - got))
                sink.write(b)
                got += len(b)
            elif done.is_set():
                break
    finally:
        os.close(fd)
    return got


def render_page(i, pg, store, seconds, fps, work):
    """one simulator on this page through the song: its screens to page<i>.mkv (lossless), its render to compare"""
    d = work / f"page{i}"
    shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True)
    moves = plan_nav(pg, store, work / f"plan{i}")
    lines = start_lines(store) + ["wav song.wav", "tap PLAY"]
    t = TAP_MS                                       # (ms since the render's first sample: PLAY's press is at 0)
    frames = int(seconds * fps)
    k = 0

    def due(k):
        return round(k * 1000 / fps)

    for cmd, ms in moves:                            # (the frames that fall in a move: taken right after it)
        while k < frames and due(k) <= t:
            lines.append("fbdump f.raw")
            k += 1
        lines.append(cmd)
        t += ms
    lines.append(f"expect page {pg['page'].replace(' ', '_')}")
    if pg["trk"] is not None and pg["btn"] not in ("HOME", "GLO"):
        lines.append(f"expect trk {pg['trk'] + 1}")
    for k in range(k, frames):
        if due(k) > t:
            lines.append(f"wait {due(k) - t}")
            t = due(k)
        lines.append("fbdump f.raw")
    lines.append("wavstop")
    fifo = d / "f.raw"
    os.mkfifo(fifo)
    enc = subprocess.Popen(["ffmpeg", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb565be", "-s",
                            f"{W}x{W}", "-r", str(fps), "-i", "-", "-c:v", "ffv1", str(work / f"page{i}.mkv")],
                           stdin=subprocess.PIPE)
    done = threading.Event()
    got = []
    th = threading.Thread(target=lambda: got.append(relay(fifo, enc.stdin, frames * FRAME, done)))
    th.start()
    out = sim(lines, d)
    done.set()
    th.join()
    enc.stdin.close()
    if enc.wait():
        die(f"{pg['spec']}: ffmpeg failed")
    fails = re.findall(r"^FAIL.*", out, re.M)
    if fails or f'ok page "{pg["page"]}"' not in out:
        die(f"{pg['spec']}: the simulator was not on its page and track after the moves: " + "; ".join(fails[:5]))
    if got[0] != frames * FRAME:
        die(f"{pg['spec']}: {got[0] // FRAME} frames came of {frames}")
    return d / "song.wav"


# ------------------------------------------------------------- the audio ---
def read_wav(path):
    sys.path.insert(0, str(ROOT / "tools/demos"))
    import glitch_scan as gs
    x, fs = gs.read(str(path))
    if fs != SR:
        die(f"{path}: {fs} Hz, not {SR}")
    return x[:, :2].astype(np.float64)


def xcorr_lag(a, b, lo, hi):
    """the lag L in [lo, hi) at which b[n + L] best matches a[n] (both mono), and the match (normalised)"""
    n = 1 << int(np.ceil(np.log2(len(a) + len(b))))
    c = np.fft.irfft(np.fft.rfft(b, n) * np.conj(np.fft.rfft(a, n)), n)
    lags = np.arange(lo, hi)
    best = lags[np.argmax(c[lags % n])]
    seg = b[max(best, 0):max(best, 0) + len(a)]
    aa = a[:len(seg)] if best >= 0 else a[-best:][:len(seg)]
    den = np.sqrt((aa ** 2).sum() * (seg ** 2).sum()) or 1.0
    return int(best), float((aa * seg).sum() / den)


def align(sim_wav, unit_wav, seconds):
    """the unit's recording against the simulator's render: the offset, the drift, and where they differ"""
    s, u = read_wav(sim_wav).mean(axis=1), read_wav(unit_wav).mean(axis=1)
    if np.abs(u).max() < 64:
        die(f"{unit_wav} is silent: is SETTINGS' AUDIO TO on USB?")
    head = s[:min(len(s), 20 * SR)]
    lag0, m0 = xcorr_lag(head, u[:min(len(u), 40 * SR)], -SR, min(len(u), 20 * SR))
    if m0 < 0.5:
        die(f"the unit's recording does not match the simulator's render (match {m0:.2f}): another build on the "
            "unit, another project in the slot, or the wrong audio input?")
    pts, M = [], SR // 10                            # (the lag of each 5 s window, every 10 s, within 100 ms)
    for t0 in range(0, max(1, int(seconds) - 5), 10):
        a = s[t0 * SR:(t0 + 5) * SR]
        lo = lag0 + t0 * SR - M
        if np.abs(a).max() < 64 or lo < 0 or lo + len(a) + 2 * M > len(u):
            continue
        lag, m = xcorr_lag(a, u[lo:lo + len(a) + 2 * M], 0, 2 * M + 1)
        if m > 0.8:
            pts.append((t0, lo + lag - t0 * SR))
    slope = 0.0
    if len(pts) >= 3:
        t, l = np.array(pts, float).T
        slope = float(np.polyfit(t * SR, l, 1)[0])
    differ = []
    for t0 in range(int(seconds)):                   # (each second, at the drift's lag)
        a = s[t0 * SR:(t0 + 1) * SR]
        g = lag0 + int(round(t0 * SR * (1 + slope)))
        b = u[g:g + len(a)] if g >= 0 else None
        if b is None or len(b) < len(a) or np.abs(a).max() < 64:
            continue
        den = np.sqrt((a ** 2).sum() * (b ** 2).sum()) or 1.0
        if (a * b).sum() / den < 0.9:
            differ.append(t0)
    return {"offset_samples": lag0, "match": round(m0, 3), "drift_ppm": round(slope * 1e6, 1), "differ_s": differ}


def unit_audio(unit_wav, al, seconds, out):
    """the unit's master from the offset on, as long as the video (silence before it if the offset is negative)"""
    u = read_wav(unit_wav)
    n = int(round(seconds * SR * (1 + al["drift_ppm"] * 1e-6)))
    g = al["offset_samples"]
    pad = np.zeros((max(0, -g), 2))
    y = np.concatenate([pad, u[max(0, g):]])[:n]
    y = np.concatenate([y, np.zeros((n - len(y), 2))]).astype(np.int16)
    with wave.open(str(out), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(y.tobytes())


# ------------------------------------------------------------- the video ---
def compose(pages, work, audio, al, fps, out):
    n = len(pages)
    cols = 1 if n == 1 else 2 if n <= 4 else 3
    rows = (n + cols - 1) // cols
    cell = 2 * W
    width = cols * cell
    inputs, filt = [], []
    for i in range(n):
        inputs += ["-i", str(work / f"page{i}.mkv")]
        filt.append(f"[{i}:v]scale={cell}:{cell}:flags=neighbor[p{i}]")
    pts = 1 + al["drift_ppm"] * 1e-6                 # (the screens on the unit's clock: its audio is never touched)
    if n == 1:
        grid = "[p0]"
    else:
        lay = "|".join(f"{(i % cols) * cell}_{(i // cols) * cell}" for i in range(n))
        filt.append("".join(f"[p{i}]" for i in range(n)) + f"xstack=inputs={n}:layout={lay}:fill=black[g0]")
        grid = "[g0]"
    filt.append(f"{grid}pad={width}:{rows * cell}:0:0:black,setpts=PTS*{pts:.9f}[v]")
    cmd = (["ffmpeg", "-loglevel", "error", "-y"] + inputs + ["-i", str(audio),
           "-filter_complex", ";".join(filt), "-map", "[v]", "-map", f"{n}:a", "-r", str(fps), "-c:v", "libx264",
           "-preset", "slow", "-crf", "16", "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "256k", "-shortest",
           "-movflags", "+faststart", str(out)])
    if subprocess.run(cmd).returncode:
        die("ffmpeg could not compose the video")


# ------------------------------------------------------------------ main ---
def parse_args(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("scores", nargs="*", help="score files: each a .py making one songkit.Song")
    ap.add_argument("--pages", default="steps", help="the pages, comma-separated (default: steps)")
    ap.add_argument("--take", help="a take's directory from an earlier run: no unit needed")
    ap.add_argument("--song", action="append", help="with --take: only this song (by name; again for more)")
    ap.add_argument("-o", "--out", help="the directory for the videos (default: the take's)")
    ap.add_argument("--fps", type=int, default=30)
    ap.add_argument("--port", help="the FM-1's MIDI port (default: found)")
    ap.add_argument("--seconds", type=int, help="each song's length (default: the simulator's, the transport's stop)")
    ap.add_argument("--tail", type=float, default=3.0, help="seconds after the song's end (its reverb's tail)")
    ap.add_argument("--cap", type=int, default=900, help="the longest song looked for, seconds")
    ap.add_argument("--no-verify", action="store_true", help="no backups before and after to compare")
    ap.add_argument("--no-build", action="store_true", help="use the simulator as built")
    return ap.parse_args(argv)


def record(*songs, pages="steps", **opts):
    """songkit.Song objects on the attached FM-1, each as a video: their paths (opts: parse_args's, by name)"""
    a = parse_args([])
    a.pages = ",".join(pages) if isinstance(pages, (list, tuple)) else pages
    for k, v in opts.items():
        setattr(a, k, v)
    return run(a, list(songs))


def run(a, songs):
    sys.stdout.reconfigure(line_buffering=True)
    pages = parse_pages(a.pages)
    for tool in ("ffmpeg", "sox"):
        if not shutil.which(tool):
            die(f"{tool} is needed", 2)
    if not a.no_build:
        print("song_video: building the host simulator")
        env = dict(os.environ, PYTHON=os.environ.get("HOST_PYTHON", str(WS / "tools/py-raqm.sh")))
        if subprocess.run(["sh", "tools/build.sh", "--host"], cwd=ROOT, env=env, stdout=subprocess.DEVNULL).returncode:
            die("the host simulator did not build")
    if a.take:
        take = Path(a.take).resolve()
        info = json.loads((take / "take.json").read_text())["songs"]
        names = a.song or list(info)
        missing = [n for n in names if n not in info]
        if missing:
            die(f"{take} has no song {missing[0]!r} (it has: {', '.join(info)})", 2)
    else:
        if not songs:
            die("give score files (a new take on the unit) or --take DIR (an earlier one)", 2)
        take = ROOT / "build/video" / f"take-{datetime.datetime.now():%Y%m%dT%H%M%S}"
        take.mkdir(parents=True)
        print(f"song_video: {', '.join(s.name for s in songs)} on the unit, into {take}")
        unit_take(a, songs, take)
        info = json.loads((take / "take.json").read_text())["songs"]
        names = [s.name for s in songs]
    commit = subprocess.run(["git", "rev-parse", "--short=8", "HEAD"], cwd=ROOT, capture_output=True,
                            text=True).stdout.strip()
    if subprocess.run(["git", "diff", "--quiet", "HEAD", "--", "app", "base"], cwd=ROOT).returncode:
        commit += " (edited)"
    return [render(a, pages, take, n, info[n], commit) for n in names]


def render(a, pages, take, name, song, commit):
    if "store" not in song:
        die(f"{name}: this take is from before the audition (its songs sat in slots of a restored store): record it "
            "again")
    store = take / song["store"]
    seconds = song["seconds"] + a.tail
    label = f"{name}-" + re.sub(r"[^a-z0-9]+", "_", a.pages.lower()).strip("_")
    work = take / ("render-" + label)
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir()
    print(f"song_video: {name}, {len(pages)} page(s) in the simulator, {seconds:.0f} s at {a.fps} fps")
    wavs = [None] * len(pages)
    errs = []

    def one(i):
        try:
            wavs[i] = render_page(i, pages[i], store, seconds, a.fps, work)
        except SystemExit as e:
            errs.append(e)
    ths = [threading.Thread(target=one, args=(i,)) for i in range(len(pages))]
    for th in ths:
        th.start()
    for th in ths:
        th.join()
    if errs:
        raise errs[0]
    ref = wavs[0].read_bytes()
    if any(w.read_bytes() != ref for w in wavs[1:]):
        die("the simulators' renders differ between pages: moving to a page changed the song")
    rec = take / f"{name}.wav"
    al = align(wavs[0], rec, song["seconds"])
    audio = work / "unit_aligned.wav"
    unit_audio(rec, al, seconds, audio)
    out = (Path(a.out).resolve() if a.out else take) / f"{label}.mp4"
    out.parent.mkdir(parents=True, exist_ok=True)
    compose(pages, work, audio, al, a.fps, out)
    report = {"video": str(out), "song": name, "pages": [p["spec"] for p in pages], "seconds": seconds,
              "simulator": commit, "glitches": song.get("glitches"), **al}
    (work / "report.json").write_text(json.dumps(report, indent=1) + "\n")
    print(f"song_video: {out}")
    print(f"  lined up at {al['offset_samples']} samples (match {al['match']}), "
          f"the unit's clock {al['drift_ppm']:+} ppm")
    print(f"  the unit's breaks: {song.get('glitches') or '-'}")
    if al["differ_s"]:
        print(f"  the unit's sound departs from the simulator's at {len(al['differ_s'])} s: "
              + " ".join(str(t) for t in al["differ_s"][:40]) + (" ..." if len(al["differ_s"]) > 40 else ""))
    else:
        print("  the unit's sound matches the simulator's throughout")
    return out


def main():
    a = parse_args()
    if a.take and a.scores:
        die("score files make a new take; --take renders an earlier one: not both", 2)
    if a.song and not a.take:
        die("--song picks from a --take", 2)
    run(a, [load_score(p) for p in a.scores])


if __name__ == "__main__":
    main()
