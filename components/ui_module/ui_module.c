#include "ui_module.h"

#include <inttypes.h>
#include <stddef.h>

#include "epd_driver.h"
#include "screen_clean.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "ui_module";
static bool initialized;
static bool transfer_completed;
static int64_t transfer_done_us;

_Static_assert(UI_NATIVE_WIDTH == EPD_WIDTH, "Native widths must match");
_Static_assert(UI_NATIVE_HEIGHT == EPD_HEIGHT, "Native heights must match");

static bool record_transfer_done(bool success)
{
    transfer_done_us = esp_timer_get_time();
    transfer_completed = success;
    return false;
}

esp_err_t ui_module_init(void)
{
    if (initialized) {
        return ESP_OK;
    }

    esp_err_t err = epd_init();
    if (err == ESP_OK) {
        initialized = true;
    }
    return err;
}

esp_err_t ui_module_present(const uint8_t *pixels)
{
    return ui_module_present_masked(pixels, NULL, 4);
}

esp_err_t ui_module_present_masked(const uint8_t *pixels, const uint64_t *rows, unsigned cycles)
{
    if (pixels == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    transfer_completed = false;
    transfer_done_us = 0;

    const int64_t started_us = esp_timer_get_time();
    epd_poweron();
    const int64_t powered_on_us = esp_timer_get_time();
    esp_err_t err = rows ? epd_clear_masked(rows, cycles) : epd_clear();
    const int64_t cleared_us = esp_timer_get_time();
    if (err == ESP_OK) {
        err = rows ? epd_draw_masked(pixels, rows, record_transfer_done)
                   : epd_draw_grayscale_image(epd_full_screen(), pixels, record_transfer_done);
    }
    const int64_t draw_returned_us = esp_timer_get_time();
    epd_poweroff();
    const int64_t powered_off_us = esp_timer_get_time();

    ESP_LOGI(TAG,
             "power_on_us=%" PRId64 " clear_us=%" PRId64 " draw_us=%" PRId64
             " transfer_done_offset_us=%" PRId64 " power_off_us=%" PRId64 " total_us=%" PRId64,
             powered_on_us - started_us, cleared_us - powered_on_us,
             draw_returned_us - cleared_us,
             transfer_completed ? transfer_done_us - started_us : -1,
             powered_off_us - draw_returned_us, powered_off_us - started_us);

    if (err != ESP_OK) {
        return err;
    }
    return transfer_completed ? ESP_OK : ESP_ERR_INVALID_STATE;
}

static void wait_ms(unsigned ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

esp_err_t ui_module_deep_clean(void)
{
    if (!initialized) return ESP_ERR_INVALID_STATE;
    ESP_LOGI(TAG, "Starting full-screen deep clean");
    esp_err_t err = screen_clean(wait_ms);
    ESP_LOGI(TAG, "Deep clean result=%s", esp_err_to_name(err));
    return err;
}

esp_err_t ui_module_present_fast(const uint8_t *previous, const uint8_t *pixels, const uint64_t *rows)
{
    if (!initialized) return ESP_ERR_INVALID_STATE;
    return epd_direct_update(previous, pixels, rows);
}
