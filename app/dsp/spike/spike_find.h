/* SPDX-License-Identifier: MPL-2.0 */
/* One name-to-rung table for the host tools that name a spike on a command line (tools/render_par.c's --spike,
 * tests/host/eng_bench.c's --spike): every rung there is, in the order the tables hold them - PM's and the pulse's -
 * so a tool lists and resolves the same names, and a new rung is added in one place. (The chip section's rungs and
 * the two LOFI rungs went with the lofi engine: the engine is app/dsp/lofi.h, and app/dsp/bench.c benches it there.)
 *
 * Host only, as the spikes are (spike.h): nothing here is compiled into a device image. */
#pragma once
#include <string.h>
#include "spike.h"
#include "pm.h"
#include "pulse.h"

#define SPIKE_NRUNG (PM_NRUNG + PULSE_NRUNG)

/* the i'th rung, 0 for one past the last */
static inline const spike_t *spike_rung(int i)
{
    if (i < PM_NRUNG)
        return &PM_RUNGS[i];
    i -= PM_NRUNG;
    return i < PULSE_NRUNG ? &PULSE_RUNGS[i] : 0;
}

/* the rung a name is, 0 for none */
static inline const spike_t *spike_find(const char *name)
{
    int i;
    for (i = 0; i < SPIKE_NRUNG; i++)
        if (!strcmp(spike_rung(i)->name, name))
            return spike_rung(i);
    return 0;
}
