#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    RT_BOLD = 1, RT_ITALIC = 2, RT_CODE = 4, RT_PRE = 8, RT_QUOTE = 16,
    RT_CAPTION = 32, RT_LINK = 64, RT_IMAGE = 128, RT_RULE = 256,
    RT_CELL = 512, RT_UNDERLINE = 1024
};

typedef struct {
    uint16_t flags, resource;
    uint8_t heading, indent;
    int16_t marker; // -1 bullet, positive number, zero for continuation
} rich_style_t;

typedef struct {
    uint32_t start;
    rich_style_t style;
} rich_run_t;

typedef struct {
    char *path, *fragment;
    uint32_t start, end;
    uint16_t width, height;
    bool image, measured;
} rich_resource_t;

enum { RICH_RUN_LIMIT = 16384, RICH_RESOURCE_LIMIT = 1024, RICH_ANCHOR_LIMIT = 2048 };

typedef struct {
    char name[96];
    uint32_t offset;
} rich_anchor_t;

typedef struct {
    rich_run_t *runs;
    rich_resource_t *resources;
    unsigned count, resource_count;
    uint32_t length;
    rich_anchor_t *anchors;
    unsigned anchor_count;
    bool anchors_complete;
} rich_document_t;

// A borrowed grayscale raster. Row-major, one byte per sample.
typedef struct {
    const uint8_t *pixels;
    unsigned width, height;
} rich_bitmap_t;
typedef rich_bitmap_t (*rich_image_fn)(rich_resource_t *item, bool paint);
