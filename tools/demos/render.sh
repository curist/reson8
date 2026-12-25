#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# RESON-8's demo songs, rendered in the host simulator: each song's score played from its song page, as a
# player would make it on the FM-1 (its tracks, scenes, song, locks and throws), to a WAV, then AAC (.m4a). The
# mixdown is the simulator's output + 6 dB: the host writes what the FM-1's codec gets, 6 dB under its full scale
# (analyze.py --master).
#
#   tools/demos/render.sh [-o OUT] [SONG ...]   (OUT default build/demos/out)
#
# SONG is a name from tools/demos/ or tools/demos/stress_test/, including names in a script's DEMO_NAMES.
# tools/demo_scores.py generates the scores in build/demos/scores/. With no names, render every song.
# Each song's script describes the arrangement in its docstring.
#
# STEMS=1: also, per song, into build/demos/run_<song>/stems/: each track alone with its FX returns (T1.wav ..), the
# tracks without the FX (dry.wav), and the mix taken before the master's stages (raw: the groups summed; eq;
# comp: no limiter) (app/host.c LOOM_SOLO, LOOM_MST), as the host writes them: 6 dB under the codec's full scale and
# unlimited, so they add up to raw.wav.
# PYTHON: a Python with numpy and scipy (default /opt/homebrew/bin/python3.14, else python3; analyze.py's).
# HOST_PYTHON: a Python that can build the simulator: build.sh's generators need Pillow, and libraqm for the fonts
# (default: the PYTHON this script was called with when that has Pillow, else the workspace's tools/py-raqm.sh, else
# python3). The simulator is rebuilt on every run — an existing binary is not a fresh one — so what is rendered is the
# sources as they are now, or nothing. Prints each song's stats (voices, the modelled load) and the levels check.
set -eu
cd "$(dirname "$0")/../.."
ROOT=$(pwd)
OUT=build/demos/out
if [ "${1:-}" = -o ]; then                       # (the option, not a positional: a song named first must stay a song)
    [ $# -ge 2 ] || { echo "render: -o needs a directory: tools/demos/render.sh [-o OUT] [SONG ...]"; exit 2; }
    OUT=$2
    shift 2
fi
SONGS="$*"
if [ -z "${PYTHON:-}" ]; then
    if [ -x /opt/homebrew/bin/python3.14 ]; then PYTHON=/opt/homebrew/bin/python3.14; else PYTHON=python3; fi
fi
export LOOM_LOAD="${LOOM_LOAD:-0}"   # the overload guard fed 0 %, not this computer's timing: the same render every time
if ! "$PYTHON" -c "import numpy, scipy" 2>/dev/null; then
    echo "render: $PYTHON lacks numpy or scipy (set PYTHON to one that has them)"
    exit 1
fi
# the build's Python, looked for before PYTHON is spent on analyze.py: the generators need Pillow and libraqm, which
# a Python with numpy and scipy need not have (WORKSPACE is make's, the tree's parent: its tools/py-raqm.sh is make's
# PYTHON default)
: "${WORKSPACE:=$(dirname "$ROOT")}"
if [ -z "${HOST_PYTHON:-}" ]; then
    for c in "$PYTHON" "$WORKSPACE/tools/py-raqm.sh" python3; do
        if "$c" -c 'import PIL' 2>/dev/null; then HOST_PYTHON=$c; break; fi
    done
fi
if [ -z "${HOST_PYTHON:-}" ] || ! "$HOST_PYTHON" -c 'import PIL' 2>/dev/null; then
    echo "render: no Python with Pillow for the host build (set HOST_PYTHON; make's default is tools/py-raqm.sh)"
    exit 1
fi
mkdir -p build/demos "$OUT"
# the host simulator, built on every run: an existing executable is not a fresh one, so a source or DSP edit would
# otherwise render the previous implementation without a word. build.sh takes PYTHON for its generators (the fonts
# need Pillow and libraqm, which analyze.py's Python need not have); its output is kept so a compile error is read.
echo "render: building the host simulator"
if ! PYTHON=$HOST_PYTHON sh tools/build.sh --host; then
    echo "render: the host simulator did not build, so nothing was rendered (the errors are above)"
    exit 1
fi
# the scores, made from the songs with this host (songkit checks every name against it)
SCORES=$("$HOST_PYTHON" tools/demo_scores.py $SONGS) || { echo "render: the scores were not made"; exit 2; }
for f in $SCORES; do
    s=$(basename "$f" .xy)
    d=build/demos/run_$s
    rm -rf "$d" && mkdir -p "$d"
    echo "== $s"
    rc=0
    build/app/host/reson8_host "$f" "$d" > "$d/log.txt" 2>&1 || rc=$?
    # the simulator's layout audit (gfx_loom.c): none of the songs' screens is flagged; a LAYOUT line is printed
    # below as a note, not a failure (the audio is still good)
    if [ $rc -ne 0 ] && { grep -qE '^(FAIL|demo: |line [0-9]+: unknown)' "$d/log.txt" || [ ! -f "$d/loom_demo_$s.wav" ]; }; then
        tail -20 "$d/log.txt"
        exit 1
    fi
    grep -E '^(stats|demo|LAYOUT)' "$d/log.txt" || true
    "$PYTHON" tools/demos/analyze.py --master "$d/loom_demo_$s.wav" "$d/mix_$s.wav"
    if [ "${STEMS:-0}" = 1 ]; then
        mkdir -p "$d/stems"
        stem() {   # NAME VAR=VALUE ...
            n=$1; shift
            mkdir -p "$d/stems/.$n"
            env "$@" build/app/host/reson8_host "$f" "$d/stems/.$n" > /dev/null 2>&1
            mv "$d/stems/.$n/loom_demo_$s.wav" "$d/stems/$n.wav" && rm -rf "$d/stems/.$n"
        }
        for t in 1 2 3 4 5 6 7 8; do stem "T$t" LOOM_MST=raw LOOM_SOLO="$t,fx1,fx2" & done
        stem dry LOOM_MST=raw LOOM_SOLO=1,2,3,4,5,6,7,8 &
        for m in raw eq comp; do stem "$m" LOOM_MST=$m & done
        wait
        echo "   stems: $d/stems/"
    fi
    "$PYTHON" tools/demos/analyze.py "$d/mix_$s.wav"
    if command -v afconvert >/dev/null 2>&1; then
        afconvert -f m4af -d aac -b 128000 "$d/mix_$s.wav" "$OUT/loom_demo_$s.m4a"
    else
        ffmpeg -loglevel error -y -i "$d/mix_$s.wav" -c:a aac -b:a 128k "$OUT/loom_demo_$s.m4a"
    fi
    ls -l "$OUT/loom_demo_$s.m4a" | awk '{printf "   %s: %.2f MB\n", $NF, $5 / 1048576}'
done
