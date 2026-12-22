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
#include <stdlib.h>
#include <string.h>
#include "activity.h"
#include "rich_layout.h"

typedef enum { FRAME, WATCH, END, ENABLE, SUSPEND } command_t;
typedef struct {
    command_t command;
    int64_t accepted;
    unsigned slot, percent;
    bool enable;
    const char *label;
    display_view_t view;
    display_options_t options;
} job_t;
static QueueHandle_t jobs, results;
static uint8_t *slots[3];

static refresh_state_t state;
static RTC_DATA_ATTR refresh_record_t retained;

// The display task is the sole writer of the physical history. Keep its
// pristine frame until either a real presentation or a cancelled operation.
static uint8_t *base;
static bool enabled;
static activity_t activity;

static void restore_activity(void)
{
    if (!base) return;
    esp_err_t err = refresh_feedback(&state, base);
    if (err != ESP_OK) err = ui_module_present(base);
    free(state.previous);
    state.previous = base;
    base = NULL;
    state.known = retained.valid = err == ESP_OK;
    if (err != ESP_OK) ESP_LOGW("activity", "Restore failed: %s", esp_err_to_name(err));
}

static void paint_activity(void)
{
    int64_t now = esp_timer_get_time();
    unsigned percent = now - activity.accepted >= 3000000 ? activity.percent : 0;
    activity.last_paint = now;
    activity.shown = percent;
    activity.painted_label = activity.label;
    activity.detailed = now - activity.accepted >= 1000000;
    activity.painted = true;
    if (!state.known || !state.previous || (!base && !retained.valid)) return;
    uint8_t *page = heap_caps_malloc(UI_NATIVE_PAGE_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!page) return; // Real page rendering takes priority.
    memcpy(page, base ? base : state.previous, UI_NATIVE_PAGE_BYTES);
    bool reading = retained.view == DISPLAY_BOOK || retained.view == DISPLAY_PAGE;
    layout_activity(page, retained.orientation, reading, retained.battery, activity.label, percent);
    // A final frame or cancellation may have arrived during preparation.
    if (uxQueueMessagesWaiting(jobs)) {
        free(page);
        activity.painted = false;
        return;
    }
    esp_err_t err = refresh_feedback(&state, page);
    if (err == ESP_OK) {
        if (base) free(state.previous);
        else base = state.previous;
        state.previous = page;
        retained.valid = false;
        ESP_LOGI("activity", "%s wait_ms=%" PRId64, activity.label, (now-activity.accepted)/1000);
    } else {
        free(page);
        if (!state.known) {
            retained.valid = false;
            if (base) restore_activity();
            else state.known = retained.valid = ui_module_present(state.previous) == ESP_OK;
        }
    }
}

static void present_task(void *arg)
{
    state.waking = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1;
    job_t job;
    for (;;) {
        int64_t deadline = activity_deadline(&activity);
        int64_t remaining = deadline - esp_timer_get_time();
        TickType_t wait = !deadline ? portMAX_DELAY : remaining <= 0 ? 0 :
                          pdMS_TO_TICKS(remaining / 1000) + 1;
        if (!xQueueReceive(jobs, &job, wait)) {
            paint_activity();
            continue;
        }
        if (job.command == WATCH) {
            if (enabled) activity_watch(&activity, job.accepted, job.label, job.percent);
            continue;
        }
        if (job.command == ENABLE || job.command == SUSPEND) {
            enabled = job.command == ENABLE && job.enable && CONFIG_READER_PARTIAL_LIMIT;
            if (!enabled) {
                activity_retire(&activity, job.accepted);
                restore_activity();
            }
            if (job.command == SUSPEND) {
                esp_err_t done = ESP_OK;
                xQueueSend(results, &done, portMAX_DELAY);
            }
            continue;
        }
        activity_retire(&activity, job.accepted);
        if (job.command == END) {
            if (!activity.accepted) restore_activity();
            continue;
        }
        // Diff directly from the visible indicator to the destination.
        int64_t start = esp_timer_get_time();
        esp_err_t err = refresh_present(&state, &retained, slots[job.slot], job.view,
                                        job.options);
        if (base && err != ESP_OK) {
            // A failed destination must not leave the hourglass on the panel.
            restore_activity();
            retained.valid = false;
        }
        free(base);
        base = NULL;
        if (state.partial_error != ESP_OK)
            ESP_LOGW("display", "Partial failed (%s), attempted full recovery",
                     esp_err_to_name(state.partial_error));
        refresh_action_t action = state.action;
        const char *mode = action == REFRESH_FAST ? "fast" :
                           action == REFRESH_FULL ? "full" :
                           action == REFRESH_SKIP ? "skip" :
                           job.options.mode == PARTIAL_STANDARD ? "partial" : "reduced";
        ESP_LOGI("display", "mode=%s partial_count=%u masked_words=%u dispatch_us=%" PRId64
                 " panel_us=%" PRId64 " image=%d result=%s",
                 mode, job.view == DISPLAY_BOOK ? retained.page_count : retained.count,
                 (action == REFRESH_REGION || action == REFRESH_FAST) ? state.mask.words : 0,
                 start - job.accepted, esp_timer_get_time() - start, job.options.has_image, esp_err_to_name(err));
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
    jobs = xQueueCreate(12, sizeof(job_t));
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
    job_t job = {.slot = index, .accepted = accepted_us, .view = view, .options = options};
    xQueueSend(jobs, &job, portMAX_DELAY);
}

esp_err_t display_manager_wait(void)
{
    esp_err_t result;
    xQueueReceive(results, &result, portMAX_DELAY);
    return result;
}

void display_activity_waiting(int64_t accepted)
{
    job_t job = {.command = WATCH, .accepted = accepted};
    xQueueSend(jobs, &job, 0); // Never block input polling.
}

void display_activity_update(int64_t accepted, const char *label, unsigned percent)
{
    job_t job = {.command = WATCH, .accepted = accepted, .label = label, .percent = percent};
    xQueueSend(jobs, &job, 0);
}

void display_activity_end(int64_t through)
{
    job_t job = {.command = END, .accepted = through};
    xQueueSend(jobs, &job, portMAX_DELAY);
}

void display_activity_enable(bool on)
{
    job_t job = {.command = ENABLE, .accepted = esp_timer_get_time(), .enable = on};
    xQueueSend(jobs, &job, portMAX_DELAY);
}

void display_activity_suspend(void)
{
    job_t job = {.command = SUSPEND, .accepted = esp_timer_get_time()};
    xQueueSend(jobs, &job, portMAX_DELAY);
    display_manager_wait();
}
