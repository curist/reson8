/* SPDX-License-Identifier: MPL-2.0 */
/* The factory presets' bytes as the region carries them (tools/gen_presets.py --region): the generated table, compiled
 * against synth.h's own TP_* and EG_* numbers, written as preset_t's bytes (its name, its sound, its role: chars and
 * bytes only, so no padding and the same on any host). Built and run by the generator, never by the firmware.
 *   presets_dump OUT.bin */
#include <stdio.h>
#include "synth.h"
#include "presets.h"

_Static_assert(sizeof(preset_t) == PRESET_NAME + NTP_SOUND + 1, "preset_t: bytes only, no padding");

/* hybrid-region: none -- it renders nothing: it writes the presets table's bytes, no set is looked up */
/* region-base: none -- it renders nothing: no frames table or piano is read, only the presets table */
int main(int argc, char **argv)
{
    FILE *f;
    if (argc != 2 || !(f = fopen(argv[1], "wb")))
        return 2;
    if (fwrite(PRESETS, 1, sizeof PRESETS, f) != sizeof PRESETS)
        return 1;
    return fclose(f) != 0;
}
