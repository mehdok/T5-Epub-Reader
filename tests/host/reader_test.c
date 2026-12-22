#include "typography.h"
#include "app_reader.h"
#include "epub_module.h"
#include "layout_module.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned reads;
esp_err_t epub_read_chapter(const char *path, unsigned index, char *out, size_t capacity)
{
    assert(!strcmp(path, "fixture"));
    ++reads;
    *out = 0;
    if (index == 0) {
        for (int i = 0; i < 80; ++i) strcat(out, "A long walk on the beach.\n");
    } else if (index == 2) {
        snprintf(out, capacity, "Final page.");
    } else if (index > 2) return ESP_ERR_NOT_FOUND;
    return ESP_OK;
}

int main(void)
{
    const reading_style_t defaults = READING_DEFAULTS;
    assert(app_reader_init() == ESP_OK);
    assert(app_reader_open("fixture", (location_t){0}, defaults) == ESP_OK);
    assert(app_reader_turn(-1) == ESP_ERR_NOT_FOUND);
    assert(app_reader_has_page(1));
    static uint8_t expected[LAYOUT_PAGE_BYTES], actual[LAYOUT_PAGE_BYTES];
    app_reader_render(expected, 1);
    assert(app_reader_turn(1) == ESP_OK);
    app_reader_render(actual, 0);
    assert(memcmp(expected, actual, sizeof(actual)) == 0 && reads == 1);
    location_t bookmark = app_reader_position();
    assert(bookmark.offset > 0);
    assert(!strncmp(app_reader_sample(), "A long walk", 11));
    layout_typography(actual, &(typography_t){.choice = {3, 2, 1, 1, 1, 2}}, app_reader_sample());
    assert(app_reader_position().offset == bookmark.offset && reads == 1);
    app_reader_render(actual, 0);
    assert(!memcmp(expected, actual, sizeof(actual)));
    while (app_reader_has_page(1)) assert(app_reader_turn(1) == ESP_OK);
    location_t last = app_reader_position();
    assert(app_reader_turn(1) == ESP_OK && app_reader_position().chapter == 2);
    assert(!strcmp(app_reader_sample(), "Final page."));
    assert(app_reader_turn(1) == ESP_ERR_NOT_FOUND);
    assert(app_reader_turn(-1) == ESP_OK && app_reader_position().offset == last.offset);
    assert(app_reader_open("fixture", bookmark, defaults) == ESP_OK);
    assert(app_reader_position().offset == bookmark.offset);
    assert(app_reader_turn(-1) == ESP_OK && app_reader_position().offset == 0);
    // A new style changes page breaks, but the original text anchor survives
    // repeated reflow and a reopen until a page is deliberately turned.
    const reading_style_t large = {1, 2, 1, 2, 2, 3};
    assert(app_reader_turn(1) == ESP_OK);
    app_reader_render(expected, 0);
    unsigned before = reads;
    app_reader_reflow(large);
    assert(app_reader_position().offset == bookmark.offset && reads == before);
    app_reader_render(actual, 0);
    assert(memcmp(expected, actual, sizeof(actual)));
    for (size_t i = 0; i < sizeof(actual); ++i)
        assert(actual[i] == 0 || actual[i] == 15 || actual[i] == 240 || actual[i] == 255);
    app_reader_reflow(defaults);
    app_reader_render(actual, 0);
    assert(!memcmp(expected, actual, sizeof(actual)) && before == reads);
    app_reader_reflow(large);
    app_reader_render(expected, 0);
    assert(app_reader_open("fixture", bookmark, large) == ESP_OK);
    app_reader_render(actual, 0);
    assert(!memcmp(expected, actual, sizeof(actual)));
    assert(app_reader_position().offset == bookmark.offset);
    assert(app_reader_has_page(1));
    app_reader_render(expected, 1);
    assert(app_reader_turn(1) == ESP_OK && app_reader_position().offset > bookmark.offset);
    app_reader_render(actual, 0);
    assert(!memcmp(expected, actual, sizeof(actual)));
    assert(app_reader_turn(-1) == ESP_OK && app_reader_position().offset < bookmark.offset);
    puts("Reader navigation, reflow, restored anchors and styled prefetch passed");
}
