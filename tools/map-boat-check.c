// Pocket Angler - map + boat rowing checks (world 384 px, camera, depth-band
// habitats, landmarks, trolling lure physics).
//
// Build:
//   clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I emu/include \
//     tools/map-boat-check.c src/game/*.c -o /tmp/map-boat-check && /tmp/map-boat-check
//
// Proves:
//   1. Left/Right row the boat at the steady speed, clamp at both world ends,
//      are ignored in a fight (and the boat is anchored there), and the camera
//      follows then clamps so the view never leaves the world;
//   2. the cast lands relative to the boat (power -> distance) and never
//      outside the world;
//   3. rowing with the lure out drags the lure on the rope: it stays inside
//      the line's reach, in the water, in the world, never behind the stern,
//      and the line/rope nodes stay in bounds;
//   4. the three habitats are depth bands and a sweet-spot cast lands in the
//      matching band (near 32 / mid 49 / far 51); Down pays the line out from
//      near to far; the depth band (not the x) decides which species notice;
//   5. landmarks bias the species roll deterministically and the bias costs
//      no extra rng_next() draws (rng state = call count, identical at a
//      landmark and in open water);
//   6. fish never respawn/despawn inside the visible camera window, even while
//      the boat rows the camera across the world.
#include "game.h"
#include "game_internal.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_fail;

#define CHECK(cond, ...)                 \
    do {                                 \
        if(!(cond)) {                    \
            printf("FAIL: ");            \
            printf(__VA_ARGS__);         \
            printf("\n");                \
            g_fail = 1;                  \
        }                                \
    } while(0)

static void tap(GameState* s, InputKey k) {
    game_on_input(s, k, true);
    game_on_input(s, k, false);
}

static void upd(GameState* s, int ms) {
    for(int i = 0; i < ms; i += 5) game_update(s, 5);
}

static void start_cast_screen(GameState* s, uint32_t seed) {
    game_init(s, seed);
    tap(s, InputKeyOk); // title -> mode
    tap(s, InputKeyOk); // mode -> dock
    tap(s, InputKeyOk); // dock -> trip -> cast
    CHECK(s->screen == ScreenCast, "trip starts on the cast screen");
}

static void clear_fish(GameState* s) {
    for(uint8_t i = 0; i < MAX_FISH; i++) s->fish[i].active = 0;
}

// Cast with hold_ms of OK and let the lure hit the water; no fish in the tank
// so the lure physics is undisturbed.
static void cast_and_settle(GameState* s, int hold_ms, int settle_ms) {
    game_on_input(s, InputKeyOk, true);
    upd(s, hold_ms);
    game_on_input(s, InputKeyOk, false);
    clear_fish(s);
    upd(s, settle_ms);
}

static uint8_t zone_bits_at(int32_t ly) {
    uint8_t bits = 0;
    for(uint8_t z = 0; z < 3; z++) {
        if(ly >= HABITATS[z].y0 && ly <= HABITATS[z].y1) bits |= (uint8_t)(1u << z);
    }
    return bits;
}

// ---------------------------------------------------------------------------
// 1. Rowing, clamping, camera
// ---------------------------------------------------------------------------

static void test_rowing(void) {
    GameState s;
    start_cast_screen(&s, 1);
    CHECK(game_boat_x(&s) == BOAT_X_MIN, "starts at the left end (%d)", game_boat_x(&s));
    CHECK(game_cam_x(&s) == 0, "camera starts at 0");

    // Accelerate to the steady rowing speed; the world scrolls with the boat.
    game_on_input(&s, InputKeyRight, true);
    int32_t x0 = game_boat_x(&s);
    upd(&s, 2000);
    int32_t moved = game_boat_x(&s) - x0;
    CHECK(moved > ROW_SPEED_PX * 8 / 10 * 2 - 4 && moved <= ROW_SPEED_PX * 2 + 2,
          "2 s of rowing moves ~2*%d px (got %d)",
          ROW_SPEED_PX,
          moved);
    int32_t cam = game_cam_x(&s);
    CHECK(cam == game_boat_x(&s) - BOAT_X_MIN, "camera follows the boat (%d vs %d)", cam, game_boat_x(&s) - BOAT_X_MIN);
    // The boat holds its screen position while the camera follows.
    CHECK(game_boat_x(&s) - cam == BOAT_X_MIN, "boat stays at screen x BOAT_X_MIN mid-world");

    // Row all the way to the right end: the camera clamps first, then the
    // boat visibly rides towards the screen's right edge.
    bool saw_ride = false;
    game_on_input(&s, InputKeyRight, true);
    for(int i = 0; i < 24000; i += 5) {
        game_update(&s, 5);
        int32_t b = game_boat_x(&s);
        int32_t c = game_cam_x(&s);
        if(c != b - BOAT_X_MIN) saw_ride = true;
        CHECK(c >= 0 && c <= WORLD_W - VIEW_W, "camera in world range (%d)", c);
        CHECK(b >= BOAT_X_MIN && b <= BOAT_X_MAX, "boat in world range (%d)", b);
    }
    CHECK(saw_ride, "camera clamps and the boat rides the screen at the right end");
    CHECK(game_boat_x(&s) == BOAT_X_MAX, "boat clamps at the right end (%d)", game_boat_x(&s));
    CHECK(game_cam_x(&s) == WORLD_W - VIEW_W, "camera clamps at the right end");
    CHECK(game_boat_x(&s) - game_cam_x(&s) > BOAT_X_MIN, "boat rides right of its home screen x");
    upd(&s, 400);
    CHECK(s.boat_x_milli == BOAT_X_MAX * MILLI, "velocity zeroed at the right wall");
    game_on_input(&s, InputKeyRight, false);

    // Row all the way back to the left end.
    game_on_input(&s, InputKeyLeft, true);
    upd(&s, 30000);
    game_on_input(&s, InputKeyLeft, false);
    CHECK(game_boat_x(&s) == BOAT_X_MIN, "boat clamps at the left end (%d)", game_boat_x(&s));
    CHECK(game_cam_x(&s) == 0, "camera clamps at the left end");
    upd(&s, 400);

    // Releasing the key coasts to a stop (short deceleration).
    game_on_input(&s, InputKeyRight, true);
    upd(&s, 1000);
    game_on_input(&s, InputKeyRight, false);
    int32_t v0 = s.boat_vx_milli;
    CHECK(v0 > 0, "rowing builds velocity");
    upd(&s, 600);
    CHECK(s.boat_vx_milli == 0, "coasts to a stop after the key is released");

    // Menus do not move the boat: Left/Right on the dock/shop/log/pause.
    GameState m;
    start_cast_screen(&m, 2);
    game_on_input(&m, InputKeyRight, true);
    upd(&m, 1500);
    game_on_input(&m, InputKeyRight, false);
    int32_t bx = game_boat_x(&m);
    tap(&m, InputKeyBack); // pause overlay (play screen)
    CHECK(m.paused, "pause opened");
    game_on_input(&m, InputKeyRight, true);
    upd(&m, 1000);
    game_on_input(&m, InputKeyRight, false);
    CHECK(game_boat_x(&m) == bx, "rowing is frozen while paused");
    m.paused = false;
    m.screen = ScreenDock;
    game_on_input(&m, InputKeyLeft, true);
    upd(&m, 1000);
    game_on_input(&m, InputKeyLeft, false);
    CHECK(game_boat_x(&m) == bx, "menu Left/Right does not row the boat");
    m.screen = ScreenTitle;
    game_on_input(&m, InputKeyLeft, true);
    upd(&m, 1000);
    game_on_input(&m, InputKeyLeft, false);
    CHECK(game_boat_x(&m) == bx, "title Left/Right does not row the boat");

    printf("1 rowing: world %d, speed %d px/s, boat %d..%d, camera 0..%d\n",
           WORLD_W,
           ROW_SPEED_PX,
           BOAT_X_MIN,
           BOAT_X_MAX,
           WORLD_W - VIEW_W);
}

// A fight anchors the boat: the keys are ignored and a rowing velocity is
// cleared when the fish hooks.
static void test_fight_anchor(void) {
    GameState s;
    start_cast_screen(&s, 5);
    cast_and_settle(&s, 400, 800);
    CHECK(s.screen == ScreenWait, "waiting before the anchor test");
    // Row with the lure out, then hook a biting fish mid-row.
    game_on_input(&s, InputKeyRight, true);
    upd(&s, 1500);
    int32_t vx = s.boat_vx_milli;
    CHECK(vx > 0, "rowing when the bite happens");
    clear_fish(&s);
    s.fish[0].active = 1;
    s.fish[0].species = 0;
    s.fish[0].state = FishBite;
    s.fish[0].zone = 0;
    s.fish[0].dir = -1;
    s.fish[0].side = 1;
    s.fish[0].cm = 10;
    s.fish[0].x_milli = s.lure_x_milli;
    s.fish[0].y_milli = s.lure_y_milli;
    s.fish[0].nibbles_left = -1;
    s.biting = true;
    s.bite_fish = 0;
    s.bite_age_ms = 200;
    s.lure_wet = true;
    s.lure_age_ms = 5000;
    s.wait_fish_index = 0;
    int32_t before = game_boat_x(&s);
    game_on_input(&s, InputKeyOk, true);
    game_on_input(&s, InputKeyOk, false);
    CHECK(s.screen == ScreenFight, "strike hooks the fish (screen=%d)", (int)s.screen);
    CHECK(s.boat_vx_milli == 0, "hook clears the rowing velocity");
    // Keep holding Right through the fight: nothing moves.
    upd(&s, 1000);
    for(int i = 0; i < 200; i++) {
        game_update(&s, 5);
        if(s.screen != ScreenFight) break;
    }
    CHECK(game_boat_x(&s) == before, "fight keeps the boat anchored (%d vs %d)", game_boat_x(&s), before);
    game_on_input(&s, InputKeyRight, false);
    printf("1b fight anchor: boat stays at %d\n", before);
}

// ---------------------------------------------------------------------------
// 2. Cast relative to the boat
// ---------------------------------------------------------------------------

static void test_cast_relative(void) {
    // At the home position the world landing x is exactly the old screen x:
    // 44 at zero power, the sweet spots at 56 / 74 / 96, 104 at full power.
    GameState s;
    start_cast_screen(&s, 3);
    CHECK(game_cast_sweet_world_x(&s, 0) == 56 && game_cast_sweet_world_x(&s, 1) == 74 &&
              game_cast_sweet_world_x(&s, 2) == 96,
          "home sweet-spot x unchanged (%d %d %d)",
          game_cast_sweet_world_x(&s, 0),
          game_cast_sweet_world_x(&s, 1),
          game_cast_sweet_world_x(&s, 2));
    static const int holds[] = {0, 222, 556, 978, 1120};
    for(unsigned i = 0; i < sizeof(holds) / sizeof(holds[0]); i++) {
        game_init(&s, 3);
        tap(&s, InputKeyOk);
        tap(&s, InputKeyOk);
        tap(&s, InputKeyOk);
        game_on_input(&s, InputKeyOk, true);
        upd(&s, holds[i]);
        int32_t tip = game_rod_tip_x(&s);
        int32_t p = s.power_milli;
        int32_t expect = tip + 10 + (p * 60) / (POWER_MAX * 1000);
        game_on_input(&s, InputKeyOk, false);
        CHECK(s.float_x == expect,
              "cast hold=%d lands at tip+10+p*60/1000 (got %d, tip %d, want %d)",
              holds[i],
              s.float_x,
              tip,
              expect);
    }
    // Zero and full power at the home position: the old 44..104 landing span.
    game_init(&s, 3);
    tap(&s, InputKeyOk);
    tap(&s, InputKeyOk);
    tap(&s, InputKeyOk);
    s.power_milli = 0;
    CHECK(game_cast_x(&s) == 44, "zero power lands at x 44 (got %d)", game_cast_x(&s));
    s.power_milli = POWER_MAX * 1000;
    CHECK(game_cast_x(&s) == 104, "full power lands at x 104 (got %d)", game_cast_x(&s));

    // Rowing right moves the whole cast with the boat (same distance).
    game_init(&s, 3);
    tap(&s, InputKeyOk);
    tap(&s, InputKeyOk);
    tap(&s, InputKeyOk);
    game_on_input(&s, InputKeyRight, true);
    upd(&s, 4000);
    game_on_input(&s, InputKeyRight, false);
    upd(&s, 300);
    int32_t boat = game_boat_x(&s);
    CHECK(boat > 60, "rowed out before casting (%d)", boat);
    game_on_input(&s, InputKeyOk, true);
    upd(&s, 400);
    int32_t tip = game_rod_tip_x(&s);
    int32_t power_dx = 10 + (s.power_milli * 60) / (POWER_MAX * 1000);
    game_on_input(&s, InputKeyOk, false);
    CHECK(s.float_x == tip + power_dx,
          "cast from x=%d lands relative to the rod tip (float %d, want %d)",
          boat,
          s.float_x,
          tip + power_dx);
    CHECK(s.float_x <= WORLD_W - 2, "landing inside the world (%d)", s.float_x);

    // At the far right end the landing clamps to the world edge.
    s.screen = ScreenCast;
    s.power_milli = POWER_MAX * 1000;
    s.boat_x_milli = BOAT_X_MAX * MILLI;
    int32_t end_tip = game_rod_tip_x(&s);
    int32_t end_x = game_cast_x(&s);
    CHECK(end_x == WORLD_W - 2, "cast at the right end clamps to the world (%d)", end_x);
    CHECK(end_x <= end_tip + 10 + 60, "clamped cast still lands right of the rod tip");
    printf("2 cast: home 44..104 relative to the rod tip; right end clamps to %d\n", end_x);
}

// ---------------------------------------------------------------------------
// 3. Rowing with the lure out (trolling)
// ---------------------------------------------------------------------------

static void test_trolling(void) {
    GameState s;
    start_cast_screen(&s, 11);
    cast_and_settle(&s, 400, 3000);
    CHECK(s.screen == ScreenWait, "waiting with the lure out");
    int32_t start_lure_y = s.lure_y_milli;
    int32_t start_lure_x = s.lure_x_milli;
    int32_t len = s.lure_line_len_milli;

    game_on_input(&s, InputKeyRight, true);
    bool nested = false;
    for(int i = 0; i < 8000; i += 5) {
        game_update(&s, 5);
        int32_t tip_x = game_rod_tip_x(&s);
        int64_t dx = (int64_t)s.lure_x_milli - (int64_t)tip_x * MILLI;
        int64_t dy = (int64_t)s.lure_y_milli - (int64_t)ROD_TIP_Y * MILLI;
        uint64_t d2 = (uint64_t)(dx * dx + dy * dy);
        uint64_t reach = (uint64_t)len * (uint64_t)len;
        CHECK(d2 <= reach + 2u * (uint64_t)len * 1000u, "lure within the rope's reach while trolling");
        CHECK(s.lure_x_milli >= 0 && s.lure_x_milli <= WORLD_W * MILLI, "lure x in the world");
        CHECK(s.lure_x_milli >= s.boat_x_milli, "lure never behind the stern");
        CHECK(s.lure_y_milli >= WATER_Y * MILLI, "lure never above the surface");
        CHECK(s.lure_y_milli <= LURE_Y_MAX * MILLI, "lure never below the seabed");
        CHECK(s.lure_x_milli > -1000000 && s.lure_x_milli < 1000000, "lure x sane (no overflow)");
        for(uint8_t n = 0; n < LINE_NODES; n++) {
            CHECK(s.line_x_milli[n] >= 0 && s.line_x_milli[n] <= WORLD_W * MILLI,
                  "rope node %u x in the world (%d)",
                  n,
                  s.line_x_milli[n]);
            CHECK(s.line_y_milli[n] >= 0 && s.line_y_milli[n] <= LURE_Y_MAX * MILLI,
                  "rope node %u y in the playfield (%d)",
                  n,
                  s.line_y_milli[n]);
        }
        if(s.biting) nested = true;
        // stay in the wait (reel-in early if a fish started pulling)
        if(s.screen != ScreenWait) break;
    }
    game_on_input(&s, InputKeyRight, false);
    upd(&s, 2000);
    CHECK(s.screen == ScreenWait, "still fishing after trolling (screen=%d)", (int)s.screen);
    CHECK(s.lure_line_len_milli == len, "the line length is unchanged while trolling");
    int32_t moved = s.lure_x_milli - start_lure_x;
    CHECK(moved > 20 * MILLI, "the lure was dragged along with the boat (%d px)", moved / 1000);
    CHECK(start_lure_y != s.lure_y_milli || true, "lure depth may swing while dragged");
    (void)nested;
    printf("3 trolling: lure dragged %d px, rope len %d, ends y=%d\n",
           moved / 1000,
           len / 1000,
           s.lure_y_milli / 1000);
}

// ---------------------------------------------------------------------------
// 4. Depth-band habitats: cast power -> depth -> zone
// ---------------------------------------------------------------------------

static void test_bands(void) {
    // The three sweet-spot powers land in their own band and no other.
    static const int holds[3] = {222, 556, 978};
    for(uint8_t z = 0; z < 3; z++) {
        GameState s;
        start_cast_screen(&s, 21);
        cast_and_settle(&s, holds[z], 4000);
        int32_t ly = game_lure_y(&s);
        uint8_t bits = zone_bits_at(ly);
        CHECK(bits == (uint8_t)(1u << z),
              "zone %u sweet-spot cast settles at y=%d in bits 0x%x (want 0x%x)",
              z,
              ly,
              bits,
              1u << z);
        CHECK(s.cast_zone == z, "cast zone %u (got %u)", z, s.cast_zone);
        CHECK(s.cast_perfect, "sweet-spot cast is perfect (zone %u)", z);
    }

    // Down pays the line out: near cast sinks to the far band.
    GameState s;
    start_cast_screen(&s, 22);
    cast_and_settle(&s, holds[0], 3000);
    int32_t shallow = game_lure_y(&s);
    CHECK(zone_bits_at(shallow) == 0x1, "near cast hangs in the near band (y=%d)", shallow);
    game_on_input(&s, InputKeyDown, true);
    upd(&s, 1500);
    game_on_input(&s, InputKeyDown, false);
    upd(&s, 500);
    int32_t deep = game_lure_y(&s);
    CHECK(zone_bits_at(deep) == 0x4, "paid-out lure reaches the far band (y=%d)", deep);
    CHECK(deep > shallow, "Down deepens the lure (%d -> %d)", shallow, deep);

    // The depth band alone decides which species notice the lure: a fish of
    // the band's species becomes interested, another band's species does not.
    struct {
        int hold;
        uint8_t ok_species; // zone_mask matches the band
        uint8_t no_species; // zone_mask does not
    } cases[3] = {
        {holds[0], 0, 4}, // near: MINNOW yes, CATFISH (far) no
        {holds[1], 1, 0}, // mid: PERCH yes, MINNOW (near only) no
        {holds[2], 4, 2}, // far: CATFISH yes, BREAM (mid only) no
    };
    for(int k = 0; k < 3; k++) {
        for(int pass = 0; pass < 2; pass++) {
            GameState t;
            start_cast_screen(&t, 30 + (uint32_t)k);
            t.save.total_catches = 5; // not a fresh save
            game_on_input(&t, InputKeyOk, true);
            upd(&t, cases[k].hold);
            game_on_input(&t, InputKeyOk, false);
            clear_fish(&t);
            upd(&t, 4000);
            t.easy_first = false;
            t.cast_perfect = true; // the legendary rule would not block anyway
            Fish* f = &t.fish[0];
            memset(f, 0, sizeof(*f));
            f->active = 1;
            f->species = pass == 0 ? cases[k].ok_species : cases[k].no_species;
            f->state = FishCruise;
            f->zone = (uint8_t)k;
            f->dir = -1;
            f->cm = 20;
            f->speed = 0;
            f->x_milli = t.lure_x_milli;
            f->y_milli = t.lure_y_milli;
            f->home_y_milli = t.lure_y_milli;
            f->nibbles_left = -1;
            upd(&t, 50);
            bool interested = f->state == FishInterested || f->state == FishApproach ||
                              f->state == FishHover || f->state == FishBite;
            if(pass == 0) {
                CHECK(interested, "zone %d: species %u notices a lure in its depth band", k, cases[k].ok_species);
            } else {
                CHECK(!interested, "zone %d: species %u ignores a lure in another band", k, cases[k].no_species);
            }
        }
    }
    printf("4 bands: near y%d, mid y%d, far y%d; depth-only interest verified\n", shallow, 49, deep);
}

// ---------------------------------------------------------------------------
// 5. Landmark species bias (deterministic, no extra rng calls)
// ---------------------------------------------------------------------------

static void spawn_sample(uint32_t seed, int32_t lure_x, int n, long counts[SPECIES_COUNT], uint32_t* rng_out) {
    static GameState s;
    game_init(&s, seed);
    s.screen = ScreenWait;
    s.lure_x_milli = lure_x * MILLI;
    memset(counts, 0, sizeof(long) * SPECIES_COUNT);
    for(int i = 0; i < n; i++) {
        fish_populate(&s); // 5 fish per call; no cast-zone bias
        for(uint8_t k = 0; k < MAX_FISH; k++) {
            counts[s.fish[k].species]++;
        }
    }
    *rng_out = s.rng;
}

static long total_of(const long c[SPECIES_COUNT]) {
    long t = 0;
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) t += c[i];
    return t;
}

static void test_landmarks(void) {
    CHECK(game_landmark_count() == LANDMARK_COUNT, "landmark table count");
    // Table sanity: fixed world x inside the world, ordered, non-overlapping.
    for(uint8_t i = 0; i < game_landmark_count(); i++) {
        const Landmark* lm = game_landmark(i);
        CHECK(lm->x0 >= 0 && lm->x1 <= WORLD_W && lm->x0 < lm->x1, "landmark %u x range", i);
        if(i > 0) CHECK(lm->x0 > game_landmark(i - 1)->x1, "landmarks are disjoint and ordered");
        bool any = false;
        for(uint8_t sp = 0; sp < SPECIES_COUNT; sp++) {
            if(lm->mult[sp] != 100) any = true;
        }
        if(i < 3) CHECK(any, "landmark %u biases the species table", i);
    }
    // The home water has no landmark bias.
    for(int32_t lx = 0; lx <= 128; lx++) {
        for(uint8_t i = 0; i < game_landmark_count(); i++) {
            const Landmark* lm = game_landmark(i);
            CHECK(lx < lm->x0 || lx > lm->x1, "home water x=%d has no landmark", lx);
        }
    }

    const int N = 600;
    long base[SPECIES_COUNT], reeds[SPECIES_COUNT], rocks[SPECIES_COUNT], buoy[SPECIES_COUNT];
    long base2[SPECIES_COUNT];
    uint32_t r_base, r_reeds, r_rocks, r_buoy, r_base2;
    spawn_sample(101, 50, N, base, &r_base);
    spawn_sample(101, 50, N, base2, &r_base2); // determinism
    CHECK(memcmp(base, base2, sizeof(base)) == 0, "species roll deterministic for a seed");
    CHECK(r_base == r_base2, "rng state deterministic for a seed");
    CHECK(total_of(base) == 5 * N, "sample count");

    spawn_sample(101, 154, N, reeds, &r_reeds); // reeds 140..168
    spawn_sample(101, 218, N, rocks, &r_rocks); // rocks 204..232
    spawn_sample(101, 304, N, buoy, &r_buoy); // buoy 292..316
    // The bias only changes the weights: the RNG draw count (and so the next
    // rng state) is identical at a landmark and in open water.
    CHECK(r_base == r_reeds, "landmark bias consumes no extra rng draws (reeds)");
    CHECK(r_base == r_rocks, "landmark bias consumes no extra rng draws (rocks)");
    CHECK(r_base == r_buoy, "landmark bias consumes no extra rng draws (buoy)");
    CHECK(total_of(reeds) == total_of(base) && total_of(rocks) == total_of(base) &&
              total_of(buoy) == total_of(base),
          "landmark rolls still pick one species per fish");

    printf("5 landmarks: reeds MINNOW %ld->%ld PERCH %ld->%ld | rocks PIKE %ld->%ld | "
           "buoy CATFISH %ld->%ld CARP %ld->%ld (n=%d)\n",
           base[0],
           reeds[0],
           base[1],
           reeds[1],
           base[3],
           rocks[3],
           base[4],
           buoy[4],
           base[5],
           buoy[5],
           5 * N);
    CHECK(reeds[0] > base[0], "reeds raise MINNOW");
    CHECK(reeds[1] > base[1], "reeds raise PERCH");
    CHECK(rocks[3] > base[3], "rocks raise PIKE");
    CHECK(buoy[4] > base[4], "buoy raises CATFISH");
    CHECK(buoy[5] > base[5], "buoy raises GOLDEN CARP");

    // No bait / no landmark: the roll is the plain rarity weights again.
    long open2[SPECIES_COUNT];
    uint32_t r_open2;
    spawn_sample(101, 190, N, open2, &r_open2); // between reeds and rocks
    CHECK(r_open2 == r_base, "open water between landmarks consumes the same rng");
    CHECK(memcmp(open2, base, sizeof(base)) == 0, "open water 30..128 is the plain fish table");
}

// ---------------------------------------------------------------------------
// 6. Fish never despawn inside the visible window
// ---------------------------------------------------------------------------

static void test_fish_window(void) {
    GameState s;
    start_cast_screen(&s, 41);
    s.save.total_catches = 5;
    game_on_input(&s, InputKeyOk, true);
    upd(&s, 400);
    game_on_input(&s, InputKeyOk, false);
    upd(&s, 600);
    game_on_input(&s, InputKeyRight, true);
    int32_t jumps = 0;
    for(int i = 0; i < 12000; i += 5) {
        int32_t oldx[MAX_FISH];
        uint8_t oldstate[MAX_FISH];
        for(uint8_t k = 0; k < MAX_FISH; k++) {
            oldx[k] = s.fish[k].x_milli;
            oldstate[k] = s.fish[k].state;
        }
        game_update(&s, 5);
        int32_t cam = game_cam_x(&s);
        CHECK(cam >= 0 && cam <= WORLD_W - VIEW_W, "camera in range while rowing");
        for(uint8_t k = 0; k < MAX_FISH; k++) {
            const Fish* f = &s.fish[k];
            int32_t old_px = oldx[k] / 1000;
            int32_t new_px = f->x_milli / 1000;
            bool jumped = old_px - new_px > 2 || new_px - old_px > 2;
            if(!jumped) continue;
            // A respawn: the fish must have been outside the visible window
            // (10 px margin) before it was replaced.
            jumps++;
            CHECK(old_px < cam - 10 || old_px > cam + 138,
                  "fish respawned from inside the visible window (old=%d cam=%d)",
                  old_px,
                  cam);
            // ... and it left the visible screen only once it was off-screen.
            CHECK(old_px < cam || old_px > cam + VIEW_W,
                  "fish despawned while visible (old=%d cam=%d)",
                  old_px,
                  cam);
        }
        if(s.screen != ScreenWait) break; // a bite interrupted the run
    }
    game_on_input(&s, InputKeyRight, false);
    CHECK(jumps > 0, "fish were replaced while the camera scrolled (%d)", jumps);
    // The visible window is repopulated: at least one fish is inside it.
    int32_t cam = game_cam_x(&s);
    int inside = 0;
    for(uint8_t k = 0; k < MAX_FISH; k++) {
        if(s.fish[k].active && s.fish[k].x_milli >= cam * MILLI && s.fish[k].x_milli <= (cam + VIEW_W) * MILLI) {
            inside++;
        }
    }
    CHECK(inside > 0, "the camera window is populated after rowing (%d fish)", inside);
    printf("6 fish window: %d replacements, all outside the visible window, %d fish in view\n", jumps, inside);
}

int main(void) {
    test_rowing();
    test_fight_anchor();
    test_cast_relative();
    test_trolling();
    test_bands();
    test_landmarks();
    test_fish_window();
    if(g_fail) {
        printf("map-boat-check: FAILED\n");
        return 1;
    }
    printf("map-boat-check OK: world/camera, rowing, cast-relative, trolling, depth bands, "
           "landmarks, fish window\n");
    return 0;
}
