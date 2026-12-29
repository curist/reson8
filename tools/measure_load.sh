#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Measure LOOM-8's audio load on an attached FM-1, as the Status page reads it (GLO, SELECT to Status; the screen
# reader says "audio load N percent, voices N[ of M][, saws N], peak N percent, guard trips N, dropouts N"),
# driving the FM-1 over USB-MIDI with fm1-base's tools/fm1_remote.py (its remote control and the screen reader's
# channel). Nothing is flashed or saved.
#
#   tools/measure_load.sh [--prepared] [--port NAME] [--label NAME] [--only engines|kit|stacked|kits|session|busy|sixteen|chordstart] [--tempos 120,180] [--seconds 60] [--minutes N] [--kit NAME] [--engines NAME,NAME..] [--engine16 NAME] [--sound16 NAME] [--x1 NAME] [--x2 N|NAME] [--air N] [--pick N] [--quick] [--felt] [--fail-drops N] [--bt-audio keep]
#
# --sound16 NAME: the preset the <engine> xN, sixteen and chordstart cases load for their engine (default SOUND16's:
# grand, e-piano, reed, frames, moon; h1's KNOT by a second run, --engine16 h1 --sound16 pure); e.g. --engine16 pulse
# --sound16 "pad max" on an XY_PADMAX=1 build (the pulse pad's spec §6.3).
# --sound16 "A,B@X2,..": --only sixteen measures each in turn on the same four tracks (built once; the rest only change
# the preset, poly and X2: minutes faster a sound), each row named "<case> <sound>"; NAME@X2 sets that sound's X2.
# --x1 NAME: --only sixteen sets h1's instrument after the preset, before --x2.
# --x2 N|NAME: --only sixteen then sets the Engine page's KNOB 2 (h1's `algo`) on each track after its preset, by name
# or by X2 position (0 the first): an algorithm with no preset of its own, e.g. --engine16 h1 --sound16 moon --x2 2
# (TIDE's ECLIPSE on moon's knobs; X2 keeps E1..E4).
# --air N: --only sixteen then sets the Sub page's KNOB 1 (VOX's `air`, 0..127) on each track after its preset and --x1.
# --pick N: --only sixteen and chordstart then set the Sub page's KNOB 2 (the guitars' `pick`, -64..+63 as shown, 0 the
# clean centre) on each track after its preset, e.g. --sound16 steel --pick 63. A preset alone measures clean attacks.
# --bt-audio keep (the default; `off` and `on` stop the run): Bluetooth audio's state is AUDIO TO's (SETTINGS, the unit), and
# the app owns the radio, so the remote `bta` command would fight it: set AUDIO TO on the unit before a run (BT costs audio
# load, about 2-4 points on sixteen h1 voices, 2026-11-26; FM-1 or USB leave the radio off). keep: neither set
# nor checked.
# --prepared --only busy uses a loaded tools/demos/busy_project.py project and leaves it loaded. --felt adds felt on T2
# (4-note chords on the half bars). A busy tempo with a guard trip or --fail-drops (5) dropouts skips the faster ones.
# Otherwise it starts a NEW PROJECT itself (HOME, SEL: the current one is lost, unsaved) and ends on another. The cases:
#   idle                       stopped, nothing held
#   <engine> xN                N keys held (1, 3, 6) on T3: hybrid (grand), pm (e-piano), pulse (reed), each sound
#                              loaded by name (SOUND16), set to poly
#   kit playing                a beat written on T1's empty pattern 1 (kick, snare, hats), playing
#   kit + hybrid x6            the beat and six hybrid voices (grand)
#   kit + hybrid x3            the beat and three
#   --only stacked             (local fork) the kit's beat, then pm and the pulse in 16ths on T3 and T4, the hybrid held
#                              on T5, one after another
# The removed engines' cases went with them (cane, voile, sample, slice: 2026-11-17), --only stress (cane's bell,
# voile's sub) and --only busy's --heavy (cane's bell) too. Where a workload had one on a track it has a current engine
# now, on its measured sound (SOUND16): cane's chords pm, voile's notes and pads the pulse. Rows named after a removed
# engine in an older build/measure_load.csv are not the same workload.
# Each case waits for the load's average to settle, then reads it four times: the load is their median, the peak
# the highest the page showed meanwhile, the voices the most, the saws the fewest; a case that holds fewer voices
# than it wanted is flagged (and tried once more). The keys are released a frame at a time (fm1_remote's
# release-all can lose its keys frame: a key then stays down, and its next press sounds nothing: the old 0-voice
# rows). The crash log is read after each block (a crash stops the run). A table is printed and appended to build/measure_load.csv with the label (the
# firmware), so builds can be compared:
#   ./build.sh && python3 base/tools/fm1_install.py build/app/reson8.fwsc --yes && tools/measure_load.sh --label default
# FM1_REMOTE: the path of fm1_remote.py (default base/tools/fm1_remote.py); needs mido + python-rtmidi.
set -eu
cd "$(dirname "$0")/.."
PY="${PYTHON:-python3}"
REMOTE="${FM1_REMOTE:-base/tools/fm1_remote.py}"
[ -f "$REMOTE" ] || { echo "measure_load: no $REMOTE (set FM1_REMOTE)"; exit 1; }
mkdir -p build
exec "$PY" - "$REMOTE" "$@" <<'PY'
import csv, os, re, statistics, sys, time
sys.path.insert(0, os.path.join(os.getcwd(), "tools"))
remote = sys.argv[1]
sys.path.insert(0, os.path.dirname(os.path.abspath(remote)))
import fm1_remote as fr  # noqa: E402

args = sys.argv[2:]
import faulthandler
faulthandler.dump_traceback_later(int(os.environ.get("MEASURE_WATCHDOG", "1500")), exit=True)   # (a stall says where)
def opt(name, default=None):
    return args[args.index(name) + 1] if name in args else default
label = opt("--label", time.strftime("%Y-%m-%d %H:%M"))
only = opt("--only")
prepared = "--prepared" in args
if prepared and only != "busy":
    raise SystemExit("--prepared is only supported with --only busy")
quick = "--quick" in args
pick = opt("--engines")
engine16 = opt("--engine16", "hybrid")           # (--only sixteen: the engine its four tracks play, its first sound)
# (every case that has tempos and a measurement window reads these here: a case must not define what another case's
# body did, which is how --only sixteen once ran with no tempos at all and aborted after writing the workload)
tempos = [int(t) for t in opt("--tempos", "120,180").split(",")]
secs_run = float(opt("--seconds", "60"))         # the measurement window, seconds
bt_audio = opt("--bt-audio", "keep")
if bt_audio in ("off", "on"):
    raise SystemExit("measure_load: set AUDIO TO on the unit (SETTINGS): the app owns Bluetooth audio's radio")
if bt_audio != "keep":
    raise SystemExit(f"measure_load: --bt-audio keep, not {bt_audio!r}")
fail_drops = int(opt("--fail-drops", "5"))       # a tempo with a guard trip or this many dropouts ends the run
WHITE_K = [0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26]
BLACK_K = [1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25]
CHORD = [WHITE_K[i] for i in (1, 3, 5, 7, 9, 11)]          # G3 B3 D4 F4 A4 C5: six keys a third apart
EG = ["midi", "kit", "hybrid", "pm", "pulse", "lofi", "vox", "frames", "h1"]   # the engines as SEL's list offers them: the
                                                                      # picker's number order (synth.h EG_OFFERED)
NAMES = {"inst": ["tide", "knot", "pip", "lava", "turbo", "koi", "urchin", "ink", "haunt",
                  "orbit"],
         "algo": {"tide": ["moon", "sun", "eclipse", "aurora", "storm", "comet", "abyss"],   # (h1's X2, app/dsp/h1)
                  "knot": ["pure", "bell", "glass", "organ", "gong", "box", "chime", "void"],
                  "pip": ["pulse", "stairs", "pwm", "triad", "leap", "wave", "noise", "duo"],
                  "lava": ["molten", "acid", "square", "growl", "reed", "hollow", "shred", "quake", "hoover"],
                  "turbo": ["cruise", "keys", "slap", "brass", "mall", "lead", "arcade", "night"],
                  "koi": ["pan", "tongue", "kalimba", "marimba", "drops", "gamelan", "bowl", "rain"],
                  "urchin": ["keys", "bell", "bass", "brass", "organ", "glass", "metal", "chaos"],
                  "ink": ["brush", "reed", "flute", "erhu", "whistle", "theremin", "fuzz", "glitch"],
                  "haunt": ["seance", "crypt", "wraith", "static", "choir", "bells", "deep", "void"],
                  "orbit": ["nebula", "drift", "pulsar", "comet", "quasar", "radio", "warp", "hole"]},
         "mode": ["one-shot", "loop", "reverse", "ping-pong"]}
# (case name, engine, knob settings on the Engine page [(encoder, knob, value)], voice cap); a ("PRESET", NAME, 0)
# setting: the preset NAME from SEL's PRESET row. Each case names its sound: a new project draws a random band
# (tools/bands.py) and engine() keeps a track's sound when the engine is already the one asked for, so a case that did
# not load its sound would measure whatever the draw left (2026-11-18; the removed engines' cases went then too)
SOUND16 = {"hybrid": "grand", "pm": "e-piano", "pulse": "reed", "frames": "frames", "h1": "moon",
           "vox": "aah pad"}   # (each engine's measured
# sound: here, sixteen, chordstart; frames' is its first preset, and a new project's draw would not stand in for it)
sound16 = opt("--sound16")                         # (--sound16 NAME: that preset instead, for every engine16 case)
x1 = opt("--x1")
x2 = opt("--x2")                                   # (--only sixteen: KNOB 2 after the preset, a name or a position)
air = opt("--air")                                  # (--only sixteen: the Sub page's KNOB 1, VOX's air, 0..127)
if air is not None:
    air = int(air)
pick_at = opt("--pick")                             # (--only sixteen, chordstart: the Sub page's KNOB 2, the guitars' pick)
if pick_at is not None:
    pick_at = int(pick_at)
# (--only sixteen: a comma list, each NAME or NAME@X2, measured one after another on the same four tracks: the first
# builds them, the rest only load their preset, poly and X2, as the pattern and the tempo are not the sound's)
SOUNDS16 = [(n.partition("@")[0].strip(), n.partition("@")[2].strip() or x2) for n in sound16.split(",")] \
    if sound16 else []
if SOUNDS16:
    SOUND16[engine16] = SOUNDS16[0][0]
ENGINES = [(e, e, [("PRESET", SOUND16[e], 0)], 6) for e in ("hybrid", "pm", "pulse")]   # (no per-engine pool: six sound)
if pick:
    want = pick.split(",")
    ENGINES = [e for e in ENGINES if e[1] in want or e[0] in want]

d = fr.FM1(opt("--port"))
rows = []


def run(*cmds):
    d.run([str(c) for c in cmds])


def where():
    """what the screen says (the screen reader's 'where am I'); the Status page's peak is then reset"""
    for _ in range(4):
        d.sysex(fr.SR + [1, 1])
        time.sleep(0.2)
        for _ in d.inp.iter_pending():
            pass
        d.sysex(fr.SR + [3])
        s = " ".join(f[2:].decode("latin1", "replace") for f in d.frames(fr.SR, 0.8, until=lambda f: f[:2] == b"\x10\x00")
                     if f and f[0] == 16)
        # A dropped first frame can leave only "SELECT: page."; that is not a page read.
        # Debug must also include its counters before a measurement is accepted.
        complete_debug = re.search(r"audio load \d+ percent.*guard trips \d+.*dropouts \d+", s)
        if re.search(r"\bpage \d+ of \d+", s) and (not s.startswith("Debug,") or complete_debug):
            return s
        if " list." in s or "?" in s:
            return s
    return s


def bta_state():
    """Bluetooth audio's state word (device/bt_own_audio.c bta_frame: off, paging, linked, streaming ...); '' unanswered"""
    for _ in range(3):
        d.sysex(fr.LA + [fr.BTA_OP["status"]])
        got = [f[1:].decode("latin1", "replace") for f in d.frames(fr.LA, 3.0, until=lambda f: f[:1] == b"\x11")
               if f[:1] == b"\x10"]
        if got:
            return got[0].split()[0]
    return ""


def bta_ok(st):
    return bt_audio == "keep" or st == ("streaming" if bt_audio == "on" else "off")


def bta_send(op, *data):
    """one command, its end frame drained (else the next status read can stop on it and come back empty)"""
    d.sysex(fr.LA + [fr.BTA_OP[op], *data])
    d.frames(fr.LA, 3.0, until=lambda f: f[:1] == b"\x11")


def bta_set():
    """Bluetooth audio as --bt-audio asks: off; or on and the remembered device 0 reconnected, until it streams"""
    if bt_audio == "keep":
        return "not set (keep)"
    st = bta_state()
    if bta_ok(st):
        return st
    if bt_audio == "off":
        bta_send("off")
    else:
        bta_send("on")
        bta_send("connect", 0)
    for _ in range(20):
        time.sleep(1.0)
        st = bta_state()
        if bta_ok(st):
            return st
    raise SystemExit(f"measure_load: Bluetooth audio is {st or 'unanswered'}, --bt-audio {bt_audio} asked")


def crash_log():
    d.sysex(fr.LG)
    return [f.decode("latin1", "replace") for f in d.frames(fr.LG, 2.0, until=lambda f: f == b"end") if f != b"end"]


LOG0 = None


def log_ok(block):
    """no new crash since the run began (the record survives restarts and a reflash: its first lines are compared)"""
    global LOG0
    got = crash_log()
    for _ in range(3):                         # (a lost answer reads empty: ask again rather than call it a change)
        if got:
            break
        time.sleep(0.5)
        got = crash_log()
    if LOG0 is None:
        LOG0 = got[:2]
    if got[:2] == LOG0:
        st = bta_state() if bt_audio != "keep" else "not checked"
        if st and not bta_ok(st):                # (the measurement's condition changed under it: not comparable; an
                                                 # unanswered read is a lost answer, not a change)
            print(f"  !! {block}: Bluetooth audio is {st or 'unanswered'}, --bt-audio {bt_audio} was set")
            finish()
            raise SystemExit("measure_load: Bluetooth audio changed during the run: stopped")
        print(f"  [{block}: {'no crash recorded' if got[:1] == ['no crash recorded'] else 'no new crash'}, "
              f"BT audio {st or 'unanswered'}]")
        for g in got:                            # (fm1-base rated-320 aprof: the audio interrupt's pieces since the
            if g.startswith(("aud ", "ring ")):  # last read, which this read clears; the output ring's line)
                print(f"  {'':30} {g}")
        return
    print(f"  !! {block}: the log says:")
    for g in got:
        print("     ", g)
    finish()
    raise SystemExit("measure_load: a crash was recorded: stopped (reflash, check Setup's CORES)")


def num(text, name):
    m = re.search(r"\b%s ([-+]?\d+)" % re.escape(name), text)   # (a bipolar knob shows +N)
    return int(m.group(1)) if m else None


def word(text, name):
    m = re.search(r"\b%s ([a-z0-9-]+)" % re.escape(name), text)
    return m.group(1) if m else None


def set_knob(enc, name, want):
    """turn a knob a detent at a time until the screen says NAME WANT (a number, or a name in NAMES)"""
    for _ in range(140):
        s = where()
        if isinstance(want, int):
            now = num(s, name)
            if now is None:
                raise SystemExit(f"measure_load: no '{name}' on the screen: {s!r}")
            if now == want:
                return
            diff = want - now                 # (big steps while far, single detents near: a knob may accelerate)
            run("turn", enc, diff if abs(diff) <= 2 else (1 if diff > 0 else -1) * min(abs(diff) // 2, 8), "wait", 150)
        else:
            now = word(s, name)
            names = NAMES[name]
            if isinstance(names, dict):       # (by the engine's names: the one holding what it reads now)
                names = next((v for v in names.values() if now in v and want in v), [])
            if now == want:
                return
            if now not in names:
                raise SystemExit(f"measure_load: '{name}' reads {now!r}: {s!r}")
            run("turn", enc, 1 if names.index(want) > names.index(now) else -1, "wait", 120)
    raise SystemExit(f"measure_load: {name} did not reach {want}")


def set_x2(want):
    """the Engine page's KNOB 2 (h1's algo) to WANT: a name, or a position in the list holding what it reads now"""
    s = on_edit()
    if want.isdigit():
        now = word(s, "algo")
        names = next((v for v in NAMES["algo"].values() if now in v), None)
        if names is None or int(want) >= len(names):
            raise SystemExit(f"measure_load: no X2 position {want} for algo {now!r}: {s!r}")
        want = names[int(want)]
    set_knob("K2", "algo", want)


def on_edit():
    """the Engine page (EDIT's first)"""
    for _ in range(4):
        s = where()
        if s.startswith("Engine, page 1"):
            return s
        run("tap", "HOME" if " list." in s else "EDIT", "wait", 350)
    raise SystemExit(f"measure_load: not on Engine: {where()!r}")


def on_env():
    """the Amp Env page (ENV's first: attack, decay, sustain, release on K1..K4)"""
    for _ in range(4):
        s = where()
        if s.startswith("Amp Env, page 1"):
            return s
        run("tap", "HOME" if " list." in s else "ENV", "wait", 350)
    raise SystemExit(f"measure_load: not on Amp Env: {where()!r}")


def on_sub():
    """the Sub page (EDIT's fourth: Notes, Output and Sub after Engine, three SELECT turns)"""
    on_edit()
    for _ in range(3):
        run("turn", "SELECT", 1, "wait", 350)
    s = where()
    if not s.startswith("Sub"):
        raise SystemExit(f"measure_load: not on Sub: {s!r}")
    return s


def set_air(want):
    """VOX's air: the Sub page's KNOB 1, to the byte WANT (0..127)"""
    on_sub()
    set_knob("K1", "air", want)


def set_pick(want):
    """the guitars' pick: the Sub page's KNOB 2, to WANT as shown (-64..+63), read back"""
    on_sub()
    set_knob("K2", "pick", want)
    if num(where(), "pick") != want:
        raise SystemExit(f"measure_load: pick did not stay at {want}: {where()!r}")


def track(t):
    """select track t (1..8) on its Engine page (from a named track past T8, COND or THROW: down)"""
    for _ in range(14):
        s = where()
        if not re.search(r"\bT(\d+) ", s) and re.search(r"\b(COND|THROW|FX (?:1|2|II?))\b", s):
            run("turn", "ALGO", -1, "wait", 300)
            continue
        s = on_edit()
        m = re.search(r"\bT(\d+) ", s)
        if m and int(m.group(1)) == t:
            return
        cur = int(m.group(1)) if m else 0
        run("turn", "ALGO", 1 if cur < t else -1, "wait", 300)
    raise SystemExit(f"measure_load: could not select T{t}")


def engine(name, tries=2, reset=False):
    """the selected track's engine from SEL's list (it loads the engine's first sound); a SEL the FM-1 missed: once more"""
    s = on_edit()
    if word(s, "engine") == name and not reset:
        return
    for _ in range(3):                           # (a tap can be missed: the list open first)
        run("tap", "SEL", "wait", 400)
        if " list." in where():
            break
    for way in [1] * 14 + [-1] * 14:             # (the list's ENGINE row: the list may open on any row, so down, then up)
        if word(where(), "ENGINE") is not None:
            break
        run("turn", "SELECT", way, "wait", 150)
    for _ in range(20):
        s = where()
        now = word(s, "ENGINE")
        if now is None:
            raise SystemExit(f"measure_load: no ENGINE in the list: {s!r}")
        if now == name:
            break
        run("turn", "ALGO", 1 if EG.index(name) > EG.index(now) else -1, "wait", 150)
    run("press", "SEL", "wait", 250, "release", "SEL", "wait", 700)
    if word(on_edit(), "engine") != name:
        if tries > 1:
            print(f"  (the engine is not {name} yet: once more)")
            return engine(name, tries - 1, reset)
        raise SystemExit(f"measure_load: the engine is not {name}: {where()!r}")


def synth(eng):
    """the selected track's engine ENG on its measured sound (SOUND16), poly: a case names its sound (a new project
    draws a random band, and engine() keeps a track's sound when its engine is already the one asked for)"""
    engine(eng)
    mode_poly()
    preset(SOUND16[eng])
    mode_poly()


def preset(name):
    """the selected track's sound: preset NAME, from SEL's PRESET row (its list over every preset; ALGO from the
    track's own)"""
    on_edit()
    run("tap", "SEL", "wait", 400)
    for way in [1] * 14 + [-1] * 14:             # (the list opens on ENGINE, its PRESET row below it: down, then up)
        if re.search(r"\bPRESET ", where()):
            break
        run("turn", "SELECT", way, "wait", 150)
    for d in [1] * 30 + [-1] * 260:              # (an engine's presets follow its first: forward, else all the way back)
        if f"PRESET {name}," in where():
            break
        run("turn", "ALGO", d, "wait", 120)
    else:
        raise SystemExit(f"measure_load: no preset {name}: {where()!r}")
    run("tap", "SEL", "wait", 700)
    on_edit()


def mode_poly():
    """the track's voice mode to poly (Notes page, KNOB 1)"""
    on_edit()
    for n in range(1, 4):                        # (not always the second page)
        run("turn", "SELECT", 1, "wait", 350)
        if where().startswith("Notes"):
            break
    for _ in range(4):
        s = where()
        if not s.startswith("Notes"):
            raise SystemExit(f"measure_load: not on Notes: {s!r}")
        if "mode poly" in s:
            break
        run("turn", "K1", -1, "wait", 250)
    for _ in range(n):                           # (one detent a turn: a turn of two can move one page)
        run("turn", "SELECT", -1, "wait", 350)


GLO = ["Mix", "FX 1", "FX 2", "Master EQ", "Master FX", "Master Filter", "Master Out", "LFO", "Debug"]   # (app/pages/ GLP)


def glo(page):
    """GLO's page PAGE ("Mix", "Master EQ", "Debug" ...)"""
    s = where()
    for _ in range(3):                       # (a tap can be missed)
        if s.split(",")[0] in GLO and " list." not in s:
            break
        run("tap", "HOME" if " list." in s else "GLO", "wait", 400)
        s = where()
    for _ in range(16):                      # (the screen reader can lag a turn: more tries, and the last one looked at)
        if s.startswith(page + ","):
            return s
        m = re.search(r"page (\d) of (\d)", s)
        cur, n = (int(m.group(1)), int(m.group(2))) if m else (1, len(GLO))
        ahead = (GLO.index(page) + 1 - cur) % n   # (GLO's pages wrap: Debug is one turn left of Mix)
        run("turn", "SELECT", 1 if ahead <= n - ahead else -1, "wait", 300)
        s = where()
    if s.startswith(page + ","):
        return s
    raise SystemExit(f"measure_load: no GLO page {page}: {s!r}")


def status(): return glo("Debug")


def settings(row):
    """SETTINGS (GLO's SEL list, every GLO page; the Setup page left GLO's row, LOOM 8965f3a1) at its row ROW: what the
    screen reader says there. The list stays open: GLO closes it"""
    glo("Mix")
    run("tap", "SEL", "wait", 400, "turn", "SELECT", -20, "wait", 300)   # (the list's top: PROJECTS, then SETTINGS)
    s = where()
    for _ in range(4):
        if "Settings" in s:
            break
        run("turn", "SELECT", 1, "wait", 200)
        s = where()
    run("tap", "SEL", "wait", 400)
    s = where()
    for _ in range(12):
        if row in s:
            return s
        run("turn", "SELECT", 1, "wait", 200)
        s = where()
    raise SystemExit(f"measure_load: no {row} in SETTINGS: {s!r}")


def audio_to_line():
    s = settings("AUDIO TO")
    run("tap", "GLO", "wait", 400)
    return s


def arrange():
    """HOME's Arrange page, where KNOB 1 is the tempo (whole BPM) since GLO's Tempo page left (e12c171a)"""
    s = where()
    for _ in range(3):                       # (a tap can be missed; HOME again from Song is Arrange)
        if s.startswith("Arrange,"):
            return s
        run("tap", "HOME", "wait", 400)
        s = where()
    if s.startswith("Arrange,"):
        return s
    raise SystemExit(f"measure_load: no Arrange page: {s!r}")


def new_project():
    if " list" in where():                       # (a list left open: closed)
        run("tap", "HOME", "wait", 300)
    arrange()                                    # (HOME's list opens on Arrange, and NEW PROJECT stays there)
    run("tap", "SEL", "wait", 400)               # (HOME's list since LOOM-8's reworked lists)
    list_top()                                  # (it reopens on the row it was left on: NEW PROJECT is at the top half)
    for _ in range(30):
        s = where()
        if "NEW PROJECT" in s:
            break
        run("turn", "SELECT", 1, "wait", 200)
    run("tap", "SEL", "wait", 400)
    if "NEW PROJECT?" not in where():
        raise SystemExit("measure_load: no NEW PROJECT? question")
    run("tap", "SEL", "wait", 800)


LAST = {}                                        # (the last read's details, for a case that needs the series)


def read_status(name, want=None, want_all=False):
    status()
    time.sleep(2.0 if not quick else 1.0)    # the load's average settles
    where()                                  # (the peak from here on)
    loads, peaks, voices, saws, s = [], [], [], [], ""
    for _ in range(4 if not quick else 2):
        time.sleep(0.6)
        s = where()
        m = re.search(r"audio load (\d+) percent, voices (\d+)", s)
        if not m:
            raise SystemExit(f"measure_load: not on Status: {s!r}")
        loads.append(int(m.group(1)))
        voices.append(int(m.group(2)))
        peaks.append(num(s, "peak") or 0)
        saws.append(num(s, "saws") or 9)
    load, v, pk, sw = statistics.median(loads), max(voices), max(peaks), min(saws)
    m = re.search(r"voices \d+ of (\d+)", s)
    of, guard, drop = int(m.group(1)) if m else None, num(s, "trips"), num(s, "dropouts")
    LAST.update(reads=voices, min=min(voices), max=v, load=load, peak=pk, guard=guard, drop=drop)
    rows.append((name, load, pk, v, sw, of or 16, guard, drop))
    # (want_all: the count must hold in EVERY read, not just the best of them: one lucky sample would pass otherwise)
    short = min(voices) != want if want_all else v != want
    flag = f"   ! wanted {want} voices" + (" in every read" if want_all else "") if want is not None and short else ""
    print(f"  {name:<30} load {load:>5.1f} %  peak {pk:>3} %  voices {v:>2}{'' if of is None else ' of %d' % of}"
          f"{'' if sw == 9 else '  saws %d' % sw}  guard {guard} drop {drop}  (reads {loads}){flag}")
    return v


def hold(keys):
    for k in keys:
        run("key", k, "down")
    time.sleep(0.4)


def release_all(settle=True):
    """every key up; then (on Status) until no voice sounds (the release tails)"""
    d.btn = d.keys = 0                       # (fm1_remote's release-all sends its three frames back to back, and
    for f in (d.buttons, d.keys_send, lambda: d.sysex(fr.LC + [4, 4097 & 0x7F, 4097 >> 7])):   # the FM-1 can
        f()                                  # miss one: the keys then stay down, and the next press of one of
        time.sleep(0.08)                     # them is no press at all)
    time.sleep(0.2)
    if not settle:
        return
    status()
    for _ in range(20):
        if num(where(), "voices") == 0:
            return
        time.sleep(0.5)
    print("  ! voices still sounding after 10 s")


def split(name, secs=4.0):
    """the cores' shares over SECS (perf_read): the first core's render and what is not the render (Bluetooth's
    encoder, the interrupts: the load's rest), the second core's job, the first's wait for it"""
    import perf_read as pr  # noqa: E402  (tools/: the stages, the cores' split)
    a = pr.snap(d)
    time.sleep(secs)
    x = pr.diff(a, pr.snap(d))
    st = x["stage"]
    rest = x["load"] - st["all"]
    print(f"  {'':30} core 0: render {st['all']:.1f} (voices {st['synth0']:.1f}, drums {st['drum']:.1f}, "
          f"seq {st['seq']:.1f}, wait {st['wait']:.1f}), outside the render {rest:.1f} | core 1: {st['synth1']:.1f}"
          f" | worst block {x['worst']['all']:.0f}")
    print(f"  {'':30} stages: " + " ".join(f"{k} {v:.1f}" for k, v in st.items() if k != "subs" and v >= 0.1)
          + f" | subs/blk {st['subs']:.1f}")


def eng_split(name, secs=3.0):
    """(--eng-split) each engine's render and the voices' chunk work (synth_prof: both cores), % of the time, over SECS;
    on a probe build (XY_VPROF=1) the split of each engine's voice time too (perf_read.vprof, part 7). (Our LOOM fork's
    uncommitted probes answered part 6; in this firmware part 6 is the guard reasons, so it is not read here.)"""
    import perf_read as pr  # noqa: E402
    a = pr.snap(d, reset_worst=False)
    va = pr.ask(d, 7)
    time.sleep(secs)
    b = pr.snap(d, reset_worst=False)
    x = pr.diff(a, b)
    e = {}
    for h in ("eng0", "eng1"):
        for k, v in x[h].items():
            e[k] = e.get(k, 0.0) + v
    print(f"  {'':30} engines ({name}): " + " ".join(f"{k} {v:.1f}" for k, v in sorted(e.items(), key=lambda kv: -kv[1]))
          + f" | synth0 {x['stage']['synth0']:.1f} synth1 {x['stage']['synth1']:.1f}")
    if va:
        print(f"  {'':30} split ({name}): " + pr.vprof_text(pr.vprof_split(va, pr.ask(d, 7), x["frames"])))


def vprof_line(name, secs=10.0):
    """(a probe build, XY_VPROF=1) each engine's voice time split over SECS: the engine, the sub-block set-up, the
    sample loop, a fresh and a held chunk, % of one core (perf_read.vprof); nothing on a build without the probe"""
    import perf_read as pr  # noqa: E402
    sp = pr.vprof(d, secs)
    if sp:
        print(f"  {'':30} split ({name}): " + pr.vprof_text(sp))


def retrig(name, keys, secs=8.0):
    """(--retrig) the chord struck again and again (0.3 s down, 0.2 s up) for SECS: the attacks' load, as eng_split
    reports it, and the slowest block's stages there"""
    import perf_read as pr  # noqa: E402
    mask = 0
    for k in keys:
        mask |= 1 << k
    release_all(False)
    pr.snap(d)                               # (the slowest block from here on)
    a = pr.snap(d, reset_worst=False)
    va = pr.ask(d, 7)                        # (a probe build's split; none otherwise)
    t0 = time.time()
    while time.time() - t0 < secs:
        d.keys = mask
        d.keys_send()
        time.sleep(0.3)
        d.keys = 0
        d.keys_send()
        time.sleep(0.2)
    b = pr.snap(d, reset_worst=False)
    x = pr.diff(a, b)
    e = {}
    for h in ("eng0", "eng1"):
        for k, v in x[h].items():
            e[k] = e.get(k, 0.0) + v
    print(f"  {'':30} retrig ({name}): " + " ".join(f"{k} {v:.1f}" for k, v in sorted(e.items(), key=lambda kv: -kv[1]))
          + f" | synth0 {x['stage']['synth0']:.1f} synth1 {x['stage']['synth1']:.1f} | worst all {x['worst']['all']:.0f}: "
          + " ".join(f"{k} {v:.0f}" for k, v in x["worst"].items() if k not in ("all", "subs") and v >= 1))
    if va:
        print(f"  {'':30} retrig split: " + pr.vprof_text(pr.vprof_split(va, pr.ask(d, 7), x["frames"])))
    release_all()


def slowest(name):
    """the slowest block since the last read (the read resets it): its stages, voices and timeline (perf_read tl_text);
    a single read, no measuring window (so with --no-split too)"""
    import perf_read as pr  # noqa: E402
    x = pr.snap(d)
    wb = 256 / pr.SR * pr.TICK_HZ
    w = {k: (v if k == "subs" else 100.0 * v / wb) for k, v in x["worst"].items()}
    print(f"  {'':30} slowest block ({name}): " + " ".join(f"{k} {v:.1f}" for k, v in w.items() if v >= 0.5 or k == "subs"))
    if x.get("vblk"):
        print(f"  {'':30} its voices: " + pr.vblk_text(x["vblk"]))
    if x.get("tl"):
        print(f"  {'':30} timeline: " + pr.tl_text(x["tl"]))
    g = pr.ask(d, 6)
    print(f"  {'':30} note-start steals {x.get('steals', 'unknown')}")
    if len(g) == 8:
        print(f"  {'':30} guard reasons: dry {g[0]} avg {g[1]}; last trip: load {g[2]} "
              f"avg {g[3] / 256:.2f} ahead {g[4] - 1} run {g[5]} frame {g[6]} steals {g[7]}")


def list_top():
    """the open list's first row: a list reopens on the row it was left on and does not wrap, so a search up and
    down for a row has to start here"""
    for _ in range(30):
        s = where()
        if re.search(r", 1 of \d+", s):
            return s
        run("turn", "SELECT", -1, "wait", 90)
    raise SystemExit(f"measure_load: no list top: {where()!r}")


def pick_kit(name):
    """T1's kit NAME from SEL's KIT row"""
    track(1)
    on_edit()
    run("tap", "SEL", "wait", 400)
    list_top()
    for _ in range(24):
        if re.search(r"\bKIT\b", where()):
            break
        run("turn", "SELECT", 1, "wait", 150)
    for d in [1] * 16 + [-1] * 32:
        if f"KIT {name}," in where() or f"KIT {name}." in where():
            run("tap", "SEL", "wait", 700)
            break
        run("turn", "ALGO", d, "wait", 150)
    else:
        raise SystemExit(f"measure_load: no kit {name}: {where()!r}")
    if " list." in where():
        run("tap", "HOME", "wait", 300)


def counts(cap):
    return sorted({1, 3, 6} | ({cap} if cap < 6 else set()) | ({2} if cap <= 4 else set()))


def stop_playback(assume_running=False):
    s = where()
    if re.search(r"\bplaying, tempo", s) or (assume_running and not re.search(r"\bstopped, tempo", s)):
        run("tap", "PLAY", "wait", 300)


def finish():
    release_all(False)
    stop_playback()
    if not prepared:
        new_project()


BTA0 = bta_set()
print(f"LOOM-8 audio load ({label})" + (f", {engine16} on {sound16!r}" if sound16 else "")
      + (f", X2 {x2}" if x2 else "") + f", BT audio {BTA0}")
for _ in range(4):                             # (an empty first read is a lost answer, not a record: with BT audio
    LOG0 = crash_log()[:2]                     # on, a SysEx answer is sometimes lost; an empty LOG0 made the first
    if LOG0:                                   # full read look like a new crash)
        break
    time.sleep(0.5)
if LOG0[:1] != ["no crash recorded"]:
    print("  (an earlier crash is on record: " + " ".join(LOG0) + ")")
release_all()
if prepared:
    print("  using the loaded offline busy project (no notes written or project created)")
else:
    new_project()
print("  " + audio_to_line()[:90])
release_all()
read_status("idle", 0)
log_ok("idle")

if only in (None, "engines"):
    track(3)
    for name, eng, knobs, cap in ENGINES:
        engine(eng)
        mode_poly()
        for enc, k, v in knobs:
            if enc == "PRESET":
                preset(k)
                mode_poly()
            else:
                set_knob(enc, k, v)
        for n in counts(cap) if not quick else (1, 6):
            on_edit()
            hold(CHORD[:n])
            got = read_status(f"{name} x{n}", min(n, cap))
            if "--eng-split" in args and n == max(counts(cap) if not quick else (1, 6)):
                eng_split(f"{name} x{n}")
            if "--retrig" in args and n == max(counts(cap) if not quick else (1, 6)):
                retrig(f"{name} x{n}", CHORD[:n])
            if got < min(n, cap):
                release_all()                # once more: a key that did not land
                on_edit()
                hold(CHORD[:n])
                read_status(f"{name} x{n} (again)", min(n, cap))
            release_all()
        log_ok(name)

if only in (None, "kit"):
    track(3)
    synth("hybrid")
    track(1)
    run("tap", "SEQ", "wait", 400)
    s = where()
    if "steps on: none" not in s:
        print(f"  ! T1's pattern is not empty: the kit cases are skipped ({s[:80]!r})")
    else:
        for w in (0, 4, 8, 12):
            run("tapkey", WHITE_K[w], "wait", 120)
        run("tapkey", BLACK_K[1], "wait", 200)
        for w in (4, 12):
            run("tapkey", WHITE_K[w], "wait", 120)
        run("tapkey", BLACK_K[2], "wait", 200)
        for w in range(0, 16, 2):
            run("tapkey", WHITE_K[w], "wait", 120)
        run("tap", "PLAY", "wait", 1000)
        read_status("kit playing")
        log_ok("kit")
        track(3)
        hold(CHORD)
        read_status("kit + hybrid x6", 6 + 0)
        release_all()
        time.sleep(2.0)
        track(3)
        hold(CHORD[:3])
        read_status("kit + hybrid x3")
        release_all()
        log_ok("kit + hybrid")
        run("tap", "PLAY", "wait", 300)      # stop

if only == "stacked":                            # (local fork) the engines together over the kit's beat: pm and the
    def steps16(trk):                            # pulse in 16ths on T3 and T4 (written steps), the hybrid held on T5
        track(trk)                               # (a held key's note ends when another track is selected)
        run("tap", "SEQ", "wait", 400)
        if not where().startswith("Steps"):
            raise SystemExit(f"measure_load: not on Steps: {where()!r}")
        for w in range(16):
            run("tapkey", WHITE_K[w], "wait", 120)
    for t, e in ((3, "pm"), (4, "pulse"), (5, "hybrid")):
        track(t)
        synth(e)
    track(1)
    run("tap", "SEQ", "wait", 400)
    if "steps on: none" in where():
        for w in (0, 4, 8, 12):
            run("tapkey", WHITE_K[w], "wait", 120)
        run("tapkey", BLACK_K[1], "wait", 200)
        for w in (4, 12):
            run("tapkey", WHITE_K[w], "wait", 120)
        run("tapkey", BLACK_K[2], "wait", 200)
        for w in range(0, 16, 2):
            run("tapkey", WHITE_K[w], "wait", 120)
    run("tap", "PLAY", "wait", 1000)
    read_status("kit playing (stacked)")
    steps16(3)
    time.sleep(1.0)
    read_status("kit + pm 16ths")
    steps16(4)
    time.sleep(1.0)
    read_status("kit + pm + pulse 16ths")
    track(5)
    on_edit()
    hold(CHORD)
    read_status("kit + pm + pulse 16ths + hybrid x4", 4)
    time.sleep(3.0)
    read_status("stacked, 3 s on")
    split("stacked")
    log_ok("stacked")
    release_all()
    run("tap", "PLAY", "wait", 300)      # stop

if only == "kits":                               # (local fork) each factory kit over one busy beat on T1, its load
                                                 # and where the time goes (split: the cores')
    KITS = ["Loom", "Denim", "Twill", "CR-78"]   # (the default, two older ones, the new one: gen_kits.py)

    status()
    split("idle")
    track(1)
    run("tap", "SEQ", "wait", 400)
    if "steps on: none" not in where():
        raise SystemExit(f"measure_load: T1's pattern is not empty: {where()[:80]!r}")
    for w in (0, 4, 8, 12):                      # the kit block's beat, and hats in 16ths, a fourth and fifth key
        run("tapkey", WHITE_K[w], "wait", 120)   # on the off-beats: busy
    run("tapkey", BLACK_K[1], "wait", 200)
    for w in (4, 12):
        run("tapkey", WHITE_K[w], "wait", 120)
    run("tapkey", BLACK_K[2], "wait", 200)
    for w in range(16):
        run("tapkey", WHITE_K[w], "wait", 120)
    run("tapkey", BLACK_K[3], "wait", 200)
    for w in (2, 6, 10, 14):
        run("tapkey", WHITE_K[w], "wait", 120)
    run("tapkey", BLACK_K[4], "wait", 200)
    for w in (3, 7, 11, 15):
        run("tapkey", WHITE_K[w], "wait", 120)
    run("tap", "PLAY", "wait", 1000)
    for k in KITS:
        pick_kit(k)
        time.sleep(1.0)
        read_status(f"{k} busy beat")
        split(f"{k} busy beat")
        log_ok(k)
    run("tap", "PLAY", "wait", 300)      # stop

# the songs' writing (session, busy): a track's Steps page, a chord written at a step, a beat on T1, the conductor
def steps_on(trk):
    track(trk)
    for _ in range(3):                           # (a tap can be missed: the FM-1 busy streaming)
        run("tap", "SEQ", "wait", 400)
        s = where()
        if s.startswith("Steps"):
            return s
    raise SystemExit(f"measure_load: not on Steps: {s!r}")


def chord(keys, step, length, enter=True):
    """on Steps: the chord entered (SEQ held, its keys held together, let go: it stays the track's chord until another
    is entered, so ENTER False skips it), the step tapped (written), then held and the step LENGTH on tapped for its
    length (MANUAL.md 'write a chord')"""
    if enter:
        run("press", "SEQ", "wait", 200)
        for k in keys:
            run("key", k, "down", "wait", 40)
        run("wait", 300)
        for k in keys:
            run("key", k, "up", "wait", 40)
        run("release", "SEQ", "wait", 300)
    run("tapkey", WHITE_K[step], "wait", 300)
    if length > 1:
        run("key", WHITE_K[step], "down", "wait", 250, "tapkey", WHITE_K[step + length - 1], "wait", 250,
            "key", WHITE_K[step], "up", "wait", 300)


def busy_chords(trk, specs):
    """Write a known pattern and retry missed step taps; never benchmark a different set of enabled steps."""
    steps_on(trk)
    wanted = {step: (keys, length) for keys, step, length in specs}
    last = [None]                                # (the chord entered last: the next step with it only taps)

    def put(step):
        keys, length = wanted[step]
        chord(keys, step, length, enter=last[0] != keys)
        last[0] = keys
    for step in wanted:
        put(step)
    for attempt in range(4):
        s = where()
        m = re.search(r"steps on: ([0-9, ]+|none)", s)
        if not m:
            raise SystemExit(f"measure_load: no steps on T{trk}: {s!r}")
        now = set() if m.group(1) == "none" else {int(x) - 1 for x in m.group(1).split(",")}
        if now == set(wanted):
            print(f"  T{trk}: " + s)
            return
        if attempt == 3:
            break
        for step in sorted(now - set(wanted)):
            run("tapkey", WHITE_K[step], "wait", 300)
        for step in sorted(set(wanted) - now):
            put(step)
    raise SystemExit(f"measure_load: T{trk} steps did not match the workload after retries")

def drums(lanes):
    """T1's steps: each drum key (black key i) on exactly its steps (a new project's own beat toggled away: each sound's
    steps read and the difference tapped; a key not in LANES emptied)"""
    steps_on(1)
    want = dict(lanes)
    for key in range(len(BLACK_K)):
        run("tapkey", BLACK_K[key], "wait", 250)
        m = re.search(r"steps on: ([0-9, ]+|none)", where())
        if not m:
            raise SystemExit(f"measure_load: no 'steps on' on T1: {where()[:120]!r}")
        now = set() if m.group(1) == "none" else {int(x) - 1 for x in m.group(1).split(",")}
        for w in sorted(now ^ set(want.get(key, ()))):
            run("tapkey", WHITE_K[w], "wait", 110)


def to_cond():
    on_edit()
    for _ in range(14):
        if " COND," in where():
            return
        run("turn", "ALGO", 1, "wait", 250)
    raise SystemExit(f"measure_load: no COND: {where()!r}")


def cond_steps():
    """the COND track's Steps page (PATTERN, LENGTH, SCALE, GROOVE): its Engine page has key, scale, keys to and snap instead, and
    a tap can land on either"""
    for _ in range(3):
        s = where()
        if "LENGTH " in s:
            return s
        run("tap", "SEQ", "wait", 400)
    raise SystemExit(f"measure_load: COND is not on its Steps page: {where()!r}")


if only == "session":                            # (local fork) a song written into the steps (chords, not held keys:
    # the same voices every pass), played for --minutes (30) with the load, the dropouts and the crash log read once
    # a minute; a Bluetooth MIDI port of the FM-1's on the Mac (Audio MIDI Setup's Bluetooth) gets a note a beat on
    # channel 6 (T6) meanwhile. Busy, as a song: a beat on --kit (Loom) (T1), pm chords (T3), pulse notes (T4), a pulse
    # pad (T5), the synths' steps held (steady voices). Ends with a summary line; stops at a crash.
    minutes = float(opt("--minutes", "30"))
    kit = opt("--kit", "Loom")

    pick_kit(kit)                                # a busy beat as a song has it (the kit's keys: gen_kits.py)
    drums([(0, (0, 6, 8, 11)),                   # kick, with a push before the fourth beat
           (1, (4, 12, 15)),                     # snare, a ghost on the last 16th
           (2, (0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13, 15)),   # closed hat, 16ths
           (3, (6, 14)),                         # open hat
           (4, (4, 12)),                         # clap, with the snare
           (5, (15,)), (6, (13,)),               # the toms' fill
           (7, (3, 7, 10)),                      # conga
           (8, (1, 5, 9, 11, 13, 15)),           # shaker, off-beats
           (9, (0,)),                            # key 9 on the one (Loom's string)
           (10, (10,))])                         # key 10 (Loom's fm blip)
    print("  T1: the beat written (Steps shows the drum picked last's steps: " + where()[:40] + "...)")
    for t, e in ((3, "pm"), (4, "pulse"), (5, "pulse")):
        track(t)
        synth(e)
    steps_on(3)                                  # the synths' steps held (steady voices); each follows the conductor
    chord([WHITE_K[j] for j in (0, 2, 4)], 0, 16)      # pm: C E G, the whole bar (moved by COND: diatonic)
    print("  T3: " + steps_on(3)[:140])
    steps_on(4)                                  # the pulse: the root, then the fifth, half a bar each
    chord([WHITE_K[0]], 0, 8)
    chord([WHITE_K[4]], 8, 8)
    steps_on(5)
    chord([WHITE_K[j] for j in (7, 9, 11)], 0, 16)   # the pulse: a pad an octave up (C E G), the whole bar
    print("  T5: " + steps_on(5)[:140])
    to_cond()                                    # the conductor: C, Am, F, G a bar each (a step a beat: SCALE 4)
    for i, ch in enumerate(((0, 2, 4), (5, 7, 9), (3, 5, 7), (4, 6, 8))):
        to_cond()
        for k in ch:
            run("key", WHITE_K[k], "down", "wait", 40)
        run("wait", 300)
        for k in ch:
            run("key", WHITE_K[k], "up", "wait", 40)
        run("tap", "SEQ", "wait", 400)
        run("tapkey", WHITE_K[4 * i], "wait", 300)
    cond_steps()
    set_knob("K3", "SCALE", 4)
    print("  COND: " + where()[:160])
    bt_out = None
    try:
        import mido
        names = [n for n in mido.get_output_names() if "FM-1" in n and n != d.name]
        if names:
            bt_out = mido.open_output(names[0])
            print(f"  Bluetooth MIDI: {names[0]} (a note a beat on channel 6)")
        else:
            print("  Bluetooth MIDI: no port of the FM-1's on the Mac besides USB (none sent)")
    except Exception as ex:                      # (no port: the song alone)
        print(f"  Bluetooth MIDI: none ({ex})")
    extra = "--extra" in args                    # (local fork) busier: the pulse on T6, a six-key chord held all along
    if extra:
        track(6)
        synth("pulse")
        on_edit()
        print("  T6: " + where()[:120])
    run("tap", "PLAY", "wait", 1000)
    if extra:
        hold(CHORD)
    drops0, loads, peaks, t0, note = None, [], [], time.time(), 0
    while time.time() - t0 < minutes * 60:
        m = int((time.time() - t0) / 60)
        if bt_out:                                # (a minute of notes: a beat at 120)
            for _ in range(110):
                bt_out.send(mido.Message("note_on", channel=5, note=60 + note % 12, velocity=90))
                time.sleep(0.25)
                bt_out.send(mido.Message("note_off", channel=5, note=60 + note % 12))
                time.sleep(0.25)
                note += 5
        else:
            time.sleep(55)
        status()
        time.sleep(2.0)
        s = where()
        mm = re.search(r"audio load (\d+) percent, voices (\d+).*?peak (\d+) percent.*?dropouts (\d+)", s)
        if not mm:
            raise SystemExit(f"measure_load: not on Status: {s!r}")
        load, v, pk, dr = (int(x) for x in mm.groups())
        drops0 = dr if drops0 is None else drops0
        loads.append(load)
        peaks.append(pk)
        print(f"  {m + 1:>3} min  load {load:>3} %  peak {pk:>3} %  voices {v:>2}  dropouts {dr - drops0}", flush=True)
        log_ok(f"minute {m + 1}")
        if "--no-split" not in sys.argv:
            split(f"minute {m + 1}")             # (where the time goes: streaming against not)
        slowest(f"minute {m + 1}")
        rows.append([label, f"session minute {m + 1}", load, pk, v, 9, v, 0, dr - drops0])
    run("tap", "PLAY", "wait", 300)
    if extra:
        release_all(False)
    print(f"  session: {len(loads)} min, load {min(loads)}..{max(loads)} % (median {statistics.median(loads)}), "
          f"peak at most {max(peaks)} %, dropouts {dr - drops0}, no crash")

if only == "busy":                               # (local fork, 2026-11-06) the owner's stress test: a busy pattern on
    # the synth engines, every voice retriggered (not held), played at each of --tempos (120,180) for --seconds (60):
    # the kit's busy beat (T1), pm 4-note chords every 8th (T3), pulse 16ths (T4), the hybrid's triads on the beats (T5),
    # pulse triads on the off-beats (T6), the conductor's chords a bar each. Each tempo: 5 s to settle, the log read (its
    # window cleared), then the window; the Status page, the slowest block and the log's aud / ring lines after it
    if not prepared:
        pick_kit(opt("--kit", "Loom"))
        drums([(0, (0, 6, 8, 11)), (1, (4, 12, 15)), (2, (0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13, 15)), (3, (6, 14)),
               (4, (4, 12)), (5, (15,)), (6, (13,)), (7, (3, 7, 10)), (8, (1, 5, 9, 11, 13, 15)), (9, (0,)), (10, (10,))])
        for t, e in ((3, "pm"), (4, "pulse"), (5, "hybrid"), (6, "pulse")):
            track(t)
            synth(e)                               # (NEW draws a random band: the sound loaded by name)
        busy_chords(3, [([WHITE_K[j] for j in (0, 2, 4, 6)], st, 1) for st in range(0, 16, 2)])
        busy_chords(4, [([WHITE_K[(0, 4, 7, 4)[st % 4]]], st, 1) for st in range(16)])
        busy_chords(5, [([WHITE_K[j] for j in (7, 9, 11)], st, 2) for st in (0, 4, 8, 12)])
        busy_chords(6, [([WHITE_K[j] for j in (2, 4, 6)], st, 1) for st in (2, 6, 10, 14)])
        if "--felt" in args:                         # felt on T2: its grand, 4-note chords on
            track(2)                                 # the half bars, held 4 steps (the damper takes the last
            engine("hybrid", reset=True)               # chord's before the next)
            mode_poly()
            busy_chords(2, [([WHITE_K[j] for j in (0, 2, 4, 6)], st, 4) for st in (0, 8)])
        for i, ch in enumerate(((0, 2, 4), (5, 7, 9), (3, 5, 7), (4, 6, 8))):   # the conductor: C, Am, F, G a bar each
            to_cond()
            for k in ch:
                run("key", WHITE_K[k], "down", "wait", 40)
            run("wait", 300)
            for k in ch:
                run("key", WHITE_K[k], "up", "wait", 40)
            run("tap", "SEQ", "wait", 400)
            run("tapkey", WHITE_K[4 * i], "wait", 300)
        cond_steps()
        set_knob("K3", "SCALE", 4)
        print("  COND: " + where()[:160])
    for bpm in tempos:
        arrange()                                # (the tempo: Arrange's KNOB 1, GLO's Tempo page gone)
        set_knob("K1", "TEMPO", bpm)
        status()
        s0 = where()
        dr0 = num(s0, "dropouts") or 0
        tr0 = num(s0, "trips") or 0
        run("tap", "PLAY", "wait", 5000)
        try:
            crash_log()                              # (the aud window from here)
            slowest(f"{bpm} bpm, before")           # (the slowest-block read reset)
            where()                                  # (the peak from here)
            t0 = time.time()
            while time.time() - t0 < secs_run:
                time.sleep(1.0)
            s = where()
            m = re.search(r"audio load (\d+) percent, voices (\d+)", s)
            if not m:
                raise SystemExit(f"measure_load: not on Status: {s!r}")
            load, v, pk = int(m.group(1)), int(m.group(2)), num(s, "peak") or 0
            dr, tr = (num(s, "dropouts") or 0) - dr0, (num(s, "trips") or 0) - tr0
            print(f"  busy {bpm} bpm, {secs_run:.0f} s: load {load} %  peak {pk} %  voices {v}  guard trips {tr}  "
                  f"dropouts {dr}", flush=True)
            slowest(f"{bpm} bpm")
            log_ok(f"busy {bpm} bpm")
        finally:
            stop_playback(assume_running=True)  # stop on a read failure; do not restart an already stopped device
            run("wait", 1500)
        rows.append((f"busy {bpm} bpm {secs_run:.0f}s", load, pk, v, 9, 16, tr, dr))
        if tr or dr >= fail_drops:                   # (a failed tempo: the faster ones would only fail more)
            rest = tempos[tempos.index(bpm) + 1:]
            if rest:
                print(f"  busy {bpm} bpm failed (guard trips {tr}, dropouts {dr}): "
                      f"{', '.join(map(str, rest))} bpm skipped", flush=True)
            break

if only == "sixteen":                           # (the acceptance case: sixteen hybrid voices held at once)
    # Four hybrid tracks, each with its own four-note chord (distinct white keys: no two tracks share a pitch). Two
    # hold it for the whole bar (16/16: a pad, eight voices sounding throughout); two stab it for a beat (4/16), one on
    # the beats and one off them. The hybrid's own preset release is long (10 s on the unit), so a stab rings across the
    # gap to the next and sixteen voices sound, and re-strike, at every onset: the tempo is then the variable that
    # matters, a faster bar re-striking more often. (chord() indexes WHITE_K, so the long gate is step 0, length 16, and
    # a 4-step one fits any start at or before step 12.)
    # (--engine16 pm / pulse, the landing's §9: their first sounds release in about 0.1 s, not the hybrid's 10 s, so a
    # stab would fall silent in its gap; all four tracks hold their chord the whole bar instead, sixteen voices)
    pads = [(0, 2, 4, 6), (8, 10, 12, 14)]
    stabs = [(1, 3, 5, 7), (9, 11, 13, 15)]
    sounds = SOUNDS16 or [(SOUND16[engine16], x2)]
    many = len(sounds) > 1
    for t in range(1, 5):
        track(t)
        engine(engine16)
        preset(sounds[0][0])
        if x1:
            on_edit()
            set_knob("K1", "inst", x1)
        if air is not None:
            set_air(air)
        if pick_at is not None:
            set_pick(pick_at)
        if sounds[0][1]:
            set_x2(sounds[0][1])                 # (an algorithm with no preset: the preset's knobs, then X2)
        mode_poly()
        keys = [WHITE_K[k] for k in (pads + stabs)[t - 1]]
        # (busy_chords reads the steps back: a new project's T1 is a kit whose beat may already hold step 1, so a blind
        # tap there turned it off and T1 played nothing -- twelve voices, 2026-11-26)
        if t <= 2 or engine16 != "hybrid":
            busy_chords(t, [(keys, 0, 16)])      # 16/16: the pad, the whole bar
        else:                                    # 4/16: on the beats (T3), off them (T4; step+length-1 <= 15)
            busy_chords(t, [(keys, st, 4) for st in ((0, 4, 8, 12) if t == 3 else (2, 6, 10))])
    for si, (snd, sx2) in enumerate(sounds):
        tag = f" {snd}" + (f"@{sx2}" if sx2 else "") if many else ""
        if si:                                   # (the next sound on the same tracks: the steps and chords stay)
            for t in range(1, 5):
                track(t)
                preset(snd)
                if x1:
                    on_edit()
                    set_knob("K1", "inst", x1)
                if air is not None:
                    set_air(air)
                if pick_at is not None:
                    set_pick(pick_at)
                if sx2:
                    set_x2(sx2)
                mode_poly()                      # (a preset carries its voice mode)
            print(f"  sound {snd}" + (f", X2 {sx2}" if sx2 else "") + ": " + where()[:80], flush=True)
        for bpm in tempos:
            arrange()                                # (the tempo: Arrange's KNOB 1, GLO's Tempo page gone)
            set_knob("K1", "TEMPO", bpm)
            status()
            s0 = where()
            dr0 = num(s0, "dropouts") or 0
            tr0 = num(s0, "trips") or 0
            run("tap", "PLAY", "wait", 500)
            v1 = num(where(), "voices")
            print(f"  sixteen {bpm} bpm: the first PLAY reads {v1} voices")
            run("wait", 4500)                        # (the settle's rest: a slow start is not the window's evidence)
            try:
                crash_log()                              # (the aud window from here)
                slowest(f"{bpm} bpm, before")            # (the slowest-block read reset)
                where()                                  # (the peak from here on)
                # the occupancy check: the count must hold in EVERY read of the settle-plus-four window, so the row
                # keeps its minimum (one lucky sample would pass a maximum)
                read_status(f"sixteen {bpm} bpm{tag}", 16, want_all=True)
                s = where()
                dr, tr = (num(s, "dropouts") or 0) - dr0, (num(s, "trips") or 0) - tr0
                held = LAST["min"] == 16
                rows.append((f"sixteen {bpm} bpm{tag} (settle+4 reads, min {LAST['min']})", LAST["load"], LAST["peak"],
                             LAST["min"], 9, 16, tr, dr))
                print(f"  sixteen {bpm} bpm{tag}: reads {LAST['reads']} (min {LAST['min']}) => "
                      f"{'sixteen held across repeated bars' if held else 'SIXTEEN DID NOT HOLD'}; guard trips {tr}, "
                      f"dropouts {dr}, the first PLAY read {v1}", flush=True)
                # the measurement window the plan asks for (--seconds, 60 by default): sustained looping playback, the
                # load and the counters read at its end. The occupancy check is about the count; this is about what it
                # costs
                t0 = time.time()
                while time.time() - t0 < secs_run:
                    time.sleep(1.0)
                s = where()
                m = re.search(r"audio load (\d+) percent, voices (\d+)", s)
                w_load = int(m.group(1)) if m else None
                w_voices = int(m.group(2)) if m else None
                w_pk = num(s, "peak") or 0
                dr2, tr2 = (num(s, "dropouts") or 0) - dr0, (num(s, "trips") or 0) - tr0
                print(f"  sixteen {bpm} bpm{tag}, {secs_run:.0f} s: load {w_load} %  peak {w_pk} %  voices {w_voices}  "
                      f"guard trips {tr2}  dropouts {dr2}", flush=True)
                rows.append((f"sixteen {bpm} bpm{tag} {secs_run:.0f} s", w_load, w_pk, w_voices, 9, 16, tr2, dr2))
                slowest(f"{bpm} bpm, {secs_run:.0f} s")
                if "--eng-split" in args:            # (still playing: each engine's share, the profiler's, over 20 s)
                    eng_split(f"sixteen {engine16} {bpm} bpm", secs=20.0)
                log_ok(f"sixteen {bpm} bpm{tag}")
            finally:
                stop_playback(assume_running=True)  # stop on a read failure; do not restart an already stopped device
                run("wait", 1500)

if only == "chordstart":                         # (the shared voice path's worst moment: sixteen voices starting together)
    # Four tracks on --engine16's sound (SOUND16), each a four-note chord at step 0, 4 steps long: every chord starts
    # in the same block, sixteen fresh voices at once. 60 BPM by default, so a bar is 4 s and the 3 s after the gate
    # let the voices end before the next bar starts them again (docs/superpowers/plans/2026-11-18-shared-voice-path.md)
    pads = [(0, 2, 4, 6), (8, 10, 12, 14)]
    stabs = [(1, 3, 5, 7), (9, 11, 13, 15)]
    for t in range(1, 5):
        track(t)
        engine(engine16)
        preset(SOUND16[engine16])
        if pick_at is not None:
            set_pick(pick_at)
        mode_poly()
        steps_on(t)
        chord([WHITE_K[k] for k in (pads + stabs)[t - 1]], 0, 4)
    for bpm in (tempos if "--tempos" in args else [60]):
        arrange()                                # (the tempo: Arrange's KNOB 1, GLO's Tempo page gone)
        set_knob("K1", "TEMPO", bpm)
        status()
        run("tap", "PLAY", "wait", 5000)         # (the settle)
        try:
            crash_log()
            slowest(f"chordstart {bpm} bpm, before")   # (the slowest-block read reset)
            where()
            t0 = time.time()
            while time.time() - t0 < secs_run:
                time.sleep(1.0)
            read_status(f"chordstart {engine16} {bpm} bpm {secs_run:.0f} s")   # (no count wanted: the chords end mid-bar)
            slowest(f"chordstart {engine16} {bpm} bpm")
            vprof_line(f"chordstart {engine16} {bpm} bpm")
            log_ok(f"chordstart {bpm} bpm")
        finally:
            stop_playback(assume_running=True)
            run("wait", 1500)

try:
    finish()
except SystemExit as e:                          # (a screen read missed on the way out: the measurement stands)
    print(f"  ! cleanup: {e}")
print("  " + audio_to_line()[:90])

out = os.path.join("build", "measure_load.csv")
HEAD = "label,case,load_pct,peak_pct,voices,saws,voices_max,guard,dropouts"
if os.path.exists(out) and open(out).readline().strip() != HEAD:
    os.replace(out, out[:-4] + ".old.csv")  # (the columns changed: the old rows kept beside)
new = not os.path.exists(out)
with open(out, "a", newline="") as f:
    w = csv.writer(f)
    if new:
        w.writerow(HEAD.split(","))
    for r in rows:
        w.writerow([label, *r])
print(f"wrote {len(rows)} rows to {out}")
PY
