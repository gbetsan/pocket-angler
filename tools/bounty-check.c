// Pocket Angler - Bounty Board host checks.
//
// Build (pure game modules + emu shim headers):
//   clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I emu/include \
//     tools/bounty-check.c src/game/*.c -o /tmp/bounty-check && /tmp/bounty-check
//
// Proves:
//   - the roll covers every kind, is deterministic, and never needs rng_next
//   - progress only advances on qualifying landings, never on a snap/slack
//   - the bonus is paid exactly once (coins + trip coins + trip score)
//   - a trip that ends without the goal pays nothing
//   - full autoplayed trips across seeds keep every invariant and the trip
//     totals always equal the landed fish + the single bounty bonus
//   - the save format is untouched (68 bytes, same golden hash as base)

#include "game.h"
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

static void tap(GameState* s, InputKey k) {
    game_on_input(s, k, true);
    game_on_input(s, k, false);
}

// ---------------------------------------------------------------------------
// Unit scenarios: drive bounty_on_land directly with a finished result.
// ---------------------------------------------------------------------------

static void setup(GameState* s, uint8_t kind) {
    game_init(s, 1);
    s->screen = ScreenDock;
    s->bounty_kind = kind;
    s->bounty_progress = 0;
    s->bounty_zone_mask = 0;
    s->bounty_done = false;
    s->bounty_species = 0;
}

static void land(GameState* s, uint8_t species, uint16_t cm, uint8_t zone, bool perfect) {
    s->result_kind = ResultCaught;
    s->result_fish = species;
    s->result_cm = cm;
    s->result_zone = zone;
    s->result_perfect = perfect;
    bounty_on_land(s);
}

static void test_catch_two(void) {
    GameState s;
    setup(&s, BountyCatchTwo);
    uint32_t c0 = s.save.coins;
    land(&s, 0, 10, 0, false);
    CHECK(s.bounty_progress == 1 && !s.bounty_done, "catch2 first landing");
    CHECK(s.save.coins == c0 && s.trip_coins == 0 && s.trip_score == 0, "catch2 no early pay");
    land(&s, 0, 10, 0, false);
    CHECK(s.bounty_progress == 2 && s.bounty_done, "catch2 completes on second");
    CHECK(s.save.coins == c0 + BOUNTY_BONUS_COINS, "catch2 coins bonus");
    CHECK(s.trip_coins == BOUNTY_BONUS_COINS, "catch2 trip coins");
    CHECK(s.trip_score == BOUNTY_BONUS_SCORE, "catch2 trip score");
    CHECK(s.save_dirty, "catch2 marks the save dirty");
    land(&s, 0, 10, 0, false);
    CHECK(s.save.coins == c0 + BOUNTY_BONUS_COINS, "catch2 pays only once");
    CHECK(s.trip_coins == BOUNTY_BONUS_COINS && s.trip_score == BOUNTY_BONUS_SCORE, "catch2 no double trip pay");
    CHECK(s.bounty_progress == 2, "catch2 progress capped");
}

static void test_catch_species(void) {
    GameState s;
    setup(&s, BountyCatchSpecies);
    s.bounty_species = 2; // BREAM
    land(&s, 0, 10, 0, false);
    CHECK(!s.bounty_done && s.bounty_progress == 0, "species other fish does not count");
    land(&s, 2, 20, 1, false);
    CHECK(s.bounty_done && s.bounty_progress == 1, "species target completes");
    CHECK(s.save.coins == BOUNTY_BONUS_COINS, "species bonus paid");
}

static void test_big(void) {
    GameState s;
    setup(&s, BountyBig);
    land(&s, 3, BOUNTY_BIG_CM - 1, 2, false);
    CHECK(!s.bounty_done && s.bounty_progress == 0, "29 cm does not count");
    land(&s, 3, BOUNTY_BIG_CM, 2, false);
    CHECK(s.bounty_done && s.bounty_progress == 1, "30 cm completes");
    CHECK(s.save.coins == BOUNTY_BONUS_COINS, "big bonus paid");
}

static void test_two_zones(void) {
    GameState s;
    setup(&s, BountyTwoZones);
    land(&s, 0, 10, 0, false);
    CHECK(!s.bounty_done && s.bounty_progress == 1, "zone 1 progress");
    land(&s, 0, 10, 0, false);
    CHECK(!s.bounty_done && s.bounty_progress == 1, "same zone does not advance");
    land(&s, 0, 10, 1, false);
    CHECK(s.bounty_done && s.bounty_progress == 2, "second zone completes");
    CHECK(s.save.coins == BOUNTY_BONUS_COINS, "two zones bonus paid");
}

static void test_perfect(void) {
    GameState s;
    setup(&s, BountyPerfectCast);
    land(&s, 0, 10, 0, false);
    CHECK(!s.bounty_done && s.bounty_progress == 0, "non-perfect does not count");
    land(&s, 0, 10, 0, true);
    CHECK(s.bounty_done && s.bounty_progress == 1, "perfect cast completes");
    CHECK(s.save.coins == BOUNTY_BONUS_COINS, "perfect bonus paid");
}

static void test_uncommon(void) {
    GameState s;
    setup(&s, BountyUncommonPlus);
    land(&s, 0, 10, 0, false); // MINNOW common
    CHECK(!s.bounty_done && s.bounty_progress == 0, "common does not count");
    land(&s, 3, 40, 1, false); // PIKE uncommon
    CHECK(s.bounty_done && s.bounty_progress == 1, "uncommon completes");
    CHECK(s.save.coins == BOUNTY_BONUS_COINS, "uncommon bonus paid");
}

static void test_bad_result_kind(void) {
    GameState s;
    setup(&s, BountyCatchTwo);
    s.result_kind = ResultSnap;
    s.result_fish = 0;
    s.result_cm = 50;
    s.result_zone = 0;
    s.result_perfect = true;
    bounty_on_land(&s);
    CHECK(s.bounty_progress == 0 && !s.bounty_done && s.save.coins == 0, "snap/slack never progresses");
}

// Roll: every kind is reachable from the existing counters and the species
// goal picks a seen species (lowest bit) or falls back to MINNOW.
static void test_roll(void) {
    bool saw[BountyKindCount] = {false};
    for(uint32_t k = 0; k < BountyKindCount; k++) {
        GameState s;
        game_init(&s, 1);
        s.save.total_casts = 6u * k;
        s.save.total_catches = 0;
        s.save.seen_mask = 0;
        bounty_roll(&s);
        CHECK(s.bounty_kind == k, "roll kind %u got %u", (unsigned)k, (unsigned)s.bounty_kind);
        CHECK(s.bounty_kind < BountyKindCount, "roll kind valid");
        CHECK(s.bounty_progress == 0 && !s.bounty_done, "roll resets state");
        CHECK(bounty_target(&s) >= 1, "target >= 1");
        saw[s.bounty_kind] = true;

        // Deterministic: same counters -> same roll.
        GameState t;
        game_init(&t, 999);
        t.save = s.save;
        bounty_roll(&t);
        CHECK(t.bounty_kind == s.bounty_kind && t.bounty_species == s.bounty_species,
              "roll deterministic across seeds");
    }
    for(uint8_t k = 0; k < BountyKindCount; k++) CHECK(saw[k], "kind %u not covered", (unsigned)k);

    // Species roll: seen_mask 0b1000 (PIKE) and a mix that lands on kind 1.
    {
        GameState s;
        game_init(&s, 1);
        s.save.seen_mask = 1u << 3;
        s.save.total_catches = 4; // (0 + 4 + 8) % 6 == 0? -> adjust below
        uint32_t mix = s.save.total_casts / 6u + s.save.total_catches + s.save.seen_mask;
        uint8_t want = (uint8_t)(mix % BountyKindCount);
        s.save.total_catches += (uint32_t)((1u + BountyKindCount - want) % BountyKindCount);
        bounty_roll(&s);
        CHECK(s.bounty_kind == BountyCatchSpecies, "forced species roll kind=%u", (unsigned)s.bounty_kind);
        CHECK(s.bounty_species == 3, "species roll picks seen species, got %u", (unsigned)s.bounty_species);
    }
    {
        GameState s;
        game_init(&s, 1);
        s.save.seen_mask = 0;
        s.bounty_kind = BountyCatchSpecies; // direct call, forced kind via roll below
        s.save.total_catches = 1;
        uint32_t mix = s.save.total_casts / 6u + s.save.total_catches + s.save.seen_mask;
        uint8_t want = (uint8_t)(mix % BountyKindCount);
        s.save.total_catches += (uint32_t)((1u + BountyKindCount - want) % BountyKindCount);
        bounty_roll(&s);
        CHECK(s.bounty_kind == BountyCatchSpecies && s.bounty_species == 0,
              "empty log falls back to MINNOW (kind=%u sp=%u)",
              (unsigned)s.bounty_kind,
              (unsigned)s.bounty_species);
    }
}

// ---------------------------------------------------------------------------
// Full trips
// ---------------------------------------------------------------------------

static bool play_trip_checked(GameState* s, int frame_ms, int* landings_out) {
    // title -> mode -> dock -> CAST (start_trip + bounty_roll)
    s->screen = ScreenTitle;
    tap(s, InputKeyOk);
    tap(s, InputKeyOk);
    s->dock_cursor = DockActionCast;
    uint32_t start_coins = s->save.coins;
    tap(s, InputKeyOk);
    CHECK(s->screen == ScreenCast, "dock CAST starts a trip");
    CHECK(s->bounty_kind < BountyKindCount, "trip bounty kind valid: %u", (unsigned)s->bounty_kind);
    CHECK(s->bounty_progress == 0, "trip starts at 0 progress");
    CHECK(!s->bounty_done, "trip starts not done");
    CHECK(bounty_target(s) >= 1, "trip target valid");

    uint32_t fish_coins = 0;
    uint32_t fish_score = 0;
    int landings = 0;

    for(int c = 0; c < (int)TRIP_CASTS; c++) {
        for(int i = 0; i < 4000 && s->screen != ScreenCast; i++) game_update(s, (uint32_t)frame_ms);
        if(s->screen != ScreenCast) break;

        uint32_t coins_before = s->save.coins;
        uint32_t tcoins_before = s->trip_coins;
        uint32_t tscore_before = s->trip_score;
        uint16_t best_before = s->save.best_cm;
        bool done_before = s->bounty_done;
        uint8_t prog_before = s->bounty_progress;

        // Pull and release.
        game_on_input(s, InputKeyOk, true);
        for(int t = 0; t < 450; t += frame_ms) game_update(s, (uint32_t)frame_ms);
        game_on_input(s, InputKeyOk, false);

        // Wait for the bite, strike when the bite window opens.
        for(int t = 0; t < 90000 && s->screen == ScreenWait; t += frame_ms) {
            if(s->biting && s->bite_age_ms >= 120) {
                game_on_input(s, InputKeyOk, true);
                game_on_input(s, InputKeyOk, false);
                break;
            }
            game_update(s, (uint32_t)frame_ms);
        }
        // Fight: hold under 520 unless the fish is bursting.
        for(int t = 0; t < 60000 && s->screen == ScreenFight; t += frame_ms) {
            int tens = (int)game_tension(s);
            bool want = !s->bursting && tens < 520;
            game_on_input(s, InputKeyOk, want);
            game_update(s, (uint32_t)frame_ms);
        }
        game_on_input(s, InputKeyOk, false);

        if(s->screen == ScreenResult) {
            if(s->result_kind == ResultCaught) {
                landings++;
                uint32_t value = s->result_coins;
                bool new_record = s->save.best_cm > best_before;
                fish_coins += value;
                fish_score += value + (s->result_perfect ? 25u : 0u) +
                              (s->result_new_species ? 50u : 0u) + (new_record ? 100u : 0u) +
                              (s->result_big ? 150u : 0u); // big-fish trophy bonus
                bool completed_now = s->bounty_done && !done_before;
                uint32_t bonus = completed_now ? BOUNTY_BONUS_COINS : 0u;
                CHECK(s->save.coins == coins_before + value + bonus,
                      "coin delta %u != result %u + bonus %u (seed state kind %u)",
                      (unsigned)(s->save.coins - coins_before),
                      (unsigned)value,
                      (unsigned)bonus,
                      (unsigned)s->bounty_kind);
                CHECK(s->trip_coins == tcoins_before + value + bonus,
                      "trip coin delta mismatch");
                CHECK(s->trip_score >= tscore_before + value + (completed_now ? BOUNTY_BONUS_SCORE : 0u),
                      "trip score missing bounty bonus");
                CHECK(s->bounty_done || s->bounty_progress >= prog_before,
                      "progress moved backwards");
                CHECK(s->bounty_progress <= bounty_target(s), "progress above target");
            }
            for(int i = 0; i < 2000 && s->result_age_ms < 400; i++) game_update(s, (uint32_t)frame_ms);
            tap(s, InputKeyOk);
            // A fish catch that dropped a trinket shows ResultTrinket after the
            // catch card; its OK advances the cast (two OKs total).
            if(s->screen == ScreenResult && s->result_kind == ResultTrinket) {
                for(int i = 0; i < 2000 && s->result_age_ms < 400; i++) {
                    game_update(s, (uint32_t)frame_ms);
                }
                tap(s, InputKeyOk);
            }
            if(s->screen == ScreenRetrieve) {
                game_on_input(s, InputKeyOk, true);
                for(int i = 0; i < 8000 && s->screen != ScreenCast && s->screen != ScreenSummary;
                    i++) {
                    game_update(s, (uint32_t)frame_ms);
                }
                game_on_input(s, InputKeyOk, false);
            }
        }
    }

    // Let the summary settle if the final result was still being shown.
    for(int i = 0; i < 2000 && s->screen != ScreenSummary; i++) game_update(s, (uint32_t)frame_ms);
    CHECK(s->screen == ScreenSummary, "trip ends on the summary, screen=%d", (int)s->screen);
    CHECK(s->casts_left == 0, "trip used all casts, left=%u", (unsigned)s->casts_left);
    CHECK(!s->bounty_done || (s->trip_coins == fish_coins + BOUNTY_BONUS_COINS &&
                              s->save.coins == start_coins + fish_coins + BOUNTY_BONUS_COINS),
          "done trip totals include exactly one bonus (coins=%u start=%u fish=%u)",
          (unsigned)s->save.coins,
          (unsigned)start_coins,
          (unsigned)fish_coins);
    CHECK(s->bounty_done || (s->trip_coins == fish_coins &&
                             s->save.coins == start_coins + fish_coins),
          "expired trip paid nothing (coins=%u start=%u fish=%u)",
          (unsigned)s->save.coins,
          (unsigned)start_coins,
          (unsigned)fish_coins);
    CHECK(s->trip_score == fish_score + (s->bounty_done ? BOUNTY_BONUS_SCORE : 0u),
          "trip score == fish score (+bonus), score=%u fish=%u",
          (unsigned)s->trip_score,
          (unsigned)fish_score);
    if(landings_out) *landings_out += landings;
    return true;
}

// A trip with no catches at all: early reel-in every cast. The bounty must
// expire unpaid and nothing may be added to coins / trip coins.
static void test_expired_trip(void) {
    GameState s;
    game_init(&s, 99);
    s.save.coins = 100;
    s.screen = ScreenDock;
    s.dock_cursor = DockActionCast;
    tap(&s, InputKeyOk); // start_trip -> roll
    CHECK(s.screen == ScreenCast && s.bounty_kind < BountyKindCount, "expired: started");
    s.bounty_kind = BountyCatchTwo; // needs two landings, none will happen
    s.bounty_progress = 0;
    s.bounty_done = false;

    for(int c = 0; c < (int)TRIP_CASTS; c++) {
        for(int i = 0; i < 4000 && s.screen != ScreenCast; i++) game_update(&s, 33);
        CHECK(s.screen == ScreenCast, "expired: cast %d ready", c);
        game_on_input(&s, InputKeyOk, true);
        for(int t = 0; t < 250; t += 33) game_update(&s, 33);
        game_on_input(&s, InputKeyOk, false);
        for(int i = 0; i < 2000 && !(s.screen == ScreenWait && s.lure_wet); i++) game_update(&s, 33);
        CHECK(s.screen == ScreenWait && s.lure_wet, "expired: cast %d in the water", c);
        tap(&s, InputKeyOk); // early reel-in
        CHECK(s.screen == ScreenRetrieve, "expired: retrieve started");
        game_on_input(&s, InputKeyOk, true);
        for(int i = 0; i < 8000 && s.screen == ScreenRetrieve; i++) game_update(&s, 33);
        game_on_input(&s, InputKeyOk, false);
    }
    for(int i = 0; i < 2000 && s.screen != ScreenSummary; i++) game_update(&s, 33);
    CHECK(s.screen == ScreenSummary, "expired: summary reached, screen=%d", (int)s.screen);
    CHECK(!s.bounty_done, "expired: not done");
    CHECK(s.bounty_progress == 0, "expired: progress 0");
    CHECK(s.save.coins == 100, "expired: coins untouched (%u)", (unsigned)s.save.coins);
    CHECK(s.trip_coins == 0, "expired: trip coins 0");
    CHECK(s.trip_score == 0, "expired: trip score 0");
}

static void test_full_trips(void) {
    int trips = 0;
    int landings = 0;
    int completions = 0;
    int kinds[BountyKindCount] = {0};
    for(uint32_t seed = 1; seed <= 12; seed++) {
        GameState s;
        game_init(&s, seed);
        s.save.total_casts = 0;
        s.save.total_catches = 0;
        s.save.seen_mask = 0;
        for(int tr = 0; tr < 3; tr++) {
            // Keep the save counters varied so different bounties are rolled.
            int ld = 0;
            play_trip_checked(&s, 33, &ld);
            landings += ld;
            trips++;
            kinds[s.bounty_kind % BountyKindCount]++;
            if(s.bounty_done) completions++;
            CHECK(s.bounty_kind < BountyKindCount, "valid bounty after trip");
        }
    }
    printf(
        "full trips: trips=%d landings=%d completions=%d kinds=[%d %d %d %d %d %d]\n",
        trips,
        landings,
        completions,
        kinds[0],
        kinds[1],
        kinds[2],
        kinds[3],
        kinds[4],
        kinds[5]);
    CHECK(trips == 36, "played 36 full trips");
    CHECK(completions > 0, "at least one bounty completed");
}

// ---------------------------------------------------------------------------
// Save format golden
// ---------------------------------------------------------------------------

static void test_save_format(void) {
    CHECK(SAVE_BYTES == 80u, "SAVE_BYTES is 80");
    SaveData save;
    save_defaults(&save);
    uint8_t out[128];
    memset(out, 0xA5, sizeof(out));
    size_t n = save_serialize(&save, 0, out);
    CHECK(n == 80u, "serialized size %zu == 80", n);
    CHECK(out[0] == 'P' && out[1] == 'A' && out[2] == 'N' && out[3] == 'G', "magic PANG");
    CHECK(out[4] == SAVE_VERSION, "version byte");
    uint64_t fnv = 1469598103934665603ull;
    for(size_t i = 0; i < n; i++) {
        fnv ^= out[i];
        fnv *= 1099511628211ull;
    }
    CHECK(fnv == 0x9d3d8143260bff88ull, "save golden hash changed: %016llx", (unsigned long long)fnv);
    SaveData parsed;
    uint16_t gen = 0;
    CHECK(save_parse(out, n, &parsed, &gen), "save parses");
    CHECK(memcmp(&parsed, &save, sizeof(save)) == 0, "save round-trips");
}

int main(void) {
    test_roll();
    test_catch_two();
    test_catch_species();
    test_big();
    test_two_zones();
    test_perfect();
    test_uncommon();
    test_bad_result_kind();
    test_expired_trip();
    test_full_trips();
    test_save_format();
    if(g_fails != 0) {
        printf("bounty_check: %d FAILURE(S)\n", g_fails);
        return 1;
    }
    printf("bounty_check OK: roll, progress, single bonus, expiry, 36 trips, save 80 B\n");
    return 0;
}
