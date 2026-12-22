#pragma once
#include "reading_style.h"
#include <stddef.h>

typedef struct {
    unsigned field;
    reading_style_t choice;
    bool fast;
} typography_t;

// A NULL framebuffer measures the same page without drawing.
size_t layout_reading_page(uint8_t *pixels, const char *text, size_t offset,
                           const char *header, const reading_style_t style);
void typography_move(typography_t *view, int direction);
void layout_typography(uint8_t *pixels, const typography_t *view, const char *sample);
