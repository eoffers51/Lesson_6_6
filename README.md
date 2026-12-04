# Lesson 6.6: Power Saving, Forest Logger

Beetroot Academy homework 6.6 for an ESP32-S3 DevKitC-1 (ESP-IDF v6.0.2). A battery data logger that sleeps most of the time. It wakes every 10 s from deep sleep to take a (simulated) ADC reading, wakes at once when the BOOT button (GPIO0) is pressed, and then "transmits" the collected data from a FreeRTOS task, using light sleep for the 4 s wait. The full requirements are in [TASK.md](TASK.md).

## Status

- The firmware is implemented, builds with no warnings, and its logic passes the host tests.
- **Tested on the board** over the serial log: timer wake-ups, the button wake-up, the 4 s light sleep and the stuck-button handling work. A few checks are still open, see [Testing on the board](#testing-on-the-board).
- Sleep current has not been measured.
- The Wokwi simulator does not wake this firmware from deep sleep, so there is no online simulation, see [Wokwi](#wokwi).

## Hardware and wiring

No external wiring. The board alone is enough:

![Wiring: the onboard BOOT button on GPIO0 and the serial log on UART0](docs/wiring.svg)

| Function | Pin | Notes |
|---|---|---|
| Wake / tamper button | GPIO0, the onboard **BOOT** button | active-low; the firmware turns on the internal pull-up and does not rely on any resistor on the board; RTC-capable (RTC_GPIO0), so it can wake the chip from deep sleep |
| Serial output | COM5 (CH343 USB-UART, UART0) | 115200 baud |

The pin is defined only in `main/board_pins.h`. GPIO0 is a strapping pin: holding BOOT while pressing EN (reset) enters download mode. Pressing BOOT on its own while the logger sleeps is the intended wake-up.

## Behaviour

Deep sleep restarts the CPU, so every wake-up runs `app_main()` from the top. It reads the wake-up cause and takes one branch. Every branch ends in deep sleep, armed with the 10 s timer and the BOOT button.

| Wake-up | What happens |
|---|---|
| Timer (state 1) | read the simulated sensor, count the check, store the reading in RTC memory |
| BOOT button (state 2) | print the trigger message with the check count, reset the counter |
| then state 3 | a FreeRTOS task prints `Establishing connection...`, light-sleeps 4 s, prints the count and all readings, prints `Data sent successfully!` |
| Power-on or any reset | print a cold-boot line; the log is empty; the first check comes 10 s later |

Serial output captured from the board: power-on, three timer wake-ups, one short press and the next check. The ROM prints a few lines (`ESP-ROM:...`, `rst:...`, `load:...`) before each `[BOOT]` line; they are left out here.

```
[BOOT] Cold boot (power-on or reset): log is empty, first check in 10 s
[SLEEP] Entering deep sleep for 10 s...
[BOOT] Wake-up: timer | check #1 | ADC = 3662
[SLEEP] Entering deep sleep for 10 s...
[BOOT] Wake-up: timer | check #2 | ADC = 778
[SLEEP] Entering deep sleep for 10 s...
[BOOT] Wake-up: timer | check #3 | ADC = 1987
[SLEEP] Entering deep sleep for 10 s...
[BOOT] Wake-up: button
Attention, trigger! Up to this moment the system has completed 3 scheduled checks
Establishing connection...
(light sleep for 4 s)
Checks: 3 | Data: [3662, 778, 1987]
Data sent successfully!
[SLEEP] Entering deep sleep for 10 s...
[BOOT] Wake-up: timer | check #1 | ADC = 485
```

The ADC values are random. The check numbers start again at #1 after a trigger.

**Button held or stuck.** If BOOT is still held when the transmission ends, the logger prints `[SLEEP] Waiting for the BOOT button to be released...` and waits up to 5 s for it to read released for 50 ms. If it is not released by then, the logger prints `[SLEEP] BOOT input not released: button wake-up off, scheduled checks go on` and sleeps with the timer only. While the input stays low, each timer wake-up does its check as usual, looks at the input for up to 200 ms and prints `[SLEEP] Button wake-up off: BOOT input is stuck low`. The first timer wake-up that sees it released prints `[BOOT] BOOT input released: button wake-up on again`.

**Presses while awake are not seen.** The button is watched only while the chip is in deep sleep. A press that starts and ends while the chip is awake is lost:
- during a timer wake-up (tens of ms)
- during a trigger's handling, including the 4 s light sleep and the release wait

This is on purpose: either an alarm is already being handled, or the window is very short. A press still held when deep sleep starts wakes the chip at once, because the wake-up is level-triggered. After a timer wake-up that is a new trigger; after a trigger it is the same press and is waited out.

## Project structure

```
├── CMakeLists.txt            # MINIMAL_BUILD: only main and its dependencies are built
├── sdkconfig.defaults        # target, flash size, quieter boot logs
├── main/
│   ├── CMakeLists.txt        # PRIV_REQUIRES logger_core esp_driver_gpio esp_driver_uart
│   ├── board_pins.h          # the only place with a GPIO number
│   ├── sensor.h              # sensor_read_adc(): the sensor behind one function
│   ├── sensor_sim.c          # simulated sensor (random 0..4095)
│   └── main.c                # wake-up branch, deep/light sleep, transmission task
├── components/
│   └── logger_core/          # pure logic: plain C, no esp_*, FreeRTOS or driver/ includes
│       ├── CMakeLists.txt    # no REQUIRES (keeps driver/ out, not FreeRTOS; see below)
│       ├── include/logger_core.h, logger_core.c   # check counter + ring buffer of readings
│       ├── include/logger_wake.h, logger_wake.c   # which branch a wake-up takes
│       └── include/logger_input.h, logger_input.c # release wait and stuck-input policy
└── test/host/                # host tests, built with gcc on the PC
    ├── test_check.h
    ├── test_logger_core.c
    ├── test_logger_wake.c
    └── test_logger_input.c
```

## How the code works

```
main.c  ──▶ logger_core   (counter, readings, wake-up decision; no hardware)
   ├────▶ sensor.h       (sensor_sim.c today, a real ADC later)
   └────▶ ESP-IDF        (esp_sleep, rtc_io, gpio, uart, FreeRTOS)
```

`main.c` reads facts from the chip, hands them to `logger_core` for the decisions, and acts on the answers.

### logger_core

This module holds the logger's memory: the number of scheduled checks and the ADC readings since the last trigger. All of its state is in one plain struct, `logger_core_t`, with a fixed size, no pointers and no heap. That is what lets `main.c` put it in RTC memory (`RTC_DATA_ATTR`), which survives deep sleep. An all-zero struct is an empty log. A `RTC_DATA_ATTR` variable without an initializer keeps its value only through a deep-sleep wake-up. Every other reset (power-on, the EN button, a panic, a watchdog, a brownout, `esp_restart()`) sets it back to zero, so the log starts empty after any of them, and main needs no init call.

| Function | Use |
|---|---|
| `logger_core_add(log, adc)` | one scheduled check: counter +1, store the reading; returns the check number |
| `logger_core_check_count(log)` | checks since the last trigger |
| `logger_core_reading_count(log)` | readings stored (at most `LOGGER_CORE_CAPACITY`) |
| `logger_core_copy_readings(log, out, max)` | copy readings in time order; if `max` is smaller than the number stored, the newest `max` |
| `logger_core_take(log, batch)` | copy the counter and all readings into a `logger_core_batch_t`, then reset the log |
| `logger_core_reset(log)` | empty the log |
| `logger_core_is_valid(log)` | false if the stored indexes are impossible (corrupt memory) |
| `logger_wake_classify(from_deep_sleep, by_button, by_timer)` | which branch this boot takes |
| `logger_release_start` / `logger_release_step(r, pressed, now, stable, timeout)` | has the input been released for `stable`, before `timeout`? (any time unit; `main.c` uses ticks) |
| `logger_input_must_check(wake, stuck)` | must this boot look at the input (after a trigger, or while stuck)? |
| `logger_input_next_stuck(stuck, checked, result)` | the stuck flag for the next sleep |

Every reading count in the API (`reading_count`, `max`, the return of `copy_readings`, `batch.count`) is a `uint16_t`.

**Corrupt state.** The struct lives in RTC memory, so the module does not trust its `next`, `stored` and `check_count` fields. If they describe a state the log can never reach (an index outside the array, a fill pattern the ring never makes, or more readings than checks), the log reads as empty (counter 0, no readings), and `logger_core_add()` resets it before storing. No index outside `readings[]` is ever used. `main.c` checks the log at every boot and prints a warning (`RTC log is corrupt, starting an empty log`) before resetting it.

**RTC memory budget.** `LOGGER_CORE_RTC_BUDGET_BYTES` (256) is the most RTC memory the log may use. A `_Static_assert` in `logger_core.h` checks `sizeof(logger_core_t)` against it in every build that includes the header, including the ESP-IDF one. Today the struct is 136 bytes.

**Layering: what enforces "no hardware".** The component has no `REQUIRES`, so in the ESP-IDF build the `driver/` headers are not on its include path. ESP-IDF still adds its common components to every component (FreeRTOS, `esp_hw_support`, `log`, `esp_common` and others), so that build would not catch an `esp_*` or FreeRTOS include. The host build does: it compiles the module with plain `gcc` and only its own include folder.

## Design choices

**Buffer full: ring buffer, overwrite the oldest.** `LOGGER_CORE_CAPACITY` is 64 readings (128 bytes, about 10 minutes of checks at one per 10 s). When the buffer is full, a new reading overwrites the oldest one. The check counter keeps counting, so after a long quiet period the transmission shows, for example, `Checks: 100` with the last 64 readings. Why: a logger that is read when something happens is most useful with the readings just before the event. "Stop storing" would keep only old readings from right after the last trigger and throw away the newest ones. A counter larger than the number of readings shows that older data was dropped.

**Counter reset vs. transmission: take a batch.** TASK.md resets the counter at the trigger, but the transmission prints that count and all readings afterwards. `logger_core_take()` copies everything into a batch and resets the log in the same step. The trigger message and the transmission task both read the batch, so the log is already empty for the next checks. The batch is a `static` variable in ordinary RAM: the task gets a pointer to it, so it must outlive `app_main()`'s stack frame, and light sleep keeps RAM. Trade-off: a reset during the 4 s transmission loses that batch.

**Wake-up cause: button first.** `esp_sleep_get_wakeup_causes()` returns a bitmap, and the timer and the button can both be set in one wake-up. The button wins, so a trigger is never lost; that wake-up's scheduled check is skipped. A boot that is not a deep-sleep wake-up (only the `UNDEFINED` bit) is a cold boot. A deep-sleep wake-up with neither bit prints a warning and goes back to sleep. This rule is in `logger_wake.c` and is host-tested.

**Cold boot: no check, just sleep.** After power-on or any reset the RTC log is empty. The logger prints one line and sleeps, so check #1 comes from the first timer wake-up, as in TASK.md.

**One owner of deep sleep.** Only `app_main()` calls `enter_deep_sleep()`. After a trigger it creates the transmission task and blocks in `ulTaskNotifyTake()` until the task calls `xTaskNotifyGive()`. The two can never race into sleep, and deep sleep can never cut the transmission short. If `xTaskCreate()` fails, the batch is already taken from the log, so `app_main()` logs an error and runs the same transmission itself instead of dropping it.

**The 4 s wait is light sleep, timer only.** The task disables every wake-up source, arms a 4 s timer and calls `esp_light_sleep_start()`. RAM and the task's stack are kept, so the task simply continues on the next line. Before sleeping it flushes `stdout` and waits for the UART to finish sending, because light sleep pauses the UART. If light sleep fails, the task logs a warning and waits with `vTaskDelay()` instead. That is still not a busy-wait: the task blocks and the idle task halts the CPU.

**ext1 wake-up on the BOOT button.** The logger arms `esp_sleep_enable_ext1_wakeup_io(BIT64(GPIO0), ESP_EXT1_WAKEUP_ANY_LOW)`, with the pull-up on and the pull-down off through the RTC IO block. ext1 is level-triggered, so after a trigger the logger waits until BOOT has read "released" for 50 ms. Otherwise a held button would wake the chip at once and count as a second trigger. A timer wake-up does not wait: a button still held when deep sleep starts wakes the chip again as a trigger.

**Bounded release wait and the "stuck" flag.** Without a limit, a stuck input would keep the chip awake. The wait gives up after 5 s and sets `s_input_stuck`, an `RTC_DATA_ATTR` byte. While it is set:
- the logger sleeps with the timer only, so scheduled checks go on and the stuck input does not retrigger
- both pulls are off on the pin, so a pin held low draws no pull-up current
- each timer wake-up looks at the input for up to 200 ms; once it reads released for 50 ms, the flag is cleared and ext1 is armed again

A corrupt non-zero byte counts as "stuck". That is the safe side and costs at most one timer-only sleep.

The decisions are in `logger_input.c` and are host-tested: when to look, the stuck flag, and the release tracker. The release tracker measures elapsed FreeRTOS ticks, not loop counts. Poll and stable times are at least 1 tick, because `pdMS_TO_TICKS` rounds down and a 0-tick `vTaskDelay` would only yield, which is a busy-wait.

**Reading the BOOT pad correctly.** Before deep sleep the pad is latched with the RTC pad hold. ESP-IDF does this for ext1 when the RTC peripherals power down in sleep, and the logger does it itself for the stuck case. Nothing releases the hold at boot, and while it is on the pad ignores new settings. So every boot does the following, in order:
1. `app_main()` calls `rtc_gpio_hold_dis()` first.
2. Before reading the pin, it calls `rtc_gpio_deinit()` to route the pad back from the RTC block to the digital GPIO side, which `gpio_get_level()` reads.
3. It calls `gpio_config()` (input, internal pull-up).
4. Before sleeping, it sets the pulls through `rtc_gpio_*` again.

**Error handling.**
- **Timer arming:** uses `ESP_ERROR_CHECK`. Without the timer there are no routine checks and no fallback. The abort is not a recovery: the restart is a cold boot, which wipes the RTC log, and a wrong setting fails again on every boot, so the chip boot-loops. The argument is a valid constant, so this only catches a code change that broke it.
- **Button wake-up arming:** if it fails, the logger logs an error and sleeps with the timer only. Checks go on; only the tamper wake-up is missing.
- **If the pin cannot be read:** it is treated as stuck, so the wake-up stays off rather than risking a wake-up loop.
- **Everything else** (light sleep, UART flush, pad hold, creating the task) logs a warning or error and carries on.

**Output: `printf` for TASK.md lines, `ESP_LOG` for diagnostics.** The lines TASK.md specifies are printed with `printf`, so they appear without the `I (123) tag:` prefix. Warnings and errors use `ESP_LOGW` / `ESP_LOGE`.

**Quieter boot logs (`sdkconfig.defaults`).** Every wake-up is a full boot, so the INFO-level bootloader and startup logs would repeat every 10 s. `CONFIG_BOOTLOADER_LOG_LEVEL_WARN` and `CONFIG_LOG_DEFAULT_LEVEL_WARN` keep only warnings and errors. The ROM's own first lines still appear: they come before any of this code. A side effect: `ESP_LOGI` output is compiled out. Lower these two options again to debug the startup.

**Sensor behind one function.** `sensor.h` declares `uint16_t sensor_read_adc(void)` and `SENSOR_ADC_MAX`. `sensor_sim.c` returns `esp_random() % 4096`. 2^32 is a multiple of 4096, so every value is equally likely. A real ADC driver can replace `sensor_sim.c` without touching `main.c`.

## Host tests

The logic component is tested on the PC with any C compiler (here MinGW `gcc`), no board needed. From the project folder:

```powershell
New-Item -ItemType Directory -Force test/host/build | Out-Null
gcc -std=c11 -Wall -Wextra -Werror -I components/logger_core/include test/host/test_logger_core.c components/logger_core/logger_core.c -o test/host/build/test_logger_core.exe
./test/host/build/test_logger_core.exe
gcc -std=c11 -Wall -Wextra -Werror -I components/logger_core/include test/host/test_logger_wake.c components/logger_core/logger_wake.c -o test/host/build/test_logger_wake.exe
./test/host/build/test_logger_wake.exe
gcc -std=c11 -Wall -Wextra -Werror -I components/logger_core/include test/host/test_logger_input.c components/logger_core/logger_input.c -o test/host/build/test_logger_input.exe
./test/host/build/test_logger_input.exe
```

Expected output: `logger_core: all tests passed`, `logger_wake: all tests passed` and `logger_input: all tests passed`.

`test_logger_core.c` covers:

- a zeroed struct is an empty log
- counting and storing, with the check number returned
- copying with a smaller `max` keeps the newest readings, also when they wrap around the end of the buffer
- an exactly full buffer that keeps everything
- an overflow by 3 that drops the 3 oldest and keeps time order across the wrap point
- many wraps
- the TASK.md example (3 checks, trigger, batch has `3` and `[2731, 1048, 3390]`, log reset)
- take after an overflow, and clean restart after it
- take on an empty log
- every state that `add` produces passes `logger_core_is_valid`
- more readings than checks is corrupt; as many as checks is fine
- corrupt `next`/`stored` (just past the end, far past it, all ones, `stored` over capacity, an in-range pair the ring never reaches): reads as empty, `add` restarts cleanly with no write outside the struct (guard words after it stay intact), `take` gives an empty batch

The RTC size budget is not a runtime test: it is a `_Static_assert`, so a struct that is too big fails to compile.

`test_logger_wake.c` covers:

- a cold boot stays a cold boot whatever other bits are set
- timer alone and button alone
- button wins when both are set
- a deep-sleep wake-up by neither source is "unknown"

`test_logger_input.c` covers:

- release tracker: already released, released after a hold, held past the limit (times out exactly at the limit), released too late to be stable, a release completing at the limit wins
- a bounce restarts the stable time
- sparse samples are judged by elapsed time, not by sample count
- a wrapping clock
- when to look at the input
- how the stuck flag changes
- a full scenario: trigger, held, still held at a timer wake-up, released at the next one, button wake-up back on

## Build

```powershell
. C:\Espressif\tools\Microsoft.v6.0.2.PowerShell_profile.ps1 *> $null; idf.py build
```

`sdkconfig.defaults` sets the target (`esp32s3`), 16 MB flash and the log levels. `sdkconfig` is generated from it. Delete `sdkconfig` after changing `sdkconfig.defaults`, because values already in `sdkconfig` are not overwritten.

## Testing on the board

Flash with `idf.py -p COM5 flash`, then open the monitor with `idf.py -p COM5 monitor` (exit with `Ctrl+]`).

| # | Check | Result |
|---|---|---|
| 1 | After flashing: the cold-boot line, then `[BOOT] Wake-up: timer | check #N | ADC = X` every ~10 s with N counting up | passed |
| 2 | A short press gives the trigger block at once; `N` matches the last check number and `Data: [...]` lists those readings in order | passed (3 readings) |
| 3 | The `Checks:` line follows `(light sleep for 4 s)` about 4 s later, and the serial log stays connected | passed (4.0 s) |
| 4 | After `Data sent successfully!` the next timer line says `check #1` | passed |
| 5 | A hold that ends within 5 s of the transmission prints the "Waiting for the BOOT button to be released" line, with no second trigger | passed |
| 6 | A longer hold prints `BOOT input not released`; timer checks go on; after the release a timer wake-up prints `button wake-up on again` | passed |
| 7 | A new press after that recovery triggers normally | not tested |
| 8 | A short press during the 4 s light sleep is not seen, as documented | not tested |
| 9 | Pressing EN gives the cold-boot line and the checks start at #1 | not tested with the EN button (a reset from the PC did) |
| 10 | More than 64 checks before a press (over ~11 minutes) gives `Checks:` larger than the 64 readings listed | not tested |
| 11 | A button wake-up with BOOT still held boots the app normally, not `waiting for download` | passed |

## Wokwi

`diagram.json` and `wokwi.toml` describe the circuit (a push button on GPIO0) for the Wokwi simulator.

**The simulator does not run the logger properly.** Tried on wokwi.com (ESP32-S3, built with the Arduino ESP32 core, not this project's ESP-IDF 6.0.2 build): the cold boot works, but each deep sleep ends in a watchdog reset (`rst:0x8 (TG1WDT_SYS_RST)`) instead of a wake-up, so every boot is a cold boot and no check is ever counted. A trial with only the timer wake-up armed failed the same way. For that reason no online project is published. The VS Code extension with this project's own build has not been tried. Use the real board.
