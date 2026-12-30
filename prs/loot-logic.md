# Loot / trinket / lure / bait logic + seafloor snags (step 2-L)

Branch `agent/loot-logic`, based on `dev` @ `d159f58`.

This wires the loot foundation getters (`src/game/loot.c`) into every gameplay
formula, rolls a per-catch drop on landing, and adds the player-tugged seafloor
snag haul. The UI agent (2-U) owns `src/render/**`, the Screen/DockAction enum
values, UI `GameState` members and the ScreenGear input case.

## Files

| File | Change |
|---|---|
| `src/game/loot.c` | Bait-gated wrappers `game_bait_active`, `game_mod_*_active` (foundation getters with the selected bait only counted while it has charges) |
| `src/game/data.c` | `game_large_cut_cm`, `game_fish_is_large_for_state` (base `game_fish_is_large` unchanged for the renderer) |
| `src/game/cast.c` | COMPASS perfect-window scaling in `game_cast_sweet`; snag state reset in `cast_lock`; `retrieve_update` resolves a snag at the rod tip |
| `src/game/fish.c` | Species weight, bait-gated settle timers, luck/legendary path, FLOAT strike window |
| `src/game/fight.c` | ANCHOR/BLOOD HOOK snap, FEATHER big class in hook/land/trophy, PENNY coins, selected-bait charge, `loot_roll_catch` + drop SFX, clear `result_drop` on a loss |
| `src/game/bounty.c` | TOOTH scales the bounty coins/score payout |
| `src/game/game.c` | JIG pulse length, Down-tap/OK snag hook, haul result, result_continue, selected-bait spend on spooks |
| `src/game/game.h` | `ResultLoot` (last in `ResultKind`), `uint8_t snag_used` right after `snag_hooked`, declaration of `game_fish_is_large_for_state` |
| `src/game/game_internal.h` | Internal declarations for the gated helpers, `game_large_cut_cm`, `snag_resolve` |
| `tools/loot-logic-check.c` | New host proof harness |
| `tools/bounty-rng-ref.txt` | Re-recorded (landings now draw the loot RNG; see Risks) |
| `README.md` | Wait/Fight bullets document gear modifiers, drops and snag hauling |

No changes to `src/render/**`, `src/main.c`, `save.c` or `emu/**`.

## Wiring table

Bait modifiers are gated on `game_bait_charges(state, game_bait_selected(state)) > 0`;
LURE and equipped TRINKET terms are always active.

| Modifier | Call site | Effect |
|---|---|---|
| `game_mod_perfect_window_pct` | `cast.c:game_cast_sweet` | `tol = SWEET_TOLERANCE * pct / 100` (70 -> 84 with COMPASS) |
| `game_mod_strike_window_ms_add` | `fish.c` bite commit | `bite_window_ms = 1100 + 150*(rod-1) + add` (FLOAT +150) |
| `game_mod_snap_bonus` | `fight.c:game_snap_at` | snap threshold `900 + 30*(line-1) + bonus` (ANCHOR +40, BLOOD HOOK -60) |
| `game_mod_coin_pct` | `fight.c:land_fish` | landed value `* pct / 100` after the +10% perfect / +25% big multipliers |
| `game_mod_bounty_pct` | `bounty.c:bounty_pay` | bonus coins and score `* pct / 100` (TOOTH 50/40 -> 62/50) |
| `game_mod_luck` | `fish.c:fish_luck` | `luck = cast_perfect + game_mod_luck_active`; legendary gate `cast_perfect || luck >= 2`; at `luck >= 2` `pick_species_for_zone` rolls twice and keeps the rarer species (the old bait +1 luck rule) |
| `game_mod_settle_pct` | `fish.c` interest + hover settle timers | timer `* pct / 100` (WORM 85%, MAGGOT 65%, CHEESE 110%, lure settle, BLOOD HOOK x75/100), replacing the old flat `-150 ms` worm rule |
| `game_mod_species_weight_pct` | `fish.c:species_weight` | rarity weight `* pct / 100` first, then the landmark multiplier `* mult / 100` on top (integer) |
| `game_mod_jig_pulse_pct` | `game.c:wait_jig` | `jig_pulse_ms = JIG_PULSE_MS * pct / 100` (JIG 600 -> 900 ms) |
| `game_mod_big_cut_delta` | `data.c:game_large_cut_cm` | state-aware big class (FEATHER cut 68% -> 62%): `hook_fish` big burst/tail, `land_fish` `result_big`/+25% coins/+150 score, `save.trophies_mask` bit |
| `loot_roll_catch` | `fight.c:land_fish` | after result fields are final: `result_drop = drop`; on a hit also `GameSfxSpecial` |
| selected bait charge | `fight.c:land_fish` (+ the two wait spook paths) | one charge of `game_bait_selected()` spent, only when > 0 |

**Big class split:** gameplay uses `game_fish_is_large_for_state()` (FEATHER
aware); the renderer keeps using `game_fish_is_large(index, cm)` for the sprite
class, so a 24 cm PERCH under FEATHER lands as BIG ONE while still using the
normal sprite frames.

**Bait gating:** the foundation getters keep their straightforward meaning
(`loot-check` still documents them); the active wrappers subtract/ignore the
bait term when the selected stack is empty. Other bait stacks with charges do
not activate the selected bait's modifiers.

## Seafloor snag flow

Snags never bite; the player tugs them off the seabed.

1. **Eligible state:** `ScreenWait`, lure wet and past `CAST_FLIGHT_MS`, not
   `biting`, `snag_hooked == 0`, `snag_used == 0` (one snag per cast), and
   `loot_snag_at(state, game_lure_x(), game_lure_y(), &id)` is true (lure y in
   47..51 over a `SNAG_SPOTS` x-range).
2. **Triggers:**
   - **Down tap** in `play_on_key` ScreenWait, checked *before* `wait_jig`; a
     hit does **not** call `lure_jig` (no hop, no jig pulse).
   - **OK early reel** in `wait_on_ok`, after the bite / nibble-window cases and
     before the normal early reel; a hit is not a plain retrieve.
3. **Hook (`snag_try_hook`):** `snag_hooked = id + 1`, `snag_used = 1`, clear
   jig/bite/nibble timers, `fish_cancel_focus` + `fish_calm_down`, queue
   `GameSfxHook`, `enter_retrieve`. Holding starts true for the OK press and
   false for the Down tap, so a Down tug never auto-reels.
4. **Haul:** existing `ScreenRetrieve` physics. Hold OK to shorten the line;
   release stops with no penalty; Down is ignored while `snag_hooked != 0`
   (the lure is stuck on the snag); one snag per cast.
5. **Resolve (`snag_resolve`, called by `retrieve_update` at the rod tip):**
   remember `id = snag_hooked - 1`, clear `snag_hooked`, clear `result_drop`,
   call `loot_snag_apply(state, id, &drop)`:
   - `result_drop` is the final drop left by `loot_snag_apply` (the snag itself,
     or the crate's bonus item);
   - `result_coins = drop.amount` for a valid snag (`drop` is always the snag
     `{LootSnag, id, coins}`), 0 for a repeat bottle (`LootNone`);
   - fields: `result_kind = ResultLoot`, `result_fish = 0`, `result_cm = 0`,
     `result_big = false`, `result_perfect = cast_perfect`, `result_zone = 0`,
     `result_new_species/new_best/first_catch = false`, `result_age_ms = 0`;
   - snag coins are also added to `trip_coins` and `trip_score`;
   - `holding = false`, `pay_line = false`, `biting = false`,
     `fish_calm_down`, `screen = ScreenResult` (the lure reset already happened
     in `retrieve_update`, identical to the caught path).
   `loot_snag_apply` returning false (river bottle already paid this save)
   still shows the result as `LootNone` with 0 coins.
6. **Continue:** `result_continue` treats `ResultLoot` like `ResultCaught`
   (`advance_after_cast`: next cast or trip summary). `enter_cast`/`cast_lock`
   reset `snag_used`, `snag_hooked` and `result_drop`, so the next cast is
   clean and the same spot is reusable. Snags never call `bounty_on_land`.

## Proofs (`tools/loot-logic-check.c`)

`clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I emu/include tools/loot-logic-check.c src/game/*.c -o /tmp/loot-logic-check && /tmp/loot-logic-check`

```
A compass: tolerance 70 -> 84 (accepts 280..284, rejects 285)
A anchor/blood: snap 900 -> 940 / 840
A float: strike window 1100 -> 1250 ms
A spoon: luck 0/1 gated, spoon+worm (2) unlocks GOLDEN CARP, perfect cast still does
A feather: cut 25->24, land big +25% coins/+150 score/trophy, hook extra burst
A penny: PERCH 20 coins 29 -> 31
A tooth: bounty 50/40 -> 62/50
B spawns (20000 each):
  MINNOW  FLOAT 3287  SPOON 3093  JIG 2523
  PERCH   FLOAT 6187  SPOON 5749  JIG 6359
  BREAM   FLOAT 2919  SPOON 2411  JIG 3617
  PIKE    FLOAT 5836  SPOON 7623  JIG 4626
  CATFISH FLOAT 1582  SPOON 1046  JIG 2605
  CARP    FLOAT  189  SPOON   78  JIG  270
C bait gate: selected bait only counts with charges; worm 85/1, minnow 180/150, cheese 300
C consume: selected maggot 2->1, worm 3->3
D jig pulse: FLOAT 600 ms -> JIG 900 ms
E landing drops: hits=146 trinket=41 lure=16 bait=89 none=1354
G settle timers: interest 575->488, hover 672->571 (worm 85%)
F snag boot: no hop, haul -> ResultLoot, coins in 0..1, mask set, cast spent 6->5, next cast clean+reusable
F snag misses: shallow y=30 and off-spot x=130 stay jig/reel, no hook
F snag OK-reel: can hooked, release stops, coins=5, mask set
F second tug: snag_used=1 makes both tugs normal (no hook/pay)
F crate bonus (seed 2): primary coins=29, bonus kind=3 id=0 amount=3
F snag bottle: first pays 10, second shows ResultLoot with LootNone/0 and no pay
loot_logic_check OK: trinkets, lures/baits, jig pulse, landing drops, snags
```

Notes:
- Section E drives a real `land_fish` through `fight_update` (seeded 1..1500)
  and checks `result_drop` validity, owned-mask bits and `GameSfxSpecial`; it
  reaches all three drop kinds (trinket/lure/bait).
- Section F uses a real trip (title -> mode -> dock -> cast) and the real
  retrieve physics; the snag end-to-end paths cover boot (Down), can (OK),
  crate bonus and the bottle's once-per-save rule.
- `G` verifies both the interest timer and the hover settle timer are
  multiplied by 85% for an active WORM stack.

All existing harnesses stay green: `loot-check`, `fight-feel-check`,
`bounty-check`, `bigfish-check`, `jig-check` (including `-DJIG_WRAP`),
`map-boat-check`, `verify-autoplay`, `hunt-core-checks`, `bounty-rng-check`.

## Gates

- `make -s -C emu clean; make -s -C emu sim; make -s -C emu smoke`:
  `1525 ink pixels`, `smoke.pbm 1034 bytes`.
- `make -s -C emu barcheck`: `bar_check OK: 14 states, rows 7..63 clear, ...`.
- `.venv/bin/ufbt -c` then `.venv/bin/ufbt`: clean build **18 CC == 18 .c**;
  `dist/pocket_angler.fap`, `APPCHK Target: 7, API: 88.2`.
- `sh tools/device-furi-sim.sh`: CAUGHT, exit 0. `sh tools/device-furi-fw.sh`:
  CAUGHT, `vp_lockup_warnings=0`.
- Per-file `clang -std=c11 -Wall -Wextra -Werror -fsyntax-only` on every
  `src/game/*.c`, `src/render/*.c` and `src/main.c` (device mock include):
  clean.
- ASan+UBSan: `loot-logic-check` and `perf-game-trace trace 400`: clean.
- `node --check emu/dev.mjs`: OK.
- `tools/bounty-rng-ref.txt` re-recorded; `sh tools/bounty-rng-check.sh`
  passes (`combined=58a5f1ba9d1725ae rng_calls=3588`).

## Risks / notes for the integrator

- **RNG shift on landing.** `loot_roll_catch` consumes one `rng_next` draw per
  landed fish, so `tools/bounty-rng-ref.txt` shifted and was re-recorded.
  (The base tree `d159f58` already differed from the old ref because
  loot-core changed the `GameState` byte layout; both facts are in the new
  hashes.)
- **Worm timer model.** The old flat `-150 ms` bait rule was replaced by the
  `settle_pct` multiplier; default states with zero bait charges are unchanged,
  while a charged stack now scales the whole timer (85% worm, 65% maggot,
  110% cheese). `jig-check`/`map-boat-check` still pass.
- **SPOON luck semantics.** `luck >= 2` (e.g. SPOON + charged WORM) unlocks
  GOLDEN CARP without a perfect cast and gives a second species roll; this is
  the old bait +1 luck path ported to the population roll. With no bait or
  trinket, the perfect-cast gate and RNG stream are unchanged.
- **Snag result_drop shape for crates.** As specified by the foundation,
  `state->result_drop` holds the crate's bonus item while `result_coins` holds
  the primary snag coins. The UI must render both (or the bonus) on
  `ResultLoot`.
- **UI work remains (2-U).** This branch only adds `ResultLoot`; `src/render/`
  has not been taught the new result kind / drop line / seabed snag drawing /
  gear screen. The renderer's sprite class still calls the base
  `game_fish_is_large()` (documented above).
- **Snag choices made:** Down tick starts idle (no auto-reel); OK early reel
  starts held; snag coins are added to `trip_coins`/`trip_score`; rowing remains
  possible during the haul (existing retrieve boat physics).
