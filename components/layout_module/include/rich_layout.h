#pragma once
#include "rich_text.h"
#include "reading_style.h"

size_t layout_document_page(uint8_t *pixels, const char *text, size_t offset, const char *footer,
                            const reading_style_t style, const rich_document_t *doc, rich_image_fn image);
void layout_figure_view(uint8_t *pixels, rich_bitmap_t image, unsigned tile, unsigned tiles);
