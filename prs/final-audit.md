# Final cold audit of the assembled `dev` tree

Branch: `agent/final-audit` (worktree `/home/hermes/worktrees/pa-final-audit`),
base `dev` @ `71f3774`.  Scope: re-run every gate and equivalence harness
independently, cold-read the assembled tree for integration/FAP defects, and
bring the developer docs up to date.  Per-branch PR reports were treated as
claims, not evidence.

**Verdict: no code defect found; all re-run gates and equivalence checks pass.**
Only documentation fixes were needed (plus deferrals listed below).

## Battery (real output)

### Host sim + smoke

```console
$ make -s -C emu clean && make -s -C emu sim && make -s -C emu smoke
sim: game_init seed=1
sim: headless ok — 60 frames @ 16 ms dt, seed 1, 985 ink pixels
smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes
$ ls -l emu/build/smoke.pbm
-rw-r--r-- 1 hermes hermes 1034 ... emu/build/smoke.pbm
```

Base `3bce850` smoke also reports **985 ink pixels / 1034-byte PBM**, so the
render perf pass is pixel-identical at the smoke level too.

### Device build (ufbt)

```console
$ /home/hermes/pocket-angler/.venv/bin/ufbt
...
	LINK	/home/hermes/.ufbt/build/pocket_angler_d.elf
	APPMETA	/home/hermes/.ufbt/build/pocket_angler.fap
	INSTALL	.../dist/debug/pocket_angler_d.elf
	CDB	.../.vscode/compile_commands.json
	FAP	/home/hermes/.ufbt/build/pocket_angler.fap
	FASTFAP	/home/hermes/.ufbt/build/pocket_angler.fap
	INSTALL	.../dist/pocket_angler.fap
	APPCHK	/home/hermes/.ufbt/build/pocket_angler.fap
		Target: 7, API: 88.2
```

`sources=["src/*.c*", "src/*/*.c*"]`; `find src -name '*.c' | wc -l` = **18**.
`.vscode/compile_commands.json` has **18 entries, all `src/**/*.c`** (main.c,
10 `src/game/*.c`, 7 `src/render/*.c`), with no `tools/` or `emu/` entries.
`icon.png` is a 10x10 1-bit PNG.

### Device glue harnesses

```console
$ sh tools/device-furi-sim.sh
== prefix catch ==
... fight end screen=7 result=0 time=11979ms tension=519 dist=0
CAUGHT
exit=0
== current catch ==
... fight end screen=7 result=0 time=11979ms tension=519 dist=0
CAUGHT
exit=0
== prefix --queue ==
queue: device events pushed=21 dropped=13
exit=1
== current --queue ==
queue: device events pushed=21 dropped=0
exit=0

$ sh tools/device-furi-fw.sh
######## prefix ########
== catch ==
... fw: gui_q_overflows=0 gui_discarded=0 vp_lockup_warnings=2 ... storage_stalls=0 ...
CAUGHT
exit=0
######## current ########
== catch ==
... fw: gui_q_overflows=0 gui_discarded=0 vp_lockup_warnings=0 notif_calls=7 notif_max_depth=2 notif_blocked=0 notif_max_dur=250 storage_stalls=0 storage_stall_ms=0
CAUGHT
exit=0
```

Both harnesses build the real `src/main.c` (base prefix is `54977d3:src/main.c`).

### Core bug-hunt checks

```console
$ clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I emu/include \
    tools/hunt-core-checks.c src/game/game.c src/game/input.c src/game/shop.c \
    src/game/cast.c src/game/data.c src/game/fight.c src/game/fish.c \
    src/game/line.c src/game/util.c src/game/save.c -o /tmp/hunt-core-checks \
  && /tmp/hunt-core-checks
bob: above=199 below=199
trip end: screen=8 casts_left=0 total_casts=6 save_dirty=1
telegraph: true_frames=80
```

### Render perf equivalence (base `3bce850` vs this tree)

```console
$ sh tools/perf-render-run.sh <base> --mode trace --dt 16 --hashlog /tmp/pr_base_16.txt
$ sh tools/perf-render-run.sh <tree> --mode trace --dt 16 --hashlog /tmp/pr_cur_16.txt
$ cmp /tmp/pr_base_16.txt /tmp/pr_cur_16.txt && echo IDENTICAL
IDENTICAL
# dt=16 (5 seeds, 32347 frames):
TRACE seed=1 dt=16 frames=6258 digest=43a1dee3aeca5ce2
TRACE seed=2 dt=16 frames=6269 digest=f7ba7bf9742fa816
TRACE seed=3 dt=16 frames=6371 digest=e8cdac596761554e
TRACE seed=4 dt=16 frames=6453 digest=c51fac1bd1dbc0f9
TRACE seed=5 dt=16 frames=6996 digest=684245c737cfc4a6

$ sh tools/perf-render-run.sh <base> --mode trace --dt 33 --hashlog /tmp/pr_base_33.txt
$ sh tools/perf-render-run.sh <tree> --mode trace --dt 33 --hashlog /tmp/pr_cur_33.txt
$ cmp /tmp/pr_base_33.txt /tmp/pr_cur_33.txt && echo IDENTICAL
IDENTICAL
# dt=33 (5 seeds):
TRACE seed=1 dt=33 frames=3152 digest=704d1485a7fd24c6
TRACE seed=2 dt=33 frames=3082 digest=5418e491d76b212c
TRACE seed=3 dt=33 frames=3139 digest=bbd07e1be49c4de3
TRACE seed=4 dt=33 frames=3103 digest=ba6c8d82e13e6caf
TRACE seed=5 dt=33 frames=3474 digest=70196f3bf10bb432
```

### Simulation perf equivalence + sanitizer

```console
# built against base src/game/*.c and against this tree's src/game/*.c
$ /tmp/g trace 400 > /tmp/gt_base.txt
$ /tmp/g trace 400 > /tmp/gt_cur.txt
$ cmp /tmp/gt_base.txt /tmp/gt_cur.txt && echo IDENTICAL
IDENTICAL
sizeof(GameState)=680
seed=01 dt=16 hash=1396e316ccd5d491
...
seed=20 dt=33 hash=3f0c3e4d81483c21
combined=5d2edf5af1e24f1b

$ clang -std=c11 -O1 -g -w -fsanitize=address,undefined -fno-omit-frame-pointer \
    -Isrc -Isrc/game -Isrc/render -Iemu/include -Iemu/shim -Iemu/shim/u8g2 \
    tools/perf-game-trace.c src/game/*.c -o /tmp/g_san && /tmp/g_san trace 400 > /tmp/gt_san.txt
$ cmp /tmp/gt_cur.txt /tmp/gt_san.txt && echo IDENTICAL
IDENTICAL   # exit 0, no ASan/UBSan diagnostics
```

### Sprite regeneration, dev server, strict per-file syntax

```console
$ python3 tools/gen_sprites.py
wrote src/render/sprites.h          # git diff --stat is empty (no diff)
$ node --check emu/dev.mjs && echo OK
OK
# every src/game/*.c and src/render/*.c:
clang -std=c11 -Wall -Wextra -Werror -fsyntax-only -Isrc -Isrc/game -Isrc/render \
  -Iemu/include -Iemu/shim -Iemu/shim/u8g2 <file>   -> all pass
# src/main.c with -Itools/device-mock -> pass
```

`tools/verify-autoplay.c` builds with the header command and runs clean
(`autoplay nseeds=200 ... caught/in_trip=1200 ... landed_without_fish=0`).

## Cold-read checks

- **FAP manifest/entry**: `pocket_angler_app` defined once in `src/main.c` and
  referenced once in `application.fam`; manifest `sources` only cover
  `src/*.c*`/`src/*/*.c*`, so `tools/` and `emu/` are never in the FAP.
  `dist/pocket_angler.fap` has no `emu`/`sim_`/`hunt`/`perf_` symbols or
  host paths (`nm`, `strings`); `icon.png` exists and is 10x10.
- **purity**: only `src/main.c` includes furi/storage/notification headers;
  `src/game/*` and `src/render/*` include only `game.h`, `render.h`,
  `sprites.h` and SDK `gui/canvas.h`/`input/input.h`.
- **strings**: no non-ASCII/wide literals anywhere in `src/` or
  `application.fam`; no `/home/` or `/Users/` paths in `src/`, `tools/`,
  manifests or Makefiles.
- **main.c ↔ game.h**: all game symbols used by `main.c` (`game_init`,
  `game_update`, `game_on_input`, `game_draw`, `game_take_sfx`,
  `save_serialize`, `save_parse`, plus `SAVE_BYTES`) exist in `game.h` with
  matching signatures; 68-byte save layout in `save.c` matches the README
  (`save_a.bin`/`save_b.bin`, PANG, version, u16 generation, CRC16).
- **tools/ history references**: both `device-furi-*.sh` use
  `git show 54977d3:src/main.c`; commit `54977d3`, `3bce850`, `71f3774` all
  exist in the repo. Shell syntax checks pass (`sh -n`).
- **perf-sim review**: fish.c skips per-step lure work when not in water and
  hoists `zone_bits`; `lure_ready` reduces exactly to the old predicate.
  line.c int32 math is bounded (node coords 0..127000, `d` < 2^31) and the
  32-bit Newton `isqrt_u32` is exact; bit-exactness confirmed by the trace and
  the sanitizer run.
- **render review**: `draw_fight` now relies on its clamps (`max_top_y=47`,
  `fy<=47`, water `max_y=HUD_Y-1`) instead of repainting the white HUD box;
  fish/rope cannot reach rows >=52. `draw_fish_population` sets transparent
  bitmap mode and `draw_fish()` restores it around scale-1 calls; scale>1
  (result card) still takes the opaque path. `draw_status` memo only caches
  `canvas_string_width` for `FontSecondary`, which is set at the top of
  `game_draw()` and all `draw_status` callers run before any font change.
  Framebuffer equivalence (above) confirms both screens match pixel-for-pixel.
- **docs**: README file map matches the tree (18 `.c`, `src/game` 10,
  `src/render` 7 + `sprites.h`, `save.c` 68 bytes); `tools/` and `emu/` claims
  match actual files/endpoints. Added README "Tools & test harnesses" +
  "Verification gates"; fixed stale "on the Mac"/macOS wording in
  `emu/README.md`.

## Findings

| # | Severity | Status | Item |
|---|---|---|---|
| 1 | Low | **Fixed** | `README.md` had no description of the new `tools/` harnesses or verification gates (only `gen_sprites.py` in the layout). Added "Tools & test harnesses" (every script/harness, one line each) and a "Verification gates" block. |
| 2 | Low | **Fixed** | `emu/README.md:6,37` claimed the sim is built "on the Mac" / required macOS first. Now Linux-or-macOS, "on the host". |
| 3 | Low | **Deferred (blocked)** | `CLAUDE.md:4-10` still says branches are created from/merged into `main` (repo integrates on `dev`), and `CLAUDE.md:21` says `main.c` is "the only file in `src/`" (it is the only file directly in `src/`). A write to this protected agent-instruction file was blocked by the tool guard (approval timed out); no retry attempted. |
| 4 | Low | Deferred | `tools/gen_sprites.py:107` calls `out.relative_to(Path.cwd())` in its success print, so running it from outside the repo root writes the file then raises `ValueError`. Documented invocation (repo root) works; regenerated file was diff-free. |
| 5 | Low | Deferred | `emu/dev.mjs` `serveStatic` sends a body for `HEAD` requests. Not used by browser/smoke; pre-existing cosmetic HTTP nit. |
| 6 | Nit | Deferred | `src/render/play.c` has no trailing newline at EOF (pre-existing). |
| 7 | Info | Deferred | Historical `prs/bug-hunt-ui.md` and `prs/targeted-flipper-catch.md` quote 987 ink pixels; assembled tree and base `3bce850` both report 985 (1034-byte PBM). Reports left as historical records. |
| 8 | Info | Deferred | `src/render/hud.c` `draw_status` static width cache is keyed only by the right-hand string, implicitly assuming `FontSecondary`; all current call sites satisfy that (verified). Latent maintenance trap only. |

No source-code change was required; equivalence harnesses were not affected by
the documentation edits.

## Not verifiable off-hardware

- Actual Flipper execution of `dist/pocket_angler.fap` (real ARM timing,
  30 FPS loop under load, GUI/ViewPort/Notification scheduling, SD write
  stalls/power-loss, backlight, piezo cue timing). The `device-furi-*`
  harnesses model the 1.5.1 pipeline but are host mocks.
- APPCHK validates target/API compatibility only; it cannot prove the FAP
  launches on a specific firmware build.
- Physical input feel / difficulty for a human player.
