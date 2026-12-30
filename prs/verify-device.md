# Verification of the device-only catch fix (agent/verify-device)

Branch `agent/verify-device`, based on `dev` (`3bce850`).  Scope: verify the
previous `agent/bug-device` fix in `src/main.c`, model the Flipper 1.5.1
firmware pipeline faithfully in the host harness, and try to find a *different*
device-only reason the owner could not catch a fish.

**Verdict: C** - no deterministic device-only code defect in `src/main.c`
explains "impossible to catch a fish".  The previous fix (drop
Short/Long/Repeat before the app queue, depth 32, drain every edge before the
frame, one `view_port_update` per frame) fixes a *real* but intermittent
input-loss bug.  That bug cannot lose the strike on the unfixed code in any
realistic catch sequence, because the only blocking call long enough to fill
the 8-slot queue is `write_save()` at `land_fish()` - i.e. **after** the fish is
caught.  High confidence (see experiments).  The most likely remaining causes
are operational/hardware (owner's build, save, card, or fight difficulty for a
human); the on-hardware checklist at the bottom distinguishes them in 5 min.

No change to `src/main.c`: the existing fix is correct and I did not weaken it.

---

## 1. What was modelled (firmware 1.5.1 sources)

The existing mock (`tools/device-furi-mock.c` + `tools/device-mock/`) called the
app's input callback directly with Press/Short/Release and had no GUI queue,
no GUI complementarity check, no ViewPort mutex, no notification queue and no
timing for input-service event generation.  I extended it
(`tools/device-furi-fw.c`, `tools/device-furi-fw.sh`, additions to
`tools/device-furi-mock.c`) so the scripted player's physical button
presses go through the same pipeline as the hardware:

| Firmware behaviour | Source (flipperzero-firmware 1.5.1) | Model |
|---|---|---|
| Press timer period 150 ms, `Long` on the 2nd callback (300 ms), `Repeat` from the 3rd (450 ms) then every 150 ms | `applications/services/input/input.c:13-14, 36-51` | `mock_fw_advance()` pin state machine, emitted at fake-clock time |
| Press starts the timer; release stops it, emits `Short` if `press_counter < 2` **before** `Release` | `applications/services/input/input.c:137-155` | `mock_input_pin()`; `Short` is emitted before `Release` exactly as hardware |
| GUI input queue depth 8, `gui_input_events_callback()` puts with `FuriWaitForever` from the input service thread | `applications/services/gui/gui.c:45-53, 542` | `gui_queue_put()` (8 slots) / `g_gui_q_overflows` |
| `gui_input()` complementarity (`ongoing_input` bit per key; Short/Long/Repeat discarded if the bit is not held; `ongoing_input_view_port` set on the first Press and used for Release; `view_port_input()` called under `gui->mutex`) | `applications/services/gui/gui.c:273-339` | `fw_gui_input()` |
| `gui_redraw()` calls `view_port_draw()`; `gui_srv()` drains INPUT first, then DRAW on the GUI flag | `applications/services/gui/gui.c:56-66, 243-271, 556-573` | `mock_gui_drain()` then `draw_frame()` in `adv()` |
| `view_port_input()` takes `view_port->mutex` with `FuriWaitForever`; `view_port_update()` takes it with a **2-tick timeout** and logs a lockup warning on failure | `applications/services/gui/view_port.c:182-193, 222-234` | `mock_viewport_hold/release`, `g_vp_lockup_warnings` |
| Notification queue depth 8; `notification_message()` puts with `FuriWaitForever` (blocks the caller only when full); delays run on the notification thread | `applications/services/notification/notification_app_api.c:6-13`; `notification_app.c:517, 329, 591-618` | `g_notif_q[8]`; consumer advances 1 ms per fake ms; `g_notif_max_depth`, `g_notif_blocked`; cue lengths = sum of `delay_*` messages (25-250 ms) |
| GUI service thread stack 2 KB | `applications/services/gui/application.fam` (`stack_size=2 * 1024`) | measured below, not a runtime model |
| App FAP thread stack 4 KB | `application.fam` (`stack_size=4 * 1024`) | measured below |
| Loader has no automatic Back-exit for a FAP; its `view_holder` Back callback is only for the loader's own loading/menu views | `applications/services/gui/view_holder.c:120-205`, `loader.c` | not modelled; analysis |
| 1000 Hz tick; `furi_message_queue_get` timeout is in ticks; queue `put(...,0)` fails with `FuriStatusErrorResource` when full | `furi/core/message_queue.c`; `docs/flipper-display-spec.md:148-158` | fake clock in ms; `furi_message_queue_put` drops/counts on full |
| 30 FPS main loop, `MAX_FRAME_DT_MS=100`, fixed 5 ms sim steps | `src/main.c:21-22`; `src/game/game.c:25-26, 184-195` | unchanged; fw player advances in 1 ms ticks |

The fw harness also models:

* **SD write latency**: `mock_set_storage_latency(ms)` makes the mock
  `storage_file_open(FSAM_WRITE)` block the **app thread** in fake time (the
  test thread keeps advancing the clock, as the device would); `storage_stalls`
  / `storage_stall_ms` report it.  `write_save()` is the only storage write in
  play.
* **A slow GUI draw**: `--draw-ms N` holds the ViewPort mutex and the app's
  `draw_callback` (and hence `game_mutex`) for N ms while drawing.
* **A realistic player**: an input-service pin press/release, a strike only
  after the bite is visible and past the 120 ms lockout, hold/release fight
  control (the same strategy as the existing harness), and optional reaction
  delay (`--player-delay`), cast hold (`--hold`), non-easy save
  (`--save-catches`), and result-screen mashing (`--mash`).

## 2. Experiments and real outputs

All commands run in `/home/hermes/worktrees/pa-verify-device`.

### 2.1 Existing harness (unchanged) still passes both

```
$ sh tools/device-furi-sim.sh
== prefix catch ==
start screen=0
cast screen=3
after cast: screen=4 float_x=70 power=445 perfect=1
bite at t=96ms age=5 window=1095
strike: age=135 window=965 -> screen=5
fight end screen=7 result=0 time=11979ms tension=523 dist=0
sfx calls=7 total_ms=600
CAUGHT
exit=0
== current catch ==
...
CAUGHT
exit=0
== prefix --queue ==
queue: device events pushed=21 dropped=13
exit=1
== current --queue ==
queue: device events pushed=21 dropped=0
exit=0
```

### 2.2 Faithful fw pipeline, unfixed base vs fixed - both catch

```
$ sh tools/device-furi-fw.sh
######## prefix ########
== catch ==
cast1 result=0 bite_t=3088 fight_ms=11959 screen=7 tension=518 dist=0 t=16912
fw: gui_q_overflows=0 gui_discarded=0 vp_lockup_warnings=6 notif_calls=7 notif_max_depth=1 notif_blocked=0 notif_max_dur=250 storage_stalls=0 storage_stall_ms=0
CAUGHT
exit=0
######## current ########
== catch ==
cast1 result=0 bite_t=3214 fight_ms=11992 screen=7 tension=514 dist=0 t=17038
fw: gui_q_overflows=0 gui_discarded=0 vp_lockup_warnings=0 notif_calls=7 notif_max_depth=2 notif_blocked=0 notif_max_dur=250 storage_stalls=0 storage_stall_ms=0
CAUGHT
exit=0
```

Same result for: `--save-catches 1 --player-delay 200` (non-easy save, 200 ms
decision delay), `--hold 1000` (full pull), `--hold 100` (weak cast),
`--draw-ms 15` (slow draw), `--storage-ms 200`.  In every run both prefix and
current end `CAUGHT`, `gui_q_overflows=0`, `notif_blocked=0`,
`notif_max_depth` 1-2.  The only visible difference is
`vp_lockup_warnings` (base: 4-20 because it calls `view_port_update()` after
every input event while the GUI may hold the ViewPort mutex; fixed: 0-1 - the
lone warning is the same 2-tick timeout race on the app thread's once-per-frame
`view_port_update()`, and is non-fatal).

### 2.3 The unfixed queue can drop - but only on the result screen, after landing

The one blocking call during play is `write_save()` at `land_fish()`
(`src/game/fight.c:145` sets `save_dirty`; `src/main.c:374` writes in the same
frame).  With a 300 ms SD write and a player mashing OK while the result is
being shown:

```
$ sh tools/device-furi-fw.sh --quiet --mash --storage-ms 300
######## prefix ########
cast1 result=0 bite_t=3218 fight_ms=11991 screen=7 tension=516 dist=0 t=17042
fw: gui_q_overflows=0 gui_discarded=0 vp_lockup_warnings=4 notif_calls=7 notif_max_depth=2 notif_blocked=0 notif_max_dur=250 storage_stalls=1 storage_stall_ms=300
mash: app_queue_dropped=12
CAUGHT
######## current ########
cast1 result=0 bite_t=3265 fight_ms=11992 screen=7 tension=514 dist=0 t=17089
fw: gui_q_overflows=0 gui_discarded=0 vp_lockup_warnings=0 notif_calls=7 notif_max_depth=2 notif_blocked=0 notif_max_dur=250 storage_stalls=1 storage_stall_ms=300
mash: app_queue_dropped=0
CAUGHT
```

The unfixed app queue drops 12 events (Short/Long/Repeat plus some
Press/Release) while the save blocks the app thread - **after** the fish is
already caught.  The fixed build drops 0.  No `save_dirty` is set anywhere
before/during the cast -> wait -> bite -> strike -> fight path (`grep -rn
save_dirty src/`: only `land_fish`, trip end, pause sound toggle, shop).  So
the base's queue overflow cannot lose the strike/hook press.

### 2.4 Notification queue never reaches 8

The model shows `notif_calls=7`, `notif_max_depth=1..2`, `notif_blocked=0`
over a full cast (including fight).  `main.c` calls `play_sfx()` at most once
per frame (33 ms); the game emits one cue per event (`Bite`, `Hook`, `Thrash`
once per burst, `Landed`, `Snap`/`Escape`, at most 2 `Nibble`s).  Each cue's
delay is 25-250 ms and runs on the notification service thread, so the 8-slot
queue cannot fill during a catch.  `notification_message()`'s
`FuriWaitForever` therefore never blocks the app thread in the catch path.

### 2.5 Pure game sweep (independent of glue)

`tools/verify-autoplay.c` plays full cast -> bite -> strike -> fight -> result
through the pure game API for many seeds, frame rates, save states:

```
$ /tmp/verify-autoplay 100 33 450 0   # 100 seeds, 6 casts each, fresh save
... casts=100 caught/in_trip=600 nohook_or_stuck=0 landed_without_fish=0
$ /tmp/verify-autoplay 100 33 450 1   # same, save.total_catches=1 (non-easy)
... caught/in_trip=600 nohook_or_stuck=0
$ /tmp/verify-autoplay 50 16 450 0    # 60 Hz
... caught/in_trip=300 nohook_or_stuck=0
$ /tmp/verify-autoplay 50 100 450 0   # 10 Hz (dt clamped at 100 ms)
... caught/in_trip=300 nohook_or_stuck=0
```

The pure game is catchable at 16/33/100 ms and on a non-easy save.

### 2.6 Thread stacks - measured, not a failure

`arm-none-eabi-gcc -Os -mcpu=cortex-m4 -mthumb -mfloat-abi=hard
-mfpu=fpv4-sp-d16 -fstack-usage` on every `src/game/*.c` and `src/render/*.c`
(plus the game's `snprintf` call path from the 1.5.1 `firmware.elf`):

| Item | Value |
|---|---|
| App FAP thread stack (`application.fam`) | 4096 bytes |
| App thread max static chain (`pocket_angler_app` 176 + `game_update` 8 + `line_update` 104 + `isqrt_u64` 20, or `read_save_file` 96/`write_save` 104) | ~350-450 bytes (about 10% of 4 KB) |
| GUI service thread stack (`applications/services/gui/application.fam`) | 2048 bytes |
| `game_draw` own max chain (`game_draw` 16 + `draw_cast` 112 + `draw_boat_pose` 88 + `boat_pose` 36; or `draw_cast` 112 + `draw_status` 24 + `snprintf`: `__wrap_snprintf` 24 + `vsnprintf_` 16 + `_vsnprintf` 104 + `_ntoa_long` 68) | <= ~600 bytes including `snprintf` |
| Add SDK GUI frames (`gui_srv` 28, `view_port_draw` 24, `canvas_*` < 100) | still well under 2048 bytes |

So the 2 KB GUI stack and 4 KB app stack are not overflowing during
`game_draw`/`game_update`; no `snprintf` float path is used (`%u`/`%lu` only).
The existing report's "2 KB GUI stack not exercised" is addressed: the
draw-callback chain is small.

### 2.7 30 FPS / `MAX_FRAME_DT_MS` / input ordering

* `game_update` runs the fixed 5 ms `sim_step` loop, so a 33 ms frame and a
  100 ms clamped stall produce the same simulation (autoplay at 33/100 ms
  confirms).
* Device event order is Press -> Short -> Release for a tap, Press -> Long
  (300 ms) -> Repeat (150 ms) -> ... -> Release for a hold (`input.c:36-51,
  137-155`).  `game_on_input()` only consumes Press/Release
  (`src/game/input.c`); the fixed callback drops Short/Long/Repeat before the
  app queue.  The GUI complementarity check never discards the Release (bit is
  set on Press and only cleared on Release; Short comes before Release).
* `Back` is delivered to the FAP's ViewPort; neither the loader nor the GUI
  auto-exits a FAP on Back (`loader.c` / `view_holder.c`); the game only exits
  on Back **Press** at the title screen.  A Back long press does not exit.
* `view_port_update()` timeout path (`view_port.c:187-192`) logs and still
  calls `gui_update()`; `furi_mutex_release()` on a recursive mutex not owned
  returns `FuriStatusErrorResource` (`furi/core/mutex.c`) - the lockup warnings
  the base logs are harmless.  The fixed build avoids them by calling
  `view_port_update()` once per frame.

## 3. Why the previous fix is not the reported cause

The base's input queue can only drop a Press/Release if the app thread is
blocked long enough for 8 raw events to arrive.  In the catch path the app
thread's only blocking calls are:

* `game_mutex` during `draw_callback` - short (ms); the GUI thread is not
  delivering input while it draws, so it cannot fill the app queue;
* `notification_message()` - only if the 8-slot notification queue is full
  (never: max depth 2);
* `write_save()` - only at `land_fish()` (after the catch), trip end, pause
  sound toggle, shop, exit.

Therefore the base catches deterministically on the faithful pipeline.  The
reported "impossible to catch" is not explained by the previous fix.  The most
likely remaining causes are, in order:

1. **Owner's binary/save**: the owner may have been running an older build
   (before `agent/bug-device`) or a save with `total_catches > 0` (the first
   catch is easy only when the save is fresh - `cast_lock()` sets
   `easy_first = (save.total_catches == 0)`).  A non-easy fight is winnable by
   the autoplay but is much harder for a human (bursts, tension); verify by
   checking the save/`total_catches` and trying a fresh save.
2. **Human/gameplay**: the strike is only accepted after the 120 ms lockout,
   and striking during a nibble spooks the fish for 2.5 s and costs a bait
   charge; the fight's bursts need release on `THRASH! LET GO`.  The host
   emulator's direct key path makes the timing easier to perceive.
3. **Owner's hardware/OS**: SD card slowness at the result (base queue drops
   result presses; fixed does not), a flaky OK switch, or a different firmware
   than 1.5.1 (the model uses 1.5.1 sources).

I could not reproduce any deterministic failure of the catch on the unfixed
base with realistic human input + device stalls; the only drops are on the
result screen with a multi-hundred-ms SD stall (fixed avoids them).

## 4. On-hardware test checklist (5 minutes)

Do this on the **fixed** build (`dist/pocket_angler.fap`) and, if possible, the
old build; the expected outcome distinguishes hardware/save from the fix.

1. **Fresh save**: delete `/data/pocket_angler/` (or use a different SD card).
   Launch Pocket Angler.  Title -> Mode Select -> OPEN WATER -> Dock -> CAST.
   *Watch for*: the game starts and `CAST 1/6`.
2. **Cast**: hold OK ~0.5 s, release while the marker is in a solid
   sweet-spot post.  *Watch for*: `CAST 1/6` and the lure flies/sinks; the
   status line does not change screens unexpectedly.
3. **Wait/bite**: let fish swim in.  *Watch for*: a fish approaches, nibbles
   (ripple), then the `!` badge appears.  Do **not** press during the ripple.
4. **Strike**: press OK once, sharply, after the `!` appears (not before
   120 ms and before the badge disappears ~1.1 s later).  *Watch for*: the
   screen changes to `FIGHT` and the tension gauge is drawn.  If it stays on
   WAIT, note whether the fish spooked (nibble window) or the badge was missed.
5. **Fight**: hold OK while the gauge is low; release when `THRASH! LET GO`
   appears or the gauge is near the top.  *Watch for*: the fish lands (result
   card) rather than SNAP/SLACK.  If it always snaps, check whether OK release
   is being seen (pause with Back mid-fight and resume; holding state resets).
6. **Result/next cast**: press OK on the result after it appears; the rod
   resets.  If OK seems ignored for a moment, wait ~0.5 s and press again -
   this is the SD save (the base build can drop result presses; the fixed build
   should not).
7. **Save/state check**: after the catch, quit to dock and re-enter; the log/
   coins should persist.  If the first catch is never easy, inspect
   `/data/pocket_angler/save_a.bin`/`save_b.bin` (any `total_catches > 0`
   disables the easy first catch).
8. **Back**: press Back during play -> pause overlay; press Back again ->
   resume; hold Back ~0.5 s -> it should **not** exit the app (the app has no
   Back-long exit).  Back on the title exits.

## 5. Deferred required changes

None.  No game/render change is required for the catch path.  (If the owner's
save has `total_catches > 0` and the first catch should always be easy, that
would be a design change in `cast_lock()`/`game.h`, not a bug fix; do not
change it here.)
