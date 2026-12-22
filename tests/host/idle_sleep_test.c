#include "idle_sleep.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    idle_timer_t timer = {0};
    assert(idle_update(&timer, 0, 10, false, false) == IDLE_COUNTDOWN);
    assert(idle_update(&timer, 9999999, 10, false, false) == IDLE_COUNTDOWN);
    // A host arriving at the deadline wins over sleep.
    assert(idle_update(&timer, 10000000, 10, false, true) == IDLE_USB);
    assert(idle_update(&timer, 5000000000LL, 10, false, true) == IDLE_USB);
    assert(idle_update(&timer, 5000500000LL, 10, false, false) == IDLE_COUNTDOWN);
    assert(idle_update(&timer, 5010499999LL, 10, false, false) == IDLE_COUNTDOWN);
    assert(idle_update(&timer, 5010500000LL, 10, false, false) == IDLE_DUE);

    assert(idle_update(&timer, 5020000000LL, 10, true, true) == IDLE_DISABLED);
    assert(idle_update(&timer, 5030000000LL, 10, true, false) == IDLE_DISABLED);
    assert(idle_update(&timer, 5040000000LL, 0, false, false) == IDLE_DISABLED);
    assert(idle_update(&timer, 5050000000LL, 30, false, false) == IDLE_COUNTDOWN);
    timer.mode = IDLE_DISABLED; // Input handled.
    assert(idle_update(&timer, 5060000000LL, 30, false, false) == IDLE_COUNTDOWN);
    assert(idle_update(&timer, 5080000000LL, 30, false, false) == IDLE_COUNTDOWN);
    assert(idle_update(&timer, 5090000000LL, 30, false, false) == IDLE_DUE);
    puts("USB host, disconnect countdown, input and sleep exclusions passed");
}
