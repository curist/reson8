#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/device.py's install contract: `make flash` is done only when the instruments' region is on the FM-1.

The real confirm_region against a stub device and a fake transport, as base/device/res.c' res_rx and the restore's
transfer (backup.c) behave on the wire: a unit that holds this build's region answers RES_REQ 0 at once and is asked
for no byte; one without it pulls the payload in 512-byte read requests (every one of them supplied) and answers 0;
one whose written payload does not check answers RES_E_CHECK, and then make's flash path stops with a message naming
the region. No MIDI port is opened and nothing is installed.

  uv run --no-project python tests/host/install_contract_test.py
"""
import contextlib
import io
import queue
import re
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "base/tools"))
sys.path.insert(0, str(ROOT / "tools"))
import fm1_backup as B  # noqa: E402
import fm1_install as I  # noqa: E402
import fm1_resources as R  # noqa: E402
import fm1pkg_make as PK  # noqa: E402
import make_site  # noqa: E402
import device as D  # noqa: E402

BLOCK = 512                      # ota_read's request (chip/ota.c), one 512-byte block at a time


def payload_len():
    """FM1B_RES_LEN as this tree builds it: tools/gen_instruments.py's payload, generated here so the contract models this
    build and not a number copied beside it (the sets' bytes are committed; no ./build.sh is needed)"""
    with tempfile.TemporaryDirectory() as d:
        out = Path(d) / "instr_res.bin"
        subprocess.run([sys.executable, str(ROOT / "tools/gen_instruments.py"), str(out)], check=True,
                       capture_output=True)
        return len(out.read_bytes())


PAYLOAD_LEN = payload_len()
RES_E_CHECK = 22                 # device/res.c: the payload as written does not check
RES_E_BUILD = 20                 # the region is another build's than the FM-1 runs
PRODUCT = 'FM-1_1000000'
RES_BASE, RES2_BASE = 0xC1000, 0xEA000
IDENTITY = 'FM-1_1000000  [running]  port: FM-1 install contract\n'   # fm1_install.py --info's line


def request(addr, n, fl=0):
    """the FM-1's read request (chip/ota.c ota_read: cmd 0x30, addr, len), as fm1_install.parse_request reads it"""
    body = bytearray([0x00, 0x59, 0x30, (n + 8) & 0xFF, ((n + 8) >> 8) & 0xFF, 0, fl])
    body += addr.to_bytes(4, "little") + bytes([n & 0xFF, (n >> 8) & 0xFF, 0])
    body.append(~sum(body[6:]) & 0xFF)
    return b"\xF0" + I.pack7(body) + b"\xF7"


def note(addr):
    """the FM-1's report: a read request of 8 bytes at RS_OK_ADDR, or RS_FAIL_ADDR | code (unia.c rs_note,
    ota_read)"""
    return request(addr, 8)


class FakeLink:
    """the USB-MIDI link of a simulated FM-1, on the resource path only: it answers RES_REQ as res_rx does and pulls
    the payload as the restore does. present: the FM-1 holds this build's region already; code: the code it reports
    after the transfer (0: the payload checked)"""

    def __init__(self, payload, present=False, code=0):
        self.payload, self.crc, self.present, self.code = payload, zlib.crc32(payload), present, code
        self.q = queue.Queue()
        self.sent = []           # the host's frames
        self.asked = []          # the offsets the FM-1 asked the host for, in order
        self.written = b""       # the payload's bytes the host sent, in order
        self.lost = False        # a disconnection: fm1_install.MidoLink.lost
        self.closed = 0
        self.reqs = 0            # RES_REQ frames received
        self.req = None          # (length, crc) of the last RES_REQ

    def drain(self):
        while not self.q.empty():
            self.q.get_nowait()

    def read(self, timeout):
        try:
            return self.q.get_nowait()
        except queue.Empty:
            return None

    def send(self, pkt):
        self.sent.append(pkt)
        frame = B.parse_frame(pkt)
        if not frame:
            return True
        cmd, body = frame
        if cmd == R.RES_REQ:
            n, crc = struct.unpack("<II", body)
            self.reqs += 1
            self.req = (n, crc)
            if (n, crc) != (len(self.payload), self.crc):
                self.q.put(note(B.FAIL_ADDR | RES_E_BUILD))
            elif self.present:
                self.q.put(note(B.OK_ADDR))                    # it holds them already: nothing to send
            elif self.code:
                self.q.put(note(B.FAIL_ADDR | self.code))
            else:
                for off in range(0, len(self.payload), BLOCK):   # (ota_read: the host answers each in turn)
                    self.asked.append(off)
                    self.q.put(request(off, min(BLOCK, len(self.payload) - off)))
                self.q.put(note(B.OK_ADDR))
        else:
            addr, n = int.from_bytes(body[1:5], "little"), int.from_bytes(body[5:8], "little")
            if addr < len(self.payload):                        # a read request answered; else the note's echo
                self.written += body[8:8 + n]
        return True

    def close(self):
        self.closed += 1


def device(link):
    """a stub device in base/tools/fm1_backup.find's shape (link, id, name)"""
    return I.Device(link, I.Identity('FM-1_1000000', 'FM-1', 0), 'FM-1 install contract')


def payload():
    return bytes((i * 7 + 3) & 0xFF for i in range(PAYLOAD_LEN))


def res_bytes(data):
    """a NAME-res.bin as base/tools/build.py's res_file writes it: the commit record, its own CRC-32, the payload"""
    head = struct.pack("<7I", R.MAGIC, len(data), zlib.crc32(data), 0, 0, 0, 0)
    return head + struct.pack("<I", zlib.crc32(head)) + data


def region_file(folder, data, name="res-test"):
    path = Path(folder) / f"{name}-res.bin"
    path.write_bytes(res_bytes(data))
    return path


def package_file(folder, a_bytes, b_bytes=None, name="reson8", product=PRODUCT, b_at=RES2_BASE):
    """a synthetic .fwsc (valid UFW header/entries, no SDK) with a type-101 res.bin at 0xC1000 and, when
    b_bytes is given, a type-102 extra at b_at (0xEA000)"""
    res = res_bytes(a_bytes)
    extras = [(res_bytes(b_bytes), b_at)] if b_bytes is not None else []
    ota = b"FELUCCA-LOADER-1" + bytes(64)
    raw = PK.ufw(b"\xFF" * 0x4000, ota, product, res, RES_BASE, extras)
    p = Path(folder) / f"{name}.fwsc"
    p.write_bytes(raw)
    return p


RUNS = []      # the subprocesses make's device helper ran (a fake: no MIDI, no install)
STORE = {}     # the backup the fake writes: {obj: payload}


def fake_run(argv, **kw):
    """fm1_install.py --info, the backup and the install, as a successful run; the backup writes STORE's image"""
    RUNS.append(list(argv))
    if "backup" in argv:
        Path(argv[argv.index("backup") + 1]).write_bytes(B.build(sorted(STORE.items()), magic=b"R8BK", version=3))
    return subprocess.CompletedProcess(argv, 0, stdout=IDENTITY if "--info" in argv else "")


def flash(folder, res, found, out=None, pkg=None):
    """make's flash path with its subprocesses faked: --port, the backup, the installer, the region. -> the
    SystemExit's message, None: flash finished. out: a StringIO that keeps what it printed"""
    del RUNS[:]
    res = Path(res)
    if pkg is None:
        if res.is_file():
            pkg = package_file(folder, R.payload_of(res.read_bytes())[0], None, name="reson8")
        else:
            pkg = Path(folder) / "reson8.fwsc"
    with mock.patch.object(subprocess, "run", fake_run), \
            mock.patch.object(D, "BACKUPS", Path(folder) / "backups"), \
            mock.patch.object(D, "RES", res), \
            mock.patch.object(D, "PKG", pkg), \
            mock.patch.object(D, "open_device", lambda port, backend=None: found), \
            contextlib.redirect_stdout(io.StringIO() if out is None else out):
        try:
            D.main(["flash", "--port", "FM-1 install contract"])
        except SystemExit as e:
            return str(e)
    return None


def installed():
    return [a for a in RUNS if any("reson8.fwsc" in str(x) for x in a)]


def test_present(folder):
    """the FM-1 holds this build's region: one RES_REQ answered 0, not a byte moved"""
    data = payload()
    link = FakeLink(data, present=True)
    rc = D.confirm_region(device(link), region_file(folder, data), out=io.StringIO())
    assert rc == 0, rc
    assert link.reqs == 1 and link.req == (len(data), zlib.crc32(data)), (link.reqs, link.req)
    assert link.asked == [], link.asked
    assert link.written == b"", len(link.written)
    assert link.closed == 1, link.closed


def test_accepted(folder):
    """none there: the FM-1 pulls the whole payload in 512-byte requests, each answered, and reports 0"""
    data = payload()
    link = FakeLink(data)
    rc = D.confirm_region(device(link), region_file(folder, data), out=io.StringIO())
    assert rc == 0, rc
    assert len(link.asked) == -(-len(data) // BLOCK) > 1, len(link.asked)   # (the payload is past one block now)
    assert link.written == data, len(link.written)
    assert link.closed == 1, link.closed


def test_failed_check(folder):
    """the FM-1's check of what was written fails: its code comes back, not 0"""
    data = payload()
    link = FakeLink(data, code=RES_E_CHECK)
    rc = D.confirm_region(device(link), region_file(folder, data), out=io.StringIO())
    assert rc == RES_E_CHECK, rc
    assert link.reqs == 1, link.reqs
    assert link.asked == [] and link.written == b"", (link.asked, len(link.written))
    assert link.closed == 1, link.closed


def test_flash_stops(folder):
    """make's flash path: RES_E_CHECK there is a failed flash, not a degraded instrument"""
    data = payload()
    res = region_file(folder, data)
    msg = flash(folder, res, device(FakeLink(data, code=RES_E_CHECK)))
    assert msg and "instruments' region" in msg, msg
    assert str(RES_E_CHECK) in msg, msg
    assert (f"uv run --with mido --with python-rtmidi python base/tools/fm1_resources.py {res.relative_to(ROOT)}"
            f" --port 'FM-1 install contract'") in msg, msg


def test_flash_done(folder):
    """the region accepted: flash is done (the installer ran, the payload is on the FM-1, it is closed)"""
    data = payload()
    link = FakeLink(data)
    assert flash(folder, region_file(folder, data), device(link)) is None
    assert installed(), RUNS
    assert link.written == data and link.closed == 1, (len(link.written), link.closed)


def test_flash_never_waits_on_a_prompt(folder):
    """make flash passes --yes: PORT already chose the unit, its identity is checked and it is backed up first, so the
    installer must not sit on a y/N question — it did, and a background job waited on it forever"""
    data = payload()
    assert flash(folder, region_file(folder, data), device(FakeLink(data))) is None
    argv = installed()
    assert argv and '--yes' in argv[0] and '--no-resources' in argv[0], argv


def two_payloads():
    a = bytes((i * 7 + 3) & 0xFF for i in range(1500))
    b = bytes((i * 13 + 5) & 0xFF for i in range(700))
    return a, b


def test_two_run_strict(folder):
    """strict path: a package with a type-102 member at 0xEA000 needs both sidecars, and the single RES_REQ carries
    the logical payload A then B (one request, the installer bypassed with --no-resources)"""
    a, b = two_payloads()
    sub = Path(folder) / "two"
    sub.mkdir()
    pkg = package_file(sub, a, b)
    res = sub / "reson8-res.bin"
    res.write_bytes(res_bytes(a))
    (sub / "reson8-res2.bin").write_bytes(res_bytes(b))
    link = FakeLink(a + b)
    assert flash(sub, res, device(link), None, pkg=pkg) is None
    argv = installed()
    assert argv and '--no-resources' in argv[0], argv
    assert link.reqs == 1, link.reqs
    assert link.req == (len(a) + len(b), zlib.crc32(a + b)), link.req
    assert link.written == a + b, len(link.written)
    assert len(link.asked) == -(-(len(a) + len(b)) // BLOCK) > 1, len(link.asked)


def test_two_run_sidecars_required(folder):
    """a missing B sidecar, or a valid-but-wrong-build B sidecar, is refused before the installer runs"""
    a, b = two_payloads()
    sub = Path(folder) / "miss"
    sub.mkdir()
    pkg = package_file(sub, a, b)
    res = sub / "reson8-res.bin"
    res.write_bytes(res_bytes(a))
    msg = flash(sub, res, device(FakeLink(a + b)), None, pkg=pkg)
    assert msg and "second-run sidecar" in msg and not installed(), (msg, RUNS)
    res2 = sub / "reson8-res2.bin"
    res2.write_bytes(res_bytes(bytes((i * 3 + 1) & 0xFF for i in range(len(b)))))   # a valid record, another build
    msg = flash(sub, res, device(FakeLink(a + b)), None, pkg=pkg)
    assert msg and "does not match" in msg and not installed(), (msg, RUNS)
    res2.write_bytes(res_bytes(b))
    assert flash(sub, res, device(FakeLink(a + b)), None, pkg=pkg) is None and installed()


def test_one_run_package_strict(folder):
    """an old one-run package (no type-102 at 0xEA000) installs with A alone"""
    a, _b = two_payloads()
    sub = Path(folder) / "one"
    sub.mkdir()
    pkg = package_file(sub, a, None)
    res = sub / "reson8-res.bin"
    res.write_bytes(res_bytes(a))
    link = FakeLink(a)
    assert flash(sub, res, device(link), None, pkg=pkg) is None
    assert link.reqs == 1 and link.req == (len(a), zlib.crc32(a)) and link.written == a


class DummyLink:
    def close(self):
        pass


class StubUpdater:
    """fm1_install.Updater's shape for the direct CLI path: the firmware write is a no-op, the resource push real"""
    def __init__(self, backend, port=None):
        self.backend, self.port = backend, port

    def find(self):
        return device(DummyLink())

    def install(self, dev, image, product, step, digest=None, classic=False):
        self.installed = product


def direct_cli(folder, pkg, link):
    """run fm1_install.py's direct CLI path against an in-process stub Updater and fake device link -> exit code"""
    out = io.StringIO()
    with mock.patch.object(I, "Updater", StubUpdater), \
            mock.patch.object(B, "find", lambda backend, port: device(link)):
        rc = I.main([str(pkg), "--yes"], backend=object(), out=out, ask=lambda _p: True)
    return rc, out.getvalue()


def test_direct_cli_one_request(folder):
    """direct fm1_install.py path: one RES_REQ over A+B (the logical length and CRC), and a failed push is not
    reported as success"""
    a, b = two_payloads()
    sub = Path(folder) / "direct"
    sub.mkdir()
    pkg = package_file(sub, a, b)
    (sub / "reson8-res.bin").write_bytes(res_bytes(a))
    (sub / "reson8-res2.bin").write_bytes(res_bytes(b))
    link = FakeLink(a + b)
    rc, text = direct_cli(sub, pkg, link)
    assert rc == 0, (rc, text)
    assert link.reqs == 1, link.reqs
    assert link.req == (len(a) + len(b), zlib.crc32(a + b)), link.req
    assert link.written == a + b, len(link.written)
    # a push the FM-1 rejects (RES_E_CHECK) is a failed install exit, not success
    bad = FakeLink(a + b, code=RES_E_CHECK)
    rc2, text2 = direct_cli(sub, pkg, bad)
    assert rc2 != 0 and bad.reqs == 1, (rc2, text2)
    # one-run package: A alone
    sub1 = Path(folder) / "direct1"
    sub1.mkdir()
    pkg1 = package_file(sub1, a, None)
    (sub1 / "reson8-res.bin").write_bytes(res_bytes(a))
    link1 = FakeLink(a)
    rc3, text3 = direct_cli(sub1, pkg1, link1)
    assert rc3 == 0 and link1.reqs == 1 and link1.req == (len(a), zlib.crc32(a)) and link1.written == a, (rc3, text3)


def test_flash_without_a_region_file(folder):
    """a build without build/app/reson8-res.bin: fail naming the file, before anything is installed"""
    msg = flash(folder, Path(folder) / "build/app/reson8-res.bin", device(FakeLink(payload())))
    assert msg and "reson8-res" in msg, msg
    assert not installed(), RUNS


def ct_frame(magic, version):
    """a container's frame (app/container.h): magic, u16 version, one section; only the head is read here"""
    head = struct.pack("<IHHII", magic, version, 1, 0, 0)
    ent = struct.pack("<4I", 0x47544553, 0, 4, 0)
    return head + struct.pack("<I", zlib.crc32(head + ent)) + ent + bytes(4)


def ct_version():
    """this tree's CT_VERSION, read from app/container.h as the helper reads it"""
    return int(re.search(r"#define CT_VERSION (\d+)u", (ROOT / "app/container.h").read_text()).group(1))


def test_flash_warns_newer_store(folder):
    """the unit's store holds a project (slot 3), user kits and user presets of a container version this build does not read:
    flash says so before it installs -- this build leaves them unread and unwritten, an older one may not -- and goes
    on; a store of this build's version says nothing"""
    data = payload()
    v = ct_version()
    proj0 = 2                                        # app.h OBJ_PROJ0, PROJ_NOBJ 7 objects a slot
    STORE.update({1: ct_frame(0x52505352, v + 1), proj0: ct_frame(0x384E5352, v),
                  proj0 + 8 * 7: ct_frame(0x52505352, v + 1),     # (OBJ_UP0: U1..U32)
                  proj0 + 2 * 7: ct_frame(0x384E5352, v + 1),
                  proj0 + 2 * 7 + 1: b"RSN8\xff\xff"})              # (a slot's later object: never read as a frame)
    out = io.StringIO()
    try:
        assert flash(folder, region_file(folder, data), device(FakeLink(data)), out) is None
    finally:
        STORE.clear()
    text = out.getvalue()
    assert installed(), RUNS
    assert "newer" in text and "slot 3" in text and "user kits" in text and "user presets U1..U32" in text, text
    assert "slot 1" not in text, text
    assert text.index("slot 3") < text.index("Installing"), text
    STORE.update({1: ct_frame(0x52505352, v), proj0: ct_frame(0x384E5352, v)})
    out = io.StringIO()
    try:
        assert flash(folder, region_file(folder, data), device(FakeLink(data)), out) is None
    finally:
        STORE.clear()
    assert "newer" not in out.getvalue(), out.getvalue()


def test_publishers(folder):
    """make_site.py and make_pages.py refuse a missing or mismatched sidecar before replacing their output"""
    a, b = two_payloads()
    # ---- make_site: a minimal app and release package (FM-1_11xxxxxx)
    app = Path(folder) / "siteapp"
    (app / "build" / "emu").mkdir(parents=True)
    (app / "build" / "emu" / "app.wasm").write_bytes(b"wasm")
    (app / "site").mkdir()
    (app / "site" / "landing.md").write_text("{{VERSION}} {{PKG}}\n", encoding="utf-8")
    (app / "docs").mkdir()
    (app / "docs" / "MANUAL.md").write_text("manual\n", encoding="utf-8")
    (app / "fm1.toml").write_text('name = "TST"\nid_prefix = "FM-1_11"\nresources = "r.bin"\n'
                                   'resources2 = "r2.bin"\n', encoding="utf-8")
    site = Path(folder) / "site"
    site.mkdir()
    pkg = package_file(site, a, b, name="tst-0.1", product="FM-1_11000000")
    res = site / "tst-0.1-res.bin"
    res.write_bytes(res_bytes(a))
    res2 = site / "tst-0.1-res2.bin"
    out = Path(folder) / "site_out"
    out.mkdir()
    (out / "keep.txt").write_text("old output")

    msg = None
    try:
        make_site.main(app, pkg, "0.1", out)
    except SystemExit as e:
        msg = str(e)
    assert msg and ("res2" in msg or "second-run" in msg) and (out / "keep.txt").exists(), msg
    res2.write_bytes(res_bytes(bytes((i * 5 + 1) & 0xFF for i in range(len(b)))))
    msg = None
    try:
        make_site.main(app, pkg, "0.1", out)
    except SystemExit as e:
        msg = str(e)
    assert msg and "does not match" in msg and (out / "keep.txt").exists(), msg
    res2.write_bytes(res_bytes(b))
    make_site.main(app, pkg, "0.1", out)
    assert not (out / "keep.txt").exists()
    assert (out / "firmware" / "tst-0.1-res2.bin").read_bytes() == res_bytes(b)
    assert '"res2"' in (out / "install" / "index.html").read_text(encoding="utf-8")

    if not (ROOT / "tools/make_pages.py").exists():       # (the public copy has no site: tools/export_public.py)
        return
    import make_pages as pages
    # ---- make_pages: the same refusal before its output is replaced (it validates before touching emu/manual)
    root = Path(folder) / "pages_root"
    (root / "app").mkdir(parents=True)
    (root / "app" / "fm1.toml").write_text(
        'resources = "r.bin"\nresources2 = "r2.bin"\nresources_what = "sounds"\n'
        'resources_what_ja = "sounds"\n', encoding="utf-8")
    pkgp = package_file(site, a, b, name="loom-0.1", product="FM-1_10010203")
    res_p = site / "loom-0.1-res.bin"
    res_p.write_bytes(res_bytes(a))
    res2_p = site / "loom-0.1-res2.bin"
    out_p = Path(folder) / "pages_out"
    out_p.mkdir()
    (out_p / "keep.txt").write_text("old output")
    old_src = pages.SRC
    pages.SRC = root
    try:
        msg = None
        try:
            pages.main(pkgp, "0.1", out_p)
        except SystemExit as e:
            msg = str(e)
        assert msg and ("res2" in msg or "second-run" in msg) and (out_p / "keep.txt").exists(), msg
        res2_p.write_bytes(res_bytes(bytes((i * 5 + 1) & 0xFF for i in range(len(b)))))
        msg = None
        try:
            pages.main(pkgp, "0.1", out_p)
        except SystemExit as e:
            msg = str(e)
        assert msg and "does not match" in msg and (out_p / "keep.txt").exists(), msg
    finally:
        pages.SRC = old_src


def test_flash_store_too_big(folder):
    """more saved objects than this build's pool has sectors: refused before installing, as the FM-1 would refuse the
    restore once the install has erased the store; exactly as many go on, and the end says how to restore"""
    data = payload()
    pool = D.store_pool()
    objs = {2 + i: b"x" for i in range(pool + 1)}
    objs[1] = b"kits"                                  # (the user kits: not pooled, not counted)
    objs[2 + pool + 1] = b""                           # (an empty object takes no sector)
    STORE.update(objs)
    try:
        msg = flash(folder, region_file(folder, data), device(FakeLink(data)))
        assert msg and "nothing installed" in msg and str(pool + 1) in msg and not installed(), (msg, RUNS)
        del STORE[2]
        out = io.StringIO()
        assert flash(folder, region_file(folder, data), device(FakeLink(data)), out) is None
        assert installed() and "fm1_backup.py restore" in out.getvalue(), out.getvalue()
    finally:
        STORE.clear()


def main():
    (ROOT / "build/gen").mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="install_contract_", dir=ROOT / "build/gen") as folder:
        test_present(folder)
        print("  ok   the region already on the FM-1: 0, no byte moved")
        test_accepted(folder)
        print("  ok   none there: one 512-byte request answered, 0")
        test_failed_check(folder)
        print("  ok   RES_E_CHECK: 22")
        test_flash_stops(folder)
        print("  ok   flash stops, naming the instruments' region and the repair")
        test_flash_done(folder)
        print("  ok   the region accepted: flash done")
        test_flash_never_waits_on_a_prompt(folder)
        print("  ok   flash never waits on a prompt: --yes --no-resources (single owner of the push)")
        test_flash_without_a_region_file(folder)
        print("  ok   no res file: fail before installing, naming the file")
        test_flash_warns_newer_store(folder)
        print("  ok   a store of a newer container version (a project, the presets): warned before installing")
        test_flash_store_too_big(folder)
        print("  ok   more objects than the pool's sectors: refused before installing; as many: installed")
        test_two_run_strict(folder)
        print("  ok   two-run strict path: one RES_REQ over A+B, installer --no-resources")
        test_two_run_sidecars_required(folder)
        print("  ok   two-run package: missing or wrong-build B sidecar refused before installing")
        test_one_run_package_strict(folder)
        print("  ok   old one-run package installs with A alone")
        test_direct_cli_one_request(folder)
        print("  ok   direct CLI path: one RES_REQ over A+B (or A alone), failed push is an error exit")
        test_publishers(folder)
        print("  ok   make_site.py/make_pages.py refuse missing or mismatched sidecars before replacing output")
    print("install contract: ok")


if __name__ == "__main__":
    main()
