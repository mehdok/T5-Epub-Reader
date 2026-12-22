idf_component_register(
    SRCS "ui_module.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES epd_driver esp_timer freertos
)
