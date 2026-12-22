#pragma once
#include <stdint.h>

// Portrait rows, two grayscale samples per byte, left pixel in high nibble.
enum { COVER_WIDTH = 180, COVER_HEIGHT = 270, COVER_BYTES = COVER_WIDTH * COVER_HEIGHT / 2 };
typedef struct { uint8_t pixels[COVER_BYTES]; } cover_bitmap_t;
