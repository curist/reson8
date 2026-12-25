/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8's pages: the state the input layer (ui/ui.c) and the screen share, and the drawing. Part of the unity
 * build, after project.c and before ui/ui.c; the host simulator includes it too. Polly's framework: a header
 * (the page, the tempo, REC, unsaved; messages and questions in an alert box), the main band (the page's
 * picture), the tag (where you are: track > pattern > scene, the page dots), the four knobs' strip (with
 * the track's ink under the values), the encoders' line and the footer (what the keys do here).
 * Each band is drawn only when what it shows changed (a hash of it). Over the main band: a help card (a
 * button held alone), a list (SEL). The look: below. */

/* One unit in parts, in this order: each uses what is above it. */
#include "state.c"
#include "text.c"
#include "model.c"
#include "slots.c"
#include "drawn.c"
#include "mod_view.c"
#include "knob_text.c"
#include "mod_lanes.c"
#include "hits.c"
#include "knobs.c"
#include "tag.c"
#include "footer.c"
#include "cards.c"
#include "lists.c"
#include "draw_list.c"
#include "draw_arrange.c"
#include "draw_steps.c"
#include "draw_engine.c"
#include "draw_play.c"
#include "draw_env.c"
#include "draw_slot.c"
#include "draw_players.c"
#include "draw_mix.c"
#include "draw_weave.c"
#include "draw_mod.c"
#include "draw_page.c"
