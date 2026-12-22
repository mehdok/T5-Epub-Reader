#include "cache.h"
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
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

// Scale down with an area average, preserving the aspect ratio on white.
bool cover_render(char *image, size_t length, cover_bitmap_t *out)
{
    if (!image || !length || length > 2U*1024*1024) return false;
    const unsigned char *src = (const unsigned char *)image;
    int w, h, channels;
    if (!stbi_info_from_memory(src, length, &w, &h, &channels) || w < 1 || h < 1 ||
        w > 4096 || h > 4096 || w*h > 5000000) return false;
    if (length >= 33 && !memcmp(src, "\x89PNG\r\n\x1a\n", 8) &&
        src[24] == 8 && (src[25] == 6 || (src[25] == 2 && channels == 3)) &&
        src[28] == 0 && w >= COVER_WIDTH && h >= COVER_HEIGHT)
        return cover_png((uint8_t *)image, length, w, h, out);
    if (w*h > 2200000) return false;
    int stride = channels == 2 || channels == 4 ? 2 : 1;
    unsigned char *pixels = stbi_load_from_memory(src, length, &w, &h, &channels, stride);
    if (!pixels) return false;
    int width = COVER_WIDTH, height = COVER_HEIGHT;
    if (w*height > h*width) height = (h*width + w-1)/w;
    else width = (w*height + h-1)/h;
    memset(out->pixels, 0xff, COVER_BYTES);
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
            unsigned gray = (sum/count + 8)/17;
            unsigned pos = (y+(COVER_HEIGHT-height)/2)*COVER_WIDTH + x+(COVER_WIDTH-width)/2;
            unsigned shift = (pos & 1) ? 0 : 4;
            out->pixels[pos/2] = (out->pixels[pos/2] & ~(15u << shift)) | (gray << shift);
        }
    }
    stbi_image_free(pixels);
    return true;
}
