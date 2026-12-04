# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

ESP-IDF **v6.0.2** project for an **ESP32-S3-DevKitC-1** clone, WROOM-1 N16R8 (Beetroot Academy homework 6.6 "Power Saving: Forest Logger"). The requirements are in `TASK.md`. Check changes against it, including the expected serial output.

## Working mode

Claude writes the code for this homework (this overrides the coach-only default for it), then explains the diff as a lesson, including each design choice `TASK.md` leaves open, such as the policy when the readings buffer is full. Document that choice in the README.

## Build / flash

`idf.py` is not on PATH. Activate the IDF env in the same PowerShell call as every `idf.py` command (shell state doesn't persist between calls):

```powershell
. C:\Espressif\tools\Microsoft.v6.0.2.PowerShell_profile.ps1 *> $null; idf.py build
```

- Activating the env also puts Espressif's `cmake`/`ninja` ahead of the STM32CubeCLT ones on PATH, so never build without it.
- `sdkconfig` is gitignored and generated from `sdkconfig.defaults` (target `esp32s3`, 16 MB flash). Put settings that must persist in `sdkconfig.defaults`.
- Flash with `idf.py -p COM5 flash` (or use `/build-flash`). Never run `idf.py monitor`: it's interactive and will hang, so ask the user to run it or capture a timed log via `build-ops`.
- clangd reads `compile_commands.json` from `build/`, so IDE diagnostics are only valid after a first build.
- The `esp-idf-source` skill and `idf-librarian` look up v6.1. This project builds against v6.0.2, so double-check anything they report as new in 6.1.

## Hardware

The wake/tamper input is the onboard **BOOT button on GPIO0** (active-low). Don't rely on an external pull-up (the official DevKitC-1 v1.0 schematic shows none; the clone is unchecked): enable the RTC internal pull-up before deep sleep. GPIO0 is a strapping pin: holding it during reset enters download mode. There is no external wiring. Output is the serial log on COM5 (CH343 USB-UART).

## Deliverables

Besides the firmware:

- `README.md`.
- Wokwi simulation (`diagram.json`, `wokwi.toml`, public project). Use the `wiring-docs` skill.
- Host tests in `test/host/` (MinGW `gcc` on PATH), build output in `test/host/build/` (gitignored). Keep the logic under test free of `esp_*`, FreeRTOS and `driver/` includes.

## Repo

GitHub repo `eoffers51/Lesson_6_6` (public, `main`, HTTPS remote). Push only when asked. Follow the academy rules in the parent CLAUDE.md.

## Code style

Formatting follows `.clang-format` (4 spaces, function braces on their own line). A hook applies it after edits.

Wiring lives in `docs/wiring.svg` and `diagram.json`: update both when a pin changes.
