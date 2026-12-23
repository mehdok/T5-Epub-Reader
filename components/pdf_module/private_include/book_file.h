#pragma once
#include "pdf_module.h"
#include <stdio.h>
enum { PDF_BYTES = 960*540/2 };
typedef enum { INPUT_PACKED, INPUT_JPEG } input_format_t;

typedef struct {
    FILE *file;
    input_format_t format;
    unsigned count;
    bool wide;
    uint32_t *offset;
} book_file_t;

bool book_file_open(book_file_t *book, const char *path);
bool book_file_page(book_file_t *book, unsigned number, uint8_t *pixels, unsigned *rows);
void book_file_close(book_file_t *book);

// Wide pages contain at most four native strips.
#define BOOK_PAGE_BYTES (4 * PDF_BYTES)
