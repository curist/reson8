#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Charles Vestal
"""tools/fm1_backup.py against a simulated FM-1 (no hardware, no mido). Its stored set is the image the device's code
made in tests/backup_test.c (device/backup.c's format: "TSTB", version 3, 18 parts); it streams a backup in backup.c's
frames (128 bytes, then the end frame) and pulls a restore as restore_rx() does (the head, checked as the device
checks it, each record, its payload in 512s, the tail, then the question and the result). Checked: the backup written
byte for byte, asked with the app's magic (--magic, or KNOWN by the identity; another magic: no answer); a restore
(--ask: no proof) sent whole and taken only on SEL; by default a backup taken first (the way back, kept and named),
its proof sent and the restore taken with no question, but asked when the store changed after that backup; --proof
from a held backup; a MIDI Stop sent first (a playing FM-1 stops; one that plays on: STOP FIRST); a firmware older
than the proof (asked again without it); HOME, a damaged file (nothing sent), another version's (the FM-1 refuses
it), another firmware's on a KNOWN one (nothing sent), a firmware's own tool (a Kind: its identity, its version), an
FM-1 that stops asking. FakeFM1 and Link are what tests/backup_record.py and a firmware's own tests import.
    python3 tests/backup_tool_test.py IMAGE"""
import contextlib
import io
import os
import queue
import shutil
import struct
import sys
import threading
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import fm1_install as I  # noqa: E402
import fm1_backup as B  # noqa: E402


class Link:
    def __init__(self, dev):
        self.dev, self.q, self.lost = dev, queue.Queue(), False

    def send(self, pkt):
        self.dev.rx(self, bytes(pkt))
        return True

    def stop(self):                               # MIDI Stop (not SysEx: not in a transcript, the page sends none)
        self.dev.stops += 1
        if self.dev.stoppable:
            self.dev.playing = False
        return True

    def read(self, timeout):
        try:
            return self.q.get(timeout=max(timeout, 0))
        except queue.Empty:
            return None

    def drain(self):
        while not self.q.empty():
            self.q.get_nowait()

    def close(self):
        pass


def dev_frame(cmd, body):
    """backup.c's bu_frame"""
    n = len(body)
    return b"\xF0" + I.pack7(bytes([0, 0x59, cmd, n & 0xFF, n >> 8, 0]) + body + bytes([~sum(body) & 0xFF])) + b"\xF7"


class FakeFM1:
    """an FM-1 whose app keeps image's objects: its magic, version and count are the image's (the app's own)"""

    def __init__(self, image, identity="FM-1_1100", playing=False, answer=True, stall_after=None, flags=0,
                 port="TEMPLATE FM-1", stoppable=True, old=False, after_backup=None, slow_first=0.0,
                 parts=True):
        self.image, self.identity, self.playing, self.answer = image, identity, playing, answer
        self.stall_after, self.flags, self.port = stall_after, flags, port
        self.stoppable, self.old, self.after_backup = stoppable, old, after_backup   # (old: no proof; after_backup:
        self.magic, self.version, self.nobj = image[:4], *struct.unpack_from("<HH", image, 4)   # the store then)
        self.req, self.asked, self.pull, self.wanted, self.reads, self.backups = None, 0, None, None, 0, 0
        self.stops = 0
        self.parts = parts                        # (False: a firmware from before parts could be left out)
        self.slow_first, self.reqs = slow_first, []   # (slow_first: s before its first read; reqs: each request's body)

    def input_names(self):
        return [self.port]

    output_names = input_names

    def open(self, i, o):
        return Link(self)

    # ---- backup: the stored image in 128-byte frames, then the end frame (bu_step)
    def stream(self, link):
        img = bytearray(self.image)
        self.backups += 1
        if self.flags:                            # (playing: flagged in the head)
            img[8] = self.flags
            img[12:16] = struct.pack("<I", zlib.crc32(img[:12]))
            img[-4:] = struct.pack("<I", zlib.crc32(img[:-4]))
        for off in range(0, len(img), 128):
            link.q.put(dev_frame(B.BU_REQ, struct.pack("<I", off) + bytes(img[off:off + 128])))
        link.q.put(dev_frame(B.BU_END, struct.pack("<IIBB", len(img), zlib.crc32(img), 0, self.flags)))
        if self.after_backup is not None:         # (the store changed after it: a save on the FM-1)
            self.image, self.after_backup = self.after_backup, None

    # ---- restore: restore_rx()'s reads
    def puller(self, n, crc, proof=None):
        if self.playing:
            yield (B.FAIL_ADDR | B.PLAYING, 8)
            return
        got = bytearray((yield (0, 16)))
        magic, ver, cnt, _, hcrc = struct.unpack_from("<4sHHII", got)
        if magic != self.magic or ver != self.version or cnt != self.nobj or hcrc != zlib.crc32(got[:12]):
            yield (B.FAIL_ADDR | 3, 8)                # RS_E_HEAD
            return
        pos = 16
        for _ in range(self.nobj):
            r = yield (pos, 8)
            got += r
            ln = struct.unpack_from("<H", r, 2)[0]
            pos += 8
            if ln == B.LEFT:                      # (left out)
                if not self.parts:
                    yield (B.FAIL_ADDR | B.BADPART, 8)
                    return
                ln = 0
            for k in range(0, ln, 512):
                got += (yield (pos + k, min(512, ln - k)))
            pos += ln
        got += (yield (pos, 4))
        if len(got) != n or zlib.crc32(got) != crc:
            yield (B.FAIL_ADDR | 6, 8)
            return
        try:
            B.parse(bytes(got))
        except B.BackupError:
            yield (B.FAIL_ADDR | 5, 8)
            return
        if proof is not None and proof == B.proof_of(self.image):   # (bu_store_crc: the tail its backup sends now)
            self.image = bytes(got)
            yield (B.OK_ADDR, 8)
            return
        yield (B.ASK_ADDR, 8)
        self.asked += 1
        if self.answer is not True:                # False: HOME; else the FM-1's code (B.TIMEOUT: nobody answered)
            yield (B.FAIL_ADDR | (self.answer or B.DECLINED), 8)
            return
        self.image = bytes(got)
        yield (B.OK_ADDR, 8)

    def ask(self, link, addr, n):
        q = bytes([0]) + addr.to_bytes(4, "little") + bytes([n & 0xFF, n >> 8, 0])
        link.q.put(b"\xF0" + I.pack7(bytes([0, 0x59, 0x30, 8, 0, 0]) + q + bytes([~sum(q) & 0xFF])) + b"\xF7")
        self.wanted = (addr, n)

    def next(self, link, data):
        try:
            addr, n = self.pull.send(data)
        except StopIteration:
            self.pull = None
            return
        self.ask(link, addr, n)

    def rx(self, link, d):
        if d == I.HS_QUERY:
            t = self.identity.encode()
            link.q.put(b"\xF0" + I.pack7(bytes([0, 0x59, 0x11, 0, 0, 0]) + t + bytes(28 - len(t))) + b"\xF7")
            return
        f = B.parse_frame(d)
        if f and f[0] == B.BU_REQ and f[1] == self.magic:   # (main_fm1.c: only its app's magic)
            self.stream(link)
            return
        if f and f[0] == B.RS_REQ and (len(f[1]) == 8 or len(f[1]) == 12 and not self.old):   # ota_take()'s
            self.req = struct.unpack("<II" if len(f[1]) == 8 else "<III", f[1])       # checks passed; the request
            self.reqs.append(len(f[1]))
            if self.pull:                         # (busy restoring: main_fm1.c takes no request meanwhile)
                return
            self.pull = self.puller(*self.req)
            if self.slow_first:
                threading.Timer(self.slow_first, self.next, (link, None)).start()
            else:
                self.next(link, None)
            return
        u = I.unpack7(d[1:-1])
        if self.pull and self.wanted and len(u) >= 15 and u[2] == 0x30:
            addr, n = self.wanted
            if int.from_bytes(u[7:11], "little") != addr or u[11] | u[12] << 8 != n:
                return
            self.reads += 1
            if self.stall_after is not None and self.reads > self.stall_after:
                return                            # (stops asking)
            self.next(link, bytes(u[14:14 + n]))


def fast():
    I.DELAY.update(open=0, hs=0.1, hs_full=0.1, retry=0.02)
    B.DELAY.update(poll=0.02, idle=0.3, ask=0.5, first=0.3, first_proof=1.0)


def main(img_path):
    failed = 0

    def ok(cond, what):
        nonlocal failed
        print(f"{what:<66} {'ok' if cond else 'FAIL'}")
        failed += not cond

    fast()
    img = open(img_path, "rb").read()
    flags, objs = B.parse(img)
    ok(len(objs) == 18 and img[:4] == b"TSTB" and objs[0][0] == 0 and objs[1][0] == 2,
       "the device's image (backup_test) parses: TSTB, 18 parts")
    tmp = tempfile.mkdtemp()
    path = os.path.join(tmp, "fm1.bak")
    run = lambda argv, dev, **k: B.main(argv, backend=dev, out=k.pop("out", io.StringIO()), **k)  # noqa: E731

    dev = FakeFM1(img)
    out = io.StringIO()
    rc = run(["backup", path, "--magic", "TSTB"], dev, out=out)
    ok(rc == 0 and open(path, "rb").read() == img and "done" in out.getvalue(), "backup: exit 0, the file byte for byte")
    out = io.StringIO()
    ok(B.main(["info", path], out=out) == 0 and "TSTB, version 3" in out.getvalue() and "object 2" in out.getvalue(),
       "info: the file's parts")
    dev = FakeFM1(img)
    ok(run(["backup", path + "x"], dev) == 2 and not dev.backups and not os.path.exists(path + "x"),
       "backup without --magic, an FM-1 not KNOWN: exit 2, nothing asked")
    dev = FakeFM1(img)
    ok(run(["backup", path + "x", "--magic", "PLYB"], dev) == I.EXIT["stopped"] and not os.path.exists(path + "x"),
       "another magic: the FM-1 does not answer (exit 4), nothing written")
    polly = B.build(objs, magic=b"PLYB", version=2)
    dev = FakeFM1(polly, identity="FM-1_300", port="Polly FM-1")
    ok(run(["backup", path + "p"], dev) == 0 and open(path + "p", "rb").read() == polly,
       "a KNOWN firmware (Polly's identity): its magic, no --magic needed")
    out = io.StringIO()
    dev = FakeFM1(img, flags=1)
    rc = run(["backup", path + "2", "--magic", "TSTB"], dev, out=out)
    ok(rc == 0 and "playing" in out.getvalue(), "backup while playing: written, the note said")

    other = B.build([(o, d[::-1] if d else b"x" * 10) for o, d in objs], magic=b"TSTB", version=3)
    dev = FakeFM1(other)
    out = io.StringIO()
    rc = run(["restore", path, "--yes", "--ask"], dev, out=out)
    ok(rc == 0 and dev.image == img and "done" in out.getvalue(), "restore --ask: exit 0, the device holds the backup")
    ok(dev.req == (len(img), zlib.crc32(img)) and dev.asked == 1, "... the request: its size and CRC-32; asked once")
    ok("SEL yes" in out.getvalue() and not dev.backups and dev.stops == 1,
       "... the host says to answer on the FM-1; no backup first; a MIDI Stop sent")

    # the proof: a backup taken first, its tail sent; the FM-1 commits without asking
    ok(B.proof_of(other) == zlib.crc32(other[:-4]) and zlib.crc32(other) == zlib.crc32(img) == 0x2144DF1C,
       "the proof: a backup's tail (its whole CRC-32 is the residue, any backup's)")
    dev = FakeFM1(other)
    out = io.StringIO()
    wb = os.path.join(tmp, "wayback.bak")
    rc = run(["restore", path, "--yes", "--way-back", wb], dev, out=out)
    ok(rc == 0 and dev.image == img and dev.asked == 0 and "SEL" not in out.getvalue(),
       "restore with the proof: exit 0, restored, never asked")
    ok(dev.backups == 1 and dev.req == (len(img), zlib.crc32(img), B.proof_of(other)) and dev.stops == 1,
       "... a MIDI Stop, a backup first, then the request with the proof (12 bytes)")
    ok(open(wb, "rb").read() == other and f"the way back: {wb}" in out.getvalue(),
       "... the backup kept: the FM-1 as it was, named in the output")
    dev = FakeFM1(img, after_backup=other)
    here, out = os.getcwd(), io.StringIO()
    os.chdir(tmp)                                 # (the default is under the working directory's build/backups/)
    try:
        rc = run(["restore", wb, "--yes"], dev, out=out)
    finally:
        os.chdir(here)
    ok(rc == 0 and dev.image == other and dev.asked == 1,
       "... no --way-back: one of its own; a store changed after it: asked (SEL)")
    bk = os.path.join(tmp, "build", "backups")
    befores = [os.path.join(d, f) for d in (os.listdir(bk) if os.path.isdir(bk) else [])
               for f in os.listdir(os.path.join(bk, d))]
    ok(len(befores) == 1 and open(os.path.join(bk, befores[0]), "rb").read() == img and
       os.path.basename(befores[0]) == "before-restore.bak" and
       os.path.join("build", "backups", befores[0]) in out.getvalue() and not
       [f for f in os.listdir(tmp) if f.startswith("before-restore")],
       "... that file: build/backups/<time>/before-restore (as the other backups), the store first backed up")
    dev = FakeFM1(other, after_backup=img[:-4] + bytes(4), answer=False)
    out = io.StringIO()
    ok(run(["restore", path, "--yes", "--way-back", wb], dev, out=out) == 1 and dev.asked == 1 and
       "not the one the proof is of" in out.getvalue() and dev.image != img,
       "a store changed after the backup (a stale proof): asked; HOME: nothing changed")
    dev = FakeFM1(other)
    open(path + ".held", "wb").write(other)
    rc = run(["restore", path, "--yes", "--proof", path + ".held"], dev, out=io.StringIO())
    ok(rc == 0 and dev.image == img and not dev.asked and not dev.backups and dev.req[2] == B.proof_of(other),
       "--proof BACKUP: its proof, no backup taken, never asked")
    dev = FakeFM1(other)
    rc = run(["restore", path, "--yes", "--proof", path], dev, out=io.StringIO())
    ok(rc == 0 and dev.asked == 1, "--proof of another store: asked")
    dev = FakeFM1(other, slow_first=0.6)          # (a new firmware slow to its first read: past "first", not "first_proof")
    out = io.StringIO()
    rc = run(["restore", path, "--yes", "--way-back", wb], dev, out=out)
    ok(rc == 0 and dev.image == img and dev.reqs == [12] and not dev.asked and "older firmware" not in out.getvalue(),
       "a proof whose first read comes late: waited for, one request (no second, proofless one), never asked")
    dev = FakeFM1(other, old=True)
    out = io.StringIO()
    rc = run(["restore", path, "--yes", "--way-back", wb], dev, out=out)
    ok(rc == 0 and dev.image == img and dev.asked == 1 and len(dev.req) == 2 and "older firmware" in out.getvalue(),
       "a firmware older than the proof (ignores it): asked again without it, asked on the FM-1")
    dev = FakeFM1(other, playing=True)
    rc = run(["restore", path, "--yes", "--way-back", wb], dev, out=io.StringIO())
    ok(rc == 0 and dev.image == img and dev.stops == 1, "playing: the tool's MIDI Stop stops it, restored")

    # a file with the firmware's own sections (the web page's EXTRAS) after the backup's CRC-32
    secs = [("LSMP", bytes(range(256)) * 9), ("ZZZZ", b"")]
    withsec = B.join(img, secs)
    ok(B.split(withsec) == (img, secs) and B.split(img) == (img, []), "split / join: the backup and its sections")
    open(path + ".sec", "wb").write(withsec)
    dev = FakeFM1(other)
    out = io.StringIO()
    rc = run(["restore", path + ".sec", "--yes", "--way-back", wb], dev, out=out)
    ok(rc == 0 and dev.image == img and dev.req[:2] == (len(img), zlib.crc32(img)) and "LSMP, ZZZZ" in out.getvalue(),
       "restore of a file with sections: the backup alone sent, the sections named")
    out = io.StringIO()
    ok(B.main(["info", path + ".sec"], out=out) == 0 and "section LSMP 2304 bytes" in out.getvalue(),
       "info: the sections listed")
    for cut, what in ((withsec[:-1], "cut short"), (withsec[:len(img) + 20] + bytes([withsec[len(img) + 20] ^ 1]) + withsec[len(img) + 21:], "damaged")):
        open(path + ".secbad", "wb").write(cut)
        dev = FakeFM1(other)
        ok(run(["restore", path + ".secbad", "--yes"], dev) == 2 and dev.req is None,
           f"a section {what}: refused (exit 2), nothing sent")

    dev = FakeFM1(other, playing=True, stoppable=False)
    ok(run(["restore", path, "--yes", "--way-back", wb], dev) == B.EXIT["playing"] and dev.image == other,
       "playing on (the MIDI Stop not followed): STOP FIRST (exit 5), nothing changed")
    dev = FakeFM1(other, playing=True, stoppable=False)
    ok(run(["restore", path, "--yes", "--ask"], dev) == B.EXIT["playing"] and dev.image == other,
       "... --ask too")
    dev = FakeFM1(other, answer=False)
    ok(run(["restore", path, "--yes", "--ask"], dev) == 1 and dev.image == other and dev.asked == 1,
       "HOME on the FM-1: exit 1, nothing changed")
    dev = FakeFM1(other, answer=B.TIMEOUT)
    out = io.StringIO()
    ok(run(["restore", path, "--yes", "--ask"], dev, out=out) == 1 and dev.image == other and "within a minute" in out.getvalue(),
       "no answer on the FM-1 in a minute: exit 1, said so (not \"HOME\"), nothing changed")
    bad = bytearray(img)
    bad[len(bad) // 2] ^= 1
    open(path + ".bad", "wb").write(bad)
    dev = FakeFM1(other)
    ok(run(["restore", path + ".bad", "--yes"], dev) == 2 and dev.req is None,
       "a damaged file: refused here (exit 2), nothing sent")
    old = bytearray(img)                          # version 2, its CRCs right: the FM-1 (version 3) refuses it
    struct.pack_into("<H", old, 4, 2)
    struct.pack_into("<I", old, 12, zlib.crc32(old[:12]))
    struct.pack_into("<I", old, len(old) - 4, zlib.crc32(old[:-4]))
    open(path + ".v2", "wb").write(old)
    dev = FakeFM1(other)
    ok(run(["restore", path + ".v2", "--yes"], dev) == 1 and dev.req and not dev.asked and dev.image == other,
       "another version's backup: the FM-1 refuses its head (exit 1), nothing changed")
    dev = FakeFM1(polly, identity="FM-1_3000400", port="Polly FM-1")
    ok(run(["restore", path, "--yes"], dev) == I.EXIT["model"] and dev.req is None and dev.image == polly,
       "another firmware's backup on a KNOWN one (Polly): refused (exit 6), nothing sent")
    open(path + ".polly", "wb").write(polly)
    dev = FakeFM1(other)
    out = io.StringIO()
    ok(run(["restore", path + ".polly", "--yes", "--way-back", wb], dev, out=out) == 1 and len(dev.req) == 2 and
       "no backup with this file's magic" in out.getvalue() and dev.image == other,
       "another app's backup (no backup with its magic, so no proof): the FM-1 refuses its head (exit 1)")
    dev = FakeFM1(other, stall_after=5)
    ok(run(["restore", path, "--yes", "--way-back", wb], dev) == I.EXIT["stopped"] and dev.image == other,
       "the FM-1 stops asking: exit 4, nothing changed")
    dev = FakeFM1(other)
    ok(run(["restore", path], dev, ask=lambda p: False) == 1 and dev.req is None,
       "not confirmed here: cancelled, nothing sent")

    # parts left out of a backup: said, restored as they are
    part = B.build([(o, None if i >= 10 else d) for i, (o, d) in enumerate(objs)], magic=b"TSTB", version=3)
    ok([d for _, d in B.parse(part)[1]] == [d for _, d in objs[:10]] + [None] * (len(objs) - 10) and
       B.split(B.join(part, [("LSMP", b"abc")])) == (part, [("LSMP", b"abc")]), "parts left out: parsed, its sections found")
    dev, out = FakeFM1(part), io.StringIO()
    ok(run(["backup", path + "p", "--magic", "TSTB"], dev, out=out) == 0 and open(path + "p", "rb").read() == part and
       "8 of 18 parts are not in this backup" in out.getvalue(), "... a backup: kept, and said")
    dev, out = FakeFM1(other), io.StringIO()
    ok(run(["restore", path + "p", "--yes"], dev, out=out) == 0 and dev.image == part and
       "leaves those as they are" in out.getvalue(), "... a restore: sent whole, and said")
    out = io.StringIO()
    B.info(path + "p", out)
    ok(out.getvalue().count("left out") == 8, "... info lists them")

    # some parts alone (only): one object restored as another, the rest left out, from an older version's shorter backup too
    ids = [o for o, _ in objs]
    one = B.only(img, ids, {ids[4]: ids[2]}, 3)
    ok(B.parse(one)[1] == [(o, objs[2][1] if o == ids[4] else None) for o in ids], "only: one part at another's place")
    short = B.build(objs[:3], magic=b"TSTB", version=2)
    ok(B.only(short, ids, {ids[4]: ids[2]}, 3) == one, "... from an older, shorter backup: the same whole list")
    try:
        B.only(short, ids, {ids[4]: ids[5]}, 3)
        ok(False, "... a part the backup does not hold: refused")
    except B.BackupError:
        ok(True, "... a part the backup does not hold: refused")
    dev, err = FakeFM1(other, parts=False), io.StringIO()
    with contextlib.redirect_stderr(err):
        rc = run(["restore", path + "p", "--yes"], dev, out=io.StringIO())
    ok(rc == 1 and "update it" in err.getvalue() and dev.image == other, "a firmware from before parts left out: said")

    # a firmware's own tool: its kind (magic, version, parts, identity)
    kind = B.Kind(b"TSTB", 3, [o for o, _ in objs], lambda o: f"part {o}", "FM-1_11", "Template")
    dev = FakeFM1(img)
    ok(run(["backup", path + "k"], dev, kind=kind) == 0 and open(path + "k", "rb").read() == img,
       "a Kind: backup with its magic, no --magic")
    dev = FakeFM1(other, identity="FM-1_906")
    ok(run(["restore", path, "--yes"], dev, kind=kind) == I.EXIT["model"] and dev.req is None,
       "a Kind: another identity (X0X's) refused (exit 6)")
    try:
        B.parse(bytes(old), kind)
        said = ""
    except B.BackupError as e:
        said = str(e)
    ok("another version of Template" in said, "a Kind: another version said so: " + said[:40])
    try:
        B.parse(polly, kind)
        said = ""
    except B.BackupError as e:
        said = str(e)
    ok(said == "not a Template backup", "a Kind: another magic: " + said)
    shutil.rmtree(tmp)
    print("backup tool test %s" % ("FAILED" if failed else "passed"))
    return 1 if failed else 0


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1]))
