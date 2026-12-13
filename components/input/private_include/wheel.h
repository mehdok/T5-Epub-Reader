#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "app_types.h"

enum { WHEEL_UP = 1, WHEEL_DOWN = 2, WHEEL_PRESS = 4 };

typedef struct {
    unsigned candidate, samples, active;
    bool blocked;
    int64_t pressed_us;
} wheel_t;

// Called every 5 ms with one bit set per grounded contact.
bool wheel_sample(wheel_t *wheel, unsigned contacts, int64_t now_us, reader_key_t *event);
