#pragma once
#include "app_types.h"
#include "library_preferences.h"
#include "reading_style.h"
#include "reading_orientation.h"
#include "reader_header.h"
#include "esp_err.h"
// One-based chapter for the library. Zero means no checkpoint.
unsigned settings_saved_chapter(const char *path);
location_t settings_load(const char *path);
esp_err_t settings_save(const char *path, location_t location);

// IDs are stored on microSD. Keep Full at 2 regardless of menu order.
enum { MENU_STANDARD = 0, MENU_REDUCED = 1, MENU_FULL = 2, MENU_FAST = 3 };

enum { PAGE_FULL, PAGE_REDUCED, PAGE_FAST };

typedef struct {
    char path[280];
    uint32_t reading;
    uint32_t resume_on_boot;
    uint32_t sleep_seconds;
    uint32_t menu_refresh;
    uint32_t partial_limit; // Zero inherits the build default.
    uint32_t page_refresh;
    uint32_t page_limit;
    reading_style_t style;
    library_preferences_t library;
    uint32_t orientation;
    header_preferences_t header;
    uint32_t hide_busy;
    uint32_t pdf_orientation; // Zero inherits the import, otherwise reading_orientation_t + 1.
} reader_session_t;

reader_session_t settings_load_session(void);
esp_err_t settings_save_session(const reader_session_t *session);
