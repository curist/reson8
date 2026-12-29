/* SPDX-License-Identifier: MPL-2.0 */
/* RESON-8's Bluetooth: audio out to headphones and speakers (plat_bta_*), and the Bluetooth MIDI device it connects
 * to (fm1-base's lib/btdev.h); and AUDIO TO, where the FM-1's audio goes besides its own jack: nowhere (FM-1), to
 * Bluetooth, or to the computer over USB, never both. Setup shows them; GLO's SEL list has AUDIO TO, AUDIO DEVICE and
 * MIDI DEVICE, whose SEL opens the list of devices (pages/lists.c list_bt_audio, list_bt_dev; ui/bluetooth.c bt_poll scans while a
 * list is up and says what happened).
 * The choice is a device setting carried from project to project as the theme is: BT_AUDIO_ON (rsv[2]) is Bluetooth,
 * AUDIO_FM1 (rsv[3]) is the FM-1 and wins, neither is the computer (an old project reads as it did: Bluetooth audio
 * on stays Bluetooth, off is the computer's USB recording; no conversion). Bluetooth MIDI is the project's
 * BT_MIDI_OFF bit: at power-on RESON-8 switches it off again (once the radio is up) when it was off.
 * Bluetooth audio's buffers and USB audio's ring (ten channels, or stereo with the rate converter's buffers) are one
 * static block (audio_blk, 17,728 B) that the arbiter below lends to whichever the player chose, so the two never hold RAM together (docs/superpowers/specs/
 * 2026-12-01-audio-to-design.md). Included by pages.c, after its string helpers; it calls into ui.c (mark_setting,
 * say), which comes later. */

/* the block: Bluetooth's packet queue and receptions' ring, 40 * 332 + 40 * 2 + 12 * 364 (base bt_own_audio.c
 * BP_MEM_BYTES, the larger of the two users; USB's UAC_MEM_IN is 768 * 10 * 2 = 15,360) */
#define AUDIO_BLK 17728u
static void mark_setting(void);                      /* (ui.c: bt.c now calls into it, and into say) */
static void say(text_in a, text_in b);

#define BT_ROWS 8                                    /* the devices a list shows (remembered first, for audio) */

static struct {
    uint8_t midi;                                    /* Bluetooth MIDI on, as the player set it */
    uint8_t radio_ready;                             /* set once per boot, survives UI restarts and BT MIDI off */
    uint8_t cur;                                     /* the remembered device asked last (its row shows the state) */
    uint8_t was;                                     /* the audio's state last frame (what changed is said) */
    uint8_t list;                                    /* the list up last frame: 0, 1 audio, 2 MIDI devices */
    uint8_t looked;                                  /* the audio list is scanning, once the block is Bluetooth's */
    uint32_t t0;                                     /* when the list opened (MIDI: "none found yet" after 8 s) */
    int32_t pin;                                     /* the pairing code said last (-1 none) */
} bt;
static char bt_nm[BT_ROWS][21];                      /* the list's devices' names (its rows point here) */
static uint8_t bt_ix[BT_ROWS];                       /* each one's index: found, or 0x80 | remembered */

#if FM1B_BT_AUDIO
#define BTA(f) plat_bta_##f
#else
/* no Bluetooth audio in this build (the simulator, the browser): a stand-in. The simulator finds "Speaker" half a
 * second into a scan (10 s long) and streams to it 0.3 s after a connect; the browser finds nothing */
#define BTA(f) sim_bta_##f
static struct { uint8_t on, st, found, nk; uint32_t t, off_t, lends, scans; void *mem; char k[4][17]; } sb;
/* the block (as the radio's): lent before the radio can start, taken back only once it is off and has let go (the
 * radio's last run, bti_busy(): 100 ms here, so the arbiter's race can be exercised) */
static uint32_t sim_bta_mem_bytes(void) { return AUDIO_BLK; }
static int sim_bta_mem(void *p)
{
    if (p) {
        sb.mem = p;
        sb.lends++;
        return 0;
    }
    if (!sb.mem)
        return 0;
    if (sb.on || plat_ms() - sb.off_t < 100u)
        return -1;
    sb.mem = 0;
    return 0;
}
static void sim_bta_on(int on)
{
    if (!on == !sb.on)
        return;
    if (on && !sb.mem)                               /* (no block lent: the radio does not start, as the device's) */
        return;
    sb.on = (uint8_t)(on != 0);
    sb.st = on ? PLAT_BTA_NONE : PLAT_BTA_OFF;
    if (!on)
        sb.off_t = plat_ms();
}
static void sim_bta_drop(void)                       /* the script's "bta drop": the link lost */
{
    if (sb.on)
        sb.st = PLAT_BTA_FAILED;
}
static void sim_bta_off(void)                        /* "bta off": the radio switched off from outside (the remote bta) */
{
    sim_bta_on(0);
}
static void sim_bta_scan(int on)
{
    if (!sb.on)
        return;
    if (on) {
        sb.scans++;
        sb.st = PLAT_BTA_SCANNING;
        sb.found = 0;
        sb.t = plat_ms();
    } else if (sb.st == PLAT_BTA_SCANNING)
        sb.st = PLAT_BTA_NONE;
}
static int sim_bta_state(void)
{
    uint32_t dt = plat_ms() - sb.t;
#ifndef PLAT_WEB
    if (sb.st == PLAT_BTA_SCANNING && dt >= 500u)
        sb.found = 1;
#endif
    if (sb.st == PLAT_BTA_SCANNING && dt >= 10000u)
        sb.st = PLAT_BTA_NONE;
    if (sb.st == PLAT_BTA_PAGING && dt >= 300u)
        sb.st = PLAT_BTA_STREAMING;
    return sb.st;
}
static int sim_bta_found(int i, char *name)
{
    (void)sim_bta_state();
    if (i != 0 || !sb.found)
        return 0;
    if (name)
        s_cat(name, "Speaker");
    return 1;
}
static int sim_bta_known(int i, char *name)
{
    if (i < 0 || i >= sb.nk)
        return 0;
    if (name)
        s_cat(name, sb.k[i]);
    return 1;
}
static void sim_bta_pick(int i)
{
    if (!sb.on || !sim_bta_found(i, 0))
        return;
    if (!sb.nk || !s_eq(sb.k[0], "Speaker")) {
        for (int j = sb.nk < 4 ? sb.nk++ : 3; j > 0; j--)
            memcpy(sb.k[j], sb.k[j - 1], sizeof sb.k[0]);
        memset(sb.k[0], 0, sizeof sb.k[0]);
        s_cat(sb.k[0], "Speaker");
    }
    sb.st = PLAT_BTA_PAGING;
    sb.t = plat_ms();
}
static void sim_bta_front(int i)                    /* remembered device i becomes the last one, as the platform's
                                                  * bta_front: the one a reconnect pages is index 0 */
{
    char t[sizeof sb.k[0]];
    if (i <= 0 || i >= sb.nk)
        return;
    memcpy(t, sb.k[i], sizeof t);
    for (int j = i; j > 0; j--)
        memcpy(sb.k[j], sb.k[j - 1], sizeof sb.k[0]);
    memcpy(sb.k[0], t, sizeof t);
}
static int sim_bta_reconnect(int i)
{
    if (!sb.on || i < 0 || i >= sb.nk)
        return -1;
    sim_bta_front(i);
    sb.st = PLAT_BTA_PAGING;
    sb.t = plat_ms();
    return 0;
}
static void sim_bta_forget(int i)
{
    if (i < 0 || i >= sb.nk)
        return;
    for (sb.nk--; i < sb.nk; i++)
        memcpy(sb.k[i], sb.k[i + 1], sizeof sb.k[0]);
}
static void sim_bta_hangup(void)
{
    if (sb.on)
        sb.st = PLAT_BTA_NONE;
}
#ifdef PLAT_HOST
static void sim_bta_remember(const char *a, const char *b)   /* host.c's "btknown": the devices remembered, a and b
                                                  * (the store's stand-in: empty for none) */
{
    sb.nk = 0;
    for (int i = 0; i < 2; i++) {
        const char *nm = i ? b : a;
        if (!nm || !nm[0])
            return;
        memset(sb.k[i], 0, sizeof sb.k[0]);
        s_cat(sb.k[i], nm);
        sb.nk = (uint8_t)(i + 1);
    }
}
#endif
#endif

#ifdef PLAT_HOST
static int sim_passkey = -1;                         /* the script's "passkey N" (host.c): a pairing waiting */
#endif
#if defined(PLAT_HOST) && !defined(PLAT_WEB)
#define BT_PASSKEY() sim_passkey
#else
#define BT_PASSKEY() plat_ble_passkey()
#endif

static int bt_linking(int st) { return st >= PLAT_BTA_PAGING && st <= PLAT_BTA_SETUP; }
/* the audio's state in a word: a row's value, the screen reader's too */
static text_t bt_state_word(int st)
{
    return st == PLAT_BTA_STREAMING ? T(playing) : bt_linking(st) ? T(connecting) : st == PLAT_BTA_REFUSED ? T(refused)
         : st == PLAT_BTA_SCANNING ? T(looking) : st == PLAT_BTA_OFF ? T(off) : T(not_connected);
}
/* ---- AUDIO TO: the choice, the block, and the arbiter that lends it */
enum { AB_FREE, AB_BT, AB_USB, AB_FROM_USB, AB_FROM_BT };   /* who holds the block; the last two are letting go */
static struct {
    uint8_t chosen;                                  /* AT_FM1, AT_BT or AT_USB: the player's, read from the bits once */
    uint8_t read;                                    /* chosen was read from the bits (at power-on, never again) */
    uint8_t owner;                                   /* AB_* */
    uint8_t short_;                                  /* the radio's or the ring's block is bigger than ours: nothing lent */
    uint8_t checked;                                 /* ... checked (the first poll) */
    uint8_t alt;                                     /* the computer's input alt setting last frame */
    uint8_t said_usb;                                /* "Bluetooth has it" said (once per power-on) */
    uint8_t st;                                      /* Bluetooth's state last frame (for the reconnect's wait) */
    uint32_t t_st;                                   /* when it entered that state */
    uint32_t blocks0;                                /* app_blocks when the USB ring was taken back */
} ar;
static uint8_t audio_blk[AUDIO_BLK] PLAT_POOL __attribute__((aligned(4)));   /* the one block (the pool: the effects' own region) */
static int8_t at_shown = -1;                         /* the knob's value while it moves, -1 none pending */
static uint32_t at_turn_ms;                          /* when it last turned (the route follows 750 ms after) */
NAMES_H(AT_NAME, 3, "FM-1", "BT", "USB");            /* the knob's, and the list's row */
#if defined(PLAT_HOST) && !FM1B_BT_AUDIO && !defined(PLAT_WEB)
static uint32_t ar_two_owners;                       /* frames that found both rings' owners holding the block (host.c fails) */
#endif

static int audio_to(void)
{
    if (!ar.read) {                                  /* power-on: from the bits, AUDIO_FM1 first */
        ar.read = 1;
        ar.chosen = (uint8_t)((proj.rsv[3] & AUDIO_FM1) ? AT_FM1 : (proj.rsv[2] & BT_AUDIO_ON) ? AT_BT : AT_USB);
    }
    return ar.chosen;
}
/* what AUDIO TO shows: the knob's pending value while it moves, else the applied choice (setup_knobs and the level row
 * read only this) */
static int audio_to_shown(void) { return at_shown >= 0 ? at_shown : audio_to(); }
static int audio_bt_full(void) { return (proj.rsv[3] & BT_FOLLOW) == 0; }   /* Bluetooth renders at unity, not MASTER's level */
static void audio_to_keep(void)                      /* the choice into the bits (a load or a restore took them away) */
{
    int c = audio_to();
    proj_flag(BT_AUDIO_ON, c == AT_BT);
    proj.rsv[3] = (uint8_t)(c == AT_FM1 ? proj.rsv[3] | AUDIO_FM1 : proj.rsv[3] & ~AUDIO_FM1);
}
static void audio_to_set(int v)                      /* the player's choice: both bits, every time */
{
    ar.chosen = (uint8_t)(v < AT_FM1 ? AT_FM1 : v > AT_USB ? AT_USB : v);
    ar.read = 1;
    audio_to_keep();
    mark_setting();
#if FM1B_USB_HOST
    if (ar.chosen == AT_USB && plat_usb_host_state())
        say(S_AUDIO_TO, S_USB_IS_A_HOST);
#endif
}
/* AUDIO TO's knob (Setup's, the SETTINGS row's) or the settings frame (settings_sx.c) at v: shown at once, the choice
 * (audio_to_set) 750 ms after the last of them (audio_poll). The level row (USB AUDIO or BT AUDIO) follows
 * audio_to_shown(), and each destination keeps its own mode (proj.usb_full; proj.rsv[3]'s BT_FOLLOW) */
static void audio_to_pick(int v)
{
    at_shown = (int8_t)v;
    at_turn_ms = plat_ms();
}
/* who holds the block, for the row and the scenarios: 0 free, 1 Bluetooth, 2 USB, 3 switching (what the choice
 * wants isn't what is held yet) */
static int audio_blk_owner(void)
{
    int want = audio_to() == AT_BT ? AB_BT : audio_to() == AT_USB ? AB_USB : AB_FREE;
    if (ar.short_)
        return 0;
    if (ar.owner != want)
        return 3;
    return ar.owner == AB_BT ? 1 : ar.owner == AB_USB ? 2 : 0;
}
static void audio_reconnect(void)                    /* the remembered device, asked now */
{
    if (BTA(known)(0, 0)) {
        bt.cur = 0;
        BTA(reconnect)(0);
    }
}
/* Once a frame (bt_poll): a pending knob value applied, then one step of the arbiter, never blocking. The app never
 * reacts to the computer: only to the player's choice and to Bluetooth's own state. The block moves one owner at a
 * time: the USB ring is taken back with the interrupts off (no ring user is a main-loop task) and not lent on until
 * app_blocks has moved by two (a render already under way finishes on the block it started with; while radio_quiet
 * skips app_render the count stalls, so the wait does too, which is harmless) and the chip's rate converter is done
 * writing in it (stereo at 48 kHz: under 2 ms; Bluetooth uses the converter next), Bluetooth's after its radio is off and
 * plat_bta_mem(0) says it has let go. This is the only caller of BTA(on) in the app. */
static void audio_poll(void)
{
    int c, st;
    plat_usb_audio_stats_t us;
    if (at_shown >= 0 && plat_ms() - at_turn_ms >= 750u) {   /* the knob rested */
        int v = at_shown;
        at_shown = -1;
        if (v != audio_to())
            audio_to_set(v);
    }
    c = audio_to();
    if (!ar.checked) {
        ar.checked = 1;
        if (BTA(mem_bytes)() > AUDIO_BLK || plat_usb_audio_mem_bytes() > AUDIO_BLK) {
            ar.short_ = 1;
            plat_log("audio blk short");
        }
    }
    plat_usb_audio_stats(&us);                       /* the computer opening its input while Bluetooth is chosen: said once */
    if (c == AT_BT && us.in_alt && !ar.alt && !ar.said_usb) {
        ar.said_usb = 1;
        say(S_USB_AUDIO, S_BLUETOOTH_HAS_IT);
    }
    ar.alt = us.in_alt;
#if defined(PLAT_HOST) && !FM1B_BT_AUDIO && !defined(PLAT_WEB)
    if ((sim_usb_mem(0) || plat_usb_audio_mem_busy()) && sb.mem)   /* two owners at once: a failure of every scenario */
        ar_two_owners++;
#endif
    if (ar.short_)
        return;
    switch (ar.owner) {
    case AB_USB:
        if (c != AT_USB) {
            uint32_t f = plat_lock();
            plat_usb_audio_mem(0);
            plat_unlock(f);
            ar.blocks0 = app_blocks;
            ar.owner = AB_FROM_USB;
        }
        break;
    case AB_FROM_USB:
        if (app_blocks - ar.blocks0 >= 2u && !plat_usb_audio_mem_busy())
            ar.owner = AB_FREE;
        break;
    case AB_BT:
        if (c != AT_BT) {
            BTA(on)(0);
            ar.owner = AB_FROM_BT;
        } else if ((st = BTA(state)()) == PLAT_BTA_OFF) {   /* switched off behind our back (the remote bta): on again */
            BTA(on)(1);
            audio_reconnect();
        } else if (st != ar.st) {
            ar.st = (uint8_t)st;
            ar.t_st = plat_ms();
        } else if ((st == PLAT_BTA_FAILED || st == PLAT_BTA_NONE) && bt.list != 1 && plat_ms() - ar.t_st >= 10000u &&
                   BTA(known)(0, 0)) {               /* fm1-base's own retries are over: ask again every 10 s */
            audio_reconnect();
            ar.t_st = plat_ms();
        }
        break;
    case AB_FROM_BT:
        if (BTA(mem)(0) == 0)
            ar.owner = AB_FREE;
        else if (BTA(state)() != PLAT_BTA_OFF)
            BTA(on)(0);                              /* (something turned the radio on while the block was still lent) */
        break;
    default:                                         /* AB_FREE */
        if (c == AT_BT && bt.radio_ready) {
            memset(audio_blk, 0, sizeof audio_blk);
            BTA(mem)(audio_blk);
            BTA(on)(1);
            ar.st = 0xFF;
            audio_reconnect();
            ar.owner = AB_BT;
        } else if (c == AT_USB) {
            uint32_t f;
            memset(audio_blk, 0, sizeof audio_blk);
            f = plat_lock();
            plat_usb_audio_mem(audio_blk);
            plat_unlock(f);
            ar.owner = AB_USB;
        }
        break;
    }
}
/* Setup's audio-to row: the choice alone (the device is AUDIO DEVICE's row); "..." while the block is switching */
static void audio_to_text(char *t)
{
    *t = 0;
    s_cat(t, audio_blk_owner() == 3 ? PLAIN("...") : nm_at(AT_NAME, audio_to()));
}
/* GLO's AUDIO DEVICE: the device playing, connecting, or "choose" (SEL opens the list); "-" unless Bluetooth is chosen */
static void bt_adev_text(char *t)
{
    int st = BTA(state)();
    *t = 0;
    if (audio_to() != AT_BT) {
        s_cat(t, "-");
        return;
    }
    if (st == PLAT_BTA_STREAMING && BTA(known)(bt.cur, t))
        return;
    s_cat(t, bt_linking(st) || !bt.radio_ready ? S_CONNECTING : S_CHOOSE);
}
/* the Bluetooth MIDI device: connected, connecting, or idle (Setup "none", GLO's list "choose"); a computer's link
 * leaves no room for one */
static void bt_dev_text(char *t, text_in idle, text_in off)
{
    int d = plat_ble_device();
    *t = 0;
    if (!bt.midi) s_cat(t, off);
    else if (d == BLE_DEV_READY) s_cat(t, btdev_name());
    else if (d == BLE_DEV_CONNECTING || d == BLE_DEV_SEARCHING) s_cat(t, S_CONNECTING);
    else if (plat_ble_linked()) s_cat(t, S_COMPUTER_CONNECTED);
    else s_cat(t, idle);
}
static void bt_keep(void)                            /* Bluetooth MIDI's setting, into the project (saved as any change) */
{
    proj_flag(BT_MIDI_OFF, !bt.midi);
}
