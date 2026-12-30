# Refactor files (R2): split grab-bag game/render modules

Branch `agent/refactor-files`, based on `dev` at `4294c0e` (R1 layout).
Scope: file structure only — no behavior, symbol, signature or tuning changes.
Every moved function body is byte-identical to its original (only `static`
linkage changed on four internal helpers, and a few file-map comments/docs).

## Final file map

### `src/`

| Path | Purpose |
|---|---|
| `src/main.c` | Flipper glue: ViewPort, 30 Hz-ish loop, input queue, Storage save/load, Notification sounds, backlight (the only furi file). |
| `src/game/game.h` | Public API: state structs/enums, tunables, and all symbols used by `main.c`, `emu/sim_main.c` and `tools/*.c` (unchanged). |
| `src/game/game_internal.h` | Internal declarations shared between game modules (tables, helpers, fish/cast/line/fight update, flow transitions, shop). |
| `src/game/game.c` | Init, screen transitions (`start_trip` / `enter_wait` / `enter_retrieve` / `advance_after_cast` / `result_continue`) and the fixed-step sim loop. |
| `src/game/input.c` | Per-screen input state machine: title, mode select, dock keys, pause overlay, play keys, wait-on-OK / strike. |
| `src/game/shop.c` | `game_shop_price` and `shop_buy`. |
| `src/game/data.c` | Species / mode / habitat / rarity tables and lookup accessors. |
| `src/game/cast.c` | Cast charging, lure flight/sink/drop physics, retrieve, cast/lure accessors. |
| `src/game/line.c` | Fishing-line rope simulation. |
| `src/game/fish.c` | Swimming fish population, species rolls, focus / nibble / bite logic. |
| `src/game/fight.c` | Hooking, tension fight, landing / losing a fish. |
| `src/game/util.c` | RNG, sound cue latch, integer helpers. |
| `src/game/save.c` | Save defaults / serialize / parse (68-byte format). |
| `src/render/render.h` | Layout constants and draw declarations, grouped by owning module. |
| `src/render/render.c` | `game_draw` entry point: clear canvas and dispatch screens. |
| `src/render/scene.c` | Background: cloud, water column, seabed. |
| `src/render/entities.c` | Boat/rod poses, lure, ripple, alert badge, line rope, fish sprites + population. |
| `src/render/hud.c` | Status line and fight tension gauge. |
| `src/render/play.c` | Cast, wait, retrieve and fight screens. |
| `src/render/menus.c` | Title, mode select, result card, trip summary, pause overlay. |
| `src/render/dock.c` | Dock screen (CAST / SHOP / LOG tabs). |
| `src/render/sprites.h` | Generated 12x5 fish bitmaps (left- and right-facing). |

## What moved from where

| Old location | New location | Notes |
|---|---|---|
| `game.c`: `game_shop_price`, `shop_buy` | `shop.c` | `shop_buy` is internal (declared in `game_internal.h`). |
| `game.c`: `wait_on_ok`, `dock_on_key`, `pause_on_key`, `play_on_key`, `game_on_input` | `input.c` | Input tunables (`STRIKE_LOCKOUT_MS`, `SPOOK_QUIET_MS`, `RESULT_MIN_AGE_MS`, `SUMMARY_MIN_AGE_MS`) moved with them. |
| `game.c`: `start_trip`, `enter_retrieve`, `result_continue` | still `game.c` | Promoted from `static` to internal linkage so `input.c` can call them; declared in `game_internal.h`. |
| `scene.c`: `draw_cloud`, `draw_water`, `draw_seabed` | still `scene.c` | Now the background-only module. |
| `scene.c`: boat/rod, `arc_offset`, `draw_ripple`, `draw_lure`, `draw_bang_badge`, `draw_line_rope`, `species_sprite`, `draw_fish`, `draw_fish_population` | `entities.c` | Bodies unchanged. |
| `scene.c`: `draw_status`, `draw_tension_gauge` | `hud.c` | Bodies unchanged. |
| `menus.c`: `shop_row_text`, `draw_dock_tabs`, `draw_dock` | `dock.c` | Bodies unchanged. |
| `game.c` / `render.c` / `render.h` file-map comments | updated | Now name the actual files. |
| `Makefile` sprites comment | corrected | `src/render/sprites.h`. |
| `tools/hunt-core-checks.c` build example | corrected | Adds `src/game/input.c`, `src/game/shop.c`. |
| `README.md`, `CLAUDE.md` layouts | updated | Final game/render file map. |

Header hygiene: `game.h` unchanged (still the single public header).
`game_internal.h` and `render.h` keep `#pragma once`, remove no-longer-true
file names, and declare only the new internal seams; `render.h` now groups
declarations under the module that defines them.

## Build / verification gates

All run in `/home/hermes/worktrees/pa-refactor-files`:

- `make -s -C emu sim && make -s -C emu smoke`
  - `smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes`
  - `985 ink pixels` (unchanged).
- Headless PBM comparison, 600 frames, seeds 1..5, before vs after:
  byte-identical (`cmp` clean for all five); 1034 bytes each.
  Baseline hashes:
  - seed1 `69a95d74e83df6e1ebf91b3e3fd8a09902d9cc7d22733e6c17e638707055b3ce`
  - seed2 `90c8a16919f39d8e7ff6f7040254f83323b07267e7320f8a6866664cad878ab3`
  - seed3 `436b3d3aaa23acfe8daadc512ccc0bbeac39aa0ed7a8155a96b0cb821b94c1df`
  - seed4 `00bc00870f41efc04a97acf3554020e95d90ac891781a2ecdb8defe5bf88e538`
  - seed5 `5d4340a03eb0c8d2633d3b46c458b9ad71ea66463b4e9c3ccb263b90f42c4f63`
- `ufbt -c && ufbt`: 18 `CC` lines = 18 `.c` files under `src/`
  (`src/main.c`, 10 game modules, 7 render modules);
  `dist/pocket_angler.fap` built; `APPCHK ... Target: 7, API: 88.2`.
- `sh tools/device-furi-sim.sh`: current build `CAUGHT`, `exit=0`;
  `current --queue`: `dropped=0`, `exit=0`.
- `node --check emu/dev.mjs`: OK.
- Every `src/**/*.c` compiles standalone with
  `clang -std=c11 -Wall -Wextra -Werror -fsyntax-only` using
  `-Isrc -Isrc/game -Isrc/render` (plus `-Itools/device-mock` for `main.c`).
- Module boundaries intact: `game/*.c` and `render/*.c` include only
  `<gui/canvas.h>` / `<input/input.h>` through `game.h`; no furi/storage;
  renderer takes `const GameState*`.

## Risks / deferred

- Four helpers changed from file-static to internal linkage
  (`start_trip`, `enter_retrieve`, `result_continue`, `shop_buy`). They are
  not in the public header and no public symbol/signature changed, but the
  linker now sees them across the game module as before the split.
- `render.h` remains one internal header rather than a separate `draw.h`;
  declarations are grouped by owning module. Splitting it further would add a
  header without reducing includes.
- Historical notes under `prs/` (`bug-hunt-*.md`, `targeted-flipper-catch.md`,
  `refactor-layout.md`) intentionally still refer to the pre-split paths.
- `emu/README.md` already described the generic `game/*.c` / `render/*.c`
  globs and `render/sprites.h`; no path there was stale.
