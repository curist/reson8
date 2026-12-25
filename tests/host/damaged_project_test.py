#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A stored project that will not load is said, and never written over.

A project whose patterns or whose object 0 are damaged opens with no slot: the panel says PROJECT DAMAGED, by hand and at
power-on, and an edit and the autosave's wait leave every stored byte as it was. An empty slot is still EMPTY SLOT and
keeps its slot, and a whole project (the control) loads, and its edit is autosaved. A restore of a backup without the open
slot opens the project used last, so the next autosave does not put a blank one over it.

From the repository, after ./build.sh --host:  python3 tests/host/damaged_project_test.py [HOST]"""
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
HOST = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "build/app/host/reson8_host"
(ROOT / "build/app").mkdir(parents=True, exist_ok=True)
TMP = Path(tempfile.mkdtemp(prefix="damaged_project_", dir=ROOT / "build/app"))
P1 = 2                                               # app.h OBJ_PROJ0: project 1's object 0, its patterns after it
EDIT = "tap SEQ\ntapkey w0\nwait 6000\n"             # (a step, then past the autosave's wait)
bad = 0


def check(what, ok, more=""):
    global bad
    bad += not ok
    print("  %-4s  %s%s" % ("ok" if ok else "FAIL", what, "" if ok else "\n" + more[-700:]))


def run(name, script):
    d = TMP / name
    d.mkdir()
    (d / "s.xy").write_text(script.replace("@D@", str(d)))
    r = subprocess.run([str(HOST), str(d / "s.xy"), str(d)], cwd=ROOT, capture_output=True, text=True)
    return r.returncode == 0, r.stdout + r.stderr, d


def objs(path):
    data, pos, out = path.read_bytes(), 0, []
    while pos < len(data):
        n = struct.unpack_from("<i", data, pos)[0]
        out.append(data[pos + 4:pos + 4 + max(n, 0)])
        pos += 4 + max(n, 0)
    return out


def write(path, os_):
    path.write_bytes(b"".join(struct.pack("<i", len(o)) + o for o in os_))


def main():
    ok, out, d = run("make", "wait 300\nbpm 91\ntap SEQ\ntapkey w0\ntapkey w2\nwait 50\nprojsave 1\nwait 100\n"
                             "storesave @D@/s.bin\n")
    good = objs(d / "s.bin")
    if not ok or len(good[P1]) < 200 or len(good[P1 + 1]) < 8:
        sys.exit("the project to damage was not saved\n" + out[-700:])

    def hurt(obj, at):
        o = bytearray(good[obj])
        at = min(at, len(o) - 4)
        for i in range(at, min(at + 40, len(o))):
            o[i] ^= 0x5A
        return good[:obj] + [bytes(o)] + good[obj + 1:]

    cases = {"patterns": hurt(P1 + 1, 4), "settings": hurt(P1, len(good[P1]) // 2), "table": hurt(P1, 20)}
    for name, store in cases.items():
        src = TMP / (name + ".bin")
        write(src, store)
        for how, open_ in (("by hand", "listen\nprojload 1\nwait 100\n"), ("power-on", "listen\nreboot\nwait 400\n")):
            ok, out, d = run(name + how[:2], "wait 300\nstoreload %s\n%ssaid PROJECT DAMAGED\nexpect projslot 8\n%s"
                                            "storesave @D@/after.bin\n" % (src, open_, EDIT))
            check("damaged %s, %s: said, and no slot" % (name, how), ok, out)
            check("... an edit and the autosave leave it as it was", objs(d / "after.bin") == store)

    write(TMP / "good.bin", good)
    ok, out, d = run("whole", "wait 300\nstoreload %s\nlisten\nreboot\nwait 400\nunsaid PROJECT DAMAGED\n"
                              "expect projslot 0\nexpect tempo 91\n%sstoresave @D@/after.bin\n" % (TMP / "good.bin", EDIT))
    check("a whole project loads", ok, out)
    check("... and its edit is autosaved (the checks above can fail)", objs(d / "after.bin") != good)
    ok, out, d = run("empty", "wait 300\nstoreload %s\nlisten\nprojload 3\nwait 100\nsaid EMPTY SLOT\n"
                              "expect projslot 2\n" % (TMP / "good.bin"))
    check("an empty slot is EMPTY SLOT, and keeps its slot", ok, out)
    ok, out, d = run("restore", "wait 300\nbpm 91\nwait 50\nprojsave 1\nwait 50\nbackup @D@/one.bkp\nbpm 98\nwait 50\n"
                                "projsave 8\nwait 50\nrestore @D@/one.bkp\nwait 200\nexpect restore_rc 0\n"
                                "expect projslot 0\nexpect tempo 91\n%sreboot\nwait 400\nexpect tempo 91\n" % EDIT)
    check("a restore without the open slot opens the project used last, whole", ok, out)
    shutil.rmtree(TMP, ignore_errors=True)
    print("FAILED" if bad else "all ok")
    return bad != 0


if __name__ == "__main__":
    sys.exit(main())
