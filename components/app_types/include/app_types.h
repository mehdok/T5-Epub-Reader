#pragma once
#include <stdint.h>

typedef enum { KEY_PREV, KEY_NEXT, KEY_SELECT, KEY_BACK, KEY_WEB, KEY_SETTINGS } reader_key_t;
typedef struct { uint32_t chapter, offset; } location_t;
