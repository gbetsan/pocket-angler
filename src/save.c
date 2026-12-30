// Pocket Angler - persistent save data.
//
// Byte-exact serialization so the device glue (and tests) can write/read
// SaveData without depending on struct padding or endianness.

#include "game.h"

#include <string.h>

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

// ---------------------------------------------------------------------------
// Save data (serialized by hand: 46 bytes, little-endian, CRC-16 at the end)
//
//  0..3   "PANG"
//  4      version
//  5      sound_on
//  6      rod_level
//  7      line_level
//  8      bait_charges
//  9      reserved
// 10..13  coins
// 14..17  best_trip
// 18..19  best_cm
// 20..23  total_casts
// 24..27  total_catches
// 28..31  seen_mask
// 32..43  species_best_cm[6]
// 44..45  crc16 over bytes 0..43
// ---------------------------------------------------------------------------

void save_defaults(SaveData* save) {
    memset(save, 0, sizeof(*save));
    save->sound_on = 1;
    save->rod_level = 1;
    save->line_level = 1;
    save->bait_charges = 0;
}

size_t save_serialize(const SaveData* save, uint8_t* out) {
    memset(out, 0, SAVE_BYTES);
    out[0] = 'P';
    out[1] = 'A';
    out[2] = 'N';
    out[3] = 'G';
    out[4] = SAVE_VERSION;
    out[5] = save->sound_on ? 1 : 0;
    out[6] = save->rod_level;
    out[7] = save->line_level;
    out[8] = save->bait_charges;
    put_u32(out + 10, save->coins);
    put_u32(out + 14, save->best_trip);
    put_u16(out + 18, save->best_cm);
    put_u32(out + 20, save->total_casts);
    put_u32(out + 24, save->total_catches);
    put_u32(out + 28, save->seen_mask);
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        put_u16(out + 32 + i * 2, save->species_best_cm[i]);
    }
    put_u16(out + 44, crc16_ccitt(out, 44));
    return SAVE_BYTES;
}

bool save_parse(const uint8_t* in, size_t len, SaveData* out) {
    if(in == NULL || out == NULL || len < SAVE_BYTES) return false;
    if(in[0] != 'P' || in[1] != 'A' || in[2] != 'N' || in[3] != 'G') return false;
    if(in[4] != SAVE_VERSION) return false;
    if(crc16_ccitt(in, 44) != get_u16(in + 44)) return false;

    SaveData save;
    memset(&save, 0, sizeof(save));
    save.sound_on = in[5] ? 1 : 0;
    save.rod_level = in[6];
    save.line_level = in[7];
    save.bait_charges = in[8];
    if(save.rod_level < 1 || save.rod_level > MAX_ROD_LEVEL) return false;
    if(save.line_level < 1 || save.line_level > MAX_LINE_LEVEL) return false;
    if(save.bait_charges > BAIT_MAX) return false;
    save.coins = get_u32(in + 10);
    save.best_trip = get_u32(in + 14);
    save.best_cm = get_u16(in + 18);
    save.total_casts = get_u32(in + 20);
    save.total_catches = get_u32(in + 24);
    save.seen_mask = get_u32(in + 28) & ((1u << SPECIES_COUNT) - 1u);
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        save.species_best_cm[i] = get_u16(in + 32 + i * 2);
    }
    *out = save;
    return true;
}

