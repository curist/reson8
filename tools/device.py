"""Make's device helper: selected device, backup first, then the existing app installer (unattended), then the instruments'
region.

Firmware identity/storage stay LOOM-compatible during Step 0. Never installs a bootloader.

The instruments are not in the app: they are the platform's resource region, build/app/reson8-res.bin (fm1-base's
device/res.c; its directory, app/instruments.h, while the instruments are Phase 2's). The platform's own loader stays lenient about
it — base/tools/fm1_install.py writes the region after an update if it can and never fails the install over it,
leaving a firmware that says the instruments are missing. `make flash` is the strict one: it is done only when the region is
on the FM-1, and says so and exits non-zero when it is not.
"""
import argparse
import re
import struct
from datetime import datetime, timezone
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
BACKUPS = ROOT / 'build/backups'
PKG = ROOT / 'build/app/reson8.fwsc'
RES = ROOT / 'build/app/reson8-res.bin'        # a default build's region file (--release, --no-ble: another name)

sys.path.insert(0, str(ROOT / 'base/tools'))
import fm1_backup as B  # noqa: E402
import fm1_install as I  # noqa: E402
import fm1_resources as R  # noqa: E402


def open_device(port, backend=None):
    """the FM-1, once the update's reboot has finished (fm1_install.install_resources's wait: 20 tries, ~10 s, as an
    immediate reopen turns a slow reboot into a spurious failure); None: it did not answer"""
    backend = I.MidoBackend() if backend is None else backend
    for _ in range(20):
        try:
            return B.find(backend, port)
        except I.InstallError:
            time.sleep(0.5)
    return None


def confirm_region(dev, res_path, out=None, res2=None):
    """the region on the FM-1: fm1_resources.push (0: it holds it already, or wrote and checked it), else its code;
    -1: the transfer failed (a refusal of the file, the FM-1 or the link). Pushes A+B as one request when the
    second-run sidecar is beside it (res2, or NAME-res2.bin). Closes the link."""
    out = sys.stdout if out is None else out
    try:
        p2 = Path(res2) if res2 is not None else R.res2_path(res_path)
        b = p2.read_bytes() if p2 is not None and p2.is_file() else None
        return R.push(dev, Path(res_path).read_bytes(), out, b)
    except (R.ResError, I.InstallError, OSError) as e:
        print(f"the instruments' region: {e}", file=out)
        return -1
    finally:
        dev.link.close()


CT_MAGIC_PROJ, CT_MAGIC_PRES = b'RSN8', b'RSPR'          # app/container.h: a project's object 0, the presets object
OBJ_PRESETS, OBJ_PROJ0, PROJ_NOBJ, NPROJ = 1, 2, 7, 8      # app/app.h
OBJ_UP0 = OBJ_PROJ0 + NPROJ * PROJ_NOBJ                     # (OBJ_UP0, OBJ_UP1: the user presets, after the slots)


def ct_version():
    """this build's container version (app/container.h CT_VERSION)"""
    return int(re.search(r'^#define CT_VERSION (\d+)u', (ROOT / 'app/container.h').read_text(), re.M)[1])


def newer_objects(path, version):
    """what in a backup this build cannot read: the user presets and each slot whose container's version is past
    `version` -> ["slot 3 (version 3)", ...]. A backup that is not there or not one says nothing (the backup's own
    checks are fm1_backup's): this is a warning, not a gate"""
    try:
        image, _sections = B.split(Path(path).read_bytes())
        _flags, objs = B.parse(image)
    except (OSError, B.BackupError):
        return []
    out = []
    for obj, data in objs:
        if obj == OBJ_PRESETS:
            what, magic = 'the user kits', CT_MAGIC_PRES
        elif obj in (OBJ_UP0, OBJ_UP0 + 1):
            what, magic = f'user presets U{(obj - OBJ_UP0) * 32 + 1}..U{(obj - OBJ_UP0) * 32 + 32}', CT_MAGIC_PRES
        elif obj >= OBJ_PROJ0 and (obj - OBJ_PROJ0) % PROJ_NOBJ == 0:
            what, magic = f'slot {(obj - OBJ_PROJ0) // PROJ_NOBJ + 1}', CT_MAGIC_PROJ
        else:
            continue
        if len(data) >= 6 and data[:4] == magic and struct.unpack_from('<H', data, 4)[0] > version:
            out.append(f'{what} (version {struct.unpack_from("<H", data, 4)[0]})')
    return out


def store_pool():
    """this build's store pool in 4 KiB sectors, one a saved object (app/app.h APP_STORE_POOL_N)"""
    return int(re.search(r'^#define APP_STORE_POOL_N (\d+)u', (ROOT / 'app/app.h').read_text(), re.M)[1])


def pooled_objects(path):
    """how many objects of a backup go to the pool, the empty ones aside (backup.c rs_fits counts the same). An install
    that moves the pool erases it, and the FM-1 refuses a restore of more objects than the pool has sectors: that has
    to be known before the install, not after. A file that is not a backup raises (B.BackupError, OSError)"""
    image, _sections = B.split(Path(path).read_bytes())
    _flags, objs = B.parse(image)
    return sum(1 for obj, data in objs if OBJ_PROJ0 <= obj < OBJ_UP0 + 2 and len(data))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('action', choices=('info', 'backup', 'flash'))
    ap.add_argument('--port', required=True)
    args = ap.parse_args(argv)
    if not args.port.strip():
        ap.error("set PORT to a unique MIDI port name")
    def run(tool, *argv):
        return subprocess.run([sys.executable, str(ROOT / tool), *argv], cwd=ROOT,
                              check=True, capture_output=True, text=True).stdout
    identity = run('base/tools/fm1_install.py', '--info', '--port', args.port)
    print(identity, end='', flush=True)
    if args.action == 'info':
        return
    if 'FM-1_10' not in identity or '[running]' not in identity:
        raise SystemExit('Backup requires a running LOOM firmware; identify/handle other firmware separately.')
    folder = BACKUPS / datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S.%fZ')
    folder.mkdir(parents=True)
    (folder / 'device.txt').write_text(identity)
    # the backup's magic is the running firmware's app.h APP_BACKUP_MAGIC: ours ("R8BK"), or the LOOM build's
    # ("LM8B") on a unit being installed over, which is exactly the case a first install meets
    for magic in ('R8BK', 'LM8B'):
        try:
            print(run('base/tools/fm1_backup.py', 'backup', str(folder / 'projects.bin'), '--magic', magic,
                      '--port', args.port), end='', flush=True)
            break
        except subprocess.CalledProcessError:
            if magic == 'LM8B':
                raise
    (folder / 'magic.txt').write_text(magic)
    print(f'Backup complete: {folder}', flush=True)
    if args.action == 'flash':
        # a store a newer build wrote: this build refuses those objects and leaves them unwritten --
        # NEW PROJECT and the autosave pass a slot by -- but SAVE TO there, a user preset's save, or a build before that
        # rule replaces them. Said before the install; the backup above holds them
        newer = newer_objects(folder / 'projects.bin', ct_version())
        if newer:
            print(f'WARNING: the FM-1 holds a newer container format than this build reads (version '
                  f'{ct_version()}): {", ".join(newer)}. This build will not open them and leaves them as they are, '
                  f'but SAVE TO that slot or a user preset save replaces them. To keep working with them, install the '
                  f'build that wrote them; this backup holds them: {folder}', flush=True)
        # (a LOOM unit's objects are other things, and none of them carries over)
        held = pooled_objects(folder / 'projects.bin') if magic == 'R8BK' else 0
        if held > store_pool():
            raise SystemExit(f'flash: nothing installed. The FM-1 holds {held} saved objects and this build has room for '
                             f'{store_pool()}, so if the install moves the store, the backup could not be restored whole. '
                             f'Delete or shrink a project on the FM-1 and flash again; this backup holds them all: {folder}')
        # Keep the existing installer's confirmation and package checks.
        if not RES.is_file():
            raise SystemExit(f'flash: {RES.relative_to(ROOT)} is missing, so the instruments\' region cannot follow the '
                             f'firmware (a --release build writes reson8-<VERSION>-res.bin, a --no-ble one reson8-usb-res.bin): '
                             f'build it, then flash again')
        # both sidecars against the package's own members (B's need is its type-102 member at 0xEA000) before anything
        # is installed, so a missing or wrong-build sidecar stops here, not after the firmware is written
        try:
            raw = PKG.read_bytes()
            R.require_sidecars(raw, RES, R.res2_path(RES))
        except (OSError, R.ResError) as e:
            raise SystemExit(f'flash: {PKG.relative_to(ROOT)}: {e}')
        # --yes: `make flash PORT=...` is the confirmation. The unit is the one PORT names (a mistyped port finds no
        # device rather than another one), its identity has just been checked, and it is backed up above; a prompt here
        # only hangs whatever runs make without a terminal (it did, twice, in a job). A direct fm1_install.py still asks.
        # --no-resources: this tool is the one owner of the push on the strict path (it sends A+B in one request);
        # the installer must not push A alone first.
        print('Installing (no prompt: PORT chose this unit, its identity is checked, it is backed up above)', flush=True)
        subprocess.run([sys.executable, str(ROOT / 'base/tools/fm1_install.py'),
                        str(PKG), '--port', args.port, '--yes', '--no-resources'], cwd=ROOT, check=True)
        dev = open_device(args.port)
        rc = confirm_region(dev, RES) if dev else -1
        if rc:
            raise SystemExit(f"flash: the instruments' region is not on the FM-1 (code {rc}); repair it with "
                             f'uv run --with mido --with python-rtmidi python '
                             f'base/tools/fm1_resources.py {RES.relative_to(ROOT)} --port {args.port!r}')
        print("The instruments' region: on the FM-1", flush=True)
        if magic == 'R8BK':
            print(f"If the project slots are empty now, this build moved the store. Put the projects back with\n"
                  f"  uv run --with mido --with python-rtmidi python base/tools/fm1_backup.py restore "
                  f"{(folder / 'projects.bin').relative_to(ROOT)} --magic R8BK --port {args.port!r}", flush=True)

if __name__ == '__main__':
    main()
