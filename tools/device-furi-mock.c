#define _GNU_SOURCE
#include "furi.h"
#include "gui/gui.h"
#include "notification/notification.h"
#include "notification/notification_messages.h"
#include "storage/storage.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

/* ---------------- fake clock + condvar ---------------- */
uint32_t g_now = 1000;
int g_put_dropped = 0;
volatile int g_hold_main = 0;
pthread_mutex_t g_clock_mu = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t g_clock_cv = PTHREAD_COND_INITIALIZER;

uint32_t furi_get_tick(void) {
    pthread_mutex_lock(&g_clock_mu);
    uint32_t t = g_now;
    pthread_mutex_unlock(&g_clock_mu);
    return t;
}
void mock_fail(const char* what) { fprintf(stderr, "MOCK FAIL: %s\n", what); abort(); }
void mock_release_main(void) { pthread_mutex_lock(&g_clock_mu); g_hold_main = 0; pthread_cond_broadcast(&g_clock_cv); pthread_mutex_unlock(&g_clock_mu); }
void mock_clock_advance(uint32_t ms) {
    pthread_mutex_lock(&g_clock_mu);
    g_now += ms;
    pthread_cond_broadcast(&g_clock_cv);
    pthread_mutex_unlock(&g_clock_mu);
}

/* ---------------- firmware pipeline model ---------------- */
/*
 * Citations (flipperzero-firmware 1.5.1):
 *  - applications/services/input/input.c:36-51  press timer: +1 every 150 ms,
 *    Long when press_counter==2 (300 ms), Repeat when >2 (every 150 ms);
 *    input.c:137-155 release: Short if press_counter < 2, then Release.
 *  - applications/services/gui/gui.c:51 gui_input_events_callback put with
 *    FuriWaitForever into an 8-slot queue (gui.c:542); gui.c:273-339
 *    gui_input() complementarity check; gui.c:314-325 view_port_input();
 *    gui.c:243-271 gui_redraw(); gui.c:56-66 view_port_draw();
 *    gui.c:556-573 gui_srv() processes INPUT then DRAW.
 *  - applications/services/gui/view_port.c:222-234 view_port_input takes
 *    view_port->mutex with FuriWaitForever; view_port.c:182-193
 *    view_port_update takes it with a 2-tick timeout and logs a lockup warning
 *    on failure.
 *  - applications/services/notification/notification_app_api.c:6-13
 *    notification_message() puts with FuriWaitForever; notification_app.c:517
 *    the queue is 8 messages; notification_app.c:329 the delay runs on the
 *    notification service thread.
 */
int g_fw_mode = 0;
int g_gui_q_overflows = 0;
int g_gui_discarded = 0;
int g_vp_lockup_warnings = 0;
int g_notif_calls = 0, g_notif_max_depth = 0, g_notif_blocked = 0, g_notif_max_dur = 0;
int g_storage_stalls = 0, g_storage_stall_ms = 0;
static int g_storage_latency = 0;

static InputEvent g_gui_q[8];
static uint32_t g_gui_q_count = 0;
static uint32_t g_gui_q_head = 0;
static uint8_t g_gui_ongoing_input = 0;
static ViewPort* g_gui_ongoing_vp = NULL;
static ViewPort* g_fw_vp = NULL;
static volatile int g_vp_held = 0;
static volatile int g_gui_draw_req = 0;

/* notification queue (8 messages, notification_app.c:517) */
static uint32_t g_notif_q[8];
static uint32_t g_notif_q_count = 0, g_notif_q_head = 0;
static uint32_t g_notif_remaining = 0;

/* input service pin states (6 keys), input.c:17-27 */
typedef struct {
    bool pressed;
    bool timer_on;
    uint32_t next_timer;
    int press_counter;
} MockPin;
static MockPin g_pins[6];
static int g_input_key_ok = 4;

static void gui_queue_put(const InputEvent* ev) {
    if(g_gui_q_count >= 8) {
        g_gui_q_overflows++;
        return;
    }
    uint32_t tail = (g_gui_q_head + g_gui_q_count) % 8;
    g_gui_q[tail] = *ev;
    g_gui_q_count++;
}

static void input_service_emit(InputKey key, InputType type) {
    InputEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.key = key;
    ev.type = type;
    gui_queue_put(&ev);
}

void mock_fw_enable(void) {
    g_fw_mode = 1;
}

void mock_input_pin(InputKey key, bool pressed) {
    int k = (int)key;
    if(k < 0 || k >= 6) return;
    uint32_t now = furi_get_tick();
    if(pressed) {
        g_pins[k].timer_on = true;
        g_pins[k].press_counter = 0;
        g_pins[k].next_timer = now + 150; // INPUT_PRESS_TICKS = 150
        input_service_emit(key, InputTypePress);
    } else {
        g_pins[k].timer_on = false;
        if(g_pins[k].press_counter < 2) { // INPUT_LONG_PRESS_COUNTS = 2
            input_service_emit(key, InputTypeShort);
        }
        g_pins[k].press_counter = 0;
        input_service_emit(key, InputTypeRelease);
    }
}

/* Mirrors gui.c:273-339 (gui_input) for the single enabled fullscreen VP. */
static void fw_gui_input(InputEvent* ev) {
    uint8_t key_bit = (uint8_t)(1u << ev->key);
    if(ev->type == InputTypeRelease) {
        g_gui_ongoing_input &= (uint8_t)~key_bit;
    } else if(ev->type == InputTypePress) {
        g_gui_ongoing_input |= key_bit;
    } else if(!(g_gui_ongoing_input & key_bit)) {
        g_gui_discarded++;
        return;
    }

    ViewPort* vp = g_fw_vp;
    if(!(g_gui_ongoing_input & (uint8_t)~key_bit) && ev->type == InputTypePress) {
        g_gui_ongoing_vp = vp;
    }
    if(vp && vp == g_gui_ongoing_vp) {
        mock_viewport_hold();
        if(vp->input_cb) vp->input_cb(ev, vp->input_ctx);
        mock_viewport_release();
    } else if(g_gui_ongoing_vp && ev->type == InputTypeRelease) {
        mock_viewport_hold();
        if(g_gui_ongoing_vp->input_cb)
            g_gui_ongoing_vp->input_cb(ev, g_gui_ongoing_vp->input_ctx);
        mock_viewport_release();
    }
}

void mock_gui_drain(void) {
    while(g_gui_q_count > 0) {
        InputEvent ev = g_gui_q[g_gui_q_head];
        g_gui_q_head = (g_gui_q_head + 1) % 8;
        g_gui_q_count--;
        fw_gui_input(&ev);
    }
}

int mock_gui_draw_requested(void) {
    return g_gui_draw_req != 0;
}
void mock_gui_clear_draw(void) {
    g_gui_draw_req = 0;
}

void mock_viewport_hold(void) {
    g_vp_held = 1;
}
void mock_viewport_release(void) {
    g_vp_held = 0;
}

void mock_set_storage_latency(uint32_t ms) {
    g_storage_latency = (int)ms;
}

static void mock_block_app(uint32_t ms) {
    if(!g_fw_mode || ms == 0) return;
    g_storage_stalls++;
    g_storage_stall_ms += (int)ms;
    pthread_mutex_lock(&g_clock_mu);
    uint32_t target = g_now + ms;
    while((int32_t)(g_now - target) < 0) pthread_cond_wait(&g_clock_cv, &g_clock_mu);
    pthread_mutex_unlock(&g_clock_mu);
}

/* Called by the test thread once per fake millisecond. */
void mock_fw_advance(uint32_t ms) {
    for(uint32_t i = 0; i < ms; i++) {
        // input service press timers (150 ms cadence, input.c:36-51)
        for(int k = 0; k < 6; k++) {
            if(!g_pins[k].timer_on) continue;
            if((int32_t)(g_now - g_pins[k].next_timer) >= 0) {
                g_pins[k].next_timer += 150;
                g_pins[k].press_counter++;
                if(g_pins[k].press_counter == 2) { // INPUT_LONG_PRESS_COUNTS
                    input_service_emit((InputKey)k, InputTypeLong);
                } else if(g_pins[k].press_counter > 2) {
                    g_pins[k].press_counter--;
                    input_service_emit((InputKey)k, InputTypeRepeat);
                }
            }
        }
        // notification service thread: consume the head cue for 1 ms
        pthread_mutex_lock(&g_clock_mu);
        if(g_notif_q_count > 0) {
            if(g_notif_remaining == 0) g_notif_remaining = g_notif_q[g_notif_q_head];
            if(g_notif_remaining > 0) g_notif_remaining--;
            if(g_notif_remaining == 0) {
                g_notif_q_head = (g_notif_q_head + 1) % 8;
                g_notif_q_count--;
                pthread_cond_broadcast(&g_clock_cv);
            }
        }
        pthread_mutex_unlock(&g_clock_mu);
        // advance one tick of the fake clock
        mock_clock_advance(1);
    }
}

void mock_fw_reset_stats(void) {
    g_gui_q_overflows = 0;
    g_gui_discarded = 0;
    g_vp_lockup_warnings = 0;
    g_notif_calls = g_notif_max_depth = g_notif_blocked = g_notif_max_dur = 0;
    g_storage_stalls = 0;
    g_storage_stall_ms = 0;
}

void mock_fw_dump_stats(const char* tag) {
    printf("%s: gui_q_overflows=%d gui_discarded=%d vp_lockup_warnings=%d notif_calls=%d notif_max_depth=%d notif_blocked=%d notif_max_dur=%d storage_stalls=%d storage_stall_ms=%d\n",
           tag, g_gui_q_overflows, g_gui_discarded, g_vp_lockup_warnings, g_notif_calls,
           g_notif_max_depth, g_notif_blocked, g_notif_max_dur, g_storage_stalls,
           g_storage_stall_ms);
}

/* ---------------- mutex ---------------- */
struct FuriMutex { pthread_mutex_t mu; };
FuriMutex* furi_mutex_alloc(FuriMutexType t) {
    (void)t; FuriMutex* m = malloc(sizeof(*m));
    pthread_mutexattr_t a; pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&m->mu, &a); pthread_mutexattr_destroy(&a);
    return m;
}
FuriStatus furi_mutex_acquire(FuriMutex* m, uint32_t timeout) {
    (void)timeout; pthread_mutex_lock(&m->mu); return FuriStatusOk;
}
FuriStatus furi_mutex_release(FuriMutex* m) { pthread_mutex_unlock(&m->mu); return FuriStatusOk; }
void furi_mutex_free(FuriMutex* m) { pthread_mutex_destroy(&m->mu); free(m); }

/* ---------------- message queue with fake-clock timeout ---------------- */
struct FuriMessageQueue {
    uint32_t capacity, size, count, head;
    uint8_t* data;
};
FuriMessageQueue* furi_message_queue_alloc(uint32_t count, uint32_t size) {
    FuriMessageQueue* q = calloc(1, sizeof(*q));
    q->capacity = count; q->size = size; q->data = calloc(count, size);
    return q;
}
void furi_message_queue_free(FuriMessageQueue* q) { free(q->data); free(q); }
FuriStatus furi_message_queue_put(FuriMessageQueue* q, const void* msg, uint32_t timeout) {
    (void)timeout;
    pthread_mutex_lock(&g_clock_mu);
    if(q->count == q->capacity) { g_put_dropped++; pthread_mutex_unlock(&g_clock_mu); return -3; }
    uint32_t tail = (q->head + q->count) % q->capacity;
    memcpy(q->data + tail * q->size, msg, q->size);
    q->count++;
    pthread_cond_broadcast(&g_clock_cv);
    pthread_mutex_unlock(&g_clock_mu);
    return FuriStatusOk;
}
FuriStatus furi_message_queue_get(FuriMessageQueue* q, void* msg, uint32_t timeout) {
    pthread_mutex_lock(&g_clock_mu);
    uint32_t deadline = g_now + timeout;
    while(g_hold_main) pthread_cond_wait(&g_clock_cv, &g_clock_mu);
    while(q->count == 0) {
        if(timeout == 0) { pthread_mutex_unlock(&g_clock_mu); return -3; }
        if((int32_t)(g_now - deadline) >= 0) { pthread_mutex_unlock(&g_clock_mu); return -2; }
        pthread_cond_wait(&g_clock_cv, &g_clock_mu);
    }
    memcpy(msg, q->data + q->head * q->size, q->size);
    q->head = (q->head + 1) % q->capacity;
    q->count--;
    pthread_mutex_unlock(&g_clock_mu);
    return FuriStatusOk;
}

/* ---------------- records ---------------- */
static int dummy_storage, dummy_notif, dummy_gui;
void* furi_record_open(const char* name) {
    if(strcmp(name, RECORD_STORAGE) == 0) return &dummy_storage;
    if(strcmp(name, RECORD_NOTIFICATION) == 0) return &dummy_notif;
    if(strcmp(name, RECORD_GUI) == 0) return &dummy_gui;
    return &dummy_gui;
}
void furi_record_close(const char* name) { (void)name; }

/* ---------------- viewport ---------------- */
ViewPort* g_vp = NULL;
volatile int g_vp_ready = 0;
ViewPort* view_port_alloc(void) { return calloc(1, sizeof(ViewPort)); }
void view_port_free(ViewPort* vp) { free(vp); }
void view_port_draw_callback_set(ViewPort* vp, ViewPortDrawCallback cb, void* ctx) { vp->draw_cb = cb; vp->draw_ctx = ctx; }
void view_port_input_callback_set(ViewPort* vp, ViewPortInputCallback cb, void* ctx) { vp->input_cb = cb; vp->input_ctx = ctx; }
void view_port_update(ViewPort* vp) {
    if(g_fw_mode) {
        // view_port.c:182-193: acquire view_port->mutex with a 2-tick timeout;
        // if the GUI thread holds it (in view_port_input/view_port_draw) the
        // firmware logs a lockup warning, then still calls gui_update().
        if(g_vp_held) g_vp_lockup_warnings++;
        g_gui_draw_req = 1;
        return;
    }
    (void)vp;
}
void view_port_enabled_set(ViewPort* vp, bool e) { vp->enabled = e; }
void gui_add_view_port(Gui* gui, ViewPort* vp, int layer) { (void)gui; (void)layer; g_vp = vp; g_fw_vp = vp; g_vp_ready = 1; }
void gui_remove_view_port(Gui* gui, ViewPort* vp) { (void)gui; (void)vp; g_vp_ready = 0; }

/* ---------------- notification ---------------- */
#define MOCK_NOTE(name, hz) \
    const NotificationMessage message_note_##name = { \
        .type = NotificationMessageTypeSoundOn, \
        .data.sound.frequency = (hz), \
        .data.sound.volume = 1.0f, \
    }
MOCK_NOTE(c4, 261.63f);
MOCK_NOTE(c5, 523.25f);
MOCK_NOTE(c6, 1046.50f);
MOCK_NOTE(e4, 329.63f);
MOCK_NOTE(e5, 659.25f);
MOCK_NOTE(a2, 110.00f);
MOCK_NOTE(a5, 880.00f);
MOCK_NOTE(b3, 246.94f);
MOCK_NOTE(d5, 587.33f);
MOCK_NOTE(g5, 783.99f);
#undef MOCK_NOTE
const NotificationMessage message_sound_off = {.type = NotificationMessageTypeSoundOff};
const NotificationMessage message_vibro_on = {
    .type = NotificationMessageTypeVibro,
    .data.vibro.on = true,
};
const NotificationMessage message_vibro_off = {
    .type = NotificationMessageTypeVibro,
    .data.vibro.on = false,
};
#define MOCK_DELAY(name, ms) \
    const NotificationMessage message_delay_##name = { \
        .type = NotificationMessageTypeDelay, \
        .data.delay.length = (ms), \
    }
MOCK_DELAY(1, 1u);
MOCK_DELAY(10, 10u);
MOCK_DELAY(25, 25u);
MOCK_DELAY(50, 50u);
MOCK_DELAY(100, 100u);
MOCK_DELAY(250, 250u);
MOCK_DELAY(500, 500u);
MOCK_DELAY(1000, 1000u);
#undef MOCK_DELAY
const NotificationMessage message_display_backlight_enforce_on = {
    .type = NotificationMessageTypeLedDisplayBacklightEnforceOn,
};
const NotificationMessage message_display_backlight_enforce_auto = {
    .type = NotificationMessageTypeLedDisplayBacklightEnforceAuto,
};
const NotificationSequence sequence_display_backlight_enforce_on = {
    &message_display_backlight_enforce_on,
    NULL,
};
const NotificationSequence sequence_display_backlight_enforce_auto = {
    &message_display_backlight_enforce_auto,
    NULL,
};
const NotificationSequence sequence_reset_vibro = {&message_vibro_off, NULL};

int g_sfx_calls = 0;
int g_sfx_total_ms = 0;
int g_sfx_max_queue = 0;
/* Per-notification_message sequence recorder (host proof).  A sequence is a
 * serial list of messages on the notification thread: a delay keeps the
 * current speaker/vibrator state for its duration, so vibro and sound overlap
 * in time exactly as notification_app.c:notification_process_notification_message
 * executes them. */
int g_sfx_pulses = 0; /* vibrator on-edges since reset */
int g_sfx_vibro_on_ms = 0; /* total vibrator on-time since reset */
int g_sfx_vibro_edges = 0; /* on-edges in all sequences since reset */
int g_sfx_speaker_calls = 0; /* sequences that touched the speaker */
int g_sfx_stuck = 0; /* sequences ending with vibro still on */
int g_last_pulses = 0;
int g_last_on_ms = 0;
int g_last_total_ms = 0;
int g_last_speaker = 0;
int g_last_light = 0;
int g_last_ends_vibro_off = 0;
int g_vibro_state = 0;

void mock_sfx_reset(void) {
    g_sfx_calls = 0;
    g_sfx_total_ms = 0;
    g_sfx_max_queue = 0;
    g_sfx_pulses = 0;
    g_sfx_vibro_on_ms = 0;
    g_sfx_vibro_edges = 0;
    g_sfx_speaker_calls = 0;
    g_sfx_stuck = 0;
    g_last_pulses = 0;
    g_last_on_ms = 0;
    g_last_total_ms = 0;
    g_last_speaker = 0;
    g_last_light = 0;
    g_last_ends_vibro_off = 0;
    g_vibro_state = 0;
}

void notification_message(NotificationApp* app, const NotificationSequence* seq) {
    (void)app;
    int t = 0;
    int pulses = 0, on_ms = 0, edges = 0;
    int on_since = 0;
    bool vib = false;
    bool speaker = false, light = false;
    int last_type = -1;
    for(int i = 0; (*seq)[i] != NULL; i++) {
        const NotificationMessage* m = (*seq)[i];
        last_type = (int)m->type;
        switch(m->type) {
        case NotificationMessageTypeVibro:
            if(m->data.vibro.on) {
                if(!vib) {
                    vib = true;
                    pulses++;
                    edges++;
                    on_since = t;
                }
            } else {
                if(vib) {
                    on_ms += t - on_since;
                    vib = false;
                }
            }
            break;
        case NotificationMessageTypeSoundOn:
            speaker = true;
            break;
        case NotificationMessageTypeSoundOff:
            break;
        case NotificationMessageTypeDelay:
            t += (int)m->data.delay.length;
            break;
        case NotificationMessageTypeLedRed:
        case NotificationMessageTypeLedGreen:
        case NotificationMessageTypeLedBlue:
        case NotificationMessageTypeLedBlinkStart:
        case NotificationMessageTypeLedBlinkStop:
        case NotificationMessageTypeLedBlinkColor:
        case NotificationMessageTypeLedDisplayBacklight:
            light = true;
            break;
        default:
            break;
        }
    }
    if(vib) {
        // A sequence that leaves the vibrator on (no trailing vibro_off): the
        // firmware reset layer would stop it at the end of the sequence, but
        // the app must never rely on that implicit reset.
        on_ms += t - on_since;
    }
    int dur = t;
    g_last_pulses = pulses;
    g_last_on_ms = on_ms;
    g_last_total_ms = dur;
    g_last_speaker = speaker ? 1 : 0;
    g_last_light = light ? 1 : 0;
    g_last_ends_vibro_off = (last_type == (int)NotificationMessageTypeVibro && !vib && pulses > 0) ? 1 : 0;
    g_vibro_state = vib ? 1 : 0;
    if(g_fw_mode) {
        // notification_app_api.c:6-13 puts with FuriWaitForever; the queue is
        // 8 messages (notification_app.c:517).  Block the APP thread when full.
        pthread_mutex_lock(&g_clock_mu);
        while(g_notif_q_count >= 8) {
            g_notif_blocked++;
            pthread_cond_wait(&g_clock_cv, &g_clock_mu);
        }
        g_notif_q[(g_notif_q_head + g_notif_q_count) % 8] = (dur > 0) ? (uint32_t)dur : 1u;
        g_notif_q_count++;
        if((int)g_notif_q_count > g_notif_max_depth) g_notif_max_depth = (int)g_notif_q_count;
        g_notif_calls++;
        if(dur > g_notif_max_dur) g_notif_max_dur = dur;
        pthread_cond_broadcast(&g_clock_cv);
        pthread_mutex_unlock(&g_clock_mu);
        return;
    }
    g_sfx_calls++;
    g_sfx_total_ms += dur;
    g_sfx_pulses += pulses;
    g_sfx_vibro_edges += edges;
    g_sfx_vibro_on_ms += on_ms;
    if(speaker) g_sfx_speaker_calls++;
    if(vib) g_sfx_stuck++;
    if(getenv("SOUND_BLOCK")) usleep((useconds_t)dur * 1000);
    if(dur > g_sfx_max_queue) g_sfx_max_queue = dur;
}

/* ---------------- storage: no save file ---------------- */
struct Storage { int x; };
struct File { int x; };
Storage* storage_alloc(void) { static Storage s; return &s; }
File* storage_file_alloc(Storage* s) { (void)s; return calloc(1, sizeof(File)); }
void storage_file_free(File* f) { free(f); }
bool storage_file_open(File* f, const char* path, int a, int m) {
    (void)f; (void)path; (void)m;
    if(g_fw_mode && a == FSAM_WRITE) {
        mock_block_app((uint32_t)g_storage_latency);
        return true;
    }
    return false;
}
void storage_file_close(File* f) { (void)f; }
size_t storage_file_read(File* f, void* b, size_t n) { (void)f; (void)b; (void)n; return 0; }
size_t storage_file_write(File* f, const void* b, size_t n) { (void)f; (void)b; return n; }
