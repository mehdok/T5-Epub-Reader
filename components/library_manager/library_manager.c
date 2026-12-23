#include "document_format.h"
#include "pdf_module.h"
#include "cache.h"
#include "settings.h"
#include "esp_heap_caps.h"
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static catalog_entry_t **books;
static unsigned count, capacity;
static bool partial, dirty;
static library_order_t order;

static int compare(const void *lhs, const void *rhs)
{
    const catalog_entry_t *a = *(catalog_entry_t *const *)lhs, *b = *(catalog_entry_t *const *)rhs;
    int result = 0;
    if (order == LIBRARY_AUTHOR) result = strcasecmp(a->meta.author, b->meta.author);
    if (!result && order != LIBRARY_FILENAME)
        result = strcasecmp(*a->meta.title ? a->meta.title : a->id.path + strlen(BOOK_DIR),
                            *b->meta.title ? b->meta.title : b->id.path + strlen(BOOK_DIR));
    if (!result) result = strcasecmp(a->id.path, b->id.path);
    return result ? result : strcmp(a->id.path, b->id.path);
}

unsigned library_count(void) { return count; }
bool library_partial(void) { return partial; }
const char *library_path(unsigned i) { return i < count ? books[i]->id.path : NULL; }

const char *library_cached_title(unsigned i)
{
    if (i >= count || !books[i]->indexed || !*books[i]->meta.title) return NULL;
    return books[i]->meta.title;
}

int library_find(const char *path)
{
    if (!path) return -1;
    if (order != LIBRARY_FILENAME) {
        for (unsigned i = 0; i < count; ++i)
            if (!strcmp(path, books[i]->id.path)) return (int)i;
        return -1;
    }
    unsigned lo = 0, hi = count;
    while (lo < hi) {
        unsigned mid = lo + (hi-lo)/2;
        int diff = strcasecmp(path, books[mid]->id.path);
        if (!diff) diff = strcmp(path, books[mid]->id.path);
        if (!diff) return (int)mid;
        if (diff < 0) hi = mid;
        else lo = mid + 1;
    }
    return -1;
}

void library_close(void)
{
    for (unsigned i = 0; i < count; ++i) free(books[i]);
    free(books);
    books = NULL;
    count = capacity = 0;
    dirty = partial = false;
    order = LIBRARY_FILENAME;
}

static bool append_book(const char *name)
{
    const unsigned caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
#ifdef ESP_PLATFORM
    // Keep room for the archive, chapter text, display and networking.
    if (heap_caps_get_free_size(caps) < 3U * 1024 * 1024) return false;
#endif
    if (count == capacity) {
        unsigned next = capacity ? capacity * 2 : 32;
        catalog_entry_t **grown = heap_caps_malloc(next * sizeof(*books), caps);
        if (!grown) return false;
        if (count) memcpy(grown, books, count * sizeof(*books));
        free(books);
        books = grown;
        capacity = next;
    }
    catalog_entry_t *item = heap_caps_malloc(sizeof(*item), caps);
    if (!item) return false;
    memset(item, 0, sizeof(*item));
    strcpy(item->id.path, BOOK_DIR);
    strcat(item->id.path, name);
    books[count++] = item;
    return true;
}

bool library_resume(const char *path)
{
    if (count || !path || strncmp(path, BOOK_DIR, strlen(BOOK_DIR)) ||
        strlen(path) >= BOOK_PATH_SIZE) return false;
    const char *name = path + strlen(BOOK_DIR);
    if (name[0] == '.' || strpbrk(name, "/\\:") ||
        !document_name(name)) return false;
    book_id_t id = {0};
    strcpy(id.path, path);
    if (!cache_identity(&id) || !append_book(name)) return false;
    partial = true; // Never replace the full index with the resume entry.
    return true;
}

void library_invalidate(const char *path)
{
    int i = library_find(path);
    if (i >= 0) {
        books[i]->indexed = books[i]->checked = books[i]->progress_known = false;
        dirty = true;
    }
    book_id_t id = {0};
    if (path && strlen(path) < sizeof(id.path)) {
        strcpy(id.path, path);
        if (cache_identity(&id)) cache_remove_assets(&id);
    }
}

esp_err_t library_rescan(void)
{
    library_close();
    DIR *dir = opendir(BOOK_DIR);
    if (!dir) return errno == ENOENT ? ESP_OK : ESP_FAIL;
    esp_err_t err = ESP_OK;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno) err = ESP_FAIL;
            break;
        }
        const char *name = entry->d_name;
        size_t len = strlen(name);
        if (entry->d_type == DT_DIR || name[0] == '.' || !document_name(name)) continue;
        if (len + strlen(BOOK_DIR) >= BOOK_PATH_SIZE) { partial = true; continue; }
        if (!append_book(name)) {
            err = ESP_ERR_NO_MEM;
            break;
        }
    }
    closedir(dir);
    if (err != ESP_OK) partial = true;
    if (count > 1) qsort(books, count, sizeof(*books), compare);
    if (count && !cache_read_index(books, count)) dirty = true;
    return err;
}

static void ensure_metadata(catalog_entry_t *e)
{
    if (e->checked) return;
    e->checked = true;
    uint32_t size = e->id.size, modified = e->id.modified;
    if (!cache_identity(&e->id)) {
        e->indexed = false;
        memset(&e->meta, 0, sizeof(e->meta));
        return;
    }
    if (e->indexed && size == e->id.size && modified == e->id.modified) return;
    if (prepared_pdf(e->id.path)) {
        e->indexed = pdf_probe(e->id.path,false,NULL);
        e->meta = (epub_metadata_t){.has_cover=e->indexed, .author="PDF"};
    } else e->indexed = epub_metadata_read(e->id.path, &e->meta, NULL, NULL) == ESP_OK;
    if (!e->indexed) memset(&e->meta, 0, sizeof(e->meta));
    dirty = true;
}

bool library_get_book(unsigned i, library_book_t *out)
{
    if (i >= count || !out) return false;
    catalog_entry_t *e = books[i];
    ensure_metadata(e);
    if (!e->progress_known) {
        e->chapter = settings_saved_chapter(e->id.path);
        e->progress_known = true;
    }
    *out = (library_book_t){e->id.path, e->meta.title, e->meta.author, e->chapter};
    return true;
}

void library_progress_changed(unsigned i)
{
    if (i < count) books[i]->progress_known = false;
}

bool library_get_cover(unsigned i, cover_bitmap_t *out)
{
    if (i >= count || !out) return false;
    catalog_entry_t *e = books[i];
    ensure_metadata(e);
    if (!e->meta.has_cover) return false;
    if (cache_cover_read(&e->id, out)) return true;
    if (prepared_pdf(e->id.path)) {
        if (!pdf_probe(e->id.path,true,out)) return false;
        cache_cover_write(&e->id,out);
        return true;
    }
    char *image = NULL;
    size_t bytes = 0;
    epub_metadata_t meta;
    esp_err_t err = epub_metadata_read(e->id.path, &meta, &image, &bytes);
    bool ok = err == ESP_OK && image && cover_render(image, bytes, out);
    free(image);
    if (ok) cache_cover_write(&e->id, out);
    return ok;
}

void library_sort(library_order_t mode)
{
    library_sort_progress(mode, NULL);
}

void library_sort_progress(library_order_t mode, void (*report)(unsigned percent))
{
    if (mode != LIBRARY_FILENAME) {
        unsigned milestone = 0;
        for (unsigned i = 0; i < count; ++i) {
            ensure_metadata(books[i]);
            unsigned percent = (i+1)*100/count;
            if (report && percent >= milestone) {
                report(percent);
                milestone = percent + 5;
            }
        }
    }
    order = mode;
    if (count > 1) qsort(books, count, sizeof(*books), compare);
}

static bool contains(const char *text, const char *query)
{
    size_t n = strlen(query);
    if (!n) return true;
    for (; *text; ++text) if (!strncasecmp(text, query, n)) return true;
    return false;
}

int library_search(const char *query, unsigned start)
{
    if (!query) return -1;
    for (unsigned i = start; i < count; ++i) {
        catalog_entry_t *e = books[i];
        if (contains(e->id.path + strlen(BOOK_DIR), query)) return (int)i;
        ensure_metadata(e);
        if (contains(e->meta.title, query) || contains(e->meta.author, query)) return (int)i;
    }
    return -1;
}

esp_err_t library_flush(void)
{
    if (!dirty || partial) return ESP_OK;
    if (!cache_save_index(books, count)) return ESP_FAIL;
    dirty = false;
    return ESP_OK;
}
