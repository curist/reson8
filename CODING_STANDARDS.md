# Coding standards

The rules code in RESON-8 follows. A reviewer checks a change against them; a
rule is a defect class an author must avoid, not an aspiration.

## Platform and resources

- The bootloader owns clocks and core voltages. Firmware raises neither; it
  keeps fm1-base's power setup exception (the 1.3 V supply on its DC-DC, VDDIO
  3.2 V, the radio's 1.2 V regulator automatic) and no clock write.
- Prefer static allocation and specialised audio loops. Share a kernel only
  where a demonstrated need exists.
- A sample loop fits the 16 registers: past that, cut it into passes where
  the fewest values cross, never inside a feedback path
  ([performance](docs/performance.md) has the rules and how to check them).
- A "since when" millisecond stamp with 0 for none is `ms_stamp`'s, never the
  clock ORed with 1, which can be 1 ms ahead. `tools/lint_ms_stamp.py`
  enforces it; a waiver names the reason on its line.
- A millisecond deadline with 0 for none is compared signed (`until - now`),
  never `now < until`, and cleared in a pass that runs every frame once it has
  passed: signed alone turns over after 24.8 days (`pages/state.c` `to_come`).
  `tools/lint_deadline.py` enforces it in `app/`; a waiver names the reason on
  its line.

## Checks and tests

- When a mistake turns up in more than one place, fix every instance and then
  add a lint rule (`make lint`, run by `make check`) so a new instance fails
  the build. Legitimate exceptions say why at the site; the rule says what
  failed and when.
- A new lint rule or test fixture is shown to fail on the old code before the
  fix lands, then pass after it. A fixture that already passes on the old code
  pins nothing.
- A check that cannot evaluate its own condition fails loudly rather than
  skipping or passing. Its harness sets up the state so its rule is the only
  thing that can make the run fail.
- `make test` checks the code; a survey of the content (every demo song
  through today's engine) is an opt-in target, and a change that can move
  its answer runs it before landing. A change to `tools/demos/`,
  `tools/presets/` or `app/dsp/fixq.h` runs `make lint-headroom` (and
  `make lint-demos`). The worst cases stay in `make test`: a song that sets
  a kind's largest peak joins them (`tests/host/headroom_test.sh`'s `WORST`).

## Sequencer and editors

- A pattern write takes its pattern from the edit gate (`pat_edit`), never from
  the display accessors (`cur_pat`, `tpat`): the display shows what a stopped
  track last played, and an edit written through it lands in a pattern the
  track is not playing. `tools/lint_pattern_none.py` enforces it; a waiver
  names the reason on its line.
- A bar's length comes from `bar_now` and `bar_steps`, never from 16: the
  project's time signature sets it. `tools/lint_seq_clock.py` rule (d) enforces
  it for `seq.c`; a waiver names why the figure is 16 in every meter.

## Screen colors

- A step's cell takes the ink of its labels and marks from its own fill
  (`cell_ink`), never a dim ink chosen for the ground. Its labels hold 4.5:1
  against that fill in every theme, its marks 3:1. Red on a colored cell and
  Throws' lit lamps have a line of the ground beside them (a step held while it
  is recorded has it outside only).
- The faint ink is for shapes, never for text. `tools/lint_contrast.py`
  enforces both rules; an exception says why on its line.

## Names on the screen

- A name shown on the screen or said by the reader is packed: a table is
  `NAMES`, one name `NM(id)` or `T(id)` (`app/names.h`), and it is passed on as
  a `text_t`. Code that reads it by the character takes it through `txt()`,
  into a buffer of its own, and keeps no pointer to that buffer. Two packed
  names compare with `s_eq`, never with `==`, unless both are an `NM()`.
- Nothing on the audio path asks for a text: a kernel tests a number or a bit,
  never a name. The simulator stops there.
- A buffer a name goes into holds the longest one of its table.
  `tests/scenarios/longnames.xy` shows each table's longest under the
  sanitizers; a new page or list joins it.

## Comments

- A comment stays true to the code. A rename, move, or behaviour change updates
  every comment it made stale in the same change.

## Maintaining this file

A rule enters this file only when a defect class appeared in a review finding
that was fixed, a fix commit, or a cleanup across the codebase, and no check
already enforces it. State the rule as a condition that stays true as the code
changes; leave out commands and anything a linter, type checker, or CI check
enforces.
