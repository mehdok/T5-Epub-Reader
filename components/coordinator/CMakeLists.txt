idf_component_register(SRCS "coordinator.c" INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "private_include"
    PRIV_REQUIRES pdf_module library_manager input settings storage_module app app_types display_manager layout_module freertos log heap esp_timer web_ui wifi_module esp_hw_support esp_driver_usb_serial_jtag)
