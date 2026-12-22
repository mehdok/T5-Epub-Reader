#ifndef EPUB_MODULE_H
#define EPUB_MODULE_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char title[160], author[96];
    bool has_cover;
} epub_metadata_t;

// Pass NULL for image to read only metadata. Otherwise free the returned
// encoded image after use. A book without a cover returns a NULL image.
esp_err_t epub_metadata_read(const char *path, epub_metadata_t *metadata, char **image, size_t *bytes);

enum { EPUB_TOC_LIMIT = 512 };
typedef struct {
    char label[160], fragment[96];
    uint32_t chapter, offset; // UINT32_MAX means unresolved.
    bool nested;
} epub_section_t;

typedef struct {
    char title[160];
    unsigned count;
    bool numbered, truncated;
    epub_section_t entries[EPUB_TOC_LIMIT];
} epub_contents_t;

// Caller owns the index. Allocate it in PSRAM, never on a task stack.
esp_err_t epub_contents_load(const char *path, epub_contents_t *contents);
// Resolve all matching anchors while normalizing this chapter.
esp_err_t epub_read_indexed(const char *path, unsigned index, char *out, size_t capacity,
                            epub_contents_t *contents);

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
