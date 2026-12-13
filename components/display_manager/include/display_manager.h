#pragma once
#include "esp_err.h"
#include <stdint.h>
esp_err_t display_manager_init(void);
uint8_t *display_manager_slot(unsigned index);
// The caller must wait for completion before recycling this slot.
void display_manager_submit(unsigned index, int64_t accepted_us);
esp_err_t display_manager_wait(void);
