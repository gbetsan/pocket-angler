// Pocket Angler - boat-turn render harness.
//
// Renders representative play frames through game_draw() into the host
// canvas, prints the ink count and per-band row coverage (top bar 0..6,
// sky/boat 7..17, water 18..57, seabed 58..63) and dumps each frame as a
// binary PBM for visual inspection.
//
// Build (run `make -s -C emu sim` first for emu/build/libu8g2.a):
//   clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I src/render \
//     -I emu/include -I emu/shim -I emu/shim/u8g2 tools/boat-turn-render.c \
//     src/game/*.c src/render/*.c emu/shim/canvas.c emu/shim/input.c \
//     emu/build/libu8g2.a -o /tmp/boat-turn-render
// Run:
//   /tmp/boat-turn-render /tmp/boat-turn-pbms
#include "game.h"
#include "render.h"
#include "canvas_host.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static Canvas g_canvas;
static const char* g_dir = NULL;

static unsigned ink_count(const uint8_t* fb) {
    unsigned ink = 0;
    for(size_t i = 0; i < (size_t)CANVAS_HOST_BUFFER_SIZE; i++) {
        uint8_t v = fb[i];
        while(v) {
            ink += v & 1u;
            v >>= 1;
        }
    }
    return ink;
}

static unsigned row_ink(const uint8_t* fb, int y) {
    unsigned ink = 0;
    for(int x = 0; x < 128; x++) {
        ink += (unsigned)((fb[(y >> 3) * 128 + x] >> (y & 7)) & 1);
    }
    return ink;
}

static bool write_pbm(const char* path, const uint8_t* fb) {
    FILE* f = fopen(path, "wb");
    if(!f) return false;
    bool ok = fprintf(f, "P4\n128 64\n") > 0;
    for(int y = 0; y < 64 && ok; y++) {
        uint8_t row[16];
        for(int xb = 0; xb < 16; xb++) {
            uint8_t v = 0;
            for(int b = 0; b < 8; b++) {
                int x = xb * 8 + b;
                int ink = (fb[(y >> 3) * 128 + x] >> (y & 7)) & 1;
                if(ink) v |= (uint8_t)(0x80u >> b);
            }
            row[xb] = v;
        }
        ok = fwrite(row, 1, sizeof(row), f) == sizeof(row);
    }
    if(fclose(f) != 0) ok = false;
    return ok;
}

static void render_state(const char* name, const GameState* state) {
    canvas_reset(&g_canvas);
    game_draw(&g_canvas, state);
    const uint8_t* fb = canvas_get_buffer(&g_canvas);
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.pbm", g_dir ? g_dir : ".", name);
    bool dumped = write_pbm(path, fb);
    unsigned top = 0, sky = 0, water = 0, seabed = 0;
    for(int y = 0; y < 64; y++) {
        unsigned r = row_ink(fb, y);
        if(y <= 6) top += r;
        else if(y <= 17) sky += r;
        else if(y <= 57) water += r;
        else seabed += r;
    }
    printf("%-20s ink=%4u  rows[0..6]=%3u [7..17]=%4u [18..57]=%5u [58..63]=%4u %s\n",
           name,
           ink_count(fb),
           top,
           sky,
           water,
           seabed,
           dumped ? "" : "(dump failed)");
}

static void tap(GameState* s, InputKey k) {
    game_on_input(s, k, true);
    game_on_input(s, k, false);
}

static void upd(GameState* s, int ms) {
    for(int i = 0; i < ms; i += 5) game_update(s, 5);
}

static void start_cast(GameState* s, uint32_t seed, int32_t boat_x, int32_t dir) {
    game_init(s, seed);
    tap(s, InputKeyOk);
    tap(s, InputKeyOk);
    tap(s, InputKeyOk);
    s->boat_x_milli = boat_x * 1000;
    s->boat_vx_milli = 0;
    s->boat_dir = (int8_t)dir;
    s->turn_hold_ms = 0;
    s->turn_anim_ms = 0;
}

static void clear_fish(GameState* s) {
    for(uint8_t i = 0; i < MAX_FISH; i++) s->fish[i].active = 0;
}

int main(int argc, char** argv) {
    if(argc > 1) g_dir = argv[1];
    canvas_host_init(&g_canvas);

    GameState st;

    // 1. Boat facing right (home, cast charging).
    start_cast(&st, 1, BOAT_X_MIN, 1);
    game_on_input(&st, InputKeyOk, true);
    upd(&st, 500);
    render_state("cast_right_charging", &st);

    // 2. Boat facing right, lure out (home-ish wait).
    start_cast(&st, 1, 60, 1);
    game_on_input(&st, InputKeyOk, true);
    upd(&st, 400);
    game_on_input(&st, InputKeyOk, false);
    clear_fish(&st);
    upd(&st, 3000);
    render_state("wait_right", &st);

    // 3. Boat facing left, mid-cast (right end: camera clamped, cast visible).
    start_cast(&st, 1, BOAT_X_MAX, -1);
    game_on_input(&st, InputKeyOk, true);
    upd(&st, 500);
    render_state("cast_left_charging", &st);

    // 4. Boat facing left, lure out (cast left, settled).
    start_cast(&st, 1, BOAT_X_MAX, -1);
    game_on_input(&st, InputKeyOk, true);
    upd(&st, 400);
    game_on_input(&st, InputKeyOk, false);
    clear_fish(&st);
    upd(&st, 3000);
    render_state("wait_left", &st);

    // 5. Left world end bank (home camera, boat at BOAT_X_MIN).
    start_cast(&st, 1, BOAT_X_MIN, 1);
    game_on_input(&st, InputKeyOk, true);
    upd(&st, 400);
    render_state("left_bank", &st);

    // 6. Right world end bank (camera 256, boat at BOAT_X_MAX).
    start_cast(&st, 1, BOAT_X_MAX, 1);
    game_on_input(&st, InputKeyOk, true);
    upd(&st, 400);
    render_state("right_bank", &st);

    // 7. Fight facing left: rod bend + reel pose mirrored (synthetic state).
    start_cast(&st, 1, BOAT_X_MAX, -1);
    game_on_input(&st, InputKeyOk, true);
    upd(&st, 400);
    game_on_input(&st, InputKeyOk, false);
    clear_fish(&st);
    upd(&st, 2000);
    st.biting = true;
    st.bite_age_ms = 200;
    st.fish[0].active = 1;
    st.fish[0].species = 1;
    st.fish[0].state = FishBite;
    st.fish[0].cm = 25;
    st.fish[0].x_milli = st.lure_x_milli;
    st.fish[0].y_milli = st.lure_y_milli;
    st.fish[0].home_y_milli = st.lure_y_milli;
    st.fish[0].nibbles_left = -1;
    st.bite_fish = 0;
    game_on_input(&st, InputKeyOk, true);
    game_on_input(&st, InputKeyOk, false);
    if(st.screen == ScreenFight) {
        st.tension_milli = 700 * 1000;
        st.bursts_left = 0;
        st.distance_milli = 600 * 1000;
        render_state("fight_left", &st);
    } else {
        printf("fight_left skipped (screen=%d)\n", (int)st.screen);
    }

    return 0;
}