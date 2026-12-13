idf_component_register(
    SRCS "epd_driver.c" "ed047tc1.c" "i2s_data_bus.c" "rmt_pulse.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "private_include"
    PRIV_REQUIRES driver esp_driver_gpio esp_lcd esp_timer
)
