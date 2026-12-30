#!/bin/sh
# Build and run the rendering perf/equivalence harness against a tree.
#
#   tools/perf-render-run.sh <repo-root> [harness args...]
#
# <repo-root> must contain src/ and emu/; the harness sources are always taken
# from this checkout (tools/perf-render-trace.c + perf-render-hooks.h). Build
# products go to $OUT_DIR (default: $TMPDIR/pa-perf-render-<basename(root)>).
set -eu

if [ $# -lt 1 ]; then
    echo "usage: $0 <repo-root> [harness args...]" >&2
    exit 2
fi

ROOT=$(cd "$1" && pwd)
shift
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${OUT_DIR:-${TMPDIR:-/tmp}/pa-perf-render-$(basename "$ROOT")}
OBJ="$OUT/obj"
mkdir -p "$OBJ"

CC=${CC:-cc}
CFLAGS="-std=c11 -O2 -g -Wall -Wextra -I$ROOT/emu/include -I$ROOT/emu/shim -I$ROOT/emu/shim/u8g2 -I$ROOT/src -I$ROOT/src/game -I$ROOT/src/render"

make -s -C "$ROOT/emu" sim >/dev/null

rm -f "$OBJ"/*.o
for f in "$ROOT"/src/game/*.c "$ROOT"/src/render/*.c; do
    base=$(basename "$f" .c)
    $CC $CFLAGS -include "$HERE/perf-render-hooks.h" -c "$f" -o "$OBJ/$base.o"
done
$CC $CFLAGS -c "$HERE/perf-render-trace.c" -o "$OBJ/perf_trace.o"
$CC $CFLAGS -c "$ROOT/emu/shim/canvas.c" -o "$OBJ/shim_canvas.o"
$CC $CFLAGS -c "$ROOT/emu/shim/input.c" -o "$OBJ/shim_input.o"

$CC -o "$OUT/perf-render-trace" "$OBJ"/*.o "$ROOT/emu/build/libu8g2.a" -lpthread -lm
exec "$OUT/perf-render-trace" "$@"
