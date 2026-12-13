#include "wifi_module.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include <stdio.h>
#include <string.h>

static esp_netif_t *ap;
static bool initialized;

void wifi_module_stop(void)
{
    if (initialized) {
        esp_wifi_stop();
        esp_wifi_deinit();
        initialized = false;
    }
}

esp_err_t wifi_module_start(wifi_access_t *access)
{
    esp_err_t err;
    if (!ap) {
        err = esp_netif_init();
        if (err != ESP_OK) return err;
        err = esp_event_loop_create_default();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
        ap = esp_netif_create_default_wifi_ap();
        if (!ap) return ESP_ERR_NO_MEM;
    }
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = 0;
    err = esp_wifi_init(&init);
    if (err != ESP_OK) return err;
    initialized = true;
    wifi_config_t config = { .ap = {.channel = 6, .max_connection = 1, .authmode = WIFI_AUTH_WPA2_PSK} };
    uint8_t mac[6];
    if ((err = esp_wifi_set_storage(WIFI_STORAGE_RAM)) != ESP_OK ||
        (err = esp_wifi_set_mode(WIFI_MODE_AP)) != ESP_OK ||
        (err = esp_wifi_get_mac(WIFI_IF_AP, mac)) != ESP_OK) goto fail;
    snprintf(access->ssid, sizeof(access->ssid), "Reader-%02X%02X", mac[4], mac[5]);
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    for (unsigned i = 0; i < 12; ++i) access->password[i] = alphabet[esp_random() & 31];
    access->password[12] = 0;
    strcpy((char *)config.ap.ssid, access->ssid);
    strcpy((char *)config.ap.password, access->password);
    esp_netif_ip_info_t ip;
    if ((err = esp_wifi_set_config(WIFI_IF_AP, &config)) != ESP_OK ||
        (err = esp_wifi_start()) != ESP_OK ||
        (err = esp_netif_get_ip_info(ap, &ip)) != ESP_OK) goto fail;
    snprintf(access->address, sizeof(access->address), IPSTR, IP2STR(&ip.ip));
    return ESP_OK;
fail:
    wifi_module_stop();
    return err;
}
