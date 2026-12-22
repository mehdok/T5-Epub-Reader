#include "refresh.h"
#include "epd_mask.h"
#include "layout_module.h"
#include "battery_module.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t page[UI_NATIVE_PAGE_BYTES], history[UI_NATIVE_PAGE_BYTES], physical[UI_NATIVE_PAGE_BYTES];
static int mv = 3800;
static bool fail_full, fail_partial;
static unsigned partial_calls, full_calls;
static refresh_state_t state = {.previous = history};
static refresh_record_t record;

int battery_module_read_mv(void) { return mv; }

esp_err_t ui_module_present(const uint8_t *pixels)
{
    ++full_calls;
    if (fail_full) return ESP_FAIL;
    memcpy(physical, pixels, sizeof(physical));
    return ESP_OK;
}

esp_err_t ui_module_present_masked(const uint8_t *pixels, const uint64_t *rows)
{
    ++partial_calls;
    if (fail_partial) return ESP_FAIL;
    for (unsigned y = 0; y < UI_NATIVE_HEIGHT; ++y) {
        uint32_t drive[EPD_WIDTH / 16];
        memset(drive, 0x55, sizeof(drive));
        mask_row(drive, rows[y]);
        for (unsigned x = 0; x < EPD_WIDTH / 16; ++x) {
            unsigned pos = y * UI_NATIVE_ROW_BYTES + x * 8;
            bool changed = memcmp(physical + pos, pixels + pos, 8) != 0;
            assert(drive[x] == (changed ? 0x55555555u : 0));
            if (drive[x]) memcpy(physical + pos, pixels + pos, 8);
        }
    }
    assert(!memcmp(physical, pixels, sizeof(physical)));
    return ESP_OK;
}

static void show(display_view_t view, unsigned limit, refresh_action_t expected)
{
    static uint8_t original[UI_NATIVE_PAGE_BYTES];
    memcpy(original, page, sizeof(page));
    unsigned before = partial_calls + full_calls;
    assert(refresh_present(&state, &record, page, view, limit) == ESP_OK);
    assert(record.valid && state.action == expected);
    assert(!memcmp(original, page, sizeof(page)));
    if (state.known) assert(!memcmp(history, physical, sizeof(history)));
    if (expected == REFRESH_SKIP) assert(before == full_calls + partial_calls);
}

int main(void)
{
    layout_page(page, "Library\n\nBook A", 0, "Book 1 of 2");
    show(DISPLAY_LIBRARY, 10, REFRESH_FULL);
    show(DISPLAY_LIBRARY, 10, REFRESH_SKIP);
    layout_page(page, "Library\n\nBook B", 0, "Book 2 of 2");
    show(DISPLAY_LIBRARY, 10, REFRESH_REGION);
    // Opposite corners, odd/even nibbles and adjacent output words.
    page[0] ^= 0x0f;
    page[7] ^= 0xf0;
    page[8] ^= 0x0f;
    page[sizeof(page)-1] ^= 0xf0;
    show(DISPLAY_LIBRARY, 10, REFRESH_REGION);
    assert(state.mask.words == 3 && state.mask.rows[0] == 3);
    assert(state.mask.rows[539] == (UINT64_C(1) << 59));

    memset(history, 0, sizeof(history));
    state = (refresh_state_t){.previous = history, .waking = true};
    mv = 4200;
    show(DISPLAY_LIBRARY, 10, REFRESH_SKIP);
    assert(record.count == 2 && record.mv == 3800);
    show(DISPLAY_LIBRARY, 10, REFRESH_REGION);
    assert(record.mv == 4200);
    for (unsigned n = 4; n <= 10; ++n) {
        page[0] ^= 1;
        show(DISPLAY_LIBRARY, 10, REFRESH_REGION);
        assert(record.count == n);
    }
    show(DISPLAY_LIBRARY, 10, REFRESH_SKIP);
    page[0] ^= 1;
    show(DISPLAY_LIBRARY, 10, REFRESH_FULL);
    assert(record.count == 0);
    page[0] ^= 1;
    show(DISPLAY_LIBRARY, 0, REFRESH_FULL);
    page[0] ^= 1;
    show(DISPLAY_SETTINGS, 10, REFRESH_FULL);
    memset(page, 0, sizeof(page));
    layout_battery(page, 0);
    show(DISPLAY_SETTINGS, 10, REFRESH_FULL);
    fail_partial = true;
    page[0] ^= 1;
    show(DISPLAY_SETTINGS, 10, REFRESH_FULL);
    assert(state.partial_error == ESP_FAIL && record.count == 0);
    fail_full = true;
    page[0] ^= 1;
    assert(refresh_present(&state, &record, page, DISPLAY_SETTINGS, 10) == ESP_FAIL);
    assert(!state.known && !record.valid);
    fail_full = fail_partial = false;
    show(DISPLAY_SETTINGS, 10, REFRESH_FULL);
    page[0] ^= 1;
    show(DISPLAY_PAGE, 10, REFRESH_FULL);
    page[0] ^= 1;
    show(DISPLAY_PAGE, 10, REFRESH_FULL);
    state = (refresh_state_t){.previous = history, .waking = true};
    page[0] ^= 1;
    show(DISPLAY_PAGE, 10, REFRESH_FULL);
    state = (refresh_state_t){0};
    show(DISPLAY_LIBRARY, 10, REFRESH_FULL);
    page[0] ^= 1;
    show(DISPLAY_LIBRARY, 10, REFRESH_FULL);
    puts("Regional refresh, battery, wake, cleanup and recovery passed");
}
