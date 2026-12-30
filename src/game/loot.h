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

// Per-catch landing drop chances (percent). `big` uses the trinket chance for
// the large size class. Only lures not yet owned are ever rolled.
#define TRINKET_DROP_PCT 3
#define TRINKET_DROP_BIG_PCT 12
#define LURE_DROP_PCT 1
#define BAIT_DROP_PCT 6
#define BAIT_DROP_MIN 1u
#define BAIT_DROP_MAX 3u

// Snag chance per cast (base + far depth band bonus, rolled by loot_roll_snag
// from state->cast_zone).
#define SNAG_CHANCE_PCT 5
#define SNAG_FAR_BONUS_PCT 3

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

// Once per cast: rolls the snag chance (SNAG_CHANCE_PCT, +3 in the far band
// via state->cast_zone) and picks a SnagId weighted from SNAGS. The bottle is
// excluded once its snags_mask bit is set (once per save). On a hit the
// snags_mask bit is set and save_dirty is raised; `out` receives the id.
// The caller decides when the roll is eligible and what to do with it (set
// state->snag_kind = id + 1 while waiting).
bool loot_roll_snag(GameState* state, SnagId* out);

// Resolve a struck snag: pays coins in [coins_min, coins_max] (rng, inclusive)
// into save.coins, sets the snags_mask bit and save_dirty, and always fills
// `out` with the result-card drop {LootSnag, id, coins}. A sunken crate also
// rolls its bonus item (CRATE_*_PCT): when that succeeds the function returns
// true, the bonus is granted to the save, and state->result_drop is replaced
// with the bonus item (the snag itself is still in `out`). Returns false when
// there is no bonus item. Out-of-range ids produce LootNone and no payment.
bool loot_snag_apply(GameState* state, SnagId id, LootDrop* out);
