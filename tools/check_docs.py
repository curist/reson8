"""Check repository-local Markdown links and images without external dependencies.

A link whose target is missing is one error; a link whose target is an empty file is another (a zero-byte PNG is not a
screenshot). Markdown links and the manual's own `<img src="...">` are both read: the manual is the one page whose
figures are written as HTML, and `make docs-check` is what keeps them from pointing at nothing.
"""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
errors = []
paths = [root / 'README.md', root / 'CREDITS.md', root / 'BUILDING.md', root / 'AGENTS.md',
         *(p for p in [root / 'docs/MANUAL.md'] if p.exists()),   # (the public copy has none: tools/export_public.py)
         root / 'LICENSING.md', root / 'CODING_STANDARDS.md',
         *(p for p in sorted((root / 'docs').glob('*.md')) if p.name != 'MANUAL.md'),
         *sorted((root / 'docs/upstream').glob('*.md'))]
for path in paths:
    text = path.read_text()
    for link in re.findall(r'\]\(([^)]+)\)', text) + re.findall(r'<img [^>]*\bsrc="([^"]+)"', text):
        target = link.split('#', 1)[0]
        if not target or ':' in target or target.startswith('/'):
            continue
        f = path.parent / target
        if not f.exists():
            errors.append(f'{path.relative_to(root)}: missing {target}')
        elif not f.stat().st_size:
            errors.append(f'{path.relative_to(root)}: empty {target}')
if errors:
    raise SystemExit('\n'.join(errors))
print(f'Documentation links and images OK ({len(paths)} files).')
