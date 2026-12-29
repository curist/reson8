#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The audition's project side: a slot's seven store objects taken from memory (project_take_obj0, _arena, _end) in
place of project_load's reads of the store (docs/superpowers/specs/2026-12-06-audition-design.md).

  - t_take: a project saved to slot 2 and opened (snap 1: what project_load makes of it), taken after a new project
    replaced it, in whole objects and in 13-byte pieces: the project dumps as the load made it, the store is not
    written, and it ends with no slot
  - t_old_len: a slot saved at RAW_LEN31 (the patterns before the MOD track) is taken with every MOD pattern empty and
    the rest as saved, as project_load's load_stream leaves it

  - the exchange (app/audition.c, tools/audition.py): a song's seven objects from a store image sent as SysEx frames
    on generated host scripts; each frame's answer is checked, and every script ends with the store's writes as they
    were before the audition (t_apply, t_two_objects, t_old_exchange, t_leave, t_save, t_load_reboot, t_refuse,
    t_corrupt, t_timeout, t_begin_again, t_restore_midway, t_hold_midway, t_device_settings)

From the repository, after ./build.sh --host:  uv run python tests/host/audition_test.py"""
import re
import shutil
import sys

import store_migrate_test as m

ROOT = m.ROOT
sys.path.insert(0, str(ROOT / "tools"))
import audition as A  # noqa: E402
import demo_scores  # noqa: E402
import song_to_unit as S  # noqa: E402

NO_SLOT = 255                                           # app.h PROJ_NOSLOT

# enough varied steps that the packed arena runs into a second object (the pieces then cross the object boundary)
STEPS = "".join("step %d %d %d %d %d\n" % (1 + t % 8, 1 + p % 8, 1 + s, 30 + (t * 7 + p * 13 + s * 5) % 50,
                                         20 + (t * 11 + p * 3 + s * 17) % 100)
                for t in range(8) for p in range(8) for s in range(16) if (t + p * 3 + s) % 3)
MADE = """wait 300
bandnew 3
""" + STEPS + """step 2 2 1 43 100
lock 2 1 5 cut 40
projsave 2
projload 2
snap 1
projnew
"""


def writes(script, name):
    """the store's writes (store_writes) after the script, read off an `expect` that holds"""
    out, _d = m.run(name, script + "expect store_writes <999999\n")
    return int(re.search(r"store_writes == (\d+)", out).group(1))


def t_take():
    n = writes(MADE, "take_n")
    out, d = m.run("take_s", MADE + "storesave @D@/s.bin\n")
    held = [len(o) for o in m.slot_objs(m.store_objs((d / "s.bin").read_bytes()), 2)]
    assert held[1] and held[2], "the project's arena is one object: the pieces cross no boundary (%r)" % held
    for chunk in ("", " 13"):
        out, _d = m.run("take" + chunk.strip(), MADE + "taketest 2%s\nexpect snap 1\nexpect store_writes %d\n"
                        "expect projslot %d\n" % (chunk, n, NO_SLOT))
        assert "taketest ok" in out and "FAIL" not in out, out[-600:]
    print("  ok    a slot's objects taken from memory (whole, then 13 bytes at a time): the project as saved, "
          "no store write, no slot")


def t_old_len():
    """(variable patterns) an arena from before the page pool taken: the frozen store_p64.bin (d6d69775's, PATT
    RAW_LEN_OLD) -- its patterns moved to pages as load_stream moves them. A RAW_LEN31_OLD arena can no longer be made by
    cutting this build's (the layouts differ): store_v1.bin's loads cover that length (store_migrate_test)"""
    p64 = ROOT / "tests/fixtures/store_p64.bin"
    for chunk in ("", " 13"):
        out, _d = m.run("old" + chunk.strip(), "storeload %s\npresetsreload\ntaketest 2%s\nexpect tempo10 1010\n"
                        "expect note 2 1 1 62\nexpect note 2 1 64 72\nexpect note 3 1 64 81\nexpect projslot %d\n"
                        % (p64, chunk, NO_SLOT))
        assert "taketest ok" in out and "FAIL" not in out, out[-600:]
    print("  ok    a RAW_LEN_OLD arena (store_p64.bin, before the page pool) taken: its 64-step patterns on pages, no slot")


# ---- the exchange ----------------------------------------------------------------------------------------------

PLAYERS = "paper_lantern"                                                     # slot 1: the player's own project
_store = {}


def store_and_objects(song="rubber_squelch"):
    """a store (empty.bkp with the player's song in slot 1 and `song`, the one sent, in slot 8), and slot 8's objects:
    built once"""
    if song not in _store:
        songs = [S.project(demo_scores.score(n), slot) for slot, n in ((1, PLAYERS), (8, song))]
        path = S.build(ROOT / "build/gen/empty.bkp", songs, m.TMP / ("audition_" + song))
        _store[song] = (path, *A.objects(path, 8))
    return _store[song]


def head(song="rubber_squelch"):
    """the store restored, the song opened (snap 1), then the player's slot 1 (snap 2): what the audition replaces"""
    return "restore %s\nwait 1000\nprojload 8\nsnap 1\nprojload 1\nsnap 2\nwait 100\n" % store_and_objects(song)[0]


def sx(frames, rcs=None):
    """frames sent, each answered (rc 0, or rcs[i]) and the answer checked before the next"""
    out = ""
    for i, f in enumerate(frames):
        rc = rcs[i] if rcs else 0
        out += "sysex %s\nexpect_sysex F0 7D 46 4C %02X %02X F7\nsysex_out\n" % (f.hex(" "), f[4], rc)
    return out


def good(song="rubber_squelch"):
    return A.frames(*store_and_objects(song)[1:])


def exchange(name, pre, body, writes_up=False):
    """pre, then body, ending with the store's writes: exactly pre's, unless the body saves"""
    n = writes(pre, name + "_n")
    end = "expect store_writes >%d\n" % n if writes_up else "expect store_writes %d\n" % n
    out, _d = m.run(name, pre + body + end)
    # (an `expect` that failed; the header's own AUDITION FAILED is an "ok")
    assert not re.search(r"^FAIL", out, re.M), out[-900:]
    return out


QUIET = "wait 6000\ntap PLAY\nwait 2000\ntap PLAY\nwait 6000\n"


def t_apply():
    exchange("aud_apply", head(), sx(good()) + "expect snap 1\nexpect msg AUDITION_FROM_USB\nexpect dirty 1\n"
             "expect projslot %d\n" % NO_SLOT + QUIET + "expect dirty 1\nexpect projslot %d\n" % NO_SLOT)
    print("  ok    a song sent in %d frames opens as the song (snap), with no slot and unsaved; the autosave's wait, "
          "playing and stopped: no store write" % len(good()))


def t_two_objects():
    """a song whose arena is two store objects (objects 1 and 2 of its slot), in frames of 100 bytes and 512"""
    assert len(store_and_objects("arcade")[2]) == 2, "arcade's arena is no longer two objects"
    for chunk in (512, 100):
        f = A.frames(*store_and_objects("arcade")[1:], chunk=chunk)
        exchange("aud_two%d" % chunk, head("arcade"), sx(f) + "expect snap 1\nexpect msg AUDITION_FROM_USB\n" + QUIET)
    print("  ok    a song of a two-object arena (%d frames of 512 bytes): applied as the song, no store write" %
          len(A.frames(*store_and_objects("arcade")[1:])))


def t_old_exchange():
    """(variable patterns) a project from before the page pool sent whole: store_p64.bin's slot 2 (PATT RAW_LEN_OLD),
    its patterns on pages as saved, and no store write"""
    _out, d = m.run("aud_old_make", "storeload %s\nwait 300\nbackup out:old.bkp\n" % (ROOT / "tests/fixtures/store_p64.bin"))
    obj0, arena = A.objects(d / "old.bkp", 2)
    pre = "restore %s\nwait 1000\nprojload 1\nwait 100\n" % (d / "old.bkp")
    exchange("aud_old", pre, sx(A.frames(obj0, arena)) + "expect msg AUDITION_FROM_USB\nexpect tempo10 1010\n"
             "expect note 2 1 1 62\nexpect note 2 1 64 72\nexpect note 3 1 64 81\n")
    print("  ok    a project from before the page pool (store_p64.bin) sent whole: its patterns on pages, no store write")


def t_leave():
    exchange("aud_leave", head(), sx(good()) + sx([A.leave_frame()]) + "expect snap 2\nexpect dirty 0\n"
             "expect projslot 0\n" + sx([A.leave_frame()], [7]))
    print("  ok    leave: the player's slot 1 opens again, no store write; a second leave: rc 7")


def t_save():
    exchange("aud_save", head(), sx(good()) + "tap SAVE\nwait 40\nexpect ask 1\ntap SEL\nwait 40\nexpect ask 0\n"
             "expect dirty 0\nexpect projslot 0\n" + sx([A.leave_frame()], [7]) +
             "projload 1\nwait 100\nexpect snap 1\n", writes_up=True)
    print("  ok    SAVE asks for a slot (REPLACE), writes it, ends the audition; the slot opens as the song")


def t_load_reboot():
    pre = head() + "reboot\nwait 1000\nsnap 3\n"
    exchange("aud_load", pre, sx(good()) + "tap HOME\ntap SEL\nrow PROJECT 3\ntap SEL\nwait 40\nexpect ask 1\n"
             "tap HOME\nwait 40\nexpect ask 0\nexpect dirty 1\nreboot\nwait 1000\nexpect snap 3\n")
    print("  ok    a slot's PROJECTS row asks LOSE UNSAVED CHANGES?; a reboot opens the last slot: no store write")


def t_refuse():
    frames = good()
    stale = frames[0][:10] + bytes([frames[0][10] ^ 1]) + frames[0][11:]     # object 0's CRC, one bit off
    last0 = max(i for i, f in enumerate(frames) if f[4] == A.DATA and f[5] == 0)     # the last frame of object 0
    body = (sx([frames[1]], [7]) + sx([frames[-1]], [7]) + sx([A.leave_frame()], [7]) +       # no BEGIN
            sx([stale] + frames[1:last0 + 1], [0] * last0 + [4]) + "expect snap 2\n" +        # a bad object-0 CRC
            sx(frames[last0 + 1:last0 + 2], [7]) + sx([frames[-1]], [7]) +
            "tap PLAY\nwait 300\nexpect playing 1\n" + sx([frames[0]], [1]) + "tap PLAY\nwait 300\n" +
            "turn K1 3\nexpect dirty 1\n" + sx([frames[0]], [2]))
    exchange("aud_refuse", head(), body)
    print("  ok    refused: no BEGIN (7), playing (1), unsaved changes (2), a bad object-0 CRC (4, the project "
          "untouched)")


def flip_literal(arena):
    """the arena's objects with one literal byte of the packed stream (past its middle) changed: the decoder takes it
    and the length is right, only the CRC differs"""
    plen = int.from_bytes(arena[0][4:8], "little")
    packed = arena[0][16:] + b"".join(o[4:] for o in arena[1:])
    at = 0
    while at < plen:
        c = packed[at]
        if c < 0x80:
            if at >= plen // 2:
                where = at + 1
                break
            at += c + 2
        else:
            at += 3
    else:
        raise AssertionError("no literal past the middle")
    start = [16] + [4] * (len(arena) - 1)
    k = 0
    while where >= len(arena[k]) - start[k]:
        where -= len(arena[k]) - start[k]
        k += 1
    bad = list(arena)
    at = start[k] + where
    bad[k] = arena[k][:at] + bytes([arena[k][at] ^ 0x55]) + arena[k][at + 1:]
    return bad


def t_corrupt():
    _p, obj0, arena = store_and_objects()
    frames = A.frames(obj0, flip_literal(arena))
    frames[0] = good()[0]                                                    # (the CRC of what was meant)
    exchange("aud_corrupt", head(), sx(frames[:-1]) + sx(frames[-1:], [4]) + "expect snap 2\nexpect dirty 0\n"
             "expect msg AUDITION_FAILED\nexpect projslot 0\n")
    print("  ok    an arena byte changed: END answers rc 4, AUDITION failed, slot 1 open again")


def half():
    """the good frames, and the index to cut them at: BEGIN, object 0's frames, half of the arena's"""
    f = good()
    arena0 = len(A.frames(store_and_objects()[1], [])) - 1
    return f, arena0 + (len(f) - 1 - arena0) // 2


def t_timeout():
    f, cut = half()
    exchange("aud_timeout", head(), sx(f[:cut]) + "wait 3500\nexpect snap 2\nexpect msg AUDITION_FAILED\n"
             "expect dirty 0\n" + sx(f[cut:cut + 1], [7]))
    print("  ok    the frames cut after half the arena: 3 s later slot 1 is open again, AUDITION failed")


def t_begin_again():
    f, cut = half()
    exchange("aud_again", head(), sx(f[:cut]) + sx(f) + "expect snap 1\nexpect msg AUDITION_FROM_USB\n")
    print("  ok    a new BEGIN half way: the new song applied")


def t_restore_midway():
    f, cut = half()
    exchange("aud_restore", head(), sx(f[:cut]) + "restore %s\nexpect restore_rc 0\nwait 500\nexpect snap 2\n" %
             store_and_objects()[0] + sx(f[cut:cut + 1], [7]))
    print("  ok    a restore half way: the audition is over (rc 7), the restored store's slot 1 open")


def t_hold_midway():
    """a backup takes the store half way (hold 1, app_backup_hold: the simulator's backup and restore run in one step
    and never hold it over a frame): the frames answer rc 3 and nothing is reopened while it is held; released, the
    remembered slot opens and says AUDITION FAILED (the half-built project is gone), the frames then answer rc 7, and
    nothing is written. A hold on an applied project leaves it as it is"""
    f, cut = half()
    exchange("aud_hold", head(), sx(f[:cut]) + "hold 1\n" + sx(f[cut:cut + 1], [3]) + "wait 4000\n"
             "expect projslot %d\nhold 0\nexpect snap 2\nexpect dirty 0\nexpect projslot 0\n" % NO_SLOT +
             "expect msg AUDITION_FAILED\n" + sx(f[cut:cut + 1], [7]) + QUIET)
    exchange("aud_hold_done", head(), sx(f) + "hold 1\nhold 0\nexpect snap 1\nexpect dirty 1\n"
             "expect projslot %d\n" % NO_SLOT + sx([A.leave_frame()]) + "expect snap 2\n")
    print("  ok    the store held half way: rc 3, no reopening while held; released: slot 1 open, AUDITION FAILED, no "
          "store write; held after the apply: left as it is")


def t_autosave_toggle():
    """AUTOSAVE switched in SETTINGS (GLO's list) saves the project at once when stopped (ui/lists.c A_AUTOSAVE), but only with a slot:
    on an audition (no slot) it saves nothing"""
    toggle = ("tap GLO\ntap SEL\nrow AUTOSAVE\nwait 50\nturn ALGO -1\nwait 100\n"
              "wait 100\ntap GLO\ntap HOME\n")
    exchange("aud_toggle", head(), sx(good()) + toggle + "expect dirty 1\nexpect projslot %d\n" % NO_SLOT + QUIET)
    print("  ok    AUTOSAVE toggled on an audition: no slot, no store write, still unsaved")


def t_save_while_held():
    """SAVE TO attempted while a backup holds the store: save_buf refuses (NOT SAVED), nothing is written, and the
    audition is not ended. The attempt left project_save's proj_slot on the chosen slot, so once the hold is over the
    autosave writes that slot: the one the player chose and confirmed (REPLACE PROJECT n?), the retry the autosave's
    comment says it is for (a failed or held write: try again later), and the same as any project's failed SAVE TO"""
    save = "hold 1\ntap SAVE\nwait 40\nexpect ask 1\ntap SEL\nwait 40\nexpect ask 0\nexpect dirty 1\n"
    exchange("aud_held_save", head(), sx(good()) + save + "wait 6000\nexpect dirty 1\n" +
             "hold 0\nexpect dirty 1\nexpect snap 1\n")
    exchange("aud_held_save2", head(), sx(good()) + save + "hold 0\n" + QUIET + "expect dirty 0\nexpect projslot 0\n",
             writes_up=True)
    print("  ok    SAVE TO while the store is held: refused, no write, unsaved; after the hold the chosen slot "
          "autosaves (the player's own choice, confirmed)")


def t_device_settings():
    """SETTINGS' AUDIO TO and USB AUDIO turned as tools/song_video.py turns them (their rows in GLO's list: AUDIO TO,
    then USB AUDIO) and turned back, between the frames and the leave frame: the device settings are as they were
    (snap 2 holds them), and nothing is written. (USB AUDIO shows only with AUDIO TO on the computer, so it is turned
    back first.) The leave puts the settings noted at BEGIN back itself (project_device_put), so turning them back by
    hand is the tool's own care for a leave that never comes"""
    to_setup = "tap GLO\ntap SEL\n"
    usb = to_setup + "row AUDIO TO\nturn ALGO 2\nwait 2500\nexpect audioto 2\n" + \
        "row USB AUDIO\nwait 50\nturn ALGO 1\nwait 100\ntap GLO\nwait 6000\n"
    back = to_setup + "row USB AUDIO\nwait 50\nturn ALGO -1\nwait 100\n" + \
        "row AUDIO TO\nturn ALGO -2\nwait 2500\nexpect audioto 0\ntap GLO\nwait 6000\n"
    pre = head() + "audioto fm1\nprojload 1\nsnap 2\nwait 100\n"
    exchange("aud_devset", pre, sx(good()) + "expect audioto 0\n" + usb + QUIET + back + sx([A.leave_frame()]) +
             "expect snap 2\nexpect dirty 0\nexpect projslot 0\n")
    # (a start with AUDIO TO on the computer already, as the store has it: only USB AUDIO is turned, and turned back)
    full = "row USB AUDIO\nwait 50\nturn ALGO %d\nwait 100\ntap GLO\nwait 6000\n"
    exchange("aud_devset_usb", head(), sx(good()) + to_setup + full % 1 + QUIET + to_setup + full % -1 +
             sx([A.leave_frame()]) + "expect snap 2\nexpect dirty 0\nexpect projslot 0\n")
    print("  ok    AUDIO TO to USB and USB AUDIO full, then back, then leave: the device settings as before, no "
          "store write")


def main():
    t_take()
    t_old_len()
    for t in (t_apply, t_two_objects, t_old_exchange, t_leave, t_save, t_load_reboot, t_refuse, t_corrupt, t_timeout,
              t_begin_again, t_restore_midway, t_hold_midway, t_autosave_toggle, t_save_while_held, t_device_settings):
        t()
    shutil.rmtree(m.TMP, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
