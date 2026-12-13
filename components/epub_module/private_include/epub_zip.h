#ifndef EPUB_ZIP_H
#define EPUB_ZIP_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "esp_err.h"

#define EPUB_PATH_CAPACITY 512

typedef struct {
    FILE *file;
    uint32_t directory_start;
    uint32_t directory_end;
    unsigned entry_count;
} epub_zip_t;

esp_err_t epub_zip_open(epub_zip_t *zip, FILE *file);
esp_err_t epub_zip_read(epub_zip_t *zip, const char *path, size_t limit,
                        char **data, size_t *length);

#endif
