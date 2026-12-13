idf_component_register(SRCS "storage_module.c" INCLUDE_DIRS "include"
    PRIV_REQUIRES fatfs sdmmc esp_driver_sdspi esp_driver_spi)
