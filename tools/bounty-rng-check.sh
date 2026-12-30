#!/bin/sh
# Bounty Board RNG / state equivalence check.
#
# The bounty roll is derived from save counters only, so it never consumes the
# fish RNG stream. This check asserts that statically (no rng_next() call in
# src/game/bounty.c) and then replays the scripted tools/bounty-trace.c session
# and compares it with tools/bounty-rng-ref.txt (recorded on the tree that
# merged bounty + big-fish; big-fish's extra cm draw means the reference can
# no longer be the pre-bounty base commit 1e6e502).
#
#   sh tools/bounty-rng-check.sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
TMP=$(mktemp -d "${TMPDIR:-/tmp}/bounty-rng.XXXXXX")
trap 'rm -rf "$TMP"' EXIT INT TERM
CC=${CC:-cc}
CFLAGS="-std=c11 -O2 -w -DPERF_WRAP"
INC="-I$ROOT/emu/include -I$ROOT/emu/shim -I$ROOT/emu/shim/u8g2"
WRAP="-Wl,--wrap=rng_next,--wrap=fish_update,--wrap=line_update,--wrap=game_update"

if grep -v '^[[:space:]]*//' "$ROOT/src/game/bounty.c" | grep 'rng_next(' >/dev/null 2>&1; then
    echo "bounty-rng-check FAIL: src/game/bounty.c calls rng_next()" >&2
    exit 1
fi

$CC $CFLAGS $INC -I"$ROOT/src/game" -I"$ROOT/src" \
    "$ROOT/tools/bounty-trace.c" "$ROOT/src/game/"*.c $WRAP -o "$TMP/new_trace"
"$TMP/new_trace" trace 400 | grep -v '^sizeof' > "$TMP/new.cmp"
if ! diff -u "$ROOT/tools/bounty-rng-ref.txt" "$TMP/new.cmp"; then
    echo "bounty-rng-check FAIL: trace differs from tools/bounty-rng-ref.txt" >&2
    exit 1
fi
tail -n 1 "$TMP/new.cmp"
echo "bounty-rng-check OK: no rng_next() in bounty.c; trace matches the recorded reference"
