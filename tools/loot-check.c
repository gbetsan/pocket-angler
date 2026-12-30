// Pocket Angler - loot / trinket / save-v3 host checks.
//
// Build (pure game modules + emu shim headers):
//   clang -std=c11 -O1 -g -w -I src/game -I src/render -I emu/include \
//     -I emu/shim -I emu/shim/u8g2 tools/loot-check.c src/game/*.c \
//     src/render/*.c emu/shim/canvas.c emu/shim/input.c \
//     emu/build/libu8g2.a -o /tmp/loot-check && /tmp/loot-check
//
// Covers: fresh-save defaults, v3 round-trip, v2 68-byte migration, bad /
// newer / truncated files, modifier neutral values + every trinket/lure/bait
// row, deterministic valid drop rolls, snag roll/apply ranges and masks.

#include "game.h"
#include "loot.h"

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

static uint16_t get_u16(const uint8_t* p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static bool saves_equal(const SaveData* a, const SaveData* b) {
    if(a->sound_on != b->sound_on || a->rod_level != b->rod_level ||
       a->line_level != b->line_level || a->bait_selected != b->bait_selected ||
       a->lures_mask != b->lures_mask || a->lure_selected != b->lure_selected ||
       a->trinkets_mask != b->trinkets_mask ||
       a->trinket_equipped != b->trinket_equipped ||
       a->snags_mask != b->snags_mask || a->trophies_mask != b->trophies_mask ||
       a->coins != b->coins || a->best_trip != b->best_trip ||
       a->best_cm != b->best_cm || a->total_casts != b->total_casts ||
       a->total_catches != b->total_catches || a->seen_mask != b->seen_mask ||
       a->loot_seed != b->loot_seed || a->loot_seed_derived != b->loot_seed_derived) {
        return false;
    }
    if(memcmp(a->bait_count, b->bait_count, sizeof(a->bait_count)) != 0) return false;
    if(memcmp(a->species_best_cm, b->species_best_cm, sizeof(a->species_best_cm)) != 0)
        return false;
    if(memcmp(a->species_caught, b->species_caught, sizeof(a->species_caught)) != 0)
        return false;
    return true;
}

// ---------------------------------------------------------------------------
// 1. Fresh-save defaults
// ---------------------------------------------------------------------------

static void test_defaults(void) {
    CHECK(SAVE_VERSION == 3u, "SAVE_VERSION is 3");
    CHECK(SAVE_BYTES == 80u, "SAVE_BYTES is 80");
    CHECK(SAVE_MIN_BYTES == 68u, "legacy minimum is 68");
    printf("SAVE_BYTES=%u SAVE_VERSION=%u sizeof(SaveData)=%zu sizeof(GameState)=%zu\n",
           (unsigned)SAVE_BYTES,
           (unsigned)SAVE_VERSION,
           sizeof(SaveData),
           sizeof(GameState));

    SaveData s;
    save_defaults(&s);
    CHECK(s.sound_on == 1 && s.rod_level == 1 && s.line_level == 1, "fresh levels");
    CHECK(s.lures_mask == (uint8_t)(1u << LureFloat), "lures_mask default = FLOAT");
    CHECK(s.lure_selected == LureFloat, "lure_selected default = FLOAT");
    CHECK(s.bait_selected == BaitWorm, "bait_selected default = WORM");
    CHECK(s.trinket_equipped == NO_TRINKET, "no trinket equipped");
    CHECK(s.trinkets_mask == 0, "trinkets frozen empty");
    CHECK(s.snags_mask == 0, "no snags found");
    CHECK(s.trophies_mask == 0, "no trophies");
    CHECK(s.loot_seed == 0, "save_defaults loot_seed is 0 (unset)");
    for(uint8_t i = 0; i < BaitCount; i++) {
        CHECK(s.bait_count[i] == 0, "bait_count[%u] starts 0", (unsigned)i);
    }

    GameState g;
    game_init(&g, 7);
    // Fresh game_init derives a nonzero loot_seed from the game seed.
    CHECK(g.save.loot_seed == (uint16_t)((7u >> 8) ^ 0x5A5Au), "game_init loot_seed formula");
    CHECK(g.save.loot_seed != 0, "game_init loot_seed nonzero");
    CHECK(g.save.loot_seed_derived == 0, "fresh seed is not legacy-derived");
    uint16_t keep_seed = g.save.loot_seed;
    g.save.loot_seed = 0;
    CHECK(saves_equal(&g.save, &s), "game_init uses save_defaults");
    g.save.loot_seed = keep_seed;
    CHECK(game_lure_selected(&g) == LureFloat, "selected lure accessor");
    CHECK(game_bait_selected(&g) == BaitWorm, "selected bait accessor");
    CHECK(game_trinket_equipped(&g) == NO_TRINKET, "equipped trinket accessor");
    CHECK(game_bait_charges(&g, BaitWorm) == 0, "worm charges accessor");
    CHECK(game_bait_charges(&g, BaitCount) == 0, "invalid bait id -> 0");
    CHECK(game_has_lure(&g, LureFloat), "float owned by default");
    CHECK(!game_has_lure(&g, LureSpoon), "spoon not owned by default");
    CHECK(!game_has_lure(&g, LureCount), "invalid lure id not owned");
    CHECK(!game_has_trinket(&g, TrinketCompass), "no trinkets by default");
    CHECK(!game_has_trinket(&g, TrinketCount), "invalid trinket id not owned");
}

// ---------------------------------------------------------------------------
// 2. v3 round-trip
// ---------------------------------------------------------------------------

static void test_v3_roundtrip(void) {
    SaveData in;
    save_defaults(&in);
    in.sound_on = 0;
    in.rod_level = 2;
    in.line_level = 3;
    in.coins = 12345;
    in.best_trip = 777;
    in.best_cm = 88;
    in.total_casts = 42;
    in.total_catches = 9;
    in.seen_mask = 0x2Au;
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        in.species_best_cm[i] = (uint16_t)(20 + i);
        in.species_caught[i] = (uint16_t)(i + 1);
    }
    in.bait_count[BaitWorm] = 5;
    in.bait_count[BaitMaggot] = 1;
    in.bait_count[BaitMinnow] = 2;
    in.bait_count[BaitCheese] = 3;
    in.bait_selected = BaitCheese;
    in.lures_mask = (uint8_t)((1u << LureFloat) | (1u << LureJig));
    in.lure_selected = LureJig;
    in.trinkets_mask = (uint16_t)((1u << TrinketCompass) | (1u << TrinketTooth));
    in.trinket_equipped = TrinketTooth;
    in.snags_mask = (uint8_t)((1u << SnagBottle) | (1u << SnagCrate));
    in.trophies_mask = (uint8_t)((1u << 1) | (1u << 4));
    in.loot_seed = 0x1234;
    in.loot_seed_derived = 0;

    uint8_t buf[SAVE_BYTES + 4];
    memset(buf, 0xA5, sizeof(buf));
    size_t n = save_serialize(&in, 0x1234, buf);
    CHECK(n == SAVE_BYTES, "serialized %zu == %u", n, (unsigned)SAVE_BYTES);
    CHECK(buf[0] == 'P' && buf[1] == 'A' && buf[2] == 'N' && buf[3] == 'G', "magic");
    CHECK(buf[4] == SAVE_VERSION && buf[4] == 3u, "version byte 3");
    CHECK(get_u16(buf + 78) == crc16_ccitt(buf, 78), "CRC at 78..79");
    CHECK(get_u16(buf + 6) == 0x1234, "generation at 6..7");
    CHECK(get_u16(buf + 70) == 0x1234, "loot_seed serialized at bytes 70..71");
    for(uint8_t i = 72; i < 78; i++) {
        CHECK(buf[i] == 0, "reserved byte %u stays 0", (unsigned)i);
    }

    SaveData out;
    memset(&out, 0xEE, sizeof(out));
    uint16_t gen = 0;
    CHECK(save_parse(buf, n, &out, &gen), "v3 parses");
    CHECK(gen == 0x1234, "generation read back");
    CHECK(saves_equal(&in, &out), "v3 round-trips every field");
    CHECK(out.bait_count[BaitWorm] == 5 && out.bait_count[BaitCheese] == 3, "bait counts");

    // Fresh default round-trip too (with a nonzero seed; a zero seed derives).
    SaveData d;
    save_defaults(&d);
    d.loot_seed = 0xBEEF;
    n = save_serialize(&d, 0, buf);
    CHECK(save_parse(buf, n, &out, &gen), "default v3 parses");
    CHECK(saves_equal(&d, &out), "default v3 round-trips");

    // An old v3 file with loot_seed == 0 (written before the seed existed)
    // parses with 0; game_update / game_on_input derive the seed lazily from
    // the counters and raise save_dirty so it persists.
    SaveData z;
    save_defaults(&z);
    z.coins = 4321;
    z.total_casts = 12;
    z.total_catches = 3;
    z.seen_mask = 0x0F;
    n = save_serialize(&z, 0, buf);
    CHECK(get_u16(buf + 70) == 0, "raw old-v3 seed is 0");
    SaveData oz;
    CHECK(save_parse(buf, n, &oz, &gen), "old v3 zero-seed parses");
    CHECK(saves_equal(&z, &oz), "old v3 zero-seed round-trips untouched");
    GameState lazy;
    game_init(&lazy, 1);
    lazy.save = oz;
    lazy.save_dirty = false;
    game_update(&lazy, 5);
    CHECK(lazy.save.loot_seed != 0, "old v3 zero-seed derives nonzero lazily (%u)",
          (unsigned)lazy.save.loot_seed);
    CHECK(lazy.save.loot_seed == save_loot_seed_derive(&lazy.save),
          "lazy derived seed matches helper");
    CHECK(lazy.save_dirty, "lazy derived seed marks save_dirty");
    SaveData oz2;
    CHECK(save_parse(buf, n, &oz2, &gen), "old v3 zero-seed parses twice");
    GameState lazy2;
    game_init(&lazy2, 99);
    lazy2.save = oz2;
    game_update(&lazy2, 5);
    CHECK(lazy2.save.loot_seed == lazy.save.loot_seed, "lazy derived seed deterministic");
}

// ---------------------------------------------------------------------------
// 3. v2 68-byte migration
// ---------------------------------------------------------------------------

static size_t make_v2_blob(uint8_t* blob, uint8_t version, uint8_t bait_charges) {
    memset(blob, 0, 68);
    blob[0] = 'P';
    blob[1] = 'A';
    blob[2] = 'N';
    blob[3] = 'G';
    blob[4] = version;
    blob[5] = 0;
    put_u16(blob + 6, 42);
    blob[8] = 1;
    blob[9] = 2;
    blob[10] = 3;
    blob[11] = bait_charges;
    put_u32(blob + 12, 777);
    put_u32(blob + 16, 1234);
    put_u16(blob + 20, 55);
    put_u32(blob + 22, 99);
    put_u32(blob + 26, 17);
    put_u32(blob + 30, 0x2A);
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        put_u16(blob + 34 + i * 2, (uint16_t)(20 + i));
        if(version >= 2) put_u16(blob + 46 + i * 2, (uint16_t)(i + 1));
    }
    put_u16(blob + 66, crc16_ccitt(blob, 66));
    return 68;
}

static void test_v2_migration(void) {
    uint8_t blob[80];
    size_t n = make_v2_blob(blob, 2, 4);
    SaveData out;
    uint16_t gen = 0;
    CHECK(save_parse(blob, n, &out, &gen), "v2 68-byte blob parses");
    CHECK(gen == 42, "v2 generation");
    CHECK(out.sound_on == 1 && out.rod_level == 2 && out.line_level == 3, "v2 levels");
    CHECK(out.bait_count[BaitWorm] == 4, "v2 bait_charges -> bait_count[WORM]");
    for(uint8_t i = BaitMaggot; i < BaitCount; i++) {
        CHECK(out.bait_count[i] == 0, "v2 new bait stack %u is 0", (unsigned)i);
    }
    CHECK(out.bait_selected == BaitWorm, "v2 bait_selected defaults WORM");
    CHECK(out.lures_mask == (uint8_t)(1u << LureFloat), "v2 lures_mask = FLOAT");
    CHECK(out.lure_selected == LureFloat, "v2 lure_selected = FLOAT");
    CHECK(out.trinkets_mask == 0, "v2 no trinkets");
    CHECK(out.trinket_equipped == NO_TRINKET, "v2 no equipped trinket");
    CHECK(out.snags_mask == 0 && out.trophies_mask == 0, "v2 no snags/trophies");
    CHECK(out.coins == 777 && out.best_trip == 1234 && out.best_cm == 55, "v2 counters");
    CHECK(out.total_casts == 99 && out.total_catches == 17 && out.seen_mask == 0x2A,
          "v2 totals/mask");
    CHECK(out.loot_seed != 0, "v2 migration derives a nonzero loot_seed (%u)",
          (unsigned)out.loot_seed);
    CHECK(out.loot_seed == save_loot_seed_derive(&out), "v2 derived seed matches helper");
    CHECK(out.loot_seed_derived == 1, "v2 derived seed flagged for save_dirty");
    uint16_t v2_seed = out.loot_seed;
    CHECK(save_parse(blob, n, &out, &gen) && out.loot_seed == v2_seed,
          "v2 migration seed deterministic");
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        CHECK(out.species_best_cm[i] == (uint16_t)(20 + i), "v2 best[%u]", (unsigned)i);
        CHECK(out.species_caught[i] == (uint16_t)(i + 1), "v2 caught[%u]", (unsigned)i);
    }

    // A legacy blob with trailing bytes (e.g. a bigger read buffer) still parses.
    uint8_t padded[80];
    memcpy(padded, blob, 68);
    memset(padded + 68, 0xEE, 12);
    CHECK(save_parse(padded, 80, &out, &gen), "v2 blob in an 80-byte buffer parses");
    CHECK(out.coins == 777 && out.bait_count[BaitWorm] == 4, "v2 padded fields");

    // Old bait_charges beyond BAIT_MAX clamps.
    n = make_v2_blob(blob, 2, 99);
    CHECK(save_parse(blob, n, &out, &gen), "v2 clamped blob parses");
    CHECK(out.bait_count[BaitWorm] == BAIT_MAX, "v2 bait_charges clamped to BAIT_MAX");

    // v1 migrates too: counts stay 0.
    n = make_v2_blob(blob, 1, 2);
    CHECK(save_parse(blob, n, &out, &gen), "v1 blob parses");
    CHECK(out.bait_count[BaitWorm] == 2, "v1 bait_charges -> worm");
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        CHECK(out.species_caught[i] == 0, "v1 caught[%u] stays 0", (unsigned)i);
    }
}

// ---------------------------------------------------------------------------
// 4. Rejections / sanitizing
// ---------------------------------------------------------------------------

static void test_rejects(void) {
    SaveData in;
    save_defaults(&in);
    uint8_t buf[SAVE_BYTES];
    uint8_t copy[SAVE_BYTES];
    size_t n = save_serialize(&in, 1, buf);
    SaveData out;
    uint16_t gen = 0;

    CHECK(!save_parse(NULL, n, &out, &gen), "NULL input rejected");
    CHECK(!save_parse(buf, n, NULL, &gen), "NULL output rejected");

    memcpy(copy, buf, n);
    copy[0] = 'X';
    put_u16(copy + 78, crc16_ccitt(copy, 78));
    CHECK(!save_parse(copy, n, &out, &gen), "bad magic rejected");

    memcpy(copy, buf, n);
    copy[78] ^= 0xFFu;
    CHECK(!save_parse(copy, n, &out, &gen), "bad CRC rejected");

    memcpy(copy, buf, n);
    copy[4] = SAVE_VERSION + 1u;
    put_u16(copy + 78, crc16_ccitt(copy, 78));
    CHECK(!save_parse(copy, n, &out, &gen), "newer version rejected");

    memcpy(copy, buf, n);
    copy[4] = 0;
    put_u16(copy + 78, crc16_ccitt(copy, 78));
    CHECK(!save_parse(copy, n, &out, &gen), "version 0 rejected");

    CHECK(!save_parse(buf, n - 1u, &out, &gen), "truncated v3 (79 B) rejected");
    CHECK(!save_parse(buf, SAVE_MIN_BYTES - 1u, &out, &gen), "67 B rejected");
    CHECK(!save_parse(buf, SAVE_MIN_BYTES, &out, &gen), "v3 with only 68 B rejected");

    // A v3 file with out-of-range ids sanitizes rather than pointing at junk.
    memcpy(copy, buf, n);
    copy[63] = 99; // lure_selected
    copy[66] = 200; // trinket_equipped
    copy[69] = 200; // bait_selected
    copy[62] = 0; // lures_mask: float is forced back
    put_u16(copy + 78, crc16_ccitt(copy, 78));
    CHECK(save_parse(copy, n, &out, &gen), "sanitized v3 parses");
    CHECK(out.lure_selected == LureFloat, "bad lure_selected -> FLOAT");
    CHECK(out.lures_mask == (uint8_t)(1u << LureFloat), "float forced owned");
    CHECK(out.trinket_equipped == NO_TRINKET, "bad/unequipped trinket -> NONE");
    CHECK(out.bait_selected == BaitWorm, "bad bait_selected -> WORM");

    // Equipped trinket with the mask bit missing is dropped.
    save_defaults(&in);
    n = save_serialize(&in, 1, buf);
    memcpy(copy, buf, n);
    copy[66] = TrinketCompass; // mask bit not set
    put_u16(copy + 78, crc16_ccitt(copy, 78));
    CHECK(save_parse(copy, n, &out, &gen), "unowned-equipped parses");
    CHECK(out.trinket_equipped == NO_TRINKET, "unowned trinket not equipped");

    // A selected unowned lure falls back to FLOAT.
    memcpy(copy, buf, n);
    copy[62] = (uint8_t)((1u << LureFloat) | (1u << LureSpoon));
    copy[63] = LureJig; // not in mask
    put_u16(copy + 78, crc16_ccitt(copy, 78));
    CHECK(save_parse(copy, n, &out, &gen), "unowned-lure parses");
    CHECK(out.lure_selected == LureFloat, "unowned selected lure -> FLOAT");
}

// ---------------------------------------------------------------------------
// 5. Modifier getters
// ---------------------------------------------------------------------------

static void equip(GameState* g, uint8_t id) {
    g->save.trinkets_mask |= (uint16_t)(1u << id);
    g->save.trinket_equipped = id;
}

static void select_lure(GameState* g, uint8_t id) {
    g->save.lures_mask |= (uint8_t)(1u << id);
    g->save.lure_selected = id;
}

static void select_bait(GameState* g, uint8_t id) {
    g->save.bait_selected = id;
}

static void test_modifiers(void) {
    GameState g;
    game_init(&g, 3);

    // Defaults: no trinket, FLOAT lure, WORM bait (its documented baseline is
    // 85% settle and +1 luck; everything else is neutral).
    CHECK(game_mod_perfect_window_pct(&g) == 100, "default perfect window");
    CHECK(game_mod_snap_bonus(&g) == 0, "default snap bonus");
    CHECK(game_mod_strike_window_ms_add(&g) == 0, "default strike add");
    CHECK(game_mod_big_cut_delta(&g) == 0, "default big cut");
    CHECK(game_mod_coin_pct(&g) == 100, "default coin pct");
    CHECK(game_mod_bounty_pct(&g) == 100, "default bounty pct");
    CHECK(game_mod_luck(&g) == 1, "default luck = worm +1");
    CHECK(game_mod_settle_pct(&g) == 85, "default settle = float 100 x worm 85");
    for(uint8_t sp = 0; sp < SPECIES_COUNT; sp++) {
        CHECK(game_mod_species_weight_pct(&g, sp) == 100, "default species %u", (unsigned)sp);
    }
    CHECK(game_mod_species_weight_pct(&g, SPECIES_COUNT) == 100, "invalid species neutral");
    CHECK(game_mod_jig_pulse_pct(&g) == 100, "default jig pulse");

    // Trinkets one by one.
    equip(&g, TrinketCompass);
    CHECK(game_mod_perfect_window_pct(&g) == 120, "COMPASS +20%% perfect window");
    CHECK(game_mod_snap_bonus(&g) == 0, "compass leaves snap neutral");
    CHECK(game_has_trinket(&g, TrinketCompass), "compass owned");
    CHECK(game_trinket_equipped(&g) == TrinketCompass, "compass equipped");

    game_init(&g, 3);
    equip(&g, TrinketSpoon);
    CHECK(game_mod_luck(&g) == 2, "SPOON +1 luck (worm +1)");
    CHECK(game_mod_perfect_window_pct(&g) == 100, "spoon leaves perfect neutral");

    game_init(&g, 3);
    equip(&g, TrinketAnchor);
    CHECK(game_mod_snap_bonus(&g) == 40, "ANCHOR +40 snap");
    CHECK(game_mod_strike_window_ms_add(&g) == 0, "anchor leaves strike neutral");

    game_init(&g, 3);
    equip(&g, TrinketFeather);
    CHECK(game_mod_big_cut_delta(&g) == -6, "FEATHER -6 big cut");

    game_init(&g, 3);
    equip(&g, TrinketFloat);
    CHECK(game_mod_strike_window_ms_add(&g) == 150, "FLOAT +150 ms strike");

    game_init(&g, 3);
    equip(&g, TrinketPenny);
    CHECK(game_mod_coin_pct(&g) == 110, "PENNY +10%% coins");

    game_init(&g, 3);
    equip(&g, TrinketTooth);
    CHECK(game_mod_bounty_pct(&g) == 125, "TOOTH +25%% bounty");

    game_init(&g, 3);
    equip(&g, TrinketBloodHook);
    CHECK(game_mod_snap_bonus(&g) == -60, "BLOOD HOOK -60 snap");
    CHECK(game_mod_settle_pct(&g) == 63, "BLOOD HOOK settle 85 x 75/100");
    CHECK(game_mod_luck(&g) == 1, "BLOOD HOOK leaves luck neutral");
    CHECK(game_mod_jig_pulse_pct(&g) == 100, "BLOOD HOOK leaves jig pulse neutral");
    CHECK(game_mod_perfect_window_pct(&g) == 100, "BLOOD HOOK leaves perfect neutral");

    // Lures (with worm bait, which has all species 100).
    static const int16_t lure_sp[LureCount][SPECIES_COUNT] = {
        {100, 100, 100, 100, 100, 100},
        {80, 90, 100, 250, 150, 120},
        {50, 80, 130, 90, 200, 200},
    };
    static const int16_t lure_settle[LureCount] = {100, 90, 110};
    static const int16_t lure_jig[LureCount] = {100, 100, 150};
    for(uint8_t l = 0; l < LureCount; l++) {
        game_init(&g, 3);
        select_lure(&g, l);
        CHECK(game_lure_selected(&g) == l, "lure %u selected", (unsigned)l);
        CHECK(game_has_lure(&g, l), "lure %u owned", (unsigned)l);
        for(uint8_t sp = 0; sp < SPECIES_COUNT; sp++) {
            CHECK(game_mod_species_weight_pct(&g, sp) == lure_sp[l][sp],
                  "lure %u species %u = %d",
                  (unsigned)l,
                  (unsigned)sp,
                  (int)lure_sp[l][sp]);
        }
        CHECK(game_mod_settle_pct(&g) == lure_settle[l] * 85 / 100,
              "lure %u settle x worm",
              (unsigned)l);
        CHECK(game_mod_jig_pulse_pct(&g) == lure_jig[l],
              "lure %u jig pulse",
              (unsigned)l);
    }

    // Baits (with float lure, neutral).
    static const int16_t bait_settle[BaitCount] = {85, 65, 100, 110};
    static const int16_t bait_luck[BaitCount] = {1, 0, 0, 0};
    static const int16_t bait_sp[BaitCount][SPECIES_COUNT] = {
        {100, 100, 100, 100, 100, 100},
        {100, 100, 100, 100, 100, 100},
        {100, 100, 100, 180, 150, 100},
        {100, 100, 100, 100, 100, 300},
    };
    for(uint8_t b = 0; b < BaitCount; b++) {
        game_init(&g, 3);
        select_bait(&g, b);
        CHECK(game_bait_selected(&g) == b, "bait %u selected", (unsigned)b);
        CHECK(game_mod_settle_pct(&g) == bait_settle[b], "bait %u settle", (unsigned)b);
        CHECK(game_mod_luck(&g) == bait_luck[b], "bait %u luck", (unsigned)b);
        for(uint8_t sp = 0; sp < SPECIES_COUNT; sp++) {
            CHECK(game_mod_species_weight_pct(&g, sp) == bait_sp[b][sp],
                  "bait %u species %u = %d",
                  (unsigned)b,
                  (unsigned)sp,
                  (int)bait_sp[b][sp]);
        }
    }

    // Combined: SPOON lure x MINNOW bait x SHINY SPOON trinket.
    game_init(&g, 3);
    select_lure(&g, LureSpoon);
    select_bait(&g, BaitMinnow);
    equip(&g, TrinketSpoon);
    CHECK(game_mod_species_weight_pct(&g, 3) == 450, "SPOON x MINNOW PIKE = 450");
    CHECK(game_mod_species_weight_pct(&g, 4) == 225, "SPOON x MINNOW CATFISH = 225");
    CHECK(game_mod_species_weight_pct(&g, 0) == 80, "SPOON x MINNOW MINNOW = 80");
    CHECK(game_mod_settle_pct(&g) == 90, "SPOON x MINNOW settle = 90");
    CHECK(game_mod_luck(&g) == 1, "SPOON trinket + MINNOW bait luck = 1");

    // CURSED Blood Hook multiplies the combined settle by 75%.
    game_init(&g, 3);
    select_lure(&g, LureSpoon);
    select_bait(&g, BaitWorm);
    equip(&g, TrinketBloodHook);
    CHECK(game_mod_settle_pct(&g) == 57, "SPOON x WORM x BLOOD HOOK = 57");
}

// ---------------------------------------------------------------------------
// 6. Drop rolls
// ---------------------------------------------------------------------------

static bool drop_valid(const GameState* g, const LootDrop* d) {
    switch(d->kind) {
    case LootNone:
        return d->id == 0 && d->amount == 0;
    case LootTrinket:
        return d->id < TrinketCount &&
               (g->save.trinkets_mask & (uint16_t)(1u << d->id)) != 0;
    case LootLure:
        return d->id < LureCount && (g->save.lures_mask & (uint8_t)(1u << d->id)) != 0;
    case LootBait:
        return d->id < BaitCount && d->amount >= 1 && d->amount <= BAIT_DROP_MAX;
    default:
        return false;
    }
}

static int run_drop_sequence(uint32_t seed, bool big, LootDrop* seq, int cap) {
    GameState g;
    game_init(&g, seed);
    int got = 0;
    for(int i = 0; i < 4000; i++) {
        LootDrop d;
        memset(&d, 0xEE, sizeof(d));
        bool hit = loot_roll_catch(&g, (uint8_t)(i % SPECIES_COUNT), (uint16_t)(10 + i), big, &d);
        CHECK(drop_valid(&g, &d), "invalid drop kind=%u id=%u amount=%u",
              (unsigned)d.kind,
              (unsigned)d.id,
              (unsigned)d.amount);
        if(!hit) {
            CHECK(d.kind == LootNone, "miss clears out");
        } else {
            CHECK(d.kind != LootNone, "hit has a kind");
            if(got < cap) seq[got++] = d;
        }
    }
    return got;
}

static void test_drops(void) {
    static LootDrop a[512];
    static LootDrop b[512];

    // Deterministic for a fixed seed (also for the big-fish table).
    for(int big = 0; big <= 1; big++) {
        int na = run_drop_sequence(0xC0FFEEu, big != 0, a, 512);
        int nb = run_drop_sequence(0xC0FFEEu, big != 0, b, 512);
        CHECK(na == nb, "same seed same number of drops (%d/%d)", na, nb);
        CHECK(na > 0, "at least one drop in 4000 rolls (big=%d)", big);
        for(int i = 0; i < na && i < nb; i++) {
            CHECK(a[i].kind == b[i].kind && a[i].id == b[i].id && a[i].amount == b[i].amount,
                  "drop %d deterministic (big=%d)",
                  i,
                  big);
        }
    }

    // Many fresh states: every returned id is valid / owned and masks agree.
    for(uint32_t seed = 1; seed <= 40; seed++) {
        GameState g;
        game_init(&g, seed);
        for(int i = 0; i < 2000; i++) {
            LootDrop d;
            memset(&d, 0xEE, sizeof(d));
            bool hit = loot_roll_catch(&g, (uint8_t)(i % SPECIES_COUNT), 20, (i & 3) == 0, &d);
            CHECK(drop_valid(&g, &d), "seed %u roll %d invalid drop", seed, i);
            if(hit) CHECK(d.kind != LootNone, "seed %u hit kind", seed);
            // Trinkets/lures are only rolled once: mask bits stay consistent.
            if(d.kind == LootTrinket) CHECK(g.save_dirty, "trinket marks dirty");
            if(d.kind == LootLure) CHECK(g.save_dirty, "lure marks dirty");
            if(d.kind == LootBait) {
                CHECK(g.save.bait_count[d.id] >= 1 && g.save.bait_count[d.id] <= BAIT_MAX,
                      "bait stored in range");
            }
        }
    }

    // All trinkets + lures owned: only bait (or nothing) can drop.
    for(uint32_t seed = 1; seed <= 10; seed++) {
        GameState g;
        game_init(&g, seed);
        g.save.trinkets_mask = (uint16_t)((1u << TrinketCount) - 1u);
        g.save.lures_mask = (uint8_t)((1u << LureCount) - 1u);
        for(int i = 0; i < 5000; i++) {
            LootDrop d;
            bool hit = loot_roll_catch(&g, 0, 0, true, &d);
            CHECK(d.kind == LootNone || d.kind == LootBait,
                  "full collection only rolls bait (got %u)",
                  (unsigned)d.kind);
            if(hit) CHECK(d.kind == LootBait, "full collection hit is bait");
        }
    }

    // Missing lures are the only lures that ever drop.
    {
        GameState g;
        game_init(&g, 99);
        g.save.lures_mask = (uint8_t)((1u << LureFloat) | (1u << LureJig));
        g.save.trinkets_mask = (uint16_t)((1u << TrinketCount) - 1u);
        for(int i = 0; i < 10000; i++) {
            LootDrop d;
            loot_roll_catch(&g, 0, 0, true, &d);
            if(d.kind == LootLure) {
                CHECK(d.id == LureSpoon, "only the missing lure drops");
                CHECK((g.save.lures_mask & (1u << LureSpoon)) != 0, "spoon marked owned");
            }
        }
    }
}

// ---------------------------------------------------------------------------
// 7. Seafloor snag spots / apply
// ---------------------------------------------------------------------------

static bool seed_has(uint32_t seed, uint8_t id) {
    GameState g;
    memset(&g, 0, sizeof(g));
    g.save.loot_seed = (uint16_t)(seed ? seed : 1);
    return loot_snag_present(&g, id);
}

// Find a seed whose layout has `id` present; returns 0 when none was found.
static uint32_t find_seed_with(uint8_t id) {
    for(uint32_t seed = 1; seed <= 20000; seed++) {
        if(seed_has(seed, id)) return seed;
    }
    return 0;
}

static void test_snag_at(void) {
    static const int16_t slot0[SnagCount] = {
        SNAG_SLOT_BOOT_X0, SNAG_SLOT_CAN_X0, SNAG_SLOT_BOTTLE_X0, SNAG_SLOT_CRATE_X0};
    static const int16_t slot1[SnagCount] = {
        SNAG_SLOT_BOOT_X1, SNAG_SLOT_CAN_X1, SNAG_SLOT_BOTTLE_X1, SNAG_SLOT_CRATE_X1};

    // Fresh per-save layout: every type appears in some seed, its x is inside
    // its own slot, and the slots are ordered boot < can < bottle < crate.
    for(uint8_t i = 0; i < SnagCount; i++) {
        uint32_t seed = find_seed_with(i);
        CHECK(seed != 0, "snag %u is present in at least one seed", (unsigned)i);
        if(seed == 0) continue;
        GameState g;
        memset(&g, 0, sizeof(g));
        g.save.loot_seed = (uint16_t)seed;
        CHECK(loot_snag_present(&g, i), "seed %u has snag %u", seed, (unsigned)i);
        int16_t x = loot_snag_x(&g, i);
        CHECK(x >= slot0[i] && x <= slot1[i], "snag %u x=%d inside slot %d..%d",
              (unsigned)i, (int)x, (int)slot0[i], (int)slot1[i]);
        if(i > 0) {
            CHECK(x > slot1[i - 1], "snag %u x=%d stays right of slot %u",
                  (unsigned)i, (int)x, (unsigned)(i - 1));
        }

        SnagId out = (SnagId)99;
        CHECK(loot_snag_at(&g, x, SNAG_MIN_LURE_Y, &out), "snag %u centre deep hit", (unsigned)i);
        CHECK(out == (SnagId)i, "snag %u centre id", (unsigned)i);
        out = (SnagId)99;
        CHECK(loot_snag_at(&g, x - SNAG_HIT_HALF_W, LURE_Y_MAX, &out) && out == (SnagId)i,
              "snag %u left edge of hit window", (unsigned)i);
        out = (SnagId)99;
        CHECK(loot_snag_at(&g, x + SNAG_HIT_HALF_W, SNAG_MIN_LURE_Y + 1, &out) &&
                  out == (SnagId)i,
              "snag %u right edge of hit window", (unsigned)i);
        CHECK(loot_snag_at(&g, x, SNAG_MIN_LURE_Y, NULL), "snag %u NULL out ok", (unsigned)i);
        out = (SnagId)99;
        CHECK(!loot_snag_at(&g, x - SNAG_HIT_HALF_W - 1, SNAG_MIN_LURE_Y, &out),
              "snag %u one px left of window misses", (unsigned)i);
        CHECK(!loot_snag_at(&g, x + SNAG_HIT_HALF_W + 1, SNAG_MIN_LURE_Y, &out),
              "snag %u one px right of window misses", (unsigned)i);
        CHECK(!loot_snag_at(&g, x, SNAG_MIN_LURE_Y - 1, &out),
              "snag %u one px too shallow misses", (unsigned)i);
        CHECK(!loot_snag_at(&g, x, LURE_Y_MAX + 1, &out),
              "snag %u below the seabed misses", (unsigned)i);
        CHECK(out == (SnagId)99, "failed query leaves out untouched");
    }

    // Same seed -> same present set and positions; rng never consumed.
    {
        GameState a;
        GameState b;
        memset(&a, 0, sizeof(a));
        memset(&b, 0, sizeof(b));
        a.save.loot_seed = 0x1357u;
        b.save.loot_seed = 0x1357u;
        a.rng = 123u;
        b.rng = 123u;
        for(uint8_t i = 0; i < SnagCount; i++) {
            CHECK(loot_snag_present(&a, i) == loot_snag_present(&b, i),
                  "same seed same presence %u", (unsigned)i);
            CHECK(loot_snag_x(&a, i) == loot_snag_x(&b, i),
                  "same seed same x %u", (unsigned)i);
        }
        CHECK(a.rng == 123u && b.rng == 123u, "layout never draws rng");
        CHECK(a.save.coins == 0 && a.save.snags_mask == 0, "layout mutates nothing");
    }

    // 1000 seeds: presence rates, at least one non-crate snag always, varied
    // positions, and new seeds vary (not a fixed layout).
    int n_boot = 0, n_can = 0, n_bottle = 0, n_crate = 0, n_both_any = 0;
    int n_all4 = 0;
    int16_t min_x[SnagCount], max_x[SnagCount];
    for(uint8_t i = 0; i < SnagCount; i++) {
        min_x[i] = 32767;
        max_x[i] = -32768;
    }
    for(uint32_t seed = 1; seed <= 1000; seed++) {
        GameState g;
        memset(&g, 0, sizeof(g));
        g.save.loot_seed = (uint16_t)seed;
        bool boot = loot_snag_present(&g, SnagBoot);
        bool can = loot_snag_present(&g, SnagCan);
        bool bottle = loot_snag_present(&g, SnagBottle);
        bool crate = loot_snag_present(&g, SnagCrate);
        if(boot) n_boot++;
        if(can) n_can++;
        if(bottle) n_bottle++;
        if(crate) n_crate++;
        if(boot || can || bottle) n_both_any++;
        if(boot && can && bottle && crate) n_all4++;
        CHECK(boot || can || bottle, "seed %u has at least one non-crate snag", seed);
        CHECK(!loot_snag_present(&g, SnagCount), "invalid id never present");
        for(uint8_t i = 0; i < SnagCount; i++) {
            int16_t x = loot_snag_x(&g, i);
            if(x < min_x[i]) min_x[i] = x;
            if(x > max_x[i]) max_x[i] = x;
            CHECK(x >= slot0[i] && x <= slot1[i], "seed %u snag %u x in slot", seed, (unsigned)i);
        }
    }
    CHECK(n_both_any == 1000, "every seed has a non-crate snag (%d/1000)", n_both_any);
    CHECK(n_crate >= 430 && n_crate <= 570, "crate present ~50%% (%d/1000)", n_crate);
    CHECK(n_boot >= 780 && n_boot <= 920, "boot present ~85-86%% (%d/1000)", n_boot);
    CHECK(n_can >= 720 && n_can <= 880, "can present ~80%% (%d/1000)", n_can);
    CHECK(n_bottle >= 570 && n_bottle <= 730, "bottle present ~65%% (%d/1000)", n_bottle);
    for(uint8_t i = 0; i < SnagCount; i++) {
        CHECK(max_x[i] - min_x[i] > 20, "snag %u positions vary across seeds (%d..%d)",
              (unsigned)i, (int)min_x[i], (int)max_x[i]);
    }
    printf("snag layout over 1000 seeds: boot=%d can=%d bottle=%d crate=%d all4=%d\n",
           n_boot, n_can, n_bottle, n_crate, n_all4);
    printf("snag slots: boot=%d..%d can=%d..%d bottle=%d..%d crate=%d..%d (hit +-%d, deep y>=%d)\n",
           (int)SNAG_SLOT_BOOT_X0, (int)SNAG_SLOT_BOOT_X1,
           (int)SNAG_SLOT_CAN_X0, (int)SNAG_SLOT_CAN_X1,
           (int)SNAG_SLOT_BOTTLE_X0, (int)SNAG_SLOT_BOTTLE_X1,
           (int)SNAG_SLOT_CRATE_X0, (int)SNAG_SLOT_CRATE_X1,
           (int)SNAG_HIT_HALF_W, (int)SNAG_MIN_LURE_Y);

    // Hauling a present snag sets its mask bit: it disappears forever and can
    // never be hooked again, while other present types stay.
    for(uint8_t id = 0; id < SnagCount; id++) {
        uint32_t seed = find_seed_with(id);
        if(seed == 0) continue;
        GameState g;
        memset(&g, 0, sizeof(g));
        g.save.loot_seed = (uint16_t)seed;
        int16_t x = loot_snag_x(&g, id);
        uint8_t before_count = loot_snag_count(&g);
        SnagId out;
        CHECK(loot_snag_at(&g, x, SNAG_MIN_LURE_Y, &out) && out == (SnagId)id,
              "pre-haul snag %u hittable", (unsigned)id);
        LootDrop d;
        loot_snag_apply(&g, (SnagId)id, &d);
        CHECK((g.save.snags_mask & (1u << id)) != 0, "haul sets mask %u", (unsigned)id);
        CHECK(!loot_snag_present(&g, id), "hauled snag %u no longer present", (unsigned)id);
        CHECK(loot_snag_count(&g) == before_count - 1,
              "hauled snag %u lowers count", (unsigned)id);
        out = (SnagId)99;
        CHECK(!loot_snag_at(&g, x, SNAG_MIN_LURE_Y, &out),
              "hauled snag %u not hittable at its x", (unsigned)id);
        CHECK(!loot_snag_at(&g, x + SNAG_HIT_HALF_W, LURE_Y_MAX, &out),
              "hauled snag %u not hittable at window edge", (unsigned)id);
        // Gone for the rest of the trip (trip mask bit set, not the seed).
        for(int k = 0; k < 3; k++) {
            CHECK(!loot_snag_present(&g, id), "hauled snag %u stays gone this trip", (unsigned)id);
        }
        // WORLD REFRESH: a new trip (trip mask cleared, seed advanced) re-rolls
        // the seabed. Junk respawns whenever the new layout has it again; the
        // bottle never does (it pays once per save through snags_mask).
        uint8_t old_trip = g.snag_trip_mask;
        g.snag_trip_mask = 0;
        g.save.loot_seed = save_loot_seed_advance(g.save.loot_seed);
        CHECK(loot_snag_present(&g, id) ==
                  (id == SnagBottle ? false
                                    : seed_has(g.save.loot_seed, id)),
              "next trip re-rolls snag %u from the new seed (bottle stays gone)",
              (unsigned)id);
        if(id == SnagBottle) {
            CHECK(!loot_snag_present(&g, id), "bottle never respawns after being collected");
        }
        g.snag_trip_mask = old_trip;
    }

    // Trip chain: advancing the seed never returns 0, differs per step and
    // re-rolls the layout (over 200 steps a junk snag is present in ~85% of
    // trips, the crate in ~50%).
    {
        uint16_t seed = 0x1234u;
        int boot = 0, crate = 0, changed = 0;
        uint16_t prev = seed;
        for(int t = 0; t < 200; t++) {
            seed = save_loot_seed_advance(seed);
            CHECK(seed != 0, "advanced seed nonzero");
            if(seed != prev) changed++;
            GameState g;
            memset(&g, 0, sizeof(g));
            g.save.loot_seed = seed;
            if(loot_snag_present(&g, SnagBoot)) boot++;
            if(loot_snag_present(&g, SnagCrate)) crate++;
            prev = seed;
        }
        CHECK(changed == 200, "every trip advances the seed (%d/200)", changed);
        CHECK(boot >= 150 && boot <= 190, "boot in ~85%% of trips (%d/200)", boot);
        CHECK(crate >= 75 && crate <= 125, "crate in ~50%% of trips (%d/200)", crate);
    }
}

static void test_snags(void) {
    // Apply: coins in range, mask set, result card drop, extra crate item.
    for(uint8_t id = 0; id < SnagCount; id++) {
        int min_seen = 255;
        int max_seen = -1;
        for(uint32_t seed = 1; seed <= 800; seed++) {
            GameState g;
            game_init(&g, seed);
            if(!loot_snag_present(&g, id)) continue; // not on today's seabed
            g.save.coins = 100;
            LootDrop out;
            memset(&out, 0xEE, sizeof(out));
            bool extra = loot_snag_apply(&g, (SnagId)id, &out);
            CHECK(out.kind == LootSnag, "snag %u result kind", (unsigned)id);
            CHECK(out.id == id, "snag %u result id", (unsigned)id);
            CHECK(out.amount >= SNAGS[id].coins_min && out.amount <= SNAGS[id].coins_max,
                  "snag %u coins %u in [%u,%u]",
                  (unsigned)id,
                  (unsigned)out.amount,
                  (unsigned)SNAGS[id].coins_min,
                  (unsigned)SNAGS[id].coins_max);
            CHECK(g.save.coins == 100u + out.amount, "snag coins paid to save");
            CHECK((g.save.snags_mask & (1u << id)) != 0, "snag apply sets mask");
            CHECK(g.save_dirty, "snag apply marks dirty");
            if(extra) {
                CHECK(id == SnagCrate, "only crate yields an extra drop");
                CHECK(g.result_drop.kind == LootTrinket ||
                          g.result_drop.kind == LootLure ||
                          g.result_drop.kind == LootBait,
                      "crate extra is an item (kind %u)",
                      (unsigned)g.result_drop.kind);
                CHECK(drop_valid(&g, &g.result_drop), "crate extra is valid/owned");
            } else {
                CHECK(g.result_drop.kind == LootSnag &&
                          g.result_drop.id == id &&
                          g.result_drop.amount == out.amount,
                      "no bonus -> result_drop is the snag");
            }
            if((int)out.amount < min_seen) min_seen = out.amount;
            if((int)out.amount > max_seen) max_seen = out.amount;
        }
        CHECK(min_seen == SNAGS[id].coins_min && max_seen == SNAGS[id].coins_max,
              "snag %u reaches both ends of [%u,%u] (saw %d..%d)",
              (unsigned)id,
              (unsigned)SNAGS[id].coins_min,
              (unsigned)SNAGS[id].coins_max,
              min_seen,
              max_seen);
    }

    // Same seed -> same payout (deterministic resolver).
    {
        GameState a;
        GameState b;
        game_init(&a, 12345);
        game_init(&b, 12345);
        uint32_t crate_seed = find_seed_with(SnagCrate);
        CHECK(crate_seed != 0, "crate seed for determinism check");
        a.save.loot_seed = (uint16_t)crate_seed;
        b.save.loot_seed = (uint16_t)crate_seed;
        LootDrop da;
        LootDrop db;
        loot_snag_apply(&a, SnagCrate, &da);
        loot_snag_apply(&b, SnagCrate, &db);
        CHECK(da.kind == db.kind && da.id == db.id && da.amount == db.amount,
              "snag apply deterministic");
        CHECK(a.save.coins == b.save.coins && a.result_drop.kind == b.result_drop.kind &&
                  a.result_drop.id == b.result_drop.id &&
                  a.result_drop.amount == b.result_drop.amount,
              "snag apply state deterministic");
    }

    // Hauled snags are gone forever: a second apply of ANY type returns false,
    // pays nothing, and leaves the card fields alone.
    for(uint8_t id = 0; id < SnagCount; id++) {
        GameState g;
        game_init(&g, 77 + id);
        uint32_t present_seed = find_seed_with(id);
        CHECK(present_seed != 0, "present seed for snag %u", (unsigned)id);
        g.save.loot_seed = (uint16_t)present_seed;
        LootDrop first;
        LootDrop second;
        loot_snag_apply(&g, (SnagId)id, &first);
        uint32_t after_first = g.save.coins;
        g.save_dirty = false;
        second.kind = 77;
        second.id = 77;
        second.amount = 77;
        CHECK(!loot_snag_apply(&g, (SnagId)id, &second), "second haul of %u returns false",
              (unsigned)id);
        CHECK(second.kind == LootNone && second.id == 0 && second.amount == 0,
              "second haul of %u clears out", (unsigned)id);
        CHECK(g.save.coins == after_first, "second haul of %u pays nothing", (unsigned)id);
        CHECK(!g.save_dirty, "second haul of %u does not dirty the save", (unsigned)id);
        CHECK((g.save.snags_mask & (1u << id)) != 0, "mask %u stays set", (unsigned)id);
    }

    // Crate bonus distribution over 2000 fresh seeds: ~60% trinket, ~5% lure,
    // ~20% bait, ~15% nothing (the none share is the total minus extras).
    int crate_extra = 0;
    int crate_trinket = 0;
    int crate_lure = 0;
    int crate_bait = 0;
    int crate_none = 0;
    int crate_present = 0;
    for(uint32_t seed = 1; seed <= 4000; seed++) {
        GameState g;
        game_init(&g, seed);
        if(!loot_snag_present(&g, SnagCrate)) continue; // crate not in this trip
        crate_present++;
        LootDrop out;
        if(loot_snag_apply(&g, SnagCrate, &out)) {
            crate_extra++;
            if(g.result_drop.kind == LootTrinket) crate_trinket++;
            else if(g.result_drop.kind == LootLure) crate_lure++;
            else if(g.result_drop.kind == LootBait) crate_bait++;
        } else {
            crate_none++;
        }
    }
    printf("crate present in %d/4000 trips; bonus among them: trinket=%d lure=%d bait=%d "
           "none=%d extras=%d\n",
           crate_present,
           crate_trinket,
           crate_lure,
           crate_bait,
           crate_none,
           crate_extra);
    CHECK(crate_present >= 1850 && crate_present <= 2150,
          "crate present in ~50%% of trips (%d/4000)", crate_present);
    CHECK(crate_trinket >= 1100 && crate_trinket <= 1320,
          "crate trinket ~60%% of present crates (%d/%d)", crate_trinket, crate_present);
    CHECK(crate_lure >= 60 && crate_lure <= 170, "crate lure ~5%% (%d/%d)", crate_lure,
          crate_present);
    CHECK(crate_bait >= 330 && crate_bait <= 500, "crate bait ~20%% (%d/%d)", crate_bait,
          crate_present);
    CHECK(crate_none >= 240 && crate_none <= 400, "crate none ~15%% (%d/%d)", crate_none,
          crate_present);
    CHECK(crate_extra == crate_trinket + crate_lure + crate_bait, "crate extras add up");

    // Invalid id is a no-op.
    GameState g;
    game_init(&g, 7);
    g.save.coins = 50;
    LootDrop out;
    out.kind = 77;
    out.id = 77;
    out.amount = 77;
    CHECK(!loot_snag_apply(&g, (SnagId)SnagCount, &out), "invalid snag id rejected");
    CHECK(out.kind == LootNone && g.save.coins == 50, "invalid snag pays nothing");
}

static void test_trinket_rarity(void) {
    CHECK(TRINKETS[TrinketCompass].rarity == RarityRare, "COMPASS rare");
    CHECK(TRINKETS[TrinketSpoon].rarity == RarityRare, "SPOON rare");
    CHECK(TRINKETS[TrinketAnchor].rarity == RarityRare, "ANCHOR rare");
    CHECK(TRINKETS[TrinketFloat].rarity == RarityRare, "FLOAT rare");
    CHECK(TRINKETS[TrinketPenny].rarity == RarityRare, "PENNY rare");
    CHECK(TRINKETS[TrinketTooth].rarity == RarityRare, "TOOTH rare");
    CHECK(TRINKETS[TrinketFeather].rarity == RarityLegendary, "FEATHER legendary");
    CHECK(TRINKETS[TrinketBloodHook].rarity == RarityLegendary, "BLOOD HOOK legendary");
    for(uint8_t i = 0; i < TrinketCount; i++) {
        CHECK(TRINKETS[i].rarity >= RarityRare, "trinket %u rarity starts at Rare (%d)",
              (unsigned)i, (int)TRINKETS[i].rarity);
        CHECK(game_trinket_info(i) == &TRINKETS[i], "trinket info accessor %u", (unsigned)i);
    }
    CHECK(game_trinket_info(TrinketCount) == NULL, "trinket info invalid id");
    printf("trinket rarity: 6 Rare + FEATHER/BLOOD HOOK Legendary\n");
}

int main(void) {
    test_defaults();
    test_v3_roundtrip();
    test_v2_migration();
    test_rejects();
    test_modifiers();
    test_drops();
    test_snag_at();
    test_snags();
    test_trinket_rarity();

    if(g_fails != 0) {
        printf("loot_check: %d FAILURE(S)\n", g_fails);
        return 1;
    }
    printf("loot_check OK: defaults, v3 round-trip, v2 migration, rejections, "
           "modifiers, deterministic drops, snag spots/apply; SAVE_BYTES=%u\n",
           (unsigned)SAVE_BYTES);
    return 0;
}
