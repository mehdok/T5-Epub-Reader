idf_component_register(SRCS "display_manager.c" "refresh.c" INCLUDE_DIRS "include"
    REQUIRES app_types
    PRIV_REQUIRES battery_module layout_module ui_module heap freertos esp_timer log esp_hw_support esp_rom)
