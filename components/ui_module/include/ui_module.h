#pragma once

#include <stdint.h>

#include "esp_err.h"

#define UI_NATIVE_WIDTH 960
#define UI_NATIVE_HEIGHT 540
#define UI_NATIVE_ROW_BYTES (UI_NATIVE_WIDTH / 2)
#define UI_NATIVE_PAGE_BYTES (UI_NATIVE_ROW_BYTES * UI_NATIVE_HEIGHT)

/** Initialize the panel before the first presentation. */
esp_err_t ui_module_init(void);

/**
 * Present a native, row-major grayscale page. Each byte holds the even x
 * pixel in bits 0–3 and the odd x pixel in bits 4–7. Zero is black, 15 is white.
 * The display task is the sole caller. Keep the page immutable until return.
 */
esp_err_t ui_module_present(const uint8_t *pixels);

/** One 64-bit mask per native row, bit 0 selects pixels 0..15. */
esp_err_t ui_module_present_masked(const uint8_t *pixels, const uint64_t *rows, unsigned cycles);

// Blocking, display task only. The caller must redraw after cleaning.
esp_err_t ui_module_deep_clean(void);

// ESP_ERR_NOT_SUPPORTED means the caller can retry with a local clear.
esp_err_t ui_module_present_fast(const uint8_t *previous, const uint8_t *pixels, const uint64_t *rows);
