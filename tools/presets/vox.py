# SPDX-License-Identifier: MPL-2.0
"""VOX's fifteen sounds: the four of record 94 §10, then the 2026-12-21 expansion's eleven (voices, instruments,
rhythm and texture). The track owns the effects on the two sends and the mod envelopes."""
from lib import P

# An open vowel, no breath. The slow onset and tail leave room for overlapping chords.
P("aah pad", "pad", "vox", knobs=dict(vowel=64, body=64, effort=64, vibrato=44),
  volume=107, amp=(62, 64, 127, 80), sends=(0, 42), genres=("ambient", "trance"), second="voice")

# A lighter, rounder vowel. The voices drift independently and bring in a little breath.
P("ooh choir", "pad", "vox", knobs=dict(vowel=16, body=86, effort=48, vibrato=29),
  x=(28, 78, 0, 0), volume=123, amp=(72, 84, 124, 87), sends=(15, 48), genres=("synthpop", "ambient"), second="voice")

# A low, closed hum with connected pitches and a little tape colour.
P("hum lead", "lead", "vox", knobs=dict(vowel=0, body=55, effort=40, vibrato=64),
  mode="legato", glide=54, x=(0, 42, 0, 0), volume=127, amp=(31, 60, 127, 57),
  char=("tape", 30, 36, 52), sends=(23, 16), genres=("lofi", "soul"), second="voice")

# The synced sine restarts on each attack. Its negative depth closes a toward o in the first quarter cycle.
P("vox stab", "stab", "vox", knobs=dict(vowel=64, body=64, effort=96, vibrato=0),
  x=(0, 0, 0, 0), volume=118, amp=(12, 86, 34, 48), lfo=("wave", 3, 48, "synth", 0, 1),
  sends=(0, 12), genres=("house", "garage"))

# --- the 2026-12-21 expansion: voices ---
# A deep, dark oh ensemble: low BODY and a gently wandering HUMAN, no breath.
P("monastery", "pad", "vox", knobs=dict(vowel=24, body=14, effort=44, vibrato=20),
  x=(0, 82, 0, 0), volume=110, amp=(76, 84, 124, 94), sends=(8, 46), genres=("ambient",), second="voice")

# A light, high ee/eh choir: high BODY, a touch of breath, straight independent voices.
P("seraph", "pad", "vox", knobs=dict(vowel=94, body=112, effort=56, vibrato=18),
  x=(8, 74, 0, 0), volume=125, amp=(80, 86, 122, 94), sends=(12, 54), genres=("ambient",), second="voice")

# A warmer open legato voice, without the tape colour of hum lead.
P("alto", "lead", "vox", knobs=dict(vowel=46, body=58, effort=60, vibrato=36),
  x=(0, 46, 0, 0), mode="legato", glide=24, volume=127, amp=(26, 62, 127, 60),
  sends=(18, 26), genres=("soul",), second="voice")

# --- instruments ---
# A vocal electric-piano-like key sound: quick attack, gentle decay and restrained voice vibrato.
P("vox keys", "keys", "vox", knobs=dict(vowel=78, body=84, effort=58, vibrato=12),
  x=(0, 34, 0, 0), volume=127, amp=(2, 98, 104, 80), sends=(12, 26), genres=("soul",))

# A short, rounded vocal mallet: a plucked vowel with a long natural decay.
P("dew", "pluck", "vox", knobs=dict(vowel=34, body=74, effort=62, vibrato=0),
  x=(0, 26, 0, 0), volume=127, amp=(0, 104, 0, 70), sends=(16, 28), genres=("garage",))

# A controlled, rounded low vocal bass with a little drive for presence.
P("undertone", "bass", "vox", knobs=dict(vowel=34, body=32, effort=60, vibrato=4),
  x=(0, 20, 0, 0), mode="legato", glide=12, volume=127, amp=(0, 84, 127, 84),
  char=("drive", 60, 64, 127), sends=(0, 0), genres=("soul",))

# A projected open vowel with a swelling filter and restrained vibrato: brass-like in use.
P("vox brass", "brass", "vox", knobs=dict(vowel=48, body=86, effort=112, vibrato=22),
  x=(0, 42, 0, 0), volume=115, amp=(22, 64, 108, 54), fenv=(24, 64, 60, 46),
  filter=("lp24", 100, 8, 74, 64), sends=(0, 22), genres=("soul",))

# --- rhythm and texture ---
# A fuller, brighter vowel chop: projected a/o vowel with a quarter-note sine around it.
P("soul chop", "stab", "vox", knobs=dict(vowel=56, body=80, effort=104, vibrato=0),
  x=(0, 24, 0, 0), volume=92, amp=(8, 92, 76, 46), lfo=("wave", 3, 34, "synth", 0, 1),
  sends=(14, 20), genres=("house",))

# A sustained vowel opening and closing slowly on a free-running sine.
P("bloom", "pad", "vox", knobs=dict(vowel=40, body=72, effort=58, vibrato=28),
  x=(0, 78, 0, 0), volume=111, amp=(80, 86, 124, 92),
  lfo=("wave", 22, 44, "synth free", 0, 1), sends=(10, 50), genres=("ambient",))

# A dark, gently tape-coloured vintage choir-keyboard sound.
P("velvet vox", "keys", "vox", knobs=dict(vowel=18, body=34, effort=46, vibrato=18),
  x=(10, 70, 0, 0), volume=127, amp=(36, 86, 112, 90),
  filter=("lp12", 100, 0, 64, 64), char=("tape", 44, 42, 68),
  sends=(12, 36), genres=("lofi",))

# A choir pad with tempo-synced eighth-note vowel movement inside sustained chords.
P("pulse choir", "pad", "vox", knobs=dict(vowel=48, body=82, effort=62, vibrato=22),
  x=(12, 76, 0, 0), volume=114, amp=(58, 82, 122, 86),
  lfo=("wave", 4, 44, "synth", 0, 1), sends=(10, 42), genres=("synthpop",))
