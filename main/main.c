#include "esp_log.h"
#include "esp_psram.h"
#include "ui_module.h"
#include "display_manager.h"
#include "coordinator.h"

void app_main(void)
{
    ESP_LOGI("reader", "PSRAM %u bytes", (unsigned)esp_psram_get_size());
    ESP_ERROR_CHECK(ui_module_init());
    ESP_ERROR_CHECK(display_manager_init());
    ESP_ERROR_CHECK(coordinator_init());
}
