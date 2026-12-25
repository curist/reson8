/* SPDX-License-Identifier: MPL-2.0 */
/* The input's bluetooth.c: Bluetooth's rows, and what changed each frame (../bt.c has its state and words). A part of ui.c, which says the order. */

/* ---- Bluetooth (bt.c): audio on or off, the lists' rows, and every frame what changed */
static void bt_midi_set(int on)                  /* GLO's BT MIDI: off ends its links and stops advertising (the audio
                                                  * goes on: the radio stays up for it) */
{
    bt.midi = (uint8_t)(on != 0);
    bt_keep();
    mark_setting();
    if (!on && lst.bt == 2)
        list_end();
    if (on || bt.radio_ready)                    /* during startup bt_poll applies MIDI off once the radio is ready */
        plat_ble_enable(on);
}
static void bt_list(int which)                   /* GLO's AUDIO DEVICE or MIDI DEVICE, SEL: its list */
{
    int r;
    if (which == 2 && plat_ble_linked() && !btdev_busy()) {   /* (one Bluetooth MIDI link at a time) */
        say_no_bb(S_NO_DEVICE, S_COMPUTER_CONNECTED);
        return;
    }
    lst.bt = (uint8_t)which;
    lst.sel = lst.top = 0;
    lst.hold = 0;
    ui.pick_bt = 0;
    bt.t0 = plat_ms();
    list_build();                                /* (on the row it had, else the first past the note) */
    r = list_mem_find(list_key());
    if (r >= 0)
        lst.sel = (uint8_t)r;
    else
        list_first();
    list_scroll(1);
}
static void do_bt_forget(void)
{
    int i = ui.ask_arg;
    char nm[17];
    if (!BTA(known)(i, nm)) {
        act_res = -1;                            /* (it went away under the question: nothing to forget) */
        return;
    }
    if (i == bt.cur && BTA(state)() != PLAT_BTA_OFF)
        BTA(hangup)();                           /* (the device forgotten plays no more) */
    BTA(forget)(i);
    bt.cur = (uint8_t)(i < bt.cur ? bt.cur - 1 : i == bt.cur ? 0 : bt.cur);
    say_bs(S_FORGOTTEN, nm);
}
/* A device's row, SEL (or SAVE): connect it. 1: the radio or the device took the request (what became of it is said
 * as the radio reports it, so a link that fails later only reports and leaves the list it was asked from); 0: nothing
 * was asked - a row that no longer names a device, the radio not up, or the computer's link - and the list stays */
static int bt_row(void)
{
    char nb[BPE_STR_MAX + 1];
    const char *nm = row_name(lst.sel, nb);
    int j = (int)((nm - bt_nm[0]) / (int)sizeof bt_nm[0]);
    if (j < 0 || j >= BT_ROWS)
        return 0;
    if (lst.bt == 2) {
        btdev_choose(j);
        if (btdev_save() == BTDEV_CONNECTING) {
            say_bs(S_CONNECTING_3, btdev_name());
            return 1;
        }
        say_no_bb(S_NO_DEVICE, S_SEARCH_AGAIN);
        return 0;
    }
    if (audio_blk_owner() != 1) {                /* (the block is not Bluetooth's yet: the radio is not up) */
        say_no_bb(S_BT_AUDIO, S_NOT_READY);
        return 0;
    }
    if (bt_ix[j] & 0x80) {                       /* a remembered device: the platform makes the one it pages the last
                                                  * one, so the row that names it is index 0's */
        if (BTA(reconnect)(bt_ix[j] & 0x7F) < 0) {
            say_no_bb(S_BT_AUDIO, S_NOT_READY);
            return 0;
        }
        bt.cur = 0;
    } else {
        bt.cur = 0;                              /* (a new one becomes the last one) */
        BTA(pick)(bt_ix[j]);
    }
    say_bs(S_CONNECTING_3, bt_nm[j]);
    return 1;
}
static void bt_poll(void)
{
    int st, pk, up, ev;
    if (!lst.open)
        lst.bt = 0;
    up = lst.open ? lst.bt : 0;
    if (!bt.radio_ready && plat_ble_radio() == BLE_READY) {   /* plat_ble_state reads OFF with BT MIDI off */
        bt.radio_ready = 1;
        if (!bt.midi)                            /* Bluetooth MIDI was off: off again (fm1-base starts it at every
                                                  * power-on; the radio stays up for the audio) */
            plat_ble_enable(0);
    }
    audio_poll();                                /* AUDIO TO: the knob's value, the block, the radio */
    if (up == 1 && audio_to() != AT_BT) {        /* the choice left Bluetooth: no devices to pick */
        list_end();
        up = 0;
    }
    if (up == 1 && audio_blk_owner() == 1 && !bt.looked) {   /* the audio list is up and the radio is Bluetooth's: look
                                                  * (not while a device is linked) */
        bt.looked = 1;
        st = BTA(state)();
        if (!bt_linking(st) && st != PLAT_BTA_STREAMING)
            BTA(scan)(1);
    } else if ((up != 1 || audio_blk_owner() != 1) && bt.looked) {   /* closed, or the radio going: stop looking */
        bt.looked = 0;
        if (BTA(state)() == PLAT_BTA_SCANNING)
            BTA(scan)(0);
    }
    bt.list = (uint8_t)up;
    st = BTA(state)();
    if (st != bt.was) {
        char nm[17];
        if (!BTA(known)(bt.cur, nm))
            nm[0] = 0;
        if (st == PLAT_BTA_STREAMING)
            say_bs(S_BT_AUDIO, nm);
        else if (st == PLAT_BTA_REFUSED)
            say_no_bb(S_BT_AUDIO, S_REFUSED);
        else if (st == PLAT_BTA_FAILED && (bt_linking(bt.was) || bt.was == PLAT_BTA_STREAMING))
            say_no_bb(S_BT_AUDIO, bt.was == PLAT_BTA_STREAMING ? S_LOST_FM_1 : S_NO_ANSWER);
        bt.was = (uint8_t)st;
    }
    btdev_page(up == 2);                         /* the MIDI devices: looked for while their list is up */
    while ((ev = btdev_event()) != BTDEV_NONE)
        if (ev == BTDEV_CONNECTED)
            say_bs(S_CONNECTED_2, btdev_name());
        else if (ev == BTDEV_NO_ANSWER || ev == BTDEV_LOST)
            say_no(btdev_word(ev), btdev_name());
    if (up == 2 && plat_ble_linked() && !btdev_busy()) {   /* a computer connected meanwhile: no devices */
        list_end();
        say_no_bb(S_NO_DEVICE, S_COMPUTER_CONNECTED);
    }
    pk = BT_PASSKEY();
    if (pk != bt.pin) {                          /* the pairing code, said digit by digit (the header shows it) */
        bt.pin = pk;
        if (pk >= 0) {
            char t[12];
            for (int i = 5, v = pk; i >= 0; i--, v /= 10)
                t[2 * i] = (char)('0' + v % 10), t[2 * i + 1] = ' ';
            t[11] = 0;
            sp_msg("PIN", t, ANN_NOW);
        }
    }
}
