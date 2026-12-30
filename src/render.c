// Pocket Angler - rendering (all Canvas drawing lives here).
//
// Pure drawing code: reads GameState and public game accessors, never
// mutates state and never touches furi/storage.
//
// Playfield (cross-section, 128x64, no bottom hint bar):
//   rows 0..6   status line (CAST n/6, COINS)
//   rows 7..17  sky with the boat on the waterline (WATER_Y = 18)
//   rows 19..57 transparent water column with fish swimming underneath
//   rows 58..63 seabed
//   rows 52..63 white HUD panel (tension gauge) over the bottom during fights

#include "game.h"
#include "sprites.h"

#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Layout constants
// ---------------------------------------------------------------------------

#define SCREEN_W 128

#define WATER_BOTTOM 57 // last row of the water column (seabed starts below it)
#define SEABED_Y 58 // first row of the seabed strip

// White HUD panel used by the tension gauge during fights (rows 52..63).
#define HUD_Y 52
#define HUD_H 12

// Boat / rod geometry, relative to the waterline.
#define BOAT_X 8 // left edge of the hull
#define ROD_ARC 4 // cast arc height (kept under the status line)

// ---------------------------------------------------------------------------
// Drawing helpers
// ---------------------------------------------------------------------------

static void draw_status(Canvas* canvas, const char* left, const char* right) {
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontSecondary);
    if(left && left[0]) {
        canvas_draw_str_aligned(canvas, 4, 0, AlignLeft, AlignTop, left);
    }
    if(right && right[0]) {
        canvas_draw_str_aligned(canvas, SCREEN_W - 4, 0, AlignRight, AlignTop, right);
    }
}

static void draw_cloud(Canvas* canvas, int32_t x, int32_t y) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_disc(canvas, x + 3, y + 2, 2);
    canvas_draw_disc(canvas, x + 8, y + 1, 2);
    canvas_draw_disc(canvas, x + 12, y + 2, 2);
    canvas_draw_box(canvas, x + 1, y + 2, 13, 3);
}

// Waterline plus a few sparse animated dashes: the column stays readable so
// fish underneath are clearly visible.
static void draw_water(Canvas* canvas, const GameState* state, int32_t water_y, int32_t max_y) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_line(canvas, 0, water_y, SCREEN_W - 1, water_y);
    for(int32_t row = 0; row < 4; row++) {
        int32_t y = water_y + 8 + row * 7;
        if(y > max_y) break;
        int32_t phase = (int32_t)((state->now_ms / (uint32_t)(170 + row * 80)) % 36u);
        for(int32_t x = -36; x < SCREEN_W; x += 36) {
            int32_t x0 = x + 36 - phase;
            int32_t x1 = x0 + 5 + row;
            if(x1 < 0 || x0 > SCREEN_W) continue;
            if(x0 < 0) x0 = 0;
            if(x1 > SCREEN_W - 1) x1 = SCREEN_W - 1;
            canvas_draw_line(canvas, x0, y, x1, y);
        }
    }
}

// Seabed strip: a line plus a few rocks, speckles and swaying seaweed.
static void draw_seabed(Canvas* canvas, const GameState* state, int32_t seabed_y) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_line(canvas, 0, seabed_y, SCREEN_W - 1, seabed_y);
    for(int32_t x = 4; x < SCREEN_W; x += 9) {
        canvas_draw_dot(canvas, x, seabed_y + 2);
        canvas_draw_dot(canvas, x + 4, seabed_y + 3);
    }
    canvas_draw_box(canvas, 22, seabed_y + 1, 4, 2);
    canvas_draw_box(canvas, 96, seabed_y + 2, 5, 2);

    int32_t sway = (int32_t)((state->now_ms / 500u) % 2u);
    canvas_draw_line(canvas, 60 + sway, seabed_y, 60, seabed_y - 3);
    canvas_draw_line(canvas, 63 - sway, seabed_y, 63, seabed_y - 2);
}

// Rod pose in boat-local terms. Two modes share one interpolation:
//   - forward pose (pull = 0): the rod reaches forward; `bend` (0..7) droops
//     the tip as line tension rises in a fight.
//   - pull-back pose (pull = 1000): the angler leans back and the rod arches
//     up and over the shoulder, tip pointing behind (the loaded cast).
typedef struct {
    int32_t hx, hy; // hand
    int32_t mx, my; // rod mid joint
    int32_t tx, ty; // rod tip (line / arc anchor)
    int32_t lean; // angler leans back this many pixels
} RodPose;

static int32_t lerp_i(int32_t a, int32_t b, int32_t t) {
    // t in 0..1000, rounded to nearest.
    int32_t d = b - a;
    return a + (d * t + (d >= 0 ? 500 : -500)) / 1000;
}

static RodPose boat_pose(int32_t base_x, int32_t water_y, int32_t bend, int32_t pull) {
    RodPose p;
    if(pull <= 0) {
        // Forward pose (rest and fight): the rod reaches out; `bend` droops it.
        p.hx = base_x + 11;
        p.hy = water_y - 6;
        p.mx = base_x + 19;
        p.my = water_y - 8 + bend / 3;
        p.tx = base_x + 26;
        p.ty = water_y - 10 + bend;
        p.lean = 0;
        return p;
    }
    if(pull > 1000) pull = 1000;

    // Pull-back stations at 0, 250, 500, 750, 1000 (offsets from base_x /
    // water_y). The rod tip sweeps up and over the angler's shoulder while the
    // hand and the angler lean back; the mid joint is derived as an arch so
    // the rod stays visibly bent toward the end of the pull.
    static const int32_t HAND_X[5] = {11, 11, 10, 9, 9}; // 19, 19, 18, 17, 17
    static const int32_t HAND_Y[5] = {-6, -6, -7, -7, -7}; // 12, 12, 11, 11, 11
    static const int32_t TIP_X[5] = {26, 24, 18, 2, -1}; // 34, 32, 26, 10, 7
    static const int32_t TIP_Y[5] = {-10, -10, -10, -8, -9}; // 8, 8, 8, 10, 9

    int32_t seg = pull / 250;
    if(seg > 3) seg = 3;
    int32_t u = (pull - seg * 250) * 4; // 0..1000 within the station pair
    p.hx = base_x + lerp_i(HAND_X[seg], HAND_X[seg + 1], u);
    p.hy = water_y + lerp_i(HAND_Y[seg], HAND_Y[seg + 1], u);
    p.tx = base_x + lerp_i(TIP_X[seg], TIP_X[seg + 1], u);
    p.ty = water_y + lerp_i(TIP_Y[seg], TIP_Y[seg + 1], u);
    p.lean = (2 * pull + 500) / 1000;

    // Mid joint: midpoint of hand/tip arched upward by the bow amount,
    // never above row 8 (water_y - 10) so it stays clear of the status line.
    int32_t bow = (3 * pull + 500) / 1000;
    p.mx = (p.hx + p.tx) / 2;
    p.my = (p.hy + p.ty) / 2 - bow;
    if(p.my < water_y - 10) p.my = water_y - 10;
    return p;
}

// Rod tip for the forward/bent pose (title, wait, fight).
static void boat_tip(int32_t base_x, int32_t water_y, int32_t bend, int32_t* tx, int32_t* ty) {
    RodPose p = boat_pose(base_x, water_y, bend, 0);
    *tx = p.tx;
    *ty = p.ty;
}

// Rod tip while the cast is pulled back (cast screen).
static void boat_tip_pull(int32_t base_x, int32_t water_y, int32_t pull, int32_t* tx, int32_t* ty) {
    RodPose p = boat_pose(base_x, water_y, 0, pull);
    *tx = p.tx;
    *ty = p.ty;
}

static int32_t arc_offset(int32_t t) {
    // Parabola height for t in 0..1000 (0 at both ends, ROD_ARC at the top).
    return (ROD_ARC * (4 * t * (1000 - t))) / 1000000;
}

// The boat: a simple hull straddling the waterline (deck above, keel below
// the surface), a seated angler and a rod. `bend` droops the tip in a fight;
// `pull` loads the rod up and back over the angler's shoulder for a cast.
static void draw_boat_pose(
    Canvas* canvas,
    int32_t base_x,
    int32_t water_y,
    int32_t bend,
    int32_t pull) {
    RodPose rod = boat_pose(base_x, water_y, bend, pull);
    canvas_set_color(canvas, ColorBlack);

    // Hull above the waterline: narrow gunwale, wide sheer, rounding in.
    canvas_draw_box(canvas, base_x + 4, water_y - 4, 13, 1);
    canvas_draw_box(canvas, base_x + 1, water_y - 3, 19, 1);
    canvas_draw_box(canvas, base_x, water_y - 2, 22, 1);
    canvas_draw_box(canvas, base_x + 1, water_y - 1, 20, 1);

    // Keel below the waterline: the hull continues under the surface.
    canvas_draw_box(canvas, base_x + 4, water_y + 1, 13, 1);

    // Angler: body on the deck, round head above it; leans back while pulling.
    canvas_draw_box(canvas, base_x + 6 - rod.lean, water_y - 6, 4, 2);
    canvas_draw_disc(canvas, base_x + 8 - rod.lean, water_y - 8, 2);

    // Rod: two segments from the hand through the mid joint to the tip.
    canvas_draw_line(canvas, rod.hx, rod.hy, rod.mx, rod.my);
    canvas_draw_line(canvas, rod.mx, rod.my, rod.tx, rod.ty);

    // Wake ticks on the surface either side of the submerged hull.
    canvas_draw_line(canvas, 1, water_y + 1, base_x + 2, water_y + 1);
    canvas_draw_line(canvas, base_x + 18, water_y + 1, base_x + 27, water_y + 1);
}

static void draw_boat(Canvas* canvas, int32_t base_x, int32_t water_y, int32_t bend) {
    draw_boat_pose(canvas, base_x, water_y, bend, 0);
}

static void draw_boat_pull(Canvas* canvas, int32_t base_x, int32_t water_y, int32_t pull) {
    draw_boat_pose(canvas, base_x, water_y, 0, pull);
}

static void draw_ripple(Canvas* canvas, int32_t x, int32_t water_y, bool big) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_line(canvas, x - 4, water_y + 1, x - 2, water_y + 1);
    canvas_draw_line(canvas, x + 3, water_y + 1, x + 5, water_y + 1);
    if(big) {
        canvas_draw_line(canvas, x - 7, water_y + 2, x - 5, water_y + 2);
        canvas_draw_line(canvas, x + 6, water_y + 2, x + 8, water_y + 2);
    }
}

// A small lure: dark body with a bright glint.
static void draw_lure(Canvas* canvas, int32_t x, int32_t y) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_box(canvas, x - 1, y - 1, 3, 3);
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_dot(canvas, x, y);
    canvas_set_color(canvas, ColorBlack);
}

static void draw_bang_badge(Canvas* canvas, int32_t x, int32_t y) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_box(canvas, x, y, 9, 10);
    canvas_set_color(canvas, ColorWhite);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, x + 4, y + 1, AlignCenter, AlignTop, "!");
    canvas_set_color(canvas, ColorBlack);
}

static const uint8_t* species_sprite(uint8_t index, bool flip) {
    switch(index) {
    case 0:
        return flip ? SPR_MINNOW_R : SPR_MINNOW;
    case 1:
        return flip ? SPR_PERCH_R : SPR_PERCH;
    case 2:
        return flip ? SPR_BREAM_R : SPR_BREAM;
    case 3:
        return flip ? SPR_PIKE_R : SPR_PIKE;
    case 4:
        return flip ? SPR_CATFISH_R : SPR_CATFISH;
    default:
        return flip ? SPR_GOLDEN_CARP_R : SPR_GOLDEN_CARP;
    }
}

// Fish sprites face left natively; flip draws the mirrored, right-facing one.
static void draw_fish(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    uint8_t index,
    uint8_t scale,
    bool flip) {
    const uint8_t* bmp = species_sprite(index, flip);
    if(scale <= 1) {
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_xbm(canvas, x, y, 12, 5, bmp);
        return;
    }
    canvas_set_color(canvas, ColorBlack);
    for(int32_t row = 0; row < 5; row++) {
        uint16_t bits = (uint16_t)bmp[row * 2] | ((uint16_t)bmp[row * 2 + 1] << 8);
        for(int32_t col = 0; col < 12; col++) {
            if(bits & (1u << col)) {
                canvas_draw_box(canvas, x + col * scale, y + row * scale, scale, scale);
            }
        }
    }
}

// Generic "unknown fish" silhouette: what swims in toward the lure. Its
// species is only rolled and revealed when it commits to the bite.
static void unknown_box(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    int32_t rx,
    int32_t ry,
    int32_t w,
    int32_t h,
    bool flip) {
    if(flip) rx = 12 - rx - w;
    canvas_draw_box(canvas, x + rx, y + ry, (size_t)w, (size_t)h);
}

static void draw_unknown_fish(Canvas* canvas, int32_t x, int32_t y, bool flip) {
    canvas_set_color(canvas, ColorBlack);
    unknown_box(canvas, x, y, 3, 0, 5, 1, flip);
    unknown_box(canvas, x, y, 1, 1, 9, 1, flip);
    unknown_box(canvas, x, y, 10, 1, 1, 1, flip);
    unknown_box(canvas, x, y, 0, 2, 11, 1, flip);
    unknown_box(canvas, x, y, 1, 3, 9, 1, flip);
    unknown_box(canvas, x, y, 10, 3, 1, 1, flip);
    unknown_box(canvas, x, y, 3, 4, 5, 1, flip);
    int32_t ex = flip ? 9 : 2;
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_dot(canvas, x + ex, y + 2);
    canvas_set_color(canvas, ColorBlack);
}

// Ambient fish living in the water column: always swimming underneath the
// boat, at two depths (kept clear of the lure/hooked fish so the one on the
// line stays readable).
static void draw_ambient_fish(
    Canvas* canvas,
    const GameState* state,
    int32_t y0,
    int32_t y1,
    int32_t max_row) {
    typedef struct {
        uint8_t species;
        uint32_t ms_per_px;
        uint8_t dir; // 1 = swims right, 0 = swims left
        uint32_t phase;
    } Ambient;
    static const Ambient FISH[2] = {
        {0, 110, 1, 0},
        {1, 150, 0, 40},
    };
    const int32_t span = SCREEN_W + 24;
    const int32_t ys[2] = {y0, y1};

    for(int i = 0; i < 2; i++) {
        int32_t y = ys[i];
        if(y + 4 > max_row) continue;
        int32_t pos = (int32_t)((state->now_ms / FISH[i].ms_per_px + FISH[i].phase) % (uint32_t)span);
        int32_t x = FISH[i].dir ? (pos - 12) : (SCREEN_W - pos);
        draw_fish(canvas, x, y, FISH[i].species, 1, FISH[i].dir != 0);
    }
}

// Straight line when taut, a sagging two-segment curve when slack.
static void draw_line_sag(
    Canvas* canvas,
    int32_t x0,
    int32_t y0,
    int32_t x1,
    int32_t y1,
    int32_t sag) {
    canvas_set_color(canvas, ColorBlack);
    if(sag <= 0) {
        canvas_draw_line(canvas, x0, y0, x1, y1);
        return;
    }
    int32_t mx = (x0 + x1) / 2;
    int32_t my = (y0 + y1) / 2 + sag;
    canvas_draw_line(canvas, x0, y0, mx, my);
    canvas_draw_line(canvas, mx, my, x1, y1);
}

// ---------------------------------------------------------------------------
// Screen: title (boat bobbing, fish underneath)
// ---------------------------------------------------------------------------

static void draw_title(Canvas* canvas, const GameState* state) {
    char buf[32];

    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 2, AlignCenter, AlignTop, "POCKET ANGLER");

    canvas_set_font(canvas, FontSecondary);
    if(state->save.best_trip > 0) {
        snprintf(buf, sizeof(buf), "BEST TRIP %lu", (unsigned long)state->save.best_trip);
        canvas_draw_str_aligned(canvas, 64, 12, AlignCenter, AlignTop, buf);
    }

    int32_t water_y = 31;
    draw_water(canvas, state, water_y, WATER_BOTTOM);
    draw_seabed(canvas, state, SEABED_Y);
    draw_ambient_fish(canvas, state, 36, 50, WATER_BOTTOM);
    draw_boat(canvas, BOAT_X, water_y, 0);

    int32_t tip_x = 0;
    int32_t tip_y = 0;
    boat_tip(BOAT_X, water_y, 0, &tip_x, &tip_y);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_line(canvas, tip_x, tip_y, 46, 46);
    draw_lure(canvas, 46, 46);

    if(((state->now_ms / 500u) % 2u) == 0) {
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_box(canvas, 40, 21, 62, 10);
        canvas_set_color(canvas, ColorWhite);
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 71, 22, AlignCenter, AlignTop, "PRESS OK");
        canvas_set_color(canvas, ColorBlack);
    }
}

// ---------------------------------------------------------------------------
// Screen: mode selector (multiple modes planned, one playable for now)
// ---------------------------------------------------------------------------

static void draw_mode_select(Canvas* canvas, const GameState* state) {
    const ModeInfo* mode = game_mode_info(state->mode_index);

    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 6, AlignCenter, AlignTop, "SELECT MODE");

    canvas_draw_str_aligned(canvas, 6, 22, AlignLeft, AlignTop, "<");
    canvas_draw_str_aligned(canvas, 64, 22, AlignCenter, AlignTop, mode->name);
    canvas_draw_str_aligned(canvas, SCREEN_W - 6, 22, AlignRight, AlignTop, ">");

    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 64, 35, AlignCenter, AlignTop, mode->tagline);

    int32_t dots_w = (int32_t)game_mode_count() * 5 + ((int32_t)game_mode_count() - 1) * 4;
    int32_t dx = (SCREEN_W - dots_w) / 2;
    for(uint8_t i = 0; i < game_mode_count(); i++) {
        int32_t x = dx + (int32_t)i * 9;
        if(i == state->mode_index) {
            canvas_draw_box(canvas, x, 47, 5, 5);
        } else {
            canvas_draw_frame(canvas, x, 47, 5, 5);
        }
    }
}

// ---------------------------------------------------------------------------
// Screen: dock (tabs: CAST / SHOP / LOG)
// ---------------------------------------------------------------------------

static void shop_row_text(const GameState* state, uint8_t item, char* buf, size_t size) {
    const SaveData* save = &state->save;
    switch((ShopItem)item) {
    case ShopItemRod:
        if(save->rod_level >= MAX_ROD_LEVEL) {
            snprintf(buf, size, "ROD    LV%u  MAX", (unsigned)save->rod_level);
        } else {
            snprintf(
                buf,
                size,
                "ROD    LV%u  %uc",
                (unsigned)save->rod_level,
                (unsigned)game_shop_price(state, ShopItemRod));
        }
        break;
    case ShopItemLine:
        if(save->line_level >= MAX_LINE_LEVEL) {
            snprintf(buf, size, "LINE   LV%u  MAX", (unsigned)save->line_level);
        } else {
            snprintf(
                buf,
                size,
                "LINE   LV%u  %uc",
                (unsigned)save->line_level,
                (unsigned)game_shop_price(state, ShopItemLine));
        }
        break;
    case ShopItemBait:
    default:
        if(save->bait_charges >= BAIT_MAX) {
            snprintf(buf, size, "BAIT  %u/%u  FULL", (unsigned)save->bait_charges, BAIT_MAX);
        } else {
            snprintf(
                buf,
                size,
                "BAIT  %u/%u  %uc",
                (unsigned)save->bait_charges,
                BAIT_MAX,
                BAIT_PRICE);
        }
        break;
    }
}

static void draw_dock_tabs(Canvas* canvas, const GameState* state) {
    static const char* const TABS[DockTabCount] = {"CAST", "SHOP", "LOG"};
    for(uint8_t i = 0; i < DockTabCount; i++) {
        int32_t x = 3 + i * 41;
        int32_t w = 40;
        if(i == state->dock_tab) {
            canvas_set_color(canvas, ColorBlack);
            canvas_draw_box(canvas, x, 1, w, 11);
            canvas_set_color(canvas, ColorWhite);
            canvas_set_font(canvas, FontSecondary);
            canvas_draw_str_aligned(canvas, x + w / 2, 3, AlignCenter, AlignTop, TABS[i]);
            canvas_set_color(canvas, ColorBlack);
        } else {
            canvas_set_color(canvas, ColorBlack);
            canvas_set_font(canvas, FontSecondary);
            canvas_draw_str_aligned(canvas, x + w / 2, 3, AlignCenter, AlignTop, TABS[i]);
        }
    }
}

static void draw_dock(Canvas* canvas, const GameState* state) {
    char buf[32];
    canvas_set_color(canvas, ColorBlack);
    draw_dock_tabs(canvas, state);

    if(state->dock_tab == DockTabCast) {
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 64, 14, AlignCenter, AlignTop, "OLD DOCK");

        canvas_set_font(canvas, FontSecondary);
        snprintf(buf, sizeof(buf), "COINS %lu", (unsigned long)state->save.coins);
        canvas_draw_str_aligned(canvas, 4, 26, AlignLeft, AlignTop, buf);
        snprintf(buf, sizeof(buf), "BEST %ucm", (unsigned)state->save.best_cm);
        canvas_draw_str_aligned(canvas, SCREEN_W - 4, 26, AlignRight, AlignTop, buf);

        snprintf(buf, sizeof(buf), "%u CASTS / TRIP", TRIP_CASTS);
        canvas_draw_str_aligned(canvas, 64, 35, AlignCenter, AlignTop, buf);

        draw_water(canvas, state, 46, 63);
    } else if(state->dock_tab == DockTabShop) {
        canvas_set_font(canvas, FontSecondary);
        snprintf(buf, sizeof(buf), "COINS %lu", (unsigned long)state->save.coins);
        canvas_draw_str_aligned(canvas, 4, 14, AlignLeft, AlignTop, buf);
        canvas_draw_str_aligned(canvas, SCREEN_W - 4, 14, AlignRight, AlignTop, "UPGRADES");

        for(uint8_t i = 0; i < ShopItemCount; i++) {
            int32_t top = 26 + i * 11;
            bool selected = (i == state->shop_cursor);
            if(selected) {
                canvas_set_color(canvas, ColorBlack);
                canvas_draw_box(canvas, 0, top - 1, SCREEN_W, 10);
                canvas_set_color(canvas, ColorWhite);
            } else {
                canvas_set_color(canvas, ColorBlack);
            }
            canvas_set_font(canvas, FontSecondary);
            shop_row_text(state, i, buf, sizeof(buf));
            canvas_draw_str_aligned(canvas, 10, top, AlignLeft, AlignTop, buf);
            canvas_set_color(canvas, ColorBlack);
        }
    } else {
        const uint8_t visible = 5;
        uint8_t top = state->log_cursor < visible ? 0 : (uint8_t)(state->log_cursor - visible + 1);
        for(uint8_t row = 0; row < visible && (uint8_t)(top + row) < SPECIES_COUNT; row++) {
            uint8_t idx = (uint8_t)(top + row);
            int32_t y = 10 + row * 10;
            bool selected = (idx == state->log_cursor);
            if(selected) {
                canvas_set_color(canvas, ColorBlack);
                canvas_draw_box(canvas, 0, y - 1, SCREEN_W, 10);
                canvas_set_color(canvas, ColorWhite);
            } else {
                canvas_set_color(canvas, ColorBlack);
            }
            const SpeciesInfo* sp = game_species(idx);
            bool seen = (state->save.seen_mask & (1u << idx)) != 0;
            canvas_set_font(canvas, FontSecondary);
            if(seen) {
                canvas_draw_str_aligned(canvas, 6, y, AlignLeft, AlignTop, sp->name);
                snprintf(buf, sizeof(buf), "%ucm", (unsigned)state->save.species_best_cm[idx]);
                canvas_draw_str_aligned(canvas, SCREEN_W - 6, y, AlignRight, AlignTop, buf);
            } else {
                canvas_draw_str_aligned(canvas, 6, y, AlignLeft, AlignTop, "?????");
                canvas_draw_str_aligned(canvas, SCREEN_W - 6, y, AlignRight, AlignTop, "???");
            }
            canvas_set_color(canvas, ColorBlack);
        }
    }
}

// ---------------------------------------------------------------------------
// Screen: cast (hold OK to pull the rod back, release to cast)
// ---------------------------------------------------------------------------

static void draw_cast(Canvas* canvas, const GameState* state) {
    char left[24];
    char right[24];
    snprintf(left, sizeof(left), "CAST %u/%u", (unsigned)game_cast_number(state), TRIP_CASTS);
    snprintf(right, sizeof(right), "COINS %lu", (unsigned long)state->save.coins);
    draw_status(canvas, left, right);

    draw_cloud(canvas, 44 + (int32_t)((state->now_ms / 180u) % 120u), 9);
    draw_water(canvas, state, WATER_Y, WATER_BOTTOM);
    draw_seabed(canvas, state, SEABED_Y);
    draw_ambient_fish(canvas, state, 22, 48, WATER_BOTTOM);

    // The rod itself is the power meter: holding OK pulls it back further and
    // further; releasing casts with the loaded power.
    int32_t pull = state->cast_charging ? game_power(state) : 0;
    draw_boat_pull(canvas, BOAT_X, WATER_Y, pull);
    int32_t tip_x = 0;
    int32_t tip_y = 0;
    boat_tip_pull(BOAT_X, WATER_Y, pull, &tip_x, &tip_y);

    // Weak sweet-spot posts on the waterline: one per zone (near/mid/far).
    canvas_set_color(canvas, ColorBlack);
    for(uint8_t z = 0; z < 3; z++) {
        int32_t sx = game_cast_sweet_x(z);
        canvas_draw_line(canvas, sx, WATER_Y - 2, sx, WATER_Y - 1);
    }

    if(state->cast_charging) {
        int32_t px = game_cast_x(state);
        bool sweet = game_cast_sweet(state);

        // Dotted arc from the loaded rod tip to the landing marker.
        for(int32_t k = 1; k <= 4; k++) {
            int32_t t = k * 250;
            int32_t ax = tip_x + ((px - tip_x) * t) / 1000;
            int32_t ay = tip_y + ((WATER_Y - tip_y) * t) / 1000 - arc_offset(t);
            if(ay < WATER_Y - 10) ay = WATER_Y - 10; // keep the arc below the status line
            canvas_draw_dot(canvas, ax, ay);
        }

        if(sweet) {
            // Inside the sweet-spot window: the marker turns into a solid
            // target with a glint, blinking sparks and a wider ripple.
            canvas_draw_box(canvas, px - 1, WATER_Y - 4, 3, 3);
            canvas_set_color(canvas, ColorWhite);
            canvas_draw_dot(canvas, px, WATER_Y - 3);
            canvas_set_color(canvas, ColorBlack);
            if(((state->now_ms / 140u) % 2u) == 0) {
                canvas_draw_dot(canvas, px - 4, WATER_Y - 3);
                canvas_draw_dot(canvas, px + 4, WATER_Y - 3);
            }
            draw_ripple(canvas, px, WATER_Y, true);
        } else {
            // Normal landing marker: a chevron pointing at the waterline and
            // a small ripple.
            canvas_draw_line(canvas, px - 2, WATER_Y - 4, px, WATER_Y - 2);
            canvas_draw_line(canvas, px + 2, WATER_Y - 4, px, WATER_Y - 2);
            canvas_draw_line(canvas, px - 3, WATER_Y + 1, px - 1, WATER_Y + 1);
            canvas_draw_line(canvas, px + 1, WATER_Y + 1, px + 3, WATER_Y + 1);
        }
    }
}

// ---------------------------------------------------------------------------
// Screen: wait (lure sinks, a fish swims in, nibbles, bites)
// ---------------------------------------------------------------------------

static void draw_wait(Canvas* canvas, const GameState* state) {
    char left[24];
    char right[24];
    snprintf(left, sizeof(left), "CAST %u/%u", (unsigned)game_cast_number(state), TRIP_CASTS);
    snprintf(right, sizeof(right), "COINS %lu", (unsigned long)state->save.coins);
    draw_status(canvas, left, right);

    draw_cloud(canvas, 44 + (int32_t)((state->now_ms / 180u) % 120u), 9);
    draw_water(canvas, state, WATER_Y, WATER_BOTTOM);
    draw_seabed(canvas, state, SEABED_Y);
    draw_ambient_fish(canvas, state, 22, 48, WATER_BOTTOM);

    // The rod snaps forward on release and settles while the lure flies.
    bool flying = state->lure_age_ms < CAST_FLIGHT_MS;
    bool submerged = !flying;
    int32_t follow = flying ? (4 * (CAST_FLIGHT_MS - state->lure_age_ms)) / CAST_FLIGHT_MS : 0;
    draw_boat(canvas, BOAT_X, WATER_Y, follow);

    int32_t tip_x = 0;
    int32_t tip_y = 0;
    boat_tip(BOAT_X, WATER_Y, follow, &tip_x, &tip_y);

    int32_t lx = state->float_x;
    int32_t ly = game_lure_y(state);

    canvas_set_color(canvas, ColorBlack);
    if(flying) {
        int32_t t = state->lure_age_ms * 1000 / CAST_FLIGHT_MS;
        lx = tip_x + ((state->float_x - tip_x) * t) / 1000;
        ly = tip_y + ((WATER_Y - tip_y) * t) / 1000 - arc_offset(t);
        canvas_draw_line(canvas, tip_x, tip_y, lx, ly);
        draw_lure(canvas, lx, ly);
    } else {
        int32_t since = state->lure_age_ms - CAST_FLIGHT_MS;
        if(since >= 0 && since < 380) {
            draw_ripple(canvas, state->float_x, WATER_Y, since < 200);
        }
        canvas_draw_line(canvas, tip_x, tip_y, lx, ly);
        if(!state->biting) draw_lure(canvas, lx, ly);
    }

    // The fish that will take the lure: swims in from the right, hovers next
    // to the lure, nudges it on nibbles and takes it on the bite.
    if(submerged) {
        int32_t arrive = state->wait_delay_ms - (state->quiet_mode ? 250 : 500);
        int32_t start = state->quiet_mode ? arrive - 850 : 0;
        if(start < 0) start = 0;
        if(arrive <= start) arrive = start + 1;
        int32_t t = (state->wait_ms - start) * 1000 / (arrive - start);
        if(t < 0) t = 0;
        if(t > 1000) t = 1000;

        int32_t fx = lx + 5; // hover: nose a few pixels off the lure
        if(!state->biting) {
            int32_t hover_x = lx + 5;
            fx = 130 + ((hover_x - 130) * t) / 1000;
        }
        if(state->nibble_window_ms > 0 || state->nibble_anim_ms > 0) {
            // Nudge the lure: the nose reaches it, wiggling during the dip.
            fx = lx + 1;
            if(state->nibble_anim_ms > 0 && ((state->now_ms / 80u) % 2u) == 0) fx -= 1;
            if(state->nibble_anim_ms > 0) draw_ripple(canvas, state->float_x, WATER_Y, false);
        }
        if(state->biting) {
            fx = lx - 1; // the fish has the lure in its mouth
            if(((state->now_ms / 70u) % 2u) == 0) fx += 1;
            draw_ripple(canvas, state->float_x, WATER_Y, true);
        }

        int32_t fy = ly - 2;
        if(fy < WATER_Y - 1) fy = WATER_Y - 1;
        if(state->biting) {
            draw_fish(canvas, fx, fy, state->wait_fish_index, 1, false);
        } else {
            // Anonymous silhouette until the bite commits to a species.
            draw_unknown_fish(canvas, fx, fy, false);
        }

        if(state->biting) {
            bool show = state->bite_age_ms < 700 || ((state->now_ms / 150u) % 2u) == 0;
            if(show) {
                int32_t bx = lx + 4;
                if(bx > SCREEN_W - 11) bx = lx - 13;
                int32_t by = fy - 13;
                if(by < 8) by = 8;
                draw_bang_badge(canvas, bx, by);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Screen: fight (hold to reel, release on THRASH; the fish runs and dives)
// ---------------------------------------------------------------------------

static void draw_tension_gauge(Canvas* canvas, const GameState* state) {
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
    canvas_draw_line(canvas, slack_x, 53, slack_x, 55);
    canvas_draw_line(canvas, snap_x, 53, snap_x, 55);

    int32_t fill = tension * (gw - 4) / 1000;
    if(fill > 0) {
        if(danger && ((state->now_ms / 150u) % 2u) == 0) {
            canvas_draw_frame(canvas, gx + 2, gy + 2, (size_t)fill, 3);
        } else {
            canvas_draw_box(canvas, gx + 2, gy + 2, (size_t)fill, 3);
        }
    }
}

static void draw_fight(Canvas* canvas, const GameState* state) {
    char right[24];
    snprintf(right, sizeof(right), "CAST %u/%u", (unsigned)game_cast_number(state), TRIP_CASTS);
    draw_status(canvas, "FIGHT", right);

    draw_water(canvas, state, WATER_Y, HUD_Y - 1);
    draw_ambient_fish(canvas, state, 22, 48, HUD_Y - 1);

    bool warn_period = state->bursts_left > 0 && !state->bursting &&
                       state->burst_period_ms - state->burst_phase_ms <= THRASH_WARN_MS;
    bool running = state->bursting;
    bool flip = running || warn_period;

    int32_t tension = game_tension(state);
    int32_t bend = (tension * 6) / 1000;
    if(running) bend += 1;
    if(bend > 7) bend = 7;
    draw_boat(canvas, BOAT_X, WATER_Y, bend);
    int32_t tip_x = 0;
    int32_t tip_y = 0;
    boat_tip(BOAT_X, WATER_Y, bend, &tip_x, &tip_y);

    // Fish position follows the line out (distance) between the hook spot
    // and the boat; runs and turns add darts, dives and jitter on top.
    int32_t d = game_distance(state);
    int32_t cx = tip_x + ((state->float_x - tip_x) * d) / 1000;
    int32_t cy = WATER_Y + ((state->lure_depth_y - WATER_Y) * d) / 1000;
    int32_t jx = 0;
    int32_t dive = 0;
    if(running) {
        jx = ((state->now_ms / 60u) % 2u) ? 3 : 0;
        int32_t half = state->burst_len_ms / 2;
        if(half < 1) half = 1;
        if(state->burst_phase_ms < half) {
            dive = (3 * state->burst_phase_ms) / half;
        } else {
            dive = (3 * (state->burst_len_ms - state->burst_phase_ms)) / half;
        }
        if(dive < 0) dive = 0;
    } else if(warn_period) {
        jx = ((state->now_ms / 70u) % 2u) ? 2 : 0;
    }
    int32_t fx = cx - 6 + jx;
    int32_t fy = cy - 2 + dive;
    if(!running) fy += (int32_t)((state->now_ms / 300u) % 2u); // hover bob
    if(fy > 47) fy = 47; // stay above the HUD panel (top row 52)
    if(fy < WATER_Y - 1) fy = WATER_Y - 1;
    if(fx < 0) fx = 0;
    if(fx > SCREEN_W - 12) fx = SCREEN_W - 12;

    int32_t mouth_x = flip ? fx + 10 : fx + 1;
    int32_t mouth_y = fy + 2;
    int32_t sag = ((1000 - tension) * 4) / 1000;
    if(sag < 0) sag = 0;
    draw_line_sag(canvas, tip_x, tip_y, mouth_x, mouth_y, sag);

    if(flip) {
        // Bubbles streaming off the fish while it turns and runs.
        for(int32_t i = 0; i < 3; i++) {
            int32_t bx = fx + 2 + i * 4 + (int32_t)(((state->now_ms / 150u) + (uint32_t)i) % 2u);
            int32_t by = fy - 2 - i * 3 - (int32_t)((state->now_ms / 90u) % 3u);
            if(by < 20) by = 20;
            canvas_draw_circle(canvas, bx, by, 1);
        }
    }
    draw_fish(canvas, fx, fy, state->fish_index, 1, flip);

    // Alert bar in the sky, right of the boat.
    if(running || warn_period) {
        bool show = running || (((state->now_ms / 150u) % 2u) == 0);
        if(show) {
            canvas_set_color(canvas, ColorBlack);
            canvas_draw_box(canvas, 40, 8, 86, 10);
            canvas_set_color(canvas, ColorWhite);
            canvas_set_font(canvas, FontSecondary);
            canvas_draw_str_aligned(canvas, 83, 9, AlignCenter, AlignTop, "THRASH! LET GO");
            canvas_set_color(canvas, ColorBlack);
        }
    }

    // The gauge sits in a clean panel along the bottom of the screen.
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_box(canvas, 0, HUD_Y, SCREEN_W, HUD_H);
    draw_tension_gauge(canvas, state);
}

// ---------------------------------------------------------------------------
// Screen: result card (catch / snap / slack)
// ---------------------------------------------------------------------------

static void draw_result(Canvas* canvas, const GameState* state) {
    char buf[32];

    canvas_set_color(canvas, ColorBlack);

    if(state->result_kind == ResultCaught) {
        const SpeciesInfo* sp = game_species(state->result_fish);

        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(
            canvas,
            64,
            8,
            AlignCenter,
            AlignTop,
            state->result_perfect ? "PERFECT CATCH!" : "CAUGHT!");

        draw_fish(canvas, 12, 34, state->result_fish, 2, false);

        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 40, 18, AlignLeft, AlignTop, sp->name);

        canvas_set_font(canvas, FontSecondary);
        if(state->result_new_species) {
            snprintf(buf, sizeof(buf), "%s  NEW!", game_rarity_name(sp->rarity));
        } else {
            snprintf(buf, sizeof(buf), "%s", game_rarity_name(sp->rarity));
        }
        canvas_draw_str_aligned(canvas, 40, 30, AlignLeft, AlignTop, buf);

        snprintf(
            buf,
            sizeof(buf),
            "%ucm  +%luc",
            (unsigned)state->result_cm,
            (unsigned long)state->result_coins);
        canvas_draw_str_aligned(canvas, 40, 42, AlignLeft, AlignTop, buf);
    } else {
        const char* title = state->result_kind == ResultSnap ? "SNAP!" : "GOT AWAY";
        const char* msg = state->result_kind == ResultSnap ? "THE LINE BROKE" : "TOO MUCH SLACK";

        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 64, 14, AlignCenter, AlignTop, title);

        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, 64, 30, AlignCenter, AlignTop, msg);

        // The one that got away swims off to the right.
        int32_t drift = (int32_t)((state->now_ms / 50u) % 16u);
        draw_fish(canvas, 88 + drift, 46, state->result_fish, 1, true);
        draw_ripple(canvas, 88 + drift, 46, false);
    }
}

// ---------------------------------------------------------------------------
// Screen: trip summary
// ---------------------------------------------------------------------------

static void draw_summary(Canvas* canvas, const GameState* state) {
    char buf[32];
    canvas_set_color(canvas, ColorBlack);

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 6, 6, AlignLeft, AlignTop, "TRIP DONE");

    if(state->trip_new_best) {
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_box(canvas, 90, 4, 34, 11);
        canvas_set_color(canvas, ColorWhite);
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, 107, 6, AlignCenter, AlignTop, "BEST!");
        canvas_set_color(canvas, ColorBlack);
    }

    snprintf(buf, sizeof(buf), "%lu", (unsigned long)state->trip_score);
    canvas_set_font(canvas, FontBigNumbers);
    canvas_draw_str_aligned(canvas, 64, 18, AlignCenter, AlignTop, buf);

    canvas_set_font(canvas, FontSecondary);
    snprintf(
        buf,
        sizeof(buf),
        "CATCHES %u/%u",
        (unsigned)state->trip_catches,
        (unsigned)TRIP_CASTS);
    canvas_draw_str_aligned(canvas, 4, 38, AlignLeft, AlignTop, buf);
    snprintf(buf, sizeof(buf), "+%luc", (unsigned long)state->trip_coins);
    canvas_draw_str_aligned(canvas, SCREEN_W - 4, 38, AlignRight, AlignTop, buf);

    if(state->trip_best_cm > 0) {
        snprintf(buf, sizeof(buf), "BEST %ucm", (unsigned)state->trip_best_cm);
    } else {
        snprintf(buf, sizeof(buf), "BEST --");
    }
    canvas_draw_str_aligned(canvas, 4, 49, AlignLeft, AlignTop, buf);
    if(state->trip_new_species > 0) {
        snprintf(buf, sizeof(buf), "NEW x%u", (unsigned)state->trip_new_species);
        canvas_draw_str_aligned(canvas, SCREEN_W - 4, 49, AlignRight, AlignTop, buf);
    }
}

// ---------------------------------------------------------------------------
// Pause overlay
// ---------------------------------------------------------------------------

static void draw_pause(Canvas* canvas, const GameState* state) {
    static const char* const ITEMS[PauseCount] = {"RESUME", "SOUND", "QUIT TO DOCK"};

    canvas_set_color(canvas, ColorWhite);
    canvas_draw_box(canvas, 20, 8, 88, 48);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_frame(canvas, 20, 8, 88, 48);

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 12, AlignCenter, AlignTop, "PAUSED");

    canvas_set_font(canvas, FontSecondary);
    for(uint8_t i = 0; i < PauseCount; i++) {
        int32_t top = 26 + i * 9;
        if(i == state->pause_cursor) {
            canvas_set_color(canvas, ColorBlack);
            canvas_draw_box(canvas, 24, top - 1, 80, 10);
            canvas_set_color(canvas, ColorWhite);
        } else {
            canvas_set_color(canvas, ColorBlack);
        }
        if(i == PauseSound) {
            char buf[16];
            snprintf(buf, sizeof(buf), "SOUND %s", state->save.sound_on ? "ON" : "OFF");
            canvas_draw_str_aligned(canvas, 64, top, AlignCenter, AlignTop, buf);
        } else {
            canvas_draw_str_aligned(canvas, 64, top, AlignCenter, AlignTop, ITEMS[i]);
        }
    }
    canvas_set_color(canvas, ColorBlack);
}

// ---------------------------------------------------------------------------
// Draw entry point
// ---------------------------------------------------------------------------

void game_draw(Canvas* canvas, const GameState* state) {
    // The GUI resets the canvas before the draw callback, but clearing here
    // keeps the emulator's render path identical to the device.
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontSecondary);
    canvas_clear(canvas);

    switch(state->screen) {
    case ScreenTitle:
        draw_title(canvas, state);
        break;
    case ScreenModeSelect:
        draw_mode_select(canvas, state);
        break;
    case ScreenDock:
        draw_dock(canvas, state);
        break;
    case ScreenCast:
        draw_cast(canvas, state);
        break;
    case ScreenWait:
        draw_wait(canvas, state);
        break;
    case ScreenFight:
        draw_fight(canvas, state);
        break;
    case ScreenResult:
        draw_result(canvas, state);
        break;
    case ScreenSummary:
        draw_summary(canvas, state);
        break;
    }

    if(state->paused) {
        draw_pause(canvas, state);
    }
}