// Pocket Angler - persistent save data.
//
// Byte-exact serialization so the device glue (and tests) can write/read
// SaveData without depending on struct padding or endianness.
//
// The layout is versioned and fixed-size (68 bytes). v2 stores the six
// species' best sizes at 34..45 and catch counts at 46..57; v1 files (which
// kept the best sizes at 34..45) migrate with their counts at 0. The
// `generation` counter orders the two on-disk slots (see main.c) so a torn
// write can never destroy the previous save.

#include "game.h"

#include <string.h>

_Static_assert(SPECIES_COUNT <= SAVE_SPECIES_MAX, "save file has too few species slots");
#define SAVE_BEST_OFFSET 34u
#define SAVE_CAUGHT_OFFSET (SAVE_BEST_OFFSET + SAVE_SPECIES_MAX * 2u)
_Static_assert(
    SAVE_BYTES >= SAVE_CAUGHT_OFFSET + SAVE_SPECIES_MAX * 2u + 2u,
    "SAVE_BYTES too small");

#define SAVE_CRC_OFFSET (SAVE_BYTES - 2u)

static uint16_t crc16_ccitt(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFFu;
    for(size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for(uint8_t b = 0; b < 8; b++) {
            if(crc & 0x8000u) {
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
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

static uint32_t get_u32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint8_t clamp_u8(uint8_t v, uint8_t lo, uint8_t hi) {
    if(v < lo) return lo;
    if(v > hi) return hi;
    return v;
}

// ---------------------------------------------------------------------------
// Save data (serialized by hand: 68 bytes, little-endian, CRC-16 at the end)
//
//  0..3   "PANG"
//  4      version
//  5      flags (reserved, 0)
//  6..7   generation (u16, bumped on every write; orders the A/B slots)
//  8      sound_on
//  9      rod_level
// 10      line_level
// 11      bait_charges
// 12..15  coins
// 16..19  best_trip
// 20..21  best_cm
// 22..25  total_casts
// 26..29  total_catches
// 30..33  seen_mask
// 34..45  species_best_cm[SAVE_SPECIES_MAX]  (6 x u16)
// 46..57  species_caught[SAVE_SPECIES_MAX]   (6 x u16, v2; 0 in v1)
// 58..65  reserved (0)
// 66..67  crc16 over bytes 0..65
// ---------------------------------------------------------------------------

void save_defaults(SaveData* save) {
    memset(save, 0, sizeof(*save));
    save->sound_on = 1;
    save->rod_level = 1;
    save->line_level = 1;
    save->bait_charges = 0;
}

size_t save_serialize(const SaveData* save, uint16_t generation, uint8_t* out) {
    memset(out, 0, SAVE_BYTES);
    out[0] = 'P';
    out[1] = 'A';
    out[2] = 'N';
    out[3] = 'G';
    out[4] = SAVE_VERSION;
    out[5] = 0;
    put_u16(out + 6, generation);
    out[8] = save->sound_on ? 1 : 0;
    out[9] = save->rod_level;
    out[10] = save->line_level;
    out[11] = save->bait_charges;
    put_u32(out + 12, save->coins);
    put_u32(out + 16, save->best_trip);
    put_u16(out + 20, save->best_cm);
    put_u32(out + 22, save->total_casts);
    put_u32(out + 26, save->total_catches);
    put_u32(out + 30, save->seen_mask);
    for(uint8_t i = 0; i < SAVE_SPECIES_MAX; i++) {
        uint16_t best = i < SPECIES_COUNT ? save->species_best_cm[i] : 0;
        uint16_t caught = i < SPECIES_COUNT ? save->species_caught[i] : 0;
        put_u16(out + SAVE_BEST_OFFSET + i * 2, best);
        put_u16(out + SAVE_CAUGHT_OFFSET + i * 2, caught);
    }
    put_u16(out + SAVE_CRC_OFFSET, crc16_ccitt(out, SAVE_CRC_OFFSET));
    return SAVE_BYTES;
}

bool save_parse(const uint8_t* in, size_t len, SaveData* out, uint16_t* generation) {
    if(in == NULL || out == NULL || len < SAVE_BYTES) return false;
    if(in[0] != 'P' || in[1] != 'A' || in[2] != 'N' || in[3] != 'G') return false;
    uint8_t version = in[4];
    if(version < 1 || version > SAVE_VERSION) return false;
    if(crc16_ccitt(in, SAVE_CRC_OFFSET) != get_u16(in + SAVE_CRC_OFFSET)) return false;

    // Start from defaults so fields added in later versions keep sane values
    // when an older file is migrated.
    SaveData save;
    save_defaults(&save);
    switch(version) {
    case 1:
        // v1 best sizes already sit at 34..45; catch counts start at 0.
        break;
    case 2:
        for(uint8_t i = 0; i < SPECIES_COUNT && i < SAVE_SPECIES_MAX; i++) {
            save.species_caught[i] = get_u16(in + SAVE_CAUGHT_OFFSET + i * 2);
        }
        break;
    // Future format bumps add a migration step here (old -> new) instead of
    // rejecting the file.
    default:
        return false;
    }

    save.sound_on = in[8] ? 1 : 0;
    save.rod_level = clamp_u8(in[9], 1, MAX_ROD_LEVEL);
    save.line_level = clamp_u8(in[10], 1, MAX_LINE_LEVEL);
    save.bait_charges = clamp_u8(in[11], 0, BAIT_MAX);
    save.coins = get_u32(in + 12);
    save.best_trip = get_u32(in + 16);
    save.best_cm = get_u16(in + 20);
    save.total_casts = get_u32(in + 22);
    save.total_catches = get_u32(in + 26);
    save.seen_mask = get_u32(in + 30);
    for(uint8_t i = 0; i < SPECIES_COUNT && i < SAVE_SPECIES_MAX; i++) {
        save.species_best_cm[i] = get_u16(in + SAVE_BEST_OFFSET + i * 2);
    }
    *out = save;
    if(generation != NULL) *generation = get_u16(in + 6);
    return true;
}