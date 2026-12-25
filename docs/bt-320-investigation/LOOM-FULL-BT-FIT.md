# Current rated-320 LOOM: full Bluetooth size study

**Historical deb0810 measurements. The study branch has since been rebased;
see [BT-MIX-LATEST-NO303.md](BT-MIX-LATEST-NO303.md) for current f668949 budgets.**

2026-11-03. LOOM snapshot `deb0810` (includes CZ, noise, trio, wheel, phys).
Worktree: `fm1-loom/.worktrees/loom-bt-fit`, branch `bt-fit-study`.

## Conclusion

Full Bluetooth does not fit with every current fork addition intact. It
needs 75,248 fewer packed flash bytes, 23,364 fewer static RAM bytes, and
more pool space. Reducing undo alone cannot solve the flash shortage.

A concrete size-only cut combination passed the normal linker and firmware
checks with all Bluetooth options enabled. It excludes CZ and phys, returns
Jacquard to one pitch level, reduces undo from five to one, and moves only
kit rendering out of RAM. Synth rendering remains in RAM. This leaves just
1,620 flash bytes spare, so it is a tight starting point, not a comfortable
release budget or a claim that these are the only possible cuts.

No firmware was flashed. No cuts were made to the main rated-320 checkout.
The exclusion probe is not a finished product: renderer/preset exclusions
leave engine controls and saved engine numbers needing proper treatment.
Its package and ELF are explicitly named NONFLASHABLE.

## Measured budgets (bytes)

| Build | Packed image / 581564 | Data+bss / 98304 | RAMTEXT used / capacity | Pool used / capacity |
|---|---:|---:|---:|---:|
| Current fork, no BT | 571128 | 88672 | 73500 / 73728 | 289728 / 303104 |
| All BT, all fork additions | 656812 | 121668 | 73932 / 73728 | 299328 / 303104 |
| Cut CZ, extra pitch levels, undo 5→1, kit RAM rendering | 591120 | 93188 | 52940 / 53248 | 312696 / 323584 |
| Same cuts, also exclude phys | **579944** | **93188** | **52940 / 53248** | **307320 / 323584** |

Pool must retain at least 8192 bytes spare. The current no-BT build has
13376 free (5184 beyond the reserve). Full BT has 3776 free, missing the
reserve by 4416. The final cut probe has 16264 free (8072 beyond reserve),
5116 static RAM bytes free, and 308 RAMTEXT bytes free.

The first two oversized BT rows were measured with a deliberately enlarged,
overlapping diagnostic linker map, only to obtain packed image and actual
section sizes. They are not valid hardware images. The final row used the
normal physical memory map and passed all build checks.

## Full Bluetooth configuration and base

All measured full-BT configurations retain:

```
ble = true
ble_stack = "own"
ble_pairing = true
ble_central = true
bt_audio = true
```

CPU1, USB audio input, USB MIDI host, backup/restore and the existing resource
layout remain enabled. USB audio output remains disabled as in the current
fork. No clock or supply writes were added. MIDI-only measurements were
stopped at the owner's request and are not part of this recommendation.

Base is the pinned rated-320 `569b5ea`, BSP `cd76d43` unchanged, plus the
working POC's A2+ endpoint selection and fixed-level Bluetooth routing patch
(`bt-poc.patch`). The base patch is local to this worktree's submodule.

## The useful cuts and reallocations

### Five undo levels

Each undo stage is 2544 bytes. Five→one saves exactly 10176 static RAM bytes,
with almost no flash benefit. Full BT would still be 13188 bytes over static
RAM after that cut alone. The probe leaves one stage in static RAM.

### Bluetooth packet queue relocation

The unchanged-capacity Bluetooth media queue `bp_mq` is 13368 bytes. Defining
`BP_MQ_ATTR` as `PLAT_POOL` moves it from bss to pool without reducing packet
capacity or removing a Bluetooth function. Together with one undo stage,
this nearly fixes static RAM even before excluding CZ, but the pool then
needs 17784 more bytes to retain its reserve. Relocation does not create RAM.

### RAM rendering optimization

The probe removes `drumline_render` from RAM placement, keeps
`synth_render_on`/`eng_run` there, and reduces `ramtext_extra` from 40960 to
20480. This gives the pool 20480 bytes back, enough for the packet queue.
The master processing/note-start RAM placement and CPU1 remain.

Tradeoff: drum rendering runs through flash/cache again. Timing and dropout
behavior need hardware profiling. Returning *all* synth/kit rendering to
flash was also explored but was not a flash-size win: boot packing compresses
RAM-resident code, so a smaller RAM allocation can mean a larger flash image.

### Jacquard's extra pitch levels

WT currently occupies 71424 flash bytes: 9 tables × 16 frames × 496 bytes.
Keeping only the original 256-sample level reduces its raw data to 36864
bytes, freeing 34560 bytes before code/packing effects. The probe keeps all
nine tables, all sixteen frames, and the scan envelope; it removes only the
four shorter band-limited levels. High-note aliasing protection is lost.

This is one of the largest optional fork additions. It does not consume
static RAM, so it cannot fix the bss shortage by itself.

### Recent engines

CZ is the largest recent addition. Its introduction recorded +44964 image
bytes and +9512 static RAM bytes, including integration. Those are historical
commit measurements, not an exact current removal delta: later engines share
tables and per-voice state. Current `meng_v` is 4096 bytes shared by the new
engines, and `cz_defs_` alone is 3296 bytes.

The measured CZ exclusion removes the renderer/envelope state, tone/name
references and 64 factory presets, and removes CZ from the shared voice union.
Remaining engine labels must be handled in a real implementation.

Other recorded introduction costs (context-dependent, not additive promises):

| Fork engine | Image increase | Other notable cost |
|---|---:|---|
| noise | 3832 | shared helper/table refactor included |
| trio | 4384 | 72 bss bytes at introduction |
| wheel | 5504 | 856 bss bytes at introduction |
| phys | 11436 | 5376 pool bytes, sharing cane's four slots |

After the CZ/pitch/undo/kit changes, flash was still 9556 bytes too large.
Excluding phys's renderer and nine presets, and removing its larger member
from cane's line-slot union, reduced that candidate by 11176 packed image
bytes and 5376 pool bytes. Noise, trio and wheel remain.

Large type was already removed in `b67a9b5` (26156 bytes at that point).
It cannot be counted again as a future saving. Tempo, undo shortcuts and UI
refactors are small compared with the 75 KB flash deficit; they are poor
first cuts. Flash project slots and sample-bank capacity are separate from
SRAM budgets; reducing them does not fix static RAM and would require a
deliberate flash-layout redesign to extend the app slot.

## Validation, artifacts and next step

- Logs: `01-baseline.log`, `02-full-bt-undo5.log` (normal linker failure),
  `03-full-bt-diagnostic.log`, `07-cut-cz-pitch-undo4-kit-ram.log`, and
  `08-cut-cz-phys-pitch-undo4-kit-ram.log`.
- Final cut probe: normal map; image, pool reserve, own-stack linkage,
  RAMTEXT no-call closure, register-access and soft-double checks passed.
- No host behavioral suite or hardware tests were run on the exclusion
  probe. Missing engines remain selectable in this size-only probe, so it
  must not be installed. This is evidence of budget feasibility, not a
  completed removal implementation.
- `06-...` is an exploratory all-rendering-in-flash probe. Its remaining CZ
  name reference retained CZ rodata; do not use it as a clean CZ removal
  comparison. `07` and `08` remove that reference too.
- Source snapshots for each cut probe are under the matching `*-sources/`
  directory. `measure_cut_candidate.py` restores edited source afterward.
  App source is restored; only `ble = true` remains selected in the worktree.
- The actual remaining base change includes the POC patch and an opt-in
  diagnostic build helper. The helper is inactive unless
  `FM1B_SIZE_STUDY=1`; never flash any diagnostic output.

Choose the musical tradeoffs before implementation. The measured CZ+phys
combination is one way to make full BT fit; it is not a required selection.
If chosen, finish engine visibility/project compatibility, add appropriate
behavioral checks, establish more flash headroom, and profile kit rendering
and simultaneous MIDI/audio on both units before considering a release.

The older startup-crash question also remains open: this study only measures
LOOM's budgets, not its runtime Bluetooth stability. The successful standalone
POC used newer base/BSP revisions than October 27, but the Bluetooth stack,
BLE startup and BSP RF/calibration sources themselves were unchanged between
those pinned revisions. There is no identified intervening BT startup fix.
