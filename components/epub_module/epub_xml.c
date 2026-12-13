#include "epub_xml.h"

#include <stdint.h>
#include <string.h>

#define XML_MAX_DEPTH 64

static epub_span_t span_between(const char *start, const char *end)
{
    return (epub_span_t){ .data = start, .size = (size_t)(end - start) };
}

bool epub_span_eq(epub_span_t span, const char *value)
{
    size_t size = strlen(value);
    return span.size == size && (!size || memcmp(span.data, value, size) == 0);
}

bool epub_xml_name(epub_span_t span, const char *local_name)
{
    const char *colon = span.size ? memchr(span.data, ':', span.size) : NULL;
    if (colon) {
        span = span_between(colon + 1, span.data + span.size);
    }
    return epub_span_eq(span, local_name);
}

bool epub_xml_space(char value)
{
    return value == ' ' || value == '\n' || value == '\r' || value == '\t';
}

static const char *skip_space(const char *p, const char *end)
{
    while (p < end && epub_xml_space(*p)) {
        ++p;
    }
    return p;
}

static bool name_char(unsigned char value)
{
    return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') || value == '_' || value == '-' ||
           value == '.' || value == ':' || value >= 0x80;
}

static const char *skip_name(const char *p, const char *end)
{
    while (p < end && name_char((unsigned char)*p)) {
        ++p;
    }
    return p;
}

static bool next_attr(const char **cursor, const char *end, epub_span_t *name, epub_span_t *value)
{
    const char *start = *cursor;
    if (start == end || !epub_xml_space(*start)) {
        return false;
    }
    start = skip_space(start, end);
    const char *p = skip_name(start, end);
    if (p == start) {
        return false;
    }
    *name = span_between(start, p);
    p = skip_space(p, end);
    if (p == end || *p++ != '=') {
        return false;
    }
    p = skip_space(p, end);
    if (p == end || (*p != '\'' && *p != '"')) {
        return false;
    }
    char quote = *p++;
    start = p;
    while (p < end && *p != quote && *p != '<') {
        ++p;
    }
    if (p == end || *p != quote) {
        return false;
    }
    *value = span_between(start, p);
    *cursor = p + 1;
    return true;
}

epub_span_t epub_xml_attr(const epub_xml_event_t *event, const char *name)
{
    const char *p = event->attributes.data;
    const char *end = p + event->attributes.size;
    epub_span_t attribute;
    epub_span_t value;
    while (next_attr(&p, end, &attribute, &value)) {
        if (epub_span_eq(attribute, name)) {
            return value;
        }
    }
    return (epub_span_t){0};
}

static const char *find_marker(const char *p, const char *end, const char *marker)
{
    size_t length = strlen(marker);
    while ((size_t)(end - p) >= length) {
        if (memcmp(p, marker, length) == 0) {
            return p;
        }
        ++p;
    }
    return NULL;
}

static const char *skip_doctype(const char *p, const char *end)
{
    char quote = 0;
    bool subset = false;
    for (; p < end; ++p) {
        char c = *p;
        if (quote) {
            if (c == quote) {
                quote = 0;
            }
        } else if (c == '\'' || c == '"') {
            quote = c;
        } else if (c == '[') {
            subset = true;
        } else if (c == ']') {
            subset = false;
        } else if (c == '>' && !subset) {
            return p + 1;
        }
    }
    return NULL;
}

static bool is_utf8(const char *data, size_t size)
{
    const unsigned char *p = (const unsigned char *)data;
    const unsigned char *end = p + size;
    while (p < end) {
        unsigned char first = *p++;
        if (first < 0x80) {
            if (first < 0x20 && !epub_xml_space((char)first)) {
                return false;
            }
            continue;
        }
        if (first < 0xc2 || first > 0xf4) {
            return false;
        }
        unsigned trailing = first < 0xe0 ? 1 : (first < 0xf0 ? 2 : 3);
        if ((size_t)(end - p) < trailing ||
            (first == 0xe0 && *p < 0xa0) || (first == 0xed && *p > 0x9f) ||
            (first == 0xf0 && *p < 0x90) || (first == 0xf4 && *p > 0x8f)) {
            return false;
        }
        while (trailing--) {
            if ((*p++ & 0xc0) != 0x80) {
                return false;
            }
        }
    }
    return true;
}

esp_err_t epub_xml_parse(const char *data, size_t size, epub_xml_handler_t handler, void *context)
{
    if (!is_utf8(data, size)) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    epub_span_t stack[XML_MAX_DEPTH];
    unsigned depth = 0;
    bool had_root = false;
    const char *p = data;
    const char *end = data + size;
    if (size >= 3 && memcmp(p, "\xef\xbb\xbf", 3) == 0) {
        p += 3;
    }

    while (p < end) {
        epub_xml_event_t event = {
            .depth = depth,
            .parent = depth ? stack[depth - 1] : (epub_span_t){0},
        };
        if (*p != '<') {
            const char *start = p;
            p = memchr(p, '<', (size_t)(end - p));
            if (!p) {
                p = end;
            }
            if (!depth) {
                if (skip_space(start, p) != p) {
                    return ESP_ERR_INVALID_RESPONSE;
                }
                continue;
            }
            event.kind = EPUB_XML_TEXT;
            event.text = span_between(start, p);
        } else if ((size_t)(end - p) >= 4 && memcmp(p, "<!--", 4) == 0) {
            p = find_marker(p + 4, end, "-->");
            if (!p) {
                return ESP_ERR_INVALID_RESPONSE;
            }
            p += 3;
            continue;
        } else if ((size_t)(end - p) >= 2 && p[1] == '?') {
            p = find_marker(p + 2, end, "?>");
            if (!p) {
                return ESP_ERR_INVALID_RESPONSE;
            }
            p += 2;
            continue;
        } else if ((size_t)(end - p) >= 9 && memcmp(p, "<!DOCTYPE", 9) == 0) {
            p = !had_root ? skip_doctype(p + 9, end) : NULL;
            if (!p) {
                return ESP_ERR_INVALID_RESPONSE;
            }
            continue;
        } else if ((size_t)(end - p) >= 9 && memcmp(p, "<![CDATA[", 9) == 0) {
            const char *start = p + 9;
            p = find_marker(start, end, "]]>");
            if (!p || !depth) {
                return ESP_ERR_INVALID_RESPONSE;
            }
            event.kind = EPUB_XML_CDATA;
            event.text = span_between(start, p);
            p += 3;
        } else {
            ++p;
            bool closing = p < end && *p == '/';
            if (closing) {
                ++p;
            }
            const char *name_start = p;
            p = skip_name(p, end);
            if (p == name_start) {
                return ESP_ERR_INVALID_RESPONSE;
            }
            event.name = span_between(name_start, p);

            if (closing) {
                p = skip_space(p, end);
                if (!depth || p == end || *p++ != '>' ||
                    event.name.size != stack[depth - 1].size ||
                    memcmp(event.name.data, stack[depth - 1].data, event.name.size) != 0) {
                    return ESP_ERR_INVALID_RESPONSE;
                }
                --depth;
                event.depth = depth;
                event.parent = depth ? stack[depth - 1] : (epub_span_t){0};
                event.kind = EPUB_XML_END;
            } else {
                if ((!depth && had_root) || depth == XML_MAX_DEPTH) {
                    return ESP_ERR_INVALID_RESPONSE;
                }
                had_root = true;

                const char *attr_start = p;
                epub_span_t name;
                epub_span_t value;
                while (next_attr(&p, end, &name, &value)) {
                }
                event.attributes = span_between(attr_start, p);
                p = skip_space(p, end);
                bool empty = p < end && *p == '/';
                if (empty) {
                    ++p;
                }
                if (p == end || *p++ != '>') {
                    return ESP_ERR_INVALID_RESPONSE;
                }

                event.kind = EPUB_XML_START;
                esp_err_t result = handler(&event, context);
                if (result != ESP_OK) {
                    return result;
                }
                if (!empty) {
                    stack[depth++] = event.name;
                    continue;
                }
                event.kind = EPUB_XML_END;
            }
        }
        esp_err_t result = handler(&event, context);
        if (result != ESP_OK) {
            return result;
        }
    }
    return had_root && !depth ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

static unsigned digit(char c, unsigned radix)
{
    if (c >= '0' && c <= '9') {
        return (unsigned)(c - '0');
    }
    if (radix == 16 && c >= 'a' && c <= 'f') {
        return (unsigned)(c - 'a') + 10;
    }
    if (radix == 16 && c >= 'A' && c <= 'F') {
        return (unsigned)(c - 'A') + 10;
    }
    return radix;
}

static size_t encode_utf8(uint32_t codepoint, char out[4])
{
    if (codepoint < 0x80) {
        out[0] = (char)codepoint;
        return 1;
    }
    if (codepoint < 0x800) {
        out[0] = (char)(0xc0 | (codepoint >> 6));
        out[1] = (char)(0x80 | (codepoint & 0x3f));
        return 2;
    }
    if (codepoint < 0x10000) {
        out[0] = (char)(0xe0 | (codepoint >> 12));
        out[1] = (char)(0x80 | ((codepoint >> 6) & 0x3f));
        out[2] = (char)(0x80 | (codepoint & 0x3f));
        return 3;
    }
    out[0] = (char)(0xf0 | (codepoint >> 18));
    out[1] = (char)(0x80 | ((codepoint >> 12) & 0x3f));
    out[2] = (char)(0x80 | ((codepoint >> 6) & 0x3f));
    out[3] = (char)(0x80 | (codepoint & 0x3f));
    return 4;
}

size_t epub_xml_entity(epub_span_t span, char decoded[4], size_t *written)
{
    if (span.size < 3 || span.data[0] != '&') {
        return 0;
    }
    size_t lookahead = span.size > 24 ? 24 : span.size;
    const char *start = span.data + 1;
    const char *end = memchr(start, ';', lookahead - 1);
    if (!end || start == end) {
        return 0;
    }

    uint32_t codepoint = 0;
    if (*start == '#') {
        ++start;
        unsigned radix = 10;
        if (start < end && (*start == 'x' || *start == 'X')) {
            ++start;
            radix = 16;
        }
        if (start == end) {
            return 0;
        }
        for (; start < end; ++start) {
            unsigned value = digit(*start, radix);
            if (value >= radix || codepoint > (0x10ffffU - value) / radix) {
                return 0;
            }
            codepoint = codepoint * radix + value;
        }
    } else {
        static const struct {
            const char *name;
            uint32_t codepoint;
        } entities[] = {
            {"amp", '&'}, {"apos", '\''}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'},
            {"nbsp", 0xa0}, {"copy", 0xa9}, {"reg", 0xae}, {"laquo", 0xab},
            {"raquo", 0xbb}, {"middot", 0xb7}, {"ndash", 0x2013}, {"mdash", 0x2014},
            {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201c}, {"rdquo", 0x201d},
            {"bull", 0x2022}, {"hellip", 0x2026}, {"trade", 0x2122},
        };
        for (size_t index = 0; index < sizeof(entities) / sizeof(entities[0]); ++index) {
            if (epub_span_eq(span_between(start, end), entities[index].name)) {
                codepoint = entities[index].codepoint;
                break;
            }
        }
    }
    if ((codepoint < 0x20 && !epub_xml_space((char)codepoint)) ||
        (codepoint >= 0xd800 && codepoint <= 0xdfff) ||
        codepoint == 0xfffe || codepoint == 0xffff) {
        return 0;
    }
    *written = encode_utf8(codepoint, decoded);
    return (size_t)(end + 1 - span.data);
}

esp_err_t epub_xml_unescape(epub_span_t span, char *out, size_t capacity)
{
    size_t offset = 0;
    for (size_t index = 0; index < span.size;) {
        char decoded[4];
        size_t written = 1;
        size_t consumed = 1;
        decoded[0] = span.data[index];
        if (decoded[0] == '&') {
            epub_span_t rest = { span.data + index, span.size - index };
            consumed = epub_xml_entity(rest, decoded, &written);
            if (!consumed) {
                return ESP_ERR_INVALID_RESPONSE;
            }
        }
        if (written >= capacity - offset) {
            return ESP_ERR_INVALID_SIZE;
        }
        memcpy(out + offset, decoded, written);
        offset += written;
        index += consumed;
    }
    out[offset] = '\0';
    return ESP_OK;
}
