<!-- SPDX-License-Identifier: MPL-2.0 -->
# LOOM v0.36–v0.37: the round's ports and the landings it leaves

**The umbrella record for upstream round 2026-12-16** (LOOM `3a83d535..800b5ee7`, 90 commits; fm1-base
`a62027d..72e48cb`, 7; felucca-bsp none). The commit-by-commit triage, with each skip's reason and revisit, is
[SYNC](../upstream/SYNC.md) "Round 2026-12-16"; this page holds what the round leaves to do, in order, and the owner's
decisions that govern it. Each landing below gets its own design and plan under `docs/superpowers/` when its turn comes,
and its own record when it lands; the line here then points at it.

## The owner's decisions (2026-12-16)

1. **No backward compatibility while RESON-8 is private.** A landing may give a stored byte a new meaning (the meter in
   `song_t.rsv[0]`, `PAT_NONE` in a scene, a Euclid lane, Strum's `TP_P3`, the drum filter envelope's bytes) with no
   version bump and no converter. The one case that matters is an older build checked out for a benchmark or a bisect:
   such a run loads the songs written for that build (`song_to_unit`, the unit-run routine), never a store a newer build
   wrote, so it needs no code either.
2. **The plate's tail fix is taken** (LOOM `2e963287` → `2d9b824a`): the defect is ours (`app/dsp/fx.c`'s plate keeps
   9W9's int16 lines at 2048 = 1, 12 bits, a tail grainy and then dead ~27–45 dB down) and upstream fixed it. The
   sound changes; that is accepted. Upstream's final form (a half float a word) is the one ported.
3. **The drum filter envelope follows upstream** (LOOM `3e210782` with `12fb38fb`'s 4-byte voice form): the Kit env
   page goes, a kit's CC 73/72 go with it, the pages are named as upstream names them.
4. **The order is this record's** (below).
5. **The bit-identical CPU trials run** on unit 1, one firmware each against `main` (below).
6. **Bluetooth at its true rate is taken** (fm1-base `fe97483`): on core 1 beside the encoder, measured on the unit.
7. **Answers on the programmes' open questions** (later the same day): the drum filter envelope in `3e210782`'s float form
   (no SRAM here, one `fm_exp2f` and one division a sub-block fewer), not `12fb38fb`'s 4 bytes; Euclid's unit gate is that it
   costs no more than the same hits written, and a dense Euclid kit that does not run clean gets a round or two of
   optimisation, not a refusal; jet's bar is 16 sixteenths in any meter, as upstream; Bluetooth's true rate on the A2+ with
   no 30-minute soak (nothing heard wrong on the current build): host tests, the quick load round and one song listened to.

## Order

| # | What | Upstream | Kind and gate | Status |
|---|---|---|---|---|
| R | **The round's ports**: the fixes, the pages' quality-of-life, Strum's chord knob, the shared LFO's pump, the lush reverb's two exact savings, USB recording's core-1 saving, fm1-base's packet limit, installer, stats build, pacing (vendored inert) and SPP | SYNC "Round 2026-12-16", "Taken" | one branch, `sync-2026-12-16`; host tests, `dsp_hash` 0 differ outside the plate; a unit figure for lush and for USB recording | **in `main` (`548a81b7`), unit 1 runs it** (build `B6EFE021` with `seq/` -Os; first `B7E14026`, image 611,768 B, free SRAM 4,736 B; `make test` 375, `make check` clean, `dsp_hash` 0 differ). On unit 1 (Bluetooth streaming, `load_probe --song`): the lush reverb's job `fxj` 21.64 → 20.58 on a lush copy of long_exp (slot 2); slots 4 / 7 72.90 / 83.38 → 72.47 / 83.08. **`0cc5b9dc` not taken**: with USB audio taken, synth0 rose 0.93 over the same build without it, against 0.55 on `main` (two runs agreeing to 0.02), so `8fccf519` reverts it. The `master` stage reads ~7.6 or ~8.5 from run to run on one build: compare stages, not totals, across runs. Left: the shared pump and SPP by hand |

| 1 | **The plate's tail** (half-float lines) | `2e963287`, `2d9b824a` | audio path, not bit-identical by design: `dsp_hash`'s plate cases move; unit load (plate on an insert and a send) and idle (a longer tail keeps the plate awake) | **in `main` 2026-12-16 (`213185fb`), unit 1 runs it** (build `B408F75D`), [82](82-plate-tail.md): +2.2 to +4.9 points of `aud all` with a plate playing; `ring … under` 0 on long_exp, waterdrum, harbor's insert and slot 3; rainysunday 4 drops in its whole run, accepted by the owner |
| 2 | **The drum filter envelope** | `3e210782`, `12fb38fb` (drumline half) | audio path, bit-identical at defaults; store (kit bytes), pages, CCs | **in `main` 2026-12-16 (`01087bc7`), unit 1 runs it** (build `C0832266`), [83](83-drum-filter-envelope.md): `dsp_hash` 778 cases, 0 differ, 10 new; image +1,500 B, free SRAM −928 B; the stress pair (every drum filtered) +0.08 points of `aud all` with an envelope of its own; rainysunday 2 drops against P's 1, accepted by the owner |
| 3 | **Time signature** | `a552ed2e` | control rate; our look-ahead (`line_plan`, `sw_pat`, the count-in's `tick0`, the loop change's length) predicts bar lines upstream only meets — the design's main seam | **built on `loom-meter` 2026-12-17, reviewed; merge and unit run wait on the owner**: [84](84-time-signature.md). `dsp_hash` 1,030 cases, 0 differ; the 4/4 WAV gate identical on five songs; image +2,304 B, free SRAM −96 B; unit figures not yet run |
| 4 | **"-", no pattern, in a scene** | `c69dfbf0`, `2a46ab6c`, `d1f1981d`, `571b4a3e`, `44dbf976`'s reader part, `5f072357` | control rate; the same look-ahead seams; every v0.35 editor refuses on NO PATTERN | **built on `loom-meter` 2026-12-17, reviewed; merge and unit run wait on the owner**: [85](85-no-pattern.md). `dsp_hash` 0 differ; the WAV gate identical again; image +2,296 B on landing 3 (+4,600 B on the base), free SRAM −32 B; every pattern edit through `pat_edit` and its lint; unit figures not yet run |
| 5 | **Euclid** | `024298d7`, `5ecfceaa`, `a675e8a1` | control rate, but its hits add voices: a dense-kit trial at 320; a lane kind beside drum lengths and rotate; the lane scan cached a step | **landed: [86](86-euclid.md), merge `92936e90`, build `CB1D1156`; unit: passed the A/B gates** (long_exp 73.11 vs 73.10, rainysunday 78.21 vs 78.71, harbor 59.09 vs 58.93, harbor-euc 64.22 vs harbor-hits 64.15; ε 0.2; clean: guard 0, drops 0, ring under 0, heals 0; +5.13 over harbor for the added voices); image +3,480 B, free SRAM −320 B, `dsp_hash` 0 differ |
| 6 | **The gate and the phaser's jet and deep** | `d3c06339`, `1f4220d1`, `7c312d88`, `1158c677`, `d1550a29`; `4734f38f`, `2d9b824a`'s jet half, `11ef00c0` | audio path, capabilities: each fits at 320 or does not ship; one song-place feed for both on the two-core look-ahead render; jet's pool block; the gate's MIT credit | **landed (`ad1c3590`, [88](88-gate-and-jet.md)); unit: ships, unit 1 runs it** (build `22179E37`). Over plain on unit 1: the gate +0.95 on T4 (bar +1.52) and +4.47 on Master FX (bar +6.35), under its bars; jet +2.56 and deep +2.53 on T4, jet +9.71 on Master FX, over the chorus's bars and clean, shipped on the owner's word; guard 0, drops 0, heals 0. The same-sound round's forms (C2) took jet to +2.38 and Master jet to +8.53; jet in RAM code (R) not kept, 0.16 / 0.48 points a KB. Image +7,908 B, free SRAM −8 B, `dsp_hash` 0 differ, 8 new |
| 7 | **Bluetooth at its true rate** | fm1-base `fe97483` | a fix (44,117.6 Hz sent as 44,100); re-hooked into `bt_handoff` with a carry, on core 1 beside the encoder; ~1.5–2 points while streaming, measured, and a long listen for skips | **landed (`f98ae8b8`, [89](89-bt-true-rate.md)) on the chip's converter, not the software filter (+4.3 to +5.6 points measured; the converter +0.87), with copex** |

## The bit-identical CPU trials

Each is one firmware against `main` on unit 1, by the quick-round routine (backup at start, one `song_to_unit` write
per firmware, `load_probe` on the usual songs, restore at the end). Kept only on a measured win, per
"take every bit-identical CPU win"; each result is a line here.

| Trial | Upstream | Why it may win here |
|---|---|---|
| `voice_chunk` at -Os, its `fm_*` out of line | `af0209be` | `b06215da` measured minsize slower (2026-11-14); upstream's -Os is a different level, its own figure neutral to faster |
| `seq/` at -Os | `f92d5b37` (+ fm1-base `b533579`'s `os` key) | upstream's message: 5.3 % against 5.5 % of the render budget |
| drumline `key_post`'s neutral fast path | `94af3196` (that part alone) | a key with its post at neutral skips the stage |

**Run 2026-12-16** (unit 1, Bluetooth audio streaming throughout, `load_probe --song`, 60 s each, one run per build;
`main` is `9B8912EA` measured again after the trials, its first slot-4 run having had Bluetooth start mid-run;
`build/trials-2026-12-16/run/`). `aud all` mean, then the stage the trial aims at:

| Build | slot 4 (long_exp) | slot 7 (rainysunday) | its stage, 4 / 7 | image |
|---|---|---|---|---|
| `main` `9B8912EA` | 72.90 % | 83.38 % (83.22 in the first run) | — | 607,032 B |
| `voice_chunk` -Os `C753C382` | 73.11 | 83.54 | synth0 39.23 / 46.27 (39.06 / 46.20) | −3,048 |
| `seq/` -Os `B0476E6B` | 73.19 | 83.73 | seq 6.32 / 5.52 (6.52 / 5.64) | −4,908 |
| `key_post` fast path `A9F8ACAB` | 72.86 | 83.41 | drum 1.13 / 0.61 (1.11 / 0.62) | −4 |

Guard trips 0 on slot 4 in all; 3–6 on slot 7 in all, `main` included (drops 0–1). **`voice_chunk` -Os: not kept** —
no stage it touches got cheaper. **`key_post`: not kept** — the drums are ~1 % of these songs and nothing moved. **`seq/`
-Os: its own stage 0.2 / 0.12 points cheaper, the whole 0.3 dearer** — the rise is in the voices' stages, which it does
not touch (code layout, the workspace memo's ~2-point caveat); 4.9 KB of flash. **Taken**: cherry-picked
onto `sync-2026-12-16` (`23453115`).

## Parked: the size work

The outliner beyond the UI (`4b22f80b`, `adc13b32`, `084f6c7e`), the size flags on hot code (`59bfb7cb`), the packed
tables (`779eb444`, `01134fce`, `89e0e8e6`, `3811feec`) and PR #82's UI string pool and table-driven pages
(`c5c2a3b2`, `52db72d2`, `d52f5e35`, `9615860d`, `1af89ec1`, `a67b418a`; the DSP dedups `94af3196`, `54cb5157`) are
flash and stack savings with ~23.7 KB free in the slot. They wait until the slot is short; then the outliner pass first
(~2–4 KB, with a unit A/B on the per-block COLD paths), and PR #82 as a rewrite against our pages (`pages.c` ~47 %,
`ui.c` ~38 % diverged from its base; the sel-exits contract in `action_run`), with pixel and reader parity.
