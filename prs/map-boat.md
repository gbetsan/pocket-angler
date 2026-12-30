# Map + boat rowing (`agent/mapboat`)

Extends the play field from one fixed 128-px screen to a 3-screen-wide world
(384 px) that the player can row across with Left/Right. Landmarks placed at
fixed world x give the rowing a purpose: three of them bias the species roll
while the lure is in their stretch of water. World/boat state lives in
`GameState` only; the save format is untouched (68 bytes).

## 1. World, camera, boat

All play-field x coordinates in `GameState` are **world x** (px, 0..384):
`float_x`, `lure_x_milli`, `lure_vx_milli`, fish `x_milli`, `fight_x`,
`line_x_milli[]`. Before this branch they were screen x (0..127); at the
starting boat position the two are identical, so the starting camera is
`cam_x = 0` and every legacy numeric value is unchanged.

Constants (`src/game/game.h`):

| constant | value | meaning |
|---|---|---|
| `WORLD_W` | 384 | world width (3 screens), one definition |
| `VIEW_W` | 128 | visible width |
| `BOAT_X_MIN` | 8 | hull left edge at the world's left end (= `BOAT_X`) |
| `BOAT_X_MAX` | `WORLD_W - 28` = 356 | hull left edge at the world's right end |
| `ROD_TIP_OFF` | 26 | rod tip world x - hull left edge (`ROD_TIP_X` 34 - `BOAT_X` 8) |
| `ROW_SPEED_PX` | 22 | steady rowing speed px/s |
| `ROW_ACCEL_PX` | 160 | acceleration px/s^2 (reaches 22 px/s in ~140 ms) |
| `ROW_DECEL_PX` | 240 | deceleration px/s^2 when no row key is held |

State added to `GameState`: `boat_x_milli` (hull left edge, world px*1000),
`boat_vx_milli` (px/s*1000), `row_left`, `row_right`.

The camera is derived (no extra state, so the renderer and the simulation can
never disagree):

```
boat_x = round(boat_x_milli / 1000)                 clamp [BOAT_X_MIN, BOAT_X_MAX]
cam_x  = clamp(boat_x - BOAT_X_MIN, 0, WORLD_W - VIEW_W)      (= 0 .. 256)
rod_tip_x = boat_x + ROD_TIP_OFF                    (world px, integer)
```

So the boat holds its familiar screen x = 8 while `cam_x` follows it
(boat_x 8..264); once the camera clamps at the world end the boat keeps
rowing across the screen (screen x = 8..100 at the right end, the hull's last
12 px at the world's right edge). Accessors: `game_cam_x()`, `game_boat_x()`,
`game_rod_tip_x()`, `game_cast_sweet_world_x()`.

Rowing: Left/Right in `ScreenCast`, `ScreenWait` and `ScreenRetrieve` set
`row_left` / `row_right` and the boat accelerates toward ±22 px/s, clamped to
`[BOAT_X_MIN, BOAT_X_MAX]` (velocity zeroed at a wall). A key release clears
the flag on any screen. In `ScreenFight` the boat is anchored: Left/Right are
ignored, and `hook_fish` clears the row flags and the boat velocity so the
fight geometry (and the rope anchor) is constant for the whole fight. Menus,
ModeSelect, dock, shop, log and pause do not see Left/Right differently from
before.

### Physics coherence

- The rope's rod-tip anchor and `lure_follow_line` use `game_rod_tip_x(state)`
  (world), so the lure keeps its world x while the boat rows and the existing
  pendulum/constraint code drags it along behind the boat (trolling). There is
  no teleport: the line constraint keeps the lure within `lure_line_len_milli`
  of the tip, the water clamp keeps it at/under the surface in `ScreenWait`
  and the world clamp keeps it in `[0, WORLD_W]`.
- `cast_lock` stores `cast_tip_x` (world rod tip at the release) and the
  landing `float_x = rod_tip + CAST_X_MIN + p*CAST_X_SPAN/POWER_MAX`, clamped
  to `WORLD_W - 2`. The projectile in the air is computed from `cast_tip_x`
  so the landing point stays exactly `float_x` even if the boat rows while
  the lure is in the air. `CAST_X_MIN` is now the distance from the rod tip
  (10 = old 44 - 34); the world landing x at the starting boat position is
  bit-identical to the old screen x. `game_cast_sweet_x(zone)` is now the
  offset from the rod tip; `game_cast_sweet_world_x()` adds the tip and the
  world clamp (used by the renderer for the three sweet-spot posts).
- `game_reel_progress` measures from `cast_tip_x`; `retrieve_update`'s
  "back at the rod" point and `enter_retrieve`'s line-out use the current rod
  tip.
- The lure x clamps to `[0, WORLD_W]`; the rope nodes clamp to
  `[0, WORLD_W]` (the rope's 32-bit intermediate range still holds:
  384000 * 1000 < 2^31).
- Trolling: when the boat rows past the lure, `lure_follow_line` drags it
  along the fixed-length circle. `lure_clamp_stern` stops the lure at
  `boat_x + 1 px` (it may trail to the stern, never behind the boat); the
  rope simply goes slack there (the lure is always within the rope's reach
  at the stern), and the water clamp keeps it at/under the surface. The
  `biting` branch of `lure_update` now also applies the stern clamp, the
  line constraint and the water clamp, so a hooked/biting lure is dragged
  instead of being left behind and snapping back when the fish lets go
  (the mid-troll "teleport" the probe found is gone).

## 2. Depth-band habitats

The x half of the old screen-space habitat boxes is gone; the three habitats
are **depth (y) bands only** (lure depth px, waterline row 18 = 0 in the cast
maths; the bands are in the same absolute rows as before):

| zone | name | lure depth y (px) | species (zone_mask) |
|---|---|---|---|
| 0 | NEAR shallow | 22..36 | MINNOW, PERCH |
| 1 | MID | 37..49 | PERCH, BREAM, PIKE |
| 2 | FAR deep | 50..51 | PIKE, CATFISH, GOLDEN CARP |

`HABITATS[3]` is now `{y0, y1}` and `lure_zone_bits(lx, ly)` keys off `ly`
only (`lx` kept in the signature for callers). The cast-power -> depth -> zone
mapping is unchanged and now lands exactly in the bands:

- near sweet spot (power 200): lands 56 -> line 24.2 px -> hangs at y 32 -> NEAR
- mid sweet spot (power 500): lands 74 -> line 41.2 px -> hangs at y 49 -> MID
- far sweet spot (power 880): lands 96 -> line 62.8 px -> bottoms out at 51 -> FAR
- Down (pay out line) lengthens the line so the lure sinks NEAR -> MID -> FAR.

## 3. Fish population

Choice: **keep `MAX_FISH = 5` and spawn relative to the visible camera
window** (camera x - 10 / camera x + 138, the old screen-edge positions
shifted by `cam_x`). Fish live in world coordinates, cruise their home depth
band and despawn/respawn when they leave that window by 10 px, so the player
always has the same 5-fish density around the boat (rising MAX_FISH to 8-10
would be fine RAM-wise but would change the RNG stream and the tuned
catchability; the window-relative choice keeps `cam_x = 0` bit-identical to
the old game). At the world's right end the "camera edge" spawn point lies up
to 10 px beyond x = 384, matching the existing 10 px beyond-screen margin on
the left; it is off the visible window and never drawn.

- `fish_spawn(at_edge)` x = `cam_x - 10` or `cam_x + 138` (same RNG draws).
- Despawn when `x < cam_x - 10` or `x > cam_x + 138` (world/camera window, not
  the fixed 0..127 screen). A fish therefore never respawns while visible.
- Initial `fish_populate` spawns inside the current camera window (cam 0 ->
  the old 12..116 range).
- The legendary-perfect-cast rule, easy_first, the notice box, jig timers,
  bite/spook logic and the species rarity weights are unchanged.

## 4. Landmarks and the species bias

Static world landmarks, drawn by `render/scene.c` in world x (behind the
fish/boat) and culled when off-screen. `src/game/data.c` holds the table
(`LANDMARKS[]`, `game_landmark_count()` / `game_landmark()`):

| kind | world x range | draw | species weight multiplier (percent) |
|---|---|---|---|
| REEDS (0) | 140..168 | stalks from the seabed | MINNOW x3, PERCH x2 |
| ROCKS (1) | 204..232 | rock pile on the seabed | PIKE x2 |
| BUOY (2) | 292..316 | marker buoy at the waterline | CATFISH x2, GOLDEN CARP x2 |
| DRIFTWOOD (3) | 340..376 | driftwood log on the seabed | (none; all x1) |

(MINNOW is x3 while PERCH is x2 so the reeds shift the *near* zone's
MINNOW:PERCH from 50:50 to 60:40 as well as the mid zone's PERCH share;
with both at x2 the near ratio would be unchanged.)

The bias is applied in `pick_species_for_zone` (`src/game/fish.c`): while the
lure is in the water (`ScreenWait`/`ScreenRetrieve`) and its rounded world x
lies inside a landmark's `[x0, x1]`, a species' weight becomes
`RARITY_WEIGHT[rarity] * mult / 100` (mult 100 = unchanged). The total is
summed from the same weights and the pick is still a single
`rng_next(state) % total`; **no extra rng_next() calls** are made, and with
the lure outside every landmark range the weights, total, RNG draws and
roll outcome are exactly the old ones (so the whole early game in the home
water 0..128, which has no landmarks, is unchanged). The four landmarks sit
outside the starting lure range (44..104) and outside the first camera
screen, so the home water has no bias.

## 5. Rendering

`draw_sky_clouds` / `draw_water` / `draw_seabed` take the camera from
`scene_cam_x(state)` (= `game_cam_x` on the four play screens, 0 on menus so
the title and mode-select art is untouched; `cam = 0` at the starting boat is
identical to the old drawing):

- waterline wave phase and foam use `wx = x + cam` (the surface scrolls);
  the sparse wave dashes are anchored modulo 36 px in world x.
- sky clouds subtract `cam/4` (far) and `cam/2` (near) -> parallax.
- seabed speckle, kelp/weed/grass/rock/starfish/shell sprites are placed at
  world x (the old 128-px arrangement repeated at +128, +256) and culled.
- new `draw_landmarks()` draws reeds / rocks / buoy / driftwood.
- `draw_fish_population` subtracts `cam` from each fish x and culls fish
  whose sprite is outside 0..128; the rope (`draw_line_rope`) subtracts `cam`
  from the interior node x; the lure, ripple, splash and "!" badge use
  `game_lure_x(state) - cam` (`game_lure_x` now returns world x, clamped to
  `[0, WORLD_W]`).
- the boat is drawn at `game_boat_x(state) - cam`; the rod tip screen x is
  that + 26 = `game_rod_tip_x(state) - cam` (identical to the simulation
  anchor).
- `draw_cast` draws the sweet-spot posts at `game_cast_sweet_world_x(z) -
  cam` and the landing marker at `game_cast_x(state) - cam`; the arc starts
  at the pull-pose rod tip as before.
- `draw_fight` converts the hook spot (`fight_x`, world) to the screen via
  `cx = tip_x_screen + (fight_x - tip_world_x) * d / 1000`; the fight fish is
  clamped to the screen as before.
- Top bar (0..6) and HUD (52..63) stay screen space; `barcheck` unchanged.

## 6. Coordinates changed per file

| file | what changed |
|---|---|
| `src/game/game.h` | `WORLD_W 384`, `VIEW_W 128`, `BOAT_X_MIN 8`, `BOAT_X_MAX 356`, `ROD_TIP_OFF 26`, `ROW_SPEED_PX 22`, `ROW_ACCEL_PX 160`, `ROW_DECEL_PX 240`; `LandmarkKind` + `Landmark` (x0/x1, kind, mult[6]); `GameState` += `boat_x_milli`, `boat_vx_milli`, `row_left`, `row_right`, `cast_tip_x`; new accessors `game_boat_x/rod_tip_x/cam_x`, `game_cast_sweet_world_x`, `game_landmark_count/landmark`; comments on `ROD_TIP_X` (now "when the boat is at BOAT_X_MIN"). |
| `src/game/game_internal.h` | `Habitat` is `{y0, y1}` only (x0/x1 removed). |
| `src/game/data.c` | `HABITATS` = depth bands `{22,36} {37,49} {50,51}`; new `LANDMARKS[4]` + `game_landmark_count/landmark`. |
| `src/game/game.c` | world/camera accessors; `boat_update` (accel/coast/clamp); `game_init` sets `boat_x_milli` before `fish_populate`; `enter_retrieve` line-out from the world rod tip; `boat_update` in `sim_step` for Cast/Wait/Retrieve; Left/Right latch in `play_on_key` (not in Fight), release clears in `game_on_input`, pause clears row/velocity. |
| `src/game/cast.c` | `CAST_X_MIN 44 -> 10` (distance from the rod tip); `game_cast_x` = rod tip + 10 + p*60/1000 clamped to `WORLD_W-2`; `game_cast_sweet_x` returns the rod-tip offset, `game_cast_sweet_world_x` the clamped world x; `game_reel_progress` uses `cast_tip_x`; `game_lure_x` clamps to `[0, WORLD_W]`; `lure_follow_line`/air arc/retrieve-done use the world rod tip and `cast_tip_x`; lure x clamps to the world; `lure_clamp_stern`; `biting` branch keeps the rope constraint. |
| `src/game/fish.c` | `landmark_mult` + `species_weight` in `pick_species_for_zone`; fish spawn/despawn at `cam_x - 10` / `cam_x + 138` (initial populate `cam_x + 12..116`); `fish_offscreen`; `lure_zone_bits` keys off `ly` only. |
| `src/game/fight.c` | `hook_x` clamps to `[0, WORLD_W]`; `hook_fish` clears `boat_vx_milli` and the row flags (the one small hook). |
| `src/game/line.c` | rope anchor and the fight fish use `game_rod_tip_x`; node x clamps to `[0, WORLD_W]`. |
| `src/render/render.h` | `draw_landmarks()` declaration; `BOAT_X` comment. |
| `src/render/scene.c` | `scene_cam_x`/`pos_mod`; cloud parallax (`cam/4`, `cam/2`); `draw_water` wave/foam/dashes in world x; `draw_seabed` speckle + repeated decor at world x with culling; `draw_landmarks` (reeds/rocks/buoy/driftwood); `draw_line_rope` subtracts `cam` from the nodes; `draw_fish_population` subtracts `cam` and culls off-screen. |
| `src/render/play.c` | the four play screens: `boat_x = game_boat_x - cam`; lure/ripple/splash `- cam`; cast posts at `game_cast_sweet_world_x - cam`, landing `game_cast_x - cam`; fight hook spot `tip_x + (fight_x - tip_world_x)*d/1000`; `draw_landmarks` calls. |
| `tools/perf-game-trace.c` | hash adds `game_boat_x`, `game_rod_tip_x`, `game_cam_x`, `game_cast_sweet_world_x(0..2)`. |
| `tools/map-boat-check.c` | new harness (section 7). |

No sprite, menu (title/dock/shop/log/pause), save or `main.c` changes;
`render/menus.c` is untouched (title art stays at `BOAT_X`, camera 0).

## 7. Harness updates

- **New**: `tools/map-boat-check.c` — see section 8.
- `tools/perf-game-trace.c`: hashes the new world accessors.
- `tools/verify-autoplay.c`, `tools/bounty-check.c`, `tools/bigfish-check.c`,
  `tools/jig-check.c`, `tools/hunt-core-checks.c`,
  `tools/device-furi-sim.{sh,c}`, `tools/device-furi-fw.{sh,c}`,
  `tools/device-mock/**`, `tools/perf-render-run.sh`: **no edits needed** —
  they only use the public API / relative positions and still pass unchanged
  (outputs below). `jig-check`/`bigfish-check` set their lure at world x 34/64
  which is the boat's home rod tip / a valid world x, and `hunt-core-checks`
  leaves the fish at world x 0 (inside the camera at 0), so no assertion was
  obsolete.
- `tools/jig-equivalence.c`: **not applicable as a base compare any more, not
  faked.** Its base is `1e6e502` (pre-jigging); that base already disagrees
  with this branch's parent `f75220d` (40 of the 41 output lines differ in
  their rng counts, all hashes differ), so the harness was already stale
  before map-boat. Compiled unchanged against `f75220d` and this branch the
  per-seed `rng=` counts are **identical for all 41 lines** (40 seeds + the
  combined line), while the field digest differs because the harness hashes
  `game_cast_sweet_x()` (now the rod-tip offset) and the entity positions are
  world x. Run: `clang -std=c11 -O1 -g -w -I <tree>/src/game -I emu/include
  tools/jig-equivalence.c <tree>/src/game/*.c -Wl,--wrap=rng_next -o
  /tmp/jig-eq && /tmp/jig-eq 400`.
- `tools/bounty-rng-check.sh` (not in the allow-list, no edits): the static
  "no rng_next in bounty.c" check still passes and the recorded
  `rng_calls=3443` is **identical**, but the reference is a byte-level
  digest of `GameState` (`bounty-rng-ref.txt`), which changed with the new
  struct fields (and the depth-band habitat change), so the hash lines
  differ. The reference would have to be re-recorded (out of scope here).
- `tools/perf-render-run.sh --mode trace`: works; the frame hashes differ
  from the base (rendering changed by design). `--mode count` aborts on a
  pre-existing harness bug (`g_stats[9]` indexed with the 12-value `Screen`
  enum; the same abort happens on the base tree) — untouched.

## 8. Proofs (actual outputs)

Gates, run from the worktree root on the committed tree:

```
$ make -s -C emu clean; make -s -C emu sim; make -s -C emu smoke; make -s -C emu barcheck
sim: game_init seed=1
sim: headless ok — 60 frames @ 16 ms dt, seed 1, 1525 ink pixels
smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes
bar_check OK: 14 states, rows 7..63 clear, halo clears only, coin widths ok
```

Play screens at the home camera (same scripted sequence on the base `f75220d`
and this branch, PBM bytes compared): title 1977, cast 1137, wait-in-flight
1195, wait 1179, retrieve 1178 ink px — **all five identical** on both trees
(`cmp` clean); only the camera-away screens differ (the title smoke numbers
above are the same 1525/1034 as before).

```
$ clang ... tools/map-boat-check.c src/game/*.c -o /tmp/mbc && /tmp/mbc
1 rowing: world 384, speed 22 px/s, boat 8..356, camera 0..256
1b fight anchor: boat stays at 40
2 cast: home 44..104 relative to the rod tip; right end clamps to 382
3 trolling: lure dragged 156 px, rope len 32, ends y=39
4 bands: near y32, mid y49, far y51; depth-only interest verified
5 landmarks: reeds MINNOW 527->602 PERCH 903->1020 | rocks PIKE 896->1111 | buoy CATFISH 229->393 CARP 33->41 (n=3000)
6 fish window: 5 replacements, all outside the visible window, 4 fish in view
map-boat-check OK: world/camera, rowing, cast-relative, trolling, depth bands, landmarks, fish window

$ verify-autoplay
autoplay nseeds=200 frame_ms=33 hold_ms=450 save_catches=0 trips=1 casts=200 caught/in_trip=1200 nohook_or_stuck=0 landed_without_fish=0

$ bounty-check
full trips: trips=36 landings=216 completions=26 kinds=[16 4 4 0 4 8]
bounty_check OK: roll, progress, single bonus, expiry, 36 trips, save 68 B

$ bigfish-check
(a) ... OVERALL 2317995 spawns, new_large 10.245%
(d) cm values checked: 223 (large: 72), flag/cue mismatches: 0, coin mismatches: 0
(e) serialized bytes: 68 (expect 68), magic=PANG version=2, round-trip=OK

$ hunt-core-checks
bob: above=199 below=199
trip end: screen=11 casts_left=0 total_casts=6 save_dirty=1
telegraph: true_frames=80

$ jig-check (with -DJIG_WRAP)
jig-check: all checks passed

$ sh tools/device-furi-sim.sh
== prefix catch == ... CAUGHT (exit=0)
== current catch == CAUGHT (exit=0); --queue: dropped=0 (prefix 12)
$ sh tools/device-furi-fw.sh
current: CAUGHT, fw: gui_q_overflows=0 gui_discarded=0 vp_lockup_warnings=0 ... (prefix: 1)

$ /home/hermes/pocket-angler/.venv/bin/ufbt
17 x CC (== find src -name '*.c' | wc -l = 17), INSTALL dist/pocket_angler.fap (73344 B),
APPCHK Target: 7, API: 88.2; compile_commands.json = 17 entries (src only)

$ per-file clang -std=c11 -Wall -Wextra -Werror -fsyntax-only -Isrc -Isrc/game -Isrc/render -Iemu/include -Iemu/shim -Iemu/shim/u8g2 <f>
all 17 src/**/*.c clean (main.c with -Itools/device-mock)

$ clang -fsanitize=address,undefined ... tools/perf-game-trace.c src/game/*.c -o /tmp/g_san && /tmp/g_san trace 400   -> rc=0
$ clang -fsanitize=address,undefined ... tools/map-boat-check.c src/game/*.c -o /tmp/mbc_san && /tmp/mbc_san           -> rc=0, OK
$ node --check emu/dev.mjs -> ok
$ python3 tools/gen_sprites.py && git diff --exit-code src/render/sprites.h src/render/sprites.c src/render/shop_sprites.h -> no diff
$ sh tools/perf-render-run.sh $PWD --mode trace --seeds 1 --dt 16 -> TRACE seed=1 dt=16 frames=6511 digest=44b3875c09f37abd
$ clang ... tools/perf-game-trace.c src/game/*.c && /tmp/g trace 400 -> combined=9ee19d35220f4ef3 (new hash; state layout changed)
```

`perf-game-trace` RNG parity check on the home water: base `f75220d` vs this
branch, 20 000-frame no-row scripted bench: `rng=2644` vs `rng=2436`. The
difference is the depth-band habitat change (a lure at a given depth is now
in a depth band regardless of its world x, so some fish notice/spook where
the old screen-space boxes did not); the landmark code itself adds no draws
(`map-boat-check` compares the rng state after the same fish spawns at a
landmark and in open water: equal). `bounty-rng-check`'s recorded rng_calls
3443 is also unchanged.

## 9. Risks / deferred

- **Trolling look**: the lure trails at the surface behind the stern and the
  rope may be drawn over the 24-px hull when the boat rows past the lure; the
  stern clamp keeps the lure in front of the stern but the rope is still a
  straight anchor-to-lure line. Cosmetic only.
- **Cast at the far right edge** clamps to `WORLD_W - 2` (382), so the three
  sweet-spot posts pile up near the edge and only a short cast is possible
  there; row a little left to use the full power meter. Documented in README.
- **Landmarks bias only fish spawned while the lure is in the water inside
  the landmark's x-range** (as specified); fish already in the tank are not
  re-rolled, so the effect on a given bite is a modest statistical shift,
  not a guarantee.
- **Fish window** is the camera ±10 px, so the rightmost spawn can be at
  world 394 (off-screen by 10 px, like the old -10 left spawn); it is never
  drawn inside the view and never respawns while visible.
- `MAX_FISH` stays 5 (RAM is fine either way); the tank is refilled relative
  to the camera instead of spreading 5 fish over 384 px. Raising it would
  change the RNG stream and the tuned catchability; deferred.
- `jig-equivalence` base compare and `bounty-rng-check`'s recorded hash
  reference are not applicable to any GameState-layout change (section 7).
- `perf-render-trace --mode count` pre-existing g_stats[9] overflow (base
  too); `--mode trace` works.
- `World` state (`boat_x_milli`, `boat_vx_milli`, row flags) lives in
  `GameState` only and is not persisted: a fresh boot starts at
  `BOAT_X_MIN` (camera 0, the home water); the boat keeps its position
  across trips within one session. The 68-byte save format is untouched.

