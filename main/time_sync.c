#include "time_sync.h"

#include <stdlib.h>
#include <time.h>

#include "esp_netif_sntp.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define SNTP_WAIT_MS 15000
#define VALID_EPOCH_MIN 1700000000U

static const char *TAG = "time_sync";
static volatile bool s_wifi_connected;
static volatile bool s_valid;
static bool s_sntp_inited;

static void time_sync_task(void *arg) {
    (void)arg;
    while (true) {
        if (!s_wifi_connected) {
            if (s_sntp_inited) {
                esp_netif_sntp_deinit();
                s_sntp_inited = false;
            }
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        if (s_valid) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        if (!s_sntp_inited) {
            esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("ntp.aliyun.com");
            config.start = true;
            config.smooth_sync = false;
            esp_err_t err = esp_netif_sntp_init(&config);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "SNTP init failed: %s", esp_err_to_name(err));
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            s_sntp_inited = true;
            ESP_LOGI(TAG, "waiting for SNTP time sync");
        }
        esp_err_t err = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(SNTP_WAIT_MS));
        time_t now = time(NULL);
        if (err == ESP_OK && (uint32_t)now >= VALID_EPOCH_MIN) {
            s_valid = true;
            struct tm tm_now;
            localtime_r(&now, &tm_now);
            ESP_LOGI(TAG, "time synced: %04d-%02d-%02d %02d:%02d:%02d",
                     tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
                     tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec);
            continue;
        }
        ESP_LOGW(TAG, "SNTP sync failed/timeout; retrying");
        esp_netif_sntp_deinit();
        s_sntp_inited = false;
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

void time_sync_init(void) {
    setenv("TZ", "CST-8", 1);
    tzset();
    xTaskCreate(time_sync_task, "time_sync", 3072, NULL, 3, NULL);
}

void time_sync_set_wifi_connected(bool connected) {
    s_wifi_connected = connected;
}

bool time_sync_is_valid(void) {
    return s_valid;
}

uint32_t time_sync_now_epoch(void) {
    if (!s_valid) return 0;
    time_t now = time(NULL);
    return (uint32_t)now >= VALID_EPOCH_MIN ? (uint32_t)now : 0;
}
