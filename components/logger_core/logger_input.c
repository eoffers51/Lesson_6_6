/*
 * logger_input: release tracker and stuck-input policy. Pure C, no hardware.
 */
#include "logger_input.h"

void logger_release_start(logger_release_t *r, uint32_t now)
{
    r->start = now;
    r->released_since = now;
    r->released = false;
}

logger_release_result_t logger_release_step(logger_release_t *r, bool pressed, uint32_t now, uint32_t stable,
                                            uint32_t timeout)
{
    if (pressed) {
        r->released = false; // a bounce or a new press restarts the stable time
    } else {
        if (!r->released) {
            r->released = true;
            r->released_since = now;
        }
        // Unsigned subtraction gives the right elapsed time even across a clock wrap.
        if (now - r->released_since >= stable) {
            return LOGGER_RELEASE_DONE;
        }
    }
    if (now - r->start >= timeout) {
        return LOGGER_RELEASE_TIMED_OUT;
    }
    return LOGGER_RELEASE_WAITING;
}

bool logger_input_must_check(logger_wake_t wake, bool stuck)
{
    return wake == LOGGER_WAKE_BUTTON || stuck;
}

bool logger_input_next_stuck(bool stuck, bool checked, logger_release_result_t result)
{
    if (!checked) {
        return stuck;
    }
    // Anything but a confirmed release counts as stuck: arming a wake-up on a pin that may be
    // low would only wake the chip again at once.
    return result != LOGGER_RELEASE_DONE;
}
