#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

typedef struct {
    gpio_num_t data_0;
    gpio_num_t data_1;
    gpio_num_t data_2;
    gpio_num_t data_3;
    gpio_num_t data_4;
    gpio_num_t data_5;
    gpio_num_t data_6;
    gpio_num_t data_7;
    gpio_num_t clock;
    gpio_num_t start_pulse;
} i2s_bus_config;

esp_err_t i2s_bus_init(const i2s_bus_config *cfg);
uint8_t *i2s_get_current_buffer(void);
esp_err_t i2s_start_line_output(void);
esp_err_t i2s_wait_for_line(void);
