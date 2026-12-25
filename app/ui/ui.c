/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8's input: the panel's buttons, keys and encoders, what they do on each page, and the screen reader.
 * Part of the unity build, after pages.c; the host simulator includes it too. The gestures are the OP-XY
 * notebook's, with HOME and GLO as shift keys and a held step as "what is on it":
 *
 *   HOME   Arrange (Song, Band); held: buttons and knobs only - + SELECT tempo, + K1 fine tempo, + PRESETS scene, + a white key
 *          on Arrange = a tap in quarter notes (the tempo)
 *   SEQ    Steps (Feel, Euclid)    EDIT Engine (Play; a drum key's pages)   ENV Envelope (filter envelope)
 *   FX     Filter (Sends)          LFO  LFO (LFO 2)        ARP  Players (its page 2, hold)
 *   GLO    Mix, Master, Setup, Status; held: the mixer's keys from any page (black keys mute, HOME + a black key
 *          solos, a kit's key + white keys mutes its sounds), + OCT- undo, + OCT+ redo (local fork), + PLAY the
 *          song from its start (any page, a press mid-song starting it again)
 *   PLAY   start (from the top: every track's step 1) / stop; REC + PLAY = live recording (stopped: waits for the
 *          first key; playing: keeps REC on); on the Song page the song from the slot picked, and with GLO held the
 *          song from its start on any page
 *   REC    while playing: a tap records, another stops it; holding records while held; stopped: a tap arms step record
 *   SAVE   save (held + white key: a slot, or a user preset on the sound pages)
 *   SELECT the button's pages     ALGORITHM the track      PRESETS the page's item     K1-K4 the page's four */

/* One unit in parts, in this order: each uses what is above it. */
#include "say.c"
#include "sound.c"
#include "stages.c"
#include "transport.c"
#include "steps.c"
#include "steps_paste.c"
#include "steps_move.c"
#include "steps_rec.c"
#include "keys.c"
#include "keys_tick.c"
#include "buttons.c"
#include "knobs.c"
#include "mod.c"
#include "presets.c"
#include "lists.c"
#include "edits.c"
#include "saves.c"
#include "bluetooth.c"
#include "actions.c"
#include "input.c"
#include "lights.c"
#include "speak.c"
#include "frame.c"
