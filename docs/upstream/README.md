# Source provenance and upstream ports

Upstream sync was confirmed complete by the owner. See [source manifest](source-manifest.json)
for full import commits, original source trees and byte-verification counts. Reference tags preserve
`reference/loom-2026-11-15`, `reference/base-2026-11-15` and `reference/bsp-2026-11-15` histories.
LOOM history remains the main branch's ancestry; base/BSP histories are retained through their tags.
No files from the original working trees were changed.

All source components are tracked in this repository; `base/` and `base/bsp/` are ordinary directories.
Upstream base paths map under `base/`; BSP paths map under `base/bsp/`. Review gitlink changes separately. Do not merge
unrelated upstream repository roots. A port's commit gives the source SHA, path mapping, adaptations and tests.

[Upstream sync](SYNC.md) says how far each upstream has been read, how a round is run, what we change on top and what we
left out. It moves; the manifest and the reference tags are the 2026-11-15 snapshot and do not.

The reference tag dates are snapshot identifiers, not a claim that later upstream fixes are prohibited.
Upstream review markers initially follow the imported component fork records; advance them deliberately.
