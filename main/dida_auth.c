#include "dida_auth.h"

#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#define AUTH_NVS_NS  "dida_auth"
#define AUTH_NVS_KEY "token"
#define TOKEN_MAX    255

static const char *TAG = "dida_auth";
static char s_token[TOKEN_MAX + 1];

bool dida_auth_set_token(const char *token) {
    if (!token) token = "";
    size_t len = strlen(token);
    if (len > TOKEN_MAX) return false;
    nvs_handle_t nvs;
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) return false;
    err = nvs_open(AUTH_NVS_NS, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return false;
    }
    if (len == 0) {
        err = nvs_erase_key(nvs, AUTH_NVS_KEY);
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    } else {
        err = nvs_set_str(nvs, AUTH_NVS_KEY, token);
    }
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "token save failed: %s", esp_err_to_name(err));
        return false;
    }
    memcpy(s_token, token, len + 1);
    return true;
}

void dida_auth_init(void) {
    memset(s_token, 0, sizeof(s_token));
    nvs_handle_t nvs;
    esp_err_t err = nvs_flash_init();
    if (err == ESP_OK) err = nvs_open(AUTH_NVS_NS, NVS_READONLY, &nvs);
    if (err == ESP_OK) {
        size_t len = sizeof(s_token);
        if (nvs_get_str(nvs, AUTH_NVS_KEY, s_token, &len) != ESP_OK) {
            s_token[0] = '\0';
        }
        nvs_close(nvs);
    }

    const char *dev = CONFIG_DIDA365_API_TOKEN;
    if (dev && dev[0] != '\0' && strcmp(dev, s_token) != 0) {
        if (dida_auth_set_token(dev)) {
            ESP_LOGI(TAG, "stored development API token from build config");
        }
    }
    if (s_token[0] != '\0') {
        ESP_LOGI(TAG, "Dida365 token loaded (%u chars)", (unsigned)strlen(s_token));
    } else {
        ESP_LOGW(TAG, "no Dida365 token configured");
    }
}

bool dida_auth_has_token(void) {
    return s_token[0] != '\0';
}

const char *dida_auth_token(void) {
    return s_token;
}
