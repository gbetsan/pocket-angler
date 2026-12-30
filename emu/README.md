# Pocket Angler — host simulator & browser dev loop

A dev-only, hot-reload simulator for the pure C game modules in `../src/`
(`game/*.c`, `render/*.c`, `game/game.h`, `render/sprites.h` - every source
except `main.c`, the Flipper glue).
It compiles the game natively on the host against a tiny Flipper SDK shim
(Canvas + InputKey), runs a 60 Hz loop, and streams the real 128×64 1-bit
framebuffer to a browser page with keyboard / on-screen gamepad input.

No `.fap` build, no USB, no Emscripten, no npm packages:

```
edit src/**  ─save─►  make -s sim (clang, ~0.2–0.4 s)  ─►  respawn sim (~30 ms)
                                                           │ stdout: 1024-byte frames
browser <canvas> 128×64 ◄── SSE /events ◄── dev.mjs ◄──────┘
       │
       └── keydown/keyup/pad ──► POST /key ──► dev.mjs ──► sim stdin
```

The same `src/` sources still build for the device with `ufbt` — the emulator
never touches the FAP toolchain. Push to the Flipper only when ready
(`POST /launch` button or `ufbt launch` in the repo root).

## Quickstart

```bash
cd emu
make dev                  # builds ../src + shim, watches, serves http://127.0.0.1:5173/
```

Open the printed URL (5173, or the next free port if it is busy). Edit
any `../src/**/*.c` or `../src/**/*.h` file, save, and watch the browser update — the sim
process restarts on a fresh build, so the game starts from `game_init()` again.

Requirements:

- Linux or macOS: `clang` and `make`.
- `node` ≥ 18 (tested on Node 22) for the dev server. Zero npm dependencies;
  `make sim` / `make smoke` do not need Node at all.
- No Emscripten, no Python, no `ufbt` for the simulator.

### Make targets

| Command | What it does |
|---|---|
| `make sim` | Build `build/sim` with system `clang` (never `ufbt`). |
| `make dev` | Watcher + rebuild + dev server + browser page. |
| `make smoke` | `./build/sim --headless 60 --seed 1 --dump-pbm build/smoke.pbm` and check the PBM. |
| `make barcheck` | Host check of `draw_play_bar()`: rows 7..63 stay clear, halo only clears, coin widths match the table. |
| `make clean` | Remove `build/`. |

### Overrides (e.g. a mock game kept outside the repo)

```bash
make sim   GAME_SRC=/tmp/emu-mock/game.c GAME_INC=/tmp/emu-mock
make smoke GAME_SRC=/tmp/emu-mock/game.c GAME_INC=/tmp/emu-mock
make dev   GAME_SRC=/tmp/emu-mock/game.c GAME_INC=/tmp/emu-mock   # or prefix with GAME_SRC=... GAME_INC=...
```

Defaults: `GAME_DIR=../src` (all `*.c` in `src/` and one level of subfolders,
except `main.c`), `GAME_INC=../src` (with `game/` and `render/` on the include
path). Any `*.h` in `GAME_INC` or its subfolders is a build dependency, and
switching `GAME_SRC`/`GAME_INC` always forces a relink
(tracked in `build/config.stamp`). `dev.mjs` also reads `PORT` (default 5173)
and `SIM_SEED` (default: random per build).

## Keeping the emulator out of the FAP build (important)

`ufbt` collects an app's sources from the root directory using the globs in
`application.fam`'s `sources`. The glob is not recursive, so the root manifest
lists both `src/` levels explicitly and points only at the game modules:

```python
sources=["src/*.c*", "src/*/*.c*"],
```

so this `emu/` folder (sim_main.c, shim/*.c, vendored u8g2) is never compiled
into the `.fap`. The simulator only ever compiles with `clang` via this
Makefile.

## Using the page

- **Keyboard** (layout-independent `event.code`; auto-repeat is ignored):

  | Flipper | Keys |
  |---|---|
  | Up / Down / Left / Right | Arrow keys or `W` / `S` / `A` / `D` |
  | OK | `Enter`, `Space`, `Z` |
  | Back | `Escape`, `Backspace`, `X` |

  Each key sends a press (`down`) and a release (`up`) to
  `game_on_input(state, key, pressed)` — both events, as on device. Key
  presses/releases are physical events only: long-press and auto-repeat
  (`InputTypeLong` / `InputTypeRepeat`) are not synthesised.
- **On-screen pad**: the six Flipper buttons work with mouse or touch.
- **Restart game** → `POST /reset` (new seed, re-runs `game_init`).
- **Stop sim** → `POST /quit`. Any key press or Restart starts a fresh sim.
- **Run on Flipper** → `POST /launch`, runs `../.venv/bin/ufbt launch` (or
  `ufbt` on `PATH`) in the repo root and streams its output into the page.
  Requires a data-capable USB cable and qFlipper / Flipper Lab closed. This is
  the only action that touches the device; it is independent of the sim.
- The status line shows connection, liveness, client-side frame rate and the
  last build time. Compile errors appear as an overlay with clang's stderr;
  the last good build keeps running until the next successful build.
- The simulator is paused while no page is connected, and resumes when one
  connects (also after the dev server restarts the sim).

## Simulator (`build/sim`) interface

```
sim [--seed N] [--headless N] [--dump-pbm FILE] [--help]

stdout : raw 1024-byte frames at ~60 Hz
         fb[(y >> 3) * 128 + x], bit (y & 7); 1 = ink  (same as canvas_get_buffer() on device)
stdin  : key <up|down|left|right|ok|back> <down|up>
         reset | pause | resume | quit     (EOF on stdin also exits)
stderr : logs
```

- The loop is paced by `CLOCK_MONOTONIC` at 60 Hz. `game_update(dt_ms)` gets the
  real elapsed integer milliseconds, `dt == 0` is skipped, and `dt` is clamped
  to 50 ms so a stalled host cannot teleport the game.
- Every frame starts from `canvas_reset()` (buffer cleared, black ink,
  `FontSecondary`), then `game_draw(&canvas, &state)` — like the GUI's redraw.
- When `game_on_input` returns `true` (exit request), the sim stops calling
  `game_update`/`game_draw` and renders **APP EXITED — press any key to
  restart**; any key press or `reset` starts a new game (`game_init`, new seed).
- `--headless N`: no stdin/stdout frames; runs N frames with a fixed 16 ms dt
  and exits 0 (smoke tests, PBM stills, CI). `--dump-pbm FILE` writes the last
  frame as binary PBM (P4), 1 = ink.
- If stdout closes, the sim exits; it is owned by `dev.mjs` when run via
  `make dev`.

## Dev server (`dev.mjs`) endpoints

| Endpoint | Purpose |
|---|---|
| `GET /` `/app.js` `/style.css` | Static page from `web/` (no-store). |
| `GET /events` | SSE: `retry`, `status`, `frame` (base64 of 1024 bytes), `build-ok` `{ms}`, `build-error` `{message}` (clang stderr), `reload` (web assets changed), `launch-output` `{text}`, `launch-done` `{code}`. |
| `POST /key` | JSON `{name: "up"\|"down"\|"left"\|"right"\|"ok"\|"back", action: "down"\|"up"}`. |
| `POST /reset`, `POST /quit` | Restart the game / stop the sim. |
| `POST /launch` | Run `ufbt launch` in the repo root (optional; streams output on SSE). |

`dev.mjs` watches `GAME_INC` recursively (`*.c`/`*.h` in `src/` and its
subfolders), `emu/shim/` (+ `emu/include/`), `sim_main.c`
and `emu/web/` (150 ms debounce). Builds use `make -s sim` with `clang` only;
compile errors are reported over SSE and leave the previous sim untouched. The
server binds to `127.0.0.1` and rejects POSTs whose `Host` header is not
localhost.

## Layout

```
emu/
├── Makefile              # sim / dev / smoke / clean (+ GAME_SRC, GAME_INC overrides)
├── dev.mjs               # zero-dependency Node dev server + watcher
├── sim_main.c            # 60 Hz loop, stdin commands, stdout frames, headless mode
├── include/gui/canvas.h  # hand-written shim header (SDK names/enums/signatures)
├── include/input/input.h # InputKey / InputType / InputEvent
├── shim/canvas_host.h    # host-only: struct Canvas + canvas_host_init()
├── shim/canvas.c         # Canvas API implemented on the firmware's u8g2
├── shim/input.c          # input_get_key_name / input_get_type_name
├── shim/u8g2/            # vendored u8g2 core + 4 fonts + host glue (BSD-2-Clause, headers kept)
│   └── u8g2_host_missing.c  # stubs for unused kerning/capture symbols
├── web/                  # index.html, app.js, style.css (128×64 canvas at 6×)
├── build/                # outputs (git-ignored via emu/.gitignore)
└── README.md
```

## Fidelity: what matches the device, what does not

**Matches (pixel-exact where possible):**

- Drawing is done by the *same* u8g2 library and drawing code the firmware uses
  (`u8g2_ll_hvline_vertical_top_lsb`, `u8g2_DrawUTF8`, `u8g2_GetUTF8Width`, …),
  with the firmware's four font arrays: `FontPrimary → u8g2_font_helvB08_tr`,
  `FontSecondary → u8g2_font_haxrcorp4089_tr`, `FontKeyboard → u8g2_font_profont11_mr`,
  `FontBigNumbers → u8g2_font_profont22_tn`, and the same `canvas_reset()`
  defaults (white clear, `ColorBlack`, `FontSecondary`).
- Text alignment: `canvas_draw_str(y)` is a baseline; `canvas_draw_str_aligned`
  offsets by measured UTF-8 width and `u8g2_GetAscent()` (not box height), as
  in `applications/services/gui/canvas.c`. `canvas_current_font_height` adds +1
  for haxrcorp, as on device.
- `canvas_clear` always blanks to white; `ColorWhite`/`ColorBlack`/`ColorXOR`
  semantics; `canvas_draw_triangle` uses the firmware's three-line construction;
  `canvas_draw_xbm` is the firmware's XBM routine (LSB-first bit inside each
  byte, row-major, rows padded to whole bytes; ink = draw color, background =
  opposite color unless transparent bitmap mode is set via `canvas_set_bitmap_mode`).
- Framebuffer: 1024 bytes, layout identical to the device's `canvas_get_buffer()`,
  so sim frames and device captures are byte-comparable.
- Input: `game_on_input()` receives both press and release; `InputKey` order
  (Up, Down, Right, Left, Ok, Back) and enum values match the SDK.

**Not emulated / differs:**

- No `main.c`, ViewPort/GUI service, FuriMessageQueue/timers, Storage/SD
  (best scores), notifications, LED/vibration, backlight or peripherals. Anything
  that depends on those must be checked on hardware.
- No `InputTypeShort/Long/Repeat` synthesis or key auto-repeat: only
  Press/Release are delivered. If the game needs a held-button repeat, add it
  here deliberately.
- Timing is host real-time: ~16–17 ms integer dt at 60 Hz, clamped to 50 ms.
  The device's queue-wait cadence and `furi_get_tick()` jitter will differ.
- 64-bit host vs 32-bit ARM (`size_t`/`long`, struct padding, `printf` length
  modifiers): the game's fixed-width integer math is unaffected.
- The shim is hand-written and compile-checked only by the host build. `ufbt`
  remains the authority on SDK drift; if the game starts using a new SDK symbol
  the host build fails until the shim or game is adjusted. Icons
  (`canvas_draw_icon`, icon assets) are not shimmed — XBM sprites only.
- Header-only API subset: `canvas_clear`, `set_color`, `set_font`, `reset`,
  `draw_dot`, `draw_line`, `draw_box`, `draw_frame`, `draw_circle`,
  `draw_disc`, `draw_triangle`, `draw_xbm`, `draw_str`, `draw_str_aligned`,
  `string_width`, `current_font_height`, `width`, `height`, `set_bitmap_mode`,
  `get_buffer`, `get_buffer_size`, `commit` (no-op). There is no
  `canvas_draw_pixel` in the SDK — the single-pixel call is `canvas_draw_dot`.

## Vendored u8g2

`shim/u8g2/` contains a subset of the U8g2 core from
`flipperzero-firmware/lib/u8g2` (BSD-2-Clause; license headers retained in
every file), plus the four font arrays extracted from its `u8g2_fonts.c` into
`fonts_subset.c`. Compiled with warnings suppressed (`-w`) as third-party code;
our own sources build under `-Wall -Wextra`.

## Troubleshooting

- **Port busy** — `dev.mjs` tries 5173, 5174, … and prints the final URL.
- **Build error overlay on first start** — check that `../src/game/game.c` exists and
  compiles; the overlay shows clang's stderr and updates when you save.
- **Blank screen** — the page only receives frames while connected; confirm
  the status line says *live* and a recent build time.
- **`ufbt` fails at the repo root** — make sure `application.fam` still has
  `sources=["src/*.c*", "src/*/*.c*"]` (see above).
- **Run on Flipper does nothing** — close qFlipper / Flipper Lab, use a USB
  data cable, and confirm `ufbt launch` works from the repo root in a terminal.