#pragma once
#include "reading_layout.h"
#include "app_types.h"

typedef enum { BOOK_PAGE, BOOK_MENU, BOOK_CONTENTS, BOOK_ITEMS, BOOK_FIGURE } book_view_t;
typedef struct {
    book_view_t view;
    unsigned action, first, row, zoom;
    int marked;
} reading_nav_t;

static inline bool contents_available(unsigned row, unsigned first, unsigned count)
{
    if (row < TOC_ROWS) return first + row < count;
    if (row == TOC_PREVIOUS) return first > 0;
    if (row == TOC_NEXT) return first + TOC_ROWS < count;
    return row == TOC_BACK;
}

static inline void contents_open(reading_nav_t *n, unsigned count)
{
    n->view = BOOK_CONTENTS;
    unsigned entry = n->marked >= 0 && (unsigned)n->marked < count ? (unsigned)n->marked : 0;
    n->first = entry - entry % TOC_ROWS;
    n->row = count ? entry % TOC_ROWS : TOC_BACK;
}

static inline void reading_move(reading_nav_t *n, unsigned count, int delta)
{
    if (n->view == BOOK_MENU) {
        n->action = (n->action + READ_COUNT + delta) % READ_COUNT;
    } else {
        do {
            n->row = (n->row + TOC_END + delta) % TOC_END;
        } while (!contents_available(n->row, n->first, count));
    }
}

static inline void contents_group(reading_nav_t *n)
{
    if (n->row == TOC_PREVIOUS) n->first -= TOC_ROWS;
    else n->first += TOC_ROWS;
    n->row = 0;
}
