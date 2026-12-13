#pragma once
#include <stdbool.h>

typedef enum { IDLE, UP, DOWN, PRESS, AMBIGUOUS } contact_t;

static inline contact_t contacts_decode(int up, int down, int press)
{
    if ((!up + !down + !press) > 1) return AMBIGUOUS;
    if (!press) return PRESS;
    if (!up) return UP;
    if (!down) return DOWN;
    return IDLE;
}

typedef struct {
    contact_t candidate, stable, gesture;
    unsigned samples;
    bool started;
} contacts_t;

// Call every 5 ms. On a stable transition, result reports the completed
// gesture if the wheel has returned to idle.
bool contacts_sample(contacts_t *state, contact_t raw, contact_t *result);
