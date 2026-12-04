# Lesson 6.6 — Power Saving: Forest Logger

## Task

**Hardware:** ESP32-S3 DevKit, a push button (or any other digital sensor). The analog sensor is **simulated in software** and returns random data. No STM32 is used; this is the ESP32-only variant.

The device is a data logger that hangs on a tree in a forest for years. It runs on a battery, so it has to spend almost all of its time asleep. It has three states.

### 1. Deep Sleep (Routine)

- Every **10 seconds** the MCU wakes up from **deep sleep** on the RTC timer.
- It "reads the ADC", which here means calling the sensor simulator. The simulator returns a random value in the range of a 12-bit ADC (`0…4095`).
- It increments the global counter **"number of scheduled checks"** by +1.
- It stores the reading and goes back to deep sleep.

### 2. Alarm (Tamper Event)

- When the digital sensor (the button) is triggered, the MCU wakes up **immediately** without waiting for the timer.
- It prints:
  > `Attention, trigger! Up to this moment the system has completed N scheduled checks`

  (`N` is the same counter from state 1.)
- The counter is then **reset to zero**.

### 3. Data Transmission (Active / Wait)

After the trigger, the program creates a **separate FreeRTOS task** that:

1. Prints `Establishing connection...`
2. Waits **exactly 4 seconds** for a response. In the ESP32-only variant there is no real peer, so this is just a wait shown in the serial monitor.
3. Sends (prints) the number of checks and **all ADC readings** collected since the last transmission.
4. Prints `Data sent successfully!` and returns to state 1 (deep sleep).

## Architectural Requirements

- **No busy-waiting during the 4 s pause.** The CPU must not spin in empty loops. It must actually stop by entering **light sleep**.
- **Execution resumes exactly where it stopped.** Unlike state 1, after the pause the code continues from the **next line of the same task**. The stack and local variables must be kept, and `app_main()` must not restart.
- **State survives deep sleep.** Deep sleep resets the CPU and `app_main()` runs again on every wake-up, so the check counter and the stored readings must be kept in memory that survives it (RTC memory).
- **The wake-up reason decides the branch.** On each boot, find out whether the wake-up came from the timer (routine check) or from the button (tamper event), and follow the right branch.

## Sensor Simulator

Put the simulated analog sensor behind a small function so that a real ADC driver can replace it later without changing the rest of the code:

```c
// Simulated analog sensor: returns a random 12-bit "ADC" value.
uint16_t sensor_read_adc(void);
```

Possible implementation: `esp_random() % 4096`. You can also make the data look more realistic, for example a slow drift with some noise on top.

## Expected Serial Output (example)

```
[BOOT] Wake-up: timer | check #1 | ADC = 2731
[BOOT] Wake-up: timer | check #2 | ADC = 1048
[BOOT] Wake-up: timer | check #3 | ADC = 3390
[BOOT] Wake-up: button
Attention, trigger! Up to this moment the system has completed 3 scheduled checks
Establishing connection...
(light sleep for 4 s)
Checks: 3 | Data: [2731, 1048, 3390]
Data sent successfully!
[SLEEP] Entering deep sleep for 10 s...
```

## Notes

- Decide what happens when the readings buffer fills up before a trigger comes: overwrite the oldest values (ring buffer) or stop storing. Document the choice.
- The button must be connected to an **RTC-capable GPIO** so it can wake the chip from deep sleep.
