#include "wheel.h"

bool wheel_sample(wheel_t *wheel, unsigned contacts, int64_t now_us, reader_key_t *event)
{
    if (contacts != wheel->candidate) {
        wheel->candidate = contacts;
        wheel->samples = 0;
    }
    if (wheel->samples >= 5 || ++wheel->samples < 5) return false;

    // Require a stable idle after wake, or after overlapping contacts.
    if (!contacts) {
        bool press = !wheel->blocked && wheel->active == WHEEL_PRESS;
        wheel->active = 0;
        wheel->blocked = false;
        if (!press) return false;
        int64_t duration = now_us - wheel->pressed_us;
        if (duration >= 5000000) *event = KEY_SETTINGS;
        else if (duration >= 3000000) *event = KEY_WEB;
        else if (duration >= 700000) *event = KEY_BACK;
        else *event = KEY_SELECT;
        return true;
    }
    if (wheel->blocked || contacts == wheel->active) return false;
    if (wheel->active || (contacts & (contacts - 1))) {
        wheel->blocked = true;
        return false;
    }
    wheel->active = contacts;
    if (contacts == WHEEL_PRESS) {
        wheel->pressed_us = now_us;
        return false;
    }
    *event = contacts == WHEEL_UP ? KEY_PREV : KEY_NEXT;
    return true;
}
