#include "input.h"
#include "contacts.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define UP_PIN GPIO_NUM_25
#define DOWN_PIN GPIO_NUM_26
#define PRESS_PIN GPIO_NUM_27

// Count changes separately from the gesture filter. A very short closure
// can generate two edges between consecutive samples.
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static unsigned edges[3];

static void count_edge(void *arg)
{
    unsigned *counter = arg;
    portENTER_CRITICAL_ISR(&lock);
    ++*counter;
    portEXIT_CRITICAL_ISR(&lock);
}

void input_run(void)
{
    const gpio_config_t config = {
        .pin_bit_mask = (1ULL << UP_PIN) | (1ULL << DOWN_PIN) | (1ULL << PRESS_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&config));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(UP_PIN, count_edge, &edges[0]));
    ESP_ERROR_CHECK(gpio_isr_handler_add(DOWN_PIN, count_edge, &edges[1]));
    ESP_ERROR_CHECK(gpio_isr_handler_add(PRESS_PIN, count_edge, &edges[2]));
    TickType_t last_report = xTaskGetTickCount();
    static const char *const labels[] = {"IDLE", "UP", "DOWN", "PRESS", "AMBIGUOUS"};
    contacts_t state = {0};
    ESP_LOGI("wheel", "UP=GPIO%d DOWN=GPIO%d PRESS=GPIO%d COM=GND.", UP_PIN, DOWN_PIN, PRESS_PIN);
    for (;;) {
        int up = gpio_get_level(UP_PIN);
        int down = gpio_get_level(DOWN_PIN);
        int press = gpio_get_level(PRESS_PIN);
        contact_t raw = contacts_decode(up, down, press);
        contact_t result;
        if (contacts_sample(&state, raw, &result)) {
            ESP_LOGI("wheel", "GPIO%d=%d GPIO%d=%d GPIO%d=%d  %s",
                     UP_PIN, up, DOWN_PIN, down, PRESS_PIN, press, labels[raw]);
            if (result != IDLE) ESP_LOGI("wheel", "Gesture: %s", labels[result]);
        }
        TickType_t now = xTaskGetTickCount();
        if (now - last_report >= pdMS_TO_TICKS(1000)) {
            last_report = now;
            portENTER_CRITICAL(&lock);
            unsigned up_edges = edges[0], down_edges = edges[1], press_edges = edges[2];
            edges[0] = edges[1] = edges[2] = 0;
            portEXIT_CRITICAL(&lock);
            ESP_LOGI("wheel", "Live GPIO%d=%d GPIO%d=%d GPIO%d=%d | edges since last report: %u / %u / %u",
                     UP_PIN, up, DOWN_PIN, down, PRESS_PIN, press, up_edges, down_edges, press_edges);
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}
