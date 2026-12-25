#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# tests/lcd_queue_test.sh CC 'PYTHON, its environment before it' OUT: tests/lcd_queue_test.c, then the same over gfx.c and lcd.c with a guard taken out
set -e
CC=$1 PY=$2
mkdir -p "$3"
OUT=$(cd "$3" && pwd)
env $PY tools/gen_font.py "$OUT/felucca_font.h" >/dev/null
# (lcd.c with Q() around every read of the queue's ends: the test's time passes there, and the tick with it)
build() {   # NAME GFX_C DIR_OF_LCD_C
    mkdir -p "$OUT/$1.d"
    sed '/^static volatile uint32_t lcd_qh, lcd_qt;/!s/lcd_q[ht]/Q(&)/g' "$3/lcd.c" > "$OUT/$1.d/lcd.c"
    grep -q 'Q(lcd_qt)' "$OUT/$1.d/lcd.c" || { echo "  FAIL the queue's ends not found"; exit 1; }
    $CC -std=c11 -Wall -Wextra -Werror -Wno-unused-function -O2 -I"$OUT/$1.d" -I"$OUT" -Ibsp/boards/fm1 -Ibsp/chip \
        -Idevice -DGFX_C="\"$2\"" -o "$OUT/$1" tests/lcd_queue_test.c
}
build whole "$PWD/device/gfx.c" device
"$OUT/whole"
must_fail() {
    if "$OUT/$1" > "$OUT/$1.log" 2>&1; then
        echo "  FAIL $1: passed without its guard"
        exit 1
    fi
    grep -q "FAIL .*random frames" "$OUT/$1.log" || { echo "  FAIL $1: failed elsewhere"; cat "$OUT/$1.log"; exit 1; }
    echo "  ok   $1: fails, as it must"
}
mkdir -p "$OUT/a" "$OUT/b" "$OUT/c"
sed 's/^    lcd_wait_px(cv_px, n);.*$//' device/gfx.c > "$OUT/a/gfx.c"
if cmp -s device/gfx.c "$OUT/a/gfx.c"; then echo "  FAIL cv_begin's wait not found"; exit 1; fi
build no-wait "$OUT/a/gfx.c" device
must_fail no-wait
sed 's/^    for (i = lcd_qt; i != lcd_qh; i++)$/    for (i = lcd_qt; i == lcd_qt \&\& i != lcd_qh; i++)/' device/lcd.c > "$OUT/b/lcd.c"
if cmp -s device/lcd.c "$OUT/b/lcd.c"; then echo "  FAIL lcd_wait_px's scan not found"; exit 1; fi
build running-only "$PWD/device/gfx.c" "$OUT/b"
must_fail running-only
# lcd_turn reading the queue's end again, not the caller's look at it: the wait that ran out on unit 1
sed 's/uint32_t n, irq, t0 = fm1_ticks();$/uint32_t n, irq, t0 = fm1_ticks(); t = lcd_qt;/' device/lcd.c > "$OUT/c/lcd.c"
if cmp -s device/lcd.c "$OUT/c/lcd.c"; then echo "  FAIL lcd_turn's start not found"; exit 1; fi
build read-again "$PWD/device/gfx.c" "$OUT/c"
if "$OUT/read-again" > "$OUT/read-again.log" 2>&1 || ! grep -q "FAIL .*outlasts" "$OUT/read-again.log"; then
    echo "  FAIL read-again: no wait ran out"
    exit 1
fi
echo "  ok   read-again: a wait runs out, as it must"
