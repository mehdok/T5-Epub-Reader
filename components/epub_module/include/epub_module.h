#ifndef EPUB_MODULE_H
#define EPUB_MODULE_H

#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Read the zero-based chapter in the linear spine of a DRM-free EPUB.
 *
 * The EPUB file is read through the given VFS path. The output is NUL-terminated
 * UTF-8 prose with block breaks represented by newlines. An empty chapter can
 * succeed with an empty string. ESP_ERR_NOT_FOUND means index is past the spine.
 * Chapters can contain up to 2 MiB of XHTML before normalization.
 * ESP_ERR_INVALID_SIZE indicates a resource limit or insufficient capacity.
 * On failure, an output buffer with nonzero capacity holds an empty string.
 */
esp_err_t epub_read_chapter(const char *path, unsigned index, char *out, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif
