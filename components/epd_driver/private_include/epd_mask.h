#pragma once
#include "epd_driver.h"

// A group is one complete 32-bit bus word (16 pixels at two drive bits
// each). Zero is the panel's no-op code. Do not apply a spatial shift.
_Static_assert(EPD_WIDTH % 16 == 0 && EPD_WIDTH <= 1024, "Invalid mask width");

static inline void mask_row(uint32_t *output, uint64_t bits)
{
    for (unsigned x = 0; x < EPD_WIDTH / 16; ++x, bits >>= 1)
        if (!(bits & 1)) output[x] = 0;
}
