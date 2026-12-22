idf_component_register(SRCS "app_reader.c" "count_worker.c" INCLUDE_DIRS "include" REQUIRES app_types epub_module
    PRIV_REQUIRES library_manager layout_module heap log esp_timer freertos)
