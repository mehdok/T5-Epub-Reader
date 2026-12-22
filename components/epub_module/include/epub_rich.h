#pragma once
#include "epub_module.h"
#include "rich_text.h"

// Document must be zero initialized. Release it before discarding the owner.
void epub_document_clear(rich_document_t *doc);
esp_err_t epub_read_document(const char *path, unsigned index, char *out, size_t capacity,
                             epub_contents_t *contents, rich_document_t *doc);
esp_err_t epub_resource_read(const char *book, const char *path, char **data, size_t *length);
esp_err_t epub_resource_chapter(const char *book, const char *path, unsigned *index);
