// Pocket Angler - Bounty Board RNG / state equivalence trace.
//
// Same scripted controller as tools/perf-game-trace.c, but the GameState hash
// skips the in-RAM Bounty Board block (when GAME_HAS_BOUNTY is defined) so the
// SAME source compiled against the base tree (1e6e502) and this branch must
// produce identical per-seed / combined hashes and an identical rng_next call
// count. That proves the bounty roll and tracking leave the simulation and
// the fish/species RNG stream bit-identical.
//
// Build (see tools/bounty-rng-check.sh):
//   cc -std=c11 -O2 -w -DPERF_WRAP -I ... tools/bounty-trace.c src/game/*.c //     -Wl,--wrap=rng_next,--wrap=fish_update,--wrap=line_update,--wrap=game_update -o /tmp/bt
//
// Drives game_init()/game_on_input()/game_update() through a scripted session
// on every screen (title -> mode -> dock -> cast -> wait/nibble/bite -> fight
// -> result -> retrieve -> summary), hashing the complete GameState bytes plus
// key accessors after every update.  Both the old and the new game sources are
// compiled against this same driver, so any bit of state drift shows up as a
// different hash.
//
// Usage:
//   perf-game-trace trace [frames]     trace seeds 1..20 at dt=16 and dt=33
//   perf-game-trace bench [frames]     time one long 33 ms session
//   perf-game-trace one <seed> <dt> [frames]   single trace (debug)
//
// Linked with -Wl,--wrap=rng_next,--wrap=fish_update,--wrap=line_update the
// counters below become a deterministic work proxy.

#define _POSIX_C_SOURCE 200809L

#include "game.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// ---------------------------------------------------------------------------
// Work counters (optional: only non-zero when linked with --wrap)
// ---------------------------------------------------------------------------

static uint64_t g_rng_calls;
static uint64_t g_fish_update_calls;
static uint64_t g_line_update_calls;
static uint64_t g_game_update_calls;

#ifdef PERF_WRAP
uint32_t __real_rng_next(GameState* state);
void __real_fish_update(GameState* state, int32_t dt);
void __real_line_update(GameState* state, int32_t dt);
void __real_game_update(GameState* state, uint32_t dt_ms);

uint32_t __wrap_rng_next(GameState* state) {
    g_rng_calls++;
    return __real_rng_next(state);
}

void __wrap_fish_update(GameState* state, int32_t dt) {
    g_fish_update_calls++;
    __real_fish_update(state, dt);
}

void __wrap_line_update(GameState* state, int32_t dt) {
    g_line_update_calls++;
    __real_line_update(state, dt);
}

void __wrap_game_update(GameState* state, uint32_t dt_ms) {
    g_game_update_calls++;
    __real_game_update(state, dt_ms);
}
#endif

// ---------------------------------------------------------------------------
// Hashing
// ---------------------------------------------------------------------------

static uint64_t hash_bytes(uint64_t h, const void* data, size_t len) {
    const uint8_t* p = (const uint8_t*)data;
    for(size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 0x100000001B3ull;
    }
    return h;
}

static uint64_t hash_i32(uint64_t h, int32_t v) {
    uint32_t u = (uint32_t)v;
    return hash_bytes(h, &u, sizeof(u));
}

static uint64_t hash_u32(uint64_t h, uint32_t v) {
    return hash_bytes(h, &v, sizeof(v));
}

static uint64_t hash_state(uint64_t h, const GameState* s) {
#ifdef GAME_HAS_BOUNTY
    // Hash everything except the in-RAM Bounty Board block, so the byte stream
    // matches the base layout (the block is inserted right after the trip
    // fields, before the 1-byte padding ahead of power_milli).
    size_t cut = offsetof(GameState, bounty_kind);
    size_t resume = offsetof(GameState, power_milli);
#else
    size_t cut = offsetof(GameState, power_milli) - 1; // skip the bool padding byte
    size_t resume = offsetof(GameState, power_milli);
#endif
    h = hash_bytes(h, s, cut);
    h = hash_bytes(h, (const uint8_t*)s + resume, sizeof(*s) - resume);
    h = hash_i32(h, game_snap_at(s));
    h = hash_i32(h, game_sweet_spot(0));
    h = hash_i32(h, game_sweet_spot(1));
    h = hash_i32(h, game_sweet_spot(2));
    h = hash_i32(h, game_cast_x(s));
    h = hash_i32(h, game_cast_sweet_x(0));
    h = hash_i32(h, game_cast_sweet_x(1));
    h = hash_i32(h, game_cast_sweet_x(2));
    h = hash_bytes(h, &(uint8_t){game_cast_sweet(s) ? 1u : 0u}, 1);
    h = hash_i32(h, game_lure_x(s));
    h = hash_i32(h, game_lure_y(s));
    h = hash_i32(h, game_power(s));
    h = hash_i32(h, game_tension(s));
    h = hash_i32(h, game_distance(s));
    h = hash_bytes(h, &(uint8_t){game_cast_number(s)}, 1);
    h = hash_u32(h, game_shop_price(s, ShopItemRod));
    h = hash_u32(h, game_shop_price(s, ShopItemLine));
    h = hash_u32(h, game_shop_price(s, ShopItemBait));
    h = hash_bytes(h, &(uint8_t){game_mode_count()}, 1);
    h = hash_bytes(h, &(uint8_t){game_species(s->fish_index)->rarity}, 1);
    const char* sn = game_species(s->fish_index)->name;
    h = hash_bytes(h, sn, strlen(sn));
    h = hash_bytes(h, game_rarity_name(RarityLegendary), 9);
    return h;
}

// ---------------------------------------------------------------------------
// Scripted controller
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
    int pay_frames;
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
            c->pay_frames = (int)(crnd(c) % 60u);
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
            // Safety net: if the cast was cancelled, start charging again.
            set_key(c, s, InputKeyOk, true);
        }
        break;
    case ScreenWait:
        if(c->screen_age <= c->pay_frames) {
            set_key(c, s, InputKeyDown, true);
        } else {
            set_key(c, s, InputKeyDown, false);
        }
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
            // Make sure a stale hold from the fight does not linger.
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

// Push one harness frame: input decisions, then a game update.
static void run_frame(Ctl* c, GameState* s, uint32_t dt) {
    ctl_frame(c, s);
    game_update(s, dt);
}

static uint64_t trace_session(uint32_t seed, uint32_t dt, int frames, bool do_hash) {
    static GameState state;
    Ctl ctl;
    ctl_init(&ctl, seed);
    memset(&state, 0, sizeof(state));
    game_init(&state, seed);
    uint64_t hash = 0xCBF29CE484222325ull;
    if(do_hash) hash = hash_state(hash, &state);
    for(int f = 0; f < frames; f++) {
        run_frame(&ctl, &state, dt);
        if(do_hash) hash = hash_state(hash, &state);
    }
    return hash;
}

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static uint64_t now_cpu_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

int main(int argc, char** argv) {
    const char* mode = argc > 1 ? argv[1] : "trace";
    int frames = argc > 2 ? atoi(argv[2]) : 4000;
    if(frames <= 0) frames = 4000;

    printf("sizeof(GameState)=%zu\n", sizeof(GameState));

    if(strcmp(mode, "trace") == 0) {
        static const uint32_t dts[2] = {16u, 33u};
        uint64_t combined = 0xCBF29CE484222325ull;
        for(uint32_t d = 0; d < 2; d++) {
            for(uint32_t seed = 1; seed <= 20; seed++) {
                uint64_t h = trace_session(seed, dts[d], frames, true);
                printf("seed=%02u dt=%02u hash=%016llx\n", seed, dts[d],
                       (unsigned long long)h);
                combined = hash_bytes(combined, &h, sizeof(h));
            }
        }
        printf("combined=%016llx rng_calls=%llu\n",
               (unsigned long long)combined,
               (unsigned long long)g_rng_calls);
        return 0;
    }

    if(strcmp(mode, "one") == 0) {
        uint32_t seed = argc > 2 ? (uint32_t)atoi(argv[2]) : 1u;
        uint32_t dt = argc > 3 ? (uint32_t)atoi(argv[3]) : 33u;
        int n = argc > 4 ? atoi(argv[4]) : frames;
        uint64_t h = trace_session(seed, dt, n, true);
        printf("seed=%u dt=%u frames=%d hash=%016llx\n", seed, dt, n,
               (unsigned long long)h);
        return 0;
    }

    if(strcmp(mode, "bench") == 0) {
        static GameState state;
        Ctl ctl;
        ctl_init(&ctl, 1u);
        memset(&state, 0, sizeof(state));
        game_init(&state, 1u);
        // Warm up a little so the same code path is hot.
        for(int f = 0; f < 100; f++) run_frame(&ctl, &state, 33u);

        uint64_t t0 = now_ns();
        uint64_t c0 = now_cpu_ns();
        for(int f = 0; f < frames; f++) run_frame(&ctl, &state, 33u);
        uint64_t t1 = now_ns();
        uint64_t c1 = now_cpu_ns();

        double secs = (double)(t1 - t0) / 1e9;
        double csecs = (double)(c1 - c0) / 1e9;
        printf("bench frames=%d dt=33ms seconds=%.6f ns_per_frame=%.1f cpu_seconds=%.6f cpu_ns_per_frame=%.1f\n",
               frames, secs, secs * 1e9 / frames, csecs, csecs * 1e9 / frames);
        printf("calls game_update=%llu fish_update=%llu line_update=%llu rng=%llu\n",
               (unsigned long long)g_game_update_calls,
               (unsigned long long)g_fish_update_calls,
               (unsigned long long)g_line_update_calls,
               (unsigned long long)g_rng_calls);
        return 0;
    }

    fprintf(stderr, "unknown mode '%s'\n", mode);
    return 2;
}
