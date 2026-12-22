#include "app_reader.h"
#include "epub_module.h"
#include "layout_module.h"
#include "esp_heap_caps.h"
#include <stdio.h>
#include <string.h>

#define CHAPTER_BYTES (512U * 1024)
#define MAX_PAGES 8192
static char *text, *scratch;
static const char *book;
static unsigned chapter, page, last;
static uint32_t *starts;

esp_err_t app_reader_init(void)
{
    text = heap_caps_malloc(CHAPTER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    scratch = heap_caps_malloc(CHAPTER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    starts = heap_caps_malloc((MAX_PAGES + 1) * sizeof(*starts), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return text && scratch && starts ? ESP_OK : ESP_ERR_NO_MEM;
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
            starts[0] = 0;
            last = page = 0;
            while (text[starts[last]] && starts[last] < anchor && last < MAX_PAGES - 1) {
                size_t next = layout_page(NULL, text, starts[last], NULL);
                if (next <= starts[last] || !text[next]) break;
                starts[++last] = next;
                if (next <= anchor) page = last;
            }
            return ESP_OK;
        }
        if (direction < 0 && !index) break;
        index += direction;
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t app_reader_open(const char *path, location_t pos)
{
    esp_err_t err = load(path, pos.chapter, 1, pos.offset);
    if (err == ESP_ERR_NOT_FOUND && pos.chapter) err = load(path, 0, 1, 0);
    return err;
}

location_t app_reader_position(void)
{
    return (location_t){chapter, starts[page]};
}

bool app_reader_has_page(int relative)
{
    if (relative < 0) return page > 0;
    if (!relative || page < last) return true;
    if (last == MAX_PAGES - 1) return false;
    size_t next = layout_page(NULL, text, starts[page], NULL);
    if (next <= starts[page] || !text[next]) return false;
    starts[++last] = next;
    return true;
}

esp_err_t app_reader_turn(int direction)
{
    if (app_reader_has_page(direction)) {
        page += direction;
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
    layout_page(pixels, text, starts[target], footer);
}

// Borrow the current chapter without advancing pagination or marking progress.
const char *app_reader_sample(void)
{
    return text + starts[page];
}
