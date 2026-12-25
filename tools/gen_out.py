# SPDX-License-Identifier: MPL-2.0
"""A generator's output, written whole or not at all (tools/gen_*.py, tests/host/res_header.py).

The suite runs its tests in parallel (tests/run_parallel.py), and many of them regenerate the same headers in build/gen before
compiling against them: a file truncated by one generator while another test's compiler reads it is a spurious failure.
So the bytes go to a temporary file beside the target and are renamed over it -- a reader sees the old file or the new
one, never half of one -- and an unchanged file is left alone, so nothing rebuilds for it."""
import os
import tempfile
from pathlib import Path


def write(path, data):
    """path's contents set to data (str or bytes), atomically; nothing written when they already are"""
    p = Path(path)
    b = data.encode() if isinstance(data, str) else data
    try:
        if p.read_bytes() == b:
            return
    except FileNotFoundError:
        pass
    p.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=p.parent, prefix="." + p.name + ".")
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(b)
        os.chmod(tmp, 0o644)
        os.replace(tmp, p)
    except BaseException:
        os.unlink(tmp)
        raise
