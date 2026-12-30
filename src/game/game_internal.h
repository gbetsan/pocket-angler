// Pocket Angler - internal declarations shared between the game modules.
//
// Not part of the public API: main.c, save.c and the emulator only include
// game.h. Everything here is pure logic (no furi/storage dependencies).

#pragma once

#include "game.h"

#include <stdbool.h>
#include <stdint.h>

// Fixed-point scale: rates are milli-units so a dt never loses a remainder.
#define MILLI 1000

// ---------------------------------------------------------------------------
// Tables (data.c)
// ---------------------------------------------------------------------------

extern const SpeciesInfo SPECIES[SPECIES_COUNT];
extern const uint32_t RARITY_WEIGHT[RarityCount];
extern const int32_t SWEET_SPOT[3];
extern const ModeInfo MODES[];

// Habitat boxes: where a lure has to be presented for a zone's species to be
// interested. Casting near lands in the shallow/near box, a mid cast in the
// mid box and a far cast in the deep/far box; paying out line sinks the lure
// from one box into the next (near -> mid, mid -> far).
typedef struct {
    int16_t x0, x1; // horizontal range of the lure (px)
    int16_t y0, y1; // lure depth range (px below the waterline)
} Habitat;
extern const Habitat HABITATS[3];

// Depth bands (fish center y, px) that cruising fish of each zone swim in.
extern const int16_t ZONE_CY_MIN[3];
extern const int16_t ZONE_CY_MAX[3];

// ---------------------------------------------------------------------------
// Small helpers (util.c)
// ---------------------------------------------------------------------------

uint32_t rng_next(GameState* state);
void queue_sfx(GameState* state, uint32_t sfx);
int32_t abs_i(int32_t v);
bool move_toward(int32_t* x, int32_t* y, int32_t tx, int32_t ty, int32_t step);

// ---------------------------------------------------------------------------
// Fish population (fish.c)
// ---------------------------------------------------------------------------

void fish_populate(GameState* state);
void fish_update(GameState* state, int32_t dt);
void fish_calm_down(GameState* state);
bool fish_spook_focus(GameState* state);
void fish_cancel_focus(GameState* state);
bool fish_take_hooked(GameState* state, uint8_t* species_out, uint16_t* cm_out);
void fish_on_caught(GameState* state);
void fish_on_escaped(GameState* state);

// ---------------------------------------------------------------------------
// Cast / lure / retrieve (cast.c)
// ---------------------------------------------------------------------------

void cast_update(GameState* state, int32_t dt);
void cast_lock(GameState* state);
void lure_update(GameState* state, int32_t dt);
void retrieve_update(GameState* state, int32_t dt);

// ---------------------------------------------------------------------------
// Fishing line rope (line.c)
// ---------------------------------------------------------------------------

void line_update(GameState* state, int32_t dt);
void line_reset(GameState* state);

// ---------------------------------------------------------------------------
// Fight (fight.c)
// ---------------------------------------------------------------------------

void hook_fish(GameState* state);
void fight_update(GameState* state, int32_t dt);

// ---------------------------------------------------------------------------
// Flow transitions (game.c)
// ---------------------------------------------------------------------------

void start_trip(GameState* state);
void enter_wait(GameState* state);
void enter_retrieve(GameState* state);
void advance_after_cast(GameState* state);
void result_continue(GameState* state);

// ---------------------------------------------------------------------------
// Shop (shop.c)
// ---------------------------------------------------------------------------

void shop_buy(GameState* state);
