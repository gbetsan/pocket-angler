// Pocket Angler - boat facing / turning / world-end checks (boat-turn).
//
// Build:
//   clang -std=c11 -O1 -g -Wall -Wextra -I src/game -I src/render \
//     -I emu/include tools/boat-turn-check.c src/game/*.c -o /tmp/boat-turn-check
//   /tmp/boat-turn-check
//
// Proves:
//   1. fresh boat_dir = +1; with facing right every cast/rod-tip value is the
//      recorded base b78a30f geometry (44..104 at home, sweet 56/74/96);
//   2. a short opposite tap does not turn the boat; holding the opposite row
//      key >= TURN_FLIP_MS on the cast screen flips facing (+1 <-> -1) and
//      starts the turn splash timer;
//   3. facing left mirrors the rod tip/cast/sweet-spot geometry (rod tip at
//      boat_x - 5, cast lands at tip - (10 + p*60/1000), sweet spots mirrored)
//      and the rendered rod tip matches the simulated rod tip;
//   4. facing left cast + trolling stays in the world, within rope reach,
//      never behind the mirrored stern, and rope/lure nodes stay in bounds;
//   5. casts clamp at both world ends (left-facing left cast >= 0, right-facing
//      right cast <= 382);
//   6. the facing cannot flip while the lure is out (wait / retrieve / fight);
//      rowing right in cast then flips it back;
//   7. the boat reaches BOAT_X_MIN and BOAT_X_MAX with the camera clamped at
//      0 / 256 and the hull/rod inside the 128-px screen (screen x 8..100);
//   8. a full scripted catch is landable facing left at 16 and 33 ms.
#include "game.h"
#include "game_internal.h"
#include "render.h"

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

static void set_boat(GameState* s, int32_t x, int32_t dir) {
    s->boat_x_milli = x * MILLI;
    s->boat_vx_milli = 0;
    s->boat_dir = (int8_t)dir;
    s->turn_hold_ms = 0;
    s->turn_anim_ms = 0;
}

// Cast with hold_ms of OK, clear the tank, let the lure settle.
static void cast_and_settle(GameState* s, int hold_ms, int settle_ms) {
    game_on_input(s, InputKeyOk, true);
    upd(s, hold_ms);
    game_on_input(s, InputKeyOk, false);
    clear_fish(s);
    upd(s, settle_ms);
}

// Put a biting fish on the lure and strike; returns true if the fight started.
static bool force_bite_and_strike(GameState* s) {
    clear_fish(s);
    s->fish[0].active = 1;
    s->fish[0].species = 0;
    s->fish[0].state = FishBite;
    s->fish[0].zone = 0;
    s->fish[0].dir = -1;
    s->fish[0].side = 1;
    s->fish[0].cm = 10;
    s->fish[0].x_milli = s->lure_x_milli;
    s->fish[0].y_milli = s->lure_y_milli;
    s->fish[0].nibbles_left = -1;
    s->biting = true;
    s->bite_fish = 0;
    s->bite_age_ms = 200;
    s->lure_wet = true;
    s->lure_age_ms = 5000;
    s->wait_fish_index = 0;
    game_on_input(s, InputKeyOk, true);
    game_on_input(s, InputKeyOk, false);
    return s->screen == ScreenFight;
}

// ---------------------------------------------------------------------------
// 1. Fresh facing + right-facing geometry identical to base b78a30f
// ---------------------------------------------------------------------------

static void test_fresh_right(void) {
    GameState s;
    game_init(&s, 1);
    CHECK(s.boat_dir == 1, "fresh game faces right (got %d)", (int)s.boat_dir);
    start_cast_screen(&s, 1);
    CHECK(s.boat_dir == 1, "facing stays +1 at the start of a trip");
    CHECK(game_boat_x(&s) == BOAT_X_MIN && game_cam_x(&s) == 0, "home boat/camera");
    CHECK(game_rod_tip_x(&s) == BOAT_X_MIN + 26, "right rod tip at home = 34 (%d)", game_rod_tip_x(&s));

    // Base b78a30f geometry (from prs/map-boat.md / base cast.c).
    CHECK(game_cast_sweet_world_x(&s, 0) == 56 && game_cast_sweet_world_x(&s, 1) == 74 &&
              game_cast_sweet_world_x(&s, 2) == 96,
          "right sweet spots 56/74/96 (%d %d %d)",
          game_cast_sweet_world_x(&s, 0),
          game_cast_sweet_world_x(&s, 1),
          game_cast_sweet_world_x(&s, 2));
    s.power_milli = 0;
    CHECK(game_cast_x(&s) == 44, "right zero power lands 44 (%d)", game_cast_x(&s));
    s.power_milli = POWER_MAX * 1000;
    CHECK(game_cast_x(&s) == 104, "right full power lands 104 (%d)", game_cast_x(&s));
    int32_t powers[] = {0, 100000, 222000, 400000, 556000, 700000, 978000, 1000000};
    for(unsigned i = 0; i < sizeof(powers) / sizeof(powers[0]); i++) {
        s.power_milli = powers[i];
        int32_t tip = game_rod_tip_x(&s);
        int32_t want = tip + 10 + (powers[i] * 60) / (POWER_MAX * 1000);
        CHECK(game_cast_x(&s) == want,
              "right cast geometry p=%d: got %d want %d",
              powers[i],
              game_cast_x(&s),
              want);
        CHECK(game_cast_sweet_world_x(&s, 0) == tip + 22 &&
                  game_cast_sweet_world_x(&s, 1) == tip + 40 &&
                  game_cast_sweet_world_x(&s, 2) == tip + 62,
              "right sweet world x = tip + 22/40/62 at x=%d",
              game_boat_x(&s));
    }

    // The rendered right rod tip matches the simulated rod tip.
    int32_t tx = 0, ty = 0;
    int32_t bx = game_boat_x(&s) - game_cam_x(&s);
    boat_tip_dir(bx, WATER_Y, 0, 1, &tx, &ty);
    CHECK(tx == game_rod_tip_x(&s) - game_cam_x(&s), "right drawn tip == sim tip (%d vs %d)", tx, game_rod_tip_x(&s));
    int32_t ptx = 0, pty = 0;
    boat_tip_pull_dir(bx, WATER_Y, 1000, 1, &ptx, &pty);
    boat_tip_pull_dir(bx, WATER_Y, 1000, 1, &ptx, &pty);
    CHECK(ptx == bx - 1, "right full-pull tip is base_x - 1 (%d)", ptx);
    printf("1 fresh/right: dir=+1, home cast 44..104, sweet 56/74/96 (base geometry)\n");
}

// ---------------------------------------------------------------------------
// 2. Turning: threshold, short taps, flip back
// ---------------------------------------------------------------------------

static void test_turning(void) {
    GameState s;
    start_cast_screen(&s, 2);
    set_boat(&s, 120, 1);

    // A tiny tap on the opposite key does not turn the boat.
    game_on_input(&s, InputKeyLeft, true);
    upd(&s, 80); // < TURN_FLIP_MS
    game_on_input(&s, InputKeyLeft, false);
    CHECK(s.boat_dir == 1, "short left tap does not flip facing (dir=%d)", (int)s.boat_dir);
    upd(&s, 300);

    // Holding the opposite key past the threshold flips it.
    game_on_input(&s, InputKeyLeft, true);
    upd(&s, TURN_FLIP_MS - 10);
    CHECK(s.boat_dir == 1, "not flipped before TURN_FLIP_MS (%d ms)", TURN_FLIP_MS);
    upd(&s, 20);
    CHECK(s.boat_dir == -1, "holding left >= TURN_FLIP_MS flips facing to -1 (dir=%d)", (int)s.boat_dir);
    CHECK(s.turn_anim_ms > 0, "turn splash timer started");
    game_on_input(&s, InputKeyLeft, false);
    upd(&s, TURN_ANIM_MS + 100);
    CHECK(s.turn_anim_ms == 0, "turn splash timer expires");

    // Holding right on the cast screen while facing left flips back.
    game_on_input(&s, InputKeyRight, true);
    upd(&s, 60);
    CHECK(s.boat_dir == -1, "short right tap does not flip back");
    upd(&s, TURN_FLIP_MS);
    CHECK(s.boat_dir == 1, "holding right >= TURN_FLIP_MS flips facing back to +1 (dir=%d)", (int)s.boat_dir);
    game_on_input(&s, InputKeyRight, false);
    printf("2 turning: tap<150ms no flip, >=150ms flip, flip back on right\n");
}

// ---------------------------------------------------------------------------
// 3. Facing-left geometry
// ---------------------------------------------------------------------------

static void test_left_geometry(void) {
    GameState s;
    start_cast_screen(&s, 3);
    set_boat(&s, 200, -1);
    CHECK(game_rod_tip_x(&s) == 200 + ROD_TIP_OFF_LEFT, "left rod tip = boat_x - 5 (%d)", game_rod_tip_x(&s));
    int32_t tip = game_rod_tip_x(&s);
    CHECK(tip == 195, "left tip at x=200 is 195");

    static const int32_t powers[] = {0, 222000, 400000, 556000, 978000, 1000000};
    for(unsigned i = 0; i < sizeof(powers) / sizeof(powers[0]); i++) {
        s.power_milli = powers[i];
        int32_t dist = 10 + (powers[i] * 60) / (POWER_MAX * 1000);
        int32_t want = tip - dist;
        if(want < 0) want = 0;
        CHECK(game_cast_x(&s) == want,
              "left cast geometry p=%d: got %d want %d",
              powers[i],
              game_cast_x(&s),
              want);
    }
    // Sweet spots mirror around the rod tip.
    CHECK(game_cast_sweet_world_x(&s, 0) == tip - 22 &&
              game_cast_sweet_world_x(&s, 1) == tip - 40 &&
              game_cast_sweet_world_x(&s, 2) == tip - 62,
          "left sweet spots mirror (%d %d %d)",
          game_cast_sweet_world_x(&s, 0),
          game_cast_sweet_world_x(&s, 1),
          game_cast_sweet_world_x(&s, 2));
    // game_cast_sweet_x (the offset accessor) is still the positive distance.
    CHECK(game_cast_sweet_x(0) == 22 && game_cast_sweet_x(1) == 40 && game_cast_sweet_x(2) == 62,
          "sweet offset accessor unchanged");

    // The drawn rod tip is the mirrored tip and matches the simulation.
    int32_t cam = game_cam_x(&s);
    int32_t bx = game_boat_x(&s) - cam;
    int32_t tx = 0, ty = 0;
    boat_tip_dir(bx, WATER_Y, 0, -1, &tx, &ty);
    CHECK(tx == game_rod_tip_x(&s) - cam,
          "left drawn tip == sim tip (%d vs %d, cam %d)",
          tx,
          game_rod_tip_x(&s) - cam,
          cam);
    CHECK(tx == bx - 5, "left drawn tip is base_x - 5 (%d)", tx);
    // pull pose mirrored: at full pull the tip lands at base_x + 22 (mirror of -1).
    int32_t ptx = 0, pty = 0;
    boat_tip_pull_dir(bx, WATER_Y, 1000, -1, &ptx, &pty);
    CHECK(ptx == bx + 22, "left full-pull tip is mirrored base_x + 22 (%d)", ptx);
    printf("3 left geometry: tip boat_x-5, cast tip-(10+p*60/1000), sweet -22/-40/-62\n");
}

// ---------------------------------------------------------------------------
// 4. Left-facing cast, lure/rope/trolling bounds
// ---------------------------------------------------------------------------

static void test_left_trolling(void) {
    GameState s;
    start_cast_screen(&s, 11);
    set_boat(&s, 250, -1);
    int32_t tip_at_cast = game_rod_tip_x(&s);
    // create a cast at a known power
    game_on_input(&s, InputKeyOk, true);
    upd(&s, 400);
    int32_t p = s.power_milli;
    game_on_input(&s, InputKeyOk, false);
    int32_t want = tip_at_cast - (10 + (p * 60) / (POWER_MAX * 1000));
    CHECK(s.float_x == want, "left locked cast x (%d vs %d)", s.float_x, want);
    clear_fish(&s);
    upd(&s, 3000);
    CHECK(s.screen == ScreenWait, "waiting facing left");
    CHECK(s.boat_dir == -1, "facing stays -1 with the lure out");
    int32_t len = s.lure_line_len_milli;
    int32_t start_lure_x = s.lure_x_milli;
    CHECK(s.lure_x_milli >= 0 && s.lure_x_milli <= WORLD_W * MILLI, "left lure in the world (%d)", s.lure_x_milli);
    CHECK(s.lure_y_milli >= WATER_Y * MILLI && s.lure_y_milli <= LURE_Y_MAX * MILLI,
          "left lure in the water column (%d)",
          s.lure_y_milli);

    // Row left (the boat backs toward the lure and then drags it behind the
    // mirrored stern on the right).
    game_on_input(&s, InputKeyLeft, true);
    for(int i = 0; i < 9000; i += 5) {
        game_update(&s, 5);
        int32_t ttip = game_rod_tip_x(&s);
        int64_t dx = (int64_t)s.lure_x_milli - (int64_t)ttip * MILLI;
        int64_t dy = (int64_t)s.lure_y_milli - (int64_t)ROD_TIP_Y * MILLI;
        uint64_t d2 = (uint64_t)(dx * dx + dy * dy);
        uint64_t reach = (uint64_t)len * (uint64_t)len;
        CHECK(d2 <= reach + 2u * (uint64_t)len * 1000u, "lure within the rope's reach while trolling left");
        CHECK(s.lure_x_milli >= 0 && s.lure_x_milli <= WORLD_W * MILLI, "lure x in the world");
        CHECK(s.lure_x_milli <= s.boat_x_milli + 20000, "lure never behind the left-facing stern");
        CHECK(s.lure_y_milli >= WATER_Y * MILLI && s.lure_y_milli <= LURE_Y_MAX * MILLI,
              "lure inside the water column (trolling left)");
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
        if(s.screen != ScreenWait) break;
        if(s.boat_x_milli <= BOAT_X_MIN * MILLI) break; // reached the left end
    }
    game_on_input(&s, InputKeyLeft, false);
    upd(&s, 2000);
    CHECK(s.lure_line_len_milli == len, "line length unchanged while trolling left");
    CHECK(s.lure_x_milli != start_lure_x, "the lure was dragged while trolling left");
    CHECK(s.boat_dir == -1, "facing stayed -1 during the left troll");
    printf("4 left cast/troll: cast %d, lure dragged %d px, rope len %d\n",
           want,
           (s.lure_x_milli - start_lure_x) / 1000,
           len / 1000);
}

// ---------------------------------------------------------------------------
// 5. World clamps at both ends with the matching facing
// ---------------------------------------------------------------------------

static void test_world_clamps(void) {
    GameState s;
    // Left end, facing left: every cast clamps to >= 0 (0 here).
    start_cast_screen(&s, 21);
    set_boat(&s, BOAT_X_MIN, -1);
    s.power_milli = 0;
    CHECK(game_cast_x(&s) == 0, "left end left-facing zero power clamps to 0 (%d)", game_cast_x(&s));
    s.power_milli = POWER_MAX * 1000;
    CHECK(game_cast_x(&s) == 0, "left end left-facing full power clamps to 0 (%d)", game_cast_x(&s));
    for(uint8_t z = 0; z < 3; z++) {
        CHECK(game_cast_sweet_world_x(&s, z) == 0, "left end sweet %u clamps to 0 (%d)", z, game_cast_sweet_world_x(&s, z));
    }
    // Lock a real cast there and let it settle: lure/rope stay in the world.
    cast_and_settle(&s, 600, 3000);
    CHECK(s.float_x == 0, "left end cast lands at 0 (%d)", s.float_x);
    CHECK(s.lure_x_milli >= 0 && s.lure_x_milli <= WORLD_W * MILLI, "left end lure in world");
    for(uint8_t n = 0; n < LINE_NODES; n++) {
        CHECK(s.line_x_milli[n] >= 0 && s.line_x_milli[n] <= WORLD_W * MILLI,
              "left end rope node %u x in world",
              n);
    }

    // Right end, facing right: cast clamps to WORLD_W - 2 = 382.
    GameState r;
    start_cast_screen(&r, 22);
    set_boat(&r, BOAT_X_MAX, 1);
    r.power_milli = POWER_MAX * 1000;
    CHECK(game_cast_x(&r) == WORLD_W - 2, "right end full power clamps to 382 (%d)", game_cast_x(&r));
    cast_and_settle(&r, 600, 3000);
    CHECK(r.float_x == WORLD_W - 2, "right end cast lands at 382 (%d)", r.float_x);
    CHECK(r.lure_x_milli >= 0 && r.lure_x_milli <= WORLD_W * MILLI, "right end lure in world");
    for(uint8_t n = 0; n < LINE_NODES; n++) {
        CHECK(r.line_x_milli[n] >= 0 && r.line_x_milli[n] <= WORLD_W * MILLI,
              "right end rope node %u x in world (%d)",
              n,
              r.line_x_milli[n]);
    }
    // Right end facing left is the mirrored geometry (still inside the world).
    set_boat(&r, BOAT_X_MAX, -1);
    r.power_milli = POWER_MAX * 1000;
    int32_t lx = game_cast_x(&r);
    CHECK(lx >= 0 && lx <= WORLD_W - 2, "right end left-facing cast in world (%d)", lx);
    CHECK(lx == game_rod_tip_x(&r) - 70, "right end left-facing cast = tip - 70 (%d)", lx);
    printf("5 clamps: left end facing left -> 0..0, right end facing right -> 382\n");
}

// ---------------------------------------------------------------------------
// 6. Facing locked while the lure is out (wait / retrieve / fight)
// ---------------------------------------------------------------------------

static void test_facing_locked(void) {
    GameState s;
    start_cast_screen(&s, 31);
    set_boat(&s, 250, -1);
    cast_and_settle(&s, 400, 2000);
    CHECK(s.screen == ScreenWait && s.boat_dir == -1, "waiting with a left cast");

    // Hold Right (opposite of the facing) while the lure is out: the boat rows
    // right, backing up, but does not turn.
    game_on_input(&s, InputKeyRight, true);
    int32_t x0 = game_boat_x(&s);
    upd(&s, 1500);
    CHECK(s.boat_dir == -1, "facing cannot flip in the wait (dir=%d)", (int)s.boat_dir);
    CHECK(game_boat_x(&s) > x0, "the boat still rows right while facing left (%d -> %d)", x0, game_boat_x(&s));

    // Enter the retrieve (early reel-in) with the key still held: still locked.
    s.biting = false;
    s.nibble_window_ms = 0;
    clear_fish(&s);
    game_on_input(&s, InputKeyOk, true);
    game_on_input(&s, InputKeyOk, false);
    CHECK(s.screen == ScreenRetrieve, "early reel enters the retrieve");
    upd(&s, 1000);
    CHECK(s.boat_dir == -1, "facing cannot flip in the retrieve (dir=%d)", (int)s.boat_dir);
    game_on_input(&s, InputKeyRight, false);

    // Hook a fish and check the fight keeps the facing and ignores rowing.
    GameState f;
    start_cast_screen(&f, 32);
    set_boat(&f, 250, -1);
    cast_and_settle(&f, 400, 2000);
    CHECK(force_bite_and_strike(&f), "bite + strike starts a fight facing left");
    int32_t dir0 = f.boat_dir;
    CHECK(dir0 == -1, "fight inherits the left cast facing");
    int32_t bx = game_boat_x(&f);
    game_on_input(&f, InputKeyRight, true);
    upd(&f, 1500);
    CHECK(f.boat_dir == -1, "facing does not change in a fight (dir=%d)", (int)f.boat_dir);
    CHECK(game_boat_x(&f) == bx, "fight keeps the boat anchored (%d vs %d)", game_boat_x(&f), bx);
    game_on_input(&f, InputKeyRight, false);
    f.screen = ScreenResult; // leave the fight

    // Resolve the retrieve back to the cast screen and flip back with Right.
    GameState c;
    start_cast_screen(&c, 33);
    set_boat(&c, 250, -1);
    cast_and_settle(&c, 400, 1500);
    CHECK(c.screen == ScreenWait && c.boat_dir == -1, "cast ready to reel");
    clear_fish(&c);
    game_on_input(&c, InputKeyOk, true);
    game_on_input(&c, InputKeyOk, false);
    CHECK(c.screen == ScreenRetrieve, "reel started");
    game_on_input(&c, InputKeyOk, true); // hold OK to reel to the rod
    for(int i = 0; i < 4000 && c.screen == ScreenRetrieve; i++) game_update(&c, 5);
    game_on_input(&c, InputKeyOk, false);
    CHECK(c.screen == ScreenCast, "reeled back to the cast screen (screen=%d)", (int)c.screen);
    CHECK(c.boat_dir == -1, "facing is still left on the next cast screen");
    game_on_input(&c, InputKeyRight, true);
    upd(&c, TURN_FLIP_MS + 20);
    game_on_input(&c, InputKeyRight, false);
    CHECK(c.boat_dir == 1, "on the free rod, rowing right flips facing back to +1 (dir=%d)", (int)c.boat_dir);
    printf("6 lock: wait/retrieve/fight keep the cast facing; flips back only on ScreenCast\n");
}

// ---------------------------------------------------------------------------
// 7. Both world ends, camera clamped, boat on screen
// ---------------------------------------------------------------------------

static void check_on_screen(const GameState* s, const char* where) {
    int32_t cam = game_cam_x(s);
    int32_t bx = game_boat_x(s) - cam;
    int32_t dir = s->boat_dir < 0 ? -1 : 1;
    CHECK(bx >= 8 && bx <= 100, "%s: boat screen x in [8,100] (%d)", where, bx);
    // Hull sprite drawn at bx-1..bx+22 and both rod tips stay in 0..127.
    CHECK(bx - 1 >= 0 && bx + 22 <= SCREEN_W - 1, "%s: hull inside the screen (%d..%d)", where, bx - 1, bx + 22);
    int32_t tx = 0, ty = 0;
    boat_tip_dir(bx, WATER_Y, 0, dir, &tx, &ty);
    CHECK(tx >= 0 && tx <= SCREEN_W - 1, "%s: drawn rod tip inside the screen (%d)", where, tx);
    int32_t ptx = 0, pty = 0;
    boat_tip_pull_dir(bx, WATER_Y, 1000, dir, &ptx, &pty);
    CHECK(ptx >= 0 && ptx <= SCREEN_W - 1, "%s: drawn pull tip inside the screen (%d)", where, ptx);
    CHECK(game_rod_tip_x(s) - cam == tx, "%s: sim rod tip == drawn tip (%d vs %d)", where, game_rod_tip_x(s) - cam, tx);
}

static void test_world_ends(void) {
    GameState s;
    start_cast_screen(&s, 41);
    set_boat(&s, BOAT_X_MIN, 1);
    check_on_screen(&s, "left end right-facing");

    // Row right all the way: camera follows then clamps at 256, boat rides to 356.
    game_on_input(&s, InputKeyRight, true);
    for(int i = 0; i < 30000; i += 5) {
        game_update(&s, 5);
        int32_t cam = game_cam_x(&s);
        int32_t b = game_boat_x(&s);
        CHECK(cam >= 0 && cam <= WORLD_W - VIEW_W, "camera in range");
        CHECK(b >= BOAT_X_MIN && b <= BOAT_X_MAX, "boat in range");
        CHECK(b - cam >= 8 && b - cam <= 100, "boat screen x in [8,100] while rowing right (%d)", b - cam);
        if(s.boat_dir != 1) break;
    }
    game_on_input(&s, InputKeyRight, false);
    upd(&s, 400);
    CHECK(game_boat_x(&s) == BOAT_X_MAX, "boat reaches BOAT_X_MAX (%d)", game_boat_x(&s));
    CHECK(game_cam_x(&s) == WORLD_W - VIEW_W, "camera clamps at 256 (%d)", game_cam_x(&s));
    CHECK(game_boat_x(&s) - game_cam_x(&s) == 100, "boat rides to screen x 100 (%d)", game_boat_x(&s) - game_cam_x(&s));
    CHECK(s.boat_dir == 1, "facing stays right at the right end");
    check_on_screen(&s, "right end right-facing");

    // Row left all the way: the boat turns (cast screen), reaches 8, camera 0.
    game_on_input(&s, InputKeyLeft, true);
    for(int i = 0; i < 30000; i += 5) {
        game_update(&s, 5);
        int32_t b = game_boat_x(&s);
        int32_t cam = game_cam_x(&s);
        CHECK(b - cam >= 8 && b - cam <= 100, "boat screen x in [8,100] while rowing left (%d)", b - cam);
        if(b == BOAT_X_MIN && s.boat_dir == -1) break;
    }
    game_on_input(&s, InputKeyLeft, false);
    upd(&s, 400);
    CHECK(game_boat_x(&s) == BOAT_X_MIN, "boat reaches BOAT_X_MIN (%d)", game_boat_x(&s));
    CHECK(game_cam_x(&s) == 0, "camera clamps at 0 (%d)", game_cam_x(&s));
    CHECK(game_boat_x(&s) - game_cam_x(&s) == 8, "boat at screen x 8 (%d)", game_boat_x(&s) - game_cam_x(&s));
    CHECK(s.boat_dir == -1, "boat is facing left at the left end (dir=%d)", (int)s.boat_dir);
    check_on_screen(&s, "left end left-facing");
    printf("7 ends: boat 8..356, cam 0..256, screen x 8..100, hull/rod on screen\n");
}

// ---------------------------------------------------------------------------
// 8. Full scripted catch facing left at 16 and 33 ms
// ---------------------------------------------------------------------------

static bool play_left_catch(int frame_ms, uint32_t seed) {
    GameState s;
    start_cast_screen(&s, seed);
    // Right end, facing left: the camera is clamped at 256, so the left cast
    // lands in the visible window and in the fish population's reach.
    set_boat(&s, BOAT_X_MAX, -1);
    int32_t face = s.boat_dir;

    game_on_input(&s, InputKeyOk, true);
    int t = 0;
    while(t < 450) {
        game_update(&s, (uint32_t)frame_ms);
        t += frame_ms;
    }
    game_on_input(&s, InputKeyOk, false);
    CHECK(s.boat_dir == face, "facing stays left through the cast");

    // Wait for the bite (fresh save = easy first catch).
    bool struck = false;
    for(t = 0; t < 90000 && s.screen == ScreenWait; t += frame_ms) {
        CHECK(s.boat_dir == face, "facing stays left in the wait");
        if(s.biting && s.bite_age_ms >= 120) {
            game_on_input(&s, InputKeyOk, true);
            game_on_input(&s, InputKeyOk, false);
            struck = true;
            break;
        }
        game_update(&s, (uint32_t)frame_ms);
    }
    if(!struck || s.screen != ScreenFight) return false;
    CHECK(s.boat_dir == face, "facing stays left at the hook");

    // Fight: human-like pulse (hold while calm and below 520).
    for(t = 0; t < 120000 && s.screen == ScreenFight; t += frame_ms) {
        int tens = game_tension(&s);
        bool want = !s.bursting && tens < 520;
        game_on_input(&s, InputKeyOk, want);
        game_update(&s, (uint32_t)frame_ms);
    }
    game_on_input(&s, InputKeyOk, false);
    CHECK(s.boat_dir == face, "facing stays left through the fight");
    return s.screen == ScreenResult && s.result_kind == ResultCaught;
}

static void test_left_catch(void) {
    static const int frames[2] = {16, 33};
    for(int i = 0; i < 2; i++) {
        bool landed = false;
        for(uint32_t seed = 1; seed <= 20 && !landed; seed++) {
            landed = play_left_catch(frames[i], seed);
        }
        CHECK(landed, "full scripted catch landable facing left at %d ms", frames[i]);
    }
    printf("8 catch: full cast->bite->strike->fight->land facing left at 16 and 33 ms\n");
}

int main(void) {
    test_fresh_right();
    test_turning();
    test_left_geometry();
    test_left_trolling();
    test_world_clamps();
    test_facing_locked();
    test_world_ends();
    test_left_catch();
    if(g_fail) {
        printf("boat-turn-check: FAILED\n");
        return 1;
    }
    printf("boat-turn-check OK: facing, turn threshold, left geometry, trolling, clamps, lock, ends, catch\n");
    return 0;
}