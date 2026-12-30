// Pocket Angler - step 2-L logic proof harness (host only).
//
// Build (pure game modules + emu shim headers):
//   clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I emu/include \
//     tools/loot-logic-check.c src/game/*.c -o /tmp/loot-logic-check \
//     && /tmp/loot-logic-check
//
// Proves:
//   A. every trinket modifier changes the gameplay formula it owns (perfect
//      window, luck/legendary path, snap threshold, state-aware big cut in
//      land/hook, strike window, coin pct, settle timers, bounty pct);
//   B. SPOON / JIG species weights shift the spawn distribution over 20k
//      spawns vs FLOAT;
//   C. bait modifiers are gated on charges of the SELECTED bait and a landing
//      spends one charge of the selected bait only;
//   D. the JIG lure's jig pulse is 150% (600 -> 900 ms);
//   E. a real land_fish sets result_drop and the collection masks;
//   F. the seafloor snag flow end-to-end (Down-tap / OK early-reel tug, no
//      jig hop, haul, ResultLoot, coins/mask/cast/next cast, shallow/off-spot
//      misses, second tug ignored, crate bonus, bottle once per save).

#include "game.h"
#include "game_internal.h"
#include "bounty.h"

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

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static void tap(GameState* s, InputKey k) {
    game_on_input(s, k, true);
    game_on_input(s, k, false);
}

static void upd(GameState* s, int ms) {
    for(int i = 0; i < ms; i += 5) game_update(s, 5);
}

static void equip(GameState* s, uint8_t id) {
    s->save.trinkets_mask |= (uint16_t)(1u << id);
    s->save.trinket_equipped = id;
}

static void select_lure(GameState* s, uint8_t id) {
    s->save.lures_mask |= (uint8_t)(1u << id);
    s->save.lure_selected = id;
}

static void clear_fish(GameState* s) {
    memset(s->fish, 0, sizeof(s->fish));
    s->biting = false;
    s->bite_age_ms = 0;
    s->bite_window_ms = 0;
    s->nibble_anim_ms = 0;
    s->nibble_window_ms = 0;
    s->quiet_ms = 0;
    s->bite_fish = 0;
}

// A realistic trip/cast into ScreenWait (title -> mode -> dock -> cast->wait).
static void start_wait(GameState* s, uint32_t seed, int hold_ms) {
    game_init(s, seed);
    tap(s, InputKeyOk); // title -> mode select
    tap(s, InputKeyOk); // mode select -> dock
    tap(s, InputKeyOk); // dock CAST -> trip start (ScreenCast)
    game_on_input(s, InputKeyOk, true);
    upd(s, hold_ms);
    game_on_input(s, InputKeyOk, false);
}

// Put the boat next to a world x and pin the lure at (x, y) in ScreenWait,
// with a line length matching the rod-tip distance (plus a little slack).
static void place_lure(GameState* s, int32_t x, int32_t y) {
    clear_fish(s);
    int32_t boat = x - 46;
    if(boat < BOAT_X_MIN) boat = BOAT_X_MIN;
    if(boat > BOAT_X_MAX) boat = BOAT_X_MAX;
    s->boat_x_milli = boat * MILLI;
    s->boat_vx_milli = 0;
    s->row_left = false;
    s->row_right = false;
    s->screen = ScreenWait;
    s->lure_wet = true;
    s->lure_age_ms = CAST_FLIGHT_MS + 200;
    s->lure_x_milli = x * MILLI;
    s->lure_y_milli = y * MILLI;
    s->lure_vx_milli = 0;
    s->lure_vy_milli = 0;
    int32_t dx = x - game_rod_tip_x(s);
    int32_t dy = y - ROD_TIP_Y;
    uint64_t d2 = (uint64_t)((int64_t)dx * dx + (int64_t)dy * dy) * (uint64_t)MILLI * MILLI;
    s->lure_line_len_milli = (int32_t)isqrt_u64(d2) + 5 * MILLI;
    s->jig_down = false;
    s->jig_pulse_ms = 0;
    s->jig_anim_ms = 0;
    s->pay_line = false;
    s->biting = false;
    s->snag_used = 0;
    s->snag_hooked = 0;
    s->holding = false;
}

// Drive the real fight_update until land_fish runs for (species, cm).
static bool land_one(GameState* s, uint8_t species, uint16_t cm) {
    clear_fish(s);
    s->screen = ScreenFight;
    s->paused = false;
    s->fish_index = species;
    s->fish_cm = cm;
    s->fish_power_pct = 0;
    s->bursts_left = 0;
    s->bursts_total = 0;
    s->bursting = false;
    s->telegraph = false;
    s->tension_milli = 300 * MILLI;
    s->distance_milli = 0;
    s->holding = true;
    s->pay_line = false;
    s->snap_hold_ms = 0;
    s->slack_ms = 0;
    s->bounty_done = true;
    game_update(s, 5);
    return s->screen == ScreenResult && s->result_kind == ResultCaught;
}

static bool drop_valid(const GameState* s, const LootDrop* d) {
    switch(d->kind) {
    case LootNone:
        return d->id == 0 && d->amount == 0;
    case LootTrinket:
        return d->id < TrinketCount &&
               (s->save.trinkets_mask & (uint16_t)(1u << d->id)) != 0;
    case LootLure:
        return d->id < LureCount && (s->save.lures_mask & (uint8_t)(1u << d->id)) != 0;
    case LootBait:
        return d->id < BaitCount && d->amount >= 1 && d->amount <= BAIT_DROP_MAX;
    default:
        return false;
    }
}

// ---------------------------------------------------------------------------
// A. Trinkets change their formulas
// ---------------------------------------------------------------------------

static void test_compass(void) {
    GameState s;
    game_init(&s, 11);
    s.power_milli = (200 + 80) * MILLI; // near sweet is 200; base tolerance 70
    CHECK(!game_cast_sweet(&s), "base perfect window rejects 280");
    equip(&s, TrinketCompass);
    CHECK(game_mod_perfect_window_pct(&s) == 120, "COMPASS getter 120");
    CHECK(game_cast_sweet(&s), "COMPASS accepts 280 (+20%% window)");
    s.power_milli = (200 + 84) * MILLI;
    CHECK(game_cast_sweet(&s), "COMPASS accepts 284");
    s.power_milli = (200 + 85) * MILLI;
    CHECK(!game_cast_sweet(&s), "COMPASS rejects 285");
    printf("A compass: tolerance 70 -> 84 (accepts 280..284, rejects 285)\n");
}

static void test_snap_trinkets(void) {
    GameState s;
    game_init(&s, 12);
    CHECK(game_snap_at(&s) == 900, "base snap 900");
    equip(&s, TrinketAnchor);
    CHECK(game_mod_snap_bonus(&s) == 40 && game_snap_at(&s) == 940, "ANCHOR snap 940");
    equip(&s, TrinketBloodHook);
    CHECK(game_mod_snap_bonus(&s) == -60 && game_snap_at(&s) == 840, "BLOOD HOOK snap 840");
    printf("A anchor/blood: snap 900 -> 940 / 840\n");
}

// A fish already hovering with no nibbles left bites on the next step.
static bool trigger_bite(GameState* s) {
    clear_fish(s);
    s->screen = ScreenWait;
    s->lure_wet = true;
    s->lure_age_ms = CAST_FLIGHT_MS + 100;
    s->lure_x_milli = 45 * MILLI;
    s->lure_y_milli = 30 * MILLI;
    s->lure_line_len_milli = 200 * MILLI;
    s->lure_vx_milli = 0;
    s->lure_vy_milli = 0;
    s->quiet_ms = 0;
    s->easy_first = false;
    s->cast_perfect = false;
    s->biting = false;
    s->nibble_window_ms = 0;
    s->snag_used = 1;
    Fish* f = &s->fish[0];
    f->active = 1;
    f->species = 0; // MINNOW, near
    f->state = FishHover;
    f->zone = 0;
    f->dir = 1;
    f->side = 1;
    f->cm = 8;
    f->x_milli = s->lure_x_milli;
    f->y_milli = s->lure_y_milli;
    f->home_y_milli = f->y_milli;
    f->timer_ms = 0;
    f->nibbles_left = 0;
    f->nibble_timer_ms = 0;
    f->bob_phase = 0;
    game_update(s, 5);
    return s->biting;
}

static void test_float(void) {
    GameState s;
    game_init(&s, 13);
    CHECK(trigger_bite(&s), "base bite fires");
    CHECK(s.bite_window_ms == 1100, "base strike window 1100 (%d)", (int)s.bite_window_ms);

    GameState t;
    game_init(&t, 13);
    equip(&t, TrinketFloat);
    CHECK(game_mod_strike_window_ms_add(&t) == 150, "FLOAT getter +150");
    CHECK(trigger_bite(&t), "FLOAT bite fires");
    CHECK(t.bite_window_ms == 1250, "FLOAT strike window 1250 (%d)", (int)t.bite_window_ms);
    printf("A float: strike window 1100 -> 1250 ms\n");
}

// GOLDEN CARP (legendary) notice without a perfect cast.
static bool carp_notices(GameState* s) {
    clear_fish(s);
    s->screen = ScreenWait;
    s->lure_wet = true;
    s->lure_age_ms = CAST_FLIGHT_MS + 100;
    s->lure_x_milli = 45 * MILLI;
    s->lure_y_milli = 50 * MILLI; // far zone (golden carp habitat)
    s->lure_line_len_milli = 200 * MILLI;
    s->lure_vx_milli = 0;
    s->lure_vy_milli = 0;
    s->quiet_ms = 0;
    s->easy_first = false;
    s->cast_perfect = false;
    s->biting = false;
    s->snag_used = 1;
    Fish* f = &s->fish[0];
    f->active = 1;
    f->species = 5; // GOLDEN CARP
    f->state = FishCruise;
    f->zone = 2;
    f->dir = 1;
    f->cm = 40;
    f->x_milli = 50 * MILLI;
    f->y_milli = 50 * MILLI;
    f->home_y_milli = f->y_milli;
    f->speed = 0;
    f->bob_phase = 0;
    f->nibbles_left = -1;
    f->cooldown_ms = 0;
    game_update(s, 5);
    return f->state == FishInterested;
}

static void test_spoon_luck(void) {
    GameState s;
    game_init(&s, 14);
    s.save.bait_selected = BaitWorm;
    s.save.bait_count[BaitWorm] = 0;
    CHECK(!carp_notices(&s), "no luck: legendary stays gated");

    s.save.bait_count[BaitWorm] = 1; // luck 1
    CHECK(game_mod_luck_active(&s) == 1, "worm gives luck 1");
    CHECK(!carp_notices(&s), "luck 1: legendary still gated");

    s.save.bait_count[BaitWorm] = 0;
    equip(&s, TrinketSpoon); // spoon +1 only -> luck 1
    CHECK(game_mod_luck_active(&s) == 1, "SPOON alone gives luck 1");
    CHECK(!carp_notices(&s), "SPOON alone cannot unlock legendary");

    s.save.bait_count[BaitWorm] = 1; // spoon 1 + worm 1 = luck 2
    CHECK(game_mod_luck_active(&s) == 2, "SPOON + WORM gives luck 2");
    CHECK(carp_notices(&s), "SPOON + WORM luck 2 unlocks legendary notice");

    // Perfect cast still opens the legendary gate with no luck (base rule).
    GameState t;
    game_init(&t, 14);
    t.cast_perfect = true;
    // carp_notices resets cast_perfect=false; replicate with perfect instead.
    clear_fish(&t);
    t.screen = ScreenWait;
    t.lure_wet = true;
    t.lure_age_ms = CAST_FLIGHT_MS + 100;
    t.lure_x_milli = 45 * MILLI;
    t.lure_y_milli = 50 * MILLI;
    t.lure_line_len_milli = 200 * MILLI;
    t.easy_first = false;
    t.cast_perfect = true;
    t.snag_used = 1;
    Fish* f = &t.fish[0];
    f->active = 1;
    f->species = 5;
    f->state = FishCruise;
    f->zone = 2;
    f->cm = 40;
    f->x_milli = 50 * MILLI;
    f->y_milli = 50 * MILLI;
    f->home_y_milli = f->y_milli;
    f->nibbles_left = -1;
    game_update(&t, 5);
    CHECK(f->state == FishInterested, "perfect cast opens legendary with no luck");
    printf("A spoon: luck 0/1 gated, spoon+worm (2) unlocks GOLDEN CARP, perfect cast still does\n");
}

static void test_feather(void) {
    GameState s;
    game_init(&s, 15);
    // PERCH 12..30 cm: base cut 25; FEATHER cut 24.
    CHECK(!game_fish_is_large(1, 24), "base sprite class: 24 cm PERCH not large");
    CHECK(!game_fish_is_large_for_state(&s, 1, 24), "base state big: not large");
    equip(&s, TrinketFeather);
    CHECK(game_mod_big_cut_delta(&s) == -6, "FEATHER getter -6");
    CHECK(game_large_cut_cm(&s, 1) == 24, "FEATHER cut 25 -> 24");
    CHECK(game_fish_is_large_for_state(&s, 1, 24), "FEATHER state big: 24 cm large");
    CHECK(!game_fish_is_large(1, 24), "renderer sprite class stays base rule");

    // land_fish: result_big, +25% coins, +150 score, trophy mask bit.
    GameState a;
    game_init(&a, 15);
    a.save.bait_count[BaitWorm] = 0;
    CHECK(land_one(&a, 1, 24), "base landing");
    CHECK(a.result_kind == ResultCaught && !a.result_big, "base 24cm PERCH not big");
    CHECK(a.result_coins == 33, "base PERCH 24 coin 33 (got %u)", (unsigned)a.result_coins);
    CHECK(a.trip_score == 183, "base score 183 (got %u)", (unsigned)a.trip_score);
    CHECK((a.save.trophies_mask & (1u << 1)) == 0, "base no trophy bit");

    GameState b;
    game_init(&b, 15);
    equip(&b, TrinketFeather);
    b.save.bait_count[BaitWorm] = 0;
    CHECK(land_one(&b, 1, 24), "feather landing");
    CHECK(b.result_big, "FEATHER landing is big");
    CHECK(b.result_coins == 41, "FEATHER coins 41 (got %u)", (unsigned)b.result_coins);
    CHECK(b.trip_score == 341, "FEATHER score 341 (got %u)", (unsigned)b.trip_score);
    CHECK((b.save.trophies_mask & (1u << 1)) != 0, "FEATHER trophy bit set");

    // hook_fish: the big bonus (extra burst) follows the state-aware cut too.
    GameState h;
    game_init(&h, 16);
    h.easy_first = false;
    clear_fish(&h);
    h.screen = ScreenWait;
    h.biting = true;
    h.bite_fish = 0;
    h.lure_x_milli = 45 * MILLI;
    h.lure_y_milli = 30 * MILLI;
    Fish* f = &h.fish[0];
    f->active = 1;
    f->species = 1;
    f->state = FishBite;
    f->zone = 0;
    f->cm = 24;
    f->side = 1;
    f->x_milli = h.lure_x_milli;
    f->y_milli = h.lure_y_milli;
    f->nibbles_left = -1;
    hook_fish(&h);
    CHECK(h.bursts_total == 3, "base 24cm PERCH hook bursts 3 (got %u)",
          (unsigned)h.bursts_total);

    GameState hf;
    game_init(&hf, 16);
    equip(&hf, TrinketFeather);
    hf.easy_first = false;
    clear_fish(&hf);
    hf.screen = ScreenWait;
    hf.biting = true;
    hf.bite_fish = 0;
    hf.lure_x_milli = 45 * MILLI;
    hf.lure_y_milli = 30 * MILLI;
    f = &hf.fish[0];
    f->active = 1;
    f->species = 1;
    f->state = FishBite;
    f->zone = 0;
    f->cm = 24;
    f->side = 1;
    f->x_milli = hf.lure_x_milli;
    f->y_milli = hf.lure_y_milli;
    f->nibbles_left = -1;
    hook_fish(&hf);
    CHECK(hf.bursts_total == 4, "FEATHER 24cm PERCH hook bursts 4 (got %u)",
          (unsigned)hf.bursts_total);
    printf("A feather: cut 25->24, land big +25%% coins/+150 score/trophy, hook extra burst\n");
}

static void test_penny(void) {
    GameState a;
    game_init(&a, 17);
    a.save.bait_count[BaitWorm] = 0;
    CHECK(land_one(&a, 1, 20), "base perch landing"); // 9 + 20 = 29
    CHECK(a.result_coins == 29, "base PERCH 20 coin 29 (got %u)", (unsigned)a.result_coins);

    GameState b;
    game_init(&b, 17);
    equip(&b, TrinketPenny);
    b.save.bait_count[BaitWorm] = 0;
    CHECK(game_mod_coin_pct(&b) == 110, "PENNY getter 110");
    CHECK(land_one(&b, 1, 20), "penny perch landing");
    CHECK(b.result_coins == 31, "PENNY coin 29*110/100=31 (got %u)", (unsigned)b.result_coins);
    printf("A penny: PERCH 20 coins 29 -> 31\n");
}

static void test_tooth(void) {
    GameState a;
    game_init(&a, 18);
    a.bounty_kind = BountyPerfectCast;
    a.bounty_progress = 0;
    a.bounty_done = false;
    a.result_kind = ResultCaught;
    a.result_perfect = true;
    bounty_on_land(&a);
    CHECK(a.bounty_done, "base bounty completes");
    CHECK(a.save.coins == BOUNTY_BONUS_COINS && a.trip_coins == BOUNTY_BONUS_COINS &&
              a.trip_score == BOUNTY_BONUS_SCORE,
          "base bounty pays 50/40 (got %u/%u/%u)",
          (unsigned)a.save.coins,
          (unsigned)a.trip_coins,
          (unsigned)a.trip_score);

    GameState b;
    game_init(&b, 18);
    equip(&b, TrinketTooth);
    b.bounty_kind = BountyPerfectCast;
    b.bounty_progress = 0;
    b.bounty_done = false;
    b.result_kind = ResultCaught;
    b.result_perfect = true;
    CHECK(game_mod_bounty_pct(&b) == 125, "TOOTH getter 125");
    bounty_on_land(&b);
    CHECK(b.bounty_done, "TOOTH bounty completes");
    CHECK(b.save.coins == 62 && b.trip_coins == 62 && b.trip_score == 50,
          "TOOTH bounty pays 62 coins / 50 score (got %u/%u/%u)",
          (unsigned)b.save.coins,
          (unsigned)b.trip_coins,
          (unsigned)b.trip_score);
    printf("A tooth: bounty 50/40 -> 62/50\n");
}

// ---------------------------------------------------------------------------
// B. Lure species weights shift the spawn distribution (20k spawns each)
// ---------------------------------------------------------------------------

static void count_spawns(uint8_t lure, uint32_t seed, int spawns, int counts[SPECIES_COUNT]) {
    GameState s;
    game_init(&s, seed);
    s.save.lures_mask = (uint8_t)(1u << lure);
    s.save.lure_selected = lure;
    s.save.bait_selected = BaitWorm;
    s.save.bait_count[BaitWorm] = 0; // no bait contribution
    memset(counts, 0, sizeof(int) * SPECIES_COUNT);
    int loops = spawns / (int)MAX_FISH;
    for(int i = 0; i < loops; i++) {
        fish_populate(&s);
        for(uint8_t k = 0; k < MAX_FISH; k++) {
            counts[s.fish[k].species]++;
        }
    }
}

static void test_lure_distribution(void) {
    static const char* names[SPECIES_COUNT] = {
        "MINNOW", "PERCH", "BREAM", "PIKE", "CATFISH", "CARP"};
    const int spawns = 20000;
    int f[SPECIES_COUNT], sp[SPECIES_COUNT], jg[SPECIES_COUNT];
    count_spawns(LureFloat, 0x5EEDu, spawns, f);
    count_spawns(LureSpoon, 0x5EEDu, spawns, sp);
    count_spawns(LureJig, 0x5EEDu, spawns, jg);

    printf("B spawns (%d each):\n", spawns);
    for(int i = 0; i < (int)SPECIES_COUNT; i++) {
        printf("  %-7s FLOAT %4d  SPOON %4d  JIG %4d\n", names[i], f[i], sp[i], jg[i]);
    }

    // SPOON: predator bias (PIKE up, MINNOW/PERCH down).
    CHECK(sp[3] > f[3] + f[3] / 10, "SPOON raises PIKE (%d -> %d)", f[3], sp[3]);
    CHECK(sp[0] < f[0], "SPOON lowers MINNOW (%d -> %d)", f[0], sp[0]);
    CHECK(sp[1] < f[1], "SPOON lowers PERCH (%d -> %d)", f[1], sp[1]);

    // JIG: bottom bias (CATFISH/GOLDEN CARP up, MINNOW down).
    CHECK(jg[4] > f[4] + f[4] / 5, "JIG raises CATFISH (%d -> %d)", f[4], jg[4]);
    CHECK(jg[5] > f[5] + f[5] / 5, "JIG raises GOLDEN CARP (%d -> %d)", f[5], jg[5]);
    CHECK(jg[0] < f[0], "JIG lowers MINNOW (%d -> %d)", f[0], jg[0]);
}

// ---------------------------------------------------------------------------
// C. Bait gating + selected-bait consumption
// ---------------------------------------------------------------------------

static void test_bait_gating(void) {
    GameState s;
    game_init(&s, 19);
    s.save.bait_selected = BaitWorm;
    s.save.bait_count[BaitWorm] = 0;
    CHECK(!game_bait_active(&s), "no worm -> bait inactive");
    CHECK(game_mod_settle_pct_active(&s) == 100, "inactive worm settle neutral");
    CHECK(game_mod_luck_active(&s) == 0, "inactive worm luck neutral");
    CHECK(game_mod_species_weight_pct_active(&s, 5) == 100, "inactive worm species neutral");

    s.save.bait_count[BaitWorm] = 1;
    CHECK(game_bait_active(&s), "worm charge -> bait active");
    CHECK(game_mod_settle_pct_active(&s) == 85, "active worm settle 85");
    CHECK(game_mod_luck_active(&s) == 1, "active worm luck 1");

    s.save.bait_selected = BaitMinnow;
    s.save.bait_count[BaitMinnow] = 0;
    s.save.bait_count[BaitWorm] = 5; // other stack has charges: gate uses selected
    CHECK(!game_bait_active(&s), "selected minnow empty -> bait inactive");
    CHECK(game_mod_species_weight_pct_active(&s, 3) == 100, "minnow empty: PIKE neutral");
    s.save.bait_count[BaitMinnow] = 1;
    CHECK(game_bait_active(&s), "minnow charge -> active");
    CHECK(game_mod_species_weight_pct_active(&s, 3) == 180, "minnow active: PIKE 180");
    CHECK(game_mod_species_weight_pct_active(&s, 4) == 150, "minnow active: CATFISH 150");

    s.save.bait_selected = BaitCheese;
    s.save.bait_count[BaitCheese] = 1;
    CHECK(game_mod_species_weight_pct_active(&s, 5) == 300, "cheese active: CARP 300");
    CHECK(game_mod_settle_pct_active(&s) == 110, "cheese active: settle 110");
    printf("C bait gate: selected bait only counts with charges; worm 85/1, minnow 180/150, cheese 300\n");
}

static void test_selected_bait_consumed(void) {
    // Maggot selected with 2 charges; worm stack 3 must stay untouched.
    GameState s;
    game_init(&s, 20);
    s.save.bait_selected = BaitMaggot;
    s.save.bait_count[BaitMaggot] = 2;
    s.save.bait_count[BaitWorm] = 3;
    uint8_t m0 = s.save.bait_count[BaitMaggot];
    uint8_t w0 = s.save.bait_count[BaitWorm];
    CHECK(land_one(&s, 0, 8), "maggot landing");
    int dm = 0, dw = 0;
    if(s.result_drop.kind == LootBait) {
        if(s.result_drop.id == BaitMaggot) dm = s.result_drop.amount;
        if(s.result_drop.id == BaitWorm) dw = s.result_drop.amount;
    }
    CHECK(s.save.bait_count[BaitMaggot] == m0 - 1 + dm,
          "selected MAGGOT spent one (%u -> %u, drop %d)",
          (unsigned)m0,
          (unsigned)s.save.bait_count[BaitMaggot],
          dm);
    CHECK(s.save.bait_count[BaitWorm] == w0 + dw,
          "unselected WORM untouched (%u -> %u, drop %d)",
          (unsigned)w0,
          (unsigned)s.save.bait_count[BaitWorm],
          dw);

    // A zero selected stack is not decremented (no underflow).
    GameState z;
    game_init(&z, 20);
    z.save.bait_selected = BaitCheese;
    z.save.bait_count[BaitCheese] = 0;
    z.save.bait_count[BaitWorm] = 2;
    CHECK(land_one(&z, 0, 8), "empty-cheese landing");
    CHECK(z.save.bait_count[BaitCheese] == 0, "empty selected stays 0");
    printf("C consume: selected maggot %u->%u, worm %u->%u\n",
           (unsigned)m0,
           (unsigned)s.save.bait_count[BaitMaggot],
           (unsigned)w0,
           (unsigned)s.save.bait_count[BaitWorm]);
}

// ---------------------------------------------------------------------------
// D. Jig pulse scales with the selected lure (JIG 150%)
// ---------------------------------------------------------------------------

static void test_jig_pulse(void) {
    GameState f;
    game_init(&f, 21);
    select_lure(&f, LureFloat);
    f.screen = ScreenWait;
    f.lure_wet = true;
    f.lure_age_ms = CAST_FLIGHT_MS + 100;
    f.lure_x_milli = 115 * MILLI; // off every snag spot
    f.lure_y_milli = 30 * MILLI;  // shallow
    f.lure_line_len_milli = 200 * MILLI;
    clear_fish(&f);
    tap(&f, InputKeyDown);
    CHECK(f.jig_pulse_ms == JIG_PULSE_MS, "FLOAT jig pulse 600 (got %d)", (int)f.jig_pulse_ms);

    GameState j;
    game_init(&j, 21);
    select_lure(&j, LureJig);
    j.screen = ScreenWait;
    j.lure_wet = true;
    j.lure_age_ms = CAST_FLIGHT_MS + 100;
    j.lure_x_milli = 115 * MILLI;
    j.lure_y_milli = 30 * MILLI;
    j.lure_line_len_milli = 200 * MILLI;
    clear_fish(&j);
    CHECK(game_mod_jig_pulse_pct(&j) == 150, "JIG jig pulse pct 150");
    tap(&j, InputKeyDown);
    CHECK(j.jig_pulse_ms == 900, "JIG jig pulse 900 (got %d)", (int)j.jig_pulse_ms);
    printf("D jig pulse: FLOAT %d ms -> JIG %d ms\n", (int)JIG_PULSE_MS, 900);
}

// ---------------------------------------------------------------------------
// E. Landing drops set result_drop + collection masks (real land_fish)
// ---------------------------------------------------------------------------

static void test_landing_drops(void) {
    int trinkets = 0, lures = 0, baits = 0, none = 0, hits = 0;
    for(uint32_t seed = 1; seed <= 1500; seed++) {
        GameState s;
        game_init(&s, seed);
        // Non-special landing: seen/best prefilled so only a drop queues Special.
        s.save.total_catches = 1;
        s.save.seen_mask = 1u << 0;
        s.save.species_best_cm[0] = 9;
        s.save.best_cm = 9;
        s.save.species_caught[0] = 1;
        s.save.bait_count[BaitWorm] = 0;
        s.bounty_done = true;
        CHECK(land_one(&s, 0, 9), "drop seed %u landed", seed);
        CHECK(drop_valid(&s, &s.result_drop), "seed %u invalid result_drop kind=%u",
              seed, (unsigned)s.result_drop.kind);
        if(s.result_drop.kind != LootNone) {
            hits++;
            CHECK((s.pending_sfx & GameSfxSpecial) != 0,
                  "seed %u drop queues GameSfxSpecial", seed);
            if(s.result_drop.kind == LootTrinket) {
                trinkets++;
                CHECK((s.save.trinkets_mask & (1u << s.result_drop.id)) != 0,
                      "trinket mask bit");
                CHECK(s.save_dirty, "trinket marks save_dirty");
            } else if(s.result_drop.kind == LootLure) {
                lures++;
                CHECK(s.result_drop.id != LureFloat, "float never drops");
                CHECK((s.save.lures_mask & (1u << s.result_drop.id)) != 0, "lure mask bit");
                CHECK(s.save_dirty, "lure marks save_dirty");
            } else if(s.result_drop.kind == LootBait) {
                baits++;
                CHECK(s.save.bait_count[s.result_drop.id] >= s.result_drop.amount,
                      "bait added to the stack");
            }
        } else {
            none++;
        }
    }
    CHECK(trinkets > 0 && lures > 0 && baits > 0,
          "landing drops reach all kinds (t=%d l=%d b=%d)",
          trinkets,
          lures,
          baits);
    printf("E landing drops: hits=%d trinket=%d lure=%d bait=%d none=%d\n",
           hits,
           trinkets,
           lures,
           baits,
           none);
}

// ---------------------------------------------------------------------------
// F. Seafloor snag flow
// ---------------------------------------------------------------------------

static bool haul_to_result(GameState* s) {
    game_on_input(s, InputKeyOk, true);
    int guard = 0;
    while(s->screen == ScreenRetrieve && guard++ < 3000) game_update(s, 5);
    game_on_input(s, InputKeyOk, false);
    return s->screen == ScreenResult;
}

// Start a real trip in ScreenWait on a seed whose layout has snag `id`
// present. Returns the seed used (0 if none found).
static uint32_t start_wait_with_snag(GameState* s, uint8_t id, int hold_ms, uint32_t seed_start) {
    for(uint32_t seed = seed_start; seed < seed_start + 50000u; seed++) {
        start_wait(s, seed, hold_ms);
        if(s->screen == ScreenWait && loot_snag_present(s, id)) return seed;
    }
    return 0;
}

static void test_snag_boot(void) {
    GameState s;
    uint32_t seed = start_wait_with_snag(&s, SnagBoot, 100, 0x1000u);
    CHECK(seed != 0, "found a seed with a boot present");
    CHECK(s.screen == ScreenWait, "cast reached wait");
    CHECK(s.casts_left == TRIP_CASTS - 1u, "cast spent at lock (%u)", (unsigned)s.casts_left);
    int32_t boot_x = loot_snag_x(&s, SnagBoot);
    CHECK(boot_x >= SNAG_SLOT_BOOT_X0 && boot_x <= SNAG_SLOT_BOOT_X1, "boot x in slot (%d)",
          (int)boot_x);
    bool cast_perfect = s.cast_perfect;

    place_lure(&s, boot_x, 50); // bottomed over the boot's random x
    int32_t vy0 = s.lure_vy_milli;
    uint32_t coins0 = s.save.coins;
    (void)game_take_sfx(&s);

    // Down-tap tug at the bottom over the boot.
    game_on_input(&s, InputKeyDown, true);
    CHECK(s.screen == ScreenRetrieve, "Down tug over boot starts haul");
    CHECK(s.snag_hooked == (uint8_t)(SnagBoot + 1), "snag_hooked = boot + 1 (%u)",
          (unsigned)s.snag_hooked);
    CHECK(s.snag_used == 1, "snag_used set");
    CHECK(s.lure_vy_milli == vy0, "no jig hop on a snag hook (%d -> %d)",
          (int)vy0, (int)s.lure_vy_milli);
    CHECK(s.jig_pulse_ms == 0 && s.jig_down == 0, "no jig pulse/down on a snag");
    CHECK((game_take_sfx(&s) & GameSfxSnag) != 0, "snag hook queues GameSfxSnag");
    game_on_input(&s, InputKeyDown, false);

    // Down during the haul is ignored (the snag is stuck).
    game_on_input(&s, InputKeyDown, true);
    CHECK(s.screen == ScreenRetrieve && !s.pay_line, "Down ignored during haul");
    game_on_input(&s, InputKeyDown, false);

    // Release stops, no penalty: lure stays out, still hauling.
    CHECK(haul_to_result(&s), "boot haul reaches Result");

    CHECK(s.result_kind == ResultLoot, "ResultLoot (%d)", (int)s.result_kind);
    CHECK(s.result_fish == 0 && s.result_cm == 0, "snag result has no fish/cm");
    CHECK(!s.result_big, "snag result not big");
    CHECK(!s.result_new_species && !s.result_new_best && !s.result_first_catch,
          "snag result flags cleared");
    CHECK(s.result_perfect == cast_perfect, "snag keeps cast_perfect");
    CHECK(s.result_zone == 0, "snag zone 0");
    CHECK(s.result_age_ms == 0, "snag result age 0");
    CHECK(s.result_drop.kind == LootSnag && s.result_drop.id == SnagBoot,
          "boot drop kind=%u id=%u",
          (unsigned)s.result_drop.kind,
          (unsigned)s.result_drop.id);
    CHECK(s.result_coins == s.result_drop.amount, "result_coins = boot coins");
    CHECK(s.result_coins <= SNAGS[SnagBoot].coins_max, "boot coins small (%u)",
          (unsigned)s.result_coins);
    CHECK(s.save.coins == coins0 + s.result_coins, "boot coins paid");
    CHECK((s.save.snags_mask & (1u << SnagBoot)) != 0, "boot snags_mask bit");
    CHECK(!loot_snag_present(&s, SnagBoot), "boot disappears once hauled");
    CHECK(s.snag_hooked == 0, "snag_hooked cleared");
    CHECK(s.casts_left == TRIP_CASTS - 1u, "snag cast consumed");
    CHECK(!s.bounty_done && s.bounty_progress == 0, "snag leaves bounty alone");
    CHECK(!s.holding && !s.pay_line && !s.biting, "result rest state clear");

    // result_continue treats ResultLoot like a catch: next cast.
    upd(&s, 400);
    tap(&s, InputKeyOk);
    CHECK(s.screen == ScreenCast, "ResultLoot continue -> next cast (%d)", (int)s.screen);
    CHECK(s.snag_used == 0 && s.snag_hooked == 0, "next cast flags clean");
    CHECK(s.result_drop.kind == LootNone, "next cast result_drop clear");
    CHECK(s.result_trinket == 0 && !s.result_trinket_new, "next cast trinket fields clear");

    // The hauled boot is gone forever: the same x does not hook again.
    game_on_input(&s, InputKeyOk, true);
    upd(&s, 100);
    game_on_input(&s, InputKeyOk, false);
    CHECK(s.screen == ScreenWait, "second cast enters wait");
    place_lure(&s, boot_x, 50);
    uint32_t mask_before = s.save.snags_mask;
    game_on_input(&s, InputKeyDown, true);
    CHECK(s.snag_hooked == 0 && s.screen == ScreenWait,
          "hauled boot cannot be hooked again (%u)", (unsigned)s.snag_hooked);
    CHECK(s.jig_pulse_ms > 0, "tug over gone boot is a normal jig");
    CHECK(s.save.snags_mask == mask_before, "snags_mask unchanged by the miss");
    game_on_input(&s, InputKeyDown, false);
    printf("F snag boot: random x=%d, no hop, haul -> ResultLoot, mask set, cast spent 6->5, gone forever\n",
           (int)boot_x);
}

static void test_snag_misses(void) {
    uint32_t seed;
    // Shallow tug over the present boot is a normal jig, not a snag.
    GameState a;
    seed = start_wait_with_snag(&a, SnagBoot, 100, 0x2000u);
    CHECK(seed != 0, "found seed with boot for miss test");
    int32_t boot_x = loot_snag_x(&a, SnagBoot);
    place_lure(&a, boot_x, 30); // over boot x, but y=30 < SNAG_MIN_LURE_Y
    game_on_input(&a, InputKeyDown, true);
    CHECK(a.screen == ScreenWait, "shallow tug stays in wait");
    CHECK(a.snag_hooked == 0 && a.snag_used == 0, "shallow tug does not snag");
    CHECK(a.jig_pulse_ms > 0, "shallow tug still jigs (%d)", (int)a.jig_pulse_ms);
    game_on_input(&a, InputKeyDown, false);

    // Deep tug away from every slot is also a normal jig.
    GameState b;
    seed = start_wait_with_snag(&b, SnagCan, 100, 0x3000u);
    CHECK(seed != 0, "found seed with can for miss test");
    int32_t can_x = loot_snag_x(&b, SnagCan);
    place_lure(&b, can_x + SNAG_HIT_HALF_W + 1, 50); // 1 px outside the hit window
    game_on_input(&b, InputKeyDown, true);
    CHECK(b.screen == ScreenWait, "off-window tug stays in wait");
    CHECK(b.snag_hooked == 0 && b.snag_used == 0, "off-window tug does not snag");
    CHECK(b.jig_pulse_ms > 0, "off-window tug still jigs");
    game_on_input(&b, InputKeyDown, false);

    // OK early-reel off any snag simply reels.
    GameState c;
    seed = start_wait_with_snag(&c, SnagCan, 100, 0x4000u);
    CHECK(seed != 0, "found seed with can for OK-reel miss");
    place_lure(&c, 0, 50); // x=0 is left of every slot
    tap(&c, InputKeyOk);
    CHECK(c.screen == ScreenRetrieve && c.snag_hooked == 0 && c.snag_used == 0,
          "off-snag OK reels without a snag");
    printf("F snag misses: shallow y=30 and off-window x stay jig/reel, no hook\n");
}

static void test_snag_ok_reel(void) {
    GameState s;
    uint32_t seed = start_wait_with_snag(&s, SnagCan, 100, 0x5000u);
    CHECK(seed != 0, "found seed with a can present");
    int32_t can_x = loot_snag_x(&s, SnagCan);
    place_lure(&s, can_x, 50);
    uint32_t coins0 = s.save.coins;

    game_on_input(&s, InputKeyOk, true);
    CHECK(s.screen == ScreenRetrieve, "OK early-reel over tin can starts haul");
    CHECK(s.snag_hooked == (uint8_t)(SnagCan + 1), "snag_hooked = can + 1 (%u)",
          (unsigned)s.snag_hooked);
    CHECK(s.snag_used == 1, "OK snag marks snag_used");
    CHECK(s.holding, "held OK reels the haul");
    game_on_input(&s, InputKeyOk, false);
    CHECK(s.screen == ScreenRetrieve && !s.holding, "release stops the haul, no penalty");
    int32_t line0 = s.lure_line_len_milli;
    upd(&s, 200);
    CHECK(s.screen == ScreenRetrieve && s.lure_line_len_milli >= line0 - 1,
          "release leaves the lure stuck in place");

    CHECK(haul_to_result(&s), "can haul reaches Result");
    CHECK(s.result_kind == ResultLoot, "can result kind %d", (int)s.result_kind);
    CHECK(s.result_drop.kind == LootSnag && s.result_drop.id == SnagCan, "can drop");
    CHECK(s.result_coins >= SNAGS[SnagCan].coins_min &&
              s.result_coins <= SNAGS[SnagCan].coins_max,
          "can coins in range (%u)", (unsigned)s.result_coins);
    CHECK(s.save.coins == coins0 + s.result_coins, "can coins paid");
    CHECK((s.save.snags_mask & (1u << SnagCan)) != 0, "can mask bit");
    CHECK(!loot_snag_present(&s, SnagCan), "can disappears after haul");
    printf("F snag OK-reel: can at x=%d hooked, release stops, coins=%u, mask set\n",
           (int)can_x, (unsigned)s.result_coins);
}

static void test_snag_second_tug(void) {
    GameState s;
    uint32_t seed = start_wait_with_snag(&s, SnagBoot, 100, 0x6000u);
    CHECK(seed != 0, "found seed with boot for second-tug test");
    int32_t boot_x = loot_snag_x(&s, SnagBoot);
    place_lure(&s, boot_x, 50);
    s.snag_used = 1; // already hooked a snag this cast
    uint32_t coins0 = s.save.coins;

    game_on_input(&s, InputKeyDown, true);
    CHECK(s.snag_hooked == 0 && s.screen == ScreenWait, "second Down tug does not snag");
    game_on_input(&s, InputKeyDown, false);

    s.snag_used = 1;
    game_on_input(&s, InputKeyOk, true);
    CHECK(s.snag_hooked == 0 && s.screen == ScreenRetrieve, "second OK tug does not snag");
    CHECK(s.save.coins == coins0, "second tug pays nothing");
    game_on_input(&s, InputKeyOk, false);
    printf("F second tug: snag_used=1 makes both tugs normal (no hook/pay)\n");
}

static void test_snag_crate_bonus(void) {
    // Crate present for the save AND its bonus roll yields a trinket: the card
    // is ResultTrinket directly, crate coins still credited, drop = {Trinket,id,1}.
    bool got_trinket = false;
    int tries = 0;
    for(uint32_t seed = 0x7000u; seed < 0x7000u + 4000u && !got_trinket; seed++) {
        tries++;
        GameState s;
        start_wait(&s, seed, 100);
        if(s.screen != ScreenWait || !loot_snag_present(&s, SnagCrate)) continue;
        int32_t crate_x = loot_snag_x(&s, SnagCrate);
        place_lure(&s, crate_x, 50);
        uint32_t coins0 = s.save.coins;
        game_on_input(&s, InputKeyDown, true);
        CHECK(s.snag_hooked == (uint8_t)(SnagCrate + 1), "crate hook");
        game_on_input(&s, InputKeyDown, false);
        CHECK(haul_to_result(&s), "crate haul reaches Result");
        CHECK((s.save.snags_mask & (1u << SnagCrate)) != 0, "crate mask bit");
        CHECK(!loot_snag_present(&s, SnagCrate), "crate disappears after haul");
        if(s.result_kind == ResultTrinket) {
            got_trinket = true;
            CHECK(s.result_drop.kind == LootTrinket, "crate trinket result_drop kind");
            CHECK(s.result_trinket == s.result_drop.id, "result_trinket = drop id (%u)",
                  (unsigned)s.result_trinket);
            CHECK(s.result_trinket < TrinketCount, "result_trinket valid id");
            CHECK(s.result_trinket_new, "crate trinket is NEW");
            CHECK((s.save.trinkets_mask & (uint16_t)(1u << s.result_trinket)) != 0,
                  "trinket owned");
            CHECK(s.result_drop.amount == 1u, "crate trinket drop amount 1 (%u)",
                  (unsigned)s.result_drop.amount);
            CHECK(s.result_fish == SnagCrate, "crate id kept in result_fish");
            CHECK(s.result_coins >= SNAGS[SnagCrate].coins_min &&
                      s.result_coins <= SNAGS[SnagCrate].coins_max,
                  "crate coins bookkeeping (%u)", (unsigned)s.result_coins);
            CHECK(s.save.coins == coins0 + s.result_coins, "crate coins credited");
            CHECK(s.trip_coins == s.result_coins && s.trip_score == s.result_coins,
                  "crate coins in trip totals (%lu/%lu)",
                  (unsigned long)s.trip_coins,
                  (unsigned long)s.trip_score);
            CHECK(s.casts_left == TRIP_CASTS - 1u, "crate cast consumed");
            // OK on ResultTrinket advances like ResultLoot.
            upd(&s, 400);
            tap(&s, InputKeyOk);
            CHECK(s.screen == ScreenCast, "ResultTrinket continue -> next cast (%d)",
                  (int)s.screen);
            CHECK(s.casts_left == TRIP_CASTS - 1u, "cast not double-spent");
            CHECK(s.result_drop.kind == LootNone && s.result_trinket == 0 &&
                      !s.result_trinket_new,
                  "next cast trinket fields clean");
            printf("F crate trinket (seed %u, tries %d): x=%d coins=%u trinket=%u NEW, OK -> next cast\n",
                   (unsigned)seed,
                   tries,
                   (int)crate_x,
                   (unsigned)s.result_coins,
                   (unsigned)s.result_drop.id);
        } else {
            CHECK(s.result_kind == ResultLoot, "crate non-trinket ResultLoot");
            CHECK(!s.result_trinket_new, "crate non-trinket not NEW");
        }
    }
    CHECK(got_trinket, "crate trinket card reached in %d tries", tries);
}

static void test_snag_bottle_once(void) {
    GameState s;
    uint32_t seed = start_wait_with_snag(&s, SnagBottle, 100, 0x8000u);
    CHECK(seed != 0, "found seed with a bottle present");
    int32_t bottle_x = loot_snag_x(&s, SnagBottle);
    place_lure(&s, bottle_x, 50);
    uint32_t coins0 = s.save.coins;
    game_on_input(&s, InputKeyDown, true);
    CHECK(s.snag_hooked == (uint8_t)(SnagBottle + 1), "bottle hook");
    game_on_input(&s, InputKeyDown, false);
    CHECK(haul_to_result(&s), "bottle haul reaches Result");
    CHECK(s.result_drop.kind == LootSnag && s.result_drop.id == SnagBottle,
          "bottle first drop");
    CHECK(s.result_coins >= SNAGS[SnagBottle].coins_min &&
              s.result_coins <= SNAGS[SnagBottle].coins_max,
          "bottle coins in range (%u)", (unsigned)s.result_coins);
    uint32_t paid = s.result_coins;
    CHECK(paid >= 8 && paid <= 12, "bottle pays 8..12");
    CHECK(s.save.coins == coins0 + paid, "bottle first payout");
    CHECK((s.save.snags_mask & (1u << SnagBottle)) != 0, "bottle mask bit");
    CHECK(!loot_snag_present(&s, SnagBottle), "bottle disappears once hauled");

    // Next cast, same bottle x: the bottle is gone for good (no second haul).
    upd(&s, 400);
    tap(&s, InputKeyOk);
    CHECK(s.screen == ScreenCast, "next cast after bottle result");
    game_on_input(&s, InputKeyOk, true);
    upd(&s, 100);
    game_on_input(&s, InputKeyOk, false);
    CHECK(s.screen == ScreenWait, "second bottle cast in wait");
    place_lure(&s, bottle_x, 50);
    uint32_t before = s.save.coins;
    game_on_input(&s, InputKeyDown, true);
    CHECK(s.snag_hooked == 0, "gone bottle cannot be hooked again (%u)",
          (unsigned)s.snag_hooked);
    CHECK(s.jig_pulse_ms > 0, "tug over gone bottle is a normal jig");
    game_on_input(&s, InputKeyDown, false);
    CHECK(s.save.coins == before, "gone bottle pays nothing");
    CHECK((s.save.snags_mask & (1u << SnagBottle)) != 0, "bottle mask stays set");
    printf("F snag bottle: x=%d first pays %u, disappears forever (no refill)\n",
           (int)bottle_x, (unsigned)paid);
}

// Fish catch whose landing roll yields a trinket: ResultCaught card first,
// OK -> ResultTrinket rarity card (NEW flag, cast not advanced), OK -> next cast.
static void test_trinket_catch_flow(void) {
    bool found = false;
    for(uint32_t seed = 1; seed <= 20000 && !found; seed++) {
        GameState s;
        game_init(&s, seed);
        s.save.total_catches = 1;
        s.save.seen_mask = 1u << 0;
        s.save.species_best_cm[0] = 9;
        s.save.best_cm = 9;
        s.save.species_caught[0] = 1;
        s.save.bait_count[BaitWorm] = 0;
        s.bounty_done = true;
        if(!land_one(&s, 0, 9)) continue;
        if(s.result_drop.kind != LootTrinket) continue;
        found = true;
        uint8_t trinket = s.result_drop.id;
        uint8_t casts_before = s.casts_left;
        CHECK(s.result_kind == ResultCaught, "catch card first (%d)", (int)s.result_kind);
        CHECK(s.result_trinket == 0, "catch card has no trinket id yet");
        CHECK(s.result_trinket_new, "trinket grant flags NEW at roll time");
        CHECK((s.save.trinkets_mask & (uint16_t)(1u << trinket)) != 0, "trinket owned");
        CHECK(s.result_coins > 0, "catch coins kept for the catch card");

        // First OK: switch to the rarity card; cast NOT advanced.
        upd(&s, 400);
        tap(&s, InputKeyOk);
        CHECK(s.screen == ScreenResult, "first OK stays on result (%d)", (int)s.screen);
        CHECK(s.result_kind == ResultTrinket, "first OK -> ResultTrinket (%d)",
              (int)s.result_kind);
        CHECK(s.result_trinket == trinket, "result_trinket = drop id (%u)",
              (unsigned)s.result_trinket);
        CHECK(s.result_trinket_new, "ResultTrinket card is NEW");
        CHECK(s.result_drop.kind == LootTrinket && s.result_drop.id == trinket,
              "result_drop stays the trinket");
        CHECK(s.result_age_ms == 0, "rarity card age resets");
        CHECK(s.casts_left == casts_before, "cast not advanced on first OK");

        // A Back press on the result screen does nothing (same as other cards).
        tap(&s, InputKeyBack);
        CHECK(s.screen == ScreenResult && s.result_kind == ResultTrinket,
              "Back on ResultTrinket is inert");

        // Second OK: the rarity card advances the cast; no repeat.
        upd(&s, 400);
        tap(&s, InputKeyOk);
        CHECK(s.screen == ScreenCast, "second OK -> next cast (%d)", (int)s.screen);
        CHECK(s.casts_left == casts_before, "cast spent once");
        CHECK(s.result_drop.kind == LootNone && s.result_trinket == 0 &&
                  !s.result_trinket_new,
              "next cast clears trinket card fields");
        printf("F trinket catch (seed %u): ResultCaught -> OK -> ResultTrinket id=%u NEW, cast kept; OK -> next cast\n",
               seed, (unsigned)trinket);
    }
    CHECK(found, "found a fish catch with a trinket drop");
}

// ---------------------------------------------------------------------------
// G. Bait settle timers (interest + hover) use game_mod_settle_pct
// ---------------------------------------------------------------------------

static bool trigger_notice_timer(GameState* s, int32_t* out_timer) {
    clear_fish(s);
    s->screen = ScreenWait;
    s->lure_wet = true;
    s->lure_age_ms = CAST_FLIGHT_MS + 100;
    s->lure_x_milli = 45 * MILLI;
    s->lure_y_milli = 30 * MILLI;
    s->lure_line_len_milli = 200 * MILLI;
    s->lure_vx_milli = 0;
    s->lure_vy_milli = 0;
    s->quiet_ms = 0;
    s->easy_first = false;
    s->cast_perfect = false;
    s->snag_used = 1;
    Fish* f = &s->fish[0];
    f->active = 1;
    f->species = 0;
    f->state = FishCruise;
    f->zone = 0;
    f->dir = 1;
    f->cm = 8;
    f->x_milli = 45 * MILLI;
    f->y_milli = 30 * MILLI;
    f->home_y_milli = 30 * MILLI;
    f->speed = 0;
    f->bob_phase = 0;
    f->nibbles_left = -1;
    f->cooldown_ms = 0;
    game_update(s, 5);
    *out_timer = f->timer_ms;
    return f->state == FishInterested;
}

static bool trigger_hover_timer(GameState* s, int32_t* out_timer) {
    clear_fish(s);
    s->screen = ScreenWait;
    s->lure_wet = true;
    s->lure_age_ms = CAST_FLIGHT_MS + 100;
    s->lure_x_milli = 45 * MILLI;
    s->lure_y_milli = 30 * MILLI;
    s->lure_line_len_milli = 200 * MILLI;
    s->lure_vx_milli = 0;
    s->lure_vy_milli = 0;
    s->quiet_ms = 0;
    s->easy_first = false;
    s->cast_perfect = false;
    s->snag_used = 1;
    Fish* f = &s->fish[0];
    f->active = 1;
    f->species = 0;
    f->state = FishApproach;
    f->zone = 0;
    f->dir = -1;
    f->side = 1;
    f->cm = 8;
    f->x_milli = 45 * MILLI + 10 * MILLI; // right at the hover target
    f->y_milli = 30 * MILLI;
    f->home_y_milli = 30 * MILLI;
    f->speed = 0;
    f->bob_phase = 0;
    f->nibbles_left = -1;
    f->cooldown_ms = 0;
    game_update(s, 5);
    *out_timer = f->timer_ms;
    return f->state == FishHover;
}

static void test_settle_timers(void) {
    GameState base;
    game_init(&base, 22);
    base.save.bait_count[BaitWorm] = 0;
    int32_t base_ms = 0;
    CHECK(trigger_notice_timer(&base, &base_ms), "base notice fires");

    GameState worm;
    game_init(&worm, 22);
    worm.save.bait_count[BaitWorm] = 1;
    int32_t worm_ms = 0;
    CHECK(trigger_notice_timer(&worm, &worm_ms), "worm notice fires");
    CHECK(worm_ms == base_ms * 85 / 100,
          "interest timer *85%%: %d -> %d (want %d)",
          (int)base_ms,
          (int)worm_ms,
          (int)(base_ms * 85 / 100));

    GameState hbase;
    game_init(&hbase, 23);
    hbase.save.bait_count[BaitWorm] = 0;
    int32_t hbase_ms = 0;
    CHECK(trigger_hover_timer(&hbase, &hbase_ms), "base hover settle fires");

    GameState hworm;
    game_init(&hworm, 23);
    hworm.save.bait_count[BaitWorm] = 1;
    int32_t hworm_ms = 0;
    CHECK(trigger_hover_timer(&hworm, &hworm_ms), "worm hover settle fires");
    CHECK(hworm_ms == hbase_ms * 85 / 100,
          "hover settle timer *85%%: %d -> %d (want %d)",
          (int)hbase_ms,
          (int)hworm_ms,
          (int)(hbase_ms * 85 / 100));
    printf("G settle timers: interest %d->%d, hover %d->%d (worm 85%%)\n",
           (int)base_ms,
           (int)worm_ms,
           (int)hbase_ms,
           (int)hworm_ms);
}

// ---------------------------------------------------------------------------

int main(void) {
    test_compass();
    test_snap_trinkets();
    test_float();
    test_spoon_luck();
    test_feather();
    test_penny();
    test_tooth();
    test_lure_distribution();
    test_bait_gating();
    test_selected_bait_consumed();
    test_jig_pulse();
    test_landing_drops();
    test_settle_timers();
    test_snag_boot();
    test_snag_misses();
    test_snag_ok_reel();
    test_snag_second_tug();
    test_snag_crate_bonus();
    test_snag_bottle_once();
    test_trinket_catch_flow();

    if(g_fails != 0) {
        printf("loot_logic_check: %d FAILURE(S)\n", g_fails);
        return 1;
    }
    printf("loot_logic_check OK: trinkets, lures/baits, jig pulse, landing drops, snags\n");
    return 0;
}
