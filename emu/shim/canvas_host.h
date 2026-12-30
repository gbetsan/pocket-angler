/**
 * @file canvas_host.h
 * Host-only extras for the Canvas shim (NOT part of the Flipper SDK).
 *
 * Defines the concrete `struct Canvas` so the host simulator can allocate a
 * Canvas on the stack, and provides the one-time host initialisation.
 * The SDK-facing declarations stay in include/gui/canvas.h.
 */

#pragma once

#include <gui/canvas.h>
#include <u8g2.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Canvas size in pixels (Flipper Zero LCD). */
#define CANVAS_HOST_WIDTH  128
#define CANVAS_HOST_HEIGHT 64

/** Canvas framebuffer size in bytes: 128 * 64 / 8. */
#define CANVAS_HOST_BUFFER_SIZE (CANVAS_HOST_WIDTH * CANVAS_HOST_HEIGHT / 8)

/**
 * Concrete Canvas. Layout mirrors the device enough for the shim:
 * a u8g2 drawing context plus the 1024-byte framebuffer.
 */
struct Canvas {
    u8g2_t fb;
    uint8_t buffer[CANVAS_HOST_BUFFER_SIZE];
};

/**
 * One-time initialisation of a host Canvas: sets up u8g2 with a virtual
 * 128x64 ST756x-like display (no physical output; drawing lands in the
 * 1024-byte buffer), then resets drawing state (white screen, black ink,
 * FontSecondary) like the device GUI does before a ViewPort draw callback.
 */
void canvas_host_init(Canvas* canvas);

#ifdef __cplusplus
}
#endif