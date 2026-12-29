#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The help cards, the cold UI / screen-reader strings and the names (app/names.h: every NAMES(table, count, "a", "b", ...),
NM(id) and T(id) in app/ and in the generated headers beside OUT.h), in one packed pool (upstream LOOM c5c2a3b2; its coding
and the names since 703c4904: tools/textpack.py, a dictionary of pieces, each in a prefix code).

The cards stay written in app/pages/cards.c, between `#if 0 /* CARD rows` and its `#endif`; the cold strings live in ACTIONS,
ABOUT and STRINGS below. A string's place is 16 bits, in digits of 2 bits; a string that another text ends in is that text's
end. A table's texts are one after another. app/pages/state.c bpe_next unpacks one on demand (no static RAM). Every text is
read back here before the header is written.

  tools/gen_cards.py OUT.h        (the build: app/fm1.toml gen, after the headers that have names in them; writes OUT.h and
                                   names_at.h beside it; reads app/ beside this script's repository)

Packing takes some 8 s, so OUT.h says what it was packed from, and is left alone when that is the same.
"""
import ast
import collections
import hashlib
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import csrc  # noqa: E402
import gen_out  # noqa: E402
import textpack  # noqa: E402

BEGIN, END = "#if 0 /* CARD rows", "#endif /* CARD rows */"
CARD_PG, CARD_OFF = 45, 14                          # a card's pages, a bit each, and its place's bits: with its button, 8 bytes


def fail(msg):
    sys.exit(f"gen_cards: {msg}")


def split_top(s):
    """s split at its top-level commas (outside parentheses and string literals)"""
    out, depth, cur, i = [], 0, "", 0
    while i < len(s):
        c = s[i]
        if c == '"':
            j = i + 1
            while s[j] != '"':
                j += 2 if s[j] == "\\" else 1
            cur += s[i:j + 1]
            i = j + 1
            continue
        depth += c in "({"
        depth -= c in ")}"
        if c == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += c
        i += 1
    if cur.strip():
        out.append(cur.strip())
    return out


def c_string(expr):
    """a field's C string (adjacent literals joined), or None for 0"""
    if expr == "0":
        return None
    parts = re.findall(r'"(?:[^"\\]|\\.)*"', expr)
    if not parts or re.sub(r'"(?:[^"\\]|\\.)*"', "", expr).strip():
        fail(f"a field that is neither string literals nor 0: {expr!r}")
    s = "".join(ast.literal_eval(p) for p in parts)
    if not s or any(not 0 < ord(ch) < 127 for ch in s):
        fail(f"a card's string must be non-empty printable ASCII: {s!r}")
    return s


def rows(src):
    at = src.find(BEGIN)
    end = src.find(END, at)
    if at < 0 or end < 0:
        fail(f"app/pages/ has no {BEGIN!r} ... {END!r} block")
    body = src[src.index("\n", at) + 1:end]
    body = re.sub(r"/\*.*?\*/", " ", body, flags=re.S)
    out = []
    for row in split_top(body):
        if not (row.startswith("{") and row.endswith("}")):
            fail(f"a row that is not {{...}}: {row[:60]!r}")
        f = split_top(row[1:-1])
        if len(f) != 5:
            fail(f"a row of {len(f)} fields, not 5 (button, pages, title, line 1, line 2 or 0): {row[:60]!r}")
        title, l1, l2 = c_string(f[2]), c_string(f[3]), c_string(f[4])
        if title is None or l1 is None:
            fail(f"a card without its title or first line: {row[:60]!r}")
        out.append((f[0], f[1], title, l1, l2))
    if not out:
        fail("no cards")
    return out


# === ACTIONS AND STRS ===
ACTIONS = [
    "CLEAR NOTES", "CLEAR LOCKS", "CLEAR NOTES AND LOCKS", "COPY PATTERN", "PASTE PATTERN", "DUPLICATE BAR",
    "ENGINE", "PRESET", "RANDOMIZE SOUND", "SAVE AS PRESET", "RESET SOUND", "FOLLOWS CONDUCTOR", "INSERT SLOT",
    "DELETE SLOT", "CLEAR SONG", "PLAY SONG", "PROJECT 1", "PROJECT 2", "PROJECT 3", "PROJECT 4", "PROJECT 5", "PROJECT 6", "PROJECT 7",
    "PROJECT 8", "NEW PROJECT", "USB AUDIO", "CLEAR SCENE", "ALL NOTES OFF", "EFFECT", "REMOVE", "COUNT-IN",
    "PLAY MODE", "FILTER TYPE", "LOW CUT", "HIGH CUT", "SEND TO FX 2", "KEEP AS PATTERN", "THEME", "PUMP SOURCE",
    "RELEASE", "ACCENT", "MASTER LEVEL", "SWITCH SCENES AT", "SAVE TO", "AUTOSAVE", "RANDOMIZE T2 TO T8", "MIDI OUT",
    "LOOP THROWS", "COPY BAR", "COPY STEP", "PASTE BAR", "PASTE STEP", "PASTE LOCKS ONLY", "DOUBLE PATTERN",
    "CLEAR LOCKS", "CC OUT", "PROGRAM CHANGE OUT", "KIT", "SAVE KIT", "KNOB CC", "USB PORT", "BT MIDI",
    "AUDIO DEVICE", "MIDI DEVICE", "DEVICE", "LOOK AGAIN", "FORGET", "DISCONNECT", "CLEAR", "ROTATE", "PASTE",
    "COPY TO EMPTY", "CLEAR BAR", "COPY SOUND", "PASTE SOUND", "COPY KIT", "PASTE KIT", "COPY SCENE", "PASTE SCENE",
    "DUPLICATE SLOT", "KIT FILTER", "SHIFT NOTES", "LARGE TYPE", "CC IN", "OTHER CHANNELS", "SHOW MODULATION",
    "LANE", "REMOVE LANE", "CLEAR LANE", "TRACK", "PAGE", "KNOB", "ADD LANE", "LEARN", "SHAPE", "TARGET TRACK",
    "TARGET PAGE", "TARGET KNOB", "LEARN TARGET", "FX 1", "FX 2", "EXTRA 1", "EXTRA 2", "EXTRA 3", "EXTRA 4",
    "MIDI CHANNEL", "LOOP LEAD-IN", "ENDING", "LENGTH", "RISER TAIL", "TARGET", "SUSTAIN", "LOOP", "TARGET", "SUSTAIN", "LOOP",
    "DELETE BAR", "CLEAR STEP", "CLEAR SOUND", "TIME SIGNATURE", "FIRST NOTE", "AUDITION", "SYNC",
    "CONTENT LED", "RANDOMIZE PRESET", "KEEP", "LOOP BAR",
]

ABOUT = [
    "the sound as it is", "a soft saturation", "a sine wavefolder", "fewer bits, lower sample rate",
    "a ring modulator", "a tilt EQ", "a worn tape's warmth and wow", "an old sampler's grain", "a lofi sampler's grit",
    "sweeping notches", "two voices swaying apart", "rhythmic echoes", "",
    "volume rises and falls", "a filter opened as you play", "a lamp-swept phase", "the Juno's chorus",
    "a distortion pedal", "a dark, ducking tail", "rhythmic chopping",
]

# cold strings: (macro, string); the source names S_<MACRO> in pages/*.c / ui/*.c
STRINGS = [
    ("S_SAVED", "SAVED"),
    ("S_CLEARED", "CLEARED"),
    ("S_COPIED", "COPIED"),
    ("S_PASTED", "PASTED"),
    ("S_ROTATED", "ROTATED"),
    ("S_DUPLICATED", "DUPLICATED"),
    ("S_RECORDED", "RECORDED"),
    ("S_LOCKS_CLEARED", "LOCKS CLEARED"),
    ("S_STEP_CLEARED", "STEP CLEARED"),
    ("S_STEPS_CLEARED", "STEPS CLEARED"),
    ("S_NEW_PROJECT", "NEW PROJECT"),
    ("S_LOADED", "LOADED"),
    ("S_SCRAMBLED", "SCRAMBLED"),
    ("S_RESET", "RESET"),
    ("S_INSERTED", "INSERTED"),
    ("S_DELETED", "DELETED"),
    ("S_PRESET_SAVED", "PRESET SAVED"),
    ("S_ALL_NOTES_OFF", "ALL NOTES OFF"),
    ("S_REMOVED", "REMOVED"),
    ("S_WOVEN", "WOVEN"),
    ("S_DOUBLED", "DOUBLED"),
    ("S_SHIFTED", "SHIFTED"),
    ("S_NOT_SAVED", "NOT SAVED"),
    ("S_FLASH_ERROR", "flash error"),
    ("S_ONLY_3_KITS_PLAY", "only 3 kits play"),
    ("S_MIDI_CLOCK_IN", "MIDI CLOCK IN"),
    ("S_IT_SETS_THE_TEMPO", "it sets the tempo"),
    ("S_NO_SOUND_MUTES", "NO SOUND MUTES"),
    ("S_ONLY_ON_THE_FIRST_FOUR_KITS", "only on the first four kits"),
    ("S_MUTED", "MUTED"),
    ("S_UNMUTED", "UNMUTED"),
    ("S_WET_ONLY", "WET ONLY"),
    ("S_NO_PRESETS", "NO PRESETS"),
    ("S_NO_PRESETS_2", "no presets"),
    ("S_NO_OTHER", "no other"),
    ("S_KEPT", "kept"),
    ("S_KEPT_2", " kept"),
    ("S_KEPT_3", ", kept"),
    ("S_OCTAVE_3", ", octave "),
    ("S_NONE_FREE", "none free"),
    ("S_FOR_THIS_INSTRUMENT", "for this instrument"),
    ("S_FOR_THIS_ENGINE", "for this engine"),
    ("S_NO_PATTERN", "NO PATTERN"),
    ("S_TURN_KNOB_1", "turn KNOB 1"),
    ("S_TURN_KNOB_4", "turn KNOB 4"),
    ("S_STEPS_KNOB_1", "Steps' KNOB 1"),
    ("S_SEQ_THEN_KNOB_1", "SEQ, then KNOB 1"),
    ("S_NOTHING_TO_REDO", "NOTHING TO REDO"),
    ("S_NOTHING_TO_UNDO", "NOTHING TO UNDO"),
    ("S_NO_UNDO", "NO UNDO"),
    ("S_FOR_THIS_RECORDING", "for this recording"),
    ("S_NO_ROOM", "NO ROOM"),
    ("S_THE_PATTERNS_ARE_FULL", "the patterns are full"),
    ("S_REDO", "REDO"),
    ("S_UNDO", "UNDO"),
    ("S_NO_SONG", "NO SONG"),
    ("S_PRESS_A_WHITE_KEY", "press a white key"),
    ("S_RECORDING", "RECORDING"),
    ("S_PRESS_REC_TO_STOP", "press REC to stop"),
    ("S_LOOPING", "LOOPING"),
    ("S_PLAY_A_NOTE_TO_START", "play a note to start"),
    ("S_COUNT_IN", "COUNT-IN"),
    ("S_THEN_RECORDING", "then recording"),
    ("S_STEP_RECORD_OFF", "step record off"),
    ("S_PLAY_FROM_BAR", "PLAY FROM BAR"),
    ("S_STEP_RECORD", "STEP RECORD"),
    ("S_PLAY_TO_ADD_NOTES", "play to add notes"),
    ("S_RECORD_OFF", "RECORD OFF"),
    ("S_NO_EFFECT_YET", "NO EFFECT YET"),
    ("S_CHOOSE_ONE_ON_EDIT_FIRST", "choose one on EDIT first"),
    ("S_LENGTH", "LENGTH"),
    ("S_NO_LANE_LEFT", "NO LANE LEFT"),
    ("S_CLEAR_LOCKS_FIRST", "clear locks first"),
    ("S_TOO_MANY_DIFFERENT_HITS", "too many different hits"),
    ("S_7_TRICK_CHANCES_IN_USE", "7 trick chances in use"),
    ("S_CAN_T_PASTE", "CAN'T PASTE"),
    ("S_CAN_T_MOVE", "CAN'T MOVE"),
    ("S_STEP_FULL", "STEP FULL"),
    ("S_4_NOTES_AT_MOST", "4 notes at most"),
    ("S_LOCKS_FULL", "LOCKS FULL"),
    ("S_SOME_LOCKS_LEFT_OUT", "some locks left out"),
    ("S_NOT_ON_THIS_STEP", "NOT ON THIS STEP"),
    ("S_NOTHING_TO_MOVE", "NOTHING TO MOVE"),
    ("S_NO_LOCK", "NO LOCK"),
    ("S_NEW_SCENE", "NEW SCENE"),
    ("S_EMPTY", "EMPTY"),
    ("S_KEY", "KEY"),
    ("S_SOLO", "SOLO"),
    ("S_SOLO_OFF", "SOLO OFF"),
    ("S_KIT_SOUND", "KIT SOUND"),
    ("S_ALL", "all"),
    ("S_LFO_ON", "LFO ON"),
    ("S_LFO_OFF", "LFO OFF"),
    ("S_SONG_FULL", "SONG FULL"),
    ("S_64_SLOTS_AT_MOST", "64 slots at most"),
    ("S_MOD", "MOD"),
    ("S_ADDED_TO_STEP", "added to step"),
    ("S_REMOVED_FROM_STEP", "removed from step"),
    ("S_SOUND", "SOUND"),
    ("S_ADDED_TO_STEPS", "added to steps"),
    ("S_REMOVED_FROM_STEPS", "removed from steps"),
    ("S_WOVEN_IN", "WOVEN IN"),
    ("S_WEAVE_OFF", "WEAVE OFF"),
    ("S_FOLLOWS_CONDUCTOR", "follows conductor"),
    ("S_NOT_FOLLOWING", "not following"),
    ("S_FOLLOW", "FOLLOW"),
    ("S_OFF", "off"),
    ("S_FREE_PLAY", "FREE PLAY"),
    ("S_ON", "on"),
    ("S_NO_ENVELOPE", "NO ENVELOPE"),
    ("S_BOTH_GROUPS", "BOTH GROUPS"),
    ("S_TAKES_NO_EFFECTS", " takes no effects"),
    ("S_SET_EFFECTS_ON_T1_TO_T8", "Set effects on T1 to T8"),
    ("S_ON_A_MIDI_TRACK", "on a MIDI track"),
    ("S_OCTAVE", "OCTAVE"),
    ("S_SKIP", "SKIP"),
    ("S_BACK_2", "BACK"),
    ("S_SCENES", "SCENES"),
    ("S_17_TO_32", "17 to 32"),
    ("S_1_TO_16", "1 to 16"),
    ("S_BAR", "BAR"),
    ("S_PATTERN", "PATTERN"),
    ("S_NONE", "none"),
    ("S_NO_TRANSPOSE", "NO TRANSPOSE"),
    ("S_NO_OCTAVES", "NO OCTAVES"),
    ("S_OUT_OF_RANGE", "OUT OF RANGE"),
    ("S_A_NOTE_IS_TOO_HIGH", "a note is too high"),
    ("S_A_NOTE_IS_TOO_LOW", "a note is too low"),
    ("S_OCTAVE_UP", "OCTAVE UP"),
    ("S_OCTAVE_DOWN", "OCTAVE DOWN"),
    ("S_EFFECT", "EFFECT"),
    ("S_NO_MEMORY", "NO MEMORY"),
    ("S_JET", "jet"),
    ("S_DEEP", "deep"),
    ("S_NO_AUTOMATION", "NO AUTOMATION"),
    ("S_GROUP", "GROUP"),
    ("S_DRUMS", "drums"),
    ("S_MELODIC", "melodic"),
    ("S_KEYS", "KEYS"),
    ("S_CHORDS", "chords"),
    ("S_NOTES", "notes"),
    ("S_HOLD_A_STEP", "HOLD A STEP"),
    ("S_OR_TAP_ONE_FIRST", "or tap one first"),
    ("S_NO_LANE", "NO LANE"),
    ("S_PRESS_SEL_TO_ADD_ONE", "press SEL to add one"),
    ("S_VALUE_CLEARED", "value cleared"),
    ("S_STEP_VALUES", "step values"),
    ("S_TARGET", "TARGET"),
    ("S_EIGHT_LANES", "EIGHT LANES"),
    ("S_A_PATTERN_S_MOST", "a pattern's most"),
    ("S_LANES_FULL", "LANES FULL"),
    ("S_96_LOCKS_AND_LANES", "96 locks and lanes"),
    ("S_LANE_ADDED", "LANE ADDED"),
    ("S_ALREADY_A_LANE", "ALREADY A LANE"),
    ("S_ON_THAT_KNOB", "on that knob"),
    ("S_KIT_FILTER", "KIT FILTER"),
    ("S_FILTER", "FILTER"),
    ("S_LIST", "LIST"),
    ("S_NOTHING_HERE", "nothing here"),
    ("S_USB_AUDIO", "USB AUDIO"),
    ("S_PATTERN_2", "pattern"),
    ("S_PASTED_LOCKS_FULL", "PASTED, LOCKS FULL"),
    ("S_NO_STEP_HELD", "no step held"),
    ("S_STEP", "step"),
    ("S_LOCKS", "locks"),
    ("S_BAR_2", "bar"),
    ("S_SET_WEAVE_ON_THE_ARP_PAGE", "set Weave on the ARP page"),
    ("S_NO_EMPTY_PATTERN", "NO EMPTY PATTERN"),
    ("S_CLEAR_ONE_FIRST", "clear one first"),
    ("S_KEPT_AS", "KEPT AS"),
    ("S_COPIED_LOCKS_FULL", "COPIED, LOCKS FULL"),
    ("S_COPIED_TO", "COPIED TO"),
    ("S_16_BARS_AT_MOST", "16 bars at most"),
    ("S_NO_BAR_HERE", "NO BAR HERE"),
    ("S_PAST_THE_PATTERN_S_END", "past the pattern's end"),
    ("S_256_STEPS_AT_MOST", "256 steps at most"),
    ("S_DOUBLED_LOCKS_FULL", "DOUBLED, LOCKS FULL"),
    ("S_KIT", "KIT"),
    ("S_CUSTOM", "custom"),
    ("S_NO_KIT", "NO KIT"),
    ("S_KIT_SAVED", "KIT SAVED"),
    ("S_SONG", "song"),
    ("S_STOP_FIRST", "STOP FIRST"),
    ("S_TO_SWITCH_PROJECTS", "to switch projects"),
    ("S_STOP_RECORDING", "STOP RECORDING"),
    ("S_TO_SAVE", "to save"),
    ("S_TO_DELETE", "to delete"),
    ("S_NOT_DELETED", "NOT DELETED"),
    ("S_MEMORY_FULL", "MEMORY FULL"),
    ("S_NEWER_FORMAT", "NEWER FORMAT"),
    ("S_OLD_FORMAT", "OLD FORMAT"),
    ("S_EMPTY_SLOT", "EMPTY SLOT"),
    ("S_DEFAULTS_LOADED", "defaults loaded"),
    ("S_PROJECT_DAMAGED", "PROJECT DAMAGED"),
    ("S_LEFT_AS_IT_WAS", "left as it was"),
    ("S_RANDOMIZED", "RANDOMIZED"),
    ("S_T2_TO_T8", "T2 to T8"),
    ("S_NO_FREE_SLOT", "no free slot"),
    ("S_NO_DEVICE", "NO DEVICE"),
    ("S_COMPUTER_CONNECTED", "computer connected"),
    ("S_FORGOTTEN", "FORGOTTEN"),
    ("S_CONNECTING_3", "CONNECTING"),
    ("S_SEARCH_AGAIN", "search again"),
    ("S_BT_AUDIO", "BT AUDIO"),
    ("S_NOT_READY", "not ready"),
    ("S_REFUSED", "refused"),
    ("S_LOST_FM_1", "lost: FM-1"),
    ("S_NO_ANSWER", "no answer"),
    ("S_CONNECTED_2", "CONNECTED"),
    ("S_NO_KNOB", "NO KNOB"),
    ("S_PICK_A_PAGE_AND_KNOB", "pick a page and knob"),
    ("S_LEARN", "LEARN"),
    ("S_TURN_A_KNOB_ON_ANY_PAGE", "turn a knob on any page"),
    ("S_WEAVES", "weaves"),
    ("S_NOTHING_TO_CLEAR", "NOTHING TO CLEAR"),
    ("S_ONE_BAR", "ONE BAR"),
    ("S_IT_LOOPS_ALREADY", "it loops already"),
    ("S_ENGINE", "ENGINE"),
    ("S_PRESET", "PRESET"),
    ("S_NO_SLOT_HERE", "NO SLOT HERE"),
    ("S_SLOT", "slot"),
    ("S_THIS_SCENE", "this scene"),
    ("S_AUDIO_DEVICE", "AUDIO DEVICE"),
    ("S_CHOOSE_BT_FIRST", "choose BT first"),
    ("S_BT_MIDI_OFF", "BT MIDI OFF"),
    ("S_TURN_IT_ON_FIRST", "turn it on first"),
    ("S_LOOKING", "LOOKING"),
    ("S_FOR_DEVICES", "for devices"),
    ("S_DISCONNECTED", "DISCONNECTED"),
    ("S_EIGHT_SLOTS", "EIGHT SLOTS"),
    ("S_WHITE_KEYS_1_TO_8", "white keys 1 to 8"),
    ("S_POOL", "POOL"),
    ("S_CHORD", "CHORD"),
    ("S_MINUS", "minus "),
    ("S_LIT", " "),
    ("S_LIT_2", ", "),
    ("S_LOCKED", "locked, "),
    ("S_CENTER", "center"),
    ("S_AND", " and "),
    ("S_LIT_3", ":"),
    ("S_PAGE", ", page "),
    ("S_OF", " of "),
    ("S_PAGE_2", " page"),
    ("S_LIT_4", ": "),
    ("S_PLAYING", "playing"),
    ("S_STOPPED", "stopped"),
    ("S_RECORDING_2", ", recording"),
    ("S_STEP_RECORD_2", ", step record"),
    ("S_TEMPO", ", tempo "),
    ("S_SCENE", ", scene "),
    ("S_SPREAD_ACROSS_YOUR_PATTERN", ", spread across your pattern"),
    ("S_STEPS_ON", "steps on: "),
    ("S_VALUES_ON", ", values on: "),
    ("S_KEYS_MUTED", " keys muted: "),
    ("S_MUTED_2", "muted: "),
    ("S_ENGINE_2", "engine "),
    ("S_AUDIO_LOAD", "audio load "),
    ("S_PERCENT_VOICES", " percent, voices "),
    ("S_PEAK", ", peak "),
    ("S_PERCENT_GUARD_TRIPS", " percent, guard trips "),
    ("S_DROPOUTS", ", dropouts "),
    ("S_UNDO_2", ", undo "),
    ("S_REDO_2", ", redo "),
    ("S_NOT_AVAILABLE", ", not available"),
    ("S_ACTION", ", action"),
    ("S_MENU", ", menu"),
    ("S_SWITCH", ", switch"),
    ("S_BUTTON", " button"),
    ("S_SCENE_2", "Scene "),
    ("S_TEMPO_2", "Tempo "),
    ("S_ON_THE_STEP", " on the step"),
    ("S_FOLLOW_2", "follow"),
    ("S_KIT_2", "kit"),
    ("S_SOUND_2", "sound"),
    ("S_NO_COPY", "no copy"),
    ("S_NONE_ON_THAT_KNOB", "none on that knob"),
    ("S_ALL_EIGHT_USED", "all eight used"),
    ("S_2_BARS", "2 bars"),
    ("S_8_BARS", "8 bars"),
    ("S_4_BARS", "4 bars"),
    ("S_COPIED_FROM_HERE", "copied from here"),
    ("S_NOTHING_COPIED", "nothing copied"),
    ("S_NO_WEAVE", "no weave"),
    ("S_NO_MOD_PATTERN_YET", "NO MOD PATTERN YET"),
    ("S_NO_LANES_YET", "NO LANES YET"),
    ("S_RANDOMIZE_KIT", "RANDOMIZE KIT"),
    ("S_SOUND_FILTER", "SOUND FILTER"),
    ("S_PIN", "PIN"),
    ("S_COUNT_IN_2", "Count-in"),
    ("S_PLAY_A_NOTE", "Play a note"),
    ("S_UNSAVED", "unsaved"),
    ("S_LIT_5", "+"),
    ("S_MUTE", "mute"),
    ("S_NO_PATTERN_2", "No pattern"),
    ("S_PRESS_BLACK_KEYS_1_TO_8_TO_ROUTE_TRACKS", "press black keys 1 to 8 to route tracks"),
    ("S_TRACKS_THAT_FOLLOW", "tracks that follow"),
    ("S_WITH_FOLLOW_OFF_THE_CONDUCTOR_S", "With follow off, the conductor's"),
    ("S_OWN_KEYS_AND_STEPS_SET_THE_CHORDS", "own keys and steps set the chords."),
    ("S_PLAY_CHORDS_OR_A_BASS_LINE_ON_IT", "Play chords or a bass line on it."),
    ("S_TRACKS_THAT_FOLLOW_THE_SOURCE_IN_COLOR", "tracks that follow; the source in color"),
    ("S_TRACKS_THAT", "tracks that"),
    ("S_FOLLOW_3", "follow:"),
    ("S_NO_KIT_FILTER_PRESS_PRESET_TO_ADD_ONE", "No kit filter. Press PRESETS to add one"),
    ("S_KIT_FILTER_LOW_CUT_COMPRESSION_DRIVE_HI_CUT", "kit filter: low cut, compression, drive, high cut"),
    ("S_FX_I", "FX 1"),
    ("S_FX_II", "FX 2"),
    ("S_SET_UP_FX_I_AND_FX_II_ON_GLO", "Set up FX 1 and FX 2 on GLO"),
    ("S_PUMPS_THIS_TRACK_S_VOLUME", "pumps this track's volume"),
    ("S_NO_PLAYER", "no player"),
    ("S_KITS_PLAY_SOUNDS_NOT_NOTES_SO_THEY_HAVE_NO_PLAYER", "Kits play sounds, not notes, so they have no player."),
    ("S_PRESS_SELECT_FOR_WEAVE", "Press SELECT for Weave."),
    ("S_LIT_6", "<"),
    ("S_LIT_7", ">"),
    ("S_HOME_TO_EXIT", "HOME to exit"),
    ("S_64_KEEPS_A_BAND_FLAT", "64 keeps a band flat"),
    ("S_NO_WEAVES_YET_SET_ONE_UP_ON_A_TRACK_S_ARP", "No weaves yet. Set one up on a track's ARP."),
    ("S_TAP_A_KEY_TO_WEAVE_AGAIN_TO_STOP", "tap a key to weave, again to stop"),
    ("S_HOLD_A_KEY_TO_WEAVE_ITS_TRACK", "hold a key to weave its track"),
    ("S_LIT_8", "?"),
    ("S_LIT_9", "!"),
    ("S_I", "i"),
    ("S_LIT_10", "-"),
    ("S_SCENE_3", "scene"),
    ("S_AT_T1_END", "at T1 end"),
    ("S_NEXT_BAR", "next bar"),
    ("S_NO_SCENES_IN_THE_SONG_YET", "No scenes in the song yet"),
    ("S_PRESS_A_WHITE_KEY_TO_ADD_SCENE_17_32", "Press a white key to add scene 17-32"),
    ("S_PRESS_A_WHITE_KEY_TO_ADD_SCENE_1_16", "Press a white key to add scene 1-16"),
    ("S_LOOP", "loop"),
    ("S_END", "end"),
    ("S_CO", "CO"),
    ("S_TH", "TH"),
    ("S_HAS_NO_STEPS_TURN_ALGORITHM", "has no steps. Turn ALGORITHM"),
    ("S_SILENT", "SILENT"),
    ("S_LFO_OFF_2", "LFO off"),
    ("S_W", "W"),
    ("S_DRIVE", "drive"),
    ("S_DRIVE_OFF", "drive off"),
    ("S_THE_SHARED_LFO_IS_OFF", "the shared LFO is off"),
    ("S_TURN_KNOB_1_TO_CHOOSE_A_SHAPE", "turn KNOB 1 to choose a shape"),
    ("S_NO_MOD_PATTERN_HERE", "No MOD pattern here"),
    ("S_NO_MOD_PATTERN_IN_THIS_SCENE", "No MOD pattern in this scene"),
    ("S_TURN_KNOB_1_TO_CHOOSE_ONE", "Turn KNOB 1 to choose one"),
    ("S_FOR_THIS_SCENE", "for this scene"),
    ("S_TURN_THE_KNOB_YOU_WANT_TO_MOVE", "Turn the knob you want to move"),
    ("S_PRESS_SEL_TO_ADD_ONE_2", "Press SEL to add one"),
    ("S_OR_LEARN_ONE_FROM_A_KNOB", "or learn one from a knob"),
    ("S_MD", "MD"),
    ("S_HEARD_ON", "heard on"),
    ("S_KEY_TRACKING_ON", "key tracking on"),
    ("S_SOLO_2", "solo"),
    ("S_HZ", " Hz"),
    ("S_LIT_11", " ..."),
    ("S_P", " P"),
    ("S_STEPS", " steps"),
    ("S_STEP_2", "Step "),
    ("S_EXT", "ext"),
    ("S_S", "S"),
    ("S_HP", "HP "),
    ("S_LP", "LP "),
    ("S_KHZ", " kHz"),
    ("S_DB", " dB"),
    ("S_T", "T"),
    ("S_LIT_12", "%"),
    ("S_AUTO", " auto"),
    ("S_ALWAYS", "always"),
    ("S_NOT_FILL", "NOT FILL"),
    ("S_FILL", "FILL"),
    ("S_LAST", "LAST"),
    ("S_TO", "to "),
    ("S_ON_2", "on "),
    ("S_NOT", "not "),
    ("S_1ST_OF", "1st of "),
    ("S_ST", " st"),
    ("S_FX", "fx"),
    ("S_LIT_13", "*"),
    ("S_1", "1/"),
    ("S_AS", " as "),
    ("S_P_2", "P"),
    ("S_STEP_3", "STEP -"),
    ("S_STEP_4", "STEP "),
    ("S_NOTES_2", " notes"),
    ("S_HELD", "held"),
    ("S_LIT_14", ">-"),
    ("S_P_3", ">P"),
    ("S_NEXT_P", ">next P"),
    ("S_WOVEN_2", ">woven "),
    ("S_S_2", ">S"),
    ("S_RECORD_SETTINGS", "record settings"),
    ("S_MOD_NONE", "MOD>none"),
    ("S_MOD_P", "MOD>P"),
    ("S_STEP_5", ">step "),
    ("S_NEXT_S", ">next S"),
    ("S_SONG_SLOTS", "song>slots "),
    ("S_END_2", ">end"),
    ("S_CHANCES", ">Chances"),
    ("S_TRICKS", ">Tricks"),
    ("S_SENDS", ">sends"),
    ("S_ALL_TRACKS", "all tracks"),
    ("S_SCENE_4", "scene "),
    ("S_LIT_15", " > "),
    ("S_IN", " in "),
    ("S_AT_END", " at end"),
    ("S_PRESET_EFFECT", "PRESETS effect"),
    ("S_SEL", "|SEL "),
    ("S_FILTER_2", "filter"),
    ("S_KEYS_PLAY", "|KEYS play"),
    ("S_SEL_YES_HOME_NO", "SEL yes|HOME no"),
    ("S_KNOBS_SET_UP_RECORDING_PLAY_RECORD", "KNOBS set up recording|PLAY record"),
    ("S_KNOBS_RECORD_MOTION_KEYS_NOTES_PLAY_KEEP_RECORDING", "KNOBS record motion|KEYS notes|PLAY keep recording"),
    ("S_LET_GO_TO_CLOSE_THE_HELP", "let go to close the help"),
    ("S_SEL_CONNECT_HOME_BACK", "SEL connect|HOME back"),
    ("S_HOME_BACK", "HOME back"),
    ("S_SEL_OPEN_HOME_BACK", "SEL open|HOME back"),
    ("S_SEL_CHOOSE_LANE_HOME_BACK", "SEL choose lane|HOME back"),
    ("S_GLO_OCT_UNDO", "GLO+OCT- undo"),
    ("S_KEYS_PLAY_SEQ_EDIT_STEPS", "KEYS play|SEQ edit steps"),
    ("S_WHITE_STEPS_PLAY_PLAY_HOLD_A_BUTTON_FOR_HELP", "WHITE steps|PLAY play|hold a button for help"),
    ("S_HOME_DONE", "HOME done"),
    ("S_HOME_KNOBS_LOCK", "KNOBS lock"),
    ("S_HOME_KNOBS_FINE", "KNOBS fine"),
    ("S_HOME_KNOBS_RESET", "KNOBS reset"),
    ("S_HOME_KNOB_2_FINE_LENGTH", "KNOB 2 fine length"),
    ("S_KNOB_2_4_EACH_TRICK_S_CHANCE_SELECT_PAGE_HOME_DONE", "KNOB 2 4 each trick's chance|SELECT page|HOME done"),
    ("S_KNOB_1_3_TRICK_KNOB_2_4_VALUE_SELECT_CHANCE_HOME_DONE", "KNOB 1 3 trick|KNOB 2 4 value|SELECT chance|HOME done"),
    ("S_KNOB_1_3_TRICK_KNOB_2_4_VALUE_SELECT_CHANCE_PLAYER_HOME_DO", "KNOB 1 3 trick|KNOB 2 4 value|SELECT chance, player|HOME done"),
    ("S_KNOBS_LOCK_SELECT_PAGE_HOME_DONE", "KNOBS lock|SELECT page|HOME done"),
    ("S_KNOBS_LOCK_SELECT_PAGE_SEL_KNOB_CLEAR_HOME_DONE", "KNOBS lock|SELECT page|SEL+KNOB clear|HOME done"),
    ("S_KEYS_PLAY_2", "KEYS play"),
    ("S_KNOBS_SET_LOCKS_PAGE_BUTTON_TO_LATCH", "KNOBS set locks|page button to latch"),
    ("S_BLACK_CHOOSE_SOUND_WHITE_SET_ITS_STEPS", "BLACK choose sound|WHITE set its steps"),
    ("S_BLACK_CHOOSE_SOUND_KEYS_PLAY", "BLACK choose sound|KEYS play"),
    ("S_WHITE_MUTE_A_SOUND_LET_GO_WHEN_DONE", "WHITE mute a sound|let go when done"),
    ("S_WHITE_MUTE_A_SOUND_LET_GO_TO_MUTE_THE_KIT", "WHITE mute a sound|let go to mute the kit"),
    ("S_1_16", "1-16"),
    ("S_17_32", "17-32"),
    ("S_WHITE_ADD_SCENE_PLAY_SONG_OCT_1_16_17_32", "WHITE add scene|PLAY song|OCT 1-16, 17-32"),
    ("S_ALGO_CHOOSE_ANOTHER_TRACK", "ALGORITHM choose another track"),
    ("S_KEYS_SET_THE_NOTE", "KEYS set the note"),
    ("S_BLACK_1_10_CHOOSE_TRACKS_WHITE_SET_END", "BLACK 1-10 choose tracks|WHITE set end"),
    ("S_WHITE_TAP_TO_ADD_AGAIN_TO_CLEAR", "WHITE tap to add, again to clear"),
    ("S_KEYS_CHOOSE_NOTES_HOME_DONE", "KEYS choose notes|HOME done"),
    ("S_KEYS_CHOOSE_CHORD_HOME_DONE", "KEYS choose chord|HOME done"),
    ("S_LET_GO_TO_SET_LENGTH_KNOBS_BOTH_STEPS", "let go to set length|KNOBS both steps"),
    ("S_KNOB_1_NUDGE_SELECT_PAGE_WHITE_LENGTH_OCT_MOVE", "KNOB 1 nudge|SELECT page|WHITE length|OCT move"),
    ("S_OCT_MOVE_BLACK_ADD_SOUND_ARP_TRICKS_EDIT_ENV_FX_LFO_LOCK", "OCT move|BLACK add sound|ARP tricks|EDIT ENV FX LFO lock"),
    ("S_WHITE_ADD_STEPS_ARP_TRICKS_EDIT_ENV_FX_LFO_LOCK_SEQ_NOTES", "WHITE add steps|ARP tricks|EDIT ENV FX LFO lock|SEQ notes"),
    ("S_OCT_MOVE_WHITE_LENGTH_ARP_TRICKS_EDIT_ENV_FX_LFO_LOCK_SEQ", "OCT move|WHITE length|ARP tricks|EDIT ENV FX LFO lock|SEQ notes"),
    ("S_KEYS_WRITE_OCT_MOVE_REC_OCT_CLEAR_REC_DONE", "KEYS write|OCT move|REC+OCT clear|REC done"),
    ("S_KEYS_RECORD_REC_STOP", "KEYS record|REC stop"),
    ("S_WHITE_PASTE_SEQ_HOLD_TO_CHOOSE_NOTES", "WHITE paste|SEQ hold to choose notes"),
    ("S_KEYS_CHOOSE_SOUND", "KEYS choose sound"),
    ("S_KEYS_CHOOSE_NOTES_OCT_SHIFT_OCTAVE", "KEYS choose notes|OCT shift octave"),
    ("S_WHITE_STEPS_BLACK_SOUND_OCT_BARS_SEQ_HOLD_TO_CHOOSE_SOUND", "WHITE steps|BLACK sound|OCT bars|SEQ hold to choose sound"),
    ("S_WHITE_STEPS_OCT_BARS_SEQ_HOLD_TO_CHOOSE_NOTES", "WHITE steps|OCT bars|SEQ hold to choose notes"),
    ("S_WHITE_STEPS_BLACK_SOUND_SEQ_HOLD_TO_CHOOSE_SOUND", "WHITE steps|BLACK sound|SEQ hold to choose sound"),
    ("S_WHITE_STEPS_SEQ_HOLD_TO_CHOOSE_NOTES", "WHITE steps|SEQ hold to choose notes"),
    ("S_WHITE_STEPS_HOLD_TO_COPY_SEQ_HOLD_TO_CHOOSE_NOTES", "WHITE steps|hold to copy|SEQ hold to choose notes"),
    ("S_BLACK_MUTE_SEL_BLACK_WET_ONLY_HOME_BLACK_SOLO", "BLACK mute|SEL+BLACK wet only|HOME+BLACK solo"),
    ("S_TURN_ANY_KNOB_TO_LEARN_IT_SEL_LANES", "turn any knob to learn it|SEL lanes"),
    ("S_KNOB_1_CHOOSE_A_MOD_PATTERN", "KNOB 1 choose a MOD pattern"),
    ("S_SEL_ADD_A_LANE_SEL_THEN_TURN_A_KNOB_TO_LEARN", "SEL add a lane|SEL then turn a knob to learn"),
    ("S_KNOB_4_SET_STEP_VALUE_SEL_CLEAR_IT", "KNOB 4 set step value|SEL clear it"),
    ("S_WHITE_ADD_A_VALUE_HOLD_TO_SET_IT_PRESET_SHAPE_OCT_BAR", "WHITE add a value|hold to set it|PRESETS shape|OCT bar"),
    ("S_KEYS_HOLD_TO_THROW_REC_HOLD_TO_RECORD", "KEYS hold to throw|REC hold to record"),
    ("S_BLACK_CHOOSE_TRACK_TO_WEAVE_IN_WHITE_CHOOSE_ITS_PATTERN", "BLACK choose track to weave in|WHITE choose its pattern"),
    ("S_SEL_SET_PUMP_AND_LEVEL_KEYS_PLAY", "SEL pump, level|KEYS play"),
    ("S_BLACK_CHOOSE_TRACKS_WHITE_KIT_SOUND_12_FOR_ALL", "BLACK choose tracks|WHITE kit sound, 12 for all"),
    ("S_OCT_TRACK_OCTAVE_KEYS_PLAY", "OCT track octave|KEYS play"),
    ("S_BLACK_CHOOSE_SOUND", "BLACK choose sound"),
    ("S_BLACK_ROUTE_TRACK", "BLACK route track"),
    ("S_BLACK_CHOOSE_SOURCE", "BLACK choose source"),
    ("S_KEYS_CHORD", "KEYS chord"),
    ("S_WHITE_1_10_WEAVE_A_TRACK_REC_RECORD", "WHITE 1-10 weave a track|REC record"),
    ("S_KEYS_PLAY_3", "KEYS play "),
    ("S_KEY_STRUM_THE_CHORD_KEYS_TOGETHER_SET_CHORD", "KEY strum the chord|KEYS together set chord"),
    ("S_KEYS_HOLD_NOTES_TO_ARPEGGIATE", "KEYS hold notes to arpeggiate"),
    ("S_HOLD_A_STEP_SEQ_FOR_THE_POOL_WHITE_STEPS_ON_OR_OFF", "hold a step + SEQ for the pool|WHITE steps on or off"),
    ("S_PRESET_NEXT_SOUND_EDIT_ALGO_ENGINE", "PRESETS next sound|EDIT+ALGORITHM engine"),
    ("S_PRESET_FILTER_TYPE_KEYS_PLAY", "PRESETS filter type|KEYS play"),
    ("S_KEYS_PLAY_REC_HOLD_TO_RECORD", "KEYS play|REC hold to record"),
    ("S_SELECT_TEMPO_PRESET_SCENE", "SELECT tempo|PRESETS scene"),
    ("S_SELECT_PAGE_ALGO_CHANGE_ENGINE", "SELECT page|ALGORITHM change engine"),
    ("S_ALGO_CHANGE_ENGINE", "ALGORITHM change engine"),
    ("S_ALGO_CHANGE_SEL_TARGETS", "ALGORITHM change|SEL targets"),
    ("S_SELECT_PAGE_ALGO_TRACK_PRESET_SOUND", "SELECT page|ALGORITHM track|PRESETS sound"),
    ("S_SELECT_INSERT_2", "SELECT insert 2"),
    ("S_SELECT_THROWS", "SELECT throws"),
    ("S_SELECT_FILTER", "SELECT filter"),
    ("S_SELECT_MORE_KNOBS", "SELECT more knobs"),
    ("S_SELECT_PAGE", "SELECT page"),
    ("S_ALGO_TRACK", "|ALGORITHM track"),
    ("S_ALGO_TRACK_2", "ALGORITHM track"),
    ("S_ALGO_LANE_TRACK", "|ALGORITHM lane, track"),
    ("S_ALGO_NEXT_LANE_OR_TRACK", "ALGORITHM next lane or track"),
    ("S_PRESET_2", "|PRESETS "),
    ("S_PRESET_3", "PRESETS "),
    ("S_PROJECT_2", "Project "),
    ("S_OPEN", " (open)"),
    ("S_EMPTY_2", " (empty)"),
    ("S_K", "K"),
    ("S_CHOOSE_ONE_AND_PRESS_SEL", "choose one and press SEL"),
    ("S_LOOKING_FOR_DEVICES", "looking for devices..."),
    ("S_NONE_FOUND_TURN_ON_PAIRING", "none found. Turn on pairing"),
    ("S_LOOKING_FOR_MIDI_DEVICES", "looking for MIDI devices..."),
    ("S_NONE_FOUND_YET_IS_IT_ON", "none found yet. Is it on?"),
    ("S_MASTER", "master"),
    ("S_LIT_16", " - "),
    ("S_LIT_17", ")"),
    ("S_ALL_FULL", "all full"),
    ("S_CLEAR", "CLEAR "),
    ("S_L", "L"),
    ("S_R", "R"),
    ("S_BAR_3", "bar "),
    ("S_EMPTY_3", "empty"),
    ("S_NOT_READABLE", "not readable"),
    ("S_BPM", " bpm"),
    ("S_SCENE_5", " scene"),
    ("S_SCENES_3", " scenes"),
    ("S_FROM_S", "from S"),
    ("S_FROM_T", "from T"),
    ("S_FOLLOWS", " FOLLOWS"),
    ("S_FROM", "from "),
    ("S_U", "U"),
    ("S_MS", " ms"),
    ("S_AUDIO_ON", ", audio on"),
    ("S_AUDIO_OFF", ", audio off"),
    ("S_REMOVE", "REMOVE "),
    ("S_OPEN_2", " open"),
    ("S_NOT_SAVED_2", "not saved"),
    ("S_OFF_2", " off"),
    ("S_BEAT", " beat"),
    ("S_BEATS", " beats"),
    ("S_LOOPING_INTO_SLOT", "looping into slot "),
    ("S_LIT_18", "  "),
    ("S_WEAVE_P", "WEAVE P"),
    ("S_MELODIC_2", " (melodic)"),
    ("S_DRUMS_2", " (drums)"),
    ("S_FX_2", "fx: "),
    ("S_PLAY_A_KEY_ON_EDIT_FIRST", "play a key on EDIT first"),
    ("S_CHORD_2", "chord: "),
    ("S_IS_STOPPED_IN_THIS_SCENE_TURN_KNOB_1_TO_CHOOSE", " is stopped in this scene. Turn KNOB 1 to choose."),
    ("S_CHANNEL", "channel "),
    ("S_IS_A_KIT_SO_IT_HAS_NO_NOTES", " is a kit, so it has no notes"),
    ("S_S_NOTES_SET_THE_CHORD", "'s notes set the chord."),
    ("S_DEGREE", "degree "),
    ("S_CHORDS_FROM", "chords from "),
    ("S_VOICES_SOUNDING", "voices sounding "),
    ("S_AMP_ENV_ITS_OWN_LENGTH", ": amp env, its own length"),
    ("S_AMP_ENVELOPE", ": amp envelope"),
    ("S_NO_FILTER_CHOOSE_ONE_ON_FILTER", ": no filter. Choose one on Filter"),
    ("S_TURN_ENV_UP_OR_DOWN_TO_SWEEP", ": turn env up or down to sweep"),
    ("S_TURN_DECAY_DOWN_TO_SWEEP", ": turn decay down to sweep"),
    ("S_OPENS_THE_FILTER", ": opens the filter"),
    ("S_CLOSES_THE_FILTER", ": closes the filter"),
    ("S_NO_FILTER_PRESS_PRESET_TO_ADD_ONE", ": no filter. Press PRESETS to add one"),
    ("S_DRIVEN", ", driven"),
    ("S_ENV_SHIFTS_IT", ", env shifts it"),
    ("S_ITS_ENVELOPE_OPENS_IT", ", its envelope opens it"),
    ("S_ITS_ENVELOPE_CLOSES_IT", ", its envelope closes it"),
    ("S_NO_TARGET_SEL_PICKS_ONE", "no target: SEL picks one"),
    ("S_LOOP_2", ", loop"),
    ("S_FILTER_ENVELOPE", "filter envelope"),
    ("S_AMP_ENVELOPE_2", "amp envelope"),
    ("S_ON_THE_WHOLE_MIX", "on the whole mix"),
    ("S_SEND_I", "send 1"),
    ("S_SEND_II", "send 2"),
    ("S_S_BUS_AFTER_INSERT_1", "'s bus, after insert 1"),
    ("S_S_KEYS", "'s sounds"),
    ("S_S_VOICES", "'s voices"),
    ("S_S_BUS", "'s bus"),
    ("S_SENDS_TO", " sends to"),
    ("S_FREE", ", free"),
    ("S_HELD_2", "held: "),
    ("S_HELD_3", "Held "),
    ("S_SENT_2", "Sent "),
    ("S_LIT_PLUS", " +"),
    ("S_IN_THE_SCALE_ON_ANY_KEY", ", in the scale, on any key"),
    ("S_ON_ANY_KEY", ", on any key"),
    ("S_THE_CONDUCTORS_CHORD", ", the conductor's chord"),
    ("S_POOL_P", "POOL P"),
    ("S_NOTES_3", "notes: "),
    ("S_DUCKS_THE_VOLUME", "ducks the volume"),
    ("S_KITS", "kits: "),
    ("S_MOVES", "moves "),
    ("S_PEAK_2", "%, peak "),
    ("S_LIT_19", " / "),
    ("S_YET", " yet"),
    ("S_LIT_20", " -"),
    ("S_WOVEN_INTO", " woven into "),
    ("S_BY", "by "),
    ("S_A_BAR_OF", "a bar of "),
    ("S_A_STEP_OF", "a step of "),
    ("S_THEN", ", then "),
    ("S_S_PITCH", "'s pitch"),
    ("S_IS_STOPPED_IN_THIS_SCENE", " is stopped in this scene"),
    ("S_PLAYS_WOVEN", " plays woven"),
    ("S_WEAVING_NOW", "weaving now"),
    ("S_PRESS_WEAVE_S_WHITE_KEY", "press WEAVE's white key "),
    ("S_P_4", "+P"),
    ("S_NO_LANES_ON_P", "No lanes on P"),
    ("S_STEP_6", " step, "),
    ("S_STEPS_2", " steps, "),
    ("S_A_SIXTEENTH_EACH", "a sixteenth each"),
    ("S_AN_EIGHTH_EACH", "an eighth each"),
    ("S_A_BEAT_EACH", "a beat each"),
    ("S_A_BAR_EACH", "a bar each"),
    ("S_SIXTEENTHS_EACH", " sixteenths each"),
    ("S_IS_STOPPED_IN_THIS_SCENE_TURN_PRESET_TO_CHOOSE", " is stopped in this scene. Turn PRESETS to choose."),
    ("S_EUCLID_WORKS_ON_T1_TO_T8", "Euclid works on T1 to T8."),
    ("S_OFF_3", "Off"),
    ("S_SPREADS_PULSES_ACROSS_YOUR_PATTERN", "Spreads pulses across your pattern."),
    ("S_TURN_PULSES_TO_ADD_HITS", "Turn PULSES to add hits."),
    ("S_FLASH_ERROR_2", "flash error "),
    ("S_SILENT_2", " SILENT"),
    ("S_LIT_21", "/"),
    ("S_TO_2", " to "),
    ("S_SOUND_3", " sound"),
    ("S_LOCKS_2", " locks"),
    ("S_MOD_P_2", "MOD P"),
    ("S_TIME_SIGNATURE", "time signature"),
    ("S_COND_KEY", "COND key"),
    ("S_SONG_AND_SCENES", "song and scenes"),
    ("S_BARS_INTO_S", " bars into S"),
    ("S_STEP_7", "step "),
    ("S_ON_3", " on"),
    ("S_CLEAR_SCENE", "CLEAR SCENE "),
    ("S_PAT", " PAT"),
    ("S_REPLACE_USER_PRESET", "REPLACE USER PRESET "),
    ("S_KIT_3", "kit "),
    ("S_REPLACE_KIT_K", "REPLACE KIT K"),
    ("S_SLOT_2", "slot "),
    ("S_END_OF_SLOT", "end of slot "),
    ("S_RISER", "riser"),
    ("S_CUT", "cut"),
    ("S_1_BEAT", "1 beat"),
    ("S_2_BEATS", "2 beats"),
    ("S_1_BAR", "1 bar"),
    ("S_REPLACE_PROJECT", "REPLACE PROJECT "),
    ("S_PROJECT_N", "project "),
    ("S_DELETE_PROJECT", "DELETE PROJECT "),
    ("S_DELETE_OPEN_PROJECT", "DELETE OPEN PROJECT "),
    ("S_DELETE_OPEN_UNSAVED_PROJECT", "DELETE OPEN, UNSAVED PROJECT "),
    ("S_NEW_PROJECT_IN_PROJ", "NEW PROJECT "),
    ("S_LANE", "LANE "),
    ("S_LEFT", "left "),
    ("S_RIGHT", "right "),
    ("S_ADD_ONE_BELOW", "add one below"),
    ("S_LOCKS_ONLY", "locks only"),
    ("S_PRESET_TYPE", "PRESETS type|"),
    ("S_PRESET_ON_OFF", "PRESETS on/off|"),
    ("S_PRESET_EFFECT_2", "PRESETS effect|"),
    ("S_PRESET_NEXT_KIT", "PRESETS next kit|"),
    ("S_WHITE_CUE_SCENE_AT_T1_END_BLACK_MUTE_ALGO_TRACK_OCT", "WHITE cue scene at T1 end|BLACK mute|ALGORITHM track|OCT "),
    ("S_WHITE_CUE_SCENE_TAP_TWICE_TO_JUMP_BLACK_MUTE_ALGO_TRACK_OC", "WHITE cue scene, tap twice to jump|BLACK mute|ALGORITHM track|OCT "),
    ("S_LIT_23", " ("),
    ("S_LANE_2", "lane "),
    ("S_IN_2", "in "),
    ("S_ON_ALL_OF", "on all of "),
    ("S_NOTHING_WOVEN_INTO", "Nothing woven into "),
    ("S_S_RHYTHM", "'s rhythm, "),
    ("S_ON_4", "on: "),
    ("S_KIT_4", "KIT "),
    ("S_FORGET", "FORGET "),
    # cold strings left by the first port of LOOM c5c2a3b2: the component tables and the platform's status words
    ("S_PULSE", "pulse"),
    ("S_HOLD", "hold"),
    ("S_RATCHET", "ratchet"),
    ("S_VELOCITY", "velocity"),
    ("S_RAMP_UP", "ramp up"),
    ("S_RAMP_DOWN", "ramp down"),
    ("S_RANDOM", "random"),
    ("S_GLIDE", "glide"),
    ("S_BEND", "bend"),
    ("S_TONALITY", "tonality"),
    ("S_JUMP", "jump"),
    ("S_CYCLE_LOCK", "cycle lock"),
    ("S_CYCLE_TRICK", "cycle trick"),
    ("S_CYCLE_STEP", "cycle step"),
    ("S_FLAM", "flam"),
    ("S_N_2_IN_1_OCT", "2 in 1 oct"),
    ("S_N_3_IN_1_OCT", "3 in 1 oct"),
    ("S_N_4_IN_1_OCT", "4 in 1 oct"),
    ("S_N_5_IN_1_OCT", "5 in 1 oct"),
    ("S_N_6_IN_1_OCT", "6 in 1 oct"),
    ("S_N_2_IN_3_OCT", "2 in 3 oct"),
    ("S_N_3_IN_3_OCT", "3 in 3 oct"),
    ("S_N_4_IN_3_OCT", "4 in 3 oct"),
    ("S_N_5_IN_3_OCT", "5 in 3 oct"),
    ("S_DOWN_UP", "down-up"),
    ("S_UP_DOWN", "up-down"),
    ("S_BUMP_DOWN", "bump down"),
    ("S_BUMP_UP", "bump up"),
    ("S_SPRING_OUT", "spring out"),
    ("S_SPRING_IN", "spring in"),
    ("S_FADE_DOWN", "fade down"),
    ("S_FADE_UP", "fade up"),
    ("S_RANDOM_1", "random 1"),
    ("S_RANDOM_2", "random 2"),
    ("S_IGNORE", "ignore"),
    ("S_ABSOLUTE", "absolute"),
    ("S_RELATIVE", "relative"),
    ("S_PLAY_SELECTED", "play selected"),
    ("S_BACK_IN_TIME", "back in time"),
    ("S_WHERE_IT_LEFT", "where it left"),
    ("S_T1_END", "T1 end"),
    ("S_TRANSPOSE", "transpose"),
    ("S_OCT_UP", "oct up"),
    ("S_N_5TH_UP", "5th up"),
    ("S_N_3RD_UP", "3rd up"),
    ("S_SEMI_UP", "semi up"),
    ("S_SEMI_DOWN", "semi down"),
    ("S_SNAP_33", "snap 33%"),
    ("S_SNAP_66", "snap 66%"),
    ("S_SNAP_100", "snap 100%"),
    ("S_FORWARD", "forward"),
    ("S_BACK", "back"),
    ("S_FWD_OR_BACK", "fwd or back"),
    ("S_STAY", "stay"),
    ("S_ALIGN", "align"),
    ("S_USB_MIDI_HOST", "USB MIDI HOST"),
    ("S_USE_A_POWERED_HUB", "use a powered hub"),
    ("S_USB", "USB"),
    ("S_TO_A_COMPUTER", "to a computer"),
    ("S_USB_MIDI", "USB MIDI"),
    ("S_CONNECTED", "connected"),
    ("S_NO_USB_MIDI", "NO USB MIDI"),
    ("S_ON_THAT_DEVICE", "on that device"),
    ("S_NOT_SUPPORTED", "NOT SUPPORTED"),
    ("S_A_LOW_SPEED_DEVICE", "a low-speed device"),
    ("S_LOST", "lost"),
    ("S_CONNECTING", "connecting"),
    ("S_CHOOSE", "choose"),
    ("S_KNOBS_SET_UP_RECORDING_KEYS_RECORD_PLAY_KEEP_RECORDING", "KNOBS set up recording|KEYS record|PLAY keep recording"),
    ("S_SEL_LOAD_REC_DELETE_HOME_BACK", "SEL load|REC delete|HOME back"),
    ("S_SEL_CONFIRM_HOME_BACK", "SEL confirm|HOME back"),
    ("S_ALGO_SET_SEL_CONFIRM_HOME_BACK", "ALGORITHM set|SEL confirm|HOME back"),
    ("S_ALGO_CHANGE_HOME_BACK", "ALGORITHM change|HOME back"),
    ("S_SEL_SWITCH_HOME_BACK", "SEL switch|HOME back"),
    ("S_SELECT_TEMPO_KNOB_2_FINE_LENGTH", "SELECT tempo|KNOB 2 fine length"),
    ("S_SELECT_TEMPO_WHITE_TAPS_TEMPO", "SELECT tempo|WHITE taps tempo"),
    ("S_TOP_KEY_BOTH", "|TOP KEY both"),
    ("S_TOP_KEY_BOTH_2", "TOP KEY both"),
    ("S_NO_PATTERN_3", "No pattern. "),
    ("S_OFF_TURN_PULSES_TO_ADD_HITS", "off. Turn PULSES to add hits."),
    ("S_NO_MOD_PATTERN_IN_THIS_SCENE_KNOB_1_PICKS_ONE", "no MOD pattern in this scene, knob 1 picks one"),
    ("S_NO_LANES", "no lanes"),
    ("S_SOLO_3", "solo: "),
    ("S_MUTED_AT_THE_MIXER", "muted at the mixer: "),
    ("S_WET_ONLY_2", "wet only: "),
    ("S_LIST_2", " list. "),
    ("S_UP_TO_6_NOTES_AT_ONCE", "up to 6 notes at once"),
    ("S_ONE_VOICE_EACH_NOTE_RESTARTS", "one voice, each note restarts"),
    ("S_ONE_VOICE_HELD_KEYS_GLIDE", "one voice, held keys glide"),
    ("S_ONE_VOICE_EACH_NOTE_FROM_SILENCE", "one voice, each note from silence"),
    ("S_HELD_CHORDS_GLIDE_TO_THE_NEXT", "held chords glide to the next"),
    ("S_THE_SOUNDS_OWN_LEVEL_BEFORE_MIXS", "the sound's own level, before Mix's"),
    ("S_EACH_NOTE_THE_ATTACK_THEN_THE_DECAY", "each note: the attack, then the decay"),
    ("S_SCAN_ENV_AT_0_THE_SCAN_AS_THE_KNOB_SETS_IT", "scan env at 0: the scan as the knob sets it"),
    ("S_KEYS_PLAY_NORMALLY", "keys play normally"),
    ("S_EACH_KEY_ADDS_ITS_CHORDS_NOTES", "each key adds its chord's notes"),
    ("S_HELD_NOTES_PLAY_ONE_AFTER_ANOTHER", "held notes play one after another"),
    ("S_ONE_KEY_STRUMS_THE_CHORD_SEVERAL_SET_IT", "one key strums the chord, several set it"),
    ("S_PLAYS_NOTES_FROM_THE_POOL_AT_RANDOM", "plays notes from the pool at random"),
    ("S_EACH_NOTE_HOLDS_UNTIL_THE_NEXT", "each note holds until the next"),
    ("S_TWO_OCTAVES_DOWN_SUB", "two octaves down (sub)"),
    ("S_AN_OCTAVE_DOWN_BASS", "an octave down (bass)"),
    ("S_AS_PLAYED", "as played"),
    ("S_AN_OCTAVE_UP", "an octave up"),
    ("S_TWO_OCTAVES_UP", "two octaves up"),
    ("S_NOT_PLAYING_NO_DRUM_UNIT", "not playing: no drum unit"),
    ("S_NOT_PLAYING_NO_MEMORY", "not playing: no memory"),
    ("S_A_KITS_PATTERN", "a kit's pattern"),
    ("S_ON_A_KIT", "on a kit"),
    ("S_ON_THIS_TRACK", "on this track"),
    ("S_A_KITS_STEPS", "a kit's steps"),
    ("S_TURN_KNOB_1_FOR_A_PATTERN", "turn KNOB 1 for a pattern"),
    ("S_LOSE_UNSAVED_CHANGES", "LOSE UNSAVED CHANGES?"),
    ("S_CLEAR_THE_SONG", "CLEAR THE SONG?"),
    ("S_NEW_PROJECT_2", "NEW PROJECT?"),
    ("S_NEW_SOUNDS_ON_T2_TO_T8", "NEW SOUNDS ON T2 TO T8?"),
    ("S_AUDIO_TO", "AUDIO TO"),
    ("S_USB_IS_A_HOST", "USB is a host"),
    ("S_BLUETOOTH_HAS_IT", "Bluetooth has it"),
    ("S_AUDITION", "AUDITION"),
    ("S_FAILED", "failed"),
    ("S_FROM_USB", "from USB"),
    ("S_TURN_A_KNOB", "turn a knob"),
    ("S_FROM_A_KNOB", "from a knob"),
    ("S_NOTES_AND_LOCKS", "notes and locks"),
    ("S_FOLLOWS_VOLUME", "follows volume"),
    ("S_FULL_LEVEL", "full level"),
    ("S_STEREO", "stereo"),
    ("S_WHEN_STOPPED", "when stopped"),
    ("S_HOST", "host"),
    ("S_STANDARD", "standard"),
    ("S_PRESS_SEL_TO_DISCONNECT", "Press SEL to disconnect"),
    ("S_CONNECTING_2", "connecting..."),
    ("S_OPEN_3", "open, "),
    ("S_KNOB_1_CC", "KNOB 1 CC"),
    ("S_KNOB_2_CC", "KNOB 2 CC"),
    ("S_KNOB_3_CC", "KNOB 3 CC"),
    ("S_KNOB_4_CC", "KNOB 4 CC"),
    ("S_KNOB_5_CC", "KNOB 5 CC"),
    ("S_KNOB_6_CC", "KNOB 6 CC"),
    ("S_KNOB_7_CC", "KNOB 7 CC"),
    ("S_KNOB_8_CC", "KNOB 8 CC"),
    ("S_AUDIO_LOAD_2", "audio load"),
    ("S_VOICES", "voices"),
    ("S_SECOND_CORE", "second core"),
    ("S_GUARD_TRIPS", "guard trips"),
    ("S_DROPOUTS_2", "dropouts"),
    ("S_FLASH_READ", "flash read"),
    ("S_UNDO_REDO", "undo / redo"),
    ("S_THE_SCAN_HOLDS", "the scan holds"),
    ("S_THE_SCAN_FALLS_AND_COMES_BACK", "the scan falls and comes back"),
    ("S_THE_SCAN_RISES_AND_COMES_BACK", "the scan rises and comes back"),
]

# The pool's letters are one case (stored as the capitals' codes, 65..90; '|' and '~' 32 less too), so "Project", "PROJECT"
# and "project" are one word to it. Before a letter: CAP, a capital; WORD, capitals up to the next character that is no
# letter. A text all in capitals has neither: it is stored as the same text in lowercase, and its place is BPE_UP further,
# past the pool's end. So "LOW CUT" and "low cut" are one text, and the place says which
CAP, WORD = 95, 96
OFTEN = 40                                          # the strings the code says most: first, a place of 2 bytes to load


def all_caps(s):
    return s == s.upper() and s != s.lower()


def cased(s, caps=False):
    """the text s as the pool has it (caps: read in capitals, its place BPE_UP further), with its 0"""
    if any(not 32 <= ord(c) < 127 or c in "[\\]_`{}" for c in s):
        fail(f"not a character the pool has: {s!r}")
    out = []
    for m in re.finditer(r"[A-Z]+(?![A-Za-z])|.", s):
        run = m[0]
        if caps or not run.isupper():
            out += [ord(c) - 32 if c.islower() or c in "|~" else ord(c) for c in run]
            if run == "^":
                out.insert(-1, CAP)
        else:
            out += [CAP if len(run) == 1 else WORD, *run.encode()]
    return bytes(out + [0])


def uncased(b, caps):
    """a text as the pool has it back to what it says, as bpe_next does"""
    out, up = "", 4 * caps
    for c in b[:-1]:
        if c >= CAP:
            up |= c - CAP + 1
            continue
        letter = 65 <= c <= 90
        out += chr(c | 32 if c >= 65 and not up & (7 if letter else 1) else c)
        up &= 6 if letter else 4
    return out


class Pool:
    """the texts packed. runs: tuples of texts, each tuple's in a row; strings: single ones; uses: how often the code says
    each. .run(texts), .string(s): the place"""

    def __init__(self, runs, strings, uses):
        ones = [((s,), all_caps(s)) for s in strings]
        many = [(e, all_caps("".join(e))) for e in runs]
        caps_runs = [e for e in many if e[1]]
        parts = [[e for e in many if not e[1]], [e for e in ones if not e[1]], caps_runs + [e for e in ones if e[1]]]

        def single(x):
            return x[0] == 1 or x[0] == 2 and x[1] >= len(caps_runs)
        texts = {(p, i, j): (cased(s, e[1]), e[1])
                 for p, es in enumerate(parts) for i, e in enumerate(es) for j, s in enumerate(e[0])}

        # A string that another text ends in, from its start or past a character that is no letter or digit, is that
        # text's end. The longest first
        ends, cuts, same = {}, collections.defaultdict(set), {}
        often = {x: uses[parts[1][x[1]][0][0]] - 1 for x in texts if x[0] == 1}
        often = sorted((x for x, n in often.items() if n > 0), key=lambda x: (-often[x] / len(texts[x][0]), x))[:OFTEN]
        raised = {x for x in texts if texts[x][1]}
        for x in sorted(texts, key=lambda x: (single(x), -len(texts[x][0]), x)):
            t, caps = texts[x]
            to = single(x) and x not in often and ends.get((t, caps))
            if to:
                same[x] = to
                if caps:
                    raised.add(to[0])
                cuts[to[0]].add(to[1])
                continue
            for i in range(len(t) - 1):
                if not i or not textpack.past(t[i - 1:i]):
                    for c in (False, True)[:1 + (x[0] > 0 and x not in often)]:
                        ends.setdefault((t[i:], c), (x, i))
        # What is read in capitals too (raised) is last of the strings: BPE_UP past a low place is still in the pool
        order = often + sorted(set(texts) - {*often, *same}, key=lambda x: (x[0], x[0] == 1 and x in raised, x))
        split = [(x, i, texts[x][0][i:n]) for x in order
                 for at in [sorted({0} | cuts[x])] for i, n in zip(at, [*at[1:], None])]
        self.pack = pack = textpack.Pack([t for _, _, t in split])

        digits, place = [0], {}                       # (place 0 is no text's)
        for (x, i, _), d in zip(split, pack.digits):
            place[x, i] = len(digits)
            digits += d
        self.end = end = len(digits)
        digits += [0] * (-len(digits) % 4)
        self.own = len(digits)                        # where the longer pieces are
        digits += pack.own
        digits += [0] * (-len(digits) % 4)
        self.data = bytes(digits[i] << 6 | digits[i + 1] << 4 | digits[i + 2] << 2 | digits[i + 3]
                          for i in range(0, len(digits), 4))
        self.up = up = TOP - end
        if len(digits) >= TOP:
            fail("the pool is past what 16 bits can say")

        self.place = {}
        for p, es in enumerate(parts):
            for i, e in enumerate(es):
                caps = e[1]
                n = place[same.get((p, i, 0), ((p, i, 0), 0))]
                if caps and n + up < end:
                    fail("too many texts for a second place each")
                self.place[single((p, i)), e[0]] = n + up * caps
                n += up * caps
                for s in e[0]:                        # read back as bpe_next does
                    raise_ = n >= end
                    b, n = pack.read(self.data, n - up * raise_, self.own)
                    if uncased(b, raise_) != s:
                        fail(f"{s!r} reads back as {b!r}")
                    n += up * raise_

    def run(self, texts):
        return self.place[False, texts]

    def string(self, s):
        return self.place[True, (s,)]


TOP = 0xFF00                                        # past every place (app/pages/state.c BPE_NULL, BPE_PTR)


def card_texts(card):
    return tuple(s or "" for s in card[2:])


def signed(n):
    """a place as signed 16 bits, as the CPU loads those in one short instruction"""
    return n - (n >> 15 << 16)


C_TEXT = r'"(?:[^"\\]|\\.)*"'
# The names whose id does not say them with a '_' for each space
SPELT = {"NONE": "-", "BLANK": "", "b_w": "b/w", "bits_rate": "bits/rate"}
GENERATED = ("instr_sets.h", "kits.h", "bands.h")       # the headers with names that are made before this one


def spelt(name):
    """an id's text"""
    return SPELT.get(name, name.replace("_", " "))


def names_of(gen):
    """what app/ and the generated headers write as names.h has it: {table: its texts}, {id: its text}, and how often the
    code says each S_ string and each T(id)"""
    tables, ids, said = {}, dict(SPELT), collections.Counter()
    app = ROOT / "app"
    files = [p for p in sorted(app.rglob("*.[ch]")) if p != app / "names.h"]
    for p in files + [gen / g for g in GENERATED if (gen / g).exists()]:
        src = re.sub(rf"({C_TEXT})|/\*.*?\*/|//[^\n]*", lambda m: m[1] or " ", p.read_text(), flags=re.S)
        for m in re.finditer(r"\bNAMES(?:_H)?\((\w+),[^,\"]*,", src):
            t = re.compile(rf"(?:\s|,|{C_TEXT})*\)").match(src, m.end())
            if not t:
                fail(f"{p.name}: {m[1]} has more in it than plain texts")
            if m[1] in tables:
                fail(f"{p.name}: two tables named {m[1]}")
            tables[m[1]] = tuple(ast.literal_eval(x) for x in re.findall(C_TEXT, t[0]))
        for x in re.findall(r"\b(?:NM|T)\((\w+)\)", src):
            ids.setdefault(x, spelt(x))
        if p.name not in ("host.c", "dump.c"):
            said.update(re.findall(r"\bS_\w+", src))
            said.update(re.findall(r"\bT\(\w+\)", src))
    of = {**dict(STRINGS), **{f"T({x})": t for x, t in ids.items()}}
    uses = collections.Counter()
    for x, n in said.items():
        if x in of:
            uses[of[x]] += n
    return tables, ids, uses


def header(cards, tables, ids, uses):
    """cards.h, and names_at.h: where each table of names and each name starts"""
    strings = list(dict.fromkeys([*ACTIONS, *ABOUT, *(s for _, s in STRINGS), *ids.values()]))
    of_cards = list(dict.fromkeys(card_texts(c) for c in cards))     # (two buttons' one card: its text once)
    pool = Pool(list(dict.fromkeys([*of_cards, *tables.values()])), strings, uses)
    pack = pool.pack

    def rows_of(data):
        return ["    " + ", ".join(map(str, data[i:i + 24])) + "," for i in range(0, len(data), 24)]

    lines = [
        "/* SPDX-License-Identifier: MPL-2.0 */",
        "/* generated by tools/gen_cards.py: help cards and cold UI/speech strings, packed (tools/textpack.py) */",
        "#ifndef LOOM_BPE_H",
        "#define LOOM_BPE_H",
        f"#define CARD_BUF_MAX {max(sum(len(s) + 1 for s in e) for e in of_cards) + 1}",
        f"#define BPE_STR_MAX (TXT_MAX - 1)",
        f"#define BPE_STK_MAX {pack.stack}",
        f"#define BPE_CAP {CAP}u   /* the next letter a capital; {WORD}: the letters up to the next other character */",
        f"#define BPE_END {pool.end}u   /* a place from here on: the text BPE_UP before it, in capitals */",
        f"#define BPE_UP {pool.up}u",
        f"#define BPE_OWN {pool.own}u   /* where the longer pieces are: past the texts */",
        "/* how many pieces have a code of 1, 2 ... digits: at a start or past a space; past a letter or a digit; past a",
        " * longer piece that ends in one */",
        f"static const uint16_t BPE_COUNT[3][{max(map(len, pack.count))}] = {{",
        *("    {" + ", ".join(map(str, c)) + "}," for c in pack.count),
        "};",
        f"/* the {pack.pieces} pieces by the digits of their first code: where each length's are written, and its runs below */",
        f"static const uint16_t BPE_PLACE[] = {{{', '.join(str(g[1]) for g in pack.groups)}}};",
        f"static const uint8_t BPE_RUNS[] = {{{', '.join(str(g[2]) for g in pack.groups)}}};",
        "/* a length's runs: how many characters, those; how many digits the shortest longer piece is written in, how many are",
        " * in as many, in one more ... */",
        "static const uint8_t BPE_RUN[] = {", *rows_of(pack.runs), "};",
        "/* the pieces in the second code's order, then the third's: numbers of 10 bits */",
        f"#define BPE_THIRD {sum(pack.count[1])}u",
        "static const uint8_t BPE_NUM[] = {", *rows_of(pack.packed_numbers()), "};",
        "static const uint8_t BPE_TEXT[] = {", *rows_of(pool.data), "    0, 0,   /* (bpe_next reads three bytes at a time) */",
        "};",
    ]
    for name, table in ("ACTION_NAME_OFF", ACTIONS), ("ABOUT_OFF", ABOUT):
        lines.append(f"static const name_t {name}[] = {{")
        lines += ["    " + ", ".join(f"{signed(pool.string(s))}" for s in table[i:i + 10]) + "," for i in range(0, len(table), 10)]
        lines.append("};")
    for sym, s in STRINGS:
        lines += [f"#define N_{sym} ((name_t){signed(pool.string(s))})", f"#define {sym} TXT(N_{sym})"]
    at = ["/* SPDX-License-Identifier: MPL-2.0 */",
          "/* generated by tools/gen_cards.py: where each table of names and each name (app/names.h) starts in cards.h's pool */",
          f"#define TXT_MAX {max(len(s) for s in [*strings, *(s for t in tables.values() for s in t), 'cc 000']) + 1}",
          f"#define NAMES_MANY {max(map(len, tables.values()), default=1)}"]
    for t, texts in tables.items():
        at += [f"#define {t} ((names_t){signed(pool.run(texts))})", f"#define {t}_COUNT {len(texts)}"]
    at += [f"#define NM_{x} ((name_t){signed(pool.string(s))})" for x, s in ids.items()]
    lines += [
        "#endif /* LOOM_BPE_H */",
        "#ifdef LOOM_CARDS_TABLE",
        f"_Static_assert(NPAGES <= {CARD_PG} && NB <= 32, \"a card's row in 8 bytes\");",
        f"static const struct {{ uint64_t pages : {CARD_PG}, off : {CARD_OFF}, btn : 5; }} CARD[] = {{",
    ]
    for card in cards:
        btn, pages, t, _, _ = card
        off = pool.run(card_texts(card))
        if off >> CARD_OFF:
            fail(f"a card's place past {CARD_OFF} bits: {t!r}")
        lines.append(f"    {{({pages}) & (1ull << {CARD_PG}) - 1u, {off}u, {btn}}}, /* {t} */")
    lines += [
        "};",
        "_Static_assert(sizeof CARD[0] == 8, \"a card's row in 8 bytes\");",
        "#if defined(PLAT_HOST) && !defined(PLAT_WEB)",
        "static const char *const CARD_PLAIN[][3] = {",
    ]

    def clit(x):
        return "0" if x is None else '"' + x.replace("\\", "\\\\").replace('"', '\\"') + '"'
    lines += [f"    {{{clit(t)}, {clit(l1)}, {clit(l2)}}}," for _b, _p, t, l1, l2 in cards]
    lines += ["};", "/* every string and its place, for the simulator's check (pages/cards.c texts_audit) */",
              "static const struct { int16_t at; const char *s; } TEXT_PLAIN[] = {"]
    lines += [f"    {{{signed(pool.string(s))}, {clit(s)}}}," for s in strings]
    lines += ["};", "/* and every name of a table */",
              "static const struct { int16_t of; uint8_t i, n; const char *s; } NAMES_PLAIN[] = {"]
    lines += [f"    {{{signed(pool.run(t))}, {i}, {len(t)}, {clit(s)}}}," for t in dict.fromkeys(tables.values())
              for i, s in enumerate(t)]
    lines += ["};", "#endif", "#endif /* LOOM_CARDS_TABLE */"]
    raw = sum(len(s) + 1 for s in strings) + sum(len(s) + 1 for e in [*of_cards, *set(tables.values())] for s in e)
    print(f"cards {len(cards)} + strings {len(strings)} + tables {len(tables)}: their text {raw} B packed to {len(pool.data)} B + "
          f"{len(pack.runs) + len(pack.packed_numbers()) + 6 * max(map(len, pack.count)) + 3 * len(pack.groups)} B of tables")
    return "\n".join(lines) + "\n", "\n".join(at) + "\n"


def main(argv):
    if len(argv) != 2:
        sys.exit(__doc__)
    out = Path(argv[1])
    outs = out, out.parent / "names_at.h"
    what = rows(csrc.unit(ROOT / "app/pages/pages.c")), *names_of(out.parent)
    of = hashlib.sha1(repr((what[0], what[1], what[2], sorted(what[3].items()))).encode() +
                      b"".join(Path(x).read_bytes() for x in (__file__, textpack.__file__)))
    last = f"/* packed from {of.hexdigest()} */\n"
    if all(p.exists() and p.read_text().endswith(last) for p in outs):
        return
    for p, text in zip(outs, header(*what)):
        gen_out.write(p, text + last)


if __name__ == "__main__":
    main(sys.argv)
