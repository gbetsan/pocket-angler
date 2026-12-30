#!/bin/sh
# Faithful Flipper 1.5.1 pipeline check for the Pocket Angler device glue.
#
# Builds the REAL src/main.c and the pure game modules against the mock in
# tools/device-furi-mock.c + tools/device-mock, and drives a scripted player
# through the firmware services:
#   input service (input.c press timers / Short-before-Release)
#     -> GUI 8-entry input queue -> gui_input() complementarity
#     -> view_port_input() under the ViewPort mutex -> app input_callback
#     -> app FuriMessageQueue -> main.c loop
#     -> notification 8-slot queue + per-cue delay
#     -> view_port_update() 2-tick timeout / gui_update() draw flag
#     -> draw callback (ViewPort mutex + game_mutex)
#
# Builds two binaries:
#   prefix  - src/main.c from base commit 54977d3 (before the device fix)
#   current - the working tree
#
# Usage:  sh tools/device-furi-fw.sh [extra args for the player...]
# Needs:  cc, emu/build/libu8g2.a (run `make -s -C emu sim` first), git.
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT="${TMPDIR:-/tmp}/pa-device-fw.$$"
mkdir -p "$OUT"
trap 'rm -rf "$OUT"' EXIT

CC=${CC:-cc}
CFLAGS="-std=c11 -O1 -g -w -I$ROOT/tools/device-mock -I$ROOT/emu/include -I$ROOT/src -I$ROOT/src/game -I$ROOT/src/render -I$ROOT/emu/shim -I$ROOT/emu/shim/u8g2"
GAME="$(ls "$ROOT"/src/game/*.c "$ROOT"/src/render/*.c)"
LIBS="$ROOT/emu/shim/canvas.c $ROOT/emu/shim/input.c $ROOT/emu/build/libu8g2.a -lpthread -lm"

git -C "$ROOT" show 54977d3:src/main.c > "$OUT/main_prefix.c"
# shellcheck disable=SC2086
$CC $CFLAGS -o "$OUT/prefix" "$ROOT/tools/device-furi-fw.c" \
    "$ROOT/tools/device-furi-mock.c" "$OUT/main_prefix.c" $GAME $LIBS
# shellcheck disable=SC2086
$CC $CFLAGS -o "$OUT/current" "$ROOT/tools/device-furi-fw.c" \
    "$ROOT/tools/device-furi-mock.c" "$ROOT/src/main.c" $GAME $LIBS

run() {
    printf '== %s ==\n' "$1"
    shift
    set +e
    "$@"
    rc=$?
    set -e
    printf 'exit=%s\n' "$rc"
}

for name in prefix current; do
    printf '######## %s ########\n' "$name"
    run "catch" "$OUT/$name" --quiet "$@"
done
