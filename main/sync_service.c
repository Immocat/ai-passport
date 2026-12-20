#include "sync_service.h"

#include <string.h>

#include "dida_auth.h"
#include "dida_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pomodoro_log.h"
#include "time_sync.h"
#include "wifi_service.h"

static const char *TAG = "sync";

static volatile bool s_prompt_visible;
static volatile int s_prompt_count;
static volatile bool s_syncing;
static volatile int s_pending_count;
static volatile uint32_t s_result_seq;
static volatile bool s_last_pass_ok;
static volatile bool s_last_pass_auth_error;
static volatile bool s_auto_sync_req;
static volatile int s_prompt_answer; /* 0 none, 1 accept, 2 decline */
static volatile bool s_declined_this_conn;

static bool network_ready(void) {
    return wifi_service_connected() && time_sync_is_valid() && dida_auth_has_token();
}

static void run_sync_pass(void) {
    s_syncing = true;
    bool any_ok = false;
    bool any_fail = false;
    bool auth_err = false;
    uint32_t after = 0;
    pomodoro_log_record_t rec;
    while (pomodoro_log_next_pending(after, &rec)) {
        after = rec.seq;
        dida_focus_t focus = {
            .start_epoch = rec.start_epoch,
            .end_epoch = rec.end_epoch,
            .focus_sec = rec.focus_sec,
            .pause_sec = rec.pause_sec,
        };
        if (rec.state == POMODORO_LOG_ATTEMPTED) {
            bool found = false;
            dida_result_t r = dida_client_find_focus(&focus, &found);
            if (r == DIDA_OK && found) {
                pomodoro_log_set_state(rec.seq, POMODORO_LOG_SYNCED);
                any_ok = true;
                continue;
            }
            if (r != DIDA_OK) {
                if (r == DIDA_ERR_AUTH) auth_err = true;
                any_fail = true;
                break;
            }
        } else if (!pomodoro_log_set_state(rec.seq, POMODORO_LOG_ATTEMPTED)) {
            any_fail = true;
            break;
        }

        char id[64];
        dida_result_t r = dida_client_create_focus(&focus, id, sizeof(id));
        if (r == DIDA_OK) {
            pomodoro_log_set_state(rec.seq, POMODORO_LOG_SYNCED);
            any_ok = true;
        } else if (r == DIDA_ERR_CLIENT) {
            pomodoro_log_set_state(rec.seq, POMODORO_LOG_REJECTED);
            any_fail = true;
        } else {
            if (r == DIDA_ERR_AUTH) auth_err = true;
            any_fail = true;
            break;
        }
    }
    s_pending_count = pomodoro_log_count_pending();
    s_syncing = false;
    if (any_ok || any_fail) {
        s_last_pass_ok = !any_fail && s_pending_count == 0;
        s_last_pass_auth_error = auth_err;
        s_result_seq++;
        ESP_LOGI(TAG, "sync pass finished: ok=%d fail=%d auth=%d pending=%d",
                 s_last_pass_ok, any_fail, auth_err, s_pending_count);
    }
}

static void sync_task(void *arg) {
    (void)arg;
    bool was_ready = false;
    while (true) {
        bool ready = network_ready();
        if (was_ready && !ready) {
            s_declined_this_conn = false;
        }
        if (!was_ready && ready) {
            if (s_pending_count > 0 && !s_declined_this_conn) {
                s_prompt_count = s_pending_count;
                s_prompt_visible = true;
            }
        }
        was_ready = ready;

        if (s_auto_sync_req) {
            s_auto_sync_req = false;
            if (ready) {
                run_sync_pass();
                if (s_pending_count > 0 && !s_declined_this_conn) {
                    s_prompt_count = s_pending_count;
                    s_prompt_visible = true;
                }
            }
        }

        int answer = s_prompt_answer;
        if (answer != 0) {
            s_prompt_answer = 0;
            s_prompt_visible = false;
            if (answer == 1) {
                if (ready && s_pending_count > 0) run_sync_pass();
            } else {
                s_declined_this_conn = true;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void sync_service_init(void) {
    s_pending_count = pomodoro_log_count_pending();
    xTaskCreate(sync_task, "pomo_sync", 10240, NULL, 3, NULL);
}

void sync_service_on_focus_complete(uint32_t start_epoch, uint32_t end_epoch,
                                    uint32_t focus_sec, uint32_t pause_sec,
                                    uint16_t planned_min, uint16_t pause_count) {
    if (start_epoch == 0 || end_epoch == 0 || end_epoch < start_epoch) {
        ESP_LOGW(TAG, "record skipped: invalid timestamps");
        return;
    }
    pomodoro_log_record_t rec = {
        .start_epoch = start_epoch,
        .end_epoch = end_epoch,
        .focus_sec = focus_sec,
        .pause_sec = pause_sec,
        .planned_min = planned_min,
        .pause_count = pause_count,
    };
    uint32_t seq = 0;
    if (!pomodoro_log_append(&rec, &seq)) {
        ESP_LOGE(TAG, "failed to append local record");
        return;
    }
    s_pending_count++;
    ESP_LOGI(TAG, "record #%lu saved (%lus focus, %lus pause)",
             (unsigned long)seq, (unsigned long)focus_sec, (unsigned long)pause_sec);
    s_auto_sync_req = true;
}

void sync_service_get_status(sync_status_t *out) {
    if (!out) return;
    out->prompt_visible = s_prompt_visible;
    out->prompt_count = s_prompt_count;
    out->syncing = s_syncing;
    out->pending_count = s_pending_count;
    out->result_seq = s_result_seq;
    out->last_pass_ok = s_last_pass_ok;
    out->last_pass_auth_error = s_last_pass_auth_error;
}

void sync_service_prompt_answer(bool accept) {
    s_prompt_answer = accept ? 1 : 2;
}
