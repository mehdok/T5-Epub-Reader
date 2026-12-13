#include "i2s_data_bus.h"

#include <string.h>

#include "epd_driver.h"
#include "esp_attr.h"
#include "esp_lcd_panel_io.h"
#include "esp_timer.h"

#define ROW_TRANSFER_BYTES ((EPD_WIDTH + 32) / 4)
#define ROW_TIMEOUT_US 100000

static esp_lcd_panel_io_handle_t io_handle;
static volatile bool output_done = true;

// Keep the next row separate from the buffer the LCD peripheral is reading.
static WORD_ALIGNED_ATTR uint8_t line_buffer[ROW_TRANSFER_BYTES];
static DMA_ATTR uint8_t dma_buffer[ROW_TRANSFER_BYTES];

static bool IRAM_ATTR notify_trans_done(esp_lcd_panel_io_handle_t panel_io,
                                      esp_lcd_panel_io_event_data_t *edata,
                                      void *user_ctx)
{
    output_done = true;
    return false;
}

uint8_t *IRAM_ATTR i2s_get_current_buffer(void)
{
    return line_buffer;
}

esp_err_t i2s_wait_for_line(void)
{
    if (output_done) {
        return ESP_OK;
    }

    const int64_t deadline = esp_timer_get_time() + ROW_TIMEOUT_US;
    while (!output_done) {
        if (esp_timer_get_time() >= deadline) {
            return ESP_ERR_TIMEOUT;
        }
    }
    return ESP_OK;
}

esp_err_t IRAM_ATTR i2s_start_line_output(void)
{
    memcpy(dma_buffer, line_buffer, sizeof(dma_buffer));
    output_done = false;
    esp_err_t err = esp_lcd_panel_io_tx_color(io_handle, 0, dma_buffer, sizeof(dma_buffer));
    if (err != ESP_OK) {
        output_done = true;
    }
    return err;
}

esp_err_t i2s_bus_init(const i2s_bus_config *cfg)
{
    esp_lcd_i80_bus_handle_t bus = NULL;
    const esp_lcd_i80_bus_config_t bus_config = {
        .dc_gpio_num = cfg->start_pulse,
        .wr_gpio_num = cfg->clock,
        .data_gpio_nums = {
            cfg->data_6, cfg->data_7, cfg->data_4, cfg->data_5,
            cfg->data_2, cfg->data_3, cfg->data_0, cfg->data_1,
        },
        .bus_width = 8,
        .max_transfer_bytes = ROW_TRANSFER_BYTES,
        .clk_src = LCD_CLK_SRC_PLL160M,
    };
    esp_err_t err = esp_lcd_new_i80_bus(&bus_config, &bus);
    if (err != ESP_OK) {
        return err;
    }

    const esp_lcd_panel_io_i80_config_t io_config = {
        .cs_gpio_num = -1,
        .pclk_hz = 10 * 1000 * 1000,
        .trans_queue_depth = 10,
        .dc_levels = {
            .dc_idle_level = 0,
            .dc_cmd_level = 1,
            .dc_dummy_level = 0,
            .dc_data_level = 0,
        },
        .on_color_trans_done = notify_trans_done,
        .lcd_cmd_bits = 10,
    };
    err = esp_lcd_new_panel_io_i80(bus, &io_config, &io_handle);
    if (err != ESP_OK) {
        esp_lcd_del_i80_bus(bus);
    }
    return err;
}
