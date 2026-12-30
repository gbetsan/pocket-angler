// Pocket Angler - haptics host proof.
//
// Includes the REAL src/main.c (device glue + the static notification
// sequences and play_sfx) in this translation unit and links it against the
// notification mock in tools/device-furi-mock.c, so every GameSfx bit is
// played through the exact device mapping and its sequence is parsed by the
// mock recorder (vibro on-edges, on-time, total time, speaker flag, final
// vibro state).  Also checks the pause-menu HAPTICS toggle, its save round
// trip, and v2/v3 migration.
//
// Build/run (needs `make -s -C emu sim` first, like the device harnesses):
//   clang -std=c11 -O1 -g -Wall -Wextra -I tools/device-mock -I emu/include
//     -I src -I src/game -I src/render -I emu/shim -I emu/shim/u8g2
//     tools/haptics-check.c tools/device-furi-mock.c src/game/*.c
//     src/render/*.c emu/shim/canvas.c emu/shim/input.c emu/build/libu8g2.a
//     -lpthread -lm -o /tmp/haptics-check && /tmp/haptics-check

#define _GNU_SOURCE
#include "../src/main.c"

#include "game_internal.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

extern void mock_sfx_reset(void);
extern int g_sfx_calls, g_sfx_total_ms, g_sfx_pulses, g_sfx_vibro_on_ms;
extern int g_sfx_vibro_edges, g_sfx_speaker_calls, g_sfx_stuck;
extern int g_last_pulses, g_last_on_ms, g_last_total_ms, g_last_speaker;
extern int g_last_ends_vibro_off, g_vibro_state;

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

typedef struct {
    const char* name;
    uint32_t bit;
    int pulses;
    int on_ms;
    int total_ms;
    int sound; // 1 = cue has a speaker part
    int sound_ms; // audio-only sequence length (old sound duration)
} Row;

static const Row ROWS[] = {
    {"Special", GameSfxSpecial, 3, 190, 250, 1, 250},
    {"Perfect", GameSfxPerfect, 2, 50, 100, 1, 100},
    {"Landed", GameSfxLanded, 3, 125, 200, 1, 200},
    {"Snap", GameSfxSnap, 2, 80, 105, 1, 100},
    {"Escape", GameSfxEscape, 2, 85, 100, 1, 100},
    {"Bite", GameSfxBite, 2, 60, 150, 1, 150},
    {"Nibble", GameSfxNibble, 1, 10, 25, 1, 25},
    {"Hook", GameSfxHook, 1, 70, 70, 1, 50},
    {"Snag", GameSfxSnag, 1, 50, 50, 1, 50},
    {"Thrash", GameSfxThrash, 3, 75, 150, 1, 150},
    {"Cast", GameSfxCast, 1, 25, 50, 1, 50},
    {"Buy", GameSfxBuy, 3, 30, 100, 1, 100},
    {"Denied", GameSfxDenied, 3, 30, 50, 1, 50},
    {"Equip", GameSfxEquip, 2, 45, 75, 1, 25},
    {"Trinket", GameSfxTrinket, 3, 50, 60, 0, 0},
    {"TripEnd", GameSfxTripEnd, 2, 80, 110, 0, 0},
    {"Ui", GameSfxUi, 1, 15, 25, 1, 25},
};
#define ROW_COUNT (sizeof(ROWS) / sizeof(ROWS[0]))

static void test_patterns(void) {
    printf("pattern table (haptics+audio):\n");
    for(size_t i = 0; i < ROW_COUNT; i++) {
        const Row* r = &ROWS[i];
        mock_sfx_reset();
        play_sfx(NULL, r->bit, true, true);
        printf(
            "  %-8s bit=%2u pulses=%d on=%3dms total=%3dms sound=%d\n",
            r->name,
            (unsigned)__builtin_ctz(r->bit),
            g_last_pulses,
            g_last_on_ms,
            g_last_total_ms,
            g_last_speaker);
        CHECK(g_sfx_calls == 1, "%s maps to one notification_message", r->name);
        CHECK(g_last_pulses == r->pulses, "%s pulses %d == %d", r->name, g_last_pulses, r->pulses);
        CHECK(g_last_on_ms == r->on_ms, "%s on %d == %d", r->name, g_last_on_ms, r->on_ms);
        CHECK(g_last_total_ms == r->total_ms, "%s total %d == %d", r->name, g_last_total_ms, r->total_ms);
        CHECK(g_last_speaker == r->sound, "%s speaker flag %d", r->name, g_last_speaker);
        CHECK(g_vibro_state == 0, "%s leaves vibro off", r->name);
        CHECK(g_last_ends_vibro_off == 1, "%s sequence ends with vibro_off", r->name);
        CHECK(g_sfx_stuck == 0, "%s never leaves vibro stuck on", r->name);
        CHECK(g_last_on_ms <= 300, "%s on-time <= 300 ms", r->name);
        if(r->bit == GameSfxSpecial) {
            CHECK(g_last_total_ms <= 400, "%s total <= 400 ms", r->name);
        } else {
            CHECK(g_last_total_ms <= 300, "%s total <= 300 ms", r->name);
        }
        // Distinct patterns: no two cues share (pulses, on, total).
        for(size_t j = 0; j < i; j++) {
            const Row* o = &ROWS[j];
            CHECK(
                !(o->pulses == r->pulses && o->on_ms == r->on_ms && o->total_ms == r->total_ms),
                "%s pattern distinct from %s (%d/%d/%d)",
                r->name,
                o->name,
                r->pulses,
                r->on_ms,
                r->total_ms);
        }
    }
}

static void test_toggles(void) {
    // Haptics OFF: zero vibro edges, sounds still fire with the old duration.
    int sound_cues = 0;
    for(size_t i = 0; i < ROW_COUNT; i++) {
        const Row* r = &ROWS[i];
        mock_sfx_reset();
        play_sfx(NULL, r->bit, true, false);
        CHECK(g_sfx_vibro_edges == 0 && g_sfx_vibro_on_ms == 0 && g_last_pulses == 0,
              "%s haptics OFF: no vibro", r->name);
        CHECK(g_vibro_state == 0, "%s haptics OFF: vibro state off", r->name);
        if(r->sound) {
            sound_cues++;
            CHECK(g_sfx_calls == 1, "%s haptics OFF: sound still sent", r->name);
            CHECK(g_last_speaker == 1, "%s haptics OFF: speaker fired", r->name);
            CHECK(g_last_total_ms == r->sound_ms,
                  "%s haptics OFF: old sound duration %d == %d",
                  r->name,
                  g_last_total_ms,
                  r->sound_ms);
        } else {
            CHECK(g_sfx_calls == 0, "%s haptics OFF: no-sound cue is a no-op", r->name);
        }
    }
    CHECK(sound_cues == 15, "15 sounding cues fire with haptics off (%d)", sound_cues);

    // Sound OFF, haptics ON: same vibro pattern, no speaker messages.
    for(size_t i = 0; i < ROW_COUNT; i++) {
        const Row* r = &ROWS[i];
        mock_sfx_reset();
        play_sfx(NULL, r->bit, false, true);
        CHECK(g_sfx_calls == 1, "%s sound OFF: haptic cue sent", r->name);
        CHECK(g_last_pulses == r->pulses && g_last_on_ms == r->on_ms &&
                  g_last_total_ms == r->total_ms,
              "%s sound OFF: same pattern",
              r->name);
        CHECK(g_last_speaker == 0, "%s sound OFF: no speaker message", r->name);
        CHECK(g_sfx_stuck == 0 && g_vibro_state == 0, "%s sound OFF: vibro off", r->name);
    }

    // Both OFF: nothing at all.
    mock_sfx_reset();
    for(size_t i = 0; i < ROW_COUNT; i++) play_sfx(NULL, ROWS[i].bit, false, false);
    CHECK(g_sfx_calls == 0 && g_sfx_vibro_edges == 0, "both off: no notification calls");

    // Unknown bit: no call.
    mock_sfx_reset();
    play_sfx(NULL, 1u << 30, true, true);
    CHECK(g_sfx_calls == 0, "unknown sfx bit is a no-op");

    // Exit reset sequence stops the motor.
    notification_message(NULL, &sequence_reset_vibro);
    CHECK(g_vibro_state == 0, "sequence_reset_vibro leaves vibro off");
}

static void test_blocking(void) {
    struct timespec a, b;
    long worst_us = 0;
    for(int rep = 0; rep < 200; rep++) {
        const Row* r = &ROWS[rep % ROW_COUNT];
        clock_gettime(CLOCK_MONOTONIC, &a);
        play_sfx(NULL, r->bit, true, true);
        clock_gettime(CLOCK_MONOTONIC, &b);
        long us = (b.tv_sec - a.tv_sec) * 1000000L + (b.tv_nsec - a.tv_nsec) / 1000L;
        if(us > worst_us) worst_us = us;
    }
    printf("play_sfx/notification_message worst wall call: %ld us (mock, %d calls)\n",
           worst_us,
           200);
    CHECK(worst_us < 5000, "notification_message does not block (%ld us)", worst_us);
}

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

static size_t make_v2_blob(uint8_t* blob, uint8_t flags) {
    memset(blob, 0, 68);
    blob[0] = 'P';
    blob[1] = 'A';
    blob[2] = 'N';
    blob[3] = 'G';
    blob[4] = 2;
    blob[5] = flags;
    put_u16(blob + 6, 42);
    blob[8] = 1;
    blob[9] = 2;
    blob[10] = 3;
    blob[11] = 4;
    put_u32(blob + 12, 777);
    put_u32(blob + 16, 1234);
    put_u16(blob + 20, 55);
    put_u32(blob + 22, 99);
    put_u32(blob + 26, 17);
    put_u32(blob + 30, 0x2A);
    for(uint8_t i = 0; i < SPECIES_COUNT; i++) {
        put_u16(blob + 34 + i * 2, (uint16_t)(20 + i));
        put_u16(blob + 46 + i * 2, (uint16_t)(i + 1));
    }
    put_u16(blob + 66, crc16_ccitt(blob, 66));
    return 68;
}

static void test_save_and_pause(void) {
    // Fresh save defaults to haptics ON and serializes flags byte 5 = 0.
    SaveData d;
    save_defaults(&d);
    CHECK(d.haptics_on == 1, "fresh default haptics ON");
    uint8_t buf[SAVE_BYTES];
    size_t n = save_serialize(&d, 1, buf);
    CHECK(n == SAVE_BYTES, "serialize 80 bytes");
    CHECK(buf[4] == SAVE_VERSION, "version stays 3");
    CHECK(buf[5] == 0, "flags byte default 0 (haptics ON)");
    SaveData out;
    uint16_t gen;
    CHECK(save_parse(buf, n, &out, &gen) && out.haptics_on == 1, "default round-trip ON");

    // Old v3 save (flags 0, e.g. hand-built) -> haptics ON.
    // Off round-trips with flags bit0 = 1 and keeps all other flag bits 0.
    d.haptics_on = 0;
    n = save_serialize(&d, 2, buf);
    CHECK(buf[5] == 1, "haptics OFF serializes flags bit0 = 1");
    CHECK(save_parse(buf, n, &out, &gen) && out.haptics_on == 0, "OFF round-trips");
    CHECK((buf[5] & 0xFEu) == 0, "other flag bits stay 0");

    // v2 68-byte migration: flags byte 0 => haptics ON.
    uint8_t v2[80];
    size_t v2n = make_v2_blob(v2, 0);
    CHECK(save_parse(v2, v2n, &out, &gen) && out.haptics_on == 1,
          "v2 migration defaults haptics ON");
    // v2 with an explicit flag bit0=1 migrates OFF (byte is read as flags).
    v2n = make_v2_blob(v2, 1);
    CHECK(save_parse(v2, v2n, &out, &gen) && out.haptics_on == 0,
          "v2 flags bit0=1 migrates OFF");

    // Pause menu: Resume -> Sound -> Haptics -> Quit, toggle + persist.
    GameState g;
    game_init(&g, 1);
    CHECK(g.save.haptics_on == 1 && g.save.sound_on == 1, "game_init haptics/sound ON");
    g.screen = ScreenCast;
    g.paused = true;
    g.pause_cursor = PauseResume;
    CHECK(PauseCount == 4 && PauseHaptics == 2 && PauseQuit == 3, "pause order");
    game_on_input(&g, InputKeyDown, true);
    CHECK(g.pause_cursor == PauseSound, "pause down -> Sound");
    game_on_input(&g, InputKeyDown, true);
    CHECK(g.pause_cursor == PauseHaptics, "pause down -> Haptics");
    uint32_t before = g.pending_sfx;
    g.pending_sfx = 0;
    game_on_input(&g, InputKeyOk, true);
    CHECK(g.save.haptics_on == 0, "haptics toggle OFF");
    CHECK(g.save_dirty, "haptics toggle marks save_dirty");
    CHECK(g.save.sound_on == 1, "sound toggle untouched");
    CHECK(g.pending_sfx == 0, "turning haptics OFF queues no cue");
    (void)before;
    game_on_input(&g, InputKeyDown, true);
    CHECK(g.pause_cursor == PauseQuit, "pause down -> Quit");
    game_on_input(&g, InputKeyBack, true);
    CHECK(!g.paused && g.screen == ScreenCast, "Back closes pause");

    n = save_serialize(&g.save, 3, buf);
    CHECK(buf[5] == 1, "toggled OFF writes flags 1");
    CHECK(save_parse(buf, n, &out, &gen) && out.haptics_on == 0,
          "toggled OFF persists through save round-trip");

    // Toggle back ON gives a UI tick (haptic) and writes flags 0.
    g.paused = true;
    g.pause_cursor = PauseHaptics;
    g.pending_sfx = 0;
    game_on_input(&g, InputKeyOk, true);
    CHECK(g.save.haptics_on == 1, "haptics toggle back ON");
    CHECK((g.pending_sfx & GameSfxUi) != 0, "turning haptics ON queues UI tick");
    n = save_serialize(&g.save, 4, buf);
    CHECK(buf[5] == 0 && save_parse(buf, n, &out, &gen) && out.haptics_on == 1,
          "toggle ON persists flags 0");

    // Pause Quit behaviour unchanged: back to dock with CAST selected.
    g.paused = true;
    g.pause_cursor = PauseQuit;
    g.screen = ScreenWait;
    g.holding = true;
    game_on_input(&g, InputKeyOk, true);
    CHECK(!g.paused && g.screen == ScreenDock && g.dock_cursor == DockActionCast,
          "PauseQuit returns to dock/CAST");
    CHECK(!g.holding, "PauseQuit releases hold");
}

static void test_event_sites(void) {
    // GEAR OK on an owned trinket queues GameSfxEquip (not just Ui).
    GameState g;
    game_init(&g, 3);
    g.save.trinkets_mask = 1u;
    g.screen = ScreenGear;
    g.gear_section = GEAR_SECTION_TRINKETS;
    g.gear_cursor[GEAR_SECTION_TRINKETS] = 1; // COMPASS
    g.pending_sfx = 0;
    game_on_input(&g, InputKeyOk, true);
    CHECK((g.pending_sfx & GameSfxEquip) != 0, "gear equip queues GameSfxEquip");

    // ResultCaught + LootTrinket -> ResultTrinket card queues GameSfxTrinket.
    game_init(&g, 4);
    g.screen = ScreenResult;
    g.result_kind = ResultCaught;
    g.result_age_ms = 1000;
    g.result_drop.kind = LootTrinket;
    g.result_drop.id = TrinketCompass;
    g.result_drop.amount = 0;
    g.result_trinket_new = true;
    g.pending_sfx = 0;
    game_on_input(&g, InputKeyOk, true);
    CHECK(g.result_kind == ResultTrinket, "ResultCaught + trinket -> ResultTrinket");
    CHECK((g.pending_sfx & GameSfxTrinket) != 0, "trinket card queues GameSfxTrinket");

    // Trip end queues GameSfxTripEnd.
    game_init(&g, 5);
    g.casts_left = 0;
    g.pending_sfx = 0;
    advance_after_cast(&g);
    CHECK(g.screen == ScreenSummary, "trip end -> Summary");
    CHECK((g.pending_sfx & GameSfxTripEnd) != 0, "trip end queues GameSfxTripEnd");
}

int main(void) {
    test_patterns();
    test_toggles();
    test_blocking();
    test_save_and_pause();
    test_event_sites();
    if(g_fails) {
        printf("haptics-check: %d FAILURES\n", g_fails);
        return 1;
    }
    printf("haptics-check OK: %zu cues distinct/bounded, toggles, save, pause, events\n",
           ROW_COUNT);
    return 0;
}