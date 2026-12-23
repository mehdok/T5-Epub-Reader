idf_component_register(SRCS "book_file.c" "viewport.c" "pdf_module.c"
    INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "private_include"
    REQUIRES app_types PRIV_REQUIRES image_codec heap freertos esp_timer log)
