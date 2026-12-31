#include "provision_networks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MAX_SECURE_NETWORKS 6

static const char *TAG = "PROV_SCAN";
static wifi_ap_record_t secure_networks[MAX_SECURE_NETWORKS];
static uint16_t secure_network_count;
static bool scan_cache_ready;
static volatile bool scan_in_progress;

static bool append_char(char *out, size_t out_len, size_t *used, char ch) {
    if (*used + 1 >= out_len) return false;
    out[(*used)++] = ch;
    out[*used] = '\0';
    return true;
}

static bool append_ssid_json(char *out, size_t out_len, size_t *used, const uint8_t *ssid) {
    if (!append_char(out, out_len, used, '"')) return false;
    for (size_t i = 0; i < 32 && ssid[i] != '\0'; i++) {
        unsigned char ch = ssid[i];
        if (ch == '"' || ch == '\\') {
            if (!append_char(out, out_len, used, '\\') || !append_char(out, out_len, used, (char)ch)) return false;
        } else if (ch >= 0x20) {
            if (!append_char(out, out_len, used, (char)ch)) return false;
        }
    }
    return append_char(out, out_len, used, '"');
}

static esp_err_t refresh_network_cache(void) {
    wifi_scan_config_t config = { .show_hidden = false, .scan_type = WIFI_SCAN_TYPE_ACTIVE };
    esp_err_t err = esp_wifi_scan_start(&config, true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi scan failed: %s", esp_err_to_name(err));
        return err;
    }

    uint16_t found = 0;
    err = esp_wifi_scan_get_ap_num(&found);
    if (err != ESP_OK) return err;
    wifi_ap_record_t *records = calloc(32, sizeof(*records));
    if (records == NULL) return ESP_ERR_NO_MEM;
    uint16_t read_count = found < 32 ? found : 32;
    if (read_count > 0) {
        err = esp_wifi_scan_get_ap_records(&read_count, records);
        if (err != ESP_OK) {
            free(records);
            return err;
        }
    }

    secure_network_count = 0;
    for (uint16_t i = 0; i < read_count && secure_network_count < MAX_SECURE_NETWORKS; i++) {
        if (records[i].ssid[0] == '\0' || records[i].authmode == WIFI_AUTH_OPEN) continue;
        secure_networks[secure_network_count++] = records[i];
    }
    free(records);
    scan_cache_ready = true;
    ESP_LOGI(TAG, "Wi-Fi scan complete: %u secured network(s) available to provision", secure_network_count);
    return ESP_OK;
}

static void network_scan_task(void *arg) {
    (void)arg;
    refresh_network_cache();
    scan_in_progress = false;
    vTaskDelete(NULL);
}

esp_err_t provision_networks_start_scan(void) {
    if (scan_in_progress || scan_cache_ready) return ESP_OK;
    scan_in_progress = true;
    BaseType_t result = xTaskCreate(network_scan_task, "prov_scan", 4096, NULL, 4, NULL);
    if (result != pdPASS) {
        scan_in_progress = false;
        ESP_LOGE(TAG, "Could not create Wi-Fi scan task");
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "Started secured Wi-Fi scan task");
    return ESP_OK;
}

int provision_networks_json(char *out, size_t out_len, bool refresh) {
    if (out == NULL || out_len < 3) return -1;
    if (refresh || !scan_cache_ready) {
        if (scan_in_progress) {
            for (int i = 0; i < 100 && scan_in_progress; i++) vTaskDelay(pdMS_TO_TICKS(100));
        } else if (refresh_network_cache() != ESP_OK && !scan_cache_ready) {
            return -1;
        }
        if (!scan_cache_ready) return -1;
    }

    size_t used = 0;
    out[0] = '\0';
    if (!append_char(out, out_len, &used, '[')) return -1;
    for (uint16_t i = 0; i < secure_network_count; i++) {
        if (i > 0 && !append_char(out, out_len, &used, ',')) return -1;
        if (!append_ssid_json(out, out_len, &used, secure_networks[i].ssid)) return -1;
    }
    if (!append_char(out, out_len, &used, ']')) return -1;
    return (int)used;
}
