<!-- SPDX-License-Identifier: MPL-2.0 -->
# A new project's bands (2026-11-18)

The record of the bands' design and
its plan, on branch `bands`. NEW PROJECT now opens as one of
the curated bands in `tools/bands.py` (T1 a factory kit, T2 a hybrid preset, T3 one in three of them), drawn at random
and never the same band twice in a row. RANDOMIZE PRESETS keeps upstream's draw by role, unchanged (owner).

## 1. What changed

- **The word.** The hybrid's recorded sets, "the band" until now, are its **instruments** (`app/instruments.c`,
  `tools/instruments.py`, `tools/gen_instruments.py`; the boot log's `band: sets OK` is now `instruments: OK`). The
  region's payload is byte-identical (`cmp` against `253c0e6`'s), the package's size unchanged (632,084 B).
- **The bands.** `tools/bands.py` names each band's kit and presets; `tools/gen_bands.py` resolves the names into
  `build/gen/bands.h` and fails the build on an unknown name, a T2 that is not the hybrid, a mix value past a knob, or
  fewer than two bands (`tests/host/gen_bands_test.py`, 13 cases). `project_band_apply` loads the kit as the SELECT
  list does and the presets with their own voice modes; `project_band_pick` never draws the last band again
  (`tests/scenarios/new_band.xy`: every band's tracks, and the pick over every last band and 10,000 seeds).
- **Tests that leaned on the draw**: the dump's golden, midicc (its kit section and its voice count after a stop)
  and edits (the LFO on a kit's hat) start from a band by name (`bandnew keys`, `bandnew parlour`), so they no longer
  move when the recipe is edited or reordered — the whole suite was run with the recipe's bands in two other orders
  (the final review's check). A send on T1 in the recipe is refused: the kit has no track sends.

## 2. The five draft bands, and the host's load

The same four bars on every band (`tools/render_bands.sh`: C - Am - F - G at 120 BPM, a note on every track, the kit in
eighths), recorded to `app/build/bands/<band>.wav`, then the simulator's load model over 4 s of it. **The host's load
model, not a hardware figure.** "Before" is `253c0e6`'s NEW PROJECT on the same phrase (its role draw on the host:
T2 e-bass, T3 pulse brass, T4 pm pad, T5 flute, T6 organ, T7 grand, T8 mallet; the kit Loom's default).

| band | T1 | T2 .. T8 | mean | peak | voices | Δ mean |
|---|---|---|---:|---:|---:|---:|
| before | Loom | e-bass, pulse brass, pm pad, flute, organ, grand, mallet | 41.9 % | 71.0 % | 10 | — |
| parlour | Linen | grand, bass, nylon, flute, pm pad, mallet, organ | 52.7 % | 87.5 % | 16 | +10.8 |
| keys | Loom | grand, e-bass, e-piano, pm pad, pm lead, bell, clav | 49.0 % | 87.5 % | 16 | +7.1 |
| strings | Burlap | nylon, bass, grand, reed, pm pad, pm pluck, mallet | 55.9 % | 87.5 % | 16 | +14.0 |
| chip | Wire | grand, pulse bass, chip, pulse lead, pulse brass, pulse pluck, digital | 44.4 % | 87.5 % | 12 | +2.5 |
| dusty | Velvet | nylon, e-bass, dusty keys, pm pad, flute, bell, organ | 51.1 % | 87.5 % | 16 | +9.2 |

What it says: **four of the five fill the 16-voice pool** on this phrase, where the role draw held 10. The hybrid's
tails and `pm pad`'s long release keep voices sounding into the next notes; `chip`, whose only hybrid is T2 and whose
other tracks are short pulse sounds, stays at 12. The heaviest (`strings`: three hybrids) is 14 points over the
before row. A busy song on a new project is therefore near the pool and the guard sooner than it was; whether that
matters is the device's to say.

## 3. Waiting

- **The owner's ear**: the five WAVs, then balance (levels, pans, sends in `tools/bands.py`'s `mix`) or swap presets.
  The round's results go in a section of this record, and the recipe's edit in a commit of its own.
- **The device run** (unit 2, the same phrase per band, the log's `aud all` means, against the before row): **waiting
  for the owner's go**. Nothing was installed.
