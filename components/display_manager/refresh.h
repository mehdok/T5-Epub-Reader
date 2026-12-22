#pragma once
#include "ui_module.h"
#include "display_manager.h"
#include <stdbool.h>

// Each bit selects a 16-pixel output word in one native scan line.
typedef struct {
    uint64_t rows[UI_NATIVE_HEIGHT];
    unsigned words;
} refresh_mask_t;

typedef enum { REFRESH_SKIP, REFRESH_REGION, REFRESH_FAST, REFRESH_FULL } refresh_action_t;

// Only this small record survives deep sleep.
typedef struct {
    uint32_t crc;
    int mv;
    unsigned count; // Library and settings
    unsigned page_count;
    display_view_t view;
    reading_orientation_t orientation;
    unsigned battery;
    bool valid, has_image;
} refresh_record_t;

typedef struct {
    uint8_t *previous;
    bool known;
    bool waking;
    refresh_mask_t mask;
    refresh_action_t action;
    esp_err_t partial_error;
} refresh_state_t;

esp_err_t refresh_present(refresh_state_t *state, refresh_record_t *record,
                          uint8_t *page, display_view_t view, display_options_t options);

// A temporary frame is never a checkpoint. The caller owns both buffers.
esp_err_t refresh_feedback(refresh_state_t *state, const uint8_t *target);
