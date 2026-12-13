#pragma once
#include "esp_err.h"
#include "app_types.h"
esp_err_t input_init(void (*emit)(reader_key_t));
esp_err_t input_prepare_wakeup(void);
