# Bug hunt: core simulation & persistence (`game*.c`, `save.c`)

Scope: `src/game.c`, `src/game.h`, `src/game_internal.h`, `src/game_cast.c`,
`src/game_data.c`, `src/game_fight.c`, `src/game_fish.c`, `src/game_line.c`,
`src/game_util.c`, `src/save.c`. Branch `agent/bug-core`.

## Fixed

### 1. Trip end did not mark the save dirty unless the trip set a new best
- File: `src/game.c:105-115` (`advance_after_cast`)
- Repro/evidence: complete a 6-cast trip with no catches (early reel-in each
  cast). Before the fix:
  `trip end screen=8 casts_left=0 total_casts=6 save_dirty=0 best_trip=0`.
  `total_casts` is incremented in `cast_lock` and deliberately deferred to the
  next real save point, but at trip end `save_dirty` was only set inside the
  `trip_new_best` branch. A zero-catch trip therefore never requested the
  documented trip-end save.
- Fix: always set `save_dirty = true` when a trip reaches `casts_left == 0`
  (after updating `best_trip` when applicable).
- Deterministic check: after the fix the same run reports
  `trip end screen=8 casts_left=0 total_casts=6 save_dirty=1 best_trip=0`.

### 2. Fish bob triangle wave was one-sided
- File: `src/game_fish.c:29-34` (`fish_bob_milli`)
- Repro/evidence: with a cruise fish (`home_y_milli=30000`, `bob_phase` swept
  through the 2000 ms cycle), every sample had `y_milli <= home_y_milli`.
  The expression `(ph < 1000 ? ph - 1000 : 1000 - ph) * 2` only returned
  `-2000..0`, contradicting the documented `-1000..1000` triangle and
  `+/- 2 px` bob. Sampled counts before fix: `below_count=0, above_count=199`.
- Fix: build the symmetric triangle `(ph < 1000 ? ph : 2000 - ph)` and map it
  to `-2000..2000` (`tri * 4 - 2000`).
- Deterministic check: after the fix the same sweep gives
  `below_count=199, above_count=199`.

### 3. `GameState.telegraph` was never raised during the warning window
- File: `src/game_fight.c:246-248` (`fight_update`), field set in
  `hook_fish` at `src/game_fight.c:84`.
- Repro/evidence: with a fight at `bursts_left=3`, `burst_period_ms=1000`,
  `THRASH_WARN_MS=400`, the fish reached the warning window
  (`telegraph_cued` was true for 179 simulation frames) while
  `state->telegraph` remained false for 0 frames true. The field is part of
  the public `GameState` and was cleared on hook but never set.
- Fix: update `state->telegraph` each fight step from the same pre-burst
  condition used to cue the warning (`bursts_left > 0 && !bursting &&
  burst_phase_ms >= burst_period_ms - THRASH_WARN_MS`).
- Deterministic check: same fight now reports `telegraph true frames=80`,
  matching the warning interval.

## Checked and found sound
- Cast/lure/retrieve state transitions, cast numbering, cast consumption, and
  trip summary after 6 casts (including catch vs snap/slack result paths and
  early reel-in).
- Fish spawning/zone masks/habitat checks/interest/nibble/bite, `bite_fish`
  indexing, spook cooldown, legendary/perfect rules, `easy_first`.
- Fight tension/slack/snap math and fixed-step dt handling; line rope bounds and
  integer math.
- Save serialization round-trip, checksum, version rejection, bounds/clamps,
  and field layout.
- Shop prices/levels/bait refill and RNG determinism.

## Deferred
- None.

## Verification

```
$ make -s -C emu sim
sim: game_init seed=1
$ make -s -C emu smoke
sim: headless ok — 60 frames @ 16 ms dt, seed 1, 985 ink pixels
smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes
$ /home/hermes/pocket-angler/.venv/bin/ufbt
...
FAP /home/hermes/worktrees/pa-bug-core/dist/pocket_angler.fap
```

Also run with `-fsanitize=address,undefined`: randomized multi-trip input fuzz
and invariant fuzz both pass with no diagnostics. The deterministic checks for
the three fixes live in `tools/hunt-core-checks.c` (build command in its header)
and report `bob: above=199 below=199`, `trip end: ... save_dirty=1`, and
`telegraph: true_frames=80`.
