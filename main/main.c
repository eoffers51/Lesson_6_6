/*
 * Lesson 6.6: Power Saving, "Forest Logger".
 *
 * Deep sleep restarts the CPU, so every wake-up starts app_main() from the top. app_main() asks
 * why the chip woke and takes one branch:
 *
 *   timer      -> state 1: read the sensor, count the check, store the reading in RTC memory
 *   button     -> state 2: print the trigger message, take the batch (this resets the counter)
 *                 state 3: transmit_task prints, light-sleeps 4 s, prints the batch
 *   cold boot  -> nothing to report yet: the log starts empty
 *
 * Then app_main() looks at the BOOT input if it must (after a trigger, or while it is marked
 * stuck), and calls enter_deep_sleep(). That is the only place that starts deep sleep, and only
 * app_main() calls it, so app_main() and transmit_task can never race into sleep.
 *
 * The button is watched only while the chip is in deep sleep (ext1 wake-up). A press that starts
 * and ends while the chip is awake is not seen: during a timer wake-up (tens of ms), and during
 * a trigger's handling, including the 4 s light sleep and the release wait. This is on purpose:
 * either an alarm is already being handled, or the window is very short. A press still held
 * when deep sleep starts wakes the chip at once (the wake-up is level-triggered): after a timer
 * wake-up that is a new trigger; after a trigger it is the same press and is waited out.
 *
 * The decisions (which branch, ring buffer, stuck input) are in components/logger_core, with no
 * hardware. Lines whose text TASK.md gives use printf, so they look exactly like TASK.md.
 * Diagnostics use ESP_LOGW / ESP_LOGE.
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "board_pins.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "driver/uart.h"
#include "esp_attr.h"
#include "esp_bit_defs.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "logger_core.h"
#include "logger_input.h"
#include "logger_wake.h"
#include "sdkconfig.h"
#include "sensor.h"

static const char *TAG = "logger";

/* ---------- Settings ---------- */

#define CHECK_PERIOD_S 10 // deep sleep between scheduled checks
#define CHECK_PERIOD_US ((uint64_t)CHECK_PERIOD_S * 1000000u)

#define RESPONSE_WAIT_S 4 // the "wait for a response" pause, spent in light sleep
#define RESPONSE_WAIT_US ((uint64_t)RESPONSE_WAIT_S * 1000000u)

#define BUTTON_POLL_MS 10              // time between two samples of the BOOT input
#define BUTTON_RELEASE_STABLE_MS 50    // how long it must read "released" (lets contact bounce settle)
#define BUTTON_RELEASE_TIMEOUT_MS 5000 // after a trigger: longer than this held = stuck
#define STUCK_RECHECK_TIMEOUT_MS 200   // while stuck: how long a timer wake-up looks for a release

#define TRANSMIT_TASK_STACK 4096 // printf needs a few KB of stack
#define TRANSMIT_TASK_PRIO 5     // above app_main (1); app_main only waits meanwhile

/* ---------- State ---------- */

// Survives deep sleep. No initializer: after any other reset it is zero, and zero = empty log.
static RTC_DATA_ATTR logger_core_t s_log;

// Survives deep sleep: non-zero = the BOOT input stayed low too long, so the button wake-up is
// off until a timer wake-up sees it released. uint8_t, not bool: any non-zero byte (also a
// corrupt one) means "stuck", the safe side, which costs at most one timer-only sleep.
static RTC_DATA_ATTR uint8_t s_input_stuck;

// The batch only has to last until this boot's transmission is done, and light sleep keeps
// RAM, so ordinary RAM is enough. It must be static: transmit_task gets a pointer to it.
static logger_core_batch_t s_batch;

// app_main's own handle, so transmit_task can tell it "done".
static TaskHandle_t s_main_task;

/* ---------- State 1: scheduled check ---------- */

static void do_scheduled_check(void)
{
    uint16_t adc = sensor_read_adc();
    uint32_t check = logger_core_add(&s_log, adc);
    printf("[BOOT] Wake-up: timer | check #%" PRIu32 " | ADC = %u\n", check, (unsigned)adc);
}

/* ---------- State 3: transmission ---------- */

// Spends the response wait in light sleep. Unlike deep sleep, light sleep keeps RAM and the
// task's stack, so this function simply returns afterwards and the caller goes on.
static void wait_for_response_in_light_sleep(void)
{
    printf("(light sleep for %d s)\n", RESPONSE_WAIT_S);

    // Only the timer may end the pause, so a button press cannot cut it short (and is not seen).
    // Nothing else is armed in this boot, but starting from "no sources" makes that a fact.
    esp_err_t err = esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    if (err == ESP_OK) {
        err = esp_sleep_enable_timer_wakeup(RESPONSE_WAIT_US);
    }
    if (err == ESP_OK) {
        // Light sleep pauses the UART, so push out the text above first: the stdio buffer to
        // the UART, then the UART FIFO onto the wire.
        fflush(stdout);
#if CONFIG_ESP_CONSOLE_UART
        esp_err_t flush_err = uart_wait_tx_idle_polling(CONFIG_ESP_CONSOLE_UART_NUM);
        if (flush_err != ESP_OK) {
            // Only costs a delayed log line, not a reason to skip the sleep.
            ESP_LOGW(TAG, "UART flush failed: %s", esp_err_to_name(flush_err));
        }
#endif
        err = esp_light_sleep_start();
    }
    if (err != ESP_OK) {
        // Still no busy-wait: vTaskDelay blocks the task and the idle task halts the CPU.
        ESP_LOGW(TAG, "light sleep failed (%s), waiting with vTaskDelay instead", esp_err_to_name(err));
        vTaskDelay(pdMS_TO_TICKS(RESPONSE_WAIT_S * 1000));
    }
}

static void print_batch(const logger_core_batch_t *batch)
{
    // check_count can be larger than count: the ring buffer keeps only the newest readings.
    printf("Checks: %" PRIu32 " | Data: [", batch->check_count);
    for (uint16_t i = 0; i < batch->count; i++) {
        printf(i == 0 ? "%u" : ", %u", (unsigned)batch->readings[i]);
    }
    printf("]\n");
}

// The whole of state 3. Runs in transmit_task, or in app_main if the task cannot be created.
static void transmit(const logger_core_batch_t *batch)
{
    printf("Establishing connection...\n");
    wait_for_response_in_light_sleep();
    print_batch(batch); // the next line of the same task, after the light sleep
    printf("Data sent successfully!\n");
}

static void transmit_task(void *arg)
{
    transmit(arg);
    xTaskNotifyGive(s_main_task); // app_main may now go on towards deep sleep
    vTaskDelete(NULL);
}

/* ---------- State 2: trigger ---------- */

static void handle_trigger(void)
{
    printf("[BOOT] Wake-up: button\n");

    // Copy the counter and readings into s_batch and reset the log (counter = 0), as TASK.md
    // asks. The message below and the transmission both read the batch, not the log.
    logger_core_take(&s_log, &s_batch);
    printf("Attention, trigger! Up to this moment the system has completed %" PRIu32 " scheduled checks\n",
           s_batch.check_count);

    s_main_task = xTaskGetCurrentTaskHandle(); // set before the task exists, so it is never read unset
    if (xTaskCreate(transmit_task, "transmit", TRANSMIT_TASK_STACK, &s_batch, TRANSMIT_TASK_PRIO, NULL) == pdPASS) {
        // Block (no CPU use) until the task says it is done. Deep sleep now would kill it.
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    } else {
        // The batch is already taken from the log, so it must not be dropped: send it from here.
        // Same output, only without the separate task.
        ESP_LOGE(TAG, "cannot create the transmission task, sending from app_main");
        transmit(&s_batch);
    }
}

/* ---------- The BOOT input ---------- */

// pdMS_TO_TICKS rounds down, so with a slow tick a short time becomes 0 ticks. A 0-tick
// vTaskDelay only yields, which would turn the poll loop into a busy-wait, and 0 ticks of
// "stable" would accept one sample. So never less than 1 tick.
static TickType_t ms_to_ticks_at_least_1(uint32_t ms)
{
    TickType_t ticks = pdMS_TO_TICKS(ms);
    return ticks > 0 ? ticks : 1;
}

// Makes the BOOT pad readable with gpio_get_level(): digital input, internal pull-up.
// The last sleep left the pad routed to the RTC block (rtc_gpio_init) and gpio_get_level()
// reads the digital side, so route it back first. The pad hold was already released at the
// start of app_main(); while held, the pad would ignore these settings.
static esp_err_t button_pad_as_digital_input(void)
{
    esp_err_t err = rtc_gpio_deinit(BOARD_BUTTON_GPIO);
    if (err == ESP_OK) {
        const gpio_config_t cfg = {
            .pin_bit_mask = BIT64(BOARD_BUTTON_GPIO),
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_ENABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        err = gpio_config(&cfg);
    }
    return err;
}

// Waits until BOOT has read "released" for BUTTON_RELEASE_STABLE_MS, at most timeout_ms.
// Time is measured in elapsed ticks; vTaskDelay blocks between samples, so no busy-wait.
// logger_release_step (host-tested) makes the decision.
static logger_release_result_t wait_for_button_release(uint32_t timeout_ms, bool announce)
{
    esp_err_t err = button_pad_as_digital_input();
    if (err != ESP_OK) {
        // Cannot read the pin: answer "not released", so the button wake-up stays off instead
        // of risking a wake-up loop on a pin that may be low. Checks go on with the timer.
        ESP_LOGE(TAG, "cannot read the BOOT input (%s), treating it as stuck", esp_err_to_name(err));
        return LOGGER_RELEASE_TIMED_OUT;
    }

    const TickType_t poll = ms_to_ticks_at_least_1(BUTTON_POLL_MS);
    const TickType_t stable = ms_to_ticks_at_least_1(BUTTON_RELEASE_STABLE_MS);
    const TickType_t timeout = pdMS_TO_TICKS(timeout_ms);

    logger_release_t tracker;
    logger_release_start(&tracker, xTaskGetTickCount());
    bool announced = false;
    for (;;) {
        bool pressed = gpio_get_level(BOARD_BUTTON_GPIO) == 0; // active-low
        logger_release_result_t result = logger_release_step(&tracker, pressed, xTaskGetTickCount(), stable, timeout);
        if (result != LOGGER_RELEASE_WAITING) {
            return result;
        }
        if (pressed && announce && !announced) {
            printf("[SLEEP] Waiting for the BOOT button to be released...\n");
            announced = true;
        }
        vTaskDelay(poll);
    }
}

/* ---------- Deep sleep ---------- */

// Pull-up on, pull-down off through the RTC IO block (the digital GPIO block is off in deep
// sleep), then the ext1 wake-up on LOW. While the RTC peripherals are powered down in sleep,
// ESP-IDF keeps these pulls by latching the pad with the pad hold.
static esp_err_t arm_button_wakeup(void)
{
    esp_err_t err = rtc_gpio_init(BOARD_BUTTON_GPIO);
    if (err == ESP_OK) {
        err = rtc_gpio_pulldown_dis(BOARD_BUTTON_GPIO);
    }
    if (err == ESP_OK) {
        err = rtc_gpio_pullup_en(BOARD_BUTTON_GPIO);
    }
    if (err == ESP_OK) {
        err = esp_sleep_enable_ext1_wakeup_io(BIT64(BOARD_BUTTON_GPIO), ESP_EXT1_WAKEUP_ANY_LOW);
    }
    return err;
}

// While the input is stuck low, a pull-up would push current into it for the whole sleep.
// Turn both pulls off and latch that with the pad hold (nothing else keeps RTC IO settings
// while the RTC peripherals are off). app_main() releases the hold at the next boot.
static esp_err_t park_stuck_input(void)
{
    esp_err_t err = rtc_gpio_init(BOARD_BUTTON_GPIO);
    if (err == ESP_OK) {
        err = rtc_gpio_pullup_dis(BOARD_BUTTON_GPIO);
    }
    if (err == ESP_OK) {
        err = rtc_gpio_pulldown_dis(BOARD_BUTTON_GPIO);
    }
    if (err == ESP_OK) {
        err = rtc_gpio_hold_en(BOARD_BUTTON_GPIO);
    }
    return err;
}

// Arms the wake-up sources and enters deep sleep. Never returns: the next wake-up starts
// app_main() from the top. arm_button = false while the input is stuck: timer only.
static void __attribute__((noreturn)) enter_deep_sleep(bool arm_button)
{
    esp_err_t err = esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL); // drop the light-sleep setup
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "cannot clear wake-up sources: %s", esp_err_to_name(err));
    }

    // Without the timer there are no routine checks and no fallback, so ESP_ERROR_CHECK aborts.
    // That is not a recovery: the restart is a cold boot, which wipes the RTC log, and a wrong
    // setting fails again on every boot, so the chip boot-loops. The argument is a constant
    // that is valid, so in practice this only catches a code change that broke it.
    ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(CHECK_PERIOD_US));

    if (arm_button) {
        err = arm_button_wakeup();
        if (err != ESP_OK) {
            // Degrade instead of aborting: checks go on, only the tamper wake-up is missing.
            ESP_LOGE(TAG, "button wake-up not armed (%s), sleeping with the timer only", esp_err_to_name(err));
        }
    } else {
        err = park_stuck_input();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "cannot park the BOOT input: %s", esp_err_to_name(err));
        }
        printf("[SLEEP] Button wake-up off: BOOT input is stuck low\n");
    }

    printf("[SLEEP] Entering deep sleep for %d s...\n", CHECK_PERIOD_S);
    // Deep sleep waits for the UART FIFO, but not for text still in the stdio buffer.
    fflush(stdout);
    esp_deep_sleep_start();
}

/* ---------- Boot ---------- */

void app_main(void)
{
    // Before deep sleep the BOOT pad is latched with the RTC pad hold (by ESP-IDF for the ext1
    // wake-up, or by park_stuck_input). Nothing releases it at boot, and while it is on, the pad
    // ignores new settings. Release it first, so every later pad setting takes effect.
    esp_err_t err = rtc_gpio_hold_dis(BOARD_BUTTON_GPIO);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "cannot release the BOOT pad hold: %s", esp_err_to_name(err));
    }

    uint32_t causes = esp_sleep_get_wakeup_causes();
    // On a boot that is not a deep-sleep wake-up, ESP-IDF sets only the UNDEFINED bit.
    logger_wake_t wake =
        logger_wake_classify((causes & BIT(ESP_SLEEP_WAKEUP_UNDEFINED)) == 0,
                             (causes & BIT(ESP_SLEEP_WAKEUP_EXT1)) != 0, (causes & BIT(ESP_SLEEP_WAKEUP_TIMER)) != 0);

    // RTC memory outlived the last sleep; make sure it still holds a possible state.
    if (!logger_core_is_valid(&s_log)) {
        ESP_LOGW(TAG, "RTC log is corrupt, starting an empty log");
        logger_core_reset(&s_log);
    }

    switch (wake) {
    case LOGGER_WAKE_TIMER:
        do_scheduled_check();
        break;
    case LOGGER_WAKE_BUTTON:
        handle_trigger();
        break;
    case LOGGER_WAKE_COLD_BOOT:
        printf("[BOOT] Cold boot (power-on or reset): log is empty, first check in %d s\n", CHECK_PERIOD_S);
        break;
    case LOGGER_WAKE_UNKNOWN:
        ESP_LOGW(TAG, "woke from deep sleep by an unexpected source (causes 0x%08" PRIx32 ")", causes);
        break;
    }

    // The BOOT input: after a trigger, wait for that press to end; while it is marked stuck,
    // look again briefly. Either way the result decides whether the button wake-up is armed.
    bool was_stuck = (s_input_stuck != 0);
    bool checked = logger_input_must_check(wake, was_stuck);
    logger_release_result_t release = LOGGER_RELEASE_WAITING;
    if (checked) {
        bool after_trigger = (wake == LOGGER_WAKE_BUTTON);
        release = wait_for_button_release(after_trigger ? BUTTON_RELEASE_TIMEOUT_MS : STUCK_RECHECK_TIMEOUT_MS,
                                          after_trigger);
    }
    bool stuck = logger_input_next_stuck(was_stuck, checked, release);
    s_input_stuck = stuck ? 1 : 0;
    if (stuck && !was_stuck) {
        printf("[SLEEP] BOOT input not released: button wake-up off, scheduled checks go on\n");
    } else if (!stuck && was_stuck) {
        printf("[BOOT] BOOT input released: button wake-up on again\n");
    }

    enter_deep_sleep(!stuck);
}
