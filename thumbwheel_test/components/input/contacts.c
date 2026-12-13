#include "contacts.h"

bool contacts_sample(contacts_t *state, contact_t raw, contact_t *result)
{
    *result = IDLE;
    if (raw != state->candidate) {
        state->candidate = raw;
        state->samples = 0;
    }
    if (state->samples < 5) ++state->samples;
    if (state->samples < 5 || (state->started && raw == state->stable)) return false;

    state->started = true;
    state->stable = raw;
    if (raw == IDLE) {
        *result = state->gesture;
        state->gesture = IDLE;
    } else if (state->gesture == IDLE) {
        state->gesture = raw;
    } else if (state->gesture != raw) {
        state->gesture = AMBIGUOUS;
    }
    return true;
}
