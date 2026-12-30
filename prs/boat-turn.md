# Boat turning + world ends (`agent/boat-turn`)

The boat now faces its direction of travel (mirroring hull, angler, rod and
wake, and casting to the side it faces) and the two world ends have legible
stone quays so rowing past the camera clamp visibly arrives somewhere. Facing
right is bit-identical to base `b78a30f`; the save format and RNG stream are
untouched.

## 1. Facing model

`GameState` gains a small `boat-turn` block after `cast_tip_x` (save data is
untouched):

| field | meaning |
|---|---|
| `int8_t boat_dir` | facing: `+1` right (fresh game), `-1` left |
| `uint16_t turn_hold_ms` | ms the opposite row key has been held on ScreenCast |
| `uint16_t turn_anim_ms` | >0 while the bow-splash turn animation plays (200 ms) |

Rules:

- **Turn only on ScreenCast** (the rod is free). Holding the opposite row key
  for `TURN_FLIP_MS` = **150 ms** while on ScreenCast flips `boat_dir` and
  starts `turn_anim_ms`. A shorter tap does not turn the boat (no jitter).
  Any other key state (both keys / no keys / same-direction key) resets the
  hold timer.
- **Locked once a cast is out**: in `ScreenWait`, `ScreenRetrieve` and
  `ScreenFight` `boat_dir` never changes. The boat still rows left/right, so
  it backs up rather than turning; the cast facing stays until the cast
  resolves (`enter_cast` clears the hold timer, and the next cast may turn).
- **Fight** keeps the hook facing and the boat anchored (existing anchor:
  `hook_fish` zeroes velocity/row flags; Left/Right are ignored).
- A fresh game (`game_init`) sets `boat_dir = +1`.
- The turn splash is purely visual: `draw_cast` draws a small ripple + two
  bow dots on the new side while `turn_anim_ms > 0`.

## 2. Geometry table (facing right vs facing left)

The boat is mirrored about the hull sprite box: `SPR_BOAT` is 24 px wide drawn
at `base_x - 1 .. base_x + 22`, mirror axis `base_x + 10.5`, so any local
offset `x` maps to `2*base_x + 21 - x`.

| quantity | facing right (`+1`) | facing left (`-1`) |
|---|---|---|
| `game_rod_tip_x` | `boat_x + 26` (`ROD_TIP_OFF`) | `boat_x - 5` (`ROD_TIP_OFF_LEFT` = `21 - 26`) |
| `game_cast_x(p)` | `tip + 10 + p*60/1000` | `tip - (10 + p*60/1000)` |
| world clamp on landing | `min(..., 382)` (unchanged) | `max(..., 0)`, also `<= 382` |
| `game_cast_sweet_x(z)` | `10 + sweet*60/1000` (unchanged positive offset) | same value (offset), negated by the world helper |
| `game_cast_sweet_world_x(z)` | `tip + 22/40/62` | `tip - 22/40/62` (clamped `0..382`) |
| lure stern clamp (trolling) | `lure_x >= boat_x + 1 px` | `lure_x <= boat_x + 20 px` (mirror of `+1`: `21 - 1`) |
| hull sprite | `SPR_BOAT` at `base_x - 1`, unflipped | same box, `SPR_FLIP` |
| angler rest/pull x | `base_x + 4` | `base_x + 10` (mirrored 8-wide interval) |
| angler reel x (`bend>=3`) | `base_x + 7` | `base_x + 7` (mirror of itself) |
| angler sprite flag | unflipped | `SPR_FLIP` |
| rod hand/mid/tip | `boat_pose()` forward/pull stations | same pose mirrored by `2*base_x+21 - x` |
| pull-back full (1000) tip | `base_x - 1` | `base_x + 22` |
| wake ticks | lines `1..base_x+1` and `base_x+18..base_x+27` at `water_y+1` | mirrored (`sum-1 .. sum-(base_x+1)`, `sum-(base_x+18) .. sum-(base_x+27)`) |
| cast preview arc | tip → `game_cast_x`, both from the drawn pull tip | same, tip/marker on the left |
| rope anchor / fight | `game_rod_tip_x` (world) | mirrored `game_rod_tip_x` (world) |
| fight start distance `rel_x` | `fight_x - tip` (>= 0) | `|fight_x - tip|` |
| `draw_fight` fish x | `tip_screen + (fight_x - tip_world)*d/1000` | same formula, negative delta (works unchanged) |
| fish notice / interest | `abs(fish.x - lure.x) <= dx` (already side-agnostic) | unchanged |
| lure x / rope node clamps | `0 .. WORLD_W` (already) | unchanged (both ends) |

Renderer API: `draw_boat` / `draw_boat_pull` / `boat_tip` / `boat_tip_pull`
keep their base signatures (used by `menus.c` for the title/mode art, always
facing right, so the title is untouched). New `*_dir(..., dir)` variants are
used by `play.c`; `dir < 0` flips the sprites and mirrors the rod pose, angler
position and wake.

With facing right (`boat_dir >= 0`) every expression reduces to the base
arithmetic (the extra clamp `x < 0` is unreachable because the right-side cast
is always `>= tip+10`), so existing harnesses and recorded references pass
unchanged.

## 3. World ends

- `cam_x = clamp(boat_x - 8, 0, 256)` is unchanged, so the hull reaches
  `BOAT_X_MIN = 8 .. BOAT_X_MAX = 356` while the camera is clamped at 0 / 256;
  the hull's screen x runs 8..100. Both facings keep the hull box
  (`bx-1..bx+22`) and both rod tips (`bx+26` forward / `bx-5` mirrored, pull
  stations) inside 0..127 at both ends.
- **Banks**: `draw_world_ends()` in `scene.c` draws a 6-px stone quay with
  mortar courses and a mooring post at world x **0..5** and **378..383**
  (rows 11..57, below the top bar and above the seabed). It is called from
  the four play screens right after `draw_seabed` and before landmarks, and
  culls off screen; it scrolls in like a landmark. It is purely visual: no
  simulation change, no new landmark weight.
- **Home view**: at `cam = 0` only the left bank shows, only in columns 0..5.
  Comparing PBM frames against extracted base `b78a30f`: the title screen is
  **0 differing pixels** (menus never call `draw_world_ends`), and the play
  frames (cast charging / wait settled at home, facing right) differ only in
  **x 0..5, y 11..57** (205 / 186 px = the left bank). Title smoke stays
  **1525 ink px / 1034 B**.
- Casting at the left end facing left clamps the landing (and sweet posts) to
  0; casting at the right end facing right clamps to 382; lure and rope nodes
  already clamp to `[0, WORLD_W]` (no node outside the world).

## 4. Proofs

### `tools/boat-turn-check.c` (new; needs render for the drawn-tip checks)

Build (after `make -s -C emu sim`):

```
clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I src/render -I emu/include \
  -I emu/shim -I emu/shim/u8g2 tools/boat-turn-check.c src/game/*.c \
  src/render/*.c emu/shim/canvas.c emu/shim/input.c emu/build/libu8g2.a \
  -o /tmp/boat-turn-check && /tmp/boat-turn-check
```

Actual output:

```
1 fresh/right: dir=+1, home cast 44..104, sweet 56/74/96 (base geometry)
2 turning: tap<150ms no flip, >=150ms flip, flip back on right
3 left geometry: tip boat_x-5, cast tip-(10+p*60/1000), sweet -22/-40/-62
4 left cast/troll: cast 214, lure dragged -178 px, rope len 32
5 clamps: left end facing left -> 0..0, right end facing right -> 382
6 lock: wait/retrieve/fight keep the cast facing; flips back only on ScreenCast
7 ends: boat 8..356, cam 0..256, screen x 8..100, hull/rod on screen
8 catch: full cast->bite->strike->fight->land facing left at 16 and 33 ms
boat-turn-check OK: facing, turn threshold, left geometry, trolling, clamps, lock, ends, catch
```

It asserts: fresh `boat_dir=+1` and the base right-side cast/rod-tip/sweet
numbers (powers 0..1000); 80 ms opposite tap does not flip, `TURN_FLIP_MS-10`
does not, `+20` does, splash timer >0 and expires; left tip `boat_x-5`, left
cast `tip-(10+p*60/1000)` for several powers, mirrored sweet `-22/-40/-62`,
positive `game_cast_sweet_x` accessor unchanged, drawn tip == simulated tip
and mirrored full-pull tip; left cast/line/rope/lure bounds while trolling
(left lure within rope reach, <= `boat_x+20`, in world/water, all 12 rope
nodes in bounds, line length unchanged, lure dragged, facing stays -1);
left end facing left -> 0..0 including a locked+settled cast with all nodes
`>=0`; right end facing right -> 382 including a settled cast; right end
facing-left mirror is `tip-70` inside world; facing locked while rowing right
in wait and retrieve, anchored + locked in a real hooked fight; reeling back
to ScreenCast then holding Right flips back to `+1`; boat reaches 8/356 with
camera 0/256, screen x in [8,100] throughout, hull and both rod poses on
screen; and a full scripted catch (real cast -> bite -> strike -> fight ->
land, pulse policy) succeeds facing left at 16 and 33 ms.

### Base-equivalence (external, scratch)

- Extracted base `b78a30f` with `git archive`; compiled a public-API
  `geom-dump` script (row right 2 s, coast, five cast powers + settle + reel)
  against both trees. Both outputs are **513 identical lines** (`diff` clean):
  facing-right boat/camera/rod-tip/cast/sweet/lure/rope state is bit-identical
  to base.
- Rendered base-compatible PBMs on both trees: title 0 diff px; home cast
  charge 205 diff px and home wait 186 diff px, both strictly x 0..5, y 11..57
  (the left bank).

### Render frames (`tools/boat-turn-render.c`, new)

Build/run like loot-ui-render (`make -s -C emu sim` first), output dir arg.
Prints ink and band coverage; PBMs reviewed visually (mirrored boat/angler/rod,
arc + posts + lure on the facing side, banks at both ends, fight bend on the
left).

```
cast_right_charging  ink=1346  rows[0..6]=  88 [7..17]= 216 [18..57]=  834 [58..63]= 208
wait_right           ink=1064  rows[0..6]= 131 [7..17]= 162 [18..57]=  563 [58..63]= 208
cast_left_charging   ink=1196  rows[0..6]=  88 [7..17]= 228 [18..57]=  670 [58..63]= 210
wait_left            ink=1221  rows[0..6]= 131 [7..17]= 215 [18..57]=  665 [58..63]= 210
left_bank            ink=1350  rows[0..6]=  89 [7..17]= 223 [18..57]=  830 [58..63]= 208
right_bank           ink=1229  rows[0..6]=  89 [7..17]= 220 [18..57]=  710 [58..63]= 210
fight_left           ink=1315  rows[0..6]= 131 [7..17]= 181 [18..57]=  658 [58..63]= 345
```

(Seabed ink rises 208 -> 210 on the right-end frames because the right bank
reaches the seabed edge inside the view; top-bar ink is unchanged by the
banks — only the existing post row 11..17 sits in the sky band. No ink rows
0..6 beyond the bar.)

## 5. Gates (run on the committed tree)

```
make -s -C emu clean; make -s -C emu sim; make -s -C emu smoke; make -s -C emu barcheck
  sim: headless ok — 60 frames @ 16 ms dt, seed 1, 1525 ink pixels
  smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes
  bar_check OK: 14 states, rows 7..63 clear, halo clears only, coin widths ok

/home/hermes/pocket-angler/.venv/bin/ufbt
  18 x CC (== find src -name '*.c' | wc -l = 18), dist/pocket_angler.fap,
  APPCHK Target: 7, API: 88.2

sh tools/device-furi-sim.sh   -> CAUGHT; --queue dropped=0
sh tools/device-furi-fw.sh    -> CAUGHT; gui_q_overflows=0 vp_lockup_warnings=0

map-boat-check OK (unchanged; right-facing geometry base-identical)
verify-autoplay: autoplay nseeds=200 frame_ms=33 hold_ms=450 ... nohook_or_stuck=0
bounty-check OK (36 trips, save 80 B)
bigfish-check: (e) serialized bytes 80 (expect 80), round-trip OK
hunt-core-checks: telegraph true_frames=80
jig-check: all checks passed
loot-check OK; loot-logic-check OK
bounty-rng-check OK (same recorded reference: new fields are in the skipped
  boat block of bounty-trace's GameState hash, rng_calls unchanged -> no
  tools/bounty-rng-ref.txt edit needed)
fight-feel-check ran (distance ratio 1.61x)
boat-turn-check OK (above)

per-file clang -std=c11 -Wall -Wextra -Werror -fsyntax-only: all 18 src/*.c clean
ASan+UBSan: perf-game-trace trace 400 rc=0; boat-turn-check rc=0
node --check emu/dev.mjs -> ok
```

`tools/map-boat-check.c` was not edited (it already covers rowing/clamps/
trolling/bands/landmarks/fish window for facing right and passes unchanged).

## 6. Files touched

`src/game/game.h`, `src/game/game.c` (facing state, turn threshold in
`boat_update`, splash-countdown in `sim_step`, `game_rod_tip_x`),
`src/game/cast.c` (`boat_facing`, facing-aware cast/sweet/clamp and stern
clamp), `src/game/fight.c` (`rel_x` magnitude), `src/render/render.h`
(facing-aware boat/tip variants + `draw_world_ends`), `src/render/scene.c`
(mirrored `boat_pose`/`draw_boat_pose`, `*_dir` wrappers, mirrored wake,
`draw_world_ends`/`draw_end_bank`), `src/render/play.c` (pass facing, world
banks, bow splash on cast), new `tools/boat-turn-check.c`,
`tools/boat-turn-render.c`, `prs/boat-turn.md`, `README.md`.
No save, loot, shop, main, menus, emu or sprite changes.

## 7. Risks / notes

- **Left casts at mid-world camera**: the camera still anchors the boat at
  screen x 8 (`cam = boat_x - 8`), so when facing left mid-world a left cast
  lands off the left edge of the visible screen (the lure/world geometry is
  valid and clamps; only the view is left). At the left world end (cam 0) the
  short cast clamps to 0; at the right end the clamped camera keeps a left
  cast visible. This follows the specified fixed camera formula; changing the
  camera side was out of scope.
- **Turn feel** is a 150 ms threshold + bow splash, not a multi-frame
  animation; a player who taps the opposite key repeatedly will not turn
  until the key is held. Intentional (no jitter).
- **Banks change the home play view** at columns 0..5 (not the title, not the
  dock/shop/log/menus); recorded above.
- **`bounty-rng-ref.txt`** did not need re-recording because bounty-trace
  skips the boat block; if that script's cut/resume range ever changes, the
  new fields will shift its hash.
- Facing state is in RAM only (not saved), like the rest of boat/world state.