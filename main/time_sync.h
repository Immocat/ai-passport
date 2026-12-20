#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void time_sync_init(void);
void time_sync_set_wifi_connected(bool connected);
bool time_sync_is_valid(void);
/* UTC epoch seconds, or 0 when the clock has not been synchronized. */
uint32_t time_sync_now_epoch(void);

#ifdef __cplusplus
}
#endif
