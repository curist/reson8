/* SPDX-License-Identifier: MPL-2.0 */
/* RESON-8's settings over USB-MIDI SysEx, for scripts that must not drive the panel for them (tools/unit_guard.py:
 * a unit run's AUTOSAVE off and its AUDIO TO): F0 7D 4C 52 op [value] F7, beside fm1-base's own F0 7D 4C heads
 * (base/tools/fm1_remote.py: 41 Bluetooth audio, 43 the remote, 44 Bluetooth MIDI devices, 47 the log, 48 the crash
 * history, 53 the debug stats, 57 WiFi; none takes 52, so the platform hands it to app_sysex).
 *   1          get (no value: a get with one is a request not known)
 *   2 v        AUTOSAVE: 0 off, 1 on -- the SETTINGS row's code (ui/buttons.c autosave_set): marked, and saved at once when
 *              stopped and the project has a slot, so a stopped set leaves nothing unsaved
 *   3 v        AUDIO TO: 0 FM-1, 1 BT, 2 USB -- the knob's value (bt.c audio_to_pick): the choice 750 ms later, then
 *              the route (the lent block) follows; the answer is "pending", and a get later says it has followed
 * Every request is answered, F0 7D 4C 52 op rc autosave unsaved audio_to route DEVICE.. 00 F7:
 *   rc        0 done; 1 AUTOSAVE set but its save failed (the screen says why: a backup holding the store, a flash
 *             error), so the setting holds unsaved; 2 a request not known (op, or a value out of range): nothing changed
 *   autosave  1 on, 0 off, in force                 unsaved   1: edits not saved yet (app_backup_unsaved)
 *   audio_to  the choice in force (a set: the old one until its 750 ms are up)
 *   route     0 settled, 1 pending (a value waiting for its 750 ms, or the block still moving to the choice)
 *   DEVICE    the AUDIO DEVICE row's words (bt.c bt_adev_text): the device's name while it streams, "connecting",
 *             "choose", or "-" when AUDIO TO is not BT; 20 characters at most, a byte past ASCII sent as '?'
 * The link's own state is Bluetooth audio's remote frame (F0 7D 4C 41 04 F7: "streaming ...", device/bt_own_audio.c
 * bta_frame), not repeated here. Neither set is refused while playing: the panel refuses neither (AUTOSAVE is then
 * marked, not saved). Part of the app's unity build, after ui.c and samples.c. */
#define SX_H0 0x7Du
#define SX_H1 0x4Cu
#define SX_H2 0x52u
enum { SX_GET = 1, SX_AUTOSAVE, SX_AUDIO_TO };

static int set_frame(const uint8_t *p, uint32_t n)
{
    uint8_t f[40];
    char dev[24];
    uint32_t k = 0, i;
    int rc = 0, op;
    if (n < 4u || p[0] != SX_H0 || p[1] != SX_H1 || p[2] != SX_H2)
        return 0;
    op = p[3];
    if (op == SX_AUTOSAVE && n == 5u && p[4] <= 1u)
        rc = autosave_set(p[4]) ? 1 : 0;
    else if (op == SX_AUDIO_TO && n == 5u && p[4] <= AT_USB)
        audio_to_pick(p[4]);
    else if (op != SX_GET || n != 4u)
        rc = 2;
    bt_adev_text(dev);
    f[k++] = 0xF0, f[k++] = SX_H0, f[k++] = SX_H1, f[k++] = SX_H2, f[k++] = (uint8_t)(op & 0x7F);
    f[k++] = (uint8_t)rc;
    f[k++] = (uint8_t)!(proj.rsv[2] & AUTOSAVE_OFF);
    f[k++] = (uint8_t)(app_backup_unsaved() != 0);
    f[k++] = (uint8_t)audio_to();
    f[k++] = (uint8_t)(at_shown >= 0 || audio_blk_owner() == 3);
    for (i = 0; dev[i] && i < 20u; i++)
        f[k++] = (uint8_t)((uint8_t)dev[i] < 0x80u ? dev[i] : '?');   /* (a name's byte past ASCII: '?', not
                                                                          * another character) */
    f[k++] = 0;
    f[k++] = 0xF7;
    plat_sysex_send(f, k);
    return 1;
}
