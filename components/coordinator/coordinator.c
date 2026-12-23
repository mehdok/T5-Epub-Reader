#include "pdf_module.h"
#include "document_format.h"
#include "coordinator.h"
#include "coordinator_events.h"
#include "idle_sleep.h"
#include "driver/usb_serial_jtag.h"
#include "app_reader.h"
#include "display_manager.h"
#include "input.h"
#include "wifi_module.h"
#include "web_ui.h"
#include "layout_module.h"
#include "typography.h"
#include "library_nav.h"
#include "library_manager.h"
#include "reading_nav.h"
#include "esp_attr.h"
#include "settings.h"
#include "settings_menu.h"
#include "storage_module.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

static QueueHandle_t events;
static cover_bitmap_t *covers;
static unsigned cover_first = UINT32_MAX;
static bool cover_valid[LIBRARY_ROWS];
static bool flush_pending;
static unsigned selected, current;
static RTC_DATA_ATTR unsigned focus;
static bool missing_card, deferred_scan;
static bool sharing, reading, menu, cached[3], has_image[3];
static bool pending_progress, pending_session;
static reader_session_t session;
static const char *const orientations[ORIENTATION_COUNT] = {
    [PORTRAIT] = "Portrait", [LANDSCAPE_LEFT] = "Landscape left", [LANDSCAPE_RIGHT] = "Landscape right"
};
static settings_menu_t controls;
static reading_nav_t nav;
static const epub_contents_t *contents;
static typography_t preview;
_Static_assert(sizeof(session.path) >= BOOK_PATH_SIZE, "Session must fit library paths");
static location_t shown;
static char progress_path[BOOK_PATH_SIZE];
static const char *TAG = "reader";

// Only the coordinator writes the action context. The input and display
// tasks exchange immutable timestamps and static labels through their queues.
static int64_t action_start;
static const char *action_label;
static void report_activity(const char *label, unsigned percent)
{
    if (!action_start) return;
    action_label = label;
    display_activity_update(action_start, label, percent);
}

static void page_progress(unsigned percent) { report_activity("Laying out pages", percent); }
static void sort_progress(unsigned percent) { report_activity("Reading book details", percent); }

static void slow_stage(const char *stage, int64_t start)
{
    int ms = (int)((esp_timer_get_time() - start)/1000);
    if (ms >= 30) ESP_LOGI("perf", "%s_ms=%d", stage, ms);
}

static void post_key(reader_key_t key)
{
    app_event_t event = {key, esp_timer_get_time()};
    if (!xQueueSend(events, &event, 0)) ESP_LOGW(TAG, "Input queue full");
    else display_activity_waiting(event.accepted_us);
}

// Save only locations that made it to the panel. Keep failed writes pending
// so a sleep attempt cannot discard the most recent page.
static bool checkpoint(void)
{
    if (pending_progress) {
        int64_t started = esp_timer_get_time();
        esp_err_t err = settings_save(progress_path, shown);
        slow_stage("progress_save", started);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Progress save failed: %s", esp_err_to_name(err));
            return false;
        }
        pending_progress = false;
    }
    if (pending_session) {
        int64_t started = esp_timer_get_time();
        esp_err_t err = settings_save_session(&session);
        slow_stage("settings_save", started);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Session save failed: %s", esp_err_to_name(err));
            return false;
        }
        pending_session = false;
    }
    return true;
}

static void remember_view(void)
{
    if (!library_count() || (!reading && library_partial() && library_find(session.path) < 0)) return;
    const char *path = library_path(selected);
    if (session.reading != reading || strcmp(session.path, path)) {
        memset(session.path, 0, sizeof(session.path));
        strcpy(session.path, path);
        session.reading = reading;
        pending_session = true;
    }
    if (reading) {
        strcpy(progress_path, path);
        pending_progress = true;
    }
    checkpoint();
}

static display_options_t display_options(display_action_t action)
{
    return (display_options_t){
        .limit = menu_limit(&session, CONFIG_READER_PARTIAL_LIMIT),
        .mode = session.menu_refresh == MENU_FAST ? PARTIAL_FAST :
                session.menu_refresh == MENU_REDUCED ? PARTIAL_REDUCED : PARTIAL_STANDARD,
        .action = action,
    };
}

// Only menu slot 0 is disposable. Book pages already use the selected ink.
static esp_err_t present_menu(display_view_t view, int64_t start, display_options_t options)
{
    if (view != DISPLAY_LIBRARY && options.limit && options.mode == PARTIAL_FAST)
        layout_monochrome(display_manager_slot(0));
    display_manager_submit_view(0, start, view, options);
    return display_manager_wait();
}

static void message(const char *text, const char *header, int64_t start)
{
    memset(cached, 0, sizeof(cached));
    layout_page(display_manager_slot(0), text, 0, header);
    display_manager_submit(0, start);
    ESP_ERROR_CHECK_WITHOUT_ABORT(display_manager_wait());
}

static unsigned library_slots(void)
{
    return session.library.grid ? LIBRARY_GRID : LIBRARY_ROWS;
}

static library_order_t applied_order;
static unsigned applied_slots;

// Sorting rearranges pointers. Keep the same book selected across order changes.
static void apply_library_preferences(void)
{
    if (applied_order == session.library.order && applied_slots == library_slots()) return;
    if (applied_order != session.library.order) {
        const char *path = library_path(selected);
        library_sort_progress(session.library.order, sort_progress);
        int found = library_find(path);
        if (found >= 0) selected = (unsigned)found;
        applied_order = session.library.order;
    }
    applied_slots = library_slots();
    cover_first = UINT32_MAX;
    unsigned first = selected - selected % applied_slots;
    if (focus < LIBRARY_ROWS || !library_available(focus, first, library_count(), applied_slots))
        focus = library_count() ? selected % applied_slots : LIB_WIFI;
}

static esp_err_t scan_catalog(void)
{
    report_activity("Scanning library...", 0);
    int64_t started = esp_timer_get_time();
    esp_err_t err = library_rescan();
    slow_stage("library_scan", started);
    if (session.library.order != LIBRARY_FILENAME) library_sort_progress(session.library.order, sort_progress);
    applied_order = session.library.order;
    applied_slots = library_slots();
    cover_first = UINT32_MAX;
    return err;
}

static void finish_deferred_scan(void)
{
    if (!deferred_scan) return;
    deferred_scan = false;
    esp_err_t err = scan_catalog();
    if (err != ESP_OK) ESP_LOGW(TAG, "Scan: %s", esp_err_to_name(err));
    int found = library_find(session.path);
    selected = found < 0 ? 0 : (unsigned)found;
    focus = library_count() ? selected % library_slots() : LIB_RESCAN;
}

static bool pdf_menu_open;
static pdf_menu_t pdf_menu;

static esp_err_t draw_pdf(int direction, int64_t start, display_action_t action)
{
    bool header=session.header.progress!=PROGRESS_HIDDEN;
    pdf_set_header(header);
    pdf_view_t v=pdf_view();
    uint8_t *pixels=display_manager_slot(0);
    pdf_render(pixels);
    if (header) {
        char label[64];
        if (v.last) snprintf(label,sizeof(label),"%u / %u   ·   View %u / %u",v.page,v.count,v.stop+1,v.last+1);
        else snprintf(label,sizeof(label),"%u / %u",v.page,v.count);
        layout_pdf_header(pixels,v.orientation,label,session.header.battery);
        if (v.fast) layout_monochrome(pixels);
    }
    display_manager_submit_view(0,start,DISPLAY_BOOK,(display_options_t){
        .orientation=v.orientation,
        .battery=header ? session.header.battery : BATTERY_HIDDEN,
        .limit=page_limit(&session,CONFIG_READER_PARTIAL_LIMIT),
        .mode=v.fast ? PARTIAL_FAST : PARTIAL_REDUCED,.action=action});
    esp_err_t result=display_manager_wait();
    if (result==ESP_OK) {
        reading=true;
        pdf_menu_open=false;
        shown=pdf_position();
        library_progress_changed(selected);
        remember_view();
        pdf_prefetch(direction);
    }
    return result;
}

static void show_library(int64_t start)
{
    report_activity("Loading library...", 0);
    pdf_close();
    pdf_menu_open=false;
    app_reader_close();
    finish_deferred_scan();
    apply_library_preferences();
    reading = false;
    nav.view = BOOK_PAGE;
    contents = NULL;
    memset(cached, 0, sizeof(cached));
    unsigned first = selected - selected % library_slots();
    display_options_t options = display_options(DISPLAY_AUTO);
    library_layout_t view = {
        .grid = session.library.grid, .hide_progress = session.library.hide_progress,
        .monochrome_covers = session.library.dither,
        .fast = options.limit && options.mode == PARTIAL_FAST,
        .first = first, .total = library_count(), .focus = focus,
        .missing = missing_card, .partial = library_partial(),
    };
    unsigned rows = view.total > first ? view.total - first : 0;
    if (rows > library_slots()) rows = library_slots();
    for (unsigned row = 0; row < rows; ++row) {
        report_activity("Loading library...", row * 100 / rows);
        library_book_t book;
        if (!library_get_book(first + row, &book)) continue;
        view.names[row] = book.path + strlen(BOOK_DIR);
        view.titles[row] = book.title;
        view.authors[row] = book.author;
        view.chapters[row] = book.chapter;
        if (covers && cover_first != first)
            cover_valid[row] = library_get_cover(first + row, &covers[row]);
        if (covers && cover_valid[row]) view.covers[row] = &covers[row];
    }
    // A changed set of covers needs a grayscale redraw. Within a page only
    // the selection changes, so the existing Fast refresh path remains eligible.
    if (cover_first != first) options.limit = 0;
    cover_first = first;
    flush_pending = true;
    layout_library(display_manager_slot(0), &view);
    esp_err_t result = present_menu(DISPLAY_LIBRARY, start, options);
    ESP_ERROR_CHECK_WITHOUT_ABORT(result);
    if (result == ESP_OK) remember_view();
}

static unsigned neighbor(int delta)
{
    return (current + 3 + delta) % 3;
}

static void cache_page(unsigned slot, int relative)
{
    uint8_t *pixels = display_manager_slot(slot);
    int64_t started = esp_timer_get_time();
    has_image[slot] = app_reader_render(pixels, relative);
    slow_stage(relative ? "prefetch" : "render", started);
    cached[slot] = true;
}

static esp_err_t draw_page(int direction, int64_t start, display_action_t action)
{
    if (pdf_active()) return draw_pdf(direction,start,action);
    if (!direction || app_reader_position().chapter != shown.chapter) {
        memset(cached, 0, sizeof(cached));
    } else {
        current = neighbor(direction);
        cached[neighbor(direction)] = false;
    }
    unsigned limit = page_limit(&session, CONFIG_READER_PARTIAL_LIMIT);
    bool fast = fast_pages(&session, CONFIG_READER_PARTIAL_LIMIT);
    if (!cached[current]) cache_page(current, 0);
    display_manager_submit_view(current, start, DISPLAY_BOOK, (display_options_t){
        .has_image = has_image[current],
        .orientation = session.orientation, .battery = session.header.battery,
        .action = action, .limit = limit, .mode = fast ? PARTIAL_FAST : PARTIAL_REDUCED,
    });
    // Only the two other slots can be written while the panel owns current.
    for (int delta = 1; delta >= -1; delta -= 2) {
        if (uxQueueMessagesWaiting(events)) break;
        unsigned slot = neighbor(delta);
        if (!cached[slot] && app_reader_has_page(delta)) {
            if (uxQueueMessagesWaiting(events)) break;
            cache_page(slot, delta);
        }
    }
    esp_err_t err = display_manager_wait();
    if (err == ESP_OK) {
        shown = app_reader_position();
        library_progress_changed(selected);
        reading = true;
        remember_view();
    } else {
        memset(cached, 0, sizeof(cached));
        ESP_LOGE(TAG, "Display failed: %s", esp_err_to_name(err));
    }
    return err;
}

static void present_page(int direction, int64_t start)
{
    if (draw_page(direction, start, DISPLAY_AUTO) != ESP_OK) show_library(esp_timer_get_time());
}

static bool open_selected(int64_t start)
{
    report_activity("Opening book...", 0);
    focus = selected % library_slots();
    const char *path = library_path(selected);
    if (prepared_pdf(path)) {
        report_activity("Opening PDF...",0);
        reading_orientation_t preferred=session.pdf_orientation ? session.pdf_orientation-1 : ORIENTATION_COUNT;
        if (!pdf_open(path,settings_load(path),session.header.progress!=PROGRESS_HIDDEN,preferred)) return false;
        if (draw_pdf(1,start,DISPLAY_AUTO)==ESP_OK) return true;
        pdf_close();
        return false;
    }
    reading_style_t style;
    book_style(&session, CONFIG_READER_PARTIAL_LIMIT, style);
    esp_err_t err = app_reader_open(path, settings_load(path), style, session.orientation);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Open failed: %s", esp_err_to_name(err));
        return false;
    }
    app_reader_set_header(session.header.progress != PROGRESS_HIDDEN);
    present_page(0, start);
    return true;
}

static void scan(int64_t start, bool boot)
{
    selected = 0;
    cover_first = UINT32_MAX;
    library_close();
    applied_order = LIBRARY_FILENAME;
    esp_err_t err = storage_mount();
    missing_card = err != ESP_OK;
    session = settings_load_session();
    display_activity_enable(!session.hide_busy);
    applied_slots = library_slots();
    pending_session = pending_progress = false;
    bool wake = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1;
    deferred_scan = boot && !missing_card && session.reading && (wake || session.resume_on_boot)
                    && library_resume(session.path);
    if (deferred_scan && open_selected(start)) return;
    deferred_scan = false;
    if (!missing_card) err = scan_catalog();
    if (err != ESP_OK) ESP_LOGW(TAG, "Scan: %s", esp_err_to_name(err));
    ESP_LOGI(TAG, "Library: %u books%s, scan %lld us", library_count(),
             library_partial() ? " (partial)" : "", (long long)(esp_timer_get_time() - start));
    int found = library_find(session.path);
    if (found >= 0) selected = (unsigned)found;
    unsigned first = selected - selected % library_slots();
    if (!boot || !wake || focus < LIBRARY_ROWS || !library_available(focus, first, library_count(), library_slots()))
        focus = library_count() ? selected % library_slots() : (missing_card ? LIB_RESCAN : LIB_WIFI);
    show_library(start);
}

static esp_err_t render_settings(int64_t start, display_action_t action, const char *notice)
{
    static const char *const page_modes[] = {"Full", "Reduced flash", "Fast"};
    static const char *const modes[] = {"Standard", "Reduced flash", "Full", "Fast"};
    static const char *const help[] = {
        "Open the last book on startup. Each book keeps its place.",
        "Full clears and redraws every page in grayscale.",
        "After this many partial turns the next page gets a full refresh.",
        "Preview fonts. Choose Apply to all EPUBs to save.",
        "Rotate EPUB pages. Use the PDF menu for fixed pages.",
        "Show chapter, page and battery bars while reading.",
        "Choose the view, covers, book order and progress labels.",
        "Standard uses four local cleaning cycles for menus.",
        "After this many partial updates the next change clears the screen.",
        "Clear the entire screen once and redraw Settings.",
        "Show a message when a button action takes over 300 ms.",
        "For persistent shadows. Review the steps before starting.",
        "An active USB host or Wi-Fi transfer pauses automatic sleep.",
        "Sleep immediately, even when connected to your computer.",
        "Return to the previous screen. Changes save automatically."
    };
    display_options_t options = display_options(action);
    char timeout[24] = "Off", interval[24] = "Always";
    unsigned pages = page_limit(&session, CONFIG_READER_PARTIAL_LIMIT);
    char page_interval[24] = "Always";
    if (pages) snprintf(page_interval, sizeof(page_interval), "%u page%s", pages, pages == 1 ? "" : "s");
    unsigned seconds = session.sleep_seconds;
    if (seconds && seconds % 60 == 0) snprintf(timeout, sizeof(timeout), "%u min", seconds / 60);
    else if (seconds) snprintf(timeout, sizeof(timeout), "%u sec", seconds);
    if (options.limit) snprintf(interval, sizeof(interval), "%u update%s", options.limit,
                                options.limit == 1 ? "" : "s");
    settings_layout_t view = {
        .focus = controls.option,
        .values = {
            [OPT_ORIENTATION] = orientations[session.orientation],
            [OPT_HEADER] = session.header.progress == PROGRESS_HIDDEN ? "Off" : "On",
            [OPT_BUSY] = session.hide_busy || !CONFIG_READER_PARTIAL_LIMIT ? "Off" : "Auto",
            [OPT_RESUME] = session.resume_on_boot ? "On" : "Off",
            [OPT_PAGE_MODE] = pages ? page_modes[session.page_refresh] : "Full",
            [OPT_PAGE_INTERVAL] = page_interval,
            [OPT_MODE] = options.limit ? modes[session.menu_refresh] : "Full",
            [OPT_INTERVAL] = interval, [OPT_TIMEOUT] = timeout,
        },
        .confirming = controls.confirming, .start_selected = controls.start_selected,
        .help = help[controls.option],
    };
    if (controls.option == OPT_PAGE_MODE && pages)
        view.help = session.page_refresh == PAGE_FAST ?
            "Experimental black and white pages. Hold 4 sec to refresh." :
            "Grayscale with one local cleaning cycle. Hold 4 sec to refresh.";
    if (controls.option == OPT_MODE && session.menu_refresh == MENU_REDUCED)
        view.help = "One local cleaning cycle. Less flashing may leave shadows.";
    if (controls.option == OPT_MODE && session.menu_refresh == MENU_FAST)
        view.help = "Fast updates can leave shadows. Covers keep their shading.";
    if (controls.option == OPT_MODE && !options.limit)
        view.help = "Clear the whole screen on every menu change.";
    if (controls.library) {
        static const char *const orders[] = {"Filename", "Title", "Author"};
        static const char *const hints[] = {
            "List shows five books. Grid shows four large covers per page.",
            "Grayscale keeps 16 shades. Dithered uses black and white dots.",
            "Title and author sorting may take longer on the first scan.",
            "Hide or show chapter labels. Reading positions are always saved.",
            "Return to Settings. Changes save automatically."
        };
        const library_preferences_t *v = &session.library;
        view = (settings_layout_t){
            .library = true, .focus = controls.library_option,
            .help = hints[controls.library_option],
            .values = {
                [LIB_VIEW] = v->grid ? "Grid" : "List",
                [LIB_QUALITY] = v->dither ? "Dithered" : "Grayscale",
                [LIB_ORDER] = orders[v->order],
                [LIB_PROGRESS] = v->hide_progress ? "Off" : "On",
            },
        };
    }
    if (pending_session || pending_progress)
        view.help = "Save failed. Done retries. Hold Back to exit without saving.";
    if (notice) view.help = notice;
    memset(cached, 0, sizeof(cached));
    if (controls.preview) {
        layout_typography(display_manager_slot(0), &preview, reading && !pdf_active() ? app_reader_sample() : NULL);
        // Keep the selected threshold intact even if menu navigation uses Fast.
        if (!style_ink(preview.choice, preview.fast)) options.limit = 0;
        display_manager_submit_view(0, start, DISPLAY_TYPOGRAPHY, options);
        return display_manager_wait();
    }
    layout_settings(display_manager_slot(0), &view);
    return present_menu(DISPLAY_SETTINGS, start, options);
}

static void show_settings(int64_t start, display_action_t action)
{
    esp_err_t err = render_settings(start, action, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Settings display failed: %s", esp_err_to_name(err));
        controls.preview = controls.confirming = controls.start_selected = false;
        ESP_ERROR_CHECK_WITHOUT_ABORT(render_settings(esp_timer_get_time(), DISPLAY_FORCE,
            action == DISPLAY_CLEAN ? "Cleaning failed. Try Refresh now." : "Display error. Please retry."));
    }
    // Discard input queued during long cleaning or a confirmation redraw.
    if (action == DISPLAY_CLEAN || controls.confirming || err != ESP_OK) {
        xQueueReset(events);
        display_activity_end(esp_timer_get_time());
    }
}

static void open_settings(int64_t start)
{
    report_activity("Opening settings...", 0);
    menu = true;
    controls = (settings_menu_t){.option = OPT_RESUME};
    show_settings(start, DISPLAY_AUTO);
}

static void show_navigation(int64_t start, const char *notice)
{
    char filename[BOOK_PATH_SIZE], section[40];
    snprintf(filename, sizeof(filename), "%s", library_path(selected) + strlen(BOOK_DIR));
    char *ext = strrchr(filename, '.');
    if (ext && !strcasecmp(ext, ".epub")) *ext = 0;
    for (char *p = filename; *p; ++p) if (*p == '_') *p = ' ';
    const char *title = contents && *contents->title ? contents->title : library_cached_title(selected);
    if (!title) title = filename;
    snprintf(section, sizeof(section), "Section %u", (unsigned)shown.chapter+1);
    if (pending_progress || pending_session) notice = "Could not save your place. Check the card.";
    memset(cached, 0, sizeof(cached));
    display_view_t view;
    if (nav.view == BOOK_FIGURE) {
        report_activity("Loading image...", 0);
        if (app_reader_figure(nav.first+nav.row, display_manager_slot(0), nav.zoom)) {
            display_manager_submit_view(0, start, DISPLAY_PAGE,
                                        (display_options_t){.orientation = session.orientation, .battery = session.header.battery});
            if (display_manager_wait() == ESP_OK) return;
        }
        nav.view = BOOK_ITEMS;
        notice = "Cannot display this image.";
    }
    char items[TOC_ROWS][128];
    if (nav.view == BOOK_MENU) {
        reading_layout_t v = {
            .title = title, .focus = nav.action, .notice = notice,
            .section = nav.marked >= 0 ? contents->entries[nav.marked].label : section,
            .orientation = orientations[session.orientation],
            .page = app_reader_page_number(),
        };
        layout_reading_menu(display_manager_slot(0), &v);
        view = DISPLAY_READING_MENU;
    } else {
        contents_layout_t v = {
            .title = title, .notice = notice, .focus = nav.row, .first = nav.first,
            .count = contents ? contents->count : 0, .marked = nav.marked,
            .numbered = contents && contents->numbered, .truncated = contents && contents->truncated,
        };
        if (nav.view == BOOK_ITEMS) {
            v.items = true;
            v.count = app_reader_item_count();
            v.marked = -1;
            v.numbered = v.truncated = false;
        }
        for (unsigned i = 0; i < TOC_ROWS && i + v.first < v.count; ++i) {
            if (v.items) {
                app_reader_item(i+v.first,items[i],sizeof(items[i]));
                v.labels[i] = items[i];
                continue;
            }
            const epub_section_t *entry = &contents->entries[i + v.first];
            v.labels[i] = entry->label;
            v.nested[i] = entry->nested;
        }
        layout_contents(display_manager_slot(0), &v);
        view = DISPLAY_CONTENTS;
    }
    if (present_menu(view, start, display_options(DISPLAY_AUTO)) != ESP_OK)
        ESP_ERROR_CHECK_WITHOUT_ABORT(present_menu(view, start, display_options(DISPLAY_FORCE)));
}

static void reflow_book(void)
{
    if (pdf_active()) return;
    reading_style_t style;
    book_style(&session, CONFIG_READER_PARTIAL_LIMIT, style);
    app_reader_reflow(style, session.orientation);
    app_reader_set_header(session.header.progress != PROGRESS_HIDDEN);
}

static void close_settings(int64_t start)
{
    menu = false;
    if (reading) {
        reflow_book();
        if (nav.view == BOOK_MENU) show_navigation(start, NULL);
        else present_page(0, start);
    } else show_library(start);
}

static void flush_library(void)
{
    int64_t started = esp_timer_get_time();
    if (flush_pending && library_flush() != ESP_OK)
        ESP_LOGW(TAG, "Cannot save library index. Books remain available.");
    flush_pending = false;
    slow_stage("library_save", started);
}

static void enter_sleep(bool manual)
{
    if (sharing || uxQueueMessagesWaiting(events)) return;
    if (!checkpoint()) {
        if (menu) message("Could not save your place. Check the microSD card.", "Sleep cancelled", esp_timer_get_time());
        return;
    }
    esp_err_t err = input_prepare_wakeup();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Skipping sleep: %s", esp_err_to_name(err));
        if (menu) message("No wake button available or a button is held.", "Sleep cancelled", esp_timer_get_time());
        return;
    }
    if (reading && (menu || pdf_menu_open || nav.view != BOOK_PAGE)) {
        // Never leave temporary navigation or an uncommitted destination on the panel.
        reflow_book();
        if (draw_page(0, esp_timer_get_time(), DISPLAY_AUTO) != ESP_OK) return;
        nav.view = BOOK_PAGE;
        menu = false;
    } else if (menu) close_settings(esp_timer_get_time());
    if (!checkpoint() || uxQueueMessagesWaiting(events)) return;
    // A host can attach during the checkpoint or settings redraw.
    if (!manual && usb_serial_jtag_is_connected()) return;
    flush_library();
    // Drain any temporary indicator before retaining panel state for sleep.
    display_activity_suspend();
    if (uxQueueMessagesWaiting(events) || (!manual && usb_serial_jtag_is_connected())) {
        display_activity_enable(!session.hide_busy);
        return;
    }
    bool was_pdf=pdf_active();
    if (was_pdf) pdf_close();
    err = storage_unmount();
    if (err != ESP_OK) {
        display_activity_enable(!session.hide_busy);
        if (was_pdf && !open_selected(esp_timer_get_time())) show_library(esp_timer_get_time());
        ESP_LOGE(TAG, "Card unmount failed: %s", esp_err_to_name(err));
        return;
    }
    ESP_LOGI(TAG, "Deep sleep, press the wake button to resume");
    esp_deep_sleep_start();
}

static void begin_typography(void)
{
    controls.preview = true;
    preview = (typography_t){.fast = fast_pages(&session, CONFIG_READER_PARTIAL_LIMIT)};
    memcpy(preview.choice, session.style, sizeof(preview.choice));
}

static void handle_settings(app_event_t e)
{
    display_action_t action = DISPLAY_AUTO;
    if (controls.preview) {
        if (e.key == KEY_NEXT || e.key == KEY_PREV)
            typography_move(&preview, e.key == KEY_NEXT ? 1 : -1);
        else if (e.key != KEY_SELECT)
            controls.preview = false;
        else if (preview.field < TYPE_FIELDS)
            ++preview.field;
        else {
            memcpy(session.style, preview.choice, sizeof(session.style));
            pending_session = true;
            controls.preview = false;
            checkpoint();
        }
        if (!controls.preview && nav.view == BOOK_MENU && nav.action == READ_TYPE) {
            close_settings(e.accepted_us);
            return;
        }
    } else if (e.key == KEY_NEXT || e.key == KEY_PREV) {
        menu_move(&controls, e.key == KEY_NEXT ? 1 : -1, &session, CONFIG_READER_PARTIAL_LIMIT);
    } else if (controls.library) {
        if (e.key != KEY_SELECT || controls.library_option == LIB_DONE) {
            controls.library = false;
        } else {
            library_change(&session.library, controls.library_option);
            pending_session = true;
            checkpoint();
        }
    } else if (controls.confirming) {
        if (menu_confirm(&controls, e.key == KEY_SELECT)) action = DISPLAY_CLEAN;
    } else if (e.key != KEY_SELECT || controls.option == OPT_DONE) {
        if (!checkpoint() && e.key == KEY_SELECT) {
            show_settings(e.accepted_us, DISPLAY_AUTO);
            return;
        }
        close_settings(e.accepted_us);
        return;
    } else if (controls.option == OPT_LIBRARY) {
        controls.library = true;
        controls.library_option = LIB_VIEW;
    } else if (controls.option == OPT_TYPOGRAPHY) {
        begin_typography();
    } else if (controls.option == OPT_SLEEP) {
        enter_sleep(true);
        return;
    } else if (controls.option == OPT_CLEAN) {
        menu_confirm(&controls, true);
    } else if (controls.option == OPT_REFRESH) {
        action = DISPLAY_FORCE;
    } else {
        menu_change(&session, controls.option, CONFIG_READER_PARTIAL_LIMIT);
        if (controls.option == OPT_BUSY) display_activity_enable(!session.hide_busy);
        pending_session = true;
        checkpoint();
    }
    show_settings(e.accepted_us, action);
}

static void start_sharing(int64_t start)
{
    report_activity("Starting Wi-Fi...", 0);
    flush_library();
    esp_err_t storage = storage_prepare_books();
    if (storage != ESP_OK) {
        ESP_LOGW(TAG, "Web library starting without storage: %s", esp_err_to_name(storage));
    }
    wifi_access_t access;
    esp_err_t err = wifi_module_start(&access);
    if (err == ESP_OK) err = web_ui_start(access.address, storage == ESP_OK);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi library startup failed: %s", esp_err_to_name(err));
        wifi_module_stop();
        message("Could not start Wi-Fi.\nPress Back to rescan.", esp_err_to_name(err), start);
        return;
    }
    ESP_LOGI(TAG, "Wi-Fi library ready on %s at http://%s/", access.ssid, access.address);
    sharing = true;
    char text[384];
    snprintf(text, sizeof(text),
             "Wi-Fi library\n\nJoin this network\n%s\n\nPassword\n%s\n\nOpen in your browser\nhttp://%s\n\n%s",
             access.ssid, access.password, access.address,
             storage == ESP_OK ? "Finish transfers before leaving." : "microSD unavailable.");
    message(text, "Press any key to exit", start);
}

static void resume_book(int64_t start, bool jump, bool force)
{
    report_activity(jump ? "Opening chapter..." : "Loading page...", 0);
    if (jump && !checkpoint()) {
        show_navigation(start, NULL);
        return;
    }
    if (jump && app_reader_stage_section(nav.first + nav.row) != ESP_OK) {
        show_navigation(start, "Cannot open this section. Your place is saved.");
        return;
    }
    esp_err_t err = draw_page(0, start, force ? DISPLAY_FORCE : DISPLAY_AUTO);
    if (jump) app_reader_finish_section(err == ESP_OK);
    if (err == ESP_OK) nav.view = BOOK_PAGE;
    else show_navigation(esp_timer_get_time(), "Display error. Please try again.");
}

static void handle_navigation(app_event_t e)
{
    unsigned count = nav.view == BOOK_ITEMS ? app_reader_item_count() : contents ? contents->count : 0;
    int64_t start = e.accepted_us;
    if (nav.view == BOOK_FIGURE) {
        if (e.key == KEY_NEXT || e.key == KEY_PREV) {
            nav.zoom = nav.zoom ? 1+(nav.zoom-1+(e.key == KEY_NEXT ? 1 : 3))%4 :
                       (e.key == KEY_NEXT ? 1 : 4);
        } else if (e.key == KEY_SELECT && !nav.zoom) nav.zoom = 1;
        else if (e.key == KEY_SELECT) nav.zoom = 0;
        else nav.view = BOOK_ITEMS;
        show_navigation(start,NULL);
        return;
    }
    if (e.key == KEY_NEXT || e.key == KEY_PREV) {
        reading_move(&nav, count, e.key == KEY_NEXT ? 1 : -1);
    } else if (nav.view == BOOK_CONTENTS || nav.view == BOOK_ITEMS) {
        if (e.key != KEY_SELECT || nav.row == TOC_BACK) nav.view = BOOK_MENU;
        else if (nav.row >= TOC_ROWS) contents_group(&nav);
        else if (nav.view == BOOK_ITEMS) {
            unsigned index = nav.first+nav.row;
            char label[128];
            if (app_reader_item(index,label,sizeof(label))) {
                nav.view = BOOK_FIGURE;
                nav.zoom = 0;
            } else {
                if (!checkpoint() || app_reader_stage_link(index) != ESP_OK) {
                    show_navigation(start,"Cannot open this link.");
                    return;
                }
                esp_err_t err = draw_page(0,start,DISPLAY_AUTO);
                app_reader_finish_section(err == ESP_OK);
                if (err == ESP_OK) nav.view = BOOK_PAGE;
                else show_navigation(start,"Display error. Please try again.");
                return;
            }
        }
        else {
            resume_book(start, (int)(nav.first + nav.row) != nav.marked, false);
            return;
        }
    } else if (e.key != KEY_SELECT || nav.action == READ_CONTINUE || nav.action == READ_REFRESH) {
        resume_book(start, false, e.key == KEY_SELECT && nav.action == READ_REFRESH);
        return;
    } else if (nav.action == READ_ORIENTATION) {
        menu_change(&session, OPT_ORIENTATION, CONFIG_READER_PARTIAL_LIMIT);
        pending_session = true;
        checkpoint();
        reflow_book();
    } else if (nav.action == READ_ITEMS) {
        nav.view = BOOK_ITEMS;
        nav.first = 0;
        nav.row = app_reader_item_count() ? 0 : TOC_BACK;
    } else if (nav.action == READ_LIBRARY) {
        if (!checkpoint()) {
            show_navigation(start, NULL);
            return;
        }
        show_library(start);
        return;
    } else if (nav.action == READ_SETTINGS) {
        open_settings(start);
        return;
    } else if (nav.action == READ_TYPE) {
        menu = true;
        controls = (settings_menu_t){.option = OPT_TYPOGRAPHY};
        begin_typography();
        show_settings(start, DISPLAY_AUTO);
        return;
    } else if (nav.action == READ_CONTENTS) {
        report_activity("Loading contents...", 0);
        contents = app_reader_contents();
        nav.marked = app_reader_section();
        contents_open(&nav, contents ? contents->count : 0);
    }
    show_navigation(start, NULL);
}

static void show_pdf_menu(int64_t start, const char *notice)
{
    pdf_view_t v=pdf_view();
    if (!pdf_menu_open) pdf_menu=(pdf_menu_t){.jump=v.page};
    pdf_menu_open=true;
    pdf_menu.name=library_path(selected)+strlen(BOOK_DIR);
    pdf_menu.notice=notice;
    pdf_menu.page=v.page;
    pdf_menu.count=v.count;
    pdf_menu.stop=v.stop+1;
    pdf_menu.stops=v.last+1;
    pdf_menu.overlap=v.overlap;
    pdf_menu.orientation=orientations[v.orientation];
    pdf_menu.fast=v.fast;
    layout_pdf_menu(display_manager_slot(0),&pdf_menu);
    ESP_ERROR_CHECK_WITHOUT_ABORT(present_menu(DISPLAY_READING_MENU,start,display_options(DISPLAY_AUTO)));
}

static void handle_pdf(app_event_t e)
{
    int64_t start=e.accepted_us;
    pdf_view_t v=pdf_view();
    int step=e.key==KEY_NEXT ? 1 : e.key==KEY_PREV ? -1 : 0;
    bool force=e.key==KEY_WEB;
    if (e.key==KEY_SETTINGS) { open_settings(start); return; }
    if (!pdf_menu_open) {
        if (e.key==KEY_SELECT) { show_pdf_menu(start,NULL); return; }
        if (e.key==KEY_BACK) {
            if (checkpoint()) show_library(start);
            else show_pdf_menu(start,"Cannot save your place. Check the card.");
            return;
        }
        if ((step<0 && v.page==1 && !v.stop) ||
            (step>0 && v.page==v.count && v.stop==v.last)) return;
    } else if (step) {
        if (pdf_menu.editing) {
            if ((step>0 && pdf_menu.jump<v.count) || (step<0 && pdf_menu.jump>1))
                pdf_menu.jump+=step;
        } else pdf_menu.focus=(pdf_menu.focus+PDF_ACTIONS+step)%PDF_ACTIONS;
        show_pdf_menu(start,NULL);
        return;
    } else if (e.key==KEY_SELECT) {
        switch (pdf_menu.focus) {
        case PDF_LIBRARY:
            if (checkpoint()) show_library(start);
            else show_pdf_menu(start,"Cannot save your place. Check the card.");
            return;
        case PDF_SETTINGS: open_settings(start); return;
        case PDF_JUMP:
            pdf_menu.editing=!pdf_menu.editing;
            if (pdf_menu.editing) { show_pdf_menu(start,NULL); return; }
            v.page=pdf_menu.jump;
            v.stop=0;
            break;
        case PDF_OVERLAP: v.overlap=(v.overlap+10)%30; break;
        case PDF_ORIENTATION: v.orientation=(v.orientation+1)%ORIENTATION_COUNT; break;
        case PDF_INK: v.fast=!v.fast; break;
        case PDF_REDRAW: force=true; break;
        default: break;
        }
    }
    report_activity("Loading PDF page...",0);
    if (!pdf_navigate(step,v)) {
        show_pdf_menu(start,"Cannot read this page. Your previous page is still available.");
        return;
    }
    if (pdf_menu_open && e.key==KEY_SELECT && pdf_menu.focus==PDF_ORIENTATION) {
        session.pdf_orientation=v.orientation+1;
        pending_session=true;
    }
    if (draw_pdf(step,start,force ? DISPLAY_FORCE : DISPLAY_AUTO)!=ESP_OK)
        show_library(esp_timer_get_time());
}

static void handle(app_event_t e)
{
    // Do not touch the card until httpd_stop has joined the server task.
    if (sharing) {
        report_activity("Closing Wi-Fi...", 0);
        if (web_ui_stop() != ESP_OK) return;
        wifi_module_stop();
        sharing = false;
        flush_pending = true;
        flush_library();
        scan(e.accepted_us, false);
        return;
    }
    if (menu) {
        handle_settings(e);
        return;
    }
    if (pdf_active()) { handle_pdf(e); return; }
    if (nav.view != BOOK_PAGE) {
        handle_navigation(e);
        return;
    }
    if (e.key == KEY_SETTINGS) {
        open_settings(e.accepted_us);
        return;
    }
    if (!reading && e.key == KEY_WEB) {
        start_sharing(e.accepted_us);
        return;
    }
    int delta = e.key == KEY_PREV ? -1 : 1;
    if (reading) {
        if (e.key == KEY_WEB) {
            // The library's Wi-Fi gesture doubles as a manual cleaning shortcut in a book.
            if (!cached[current]) cache_page(current, 0);
            display_manager_submit_view(current, e.accepted_us, DISPLAY_BOOK,
                (display_options_t){.action = DISPLAY_FORCE, .has_image = has_image[current],
                                    .orientation = session.orientation, .battery = session.header.battery});
            ESP_ERROR_CHECK_WITHOUT_ABORT(display_manager_wait());
            return;
        }
        if (e.key == KEY_SELECT) {
            report_activity("Opening menu...", 0);
            nav = (reading_nav_t){.view = BOOK_MENU, .marked = app_reader_section()};
            show_navigation(e.accepted_us, NULL);
            return;
        }
        if (e.key == KEY_BACK) {
            if (!checkpoint()) {
                nav = (reading_nav_t){.view = BOOK_MENU, .action = READ_LIBRARY, .marked = app_reader_section()};
                show_navigation(e.accepted_us, NULL);
                return;
            }
            show_library(e.accepted_us);
            return;
        }
        report_activity("Loading page...", 0);
        esp_err_t err = app_reader_turn(delta);
        if (err == ESP_OK) present_page(delta, e.accepted_us);
        else if (err != ESP_ERR_NOT_FOUND) {
            checkpoint();
            reading = false;
            contents = NULL;
            app_reader_close();
            finish_deferred_scan();
            apply_library_preferences();
            message("Cannot read the next section.\nCheck the card or try a different book.",
                    esp_err_to_name(err), e.accepted_us);
        }
        return;
    }
    unsigned first = selected - selected % library_slots();
    if (e.key == KEY_BACK || (e.key == KEY_SELECT && focus == LIB_RESCAN)) {
        scan(e.accepted_us, false);
    } else if (e.key != KEY_SELECT) {
        focus = library_move(focus, first, library_count(), library_slots(), delta);
        if (focus < LIBRARY_ROWS) selected = first + focus;
        show_library(e.accepted_us);
    } else if (focus == LIB_WIFI) {
        start_sharing(e.accepted_us);
    } else if (focus == LIB_SETTINGS) {
        open_settings(e.accepted_us);
    } else if (focus == LIB_NEXT || focus == LIB_PREVIOUS) {
        selected = focus == LIB_NEXT ? first + library_slots() : first - library_slots();
        focus = 0;
        show_library(e.accepted_us);
    } else if (selected < library_count() && !open_selected(e.accepted_us)) {
        message("Cannot open this book.\nChoose another book or rescan the card.", "Open failed", e.accepted_us);
    }
}

static void run(void *arg)
{
#if CONFIG_READER_BENCHMARK_TURNS
    layout_page(display_manager_slot(0), "Page A\n\nThe shore was quiet.", 0, "A");
    layout_page(display_manager_slot(1), "Page B\n\nThe waves rolled up the beach, leaving a thin ribbon of seaweed on the sand.\n\nBeyond the headland a small sail appeared. It drew nearer in the morning sun.\n\n0123456789  ABCDEFGHIJKLM\nNOPQRSTUVWXYZ", 0, "B");
    for (unsigned i = 0; i < CONFIG_READER_BENCHMARK_TURNS; ++i) {
        display_manager_submit(i % 2, esp_timer_get_time());
        ESP_ERROR_CHECK(display_manager_wait());
    }
#endif
    app_reader_set_progress_callback(page_progress);
    scan(esp_timer_get_time(), true);
    ESP_ERROR_CHECK(input_init(post_key));
    idle_timer_t idle = {0};
    while (true) {
        idle_mode_t previous = idle.mode;
        idle_mode_t mode = idle_update(&idle, esp_timer_get_time(), session.sleep_seconds,
                                       sharing, usb_serial_jtag_is_connected());
        if (mode == IDLE_USB && previous != mode)
            ESP_LOGI(TAG, "USB host connected, automatic sleep paused");
        if (mode == IDLE_COUNTDOWN && previous != mode)
            ESP_LOGI(TAG, "Idle sleep in %u seconds", (unsigned)session.sleep_seconds);
        if (mode == IDLE_DUE) {
            enter_sleep(false);
            // Failed or cancelled sleep gets another full idle interval.
            idle.mode = IDLE_DISABLED;
            continue;
        }
        // USB connection changes do not post button events. Check twice a
        // second while automatic sleep is enabled. Input still wakes us immediately.
        TickType_t wait = mode == IDLE_DISABLED && !flush_pending ? portMAX_DELAY : pdMS_TO_TICKS(500);
        app_event_t event;
        if (xQueueReceive(events, &event, wait)) {
            int64_t started = esp_timer_get_time();
            action_start = event.accepted_us;
            report_activity(menu ? "Updating settings..." : "Working...", 0);
            handle(event);
            display_activity_end(action_start);
            int64_t finished = esp_timer_get_time();
            ESP_LOGI("perf", "key=%u action=%s queue_ms=%d handler_ms=%d total_ms=%d pending=%u",
                     (unsigned)event.key, action_label, (int)((started-action_start)/1000),
                     (int)((finished-started)/1000), (int)((finished-action_start)/1000),
                     (unsigned)uxQueueMessagesWaiting(events));
            action_start = 0;
            if (idle.mode == IDLE_COUNTDOWN) idle.mode = IDLE_DISABLED;
        } else if (flush_pending && !sharing) {
            flush_library();
        }
    }
}

esp_err_t coordinator_init(void)
{
    events = xQueueCreate(12, sizeof(app_event_t));
    covers = heap_caps_malloc(LIBRARY_ROWS * sizeof(*covers), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!events) return ESP_ERR_NO_MEM;
    esp_err_t err = app_reader_init();
    if (err != ESP_OK) return err;
    return xTaskCreate(run, "coordinator", 16384, NULL, 4, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
