/*
 * Host test for components/logger_core. Runs on the PC, no board needed.
 * Build and run: see README.md, section "Host tests".
 */
#include "logger_core.h"
#include "test_check.h"

#include <string.h>

#define CAP LOGGER_CORE_CAPACITY

// Adds n readings with the values first, first+1, ... so the order is easy to check.
static void add_sequence(logger_core_t *log, uint16_t first, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        logger_core_add(log, (uint16_t)(first + i));
    }
}

// True if out[0..n) is first, first+1, ..., i.e. oldest first with nothing missing.
static int is_sequence(const uint16_t *out, size_t n, uint16_t first)
{
    for (size_t i = 0; i < n; i++) {
        if (out[i] != (uint16_t)(first + i)) {
            return 0;
        }
    }
    return 1;
}

static void test_zeroed_struct_is_empty(void)
{
    // RTC_DATA_ATTR memory is zero after power-on, and main will not call reset then.
    logger_core_t log;
    memset(&log, 0, sizeof(log));
    uint16_t out[CAP];
    CHECK(logger_core_check_count(&log) == 0);
    CHECK(logger_core_reading_count(&log) == 0);
    CHECK(logger_core_copy_readings(&log, out, CAP) == 0);
}

static void test_add_counts_and_stores(void)
{
    logger_core_t log;
    logger_core_reset(&log);
    CHECK(logger_core_add(&log, 2731) == 1); // returns the number of this check
    CHECK(logger_core_add(&log, 1048) == 2);
    CHECK(logger_core_add(&log, 3390) == 3);
    CHECK(logger_core_check_count(&log) == 3);
    CHECK(logger_core_reading_count(&log) == 3);

    uint16_t out[CAP];
    CHECK(logger_core_copy_readings(&log, out, CAP) == 3);
    CHECK(out[0] == 2731 && out[1] == 1048 && out[2] == 3390);
}

static void test_copy_respects_max(void)
{
    logger_core_t log;
    logger_core_reset(&log);
    add_sequence(&log, 100, 5);
    uint16_t out[3] = {0};
    CHECK(logger_core_copy_readings(&log, out, 3) == 3); // never writes past the caller's array
    CHECK(is_sequence(out, 3, 102));                     // the NEWEST three, oldest first
    CHECK(logger_core_copy_readings(&log, out, 0) == 0);
}

static void test_truncated_copy_across_wrap(void)
{
    // The newest readings straddle the end of readings[], so the copy must wrap and truncate.
    logger_core_t log;
    logger_core_reset(&log);
    add_sequence(&log, 1, CAP + 3); // next == 3: slots 0..2 hold the three newest readings
    uint16_t out[5] = {0};
    CHECK(logger_core_copy_readings(&log, out, 5) == 5);
    CHECK(is_sequence(out, 5, CAP - 1)); // CAP-1, CAP, CAP+1, CAP+2, CAP+3
}

static void test_exactly_full_keeps_all(void)
{
    logger_core_t log;
    logger_core_reset(&log);
    add_sequence(&log, 1, CAP);
    uint16_t out[CAP];
    CHECK(logger_core_reading_count(&log) == CAP);
    CHECK(logger_core_copy_readings(&log, out, CAP) == CAP);
    CHECK(is_sequence(out, CAP, 1)); // nothing overwritten yet
}

static void test_overflow_overwrites_oldest(void)
{
    logger_core_t log;
    logger_core_reset(&log);
    add_sequence(&log, 1, CAP + 3); // three too many: readings 1, 2, 3 must be gone
    uint16_t out[CAP];
    CHECK(logger_core_check_count(&log) == CAP + 3); // the counter does not stop at capacity
    CHECK(logger_core_reading_count(&log) == CAP);
    CHECK(logger_core_copy_readings(&log, out, CAP) == CAP);
    CHECK(out[0] == 4);              // oldest kept reading
    CHECK(out[CAP - 1] == CAP + 3);  // newest reading
    CHECK(is_sequence(out, CAP, 4)); // still in time order across the wrap point
}

static void test_many_wraps(void)
{
    logger_core_t log;
    logger_core_reset(&log);
    add_sequence(&log, 1, 3 * CAP + 5);
    uint16_t out[CAP];
    CHECK(logger_core_check_count(&log) == 3 * CAP + 5);
    CHECK(logger_core_copy_readings(&log, out, CAP) == CAP);
    CHECK(is_sequence(out, CAP, 2 * CAP + 6));
}

static void test_take_snapshots_then_resets(void)
{
    // The TASK.md example: three checks, then the button.
    logger_core_t log;
    logger_core_reset(&log);
    logger_core_add(&log, 2731);
    logger_core_add(&log, 1048);
    logger_core_add(&log, 3390);

    logger_core_batch_t batch;
    logger_core_take(&log, &batch);
    // The log is reset at the trigger...
    CHECK(logger_core_check_count(&log) == 0);
    CHECK(logger_core_reading_count(&log) == 0);
    // ...but the batch still has what the transmission must print.
    CHECK(batch.check_count == 3);
    CHECK(batch.count == 3);
    CHECK(batch.readings[0] == 2731 && batch.readings[1] == 1048 && batch.readings[2] == 3390);

    // New checks after the trigger start again from #1 and do not touch the batch.
    CHECK(logger_core_add(&log, 500) == 1);
    CHECK(batch.check_count == 3 && batch.readings[0] == 2731);
}

static void test_take_after_overflow(void)
{
    logger_core_t log;
    logger_core_reset(&log);
    add_sequence(&log, 1, CAP + 10);
    logger_core_batch_t batch;
    logger_core_take(&log, &batch);
    CHECK(batch.check_count == CAP + 10); // more checks than readings: the oldest were dropped
    CHECK(batch.count == CAP);
    CHECK(is_sequence(batch.readings, CAP, 11));

    // After the reset the ring starts clean: no old readings leak into the next batch.
    add_sequence(&log, 9000, 2);
    logger_core_take(&log, &batch);
    CHECK(batch.check_count == 2);
    CHECK(batch.count == 2);
    CHECK(is_sequence(batch.readings, 2, 9000));
}

static void test_take_on_empty_log(void)
{
    // A trigger before any scheduled check (e.g. right after power-on).
    logger_core_t log;
    logger_core_reset(&log);
    logger_core_batch_t batch;
    logger_core_take(&log, &batch);
    CHECK(batch.check_count == 0);
    CHECK(batch.count == 0);
}

static void test_valid_states(void)
{
    logger_core_t log;
    memset(&log, 0, sizeof(log));
    CHECK(logger_core_is_valid(&log)); // power-on state
    for (size_t i = 0; i < 3 * CAP; i++) {
        logger_core_add(&log, (uint16_t)i);
        if (!logger_core_is_valid(&log)) { // every state add() produces must pass the check
            CHECK(0);
            break;
        }
    }
}

// The log with spare memory after it, so a write past readings[] would change a guard word.
typedef struct {
    logger_core_t log;
    uint16_t guard[8];
} guarded_log_t;

#define GUARD 0xBEEFu

static void corrupt(guarded_log_t *g, uint16_t next, uint16_t stored)
{
    memset(&g->log, 0, sizeof(g->log));
    g->log.check_count = 77; // a counter value that must not be reported
    g->log.next = next;
    g->log.stored = stored;
    for (size_t i = 0; i < 8; i++) {
        g->guard[i] = GUARD;
    }
}

static int guards_intact(const guarded_log_t *g)
{
    for (size_t i = 0; i < 8; i++) {
        if (g->guard[i] != GUARD) {
            return 0;
        }
    }
    return 1;
}

static void test_more_readings_than_checks_is_corrupt(void)
{
    logger_core_t log;
    logger_core_reset(&log);
    add_sequence(&log, 1, 3); // next == stored == check_count == 3
    CHECK(logger_core_is_valid(&log));
    log.check_count = 2; // indexes fine, but 3 readings cannot come from 2 checks
    CHECK(!logger_core_is_valid(&log));
    CHECK(logger_core_reading_count(&log) == 0);
    log.check_count = 3; // the boundary: as many readings as checks is fine
    CHECK(logger_core_is_valid(&log));
}

static void test_corrupt_state_is_safe(void)
{
    // Impossible (next, stored) pairs: indexes just past the end, far past it, all ones,
    // stored over capacity, and an in-range pair the ring can never reach.
    const uint16_t cases[][2] = {
        {CAP, CAP}, {CAP + 2, 1}, {0xFFFF, 0xFFFF}, {0, CAP + 1}, {5, 2},
    };
    for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
        guarded_log_t g;
        uint16_t out[CAP];
        out[0] = 0x1234;

        corrupt(&g, cases[c][0], cases[c][1]);
        CHECK(!logger_core_is_valid(&g.log));
        CHECK(logger_core_check_count(&g.log) == 0); // reads as an empty log
        CHECK(logger_core_reading_count(&g.log) == 0);
        CHECK(logger_core_copy_readings(&g.log, out, CAP) == 0);
        CHECK(out[0] == 0x1234); // nothing copied

        // add() must start a clean log instead of writing at the corrupt index.
        CHECK(logger_core_add(&g.log, 4000) == 1);
        CHECK(guards_intact(&g));
        CHECK(logger_core_is_valid(&g.log));
        CHECK(logger_core_reading_count(&g.log) == 1);
        CHECK(logger_core_copy_readings(&g.log, out, CAP) == 1 && out[0] == 4000);

        // take() on a corrupt log gives an empty batch and leaves a valid, empty log.
        corrupt(&g, cases[c][0], cases[c][1]);
        logger_core_batch_t batch;
        logger_core_take(&g.log, &batch);
        CHECK(batch.check_count == 0 && batch.count == 0);
        CHECK(logger_core_is_valid(&g.log));
        CHECK(guards_intact(&g));
    }
}

int main(void)
{
    test_zeroed_struct_is_empty();
    test_add_counts_and_stores();
    test_copy_respects_max();
    test_truncated_copy_across_wrap();
    test_exactly_full_keeps_all();
    test_overflow_overwrites_oldest();
    test_many_wraps();
    test_take_snapshots_then_resets();
    test_take_after_overflow();
    test_take_on_empty_log();
    test_valid_states();
    test_more_readings_than_checks_is_corrupt();
    test_corrupt_state_is_safe();
    // The RTC size budget is a _Static_assert in logger_core.h, so it is checked at compile time.
    return test_summary("logger_core");
}
