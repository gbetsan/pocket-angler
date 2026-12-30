# Perf: rendering hot path (src/render/**) - pixel-identical

Branch `agent/perf-render`, base `dev` @ `3bce850`.

## What was slow

- `canvas_draw_line()` on the Flipper/u8g2 path is a **per-pixel Bresenham loop**
  (`u8g2_DrawLine` calls `u8g2_DrawPixel` once per point). The waterline (128 px),
  every water dash, the seabed line, boat wakes and ripple dashes were all sent
  through it even when they are exactly horizontal or vertical.
- `draw_seabed()`/`draw_water()`/`draw_cast()` etc. re-emitted redundant
  `canvas_set_color(ColorBlack)` / `canvas_set_font(FontSecondary)` calls even
  though every render entry starts black with `FontSecondary` and every helper
  restores black after using white.
- `draw_fight()` painted a 128x12 white backing box over rows 52..63 every
  frame. Nothing draws below row 51 before it, and `game_draw()` has already
  cleared the canvas to white, so the panel was already white.
- `draw_fish()` used the opaque XBM path: u8g2's `canvas_draw_xbm` emits 60
  `u8g2_DrawHVLine(..., len=1, ...)` calls for every 12x5 sprite, including the
  ~28..46 background pixels. Fish are the only per-frame sprites.
- `draw_status()` re-measured the right-aligned `COINS n` string with
  `u8g2_GetUTF8Width` on every frame even though it only changes on a catch.
- `draw_cloud()` issued 4 primitives even while scrolled fully past the right
  edge; `draw_fish()` issued its white-box/XBM even for fully off-screen fish.

The biggest remaining cost after these changes is inherent glyph rasterisation
in `u8g2_DrawUTF8` (roughly half of the draw budget; see "Not changed").

## What changed

- `src/render/render.h:37` - new `draw_line()` helper: horizontal/vertical
  segments go through a filled 1-px `canvas_draw_box()` (u8g2's byte-wise
  HVLine path) instead of `canvas_draw_line()`'s per-pixel loop; diagonals still
  use `canvas_draw_line()`. Pixels are provably the same (all segments either
  share y or share x; 1-px box covers the inclusive endpoints).
- `src/render/scene.c:18,36` - waterline, seabed line, water dashes and seaweed
  use `draw_line()`. `draw_cloud()` (`scene.c:6`) early-outs when `x+1..x+14` is
  off-screen.
- `src/render/entities.c:163` - rope, boat rods, wakes and ripples use
  `draw_line()`. Removed redundant black colour sets in `draw_boat_pose`,
  `draw_lure`, `draw_bang_badge`, `draw_ripple`, `draw_line_rope`.
- `src/render/entities.c:207` - `draw_fish_1x()` blanks the 12x5 cell with a
  white box and paints the sprite with a **transparent** XBM
  (`canvas_set_bitmap_mode(true)`), skipping all background pixels. The caller
  sets bitmap mode once per population. Off-screen fish are skipped.
- `src/render/hud.c:9` - `draw_status()` no longer re-sets color/font; caches
  the right-aligned string width in a small static memo (same `x` as
  `AlignRight`, drawn `AlignLeft`), avoiding the per-frame `GetUTF8Width` walk.
  Gauge threshold marks use `draw_line()`.
- `src/render/play.c:257` - removed the already-white HUD backing box in
  `draw_fight()` (rows 52..63 are untouched by water/fish/boat/rope); removed
  redundant black sets in cast/wait/retrieve/fight; cast/ripple/boat lines use
  `draw_line()`.
- `src/render/menus.c` / `src/render/dock.c` - removed redundant colour/font
  calls and hoisted per-tab / per-row `canvas_set_font(FontSecondary)`.
- `src/render/render.h:21` - `SCREEN_H` added for the off-screen fish check.

No symbol was renamed, no `GameState` field was added or mutated, and the
renderer still includes only `<gui/canvas.h>` / `<input/input.h>` and the pure
game headers. `sprites.h` was not touched.

## Metrics (same harness, base `3bce850` vs branch, host)

### Host wall time - 200,000 frames, 3 reps, seed cycle 1..5, dt=16 ms

`tools/perf-render-run.sh <root> --mode bench --frames 200000 --reps 3`
(`draw` = `canvas_reset` + `game_draw`; CPU = `CLOCK_PROCESS_CPUTIME_ID`,
best of 3 reps; the host is shared so CPU time is the stable figure).

| | base | branch | change |
|---|---:|---:|---:|
| draw us/frame (CPU) | 19.163 | 14.372 | **-25.0%** |
| draw wall us/frame | 19.201 | 14.354 | **-25.3%** |
| full loop us/frame (CPU) | 43.134 | 38.488 | -10.8% |
| full loop wall us/frame | 44.332 | 39.592 | -10.7% |
| update us/frame (CPU) | 23.971 | 24.117 | unchanged (game sim) |

The update half is unchanged (`src/game/**` is another agent's scope); the
rendering half is the whole measured improvement.

### Canvas API calls per representative frame

`tools/perf-render-run.sh <root> --mode count --seeds 1-5 --dt 16`
(mean / min..max over the scripted session; 32,347 frames, 5 seeds).

| screen | base mean (min..max) | branch mean (min..max) |
|---|---:|---:|
| Title | 90.0 (90..90) | 95.0 (95..95) |
| ModeSelect | 14.0 (14..14) | 13.0 (13..13) |
| Dock | 36.2 (30..43) | 24.0 (20..26) |
| Cast | 98.8 (87..105) | 100.9 (80..109) |
| Wait | 103.3 (101..110) | 103.1 (92..112) |
| Fight | 66.4 (62..75) | 72.3 (58..80) |
| Retrieve | 103.8 (101..106) | 101.8 (92..105) |
| Result | 32.3 (13..39) | 31.8 (15..38) |
| Summary | 19.0 (19..19) | 17.0 (17..17) |
| **total over session** | **2,451,608** | **2,575,067** |

Note on the total: the branch's total **API call count rises 5%**. This is a
deliberate trade in `draw_fish` for a ~2.5x lower sprite cost: each 12x5 sprite
now uses a white erase box + transparent XBM (2 calls, 2 colour changes)
instead of one opaque XBM call that makes u8g2 write all 60 pixels. The
per-call API count is a proxy; the measured draw time is 25% lower. If only the
API count is considered, the fish change is the one piece that increases it.

## Equivalence proof

Harness: `tools/perf-render-trace.c` + `tools/perf-render-hooks.h` +
`tools/perf-render-run.sh`. It calls `game_init()`, `game_on_input()`,
`game_update()`, `game_draw()` directly against the emu shim and hashes every
128x64 framebuffer with FNV-1a (in addition to a rolling digest of all frame
hashes). The scripted session is:

`Title -> ModeSelect -> Dock (CAST/SHOP/LOG tab tour) -> cast 1..6` (charge and
release with varied pull times) `-> Wait` (bite, strike) `-> Fight` (caught;
every 4th cast deliberately goes slack) `-> Result -> Retrieve -> ... ->
Summary -> Dock`.

Seeds 1..5 at both fixed dt=16 ms and dt=33 ms; per-frame hash logs are
byte-identical between base and branch (`cmp`), and the rolling digests match:

```
dt=16 ms
seed 1 frames=6258 digest=43a1dee3aeca5ce2
seed 2 frames=6269 digest=f7ba7bf9742fa816
seed 3 frames=6371 digest=e8cdac596761554e
seed 4 frames=6453 digest=c51fac1bd1dbc0f9
seed 5 frames=6996 digest=684245c737cfc4a6
dt=33 ms
seed 1 frames=3152 digest=704d1485a7fd24c6
seed 2 frames=3082 digest=5418e491d76b212c
seed 3 frames=3139 digest=bbd07e1be49c4de3
seed 4 frames=3103 digest=ba6c8d82e13e6caf
seed 5 frames=3474 digest=70196f3bf10bb432
```

The smoke PBM is also unchanged: 60 headless frames, **985 ink pixels**,
`emu/build/smoke.pbm` 1034 bytes.

**Not covered by the session harness:** the pause overlay (`draw_pause`,
entered with Back during play), the `ResultSnap` ("SNAP!") string variant
(`ResultSlack`/"GOT AWAY" uses the same branch and is covered), and the
`trip_new_best` / "BEST TRIP" text branches when those flags are false/true
variants not reached by these seeds. The pause overlay and result-string
selection code were not modified by this branch. The 600-frame per-seed PBM
dump was not used because the full-session trace above is stronger; the
smoke PBM gate is included.

## Gates

- `make -s -C emu sim && make -s -C emu smoke` - PASS, 985 ink, 1034-byte PBM.
- `/home/hermes/pocket-angler/.venv/bin/ufbt` (clean build) - PASS, 18 CC
  files (count matches `find src -name '*.c'`), `dist/pocket_angler.fap` built,
  `APPCHK Target: 7, API: 88.2`.
- `clang -std=c11 -Wall -Wextra -Werror -fsyntax-only` for every
  `src/game/*.c` and `src/render/*.c` (with `-Isrc -Isrc/game -Isrc/render` plus
  the emu shim include paths needed for `<gui/canvas.h>`) - PASS. (`src/main.c`
  needs the Flipper SDK `furi.h`; the gate's literal command without the shim
  include path cannot compile any checkout.)
- `sh tools/device-furi-sim.sh` - PASS, `CAUGHT`, current `--queue` dropped=0.

## Risks / deferred

- The `draw_fish` transparent-XBM path relies on `canvas_set_bitmap_mode()`
  being available in the SDK (it is in the shim and listed in the device SDK
  surface). It restores the default `false` after each population / single
  draw. `draw_fish()` with `scale > 1` still takes the original per-ink-pixel
  box path.
- The status width memo is a small static cache keyed by string content; it
  assumes the status font is `FontSecondary`, which `game_draw()` selects every
  frame and every play screen calls `draw_status()` before changing fonts.
  Text is still largely dominated by `u8g2_DrawUTF8` glyph rasterisation; no
  text-bitmap cache was added.
- Deferred: replacing the procedural cloud with a bitmap; trimming the two
  seabed dots that the rock boxes overwrite; caching centred text widths on
  menus; compiling the fish sprites as precomputed run tables (the gain over
  transparent XBM is small and would add API calls). None of these were
  necessary for a pixel-identical measurable win.
- Did **not** touch `src/game/**`, `src/main.c`, `emu/sim_main.c`,
  `application.fam`, or `src/render/sprites.h` (generated). The canvas is still
  cleared at the start of `game_draw()` because the device test harness
  (`tools/device-furi-sim.c`) calls the draw callback directly without the
  ViewPort's `canvas_reset()`.
