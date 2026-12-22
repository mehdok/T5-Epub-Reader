#include "reading_nav.h"
#include "layout_module.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t page[LAYOUT_PAGE_BYTES], other[LAYOUT_PAGE_BYTES];

int main(void)
{
    reading_nav_t nav = {.view = BOOK_MENU};
    reading_move(&nav, 0, -1);
    assert(nav.action == READ_LIBRARY);
    reading_move(&nav, 0, 1);
    assert(nav.action == READ_CONTINUE);
    reading_move(&nav, 0, 1);
    assert(nav.action == READ_CONTENTS);
    for (unsigned count = 0; count <= 512; ++count) {
        nav.marked = (int)count - 1;
        contents_open(&nav, count);
        if (!count) assert(nav.row == TOC_BACK);
        else assert(nav.first + nav.row == count - 1);
        for (;;) {
            for (unsigned row = 0; row < TOC_END; ++row) {
                if (!contents_available(row, nav.first, count)) continue;
                nav.row = row;
                reading_move(&nav, count, 1);
                assert(contents_available(nav.row, nav.first, count));
                reading_move(&nav, count, -1);
                assert(nav.row == row && nav.marked == (int)count - 1);
            }
            if (!nav.first) break;
            unsigned old = nav.first;
            nav.row = TOC_PREVIOUS;
            contents_group(&nav);
            assert(nav.row == 0 && nav.first + TOC_ROWS == old);
        }
        if (count > TOC_ROWS) {
            nav.row = TOC_NEXT;
            contents_group(&nav);
            assert(nav.first == TOC_ROWS && nav.row == 0);
        }
    }
    reading_layout_t menu = {.title="Old_café", .section="Night watch", .page=8192};
    layout_reading_menu(page, &menu);
    menu.focus = READ_LIBRARY;
    layout_reading_menu(other, &menu);
    assert(memcmp(page, other, sizeof(page)));
    contents_layout_t v = {.title="Wind and sea", .marked=-1, .focus=TOC_BACK};
    layout_contents(page, &v);
    v.count = 512;
    v.first = 490;
    v.marked = 492;
    for (unsigned i = 0; i < TOC_ROWS; ++i) {
        v.labels[i] = "A very long chapter name that should wrap across multiple lines in the detail area";
        v.nested[i] = i%2;
    }
    v.focus = 2;
    layout_contents(page, &v);
    v.focus = 3;
    layout_contents(other, &v);
    assert(memcmp(page, other, sizeof(page)));
    v.notice = "Cannot open this section. Your place is saved.";
    layout_contents(page, &v);
    assert(memcmp(page, other, sizeof(page)));
    puts("Reading menu, contents wrapping, group navigation and layouts passed");
}
