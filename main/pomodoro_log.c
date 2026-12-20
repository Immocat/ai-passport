#include "pomodoro_log.h"

#include <string.h>

#define LOG_MAGIC 0x314C4D50UL /* "PML1" little-endian */
#define STATE_RAW_PENDING   0xFFFFFFFFUL
#define STATE_RAW_ATTEMPTED 0xFFFFFFFEUL
#define STATE_RAW_SYNCED    0xFFFFFFFCUL
#define STATE_RAW_REJECTED  0xFFFFFFF8UL

#define OFF_MAGIC       0
#define OFF_STATE       4
#define OFF_SEQ         8
#define OFF_START       12
#define OFF_END         16
#define OFF_FOCUS       20
#define OFF_PAUSE       24
#define OFF_PLANNED     28
#define OFF_PAUSE_COUNT 30
#define OFF_RETRIES     32
#define OFF_LAST_ERR    34
#define OFF_FLAGS       36
#define OFF_CRC         60

static pomodoro_log_io_t s_io;
static size_t s_slot_count;
static bool s_bound;

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xEDB88320UL & (uint32_t)-(int32_t)(crc & 1));
        }
    }
    return crc;
}

static uint32_t record_crc(const uint8_t *raw) {
    uint8_t canonical[POMODORO_LOG_RECORD_SIZE];
    memcpy(canonical, raw, sizeof(canonical));
    memset(canonical + OFF_STATE, 0xFF, 4);
    uint32_t crc = 0xFFFFFFFFUL;
    crc = crc32_update(crc, canonical, OFF_CRC);
    return ~crc;
}

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static void wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static bool raw_is_erased(const uint8_t *raw) {
    for (size_t i = 0; i < POMODORO_LOG_RECORD_SIZE; i++) {
        if (raw[i] != 0xFF) return false;
    }
    return true;
}

static bool raw_state_to_enum(uint32_t raw, pomodoro_log_state_t *out) {
    switch (raw) {
        case STATE_RAW_PENDING: *out = POMODORO_LOG_PENDING; return true;
        case STATE_RAW_ATTEMPTED: *out = POMODORO_LOG_ATTEMPTED; return true;
        case STATE_RAW_SYNCED: *out = POMODORO_LOG_SYNCED; return true;
        case STATE_RAW_REJECTED: *out = POMODORO_LOG_REJECTED; return true;
        default: return false;
    }
}

static uint32_t state_to_raw(pomodoro_log_state_t s) {
    switch (s) {
        case POMODORO_LOG_ATTEMPTED: return STATE_RAW_ATTEMPTED;
        case POMODORO_LOG_SYNCED: return STATE_RAW_SYNCED;
        case POMODORO_LOG_REJECTED: return STATE_RAW_REJECTED;
        case POMODORO_LOG_PENDING:
        default: return STATE_RAW_PENDING;
    }
}

static bool read_slot(size_t slot, uint8_t *raw) {
    return s_io.read(s_io.ctx, slot * POMODORO_LOG_RECORD_SIZE, raw,
                     POMODORO_LOG_RECORD_SIZE) == 0;
}

static bool slot_is_valid(const uint8_t *raw) {
    if (rd32(raw + OFF_MAGIC) != LOG_MAGIC) return false;
    pomodoro_log_state_t st;
    if (!raw_state_to_enum(rd32(raw + OFF_STATE), &st)) return false;
    return rd32(raw + OFF_CRC) == record_crc(raw);
}

static void raw_to_record(const uint8_t *raw, pomodoro_log_record_t *rec) {
    memset(rec, 0, sizeof(*rec));
    rec->state = POMODORO_LOG_PENDING;
    raw_state_to_enum(rd32(raw + OFF_STATE), &rec->state);
    rec->seq = rd32(raw + OFF_SEQ);
    rec->start_epoch = rd32(raw + OFF_START);
    rec->end_epoch = rd32(raw + OFF_END);
    rec->focus_sec = rd32(raw + OFF_FOCUS);
    rec->pause_sec = rd32(raw + OFF_PAUSE);
    rec->planned_min = rd16(raw + OFF_PLANNED);
    rec->pause_count = rd16(raw + OFF_PAUSE_COUNT);
    rec->retries = rd16(raw + OFF_RETRIES);
    rec->last_error = rd16(raw + OFF_LAST_ERR);
    rec->flags = rd32(raw + OFF_FLAGS);
}

static void record_to_raw(const pomodoro_log_record_t *rec, uint8_t *raw) {
    memset(raw, 0xFF, POMODORO_LOG_RECORD_SIZE);
    memset(raw, 0, OFF_CRC);
    wr32(raw + OFF_MAGIC, LOG_MAGIC);
    wr32(raw + OFF_STATE, STATE_RAW_PENDING);
    wr32(raw + OFF_SEQ, rec->seq);
    wr32(raw + OFF_START, rec->start_epoch);
    wr32(raw + OFF_END, rec->end_epoch);
    wr32(raw + OFF_FOCUS, rec->focus_sec);
    wr32(raw + OFF_PAUSE, rec->pause_sec);
    wr16(raw + OFF_PLANNED, rec->planned_min);
    wr16(raw + OFF_PAUSE_COUNT, rec->pause_count);
    wr16(raw + OFF_RETRIES, rec->retries);
    wr16(raw + OFF_LAST_ERR, rec->last_error);
    wr32(raw + OFF_FLAGS, rec->flags);
    wr32(raw + OFF_CRC, record_crc(raw));
}

bool pomodoro_log_bind(const pomodoro_log_io_t *io, size_t partition_bytes) {
    s_bound = false;
    if (!io || !io->read || !io->write || !io->erase) return false;
    if (partition_bytes < POMODORO_LOG_SECTOR_SIZE ||
        (partition_bytes % POMODORO_LOG_SECTOR_SIZE) != 0) {
        return false;
    }
    s_io = *io;
    s_slot_count = partition_bytes / POMODORO_LOG_RECORD_SIZE;
    uint8_t raw[POMODORO_LOG_RECORD_SIZE];
    if (!read_slot(0, raw)) return false;
    s_bound = true;
    return true;
}

int pomodoro_log_count_pending(void) {
    if (!s_bound) return 0;
    int count = 0;
    uint8_t raw[POMODORO_LOG_RECORD_SIZE];
    for (size_t i = 0; i < s_slot_count; i++) {
        if (!read_slot(i, raw)) break;
        if (!slot_is_valid(raw)) continue;
        uint32_t st = rd32(raw + OFF_STATE);
        if (st == STATE_RAW_PENDING || st == STATE_RAW_ATTEMPTED) count++;
    }
    return count;
}

bool pomodoro_log_find(uint32_t seq, pomodoro_log_record_t *out) {
    if (!s_bound || seq == 0) return false;
    uint8_t raw[POMODORO_LOG_RECORD_SIZE];
    for (size_t i = 0; i < s_slot_count; i++) {
        if (!read_slot(i, raw)) return false;
        if (!slot_is_valid(raw)) continue;
        if (rd32(raw + OFF_SEQ) != seq) continue;
        if (out) raw_to_record(raw, out);
        return true;
    }
    return false;
}

bool pomodoro_log_next_pending(uint32_t after_seq, pomodoro_log_record_t *out) {
    if (!s_bound) return false;
    bool found = false;
    uint32_t best_seq = UINT32_MAX;
    uint8_t best_raw[POMODORO_LOG_RECORD_SIZE];
    uint8_t raw[POMODORO_LOG_RECORD_SIZE];
    for (size_t i = 0; i < s_slot_count; i++) {
        if (!read_slot(i, raw)) return false;
        if (!slot_is_valid(raw)) continue;
        uint32_t st = rd32(raw + OFF_STATE);
        if (st != STATE_RAW_PENDING && st != STATE_RAW_ATTEMPTED) continue;
        uint32_t seq = rd32(raw + OFF_SEQ);
        if (seq <= after_seq) continue;
        if (!found || seq < best_seq) {
            found = true;
            best_seq = seq;
            memcpy(best_raw, raw, sizeof(best_raw));
        }
    }
    if (!found) return false;
    if (out) raw_to_record(best_raw, out);
    return true;
}

static bool find_slot_by_seq(uint32_t seq, size_t *slot_out) {
    uint8_t raw[POMODORO_LOG_RECORD_SIZE];
    for (size_t i = 0; i < s_slot_count; i++) {
        if (!read_slot(i, raw)) return false;
        if (!slot_is_valid(raw)) continue;
        if (rd32(raw + OFF_SEQ) == seq) {
            *slot_out = i;
            return true;
        }
    }
    return false;
}

bool pomodoro_log_set_state(uint32_t seq, pomodoro_log_state_t state) {
    if (!s_bound || seq == 0) return false;
    size_t slot;
    if (!find_slot_by_seq(seq, &slot)) return false;
    uint8_t raw[POMODORO_LOG_RECORD_SIZE];
    if (!read_slot(slot, raw) || !slot_is_valid(raw)) return false;
    uint32_t old_raw = rd32(raw + OFF_STATE);
    uint32_t new_raw = state_to_raw(state);
    bool allowed = false;
    switch (state) {
        case POMODORO_LOG_ATTEMPTED:
            allowed = (old_raw == STATE_RAW_PENDING);
            break;
        case POMODORO_LOG_SYNCED:
            allowed = (old_raw == STATE_RAW_PENDING || old_raw == STATE_RAW_ATTEMPTED ||
                       old_raw == STATE_RAW_SYNCED);
            break;
        case POMODORO_LOG_REJECTED:
            allowed = (old_raw == STATE_RAW_PENDING || old_raw == STATE_RAW_ATTEMPTED ||
                       old_raw == STATE_RAW_REJECTED);
            break;
        case POMODORO_LOG_PENDING:
        default:
            allowed = false;
            break;
    }
    if (!allowed) return false;
    if (old_raw == new_raw) return true;
    uint8_t word[4];
    wr32(word, new_raw);
    size_t off = slot * POMODORO_LOG_RECORD_SIZE + OFF_STATE;
    if (s_io.write(s_io.ctx, off, word, sizeof(word)) != 0) return false;
    uint8_t check[4];
    if (s_io.read(s_io.ctx, off, check, sizeof(check)) != 0) return false;
    return rd32(check) == new_raw;
}

static bool sector_has_syncable(const size_t sector) {
    uint8_t raw[POMODORO_LOG_RECORD_SIZE];
    size_t base = sector * POMODORO_LOG_RECORDS_PER_SECTOR;
    for (size_t i = 0; i < POMODORO_LOG_RECORDS_PER_SECTOR; i++) {
        if (!read_slot(base + i, raw)) return true;
        if (!slot_is_valid(raw)) continue;
        uint32_t st = rd32(raw + OFF_STATE);
        if (st == STATE_RAW_PENDING || st == STATE_RAW_ATTEMPTED) return true;
    }
    return false;
}

bool pomodoro_log_append(const pomodoro_log_record_t *rec, uint32_t *out_seq) {
    if (!s_bound || !rec) return false;
    uint8_t raw[POMODORO_LOG_RECORD_SIZE];
    uint32_t max_seq = 0;
    size_t free_slot = SIZE_MAX;

    for (size_t i = 0; i < s_slot_count; i++) {
        if (!read_slot(i, raw)) return false;
        if (raw_is_erased(raw)) {
            if (free_slot == SIZE_MAX) free_slot = i;
            continue;
        }
        if (slot_is_valid(raw)) {
            uint32_t seq = rd32(raw + OFF_SEQ);
            if (seq > max_seq) max_seq = seq;
        }
    }

    if (free_slot == SIZE_MAX) {
        size_t sectors = s_slot_count / POMODORO_LOG_RECORDS_PER_SECTOR;
        size_t victim = SIZE_MAX;
        /* Prefer a sector with no syncable records. */
        for (size_t s = 0; s < sectors; s++) {
            if (!sector_has_syncable(s)) {
                victim = s;
                break;
            }
        }
        /* Truly full: drop the sector holding the oldest record. */
        if (victim == SIZE_MAX) {
            uint32_t oldest_seq = UINT32_MAX;
            for (size_t i = 0; i < s_slot_count; i++) {
                if (!read_slot(i, raw)) return false;
                if (!slot_is_valid(raw)) continue;
                uint32_t seq = rd32(raw + OFF_SEQ);
                if (seq < oldest_seq) {
                    oldest_seq = seq;
                    victim = i / POMODORO_LOG_RECORDS_PER_SECTOR;
                }
            }
            if (victim == SIZE_MAX) return false;
        }
        if (s_io.erase(s_io.ctx, victim * POMODORO_LOG_SECTOR_SIZE,
                       POMODORO_LOG_SECTOR_SIZE) != 0) {
            return false;
        }
        free_slot = victim * POMODORO_LOG_RECORDS_PER_SECTOR;
    }

    pomodoro_log_record_t out = *rec;
    out.seq = max_seq + 1;
    if (out.seq == 0) out.seq = 1;
    record_to_raw(&out, raw);
    size_t off = free_slot * POMODORO_LOG_RECORD_SIZE;
    if (s_io.write(s_io.ctx, off, raw, sizeof(raw)) != 0) return false;
    uint8_t check[POMODORO_LOG_RECORD_SIZE];
    if (!read_slot(free_slot, check) || !slot_is_valid(check)) return false;
    if (out_seq) *out_seq = out.seq;
    return true;
}
