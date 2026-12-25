/* SPDX-License-Identifier: MPL-2.0 */
/* What the firmware compiled in once and now reads from the resource region, for a host program that builds the synth: the
 * frames wavetables' base (synth_wt), VOX's glottal table, guitar contacts and the builtin piano's finder (hyb_builtin_hook). A
 * program calls res_base() at the start of main, as app_init does on the device; without it the frames engine and VOX render
 * silence, a piano note gets the exciter and the Engine page's picture draws nothing, so a driver that forgot would
 * measure silence quietly.
 * tools/lint_hybrid_region.py (make lint) holds every such program to the call or to a reason (a base waiver comment).
 * The region's other sets stay opt-in (hyb_bank_hook_set(instr_find)), a separate meaning.
 *
 * Only synth programs include this: it names synth_wt, which a program on hybrid.c alone does not have (those set
 * hyb_builtin_hook themselves). The program links app/instruments.c and includes tests/host/res_fixture.h (the payload
 * plat_res serves). */
#pragma once
#include "synth.h"                        /* synth_wt, synth_vox */
#include "hybrid.h"                       /* hyb_builtin_hook (synth.h does not include it) */
#include "instruments.h"                  /* instr_wavetables, instr_vox */

static inline void res_base(void)
{
    hyb_builtin_hook = instr_builtin;
    synth_wt = instr_wavetables();
    hyb_pick_set(instr_pick());
    synth_vox = instr_vox();
}
