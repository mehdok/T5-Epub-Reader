#pragma once
#include "esp_err.h"

typedef struct {
    char ssid[24];
    char password[13];
    char address[16];
} wifi_access_t;

esp_err_t wifi_module_start(wifi_access_t *access);
void wifi_module_stop(void);
