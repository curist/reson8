# SPDX-License-Identifier: MPL-2.0
"""lofi's presets (EG_LOFI, app/dsp/lofi.h): Felucca-Engines' five LOFI factory patches, the five rows of the chip
ladder's `faithful` page, then the ear round's four (record 42's addendum: six candidates were heard, five were kept
on distinctiveness and one of those was cut as unpleasant, so four ship), then the 1-bit round's one keep. The owner
kept LOFI on every pair it was asked on (record 34 §6b), and that page asked it once per patch - their TONE byte,
their envelope bytes and our rung's four values, `faithful`'s table in tools/chip_ladder.py. The landing ships those
five as these presets (design §8), so the sounds marked are the sounds the firmware plays.

The bytes are the ladder's, not a taste. Our voice on that page was the page's neutral one - the filter open and
unpitched, the LFO off, the character off, no sends - and each row's amp envelope carries their patch's ATK DEC SUS
REL. Two of their bytes reach our panel by a different road: their TONE (E7 in their engine) is our E4, the one
continuous knob, and their WAV# (which their DUTY doubles as) is our X2, the table's index - so WAVE LEAD's wave RAM
takes table 11.

`fenv`'s decay is 60, not lib.py's default 64: the page left the filter envelope at the hybrid's own default, and that
is TP_FD's 60. Every other field the page left unset is already the hybrid default this file's lines would take, which
is why they are not written here. tools/lofi_ref.py --check is what holds all of that: four of these five presets
render identically to the rows captured before the landing, and `step lead` differs on purpose (STEP is the mode the
page stood in for, and this preset is it).

pulse ld first: lofi's sound in a new project, and what choosing the engine loads. `wave bass` states octave 0 because
a bass role would otherwise take -2, and the page played it as played. `arp 8bit`'s arpeggio is its notes: the player
stays off, as on the page, and its role is pluck because that is what it is played as.

The last four are the owner's ear round of 2026-11-21 (record 42's addendum): six candidates from the panel's unused
corners, each heard beside the preset it stands nearest, four of them marked different enough to earn a preset. Their
bytes are the page's own, and `tools/lofi_candidates.py --verify` holds each to the render the owner heard, byte for
byte.

`sq 50`, after them, is the second round's one keep - heard as `sq 1bit` and shipped at the depth that survives, with
the whole story in the comment above it."""
from lib import P

P('pulse ld', 'lead', 'lofi', knobs={"chip": 0, "wave": 0, "duty": 1, "tone": 127},
  amp=(0, 60, 90, 30), filter=('lp24', 127, 0, 64, 64), fenv=(0, 60, 0, 40), x=(0, 0, 0, 0))
P('wave bass', 'bass', 'lofi', knobs={"chip": 1, "wave": 1, "duty": 0, "tone": 90},
  amp=(0, 50, 70, 20), filter=('lp24', 127, 0, 64, 64), fenv=(0, 60, 0, 40), x=(0, 0, 0, 0), octave=0)
P('arp 8bit', 'pluck', 'lofi', knobs={"chip": 2, "wave": 0, "duty": 3, "tone": 110},
  amp=(0, 60, 80, 40), filter=('lp24', 127, 0, 64, 64), fenv=(0, 60, 0, 40), x=(0, 0, 0, 0))
P('wave lead', 'lead', 'lofi', knobs={"chip": 0, "wave": 4, "duty": 1, "tone": 110},
  amp=(0, 70, 90, 30), filter=('lp24', 127, 0, 64, 64), fenv=(0, 60, 0, 40), x=(0, 11, 0, 0))
P('step lead', 'lead', 'lofi', knobs={"chip": 3, "wave": 0, "duty": 1, "tone": 127},
  amp=(0, 64, 127, 55), filter=('lp24', 127, 0, 64, 64), fenv=(0, 60, 0, 40), x=(0, 0, 8, 0))

# (`chip` 3 is `step`: E1's four positions since 2026-11-21 are 0 `4bit`, 1 `4b/2`, 2 `8bit`, 3 `step` - the `1bit`
# position between `8bit` and `step` was dropped as worth nothing on the ear, so every STEP recipe moved from 4 to 3)

# The owner's ear round of 2026-11-21 (record 42's addendum, the page in tools/lofi_candidates.py): six candidates from
# the panel's unused corners, each heard beside the preset it stands nearest. Four came back "different, keep both" and
# are these four; their bytes are the page's, unchanged, and tools/lofi_candidates.py --verify is the gate that the
# shipped sound is the sound the owner heard. Two are not shipped, for different reasons: `crush bass` (a 4b/2 triangle
# held at half rate and crushed) was heard as **a duplicate** of `wave bass` - the round's closest pair, and a preset
# that duplicates one beside it is what the round was asked to find - and `1bit bass` was **cut by the owner as
# unpleasant**: the 1-bit depth's quarter-scale DC is theirs and the page played it exactly, but it is not a sound we
# ship. Neither is a preset, and --verify faults if one ever becomes one.
P('noise perc', 'pluck', 'lofi', knobs={"chip": 2, "wave": 3, "duty": 0, "tone": 100},
  amp=(0, 20, 0, 15), filter=('lp24', 127, 0, 64, 64), fenv=(0, 60, 0, 40), x=(40, 0, 0, 0), second='drum')
P('saw lead', 'lead', 'lofi', knobs={"chip": 0, "wave": 2, "duty": 1, "tone": 80},
  amp=(0, 60, 90, 30), filter=('lp24', 127, 0, 64, 64), fenv=(0, 60, 0, 40), x=(0, 0, 0, 0))
P('stair wob', 'lead', 'lofi', knobs={"chip": 3, "wave": 1, "duty": 1, "tone": 90},
  amp=(0, 64, 127, 40), filter=('lp24', 127, 0, 64, 64), fenv=(0, 60, 0, 40), x=(0, 0, 20, 0))
P('vox lead', 'lead', 'lofi', knobs={"chip": 0, "wave": 4, "duty": 1, "tone": 110},
  amp=(0, 70, 90, 30), filter=('lp24', 127, 0, 64, 64), fenv=(0, 60, 0, 40), x=(16, 12, 0, 0))

# The 1-bit round's one keep (`sq 1bit`, tools/lofi_candidates.py --round onebit): a 50 % pulse at tone 60, heard as a
# dark, plain square. It ships at `4bit`, and that is not an edit of what was heard: at 50 % duty a pulse already
# swings exactly ±1, so the row rendered **byte-identically at `4bit`, `4b/2` and `8bit`** (the page's `--check`
# printed it, and task 13's report re-rendered the pre-removal build to check the depth-3 row too) - the depth was
# inert where the sound the owner kept lives. The `1bit` position is gone (record 42's addendum), so a `chip` 4 here
# would name a byte no panel value, preset or stored sound reaches; `4bit` is that sound's honest encoding, not a
# substitute for it. Nothing here may be turned back into a `1bit` byte to "restore" the row.
P('sq 50', 'lead', 'lofi', knobs={"chip": 0, "wave": 0, "duty": 3, "tone": 60},
  amp=(0, 60, 100, 30), filter=('lp24', 127, 0, 64, 64), fenv=(0, 60, 0, 40), x=(0, 0, 0, 0))
# soft keys: chords for of-chords' sound (src/audio/voice-params.ts there).
# Its voice is a triangle with a sine an octave up, a fixed 12 dB low-pass at 3.2 kHz and a 550 ms straight-line
# release; the owner heard this triangle, without the octave, as close enough once the release was long, and lighter
# than frames' triangle. Its bytes: the triangle at 8bit with the tone open, lp12 at 3.2 kHz (cut 88) and no key
# tracking, of-chords' attack, decay and sustain, and release 104 (~1.9 s), whose curve holds the straight line's level
# through its first 300 ms. The send is to FX II's reverb, as of-chords' room.
P('soft keys', 'keys', 'lofi', knobs={"chip": 2, "wave": 1, "duty": 3, "tone": 127},
  amp=(34, 81, 76, 104), filter=('lp12', 88, 0, 64, 0), fenv=(0, 60, 0, 40), sends=(0, 25), x=(0, 0, 0, 0))
