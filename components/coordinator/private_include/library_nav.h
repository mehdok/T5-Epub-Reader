#pragma once
#include "library_layout.h"

static inline bool library_available(unsigned item, unsigned first, unsigned count)
{
    if (item < LIBRARY_ROWS) return first + item < count;
    if (item == LIB_PREVIOUS) return first > 0;
    if (item == LIB_NEXT) return first + LIBRARY_ROWS < count;
    return item < LIB_END;
}

static inline unsigned library_move(unsigned focus, unsigned first, unsigned count, int delta)
{
    do {
        focus = (focus + LIB_END + delta) % LIB_END;
    } while (!library_available(focus, first, count));
    return focus;
}
