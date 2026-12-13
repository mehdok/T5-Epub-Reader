#include "battery_module.h"
#include "layout_module.h"
#include "display_manager.h"
#include "ui_module.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_rom_crc.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <inttypes.h>

typedef struct { unsigned slot; int64_t accepted; } job_t;
static QueueHandle_t jobs, results;
static uint8_t *slots[3];

// Only skip the first repaint after deep sleep, and only for identical pixels.
static RTC_DATA_ATTR uint32_t retained_crc;
static RTC_DATA_ATTR bool retained_valid;

static void present_task(void *arg)
{
    bool waking = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1;
    job_t job;
    while (xQueueReceive(jobs, &job, portMAX_DELAY)) {
        int64_t start = esp_timer_get_time();
        uint32_t crc = esp_rom_crc32_le(0, slots[job.slot], UI_NATIVE_PAGE_BYTES);
        bool unchanged = waking && retained_valid && crc == retained_crc;
        waking = false;
        esp_err_t err = ESP_OK;
        if (!unchanged) {
            // Keep the cached page and wake checksum independent of battery voltage.
            layout_battery(slots[job.slot], battery_module_read_mv());
            err = ui_module_present(slots[job.slot]);
            layout_battery(slots[job.slot], 0);
        }
        retained_valid = err == ESP_OK;
        retained_crc = crc;
        if (unchanged) ESP_LOGI("display", "Reusing retained page");
        ESP_LOGI("display", "dispatch_us=%" PRId64 " panel_us=%" PRId64 " result=%s",
                 start - job.accepted, esp_timer_get_time() - start, esp_err_to_name(err));
        xQueueSend(results, &err, portMAX_DELAY);
    }
}

esp_err_t display_manager_init(void)
{
    for (unsigned i = 0; i < 3; i++) {
        slots[i] = heap_caps_malloc(UI_NATIVE_PAGE_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!slots[i]) return ESP_ERR_NO_MEM;
    }
    jobs = xQueueCreate(1, sizeof(job_t));
    results = xQueueCreate(1, sizeof(esp_err_t));
    if (!jobs || !results) return ESP_ERR_NO_MEM;
    return xTaskCreate(present_task, "ui_update", 8192, NULL, 5, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

uint8_t *display_manager_slot(unsigned index)
{
    return index < 3 ? slots[index] : NULL;
}

void display_manager_submit(unsigned index, int64_t accepted_us)
{
    job_t job = {index, accepted_us};
    xQueueSend(jobs, &job, portMAX_DELAY);
}

esp_err_t display_manager_wait(void)
{
    esp_err_t result;
    xQueueReceive(results, &result, portMAX_DELAY);
    return result;
}
