#include "typography.h"
#include "app_reader.h"
#include "library_manager.h"
#include "epub_rich.h"
#include "layout_module.h"
#include "rich_layout.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned reads, toc_loads;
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

bool library_chapter_load(const char *path, unsigned index, char *out, size_t size, rich_document_t *doc)
{
    (void)path; (void)index; (void)out; (void)size; (void)doc;
    return false;
}

bool library_chapter_save(const char *path, unsigned index, const char *out, const rich_document_t *doc)
{
    (void)path; (void)index; (void)out; (void)doc;
    return false;
}

esp_err_t library_contents_load(const char *path, epub_contents_t *toc)
{
    assert(!strcmp(path, "fixture"));
    ++toc_loads;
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

static void expect_header(const char *progress)
{
    static uint8_t expected[LAYOUT_PAGE_BYTES], actual[LAYOUT_PAGE_BYTES];
    const reading_style_t defaults = READING_DEFAULTS;
    app_reader_render(actual, 0);
    book_header_t h = {.progress = progress};
    layout_document_page(expected, app_reader_sample(), 0, progress ? &h : NULL, defaults, NULL, NULL, PORTRAIT);
    assert(!memcmp(expected, actual, sizeof(actual)));
}

static void test_header(void)
{
    const reading_style_t defaults = READING_DEFAULTS;
    assert(app_reader_open("fixture", (location_t){0}, defaults, PORTRAIT) == ESP_OK);
    unsigned before = reads;
    expect_header("Chapter 1    Page 1");
    app_reader_set_header(false);
    expect_header(NULL);
    app_reader_set_header(true);
    expect_header("Chapter 1    Page 1");
    assert(reads == before);
    assert(!app_reader_position().offset && !app_reader_position().chapter);
    app_reader_close();
    puts("Header toggle without chapter reads or reflow passed");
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
    // The reading menu asks only for the current section. Opening Contents
    // is the first operation that can read the index and resolve fragments.
    before = reads;
    assert(app_reader_section() == -1 && !toc_loads && reads == before);
    assert(app_reader_contents()->count == 5 && app_reader_section() == 0);
    assert(toc_loads == 1 && reads == before + 1);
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
