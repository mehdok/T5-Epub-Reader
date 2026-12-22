// Render actual firmware frames with host-side book and battery fixtures.
#include "layout_module.h"
#include "library_layout.h"
#include "cache.h"
#include "epd_direct.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t focused[LAYOUT_PAGE_BYTES];
static cover_bitmap_t art[2];
static epub_metadata_t meta[2];
static library_layout_t view = {
    .grid = true, .fast = true,
    .titles = {"Tesla", "ESP32", "Frankenstein", "The Time Machine"},
    .authors = {"T. C. Martin", "V. O. Oner", "Mary Shelley", "H. G. Wells"},
    .chapters = {12, 0, 0, 3},
};

static void read_cover(int i, const char *path)
{
    char *image = NULL;
    size_t bytes = 0;
    esp_err_t err = epub_metadata_read(path, &meta[i], &image, &bytes);
    if (meta[i].title[0]) view.titles[i] = meta[i].title;
    if (meta[i].author[0]) view.authors[i] = meta[i].author;
    if (err == ESP_OK && image && cover_render(image, bytes, &art[i])) view.covers[i] = &art[i];
    else fprintf(stderr, "Using fallback artwork for slot %d\n", i+1);
    free(image);
}

static void emit(void)
{
    for (int y = 0; y < 960; ++y)
        for (int x = 0; x < 540; ++x) {
            int n = x*960+959-y;
            putchar(17*((focused[n/2] >> (4*(n%2))) & 15));
        }
}

int main(int argc, char **argv)
{
    for (int i = 0; i < 2 && i+1 < argc; ++i) read_cover(i, argv[i+1]);
    static uint8_t previous[LAYOUT_PAGE_BYTES], drive[DIRECT_BYTES];
    uint64_t rows[EPD_HEIGHT];
    memset(rows, 255, sizeof(rows));
    for (int count = 2; count <= 4; count += 2) {
        for (int mode = 0; mode < 2; ++mode) {
            view.total = count;
            view.monochrome_covers = mode;
            for (int i = 0; i <= count+3; ++i) {
                int focus = i % (count+3);
                view.focus = focus < count ? focus : LIB_WIFI + focus-count;
                layout_library(focused, &view);
                layout_library_battery(focused, 3900);
                if (i) {
                    assert(epd_direct_pack(drive, previous, focused, rows));
                    assert(epd_direct_pack(drive, focused, previous, rows));
                    for (int k = 0; k < count; ++k)
                        for (int col = 58+244*(k%2); col < 238+244*(k%2); ++col) {
                            int end = (col+1)*480-(116+356*(k/2))/2;
                            assert(!memcmp(previous+end-135, focused+end-135, 135));
                        }
                }
                memcpy(previous, focused, sizeof(previous));
                if (i < count+3) emit();
            }
        }
    }
    return ferror(stdout) ? 1 : 0;
}
