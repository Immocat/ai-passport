#include "dida_payload.h"

#include <stdio.h>

/* Howard Hinnant's civil-from-days, valid for the uint32 epoch range. */
static void civil_from_days(int64_t z, int *year, unsigned *month, unsigned *day) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int y = (int)yoe + (int)(era * 400);
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    *year = y + (m <= 2);
    *month = m;
    *day = d;
}

bool dida_format_time(uint32_t epoch_utc, int offset_minutes,
                      char *out, size_t out_len) {
    if (!out || out_len == 0) return false;
    int64_t local = (int64_t)epoch_utc + (int64_t)offset_minutes * 60;
    int64_t days = local / 86400;
    int64_t secs = local % 86400;
    if (secs < 0) {
        secs += 86400;
        days -= 1;
    }
    int year;
    unsigned month, day;
    civil_from_days(days, &year, &month, &day);
    int sign = offset_minutes < 0 ? -1 : 1;
    int abs_off = offset_minutes < 0 ? -offset_minutes : offset_minutes;
    int written = snprintf(out, out_len, "%04d-%02u-%02uT%02d:%02d:%02d%c%02d%02d",
                           year, month, day, (int)(secs / 3600),
                           (int)((secs % 3600) / 60), (int)(secs % 60),
                           sign < 0 ? '-' : '+', abs_off / 60, abs_off % 60);
    return written > 0 && (size_t)written < out_len;
}

bool dida_format_utc_response_time(uint32_t epoch_utc, char *out, size_t out_len) {
    if (!out || out_len == 0) return false;
    int64_t days = (int64_t)epoch_utc / 86400;
    int64_t secs = (int64_t)epoch_utc % 86400;
    int year;
    unsigned month, day;
    civil_from_days(days, &year, &month, &day);
    int written = snprintf(out, out_len, "%04d-%02u-%02uT%02d:%02d:%02d.000+0000",
                           year, month, day, (int)(secs / 3600),
                           (int)((secs % 3600) / 60), (int)(secs % 60));
    return written > 0 && (size_t)written < out_len;
}

int dida_build_focus_json(uint32_t start_epoch, uint32_t end_epoch,
                          uint32_t focus_sec, uint32_t pause_sec,
                          char *out, size_t out_len) {
    char start[32];
    char end[32];
    if (!dida_format_time(start_epoch, 8 * 60, start, sizeof(start)) ||
        !dida_format_time(end_epoch, 8 * 60, end, sizeof(end))) {
        return -1;
    }
    int written = snprintf(out, out_len,
        "{\"type\":0,\"startTime\":\"%s\",\"endTime\":\"%s\","
        "\"duration\":%lu,\"pauseDuration\":%lu}",
        start, end, (unsigned long)focus_sec, (unsigned long)pause_sec);
    return (written > 0 && (size_t)written < out_len) ? written : -1;
}
