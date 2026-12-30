# Pocket Angler UI / host-emulator bug hunt (agent/bug-ui)

Branch: `agent/bug-ui` (based on `dev`).

## Fixed defects

### UI-1 — Dock LOG rows overlapped the tab bar
- File: `src/render_menus.c:192`
- Evidence: `DockTabLog` laid out 5 rows from `y = 10 + row * 10`. `draw_dock_tabs()` fills the tab bar at rows 1..11, so the first row (and its selection box at `y - 1`, rows 9..18) was drawn over the CAST/SHOP/LOG tabs. Reproduced by rendering `ScreenDock` with `dock_tab = DockTabLog` and `log_cursor = 0`: the selected row's black box and `MINNOW` text occupied rows 9..18, clipping the tab bar.
- Fix: start the list at `y = 13 + row * 10`. The five rows now occupy rows 13..60, with the first selection box at rows 12..21, clear of the tab bar and inside the 64-row screen.

### UI-2 — Status-line glyphs spilled into row 7
- File: `src/render_scene.c:9-18`
- Evidence: `draw_status()` used `AlignTop` at `y = 0`. The u8g2 `FontSecondary` ascent is 8 px, so the 7 px glyph ink lands in rows 1..7 (verified by rendering only `draw_status()` and listing ink rows). `CLAUDE.md`/README require the play status line in rows 0..6.
- Fix: pass `y = -1` to the two `canvas_draw_str_aligned(..., AlignTop, ...)` calls; the status-only harness now reports ink rows `[0, 1, 2, 3, 4, 5, 6]`.

### UI-3 — Right-edge water dash drew a stray pixel at x = 127
- File: `src/render_scene.c:42`
- Evidence: `draw_water()` skipped only `x0 > SCREEN_W`, allowing `x0 == 128`. For a dash starting at x = 128, `x1` was clamped to 127, so `canvas_draw_line(canvas, 128, y, 127, y)` was passed to u8g2; the line rasterizer draws a pixel at x = 127. Deterministic repro: `now_ms = 2720` (row 0 phase 16, x0 = 144 - 16 = 128), inspect row 26: old code had ink at x = 127, fixed code has none.
- Fix: skip when `x0 >= SCREEN_W`.

### UI-4 — Malformed URL path could terminate the dev server
- File: `emu/dev.mjs:606-616`
- Evidence: `decodeURIComponent(url.pathname)` ran outside the `try` block in `handleRequest()`. A request such as `GET /%E0%A4%A` raises `URIError`; the process-level `uncaughtException` handler then calls `shutdown(1)`. Verified after fix that the same request returns HTTP 400 and a following `GET /` still returns 200.
- Fix: decode the pathname inside the existing `try` and return 400 on failure.

### UI-5 — Out-of-range render state could trigger signed-overflow UB
- Files: `src/render_scene.c` (`draw_line_rope`, `draw_fish_population`), `src/render_play.c` (`draw_wait`, `draw_fight`)
- Evidence: UBSan fuzzing of `game_draw()` with arbitrary `int32_t` state values reported `signed integer overflow` in the dive calculation (`3 * burst_phase_ms`) and in milli-unit coordinate rounding (`x_milli + 500`). These are not reachable from normal game flow but are UB in renderer entry points.
- Fix: perform the milli-unit rounding, cast-position interpolation and burst dive/follow calculations in `int64_t` with non-negative clamps. Normal-state rendering is unchanged (smoke PBM ink count remains 987).

## Deferred / not changed

- `src/render_menus.c:303-308` (`draw_summary`): with an artificial `trip_coins = 0xFFFFFFFF`, `+4294967295c` (70 px) overlaps `CATCHES 6/6` (63 px) within the 128 px row. Real trip totals are far smaller after 6 casts, so this is left as a display/formatting limitation; repro is a harness state with `trip_coins = UINT32_MAX`.
- `src/render_play.c:16` / `src/render_scene.c:14-19` (`draw_status`): 10-digit `coins` values make the left/right status strings overlap; normal 3-digit values do not. Deferred as an extreme save-data/formatting case.
- `tools/gen_sprites.py:107`: the success message uses `out.relative_to(Path.cwd())`, so running the script from outside the repository writes the file but then raises `ValueError` in the print. The documented invocation from the repo root works; left unchanged as a developer-tool nit.
- `emu/dev.mjs:466-479` (`serveStatic`): `HEAD` requests still send the file body. Not exercised by the browser or the smoke tests; left unchanged.

## Sprite/regeneration check

`python3 tools/gen_sprites.py` (run from the worktree root) regenerated `src/sprites.h` with **no diff** against the committed file, so the sprite data and generator agree; the generated file was restored/left unchanged.

## Verification gates

Run from `/home/hermes/worktrees/pa-bug-ui`:

```text
$ make -s -C emu sim
$ make -s -C emu smoke
sim: game_init seed=1
sim: headless ok — 60 frames @ 16 ms dt, seed 1, 987 ink pixels
smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes

$ /home/hermes/pocket-angler/.venv/bin/ufbt
...
INSTALL /home/hermes/worktrees/pa-bug-ui/dist/pocket_angler.fap
APPCHK /home/hermes/.ufbt/build/pocket_angler.fap
	Target: 7, API: 88.2
```

Sanitizer build (`CFLAGS="-std=c11 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer -I../src -Iinclude -Ishim -Ishim/u8g2"`) built and ran `--headless 60 --seed 1 --dump-pbm` cleanly, and a 2880-case render-state fuzz harness completed without UBSan/ASan findings after UI-5.

## Targeted evidence commands

- Dock LOG overlap: render `ScreenDock` / `DockTabLog` (see above) and inspect rows 9..18; after fix selected row starts at row 12.
- Status rows: status-only canvas reports ink rows `[0..6]` after fix.
- Water right edge: `now_ms = 2720` water row 26 has no ink at `(127, 26)` after fix; old source had ink there.
- Dev server: `curl 'http://127.0.0.1:5203/%E0%A4%A'` returns HTTP 400; `curl http://127.0.0.1:5203/` returns 200 afterward.
