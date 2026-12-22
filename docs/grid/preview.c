// Host-only design study. Compile against an enlarged cover_bitmap.h in build/.
#include "layout_module.c"
#include "cache.h"
#include "epd_direct.h"
#include <assert.h>
#include <stdlib.h>

static uint8_t page[LAYOUT_PAGE_BYTES], scratch[LAYOUT_PAGE_BYTES], focused[LAYOUT_PAGE_BYTES];
static cover_bitmap_t art[4];
static bool available[4];
static const char *titles[] = {"Tesla", "ESP32", "Frankenstein", "The Time Machine"};
static const char *authors[] = {"T. C. Martin", "V. O. Oner", "Mary Shelley", "H. G. Wells"};
static const char *progress[] = {"Ch. 12", "New", "New", "Ch. 3"};
static epub_metadata_t meta[2];
_Static_assert(COVER_WIDTH == 180 && COVER_HEIGHT == 270, "Check preview bitmap dimensions");
static const font_t *small = &faces[0][0];

static void frame(uint8_t *p, int x, int y, int w, int h, int thickness)
{
    ink(p, x, y, w, thickness);
    ink(p, x, y+h-thickness, w, thickness);
    ink(p, x, y, thickness, h);
    ink(p, x+w-thickness, y, thickness, h);
}

static void label(const char *text, int cx, int baseline, int width, bool bold)
{
    line_t line = measure_font(text, width, small);
    if (*line.next) {
        line_t dots = measure_font("...", width, small);
        line = measure_font(text, width-dots.width, small);
        if (line.end > line.start && line.end[-1] == ',') {
            --line.end;
            line.width -= measure_font(",", width, small).width;
        }
        line.width += dots.width;
        draw_font(page, dots, cx-line.width/2+line.width-dots.width, baseline, small, bold);
    }
    draw_font(page, line, cx-line.width/2, baseline, small, bold);
}

static void placeholder(int i, int x, int y)
{
    frame(page, x, y, 180, 270, 2);
    frame(page, x+7, y+7, 166, 256, 1);
    for (int j = 0; j < 5; j++) {
        int d = 8+9*j;
        frame(page, x+90-d/2, y+55-d/2, d, d, 2);
    }
    const char *text = titles[i];
    for (int row = 0; row < 3 && *text; row++) {
        line_t line = measure_font(text, 158, small);
        draw_font(page, line, x+90-line.width/2, y+122+row*27, small, true);
        text = line.next;
    }
    ink(page, x+69, y+196, 42, 2);
    line_t author = measure_font(authors[i], 154, small);
    draw_font(page, author, x+90-author.width/2, y+(*author.next ? 222 : 236), small, false);
    if (*author.next) label(author.next, x+90, y+248, 154, false);
    if (i%2) highlight(page, x, y, 180, 270);
}

static void tile(int i, bool mono, int count)
{
    int cx = 148+244*(i%2), x = cx-90, y = 116+356*(i/2);
    if (available[i]) {
        // Use the firmware's grayscale and dither paths at their list origin.
        memset(scratch, 255, sizeof(scratch));
        draw_cover(scratch, &art[i], 0, mono);
        for (int col = 0; col < COVER_WIDTH; ++col)
            memcpy(page+(x+col+1)*480-(y+COVER_HEIGHT)/2,
                   scratch+(43+col+1)*480-COVER_HEIGHT/2, COVER_HEIGHT/2);
        frame(page, x-1, y-1, 182, 272, 1);
    } else placeholder(i, x, y);
    if (count == 4) {
        label(titles[i], cx, y+310, 226, true);
        label(progress[i], cx, y+338, 220, false);
        return;
    }
    const char *text = titles[i];
    for (int j = 0; j < 4 && *text; ++j) {
        line_t line = measure_font(text, 222, small);
        draw_font(page, line, cx-line.width/2, y+320+30*j, small, true);
        text = line.next;
    }
    if (*text) label(text, cx, y+440, 222, true);
    ink(page, cx-28, y+477, 56, 2);
    line_t author = measure_font(authors[i], 224, small);
    draw_font(page, author, cx-author.width/2, y+524, small, false);
    if (*author.next) {
        author = measure_font(author.next, 224, small);
        draw_font(page, author, cx-author.width/2, y+554, small, false);
        if (*author.next) label(author.next, cx, y+584, 224, false);
    }
    label(progress[i], cx, y+641, 220, false);
}

static void read_cover(int i, const char *path)
{
    char *image = NULL;
    size_t bytes = 0;
    esp_err_t err = epub_metadata_read(path, &meta[i], &image, &bytes);
    char *subtitle = strstr(meta[i].title, " / ");
    if (subtitle) *subtitle = 0;
    if (meta[i].title[0]) titles[i] = meta[i].title;
    if (meta[i].author[0]) authors[i] = meta[i].author;
    available[i] = err == ESP_OK && image && cover_render(image, bytes, &art[i]);
    if (!available[i]) fprintf(stderr, "Using fallback artwork for slot %d\n", i+1);
    free(image);
}

static void render(int count, bool mono)
{
    memset(page, 255, sizeof(page));
    heading(page, "Library");
    label(count == 2 ? "2 books" : "4 books", 381, 70, 130, false);
    layout_library_battery(page, 3900);
    ink(page, MARGIN, 91, TEXT_WIDTH, 3);
    for (int i = 0; i < count; ++i) tile(i, mono, count);
    ink(page, MARGIN, 835, TEXT_WIDTH, 2);
    centered(page, "Wi-Fi", 110, 882);
    centered(page, "Settings", 270, 882);
    centered(page, "Rescan", 430, 882);
    ink(page, MARGIN, 908, TEXT_WIDTH, 1);
    label("Up / Down     Press to select", 270, 944, TEXT_WIDTH, false);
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
            render(count, mode);
            for (int i = 0; i <= count+3; ++i) {
                int focus = i % (count+3);
                memcpy(focused, page, sizeof(page));
                if (focus < count)
                    frame(focused, 48+244*(focus%2), 106+356*(focus/2), 200, 290, 5);
                else frame(focused, 36+160*(focus-count), 844, 148, 57, 4);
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
