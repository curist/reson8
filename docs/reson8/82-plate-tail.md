<!-- SPDX-License-Identifier: MPL-2.0 -->
# 82 · The plate's tail: half-float lines

2026-12-16 · `plate-tail`, merged as `213185fb` · landing 1 of [81](81-loom-v037-programme.md) ·
Design · Plan ·
[Source and adaptations](../upstream/SYNC.md#2e963287--2d9b824as-plate-half-the-plates-tail-landing-1-of-81-2026-12-16)

**The plate's lines are half floats**, upstream LOOM's word (`2e963287`'s macros, `2d9b824a`'s codec), so its tail
fades at one rate to about −102 dB and then rests. Before, 9W9's int16 lines at 2048 = 1 got grainy and went dead
27–45 dB down. The words are upstream's bit for bit. Our codec is written in fewer operations, and the sample loop is
split on `lag` (bit-identical, kept on the owner's word). The settled build is `B408F75D`. The plate costs 2–5 points
more of `aud all` while it plays on unit 1, and an insert's plate keeps its kit awake about 1.5 s longer after Stop.

## What landed

- **The word** (`app/dsp/fx.c`, `pl_get` / `pl_put`). Bit 15 holds the sign, bits 14–10 a 5-bit exponent `E` (the
  float's own less 100), and bits 9–0 the top ten bits of the fraction, rounded to nearest. The value is
  ±2^(E−27) × 1.f. Word 0 is 0.0. Anything under 2^−17 writes as 0, which is where the tail stops and the plate can
  rest (the quiet count is unchanged). Anything from 32 up, inf and NaN included, writes as the largest word,
  ±31.98. The relative error is at most 2^−11: the worst measured over [2^−17, 16] is 4.79e−4.
- **Ours equals upstream's.** The read sign-extends the word, shifts it by 13, masks bits 28–30 and adds the
  exponent's offset. The write keeps the rounded magnitude whole and compares it for the floor and the ceiling.
  `fx_test` checks all 65,536 words and all 2^32 float bit patterns against upstream's literal forms, which it keeps as
  its oracle: 0 differ. Upstream's literal codec built as A (`plate-tail-A`, never merged) was dearer on the unit on
  every song (below), so the tighter form stays.
- **The seams removed:** `fb2k` and `yk` were ours, the lag path's feedback and send pre-scaled to the int16 line. They
  mean nothing on a half-float line. The lag lines are upstream's as they are: `k_ = pl_put(MD * fb)` at `P`, and
  `B[q_] = pl_put(pl_get(B[q_]) + y)` in the comb's past.
- **The loop split on `lag`** (`rv_loop`, `cho_loop`'s shape). LLVM 23.1.7-4 had kept one sample loop with the lag
  test inside every comb step. The loop is now an `always_inline` body with a const `lagged`, and `do_reverb` tests
  `lag` once. It has the same operations in the same order (`dsp_hash` 0 differ).
- Unchanged: the line's layout and pool claim (11,432 int16, 12 blocks), its clearing (word 0 reads as 0.0), the
  knobs, the lush and SPU modes, and the delay and chorus lines.

## Budgets

| Checkpoint | Build | Image (free of 630,716) | RAM code / free SRAM | Interrupt stack | CPU1's stack | Host count |
|---|---|---:|---|---:|---:|---:|
| P, the branch point (`main` `b1790405`) | `475DD84F` | 607,864 (22,852) | 39,360 / 13,952 | 4,968 | 2,020 | 317 |
| A, upstream's literal codec (not merged) | `0B4C64C7` | 609,084 (21,632) | unchanged | 4,956 | 2,008 | 488 |
| B, the landing (`e83e4151`) | `4D60649E` | 608,584 (22,132) | unchanged | 4,960 | 2,012 | 412 |
| **C, B with the loop split (`c924d24c`): settled** | **`B408F75D`** | **610,308 (20,408)** | unchanged | **4,976** | **2,028** | **386** |

The effects pool is unchanged. C's two loop copies cost 1,724 B of flash, and `fx_source`'s frame grows 448 → 464 B.
The interrupt stack ends 8 B over P's, which the landing's budget would have stopped at. The owner kept C for its
figure on the insert (below). Host counts show the shape of the change, never the unit's load.

## dsp_hash

Two cases were added on the parent first: `master fx plate` (the plate through the master's slot) and `send plate`
(through `efx_send_run_lag` with its pool block). No existing case moved (765 → 767). The landing then moved exactly
the seven plate cases, by design: `kit i2 plate`, `fx plate 0`, `fx plate 1`, `fx plate 2`, `fx plate lag`,
`master fx plate` and `send plate`, the digests the design's scratch copy predicted. A and C each give 0 differ against
the landing's reference.

## Tests, failing first

On the parent (`fx_test`):

```
plate 100 40 44 72 lag 0:  -17.0 -39.1 -96.8 -999.0 dB, 0.5 .. 2.0 s, asleep 2.20 s FAIL
plate 100 40 44 72 lag 64: -17.0 -39.1 -96.8 -999.0 dB, 0.5 .. 2.0 s, asleep 2.20 s FAIL
plate 127 0 64 0 lag 0:  -44.5 dB at 4.5 s, -999.0 at 9.5 s, asleep 6.47 s FAIL
plate 127 0 64 0 lag 64: -44.6 dB at 4.5 s, -999.0 at 9.5 s, asleep 6.48 s FAIL
reverb peak -5.5 dB, the largest difference 52.4 dB under it FAIL   (the lag's bar, now 60 for all three effects)
the words test: fails to build (fx_host_pl_get / fx_host_pl_put undeclared)
```

At the landing, and the same at C:

```
plate 100 40 44 72 lag 0 and 64: -16.2 -31.7 -46.1 -59.5 dB, 0.5 .. 2.0 s, asleep 4.10 s ok
plate 127 0 64 0 lag 0 and 64:  -30.3 dB at 4.5 s, -56.0 at 9.5 s, asleep 19.39 s ok
reverb peak -5.5 dB, the largest difference 63.5 dB under it ok
words: 65,536 read as upstream's (0 differ), fields 10..31 round-trip (0 fail); every float writes as upstream's
       (0 differ), the error 4.79e-4 (2^-11 = 4.88e-4)
synth_test's reverb Insert 2 tail: the bus given back 4.21 s past the voice (2.3 s before)
```

`make test` 375, `make check` clean. The scenarios with a plate, `efx_test`, `slew_test` and `engine_slot_test` are
unchanged. The plan's review of the landing (Tasks 1–5) found nothing critical or important. It left two prose minors:
the floor's comment leaves out the rounding at the 2^−17 boundary, and the lag test's comment reads as if the chorus
and delay shared the half-float format (they share only its 60 dB bar).

## The unit

Unit 1 (F508) at 320 MHz, Bluetooth audio streaming to the A2+, `load_probe --song` for 60 s unless said otherwise.
Slot 2 (scratch) held `harborplate`: harbor with T1's kit's Insert 2 the plate at its defaults, every value written by
the score (`tools/demos/plate_load.py score`). Slots 4, 7 and 8 have the plate on FX II, a send. Every run reported no
crash, `clock boot sys 02`, rails `0B 1B now 0B 1B x0`, and no heals or fq trips. `ring … under` is a since-boot
counter, so each run's figure is its after-minus-before; the drops equal it in every run.

### The quick round (P, A, B, P)

| `aud all` mean (worst) | harbor + plate insert (2) | long_exp (4) | rainysunday (7) | waterdrum (8) |
|---|---|---|---|---|
| P first | 65.47 (108.7) | 71.26 (111.2) | 82.64 (116.1) · g10 d1 | 64.53 (101.5) |
| A | 67.97 (111.3) | 74.83 (118.2) | 85.73 (110.9) · g2 d1 | 69.88 (106.0) |
| B | 67.68 (110.2) | 74.49 (116.4) | 85.03 (119.0) · g6 d3 | 69.46 (104.5) |
| P last | 65.47 (108.8) | 71.26 (109.9) | 82.88 (115.3) · g9 d1; two more: 82.59 g5 d0, 82.65 g4 d0 | 64.54 (102.4) |
| **B − P** | **+2.21** | **+3.23** | **+2.27** | **+4.93** |

The session's spread (|P first − P last|, at least 0.2) was 0.2 / 0.2 / 0.24 / 0.2, so the round is judged. A was over
B on every song (+0.29 / +0.34 / +0.70 / +0.42), so B's codec stays. The plate's cost shows mostly in `fxj`, core 1's
sends (+5.4 to +6.7 on the three send songs), and on the insert in `synth1` (+1.9). The other songs had guard 0 and drops 0 on
every build. Rainysunday trips its guard on P too: P's four runs gave guard 4–10 and drops 0–1.

**Idle** (`plate_load.py idle`: 20 s of play, then 30 s read every 0.5 s with the profiler live at Stop). The floor
(the mean of `all` over the last 10 s) was P 23.64 / 23.65, B 24.00, A 24.47. The difference sits in `seq` (+0.42 B,
+0.76 A) and `fire`, code the landing does not touch, and in `fxj` (+0.5), while the kit's stage is at its asleep
floor (0.9–1.0) on every build. So it is code layout, not an awake plate (an awake insert plate and its ring cost
about 17 points). `all` reaches its floor 4.03 s after Stop on every build: the sends' tails on core 1 end then on P
and B alike, and they hide the insert. The insert's own stage (`drum`: the kit, its Insert 2 plate and its ring) is
back at its floor by 2.5 s on P and by 4.0 s on B, about 1.5 s later. The host's burst predicted 1.9 s. Between the
two, `all` is 7.2 points above the floor on P and 17.8 on B: about +10.6 points for about 1.5 s.

### The bit-identical round (B, C, B)

| | harbor (2) | rainysunday (7) |
|---|---|---|
| B | 68.82 (drum 10.08) | 85.16 · g8 d3 (fxj 31.43) |
| **C** | **67.95 (drum 9.39)** | **85.17 · g2 d1 (fxj 31.02)** |
| B again | 68.83 (drum 10.08) | 85.05 · g3 d1 (fxj 31.43) |

C wins 0.87 on the insert. On rainysunday the send's stage falls 0.41 but `all` ties (core 0 dominates there). The
plan's rule (under B on both songs; a tie kept only at no RAM and no stack cost) would not keep C, since it costs 16 B
of each stack. **The owner kept it** (2026-12-16). Midway through this round the owner also ruled that unit rounds
are A/B from now on, never A/B/A; this round was already running and is reported as run. No further candidate was
built.

### The settled runs

The plan's Task 9: `B408F75D` on the unit, the songs whole (from their scores, less 2 s), slot 3 for 60 s.

| | `aud all` mean (worst) | guard | drops / `ring … under` |
|---|---|---:|---:|
| rainysunday (7), 130 s | 84.31 (116.9) | 11 | **4** |
| long_exp (4), 126 s, three runs | 77.79 / 77.82 / 77.77 (115.0–116.8) | 0 | 0 |
| waterdrum (8), 155 s, two runs | 72.11 / 72.12 (113.0–113.2) | 0 | 0 |
| slot 3 (the owner's song), 60 s | 52.82 (92.1) | 0 | 0 |

Rainysunday tripped the plan's bar (P's highest, 1 drop) on its first run, and the run stopped there. That bar was P's
60 s figure against a 130 s run, so per minute it is 1.85 drops against P's 1, and the guard 5.1 against 4–10. P was
never run whole, so the figures cannot say how much of it is the plate. **The owner accepted rainysunday's drops** and
had the rest run. The whole songs read heavier than their first minute (long_exp 74.5 → 77.8, waterdrum 69.5 → 72.1
on the same code), so the later sections are where a song's load peaks. Repeats agreed within 0.05 points. The owner
then stopped the repeats ("if it will drop, it drops") and ruled that long runs are rare, not a landing's routine
step; 81's other plans no longer carry one.

### `main` on the unit

The merge's acceptance run passed, rainysunday's drops aside (as accepted above); its figures are in the workspace
memo (`FM1-HISTORY.md`, 2026-12-16). Rainysunday's load is core 0's: about 39 of `synth0`'s 48.7 points are the
hybrid's EP200 (held 9ths, ten voices, many steals), so its next lever is there, not in the plate.

## Decisions

- **B's codec over upstream's literal one**: the same bits, cheaper on the unit on every song.
- **C kept** on the owner's word: a clear win on an insert, a tie on a send, 1,724 B of flash and 16 B of each stack.
- **Rainysunday's drops accepted** (owner): 4 in its whole run on the settled build; P drops there too (0–1 a minute).
- **The floor stays upstream's 2^−17**: the plan's open question, answered
  by the default. At the longest setting a plate is awake about 19.4 s after a burst (6.5 s before).

## Not done, and why

- **The kernel in RAM** (record 70): out of line, `do_reverb` with the half-float codec is 3,884 B. Scaled from 66's
  measured 0.35 points a KB, the estimate is about 0.3 a KB, under 70's bar of 0.5. Not built; 70's ledger has the row.
- **A higher floor (2^−14, about −84 dB)**: about a third less awake time at the longest setting, but the words would
  no longer be upstream's. Not taken.
- **Upstream's `54cb5157`** (PR #82's dedup of the lag's writes): parked with PR #82 (81). **`2d9b824a`'s jet and deep
  half**: landing 6. **`size_fns.py`'s hunk**: this tree has no `efx_phaser`/`big_run` in COLD.
- **Further codegen candidates** after C (the spill the split leaves, `pl_get`'s zero test as a select): not built.
