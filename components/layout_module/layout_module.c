#include "layout_module.h"

#include <stdbool.h>
#include <string.h>

enum {
    MARGIN = 34,
    TEXT_WIDTH = LAYOUT_NATIVE_HEIGHT - 2 * MARGIN,
    FIRST_BASELINE = 52,
    LAST_BASELINE = 881,
    LINE_HEIGHT = 36,
    PARAGRAPH_GAP = 9,
    BATTERY_X = LAYOUT_NATIVE_HEIGHT - MARGIN - 44,
    FOOTER_RULE = 909,
    FOOTER_BASELINE = 941,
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

static const glyph_t *next_glyph(const char **cursor)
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
        return &font_glyphs[codepoint - ' '];
    }

    size_t first = '~' - ' ' + 1;
    size_t last = sizeof(font_glyphs) / sizeof(font_glyphs[0]);
    while (first < last) {
        size_t mid = first + (last - first) / 2;
        if (codepoint == font_glyphs[mid].codepoint) {
            return &font_glyphs[mid];
        }
        if (codepoint < font_glyphs[mid].codepoint) {
            last = mid;
        } else {
            first = mid + 1;
        }
    }
    return &font_glyphs[FALLBACK_GLYPH_INDEX];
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

static line_t measure_line(const char *text, int width)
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
            advance += font_glyphs[0].advance;
            continue;
        }

        const char *next = cursor;
        const glyph_t *glyph = next_glyph(&next);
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

static void set_gray(uint8_t *pixels, int x, int y, uint8_t shade)
{
    if (x < 0 || x >= LAYOUT_NATIVE_HEIGHT || y < 0 || y >= LAYOUT_NATIVE_WIDTH) {
        return;
    }
    int native_x = LAYOUT_NATIVE_WIDTH - 1 - y;
    uint8_t *byte = &pixels[x * (LAYOUT_NATIVE_WIDTH / 2) + native_x / 2];
    unsigned shift = (native_x & 1) * 4;
    if (shade < ((*byte >> shift) & 0x0f)) {
        *byte = (*byte & ~(0x0fu << shift)) | (shade << shift);
    }
}

static void draw_glyph(uint8_t *pixels, const glyph_t *glyph, int x, int baseline)
{
    const uint8_t *bitmap = &font_bitmap[glyph->bitmap_offset];
    unsigned index = 0;
    for (int row = 0; row < glyph->height; ++row) {
        for (int column = 0; column < glyph->width; ++column, ++index) {
            uint8_t coverage = bitmap[index / 2] >> ((index & 1) ? 0 : 4) & 0x0f;
            if (coverage != 0) {
                set_gray(pixels, x + glyph->left + column, baseline + glyph->top + row,
                         15 - coverage);
            }
        }
    }
}

static void draw_line(uint8_t *pixels, line_t line, int x, int baseline)
{
    const char *cursor = line.start;
    while (cursor < line.end) {
        if (is_horizontal_space(*cursor)) {
            cursor = skip_horizontal_space(cursor);
            x += font_glyphs[0].advance;
            continue;
        }

        const glyph_t *glyph = next_glyph(&cursor);
        if (glyph != NULL) {
            draw_glyph(pixels, glyph, x, baseline);
            x += glyph->advance;
        }
    }
}

size_t layout_page(uint8_t *pixels, const char *text, size_t offset, const char *footer)
{
    if (pixels != NULL) {
        memset(pixels, 0xff, LAYOUT_PAGE_BYTES);
    }

    const char *cursor = text + offset;
    int baseline = FIRST_BASELINE;
    while (*cursor != '\0' && baseline <= LAST_BASELINE) {
        line_t line = measure_line(cursor, TEXT_WIDTH);
        if (pixels != NULL) {
            draw_line(pixels, line, MARGIN, baseline);
        }
        cursor = line.next;
        baseline += LINE_HEIGHT + line.paragraph_gap;
    }

    if (pixels != NULL && footer != NULL && *footer != '\0') {
        for (int x = MARGIN; x < LAYOUT_NATIVE_HEIGHT - MARGIN; ++x) {
            set_gray(pixels, x, FOOTER_RULE, 8);
        }
        line_t line = measure_line(footer, BATTERY_X - 10 - MARGIN);
        int x = (LAYOUT_NATIVE_HEIGHT - line.width) / 2;
        if (x + line.width > BATTERY_X - 10) x = BATTERY_X - 10 - line.width;
        draw_line(pixels, line, x, FOOTER_BASELINE);
    }
    return (size_t)(skip_horizontal_space(cursor) - text);
}

void layout_battery(uint8_t *pixels, int mv)
{
    // Approximate bands for a single 4.2 V LiPo under light load.
    int bars = (mv >= 3550) + (mv >= 3700) + (mv >= 3820) + (mv >= 4000);
    for (int x = 0; x < 44; ++x) {
        // Portrait y=920..941 maps to native x=18..39, exactly 11 bytes.
        memset(pixels + (BATTERY_X + x) * (LAYOUT_NATIVE_WIDTH / 2) + 9, 0xff, 11);
        if (mv < 2000 || mv > 4350) continue;
        for (int y = 0; y < 22; ++y) {
            bool outline = x < 40 && (x < 2 || x >= 38 || y < 2 || y >= 20);
            bool terminal = x >= 40 && y >= 6 && y < 16;
            bool fill = y >= 5 && y < 17 && x >= 5 && x < 5 + bars * 8 && (x - 5) % 8 < 6;
            if (outline || terminal || fill) set_gray(pixels, BATTERY_X + x, 920 + y, 0);
        }
    }
}
