/**
 * @file canvas.h
 * Host-side shim of the Flipper Zero SDK <gui/canvas.h> (development subset).
 *
 * Mirrors the real SDK's names, enum values, parameter types and semantics so
 * the pure game module compiles unchanged on the host. Do not include this
 * header in the FAP build: the firmware SDK's own <gui/canvas.h> is used there.
 *
 * Reference: flipperzero-firmware/applications/services/gui/canvas.h
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Color enumeration */
typedef enum {
    ColorWhite = 0x00,
    ColorBlack = 0x01,
    ColorXOR = 0x02,
} Color;

/** Fonts enumeration */
typedef enum {
    FontPrimary,
    FontSecondary,
    FontKeyboard,
    FontBigNumbers,

    // Keep last for fonts number calculation
    FontTotalNumber,
} Font;

/** Alignment enumeration */
typedef enum {
    AlignLeft,
    AlignRight,
    AlignTop,
    AlignBottom,
    AlignCenter,
} Align;

/** Font Direction (also used for triangle orientation) */
typedef enum {
    CanvasDirectionLeftToRight,
    CanvasDirectionTopToBottom,
    CanvasDirectionRightToLeft,
    CanvasDirectionBottomToTop,
} CanvasDirection;

/** Canvas anonymous structure (defined by the shim implementation) */
typedef struct Canvas Canvas;

/** Get canvas buffer (1024 bytes: fb[(y >> 3) * 128 + x], bit (y & 7)). */
uint8_t* canvas_get_buffer(Canvas* canvas);

/** Get canvas buffer size in bytes. */
size_t canvas_get_buffer_size(const Canvas* canvas);

/** Reset canvas drawing tools configuration. */
void canvas_reset(Canvas* canvas);

/** Commit canvas. No-op on the host (the framebuffer is read directly). */
void canvas_commit(Canvas* canvas);

/** Get Canvas width in pixels. */
size_t canvas_width(const Canvas* canvas);

/** Get Canvas height in pixels. */
size_t canvas_height(const Canvas* canvas);

/** Get current font height in pixels. */
size_t canvas_current_font_height(const Canvas* canvas);

/** Clear canvas (always to white). */
void canvas_clear(Canvas* canvas);

/** Set drawing color. */
void canvas_set_color(Canvas* canvas, Color color);

/** Set drawing font. */
void canvas_set_font(Canvas* canvas, Font font);

/** Draw string at position of baseline defined by x, y. */
void canvas_draw_str(Canvas* canvas, int32_t x, int32_t y, const char* str);

/** Draw aligned string defined by x, y (baseline + width + ascent semantics). */
void canvas_draw_str_aligned(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    Align horizontal,
    Align vertical,
    const char* str);

/** Get string width in pixels (UTF-8 aware, as on device). */
uint16_t canvas_string_width(Canvas* canvas, const char* str);

/** Draw XBM bitmap (LSB-first bytes, row-major, rows padded to whole bytes). */
void canvas_draw_xbm(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    size_t width,
    size_t height,
    const uint8_t* bitmap);

/** Draw dot at x,y. */
void canvas_draw_dot(Canvas* canvas, int32_t x, int32_t y);

/** Draw box of width, height at x,y. */
void canvas_draw_box(Canvas* canvas, int32_t x, int32_t y, size_t width, size_t height);

/** Draw frame of width, height at x,y. */
void canvas_draw_frame(Canvas* canvas, int32_t x, int32_t y, size_t width, size_t height);

/** Draw line from x1,y1 to x2,y2. */
void canvas_draw_line(Canvas* canvas, int32_t x1, int32_t y1, int32_t x2, int32_t y2);

/** Draw circle at x,y with radius r. */
void canvas_draw_circle(Canvas* canvas, int32_t x, int32_t y, size_t radius);

/** Draw disc at x,y with radius r. */
void canvas_draw_disc(Canvas* canvas, int32_t x, int32_t y, size_t radius);

/** Draw triangle: (x, y) is the base/height intersection point. */
void canvas_draw_triangle(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    size_t base,
    size_t height,
    CanvasDirection dir);

/** Set bitmap transparency mode (true = transparent background). */
void canvas_set_bitmap_mode(Canvas* canvas, bool alpha);

#ifdef __cplusplus
}
#endif