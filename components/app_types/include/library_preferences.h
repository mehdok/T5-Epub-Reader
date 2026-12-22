#pragma once
#include <stdint.h>

// Stored in session v6. Zeroes select List, grayscale, filename and visible progress.
typedef enum { LIBRARY_FILENAME, LIBRARY_TITLE, LIBRARY_AUTHOR, LIBRARY_ORDER_COUNT } library_order_t;
typedef struct {
    uint32_t grid, dither, order, hide_progress;
} library_preferences_t;
