/*
 * board_pins: every GPIO number used by this project, in one place.
 *
 * Board: ESP32-S3-DevKitC-1 v1.0 clone (YD-ESP32-S3). No external wiring.
 */
#pragma once

#include "soc/gpio_num.h"

// Wake / tamper input: the onboard BOOT button. Active-low (pressed = LOW). The firmware turns on
// the internal pull-up and does not rely on any resistor on the board.
// It is an RTC GPIO (RTC_GPIO0), so it can wake the chip from deep sleep.
// GPIO0 is a strapping pin: holding BOOT while pressing EN (reset) enters download mode.
#define BOARD_BUTTON_GPIO GPIO_NUM_0
