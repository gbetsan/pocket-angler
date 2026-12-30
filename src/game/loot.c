// Pocket Angler - loot, trinkets, lures, bait and snags: static tables,
// modifier getters and deterministic rolls. See loot.h for the contract.

#include "loot.h"
#include "game_internal.h"

#include <string.h>

// ---------------------------------------------------------------------------
// Tables
// ---------------------------------------------------------------------------

const TrinketInfo TRINKETS[TrinketCount] = {
    // name, one-line effect, rarity (LOOT2-UI SHIM column until logic lands)
    {"COMPASS", "PERFECT +20%", RarityRare},
    {"SPOON", "LUCK +1", RarityRare},
    {"ANCHOR", "SNAP +40", RarityRare},
    {"FEATHER", "BIG CUT -6", RarityLegendary},
    {"FLOAT", "STRIKE +150MS", RarityRare},
    {"PENNY", "COINS +10%", RarityRare},
    {"BLOOD HOOK", "CURSED: FASTER, SNAP -60", RarityLegendary},
    {"TOOTH", "BOUNTY +25%", RarityRare},
};

// >>> LOOT2-UI TEMPORARY SHIM (remove when the logic branch lands) -----------
// Per-save random snag placement standing in for the logic implementation:
// four slots derived from the save state, each present with ~60% probability,
// kept clear of the world ends and spaced apart. Not used once logic lands.
static uint32_t snag_shim_seed(const GameState* state) {
    const SaveData* s = &state->save;
    uint32_t h = 0x9E3779B9u;
    h ^= s->total_casts * 2654435761u;
    h ^= s->total_catches * 40503u;
    h ^= s->coins * 2246822519u;
    h ^= (uint32_t)s->seen_mask * 3266489917u;
    h ^= (uint32_t)s->best_trip * 668265263u;
    // The shim also mixes the current rng word so game_init(seed) variants
    // render different seabeds; the logic implementation uses save.loot_seed.
    h ^= state->rng * 0x9E3779B1u;
    return h ? h : 1u;
}

bool loot_snag_present(const GameState* state, uint8_t id) {
    if(id >= SnagCount) return false;
    uint32_t h = snag_shim_seed(state);
    h ^= (uint32_t)(id + 1u) * 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    h ^= h >> 16;
    return (h % 100u) < 60u;
}

int16_t loot_snag_x(const GameState* state, uint8_t id) {
    if(id >= SnagCount) return 0;
    uint32_t h = snag_shim_seed(state);
    h ^= (uint32_t)(id + 1u) * 0x27D4EB2Fu;
    h ^= h >> 15;
    h *= 0x165667B1u;
    h ^= h >> 13;
    // 4 slots of ~86 px each, jittered inside the slot: 12..370.
    uint32_t slot = (uint32_t)id * 88u;
    int32_t x = 12 + (int32_t)slot + (int32_t)(h % 70u);
    if(x > WORLD_W - 12) x = WORLD_W - 12;
    return (int16_t)x;
}
// <<< LOOT2-UI TEMPORARY SHIM -------------------------------------------------

// species order: MINNOW, PERCH, BREAM, PIKE, CATFISH, GOLDEN CARP
const LureInfo LURES[LureCount] = {
    {"FLOAT", "NEUTRAL", {100, 100, 100, 100, 100, 100}, 100, 100},
    {"SPOON", "PIKE / CATFISH", {80, 90, 100, 250, 150, 120}, 90, 100},
    {"JIG", "BOTTOM / JIG +50%", {50, 80, 130, 90, 200, 200}, 110, 150},
};

const BaitInfo BAITS[BaitCount] = {
    {"WORM", "ALL ROUND", 85, {100, 100, 100, 100, 100, 100}, 1},
    {"MAGGOT", "FAST BITES", 65, {100, 100, 100, 100, 100, 100}, 0},
    {"MINNOW", "PIKE & CATFISH", 100, {100, 100, 100, 180, 150, 100}, 0},
    {"CHEESE", "GOLDEN CARP", 110, {100, 100, 100, 100, 100, 300}, 0},
};

const SnagInfo SNAGS[SnagCount] = {
    {"OLD BOOT", "SEABED JUNK", 0, 1},
    {"TIN CAN", "COINS ON THE SEABED", 2, 6},
    {"RIVER BOTTLE", "MESSAGE INSIDE", 8, 12},
    {"SUNKEN CRATE", "TREASURE ON THE SEABED", 18, 35},
};

// Fixed seafloor spots (world x, px, inclusive). Snags do not bite: the
// player rows over the spot, bottoms the lure (Down) and tugs it free.
// Placed clear of the four landmark ranges (140..168, 204..232, 292..316,
// 340..376): 70..96, 172..186, 244..258 and 322..338.
const SnagSpot SNAG_SPOTS[SnagCount] = {
    {70, 96, SnagBoot},
    {172, 186, SnagCan},
    {244, 258, SnagBottle},
    {322, 338, SnagCrate},
};

// ---------------------------------------------------------------------------
// Selection / collection accessors
// ---------------------------------------------------------------------------

uint8_t game_trinket_equipped(const GameState* state) {
    uint8_t id = state->save.trinket_equipped;
    if(id >= TrinketCount) return NO_TRINKET;
    if((state->save.trinkets_mask & (uint16_t)(1u << id)) == 0) return NO_TRINKET;
    return id;
}

bool game_has_trinket(const GameState* state, uint8_t id) {
    if(id >= TrinketCount) return false;
    return (state->save.trinkets_mask & (uint16_t)(1u << id)) != 0;
}

uint8_t game_lure_selected(const GameState* state) {
    uint8_t id = state->save.lure_selected;
    if(id >= LureCount) return LureFloat;
    if((state->save.lures_mask & (uint8_t)(1u << id)) == 0) return LureFloat;
    return id;
}

bool game_has_lure(const GameState* state, uint8_t id) {
    if(id >= LureCount) return false;
    return (state->save.lures_mask & (uint8_t)(1u << id)) != 0;
}

uint8_t game_bait_selected(const GameState* state) {
    uint8_t id = state->save.bait_selected;
    return id < BaitCount ? id : (uint8_t)BaitWorm;
}

uint8_t game_bait_charges(const GameState* state, uint8_t id) {
    if(id >= BaitCount) return 0;
    return state->save.bait_count[id];
}

// ---------------------------------------------------------------------------
// Modifier getters
// ---------------------------------------------------------------------------

int16_t game_mod_perfect_window_pct(const GameState* state) {
    return game_trinket_equipped(state) == TrinketCompass ? 120 : 100;
}

int16_t game_mod_snap_bonus(const GameState* state) {
    switch(game_trinket_equipped(state)) {
    case TrinketAnchor:
        return 40;
    case TrinketBloodHook:
        return -60;
    default:
        return 0;
    }
}

int16_t game_mod_strike_window_ms_add(const GameState* state) {
    return game_trinket_equipped(state) == TrinketFloat ? 150 : 0;
}

int16_t game_mod_big_cut_delta(const GameState* state) {
    return game_trinket_equipped(state) == TrinketFeather ? -6 : 0;
}

int16_t game_mod_coin_pct(const GameState* state) {
    return game_trinket_equipped(state) == TrinketPenny ? 110 : 100;
}

int16_t game_mod_bounty_pct(const GameState* state) {
    return game_trinket_equipped(state) == TrinketTooth ? 125 : 100;
}

int16_t game_mod_luck(const GameState* state) {
    int16_t luck = (int16_t)BAITS[game_bait_selected(state)].luck_add;
    if(game_trinket_equipped(state) == TrinketSpoon) luck += 1;
    return luck;
}

int16_t game_mod_settle_pct(const GameState* state) {
    int32_t lure = (int32_t)LURES[game_lure_selected(state)].settle_pct;
    int32_t bait = (int32_t)BAITS[game_bait_selected(state)].settle_pct;
    int32_t pct = lure * bait / 100;
    if(game_trinket_equipped(state) == TrinketBloodHook) pct = pct * 75 / 100;
    return (int16_t)pct;
}

int16_t game_mod_species_weight_pct(const GameState* state, uint8_t species) {
    if(species >= SPECIES_COUNT) return 100;
    int32_t lure = (int32_t)LURES[game_lure_selected(state)].species_pct[species];
    int32_t bait = (int32_t)BAITS[game_bait_selected(state)].species_pct[species];
    return (int16_t)(lure * bait / 100);
}

int16_t game_mod_jig_pulse_pct(const GameState* state) {
    return LURES[game_lure_selected(state)].jig_pulse_pct;
}

// ---------------------------------------------------------------------------
// Bait-gated wrappers (selected bait only counts while it has charges)
// ---------------------------------------------------------------------------

bool game_bait_active(const GameState* state) {
    return game_bait_charges(state, game_bait_selected(state)) > 0;
}

int16_t game_mod_luck_active(const GameState* state) {
    int16_t luck = game_mod_luck(state);
    if(!game_bait_active(state)) luck -= BAITS[game_bait_selected(state)].luck_add;
    return luck;
}

int16_t game_mod_settle_pct_active(const GameState* state) {
    if(game_bait_active(state)) return game_mod_settle_pct(state);
    int32_t pct = (int32_t)LURES[game_lure_selected(state)].settle_pct;
    if(game_trinket_equipped(state) == TrinketBloodHook) pct = pct * 75 / 100;
    return (int16_t)pct;
}

int16_t game_mod_species_weight_pct_active(const GameState* state, uint8_t species) {
    if(species >= SPECIES_COUNT) return 100;
    if(game_bait_active(state)) return game_mod_species_weight_pct(state, species);
    return LURES[game_lure_selected(state)].species_pct[species];
}

// ---------------------------------------------------------------------------
// Drop rolls
// ---------------------------------------------------------------------------

static void drop_clear(LootDrop* out) {
    if(out == NULL) return;
    out->kind = LootNone;
    out->id = 0;
    out->amount = 0;
}

// Pick a random unowned trinket. Duplicates are never rolled; if every trinket
// is owned the roll is lost (returns false).
static bool drop_trinket(GameState* state, LootDrop* out) {
    uint16_t mask = state->save.trinkets_mask;
    uint8_t left = 0;
    for(uint8_t i = 0; i < TrinketCount; i++) {
        if((mask & (uint16_t)(1u << i)) == 0) left++;
    }
    if(left == 0) return false;

    uint8_t pick = (uint8_t)(rng_next(state) % left);
    uint8_t id = 0;
    for(uint8_t i = 0; i < TrinketCount; i++) {
        if((mask & (uint16_t)(1u << i)) != 0) continue;
        if(pick == 0) {
            id = i;
            break;
        }
        pick--;
    }
    state->save.trinkets_mask |= (uint16_t)(1u << id);
    state->save_dirty = true;
    if(out != NULL) {
        out->kind = LootTrinket;
        out->id = id;
        out->amount = 0;
    }
    return true;
}

// Pick a random lure that is not yet owned. Returns false when all are owned.
static bool drop_lure(GameState* state, LootDrop* out) {
    uint8_t mask = state->save.lures_mask;
    uint8_t left = 0;
    for(uint8_t i = 0; i < LureCount; i++) {
        if((mask & (uint8_t)(1u << i)) == 0) left++;
    }
    if(left == 0) return false;

    uint8_t pick = (uint8_t)(rng_next(state) % left);
    uint8_t id = 0;
    for(uint8_t i = 0; i < LureCount; i++) {
        if((mask & (uint8_t)(1u << i)) != 0) continue;
        if(pick == 0) {
            id = i;
            break;
        }
        pick--;
    }
    state->save.lures_mask |= (uint8_t)(1u << id);
    state->save_dirty = true;
    if(out != NULL) {
        out->kind = LootLure;
        out->id = id;
        out->amount = 0;
    }
    return true;
}

// Add 1..3 charges of a random bait, capped at BAIT_MAX. If the chosen stack
// is already full the drop is lost (returns false).
static bool drop_bait(GameState* state, LootDrop* out) {
    uint8_t id = (uint8_t)(rng_next(state) % BaitCount);
    uint8_t want = (uint8_t)(BAIT_DROP_MIN +
                             rng_next(state) % (BAIT_DROP_MAX - BAIT_DROP_MIN + 1u));
    uint8_t have = state->save.bait_count[id];
    uint8_t room = have < BAIT_MAX ? (uint8_t)(BAIT_MAX - have) : 0;
    uint8_t add = want < room ? want : room;
    if(add == 0) return false;

    state->save.bait_count[id] = (uint8_t)(have + add);
    state->save_dirty = true;
    if(out != NULL) {
        out->kind = LootBait;
        out->id = id;
        out->amount = add;
    }
    return true;
}

// One d100 roll shared by the landing table and the crate bonus table: the
// first `trinket_pct` points pick a trinket, the next `lure_pct` a lure, the
// next `bait_pct` bait; the remainder is no drop.
static bool loot_roll_table(
    GameState* state,
    uint16_t trinket_pct,
    uint16_t lure_pct,
    uint16_t bait_pct,
    LootDrop* out) {
    drop_clear(out);
    uint16_t total = (uint16_t)(trinket_pct + lure_pct + bait_pct);
    if(total == 0) return false;
    uint32_t roll = rng_next(state) % 100u;
    if(roll < trinket_pct) return drop_trinket(state, out);
    if(roll < (uint32_t)trinket_pct + lure_pct) return drop_lure(state, out);
    if(roll < total) return drop_bait(state, out);
    return false;
}

bool loot_roll_catch(
    GameState* state,
    uint8_t species,
    uint16_t cm,
    bool big,
    LootDrop* out) {
    (void)species;
    (void)cm;
    uint16_t trinket_pct = big ? TRINKET_DROP_BIG_PCT : TRINKET_DROP_PCT;
    return loot_roll_table(state, trinket_pct, LURE_DROP_PCT, BAIT_DROP_PCT, out);
}

bool loot_snag_at(const GameState* state, int32_t world_x, int32_t lure_y, SnagId* out) {
    (void)state; // geometric query: the collection never hides a seafloor spot
    if(lure_y < SNAG_MIN_LURE_Y || lure_y > LURE_Y_MAX) return false;
    for(uint8_t i = 0; i < SnagCount; i++) {
        if(world_x >= SNAG_SPOTS[i].x0 && world_x <= SNAG_SPOTS[i].x1) {
            if(out != NULL) *out = (SnagId)SNAG_SPOTS[i].id;
            return true;
        }
    }
    return false;
}

bool loot_snag_apply(GameState* state, SnagId id, LootDrop* out) {
    drop_clear(out);
    if(id >= SnagCount) return false;

    // The river bottle's message is a once-per-save find: hauling it again
    // yields nothing (the other spots are refillable loot).
    if(id == SnagBottle && (state->save.snags_mask & (uint8_t)(1u << SnagBottle)) != 0) {
        return false;
    }

    const SnagInfo* info = &SNAGS[id];
    uint32_t span = (uint32_t)info->coins_max - (uint32_t)info->coins_min + 1u;
    uint8_t coins = (uint8_t)(info->coins_min + (uint8_t)(rng_next(state) % span));

    state->save.coins += coins;
    state->save.snags_mask |= (uint8_t)(1u << id);
    state->save_dirty = true;

    LootDrop primary = {LootSnag, (uint8_t)id, coins};
    if(out != NULL) *out = primary;
    state->result_drop = primary;

    if(id == SnagCrate) {
        LootDrop extra;
        if(loot_roll_table(state, CRATE_TRINKET_PCT, CRATE_LURE_PCT, CRATE_BAIT_PCT, &extra)) {
            state->result_drop = extra;
            return true;
        }
    }
    return false;
}
