/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Host test of bt_acl.c ba_poll's wait for the device's authentication of us (BA_AUTH_WAIT_MS): from an even
 * millisecond, a second pass in that same millisecond must not ask for the encryption (2026-12-26: the stamp was
 * fm1_ms | 1, 1 ms ahead, so the unsigned age wrapped and the second's wait was skipped). The Classic stack whole, as
 * device/bt_own_audio.c takes it in; no radio register is touched */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define FELUCCA_BT_AUDIO 1
#define FELUCCA_BT_AFH 1
#define FELUCCA_BT_DIAG 0
#define FELUCCA_CDC 0
#define FELUCCA_DUAL 0
#define FELUCCA_BLE 0
#define IN_POOL
#define section(x)                              /* (Mach-O refuses the device's section names) */
#define RING_PUBLISH() ((void)0)
#define HALF_FRAMES 256u
#define SY_TPS_Q8 (24000000u * 256u / 44100u)
static volatile uint32_t fm1_ms;
static void con_puts(const char *s) { (void)s; }
static void con_putc(char c) { (void)c; }
static void con_hex(uint32_t v, uint32_t n) { (void)v, (void)n; }
static void con_dec(uint32_t v) { (void)v; }
static uint32_t str_len(const char *s) { return (uint32_t)strlen(s); }
static void str_cpy(char *d, const char *s, uint32_t n) { snprintf(d, n, "%s", s); }
#include "../../bt/ble/ble_util.h"
struct ble_rf_trims;
static int no_trims(struct ble_rf_trims *t) { (void)t; return 0; }
#define BTI_RADIO_TRIMS no_trims
/* the device's assembly left out: the HAL's interrupt trampolines (top level) and its IRQ on / off */
#define __asm__(...)
#define FM1_IRQ_DEFS 0
#define fm1_irq_off fm1_irq_off_device
#define fm1_irq_on fm1_irq_on_device
#include "fm1_irq.h"
#undef fm1_irq_off
#undef fm1_irq_on
static inline void fm1_irq_off(void) {}
static inline void fm1_irq_on(void) {}
#include "../../bt/br/bt_audio.h"
#include "../../bt/br/bt_inq.c"

static int fails;
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    fails += !ok;
}
static uint32_t sent;                                   /* LMP PDUs out */
static void sink(void *ctx, const uint8_t *pdu, uint32_t len) { (void)ctx, (void)pdu, (void)len; sent++; }
static void poll_at(uint32_t ms) { fm1_ms = ms; ba_poll(); }

int main(void)
{
    bti.mode = BTI_M_CONN;
    bp_ssp.send = sink;
    bp_ssp.init = 1;
    bp_ssp.st = BTP_AUTHED;
    bp.conn_ms = 5000u;
    poll_at(5000u);
    poll_at(5000u);
    check("a second pass in the same even ms: no encryption yet", !sent && bp_ssp.st == BTP_AUTHED);
    poll_at(5000u + BA_AUTH_WAIT_MS - 2u);
    check("... nor 2 ms short of the wait", !sent && bp_ssp.st == BTP_AUTHED);
    poll_at(5000u + BA_AUTH_WAIT_MS);
    check("... the wait over: the encryption asked", sent == 1u && bp_ssp.st == BTP_MODEREQ);
    return fails != 0;
}
