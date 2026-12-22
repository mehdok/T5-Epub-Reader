#include "app_reader.h"
#include "library_manager.h"
#include "typography.h"
#include "rich_layout.h"
#include "epub_rich.h"
#include "esp_heap_caps.h"
#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "esp_timer.h"
#define START_STAGE() int64_t started = esp_timer_get_time()
#define END_STAGE(name) do { \
    int elapsed = (int)((esp_timer_get_time() - started)/1000); \
    if (elapsed >= 30) ESP_LOGI("perf", "%s_ms=%d", name, elapsed); \
} while (0)
#else
#define START_STAGE() ((void)0)
#define END_STAGE(name) ((void)0)
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHAPTER_BYTES (512U * 1024)
#define MAX_PAGES 8192
static char *text, *scratch;
static const char *book;
static unsigned chapter, page, last;
static uint32_t *starts;
static reading_orientation_t orientation;
static reading_style_t style = READING_DEFAULTS;
// Keep the original text anchor through repeated changes of page boundaries.
static uint32_t anchor_offset;
static epub_contents_t *contents;
static unsigned resolved_chapter = UINT32_MAX;
static location_t before_jump;
static bool staged;

// Plain text positions use less than 19 bits. Tag rich offsets so old
// chapter checkpoints can be translated once on their first rich open.
#define RICH_OFFSET UINT32_C(0x80000000)
static rich_document_t active, pending;
static bool show_header = true;
static location_t link_origin;
static bool has_origin, staging_link, returning;
static uint8_t *raster;
static const rich_resource_t *loaded;
static bool painted_image;
static void (*report_progress)(unsigned);

void app_reader_set_progress_callback(void (*callback)(unsigned percent))
{
    report_progress = callback;
}

static void clear_raster(void)
{
    free(raster);
    raster = NULL;
    loaded = NULL;
}

static rich_bitmap_t image_for(rich_resource_t *item, bool paint)
{
    START_STAGE();
    if (!paint) library_figure(book,item,false);
    else if (loaded != item) {
        clear_raster();
        raster = library_figure(book,item,true);
        if (raster) loaded = item;
    }
    if (paint && raster) painted_image = true;
    END_STAGE(paint ? "image" : "image_info");
    return (rich_bitmap_t){paint ? raster : NULL,item->width,item->height};
}

static size_t render(uint8_t *pixels, size_t start, const book_header_t *header)
{
    return layout_document_page(pixels,text,start,header,style,&active,image_for,orientation);
}

static void resolve_offsets(const rich_document_t *doc, unsigned index, epub_contents_t *toc)
{
    for (unsigned i = 0; toc && i < toc->count; ++i) {
        epub_section_t *entry = &toc->entries[i];
        if (entry->chapter != index || !*entry->fragment) continue;
        entry->offset = UINT32_MAX;
        for (unsigned j = 0; j < doc->anchor_count; ++j) {
            if (!strcmp(entry->fragment, doc->anchors[j].name)) {
                entry->offset = doc->anchors[j].offset;
                break;
            }
        }
    }
}

static esp_err_t read_pending(const char *path, unsigned index, epub_contents_t *toc)
{
    START_STAGE();
    epub_document_clear(&pending);
    if (library_chapter_load(path, index, scratch, CHAPTER_BYTES, &pending)) {
        resolve_offsets(&pending, index, toc);
#ifdef ESP_PLATFORM
        ESP_LOGI("perf", "chapter_cache=hit chapter=%u", index+1);
#endif
        END_STAGE("chapter");
        return ESP_OK;
    }
    esp_err_t err = epub_read_document(path,index,scratch,CHAPTER_BYTES,toc,&pending);
    if (err == ESP_OK && pending.anchors_complete && pending.length) {
        bool saved = library_chapter_save(path, index, scratch, &pending);
#ifdef ESP_PLATFORM
        ESP_LOGI("perf", "chapter_cache=%s chapter=%u", saved ? "stored" : "uncached", index+1);
#else
        (void)saved;
#endif
    }
    if (err == ESP_ERR_NO_MEM || err == ESP_ERR_INVALID_SIZE)
        err = epub_read_indexed(path,index,scratch,CHAPTER_BYTES,toc);
    END_STAGE("chapter");
    return err;
}

static void exchange_buffers(void)
{
    clear_raster();
    rich_document_t tmp = active;
    active = pending;
    pending = tmp;
    char *old = text;
    text = scratch;
    scratch = old;
}

esp_err_t app_reader_init(void)
{
    text = heap_caps_malloc(CHAPTER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    scratch = heap_caps_malloc(CHAPTER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    starts = heap_caps_malloc((MAX_PAGES + 1) * sizeof(*starts), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return text && scratch && starts ? ESP_OK : ESP_ERR_NO_MEM;
}

static void paginate(uint32_t anchor)
{
    START_STAGE();
    size_t length = strlen(text);
    size_t goal = anchor < length ? anchor : length;
    unsigned milestone = 0;
    starts[0] = 0;
    last = page = 0;
    while (text[starts[last]] && starts[last] < anchor && last < MAX_PAGES - 1) {
        size_t next = render(NULL, starts[last], NULL);
        if (next <= starts[last] || !text[next]) break;
        starts[++last] = next;
        if (next <= anchor) page = last;
        if (report_progress && goal && next < goal) {
            unsigned percent = next * 100 / goal;
            if (percent >= milestone) {
                report_progress(percent);
                milestone = percent + 5;
            }
        }
    }
    // Backward chapter crossings use UINT32_MAX to request the last page.
    anchor_offset = anchor != UINT32_MAX && anchor < length ? anchor : starts[page];
    END_STAGE("paginate");
}

void app_reader_set_header(bool enabled)
{
    show_header = enabled;
}

void app_reader_reflow(const reading_style_t choices, reading_orientation_t direction)
{
    bool rewrap = (orientation == PORTRAIT) != (direction == PORTRAIT) ||
                  style[TYPE_FACE] != choices[TYPE_FACE] || style[TYPE_SIZE] != choices[TYPE_SIZE] ||
                  style[TYPE_LEADING] != choices[TYPE_LEADING] || style[TYPE_MARGIN] != choices[TYPE_MARGIN];
    memcpy(style, choices, sizeof(style));
    orientation = direction;
    if (rewrap) paginate(anchor_offset);
}

// Stage into a second buffer so a failed chapter change preserves the current page.
static esp_err_t load(const char *path, unsigned index, int direction, uint32_t anchor)
{
    for (unsigned skipped = 0; skipped < 64; ++skipped) {
        esp_err_t err = read_pending(path, index, NULL);
        if (err != ESP_OK) return err;
        if (*scratch) {
            exchange_buffers();
            epub_document_clear(&pending);
            if (anchor != UINT32_MAX && (anchor & RICH_OFFSET)) anchor &= ~RICH_OFFSET;
            else if (anchor && anchor != UINT32_MAX && active.count &&
                     epub_read_chapter(path,index,scratch,CHAPTER_BYTES) == ESP_OK) {
                // Both streams contain the same non-whitespace UTF-8 bytes.
                // New indentation, cell and image markers do not count.
                unsigned bytes = 0;
                for (unsigned i = 0; i < anchor && scratch[i]; ++i)
                    if ((uint8_t)scratch[i] > ' ') ++bytes;
                anchor = 0;
                while (text[anchor] && (bytes || (uint8_t)text[anchor] <= ' ')) {
                    if ((uint8_t)text[anchor] > ' ') --bytes;
                    ++anchor;
                }
            }
            book = path;
            chapter = index;
            paginate(anchor);
            return ESP_OK;
        }
        if (direction < 0 && !index) break;
        index += direction;
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t app_reader_open(const char *path, location_t pos, const reading_style_t choices, reading_orientation_t direction)
{
    reading_orientation_t previous_direction = orientation;
    orientation = direction;
    reading_style_t previous;
    memcpy(previous, style, sizeof(style));
    memcpy(style, choices, sizeof(style));
    esp_err_t err = load(path, pos.chapter, 1, pos.offset);
    if (err == ESP_ERR_NOT_FOUND && pos.chapter) err = load(path, 0, 1, 0);
    if (err != ESP_OK) {
        orientation = previous_direction;
        memcpy(style, previous, sizeof(style));
    } else {
        has_origin = false;
        app_reader_release_contents();
    }
    return err;
}

location_t app_reader_position(void)
{
    return (location_t){chapter, anchor_offset | (active.count && anchor_offset ? RICH_OFFSET : 0)};
}

bool app_reader_has_page(int relative)
{
    if (relative < 0) return page > 0;
    if (!relative || page < last) return true;
    if (last == MAX_PAGES - 1) return false;
    size_t next = render(NULL, starts[page], NULL);
    if (next <= starts[page] || !text[next]) return false;
    starts[++last] = next;
    return true;
}

esp_err_t app_reader_turn(int direction)
{
    if (app_reader_has_page(direction)) {
        page += direction;
        anchor_offset = starts[page];
        return ESP_OK;
    }
    if (direction < 0 && chapter == 0) return ESP_ERR_NOT_FOUND;
    if (direction > 0 && page == MAX_PAGES - 1) return ESP_ERR_INVALID_SIZE;
    return load(book, chapter + direction, direction, direction < 0 ? UINT32_MAX : 0);
}

static const epub_contents_t *load_contents(void)
{
    if (!contents) {
        contents = heap_caps_malloc(sizeof(*contents), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!contents || library_contents_load(book, contents) != ESP_OK) {
            app_reader_release_contents();
            return NULL;
        }
    }
    return contents;
}

bool app_reader_render(uint8_t *pixels, int relative)
{
    painted_image = false;
    unsigned target = page + relative;
    char label[48];
    if (show_header)
        snprintf(label, sizeof(label), "Chapter %u    Page %u", chapter+1, target+1);
    render(pixels, starts[target], show_header ? &(book_header_t){.progress = label} : NULL);
    return painted_image;
}

// Borrow the current chapter without advancing pagination or marking progress.
const char *app_reader_sample(void)
{
    return text + starts[page];
}

unsigned app_reader_page_number(void)
{
    return page + 1;
}

void app_reader_release_contents(void)
{
    free(contents);
    contents = NULL;
    resolved_chapter = UINT32_MAX;
}

const epub_contents_t *app_reader_contents(void)
{
    if (!load_contents()) return NULL;
    // Resolve fragments only when the user requests the table of contents.
    if (resolved_chapter != chapter && !staged) {
        if (active.anchors_complete) {
            resolve_offsets(&active, chapter, contents);
            resolved_chapter = chapter;
            return contents;
        }
        for (unsigned i = 0; i < contents->count; ++i) {
            const epub_section_t *entry = &contents->entries[i];
            if (entry->chapter == chapter && *entry->fragment) {
                if (read_pending(book, chapter, contents) != ESP_OK)
                    return contents;
                epub_document_clear(&pending);
                break;
            }
        }
        resolved_chapter = chapter;
    }
    return contents;
}

int app_reader_section(void)
{
    int best = -1;
    if (!contents) return best;
    for (unsigned i = 0; i < contents->count; ++i) {
        const epub_section_t *entry = &contents->entries[i];
        if (entry->chapter == chapter && entry->offset <= anchor_offset &&
            (best < 0 || entry->offset > contents->entries[best].offset)) best = (int)i;
    }
    return best;
}

static void swap_chapter(location_t destination)
{
    exchange_buffers();
    chapter = destination.chapter;
    paginate(destination.offset);
}

esp_err_t app_reader_stage_section(unsigned index)
{
    if (!contents || staged || index >= contents->count) return ESP_ERR_NOT_FOUND;
    const epub_section_t *entry = &contents->entries[index];
    esp_err_t err = read_pending(book, entry->chapter, contents);
    if (err != ESP_OK) return err;
    if (entry->offset >= strlen(scratch)) {
        epub_document_clear(&pending);
        return ESP_ERR_NOT_FOUND;
    }
    before_jump = (location_t){chapter,anchor_offset};
    staged = true;
    swap_chapter((location_t){entry->chapter, entry->offset});
    if (page == MAX_PAGES - 1 &&
        render(NULL, starts[page], NULL) <= entry->offset) {
        app_reader_finish_section(false);
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

void app_reader_finish_section(bool displayed)
{
    if (!staged) return;
    if (!displayed) swap_chapter(before_jump);
    if (displayed && staging_link) {
        has_origin = !returning;
        link_origin = before_jump;
    }
    epub_document_clear(&pending);
    resolved_chapter = staging_link ? UINT32_MAX : chapter;
    staging_link = returning = staged = false;
}

static unsigned page_end(void)
{
    return app_reader_has_page(1) ? starts[page+1] : active.length;
}

static bool on_page(const rich_resource_t *item, unsigned end)
{
    return item->start < end && item->end > starts[page] && item->start < item->end;
}

static rich_resource_t *page_resource(unsigned index)
{
    unsigned end = page_end();
    for (unsigned i = 0; i < active.resource_count; ++i) {
        rich_resource_t *item = &active.resources[i];
        if (on_page(item,end) && !index--) return item;
    }
    return NULL;
}

unsigned app_reader_item_count(void)
{
    unsigned count = has_origin, end = page_end();
    for (unsigned i = 0; i < active.resource_count; ++i)
        if (on_page(&active.resources[i],end)) ++count;
    return count;
}

bool app_reader_item(unsigned index, char *label, size_t capacity)
{
    if (has_origin && !index) {
        snprintf(label,capacity,"Return from link");
        return false;
    }
    rich_resource_t *item = page_resource(index-has_origin);
    if (!item) { *label = 0; return false; }
    unsigned start = item->start+item->image;
    const char *name = strrchr(item->path,'/');
    int bytes = item->end-start;
    snprintf(label,capacity,"%s  %.*s",item->image ? "Image" : "Link",
             bytes ? bytes : 512,bytes ? text+start : name ? name+1 : item->path);
    return item->image;
}

bool app_reader_figure(unsigned index, uint8_t *pixels, unsigned zoom)
{
    rich_resource_t *item = page_resource(index-has_origin);
    if (!item || !item->image) return false;
    rich_bitmap_t image = image_for(item,true);
    if (!image.pixels) return false;
    layout_figure_view(pixels,image,zoom ? zoom-1 : 0,zoom ? 4 : 1,orientation,show_header ? BATTERY_BARS : BATTERY_HIDDEN);
    return true;
}

esp_err_t app_reader_stage_link(unsigned index)
{
    if (staged) return ESP_FAIL;
    location_t dest = link_origin;
    bool back = has_origin && !index;
    rich_resource_t *item = back ? NULL : page_resource(index-has_origin);
    if (!back) {
        if (!item || item->image) return ESP_ERR_NOT_FOUND;
        unsigned target;
        esp_err_t err = epub_resource_chapter(book,item->path,&target);
        if (err != ESP_OK) return err;
        dest = (location_t){target,0};
    }
    epub_contents_t *target = NULL;
    if (item && item->fragment) {
        if (strlen(item->fragment) >= sizeof(target->entries[0].fragment)) return ESP_ERR_NOT_FOUND;
        target = heap_caps_malloc(sizeof(*target),MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!target) return ESP_ERR_NO_MEM;
        target->count = 1;
        target->entries[0].chapter = dest.chapter;
        strcpy(target->entries[0].fragment,item->fragment);
    }
    esp_err_t err = read_pending(book,dest.chapter,target);
    if (target) {
        if (err == ESP_OK) dest.offset = target->entries[0].offset;
        free(target);
    }
    if (err != ESP_OK) return err;
    if (dest.offset >= strlen(scratch)) {
        epub_document_clear(&pending);
        return ESP_ERR_NOT_FOUND;
    }
    before_jump = (location_t){chapter,anchor_offset};
    staged = staging_link = true;
    returning = back;
    swap_chapter(dest);
    if (page == MAX_PAGES-1 && render(NULL,starts[page],NULL) <= dest.offset) {
        app_reader_finish_section(false);
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

// Called after the book has closed, once its page and progress have been saved.
void app_reader_close(void)
{
    show_header = true;
    app_reader_release_contents();
    clear_raster();
    epub_document_clear(&active);
    epub_document_clear(&pending);
    has_origin = false;
}
