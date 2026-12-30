// Pocket Angler - loot, trinkets, lures, bait and snag data layer.
//
// Pure data + deterministic rules (no furi/storage, integer only). The
// tables and modifier getters are what the gameplay formulas (L) and the UI
// (U) code against; the roll functions are called from the landing / wait
// hooks. Enums and LootDrop live in game.h (included by this header, and
// game.h includes this header last so a plain `#include "game.h"` exposes
// everything here too).
//
// Save v3 owns the collection state: trinkets_mask / lures_mask / snags_mask /
// trophies_mask plus the selected ids and per-bait charges.

#pragma once

#include "game.h"

#include <stdbool.h>
#include <stdint.h>

// ---------------------------------------------------------------------------
// Tables (defined in src/game/loot.c)
// ---------------------------------------------------------------------------

typedef struct {
    const char* name; // short uppercase label (fits the 3x5 / 5x7 UI fonts)
    const char* desc; // one-line effect
    Rarity rarity; // card tier: RARE or LEGENDARY
} TrinketInfo;

extern const TrinketInfo TRINKETS[TrinketCount];

typedef struct {
    const char* name;
    const char* desc;
    int16_t species_pct[SPECIES_COUNT]; // weight multiplier per species (100 = neutral)
    int16_t settle_pct; // interest / settle timer multiplier (100 = neutral)
    int16_t jig_pulse_pct; // jig pulse strength multiplier (100 = neutral)
} LureInfo;

extern const LureInfo LURES[LureCount];

typedef struct {
    const char* name;
    const char* desc;
    int16_t settle_pct; // interest / settle timer multiplier (100 = neutral)
    int16_t species_pct[SPECIES_COUNT]; // weight multiplier per species (100 = neutral)
    int16_t luck_add; // additive rarity luck (0 = neutral)
} BaitInfo;

extern const BaitInfo BAITS[BaitCount];

typedef struct {
    const char* name;
    const char* desc;
    uint8_t coins_min; // payout range (inclusive)
    uint8_t coins_max;
} SnagInfo;

extern const SnagInfo SNAGS[SnagCount];

// >>> LOOT2-UI TEMPORARY SHIM (remove when the logic branch lands) -----------
// Per-save random seabed snag placement: presence + world x per SnagId.
// The logic branch owns the real implementation; this shim only keeps the
// renderer/tools buildable in parallel and is replaced at merge.
#define LOOT2_UI_SNAG_SHIM 1
bool loot_snag_present(const GameState* state, uint8_t id);
int16_t loot_snag_x(const GameState* state, uint8_t id);
// <<< LOOT2-UI TEMPORARY SHIM -------------------------------------------------

// Fixed seafloor snag spots (world x, px, inclusive; one per SnagId). Snags do
// NOT bite: the player hooks one by bottoming the lure over the spot and
// tugging it. The renderer draws the object at the spot on the seabed.
typedef struct {
    int16_t x0;
    int16_t x1;
    uint8_t id; // SnagId
} SnagSpot;

extern const SnagSpot SNAG_SPOTS[SnagCount];

// Lure depth (px) that counts as "on the bottom": the lure must be paid out
// deep (Down) to at least this row (up to LURE_Y_MAX = 51) before a snag can
// be hooked.
#define SNAG_MIN_LURE_Y 47

// Per-catch landing drop chances (percent). `big` uses the trinket chance for
// the large size class. Only lures not yet owned are ever rolled.
#define TRINKET_DROP_PCT 3
#define TRINKET_DROP_BIG_PCT 12
#define LURE_DROP_PCT 1
#define BAIT_DROP_PCT 6
#define BAIT_DROP_MIN 1u
#define BAIT_DROP_MAX 3u

// Sunken crate bonus item chances (percent), rolled when the crate is struck.
#define CRATE_TRINKET_PCT 15
#define CRATE_LURE_PCT 5
#define CRATE_BAIT_PCT 40

// ---------------------------------------------------------------------------
// Selection / collection accessors
// ---------------------------------------------------------------------------

uint8_t game_trinket_equipped(const GameState* state); // TrinketId or NO_TRINKET
bool game_has_trinket(const GameState* state, uint8_t id);
uint8_t game_lure_selected(const GameState* state); // LureId
bool game_has_lure(const GameState* state, uint8_t id);
uint8_t game_bait_selected(const GameState* state); // BaitId
uint8_t game_bait_charges(const GameState* state, uint8_t id); // 0..BAIT_MAX

// ---------------------------------------------------------------------------
// Modifier getters (selected trinket + selected lure + selected bait)
//
// Multipliers are integer percent (100 = neutral); deltas/additions are named
// *_delta / *_add. All are pure and may return neutral when nothing is
// equipped. Bait modifiers apply the selected bait unconditionally: callers
// that want the old "bait only while charges last" rule should gate them on
// game_bait_charges(state, game_bait_selected(state)) > 0.
// ---------------------------------------------------------------------------

int16_t game_mod_perfect_window_pct(const GameState* state); // 120 with COMPASS, else 100
int16_t game_mod_snap_bonus(const GameState* state); // +40 ANCHOR, -60 BLOOD HOOK, else 0
int16_t game_mod_strike_window_ms_add(const GameState* state); // +150 FLOAT, else 0
int16_t game_mod_big_cut_delta(const GameState* state); // -6 FEATHER, else 0
int16_t game_mod_coin_pct(const GameState* state); // 110 PENNY, else 100
int16_t game_mod_bounty_pct(const GameState* state); // 125 TOOTH, else 100
int16_t game_mod_luck(const GameState* state); // SHINY SPOON +1 + bait luck_add
int16_t game_mod_settle_pct(const GameState* state); // lure x bait /100, BLOOD HOOK x75/100
int16_t game_mod_species_weight_pct(const GameState* state, uint8_t species); // lure x bait /100
int16_t game_mod_jig_pulse_pct(const GameState* state); // selected lure jig_pulse_pct

// ---------------------------------------------------------------------------
// Deterministic drop rolls (consume rng_next(state) only for actual rolls).
// All outputs are initialised to {LootNone, 0, 0} on failure.
// ---------------------------------------------------------------------------

// Landing drop: rolls trinket (3%, 12% for a big fish) / lure (1%, unowned
// only) / bait (6%, 1..3 charges added to bait_count, capped at BAIT_MAX).
// New trinkets/lures are marked in trinkets_mask/lures_mask and save_dirty is
// set; duplicate trinkets and owned lures are never rolled (the roll is simply
// lost, keeping the table honest). `species` and `cm` are reserved for future
// weighting and currently unused. Returns true when `out` holds a drop.
bool loot_roll_catch(
    GameState* state,
    uint8_t species,
    uint16_t cm,
    bool big,
    LootDrop* out);

// True when the lure at (world_x, lure_y) (whole px, the same coordinates as
// game_lure_x/game_lure_y and cast.c) is inside a seafloor SnagSpot and deep
// enough (lure_y >= SNAG_MIN_LURE_Y and <= LURE_Y_MAX). `out` receives the
// spot's SnagId. Pure/geometric: no rng draw, and the state of the collection
// does not hide a spot (snags are refillable loot; the caller enforces "at
// most once per cast" and the bottle's once-per-save rule is in
// loot_snag_apply).
bool loot_snag_at(const GameState* state, int32_t world_x, int32_t lure_y, SnagId* out);

// Resolve a snag the player has tugged free (L calls this once the lure is
// hauled): pays coins in [coins_min, coins_max] (rng, inclusive) into
// save.coins, sets the snags_mask bit and save_dirty, and always fills `out`
// with the result-card drop {LootSnag, id, coins}. A sunken crate also rolls
// its bonus item (CRATE_*_PCT): when that succeeds the function returns true,
// the bonus is granted to the save, and state->result_drop is replaced with
// the bonus item (the snag itself is still in `out`). Returns false when
// there is no bonus item. The river bottle is one per save: calling it again
// after its snags_mask bit is set returns false with out = {LootNone,0,0} and
// pays nothing. Out-of-range ids produce LootNone and no payment.
bool loot_snag_apply(GameState* state, SnagId id, LootDrop* out);
