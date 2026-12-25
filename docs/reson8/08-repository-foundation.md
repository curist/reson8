# Step 0 — One repository, three source lineages

Owner refinement: RESON-8, fm1-base and felucca-bsp should be ordinary tracked source in one new
repository, with no Git submodules required for checkout/build. This is the first implementation
milestone, ahead of subtraction. The new Git repository and docs scaffold have been created.
The owner confirmed upstream sync complete; source import and reference tagging are now done.
See `../upstream/source-manifest.json` for the selected revisions and verification report for setup results.

## Recommendation

Preserve the current directory layout initially:

```text
reson8/
  app/                  LOOM-derived application
  base/                 vendored fm1-base source
    bsp/                vendored felucca-bsp source
  tools/
  tests/
  docs/upstream/         source manifest and port ledger
```

One clone, one working tree, one commit can update a platform API and all its callers atomically.
Keep component boundaries in source organization; they need not be separate repositories. Avoid a
simultaneous directory rename, dependency upgrade or synthesis change during conversion.

Import the **local modified component revisions**, not clean upstream replacements. At inspection,
base was `679f2cc380f49191b63558b99b3dcddfc67b285b`, BSP
`072aabbfd0e2dfde493f8c5e08c44340a25ff792`. Revalidate those revisions and dirty state at execution.
Preserve all rated-clock, ring, power, loader and resource fixes in the selected reference. Keep
original repos/history available, with immutable reference tags/SHAs; a moving branch is insufficient.

## History and upstream integration

Recommend a vendor import with provenance and explicit porting, rather than a permanent automatic
subtree-sync mechanism. Preserve LOOM history in the new fork where practical, replace its base gitlink
with ordinary files in an isolated commit, then replace the nested BSP gitlink with ordinary files.
Do not copy nested `.git` files/directories or old submodule declarations into the tracked vendor trees.
Archive original component histories separately and optionally fetch them into named reference refs
in the new repo. Record original commit hashes in the manifest and port commits.

This does **not** make every upstream commit directly cherry-pickable. Upstream base paths are rooted
at its repository root, while ours live under `base/`; BSP paths need `base/bsp/`. Upstream commits
changing submodule pointers also require explicit component decisions. A plain cherry-pick can target
the wrong paths, fail, or carry unwanted changes.

Routine update workflow:

1. Fetch/inspect the appropriate upstream history in named remotes or separate read-only reference
   clones; do not merge its entire branch into RESON-8 automatically.
2. Select a fix/feature and inspect prerequisite commits and API/resource/layout effects.
3. Port manually or apply a reviewed patch with the appropriate directory prefix. Base patches touching
   its `bsp` gitlink and `.gitmodules` need explicit exclusion/translation; handle BSP source separately.
4. Commit atomically across components when necessary. Include `Upstream-Repo`, `Upstream-Commit`,
   destination paths, adaptations, dependency decisions and validation in the port record.
5. Advance a per-component last-reviewed upstream marker and record adopted/skipped/deferred commits.
   A reviewed marker is different from a claim that the entire upstream tree matches the vendor tree.

If direct cherry-picking becomes frequent enough to justify tooling, trial prefix-rewritten upstream
history on a disposable branch: then paths match, but commit hashes change and original-to-rewritten
mapping must be preserved. Do not introduce that machinery in Step 0. Git subtree is an alternative
for regular whole-tree synchronization; nested vendoring plus substantial local divergence makes it
less attractive than reviewed ports here. No new Git tooling dependency is required.

## Repository evidence and setup hazards

* Root `.gitmodules` currently points base at a machine-local absolute path. `base/.gitmodules` declares
  BSP separately. Removing only the first submodule leaves the second unresolved.
* `Makefile:39-48` setup explicitly configures local submodule URLs and initializes both levels. Replace
  that setup with tracked-source validation; normal cloning must need no `--recurse-submodules`.
* `build.sh:45` checks for the base build script and recommends submodule initialization on failure.
  Change the diagnostic/setup contract in the new repo; keep its relative source lookup intact.
* `base/tools/build.py:266` resolves BSP under base, so preserving layout minimizes build risk.
* `base/tools/build.py:1634-1646` reads app and base Git HEAD for package provenance. In a monorepo both
  resolve to the monorepo HEAD; that is valid build identity, but must not be reported as an original
  upstream base revision. Resolve component provenance from the source manifest instead.
* `tools/gen_build.py` hashes selected source paths, omitting `base/bt/`. Single-repo commits improve
  traceability, but do not repair this hash coverage. Audit every compiled source/config/resource
  contribution so a platform/radio change cannot leave a misleading unchanged firmware build number.
* Carry component licenses, notices, credits and asset provenance. Vendoring does not change licensing.
  Toolchain/SDK binaries, generated builds, device backups and private sound assets need their existing
  treatment; “one repo” does not mean committing all local environment files.

## Build approach

Follow LOOM rated-320: native pi32v2 LLVM compiler/linker, with existing AC79 SDK packaging assets
and Python/font tooling. No JieLi compiler/Docker fallback. Make provides build/test/flash entry
points with helper scripts under tools/. See `09-build-policy.md`. SDK removal is not required;
preserve the known packaging behavior during repository conversion.

## Deliverables, gates and rollback

**Inputs:** owner-selected resolved working LOOM baseline; actual local base/BSP snapshots and their
upstream anchors; toolchain/SDK manifest; clean reference build and host fixtures.

**Deliverables:** separate single-repo checkout, retained source layout, no nested Git metadata/gitlinks,
source/provenance and local-patch ledger, working build/setup/docs, upstream-port procedure. Keep this
structural conversion separate from engine subtraction, new identity/storage changes and DSP work.

**Acceptance:** a fresh ordinary clone contains all required source without recursive initialization;
no source gitlinks remain; same selected platform behavior and deterministic event/PCM fixtures;
firmware/host build and relevant tests pass using existing local toolchain/SDK; linked size/map delta
explained; source/package provenance identifies actual monorepo content. Allow intentional branding
or provenance string changes, but do not claim byte-identical firmware if build identity changes.
No clock/supply policy regression. No hardware install required solely to create the repository.

**Rollback:** leave original repos and fixed refs intact; revert the isolated vendor/setup commits or
recreate the new checkout from the selected source. Do not modify the working LOOM repo in place.
After Step 0 passes, begin subsystem subtraction with the minimum working system invariant.
