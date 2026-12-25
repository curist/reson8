/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* The radio's four RF records, in id order: the input of ble_hw_wl82_start and rfs_rf_up. The firmware gives them,
 * fm1-base's measured constants (bt_own.c OWN_TRIMS). */
#ifndef BLE_RF_TRIMS_H
#define BLE_RF_TRIMS_H
#include <stdint.h>

struct ble_rf_trims {                    /* the four records' data, in id order */
    uint8_t x106[2], x107[7], x108[20], x187[68];
};
enum { BLE_RF_TRIMS_SIZE = 97 };
_Static_assert(sizeof(struct ble_rf_trims) == BLE_RF_TRIMS_SIZE, "the four RF records: 2 + 7 + 20 + 68 bytes");

#endif
