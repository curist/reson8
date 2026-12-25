# SPDX-License-Identifier: MPL-2.0
"""Our own pages ask no outside host for anything they load, and the emulator's fonts are the bundled ones.

fm1-base's 61ab59e bundled Barlow for its pages (`base/web/fonts/`) and its `base/tests/outside_hosts_test.py` keeps
those pages so; this tree's page (`app/web/emu/index.html`) loaded `fonts.googleapis.com` until the 2026-11-27
close-out. Three things are checked, and none of them parses CSS:

  1. **our sources** (`app/web/**`), through fm1-base's own analysis (`outside()`, its host list, its `selftest()`),
     with the emulator's page and worklet required so an empty tree cannot pass;
  2. **the page's fonts link** -- every page that names a font links `../fonts/fonts.css` (the build puts the tree
     beside `build/emu/`);
  3. **the bundled tree by its bytes** (`FONTS_SHA`): `base/web/fonts/` is fm1-base's, vendored unmodified, so its
     stylesheet and the four files it names are pinned instead of parsed. A CSS-level check of a file this tree does
     not own is a parser and then its blind spots -- a commented-out `url()`, an escaped space, a `local()` fallback
     ahead of a remote source: each one was a version of this guard, and each was wrong. A pin has no blind spots: any
     edit at all is a finding, and a re-vendor that legitimately changes the tree updates the pins in its own commit,
     where the change is visible.

The built page is not scanned: it is these sources with `{{NAME}}`/`{{PANEL_JS}}` substituted, and its fonts are that
pinned tree, so it cannot name a host they do not.

    python3 tests/host/outside_hosts_test.py
"""
import hashlib
import importlib.util
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BASE_TEST = ROOT / "base" / "tests" / "outside_hosts_test.py"
SCAN = ROOT / "app" / "web"
FONTS = ROOT / "base" / "web" / "fonts"
EXT = {".html", ".htm", ".css", ".js", ".mjs", ".svg"}
# the emulator's own page and worklet: the tree must have them, or the scan would pass on nothing
REQUIRED = ["app/web/emu/index.html", "app/web/emu/worklet.js"]
HREF = "../fonts/fonts.css"
# fm1-base's bundled fonts, as vendored on 2026-11-27 (`base/web/fonts`, commit 61ab59e, unmodified): the stylesheet
# and the four weights the emulator's page uses. A re-vendor that changes them updates this table in its own commit.
FONTS_SHA = {
    "fonts.css": "70b58c0dbe1eabd799dce9778a1c57556d2c0fc92761cde60a86919bf625441b",
    "Barlow-400.woff2": "7a686e76312866b7d506c103e51a829d4c96a0b4576835128d3b7b53801c095a",
    "Barlow-600.woff2": "488b58098126c00b8fa77f4d58b0a4bc982e81e4c83323c1a73d9f1a67c15971",
    "BarlowSemiCondensed-600.woff2": "6850e108c9e552f6f6e5fbce8aabee3eea301936a9198fb470626beda8c203c0",
    "BarlowSemiCondensed-700.woff2": "bc8aadf92982fed8deaee6118c0c301fe3c0cf2890d168c6881de95bf80abcf7",
}


def base_analysis():
    """fm1-base's module (outside(), its host list, selftest()), from its file without running its main()"""
    spec = importlib.util.spec_from_file_location("fm1base_outside_hosts", BASE_TEST)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def fonts_bad():
    """The bundled tree must be the vendored bytes, and each one must be there."""
    bad = []
    for name, sha in FONTS_SHA.items():
        f = FONTS / name
        if not f.is_file():
            bad.append(f"{f.relative_to(ROOT)}: the bundled fonts are missing")
            continue
        got = hashlib.sha256(f.read_bytes()).hexdigest()
        if got != sha:
            bad.append(f"{f.relative_to(ROOT)}: changed from the vendored file (sha256 {got[:12]}…), which is "
                       f"fm1-base's and unmodified: an edit here is a review, and a re-vendor updates FONTS_SHA")
    return bad


def pages_bad():
    """Each page that names a font links the bundled stylesheet (the build puts the tree beside build/emu/)."""
    bad = []
    for page in sorted(SCAN.glob("*/index.html")):
        text = page.read_text(encoding="utf-8")
        if not re.search(r"font-family|font:", text):
            continue
        if re.findall(r"<link[^>]*href=\"([^\"]*fonts\.css)\"", text) != [HREF]:
            bad.append(f"{page.relative_to(ROOT)}: wants <link rel=stylesheet href={HREF}>")
    return bad


def main():
    mod = base_analysis()
    mod.selftest()                       # the analysis finds what it should, before it is believed about our files
    bad, n = [], 0
    for p in sorted(SCAN.rglob("*")):
        if p.suffix.lower() not in EXT or not p.is_file():
            continue
        n += 1
        for line, what in mod.outside(p, p.read_text(encoding="utf-8", errors="replace")):
            bad.append(f"{p.relative_to(ROOT)}:{line}: loads {what}")
    for r in REQUIRED:
        if not (ROOT / r).is_file():
            bad.append(f"{r}: the emulator's own page or worklet is gone (an empty scan is not a clean one)")
    bad += pages_bad()
    bad += fonts_bad()
    if bad:
        print("\n".join(bad))
        print(f"FAIL: {len(bad)} finding(s): a page of ours loads an outside host, a bundled font is changed or gone")
        return 1
    print(f"ok: {n} web files of ours (the emulator's page and worklet among them), no load from an outside host, "
          f"the bundled fonts as vendored ({len(FONTS_SHA)} files pinned)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
