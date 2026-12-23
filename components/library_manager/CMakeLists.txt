idf_component_register(SRCS "library_manager.c" "cache.c" "cover.c" "cover_png.c"
    INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "private_include"
    REQUIRES storage_module epub_module app_types
    PRIV_REQUIRES image_codec pdf_module settings heap esp_rom)
