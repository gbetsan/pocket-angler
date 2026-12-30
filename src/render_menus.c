// Pocket Angler - the menu and card screens: title, mode selector, dock
// (cast / shop / log), result card, trip summary and the pause overlay.

#include "game.h"
#include "render_internal.h"

#include <stdio.h>

// ---------------------------------------------------------------------------
// Screen: title (boat bobbing, fish underneath)
// ---------------------------------------------------------------------------

void draw_title(Canvas* canvas, const GameState* state) {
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
    draw_fish_population(canvas, state, WATER_BOTTOM, true);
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

void draw_mode_select(Canvas* canvas, const GameState* state) {
    const ModeInfo* mode = game_mode_info(state->mode_index);

    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 6, AlignCenter, AlignTop, "SELECT MODE");

    // 4x7 chevron sprites replace the < > glyphs.
    draw_spr(canvas, &SPR_CHEV_L, 6, 22, 1, 0);
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 22, AlignCenter, AlignTop, mode->name);
    draw_spr(canvas, &SPR_CHEV_R, SCREEN_W - 6 - 4, 22, 1, 0);

    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 64, 35, AlignCenter, AlignTop, mode->tagline);

    // 3x3 pager dots with 3 px gaps (filled = current page).
    int32_t pages = (int32_t)game_mode_count();
    int32_t dots_w = pages * 3 + (pages - 1) * 3;
    int32_t dx = (SCREEN_W - dots_w) / 2;
    for(uint8_t i = 0; i < game_mode_count(); i++) {
        int32_t x = dx + (int32_t)i * 6;
        draw_spr(canvas, i == state->mode_index ? &SPR_PAGER_ON : &SPR_PAGER_OFF, x, 48, 1, 0);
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

static void draw_coins_row(Canvas* canvas, int32_t x, int32_t y, uint32_t coins) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%lu", (unsigned long)coins);
    draw_spr(canvas, &SPR_COIN_O, x, y, 1, 0);
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, x + 9, y, AlignLeft, AlignTop, buf);
}

static void draw_dock_tabs(Canvas* canvas, const GameState* state) {
    static const char* const TABS[DockTabCount] = {"CAST", "SHOP", "LOG"};
    static const Spr* const ICONS[DockTabCount] = {&SPR_TAB_CAST, &SPR_TAB_SHOP, &SPR_TAB_LOG};
    for(uint8_t i = 0; i < DockTabCount; i++) {
        int32_t x = 3 + i * 41;
        int32_t w = 40;
        bool selected = (i == state->dock_tab);
        if(selected) {
            canvas_set_color(canvas, ColorBlack);
            canvas_draw_box(canvas, x, 1, w, 11);
            canvas_set_color(canvas, ColorWhite);
        } else {
            canvas_set_color(canvas, ColorBlack);
        }
        // 8x8 tab icon at (x + 3, 2), inverted with the selected black bar.
        draw_spr(canvas, ICONS[i], x + 3, 2, 1, selected ? SPR_INVERT : 0u);
        if(selected) {
            canvas_set_color(canvas, ColorWhite);
        } else {
            canvas_set_color(canvas, ColorBlack);
        }
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, x + 26, 3, AlignCenter, AlignTop, TABS[i]);
        canvas_set_color(canvas, ColorBlack);
    }
}

void draw_dock(Canvas* canvas, const GameState* state) {
    char buf[32];
    canvas_set_color(canvas, ColorBlack);
    draw_dock_tabs(canvas, state);

    if(state->dock_tab == DockTabCast) {
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 64, 14, AlignCenter, AlignTop, "OLD DOCK");

        draw_coins_row(canvas, 4, 26, state->save.coins);
        canvas_set_color(canvas, ColorBlack);
        canvas_set_font(canvas, FontSecondary);
        snprintf(buf, sizeof(buf), "BEST %ucm", (unsigned)state->save.best_cm);
        canvas_draw_str_aligned(canvas, SCREEN_W - 4, 26, AlignRight, AlignTop, buf);

        snprintf(buf, sizeof(buf), "%u CASTS / TRIP", TRIP_CASTS);
        canvas_draw_str_aligned(canvas, 64, 35, AlignCenter, AlignTop, buf);

        draw_water(canvas, state, 46, 63);
    } else if(state->dock_tab == DockTabShop) {
        draw_coins_row(canvas, 4, 14, state->save.coins);
        canvas_set_color(canvas, ColorBlack);
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, SCREEN_W - 4, 14, AlignRight, AlignTop, "UPGRADES");

        static const Spr* const ITEM_ICONS[ShopItemCount] = {
            &SPR_ITEM_ROD,
            &SPR_ITEM_LINE,
            &SPR_ITEM_BAIT,
        };
        for(uint8_t i = 0; i < ShopItemCount; i++) {
            int32_t top = 26 + i * 11;
            bool selected = (i == state->shop_cursor);
            if(selected) {
                canvas_set_color(canvas, ColorBlack);
                canvas_draw_box(canvas, 0, top - 1, SCREEN_W, 10);
            }
            // 8x8 item icon, inverted with the selection bar.
            draw_spr(canvas, ITEM_ICONS[i], 4, top, 1, selected ? SPR_INVERT : 0u);
            if(selected) {
                canvas_set_color(canvas, ColorWhite);
            } else {
                canvas_set_color(canvas, ColorBlack);
            }
            canvas_set_font(canvas, FontSecondary);
            shop_row_text(state, i, buf, sizeof(buf));
            canvas_draw_str_aligned(canvas, 16, top, AlignLeft, AlignTop, buf);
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
            // 5x5-style normal frame A thumbnail at (6, y + 3); unseen species
            // are the same silhouette drawn as a 50% checker.
            uint8_t flags = seen ? 0u : SPR_CHECKER;
            if(selected) flags |= SPR_INVERT;
            draw_spr(canvas, fish_sprite(idx, false, false), 6, y + 3, 1, flags);
            if(selected) {
                canvas_set_color(canvas, ColorWhite);
            } else {
                canvas_set_color(canvas, ColorBlack);
            }
            canvas_set_font(canvas, FontSecondary);
            if(seen) {
                canvas_draw_str_aligned(canvas, 24, y, AlignLeft, AlignTop, sp->name);
                snprintf(buf, sizeof(buf), "%ucm", (unsigned)state->save.species_best_cm[idx]);
                canvas_draw_str_aligned(canvas, SCREEN_W - 6, y, AlignRight, AlignTop, buf);
            } else {
                canvas_draw_str_aligned(canvas, 24, y, AlignLeft, AlignTop, "?????");
                canvas_draw_str_aligned(canvas, SCREEN_W - 6, y, AlignRight, AlignTop, "???");
            }
            canvas_set_color(canvas, ColorBlack);
        }
    }
}

// ---------------------------------------------------------------------------
// Screen: result card (catch / snap / slack)
// ---------------------------------------------------------------------------

// Caught-fish card geometry (128x64 1-bit, Direction 3 design sheet rev 2:
// no bottom hint row, plate re-centred for the reclaimed 5 px).
#define CARD_CX 20
#define CARD_CY 37
#define CARD_HALO_X 2
#define CARD_HALO_Y 19
#define CARD_HALO_W 37
#define CARD_HALO_H 37

typedef enum {
    CardModeCatch = 0,
    CardModeLog,
} CardMode;

// Spark bitmaps (5x5 and 3x3, LSB first per row); stars come from SPR_STAR.
static const uint8_t CARD_SPARK_BITS[5] = {0x04, 0x0A, 0x1F, 0x0A, 0x04};
static const uint8_t CARD_SPARK_MINI_BITS[3] = {0x02, 0x07, 0x02};

// Radial 4x4-Bayer halo tables: 37x37 clip (x 2..38, y 19..55), 5 bytes per
// row, LSB first. BAYER[4][4] = {{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
// ink when ((r^2 - d^2) * K) / r^2 > BAYER[y&3][x&3] around (20, 37).

// r=10 K=8, 68 ink pixels
static const uint8_t HALO_R10_K8[37 * 5] = {
    0x00, 0x00, 0x00, 0x00, 0x00, // y=19
    0x00, 0x00, 0x00, 0x00, 0x00, // y=20
    0x00, 0x00, 0x00, 0x00, 0x00, // y=21
    0x00, 0x00, 0x00, 0x00, 0x00, // y=22
    0x00, 0x00, 0x00, 0x00, 0x00, // y=23
    0x00, 0x00, 0x00, 0x00, 0x00, // y=24
    0x00, 0x00, 0x00, 0x00, 0x00, // y=25
    0x00, 0x00, 0x00, 0x00, 0x00, // y=26
    0x00, 0x00, 0x00, 0x00, 0x00, // y=27
    0x00, 0x00, 0x04, 0x00, 0x00, // y=28
    0x00, 0x00, 0x00, 0x00, 0x00, // y=29
    0x00, 0x00, 0x15, 0x00, 0x00, // y=30
    0x00, 0x00, 0x00, 0x00, 0x00, // y=31
    0x00, 0x50, 0x55, 0x01, 0x00, // y=32
    0x00, 0x80, 0x08, 0x00, 0x00, // y=33
    0x00, 0x50, 0x55, 0x01, 0x00, // y=34
    0x00, 0x00, 0x22, 0x00, 0x00, // y=35
    0x00, 0x54, 0x55, 0x05, 0x00, // y=36
    0x00, 0x80, 0xAA, 0x00, 0x00, // y=37
    0x00, 0x50, 0x55, 0x01, 0x00, // y=38
    0x00, 0x00, 0x22, 0x00, 0x00, // y=39
    0x00, 0x54, 0x55, 0x05, 0x00, // y=40
    0x00, 0x80, 0x08, 0x00, 0x00, // y=41
    0x00, 0x50, 0x55, 0x01, 0x00, // y=42
    0x00, 0x00, 0x00, 0x00, 0x00, // y=43
    0x00, 0x40, 0x55, 0x00, 0x00, // y=44
    0x00, 0x00, 0x00, 0x00, 0x00, // y=45
    0x00, 0x00, 0x00, 0x00, 0x00, // y=46
    0x00, 0x00, 0x00, 0x00, 0x00, // y=47
    0x00, 0x00, 0x00, 0x00, 0x00, // y=48
    0x00, 0x00, 0x00, 0x00, 0x00, // y=49
    0x00, 0x00, 0x00, 0x00, 0x00, // y=50
    0x00, 0x00, 0x00, 0x00, 0x00, // y=51
    0x00, 0x00, 0x00, 0x00, 0x00, // y=52
    0x00, 0x00, 0x00, 0x00, 0x00, // y=53
    0x00, 0x00, 0x00, 0x00, 0x00, // y=54
    0x00, 0x00, 0x00, 0x00, 0x00, // y=55
};

// r=12 K=9, 111 ink pixels
static const uint8_t HALO_R12_K9[37 * 5] = {
    0x00, 0x00, 0x00, 0x00, 0x00, // y=19
    0x00, 0x00, 0x00, 0x00, 0x00, // y=20
    0x00, 0x00, 0x00, 0x00, 0x00, // y=21
    0x00, 0x00, 0x00, 0x00, 0x00, // y=22
    0x00, 0x00, 0x00, 0x00, 0x00, // y=23
    0x00, 0x00, 0x00, 0x00, 0x00, // y=24
    0x00, 0x00, 0x00, 0x00, 0x00, // y=25
    0x00, 0x00, 0x00, 0x00, 0x00, // y=26
    0x00, 0x00, 0x00, 0x00, 0x00, // y=27
    0x00, 0x40, 0x55, 0x00, 0x00, // y=28
    0x00, 0x00, 0x00, 0x00, 0x00, // y=29
    0x00, 0x50, 0x55, 0x01, 0x00, // y=30
    0x00, 0x00, 0x22, 0x00, 0x00, // y=31
    0x00, 0x54, 0x55, 0x05, 0x00, // y=32
    0x00, 0x80, 0xAA, 0x00, 0x00, // y=33
    0x00, 0x55, 0x55, 0x15, 0x00, // y=34
    0x00, 0xA0, 0x2A, 0x00, 0x00, // y=35
    0x00, 0x54, 0x55, 0x05, 0x00, // y=36
    0x00, 0xA8, 0xAA, 0x00, 0x00, // y=37
    0x00, 0x55, 0x55, 0x15, 0x00, // y=38
    0x00, 0xA0, 0x2A, 0x00, 0x00, // y=39
    0x00, 0x54, 0x55, 0x05, 0x00, // y=40
    0x00, 0x80, 0xAA, 0x00, 0x00, // y=41
    0x00, 0x50, 0x55, 0x01, 0x00, // y=42
    0x00, 0x00, 0x22, 0x00, 0x00, // y=43
    0x00, 0x54, 0x55, 0x05, 0x00, // y=44
    0x00, 0x00, 0x00, 0x00, 0x00, // y=45
    0x00, 0x00, 0x11, 0x00, 0x00, // y=46
    0x00, 0x00, 0x00, 0x00, 0x00, // y=47
    0x00, 0x00, 0x04, 0x00, 0x00, // y=48
    0x00, 0x00, 0x00, 0x00, 0x00, // y=49
    0x00, 0x00, 0x00, 0x00, 0x00, // y=50
    0x00, 0x00, 0x00, 0x00, 0x00, // y=51
    0x00, 0x00, 0x00, 0x00, 0x00, // y=52
    0x00, 0x00, 0x00, 0x00, 0x00, // y=53
    0x00, 0x00, 0x00, 0x00, 0x00, // y=54
    0x00, 0x00, 0x00, 0x00, 0x00, // y=55
};

// r=15 K=10, 198 ink pixels
static const uint8_t HALO_R15_K10[37 * 5] = {
    0x00, 0x00, 0x00, 0x00, 0x00, // y=19
    0x00, 0x00, 0x00, 0x00, 0x00, // y=20
    0x00, 0x00, 0x00, 0x00, 0x00, // y=21
    0x00, 0x00, 0x00, 0x00, 0x00, // y=22
    0x00, 0x00, 0x00, 0x00, 0x00, // y=23
    0x00, 0x40, 0x44, 0x00, 0x00, // y=24
    0x00, 0x00, 0x00, 0x00, 0x00, // y=25
    0x00, 0x10, 0x15, 0x01, 0x00, // y=26
    0x00, 0x00, 0x00, 0x00, 0x00, // y=27
    0x00, 0x54, 0x55, 0x05, 0x00, // y=28
    0x00, 0x80, 0x8A, 0x00, 0x00, // y=29
    0x00, 0x55, 0x55, 0x15, 0x00, // y=30
    0x00, 0xA0, 0x2A, 0x02, 0x00, // y=31
    0x40, 0x55, 0x55, 0x55, 0x00, // y=32
    0x00, 0xA8, 0xAA, 0x0A, 0x00, // y=33
    0x00, 0x55, 0x55, 0x15, 0x00, // y=34
    0x00, 0xA2, 0xAA, 0x02, 0x00, // y=35
    0x40, 0xD5, 0x5D, 0x55, 0x00, // y=36
    0x00, 0xA8, 0xAA, 0x0A, 0x00, // y=37
    0x00, 0x55, 0x55, 0x15, 0x00, // y=38
    0x00, 0xA2, 0xAA, 0x02, 0x00, // y=39
    0x40, 0xD5, 0x5D, 0x55, 0x00, // y=40
    0x00, 0xA8, 0xAA, 0x0A, 0x00, // y=41
    0x00, 0x55, 0x55, 0x15, 0x00, // y=42
    0x00, 0xA0, 0x2A, 0x02, 0x00, // y=43
    0x40, 0x55, 0x55, 0x55, 0x00, // y=44
    0x00, 0x80, 0x8A, 0x00, 0x00, // y=45
    0x00, 0x50, 0x55, 0x01, 0x00, // y=46
    0x00, 0x00, 0x00, 0x00, 0x00, // y=47
    0x00, 0x54, 0x55, 0x05, 0x00, // y=48
    0x00, 0x00, 0x00, 0x00, 0x00, // y=49
    0x00, 0x00, 0x11, 0x00, 0x00, // y=50
    0x00, 0x00, 0x00, 0x00, 0x00, // y=51
    0x00, 0x00, 0x00, 0x00, 0x00, // y=52
    0x00, 0x00, 0x00, 0x00, 0x00, // y=53
    0x00, 0x00, 0x00, 0x00, 0x00, // y=54
    0x00, 0x00, 0x00, 0x00, 0x00, // y=55
};

// r=18 K=12, 349 ink pixels
static const uint8_t HALO_R18_K12[37 * 5] = {
    0x00, 0x00, 0x00, 0x00, 0x00, // y=19
    0x00, 0x00, 0x04, 0x00, 0x00, // y=20
    0x00, 0x00, 0x00, 0x00, 0x00, // y=21
    0x00, 0x10, 0x11, 0x01, 0x00, // y=22
    0x00, 0x00, 0x00, 0x00, 0x00, // y=23
    0x00, 0x54, 0x55, 0x05, 0x00, // y=24
    0x00, 0x80, 0x88, 0x00, 0x00, // y=25
    0x00, 0x55, 0x55, 0x15, 0x00, // y=26
    0x00, 0x20, 0x2A, 0x02, 0x00, // y=27
    0x40, 0x55, 0x55, 0x55, 0x00, // y=28
    0x80, 0xA8, 0xAA, 0x0A, 0x00, // y=29
    0x50, 0x55, 0x57, 0x55, 0x01, // y=30
    0x00, 0xAA, 0xAA, 0x22, 0x00, // y=31
    0x54, 0xDD, 0xDF, 0x55, 0x05, // y=32
    0x80, 0xAA, 0xAA, 0x8A, 0x00, // y=33
    0x50, 0x75, 0x77, 0x55, 0x01, // y=34
    0x00, 0xAA, 0xAA, 0x2A, 0x00, // y=35
    0x54, 0xFD, 0xFF, 0x55, 0x05, // y=36
    0x80, 0xAA, 0xAA, 0xAA, 0x00, // y=37
    0x50, 0x75, 0x77, 0x57, 0x01, // y=38
    0x00, 0xAA, 0xAA, 0x2A, 0x00, // y=39
    0x54, 0xDD, 0xFF, 0x55, 0x05, // y=40
    0x80, 0xAA, 0xAA, 0x8A, 0x00, // y=41
    0x50, 0x75, 0x77, 0x55, 0x01, // y=42
    0x00, 0xAA, 0xAA, 0x22, 0x00, // y=43
    0x40, 0xD5, 0xDD, 0x55, 0x00, // y=44
    0x80, 0xA8, 0xAA, 0x0A, 0x00, // y=45
    0x00, 0x55, 0x55, 0x15, 0x00, // y=46
    0x00, 0x20, 0x2A, 0x02, 0x00, // y=47
    0x40, 0x55, 0x55, 0x55, 0x00, // y=48
    0x00, 0x80, 0x88, 0x00, 0x00, // y=49
    0x00, 0x51, 0x55, 0x11, 0x00, // y=50
    0x00, 0x00, 0x00, 0x00, 0x00, // y=51
    0x00, 0x44, 0x55, 0x04, 0x00, // y=52
    0x00, 0x00, 0x00, 0x00, 0x00, // y=53
    0x00, 0x00, 0x00, 0x00, 0x00, // y=54
    0x00, 0x00, 0x00, 0x00, 0x00, // y=55
};

// r=20 K=12, 432 ink pixels
static const uint8_t HALO_R20_K12[37 * 5] = {
    0x00, 0x00, 0x00, 0x00, 0x00, // y=19
    0x00, 0x44, 0x55, 0x04, 0x00, // y=20
    0x00, 0x00, 0x00, 0x00, 0x00, // y=21
    0x00, 0x51, 0x55, 0x11, 0x00, // y=22
    0x00, 0x00, 0x02, 0x00, 0x00, // y=23
    0x40, 0x55, 0x55, 0x55, 0x00, // y=24
    0x00, 0x88, 0xAA, 0x08, 0x00, // y=25
    0x50, 0x55, 0x55, 0x55, 0x01, // y=26
    0x00, 0xA2, 0xAA, 0x02, 0x00, // y=27
    0x54, 0xD5, 0x5D, 0x55, 0x05, // y=28
    0x80, 0xAA, 0xAA, 0x8A, 0x00, // y=29
    0x50, 0x55, 0x77, 0x55, 0x01, // y=30
    0x00, 0xAA, 0xAA, 0x2A, 0x00, // y=31
    0x54, 0xDD, 0xDF, 0x55, 0x05, // y=32
    0x80, 0xAA, 0xAA, 0xAA, 0x00, // y=33
    0x55, 0x75, 0x77, 0x57, 0x15, // y=34
    0xA0, 0xAA, 0xAA, 0x2A, 0x00, // y=35
    0x54, 0xFD, 0xFF, 0x5D, 0x05, // y=36
    0x88, 0xAA, 0xAA, 0xAA, 0x00, // y=37
    0x55, 0x75, 0x77, 0x57, 0x15, // y=38
    0xA0, 0xAA, 0xAA, 0x2A, 0x00, // y=39
    0x54, 0xDD, 0xFF, 0x5D, 0x05, // y=40
    0x80, 0xAA, 0xAA, 0xAA, 0x00, // y=41
    0x50, 0x75, 0x77, 0x55, 0x01, // y=42
    0x00, 0xAA, 0xAA, 0x2A, 0x00, // y=43
    0x54, 0xDD, 0xDD, 0x55, 0x05, // y=44
    0x80, 0xAA, 0xAA, 0x8A, 0x00, // y=45
    0x50, 0x55, 0x55, 0x55, 0x01, // y=46
    0x00, 0xA2, 0xAA, 0x02, 0x00, // y=47
    0x40, 0x55, 0x55, 0x55, 0x00, // y=48
    0x00, 0x88, 0xAA, 0x08, 0x00, // y=49
    0x00, 0x55, 0x55, 0x15, 0x00, // y=50
    0x00, 0x00, 0x02, 0x00, 0x00, // y=51
    0x00, 0x54, 0x55, 0x05, 0x00, // y=52
    0x00, 0x00, 0x00, 0x00, 0x00, // y=53
    0x00, 0x10, 0x11, 0x01, 0x00, // y=54
    0x00, 0x00, 0x00, 0x00, 0x00, // y=55
};

static void draw_bitmap_rows(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    const uint8_t* rows,
    int32_t w,
    int32_t h) {
    for(int32_t row = 0; row < h; row++) {
        uint8_t bits = rows[row];
        int32_t col = 0;
        while(col < w) {
            if(bits & (1u << col)) {
                int32_t start = col;
                while(col < w && (bits & (1u << col))) col++;
                canvas_draw_box(canvas, x + start, y + row, (size_t)(col - start), 1);
            } else {
                col++;
            }
        }
    }
}

static const uint8_t* halo_table_for(Rarity rarity, uint32_t now_ms) {
    switch(rarity) {
    case RarityUncommon:
        return HALO_R12_K9;
    case RarityRare:
        return HALO_R15_K10;
    case RarityLegendary:
        return ((now_ms / 150u) & 1u) != 0 ? HALO_R20_K12 : HALO_R18_K12;
    case RarityCommon:
    default:
        return HALO_R10_K8;
    }
}

// Catch-card fish: the outlined normal frame A sprite at 2x, centred on
// CARD_CX/CARD_CY. Its opaque area (ink body + 1-px white outline, 2 px on
// screen) is also the region the halo dots leave clear.
static const Spr* card_fish_sprite(uint8_t index) {
    return SPR_FISH_O[index < FISH_SPECIES_COUNT ? index : 0];
}

static int32_t card_fish_x(const Spr* spr) {
    return CARD_CX - ((int32_t)spr->w * 2) / 2;
}

static int32_t card_fish_y(const Spr* spr) {
    return CARD_CY - ((int32_t)spr->h * 2) / 2;
}

static bool card_fish_at(const Spr* spr, int32_t fx, int32_t fy, int32_t x, int32_t y) {
    int32_t dx = x - fx;
    int32_t dy = y - fy;
    if(dx < 0 || dy < 0) return false;
    int32_t col = dx / 2;
    int32_t row = dy / 2;
    if(col >= (int32_t)spr->w || row >= (int32_t)spr->h) return false;
    uint16_t idx = (uint16_t)(row * spr->rb + (col >> 3));
    uint8_t bit = (uint8_t)(1u << (col & 7));
    return ((spr->ink[idx] | spr->mask[idx]) & bit) != 0;
}

static void draw_catch_frame(Canvas* canvas, Rarity rarity, uint32_t now_ms) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_frame(canvas, 0, 0, SCREEN_W, 64);

    if(rarity == RarityUncommon) {
        // Four 2 px-thick corner brackets (8 px along each edge).
        canvas_draw_box(canvas, 0, 0, 8, 2);
        canvas_draw_box(canvas, 0, 0, 2, 8);
        canvas_draw_box(canvas, SCREEN_W - 8, 0, 8, 2);
        canvas_draw_box(canvas, SCREEN_W - 2, 0, 2, 8);
        canvas_draw_box(canvas, 0, 62, 8, 2);
        canvas_draw_box(canvas, 0, 56, 2, 8);
        canvas_draw_box(canvas, SCREEN_W - 8, 62, 8, 2);
        canvas_draw_box(canvas, SCREEN_W - 2, 56, 2, 8);
        return;
    }
    if(rarity != RarityRare && rarity != RarityLegendary) return;

    // Double frame with a 2 px gutter.
    canvas_draw_frame(canvas, 3, 3, 122, 59);
    if(rarity == RarityRare) {
        canvas_draw_dot(canvas, 18, 1);
        canvas_draw_dot(canvas, 109, 1);
        canvas_draw_dot(canvas, 18, 62);
        canvas_draw_dot(canvas, 109, 62);
        return;
    }

    // Legendary: creeping diagonal hatch through the 2 px gutter.
    uint32_t phase = (now_ms / 100u) & 3u;
    for(int32_t y = 1; y <= 62; y++) {
        bool top_or_bottom = (y < 3 || y > 61);
        int32_t spans[2][2] = {{1, top_or_bottom ? 126 : 2}, {125, 126}};
        int32_t span_count = top_or_bottom ? 1 : 2;
        for(int32_t s = 0; s < span_count; s++) {
            for(int32_t x = spans[s][0]; x <= spans[s][1]; x++) {
                if((((uint32_t)(x + y) + phase) & 3u) == 0u) {
                    canvas_draw_dot(canvas, x, y);
                }
            }
        }
    }
}

static uint8_t catch_species_index(const GameState* state, CardMode mode) {
    if(mode == CardModeLog) {
        return state->log_cursor < SPECIES_COUNT ? state->log_cursor : 0;
    }
    return state->result_fish;
}

static void draw_catch_band(Canvas* canvas, const GameState* state, CardMode mode) {
    static const char* const ZONE_TAG[3] = {"NEAR", "MID", "DEEP"};
    char chip_buf[24];
    const char* title = "CAUGHT!";
    const char* chip = NULL;
    const Spr* chip_badge = NULL;
    int32_t span_left;

    canvas_set_color(canvas, ColorBlack);
    canvas_draw_box(canvas, 2, 2, 124, 12);

    if(mode == CardModeLog) {
        // Log detail: full-width title span (no habitat tag), chip is the
        // per-species catch count and is always fully visible.
        snprintf(
            chip_buf,
            sizeof(chip_buf),
            "CAUGHT x%u",
            (unsigned)state->save.species_caught[catch_species_index(state, mode)]);
        title = "FISH LOG";
        chip = chip_buf;
        span_left = 2;
    } else {
        uint8_t zone = state->result_zone < 3 ? state->result_zone : 2;
        const char* tag = ZONE_TAG[zone];
        canvas_set_color(canvas, ColorWhite);
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str(canvas, 5, 12, tag);
        int32_t tag_w = (int32_t)canvas_string_width(canvas, tag);
        span_left = 5 + tag_w + 4;
        if(state->result_first_catch) {
            title = "FIRST CATCH!";
        } else if(state->result_new_species) {
            chip = "NEW!";
            chip_badge = &SPR_BADGE_NEW;
        } else if(state->result_new_best) {
            chip = "BEST!";
            chip_badge = &SPR_BADGE_BEST;
        }
    }
    canvas_set_font(canvas, FontPrimary);
    int32_t chip_w = 0;
    int32_t chip_right = 126; // title span ends at the band's right edge
    if(chip) {
        chip_w = (int32_t)canvas_string_width(canvas, chip) + 8 + (chip_badge ? 8 : 0);
        chip_right = 125 - chip_w;
    }

    int32_t title_w = (int32_t)canvas_string_width(canvas, title);
    int32_t title_x = (span_left + chip_right - title_w + 1) / 2;
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_str(canvas, title_x, 12, title);

    if(chip) {
        int32_t vis = chip_w;
        if(mode == CardModeCatch) {
            int32_t age = state->result_age_ms;
            vis = 0;
            if(age >= 260) {
                vis = chip_w;
            } else if(age >= 120) {
                vis = (chip_w * (age - 120)) / 140;
            }
            if(vis > chip_w) vis = chip_w;
        }
        if(vis > 0) {
            canvas_set_color(canvas, ColorWhite);
            canvas_draw_box(canvas, 125 - vis, 2, (size_t)vis, 12);
        }
        // Badge and text stay at their final slots; ink over the black band
        // vanishes, so the chip wipes in from the right without a clip API.
        if(chip_badge) {
            draw_spr(canvas, chip_badge, chip_right + 3, 5, 1, 0);
        }
        canvas_set_color(canvas, ColorBlack);
        canvas_set_font(canvas, FontPrimary);
        int32_t badge_w = chip_badge ? 8 : 0;
        int32_t text_w = (int32_t)canvas_string_width(canvas, chip);
        int32_t text_x = chip_right + badge_w + (chip_w - badge_w - text_w) / 2;
        canvas_draw_str(canvas, text_x, 12, chip);
    }
    canvas_set_color(canvas, ColorBlack);
}

static void draw_catch_halo(
    Canvas* canvas,
    const uint8_t* table,
    const Spr* fish,
    int32_t fx,
    int32_t fy) {
    canvas_set_color(canvas, ColorBlack);
    for(int32_t row = 0; row < CARD_HALO_H; row++) {
        int32_t y = CARD_HALO_Y + row;
        const uint8_t* bits = &table[row * 5];
        int32_t run_x = -1;
        for(int32_t col = 0; col <= CARD_HALO_W; col++) {
            bool ink = false;
            if(col < CARD_HALO_W) {
                int32_t x = CARD_HALO_X + col;
                ink = ((bits[col >> 3] >> (col & 7)) & 1u) != 0 && !card_fish_at(fish, fx, fy, x, y);
            }
            if(ink && run_x < 0) {
                run_x = CARD_HALO_X + col;
            } else if(!ink && run_x >= 0) {
                canvas_draw_box(
                    canvas, run_x, y, (size_t)(CARD_HALO_X + col - run_x), 1);
                run_x = -1;
            }
        }
    }
}

static void draw_catch_ring(Canvas* canvas, int32_t age) {
    if(age < 100 || age >= 500) return;
    int32_t h = 3 + (13 * (age - 100)) / 400;
    if(h > 16) h = 16;
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_frame(
        canvas, CARD_CX - h, CARD_CY - h, (size_t)(2 * h + 1), (size_t)(2 * h + 1));
}

// Reveal flash: the outlined fish with ink/white swapped, so the body pops
// white inside a 2 px black ring.
static void draw_catch_fish_flash(
    Canvas* canvas,
    const Spr* fish,
    int32_t fx,
    int32_t fy) {
    draw_spr(canvas, fish, fx, fy, 2, SPR_INVERT);
}

static void draw_catch_stars(Canvas* canvas) {
    static const int8_t STAR_X[4] = {5, 30, 5, 30};
    static const int8_t STAR_Y[4] = {20, 20, 49, 49};

    // 7x7 white diamond notch around each star clears the halo / ring under it.
    canvas_set_color(canvas, ColorWhite);
    for(uint8_t i = 0; i < 4; i++) {
        int32_t cx = STAR_X[i] + 2;
        int32_t cy = STAR_Y[i] + 2;
        for(int32_t dy = -3; dy <= 3; dy++) {
            int32_t half = 3 - (dy < 0 ? -dy : dy);
            canvas_draw_box(canvas, cx - half, cy + dy, (size_t)(2 * half + 1), 1);
        }
    }
    for(uint8_t i = 0; i < 4; i++) {
        draw_spr(canvas, &SPR_STAR, STAR_X[i], STAR_Y[i], 1, 0);
    }
}

// 1 px 4-neighbour white clearance around a small bitmap so sparks read over
// the halo and the expanding ring.
static void draw_bitmap_outline_white(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    const uint8_t* rows,
    int32_t w,
    int32_t h) {
    canvas_set_color(canvas, ColorWhite);
    for(int32_t row = 0; row < h; row++) {
        uint8_t bits = rows[row];
        for(int32_t col = 0; col < w; col++) {
            if(!(bits & (1u << col))) continue;
            int32_t px = x + col;
            int32_t py = y + row;
            canvas_draw_dot(canvas, px - 1, py);
            canvas_draw_dot(canvas, px + 1, py);
            canvas_draw_dot(canvas, px, py - 1);
            canvas_draw_dot(canvas, px, py + 1);
        }
    }
    canvas_set_color(canvas, ColorBlack);
}

static void draw_catch_sparks(Canvas* canvas, Rarity rarity, int32_t age) {
    static const int8_t SPARK_DX[5] = {-10, 10, -10, 10, 0};
    static const int8_t SPARK_DY[5] = {-8, -8, 8, 8, -13};

    int32_t count = (int32_t)rarity + 2;
    if(count > 5) count = 5;
    for(int32_t i = 0; i < count; i++) {
        int32_t a = age - (100 + i * 20);
        if(a < 0 || a >= 240) continue;
        int32_t cx = CARD_CX + SPARK_DX[i];
        int32_t cy = CARD_CY + SPARK_DY[i];
        if(((a / 80) % 2) == 0) {
            draw_bitmap_outline_white(canvas, cx - 2, cy - 2, CARD_SPARK_BITS, 5, 5);
            draw_bitmap_rows(canvas, cx - 2, cy - 2, CARD_SPARK_BITS, 5, 5);
        } else {
            draw_bitmap_outline_white(
                canvas, cx - 1, cy - 1, CARD_SPARK_MINI_BITS, 3, 3);
            draw_bitmap_rows(canvas, cx - 1, cy - 1, CARD_SPARK_MINI_BITS, 3, 3);
        }
    }
}

static void draw_catch_info(
    Canvas* canvas,
    const GameState* state,
    const SpeciesInfo* sp,
    CardMode mode) {
    char buf[32];
    int32_t age = mode == CardModeLog ? 528 : state->result_age_ms;
    canvas_set_color(canvas, ColorBlack);

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 40, 28, sp->name);

    canvas_set_font(canvas, FontSecondary);
    const char* rarity = game_rarity_name(sp->rarity);
    canvas_draw_str(canvas, 40, 38, rarity);
    int32_t pip_x = 40 + (int32_t)canvas_string_width(canvas, rarity) + 4;
    int32_t pips = (int32_t)sp->rarity + 1;
    if(pips > 4) pips = 4;
    for(int32_t i = 0; i < pips; i++) {
        int32_t start = 160 + i * 80;
        if(age < start) continue;
        int32_t y = (age - start < 50) ? 31 : 32; // 1 px pop hop
        draw_spr(canvas, &SPR_STAR, pip_x + i * 7, y, 1, 0);
    }
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontSecondary);

    if(mode == CardModeLog) {
        // Log detail: BEST <BigNumbers> cm replaces the size + coins row.
        uint8_t idx = catch_species_index(state, mode);
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str(canvas, 40, 55, "BEST");
        int32_t best_w = (int32_t)canvas_string_width(canvas, "BEST");
        int32_t digits_x = 40 + best_w + 4;
        canvas_set_font(canvas, FontBigNumbers);
        snprintf(buf, sizeof(buf), "%u", (unsigned)state->save.species_best_cm[idx]);
        canvas_draw_str(canvas, digits_x, 55, buf);
        int32_t size_w = (int32_t)canvas_string_width(canvas, buf);
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str(canvas, digits_x + size_w + 4, 55, "cm");
        canvas_set_color(canvas, ColorBlack);
        return;
    }

    canvas_set_font(canvas, FontBigNumbers);
    snprintf(buf, sizeof(buf), "%u", (unsigned)state->result_cm);
    canvas_draw_str(canvas, 40, 55, buf);
    int32_t size_w = (int32_t)canvas_string_width(canvas, buf);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 40 + size_w + 4, 55, "cm");

    canvas_set_font(canvas, FontPrimary);
    snprintf(buf, sizeof(buf), "+%lu", (unsigned long)state->result_coins);
    int32_t coins_w = (int32_t)canvas_string_width(canvas, buf);
    int32_t coins_x = 124 - coins_w;
    canvas_draw_str(canvas, coins_x, 55, buf);

    // 5x5 coin sprite centred 8 px left of the receipt.
    int32_t coin_cx = coins_x - 8;
    draw_spr(canvas, &SPR_COIN, coin_cx - 2, 49, 1, 0);
}

static void draw_catch_card(Canvas* canvas, const GameState* state, CardMode mode) {
    uint8_t fish = catch_species_index(state, mode);
    const SpeciesInfo* sp = game_species(fish);
    int32_t age = mode == CardModeLog ? 528 : state->result_age_ms;
    const Spr* fish_spr = card_fish_sprite(fish);
    const int32_t fx = card_fish_x(fish_spr);
    const int32_t fy = card_fish_y(fish_spr);

    // Layer order follows the design sheet: rarity frame, band (tag, title,
    // chip), halo, ring, fish, stars, sparks, right-hand text column.
    draw_catch_frame(canvas, sp->rarity, state->now_ms);
    draw_catch_band(canvas, state, mode);
    draw_catch_halo(canvas, halo_table_for(sp->rarity, state->now_ms), fish_spr, fx, fy);
    draw_catch_ring(canvas, age);
    if(age < 100) {
        draw_catch_fish_flash(canvas, fish_spr, fx, fy);
    } else {
        draw_spr(canvas, fish_spr, fx, fy, 2, 0);
    }
    if(sp->rarity == RarityLegendary) draw_catch_stars(canvas);
    draw_catch_sparks(canvas, sp->rarity, age);
    draw_catch_info(canvas, state, sp, mode);
}

void draw_log_detail(Canvas* canvas, const GameState* state) {
    draw_catch_card(canvas, state, CardModeLog);
}

void draw_result(Canvas* canvas, const GameState* state) {
    if(state->result_kind == ResultCaught) {
        draw_catch_card(canvas, state, CardModeCatch);
        return;
    }

    canvas_set_color(canvas, ColorBlack);
    const char* title = state->result_kind == ResultSnap ? "SNAP!" : "GOT AWAY";
    const char* msg = state->result_kind == ResultSnap ? "THE LINE BROKE" : "TOO MUCH SLACK";

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 14, AlignCenter, AlignTop, title);

    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 64, 30, AlignCenter, AlignTop, msg);

    // The one that got away swims off to the right.
    int32_t drift = (int32_t)((state->now_ms / 50u) % 16u);
    bool large = fish_is_large(state->result_fish, state->result_cm);
    draw_fish(canvas, 88 + drift, 46, state->result_fish, large, false, 1, true);
    draw_ripple(canvas, 88 + drift, 46, false);
}

// ---------------------------------------------------------------------------
// Screen: trip summary
// ---------------------------------------------------------------------------

void draw_summary(Canvas* canvas, const GameState* state) {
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

void draw_pause(Canvas* canvas, const GameState* state) {
    static const char* const ITEMS[PauseCount] = {"RESUME", "SOUND", "QUIT TO DOCK"};

    canvas_set_color(canvas, ColorWhite);
    canvas_draw_box(canvas, 20, 8, 88, 48);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_frame(canvas, 20, 8, 88, 48);

    // Title with the 8x8 pause mark to its left, centred as one group.
    canvas_set_font(canvas, FontPrimary);
    int32_t title_w = (int32_t)canvas_string_width(canvas, "PAUSED");
    int32_t title_x = 64 - (8 + 3 + title_w) / 2;
    draw_spr(canvas, &SPR_PAUSE, title_x, 11, 1, 0);
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, title_x + 11, 12, AlignLeft, AlignTop, "PAUSED");

    canvas_set_font(canvas, FontSecondary);
    for(uint8_t i = 0; i < PauseCount; i++) {
        int32_t top = 26 + i * 9;
        bool selected = (i == state->pause_cursor);
        if(selected) {
            canvas_set_color(canvas, ColorBlack);
            canvas_draw_box(canvas, 24, top - 1, 80, 10);
        }
        if(i == PauseSound) {
            char buf[16];
            snprintf(buf, sizeof(buf), "SOUND %s", state->save.sound_on ? "ON" : "OFF");
            canvas_set_font(canvas, FontSecondary);
            int32_t text_w = (int32_t)canvas_string_width(canvas, buf);
            int32_t left = 64 - (8 + 3 + text_w) / 2;
            draw_spr(
                canvas,
                state->save.sound_on ? &SPR_SOUND_ON : &SPR_SOUND_OFF,
                left,
                top - 1,
                1,
                selected ? SPR_INVERT : 0u);
            canvas_set_color(canvas, selected ? ColorWhite : ColorBlack);
            canvas_set_font(canvas, FontSecondary);
            canvas_draw_str_aligned(canvas, left + 11, top, AlignLeft, AlignTop, buf);
        } else {
            canvas_set_color(canvas, selected ? ColorWhite : ColorBlack);
            canvas_set_font(canvas, FontSecondary);
            canvas_draw_str_aligned(canvas, 64, top, AlignCenter, AlignTop, ITEMS[i]);
        }
    }
    canvas_set_color(canvas, ColorBlack);
}