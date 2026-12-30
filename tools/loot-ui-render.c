// Pocket Angler - loot UI render harness (loot-ui).
//
// Renders representative GameState screens through game_draw() into the host
// canvas, counts the ink pixels (HUD-free 128x64 frame) and optionally dumps
// each frame as a binary PBM for visual inspection.
//
// Build:
//   clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I src/render \
//     -I emu/include -I emu/shim -I emu/shim/u8g2 \
//     tools/loot-ui-render.c src/game/*.c src/render/*.c \
//     emu/shim/canvas.c emu/shim/input.c emu/build/libu8g2.a \
//     -o /tmp/loot-ui-render
// Run:
//   /tmp/loot-ui-render /tmp/loot-ui-pbms

#include "game.h"
#include "render.h"
#include "canvas_host.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static Canvas g_canvas;
static const char* g_dir = NULL;

static unsigned ink_count(const uint8_t* fb) {
    unsigned ink = 0;
    for(size_t i = 0; i < (size_t)CANVAS_HOST_BUFFER_SIZE; i++) {
        uint8_t v = fb[i];
        while(v) {
            ink += v & 1u;
            v >>= 1;
        }
    }
    return ink;
}

static bool write_pbm(const char* path, const uint8_t* fb) {
    FILE* f = fopen(path, "wb");
    if(!f) return false;
    bool ok = fprintf(f, "P4\n128 64\n") > 0;
    for(int y = 0; y < 64 && ok; y++) {
        uint8_t row[16];
        for(int xb = 0; xb < 16; xb++) {
            uint8_t v = 0;
            for(int b = 0; b < 8; b++) {
                int x = xb * 8 + b;
                int ink = (fb[(y >> 3) * 128 + x] >> (y & 7)) & 1;
                if(ink) v |= (uint8_t)(0x80u >> b);
            }
            row[xb] = v;
        }
        ok = fwrite(row, 1, sizeof(row), f) == sizeof(row);
    }
    if(fclose(f) != 0) ok = false;
    return ok;
}

static void render_state(const char* name, const GameState* state) {
    canvas_reset(&g_canvas);
    game_draw(&g_canvas, state);
    const uint8_t* fb = canvas_get_buffer(&g_canvas);
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.pbm", g_dir ? g_dir : ".", name);
    bool dumped = write_pbm(path, fb);
    printf("%-22s ink=%u %s\n", name, ink_count(fb), dumped ? "" : "(dump failed)");
}

static void base(GameState* st) {
    game_init(st, 1);
}

int main(int argc, char** argv) {
    if(argc > 1) g_dir = argv[1];
    canvas_host_init(&g_canvas);

    GameState st;

    // --- dock: 4 tiles, GEAR selected -------------------------------------
    base(&st);
    st.screen = ScreenDock;
    st.dock_cursor = DockActionGear;
    st.save.coins = 1234;
    st.save.trinkets_mask = 0x15u;
    st.save.lures_mask = 1u | (1u << LureSpoon);
    st.save.bait_count[BaitWorm] = 3;
    st.save.bait_count[BaitMaggot] = 2;
    st.save.seen_mask = 0x1Du;
    st.now_ms = 1000;
    render_state("dock_gear", &st);

    // --- GEAR: trinkets, COMPASS equipped ---------------------------------
    st.screen = ScreenGear;
    st.gear_section = GEAR_SECTION_TRINKETS;
    st.gear_cursor[GEAR_SECTION_TRINKETS] = 1;
    st.save.trinket_equipped = TrinketCompass;
    render_state("gear_trinkets", &st);

    // --- GEAR: lures, SPOON owned/selected, JIG locked --------------------
    st.gear_section = GEAR_SECTION_LURES;
    st.gear_cursor[GEAR_SECTION_LURES] = 1;
    st.save.lure_selected = LureSpoon;
    render_state("gear_lures", &st);

    // --- GEAR: baits ------------------------------------------------------
    st.gear_section = GEAR_SECTION_BAITS;
    st.gear_cursor[GEAR_SECTION_BAITS] = 1;
    st.save.bait_selected = BaitWorm;
    render_state("gear_baits", &st);

    // --- result: caught fish with a trinket drop --------------------------
    base(&st);
    st.screen = ScreenResult;
    st.result_kind = ResultCaught;
    st.result_fish = 1; // PERCH
    st.result_cm = 34;
    st.result_coins = 23;
    st.result_zone = 1;
    st.result_age_ms = 700;
    st.result_drop.kind = LootTrinket;
    st.result_drop.id = TrinketCompass;
    st.now_ms = 2000;
    render_state("result_drop", &st);

    // --- result: caught fish with a bait drop -----------------------------
    st.result_drop.kind = LootBait;
    st.result_drop.id = BaitMaggot;
    st.result_drop.amount = 2;
    render_state("result_bait", &st);

    // --- result: snag haul (river bottle) ---------------------------------
    base(&st);
    st.screen = ScreenResult;
    st.result_kind = ResultLoot;
    st.result_fish = SnagBottle;
    st.result_coins = 11;
    st.result_age_ms = 700;
    st.result_drop.kind = LootSnag;
    st.result_drop.id = SnagBottle;
    st.result_drop.amount = 11;
    st.now_ms = 2000;
    render_state("result_snag_bottle", &st);

    // --- result: sunken crate with a bonus item ---------------------------
    st.result_fish = SnagCrate;
    st.result_coins = 27;
    st.result_drop.kind = LootBait;
    st.result_drop.id = BaitCheese;
    st.result_drop.amount = 2;
    render_state("result_snag_crate", &st);

    // --- result: trinket rarity card (ResultTrinket, NEW) ------------------
    base(&st);
    st.screen = ScreenResult;
    st.result_kind = ResultTrinket;
    st.result_trinket = TrinketCompass;
    st.result_trinket_new = true;
    st.result_fish = SnagCrate;
    st.result_coins = 27;
    st.result_drop.kind = LootTrinket;
    st.result_drop.id = TrinketCompass;
    st.result_drop.amount = 1;
    st.result_age_ms = 700;
    st.now_ms = 2000;
    render_state("result_trinket", &st);

    // --- log collection pages --------------------------------------------
    base(&st);
    st.screen = ScreenLog;
    st.save.seen_mask = 0x3Fu;
    st.save.trinkets_mask = 0x15u;
    st.save.snags_mask = 0x03u;
    st.save.trophies_mask = 0x05u;
    st.log_page = LOG_PAGES_SPECIES + 0;
    render_state("log_trinkets", &st);
    st.log_page = LOG_PAGES_SPECIES + 1;
    render_state("log_snags", &st);
    st.log_page = LOG_PAGES_SPECIES + 2;
    render_state("log_trophies", &st);

    // --- shop: one-time lures --------------------------------------------
    base(&st);
    st.screen = ScreenShop;
    st.save.coins = 5000;
    st.save.lures_mask = 1u | (1u << LureSpoon);
    st.save.lure_selected = LureSpoon;
    st.shop_cursor = ShopItemLureJig;
    render_state("shop_jig", &st);
    st.shop_cursor = ShopItemLureSpoon; // owned -> OWNED chip
    render_state("shop_spoon_owned", &st);

    // --- play: snag spot on the seabed, lure bottomed over it -------------
    // Pick a seed whose random layout has a BOOT present, then bottom the lure
    // on its per-save x (loot_snag_present / loot_snag_x).
    base(&st);
    uint32_t boot_seed = 0;
    for(uint32_t seed = 1; seed <= 500; seed++) {
        base(&st);
        if(loot_snag_present(&st, SnagBoot)) {
            boot_seed = seed;
            break;
        }
    }
    int32_t boot_x = loot_snag_x(&st, SnagBoot);
    printf("wait_snag_spot uses seed=%u boot_x=%d (present=%d)\n",
           (unsigned)boot_seed,
           (int)boot_x,
           (int)loot_snag_present(&st, SnagBoot));
    st.screen = ScreenWait;
    st.boat_x_milli = 8 * 1000;
    st.casts_left = 5;
    st.lure_age_ms = 2000;
    st.lure_wet = true;
    st.float_x = boot_x;
    st.lure_x_milli = boot_x * 1000;
    st.lure_y_milli = 47000;
    st.save.bait_count[BaitWorm] = 3;
    st.now_ms = 1000;
    render_state("wait_snag_spot", &st);

    // --- play: hauling the crate up (attached at the lure) ----------------
    st.screen = ScreenRetrieve;
    st.snag_hooked = (uint8_t)(SnagCrate + 1);
    st.lure_y_milli = 40000;
    render_state("retrieve_snag_haul", &st);

    // --- play: wait with snag object drawn on the seabed ------------------
    st.screen = ScreenWait;
    st.snag_hooked = 0;
    st.lure_y_milli = 30000;
    st.now_ms = 300;
    render_state("wait_seabed_snags", &st);

    return 0;
}
