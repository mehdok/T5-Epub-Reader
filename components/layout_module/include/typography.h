#pragma once
#include <stdint.h>

enum { TYPE_FACE, TYPE_SIZE, TYPE_WEIGHT, TYPE_LEADING, TYPE_MARGIN, TYPE_INK, TYPE_FIELDS };
typedef struct {
    unsigned field;
    unsigned choice[TYPE_FIELDS];
} typography_t;

// A zero ink choice preserves grayscale. Monochrome thresholds are 6, 8 and 10.
void typography_move(typography_t *view, int direction);
void layout_typography(uint8_t *pixels, const typography_t *view, const char *sample);
