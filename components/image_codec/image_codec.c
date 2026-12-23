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
