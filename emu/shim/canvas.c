/**
 * @file canvas.c
 * Host-side implementation of the Flipper Zero Canvas API subset.
 *
 * Mirrors flipperzero-firmware/applications/services/gui/canvas.c:
 * drawing is delegated to the same U8g2 library the firmware vendors
 * (shim/u8g2/, BSD-2-Clause), using the same four fonts, the same
 * "vertical top LSB" framebuffer layout and the same aligned-text / XBM /
 * triangle semantics. Framebuffer layout (identical to the device):
 *
 *     fb[(y >> 3) * 128 + x], bit (y & 7); 1 = ink (black)
 */

#include "canvas_host.h"

#include <string.h>

/* ------------------------------------------------------------------------- */
/* U8g2 host display glue: a virtual 128x64 full-buffer display.             */
/* No controller is driven; the 1024-byte buffer is consumed directly.       */

static const u8x8_display_info_t host_display_info = {
    .chip_enable_level = 0,
    .chip_disable_level = 1,
    .post_chip_enable_wait_ns = 0,
    .pre_chip_disable_wait_ns = 0,
    .reset_pulse_width_ms = 0,
    .post_reset_wait_ms = 0,
    .sda_setup_time_ns = 0,
    .sck_pulse_width_ns = 0,
    .sck_clock_hz = 0,
    .spi_mode = 0,
    .i2c_bus_clock_100kHz = 0,
    .data_setup_time_ns = 0,
    .write_pulse_width_ns = 0,
    .tile_width = CANVAS_HOST_WIDTH / 8,
    .tile_height = CANVAS_HOST_HEIGHT / 8,
    .default_x_offset = 0,
    .flipmode_x_offset = 0,
    .pixel_width = CANVAS_HOST_WIDTH,
    .pixel_height = CANVAS_HOST_HEIGHT,
};

static uint8_t host_display_cb(u8x8_t* u8x8, uint8_t msg, uint8_t arg_int, void* arg_ptr) {
    (void)arg_int;
    (void)arg_ptr;
    switch(msg) {
    case U8X8_MSG_DISPLAY_SETUP_MEMORY:
        u8x8_d_helper_display_setup_memory(u8x8, &host_display_info);
        break;
    case U8X8_MSG_DISPLAY_INIT:
        u8x8_d_helper_display_init(u8x8);
        break;
    default:
        /* DRAW_TILE and the rest: there is no physical panel; the buffer is the output. */
        break;
    }
    return 1;
}

static uint8_t host_byte_cb(u8x8_t* u8x8, uint8_t msg, uint8_t arg_int, void* arg_ptr) {
    (void)u8x8;
    (void)msg;
    (void)arg_int;
    (void)arg_ptr;
    return 1;
}

static uint8_t host_gpio_delay_cb(u8x8_t* u8x8, uint8_t msg, uint8_t arg_int, void* arg_ptr) {
    (void)u8x8;
    (void)msg;
    (void)arg_int;
    (void)arg_ptr;
    return 1;
}

void canvas_host_init(Canvas* canvas) {
    if(!canvas) return;
    memset(canvas->buffer, 0, sizeof(canvas->buffer));
    u8g2_SetupDisplay(
        &canvas->fb, host_display_cb, u8x8_cad_001, host_byte_cb, host_gpio_delay_cb);
    /* Same buffer layout/height as u8g2_Setup_st756x_flipper on the device. */
    u8g2_SetupBuffer(
        &canvas->fb,
        canvas->buffer,
        CANVAS_HOST_HEIGHT / 8,
        u8g2_ll_hvline_vertical_top_lsb,
        U8G2_R0);
    u8g2_InitDisplay(&canvas->fb);
    u8g2_SetPowerSave(&canvas->fb, 0);
    canvas_reset(canvas);
}

/* ------------------------------------------------------------------------- */
/* Canvas API (same ordering and semantics as the firmware implementation).  */

uint8_t* canvas_get_buffer(Canvas* canvas) {
    if(!canvas) return NULL;
    return canvas->buffer;
}

size_t canvas_get_buffer_size(const Canvas* canvas) {
    (void)canvas;
    return CANVAS_HOST_BUFFER_SIZE;
}

size_t canvas_width(const Canvas* canvas) {
    (void)canvas;
    return CANVAS_HOST_WIDTH;
}

size_t canvas_height(const Canvas* canvas) {
    (void)canvas;
    return CANVAS_HOST_HEIGHT;
}

void canvas_reset(Canvas* canvas) {
    if(!canvas) return;
    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontSecondary);
}

void canvas_commit(Canvas* canvas) {
    (void)canvas;
    /* No physical display to flush to: the buffer is read directly by the simulator. */
}

void canvas_clear(Canvas* canvas) {
    if(!canvas) return;
    u8g2_ClearBuffer(&canvas->fb);
}

void canvas_set_color(Canvas* canvas, Color color) {
    if(!canvas) return;
    u8g2_SetDrawColor(&canvas->fb, (uint8_t)color);
}

void canvas_set_font(Canvas* canvas, Font font) {
    if(!canvas) return;
    u8g2_SetFontMode(&canvas->fb, 1);
    switch(font) {
    case FontPrimary:
        u8g2_SetFont(&canvas->fb, u8g2_font_helvB08_tr);
        break;
    case FontSecondary:
        u8g2_SetFont(&canvas->fb, u8g2_font_haxrcorp4089_tr);
        break;
    case FontKeyboard:
        u8g2_SetFont(&canvas->fb, u8g2_font_profont11_mr);
        break;
    case FontBigNumbers:
        u8g2_SetFont(&canvas->fb, u8g2_font_profont22_tn);
        break;
    default:
        /* The firmware crashes on an invalid font; fall back quietly instead. */
        u8g2_SetFont(&canvas->fb, u8g2_font_haxrcorp4089_tr);
        break;
    }
}

size_t canvas_current_font_height(const Canvas* canvas) {
    if(!canvas) return 0;
    size_t font_height = u8g2_GetMaxCharHeight(&canvas->fb);
    if(canvas->fb.font == u8g2_font_haxrcorp4089_tr) {
        font_height += 1;
    }
    return font_height;
}

void canvas_draw_str(Canvas* canvas, int32_t x, int32_t y, const char* str) {
    if(!canvas || !str) return;
    u8g2_DrawUTF8(&canvas->fb, (u8g2_uint_t)x, (u8g2_uint_t)y, str);
}

void canvas_draw_str_aligned(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    Align horizontal,
    Align vertical,
    const char* str) {
    if(!canvas || !str) return;

    switch(horizontal) {
    case AlignLeft:
        break;
    case AlignRight:
        x -= (int32_t)u8g2_GetUTF8Width(&canvas->fb, str);
        break;
    case AlignCenter:
        x -= (int32_t)(u8g2_GetUTF8Width(&canvas->fb, str) / 2);
        break;
    default:
        break;
    }

    switch(vertical) {
    case AlignTop:
        y += (int32_t)u8g2_GetAscent(&canvas->fb);
        break;
    case AlignBottom:
        break;
    case AlignCenter:
        y += (int32_t)(u8g2_GetAscent(&canvas->fb) / 2);
        break;
    default:
        break;
    }

    u8g2_DrawUTF8(&canvas->fb, (u8g2_uint_t)x, (u8g2_uint_t)y, str);
}

uint16_t canvas_string_width(Canvas* canvas, const char* str) {
    if(!canvas || !str) return 0;
    return (uint16_t)u8g2_GetUTF8Width(&canvas->fb, str);
}

/* --- XBM ----------------------------------------------------------------- */
/* XBM data is LSB-first within each byte, one row after another, each row
 * padded to a whole number of bytes: byte = row * ((w + 7) / 8) + x / 8,
 * bit = x % 8. Ink pixels use the current draw color; in opaque bitmap mode
 * (canvas_set_bitmap_mode(false), the default) background pixels are drawn in
 * the opposite color. Mirrors canvas_draw_u8g2_bitmap_int() in firmware. */
static void canvas_draw_xbm_host(
    u8g2_t* u8g2,
    int32_t x_in,
    int32_t y_in,
    size_t w,
    size_t h,
    const uint8_t* bitmap) {
    size_t blen = (w + 7) >> 3;
    int32_t x = x_in;
    int32_t y = y_in;

    while(h > 0) {
        const uint8_t* b = bitmap;
        size_t len = w;
        int32_t x0 = x;
        uint8_t mask = 1;
        uint8_t color = u8g2->draw_color;
        uint8_t ncolor = (color == 0 ? 1 : 0);

        while(len > 0) {
            if(*b & mask) {
                u8g2->draw_color = color;
                u8g2_DrawHVLine(u8g2, (u8g2_uint_t)x0, (u8g2_uint_t)y, 1, 0);
            } else if(u8g2->bitmap_transparency == 0) {
                u8g2->draw_color = ncolor;
                u8g2_DrawHVLine(u8g2, (u8g2_uint_t)x0, (u8g2_uint_t)y, 1, 0);
            }

            x0++;
            mask <<= 1;
            if(mask == 0) {
                mask = 1;
                b++;
            }
            len--;
        }

        u8g2->draw_color = color;
        bitmap += blen;
        y++;
        h--;
    }
}

void canvas_draw_xbm(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    size_t width,
    size_t height,
    const uint8_t* bitmap) {
    if(!canvas || !bitmap) return;
    if(width == 0 || height == 0) return;
    if(u8g2_IsIntersection(&canvas->fb, x, y, x + (int32_t)width, y + (int32_t)height) == 0) {
        return;
    }
    canvas_draw_xbm_host(&canvas->fb, x, y, width, height, bitmap);
}

/* --- primitives ---------------------------------------------------------- */

void canvas_draw_dot(Canvas* canvas, int32_t x, int32_t y) {
    if(!canvas) return;
    u8g2_DrawPixel(&canvas->fb, (u8g2_uint_t)x, (u8g2_uint_t)y);
}

void canvas_draw_box(Canvas* canvas, int32_t x, int32_t y, size_t width, size_t height) {
    if(!canvas) return;
    u8g2_DrawBox(&canvas->fb, (u8g2_uint_t)x, (u8g2_uint_t)y, (u8g2_uint_t)width, (u8g2_uint_t)height);
}

void canvas_draw_frame(Canvas* canvas, int32_t x, int32_t y, size_t width, size_t height) {
    if(!canvas) return;
    u8g2_DrawFrame(
        &canvas->fb, (u8g2_uint_t)x, (u8g2_uint_t)y, (u8g2_uint_t)width, (u8g2_uint_t)height);
}

void canvas_draw_line(Canvas* canvas, int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    if(!canvas) return;
    u8g2_DrawLine(
        &canvas->fb, (u8g2_uint_t)x1, (u8g2_uint_t)y1, (u8g2_uint_t)x2, (u8g2_uint_t)y2);
}

void canvas_draw_circle(Canvas* canvas, int32_t x, int32_t y, size_t radius) {
    if(!canvas) return;
    u8g2_DrawCircle(&canvas->fb, (u8g2_uint_t)x, (u8g2_uint_t)y, (u8g2_uint_t)radius, U8G2_DRAW_ALL);
}

void canvas_draw_disc(Canvas* canvas, int32_t x, int32_t y, size_t radius) {
    if(!canvas) return;
    u8g2_DrawDisc(&canvas->fb, (u8g2_uint_t)x, (u8g2_uint_t)y, (u8g2_uint_t)radius, U8G2_DRAW_ALL);
}

void canvas_draw_triangle(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    size_t base,
    size_t height,
    CanvasDirection dir) {
    if(!canvas) return;
    /* Same construction as the firmware (three outline lines). */
    switch(dir) {
    case CanvasDirectionBottomToTop:
        canvas_draw_line(canvas, x - (int32_t)base / 2, y, x + (int32_t)base / 2, y);
        canvas_draw_line(canvas, x - (int32_t)base / 2, y, x, y - (int32_t)height + 1);
        canvas_draw_line(canvas, x, y - (int32_t)height + 1, x + (int32_t)base / 2, y);
        break;
    case CanvasDirectionTopToBottom:
        canvas_draw_line(canvas, x - (int32_t)base / 2, y, x + (int32_t)base / 2, y);
        canvas_draw_line(canvas, x - (int32_t)base / 2, y, x, y + (int32_t)height - 1);
        canvas_draw_line(canvas, x, y + (int32_t)height - 1, x + (int32_t)base / 2, y);
        break;
    case CanvasDirectionRightToLeft:
        canvas_draw_line(canvas, x, y - (int32_t)base / 2, x, y + (int32_t)base / 2);
        canvas_draw_line(canvas, x, y - (int32_t)base / 2, x - (int32_t)height + 1, y);
        canvas_draw_line(canvas, x - (int32_t)height + 1, y, x, y + (int32_t)base / 2);
        break;
    case CanvasDirectionLeftToRight:
        canvas_draw_line(canvas, x, y - (int32_t)base / 2, x, y + (int32_t)base / 2);
        canvas_draw_line(canvas, x, y - (int32_t)base / 2, x + (int32_t)height - 1, y);
        canvas_draw_line(canvas, x + (int32_t)height - 1, y, x, y + (int32_t)base / 2);
        break;
    default:
        break;
    }
}

void canvas_set_bitmap_mode(Canvas* canvas, bool alpha) {
    if(!canvas) return;
    u8g2_SetBitmapMode(&canvas->fb, alpha ? 1 : 0);
}