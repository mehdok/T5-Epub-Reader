#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "cover_bitmap.h"

enum {
    LIBRARY_GRID = 4, LIBRARY_ROWS = 5,
    LIB_PREVIOUS = LIBRARY_ROWS, LIB_NEXT, LIB_WIFI, LIB_SETTINGS, LIB_RESCAN, LIB_END
};

typedef struct {
    unsigned first, total, focus;
    bool missing, partial, monochrome_covers, grid, hide_progress, fast;
    const char *names[LIBRARY_ROWS];
    const char *titles[LIBRARY_ROWS], *authors[LIBRARY_ROWS];
    const cover_bitmap_t *covers[LIBRARY_ROWS];
    unsigned chapters[LIBRARY_ROWS]; // One-based, zero means no saved position.
} library_layout_t;

void layout_library(uint8_t *pixels, const library_layout_t *view);
void layout_library_battery(uint8_t *pixels, int millivolts);
