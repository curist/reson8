#!/bin/sh
# Locate existing toolchain assets; never initialize submodules or silently download.
set -eu
cd "$(dirname "$0")/.."
: "${WORKSPACE:=$(cd .. && pwd)}"
dest=${PI32V2_LLVM:-$PWD/build/pi32v2-llvm-23.1.8-5}
if [ ! -x "$dest/bin/clang" ]; then
    for candidate in "$WORKSPACE/.jieli-image/pi32v2-llvm-23.1.8-5" \
        "$WORKSPACE/fm1-loom/build/pi32v2-llvm-23.1.8-5"; do
        if [ -x "$candidate/bin/clang" ]; then
            if [ -e "$dest" ] || [ -L "$dest" ]; then
                echo "setup: invalid toolchain at $dest; set PI32V2_LLVM explicitly" >&2
                exit 1
            fi
            mkdir -p "$(dirname "$dest")"
            ln -s "$candidate" "$dest"
            break
        fi
    done
fi
[ -x "$dest/bin/clang" ] || { echo "setup: set PI32V2_LLVM to the existing native LLVM toolchain" >&2; exit 1; }
[ -d "$AC79_SDK/cpu/wl82/tools" ] || { echo "setup: AC79_SDK packaging inputs not found" >&2; exit 1; }
"$PYTHON" -c 'from PIL import features; assert features.check("raqm"), "Pillow needs raqm"'
echo "setup: LLVM and existing SDK/font inputs ready; no submodules"
