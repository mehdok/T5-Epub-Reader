#include "app_reader.h"
#include "count_worker.h"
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
static header_preferences_t header;
static page_index_t *counts;
static uint32_t count_layout;
static bool counting_document, count_failed, count_dirty;
static location_t link_origin;
static bool has_origin, staging_link, returning;
static uint8_t *raster;
static const rich_resource_t *loaded;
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
    END_STAGE(paint ? "image" : "image_info");
    return (rich_bitmap_t){paint ? raster : NULL,item->width,item->height};
}

static size_t render(uint8_t *pixels, size_t start, const book_header_t *header)
{
    return layout_document_page(pixels,text,start,header,style,&active,image_for,orientation);
}

static esp_err_t read_pending(const char *path, unsigned index, epub_contents_t *toc)
{
    START_STAGE();
    count_worker_drain();
    counting_document = false; // Foreground navigation takes priority over an idle scan.
    esp_err_t err = epub_read_document(path,index,scratch,CHAPTER_BYTES,toc,&pending);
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

void app_reader_flush_counts(void)
{
    // Called before sleep, closing the book or changing the indexed layout.
    count_worker_drain();
    if (counts && count_dirty && library_pages_save(book, count_layout, counts))
        count_dirty = false;
}

static void release_counts(void)
{
    if (!staged) epub_document_clear(&pending);
    counting_document = count_failed = count_dirty = false;
    free(counts);
    counts = NULL;
}

void app_reader_set_header(header_preferences_t preferences)
{
    header = preferences;
    bool needed = header.progress == PROGRESS_PAGES || header.progress == PROGRESS_PERCENT;
    // Ink and weight change pixels only. Left and right have identical page breaks.
    uint32_t layout = (orientation != PORTRAIT) | (style[TYPE_FACE] << 1) | (style[TYPE_SIZE] << 5) |
                      (style[TYPE_LEADING] << 8) | (style[TYPE_MARGIN] << 11);
    if (counts && needed && layout == count_layout && !count_failed) return;
    app_reader_flush_counts();
    release_counts();
    if (!needed) return;
    count_layout = layout;
    counts = heap_caps_malloc(sizeof(*counts), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (counts) library_pages_load(book, layout, counts);
#ifdef ESP_PLATFORM
    if (!counts) ESP_LOGW("pagination", "Cannot allocate page index");
    else ESP_LOGI("pagination", "layout=%u documents=%u complete=%u", (unsigned)layout,
                  (unsigned)counts->count, (unsigned)counts->complete);
#endif
}

bool app_reader_counting(void)
{
    return counts && !counts->complete && !staged && !count_failed;
}

// Keep the visible document and its page boundaries intact. The coordinator
// lends the worker the staging buffer. If navigation reclaims it,
// reload the document at the last measured page on the next idle slice.
bool app_reader_count_step(void)
{
    if (!app_reader_counting()) return false;
    unsigned i = counts->count;
    esp_err_t err = ESP_OK;
    if (!counting_document) {
        if (!count_worker_poll(book, i, scratch, CHAPTER_BYTES, &pending, &err)) return false;
        if (err == ESP_ERR_NO_MEM && raster) {
            // The displayed page already owns its pixels. Release the decoded
            // figure before retrying a large chapter on the S3.
            clear_raster();
            return false;
        }
        if (err == ESP_ERR_NOT_FOUND && i > chapter && !counts->offset && counts->ends[i-1]) {
            counts->complete = 1;
            count_dirty = true;
            app_reader_flush_counts();
            return true;
        }
        if (err != ESP_OK || i >= PAGE_INDEX_LIMIT || counts->offset > strlen(scratch)) goto failed;
        counting_document = true;
        return false;
    }
    for (unsigned n = 0; n < 2 && scratch[counts->offset]; ++n) {
        size_t next = layout_document_page(NULL, scratch, counts->offset, NULL, style,
                                           &pending, image_for, orientation);
        if (next <= counts->offset || next >= CHAPTER_BYTES || counts->pages >= MAX_PAGES) goto failed;
        counts->offset = next;
        ++counts->pages;
        count_dirty = true;
    }
    if (!scratch[counts->offset]) {
        counts->ends[i] = (i ? counts->ends[i-1] : 0) + counts->pages;
        ++counts->count;
        counts->pages = counts->offset = 0;
        count_dirty = true;
        epub_document_clear(&pending);
        counting_document = false;
        if (!(counts->count % 16)) app_reader_flush_counts();
    }
    return false;

failed:
    epub_document_clear(&pending);
    counting_document = false;
    count_failed = true;
#ifdef ESP_PLATFORM
    ESP_LOGW("pagination", "Stopped at document %u, offset %u: %s", i+1, (unsigned)counts->offset,
             err == ESP_OK ? "invalid page boundary or limit" : esp_err_to_name(err));
#endif
    return true;
}

bool app_reader_progress(int relative, unsigned *current, unsigned *total)
{
    if (!counts || !counts->complete || chapter >= counts->count) return false;
    unsigned previous = chapter ? counts->ends[chapter-1] : 0;
    unsigned target = page + relative;
    if (target >= counts->ends[chapter] - previous) return false;
    *current = previous + target + 1;
    *total = counts->ends[counts->count-1];
    return true;
}

void app_reader_reflow(const reading_style_t choices, reading_orientation_t direction)
{
    bool rewrap = (orientation == PORTRAIT) != (direction == PORTRAIT) ||
                  style[TYPE_FACE] != choices[TYPE_FACE] || style[TYPE_SIZE] != choices[TYPE_SIZE] ||
                  style[TYPE_LEADING] != choices[TYPE_LEADING] || style[TYPE_MARGIN] != choices[TYPE_MARGIN];
    memcpy(style, choices, sizeof(style));
    orientation = direction;
    if (rewrap) {
        paginate(anchor_offset);
        app_reader_set_header(header);
    }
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
    app_reader_flush_counts();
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
        release_counts();
        app_reader_set_header(header);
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

static void chapter_title(char *title, size_t capacity)
{
    for (unsigned i = 0; i < active.count; ++i) {
        if (!active.runs[i].style.heading) continue;
        const char *start = text + active.runs[i].start;
        size_t n = strcspn(start, "\r\n");
        if (!n) continue;
        if (n >= capacity) {
            n = capacity-1;
            while (n && ((unsigned char)start[n] & 0xc0) == 0x80) --n;
        }
        memcpy(title, start, n);
        title[n] = 0;
        return;
    }
    // Read only the labels. Resolving anchors would overwrite the staging buffer.
    const epub_contents_t *toc = load_contents();
    if (toc && !toc->numbered) {
        for (unsigned i = 0; i < toc->count; ++i) {
            const epub_section_t *entry = &toc->entries[i];
            if (entry->chapter == chapter && *entry->label) {
                snprintf(title, capacity, "%s", entry->label);
                return;
            }
        }
    }
    snprintf(title, capacity, "Chapter %u", chapter+1);
}

void app_reader_render(uint8_t *pixels, int relative)
{
    unsigned target = page + relative;
    char progress[48] = "", title[160] = "";
    if (header.title) chapter_title(title, sizeof(title));
    unsigned current, total;
    if (header.progress == PROGRESS_CHAPTER) {
        if (*title) snprintf(progress, sizeof(progress), "Page %u", target+1);
        else snprintf(progress, sizeof(progress), "Chapter %u    Page %u", chapter+1, target+1);
    } else if (header.progress != PROGRESS_HIDDEN) {
        bool percent = header.progress == PROGRESS_PERCENT;
        if (app_reader_progress(relative, &current, &total)) {
            if (percent) snprintf(progress, sizeof(progress), "%u%%", current*100/total);
            else snprintf(progress, sizeof(progress), "%u/%u", current, total);
        } else {
            // Staging a jump temporarily pauses the scan, it does not cancel it.
            bool pending_count = counts && !count_failed && !counts->complete;
            const char *status = pending_count ? (percent ? "Calculating %" : "Counting pages")
                                               : (percent ? "% unavailable" : "Total unavailable");
            snprintf(progress, sizeof(progress), "%s", status);
        }
    }
    render(pixels, starts[target], &(book_header_t){progress, title, header.battery});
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
    // Read headings only on menu entry. Page turns never have to build an index.
    if (resolved_chapter != chapter && !staged) {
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
    layout_figure_view(pixels,image,zoom ? zoom-1 : 0,zoom ? 4 : 1,orientation,header.battery);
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
    app_reader_flush_counts();
    release_counts();
    header = (header_preferences_t){0};
    app_reader_release_contents();
    clear_raster();
    epub_document_clear(&active);
    epub_document_clear(&pending);
    has_origin = false;
}
