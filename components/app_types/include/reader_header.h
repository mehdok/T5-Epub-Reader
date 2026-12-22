#pragma once
#include <stdbool.h>
#include <stdint.h>

// Append new values to preserve the on-card IDs.
enum { PROGRESS_CHAPTER, PROGRESS_PERCENT, PROGRESS_PAGES, PROGRESS_HIDDEN, PROGRESS_COUNT };
enum { BATTERY_BARS, BATTERY_PERCENT, BATTERY_VOLTAGE, BATTERY_HIDDEN, BATTERY_COUNT };

typedef struct {
    uint32_t progress, battery, title;
} header_preferences_t;

static inline bool header_valid(header_preferences_t h)
{
    return h.progress < PROGRESS_COUNT && h.battery < BATTERY_COUNT && h.title <= 1;
}
