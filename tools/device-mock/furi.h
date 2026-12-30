#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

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
