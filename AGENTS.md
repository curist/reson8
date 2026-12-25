# RESON-8 working agreement

One product: the application, fm1-base and felucca-bsp in one monorepo, no submodules. This file holds the **rules**;
it does not hold status. [The docs](docs/README.md) say what is true of the code now, and a change that makes a page
wrong fixes it in the same commit; they are not a log, so records of how a change went stay in its commits. What is open
is [open work](docs/open-work.md): remove an item when it is done. Comments also cite
`docs/superpowers/`, the workspace memo (`../AGENTS.md`), `../FM1-HISTORY.md` and commits from before this
repository's first: those are the maintainer's private records and are not published. Before writing or reviewing code, read
[CODING_STANDARDS.md](CODING_STANDARDS.md). Update the standards when a change establishes or retires a rule.
Session and task ledgers stay out of this file too.

## Rules

- **Paths and provenance:** keep `app/`, `base/` and `base/bsp/`; keep upstream provenance, local changes,
  component licenses and original histories/references.
- **Milestones:** one reviewable change each — repository conversion, subsystem subtraction, DSP, packaging. Keep a
  minimum working system at every subtraction checkpoint: hybrid/audio, sequencing, MIDI, core UI, P-locks, project
  save/load.
- **Reduction:** say which of source, linked firmware/RAM, or runtime efficiency a change reduces. Never claim
  hardware performance from host timing or instruction measurements.
- **Code:** prefer static allocation and specialised audio loops; shared kernels only for a demonstrated need.
- **Platform:** RESON-8 is one product — vendor base/BSP together, preserve their structure and proven behaviour, and
  don't make deep platform pruning a milestone; targeted changes only where RESON-8 clearly benefits. Flash layout is
  its own design topic: one map, contiguous sections, boot/update/calibration/identity contracts verified (11); don't
  change it without a migration/recovery review.
- **Hardware:** the bootloader owns clocks and core voltages — raise neither; keep fm1-base's power setup exception
  and the proven audio scheduling. Native pi32v2 LLVM is the only compiler/linker (no JieLi compiler, no Docker
  fallback); the AC79 SDK packaging inputs and validation stay.
- **Recurring failures:** when a mistake turns up in more than one place, fix every instance and then make it a lint
  rule (`make lint`, which `make check` runs), so a new instance fails the build. Legitimate exceptions say why where they
  are; the rule says what failed and when.
- **Build and ops:** Make for build/test/flash, helper implementations in `tools/`; reuse the local LLVM, SDK and
  Python assets. Every build output goes under the repository's `build/` (the app's in `build/app/`), never under
  `app/`, so the sources stay small enough to search.
- **Upstream:** port with source SHAs, path mappings, adaptations and verification in the commits. `docs/upstream/SYNC.md`
  holds how far each upstream is read, how a round runs, what we carry on top and what we left out; every change to it
  includes a tidy-up pass over the page, so it never becomes a log. The old per-repository submodule/merge instructions don't apply to this monorepo. No
  publishing, upstream PRs or device installation without an explicit task.
