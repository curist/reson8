# SPDX-License-Identifier: MPL-2.0
# The frozen wavetable reference as built: tests/host/frames_ref/frames_ref.c, copied unchanged, with the cheap-maths
# patches (tests/host/frames_ref/patches/*.patch, each listed in its SOURCES.txt) applied to a scratch copy, never to
# the frozen file. Sourced by frames_ref.sh, frames_match.sh and frames_drift.sh, each with its own directory.
#   frames_ref_src DIR [PATCH ...]    write DIR/frames_ref.c, leaving out the patches named (by file name)
frames_ref_src() {
    d="$1"
    shift
    rm -rf "$d" && mkdir -p "$d" && cp tests/host/frames_ref/frames_ref.c "$d/"
    for p in tests/host/frames_ref/patches/*.patch; do
        [ -f "$p" ] || continue
        case " $* " in *" $(basename "$p") "*) continue ;; esac
        patch -s -d "$d" -p1 < "$p"
    done
}
