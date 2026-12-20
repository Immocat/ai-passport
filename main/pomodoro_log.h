#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define POMODORO_LOG_PARTITION_LABEL "pomo_log"
#define POMODORO_LOG_SECTOR_SIZE 4096U
#define POMODORO_LOG_RECORD_SIZE 64U
#define POMODORO_LOG_RECORDS_PER_SECTOR \
    (POMODORO_LOG_SECTOR_SIZE / POMODORO_LOG_RECORD_SIZE)

typedef enum {
    POMODORO_LOG_PENDING = 0,   /* never attempted */
    POMODORO_LOG_ATTEMPTED = 1, /* POST may have reached server; reconcile first */
    POMODORO_LOG_SYNCED = 2,    /* confirmed on Dida365; slot reclaimable */
    POMODORO_LOG_REJECTED = 3,  /* server rejected; kept locally, not auto-retried */
} pomodoro_log_state_t;

typedef struct {
    uint32_t seq;
    uint32_t start_epoch; /* UTC seconds */
    uint32_t end_epoch;   /* UTC seconds */
    uint32_t focus_sec;   /* active focus seconds (planned at completion) */
    uint32_t pause_sec;   /* total paused seconds */
    uint16_t planned_min;
    uint16_t pause_count;
    uint16_t retries;
    uint16_t last_error;
    uint32_t flags;
    pomodoro_log_state_t state;
} pomodoro_log_record_t;

typedef struct {
    void *ctx;
    int (*read)(void *ctx, size_t offset, void *buf, size_t len);
    int (*write)(void *ctx, size_t offset, const void *buf, size_t len);
    int (*erase)(void *ctx, size_t offset, size_t len);
} pomodoro_log_io_t;

/* Bind storage and validate geometry. Returns false on bad args/IO. */
bool pomodoro_log_bind(const pomodoro_log_io_t *io, size_t partition_bytes);

/* Count records still needing sync (PENDING + ATTEMPTED). */
int pomodoro_log_count_pending(void);

/* Append a new PENDING record, assigns *out_seq. Never drops synced slots
 * unless the partition has no erased/reclaimable slot, in which case the
 * oldest sector is erased (up to 64 oldest records dropped). */
bool pomodoro_log_append(const pomodoro_log_record_t *rec, uint32_t *out_seq);

/* Oldest PENDING/ATTEMPTED record with seq > after_seq. */
bool pomodoro_log_next_pending(uint32_t after_seq, pomodoro_log_record_t *out);

bool pomodoro_log_find(uint32_t seq, pomodoro_log_record_t *out);
bool pomodoro_log_set_state(uint32_t seq, pomodoro_log_state_t state);
