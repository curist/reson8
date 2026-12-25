# SPDX-License-Identifier: MPL-2.0
# The DSP modules every host build links beside synth.c / drumline.c (sourced: . tests/host/dsp_srcs.sh). A new
# engine's file goes here (and in app/fm1.toml o2), not in each script; the headers they need are made here too.
DSP_MODS="app/dsp/fixq.c app/dsp/audit.c app/dsp/efx.c app/dsp/efx_ins.c app/dsp/fx.c app/dsp/digisophie.c app/dsp/sample.c app/dsp/hybrid.c app/dsp/h1/h1.c app/dsp/h1/tide.c app/dsp/h1/knot.c app/dsp/h1/pip.c app/dsp/h1/lava.c app/dsp/h1/turbo.c app/dsp/h1/koi.c app/dsp/h1/urchin.c app/dsp/h1/ink.c app/dsp/h1/haunt.c app/dsp/h1/orbit.c app/dsp/vox.c"
# the Python a generator runs on. A caller's PYTHON is ONE path -- quoted, because a wrapper's may hold a space -- and
# unset it is this tree's uv, never a bare interpreter. A function, so that neither the path nor the two-word fallback
# can be split again into the shell's words; `command`, so a PYTHON that is a bare name this function shares (a `py` on
# the PATH) runs that program instead of calling this function again.
py() { if [ -n "${PYTHON:-}" ]; then command "$PYTHON" "$@"; else uv run --no-project python "$@"; fi; }
mkdir -p build/gen
py tools/gen_wavetables.py build/gen/wavetables.h   # the wavetable engine's sizes, and beside them wavetables_data.h: the tables (the host's tests include them; the firmware reads the region's copy through synth_wt)
"${PYTHON:-python3}" tools/gen_hybrid.py build/gen/hybrid_set.h
sh tests/host/gen_region.sh   # VOX's tables (vox_tab.h, vox_glot.bin, vox_glot_ref.h) and the region's payload with instr_sets.h (synth.c's names), through the one writer of build/gen/instr_res.bin
