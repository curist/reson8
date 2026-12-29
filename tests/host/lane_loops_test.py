#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Every mention of NLANE in app/ code, by file and function, against the list reviewed below: a lane may be a MOD
lane (pattern.h LANE_MOD), whose trk is LANE_MOD + its target (a track, or MODT_MST for the master) and whose pat is the
MOD pattern, not a track's, so a new loop over the lanes has to be looked at with one in mind. It must match trk
exactly (a track's lanes never meet a MOD lane at 0x40 +) or test lane_is_mod, and never index by trk; a test must show
it. Then add it here. Comments and strings don't count. (Upstream's at LOOM 0c03d2b, which reviews slices' LANE_CUTS
too; this tree has no slices, and its list is this tree's: reson8 landing 6.)
   tests/host/lane_loops_test.py [ROOT]"""
import re
import sys
from pathlib import Path

ROOT = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2]
REVIEWED = {
    "app/dump.c": {"dump_pat_plain": 1, "dump_patterns": 2},   # (trk == t, t < NSEQT: a track's lanes)
    "app/host.c": {"steps_print": 1,                              # (trk == t - 1)
                   "expect_more": 1,                             # (expect euc: lane_val of LANE_EUC, trk and pat exact, never
                                                                  #  a MOD lane's; euclid.xy)
                   "song_cmd": 3},                                # (lanefill's bound, rawlane's free place)
    "app/engine.c": {"tails_kept": 1},                            # (lane_is_mod first: its target, the master none;
                                                                  #  engine_slot_test)
    "app/pages/mod_view.c": {"mv_take": 1},                       # (mod_lane[i] % NLANE: an index into lrt, bounded)
    "app/pages/knob_text.c": {"eu_get": 1},                       # (Euclid's lane by trk and LANE_EUC: never a MOD
                                                                  #  lane's; euclid_page.xy)
    "app/pages/hits.c": {"hits_used": 1},                         # (lane_is_hit: a MOD lane's param is under NTP / NMS)
    "app/pages/model.c": {"step_over": 1},                        # (trk and pat exact, the param under NTP)
    "app/pages/state.c": {"": 4},                                 # (the asserts: the pool's lanes fit the history)
    "app/project.c": {"patterns_clamp": 1,                        # (lane_is_mod first: S3's branch)
                      "hits_from_old": 2},                        # (lane_is_mod's target, under NTRK; lane_val by the
                                                                  #  lane's own trk and pat; store_migrate_test octup_case)
    "app/seq/pattern.c": {
        "patterns_init": 1, "mod_lanes": 1, "mod_lane_find": 1,   # (mod_*: lane_is_mod)
        "lane_find": 1, "lane_alloc": 2, "lane_clear": 1,      # (trk exact; mod_lane_add passes LANE_MOD + tgt)
        "lane_count": 1, "drum_len": 1, "step_has_lock": 1, "step_tune": 1, "step_tune_own": 1, "step_vel": 1, "step_hit": 1,
        "step_clear_locks": 1, "step_clear_notes": 1,   # (each trk exact: a MOD lane's trk is
        "pattern_clear_locks": 1,                                   #  LANE_MOD + a target, never 0..9; drum_len:
                                                                  #  lane_val's, trk and pat exact)
        "pat_page_new": 1,                                        # (a page taken back: its track 0..9's locks, never cuts)
        "mod_lane_pg": 2, "mod_lane_pgw": 1, "mod_lane_drop": 1},   # (a MOD lane's pages: its target's trk)
    "app/seq/pattern.h": {"": 2},                                 # (its #define, patterns_t)
    "app/seq/seq.c": {
        "": 1,                                                    # (LANE_W)
        "lane_masks_make": 1,                                     # (l->trk < NSEQT: no MOD lane in a track's mask)
        "lane_next": 2,
        "locks_tick": 1, "locks_release": 1,                      # (lock_put / lane_forget take a MOD lane's target)
        "mod_under": 1,                                           # (trk exact, trk < NSEQT)
        "mod_read": 1, "mod_hands": 1,                            # (lrt's RT_MOD)
        "kit_rec_fresh": 1,                                       # (trk exact)
        "eu_lane_now": 1,                                         # (k < NLANE: an index from eu_lane's own scan, then
                                                                  #  trk == t exact and LANE_EUC, never a MOD lane)
        "seq_init": 1},
    "app/seq/seq.h": {"": 2},                                     # (the lanes' runtime; lrt_on's bitmask words)
    "app/ui/sound.c": {"xl_lanes": 3},                            # (the pages with a lock, and a step's locks: trk and pat
                                                                  #  exact; then MOD lanes by their target, a pool by its
                                                                  #  trk; xltarget.xy, random_undo.xy)
    "app/ui/stages.c": {
        "lanes_note": 1,                                          # (lane_of: the stage's pattern's, or its MOD pattern's)
        "lane_place": 3, "lanes_fit": 1,                          # (the first free place, the free ones counted)
        "take_lane": 1},                                          # (the pool full: any lane counts, modtake.xy)
    "app/ui/steps_paste.c": {                                     # (a merge's: lane_val and step_locks_add match trk
        "": 2,                                                    #  and pat exactly; a MOD lane's trk is LANE_MOD + a
        "step_vals_off": 1, "step_hit_off": 1, "src_lane": 1,     #  target, never a track's, and lane_is_pool skips the
        "step_locks_add": 2, "paste_locks": 1, "step_add_core": 1,   #  pool; the capacity check is the same read; "": the
        "cap_lane": 1, "cap_verdict": 1, "plan_tune": 1,          #  plan's array, a move's source step's locks)
        "step_add_fits": 1},
    "app/ui/steps_move.c": {
        "mv_restore_lanes": 1, "mv_apply": 1,                     # (a move's: trk and pat exact, the open stage's lanes put back)
        "eu_rotate": 3},                                          # (trk and pat exact, a track's Euclid lane)
    "app/ui/mod.c": {"mod_add": 1},                               # (a count)
    "app/ui/edits.c": {
        "act_clear_notes": 1, "pat_copy_lanes": 2, "paste_steps": 4, "act_paste": 1,
        "act_clear_bar": 1, "act_double": 3, "act_del_bar": 3},   # (each trk exact, a track's; paste_steps, act_double
                                                                  #  and act_del_bar: the lanes there were before)
}


def code_only(s):
    """comments, strings and characters as spaces, the lines kept"""
    pat = re.compile(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", re.S)
    return pat.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), s)


def uses(s):
    """function (\"\" outside any) -> how many times NLANE or a lane array's end is written in it"""
    out, fn, name = {}, "", ""
    for line in code_only(s).split("\n"):
        m = re.match(r"^(?!typedef|struct \w+ {|enum|extern)[A-Za-z_][\w \t*(),]*?\b(\w+)\(", line)
        if m and line[:1].strip():
            name = m.group(1)                                     # (a definition, or a prototype: its ; says)
            if "{" in line:
                fn = name
        if line.startswith("{"):
            fn = name
        for _ in re.findall(r"\bNLANE\b|sizeof\s*\(?\s*(?:\w+(?:\.|->))*lane\b", line):
            out[fn] = out.get(fn, 0) + 1
        if line.startswith("}") or (fn and line[:1].strip() and line.rstrip().endswith("}")):
            fn = ""
    return out


def main():
    bad, total = 0, 0
    files = [p for x in ("*.c", "*.h") for p in sorted((ROOT / "app").rglob(x))
             if not {"build", "web"} & set(p.relative_to(ROOT / "app").parts)]
    seen = {}
    for p in files:
        got = uses(p.read_text())
        if got:
            seen[str(p.relative_to(ROOT))] = got
    for f in sorted(set(seen) | set(REVIEWED)):
        got, want = seen.get(f, {}), REVIEWED.get(f, {})
        for fn in sorted(set(got) | set(want)):
            total += got.get(fn, 0)
            if got.get(fn, 0) != want.get(fn, 0):
                print(f"FAIL {f} {fn or '(outside functions)'}: NLANE {got.get(fn, 0)} times, reviewed {want.get(fn, 0)}"
                      " (see this file's top)")
                bad += 1
    print(f"{total} uses of NLANE in {len(seen)} files" + ("" if bad else ", all reviewed"))
    return bad != 0


if __name__ == "__main__":
    sys.exit(main())
