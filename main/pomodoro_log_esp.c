#include "pomodoro_log_esp.h"

#include "esp_partition.h"
#include "esp_log.h"
#include "pomodoro_log.h"

static const char *TAG = "pomo_log";
static const esp_partition_t *s_part;

static int io_read(void *ctx, size_t offset, void *buf, size_t len) {
    (void)ctx;
    return esp_partition_read(s_part, offset, buf, len) == ESP_OK ? 0 : -1;
}

static int io_write(void *ctx, size_t offset, const void *buf, size_t len) {
    (void)ctx;
    return esp_partition_write(s_part, offset, buf, len) == ESP_OK ? 0 : -1;
}

static int io_erase(void *ctx, size_t offset, size_t len) {
    (void)ctx;
    return esp_partition_erase_range(s_part, offset, len) == ESP_OK ? 0 : -1;
}

bool pomodoro_log_init(void) {
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40,
                                      POMODORO_LOG_PARTITION_LABEL);
    if (!s_part) {
        ESP_LOGE(TAG, "partition %s not found", POMODORO_LOG_PARTITION_LABEL);
        return false;
    }
    pomodoro_log_io_t io = {
        .ctx = NULL,
        .read = io_read,
        .write = io_write,
        .erase = io_erase,
    };
    bool ok = pomodoro_log_bind(&io, s_part->size);
    if (ok) {
        ESP_LOGI(TAG, "log ready: %u KiB, %d pending", (unsigned)(s_part->size / 1024),
                 pomodoro_log_count_pending());
    }
    return ok;
}
