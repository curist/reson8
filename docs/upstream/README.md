# Source provenance and upstream ports

Upstream sync was confirmed complete by the owner. See [source manifest](source-manifest.json)
for full import commits, original source trees and byte-verification counts. Reference tags preserve
`reference/loom-2026-11-15`, `reference/base-2026-11-15` and `reference/bsp-2026-11-15` histories.
LOOM history remains the main branch's ancestry; base/BSP histories are retained through their tags.
No files from the original working trees were changed.

All source components are tracked in this repository; `base/` and `base/bsp/` are ordinary directories.
Original RATED-320 documents are historical component records; this repository's AGENTS.md and build
instructions govern monorepo work. No remote publishing or device installation has been performed.

For future upstream ports, record source repository/SHA, path mapping, prerequisites, adaptations,
tests and adopted/skipped/deferred status. Upstream base paths map under `base/`; BSP paths map under
`base/bsp/`. Review gitlink changes separately. Do not merge unrelated upstream repository roots.

The standing record of that — what each upstream is currently compared to, and every round's taken and
skipped commits with their reasons — is [the upstream sync tracking page](SYNC.md). It moves; the manifest
and the reference tags are the 2026-11-15 snapshot and do not.

The reference tag dates are snapshot identifiers, not a claim that later upstream fixes are prohibited.
Upstream review markers initially follow the imported component fork records; advance them deliberately.
