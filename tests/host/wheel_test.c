#include "wheel.h"
#include <assert.h>
#include <stdio.h>

static int64_t now;
static wheel_t wheel;
static reader_key_t key;

static bool sample(unsigned contacts)
{
    now += 5000;
    return wheel_sample(&wheel, contacts, now, &key);
}

static void quiet(unsigned contacts, int samples)
{
    while (samples--) assert(!sample(contacts));
}

static void expect(unsigned contacts, reader_key_t action)
{
    quiet(contacts, 4);
    assert(sample(contacts) && key == action);
}

static void press(int samples, reader_key_t action)
{
    quiet(WHEEL_PRESS, samples);
    expect(0, action);
    quiet(0, 10);
}

int main(void)
{
    wheel.blocked = true;
    quiet(WHEEL_UP, 250);
    quiet(0, 5);
    wheel.blocked = true;
    quiet(WHEEL_PRESS, 1100);
    quiet(0, 5);
    for (int i = 0; i < 16; ++i) quiet(i % 2 ? 0 : WHEEL_UP, 1);
    expect(WHEEL_UP, KEY_PREV);
    quiet(WHEEL_UP, 200);
    quiet(0, 3);
    quiet(WHEEL_UP, 10);
    quiet(0, 5);
    expect(WHEEL_DOWN, KEY_NEXT);
    quiet(0, 5);
    quiet(WHEEL_DOWN | WHEEL_UP, 8);
    quiet(WHEEL_UP, 5);
    quiet(0, 5);
    quiet(WHEEL_PRESS, 8);
    quiet(WHEEL_PRESS | WHEEL_DOWN, 8);
    quiet(WHEEL_PRESS, 8);
    quiet(0, 5);
    press(139, KEY_SELECT);
    press(140, KEY_BACK);
    press(600, KEY_WEB);
    press(1000, KEY_SETTINGS);
    puts("Reader wheel debounce, wake and hold tests passed");
}
