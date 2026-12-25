# Archived Bluetooth 320 MHz investigation

The `fm1-base-bt-320` and `loom-bt-fit` worktrees were removed after the working
Bluetooth changes were adopted onto rated-320. Reports and the CPU summary are
committed here. These are historical measurements, not current-build size estimates.

The local, untracked `evidence.tar.gz` preserves both investigation directories, including scripts,
source snapshots, build logs, diagnostic binaries, tracked-change patches and
the untracked CPU profiler header (525 archive entries). Directory `poc` is the
standalone Bluetooth/CPU study; `fit` is the LOOM size study.
Raw CPU JSON files in `cpu-results/` are also local and untracked.

Many archived size-study binaries are explicitly NONFLASHABLE. They are evidence,
not installation packages. Paths inside historical reports may refer to the
removed worktrees; equivalent evidence is in the archive.

Key reports:

- [CPU measurements](BT-CPU-RESULTS.md) and [summary table](cpu-results/SUMMARY.md)
- [Latest no-303 comparison](BT-MIX-LATEST-NO303.md)
- [Earlier option comparison](BT-MIX-OPTIONS.md)
- [Original full-BT fit study](LOOM-FULL-BT-FIT.md)
- [Later 909/noise cut study](BT-909-NOISE.md)
