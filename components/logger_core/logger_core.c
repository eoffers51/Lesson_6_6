/*
 * logger_core: check counter and ring buffer of ADC readings. Pure C, no hardware.
 * See include/logger_core.h for the buffer-full policy and the corrupt-state policy.
 */
#include "logger_core.h"

#include <string.h>

// next, stored and every count in the API are uint16_t, so the capacity must fit in them.
_Static_assert(LOGGER_CORE_CAPACITY > 0 && LOGGER_CORE_CAPACITY <= UINT16_MAX, "capacity must fit in uint16_t");

void logger_core_reset(logger_core_t *log)
{
    // All zeros is the defined empty state (see the header), so reset = clear the struct.
    memset(log, 0, sizeof(*log));
}

bool logger_core_is_valid(const logger_core_t *log)
{
    if (log->next >= LOGGER_CORE_CAPACITY || log->stored > LOGGER_CORE_CAPACITY) {
        return false; // an index outside readings[]
    }
    if (log->stored > log->check_count) {
        return false; // every stored reading came from a counted check
    }
    // The ring fills from slot 0 after every reset, so until it is full the write position
    // equals the number stored. Any other pair can only come from corrupt memory.
    return log->stored == LOGGER_CORE_CAPACITY || log->next == log->stored;
}

uint32_t logger_core_add(logger_core_t *log, uint16_t adc_value)
{
    if (!logger_core_is_valid(log)) {
        // Writing at a corrupt next could land outside readings[]. Start a clean log instead:
        // the old counter cannot be trusted either.
        logger_core_reset(log);
    }

    // uint32_t at one check per 10 s overflows after ~1300 years, so no overflow handling.
    log->check_count++;

    log->readings[log->next] = adc_value;
    // When the buffer is full, next already points at the oldest reading, so the write above
    // overwrote it. Moving next on makes the following slot the new oldest.
    log->next = (uint16_t)((log->next + 1u) % LOGGER_CORE_CAPACITY);
    if (log->stored < LOGGER_CORE_CAPACITY) {
        log->stored++;
    }
    return log->check_count;
}

uint32_t logger_core_check_count(const logger_core_t *log)
{
    return logger_core_is_valid(log) ? log->check_count : 0;
}

uint16_t logger_core_reading_count(const logger_core_t *log)
{
    return logger_core_is_valid(log) ? log->stored : 0;
}

uint16_t logger_core_copy_readings(const logger_core_t *log, uint16_t *out, uint16_t max)
{
    if (!logger_core_is_valid(log)) {
        return 0; // a corrupt log reads as empty
    }
    uint16_t n = (log->stored < max) ? log->stored : max;
    // The newest n readings are the n slots just behind next. Adding CAPACITY before
    // subtracting keeps the unsigned arithmetic from wrapping below zero.
    uint32_t first = (log->next + LOGGER_CORE_CAPACITY - n) % LOGGER_CORE_CAPACITY;
    for (uint16_t i = 0; i < n; i++) {
        out[i] = log->readings[(first + i) % LOGGER_CORE_CAPACITY];
    }
    return n;
}

void logger_core_take(logger_core_t *log, logger_core_batch_t *batch)
{
    // Both getters return 0 for a corrupt log, so a corrupt log gives an empty batch.
    batch->check_count = logger_core_check_count(log);
    batch->count = logger_core_copy_readings(log, batch->readings, LOGGER_CORE_CAPACITY);
    // Reset only after the copy, so the trigger message and the transmission both read the
    // batch, while the log is already empty for the next round of checks.
    logger_core_reset(log);
}
