// Pocket Angler - end-to-end loot / gear / snag player-loop harness.
//
// Drives the REAL game_on_input / game_update state machine from a fresh save
// through the actual UI input paths (no state poking except the documented
// test grants: coins for the shop, one owned trinket + one bait stack so the
// GEAR equip/select paths have something to act on, and a trophy bit so the
// save round-trip covers trophies_mask):
//
//   title -> mode -> dock (4 tiles, Left/Right wrap)
//   GEAR (tabs, rows, equip/toggle/unequip, locked lure + 0-charge bait deny,
//         Back -> dock)
//   SHOP (buy SPOON 180c and JIG 260c, OWNED/refused re-buy, selected lure,
//         buy WORM 5 charges) -> GEAR select WORM and SPOON
//   CAST -> row over the seafloor OLD BOOT spot -> cast -> sink with Down ->
//         Down-tap tug hooks the snag -> pause/resume during the haul ->
//         hold OK and row while hauling -> ResultLoot -> OK -> next cast clean
//   pause -> quit to dock -> LOG paging over 6 pages + page indicator
//   save v3 round-trip + v2 68-byte migration (base 5328d60 layout)
//   normal cast -> bite -> strike -> continuous-hold fight -> ResultCaught
//   with a real result_drop (seeded landing loop) -> remainder of the trip by
//   early reel -> Summary -> Back -> dock
//
// It also renders the key frames (dock, gear, snag card, result drop card,
// log pages) to PBMs, reports ink / right-edge / row-coverage checks, and
// checks the page-indicator dot sizes.
//
// Build:
//   clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I src/render \
//     -I emu/include -I emu/shim -I emu/shim/u8g2 tools/loot-e2e-check.c \
//     src/game/*.c src/render/*.c emu/shim/canvas.c emu/shim/input.c \
//     emu/build/libu8g2.a -o /tmp/loot-e2e-check
// Run:
//   /tmp/loot-e2e-check [/tmp/loot-e2e-pbms]

#include "game.h"
#include "render.h"
#include "canvas_host.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_fails = 0;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if(!(cond)) {                                                          \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                        \
            printf(__VA_ARGS__);                                               \
            printf("\n");                                                      \
            g_fails++;                                                         \
        }                                                                      \
    } while(0)

static void tap(GameState* s, InputKey k) {
    game_on_input(s, k, true);
    game_on_input(s, k, false);
}

static void upd(GameState* s, int ms) {
    for(int i = 0; i < ms; i += 5) game_update(s, 5);
}

// ---------------------------------------------------------------------------
// Rendering / frame checks
// ---------------------------------------------------------------------------

static Canvas g_canvas;
static const char* g_dir = "/tmp/loot-e2e-pbms";

typedef struct {
    unsigned ink;
    int minx, maxx, miny, maxy;
    unsigned rows_used;
    unsigned row57_interior;
} FrameStats;

static void frame_stats(const uint8_t* fb, FrameStats* st) {
    memset(st, 0, sizeof(*st));
    st->minx = 128;
    st->miny = 64;
    st->maxx = -1;
    st->maxy = -1;
    for(int y = 0; y < 64; y++) {
        bool used = false;
        for(int x = 0; x < 128; x++) {
            int ink = (fb[(y >> 3) * 128 + x] >> (y & 7)) & 1;
            if(!ink) continue;
            used = true;
            st->ink++;
            if(x < st->minx) st->minx = x;
            if(x > st->maxx) st->maxx = x;
            if(y < st->miny) st->miny = y;
            if(y > st->maxy) st->maxy = y;
            if(y == 57 && x > 0 && x < 127) st->row57_interior++;
        }
        if(used) st->rows_used++;
    }
    if(st->ink == 0) {
        st->minx = st->miny = -1;
    }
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

// mode 0 = no layout assertion, 1 = menu frame (no ink on column 127),
// 2 = snag card (frame column 127 allowed, interior row 57 must be clear).
static const uint8_t* render_state(const char* name, const GameState* state, int mode) {
    canvas_reset(&g_canvas);
    game_draw(&g_canvas, state);
    const uint8_t* fb = canvas_get_buffer(&g_canvas);
    FrameStats fs;
    frame_stats(fb, &fs);

    char path[300];
    snprintf(path, sizeof(path), "%s/%s.pbm", g_dir, name);
    bool dumped = write_pbm(path, fb);
    printf("  frame %-22s ink=%4u x=[%3d..%3d] y=[%2d..%2d] rows=%2u %s\n",
           name,
           fs.ink,
           fs.minx,
           fs.maxx,
           fs.miny,
           fs.maxy,
           fs.rows_used,
           dumped ? "" : "(dump failed)");
    CHECK(dumped, "PBM dump %s", name);
    CHECK(fs.ink > 0, "%s frame is not blank", name);
    CHECK(fs.maxx < 128, "%s rightmost ink x=%d inside the 128 px screen", name, fs.maxx);
    if(mode == 1) {
        CHECK(fs.maxx < 127, "%s has no ink clipped at x=127 (max x %d)", name, fs.maxx);
        printf("         row-coverage: rows %d..%d, %u/64 rows inked\n",
               fs.miny,
               fs.maxy,
               fs.rows_used);
    } else if(mode == 2) {
        CHECK(fs.row57_interior == 0,
              "snag card interior row 57 clear (found %u ink)",
              fs.row57_interior);
        printf("         row-coverage: rows %d..%d, %u/64 rows; row57 interior=%u\n",
               fs.miny,
               fs.maxy,
               fs.rows_used,
               fs.row57_interior);
    }
    return fb;
}

// Ink inside the 5x6 pager-dot cell of `page` (header dots start at x=90,
// pitch 6, y=2..7). Selected dots are 4x4 or 5x5; unselected are 2x2.
static unsigned page_dot_ink(const uint8_t* fb, uint8_t page) {
    unsigned n = 0;
    int x0 = 90 + (int)page * 6;
    for(int y = 2; y <= 7; y++) {
        for(int x = x0; x < x0 + 5; x++) {
            if(x < 0 || x >= 128) continue;
            n += (unsigned)((fb[(y >> 3) * 128 + x] >> (y & 7)) & 1);
        }
    }
    return n;
}

// ---------------------------------------------------------------------------
// Save helpers (v2 blob from the 5328d60 layout, 68 bytes, CRC at 66..67)
// ---------------------------------------------------------------------------

static uint16_t crc16_ccitt(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFFu;
    for(size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for(uint8_t b = 0; b < 8; b++) {
            if(crc & 0x8000u) crc = (uint16_t)((crc << 1) ^ 0x1021u);
            else crc = (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static void put_u16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)(v >> 24);
}

static bool saves_equal(const SaveData* a, const SaveData* b) {
    if(a->sound_on != b->sound_on || a->rod_level != b->rod_level ||
       a->line_level != b->line_level || a->coins != b->coins ||
       a->best_trip != b->best_trip || a->best_cm != b->best_cm ||
       a->total_casts != b->total_casts || a->total_catches != b->total_catches ||
       a->seen_mask != b->seen_mask || a->bait_selected != b->bait_selected ||
       a->lures_mask != b->lures_mask || a->lure_selected != b->lure_selected ||
       a->trinkets_mask != b->trinkets_mask ||
       a->trinket_equipped != b->trinket_equipped ||
       a->snags_mask != b->snags_mask || a->trophies_mask != b->trophies_mask ||
       a->loot_seed != b->loot_seed) {
        return false;
    }
    for(uint8_t i = 0; i < BaitCount; i++) {
        if(a->bait_count[i] != b->bait_count[i]) return false;
    }
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        if(a->species_best_cm[i] != b->species_best_cm[i]) return false;
        if(a->species_caught[i] != b->species_caught[i]) return false;
    }
    return true;
}

static size_t make_v2_blob(uint8_t* blob) {
    memset(blob, 0, 68);
    blob[0] = 'P';
    blob[1] = 'A';
    blob[2] = 'N';
    blob[3] = 'G';
    blob[4] = 2; // v2 (base 5328d60 SAVE_VERSION)
    blob[5] = 0;
    put_u16(blob + 6, 42); // generation
    blob[8] = 1; // sound_on
    blob[9] = 2; // rod_level
    blob[10] = 3; // line_level
    blob[11] = 4; // bait_charges (legacy worm stack)
    put_u32(blob + 12, 1234); // coins
    put_u32(blob + 16, 5000); // best_trip
    put_u16(blob + 20, 77); // best_cm
    put_u32(blob + 22, 40); // total_casts
    put_u32(blob + 26, 12); // total_catches
    put_u32(blob + 30, 0x15); // seen_mask
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        put_u16(blob + 34 + i * 2, (uint16_t)(20 + i));
        put_u16(blob + 46 + i * 2, (uint16_t)(i + 1));
    }
    put_u16(blob + 66, crc16_ccitt(blob, 66));
    return 68;
}

static const char* loot_kind_name(uint8_t kind) {
    switch(kind) {
    case LootTrinket:
        return "TRINKET";
    case LootLure:
        return "LURE";
    case LootBait:
        return "BAIT";
    case LootSnag:
        return "SNAG";
    default:
        return "NONE";
    }
}

// ---------------------------------------------------------------------------
// Part A: title/mode/dock -> GEAR -> SHOP -> GEAR -> CAST / SNAG -> LOG / SAVE
// ---------------------------------------------------------------------------

static GameState g_a; // the Part A session (rendered / saved at the end)
static GameState g_b; // the Part B session (landing with a real drop)

// Find a game seed whose TRIP-1 layout has the BOOT present at world x=78,
// the natural landing x of the scripted row + 450 ms cast below. Every trip
// leaving the dock re-rolls the seabed (start_trip advances save.loot_seed),
// so the layout the player sees is that of save_loot_seed_advance(init seed).
static uint32_t find_seed_boot_at(int32_t want_x) {
    for(uint32_t k = 0; k < 65536u; k++) {
        uint32_t seed = 12u + k * 256u;
        GameState t;
        game_init(&t, seed);
        t.save.loot_seed = save_loot_seed_advance(t.save.loot_seed);
        if(loot_snag_present(&t, SnagBoot) && loot_snag_x(&t, SnagBoot) == want_x) return seed;
    }
    return 0;
}

static void part_a_ui_and_snag(void) {
    printf("\n=== Part A: fresh save, real UI input path: gear / shop / cast / snag / log / save\n");
    GameState* s = &g_a;
    uint32_t part_a_seed = find_seed_boot_at(78);
    CHECK(part_a_seed != 0, "found a game seed with BOOT present at x=78");
    game_init(s, part_a_seed ? part_a_seed : 12u);
    // Test grants (documented): coins to buy the shop lures/bait, one owned
    // trinket so GEAR has something to equip/toggle, one charged bait stack so
    // the GEAR bait-select write path changes the selection, one trophy bit so
    // the save round-trip covers trophies_mask.
    s->save.coins = 2000;
    s->save.trinkets_mask |= (uint16_t)(1u << TrinketCompass);
    s->save.bait_count[BaitMaggot] = 2;
    s->save.trophies_mask |= (uint8_t)(1u << 1);
    s->save_dirty = false;

    printf("fresh save: screen=%d coins=%lu sizeof(SaveData)=%zu sizeof(GameState)=%zu\n",
           (int)s->screen,
           (unsigned long)s->save.coins,
           sizeof(SaveData),
           sizeof(GameState));
    CHECK(s->screen == ScreenTitle, "starts on title");
    CHECK(s->save.bait_count[BaitWorm] == 0, "fresh worm stack 0");
    CHECK(sizeof(SaveData) == 72, "SaveData is 72 bytes in RAM (%zu)", sizeof(SaveData));

    // Title -> Mode -> Dock.
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenModeSelect, "title OK -> mode select (%d)", (int)s->screen);
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenDock, "mode OK -> dock (%d)", (int)s->screen);
    CHECK(s->dock_cursor == DockActionCast, "dock starts on CAST");
    CHECK(DockActionCount == 4, "dock has 4 actions");

    // Left/Right cycles all four dock tiles and wraps.
    tap(s, InputKeyRight);
    CHECK(s->dock_cursor == DockActionGear, "dock Right: GEAR");
    tap(s, InputKeyRight);
    CHECK(s->dock_cursor == DockActionShop, "dock Right: SHOP");
    tap(s, InputKeyRight);
    CHECK(s->dock_cursor == DockActionLog, "dock Right: LOG");
    tap(s, InputKeyRight);
    CHECK(s->dock_cursor == DockActionCast, "dock Right wraps to CAST");
    tap(s, InputKeyLeft);
    CHECK(s->dock_cursor == DockActionLog, "dock Left wraps to LOG");
    tap(s, InputKeyLeft);
    CHECK(s->dock_cursor == DockActionShop, "dock Left: SHOP");
    tap(s, InputKeyLeft);
    CHECK(s->dock_cursor == DockActionGear, "dock Left: GEAR");
    printf("dock: 4 tiles, Left/Right cycle CAST -> GEAR -> SHOP -> LOG and wrap\n");

    // Render the dock with GEAR selected.
    render_state("e2e_dock", s, 1);

    // --- GEAR ------------------------------------------------------------
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenGear, "dock OK on GEAR -> gear screen (%d)", (int)s->screen);
    CHECK(s->gear_section == GEAR_SECTION_TRINKETS, "gear opens on TRINKETS");

    // TRINKETS: NONE is row 0, Compass is row 1 (owned), Spoon row 2 locked.
    CHECK(s->gear_cursor[GEAR_SECTION_TRINKETS] == 0, "trinket cursor starts at NONE");
    CHECK(s->save.trinket_equipped == NO_TRINKET, "no trinket equipped at start");
    tap(s, InputKeyDown);
    CHECK(s->gear_cursor[GEAR_SECTION_TRINKETS] == 1, "Down moves to COMPASS row");
    s->save_dirty = false;
    tap(s, InputKeyOk);
    CHECK(s->save.trinket_equipped == TrinketCompass,
          "OK equips COMPASS (%u)",
          (unsigned)s->save.trinket_equipped);
    CHECK(s->save_dirty, "equipping a trinket sets save_dirty");
    CHECK(game_trinket_equipped(s) == TrinketCompass, "equipped accessor sees COMPASS");

    render_state("e2e_gear", s, 1);

    // OK on the equipped trinket toggles it off.
    s->save_dirty = false;
    tap(s, InputKeyOk);
    CHECK(s->save.trinket_equipped == NO_TRINKET, "OK on equipped trinket toggles it off");
    CHECK(s->save_dirty, "unequip toggle sets save_dirty");

    // Locked trinket: denied, no change.
    tap(s, InputKeyDown); // row 2 = Spoon trinket (not owned)
    CHECK(s->gear_cursor[GEAR_SECTION_TRINKETS] == 2, "Down to locked SPOON trinket");
    s->gear_denied_ms = 0;
    s->save_dirty = false;
    tap(s, InputKeyOk);
    CHECK(s->save.trinket_equipped == NO_TRINKET, "locked trinket stays unequipped");
    CHECK(s->gear_denied_ms > 0, "locked trinket denied flash set");
    CHECK((game_take_sfx(s) & GameSfxDenied) != 0, "locked trinket queues Denied SFX");

    // Equip via row 1 again, then unequip via the explicit NONE row.
    tap(s, InputKeyUp); // row 1
    tap(s, InputKeyOk); // equip Compass
    CHECK(s->save.trinket_equipped == TrinketCompass, "COMPASS equipped again");
    tap(s, InputKeyUp); // row 0
    s->save_dirty = false;
    tap(s, InputKeyOk); // NONE -> unequip
    CHECK(s->save.trinket_equipped == NO_TRINKET, "OK on NONE unequips");
    CHECK(s->save_dirty, "NONE unequip sets save_dirty");
    // Leave COMPASS equipped for the rest of the session.
    tap(s, InputKeyDown); // row 1
    tap(s, InputKeyOk);
    CHECK(s->save.trinket_equipped == TrinketCompass, "COMPASS re-equipped for the session");

    // Sections: Left/Right wrap TRINKETS -> LURES -> BAITS.
    tap(s, InputKeyRight);
    CHECK(s->gear_section == GEAR_SECTION_LURES, "gear Right -> LURES");
    CHECK(s->gear_cursor[GEAR_SECTION_LURES] == 0, "lure cursor at FLOAT");
    tap(s, InputKeyDown); // SPOON locked
    s->gear_denied_ms = 0;
    tap(s, InputKeyOk);
    CHECK(s->gear_denied_ms > 0, "locked SPOON lure denied flash");
    CHECK(game_lure_selected(s) == LureFloat, "locked lure does not change selection");
    tap(s, InputKeyDown); // JIG locked
    s->gear_denied_ms = 0;
    tap(s, InputKeyOk);
    CHECK(s->gear_denied_ms > 0, "locked JIG lure denied flash");
    CHECK(game_lure_selected(s) == LureFloat, "JIG locked: still FLOAT");

    tap(s, InputKeyRight);
    CHECK(s->gear_section == GEAR_SECTION_BAITS, "gear Right -> BAITS");
    // BAITS: WORM row 0 is 0/5 -> denied; MAGGOT row 1 has 2 charges -> selects.
    CHECK(s->save.bait_count[BaitWorm] == 0, "WORM starts 0 charges");
    s->gear_denied_ms = 0;
    tap(s, InputKeyOk);
    CHECK(s->gear_denied_ms > 0, "0-charge WORM selection denied");
    CHECK(s->save.bait_selected == BaitWorm, "denied WORM keeps the current selection");
    tap(s, InputKeyDown); // MAGGOT
    CHECK(s->gear_cursor[GEAR_SECTION_BAITS] == 1, "Down to MAGGOT row");
    s->save_dirty = false;
    tap(s, InputKeyOk);
    CHECK(s->save.bait_selected == BaitMaggot,
          "OK selects MAGGOT (%u)",
          (unsigned)s->save.bait_selected);
    CHECK(s->save_dirty, "bait select sets save_dirty");
    tap(s, InputKeyDown); // MINNOW 0 charges
    s->gear_denied_ms = 0;
    tap(s, InputKeyOk);
    CHECK(s->gear_denied_ms > 0, "0-charge MINNOW denied");
    CHECK(s->save.bait_selected == BaitMaggot, "denied MINNOW keeps MAGGOT");

    // Section wrap: Right from BAITS -> TRINKETS, Left -> BAITS.
    tap(s, InputKeyRight);
    CHECK(s->gear_section == GEAR_SECTION_TRINKETS, "gear Right wraps to TRINKETS");
    tap(s, InputKeyLeft);
    CHECK(s->gear_section == GEAR_SECTION_BAITS, "gear Left wraps to BAITS");

    tap(s, InputKeyBack);
    CHECK(s->screen == ScreenDock, "GEAR Back -> dock");
    CHECK(s->dock_cursor == DockActionGear, "GEAR Back leaves GEAR selected");
    printf("GEAR: tabs wrap, COMPASS equip/toggle/NONE unequip, locked trinket/lure and 0-charge bait denied, Back -> dock\n");

    // --- SHOP ------------------------------------------------------------
    tap(s, InputKeyRight); // GEAR -> SHOP
    CHECK(s->dock_cursor == DockActionShop, "dock Right -> SHOP");
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenShop, "OK enters shop");
    CHECK(s->shop_cursor == ShopItemRod, "shop opens on ROD");
    tap(s, InputKeyRight);
    tap(s, InputKeyRight);
    tap(s, InputKeyRight);
    CHECK(s->shop_cursor == ShopItemLureSpoon, "Right x3 -> SPOON row");

    uint32_t coins0 = s->save.coins;
    s->save_dirty = false;
    tap(s, InputKeyOk);
    CHECK(s->save.lures_mask & (1u << LureSpoon), "buy SPOON sets lures_mask bit");
    CHECK(s->save.coins == coins0 - LURE_COST_SPOON,
          "SPOON costs %u (%u -> %u)",
          (unsigned)LURE_COST_SPOON,
          (unsigned)coins0,
          (unsigned)s->save.coins);
    CHECK(s->save.lure_selected == LureSpoon, "buying SPOON selects it");
    CHECK(s->shop_feedback == ShopFeedbackBought, "SPOON bought feedback");
    CHECK(s->save_dirty, "buy SPOON sets save_dirty");

    // Re-buy refused: wait out the bought banner, press OK on the OWNED lure.
    upd(s, 1400);
    CHECK(s->shop_feedback == ShopFeedbackNone, "shop feedback cleared");
    uint32_t after_spoon = s->save.coins;
    tap(s, InputKeyOk);
    CHECK(s->save.coins == after_spoon, "re-buying SPOON takes no coins");
    CHECK(s->shop_feedback == ShopFeedbackNone, "owned SPOON re-buy is a no-op");
    CHECK(game_lure_selected(s) == LureSpoon, "SPOON still selected");

    tap(s, InputKeyRight);
    CHECK(s->shop_cursor == ShopItemLureJig, "Right -> JIG row");
    s->save_dirty = false;
    tap(s, InputKeyOk);
    CHECK(s->save.lures_mask & (1u << LureJig), "buy JIG sets lures_mask bit");
    CHECK(s->save.coins == after_spoon - LURE_COST_JIG,
          "JIG costs %u (%u -> %u)",
          (unsigned)LURE_COST_JIG,
          (unsigned)after_spoon,
          (unsigned)s->save.coins);
    CHECK(s->save.lure_selected == LureJig, "buying JIG selects it");
    CHECK(s->shop_feedback == ShopFeedbackBought, "JIG bought feedback");
    CHECK(s->save_dirty, "buy JIG sets save_dirty");
    upd(s, 1400);
    uint32_t after_jig = s->save.coins;
    tap(s, InputKeyOk);
    CHECK(s->save.coins == after_jig, "re-buying JIG takes no coins");
    CHECK(s->shop_feedback == ShopFeedbackNone, "owned JIG re-buy is a no-op");

    // Bait purchase (WORM 5 charges): row 2 (JIG 4 -> SPOON 3 -> BAIT 2).
    tap(s, InputKeyLeft);
    tap(s, InputKeyLeft);
    CHECK(s->shop_cursor == ShopItemBait, "Left x2 -> BAIT row");
    CHECK(s->save.bait_count[BaitWorm] == 0, "WORM stack 0 before buying");
    s->save_dirty = false;
    tap(s, InputKeyOk);
    CHECK(s->save.bait_count[BaitWorm] == BAIT_MAX,
          "buy BAIT sets WORM stack %u",
          (unsigned)s->save.bait_count[BaitWorm]);
    CHECK(s->save.coins == after_jig - BAIT_PRICE,
          "BAIT costs %u (%u -> %u)",
          (unsigned)BAIT_PRICE,
          (unsigned)after_jig,
          (unsigned)s->save.coins);
    CHECK(s->shop_feedback == ShopFeedbackBought, "BAIT bought feedback");
    CHECK(s->save_dirty, "buy BAIT sets save_dirty");
    printf("SHOP: SPOON 180c owned+selected, re-buy refused; JIG 260c owned+selected, refused; WORM x5 bought; coins=%lu\n",
           (unsigned long)s->save.coins);
    render_state("e2e_shop_owned", s, 1);

    tap(s, InputKeyBack);
    CHECK(s->screen == ScreenDock, "shop Back -> dock");
    CHECK(s->dock_cursor == DockActionShop, "shop Back leaves SHOP selected");

    // --- GEAR again: select the bought WORM and SPOON --------------------
    tap(s, InputKeyLeft); // SHOP -> GEAR
    CHECK(s->dock_cursor == DockActionGear, "dock Left -> GEAR");
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenGear, "re-enter gear");
    for(int i = 0; i < 3 && s->gear_section != GEAR_SECTION_BAITS; i++) tap(s, InputKeyRight);
    CHECK(s->gear_section == GEAR_SECTION_BAITS, "gear at BAITS section");
    for(int i = 0; i < 6 && s->gear_cursor[GEAR_SECTION_BAITS] != 0; i++) tap(s, InputKeyUp);
    CHECK(s->gear_cursor[GEAR_SECTION_BAITS] == 0, "bait cursor moved to WORM row 0");
    CHECK(s->save.bait_count[BaitWorm] == 5, "WORM now has 5 charges");
    CHECK(s->save.bait_selected == BaitMaggot, "MAGGOT still selected before WORM pick");
    s->save_dirty = false;
    tap(s, InputKeyOk);
    CHECK(s->save.bait_selected == BaitWorm, "GEAR OK on WORM selects it");
    CHECK(s->save_dirty, "GEAR bait select sets save_dirty");

    for(int i = 0; i < 3 && s->gear_section != GEAR_SECTION_LURES; i++) tap(s, InputKeyLeft);
    CHECK(s->gear_section == GEAR_SECTION_LURES, "gear at LURES section");
    for(int i = 0; i < 4 && s->gear_cursor[GEAR_SECTION_LURES] != 1; i++) {
        tap(s, (s->gear_cursor[GEAR_SECTION_LURES] < 1) ? InputKeyDown : InputKeyUp);
    }
    CHECK(s->gear_cursor[GEAR_SECTION_LURES] == 1, "lure cursor on SPOON");
    CHECK(game_lure_selected(s) == LureJig, "JIG was the shop-selected lure");
    s->save_dirty = false;
    tap(s, InputKeyOk);
    CHECK(s->save.lure_selected == LureSpoon, "GEAR OK selects owned SPOON lure");
    CHECK(s->save_dirty, "GEAR lure select sets save_dirty");

    tap(s, InputKeyBack);
    CHECK(s->screen == ScreenDock && s->dock_cursor == DockActionGear,
          "GEAR Back -> dock (GEAR selected)");

    // --- CAST / SNAG ------------------------------------------------------
    tap(s, InputKeyLeft); // GEAR -> CAST
    CHECK(s->dock_cursor == DockActionCast, "dock Left -> CAST");
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenCast, "dock OK on CAST starts the trip (%d)", (int)s->screen);
    CHECK(s->casts_left == TRIP_CASTS, "trip starts with 6 casts");
    CHECK(s->trip_coins == 0 && s->trip_score == 0, "trip counters reset");

    // Row right to put the boat so the cast lands on the save's BOOT snag
    // (this seed places it at x=78; see find_seed_boot_at above).
    game_on_input(s, InputKeyRight, true);
    upd(s, 500);
    game_on_input(s, InputKeyRight, false);
    upd(s, 200);
    int32_t boat_row = game_boat_x(s);
    printf("rowed: boat_x=%d rod_tip_x=%d\n", (int)boat_row, (int)game_rod_tip_x(s));
    CHECK(boat_row > BOAT_X_MIN && boat_row < 120, "boat rowed right of home (%d)", (int)boat_row);

    // Hold OK 450 ms (~405 power) and release -> cast.
    game_on_input(s, InputKeyOk, true);
    upd(s, 450);
    int32_t power_at_release = game_power(s);
    game_on_input(s, InputKeyOk, false);
    CHECK(s->screen == ScreenWait, "release OK casts -> wait (%d)", (int)s->screen);
    CHECK(s->casts_left == TRIP_CASTS - 1u, "cast spent at lock (6 -> %u)", (unsigned)s->casts_left);
    int32_t land_x = s->float_x;
    int32_t boot_x = loot_snag_x(s, SnagBoot);
    printf("cast: power=%d landing_x=%d (boot at x=%d, seed %u)\n",
           (int)power_at_release,
           (int)land_x,
           (int)boot_x,
           (unsigned)part_a_seed);
    CHECK(loot_snag_present(s, SnagBoot), "BOOT present for this save");
    CHECK(land_x >= boot_x - SNAG_HIT_HALF_W && land_x <= boot_x + SNAG_HIT_HALF_W,
          "cast lands on the BOOT snag (x=%d, boot=%d)",
          (int)land_x,
          (int)boot_x);

    // Sink with Down: the press jigs, holding past 250 ms pays line out down to
    // the bottom (y >= 47).
    game_on_input(s, InputKeyDown, true);
    upd(s, 1000);
    game_on_input(s, InputKeyDown, false);
    upd(s, 600);
    SnagId snag_hint = SnagBoot;
    bool over_snag = loot_snag_at(s, game_lure_x(s), game_lure_y(s), &snag_hint);
    printf("sunk: lure=(%d,%d) over_snag=%d id=%u\n",
           (int)game_lure_x(s),
           (int)game_lure_y(s),
           (int)over_snag,
           (unsigned)snag_hint);
    CHECK(s->screen == ScreenWait, "still waiting after the line payout");
    CHECK(game_lure_y(s) >= SNAG_MIN_LURE_Y, "lure bottomed (y>=47): y=%d", (int)game_lure_y(s));
    CHECK(over_snag && snag_hint == SnagBoot, "lure bottomed over BOOT (id=%u)", (unsigned)snag_hint);

    // Down-tap tug hooks the snag (no jig hop, starts idle).
    game_on_input(s, InputKeyDown, true);
    CHECK(s->screen == ScreenRetrieve, "Down tug over boot enters haul (%d)", (int)s->screen);
    CHECK(s->snag_hooked == (uint8_t)(SnagBoot + 1u),
          "snag_hooked = boot+1 (%u)",
          (unsigned)s->snag_hooked);
    CHECK(s->snag_used == 1, "snag_used set");
    CHECK(!s->holding, "Down-tap haul starts idle");
    game_on_input(s, InputKeyDown, false);
    printf("snag hooked: snag_hooked=%u snag_used=%u\n", (unsigned)s->snag_hooked, (unsigned)s->snag_used);

    // Pause overlay during the snag haul: Back pauses, time stops, Resume
    // returns to the same haul.
    int32_t line_before_pause = s->lure_line_len_milli;
    tap(s, InputKeyBack);
    CHECK(s->paused, "Back during haul opens the pause overlay");
    CHECK(s->screen == ScreenRetrieve, "pause keeps ScreenRetrieve");
    upd(s, 500);
    CHECK(s->lure_line_len_milli == line_before_pause, "paused haul does not move");
    CHECK(s->snag_hooked == (uint8_t)(SnagBoot + 1u), "pause keeps the hooked snag");
    tap(s, InputKeyOk); // Resume (cursor starts on PauseResume)
    CHECK(!s->paused && s->screen == ScreenRetrieve, "Resume returns to the haul");
    CHECK(s->snag_hooked == (uint8_t)(SnagBoot + 1u), "snag still hooked after resume");

    // Haul with OK held, rowing while hauling to prove the rope follows.
    uint32_t coins_before = s->save.coins;
    uint8_t bait_before = s->save.bait_count[BaitWorm];
    int32_t boat_before_haul_row = game_boat_x(s);
    s->save_dirty = false;
    game_on_input(s, InputKeyOk, true);
    upd(s, 200);
    game_on_input(s, InputKeyRight, true);
    upd(s, 400);
    int32_t boat_during = game_boat_x(s);
    CHECK(s->screen == ScreenRetrieve && s->snag_hooked == (uint8_t)(SnagBoot + 1u),
          "rowing during the haul keeps the haul (%d, hooked=%u)",
          (int)s->screen,
          (unsigned)s->snag_hooked);
    CHECK(boat_during > boat_before_haul_row, "boat rows during the haul (%d -> %d)",
          (int)boat_before_haul_row,
          (int)boat_during);
    game_on_input(s, InputKeyRight, false);
    int guard = 0;
    while(s->screen == ScreenRetrieve && guard++ < 4000) game_update(s, 5);
    game_on_input(s, InputKeyOk, false);
    printf("haul done: screen=%d result_kind=%d coins=%lu (+%lu) snags_mask=0x%02x\n",
           (int)s->screen,
           (int)s->result_kind,
           (unsigned long)s->save.coins,
           (unsigned long)s->result_coins,
           (unsigned)s->save.snags_mask);
    CHECK(s->screen == ScreenResult, "haul reaches result (%d)", (int)s->screen);
    CHECK(s->result_kind == ResultLoot, "ResultLoot (%d)", (int)s->result_kind);
    CHECK(s->result_fish == (uint8_t)SnagBoot, "result_fish carries the snag id (%u)",
          (unsigned)s->result_fish);
    CHECK(s->result_drop.kind == LootSnag && s->result_drop.id == SnagBoot,
          "boot result_drop kind=%u id=%u",
          (unsigned)s->result_drop.kind,
          (unsigned)s->result_drop.id);
    CHECK(s->result_coins == s->result_drop.amount, "result_coins = boot payload");
    CHECK(s->result_coins <= SNAGS[SnagBoot].coins_max, "boot coins in range (%u)",
          (unsigned)s->result_coins);
    CHECK(s->save.coins == coins_before + s->result_coins, "boot coins paid into the save");
    CHECK((s->save.snags_mask & (1u << SnagBoot)) != 0, "boot snags_mask bit set");
    CHECK(!loot_snag_present(s, SnagBoot), "boot disappears once hauled");
    CHECK(s->snag_hooked == 0, "snag_hooked cleared at resolve");
    CHECK(s->save.bait_count[BaitWorm] == bait_before,
          "snag haul spends no bait charge (%u -> %u)",
          (unsigned)bait_before,
          (unsigned)s->save.bait_count[BaitWorm]);
    CHECK(s->save_dirty, "snag payout sets save_dirty");
    CHECK(s->result_drop.amount == s->result_coins, "drop amount matches payout");

    upd(s, 400);
    render_state("e2e_snag_card", s, 2);

    // OK on the snag result -> next cast; the cast was consumed 6 -> 5 and the
    // next cast starts clean.
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenCast, "snag result OK -> next cast (%d)", (int)s->screen);
    CHECK(s->casts_left == TRIP_CASTS - 1u, "snag cast consumed 6 -> 5 (casts_left=%u)",
          (unsigned)s->casts_left);
    CHECK(s->snag_used == 0 && s->snag_hooked == 0, "next cast snag flags clean");
    CHECK(s->result_drop.kind == LootNone, "next cast result_drop cleared");
    printf("ResultLoot continue -> cast %u/%u, state clean (snag_used=0, result_drop=LootNone)\n",
           (unsigned)game_cast_number(s),
           (unsigned)TRIP_CASTS);

    // Pause -> Quit to dock (real UI path back to the hub).
    tap(s, InputKeyBack);
    CHECK(s->paused, "Back on cast opens pause");
    tap(s, InputKeyDown); // Resume -> Sound
    tap(s, InputKeyDown); // Sound -> Haptics
    CHECK(s->pause_cursor == PauseHaptics, "pause cursor at Haptics");
    tap(s, InputKeyDown); // Haptics -> Quit
    CHECK(s->pause_cursor == PauseQuit, "pause cursor at Quit");
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenDock && !s->paused, "pause Quit -> dock (%d)", (int)s->screen);
    CHECK(s->dock_cursor == DockActionCast, "pause Quit leaves CAST selected");
    printf("pause during cast -> Quit to dock: screen=%d\n", (int)s->screen);
}

static void part_a_log_and_save(void) {
    GameState* s = &g_a;
    printf("\n--- LOG paging + page indicator (6 pages)\n");
    CHECK(s->screen == ScreenDock && s->dock_cursor == DockActionCast, "dock at CAST before log");
    tap(s, InputKeyRight); // CAST -> GEAR
    tap(s, InputKeyRight); // GEAR -> SHOP
    tap(s, InputKeyRight); // SHOP -> LOG
    CHECK(s->dock_cursor == DockActionLog, "dock cursor LOG");
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenLog, "dock OK on LOG -> log screen (%d)", (int)s->screen);
    CHECK(s->log_page == 0, "log opens on page 0");

    const uint8_t* frame3 = NULL;
    for(uint8_t p = 0; p < LOG_PAGES_TOTAL; p++) {
        char name[32];
        snprintf(name, sizeof(name), "e2e_log_page%u", (unsigned)p);
        const uint8_t* fb = render_state(name, s, 1);
        unsigned selected_ink = page_dot_ink(fb, p);
        unsigned other_max = 0;
        for(uint8_t q = 0; q < LOG_PAGES_TOTAL; q++) {
            if(q == p) continue;
            unsigned ink = page_dot_ink(fb, q);
            if(ink > other_max) other_max = ink;
        }
        CHECK(selected_ink >= 12, "page %u indicator dot is the large dot (%u ink)", p, selected_ink);
        CHECK(other_max <= 6, "page %u other pager dots are small (max %u)", p, other_max);
        CHECK(s->log_page == p, "log at page %u (got %u)", p, (unsigned)s->log_page);
        printf("  log page %u: selected_dot=%u ink, max_other_dot=%u ink\n",
               (unsigned)p,
               selected_ink,
               other_max);
        if(p == LOG_PAGES_SPECIES) frame3 = fb;
        if(p + 1u < LOG_PAGES_TOTAL) {
            tap(s, InputKeyRight);
        }
    }
    CHECK(frame3 != NULL, "collection page rendered");
    // Right at the last page clamps.
    tap(s, InputKeyRight);
    CHECK(s->log_page == LOG_PAGES_TOTAL - 1u, "Right clamps at last page (%u)",
          (unsigned)s->log_page);
    // Left walks back to page 0 and clamps there.
    for(uint8_t p = LOG_PAGES_TOTAL - 1u; p > 0; p--) {
        tap(s, InputKeyLeft);
        CHECK(s->log_page == p - 1u, "Left to page %u (got %u)", (unsigned)(p - 1u),
              (unsigned)s->log_page);
    }
    tap(s, InputKeyLeft);
    CHECK(s->log_page == 0, "Left clamps at page 0");

    // Collection pages ignore Up/Down/OK; species pages only open detail for
    // seen species.
    tap(s, InputKeyRight);
    tap(s, InputKeyRight);
    tap(s, InputKeyRight);
    CHECK(s->log_page == LOG_PAGES_SPECIES, "back to TRINKETS page");
    tap(s, InputKeyDown);
    tap(s, InputKeyUp);
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenLog && s->log_page == LOG_PAGES_SPECIES,
          "collection page ignores Up/Down/OK");

    for(int i = 0; i < (int)LOG_PAGES_SPECIES; i++) tap(s, InputKeyLeft);
    CHECK(s->log_page == 0, "back to species page 0");
    tap(s, InputKeyDown); // row 1 species (unseen)
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenLog, "unseen species OK does not open detail");

    tap(s, InputKeyBack);
    CHECK(s->screen == ScreenDock && s->dock_cursor == DockActionLog,
          "LOG Back -> dock (LOG selected)");
    printf("LOG: 6 pages paged both ways with clamping, collection pages inert, species paging intact, Back -> dock\n");

    // --- SAVE: v3 round-trip ---------------------------------------------
    printf("\n--- SAVE v3 round-trip + v2 68-byte migration\n");
    uint8_t buf[SAVE_BYTES];
    memset(buf, 0xA5, sizeof(buf));
    uint16_t generation_in = 0x55u;
    size_t n = save_serialize(&s->save, generation_in, buf);
    CHECK(n == SAVE_BYTES, "v3 serialize length %zu == %u", n, (unsigned)SAVE_BYTES);
    CHECK(buf[0] == 'P' && buf[1] == 'A' && buf[2] == 'N' && buf[3] == 'G', "v3 magic");
    CHECK(buf[4] == SAVE_VERSION && buf[4] == 3u, "v3 version byte 3");
    CHECK(crc16_ccitt(buf, 78) == (uint16_t)(buf[78] | (buf[79] << 8)), "v3 CRC at 78..79");
    SaveData rt;
    memset(&rt, 0, sizeof(rt));
    uint16_t gen_out = 0;
    CHECK(save_parse(buf, n, &rt, &gen_out), "v3 blob parses");
    CHECK(gen_out == generation_in, "v3 generation read back (0x%04x)", (unsigned)gen_out);
    CHECK(saves_equal(&s->save, &rt), "v3 round-trip preserves every SaveData field");
    CHECK(rt.trinket_equipped == TrinketCompass, "v3 keeps equipped trinket COMPASS (%u)",
          (unsigned)rt.trinket_equipped);
    CHECK(rt.trinkets_mask == (uint16_t)(1u << TrinketCompass), "v3 keeps trinkets_mask");
    CHECK(rt.lures_mask == (uint8_t)((1u << LureFloat) | (1u << LureSpoon) | (1u << LureJig)),
          "v3 keeps lures_mask=0x%02x",
          (unsigned)rt.lures_mask);
    CHECK(rt.lure_selected == LureSpoon, "v3 keeps lure_selected SPOON (%u)",
          (unsigned)rt.lure_selected);
    CHECK(rt.bait_count[BaitWorm] == 5 && rt.bait_count[BaitMaggot] == 2 &&
              rt.bait_count[BaitMinnow] == 0 && rt.bait_count[BaitCheese] == 0,
          "v3 keeps bait_count [%u,%u,%u,%u]",
          (unsigned)rt.bait_count[0],
          (unsigned)rt.bait_count[1],
          (unsigned)rt.bait_count[2],
          (unsigned)rt.bait_count[3]);
    CHECK(rt.bait_selected == BaitWorm, "v3 keeps bait_selected WORM (%u)",
          (unsigned)rt.bait_selected);
    CHECK(rt.snags_mask == (uint8_t)(1u << SnagBoot), "v3 keeps snags_mask=0x%02x",
          (unsigned)rt.snags_mask);
    CHECK(rt.trophies_mask == (uint8_t)(1u << 1), "v3 keeps trophies_mask=0x%02x",
          (unsigned)rt.trophies_mask);
    CHECK(rt.coins == s->save.coins, "v3 keeps coins (%lu)", (unsigned long)rt.coins);
    CHECK(rt.loot_seed == s->save.loot_seed && rt.loot_seed != 0,
          "v3 keeps loot_seed (0x%04x)", (unsigned)rt.loot_seed);
    CHECK(rt.loot_seed_derived == 0, "v3 stored seed is not legacy-derived");
    CHECK((uint16_t)(buf[70] | (buf[71] << 8)) == s->save.loot_seed,
          "v3 loot_seed bytes 70..71");
    for(uint8_t i = 72; i < 78; i++) {
        CHECK(buf[i] == 0, "v3 reserved byte %u stays 0", (unsigned)i);
    }

    // --- SAVE: v2 68-byte migration (base 5328d60 layout) ----------------
    uint8_t v2[68];
    make_v2_blob(v2);
    SaveData mig;
    memset(&mig, 0xEE, sizeof(mig));
    uint16_t gen2 = 0;
    CHECK(save_parse(v2, 68, &mig, &gen2), "v2 68-byte blob migrates");
    CHECK(gen2 == 42, "v2 generation 42 (%u)", (unsigned)gen2);
    CHECK(mig.sound_on == 1 && mig.rod_level == 2 && mig.line_level == 3,
          "v2 keeps sound/rod/line (%u/%u/%u)",
          (unsigned)mig.sound_on,
          (unsigned)mig.rod_level,
          (unsigned)mig.line_level);
    CHECK(mig.coins == 1234 && mig.best_trip == 5000 && mig.best_cm == 77,
          "v2 keeps coins/best trip/best cm (%lu/%lu/%u)",
          (unsigned long)mig.coins,
          (unsigned long)mig.best_trip,
          (unsigned)mig.best_cm);
    CHECK(mig.total_casts == 40 && mig.total_catches == 12 && mig.seen_mask == 0x15,
          "v2 keeps totals/seen (%lu/%lu/0x%lx)",
          (unsigned long)mig.total_casts,
          (unsigned long)mig.total_catches,
          (unsigned long)mig.seen_mask);
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        CHECK(mig.species_best_cm[i] == (uint16_t)(20 + i), "v2 best[%u]=%u", i,
              (unsigned)mig.species_best_cm[i]);
        CHECK(mig.species_caught[i] == (uint16_t)(i + 1), "v2 caught[%u]=%u", i,
              (unsigned)mig.species_caught[i]);
    }
    CHECK(mig.bait_count[BaitWorm] == 4, "v2 byte 11 bait_charges -> WORM stack 4 (%u)",
          (unsigned)mig.bait_count[BaitWorm]);
    CHECK(mig.bait_count[BaitMaggot] == 0 && mig.bait_count[BaitMinnow] == 0 &&
              mig.bait_count[BaitCheese] == 0,
          "v2 other bait stacks default 0");
    CHECK(mig.bait_selected == BaitWorm, "v2 bait_selected defaults WORM");
    CHECK(mig.lures_mask == (uint8_t)(1u << LureFloat), "v2 lures_mask defaults FLOAT");
    CHECK(mig.lure_selected == LureFloat, "v2 lure_selected defaults FLOAT");
    CHECK(mig.trinkets_mask == 0 && mig.trinket_equipped == NO_TRINKET,
          "v2 trinkets default empty/none");
    CHECK(mig.snags_mask == 0 && mig.trophies_mask == 0, "v2 snags/trophies default 0");
    CHECK(mig.loot_seed != 0, "v2 derives a nonzero loot_seed (%u)", (unsigned)mig.loot_seed);
    CHECK(mig.loot_seed == save_loot_seed_derive(&mig), "v2 derived seed matches helper");
    CHECK(mig.loot_seed_derived == 1, "v2 derived seed flagged for save_dirty");

    // Migrated save serializes as v3 and round-trips unchanged.
    uint8_t v2_reser[SAVE_BYTES];
    size_t n2 = save_serialize(&mig, 0, v2_reser);
    CHECK(n2 == SAVE_BYTES && v2_reser[4] == 3u, "migrated v2 serializes as v3 (%zu)", n2);
    SaveData mig2;
    CHECK(save_parse(v2_reser, n2, &mig2, NULL), "migrated v3 parses");
    CHECK(saves_equal(&mig, &mig2), "migrated save v3 round-trips");
    CHECK(mig2.loot_seed == mig.loot_seed && mig2.loot_seed_derived == 0,
          "migrated seed persists and clears the derived flag");

    // An old v3 file with a zero seed loads with 0 and derives on first
    // game_update (save_dirty set so the seed persists), deterministically.
    SaveData z3;
    save_defaults(&z3);
    z3.coins = 4321;
    size_t n3 = save_serialize(&z3, 0, buf);
    SaveData old3;
    CHECK(save_parse(buf, n3, &old3, &gen_out), "old v3 zero-seed parses");
    CHECK(old3.loot_seed == 0 && old3.loot_seed_derived == 0, "old v3 zero-seed reads 0");
    GameState og;
    game_init(&og, 1);
    og.save = old3;
    og.save_dirty = false;
    game_update(&og, 5);
    CHECK(og.save.loot_seed != 0, "old v3 zero-seed derives lazily (%u)",
          (unsigned)og.save.loot_seed);
    CHECK(og.save.loot_seed == save_loot_seed_derive(&og.save), "lazy seed matches helper");
    CHECK(og.save_dirty, "old v3 lazy seed marks save_dirty");

    // A parsed legacy save promoted into a GameState raises save_dirty on the
    // first update so the derived seed is written back.
    GameState mg;
    game_init(&mg, 1);
    mg.save = mig;
    mg.save_dirty = false;
    game_update(&mg, 5);
    CHECK(mg.save_dirty, "legacy derived seed marks save_dirty on first update");
    CHECK(mg.save.loot_seed == mig.loot_seed, "legacy seed kept");
    CHECK(mg.save.loot_seed_derived == 0, "derived flag cleared after promotion");
    printf("v2 68-byte -> v3: coins=%lu best_trip=%lu bait_worm=%u lures=0x%02x selected=%u trinket=%u\n",
           (unsigned long)mig.coins,
           (unsigned long)mig.best_trip,
           (unsigned)mig.bait_count[BaitWorm],
           (unsigned)mig.lures_mask,
           (unsigned)mig.lure_selected,
           (unsigned)mig.trinket_equipped);
    printf("sizeof(SaveData)=%zu sizeof(GameState)=%zu SAVE_BYTES=%u SAVE_VERSION=%u\n",
           sizeof(SaveData),
           sizeof(GameState),
           (unsigned)SAVE_BYTES,
           (unsigned)SAVE_VERSION);
}

// ---------------------------------------------------------------------------
// Part B: real cast -> bite -> strike -> fight landing with a drop -> summary
// ---------------------------------------------------------------------------

static bool drive_first_landing(uint32_t seed, GameState* s) {
    game_init(s, seed);
    s->save.bait_count[BaitWorm] = 1; // fixture: a landing must spend this charge
    tap(s, InputKeyOk); // title -> mode
    tap(s, InputKeyOk); // mode -> dock
    tap(s, InputKeyOk); // dock CAST -> cast screen
    if(s->screen != ScreenCast) return false;

    // Cast (~405 power -> mid band, a common fish on the easy first catch).
    game_on_input(s, InputKeyOk, true);
    upd(s, 450);
    game_on_input(s, InputKeyOk, false);
    if(s->screen != ScreenWait) return false;

    // Wait for the bite (up to 60 s of simulated time).
    int guard = 0;
    while(s->screen == ScreenWait && !s->biting && guard++ < 12000) game_update(s, 5);
    if(!s->biting) return false;
    guard = 0;
    while(s->screen == ScreenWait && s->biting && s->bite_age_ms < 150 && guard++ < 200) {
        game_update(s, 5);
    }
    if(!s->biting) return false;

    // Strike and keep OK held: the easy-first fish has no bursts and lands on
    // a continuous hold (fight-feel section (f)).
    game_on_input(s, InputKeyOk, true);
    if(s->screen != ScreenFight) {
        game_on_input(s, InputKeyOk, false);
        return false;
    }
    guard = 0;
    while(s->screen == ScreenFight && guard++ < 20000) game_update(s, 5);
    game_on_input(s, InputKeyOk, false);
    if(s->screen != ScreenResult || s->result_kind != ResultCaught) return false;
    return true;
}

static void part_b_landing_and_summary(void) {
    printf("\n=== Part B: real cast -> bite -> strike -> fight -> ResultCaught with a landing drop -> summary\n");
    GameState* s = &g_b;
    uint32_t found_seed = 0;
    int landings = 0;
    int no_drops = 0;
    bool found = false;

    for(uint32_t seed = 1; seed <= 400 && !found; seed++) {
        GameState tmp;
        if(!drive_first_landing(seed, &tmp)) continue;
        landings++;
        LootDrop d = tmp.result_drop;
        // The landing spends one charge of the selected bait before the drop
        // roll; a WORM bait drop then adds its amount back to the same stack.
        uint8_t worm_after = (d.kind == LootBait && d.id == BaitWorm) ? d.amount : 0u;
        CHECK(tmp.save.bait_count[BaitWorm] == worm_after,
              "seed %u landing spent the selected WORM charge (1 -> %u, drop kind=%u id=%u amt=%u)",
              seed,
              (unsigned)tmp.save.bait_count[BaitWorm],
              (unsigned)d.kind,
              (unsigned)d.id,
              (unsigned)d.amount);
        bool valid = d.kind == LootNone ||
                     (d.kind == LootTrinket && d.id < TrinketCount) ||
                     (d.kind == LootLure && d.id < LureCount && d.id != LureFloat) ||
                     (d.kind == LootBait && d.id < BaitCount && d.amount >= 1 &&
                      d.amount <= 3);
        CHECK(valid, "seed %u valid result_drop (kind=%u id=%u amount=%u)", seed,
              (unsigned)d.kind, (unsigned)d.id, (unsigned)d.amount);
        if(d.kind == LootTrinket) {
            CHECK((tmp.save.trinkets_mask & (uint16_t)(1u << d.id)) != 0,
                  "seed %u trinket drop mask bit", seed);
            CHECK(tmp.save_dirty, "seed %u trinket drop save_dirty", seed);
        } else if(d.kind == LootLure) {
            CHECK((tmp.save.lures_mask & (uint8_t)(1u << d.id)) != 0,
                  "seed %u lure drop mask bit", seed);
            CHECK(tmp.save_dirty, "seed %u lure drop save_dirty", seed);
        } else if(d.kind == LootBait) {
            CHECK(tmp.save.bait_count[d.id] >= d.amount,
                  "seed %u bait drop added to the stack", seed);
            CHECK(tmp.save_dirty, "seed %u bait drop save_dirty", seed);
        }
        if(d.kind != LootNone) {
            *s = tmp;
            found = true;
            found_seed = seed;
            break;
        }
        no_drops++;
    }
    printf("landing loop: seeds tried -> %d landed, %d without a drop; found drop on seed %u\n",
           landings,
           no_drops,
           found_seed);
    CHECK(found, "found a landing with a result_drop within 400 seeds");
    if(!found) return;

    const LootDrop* d = &s->result_drop;
    const char* item = "?";
    if(d->kind == LootTrinket) item = TRINKETS[d->id].name;
    else if(d->kind == LootLure) item = LURES[d->id].name;
    else if(d->kind == LootBait) item = BAITS[d->id].name;
    printf("landing: seed=%u fish=%s cm=%u coins=%lu drop=%s %s id=%u amount=%u\n",
           (unsigned)found_seed,
           game_species(s->result_fish)->name,
           (unsigned)s->result_cm,
           (unsigned long)s->result_coins,
           loot_kind_name(d->kind),
           item,
           (unsigned)d->id,
           (unsigned)d->amount);
    CHECK(s->result_fish < SPECIES_COUNT, "landing result_fish valid (%u)",
          (unsigned)s->result_fish);
    CHECK(s->result_cm > 0 && s->result_coins > 0, "landing size/coins set");

    upd(s, 700);
    render_state("e2e_result_drop", s, 0);

    // Result -> next cast; a trinket landing drop shows the ResultTrinket
    // rarity card first (cast not advanced until the second OK).
    if(s->result_drop.kind == LootTrinket) {
        CHECK(s->result_kind == ResultCaught, "trinket landing starts on ResultCaught");
        CHECK(s->result_trinket_new, "trinket landing recorded NEW");
        tap(s, InputKeyOk);
        CHECK(s->screen == ScreenResult && s->result_kind == ResultTrinket,
              "trinket landing OK -> ResultTrinket card (%d/%d)",
              (int)s->screen,
              (int)s->result_kind);
        CHECK(s->result_trinket == s->result_drop.id, "trinket card id matches drop");
        CHECK(s->casts_left == TRIP_CASTS - 1u, "trinket card keeps the cast unadvanced");
        upd(s, 700);
        render_state("e2e_trinket_card", s, 0);
    }
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenCast, "landing result OK -> next cast (%d)", (int)s->screen);
    CHECK(s->casts_left == TRIP_CASTS - 1u, "landing cast consumed 6 -> 5 (casts_left=%u)",
          (unsigned)s->casts_left);

    for(int c = 0; c < 5; c++) {
        CHECK(s->screen == ScreenCast, "burn cast %d starts on cast", c + 1);
        game_on_input(s, InputKeyOk, true);
        upd(s, 150);
        game_on_input(s, InputKeyOk, false);
        CHECK(s->screen == ScreenWait, "burn cast %d enters wait (%d)", c + 1, (int)s->screen);
        game_on_input(s, InputKeyOk, true); // early reel (also held through flight)
        CHECK(s->screen == ScreenRetrieve, "burn cast %d early reel -> retrieve (%d)", c + 1,
              (int)s->screen);
        int g = 0;
        while(s->screen == ScreenRetrieve && g++ < 4000) game_update(s, 5);
        game_on_input(s, InputKeyOk, false);
        if(c < 4) {
            CHECK(s->screen == ScreenCast, "burn cast %d -> next cast (%d)", c + 1,
                  (int)s->screen);
        } else {
            CHECK(s->screen == ScreenSummary, "last cast -> summary (%d)", (int)s->screen);
        }
    }
    CHECK(s->screen == ScreenSummary, "trip ends on the summary");
    CHECK(s->casts_left == 0, "summary has 0 casts left");
    upd(s, 500);
    render_state("e2e_summary", s, 0);
    tap(s, InputKeyBack);
    CHECK(s->screen == ScreenDock && s->dock_cursor == DockActionCast,
          "summary Back -> dock (CAST selected)");
    printf("summary -> Back -> dock: screen=%d cursor=%u\n",
           (int)s->screen,
           (unsigned)s->dock_cursor);
}

int main(int argc, char** argv) {
    if(argc > 1) g_dir = argv[1];
    canvas_host_init(&g_canvas);

    part_a_ui_and_snag();
    part_a_log_and_save();
    part_b_landing_and_summary();

    if(g_fails != 0) {
        printf("\nloot_e2e_check: %d FAILURE(S)\n", g_fails);
        return 1;
    }
    printf("\nloot_e2e_check OK: title/dock/gear/shop/cast/snag/haul/pause/log/save/landing/drop/summary\n");
    printf("PBMs written to %s\n", g_dir);
    return 0;
}