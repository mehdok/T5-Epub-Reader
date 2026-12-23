#include "document_format.h"
#include "layout_module.h"
#include "rich_layout.h"
#include "library_layout.h"
#include "reading_layout.h"
#include "settings_layout.h"
#include <stdio.h>
#include <strings.h>

#include <stdbool.h>
#include <string.h>

enum {
    MARGIN = 34,
    TEXT_WIDTH = LAYOUT_NATIVE_HEIGHT - 2 * MARGIN,
    HEADER_RULE = 49,
    HEADER_BASELINE = 35,
    BATTERY_TOP = 14,
    BODY_TOP = 70,
    BODY_BOTTOM_MARGIN = 16,
    FIRST_BASELINE = BODY_TOP + 30,
    PARAGRAPH_GAP = 9,
    FALLBACK_GLYPH_INDEX = '?' - ' ',
};

typedef struct {
    uint16_t codepoint;
    uint16_t bitmap_offset;
    uint8_t advance;
    int8_t left;
    int8_t top;
    uint8_t width;
    uint8_t height;
} glyph_t;

typedef struct {
    uint16_t base;
    uint16_t mark;
    uint16_t codepoint;
} composition_t;

#include "layout_font_data.h"
#include "typography.h"
#include "type_data.h"

typedef struct {
    const glyph_t *glyphs;
    const uint8_t *bitmap;
    size_t count;
} font_t;

#define FONT(g, b) {g, b, sizeof(g) / sizeof((g)[0])}
#define FACE(i, size) FONT(glyphs_##i##_##size, pixels_##i##_##size)
#define SIZES(i) {FACE(i, 23), FACE(i, 27), FACE(i, 31)}
static const font_t faces[][3] = {
    {FACE(0, 23), FONT(font_glyphs, font_bitmap), FACE(0, 31)},
    SIZES(1), SIZES(2), SIZES(3), SIZES(4), SIZES(5)
};
static const font_t *const ui_font = &faces[0][1];

typedef struct {
    const char *start;
    const char *end;
    const char *next;
    int width;
    int paragraph_gap;
} line_t;

static uint32_t decode(const char **cursor)
{
    const unsigned char *p = (const unsigned char *)*cursor;
    unsigned first = *p;
    if (first < 0x80) {
        *cursor += first != 0;
        return first;
    }

    unsigned length;
    uint32_t codepoint;
    uint32_t minimum;
    if (first >= 0xc2 && first <= 0xdf) {
        length = 2;
        codepoint = first & 0x1f;
        minimum = 0x80;
    } else if (first >= 0xe0 && first <= 0xef) {
        length = 3;
        codepoint = first & 0x0f;
        minimum = 0x800;
    } else if (first >= 0xf0 && first <= 0xf4) {
        length = 4;
        codepoint = first & 7;
        minimum = 0x10000;
    } else {
        (*cursor)++;
        return 0xfffd;
    }

    for (unsigned i = 1; i < length; ++i) {
        if ((p[i] & 0xc0) != 0x80) {
            (*cursor)++;
            return 0xfffd;
        }
        codepoint = (codepoint << 6) | (p[i] & 0x3f);
    }

    if (codepoint < minimum || codepoint > 0x10ffff ||
        (codepoint >= 0xd800 && codepoint <= 0xdfff)) {
        (*cursor)++;
        return 0xfffd;
    }
    *cursor += length;
    return codepoint;
}

static uint32_t compose(uint32_t base, uint32_t mark)
{
    size_t first = 0;
    size_t last = sizeof(font_compositions) / sizeof(font_compositions[0]);
    while (first < last) {
        size_t mid = first + (last - first) / 2;
        const composition_t *entry = &font_compositions[mid];
        if (base < entry->base || (base == entry->base && mark < entry->mark)) {
            last = mid;
        } else if (base == entry->base && mark == entry->mark) {
            return entry->codepoint;
        } else {
            first = mid + 1;
        }
    }
    return base;
}

static bool is_combining(uint32_t codepoint)
{
    return (codepoint >= 0x0300 && codepoint <= 0x036f) ||
           (codepoint >= 0x1ab0 && codepoint <= 0x1aff) ||
           (codepoint >= 0x1dc0 && codepoint <= 0x1dff) ||
           (codepoint >= 0x20d0 && codepoint <= 0x20ff) ||
           (codepoint >= 0xfe20 && codepoint <= 0xfe2f);
}

static const glyph_t *next_glyph(const char **cursor, const font_t *font)
{
    uint32_t codepoint = decode(cursor);
    const char *lookahead = *cursor;
    uint32_t mark = decode(&lookahead);
    while (is_combining(mark)) {
        *cursor = lookahead;
        codepoint = compose(codepoint, mark);
        mark = decode(&lookahead);
    }

    switch (codepoint) {
    case 0x00ad: return NULL;
    case 0x017f: codepoint = 's'; break;
    case 0x2010:
    case 0x2011: codepoint = '-'; break;
    case 0x202f: codepoint = 0x00a0; break;
    case 0x2032: codepoint = '\''; break;
    case 0x2033: codepoint = '"'; break;
    default: break;
    }
    if (codepoint >= ' ' && codepoint <= '~') {
        return &font->glyphs[codepoint - ' '];
    }

    size_t first = '~' - ' ' + 1;
    size_t last = font->count;
    while (first < last) {
        size_t mid = first + (last - first) / 2;
        if (codepoint == font->glyphs[mid].codepoint) {
            return &font->glyphs[mid];
        }
        if (codepoint < font->glyphs[mid].codepoint) {
            last = mid;
        } else {
            first = mid + 1;
        }
    }
    return &font->glyphs[FALLBACK_GLYPH_INDEX];
}

static bool is_horizontal_space(char byte)
{
    return byte == ' ' || byte == '\t' || byte == '\v' || byte == '\f';
}

static const char *skip_horizontal_space(const char *text)
{
    while (is_horizontal_space(*text)) {
        ++text;
    }
    return text;
}

static line_t measure_font(const char *text, int width, const font_t *font)
{
    const char *start = skip_horizontal_space(text);
    const char *cursor = start;
    line_t visible = {.start = start, .end = start, .next = start};
    line_t wrap = visible;
    int advance = 0;

    while (*cursor != '\0' && *cursor != '\n' && *cursor != '\r') {
        if (is_horizontal_space(*cursor)) {
            cursor = skip_horizontal_space(cursor);
            wrap = visible;
            wrap.next = cursor;
            advance += font->glyphs[0].advance;
            continue;
        }

        const char *next = cursor;
        const glyph_t *glyph = next_glyph(&next, font);
        if (glyph != NULL) {
            advance += glyph->advance;
            if (advance > width && cursor != start) {
                if (wrap.next != start) {
                    return wrap;
                }
                visible.next = cursor;
                return visible;
            }
        }

        cursor = next;
        visible.end = cursor;
        visible.width = advance;
    }

    visible.next = cursor;
    if (*cursor != '\0') {
        visible.next += (*cursor == '\r' && cursor[1] == '\n') ? 2 : 1;
        visible.paragraph_gap = PARAGRAPH_GAP;
    }
    return visible;
}

// Each render owns its transform. The display task may paint a battery while
// the coordinator renders a neighboring page into a different slot.
typedef struct {
    uint8_t *pixels;
    int width, height;
    reading_orientation_t orientation;
    bool binary;
} canvas_t;

static canvas_t canvas(uint8_t *pixels, reading_orientation_t orientation)
{
    if (orientation == PORTRAIT)
        return (canvas_t){pixels, LAYOUT_NATIVE_HEIGHT, LAYOUT_NATIVE_WIDTH, orientation, false};
    return (canvas_t){pixels, LAYOUT_NATIVE_WIDTH, LAYOUT_NATIVE_HEIGHT, orientation, false};
}

static void paint_pixel(canvas_t c, int x, int y, uint8_t shade, bool replace)
{
    if (x < 0 || x >= c.width || y < 0 || y >= c.height) return;
    if (c.orientation == PORTRAIT) {
        int row = x;
        x = LAYOUT_NATIVE_WIDTH - 1 - y;
        y = row;
    } else if (c.orientation == LANDSCAPE_LEFT) {
        x = c.width - 1 - x;
        y = c.height - 1 - y;
    }
    uint8_t *byte = &c.pixels[y * (LAYOUT_NATIVE_WIDTH / 2) + x / 2];
    unsigned shift = (x & 1) * 4;
    if (replace || shade < ((*byte >> shift) & 0x0f))
        *byte = (*byte & ~(0x0fu << shift)) | (shade << shift);
}

static void canvas_gray(canvas_t c, int x, int y, uint8_t shade)
{
    paint_pixel(c, x, y, c.binary ? (shade < 8 ? 0 : 15) : shade, false);
}

static void set_gray(uint8_t *pixels, int x, int y, uint8_t shade)
{
    canvas_gray(canvas(pixels, PORTRAIT), x, y, shade);
}

static void draw_glyph(canvas_t c, const glyph_t *glyph, int x, int baseline, int scale, const font_t *font)
{
    const uint8_t *bitmap = &font->bitmap[glyph->bitmap_offset];
    unsigned index = 0;
    for (int row = 0; row < glyph->height; ++row) {
        for (int column = 0; column < glyph->width; ++column, ++index) {
            uint8_t coverage = bitmap[index / 2] >> ((index & 1) ? 0 : 4) & 0x0f;
            if (coverage != 0) {
                for (int dx = 0; dx < scale; ++dx)
                    for (int dy = 0; dy < scale; ++dy)
                        canvas_gray(c, x + scale * (glyph->left + column) + dx,
                                 baseline + scale * (glyph->top + row) + dy, 15 - coverage);
            }
        }
    }
}

static void canvas_draw_font(canvas_t c, line_t line, int x, int baseline, const font_t *font, bool heavy)
{
    const char *cursor = line.start;
    while (cursor < line.end) {
        if (is_horizontal_space(*cursor)) {
            cursor = skip_horizontal_space(cursor);
            x += font->glyphs[0].advance;
            continue;
        }

        const glyph_t *glyph = next_glyph(&cursor, font);
        if (glyph != NULL) {
            draw_glyph(c, glyph, x, baseline, 1, font);
            if (heavy) draw_glyph(c, glyph, x + 1, baseline, 1, font);
            x += glyph->advance;
        }
    }
}

static void draw_font(uint8_t *pixels, line_t line, int x, int baseline, const font_t *font, bool heavy)
{
    canvas_draw_font(canvas(pixels, PORTRAIT), line, x, baseline, font, heavy);
}

static line_t measure_line(const char *text, int width)
{
    return measure_font(text, width, ui_font);
}

static void canvas_draw_line(canvas_t c, line_t line, int x, int baseline)
{
    canvas_draw_font(c, line, x, baseline, ui_font, false);
}

static void draw_line(uint8_t *pixels, line_t line, int x, int baseline)
{
    canvas_draw_line(canvas(pixels, PORTRAIT), line, x, baseline);
}

typedef struct {
    const font_t *font;
    int size, step, margin;
    bool heavy;
} body_t;

static body_t body_style(const reading_style_t c)
{
    int size = 23 + 4 * c[TYPE_SIZE];
    return (body_t){
        .font = &faces[c[TYPE_FACE]][c[TYPE_SIZE]], .size = size,
        .step = size + 5 + 4 * c[TYPE_LEADING], .margin = 18 + 16 * c[TYPE_MARGIN],
        .heavy = c[TYPE_WEIGHT],
    };
}

static const char *body_text(canvas_t c, const char *cursor, body_t body, int y, int bottom)
{
    int width = c.width - 2 * body.margin;
    while (*cursor && y <= bottom) {
        line_t line = measure_font(cursor, width, body.font);
        if (c.pixels) canvas_draw_font(c, line, body.margin, y, body.font, body.heavy);
        cursor = line.next;
        y += body.step + line.paragraph_gap;
    }
    return skip_horizontal_space(cursor);
}

static void apply_ink(uint8_t *pixels, unsigned ink_choice)
{
    if (!ink_choice) return;
    if (ink_choice == 2) {
        layout_monochrome(pixels);
        return;
    }
    unsigned cutoff = 4 + 2 * ink_choice;
    for (size_t i = 0; i < LAYOUT_PAGE_BYTES; ++i) {
        unsigned pair = pixels[i];
        pixels[i] = ((pair & 15) >= cutoff ? 15 : 0) | ((pair >> 4) >= cutoff ? 240 : 0);
    }
}

size_t layout_page(uint8_t *pixels, const char *text, size_t offset, const char *header)
{
    static const reading_style_t defaults = READING_DEFAULTS;
    return layout_reading_page(pixels, text, offset, header, defaults);
}

static const font_t *const small = &faces[0][0];
enum { VALUE_WIDTH = 92 };

static void page_header(canvas_t c, const book_header_t *h)
{
    if (!c.pixels || !h) return;
    bool title = h->title && *h->title;
    bool progress = h->progress && *h->progress;
    if (!title && !progress && h->battery == BATTERY_HIDDEN) return;
    for (int x = MARGIN; x < c.width - MARGIN; ++x)
        canvas_gray(c, x, HEADER_RULE, 8);

    int right = c.width - MARGIN;
    if (h->battery != BATTERY_HIDDEN)
        right -= (h->battery == BATTERY_BARS ? 44 : VALUE_WIDTH) + 10;
    if (progress) {
        const font_t *font = title ? small : ui_font;
        line_t line = measure_font(h->progress, right - MARGIN, font);
        int x = (c.width - line.width) / 2;
        if (title || x + line.width > right) x = right - line.width;
        canvas_draw_font(c, line, x, HEADER_BASELINE, font, false);
        right = x - 16;
    }
    if (title && right > MARGIN + 36) {
        int width = right - MARGIN;
        line_t line = measure_font(h->title, width, small);
        if (*line.next) {
            line_t dots = measure_font("...", width, small);
            line = measure_font(h->title, width - dots.width, small);
            canvas_draw_font(c, dots, MARGIN + line.width, HEADER_BASELINE, small, false);
        }
        canvas_draw_font(c, line, MARGIN, HEADER_BASELINE, small, false);
    }
}

static size_t plain_page(canvas_t c, const char *text, size_t offset,
                         const book_header_t *header, const reading_style_t style)
{
    if (c.pixels) memset(c.pixels, 0xff, LAYOUT_PAGE_BYTES);
    const char *cursor = body_text(c, text + offset, body_style(style), FIRST_BASELINE, c.height - BODY_BOTTOM_MARGIN - 15);

    page_header(c,header);
    if (c.pixels) apply_ink(c.pixels, style[TYPE_INK]);
    return (size_t)(cursor - text);
}

size_t layout_reading_page(uint8_t *pixels, const char *text, size_t offset,
                           const char *header, const reading_style_t style)
{
    return plain_page(canvas(pixels, PORTRAIT), text, offset, header ? &(book_header_t){.progress = header} : NULL, style);
}

static void battery_at(canvas_t c, int mv, int top)
{
    // Approximate bands for a single 4.2 V LiPo under light load.
    int bars = (mv >= 3550) + (mv >= 3700) + (mv >= 3820) + (mv >= 4150);
    for (int x = 0; x < 44; ++x) {
        for (int y = 0; y < 22; ++y) {
            bool outline = x < 40 && (x < 2 || x >= 38 || y < 2 || y >= 20);
            bool terminal = x >= 40 && y >= 6 && y < 16;
            bool fill = y >= 5 && y < 17 && x >= 5 && x < 5 + bars * 8 && (x - 5) % 8 < 6;
            bool black = mv >= 2000 && mv <= 4350 && (outline || terminal || fill);
            paint_pixel(c, c.width - MARGIN - 44 + x, top + y, black ? 0 : 15, true);
        }
    }
}

void layout_book_battery(uint8_t *pixels, int mv, reading_orientation_t orientation)
{
    canvas_t c = canvas(pixels, orientation);
    battery_at(c, mv, BATTERY_TOP);
}

// Approximate single-cell resting voltage. Charging and load affect the result.
static int battery_percent(int mv)
{
    static const int levels[] = {3300, 3550, 3650, 3710, 3750, 3800, 3850, 3910, 3980, 4070, 4200};
    if (mv <= levels[0]) return 0;
    for (int i = 1; i <= 10; ++i)
        if (mv < levels[i])
            return (i-1)*10 + (mv-levels[i-1])*10/(levels[i]-levels[i-1]);
    return 100;
}

void layout_battery_value(uint8_t *pixels, int mv, reading_orientation_t orientation, unsigned mode)
{
    if (mode == BATTERY_HIDDEN) return;
    if (mode == BATTERY_BARS) {
        layout_book_battery(pixels, mv, orientation);
        return;
    }
    canvas_t c = canvas(pixels, orientation);
    int right = c.width - MARGIN;
    // The overlay also runs after presentation to restore the white cache slot.
    for (int y = 0; y < HEADER_RULE; ++y)
        for (int x = right - VALUE_WIDTH; x < right + 3; ++x)
            paint_pixel(c, x, y, 15, true);
    if (mv < 2000 || mv > 4350) return;
    char value[16];
    if (mode == BATTERY_PERCENT) snprintf(value, sizeof(value), "%d%%", battery_percent(mv));
    else snprintf(value, sizeof(value), "%d.%02d V", (mv+5)/1000, (mv+5)/10%100);
    line_t line = measure_font(value, VALUE_WIDTH, small);
    c.binary = true;
    canvas_draw_font(c, line, right-line.width, HEADER_BASELINE, small, false);
}

void layout_battery(uint8_t *pixels, int mv) { layout_book_battery(pixels, mv, PORTRAIT); }
void layout_library_battery(uint8_t *pixels, int mv) { battery_at(canvas(pixels, PORTRAIT), mv, 48); }

static void canvas_ink(canvas_t p, int x, int y, int w, int h)
{
    for (int i = x; i < x + w; ++i)
        for (int j = y; j < y + h; ++j) canvas_gray(p, i, j, 0);
}

static void ink(uint8_t *p, int x, int y, int w, int h)
{
    canvas_ink(canvas(p, PORTRAIT), x, y, w, h);
}

// Invert both nibbles together to preserve the glyphs' antialiasing.
static void highlight(uint8_t *p, int x, int y, int w, int h)
{
    for (int i = x; i < x + w; ++i) {
        uint8_t *col = p + (i * LAYOUT_NATIVE_WIDTH + LAYOUT_NATIVE_WIDTH - y - h) / 2;
        for (int j = 0; j < h / 2; ++j) col[j] ^= 0xff;
    }
}

static void centered(uint8_t *p, const char *s, int center, int baseline)
{
    line_t line = measure_line(s, TEXT_WIDTH);
    draw_line(p, line, center - line.width / 2, baseline);
}

static void canvas_clipped(canvas_t p, const char *text, int x, int baseline, int width)
{
    line_t line = measure_line(text, width);
    if (*line.next) {
        line_t dots = measure_line("...", width);
        line.end = line.start;
        line.width = 0;
        while (*line.end) {
            const char *next = line.end;
            const glyph_t *glyph = next_glyph(&next, ui_font);
            int advance = glyph ? glyph->advance : 0;
            if (line.width + advance + dots.width > width) break;
            line.end = next;
            line.width += advance;
        }
        canvas_draw_line(p, dots, x + line.width, baseline);
    }
    canvas_draw_line(p, line, x, baseline);
}

static void clipped(uint8_t *p, const char *text, int x, int baseline, int width)
{
    canvas_clipped(canvas(p, PORTRAIT), text, x, baseline, width);
}

static void book_name(char title[280], const char *name)
{
    snprintf(title, 280, "%s", name);
    char *ext = strrchr(title, '.');
    if (ext && ext != title && document_name(title)) *ext = 0;
    for (char *c = title; *c; ++c) if (*c == '_') *c = ' ';
}

static void heading(uint8_t *p, const char *title)
{
    int x = MARGIN;
    for (const char *s = title; *s; ) {
        const glyph_t *g = next_glyph(&s, ui_font);
        draw_glyph(canvas(p, PORTRAIT), g, x, 74, 2, ui_font);
        x += 2 * g->advance;
    }
}

enum { LIST_WIDTH = 56, LIST_HEIGHT = 84 };

static int cover_pixel(const cover_bitmap_t *cover, int x, int y)
{
    unsigned pair = cover->pixels[(y*COVER_WIDTH+x)/2];
    return (x & 1) ? pair & 15 : pair >> 4;
}

// Average the larger cached cover before dithering at list resolution.
static int list_pixel(const cover_bitmap_t *cover, int x, int y)
{
    int sum = 0, count = 0;
    for (int j = y*COVER_HEIGHT/LIST_HEIGHT; j < (y+1)*COVER_HEIGHT/LIST_HEIGHT; ++j)
        for (int i = x*COVER_WIDTH/LIST_WIDTH; i < (x+1)*COVER_WIDTH/LIST_WIDTH; ++i) {
            sum += cover_pixel(cover, i, j);
            ++count;
        }
    return (sum + count/2)/count;
}

static void draw_cover(uint8_t *page, const cover_bitmap_t *cover, int left, int top, bool grid, bool mono)
{
    int width = grid ? COVER_WIDTH : LIST_WIDTH, height = grid ? COVER_HEIGHT : LIST_HEIGHT;
    int16_t errors[2][COVER_WIDTH+2] = {0};
    for (int y = 0; y < height; ++y) {
        int16_t *row = errors[y%2]+1, *next = errors[1-y%2]+1;
        if (mono) memset(next, 0, COVER_WIDTH*sizeof(*next));
        int step = y%2 ? -1 : 1;
        for (int x = step > 0 ? 0 : width-1; x >= 0 && x < width; x += step) {
            int shade = grid ? cover_pixel(cover, x, y) : list_pixel(cover, x, y);
            if (mono) {
                int value = shade*17 + row[x]/16;
                shade = value >= 128 ? 15 : 0;
                int error = value - shade*17;
                row[x+step] += 7*error;
                next[x-step] += 3*error;
                next[x] += 5*error;
                next[x+step] += error;
            }
            set_gray(page, left+x, top+y, shade);
        }
    }
}



static void canvas_frame(canvas_t p, int x, int y, int w, int h, int thickness)
{
    canvas_ink(p, x, y, w, thickness);
    canvas_ink(p, x, y+h-thickness, w, thickness);
    canvas_ink(p, x, y, thickness, h);
    canvas_ink(p, x+w-thickness, y, thickness, h);
}

static void frame(uint8_t *p, int x, int y, int w, int h, int thickness)
{
    canvas_frame(canvas(p, PORTRAIT), x, y, w, h, thickness);
}

static void grid_label(uint8_t *page, const char *text, int cx, int baseline, int width, bool bold)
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

static void placeholder(uint8_t *page, int i, int x, int y, const char *title, const char *author_name)
{
    frame(page, x, y, 180, 270, 2);
    frame(page, x+7, y+7, 166, 256, 1);
    for (int j = 0; j < 5; j++) {
        int d = 8+9*j;
        frame(page, x+90-d/2, y+55-d/2, d, d, 2);
    }
    const char *text = title;
    for (int row = 0; row < 3 && *text; row++) {
        line_t line = measure_font(text, 158, small);
        draw_font(page, line, x+90-line.width/2, y+122+row*27, small, true);
        text = line.next;
    }
    ink(page, x+69, y+196, 42, 2);
    line_t author = measure_font(author_name, 154, small);
    draw_font(page, author, x+90-author.width/2, y+(*author.next ? 222 : 236), small, false);
    if (*author.next) grid_label(page, author.next, x+90, y+248, 154, false);
    if (i%2) highlight(page, x, y, 180, 270);
}

static void grid_tile(uint8_t *page, const library_layout_t *v, unsigned i)
{
    int cx = 148+244*(i%2), x = cx-90, y = 116+356*(i/2);
    char title[280], progress[32] = "New";
    if (v->titles[i] && *v->titles[i]) {
        snprintf(title, sizeof(title), "%s", v->titles[i]);
        char *subtitle = strstr(title, " / ");
        if (subtitle && subtitle != title) *subtitle = 0;
    } else book_name(title, v->names[i]);
    const char *author_name = v->authors[i] ? v->authors[i] : "";
    if (v->chapters[i]) snprintf(progress, sizeof(progress), prepared_pdf(v->names[i]) ? "Pg. %u" : "Ch. %u", v->chapters[i]);
    if (v->covers[i]) {
        draw_cover(page, v->covers[i], x, y, true, v->monochrome_covers);
        frame(page, x-1, y-1, 182, 272, 1);
    } else placeholder(page, i, x, y, title, author_name);
    if (v->focus == i) frame(page, x-10, y-10, 200, 290, 5);
    if (v->total-v->first > 2) {
        grid_label(page, title, cx, y+310, 226, true);
        if (!v->hide_progress) grid_label(page, progress, cx, y+338, 220, false);
        return;
    }
    const char *text = title;
    for (int j = 0; j < 4 && *text; ++j) {
        line_t line = measure_font(text, 222, small);
        draw_font(page, line, cx-line.width/2, y+320+30*j, small, true);
        text = line.next;
    }
    if (*text) grid_label(page, text, cx, y+440, 222, true);
    ink(page, cx-28, y+477, 56, 2);
    line_t author = measure_font(author_name, 224, small);
    draw_font(page, author, cx-author.width/2, y+524, small, false);
    if (*author.next) {
        author = measure_font(author.next, 224, small);
        draw_font(page, author, cx-author.width/2, y+554, small, false);
        if (*author.next) grid_label(page, author.next, cx, y+584, 224, false);
    }
    if (!v->hide_progress) grid_label(page, progress, cx, y+641, 220, false);
}

static void library_grid(uint8_t *page, const library_layout_t *v)
{
    char status[40];
    if (v->partial) strcpy(status, "Partial list");
    else if (v->total > LIBRARY_GRID)
        snprintf(status, sizeof(status), "%u / %u", v->first/LIBRARY_GRID+1,
                 (v->total+LIBRARY_GRID-1)/LIBRARY_GRID);
    else snprintf(status, sizeof(status), "%u book%s", v->total, v->total == 1 ? "" : "s");
    grid_label(page, status, 362, 70, 180, false);
    ink(page, MARGIN, 91, TEXT_WIDTH, 3);
    for (unsigned i = 0; i < LIBRARY_GRID && v->first+i < v->total; ++i)
        grid_tile(page, v, i);
    ink(page, MARGIN, 835, TEXT_WIDTH, 2);
    bool multiple = v->total > LIBRARY_GRID;
    int tool_y = multiple ? 904 : 844;
    const char *tools[] = {"Wi-Fi", "Settings", "Rescan"};
    for (unsigned i = 0; i < 3; ++i) {
        centered(page, tools[i], 110+160*i, tool_y+37);
        if (v->focus == LIB_WIFI+i) frame(page, 36+160*i, tool_y, 148, 54, 4);
    }
    ink(page, MARGIN, multiple ? 898 : 908, TEXT_WIDTH, 1);
    if (!multiple) {
        grid_label(page, "Up / Down     Press to select", 270, 944, TEXT_WIDTH, false);
    } else {
        if (v->first) grid_label(page, "< Previous", 142, 876, 216, false);
        if (v->first+LIBRARY_GRID < v->total) grid_label(page, "Next >", 398, 876, 216, false);
        if (v->focus == LIB_PREVIOUS || v->focus == LIB_NEXT)
            frame(page, v->focus == LIB_PREVIOUS ? MARGIN : 290, 842, 216, 50, 3);
    }
}

void layout_library(uint8_t *p, const library_layout_t *v)
{
    memset(p, 0xff, LAYOUT_PAGE_BYTES);
    heading(p, "Library");
    if (v->grid && v->total) {
        library_grid(p, v);
        return;
    }
    ink(p, MARGIN, 100, TEXT_WIDTH, 4);
    char label[48];
    if (v->missing) strcpy(label, "microSD unavailable");
    else if (v->partial) strcpy(label, "Partial list");
    else snprintf(label, sizeof(label), "%u book%s", v->total, v->total == 1 ? "" : "s");
    draw_line(p, measure_line(label, TEXT_WIDTH), MARGIN, 145);
    if (v->total > LIBRARY_ROWS) {
        snprintf(label, sizeof(label), "Page %u of %u", 1 + v->first / LIBRARY_ROWS,
                 (v->total + LIBRARY_ROWS - 1) / LIBRARY_ROWS);
        line_t page = measure_line(label, TEXT_WIDTH);
        draw_line(p, page, MARGIN + TEXT_WIDTH - page.width, 145);
    }
    if (!v->total) {
        centered(p, v->partial ? "Scan incomplete." : v->missing ? "Cannot read the card." : "Your library is empty.", 270, 406);
        centered(p, v->missing ? "Insert a FAT32 microSD card," : "Choose Wi-Fi to upload a book", 270, 472);
        centered(p, v->missing ? "then choose Rescan." : "or add books to /books.", 270, 514);
    }
    for (unsigned i = 0; i < LIBRARY_ROWS && v->first + i < v->total; ++i) {
        int y = 166 + 112 * i;
        if (!v->covers[i]) {
            // A plain book spine for missing or unsupported covers.
            ink(p, 51, y + 31, 33, 3);
            ink(p, 51, y + 31, 3, 48);
            ink(p, 58, y + 31, 2, 40);
            ink(p, 81, y + 31, 3, 48);
            ink(p, 51, y + 70, 33, 3);
            ink(p, 51, y + 77, 33, 3);
        }
        if (v->titles[i] && *v->titles[i]) clipped(p, v->titles[i], 113, y+45, 350);
        else {
            char title[280];
            book_name(title, v->names[i]);
            clipped(p, title, 113, y+45, 350);
        }
        if (v->hide_progress) {
            if (v->authors[i]) clipped(p, v->authors[i], 113, y+85, 350);
        } else if (v->authors[i] && *v->authors[i]) {
            if (v->chapters[i]) snprintf(label, sizeof(label), prepared_pdf(v->names[i]) ? "Pg. %u" : "Ch. %u", v->chapters[i]);
            else strcpy(label, "New");
            line_t progress = measure_line(label, 155);
            clipped(p, v->authors[i], 113, y+85, 332-progress.width);
            draw_line(p, progress, 463-progress.width, y+85);
        } else {
            if (v->chapters[i]) snprintf(label, sizeof(label), "Resume · Chapter %u", v->chapters[i]);
            else strcpy(label, "New");
            clipped(p, label, 113, y+85, 350);
        }
        for (int j = -10; j <= 10; ++j)
            ink(p, 484 - (j < 0 ? -j : j), y + 55 + j, 4, 1);
        if (v->focus == i) {
            highlight(p, MARGIN, y, TEXT_WIDTH, 110);
            // Keep the artwork unchanged when the selection moves.
            if (v->covers[i]) highlight(p, 43, y+12, LIST_WIDTH, LIST_HEIGHT+2);
        }
        ink(p, MARGIN, y + 110, TEXT_WIDTH, 1);
    }
    if (v->first) centered(p, "< Previous", 142, 775);
    if (v->first + LIBRARY_ROWS < v->total) centered(p, "Next >", 398, 775);
    if (v->focus == LIB_PREVIOUS || v->focus == LIB_NEXT)
        highlight(p, v->focus == LIB_PREVIOUS ? MARGIN : 290, 738, 216, 56);
    ink(p, MARGIN, 812, TEXT_WIDTH, 2);
    const char *tools[] = {"Wi-Fi", "Settings", "Rescan"};
    for (unsigned i = 0; i < 3; ++i) {
        int x = MARGIN + i * 158;
        centered(p, tools[i], x + 78, 862);
        if (v->focus == LIB_WIFI + i) highlight(p, x, 820, 156, 66);
    }
    ink(p, MARGIN, 892, TEXT_WIDTH, 2);
    centered(p, "Up / Down     Press to select", 270, 940);
    // Only the moving highlight needs black and white transitions.
    if (v->fast) layout_monochrome(p);
    for (unsigned i = 0; i < LIBRARY_ROWS && v->first+i < v->total; ++i)
        if (v->covers[i]) draw_cover(p, v->covers[i], 43, 179+112*i, false, v->monochrome_covers);
}

static void option_row(uint8_t *p, int y, int height, const char *name, const char *value, bool selected)
{
    line_t right = measure_line(value, TEXT_WIDTH);
    draw_line(p, right, 492 - right.width, y + height/2 + 10);
    draw_line(p, measure_line(name, 432 - right.width), 48, y + height/2 + 10);
    if (selected) highlight(p, MARGIN, y, TEXT_WIDTH, height);
    ink(p, MARGIN, y + height, TEXT_WIDTH, 1);
}

static void settings_row(uint8_t *p, int y, const char *name, const char *value, bool selected)
{
    option_row(p, y, 48, name, value, selected);
}

static void settings_text(uint8_t *p, const char *text, int y, int bottom)
{
    while (*text && y <= bottom) {
        line_t line = measure_line(text, TEXT_WIDTH);
        draw_line(p, line, MARGIN, y);
        text = line.next;
        y += 36 + line.paragraph_gap;
    }
}

void layout_settings(uint8_t *p, const settings_layout_t *view)
{
    static const char *const labels[] = {
        "Resume on boot", "Page refresh", "Full refresh after", "Typography", "Orientation", "Header", "Library",
        "Menu refresh", "Full refresh after", "Refresh now",
        "Busy indicator", "Deep clean", "Idle sleep", "Sleep now", "Done"
    };
    memset(p, 0xff, LAYOUT_PAGE_BYTES);
    heading(p, view->confirming ? "Deep clean" : view->library ? "Library" : "Settings");
    ink(p, MARGIN, 100, TEXT_WIDTH, 4);
    if (view->confirming) {
        settings_text(p, "Still seeing shadows after a full refresh?\n\n"
                      "The screen will flash, stay dark, then turn white. Allow at least 30 seconds.\n\n"
                      "Keep the reader powered until Settings returns. Your books and saved places will stay intact.",
                      165, 618);
        settings_row(p, 650, "Cancel", ">", !view->start_selected);
        settings_row(p, 716, "Start deep clean", ">", view->start_selected);
    } else if (view->library) {
        static const char *const names[LIB_OPTION_COUNT] = {
            "View", "Cover quality", "Sort by", "Show progress", "Done"
        };
        for (unsigned i = 0; i < LIB_OPTION_COUNT; ++i)
            settings_row(p, 140+68*i, names[i], view->values[i] ? view->values[i] : ">", i == view->focus);
        settings_text(p, view->help, 568, 870);
    } else {
        int y = 106;
        for (unsigned i = 0; i < OPTION_COUNT; ++i) {
            const char *group = i == OPT_RESUME ? "READING" : i == OPT_MODE ? "DISPLAY" :
                                i == OPT_TIMEOUT ? "POWER" : NULL;
            if (group) {
                draw_line(p, measure_line(group, TEXT_WIDTH), MARGIN, y + 26);
                y += 32;
            }
            option_row(p, y, 38, labels[i], view->values[i] ? view->values[i] : ">", i == view->focus);
            y += 40;
        }
        const char *help = view->help;
        for (int baseline = 837; *help && baseline <= 870; baseline += 32) {
            line_t line = measure_font(help, TEXT_WIDTH, small);
            draw_font(p, line, MARGIN, baseline, small, false);
            help = line.next;
        }
    }
    ink(p, MARGIN, 898, TEXT_WIDTH, 2);
    centered(p, !view->confirming && view->values[view->focus] ?
             "Up / Down    Press to change" : "Up / Down    Press to select", 270, 940);
}

void layout_monochrome(uint8_t *pixels)
{
    for (size_t i = 0; i < LAYOUT_PAGE_BYTES; ++i) {
        uint8_t pair = pixels[i];
        pixels[i] = (pair & 0x08 ? 0x0f : 0) | (pair & 0x80 ? 0xf0 : 0);
    }
}

void typography_move(typography_t *view, int direction)
{
    if (view->field == TYPE_FIELDS) {
        view->field = direction < 0 ? TYPE_INK : TYPE_FACE;
        return;
    }
    unsigned n = style_count(view->field);
    uint32_t *choice = &view->choice[view->field];
    *choice = (*choice + n + direction) % n;
}

void layout_typography(uint8_t *p, const typography_t *view, const char *sample)
{
    static const char *const names[] = {
        "Libre Baskerville", "Literata", "Bitter", "Charis SIL", "Source Serif 4", "Atkinson Hyperlegible"
    };
    static const char *const labels[] = {"Font", "Size", "Weight", "Line spacing", "Margins", "Ink"};
    static const char *const ink_names[] = {NULL, "Mono 6", "Mono 8", "Mono 10"};
    static const char fallback[] =
        "At dawn the ferry slipped out of the harbour. From the upper deck, Nell could see "
        "the first lights in the village and a fox picking its way across the frozen beach.\n"
        "“Is that our island?” she asked. The captain smiled and pointed to a thin blue line "
        "where the sea met the sky. By noon they would be there.";
    const uint32_t *c = view->choice;
    body_t body = body_style(c);
    const char *ink_label = c[TYPE_INK] ? ink_names[c[TYPE_INK]] :
                            view->fast ? "Auto (Mono 8)" : "Auto (gray)";
    char size_label[16], step_label[16], margin_label[16];
    snprintf(size_label, sizeof(size_label), "%d px", body.size);
    snprintf(step_label, sizeof(step_label), "%d px", body.step);
    snprintf(margin_label, sizeof(margin_label), "%d px", body.margin);
    const char *values[] = {names[c[TYPE_FACE]], size_label, c[TYPE_WEIGHT] ? "Heavier" : "Regular",
                            step_label, margin_label, ink_label};

    memset(p, 0xff, LAYOUT_PAGE_BYTES);
    heading(p, "Type lab");
    ink(p, MARGIN, 100, TEXT_WIDTH, 4);
    const char *cursor = sample && *sample ? sample : fallback;
    body_text(canvas(p, PORTRAIT), cursor, body, 149, 510);
    ink(p, MARGIN, 536, TEXT_WIDTH, 2);
    for (unsigned i = 0; i < TYPE_FIELDS; ++i)
        settings_row(p, 540 + i * 50, labels[i], values[i], i == view->field);
    settings_row(p, 840, "Apply to all books", ">", view->field == TYPE_FIELDS);
    centered(p, view->field == TYPE_FIELDS ? "Tap to save    Hold to cancel" :
             "Tap next    Hold 1s to cancel", 270, 933);
    apply_ink(p, style_ink(c, view->fast));
}

static void reading_header(uint8_t *p, const char *name)
{
    memset(p, 0xff, LAYOUT_PAGE_BYTES);
    heading(p, name);
    ink(p, MARGIN, 100, TEXT_WIDTH, 4);
}

static void place_dot(uint8_t *p, int x, int y)
{
    static const int inset[] = {4,2,1,1,0,0,0,0,1,1,2,4};
    for (int i = 0; i < 12; ++i) ink(p, x+inset[i], y+i, 12-2*inset[i], 1);
}

static void reading_footer(uint8_t *p, bool contents)
{
    ink(p, MARGIN, 894, TEXT_WIDTH, 2);
    if (contents) {
        place_dot(p, MARGIN, 920);
        clipped(p, "Your place", MARGIN+22, 936, 190);
    } else clipped(p, "Up / Down", MARGIN, 936, 190);
    line_t press = measure_line("Press to select", 256);
    draw_line(p, press, MARGIN + TEXT_WIDTH - press.width, 936);
}

void layout_reading_menu(uint8_t *p, const reading_layout_t *v)
{
    static const char *const labels[] = {
        "Continue reading", "Table of contents", "Typography", "Images and links", "Orientation", "Refresh page", "Settings", "Back to library"
    };
    static const char *const help[] = {
        "Return to the open page.", "Choose a chapter or section.", "Adjust the text for all books.",
        "Enlarge an image or follow a local link on this page.",
        "Press to rotate all books. Choose Continue reading to see the page.",
        "Clear shadows and redraw this page.", "Change refresh, sleep and reading options.",
        "Save your place and show the library."
    };
    reading_header(p, "Reading");
    clipped(p, v->title, MARGIN, 161, TEXT_WIDTH);
    char page[32];
    snprintf(page, sizeof(page), "Page %u", v->page);
    line_t right = measure_line(page, TEXT_WIDTH);
    clipped(p, v->section, MARGIN, 210, TEXT_WIDTH - right.width - 18);
    draw_line(p, right, MARGIN + TEXT_WIDTH - right.width, 210);
    ink(p, MARGIN, 251, TEXT_WIDTH, 1);
    for (unsigned i = 0; i < READ_COUNT; ++i) {
        const char *value = i == READ_ORIENTATION ? (v->orientation ? v->orientation : "Portrait") : ">";
        option_row(p, 252 + i * 56, 54, labels[i], value, v->focus == i);
    }
    settings_text(p, v->notice ? v->notice : help[v->focus], 741, 853);
    reading_footer(p, false);
}

void layout_contents(uint8_t *p, const contents_layout_t *v)
{
    reading_header(p, v->items ? "Page items" : "Contents");
    char range[48];
    unsigned visible = v->count - v->first;
    if (visible > TOC_ROWS) visible = TOC_ROWS;
    if (visible) snprintf(range, sizeof(range), "%u-%u of %u%s", v->first+1,
                          v->first+visible, v->count, v->truncated ? "+" : "");
    else strcpy(range, "");
    line_t right = measure_line(range, TEXT_WIDTH);
    clipped(p, v->numbered ? "Book sections" : v->title, MARGIN, 149, TEXT_WIDTH-right.width-18);
    draw_line(p, right, MARGIN+TEXT_WIDTH-right.width, 149);
    int y = 174;
    ink(p, MARGIN, y-1, TEXT_WIDTH, 1);
    if (!visible) {
        settings_text(p, v->items ? "No images or local links on this page." : "No sections are available. You can keep reading from your saved page.", 228, 408);
        y = 444;
    }
    for (unsigned i = 0; i < visible; ++i, y += 58) {
        char number[16];
        snprintf(number, sizeof(number), "%u", v->first+i+1);
        line_t label = measure_line(number, 68);
        if ((int)(v->first+i) == v->marked) place_dot(p, 40, y+22);
        draw_line(p, label, 115-label.width, y+39);
        int x = v->nested[i] ? 152 : 128;
        clipped(p, v->labels[i], x, y+39, 498-x);
        if (v->focus == i) highlight(p, MARGIN, y, TEXT_WIDTH, 56);
        ink(p, MARGIN, y+56, TEXT_WIDTH, 1);
    }
    const char *actions[] = {v->items ? "Previous items" : "Previous sections",
                             v->items ? "Next items" : "Next sections", "Back to menu"};
    for (unsigned i = TOC_PREVIOUS; i < TOC_END; ++i) {
        if ((i == TOC_PREVIOUS && !v->first) || (i == TOC_NEXT && v->first+visible >= v->count)) continue;
        settings_row(p, y, actions[i-TOC_PREVIOUS], ">", v->focus == i);
        y += 52;
    }
    char detail[192] = "";
    if (v->focus < visible)
        snprintf(detail, sizeof(detail), "%s · %s", (int)(v->first+v->focus) == v->marked ?
                 "Resume" : "Open", v->labels[v->focus]);
    settings_text(p, v->notice ? v->notice : detail, y+42, 873);
    reading_footer(p, visible && v->marked >= 0);
}

#include "rich_layout.inc"

// Draw only into a display-owned copy of the last successful frame.
void layout_activity(uint8_t *pixels, reading_orientation_t orientation, bool reading,
                     unsigned battery, const char *label, unsigned percent)
{
    canvas_t c = canvas(pixels, orientation);
    c.binary = true;
    // Replace the entire title line to avoid fragments of the old text.
    // Leave the battery and the separator untouched.
    int right = c.width - MARGIN;
    if (battery != BATTERY_HIDDEN)
        right -= (battery == BATTERY_BARS ? 44 : VALUE_WIDTH) + 6;
    int y0 = reading ? 0 : 6, y1 = reading ? HEADER_RULE : 90;
    int baseline = reading ? HEADER_BASELINE : 63;
    for (int y = y0; y < y1; ++y)
        for (int x = MARGIN-4; x < right; ++x)
            paint_pixel(c, x, y, 15, true);
    // A small hourglass stays static on e-paper.
    int top = baseline - 22;
    for (int i = 0; i < 24; ++i) {
        int inset = (i < 12 ? i : 23-i) * 9 / 11;
        canvas_ink(c, MARGIN+inset, top+i, 3, 1);
        canvas_ink(c, MARGIN+20-inset, top+i, 3, 1);
    }
    canvas_ink(c, MARGIN, top, 23, 3);
    canvas_ink(c, MARGIN, top+21, 23, 3);
    line_t line = measure_font(label, right-MARGIN-38, small);
    canvas_draw_font(c, line, MARGIN+36, baseline, small, true);
    if (!percent) return;

    int w = 380, h = 108, left = (c.width-w)/2;
    top = (c.height-h)/2;
    for (int y = top-4; y < top+h+4; ++y)
        for (int x = left-4; x < left+w+4; ++x)
            paint_pixel(c, x, y, 15, true);
    canvas_frame(c, left, top, w, h, 3);
    char value[16];
    snprintf(value, sizeof(value), "%u%%", percent);
    line = measure_font(value, w, ui_font);
    canvas_draw_line(c, line, (c.width-line.width)/2, top+43);
    canvas_frame(c, left+24, top+62, w-48, 22, 2);
    canvas_ink(c, left+28, top+66, (w-56)*(int)(percent > 100 ? 100 : percent)/100, 14);
}

void layout_pdf_header(uint8_t *pixels, bool wide, const char *progress, unsigned battery)
{
    page_header(canvas(pixels,wide ? LANDSCAPE_RIGHT : PORTRAIT),
                &(book_header_t){.progress=progress,.battery=battery});
}

void layout_pdf_menu(uint8_t *p, const pdf_menu_t *v)
{
    static const char *const labels[] = {"Continue reading","Go to page","Orientation",
        "Min. overlap","PDF ink","Refresh page","Settings","Back to library"};
    static const char *const help[] = {
        "Resume at this screen within the page.", "Press to edit. Roll to choose a page and press again to open it.",
        "Landscape fits the width. Portrait shows the entire page.",
        "Repeat part of the previous screen when scrolling in landscape.",
        "Fast B/W favors text. Grayscale preserves images and shading.",
        "Clear shadows and redraw the page.", "Adjust the header, refresh interval and sleep timer.",
        "Save your place and show the library."
    };
    char name[280], status[80], jump[24], overlap[12];
    book_name(name,v->name);
    snprintf(status,sizeof(status),"Page %u / %u   ·   View %u / %u",v->page,v->count,v->stop,v->stops);
    snprintf(jump,sizeof(jump),v->editing ? "[ %u ]" : "%u",v->jump);
    snprintf(overlap,sizeof(overlap),"%u%%",v->overlap);
    const char *values[]={">",jump,v->landscape?"Landscape":"Portrait",overlap,
                          v->fast?"Fast B/W":"Grayscale",">",">",">"};
    reading_header(p,"PDF");
    clipped(p,name,MARGIN,161,TEXT_WIDTH);
    clipped(p,status,MARGIN,210,TEXT_WIDTH);
    ink(p,MARGIN,251,TEXT_WIDTH,1);
    for (unsigned i=0;i<PDF_ACTIONS;i++)
        option_row(p,252+i*56,54,labels[i],values[i],v->focus==i);
    settings_text(p,v->notice ? v->notice : help[v->focus],741,853);
    reading_footer(p,false);
}
