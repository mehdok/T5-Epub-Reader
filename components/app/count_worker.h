#pragma once
#include "epub_rich.h"

// Only the coordinator submits or collects work. The staging buffer and
// document belong exclusively to the worker until poll or drain completes.
#ifdef ESP_PLATFORM
bool count_worker_poll(const char *path, unsigned index, char *out, size_t size,
                       rich_document_t *doc, esp_err_t *result);
void count_worker_drain(void);
#else
static inline bool count_worker_poll(const char *path, unsigned index, char *out, size_t size,
                                     rich_document_t *doc, esp_err_t *result)
{
    *result = epub_read_document(path, index, out, size, NULL, doc);
    return true;
}
static inline void count_worker_drain(void) {}
#endif
