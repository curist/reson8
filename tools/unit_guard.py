#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A unit run's settings, set over USB-MIDI before it measures, so no script drives the panel for them.

  uv run --with mido --with python-rtmidi python tools/unit_guard.py [--port NAME] [--audio BT|USB|FM-1]

prepare(port, audio="BT") (tools/load_probe.py calls it after it loads the slot, on its own link):
  1. AUDIO TO checked, and set to `audio` when it is not (the settings frame's AUDIO TO: the knob's value, the route
     following 750 ms after); then waited for until the route has followed
  2. AUTOSAVE off on the open project, by the SETTINGS row's own code (the settings frame): that marks and, stopped,
     saves the project. Sent only when AUTOSAVE is on or step 1 changed AUDIO TO (which marks the project as the
     knob does), so a unit already set is not written to: its store stays byte for byte as it was
  3. for BT, the stream confirmed: Bluetooth audio's status (fm1-base's F0 7D 4C 41 04) says "streaming" and AUDIO
     DEVICE names the device
Anything not as wanted fails loudly (GuardFailed) with what it found. Edits not saved yet that were there before (a
knob set by hand on the project already open) are never saved by the guard: with nothing to change they are left as
they are, and said; with something to change the guard refuses and writes nothing.

The frame (app/settings_sx.c): F0 7D 4C 52 op [value] F7, op 1 get, 2 AUTOSAVE (0 off, 1 on), 3 AUDIO TO (0 FM-1,
1 BT, 2 USB); the answer F0 7D 4C 52 op rc autosave unsaved audio_to route DEVICE.. 00 F7."""
import argparse
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEAD = [0x7D, 0x4C, 0x52]                      # RESON-8's settings frame (app/settings_sx.c)
LA = [0x7D, 0x4C, 0x41]                        # Bluetooth audio (fm1-base device/bt_own_audio.c bta_frame)
GET, AUTOSAVE, AUDIO_TO = 1, 2, 3
AUDIO = ("FM-1", "BT", "USB")
NOT_A_DEVICE = ("", "-", "connecting", "choose")   # (the AUDIO DEVICE row's words when nothing streams)


class GuardFailed(Exception):
    changed = ()                                   # (what the guard had changed when it failed: prepare sets it)


def parse(data):
    """a settings answer's bytes after the head: {op, rc, autosave, unsaved, audio_to, route, device}"""
    if len(data) < 7:
        raise GuardFailed(f"unit_guard: a settings answer too short: {bytes(data).hex(' ')}")
    dev = bytes(data[6:]).split(b"\0")[0].decode("latin1")
    return {"op": data[0], "rc": data[1], "autosave": data[2], "unsaved": data[3], "audio_to": data[4],
            "route": data[5], "device": dev}


def describe(s):
    """a settings answer in words"""
    return (f"AUTOSAVE {'on' if s['autosave'] else 'off'}, AUDIO TO {AUDIO[s['audio_to']] if s['audio_to'] < 3 else '?'}"
            f"{' (route pending)' if s['route'] else ''}, AUDIO DEVICE {s['device']!r}"
            f"{', edits not saved yet' if s['unsaved'] else ''}")


def drain(dev):
    """the input pending, dropped: a late answer to an earlier try is never taken for this one's"""
    for _ in dev.inp.iter_pending():
        pass


def request(dev, op, *vals, timeout=1.5, tries=3):
    """one settings request, its answer parsed"""
    for _ in range(tries):
        drain(dev)
        dev.sysex(HEAD + [op, *vals])
        got = [f for f in dev.frames(HEAD, timeout, until=lambda f: f[:1] == bytes([op])) if f[:1] == bytes([op])]
        if got:
            return parse(got[-1])
    raise GuardFailed("unit_guard: no answer to the settings frame (F0 7D 4C 52): not a RESON-8 firmware with it "
                      "(app/settings_sx.c), or the FM-1 is not on this port")


def bta_status(dev, timeout=1.5):
    """Bluetooth audio's state word (fm1-base's status: "<state> <found> <known> <queue>"), None when no answer"""
    drain(dev)
    dev.sysex(LA + [4])
    got = [f for f in dev.frames(LA, timeout, until=lambda f: f[:1] == b"\x10") if f[:1] == b"\x10"]
    if not got:
        return None
    words = bytes(got[-1][1:]).decode("latin1").split()
    return words[0] if words else ""


def prepare(port=None, audio="BT", dev=None, out=sys.stdout, route_wait=6.0, stream_wait=30.0, poll=0.25,
            sleep=time.sleep, now=time.monotonic):
    """the unit set for a run (the module's docstring): its record, {audio, autosave, device, bt, unsaved,
    changed}. dev: an open fm1_remote.FM1 (its sysex and frames); else one is opened on port"""
    if audio not in AUDIO:
        raise GuardFailed(f"unit_guard: AUDIO TO {audio!r}: one of {', '.join(AUDIO)}")
    if dev is None:
        sys.path.insert(0, str(ROOT / "base/tools"))
        import fm1_remote as fr
        dev = fr.FM1(port)
    want = AUDIO.index(audio)
    s = request(dev, GET)
    print(f"  guard: found {describe(s)}", file=out, flush=True)
    unsaved_before = bool(s["unsaved"])
    if unsaved_before and (s["audio_to"] != want or s["autosave"]):
        raise GuardFailed(   # (AUTOSAVE off saves the open project, as its row does: these edits with it)
            f"unit_guard: the open project has edits not saved yet and the guard would change {describe(s)} -- its "
            f"AUTOSAVE off saves the project, edits included; nothing was written. Save or discard them on the unit "
            f"(or set AUDIO TO {audio} and AUTOSAVE off by hand), then run again")
    changed = []
    try:
        if s["audio_to"] != want:
            was = s["audio_to"]
            s = request(dev, AUDIO_TO, want)
            if s["rc"]:
                raise GuardFailed(f"unit_guard: AUDIO TO {audio} refused (rc {s['rc']}): {describe(s)}")
            changed.append(f"AUDIO TO {AUDIO[was] if was < 3 else '?'} -> {audio}")
        t0 = now()
        while s["audio_to"] != want or s["route"]:
            if now() - t0 > route_wait:
                raise GuardFailed(f"unit_guard: AUDIO TO did not become {audio} within {route_wait:g} s: {describe(s)}")
            sleep(poll)
            s = request(dev, GET)
        if s["autosave"] or changed:
            was_on = bool(s["autosave"])
            s = request(dev, AUTOSAVE, 0)
            if s["autosave"]:
                raise GuardFailed(f"unit_guard: AUTOSAVE is still on: {describe(s)}")
            if s["rc"] == 1:
                raise GuardFailed("unit_guard: AUTOSAVE off, but the open project's save failed (the FM-1's screen says "
                                  f"why: a backup holding the store, a flash error): {describe(s)}")
            changed.append("AUTOSAVE on -> off (the open project saved)" if was_on else
                           "the open project saved (AUDIO TO marked it)")
        bt = None
        if audio == "BT":
            t0 = now()
            while True:
                bt = bta_status(dev)
                s = request(dev, GET)
                if bt == "streaming" and s["device"] not in NOT_A_DEVICE:
                    break
                if now() - t0 > stream_wait:
                    raise GuardFailed(
                        f"unit_guard: AUDIO TO is BT but no Bluetooth audio streams after {stream_wait:g} s: the link is "
                        f"{bt if bt is not None else 'not answering (F0 7D 4C 41 04)'}, AUDIO DEVICE says "
                        f"{s['device']!r} (a device chosen and on? GLO, SEL, BLUETOOTH > AUDIO DEVICE)")
                sleep(1.0)
    except GuardFailed as e:
        e.changed = list(changed)
        raise
    rec = {"audio": AUDIO[s["audio_to"]], "autosave": "on" if s["autosave"] else "off", "device": s["device"],
           "bt": bt, "unsaved": bool(s["unsaved"]), "changed": changed}
    print(f"  guard: {'; '.join(changed) if changed else 'nothing to change'} -> {describe(s)}"
          + (f", Bluetooth {bt}" if bt else ""), file=out, flush=True)
    if s["unsaved"]:
        print("  guard: the open project has edits not saved yet" + (" (they were there before: left as they are)"
              if unsaved_before else ""), file=out, flush=True)
    return rec


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="the FM-1's MIDI port (part of its name); else found by its answer")
    ap.add_argument("--audio", default="BT", choices=AUDIO, help="AUDIO TO wanted (default BT)")
    a = ap.parse_args(argv)
    try:
        prepare(a.port, a.audio)
    except GuardFailed as e:
        print(e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
