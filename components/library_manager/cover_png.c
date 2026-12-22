#include "cache.h"
#include "esp_heap_caps.h"
#include "miniz.h"
#include <stdlib.h>
#include <string.h>

// The inflater needs its last 32 KiB unmodified for DEFLATE back references.
// Reconstruct PNG filters in two separate scanlines, then discard source pixels.
typedef struct {
    tinfl_decompressor decoder;
    uint8_t window[32768];
    uint32_t sum[COVER_WIDTH], count[COVER_WIDTH];
    uint8_t rows[];
} png_work_t;

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}

static int paeth(int a, int b, int c)
{
    int da = abs(b-c), db = abs(a-c), dc = abs(a+b-2*c);
    if (da <= db && da <= dc) return a;
    return db <= dc ? b : c;
}

static void unfilter(uint8_t *row, const uint8_t *prev, int size, int channels, int filter)
{
    for (int i = 0; i < size; ++i) {
        int left = i < channels ? 0 : row[i-channels];
        int up = prev[i];
        switch (filter) {
            case 1: row[i] += left; break;
            case 2: row[i] += up; break;
            case 3: row[i] += (left+up)/2; break;
            case 4: row[i] += paeth(left, up, i < channels ? 0 : prev[i-channels]); break;
        }
    }
}

// Input is an owned, disposable EPUB resource. Compact consecutive IDAT
// chunks in place so the inflater can consume the whole zlib stream.
bool cover_png(uint8_t *data, size_t length, int w, int h, cover_bitmap_t *out)
{
    if (w < COVER_WIDTH || h < COVER_HEIGHT || length < 33 || be32(data+8) != 13 || memcmp(data+12, "IHDR", 4) ||
        data[24] != 8 || (data[25] != 2 && data[25] != 6) ||
        data[26] || data[27] || data[28]) return false;
    int channels = data[25] == 2 ? 3 : 4;
    size_t bytes = 0;
    bool end = false;
    for (size_t pos = 8; length-pos >= 12; ) {
        size_t n = be32(data+pos);
        if (n > length-pos-12) return false;
        uint8_t *type = data+pos+4;
        if (mz_crc32(0, type, n+4) != be32(type+4+n)) return false;
        if (!memcmp(type, "IDAT", 4)) {
            memmove(data+bytes, type+4, n);
            bytes += n;
        } else if (!memcmp(type, "IEND", 4)) {
            end = n == 0;
            break;
        } else if (!memcmp(type, "tRNS", 4)) return false;
        pos += n+12;
    }
    if (!end || !bytes) return false;
    int width = COVER_WIDTH, height = COVER_HEIGHT;
    if (w*height > h*width) height = (h*width + w-1)/w;
    else width = (w*height + h-1)/h;
    int stride = w*channels+1;
    size_t size = sizeof(png_work_t) + 2*stride;
    png_work_t *work = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!work) return false;
    memset(work, 0, size);
    memset(out->pixels, 0xff, COVER_BYTES);
    tinfl_init(&work->decoder);
    int y = 0, filled = 0;
    bool ok = false;
    for (;;) {
        size_t used = bytes, produced = sizeof(work->window);
        tinfl_status status = tinfl_decompress(&work->decoder, data, &used, work->window,
            work->window, &produced, TINFL_FLAG_PARSE_ZLIB_HEADER);
        if (status < 0) break;
        data += used;
        bytes -= used;
        for (size_t offset = 0; offset < produced; ) {
            if (y >= h) goto done;
            uint8_t *row = work->rows + (y%2)*stride;
            size_t take = stride-filled;
            if (take > produced-offset) take = produced-offset;
            memcpy(row+filled, work->window+offset, take);
            offset += take;
            filled += take;
            if (filled < stride) continue;
            if (row[0] > 4) goto done;
            const uint8_t *prev = work->rows + (1-y%2)*stride;
            unfilter(row+1, prev+1, stride-1, channels, row[0]);
            int dest_y = y*height/h;
            for (int x = 0; x < w; ++x) {
                const uint8_t *p = row+1+x*channels;
                unsigned gray = (77*p[0]+150*p[1]+29*p[2]) >> 8;
                if (channels == 4) gray = 255 - (255-gray)*p[3]/255;
                unsigned index = x*width/w;
                work->sum[index] += gray;
                ++work->count[index];
            }
            ++y;
            // Keep just one output row of accumulators, even for grid covers.
            if (y*height/h != dest_y) {
                unsigned base = ((COVER_HEIGHT-height)/2 + dest_y)*COVER_WIDTH + (COVER_WIDTH-width)/2;
                for (int col = 0; col < width; ++col) {
                    unsigned gray = (work->sum[col]/work->count[col]+8)/17;
                    unsigned pos = base+col, shift = pos%2 ? 0 : 4;
                    out->pixels[pos/2] = (out->pixels[pos/2] & ~(15u << shift)) | (gray << shift);
                    work->sum[col] = work->count[col] = 0;
                }
            }
            filled = 0;
        }
        if (status == TINFL_STATUS_DONE) {
            ok = !bytes && !filled && y == h;
            break;
        }
        if (status != TINFL_STATUS_HAS_MORE_OUTPUT || produced != sizeof(work->window)) break;
    }
done:
#ifndef ESP_PLATFORM
    inflateEnd(&work->decoder);
#endif
    free(work);
    return ok;
}
