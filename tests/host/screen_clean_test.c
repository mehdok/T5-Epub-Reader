#include "screen_clean.h"
#include <assert.h>
#include <stdio.h>

static int powered, clears, pulses, waits, fail_at;

void epd_poweron(void) { assert(!powered); powered = 1; }
void epd_poweroff(void) { assert(powered); powered = 0; }
Rect_t epd_full_screen(void) { return (Rect_t){0, 0, EPD_WIDTH, EPD_HEIGHT}; }

esp_err_t epd_clear(void)
{
    assert(powered && pulses == (clears == 0 ? 0 : clears == 1 ? 20 : 60));
    ++clears;
    return fail_at == -clears ? ESP_FAIL : ESP_OK;
}

esp_err_t epd_push_pixels(Rect_t area, int16_t time, int32_t color)
{
    assert(powered && time == 50 && color == (pulses >= 20));
    assert(clears == color + 1 && waits == pulses + 1);
    assert(!area.x && !area.y && area.width == EPD_WIDTH && area.height == EPD_HEIGHT);
    ++pulses;
    return fail_at == pulses ? ESP_FAIL : ESP_OK;
}

static void delay_ms(unsigned ms)
{
    assert(powered && ms == (waits ? 500 : 10));
    ++waits;
}

int main(void)
{
    for (fail_at = -3; fail_at <= 60; ++fail_at) {
        clears = pulses = waits = 0;
        assert(screen_clean(delay_ms) == (fail_at ? ESP_FAIL : ESP_OK));
        assert(!powered);
        if (!fail_at) assert(clears == 3 && pulses == 60 && waits == 61);
        if (fail_at > 0) assert(pulses == fail_at && waits == pulses);
        if (fail_at < 0) assert(clears == -fail_at);
    }
    puts("Screen cleaning sequence and power-off on failure passed");
}
