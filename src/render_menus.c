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
    draw_fish_population(canvas, state, 53, true);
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

void draw_dock(Canvas* canvas, const GameState* state) {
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
// Screen: result card (catch / snap / slack)
// ---------------------------------------------------------------------------

void draw_result(Canvas* canvas, const GameState* state) {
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