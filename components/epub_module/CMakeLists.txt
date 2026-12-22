idf_component_register(SRCS "epub_module.c" "epub_rich.c" "epub_contents.c" "epub_zip.c" "epub_xml.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "private_include"
                       REQUIRES app_types
                       PRIV_REQUIRES esp_rom heap)
