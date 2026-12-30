# Jigging with Down during the wait (agent/jigging)

Branch `agent/jigging`, based on `dev` (`1e6e502`).

A quick **Down** tap in the wait now jigs the lure: it hops up 3 px on its
line and the splash calls fish in for 0.6 s. A hold is still the line release
(sink deeper), and holding to sink is preserved. Jigging a fish that is
already on the lure (hovering / nibbling) spooks it with the same penalty as
an early strike.

```
1. Input      Down press in ScreenWait (lure in the water, not paused)
              -> the hop happens at the press; the press starts a 250 ms
                 tap/hold window.  Down still held at 250 ms (and not stale)
                 -> pay_line = true, from then on identical to before.
              Down release -> jig_down = false, pay_line = false.
              Down before the lure is wet (cast flight, or the first wet
              step) or while a fish already has the lure -> pay_line = true
              exactly as before (no tap split, no hop).
2. Physics    lure_jig(): lure_vy_milli = -60 px/s (an upward velocity
              impulse on the lure hanging on its fixed-length line).
              lure_update() integrates it unchanged; gravity + drag
              (180 px/s^2, 10/s) bring it back and it settles; the line
              projection only ever sees a shorter distance (slack), so the
              fixed-length constraint holds.  In the wait the lure is clamped
              to the waterline (it can be hoisted up to the surface, never out
              of the water); the clamp is ScreenWait-only because the reel
              retrieve legitimately reels the lure up past the waterline.
              No rng_next() anywhere in the jig path.
3. Fish       fish.c interest code only, while jig_pulse_ms > 0:
              - fish_can_notice(): notice box x1.20 (60 -> 72 px, 16 -> 19 px)
              - FishInterested timer and the FishHover settle timer count down
                20% faster (dt + dt*20/100).
              Nothing else changes: a fish that is never jigged at sees the
              exact same numbers as before.
4. Spook      A tap while state->nibble_window_ms > 0 or any fish is in
              FishHover is an over-eager action: wait_spook() runs the same
              three steps as wait_on_ok()'s early strike (bait_charges-- if
              > 0; fish_spook_focus -> fishes bolt, quiet_ms = 2500; then
              fish_cancel_focus).  The hop still plays.  A tap with no fish on
              the lure costs nothing.
5. Feedback   play.c draw_wait(): 3 ticks above the hopping lure for 160 ms,
              then a small ripple around the lure (alternating), for
              JIG_ANIM_MS = 450 ms.  GameSfxNibble is queued on a jig (only
              when it does not spook).  No new sfx, no scene.c changes.
```

## Tuning numbers (and why)

| Name | Value | Why |
|---|---|---|
| `JIG_IMPULSE_PX_PER_S` | 60 px/s | With WATER_GRAVITY 180 and WATER_DRAG 10 the damped hop is `v(t)=18-78e^-10t`: it stops after ~147 ms and rises 3.4 px (3.11 px measured at the 5 ms step). That is the "2-4 px up then settle" target. The 25-35 px/s in the brief only gives ~1.2 px here (drag is strong), too small to read on a 128x64 screen. |
| `JIG_TAP_MS` | 250 ms | The tap/hold split. A tap is < 250 ms; holding to 250 ms releases the line from then on. |
| `JIG_PULSE_MS` | 600 ms | How long after a tap the attractor stays on. Long enough for a fish already in range to commit, short enough that the angler must keep tapping to keep calling fish. |
| `JIG_ANIM_MS` | 450 ms | Tick spurt 160 ms + a couple of flickering ripples. |
| Notice box | x1.20 (72 x 19 px) | "modestly (FISH_NOTICE_DX/DY + ~20%)". 72 px is just past the 60 px box; fish still have to cruise near. |
| Interest / settle timers | x1.20 (20% faster) | Upper end of the "~15-20%" range, only while a pulse is live. |
| Spook | full early-strike path | Chosen over a lighter penalty: it is the same mistake (yanking the lure while the fish is on it), reuses the existing rules (bait charge, 2.5 s quiet, bolt) and the comment in `wait_on_ok` already defines the cost. |

The hold path was chosen to be "hop at press, then sink after the tap window":
a hold therefore behaves exactly like before except for the leading 250 ms
(and the hop at the press). The alternative (hop only on release) would make
a hold's start invisible; this one gives immediate feedback and keeps
`pay_line` never true for a tap.

## Proofs (`tools/jig-check.c`, `tools/jig-equivalence.c`)

`jig-check` (50 seeds where it says so):

```
1a real cast tap: max_up=5px pay_line_ever=0 lowest_lure_y_milli=23233 (surface=18000)
1b tap on a hanging lure: hop=3.11px back_after_600ms=0.00px line_len 41000->41000 pay_line=0
1c hold Down: pay_line_at_400ms=1 deeper_at_900ms=11px line_len=46790 (control 32000) pay_line_after_release=0
1d in-flight Down: pay_line=1
2a notice box, dx=62..71 px (60 normal / 72 jig), 50 seeds: noticed control 0/50, jig 50/50 (mean 0 ms)
2b interest timer, dx=40, 50 seeds: time to commit (FishApproach) jig 440 ms (n=50) vs control 528 ms (n=50) = 16.6% faster
2c time to the bite, dx=40: jig 3090 ms (n=50) vs control 3180 ms (n=50) = 2.8% faster
3a jig while hovering: fish_state=6 (FishLeaving=6) quiet=2500 bait 3->2 nibble_window=0 biting=0
3b jig in the nibble window: fish_state=6 quiet=2500 bait 3->2 nibble_window=0 nibble_anim=0 biting=0
3c jig with no fish on it: quiet=0 bait=3 pulse=600 anim=450
3d jig after a spook: quiet=2450->2450 bait=2
4 rng: tap=0 calls, the next 1 s (no fish, quiet)=0 calls
jig-check: all checks passed
```

- (1) A tap hops the lure (3.11 px on a hanging lure, 5 px on the still
  swinging cast lure), returns to the same height (0.00 px after 600 ms),
  never goes above the waterline, never sets `pay_line` and never spools line.
  Holding > 300 ms sets `pay_line` at 250 ms, spools line (32000 -> 46790
  milli at 900 ms) and is 11 px deeper than the untouched control.
- (2) A fish 62..71 px away is never noticed without the jig (0/50) and
  always with it (50/50, at the first tap); inside the box the time to commit
  drops 16.6% and the time to the bite 2.8% (the bite includes the approach,
  which is not sped up).
- (3) Hovering and nibbling spooks are identical to the early strike; a tap
  with no fish is free; a second tap costs no second bait.
- (4) No `rng_next()` from the jig path (wrapped counter: 0 calls at the tap).

`jig-equivalence` is compiled unchanged against base `1e6e502` and against
this branch; the script plays 4000 frames of full cast/wait/nibble/strike/
fight/retrieve/summary sessions at seeds 1..20 and dt 16 & 33 with **no Down
in the wait**, hashing every GameState field common to both sides (field by
field, not raw bytes) plus every public accessor after each frame, and
counting `rng_next()` calls with `-Wl,--wrap=rng_next`:

```
base  : combined=ab24d909cd7a3059   (40 sessions, per-seed rng counts e.g. seed01 dt16 259, seed01 dt33 531)
branch: combined=ab24d909cd7a3059   -> byte-identical, diff empty
```

Why not `tools/perf-game-trace.c`'s combined hash: it hashes
`sizeof(GameState)` raw bytes and its script presses Down in the wait, so it
cannot be equal across a struct change (4 new members after `pay_line`) nor
across the feature itself. The field digest is the exact same guarantee (all
state equal except the new jig block, which is all-zero for a no-tap script)
and the wrapped rng counter is the same one perf-game-trace uses.

## Gates

```
make -s -C emu clean && make -s -C emu sim && make -s -C emu smoke
  -> 1525 ink pixels, smoke.pbm 1034 bytes (unchanged: the smoke script
     never taps Down, so no wait frame changes; the hop frames were checked
     separately by rendering a tapped wait with the emu shim)
make -s -C emu barcheck     -> OK (14 states, rows 7..63 clear ...)
.venv/bin/ufbt              -> 16 CC = 16 src/**/*.c, INSTALL dist/pocket_angler.fap,
                               APPCHK Target: 7, API: 88.2
sh tools/device-furi-sim.sh -> CAUGHT, exit=0 (--queue dropped=0)
sh tools/device-furi-fw.sh  -> CAUGHT, gui_q_overflows=0, vp_lockup_warnings=0
clang -fsyntax-only -Wall -Wextra -Werror  (all src/game/*.c, src/render/*.c) -> clean
node --check emu/dev.mjs    -> ok
tools/verify-autoplay.c     -> 200 seeds, casts=200, caught/in_trip=1200,
                               nohook_or_stuck=0, landed_without_fish=0
ASan+UBSan: perf-game-trace trace 400 and jig-check -> clean
```

## Files touched

- `src/game/game.h` - `JIG_TAP_MS/PULSE_MS/ANIM_MS`; 4 new members right after
  `bool pay_line` (`jig_down`, `jig_press_ms`, `jig_pulse_ms`, `jig_anim_ms`).
- `src/game/cast.c` - `JIG_IMPULSE_PX_PER_S`, the wait-only waterline clamp in
  `lure_update`, `lure_jig()`.
- `src/game/fish.c` - interest code only: `JIG_NOTICE_PCT`/`JIG_TIMER_PCT`,
  `fish_can_notice` box, the two timer countdowns.
- `src/game/game.c` - `play_on_key` ScreenWait branch, `wait_update` hook,
  helpers `wait_nibbling` / `wait_spook` / `wait_jig`.
- `src/game/game_internal.h` - `lure_jig` declaration.
- `src/render/play.c` - the hop ticks/ripple in `draw_wait`.
- `tools/jig-check.c`, `tools/jig-equivalence.c`, `prs/jigging.md`,
  `README.md` (Wait paragraph, Controls, tools table).

No changes to fight.c, line.c, menus.c, shop.c, main.c or emu/**.

## Risks / notes

- **Hold latency**: holding Down now sinks starting at 250 ms after the press
  (not at the press) and hops the lure once at the press. The line length at
  400 ms is 46100 vs 41000 before; the sink rate after that is identical.
- **Jigging at the surface**: the upward impulse works against the pendular
  swing, so tapping every 350 ms while the lure still hangs near the surface
  after the landing keeps it up there (measured: the first interest 180 ms
  later than the no-jig control on a near cast). Jig when the lure is
  hanging/settled; this is the lure physics, not a bug, but worth a README
  line if players report it.
- **Spook is harsh by design**: any tap while a fish is in FishHover (which
  includes the settle phase before the nibble) bolts it and spends a bait.
  A tap while the fish is merely Interested/Approaching is safe. If playtests
  show it is too punishing, gate the spook on `nibble_window_ms > 0 ||
  nibbles_left > 0` instead of the whole hover.
- The new GameState members change `sizeof(GameState)` and field offsets:
  any harness that hashes the raw struct across this commit (perf-game-trace)
  will see different values; `tools/jig-equivalence.c` is the field-level
  comparison to use.
- A Down press that survives a pause is dropped as stale (the hold is
  `> JIG_TAP_MS + MAX_STEP_MS` then); it cannot release the line on its own.
- `jig_pulse_ms` / `jig_anim_ms` are only decremented in `wait_update`, so
  they can linger across a quick retrieve -> Down -> back to wait; harmless
  (the pulse only widens the notice box) but it is why the pulse is not reset
  in `enter_wait` (that function was out of scope for this branch).
