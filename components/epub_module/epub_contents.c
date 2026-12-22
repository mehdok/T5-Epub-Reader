#include "epub_module.h"
#include "epub_rich.h"
#include "epub_package.h"
#include "esp_heap_caps.h"
#include <stdlib.h>
#include <string.h>

// The OPF can put its manifest before or after its spine. Collect linear IDs
// first, then resolve only those resources and the two navigation documents.
typedef struct {
    epub_contents_t *toc;
    char opf[EPUB_PATH_CAPACITY], nav[EPUB_PATH_CAPACITY], ncx[EPUB_PATH_CAPACITY];
    char ids[EPUB_TOC_LIMIT][128], files[EPUB_TOC_LIMIT][EPUB_PATH_CAPACITY];
    unsigned count;
    bool title;
    epub_span_t ncx_id;
} package_t;

static bool token(epub_span_t list, const char *word)
{
    size_t i = 0;
    while (i < list.size) {
        while (i < list.size && epub_xml_space(list.data[i])) ++i;
        size_t start = i;
        while (i < list.size && !epub_xml_space(list.data[i])) ++i;
        if (epub_span_eq((epub_span_t){list.data + start, i - start}, word)) return true;
    }
    return false;
}

// Keep inline markup, entities and whitespace consistent across label fragments.
static void append(char *dst, size_t cap, const epub_xml_event_t *e)
{
    size_t n = strlen(dst);
    for (size_t i = 0; i < e->text.size;) {
        const char *p = e->text.data + i;
        char decoded[4];
        size_t bytes = 1, consumed = 0;
        if (*p == '&' && e->kind == EPUB_XML_TEXT)
            consumed = epub_xml_entity((epub_span_t){p, e->text.size - i}, decoded, &bytes);
        if (consumed) p = decoded;
        else {
            bytes = 1;
            while (i + bytes < e->text.size && (e->text.data[i+bytes] & 0xc0) == 0x80) ++bytes;
            consumed = bytes;
        }
        i += consumed;
        if (epub_xml_space(*p)) {
            if (!n || dst[n-1] == ' ') continue;
            p = " ";
        }
        if (n + bytes >= cap) break;
        memcpy(dst+n, p, bytes);
        n += bytes;
    }
    dst[n] = 0;
}

static void trim(char *label)
{
    size_t n = strlen(label);
    if (n && label[n-1] == ' ') label[n-1] = 0;
}

static esp_err_t spine(const epub_xml_event_t *e, void *ctx)
{
    package_t *p = ctx;
    if (e->kind == EPUB_XML_TEXT || e->kind == EPUB_XML_CDATA) {
        if (p->title) append(p->toc->title, sizeof(p->toc->title), e);
    } else if (e->depth == 2 && epub_xml_name(e->parent, "metadata") && epub_xml_name(e->name, "title")) {
        p->title = e->kind == EPUB_XML_START && !*p->toc->title;
    } else if (e->kind == EPUB_XML_START && e->depth == 1 && epub_xml_name(e->name, "spine")) {
        p->ncx_id = epub_xml_attr(e, "toc");
    } else if (e->kind == EPUB_XML_START && e->depth == 2 && epub_xml_name(e->parent, "spine") &&
               epub_xml_name(e->name, "itemref") && !epub_span_eq(epub_xml_attr(e, "linear"), "no")) {
        if (p->count == EPUB_TOC_LIMIT) p->toc->truncated = true;
        else {
            char *id = p->ids[p->count++];
            if (epub_xml_unescape(epub_xml_attr(e, "idref"), id, sizeof(p->ids[0])) != ESP_OK) *id = 0;
        }
    }
    return ESP_OK;
}

static esp_err_t manifest(const epub_xml_event_t *e, void *ctx)
{
    package_t *p = ctx;
    if (e->kind != EPUB_XML_START || e->depth != 2 || !epub_xml_name(e->parent, "manifest") ||
        !epub_xml_name(e->name, "item")) return ESP_OK;
    epub_span_t type = epub_xml_attr(e, "media-type"), id = epub_xml_attr(e, "id");
    bool xhtml = epub_span_eq(type, "application/xhtml+xml");
    if (!xhtml && !epub_span_eq(type, "application/x-dtbncx+xml")) return ESP_OK;
    char path[EPUB_PATH_CAPACITY], key[128];
    if (epub_resolve_path(p->opf, epub_xml_attr(e, "href"), path) != ESP_OK ||
        epub_xml_unescape(id, key, sizeof(key)) != ESP_OK || !*key) return ESP_OK;
    if (!xhtml) {
        if (!*p->ncx || epub_span_eq(p->ncx_id, key)) strcpy(p->ncx, path);
        return ESP_OK;
    }
    if (token(epub_xml_attr(e, "properties"), "nav")) strcpy(p->nav, path);
    for (unsigned i = 0; i < p->count; ++i)
        if (!strcmp(p->ids[i], key)) strcpy(p->files[i], path);
    return ESP_OK;
}

typedef struct {
    package_t *package;
    const char *base;
    unsigned root, label, level, point;
    bool ncx;
    char text[160];
    epub_span_t link;
} navigation_t;

static bool fragment(epub_span_t ref, char *out, size_t capacity)
{
    char raw[EPUB_PATH_CAPACITY];
    if (epub_xml_unescape(ref, raw, sizeof(raw)) != ESP_OK) return false;
    size_t n = 0;
    for (const char *p = raw; *p; ++p) {
        unsigned char c = *p;
        if (c == '%') {
            if (!p[1] || !p[2] || strspn(p+1, "0123456789abcdefABCDEF") < 2) return false;
            char hex[] = {p[1], p[2], 0};
            c = strtoul(hex, NULL, 16);
            p += 2;
        }
        if (c < 32 || n + 1 >= capacity) return false;
        out[n++] = c;
    }
    out[n] = 0;
    return true;
}

static void add(navigation_t *nav)
{
    package_t *p = nav->package;
    epub_contents_t *toc = p->toc;
    trim(nav->text);
    if (!*nav->text || !nav->link.size) return;
    if (toc->count == EPUB_TOC_LIMIT) {
        toc->truncated = true;
        return;
    }
    epub_span_t ref = nav->link;
    const char *hash = memchr(ref.data, '#', ref.size);
    char path[EPUB_PATH_CAPACITY];
    epub_section_t *entry = &toc->entries[toc->count];
    *entry = (epub_section_t){.nested = nav->level > 1};
    if (hash) {
        epub_span_t part = {hash+1, ref.size - (size_t)(hash+1-ref.data)};
        ref.size = hash-ref.data;
        if (!fragment(part, entry->fragment, sizeof(entry->fragment))) return;
        if (*entry->fragment) entry->offset = UINT32_MAX;
    }
    if (!ref.size) strcpy(path, nav->base);
    else if (epub_resolve_path(nav->base, ref, path) != ESP_OK) return;
    for (unsigned i = 0; i < p->count; ++i) {
        if (strcmp(path, p->files[i])) continue;
        entry->chapter = i;
        strcpy(entry->label, nav->text);
        ++toc->count;
        return;
    }
}

static esp_err_t navigation(const epub_xml_event_t *e, void *ctx)
{
    navigation_t *n = ctx;
    if (e->kind == EPUB_XML_TEXT || e->kind == EPUB_XML_CDATA) {
        if (n->label) append(n->text, sizeof(n->text), e);
        return ESP_OK;
    }
    bool start = e->kind == EPUB_XML_START;
    unsigned depth = e->depth + 1;
    if (!n->root) {
        if (!start) return ESP_OK;
        if (n->ncx ? epub_xml_name(e->name, "navMap") :
            epub_xml_name(e->name, "nav") && (token(epub_xml_attr(e, "epub:type"), "toc") ||
                                              token(epub_xml_attr(e, "role"), "doc-toc")))
            n->root = depth;
    } else if (!start && depth == n->root) {
        n->root = 0;
    } else if (!n->ncx) {
        if (epub_xml_name(e->name, "ol") || epub_xml_name(e->name, "ul")) {
            if (start) ++n->level;
            else if (n->level) --n->level;
        } else if (start && epub_xml_name(e->name, "a")) {
            n->label = depth;
            n->text[0] = 0;
            n->link = epub_xml_attr(e, "href");
        } else if (!start && n->label == depth) {
            add(n);
            n->label = 0;
        }
    } else if (epub_xml_name(e->name, "navPoint")) {
        // NCX puts a parent's label and content before any child navPoints.
        if (start) {
            ++n->level;
            n->point = depth;
            n->text[0] = 0;
        } else {
            if (n->level) --n->level;
            n->point = 0;
        }
    } else if (start && n->point && epub_xml_name(e->name, "navLabel")) {
        n->label = depth;
    } else if (!start && depth == n->label) {
        n->label = 0;
    } else if (start && n->point && epub_xml_name(e->name, "content")) {
        n->link = epub_xml_attr(e, "src");
        add(n);
        n->point = 0;
    }
    return ESP_OK;
}

static esp_err_t read_package(const char *path, epub_contents_t *toc, const char *target, unsigned *index)
{
    if (!path || !toc) return ESP_ERR_INVALID_ARG;
    memset(toc, 0, sizeof(*toc));
    FILE *file = fopen(path, "rb");
    if (!file) return ESP_FAIL;
    package_t *p = heap_caps_malloc(sizeof(*p), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) {
        fclose(file);
        return ESP_ERR_NO_MEM;
    }
    memset(p, 0, sizeof(*p));
    p->toc = toc;
    epub_zip_t zip;
    char *xml = NULL;
    size_t size;
    esp_err_t err = epub_zip_open(&zip, file);
    if (err == ESP_OK) err = epub_package_read(&zip, p->opf, &xml, &size);
    if (err == ESP_OK) err = epub_xml_parse(xml, size, spine, p);
    if (err == ESP_OK) err = epub_xml_parse(xml, size, manifest, p);
    free(xml);
    if (target) {
        if (err == ESP_OK) {
            err = ESP_ERR_NOT_FOUND;
            for (unsigned i = 0; i < p->count; ++i) {
                if (strcmp(target,p->files[i])) continue;
                *index = i;
                err = ESP_OK;
                break;
            }
        }
        free(p);
        fclose(file);
        return err;
    }
    trim(toc->title);
    if (err == ESP_OK) {
        for (unsigned i = 0; i < 2 && !toc->count; ++i) {
            const char *base = i ? p->ncx : p->nav;
            if (!*base || epub_zip_read(&zip, base, 512*1024, &xml, &size) != ESP_OK) continue;
            navigation_t nav = {.base = base, .package = p, .ncx = i != 0};
            if (epub_xml_parse(xml, size, navigation, &nav) != ESP_OK) toc->count = 0;
            free(xml);
        }
        if (!toc->count) {
            toc->numbered = true;
            for (unsigned i = 0; i < p->count; ++i) {
                if (!*p->files[i]) continue;
                epub_section_t *entry = &toc->entries[toc->count++];
                *entry = (epub_section_t){.chapter = i};
                snprintf(entry->label, sizeof(entry->label), "Section %u", i+1);
            }
        }
    }
    free(p);
    fclose(file);
    return err;
}

// Library scans only need the OPF. Never load a chapter or a navigation
// document just to show a title. The second pass resolves EPUB 2 cover IDs.
typedef struct {
    epub_metadata_t *metadata;
    char cover_id[128];
    epub_span_t cover;
    bool title, creator;
} summary_t;

static esp_err_t summary_event(const epub_xml_event_t *e, void *ctx)
{
    summary_t *s = ctx;
    epub_metadata_t *m = s->metadata;
    if (e->kind == EPUB_XML_TEXT || e->kind == EPUB_XML_CDATA) {
        if (s->title) append(m->title, sizeof(m->title), e);
        if (s->creator) append(m->author, sizeof(m->author), e);
    } else if (e->depth == 2 && epub_xml_name(e->parent, "metadata")) {
        bool start = e->kind == EPUB_XML_START;
        if (epub_xml_name(e->name, "title")) s->title = start && !*m->title;
        if (epub_xml_name(e->name, "creator")) s->creator = start && !*m->author;
        if (start && epub_xml_name(e->name, "meta") && epub_span_eq(epub_xml_attr(e, "name"), "cover")) {
            if (epub_xml_unescape(epub_xml_attr(e, "content"), s->cover_id, sizeof(s->cover_id)) != ESP_OK)
                *s->cover_id = 0;
        }
    } else if (e->depth == 2 && e->kind == EPUB_XML_START && epub_xml_name(e->name, "item") &&
               epub_xml_name(e->parent, "manifest") && token(epub_xml_attr(e, "properties"), "cover-image")) {
        s->cover = epub_xml_attr(e, "href");
    }
    return ESP_OK;
}

static esp_err_t legacy_cover(const epub_xml_event_t *e, void *ctx)
{
    summary_t *s = ctx;
    if (e->kind == EPUB_XML_START && e->depth == 2 && epub_xml_name(e->name, "item") &&
        epub_xml_name(e->parent, "manifest") && epub_span_eq(epub_xml_attr(e, "id"), s->cover_id))
        s->cover = epub_xml_attr(e, "href");
    return ESP_OK;
}

esp_err_t epub_metadata_read(const char *path, epub_metadata_t *metadata, char **image, size_t *bytes)
{
    if (!path || !metadata || (image && !bytes)) return ESP_ERR_INVALID_ARG;
    *metadata = (epub_metadata_t){0};
    if (image) { *image = NULL; *bytes = 0; }
    FILE *file = fopen(path, "rb");
    if (!file) return ESP_FAIL;
    char opf[EPUB_PATH_CAPACITY], cover[EPUB_PATH_CAPACITY], *xml = NULL;
    size_t size;
    epub_zip_t zip;
    summary_t summary = {.metadata = metadata};
    esp_err_t err = epub_zip_open(&zip, file);
    if (err == ESP_OK) err = epub_package_read(&zip, opf, &xml, &size);
    if (err == ESP_OK) err = epub_xml_parse(xml, size, summary_event, &summary);
    if (err == ESP_OK && !summary.cover.size && *summary.cover_id)
        err = epub_xml_parse(xml, size, legacy_cover, &summary);
    metadata->has_cover = err == ESP_OK && summary.cover.size &&
                          epub_resolve_path(opf, summary.cover, cover) == ESP_OK;
    free(xml);
    trim(metadata->title);
    trim(metadata->author);
    if (metadata->has_cover && image)
        err = epub_zip_read(&zip, cover, 2U * 1024 * 1024, image, bytes);
    fclose(file);
    return err;
}


esp_err_t epub_contents_load(const char *path, epub_contents_t *toc)
{
    return read_package(path, toc, NULL, NULL);
}

esp_err_t epub_resource_chapter(const char *book, const char *path, unsigned *index)
{
    epub_contents_t *toc = heap_caps_malloc(sizeof(*toc), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!toc) return ESP_ERR_NO_MEM;
    esp_err_t err = read_package(book, toc, path, index);
    free(toc);
    return err;
}
