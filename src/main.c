// Pocket Angler - Flipper Zero device glue.
//
// Owns the Flipper-specific pieces around the pure game module:
//   - ViewPort + GUI integration (draw / input callbacks)
//   - frame pacing loop (30 FPS) with a FuriMessageQueue for input events
//   - persistent save data on the SD card (Storage API)
//   - sounds and backlight control (Notification API)

#include "game/game.h"

#include <furi.h>
#include <gui/gui.h>
#include <gui/view_port.h>
#include <input/input.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>
#include <storage/storage.h>

#include <stdlib.h>

#define FRAME_TICKS 33u // 30 FPS
#define MAX_FRAME_DT_MS 100u
// Only InputTypePress / InputTypeRelease are queued (see input_callback), so
// this is 2 slots per button edge: room for dozens of queued taps even if the
// app thread is ever delayed by an SD write.  The old 8-slot queue was shared
// with the device's Short/Long/Repeat events and lost Press/Release edges.
#define INPUT_QUEUE_SIZE 32u

#define SAVE_PATH_A APP_DATA_PATH("save_a.bin")
#define SAVE_PATH_B APP_DATA_PATH("save_b.bin")

// ---------------------------------------------------------------------------
// Sound cues (piezo speaker via Notification API)
// ---------------------------------------------------------------------------

static const NotificationSequence SEQ_CAST = {
    &message_note_c5,
    &message_delay_50,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_PERFECT = {
    &message_note_c5,
    &message_delay_50,
    &message_note_c6,
    &message_delay_50,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_NIBBLE = {
    &message_note_e4,
    &message_delay_25,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_BITE = {
    &message_note_e5,
    &message_delay_50,
    &message_note_a5,
    &message_delay_100,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_HOOK = {
    &message_note_a5,
    &message_delay_50,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_THRASH = {
    &message_note_d5,
    &message_delay_50,
    &message_note_d5,
    &message_delay_50,
    &message_note_d5,
    &message_delay_50,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_LANDED = {
    &message_note_c5,
    &message_delay_50,
    &message_note_e5,
    &message_delay_50,
    &message_note_g5,
    &message_delay_100,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_SPECIAL = {
    &message_note_c5,
    &message_delay_50,
    &message_note_e5,
    &message_delay_50,
    &message_note_g5,
    &message_delay_50,
    &message_note_c6,
    &message_delay_100,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_SNAP = {
    &message_note_a2,
    &message_delay_100,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_ESCAPE = {
    &message_note_b3,
    &message_delay_100,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_UI = {
    &message_note_c4,
    &message_delay_25,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_BUY = {
    &message_note_e5,
    &message_delay_50,
    &message_note_g5,
    &message_delay_50,
    &message_sound_off,
    NULL,
};

static const NotificationSequence SEQ_DENIED = {
    &message_note_b3,
    &message_delay_50,
    &message_sound_off,
    NULL,
};

// Play at most one cue per frame: the highest-priority pending event wins.
static void play_sfx(NotificationApp* notifications, uint32_t sfx) {
    const NotificationSequence* seq = NULL;
    if(sfx & GameSfxSpecial) {
        seq = &SEQ_SPECIAL;
    } else if(sfx & GameSfxPerfect) {
        seq = &SEQ_PERFECT;
    } else if(sfx & GameSfxLanded) {
        seq = &SEQ_LANDED;
    } else if(sfx & GameSfxSnap) {
        seq = &SEQ_SNAP;
    } else if(sfx & GameSfxEscape) {
        seq = &SEQ_ESCAPE;
    } else if(sfx & GameSfxBite) {
        seq = &SEQ_BITE;
    } else if(sfx & GameSfxNibble) {
        seq = &SEQ_NIBBLE;
    } else if(sfx & GameSfxHook) {
        seq = &SEQ_HOOK;
    } else if(sfx & GameSfxThrash) {
        seq = &SEQ_THRASH;
    } else if(sfx & GameSfxCast) {
        seq = &SEQ_CAST;
    } else if(sfx & GameSfxBuy) {
        seq = &SEQ_BUY;
    } else if(sfx & GameSfxDenied) {
        seq = &SEQ_DENIED;
    } else if(sfx & GameSfxUi) {
        seq = &SEQ_UI;
    }
    if(seq != NULL) {
        notification_message(notifications, seq);
    }
}

// ---------------------------------------------------------------------------
// Save data on the SD card (68 bytes, checksummed, two alternating slots)
//
// Every write goes to the slot that is NOT the newest valid one, tagged with
// generation + 1. If power is lost mid-write, the other slot still holds the
// previous complete save and wins on the next load.
// ---------------------------------------------------------------------------

typedef struct {
    uint8_t slot; // 0 = save_a.bin, 1 = save_b.bin (newest valid slot)
    uint16_t generation;
} SaveSlot;

static bool read_save_file(const char* path, SaveData* out, uint16_t* generation) {
    Storage* storage = furi_record_open(RECORD_STORAGE);
    File* file = storage_file_alloc(storage);

    uint8_t buffer[SAVE_BYTES];
    bool ok = false;
    if(storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING)) {
        size_t read = storage_file_read(file, buffer, SAVE_BYTES);
        // v1/v2 files are 68 bytes (SAVE_MIN_BYTES); v3 is 80. save_parse picks
        // the CRC offset from the version byte, so a short legacy read is fine.
        if(read >= SAVE_MIN_BYTES) {
            ok = save_parse(buffer, read, out, generation);
        }
        storage_file_close(file);
    }

    storage_file_free(file);
    furi_record_close(RECORD_STORAGE);
    return ok;
}

static bool load_save(SaveData* out, SaveSlot* slot) {
    SaveData a;
    SaveData b;
    uint16_t gen_a = 0;
    uint16_t gen_b = 0;
    bool ok_a = read_save_file(SAVE_PATH_A, &a, &gen_a);
    bool ok_b = read_save_file(SAVE_PATH_B, &b, &gen_b);

    // Wrap-safe comparison: the newer generation wins.
    if(ok_a && (!ok_b || (int16_t)(gen_a - gen_b) >= 0)) {
        *out = a;
        slot->slot = 0;
        slot->generation = gen_a;
        return true;
    }
    if(ok_b) {
        *out = b;
        slot->slot = 1;
        slot->generation = gen_b;
        return true;
    }
    return false;
}

static bool write_save(const SaveData* save, SaveSlot* slot) {
    uint8_t target = slot->slot ? 0 : 1; // overwrite the older slot
    const char* path = target ? SAVE_PATH_B : SAVE_PATH_A;
    uint16_t generation = (uint16_t)(slot->generation + 1u);

    uint8_t buffer[SAVE_BYTES];
    size_t length = save_serialize(save, generation, buffer);

    Storage* storage = furi_record_open(RECORD_STORAGE);
    File* file = storage_file_alloc(storage);
    bool ok = false;
    if(storage_file_open(file, path, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        size_t written = storage_file_write(file, buffer, length);
        storage_file_close(file);
        ok = (written == length);
    }
    storage_file_free(file);
    furi_record_close(RECORD_STORAGE);

    if(ok) {
        slot->slot = target;
        slot->generation = generation;
    }
    return ok;
}

// ---------------------------------------------------------------------------
// App state and ViewPort callbacks
// ---------------------------------------------------------------------------

typedef struct {
    GameState game;
    FuriMessageQueue* input_queue;
    FuriMutex* game_mutex;
    NotificationApp* notifications;
} PocketAnglerApp;

// Runs on the GUI thread: draw the whole screen from a snapshot of the state.
static void draw_callback(Canvas* canvas, void* context) {
    PocketAnglerApp* app = context;
    furi_check(furi_mutex_acquire(app->game_mutex, FuriWaitForever) == FuriStatusOk);
    game_draw(canvas, &app->game);
    furi_mutex_release(app->game_mutex);
}

// Runs on the GUI thread: only enqueue, never block or draw.
//
// The device emits InputTypeShort on release, and InputTypeLong/InputTypeRepeat
// while a key is held (every 150 ms).  The game only consumes Press/Release
// edges, so filter here: Short/Long/Repeat used to occupy queue slots and could
// push the Press/Release edge the game actually needs out of the small queue
// (furi_message_queue_put(..., 0) drops on full).
static void input_callback(InputEvent* input_event, void* context) {
    if(input_event->type != InputTypePress && input_event->type != InputTypeRelease) {
        return;
    }
    FuriMessageQueue* queue = context;
    furi_message_queue_put(queue, input_event, 0);
}

// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------

int32_t pocket_angler_app(void* p) {
    UNUSED(p);

    PocketAnglerApp* app = malloc(sizeof(PocketAnglerApp));
    app->input_queue = furi_message_queue_alloc(INPUT_QUEUE_SIZE, sizeof(InputEvent));
    app->game_mutex = furi_mutex_alloc(FuriMutexTypeNormal);

    game_init(&app->game, furi_get_tick());
    SaveSlot save_slot = {.slot = 1, .generation = 0}; // first write lands in slot A
    SaveData loaded;
    if(load_save(&loaded, &save_slot)) {
        app->game.save = loaded;
        app->game.save_dirty = false;
    }

    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    notification_message(app->notifications, &sequence_display_backlight_enforce_on);

    ViewPort* view_port = view_port_alloc();
    view_port_draw_callback_set(view_port, draw_callback, app);
    view_port_input_callback_set(view_port, input_callback, app->input_queue);

    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, view_port, GuiLayerFullscreen);

    uint32_t next_frame = furi_get_tick();
    uint32_t last_frame = next_frame;
    bool running = true;

    while(running) {
        // Sleep until input arrives or the next frame is due.
        uint32_t now = furi_get_tick();
        int32_t wait = (int32_t)(next_frame - now);
        if(wait < 0) wait = 0;

        // Process every queued edge before the next frame update, so a burst
        // of input (or a press/release pair for a tap) is never held back until
        // a later frame.  After the first (possibly blocking) wait, drain the
        // rest of the queue with a zero timeout.
        InputEvent event;
        FuriStatus status = furi_message_queue_get(app->input_queue, &event, (uint32_t)wait);
        while(status == FuriStatusOk) {
            furi_check(furi_mutex_acquire(app->game_mutex, FuriWaitForever) == FuriStatusOk);
            bool exit_requested =
                game_on_input(&app->game, event.key, event.type == InputTypePress);
            furi_mutex_release(app->game_mutex);

            if(exit_requested) {
                running = false;
                break;
            }
            status = furi_message_queue_get(app->input_queue, &event, 0);
        }
        if(!running) break;

        now = furi_get_tick();
        if((int32_t)(now - next_frame) >= 0) {
            uint32_t dt = now - last_frame;
            if(dt > MAX_FRAME_DT_MS) dt = MAX_FRAME_DT_MS;
            last_frame = now;

            furi_check(furi_mutex_acquire(app->game_mutex, FuriWaitForever) == FuriStatusOk);
            game_update(&app->game, dt);
            uint32_t sfx = game_take_sfx(&app->game);
            bool save_dirty = app->game.save_dirty;
            SaveData save_snapshot = app->game.save;
            app->game.save_dirty = false;
            furi_mutex_release(app->game_mutex);

            if(sfx != 0) {
                play_sfx(app->notifications, sfx);
            }
            if(save_dirty) {
                write_save(&save_snapshot, &save_slot);
            }
            // One redraw per frame; the GUI coalesces redraws anyway, and
            // calling view_port_update() per input event only contended on the
            // viewport mutex (view_port_update takes it with a 2 ms timeout).
            view_port_update(view_port);

            next_frame += FRAME_TICKS;
            if((int32_t)(next_frame - now) < 0) {
                next_frame = now + FRAME_TICKS;
            }
        }
    }

    view_port_enabled_set(view_port, false);
    gui_remove_view_port(gui, view_port);
    view_port_free(view_port);
    furi_record_close(RECORD_GUI);

    // Persist the latest state regardless of where the player left the game.
    furi_check(furi_mutex_acquire(app->game_mutex, FuriWaitForever) == FuriStatusOk);
    SaveData final_save = app->game.save;
    furi_mutex_release(app->game_mutex);
    write_save(&final_save, &save_slot);

    notification_message(app->notifications, &sequence_display_backlight_enforce_auto);
    furi_record_close(RECORD_NOTIFICATION);

    furi_mutex_free(app->game_mutex);
    furi_message_queue_free(app->input_queue);
    free(app);
    return 0;
}