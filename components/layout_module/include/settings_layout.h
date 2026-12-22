#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    OPT_RESUME, OPT_PAGE_MODE, OPT_PAGE_INTERVAL, OPT_TYPOGRAPHY, OPT_ORIENTATION, OPT_HEADER, OPT_LIBRARY,
    OPT_MODE, OPT_INTERVAL, OPT_REFRESH, OPT_BUSY, OPT_CLEAN, OPT_TIMEOUT, OPT_SLEEP, OPT_DONE, OPTION_COUNT
};

enum { HEADER_PROGRESS, HEADER_BATTERY, HEADER_TITLE, HEADER_DONE, HEADER_COUNT };

enum { LIB_VIEW, LIB_QUALITY, LIB_ORDER, LIB_PROGRESS, LIB_DONE, LIB_OPTION_COUNT };

typedef struct {
    unsigned focus;
    const char *values[OPTION_COUNT];
    const char *help;
    bool confirming, start_selected, library, header;
} settings_layout_t;

void layout_settings(uint8_t *pixels, const settings_layout_t *view);
