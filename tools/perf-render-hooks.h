// Pocket Angler - perf harness hooks.
//
// Force-included (-include) when compiling the game/render sources for the
// perf harness so every Canvas call made by the renderer lands in a counted
// wrapper defined in tools/perf-render-trace.c. The wrappers forward to the
// real emu/shim canvas implementation, so the drawn pixels are unchanged.
//
// The xemu shim sources themselves are compiled without this header.

#pragma once

#include <gui/canvas.h>

void pa_canvas_reset(Canvas* canvas);
void pa_canvas_clear(Canvas* canvas);
void pa_canvas_set_color(Canvas* canvas, Color color);
void pa_canvas_set_font(Canvas* canvas, Font font);
void pa_canvas_set_bitmap_mode(Canvas* canvas, bool alpha);
void pa_canvas_draw_dot(Canvas* canvas, int32_t x, int32_t y);
void pa_canvas_draw_box(Canvas* canvas, int32_t x, int32_t y, size_t width, size_t height);
void pa_canvas_draw_frame(Canvas* canvas, int32_t x, int32_t y, size_t width, size_t height);
void pa_canvas_draw_line(Canvas* canvas, int32_t x1, int32_t y1, int32_t x2, int32_t y2);
void pa_canvas_draw_circle(Canvas* canvas, int32_t x, int32_t y, size_t radius);
void pa_canvas_draw_disc(Canvas* canvas, int32_t x, int32_t y, size_t radius);
void pa_canvas_draw_triangle(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    size_t base,
    size_t height,
    CanvasDirection dir);
void pa_canvas_draw_xbm(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    size_t width,
    size_t height,
    const uint8_t* bitmap);
void pa_canvas_draw_str(Canvas* canvas, int32_t x, int32_t y, const char* str);
void pa_canvas_draw_str_aligned(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    Align horizontal,
    Align vertical,
    const char* str);
uint16_t pa_canvas_string_width(Canvas* canvas, const char* str);

#undef canvas_reset
#define canvas_reset pa_canvas_reset
#undef canvas_clear
#define canvas_clear pa_canvas_clear
#undef canvas_set_color
#define canvas_set_color pa_canvas_set_color
#undef canvas_set_font
#define canvas_set_font pa_canvas_set_font
#undef canvas_set_bitmap_mode
#define canvas_set_bitmap_mode pa_canvas_set_bitmap_mode
#undef canvas_draw_dot
#define canvas_draw_dot pa_canvas_draw_dot
#undef canvas_draw_box
#define canvas_draw_box pa_canvas_draw_box
#undef canvas_draw_frame
#define canvas_draw_frame pa_canvas_draw_frame
#undef canvas_draw_line
#define canvas_draw_line pa_canvas_draw_line
#undef canvas_draw_circle
#define canvas_draw_circle pa_canvas_draw_circle
#undef canvas_draw_disc
#define canvas_draw_disc pa_canvas_draw_disc
#undef canvas_draw_triangle
#define canvas_draw_triangle pa_canvas_draw_triangle
#undef canvas_draw_xbm
#define canvas_draw_xbm pa_canvas_draw_xbm
#undef canvas_draw_str
#define canvas_draw_str pa_canvas_draw_str
#undef canvas_draw_str_aligned
#define canvas_draw_str_aligned pa_canvas_draw_str_aligned
#undef canvas_string_width
#define canvas_string_width pa_canvas_string_width
