// Pocket Angler - scene background: sky cloud, water column and seabed.

#include "../game/game.h"
#include "render.h"

void draw_cloud(Canvas* canvas, int32_t x, int32_t y) {
    // The cloud's ink spans x+1..x+14; skip the four primitives entirely while
    // it is scrolled past the right edge of the screen.
    if(x + 14 < 0 || x + 1 >= SCREEN_W) return;
    canvas_draw_disc(canvas, x + 3, y + 2, 2);
    canvas_draw_disc(canvas, x + 8, y + 1, 2);
    canvas_draw_disc(canvas, x + 12, y + 2, 2);
    canvas_draw_box(canvas, x + 1, y + 2, 13, 3);
}

// Waterline plus a few sparse animated dashes: the column stays readable so
// fish underneath are clearly visible.
void draw_water(Canvas* canvas, const GameState* state, int32_t water_y, int32_t max_y) {
    draw_line(canvas, 0, water_y, SCREEN_W - 1, water_y);
    for(int32_t row = 0; row < 4; row++) {
        int32_t y = water_y + 8 + row * 7;
        if(y > max_y) break;
        int32_t phase = (int32_t)((state->now_ms / (uint32_t)(170 + row * 80)) % 36u);
        for(int32_t x = -36; x < SCREEN_W; x += 36) {
            int32_t x0 = x + 36 - phase;
            int32_t x1 = x0 + 5 + row;
            if(x1 < 0 || x0 >= SCREEN_W) continue;
            if(x0 < 0) x0 = 0;
            if(x1 > SCREEN_W - 1) x1 = SCREEN_W - 1;
            draw_line(canvas, x0, y, x1, y);
        }
    }
}

// Seabed strip: a line plus a few rocks, speckles and swaying seaweed.
void draw_seabed(Canvas* canvas, const GameState* state, int32_t seabed_y) {
    draw_line(canvas, 0, seabed_y, SCREEN_W - 1, seabed_y);
    for(int32_t x = 4; x < SCREEN_W; x += 9) {
        canvas_draw_dot(canvas, x, seabed_y + 2);
        canvas_draw_dot(canvas, x + 4, seabed_y + 3);
    }
    canvas_draw_box(canvas, 22, seabed_y + 1, 4, 2);
    canvas_draw_box(canvas, 96, seabed_y + 2, 5, 2);

    int32_t sway = (int32_t)((state->now_ms / 500u) % 2u);
    draw_line(canvas, 60 + sway, seabed_y, 60, seabed_y - 3);
    draw_line(canvas, 63 - sway, seabed_y, 63, seabed_y - 2);
}
