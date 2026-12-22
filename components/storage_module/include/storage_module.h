#pragma once
#include "esp_err.h"
#ifndef BOOK_DIR
#define BOOK_DIR "/sdcard/books/"
#endif
#define BOOK_PATH_SIZE 280
esp_err_t storage_mount(void);
esp_err_t storage_prepare_books(void);
esp_err_t storage_unmount(void);
