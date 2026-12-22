#include "app_reader.h"
#include "library_manager.h"
#include "typography.h"
#include "esp_heap_caps.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHAPTER_BYTES (512U * 1024)
#define MAX_PAGES 8192
static char *text, *scratch;
static const char *book;
static unsigned chapter, page, last;
static uint32_t *starts;
static reading_style_t style = READING_DEFAULTS;
// Keep the original text anchor through repeated changes of page boundaries.
static uint32_t anchor_offset;
static epub_contents_t *contents;
static unsigned resolved_chapter = UINT32_MAX;
static location_t before_jump;
static bool staged;

esp_err_t app_reader_init(void)
{
    text = heap_caps_malloc(CHAPTER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    scratch = heap_caps_malloc(CHAPTER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    starts = heap_caps_malloc((MAX_PAGES + 1) * sizeof(*starts), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return text && scratch && starts ? ESP_OK : ESP_ERR_NO_MEM;
}

static void paginate(uint32_t anchor)
{
    starts[0] = 0;
    last = page = 0;
    while (text[starts[last]] && starts[last] < anchor && last < MAX_PAGES - 1) {
        size_t next = layout_reading_page(NULL, text, starts[last], NULL, style);
        if (next <= starts[last] || !text[next]) break;
        starts[++last] = next;
        if (next <= anchor) page = last;
    }
    // Backward chapter crossings use UINT32_MAX to request the last page.
    anchor_offset = anchor != UINT32_MAX && anchor < strlen(text) ? anchor : starts[page];
}

void app_reader_reflow(const reading_style_t choices)
{
    if (!memcmp(style, choices, sizeof(style))) return;
    bool rewrap = style[TYPE_FACE] != choices[TYPE_FACE] || style[TYPE_SIZE] != choices[TYPE_SIZE] ||
                  style[TYPE_LEADING] != choices[TYPE_LEADING] || style[TYPE_MARGIN] != choices[TYPE_MARGIN];
    memcpy(style, choices, sizeof(style));
    if (rewrap) paginate(anchor_offset);
}

// Stage into a second buffer so a failed chapter change preserves the current page.
static esp_err_t load(const char *path, unsigned index, int direction, uint32_t anchor)
{
    for (unsigned skipped = 0; skipped < 64; ++skipped) {
        esp_err_t err = epub_read_chapter(path, index, scratch, CHAPTER_BYTES);
        if (err != ESP_OK) return err;
        if (*scratch) {
            char *old = text;
            text = scratch;
            scratch = old;
            book = path;
            chapter = index;
            paginate(anchor);
            return ESP_OK;
        }
        if (direction < 0 && !index) break;
        index += direction;
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t app_reader_open(const char *path, location_t pos, const reading_style_t choices)
{
    reading_style_t previous;
    memcpy(previous, style, sizeof(style));
    memcpy(style, choices, sizeof(style));
    esp_err_t err = load(path, pos.chapter, 1, pos.offset);
    if (err == ESP_ERR_NOT_FOUND && pos.chapter) err = load(path, 0, 1, 0);
    if (err != ESP_OK) memcpy(style, previous, sizeof(style));
    else app_reader_release_contents();
    return err;
}

location_t app_reader_position(void)
{
    return (location_t){chapter, anchor_offset};
}

bool app_reader_has_page(int relative)
{
    if (relative < 0) return page > 0;
    if (!relative || page < last) return true;
    if (last == MAX_PAGES - 1) return false;
    size_t next = layout_reading_page(NULL, text, starts[page], NULL, style);
    if (next <= starts[page] || !text[next]) return false;
    starts[++last] = next;
    return true;
}

esp_err_t app_reader_turn(int direction)
{
    if (app_reader_has_page(direction)) {
        page += direction;
        anchor_offset = starts[page];
        return ESP_OK;
    }
    if (direction < 0 && chapter == 0) return ESP_ERR_NOT_FOUND;
    if (direction > 0 && page == MAX_PAGES - 1) return ESP_ERR_INVALID_SIZE;
    return load(book, chapter + direction, direction, direction < 0 ? UINT32_MAX : 0);
}

void app_reader_render(uint8_t *pixels, int relative)
{
    unsigned target = page + relative;
    char footer[48];
    snprintf(footer, sizeof(footer), "Chapter %u    Page %u", chapter + 1, target + 1);
    layout_reading_page(pixels, text, starts[target], footer, style);
}

// Borrow the current chapter without advancing pagination or marking progress.
const char *app_reader_sample(void)
{
    return text + starts[page];
}

unsigned app_reader_page_number(void)
{
    return page + 1;
}

void app_reader_release_contents(void)
{
    free(contents);
    contents = NULL;
    resolved_chapter = UINT32_MAX;
}

const epub_contents_t *app_reader_contents(void)
{
    if (!contents) {
        contents = heap_caps_malloc(sizeof(*contents), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!contents || library_contents_load(book, contents) != ESP_OK) {
            app_reader_release_contents();
            return NULL;
        }
    }
    // Read headings only on menu entry. Page turns never have to build an index.
    if (resolved_chapter != chapter && !staged) {
        for (unsigned i = 0; i < contents->count; ++i) {
            const epub_section_t *entry = &contents->entries[i];
            if (entry->chapter == chapter && *entry->fragment) {
                if (epub_read_indexed(book, chapter, scratch, CHAPTER_BYTES, contents) != ESP_OK)
                    return contents;
                break;
            }
        }
        resolved_chapter = chapter;
    }
    return contents;
}

int app_reader_section(void)
{
    int best = -1;
    if (!contents) return best;
    for (unsigned i = 0; i < contents->count; ++i) {
        const epub_section_t *entry = &contents->entries[i];
        if (entry->chapter == chapter && entry->offset <= anchor_offset &&
            (best < 0 || entry->offset > contents->entries[best].offset)) best = (int)i;
    }
    return best;
}

static void swap_chapter(location_t destination)
{
    char *old = text;
    text = scratch;
    scratch = old;
    chapter = destination.chapter;
    paginate(destination.offset);
}

esp_err_t app_reader_stage_section(unsigned index)
{
    if (!contents || staged || index >= contents->count) return ESP_ERR_NOT_FOUND;
    const epub_section_t *entry = &contents->entries[index];
    esp_err_t err = epub_read_indexed(book, entry->chapter, scratch, CHAPTER_BYTES, contents);
    if (err != ESP_OK) return err;
    if (entry->offset >= strlen(scratch)) return ESP_ERR_NOT_FOUND;
    before_jump = app_reader_position();
    staged = true;
    swap_chapter((location_t){entry->chapter, entry->offset});
    if (page == MAX_PAGES - 1 &&
        layout_reading_page(NULL, text, starts[page], NULL, style) <= entry->offset) {
        app_reader_finish_section(false);
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

void app_reader_finish_section(bool displayed)
{
    if (!staged) return;
    if (!displayed) swap_chapter(before_jump);
    resolved_chapter = chapter;
    staged = false;
}
