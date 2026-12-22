#pragma once
#include <stdbool.h>
#include "app_types.h"
#include "reading_style.h"
#include "esp_err.h"
esp_err_t app_reader_init(void);
esp_err_t app_reader_open(const char *path, location_t pos, const reading_style_t style);
void app_reader_reflow(const reading_style_t style);
esp_err_t app_reader_turn(int direction);
location_t app_reader_position(void);
void app_reader_render(uint8_t *pixels, int relative);
bool app_reader_has_page(int relative);
// Valid while a book is open, until the next chapter load.
const char *app_reader_sample(void);
