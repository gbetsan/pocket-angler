# Bounty Board

Branch `agent/bounty` (from `dev` @ `1e6e502`). One small goal per trip,
rolled deterministically from existing save counters, paying a coin/score
bonus once. The fish simulation and the 68-byte save format are untouched.

## What it does

- New module `src/game/bounty.c` + `src/game/bounty.h` (pure, no furi/storage).
- `GameState` gets a clearly delimited in-RAM block right after
  `bool trip_new_best;` (`bounty_kind`, `bounty_progress`, `bounty_species`,
  `bounty_zone_mask`, `bounty_done`). `SaveData` / `save.c` are NOT changed
  (serialized save stays exactly 68 bytes, golden hash checked).
- `bounty_roll()` runs once in `start_trip()`:
  `kind = (save.total_casts / 6 + save.total_catches + save.seen_mask) % 6`.
  No `rng_next()` call.
- Progress is tracked in `bounty_on_land()`, called from `land_fish()` right
  after the result fields are final (`result_fish`, `result_cm`,
  `result_zone`, `result_perfect` already set).
- Completion pays once: **+50 coins** (added to `save.coins` AND
  `trip_coins`) and **+40 trip score**, sets `save_dirty = true`, and queues
  the existing `GameSfxSpecial`. Expired bounties pay nothing, no penalty.
- UI (`src/render/menus.c`):
  - Dock: one-line strip under the three tiles (dock tiles are 5 px shorter to
    make room) in the 3x5 pixel font: `BOUNTY <GOAL> n/t`, with a star while
    active and a check mark once paid. Examples: `BOUNTY CATCH 2 FISH 1/2`,
    `BOUNTY CATCH GOLDEN CARP 1/1`, `BOUNTY CATCH 2 ZONES 2/2`.
  - Summary: top strip `BOUNTY DONE +50C` when paid, `BOUNTY MISSED` when the
    goal expired (3x5 pixel font, centred, clear of the check/casts glyphs).

## Bounty kinds and bonuses

| Kind | Goal | Target | Bonus |
|---|---|---|---|
| `BountyCatchTwo` | catch 2 fish | 2 | +50c, +40 score |
| `BountyCatchSpecies` | catch a species in the log (lowest seen bit; MINNOW fallback) | 1 | +50c, +40 score |
| `BountyBig` | land a 30 cm+ fish | 1 | +50c, +40 score |
| `BountyTwoZones` | fish from 2 different zones (3-bit trip mask) | 2 | +50c, +40 score |
| `BountyPerfectCast` | land a fish on a perfect cast | 1 | +50c, +40 score |
| `BountyUncommonPlus` | land an Uncommon or rarer fish | 1 | +50c, +40 score |

Tuning: 50 coins is roughly a third of a typical 3-4 fish trip's coin income
(150-220c), enough to feel like a bonus without replacing the coin economy;
+40 score is paid on the same catch card result and counts toward the trip
best.

## Hooks (all changes outside the new module)

- `src/game/game.h`: `GAME_HAS_BOUNTY` define, the delimited `GameState`
  member block after `trip_new_best`, and the `bounty_on_land()` declaration.
- `src/game/game.c`: `#include "bounty.h"` + one `bounty_roll(state);` line in
  `start_trip()` (plus comment).
- `src/game/fight.c`: **one added line** — `bounty_on_land(state);` in
  `land_fish()` after the result fields are final (the hook has to be there:
  `land_fish` is static and fills the result fields the card and summary use;
  the alternative was a fragile `ScreenResult` transition sniff in `game.c`).
  This is the only edit outside the allow-list's non-conflict files, and it is
  one line.
- `src/render/menus.c`: include, dock tile height 47 → 42 px, `draw_dock_bounty`
  strip, summary top-strip line.
- `README.md`: Bounty Board bullet under "Gameplay loop".

## Proof

### `tools/bounty-check.c` (host harness)

```
$ clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I emu/include \
    tools/bounty-check.c src/game/*.c -o /tmp/bounty-check && /tmp/bounty-check
full trips: trips=36 landings=216 completions=24 kinds=[14 6 5 2 5 4]
bounty_check OK: roll, progress, single bonus, expiry, 36 trips, save 68 B
```

Covers:
- every one of the 6 kinds reachable from the counters and deterministic across
  seeds; species roll picks the lowest seen species, falls back to MINNOW;
- per-kind progress: only qualifying catches advance (wrong species, 29 cm,
  same zone, non-perfect, common fish, snap/slack results do not);
- bonus paid exactly once and never on snap/slack; coins/trip_coins/trip_score
  each get the bonus once; `save_dirty` set;
- 36 full autoplayed trips across 12 seeds × 3 trips: every trip has a valid
  bounty, trip totals always equal landed fish coins/score plus exactly one
  bonus iff done, expired trips pay nothing;
- a full 6-cast no-catch trip: bounty expires with `coins`/`trip_coins`/
  `trip_score` unchanged and `bounty_done == false`;
- save format: `SAVE_BYTES == 68`, `save_serialize` returns 68, magic/version
  bytes, FNV-1a golden `84efecc47c2cdcb5` matches the base build, round-trip.

### `tools/bounty-rng-check.sh` (RNG / simulation equivalence vs base `1e6e502`)

Builds `tools/bounty-trace.c` (the `perf-game-trace.c` scripted controller,
hashing the whole `GameState` except the inserted in-RAM bounty block, with
`-Wl,--wrap=rng_next` counters) against the base tree from
`git archive 1e6e502` and against this branch, then diffs every per-seed hash
and the `rng_next` call count:

```
$ sh tools/bounty-rng-check.sh
combined=eb5186b3023ea653 rng_calls=2972
bounty-rng-check OK: 1e6e502 and the bounty branch match (20 seeds x 2 dt x 400 frames)
```

All 40 per-seed hashes and the combined hash are identical, and `rng_next` is
called the same 2972 times: the bounty roll/tracking does not touch the sim or
the fish/species RNG stream.

### Rendering before/after (per-screen framebuffer hashes, base vs branch)

```
title   same
mode    same
dock    CHANGED (bounty strip + 5 px shorter tiles)
shop    same
log     same
summary CHANGED (bounty result line)
cast    same
wait    same
```

Only the two screens the feature owns changed.

## Gates

- `make -s -C emu clean; make -s -C emu sim; make -s -C emu smoke`:
  `headless ok — 60 frames @ 16 ms dt, seed 1, 1525 ink pixels` (unchanged
  from base — the smoke run stays on the title screen), `smoke.pbm 1034 bytes`
  (unchanged), `bar_check OK: 14 states, rows 7..63 clear`.
- `make -s -C emu barcheck`: OK.
- `.venv/bin/ufbt`: `INSTALL dist/pocket_angler.fap`, `APPCHK ... Target: 7,
  API: 88.2`, 17 CC entries == `find src -name '*.c' | wc -l` = 17.
- `sh tools/device-furi-sim.sh`: CAUGHT, exit 0; `--queue` current dropped=0.
- `sh tools/device-furi-fw.sh`: CAUGHT, exit 0, vp_lockup_warnings=0.
- `clang -std=c11 -Wall -Wextra -Werror -fsyntax-only` per file (with
  `-Itools/device-mock` for `src/main.c`): all files pass.
- `node --check emu/dev.mjs`: OK.

## Deferred / risks

- The catch result card has no bounty chip (the band is already packed with
  zone / FIRST CATCH / NEW! / BEST!); the bonus is shown on the summary line
  and the completed catch already gets `GameSfxSpecial`.
- Before the first trip of a session the dock strip shows the zero default
  (`CATCH 2 FISH 0/2`); on a fresh save that is exactly what the first trip
  rolls. After a trip, the dock shows the goal just played until the next
  `start_trip()` rolls a new one (the roll intentionally lives in
  `start_trip()` per the spec).
- `src/game/fight.c` has a one-line hook (`bounty_on_land(state);`), so a
  parallel branch editing the end of `land_fish` may conflict trivially there.
- `GameState` grew by 4 bytes (704 → 708): the 5-byte block reuses the old
  1-byte padding ahead of `power_milli`, which shifts from offset 96 to 100;
  nothing serializes `GameState` (save is `SaveData`, 68 bytes).
