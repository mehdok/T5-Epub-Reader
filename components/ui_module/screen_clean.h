#pragma once
#include "epd_driver.h"

// LilyGo-EPD47 examples/screen_repair with the reader's normal power
// sequencing on both success and failure.
static inline esp_err_t screen_clean(void (*delay_ms)(unsigned))
{
    epd_poweron();
    delay_ms(10);
    esp_err_t err = epd_clear();
    for (int color = 0; color <= 1 && err == ESP_OK; ++color) {
        int pulses = color ? 40 : 20;
        for (int i = 0; i < pulses; ++i) {
            err = epd_push_pixels(epd_full_screen(), 50, color);
            if (err != ESP_OK) break;
            delay_ms(500);
        }
        if (err == ESP_OK) err = epd_clear();
    }
    epd_poweroff();
    return err;
}
