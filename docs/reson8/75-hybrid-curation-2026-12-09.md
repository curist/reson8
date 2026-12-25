<!-- SPDX-License-Identifier: MPL-2.0 -->
# 75 — The hybrid's curation, 2026-12-09

**Status: record, 2026-12-09.** Three blind rounds chose which instruments take the region's last ~20 KB: a
**Wurlitzer EP200**, a **harp** and a **steel-string guitar**, keyed, at identities 7–9, six zones each with a 70 ms
attack. The kalimba and the clarinet were heard and left out. The landing is
its plan; the rules a set is built by are
the instrument sets design. The figures of the landed sets
are §7.

## 1. Why

The to-do's row "the hybrid's other keyed instruments: an electric piano and/or an upright piano, each a row, a
calibration and a listening round", and the roadmap's item 4, "the keyed sets' next". The question widened to which
instruments the engine plays well and which add the most variety beside grand, nylon, bass, flute, trumpet and violin.
What fits the engine: a recorded onset, then at most 12 partials that decay (keyed: with beating) or hold (held: with
the motion). What does not: a spectrum that keeps changing (a sitar's buzz), sustained noise, beating on a held set,
or a dense bright sustain (a saxophone). Bells and mallets are h1's (KNOT, and KOI when ported). The region had
20,456 B spare (`build/gen/instr_res.bin` 90,104 B of 110,560), about two sets of 7–10 KB.

## 2. The candidates and their sources

Every source pinned, its licence read in the checkout:

| Candidate | Source | Licence |
|---|---|---|
| EP200 | `sfzinstruments/GregSullivan.E-Pianos` `8c3e581`, `Wurlitzer EP200/Samples`, the forte layer, FLAC decoded with `flac -d` | CC BY 3.0 (Greg Sullivan) |
| harp | `sgossner/VSCO-2-CE` `4403009`, `Strings/Harp`, mf | CC0 |
| steel-string | `facebookincubator/Meta-open-sound` release `meta-steel-guitar-v1.0.0`, `meta-steel-guitar-wav.zip` (SHA-256 `771561fd…1310`) | CC0 |
| kalimba | `sgossner/VCSL` `c1ea7bc`, `Idiophones/Plucked Idiophones/Kalimba, Kenya`, vl3 | CC0 |
| clarinet | `sgossner/VSCO-2-CE` `4403009`, `Woodwinds/Clarinet/susLong`, v2 | CC0 |

The only good free Rhodes (jRhodes3d) is CC BY-NC for distribution in an application; asking its author for a licence
would have waited on a reply, and the owner skipped what waits (2026-12-09). The EP200 is CC BY 3.0, admitted for this
set by the owner, credited when it won its slot. Fetched with:

```sh
git clone --filter=blob:none --sparse https://github.com/sgossner/VCSL.git vcsl        # + sparse-checkout set the folder
git clone --filter=blob:none --sparse https://github.com/sfzinstruments/GregSullivan.E-Pianos.git epianos
gh release download meta-steel-guitar-v1.0.0 -R facebookincubator/Meta-open-sound -p meta-steel-guitar-wav.zip
git -C bass-src/vsco sparse-checkout add Woodwinds/Clarinet/susLong Strings/Harp         # the VSCO clone the band's sets use
```

into the main checkout's git-ignored `build/curation-src/` (and `build/bass-src/vsco/`). Measured names: VSCO's
clarinet and the Kenya kalimba run an octave low (`D2` sounds D3; `B2` sounds B3); the EP200, the harp and Meta's
names sound as written. The Tanzania kalimba was passed over: its tines sit up to half a semitone off their names.

## 3. Round 1 — five candidates, their neighbours (`build/curation-r1/`)

Each candidate quick-calibrated (six roots, one layer, `hybrid_cal.build` on a local row), on the C voice's float64
twin, knobs 64, velocity 100, released by hand (keyed T60 0.45 s, held 0.35 s). Ten rows played one gesture on a
candidate and on the nearest sound on the unit — EP200 against grand, harp and steel against nylon, kalimba against
KNOT `box` (on the voice path; KOI is not ported), clarinet against flute and against trumpet — and five a candidate's
hybrid against its own recording at a pitch no root has. Two liberties of the quick calibration: one harp partial's
rate code at 128, clamped to the byte; the kalimba's partials the record's law cannot place within ±120 cents dropped
(two zones), its B held at the record's limit.

Marks (Different?, Keep), read against the key:

| Row | Candidate | Kept |
|---|---|---|
| 00 | harp vs nylon, high melody | **harp** |
| 05 | harp vs nylon, arpeggio | both |
| 01 | harp fit | the hybrid |
| 07, 13 | EP200 vs grand, riff / chords | both, both |
| 02 | EP200 fit | the hybrid |
| 03, 10 | steel vs nylon, strum / fingerpicking | both, both |
| 11 | steel fit | the hybrid |
| 04, 14 | kalimba vs KNOT `box`, dyads / melody | **`box`**, **`box`** |
| 06 | kalimba fit | both |
| 09, 12 | clarinet vs flute / trumpet | both, both |
| 08 | clarinet fit | the hybrid |
| 15 | control | no difference |

Sizes, six zones at an 80 ms attack: EP200 6,856 B, harp 6,756, steel 6,848, kalimba 6,542, clarinet 9,474.
**The kalimba is out**: `box` already holds that ground. **The clarinet is out** by the owner's call: its role is the
flute's and the trumpet's, and three keyed sets leave no room for its 9,474 B.

## 4. Round 2 — making room for three (`build/curation-r2/`)

The three keyed sets came to 20,460 B, over the spare once their directory entries are added. Two ways to make room,
each on every set: the attack from 80 ms to 70 ms (the tool's floor: 60 ms of onset and the 10 ms fade), and one zone
fewer (five roots re-spaced over the same range).

| Rows | Asked | Marks |
|---|---|---|
| 00, 01, 05, 06, 09, 10 | 80 against 70 ms, a run and the round-1 gesture, each set | **no difference**, all six |
| 03, 08, 12 | six against five zones, a run | no difference |
| 02 | steel, G3 held (the worst pitch of five) | **six zones** |
| 07 | EP200, G#2 held | **six zones** |
| 11 | harp, C5 held | both |
| 04 | control | no difference |

**All three at six zones and a 70 ms attack**: 6,584 + 6,416 + 6,576 = 19,576 B. Nothing gives up a zone.
The owner's remark: rows 03 and 06 open on the steel's E2, "muffled, weird", on both sides.

## 5. Round 3 — the steel-string's E2 (`build/curation-r3/`)

Measured first: Meta's medium-layer low E is dark itself (centroid ~210 Hz past 0.5 s, everything over 500 Hz 15–20
dB down), and the tail has nothing over ~1.4 kHz on an 82 Hz note (12 partials, the 17th among the strongest),
where the recording keeps a −30 to −49 dB zing. The hard layer (Vel03) is the library's brightest low E (centroid 358
against 317 Hz) at the same bytes.

| Row | Asked | Kept |
|---|---|---|
| 00 | E2 held, Vel02 hybrid vs its recording | the recording |
| 04 | E2 held, Vel03 vs Vel02 hybrid | **Vel03** |
| 02 | round 2's run, Vel03 vs Vel02 | **Vel03** |
| 03 | E2 held, Vel03 hybrid vs its recording | both |
| 01 | control | no difference |

**The steel's E2 is the hard layer.** With the medium layer the hybrid lost what the recording had; with the hard one
it holds.

## 6. What the landing settles

- The harp's one rate code past the byte: `tools/hybrid_cal.py` clamps a keyed rate to ±127 (245 dB/s) and says so,
  rather than refusing the set — the byte's 245 dB/s, whatever the partial's own rate (§7). The record's rate range stays the to-do's.
- The kalimba's dropped partials: no landing needs them (it is out).
- The EP200's credit: LICENSING.md, its SOURCE.txt, and [19](19-licence-and-sound-record-2026-11-17.md)'s licence
  list, CC BY 3.0 for this one set.
- `HYB_INSTR_MAX` is 8 and identities 2–9 fill it: a tenth set starts with a slot review, and a region review (§7).
- A finding for later: 80 → 70 ms was heard as no difference on three keyed sets; guitar and bass were cut at 80 ms.

## 7. The landed sets

In `main`, build `FCE51A8E`; unit 1 runs it (the workspace memo). Porchlight's and funk strut's T3 moved from
PM's e-piano to the `ep200` preset with it.

| Set | Identity | E1 | Roots | Files (`.rec` + `.atk`), B | In the region, with its 24 B entry | Preset |
|---|---|---|---|---|---|---|
| ep200 | 7 | 6 | 36 47 56 68 79 92 | 6,584 | 6,600 | `ep200` (keys) |
| harp | 8 | 7 | 41 52 62 72 83 93 | 6,416 | 6,432 | `harp` (pluck) |
| steel | 9 | 8 | 40 48 55 62 69 79 | 6,576 | 6,592 | `steel` (pluck) |

(Since then, 2026-12-23: **cello**, held, identity 10, E1 9, roots 39 48 54 60 66 72, 9,544 B of files, 9,536 B in the
region's run B with its 24 B entry in run A, preset `cello` (strings, lead second). `HYB_INSTR_MAX` is 9 for it, all taken.
The set knob's range is 0..9 now, and two things are scaled by it: an incoming CC on the knob picks another set for the same
value (127 was steel, now cello), and a wave or drift LFO saved on it sweeps one set further. Every added set does both.)

(The presets are listed by family since 2026-12-23: grand, ep200, nylon, steel, bass, harp, violin, cello, flute,
trumpet, `tools/gen_presets.py`. The sets keep their numbers and their order on the knob: projects save them.)

(The region stores a set's record, its checkpoints and its IMA bytes, not the `.atk` file's 8 B header: the three
take 19,624 B, 109,728 − 90,104.)

- **The region:** payload 90,104 → **109,728 B** of 110,560 (109,760 B of record), **27 of 27 sectors, 832 B free**.
  Nothing else fits: a further set starts with a region review (the flash map, [40](40-flash-map.md); a re-cut of
  guitar and bass at 70 ms would give about 300 B each).
- **The slots:** `HYB_INSTR_MAX` 8, identities 2–9: all taken.
- **Image** 582,972 → **583,140 B** (+168: the three names and presets); **free SRAM 31,928 B**, unchanged.
- **The clamp** (`hybrid_cal.rate_code_sat`): the EP200's G5 and G#6 zones each hold one rising stage-0 code (−144,
  −151: about 511 and 690 dB/s) at −127 (245 dB/s), on partials about 64 dB under their zone's loudest — round 2
  heard them held, no round heard them unheld; the harp needs none at 70 ms (round 1's 128 was its 80 ms cut's).
- **Tests:** `dsp_hash` 720 cases, 0 differ, three new (the presets); the preset gate's failing set is its baseline's
  sixteen, the three new presets failing no rule (dry RMS ep200 −18.1, harp −22.0, steel −22.4 dBFS; nylon −21.7).
