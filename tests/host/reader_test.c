#include "typography.h"
#include "app_reader.h"
#include "library_manager.h"
#include "epub_rich.h"
#include "layout_module.h"
#include "rich_layout.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned reads;
static bool fail_count;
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

bool library_pages_load(const char *path, uint32_t layout, page_index_t *index)
{
    (void)path; (void)layout;
    memset(index, 0, sizeof(*index));
    return false;
}
bool library_pages_save(const char *path, uint32_t layout, const page_index_t *index)
{
    (void)path; (void)layout; (void)index;
    return true;
}

esp_err_t library_contents_load(const char *path, epub_contents_t *toc)
{
    assert(!strcmp(path, "fixture"));
    memset(toc, 0, sizeof(*toc));
    toc->count = 5;
    strcpy(toc->entries[0].label, "The shore");
    toc->entries[1] = (epub_section_t){.fragment = "sub", .offset = UINT32_MAX};
    toc->entries[2] = (epub_section_t){.fragment = "broken", .offset = UINT32_MAX};
    toc->entries[3].chapter = 1;
    toc->entries[4].chapter = 2;
    return ESP_OK;
}

esp_err_t epub_read_indexed(const char *path, unsigned index, char *out, size_t capacity,
                            epub_contents_t *toc)
{
    if (toc && !index) toc->entries[1].offset = 43 * strlen("A long walk on the beach.\n");
    return epub_read_chapter(path, index, out, capacity);
}

void epub_document_clear(rich_document_t *doc) { *doc = (rich_document_t){0}; }
esp_err_t epub_read_document(const char *path, unsigned index, char *out, size_t capacity,
                             epub_contents_t *toc, rich_document_t *doc)
{
    (void)doc;
    if (fail_count) return ESP_FAIL;
    return epub_read_indexed(path,index,out,capacity,toc);
}
uint8_t *library_figure(const char *book, rich_resource_t *item, bool paint)
{
    (void)book; (void)item; (void)paint;
    return NULL;
}
esp_err_t epub_resource_chapter(const char *book, const char *path, unsigned *index)
{
    (void)book; (void)path; (void)index;
    return ESP_ERR_NOT_FOUND;
}

static void expect_header(const char *progress, const char *title)
{
    static uint8_t expected[LAYOUT_PAGE_BYTES], actual[LAYOUT_PAGE_BYTES];
    const reading_style_t defaults = READING_DEFAULTS;
    app_reader_render(actual, 0);
    book_header_t h = {progress, title, BATTERY_BARS};
    layout_document_page(expected, app_reader_sample(), 0, &h, defaults, NULL, NULL, PORTRAIT);
    assert(!memcmp(expected, actual, sizeof(actual)));
}

static void test_header(void)
{
    const reading_style_t defaults = READING_DEFAULTS;
    assert(app_reader_open("fixture", (location_t){0}, defaults, PORTRAIT) == ESP_OK);
    expect_header("Chapter 1    Page 1", "");
    header_preferences_t h = {.progress = PROGRESS_PAGES};
    app_reader_set_header(h);
    expect_header("Counting pages", "");
    h.progress = PROGRESS_PERCENT;
    app_reader_set_header(h);
    expect_header("Calculating %", "");
    fail_count = true;
    assert(app_reader_count_step() && !app_reader_counting());
    expect_header("% unavailable", "");
    fail_count = false;
    h.title = 1;
    app_reader_set_header(h);
    expect_header("Calculating %", "The shore");
    unsigned updates = 0, current, total;
    for (unsigned i = 0; i < 50 && app_reader_counting(); ++i)
        updates += app_reader_count_step();
    assert(updates == 1 && app_reader_progress(0, &current, &total) && current == 1);
    char label[32];
    snprintf(label, sizeof(label), "%u%%", 100/total);
    expect_header(label, "The shore");
    h.progress = PROGRESS_PAGES;
    app_reader_set_header(h);
    snprintf(label, sizeof(label), "1/%u", total);
    expect_header(label, "The shore");
    h.progress = PROGRESS_HIDDEN;
    app_reader_set_header(h);
    expect_header("", "The shore");
    h.title = 0;
    app_reader_set_header(h);
    expect_header("", "");
    assert(!app_reader_position().offset && !app_reader_position().chapter);
    app_reader_close();
    puts("Header modes, count completion, retry and contents title fallback passed");
}

int main(void)
{
    const reading_style_t defaults = READING_DEFAULTS;
    assert(app_reader_init() == ESP_OK);
    assert(app_reader_open("fixture", (location_t){0}, defaults, PORTRAIT) == ESP_OK);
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
    assert(app_reader_open("fixture", bookmark, defaults, PORTRAIT) == ESP_OK);
    assert(app_reader_position().offset == bookmark.offset);
    assert(app_reader_turn(-1) == ESP_OK && app_reader_position().offset == 0);
    // A new style changes page breaks, but the original text anchor survives
    // repeated reflow and a reopen until a page is deliberately turned.
    const reading_style_t large = {1, 2, 1, 2, 2, 3};
    assert(app_reader_turn(1) == ESP_OK);
    app_reader_render(expected, 0);
    unsigned before = reads;
    app_reader_reflow(defaults, LANDSCAPE_RIGHT);
    app_reader_render(actual, 0);
    assert(memcmp(expected, actual, sizeof(actual)));
    assert(app_reader_position().offset == bookmark.offset);
    app_reader_reflow(defaults, PORTRAIT);
    app_reader_render(actual, 0);
    assert(!memcmp(expected, actual, sizeof(actual)) && before == reads);
    app_reader_reflow(large, PORTRAIT);
    assert(app_reader_position().offset == bookmark.offset && reads == before);
    app_reader_render(actual, 0);
    assert(memcmp(expected, actual, sizeof(actual)));
    for (size_t i = 0; i < sizeof(actual); ++i)
        assert(actual[i] == 0 || actual[i] == 15 || actual[i] == 240 || actual[i] == 255);
    app_reader_reflow(defaults, PORTRAIT);
    app_reader_render(actual, 0);
    assert(!memcmp(expected, actual, sizeof(actual)) && before == reads);
    app_reader_reflow(large, PORTRAIT);
    app_reader_render(expected, 0);
    assert(app_reader_open("fixture", bookmark, large, PORTRAIT) == ESP_OK);
    app_reader_render(actual, 0);
    assert(!memcmp(expected, actual, sizeof(actual)));
    assert(app_reader_position().offset == bookmark.offset);
    assert(app_reader_has_page(1));
    app_reader_render(expected, 1);
    assert(app_reader_turn(1) == ESP_OK && app_reader_position().offset > bookmark.offset);
    app_reader_render(actual, 0);
    assert(!memcmp(expected, actual, sizeof(actual)));
    assert(app_reader_turn(-1) == ESP_OK && app_reader_position().offset < bookmark.offset);
    assert(app_reader_open("fixture", bookmark, defaults, PORTRAIT) == ESP_OK);
    app_reader_render(expected, 0);
    unsigned original = app_reader_page_number();
    assert(app_reader_contents()->count == 5 && app_reader_section() == 0);
    before = reads;
    assert(app_reader_contents()->count == 5 && reads == before);
    assert(app_reader_stage_section(2) == ESP_ERR_NOT_FOUND);
    assert(app_reader_stage_section(3) == ESP_ERR_NOT_FOUND);
    assert(app_reader_stage_section(5) == ESP_ERR_NOT_FOUND);
    assert(app_reader_position().offset == bookmark.offset);
    assert(app_reader_stage_section(4) == ESP_OK && app_reader_position().chapter == 2);
    app_reader_finish_section(false);
    assert(app_reader_position().chapter == 0 && app_reader_position().offset == bookmark.offset);
    assert(app_reader_page_number() == original);
    app_reader_render(actual, 0);
    assert(!memcmp(expected, actual, sizeof(actual)));
    assert(app_reader_stage_section(1) == ESP_OK);
    app_reader_finish_section(true);
    assert(app_reader_section() == 1 && app_reader_page_number() > original);
    location_t jump = app_reader_position();
    assert(jump.offset == 43 * strlen("A long walk on the beach.\n"));
    app_reader_reflow(large, PORTRAIT);
    assert(app_reader_position().offset == jump.offset);
    assert(app_reader_stage_section(4) == ESP_OK);
    app_reader_finish_section(true);
    assert(app_reader_section() == 4 && !strcmp(app_reader_sample(), "Final page."));
    assert(app_reader_open("fixture", jump, large, PORTRAIT) == ESP_OK);
    assert(app_reader_contents() && app_reader_section() == 1);
    app_reader_release_contents();
    test_header();
    puts("Section staging, exact heading jumps and display rollback passed");
    puts("Reader navigation, reflow, restored anchors and styled prefetch passed");
}
