#pragma once
#include "library_manager.h"

#ifndef READER_CACHE_ROOT
#define READER_CACHE_ROOT "/sdcard/reader"
#endif
#define CACHE_DIR READER_CACHE_ROOT "/cache"

typedef struct {
    char path[BOOK_PATH_SIZE];
    uint32_t size, modified;
} book_id_t;

typedef struct {
    book_id_t id;
    epub_metadata_t meta;
    unsigned chapter;
    bool checked, indexed, progress_known;
} catalog_entry_t;

bool cache_identity(book_id_t *id);
bool cache_read_index(catalog_entry_t **entries, unsigned count);
bool cache_save_index(catalog_entry_t **entries, unsigned count);
void cache_remove_assets(const book_id_t *id);
bool cache_cover_read(const book_id_t *id, cover_bitmap_t *out);
void cache_cover_write(const book_id_t *id, const cover_bitmap_t *cover);
bool cover_png(uint8_t *data, size_t length, int w, int h, cover_bitmap_t *out);
bool cover_render(char *image, size_t length, cover_bitmap_t *out);
