#include "dida_client.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dida_auth.h"
#include "dida_payload.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"

#define API_BASE "https://api.dida365.com/open/v1"
#define RESP_BUF_SIZE 2048

static const char *TAG = "dida_client";

static dida_result_t classify_status(int status) {
    if (status == 200 || status == 201) return DIDA_OK;
    if (status == 401 || status == 403) return DIDA_ERR_AUTH;
    if (status == 429 || status >= 500) return DIDA_ERR_SERVER;
    if (status >= 400 && status < 500) return DIDA_ERR_CLIENT;
    return DIDA_ERR_UNKNOWN;
}

static dida_result_t http_request(esp_http_client_method_t method, const char *url,
                                  const char *body, char *resp, size_t resp_len,
                                  int *out_status) {
    const char *token = dida_auth_token();
    if (!token || token[0] == '\0') return DIDA_ERR_AUTH;

    esp_http_client_config_t cfg = {
        .url = url,
        .method = method,
        .timeout_ms = 20000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 1024,
        .buffer_size_tx = 512,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return DIDA_ERR_NETWORK;

    char auth[300];
    snprintf(auth, sizeof(auth), "Bearer %s", token);
    esp_http_client_set_header(client, "Authorization", auth);
    esp_http_client_set_header(client, "Accept", "application/json");
    if (body) esp_http_client_set_header(client, "Content-Type", "application/json");

    int body_len = body ? (int)strlen(body) : 0;
    esp_err_t err = esp_http_client_open(client, body ? body_len : 0);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "connect failed: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return DIDA_ERR_NETWORK;
    }
    if (body && body_len > 0) {
        int written = esp_http_client_write(client, body, body_len);
        if (written != body_len) {
            ESP_LOGW(TAG, "write failed (%d)", written);
            esp_http_client_close(client);
            esp_http_client_cleanup(client);
            return DIDA_ERR_UNKNOWN;
        }
    }
    if (esp_http_client_fetch_headers(client) < 0) {
        ESP_LOGW(TAG, "fetch headers failed");
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return DIDA_ERR_UNKNOWN;
    }
    int status = esp_http_client_get_status_code(client);
    if (out_status) *out_status = status;

    size_t total = 0;
    if (resp && resp_len > 1) {
        while (total < resp_len - 1) {
            int n = esp_http_client_read(client, resp + total, (int)(resp_len - 1 - total));
            if (n <= 0) break;
            total += (size_t)n;
        }
        resp[total] = '\0';
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    dida_result_t result = classify_status(status);
    ESP_LOGI(TAG, "HTTP %d (%s)", status,
             result == DIDA_OK ? "ok" : (result == DIDA_ERR_AUTH ? "auth" :
             (result == DIDA_ERR_CLIENT ? "client" :
             (result == DIDA_ERR_SERVER ? "server" : "other"))));
    return result;
}

dida_result_t dida_client_create_focus(const dida_focus_t *focus,
                                       char *out_id, size_t out_id_len) {
    if (!focus) return DIDA_ERR_CLIENT;
    if (out_id && out_id_len) out_id[0] = '\0';
    char body[384];
    if (dida_build_focus_json(focus->start_epoch, focus->end_epoch,
                              focus->focus_sec, focus->pause_sec,
                              body, sizeof(body)) < 0) {
        return DIDA_ERR_CLIENT;
    }
    char resp[RESP_BUF_SIZE];
    int status = 0;
    dida_result_t result = http_request(HTTP_METHOD_POST,
                                        API_BASE "/focus", body,
                                        resp, sizeof(resp), &status);
    if (result == DIDA_OK && out_id && out_id_len) {
        const char *p = strstr(resp, "\"id\":\"");
        if (p) {
            p += 6;
            size_t i = 0;
            while (p[i] && p[i] != '"' && i + 1 < out_id_len) {
                out_id[i] = p[i];
                i++;
            }
            out_id[i] = '\0';
        }
    }
    return result;
}

dida_result_t dida_client_find_focus(const dida_focus_t *focus, bool *found) {
    if (found) *found = false;
    if (!focus) return DIDA_ERR_CLIENT;
    uint32_t from = focus->start_epoch > 6 * 3600 ? focus->start_epoch - 6 * 3600 : 0;
    uint32_t to = focus->end_epoch + 6 * 3600;
    char from_s[32];
    char to_s[32];
    if (!dida_format_time(from, 8 * 60, from_s, sizeof(from_s)) ||
        !dida_format_time(to, 8 * 60, to_s, sizeof(to_s))) {
        return DIDA_ERR_CLIENT;
    }
    for (char *c = from_s; *c; c++) {
        if (*c == '+') *c = ' ';
    }
    for (char *c = to_s; *c; c++) {
        if (*c == '+') *c = ' ';
    }
    /* Percent-encode the '+' placeholders as %2B. */
    char from_enc[64];
    char to_enc[64];
    size_t j = 0;
    for (size_t i = 0; from_s[i] && j + 4 < sizeof(from_enc); i++) {
        if (from_s[i] == ' ') {
            memcpy(from_enc + j, "%2B", 3);
            j += 3;
        } else {
            from_enc[j++] = from_s[i];
        }
    }
    from_enc[j] = '\0';
    j = 0;
    for (size_t i = 0; to_s[i] && j + 4 < sizeof(to_enc); i++) {
        if (to_s[i] == ' ') {
            memcpy(to_enc + j, "%2B", 3);
            j += 3;
        } else {
            to_enc[j++] = to_s[i];
        }
    }
    to_enc[j] = '\0';

    char url[256];
    snprintf(url, sizeof(url), API_BASE "/focus?from=%s&to=%s&type=0",
             from_enc, to_enc);
    char resp[RESP_BUF_SIZE];
    int status = 0;
    dida_result_t result = http_request(HTTP_METHOD_GET, url, NULL,
                                        resp, sizeof(resp), &status);
    if (result != DIDA_OK) return result;

    char start_utc[40];
    char end_utc[40];
    if (!dida_format_utc_response_time(focus->start_epoch, start_utc, sizeof(start_utc)) ||
        !dida_format_utc_response_time(focus->end_epoch, end_utc, sizeof(end_utc))) {
        return DIDA_ERR_CLIENT;
    }
    if (found && strstr(resp, start_utc) && strstr(resp, end_utc)) *found = true;
    return DIDA_OK;
}
