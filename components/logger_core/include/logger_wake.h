/*
 * logger_wake: decides which branch a boot takes, from facts main.c reads from the chip.
 * No hardware here: main.c turns the ESP-IDF wake-up cause bitmap into the three bools.
 */
#pragma once

#include <stdbool.h>

typedef enum {
    LOGGER_WAKE_COLD_BOOT, // not a deep-sleep wake-up: power-on, EN button, panic, watchdog, ...
    LOGGER_WAKE_TIMER,     // routine check (state 1)
    LOGGER_WAKE_BUTTON,    // tamper trigger (state 2, then 3)
    LOGGER_WAKE_UNKNOWN,   // woke from deep sleep, but by neither armed source
} logger_wake_t;

// The button wins when both sources are set: both can fire in the same wake-up, and the
// trigger must never be lost. The scheduled check of that wake-up is then skipped.
logger_wake_t logger_wake_classify(bool from_deep_sleep, bool by_button, bool by_timer);
