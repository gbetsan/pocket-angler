# Loot redesign - logic side (random seabed, crates, trinket rarity cards)

Branch `agent/loot2-logic`, worktree `/home/hermes/worktrees/pa-loot2-logic`,
base `dev` @ `a3f44f8`. This branch owns `src/game/**` and the loot fixtures;
the UI agent runs in parallel on `src/render/**` (trinket rarity card, random
snag drawing, catch-card `FOUND:` suppression) and should merge on top.

## 1. New rules / numbers

### Per-save randomized seabed

- `SaveData.loot_seed` (`uint16_t`, nonzero) is serialized at file bytes
  **70..71** (little-endian); bytes 72..77 remain reserved 0. `SAVE_VERSION`
  stays 3 and `SAVE_BYTES` stays 80 (no format bump).
- Fresh save: `game_init` sets `loot_seed = (uint16_t)((seed >> 8) ^ 0x5A5A)`,
  forced nonzero (`0x5A5B` if it lands on 0).
- v2/v1 migration (no loot block): `save_parse` derives a deterministic nonzero
  seed from `coins / total_casts / total_catches / seen_mask` via
  `save_loot_seed_derive()` and sets the RAM-only flag
  `SaveData.loot_seed_derived = 1`. `game_update` / `game_on_input` (via
  `loot_seed_sync`) promote the flag to `save_dirty` on first use, so it
  persists.
- Old v3 save (bytes 70..71 == 0): `save_parse` leaves it 0 (so a zero seed
  still byte-round-trips); the same lazy `loot_seed_sync` derives the seed on
  the first update/input and sets `save_dirty`. Deterministic from the same
  counters.
- No rng stream is consumed by placement: everything is a pure hash of
  `(save.loot_seed, snags_mask)`.

Placement API (pure, in `loot.h` / `loot.c`):

- `bool loot_snag_present(const GameState*, uint8_t id)` - false if the id is
  out of range or its `snags_mask` bit is set (hauled = gone forever).
  Otherwise a per-type presence roll hashed from `loot_seed`:
  CRATE ~50%, BOOT ~85%, CAN ~80%, BOTTLE ~65%. If none of BOOT/CAN/BOTTLE
  rolls present, **BOOT is forced present**, so every save has at least one
  non-crate snag (effective BOOT presence ~86%).
- `int16_t loot_snag_x(const GameState*, uint8_t id)` - world x centre hashed
  from `loot_seed` inside the per-type slot: BOOT 56..120, CAN 130..200,
  BOTTLE 210..270, CRATE 280..340 (crate is furthest out). Positions are
  disjoint per type; hit windows (`±6` px) can touch only at the 10 px slot
  gaps if both types land on their extreme edges.
- `uint8_t loot_snag_count(const GameState*)` - present (unhauled) snag count.
- `bool loot_snag_at(const GameState*, int32_t world_x, int32_t lure_y,
  SnagId* out)` - iterates ONLY present snags; hit when
  `|world_x - loot_snag_x(id)| <= SNAG_HIT_HALF_W (6)` and
  `SNAG_MIN_LURE_Y (47) <= lure_y <= LURE_Y_MAX (51)`.
- `bool loot_snag_apply(GameState*, SnagId id, LootDrop* out)` - refuses any
  id whose `snags_mask` bit is already set (returns false, out
  `{LootNone,0,0}`, pays nothing, does not dirty). Otherwise pays coins into
  `save.coins`, sets the mask bit + `save_dirty`, fills `out` with
  `{LootSnag, id, coins}`. A crate also rolls its bonus item.
- `SNAG_SPOTS` is kept only as a **deprecated legacy export** (now the slot
  bounds, not fixed spots) so old `src/render/**` code compiles on this branch
  before the UI merge. Logic never uses it; UI should switch to
  `loot_snag_present` + `loot_snag_x`.

Crate bonus table (`loot.h`): `CRATE_TRINKET_PCT 60`, `CRATE_LURE_PCT 5`,
`CRATE_BAIT_PCT 20` (remainder 15% = no bonus). Crates are now the trinket
source; fish landing trinket rates are unchanged (3% / 12% big).

### Trinket rarity

`TrinketInfo` gains `Rarity rarity`. Table (`TRINKETS[8]`):

| id | name | rarity |
|---|---|---|
| COMPASS, SPOON, ANCHOR, FLOAT, PENNY, TOOTH | utility | `RarityRare` |
| FEATHER | Lucky Feather | `RarityLegendary` |
| BLOOD HOOK | cursed | `RarityLegendary` |

Accessor: `const TrinketInfo* game_trinket_info(uint8_t id)` (NULL if invalid);
`TRINKETS[id].rarity` and `game_rarity_name()` give the label (RARE /
LEGENDARY). Trinkets never roll Common/Uncommon.

### ResultTrinket flow

`ResultKind` gains `ResultTrinket` as the **last** value (U codes against it).
New GameState fields, in a delimited block right after `uint16_t loot_anim_ms;`:

```c
// >>> loot-redesign block (agent/loot2-logic; merge, do not reorder) ------
uint8_t result_trinket;   // TrinketId shown on the ResultTrinket card
bool result_trinket_new;  // true when the drop was added to trinkets_mask
// <<< loot-redesign block
```

`drop_trinket()` sets `state->result_trinket_new = true` whenever it grants a
trinket (duplicates are never rolled, so every grant is new). `loot_roll_catch`
and `loot_snag_apply` reset that flag before their roll; rng call order is
unchanged.

Flow A - fish catch whose landing roll yields a trinket:

```
fight land -> result_kind = ResultCaught, result_drop = {LootTrinket,id,0},
              result_trinket_new = true   (catch card shows; no FOUND line for trinkets)
  OK -> result_continue: result_kind = ResultCaught && result_drop.kind == LootTrinket
        => result_kind = ResultTrinket, result_trinket = drop.id,
           result_trinket_new (recorded), result_age_ms = 0
           screen stays ScreenResult, cast NOT advanced
  OK -> result_continue: result_kind == ResultTrinket -> advance_after_cast()
```

`result_kind` no longer being `ResultCaught` is the guard that prevents the
rarity card repeating for the same catch. Fish lure/bait drops keep the old
`ResultCaught` FOUND line + single OK advance.

Flow B - crate yielding a trinket:

```
haul reaches rod tip -> snag_resolve:
  loot_snag_apply pays crate coins into save.coins, sets snags_mask + dirty,
      sets result_drop = {LootTrinket,id,0}, result_trinket_new = true
  trip_coins += coins; trip_score += coins
  result_kind = ResultTrinket; result_trinket = drop.id;
  result_trinket_new (flag); result_drop = {LootTrinket,id,1};
  result_coins = crate coins (bookkeeping); result_fish = SnagCrate;
  screen = ScreenResult
  OK -> result_kind == ResultTrinket -> advance_after_cast()
```

A crate with no bonus / lure / bait keeps `ResultLoot` (coins card / FOUND
line) unchanged. There is never a coins line on a trinket card; crate coins
are still credited to `save.coins`, `trip_coins` and `trip_score` (chosen so
trip accounting stays consistent with the old crate payout). Fish catch coins
stay in `result_coins` for the catch card and trip totals.

Clearing: snap/slack (`lose_fish`), a new cast (`cast_lock`, `enter_cast`) and
`snag_resolve` reset `result_drop` and both `result_trinket*` fields. Back on
ScreenResult is inert for every result card (same as ResultCaught/Snap/Slack/
Loot); pause is only reachable on play screens, not on result.

## 2. Proofs / measured stats (host)

`tools/loot-check` (1000 seeds for layout, 2000 for crate bonus):

```
snag layout over 1000 seeds: boot=853 can=797 bottle=643 crate=502 all4=221
snag slots: boot=56..120 can=130..200 bottle=210..270 crate=280..340 (hit +-6, deep y>=47)
crate bonus over 2000 seeds: trinket=1185 lure=95 bait=394 none=326 extras=1674
trinket rarity: 6 Rare + FEATHER/BLOOD HOOK Legendary
```

- Crate presence 502/1000 = 50.2%; BOOT 85.3% (85% roll + forced cases),
  CAN 79.7%, BOTTLE 64.3%; every seed has >= 1 non-crate snag (1000/1000).
- Crate bonus: trinket 1185/2000 = 59.3%, lure 95 = 4.8%, bait 394 = 19.7%,
  none 326 = 16.3% (roll is `rng % 100` bins 0..59 / 60..64 / 65..84 / 85..99;
  trinket failures only happen if all 8 trinkets are owned).
- Same seed -> same presence set + positions; positions vary across seeds;
  `loot_snag_at` / `loot_snag_present` never mutate state or rng.
- Hauling a present snag sets the mask bit, `loot_snag_present` becomes false,
  `loot_snag_count` drops, `loot_snag_at` misses at its x / window edge, and a
  second `loot_snag_apply` of ANY type returns false and pays nothing.
- v3 round-trip preserves `loot_seed` (bytes 70..71), reserved bytes 72..77 are
  0; v2 68-byte migration derives a deterministic nonzero seed + derived flag;
  old-v3 zero seed round-trips and derives deterministically on first update
  with `save_dirty` set.
- Trinket rarity table + accessor asserted for all 8 ids.

`tools/loot-logic-check` (real input paths):

```
F snag boot: random x=68, no hop, haul -> ResultLoot, mask set, cast spent 6->5, gone forever
F snag misses: shallow y=30 and off-window x stay jig/reel, no hook
F snag OK-reel: can at x=163 hooked, release stops, coins=4, mask set
F second tug: snag_used=1 makes both tugs normal (no hook/pay)
F crate trinket (seed 28678, tries 7): x=315 coins=27 trinket=0 NEW, OK -> next cast
F snag bottle: x=210 first pays 12, disappears forever (no refill)
F trinket catch (seed 83): ResultCaught -> OK -> ResultTrinket id=0 NEW, cast kept; OK -> next cast
loot_logic_check OK: trinkets, lures/baits, jig pulse, landing drops, snags
```

- Crate trinket: ResultTrinket directly, `result_drop={LootTrinket,id,1}`,
  `result_trinket_new`, crate coins in `result_coins`/save/trip, cast spent
  once, OK -> next cast with fields cleared.
- Fish trinket catch: ResultCaught first (`result_trinket == 0`,
  `result_trinket_new == true`, cast kept); first OK -> ResultTrinket with id +
  NEW, `result_age_ms == 0`, cast still unadvanced; Back inert; second OK ->
  next cast, fields cleared, cast spent once.

`tools/loot-e2e-check` (real player loop): Part A picks a game seed whose
layout has BOOT present at x=78, rows/casts onto it, hauls it, asserts
disappearance and ResultLoot -> next cast; v3 save keeps `loot_seed`; v2
migration derives a nonzero seed + flag; old-v3 zero seed derives lazily
with `save_dirty`; Part B handles a real trinket landing drop by pressing OK
through `ResultCaught -> ResultTrinket -> next cast`. `sizeof(SaveData)=72`,
`sizeof(GameState)=788`, file still 80 B / v3.

`tools/loot-ui-render`: minimal fixture updates only - the wait/snag frame
queries `loot_snag_present`/`loot_snag_x` for a seed with BOOT present and
bottoms the lure at its random x; adds a `result_trinket` frame. All frames
dump; ink printouts changed because old render code still draws legacy
`SNAG_SPOTS` slot centres until the UI branch merges.

`tools/bounty-rng-ref.txt`: **re-recorded** (`combined=b6742ee0cccc90b4
rng_calls=3578`, was `641b1d77c7e94e59 / 3588`). Two reasons: the GameState
hash covers the new `loot_seed` / `result_trinket*` fields, and the scripted
controller now waits one extra 360 ms ResultTrinket card on fish trinket drops
so cast timing (and rng calls) shifts slightly. No rng call order changed in
loot rolls. `tools/bounty-check.c` got a 7-line driver adaptation for the
two-OK trinket card (outside the nominal fixture allow-list, required for the
bounty-check gate; no logic assertions changed).

## 3. API contract for UI (`src/render/**`)

- Placement: call `bool loot_snag_present(state, id)` then
  `int16_t loot_snag_x(state, id)`. Do not use `SNAG_SPOTS` (deprecated legacy
  slot table only). Draw the object centred at world x = `loot_snag_x`, anchored
  on the seabed, only when `loot_snag_present` is true and not being hauled
  (`snag_hooked != id+1`). Sparkle in wait uses `loot_snag_at()` unchanged.
- Trinkets: `TRINKETS[id].rarity` (`RarityRare` / `RarityLegendary`); labels via
  `game_rarity_name(rarity)`; optional `game_trinket_info(id)`.
- Result cards: branch on `state->result_kind`:
  - `ResultCaught`: existing catch card; suppress the `FOUND: <trinket>` line
    when `result_drop.kind == LootTrinket` (that drop gets its own card next).
  - `ResultTrinket`: draw the trinket rarity card from
    `result_trinket` (name/desc/rarity) and `result_trinket_new` (NEW! chip);
    do NOT draw coins / FOUND. Crate trinket may carry `result_coins` for
    bookkeeping only; `result_drop` is `{LootTrinket, result_trinket, 1}`.
  - `ResultLoot` unchanged (coins card / non-trinket crate bonus line,
    `result_fish` = snag id).
  - `ResultSnap` / `ResultSlack` unchanged.
- Result screen input remains OK-only (350 ms lockout); the logic advances
  ResultCaught->ResultTrinket and ResultTrinket->next cast; UI needs no new
  key handling.
- SaveData is now 72 B in RAM (`loot_seed`, RAM-only `loot_seed_derived`);
  file layout/80 B/v3 unchanged; `loot_seed` serialized at 70..71.

## 4. Gates run on this branch

```
make -s -C emu clean && make -s -C emu sim && make -s -C emu smoke
  sim: game_init seed=1
  sim: headless ok - 60 frames @ 16 ms dt, seed 1, 1525 ink pixels
  smoke OK: 60 headless frames rendered; build/smoke.pbm 1034 bytes
make -s -C emu barcheck              bar_check OK: 14 states, rows 7..63 clear, ...
/home/hermes/pocket-angler/.venv/bin/ufbt
  dist/pocket_angler.fap  APPCHK Target: 7, API: 88.2
  .vscode/compile_commands.json: 18 "file" entries == find src -name '*.c' = 18
sh tools/device-furi-sim.sh          CAUGHT, queue dropped=0, exit=0
sh tools/device-furi-fw.sh           CAUGHT, gui_q_overflows=0 ..., exit=0
loot-check / loot-logic-check / loot-e2e-check / loot-ui-render   all OK
fight-feel-check                     rc=0 (sections a-f)
bounty-check                         OK (36 trips, save 80 B)
bounty-rng-check.sh                  OK (re-recorded reference)
bigfish-check                        round-trip OK, 96/96 big fish landed
jig-check (-DJIG_WRAP)               all checks passed
map-boat-check                       OK
boat-turn-check                      OK
verify-autoplay                      nseeds=200 ... landed_without_fish=0
hunt-core-checks                     bob 199/199, trip end dirty, telegraph 80
clang -std=c11 -Wall -Wextra -Werror -fsyntax-only   every src/game/*.c, src/render/*.c, main.c (device-mock)  clean
ASan+UBSan: emu sim --headless 60 --seed 1 (1525 ink, rc=0); loot-logic-check OK
node --check emu/dev.mjs             OK
```

## 5. Risks / notes

- `SNAG_SPOTS` temporarily remains exported as legacy slot bounds so the
  pre-merge renderer compiles. If the UI branch replaces `scene.c`/`play.c`
  usage, the table can be deleted in a follow-up (or kept for save/boot
  compatibility; logic never reads it).
- Presence/position hashes are pure 32-bit integer mixes; stats above are from
  the hash over seed = 1..1000 (game_init maps seeds to `(seed>>8)^0x5A5A`, so
  those seeds sample 1000 distinct-ish loot seeds via the low 8 bits; the
  fallback rule keeps BOOT >= 85%).
- Hit windows (`±6`) can overlap by up to 2 px only when adjacent types land on
  their exact slot edges; `loot_snag_at` returns the first id in enum order
  (BOOT < CAN < BOTTLE < CRATE). Slots themselves never overlap; landmarks may
  visually overlap a random snag (the old fixed spots avoided landmark ranges;
  the new slots are owner-specified to span them).
- Old-v3 zero seeds stay 0 until the first `game_update`/`game_on_input`; a
  save written by `main.c` before any tick (not possible in the main loop)
  would not yet carry the derived seed.
- Crate trinket `result_drop.amount` is explicitly `1` per the contract even
  though fish trinket drops use amount 0; UI must key on `kind`/`id`, not
  `amount`.
- `sizeof(GameState)` grew (772 -> 788) and `SaveData` 68 -> 72 RAM bytes; file
  format untouched. `tools/bounty-rng-ref.txt` had to be re-recorded (hash +
  ResultTrinket card timing), so future base-vs-head hash comparisons on this
  trace no longer match pre-redesign commits.
- All proof is host-side (emu shim / device mock); no physical Flipper run in
  this worktree.