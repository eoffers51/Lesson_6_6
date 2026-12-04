/*
 * logger_wake: wake-up branch decision. Pure C, no hardware.
 */
#include "logger_wake.h"

logger_wake_t logger_wake_classify(bool from_deep_sleep, bool by_button, bool by_timer)
{
    if (!from_deep_sleep) {
        return LOGGER_WAKE_COLD_BOOT;
    }
    // Button first: see the header for why it has priority over the timer.
    if (by_button) {
        return LOGGER_WAKE_BUTTON;
    }
    if (by_timer) {
        return LOGGER_WAKE_TIMER;
    }
    return LOGGER_WAKE_UNKNOWN;
}
