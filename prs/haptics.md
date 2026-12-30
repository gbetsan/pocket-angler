# Advanced haptics (`agent/haptics`)

Branch `agent/haptics`, worktree `/home/hermes/worktrees/pa-haptics`, base
`dev` @ `dacb871`. The vibrator motor now has 17 distinct, bounded patterns
(one per `GameSfx` bit) composed from the firmware 1.5.1 Notification API, and
haptics has its own pause-menu ON/OFF toggle persisted in the save flags byte.
Sound cues, RNG stream and save size/version are unchanged.

## 1. Firmware facts verified from the 1.5.1 source

Sources inspected: the 1.5.1 tree at `/tmp/fw/applications/services/notification/`
(`notification.h`, `notification_messages.h`, `notification_messages.c`,
`notification_app_api.c`, `notification_app.c`) and the matching SDK headers in
`~/.ufbt/current/sdk_headers/f7_sdk/applications/services/notification/`
(`diff` of `notification.h` / `notification_messages.h` against the tree is
empty).

| fact | source |
|---|---|
| `NotificationSequence` is `typedef const NotificationMessage* NotificationSequence[]` - a NULL-terminated array of message pointers | `notification.h:87` |
| `NotificationMessage` is a public `{ NotificationMessageType type; NotificationMessageData data; }` struct with a public union (`sound`, `led`, `led_blink`, `vibro`, `delay`, `forced_settings`) | `notification.h:30-85` |
| `message_vibro_on` / `message_vibro_off` are `const NotificationMessage` statics (`type = NotificationMessageTypeVibro`, `data.vibro.on = true/false`) usable in a `static const NotificationSequence` array | `notification_messages.c:164-173`, `notification_messages.h` |
| Stock delays are `message_delay_1 / 10 / 25 / 50 / 100 / 250 / 500 / 1000` (`data.delay.length`); there is **no** `message_custom` / `notification_message_custom` in 1.5.1 | `notification_messages.c:118-157`, `notification_messages.h:44-53` |
| Because the message struct is public, exact delay lengths can be defined in `main.c` as `static const NotificationMessage` values (used for 5/15/20/30/40/60/80 ms); the notification service only reads `type` + `data.delay.length` | `notification.h:30-85`, `notification_app.c:314-330` |
| `notification_message()` builds a layer message and calls `furi_message_queue_put(app->queue, &m, FuriWaitForever)` - it returns immediately unless the queue is full | `notification_app_api.c:6-13` |
| The notification queue is 8 messages deep; a 9th `notification_message()` blocks the **app thread** until a slot frees | `notification_app.c:517`, `notification_app_api.c:12` |
| The notification service thread processes one queued sequence at a time in `notification_process_notification_message()`: messages run serially and a Delay calls `furi_delay_ms(length)` on the **notification thread** (not the app thread) | `notification_app.c:608-615`, `notification_app.c:192-382`, `notification_app.c:314-330` |
| A new `notification_message()` therefore **queues behind / is serialized after** the current sequence; it never interrupts or replaces it. (The app sends at most one cue per frame, so the queue depth stays 1 in the device runs.) | above + `src/main.c` loop |
| Vibro and sound run in parallel over the same delay timeline: `Vibro` sets/clears the motor state (`furi_hal_vibro_on`), `SoundOn/Off` starts/stops the speaker, both persist across `Delay` messages until changed | `notification_app.c:295-327` |
| Vibro on is additionally gated by the firmware's user setting `app->settings.vibro_on` (the Flipper system "Vibrator" switch); app code cannot override the user's global setting except via force messages (not used) | `notification_app.c:295-300`, `notification_app.c:524` |
| At sequence end the notification layer resets the layers in `reset_mask` (`notification_vibro_off()` for any sequence containing a vibro message); every haptic sequence here still ends with an explicit `message_vibro_off` so no pattern relies on that implicit reset | `notification_app.c:107-135`, `notification_app.c:380-382` |
| `sequence_single_vibro` / `sequence_double_vibro` are 100 ms on/off sequences; used only as API reference, not reused (patterns need shorter/other timings) | `notification_messages.c:487-503` |

Consequences relied on:
- All sequences are `static const NotificationSequence` arrays in `src/main.c`;
  each cue has an audio-only (`SEQ_*`), vibro-only (`SEQ_*_V`) and mixed
  (`SEQ_*_AV`) variant. `play_sfx(notifications, sfx, sound_on, haptics_on)`
  selects: both ON -> `_AV`; haptics OFF -> audio-only; sound OFF -> `_V`;
  both OFF -> no call.
- `notification_message()` does not block in normal play (queue depth stays 1);
  the mock measures a 0 us worst call.
- Haptics is independent of the game's sound toggle. `queue_sfx()` now latches
  event bits unconditionally (previously only when `sound_on`), and the
  sound/haptics filtering happens in `play_sfx`. Sound outputs when haptics is
  OFF are the exact old audio sequences/durations.
- App exit sends `sequence_reset_vibro` (`&message_vibro_off`) before closing
  the notification record.

## 2. Pattern table

Mixed (`_AV`) sequence when sound+haptics are on; `on` = motor on-time,
`total` = sequence duration (all delay messages). Every pattern ends with
`message_vibro_off`; every pattern is event-driven (no per-frame vibration;
`GameSfxThrash` is still latched once per telegraph in `fight.c`).

| event | GameSfx bit | sequence | pulses | on | total | shape |
|---|---|---|---|---|---|---|
| UI tick / move / screen | `GameSfxUi` (10) | `SEQ_UI_AV` | 1 | 15 ms | 25 ms | single short tick |
| Equip / select confirm | `GameSfxEquip` (13) | `SEQ_EQUIP_AV` | 2 | 45 ms | 75 ms | rising 15 / 30 ms |
| Denied / failed buy | `GameSfxDenied` (12) | `SEQ_DENIED_AV` | 3 | 30 ms | 50 ms | 3 fast hard 10 ms |
| Buy | `GameSfxBuy` (11) | `SEQ_BUY_AV` | 3 | 30 ms | 100 ms | coin-clink triple 10 ms |
| Cast release | `GameSfxCast` (0) | `SEQ_CAST_AV` | 1 | 25 ms | 50 ms | soft single |
| Perfect cast | `GameSfxPerfect` (1) | `SEQ_PERFECT_AV` | 2 | 50 ms | 100 ms | two quick 25 ms |
| Nibble | `GameSfxNibble` (2) | `SEQ_NIBBLE_AV` | 1 | 10 ms | 25 ms | tiny 10 ms tick |
| Bite | `GameSfxBite` (3) | `SEQ_BITE_AV` | 2 | 60 ms | 150 ms | 30 on / 40 gap / 30 on |
| Hook / set | `GameSfxHook` (4) | `SEQ_HOOK_AV` | 1 | 70 ms | 70 ms | solid medium |
| Snag / haul | `GameSfxSnag` (15) | `SEQ_SNAG_AV` | 1 | 50 ms | 50 ms | low thud single |
| Thrash telegraph (LET GO) | `GameSfxThrash` (5) | `SEQ_THRASH_AV` | 3 | 75 ms | 150 ms | three quick 25 ms |
| Landed / CAUGHT | `GameSfxLanded` (6) | `SEQ_LANDED_AV` | 3 | 125 ms | 200 ms | rising 25 / 40 / 60 ms |
| BIG ONE / special | `GameSfxSpecial` (7) | `SEQ_SPECIAL_AV` | 3 | 190 ms | 250 ms | long-short-long 80 / 30 / 80 |
| Snap | `GameSfxSnap` (8) | `SEQ_SNAP_AV` | 2 | 80 ms | 105 ms | sharp 40 / 25 gap / 40 |
| Escape | `GameSfxEscape` (9) | `SEQ_ESCAPE_AV` | 2 | 85 ms | 100 ms | descending 60 / 25 |
| Trinket rarity card | `GameSfxTrinket` (14) | `SEQ_TRINKET_V` | 3 | 50 ms | 60 ms | shimmer 15 / 15 / 20 (no sound) |
| Trip summary | `GameSfxTripEnd` (16) | `SEQ_TRIPEND_V` | 2 | 80 ms | 110 ms | gentle 40 / 30 gap / 40 (no sound) |

All 17 `(pulses, on, total)` tuples are distinct (asserted pairwise in
`haptics-check`). Max on-time is 190 ms; max total is 250 ms (`Special`, well
under the 400 ms allowance). Sounding cues keep the exact old note order and
duration: 15 cues have audio; `Trinket` and `TripEnd` have no speaker part
(matching the old game, which had no sound on those moments).

### Event queue sites (`src/game/game.c`)

- `GameSfxEquip`: the four successful GEAR mutations (trinket equip/toggle/NONE,
  lure select, bait select) replace `GameSfxUi`; denied stays `GameSfxDenied`.
- `GameSfxSnag`: `snag_try_hook()` replaces `GameSfxHook` for a snag tug.
- `GameSfxTrinket`: `result_continue()` (catch card -> `ResultTrinket`) and
  `snag_resolve()` (crate -> `ResultTrinket`).
- `GameSfxTripEnd`: `advance_after_cast()` when `casts_left == 0` (Summary).
- Existing call sites in `cast.c`, `fish.c`, `fight.c` and `bounty.c` are
  untouched (`GameSfxSpecial` still covers the BIG ONE hook/land, new species,
  legendary, drops and bounty; its pattern is the long-short-long one).

### Fight-tension cue

`fight.c` already latches `GameSfxThrash` once per run telegraph
(`telegraph_cued`, `burst_period_ms - THRASH_WARN_MS`) for `RarityRare`+ fish,
so the telegraph now vibrates three quick pulses with no per-frame buzzing.
No extra tension-high bit was added: `src/game/fight.c` is outside this
branch's allow-list and the existing one-shot telegraph already provides the
tension cue without spamming. See risks for the common-fish/telegraph note.

## 3. Haptics settings / save layout

- `PauseItem` is now `PauseResume=0, PauseSound=1, PauseHaptics=2, PauseQuit=3,
  PauseCount=4`. Pause Up/Down cycles all four; OK toggles Sound or Haptics
  (setting `save_dirty` and queueing a UI tick when switched ON), Resume
  unpauses, Quit returns to dock with CAST selected (unchanged otherwise).
- `SaveData.haptics_on` (RAM-only byte placed after `loot_seed_derived`, so
  `sizeof(SaveData)` stays 72 and `sizeof(GameState)` stays 788).
- Persisted in **file byte 5 (flags), bit 0 inverted**:
  - bit0 = 0 -> haptics ON (default; old v1/v2/v3 saves have 0 so they get
    haptics ON),
  - bit0 = 1 -> haptics OFF,
  - all other flag bits are written 0 and ignored on read.
- `save_defaults()` sets `haptics_on = 1`. `save_serialize()` writes
  `out[5] = save->haptics_on ? 0 : 1`. `save_parse()` reads
  `haptics_on = (in[5] & 1) ? 0 : 1` for all versions after defaults.
- `SAVE_VERSION` remains 3, `SAVE_BYTES` remains 80, v3 80-byte layout and
  CRC position are unchanged; v2 68-byte migration is unchanged plus default
  haptics ON.

## 4. Host proof (`tools/haptics-check.c` + mock)

`tools/device-mock/notification/notification.h` now mirrors the firmware 1.5.1
`NotificationMessage` `{type, data union}` struct and exports
`message_vibro_on/off`, `message_delay_1..1000`, notes, `message_sound_off`,
`message_display_backlight_enforce_*` and `sequence_reset_vibro`.
`tools/device-furi-mock.c`'s `notification_message()` walks the sequence on a
local virtual timeline: `message_vibro_on` sets the motor and records an
edge/pulse, `message_vibro_off` closes the interval, `message_delay_*` (and
the app's custom delay messages) advances time, `SoundOn/Off` flags the
speaker, light messages flag a light. Per call it records
`g_last_pulses`, `g_last_on_ms`, `g_last_total_ms`, `g_last_speaker`,
`g_last_ends_vibro_off`, `g_vibro_state`, and accumulates
`g_sfx_pulses`, `g_sfx_vibro_edges`, `g_sfx_vibro_on_ms`,
`g_sfx_speaker_calls`, `g_sfx_stuck` (reset with `mock_sfx_reset()`).
The FW mode queue model is unchanged (8-deep, 1 ms/tick).

`tools/haptics-check.c` `#include`s the real `src/main.c` and calls its static
`play_sfx()` for every bit, then drives `game_on_input` / `advance_after_cast`.
Actual output:

```
pattern table (haptics+audio):
  Special  bit= 7 pulses=3 on=190ms total=250ms sound=1
  Perfect  bit= 1 pulses=2 on= 50ms total=100ms sound=1
  Landed   bit= 6 pulses=3 on=125ms total=200ms sound=1
  Snap     bit= 8 pulses=2 on= 80ms total=105ms sound=1
  Escape   bit= 9 pulses=2 on= 85ms total=100ms sound=1
  Bite     bit= 3 pulses=2 on= 60ms total=150ms sound=1
  Nibble   bit= 2 pulses=1 on= 10ms total= 25ms sound=1
  Hook     bit= 4 pulses=1 on= 70ms total= 70ms sound=1
  Snag     bit=15 pulses=1 on= 50ms total= 50ms sound=1
  Thrash   bit= 5 pulses=3 on= 75ms total=150ms sound=1
  Cast     bit= 0 pulses=1 on= 25ms total= 50ms sound=1
  Buy      bit=11 pulses=3 on= 30ms total=100ms sound=1
  Denied   bit=12 pulses=3 on= 30ms total= 50ms sound=1
  Equip    bit=13 pulses=2 on= 45ms total= 75ms sound=1
  Trinket  bit=14 pulses=3 on= 50ms total= 60ms sound=0
  TripEnd  bit=16 pulses=2 on= 80ms total=110ms sound=0
  Ui       bit=10 pulses=1 on= 15ms total= 25ms sound=1
play_sfx/notification_message worst wall call: 0 us (mock, 200 calls)
haptics-check OK: 17 cues distinct/bounded, toggles, save, pause, events
```

Asserted: one `notification_message` per mapped bit; exact table values; all
tuples distinct; on-time <= 300 ms and total <= 300 ms (Special <= 400 ms); no
stuck vibro; every vibro sequence's final message is `vibro_off`; haptics OFF
sends zero vibro edges while all 15 sounding cues still fire with the old
sound duration and the 2 silent cues send nothing; sound OFF sends the same
vibro pattern with no speaker messages; both OFF / unknown bit sends nothing;
pause menu order/toggle/persist (flags byte 1 for OFF, 0 for ON), Back and
PauseQuit behaviour; v3 round trip; v2 flags-0 migration -> ON; GEAR equip
queues `GameSfxEquip`; catch+trinket -> `ResultTrinket` queues
`GameSfxTrinket`; trip end queues `GameSfxTripEnd`.

## 5. Gates (run on this tree)

```
make -s -C emu clean; make -s -C emu sim; make -s -C emu smoke
  sim: headless ok — 60 frames @ 16 ms dt, seed 1, 1525 ink pixels
  smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes
make -s -C emu barcheck
  bar_check OK: 14 states, rows 7..63 clear, halo clears only, coin widths ok
/home/hermes/pocket-angler/.venv/bin/ufbt
  18 x CC (== find src -name '*.c' | wc -l = 18), dist/pocket_angler.fap,
  APPCHK Target: 7, API: 88.2, .vscode/compile_commands.json 18 "file" entries
sh tools/device-furi-sim.sh
  current catch CAUGHT, sfx calls=9 total_ms=850; --queue dropped=0; exit=0
sh tools/device-furi-fw.sh
  current catch CAUGHT; gui_q_overflows=0 vp_lockup_warnings=0
  notif_calls=9 notif_max_depth=1 notif_blocked=0 notif_max_dur=250; exit=0
tools/haptics-check            -> OK (above); ASan+UBSan build also OK
verify-autoplay                -> autoplay nseeds=200 ... nohook_or_stuck=0
loot-check / loot-logic-check / loot-e2e-check -> all OK
  (loot-logic-check snag assertion updated to GameSfxSnag; loot-e2e pause
   navigation updated for the extra HAPTICS row)
bounty-check                   -> OK (36 trips, save 80 B)
bounty-rng-check.sh            -> OK (reference re-recorded; see risks)
bigfish-check                  -> OK, SAVE_VERSION=3 SAVE_BYTES=80
  sizeof(SaveData)=72 sizeof(SpeciesInfo)=32, round-trip=OK
map-boat-check / boat-turn-check / fight-feel-check / jig-check (-DJIG_WRAP)
  / hunt-core-checks           -> all OK / rc=0
per-file clang -std=c11 -Wall -Wextra -Werror -fsyntax-only on src/main.c
  (device-mock includes) and src/game/*.c -> all clean
ASan+UBSan: perf-game-trace trace 400 rc=0; haptics-check rc=0
node --check emu/dev.mjs       -> ok
```

Two non-allow-listed harness edits were required for the gates/feature:
`tools/loot-logic-check.c` (snag cue bit is now `GameSfxSnag`) and
`tools/bounty-rng-ref.txt` (re-recorded: GameState hash changed by the new
RAM `haptics_on` field; `rng_calls` stayed 3578).

## 6. Files touched

`src/main.c` (custom delay messages, `_V`/`_AV` sequences, `play_sfx` with
sound/haptics flags, snapshot flag, exit `sequence_reset_vibro`),
`src/game/game.h` (`GameSfxEquip/Trinket/Snag/TripEnd`, `PauseHaptics`,
`SaveData.haptics_on`), `src/game/game.c` (cue sites + pause toggle),
`src/game/util.c` (`queue_sfx` latches unconditionally so haptics works with
sound off), `src/game/save.c` (flags byte bit0), `tools/device-mock/notification/
notification.h` + `notification_messages.h` (firmware-shaped mock API),
`tools/device-furi-mock.c` (sequence recorder), `tools/haptics-check.c` (new),
`tools/loot-e2e-check.c` (pause navigation), `tools/loot-logic-check.c` (snag
cue assertion), `tools/bounty-rng-ref.txt` (re-recorded), `README.md`,
`prs/haptics.md`.

No `src/render/**`, `src/game/loot.*`, `emu/**` or `src/game/fight.c` changes.

## 7. Risks / notes

- **Renderer pause overlay needs the parallel UI branch.** Per the task's
  allow-list `src/render/**` was not touched; `src/render/menus.c:1796` still
  has `ITEMS[PauseCount] = {"RESUME","SOUND","QUIT TO DOCK"}` with
  `PauseCount` now 4 and only `PauseSound` special-cased. On this branch alone
  the pause overlay iterates 4 rows and draws `ITEMS[3]` (NULL), and the
  cursor labels are off by one for Haptics/Quit. The UI agent's `menus.c`
  change (HAPTICS ON/OFF row + `PauseHaptics` case) must land with/before this
  branch for the device pause screen to render correctly. Logic, save and
  all host harnesses (which do not draw the pause overlay) are verified.
- **Custom delay messages** rely on the public `NotificationMessage` struct
  layout (`NotificationMessageTypeDelay` + `data.delay.length`), verified in
  1.5.1 `notification.h`; the mock mirrors it. If a future firmware changes
  the struct, `src/main.c` and the mock both need updating. No
  `message_custom` API exists in 1.5.1.
- **Motor is on/off only** (no intensity control): "rising"/"hard"/"soft"
  are encoded as pulse duration and cadence; tactile feel is not verifiable
  off-device.
- **Firmware serialization**: cues are queued, not interrupted, so a haptic
  pulse can start up to one prior sequence later (max 250 ms with these
  patterns). One cue per frame (priority order) is unchanged; simultaneous
  event bits in the same frame still drop the lower-priority cue. App thread
  blocking only if 8 sequences queue up, which the one-cue-per-frame loop
  prevents (device runs show `notif_max_depth=1`).
- **System vibrator setting**: if the Flipper's global Vibrator switch is off,
  the notification service ignores `message_vibro_on`; the app's Haptics
  toggle is an additional per-game preference, not a force override.
- **Thrash telegraph for common fish**: `fight.c` only queues `GameSfxThrash`
  for `RarityRare`+ fish; common-fish runs keep the visual-only telegraph and
  therefore no vibration (not changed here because `fight.c` is outside the
  allow-list). The "one extra tension-high cue" was also not added for the
  same reason.
- **bounty-rng-ref**: re-recorded because the trace hashes the whole
  `GameState` (new `haptics_on` save field); RNG call counts are unchanged
  (3578). Future base-vs-head trace comparisons on this script will not match
  pre-haptics commits.
- `queue_sfx` now always latches pending bits even when both sound and haptics
  are off; `play_sfx` discards them with no notification call. This is what
  lets haptics work while the speaker is off; existing tests still pass.
- All proof is host-side (mock + emu shim); no physical Flipper run in this
  worktree.