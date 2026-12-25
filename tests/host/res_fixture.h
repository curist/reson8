/* SPDX-License-Identifier: MPL-2.0 */
/* The region's payload for a host build (plat.h plat_res, plat_res_at): on the FM-1 device/res.c answers from the
 * flash; here a buffer of our own holds the payload the firmware ships - build/gen/instr_res.bin (tools/gen_instruments.py,
 * the hybrid instruments' directory), the file base/tools/build.py embeds and the package carries - so a driver that asks
 * reads what a unit reads. When the header has a second run (FM1B_RES2_LEN) build/gen/instr_res2.bin holds run B, and
 * RES_FIXTURE_FILE holds run A alone. The buffers are 4-aligned for the reason the generated fm1b_res_data[] is, and
 * each payload is checked against the header's CRC-32 the way res.c checks the region (a torn or foreign file fails the
 * test, it does not read silent).
 *
 *   res_present = 0             an FM-1 updated without the region (plat_host.c's "res 0"): plat_res answers 0
 *   const uint8_t *plat_res(uint32_t *len)
 *   const uint8_t *plat_res_at(uint32_t off, uint32_t n)
 *
 * One driver, one translation unit that includes this: plat_res and plat_res_at are the definitions a unit linking
 * app/instruments.c takes (they are plat.h's, as plat_host.c's are). Built with -Ibuild/gen, where tests/host/res_header.py
 * writes fm1_res.h. */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "plat.h"                         /* plat_res, plat_res_at prototypes */
#include "fm1_res.h"                      /* FM1B_RES_LEN/CRC/CUT/CRC_A, FM1B_RES2_LEN/CRC */

#ifndef RES_FIXTURE_FILE
#define RES_FIXTURE_FILE "build/gen/instr_res.bin"
#endif
#ifndef RES2_FIXTURE_FILE
#define RES2_FIXTURE_FILE "build/gen/instr_res2.bin"
#endif

static uint8_t _Alignas(4) res_payload[FM1B_RES_CUT];
#if FM1B_RES2_LEN
static uint8_t _Alignas(4) res_payload2[FM1B_RES2_LEN];
#endif
static int res_loaded;

int res_present = 1;                      /* 0: as an FM-1 whose region is missing, torn or another build's */

/* zlib's CRC-32, 4 bits a step (res.c counts the region with its own; a host read checks the file the same way) */
static uint32_t res_fixture_crc32(const uint8_t *p, uint32_t n)
{
    static const uint32_t T[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        c = (c >> 4) ^ T[c & 15u];
        c = (c >> 4) ^ T[c & 15u];
    }
    return ~c;
}

static void res_fixture_load(const char *path, uint8_t *dst, uint32_t want, uint32_t crc, const char *what)
{
    FILE *f = fopen(path, "rb");
    long size;
    size_t n;
    if (!f) {
        fprintf(stderr, "no %s (%s): run tests/host/res_gen.sh\n", path, what);
        exit(2);
    }
    size = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    rewind(f);
    n = fread(dst, 1, want, f);
    fclose(f);
    if (size != (long)want || n != want || res_fixture_crc32(dst, (uint32_t)n) != crc) {
        fprintf(stderr, "%s (%s): %ld B: not the payload fm1_res.h names (%u B, CRC %08X)\n", path, what, size,
                (unsigned)want, (unsigned)crc);
        exit(2);
    }
}

static void res_fixture_ensure(void)
{
    if (res_loaded)
        return;
    res_fixture_load(RES_FIXTURE_FILE, res_payload, (uint32_t)FM1B_RES_CUT, (uint32_t)FM1B_RES_CRC_A, "run A");
#if FM1B_RES2_LEN
    res_fixture_load(RES2_FIXTURE_FILE, res_payload2, (uint32_t)FM1B_RES2_LEN, (uint32_t)FM1B_RES2_CRC, "run B");
#endif
    res_loaded = 1;
}

const uint8_t *plat_res(uint32_t *len)
{
    res_fixture_ensure();
    if (len)
        *len = res_present ? (uint32_t)FM1B_RES_LEN : 0u;
    return res_present ? res_payload : 0;
}

const uint8_t *plat_res_at(uint32_t off, uint32_t n)
{
    res_fixture_ensure();
    if (!res_present)
        return 0;
    if (off <= FM1B_RES_CUT && n <= FM1B_RES_CUT - off)
        return res_payload + off;
#if FM1B_RES2_LEN
    if (off >= FM1B_RES_CUT && off - FM1B_RES_CUT <= FM1B_RES2_LEN &&
        n <= FM1B_RES2_LEN - (off - FM1B_RES_CUT))
        return res_payload2 + (off - FM1B_RES_CUT);
#endif
    return 0;
}
