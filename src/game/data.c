// Pocket Angler - static data tables (species, modes, habitats) and their
// lookup accessors.

#include "game_internal.h"

// Mode selector entries (only the first one is playable for now).
const ModeInfo MODES[] = {
    {"OPEN WATER", 1, true},
    {"DEEP SEA", 3, false},
    {"RIVER", 2, false},
};
#define MODE_COUNT ((uint8_t)(sizeof(MODES) / sizeof(MODES[0])))

const SpeciesInfo SPECIES[SPECIES_COUNT] = {
    // name, rarity, base, cm_mult, zones, period, burst_len, strength, tire, min_cm, max_cm
    // base_price tuned up slightly with the skewed bigfish size roll so the
    // mean coins per catch stays within ~5% of the old uniform-size economy.
    {"MINNOW", RarityCommon, 8, 1, 0x1, 950, 380, 420, 2, 5, 14},
    {"PERCH", RarityCommon, 9, 1, 0x3, 1400, 500, 520, 3, 12, 30},
    {"BREAM", RarityCommon, 8, 1, 0x2, 1900, 1100, 480, 3, 20, 46},
    {"PIKE", RarityUncommon, 22, 2, 0x6, 1300, 450, 800, 3, 38, 92},
    {"CATFISH", RarityRare, 48, 4, 0x4, 2300, 1100, 560, 5, 60, 130},
    {"GOLDEN CARP", RarityLegendary, 170, 8, 0x4, 1600, 800, 680, 4, 30, 70},
};

static const char* const RARITY_NAME[RarityCount] = {
    "COMMON",
    "UNCOMMON",
    "RARE",
    "LEGENDARY",
};

// Rarity weights used when rolling a fish (integer arithmetic only).
const uint32_t RARITY_WEIGHT[RarityCount] = {1000, 340, 110, 12};

// Sweet spot per cast zone (shallow / mid / deep) on the 0..1000 power scale.
const int32_t SWEET_SPOT[3] = {200, 500, 880};

const Habitat HABITATS[3] = {
    {30, 70, 22, 36}, // near: shallow, the swung lure hangs close to the boat (MINNOW, PERCH)
    {30, 62, 34, 51}, // mid: mid-depth (PERCH, BREAM, PIKE)
    {63, 122, 39, 51}, // far: deep / out from the boat (PIKE, CATFISH, CARP)
};

// Depth bands (fish center y, px) that cruising fish of each zone swim in.
const int16_t ZONE_CY_MIN[3] = {26, 36, 41};
const int16_t ZONE_CY_MAX[3] = {33, 46, 49};

const SpeciesInfo* game_species(uint8_t index) {
    return &SPECIES[index < SPECIES_COUNT ? index : 0];
}

const char* game_rarity_name(Rarity rarity) {
    return RARITY_NAME[rarity < RarityCount ? rarity : RarityCommon];
}

bool game_fish_is_large(uint8_t index, uint16_t cm) {
    const SpeciesInfo* sp = game_species(index);
    uint32_t range = (uint32_t)(sp->max_cm - sp->min_cm);
    uint32_t cut = (uint32_t)sp->min_cm +
                   (range * (uint32_t)FISH_LARGE_CUT_PCT + 99u) / 100u;
    return (uint32_t)cm >= cut;
}

uint8_t game_mode_count(void) {
    return MODE_COUNT;
}

const ModeInfo* game_mode_info(uint8_t index) {
    return &MODES[index < MODE_COUNT ? index : 0];
}

int32_t game_sweet_spot(uint8_t zone) {
    return SWEET_SPOT[zone < 3 ? zone : 0];
}
