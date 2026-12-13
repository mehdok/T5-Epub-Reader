#include "epub_zip.h"

#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "miniz.h"

#define ZIP_EOCD_SIGNATURE 0x06054b50U
#define ZIP_CENTRAL_SIGNATURE 0x02014b50U
#define ZIP_LOCAL_SIGNATURE 0x04034b50U
#define ZIP_EOCD_SIZE 22
#define ZIP_CENTRAL_SIZE 46
#define ZIP_LOCAL_SIZE 30
#define ZIP_MAX_COMMENT 65535
#define ZIP_MAX_DIRECTORY (4U * 1024 * 1024)
#define ZIP_MAX_ENTRIES 8192
#define ZIP_CHUNK_SIZE 4096
#define ZIP_STORED 0
#define ZIP_DEFLATE 8
#define ZIP_UNSUPPORTED_FLAGS 0x2061U

typedef struct {
    uint32_t crc;
    uint32_t compressed;
    uint32_t inflated;
    uint32_t local_offset;
    uint16_t flags;
    uint16_t method;
} zip_entry_t;

static uint16_t zip_u16(const unsigned char *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t zip_u32(const unsigned char *p)
{
    return (uint32_t)zip_u16(p) | ((uint32_t)zip_u16(p + 2) << 16);
}

static void *zip_data_alloc(size_t bytes)
{
    void *result = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return result ? result : malloc(bytes);
}

esp_err_t epub_zip_open(epub_zip_t *zip, FILE *file)
{
    if (fseek(file, 0, SEEK_END) != 0) {
        return ESP_FAIL;
    }
    long size = ftell(file);
    if (size < ZIP_EOCD_SIZE || (uint64_t)size > UINT32_MAX) {
        return ESP_ERR_INVALID_SIZE;
    }

    size_t tail_size = (size_t)size;
    if (tail_size > ZIP_EOCD_SIZE + ZIP_MAX_COMMENT) {
        tail_size = ZIP_EOCD_SIZE + ZIP_MAX_COMMENT;
    }
    unsigned char *tail = zip_data_alloc(tail_size);
    if (!tail) {
        return ESP_ERR_NO_MEM;
    }

    uint32_t tail_offset = (uint32_t)size - tail_size;
    esp_err_t result = ESP_ERR_INVALID_RESPONSE;
    if (fseek(file, (long)tail_offset, SEEK_SET) == 0 &&
        fread(tail, 1, tail_size, file) == tail_size) {
        for (size_t pos = tail_size - ZIP_EOCD_SIZE + 1; pos-- > 0;) {
            const unsigned char *record = tail + pos;
            if (zip_u32(record) != ZIP_EOCD_SIGNATURE ||
                pos + ZIP_EOCD_SIZE + zip_u16(record + 20) != tail_size) {
                continue;
            }

            uint32_t directory_size = zip_u32(record + 12);
            uint32_t directory_offset = zip_u32(record + 16);
            unsigned entries = zip_u16(record + 10);
            if ((uint64_t)directory_offset + directory_size != tail_offset + pos ||
                directory_size < entries * ZIP_CENTRAL_SIZE) {
                continue;
            }
            if (zip_u16(record + 4) || zip_u16(record + 6) ||
                zip_u16(record + 8) != entries) {
                result = ESP_ERR_NOT_SUPPORTED;
                break;
            }
            if (directory_size > ZIP_MAX_DIRECTORY || entries > ZIP_MAX_ENTRIES) {
                result = ESP_ERR_INVALID_SIZE;
                break;
            }
            *zip = (epub_zip_t){
                .file = file,
                .directory_start = directory_offset,
                .directory_end = directory_offset + directory_size,
                .entry_count = entries,
            };
            result = ESP_OK;
            break;
        }
    }
    free(tail);
    return result;
}

static esp_err_t zip_find(epub_zip_t *zip, const char *path, zip_entry_t *entry)
{
    uint32_t position = zip->directory_start;
    size_t path_length = strlen(path);
    for (unsigned index = 0; index < zip->entry_count; ++index) {
        unsigned char record[ZIP_CENTRAL_SIZE];
        if (zip->directory_end - position < sizeof(record) ||
            fseek(zip->file, (long)position, SEEK_SET) != 0 ||
            fread(record, 1, sizeof(record), zip->file) != sizeof(record) ||
            zip_u32(record) != ZIP_CENTRAL_SIGNATURE) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        position += sizeof(record);

        unsigned name_length = zip_u16(record + 28);
        unsigned variable_size = name_length + zip_u16(record + 30) + zip_u16(record + 32);
        if (!name_length || variable_size > zip->directory_end - position) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        position += variable_size;

        if (name_length == path_length) {
            char name[EPUB_PATH_CAPACITY];
            if (fread(name, 1, path_length, zip->file) != path_length) {
                return ESP_ERR_INVALID_RESPONSE;
            }
            if (memcmp(name, path, path_length) == 0) {
                if (zip_u16(record + 34) || (zip_u16(record + 8) & ZIP_UNSUPPORTED_FLAGS)) {
                    return ESP_ERR_NOT_SUPPORTED;
                }
                *entry = (zip_entry_t){
                    .crc = zip_u32(record + 16),
                    .compressed = zip_u32(record + 20),
                    .inflated = zip_u32(record + 24),
                    .local_offset = zip_u32(record + 42),
                    .flags = zip_u16(record + 8),
                    .method = zip_u16(record + 10),
                };
                return ESP_OK;
            }
        }
    }
    return ESP_ERR_NOT_FOUND;
}

static esp_err_t zip_entry_seek(epub_zip_t *zip, const zip_entry_t *entry, const char *path)
{
    unsigned char local[ZIP_LOCAL_SIZE];
    if ((uint64_t)entry->local_offset + sizeof(local) > zip->directory_start ||
        fseek(zip->file, (long)entry->local_offset, SEEK_SET) != 0 ||
        fread(local, 1, sizeof(local), zip->file) != sizeof(local) ||
        zip_u32(local) != ZIP_LOCAL_SIGNATURE ||
        zip_u16(local + 6) != entry->flags || zip_u16(local + 8) != entry->method) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (!(entry->flags & 8U) &&
        (zip_u32(local + 14) != entry->crc || zip_u32(local + 18) != entry->compressed ||
         zip_u32(local + 22) != entry->inflated)) {
        return ESP_ERR_INVALID_RESPONSE;
    }

    unsigned name_length = zip_u16(local + 26);
    uint64_t data_offset = (uint64_t)entry->local_offset + sizeof(local) +
                           name_length + zip_u16(local + 28);
    char name[EPUB_PATH_CAPACITY];
    if (data_offset + entry->compressed > zip->directory_start ||
        name_length != strlen(path) ||
        fread(name, 1, name_length, zip->file) != name_length ||
        memcmp(name, path, name_length) != 0 ||
        fseek(zip->file, (long)data_offset, SEEK_SET) != 0) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

static esp_err_t zip_inflate(FILE *file, const zip_entry_t *entry, unsigned char *output)
{
    tinfl_decompressor *decoder = malloc(sizeof(*decoder));
    unsigned char *input = malloc(ZIP_CHUNK_SIZE);
    if (!decoder || !input) {
        free(decoder);
        free(input);
        return ESP_ERR_NO_MEM;
    }

    tinfl_init(decoder);
    size_t remaining = entry->compressed;
    size_t available = 0;
    size_t offset = 0;
    size_t written = 0;
    esp_err_t result = ESP_ERR_INVALID_RESPONSE;
    for (;;) {
        if (!available && remaining) {
            available = remaining > ZIP_CHUNK_SIZE ? ZIP_CHUNK_SIZE : remaining;
            if (fread(input, 1, available, file) != available) {
                break;
            }
            remaining -= available;
            offset = 0;
        }

        size_t used = available;
        size_t produced = (size_t)entry->inflated + 1 - written;
        unsigned flags = TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF;
        if (remaining) {
            flags |= TINFL_FLAG_HAS_MORE_INPUT;
        }
        tinfl_status status = tinfl_decompress(decoder, input + offset, &used, output,
                                              output + written, &produced, flags);
        available -= used;
        offset += used;
        written += produced;
        if (status == TINFL_STATUS_DONE && written == entry->inflated && !remaining && !available) {
            result = ESP_OK;
            break;
        }
        if (status != TINFL_STATUS_NEEDS_MORE_INPUT || !remaining || available) {
            break;
        }
    }
    free(input);
    free(decoder);
    return result;
}

esp_err_t epub_zip_read(epub_zip_t *zip, const char *path, size_t limit,
                        char **data, size_t *length)
{
    zip_entry_t entry;
    esp_err_t result = zip_find(zip, path, &entry);
    if (result != ESP_OK) {
        return result == ESP_ERR_NOT_FOUND ? ESP_ERR_INVALID_RESPONSE : result;
    }
    if (entry.inflated > limit || entry.compressed > limit + ZIP_CHUNK_SIZE * 4U) {
        return ESP_ERR_INVALID_SIZE;
    }
    if (entry.method != ZIP_STORED && entry.method != ZIP_DEFLATE) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (entry.method == ZIP_STORED && entry.compressed != entry.inflated) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    result = zip_entry_seek(zip, &entry, path);
    if (result != ESP_OK) {
        return result;
    }

    unsigned char *output = zip_data_alloc((size_t)entry.inflated + 1);
    if (!output) {
        return ESP_ERR_NO_MEM;
    }
    if (entry.method == ZIP_DEFLATE) {
        result = zip_inflate(zip->file, &entry, output);
    } else if (fread(output, 1, entry.inflated, zip->file) != entry.inflated) {
        result = ESP_ERR_INVALID_RESPONSE;
    }
    if (result == ESP_OK && mz_crc32(0, output, entry.inflated) != entry.crc) {
        result = ESP_ERR_INVALID_CRC;
    }
    if (result != ESP_OK) {
        free(output);
        return result;
    }
    output[entry.inflated] = '\0';
    *data = (char *)output;
    *length = entry.inflated;
    return ESP_OK;
}
