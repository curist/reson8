"""Validate monorepo source boundaries and recorded import provenance."""
import json
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
manifest = json.loads((root / 'docs/upstream/source-manifest.json').read_text())
index = subprocess.check_output(['git', 'ls-files', '--stage'], cwd=root, text=True)
assert not any(row.startswith('160000 ') for row in index.splitlines()), 'source gitlink remains'
for prefix in ('', 'base', 'base/bsp'):
    folder = root / prefix
    assert not (folder / '.gitmodules').exists(), f'submodule declaration at {prefix}'
    if prefix:
        assert not (folder / '.git').exists(), f'nested git metadata at {prefix}'
for rel in ('app/app.c', 'base/tools/build.py', 'base/bsp/loader/ldr_core.c'):
    assert (root / rel).is_file(), f'missing source: {rel}'
for component in ('loom', 'base', 'bsp'):
    sha = manifest['components'][component]['commit']
    assert len(sha) == 40 and all(c in '0123456789abcdef' for c in sha)
print('Monorepo sources and recorded import revisions OK; no submodules.')
