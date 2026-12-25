<!-- SPDX-License-Identifier: MPL-2.0 -->
# The cheap-tails spike: what a released note costs, and why it is not the lever

Record, 2026-11-19. Measured on unit 1, 320 MHz, RESON-8's `main`-era build (`app/build/loom.fwsc`, built from
`46f0271`). Design: the spike design. Branch
`tail-cpu-probe` (parked, never merged).

**Verdict: closed.** A released note costs **3.1–3.5 %** of the audio budget, and the two hybrid
levers cut **9–18 % of that** — **2–5 points for eight tails** against the 24–28 they cost. That is not the
difference between the pool working and not; **the voice state cut is**, and it is where the work goes next.

## 1. Rung 0: what a released note costs today

The case: `tools/measure_load.sh --only releases`. Eight keys held on T1 (the pad), T3's and T4's four-note chords
struck from steps one every eighth (T3 steps 0/4/8/12, T4 2/6/10/14) with a full-step gate, the pad re-held after
`PLAY` and again per tempo, and the playing read a sampling pass over a bar. `(gap load − pads load) / (fewest voices −
the pad's own playing count)`.

120 bpm, `--tempos 120`, unit 1:

| preset (set) | release cost a note | pad alone while playing | samples `load%/voices` | gaps | steals / guard / drops |
|---|---|---|---|---|---|
| `grand` (piano) | **3.07 %** | `8..8 [8,8,8,8]` | `56/15 55/15 58/15 57/15 58/15` | 5 of 5 | 0 / 0 / 0 |
| `flute` | **3.38 %** | `8..8` | `70/16 71/16 71/16 71/16 71/16` | 5 of 5 | 0 / 0 / 0 |
| `trumpet` | **3.50 %** | `8..8` | `74/16 73/16 74/16 74/16 72/16` | 5 of 5 | 0 / 0 / 0 |
| `violin` | **3.50 %** | `8..8` | `76/16 76/16 77/16 76/16 75/16` | 5 of 5 | 0 / 0 / 0 |
| `nylon` (guitar) | refused: the pad alone reads `0..1` — a plucked set's held voice dies at once | | | | |
| `bass` | refused: pad alone `6..7`; the stopped baseline read `8` then `7` | | | | |
| `reed` (pulse) | **not measurable** by this method (its ~0.1 s release ends inside any read's settle) | `8..8` | `30/8 31/12 30/8 32/12 31/12 31/12` | — | — |
| `e-piano` (PM) | no row: `preset()` never reached the PM sound list (it stayed on the Engine page) | | | | |

Four runs of `grand` gave 2.86 / 3.00 / 3.07 / 3.14 — the loads are whole percent, and the method's own band is wider
than that (§5).

**Eight released notes therefore cost ~24–28 points of load** on top of the eight held ones.

## 2. The levers, ranked on the host (Task 2)

Instructions a sample in the first 100 ms after note-off (`tests/host/hybrid_prof.c`, `--switches`), deterministic to
±1 instruction over five repeat runs:

| set | base | `TAIL_K=8` | `TAIL_K=6` | `TAIL_K=4` | `TAIL_NOBEAT=1` |
|---|---|---|---|---|---|
| piano | 146 | −2.1 % | −6.2 % | **−8.9 %** | −8.2 % |
| guitar | 124 | +0.8 % | +0.8 % | −3.2 % | −6.5 % |
| bass | 134 | +0.7 % | −0.7 % | −5.2 % | −7.5 % |
| flute | 190 | −6.8 % | −12.1 % | **−17.9 %** | +1.6 % |
| trumpet | 207 | −6.3 % | −11.1 % | **−16.4 %** | +1.9 % |
| violin | 196 | −6.6 % | −11.7 % | **−17.3 %** | +2.0 % |

Two signals: **`TAIL_K=4` is the CPU lever** (5–18 %); `K=8` earns nothing on the keyed sets. **`TAIL_NOBEAT` pays only
on the keyed sets** — the held ones pay ~2 % of bookkeeping for a beating loop they never enter (`nb` is 0).

## 3. What that buys, in the unit's own units

The host change applied to the measured cost per released note:

| lever | per released note | eight released notes |
|---|---|---|
| `TAIL_K=4` | 0.27 pp (piano) – 0.61 pp (violin) | **2.2 – 4.9 pp** |
| `TAIL_K=8` | 0.06 – 0.23 pp | 0.5 – 1.9 pp |
| `TAIL_NOBEAT` | 0.25 pp, keyed sets only | 2.0 pp (keyed); nothing on the held sets |

So eight tails at **24–28 pp** become **~20–24 pp** with `TAIL_K=4` (plus `TAIL_NOBEAT` on the keyed sets). The levers
are real, and they are not the deciding factor. **The RAM side is**: a tail is 2,292 B today; a `HYB_TAILK=4` type
saves 528 B of it before the state cut and more after, and the state cut pays sixteen times over.

## 4. What the spike found that the design did not predict

1. **`PLAY` lets live keys go.** Eight keys held, 8 voices on the stopped page; the samples right after the transport
   started read 4, 7, 3, 5, 5, 1. The pad must go down *after* the transport starts.
2. **A piano's held voice still decays**, and a plucked set's dies at once (`nylon`'s pad alone reads `0..1`). One hold
   cannot serve several tempos, and a plucked set cannot be its own pad at all: **rung 0's pad has to be a sustaining
   preset while the strikes are the set under test.**
3. **Four strikes a bar do not overlap** at a tail of ~0.5–1 s (`40/10 40/10 37/10 39/10 35/8 37/8` — a divisor of 2);
   eight a bar does.
4. **With autosave on, the run can save its scratch project into a free slot.** The Setup list's autosave row was not
   reachable from the harness (SELECT turns do not move that list from its last row), so the case warns loudly instead
   of pretending; the owner waived the store backup, and unit 1's store did change (20,897 → 20,883 B, 16 of 57 parts
   either way). **Turning that row is itself a write** (`ui.c A_AUTOSAVE`: `save_project(proj_slot)` at once, so
   `ALGO +1` would set autosave ON and save) — the guard is read-only for that reason.
5. `preset()` cannot reach the PM sound list from the Engine page, so PM's row was not produced (it is "not measurable"
   anyway).

## 5. How firm the figure is

The Status line counts gated and released voices alike, so a pass's minimum cannot say whether the last voice is the
pad's or a released one: 8 pad + 7 released gives 3.00 %, 7 pad + 8 released gives 2.625 %. **The rung-0 row is an
estimate within ~±0.4 pp.** The pad-only control pass (the strikes' steps emptied, the pad re-held, the same sampling
run) verifies the pad's eight in the playing condition, which is as far as the Status page allows. Per-voice state
(T1 held, T3/T4 gated and released) would firm it, and the Debug page does not publish it.

## 6. Decisions

1. **The spike closes here.** No further levers built, no blind round run: the CPU question was read first, and the
   answer does not justify the ear's time.
2. **Nothing lands from `tail-cpu-probe`.** The branch parks; it never merges as it is. `TAIL_K`/`TAIL_NOBEAT` stay off
   by default in it.
3. **If a CPU saving is ever wanted for today's releases without a pool**, `TAIL_K=4` is the lever and §2/§3 are its
   numbers — as its own reviewed change, not as part of this branch.
4. **The tail pool's remaining gate is the voice state cut alone.** Its CPU account is now read: a tail costs what §1
   says, and the ladder's rungs (the tail-only path, the half rate) are still open if the pool is ever started.
5. **The work goes to the voice state shrink** — option A of
   [25-hybrid-voice-capacity](25-hybrid-voice-capacity.md), bit-identical, plan
   2026-11-19-hyb-voice-state-cut.

## 7. The unit

Unit 1 was running fm1-loom (`FM-1_1000`, port `LOOM-8 FM-1`); RESON-8's `main`-era build was flashed over it for these
runs and unit 2's newest store backup (2026-11-19T07:35Z, `R8BK`) was restored onto it. The log read `no crash recorded`,
`clock boot sys 02 mux 000001C1 fix 0`, `rails boot 0B 1B now 0B 1B x0`, `power boot FB 44 A5 C0 fix 0` — the
soft-reset signature the workspace memo expects. The way back to LOOM is `../fm1-loom/app/build/loom.fwsc` (or a newer
LOOM package) through `base/tools/fm1_install.py`. The install story belongs in the workspace's `AGENTS.md` and
`FM1-HISTORY.md`, not here.
