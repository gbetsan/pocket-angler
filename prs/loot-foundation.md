# Loot / trinkets / equipment foundation (step 1)

Branch `agent/loot-core`, based on `dev` @ `5328d60`.

This is the **data layer only**: save v3, the pure `loot` module (tables,
enums, modifier getters, deterministic drop rolls), and the public contract the
logic (L) and UI (U) agents code against. No gameplay formula calls the
modifiers yet and no screen draws the new tables yet.

## Files

| File | Change |
|---|---|
| `src/game/game.h` | save v3 constants, loot enums, `LootDrop`, `SaveData` v3 fields, `GameState` loot block, `#include "loot.h"` at the end |
| `src/game/save.c` | v3 80-byte layout, v2/v1 migration, CRC/version selection, sanitizing |
| `src/game/loot.h` | new: info structs, table externs, drop constants, accessors, modifier + roll API |
| `src/game/loot.c` | new: `TRINKETS`/`LURES`/`BAITS`/`SNAGS`/`SNAG_SPOTS`, modifier getters, drop rolls, snag query/apply |
| `src/game/game.c`, `fish.c`, `fight.c` | `bait_charges` -> `bait_count[BaitWorm]` (behaviour identical) |
| `src/render/menus.c`, `shop.c`, `scene.c` | one-line `bait_charges` -> `bait_count[BaitWorm]` each (U: these are the only render edits; revert to an accessor in U's own patch if preferred) |
| `src/main.c` | `read_save_file` accepts a short read `>= SAVE_MIN_BYTES` so old 68-byte files still load on device (was `read == SAVE_BYTES`) |
| `emu/bar_check.c` | test-only `bait_charges` -> `bait_count[BaitWorm]` |
| `tools/loot-check.c` | new host harness |
| `tools/bounty-check.c`, `bigfish-check.c` | updated 68->80 / v2->v3 expectations + new golden hash |
| `tools/jig-check.c`, `jig-equivalence.c` | `bait_charges` -> `bait_count[BaitWorm]` |
| `README.md` | save-size note and layout line |

`src/game/data.c` needs no changes (the loot tables live in `loot.c`).

## A) Save v3

`SAVE_VERSION 3u`, `SAVE_BYTES 80u`, `SAVE_MIN_BYTES 68u`.

```
 0..3   "PANG"
 4      version (3)
 5      flags (0)
 6..7   generation (u16)
 8      sound_on
 9      rod_level
10      line_level
11      bait_count[BaitWorm]      legacy mirror of the old bait_charges byte
12..15  coins
16..19  best_trip
20..21  best_cm
22..25  total_casts
26..29  total_catches
30..33  seen_mask
34..45  species_best_cm[6]        (u16 each, same as v2)
46..57  species_caught[6]         (u16 each, same as v2)
58..61  bait_count[0..3]          v3, per BaitId, 0..BAIT_MAX
62      lures_mask                v3, bit per LureId owned
63      lure_selected             v3, LureId
64..65  trinkets_mask             v3, u16 bit per TrinketId found/owned
66      trinket_equipped          v3, TrinketId or NO_TRINKET (0xFF)
67      snags_mask                v3, bit per SnagId found
68      trophies_mask             v3, bit per species with a mounted big fish
69      bait_selected             v3, BaitId
70..77  reserved (0)
78..79  CRC16-CCITT over bytes 0..77
```

`SaveData` appended fields (in this order after `species_caught`):
`bait_selected`, `lures_mask`, `lure_selected`, `trinkets_mask`
(`uint16_t`), `trinket_equipped`, `snags_mask`, `trophies_mask`; and
`bait_count[BaitCount]` replaces the old `bait_charges` byte. `sizeof(SaveData)`
is 68 in RAM; the serialized file is 80 bytes.

Fresh defaults (`save_defaults`): `sound_on=1`, `rod_level=line_level=1`,
`bait_count[] = 0`, `bait_selected = BaitWorm`,
`lures_mask = 1 << LureFloat`, `lure_selected = LureFloat`,
`trinkets_mask = 0`, `trinket_equipped = NO_TRINKET`, `snags_mask = 0`,
`trophies_mask = 0`.

`save_parse` accepts both layouts:

- **v1/v2 (68 bytes)** — CRC checked over bytes 0..65 at offset 66. Existing
  fields are read as before; new fields get the fresh defaults, except
  `bait_count[BaitWorm] = clamp(old byte 11, 0, BAIT_MAX)`.
  `lure_selected = LureFloat`, `lures_mask = 1 << LureFloat`,
  `bait_selected = BaitWorm`, `trinket_equipped = NO_TRINKET`. It also works
  when the caller passes an 80-byte buffer with a valid v2 prefix.
- **v3 (80 bytes)** — CRC checked over bytes 0..77 at offset 78. All fields read
  back. `byte 11` is ignored on v3 reads (58 is authoritative).
- Unknown/newer versions, wrong magic, bad CRC, and files shorter than the
  version's CRC are rejected. `len < 68` is always rejected.

Sanitizing on parse (so junk can never index a table): lure/snag/trophy/trinket
masks are masked to their bit widths; `LureFloat` is always added to
`lures_mask`; an out-of-range or unowned `lure_selected` falls back to
`LureFloat`; an out-of-range or unowned `trinket_equipped` becomes
`NO_TRINKET`; an out-of-range `bait_selected` becomes `BaitWorm`; each
`bait_count` clamps to `0..BAIT_MAX`.

`save_serialize` always writes the v3 80-byte layout and returns 80.

**Important for U/L: `SaveData.bait_charges` no longer exists.** Use
`state->save.bait_count[BaitWorm]` (or `game_bait_charges(state, BaitWorm)`)
for the classic worm stack. The existing shop/bar/wait logic continues to read
and decrement the worm stack only.

## B) Loot module (`game.h` + `loot.h` + `loot.c`)

`game.h` defines the enums and `LootDrop`; it includes `loot.h` at the very
end, so every `#include "game.h"` also exposes the tables and API.

### Enums (in `game.h`)

```c
TrinketId: TrinketCompass=0, TrinketSpoon, TrinketAnchor, TrinketFeather,
           TrinketFloat, TrinketPenny, TrinketBloodHook, TrinketTooth,
           TrinketCount=8
#define NO_TRINKET 0xFFu

LureId: LureFloat=0, LureSpoon, LureJig, LureCount=3
BaitId: BaitWorm=0, BaitMaggot, BaitMinnow, BaitCheese, BaitCount=4
#define BAIT_COUNT BaitCount
SnagId: SnagBoot=0, SnagCan, SnagBottle, SnagCrate, SnagCount=4

LootKind: LootNone=0, LootTrinket, LootLure, LootBait, LootSnag

typedef struct { uint8_t kind; uint8_t id; uint8_t amount; } LootDrop;
// kind is a LootKind in a byte; id is the item id; amount = coins for
// LootSnag, bait charges for LootBait, 0 for trinket/lure/none.
```

### Tables (defined in `loot.c`, `extern const` in `loot.h`)

Species order everywhere: `MINNOW, PERCH, BREAM, PIKE, CATFISH, GOLDEN CARP`.

```c
typedef struct { const char* name; const char* desc; } TrinketInfo;
extern const TrinketInfo TRINKETS[TrinketCount];
```
| id | name | desc |
|---|---|---|
| Compass | `COMPASS` | `PERFECT +20%` |
| Spoon | `SPOON` | `LUCK +1` |
| Anchor | `ANCHOR` | `SNAP +40` |
| Feather | `FEATHER` | `BIG CUT -6` |
| Float | `FLOAT` | `STRIKE +150MS` |
| Penny | `PENNY` | `COINS +10%` |
| BloodHook | `BLOOD HOOK` | `CURSED: FASTER, SNAP -60` |
| Tooth | `TOOTH` | `BOUNTY +25%` |

```c
typedef struct {
    const char* name; const char* desc;
    int16_t species_pct[SPECIES_COUNT];
    int16_t settle_pct;
    int16_t jig_pulse_pct;
} LureInfo;
extern const LureInfo LURES[LureCount];
```
| id | name | desc | MINNOW | PERCH | BREAM | PIKE | CATFISH | CARP | settle | jig |
|---|---|---|---|---|---|---|---|---|---|---|
| Float | `FLOAT` | `NEUTRAL` | 100 | 100 | 100 | 100 | 100 | 100 | 100 | 100 |
| Spoon | `SPOON` | `PIKE / CATFISH` | 80 | 90 | 100 | 250 | 150 | 120 | 90 | 100 |
| Jig | `JIG` | `BOTTOM / JIG +50%` | 50 | 80 | 130 | 90 | 200 | 200 | 110 | 150 |

```c
typedef struct {
    const char* name; const char* desc;
    int16_t settle_pct;
    int16_t species_pct[SPECIES_COUNT];
    int16_t luck_add;
} BaitInfo;
extern const BaitInfo BAITS[BaitCount];
```
| id | name | desc | settle | species pct | luck_add |
|---|---|---|---|---|---|
| Worm | `WORM` | `ALL ROUND` | 85 | all 100 | 1 |
| Maggot | `MAGGOT` | `FAST BITES` | 65 | all 100 | 0 |
| Minnow | `MINNOW` | `PIKE & CATFISH` | 100 | PIKE 180, CATFISH 150, others 100 | 0 |
| Cheese | `CHEESE` | `GOLDEN CARP` | 110 | GOLDEN CARP 300, others 100 | 0 |

```c
typedef struct { const char* name; const char* desc; uint8_t coins_min; uint8_t coins_max; } SnagInfo;
extern const SnagInfo SNAGS[SnagCount];
```
| id | name | desc | coins |
|---|---|---|---|
| Boot | `OLD BOOT` | `SEABED JUNK` | 0..1 |
| Can | `TIN CAN` | `COINS ON THE SEABED` | 2..6 |
| Bottle | `RIVER BOTTLE` | `MESSAGE INSIDE` | 8..12 (once per save) |
| Crate | `SUNKEN CRATE` | `TREASURE ON THE SEABED` | 18..35 + bonus roll |

Snags are **not bites** and have no per-cast random chance. Each one lives at
a fixed seafloor spot (`SnagSpot { int16_t x0, x1; uint8_t id; }`,
`SNAG_SPOTS[SnagCount]`, world px, inclusive): `OLD BOOT 70..96`,
`TIN CAN 172..186`, `RIVER BOTTLE 244..258`, `SUNKEN CRATE 322..338` (all
clear of the landmark x-ranges). The lure must also be deep to reach the
seabed: `SNAG_MIN_LURE_Y 47` (lure_y 47..`LURE_Y_MAX` 51). The logic agent
hooks a snag when the player tugs a bottomed lure while `loot_snag_at` says
they are over a spot; the renderer draws the objects at these coordinates.

Drop constants (in `loot.h`):

```c
TRINKET_DROP_PCT 3        // normal landing, trinket bucket
TRINKET_DROP_BIG_PCT 12   // big fish landing
LURE_DROP_PCT 1           // unowned lures only
BAIT_DROP_PCT 6           // 1..3 charges, capped at BAIT_MAX (5)
BAIT_DROP_MIN 1, BAIT_DROP_MAX 3
SNAG_MIN_LURE_Y 47        // "on the bottom" for snags (47..LURE_Y_MAX 51)
CRATE_TRINKET_PCT 15, CRATE_LURE_PCT 5, CRATE_BAIT_PCT 40
```

Semantics documented for the logic agent: `settle_pct` multiplies the
interest / settle timers (100 = neutral); `species_pct` multiplies species
weights (100 = neutral; landmark bias in `fish.c` stays separate);
`luck_add`/`game_mod_luck` feeds the rarity luck path; `jig_pulse_pct`
multiplies the jig pulse strength.

### `GameState` block (one delimited block at the very end, after `pending_sfx`)

```c
    // --- LOOT / SNAG (src/game/loot.c; per-cast result drop) ------------------
    LootDrop result_drop; // card drop, LootNone when nothing
    uint8_t snag_hooked;  // 0 = none; else SnagId + 1 while hauling a snag
    uint16_t loot_anim_ms; // result-card drop-line countdown
    // -------------------------------------------------------------------------
```
`GameState` grows by 24 bytes (`sizeof` 736 -> 760: +16 in `SaveData`, +8 for
the loot block). `sizeof(SaveData)` is 68 in RAM.

### Accessors

```c
uint8_t game_trinket_equipped(const GameState*); // TrinketId or NO_TRINKET
bool    game_has_trinket(const GameState*, uint8_t id);
uint8_t game_lure_selected(const GameState*);    // LureId (FLOAT fallback)
bool    game_has_lure(const GameState*, uint8_t id);
uint8_t game_bait_selected(const GameState*);    // BaitId (WORM fallback)
uint8_t game_bait_charges(const GameState*, uint8_t id); // 0..BAIT_MAX
```
Invalid/unowned ids never index a table: `game_trinket_equipped` only returns
an equipped trinket whose mask bit is set; `game_lure_selected` only returns an
owned lure, else `LureFloat`; `game_bait_selected` falls back to `BaitWorm`;
`game_bait_charges` returns 0 for an invalid id.

### Modifier getters (all pure, integer; trinket + selected lure + selected bait)

| Function | Neutral | Effect |
|---|---|---|
| `int16_t game_mod_perfect_window_pct(state)` | 100 | 120 with `TrinketCompass` |
| `int16_t game_mod_snap_bonus(state)` | 0 | +40 `Anchor`, -60 `BloodHook` |
| `int16_t game_mod_strike_window_ms_add(state)` | 0 | +150 ms `TrinketFloat` |
| `int16_t game_mod_big_cut_delta(state)` | 0 | -6 points `TrinketFeather` |
| `int16_t game_mod_coin_pct(state)` | 100 | 110 `TrinketPenny` |
| `int16_t game_mod_bounty_pct(state)` | 100 | 125 `TrinketTooth` |
| `int16_t game_mod_luck(state)` | (worm = 1) | `TrinketSpoon` +1, plus selected bait `luck_add` |
| `int16_t game_mod_settle_pct(state)` | (default 85) | `LURES[sel].settle_pct * BAITS[sel].settle_pct / 100`, then `* 75 / 100` with `BloodHook` |
| `int16_t game_mod_species_weight_pct(state, uint8_t species)` | 100 | `LURES[sel].species_pct[sp] * BAITS[sel].species_pct[sp] / 100`; invalid species -> 100 |
| `int16_t game_mod_jig_pulse_pct(state)` | 100 | selected lure `jig_pulse_pct` (Blood Hook leaves it neutral) |

Integer division truncates toward zero. Bait terms are applied unconditionally
from the selected bait; if L wants the old "bait only while charges remain"
behaviour, gate the bait contribution on
`game_bait_charges(state, game_bait_selected(state)) > 0` (or simply call the
getters only when the bait stack is non-empty). The default fresh save is
`BaitWorm` = 85% settle and +1 luck, matching the old bait mechanics when a
worm is in the stack.

### Roll functions

```c
bool loot_roll_catch(GameState* state, uint8_t species, uint16_t cm,
                     bool big, LootDrop* out);
```
- One d100 draw from `rng_next(state)`. `trinket_pct = big ? 12 : 3`,
  then `+1` lure bucket, then `+6` bait bucket.
- Trinket: picks uniformly from **unowned** trinkets, sets the
  `trinkets_mask` bit, `save_dirty = true`, `out = {LootTrinket, id, 0}`.
  All trinkets owned -> the roll is lost (duplicates are suppressed).
- Lure: picks uniformly from **unowned** lures (`lures_mask`), marks it
  owned, `save_dirty = true`, `out = {LootLure, id, 0}`. All owned -> lost.
- Bait: picks a random bait and 1..3 charges, adds them to `bait_count[id]`
  capped at `BAIT_MAX`, `save_dirty = true`, `out = {LootBait, id, added}`.
  A full stack loses the drop (returns false).
- `out` is always initialized to `{LootNone,0,0}` on a miss. `species`/`cm`
  are reserved/unused today. Does **not** touch `state->result_drop`; L should
  copy `out` there on a hit.

```c
bool loot_snag_at(const GameState* state, int32_t world_x, int32_t lure_y, SnagId* out);
```
- Pure geometric query (no rng draw, mutates nothing): true when the lure's
  whole-px world position (`game_lure_x` / `game_lure_y` or the same values
  `cast.c` uses) is inside a `SNAG_SPOTS` `[x0, x1]` and `lure_y` is in
  `[SNAG_MIN_LURE_Y, LURE_Y_MAX]` (47..51). `out` receives the spot's id.
- Spots are refillable across casts/trips and are never hidden by the
  collection; the caller enforces "at most once per cast" (e.g. one hook per
  cast, tracked via `snag_hooked`).
- L's tug rule is its own: when the lure is bottomed over a spot and the
  player tugs (Down-tap jig at the bottom, or starting to reel), hook it and
  haul it up through the normal retrieve/rope physics. There is no bite, no
  fight, no burst.

```c
bool loot_snag_apply(GameState* state, SnagId id, LootDrop* out);
```
- Pays `coins` (one rng draw, inclusive `[coins_min, coins_max]`) into
  `state->save.coins`, ORs the snag mask bit, sets `save_dirty = true`.
- Always fills `out = {LootSnag, id, coins}` for the result card and sets
  `state->result_drop` to that primary snag drop.
- `SnagCrate` also rolls its bonus table (`CRATE_*_PCT` values, same item
  rules as `loot_roll_catch`): on a hit the bonus is granted to the save and
  `state->result_drop` is replaced by the bonus item, and the function returns
  true. `out` still holds the snag result. Returns false otherwise. An
  out-of-range id writes `{LootNone,0,0}` and pays nothing.
- `SnagBottle` is one per save: once its `snags_mask` bit is set, calling
  `loot_snag_apply(..., SnagBottle, ...)` again returns false with
  `out = {LootNone,0,0}`, pays nothing and leaves `save_dirty` alone. Other
  spots are refillable.
- Snag payout currently goes to `save.coins` only; L decides whether to also
  add it to `trip_coins` / `trip_score`.

Determinism: same `state->rng` + same calls => same results; the functions
consume `rng_next` only for actual rolls. No global state.

## Verification

- `make -s -C emu clean; make -s -C emu sim; make -s -C emu smoke`:
  `1525 ink pixels`, `smoke.pbm 1034 bytes` (identical).
- `make -s -C emu barcheck`: `bar_check OK: 14 states, rows 7..63 clear, ...`.
- `.venv/bin/ufbt`: clean build 18 CC == 18 source files; `dist/pocket_angler.fap`,
  `APPCHK ... Target: 7, API: 88.2`.
- `sh tools/device-furi-sim.sh`: CAUGHT (current catch/queue exit 0).
- `sh tools/device-furi-fw.sh`: CAUGHT, `vp_lockup_warnings=0`.
- `tools/loot-check.c`: all checks pass; prints `SAVE_BYTES=80` and the
  `snag spots` line.
- `tools/bounty-check.c`, `bigfish-check.c`, `jig-check.c`, `map-boat-check.c`,
  `verify-autoplay.c`, `hunt-core-checks.c`: still build and pass.
- Per-file `clang -std=c11 -Wall -Wextra -Werror -fsyntax-only`: all src pass.
- ASan+UBSan `perf-game-trace` trace 400 and the loot harness pass.
- `node --check emu/dev.mjs`: OK.

## Notes for the logic agent (L)

- `bait_charges` is gone; the classic worm stack is
  `save.bait_count[BaitWorm]` (old decrement sites updated in
  `game.c`/`fish.c`/`fight.c` without behaviour change).
- Hook `loot_roll_catch` on landing (after the result fields are final, pass
  `state->result_fish`, `result_cm`, `result_big`), store a hit in
  `state->result_drop`; the result card reads it.
- Snags have no bite path. On a tug while the lure is bottomed, call
  `loot_snag_at(state, game_lure_x(state), game_lure_y(state), &id)`; if true
  set `snag_hooked = (uint8_t)(id + 1)` and haul it up via the normal retrieve
  physics. When the haul resolves call
  `loot_snag_apply(state, (SnagId)(snag_hooked - 1), &drop)` and clear
  `snag_hooked = 0`. Enforce at most one hook per cast in your code (the
  data layer is stateless about the current cast).
- Apply the modifier getters in the existing formula sites:
  perfect-cast window (`*pct/100`), snap threshold (`+bonus`), strike window
  (`+ms`), big-fish cut (`+delta`), coins (`*pct/100`), bounty bonus
  (`*pct/100`), luck (`+luck`), settle/interest timers (`*pct/100`), species
  weight (`*pct/100` before landmark bias), jig pulse (`*pct/100`).
- `game_mod_luck` / `game_mod_settle_pct` currently include the worm's +1 /
  85% unconditionally; gate on `game_bait_charges(state, game_bait_selected(state)) > 0`
  if you want the old "bait only while a worm is left" rule (the old code
  checked `bait_charges > 0` at every use site).
- `loot_roll_catch` and `loot_snag_apply` advance `state->rng`; that is
  intended once wired, but keep the calls at the exact points you want so tests
  are deterministic. `loot_snag_at` never touches the rng.

## Notes for the UI agent (U)

- Include `game.h` as before; all loot enums, `LootDrop`, `TrinketInfo`,
  `LureInfo`, `BaitInfo`, `SnagInfo`, `TRINKETS[]`, `LURES[]`, `BAITS[]`,
  `SNAGS[]`, the accessors and modifiers are visible through it (via
  `loot.h`).
- Names are short uppercase labels; `desc` is a concise one-liner for cards.
- GEAR screen: iterate `TRINKETS`, `LURES`, `BAITS`, `SNAGS`; owned/found bits
  are `save.trinkets_mask` (u16), `save.lures_mask`, `save.snags_mask`,
  `save.trophies_mask`; selection is `game_trinket_equipped`, `game_lure_selected`,
  `game_bait_selected`, charges `game_bait_charges`.
- The result card's drop line should read `state->result_drop`
  (`LootNone` hides it): `LootTrinket`/`LootLure` -> `NEW <name>!` (or
  collection wording), `LootBait` -> `<name> x<amount>`, `LootSnag` ->
  `<snag name> +<amount>C`. After `loot_snag_apply` returns true,
  `state->result_drop` is already the crate's bonus item while `out` still
  carries the snag coins, so U can show both or the bonus.
- `loot_anim_ms` is the optional shared countdown for the drop-line animation.
- Snags sit at fixed `SNAG_SPOTS` world x ranges (draw them on the seabed
  there, cleared of landmarks); `state->snag_hooked` is 0 or `SnagId + 1` while
  a haul is active, so the UI can show the hauled object/name.
- The only render changes in this step are the three
  `bait_charges -> bait_count[BaitWorm]` compatibility edits (dock counter,
  shop rows, play-bar pips); they are numerically identical.
- Write saves only through the existing `save_dirty = true` + `save_serialize`
  path; all v3 fields are serialized by `save_serialize` with no per-field
  calls needed.
