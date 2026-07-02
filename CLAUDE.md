# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project overview

AuraNode is an ESP-IDF firmware project for an ESP32-C3-based environmental data node. The goal is to read CO₂, temperature, and humidity from an Sensirion SCD40 sensor and display the values on a 1.3" OLED screen. At this stage the repository is still the ESP-IDF `hello_world` template: the drivers and application logic are not yet implemented.

Hardware reference material lives under `docs/`:

- `docs/SCD40模块资料/` — SCD40/SCD41 datasheet and the SparkFun Arduino library archive.
- `docs/1.3寸OLED显示屏模块资料V2.0/` — 1.3" OLED schematics, datasheet, and example code for various MCUs.
- `docs/esp_doc/` — local copy of ESP-IDF documentation sources.

## Knowledge base

Structured reference summaries derived from the docs above are maintained under `docs/knowledge-base/`:

- `overview.md` — project purpose, directory tree, business logic.
- `hardware.md` — SCD40 and 1.3" OLED specifications, I²C protocols, commands, and init sequences.
- `architecture-and-apis.md` — ESP-IDF v6.0.2 build/runtime architecture, I²C master driver, GPIO, FreeRTOS, and timer APIs.
- `references.md` — source files, datasheets, and extracted example code used to build the knowledge base.

## Build environment

This project is built with **ESP-IDF v6.0.2** and targets **esp32c3**.

The ESP-IDF installation used for the existing build is at `/home/hanyuan/.espressif/v6.0.2/esp-idf`. Before running any build, flash, or test command you must source the ESP-IDF environment:

```bash
. /home/hanyuan/.espressif/v6.0.2/esp-idf/export.sh
```

Then verify the target:

```bash
idf.py set-target esp32c3
```

The top-level `CMakeLists.txt` sets `MINIMAL_BUILD ON`, so only the components required by `main` and the bootloader are pulled into the build.

## Common commands

All commands assume the ESP-IDF environment has been sourced.

### Build

```bash
idf.py build
```

### Flash and monitor

Replace `PORT` with the actual serial port, e.g. `/dev/ttyUSB0`.

```bash
idf.py -p PORT flash
idf.py -p PORT monitor
idf.py -p PORT flash monitor
```

### Configuration

```bash
idf.py menuconfig
```

Project configuration is stored in `sdkconfig`. Continuous-integration defaults can be placed in `sdkconfig.ci`.

### Clean / full rebuild

```bash
idf.py fullclean
idf.py build
```

## Tests

Tests are written with `pytest` and `pytest-embedded-idf`. The existing test file is `pytest_hello_world.py`.

Run the generic hello-world test against the esp32c3 target:

```bash
pytest --target esp32c3 -k test_hello_world
```

Run a single test function:

```bash
pytest --target esp32c3 -k test_hello_world pytest_hello_world.py
```

Host/qemu tests are also present (`test_hello_world_host`) and require the qemu environment provided by `pytest-embedded-qemu`.

## Code architecture

The project follows the standard ESP-IDF component layout:

- `CMakeLists.txt` — project entry point; imports ESP-IDF and enables minimal build.
- `main/` — the application component.
  - `main/CMakeLists.txt` — registers `hello_world_main.c` and declares private dependencies (`spi_flash`).
  - `main/hello_world_main.c` — current `app_main()` entry point; will be replaced/extended with AuraNode logic.
- `sdkconfig` / `sdkconfig.ci` — Kconfig-generated project configuration.
- `build/` — generated build artifacts, including `compile_commands.json` and `project_description.json`.

Because `MINIMAL_BUILD` is enabled, any new driver component (e.g., a custom SCD40 or OLED component, or an ESP-IDF component such as `esp_driver_i2c`) must be added to `main/CMakeLists.txt` via `PRIV_REQUIRES` or `REQUIRES`; otherwise it will not be linked into the firmware.

The intended runtime architecture is a FreeRTOS application started from `app_main()`. Sensor reading and display updates should run in FreeRTOS tasks or on a timer, using ESP-IDF's I2C master driver to communicate with the SCD40 and OLED modules.

## Important notes

- Target chip: **ESP32-C3** (RISC-V, single-core). Do not assume Xtensa features or dual-core APIs.
- The build directory is already populated from a previous `hello_world` build. Run `idf.py fullclean` if the target or `sdkconfig` changes substantially.
- The project name in `CMakeLists.txt` is currently `hello_world`; rename it to `auranode` when refactoring the template into the real application.

## Knowledge base maintenance

Before committing any project change, review whether it modifies the project's knowledge base (domain concepts, APIs, data structures, hardware assumptions, or build/configuration behavior). If it does, update the corresponding sections in `docs/knowledge-base/` and `CLAUDE.md`.
