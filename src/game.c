// Pocket Angler - pure game logic (state machine, rules, input handling).
//
// No furi/storage dependencies: only Canvas typedefs + InputKey from the
// SDK headers. Rendering lives in render.c, persistence in save.c.

#include "game.h"

#include <string.h>

// ---------------------------------------------------------------------------
// Tunables
// ---------------------------------------------------------------------------

#define MAX_STEP_MS 100
#define SIM_STEP_MS 5 // fixed simulation step; all rates are milli-units per step
#define MILLI 1000 // display unit -> fixed-point multiplier

// Mode selector entries (only the first one is playable for now).
static const ModeInfo MODES[] = {
    {"OPEN WATER", "CAST SINK STRIKE REEL", true},
    {"DEEP SEA", "COMING SOON", false},
    {"RIVER", "COMING SOON", false},
};
#define MODE_COUNT ((uint8_t)(sizeof(MODES) / sizeof(MODES[0])))

#define POWER_SPEED_PER_S 900 // 0 -> 1000 in ~1.1 s
#define SWEET_TOLERANCE 70

// The lure lands a bit right of the rod tip; more power = farther out.
#define CAST_X_MIN 44
#define CAST_X_SPAN 60
#define SINK_PX_PER_S 16 // how fast the lure sinks through the column

#define STRIKE_LOCKOUT_MS 120
#define RESULT_MIN_AGE_MS 350
#define SUMMARY_MIN_AGE_MS 400
#define SPOOK_QUIET_MS 2500

// Tension fight (hold OK to reel, let go when the fish runs).
#define FIGHT_START_TENSION 350
#define HOLD_TENSION_RATE 300 // units per second while OK is held (calm water)
#define TIRED_HOLD_RATE 230 // holding rate once the fish has spent its runs
#define RELEASE_TENSION_DECAY 420 // units per second while OK is released
#define REEL_SPEED_BASE 140 // distance units per second while reeling
#define REEL_SPEED_PER_ROD 25
#define SNAP_BASE 900
#define SNAP_PER_LINE 30
#define SNAP_HOLD_MS 350
#define SLACK_MS 1500

// A run: the fish bolts and strips line. Holding through it spikes tension
// and makes it pull even harder; letting go lets it run at a smaller cost.
#define RUN_FREE_DISTANCE_RATE 90 // distance gained/s while releasing during a run
#define RUN_HOLD_PULL_BASE 60 // distance gained/s while holding during a run
#define CALM_RELEASE_DISTANCE_RATE 30

// ---------------------------------------------------------------------------
// Static tables
// ---------------------------------------------------------------------------

static const SpeciesInfo SPECIES[SPECIES_COUNT] = {
    // name, rarity, base, cm_mult, zones, period, burst_len, strength, tire, min_cm, max_cm
    {"MINNOW", RarityCommon, 5, 1, 0x1, 950, 380, 420, 2, 5, 14},
    {"PERCH", RarityCommon, 5, 1, 0x3, 1400, 500, 520, 3, 12, 30},
    {"BREAM", RarityCommon, 5, 1, 0x2, 1900, 1100, 480, 3, 20, 46},
    {"PIKE", RarityUncommon, 15, 2, 0x6, 1300, 450, 800, 3, 38, 92},
    {"CATFISH", RarityRare, 40, 4, 0x4, 2300, 1100, 560, 5, 60, 130},
    {"GOLDEN CARP", RarityLegendary, 150, 8, 0x4, 1600, 800, 680, 4, 30, 70},
};

static const char* const RARITY_NAME[RarityCount] = {
    "COMMON",
    "UNCOMMON",
    "RARE",
    "LEGENDARY",
};

// Rarity weights used when rolling a fish (integer arithmetic only).
static const uint32_t RARITY_WEIGHT[RarityCount] = {1000, 340, 110, 12};

// Sweet spot per cast zone (shallow / mid / deep) on the 0..1000 power scale.
static const int32_t SWEET_SPOT[3] = {200, 500, 880};

// ---------------------------------------------------------------------------
// Small helpers and accessors
// ---------------------------------------------------------------------------

static uint32_t rng_next(GameState* state) {
    uint32_t x = state->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state->rng = x;
    return x;
}

static void queue_sfx(GameState* state, uint32_t sfx) {
    if(state->save.sound_on) {
        state->pending_sfx |= sfx;
    }
}

const SpeciesInfo* game_species(uint8_t index) {
    return &SPECIES[index < SPECIES_COUNT ? index : 0];
}

const char* game_rarity_name(Rarity rarity) {
    return RARITY_NAME[rarity < RarityCount ? rarity : RarityCommon];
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

int32_t game_cast_x(const GameState* state) {
    int32_t p = state->power_milli;
    if(p < 0) p = 0;
    if(p > POWER_MAX * MILLI) p = POWER_MAX * MILLI;
    return CAST_X_MIN + (p * CAST_X_SPAN) / (POWER_MAX * MILLI);
}

int32_t game_cast_sweet_x(uint8_t zone) {
    int32_t sweet = game_sweet_spot(zone);
    return CAST_X_MIN + (sweet * CAST_X_SPAN) / POWER_MAX;
}

bool game_cast_sweet(const GameState* state) {
    int32_t p = game_power(state);
    uint8_t zone = (uint8_t)(p < ZONE_NEAR_END ? 0 : (p < ZONE_MID_END ? 1 : 2));
    int32_t sweet = SWEET_SPOT[zone];
    return p >= sweet - SWEET_TOLERANCE && p <= sweet + SWEET_TOLERANCE;
}

int32_t game_power(const GameState* state) {
    int32_t p = state->power_milli / MILLI;
    if(p < 0) p = 0;
    if(p > POWER_MAX) p = POWER_MAX;
    return p;
}

int32_t game_tension(const GameState* state) {
    int32_t t = state->tension_milli / MILLI;
    if(t < 0) t = 0;
    if(t > 1000) t = 1000;
    return t;
}

int32_t game_distance(const GameState* state) {
    int32_t d = state->distance_milli / MILLI;
    if(d < 0) d = 0;
    if(d > 1000) d = 1000;
    return d;
}

// Current lure depth: it flies for CAST_FLIGHT_MS, then sinks at SINK_PX_PER_S
// until it settles at lure_depth_y.
int32_t game_lure_y(const GameState* state) {
    if(state->lure_age_ms <= CAST_FLIGHT_MS) return WATER_Y;
    int32_t sink = state->sink_ms - CAST_FLIGHT_MS;
    if(sink <= 0) return state->lure_depth_y;
    int32_t k = ((state->lure_age_ms - CAST_FLIGHT_MS) * 1000) / sink;
    if(k > 1000) k = 1000;
    return WATER_Y + ((state->lure_depth_y - WATER_Y) * k) / 1000;
}

uint8_t game_cast_number(const GameState* state) {
    int32_t n = (int32_t)(TRIP_CASTS - state->casts_left) + 1;
    if(n < 1) n = 1;
    if(n > (int32_t)TRIP_CASTS) n = (int32_t)TRIP_CASTS;
    return (uint8_t)n;
}

// ---------------------------------------------------------------------------
// Game flow
// ---------------------------------------------------------------------------

static void enter_cast(GameState* state);
static void enter_wait(GameState* state);
static void schedule_bite(GameState* state, bool quiet);
static uint8_t select_fish(GameState* state);

void game_init(GameState* state, uint32_t seed) {
    memset(state, 0, sizeof(*state));
    save_defaults(&state->save);
    state->rng = seed != 0 ? seed : 0x9E3779B9u;
    state->screen = ScreenTitle;
    state->mode_index = 0;
    state->dock_tab = DockTabCast;
    state->casts_left = TRIP_CASTS;
    state->cast_charging = false;
}

static void start_trip(GameState* state) {
    state->casts_left = TRIP_CASTS;
    state->trip_catches = 0;
    state->trip_new_species = 0;
    state->trip_coins = 0;
    state->trip_score = 0;
    state->trip_best_cm = 0;
    state->trip_new_best = false;
    state->paused = false;
    enter_cast(state);
}

static void enter_cast(GameState* state) {
    state->screen = ScreenCast;
    state->power_milli = 0;
    state->cast_charging = false; // OK must be pressed fresh to start a pull
    state->paused = false;
    state->holding = false;
    state->biting = false;
    state->quiet_mode = false;
    state->nibble_anim_ms = 0;
    state->nibble_window_ms = 0;
}

static void enter_wait(GameState* state) {
    state->screen = ScreenWait;
    state->paused = false;
    state->holding = false;
    schedule_bite(state, false);
}

static void lock_cast(GameState* state) {
    int32_t p = game_power(state);
    uint8_t zone = (uint8_t)(p < ZONE_NEAR_END ? 0 : (p < ZONE_MID_END ? 1 : 2));
    state->cast_zone = zone;
    state->cast_perfect = game_cast_sweet(state);
    state->easy_first = (state->save.total_catches == 0);
    // Counted in memory; persisted with the next real save point (catch, shop,
    // trip end, exit) instead of writing to SD as the lure flies.
    state->save.total_casts++;
    state->float_x = game_cast_x(state);
    state->lure_depth_y = LURE_DEPTH_MIN + (p * LURE_DEPTH_SPAN) / POWER_MAX;
    state->sink_ms =
        CAST_FLIGHT_MS + ((state->lure_depth_y - WATER_Y) * 1000) / SINK_PX_PER_S;
    state->lure_age_ms = 0;
    queue_sfx(state, GameSfxCast);
    if(state->cast_perfect) queue_sfx(state, GameSfxPerfect);
    enter_wait(state);
}

// Fill the wait timeline: the lure lands and sinks first, a fish swims in to
// inspect it (nibbles in the last stretch before the bite), then the bite.
// The species is only rolled when the bite actually happens, so the fish
// swimming in stays anonymous and cannot be used to cherry-pick re-rolls.
static void schedule_bite(GameState* state, bool quiet) {
    state->wait_ms = 0;
    state->biting = false;
    state->bite_age_ms = 0;
    state->bite_window_ms = 0;
    state->nibble_anim_ms = 0;
    state->nibble_window_ms = 0;
    state->nibble_timer_ms = 0;
    state->nibbles_left = 0;
    state->nibble_gap_ms = 0;
    state->quiet_mode = quiet;

    if(quiet) {
        state->wait_delay_ms = SPOOK_QUIET_MS;
        return;
    }

    int32_t delay = state->sink_ms + 1000 + (int32_t)(rng_next(state) % 2600u);
    if(state->save.bait_charges > 0) {
        delay -= 800;
    }
    if(delay < state->sink_ms + 500) delay = state->sink_ms + 500;
    state->wait_delay_ms = delay;

    // The fish reaches the lure 500 ms before the bite; nibbles happen while
    // it is already hovering beside the lure.
    int32_t arrive = delay - 500;
    uint8_t nibbles = (uint8_t)(rng_next(state) % 3u); // 0..2
    state->nibbles_left = nibbles;
    if(nibbles > 0) {
        int32_t span = delay - arrive;
        if(span < 240) span = 240;
        state->nibble_gap_ms = span / (int32_t)(nibbles + 1);
        state->nibble_timer_ms = arrive + (int32_t)(rng_next(state) % 120u);
    }
}

static uint8_t roll_fish(GameState* state, int32_t luck) {
    uint32_t total = 0;
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        const SpeciesInfo* sp = &SPECIES[i];
        if(!(sp->zone_mask & (1u << state->cast_zone))) continue;
        if(sp->rarity == RarityLegendary && !(state->cast_perfect || luck >= 2)) continue;
        total += RARITY_WEIGHT[sp->rarity];
    }
    if(total == 0) return 0; // every zone has at least one eligible species

    uint32_t roll = rng_next(state) % total;
    uint8_t last_eligible = 0;
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        const SpeciesInfo* sp = &SPECIES[i];
        if(!(sp->zone_mask & (1u << state->cast_zone))) continue;
        if(sp->rarity == RarityLegendary && !(state->cast_perfect || luck >= 2)) continue;
        last_eligible = i;
        uint32_t w = RARITY_WEIGHT[sp->rarity];
        if(roll < w) return i;
        roll -= w;
    }
    return last_eligible;
}

static uint8_t select_fish(GameState* state) {
    if(state->easy_first) {
        uint8_t commons[3];
        uint8_t count = 0;
        for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
            if(SPECIES[i].rarity == RarityCommon) commons[count++] = i;
        }
        return commons[rng_next(state) % count];
    }

    int32_t luck = (state->cast_perfect ? 1 : 0) + (state->save.bait_charges > 0 ? 1 : 0);
    uint8_t best = roll_fish(state, luck);
    if(luck >= 2) {
        // Two rolls, keep the rarer fish.
        uint8_t second = roll_fish(state, luck);
        if(SPECIES[second].rarity > SPECIES[best].rarity) best = second;
    }
    return best;
}

static int32_t jittered(int32_t base, GameState* state) {
    int32_t spread = base / 4 + 1;
    return base - base / 8 + (int32_t)(rng_next(state) % (uint32_t)spread);
}

static void hook_fish(GameState* state) {
    uint8_t idx = state->wait_fish_index < SPECIES_COUNT ? state->wait_fish_index : select_fish(state);
    const SpeciesInfo* fish = &SPECIES[idx];
    state->fish_index = idx;
    state->fish_cm = (uint16_t)(fish->min_cm +
                                (rng_next(state) %
                                 (uint32_t)(fish->max_cm - fish->min_cm + 1)));
    state->tension_milli = FIGHT_START_TENSION * MILLI;
    state->distance_milli = 1000 * MILLI;
    state->snap_hold_ms = 0;
    state->slack_ms = 0;
    state->bursting = false;
    state->telegraph = false;
    state->telegraph_cued = false;
    state->burst_phase_ms = 0;
    state->burst_period_ms = jittered(fish->burst_period_ms, state);
    state->burst_len_ms = jittered(fish->burst_len_ms, state);
    state->burst_strength = fish->burst_strength;
    state->bursts_total = state->easy_first ? 0 : fish->bursts_to_tire;
    state->bursts_left = state->bursts_total;
    state->stamina = state->bursts_total > 0 ? 1000 : 0;
    state->holding = true; // the strike press is still held down
    queue_sfx(state, GameSfxHook);
    state->screen = ScreenFight;
}

static int32_t current_reel_speed(const GameState* state) {
    return REEL_SPEED_BASE + REEL_SPEED_PER_ROD * ((int32_t)state->save.rod_level - 1);
}

int32_t game_snap_at(const GameState* state) {
    return SNAP_BASE + SNAP_PER_LINE * ((int32_t)state->save.line_level - 1);
}

static void finish_cast(GameState* state) {
    if(state->casts_left > 0) state->casts_left--;
    state->holding = false;
    state->biting = false;
    state->result_age_ms = 0;
    state->screen = ScreenResult;
}

static void lose_fish(GameState* state, ResultKind kind) {
    state->result_kind = kind;
    state->result_fish = state->fish_index;
    state->result_cm = state->fish_cm;
    state->result_coins = 0;
    state->result_new_species = false;
    state->result_perfect = state->cast_perfect;
    queue_sfx(state, kind == ResultSnap ? GameSfxSnap : GameSfxEscape);
    finish_cast(state);
}

static void land_fish(GameState* state) {
    const SpeciesInfo* fish = &SPECIES[state->fish_index];
    uint16_t cm = state->fish_cm;

    uint32_t value = fish->base_price + (uint32_t)cm * fish->cm_mult;
    value = (value * (state->cast_perfect ? 11u : 10u)) / 10u;

    uint32_t bit = 1u << state->fish_index;
    bool new_species = (state->save.seen_mask & bit) == 0;
    state->save.seen_mask |= bit;
    if(cm > state->save.species_best_cm[state->fish_index]) {
        state->save.species_best_cm[state->fish_index] = cm;
    }
    bool new_record = cm > state->save.best_cm;
    if(new_record) state->save.best_cm = cm;
    if(state->save.bait_charges > 0) state->save.bait_charges--;

    state->save.coins += value;
    state->save.total_catches++;
    state->save_dirty = true;

    uint32_t score = value;
    if(state->cast_perfect) score += 25u;
    if(new_species) score += 50u;
    if(new_record) score += 100u;

    state->trip_coins += value;
    state->trip_score += score;
    state->trip_catches++;
    if(new_species) state->trip_new_species++;
    if(cm > state->trip_best_cm) state->trip_best_cm = cm;

    state->result_kind = ResultCaught;
    state->result_fish = state->fish_index;
    state->result_cm = cm;
    state->result_coins = value;
    state->result_new_species = new_species;
    state->result_perfect = state->cast_perfect;

    bool special = new_species || fish->rarity >= RarityLegendary;
    queue_sfx(state, special ? GameSfxSpecial : GameSfxLanded);
    finish_cast(state);
}

static void advance_after_cast(GameState* state) {
    if(state->casts_left == 0) {
        state->trip_new_best = state->trip_score > state->save.best_trip;
        if(state->trip_new_best) {
            state->save.best_trip = state->trip_score;
            state->save_dirty = true;
        }
        state->summary_age_ms = 0;
        state->screen = ScreenSummary;
    } else {
        enter_cast(state);
    }
}

static void result_continue(GameState* state) {
    advance_after_cast(state);
}

// --- Wait input -------------------------------------------------------------

static void wait_on_ok(GameState* state) {
    if(state->biting) {
        if(state->bite_age_ms >= STRIKE_LOCKOUT_MS) {
            hook_fish(state);
        }
        return;
    }
    if(state->nibble_window_ms > 0) {
        // Struck too early: the fish is spooked, the spot goes quiet. The bait
        // charge is deducted now and persisted at the next save point.
        if(state->save.bait_charges > 0) {
            state->save.bait_charges--;
        }
        schedule_bite(state, true);
        return;
    }
    // Reeling in early does not cost a cast: this would let the player fish
    // for rare bites and re-cast for free. The cast is spent either way.
    if(state->casts_left > 0) state->casts_left--;
    state->holding = false;
    state->biting = false;
    queue_sfx(state, GameSfxUi);
    advance_after_cast(state);
}

// --- Shop -------------------------------------------------------------------

uint32_t game_shop_price(const GameState* state, ShopItem item) {
    switch(item) {
    case ShopItemRod:
        return state->save.rod_level == 1 ? ROD_COST_2 : ROD_COST_3;
    case ShopItemLine:
        return state->save.line_level == 1 ? LINE_COST_2 : LINE_COST_3;
    case ShopItemBait:
    default:
        return BAIT_PRICE;
    }
}

static void shop_buy(GameState* state) {
    SaveData* save = &state->save;
    ShopItem item = (ShopItem)state->shop_cursor;

    switch(item) {
    case ShopItemRod:
        if(save->rod_level >= MAX_ROD_LEVEL) return;
        if(save->coins >= game_shop_price(state, item)) {
            save->coins -= game_shop_price(state, item);
            save->rod_level++;
            state->save_dirty = true;
            queue_sfx(state, GameSfxBuy);
        } else {
            queue_sfx(state, GameSfxDenied);
        }
        break;
    case ShopItemLine:
        if(save->line_level >= MAX_LINE_LEVEL) return;
        if(save->coins >= game_shop_price(state, item)) {
            save->coins -= game_shop_price(state, item);
            save->line_level++;
            state->save_dirty = true;
            queue_sfx(state, GameSfxBuy);
        } else {
            queue_sfx(state, GameSfxDenied);
        }
        break;
    case ShopItemBait:
    default:
        if(save->bait_charges >= BAIT_MAX) return;
        if(save->coins >= BAIT_PRICE) {
            save->coins -= BAIT_PRICE;
            save->bait_charges = BAIT_MAX;
            state->save_dirty = true;
            queue_sfx(state, GameSfxBuy);
        } else {
            queue_sfx(state, GameSfxDenied);
        }
        break;
    }
}

// --- Updates ----------------------------------------------------------------

static void cast_update(GameState* state, int32_t dt) {
    // Only charges while OK is held down: power rises at a constant rate and
    // clamps at full pull. Releasing OK commits the cast (see play_on_key).
    if(!state->cast_charging) return;
    // power_milli is milli-units: rate (units/s) * dt (ms) is exact.
    state->power_milli += POWER_SPEED_PER_S * dt;
    if(state->power_milli >= POWER_MAX * MILLI) {
        state->power_milli = POWER_MAX * MILLI;
    }
}

static void wait_update(GameState* state, int32_t dt) {
    state->wait_ms += dt;
    state->lure_age_ms += dt;

    if(state->nibble_anim_ms > 0) {
        state->nibble_anim_ms -= dt;
        if(state->nibble_anim_ms < 0) state->nibble_anim_ms = 0;
    }
    if(state->nibble_window_ms > 0) {
        state->nibble_window_ms -= dt;
        if(state->nibble_window_ms < 0) state->nibble_window_ms = 0;
    }

    if(state->biting) {
        state->bite_age_ms += dt;
        state->bite_window_ms -= dt;
        if(state->bite_window_ms <= 0) {
            // Missed the strike: the fish leaves, no penalty, next bite soon.
            schedule_bite(state, false);
            state->wait_delay_ms = 1500 + (int32_t)(rng_next(state) % 1500u);
            state->nibbles_left = 0;
            state->nibble_timer_ms = 0;
        }
        return;
    }

    if(state->quiet_mode) {
        if(state->wait_ms >= state->wait_delay_ms) {
            schedule_bite(state, false);
        }
        return;
    }

    if(state->nibbles_left > 0) {
        state->nibble_timer_ms -= dt;
        if(state->nibble_timer_ms <= 0) {
            state->nibbles_left--;
            state->nibble_anim_ms = 300;
            state->nibble_window_ms = 300;
            state->nibble_timer_ms = state->nibble_gap_ms;
            queue_sfx(state, GameSfxNibble);
        }
    }

    if(state->wait_ms >= state->wait_delay_ms) {
        state->biting = true;
        // The species is decided at the bite: the fish that swims in is
        // anonymous, so there is nothing to cherry-pick before it commits.
        state->wait_fish_index = select_fish(state);
        state->bite_age_ms = 0;
        state->bite_window_ms = 1100 + 150 * ((int32_t)state->save.rod_level - 1);
        state->nibble_anim_ms = 0;
        state->nibble_window_ms = 0;
        queue_sfx(state, GameSfxBite);
    }
}

static void fight_update(GameState* state, int32_t dt) {
    const SpeciesInfo* fish = &SPECIES[state->fish_index];

    // Telegraph the next run a little before it starts.
    if(state->bursts_left > 0 && !state->bursting && !state->telegraph_cued &&
       state->burst_phase_ms >= state->burst_period_ms - THRASH_WARN_MS) {
        state->telegraph_cued = true;
        if(fish->rarity >= RarityRare) {
            queue_sfx(state, GameSfxThrash);
        }
    }

    bool tired = state->bursts_left == 0;
    int32_t hold_rate = tired ? TIRED_HOLD_RATE : HOLD_TENSION_RATE;

    if(state->bursting) {
        // The fish bolts: it pulls line off the reel. Holding through the run
        // spikes tension (reel drag + fish pull) and the fish strips even more
        // line; letting go lets it run but keeps the line intact.
        state->burst_phase_ms += dt;
        if(state->holding) {
            state->tension_milli += (hold_rate + state->burst_strength) * dt;
            state->distance_milli += (RUN_HOLD_PULL_BASE + state->burst_strength / 10) * dt;
        } else {
            state->tension_milli -= RELEASE_TENSION_DECAY * dt;
            state->distance_milli += RUN_FREE_DISTANCE_RATE * dt;
        }
        if(state->burst_phase_ms >= state->burst_len_ms) {
            state->bursting = false;
            state->burst_phase_ms = 0;
            if(state->bursts_left > 0) state->bursts_left--;
            state->stamina = state->bursts_total > 0
                                 ? (int32_t)state->bursts_left * 1000 / state->bursts_total
                                 : 0;
            state->burst_period_ms = jittered(fish->burst_period_ms, state);
            state->burst_len_ms = jittered(fish->burst_len_ms, state);
            state->telegraph_cued = false;
        }
    } else {
        state->burst_phase_ms += dt;
        if(state->holding) {
            state->tension_milli += hold_rate * dt;
            state->distance_milli -= current_reel_speed(state) * dt;
        } else {
            state->tension_milli -= RELEASE_TENSION_DECAY * dt;
            state->distance_milli += CALM_RELEASE_DISTANCE_RATE * dt;
        }
        if(state->bursts_left > 0 && state->burst_phase_ms >= state->burst_period_ms) {
            state->bursting = true;
            state->burst_phase_ms = 0;
        }
    }

    if(state->tension_milli < 0) state->tension_milli = 0;
    if(state->tension_milli > 1000 * MILLI) state->tension_milli = 1000 * MILLI;
    if(state->distance_milli < 0) state->distance_milli = 0;
    if(state->distance_milli > 1000 * MILLI) state->distance_milli = 1000 * MILLI;

    if(state->distance_milli <= 0) {
        land_fish(state);
        return;
    }

    if(state->tension_milli >= game_snap_at(state) * MILLI) {
        state->snap_hold_ms += dt;
        if(state->snap_hold_ms >= SNAP_HOLD_MS) {
            lose_fish(state, ResultSnap);
            return;
        }
    } else {
        state->snap_hold_ms = 0;
    }

    if(state->tension_milli < SLACK_TENSION * MILLI) {
        state->slack_ms += dt;
        if(state->slack_ms >= SLACK_MS) {
            lose_fish(state, ResultSlack);
            return;
        }
    } else {
        state->slack_ms = 0;
    }
}

// One fixed 5 ms simulation step. Rates are applied in milli-units so nothing
// is rounded away regardless of the frame dt the caller delivers.
static void sim_step(GameState* state, int32_t dt) {
    switch(state->screen) {
    case ScreenCast:
        cast_update(state, dt);
        break;
    case ScreenWait:
        wait_update(state, dt);
        break;
    case ScreenFight:
        fight_update(state, dt);
        break;
    case ScreenResult:
        state->result_age_ms += dt;
        break;
    case ScreenSummary:
        state->summary_age_ms += dt;
        break;
    default:
        break;
    }
}

void game_update(GameState* state, uint32_t dt_ms) {
    if(dt_ms == 0) return;
    if(dt_ms > MAX_STEP_MS) dt_ms = MAX_STEP_MS;
    state->now_ms += dt_ms;

    if(state->paused) return;
    state->step_accum_ms += (int32_t)dt_ms;
    while(state->step_accum_ms >= SIM_STEP_MS) {
        state->step_accum_ms -= SIM_STEP_MS;
        sim_step(state, SIM_STEP_MS);
    }
}

uint32_t game_take_sfx(GameState* state) {
    uint32_t sfx = state->pending_sfx;
    state->pending_sfx = 0;
    return sfx;
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

static void dock_on_key(GameState* state, InputKey key) {
    switch(key) {
    case InputKeyLeft:
        state->dock_tab = (uint8_t)((state->dock_tab + DockTabCount - 1) % DockTabCount);
        break;
    case InputKeyRight:
        state->dock_tab = (uint8_t)((state->dock_tab + 1) % DockTabCount);
        break;
    case InputKeyUp:
        if(state->dock_tab == DockTabShop && state->shop_cursor > 0) {
            state->shop_cursor--;
        } else if(state->dock_tab == DockTabLog && state->log_cursor > 0) {
            state->log_cursor--;
        }
        break;
    case InputKeyDown:
        if(state->dock_tab == DockTabShop && state->shop_cursor + 1 < ShopItemCount) {
            state->shop_cursor++;
        } else if(state->dock_tab == DockTabLog && (int32_t)state->log_cursor + 1 < (int32_t)SPECIES_COUNT) {
            state->log_cursor++;
        }
        break;
    case InputKeyOk:
        if(state->dock_tab == DockTabCast) {
            start_trip(state);
        } else if(state->dock_tab == DockTabShop) {
            shop_buy(state);
        }
        break;
    case InputKeyBack:
        state->screen = ScreenModeSelect;
        break;
    default:
        break;
    }
}

static void pause_on_key(GameState* state, InputKey key) {
    switch(key) {
    case InputKeyUp:
        state->pause_cursor = (uint8_t)((state->pause_cursor + PauseCount - 1) % PauseCount);
        break;
    case InputKeyDown:
        state->pause_cursor = (uint8_t)((state->pause_cursor + 1) % PauseCount);
        break;
    case InputKeyOk:
        if(state->pause_cursor == PauseResume) {
            state->paused = false;
        } else if(state->pause_cursor == PauseSound) {
            state->save.sound_on = state->save.sound_on ? 0 : 1;
            state->save_dirty = true;
            if(state->save.sound_on) queue_sfx(state, GameSfxUi);
        } else if(state->pause_cursor == PauseQuit) {
            state->paused = false;
            state->holding = false;
            state->cast_charging = false;
            state->power_milli = 0;
            state->dock_tab = DockTabCast;
            state->screen = ScreenDock;
        }
        break;
    case InputKeyBack:
        state->paused = false;
        break;
    default:
        break;
    }
}

static void play_on_key(GameState* state, InputKey key, bool pressed) {
    switch(state->screen) {
    case ScreenCast:
        if(key == InputKeyOk) {
            if(pressed) {
                // Start (or restart) the pull-back; a repeated press mid-pull
                // does not reset the charge.
                if(!state->cast_charging) {
                    state->cast_charging = true;
                    state->power_milli = 0;
                }
            } else if(state->cast_charging) {
                // Release casts with whatever power has been loaded.
                state->cast_charging = false;
                lock_cast(state);
            }
        }
        break;
    case ScreenWait:
        if(pressed && key == InputKeyOk) wait_on_ok(state);
        break;
    case ScreenFight:
        if(key == InputKeyOk) state->holding = pressed;
        break;
    default:
        break;
    }
}

bool game_on_input(GameState* state, InputKey key, bool pressed) {
    switch(state->screen) {
    case ScreenTitle:
        if(!pressed) return false;
        if(key == InputKeyBack) return true;
        if(key == InputKeyOk) {
            state->screen = ScreenModeSelect;
            queue_sfx(state, GameSfxUi);
        }
        return false;

    case ScreenModeSelect:
        if(pressed) {
            if(key == InputKeyBack) {
                state->screen = ScreenTitle;
            } else if(key == InputKeyLeft) {
                state->mode_index = (uint8_t)((state->mode_index + MODE_COUNT - 1) % MODE_COUNT);
            } else if(key == InputKeyRight) {
                state->mode_index = (uint8_t)((state->mode_index + 1) % MODE_COUNT);
            } else if(key == InputKeyOk) {
                if(MODES[state->mode_index].available) {
                    state->screen = ScreenDock;
                    state->dock_tab = DockTabCast;
                    queue_sfx(state, GameSfxUi);
                } else {
                    queue_sfx(state, GameSfxDenied);
                }
            }
        }
        return false;

    case ScreenDock:
        if(pressed) dock_on_key(state, key);
        return false;

    case ScreenCast:
    case ScreenWait:
    case ScreenFight:
        if(state->paused) {
            if(pressed) pause_on_key(state, key);
            return false;
        }
        if(pressed && key == InputKeyBack) {
            state->paused = true;
            state->pause_cursor = PauseResume;
            state->holding = false;
            // Pausing cancels any cast pull: resuming returns to the cast
            // screen with the rod forward and the charge reset.
            state->cast_charging = false;
            state->power_milli = 0;
            return false;
        }
        play_on_key(state, key, pressed);
        return false;

    case ScreenResult:
        if(pressed && key == InputKeyOk && state->result_age_ms >= RESULT_MIN_AGE_MS) {
            result_continue(state);
        }
        return false;

    case ScreenSummary:
        if(pressed && key == InputKeyOk && state->summary_age_ms >= SUMMARY_MIN_AGE_MS) {
            start_trip(state);
        } else if(pressed && key == InputKeyBack) {
            state->dock_tab = DockTabCast;
            state->screen = ScreenDock;
        }
        return false;
    }
    return false;
}

