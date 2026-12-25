/* SPDX-License-Identifier: MPL-2.0 */
/* The update's two checksums from tables, for a host test that takes them over a whole package thousands of times
 * (ldr_bounds_test.c). ota.c and ldr_core.c keep the firmware's own, bit by bit; a test defines OTA_CRC16_FAST and
 * LDR_CRC32_FAST before it includes them and this file after. The tables are made with the firmware's own, and
 * crc_fast_check compares the two over many lengths, starts and running values: a test calls it first. (A name in
 * brackets is the firmware's function, past the macro.) */
static uint16_t crc16_tab[256];
static uint32_t crc32_tab[256];
static void crc_fast_tables(void)
{
    static int have;
    uint32_t v;
    if (have)
        return;
    for (v = 0; v < 256u; v++) {
        const uint8_t b = (uint8_t)v, z = 0;
        crc16_tab[v] = (uint16_t)(ota_crc16)(&b, 1, 0);
        crc32_tab[v] = (ldr_crc32_run)(v, &z, 1);
    }
    have = 1;
}
static uint32_t OTA_CRC16_FAST(const uint8_t *p, uint32_t n, uint32_t c)
{
    crc_fast_tables();
    while (n--)
        c = (c << 8 & 0xFFFFu) ^ crc16_tab[(c >> 8 ^ *p++) & 0xFFu];
    return c;
}
static uint32_t LDR_CRC32_FAST(uint32_t c, const uint8_t *p, uint32_t n)
{
    crc_fast_tables();
    while (n--)
        c = c >> 8 ^ crc32_tab[(c ^ *p++) & 0xFFu];
    return c;
}
static int crc_fast_check(void)                          /* how many differ: 0 */
{
    static uint8_t b[4099];
    uint32_t i, x = 1, c16 = 0, c32 = 0xFFFFFFFFu, bad = 0;
    for (i = 0; i < sizeof b; i++)
        b[i] = (uint8_t)((x = x * 1664525u + 1013904223u) >> 24);
    for (i = 0; i < 600u; i++) {
        const uint32_t n = i < 300u ? i : (x = x * 1664525u + 1013904223u) >> 20, at = i % (sizeof b - n);
        bad += (ota_crc16)(b + at, n, c16) != OTA_CRC16_FAST(b + at, n, c16);
        bad += (ldr_crc32_run)(c32, b + at, n) != LDR_CRC32_FAST(c32, b + at, n);
        c16 = (ota_crc16)(b + at, n, c16);
        c32 = (ldr_crc32_run)(c32, b + at, n);
    }
    return (int)bad;
}
