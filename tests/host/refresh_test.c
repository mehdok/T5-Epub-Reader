#include "refresh.h"
#include "activity.h"
#include "rich_layout.h"
#include "reader_header.h"
#include "epd_mask.h"
#include "epd_direct.h"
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

static uint8_t drive_bytes[DIRECT_BYTES];
static unsigned fast_calls;

esp_err_t ui_module_present_fast(const uint8_t *previous, const uint8_t *pixels, const uint64_t *rows)
{
    assert(!memcmp(previous, physical, sizeof(physical)));
    memset(drive_bytes, 0xff, sizeof(drive_bytes));
    if (!epd_direct_pack(drive_bytes, previous, pixels, rows)) return ESP_ERR_NOT_SUPPORTED;
    ++fast_calls;
    if (fail_partial) return ESP_FAIL;
    // Simulate each drive code independently and check the whole physical image.
    for (unsigned y = 0; y < EPD_HEIGHT; ++y) {
        if (!rows[y]) continue;
        for (unsigned x = 0; x < EPD_WIDTH; ++x) {
            unsigned pixel = y * EPD_WIDTH + x;
            unsigned code = (drive_bytes[pixel / 4] >> (2 * (pixel % 4))) & 3;
            unsigned shift = 4 * (pixel % 2);
            unsigned old = (physical[pixel / 2] >> shift) & 15;
            unsigned next = (pixels[pixel / 2] >> shift) & 15;
            assert(code == (old == next ? 0u : next == 0 ? 1u : 2u));
            if (code == 1) physical[pixel / 2] &= ~(15u << shift);
            if (code == 2) physical[pixel / 2] |= 15u << shift;
        }
    }
    assert(!memcmp(physical, pixels, sizeof(physical)));
    return ESP_OK;
}

static void test_fast(void)
{
    uint64_t rows[EPD_HEIGHT] = {1};
    for (unsigned a = 0; a < 16; ++a) {
        for (unsigned b = 0; b < 16; ++b) {
            history[0] = a;
            page[0] = b;
            bool ok = epd_direct_pack(drive_bytes, history, page, rows);
            assert(ok == (a == b || (a == 0 && b == 15) || (a == 15 && b == 0)));
            if (ok) assert(drive_bytes[0] == (a == b ? 0 : b ? 2 : 1));
        }
    }
    for (unsigned i = 0; i < 256; ++i) page[i] = i;
    layout_monochrome(page);
    for (unsigned i = 0; i < 256; ++i)
        assert(page[i] == ((i % 16 >= 8 ? 15 : 0) + (i / 16 >= 8 ? 240 : 0)));

    state = (refresh_state_t){.previous = history};
    record = (refresh_record_t){0};
    display_options_t fast = {.limit=3, .mode=PARTIAL_FAST};
    library_layout_t view = {.total=2, .names={"Book A.epub","Book B.epub"}};
    static cover_bitmap_t art;
    memset(art.pixels, 0x49, sizeof(art.pixels));
    view.covers[0] = &art;
    view.titles[0] = "An example book";
    view.authors[0] = "An example author";
    layout_library(page, &view);
    assert(refresh_present(&state, &record, page, DISPLAY_LIBRARY, fast) == ESP_OK);
    assert(state.action == REFRESH_FULL);
    view.monochrome_covers = true;
    memset(art.pixels, 0x33, sizeof(art.pixels));
    layout_library(page, &view);
    layout_monochrome(page);
    unsigned white = 0;
    for (int x = 43; x < 43+56; ++x)
        for (int y = 179; y < 179+84; ++y) {
            unsigned pixel = x*LAYOUT_NATIVE_WIDTH + LAYOUT_NATIVE_WIDTH-1-y;
            white += ((page[pixel/2] >> (4*(pixel%2))) & 15) == 15;
        }
    assert(white > 750 && white < 1100);
    assert(refresh_present(&state, &record, page, DISPLAY_LIBRARY, fast) == ESP_OK);
    assert(state.action == REFRESH_REGION && last_cycles == 1 && fast_calls == 0);
    view.focus = 1;
    layout_library(page, &view);
    layout_monochrome(page);
    assert(refresh_present(&state, &record, page, DISPLAY_LIBRARY, fast) == ESP_OK);
    assert(state.action == REFRESH_FAST && fast_calls == 1 && record.count == 2);
    state = (refresh_state_t){.previous=history, .waking=true};
    assert(refresh_present(&state, &record, page, DISPLAY_LIBRARY, fast) == ESP_OK);
    assert(state.action == REFRESH_SKIP && record.count == 2);
    page[0] ^= 0xff;
    page[sizeof(page)-1] ^= 0xff;
    assert(refresh_present(&state, &record, page, DISPLAY_LIBRARY, fast) == ESP_OK);
    assert(state.action == REFRESH_FAST && record.count == 3);
    page[0] ^= 0xff;
    assert(refresh_present(&state, &record, page, DISPLAY_LIBRARY, fast) == ESP_OK);
    assert(state.action == REFRESH_FULL && record.count == 0 && fast_calls == 2);
    fail_partial = true;
    page[0] ^= 0xff;
    assert(refresh_present(&state, &record, page, DISPLAY_LIBRARY, fast) == ESP_OK);
    assert(state.action == REFRESH_FULL && state.partial_error == ESP_FAIL && fast_calls == 3);
    fail_partial = false;
    layout_page(page, "Book text", 0, "Page 1");
    assert(refresh_present(&state, &record, page, DISPLAY_PAGE, fast) == ESP_OK);
    page[0] ^= 0xff;
    assert(refresh_present(&state, &record, page, DISPLAY_PAGE, fast) == ESP_OK);
    assert(state.action == REFRESH_FULL && fast_calls == 3);
    puts("Fast pixel transitions, menu navigation, fallback and periodic cleaning passed");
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

static void test_book(void)
{
    state = (refresh_state_t){.previous = history};
    record = (refresh_record_t){.count = 7};
    display_options_t options = {.mode = PARTIAL_FAST, .limit = 2};
    layout_page(page, "Book text", 0, "Page 1");
    layout_monochrome(page);
    show(DISPLAY_BOOK, 0, REFRESH_FULL);
    memset(page, 0, sizeof(page));
    layout_battery(page, 0);
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_FAST && record.page_count == 1 && record.count == 7);
    memset(history, 0xff, sizeof(history));
    state = (refresh_state_t){.previous = history, .waking = true};
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_SKIP && record.page_count == 1);
    page[0] ^= 0xff;
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_FAST && record.page_count == 2);
    page[0] ^= 0xff;
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_FULL && !record.page_count);
    memset(page, 0x55, sizeof(page));
    layout_battery(page, 0);
    options.mode = PARTIAL_REDUCED;
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_REGION && last_cycles == 1 && record.page_count == 1);
    options.action = DISPLAY_FORCE;
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_FULL && !record.page_count && record.count == 7);
    options.action = DISPLAY_AUTO;
    fail_partial = true;
    page[0] ^= 1;
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_FULL && state.partial_error == ESP_FAIL);
    fail_partial = false;
    page[0] ^= 1;
    show(DISPLAY_BOOK, 0, REFRESH_FULL);
    memset(page, 0xff, sizeof(page));
    options.orientation = LANDSCAPE_RIGHT;
    options.mode = PARTIAL_FAST;
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_FULL);
    page[0] = 0;
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_FAST);
    state.waking = true;
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_SKIP);
    state.waking = true;
    options.orientation = LANDSCAPE_LEFT;
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_FULL);
    state.waking = true;
    options.battery = BATTERY_VOLTAGE;
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_FULL);
    state.waking = true;
    assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
    assert(state.action == REFRESH_SKIP);
    options.battery = BATTERY_BARS;
    options.has_image = true;
    for (unsigned i = 0; i < 4; ++i) {
        page[0] ^= 0xff;
        options.has_image = i < 2;
        assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
        assert(state.action == (i < 3 ? REFRESH_FULL : REFRESH_FAST));
        if (i == 1) {
            state.waking = true;
            assert(refresh_present(&state, &record, page, DISPLAY_BOOK, options) == ESP_OK);
            assert(state.action == REFRESH_SKIP && record.has_image);
        }
    }
    puts("Book refresh modes, wake, cleanup and transfer recovery passed");
}

static void test_library_covers(void)
{
    static cover_bitmap_t art;
    memset(art.pixels, 0x37, COVER_BYTES);
    display_options_t fast = {.limit=10, .mode=PARTIAL_FAST};
    for (int grid = 0; grid <= 1; ++grid) {
        library_layout_t view = {
            .total=9, .first=grid ? 4 : 0, .grid=grid, .fast=true, .chapters={5},
            .names={"A.epub","B.epub","C.epub","D.epub","E.epub"}, .covers={&art}
        };
        state = (refresh_state_t){.previous=history};
        record = (refresh_record_t){0};
        unsigned slots = grid ? LIBRARY_GRID : LIBRARY_ROWS;
        do {
            layout_library(page, &view);
            unsigned pos = grid ? 58*960+959-116 : 43*960+959-179;
            unsigned shade = (page[pos/2] >> (4*(pos%2))) & 15;
            assert(shade > 0 && shade < 15);
            assert(refresh_present(&state, &record, page, DISPLAY_LIBRARY, fast) == ESP_OK);
            assert(state.action == (view.focus ? REFRESH_FAST : REFRESH_FULL));
            view.focus = library_move(view.focus, view.first, view.total, slots, 1);
        } while (view.focus);
        view.hide_progress = true;
        layout_library(page, &view);
        view.chapters[0] = 123;
        layout_library(history, &view);
        assert(!memcmp(page, history, sizeof(page)));
        view.hide_progress = false;
        layout_library(history, &view);
        assert(memcmp(page, history, sizeof(page)));
    }
    puts("Grid and list selection preserve grayscale covers during Fast refresh");
}

static void test_activity(void)
{
    activity_t a = {0};
    activity_watch(&a, 100, NULL, 0);
    assert(activity_deadline(&a) == 300100);
    activity_retire(&a, 100);
    activity_watch(&a, 100, NULL, 0);
    assert(!activity_deadline(&a));
    activity_watch(&a, 200, "Opening book...", 0);
    activity_watch(&a, 200, NULL, 0);
    assert(!strcmp(a.label, "Opening book..."));
    a.painted = true;
    a.painted_label = a.label;
    a.last_paint = 300200;
    assert(!activity_deadline(&a));
    activity_watch(&a, 200, "Laying out pages", 30);
    assert(activity_deadline(&a) == 1000200);
    a.detailed = true;
    assert(activity_deadline(&a) == 3000200);
    a.last_paint = 3000200;
    a.shown = 30;
    assert(!activity_deadline(&a));
    activity_watch(&a, 200, a.label, 55);
    assert(activity_deadline(&a) == 4000200);
    activity_retire(&a, 201);
    assert(!activity_deadline(&a));

    // Drive the real mask and pixel transition logic against the simulated panel.
    static uint8_t pristine[UI_NATIVE_PAGE_BYTES];
    for (unsigned orientation = PORTRAIT; orientation < ORIENTATION_COUNT; ++orientation) {
        memset(history, 255, sizeof(history));
        memcpy(pristine, history, sizeof(history));
        memcpy(physical, history, sizeof(history));
        state = (refresh_state_t){.previous = history, .known = true};
        memcpy(page, history, sizeof(page));
        layout_activity(page, orientation, true, BATTERY_BARS, "Loading page...", 0);
        unsigned prior = fast_calls;
        assert(refresh_feedback(&state, page) == ESP_OK && fast_calls == prior+1);
        assert(memcmp(physical, pristine, sizeof(physical)));
        state.previous = page;
        assert(refresh_feedback(&state, pristine) == ESP_OK);
        assert(!memcmp(physical, pristine, sizeof(physical)));
    }
    memset(history, 0x77, sizeof(history));
    memcpy(physical, history, sizeof(history));
    memcpy(page, history, sizeof(page));
    state = (refresh_state_t){.previous = history, .known = true};
    layout_activity(page, PORTRAIT, false, BATTERY_BARS, "Reading book details", 60);
    unsigned prior = partial_calls;
    assert(refresh_feedback(&state, page) == ESP_OK && partial_calls == prior+1);
    state.previous = page;
    fail_partial = true;
    assert(refresh_feedback(&state, history) == ESP_FAIL && !state.known);
    fail_partial = false;
    assert(refresh_feedback(&state, history) == ESP_ERR_NOT_SUPPORTED);
    puts("Delayed feedback, cancellation, progress throttling and panel recovery passed");
}

int main(void)
{
    library_layout_t view = {.total = 2, .names = {"Book_A.EPUB", "Book B.epub"}, .chapters = {1}};
    layout_library(page, &view);
    show(DISPLAY_LIBRARY, 10, REFRESH_FULL);
    show(DISPLAY_LIBRARY, 10, REFRESH_SKIP);
    view.focus = library_move(0, 0, 2, LIBRARY_ROWS, 1);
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
    display_options_t options = {.action = DISPLAY_FORCE, .limit = 10, .mode = PARTIAL_REDUCED};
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
    assert(library_move(0, 0, 2, LIBRARY_ROWS, -1) == LIB_RESCAN);
    assert(library_move(1, 0, 2, LIBRARY_ROWS, 1) == LIB_WIFI);
    assert(library_move(LIB_RESCAN, 0, 0, LIBRARY_ROWS, 1) == LIB_WIFI);
    assert(library_move(4, 0, 12, LIBRARY_ROWS, 1) == LIB_NEXT);
    assert(library_move(1, 10, 12, LIBRARY_ROWS, 1) == LIB_PREVIOUS);
    assert(library_move(LIB_PREVIOUS, 10, 12, LIBRARY_ROWS, 1) == LIB_WIFI);
    for (unsigned slots = LIBRARY_GRID; slots <= LIBRARY_ROWS; ++slots) {
        for (unsigned count = 0; count <= 66; ++count) {
            for (unsigned first = 0; first < (count ? count : 1); first += slots) {
                for (unsigned item = 0; item < LIB_END; ++item) {
                    if (!library_available(item, first, count, slots)) continue;
                    unsigned next = library_move(item, first, count, slots, 1);
                    assert(library_move(next, first, count, slots, -1) == item);
                }
            }
        }
    }
    assert(library_move(3, 0, 5, LIBRARY_GRID, 1) == LIB_NEXT);
    assert(library_move(0, 4, 5, LIBRARY_GRID, 1) == LIB_PREVIOUS);
    assert(library_move(LIB_PREVIOUS, 4, 5, LIBRARY_GRID, 1) == LIB_WIFI);
    view = (library_layout_t){.missing=true, .focus=LIB_RESCAN};
    layout_library(page, &view);
    view.missing = false;
    layout_library(history, &view);
    assert(memcmp(page, history, sizeof(page)));
    view = (library_layout_t){.total=12, .first=5, .focus=LIB_PREVIOUS,
        .names={"Book_With_Very_Long_Name_And_Many_Words.epub", "ééééééééééééééééééééééééé.epub",
                "Title.epub", "Title 2.epub", "Title 3.epub"}};
    layout_library(page, &view);
    test_fast();
    test_book();
    test_library_covers();
    test_activity();
    puts("Library navigation and rendering passed");
    puts("Regional refresh, battery, wake, cleanup and recovery passed");
}
