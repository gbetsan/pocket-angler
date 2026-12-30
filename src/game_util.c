// Pocket Angler - small helpers shared by the game modules.

#include "game_internal.h"

uint32_t rng_next(GameState* state) {
    uint32_t x = state->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state->rng = x;
    return x;
}

void queue_sfx(GameState* state, uint32_t sfx) {
    if(state->save.sound_on) {
        state->pending_sfx |= sfx;
    }
}

int32_t abs_i(int32_t v) {
    return v < 0 ? -v : v;
}

// Integer square root (floor) for distances in milli-pixel units.
uint32_t isqrt_u64(uint64_t n) {
    uint64_t res = 0;
    uint64_t bit = 1ull << 62;
    while(bit > n) bit >>= 2;
    while(bit != 0) {
        if(n >= res + bit) {
            n -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)res;
}

// Move (*x, *y) toward (tx, ty) by at most `step` milli-px along the
// dominant axis. Returns true once the target is reached.
bool move_toward(int32_t* x, int32_t* y, int32_t tx, int32_t ty, int32_t step) {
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
