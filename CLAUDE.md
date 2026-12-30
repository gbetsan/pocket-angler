# Pocket Angler - working rules

## Branches & commits (agents included)
- Do NOT commit directly to `main` unless the user explicitly asks for it.
- Every agent task works on its own branch named `agent/<topic>` (in a
  worktree when available), created from the current `main`.
- Commit in small, focused commits on that branch; report the branch name and
  a short summary of what changed and how it was verified.
- End commit messages with `Co-Authored-By: Claude Code <noreply@anthropic.com>`.
- The integrator merges `agent/*` branches into `main` after review.

## Build & verify before finishing
- `make -s -C emu sim` and `make -s -C emu smoke` must pass (host emulator,
  strict `-Wall -Wextra`).
- `make build` (ufbt) must still produce `dist/pocket_angler.fap`.
- Pure game/render modules (`src/game/*.c`, `src/render/*.c`) depend only on
  the SDK's `<gui/canvas.h>` / `<input/input.h>` - never on furi/storage.
- `src/main.c` is the only file that includes furi headers.

## Source layout (2 levels max)
- `src/main.c` - Flipper glue (the only furi file; the only file in `src/`).
- `src/game/` - pure simulation + persistence: `game.c` (init / transitions /
  fixed-step loop / per-screen input / shop), `game.h` (public API),
  `game_internal.h`, `cast.c`, `fish.c`, `fight.c`, `line.c`, `data.c`,
  `util.c`, `save.c`, `loot.c` / `loot.h`, `bounty.c` / `bounty.h`.
- `src/render/` - pure drawing: `render.c`, `render.h`, `scene.c` (background,
  landmarks, snags), `play.c`, `menus.c` (title / mode / dock / gear / log /
  result / summary / pause), `shop.c`, `fx.c` / `fx.h`, `sprites.h`,
  `shop_sprites.h`, `bar_art.h`.
- `application.fam` lists both glob levels (`src/*.c*`, `src/*/*.c*`) because
  ufbt's source glob is not recursive. `emu/Makefile` globs `*.c` and `*/*.c`
  under `GAME_DIR` and adds `-I$(GAME_INC)/game -I$(GAME_INC)/render`.
- Stay inside the files needed for the task; don't rework unrelated screens.
- Keep the 128x64 1-bit layout: no bottom hint bar and no on-screen
  button-instruction text (`OK:...`, `BACK:...`, `KEY:VERB`) - controls are
  self-explanatory; status line rows 0..6, waterline rows 18.., water column to
  row 57, seabed 58..63, HUD panel 52..63.
