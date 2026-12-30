// Pocket Angler - mode select screen layout harness.
//
// Renders the mode selector (OPEN WATER / DEEP SEA / RIVER, locked and
// unlocked) with every species holding the personal best (plus the empty
// "--" state) and asserts the PB record plate can never overlap:
//   - the fish icon stays inside the plate frame (top/bottom rows),
//   - a >= 3 px white gap sits between the icon and the cm text,
//   - the text ends 4 px inside the right frame edge,
//   - the pager dots stop left of the plate (or the lock badge),
//   - the plate stays on screen, and the rendered pixels in the gap columns
//     are empty.
//
// Build:
//   clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I src/render \
//     -I emu/include -I emu/shim -I emu/shim/u8g2 \
//     tools/mode-select-check.c src/game/*.c src/render/*.c \
//     emu/shim/canvas.c emu/shim/input.c emu/build/libu8g2.a \
//     -o /tmp/mode-select-check
// Run:  /tmp/mode-select-check [/tmp/pbm-dir]

#include "game.h"
#include "render.h"
#include "canvas_host.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static Canvas g_canvas;
static int g_fail = 0;
static int g_checked = 0;
static const char* g_dir = NULL;

static bool ink_at(int x, int y) {
    if(x < 0 || x >= 128 || y < 0 || y >= 64) return false;
    return ((g_canvas.buffer[(y >> 3) * 128 + x] >> (y & 7)) & 1u) != 0u;
}

static void dump_pbm(const char* name) {
    if(g_dir == NULL) return;
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.pbm", g_dir, name);
    FILE* f = fopen(path, "wb");
    if(f == NULL) return;
    fprintf(f, "P4\n128 64\n");
    for(int y = 0; y < 64; y++) {
        unsigned char row[16] = {0};
        for(int x = 0; x < 128; x++) {
            if(ink_at(x, y)) row[x >> 3] |= (unsigned char)(0x80u >> (x & 7));
        }
        fwrite(row, 1, sizeof(row), f);
    }
    fclose(f);
}

static void check(bool cond, const char* what) {
    g_checked++;
    if(!cond) {
        g_fail++;
        printf("FAIL: %s\n", what);
    }
}

static void run_case(const char* tag, GameState* s, uint8_t mode) {
    s->screen = ScreenModeSelect;
    s->mode_index = mode;
    s->now_ms = 500; // chevrons visible
    game_draw(&g_canvas, s);

    char pbm[96];
    snprintf(pbm, sizeof(pbm), "mode_%s_m%u", tag, (unsigned)mode);
    dump_pbm(pbm);

    const ModeInfo* info = game_mode_info(mode);
    // Lock badge (locked modes) vs PB record plate (unlocked modes).
    int32_t ui_left = info->available ? 0 : 111;
    ModeRecordLayout lay;
    memset(&lay, 0, sizeof(lay));
    if(info->available) {
        render_mode_record_layout(&g_canvas, &s->save, &lay);
        ui_left = lay.left;
        char what[160];
        snprintf(what, sizeof(what), "%s m%u: plate on screen (left=%d w=%d)",
                 tag, (unsigned)mode, (int)lay.left, (int)lay.width);
        check(lay.left >= 0 && lay.left + lay.width == 124, what);
        // Icon fully inside the interior rows (y+1 .. y+h-2).
        int32_t interior_h = lay.plate_h - 2;
        int32_t fy = lay.plate_y + 1 + (interior_h - lay.icon_h) / 2;
        snprintf(what, sizeof(what), "%s m%u: icon rows %d..%d inside %d..%d",
                 tag, (unsigned)mode, (int)fy, (int)(fy + lay.icon_h - 1),
                 (int)(lay.plate_y + 1), (int)(lay.plate_y + lay.plate_h - 2));
        check(fy >= lay.plate_y + 1 && fy + lay.icon_h - 1 <= lay.plate_y + lay.plate_h - 2,
              what);
        // Icon never touches the cm text: at least 3 px of gap.
        int32_t gap = lay.text_x0 - (lay.icon_x0 + lay.icon_w);
        snprintf(what, sizeof(what), "%s m%u: icon/text gap %d px >= 3", tag, (unsigned)mode,
                 (int)gap);
        check(gap >= 3, what);
        // Text ends 4 px inside the right frame edge.
        snprintf(what, sizeof(what), "%s m%u: text right edge at %d (want %d)",
                 tag, (unsigned)mode, (int)(lay.text_x0 + lay.text_w),
                 (int)(lay.left + lay.width - 4));
        check(lay.text_x0 + lay.text_w == lay.left + lay.width - 4, what);
        // Rendered pixels in the gap columns are empty on every interior row.
        bool gap_clean = true;
        for(int32_t x = lay.icon_x0 + lay.icon_w; x < lay.text_x0; x++) {
            for(int32_t y = lay.plate_y + 1; y <= lay.plate_y + lay.plate_h - 2; y++) {
                if(ink_at(x, y)) gap_clean = false;
            }
        }
        snprintf(what, sizeof(what), "%s m%u: gap columns render white", tag, (unsigned)mode);
        check(gap_clean, what);
        // The icon/dots are drawn right-anchored at 124 ± shake; nothing spills
        // past the screen edge.
        check(lay.left >= 24, "plate clears the difficulty bars");
    } else {
        // Lock badge at 111..123, rows 3..15.
        bool badge_ink = false;
        for(int32_t x = 111; x <= 123; x++)
            for(int32_t y = 3; y <= 15; y++)
                if(ink_at(x, y)) badge_ink = true;
        check(badge_ink, "lock badge rendered");
    }

    // Pager dots: centred between the bars (end x=20) and ui_left; must stop
    // at least 3 px before whatever sits on the right.
    uint8_t count = game_mode_count();
    int32_t dots_w = (int32_t)(count - 1u) * 6 + 4;
    int32_t span = ui_left - 24;
    if(span < dots_w) span = dots_w;
    int32_t start = 24 + (span - dots_w) / 2;
    char what[160];
    snprintf(what, sizeof(what), "%s m%u: dots %d..%d clear of right UI (left=%d)",
             tag, (unsigned)mode, (int)(start + 1), (int)(start + dots_w), (int)ui_left);
    check(start + 1 >= 24 && start + dots_w <= ui_left - 3, what);
}

int main(int argc, char** argv) {
    if(argc > 1) g_dir = argv[1];
    canvas_host_init(&g_canvas);

    GameState s;
    game_init(&s, 1);

    // Personal best for every species, with its widest realistic cm value, and
    // a short value too (text width changes the plate in both directions).
    static const uint16_t CMS[SPECIES_COUNT][2] = {
        {130, 18}, {70, 22}, {58, 20}, {140, 30}, {160, 40}, {999, 50},
    };
    char tag[32];
    for(uint8_t sp = 0; sp < SPECIES_COUNT; sp++) {
        for(int k = 0; k < 2; k++) {
            s.save.seen_mask = (uint16_t)(1u << sp);
            for(uint8_t i = 0; i < SPECIES_COUNT; i++) s.save.species_best_cm[i] = 0;
            s.save.species_best_cm[sp] = CMS[sp][k];
            snprintf(tag, sizeof(tag), "sp%u_%u", (unsigned)sp, (unsigned)CMS[sp][k]);
            for(uint8_t m = 0; m < (uint8_t)game_mode_count(); m++) run_case(tag, &s, m);
        }
    }
    // No catch yet: placeholder icon + "--".
    s.save.seen_mask = 0;
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) s.save.species_best_cm[i] = 0;
    for(uint8_t m = 0; m < (uint8_t)game_mode_count(); m++) run_case("none", &s, m);

    if(g_fail == 0) {
        printf("mode-select-check OK: %d assertions, PB plate overlaps impossible\n", g_checked);
        return 0;
    }
    printf("mode-select-check: %d FAILURE(S) of %d\n", g_fail, g_checked);
    return 1;
}
