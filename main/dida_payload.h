#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Formats epoch seconds as "YYYY-MM-DDTHH:MM:SS+HHMM" with the given offset. */
bool dida_format_time(uint32_t epoch_utc, int offset_minutes,
                      char *out, size_t out_len);

/* "YYYY-MM-DDTHH:MM:SS.000+0000" as returned by Dida for UTC timestamps. */
bool dida_format_utc_response_time(uint32_t epoch_utc, char *out, size_t out_len);

/* Builds the POST /open/v1/focus JSON body for a completed focus record. */
int dida_build_focus_json(uint32_t start_epoch, uint32_t end_epoch,
                          uint32_t focus_sec, uint32_t pause_sec,
                          char *out, size_t out_len);
