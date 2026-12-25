#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/lint_band_reads.py: a banded page draws the render's state through a once-a-frame copy, never live.

Fixtures are copies of the tree's app/pages/ with one edit each (--root makes the copy the tree, so the rule reads the
real pages). The rule is held at statement level: a live read fails alone, split across lines, reached through another
expression, or as an altered sanctioned statement; an entry whose statement is gone fails; and the ways a lint is
usually fooled do not -- a name in a trailing comment or in a block comment holding a brace, a sanctioned statement
duplicated, a sanctioned statement commented out.

The failure this guards, on 2026-11-30: the Players page read the arp's note live and a banded page runs three times a
frame, so the keys were drawn half from one moment and half from another; on 2026-12-05 the Steps page did the same
with the playhead.

  uv run --no-project python tests/lint_band_reads_test.py
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/lint_band_reads.py"
sys.path.insert(0, str(ROOT / "tools"))
import csrc  # noqa: E402

PAGES = ROOT / "app/pages/pages.c"

LIVE_KEY = "    pr = &drawn.pl;\n"
PAD_COPY = "        drawn.drum_lvl[k] = eng_drum_hit[k];\n"
TAKE_HEAD = "static void drawn_take(void)\n"
MIDI_AGE = "    drawn.midi_ms = eng_midi_hit_ms[trk < NTRK ? trk : 0];\n"

LIVE_ADD = LIVE_KEY + "    { int x = seq.player[trk < NTRK ? trk : 0].arp_note; (void)x; }\n"
SPLIT_LINES = "    { int x = seq .\nplayer [trk].arp_note; (void)x; }\n" + LIVE_KEY
THROUGH_OTHER = "    { int x = (seq.player + (trk < NTRK ? trk : 0))->arp_note; (void)x; }\n" + LIVE_KEY
ALTERED = "    drawn.midi_ms = eng_midi_hit_ms[trk < NTRK ? trk : 0]++;\n"
TICK_TAKE = "    drawn.tick = seq.step_tick;\n"
DUPLICATE = TICK_TAKE + TICK_TAKE
TRAILING_COMMENT = LIVE_KEY.replace("&drawn.pl;", "&drawn.pl;  /* seq.player[x] lives here */")
BLOCK_COMMENT = "/* a brace } and a seq.player[0] here are not the code */\n" + TAKE_HEAD
COMMENTED_OUT = "        /* drawn.drum_lvl[k] = eng_drum_hit[k]; the copy, taken away */\n"
DRUM_ADD = LIVE_KEY + "    { int x = eng_drum_hit[0]; (void)x; }\n"
# a page easing the render's own value, as the pads did until the frame's copy took their hit's moment (2026-12-05): a
# write from the draw races the render's (a hit landing between the read and the write was lost)
WRITE_BACK = LIVE_KEY + "    eng_drum_hit[0] = 0;\n"
PAD_IN = "                drawn.drum_lvl[k] = eng_drum_hit[k];\n"
PAD_A = "        uint32_t a = pad_a(k);"
# the MOD track's playhead read live in the Lanes page's draw (landing 6, S27), and its copy's take
MOD_SIX = "    const int six = mod_scale_six(mp->scale);\n"
MOD_RAW = MOD_SIX + "    int raw = seq.mod_pos;\n    (void)raw;\n"
MOD_TAKE = "    drawn.mod_pos = seq.mod_pos;\n"
# the playhead read live in Steps' draw (2026-12-05), and its copy's take
STEPS_HEAD = "    const tpat_t *tp = tpat(trk);\n    uint32_t still, h = hash_u(hash_u(2166136261u, 0x57u)"
STEPS_RAW = "    const tpat_t *tp = tpat(trk);\n    { int x = eng_step[trk]; (void)x; }\n    uint32_t still, h = hash_u(hash_u(2166136261u, 0x57u)"
WEAVE_RAW = "    const tpat_t *tp = tpat(trk);\n    { uint32_t x = seq.step_tick; (void)x; }\n    uint32_t still, h = hash_u(hash_u(2166136261u, 0x57u)"
STEP_TAKE = "        drawn.step[t] = eng_step[t];\n"
# the sanctioned statement, taken out of draw_engine's once-a-frame block and put into the band draw: right statement,
# wrong place -- the read is live there
RELOCATED_OLD = PAD_COPY
RELOCATED_NEW = PAD_IN


def lint(text=None):
    """The lint over the tree, or over a copy of app/pages/ with `text` in place of the real one"""
    if text is None:
        r = subprocess.run([sys.executable, str(TOOL)], cwd=ROOT, capture_output=True, text=True)
        return r.returncode, r.stdout + r.stderr
    with tempfile.TemporaryDirectory(prefix="lint_band_reads_") as d:
        (Path(d) / "app/pages").mkdir(parents=True)
        (Path(d) / "app/pages/pages.c").write_text(text)
        r = subprocess.run([sys.executable, str(TOOL), "--root", d], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def relocated():
    """The pads' copy taken out of drawn_take and put in pic_drumline, the band draw"""
    text = csrc.unit(PAGES)
    assert RELOCATED_OLD in text and "        uint32_t a = pad_a(k);" in text
    text = text.replace(RELOCATED_OLD, "", 1)
    return text.replace("        uint32_t a = pad_a(k);", RELOCATED_NEW + "        uint32_t a = pad_a(k);", 1)


def edited(old, new):
    text = csrc.unit(PAGES)
    assert old in text, f"the fixture's anchor is not in app/pages/: {old!r}"
    return text.replace(old, new, 1)


def case(label, text, want, needle=None, count=None):
    code, out = lint(text)
    lines = [ln for ln in out.splitlines() if ln.strip()]
    if want == "fail":
        assert code == 1, f"{label}: expected exit 1, got {code}: {out}"
        hits = [ln for ln in lines if needle in ln]
        assert hits, f"{label}: no line names {needle!r}: {out}"
        if count is not None:
            assert len(hits) == count, f"{label}: {len(hits)} lines name {needle!r}, wanted {count}: {out}"
        for ln in hits:
            assert re.match(r"app/pages/pages\.c:\d+: |app/pages/pages\.c: the allowlist", ln), \
                f"{label}: not a file:line (or a stale entry): {ln}"
    else:
        assert code == 0, f"{label}: expected exit 0, got {code}: {out}"
        assert len(lines) == 1, f"{label}: a clean run says one line: {out}"
    print(f"  ok   {label}")


def main():
    case("the tree: its reads are the sanctioned statements", None, "pass")
    case("a page reading the player live fails", edited(LIVE_KEY, LIVE_ADD),
         "fail", "is no sanctioned site", count=1)
    case("the same read split across lines fails", edited(LIVE_KEY, SPLIT_LINES),
         "fail", "is no sanctioned site", count=1)
    case("the same read through another expression fails", edited(LIVE_KEY, THROUGH_OTHER),
         "fail", "is no sanctioned site", count=1)
    case("an altered sanctioned statement fails", edited(MIDI_AGE, ALTERED),
         "fail", "eng_midi_hit_ms", count=2)
    case("a sanctioned statement duplicated fails", edited(TICK_TAKE, DUPLICATE),
         "fail", "found twice", count=1)
    case("a name in a trailing comment passes", edited(LIVE_KEY, TRAILING_COMMENT), "pass")
    case("a name and a brace in a block comment pass", edited(TAKE_HEAD, BLOCK_COMMENT), "pass")
    case("a page reading the kit's hits live fails", edited(LIVE_KEY, DRUM_ADD),
         "fail", "is no sanctioned site", count=1)
    case("a page writing the render's state (the pads' old ease) fails", edited(LIVE_KEY, WRITE_BACK),
         "fail", "eng_drum_hit read in a statement that is no sanctioned site", count=1)
    case("a sanctioned statement commented out is a stale entry", edited(PAD_COPY, COMMENTED_OUT),
         "fail", "the allowlist's drawn_take entry for eng_drum_hit", count=1)
    case("a sanctioned statement moved into the band draw fails", relocated(),
         "fail", "is no sanctioned site", count=1)
    case("the Lanes page reading the MOD playhead live fails", edited(MOD_SIX, MOD_RAW),
         "fail", "seq.mod_pos read in a statement that is no sanctioned site", count=1)
    case("the MOD copy's take taken away is a stale entry", edited(MOD_TAKE, ""),
         "fail", "the allowlist's drawn_take entry for seq.mod_pos", count=1)
    case("Steps reading the playhead live fails", edited(STEPS_HEAD, STEPS_RAW),
         "fail", "eng_step read in a statement that is no sanctioned site", count=1)
    case("WEAVE's Steps reading the sixteenths live fails", edited(STEPS_HEAD, WEAVE_RAW),
         "fail", "seq.step_tick read in a statement that is no sanctioned site", count=1)
    case("the playhead copy's take taken away is a stale entry", edited(STEP_TAKE, ""),
         "fail", "the allowlist's drawn_take entry for eng_step", count=1)
    print("all lint_band_reads cases pass")


if __name__ == "__main__":
    main()
