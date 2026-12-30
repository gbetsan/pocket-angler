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

#define POWER_SPEED_PER_S 900 // 0 -> 1000 in ~1.1 s (full pull)
#define SWEET_TOLERANCE 70

// The lure lands a bit right of the rod tip; more power = farther out.
#define CAST_X_MIN 44
#define CAST_X_SPAN 60
#define SINK_PX_PER_S 16 // how fast the lure sinks toward the cast depth
#define PAYOUT_SINK_PX_PER_S 18 // how fast it sinks when the line is released

#define STRIKE_LOCKOUT_MS 120
#define RESULT_MIN_AGE_MS 350
#define SUMMARY_MIN_AGE_MS 400
#define SPOOK_QUIET_MS 2500

// Reeling the lure back to the rod (required before the next cast).
#define RETRIEVE_REEL_PX_PER_S 42
#define RETRIEVE_PAYOUT_PX_PER_S 34

// Fish behaviour.
#define FISH_NOTICE_DX 60 // horizontal detection range (px from the fish center)
#define FISH_NOTICE_DY 16 // depth tolerance (px)
#define FISH_APPROACH_SPEED 26 // px/s swimming to the lure
#define FISH_LEAVE_SPEED 28 // px/s bolting away
#define FISH_NUDGE_SPEED 40 // px/s moving in to nibble
#define FISH_BACKOFF_SPEED 18 // px/s backing off between nibbles
#define FISH_HOVER_OFFSET 10 // center offset from the lure while hovering (px)
#define FISH_NIBBLE_OFFSET 5 // center offset while nibbling / biting (px)
#define FISH_COOLDOWN_MS 900 // ignore time after losing interest
#define FISH_LEAVE_COOLDOWN_MS 2200

// Tension fight (hold OK to reel, release on THRASH; Down gives line).
#define FIGHT_START_TENSION 350
#define HOLD_TENSION_RATE 300 // units per second while OK is held (calm water)
#define TIRED_HOLD_RATE 230 // holding rate once the fish has spent its runs
#define RELEASE_TENSION_DECAY 420 // units per second while OK is released
#define GIVE_LINE_TENSION_DECAY 200 // extra decay/s while Down (release line) is held
#define GIVE_LINE_DISTANCE_RATE 80 // distance given/s while Down is held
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

// Habitat boxes: where a lure has to be presented for a zone's species to be
// interested. Casting near lands in the shallow/near box, a mid cast in the
// mid box and a far cast in the deep/far box; paying out line sinks the lure
// from one box into the next (near -> mid, mid -> far).
typedef struct {
    int16_t x0, x1; // horizontal range of the lure (px)
    int16_t y0, y1; // lure depth range (px below the waterline)
} Habitat;
static const Habitat HABITATS[3] = {
    {40, 70, 22, 36}, // near: shallow, close to the boat (MINNOW, PERCH)
    {54, 92, 34, 51}, // mid: mid-depth (PERCH, BREAM, PIKE)
    {74, 122, 39, 51}, // far: deep / out from the boat (PIKE, CATFISH, CARP)
};

// Depth bands (fish center y, px) that cruising fish of each zone swim in.
static const int16_t ZONE_CY_MIN[3] = {26, 36, 41};
static const int16_t ZONE_CY_MAX[3] = {33, 46, 49};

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

static int32_t abs_i(int32_t v) {
    return v < 0 ? -v : v;
}

// Move (*x, *y) toward (tx, ty) by at most `step` milli-px along the
// dominant axis. Returns true once the target is reached.
static bool move_toward(int32_t* x, int32_t* y, int32_t tx, int32_t ty, int32_t step) {
    int32_t dx = tx - *x;
    int32_t dy = ty - *y;
    int32_t ax = abs_i(dx);
    int32_t ay = abs_i(dy);
    int32_t m = ax > ay ? ax : ay;
    if(m <= step) {
        *x = tx;
        *y = ty;
        return true;
    }
    *x += (dx * step) / m;
    *y += (dy * step) / m;
    return false;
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

int32_t game_lure_x(const GameState* state) {
    if(state->screen == ScreenRetrieve) {
        int32_t x = (state->ret_x_milli + 500) / MILLI;
        if(x < 0) x = 0;
        if(x > 127) x = 127;
        return x;
    }
    return state->float_x;
}

// Current lure depth in px: on the waterline while flying, the simulated
// depth while fishing (sinking / paid out) and along the retrieve path back
// to the rod.
int32_t game_lure_y(const GameState* state) {
    if(state->screen == ScreenRetrieve) {
        int32_t y = (state->lure_y_milli + 500) / MILLI;
        if(y < WATER_Y) y = WATER_Y;
        if(y > LURE_Y_MAX) y = LURE_Y_MAX;
        return y;
    }
    if(state->lure_age_ms <= CAST_FLIGHT_MS) return WATER_Y;
    int32_t y = (state->lure_y_milli + 500) / MILLI;
    if(y < WATER_Y) y = WATER_Y;
    if(y > LURE_Y_MAX) y = LURE_Y_MAX;
    return y;
}

uint8_t game_cast_number(const GameState* state) {
    int32_t n;
    if(state->screen == ScreenCast || state->screen == ScreenDock ||
       state->screen == ScreenTitle) {
        n = (int32_t)TRIP_CASTS - (int32_t)state->casts_left + 1; // next cast to make
    } else {
        n = (int32_t)TRIP_CASTS - (int32_t)state->casts_left; // cast in progress
    }
    if(n < 1) n = 1;
    if(n > (int32_t)TRIP_CASTS) n = (int32_t)TRIP_CASTS;
    return (uint8_t)n;
}

// ---------------------------------------------------------------------------
// Fish population
// ---------------------------------------------------------------------------

static int32_t fish_bob_milli(const Fish* f) {
    int32_t ph = f->bob_phase % 2000;
    if(ph < 0) ph += 2000;
    int32_t tri = ph < 1000 ? (ph - 1000) : (1000 - ph); // -1000..1000
    return tri * 2; // +/- 2 px
}

static uint8_t pick_species_for_zone(GameState* state, uint8_t zone) {
    uint32_t total = 0;
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        if(SPECIES[i].zone_mask & (1u << zone)) total += RARITY_WEIGHT[SPECIES[i].rarity];
    }
    if(total == 0) return 0;
    uint32_t roll = rng_next(state) % total;
    uint8_t last = 0;
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        if(!(SPECIES[i].zone_mask & (1u << zone))) continue;
        last = i;
        uint32_t w = RARITY_WEIGHT[SPECIES[i].rarity];
        if(roll < w) return i;
        roll -= w;
    }
    return last;
}

// Fill one slot with a fresh fish. With at_edge the fish enters from the left
// or right edge of the screen; otherwise it is placed somewhere in the tank
// (used for the initial population when a fresh game starts).
static void fish_spawn(GameState* state, Fish* f, bool at_edge, bool bias_zone) {
    uint8_t zone = (uint8_t)(rng_next(state) % 3u);
    if(bias_zone && state->cast_zone < 3 && (rng_next(state) % 100u) < 55u) {
        zone = state->cast_zone;
    }
    uint8_t species = pick_species_for_zone(state, zone);
    const SpeciesInfo* sp = &SPECIES[species];

    memset(f, 0, sizeof(*f));
    f->active = 1;
    f->species = species;
    f->state = FishCruise;
    f->zone = zone;
    f->cm = (uint16_t)(sp->min_cm +
                       (rng_next(state) % (uint32_t)(sp->max_cm - sp->min_cm + 1)));
    f->speed = (uint16_t)(8u + rng_next(state) % 7u); // 8..14 px/s
    int32_t cy = ZONE_CY_MIN[zone] +
                 (int32_t)(rng_next(state) % (uint32_t)(ZONE_CY_MAX[zone] - ZONE_CY_MIN[zone] + 1));
    f->home_y_milli = cy * MILLI;
    f->bob_phase = (int32_t)(rng_next(state) % 2000u);
    f->y_milli = f->home_y_milli + fish_bob_milli(f);
    f->nibbles_left = -1;
    if(at_edge) {
        if(rng_next(state) & 1u) {
            f->x_milli = -10 * MILLI;
            f->dir = 1;
        } else {
            f->x_milli = 138 * MILLI;
            f->dir = -1;
        }
    } else {
        f->x_milli = (12 + (int32_t)(rng_next(state) % 104u)) * MILLI;
        f->dir = (rng_next(state) & 1u) ? 1 : -1;
    }
}

static void fish_populate(GameState* state) {
    for(uint8_t i = 0; i < MAX_FISH; i++) {
        fish_spawn(state, &state->fish[i], false, false);
    }
}

static bool trip_in_progress(const GameState* state) {
    switch(state->screen) {
    case ScreenCast:
    case ScreenWait:
    case ScreenFight:
    case ScreenRetrieve:
    case ScreenResult:
        return true;
    default:
        return false;
    }
}

static void fish_respawn_incoming(GameState* state, Fish* f) {
    fish_spawn(state, f, true, trip_in_progress(state));
}

static void fish_cancel_focus(GameState* state) {
    state->biting = false;
    state->bite_age_ms = 0;
    state->bite_window_ms = 0;
    state->nibble_anim_ms = 0;
    state->nibble_window_ms = 0;
}

static void fish_go_leaving(GameState* state, Fish* f, int32_t timer_ms) {
    f->state = FishLeaving;
    f->dir = (f->x_milli >= state->float_x * MILLI) ? 1 : -1; // flee away from the lure
    f->timer_ms = timer_ms;
    f->nibbles_left = -1;
    f->cooldown_ms = FISH_LEAVE_COOLDOWN_MS;
}

static void fish_abort_focus(GameState* state, Fish* f, bool flee) {
    if(flee) {
        fish_go_leaving(state, f, 1400 + (int32_t)(rng_next(state) % 600u));
    } else {
        f->state = FishCruise;
        f->nibbles_left = -1;
        f->home_y_milli = f->y_milli - fish_bob_milli(f); // carry on from where it is
        f->cooldown_ms = FISH_COOLDOWN_MS;
    }
    fish_cancel_focus(state);
}

static void fish_calm_down(GameState* state) {
    for(uint8_t i = 0; i < MAX_FISH; i++) {
        Fish* f = &state->fish[i];
        if(!f->active) continue;
        if(f->state == FishCruise || f->state == FishLeaving) continue;
        if(f->state == FishHooked) {
            // Leaving the water mid-fight (pause quit): the fish gets away.
            fish_go_leaving(state, f, 1200);
            continue;
        }
        f->state = FishCruise;
        f->nibbles_left = -1;
        f->home_y_milli = f->y_milli - fish_bob_milli(f);
        f->cooldown_ms = FISH_COOLDOWN_MS;
    }
    fish_cancel_focus(state);
}

static bool fish_is_focus(const Fish* f) {
    return f->state == FishInterested || f->state == FishApproach || f->state == FishHover ||
           f->state == FishBite;
}

static uint8_t lure_zone_bits(int32_t lx, int32_t ly) {
    uint8_t bits = 0;
    for(uint8_t z = 0; z < 3; z++) {
        if(lx >= HABITATS[z].x0 && lx <= HABITATS[z].x1 && ly >= HABITATS[z].y0 &&
           ly <= HABITATS[z].y1) {
            bits |= (uint8_t)(1u << z);
        }
    }
    return bits;
}

// Can this fish start paying attention to a lure at (lx, ly)?
static bool fish_can_notice(const GameState* state, const Fish* f, int32_t lx, int32_t ly) {
    const SpeciesInfo* sp = &SPECIES[f->species];
    if(state->easy_first && sp->rarity != RarityCommon) return false;
    if(sp->rarity == RarityLegendary && !state->cast_perfect) return false;
    if(!state->easy_first && !(sp->zone_mask & lure_zone_bits(lx, ly))) return false;
    int32_t cx = (f->x_milli + 500) / MILLI;
    int32_t cy = (f->y_milli + 500) / MILLI;
    return abs_i(cx - lx) <= FISH_NOTICE_DX && abs_i(cy - ly) <= FISH_NOTICE_DY;
}

// Once a fish is interested, it keeps coming as long as the lure stays in a
// habitat it likes (and the water is quiet).
static bool fish_keeps_interest(const GameState* state, const Fish* f, int32_t lx, int32_t ly) {
    if(state->quiet_ms > 0) return false;
    const SpeciesInfo* sp = &SPECIES[f->species];
    if(sp->rarity == RarityLegendary && !state->cast_perfect) return false;
    if(state->easy_first && sp->rarity != RarityCommon) return false;
    if(!state->easy_first && !(sp->zone_mask & lure_zone_bits(lx, ly))) return false;
    return true;
}

// Swim a cruising fish one step; a fish that leaves the screen is replaced by
// a new one entering from an edge.
static void fish_cruise_step(GameState* state, Fish* f, int32_t dt) {
    f->x_milli += f->dir * (int32_t)f->speed * dt; // px/s * ms = milli-px
    f->bob_phase += dt;
    if(f->bob_phase >= 2000) f->bob_phase -= 2000;
    f->y_milli = f->home_y_milli + fish_bob_milli(f);
    if(f->x_milli < -10 * MILLI || f->x_milli > 138 * MILLI) {
        fish_respawn_incoming(state, f);
    }
}

static void fish_update(GameState* state, int32_t dt) {
    bool waiting = state->screen == ScreenWait;
    int32_t lure_x = state->float_x;
    int32_t lure_y = (state->lure_y_milli + 500) / MILLI;
    bool lure_ready = waiting && state->lure_age_ms >= CAST_FLIGHT_MS && !state->biting &&
                      state->quiet_ms <= 0;
    bool lure_in_water = waiting && state->lure_age_ms >= CAST_FLIGHT_MS;

    bool has_focus = false;
    for(uint8_t i = 0; i < MAX_FISH; i++) {
        const Fish* f = &state->fish[i];
        if(f->active && fish_is_focus(f)) {
            has_focus = true;
            break;
        }
    }

    for(uint8_t i = 0; i < MAX_FISH; i++) {
        Fish* f = &state->fish[i];
        if(!f->active) continue;
        if(f->cooldown_ms > 0) f->cooldown_ms -= dt;

        switch((FishState)f->state) {
        case FishCruise:
            fish_cruise_step(state, f, dt);
            if(lure_ready && !has_focus && f->cooldown_ms <= 0 &&
               fish_can_notice(state, f, lure_x, lure_y)) {
                f->state = FishInterested;
                int32_t ms = 500 + (int32_t)(rng_next(state) % 250u);
                if(state->save.bait_charges > 0) ms -= 150;
                if(state->cast_perfect) ms -= 100;
                if(ms < 150) ms = 150;
                f->timer_ms = ms;
                f->dir = (f->x_milli < lure_x * MILLI) ? 1 : -1;
                f->nibbles_left = -1;
                has_focus = true;
            }
            break;

        case FishInterested:
            if(!lure_in_water || !fish_keeps_interest(state, f, lure_x, lure_y)) {
                fish_abort_focus(state, f, false);
                break;
            }
            f->dir = (f->x_milli < lure_x * MILLI) ? 1 : -1;
            f->timer_ms -= dt;
            if(f->timer_ms <= 0) {
                f->state = FishApproach;
                f->side = (f->x_milli >= lure_x * MILLI) ? 1 : -1;
                if(f->x_milli == lure_x * MILLI) f->side = (rng_next(state) & 1u) ? 1 : -1;
            }
            break;

        case FishApproach: {
            if(!lure_in_water || !fish_keeps_interest(state, f, lure_x, lure_y)) {
                fish_abort_focus(state, f, false);
                break;
            }
            int32_t tx = lure_x * MILLI + (int32_t)f->side * FISH_HOVER_OFFSET * MILLI;
            int32_t ty = lure_y * MILLI;
            f->dir = f->side > 0 ? -1 : 1;
            if(move_toward(&f->x_milli, &f->y_milli, tx, ty, FISH_APPROACH_SPEED * dt)) {
                f->state = FishHover;
                int32_t settle = 600 + (int32_t)(rng_next(state) % 400u);
                if(state->save.bait_charges > 0) settle -= 150;
                if(settle < 200) settle = 200;
                f->timer_ms = settle;
                f->nibbles_left = -1;
            }
            break;
        }

        case FishHover: {
            if(!lure_in_water || !fish_keeps_interest(state, f, lure_x, lure_y)) {
                fish_abort_focus(state, f, false);
                break;
            }
            f->dir = f->side > 0 ? -1 : 1;
            // Nudge in to touch the lure while a nibble is playing; once the
            // nibbles are used up the fish stays on the lure, ready to bite.
            bool touching =
                state->nibble_anim_ms > 0 || (f->timer_ms <= 0 && f->nibbles_left == 0);
            int32_t want_off = touching ? FISH_NIBBLE_OFFSET : FISH_HOVER_OFFSET;
            int32_t tx = lure_x * MILLI + (int32_t)f->side * want_off * MILLI;
            int32_t ty = lure_y * MILLI;
            int32_t speed = want_off <= FISH_NIBBLE_OFFSET ? FISH_NUDGE_SPEED : FISH_BACKOFF_SPEED;
            move_toward(&f->x_milli, &f->y_milli, tx, ty, speed * dt);

            if(f->timer_ms > 0) {
                // Settling beside the lure before the first nibble.
                f->timer_ms -= dt;
                if(f->timer_ms <= 0) {
                    int32_t n = (int32_t)(rng_next(state) % 3u); // 0..2 nibbles
                    f->nibbles_left = n;
                    f->nibble_gap_ms = 300 + (int32_t)(rng_next(state) % 250u);
                    f->nibble_timer_ms =
                        n > 0 ? (120 + (int32_t)(rng_next(state) % 180u))
                              : (280 + (int32_t)(rng_next(state) % 320u));
                }
            } else {
                // Nibbling, then the committed bite.
                f->nibble_timer_ms -= dt;
                if(f->nibble_timer_ms <= 0) {
                    if(f->nibbles_left > 0) {
                        f->nibbles_left--;
                        state->nibble_anim_ms = 300;
                        state->nibble_window_ms = 300;
                        f->nibble_timer_ms = f->nibbles_left > 0
                                                 ? f->nibble_gap_ms
                                                 : (260 + (int32_t)(rng_next(state) % 260u));
                        queue_sfx(state, GameSfxNibble);
                    } else {
                        f->state = FishBite;
                        state->biting = true;
                        state->bite_fish = i;
                        state->wait_fish_index = f->species;
                        state->bite_age_ms = 0;
                        state->bite_window_ms =
                            1100 + 150 * ((int32_t)state->save.rod_level - 1);
                        state->nibble_anim_ms = 0;
                        state->nibble_window_ms = 0;
                        queue_sfx(state, GameSfxBite);
                    }
                }
            }
            break;
        }

        case FishBite: {
            if(!waiting) {
                fish_abort_focus(state, f, false);
                break;
            }
            f->dir = f->side > 0 ? -1 : 1;
            int32_t tx = lure_x * MILLI + (int32_t)f->side * FISH_NIBBLE_OFFSET * MILLI;
            int32_t ty = lure_y * MILLI;
            move_toward(&f->x_milli, &f->y_milli, tx, ty, FISH_NUDGE_SPEED * dt);
            state->bite_age_ms += dt;
            state->bite_window_ms -= dt;
            if(state->bite_window_ms <= 0) {
                // Missed the strike: the fish leaves, no penalty.
                fish_cancel_focus(state);
                fish_go_leaving(state, f, 1500);
            }
            break;
        }

        case FishLeaving:
            f->x_milli += f->dir * FISH_LEAVE_SPEED * dt;
            f->timer_ms -= dt;
            if(f->x_milli < -10 * MILLI || f->x_milli > 138 * MILLI) {
                fish_respawn_incoming(state, f);
            } else if(f->timer_ms <= 0) {
                f->state = FishCruise;
                f->home_y_milli = f->y_milli - fish_bob_milli(f);
            }
            break;

        case FishHooked:
        default:
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// Lure physics (sinking, paying out line)
// ---------------------------------------------------------------------------

static void lure_update(GameState* state, int32_t dt) {
    if(state->lure_age_ms < CAST_FLIGHT_MS) return; // still flying to the water
    if(state->biting) return; // fish has it; hold the lure still
    if(state->pay_line) {
        int32_t max_milli = LURE_Y_MAX * MILLI;
        if(state->lure_y_milli < max_milli) {
            state->lure_y_milli += PAYOUT_SINK_PX_PER_S * dt;
            if(state->lure_y_milli > max_milli) state->lure_y_milli = max_milli;
        }
    } else {
        int32_t target = state->lure_depth_y * MILLI;
        if(state->lure_y_milli < target) {
            state->lure_y_milli += SINK_PX_PER_S * dt;
            if(state->lure_y_milli > target) state->lure_y_milli = target;
        }
    }
}

// ---------------------------------------------------------------------------
// Game flow
// ---------------------------------------------------------------------------

static void enter_cast(GameState* state);
static void enter_wait(GameState* state);
static void enter_retrieve(GameState* state);
static void advance_after_cast(GameState* state);

void game_init(GameState* state, uint32_t seed) {
    memset(state, 0, sizeof(*state));
    save_defaults(&state->save);
    state->rng = seed != 0 ? seed : 0x9E3779B9u;
    state->screen = ScreenTitle;
    state->mode_index = 0;
    state->dock_tab = DockTabCast;
    state->casts_left = TRIP_CASTS;
    state->cast_charging = false;
    fish_populate(state);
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
    state->pay_line = false;
    fish_calm_down(state);
    enter_cast(state);
}

static void enter_cast(GameState* state) {
    state->screen = ScreenCast;
    state->power_milli = 0;
    state->cast_charging = false; // OK must be pressed fresh to start a pull
    state->paused = false;
    state->holding = false;
    state->pay_line = false;
    state->biting = false;
    state->quiet_ms = 0;
    state->nibble_anim_ms = 0;
    state->nibble_window_ms = 0;
    fish_calm_down(state);
}

static void enter_wait(GameState* state) {
    state->screen = ScreenWait;
    state->paused = false;
    state->holding = false;
    state->biting = false;
    state->bite_age_ms = 0;
    state->bite_window_ms = 0;
    state->nibble_anim_ms = 0;
    state->nibble_window_ms = 0;
    state->quiet_ms = 0;
    fish_calm_down(state);
}

static void enter_retrieve(GameState* state) {
    state->screen = ScreenRetrieve;
    state->paused = false;
    state->holding = false;
    state->pay_line = false;
    state->cast_charging = false;
    state->power_milli = 0;
    state->quiet_ms = 0;
    state->ret_x_milli = state->float_x * MILLI;
    state->ret_y0_milli = state->lure_y_milli;
    fish_calm_down(state);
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
    if(state->casts_left > 0) state->casts_left--; // the cast is spent as it leaves
    state->float_x = game_cast_x(state);
    state->lure_depth_y = LURE_DEPTH_MIN + (p * LURE_DEPTH_SPAN) / POWER_MAX;
    state->lure_y_milli = WATER_Y * MILLI;
    state->lure_age_ms = 0;
    state->ret_x_milli = state->float_x * MILLI;
    state->ret_y0_milli = state->lure_depth_y * MILLI;
    state->bite_fish = 0;
    state->wait_fish_index = 0;
    queue_sfx(state, GameSfxCast);
    if(state->cast_perfect) queue_sfx(state, GameSfxPerfect);
    enter_wait(state);
}

static int32_t jittered(int32_t base, GameState* state) {
    int32_t spread = base / 4 + 1;
    return base - base / 8 + (int32_t)(rng_next(state) % (uint32_t)spread);
}

static void hook_fish(GameState* state) {
    if(state->bite_fish >= MAX_FISH) return;
    Fish* f = &state->fish[state->bite_fish];
    if(!f->active || f->state != FishBite) return;
    const SpeciesInfo* fish = &SPECIES[f->species];
    f->state = FishHooked;

    state->fish_index = f->species;
    state->fish_cm = f->cm;
    // Freeze the lure depth the fish took as the fight's starting depth.
    int32_t depth = (state->lure_y_milli + 500) / MILLI;
    if(depth < WATER_Y + 4) depth = WATER_Y + 4;
    if(depth > LURE_Y_MAX) depth = LURE_Y_MAX;
    state->lure_depth_y = depth;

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
    state->holding = true; // the strike press may still be held down
    state->pay_line = false;
    state->biting = false;
    state->nibble_anim_ms = 0;
    state->nibble_window_ms = 0;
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
    state->holding = false;
    state->pay_line = false;
    state->biting = false;
    state->nibble_anim_ms = 0;
    state->nibble_window_ms = 0;
    state->result_age_ms = 0;
    state->screen = ScreenResult;
    fish_calm_down(state);
}

static void lose_fish(GameState* state, ResultKind kind) {
    state->result_kind = kind;
    state->result_fish = state->fish_index;
    state->result_cm = state->fish_cm;
    state->result_coins = 0;
    state->result_new_species = false;
    state->result_perfect = state->cast_perfect;
    if(state->bite_fish < MAX_FISH) {
        Fish* f = &state->fish[state->bite_fish];
        if(f->active && f->state == FishHooked) {
            fish_go_leaving(state, f, 1800);
        }
    }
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

    // The caught fish leaves the tank; a fresh one is already swimming in
    // from an edge to take its place.
    if(state->bite_fish < MAX_FISH) {
        Fish* f = &state->fish[state->bite_fish];
        if(f->active) fish_respawn_incoming(state, f);
    }

    bool special = new_species || fish->rarity >= RarityLegendary;
    queue_sfx(state, special ? GameSfxSpecial : GameSfxLanded);
    finish_cast(state);
}

// Called once the lure is back at the rod (or when the trip is over).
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
    enter_retrieve(state); // the lure is still out: reel it back before casting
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
        // Struck too early: the fish is spooked and bolts, the spot goes
        // quiet, and the bait charge is deducted (persisted at the next save).
        if(state->save.bait_charges > 0) {
            state->save.bait_charges--;
        }
        bool spooked = false;
        for(uint8_t i = 0; i < MAX_FISH; i++) {
            Fish* f = &state->fish[i];
            if(f->active && fish_is_focus(f)) {
                fish_go_leaving(state, f, 1500 + (int32_t)(rng_next(state) % 600u));
                spooked = true;
            }
        }
        if(spooked) state->quiet_ms = SPOOK_QUIET_MS;
        fish_cancel_focus(state);
        return;
    }
    // Early reel-in: the lure heads back to the rod. The cast was already
    // spent when it left the rod, and the lure has to come all the way in
    // before the next cast can start.
    queue_sfx(state, GameSfxUi);
    enter_retrieve(state);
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
    state->lure_age_ms += dt;

    if(state->nibble_anim_ms > 0) {
        state->nibble_anim_ms -= dt;
        if(state->nibble_anim_ms < 0) state->nibble_anim_ms = 0;
    }
    if(state->nibble_window_ms > 0) {
        state->nibble_window_ms -= dt;
        if(state->nibble_window_ms < 0) state->nibble_window_ms = 0;
    }
    if(state->quiet_ms > 0) {
        state->quiet_ms -= dt;
        if(state->quiet_ms < 0) state->quiet_ms = 0;
    }

    lure_update(state, dt);
    fish_update(state, dt);
}

static void retrieve_update(GameState* state, int32_t dt) {
    if(state->pay_line) {
        // Release the line: the lure sinks back to where it was fishing.
        int32_t tx = state->float_x * MILLI;
        int32_t ty = state->ret_y0_milli;
        if(move_toward(&state->ret_x_milli, &state->lure_y_milli, tx, ty,
                       RETRIEVE_PAYOUT_PX_PER_S * dt)) {
            enter_wait(state); // back in the water: this cast continues
        }
        return;
    }
    if(state->holding) {
        // Reel in: the lure rises along the line to the rod tip.
        int32_t tx = ROD_TIP_X * MILLI;
        int32_t ty = WATER_Y * MILLI;
        if(move_toward(&state->ret_x_milli, &state->lure_y_milli, tx, ty,
                       RETRIEVE_REEL_PX_PER_S * dt)) {
            state->holding = false;
            state->pay_line = false;
            advance_after_cast(state); // lure back at the rod: next cast or summary
        }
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
    // Down (release the line) lets the fish have line: tension drops fast at
    // the cost of distance. It takes priority over holding OK.
    bool give_line = state->pay_line;
    bool holding = state->holding && !give_line;

    if(state->bursting) {
        // The fish bolts: it pulls line off the reel. Holding through the run
        // spikes tension (reel drag + fish pull) and the fish strips even more
        // line; letting go lets it run but keeps the line intact.
        state->burst_phase_ms += dt;
        if(give_line) {
            state->tension_milli -= (RELEASE_TENSION_DECAY + GIVE_LINE_TENSION_DECAY) * dt;
            state->distance_milli += GIVE_LINE_DISTANCE_RATE * dt;
        } else if(holding) {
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
        if(give_line) {
            state->tension_milli -= (RELEASE_TENSION_DECAY + GIVE_LINE_TENSION_DECAY) * dt;
            state->distance_milli += GIVE_LINE_DISTANCE_RATE * dt;
        } else if(holding) {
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
    if(state->screen != ScreenWait) fish_update(state, dt);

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
    case ScreenRetrieve:
        retrieve_update(state, dt);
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
            state->pay_line = false;
            state->cast_charging = false;
            state->power_milli = 0;
            fish_calm_down(state);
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
        if(key == InputKeyOk && pressed) {
            wait_on_ok(state);
        } else if(key == InputKeyDown) {
            state->pay_line = pressed; // release the line: lure sinks deeper
        }
        break;
    case ScreenFight:
        if(key == InputKeyOk) {
            state->holding = pressed;
        } else if(key == InputKeyDown) {
            state->pay_line = pressed; // release the line: give the fish line
        }
        break;
    case ScreenRetrieve:
        if(key == InputKeyOk) {
            state->holding = pressed; // reel the lure back to the rod
        } else if(key == InputKeyDown) {
            state->pay_line = pressed; // release the line back into the water
        }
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
    case ScreenRetrieve:
        if(state->paused) {
            if(pressed) pause_on_key(state, key);
            return false;
        }
        if(pressed && key == InputKeyBack) {
            state->paused = true;
            state->pause_cursor = PauseResume;
            state->holding = false;
            state->pay_line = false;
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