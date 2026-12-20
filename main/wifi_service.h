#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WIFI_STATUS_STARTING = 0,
    WIFI_STATUS_CONNECTING,
    WIFI_STATUS_PORTAL,
    WIFI_STATUS_CONNECTED,
} wifi_status_t;

void wifi_service_init(void);
bool wifi_service_connected(void);
bool wifi_service_portal_active(void);
wifi_status_t wifi_service_status(void);
void wifi_service_get_ip(char *buf, size_t len);
void wifi_service_get_portal_url(char *buf, size_t len);
void wifi_service_get_portal_ssid(char *buf, size_t len);

#ifdef __cplusplus
}
#endif
