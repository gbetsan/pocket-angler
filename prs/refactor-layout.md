# Refactor layout (R1): src/ module subfolders

Branch `agent/refactor-layout`, based on `dev` at `060def3`.
Scope: directory / module layout only. No behavior, symbol, signature or logic
changes; the moved files differ only in their `#include` lines.

## Final tree

```
src/
  main.c
  game/
    game.c
    game.h
    game_internal.h
    cast.c
    data.c
    fight.c
    fish.c
    line.c
    save.c
    util.c
  render/
    render.c
    render.h
    menus.c
    play.c
    scene.c
    sprites.h
```

## What moved where (`git mv`, history follows)

| Old path | New path |
|---|---|
| `src/game.c` | `src/game/game.c` |
| `src/game.h` | `src/game/game.h` |
| `src/game_internal.h` | `src/game/game_internal.h` |
| `src/game_cast.c` | `src/game/cast.c` |
| `src/game_data.c` | `src/game/data.c` |
| `src/game_fight.c` | `src/game/fight.c` |
| `src/game_fish.c` | `src/game/fish.c` |
| `src/game_line.c` | `src/game/line.c` |
| `src/game_util.c` | `src/game/util.c` |
| `src/save.c` | `src/game/save.c` |
| `src/render.c` | `src/render/render.c` |
| `src/render_internal.h` | `src/render/render.h` |
| `src/render_menus.c` | `src/render/menus.c` |
| `src/render_play.c` | `src/render/play.c` |
| `src/render_scene.c` | `src/render/scene.c` |
| `src/sprites.h` | `src/render/sprites.h` |

`src/main.c` stays put (the only furi file; `application.fam` entry unchanged).
The public API header is now `src/game/game.h`; main.c includes it as
`"game/game.h"`, the renderer as `"../game/game.h"`. `render_internal.h` was
renamed to `render.h`; all render modules include `"render.h"`.

## Build-system changes

### Flipper (ufbt)

ufbt/fbt does **not** recurse a `sources` glob: `GatherSources` calls
`GlobRecursive(pattern, app_work_dir)`, which globs `pattern` in every
directory but a pattern containing `src/` only matches at the app root
(`~/.ufbt/current/scripts/fbt_tools/sconsrecursiveglob.py`,
`fbt_extapps.py:151`). `sources=["src/*.c*"]` would silently compile only
`src/main.c` after the move.

`application.fam` now lists both `src/` levels explicitly:

```python
sources=["src/*.c*", "src/*/*.c*"],
```

This picks up every `.c`/`.c*` in `src/`, `src/game/`, `src/render/` and
nothing outside `src/` (tools/device-mock, emu/, etc. are never matched).

Proof (fresh build after clearing `.ufbt/`, `dist/` and ufbt's app cache
`~/.ufbt/build/pocket_angler`; 13 `CC` lines, all under `src/`, zero non-src
`CC`):

```
CC  .../src/main.c
CC  .../src/game/cast.c
CC  .../src/game/data.c
CC  .../src/game/fight.c
CC  .../src/game/fish.c
CC  .../src/game/game.c
CC  .../src/game/line.c
CC  .../src/game/save.c
CC  .../src/game/util.c
CC  .../src/render/menus.c
CC  .../src/render/play.c
CC  .../src/render/render.c
CC  .../src/render/scene.c
INSTALL .../dist/pocket_angler.fap (36988 bytes)
```

`find src -name '*.c' | wc -l` = 13, matching the CC count.

### Host emulator

`emu/Makefile`:
- `GAME_SRCS` wildcards `$(GAME_DIR)/*.c` and `$(GAME_DIR)/*/*.c`, then filters
  out `$(GAME_DIR)/main.c` (still honours `GAME_SRC` / `GAME_INC` overrides).
- `INCLUDES` adds `-I$(GAME_INC)/game -I$(GAME_INC)/render`.
- `SIM_HDRS` includes `$(GAME_INC)/*.h` and `$(GAME_INC)/*/*.h` as deps.

`emu/dev.mjs` watches `GAME_INC` and `GAME_DIR` recursively
(`recursive: true`), and the missing-entry-source hint points at
`GAME_INC/game/game.c`. Header comments updated.

### Tools

- `tools/device-furi-sim.sh`: include paths add `src/game` and `src/render`;
  `GAME` list is `src/game/*.c src/render/*.c` (all pure modules, no main.c).
- `tools/hunt-core-checks.c`: build-command comment uses the new paths and
  `-I src/game`.
- `tools/gen_sprites.py`: writes `src/render/sprites.h`.

Docs updated: `README.md` (layout tree, sprites path), `emu/README.md`
(recursive sources, manifest glob, watcher, defaults, troubleshooting),
`CLAUDE.md` (pure-module paths + new source layout section).

## Gate outputs

```
$ make -s -C emu sim && make -s -C emu smoke
sim: headless ok — 60 frames @ 16 ms dt, seed 1, 985 ink pixels
smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes

$ /home/hermes/pocket-angler/.venv/bin/ufbt
13 CC lines (all under src/), INSTALL dist/pocket_angler.fap
APPCHK ... target 7, API 88.2

$ sh tools/device-furi-sim.sh
prefix catch:  CAUGHT
current catch: CAUGHT
prefix --queue: dropped=13 exit=1
current --queue: dropped=0 exit=0

$ clang ... tools/hunt-core-checks.c src/game/*.c -o /tmp/hunt-core-checks && /tmp/hunt-core-checks
bob: above=199 below=199
trip end: screen=8 casts_left=0 total_casts=6 save_dirty=1
telegraph: true_frames=80

$ for f in src/game/*.c src/render/*.c; do clang -std=c11 -Wall -Wextra -Werror \
    -I emu/include -I src/game -I src/render -fsyntax-only "$f"; done
all-ok

$ node --check emu/dev.mjs   # ok; timeout 5 node dev.mjs printed watchers and built sim
```

`git grep -nE 'src/(game_|render_|game\.[ch]|render\.[ch]|save\.c|sprites\.h)|render_internal\.h'`
finds no stale references outside historical `prs/bug-hunt-*.md` /
`prs/targeted-flipper-catch.md` and a top-level `Makefile` comment (outside
this task's allow-list).

## Not verified

- No on-device / `ufbt launch` run; FAP was built and APPCHK-validated only.
- Interactive browser session / hot-reload edit loop was not exercised; only
  `node --check`, watcher startup and a headless build/sim spawn via dev.mjs.
- `tools/gen_sprites.py` was run and produced no diff; the top-level
  `make sprites` target itself was not invoked (Makefile outside allow-list).

## Risks

- `application.fam` lists exactly two levels (`src/*.c*`, `src/*/*.c*`).
  Adding a deeper `src/foo/bar/` directory would silently not be built; the
  layout is intentionally 2 levels max and `CLAUDE.md` documents this.
- `dev.mjs` `fs.watch({recursive: true})` on Linux needs Node >= 20 (repo
  documents Node >= 18). Verified on Node v26.12.1; on Node 18 Linux the watch
  would fail (logged, build still works via manual save + rebuild).
- Top-level `Makefile` comment still says `src/sprites.h`; it is outside the
  allow-list and does not affect behavior.
