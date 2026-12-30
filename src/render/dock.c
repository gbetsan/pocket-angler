// Pocket Angler - the dock screen (tabs: CAST / SHOP / LOG).

#include "../game/game.h"
#include "render.h"

#include <stdio.h>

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
            int32_t y = 13 + row * 10;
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
