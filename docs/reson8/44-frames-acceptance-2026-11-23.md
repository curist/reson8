<!-- SPDX-License-Identifier: MPL-2.0 -->
# frames, engine 6 — acceptance, 2026-11-23

Record, 2026-11-23. The landing is [43](43-frames-engine-landing-2026-11-23.md); this is what was accepted, on
which unit, with what marks and what numbers, and what remains unmeasured. Design:
spec; plan:
plan.

## 1. The unit

**Unit 1 only** (`FM-1_1000`, serial suffix F508, USB-MIDI `LOOM-8 FM-1`). Unit 2 is `FM-1_920`/ChoralRoot and was not
touched. Install run: `make info` → `FM-1_1000 [running]`, then `make backup`, then `make flash`.

- **Image** 518,244 B of the 581,564 B app slot (63,320 B free); SRAM 25,856 B free, RAM code 28,076 B,
  `.data+.bss` 93,668 B, pool 327,536 B. CPU1 stack 1,124 B of 2,560.
- **Identity** `FM-1_1000`, advertise `FM-1 F508`.
- **Build** `LOOM_BUILD 0xBAA87F1F`; `FM1B_BUILD` `9E72EF1D` — the second is the crash record's number and does **not**
  move with the preset recipes (it hashes C sources), which is why the image sizes below name the two builds apart.
- **Backups before every install** (`build/backups/`, 20,576 B each, 16 of 57 parts): `20261123T115111.467709Z`
  (unit 1's data before the first frames install, the `97AF30DC` image), `20261123T120333.632844Z` (`make flash`'s
  own, at that same install), `20261123T125627.926632Z` (before the 48-preset image) and `20261123T131855.395767Z`
  (before the 66-preset image) and `20261123T135040.788357Z` (before the load guard's fix, §9). The live session the
  load runs start from was not saved and was replaced by the
  harness's own project, as that tool documents.
- **The way back** (`build/restore/`): `landing-9E72EF1D.fwsc` (this one, the guard's fix, 518,244 B),
  `landing-911527BA-66presets.fwsc` (`88f57fe2`, 518,240 B, before the fix),
  `landing-911527BA-48presets.fwsc` (`02fc8fc7`, 517,268 B), `landing-97AF30DC.fwsc` (`df1f71a0`, 517,268 B), and
  `landing-D6A42986.fwsc` (`main` `4e32f62f`, the MOD VIEW build, 473,384 B); behind those the images the unit has run
  before (`landing-884C800E.fwsc`, `landing-F749FE54.fwsc`). All four packages were rebuilt and match their named
  restore copies byte for byte.

## 2. The log, after the install

`fm1_remote.py log`, read on the installed image:

```
no crash recorded
rails boot 0B 1B now 0B 1B x0
power boot FB 44 A5 C0 fix 0          (the update's soft reset: the sanctioned shape, not a fault)
clock boot sys 02 mux 000001C1 fix 0
clock pll1 00000000 00000000          (PLL1 off)
instruments: OK
advertise: FM-1 F508
boot l66 s430 b676 m676
splash f70 gap16 us6808 at677
```

Every line the plan's Step 4 asks for; the boot-line offsets match this unit's recorded ones (`boot l66 s430 b676
m676`), the splash timing differs by ~0.8 ms (layout).

## 3. Load, sixteen voices, 120 bpm

`tools/measure_load.sh --only sixteen`, the shipping one-level kernel, all four tracks on one sound, keys held the whole
bar. Read four times plus a 20 s window:

| sound | load (4 reads) | peak | 20 s window | voices held | guard | dropouts | note-start steals | per voice |
|---|---:|---:|---|---:|---:|---:|---:|---|
| `frames` | **48.0 %** (47/49/47/49) | 57 % | 47 % / 50 % | 16 | 0 | 0 | 0 | 4.1–4.6 |
| `pm` (`e-piano`) | 48.0 % (48/48/48/49) | 58 % | 48 % / 51 % | 16 | 0 | 0 | 0 | 3.6–4.0 |
| `hybrid` (`grand`) | **58.0 %** (57/55/59/60) | **70 %** | 57 % / 62 % | 16 in the window (one read 12 mid-settle) | 0 | 0 | 0 | 5.3–7.7 settled |

**frames lands beside PM** and is not the heaviest voice in the tree; the hybrid is, and was before this landing. A
first `frames` run read 15 voices held once — a lost key press in the remote harness, not an engine refusal (steals 0);
the repeat held sixteen.

No `main` baseline for the session song was taken on the same unit in this session, so `aud all` reads are numbers and
not comparisons: `2667/3338 2630/3292` during the frames run. Session-song comparison against `main` on this unit is
**not done**.

## 4. The bench

`XY_BENCH=1` image flashed for the read, the shipping image put back in the same session. The host and the device
report different units — `app/samples.c:171-202` returns elapsed ticks and a sample count, `tools/hw_bench.py:69-80`
joins in the host's instruction counts — so they are in separate columns:

| row | host instructions/sample | device ticks/sample (min) | device ticks/sample (median) | share of the frame |
|---|---:|---:|---:|---:|
| `frames still` | 55.7 | **6.41** | **7.13** | **1.18 %** |
| `frames scan+ripple at the note's rate` | 109.9 | **14.38** | **15.11** | **2.64 %** |
| `lofi p1` (for scale) | 29.9 | — | — | 0.88 % |
| the two-pole filter ×2 (for scale) | 193.4 | — | — | 5.23 % |

The shares are the device's. The inlining is established by the disassembly, not by an equality of two numbers that
were never both measured on the device: the wrapper has no call, and `dsp_bench.o` references `synth_bench_frames`,
not `wt_*`. The 37-character row name arrives whole over USB (`BENCH_NAME` 40 against `NAME_LEN` 12, the part's frame
asserted at 70 B of 320) and joins to the host row.

## 5. The ear

The round: `build/frames-round/index.html` (`key.json` beside it), four blind pairs and the machinery's `A = B` control,
one phrase, every pair level-matched (0.000 dB) and peaking at −1.00 dBFS. The owner marked it:

| row | the pair | the mark |
|---|---|---|
| 00 | **control**: one render twice, files byte-identical | **no difference** — the control passed |
| 01 | **the fork's own `vowel pluck`** vs our frames playing the fork's 39 bytes (X1 = 90, a scan envelope) | **no difference** |
| 02 | our frames vs our lofi `wave lead` | **different — keep both** |
| 03 | our frames vs our pm `digital` | **different — keep both** |
| 04 | our frames vs our pulse `wide pad` | **different — keep both** |

Read plainly:

- **The fidelity claim is met on the ear, not only on bytes.** Row 01 is a scan-envelope patch — the part this engine
  adds over upstream's jacquard — played once by the fork's own engine at `83f206e` and once by our port with the fork's
  sound bytes; the two sides agree to 1.55 LSB of the fork's 16-bit writer (−68 dB RMS before any level match) and the
  owner heard no difference. That is the strongest form the plan asked for: not "the kernel matches in isolation" but
  "a patch sounds the same".
- **It earns a place rather than replacing one.** All three nearest engines were heard as different, and both sides kept
  in each case — frames is a fourth voice, not a substitute for pulse, PM or lofi.

## 6. What passed on the way here

The suites and gates this acceptance rests on, with their own records in [43](43-frames-engine-landing-2026-11-23.md):
the kernel gate (24 cases byte-equal against the frozen fork, plus the fork's own double-precision model green at the
pin), the 17 lifetime/state checks (cold, reuse, cross, steal, mono, queued, release, glide, ahead on/off), `dsp_hash`
**469** with the pre-landing 392 byte-identical and every checkpoint additions-only, the pages and the picture (five
rounds of framebuffer proofs: the bright frame follows the voice, the knob picture with MOD VIEW off, no stale frame
across a reset, the clock reset with the frame counter), the old-reader compatibility test (`6e8db7d9` refuses a frames
project and hides a frames user preset, with its two positive controls), and the preset gate (66 presets, no new
failing `(preset, rule)` pair against the 37-preset baseline).

## 7. Not measured, and said so

- **No soak.** No 30-minute session, no ten power cycles, no BLE MIDI central on this build.
- **No session song against `main`** on this unit (§3).
- **No picture redraw cost.** The panel's cost with the frames picture live was not timed on the unit; the host
  framebuffer comparisons prove what is drawn, not what it costs. The plan's own fallback if the panel cannot afford it
  is the tree's `pic_scope`, and that decision is open.
- **High notes alias above ~C6**: one pitch level, as the fork has shipped since 2026-11-03. The five levels remain a
  lever (+34,560 B of tables), not in this build.
- **The fork's 18 further presets were levelled on our shared voice path by volume only** where the gate demanded it
  (`throat stab` 119 → 127, and `glass keys` 127 in the earlier eleven); their *timbre* on this tree was not compared
  against the fork's render outside the one row of §5.
- **`XY_VPROF`'s part 7 remains unbuildable** (over capacity since lofi, independent of this engine); the `TODO` item
  stands and no probe image was made.

## 8. What the owner's convention carries

The workspace memo's (`../AGENTS.md`) unit 1 row and `../FM1-HISTORY.md` are the installs' record, written by the owner,
not by a commit in this repository. What they need: unit 1, build `LOOM_BUILD 0xBAA87F1F` (`FM1B_BUILD` `9E72EF1D`),
image 518,244 B, the restore copies above, the backups above, the log lines in §2, the load rows in §3, and the marks in
§5.

## 9. The final gate's one firmware fix, and it is installed

The whole-branch review found that the **load guard did not stop the Frames picture moving** — the binding spec says it
does, and a forced load of 85 with a held ripple note redrew seven times in 100 ms. `app/pages.c` now resolves one
Frames phase `pf` per draw and, while the guard holds, uses a captured `wo_still_f` for **both** the redraw comparison
and the paint; a knob edit still draws. Proven both ways: the scenario dumps show **0 bytes** differing under the guard,
**2,743** with the load under it (the ripple sliding), and **2,809** after a knob edit. The unit runs that build —
`LOOM_BUILD 0xBAA87F1F`, `FM1B_BUILD 9E72EF1D`, image **518,244 B** (+4 B), backup `20261123T135040.788357Z`, restore
copy `landing-9E72EF1D.fwsc` — and the log after it is unchanged from §2.
