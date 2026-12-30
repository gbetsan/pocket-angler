// Pure-game autoplay sweep: plays full cast->wait->strike->fight trips for
// many seeds and frame rates. Used to check whether any seed or frame dt can
// make the game uncatchable for reasons outside src/main.c.
//
// Build:
//   clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I emu/include \
//     tools/verify-autoplay.c src/game/*.c -o /tmp/verify-autoplay
#include "game.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_tap_presses = 0;

static void tap(GameState* s, InputKey k) {
    game_on_input(s, k, true);
    game_on_input(s, k, false);
}

// One trip of up to `casts` casts; returns 1 if a fish was caught.
// frame_ms: 16 or 33. hold_ms: cast pull time. strategy: 0 hold<520, 1 hold<700, 2 hold<350.
static int play_trip(GameState* s, int frame_ms, int hold_ms, int strategy, int max_cast_ms) {
    // title -> mode -> dock -> start trip
    s->screen = ScreenTitle;
    tap(s, InputKeyOk); // title -> mode
    tap(s, InputKeyOk); // mode -> dock
    s->dock_cursor = DockActionCast;
    tap(s, InputKeyOk); // dock -> cast
    int caught = 0;
    for(int c = 0; c < 6; c++) {
        // wait until ScreenCast
        for(int i = 0; i < 2000 && s->screen != ScreenCast; i++) game_update(s, (uint32_t)frame_ms);
        if(s->screen != ScreenCast) return -1;
        // pull
        game_on_input(s, InputKeyOk, true);
        int t = 0;
        while(t < hold_ms) {
            game_update(s, (uint32_t)frame_ms);
            t += frame_ms;
        }
        game_on_input(s, InputKeyOk, false);
        // wait for bite
        int bitet = -1;
        for(t = 0; t < max_cast_ms && s->screen == ScreenWait; t += frame_ms) {
            if(s->biting && bitet < 0) bitet = t;
            if(s->biting && s->bite_age_ms >= 120) {
                // strike: press and release in the next frame
                game_on_input(s, InputKeyOk, true);
                game_on_input(s, InputKeyOk, false);
                break;
            }
            game_update(s, (uint32_t)frame_ms);
        }
        if(s->screen != ScreenFight) return -1; // never hooked
        // fight
        int fh = (strategy == 0) ? 520 : (strategy == 1 ? 700 : 350);
        for(t = 0; t < 60000 && s->screen == ScreenFight; t += frame_ms) {
            int tens = game_tension(s);
            int want = (!s->bursting && tens < fh) ? 1 : 0;
            if(want) game_on_input(s, InputKeyOk, true);
            else game_on_input(s, InputKeyOk, false);
            game_update(s, (uint32_t)frame_ms);
        }
        // ensure released
        game_on_input(s, InputKeyOk, false);
        if(s->screen == ScreenResult) {
            if(s->result_kind == ResultCaught) caught++;
            // result -> continue
            game_update(s, (uint32_t)frame_ms);
            for(int i = 0; i < 2000 && s->result_age_ms < 400; i++) game_update(s, (uint32_t)frame_ms);
            tap(s, InputKeyOk);
            // A trinket drop opens a second card (ResultTrinket) before the
            // cast advances: keep pressing OK while the result card stays up.
            for(int k = 0; k < 3 && s->screen == ScreenResult; k++) {
                for(int i = 0; i < 2000 && s->result_age_ms < 400; i++) game_update(s, (uint32_t)frame_ms);
                tap(s, InputKeyOk);
            }
        }
        if(s->screen == ScreenSummary) break;
    }
    return caught;
}

int main(int argc, char** argv) {
    int nseeds = argc > 1 ? atoi(argv[1]) : 200;
    int frame_ms = argc > 2 ? atoi(argv[2]) : 33;
    int hold_ms = argc > 3 ? atoi(argv[3]) : 450;
    int total_catches_in_save = argc > 4 ? atoi(argv[4]) : 0;
    int no_lure_move = 1;
    (void)no_lure_move;
    int trips = 1;
    int total_casts = 0, total_caught = 0, no_hook = 0, no_catch = 0;
    int failures = 0;
    for(int seed = 1; seed <= nseeds; seed++) {
        GameState s;
        game_init(&s, (uint32_t)seed);
        s.save.total_catches = (uint32_t)total_catches_in_save;
        for(int tr = 0; tr < trips; tr++) {
            int r = play_trip(&s, frame_ms, hold_ms, 0, 90000);
            if(r < 0) { no_hook++; failures++; }
            else if(r == 0) { no_catch++; failures++; }
            else { total_caught += r; }
            total_casts += 1;
            if(failures > 20) break;
        }
        if(failures > 20) break;
    }
    printf("autoplay nseeds=%d frame_ms=%d hold_ms=%d save_catches=%d trips=%d casts=%d caught/in_trip=%d nohook_or_stuck=%d landed_without_fish=%d\n",
           nseeds, frame_ms, hold_ms, total_catches_in_save, trips, total_casts, total_caught, no_hook, no_catch);
    (void)g_tap_presses;
    return failures ? 1 : 0;
}
