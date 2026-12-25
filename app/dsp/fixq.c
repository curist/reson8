/* SPDX-License-Identifier: MPL-2.0 */
/* fixq.h's state: the conversion's flags, one a core (so no global is written from the render by two cores); on the
 * host, the peaks of the contributions by kind (FQ_PEAK) and their dump (LOOM_PEAKS: tools/headroom.py) */
#include "fixq.h"
#include "audit.h"                                /* HOST_INSTR: the host's peaks */
volatile uint8_t fq_flag[2];
#ifdef PLAT_HOST
#include <stdio.h>
/* each kind's contribution and the sink it goes into (fixq.h FQK_*: the kind's name, then the sink's) */
static const char *const FQK_NAME[FQK_N][2] = {
    {"voice", "trk"}, {"post", "grp"}, {"ret", "grp"}, {"post", "snd"}, {"ret", "snd"},
};
HOST_INSTR static float fq_pk[FQK_N];
HOST_INSTR static unsigned long fq_pn[FQK_N];
void fq_peak_note(int kind, float x)
{
    if (kind < 0 || kind >= FQK_N)
        return;
    x = x < 0.0f ? -x : x;
    if (!(x <= fq_pk[kind]))                     /* (a NaN is a peak too: it is what a sink's flag is for) */
        fq_pk[kind] = x;
    fq_pn[kind]++;
}
void fq_peaks_dump(const char *path)
{
    FILE *f;
    int k;
    if (!path || !*path)
        return;
    if (!(f = fopen(path, "w"))) {
        fprintf(stderr, "LOOM_PEAKS: cannot write %s\n", path);
        return;
    }
    for (k = 0; k < FQK_N; k++)
        fprintf(f, "%s %s %.9g %lu\n", FQK_NAME[k][0], FQK_NAME[k][1], (double)fq_pk[k], fq_pn[k]);
    fclose(f);
}
#endif
