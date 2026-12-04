/*
 * Host test for components/logger_core/logger_wake. Runs on the PC, no board needed.
 * Build and run: see README.md, section "Host tests".
 */
#include "logger_wake.h"
#include "test_check.h"

static void test_cold_boot_ignores_source_bits(void)
{
    // On a cold boot ESP-IDF reports only "undefined", but even stray bits must not count.
    CHECK(logger_wake_classify(false, false, false) == LOGGER_WAKE_COLD_BOOT);
    CHECK(logger_wake_classify(false, true, false) == LOGGER_WAKE_COLD_BOOT);
    CHECK(logger_wake_classify(false, false, true) == LOGGER_WAKE_COLD_BOOT);
    CHECK(logger_wake_classify(false, true, true) == LOGGER_WAKE_COLD_BOOT);
}

static void test_single_sources(void)
{
    CHECK(logger_wake_classify(true, false, true) == LOGGER_WAKE_TIMER);
    CHECK(logger_wake_classify(true, true, false) == LOGGER_WAKE_BUTTON);
}

static void test_button_wins_over_timer(void)
{
    CHECK(logger_wake_classify(true, true, true) == LOGGER_WAKE_BUTTON);
}

static void test_no_known_source(void)
{
    CHECK(logger_wake_classify(true, false, false) == LOGGER_WAKE_UNKNOWN);
}

int main(void)
{
    test_cold_boot_ignores_source_bits();
    test_single_sources();
    test_button_wins_over_timer();
    test_no_known_source();
    return test_summary("logger_wake");
}
