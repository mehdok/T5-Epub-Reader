#ifndef LAYOUT_MODULE_H
#define LAYOUT_MODULE_H

#include <stddef.h>
#include <stdint.h>

enum {
    LAYOUT_NATIVE_WIDTH = 960,
    LAYOUT_NATIVE_HEIGHT = 540,
    LAYOUT_PAGE_BYTES = LAYOUT_NATIVE_WIDTH * LAYOUT_NATIVE_HEIGHT / 2,
};

/*
 * Lay out one page of NUL-terminated UTF-8 text. Start at offset 0 or a byte
 * offset returned by a previous call on the same text. The return value is
 * the exclusive next byte offset. It points at NUL on the final page.
 *
 * When non-NULL, pixels points to LAYOUT_PAGE_BYTES bytes and is cleared
 * to white before drawing. The portrait page is rotated clockwise into
 * native row order, with even native x in the low nibble. A NULL pixels
 * pointer measures the same page. header is an optional UTF-8 single line.
 */
size_t layout_page(uint8_t *pixels, const char *text, size_t offset, const char *header);

// Set the header icon on a rendered page. Zero clears the reserved area.
void layout_battery(uint8_t *pixels, int millivolts);

// Threshold each 4-bit pixel independently for direct menu updates.
void layout_monochrome(uint8_t *pixels);

#endif
