#pragma once
#include "epd_driver.h"

enum { DIRECT_ROW_BYTES = EPD_WIDTH / 4, DIRECT_BYTES = DIRECT_ROW_BYTES * EPD_HEIGHT };

// Four pixels per output byte in the same order as calc_epd_input_4bpp.
// No drive for unchanged pixels. Reject gray transitions before powering on.
static inline bool epd_direct_pack(uint8_t *drive, const uint8_t *old,
                                   const uint8_t *next, const uint64_t *rows)
{
    for (unsigned y = 0; y < EPD_HEIGHT; ++y) {
        uint64_t mask = rows[y];
        if (!mask) continue; // The scan skips this entire output row.
        unsigned base = y * DIRECT_ROW_BYTES;
        for (unsigned x = 0; x < DIRECT_ROW_BYTES; ++x) {
            unsigned out = 0;
            if (mask & (UINT64_C(1) << (x / 4))) {
                unsigned pos = (base + x) * 2;
                for (unsigned i = 0; i < 4; ++i) {
                    unsigned shift = (i & 1) * 4;
                    unsigned a = (old[pos + i / 2] >> shift) & 15;
                    unsigned b = (next[pos + i / 2] >> shift) & 15;
                    if (a == b) continue;
                    if ((a ^ b) != 15 || (b != 0 && b != 15)) return false;
                    out |= (b ? 2u : 1u) << (2 * i);
                }
            }
            drive[base + x] = (uint8_t)out;
        }
    }
    return true;
}
