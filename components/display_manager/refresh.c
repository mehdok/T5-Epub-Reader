#include "refresh.h"
#include "esp_rom_crc.h"
#include "battery_module.h"
#include "layout_module.h"
#include "rich_layout.h"
#include "library_layout.h"
#include <string.h>

enum { WORDS_PER_ROW = UI_NATIVE_WIDTH / 16, BYTES_PER_WORD = 8 };
_Static_assert(UI_NATIVE_WIDTH % 16 == 0 && WORDS_PER_ROW <= 64, "Invalid scan width");

static refresh_action_t refresh_plan(refresh_mask_t *mask, const uint8_t *previous,
                              const uint8_t *next, bool allow_partial, bool book,
                              unsigned count, unsigned limit)
{
    mask->words = 0;
    if (!previous) return REFRESH_FULL;
    if (!allow_partial || count >= limit)
        return memcmp(previous, next, UI_NATIVE_PAGE_BYTES) ? REFRESH_FULL : REFRESH_SKIP;

    for (unsigned y = 0; y < UI_NATIVE_HEIGHT; ++y) {
        uint64_t bits = 0;
        if (memcmp(previous, next, UI_NATIVE_ROW_BYTES)) {
            for (unsigned x = 0; x < WORDS_PER_ROW; ++x) {
                unsigned pos = x * BYTES_PER_WORD;
                if (memcmp(previous + pos, next + pos, BYTES_PER_WORD)) {
                    bits |= UINT64_C(1) << x;
                    ++mask->words;
                }
            }
        }
        mask->rows[y] = bits;
        previous += UI_NATIVE_ROW_BYTES;
        next += UI_NATIVE_ROW_BYTES;
    }
    if (!mask->words) return REFRESH_SKIP;
    // Dense text can touch nearly every word on a normal page turn.
    if (!book && mask->words * 2 > WORDS_PER_ROW * UI_NATIVE_HEIGHT) return REFRESH_FULL;
    return REFRESH_REGION;
}

esp_err_t refresh_present(refresh_state_t *state, refresh_record_t *record,
                          uint8_t *page, display_view_t view, display_options_t options)
{
    state->partial_error = ESP_OK;
    if (options.action != DISPLAY_AUTO) {
        state->known = state->waking = record->valid = false;
        state->action = REFRESH_FULL;
        if (options.action == DISPLAY_CLEAN) {
            esp_err_t err = ui_module_deep_clean();
            if (err != ESP_OK) return err;
        }
    }
    // Hash the unmodified cache slot. Restore the exact battery overlay on
    // wake so the reconstructed history matches the physical panel.
    uint32_t crc = esp_rom_crc32_le(0, page, UI_NATIVE_PAGE_BYTES);
    bool same_layout = options.orientation == record->orientation && options.battery == record->battery;
    bool reuse = same_layout && state->waking && record->valid && crc == record->crc && view == record->view;
    state->waking = false;
    int mv = reuse ? record->mv : options.battery == BATTERY_HIDDEN ? 0 : battery_module_read_mv();
    bool book = view == DISPLAY_BOOK;
    unsigned *count = book ? &record->page_count : &record->count;
    bool page_overlay = book || view == DISPLAY_PAGE;
    if (page_overlay) layout_battery_value(page, mv, options.orientation, options.battery);
    else layout_library_battery(page, mv);
    // A dense illustration can leave residual ink on either side of a turn.
    // Keep identical-frame and deep-sleep reuse even for illustrated pages.
    bool regional = view != DISPLAY_PAGE && view == record->view &&
                    !(book && (options.has_image || record->has_image));
    state->action = reuse ? REFRESH_SKIP :
        refresh_plan(&state->mask, state->known && same_layout ? state->previous : NULL, page,
                     regional, book, *count, options.limit);
    esp_err_t err = ESP_OK;
    if (state->action != REFRESH_SKIP) {
        record->valid = false;
        if (state->action == REFRESH_REGION) {
            esp_err_t result = ESP_ERR_NOT_SUPPORTED;
            if (options.mode == PARTIAL_FAST) {
                result = ui_module_present_fast(state->previous, page, state->mask.rows);
                if (result == ESP_OK) state->action = REFRESH_FAST;
            }
            // A rejected transition is safe to retry locally before any pulses.
            // Transfer failures require a full redraw from a known state.
            if (result == ESP_ERR_NOT_SUPPORTED) {
                unsigned cycles = options.mode == PARTIAL_STANDARD ? 4 : 1;
                result = ui_module_present_masked(page, state->mask.rows, cycles);
            }
            state->partial_error = result;
            if (state->partial_error != ESP_OK) state->action = REFRESH_FULL;
        }
        if (state->action == REFRESH_FULL) err = ui_module_present(page);
    }
    state->known = err == ESP_OK && state->previous != NULL;
    if (err == ESP_OK) {
        if (state->known && (reuse || state->action != REFRESH_SKIP))
            memcpy(state->previous, page, UI_NATIVE_PAGE_BYTES);
        if (state->action == REFRESH_FULL) *count = 0;
        if (state->action == REFRESH_REGION || state->action == REFRESH_FAST) ++*count;
        record->crc = crc;
        record->mv = mv;
        record->view = view;
        record->orientation = options.orientation;
        record->battery = options.battery;
        record->has_image = book && options.has_image;
        record->valid = true;
    }
    if (page_overlay) layout_battery_value(page, 0, options.orientation, options.battery);
    else layout_library_battery(page, 0);
    return err;
}

esp_err_t refresh_feedback(refresh_state_t *state, const uint8_t *target)
{
    if (!state->known || !state->previous) return ESP_ERR_NOT_SUPPORTED;
    refresh_action_t action = refresh_plan(&state->mask, state->previous, target, true, false, 0, 1);
    if (action == REFRESH_SKIP) return ESP_OK;
    if (action != REFRESH_REGION) return ESP_ERR_NOT_SUPPORTED;
    esp_err_t err = ui_module_present_fast(state->previous, target, state->mask.rows);
    if (err == ESP_ERR_NOT_SUPPORTED)
        err = ui_module_present_masked(target, state->mask.rows, 1);
    if (err != ESP_OK) state->known = false;
    return err;
}
