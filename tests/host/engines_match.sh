#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The landed engines against their frozen spike patches, bit for bit (tests/host/engines_match.py).
#   tests/host/engines_match.sh
set -e
cd "$(dirname "$0")/../.."
exec uv run --no-project python tests/host/engines_match.py
