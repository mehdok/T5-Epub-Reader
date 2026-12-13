#pragma once
#include <stdbool.h>
#include <stddef.h>

#define BOOK_NAME_BYTES 255
bool book_decode_name(const char *encoded, char *out);
bool book_name_valid(const char *name);
