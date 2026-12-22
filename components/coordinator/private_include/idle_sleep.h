#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum { IDLE_DISABLED, IDLE_USB, IDLE_COUNTDOWN, IDLE_DUE } idle_mode_t;

typedef struct {
    idle_mode_t mode;
    int64_t deadline_us;
} idle_timer_t;

// Reset the timer after handling an input event or attempting sleep.
// A USB disconnect always starts a fresh interval, even after a long session.
static inline idle_mode_t idle_update(idle_timer_t *timer, int64_t now_us,
                                      unsigned seconds, bool sharing, bool usb_host)
{
    if (sharing || !seconds) {
        timer->mode = IDLE_DISABLED;
    } else if (usb_host) {
        timer->mode = IDLE_USB;
    } else {
        if (timer->mode != IDLE_COUNTDOWN)
            timer->deadline_us = now_us + (int64_t)seconds * 1000000;
        timer->mode = now_us >= timer->deadline_us ? IDLE_DUE : IDLE_COUNTDOWN;
    }
    return timer->mode;
}
