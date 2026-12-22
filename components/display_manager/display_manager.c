#include "refresh.h"
#include "sdkconfig.h"
#include "display_manager.h"
#include "ui_module.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <inttypes.h>

typedef struct { unsigned slot; int64_t accepted; display_view_t view; display_options_t options; } job_t;
static QueueHandle_t jobs, results;
static uint8_t *slots[3];

static refresh_state_t state;
static RTC_DATA_ATTR refresh_record_t retained;

static void present_task(void *arg)
{
    state.waking = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1;
    job_t job;
    while (xQueueReceive(jobs, &job, portMAX_DELAY)) {
        int64_t start = esp_timer_get_time();
        esp_err_t err = refresh_present(&state, &retained, slots[job.slot], job.view,
                                        job.options);
        if (state.partial_error != ESP_OK)
            ESP_LOGW("display", "Partial failed (%s), attempted full recovery",
                     esp_err_to_name(state.partial_error));
        refresh_action_t action = state.action;
        const char *mode = action == REFRESH_FAST ? "fast" :
                           action == REFRESH_FULL ? "full" :
                           action == REFRESH_SKIP ? "skip" :
                           job.options.mode == PARTIAL_STANDARD ? "partial" : "reduced";
        ESP_LOGI("display", "mode=%s partial_count=%u masked_words=%u dispatch_us=%" PRId64
                 " panel_us=%" PRId64 " result=%s",
                 mode, job.view == DISPLAY_BOOK ? retained.page_count : retained.count,
                 (action == REFRESH_REGION || action == REFRESH_FAST) ? state.mask.words : 0,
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
    state.previous = heap_caps_malloc(UI_NATIVE_PAGE_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!state.previous) ESP_LOGW("display", "No history buffer, using full updates");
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
    display_manager_submit_view(index, accepted_us, DISPLAY_PAGE, (display_options_t){0});
}

void display_manager_submit_view(unsigned index, int64_t accepted_us, display_view_t view,
                                 display_options_t options)
{
    job_t job = {index, accepted_us, view, options};
    xQueueSend(jobs, &job, portMAX_DELAY);
}

esp_err_t display_manager_wait(void)
{
    esp_err_t result;
    xQueueReceive(results, &result, portMAX_DELAY);
    return result;
}
