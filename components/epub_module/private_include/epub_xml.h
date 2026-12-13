#ifndef EPUB_XML_H
#define EPUB_XML_H

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

typedef struct {
    const char *data;
    size_t size;
} epub_span_t;

typedef enum {
    EPUB_XML_START,
    EPUB_XML_END,
    EPUB_XML_TEXT,
    EPUB_XML_CDATA,
} epub_xml_kind_t;

typedef struct {
    epub_xml_kind_t kind;
    epub_span_t name;
    epub_span_t parent;
    epub_span_t attributes;
    epub_span_t text;
    unsigned depth;
} epub_xml_event_t;

typedef esp_err_t (*epub_xml_handler_t)(const epub_xml_event_t *event, void *context);

bool epub_span_eq(epub_span_t span, const char *value);
bool epub_xml_name(epub_span_t span, const char *local_name);
bool epub_xml_space(char value);
epub_span_t epub_xml_attr(const epub_xml_event_t *event, const char *name);
esp_err_t epub_xml_parse(const char *data, size_t size, epub_xml_handler_t handler, void *context);
esp_err_t epub_xml_unescape(epub_span_t span, char *out, size_t capacity);
size_t epub_xml_entity(epub_span_t span, char decoded[4], size_t *written);

#endif
