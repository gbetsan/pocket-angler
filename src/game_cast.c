// Pocket Angler - cast charging, lure flight/sinking, paying out line and the
// retrieve back to the rod, plus the cast/lure accessors the renderer reads.

#include "game_internal.h"

// ---------------------------------------------------------------------------
// Tunables
// ---------------------------------------------------------------------------

#define POWER_SPEED_PER_S 900 // 0 -> 1000 in ~1.1 s (full pull)
#define SWEET_TOLERANCE 70

// The lure lands a bit right of the rod tip; more power = farther out.
#define CAST_X_MIN 44
#define CAST_X_SPAN 60
#define SINK_PX_PER_S 16 // how fast the lure sinks toward the cast depth
#define PAYOUT_SINK_PX_PER_S 18 // how fast it sinks when the line is released

// Reeling the lure back to the rod (required before the next cast).
#define RETRIEVE_REEL_PX_PER_S 42
#define RETRIEVE_PAYOUT_PX_PER_S 34

// ---------------------------------------------------------------------------
// Accessors
// ---------------------------------------------------------------------------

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
// Casting / lure / retrieve updates
// ---------------------------------------------------------------------------

// Lure physics (sinking, paying out line).
void lure_update(GameState* state, int32_t dt) {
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

void cast_update(GameState* state, int32_t dt) {
    // Only charges while OK is held down: power rises at a constant rate and
    // clamps at full pull. Releasing OK commits the cast (see play_on_key in
    // game.c).
    if(!state->cast_charging) return;
    // power_milli is milli-units: rate (units/s) * dt (ms) is exact.
    state->power_milli += POWER_SPEED_PER_S * dt;
    if(state->power_milli >= POWER_MAX * MILLI) {
        state->power_milli = POWER_MAX * MILLI;
    }
}

void cast_lock(GameState* state) {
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

void retrieve_update(GameState* state, int32_t dt) {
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
