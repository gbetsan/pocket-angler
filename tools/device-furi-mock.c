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
void view_port_update(ViewPort* vp) { (void)vp; }
void view_port_enabled_set(ViewPort* vp, bool e) { vp->enabled = e; }
void gui_add_view_port(Gui* gui, ViewPort* vp, int layer) { (void)gui; (void)layer; g_vp = vp; g_vp_ready = 1; }
void gui_remove_view_port(Gui* gui, ViewPort* vp) { (void)gui; (void)vp; g_vp_ready = 0; }

/* ---------------- notification ---------------- */
const NotificationMessage message_note_c5 = {0, 0};
const NotificationMessage message_note_c6 = {0, 0};
const NotificationMessage message_note_e4 = {0, 0};
const NotificationMessage message_note_e5 = {0, 0};
const NotificationMessage message_note_a5 = {0, 0};
const NotificationMessage message_note_a2 = {0, 0};
const NotificationMessage message_note_b3 = {0, 0};
const NotificationMessage message_note_d5 = {0, 0};
const NotificationMessage message_note_g5 = {0, 0};
const NotificationMessage message_note_c4 = {0, 0};
const NotificationMessage message_sound_off = {0, 0};
const NotificationMessage message_delay_25 = {1, 25};
const NotificationMessage message_delay_50 = {1, 50};
const NotificationMessage message_delay_100 = {1, 100};
static const NotificationMessage mock_dummy_msg = {0, 0};
const NotificationSequence sequence_display_backlight_enforce_on = {&mock_dummy_msg, NULL};
const NotificationSequence sequence_display_backlight_enforce_auto = {&mock_dummy_msg, NULL};

int g_sfx_calls = 0;
int g_sfx_total_ms = 0;
int g_sfx_max_queue = 0;
void notification_message(NotificationApp* app, const NotificationSequence* seq) {
    (void)app;
    int dur = 0;
    for(int i = 0; (*seq)[i] != NULL; i++) dur += (*seq)[i]->delay_ms;
    g_sfx_calls++;
    g_sfx_total_ms += dur;
    if(getenv("SOUND_BLOCK")) usleep((useconds_t)dur * 1000);
    if(dur > g_sfx_max_queue) g_sfx_max_queue = dur;
}

/* ---------------- storage: no save file ---------------- */
struct Storage { int x; };
struct File { int x; };
Storage* storage_alloc(void) { static Storage s; return &s; }
File* storage_file_alloc(Storage* s) { (void)s; return calloc(1, sizeof(File)); }
void storage_file_free(File* f) { free(f); }
bool storage_file_open(File* f, const char* path, int a, int m) { (void)f; (void)path; (void)a; (void)m; return false; }
void storage_file_close(File* f) { (void)f; }
size_t storage_file_read(File* f, void* b, size_t n) { (void)f; (void)b; (void)n; return 0; }
size_t storage_file_write(File* f, const void* b, size_t n) { (void)f; (void)b; return n; }
