#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tools/perf_read.py's Port with --port (tools/hw_bench.py and tools/perf_read.py take make info's PORT name): the pair
it opens when the name is one FM-1's, and a refusal whenever the name is not exactly one input and exactly one output,
counted on each side on its own — two units on one Mac are two ports a side, and a tool that took what it found would
report the other unit's figures. No mido needed: a stand-in module answers get_input_names / get_output_names (and
records what it opened); nothing is opened for a refused name.

    tests/perf_read_port_test.py        exit 0 when every check holds
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import perf_read as pr  # noqa: E402

TWO = (["LOOM-8 FM-1", "LOOM-8 FM-2"], ["LOOM-8 FM-1", "LOOM-8 FM-2"])


class FakeMido:
    """the FM-1s on USB-MIDI as macOS names them; opened: the calls it took"""

    def __init__(self, ins, outs):
        self.ins, self.outs, self.opened = ins, outs, []

    def get_input_names(self):
        return list(self.ins)

    def get_output_names(self):
        return list(self.outs)

    def open_input(self, name):
        self.opened.append(("in", name))
        return ("in", name)

    def open_output(self, name):
        self.opened.append(("out", name))
        return ("out", name)


def port_with(ins, outs, name):
    """Port(name) against those ports: (the pair it opened, None) and the message when it refused"""
    fake = FakeMido(ins, outs)
    sys.modules["mido"] = fake
    try:
        p = pr.Port(name)
        return (p.inp, p.out), None
    except SystemExit as e:
        return None, str(e)
    finally:
        del sys.modules["mido"]


def main():
    bad = []

    def take(ins, outs, name, want_in, want_out, why):
        """the pair opened, or the message; want_in / want_out None: it must refuse, and `why` must be in the message"""
        pair, msg = port_with(ins, outs, name)
        if want_in is None:
            if pair is not None:
                bad.append(f"{why}: opened {pair!r}, must refuse")
            elif why not in msg:
                bad.append(f"{why}: refusal says {msg!r}, want {why!r}")
        elif pair != (("in", want_in), ("out", want_out)):
            bad.append(f"{why}: opened {pair!r}, want {want_out!r}")

    # one pair named each side, matched any case (fm1ports' rule, as make info's PORT)
    take(*TWO, "FM-1", "LOOM-8 FM-1", "LOOM-8 FM-1", "FM-1 names one pair")
    take(*TWO, "fm-2", "LOOM-8 FM-2", "LOOM-8 FM-2", "a name is matched any case")
    # both sides' counts, on its own: 2 and 2, then 0 and 0
    take(*TWO, "LOOM", None, None, "2 input(s) and 2 output(s)")
    take(*TWO, "FM-3", None, None, "0 input(s) and 0 output(s)")
    # an input that matches and an output that does not: the sole output is never taken for the FM-1
    take(["LOOM-8 FM-1"], ["unrelated synth"], "FM-1", None, None, "1 input(s) and 0 output(s)")
    # two outputs match and neither is the name: not provable (fm1ports would pair the input with the first of them)
    take(["LOOM-8 A"], ["LOOM-8 A 2", "LOOM-8 B"], "LOOM", None, None, "1 input(s) and 2 output(s)")
    # two outputs match and one is the name itself: that one, alone (it is the only exact match)
    take(["FM-1"], ["FM-1", "FM-1 2"], "FM-1", "FM-1", "FM-1", "an exact match is taken when it is the only one")
    # two outputs match and neither is the name itself: still not provable, even though one is shorter
    take(["FM-1"], ["LOOM-8 FM-1", "LOOM-8 FM-1 2"], "FM-1", None, None, "1 input(s) and 2 output(s)")
    # an empty name is refused, not read as "any": one port a side would otherwise pass the counts
    take(["LOOM-8 FM-1"], ["LOOM-8 FM-1"], "", None, None, "is empty")
    take(["LOOM-8 FM-1"], ["LOOM-8 FM-1"], "  ", None, None, "is empty")
    # and no --port at all is still the first LOOM/FM-1 pair (the tools' old behaviour)
    take(*TWO, None, "LOOM-8 FM-1", "LOOM-8 FM-1", "no --port takes the first FM-1")

    for b in bad:
        print(f"perf_read_port_test: {b}", file=sys.stderr)
    print("ok: perf_read's --port" if not bad else "", end="\n" if not bad else "")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
