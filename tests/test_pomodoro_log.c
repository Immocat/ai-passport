#include "pomodoro_log.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t *mem;
    size_t size;
    int fail_writes;
} ram_io_t;

static int ram_read(void *ctx, size_t off, void *buf, size_t len) {
    ram_io_t *r = ctx;
    if (off + len > r->size) return -1;
    memcpy(buf, r->mem + off, len);
    return 0;
}

static int ram_write(void *ctx, size_t off, const void *buf, size_t len) {
    ram_io_t *r = ctx;
    if (off + len > r->size) return -1;
    if (r->fail_writes > 0) {
        r->fail_writes--;
        return -1;
    }
    memcpy(r->mem + off, buf, len);
    return 0;
}

static int ram_erase(void *ctx, size_t off, size_t len) {
    ram_io_t *r = ctx;
    if (off + len > r->size) return -1;
    memset(r->mem + off, 0xFF, len);
    return 0;
}

static pomodoro_log_record_t sample(uint32_t start) {
    pomodoro_log_record_t rec = {
        .start_epoch = start,
        .end_epoch = start + 1500,
        .focus_sec = 1500,
        .pause_sec = 0,
        .planned_min = 25,
        .pause_count = 0,
    };
    return rec;
}

static void test_append_iterate_and_states(void) {
    static uint8_t mem[512 * 1024];
    memset(mem, 0xFF, sizeof(mem));
    ram_io_t ram = { .mem = mem, .size = sizeof(mem) };
    pomodoro_log_io_t io = { &ram, ram_read, ram_write, ram_erase };
    assert(pomodoro_log_bind(&io, sizeof(mem)));
    assert(pomodoro_log_count_pending() == 0);

    uint32_t seq;
    for (int i = 0; i < 3; i++) {
        pomodoro_log_record_t r = sample(1700000000U + (uint32_t)i * 3600);
        r.pause_sec = (uint32_t)i * 10;
        r.pause_count = (uint16_t)i;
        assert(pomodoro_log_append(&r, &seq));
        assert(seq == (uint32_t)(i + 1));
    }
    assert(pomodoro_log_count_pending() == 3);

    pomodoro_log_record_t out;
    assert(pomodoro_log_next_pending(0, &out) && out.seq == 1);
    assert(out.pause_sec == 0 && out.planned_min == 25);
    assert(pomodoro_log_next_pending(1, &out) && out.seq == 2);
    assert(out.pause_sec == 10 && out.pause_count == 1);
    assert(pomodoro_log_next_pending(2, &out) && out.seq == 3);
    assert(!pomodoro_log_next_pending(3, &out));

    assert(pomodoro_log_set_state(1, POMODORO_LOG_ATTEMPTED));
    assert(pomodoro_log_count_pending() == 3);
    assert(pomodoro_log_set_state(1, POMODORO_LOG_SYNCED));
    assert(pomodoro_log_set_state(2, POMODORO_LOG_REJECTED));
    assert(pomodoro_log_count_pending() == 1);
    assert(pomodoro_log_next_pending(0, &out) && out.seq == 3);
    assert(pomodoro_log_find(2, &out) && out.state == POMODORO_LOG_REJECTED);
    /* Cannot go back from terminal state. */
    assert(!pomodoro_log_set_state(1, POMODORO_LOG_PENDING));
    assert(!pomodoro_log_set_state(3, POMODORO_LOG_PENDING));

    /* New append continues sequence. */
    pomodoro_log_record_t r = sample(1700003600);
    assert(pomodoro_log_append(&r, &seq) && seq == 4);
    assert(pomodoro_log_count_pending() == 2);
}

static void test_corruption_detected(void) {
    static uint8_t mem[2 * POMODORO_LOG_SECTOR_SIZE];
    memset(mem, 0xFF, sizeof(mem));
    ram_io_t ram = { .mem = mem, .size = sizeof(mem) };
    pomodoro_log_io_t io = { &ram, ram_read, ram_write, ram_erase };
    assert(pomodoro_log_bind(&io, sizeof(mem)));
    pomodoro_log_record_t r = sample(1700000000);
    uint32_t seq;
    assert(pomodoro_log_append(&r, &seq));
    mem[12] ^= 0x01; /* flip a payload bit */
    assert(pomodoro_log_count_pending() == 0);
    assert(!pomodoro_log_find(seq, &r));
}

static void test_wrap_reclaims_synced_sector(void) {
    enum { SLOTS = 2 * POMODORO_LOG_RECORDS_PER_SECTOR };
    static uint8_t mem[2 * POMODORO_LOG_SECTOR_SIZE];
    memset(mem, 0xFF, sizeof(mem));
    ram_io_t ram = { .mem = mem, .size = sizeof(mem) };
    pomodoro_log_io_t io = { &ram, ram_read, ram_write, ram_erase };
    assert(pomodoro_log_bind(&io, sizeof(mem)));
    uint32_t seq;
    for (int i = 0; i < SLOTS; i++) {
        pomodoro_log_record_t r = sample(1700000000U + (uint32_t)i);
        assert(pomodoro_log_append(&r, &seq));
    }
    assert(pomodoro_log_count_pending() == SLOTS);
    /* Mark sector 0 records synced; full append must reclaim it, keep sector 1 pending. */
    for (uint32_t s = 1; s <= POMODORO_LOG_RECORDS_PER_SECTOR; s++) {
        assert(pomodoro_log_set_state(s, POMODORO_LOG_SYNCED));
    }
    pomodoro_log_record_t r = sample(1700099999);
    assert(pomodoro_log_append(&r, &seq));
    assert(seq == SLOTS + 1);
    assert(pomodoro_log_count_pending() == POMODORO_LOG_RECORDS_PER_SECTOR + 1);
    assert(pomodoro_log_find(1, NULL) == false);
    assert(pomodoro_log_find(POMODORO_LOG_RECORDS_PER_SECTOR + 1, &r));
}

static void test_full_drops_oldest(void) {
    enum { SLOTS = POMODORO_LOG_RECORDS_PER_SECTOR };
    static uint8_t mem[POMODORO_LOG_SECTOR_SIZE];
    memset(mem, 0xFF, sizeof(mem));
    ram_io_t ram = { .mem = mem, .size = sizeof(mem) };
    pomodoro_log_io_t io = { &ram, ram_read, ram_write, ram_erase };
    assert(pomodoro_log_bind(&io, sizeof(mem)));
    uint32_t seq;
    for (int i = 0; i < SLOTS; i++) {
        pomodoro_log_record_t r = sample(1700000000U + (uint32_t)i);
        assert(pomodoro_log_append(&r, &seq));
    }
    pomodoro_log_record_t r = sample(1700100000);
    assert(pomodoro_log_append(&r, &seq));
    assert(seq == SLOTS + 1);
    assert(pomodoro_log_count_pending() == 1);
    assert(!pomodoro_log_find(1, NULL));
    assert(pomodoro_log_find(SLOTS + 1, &r));
}

static void test_io_failure(void) {
    static uint8_t mem[POMODORO_LOG_SECTOR_SIZE];
    memset(mem, 0xFF, sizeof(mem));
    ram_io_t ram = { .mem = mem, .size = sizeof(mem) };
    pomodoro_log_io_t io = { &ram, ram_read, ram_write, ram_erase };
    assert(pomodoro_log_bind(&io, sizeof(mem)));
    ram.fail_writes = 1;
    pomodoro_log_record_t r = sample(1700000000);
    uint32_t seq = 0;
    assert(!pomodoro_log_append(&r, &seq));
    assert(seq == 0);
    assert(pomodoro_log_append(&r, &seq) && seq == 1);
}

int main(void) {
    test_append_iterate_and_states();
    test_corruption_detected();
    test_wrap_reclaims_synced_sector();
    test_full_drops_oldest();
    test_io_failure();
    puts("pomodoro_log: all tests passed");
    return 0;
}
