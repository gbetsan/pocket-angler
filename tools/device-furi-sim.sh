#!/bin/sh
# Deterministic host check for the Flipper device glue (src/main.c).
#
# Builds the REAL src/main.c and the pure game modules against a small mock of
# the Furi / GUI / Notification / Storage APIs (tools/device-mock + tools/device-furi-mock.c),
# runs a scripted 30 FPS player through cast -> bite -> strike -> fight, and
# exercises the device input-event stream (Press/Short/Long/Repeat/Release).
#
# It builds the same harness twice:
#   * prefix  - src/main.c from the base commit 54977d3 (before the input fix)
#   * current - the working tree
#
# Usage:  sh tools/device-furi-sim.sh
# Needs:  cc, emu/build/libu8g2.a (run `make -s -C emu sim` first), git.
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT="${TMPDIR:-/tmp}/pa-device-sim.$$"
mkdir -p "$OUT"
trap 'rm -rf "$OUT"' EXIT

CC=${CC:-cc}
CFLAGS="-std=c11 -O1 -g -w -I$ROOT/tools/device-mock -I$ROOT/emu/include -I$ROOT/src -I$ROOT/src/game -I$ROOT/src/render -I$ROOT/emu/shim -I$ROOT/emu/shim/u8g2"
GAME="$(ls "$ROOT"/src/game/*.c "$ROOT"/src/render/*.c)"
LIBS="$ROOT/emu/shim/canvas.c $ROOT/emu/shim/input.c $ROOT/emu/build/libu8g2.a -lpthread -lm"

build() {
    name=$1
    main=$2
    # shellcheck disable=SC2086
    $CC $CFLAGS -o "$OUT/$name" "$ROOT/tools/device-furi-sim.c" \
        "$ROOT/tools/device-furi-mock.c" "$main" $GAME $LIBS
}

git -C "$ROOT" show 54977d3:src/main.c > "$OUT/main_prefix.c"
build prefix "$OUT/main_prefix.c"
build current "$ROOT/src/main.c"

run_case() {
    name=$1
    mode=$2
    printf '== %s %s ==\n' "$name" "$mode"
    set +e
    if [ "$mode" = catch ]; then
        "$OUT/$name" 2>&1 | tail -8
    else
        "$OUT/$name" --queue 2>&1
    fi
    rc=$?
    set -e
    printf 'exit=%s\n' "$rc"
}

run_case prefix catch
run_case current catch
run_case prefix --queue
run_case current --queue
