#pragma once
#include <stdbool.h>
#include <stdint.h>

// Indices and ordering are part of the on-card session format.
enum { TYPE_FACE, TYPE_SIZE, TYPE_WEIGHT, TYPE_LEADING, TYPE_MARGIN, TYPE_INK, TYPE_FIELDS };
typedef uint32_t reading_style_t[TYPE_FIELDS];
#define READING_DEFAULTS {0, 1, 0, 1, 1, 0}

static inline unsigned style_count(unsigned field)
{
    static const unsigned counts[TYPE_FIELDS] = {6, 3, 2, 3, 3, 4};
    return counts[field];
}

static inline bool style_valid(const reading_style_t choices)
{
    for (unsigned i = 0; i < TYPE_FIELDS; ++i)
        if (choices[i] >= style_count(i)) return false;
    return true;
}

// Auto follows the page refresh mode. Fast needs binary pixels.
static inline unsigned style_ink(const reading_style_t choices, bool fast)
{
    return choices[TYPE_INK] ? choices[TYPE_INK] : fast ? 2 : 0;
}
