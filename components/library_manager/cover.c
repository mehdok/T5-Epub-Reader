#include "cache.h"
#include <stdlib.h>
#include "esp_heap_caps.h"
#include <string.h>
#ifdef ESP_PLATFORM
#define COVER_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define STBI_MALLOC(n) heap_caps_malloc(n, COVER_CAPS)
#define STBI_REALLOC(p,n) heap_caps_realloc(p, n, COVER_CAPS)
#define STBI_FREE(p) heap_caps_free(p)
#endif
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_MAX_DIMENSIONS 4096
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

bool figure_info(const char *data, size_t length, int *w, int *h, int *channels)
{
    return data && length && length <= 2U*1024*1024 &&
           stbi_info_from_memory((const unsigned char *)data, length, w, h, channels) &&
           *w > 0 && *h > 0 && *w <= 4096 && *h <= 4096 && *w * *h <= 5000000;
}

// Decode to a bounded, aspect-correct grayscale raster. The PNG path consumes data.
uint8_t *figure_decode(char *data, size_t length, int w, int h, int channels, int width, int height)
{
    if (width <= 0 || width > FIGURE_WIDTH || height <= 0 || height > FIGURE_HEIGHT) return NULL;
    uint8_t *output = heap_caps_malloc(width*height, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!output) return NULL;
    uint8_t *src = (uint8_t *)data;
    if (length >= 33 && !memcmp(src, "\x89PNG\r\n\x1a\n", 8) &&
        src[24] == 8 && (src[25] == 6 || (src[25] == 2 && channels == 3)) &&
        src[28] == 0 && w >= width && h >= height) {
        if (png_downsample(src, length, w, h, width, height, output)) return output;
        free(output);
        return NULL;
    }
    int stride = channels == 2 || channels == 4 ? 2 : 1;
    unsigned char *pixels = w*h <= 2200000 ?
        stbi_load_from_memory(src, length, &w, &h, &channels, stride) : NULL;
    if (!pixels) {
        free(output);
        return NULL;
    }
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            uint32_t sum = 0, count = 0;
            int bottom = ((y+1)*h + height-1)/height, right = ((x+1)*w + width-1)/width;
            for (int j = y*h/height; j < bottom; ++j) {
                for (int i = x*w/width; i < right; ++i) {
                    const unsigned char *p = pixels + (j*w+i)*stride;
                    sum += stride == 1 ? p[0] : 255 - ((255-p[0])*p[1])/255;
                    ++count;
                }
            }
            output[y*width+x] = sum/count;
        }
    }
    stbi_image_free(pixels);
    return output;
}

bool cover_render(char *image, size_t length, cover_bitmap_t *out)
{
    int w, h, channels;
    if (!figure_info(image, length, &w, &h, &channels)) return false;
    int width = COVER_WIDTH, height = COVER_HEIGHT;
    if (w*height > h*width) height = (h*width + w-1)/w;
    else width = (w*height + h-1)/h;
    uint8_t *pixels = figure_decode(image, length, w, h, channels, width, height);
    if (!pixels) return false;
    memset(out->pixels, 0xff, COVER_BYTES);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            unsigned gray = (pixels[y*width+x] + 8)/17;
            unsigned pos = (y+(COVER_HEIGHT-height)/2)*COVER_WIDTH + x+(COVER_WIDTH-width)/2;
            unsigned shift = (pos & 1) ? 0 : 4;
            out->pixels[pos/2] = (out->pixels[pos/2] & ~(15u << shift)) | (gray << shift);
        }
    }
    free(pixels);
    return true;
}
