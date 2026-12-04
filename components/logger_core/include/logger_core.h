/*
 * logger_core: the forest logger's memory, with no hardware in it.
 *
 * It counts the scheduled checks and keeps the ADC readings taken since the last trigger.
 * All state is in one plain struct (fixed size, no pointers, no heap), so main.c can put it
 * in RTC memory with RTC_DATA_ATTR and it survives deep sleep.
 *
 * Buffer-full policy: a ring buffer. When it is full, a new reading overwrites the OLDEST one,
 * so the log always holds the most recent LOGGER_CORE_CAPACITY readings. The check counter
 * keeps counting all checks, so it can be larger than the number of stored readings.
 *
 * The trigger resets the counter, but the transmission task still has to print the count and
 * the readings afterwards. logger_core_take() solves this: it copies everything into a
 * logger_core_batch_t and resets the log in the same step. The batch belongs to the caller
 * and is what gets transmitted.
 *
 * Corrupt state: the struct sits in RTC memory, so the functions do not trust its indexes.
 * A log whose next/stored are impossible reads as an empty log (counter 0, no readings),
 * and logger_core_add() resets it before storing. No function ever indexes outside readings[].
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

// 64 readings x 2 bytes = 128 bytes. At one check per 10 s this holds the last ~10 minutes.
// All reading counts in this API are uint16_t, so the capacity must fit in one (checked in the .c).
#define LOGGER_CORE_CAPACITY 64u

// How much RTC slow memory the log may use. The ESP32-S3 has 8 KB of it, shared with every
// other RTC_DATA_ATTR variable, so the log takes a small, fixed share.
#define LOGGER_CORE_RTC_BUDGET_BYTES 256u

// The log that lives across deep sleep. All zeros = empty log, which is what a RTC_DATA_ATTR
// variable without an initializer holds after any reset other than a deep-sleep wake-up,
// so main needs no init call. Read the fields only through the functions below.
typedef struct {
    uint32_t check_count;                    // scheduled checks since the last take/reset
    uint16_t readings[LOGGER_CORE_CAPACITY]; // ring buffer storage
    uint16_t next;                           // slot the next reading will be written to
    uint16_t stored;                         // how many slots hold a reading (0..CAPACITY)
} logger_core_t;

// In the header, so every file that includes it (also in the ESP-IDF build) checks the budget.
_Static_assert(sizeof(logger_core_t) <= LOGGER_CORE_RTC_BUDGET_BYTES, "logger_core_t is over its RTC memory budget");

// A copy of the log at the moment of the trigger, readings already in time order.
// If a FreeRTOS task gets a pointer to it, the batch must have static storage duration
// (a file-scope or `static` variable). A local in app_main() would be gone when app_main returns.
typedef struct {
    uint32_t check_count;                    // checks completed before the trigger
    uint16_t count;                          // valid entries in readings[]
    uint16_t readings[LOGGER_CORE_CAPACITY]; // readings[0] is the oldest kept reading
} logger_core_batch_t;

// Empties the log: counter 0, no readings.
void logger_core_reset(logger_core_t *log);

// True if next, stored and check_count describe a state the log can really be in
// (indexes inside readings[], the ring's fill pattern, and no more readings than checks).
// main can call it after a wake-up to report a corrupt log before resetting it.
bool logger_core_is_valid(const logger_core_t *log);

// One scheduled check: counts it and stores its reading (overwriting the oldest if full).
// Returns the new check count, i.e. the number of this check ("check #N").
uint32_t logger_core_add(logger_core_t *log, uint16_t adc_value);

// Number of scheduled checks since the last take/reset.
uint32_t logger_core_check_count(const logger_core_t *log);

// Number of readings currently stored (never more than LOGGER_CORE_CAPACITY).
uint16_t logger_core_reading_count(const logger_core_t *log);

// Copies readings into out[] in time order (oldest first) and returns how many were copied.
// If max is smaller than the number stored, it copies the NEWEST max readings.
uint16_t logger_core_copy_readings(const logger_core_t *log, uint16_t *out, uint16_t max);

// Copies the counter and all readings (oldest first) into *batch, then resets the log.
void logger_core_take(logger_core_t *log, logger_core_batch_t *batch);
