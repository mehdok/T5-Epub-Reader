#pragma once
#include <stdbool.h>
#include "app_types.h"
#include "epub_module.h"
#include "reading_style.h"
#include "reading_orientation.h"
#include "reader_header.h"
#include "esp_err.h"
esp_err_t app_reader_init(void);
void app_reader_set_progress_callback(void (*callback)(unsigned percent));
esp_err_t app_reader_open(const char *path, location_t pos, const reading_style_t style, reading_orientation_t orientation);
void app_reader_reflow(const reading_style_t style, reading_orientation_t orientation);
esp_err_t app_reader_turn(int direction);
location_t app_reader_position(void);
void app_reader_set_header(header_preferences_t preferences);
bool app_reader_counting(void);
// Run one idle slice. True means the counting status changed to ready or failed.
bool app_reader_count_step(void);
void app_reader_flush_counts(void);
bool app_reader_progress(int relative, unsigned *current, unsigned *total);
void app_reader_render(uint8_t *pixels, int relative);
bool app_reader_has_page(int relative);
// Valid while a book is open, until the next chapter load.
const char *app_reader_sample(void);

// Navigation data is borrowed until the next open or app_reader_release_contents.
const epub_contents_t *app_reader_contents(void);
void app_reader_release_contents(void);
int app_reader_section(void);
unsigned app_reader_page_number(void);
// After a successful stage, finish before any other navigation or chapter read.
esp_err_t app_reader_stage_section(unsigned index);
void app_reader_finish_section(bool displayed);
unsigned app_reader_item_count(void);
bool app_reader_item(unsigned index, char *label, size_t capacity);
bool app_reader_figure(unsigned index, uint8_t *pixels, unsigned zoom);
esp_err_t app_reader_stage_link(unsigned index);
void app_reader_close(void);
