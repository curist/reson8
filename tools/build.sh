#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Build the LOOM-derived baseline with vendored fm1-base (see BUILDING.md).
#   ./build.sh [--demo | --release X.Y] [--host | --web]   (--demo: with screen mirroring, for demos)
#   PI32V2_LLVM      the pi32v2 LLVM toolchain (default: build/pi32v2-llvm-23.1.8-5, tools/fetch_llvm_toolchain.sh)
#   AC79_SDK         JieLi AC79 SDK checkout (default: ~/fw-AC79_AIoT_SDK)
#   PYTHON           a Python with Pillow (and libraqm, for the fonts; on macOS Homebrew's)
set -e
cd "$(dirname "$0")/.."
# every build output under the repository's build/, never under app/ (2026-12-18): base/tools/build.py writes to
# FM1B_OUT in place of the app's own build/ (the image, the package, gen/, loader/, host/, emu/; the tests' outputs beside them)
FM1B_OUT=$(pwd)/build/app
export FM1B_OUT
: "${AC79_SDK:=$HOME/fw-AC79_AIoT_SDK}"
export AC79_SDK
[ "${JIELI:-0}" = 0 ] || { echo "build: RESON-8 uses native LLVM only" >&2; exit 1; }
# Firmware requires native LLVM; host/web retain their native toolchains.
llvm=
for d in "${PI32V2_LLVM:-}" build/pi32v2-llvm-23.1.8-5 ../.jieli-image/pi32v2-llvm-23.1.8-5; do
    if [ -n "$d" ] && [ -x "$d/bin/clang" ]; then
        llvm=$(cd -- "$d" && pwd)         # (absolute: the build's generators run from app/)
        break
    fi
done
if [ -n "$llvm" ]; then
    PI32V2_LLVM=$llvm
    export PI32V2_LLVM
else
    case " $* " in
        *" --host "*|*" --web "*) ;;
        *) echo "build.sh: no pi32v2 LLVM toolchain${PI32V2_LLVM:+ at $PI32V2_LLVM,} in build/ or" \
                "../.jieli-image/ (make setup, or set PI32V2_LLVM)" >&2
           exit 1;;
    esac
    unset PI32V2_LLVM
fi
# ld.lld: strings that end another share its bytes (-O2), and functions of the same code are kept once (--icf=safe:
# never one whose address is taken, -faddrsig's tables). LOOM b3b8c7c's defaults (base/tools/build.py tc's LLVM arm)
: "${FM1B_OPEN_LDFLAGS=-O2 --icf=safe}" "${FM1B_OPEN_CFLAGS=-faddrsig}"
# LOOM 3aacb093: outline the main loop's repeated code (unity) only. size_fns.py marks the rest nooutline: what an
# interrupt may reach, the RAM code. Not the o2 units' COLD functions (4b22f80b, FM1B_OPEN_PASS_CFLAGS): on unit 1
# (2026-12-18, record 90) it saved 544 B and cost prep +0.3-0.4 and seq +0.15-0.25 points of aud all on long_exp and
# rainysunday (synth_prepare and seq.c's per-step code calling outlined runs), over the 0.5 points a KB we pay for
if [ "${XY_SIZE:-1}" != 0 ]; then
    : "${FM1B_OPEN_UNITY_CFLAGS=-mllvm -enable-machine-outliner}"
    export FM1B_OPEN_UNITY_CFLAGS
fi
export FM1B_OPEN_LDFLAGS FM1B_OPEN_CFLAGS
PY="${PYTHON:-python3}"
[ -f base/tools/build.py ] || { echo "build.sh: missing vendored base/tools/build.py; checkout is incomplete"; exit 1; }
"$PY" tools/gen_compdb.py || echo "build.sh: compile_commands.json not written (the editor's view only)" >&2
"$PY" -c 'import PIL' 2>/dev/null || { echo "build.sh: $PY has no Pillow (pip3 install Pillow)"; exit 1; }
log=$(mktemp "${TMPDIR:-/tmp}/reson8-build.XXXXXX")   # the build's report, kept for the resource file it packaged
trap 'rm -f "$log"' EXIT
build() {                                    # base/tools/build.py app, its report shown and kept
    st=0
    FM1B_DEFER_PUBLISH=1 "$PY" base/tools/build.py app "$@" >"$log" 2>&1 || st=$?  # (publish only after the checks)
    cat "$log"
    return "$st"
}
# the bootloader selects the highest window of the part that reads as an update request before it validates it
# (m-bootloader src/core.c core_request_scan): refuse an image whose app or region bytes would shadow a real one.
# Every span the build packaged comes from its own list; while the checks run the sidecars are still at their
# temporary names (publish renames them after the gate and c1_stack.py pass).
gate() {
    set -- build/app/reson8.bin                 # (a build with no resources: the app image alone, not a failure)
    if [ -f build/app/gen/regions.txt ]; then
        while IFS='=' read -r path base; do
            [ -n "$path" ] || continue
            if [ -f "$path.tmp" ]; then path="$path.tmp"; fi
            set -- "$@" --span "$path=$base"
        done < build/app/gen/regions.txt
    fi
    uv run --no-project python tools/check_boot_records.py "$@"
}
publish() {
    "$PY" base/tools/build.py app --publish     # (rename the deferred package and sidecars into place)
}
if [ "${1:-}" = "--demo" ]; then             # a demo build: screen mirroring for the viewer (base/web/mirror,
    shift                                    # base/tools/fm1_mirror.py), spending the pool's spare; never a release
    case " $* " in *" --release "*) echo "build.sh: --demo is never a release"; exit 1;; esac
    export FM1B_MIRROR=1 FM1B_POOL_SPARE=0 FM1B_BACKUP=0  # (no backup and restore: its buffer is 3.8 KB of the pool, which the mirror needs; USB audio stays, to record a demo)
    build "$@"
    case " $* " in *" --host "*|*" --web "*) exit 0;; esac
    gate                                     # (the demo's own ciphertext: a normal build says nothing about it)
    publish
    mkdir -p build/mirror                    # the viewer, fm1-base's, with LOOM-8's name (Chrome or Edge: Web MIDI)
    sed 's/{{NAME}}/LOOM-8/g' base/web/mirror/index.html > build/mirror/index.html
    echo "mirror   $(pwd)/build/mirror/index.html"
    exit 0
fi
build "$@"
case " $* " in *" --host "*|*" --web "*) exit 0;; esac
gate
"$PY" tools/c1_stack.py build/app/reson8.dis   # (local fork) the second core's stack: the deepest voice must fit
"$PY" tools/cache_ram_reach.py build/app/reson8.dis   # what is in the cache RAM: nothing the second core or a DMA reaches
publish                                        # only now: package and sidecars into their final names
