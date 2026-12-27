/* SPDX-License-Identifier: MPL-2.0 */
/* the store across the two flash maps: this build's pool (app.h) and the one before it, 42 sectors from 0x9F000, whose
 * application ended there. storage.c is built once a map (MAP_BEFORE: the old one); the flash goes between them in a file.
 *   save FILE          this map's store: every slot and both preset objects saved, then saved again many times
 *   list FILE LO HI    what this map finds after the loader erased [LO, HI): an object, its seq and its CRC a line
 *   code FILE          the application's bytes where the old pool began
 * store_move_test.sh compares: the way back finds everything; forward with the loader's erase finds nothing, and without
 * it finds some of the old store (so the erase is needed, and the check can fail) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t nor[0x100000];
static int st_read(uint32_t off, void *dst, uint32_t n) { memcpy(dst, nor + off, n); return 0; }
static int st_erase(uint32_t off) { memset(nor + off, 0xFF, 4096); return 0; }
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *s = src;
    for (uint32_t i = 0; i < n; i++)
        nor[off + i] &= s[i];
    return 0;
}
#include "plat.h"
#include "app.h"
#define OLD_BASE 0x9F000u
#define OLD_N 42u
_Static_assert(OLD_BASE + OLD_N * 4096u == APP_STORE_POOL_BASE + APP_STORE_POOL_N * 4096u, "both pools end at run A");
enum { NEW_BASE = APP_STORE_POOL_BASE };
#ifdef MAP_BEFORE
#undef APP_STORE_POOL_BASE
#undef APP_STORE_POOL_N
#undef APP_STORE_POOL_OLD
#define APP_STORE_POOL_BASE OLD_BASE
#define APP_STORE_POOL_N OLD_N
#define APP_STORE_POOL_OLD OLD_N
#endif
int project_pool_keep(uint32_t obj) { (void)obj; return 0; }
#include "storage.c"

static uint8_t pay[ST_PAYLOAD_MAX];
static int save(uint32_t obj, uint32_t salt)
{
    for (uint32_t i = 0; i < sizeof pay; i++)
        pay[i] = (uint8_t)(i * 7u + salt * 31u + (salt >> 8) + obj);
    return st_save(obj, pay, 600u + (salt * 97u + obj * 13u) % 2400u);
}

int main(int argc, char **argv)
{
    int ok = argc >= 3;
    FILE *f;
    if (ok && !strcmp(argv[1], "save")) {
        uint32_t rng = 1u;
        memset(nor, 0xFF, sizeof nor);
        for (uint32_t s = 0; s < NPROJ; s++)
            for (uint32_t k = 0; k < 4u; k++)
                ok &= save(OBJ_PROJ(s, k), s + k) == 0;
        ok &= save(OBJ_UP0, 1u) == 0 && save(OBJ_UP1, 2u) == 0;
        for (uint32_t i = 0; i < 1200u; i++) {
            rng = rng * 1664525u + 1013904223u;
            ok &= save((rng >> 10) % 9u ? OBJ_PROJ((rng >> 14) % NPROJ, (rng >> 20) % 4u) : OBJ_UP0 + (rng >> 25) % 2u, i + 100u) == 0;
        }
    } else {
        ok = ok && (f = fopen(argv[2], "rb")) && fread(nor, 1, sizeof nor, f) == sizeof nor && !fclose(f);
        if (ok && !strcmp(argv[1], "list") && argc == 5) {
            for (uint32_t a = (uint32_t)strtoul(argv[3], 0, 0); a < (uint32_t)strtoul(argv[4], 0, 0); a += 4096u)
                st_erase(a);
            if (st_pool_boot())
                return 1;
            for (uint32_t o = APP_STORE_POOL_OBJ0; o < ST_POOL_LAST; o++) {
                st_hdr_t h;
                if (st_pool_find(o, &h, 0) >= 0)
                    printf("%u %u %08x\n", o, h.seq, h.crc);
            }
            return 0;
        }
        for (uint32_t a = OLD_BASE; a < NEW_BASE; a++)
            nor[a] = (uint8_t)(a * 31u >> 3);
    }
    ok = ok && (f = fopen(argv[2], "wb")) && fwrite(nor, 1, sizeof nor, f) == sizeof nor && !fclose(f);
    return !ok;
}
