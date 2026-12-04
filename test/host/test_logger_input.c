/*
 * Host test for components/logger_core/logger_input. Runs on the PC, no board needed.
 * Build and run: see README.md, section "Host tests".
 *
 * Times are in "ticks" of 1 unit, like main.c at a 1 kHz tick. STABLE and TIMEOUT match the
 * shape of main.c's settings, not its exact values.
 */
#include "logger_input.h"
#include "test_check.h"

#define STABLE 5u
#define TIMEOUT 100u

// Feeds one sample per tick from `start`: `held` ticks pressed, then released.
// Returns the first non-WAITING result and the tick it came at.
static logger_release_result_t run(uint32_t start, uint32_t held, uint32_t *at)
{
    logger_release_t r;
    logger_release_start(&r, start);
    for (uint32_t t = 0;; t++) {
        logger_release_result_t res = logger_release_step(&r, t < held, start + t, STABLE, TIMEOUT);
        if (res != LOGGER_RELEASE_WAITING) {
            *at = t;
            return res;
        }
    }
}

static void test_already_released(void)
{
    uint32_t at;
    CHECK(run(0, 0, &at) == LOGGER_RELEASE_DONE);
    CHECK(at == STABLE); // released at 0, stable for STABLE ticks
}

static void test_release_after_hold(void)
{
    uint32_t at;
    CHECK(run(0, 30, &at) == LOGGER_RELEASE_DONE);
    CHECK(at == 30 + STABLE);
}

static void test_held_times_out(void)
{
    uint32_t at;
    CHECK(run(0, 1000, &at) == LOGGER_RELEASE_TIMED_OUT);
    CHECK(at == TIMEOUT); // bounded: exactly at the limit, not later
}

static void test_release_too_late_to_be_stable(void)
{
    // Released 2 ticks before the limit: not stable in time, so the wait still times out.
    uint32_t at;
    CHECK(run(0, TIMEOUT - 2, &at) == LOGGER_RELEASE_TIMED_OUT);
    CHECK(at == TIMEOUT);
}

static void test_release_completing_at_the_limit_wins(void)
{
    uint32_t at;
    CHECK(run(0, TIMEOUT - STABLE, &at) == LOGGER_RELEASE_DONE);
    CHECK(at == TIMEOUT);
}

static void test_bounce_restarts_stable_time(void)
{
    logger_release_t r;
    logger_release_start(&r, 0);
    CHECK(logger_release_step(&r, false, 0, STABLE, TIMEOUT) == LOGGER_RELEASE_WAITING);
    CHECK(logger_release_step(&r, false, 3, STABLE, TIMEOUT) == LOGGER_RELEASE_WAITING);
    CHECK(logger_release_step(&r, true, 4, STABLE, TIMEOUT) == LOGGER_RELEASE_WAITING); // bounce
    CHECK(logger_release_step(&r, false, 5, STABLE, TIMEOUT) == LOGGER_RELEASE_WAITING);
    CHECK(logger_release_step(&r, false, 9, STABLE, TIMEOUT) == LOGGER_RELEASE_WAITING); // 4 since 5
    CHECK(logger_release_step(&r, false, 10, STABLE, TIMEOUT) == LOGGER_RELEASE_DONE);
}

static void test_sparse_samples_use_elapsed_time(void)
{
    // Samples far apart (a slow tick): the decision uses elapsed time, not the sample count.
    logger_release_t r;
    logger_release_start(&r, 0);
    CHECK(logger_release_step(&r, false, 0, STABLE, TIMEOUT) == LOGGER_RELEASE_WAITING);
    CHECK(logger_release_step(&r, false, 50, STABLE, TIMEOUT) == LOGGER_RELEASE_DONE);
}

static void test_clock_wrap(void)
{
    uint32_t at;
    CHECK(run(UINT32_MAX - 10, 30, &at) == LOGGER_RELEASE_DONE);
    CHECK(at == 30 + STABLE);
    CHECK(run(UINT32_MAX - 10, 1000, &at) == LOGGER_RELEASE_TIMED_OUT);
    CHECK(at == TIMEOUT);
}

static void test_must_check(void)
{
    CHECK(logger_input_must_check(LOGGER_WAKE_BUTTON, false)); // the trigger press must end
    CHECK(!logger_input_must_check(LOGGER_WAKE_TIMER, false)); // routine check: stay short
    CHECK(!logger_input_must_check(LOGGER_WAKE_COLD_BOOT, false));
    CHECK(!logger_input_must_check(LOGGER_WAKE_UNKNOWN, false));
    CHECK(logger_input_must_check(LOGGER_WAKE_TIMER, true)); // while stuck, every boot looks again
    CHECK(logger_input_must_check(LOGGER_WAKE_UNKNOWN, true));
    CHECK(logger_input_must_check(LOGGER_WAKE_COLD_BOOT, true));
}

static void test_next_stuck(void)
{
    // No check this boot: the flag is kept.
    CHECK(!logger_input_next_stuck(false, false, LOGGER_RELEASE_WAITING));
    CHECK(logger_input_next_stuck(true, false, LOGGER_RELEASE_WAITING));
    // A check decides, whatever the flag was.
    CHECK(!logger_input_next_stuck(true, true, LOGGER_RELEASE_DONE));
    CHECK(!logger_input_next_stuck(false, true, LOGGER_RELEASE_DONE));
    CHECK(logger_input_next_stuck(false, true, LOGGER_RELEASE_TIMED_OUT));
    CHECK(logger_input_next_stuck(true, true, LOGGER_RELEASE_TIMED_OUT));
    CHECK(logger_input_next_stuck(false, true, LOGGER_RELEASE_WAITING)); // unfinished = not released
}

static void test_stuck_scenario(void)
{
    // Trigger, input held past the limit -> stuck. Timer wake, still low -> stuck.
    // Timer wake, released -> not stuck, button wake-up armed again.
    bool stuck = false;
    uint32_t at;
    CHECK(logger_input_must_check(LOGGER_WAKE_BUTTON, stuck));
    stuck = logger_input_next_stuck(stuck, true, run(0, 1000, &at));
    CHECK(stuck);

    CHECK(logger_input_must_check(LOGGER_WAKE_TIMER, stuck));
    stuck = logger_input_next_stuck(stuck, true, run(0, 1000, &at));
    CHECK(stuck);

    CHECK(logger_input_must_check(LOGGER_WAKE_TIMER, stuck));
    stuck = logger_input_next_stuck(stuck, true, run(0, 0, &at));
    CHECK(!stuck);
    CHECK(!logger_input_must_check(LOGGER_WAKE_TIMER, stuck)); // back to short timer wake-ups
}

int main(void)
{
    test_already_released();
    test_release_after_hold();
    test_held_times_out();
    test_release_too_late_to_be_stable();
    test_release_completing_at_the_limit_wins();
    test_bounce_restarts_stable_time();
    test_sparse_samples_use_elapsed_time();
    test_clock_wrap();
    test_must_check();
    test_next_stuck();
    test_stuck_scenario();
    return test_summary("logger_input");
}
