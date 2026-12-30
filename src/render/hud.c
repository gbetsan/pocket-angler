// Pocket Angler - shared HUD drawing: the status line and the fight tension
// gauge.

#include "../game/game.h"
#include "render.h"

#include <string.h>

void draw_status(Canvas* canvas, const char* left, const char* right) {
    // The font is FontSecondary: game_draw() selects it every frame and every
    // play screen calls draw_status() before changing the font.
    // AlignTop adds the 8 px FontSecondary ascent; y = -1 puts the 7 px glyph
    // ink in rows 0..6 as required by the playfield layout.
    if(left && left[0]) {
        canvas_draw_str_aligned(canvas, 4, -1, AlignLeft, AlignTop, left);
    }
    if(right && right[0]) {
        // The right-hand status string only changes when the score does, so
        // memoise its pixel width and draw it left-aligned at the same x that
        // AlignRight would compute. This avoids the per-frame glyph-width
        // walk in u8g2_GetUTF8Width for a string that is usually unchanged.
        static char cached[24];
        static uint16_t cached_width;
        static bool cached_ok;
        uint16_t width;
        if(cached_ok && strcmp(cached, right) == 0) {
            width = cached_width;
        } else {
            width = canvas_string_width(canvas, right);
            if(strlen(right) < sizeof(cached)) {
                strcpy(cached, right);
                cached_width = width;
                cached_ok = true;
            } else {
                cached_ok = false;
            }
        }
        canvas_draw_str_aligned(canvas, SCREEN_W - 4 - (int32_t)width, -1, AlignLeft, AlignTop, right);
    }
}

// ---------------------------------------------------------------------------
// Tension gauge (fight HUD)
// ---------------------------------------------------------------------------

void draw_tension_gauge(Canvas* canvas, const GameState* state) {
    const int32_t gx = 8;
    const int32_t gy = 56;
    const int32_t gw = 112;
    const int32_t gh = 7;
    int32_t snap_at = game_snap_at(state);
    int32_t tension = game_tension(state);
    bool danger = tension >= snap_at;

    canvas_set_color(canvas, ColorBlack);
    canvas_draw_frame(canvas, gx, gy, gw, gh);

    // Danger thresholds above the gauge: slack (<120) and snap.
    int32_t slack_x = gx + SLACK_TENSION * gw / 1000;
    int32_t snap_x = gx + snap_at * gw / 1000;
    draw_line(canvas, slack_x, 53, slack_x, 55);
    draw_line(canvas, snap_x, 53, snap_x, 55);

    int32_t fill = tension * (gw - 4) / 1000;
    if(fill > 0) {
        if(danger && ((state->now_ms / 150u) % 2u) == 0) {
            canvas_draw_frame(canvas, gx + 2, gy + 2, (size_t)fill, 3);
        } else {
            canvas_draw_box(canvas, gx + 2, gy + 2, (size_t)fill, 3);
        }
    }
}
