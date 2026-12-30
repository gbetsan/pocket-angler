// Pocket Angler - shared drawing primitives: play top bar, sky, water column,
// seabed, boat + rod pose, lure / ripple / badge, fish sprites and the fish
// population, line sag and the tension gauge.

#include "game.h"
#include "render_bar_art.h"
#include "render_internal.h"
#include "sprites.h"

#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Play top bar (rows 0..6): trip pager, cast meter / icon + pips, star badge,
// 3x5 outlined coin count.
// ---------------------------------------------------------------------------

static void dot_col(Canvas* c, int x, int y, Color col) {
    if(x < 0 || x > 127 || y < 0 || y > 63) return;
    canvas_set_color(c, col);
    canvas_draw_dot(c, x, y);
}

// 5x5 ink origin (x5, y5) -> 7x7 auto-outlined sprite at (x5-1, y5-1).
static void bar_icon7(Canvas* c, const uint8_t* ink, const uint8_t* mask, int x5, int y5) {
    for(int r = 0; r < 7; r++) {
        for(int k = 0; k < 7; k++) {
            if(!(mask[r] & (1u << k))) continue;
            bool inked = (ink[r] & (1u << k)) != 0;
            dot_col(c, x5 - 1 + k, y5 - 1 + r, inked ? ColorBlack : ColorWhite);
        }
    }
}

// 50% checker inside (x,y,w,h), absolute parity.
static void bar_checker(Canvas* c, int x, int y, int w, int h) {
    for(int r = 0; r < h; r++) {
        for(int k = 0; k < w; k++) {
            if((((x + k) + (y + r)) & 1) == 0) {
                dot_col(c, x + k, y + r, ColorBlack);
            }
        }
    }
}

// 7x7 sweet / perfect star badge: CHK50 pad at x=81 + outlined star on top.
static void bar_star_badge(Canvas* c, int x) {
    bar_checker(c, x, 0, 7, 7);
    bar_icon7(c, ICON7_STAR_INK, ICON7_STAR_MASK, x + 1, 1); // ink star x+1..x+5, rows 1..5
}

static uint8_t bar_font3_index(char ch) {
    if(ch >= '0' && ch <= '9') return (uint8_t)(ch - '0');
    if(ch == 'K') return 10;
    if(ch == 'M') return 11;
    return 12; // '+'
}

// 3x5 outlined text: white 1-px halo, then ink; 4 px advance, rows 1..5.
static void bar_text3(Canvas* c, const char* s, int x, int y) {
    int n = (int)strlen(s);
    for(int i = 0; i < n; i++) {
        uint16_t g = FONT3_SUBSET[bar_font3_index(s[i])];
        for(int r = 0; r < 5; r++) {
            for(int k = 0; k < 3; k++) {
                if(!(g & (1u << (r * 3 + k)))) continue;
                for(int dr = -1; dr <= 1; dr++) {
                    for(int dk = -1; dk <= 1; dk++) {
                        dot_col(c, x + i * 4 + k + dk, y + r + dr, ColorWhite);
                    }
                }
            }
        }
    }
    for(int i = 0; i < n; i++) {
        uint16_t g = FONT3_SUBSET[bar_font3_index(s[i])];
        for(int r = 0; r < 5; r++) {
            for(int k = 0; k < 3; k++) {
                if(g & (1u << (r * 3 + k))) {
                    dot_col(c, x + i * 4 + k, y + r, ColorBlack);
                }
            }
        }
    }
}

static void bar_coins(Canvas* c, uint32_t coins) {
    char buf[12];
    if(coins < 10000u) {
        snprintf(buf, sizeof(buf), "%lu", (unsigned long)coins);
    } else if(coins < 1000000u) {
        snprintf(buf, sizeof(buf), "%luK", (unsigned long)(coins / 1000u));
    } else {
        snprintf(buf, sizeof(buf), "1M+");
    }
    int w = (int)strlen(buf) * 4 - 1;
    int x0 = 124 - w;
    bar_icon7(c, ICON7_COIN_INK, ICON7_COIN_MASK, x0 - 7, 1);
    bar_text3(c, buf, x0, 1);
}

// 3x5 pips: 0 hollow, 1 solid, 2 checker partial (reel in-progress half-pip).
static void bar_pip(Canvas* c, int x, int state) {
    if(state == 1) {
        canvas_set_color(c, ColorBlack);
        canvas_draw_box(c, x, 1, 3, 5);
    } else if(state == 2) {
        bar_checker(c, x, 1, 3, 5);
    } else {
        canvas_set_color(c, ColorBlack);
        canvas_draw_frame(c, x, 1, 3, 5);
    }
}

// Cast strength, Option A: 19-px hairline (x=60..78), sweet ticks, 1x5 cursor.
static void bar_cast_meter(Canvas* c, const GameState* state) {
    int32_t p = game_power(state);
    canvas_set_color(c, ColorBlack);
    canvas_draw_line(c, 60, 3, 65, 3); // near
    canvas_draw_line(c, 67, 3, 71, 3); // mid   (gaps at 66 and 72 = 334 / 667)
    canvas_draw_line(c, 73, 3, 78, 3); // far
    static const uint8_t SWEET_X[3] = {64, 69, 76};
    for(uint8_t i = 0; i < 3; i++) {
        canvas_draw_line(c, SWEET_X[i], 2, SWEET_X[i], 4);
    }
    if(state->cast_charging || p > 0) {
        int32_t cx = 60 + (p * 18 + 500) / 1000;
        canvas_draw_line(c, cx, 1, cx, 5);
    }
}

// Rows 0..6: call from draw_cast / draw_wait / draw_fight / draw_retrieve.
void draw_play_bar(Canvas* canvas, const GameState* state) {
    uint8_t cur = game_cast_number(state);
    bool pop = state->screen == ScreenWait && state->lure_age_ms < 120;
    canvas_set_color(canvas, ColorBlack);
    for(uint8_t i = 1; i <= TRIP_CASTS; i++) {
        int32_t x = 4 + (int32_t)(i - 1) * 7;
        if(i == cur) {
            canvas_draw_box(canvas, x, 1, 4, 4);
        } else {
            canvas_draw_box(canvas, x + 1, 2, 2, 2);
        }
    }
    if(pop) {
        int32_t x = 4 + (int32_t)(cur - 1) * 7;
        canvas_draw_frame(canvas, x - 1, 0, 6, 6);
    }
    switch(state->screen) {
    case ScreenCast: {
        bar_cast_meter(canvas, state);
        if(state->cast_charging && game_cast_sweet(state) &&
           ((state->now_ms / 140u) % 2u) == 0) {
            bar_star_badge(canvas, 81);
        }
        break;
    }
    case ScreenRetrieve: {
        int32_t lit_f = game_reel_progress(state) * 5; // thousandths of a pip
        bar_icon7(canvas, ICON7_REEL_INK, ICON7_REEL_MASK, 53, 1);
        for(int i = 0; i < 5; i++) {
            int st = 0;
            if(lit_f >= (i + 1) * 1000) {
                st = 1;
            } else if(lit_f > i * 1000 && (lit_f - i * 1000) >= 500) {
                st = 2;
            }
            bar_pip(canvas, 60 + i * 4, st);
        }
        break;
    }
    default: { // ScreenWait, ScreenFight
        bar_icon7(canvas, ICON7_BAIT_INK, ICON7_BAIT_MASK, 53, 1);
        int lit = state->save.bait_charges;
        for(int i = 0; i < 5; i++) {
            bar_pip(canvas, 60 + i * 4, i < lit ? 1 : 0);
        }
        if(state->cast_perfect) bar_star_badge(canvas, 81);
        break;
    }
    }
    bar_coins(canvas, state->save.coins);
}

// 4x4 Bayer threshold matrix (0..15) for 1-bit dithers.
static const uint8_t BAYER4[16] = {
    0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

// 32-step integer sine (-16..16), avoids pulling libm into the renderer.
static const int8_t WAVE_SIN[32] = {
    0, 3, 6, 9, 12, 14, 15, 16, 16, 16, 15, 14, 12, 9, 6, 3,
    0, -3, -6, -9, -12, -14, -15, -16, -16, -16, -15, -14, -12, -9, -6, -3};

static int32_t wave_sin(int32_t phase) {
    return WAVE_SIN[phase & 31];
}

static bool bayer_hit(int32_t x, int32_t y, int32_t level) {
    return (int32_t)BAYER4[((y & 3) << 2) | (x & 3)] < level;
}

// Cloud shape: union of five puffs, ~16 px wide and rows y-2..y+5.
static bool cloud_hit(int32_t dx, int32_t dy) {
    static const int8_t PUFFS[5][3] = {
        {-6, 1, 2}, {-3, 1, 2}, {1, 1, 3}, {4, 1, 2}, {0, 2, 3}};
    for(int i = 0; i < 5; i++) {
        int32_t ddx = dx - PUFFS[i][0];
        int32_t ddy = dy - PUFFS[i][1];
        int32_t r = PUFFS[i][2];
        if(ddx * ddx + ddy * ddy <= r * r) return true;
    }
    return false;
}

// Far cloud: Bayer-dithered puff that lets the sky show through.
void draw_cloud(Canvas* canvas, int32_t x, int32_t y) {
    canvas_set_color(canvas, ColorBlack);
    for(int32_t dy = -2; dy <= 5; dy++) {
        for(int32_t dx = -8; dx <= 7; dx++) {
            if(!cloud_hit(dx, dy)) continue;
            if(bayer_hit(x + dx, y + dy, 6)) {
                canvas_draw_dot(canvas, x + dx, y + dy);
            }
        }
    }
}

// Near cloud: paper-filled with a 1-px ink edge, occluding the far layer.
void draw_cloud_near(Canvas* canvas, int32_t x, int32_t y) {
    for(int32_t dy = -2; dy <= 5; dy++) {
        for(int32_t dx = -8; dx <= 7; dx++) {
            if(!cloud_hit(dx, dy)) continue;
            bool edge = !cloud_hit(dx + 1, dy) || !cloud_hit(dx - 1, dy) ||
                        !cloud_hit(dx, dy + 1) || !cloud_hit(dx, dy - 1);
            canvas_set_color(canvas, edge ? ColorBlack : ColorWhite);
            canvas_draw_dot(canvas, x + dx, y + dy);
        }
    }
}

// Two-layer sky: slow dithered far clouds + faster outlined near clouds.
void draw_sky_clouds(Canvas* canvas, const GameState* state) {
    int32_t far_x = 44 + (int32_t)((state->now_ms / 400u) % 150u);
    int32_t near_x = 20 + (int32_t)((state->now_ms / 150u) % 170u);
    draw_cloud(canvas, far_x, 10);
    draw_cloud_near(canvas, near_x, 9);
}

// Animated waterline with drifting foam caps, plus a few sparse wave dashes:
// the column stays open so fish underneath are clearly visible.
void draw_water(Canvas* canvas, const GameState* state, int32_t water_y, int32_t max_y) {
    canvas_set_color(canvas, ColorBlack);
    int32_t t = (int32_t)(state->now_ms / 120u);
    for(int32_t x = 0; x < SCREEN_W; x++) {
        int32_t wave_y =
            water_y + wave_sin((x * 5) / 8 + t) / 12 + wave_sin((x * 3) / 2 - t) / 32;
        canvas_draw_dot(canvas, x, wave_y);
        // Foam gathers on the crests: a short dither cap below, spray above.
        int32_t f = wave_sin((x * 9) / 8 - t * 2) + wave_sin((x * 3) / 8 + t);
        if(f > 14) {
            for(int32_t k = 0; k < 2; k++) {
                if(bayer_hit(x, wave_y + 1 + k, 9 - k * 3)) {
                    canvas_draw_dot(canvas, x, wave_y + 1 + k);
                }
            }
            if(f > 23 && ((x + t) & 3) == 0) {
                canvas_draw_dot(canvas, x, wave_y - 1);
            }
        } else if(f > 9 && bayer_hit(x, wave_y + 1, 3)) {
            canvas_draw_dot(canvas, x, wave_y + 1);
        }
    }
    for(int32_t row = 0; row < 4; row++) {
        int32_t y = water_y + 8 + row * 7;
        if(y > max_y) break;
        int32_t phase = (int32_t)((state->now_ms / (uint32_t)(170 + row * 80)) % 36u);
        for(int32_t x = -36; x < SCREEN_W; x += 36) {
            int32_t x0 = x + 36 - phase;
            int32_t x1 = x0 + 5 + row;
            if(x1 < 0 || x0 > SCREEN_W) continue;
            if(x0 < 0) x0 = 0;
            if(x1 > SCREEN_W - 1) x1 = SCREEN_W - 1;
            canvas_draw_line(canvas, x0, y, x1, y);
        }
    }
}

// Seabed strip: a line plus a few rocks, speckles and swaying seaweed.
void draw_seabed(Canvas* canvas, const GameState* state, int32_t seabed_y) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_line(canvas, 0, seabed_y, SCREEN_W - 1, seabed_y);
    for(int32_t x = 4; x < SCREEN_W; x += 9) {
        canvas_draw_dot(canvas, x, seabed_y + 2);
        canvas_draw_dot(canvas, x + 4, seabed_y + 3);
    }
    canvas_draw_box(canvas, 22, seabed_y + 1, 4, 2);
    canvas_draw_box(canvas, 96, seabed_y + 2, 5, 2);

    int32_t sway = (int32_t)((state->now_ms / 500u) % 2u);
    canvas_draw_line(canvas, 60 + sway, seabed_y, 60, seabed_y - 3);
    canvas_draw_line(canvas, 63 - sway, seabed_y, 63, seabed_y - 2);
}

// ---------------------------------------------------------------------------
// Boat and rod
// ---------------------------------------------------------------------------

// Rod pose in boat-local terms. Two modes share one interpolation:
//   - forward pose (pull = 0): the rod reaches forward; `bend` (0..7) droops
//     the tip as line tension rises in a fight.
//   - pull-back pose (pull = 1000): the angler leans back and the rod arches
//     up and over the shoulder, tip pointing behind (the loaded cast).
typedef struct {
    int32_t hx, hy; // hand
    int32_t mx, my; // rod mid joint
    int32_t tx, ty; // rod tip (line / arc anchor)
    int32_t lean; // angler leans back this many pixels
} RodPose;

static int32_t lerp_i(int32_t a, int32_t b, int32_t t) {
    // t in 0..1000, rounded to nearest.
    int32_t d = b - a;
    return a + (d * t + (d >= 0 ? 500 : -500)) / 1000;
}

static RodPose boat_pose(int32_t base_x, int32_t water_y, int32_t bend, int32_t pull) {
    RodPose p;
    if(pull <= 0) {
        // Forward pose (rest and fight): the rod reaches out; `bend` droops it.
        p.hx = base_x + 11;
        p.hy = water_y - 6;
        p.mx = base_x + 19;
        p.my = water_y - 8 + bend / 3;
        p.tx = base_x + 26;
        p.ty = water_y - 10 + bend;
        p.lean = 0;
        return p;
    }
    if(pull > 1000) pull = 1000;

    // Pull-back stations at 0, 250, 500, 750, 1000 (offsets from base_x /
    // water_y). The rod tip sweeps up and over the angler's shoulder while the
    // hand and the angler lean back; the mid joint is derived as an arch so
    // the rod stays visibly bent toward the end of the pull.
    static const int32_t HAND_X[5] = {11, 11, 10, 9, 9}; // 19, 19, 18, 17, 17
    static const int32_t HAND_Y[5] = {-6, -6, -7, -7, -7}; // 12, 12, 11, 11, 11
    static const int32_t TIP_X[5] = {26, 24, 18, 2, -1}; // 34, 32, 26, 10, 7
    static const int32_t TIP_Y[5] = {-10, -10, -10, -8, -9}; // 8, 8, 8, 10, 9

    int32_t seg = pull / 250;
    if(seg > 3) seg = 3;
    int32_t u = (pull - seg * 250) * 4; // 0..1000 within the station pair
    p.hx = base_x + lerp_i(HAND_X[seg], HAND_X[seg + 1], u);
    p.hy = water_y + lerp_i(HAND_Y[seg], HAND_Y[seg + 1], u);
    p.tx = base_x + lerp_i(TIP_X[seg], TIP_X[seg + 1], u);
    p.ty = water_y + lerp_i(TIP_Y[seg], TIP_Y[seg + 1], u);
    p.lean = (2 * pull + 500) / 1000;

    // Mid joint: midpoint of hand/tip arched upward by the bow amount,
    // never above row 8 (water_y - 10) so it stays clear of the top bar.
    int32_t bow = (3 * pull + 500) / 1000;
    p.mx = (p.hx + p.tx) / 2;
    p.my = (p.hy + p.ty) / 2 - bow;
    if(p.my < water_y - 10) p.my = water_y - 10;
    return p;
}

// Rod tip for the forward/bent pose (title, wait, retrieve, fight).
void boat_tip(int32_t base_x, int32_t water_y, int32_t bend, int32_t* tx, int32_t* ty) {
    RodPose p = boat_pose(base_x, water_y, bend, 0);
    *tx = p.tx;
    *ty = p.ty;
}

// Rod tip while the cast is pulled back (cast screen).
void boat_tip_pull(int32_t base_x, int32_t water_y, int32_t pull, int32_t* tx, int32_t* ty) {
    RodPose p = boat_pose(base_x, water_y, 0, pull);
    *tx = p.tx;
    *ty = p.ty;
}

int32_t arc_offset(int32_t t) {
    // Parabola height for t in 0..1000 (0 at both ends, ROD_ARC at the top).
    return (ROD_ARC * (4 * t * (1000 - t))) / 1000000;
}

// The boat: a simple hull straddling the waterline (deck above, keel below
// the surface), a seated angler and a rod. `bend` droops the tip in a fight;
// `pull` loads the rod up and back over the angler's shoulder for a cast.
static void draw_boat_pose(
    Canvas* canvas,
    int32_t base_x,
    int32_t water_y,
    int32_t bend,
    int32_t pull) {
    RodPose rod = boat_pose(base_x, water_y, bend, pull);
    canvas_set_color(canvas, ColorBlack);

    // Hull above the waterline: narrow gunwale, wide sheer, rounding in.
    canvas_draw_box(canvas, base_x + 4, water_y - 4, 13, 1);
    canvas_draw_box(canvas, base_x + 1, water_y - 3, 19, 1);
    canvas_draw_box(canvas, base_x, water_y - 2, 22, 1);
    canvas_draw_box(canvas, base_x + 1, water_y - 1, 20, 1);

    // Keel below the waterline: the hull continues under the surface.
    canvas_draw_box(canvas, base_x + 4, water_y + 1, 13, 1);

    // Angler: body on the deck, round head above it; leans back while pulling.
    canvas_draw_box(canvas, base_x + 6 - rod.lean, water_y - 6, 4, 2);
    canvas_draw_disc(canvas, base_x + 8 - rod.lean, water_y - 8, 2);

    // Rod: two segments from the hand through the mid joint to the tip.
    canvas_draw_line(canvas, rod.hx, rod.hy, rod.mx, rod.my);
    canvas_draw_line(canvas, rod.mx, rod.my, rod.tx, rod.ty);

    // Wake ticks on the surface either side of the submerged hull.
    canvas_draw_line(canvas, 1, water_y + 1, base_x + 2, water_y + 1);
    canvas_draw_line(canvas, base_x + 18, water_y + 1, base_x + 27, water_y + 1);
}

void draw_boat(Canvas* canvas, int32_t base_x, int32_t water_y, int32_t bend) {
    draw_boat_pose(canvas, base_x, water_y, bend, 0);
}

void draw_boat_pull(Canvas* canvas, int32_t base_x, int32_t water_y, int32_t pull) {
    draw_boat_pose(canvas, base_x, water_y, 0, pull);
}

// ---------------------------------------------------------------------------
// Lure, ripple, alert badge, line
// ---------------------------------------------------------------------------

void draw_ripple(Canvas* canvas, int32_t x, int32_t water_y, bool big) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_line(canvas, x - 4, water_y + 1, x - 2, water_y + 1);
    canvas_draw_line(canvas, x + 3, water_y + 1, x + 5, water_y + 1);
    if(big) {
        canvas_draw_line(canvas, x - 7, water_y + 2, x - 5, water_y + 2);
        canvas_draw_line(canvas, x + 6, water_y + 2, x + 8, water_y + 2);
    }
}

// A small lure: dark body with a bright glint.
void draw_lure(Canvas* canvas, int32_t x, int32_t y) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_box(canvas, x - 1, y - 1, 3, 3);
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_dot(canvas, x, y);
    canvas_set_color(canvas, ColorBlack);
}

void draw_bang_badge(Canvas* canvas, int32_t x, int32_t y) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_box(canvas, x, y, 9, 10);
    canvas_set_color(canvas, ColorWhite);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, x + 4, y + 1, AlignCenter, AlignTop, "!");
    canvas_set_color(canvas, ColorBlack);
}

// The fishing line is a simulated rope (game_line.c): draw it from the drawn
// rod tip through its interior nodes to the drawn lure / fish mouth.
void draw_line_rope(
    Canvas* canvas,
    const GameState* state,
    int32_t tip_x,
    int32_t tip_y,
    int32_t end_x,
    int32_t end_y) {
    canvas_set_color(canvas, ColorBlack);
    int32_t px = tip_x;
    int32_t py = tip_y;
    for(int32_t i = 1; i + 1 < (int32_t)LINE_NODES; i++) {
        int32_t nx = (state->line_x_milli[i] + 500) / 1000;
        int32_t ny = (state->line_y_milli[i] + 500) / 1000;
        canvas_draw_line(canvas, px, py, nx, ny);
        px = nx;
        py = ny;
    }
    canvas_draw_line(canvas, px, py, end_x, end_y);
}

// ---------------------------------------------------------------------------
// Fish sprites and the simulated fish population
// ---------------------------------------------------------------------------

const uint8_t* fish_sprite_bits(uint8_t index, bool flip) {
    switch(index) {
    case 0:
        return flip ? SPR_MINNOW_R : SPR_MINNOW;
    case 1:
        return flip ? SPR_PERCH_R : SPR_PERCH;
    case 2:
        return flip ? SPR_BREAM_R : SPR_BREAM;
    case 3:
        return flip ? SPR_PIKE_R : SPR_PIKE;
    case 4:
        return flip ? SPR_CATFISH_R : SPR_CATFISH;
    default:
        return flip ? SPR_GOLDEN_CARP_R : SPR_GOLDEN_CARP;
    }
}

// Fish sprites face left natively; flip draws the mirrored, right-facing one.
void draw_fish(
    Canvas* canvas,
    int32_t x,
    int32_t y,
    uint8_t index,
    uint8_t scale,
    bool flip) {
    const uint8_t* bmp = fish_sprite_bits(index, flip);
    if(scale <= 1) {
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_xbm(canvas, x, y, 12, 5, bmp);
        return;
    }
    canvas_set_color(canvas, ColorBlack);
    for(int32_t row = 0; row < 5; row++) {
        uint16_t bits = (uint16_t)bmp[row * 2] | ((uint16_t)bmp[row * 2 + 1] << 8);
        for(int32_t col = 0; col < 12; col++) {
            if(bits & (1u << col)) {
                canvas_draw_box(canvas, x + col * scale, y + row * scale, scale, scale);
            }
        }
    }
}

// The fish population swimming in the water column: every fish in GameState's
// tank (cruising, inspecting the lure, nibbling, biting, leaving). The hooked
// fish is drawn by the fight code instead; `title_water` squeezes the depth
// bands into the title screen's shallower water (waterline row 31).
void draw_fish_population(
    Canvas* canvas,
    const GameState* state,
    int32_t max_top_y,
    bool title_water) {
    for(uint8_t i = 0; i < MAX_FISH; i++) {
        const Fish* f = &state->fish[i];
        if(!f->active || f->state == FishHooked) continue;
        int32_t tx = (f->x_milli + 500) / 1000 - 6;
        int32_t ty = (f->y_milli + 500) / 1000 - 2;
        if(title_water) {
            ty = 32 + ((ty - (WATER_Y + 2)) * 20) / 31;
            if(ty < 32) ty = 32;
            if(ty > 52) ty = 52;
        }
        if(ty > max_top_y) ty = max_top_y;
        if(ty < WATER_Y) ty = WATER_Y;
        if(f->state == FishBite && ((state->now_ms / 70u) % 2u) == 0) tx += 1; // worrying the lure
        draw_fish(canvas, tx, ty, f->species, 1, f->dir > 0);
    }
}

// ---------------------------------------------------------------------------
// Tension gauge (fight HUD)
// ---------------------------------------------------------------------------

void draw_tension_gauge(Canvas* canvas, const GameState* state) {
    const int32_t gx = 8;
    const int32_t gy = 56;
    const int32_t gw = 112;
    const int32_t gh = 7;
    int32_t snap_at = game_snap_at(state);
    int32_t tension = game_tension(state);
    bool danger = tension >= snap_at;

    canvas_set_color(canvas, ColorBlack);
    canvas_draw_frame(canvas, gx, gy, gw, gh);

    // Danger thresholds above the gauge: slack (<120) and snap.
    int32_t slack_x = gx + SLACK_TENSION * gw / 1000;
    int32_t snap_x = gx + snap_at * gw / 1000;
    canvas_draw_line(canvas, slack_x, 53, slack_x, 55);
    canvas_draw_line(canvas, snap_x, 53, snap_x, 55);

    int32_t fill = tension * (gw - 4) / 1000;
    if(fill > 0) {
        if(danger && ((state->now_ms / 150u) % 2u) == 0) {
            canvas_draw_frame(canvas, gx + 2, gy + 2, (size_t)fill, 3);
        } else {
            canvas_draw_box(canvas, gx + 2, gy + 2, (size_t)fill, 3);
        }
    }
}