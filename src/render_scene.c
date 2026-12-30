// Pocket Angler - shared drawing primitives: status line, sky, water column,
// seabed, boat + rod pose, lure / ripple / badge, fish sprites and the fish
// population, line sag and the tension gauge.

#include "game.h"
#include "render_internal.h"
#include "sprites.h"

void draw_status(Canvas* canvas, const char* left, const char* right) {
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontSecondary);
    // AlignTop adds the 8 px FontSecondary ascent; y = -1 puts the 7 px glyph
    // ink in rows 0..6 as required by the playfield layout.
    if(left && left[0]) {
        canvas_draw_str_aligned(canvas, 4, -1, AlignLeft, AlignTop, left);
    }
    if(right && right[0]) {
        canvas_draw_str_aligned(canvas, SCREEN_W - 4, -1, AlignRight, AlignTop, right);
    }
}

void draw_cloud(Canvas* canvas, int32_t x, int32_t y) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_disc(canvas, x + 3, y + 2, 2);
    canvas_draw_disc(canvas, x + 8, y + 1, 2);
    canvas_draw_disc(canvas, x + 12, y + 2, 2);
    canvas_draw_box(canvas, x + 1, y + 2, 13, 3);
}

// Waterline plus a few sparse animated dashes: the column stays readable so
// fish underneath are clearly visible.
void draw_water(Canvas* canvas, const GameState* state, int32_t water_y, int32_t max_y) {
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_line(canvas, 0, water_y, SCREEN_W - 1, water_y);
    for(int32_t row = 0; row < 4; row++) {
        int32_t y = water_y + 8 + row * 7;
        if(y > max_y) break;
        int32_t phase = (int32_t)((state->now_ms / (uint32_t)(170 + row * 80)) % 36u);
        for(int32_t x = -36; x < SCREEN_W; x += 36) {
            int32_t x0 = x + 36 - phase;
            int32_t x1 = x0 + 5 + row;
            if(x1 < 0 || x0 >= SCREEN_W) continue;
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
    // never above row 8 (water_y - 10) so it stays clear of the status line.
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
        int32_t nx = (int32_t)(((int64_t)state->line_x_milli[i] + 500) / 1000);
        int32_t ny = (int32_t)(((int64_t)state->line_y_milli[i] + 500) / 1000);
        canvas_draw_line(canvas, px, py, nx, ny);
        px = nx;
        py = ny;
    }
    canvas_draw_line(canvas, px, py, end_x, end_y);
}

// ---------------------------------------------------------------------------
// Fish sprites and the simulated fish population
// ---------------------------------------------------------------------------

static const uint8_t* species_sprite(uint8_t index, bool flip) {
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
    const uint8_t* bmp = species_sprite(index, flip);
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
        int32_t tx = (int32_t)(((int64_t)f->x_milli + 500) / 1000) - 6;
        int32_t ty = (int32_t)(((int64_t)f->y_milli + 500) / 1000) - 2;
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