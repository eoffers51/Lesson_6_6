# Lesson 6.6: Power Saving, Forest Logger

ESP32-S3 DevKitC-1, ESP-IDF v6.0.2. The logger wakes from deep sleep every 10 s to take a simulated ADC reading. A press of the BOOT button wakes it at once, and a FreeRTOS task then "transmits" the collected data, using light sleep for the 4 s wait. Requirements: [TASK.md](TASK.md).

## Wiring

No external wiring: the button is the onboard **BOOT** button (GPIO0, RTC-capable, active-low, internal pull-up).

![Wiring: the onboard BOOT button on GPIO0 and the serial log on UART0](docs/wiring.svg)

## How to check

In an ESP-IDF v6.0.2 terminal (replace `COM5` with your port; `Ctrl+]` exits the monitor):

```powershell
idf.py -p COM5 flash monitor
```

| # | Do | Expect |
|---|---|---|
| 1 | Wait about 35 s | cold-boot line, then `check #1`, `#2`, `#3`, one every ~10 s |
| 2 | Press BOOT shortly, while the logger sleeps | trigger message and, about 4 s after `(light sleep for 4 s)`, the count and all readings |
| 3 | Wait for the next wake-up | `check #1` again |
| 4 | Press BOOT and release it within 5 s after `Data sent successfully!` | `Waiting for the BOOT button to be released...`, no second trigger |
| 5 | Press BOOT and hold it longer than that, then release | `BOOT input not released`, timer checks go on, then `button wake-up on again` |

Output captured from the board (ROM boot lines left out):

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

## Where each requirement is

| Requirement | Code |
|---|---|
| Wake-up reason picks the branch | `app_main()` in [main.c](main/main.c), `logger_wake_classify()` in [logger_wake.c](components/logger_core/logger_wake.c) |
| Routine check | `do_scheduled_check()` |
| Trigger message, counter reset | `handle_trigger()` |
| Separate transmission task | `transmit_task()` |
| 4 s light sleep, no busy-wait; the same task continues | `wait_for_response_in_light_sleep()`, `transmit()` |
| State survives deep sleep | `RTC_DATA_ATTR s_log`, [logger_core.c](components/logger_core/logger_core.c) |
| Deep sleep with timer and button wake-up | `enter_deep_sleep()`, `arm_button_wakeup()` |
| Replaceable sensor | [sensor.h](main/sensor.h), [sensor_sim.c](main/sensor_sim.c) |

## Design choices

- **Buffer full: overwrite the oldest** (ring buffer, 64 readings). When something happens, the readings just before it are the useful ones. The check counter keeps counting, so a count larger than the number of readings shows that old data was dropped.
- **Counter reset before transmission.** `logger_core_take()` copies the count and readings into a batch and resets the log in one step. A reset during the 4 s wait loses that batch.
- **One owner of deep sleep.** Only `app_main()` enters it, and it blocks until the transmission task notifies it, so sleep cannot cut the transmission short.
- **Button wins** if the timer and the button wake the chip together, so a trigger is never lost.
- **Held or stuck button.** The wake-up is level-triggered, so after a trigger the logger waits up to 5 s for a release. If none comes, it turns the button wake-up off, keeps the timer checks, and re-arms once the input reads released.
- **Button watched only in deep sleep.** A press that starts and ends while the chip is awake is not seen.
- **RTC data is not trusted.** An impossible log state is reported and reset.

## Structure

```
main/                    main.c (sleep, wake-up, task), board_pins.h, sensor.h, sensor_sim.c
components/logger_core/  pure logic, no hardware: ring buffer, wake-up decision, stuck-input policy
test/host/               tests for logger_core, run on the PC
```

## Host tests

With `gcc` on PATH, from the project folder (PowerShell):

```powershell
New-Item -ItemType Directory -Force test/host/build | Out-Null
foreach ($m in 'core', 'wake', 'input') {
    gcc -std=c11 -Wall -Wextra -Werror -I components/logger_core/include test/host/test_logger_$m.c components/logger_core/logger_$m.c -o test/host/build/test_logger_$m.exe
    & ./test/host/build/test_logger_$m.exe
}
```

Each prints `logger_<name>: all tests passed`. They cover buffer wrap and overflow, the TASK.md example, corrupt RTC state, the wake-up decision and the button release timing.

## Wokwi

`diagram.json` and `wokwi.toml` describe the circuit, but there is no online simulation: on wokwi.com (tried with an Arduino ESP32 core build) deep sleep ends in a watchdog reset instead of a wake-up. Use the real board.
