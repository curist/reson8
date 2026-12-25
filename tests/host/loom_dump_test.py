#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""(local fork) tools/loom_dump.py: tests/host/dump_make.xy's project as a backup (fm1_backup.build from the simulator's
store), dumped; the refusals, the playing mark, a file with the web page's sections. From the repository, after
./build.sh --host:  python3 tests/host/loom_dump_test.py"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "base/tools"))
sys.path.insert(0, str(ROOT / "tools"))
import fm1_backup as B  # noqa: E402
import loom_empty_backup as E  # noqa: E402

HOST = ROOT / "build/app/host/reson8_host"
TOOL = ROOT / "tools/loom_dump.py"
TMP = Path(tempfile.mkdtemp(prefix="loom_dump_test_", dir=ROOT / "build/app"))


def store_objs(path):
    """the simulator's storesave file -> {obj: payload} (absent ones left out)"""
    data, pos, o, out = path.read_bytes(), 0, 0, {}
    while pos < len(data):
        n = struct.unpack_from("<i", data, pos)[0]
        pos += 4
        if n > 0:
            out[o] = data[pos:pos + n]
            pos += n
        o += 1
    return out


def backup_of(objs, flags=0, version=None, patch=None, upto=None):
    up0 = 2 + E.define("NPROJ") * E.define("PROJ_NOBJ")   # (APP_BACKUP_OBJS: the kits, the slots', OBJ_UP0, OBJ_UP1)
    ids = [1] + list(range(2, up0)) + [up0, up0 + 1]
    ids = ids[:upto] if upto else ids                    # (an older version's image: the list's first objects)
    recs = [(i, bytes(objs.get(i, b""))) for i in ids]
    if patch:
        recs = [(i, patch(i, d)) for i, d in recs]
    return B.build(recs, flags=flags, magic=struct.pack("<I", E.define("APP_BACKUP_MAGIC")),
                   version=E.define("APP_BACKUP_VERSION") if version is None else version)


def run(image, *args, host=None):
    f = TMP / "in.bin"
    f.write_bytes(image)
    cmd = [sys.executable, str(TOOL), str(f), *args] + (["--host", str(host)] if host else [])
    return subprocess.run(cmd, capture_output=True, text=True)


def made():
    out = TMP / "make"
    out.mkdir(exist_ok=True)
    r = subprocess.run([str(HOST), str(ROOT / "tests/host/dump_make.xy"), str(out)], cwd=ROOT, capture_output=True,
                       text=True)
    assert r.returncode == 0, r.stdout[-500:]
    return store_objs(ROOT / "build/app/tests/dump/dump.store")


def test_default_open(objs):
    r = run(backup_of(objs))
    assert r.returncode == 0, r.stderr
    assert r.stdout.splitlines()[0] == "slot 2 (open)", r.stdout[:200]
    assert '"grand"' in r.stdout


def test_two_runs_identical(objs):
    assert run(backup_of(objs), "--all").stdout == run(backup_of(objs), "--all").stdout


def test_slot_flag(objs):
    r = run(backup_of(objs), "--slot", "3")
    assert r.returncode == 0 and r.stdout.strip() == "slot 3: empty", r.stdout + r.stderr


def test_empty_backup(objs):
    r = run(E.image(), "--all")
    assert r.returncode == 0, r.stderr
    for s in range(1, 9):
        assert f"slot {s}: empty" in r.stdout.splitlines()


def test_refuse_version(objs):
    r = run(backup_of(objs, version=E.define("APP_BACKUP_VERSION") + 1))
    assert r.returncode == 2 and "version" in r.stderr, (r.returncode, r.stderr)


def test_older_version(objs):
    """a version-3 backup (no user presets' objects: what the build before LOOM b471084's port made) dumps as this
    version's does -- the firmware restores it (APP_BACKUP_VERSION_MIN); a version under the minimum is refused"""
    ver, n = E.define("APP_BACKUP_VERSION"), 2 + E.define("NPROJ") * E.define("PROJ_NOBJ")
    old = run(backup_of(objs, version=ver - 1, upto=n), "--all")
    assert old.returncode == 0, old.stderr
    assert old.stdout == run(backup_of(objs), "--all").stdout
    r = run(backup_of(objs, version=E.define("APP_BACKUP_VERSION_MIN") - 1, upto=n))
    assert r.returncode == 2 and "version" in r.stderr, (r.returncode, r.stderr)


CT_HEAD, CT_ENT, CT_ARENA, CT_SETG = 20, 16, 0x80000000, 0x47544553


def container(obj):
    """(count, the inline bodies' start) of a project's object 0"""
    count = struct.unpack_from("<H", obj, 6)[0]
    return count, CT_HEAD + CT_ENT * count


def restamp(d):
    """the header CRC: bytes 0..15 and the whole table"""
    count, body_at = container(d)
    struct.pack_into("<I", d, 16, zlib.crc32(bytes(d[:16]) + bytes(d[CT_HEAD:body_at])) & 0xFFFFFFFF)


def section(obj, tag):
    """(index, off, len, crc) of a section of a project's object 0"""
    count, _body_at = container(obj)
    for i in range(count):
        t, off, ln, crc = struct.unpack_from("<IIII", obj, CT_HEAD + CT_ENT * i)
        if t & ~CT_ARENA == tag:
            return i, off, ln, crc
    raise SystemExit("loom_dump_test: no section %08x" % tag)


def test_refuse_old_format(objs):
    """an older LOOM store is refused, not converted: this build reads the container's version 1
    only, so LOOM's format word (21) is a version it does not read"""
    def patch(i, d):
        if i != slot2(0):
            return d
        d = bytearray(d)
        struct.pack_into("<H", d, 4, 21)              # the container's version, as LOOM's word
        return bytes(d)
    r = run(backup_of(objs, patch=patch), "--slot", "2")
    assert r.returncode == 2 and "format" in r.stderr, (r.returncode, r.stdout, r.stderr)


def test_refuse_foreign_identity(objs):
    """a LOOM backup is refused at the door: the magic is this build's alone, and nothing of a LOOM-8 unit's is
    restored into RESON-8"""
    up0 = 2 + E.define("NPROJ") * E.define("PROJ_NOBJ")   # (APP_BACKUP_OBJS: the kits, the slots', OBJ_UP0, OBJ_UP1)
    ids = [1] + list(range(2, up0)) + [up0, up0 + 1]
    r = run(B.build([(i, bytes(objs.get(i, b""))) for i in ids], magic=b"LM8B",
                    version=E.define("APP_BACKUP_VERSION")))
    assert r.returncode == 2 and "not a" in r.stderr, (r.returncode, r.stderr)


def test_playing_flag(objs):
    r = run(backup_of(objs, flags=1))
    assert r.returncode == 0, r.stderr
    assert r.stdout.splitlines()[0] == "taken while playing: unsaved changes left out", r.stdout[:120]


def test_sections(objs):
    plain = run(backup_of(objs)).stdout
    r = run(B.join(backup_of(objs), [("SMPL", b"x" * 10)]))
    assert r.returncode == 0 and r.stdout == plain, r.stderr


def test_stale_host(objs):
    old = TMP / "reson8_host_old"
    shutil.copy2(HOST, old)
    t = (ROOT / "app/project.c").stat().st_mtime - 100
    os.utime(old, (t, t))
    r = run(backup_of(objs), host=old)
    assert r.returncode == 3 and "./build.sh --host" in r.stderr, (r.returncode, r.stderr)


def slot2(k):
    return 2 + 1 * E.define("PROJ_NOBJ") + k            # OBJ_PROJ(1, k)


def test_name_bad_utf8(objs):
    """a tool name whose 12th byte is cleared by the loader in the middle of a UTF-8 sequence: the dump escapes
    non-printable bytes so loom_dump can decode the text"""
    def patch(i, d):
        if i != slot2(0):
            return d
        d = bytearray(d)
        idx, off, ln, _crc = section(d, CT_SETG)
        _count, body_at = container(d)
        at = body_at + off                          # SETG body starts at settings byte 8 (name[0])
        d[at:at + 12] = b"1234567890\xc3\xa9"     # loader clears byte 11 (0xa9), leaving a lone 0xc3
        body = bytes(d[body_at + off:body_at + off + ln])
        struct.pack_into("<I", d, CT_HEAD + CT_ENT * idx + 12, zlib.crc32(body) & 0xFFFFFFFF)
        restamp(d)
        return bytes(d)
    r = run(backup_of(objs, patch=patch), "--slot", "2")
    assert r.returncode == 0, (r.returncode, r.stderr[-400:])
    assert "\nname 1234567890\\xc3\n" in r.stdout, r.stdout[:400]


def test_unreadable_settings(objs):
    """settings the firmware rejects (tempo 0.5): the FM-1 opens defaults there; the dump says so, not a project. The
    tempo now lives in SETG's body, so the section's own CRC is re-stamped too: the refusal is semantic"""
    def patch(i, d):
        if i != slot2(0):
            return d
        d = bytearray(d)
        idx, off, ln, _crc = section(d, CT_SETG)
        _count, body_at = container(d)
        at = body_at + off + (20 - 8)                 # settings_t tempo_x10 at 20, the body starting at settings 8
        struct.pack_into("<H", d, at, 5)
        body = bytes(d[body_at + off:body_at + off + ln])
        struct.pack_into("<I", d, CT_HEAD + CT_ENT * idx + 12, zlib.crc32(body) & 0xFFFFFFFF)
        restamp(d)
        return bytes(d)
    r = run(backup_of(objs, patch=patch), "--slot", "2")
    assert r.returncode == 0 and r.stdout.strip() == \
        "slot 2: unreadable: its settings; the FM-1 would open defaults", r.stdout[:300]


def test_unreadable_stream(objs):
    """the patterns' objects gone: unreadable, not every pattern empty, and the dump names why"""
    r = run(backup_of(objs, patch=lambda i, d: b"" if slot2(1) <= i <= slot2(6) else d), "--slot", "2")
    assert r.returncode == 0 and r.stdout.strip() == \
        "slot 2: unreadable: its patterns: every copy is torn; the FM-1 would open defaults", r.stdout[:300]


def test_sources_cover_output():
    """what the dump's words come from: a simulator older than any of these is stale"""
    import loom_dump as L
    have = {str(p.relative_to(ROOT)) for p in L.sources()}
    for want in ["app/project.c", "app/dsp/synth.c", "tools/presets/lib.py", "tools/gen_presets.py",
                 "base/host/plat_host.c", "app/fm1.toml"]:
        assert want in have, want


def main():
    objs = made()
    tests = [v for k, v in globals().items() if k.startswith("test_")]
    try:
        for t in tests:
            t(objs) if t.__code__.co_argcount else t()
            print(f"  ok    {t.__name__}")
    finally:
        shutil.rmtree(TMP, ignore_errors=True)
    print(f"  ok    loom_dump: {len(tests)} tests")


if __name__ == "__main__":
    main()
