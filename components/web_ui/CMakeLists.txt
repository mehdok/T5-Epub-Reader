idf_component_register(SRCS "web_ui.c" "book_files.c" INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "private_include" EMBED_TXTFILES "www/index.html" "www/prepare.js"
    EMBED_FILES "www/pdfjs/pdf.min.mjs.gz" "www/pdfjs/pdf.worker.min.mjs.gz" "www/pdfjs/LICENSE"
    PRIV_REQUIRES app_types pdf_module esp_http_server storage_module library_manager epub_module esp_timer heap)
