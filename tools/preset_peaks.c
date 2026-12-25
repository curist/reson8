/* SPDX-License-Identifier: MPL-2.0 */
/* Each factory preset's peak as tests/host/synth_test.c measures it ("every preset renders a 1 s note"): C4 at velocity
 * 100 on a track of its own for 1 s, dry, in dBFS; one line a preset: engine, name, peak. For setting a new engine's
 * preset volumes against the others' (the test wants every peak within 18 dB of the rest, none under -30 dBFS).
 *   tools/preset_peaks.sh */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "synth.h"
#include "fixq.h"                             /* fq_flag_take: a preset that flags the track bus */
#include "hybrid.h"                           /* hyb_bank_hook_set */
#include "instruments.h"                      /* instr_find: the hybrid presets' sets, as the firmware finds them */
#include "res_fixture.h"                      /* plat_res over the region's payload (build/gen/instr_res.bin) */
#include "res_base.h"                           /* res_base(): the frames wavetables, from the region */

#define N 256
static uint8_t par[NTRK + 1][NTP];
static _Alignas(16) uint8_t mem[SYNTH_BYTES];
static synth_t *S = (synth_t *)mem;
static float L[N], R[N], S1[N], S2[N];

int main(void)
{
    res_base();                                /* the frames tables, as app_init sets them (tests/host/res_base.h) */
    hyb_bank_hook_set(instr_find);             /* (2026-11-25) unbound, every hybrid preset but the piano's measured the
                                                * 8 ms exciter's peak, not its set's */
    hyb_resolve_all();                         /* (as app_init: the render parses no set) */
    for (int k = 0; k < NPRESETS; k++) {
        float pk = 0.0f;
        for (int t = 0; t < NTRK; t++)
            sound_default(par[t], EG_HYBRID);
        memcpy(par[0], PRESETS[k].par, NTP_SOUND);
        synth_init(S, par);
        synth_tempo(S, 120.0f);
        synth_note_on(S, 0, 60, 100, 0, 1);
        for (int b = 0; b < 172; b++) {
            memset(L, 0, sizeof L), memset(R, 0, sizeof R), memset(S1, 0, sizeof S1), memset(S2, 0, sizeof S2);
            synth_prepare(S, N);
            synth_render(S, 0, NVOICE, L, R, S1, S2, N);
            for (int i = 0; i < N; i++) {
                pk = fabsf(L[i]) > pk ? fabsf(L[i]) : pk;
                pk = fabsf(R[i]) > pk ? fabsf(R[i]) : pk;
            }
        }
        if (fq_flag_take())                     /* (on the FM-1 its block is silenced and healed: the peak is moot) */
            fprintf(stderr, "preset_peaks: %s: an integer sink's flag is set -- a contribution past its limit\n",
                    PRESETS[k].name);
        printf("%s\t%s\t%.2f\n", EG_NAME[PRESETS[k].par[TP_ENGINE] % NENGINE], PRESETS[k].name,
               pk > 0.0f ? 20.0 * log10((double)pk) : -200.0);
    }
    return 0;
}
