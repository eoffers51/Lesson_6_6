/*
 * logger_input: the BOOT input decisions, with no hardware in it.
 *
 * 1. Release tracker: is the button released, and has it stayed released long enough, before
 *    a time limit runs out? main.c feeds it samples and the time; it never blocks or reads a pin.
 *    Times are plain numbers in one unit of the caller's choice (main.c uses FreeRTOS ticks).
 *    Differences are taken with unsigned subtraction, so a wrapping clock is fine.
 *
 * 2. Stuck-input policy: the button wake-up is level-triggered, so an input stuck low would wake
 *    the chip again at once, over and over. When the input does not come free in time, the
 *    "stuck" flag is set. main.c keeps it in RTC memory and, while it is set, sleeps with the
 *    timer only. Scheduled checks go on, and each timer wake-up looks at the input again.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "logger_wake.h"

typedef enum {
    LOGGER_RELEASE_WAITING,   // keep sampling
    LOGGER_RELEASE_DONE,      // released, and stayed released for the stable time
    LOGGER_RELEASE_TIMED_OUT, // the time limit ran out first
} logger_release_result_t;

typedef struct {
    uint32_t start;          // when the wait began
    uint32_t released_since; // first sample of the current "released" run
    bool released;           // the last sample was "released"
} logger_release_t;

// Starts a wait at time now.
void logger_release_start(logger_release_t *r, uint32_t now);

// One sample. pressed = the input is active (LOW for BOOT). stable = how long it must stay
// released; timeout = limit for the whole wait, counted from logger_release_start().
// A release that is complete wins over a timeout reached by the same sample.
logger_release_result_t logger_release_step(logger_release_t *r, bool pressed, uint32_t now, uint32_t stable,
                                            uint32_t timeout);

// Must this boot look at the input before sleeping? After a trigger (the press must end before
// the button wake-up is armed again) and on any boot while the input is marked stuck.
bool logger_input_must_check(logger_wake_t wake, bool stuck);

// The stuck flag for the next sleep. checked = the release wait ran this boot, result = how it
// ended. Without a check the flag stays as it was. The button wake-up is armed only when the
// returned flag is false.
bool logger_input_next_stuck(bool stuck, bool checked, logger_release_result_t result);
