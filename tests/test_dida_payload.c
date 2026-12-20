#include "dida_payload.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_format_beijing(void) {
    char buf[32];
    assert(dida_format_time(0, 8 * 60, buf, sizeof(buf)));
    assert(strcmp(buf, "1970-01-01T08:00:00+0800") == 0);
    /* 1797773140 UTC == 2026-12-20T13:25:40Z (observed in Dida response). */
    assert(dida_format_time(1797773140U, 8 * 60, buf, sizeof(buf)));
    assert(strcmp(buf, "2026-12-20T21:25:40+0800") == 0);
    /* Leap day. 2024-02-29T00:00:00Z = 1709164800. */
    assert(dida_format_time(1709164800U, 8 * 60, buf, sizeof(buf)));
    assert(strcmp(buf, "2024-02-29T08:00:00+0800") == 0);
    assert(!dida_format_time(0, 480, buf, 10));
}

static void test_format_utc_response(void) {
    char buf[40];
    assert(dida_format_utc_response_time(1797773140U, buf, sizeof(buf)));
    assert(strcmp(buf, "2026-12-20T13:25:40.000+0000") == 0);
}

static void test_payload(void) {
    char buf[256];
    int n = dida_build_focus_json(1797773140U, 1797773140U + 1500 + 300, 1500, 300,
                                  buf, sizeof(buf));
    assert(n > 0);
    assert(strstr(buf, "\"type\":0"));
    assert(strstr(buf, "\"startTime\":\"2026-12-20T21:25:40+0800\""));
    assert(strstr(buf, "\"endTime\":\"2026-12-20T21:55:40+0800\""));
    assert(strstr(buf, "\"duration\":1500"));
    assert(strstr(buf, "\"pauseDuration\":300"));
    assert(strstr(buf, "taskId") == NULL);
    assert(strstr(buf, "note") == NULL);
    assert(dida_build_focus_json(0, 1, 0, 0, buf, 10) == -1);
}

int main(void) {
    test_format_beijing();
    test_format_utc_response();
    test_payload();
    puts("dida_payload: all tests passed");
    return 0;
}
