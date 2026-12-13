#include "input.h"
#include "wheel.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "sdkconfig.h"

typedef struct {
    int gpio;
    reader_key_t key;
    unsigned samples, held;
    bool pressed, wait_release;
} button_t;

static button_t buttons[] = {
    {.gpio = CONFIG_READER_NEXT_GPIO, .key = KEY_NEXT},
    {.gpio = CONFIG_READER_PREV_GPIO, .key = KEY_PREV},
    {.gpio = CONFIG_READER_SELECT_GPIO, .key = KEY_SELECT},
};
static void (*send_key)(reader_key_t);

#if CONFIG_READER_THUMBWHEEL
#define UP_PIN GPIO_NUM_10
#define DOWN_PIN GPIO_NUM_39
#define PRESS_PIN GPIO_NUM_48
#define WHEEL_MASK ((1ULL << UP_PIN) | (1ULL << DOWN_PIN) | (1ULL << PRESS_PIN))
static wheel_t wheel;
static const int wheel_pins[] = {UP_PIN, DOWN_PIN, PRESS_PIN};

static unsigned wheel_contacts(void)
{
    return (gpio_get_level(UP_PIN) ? 0 : WHEEL_UP) |
           (gpio_get_level(DOWN_PIN) ? 0 : WHEEL_DOWN) |
           (gpio_get_level(PRESS_PIN) ? 0 : WHEEL_PRESS);
}
#endif

static void poll_onboard(void)
{
    for (button_t *b = buttons; b < buttons + 3; ++b) {
        if (b->gpio < 0) continue;
        bool down = !gpio_get_level(b->gpio);
        if (b->wait_release) {
            if (down) b->samples = 0;
            else if (++b->samples >= 3) {
                b->wait_release = false;
                b->samples = 0;
            }
            continue;
        }
        if (b->pressed && b->held < 1000) b->held++;
        if (down == b->pressed) {
            b->samples = 0;
            continue;
        }
        if (++b->samples < 3) continue;
        b->samples = 0;
        b->pressed = down;
        bool multi = b->key == KEY_NEXT && (buttons[1].gpio < 0 || buttons[2].gpio < 0);
        if (down) {
            b->held = 0;
            if (!multi && b->key != KEY_SELECT) send_key(b->key);
        } else if (multi) {
            if (buttons[2].gpio < 0 && b->held >= 500) send_key(KEY_SETTINGS);
            else if (buttons[2].gpio < 0 && b->held >= 300) send_key(KEY_WEB);
            else if (buttons[2].gpio < 0 && b->held >= 200) send_key(KEY_BACK);
            else if (buttons[2].gpio < 0 && b->held >= 120) send_key(KEY_SELECT);
            else if (buttons[1].gpio < 0 && b->held >= 50) send_key(KEY_PREV);
            else send_key(KEY_NEXT);
        } else if (b->key == KEY_SELECT) {
            if (b->held >= 500) send_key(KEY_SETTINGS);
            else if (b->held >= 300) send_key(KEY_WEB);
            else send_key(b->held >= 70 ? KEY_BACK : KEY_SELECT);
        }
    }
}

static void poll(void *arg)
{
    bool poll_buttons = false;
    while (true) {
#if CONFIG_READER_THUMBWHEEL
        reader_key_t event;
        if (wheel_sample(&wheel, wheel_contacts(), esp_timer_get_time(), &event)) {
            send_key(event);
            ESP_LOGI("input", "wheel %s", event == KEY_PREV ? "up" : event == KEY_NEXT ? "down" :
                     event == KEY_SELECT ? "press" : event == KEY_BACK ? "back" :
                     event == KEY_WEB ? "Wi-Fi" : "settings");
        }
#endif
        // Preserve the original 10 ms button timing alongside 5 ms wheel samples.
        poll_buttons = !poll_buttons;
        if (poll_buttons) poll_onboard();
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

esp_err_t input_init(void (*emit)(reader_key_t))
{
    uint64_t mask = 0;
    for (unsigned i = 0; i < 3; ++i) {
        int pin = buttons[i].gpio;
        if (pin < 0) continue;
        // Reserve panel, SDSPI, battery, USB and flash/PSRAM lines.
        if (!GPIO_IS_VALID_GPIO(pin) || pin <= 16 || pin == 19 || pin == 20 ||
            (pin >= 26 && pin <= 42) || (mask & (1ULL << pin))) return ESP_ERR_INVALID_ARG;
        if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1 &&
            esp_sleep_is_valid_wakeup_gpio(pin)) {
            esp_err_t err = rtc_gpio_deinit(pin);
            if (err != ESP_OK) return err;
            buttons[i].wait_release = true;
        }
        mask |= 1ULL << pin;
        ESP_LOGI("input", "key %u GPIO %d", i, pin);
    }
#if CONFIG_READER_THUMBWHEEL
    // These three free pins are allowed only for this board wiring.
    if (mask & WHEEL_MASK) return ESP_ERR_INVALID_ARG;
    mask |= WHEEL_MASK;
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1) {
        for (unsigned i = 0; i < sizeof(wheel_pins) / sizeof(*wheel_pins); ++i) {
            int pin = wheel_pins[i];
            if (!esp_sleep_is_valid_wakeup_gpio(pin)) continue;
            esp_err_t err = rtc_gpio_deinit(pin);
            if (err != ESP_OK) return err;
        }
        wheel.blocked = true;
    }
    ESP_LOGI("input", "Wheel up GPIO%d, down GPIO%d, press GPIO%d", UP_PIN, DOWN_PIN, PRESS_PIN);
#endif
    gpio_config_t cfg = {.pin_bit_mask = mask, .mode = GPIO_MODE_INPUT,
                         .pull_up_en = GPIO_PULLUP_ENABLE};
    esp_err_t err = gpio_config(&cfg);
    if (err != ESP_OK) return err;
    send_key = emit;
    return xTaskCreate(poll, "input", 3072, NULL, 6, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t input_prepare_wakeup(void)
{
    uint64_t mask = 0;
    for (unsigned i = 0; i < 3; ++i) {
        int pin = buttons[i].gpio;
        if (pin < 0) continue;
        if (!gpio_get_level(pin)) return ESP_ERR_INVALID_STATE;
        if (!esp_sleep_is_valid_wakeup_gpio(pin)) continue;
        mask |= 1ULL << pin;
    }
#if CONFIG_READER_THUMBWHEEL
    if (wheel_contacts()) return ESP_ERR_INVALID_STATE;
    // RTC capability follows the physical GPIO even if the wheel is rewired.
    for (unsigned i = 0; i < sizeof(wheel_pins) / sizeof(*wheel_pins); ++i) {
        int pin = wheel_pins[i];
        if (!esp_sleep_is_valid_wakeup_gpio(pin)) continue;
        mask |= 1ULL << pin;
    }
#endif
    if (!mask) return ESP_ERR_NOT_SUPPORTED;
    for (int pin = 0; pin < GPIO_NUM_MAX; ++pin) {
        if (!(mask & (1ULL << pin))) continue;
        esp_err_t err = rtc_gpio_pullup_en(pin);
        if (err == ESP_OK) err = rtc_gpio_pulldown_dis(pin);
        if (err != ESP_OK) return err;
        ESP_LOGI("input", "Wake enabled on GPIO%d", pin);
    }
    return esp_sleep_enable_ext1_wakeup_io(mask, ESP_EXT1_WAKEUP_ANY_LOW);
}
