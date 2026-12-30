#!/bin/sh
# Bounty Board RNG / state equivalence check.
#
# Builds tools/bounty-trace.c (the perf-game-trace scripted session, hashing
# GameState without the in-RAM bounty block and counting rng_next via
# --wrap) against the base tree 1e6e502 and against this working tree, then
# requires identical per-seed hashes, combined hash and rng_next call count.
#
#   sh tools/bounty-rng-check.sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BASE=1e6e502
TMP=$(mktemp -d "${TMPDIR:-/tmp}/bounty-rng.XXXXXX")
trap 'rm -rf "$TMP"' EXIT INT TERM
mkdir -p "$TMP/base"
git -C "$ROOT" archive "$BASE" src | tar -x -C "$TMP/base"
CC=${CC:-cc}
CFLAGS="-std=c11 -O2 -w -DPERF_WRAP"
INC="-I$ROOT/emu/include -I$ROOT/emu/shim -I$ROOT/emu/shim/u8g2"
WRAP="-Wl,--wrap=rng_next,--wrap=fish_update,--wrap=line_update,--wrap=game_update"
$CC $CFLAGS $INC -I"$TMP/base/src/game" -I"$TMP/base/src" \
    "$ROOT/tools/bounty-trace.c" "$TMP/base/src/game/"*.c $WRAP -o "$TMP/base_trace"
$CC $CFLAGS $INC -I"$ROOT/src/game" -I"$ROOT/src" \
    "$ROOT/tools/bounty-trace.c" "$ROOT/src/game/"*.c $WRAP -o "$TMP/new_trace"
"$TMP/base_trace" trace 400 > "$TMP/base.out"
"$TMP/new_trace" trace 400 > "$TMP/new.out"
grep -v '^sizeof' "$TMP/base.out" > "$TMP/base.cmp"
grep -v '^sizeof' "$TMP/new.out" > "$TMP/new.cmp"
if ! diff -u "$TMP/base.cmp" "$TMP/new.cmp"; then
    echo "bounty-rng-check FAIL: trace differs" >&2
    exit 1
fi
tail -n 1 "$TMP/new.cmp"
echo "bounty-rng-check OK: $BASE and the bounty branch match (20 seeds x 2 dt x 400 frames)"
