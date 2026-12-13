#include "battery_module.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"

static adc_oneshot_unit_handle_t unit;
static adc_cali_handle_t calibration;
static adc_channel_t channel;

static esp_err_t init_adc(void)
{
    adc_unit_t id;
    esp_err_t err = adc_oneshot_io_to_channel(14, &id, &channel);
    if (err != ESP_OK) return err;
    adc_oneshot_unit_init_cfg_t config = {.unit_id = id};
    err = adc_oneshot_new_unit(&config, &unit);
    if (err != ESP_OK) return err;
    adc_oneshot_chan_cfg_t input = {
        .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    err = adc_oneshot_config_channel(unit, channel, &input);
    if (err == ESP_OK) {
        adc_cali_curve_fitting_config_t curve = {
            .unit_id = id, .chan = channel, .atten = input.atten, .bitwidth = input.bitwidth,
        };
        err = adc_cali_create_scheme_curve_fitting(&curve, &calibration);
    }
    if (err != ESP_OK) {
        adc_oneshot_del_unit(unit);
        unit = NULL;
    }
    return err;
}

int battery_module_read_mv(void)
{
    esp_err_t err = unit ? ESP_OK : init_adc();
    enum { SAMPLES = 16 };
    int total = 0, mv = 0;
    for (int i = 0; i < SAMPLES && err == ESP_OK; ++i) {
        int raw;
        err = adc_oneshot_read(unit, channel, &raw);
        if (err == ESP_OK) total += raw;
    }
    if (err == ESP_OK)
        err = adc_cali_raw_to_voltage(calibration, (total + SAMPLES / 2) / SAMPLES, &mv);
    if (err != ESP_OK) {
        ESP_LOGW("battery", "ADC unavailable (%s)", esp_err_to_name(err));
        return 0;
    }
    // T5 S3 V2.3 BAT_ADC has equal upper and lower divider resistors.
    mv *= 2;
    ESP_LOGI("battery", "%d mV", mv);
    return mv;
}
