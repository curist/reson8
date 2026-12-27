#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The help cards and the cold UI / screen-reader strings packed (upstream LOOM c5c2a3b2's unified pool, adapted).

The cards stay written in app/pages/cards.c, between `#if 0 /* CARD rows` and its `#endif`; the cold strings live in ACTIONS,
ABOUT and STRINGS below. The pool is 128-token byte-pair coding plus 2/3-byte LZ back-references and suffix sharing,
one uint16_t offset a string, decoded on demand by bpe_next in pages.c (zero static RAM). Every chunk is decoded back
here before the header is written.

  tools/gen_cards.py OUT.h        (the build: app/fm1.toml gen; reads app/pages/ beside this script's repository)
"""
import ast
import collections
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import csrc  # noqa: E402
import gen_out  # noqa: E402

BEGIN, END = "#if 0 /* CARD rows", "#endif /* CARD rows */"
NTOK = 128                                          # tokens 128..255
CARD_PG = 45                                        # a card's pages, a bit each: with its offset and button, 8 bytes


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
    "DELETE SLOT", "CLEAR SONG", "PLAY SONG", "PROJ 1", "PROJ 2", "PROJ 3", "PROJ 4", "PROJ 5", "PROJ 6", "PROJ 7",
    "PROJ 8", "NEW PROJECT", "USB AUDIO", "CLEAR SCENE", "ALL NOTES OFF", "EFFECT", "REMOVE", "COUNT-IN",
    "PLAY MODE", "FILTER TYPE", "HIGH-PASS", "LOW-PASS", "SEND TO FX II", "KEEP AS PATTERN", "THEME", "PUMP SOURCE",
    "RELEASE", "ACCENT", "MASTER LEVEL", "SWITCH SCENES AT", "SAVE TO", "AUTOSAVE", "RANDOMIZE T2 TO T8", "MIDI OUT",
    "LOOP THROWS", "COPY BAR", "COPY STEP", "PASTE BAR", "PASTE STEP", "PASTE LOCKS ONLY", "DOUBLE PATTERN",
    "CLEAR LOCKS", "CC OUT", "PROGRAM CHANGE OUT", "KIT", "SAVE KIT", "KNOB CC", "USB PORT", "BT MIDI",
    "AUDIO DEVICE", "MIDI DEVICE", "DEVICE", "LOOK AGAIN", "FORGET", "DISCONNECT", "CLEAR", "ROTATE", "PASTE",
    "COPY TO EMPTY", "CLEAR BAR", "COPY SOUND", "PASTE SOUND", "COPY KIT", "PASTE KIT", "COPY SCENE", "PASTE SCENE",
    "DUPLICATE SLOT", "KIT FILTER", "SHIFT NOTES", "LARGE TYPE", "CC IN", "OTHER CHANNELS", "SHOW MODULATION",
    "LANE", "REMOVE LANE", "CLEAR LANE", "TRACK", "PAGE", "KNOB", "ADD LANE", "LEARN", "SHAPE", "TARGET TRACK",
    "TARGET PAGE", "TARGET KNOB", "LEARN TARGET", "FX I", "FX II", "EXTRA 1", "EXTRA 2", "EXTRA 3", "EXTRA 4",
    "MIDI CHANNEL", "LOOP LEAD-IN", "RISER", "RISER TAIL", "TARGET", "SUSTAIN", "LOOP", "TARGET", "SUSTAIN", "LOOP",
    "DELETE BAR", "CLEAR STEP", "CLEAR SOUND", "TIME SIGNATURE", "FIRST NOTE", "AUDITION", "SYNC",
    "CONTENT LED", "RANDOMIZE PRESET", "KEEP",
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
    ("S_OCTAVE_2", "octave"),
    ("S_NO_KIT_FILTER_PRESS_PRESET_TO_ADD_ONE", "No kit filter. Press PRESET to add one"),
    ("S_KIT_FILTER_LOW_CUT_COMPRESSION_DRIVE_HI_CUT", "kit filter: low cut, compression, drive, hi cut"),
    ("S_FX_I", "FX I"),
    ("S_FX_II", "FX II"),
    ("S_SET_UP_FX_I_AND_FX_II_ON_GLO", "Set up FX I and FX II on GLO"),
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
    ("S_PRESET_EFFECT", "PRESET effect"),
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
    ("S_ALGO_CHOOSE_ANOTHER_TRACK", "ALGO choose another track"),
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
    ("S_WHITE_ADD_A_VALUE_HOLD_TO_SET_IT_PRESET_SHAPE_OCT_BAR", "WHITE add a value|hold to set it|PRESET shape|OCT bar"),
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
    ("S_PRESET_NEXT_SOUND_EDIT_ALGO_ENGINE", "PRESET next sound|EDIT+ALGO engine"),
    ("S_PRESET_FILTER_TYPE_KEYS_PLAY", "PRESET filter type|KEYS play"),
    ("S_KEYS_PLAY_REC_HOLD_TO_RECORD", "KEYS play|REC hold to record"),
    ("S_SELECT_TEMPO_PRESET_SCENE", "SELECT tempo|PRESET scene"),
    ("S_SELECT_PAGE_ALGO_CHANGE_ENGINE", "SELECT page|ALGO change engine"),
    ("S_ALGO_CHANGE_ENGINE", "ALGO change engine"),
    ("S_ALGO_CHANGE_SEL_TARGETS", "ALGO change|SEL targets"),
    ("S_SELECT_PAGE_ALGO_TRACK_PRESET_SOUND", "SELECT page|ALGO track|PRESET sound"),
    ("S_SELECT_INSERT_2", "SELECT insert 2"),
    ("S_SELECT_THROWS", "SELECT throws"),
    ("S_SELECT_FILTER", "SELECT filter"),
    ("S_SELECT_MORE_KNOBS", "SELECT more knobs"),
    ("S_SELECT_PAGE", "SELECT page"),
    ("S_ALGO_TRACK", "|ALGO track"),
    ("S_ALGO_TRACK_2", "ALGO track"),
    ("S_ALGO_LANE_TRACK", "|ALGO lane, track"),
    ("S_ALGO_NEXT_LANE_OR_TRACK", "ALGO next lane or track"),
    ("S_PRESET_2", "|PRESET "),
    ("S_PRESET_3", "PRESET "),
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
    ("S_NO_FILTER_PRESS_PRESET_TO_ADD_ONE", ": no filter. Press PRESET to add one"),
    ("S_DRIVEN", ", driven"),
    ("S_ENV_SHIFTS_IT", ", env shifts it"),
    ("S_ITS_ENVELOPE_OPENS_IT", ", its envelope opens it"),
    ("S_ITS_ENVELOPE_CLOSES_IT", ", its envelope closes it"),
    ("S_NO_TARGET_SEL_PICKS_ONE", "no target: SEL picks one"),
    ("S_LOOP_2", ", loop"),
    ("S_FILTER_ENVELOPE", "filter envelope"),
    ("S_AMP_ENVELOPE_2", "amp envelope"),
    ("S_ON_THE_WHOLE_MIX", "on the whole mix"),
    ("S_SEND_I", "send I"),
    ("S_SEND_II", "send II"),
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
    ("S_IS_STOPPED_IN_THIS_SCENE_TURN_PRESET_TO_CHOOSE", " is stopped in this scene. Turn PRESET to choose."),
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
    ("S_REPLACE_PROJECT", "REPLACE PROJECT "),
    ("S_PROJECT_N", "project "),
    ("S_DELETE_PROJECT", "DELETE PROJECT "),
    ("S_DELETE_OPEN_PROJECT", "DELETE OPEN PROJECT "),
    ("S_DELETE_OPEN_UNSAVED_PROJECT", "DELETE OPEN, UNSAVED PROJECT "),
    ("S_NEW_PROJECT_IN_PROJ", "NEW PROJECT IN PROJ "),
    ("S_LANE", "LANE "),
    ("S_LEFT", "left "),
    ("S_RIGHT", "right "),
    ("S_ADD_ONE_BELOW", "add one below"),
    ("S_LOCKS_ONLY", "locks only"),
    ("S_PRESET_TYPE", "PRESET type|"),
    ("S_PRESET_ON_OFF", "PRESET on/off|"),
    ("S_PRESET_EFFECT_2", "PRESET effect|"),
    ("S_PRESET_NEXT_KIT", "PRESET next kit|"),
    ("S_WHITE_CUE_SCENE_AT_T1_END_BLACK_MUTE_ALGO_TRACK_OCT", "WHITE cue scene at T1 end|BLACK mute|ALGO track|OCT "),
    ("S_WHITE_CUE_SCENE_TAP_TWICE_TO_JUMP_BLACK_MUTE_ALGO_TRACK_OC", "WHITE cue scene, tap twice to jump|BLACK mute|ALGO track|OCT "),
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
    ("S_ALGO_SET_SEL_CONFIRM_HOME_BACK", "ALGO set|SEL confirm|HOME back"),
    ("S_ALGO_CHANGE_SEL_BACK", "ALGO change|SEL back"),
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
    ("S_WHEN_STOPPED", "when stopped"),
    ("S_HOST", "host"),
    ("S_STANDARD", "standard"),
    ("S_PRESS_SEL_TO_DISCONNECT", "Press SEL to disconnect"),
    ("S_CONNECTING_2", "connecting..."),
    ("S_PROJ_1_OPEN", "PROJ 1 (OPEN)"),
    ("S_PROJ_2_OPEN", "PROJ 2 (OPEN)"),
    ("S_PROJ_3_OPEN", "PROJ 3 (OPEN)"),
    ("S_PROJ_4_OPEN", "PROJ 4 (OPEN)"),
    ("S_PROJ_5_OPEN", "PROJ 5 (OPEN)"),
    ("S_PROJ_6_OPEN", "PROJ 6 (OPEN)"),
    ("S_PROJ_7_OPEN", "PROJ 7 (OPEN)"),
    ("S_PROJ_8_OPEN", "PROJ 8 (OPEN)"),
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

# strings the generator emits tables for in a fixed order (may repeat; deduped below)

def train_bpe(raw_chunks):
    """Train 128-token BPE (codes 128..255) over printable 7-bit ASCII chunks, never crossing NUL."""
    seqs = []
    for ch in raw_chunks:
        for b in ch:
            if not (b == 0 or 32 <= b < 127):
                fail(f"BPE text must be printable 7-bit ASCII, got {b}")
        seqs.append(list(ch))
    pairs = []
    for tok in range(128, 256):
        cnt = collections.Counter()
        for s in seqs:
            for i in range(len(s) - 1):
                a, b = s[i], s[i + 1]
                if a != 0 and b != 0:
                    cnt[(a, b)] += 1
        if not cnt:
            break
        best_p, best_n = cnt.most_common(1)[0]
        if best_n <= 3:
            break
        pairs.append(best_p)
        a, b = best_p
        for s in seqs:
            nb, i, L = [], 0, len(s)
            while i < L:
                if i + 1 < L and s[i] == a and s[i + 1] == b:
                    nb.append(tok)
                    i += 2
                else:
                    nb.append(s[i])
                    i += 1
            s[:] = nb
    depth = {b: 0 for b in range(32, 127)}
    depth[0] = 0
    for idx, (a, b) in enumerate(pairs):
        depth[128 + idx] = 1 + max(depth.get(a, 0), depth.get(b, 0))
    return pairs, seqs, (max(depth.values()) if pairs else 0)


def lz_encode(bpe_seqs):
    """Encode strings into out[] with optimal-DP non-recursive LZ2/LZ3 and suffix sharing (upstream c5c2a3b2)."""
    out, is_plain = [], []
    suffix_map = {}
    offs = []

    def register_suffixes(start_idx):
        end_idx = len(out) - 1
        p = end_idx - 1
        tail = []
        while p >= start_idx and is_plain[p]:
            tail.append(out[p])
            key = tuple(reversed(tail))
            if key not in suffix_map:
                suffix_map[key] = p
            p -= 1

    for seq in bpe_seqs:
        if seq.count(0) == 1 and seq[-1] == 0:
            key = tuple(seq[:-1])
            if key and key in suffix_map:
                offs.append(suffix_map[key])
                continue
        start_pos = len(out)
        offs.append(start_pos)
        parts, cur_p = [], []
        for b in seq:
            if b == 0:
                parts.append(cur_p)
                cur_p = []
            else:
                cur_p.append(b)
        for part in parts:
            L = len(part)
            if L == 0:
                out.append(0)
                is_plain.append(False)
                continue
            base = len(out)
            idx3 = collections.defaultdict(list)
            for pos in range(0, base - 2):
                if is_plain[pos] and is_plain[pos + 1] and is_plain[pos + 2]:
                    idx3[(out[pos], out[pos + 1], out[pos + 2])].append(pos)
            dp_f = [10**9] * (L + 1)
            prev = [None] * (L + 1)
            dp_f[0] = 0
            for i in range(L):
                if dp_f[i] >= 10**9:
                    continue
                cur_abs = base + dp_f[i]
                if dp_f[i] + 1 < dp_f[i + 1]:
                    dp_f[i + 1] = dp_f[i] + 1
                    prev[i + 1] = (i, "lit", part[i])
                if i + 3 <= L:
                    cands = idx3.get((part[i], part[i + 1], part[i + 2]))
                    if cands:
                        best_for_len = {}
                        for pos in reversed(cands):
                            d = cur_abs - pos
                            if d < 1 or d > 8192:
                                continue
                            ml = 3
                            max_ml = min(19, L - i, base - pos)
                            while ml < max_ml and is_plain[pos + ml] and out[pos + ml] == part[i + ml]:
                                ml += 1
                            for l in range(3, ml + 1):
                                if l <= 6 and d <= 1856:
                                    cost = 2
                                    if l not in best_for_len or cost < best_for_len[l][0]:
                                        best_for_len[l] = (cost, "lz2", d, l)
                                elif l >= 4 and d <= 8192:
                                    cost = 3
                                    if l not in best_for_len or cost < best_for_len[l][0]:
                                        best_for_len[l] = (cost, "lz3", d, l)
                        for l, (cost, kind, d, _) in best_for_len.items():
                            if dp_f[i] + cost < dp_f[i + l]:
                                dp_f[i + l] = dp_f[i] + cost
                                prev[i + l] = (i, kind, d, l)
            ops = []
            k = L
            while k > 0:
                p = prev[k]
                ops.append(p)
                k = p[0]
            ops.reverse()
            for op in ops:
                if op[1] == "lit":
                    out.append(op[2])
                    is_plain.append(True)
                elif op[1] == "lz2":
                    d, l = op[2], op[3]
                    code = ((d - 1) << 2) | (l - 3)
                    c0 = 1 + (code >> 8)
                    c1 = code & 0xFF
                    out.extend([c0, c1])
                    is_plain.extend([False, False])
                else:
                    d, l = op[2], op[3]
                    dm = d - 1
                    c0 = 30 + (dm >> 12)
                    c1 = dm & 0xFF
                    c2 = ((l - 4) << 4) | ((dm >> 8) & 0x0F)
                    out.extend([c0, c1, c2])
                    is_plain.extend([False, False, False])
            out.append(0)
            is_plain.append(False)
            register_suffixes(base)
    return out, offs


def decode_replica(data, pairs, pos, n_nuls=1):
    """Exact replica of C bpe_next() for strict round-trip verification."""
    out = bytearray()
    for _ in range(n_nuls):
        rp, rn, stk = 0, 0, []
        while True:
            if stk:
                c = stk.pop()
            elif rn:
                c = data[rp]
                rp += 1
                rn -= 1
            else:
                c = data[pos]
                pos += 1
                if c == 0:
                    out.append(0)
                    break
                if c < 32:
                    b1 = data[pos]
                    pos += 1
                    if c < 30:
                        k = ((c - 1) << 8) | b1
                        rn = 3 + (k & 3)
                        d = 1 + (k >> 2)
                        rp = pos - 2 - d
                    else:
                        b2 = data[pos]
                        pos += 1
                        rn = 4 + (b2 >> 4)
                        d = 1 + (b1 | ((b2 & 0x0F) << 8) | ((c - 30) << 12))
                        rp = pos - 3 - d
                    continue
            if c >= 128:
                a, b = pairs[c - 128]
                stk.append(b)
                stk.append(a)
            else:
                out.append(c)
    return bytes(out)


def card_text(card):
    return "".join((s or "") + "\0" for s in card[2:]).encode("ascii")


def header():
    cards = rows(csrc.unit(ROOT / "app/pages/pages.c"))
    card_chunks = list(dict.fromkeys(card_text(c) for c in cards))   # (two buttons' one card: its text once)
    # named strings + action/about tables
    named = []
    seen = {}
    def intern(s):
        if s not in seen:
            seen[s] = len(seen)
            named.append(s)
        return s
    for s in ACTIONS:
        intern(s)
    for s in ABOUT:
        intern(s)
    for sym, s in STRINGS:
        intern(s)
    # unique chunks: cards first, then named strings sorted longest-first for suffix sharing
    order = sorted(range(len(named)), key=lambda k: (-len(named[k]), named[k]))
    chunks = card_chunks + [(named[k] + "\0").encode("ascii") for k in order]
    pairs, bpe, max_depth = train_bpe(chunks)
    out, offs = lz_encode(bpe)
    for ch, off in zip(chunks, offs):
        dec = decode_replica(out, pairs, off, ch.count(0))
        if dec != ch:
            fail(f"pool chunk does not decode back: {ch[:40]!r}")
    off_map = {}
    for ch, off in zip(chunks, offs):
        off_map[ch] = off
    max_card_raw = max(len(ch) for ch in card_chunks)
    max_str_raw = max((len(s) for s in named), default=1)
    lines = [
        "/* SPDX-License-Identifier: MPL-2.0 */",
        "/* generated by tools/gen_cards.py: unified BPE+LZ help cards and cold UI/speech strings (upstream LOOM c5c2a3b2) */",
        "#ifndef LOOM_BPE_H",
        "#define LOOM_BPE_H",
        f"#define CARD_BUF_MAX {max_card_raw + 1}",
        f"#define BPE_STR_MAX {max_str_raw}",
        f"#define BPE_STK_MAX {max_depth + 4}",
        f"static const uint8_t BPE_PAIR[{max(len(pairs), 1)}][2] = {{",
    ]
    for i in range(0, len(pairs), 8):
        lines.append("    " + ", ".join(f"{{{a}, {b}}}" for a, b in pairs[i:i + 8]) + ",")
    lines += ["};", "static const uint8_t BPE_TEXT[] = {"]
    for i in range(0, len(out), 24):
        lines.append("    " + ", ".join(str(b) for b in out[i:i + 24]) + ",")
    lines += ["};", "static const uint16_t ACTION_NAME_OFF[] = {"]
    for i in range(0, len(ACTIONS), 10):
        lines.append("    " + ", ".join(f"{off_map[(s+chr(0)).encode()]}u" for s in ACTIONS[i:i + 10]) + ",")
    lines += ["};", "static const uint16_t ABOUT_OFF[] = {"]
    lines.append("    " + ", ".join(f"{off_map[(s+chr(0)).encode()]}u" for s in ABOUT) + ",")
    lines += ["};"]
    for sym, s in STRINGS:
        lines.append(f"#define {sym} {off_map[(s+chr(0)).encode()]}u")
    lines += [
        "#endif /* LOOM_BPE_H */",
        "#ifdef LOOM_CARDS_TABLE",
        f"_Static_assert(NPAGES <= {CARD_PG} && sizeof BPE_TEXT <= 1u << 14 && NB <= 32, \"a card's row in 8 bytes\");",
        f"static const struct {{ uint64_t pages : {CARD_PG}, off : 14, btn : 5; }} CARD[] = {{",
    ]
    for card in cards:
        (btn, pages, t, _, _), off = card, off_map[card_text(card)]
        lines.append(f"    {{({pages}) & (1ull << {CARD_PG}) - 1u, {off}u, {btn}}}, /* {t} */")
    lines += [
        "};",
        "_Static_assert(sizeof CARD[0] == 8, \"a card's row in 8 bytes\");",
        "#if defined(PLAT_HOST) && !defined(PLAT_WEB)",
        "static const char *const CARD_PLAIN[][3] = {",
    ]
    def clit(x):
        return "0" if x is None else '"' + x.replace("\\", "\\\\").replace('"', '\\"') + '"'
    for _b, _p, t, l1, l2 in cards:
        lines.append(f"    {{{clit(t)}, {clit(l1)}, {clit(l2)}}},")
    lines += ["};", "#endif", "#endif /* LOOM_CARDS_TABLE */"]
    raw = sum(len(s) for s in named) + sum(len(c) for c in card_chunks)
    print(f"cards {len(cards)} + strings {len(named)}: their text {raw} B packed to {len(out)} B + {2*len(pairs)} B of pairs")
    return "\n".join(lines) + "\n"


def main(argv):
    if len(argv) != 2:
        sys.exit(__doc__)
    gen_out.write(Path(argv[1]), header())


if __name__ == "__main__":
    main(sys.argv)
