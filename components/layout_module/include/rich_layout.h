#pragma once
#include "rich_text.h"
#include "reading_style.h"
#include "reading_orientation.h"
#include "reader_header.h"

typedef struct {
    const char *progress, *title;
    unsigned battery;
} book_header_t;

size_t layout_document_page(uint8_t *pixels, const char *text, size_t offset, const book_header_t *header,
                            const reading_style_t style, const rich_document_t *doc, rich_image_fn image,
                            reading_orientation_t orientation);
void layout_figure_view(uint8_t *pixels, rich_bitmap_t image, unsigned tile, unsigned tiles,
                        reading_orientation_t orientation, unsigned battery);
void layout_battery_value(uint8_t *pixels, int mv, reading_orientation_t orientation, unsigned mode);
void layout_book_battery(uint8_t *pixels, int mv, reading_orientation_t orientation);
void layout_activity(uint8_t *pixels, reading_orientation_t orientation, bool reading,
                     unsigned battery, const char *label, unsigned percent);
