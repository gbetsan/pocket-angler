// Pocket Angler - init, screen transitions and the fixed-step simulation loop.
//
// No furi/storage dependencies: only Canvas typedefs + InputKey from the
// SDK headers. The rest of the logic lives in dedicated modules:
//   data.c    species / mode / habitat tables + lookup accessors
//   cast.c    cast charging, lure physics, retrieve, cast/lure accessors
//   fish.c    the swimming fish population and species rolls
//   fight.c   hooking, tension fight, landing / losing a fish
//   line.c    the fishing line rope simulation
//   save.c    save file defaults / serialize / parse
//   util.c    rng / sound cue latch / integer helpers
//   input.c   per-screen input handling (dock, pause, play keys)
//   shop.c    shop pricing and purchases
// Rendering lives in render/, persistence in save.c.

#include "game.h"
#include "game_internal.h"

#include <string.h>

// ---------------------------------------------------------------------------
// Tunables
// ---------------------------------------------------------------------------

#define MAX_STEP_MS 100
#define SIM_STEP_MS 5 // fixed simulation step; all rates are milli-units per step

// ---------------------------------------------------------------------------
// Init and screen transitions
// ---------------------------------------------------------------------------

static void enter_cast(GameState* state);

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

void start_trip(GameState* state) {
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

void enter_wait(GameState* state) {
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
    line_reset(state); // rope laid straight from the rod tip to the lure
}

void enter_retrieve(GameState* state) {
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
    line_reset(state);
}

// Called once the lure is back at the rod (or when the trip is over).
void advance_after_cast(GameState* state) {
    if(state->casts_left == 0) {
        state->trip_new_best = state->trip_score > state->save.best_trip;
        if(state->trip_new_best) {
            state->save.best_trip = state->trip_score;
        }
        // Trip end is a real save point: total_casts and any bait spent during
        // the trip must be persisted even when the trip set no new best score.
        state->save_dirty = true;
        state->summary_age_ms = 0;
        state->screen = ScreenSummary;
    } else {
        enter_cast(state);
    }
}

void result_continue(GameState* state) {
    if(state->result_kind == ResultCaught) {
        // The fish is landed at the boat, so the lure came in with it: the cast
        // is over and the rod resets for the next cast (or the trip summary).
        advance_after_cast(state);
    } else {
        enter_retrieve(state); // the lure is still out: reel it back before casting
    }
}

// ---------------------------------------------------------------------------
// Updates
// ---------------------------------------------------------------------------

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
    // The rope follows whatever moved this step (lure, fish, rod line-out).
    line_update(state, dt);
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
