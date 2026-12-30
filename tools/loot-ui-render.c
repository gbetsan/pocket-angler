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

static bool ink_at(const uint8_t* fb, int x, int y) {
    return ((fb[(y >> 3) * 128 + x] >> (y & 7)) & 1u) != 0;
}

static unsigned row_ink(const uint8_t* fb, int row) {
    unsigned n = 0;
    for(int x = 0; x < 128; x++) {
        if(ink_at(fb, x, row)) n++;
    }
    return n;
}

// Right-edge clipping guard: ink at x=127 that sits next to x=126 in a row
// that is not a full-width structural line (waterline / seabed). Outer card
// frames only touch x=0 and x=127 (x=126 stays clear), so a clipped glyph or
// icon is the only thing that trips this.
static unsigned edge127_ink(const uint8_t* fb) {
    unsigned n = 0;
    for(int y = 0; y < 64; y++) {
        if(!ink_at(fb, 127, y)) continue;
        if(row_ink(fb, y) >= 128) continue; // full-width structural line
        // Outer card frame border: left + right edges only, inner column clear.
        if(ink_at(fb, 0, y) && !ink_at(fb, 126, y)) continue;
        // Playfield waterline (row 18) / seabed (row 58) horizontal lines.
        if((y == 18 || y == 58) && ink_at(fb, 0, y)) continue;
        // Double rarity frame: inner right edge x=124, the band rows (2..13)
        // and the bottom gutter row 62 are frame art, not clipped content.
        if(ink_at(fb, 124, y) || (y >= 2 && y <= 13) || y == 62) continue;
        n++;
    }
    return n;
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

// Content ink on a guarded row inside the card frames: columns 0..5 and
// 122..127 belong to the single/double rarity frames, so only the interior
// columns (6..121) count.
static unsigned row_content_ink(const uint8_t* fb, int row) {
    unsigned n = 0;
    for(int x = 6; x <= 121; x++) {
        if(ink_at(fb, x, row)) n++;
    }
    return n;
}

static void render_state_ex(const char* name, const GameState* state, int guard_row) {
    canvas_reset(&g_canvas);
    game_draw(&g_canvas, state);
    const uint8_t* fb = canvas_get_buffer(&g_canvas);
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.pbm", g_dir ? g_dir : ".", name);
    bool dumped = write_pbm(path, fb);
    unsigned edge = edge127_ink(fb);
    unsigned guard = guard_row >= 0 && guard_row < 64 ? row_content_ink(fb, guard_row) : 0;
    printf(
        "%-24s ink=%4u clip127=%u row%d=%u %s%s",
        name,
        ink_count(fb),
        edge,
        guard_row >= 0 ? guard_row : 0,
        guard,
        dumped ? "" : "(dump failed)",
        edge != 0 ? " EDGE-FAIL" : "");
    if(guard_row >= 0 && guard != 0) printf(" ROW-GUARD-FAIL(row %d)", guard_row);
    printf("\n");
}

static void render_state(const char* name, const GameState* state) {
    render_state_ex(name, state, -1);
}

static void base(GameState* st) {
    game_init(st, 1);
}

// Pick a save counter value so at least one snag is present inside the home
// water (screen x 10..118 at cam 0); seeds the random seabed fixtures.
static void pick_home_snags(GameState* st, uint8_t want_visible) {
    for(uint32_t k = 0; k < 5000; k++) {
        st->save.total_casts = k;
        uint8_t n = 0;
        for(uint8_t i = 0; i < SnagCount; i++) {
            int32_t x = loot_snag_x(st, i);
            if(loot_snag_present(st, i) && x >= 10 && x <= 118) n++;
        }
        if(n >= want_visible) return;
    }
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

    // --- GEAR: trinkets, COMPASS equipped (RARE focus card) ----------------
    st.screen = ScreenGear;
    st.gear_section = GEAR_SECTION_TRINKETS;
    st.gear_cursor[GEAR_SECTION_TRINKETS] = 1;
    st.save.trinket_equipped = TrinketCompass;
    render_state_ex("gear_trinkets", &st, 57);

    // GEAR: TRINKETS row 0 NONE, nothing equipped (dormant empty-hook tray).
    st.gear_cursor[GEAR_SECTION_TRINKETS] = 0;
    st.save.trinket_equipped = NO_TRINKET;
    render_state_ex("gear_trinkets_none", &st, 57);

    // GEAR: TRINKETS legendary owned but not equipped (FEATHER, OWNED chip).
    st.save.trinkets_mask |= (uint16_t)(1u << TrinketFeather);
    st.gear_cursor[GEAR_SECTION_TRINKETS] = (uint8_t)(1u + TrinketFeather);
    render_state_ex("gear_trinkets_legendary", &st, 57);

    // GEAR: TRINKETS legendary equipped (BLOOD HOOK: wrapped effect, pips).
    st.save.trinkets_mask |= (uint16_t)(1u << TrinketBloodHook);
    st.gear_cursor[GEAR_SECTION_TRINKETS] = (uint8_t)(1u + TrinketBloodHook);
    st.save.trinket_equipped = TrinketBloodHook;
    render_state_ex("gear_trinkets_legendary_eq", &st, 57);

    // GEAR: TRINKETS locked row (PENNY not found yet) + denied cue (shake).
    st.gear_cursor[GEAR_SECTION_TRINKETS] = (uint8_t)(1u + TrinketPenny);
    st.gear_denied_ms = 60; // odd 50 ms phase: dx=+1 and inverted chip flash
    render_state_ex("gear_trinkets_locked", &st, 57);
    st.gear_denied_ms = 0;

    // --- GEAR: lures, SPOON owned/selected, JIG locked --------------------
    st.gear_section = GEAR_SECTION_LURES;
    st.gear_cursor[GEAR_SECTION_LURES] = 1;
    st.save.lure_selected = LureSpoon;
    render_state_ex("gear_lures", &st, 57);

    // LURES: owned but not selected (SPOON, FLOAT selected).
    st.save.lure_selected = LureFloat;
    render_state_ex("gear_lures_owned", &st, 57);

    // LURES: locked JIG (LOCKED chip + shop price hint).
    st.gear_cursor[GEAR_SECTION_LURES] = 2;
    render_state_ex("gear_lures_locked", &st, 57);

    // --- GEAR: baits ------------------------------------------------------
    st.gear_section = GEAR_SECTION_BAITS;
    st.gear_cursor[GEAR_SECTION_BAITS] = 1;
    st.save.bait_selected = BaitWorm;
    render_state_ex("gear_baits", &st, 57);

    // BAITS: selected WORM with 3/5 charges.
    st.gear_cursor[GEAR_SECTION_BAITS] = 0;
    render_state_ex("gear_baits_equipped", &st, 57);

    // BAITS: empty MINNOW stack (0/5 charges, EMPTY chip).
    st.gear_cursor[GEAR_SECTION_BAITS] = 2;
    render_state_ex("gear_baits_empty", &st, 57);

    // --- result: caught fish with a trinket drop (FOUND: suppressed) ------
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

    // --- result: trinket rarity cards (ResultTrinket) ---------------------
    base(&st);
    st.screen = ScreenResult;
    st.result_kind = ResultTrinket;
    st.result_trinket = TrinketCompass; // RARE
    st.result_trinket_new = false;
    st.result_drop.kind = LootTrinket;
    st.result_drop.id = TrinketCompass;
    st.now_ms = 2000;
    st.result_age_ms = 700;
    render_state_ex("result_trinket_rare", &st, 57);

    st.result_trinket = TrinketBloodHook; // LEGENDARY
    st.result_trinket_new = false;
    render_state_ex("result_trinket_legendary", &st, 57);

    st.result_trinket = TrinketFeather; // LEGENDARY + NEW!
    st.result_trinket_new = true;
    render_state_ex("result_trinket_new", &st, 57);

    // Crate trinket result: crate pays coins then hands over to the same
    // ResultTrinket card (no coins on the trinket card).
    st.result_trinket = TrinketTooth; // RARE + NEW!
    st.result_trinket_new = true;
    st.result_drop.kind = LootTrinket;
    st.result_drop.id = TrinketTooth;
    render_state_ex("result_crate_trinket", &st, 57);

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
    render_state_ex("result_snag_crate", &st, 57);

    // --- log collection pages --------------------------------------------
    base(&st);
    st.screen = ScreenLog;
    st.save.seen_mask = 0x3Fu;
    st.save.trinkets_mask = 0xC9u; // COMPASS/TOOTH (R) + FEATHER/BLOOD HOOK (L)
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

    // --- play: lure bottomed over a present snag (random placement) --------
    base(&st);
    st.screen = ScreenWait;
    st.casts_left = 5;
    st.save.bait_count[BaitWorm] = 3;
    st.save.total_casts = 0;
    pick_home_snags(&st, 1);
    uint8_t sid = SnagBoot;
    int32_t sx = 70;
    for(uint8_t i = 0; i < SnagCount; i++) {
        int32_t x = loot_snag_x(&st, i);
        if(loot_snag_present(&st, i) && x >= 10 && x <= 118) {
            sid = i;
            sx = x;
            break;
        }
    }
    int32_t boat = sx - 56;
    if(boat < 8) boat = 8;
    if(boat > 100) boat = 100;
    st.boat_x_milli = boat * 1000;
    st.lure_age_ms = 2000;
    st.lure_wet = true;
    st.float_x = sx;
    st.lure_x_milli = sx * 1000;
    st.lure_y_milli = 47000;
    st.now_ms = 360; // sparkle phase (now_ms / 180 even)
    render_state("wait_snag_spot", &st);

    // --- play: hauling that snag up (attached at the lure) ---------------
    st.screen = ScreenRetrieve;
    st.snag_hooked = (uint8_t)(sid + 1u);
    st.lure_y_milli = 40000;
    render_state("retrieve_snag_haul", &st);

    // --- play: seabed snags at home water, lure hanging high --------------
    base(&st);
    st.screen = ScreenWait;
    st.casts_left = 5;
    st.save.bait_count[BaitWorm] = 3;
    st.boat_x_milli = 8 * 1000;
    st.lure_age_ms = 2000;
    st.lure_wet = true;
    st.float_x = 83;
    st.lure_x_milli = 83000;
    st.lure_y_milli = 30000;
    st.now_ms = 300;
    pick_home_snags(&st, 1);
    render_state("wait_seabed_snags", &st);

    // --- play: two different random seabed seeds (home water) ------------
    // Seeds set the logic loot_seed (seed >> 8) and the shim placement hash.
    uint32_t seeds[2] = {0x0100u, 0x0200u};
    for(uint8_t s = 0; s < 2; s++) {
        game_init(&st, seeds[s]);
        st.screen = ScreenWait;
        st.casts_left = 5;
        st.save.bait_count[BaitWorm] = 3;
        st.boat_x_milli = 8 * 1000;
        st.lure_age_ms = 2000;
        st.lure_wet = true;
        st.float_x = 83;
        st.lure_x_milli = 83000;
        st.lure_y_milli = 30000;
        st.now_ms = 300;
        pick_home_snags(&st, 1);
        render_state(s == 0 ? "seabed_seed01" : "seabed_seed02", &st);
    }

    return 0;
}
