#pragma once
#include "epub_rich.h"
#include "epub_package.h"

typedef struct rich_builder rich_builder_t;
rich_builder_t *rich_begin(rich_document_t *doc, epub_zip_t *zip, const char *chapter);
void rich_head(rich_builder_t *b, const epub_xml_event_t *event);
void rich_element(rich_builder_t *b, const epub_xml_event_t *event, unsigned offset);
void rich_anchor(rich_builder_t *b, const char *name, unsigned offset);
bool rich_pre(rich_builder_t *b);
bool rich_mark(rich_builder_t *b, unsigned offset);
