#include "refresh.h"
#include "epd_mask.h"
#include "layout_module.h"
#include "library_nav.h"
#include "settings_layout.h"
#include "battery_module.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t page[UI_NATIVE_PAGE_BYTES], history[UI_NATIVE_PAGE_BYTES], physical[UI_NATIVE_PAGE_BYTES];
static int mv = 3800;
static bool fail_full, fail_partial;
static unsigned partial_calls, full_calls, last_cycles, cleans;
esp_err_t ui_module_deep_clean(void) { ++cleans; return fail_full ? ESP_FAIL : ESP_OK; }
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

esp_err_t ui_module_present_masked(const uint8_t *pixels, const uint64_t *rows, unsigned cycles)
{
    last_cycles = cycles;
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
    assert(refresh_present(&state, &record, page, view, (display_options_t){.limit=limit}) == ESP_OK);
    assert(record.valid && state.action == expected);
    assert(!memcmp(original, page, sizeof(page)));
    if (state.known) assert(!memcmp(history, physical, sizeof(history)));
    if (expected == REFRESH_SKIP) assert(before == full_calls + partial_calls);
}

int main(void)
{
    library_layout_t view = {.total = 2, .names = {"Book_A.EPUB", "Book B.epub"}, .chapters = {1}};
    layout_library(page, &view);
    show(DISPLAY_LIBRARY, 10, REFRESH_FULL);
    show(DISPLAY_LIBRARY, 10, REFRESH_SKIP);
    view.focus = library_move(0, 0, 2, 1);
    assert(view.focus == 1);
    layout_library(page, &view);
    show(DISPLAY_LIBRARY, 10, REFRESH_REGION);
    assert(last_cycles == 4);
    // A row selection leaves the header, toolbar and all other rows alone.
    for (unsigned y = 0; y < UI_NATIVE_HEIGHT; ++y)
        assert(!(state.mask.rows[y] & ~(((UINT64_C(1) << 50) - 1) ^ ((UINT64_C(1) << 35) - 1))));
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
    layout_settings(page, &(settings_layout_t){.help="Toggle resume", .values={[OPT_RESUME]="On"}});
    show(DISPLAY_SETTINGS, 10, REFRESH_FULL);
    memset(page, 0, sizeof(page));
    layout_library_battery(page, 0);
    show(DISPLAY_SETTINGS, 10, REFRESH_FULL);
    fail_partial = true;
    page[0] ^= 1;
    show(DISPLAY_SETTINGS, 10, REFRESH_FULL);
    assert(state.partial_error == ESP_FAIL && record.count == 0);
    fail_full = true;
    page[0] ^= 1;
    assert(refresh_present(&state, &record, page, DISPLAY_SETTINGS, (display_options_t){.limit=10}) == ESP_FAIL);
    assert(!state.known && !record.valid);
    fail_full = fail_partial = false;
    show(DISPLAY_SETTINGS, 10, REFRESH_FULL);
    layout_page(page, "Chapter 1", 0, "Page 1");
    show(DISPLAY_PAGE, 10, REFRESH_FULL);
    page[0] ^= 1;
    show(DISPLAY_PAGE, 10, REFRESH_FULL);
    state = (refresh_state_t){.previous = history, .waking = true};
    page[0] ^= 1;
    show(DISPLAY_PAGE, 10, REFRESH_FULL);
    display_options_t options = {.action = DISPLAY_FORCE, .limit = 10, .reduced = true};
    assert(refresh_present(&state, &record, page, DISPLAY_PAGE, options) == ESP_OK);
    assert(state.action == REFRESH_FULL && !record.count);
    layout_library(page, &view);
    show(DISPLAY_LIBRARY, 10, REFRESH_FULL);
    page[0] ^= 1;
    options.action = DISPLAY_AUTO;
    assert(refresh_present(&state, &record, page, DISPLAY_LIBRARY, options) == ESP_OK);
    assert(last_cycles == 1 && record.count == 1);
    options.action = DISPLAY_CLEAN;
    fail_full = true;
    assert(refresh_present(&state, &record, page, DISPLAY_LIBRARY, options) == ESP_FAIL);
    assert(!state.known && !record.valid && record.count == 1);
    fail_full = false;
    assert(refresh_present(&state, &record, page, DISPLAY_LIBRARY, options) == ESP_OK);
    assert(cleans == 2 && state.action == REFRESH_FULL && !record.count);
    state = (refresh_state_t){0};
    layout_library(page, &view);
    show(DISPLAY_LIBRARY, 10, REFRESH_FULL);
    page[0] ^= 1;
    show(DISPLAY_LIBRARY, 10, REFRESH_FULL);
    assert(library_move(0, 0, 2, -1) == LIB_RESCAN);
    assert(library_move(1, 0, 2, 1) == LIB_WIFI);
    assert(library_move(LIB_RESCAN, 0, 0, 1) == LIB_WIFI);
    assert(library_move(4, 0, 12, 1) == LIB_NEXT);
    assert(library_move(1, 10, 12, 1) == LIB_PREVIOUS);
    assert(library_move(LIB_PREVIOUS, 10, 12, 1) == LIB_WIFI);
    for (unsigned count = 0; count <= 64; ++count) {
        for (unsigned first = 0; first < (count ? count : 1); first += LIBRARY_ROWS) {
            for (unsigned item = 0; item < LIB_END; ++item) {
                if (!library_available(item, first, count)) continue;
                unsigned next = library_move(item, first, count, 1);
                assert(library_move(next, first, count, -1) == item);
            }
        }
    }
    view = (library_layout_t){.missing=true, .focus=LIB_RESCAN};
    layout_library(page, &view);
    view.missing = false;
    layout_library(history, &view);
    assert(memcmp(page, history, sizeof(page)));
    view = (library_layout_t){.total=12, .first=5, .focus=LIB_PREVIOUS,
        .names={"Book_With_Very_Long_Name_And_Many_Words.epub", "ééééééééééééééééééééééééé.epub",
                "Title.epub", "Title 2.epub", "Title 3.epub"}};
    layout_library(page, &view);
    puts("Library navigation and rendering passed");
    puts("Regional refresh, battery, wake, cleanup and recovery passed");
}
