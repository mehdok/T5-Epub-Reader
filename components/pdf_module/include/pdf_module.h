#pragma once
#include "app_types.h"
#include "reading_orientation.h"
#include "cover_bitmap.h"
#include <stdbool.h>

// One-based page and zero-based viewport stop. Zero rows indicates a portrait import.
typedef struct {
    unsigned page, count, stop, last, overlap;
    reading_orientation_t orientation;
    bool fast;
} pdf_view_t;

bool pdf_probe(const char *path, bool decode_first, cover_bitmap_t *cover);
// ORIENTATION_COUNT uses the import orientation until the first explicit choice.
bool pdf_open(const char *path, location_t saved, bool header, reading_orientation_t preferred);
void pdf_close(void);
bool pdf_active(void);
pdf_view_t pdf_view(void);
location_t pdf_position(void);
bool pdf_navigate(int step, pdf_view_t target);
void pdf_render(uint8_t *pixels);
void pdf_prefetch(int direction);
void pdf_set_header(bool enabled);
