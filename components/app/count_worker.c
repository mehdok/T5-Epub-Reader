#include "count_worker.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

typedef struct {
    const char *path;
    unsigned index;
    char *out;
    size_t size;
    rich_document_t *doc;
} request_t;

static QueueHandle_t requests, results;
static bool running, unavailable;

static void parse_chapters(void *arg)
{
    request_t job;
    while (xQueueReceive(requests, &job, portMAX_DELAY)) {
        int64_t start = esp_timer_get_time();
        esp_err_t err = epub_read_document(job.path, job.index, job.out, job.size, NULL, job.doc);
        int ms = (int)((esp_timer_get_time()-start)/1000);
        if (ms >= 30) ESP_LOGI("perf", "idle_chapter_ms=%d core=%d", ms, xPortGetCoreID());
        xQueueSend(results, &err, portMAX_DELAY);
    }
}

static void start_worker(void)
{
    requests = xQueueCreate(1, sizeof(request_t));
    results = xQueueCreate(1, sizeof(esp_err_t));
    // Lower priority than the coordinator. Either core can run the parser.
    if (requests && results &&
        xTaskCreate(parse_chapters, "book_index", 12288, NULL, 2, NULL) == pdPASS) return;
    if (requests) vQueueDelete(requests);
    if (results) vQueueDelete(results);
    requests = results = NULL;
    unavailable = true;
    ESP_LOGW("pagination", "Using synchronous chapter reads");
}

bool count_worker_poll(const char *path, unsigned index, char *out, size_t size,
                       rich_document_t *doc, esp_err_t *result)
{
    if (!requests && !unavailable) start_worker();
    if (unavailable) {
        *result = epub_read_document(path, index, out, size, NULL, doc);
        return true;
    }
    if (!running) {
        request_t job = {path, index, out, size, doc};
        running = xQueueSend(requests, &job, 0) == pdTRUE;
        return false;
    }
    if (!xQueueReceive(results, result, 0)) return false;
    running = false;
    return true;
}

void count_worker_drain(void)
{
    if (!running) return;
    esp_err_t discarded;
    xQueueReceive(results, &discarded, portMAX_DELAY);
    running = false;
}
