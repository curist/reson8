#!/bin/sh
# Compatibility wrapper; use make build/host/web.
exec sh "$(dirname "$0")/tools/build.sh" "$@"
