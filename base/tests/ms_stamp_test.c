/* SPDX-License-Identifier: MPL-2.0 */
/* ms_stamp (include/ms_stamp.h): never 0 ("not set"), never ahead of the clock it was taken from, at most 1 ms old --
 * so the unsigned "now - stamp >= N" the sites use cannot wrap in the stamp's own millisecond */
#include <stdio.h>
#include "../include/ms_stamp.h"

int main(void)
{
    static const uint32_t at[] = {0u, 1u, 2u, 3u, 5000u, 5001u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFEu, 0xFFFFFFFFu};
    int fails = 0;
    for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++) {
        uint32_t s = ms_stamp(at[i]), ago = at[i] - s;
        int ok = s != 0 && ago <= 1u;
        printf("ms_stamp(%08X) = %08X, %08X ms ago  %s\n", (unsigned)at[i], (unsigned)s, (unsigned)ago, ok ? "ok" : "FAIL");
        fails += !ok;
    }
    return fails != 0;
}
