#pragma once
#include "settings_layout.h"
#include "settings.h"

typedef struct {
    unsigned option, library_option, header_option;
    bool library, header;
    bool confirming, start_selected, preview;
} settings_menu_t;

static inline unsigned menu_limit(const reader_session_t *s, unsigned build_limit)
{
    if (!build_limit || s->menu_refresh == MENU_FULL) return 0;
    return s->partial_limit ? s->partial_limit : build_limit;
}

static inline unsigned page_limit(const reader_session_t *s, unsigned build_limit)
{
    if (!build_limit || s->page_refresh == PAGE_FULL) return 0;
    return s->page_limit;
}

static inline bool fast_pages(const reader_session_t *s, unsigned build_limit)
{
    return page_limit(s, build_limit) && s->page_refresh == PAGE_FAST;
}

static inline void book_style(const reader_session_t *s, unsigned build_limit, reading_style_t out)
{
    for (unsigned i = 0; i < TYPE_FIELDS; ++i) out[i] = s->style[i];
    out[TYPE_INK] = style_ink(s->style, fast_pages(s, build_limit));
}

static inline void menu_move(settings_menu_t *menu, int direction, const reader_session_t *s,
                             unsigned build_limit)
{
    if (menu->header) {
        menu->header_option = (menu->header_option + HEADER_COUNT + direction) % HEADER_COUNT;
        return;
    }
    if (menu->library) {
        menu->library_option = (menu->library_option + LIB_OPTION_COUNT + direction) % LIB_OPTION_COUNT;
        return;
    }
    if (menu->confirming) {
        menu->start_selected = !menu->start_selected;
        return;
    }
    do {
        menu->option = (menu->option + OPTION_COUNT + direction) % OPTION_COUNT;
    } while ((menu->option == OPT_INTERVAL && !menu_limit(s, build_limit)) ||
             (menu->option == OPT_PAGE_INTERVAL && !page_limit(s, build_limit)) ||
             (!build_limit && (menu->option == OPT_MODE || menu->option == OPT_PAGE_MODE || menu->option == OPT_BUSY)));
}

// Back always cancels. A separate select on Start is required to drive the panel.
static inline bool menu_confirm(settings_menu_t *menu, bool select)
{
    bool start = menu->confirming && menu->start_selected && select;
    menu->confirming = !menu->confirming && select;
    menu->start_selected = false;
    return start;
}

static inline void header_change(header_preferences_t *h, unsigned option)
{
    switch (option) {
    case HEADER_PROGRESS: h->progress = (h->progress + 1) % PROGRESS_COUNT; break;
    case HEADER_BATTERY: h->battery = (h->battery + 1) % BATTERY_COUNT; break;
    case HEADER_TITLE: h->title = !h->title; break;
    }
}

static inline void library_change(library_preferences_t *v, unsigned option)
{
    switch (option) {
    case LIB_VIEW: v->grid = !v->grid; break;
    case LIB_QUALITY: v->dither = !v->dither; break;
    case LIB_ORDER: v->order = (v->order+1) % LIBRARY_ORDER_COUNT; break;
    case LIB_PROGRESS: v->hide_progress = !v->hide_progress; break;
    }
}

static inline void menu_change(reader_session_t *s, unsigned option, unsigned build_limit)
{
    switch (option) {
    case OPT_BUSY:
        s->hide_busy = !s->hide_busy;
        break;
    case OPT_ORIENTATION:
        s->orientation = (s->orientation + 1) % ORIENTATION_COUNT;
        break;
    case OPT_RESUME:
        s->resume_on_boot = !s->resume_on_boot;
        break;
    case OPT_PAGE_MODE:
        if (build_limit) s->page_refresh = (s->page_refresh + 1) % (PAGE_FAST + 1);
        break;
    case OPT_PAGE_INTERVAL: {
        unsigned n = page_limit(s, build_limit);
        if (n) s->page_limit = n == 10 ? 20 : n == 20 ? 1 : n == 1 ? 3 : n == 3 ? 5 : 10;
        break;
    }
    case OPT_MODE:
        if (build_limit) {
            static const unsigned next_mode[] = {
                [MENU_STANDARD] = MENU_REDUCED, [MENU_REDUCED] = MENU_FAST,
                [MENU_FAST] = MENU_FULL, [MENU_FULL] = MENU_STANDARD,
            };
            s->menu_refresh = next_mode[s->menu_refresh];
        }
        break;
    case OPT_INTERVAL: {
        unsigned n = menu_limit(s, build_limit);
        if (n) s->partial_limit = n == 10 ? 5 : n == 5 ? 3 : n == 3 ? 1 : 10;
        break;
    }
    case OPT_TIMEOUT: {
        static const unsigned choices[] = {0, 10, 30, 60, 120, 300, 600};
        unsigned i = 0;
        while (i < sizeof(choices) / sizeof(*choices) && choices[i] <= s->sleep_seconds) ++i;
        s->sleep_seconds = choices[i % (sizeof(choices) / sizeof(*choices))];
        break;
    }
    }
}
