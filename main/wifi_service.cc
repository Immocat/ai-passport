#include "wifi_service.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <string>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ssid_manager.h"
#include "time_sync.h"
#include "wifi_manager.h"

namespace {

constexpr const char *kTAG = "wifi_service";

std::atomic<bool> s_connected{false};
std::atomic<bool> s_portal{false};
std::atomic<bool> s_connecting{false};
std::mutex s_text_mutex;
std::string s_ip;
std::string s_portal_url;
std::string s_portal_ssid;

void wifi_event_cb(WifiEvent event, const std::string &data) {
    auto &manager = WifiManager::GetInstance();
    switch (event) {
        case WifiEvent::Scanning:
            s_connecting.store(true);
            break;
        case WifiEvent::Connecting:
            s_connecting.store(true);
            break;
        case WifiEvent::Connected: {
            s_connected.store(true);
            s_portal.store(false);
            s_connecting.store(false);
            {
                std::lock_guard<std::mutex> lock(s_text_mutex);
                s_ip = manager.GetIpAddress();
            }
            ESP_LOGI(kTAG, "Wi-Fi connected: %s, IP=%s", data.c_str(),
                     manager.GetIpAddress().c_str());
            manager.SetPowerSaveLevel(WifiPowerSaveLevel::PERFORMANCE);
            time_sync_set_wifi_connected(true);
            break;
        }
        case WifiEvent::Disconnected:
            s_connected.store(false);
            time_sync_set_wifi_connected(false);
            ESP_LOGW(kTAG, "Wi-Fi disconnected");
            break;
        case WifiEvent::ConfigModeEnter:
            s_portal.store(true);
            s_connected.store(false);
            s_connecting.store(false);
            {
                std::lock_guard<std::mutex> lock(s_text_mutex);
                s_portal_url = manager.GetApWebUrl();
                s_portal_ssid = manager.GetApSsid();
            }
            time_sync_set_wifi_connected(false);
            ESP_LOGI(kTAG, "Wi-Fi setup portal started");
            break;
        case WifiEvent::ConfigModeExit:
            s_portal.store(false);
            break;
    }
}

void connection_watchdog_task(void *arg) {
    (void)arg;
    int waited = 0;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (s_connected.load() || s_portal.load()) {
            waited = 0;
            continue;
        }
        if (++waited >= 30) {
            waited = 0;
            ESP_LOGW(kTAG, "no usable network after 30 s; opening setup portal");
            WifiManager::GetInstance().StartConfigAp();
        }
    }
}

}  // namespace

extern "C" void wifi_service_init(void) {
    auto &manager = WifiManager::GetInstance();
    WifiManagerConfig config;
    config.ssid_prefix = "FoloToy-AI-Passport";
    config.fixed_ap_ssid = "FoloToy-AI-Passport";
    config.language = "zh-CN";
    config.station_hostname = "ai-passport";
    config.station_scan_min_interval_seconds = 5;
    config.station_scan_max_interval_seconds = 30;
    if (!manager.Initialize(config)) {
        ESP_LOGE(kTAG, "Wi-Fi manager init failed");
        return;
    }
    manager.SetEventCallback(wifi_event_cb);

    const auto &saved = SsidManager::GetInstance().GetSsidList();
    if (saved.empty()) {
        manager.StartConfigAp();
    } else {
        manager.StartStation();
        xTaskCreate(connection_watchdog_task, "wifi_guard", 3072, NULL, 3, NULL);
    }
}

extern "C" bool wifi_service_connected(void) {
    return s_connected.load();
}

extern "C" bool wifi_service_portal_active(void) {
    return s_portal.load();
}

extern "C" wifi_status_t wifi_service_status(void) {
    if (s_connected.load()) return WIFI_STATUS_CONNECTED;
    if (s_portal.load()) return WIFI_STATUS_PORTAL;
    if (s_connecting.load()) return WIFI_STATUS_CONNECTING;
    return WIFI_STATUS_STARTING;
}

extern "C" void wifi_service_get_ip(char *buf, size_t len) {
    if (!buf || len == 0) return;
    std::lock_guard<std::mutex> lock(s_text_mutex);
    snprintf(buf, len, "%s", s_ip.c_str());
}

extern "C" void wifi_service_get_portal_url(char *buf, size_t len) {
    if (!buf || len == 0) return;
    std::lock_guard<std::mutex> lock(s_text_mutex);
    snprintf(buf, len, "%s", s_portal_url.empty() ? "http://192.168.4.1" : s_portal_url.c_str());
}

extern "C" void wifi_service_get_portal_ssid(char *buf, size_t len) {
    if (!buf || len == 0) return;
    std::lock_guard<std::mutex> lock(s_text_mutex);
    snprintf(buf, len, "%s", s_portal_ssid.c_str());
}
