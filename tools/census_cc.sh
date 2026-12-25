#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The maths census's compiler (docs/superpowers/specs/2026-12-17-cheap-maths-design.md §6.1): the host's cc with every
# function kept out of line and entered through a hook (-fno-inline -finstrument-functions-after-inlining), with debug
# lines for atos. When it links the host simulator (-o .../*_host), or a test's binary named by CENSUS_LINK_MATCH, the
# hooks themselves (tests/host/census_rt.c) are linked in.
#   CC=tools/census_cc.sh sh tools/build.sh --host        (tools/maths_census.py does this)
R="$(cd "$(dirname "$0")/.." && pwd)"
link=0
compile_only=0
prev=""
for a in "$@"; do
    [ "$a" = "-c" ] && compile_only=1
    if [ "$prev" = "-o" ]; then
        case "$a" in
            *_host) link=1 ;;
        esac
        if [ -n "${CENSUS_LINK_MATCH:-}" ] && [ "${a##*/}" = "$CENSUS_LINK_MATCH" ]; then
            link=1
        fi
    fi
    prev="$a"
done
if [ "$link" = 1 ] && [ "$compile_only" = 0 ]; then
    exec "${CENSUS_REAL_CC:-cc}" -g -fno-inline -finstrument-functions-after-inlining "$@" "$R/tests/host/census_rt.c"
fi
exec "${CENSUS_REAL_CC:-cc}" -g -fno-inline -finstrument-functions-after-inlining "$@"
