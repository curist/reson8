# Building RESON-8

The application, fm1-base and felucca-bsp are all in this repository; there are no submodules. The firmware package is
`build/app/reson8.fwsc`.

For a fresh clone, on an Apple silicon Mac:

```sh
sh tools/fetch_llvm_toolchain.sh                 # the pinned pi32v2 LLVM, into build/
git clone https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK.git ../fw-AC79_AIoT_SDK
export AC79_SDK="$PWD/../fw-AC79_AIoT_SDK"       # packaging inputs only: no JieLi library is linked
export PYTHON=/path/to/python                    # a Python whose Pillow has raqm (the font generators need it)
```

The defaults for `AC79_SDK` and `PYTHON` name the maintainer's workspace, the folder above this one; so do `$WORKSPACE`
paths in the working notes under `docs/`.

```sh
make setup
make build
make host
make test
make test-san
make test-base
make check
make env
```

Firmware uses native pi32v2 LLVM only, kept at the latest release. `PI32V2_LLVM` can name an existing installation.
`tools/fetch_llvm_toolchain.sh` pins that release and installs it into `build/` (once per version; a new release is a
new version and SHA256 there). `make setup` otherwise links a copy of the same version found in the workspace
(`.jieli-image`, `fm1-loom/build`) into `build/`; it never fetches toolchains or initializes submodules.
`tools/build.sh` lists LLVM's own size settings for the unity build. A release that drops one stops the build with
"Unknown command line argument": take the name out of the list.
SDK packaging inputs remain external: set `AC79_SDK` or use the workspace `.jieli-image` default.
`PYTHON` defaults to the workspace's Pillow+raqm wrapper; override for other environments. Host tests
use the native host compiler. The inherited general-purpose platform remains otherwise intact.
`make test` runs the suite's tests in parallel (`tests/run_parallel.py`, every core; `TEST_JOBS=1` for one at a time,
`tests/run_parallel.py NAME...` for some of them) and keeps the programs they compile under `build/cache/`
(`tools/hcc`, `tests/host/old_host.sh`): what did not change is not compiled again. `make lint` runs its rules at once
too (`tools/lint.py`, which lists them). `make test-base` runs fm1-base's own suite the same way (`TESTS='NAME...'`
for some of it). `make test-san` runs every scenario in a simulator built with the address and
undefined-behaviour sanitizers (`tests/run_sanitized.py`), under `build/san/`: it fails on a memory error alone.

Every build output lives under the repository's `build/`, never under `app/`: what fm1-base's build makes (the image,
the package and its sidecars, `gen/`, `loader/`, the host simulators `host/` and `host-bt/`, the emulator `emu/`) and
what the suite writes (`tests/`, `scenarios/`) go to `build/app/`, because `tools/build.sh` sets `FM1B_OUT` to it for
`base/tools/build.py`. The suite's own headers and helpers stay in `build/gen/` and `build/host/`, the toolchains,
backups and restore packages beside them. `make check` fails while an `app/build` exists, and `make test` fails if its
run made one (`tools/lint_build_out.py`).

Scripts live under tools/ (and base/tools/); root build.sh is retained as an inherited-test compatibility
wrapper. Use Make for normal operations. `make web` needs Emscripten: this workspace keeps it in
`build/emsdk` (7.0.0, installed 2026-11-17), so `source build/emsdk/emsdk_env.sh && make web` writes the
page and the wasm to `build/app/emu/` (serve it over `http://localhost` — a wasm module and an AudioWorklet
will not load from `file://`).

Device operations, only when explicitly requested:

```sh
make info PORT='unique MIDI port name'
make backup PORT='unique MIDI port name'
make flash PORT='unique MIDI port name'
```

Flash builds first, identifies the selected running LOOM device, backs up its projects and user presets
under build/backups/, then invokes the existing app installer with its confirmation. The factory sounds
come inside the package (the app's resource region), so there is no second upload step. That backup is
projects and presets only: a unit still running LOOM keeps its user samples in LOOM's old sample bank
(`0xC1000..0xD7000`, the first 22 sectors of the bank's window 0, whose first sector holds the bank's own
`LSMP` header), which overlaps where this install writes the resource region (run A now `0xC9000..0xDC000`,
19 sectors; run B is in `USR` `0xEA000..0xFC000`, 18 sectors). The bank is replaced, not
converted, so back it up before the first `make flash` with the LOOM tree's own `tools/loom_samples.py
backup`. None of
a LOOM unit's data carries into RESON-8. Over a build whose application area ended below
`0xA3000` (every one before this map) the install clears the new store pool, `0xA3000..0xC9000`; back up the store
first (`make flash` does) and restore it after the install.
It does not install a bootloader. Keep the backup and normal workspace install/history procedure.
Resuming an interrupted update or installing over another firmware requires its separate recovery
procedure; the helper deliberately requires a running LOOM backup source.

Source revisions and retained history tags: docs/upstream/source-manifest.json. Future ports carry
original SHAs and destination-path adaptations. No git submodule operation is required.

Builds write build/app/source-provenance.json with the actual monorepo commit/dirty state, content
digest, LLVM version, SDK packaging hashes and artifact hashes. Original component SHAs are import
provenance, not a claim that modified vendored sources still equal upstream. The inherited release
workflow is preserved as docs/upstream/LOOM-release.yml.reference, outside active workflow paths. RESON-8 is published as source only.
