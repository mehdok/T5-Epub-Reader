#include "cache.h"
#include "epub_rich.h"
#include "esp_heap_caps.h"
#include <stdlib.h>
#include "esp_rom_crc.h"
#include <errno.h>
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

void cache_remove_assets(const book_id_t *id)
{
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

// Keep one recent layout per orientation. The low bit selects landscape.
// The layout key also covers the font, size, leading and margins.
static bool page_file(const char *book, uint32_t layout, page_index_t *out, const page_index_t *in)
{
    if (!book || strlen(book) >= BOOK_PATH_SIZE) return false;
    book_id_t id = {0};
    strcpy(id.path, book);
    if (!cache_identity(&id)) return false;
    const char *dir = layout & 1 ? CACHE_DIR "/wide" : CACHE_DIR "/pages";
    char path[CACHE_PATH];
    asset_path(path, dir, &id);
    FILE *f = in ? begin(dir) : fopen(path, "rb");
    if (!f) return false;
    bool ok = asset_header(f, &id, "PAG\1", in != NULL);
    uint8_t meta[20], block[256];
    if (in) {
        put32(meta, layout);
        put32(meta+4, in->count);
        put32(meta+8, in->complete);
        put32(meta+12, in->offset);
        put32(meta+16, in->pages);
        ok = ok && write_block(f, meta, sizeof(meta));
    } else {
        ok = ok && read_block(f, meta, sizeof(meta)) && get32(meta) == layout;
        if (ok) {
            out->count = get32(meta+4);
            out->complete = get32(meta+8);
            out->offset = get32(meta+12);
            out->pages = get32(meta+16);
            ok = out->complete <= 1 && out->offset < 512*1024 && out->pages < 8192 &&
                 (!!out->pages == !!out->offset) && (!out->complete || (!out->offset && out->count));
        }
    }
    unsigned count = in ? in->count : out->count;
    ok = ok && count <= PAGE_INDEX_LIMIT;
    uint32_t last = 0;
    for (unsigned i = 0; ok && i < count;) {
        unsigned n = count - i;
        if (n > sizeof(block)/4) n = sizeof(block)/4;
        if (in) {
            for (unsigned j = 0; j < n; ++j) put32(block+4*j, in->ends[i+j]);
            ok = write_block(f, block, n*4);
        } else {
            ok = read_block(f, block, n*4);
            for (unsigned j = 0; ok && j < n; ++j) {
                uint32_t end = get32(block+4*j);
                ok = end >= last && end-last <= 8192;
                out->ends[i+j] = last = end;
            }
        }
        i += n;
    }
    if (in) return finish(f, path, ok);
    ok = ok && fgetc(f) == EOF && !ferror(f);
    fclose(f);
    return ok;
}

bool library_pages_load(const char *book, uint32_t layout, page_index_t *index)
{
    memset(index, 0, sizeof(*index));
    if (page_file(book, layout, index, NULL)) return true;
    memset(index, 0, sizeof(*index));
    return false;
}

bool library_pages_save(const char *book, uint32_t layout, const page_index_t *index)
{
    return page_file(book, layout, NULL, index);
}
