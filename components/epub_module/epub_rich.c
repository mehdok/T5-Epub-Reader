#include "rich_builder.h"
#include "esp_heap_caps.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

enum { RULES = 96 };
typedef struct {
    char selector[64];
    uint16_t flags;
} rule_t;

struct rich_builder {
    rich_document_t *doc;
    epub_zip_t *zip;
    const char *base;
    rich_style_t stack[64], style;
    int counters[64];
    unsigned capacity, media_capacity, anchor_capacity, rules, sheets;
    int marker;
    bool in_style;
    rule_t css[RULES];
};

static void *allocate(size_t bytes)
{
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void epub_document_clear(rich_document_t *doc)
{
    for (unsigned i = 0; i < doc->resource_count; ++i) {
        free(doc->resources[i].path);
        free(doc->resources[i].fragment);
    }
    free(doc->resources);
    free(doc->runs);
    free(doc->anchors);
    *doc = (rich_document_t){0};
}

rich_builder_t *rich_begin(rich_document_t *doc, epub_zip_t *zip, const char *chapter)
{
    rich_builder_t *b = allocate(sizeof(*b));
    if (b) {
        memset(b, 0, sizeof(*b));
        b->doc = doc;
        doc->anchors_complete = true;
        b->zip = zip;
        b->base = chapter;
    }
    return b;
}

static void *grow(void *old, unsigned *capacity, size_t size, unsigned limit)
{
    if (*capacity >= limit) return NULL;
    unsigned count = *capacity ? *capacity*2 : 16;
    void *next = allocate(count*size);
    if (!next) return NULL;
    if (old) memcpy(next, old, size * *capacity);
    free(old);
    *capacity = count;
    return next;
}

// Record IDs even when the user has never opened Contents. If space runs
// out, keep the chapter readable and fall back to targeted resolution.
void rich_anchor(rich_builder_t *b, const char *name, unsigned offset)
{
    rich_document_t *d = b->doc;
    if (!d->anchors_complete || !*name) return;
    if (d->anchor_count == b->anchor_capacity) {
        void *next = grow(d->anchors, &b->anchor_capacity, sizeof(*d->anchors), RICH_ANCHOR_LIMIT);
        if (!next) {
            free(d->anchors);
            d->anchors = NULL;
            d->anchor_count = 0;
            d->anchors_complete = false;
            return;
        }
        d->anchors = next;
    }
    rich_anchor_t *anchor = &d->anchors[d->anchor_count++];
    strcpy(anchor->name, name);
    anchor->offset = offset;
}

bool rich_pre(rich_builder_t *b) { return b && (b->style.flags & RT_PRE); }

bool rich_mark(rich_builder_t *b, unsigned offset)
{
    rich_document_t *d = b->doc;
    rich_style_t style = b->style;
    style.marker = b->marker;
    b->marker = 0;
    if (style.resource) {
        rich_resource_t *r = &d->resources[style.resource-1];
        if (r->start == UINT32_MAX) r->start = offset;
        r->end = offset+1;
    }
    if (d->count && !memcmp(&d->runs[d->count-1].style, &style, sizeof(style))) return true;
    if (d->count == b->capacity) {
        void *ptr = grow(d->runs, &b->capacity, sizeof(*d->runs), RICH_RUN_LIMIT);
        if (!ptr) return false;
        d->runs = ptr;
    }
    d->runs[d->count++] = (rich_run_t){offset, style};
    return true;
}

static char *trim_space(char *s)
{
    while (isspace((unsigned char)*s)) ++s;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) *--end = 0;
    return s;
}

// Additive typographic subset. Geometry and colors remain reader preferences.
static unsigned declarations(char *s)
{
    unsigned flags = 0;
    while (*s) {
        char *end = strchr(s, ';');
        if (end) *end++ = 0;
        char *value = strchr(s, ':');
        if (value) {
            *value++ = 0;
            char *key = trim_space(s);
            value = trim_space(value);
            if (!strcasecmp(key, "font-weight") && (!strncasecmp(value,"bold",4) ||
                (*value >= '6' && *value <= '9'))) flags |= RT_BOLD;
            if (!strcasecmp(key, "font-style") && (!strncasecmp(value,"italic",6) ||
                !strncasecmp(value,"oblique",7))) flags |= RT_ITALIC;
            if (!strcasecmp(key, "font-family") && strstr(value,"monospace")) flags |= RT_CODE;
            if (!strcasecmp(key, "white-space") && !strncasecmp(value,"pre",3)) flags |= RT_PRE;
            if (!strcasecmp(key, "text-decoration") && strstr(value,"underline")) flags |= RT_UNDERLINE;
        }
        if (!end) break;
        s = end;
    }
    return flags;
}

static void stylesheet(rich_builder_t *b, char *s)
{
    char *comment = s;
    while ((comment = strstr(comment,"/*"))) {
        char *end = strstr(comment+2,"*/");
        if (!end) { *comment = 0; break; }
        memset(comment, ' ', end+2-comment);
        comment = end+2;
    }
    while (*s && b->rules < RULES) {
        char *body = strchr(s, '{');
        if (!body) break;
        *body++ = 0;
        char *end = strchr(body, '}');
        if (!end) break;
        *end++ = 0;
        unsigned flags = declarations(body);
        while (flags && b->rules < RULES) {
            char *comma = strchr(s, ',');
            if (comma) *comma++ = 0;
            char *key = trim_space(s);
            rule_t *rule = &b->css[b->rules];
            if (*key && !strpbrk(key," >:+~[\n\t") && strlen(key)<sizeof(rule->selector)) {
                strcpy(rule->selector, key);
                rule->flags = flags;
                b->rules++;
            }
            if (!comma) break;
            s = comma;
        }
        s = end;
    }
}

void rich_head(rich_builder_t *b, const epub_xml_event_t *e)
{
    if (e->kind == EPUB_XML_TEXT || e->kind == EPUB_XML_CDATA) {
        if (b->in_style && e->text.size <= 65536 && b->sheets++ < 8) {
            char *css = allocate(e->text.size+1);
            if (css) {
                memcpy(css, e->text.data, e->text.size);
                css[e->text.size] = 0;
                stylesheet(b, css);
                free(css);
            }
        }
        return;
    }
    if (epub_xml_name(e->name, "style")) b->in_style = e->kind == EPUB_XML_START;
    if (e->kind != EPUB_XML_START || !epub_xml_name(e->name,"link") ||
        !epub_span_eq(epub_xml_attr(e,"rel"),"stylesheet") || b->sheets++ >= 8) return;
    char path[EPUB_PATH_CAPACITY], *css;
    size_t bytes;
    if (epub_resolve_path(b->base,epub_xml_attr(e,"href"),path) == ESP_OK &&
        epub_zip_read(b->zip,path,65536,&css,&bytes) == ESP_OK) {
        stylesheet(b, css);
        free(css);
    }
}

static bool matches(const char *key, epub_span_t tag, epub_span_t classes)
{
    const char *dot = strchr(key,'.');
    if (!dot) return epub_xml_name(tag,key);
    if (dot != key && ((size_t)(dot-key) != tag.size || memcmp(key,tag.data,tag.size))) return false;
    for (size_t i = 0; i < classes.size;) {
        while (i < classes.size && epub_xml_space(classes.data[i])) ++i;
        size_t start = i;
        while (i < classes.size && !epub_xml_space(classes.data[i])) ++i;
        if (epub_span_eq((epub_span_t){classes.data+start,i-start},dot+1)) return true;
    }
    return false;
}

static char *copy_string(const char *s)
{
    char *p = allocate(strlen(s)+1);
    if (p) strcpy(p, s);
    return p;
}

static unsigned resource(rich_builder_t *b, epub_span_t ref, bool image)
{
    rich_document_t *doc = b->doc;
    if (!ref.size || ref.size >= EPUB_PATH_CAPACITY) return 0;
    char path[EPUB_PATH_CAPACITY], raw[EPUB_PATH_CAPACITY];
    if (epub_xml_unescape(ref,raw,sizeof(raw)) != ESP_OK) return 0;
    if (raw[0] == '#' && !image) strcpy(path,b->base);
    else if (epub_resolve_path(b->base,ref,path) != ESP_OK) return 0;
    const char *hash = strchr(raw,'#');
    if (doc->resource_count == b->media_capacity) {
        void *next = grow(doc->resources,&b->media_capacity,sizeof(*doc->resources),RICH_RESOURCE_LIMIT);
        if (!next) return 0;
        doc->resources = next;
    }
    char *name = copy_string(path), *fragment = hash && hash[1] ? copy_string(hash+1) : NULL;
    if (!name || (hash && hash[1] && !fragment)) {
        free(name);
        free(fragment);
        return 0;
    }
    doc->resources[doc->resource_count++] = (rich_resource_t){
        .path = name, .fragment = fragment, .image = image, .start = UINT32_MAX
    };
    return doc->resource_count;
}

static int number(epub_span_t value, int fallback)
{
    int n = 0;
    for (size_t i = 0; i < value.size; ++i) {
        if (value.data[i] < '0' || value.data[i] > '9' || n > 999) return fallback;
        n = n*10 + value.data[i]-'0';
    }
    return n ? n : fallback;
}

void rich_element(rich_builder_t *b, const epub_xml_event_t *e, unsigned offset)
{
    if (e->kind == EPUB_XML_END) {
        if (epub_xml_name(e->name,"li")) b->marker = 0;
        if (b->style.resource) b->doc->resources[b->style.resource-1].end = offset;
        b->style = b->stack[e->depth];
        return;
    }
    rich_style_t *s = &b->style;
    b->stack[e->depth] = *s;
    epub_span_t name = e->name;
    if (epub_xml_name(name,"strong") || epub_xml_name(name,"b") || epub_xml_name(name,"th")) s->flags |= RT_BOLD;
    if (epub_xml_name(name,"em") || epub_xml_name(name,"i")) s->flags |= RT_ITALIC;
    if (epub_xml_name(name,"pre")) s->flags |= RT_PRE | RT_CODE;
    if (epub_xml_name(name,"code") || epub_xml_name(name,"kbd") || epub_xml_name(name,"samp")) s->flags |= RT_CODE;
    if (epub_xml_name(name,"blockquote")) s->flags |= RT_QUOTE;
    if (epub_xml_name(name,"figcaption")) s->flags |= RT_CAPTION | RT_ITALIC;
    if (epub_xml_name(name,"hr")) s->flags |= RT_RULE;
    if (epub_xml_name(name,"td") || epub_xml_name(name,"th")) s->flags |= RT_CELL;
    for (unsigned i = 1; i <= 6; ++i) {
        char h[] = {'h',(char)('0'+i),0};
        if (epub_xml_name(name,h)) s->heading = i;
    }
    if (epub_xml_name(name,"ol") || epub_xml_name(name,"ul")) {
        b->counters[s->indent++] = epub_xml_name(name,"ol") ? number(epub_xml_attr(e,"start"),1) : -1;
    }
    if (epub_xml_name(name,"li")) {
        b->marker = -1;
        if (s->indent && b->counters[s->indent-1] > 0) {
            int *n = &b->counters[s->indent-1];
            b->marker = number(epub_xml_attr(e,"value"),*n);
            *n = b->marker < 9999 ? b->marker+1 : 9999;
        }
    }
    bool image = epub_xml_name(name,"img");
    if (image) {
        s->flags |= RT_IMAGE;
        s->resource = 0;
    }
    if (image || epub_xml_name(name,"a")) {
        unsigned id = resource(b,epub_xml_attr(e,image ? "src" : "href"),image);
        if (id) {
            s->resource = id;
            s->flags |= image ? RT_IMAGE : RT_LINK;
        }
    }
    epub_span_t classes = epub_xml_attr(e,"class");
    for (unsigned i = 0; i < b->rules; ++i)
        if (matches(b->css[i].selector,name,classes)) s->flags |= b->css[i].flags;
    char css[512];
    epub_span_t style = epub_xml_attr(e,"style");
    if (style.size && epub_xml_unescape(style,css,sizeof(css)) == ESP_OK) s->flags |= declarations(css);
}

esp_err_t epub_resource_read(const char *book, const char *path, char **data, size_t *length)
{
    FILE *f = fopen(book, "rb");
    if (!f) return ESP_FAIL;
    epub_zip_t zip;
    esp_err_t err = epub_zip_open(&zip, f);
    if (err == ESP_OK) err = epub_zip_read(&zip, path, 2U*1024*1024, data, length);
    fclose(f);
    return err;
}
