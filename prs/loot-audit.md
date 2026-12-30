# Loot / trinkets / equipment — final cold audit (step 3)

Branch `agent/loot-audit`, based on `dev` @ `b78a30f` (17 commits ahead of
origin/main). Worktree `/home/hermes/worktrees/pa-loot-audit`.

This is the final cold audit of the assembled loot system: save v3 + loot
module, logic wiring + landing drops + seafloor snag haul, UI GEAR/dock/lure
shop/result cards/snags/collection pages, and the fight-feel rework. The
loop was driven end-to-end through the real `game_on_input` / `game_update`
paths for the first time (`tools/loot-e2e-check.c`).

## 1. Battery (re-run on this tree, after the fixes below)

```
$ make -s -C emu clean && make -s -C emu sim && make -s -C emu smoke && make -s -C emu barcheck
sim: game_init seed=1
sim: headless ok — 60 frames @ 16 ms dt, seed 1, 1525 ink pixels
smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes
bar_check OK: 14 states, rows 7..63 clear, halo clears only, coin widths ok

$ /home/hermes/pocket-angler/.venv/bin/ufbt
... INSTALL dist/pocket_angler.fap ... APPCHK ... Target: 7, API: 88.2
.compile_commands: 18 "file" entries == find src -name '*.c' = 18 (no tools/emu)

$ sh tools/device-furi-sim.sh
prefix --queue: dropped=13 (old base, expected)
current --queue: queue: device events pushed=21 dropped=0 / CAUGHT (exit=0)
$ sh tools/device-furi-fw.sh
CAUGHT, gui_q_overflows=0 gui_discarded=0 vp_lockup_warnings=0 notif_blocked=0
$ sh tools/bounty-rng-check.sh
combined=641b1d77c7e94e59 rng_calls=3588
bounty-rng-check OK: no rng_next() in bounty.c; trace matches the recorded reference
```

Host harnesses (all built and run from the worktree; all exit 0):

```
loot-check          SAVE_BYTES=80 SAVE_VERSION=3 sizeof(SaveData)=68 sizeof(GameState)=772
                    snag spots: boot=70..96 can=172..186 bottle=244..258 crate=322..338 (deep y>=47)
                    crate bonus: extras=351/600 (trinket=83 lure=29 bait=239)
                    loot_check OK: defaults, v3 round-trip, v2 migration, rejections, modifiers, deterministic drops, snag spots/apply
loot-logic-check    loot_logic_check OK: trinkets, lures/baits, jig pulse, landing drops, snags
fight-feel-check    rc=0 (sections a-f; per-species L3 means MINNOW 3.13s .. GOLDEN CARP 9.61s; easy-first 12/12)
bounty-check        full trips: trips=36 landings=216 completions=21 kinds=[14 5 3 4 7 3]
                    bounty_check OK: roll, progress, single bonus, expiry, 36 trips, save 80 B
bigfish-check       serialized bytes: 80 (expect 80), magic=PANG version=3, round-trip=OK (96/96 big fish landed)
jig-check           jig-check: all checks passed (with -DJIG_WRAP)
map-boat-check      map-boat-check OK: world/camera, rowing, cast-relative, trolling, depth bands, landmarks, fish window
verify-autoplay     autoplay nseeds=200 frame_ms=33 hold_ms=450 ... caught/in_trip=1200 nohook_or_stuck=0 landed_without_fish=0
hunt-core-checks    bob: above=199 below=199 / trip end: screen=12 casts_left=0 save_dirty=1 / telegraph: true_frames=80
loot-ui-render      16 frames, expected ink counts (dock_gear 2404 ... wait_seabed_snags 1312)
loot-e2e-check      loot_e2e_check OK: title/dock/gear/shop/cast/snag/haul/pause/log/save/landing/drop/summary
```

Other gates:

```
node --check emu/dev.mjs                                              OK
python3 tools/gen_sprites.py && python3 tools/gen_shop_sprites.py    -> git diff empty (reproducible)
clang -std=c11 -Wall -Wextra -Werror -fsyntax-only ... every src/**/*.c (main.c with -Itools/device-mock)  clean
ASan+UBSan: emu sim --headless 60 --seed 1 -> 1525 ink, rc=0
ASan+UBSan: loot-logic-check -> OK, rc=0 (also perf-game-trace trace 60 rc=0)
```

Default-gameplay neutrality vs pre-loot base `5328d60` (default save: FLOAT
lure, no trinket, 0 bait charges), scripted title->mode->dock->cast->20 s wait:

```
/tmp/probe_base (5328d60): rng=4143026946 perfect=0 lure=34,39 focus=1 hash=b5494fb2
/tmp/probe_head (HEAD)   : rng=4143026946 perfect=0 lure=34,39 focus=1 hash=b5494fb2
map-boat-check landmark counts identical on base vs HEAD:
  reeds MINNOW 527->602 PERCH 903->1020 | rocks PIKE 896->1111 | buoy CATFISH 229->393 CARP 33->41
```

All loot modifiers are neutral on the default save; a 0-charge selected bait
is neutral (settle 100%, luck 0, weight 100%); charged WORM is 85% settle,
+1 luck as designed. Fight-feel differences vs base are the intentional
per-fish pull / distance start (base fight-feel-check with -DFIGHT_FEEL_BASE:
continuous hold MINNOW/PERCH/BREAM 0%, flat ~10s fights; HEAD 100% one-go,
3.1-4.1s common).

## 2. End-to-end player loop (`tools/loot-e2e-check.c`)

Drives real input only, fresh save (`game_init(seed=12)` for Part A; the
documented test grants are coins=2000, COMPASS owned, MAGGOT x2, one trophy
bit, plus one WORM charge for the Part B landing). Transcript:

```
fresh save: screen=0 coins=2000 sizeof(SaveData)=68 sizeof(GameState)=772
dock: 4 tiles, Left/Right cycle CAST -> GEAR -> SHOP -> LOG and wrap
GEAR: tabs wrap, COMPASS equip/toggle/NONE unequip, locked trinket/lure and 0-charge bait denied, Back -> dock
SHOP: SPOON 180c owned+selected, re-buy refused; JIG 260c owned+selected, refused; WORM x5 bought; coins=1530
rowed: boat_x=18 rod_tip_x=44
cast: power=405 landing_x=78 (boot spot 70..96)
sunk: lure=(78,51) over_snag=1 id=0
snag hooked: snag_hooked=1 snag_used=1
haul done: screen=11 result_kind=3 coins=1531 (+1) snags_mask=0x01
ResultLoot continue -> cast 2/6, state clean (snag_used=0, result_drop=LootNone)
pause during cast -> Quit to dock: screen=2
LOG: 6 pages paged both ways with clamping, collection pages inert, species paging intact, Back -> dock
v2 68-byte -> v3: coins=1234 best_trip=5000 bait_worm=4 lures=0x01 selected=0 trinket=255
landing loop: seeds tried -> 2 landed, 1 without a drop; found drop on seed 2
landing: seed=2 fish=PERCH cm=17 coins=26 drop=BAIT WORM id=0 amount=1
summary -> Back -> dock: screen=2 cursor=0
loot_e2e_check OK: title/dock/gear/shop/cast/snag/haul/pause/log/save/landing/drop/summary
```

What it proves (assertions, not just prints):
- title OK -> mode OK -> dock; dock Left/Right wrap all 4 tiles; GEAR opens
  on TRINKETS; Up/Down rows, Left/Right section tabs wrap; COMPASS equip,
  OK-on-equipped toggle-off, NONE unequip, locked trinket/lure and 0-charge
  bait denied with `gear_denied_ms` + Denied SFX; Back returns to dock with
  GEAR selected; every accepted GEAR change sets `save_dirty`.
- SHOP: SPOON 180c and JIG 260c bought once, `OWNED` (mask bit) + selected,
  re-buy is a no-op after the bought banner; WORM 5 charges bought; GEAR then
  selects WORM and SPOON (selection changes from MAGGOT/JIG, `save_dirty`).
- CAST/SNAG: row to boat_x 18, hold OK 450 ms -> power 405, landing x 78 in
  BOOT 70..96; Down hold sinks lure to y 51; Down-tap hooks boot (no jig hop,
  starts idle); pause/resume during haul (time frozen, hook kept); haul with
  OK held while rowing (boat moves, rope/line stays valid); ResultLoot with
  coins (+1) in save, boot mask bit, `result_fish`/`result_drop` = boot;
  **no bait charge spent on the snag** (WORM 5 -> 5); OK -> next cast
  casts_left 6 -> 5, snag flags 0, result_drop LootNone.
- LOG: 6 pages via Right (clamped at 5) and Left (clamped at 0); pager cell
  ink is 25/16 selected vs 4 unselected, verified for every page; collection
  pages ignore Up/Down/OK; unseen species OK stays on the log; Back -> dock.
- SAVE: v3 `save_serialize` -> `save_parse` preserves every field (equipped
  COMPASS, trinkets_mask, lures_mask FLOAT|SPOON|JIG, lure_selected SPOON,
  bait_count 5/2/0/0, bait_selected WORM, snags_mask BOOT, trophies_mask bit
  1, coins, generation, totals); a hand-built 68-byte v2 blob (base 5328d60
  layout: magic/version 2/CRC at 66, byte 11 bait_charges) migrates with
  coins/best/totals/species preserved, worm stack 4, other loot defaults,
  and re-serializes as v3 and round-trips.
- Part B: real cast -> bite -> strike -> continuous-hold easy-first fight ->
  ResultCaught (PERCH 17 cm, 26c) with a real landing drop (WORM x1), landing
  spent the selected bait charge before the drop added x1 back; remaining 5
  casts burned by cast + OK-during-flight early reel -> Summary -> Back dock.

Rendered frames (PBMs in `/tmp/loot-e2e-pbms`, PNG/contact sheet inspected):

| frame | ink | x span | y span | check |
|---|---|---|---|---|
| e2e_dock | 2432 | 4..125 | 2..60 | 4 labels/counters fit, no column-127 ink |
| e2e_gear | 1799 | 2..125 | 1..57 | tabs/rows/desc clear, no column-127 ink |
| e2e_snag_card | 2036 | 0..127 | 0..63 | frame; interior row 57 clear (0 ink) |
| e2e_result_drop | 2359 | 0..127 | 0..63 | FOUND line inside frame, no overlap |
| e2e_log_page3 (TRINKETS) | 642 | 4..123 | 1..53 | COMPASS found, rest ??? |
| e2e_log_page4 (SNAGS) | 538 | 4..123 | 1..42 | OLD BOOT found |
| e2e_log_page5 (TROPHIES) | 590 | 4..124 | 1..50 | PERCH trophy, rest ??? |
| e2e_shop_owned | 2693 | 2..125 | 1..61 | BAIT 5/5, FULL chip, BOUGHT banner |

Visual inspection of the contact sheet: dock labels/counters inside tiles,
bounty line fits; GEAR header/tabs/rows/description clear; SNAGGED card calm
with name/+1/SEABED JUNK; catch card FIRST CATCH / PERCH / 17 cm / +26 /
FOUND: WORM x1 sits clear of the bottom border; collection pages fit the
two-column grid; shop BAIT 5/5 FULL chip and BOUGHT! BAIT x5 banner clear.

Perf (host, 20k draws, `-O2`): dock 43 us, gear trinkets 20 us, lures 14 us,
baits 23 us, wait with seabed snags 494 us (vs 508 us no spot), snag card
19 us/frame. No per-frame heap allocations in `src/game` / `src/render`
(the only `malloc` is the app struct at startup in `main.c`).

## 3. Findings

| # | Severity | Status | File:line | Finding |
|---|---|---|---|---|
| 1 | High (soft-lock) | **Fixed** | `src/game/cast.c:324` (`retrieve_update`) | Pressing OK during the 320 ms cast flight entered `ScreenRetrieve` while `lure_age_ms < CAST_FLIGHT_MS`. `wait_update` was the only place that advanced `lure_age_ms`, so in Retrieve the lure stayed frozen in its air-physics branch (`lure_wet` never became true), the hold-OK branch never ran and the cast hung forever (only Down/Back could escape). Fix: `retrieve_update` keeps the flight timer running while the lure is still airborne, so it lands and then reels in. Regression covered by the E2E burn-cast loop (presses OK immediately after cast release). This was pre-existing in base 5328d60. |
| 2 | Low | **Fixed** | `src/game/game.c:606` (`log_on_key`) | Out-of-range `log_page` was clamped only in a local variable/draw; the state field kept the invalid value. Now normalized back to `state->log_page`. |
| 3 | Low (docs) | **Fixed** | `README.md`, `CLAUDE.md`, `Makefile` | README repo layout listed non-existent `input.c`/`shop.c` and omitted `loot.c/h`, `bounty.c/h`; tools table lacked `loot-check`, `loot-logic-check`, `loot-e2e-check`, `fight-feel-check`, `bounty-check`, `bounty-rng-check.sh`, `gen_shop_sprites.py`; bigfish row said v2 68-byte; Bounty section said 68-byte save; `make sprites` only regenerated `sprites.*` while README said both generators; CLAUDE layout stale; gates list missing bounty-rng/e2e. Fixed all; roadmap updated. |
| 4 | Low (doc) | Deferred | `prs/loot-foundation.md:223` | Historical PR note says `sizeof(GameState)=760`; actual is 772 (loot-logic `snag_used` + loot-ui block/alignment). RAM is trivial on Flipper; doc note in this audit. |
| 5 | Low (UX) | Deferred | `src/render/menus.c:780` | A fresh save has `bait_selected=WORM` with 0/5 charges, so GEAR draws the check on WORM at 0/5 while OK on it is denied. Modifiers are neutral (verified); this is the "selected bait with 0 charges" state. Redesign may want no check when the stack is empty. |
| 6 | Low (cosmetic) | Deferred | `src/game/game.c:252`, `src/render/menus.c:1502` | A repeat river-bottle haul still shows the `SNAGGED!` card with `+0` (no "already found" wording). Behavior is intentional (LootNone/0, no pay); only copy is bland. |
| 7 | Low (design) | Deferred | `src/game/game.c:870`, `src/game/game.c:217` | A Down tap over a snag spot while a fish is hovering/nibbling hooks the snag before the jig-spook path (only `biting` is checked). Not clearly wrong ("the lure is on the bottom, tugging grabs the seabed object") but asymmetric with OK (which spooks a nibbling fish first). Worth a decision in the redesign. |
| 8 | Info | Verified | `src/game/cast.c`, `fight.c`, `loot.c` | `result_drop` is cleared on snap/slack (`lose_fish`), next cast (`cast_lock`/`enter_cast`) and after a repeat bottle; landing drops replace it; crate bonus card names the primary snag via `result_fish`; snags consume no bait. |
| 9 | Info | Verified | `src/game/save.c` | v3 round-trip / v2 68-byte migration / invalid-file rejection all covered by `loot-check` + E2E. `SaveData` stays 68 B RAM, 80 B file. |
| 10 | Info | Verified | `src/game/loot.c` | default save modifiers all neutral; charged WORM only applies while its stack > 0; 0-charge stack equals pre-loot base (20 s wait state+rng hash identical to 5328d60). |

Not defects: pause during snag haul, rowing during haul, `Back` on
GEAR/LOG/collection/detail, dock cursor wrap vs `DockActionCount`, shop
owned/refused logic for lures vs rod/line/bait, `save_dirty` on every
equip/select/buy/snag/drop, 6-page log clamping, bait-charge spend paths
(landing + both spook paths), crate bonus card.

## 4. Notes for the coming snag/trinket redesign

The following currently assume the old fixed-spot / always-crate / trinket-
drop-data-only design and will need updating by the redesign agent:

- **Hard-coded spot tables**: `SNAG_SPOTS` in `src/game/loot.c` and
  `SNAG_MIN_LURE_Y` in `loot.h` are the single source for `loot_snag_at()`;
  the renderer draws the same table via `draw_snags()` / `draw_snag_at()`
  (`src/render/scene.c`, `play.c`) and the sparkle uses `loot_snag_at()`.
  Random per-save placement will need persisted spot state or a
  save-derived layout; note the v3 save has **bytes 70..77 reserved (0)**
  available for spot masks/positions/seeds, and `snags_mask` already tracks
  found spots (4 bits used, 8-bit field).
- **Removal after haul**: currently every spot is refillable except Bottle
  (once per save, `snags_mask` bit). A disappearing snag is a mask/spot
  change in `loot_snag_at()` (it is currently collection-blind on purpose),
  `loot_snag_apply()`, `draw_snags()` and the crate bonus roll.
- **Crate probability / bonus**: `loot_snag_apply()` and `SNAGS[SnagCrate]`
  assume a crate is always part of the four spots; `CRATE_TRINKET_PCT 15` is
  in `loot.h`. Randomized crate presence and a higher trinket chance live in
  `loot.c` constants/table.
- **Trinket rarity + rarity card**: trinkets are currently plain
  `TrinketInfo{name,desc}` with no rarity; drops are `LootDrop{LootTrinket,
  id,0}` and the catch card draws a one-line `FOUND: <name>` at y=57
  (`draw_catch_info`) while `ResultKind` has only Caught/Snap/Slack/Loot.
  A fish-style rarity card needs a new result kind or card mode (and the
  `result_drop`/`result_fish` shared field semantics will get tighter —
  `result_fish` is already overloaded for snag id in `ResultLoot`).
- **Existing harnesses that encode the fixed spots**: `tools/loot-check.c`
  asserts the exact `70..96 / 172..186 / 244..258 / 322..338` ranges and
  crate bonus rates; `tools/loot-logic-check.c` (section F) hooks spots at
  x=83/180/251/330 and asserts bottle once-per-save + crate bonus;
  `tools/loot-ui-render.c` draws fixed-spot frames at world 83/251/330;
  `tools/loot-e2e-check.c` rows the boat to cast at x=78 over the boot spot
  and asserts `snags_mask` bit 0. All need a redesign-aware fixture/seed.
- **Render paths**: `draw_snags` iterates `SNAG_SPOTS` and skips
  `snag_hooked == id+1`; `draw_snag_at` uses `snag_hooked-1`; result card
  copy is in `draw_snag_card` / `loot_text`. Save/serialize round-trip and
  reserved bytes are in `src/game/save.c` (v3 offsets 58..69 loot, 70..77
  reserved, 78..79 CRC) and README "Save data".

## 5. Residual risks

- All gameplay proof is host-side (emu shim + mock device glue); no physical
  Flipper run. The device-mock tests cover main.c input queue/ViewPort, and
  the FAP builds cleanly (18 CC, Target 7 / API 88.2).
- `sizeof(GameState)` is 772 (not the 760 noted in the foundation PR); still
  comfortably within Flipper RAM, no per-frame allocations.
- Down-tap hooking a snag while a fish hovers/nibbles is a design edge left
  for the redesign (finding 7).
- `tools/bounty-rng-ref.txt` was **not** changed by this audit: the cast.c
  flight-timer fix only touches states where `lure_age_ms < CAST_FLIGHT_MS`
  in Retrieve, which the recorded trace never visits (`combined=641b1d77c7e94e59
  rng_calls=3588` matches).
- Perf numbers above are the host build (not measured on device); the draw
  path adds only table lookups + a few sprite blits, no allocations.