#include "settings_menu.h"
#include "layout_module.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t page[LAYOUT_PAGE_BYTES], other[LAYOUT_PAGE_BYTES];

int main(void)
{
    reader_session_t session = {.page_limit = 10, .sleep_seconds = 10, .resume_on_boot = 1};
    reading_style_t style;
    session.page_refresh = PAGE_FAST;
    book_style(&session, 10, style);
    assert(style[TYPE_INK] == 2 && !session.style[TYPE_INK]);
    book_style(&session, 0, style);
    assert(!style[TYPE_INK]);
    session.page_refresh = PAGE_FULL;
    session.style[TYPE_INK] = 3;
    book_style(&session, 10, style);
    assert(style[TYPE_INK] == 3);
    settings_menu_t m = {0};
    menu_move(&m, -1, &session, 10);
    assert(m.option == OPT_DONE);
    menu_move(&m, 1, &session, 10);
    assert(m.option == OPT_RESUME);
    menu_move(&m, 1, &session, 10);
    assert(m.option == OPT_PAGE_MODE && !page_limit(&session, 10));
    menu_move(&m, 1, &session, 10);
    assert(m.option == OPT_TYPOGRAPHY);
    menu_change(&session, OPT_PAGE_MODE, 10);
    assert(session.page_refresh == PAGE_REDUCED && page_limit(&session, 10) == 10);
    menu_move(&m, -1, &session, 10);
    assert(m.option == OPT_PAGE_INTERVAL);
    menu_change(&session, OPT_PAGE_MODE, 10);
    assert(session.page_refresh == PAGE_FAST && !page_limit(&session, 0));
    const unsigned pages[] = {20, 1, 3, 5, 10};
    for (unsigned i = 0; i < 5; ++i) {
        menu_change(&session, OPT_PAGE_INTERVAL, 10);
        assert(page_limit(&session, 10) == pages[i] && menu_limit(&session, 10) == 10);
    }
    menu_change(&session, OPT_PAGE_MODE, 10);
    assert(session.page_refresh == PAGE_FULL);
    menu_change(&session, OPT_RESUME, 10);
    assert(!session.resume_on_boot);
    menu_change(&session, OPT_TIMEOUT, 10);
    assert(session.sleep_seconds == 30);
    assert(menu_limit(&session, 10) == 10);
    const unsigned intervals[] = {5, 3, 1, 10};
    for (unsigned i = 0; i < 4; ++i) {
        menu_change(&session, OPT_INTERVAL, 10);
        assert(menu_limit(&session, 10) == intervals[i]);
    }
    menu_change(&session, OPT_MODE, 10);
    assert(session.menu_refresh == MENU_REDUCED);
    menu_change(&session, OPT_MODE, 10);
    assert(session.menu_refresh == MENU_FAST && menu_limit(&session, 10) == 10);
    menu_change(&session, OPT_MODE, 10);
    assert(MENU_FULL == 2);
    assert(session.menu_refresh == MENU_FULL && !menu_limit(&session, 10));
    m.option = OPT_MODE;
    menu_move(&m, 1, &session, 10);
    assert(m.option == OPT_REFRESH);
    menu_move(&m, -1, &session, 0);
    assert(m.option == OPT_LIBRARY);
    m.library = true;
    menu_move(&m, -1, &session, 0);
    assert(m.library_option == LIB_DONE);
    for (unsigned i = 0; i < LIB_DONE; ++i) {
        menu_move(&m, 1, &session, 0);
        assert(m.library_option == i);
        library_change(&session.library, i);
    }
    assert(session.library.grid && session.library.dither && session.library.hide_progress);
    assert(session.library.order == LIBRARY_TITLE);
    library_change(&session.library, LIB_ORDER);
    assert(session.library.order == LIBRARY_AUTHOR);
    library_change(&session.library, LIB_ORDER);
    assert(session.library.order == LIBRARY_FILENAME);
    m.library = false;
    menu_move(&m, -1, &session, 0);
    assert(m.option == OPT_HEADER);
    m.header = true;
    menu_move(&m, -1, &session, 0);
    assert(m.header_option == HEADER_DONE);
    for (unsigned i = 0; i < HEADER_DONE; ++i) {
        menu_move(&m, 1, &session, 0);
        assert(m.header_option == i);
        header_change(&session.header, i);
    }
    assert(session.header.title && session.header.progress == PROGRESS_PERCENT &&
           session.header.battery == BATTERY_PERCENT);
    m.header = false;
    menu_move(&m, -1, &session, 0);
    assert(m.option == OPT_ORIENTATION);
    for (unsigned i = 1; i <= ORIENTATION_COUNT; ++i) {
        menu_change(&session, m.option, 0);
        assert(session.orientation == i % ORIENTATION_COUNT);
    }
    menu_move(&m, -1, &session, 0);
    assert(m.option == OPT_TYPOGRAPHY);
    menu_move(&m, -1, &session, 0);
    assert(m.option == OPT_RESUME);
    menu_change(&session, OPT_MODE, 10);
    assert(session.menu_refresh == MENU_STANDARD && !menu_limit(&session, 0));

    assert(!session.hide_busy);
    menu_change(&session, OPT_BUSY, 10);
    assert(session.hide_busy);
    menu_change(&session, OPT_BUSY, 10);
    assert(!session.hide_busy);
    m.option = OPT_CLEAN;
    assert(!menu_confirm(&m, true) && m.confirming && !m.start_selected);
    assert(!menu_confirm(&m, true) && !m.confirming);
    assert(!menu_confirm(&m, true));
    menu_move(&m, 1, &session, 10);
    assert(m.start_selected && !menu_confirm(&m, false) && !m.confirming);
    assert(!menu_confirm(&m, true));
    menu_move(&m, -1, &session, 10);
    assert(menu_confirm(&m, true) && !m.confirming && !m.start_selected);
    assert(!menu_confirm(&m, true)); // A second press cannot repeat the action.

    settings_layout_t v = {.focus = OPT_MODE, .help = "Test",
        .values = {[OPT_PAGE_MODE]="Fast", [OPT_PAGE_INTERVAL]="10 pages",
                   [OPT_MODE]="Reduced flash", [OPT_RESUME]="On",
                   [OPT_INTERVAL]="10 updates", [OPT_TIMEOUT]="10 sec"}};
    layout_settings(page, &v);
    v.focus = OPT_INTERVAL;
    layout_settings(other, &v);
    assert(memcmp(page, other, sizeof(page)));
    v.confirming = true;
    layout_settings(page, &v);
    v.start_selected = true;
    layout_settings(other, &v);
    assert(memcmp(page, other, sizeof(page)));
    v = (settings_layout_t){.library = true, .focus = LIB_VIEW, .help = "Library settings",
        .values = {"Grid", "Grayscale", "Filename", "On"}};
    layout_settings(page, &v);
    v.focus = LIB_QUALITY;
    layout_settings(other, &v);
    assert(memcmp(page, other, sizeof(page)));
    puts("Settings navigation, refresh choices, layout and cleaning confirmation passed");
}
