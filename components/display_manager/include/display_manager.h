#pragma once
#include "esp_err.h"
#include "reading_orientation.h"
#include <stdint.h>
#include <stdbool.h>
esp_err_t display_manager_init(void);
uint8_t *display_manager_slot(unsigned index);
// The caller must wait for completion before recycling this slot.
void display_manager_submit(unsigned index, int64_t accepted_us);
esp_err_t display_manager_wait(void);

// Within one view the manager may refresh only changed regions.
// Use DISPLAY_BOOK for cached reading pages. Plain submissions always use full updates.
typedef enum {
    DISPLAY_PAGE, DISPLAY_LIBRARY, DISPLAY_SETTINGS, DISPLAY_BOOK,
    DISPLAY_TYPOGRAPHY, DISPLAY_READING_MENU, DISPLAY_CONTENTS
} display_view_t;
typedef enum { DISPLAY_AUTO, DISPLAY_FORCE, DISPLAY_CLEAN } display_action_t;
typedef enum { PARTIAL_STANDARD, PARTIAL_REDUCED, PARTIAL_FAST } partial_mode_t;
typedef struct {
    unsigned limit;
    partial_mode_t mode;
    display_action_t action;
    reading_orientation_t orientation;
    unsigned battery;
    bool has_image;
} display_options_t;
void display_manager_submit_view(unsigned index, int64_t accepted_us, display_view_t view,
                                 display_options_t options);

// Non-blocking notification from input, followed by coordinator-owned updates.
// Labels must be string literals. Zero percent means indeterminate.
void display_activity_waiting(int64_t accepted);
void display_activity_update(int64_t accepted, const char *label, unsigned percent);
void display_activity_end(int64_t through);
void display_activity_enable(bool enabled);
void display_activity_suspend(void);
