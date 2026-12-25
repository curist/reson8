# SPDX-License-Identifier: MPL-2.0
"""Record actual monorepo content, toolchain and packaging inputs beside the built firmware."""
import hashlib
import json
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]

def git(*args):
    return subprocess.check_output(['git', *args], cwd=ROOT)

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main():
    # Include new untracked source helpers too; ignored generated build output is excluded.
    files = sorted(set(git('ls-files', '-z', '--cached', '--others', '--exclude-standard').split(b'\0')) - {b''})
    content = hashlib.sha256()
    for name in files:
        path = ROOT / os.fsdecode(name)
        if path.is_file():
            content.update(name + b'\0' + path.read_bytes() + b'\0')
    sdk = Path(os.environ['AC79_SDK']) / 'cpu/wl82/tools'
    toolchain = Path(os.environ['PI32V2_LLVM'])
    data = {
        'monorepo_commit': git('rev-parse', 'HEAD').decode().strip(),
        'working_tree_status': git('status', '--porcelain').decode().splitlines(),
        'source_content_sha256': content.hexdigest(),
        'import_sources': json.loads((ROOT / 'docs/upstream/source-manifest.json').read_text()),
        'llvm_version': subprocess.check_output([str(toolchain / 'bin/clang'), '--version'], text=True).strip(),
        'sdk_packaging_sha256': {name: digest(sdk / name) for name in ('uboot.boot', 'cfg_tool.bin', 'cfg/eq_cfg_hw.bin')},
        'artifacts_sha256': {name: digest(ROOT / 'build/app' / name) for name in ('reson8.bin', 'reson8.fwsc', 'loader/ota.bin')},
    }
    path = ROOT / 'build/app/source-provenance.json'
    path.write_text(json.dumps(data, indent=2) + '\n')
    print(f'provenance {path}')

if __name__ == '__main__':
    main()
