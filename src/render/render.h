// Pocket Angler - layout constants and draw helpers shared by the renderer
// modules (scene.c, entities.c, hud.c, play.c, menus.c, dock.c).
//
// Pure drawing declarations: Canvas + GameState only, no furi/storage.

#pragma once

#include "../game/game.h"

#include <stdbool.h>
#include <stdint.h>

// Playfield (cross-section, 128x64, no bottom hint bar):
//   rows 0..6   status line (CAST n/6, COINS)
//   rows 7..17  sky with the boat on the waterline (WATER_Y = 18)
//   rows 19..57 transparent water column with fish swimming underneath
//   rows 58..63 seabed
//   rows 52..63 white HUD panel (tension gauge) over the bottom during fights

#define SCREEN_W 128
#define SCREEN_H 64

#define WATER_BOTTOM 57 // last row of the water column (seabed starts below it)
#define SEABED_Y 58 // first row of the seabed strip

// White HUD panel used by the tension gauge during fights (rows 52..63).
#define HUD_Y 52
#define HUD_H 12

// Boat / rod geometry, relative to the waterline.
#define BOAT_X 8 // left edge of the hull
#define ROD_ARC 4 // cast arc height (kept under the status line)

// Draw a line. Horizontal and vertical segments are emitted as a filled box:
// the pixels are identical to canvas_draw_line(), but u8g2 routes a 1-px box
// through the byte-wise HVLine path instead of a per-pixel Bresenham loop.
static inline void draw_line(
    Canvas* canvas,
    int32_t x1,
    int32_t y1,
    int32_t x2,
    int32_t y2) {
    if(y1 == y2) {
        if(x1 > x2) {
            int32_t t = x1;
            x1 = x2;
            x2 = t;
        }
        canvas_draw_box(canvas, x1, y1, (size_t)(x2 - x1 + 1), 1);
    } else if(x1 == x2) {
        if(y1 > y2) {
            int32_t t = y1;
            y1 = y2;
            y2 = t;
        }
        canvas_draw_box(canvas, x1, y1, 1, (size_t)(y2 - y1 + 1));
    } else {
        canvas_draw_line(canvas, x1, y1, x2, y2);
    }
}

// Scene background (scene.c)
void draw_cloud(Canvas* canvas, int32_t x, int32_t y);
void draw_water(Canvas* canvas, const GameState* state, int32_t water_y, int32_t max_y);
void draw_seabed(Canvas* canvas, const GameState* state, int32_t seabed_y);

// Scene entities (entities.c)
void boat_tip(int32_t base_x, int32_t water_y, int32_t bend, int32_t* tx, int32_t* ty);
void boat_tip_pull(int32_t base_x, int32_t water_y, int32_t pull, int32_t* tx, int32_t* ty);
int32_t arc_offset(int32_t t);
void draw_boat(Canvas* canvas, int32_t base_x, int32_t water_y, int32_t bend);
void draw_boat_pull(Canvas* canvas, int32_t base_x, int32_t water_y, int32_t pull);
void draw_ripple(Canvas* canvas, int32_t x, int32_t water_y, bool big);
void draw_lure(Canvas* canvas, int32_t x, int32_t y);
void draw_bang_badge(Canvas* canvas, int32_t x, int32_t y);
void draw_fish(Canvas* canvas, int32_t x, int32_t y, uint8_t index, uint8_t scale, bool flip);
void draw_fish_population(
    Canvas* canvas,
    const GameState* state,
    int32_t max_top_y,
    bool title_water);
void draw_line_rope(
    Canvas* canvas,
    const GameState* state,
    int32_t tip_x,
    int32_t tip_y,
    int32_t end_x,
    int32_t end_y);

// HUD (hud.c)
void draw_status(Canvas* canvas, const char* left, const char* right);
void draw_tension_gauge(Canvas* canvas, const GameState* state);

// Play screens (play.c)
void draw_cast(Canvas* canvas, const GameState* state);
void draw_wait(Canvas* canvas, const GameState* state);
void draw_retrieve(Canvas* canvas, const GameState* state);
void draw_fight(Canvas* canvas, const GameState* state);

// Menu / card screens (menus.c)
void draw_title(Canvas* canvas, const GameState* state);
void draw_mode_select(Canvas* canvas, const GameState* state);
void draw_result(Canvas* canvas, const GameState* state);
void draw_summary(Canvas* canvas, const GameState* state);
void draw_pause(Canvas* canvas, const GameState* state);

// Dock screen (dock.c)
void draw_dock(Canvas* canvas, const GameState* state);