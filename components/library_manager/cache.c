#include "cache.h"
#include "epub_rich.h"
#include "esp_heap_caps.h"
#include <stdlib.h>
#include "esp_rom_crc.h"
#include <errno.h>
#include <dirent.h>
#include <strings.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Fixed-width little-endian fields. Never serialize pointers, padding or bools.
enum { ID_BYTES = BOOK_PATH_SIZE + 8, INDEX_BYTES = ID_BYTES + 160 + 96 + 1,
       TOC_BYTES = 160 + 96 + 4 + 1, CACHE_PATH = sizeof(CACHE_DIR) + 32 };

_Static_assert(BOOK_PATH_SIZE == 280 && sizeof(((epub_metadata_t *)0)->title) == 160 &&
               sizeof(((epub_metadata_t *)0)->author) == 96 && COVER_BYTES == 24300 &&
               sizeof(((epub_contents_t *)0)->title) == 160 &&
               sizeof(((epub_section_t *)0)->label) == 160 &&
               sizeof(((epub_section_t *)0)->fragment) == 96, "Update cache format version");

static uint32_t crc(uint32_t seed, const void *buf, size_t n)
{
    return esp_rom_crc32_le(seed, buf, n);
}

static void put32(uint8_t *p, uint32_t n)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = n >> (8*i);
}

static uint32_t get32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

bool cache_identity(book_id_t *id)
{
    struct stat s;
    if (stat(id->path, &s) || !S_ISREG(s.st_mode) || s.st_size < 0 ||
        (uint64_t)s.st_size > UINT32_MAX) return false;
    id->size = s.st_size;
    id->modified = s.st_mtime;
    return true;
}

static void encode_id(uint8_t *p, const book_id_t *id)
{
    memcpy(p, id->path, BOOK_PATH_SIZE);
    put32(p+BOOK_PATH_SIZE, id->size);
    put32(p+BOOK_PATH_SIZE+4, id->modified);
}

static bool directory(const char *path)
{
    return mkdir(path, 0755) == 0 || errno == EEXIST;
}

// One writer on the coordinator task. A FAT rename may require removing
// the previous file. A lost cache is rebuilt from the source on next use.
static FILE *begin(const char *dir)
{
    if (!directory(READER_CACHE_ROOT) || !directory(CACHE_DIR) || (dir && !directory(dir))) return NULL;
    return fopen(CACHE_DIR "/write.tmp", "wb");
}

static bool finish(FILE *file, const char *dest, bool ok)
{
    if (ok) ok = fflush(file) == 0 && fsync(fileno(file)) == 0;
    if (fclose(file)) ok = false;
    const char *temp = CACHE_DIR "/write.tmp";
    if (ok && !rename(temp, dest)) return true;
    if (ok && errno == EEXIST && !unlink(dest) && !rename(temp, dest)) return true;
    unlink(temp);
    return false;
}

static bool write_block(FILE *f, const void *data, size_t length)
{
    uint8_t check[4];
    put32(check, crc(0, data, length));
    return fwrite(data, length, 1, f) == 1 && fwrite(check, 4, 1, f) == 1;
}

static bool read_block(FILE *f, void *data, size_t length)
{
    uint8_t check[4];
    return fread(data, length, 1, f) == 1 && fread(check, 4, 1, f) == 1 &&
           get32(check) == crc(0, data, length);
}

bool cache_save_index(catalog_entry_t **entries, unsigned count)
{
    FILE *f = begin(NULL);
    if (!f) return false;
    unsigned saved = 0;
    for (unsigned i = 0; i < count; ++i) saved += entries[i]->indexed;
    uint8_t header[8] = {'L','I','B',1};
    put32(header+4, saved);
    bool ok = write_block(f, header, sizeof(header));
    for (unsigned i = 0; ok && i < count; ++i) {
        const catalog_entry_t *e = entries[i];
        if (!e->indexed) continue;
        uint8_t row[INDEX_BYTES];
        encode_id(row, &e->id);
        memcpy(row+ID_BYTES, e->meta.title, 160);
        memcpy(row+ID_BYTES+160, e->meta.author, 96);
        row[INDEX_BYTES-1] = e->meta.has_cover;
        ok = write_block(f, row, sizeof(row));
    }
    return finish(f, CACHE_DIR "/library.idx", ok);
}

bool cache_read_index(catalog_entry_t **entries, unsigned count)
{
    FILE *f = fopen(CACHE_DIR "/library.idx", "rb");
    if (!f) return false;
    uint8_t header[8];
    bool ok = read_block(f, header, sizeof(header)) && !memcmp(header, "LIB\1", 4);
    unsigned n = ok ? get32(header+4) : 0;
    // A previous inventory may contain deleted files. Accept only current
    // directory names, never a path supplied solely by a cache record.
    unsigned matched = 0;
    for (unsigned i = 0; ok && i < n; ++i) {
        uint8_t row[INDEX_BYTES];
        if (!read_block(f, row, sizeof(row)) || row[BOOK_PATH_SIZE-1] ||
            row[ID_BYTES+159] || row[ID_BYTES+255] || row[INDEX_BYTES-1] > 1) {
            ok = false;
            break;
        }
        int index = library_find((char *)row);
        if (index < 0 || (unsigned)index >= count) continue;
        catalog_entry_t *e = entries[index];
        e->id.size = get32(row+BOOK_PATH_SIZE);
        e->id.modified = get32(row+BOOK_PATH_SIZE+4);
        memcpy(e->meta.title, row+ID_BYTES, 160);
        memcpy(e->meta.author, row+ID_BYTES+160, 96);
        e->meta.has_cover = row[INDEX_BYTES-1];
        e->indexed = true;
        ++matched;
    }
    ok = ok && matched == n && fgetc(f) == EOF && !ferror(f);
    fclose(f);
    return ok;
}

static void asset_path(char *path, const char *dir, const book_id_t *id)
{
    uint8_t stamp[8];
    put32(stamp, id->size);
    put32(stamp+4, id->modified);
    uint32_t key = crc(crc(0, id->path, strlen(id->path)), stamp, sizeof(stamp));
    snprintf(path, CACHE_PATH, "%s/%08" PRIx32 ".bin", dir, key);
}

static bool asset_header(FILE *f, const book_id_t *id, const char *magic, bool writing)
{
    uint8_t expected[4+ID_BYTES], data[sizeof(expected)];
    memcpy(expected, magic, 4);
    encode_id(expected+4, id);
    if (writing) return write_block(f, expected, sizeof(expected));
    return read_block(f, data, sizeof(data)) && !memcmp(expected, data, sizeof(data));
}

static void remove_chapters(const book_id_t *id);

void cache_remove_assets(const book_id_t *id)
{
    remove_chapters(id);
    char path[CACHE_PATH];
    asset_path(path, CACHE_DIR "/covers", id);
    unlink(path);
    asset_path(path, CACHE_DIR "/pages", id);
    unlink(path);
    asset_path(path, CACHE_DIR "/wide", id);
    unlink(path);
    asset_path(path, CACHE_DIR "/toc", id);
    unlink(path);
}

bool cache_cover_read(const book_id_t *id, cover_bitmap_t *out)
{
    char path[CACHE_PATH];
    asset_path(path, CACHE_DIR "/covers", id);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    bool ok = asset_header(f, id, "IMG\2", false) && read_block(f, out->pixels, COVER_BYTES) &&
              fgetc(f) == EOF && !ferror(f);
    fclose(f);
    return ok;
}

void cache_cover_write(const book_id_t *id, const cover_bitmap_t *cover)
{
    char path[CACHE_PATH];
    asset_path(path, CACHE_DIR "/covers", id);
    FILE *f = begin(CACHE_DIR "/covers");
    if (f) finish(f, path, asset_header(f, id, "IMG\2", true) && write_block(f, cover->pixels, COVER_BYTES));
}

static bool toc_data(FILE *f, epub_contents_t *toc, bool writing)
{
    uint8_t header[166];
    if (writing) {
        memcpy(header, toc->title, 160);
        put32(header+160, toc->count);
        header[164] = toc->numbered;
        header[165] = toc->truncated;
        if (!write_block(f, header, sizeof(header))) return false;
    } else {
        if (!read_block(f, header, sizeof(header)) || header[159] ||
            get32(header+160) > EPUB_TOC_LIMIT || header[164] > 1 || header[165] > 1) return false;
        memcpy(toc->title, header, 160);
        toc->count = get32(header+160);
        toc->numbered = header[164];
        toc->truncated = header[165];
    }
    for (unsigned i = 0; i < toc->count; ++i) {
        epub_section_t *e = &toc->entries[i];
        uint8_t row[TOC_BYTES];
        if (writing) {
            memcpy(row, e->label, 160);
            memcpy(row+160, e->fragment, 96);
            put32(row+256, e->chapter);
            row[260] = e->nested;
            if (!write_block(f, row, sizeof(row))) return false;
        } else {
            if (!read_block(f, row, sizeof(row)) || row[159] || row[255] || row[260] > 1 ||
                get32(row+256) >= EPUB_TOC_LIMIT) return false;
            memcpy(e->label, row, 160);
            memcpy(e->fragment, row+160, 96);
            e->chapter = get32(row+256);
            e->nested = row[260];
            e->offset = *e->fragment ? UINT32_MAX : 0;
        }
    }
    return writing || (fgetc(f) == EOF && !ferror(f));
}

esp_err_t library_contents_load(const char *path, epub_contents_t *out)
{
    if (!path || !out || strlen(path) >= BOOK_PATH_SIZE) return ESP_ERR_INVALID_ARG;
    book_id_t id = {0};
    strcpy(id.path, path);
    if (!cache_identity(&id)) return epub_contents_load(path, out);
    char file[CACHE_PATH];
    asset_path(file, CACHE_DIR "/toc", &id);
    FILE *f = fopen(file, "rb");
    if (f) {
        bool ok = asset_header(f, &id, "TOC\1", false) && toc_data(f, out, false);
        fclose(f);
        if (ok) return ESP_OK;
    }
    esp_err_t err = epub_contents_load(path, out);
    if (err == ESP_OK && (f = begin(CACHE_DIR "/toc")))
        finish(f, file, asset_header(f, &id, "TOC\1", true) && toc_data(f, out, true));
    return err;
}

// FIG1 stores the book identity, archive member, dimensions and grayscale samples.
// Keep the full member path in the header to disambiguate CRC filename collisions.
uint8_t *library_figure(const char *book, rich_resource_t *item, bool paint)
{
    if (!item || !item->image || !book || strlen(book) >= BOOK_PATH_SIZE ||
        !item->path || strlen(item->path) >= 512) return NULL;
    if (item->measured && (!paint || !item->width)) return NULL;
    book_id_t id = {0};
    strcpy(id.path, book);
    bool cacheable = cache_identity(&id);
    uint8_t header[520] = {0};
    strcpy((char *)header, item->path);
    char file[CACHE_PATH];
    if (cacheable) {
        uint8_t encoded[ID_BYTES];
        encode_id(encoded, &id);
        uint32_t key = crc(crc(0,encoded,sizeof(encoded)), header,512);
        snprintf(file,sizeof(file),CACHE_DIR "/figures/%08" PRIx32 ".bin",key);
        FILE *f = fopen(file,"rb");
        if (f) {
            bool valid = asset_header(f,&id,"FIG\1",false) && read_block(f,header,sizeof(header)) &&
                         !header[511] && !strcmp((char *)header,item->path);
            unsigned w = get32(header+512), h = get32(header+516);
            if (valid && w && h && w <= FIGURE_WIDTH && h <= FIGURE_HEIGHT &&
                (!item->measured || (item->width == w && item->height == h))) {
                item->width = w;
                item->height = h;
                item->measured = true;
                if (!paint) { fclose(f); return NULL; }
                uint8_t *pixels = heap_caps_malloc(w*h,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (pixels && read_block(f,pixels,w*h) && fgetc(f) == EOF && !ferror(f)) {
                    fclose(f);
                    return pixels;
                }
                free(pixels);
            }
            fclose(f);
            memset(header,0,sizeof(header));
            strcpy((char *)header,item->path);
        }
    }
    char *data = NULL;
    size_t bytes = 0;
    int w, h, channels;
    if (epub_resource_read(book,item->path,&data,&bytes) != ESP_OK ||
        !figure_info(data,bytes,&w,&h,&channels)) {
        free(data);
        item->measured = true;
        return NULL;
    }
    int width = w, height = h;
    if (width > FIGURE_WIDTH) { height = (h*FIGURE_WIDTH+w-1)/w; width = FIGURE_WIDTH; }
    if (height > FIGURE_HEIGHT) { width = (w*FIGURE_HEIGHT+h-1)/h; height = FIGURE_HEIGHT; }
    if (item->measured && (item->width != width || item->height != height)) {
        free(data);
        return NULL;
    }
    item->width = width;
    item->height = height;
    item->measured = true;
    uint8_t *pixels = paint ? figure_decode(data,bytes,w,h,channels,width,height) : NULL;
    free(data);
    if (pixels && cacheable) {
        FILE *f = begin(CACHE_DIR "/figures");
        if (f) {
            put32(header+512,width);
            put32(header+516,height);
            finish(f,file,asset_header(f,&id,"FIG\1",true) && write_block(f,header,sizeof(header)) &&
                   write_block(f,pixels,width*height));
        }
    }
    return pixels;
}

// CHP1 stores normalized text separately from compact, pointer-free metadata.
// Change the version when extraction rules or the on-card representation change.
#define CHAPTER_DIR CACHE_DIR "/chapters"
enum { RUN_BYTES = 12, RESOURCE_BYTES = 13, ANCHOR_BYTES = 100, MAX_PATH_BYTES = 512 };
_Static_assert(sizeof(((rich_anchor_t *)0)->name) == ANCHOR_BYTES-4, "Change CHP version");

static void chapter_dir(char *dir, const book_id_t *id)
{
    uint8_t bytes[ID_BYTES];
    encode_id(bytes, id);
    snprintf(dir, CACHE_PATH, CHAPTER_DIR "/%08" PRIx32, crc(0, bytes, sizeof(bytes)));
}

static void remove_chapters(const book_id_t *id)
{
    char dir[CACHE_PATH], file[CACHE_PATH+14];
    chapter_dir(dir, id);
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *entry;
    while ((entry = readdir(d))) {
        const char *name = entry->d_name;
        if (strspn(name, "0123456789abcdefABCDEF") != 8 || strcasecmp(name+8, ".bin")) continue;
        snprintf(file, sizeof(file), "%s/%.12s", dir, name);
        FILE *f = fopen(file, "rb");
        if (!f) continue;
        bool match = asset_header(f, id, "CHP\1", false);
        fclose(f);
        if (match) unlink(file);
    }
    closedir(d);
    rmdir(dir);
}

static bool chapter_path(const char *book, unsigned chapter, book_id_t *id,
                         char *dir, char *path)
{
    if (!book || strlen(book) >= sizeof(id->path)) return false;
    strcpy(id->path, book);
    if (!cache_identity(id)) return false;
    chapter_dir(dir, id);
    snprintf(path, CACHE_PATH+14, "%s/%08x.bin", dir, chapter);
    return true;
}

static void put16(uint8_t *p, uint16_t n)
{
    p[0] = n;
    p[1] = n >> 8;
}

static uint16_t get16(const uint8_t *p)
{
    return p[0] | (uint16_t)p[1] << 8;
}

static void *chapter_alloc(size_t bytes)
{
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

static size_t string_bytes(const char *s)
{
    return s ? strlen(s)+1 : 0;
}

static uint8_t *pack_chapter(const rich_document_t *doc, size_t *size)
{
    *size = doc->count * RUN_BYTES + doc->anchor_count * ANCHOR_BYTES;
    for (unsigned i = 0; i < doc->resource_count; ++i) {
        const rich_resource_t *r = &doc->resources[i];
        size_t path = string_bytes(r->path), fragment = string_bytes(r->fragment);
        if (!path || path > MAX_PATH_BYTES || fragment > MAX_PATH_BYTES) return NULL;
        *size += RESOURCE_BYTES + path + fragment;
    }
    uint8_t *data = chapter_alloc(*size);
    if (!data) return NULL;
    uint8_t *p = data;
    for (unsigned i = 0; i < doc->count; ++i, p += RUN_BYTES) {
        const rich_run_t *run = &doc->runs[i];
        put32(p, run->start);
        put16(p+4, run->style.flags);
        put16(p+6, run->style.resource);
        p[8] = run->style.heading;
        p[9] = run->style.indent;
        put16(p+10, run->style.marker);
    }
    for (unsigned i = 0; i < doc->anchor_count; ++i, p += ANCHOR_BYTES) {
        put32(p, doc->anchors[i].offset);
        memset(p+4, 0, ANCHOR_BYTES-4);
        strcpy((char *)p+4, doc->anchors[i].name);
    }
    for (unsigned i = 0; i < doc->resource_count; ++i) {
        const rich_resource_t *r = &doc->resources[i];
        size_t path = string_bytes(r->path), fragment = string_bytes(r->fragment);
        put32(p, r->start);
        put32(p+4, r->end);
        p[8] = r->image;
        put16(p+9, path);
        put16(p+11, fragment);
        p += RESOURCE_BYTES;
        memcpy(p, r->path, path);
        if (fragment) memcpy(p+path, r->fragment, fragment);
        p += path + fragment;
    }
    return data;
}

bool library_chapter_save(const char *book, unsigned chapter, const char *text,
                          const rich_document_t *doc)
{
    book_id_t id = {0};
    char dir[CACHE_PATH], path[CACHE_PATH+14];
    if (!doc->anchors_complete || !doc->length || !doc->count ||
        doc->length != strlen(text) || doc->count > RICH_RUN_LIMIT ||
        doc->anchor_count > RICH_ANCHOR_LIMIT || doc->resource_count > RICH_RESOURCE_LIMIT ||
        !chapter_path(book, chapter, &id, dir, path)) return false;
    size_t size;
    uint8_t *data = pack_chapter(doc, &size);
    if (!data) return false;
    uint8_t header[24];
    put32(header, chapter);
    put32(header+4, doc->length);
    put32(header+8, doc->count);
    put32(header+12, doc->anchor_count);
    put32(header+16, doc->resource_count);
    put32(header+20, size);
    FILE *f = begin(CHAPTER_DIR);
    bool ok = f && finish(f, path, directory(dir) && asset_header(f, &id, "CHP\1", true) &&
                          write_block(f, header, sizeof(header)) &&
                          write_block(f, text, doc->length) && write_block(f, data, size));
    free(data);
    return ok;
}

static char *chapter_string(const uint8_t *p, unsigned n)
{
    if (!n || p[n-1] || memchr(p, 0, n-1)) return NULL;
    char *s = chapter_alloc(n);
    if (s) memcpy(s, p, n);
    return s;
}

static bool unpack_chapter(rich_document_t *doc, const uint8_t *p, size_t bytes, unsigned resources)
{
    const uint8_t *end = p + bytes;
    doc->runs = chapter_alloc(doc->count * sizeof(*doc->runs));
    if (doc->anchor_count) doc->anchors = chapter_alloc(doc->anchor_count * sizeof(*doc->anchors));
    if (resources) doc->resources = chapter_alloc(resources * sizeof(*doc->resources));
    if (!doc->runs || (doc->anchor_count && !doc->anchors) || (resources && !doc->resources)) return false;
    for (unsigned i = 0; i < doc->count; ++i, p += RUN_BYTES) {
        rich_run_t *run = &doc->runs[i];
        run->start = get32(p);
        run->style = (rich_style_t){get16(p+4), get16(p+6), p[8], p[9], (int16_t)get16(p+10)};
        if (run->start >= doc->length || (i && run->start <= doc->runs[i-1].start) ||
            run->style.resource > resources || run->style.heading > 6) return false;
    }
    for (unsigned i = 0; i < doc->anchor_count; ++i, p += ANCHOR_BYTES) {
        rich_anchor_t *anchor = &doc->anchors[i];
        anchor->offset = get32(p);
        if (anchor->offset != UINT32_MAX && anchor->offset >= doc->length) return false;
        if (!p[4] || p[ANCHOR_BYTES-1]) return false;
        memcpy(anchor->name, p+4, sizeof(anchor->name));
    }
    for (unsigned i = 0; i < resources; ++i) {
        if (end-p < RESOURCE_BYTES) return false;
        unsigned path = get16(p+9), fragment = get16(p+11);
        rich_resource_t *r = &doc->resources[doc->resource_count++];
        *r = (rich_resource_t){.start = get32(p), .end = get32(p+4), .image = p[8] != 0};
        if (p[8] > 1 || path < 2 || path > MAX_PATH_BYTES || fragment > MAX_PATH_BYTES ||
            r->end > doc->length || (r->start == UINT32_MAX ? r->end != 0 : r->start >= r->end)) return false;
        p += RESOURCE_BYTES;
        if ((size_t)(end-p) < path + fragment) return false;
        r->path = chapter_string(p, path);
        if (fragment) r->fragment = chapter_string(p+path, fragment);
        if (!r->path || (fragment && !r->fragment)) return false;
        p += path + fragment;
    }
    doc->anchors_complete = true;
    return p == end;
}

bool library_chapter_load(const char *book, unsigned chapter, char *text, size_t capacity,
                          rich_document_t *doc)
{
    book_id_t id = {0};
    char dir[CACHE_PATH], path[CACHE_PATH+14];
    if (!chapter_path(book, chapter, &id, dir, path)) return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t header[24];
    uint8_t *data = NULL;
    bool ok = false;
    if (!asset_header(f, &id, "CHP\1", false) || !read_block(f, header, sizeof(header)) ||
        get32(header) != chapter) goto done;
    unsigned length = get32(header+4), runs = get32(header+8), anchors = get32(header+12);
    unsigned resources = get32(header+16), size = get32(header+20);
    if (!length || length >= capacity || !runs || runs > RICH_RUN_LIMIT ||
        anchors > RICH_ANCHOR_LIMIT || resources > RICH_RESOURCE_LIMIT) goto done;
    size_t fixed = runs * RUN_BYTES + anchors * ANCHOR_BYTES + resources * RESOURCE_BYTES;
    if (size < fixed || size > fixed + resources * 2 * MAX_PATH_BYTES) goto done;
    data = chapter_alloc(size);
    if (!data || !read_block(f, text, length) || memchr(text, 0, length) ||
        !read_block(f, data, size) || fgetc(f) != EOF || ferror(f)) goto done;
    text[length] = 0;
    doc->length = length;
    doc->count = runs;
    doc->anchor_count = anchors;
    ok = unpack_chapter(doc, data, size, resources);
done:
    fclose(f);
    free(data);
    if (!ok) {
        epub_document_clear(doc);
        if (capacity) text[0] = 0;
    }
    return ok;
}
