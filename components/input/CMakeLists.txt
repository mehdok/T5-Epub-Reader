idf_component_register(SRCS "input.c" "wheel.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "private_include"
    REQUIRES app_types
    PRIV_REQUIRES freertos esp_driver_gpio log esp_hw_support esp_timer)
