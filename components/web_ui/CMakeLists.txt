idf_component_register(SRCS "web_ui.c" "book_files.c" INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "private_include" EMBED_TXTFILES "www/index.html"
    PRIV_REQUIRES esp_http_server storage_module library_manager epub_module esp_timer heap)
