#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""tests/fixtures/vox_ref.json as a C header for the kernel's and the engine seam's tests (tests/host/vox_test.c,
tests/host/synth_test.c): the twin's steady cases and its causal gesture traces, so the C kernel is compared against
the numbers tools/vox_fixtures.py committed, never transcriptions by hand.
  tests/host/vox_ref_c.py OUT.h      (tests/host/vox_test.sh and synth_test.sh run it; Python's standard library only)"""
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import gen_out  # noqa: E402

REF = ROOT / "tests" / "fixtures" / "vox_ref.json"


def cfloat(v):
    """a C float literal (a bare 1f is not one)"""
    s = f"{float(v):.6g}"
    return s + "f" if ("." in s or "e" in s or "E" in s) else s + ".0f"


def cnum(v):
    """a C double literal, enough digits to keep the fixture's value"""
    return f"{float(v):.12g}"


def carray(name, values):
    """a float array definition, wrapped at a readable width"""
    vals = [cfloat(v) for v in values]
    lines = [f"__attribute__((unused)) static const float {name}[{len(vals)}] = {{"]
    for i in range(0, len(vals), 8):
        lines.append("    " + ", ".join(vals[i:i + 8]) + ",")
    lines.append("};")
    return lines


def cknobs(name, knobs):
    return f"__attribute__((unused)) static const float {name}[VOX_NK] = {{{', '.join(cfloat(v) for v in knobs)}}};"


def main(out):
    ref = json.loads(REF.read_text())
    cases = ref["cases"]
    g = ref["gestures"]
    nh = int(ref["harmonics"])
    lines = ["/* SPDX-License-Identifier: MPL-2.0 */",
             "/* Generated from tests/fixtures/vox_ref.json by tests/host/vox_ref_c.py: the twin's steady cases and",
             " * causal gesture traces for the kernel's and the seam's tests. Do not edit. */",
             "#ifndef VOX_REF_H",
             "#define VOX_REF_H",
             f"#define VOX_REF_SEED {int(ref['seed'])}u",
             f"#define VOX_REF_VEL {int(ref['velocity'])}",
             f"#define VOX_REF_SECS {cfloat(ref['secs'])}",
             f"#define VOX_REF_T0 {cfloat(ref['window'][0])}",
             f"#define VOX_REF_T1 {cfloat(ref['window'][1])}",
             f"#define VOX_REF_NHARM {nh}",
             f"#define VOX_REF_FLOOR ({cfloat(ref['floor_dbc'])})",
             "typedef struct { int vowel, body, air, soft, close, midi; float f0, rms_db; float harm_db[VOX_REF_NHARM]; } vox_ref_case_t;",
             "__attribute__((unused)) static const vox_ref_case_t VOX_REF[] = {"]
    for c in cases:
        hs = ", ".join(cfloat(v) for v in c["harm_db"])
        assert len(c["harm_db"]) == nh, (c, nh)
        lines.append(f"    {{{int(c['vowel'])}, {int(c['body'])}, {int(c['air'])}, {int(c['soft'])}, {int(c['close'])}, {int(c['midi'])}, "
                     f"{cfloat(c['f0'])}, {cfloat(c['rms_db'])}, {{{hs}}}}},")
    lines += ["};", f"#define VOX_REF_N {len(cases)}", ""]

    t = g["causal"]
    lines += ["/* the causal gesture traces (tools/vox_fixtures.py: chunk_trace, causal, swell and vel_effort on) */",
              f"#define VOX_CAUSAL_N {int(t['nch'])}",
              f"#define VOX_CAUSAL_SEED {int(t['seed'])}u",
              f"#define VOX_CAUSAL_MIDI {int(t['midi'])}",
              f"#define VOX_CAUSAL_VEL {int(t['vel'])}",
              cknobs("VOX_CAUSAL_KNOBS", t["knobs"])]
    lines += carray("VOX_CAUSAL_CENTS", t["cents"])
    lines += carray("VOX_CAUSAL_F1", t["f1"])
    lines += carray("VOX_CAUSAL_F2", t["f2"])
    lines += carray("VOX_CAUSAL_F3", t["f3"])
    lines.append("")

    t = g["restrike"]
    lines += [f"#define VOX_RESTRIKE_N {int(t['nch'])}",
              f"#define VOX_RESTRIKE_SEED {int(t['seed'])}u",
              f"#define VOX_RESTRIKE_SEED1 {int(t['seed1'])}u",
              f"#define VOX_RESTRIKE_CHUNK {int(t['chunk'])}",
              f"#define VOX_RESTRIKE_MIDI0 {int(t['midi'])}",
              f"#define VOX_RESTRIKE_MIDI1 {int(t['midi1'])}",
              f"#define VOX_RESTRIKE_VEL {int(t['vel'])}",
              cknobs("VOX_RESTRIKE_KNOBS", t["knobs"])]
    lines += carray("VOX_RESTRIKE_CENTS", t["cents"])
    lines.append("")

    t = g["droop"]
    lines += [f"#define VOX_DROOP_N {int(t['nch'])}",
              f"#define VOX_DROOP_SEED {int(t['seed'])}u",
              f"#define VOX_DROOP_CHUNK {int(t['chunk'])}",
              f"#define VOX_DROOP_MIDI {int(t['midi'])}",
              f"#define VOX_DROOP_VEL {int(t['vel'])}",
              cknobs("VOX_DROOP_KNOBS", t["knobs"])]
    lines += carray("VOX_DROOP_CENTS", t["cents"])
    lines += carray("VOX_DROOP_HELD_CENTS", t["held_cents"])
    lines.append("")

    t = g["swell"]
    lines += [f"#define VOX_SWELL_N {int(t['nch'])}",
              f"#define VOX_SWELL_SEED {int(t['seed'])}u",
              f"#define VOX_SWELL_MIDI {int(t['midi'])}",
              f"#define VOX_SWELL_VEL {int(t['vel'])}",
              cknobs("VOX_SWELL_KNOBS", t["knobs"])]
    lines += carray("VOX_SWELL_GAIN", t["gain"])
    lines.append("")

    t = g["glide"]
    lines += [f"#define VOX_GLIDE_N {int(t['nch'])}",
              f"#define VOX_GLIDE_SEED {int(t['seed'])}u",
              f"#define VOX_GLIDE_STEP {int(t['step'])}",
              f"#define VOX_GLIDE_MIDI {int(t['midi'])}",
              f"#define VOX_GLIDE_VEL {int(t['vel'])}",
              cknobs("VOX_GLIDE_KNOBS", t["knobs"])]
    lines += carray("VOX_GLIDE_F1", t["f1"])
    lines += carray("VOX_GLIDE_F2", t["f2"])
    lines += carray("VOX_GLIDE_F3", t["f3"])
    lines.append("")

    t = g["glide_body"]
    lines += [f"#define VOX_GLIDE_BODY_N {int(t['nch'])}",
              f"#define VOX_GLIDE_BODY_SEED {int(t['seed'])}u",
              f"#define VOX_GLIDE_BODY_STEP {int(t['step'])}",
              f"#define VOX_GLIDE_BODY_MIDI {int(t['midi'])}",
              f"#define VOX_GLIDE_BODY_VEL {int(t['vel'])}",
              cknobs("VOX_GLIDE_BODY_KNOBS", t["knobs"])]
    lines += carray("VOX_GLIDE_BODY_F1", t["f1"])
    lines += carray("VOX_GLIDE_BODY_F2", t["f2"])
    lines += carray("VOX_GLIDE_BODY_F3", t["f3"])
    lines.append("")

    t = g["glide_effort"]
    lines += [f"#define VOX_GLIDE_EFFORT_N {int(t['nch'])}",
              f"#define VOX_GLIDE_EFFORT_SEED {int(t['seed'])}u",
              f"#define VOX_GLIDE_EFFORT_STEP {int(t['step'])}",
              f"#define VOX_GLIDE_EFFORT_MIDI {int(t['midi'])}",
              f"#define VOX_GLIDE_EFFORT_VEL {int(t['vel'])}",
              f"#define VOX_GLIDE_EFFORT_T0 {int(t['t0'])}",
              f"#define VOX_GLIDE_EFFORT_T1 {int(t['t1'])}",
              f"#define VOX_GLIDE_EFFORT_SETTLED_T0 {int(t['settled_t0'])}",
              f"#define VOX_GLIDE_EFFORT_SETTLED_T1 {int(t['settled_t1'])}",
              f"#define VOX_GLIDE_EFFORT_RMS_DB {cnum(t['rms_db'])}",
              f"#define VOX_GLIDE_EFFORT_SETTLED_DB {cnum(t['settled_db'])}",
              cknobs("VOX_GLIDE_EFFORT_KNOBS", t["knobs"])]
    lines.append("")

    t = g["velocity"]
    lines += [f"#define VOX_VELOCITY_SEED {int(t['seed'])}u",
              f"#define VOX_VELOCITY_MIDI {int(t['midi'])}",
              f"#define VOX_VELOCITY_T0 {cnum(t['t0'])}",
              f"#define VOX_VELOCITY_T1 {cnum(t['t1'])}",
              f"#define VOX_VELOCITY_HARM {int(t['harm'])}",
              f"#define VOX_VELOCITY_FREQ {cnum(t['freq'])}",
              f"#define VOX_VELOCITY_AMP_127 {cnum(t['amp_127'])}",
              f"#define VOX_VELOCITY_AMP_64 {cnum(t['amp_64'])}",
              f"#define VOX_VELOCITY_RATIO_DB {cnum(t['ratio_db'])}",
              cknobs("VOX_VELOCITY_KNOBS", t["knobs"])]
    lines.append("")

    t = g["air"]
    lines += [f"#define VOX_AIR_SEED {int(t['seed'])}u",
              f"#define VOX_AIR_MIDI {int(t['midi'])}",
              f"#define VOX_AIR_VEL {int(t['vel'])}",
              f"#define VOX_AIR_SECS {cnum(t['secs'])}",
              f"#define VOX_AIR_N {int(t['nch'])}",
              f"#define VOX_AIR_ON {int(t['on'])}",
              f"#define VOX_AIR_OFF {int(t['off'])}",
              f"#define VOX_AIR_FIRST_RMS {cnum(t['first_rms'])}",
              f"#define VOX_AIR_LATER_RMS {cnum(t['later_rms'])}",
              f"#define VOX_AIR_STEP_ON_DB {cnum(t['step_on_db'])}",
              f"#define VOX_AIR_STEP_OFF_DB {cnum(t['step_off_db'])}",
              f"#define VOX_AIR_TAIL_MAX {cnum(t['tail_max'])}",
              cknobs("VOX_AIR_KNOBS", t["knobs"])]
    lines.append("")

    t = g["legato"]
    lines += [f"#define VOX_LEGATO_N {int(t['nch'])}",
              f"#define VOX_LEGATO_SEED {int(t['seed'])}u",
              f"#define VOX_LEGATO_VEL {int(t['vel'])}",
              f"#define VOX_LEGATO_CHANGE {int(t['change'])}",
              f"#define VOX_LEGATO_RET {int(t['ret'])}",
              cknobs("VOX_LEGATO_KNOBS", t["knobs"])]
    lines += carray("VOX_LEGATO_CENTS", t["cents"])
    lines += carray("VOX_LEGATO_HELD_CENTS", t["held_cents"])
    lines += carray("VOX_LEGATO_SAME_CENTS", t["same_cents"])
    lines.append("")

    t = g["legato_dense"]
    lines += [f"#define VOX_LEGATO_DENSE_N {int(t['nch'])}",
              f"#define VOX_LEGATO_DENSE_SEED {int(t['seed'])}u",
              f"#define VOX_LEGATO_DENSE_VEL {int(t['vel'])}",
              f"#define VOX_LEGATO_DENSE_STEP {int(t['step'])}",
              f"#define VOX_LEGATO_DENSE_NLEG {int(t['nleg'])}",
              f"#define VOX_LEGATO_DENSE_MIDI0 {int(t['midi0'])}",
              f"#define VOX_LEGATO_DENSE_MIDI1 {int(t['midi1'])}",
              cknobs("VOX_LEGATO_DENSE_KNOBS", t["knobs"])]
    lines += carray("VOX_LEGATO_DENSE_CENTS", t["cents"])
    lines.append("")

    t = g["restrike_synth"]
    lines += [f"#define VOX_RESTRIKE_SYNTH_N {int(t['nch'])}",
              f"#define VOX_RESTRIKE_SYNTH_SEED {int(t['seed'])}u",
              f"#define VOX_RESTRIKE_SYNTH_SEED1 {int(t['seed1'])}u",
              f"#define VOX_RESTRIKE_SYNTH_CHUNK {int(t['chunk'])}",
              f"#define VOX_RESTRIKE_SYNTH_MIDI0 {int(t['midi0'])}",
              f"#define VOX_RESTRIKE_SYNTH_MIDI {int(t['midi'])}",
              f"#define VOX_RESTRIKE_SYNTH_VEL {int(t['vel'])}",
              cknobs("VOX_RESTRIKE_SYNTH_KNOBS", t["knobs"])]
    lines += carray("VOX_RESTRIKE_SYNTH_CENTS", t["cents"])
    lines += ["", "#endif"]
    gen_out.write(out, "\n".join(lines) + "\n")
    print(f"vox_ref.h: {len(cases)} cases, {len(g)} gesture traces")


if __name__ == "__main__":
    main(sys.argv[1])
