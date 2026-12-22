#pragma once
#include "rich_text.h"
#include "reading_style.h"
#include "reading_orientation.h"

size_t layout_document_page(uint8_t *pixels, const char *text, size_t offset, const char *footer,
                            const reading_style_t style, const rich_document_t *doc, rich_image_fn image,
                            reading_orientation_t orientation);
void layout_figure_view(uint8_t *pixels, rich_bitmap_t image, unsigned tile, unsigned tiles,
                        reading_orientation_t orientation);
void layout_book_battery(uint8_t *pixels, int mv, reading_orientation_t orientation);
