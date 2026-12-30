# Targeted device catch fix (agent/bug-device)

Branch: `agent/bug-device` (based on `dev`, base commit `54977d3`).

Scope: `src/main.c` (device glue) plus an optional host harness under
`tools/device-*`.  The pure game modules (`src/game*.c`, `src/save.c`,
`src/render*.c`) are unchanged.

## Root cause

The Flipper's input service emits **more than just the two events the game
consumes**.  In firmware 1.5.1:

* `applications/services/input/input.c:145-154`: on a quick release it publishes
  `InputTypeShort` **and then** `InputTypeRelease`; the press edge is
  `InputTypePress`.  So a single tap is 3 events.
* `applications/services/input/input.c:36-52` (`input_press_timer_callback`):
  while a key is held it publishes `InputTypeLong` (at ~300 ms) and then
  `InputTypeRepeat` every 150 ms.

`src/main.c` (base `54977d3`) did this:

* `src/main.c:23`: `#define INPUT_QUEUE_SIZE 8u`
* `src/main.c:280-283` (`input_callback`, runs on the GUI thread):
  ```c
  FuriMessageQueue* queue = context;
  furi_message_queue_put(queue, input_event, 0);   // 0 = drop when full
  ```
  Every `InputEvent` type was enqueued, including `Short`/`Long`/`Repeat`
  which `game_on_input` never handles (`src/game.c:409-483` is a
  press/release edge machine; `game_on_input` is only called for
  `InputTypePress`/`InputTypeRelease` at `src/main.c:326-330`).
* `src/main.c:324-340`: the main loop calls
  `furi_message_queue_get(app->input_queue, &event, wait)` **once** per loop
  iteration (one event), then does the frame check; the only consumer of the
  queue is this app thread, and `furi_message_queue_put(..., 0)` is lossy.

The queue therefore holds 8 *raw* device events, not 8 button edges.  The
events the game actually needs are **edges**:

* `Press` lost -> the game never sees a strike (`game.c:134-140`
  `wait_on_ok` -> `hook_fish`): "the fish never gets hooked".
* `Release` lost -> `state->holding` stays `true` for the whole fight
  (`game_fight.c:195, 205-207`: holding through a run adds tension and snaps at
  `SNAP_HOLD_MS = 350 ms`): "the fight always fails".
* The same loss hits the cast (`ScreenCast` needs the `Release` to call
  `cast_lock`, `game.c:368-380`) and the fight/retrieve `Down` hold
  (`game.c:390-403`).

### Why the host emulator does not show it

`emu/sim_main.c:173-210` delivers synthetic `press`/`release` commands straight
to `game_on_input()` and never constructs the device's `Short`/`Long`/`Repeat`
events or the app's 8-slot queue.  The pure game is identical; the device glue
is the only difference.

### What is *not* the cause: the sound cues

The task hints at `notification_message()` blocking for the `message_delay_*`
sequence.  In firmware 1.5.1 it does not:

* `applications/services/notification/notification_app_api.c:6-13`:
  `notification_message()` is only
  `furi_message_queue_put(app->queue, &m, FuriWaitForever)` (the blocking
  variant is the separate `notification_message_block()`); the queue is
  8 messages (`notification_app.c:517`).
* The sequence delays run on the notification service thread
  (`notification_app.c:329` `furi_delay_ms(...)`, `notification_app.c:591-618`
  `notification_srv`), not in the caller.
* `main.c` drains at most one cue per frame (`game_take_sfx`/`play_sfx`,
  `src/main.c:362-372`).  A recorded 6-cast run produced 7 cues total, with a
  minimum gap of 4 frames = 132 ms and durations 25-250 ms, so the 8-slot
  notification queue never fills.  Confirmed by the harness's cue log
  (`sfx calls=7` for a ~12 s fight/cast; see below).

The 30 FPS `dt` clamp is also not it: the game runs a fixed 5 ms simulation
step (`game.c:271-282`), so 33 ms frames and 100 ms stalls both consume the
same 5 ms steps.  A pure-game sweep of 300 seeds x 3 casts passes at 16 ms,
33 ms and 100 ms `dt` (900/900 catches at each rate), and the fixed harness
catches at 30 FPS.

## Fix (all in `src/main.c`)

1. `src/main.c:290-297` (`input_callback`): drop the device-only event types
   before the queue; only `InputTypePress`/`InputTypeRelease` are enqueued.
   `Short`/`Long`/`Repeat` are never used by the game and no longer consume
   slots.
2. `src/main.c:27`: `INPUT_QUEUE_SIZE` 8 -> 32 (room for 16 queued button
   edges; still a fixed, bounded `FuriMessageQueue`).
3. `src/main.c:342-354`: drain **all** queued edges before the frame update
   (first `furi_message_queue_get` uses the wait, the rest use timeout 0), so a
   press/release pair for a tap is handled in the same frame and never held
   over.
4. `src/main.c:376-380`: one `view_port_update()` per rendered frame instead of
   one per input event.  The SDK's own guidance is "call `view_port_update()`
   once per rendered frame, not after every input event"; per-event updates
   also take the viewport mutex with a 2-tick timeout while the GUI thread may
   hold it in `view_port_draw`.

No game balance, no pure-module API and no `src/game*.c`/`save.c` code changed.
The device build and smoke script are unchanged.

## How it was verified

All commands run in `/home/hermes/worktrees/pa-bug-device`.

### 1. Host emulator + smoke

```
$ make -s -C emu sim && make -s -C emu smoke
sim: game_init seed=1
sim: headless ok — 60 frames @ 16 ms dt, seed 1, 987 ink pixels
smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes
```

### 2. Device FAP build (strict `-Wall -Wextra -Werror`)

```
$ /home/hermes/pocket-angler/.venv/bin/ufbt
...
FAP /home/hermes/.ufbt/build/pocket_angler.fap
FASTFAP /home/hermes/.ufbt/build/pocket_angler.fap
INSTALL /home/hermes/worktrees/pa-bug-device/dist/pocket_angler.fap
APPCHK /home/hermes/.ufbt/build/pocket_angler.fap
        Target: 7, API: 88.2
```

`dist/pocket_angler.fap` is produced.

### 3. Deterministic device-glue harness (`tools/device-furi-sim.sh`)

`tools/device-furi-sim.c` compiles the **real `src/main.c`** and the pure game
modules against a mock Furi/GUI/Notification/Storage
(`tools/device-furi-mock.c` + `tools/device-mock/`), drives a scripted 30 FPS
player (title -> mode -> dock -> cast -> wait for bite -> strike -> reel fight)
and emits the device's raw input event stream (`Press`, `Short`, `Long`,
`Repeat`, `Release`) into the ViewPort input callback.  The script builds the
same harness against the base `src/main.c` (`54977d3`) and the fixed tree:

```
$ sh tools/device-furi-sim.sh
== prefix catch ==     (base main.c)
start screen=0
cast screen=3
after cast: screen=4 float_x=70 power=445 perfect=1
bite at t=96ms age=5 window=1095
strike: age=135 window=965 -> screen=5
fight end screen=7 result=0 time=12012ms tension=514 dist=0
sfx calls=7 total_ms=600
CAUGHT
exit=0
== current catch ==    (fixed main.c)
bite at t=96ms age=5 window=1095
strike: age=135 window=965 -> screen=5
fight end screen=7 result=0 time=11979ms tension=519 dist=0
sfx calls=7 total_ms=600
CAUGHT
exit=0
== prefix --queue ==
queue: device events pushed=21 dropped=13
exit=1
== current --queue ==
queue: device events pushed=21 dropped=0
exit=0
```

`--queue` holds the app thread (so it cannot drain), pushes 5 device taps
(5 x Press+Short+Release) and one 900 ms hold (Press + Long + repeats +
Release) = 21 raw device events, then releases the thread.  The base 8-slot
queue drops **13 of 21**; the fixed build drops **0**.  Note the base build's
`catch` still succeeds when the app thread happens to keep up, which is why
this was a device-only, intermittent edge-loss bug rather than a pure-logic
one.

`--queue` models the device event stream from `input.c`; it does not model the
real notification service thread (the source analysis above shows that path is
non-blocking).

## What could not be tested

* No physical Flipper Zero was attached: the `.fap` was compiled and checked,
  not launched on hardware.  The device input timing (`Short` before `Release`,
  `Long`/`Repeat` cadence) is taken from the 1.5.1 firmware sources and the
  harness models it explicitly.
* The real panel's slow refresh and the GUI service's 2 KB stack were not
  exercised; only the draw callback was called from the mock.

## Risks

* `InputTypeShort`/`InputTypeLong`/`InputTypeRepeat` are now dropped in
  `main.c`'s callback.  The game never handled them (only `Press`/`Release`),
  and the pause overlay/Back action still works on `InputTypePress`; if a
  future feature wants `Long`/`Repeat`, the callback is the single place to
  re-enable them.
* Input-driven redraw latency increases from "immediate" to at most one frame
  (33 ms), because `view_port_update()` is now only in the frame path.  The
  GUI already coalesces redraws, so this is the same visible frame.
* The queue is still bounded (32): a device stall longer than the event burst
  could still drop a `Press`/`Release`.  Truly lossless delivery would need an
  SPSC ring buffer in `main.c`; not done because the 32-slot queue with only
  two edge types leaves ample headroom and keeps the Furi queue's blocking
  wake-up.

## Deferred required change in game code

None.  The pure game modules are unchanged and the core simulation/rendering
fixes belong to the parallel `agent/bug-core` / `agent/bug-ui` branches.
