#include "storage_module.h"
#include <dirent.h>
#include <sys/stat.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <string.h>
#include "driver/sdspi_host.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

static sdmmc_card_t *card;
static bool bus_ready;

static int compare_paths(const void *a, const void *b)
{
    return strcasecmp(a, b);
}

esp_err_t storage_scan(library_t *library)
{
    library->count = 0;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    if (!bus_ready) {
        spi_bus_config_t bus = {.mosi_io_num = 15, .miso_io_num = 16, .sclk_io_num = 11,
                                .quadwp_io_num = -1, .quadhd_io_num = -1};
        esp_err_t err = spi_bus_initialize(host.slot, &bus, SPI_DMA_CH_AUTO);
        if (err != ESP_OK) return err;
        bus_ready = true;
    }
    esp_err_t err = storage_unmount();
    if (err != ESP_OK) return err;
    sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev.host_id = host.slot;
    dev.gpio_cs = 42;
    esp_vfs_fat_sdmmc_mount_config_t cfg = {.max_files = 4, .format_if_mount_failed = false};
    err = esp_vfs_fat_sdspi_mount("/sdcard", &host, &dev, &cfg, &card);
    if (err != ESP_OK) return err;

    DIR *dir = opendir(BOOK_DIR);
    if (!dir) return errno == ENOENT ? ESP_OK : ESP_FAIL;
    struct dirent *entry;
    while (library->count < BOOK_LIMIT && (entry = readdir(dir))) {
        const char *ext = strrchr(entry->d_name, '.');
        if (entry->d_type == DT_DIR || entry->d_name[0] == '.' || !ext || strcasecmp(ext, ".epub")) continue;
        int n = snprintf(library->path[library->count], BOOK_PATH_SIZE, BOOK_DIR "%s", entry->d_name);
        if (n > 0 && n < BOOK_PATH_SIZE) library->count++;
    }
    closedir(dir);
    qsort(library->path, library->count, BOOK_PATH_SIZE, compare_paths);
    return ESP_OK;
}

esp_err_t storage_prepare_books(void)
{
    if (!card) return ESP_ERR_INVALID_STATE;
    if (mkdir("/sdcard/books", 0755) != 0 && errno != EEXIST) return ESP_FAIL;
    DIR *dir = opendir(BOOK_DIR);
    if (!dir) return ESP_FAIL;
    closedir(dir);
    return ESP_OK;
}


esp_err_t storage_unmount(void)
{
    if (!card) return ESP_OK;
    esp_err_t err = esp_vfs_fat_sdcard_unmount("/sdcard", card);
    if (err == ESP_OK) card = NULL;
    return err;
}
