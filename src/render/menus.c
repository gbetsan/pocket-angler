// Pocket Angler - the menu and card screens: title, mode selector, dock hub,
// fish log, shop, result card, trip summary and the pause overlay.

#include "../game/game.h"
#include "../game/bounty.h"
#include "fx.h"
#include "render.h"

#include <stdio.h>

// ---------------------------------------------------------------------------
// Shared menu bits
// ---------------------------------------------------------------------------

static uint8_t seen_count(const SaveData* save) {
    uint8_t n = 0;
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        if(save->seen_mask & (1u << i)) n++;
    }
    return n;
}

// Coin glyph + number, right at 124, baseline 9 (top-right status datum).
static void draw_coin_top_right(Canvas* canvas, uint32_t coins) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%lu", (unsigned long)coins);
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontSecondary);
    int32_t w = (int32_t)canvas_string_width(canvas, buf);
    canvas_draw_str_aligned(canvas, 124, 9, AlignRight, AlignBottom, buf);
    draw_coin(canvas, 124 - w - 7, 2);
}

static void draw_arrow_chip(Canvas* canvas, int32_t x, bool right) {
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_box(canvas, x, 26, 9, 13);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_frame(canvas, x, 26, 9, 13);
    icon_draw(canvas, x + 3, 30, right ? &ICON_CHEV_R : &ICON_CHEV_L, 1, ColorBlack);
}

// ---------------------------------------------------------------------------
// Screen: title (Direction 6 A - Postcard)
// ---------------------------------------------------------------------------

static void draw_title_a(Canvas* canvas, const GameState* state) {
    draw_coin_top_right(canvas, state->save.coins);

    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 18, AlignCenter, AlignBottom, "POCKET ANGLER");

    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 64, 26, AlignCenter, AlignBottom, "a quiet fishing game");

    // Postcard scene: waterline 39, seabed 58.
    draw_water(canvas, state, 39, WATER_BOTTOM);
    draw_seabed(canvas, state, SEABED_Y);

    draw_cloud(canvas, 46, 32);

    // Sun pool behind the right-hand fish (r=12, strength 8).
    draw_bayer_halo(canvas, 104, 34, 12, 8, ColorBlack, 92, 29, 124, 56);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_disc(canvas, 104, 34, 3);

    draw_boat(canvas, BOAT_X, 39, 0);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_line(canvas, 32, 29, 62, 45);
    draw_lure(canvas, 62, 45);

    // Checker shadows, then the fish on top.
    draw_fish_checker(canvas, 92, 44, 2, 1, ColorBlack);
    draw_fish_checker(canvas, 102, 52, 0, 1, ColorBlack);
    draw_fish_outlined(canvas, 84, 42, 1, 1, false);
    draw_fish(canvas, 100, 43, 0, false, false, 1, false);
    draw_fish(canvas, 68, 51, 2, false, false, 1, false);

    if(((state->now_ms / 500u) & 1u) == 0u) {
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_box(canvas, 37, 29, 54, 11);
        canvas_set_color(canvas, ColorWhite);
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, 64, 38, AlignCenter, AlignBottom, "PRESS OK");
        canvas_set_color(canvas, ColorBlack);
    }
}

void draw_title(Canvas* canvas, const GameState* state) {
    draw_title_a(canvas, state);
}

// ---------------------------------------------------------------------------
// Screen: mode select (full-bleed biome cards)
// ---------------------------------------------------------------------------

static void draw_cattail(Canvas* canvas, int32_t x, int32_t head_y, int32_t head_h) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_box(canvas, x - 1, head_y, 3, (size_t)head_h);
    canvas_draw_box(canvas, x, head_y, 1, 25 - (size_t)head_y);
}

static void draw_mode_scene(Canvas* canvas, const GameState* state, uint8_t mode) {
    if(mode == 0) {
        // OPEN WATER: boat, line, lure pool and an outlined bream.
        draw_water(canvas, state, 25, 56);
        draw_seabed(canvas, state, 57);
        draw_boat(canvas, 10, 25, 0);
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_line(canvas, 36, 15, 96, 40);
        draw_bayer_halo(canvas, 96, 40, 16, 9, ColorBlack, 0, 25, 127, 56);
        draw_lure(canvas, 96, 40);
        draw_fish_outlined(canvas, 86, 41, 2, 1, false);
    } else if(mode == 1) {
        // DEEP SEA: high waterline, a dinghy and line, a 3x catfish and the
        // trench steps on the right.
        draw_water(canvas, state, 8, 63);
        draw_seabed(canvas, state, 57);

        // Dinghy on the surface near the top-left.
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_box(canvas, 27, 5, 10, 1);
        canvas_draw_box(canvas, 25, 6, 14, 2);
        canvas_draw_box(canvas, 31, 4, 3, 1);
        canvas_draw_box(canvas, 30, 3, 3, 1);
        canvas_draw_line(canvas, 34, 3, 40, 1);
        canvas_draw_line(canvas, 40, 1, 41, 1);

        // Line to the lure and the bottom-right trench steps.
        canvas_draw_line(canvas, 31, 8, 36, 40);
        draw_bayer_halo(canvas, 36, 42, 14, 10, ColorBlack, 0, 9, 127, 63);
        draw_lure(canvas, 36, 42);
        draw_fish_outlined(canvas, 58, 20, 4, 3, false);

        canvas_set_color(canvas, ColorBlack);
        canvas_draw_box(canvas, 116, 40, 12, 6);
        canvas_draw_box(canvas, 108, 46, 20, 6);
        canvas_draw_box(canvas, 102, 52, 26, 12);
    } else {
        // RIVER: sun pool, treeline, cattails and an outlined pike.
        draw_bayer_halo(canvas, 66, 12, 11, 8, ColorBlack, 36, 0, 100, 24);
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_disc(canvas, 66, 12, 3);

        // Treeline along the far bank on the right.
        canvas_draw_box(canvas, 72, 20, 56, 5);
        canvas_draw_box(canvas, 78, 17, 10, 3);
        canvas_draw_box(canvas, 92, 15, 12, 5);
        canvas_draw_box(canvas, 110, 17, 10, 3);

        draw_water(canvas, state, 25, 56);
        draw_seabed(canvas, state, 57);

        // Cattails on the left bank.
        draw_cattail(canvas, 14, 0, 5);
        draw_cattail(canvas, 8, 3, 4);
        draw_cattail(canvas, 21, 5, 4);
        canvas_draw_line(canvas, 10, 14, 12, 9);
        canvas_draw_line(canvas, 16, 18, 18, 12);
        canvas_draw_line(canvas, 23, 13, 25, 8);

        draw_fish_outlined(canvas, 74, 34, 3, 1, false);
    }
}

static void draw_mode_bars(Canvas* canvas, const ModeInfo* mode, int32_t dx) {
    canvas_set_color(canvas, ColorBlack);
    for(uint8_t i = 0; i < mode->difficulty && i < 3; i++) {
        int32_t h = 4 + (int32_t)i * 2;
        canvas_draw_box(canvas, 4 + dx + (int32_t)i * 6, 14 - h, 4, (size_t)h);
    }
}

static void draw_mode_dots(Canvas* canvas, uint8_t current, int32_t dx) {
    uint8_t count = game_mode_count();
    canvas_set_color(canvas, ColorBlack);
    for(uint8_t i = 0; i < count; i++) {
        if(i == current) {
            canvas_draw_box(canvas, 55 + dx + (int32_t)i * 6, 4, 4, 4);
        } else {
            canvas_draw_box(canvas, 56 + dx + (int32_t)i * 6, 5, 2, 2);
        }
    }
}

static void draw_mode_record(Canvas* canvas, const SaveData* save, int32_t dx) {
    int32_t best_idx = -1;
    uint16_t best_cm = 0;
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        if(!(save->seen_mask & (1u << i))) continue;
        if(best_idx < 0 || save->species_best_cm[i] > best_cm) {
            best_idx = (int32_t)i;
            best_cm = save->species_best_cm[i];
        }
    }

    canvas_set_font(canvas, FontSecondary);
    canvas_set_color(canvas, ColorBlack);

    int32_t x = 81 + dx;
    const int32_t y = 4;
    const int32_t w = 43;
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_box(canvas, x, y, (size_t)w, 11);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_frame(canvas, x, y, (size_t)w, 11);
    // Two 2x1 rivets on the top border.
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_box(canvas, x + 2, y, 2, 1);
    canvas_draw_box(canvas, x + w - 4, y, 2, 1);
    canvas_set_color(canvas, ColorBlack);

    if(best_idx >= 0) {
        draw_fish(canvas, x + 3, y + 3, (uint8_t)best_idx, false, false, 1, false);
        char buf[16];
        snprintf(buf, sizeof(buf), "%ucm", (unsigned)best_cm);
        canvas_draw_str_aligned(canvas, x + 39, y + 8, AlignRight, AlignBottom, buf);
    } else {
        draw_fish_checker(canvas, x + 3, y + 3, 0, 1, ColorBlack);
        canvas_draw_str_aligned(canvas, x + 39, y + 8, AlignRight, AlignBottom, "--");
    }
}

static void draw_mode_lock_badge(Canvas* canvas, int32_t dx) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_box(canvas, 111 + dx, 3, 13, 13);
    icon_draw(canvas, 115 + dx, 6, &ICON_LOCK, 1, ColorWhite);
}

static void draw_mode_nameplate(Canvas* canvas, const ModeInfo* mode, int32_t dx) {
    bool locked = !mode->available;
    canvas_set_font(canvas, FontPrimary);
    int32_t tw = (int32_t)canvas_string_width(canvas, mode->name);
    int32_t w = tw + 12 + (locked ? 8 : 0);
    int32_t x = 4 + dx;
    const int32_t y = 48;

    canvas_set_color(canvas, ColorWhite);
    canvas_draw_box(canvas, x, y, (size_t)w, 13);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_frame(canvas, x, y, (size_t)w, 13);

    if(locked) {
        icon_draw(canvas, x + 4, y + 4, &ICON_LOCK, 1, ColorBlack);
        canvas_draw_str(canvas, x + 12, 58, mode->name);
    } else {
        canvas_draw_str(canvas, x + 6, 58, mode->name);
    }
}

static void draw_mode_overlays(
    Canvas* canvas,
    const GameState* state,
    uint8_t mode,
    bool chevron,
    int32_t dx) {
    const ModeInfo* info = game_mode_info(mode);
    draw_mode_bars(canvas, info, dx);
    draw_mode_dots(canvas, mode, dx);
    if(info->available) {
        draw_mode_record(canvas, &state->save, dx);
    } else {
        draw_mode_lock_badge(canvas, dx);
    }
    draw_mode_nameplate(canvas, info, dx);
    if(chevron) {
        draw_arrow_chip(canvas, 1 + dx, false);
        draw_arrow_chip(canvas, 118 + dx, true);
    }
}

void draw_mode_select(Canvas* canvas, const GameState* state) {
    uint8_t mode = state->mode_index;
    draw_mode_scene(canvas, state, mode);

    int32_t shake = 0;
    if(state->mode_denied_ms > 0) {
        shake = ((state->mode_denied_ms / 40u) & 1u) ? -1 : 1;
    }
    bool chevron = ((state->now_ms / 400u) & 1u) == 0u;
    draw_mode_overlays(canvas, state, mode, chevron, shake);

    // 120 ms mode-switch wipe bar (43 px per 60 ms).
    if(state->mode_wipe_ms > 0) {
        uint32_t elapsed = MODE_WIPE_MS - state->mode_wipe_ms;
        int32_t bar_x = (int32_t)((elapsed * 43u) / 60u);
        if(bar_x > 125) bar_x = 125;
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_box(canvas, bar_x, 0, 2, 64);
    }
}

// ---------------------------------------------------------------------------
// Screen: dock hub (Direction 6 Option A - sprite tiles)
// ---------------------------------------------------------------------------

static const char* const DOCK_SPR_CAST[12] = {
    "..........#.",
    ".........##.",
    "........#.#.",
    ".......#..#.",
    "......#.....",
    ".....##.....",
    "....#.#.....",
    "...#..#.....",
    "..#....#....",
    ".#.....#....",
    "##...###....",
    "#...........",
};

static const char* const DOCK_SPR_SHOP[12] = {
    "....######..",
    "...#......#.",
    "...#......#.",
    "..##########",
    "..#........#",
    "..##########",
    "#.#..#..#..#",
    "..##########",
    "..#..#..#..#",
    "..##########",
    "..#........#",
    "..##########",
};

static const char* const DOCK_SPR_LOG[12] = {
    ".##########.",
    ".#........#.",
    ".#.##..##.#.",
    ".#.##..##.#.",
    ".#........#.",
    ".#........#.",
    ".#.##..##.#.",
    ".#.##..##.#.",
    ".#........#.",
    ".#........#.",
    ".##########.",
    "............",
};

static const char* const* dock_sprite_rows(uint8_t action) {
    switch(action) {
    case DockActionCast:
        return DOCK_SPR_CAST;
    case DockActionShop:
        return DOCK_SPR_SHOP;
    case DockActionLog:
    default:
        return DOCK_SPR_LOG;
    }
}

static const char* dock_action_label(uint8_t action) {
    switch(action) {
    case DockActionCast:
        return "CAST";
    case DockActionShop:
        return "SHOP";
    case DockActionLog:
    default:
        return "LOG";
    }
}

static void dock_action_counter(uint8_t action, const SaveData* save, char* buf, size_t size) {
    switch(action) {
    case DockActionCast:
        snprintf(buf, size, "%u", (unsigned)TRIP_CASTS);
        break;
    case DockActionShop:
        snprintf(buf, size, "%u/%u", (unsigned)save->bait_count[BaitWorm], (unsigned)BAIT_MAX);
        break;
    case DockActionLog:
    default:
        snprintf(buf, size, "%u/%u", (unsigned)seen_count(save), (unsigned)SPECIES_COUNT);
        break;
    }
}

static void draw_dock_tile(
    Canvas* canvas,
    const GameState* state,
    uint8_t action,
    int32_t x,
    bool selected) {
    const char* label = dock_action_label(action);
    char counter[12];
    dock_action_counter(action, &state->save, counter, sizeof(counter));
    bool phase1 = ((state->now_ms / 400u) & 1u) != 0u;
    const char* const* art = dock_sprite_rows(action);

    if(selected) {
        if(!phase1) {
            draw_round_fill(canvas, x, 12, 38, 42, ColorBlack);
        } else {
            canvas_set_color(canvas, ColorBlack);
            canvas_draw_box(canvas, x, 12, 38, 42);
            canvas_set_color(canvas, ColorWhite);
            canvas_draw_box(canvas, x + 1, 13, 36, 40);
            draw_round_fill(canvas, x + 2, 14, 34, 38, ColorBlack);
        }
        draw_bayer_halo(canvas, x + 19, 26, 12, 8, ColorWhite, x + 1, 13, x + 36, 38);
        draw_spr3(canvas, art, 12, 12, x + 7, 15, 2, false, true, ColorWhite);
        canvas_set_font(canvas, FontPrimary);
        canvas_set_color(canvas, ColorWhite);
        canvas_draw_str_aligned(canvas, x + 19, 46, AlignCenter, AlignBottom, label);
        pix_draw_centered(canvas, x + 19, 48, counter, 1, ColorWhite, false);
    } else {
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_frame(canvas, x, 12, 38, 42);
        draw_spr3(canvas, art, 12, 12, x + 7, 15, 2, true, false, ColorBlack);
        canvas_set_font(canvas, FontPrimary);
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_str_aligned(canvas, x + 19, 46, AlignCenter, AlignBottom, label);
        pix_draw_centered(canvas, x + 19, 48, counter, 1, ColorBlack, false);
    }
}

// Bounty Board strip under the dock tiles: the active per-trip goal and its
// progress, with a check mark once it is paid. 3x5 pixel font, one line.
static void draw_dock_bounty(Canvas* canvas, const GameState* state) {
    char label[28];
    char buf[48];
    const char* goal = bounty_goal_label(state, label, sizeof(label));
    snprintf(
        buf,
        sizeof(buf),
        "BOUNTY %s %u/%u",
        goal,
        (unsigned)bounty_progress(state),
        (unsigned)bounty_target(state));
    icon_draw(canvas, 4, 56, state->bounty_done ? &ICON_CHECK : &ICON_STAR, 1, ColorBlack);
    pix_draw(canvas, 12, 56, buf, 1, ColorBlack, false);
}

void draw_dock(Canvas* canvas, const GameState* state) {
    draw_coin_top_right(canvas, state->save.coins);
    icon_draw(canvas, 4, 2, &ICON_ANCHOR, 1, ColorBlack);
    for(uint8_t i = 0; i < DockActionCount; i++) {
        draw_dock_tile(canvas, state, i, 4 + (int32_t)i * 41, i == state->dock_cursor);
    }
    draw_dock_bounty(canvas, state);
}

// ---------------------------------------------------------------------------
// Screen: fish log (two 2x sprite cards per page, three pages)
// ---------------------------------------------------------------------------

static void draw_log_header(Canvas* canvas, const GameState* state, bool show_dots) {
    icon_draw(canvas, 4, 2, &ICON_BOOK, 1, ColorBlack);
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 12, 9, "FISH LOG");

    if(!show_dots) return;
    uint8_t page = (uint8_t)(state->log_cursor / 2u);
    uint8_t pages = (uint8_t)((SPECIES_COUNT + 1u) / 2u);
    bool phase1 = ((state->now_ms / 400u) & 1u) != 0u;
    for(uint8_t i = 0; i < pages; i++) {
        int32_t x = 108 + (int32_t)i * 6;
        if(i == page) {
            int32_t size = phase1 ? 5 : 4;
            canvas_draw_box(canvas, x, 3, (size_t)size, (size_t)size);
        } else {
            canvas_draw_box(canvas, x + 1, 4, 2, 2);
        }
    }
}

static void draw_log_card(
    Canvas* canvas,
    const GameState* state,
    uint8_t index,
    bool selected,
    bool phase1) {
    uint8_t row = (uint8_t)(index % 2u);
    int32_t t = 10 + (int32_t)row * 26;
    const SpeciesInfo* sp = game_species(index);
    bool seen = (state->save.seen_mask & (1u << index)) != 0;
    Color fg = selected ? ColorWhite : ColorBlack;

    if(selected) {
        draw_round_fill(canvas, 4, t, 120, 25, ColorBlack);
        if(phase1) {
            draw_brackets(canvas, 4, t, 120, 25, 4, ColorWhite, 1);
        }
    }

    if(seen) {
        draw_fish_color(canvas, 8, t + 8, index, 2, false, fg);
    } else {
        draw_fish_checker(canvas, 8, t + 8, index, 2, fg);
    }

    canvas_set_font(canvas, FontPrimary);
    canvas_set_color(canvas, fg);
    canvas_draw_str(canvas, 38, t + 12, seen ? sp->name : "?????");

    if(seen) {
        int32_t stars = (int32_t)sp->rarity + 1;
        if(stars > 4) stars = 4;
        for(int32_t i = 0; i < stars; i++) {
            icon_draw(canvas, 38 + i * 7, t + 14, &ICON_STAR, 1, fg);
        }

        // 3-level count token: minnow with an inverted eye pixel.
        draw_fish_color(canvas, 68, t + 14, 0, 1, false, fg);
        canvas_set_color(canvas, fg == ColorWhite ? ColorBlack : ColorWhite);
        canvas_draw_dot(canvas, 68 + 3, t + 14 + 2);

        char buf[16];
        canvas_set_color(canvas, fg);
        canvas_set_font(canvas, FontSecondary);
        snprintf(buf, sizeof(buf), "%u", (unsigned)state->save.species_caught[index]);
        canvas_draw_str(canvas, 82, t + 21, buf);
        snprintf(buf, sizeof(buf), "%ucm", (unsigned)state->save.species_best_cm[index]);
        canvas_draw_str_aligned(canvas, 120, t + 21, AlignRight, AlignBottom, buf);
    } else {
        canvas_set_color(canvas, fg);
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, 120, t + 21, AlignRight, AlignBottom, "???");
    }
}

void draw_log(Canvas* canvas, const GameState* state) {
    canvas_set_color(canvas, ColorBlack);
    if(state->save.seen_mask == 0) {
        draw_log_header(canvas, state, false);
        draw_fish_checker(canvas, 14, 22, 0, 2, ColorBlack);
        draw_fish_checker(canvas, 52, 28, 1, 2, ColorBlack);
        draw_fish_checker(canvas, 88, 22, 3, 2, ColorBlack);
        canvas_set_font(canvas, FontPrimary);
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_str_aligned(canvas, 64, 54, AlignCenter, AlignBottom, "NO FISH YET");
        return;
    }

    draw_log_header(canvas, state, true);
    bool phase1 = ((state->now_ms / 400u) & 1u) != 0u;
    uint8_t page = (uint8_t)(state->log_cursor / 2u);
    for(uint8_t row = 0; row < 2; row++) {
        uint8_t index = (uint8_t)(page * 2u + row);
        if(index >= SPECIES_COUNT) break;
        draw_log_card(canvas, state, index, index == state->log_cursor, phase1);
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
        uint8_t log_idx = catch_species_index(state, mode);
        snprintf(
            chip_buf,
            sizeof(chip_buf),
            "CAUGHT x%u",
            (unsigned)state->save.species_caught[log_idx]);
        title = "FISH LOG";
        chip = chip_buf;
        // Personal best in the large size class: show a LARGE chip instead.
        if(game_fish_is_large(log_idx, state->save.species_best_cm[log_idx])) {
            title = chip_buf;
            chip = "LARGE";
        }
        span_left = 2;
    } else {
        uint8_t zone = state->result_zone < 3 ? state->result_zone : 2;
        const char* tag = ZONE_TAG[zone];
        canvas_set_color(canvas, ColorWhite);
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str(canvas, 5, 12, tag);
        int32_t tag_w = (int32_t)canvas_string_width(canvas, tag);
        span_left = 5 + tag_w + 4;
        if(state->result_big) {
            title = "BIG ONE!";
            if(state->result_new_species) {
                chip = "NEW!";
                chip_badge = &SPR_BADGE_NEW;
            } else if(state->result_new_best) {
                chip = "BEST!";
                chip_badge = &SPR_BADGE_BEST;
            }
        } else if(state->result_first_catch) {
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

static void format_summary_score(uint32_t value, char* out, size_t size) {
    if(value < 1000u) {
        snprintf(out, size, "%lu", (unsigned long)value);
    } else if(value < 1000000u) {
        snprintf(
            out,
            size,
            "%lu,%03lu",
            (unsigned long)(value / 1000u),
            (unsigned long)(value % 1000u));
    } else {
        snprintf(
            out,
            size,
            "%lu,%03lu,%03lu",
            (unsigned long)(value / 1000000u),
            (unsigned long)((value / 1000u) % 1000u),
            (unsigned long)(value % 1000u));
    }
}

void draw_summary(Canvas* canvas, const GameState* state) {
    char buf[32];
    canvas_set_color(canvas, ColorBlack);

    // Top strip: check glyph left, casts used right.
    icon_draw(canvas, 4, 2, &ICON_CHECK, 1, ColorBlack);
    snprintf(
        buf,
        sizeof(buf),
        "%u/%u",
        (unsigned)game_cast_number(state),
        (unsigned)TRIP_CASTS);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 124, 9, AlignRight, AlignBottom, buf);

    // Bounty Board result in the top strip: bonus paid or expired unpaid.
    if(state->bounty_done) {
        char bounty[32];
        snprintf(bounty, sizeof(bounty), "BOUNTY DONE +%uC", (unsigned)BOUNTY_BONUS_COINS);
        pix_draw_centered(canvas, 64, 2, bounty, 1, ColorBlack, false);
    } else {
        pix_draw_centered(canvas, 64, 2, "BOUNTY MISSED", 1, ColorBlack, false);
    }
    canvas_set_color(canvas, ColorBlack);

    // Quiet score plate: white panel, 1 px frame, four corner rivets.
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_box(canvas, 8, 10, 112, 43);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_frame(canvas, 8, 10, 112, 43);
    canvas_draw_box(canvas, 17, 11, 2, 1);
    canvas_draw_box(canvas, 109, 11, 2, 1);
    canvas_draw_box(canvas, 17, 51, 2, 1);
    canvas_draw_box(canvas, 109, 51, 2, 1);

    // SCORE stamp in the 3x5 pixel font at scale 2.
    pix_draw_centered(canvas, 64, 16, "SCORE", 2, ColorBlack, false);

    // Hero score in FontBigNumbers, baseline 44.
    format_summary_score(state->trip_score, buf, sizeof(buf));
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontBigNumbers);
    canvas_draw_str_aligned(canvas, 64, 44, AlignCenter, AlignBottom, buf);

    // Coin glyph + coins earned, centred as one group on baseline 59.
    char coins[24];
    snprintf(coins, sizeof(coins), "+%lu", (unsigned long)state->trip_coins);
    canvas_set_font(canvas, FontSecondary);
    int32_t tw = (int32_t)canvas_string_width(canvas, coins);
    int32_t gx = 64 - (5 + 2 + tw) / 2;
    draw_coin(canvas, gx, 55);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_str(canvas, gx + 7, 59, coins);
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