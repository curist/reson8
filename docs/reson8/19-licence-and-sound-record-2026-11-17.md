<!-- SPDX-License-Identifier: MPL-2.0 -->
# Licence and sound record, 2026-11-17

Not a milestone: a sound-and-licence crop on branch `milestone-3-packaging`. It removes the last GPL-3.0-only
material from the shipped firmware — Melodee's CR-78 models, the working-memory union they shared, and the recorded
909 hat (ER-99's sample, through 9W9) — and brings [LICENSING.md](../../LICENSING.md) back in line with the tree.
Nothing about milestone 3's packaging moved: the resource region, the map, the storage identity and the reset plan are
as [the packaging record](17-packaging-record.md) states.

Owner's calls: **option A** for the hat (replace the row's bytes; no index moves), and **drop `meng.h`** rather than
relicense it.

## 1. What went, and why now

Four subjects, four commits:

| Commit | Subject | What |
|---|---|---|
| `adce9cf` | Crop the CR-78 drum models | `app/dsp/dcr78.c/.h` (Melodee `drum_cr78.c`, `GPL-3.0-only`), the include, the `dcr78_t cr` union member, its start/render calls, the `HF_*`/`DCR_F_*` assert, the 13 `DM_78*` ids and their four tables (knobs, defaults, lengths/trims, and the pad names in `app/pages.c`), `cr()` + `cr_*` in `tools/gen_kits.py`, the `("CR-78")` kit, the three CR-78 cases in `drumline_test.c`, and the file's entries in `fm1.toml`'s `o2`, `dsp_srcs.sh` and `size_fns.py` (a listed file that vanishes aborts the build with no diagnostic) |
| (with this record) | `assets/cz1-factory/` out | Casio's 64 CZ-1 preset tones (`cz1-factory.syx`) and their README: no licence granted for them ("private builds only, never published"), unread since the cz engine went in milestone 2, and no build input ever named them. LOOM's own tree still has the file, and so does this one's history |
| `162f9d2` | Drop `meng.h` | `app/dsp/meng.h` (`GPL-3.0-only`) — after milestone 2 a one-member union over `hyb_work_t`, a type declared in the MPL-2.0 `app/dsp/hybrid.h`. `synth.c`, its only includer, declares `static hyb_work_t meng_work[2];` with the reason the file existed (off the stack: the second core's job stack is 2.5 KB) in its comment. Provenance: `git log --follow` shows the file created as `union { cz_voice_t cz; }` (`638bd39`) and grown through the Melodee engines (`1c31fe8`, `41bd5d0`, `f1d439f`); `4e1eb4e` removed every Melodee member. Rather than relicense a file by judgement, it goes |
| (with this record) | The hat | `app/samples/909_hat.wav` (9W9's hat, which is [ER-99](https://github.com/matthewcieplak/er-99)'s sample by Matthew Cieplak: GPL-3.0, and not athousanddetails's to relicense) leaves; row 3 plays LOOM-8's **own** made hat, back — `tools/gen_samples.py`'s `hat()` is `tools/make_hat.py`'s design (deleted in `5eaf6bf` when the recording took its place): six square waves at inharmonic pitches, a little noise, a band-pass round 6 kHz with a second at 9, a high-pass at 2.5 kHz, a 10 ms decay, cut 60 dB under its peak and faded over its last 10 ms |

**Everything else waits.** The 13 removed models' numbers (21..33) are holes, and a key saved on one becomes the kick
at its defaults (`project.c kit_models_fix`), the same rule the 909 models' and the FM kit's removal already used. No
preset used a CR-78 model, and none used row 3: the only shipped sound that references the hat is the **Denim** kit's
two hat keys.

## 2. The licence position, and what it rests on

- **The application has no GPL-3.0-only file.** Before this crop: `dcr78.c`, `dcr78.h`, `meng.h` and the hat sample.
  After: none, and the sample is replaced by one made here. `grep -rl "SPDX-License-Identifier: GPL" app/` is empty.
- The work as a whole is therefore **MPL-2.0** (with MIT, Apache-2.0, BSD-2-Clause and CC0 parts, all combinable with
  it), not GPL-3.0-only. `app/fm1.toml` says `licence = "MPL-2.0"`, and LICENSING.md's opening paragraph and its
  dependency table say why: the row for the Melodee engines (cz, trio/wheel, `gen_meng.py`, `meng_tab.c`, `meng_dsp.h`)
  and the row for the CR-78 models documented files that had not existed since milestone 2 / this crop, so both rows
  went; the closed-hat bullet now records what left and what replaced it.
- The GPL-3.0 text in `COPYING` stays, because the history above is in it; nothing in the tree is under it.
- **`assets/cz1-factory/` went too** (`cz1-factory.syx`, Casio's 64 CZ-1 preset tones, and its README), in the same
  session but its own commit. No licence is granted for Casio's tones — the row said "private builds only, never
  published" — nothing had read the file since the cz engine went in milestone 2, and no build input named it
  (`fm1.toml`'s `gen` never did; `tools/gen_cz1_factory.py` is not here either). With it out, every file in the tree
  is MPL-2.0, MIT, Apache-2.0, BSD, CC0 or OFL, or carries a written permission (the four breaks, 9W9's renders): there
  is no unlicensed material left to decide before a release. **One addition:** the hybrid's EP200 set is derived from
  samples under **CC BY 3.0** (Greg Sullivan's Wurlitzer EP200), admitted for that set alone and credited in
  `LICENSING.md` and its `SOURCE.txt` ([record 75](75-hybrid-curation-2026-12-09.md)): attribution is its only
  condition, and it combines with the MPL-2.0 work as the CC0 parts do. A cz engine returning as a milestone-5 experiment would
  need the tones again — under a licence — or to make its own; LOOM's own tree still has the file.
- `base/`'s `GPL-3.0-only OR MPL-2.0` files (Optimist's Bluetooth stack) are taken under MPL-2.0, as
  `base/LICENSING.md` says; they never made the whole GPL.
- The JieLi-binary caveat in LICENSING.md is now a non-issue rather than a constraint: with no GPL-3.0 part, a build
  linking JieLi's libraries would no longer be blocked by one (this build links nothing of JieLi's).

## 3. What the instrument sounds like now

- **Kits: 11 → 10 factory kits** (`NGKITS`), plus the default ("Loom") — Nylon, Elastane, Wire, Burlap, Sequin,
  Frayed, Denim, Linen, Velvet, Twill. The CR-78 kit is gone.
- **Kit models: 34 → 21** (`NDM`): LOOM's eleven, the ten x/clang/sophie models. `drumline_test`'s per-model cases
  and `dsp_hash`'s five-per-model cases follow `NDM`, so the counts move on their own.
- **The 909 hat is a different recording now**: the synth hat is 1,596 samples (72 ms) where the recording was 1,288
  (58 ms), so the Denim kit's closed hat is a little longer and its "open" hat has more body; nothing about the kit's
  voicing (levels, pans, choke group, decay) changed. The row is still `hat`, still 22,050 Hz, still third.
- **The hybrid is untouched**, and its output does not read the region: `hybrid_render` and `synth_pcm` are
  bit-identical across all three commits.

## 4. Measured

At `5c5d65d` (the session's start) and at this record's head, both with `make build` (`AC79_SDK` and `PYTHON` as
`AGENTS.md` names them):

| | before | after | Δ |
|---|---|---|---|
| image | 460,700 B | **455,560 B** | −5,140 (the CR-78 crop; meng.h and the hat change no size) |
| free SRAM | 32,064 B | 32,064 B | 0 (the models' state shared the voice union) |
| RAM code | 28,536 B | 28,536 B | 0 |
| `.data+.bss` | 89,112 B | 89,112 B | 0 |
| package | 705,812 B | 705,812 B | 0 (`res.bin` is whole sectors) |
| region | 88,476 B | **88,640 B** at `0xC1000`, 22 sectors | +164 (payload 88,444 → **88,608**: ADPCM 83,220 → 83,376, checkpoints 1,306 → 1,308) |
| region headroom | 1,636 B | 1,472 B | −164 |
| CPU1's deepest stack | 1,820 B | **1,704 B** | −116 (`dcr78_start` and `drum_svf` were on that chain) |
| tracked files | 1,088 | 1,083 | −5 (`dcr78.c`, `dcr78.h`, `meng.h`, `909_hat.wav` and `assets/cz1-factory/`'s two files out; this record in) |

The three hard-coded "this build's numbers" in the tests moved with the payload, deliberately and in the same commits:
`assets_test.c` (payload 88,608, `SMP_FACT_CKBASE` 83,376, 1,308 checkpoints), `flash_map_test.py` and
`res_test.c` and `install_contract_test.py` (`PAYLOAD_LEN` 88,608), and `install_contract_test.py`'s request count
(173 → 174 512-byte blocks).

## 5. The `dsp_hash` reference

`tests/fixtures/dsp_hash.ref`: **334 → 269 lines**, edited by hand and then diffed empty against the run's output.

- **65 removed**: the CR-78 crop's thirteen models × five filter cases (`drum 78 <model> <f>`). Removed cases, not
  changed ones.
- **0 changed, 0 new.** The hat is not in `dsp_hash`'s reach: the kit's `sample` model cases use `DM_DEFAULT`'s row
  (the kick), and the sample engine's cases are presets, none of which uses row 3.

This is what option A bought: the index-preserving hat means **no preset line moved**. Option B (deleting row 3) would
have shifted rows 4..12, re-pointed `tools/gen_kits.py`'s `SMP` map, re-voiced Denim, changed 17 presets' `TP_E1` and
— because `dsp_hash` pairs each preset with the one seven places before it — re-recorded **all 19** preset cases. The
owner's premise ("A would leave index holes, I prefer B") was the other way round; it was put back to them before any
hat work started.

## 6. Gates at this record's head

Each command run on its own, exit code read directly (no pipe):

| Command | Result |
|---|---|
| `make build` | exit 0 — image 455,560 B; free SRAM 32,064 B; region 88,640 B at `0xC1000` (payload 88,608); package 705,812 B, `FM-1_1000`; `boot records: none` |
| `make test` | exit 0 — 117 `ok`, 1 skip (no `emcc`); `update-loader` unchanged |
| `make test-base` | exit 0 — 88 |
| `make check` | exit 0 — 24 doc files' links (this record adds one), the repo check, `git diff --check` |
| `sh tests/host/dsp_hash.sh` | exit 0 — 269 cases, 0 differ or gone, 0 new |
| `sh tests/host/hybrid_render.sh check` | exit 0 — bit-identical |
| `sh tests/host/synth_pcm.sh check` | exit 0 — bit-identical |
| `sh tests/host/assets_test.sh` | exit 0 — the payload (88,608 B) against the compiled arrays, row by row |
| `sh tests/host/factory_test.sh` | exit 0 — twelve rows present, absent, repaired in the session |
| `sh tests/host/res_test.sh` | exit 0 — good/torn/foreign/absent |
| `uv run --no-project python tests/host/flash_map_test.py` | exit 0 — the map, the region's 22 sectors, the payload, the reset plan |
| `uv run --no-project python tests/host/boot_records_test.py` | exit 0 |
| `uv run --no-project python tests/host/install_contract_test.py` | exit 0 — 174 requests, absent ⇒ fail before installing |
| `sh tests/host/identity_test.sh` | exit 0 — 5 checks |

## 7. Limits, and what is still open

- **Never heard on hardware.** No device was installed to; the synthesised hat was checked by construction and by
  measurement (1,596 samples at 22,050 Hz, energy centred near 5.9 kHz, ~9 dB per 10 ms of decay, ends at zero), not
  by ear. It is a placeholder the owner can re-voice later — and, because the row stayed put, re-voicing costs nothing
  but the bytes.
- **The kit roster is now ten**, and the count is milestone 4's to curate.
- Drift left alone, recorded rather than fixed: `app/fm1.toml`'s `credits` string still names cane, voile, gingham and
  "Supersaw (brocade)" — engines milestone 2 removed — because credits are product identity (milestone 6's);
  `docs/MANUAL.md` documents the source (its banner says so) and still lists cz, trio, wheel, the FM models and the
  CR-78 models; `RATED-320.md` describes the LOOM fork as it was, before any subtraction.
- Unchanged pre-existing defect: `tools/build.sh --no-ble` does not compile (`log_dec` behind `#if FM1B_BLE`,
  `base/device/main_fm1.c:1083`). Not ours, not this change's, still recorded in
  [the packaging record](17-packaging-record.md) §11.
