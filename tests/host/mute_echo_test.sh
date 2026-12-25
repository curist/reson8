#!/bin/sh
# app/mute_echo.h: the ring that recognises a mute's own CC coming back (tests/host/mute_echo_test.c)
set -eu
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"
mkdir -p build/host
$CC -std=c11 -O2 -Wall -Wextra -Werror -Iapp -o build/host/mute_echo_test tests/host/mute_echo_test.c
build/host/mute_echo_test
