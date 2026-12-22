#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { READ_CONTINUE, READ_CONTENTS, READ_TYPE, READ_ITEMS, READ_ORIENTATION, READ_REFRESH, READ_SETTINGS, READ_LIBRARY, READ_COUNT };
enum { TOC_ROWS = 7, TOC_PREVIOUS = TOC_ROWS, TOC_NEXT, TOC_BACK, TOC_END };

typedef struct {
    const char *title, *section, *notice;
    unsigned page, focus;
    const char *orientation;
} reading_layout_t;

typedef struct {
    const char *title, *notice;
    unsigned first, count, focus;
    int marked;
    bool numbered, truncated, items;
    const char *labels[TOC_ROWS];
    bool nested[TOC_ROWS];
} contents_layout_t;

void layout_reading_menu(uint8_t *pixels, const reading_layout_t *view);
void layout_contents(uint8_t *pixels, const contents_layout_t *view);
