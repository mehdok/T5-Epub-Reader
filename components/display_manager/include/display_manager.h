#pragma once
#include "esp_err.h"
#include <stdint.h>
esp_err_t display_manager_init(void);
uint8_t *display_manager_slot(unsigned index);
// The caller must wait for completion before recycling this slot.
void display_manager_submit(unsigned index, int64_t accepted_us);
esp_err_t display_manager_wait(void);

// Within one view the manager may refresh only changed regions.
// Use display_manager_submit for book pages and other full-screen views.
typedef enum { DISPLAY_PAGE, DISPLAY_LIBRARY, DISPLAY_SETTINGS } display_view_t;
void display_manager_submit_view(unsigned index, int64_t accepted_us, display_view_t view);
