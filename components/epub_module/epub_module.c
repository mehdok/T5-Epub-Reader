#include "epub_module.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "epub_package.h"
#include "rich_builder.h"

#define CONTAINER_LIMIT (64U * 1024)
#define PACKAGE_LIMIT (512U * 1024)
#define CHAPTER_LIMIT (2U * 1024 * 1024)
#define PACKAGE_MEDIA_TYPE "application/oebps-package+xml"
#define XHTML_MEDIA_TYPE "application/xhtml+xml"

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

esp_err_t epub_resolve_path(const char *base, epub_span_t reference, char *out)
{
    char raw[EPUB_PATH_CAPACITY];
    esp_err_t err = epub_xml_unescape(reference, raw, sizeof(raw));
    if (err != ESP_OK) {
        return err;
    }
    char *end = strpbrk(raw, "?#");
    if (end) {
        if (*end == '?') {
            return ESP_ERR_NOT_SUPPORTED;
        }
        *end = '\0';
    }

    char *decoded = raw;
    for (const char *p = raw; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c == '%') {
            if (!p[1] || !p[2]) {
                return ESP_ERR_INVALID_RESPONSE;
            }
            int high = hex_digit(p[1]);
            int low = hex_digit(p[2]);
            if (high < 0 || low < 0) {
                return ESP_ERR_INVALID_RESPONSE;
            }
            c = (unsigned char)((high << 4) | low);
            p += 2;
        }
        if (c < 0x20 || c == 0x7f || c == '\\' || c == ':') {
            return ESP_ERR_INVALID_RESPONSE;
        }
        *decoded++ = (char)c;
    }
    *decoded = '\0';
    if (!raw[0] || raw[0] == '/' || decoded[-1] == '/') {
        return ESP_ERR_INVALID_RESPONSE;
    }

    const char *separator = strrchr(base, '/');
    size_t written = separator ? (size_t)(separator + 1 - base) : 0;
    memcpy(out, base, written);
    for (const char *p = raw; *p;) {
        const char *slash = strchr(p, '/');
        size_t length = slash ? (size_t)(slash - p) : strlen(p);
        epub_span_t part = { p, length };

        if (!length || epub_span_eq(part, ".")) {
            if (!slash) {
                return ESP_ERR_INVALID_RESPONSE;
            }
        } else if (epub_span_eq(part, "..")) {
            if (!written || !slash) {
                return ESP_ERR_INVALID_RESPONSE;
            }
            --written;
            while (written && out[written - 1] != '/') {
                --written;
            }
        } else {
            if (length + (slash != NULL) >= EPUB_PATH_CAPACITY - written) {
                return ESP_ERR_INVALID_SIZE;
            }
            memcpy(out + written, p, length);
            written += length;
            if (slash) {
                out[written++] = '/';
            }
        }
        p += length + (slash != NULL);
    }
    out[written] = '\0';
    return ESP_OK;
}

typedef struct {
    epub_span_t package;
    bool valid_root;
} container_t;

static esp_err_t find_rootfile(const epub_xml_event_t *event, void *context)
{
    container_t *container = context;
    if (event->kind != EPUB_XML_START) {
        return ESP_OK;
    }
    if (!event->depth) {
        container->valid_root = epub_xml_name(event->name, "container");
    } else if (container->valid_root && event->depth == 2 &&
               epub_xml_name(event->parent, "rootfiles") &&
               epub_xml_name(event->name, "rootfile") && !container->package.size) {
        epub_span_t type = epub_xml_attr(event, "media-type");
        if (!type.size || epub_span_eq(type, PACKAGE_MEDIA_TYPE)) {
            container->package = epub_xml_attr(event, "full-path");
        }
    }
    return ESP_OK;
}

typedef struct {
    unsigned index;
    epub_span_t idref;
    bool valid_root;
    bool found_spine;
} spine_t;

static esp_err_t find_spine_item(const epub_xml_event_t *event, void *context)
{
    spine_t *spine = context;
    if (event->kind != EPUB_XML_START) {
        return ESP_OK;
    }
    if (!event->depth) {
        spine->valid_root = epub_xml_name(event->name, "package");
    } else if (spine->valid_root && event->depth == 1 && epub_xml_name(event->name, "spine")) {
        spine->found_spine = true;
    } else if (spine->found_spine && event->depth == 2 &&
               epub_xml_name(event->parent, "spine") && epub_xml_name(event->name, "itemref")) {
        epub_span_t idref = epub_xml_attr(event, "idref");
        if (!idref.size) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        if (!spine->idref.size && !epub_span_eq(epub_xml_attr(event, "linear"), "no")) {
            if (spine->index) {
                --spine->index;
            } else {
                spine->idref = idref;
            }
        }
    }
    return ESP_OK;
}

typedef struct {
    char id[EPUB_PATH_CAPACITY];
    epub_span_t href;
    epub_span_t media_type;
} manifest_t;

static esp_err_t find_manifest_item(const epub_xml_event_t *event, void *context)
{
    manifest_t *manifest = context;
    if (event->kind != EPUB_XML_START || event->depth != 2 ||
        !epub_xml_name(event->parent, "manifest") || !epub_xml_name(event->name, "item")) {
        return ESP_OK;
    }

    epub_span_t id = epub_xml_attr(event, "id");
    char decoded[EPUB_PATH_CAPACITY];
    if (id.size && memchr(id.data, '&', id.size)) {
        esp_err_t result = epub_xml_unescape(id, decoded, sizeof(decoded));
        if (result != ESP_OK) {
            return result;
        }
        id = (epub_span_t){ decoded, strlen(decoded) };
    }
    if (epub_span_eq(id, manifest->id)) {
        if (manifest->href.size) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        manifest->href = epub_xml_attr(event, "href");
        manifest->media_type = epub_xml_attr(event, "media-type");
        if (!manifest->href.size || !manifest->media_type.size) {
            return ESP_ERR_INVALID_RESPONSE;
        }
    }
    return ESP_OK;
}

esp_err_t epub_package_read(epub_zip_t *zip, char *package_path, char **package, size_t *length)
{
    char *xml = NULL;
    size_t size;
    esp_err_t result = epub_zip_read(zip, "META-INF/container.xml", CONTAINER_LIMIT, &xml, &size);
    if (result != ESP_OK) {
        return result;
    }

    container_t container = {0};
    result = epub_xml_parse(xml, size, find_rootfile, &container);
    if (result == ESP_OK) {
        result = container.package.size ? epub_resolve_path("", container.package, package_path)
                                        : ESP_ERR_INVALID_RESPONSE;
    }
    free(xml);
    if (result != ESP_OK) {
        return result;
    }

    return epub_zip_read(zip, package_path, PACKAGE_LIMIT, package, length);
}

static esp_err_t find_chapter(epub_zip_t *zip, unsigned index, char *chapter_path)
{
    char *xml, package_path[EPUB_PATH_CAPACITY];
    size_t size;
    esp_err_t result = epub_package_read(zip, package_path, &xml, &size);
    if (result != ESP_OK) return result;
    spine_t spine = { .index = index };
    result = epub_xml_parse(xml, size, find_spine_item, &spine);
    if (result == ESP_OK && !spine.found_spine) {
        result = ESP_ERR_INVALID_RESPONSE;
    }
    if (result == ESP_OK && !spine.idref.size) {
        result = ESP_ERR_NOT_FOUND;
    }
    manifest_t manifest = {0};
    if (result == ESP_OK) {
        result = epub_xml_unescape(spine.idref, manifest.id, sizeof(manifest.id));
    }
    if (result == ESP_OK) {
        result = epub_xml_parse(xml, size, find_manifest_item, &manifest);
    }
    if (result == ESP_OK) {
        if (!manifest.href.size) {
            result = ESP_ERR_INVALID_RESPONSE;
        } else if (!epub_span_eq(manifest.media_type, XHTML_MEDIA_TYPE)) {
            result = ESP_ERR_NOT_SUPPORTED;
        } else {
            result = epub_resolve_path(package_path, manifest.href, chapter_path);
        }
    }
    free(xml);
    return result;
}

typedef struct {
    char *output;
    size_t capacity;
    size_t used;
    epub_contents_t *contents;
    unsigned index;
    unsigned body_depth;
    unsigned skip_depth;
    rich_builder_t *rich;
    bool first_cell;
    char separator;
    bool valid_root;
    bool found_body;
} chapter_text_t;

static bool block_element(epub_span_t name)
{
    static const char *const blocks[] = {
        "address", "article", "aside", "blockquote", "dd", "div", "dl", "dt",
        "figcaption", "figure", "footer", "h1", "h2", "h3", "h4", "h5", "h6",
        "header", "hr", "li", "main", "nav", "ol", "p", "pre", "section",
        "table", "tr", "ul",
    };
    for (size_t index = 0; index < sizeof(blocks) / sizeof(blocks[0]); ++index) {
        if (epub_xml_name(name, blocks[index])) {
            return true;
        }
    }
    return false;
}

static void text_separator(chapter_text_t *chapter, char separator)
{
    if (chapter->used && chapter->separator != '\n') {
        chapter->separator = separator;
    }
}

static esp_err_t append_text(chapter_text_t *chapter, epub_span_t text, bool entities)
{
    for (size_t offset = 0; offset < text.size;) {
        char decoded[4];
        const char *bytes = text.data + offset;
        size_t used = 1;
        size_t written = 1;
        if (entities && *bytes == '&') {
            epub_span_t rest = { bytes, text.size - offset };
            size_t consumed = epub_xml_entity(rest, decoded, &written);
            if (consumed) {
                bytes = decoded;
                used = consumed;
            }
        }
        offset += used;
        if (written == 1 && rich_pre(chapter->rich) && *bytes == '\r') {
            if (offset < text.size && text.data[offset] == '\n') ++offset;
            bytes = "\n";
        } else if (written == 1 && !rich_pre(chapter->rich) && epub_xml_space(*bytes)) {
            text_separator(chapter, ' ');
            continue;
        }
        if (written + (chapter->separator != '\0') >= chapter->capacity - chapter->used) {
            return ESP_ERR_INVALID_SIZE;
        }
        if (chapter->separator) {
            chapter->output[chapter->used++] = chapter->separator;
            chapter->separator = '\0';
        }
        if (chapter->rich && !rich_mark(chapter->rich, chapter->used)) return ESP_ERR_NO_MEM;
        memcpy(chapter->output + chapter->used, bytes, written);
        chapter->used += written;
    }
    return ESP_OK;
}

// A block break or space may still be pending. Record the byte boundary
// now and advance past the actual separator once normalization is complete.
static void capture_anchor(chapter_text_t *chapter, const epub_xml_event_t *event)
{
    if (!chapter->contents && !chapter->rich) return;
    epub_span_t id = epub_xml_attr(event, "id");
    if (!id.size) id = epub_xml_attr(event, "xml:id");
    if (!id.size && epub_xml_name(event->name, "a")) id = epub_xml_attr(event, "name");
    char decoded[96];
    if (!id.size || epub_xml_unescape(id, decoded, sizeof(decoded)) != ESP_OK) return;
    if (chapter->rich) rich_anchor(chapter->rich, decoded, chapter->used);
    if (!chapter->contents) return;
    for (unsigned i = 0; i < chapter->contents->count; ++i) {
        epub_section_t *entry = &chapter->contents->entries[i];
        if (entry->chapter == chapter->index && entry->offset == UINT32_MAX &&
            !strcmp(entry->fragment, decoded)) entry->offset = chapter->used;
    }
}

static esp_err_t collect_text(const epub_xml_event_t *event, void *context)
{
    chapter_text_t *chapter = context;
    if (event->kind == EPUB_XML_START && !event->depth) {
        chapter->valid_root = epub_xml_name(event->name, "html");
    }
    if (chapter->valid_root && event->depth == 1 && epub_xml_name(event->name, "body")) {
        if (event->kind == EPUB_XML_START) {
            if (chapter->found_body) {
                return ESP_ERR_INVALID_RESPONSE;
            }
            capture_anchor(chapter, event);
            chapter->found_body = true;
            chapter->body_depth = event->depth;
        } else if (event->kind == EPUB_XML_END) {
            chapter->body_depth = 0;
        }
        return ESP_OK;
    }
    if (!chapter->body_depth) {
        if (chapter->rich && !chapter->found_body) rich_head(chapter->rich,event);
        return ESP_OK;
    }
    if (chapter->skip_depth) {
        if (event->kind == EPUB_XML_END && event->depth == chapter->skip_depth) {
            chapter->skip_depth = 0;
        }
        return ESP_OK;
    }
    if (event->kind == EPUB_XML_TEXT || event->kind == EPUB_XML_CDATA) {
        return append_text(chapter, event->text, event->kind == EPUB_XML_TEXT);
    }
    if (event->kind == EPUB_XML_START &&
        (epub_xml_name(event->name, "script") || epub_xml_name(event->name, "style") ||
         epub_xml_name(event->name, "svg") || epub_xml_attr(event, "hidden").data)) {
        chapter->skip_depth = event->depth;
        return ESP_OK;
    }
    if (event->kind == EPUB_XML_START) capture_anchor(chapter, event);
    if (chapter->rich) {
        rich_element(chapter->rich, event, chapter->used);
        if (event->kind == EPUB_XML_START) {
            if (epub_xml_name(event->name,"hr") || epub_xml_name(event->name,"img")) {
                text_separator(chapter, '\n');
                esp_err_t err = append_text(chapter, (epub_span_t){"\x1e",1}, false);
                if (err == ESP_OK && epub_xml_name(event->name,"img"))
                    err = append_text(chapter, epub_xml_attr(event,"alt"), true);
                text_separator(chapter, '\n');
                return err;
            }
            if (epub_xml_name(event->name,"tr")) chapter->first_cell = true;
            if (epub_xml_name(event->name,"td") || epub_xml_name(event->name,"th")) {
                text_separator(chapter, '\n');
                const char *marker = chapter->first_cell ? "\x1b" : "\x1c";
                chapter->first_cell = false;
                return append_text(chapter, (epub_span_t){marker,1}, false);
            }
            if (rich_pre(chapter->rich) && epub_xml_name(event->name,"br"))
                return append_text(chapter,(epub_span_t){"\n",1},false);
        }
    }
    if (block_element(event->name) ||
        (event->kind == EPUB_XML_START && epub_xml_name(event->name, "br"))) {
        text_separator(chapter, '\n');
    } else if (epub_xml_name(event->name, "td") || epub_xml_name(event->name, "th")) {
        text_separator(chapter, ' ');
    } else if (event->kind == EPUB_XML_START && epub_xml_name(event->name, "img")) {
        epub_span_t alt = epub_xml_attr(event, "alt");
        if (alt.size) {
            text_separator(chapter, ' ');
            esp_err_t result = append_text(chapter, alt, true);
            text_separator(chapter, ' ');
            return result;
        }
    }
    return ESP_OK;
}

esp_err_t epub_read_chapter(const char *path, unsigned index, char *out, size_t capacity)
{
    return epub_read_indexed(path, index, out, capacity, NULL);
}

esp_err_t epub_read_indexed(const char *path, unsigned index, char *out, size_t capacity,
                            epub_contents_t *contents)
{
    return epub_read_document(path, index, out, capacity, contents, NULL);
}

esp_err_t epub_read_document(const char *path, unsigned index, char *out, size_t capacity,
                             epub_contents_t *contents, rich_document_t *doc)
{
    if (doc) epub_document_clear(doc);
    if (!out || !capacity) {
        return ESP_ERR_INVALID_ARG;
    }
    out[0] = '\0';
    if (!path || !path[0]) {
        return ESP_ERR_INVALID_ARG;
    }

    FILE *file = fopen(path, "rb");
    if (!file) {
        return ESP_FAIL;
    }

    for (unsigned i = 0; contents && i < contents->count; ++i) {
        epub_section_t *entry = &contents->entries[i];
        if (entry->chapter == index && *entry->fragment) entry->offset = UINT32_MAX;
    }
    epub_zip_t zip;
    esp_err_t result = epub_zip_open(&zip, file);
    char chapter_path[EPUB_PATH_CAPACITY];
    if (result == ESP_OK) {
        result = find_chapter(&zip, index, chapter_path);
    }
    if (result == ESP_OK) {
        char *xml;
        size_t size;
        result = epub_zip_read(&zip, chapter_path, CHAPTER_LIMIT, &xml, &size);
        if (result == ESP_OK) {
            chapter_text_t chapter = { .output = out, .capacity = capacity,
                                       .contents = contents, .index = index };
            if (doc) chapter.rich = rich_begin(doc,&zip,chapter_path);
            result = doc && !chapter.rich ? ESP_ERR_NO_MEM :
                epub_xml_parse(xml, size, collect_text, &chapter);
            free(chapter.rich);
            if (doc) doc->length = chapter.used;
            if (result == ESP_OK && !chapter.found_body) {
                result = ESP_ERR_INVALID_RESPONSE;
            }
            out[result == ESP_OK ? chapter.used : 0] = '\0';
            free(xml);
        }
    }
    for (unsigned i = 0; contents && i < contents->count; ++i) {
        epub_section_t *entry = &contents->entries[i];
        if (entry->chapter != index || !*entry->fragment || entry->offset == UINT32_MAX) continue;
        if (result != ESP_OK) {
            entry->offset = UINT32_MAX;
            continue;
        }
        while (epub_xml_space(out[entry->offset])) ++entry->offset;
        if (!out[entry->offset]) entry->offset = UINT32_MAX;
    }
    fclose(file);
    if (doc && result != ESP_OK) epub_document_clear(doc);
    if (doc) {
        for (unsigned i = 0; i < doc->anchor_count; ++i) {
            uint32_t *offset = &doc->anchors[i].offset;
            while (epub_xml_space(out[*offset])) ++*offset;
            if (!out[*offset]) *offset = UINT32_MAX;
        }
    }
    return result;
}
