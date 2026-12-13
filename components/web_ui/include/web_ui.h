#pragma once
#include <stdbool.h>
#include "esp_err.h"
esp_err_t web_ui_start(const char *address, bool storage_ready);
esp_err_t web_ui_stop(void);
