#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The sound gate's own refusals (tools/preset_gate.py), which the presets' numbers cannot show:
#  * a renderer that writes a complete, clean set of renders and then exits nonzero must stop the gate -- whatever it
#    wrote is not read, because the recorded dry peaks are waived in the levels step (tools/preset_levels.py
#    --baseline), not by this check. The regression: a shim that wrote levels.txt and exited 2 was accepted (exit 0),
#    because the gate read the renderer's status for diagnostics only once levels.txt parsed.
#  * a directory that already exists is refused, and what is in it untouched. The regression: an existing --dir was
#    accepted and emptied, deleting a sentinel WAV.
# The control for the first is the same shim, the same files, exiting 0: the gate gets past the render stage, so the
# shim's output really is one the gate would otherwise read.
# Two cases render through the real renderer (a path with a space; an empty preset list), and it builds the host
# simulator with build.sh, which wants a Python that has Pillow: they need PYTHON set to one (the workspace's
# "$WORKSPACE/tools/py-raqm.sh") and say so by name without it -- a missing Pillow must not read as a FAIL of what the
# case is about. Everything else runs either way. The suite runs it with RENDER_HOST_BUILT=1 (tools/render_presets.sh):
# the host make test built is the one they render with.
#   tests/host/preset_gate_test.sh      (needs uv for numpy; the gate renders nothing here)
set -eu
cd "$(dirname "$0")/../.."
D=build/host/preset-gate
bad=0
ok() { echo "  ok   $*"; }
no() { echo "  FAIL $*"; bad=1; }
rm -rf "$D" && mkdir -p "$D"
if ! command -v uv >/dev/null 2>&1; then
    echo "  skip preset-gate (no uv: the gate needs numpy)"
    exit 0
fi
GATE="uv run --offline --no-project --with numpy python tools/preset_gate.py"
# can the renderer build? (it uses "${PYTHON:-python3}" for build.sh --host: the same interpreter checked here)
RENDERS=1
"${PYTHON:-python3}" -c 'import PIL' 2>/dev/null || RENDERS=0
NEEDS_PYTHON="needs PYTHON with Pillow for the renderer's build: export PYTHON=\$WORKSPACE/tools/py-raqm.sh"
# the tags the gate expects, from the gate's own definition (no second spelling of the render's names)
uv run --offline --no-project --with numpy python -c \
    'import sys; sys.path.insert(0, "tools"); import preset_gate; print("\n".join(preset_gate.tags()))' > "$D/tags.txt"

# the shim: every tag's WAV with signal in it and a levels.txt with no flag, then its own exit status
cat > "$D/shim.sh" <<'EOF'
#!/bin/sh
# a renderer for tests/host/preset_gate_test.sh: writes what the gate would accept, then exits $SHIM_STATUS
OUT=
while [ $# -gt 0 ]; do
    case "$1" in
        --roles) echo "the recorded baseline used the common phrase" >&2; exit 1 ;;
        --out) OUT=$2; shift 2 ;;
        --baseline) shift 2 ;;                  # (the levels step's waiver: this shim never renders)
        *) shift ;;
    esac
done
"${PYTHON:-python3}" - "$OUT" "$(dirname "$0")/tags.txt" <<'PY'
import os, sys, wave
from pathlib import Path
d, rows = Path(sys.argv[1]), []
d.mkdir(parents=True, exist_ok=True)
for tag in Path(sys.argv[2]).read_text().split():
    with wave.open(str(d / (tag + ".wav")), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(44100)
        w.writeframes(b"\x00\x10" * 64)         # (a sample of 4096: signal, as the gate asks)
    rows.append(f"{tag:<32s} -6.0 -20.0 +0.0 -20.0 -30.0 -25.0")
if os.environ.get("SHIM_SKIP_ROW"):            # (a levels row left out: case 10)
    rows = rows[:-1]
(d / "levels.txt").write_text("\n".join(rows) + "\n")
PY
exit "${SHIM_STATUS:-0}"
EOF
chmod +x "$D/shim.sh"

# 1. the shim exits 2 after writing everything: the gate must stop on that, naming the renderer's status
SHIM_STATUS=2 $GATE --render "$D/shim.sh" --dir "$D/late-fail" > "$D/late-fail.log" 2>&1 && gate=0 || gate=$?
if [ "$gate" != 0 ] && grep -q 'the renderer failed (exit 2)' "$D/late-fail.log"; then
    ok "a renderer that writes clean renders and exits 2 stops the gate (exit $gate): $(grep -o 'the renderer failed.*' "$D/late-fail.log")"
else
    sed 's/^/       /' "$D/late-fail.log"; no "the gate did not stop on the renderer's exit 2 (exit $gate)"
fi

# 2. the control: the same files, the shim exiting 0 -- the gate reads them (it gets past the renders)
SHIM_STATUS=0 $GATE --render "$D/shim.sh" --dir "$D/clean" > "$D/clean.log" 2>&1 || true
if ! grep -q 'the renderer failed' "$D/clean.log" && grep -q 'presets into' "$D/clean.log"; then
    ok "... and the control: the same renders with exit 0 are read (the difference is the status, not the files)"
else
    sed 's/^/       /' "$D/clean.log"; no "the control run was refused at the renderer too: the case above proves nothing"
fi

# 3. a directory that exists is refused, and nothing in it is touched
mkdir -p "$D/taken" && printf 'a WAV from an earlier run' > "$D/taken/01-sentinel.wav"
$GATE --render "$D/shim.sh" --dir "$D/taken" > "$D/taken.log" 2>&1 && gate=0 || gate=$?
if [ "$gate" != 0 ] && grep -q 'exists: give a directory this run makes' "$D/taken.log" &&
        [ "$(cat "$D/taken/01-sentinel.wav")" = 'a WAV from an earlier run' ]; then
    ok "an existing --dir is refused (exit $gate) and its sentinel survives"
else
    sed 's/^/       /' "$D/taken.log"; no "an existing --dir was not refused, or its contents were touched (exit $gate)"
fi

# 4. the gate reserves the directory itself, before any renderer runs: one that tries to make it finds it there (the
#    directory is made by the mkdir that reserves it, so nothing can appear between a check and its use)
cat > "$D/race.sh" <<'EOF'
#!/bin/sh
# a renderer for tests/host/preset_gate_test.sh: tries to make the output directory itself, and says whether it could
OUT=
while [ $# -gt 0 ]; do
    case "$1" in
        --out) OUT=$2; shift 2 ;;
        *) shift ;;
    esac
done
if mkdir "$OUT" 2>/dev/null; then
    echo "made it: the gate had not reserved it" > "$(dirname "$0")/race.txt"
else
    echo "the gate had already made it" > "$(dirname "$0")/race.txt"
fi
exit 2
EOF
chmod +x "$D/race.sh"
$GATE --render "$D/race.sh" --dir "$D/race-dir" > "$D/race.log" 2>&1 || true
if [ "$(cat "$D/race.txt" 2>/dev/null)" = "the gate had already made it" ]; then
    ok "the gate's mkdir reserves the directory before the renderer runs: the renderer cannot make it"
else
    sed 's/^/       /' "$D/race.log"; no "the renderer could still make the directory itself ($(cat "$D/race.txt" 2>/dev/null))"
fi

# 5. the renderer refuses a directory that is not this run's and never empties one (it used to rm what was there)
mkdir -p "$D/not-ours" && printf 'a WAV from an earlier run' > "$D/not-ours/01-sentinel.wav"
if sh tools/render_presets.sh --roles --out "$D/not-ours" --baseline tests/fixtures/preset_gate_baseline.txt \
        > "$D/not-ours.log" 2>&1; then gate=0; else gate=$?; fi
if [ "$gate" != 0 ] && grep -q 'is not empty: give a directory this run makes' "$D/not-ours.log" &&
        [ "$(cat "$D/not-ours/01-sentinel.wav")" = 'a WAV from an earlier run' ]; then
    ok "the renderer refuses a non-empty --out (exit $gate) and deletes nothing in it"
else
    sed 's/^/       /' "$D/not-ours.log"; no "the renderer used a directory that was not this run's (exit $gate)"
fi

# 6. a checkout path with a space: the waiver's path (and the directory's) reach the levels step as one argument each
SPACED="$D/a checkout with a space"
mkdir -p "$SPACED"
ln -sfn "$PWD" "$SPACED/root"
cp tests/fixtures/preset_gate_baseline.txt "$SPACED/baseline copy.txt"
if [ "$RENDERS" = 0 ]; then
    echo "  skip a path with a space: $NEEDS_PYTHON"
elif sh "$SPACED/root/tools/render_presets.sh" --roles --engine frames --out "$SPACED/roles out" \
        --baseline "$SPACED/baseline copy.txt" > "$SPACED/run.log" 2>&1; then
    gate=0
    if [ -s "$SPACED/roles out/levels.txt" ] && grep -q "this run's directory is $SPACED/roles out" "$SPACED/run.log"; then
        ok "a path with a space: the renderer's --out and --baseline arrive as one argument each"
        # PH_KEYS holds its second Bb chord for 620 ms. The common phrase never plays it.
        if grep -q '^wait 620$' "$SPACED/roles out/"*-frames-frames.xy; then
            ok "--roles reached the player and frames played the keys phrase"
        else
            no "--roles did not play the keys phrase on frames"
        fi
    else
        sed 's/^/       /' "$SPACED/run.log" | tail -6; no "a path with a space rendered, but not where it said"
    fi
else
    gate=$?
    if grep -q 'has no Pillow' "$SPACED/run.log"; then
        echo "  skip a path with a space: $NEEDS_PYTHON"
    else
        sed 's/^/       /' "$SPACED/run.log" | tail -6; no "a path with a space broke the renderer (exit $gate)"
    fi
fi

# 7. a directory the renderer cannot list is not an empty one: an earlier run's WAV behind mode 300, named as one of
#    this build's renders, must not be counted as this run's (the listing's failure used to read as "nothing there",
#    and a render that wrote nothing then left the old WAV to be measured)
mkdir -p "$D/unreadable" && printf 'a WAV from an earlier run' > "$D/unreadable/01-hybrid-grand.wav"
chmod 300 "$D/unreadable"
if sh tools/render_presets.sh --roles --out "$D/unreadable" > "$D/unreadable.log" 2>&1; then gate=0; else gate=$?; fi
chmod 700 "$D/unreadable"
if [ "$gate" != 0 ] && grep -q 'cannot list' "$D/unreadable.log" &&
        [ "$(cat "$D/unreadable/01-hybrid-grand.wav")" = 'a WAV from an earlier run' ]; then
    ok "a --out it cannot list (mode 300) is refused, not read as empty: the old WAV is not counted (exit $gate)"
else
    sed 's/^/       /' "$D/unreadable.log" | tail -6; no "a --out it cannot list was treated as empty (exit $gate)"
fi

# 8. a render the levels stage has no dry level for is a missing measurement, not a clean one, and not a quiet one: the
#    space case's own directory (an audible render, its wet rms -33 dBFS), one row taken out of its dry.txt
if [ "$RENDERS" = 0 ]; then
    echo "  skip a render with no dry level: $NEEDS_PYTHON; it reads the space case's renders"
else
    TAG=$(ls "$SPACED/roles out" | grep -m1 '^[0-9][0-9]-.*\.wav$' | sed 's/\.wav$//')
    cp "$SPACED/roles out/dry.txt" "$SPACED/dry.saved"      # (case 11's row, before it is taken out)
    grep -v "^$TAG " "$SPACED/dry.saved" > "$SPACED/roles out/dry.txt"
    if "${PYTHON:-python3}" tools/preset_levels.py "$SPACED/roles out" "$TAG" > "$SPACED/nodry.log" 2>&1; then
        gate=0; else gate=$?; fi
    ROW=$(grep "^$TAG " "$SPACED/nodry.log" || true)
    if [ "$gate" != 0 ] && printf '%s' "$ROW" | grep -q 'NO DRY LEVEL' && ! printf '%s' "$ROW" | grep -q 'SILENT'; then
        ok "a render with no dry level ($TAG) fails as NO DRY LEVEL (exit $gate) and is not called SILENT: $ROW"
    else
        sed 's/^/       /' "$SPACED/nodry.log" | tail -6
        no "a render with no dry level passed, or was called silent (exit $gate)"
    fi
fi

# 9. an empty preset list is a broken list, not a run of no renders that passes
if [ "$RENDERS" = 0 ]; then
    echo "  skip an empty preset list: $NEEDS_PYTHON"
elif sh tools/render_presets.sh --roles --engine kit --out "$D/no-presets" > "$D/no-presets.log" 2>&1; then
    gate=0
    sed 's/^/       /' "$D/no-presets.log" | tail -6; no "an empty preset list was rendered as a pass (exit 0)"
else
    gate=$?
    if [ "$gate" = 1 ] && grep -q 'the presets list is empty' "$D/no-presets.log"; then
        ok "an empty preset list is refused (exit $gate): zero renders is not a pass"
    elif grep -q 'has no Pillow' "$D/no-presets.log"; then
        echo "  skip an empty preset list: $NEEDS_PYTHON"
    else
        sed 's/^/       /' "$D/no-presets.log" | tail -6; no "an empty preset list was rendered as a pass (exit $gate)"
    fi
fi

# 10. a preset with no row in levels.txt is nobody's clean result: the shim leaves the last row out
SHIM_STATUS=0 SHIM_SKIP_ROW=1 $GATE --render "$D/shim.sh" --dir "$D/short-levels" > "$D/short-levels.log" 2>&1 && \
        gate=0 || gate=$?
LAST=$(tail -1 "$D/tags.txt")
if [ "$gate" = 1 ] && grep -q "$LAST: levels.txt has no row for it" "$D/short-levels.log"; then
    ok "a tag with no levels.txt row stops the gate (exit 1): $LAST: levels.txt has no row for it"
else
    sed 's/^/       /' "$D/short-levels.log" | tail -6; no "a tag with no levels row was read as clean (exit $gate)"
fi

# 11. a genuinely silent render still says SILENT, and only SILENT (the diagnosis case 8 checks must not swallow it)
if [ "$RENDERS" = 0 ]; then
    echo "  skip a genuinely silent render: $NEEDS_PYTHON; it reads the space case's dry.txt"
else
    mkdir -p "$SPACED/quiet"
    cp "$SPACED/dry.saved" "$SPACED/quiet/dry.txt"
    "${PYTHON:-python3}" - "$SPACED/quiet/$TAG.wav" <<'PY'
import sys, wave
with wave.open(sys.argv[1], "wb") as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(44100)
    w.writeframes(b"\x00\x00" * 8192)          # (16,384 frames of nothing: the phrase's length, no signal)
PY
    if "${PYTHON:-python3}" tools/preset_levels.py "$SPACED/quiet" "$TAG" > "$SPACED/quiet.log" 2>&1; then
        gate=0; else gate=$?; fi
    ROW=$(grep "^$TAG " "$SPACED/quiet.log" || true)
    if [ "$gate" = 1 ] && printf '%s' "$ROW" | grep -q 'SILENT' && ! printf '%s' "$ROW" | grep -q 'NO DRY LEVEL'; then
        ok "a genuinely silent render still says SILENT (exit 1), and not NO DRY LEVEL: $ROW"
    else
        sed 's/^/       /' "$SPACED/quiet.log" | tail -6; no "a silent render was not called silent (exit $gate)"
    fi
fi
exit $bad
