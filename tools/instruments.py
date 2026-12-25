# SPDX-License-Identifier: MPL-2.0
"""The hybrid's instruments (docs/superpowers/specs/2026-11-17-hybrid-band-region-design.md §6, §7): the one table the
calibration tool, the region's payload and the firmware's name table all read.

  SETS         every set, the builtin first: `grand` is the piano, in the region as identity 1 like the rest
  SET_BY_NAME  the same by the tool's `--set` name (the builtin's files are `piano.*`, so its name is "piano")
  OF_IDENTITY  the same by the record's identity

A set is a dict, and every field has one reader:
  name        the tool's `--set` value and the files it writes (`<name>.rec`, `<name>.atk`)
  identity    the record's own (HYB_ID_*: 1 is the builtin's; the region's sets append from 2)
  family      the record's family (1 HYB_FAM_KEYS: the keyed instruments; 2 HYB_FAM_HELD: the held ones, below)
  builtin     True: the set identity 1 resolves to without a slot (hyb_builtin; instr_builtin answers its region entry, and
              its files are flat: tools/hybrid/piano.*); False: a region set resolved through a slot (instr_find)
  roots       the zone roots' MIDI notes, ascending; a zone's lo/hi are halfway between neighbours, a tie to the lower
  files       root -> the recording's file name in the source directory (naming "plain" only)
  naming      "vcsl": VCSL's own names, which run an octave low (hybrid_phrases.sounding); "plain": `files`
  min_fade_ms the crossfade's floor (2.5 periods of the root is its rule; this is the floor under it)
  attack_ms   the analysis's floor: 60 ms of onset plus the crossfade, so the stored attack is at least this
  gain_db     root -> the zone's trim in dB (0: the recording's own level, which the analysis fits the tail to)
  keep_partials  how many of the analysis's partials a zone keeps, strongest first (a keyed voice plays 12 at most,
              HYB_KMAX_KEYS, so a keyed region set keeps exactly that and the extra bytes stay in the region); 0: every
              partial the analysis keeps (the builtin piano's, whose record is committed as it was measured). A held
              set: 1..12 (HYB_KMAX, a voice's width: the families share it), strongest by held level
  source_head SOURCE.txt's first lines, verbatim: the credit, then what the files below are
  ref         the reference fixture the tool writes (the C twin's renders, tests/fixtures/)

A held set (family 2; docs/superpowers/specs/2026-11-18-hybrid-held-instruments-design.md §5d, §6) adds:
  motion      where its vibrato and flicker come from: {"kind": "own"} (the root recordings themselves), {"kind": "take",
              "files": {root: file}} (a vibrato take at each root, the same library), or {"kind": "borrow", "src":
              a src_dirs key, "files": {midi: file}, "depth": 0.5} (another recording's rate and flicker, the nearest
              of its files to each root, a tie to the lower, at its depth x `depth`); a take or a borrow may carry
              "depth": one factor (0 < f <= 2) or {root: factor}, 1 for a root it does not name (depth_of): the
              written vibrato depth only
  straight    True: the roots are played straight, and their own slow wander is the breath's (slow_c, slow_db);
              False: the motion source's
  bright      the breath's tilt up the partials (design §4): a guess per family, never measured (flute and strings
              0.5, trumpet 1.5)
  src_dirs    optional: {"roots": dir, "motion": dir, <a borrow's src>: dir}, each under the source directory, where
              they differ from it (a take's files are under "motion", a borrow's under its src)

LICENSING.md carries the licences; SOURCE.txt the per-file SHA-256, written by the tool from the recordings it read.
Standard library only (tools/hybrid_cal.py and tools/gen_instruments.py import it; they need nothing else from here).
"""

PIANO = dict(
    name="piano",
    identity=1,
    family=1,
    builtin=True,
    roots=[27, 36, 48, 60, 70, 80, 90, 102],
    files={},
    naming="vcsl",
    min_fade_ms=20,
    attack_ms=80,
    gain_db={},
    keep_partials=0,
    source_head=[
        "The hybrid engine's builtin piano (tools/hybrid_cal.py): VCSL (Versilian Community Sample Library, "
        "https://github.com/sgossner/VCSL), CC0 1.0, commit c1ea7bc,",
        "Kawai grand, sustain, velocity layer 3, round robin 1 (VCSL's names run an octave low: A#-1 sounds A0).",
        "piano.rec and piano.atk are derived from these eight recordings (MIDI root, file, SHA-256):",
    ],
    ref="hybrid_ref.json",
)

GUITAR = dict(
    name="guitar",
    identity=2,
    family=1,
    builtin=False,
    roots=[33, 40, 48, 60, 69, 72],
    files={33: "A1.wav", 40: "E2.wav", 48: "C3.wav", 60: "C4.wav", 69: "A4.wav", 72: "C5.wav"},
    naming="plain",
    min_fade_ms=10,
    attack_ms=80,
    gain_db={},
    keep_partials=12,
    source_head=[
        "The hybrid's guitar (tools/hybrid_cal.py --set guitar): FreePats Spanish classical guitar, "
        "2019-06-18, recorded in 2008 by roberto@zenvoid.org for the FreePats project,",
        "published under the terms of Creative Commons CC0 public domain dedication "
        "(https://creativecommons.org/publicdomain/zero/1.0/); repo freepats/spanish-classical-guitar,",
        "commit 6f4eb1b092acc88f5448cea1a0001bd07b971af8.",
        "guitar.rec and guitar.atk are derived from these three recordings (MIDI root, file, SHA-256):",
    ],
    ref="guitar_ref.json",
)

BASS = dict(
    name="bass",
    identity=3,
    family=1,
    builtin=False,
    roots=[30, 34, 38, 40, 49, 52],
    files={30: "BKCtbss_Pizz_F#0_v3_rr1.wav", 34: "BKCtbss_Pizz_A#0_v3_rr2.wav",
           38: "BKCtbss_Pizz_D1_v1_rr1.wav", 40: "BKCtbss_Pizz_E1_v3_rr1.wav",
           49: "BKCtbss_Pizz_C#2_v1_rr2.wav", 52: "BKCtbss_Pizz_E2_v1_rr2.wav"},
    naming="plain",
    min_fade_ms=10,
    attack_ms=80,
    gain_db={},
    keep_partials=12,
    source_head=[
        "The hybrid's upright bass (tools/hybrid_cal.py --set bass): VSCO 2 CE (VS Chamber Orchestra: Community "
        "Edition), solo contrabass pizzicato, recorded by Sam Gossner and Simon Dalzell;",
        "the repository's LICENSE is CC0 1.0 Universal (https://creativecommons.org/publicdomain/zero/1.0/), and its "
        "Readme.txt asks for credit to Versilian Studios/Sam Gossner and Ivy Audio/Simon Dalzell, and a link to the "
        "VSCO: CE homepage (https://vis.versilstudios.com/vsco-community.html);",
        "repo sgossner/VSCO-2-CE, commit 440300901dfe9275fd84e0b7763af1f8443ae62e. VSCO 2's names run an octave "
        "low too: its \"E0\" sounds E1 (41.20 Hz) and its \"B2\" sounds B3.",
        "bass.rec and bass.atk are derived from these recordings (MIDI root, file, SHA-256):",
    ],
    ref="bass_ref.json",
)

_FLUTE_NAME = {60: "C3", 64: "E3", 69: "A3", 72: "C4", 76: "E4", 81: "A4", 84: "C5", 88: "E5", 93: "A5", 96: "C6"}
_FLUTE_ROOTS = [64, 69, 76, 88, 93, 96]

FLUTE = dict(
    name="flute",
    identity=4,
    family=2,
    builtin=False,
    roots=_FLUTE_ROOTS,
    files={r: f"LDFlute_susNV_{_FLUTE_NAME[r]}_v1_1.wav" for r in _FLUTE_ROOTS},   # (VSCO's names, an octave low)
    naming="plain",
    min_fade_ms=40,
    attack_ms=120,
    gain_db={},
    keep_partials=12,
    motion={"kind": "take", "files": {r: f"LDFlute_susvib_{_FLUTE_NAME[r]}_v1_1.wav" for r in _FLUTE_ROOTS}},
    straight=True,
    bright=0.5,
    src_dirs={"roots": "Woodwinds/Flute/susNV", "motion": "Woodwinds/Flute/susvib"},
    source_head=[
        "The hybrid's flute (tools/hybrid_cal.py --set flute): VSCO 2 CE (VS Chamber Orchestra: Community Edition), "
        "flute, sustained without vibrato (susNV) for the roots and with vibrato (susvib) for the motion;",
        "the repository's LICENSE is CC0 1.0 Universal (https://creativecommons.org/publicdomain/zero/1.0/), and its "
        "Readme.txt asks for credit to Versilian Studios/Sam Gossner and Ivy Audio/Simon Dalzell, and a link to the "
        "VSCO: CE homepage (https://vis.versilstudios.com/vsco-community.html);",
        "repo sgossner/VSCO-2-CE, commit 440300901dfe9275fd84e0b7763af1f8443ae62e. VSCO 2's names run an octave "
        "low: its \"E3\" sounds E4 (329.63 Hz) and its \"C6\" sounds C7.",
        "flute.rec and flute.atk are derived from these recordings (MIDI root, file, SHA-256):",
    ],
    ref="flute_ref.json",
)

_TRUMPET_NAME = {53: "F2", 57: "A2", 60: "C3", 63: "D#3", 65: "F3", 67: "G3", 70: "A#3", 74: "D4", 77: "F4",
                 81: "A4", 84: "C5"}   # sounding MIDI -> VSCO's name, an octave low (65, F4, is a vibrato take only)
_TRUMPET_ROOTS = [53, 60, 63, 67, 70, 74]

TRUMPET = dict(
    name="trumpet",
    identity=5,
    family=2,
    builtin=False,
    roots=_TRUMPET_ROOTS,
    files={r: f"Sum_SHTrumpet_sus_{_TRUMPET_NAME[r]}_v1_rr1.wav" for r in _TRUMPET_ROOTS},   # (VSCO's names, an octave low)
    naming="plain",
    min_fade_ms=40,
    attack_ms=120,
    gain_db={},
    keep_partials=12,
    motion={"kind": "take", "files": {r: f"Sum_SHTrumpet_susvib_{_TRUMPET_NAME[r]}_v1_rr1.wav" for r in _TRUMPET_ROOTS},
            "depth": {53: 0.5}},   # (F3's take: ~36 cents against 4-15 elsewhere; the owner's round 1: "a bit too much")
    straight=True,
    bright=1.5,
    src_dirs={"roots": "Brass/Trumpet/sus", "motion": "Brass/Trumpet/susvib"},
    source_head=[
        "The hybrid's trumpet (tools/hybrid_cal.py --set trumpet): VSCO 2 CE (VS Chamber Orchestra: Community Edition), "
        "trumpet, sustained straight (sus) for the roots and with vibrato (susvib) for the motion;",
        "the repository's LICENSE is CC0 1.0 Universal (https://creativecommons.org/publicdomain/zero/1.0/), and its "
        "Readme.txt asks for credit to Versilian Studios/Sam Gossner and Ivy Audio/Simon Dalzell, and a link to the "
        "VSCO: CE homepage (https://vis.versilstudios.com/vsco-community.html);",
        "repo sgossner/VSCO-2-CE, commit 440300901dfe9275fd84e0b7763af1f8443ae62e. VSCO 2's names run an octave "
        "low: its \"F2\" sounds F3 (174.61 Hz) and its \"C5\" sounds C6.",
        "trumpet.rec and trumpet.atk are derived from these recordings (MIDI root, file, SHA-256):",
    ],
    ref="trumpet_ref.json",
)

# The Iowa notes tools/iowa_cut.py wrote, by the MIDI note each sounds (the cutter refuses sulG.G3B3, sulG.C4B5 and
# sulE.C6B6: a merged note each; see SOURCE.txt for every file downloaded).
_VIOLIN_TAKES = {62: "Violin.sulD.D4B4.00_D4_62.wav", 68: "Violin.sulD.D4B4.06_G#4_68.wav",
                 76: "Violin.sulA.C5B5.04_E5_76.wav", 84: "Violin.sulA.C6Bb6.00_C6_84.wav",
                 89: "Violin.sulA.C6Bb6.05_F6_89.wav", 93: "Violin.sulA.C6Bb6.09_A6_93.wav"}
_VIOLIN_ROOTS = sorted(_VIOLIN_TAKES)
# VSCO 2 CE's solo violin vibrato takes, by the pitch their name sounds (these names do not run an octave low)
_VIOLIN_MOTION = {55: "LLVln_ArcoVib_G3_f.wav", 57: "LLVln_ArcoVib_A3_f.wav", 60: "LLVln_ArcoVib_C4_f.wav",
                  64: "LLVln_ArcoVib_E4_f.wav", 67: "LLVln_ArcoVib_G4_f.wav", 69: "LLVln_ArcoVib_A4_f.wav",
                  72: "LLVln_ArcoVib_C5_f.wav", 76: "LLVln_ArcoVib_E5_f.wav", 79: "LLVln_ArcoVib_G5_f.wav",
                  81: "LLVln_ArcoVib_A5_f.wav", 84: "LLVln_ArcoVib_C6_f.wav", 88: "LLVln_ArcoVib_E6_f.wav",
                  91: "LLVln_ArcoVib_G6_f.wav", 93: "LLVln_ArcoVib_A6_f.wav", 96: "LLVln_ArcoVib_C7_f.wav"}

VIOLIN = dict(
    name="violin",
    identity=6,
    family=2,
    builtin=False,
    roots=_VIOLIN_ROOTS,                                # D4 G#4 E5 C6 F6 A6 (the layout, build/violin-layouts.py)
    files=_VIOLIN_TAKES,
    naming="plain",
    min_fade_ms=40,
    attack_ms=120,
    gain_db={},
    keep_partials=12,                                   # (the plan said 16; the round's 12-vs-16 rows tied and the device
                                                        # measured 72 % against 83 % at sixteen voices, 2026-11-19)
    motion={"kind": "borrow", "src": "vsco", "files": _VIOLIN_MOTION, "depth": 0.5},
    straight=True,
    bright=0.5,
    src_dirs={"roots": "strings-src/iowa/notes", "vsco": "bass-src/vsco/Strings/Solo Violin/Arco Vib"},
    source_head=[
        "The hybrid's violin (tools/hybrid_cal.py --set violin): the University of Iowa Electronic Music Studios' "
        "Musical Instrument Samples, violin 2012 (Lawrence Fritts), arco, mf, mono:",
        "chromatic scale files, one note after another, cut into one note each by tools/iowa_cut.py. The MIS page "
        "(https://theremin.music.uiowa.edu/MIS.html) says its recordings",
        "\"may be downloaded and used for any projects, without restrictions\".",
        "The motion is borrowed from VSCO 2 CE's solo violin, Arco Vib (_f): its vibrato rate and each partial's "
        "flicker, at half its depth, the nearest of its files to each root;",
        "no VSCO violin audio is in the region. VSCO 2 CE (VS Chamber Orchestra: Community Edition) is CC0 1.0 "
        "(https://creativecommons.org/publicdomain/zero/1.0/);",
        "repo sgossner/VSCO-2-CE, commit 440300901dfe9275fd84e0b7763af1f8443ae62e. Its names here sound as written, "
        "measured: its G3 is 195.9 Hz (MIDI 55) and its C7 2109.3 (96).",
        "The scale files, as downloaded: the folder is "
        "https://theremin.music.uiowa.edu/sound%20files/MIS/Strings/violin2012/ and a file's URL is that plus its name.",
        "Each line is the name, its SHA-256 and the fetch date; the roots come from the first three (D4 and G#4 from "
        "sulD, E5 from sulA C5B5, C6, F6 and A6 from sulA C6Bb6).",
        "  Violin.arco.mf.sulD.D4B4.mono.aif  67fa9c3e3c7b4b14cf94fe9eb5bb9d0be9a40a154f9a4aadb412beccaa7e8bd5  "
        "2026-11-18T15:10:18Z",
        "  Violin.arco.mf.sulA.C5B5.mono.aif  d1ae84972057318abb76e0403ec6edb533d11fbf31136d489d08207e12cd4eb6  "
        "2026-11-18T15:10:18Z",
        "  Violin.arco.mf.sulA.C6Bb6.mono.aif  39b913441839e147fd8f57d751c78372b70b36f11587f6355099fe42887984cb  "
        "2026-11-19T05:29:33Z",
        "  Violin.arco.mf.sulG.G3B3.mono.aif  87ad84228a6f8b6619586bc4378781ff743fd9786cffc25de943a60306670acc  "
        "2026-11-18T15:10:18Z (the cutter refuses it: two notes merged)",
        "  Violin.arco.mf.sulG.C4B5.mono.aif  40f9940cda97ca7ee0e9c4cc24cac1657897e79881041fa804d55dab365051c6  "
        "2026-11-19T05:29:33Z (refused: two notes merged)",
        "  Violin.arco.mf.sulA.A4B4.mono.aif  66783171f197e0d74e2b88c74343b6f3573efed45054426c67702444c4ab60ac  "
        "2026-11-18T15:10:18Z",
        "  Violin.arco.mf.sulE.E5B5.mono.aif  45fffe125464476c22b818e006ddb4056ebbe92f34b36280b7b184051172f121  "
        "2026-11-19T05:29:33Z",
        "  Violin.arco.mf.sulE.C6B6.mono.aif  0a3b9eb9b2aa5a971e5682480d2c4acbba25f108501b58e203b3b1cfdb96ab30  "
        "2026-11-19T05:29:33Z (refused: two notes merged)",
        "  Violin.arco.mf.sulD.C6D6.mono.aif  840ac6f55603a9f487ba221b455776e647c6fd91fc6a755553b86acdb56dd4b9  "
        "2026-11-19T05:29:33Z",
        "  Violin.arco.mf.sulE.C7E7.mono.aif  7e073dc7a0db5b7653ac27ecacca8906caddc27c28558d5ed7a69fb9086bd5ed  "
        "2026-11-19T05:29:33Z (C7..E7: none a root -- C7's handover dips and swells; D#7 and E7 render on the voice's "
        "11.025 kHz tail)",
        "violin.rec and violin.atk are derived from these recordings (MIDI root, file, SHA-256):",
    ],
    ref="violin_ref.json",
)

_EP200_ROOTS = [36, 47, 56, 68, 79, 92]

EP200 = dict(
    name="ep200",
    identity=7,
    family=1,
    builtin=False,
    roots=_EP200_ROOTS,                                 # C2 B2 G#3 G#4 G5 G#6 (the curation's rounds, record 75)
    files={36: "c2f.wav", 47: "b2f.wav", 56: "ab3f.wav", 68: "ab4f.wav", 79: "g5f.wav", 92: "ab6f.wav"},
    naming="plain",
    min_fade_ms=10,
    attack_ms=70,                                       # (round 2: 80 against 70 ms, no difference heard; the tool's floor)
    gain_db={},
    keep_partials=12,
    source_head=[
        "The hybrid's EP200 (tools/hybrid_cal.py --set ep200): Wurlitzer EP200 samples by Greg Sullivan "
        "(sullivang.net), CC BY 3.0 (https://creativecommons.org/licenses/by/3.0/),",
        "the forte layer, from repo sfzinstruments/GregSullivan.E-Pianos, commit 8c3e581acda3594b553948ff0222d4f84a698376, "
        "\"Wurlitzer EP200/Samples/<name>.flac\", decoded to WAV with `flac -d`.",
        "Its names sound as written (measured: c2f is 65.7 Hz, C2).",
        "ep200.rec and ep200.atk are derived from these recordings (MIDI root, the decoded file, SHA-256):",
    ],
    ref="ep200_ref.json",
)

_HARP_ROOTS = [41, 52, 62, 72, 83, 93]

HARP = dict(
    name="harp",
    identity=8,
    family=1,
    builtin=False,
    roots=_HARP_ROOTS,                                  # F2 E3 D4 C5 B5 A6 (the curation's rounds, record 75)
    files={41: "KSHarp_F2_mf.wav", 52: "KSHarp_E3_mf.wav", 62: "KSHarp_D4_mf.wav", 72: "KSHarp_C5_mf.wav",
           83: "KSHarp_B5_mf.wav", 93: "KSHarp_A6_mf.wav"},
    naming="plain",
    min_fade_ms=10,
    attack_ms=70,                                       # (round 2: 80 against 70 ms, no difference heard)
    gain_db={},
    keep_partials=12,
    source_head=[
        "The hybrid's harp (tools/hybrid_cal.py --set harp): VSCO 2 CE (VS Chamber Orchestra: Community Edition), "
        "harp, mf;",
        "the repository's LICENSE is CC0 1.0 Universal (https://creativecommons.org/publicdomain/zero/1.0/), and its "
        "Readme.txt asks for credit to Versilian Studios/Sam Gossner and Ivy Audio/Simon Dalzell, and a link to the "
        "VSCO: CE homepage (https://vis.versilstudios.com/vsco-community.html);",
        "repo sgossner/VSCO-2-CE, commit 440300901dfe9275fd84e0b7763af1f8443ae62e. VSCO 2's harp names sound as "
        "written, measured: its A4 is 437.8 Hz.",
        "harp.rec and harp.atk are derived from these recordings (MIDI root, file, SHA-256):",
    ],
    ref="harp_ref.json",
)

_STEEL = "INSGuitarSteel_String{}_{}_{}_01.wav"
_STEEL_ROOTS = [40, 48, 55, 62, 69, 79]

STEEL = dict(
    name="steel",
    identity=9,
    family=1,
    builtin=False,
    roots=_STEEL_ROOTS,                                 # E2 C3 G3 D4 A4 G5, the lowest string with each
    files={40: _STEEL.format("LowE", "Vel03", "E2"),    # (the hard layer: round 3, the medium one's E2 muffled)
           48: _STEEL.format("A", "Vel02", "C3"), 55: _STEEL.format("D", "Vel02", "G3"),
           62: _STEEL.format("G", "Vel02", "D4"), 69: _STEEL.format("B", "Vel02", "A4"),
           79: _STEEL.format("HighE", "Vel02", "G5")},
    naming="plain",
    min_fade_ms=10,
    attack_ms=70,                                       # (round 2: 80 against 70 ms, no difference heard)
    gain_db={},
    keep_partials=12,
    source_head=[
        "The hybrid's steel-string (tools/hybrid_cal.py --set steel): Meta Open Sound, Meta Steel Guitar, the medium "
        "layer (Vel02) and, for E2, the hard layer (Vel03: the owner's round 3);",
        "CC0 1.0 Universal (https://creativecommons.org/publicdomain/zero/1.0/); repo facebookincubator/Meta-open-sound, "
        "release meta-steel-guitar-v1.0.0, meta-steel-guitar-wav.zip,",
        "SHA-256 771561fd4090d5614149f6dae5141586cea8dd0f5989a55fa7a9f85473fe1310. Its names sound as written.",
        "steel.rec and steel.atk are derived from these recordings (MIDI root, file, SHA-256):",
    ],
    ref="steel_ref.json",
)

# Bigcat's cello, by the MIDI note each file sounds (its names run an octave low): the mp layer, one bow direction (_g);
# C4 from the p layer: its mp takes swell, 6 dB under their hold for 150 ms, where the other roots speak at once
_CELLO_NAME = {39: "Eb1", 48: "C2", 54: "Gb2", 60: "C3", 66: "Gb3", 72: "C4"}
_CELLO_ROOTS = sorted(_CELLO_NAME)

CELLO = dict(
    name="cello",
    identity=10,
    family=2,
    builtin=False,
    roots=_CELLO_ROOTS,                                 # Eb2 C3 Gb3 C4 Gb4 C5: C2..E5 within 4 semitones. No
                                                        # root at A3: every layer of it is its fundamental, nearly alone
    files={r: f"{n}_{'p' if r == 60 else 'mp'}_g.wav" for r, n in _CELLO_NAME.items()},
    naming="plain",
    min_fade_ms=40,
    attack_ms=120,
    gain_db={39: 3.0},                                  # (measured: a held note within about 2.5 dB at a border)
    keep_partials=12,                                   # (mp, not mf: 12 partials hold more of the softer bow's low notes)
    motion={"kind": "borrow", "src": "vsco",            # (the violin's sources from A3 up; its G3 has no vibrato)
            "files": {m: _VIOLIN_MOTION[m] for m in (57, 60, 64, 69)},
            "depth": {39: 0.7, 48: 0.9, 54: 1.0, 60: 0.6, 66: 0.75, 72: 0.5}},   # 9 to 14 cents
    straight=True,
    bright=0.5,
    src_dirs={"roots": "cello/src/bigcat/Samples/sus", "vsco": "bass-src/vsco/Strings/Solo Violin/Arco Vib"},
    source_head=[
        "The hybrid's cello (tools/hybrid_cal.py --set cello): Karoryfer x bigcat cello, played by Kamila Borowiak, "
        "sustained arco, straight, the mp layer (C4 the p layer);",
        "the repository's LICENSE is CC0 1.0 Universal (https://creativecommons.org/publicdomain/zero/1.0/), and its "
        "readme.txt says \"you can do whatever you want with it\";",
        "repo sfzinstruments/karoryfer-bigcat.cello, commit 6fd75fbfc1dbb3109bf26220ba1adea46188a18b, Samples/sus. "
        "Its names run an octave low: its \"A2\" sounds A3 (220 Hz).",
        "The motion is borrowed from VSCO 2 CE's solo violin, Arco Vib (_f): its vibrato rate and each partial's "
        "flicker, at a depth of 9 to 14 cents, the nearest of its files to each root;",
        "no VSCO violin audio is in the region. VSCO 2 CE (VS Chamber Orchestra: Community Edition) is CC0 1.0; repo "
        "sgossner/VSCO-2-CE, commit 440300901dfe9275fd84e0b7763af1f8443ae62e.",
        "cello.rec and cello.atk are derived from these recordings (MIDI root, file, SHA-256):",
    ],
    ref="cello_ref.json",
)

SETS = [PIANO, GUITAR, BASS, FLUTE, TRUMPET, VIOLIN, EP200, HARP, STEEL, CELLO]
SET_BY_NAME = {s["name"]: s for s in SETS}
OF_IDENTITY = {s["identity"]: s for s in SETS}

assert len(SET_BY_NAME) == len(SETS) and len(OF_IDENTITY) == len(SETS), "two sets share a name or an identity"
assert [s["identity"] for s in SETS] == list(range(1, len(SETS) + 1)), "identities are 1..n in SETS' order"
assert sum(1 for s in SETS if s["builtin"]) == 1 and SETS[0]["builtin"], "the first set is the one builtin"


def validate(s):
    """a set's own rules, so a typo is an error here and not a region nothing can read; the tools and the tests call
    it (the table above is validated at import)"""
    name = s.get("name", "?")
    for k in ("name", "identity", "family", "builtin", "roots", "files", "naming", "min_fade_ms", "attack_ms",
              "gain_db", "keep_partials", "source_head", "ref"):
        if k not in s:
            raise ValueError(f"{name}: no {k}")
    if s["naming"] not in ("vcsl", "plain"):
        raise ValueError(f"{name}: naming {s['naming']!r}")
    if not 1 <= s["min_fade_ms"] <= 100:
        raise ValueError(f"{name}: a fade floor of {s['min_fade_ms']} ms (1..100: 2.5 periods of the root is the "
                         "rule under it)")
    if not 1 <= s["attack_ms"] <= 400:
        raise ValueError(f"{name}: an attack floor of {s['attack_ms']} ms (1..400)")
    roots = s["roots"]
    if not roots or sorted(roots) != roots or not all(0 <= r <= 127 for r in roots):
        raise ValueError(f"{name}: roots {roots} are not ascending within 0..127")
    if s["naming"] == "plain" and not all(r in s["files"] for r in roots):
        raise ValueError(f"{name}: a plain-named set names a file for every root ({sorted(s['files'])}) {roots}")
    if s["naming"] == "vcsl" and s["files"]:
        raise ValueError(f"{name}: VCSL's own names are read by the note they sound: no files table")
    if not all(r in roots and -2400 < g < 2400 for r, g in s["gain_db"].items()):
        raise ValueError(f"{name}: gains {s['gain_db']} want a root of this set and dB under 24")
    if s["family"] not in (1, 2):
        raise ValueError(f"{name}: family {s['family']} (1 keyed, 2 held)")
    if s["family"] == 1:
        if not 0 <= s["keep_partials"] <= 24:
            raise ValueError(f"{name}: keep_partials {s['keep_partials']} (0: all, or 1..24, a record's HYB_MAX_K)")
        for k in HELD_KEYS:
            if k in s:
                raise ValueError(f"{name}: a keyed set carries {k}")
    else:
        _validate_held(s, name)


HELD_KEYS = ("motion", "straight", "bright", "src_dirs")


def _validate_held(s, name):
    """a held row's own fields (family 2)"""
    for k in ("motion", "straight", "bright"):
        if k not in s:
            raise ValueError(f"{name}: a held set has no {k}")
    if s["builtin"]:
        raise ValueError(f"{name}: a held set is a region set, never the builtin")
    if not 1 <= s["keep_partials"] <= 12:                 # (a held row asks for what the voice can play, HYB_KMAX)
        raise ValueError(f"{name}: keep_partials {s['keep_partials']} (a held set: 1..12, a voice's HYB_KMAX)")
    if not isinstance(s["straight"], bool):
        raise ValueError(f"{name}: straight {s['straight']!r} (True or False)")
    if not 0 <= s["bright"] <= 255 / 32:
        raise ValueError(f"{name}: bright {s['bright']} (0..7.97, coded in 1/32)")
    dirs = s.get("src_dirs", {})
    m = s["motion"]
    kind = m.get("kind") if isinstance(m, dict) else None
    if kind == "own":
        return
    if kind not in ("take", "borrow"):
        raise ValueError(f"{name}: motion {m!r} (own, take or borrow)")
    files = m.get("files") or {}
    if not files or not all(isinstance(k, int) and 0 <= k <= 127 for k in files):
        raise ValueError(f"{name}: a {kind} names its files by MIDI note ({sorted(files)})")
    if kind == "take" and not all(r in files for r in s["roots"]):
        raise ValueError(f"{name}: a take names a vibrato file for every root ({sorted(files)}) {s['roots']}")
    if kind == "borrow":
        if m.get("src") not in dirs:
            raise ValueError(f"{name}: a borrow's src {m.get('src')!r} is none of src_dirs' {sorted(dirs)}")
        if "depth" not in m:
            raise ValueError(f"{name}: a borrow names its depth")
    d = m.get("depth", 1.0)
    fs = list(d.values()) if isinstance(d, dict) else [d]
    if isinstance(d, dict) and not all(r in s["roots"] for r in d):
        raise ValueError(f"{name}: a {kind}'s depth names roots of this set ({sorted(d)}) {s['roots']}")
    if not all(isinstance(f, (int, float)) and not isinstance(f, bool) and 0 < f <= 2 for f in fs):
        raise ValueError(f"{name}: a {kind}'s depth {d!r} (each over 0, at most 2)")


def depth_of(motion, root):
    """the factor on a root's written vibrato depth: a take's or a borrow's `depth`, one for the set or one a root (1 for
    a root it does not name, and for "own")"""
    d = motion.get("depth", 1.0)
    return float(d.get(root, 1.0)) if isinstance(d, dict) else float(d)


for _set in SETS:
    validate(_set)


def get(name):
    """the set `--set` names, or a KeyError listing the ones there are"""
    if name not in SET_BY_NAME:
        raise KeyError(f"no set {name!r}: {sorted(SET_BY_NAME)}")
    return SET_BY_NAME[name]
