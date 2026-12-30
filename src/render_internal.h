// Pocket Angler - layout constants and draw helpers shared by the renderer
// modules (render_scene.c, render_play.c, render_menus.c).
//
// Pure drawing declarations: Canvas + GameState only, no furi/storage.

#pragma once

#include "game.h"

#include <stdbool.h>
#include <stdint.h>

// Playfield (cross-section, 128x64, no bottom hint bar):
//   rows 0..6   play top bar (trip pager, cast meter / bait and reel pips,
//               star badge, coin glyph + count)
//   rows 7..17  sky with the boat on the waterline (WATER_Y = 18)
//   rows 19..57 transparent water column with fish swimming underneath
//   rows 58..63 seabed
//   rows 52..63 white HUD panel (tension gauge) over the bottom during fights

#define SCREEN_W 128

#define WATER_BOTTOM 57 // last row of the water column (seabed starts below it)
#define SEABED_Y 58 // first row of the seabed strip

// White HUD panel used by the tension gauge during fights (rows 52..63).
#define HUD_Y 52
#define HUD_H 12

// Boat / rod geometry, relative to the waterline.
#define BOAT_X 8 // left edge of the hull
#define ROD_ARC 4 // cast arc height (kept under the top bar)

// Shared scene primitives (render_scene.c)
void draw_play_bar(Canvas* canvas, const GameState* state);
void draw_cloud(Canvas* canvas, int32_t x, int32_t y);
void draw_cloud_near(Canvas* canvas, int32_t x, int32_t y);
void draw_sky_clouds(Canvas* canvas, const GameState* state);
void draw_water(Canvas* canvas, const GameState* state, int32_t water_y, int32_t max_y);
void draw_seabed(Canvas* canvas, const GameState* state, int32_t seabed_y);
void boat_tip(int32_t base_x, int32_t water_y, int32_t bend, int32_t* tx, int32_t* ty);
void boat_tip_pull(int32_t base_x, int32_t water_y, int32_t pull, int32_t* tx, int32_t* ty);
int32_t arc_offset(int32_t t);
void draw_boat(Canvas* canvas, int32_t base_x, int32_t water_y, int32_t bend);
void draw_boat_pull(Canvas* canvas, int32_t base_x, int32_t water_y, int32_t pull);
void draw_ripple(Canvas* canvas, int32_t x, int32_t water_y, bool big);
void draw_lure(Canvas* canvas, int32_t x, int32_t y);
void draw_bang_badge(Canvas* canvas, int32_t x, int32_t y);
void draw_fish(Canvas* canvas, int32_t x, int32_t y, uint8_t index, uint8_t scale, bool flip);
// Raw 12x5 XBM rows for a species (10 bytes: 2 bytes per row, LSB first).
const uint8_t* fish_sprite_bits(uint8_t index, bool flip);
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
void draw_tension_gauge(Canvas* canvas, const GameState* state);

// Play screens (render_play.c)
void draw_cast(Canvas* canvas, const GameState* state);
void draw_wait(Canvas* canvas, const GameState* state);
void draw_retrieve(Canvas* canvas, const GameState* state);
void draw_fight(Canvas* canvas, const GameState* state);

// Menu / card screens (render_menus.c)
void draw_title(Canvas* canvas, const GameState* state);
void draw_mode_select(Canvas* canvas, const GameState* state);
void draw_dock(Canvas* canvas, const GameState* state);
void draw_result(Canvas* canvas, const GameState* state);
void draw_log_detail(Canvas* canvas, const GameState* state);
void draw_summary(Canvas* canvas, const GameState* state);
void draw_pause(Canvas* canvas, const GameState* state);