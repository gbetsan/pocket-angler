// Pocket Angler - no-Down-tap equivalence harness (base vs jig worktree).
//
// The jig adds four GameState members right after pay_line, so a raw
// sizeof(GameState) byte hash can no longer be compared between the base
// commit (1e6e502) and this branch. This driver hashes every GameState field
// that exists on both sides (everything except the jig block) plus the public
// accessors, and counts rng_next() calls with -Wl,--wrap=rng_next. It is
// compiled unchanged against the base sources and against the working tree and
// the two outputs must be byte-identical: the script never presses Down in the
// wait, so the jig code must not change a single bit of the simulation, and it
// must not burn a single rng_next() (the fish stream stays bit-identical).
//
// Build (same command against both source trees):
//   clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I emu/include \
//     tools/jig-equivalence.c src/game/game.c src/game/cast.c src/game/data.c \
//     src/game/fight.c src/game/fish.c src/game/line.c src/game/util.c \
//     src/game/save.c -Wl,--wrap=rng_next -o /tmp/jig-eq && /tmp/jig-eq
#include "game.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------
// rng_next() call counter
// ---------------------------------------------------------------------------

uint32_t __real_rng_next(GameState* state);
static unsigned long g_rng_calls;
uint32_t __wrap_rng_next(GameState* state) {
    g_rng_calls++;
    return __real_rng_next(state);
}

// ---------------------------------------------------------------------------
// Field-by-field digest (only fields common to base and the jig branch)
// ---------------------------------------------------------------------------

static uint64_t hash_bytes(uint64_t h, const void* data, size_t len) {
    const uint8_t* p = (const uint8_t*)data;
    for(size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 0x100000001B3ull;
    }
    return h;
}

#define H(v) (h = hash_bytes(h, &(v), sizeof(v)))

static uint64_t hash_state(uint64_t h, const GameState* s) {
    // SaveData
    H(s->save.sound_on);
    H(s->save.rod_level);
    H(s->save.line_level);
    H(s->save.bait_count[BaitWorm]);
    H(s->save.coins);
    H(s->save.best_trip);
    H(s->save.best_cm);
    H(s->save.total_casts);
    H(s->save.total_catches);
    H(s->save.seen_mask);
    H(s->save.species_best_cm);
    H(s->save.species_caught);
    H(s->save_dirty);
    // Flow
    H(s->screen);
    H(s->paused);
    H(s->pause_cursor);
    H(s->mode_index);
    H(s->mode_wipe_from);
    H(s->mode_wipe_ms);
    H(s->mode_denied_ms);
    H(s->dock_cursor);
    H(s->shop_cursor);
    H(s->log_cursor);
    H(s->shop_feedback);
    H(s->shop_feedback_ms);
    // Trip
    H(s->casts_left);
    H(s->trip_catches);
    H(s->trip_new_species);
    H(s->trip_coins);
    H(s->trip_score);
    H(s->trip_best_cm);
    H(s->trip_new_best);
    // Cast
    H(s->power_milli);
    H(s->cast_charging);
    H(s->cast_zone);
    H(s->cast_perfect);
    H(s->easy_first);
    H(s->float_x);
    H(s->lure_depth_y);
    // Lure
    H(s->lure_x_milli);
    H(s->lure_y_milli);
    H(s->lure_vx_milli);
    H(s->lure_vy_milli);
    H(s->lure_line_len_milli);
    H(s->lure_wet);
    H(s->lure_age_ms);
    H(s->pay_line);
    H(s->quiet_ms);
    H(s->wait_fish_index);
    H(s->bite_fish);
    H(s->nibble_anim_ms);
    H(s->nibble_window_ms);
    H(s->biting);
    H(s->bite_age_ms);
    H(s->bite_window_ms);
    // Rope
    H(s->line_x_milli);
    H(s->line_y_milli);
    H(s->line_vx_milli);
    H(s->line_vy_milli);
    // Fish
    for(uint8_t i = 0; i < MAX_FISH; i++) {
        const Fish* f = &s->fish[i];
        H(f->active);
        H(f->species);
        H(f->state);
        H(f->zone);
        H(f->dir);
        H(f->side);
        H(f->cm);
        H(f->speed);
        H(f->x_milli);
        H(f->y_milli);
        H(f->home_y_milli);
        H(f->bob_phase);
        H(f->timer_ms);
        H(f->nibbles_left);
        H(f->nibble_timer_ms);
        H(f->nibble_gap_ms);
        H(f->cooldown_ms);
    }
    // Fight
    H(s->fish_index);
    H(s->fish_cm);
    H(s->fight_x);
    H(s->holding);
    H(s->tension_milli);
    H(s->distance_milli);
    H(s->stamina);
    H(s->snap_hold_ms);
    H(s->slack_ms);
    H(s->bursting);
    H(s->telegraph);
    H(s->telegraph_cued);
    H(s->burst_phase_ms);
    H(s->burst_period_ms);
    H(s->burst_len_ms);
    H(s->burst_strength);
    H(s->bursts_left);
    H(s->bursts_total);
    // Result / summary
    H(s->result_kind);
    H(s->result_fish);
    H(s->result_cm);
    H(s->result_coins);
    H(s->result_new_species);
    H(s->result_new_best);
    H(s->result_first_catch);
    H(s->result_perfect);
    H(s->result_zone);
    H(s->result_age_ms);
    H(s->summary_age_ms);
    // Timing / rng
    H(s->step_accum_ms);
    H(s->rng);
    H(s->now_ms);
    H(s->pending_sfx);
    // Public accessors (what the renderer sees)
    int32_t v;
    v = game_snap_at(s);
    H(v);
    v = game_sweet_spot(0);
    H(v);
    v = game_sweet_spot(1);
    H(v);
    v = game_sweet_spot(2);
    H(v);
    v = game_cast_x(s);
    H(v);
    v = game_cast_sweet_x(0);
    H(v);
    v = game_cast_sweet_x(1);
    H(v);
    v = game_cast_sweet_x(2);
    H(v);
    bool sw = game_cast_sweet(s);
    H(sw);
    v = game_lure_x(s);
    H(v);
    v = game_lure_y(s);
    H(v);
    v = game_power(s);
    H(v);
    v = game_tension(s);
    H(v);
    v = game_distance(s);
    H(v);
    v = game_reel_progress(s);
    H(v);
    uint8_t cn = game_cast_number(s);
    H(cn);
    uint32_t price;
    price = game_shop_price(s, ShopItemRod);
    H(price);
    price = game_shop_price(s, ShopItemLine);
    H(price);
    price = game_shop_price(s, ShopItemBait);
    H(price);
    return h;
}

// ---------------------------------------------------------------------------
// Scripted controller (the perf-game-trace one, with NO Down in the wait)
// ---------------------------------------------------------------------------

typedef struct {
    uint32_t rs;
    bool ok_down;
    bool down_down;
    bool back_down;
    int last_screen;
    int screen_age;
    int hold_target;
    int wait_mode;
    int retrieve_at;
    int fight_mode;
    int ret_mode;
    bool summary_acted;
    unsigned trips;
} Ctl;

static uint32_t crnd(Ctl* c) {
    uint32_t x = c->rs;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    c->rs = x;
    return x;
}

static void set_key(Ctl* c, GameState* s, InputKey key, bool down) {
    bool* slot = NULL;
    if(key == InputKeyOk) slot = &c->ok_down;
    else if(key == InputKeyDown) slot = &c->down_down;
    else if(key == InputKeyBack) slot = &c->back_down;
    else return;
    if(*slot == down) return;
    *slot = down;
    game_on_input(s, key, down);
}

static void tap_key(Ctl* c, GameState* s, InputKey key) {
    set_key(c, s, key, true);
    set_key(c, s, key, false);
}

static void ctl_init(Ctl* c, uint32_t seed) {
    memset(c, 0, sizeof(*c));
    c->rs = seed * 2654435761u + 0x1234567u;
    if(c->rs == 0) c->rs = 0xA5A5A5A5u;
    c->last_screen = -1;
}

static void ctl_frame(Ctl* c, GameState* s) {
    if((int)s->screen != c->last_screen) {
        c->last_screen = (int)s->screen;
        c->screen_age = 0;
        if(c->ok_down) set_key(c, s, InputKeyOk, false);
        if(c->down_down) set_key(c, s, InputKeyDown, false);
        if(c->back_down) set_key(c, s, InputKeyBack, false);
        c->summary_acted = false;
        switch(s->screen) {
        case ScreenCast:
            c->hold_target = 100 + (int)(crnd(c) % 600u);
            break;
        case ScreenWait:
            c->wait_mode = (int)(crnd(c) % 4u);
            c->retrieve_at = 60 + (int)(crnd(c) % 200u);
            break;
        case ScreenFight:
            c->fight_mode = (int)(crnd(c) % 3u);
            break;
        case ScreenRetrieve:
            c->ret_mode = (int)(crnd(c) % 3u);
            break;
        default:
            break;
        }
    }
    c->screen_age++;

    switch(s->screen) {
    case ScreenTitle:
        if(c->screen_age == 1) tap_key(c, s, InputKeyOk);
        break;
    case ScreenModeSelect:
        if(c->screen_age == 1) tap_key(c, s, InputKeyOk);
        break;
    case ScreenDock:
        if(c->screen_age == 1) tap_key(c, s, InputKeyOk);
        break;
    case ScreenCast:
        if(c->screen_age == 1) {
            set_key(c, s, InputKeyOk, true);
        } else if(s->cast_charging) {
            if(s->power_milli >= c->hold_target * 1000) {
                set_key(c, s, InputKeyOk, false);
            }
        } else if(!c->ok_down) {
            set_key(c, s, InputKeyOk, true);
        }
        break;
    case ScreenWait:
        // No Down at all in the wait on this script: the jig must never fire.
        if(s->biting) {
            if(s->bite_age_ms >= 120) tap_key(c, s, InputKeyOk);
        } else if(s->nibble_window_ms > 0 && c->wait_mode == 1) {
            tap_key(c, s, InputKeyOk);
        } else if(c->wait_mode == 2 && s->lure_age_ms > 500 + c->retrieve_at * 5) {
            tap_key(c, s, InputKeyOk);
        }
        break;
    case ScreenFight: {
        int32_t tens = game_tension(s);
        bool hold = false;
        bool down = false;
        if(c->fight_mode == 0) {
            hold = !s->bursting && tens < 560;
            down = tens < 130 && !s->bursting;
        } else if(c->fight_mode == 1) {
            hold = true;
        } else {
            hold = false;
        }
        set_key(c, s, InputKeyOk, hold);
        set_key(c, s, InputKeyDown, down);
        break;
    }
    case ScreenRetrieve:
        if(c->ret_mode == 1 && c->screen_age < 30) {
            set_key(c, s, InputKeyDown, true);
            set_key(c, s, InputKeyOk, false);
        } else {
            set_key(c, s, InputKeyDown, false);
            set_key(c, s, InputKeyOk, true);
        }
        break;
    case ScreenResult:
        if(s->result_age_ms >= 360) {
            set_key(c, s, InputKeyOk, false);
            set_key(c, s, InputKeyDown, false);
            tap_key(c, s, InputKeyOk);
        }
        break;
    case ScreenSummary:
        if(s->summary_age_ms >= 410 && !c->summary_acted) {
            c->summary_acted = true;
            c->trips++;
            set_key(c, s, InputKeyOk, false);
            set_key(c, s, InputKeyDown, false);
            if((c->trips % 3u) == 0u) {
                tap_key(c, s, InputKeyBack);
            } else {
                tap_key(c, s, InputKeyOk);
            }
        }
        break;
    }
}

static uint64_t trace_session(uint32_t seed, uint32_t dt, int frames, unsigned long* rng_out) {
    static GameState state;
    Ctl ctl;
    ctl_init(&ctl, seed);
    memset(&state, 0, sizeof(state));
    game_init(&state, seed);
    uint64_t hash = 0xCBF29CE484222325ull;
    hash = hash_state(hash, &state);
    unsigned long rng0 = g_rng_calls;
    for(int f = 0; f < frames; f++) {
        ctl_frame(&ctl, &state);
        game_update(&state, dt);
        hash = hash_state(hash, &state);
    }
    *rng_out = g_rng_calls - rng0;
    return hash;
}

int main(int argc, char** argv) {
    int frames = argc > 1 ? atoi(argv[1]) : 4000;
    if(frames <= 0) frames = 4000;
    static const uint32_t dts[2] = {16u, 33u};
    uint64_t combined = 0xCBF29CE484222325ull;
    for(uint32_t d = 0; d < 2; d++) {
        for(uint32_t seed = 1; seed <= 20; seed++) {
            unsigned long rng = 0;
            uint64_t h = trace_session(seed, dts[d], frames, &rng);
            printf(
                "seed=%02u dt=%02u hash=%016llx rng=%lu\n",
                seed,
                dts[d],
                (unsigned long long)h,
                rng);
            combined = hash_bytes(combined, &h, sizeof(h));
            combined = hash_bytes(combined, &rng, sizeof(rng));
        }
    }
    printf("combined=%016llx\n", (unsigned long long)combined);
    return 0;
}
