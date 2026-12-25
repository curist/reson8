#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""One project of a backup by itself (tools/project_backup.py), no FM-1:

  - the tool against base/tests/backup_tool_test.py's simulated FM-1: a project saved from it and from a backup held, the
    listing, a restore to another slot sent as a whole image of this tree's version with the rest left out, after a
    backup and with its proof; an empty project, a file of several with none chosen and another firmware's: refused
  - the app's restore (the simulator's, the same records): stores and backups of every container version this build
    reads (tests/fixtures: 1 twice, 2 with a track of each engine, 2 with the patterns before the page pool) and one it
    saved itself. The project, restored alone into slot 5 of a store with another project, a kit and a user preset,
    opens there exactly as it does from the whole backup, converted alike; every other object is byte for byte as it
    was; saved there it is this version's and reads the same
  - restored over the open project: the FM-1 opens what was restored, and its autosave does not put the old one back
  - app/web/backup/parts.js with the page's own functions (node, when it is there): the same parts, words and files

From the repository, after ./build.sh --host:  python3 tests/host/project_backup_test.py"""
import atexit
import io
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
for d in ("tools", "base/tools", "base/tests"):
    sys.path.insert(0, str(ROOT / d))
import backup_tool_test as T  # noqa: E402
import fm1_backup as B  # noqa: E402
import project_backup as P  # noqa: E402

HOST = ROOT / "build/app/host/reson8_host"
FIX = ROOT / "tests/fixtures"
TMP = Path(tempfile.mkdtemp(prefix="project_backup_", dir=ROOT / "build/app"))
atexit.register(shutil.rmtree, TMP, ignore_errors=True)
VERSION = P.backup_version()


def store_objs(data):
    pos, out = 0, []
    while pos < len(data):
        n = struct.unpack_from("<i", data, pos)[0]
        out.append(data[pos + 4:pos + 4 + max(n, 0)])
        pos += 4 + max(n, 0)
    return out


def image_of(store, version):
    """a storesave file as the backup a firmware of `version` made (2 and 3 end before the user presets' objects)"""
    objs = store_objs(store)
    ids = P.IDS if version == 4 else P.IDS[:-2]
    return B.build([(o, objs[o] if o < len(objs) else b"") for o in ids], magic=P.MAGIC, version=version)


def run(name, script, **files):
    d = TMP / name
    d.mkdir()
    for k, v in files.items():
        (d / k).write_bytes(v)
    (d / "s.xy").write_text(script.replace("@D@", str(d)))
    r = subprocess.run([str(HOST), str(d / "s.xy"), str(d)], cwd=ROOT, capture_output=True, text=True)
    assert r.returncode == 0, (name, r.stdout[-900:], r.stderr[-400:])
    return d


def slot_text(path, slot):
    """a slot's dump, its own number taken out, and which user preset a sound came from: the presets are not the
    project's, and a project alone leaves the FM-1's as they are (the sound itself is in the project, and compared)"""
    text = re.sub(rf"^slot {slot}\b", "slot N", path.read_text(), flags=re.M)
    return re.sub(r'^(T\d preset )(?:user U\d+ )?(".*") (?:as loaded|\(no such preset now\))$', r"\1\2", text, flags=re.M)


def tool(argv, dev=None):
    out = io.StringIO()
    return P.main(argv, backend=dev, out=out), out.getvalue()


def refused(argv):
    err, sys.stderr = sys.stderr, io.StringIO()
    try:
        rc = P.main(argv, out=io.StringIO())
        return rc == 2 and sys.stderr.getvalue()
    finally:
        sys.stderr = err


def make_mine():
    """a store with projects in slots 1 and 5, a kit and a user preset, made by this build: what must not change"""
    d = run("mine", "bpm 111\nknob 2 engine pm\nwait 300\nusersave 2 7\nprojsave 1 first\nwait 300\nbpm 77\nprojsave 5 fifth\n"
                    "wait 300\nprojload 1\nwait 300\nstoresave @D@/s.bin\nbackup @D@/b.bkp\n")
    return (d / "s.bin").read_bytes(), (d / "b.bkp").read_bytes()


def tool_case(mine):
    T.fast()
    v2 = image_of((FIX / "store_eg2.bin").read_bytes(), 3)
    path = TMP / "v2.loom8"
    path.write_bytes(v2)
    rc, said = tool(["list", str(path)])
    assert rc == 0 and "project 1: empty" in said and re.search(r"project 2: .*BPM.*\(container version 2\)", said), said
    held, live = TMP / "held.loom8", TMP / "live.loom8"
    assert tool(["save", str(held), "--project", "2", "--from", str(path)])[0] == 0
    dev = T.FakeFM1(mine, identity="FM-1_1000", port="LOOM-8 FM-1")
    assert tool(["save", str(live), "--project", "5", "--port", "LOOM-8 FM-1"], dev)[0] == 0
    img, sections = B.split(live.read_bytes())
    assert [(t, json.loads(b)) for t, b in sections] == [("LPRJ", {"from": 5})]
    objs, whole = B.parse(img)[1], dict(B.parse(mine)[1])
    assert objs == [(o, whole[o] if o in P.objects(5) else None) for o in P.IDS]
    print("  ok    a project saved from the FM-1 and from a backup held: its parts, the rest left out, its number")

    cwd = TMP / "cwd"
    cwd.mkdir()
    dev = T.FakeFM1(mine, identity="FM-1_1000", port="LOOM-8 FM-1")
    import os
    was = os.getcwd()
    os.chdir(cwd)                                 # (the way back goes under the working directory)
    try:
        rc, said = tool(["restore", str(held), "--to", "6", "--port", "LOOM-8 FM-1", "--yes"], dev)
    finally:
        os.chdir(was)
    assert rc == 0 and dev.asked == 0 and dev.backups == 1 and len(dev.req) == 3, said
    assert next(cwd.glob("build/backups/*/before-restore.bin")).read_bytes() == mine
    sent, src = B.parse(dev.image)[1], dict(B.parse(v2)[1])
    assert dev.image[4] == VERSION and sent == [(o, src[o - 4 * 7] if o in P.objects(6) else None) for o in P.IDS]
    print("  ok    a restore to another slot: a backup first, its proof, this version's whole list with one project in it")

    several = TMP / "several.loom8"
    several.write_bytes(mine)
    assert "say which" in refused(["restore", str(several), "--to", "1", "--port", "x"])
    assert "empty" in refused(["restore", str(several), "--project", "3", "--to", "1", "--port", "x"])
    assert "empty" in refused(["save", str(TMP / "no"), "--project", "3", "--from", str(several)])
    several.write_bytes(B.build([(1, b"x")], magic=b"LM8B", version=4))
    assert "not a RESON-8" in refused(["list", str(several)])
    print("  ok    several projects and none chosen, an empty one, another firmware's file: refused, nothing sent")


def old_parts_case(mine_store):
    cases = [("store_v1.bin", 2, 1), ("store_v2.bin", 3, 1), ("store_p64.bin", 4, 2), ("store_eg2.bin", 4, 2), (None, 4, 3)]
    for fixture, bver, cver in cases:
        name = (fixture or "this build's").removesuffix(".bin")
        store = (FIX / fixture).read_bytes() if fixture else None
        if fixture:
            whole = image_of(store, bver)
            k = next(s for s in range(1, 9) if P.describe(store_objs(store)[P.objects(s)[0]]))
        else:
            whole, k = image_of(mine_store, 4), 5
        got = P.describe(dict(B.parse(whole)[1])[P.objects(k)[0]])
        assert got and got[1] == cver, (name, got)
        dst = 5 if fixture else 3
        part = P.one(whole, k, dst)
        d = run(f"old-{name.replace(' ', '-')}",
                f"storeload @D@/mine.bin\npresetsreload\nprojload 1\nwait 300\n"
                f"storesave @D@/before.bin\nrestore @D@/part.bkp\nexpect restore_rc 0\nwait 300\nstoresave @D@/after.bin\nprojload {dst}\nexpect projslot {dst - 1}\nwait 100\n"
                f"dump @D@/part.txt {dst}\nprojsave {dst}\nwait 300\nstoresave @D@/saved.bin\nprojload 1\nwait 100\n"
                f"projload {dst}\nwait 100\ndump @D@/again.txt {dst}\n"
                f"restore @D@/whole.bkp\nexpect restore_rc 0\nwait 300\npresetsreload\nprojload {k}\nwait 100\n"
                f"dump @D@/whole.txt {k}\n",
                **{"mine.bin": mine_store, "part.bkp": part, "whole.bkp": whole})
        before = store_objs((d / "before.bin").read_bytes())
        after, src = store_objs((d / "after.bin").read_bytes()), dict(B.parse(whole)[1])
        for o, was in enumerate(before):
            want = src[o + (k - dst) * 7] if o in P.objects(dst) else was
            if o in P.IDS:
                assert after[o] == want, f"{name}: object {o} is not what it should be"
        a, b = slot_text(d / "part.txt", dst), slot_text(d / "whole.txt", k)
        assert a == b, f"{name}: the project alone does not open as the whole backup's:\n" + "\n".join(
            f"  {x!r} / {y!r}" for x, y in zip(a.splitlines(), b.splitlines()) if x != y)[:900]
        saved = store_objs((d / "saved.bin").read_bytes())[P.objects(dst)[0]]
        assert P.describe(saved)[1] == P.ct_version(), name
        strip = lambda t: re.sub(r"^format \d+$|^slot N.*$|.*% of the slot.*$", "", t, flags=re.M)
        assert strip(slot_text(d / "again.txt", dst)) == strip(a), f"{name}: saved and opened again, it differs"
        print(f"  ok    {name}: backup version {bver}, container {cver}: project {k} alone to slot {dst} opens as from the "
              f"whole backup ({len(a.splitlines())} lines), nothing else changed, saved as version {P.ct_version()}")


def open_slot_case(mine_store):
    v2 = image_of((FIX / "store_eg2.bin").read_bytes(), 4)
    d = run("open", "storeload @D@/mine.bin\npresetsreload\nprojload 5\nwait 300\nexpect tempo10 770\n"
                    "restore @D@/part.bkp\nexpect restore_rc 0\nwait 6000\nexpect projslot 4\ndump @D@/a.txt 5\n"
                    "storesave @D@/after.bin\n",
            **{"mine.bin": mine_store, "part.bkp": P.one(v2, 2, 5)})
    d2 = run("open2", "storeload @D@/after.bin\npresetsreload\nprojload 5\nwait 100\ndump @D@/b.txt 5\n",
             **{"after.bin": (d / "after.bin").read_bytes()})
    fmt = lambda p: re.sub(r"^format \d+$", "", p.read_text(), flags=re.M)   # (3 once it is saved)
    assert fmt(d / "a.txt") == fmt(d2 / "b.txt")
    assert dict(B.parse(v2)[1])[P.objects(2)[0]] == store_objs((d / "after.bin").read_bytes())[P.objects(5)[0]], \
        "an autosave wrote over the project restored into the open slot"
    print("  ok    restored over the open project: opened there, and still what was restored after the autosave's time")


JS = r"""
import fs from "fs";
const [page, whole, k, to] = process.argv.slice(2);
const html = fs.readFileSync(page, "utf8");
const m = /\/\/ --- backup protocol: begin[^\n]*\n([\s\S]*?)\/\/ --- backup protocol: end/.exec(html);
const x = fs.readFileSync("app/web/backup/parts.js", "utf8");
if (!html.includes(x.trim())) throw new Error("parts.js is not in the page");
const { PB, PARTS } = new Function(`"use strict";\n${m[1]}\n${x}\nreturn { PB, PARTS };`)();
const img = new Uint8Array(fs.readFileSync(whole)), found = PB.partsOf(PB.parse(img).objs, PARTS);
const { sections } = await PARTS.save(null, k - 1);
const hex = (b) => Buffer.from(b).toString("hex");
console.log(JSON.stringify({ found: found.map((p) => [p.k + 1, p.said]), only: hex(PB.only(img, PARTS, k - 1, to - 1)),
  file: hex(PB.join(PB.only(img, PARTS, k - 1, k - 1), sections)) }));
"""


def page_case(mine):
    if not shutil.which("node"):
        print("  skip  the page (no node)")
        return
    if not (ROOT / "tools/make_pages.py").exists():       # (the public copy has no site: tools/export_public.py)
        print("  skip  the page (no tools/make_pages.py)")
        return
    import make_pages
    (TMP / "page.html").write_text(make_pages.backup_page())
    (TMP / "t.mjs").write_text(JS)
    for name, img, k in (("this build's", mine, 5), ("version 3", image_of((FIX / "store_eg2.bin").read_bytes(), 3), 2)):
        (TMP / "in.loom8").write_bytes(img)
        r = subprocess.run(["node", str(TMP / "t.mjs"), str(TMP / "page.html"), str(TMP / "in.loom8"), str(k), "6"],
                           cwd=ROOT, capture_output=True, text=True)
        assert r.returncode == 0, r.stderr[-600:]
        got = json.loads(r.stdout)
        _img, found = P.read(TMP / "in.loom8")
        assert got["found"] == [[s, said] for s, (said, _v) in sorted(found.items())], (got["found"], found)
        assert got["only"] == P.one(img, k, 6).hex()
        assert tool(["save", str(TMP / "f"), "--project", str(k), "--from", str(TMP / "in.loom8")])[0] == 0
        assert got["file"] == (TMP / "f").read_bytes().hex()
        print(f"  ok    the page, {name}: the same projects, words, image and file as the tool's")


def main():
    mine_store, mine = make_mine()
    tool_case(mine)
    old_parts_case(mine_store)
    open_slot_case(mine_store)
    page_case(mine)
    print("project backup test passed")


if __name__ == "__main__":
    main()
