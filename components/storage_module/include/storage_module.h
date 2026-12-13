#pragma once
#include "esp_err.h"
#define BOOK_DIR "/sdcard/books/"
#define BOOK_LIMIT 64
#define BOOK_PATH_SIZE 280
typedef struct {
    unsigned count;
    char path[BOOK_LIMIT][BOOK_PATH_SIZE];
} library_t;
esp_err_t storage_scan(library_t *library);
esp_err_t storage_prepare_books(void);
esp_err_t storage_unmount(void);
