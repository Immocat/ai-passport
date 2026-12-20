#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    DIDA_OK = 0,
    DIDA_ERR_NETWORK = -1, /* connect/transport failure: retry later */
    DIDA_ERR_AUTH = -2,    /* 401/403 or missing token */
    DIDA_ERR_CLIENT = -3,  /* other 4xx: server rejected payload */
    DIDA_ERR_SERVER = -4,  /* 5xx / 429: retry later */
    DIDA_ERR_UNKNOWN = -5, /* timeout after send: outcome unknown */
} dida_result_t;

typedef struct {
    uint32_t start_epoch;
    uint32_t end_epoch;
    uint32_t focus_sec;
    uint32_t pause_sec;
} dida_focus_t;

dida_result_t dida_client_create_focus(const dida_focus_t *focus,
                                       char *out_id, size_t out_id_len);

/* Reconciles an ATTEMPTED record by listing focus records around its window. */
dida_result_t dida_client_find_focus(const dida_focus_t *focus, bool *found);
