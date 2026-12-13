#include "contacts.h"
#include <assert.h>
#include <stdio.h>

static contacts_t state;

static void transition(contact_t raw, contact_t expected)
{
    contact_t result;
    for (unsigned i = 0; i < 4; ++i)
        assert(!contacts_sample(&state, raw, &result));
    assert(contacts_sample(&state, raw, &result));
    assert(result == expected);
    for (unsigned i = 0; i < 50; ++i)
        assert(!contacts_sample(&state, raw, &result));
}

int main(void)
{
    transition(IDLE, IDLE);
    assert(contacts_decode(1,1,1) == IDLE);
    assert(contacts_decode(0,1,1) == UP);
    assert(contacts_decode(1,0,1) == DOWN);
    assert(contacts_decode(1,1,0) == PRESS);
    assert(contacts_decode(0,0,1) == AMBIGUOUS);
    assert(contacts_decode(0,1,0) == AMBIGUOUS);
    assert(contacts_decode(1,0,0) == AMBIGUOUS);
    assert(contacts_decode(0,0,0) == AMBIGUOUS);
    for (contact_t action = UP; action <= PRESS; ++action) {
        contact_t result;
        for (unsigned i = 0; i < 16; ++i)
            assert(!contacts_sample(&state, i % 2 ? IDLE : action, &result));
        transition(action, IDLE);
        for (unsigned i = 0; i < 14; ++i)
            assert(!contacts_sample(&state, i % 2 ? action : IDLE, &result));
        transition(IDLE, action);
    }
    transition(UP, IDLE);
    transition(AMBIGUOUS, IDLE);
    transition(DOWN, IDLE);
    transition(IDLE, AMBIGUOUS);
    transition(DOWN, IDLE);
    transition(UP, IDLE);
    transition(IDLE, AMBIGUOUS);
    puts("Contact tests passed");
}
