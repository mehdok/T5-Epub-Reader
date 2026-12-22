#include "settings_menu.h"
#include "layout_module.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t page[LAYOUT_PAGE_BYTES], other[LAYOUT_PAGE_BYTES];

int main(void)
{
    reader_session_t session = {.sleep_seconds = 10, .resume_on_boot = 1};
    settings_menu_t m = {0};
    menu_move(&m, -1, true, 10);
    assert(m.option == OPT_DONE);
    menu_move(&m, 1, true, 10);
    assert(m.option == OPT_RESUME);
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
    menu_move(&m, 1, true, 0);
    assert(m.option == OPT_REFRESH);
    menu_move(&m, -1, false, 0);
    assert(m.option == OPT_RESUME);
    menu_change(&session, OPT_MODE, 10);
    assert(session.menu_refresh == MENU_STANDARD && !menu_limit(&session, 0));

    m.option = OPT_CLEAN;
    assert(!menu_confirm(&m, true) && m.confirming && !m.start_selected);
    assert(!menu_confirm(&m, true) && !m.confirming);
    assert(!menu_confirm(&m, true));
    menu_move(&m, 1, true, 10);
    assert(m.start_selected && !menu_confirm(&m, false) && !m.confirming);
    assert(!menu_confirm(&m, true));
    menu_move(&m, -1, true, 10);
    assert(menu_confirm(&m, true) && !m.confirming && !m.start_selected);
    assert(!menu_confirm(&m, true)); // A second press cannot repeat the action.

    settings_layout_t v = {.focus = OPT_MODE, .help = "Test",
        .values = {[OPT_MODE]="Reduced flash", [OPT_RESUME]="On",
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
    puts("Settings navigation, refresh choices, layout and cleaning confirmation passed");
}
