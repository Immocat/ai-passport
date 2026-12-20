#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool prompt_visible;
    int prompt_count;
    bool syncing;
    int pending_count;
    uint32_t result_seq;      /* increments when a sync pass finishes */
    bool last_pass_ok;
    bool last_pass_auth_error;
} sync_status_t;

void sync_service_init(void);

/* Appends a completed focus record to the local log and requests auto-sync. */
void sync_service_on_focus_complete(uint32_t start_epoch, uint32_t end_epoch,
                                    uint32_t focus_sec, uint32_t pause_sec,
                                    uint16_t planned_min, uint16_t pause_count);

void sync_service_get_status(sync_status_t *out);
void sync_service_prompt_answer(bool accept);
