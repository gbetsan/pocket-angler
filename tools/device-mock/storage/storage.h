#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#define APP_DATA_PATH(x) "/tmp/pocket_angler_test/" x
typedef struct Storage Storage;
typedef struct File File;
#define FSAM_READ 1
#define FSAM_WRITE 2
#define FSOM_OPEN_EXISTING 4
#define FSOM_CREATE_ALWAYS 8
Storage* storage_alloc(void);
File* storage_file_alloc(Storage* s);
void storage_file_free(File* f);
bool storage_file_open(File* f, const char* path, int access, int mode);
void storage_file_close(File* f);
size_t storage_file_read(File* f, void* buf, size_t n);
size_t storage_file_write(File* f, const void* buf, size_t n);
