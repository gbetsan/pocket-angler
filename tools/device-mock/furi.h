#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <input/input.h>

#define FuriWaitForever 0xFFFFFFFFU
#define FuriStatusOk 0
typedef int32_t FuriStatus;
typedef struct FuriMutex FuriMutex;
typedef struct FuriMessageQueue FuriMessageQueue;
typedef enum { FuriMutexTypeNormal = 0, FuriMutexTypeRecursive = 1 } FuriMutexType;
#define UNUSED(x) (void)(x)
#define RECORD_STORAGE "storage"
#define RECORD_NOTIFICATION "notification"
#define RECORD_GUI "gui"

uint32_t furi_get_tick(void);
#define furi_check(c) do { if(!(c)) { extern void mock_fail(const char*); mock_fail(#c); } } while(0)
FuriMutex* furi_mutex_alloc(FuriMutexType t);
FuriStatus furi_mutex_acquire(FuriMutex* m, uint32_t timeout);
FuriStatus furi_mutex_release(FuriMutex* m);
void furi_mutex_free(FuriMutex* m);
FuriMessageQueue* furi_message_queue_alloc(uint32_t count, uint32_t size);
void furi_message_queue_free(FuriMessageQueue* q);
FuriStatus furi_message_queue_put(FuriMessageQueue* q, const void* msg, uint32_t timeout);
FuriStatus furi_message_queue_get(FuriMessageQueue* q, void* msg, uint32_t timeout);
void* furi_record_open(const char* name);
void furi_record_close(const char* name);

// ---------------------------------------------------------------------------
// Faithful firmware-pipeline model (tools/device-furi-fw.c).  Off unless the
// test calls mock_fw_enable().  See tools/device-furi-mock.c for citations.
// ---------------------------------------------------------------------------
void mock_fw_enable(void);
void mock_fw_advance(uint32_t ms);
void mock_input_pin(InputKey key, bool pressed);
void mock_set_storage_latency(uint32_t ms);
void mock_gui_drain(void);
int mock_gui_draw_requested(void);
void mock_gui_clear_draw(void);
void mock_viewport_hold(void);
void mock_viewport_release(void);
void mock_fw_reset_stats(void);
void mock_fw_dump_stats(const char* tag);

extern int g_fw_mode;
extern int g_gui_q_overflows;
extern int g_gui_discarded;
extern int g_vp_lockup_warnings;
extern int g_notif_calls, g_notif_max_depth, g_notif_blocked, g_notif_max_dur;
extern int g_storage_stalls, g_storage_stall_ms;
extern uint32_t g_now;
