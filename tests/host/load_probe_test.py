"""The probe's arithmetic: a frame-weighted mean over exactly the frames it plays.

The minutes' worth of music is not the wall clock's: snaps arrive at unequal intervals (USB stalls), and playback
stops between passes, so the mean must weigh each window by the audio it covers and stop at the frame target.
"""
import importlib.util
import os
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("load_probe",
                                              Path(__file__).resolve().parents[2] / "tools/load_probe.py")
lp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(lp)
_prs = importlib.util.spec_from_file_location("perf_read", Path(__file__).resolve().parents[2] / "tools/perf_read.py")
pr = importlib.util.module_from_spec(_prs)
_prs.loader.exec_module(pr)


def snap(frames, all_ticks, worst=0.0, guard=0, drops=0):
    """what perf_read.snap() gives, in the parts summarize() reads"""
    return {"frames": frames, "stage": {"all": all_ticks, "synth0": 0, "subs": 0},
            "worst": {"all": worst}, "guard": guard, "drops": drops}


class SummarizeTest(unittest.TestCase):
    def test_frame_weighted_mean_over_unequal_windows(self):
        # 44100 frames at 25 % then 22050 at 50 %: 33.3 %, not the 37.5 % of a window average
        s = lp.summarize([snap(0, 0), snap(44100, 6_000_000), snap(66150, 12_000_000)], 66150)
        self.assertAlmostEqual(s["stage"]["all"], (44100 * 25.0 + 22050 * 50.0) / 66150, places=4)
        self.assertEqual(s["frames"], 66150)

    def test_the_last_window_is_cut_at_the_frame_target(self):
        # the target is reached half-way through the second window: that window counts for half its frames only
        s = lp.summarize([snap(0, 0), snap(44100, 6_000_000), snap(66150, 12_000_000)], 33075)
        self.assertAlmostEqual(s["stage"]["all"], 25.0, places=4)
        self.assertEqual(s["frames"], 33075)

    def test_over_run_is_the_windows_high_water_and_the_runs_max(self):
        # (engine.c eng_guard_run_max resets on a read with the reset bit: each snap holds the interval since the previous read)
        a, b = dict(snap(0, 0), over_run=2), dict(snap(256, 100000), over_run=1)
        self.assertEqual(lp.load_counts(a, b)["over_run"], 1)     # (the last reply's, not a delta)
        self.assertIsNone(lp.load_counts(snap(0, 0), snap(256, 100000))["over_run"])   # (an older reply)
        lead = dict(snap(0, 0), over_run=3)                        # (snaps[0]: the lead-in before the first window)
        mid = dict(snap(256, 100000), over_run=1)
        last = dict(snap(512, 200000), over_run=0)
        self.assertEqual(lp.summarize([lead, mid, last], 512)["over_run"], 3)   # (max over every snap, snaps[0] too)
        self.assertEqual(lp.summarize([dict(snap(0, 0), over_run=0), dict(snap(256, 100000), over_run=0)], 256)["over_run"], 0)
        self.assertIsNone(lp.summarize([snap(0, 0), snap(256, 100000)], 256)["over_run"])

    def test_trims_are_a_delta_and_none_on_an_older_reply(self):
        a, b = dict(snap(0, 0), trims=4), dict(snap(256, 100000), trims=7)
        self.assertEqual(lp.load_counts(a, b)["trims"], 3)
        self.assertIsNone(lp.load_counts(snap(0, 0), snap(256, 100000))["trims"])

    def test_perf_read_reads_over_run_from_the_trail(self):
        def pr_snap(frames, **extra):
            return {"frames": frames, "stage": dict.fromkeys(pr.STAGES, 0), "worst": dict.fromkeys(pr.STAGES, 0),
                    "eng": [[0] * 9, [0] * 9], "drum": [0] * 8, "vworst": [0, 0, 0], **extra}

        self.assertEqual(pr.TRAIL[-2:], ["over_run", "trims"])
        self.assertEqual(pr.diff(pr_snap(0), pr_snap(256, over_run=2))["over_run"], 2)
        self.assertIsNone(pr.diff(pr_snap(0), pr_snap(256))["over_run"])
        orig = pr.ask
        try:
            def fake(port, part, timeout=1.0, args=()):
                p = part & 63
                if p == 0:
                    return [0, 0] + [0] * (2 * len(pr.STAGES)) + [0] * (len(pr.TRAIL) - 2) + [2, 5]
                if p == 1:
                    return [0, 0, 0]
                return []
            pr.ask = fake
            got = pr.snap(None)
            self.assertEqual((got["over_run"], got["trims"]), (2, 5))
            pr.ask = lambda port, part, timeout=1.0, args=(): (
                [0, 0] + [0] * (2 * len(pr.STAGES)) + [0] * (len(pr.TRAIL) - 2)
                if (part & 63) == 0 else ([0, 0, 0] if (part & 63) == 1 else []))
            with self.assertRaises(ValueError):                  # (undeclared: refused, as another layout is)
                pr.snap(None)
            os.environ["PERF_READ_TRAIL"] = str(len(pr.TRAIL) - 2)
            try:
                got = pr.snap(None)
            finally:
                del os.environ["PERF_READ_TRAIL"]
            self.assertTrue("over_run" not in got and "trims" not in got)   # (an older build's shorter reply, declared)
        finally:
            pr.ask = orig

    def test_the_slowest_block_and_counter_deltas(self):
        s = lp.summarize([snap(0, 0, guard=4, drops=0xFFFFFFFF),
                          snap(44100, 6_000_000, worst=77.5, guard=6)], 44100)
        self.assertAlmostEqual(s["worst"]["all"], lp.block_pct(77.5))
        self.assertEqual((s["guard"], s["drops"]), (2, 1))
        self.assertIsNone(s["steals"])              # (a reply without the load check's count: not known, not 0)

    def test_peak_stages_are_from_the_same_block_in_budget_percent(self):
        start = snap(0, 0, worst=200000)  # resets the peak
        peak = dict(snap(256, 150000), worst={"all": 150000, "synth0": 85000, "subs": 2})
        idle = snap(256, 150000, worst=190000)
        last = dict(snap(512, 280000), worst={"all": 130000, "synth0": 93000, "subs": 1})
        s = lp.summarize([start, peak, idle, last], 512)
        self.assertEqual(s["worst"], {"all": lp.block_pct(150000), "synth0": lp.block_pct(85000), "subs": 2})

    def test_window_counts_wrap_and_allow_missing_steals(self):
        a, b = snap(0, 0, guard=4, drops=0xffffffff), snap(256, 100000, guard=5, drops=1)
        self.assertEqual(lp.load_counts(a, b), {"guard": 1, "drops": 2, "steals": None, "trims": None,
                                               "over_run": None})
        self.assertEqual(lp.load_counts(dict(a, steals=3), dict(b, steals=5))["steals"], 2)

    def test_the_load_checks_steals_over_the_run(self):
        a, b = snap(0, 0), snap(44100, 6_000_000)
        s = lp.summarize([dict(a, steals=0xFFFFFFFF), dict(b, steals=2)], 44100)
        self.assertEqual(s["steals"], 3)
        self.assertEqual(lp.summarize([dict(a, steals=7), dict(b, steals=7)], 44100)["steals"], 0)

    def test_guard_reasons_count_new_trips_and_decode_ahead(self):
        before = [4, 1, 102, 93 * 256, 1, 3, 1000, 0]
        self.assertEqual(lp.guard_record(before, before), {"run": 0, "average": 0})
        after = [5, 2, 110, 100 * 256 + 128, 1, 3, 1256, 2]
        self.assertEqual(lp.guard_record(before, after), {
            "run": 1, "average": 1,
            "last_trip": {"load": 110, "average": 100.5, "ahead": 0, "run": 3,
                          "frame": 1256, "steals": 2},
        })

    def test_a_workload_that_never_sounded_is_refused(self):
        # the empty project's run, 2026-11-10: frames advanced, 20.8 % of idle cost, not one voice
        idle = {"frames": 44100, "stage": {"all": 5_000_000, "synth0": 21_600, "drum": 52_800, "subs": 0},
                "worst": {"all": 1.0}, "guard": 0, "drops": 0, "voices": 0}
        s = lp.summarize([idle, dict(idle, frames=88200)], 44100)
        self.assertEqual(s["voices_max"], 0)
        self.assertTrue(lp.silent(s))
        playing = {"frames": 44100, "stage": {"all": 12_000_000, "synth0": 7_200_000, "drum": 0, "subs": 0},
                   "worst": {"all": 70.0}, "guard": 0, "drops": 0, "voices": 6}
        self.assertFalse(lp.silent(lp.summarize([playing, dict(playing, frames=88200)], 44100)))

    def test_the_slowest_block_is_a_share_of_one_block_budget(self):
        # a 256-frame block lasts 256/44100 s = 139_319.7 ticks of the 24 MHz timer
        self.assertAlmostEqual(lp.block_pct(69_660), 50.0, places=3)
        self.assertAlmostEqual(lp.block_pct(139_320), 100.0, places=3)

    def test_play_is_tapped_only_when_the_transport_has_stopped(self):
        # no frames in a window: either the pass ended (tap PLAY) or a snapshot was missed (it is still playing: a
        # tap would STOP it). The screen decides, not the counter.
        self.assertTrue(lp.should_restart(advanced=0, playing=False))
        self.assertFalse(lp.should_restart(advanced=0, playing=True))
        self.assertFalse(lp.should_restart(advanced=44100, playing=True))

    def test_no_frames_raises(self):
        with self.assertRaises(ValueError):
            lp.summarize([snap(100, 5), snap(100, 9)], 44100)


def stretch(end_gap):
    """one tl_text stretch, as perf_read.tl_text prints it: only the closing figure matters here"""
    return ("s0 256fr: at 0.0 prep perf 1.0 synth 2.0 order 3.0 pub 4.0 c1 5.0-60.0 c0 5.0-55.0 join 61.0 left - end 70.0"
            f" | q 4 (kit 1) c1 2 (kit 1) c0 2 left 0 | c1 ends {end_gap:+.1f} vs c0")


class GapAndCountsTest(unittest.TestCase):
    def test_gap_sums_the_stretches_of_one_window(self):
        text = stretch(3.5) + "\n" + stretch(-1.0) + "\n" + stretch(0.5)
        self.assertAlmostEqual(lp.tl_gap(text), 5.0)   # 3.5 + 1.0 + 0.5: absolute, the late core either one
        # opposite signs must not cancel
        self.assertAlmostEqual(lp.tl_gap(stretch(2.0) + "\n" + stretch(-2.0)), 4.0)
        self.assertIsNone(lp.tl_gap(""))

    def test_gap_is_the_median_over_windows_that_have_a_timeline(self):
        w = lambda t: {"tl_text": t}
        windows = [w(stretch(1.0) + "\n" + stretch(1.0)), w(""), w(stretch(9.0)), w(stretch(4.0))]
        self.assertAlmostEqual(lp.gap_median(windows), 4.0)   # 2.0, 9.0, 4.0 (absolute)
        self.assertIsNone(lp.gap_median([w("")]))

    def test_heals_and_trips_are_end_minus_start(self):
        self.assertEqual(lp.trail_delta({"heals": 2, "trips": 5}, {"heals": 3, "trips": 9}),
                         {"heals": 1, "trips": 4})
        self.assertEqual(lp.trail_delta({"heals": 0xFFFF, "trips": 0}, {"heals": 1, "trips": 0}),
                         {"heals": 2, "trips": 0})   # (a 16-bit counter wraps)

    def test_an_older_reply_without_them_reports_n_a(self):
        d = lp.trail_delta({"steals": 0}, {"steals": 1})
        self.assertEqual(d, {"heals": None, "trips": None})
        self.assertEqual(lp.count_text(d["heals"]), "n/a")
        self.assertEqual(lp.count_text(0), "0")

    def test_heal_cyc_is_read_as_the_largest_not_end_minus_start(self):
        # (engine.c eng_heal_cyc: the slowest heal since the start, a maximum the device keeps -- the last snap's value)
        self.assertEqual(lp.heal_cyc({"heals": 1, "heal_cyc": 5200}), 5200)
        self.assertEqual(lp.heal_cyc({"heals": 0, "heal_cyc": 0}), 0)

    def test_an_older_reply_without_heal_cyc_reports_n_a(self):
        c = lp.heal_cyc({"heals": 0, "trips": 0})
        self.assertIsNone(c)
        self.assertEqual(lp.count_text(c), "n/a")


class SharedTrackTest(unittest.TestCase):
    """the timeline's shared track (engine.c TL_N2 bits 24-26 the second core's voices of it, 27-29 the first's):
    perf_read.tl_text prints "shared k (other core j)" in a stretch both cores held some of it, nothing otherwise, and
    the gap still reads its closing figure"""

    @staticmethod
    def tl(n2):
        head = [1 << 16, 0, 0, 0, 0, 0, 0, 0]
        w = [10, 20, 30, 60000, 30, 55000, 61000, 62000, 0, 0, n := 256 | 6 << 9 | 3 << 24, n2, 11, 12, 13, 70000]
        return head + w

    def test_shared_track_voices_each_core(self):
        n2 = 3 | 0 << 8 | 1 << 15 | 2 << 24 | 1 << 27       # c0 took 3, nothing left, two cores; shared 2 / 1
        t = pr.tl_text(self.tl(n2))
        self.assertIn(" shared 2 (other core 1) | c1 ends", t)
        self.assertIsNotNone(lp.tl_gap(t))

    def test_no_shared_track_prints_none(self):
        t = pr.tl_text(self.tl(3 | 1 << 15))
        self.assertNotIn("shared", t)

    def test_one_core_alone_on_it_is_not_shared(self):
        # (the first core held part and rendered the given-back voices, the second none of it -- or the second alone:
        # one core's track, not shared, as engine.c's eng_shared_trk counts)
        self.assertNotIn("shared", pr.tl_text(self.tl(3 | 1 << 15 | 2 << 27)))
        self.assertNotIn("shared", pr.tl_text(self.tl(3 | 1 << 15 | 2 << 24)))


class NoLoadTest(unittest.TestCase):
    def test_no_load_measures_the_open_project_and_needs_no_slot(self):
        a = lp.parse_args(["--no-load", "--name", "harbor, T2 mono", "--label", "mono"])
        self.assertTrue(a.no_load)
        self.assertIsNone(a.slot)
        self.assertEqual(lp.load_record(a), "no load")

    def test_without_no_load_a_slot_is_required_and_recorded(self):
        with self.assertRaises(SystemExit):
            lp.parse_args(["--name", "x", "--label", "y"])
        a = lp.parse_args(["--slot", "4", "--name", "x", "--label", "y"])
        self.assertFalse(a.no_load)
        self.assertEqual(lp.load_record(a), "slot 4")

    def test_no_load_with_a_slot_is_refused(self):
        # the slot would be ignored: say so rather than record a project that was not the one measured
        with self.assertRaises(SystemExit):
            lp.parse_args(["--no-load", "--slot", "4", "--name", "x", "--label", "y"])


class StoreTest(unittest.TestCase):
    """what a run leaves in the store (2026-12-07: autosave wrote 30 bytes of two project objects during a
    --song run, and nothing said so): a backup before and after, compared part by part, 256 B a part"""

    def test_an_unchanged_store_says_nothing(self):
        a = bytes(range(256)) * 4
        self.assertEqual(lp.store_drift(a, a), {"changed": 0, "parts": [], "runs": [], "size": [1024, 1024]})
        self.assertEqual(lp.store_message(lp.store_drift(a, a), "b/store-before.bin", "b/store-after.bin", "R8BK"), "")

    def test_one_byte_names_its_part_and_its_run(self):
        a = bytearray(1024)
        b = bytearray(a)
        b[3 * 256 + 17] = 1
        d = lp.store_drift(bytes(a), bytes(b))
        self.assertEqual((d["changed"], d["parts"], d["runs"]), (1, [3], [[785, 785]]))

    def test_two_project_objects_are_two_parts_and_two_runs(self):
        a = bytearray(68 * 256)          # (the store is 57 parts: 4,096 B would end at part 15)
        b = bytearray(a)
        # the shape of 2026-12-07's drift: two project objects, a contiguous 4-byte field in each
        for i in (48 * 256 + 0, 48 * 256 + 1, 48 * 256 + 2, 48 * 256 + 3, 67 * 256 + 5, 67 * 256 + 6,
                  67 * 256 + 7, 67 * 256 + 8):
            b[i] = 0xFF
        d = lp.store_drift(bytes(a), bytes(b))
        self.assertEqual(d["parts"], [48, 67])
        self.assertEqual(d["runs"], [[48 * 256, 48 * 256 + 3], [67 * 256 + 5, 67 * 256 + 8]])
        self.assertEqual(d["changed"], 8)

    def test_bytes_apart_are_runs_apart(self):
        # one field of 4 bytes either side of two unchanged ones is two runs: the message names them as they are
        a = bytearray(512)
        b = bytearray(a)
        b[0], b[3] = 1, 2
        self.assertEqual(lp.store_drift(bytes(a), bytes(b))["runs"], [[0, 0], [3, 3]])

    def test_a_run_across_a_part_is_in_both(self):
        a = bytearray(1024)
        b = bytearray(a)
        b[255], b[256] = 1, 2
        d = lp.store_drift(bytes(a), bytes(b))
        self.assertEqual(d["parts"], [0, 1])
        self.assertEqual(d["runs"], [[255, 256]])

    def test_a_shorter_readback_is_a_change_too(self):
        # the bytes one read is missing are a difference as real as any other, and the size says how many
        d = lp.store_drift(bytes(1024), bytes(1020))
        self.assertEqual((d["changed"], d["runs"], d["size"]), (4, [], [1024, 1020]))

    def test_a_changed_store_is_recorded_for_the_summary_and_announced(self):
        # store_check is what main() writes into summary.json and exits 3 on: a read that moved must not be silent
        import tempfile
        with tempfile.TemporaryDirectory() as td:
            b, a = Path(td) / "store-before.bin", Path(td) / "store-after.bin"
            b.write_bytes(bytes(1024))
            a.write_bytes(bytes(1023) + b"\x01")
            real = lp.take_store_backup
            lp.take_store_backup = lambda p: {"path": str(a), "magic": "R8BK", "identity": "", "bytes": 1024}
            try:
                rec = lp.store_check(td, {"path": str(b), "magic": "R8BK"})
            finally:
                lp.take_store_backup = real
        self.assertEqual((rec["changed"], rec["parts"], rec["size"]), (1, [3], [1024, 1024]))
        self.assertEqual(rec["magic"], "R8BK")
        self.assertIn("restore", lp.store_message(rec, rec["before"], rec["after"], rec["magic"]))

    def test_a_run_with_no_read_says_so_rather_than_zero(self):
        self.assertEqual(lp.store_check("build/x", {"path": ""}), {"before": "", "after": "", "changed": None})
        self.assertEqual(lp.store_check("build/x", {}), {"before": "", "after": "", "changed": None})

    def test_the_message_names_the_copy_the_reason_and_the_sel(self):
        a = bytearray(68 * 256)
        b = bytearray(a)
        b[48 * 256 + 3] = 0xFF
        m = lp.store_message(lp.store_drift(bytes(a), bytes(b)), "build/x/store-before.bin", "build/x/store-after.bin",
                             "R8BK")
        for want in ("1 byte", "1 part", "48", "build/x/store-before.bin", "restore", "--magic R8BK", "SEL",
                     "autosave"):
            self.assertIn(want, m)

    def test_the_message_says_whether_the_guard_was_on(self):
        # tools/unit_guard.py set AUTOSAVE off before PLAY: a store that moved anyway says the guard was on, and what
        # the guard itself changed (its AUTOSAVE off saves the open project); without it, the autosave is the suspect
        a = bytearray(68 * 256)
        b = bytearray(a)
        b[48 * 256 + 3] = 0xFF
        d = lp.store_drift(bytes(a), bytes(b))
        on = lp.store_message(d, "x/b.bin", "x/a.bin", "R8BK",
                              guard={"changed": ["AUTOSAVE on -> off (the open project saved)"]})
        self.assertIn("the guard was on", on)
        self.assertIn("AUTOSAVE on -> off", on)
        self.assertIn("restore", on)
        same = lp.store_message(d, "x/b.bin", "x/a.bin", "R8BK", guard={"changed": []})
        self.assertIn("the guard was on", same)
        self.assertIn("changed nothing", same)
        off = lp.store_message(d, "x/b.bin", "x/a.bin", "R8BK", guard=None)
        self.assertIn("the guard was off", off)
        self.assertIn("autosave", off)

    def run_order(self, *extra):
        """main()'s steps up to PLAY, on fake modules: what ran, in order (PLAY stops the run)"""
        import sys
        import tempfile
        import types
        ev = []

        class Played(Exception):
            pass

        def tap(*c):
            if "PLAY" in c:
                ev.append("PLAY")
                raise Played
        dl = types.SimpleNamespace(
            d=object(), connect=lambda: ev.append("connect"), disconnect=lambda: ev.append("disconnect"),
            crash_log=lambda: list(lp.RAILS), stop=lambda: None, load_slot=lambda *a: ev.append("load"),
            arrange=lambda: None, release_all=lambda: None, run=tap, where=lambda: "")
        pr = types.SimpleNamespace(ask=lambda *a: [], snap=lambda *a: {})

        class GuardFailed(Exception):
            pass
        ug = types.SimpleNamespace(GuardFailed=GuardFailed,
                                   prepare=lambda **k: ev.append("guard") or {"changed": []})
        saved = {k: sys.modules.get(k) for k in ("device_load", "perf_read", "unit_guard")}
        sys.modules.update(device_load=dl, perf_read=pr, unit_guard=ug)
        real = (lp.take_store_backup, lp.store_check, lp.time.sleep, sys.argv)
        lp.take_store_backup = lambda p: ev.append("read") or {"path": ""}
        lp.store_check = lambda *a: {"changed": None}
        lp.time.sleep = lambda t: None
        try:
            with tempfile.TemporaryDirectory() as td:
                sys.argv = ["load_probe", "--slot", "2", "--name", "x", "--label", "y", "--out", td, *extra]
                with self.assertRaises(Played):
                    lp.main()
        finally:
            lp.take_store_backup, lp.store_check, lp.time.sleep, sys.argv = real
            for k, v in saved.items():
                if v is None:
                    sys.modules.pop(k, None)
                else:
                    sys.modules[k] = v
        return ev

    def test_the_pre_run_read_follows_the_load_and_the_guard(self):
        # (review 2026-12-18) a guard that saved made every run exit 3 when the read came first: now the read is the
        # store as the run starts, taken with the probe's link closed (its transfer is a process of its own)
        self.assertEqual(self.run_order(), ["connect", "load", "guard", "disconnect", "read", "connect", "PLAY",
                                           "disconnect"])
        self.assertEqual(self.run_order("--no-guard"), ["connect", "load", "disconnect", "read", "connect", "PLAY",
                                                        "disconnect"])
        self.assertEqual(self.run_order("--no-store-check"), ["connect", "load", "guard", "PLAY", "disconnect"])

    def test_guard_args(self):
        a = lp.parse_args(["--slot", "4", "--name", "x", "--label", "y"])
        self.assertEqual((a.audio, a.no_guard), ("BT", False))
        a = lp.parse_args(["--slot", "4", "--name", "x", "--label", "y", "--audio", "USB", "--no-guard"])
        self.assertEqual((a.audio, a.no_guard), ("USB", True))


if __name__ == "__main__":
    unittest.main()
