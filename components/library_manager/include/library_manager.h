#pragma once
#include "storage_module.h"
#include "epub_module.h"
#include "cover_bitmap.h"
#include "rich_text.h"
#include "library_preferences.h"

typedef struct {
    const char *path, *title, *author;
    unsigned chapter;
} library_book_t;

// Single owner. Mount before scanning and close before swapping cards.
// Borrowed strings remain valid until the next scan or close.
esp_err_t library_rescan(void);
// Start with only the saved book. Rescan before displaying the library.
bool library_resume(const char *path);
// Called under exclusive web ownership before a delete or rename.
void library_invalidate(const char *path);
void library_close(void);
unsigned library_count(void);
bool library_partial(void);
const char *library_path(unsigned index);
// Never reads the card. Returns NULL until a title is available in memory.
const char *library_cached_title(unsigned index);
int library_find(const char *path);
bool library_get_book(unsigned index, library_book_t *out);
bool library_get_cover(unsigned index, cover_bitmap_t *out);
void library_progress_changed(unsigned index);
void library_sort(library_order_t order);
void library_sort_progress(library_order_t order, void (*report)(unsigned percent));
int library_search(const char *query, unsigned start);
esp_err_t library_flush(void);
esp_err_t library_contents_load(const char *path, epub_contents_t *out);

// Read into an empty document. A miss leaves it empty. Only complete rich
// extractions are persisted. The caller retains ownership on write failure.
bool library_chapter_load(const char *book, unsigned chapter, char *text, size_t capacity,
                          rich_document_t *doc);
bool library_chapter_save(const char *book, unsigned chapter, const char *text,
                          const rich_document_t *doc);

// The caller frees the returned grayscale raster. Measurement may read only the header.
uint8_t *library_figure(const char *book, rich_resource_t *item, bool paint);
