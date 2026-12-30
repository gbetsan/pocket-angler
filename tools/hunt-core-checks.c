// Deterministic checks for the core bug-hunt fixes. Build with the emulator
// include paths and the pure game modules, e.g.:
//   clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I emu/include \
//     tools/hunt-core-checks.c src/game/game.c src/game/input.c src/game/shop.c \
//     src/game/cast.c src/game/data.c src/game/fight.c src/game/fish.c \
//     src/game/line.c src/game/util.c src/game/save.c -o /tmp/hunt-core-checks \
//     && /tmp/hunt-core-checks
#include "game.h"

#include <stdio.h>
#include <string.h>

static void tap(GameState* s, InputKey k) {
    game_on_input(s, k, true);
    game_on_input(s, k, false);
}

static void upd(GameState* s, int ms) {
    for(int i = 0; i < ms; i += 5) game_update(s, 5);
}

int main(void) {
    // 1. Fish bob must be symmetric around home_y (+/- 2 px).
    GameState s;
    game_init(&s, 1);
    Fish* f = &s.fish[0];
    memset(f, 0, sizeof(*f));
    f->active = 1;
    f->species = 0;
    f->state = FishCruise;
    f->zone = 0;
    f->dir = 1;
    f->speed = 0;
    f->home_y_milli = 30000;
    f->y_milli = 30000;
    f->bob_phase = 0;
    f->nibbles_left = -1;
    s.screen = ScreenCast;
    int above = 0;
    int below = 0;
    for(int i = 0; i < 400; i++) {
        game_update(&s, 5);
        if(f->y_milli < f->home_y_milli) above++;
        if(f->y_milli > f->home_y_milli) below++;
    }
    printf("bob: above=%d below=%d\n", above, below);

    // 2. A no-catch trip end is a save point.
    GameState g;
    game_init(&g, 42);
    tap(&g, InputKeyOk);
    tap(&g, InputKeyOk);
    tap(&g, InputKeyOk);
    for(int c = 0; c < 6; c++) {
        game_on_input(&g, InputKeyOk, true);
        upd(&g, 200);
        game_on_input(&g, InputKeyOk, false);
        upd(&g, 1000);
        if(g.screen == ScreenWait) tap(&g, InputKeyOk);
        game_on_input(&g, InputKeyOk, true);
        int guard = 0;
        while((g.screen == ScreenRetrieve || g.screen == ScreenWait) && guard++ < 2000) {
            if(g.screen == ScreenWait && g.biting) {
                game_on_input(&g, InputKeyOk, false);
                upd(&g, 100);
                game_on_input(&g, InputKeyOk, true);
            }
            game_update(&g, 5);
        }
        game_on_input(&g, InputKeyOk, false);
        if(g.screen == ScreenResult) {
            upd(&g, 500);
            tap(&g, InputKeyOk);
        }
        if(g.screen == ScreenSummary) break;
    }
    printf(
        "trip end: screen=%d casts_left=%u total_casts=%u save_dirty=%d\n",
        g.screen,
        g.casts_left,
        g.save.total_casts,
        g.save_dirty);

    // 3. The fight telegraph flag must track the pre-burst warning window.
    GameState h;
    game_init(&h, 5);
    tap(&h, InputKeyOk);
    tap(&h, InputKeyOk);
    tap(&h, InputKeyOk);
    h.screen = ScreenFight;
    h.fish_index = 1;
    h.fish_cm = 20;
    h.tension_milli = 350 * 1000;
    h.distance_milli = 1000 * 1000;
    h.bursts_total = 3;
    h.bursts_left = 3;
    h.burst_period_ms = 1000;
    h.burst_len_ms = 500;
    h.burst_strength = 520;
    h.burst_phase_ms = 0;
    int telegraph_frames = 0;
    for(int i = 0; i < 300; i++) {
        game_update(&h, 5);
        if(h.telegraph) telegraph_frames++;
    }
    printf("telegraph: true_frames=%d\n", telegraph_frames);
    return 0;
}
